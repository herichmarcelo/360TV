  // Incluído dentro de struct App: o que passa agora e a seguir em cada canal.
  tv::GuideSource guides;
  tv::Guide guide;
  std::unordered_map<int, const std::vector<tv::Programme>*> known;  // canal -> programas, para não montar a chave a cada quadro
  std::unordered_map<std::string, long long> due;                    // Xtream: quando pedir de novo a programação do canal
  std::vector<std::string> missing;                                  // Xtream: canais na tela ainda sem resposta
  bool guideFailed = false; long long guideAgain = 0; uint64_t guideAsked = 0;

  std::string guideUrls() const { return config.kind == tv::SourceConfig::Xtream ? std::string{} : config.guide.empty() ? list.epgUrl : config.guide; }
  void loadGuide() {
    tv::GuideWants w; auto urls = guideUrls();
    if (!urls.empty()) for (int i : catalog.live) {
      const auto& c = list.channels[(size_t)i];
      if (auto id = tv::guideId(c.epg); !id.empty()) w.ids.insert(id);
      if (auto n = tv::guideName(c.name); !n.empty()) w.names.insert(n);
    }
    guideAgain = (long long)std::time(nullptr) + 1800;
    guides.load(urls, std::move(w));
  }
  void resetGuide() { guide = {}; known.clear(); due.clear(); missing.clear(); guideFailed = false; loadGuide(); }
  void guidePump(uint64_t now) {
    long long t = (long long)std::time(nullptr);
    guides.gentle = screen == PLAYER;
    if (auto r = guides.take()) {
      guideFailed = r->mark.empty();
      guide = std::move(*r); known.clear();
      guideAgain = guideFailed ? t + 1800 : std::max(t + 1800, guide.fetched + tv::GuideSource::fresh);
    }
    if (config.kind != tv::SourceConfig::Xtream) { if (t >= guideAgain && !guides.loading && !guideUrls().empty()) loadGuide(); return; }
    for (auto& a : guides.replies()) {
      if (due.size() > 3000) { due.clear(); guide.shows.clear(); }
      due[a.key] = !a.ok ? t + 60 : a.shows.empty() ? t + 1800 : std::clamp(a.shows.back().start, t + 300, t + 3 * 3600);
      if (a.ok) guide.shows[a.key] = std::move(a.shows);
      known.clear();
    }
    if (!missing.empty() && now - guideAsked > 300) { guideAsked = now; guides.ask(config, missing); }
    missing.clear();
  }

  struct Airing { const tv::Programme* now = nullptr; const tv::Programme *next = nullptr, *end = nullptr; };  // next..end = os seguintes
  Airing airing(int index) {
    const auto& c = list.channels[(size_t)index];
    long long t = (long long)std::time(nullptr);
    auto it = known.find(index);
    if (it == known.end()) {
      const std::vector<tv::Programme>* found = nullptr;
      auto look = [&](const std::string& key) { if (auto s = guide.shows.find(key); !key.empty() && s != guide.shows.end() && !s->second.empty()) found = &s->second; };
      if (config.kind == tv::SourceConfig::Xtream) look(tv::streamId(c.url));
      else if (guide.count) {
        look(tv::guideId(c.epg));
        if (!found) if (auto a = guide.alias.find(tv::guideName(c.name)); a != guide.alias.end()) look(a->second);
      }
      it = known.emplace(index, found).first;
    }
    if (config.kind == tv::SourceConfig::Xtream && !c.epg.empty()) {
      auto key = tv::streamId(c.url); auto d = due.find(key);
      if ((d == due.end() || t >= d->second) && std::find(missing.begin(), missing.end(), key) == missing.end()) missing.push_back(key);
    }
    Airing out;
    if (!it->second) return out;
    const auto& all = *it->second;
    size_t i = 0; while (i < all.size() && all[i].stop <= t) ++i;
    if (i < all.size() && all[i].start <= t) out.now = &all[i++];
    if (i < all.size()) { out.next = &all[i]; out.end = all.data() + all.size(); }
    return out;
  }
  std::string guideNote(int index) {
    if (config.kind == tv::SourceConfig::Xtream) {
      const auto& c = list.channels[(size_t)index];
      return !c.epg.empty() && !due.count(tv::streamId(c.url)) ? "Buscando a programação" : "O provedor não mandou guia para este canal.";
    }
    if (guides.loading && !guide.count) return "Baixando o guia de programação";
    if (guideUrls().empty()) return "Sua lista não traz guia. Dá para pôr um endereço em Configurações.";
    return guideFailed && !guide.count ? "Não consegui baixar o guia. Tento de novo mais tarde." : "Este canal não está no guia.";
  }
  static std::string hour(long long t) { return dateText(t, "%H:%M"); }
  static float elapsed(const tv::Programme& p) { return float(std::clamp(double((long long)std::time(nullptr) - p.start) / double(p.stop - p.start), 0., 1.)); }
  void guideBar(const tv::Programme& p, float x, float y, float w) {
    gfx::rect(g, x, y, w, 4, rgb(0xffffff, .2f), 2); gfx::rect(g, x, y, std::max(4.f, w * elapsed(p)), 4, GREEN, 2);
  }
  // Agora, com barra e descrição, e os seguintes até onde couber. y e bottom são centros de linha.
  void guideBox(int index, float x, float y, float w, float bottom, bool text) {
    auto a = airing(index);
    if (!a.now && !a.next) { lines(SMALL, guideNote(index), x, y, 24, MUTED, w, 2); return; }
    if (a.now) {
      long long left = (a.now->stop - (long long)std::time(nullptr) + 59) / 60;
      label(SMALL, "Agora  •  " + hour(a.now->start) + " às " + hour(a.now->stop), x, y, LIME, w - 130);
      label(TINY, left < 60 ? "faltam " + std::to_string(left) + " min" : "faltam " + std::to_string(left / 60) + " h " + std::to_string(left % 60) + " min", x + w, y, MUTED, 124, 2);
      label(BODY, a.now->title, x, y + 26, WHITE, w);
      guideBar(*a.now, x, y + 42, w);
      y += 66;
      if (text && !a.now->text.empty()) { lines(SMALL, a.now->text, x, y, 21, rgb(0xd5ddd7), w, 2); y += gfx::textWidth(g, SMALL, a.now->text) > w ? 48 : 27; }
    }
    for (auto* p = a.next; p != a.end && y <= bottom; ++p, y += 24) { label(SMALL, hour(p->start), x, y, MUTED, 56); label(SMALL, p->title, x + 58, y, WHITE, w - 58); }
  }
