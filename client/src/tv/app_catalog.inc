  // Filmes e séries. Este arquivo entra dentro de struct App (app.cpp).
  struct Cat { std::string label; int icon; std::vector<int> items; };
  struct Season { int number; size_t from, to; };
  enum Focus { F_CATS, F_GRID, F_SIDE, F_EPS };
  struct View {
    bool series = false, open = false;   // open = série aberta (três colunas)
    int back = -1;                       // veio de Favoritos ou Histórico: B volta para lá
    std::vector<Cat> cats;
    int cat = 0, catTop = 0, sel = 0, side = 0;
    Focus focus = F_CATS;
    // Da série escolhida:
    int picked = -1; size_t next = 0; bool resume = false; double resumeAt = 0;
    std::vector<Season> seasons; int season = 0, ep = 0, epTop = 0;
  } views[2];
  View& view() { return views[screen == SHOWS ? 1 : 0]; }
  std::vector<tv::Title>& titles(const View& v) { return v.series ? catalog.series : catalog.movies; }
  tv::Title* current(View& v) {
    if (v.cats.empty() || v.cats[(size_t)v.cat].items.empty()) return nullptr;
    return &titles(v)[(size_t)v.cats[(size_t)v.cat].items[(size_t)v.sel]];
  }

  // ------------------------------------------------------------ onde parei
  struct Seen { std::string url; double at, total; bool done() const { return total > 0 && at > total * .93; } };
  std::vector<Seen> history;  // o mais recente primeiro
  const Seen* seen(int index) const {
    const auto& url = list.channels[(size_t)index].url;
    for (auto& s : history) if (s.url == url) return &s;
    return nullptr;
  }
  void loadHistory() {
    std::string text = read(dir + "assistidos.txt");
    for (size_t at = 0; at < text.size() && history.size() < 300;) {
      size_t end = std::min(text.find('\n', at), text.size());
      std::string row = text.substr(at, end - at); at = end + 1;
      size_t a = row.find(' '), b = a == std::string::npos ? a : row.find(' ', a + 1);
      if (b != std::string::npos) history.push_back({row.substr(b + 1), std::atof(row.c_str()), std::atof(row.c_str() + a + 1)});
    }
  }
  void remember(uint64_t now) {
    savedAt = now;
    if (!session || playing < 0 || !playedAt) return;
    const auto& c = list.channels[(size_t)playing];
    if (c.vod ? !(session->duration > 0) : now - playedAt < 30000) return;  // quem só passa pelos canais não enche o histórico
    double pos = !c.vod ? 0 : session->state == tv::State::Ended ? session->duration.load() : session->position();
    if (c.vod && pos < 15) return;
    std::string url = c.url;
    history.erase(std::remove_if(history.begin(), history.end(), [&](auto& s) { return s.url == url; }), history.end());
    history.insert(history.begin(), {url, pos, c.vod ? session->duration.load() : 0});
    if (history.size() > 300) history.pop_back();
    saveHistory();
  }
  bool saveHistory() {
    return tv::replaceFile(dir + "assistidos.txt", [&](FILE* f) { bool ok = true; for (auto& s : history) ok = std::fprintf(f, "%.0f %.0f %s\n", s.at, s.total, s.url.c_str()) > 0 && ok; return ok; });
  }

  // ------------------------------------------------------------ dados das telas
  static int genreIcon(const std::string& name, bool series) {
    auto l = tv::lower(name);
    static const std::pair<const char*, int> map[] = {{"ação", BOLT}, {"aÇÃo", BOLT}, {"acao", BOLT}, {"action", BOLT}, {"aventura", BOLT}, {"guerra", BOLT}, {"anima", KIDS}, {"infantil", KIDS}, {"kids", KIDS},
        {"desenho", KIDS}, {"fam", KIDS}, {"com", KIDS}, {"drama", HEART}, {"roman", HEART}, {"novela", HEART}, {"suspense", WARN}, {"poli", WARN}, {"crim", WARN}, {"terror", GHOST}, {"horror", GHOST},
        {"fic", PLANET}, {"sci", PLANET}, {"fantas", PLANET}, {"doc", GLOBE}, {"mús", MUSIC}, {"mÚs", MUSIC}, {"mus", MUSIC}, {"esport", BALL}, {"lan", STAR}, {"cláss", HISTORY}, {"clÁss", HISTORY}, {"class", HISTORY}};
    for (auto& m : map) if (l.compare(0, std::strlen(m.first), m.first) == 0 || l.find(std::string(" ") + m.first) != std::string::npos) return m.second;
    return series ? SERIES : FILM;
  }
  void buildCats(View& v) {
    auto& all = titles(v);
    std::string keep = v.cats.empty() ? "" : v.cats[(size_t)v.cat].label;
    auto* t = current(v); int chosen = t ? int(t - all.data()) : -1;
    v.cats = {{v.series ? "Todas as Séries" : "Todos os Filmes", v.series ? SERIES : FILM, {}}};
    Cat going{"Continuar", HISTORY, {}}, stars{"Favoritos", STAR, {}};
    std::map<std::string, std::vector<int>> groups;
    std::unordered_map<std::string, int> owner;
    for (int i = 0; i < (int)all.size(); ++i) {
      v.cats[0].items.push_back(i);
      groups[groupLabel(all[(size_t)i].group)].push_back(i);
      if (favorite(starOf(all[(size_t)i]))) stars.items.push_back(i);
      if (all[(size_t)i].show) owner["#serie-" + std::to_string(all[(size_t)i].show)] = i;  // os episódios podem não ter chegado ainda
      else if (!history.empty()) for (auto& e : all[(size_t)i].items) owner[list.channels[(size_t)e.index].url] = i;
    }
    for (auto& s : history) {
      size_t tail = s.url.rfind("#serie-");
      if (tail != std::string::npos && config.kind != tv::SourceConfig::Xtream) continue;
      auto it = owner.find(tail == std::string::npos ? s.url : s.url.substr(tail));
      if (it == owner.end() || (!v.series && s.done()) || std::count(going.items.begin(), going.items.end(), it->second)) continue;
      going.items.push_back(it->second);
    }
    if (!going.items.empty()) v.cats.push_back(going);
    if (!stars.items.empty()) v.cats.push_back(stars);
    if (groups.size() > 1) for (auto& g : groups) v.cats.push_back({g.first, genreIcon(g.first, v.series), g.second});
    int cat = 0;
    for (int i = 0; i < (int)v.cats.size(); ++i) if (v.cats[(size_t)i].label == keep) cat = i;
    v.cat = cat; v.sel = 0;
    auto& items = v.cats[(size_t)cat].items;
    for (int i = 0; i < (int)items.size(); ++i) if (items[(size_t)i] == chosen) v.sel = i;
    v.picked = -1;
  }
  void openCatalog(bool series) {
    screen = series ? SHOWS : MOVIES;
    auto& v = view();
    v.series = series; v.open = false; v.side = 0; v.back = -1;
    buildCats(v);
    v.focus = titles(v).empty() ? F_CATS : F_GRID;
  }
  // Ao parar em outro título: temporadas, e de onde continuar.
  void pick(View& v) {
    auto* t = current(v);
    int id = t ? int(t - titles(v).data()) : -1;
    if (id == v.picked) return;
    v.picked = id; v.next = 0; v.resume = false; v.resumeAt = 0; v.seasons.clear(); v.season = v.ep = v.epTop = 0;
    if (!t) return;
    for (size_t i = 0; i < t->items.size(); ++i) {
      if (v.seasons.empty() || v.seasons.back().number != t->items[i].season) v.seasons.push_back({t->items[i].season, i, i});
      v.seasons.back().to = i + 1;
    }
    size_t best = history.size();
    for (size_t i = 0; i < t->items.size(); ++i)
      if (const Seen* s = seen(t->items[i].index); s && size_t(s - history.data()) < best) {
        best = size_t(s - history.data()); v.resume = true;
        if (!s->done()) { v.next = i; v.resumeAt = s->at; }
        else if (i + 1 < t->items.size()) { v.next = i + 1; v.resumeAt = 0; }
        else { v.next = 0; v.resumeAt = 0; v.resume = false; }
      }
    aim(v, v.next);
  }
  void aim(View& v, size_t item) {
    for (size_t s = 0; s < v.seasons.size(); ++s) if (item >= v.seasons[s].from && item < v.seasons[s].to) { v.season = (int)s; v.ep = int(item - v.seasons[s].from); }
  }
  void watch(View& v, size_t item, bool fromStart, uint64_t now) {
    auto* t = current(v);
    if (!t || pending(*t)) return;
    std::vector<int> all;
    for (auto& e : t->items) all.push_back(e.index);
    const Seen* s = seen(all[item]);
    play(all, (int)item, now, fromStart || !s || s->done() ? 0 : s->at);
  }
  std::string itemName(const tv::Title& t, const tv::Episode& e, bool full) {
    std::string name = tv::parseName(list.channels[(size_t)e.index].name).episode;
    std::string out = full ? "T" + std::to_string(e.season) + ":E" + std::to_string(e.number) : "Episódio " + std::to_string(e.number);
    return name.empty() || name == t.name ? out : out + " – " + name;
  }
  std::string lengthOf(int index) {
    int s = list.channels[(size_t)index].seconds;
    if (const Seen* k = seen(index)) s = int(k->total);
    if (s < 60) return {};
    return s < 3600 ? std::to_string(s / 60) + " min" : std::to_string(s / 3600) + "h" + (s / 60 % 60 < 10 ? "0" : "") + std::to_string(s / 60 % 60);
  }

  // ------------------------------------------------------------ peças
  // O menu do app, igual em todas as telas. A largura de cada aba acompanha o nome.
  static constexpr int tabCount = 8;
  void tabs(int active) {
    static const struct { const char* name; int icon; } items[tabCount] = {{"Início", ALL}, {"TV ao Vivo", TV}, {"Filmes", FILM}, {"Séries", SERIES}, {"Favoritos", STAR}, {"Histórico", HISTORY}, {"Configurações", GEAR}, {"Sobre", INFO}};
    float names = 0, x = 27;
    for (auto& i : items) names += gfx::textWidth(g, BODY, i.name);
    const float gap = 4, extra = (1225 - gap * (tabCount - 1) - names) / tabCount;
    bool was = faded; faded = false;
    for (int i = 0; i < tabCount; ++i) {
      float t = gfx::textWidth(g, BODY, items[i].name), w = t + extra, left = x + (w - t - 32) / 2;
      if (bar && i == menu) focus(x, 84, w, 40, 8);
      else if (i == active) { gfx::rect(g, x, 84, w, 40, rgb(0x5bdc12, .8f), 8); gfx::vgrad(g, x + 1, 85, w - 2, 38, rgb(0x1d4a10), rgb(0x0f2a0a), 7); }
      else panel(x, 84, w, 40, 8);
      icon(items[i].icon, left + 12, 104, 24, WHITE);
      label(BODY, items[i].name, left + 32, 104, WHITE, t + 2);
      if (i == tabCount - 1 && hasUpdate()) { gfx::rect(g, x + w - 13, 80, 14, 14, rgb(0x0c1a0a), 7); gfx::rect(g, x + w - 11, 82, 10, 10, LIME, 5); }  // saiu versão nova
      x += w + gap;
    }
    faded = was;
  }
  void lines(int font, const std::string& s, float x, float cy, float step, Color c, float maxW, int most, int align = 0) {
    std::string line, word; int used = 0;
    auto flush = [&] { if (used < most) label(font, line, x, cy + step * used, c, maxW, align); ++used; line.clear(); };
    for (size_t i = 0; i <= s.size() && used < most; ++i) {
      if (i < s.size() && s[i] != ' ') { word += s[i]; continue; }
      if (word.empty()) continue;
      std::string joined = line.empty() ? word : line + " " + word;
      if (!line.empty() && used + 1 < most && gfx::textWidth(g, font, joined) > maxW) { flush(); line = word; } else line = joined;
      word.clear();
    }
    if (!line.empty()) flush();
  }
  // cut = quanto da altura aparece (a última fileira é cortada, como na referência).
  void poster(const tv::Title& t, float x, float y, float w, float h, float cut, bool on, const std::string& note = "") {
    if (on && faded) gfx::rect(g, x - 3, y - 3, w + 6, cut + 6, GREEN, 7);
    else if (on) { gfx::rect(g, x, y, w, cut, {.36f, .95f, .08f, .55f}, 8, 16); gfx::rect(g, x - 4, y - 4, w + 8, cut + 8, LIME, 9); }
    else gfx::rect(g, x - 1, y - 1, w + 2, cut + 2, {.45f, .55f, .48f, .55f}, 5);
    const auto* slot = posters.get(t.poster, SDL_GetTicks());
    if (slot && slot->fills) {
      float visible = std::min(1.f, float(posters.W) / w * h / posters.H), top = (1 - visible) / 2;
      gfx::imagePart(g, slot->tex, x, y, w, cut, 0, top, 1, top + visible * cut / h, WHITE);
    } else {
      gfx::vgrad(g, x, y, w, cut, rgb(0x1b3a22), rgb(0x08110b), 4);
      if (slot) { float ih = w * posters.H / posters.W, off = (h - ih) / 2, from = std::max(0.f, -off / ih), to = std::min(1.f, (cut - off) / ih); gfx::imagePart(g, slot->tex, x, y + std::max(0.f, off), w, ih * (to - from), 0, from, 1, to, WHITE); }
      else {
        icon(genreIcon(groupLabel(t.group), screen == SHOWS), x + w / 2, y + h * .26f, w * .28f, rgb(0x5bdc12, .75f));
        if (cut > h * .8f) lines(w < 120 ? TINY : SMALL, t.name, x + w / 2, y + h * .52f, w < 120 ? 18 : 21, WHITE, w - 14, 3, 1);
        else lines(TINY, t.name, x + w / 2, y + h * .48f, 18, WHITE, w - 14, 1, 1);
      }
    }
    if (!note.empty() && cut > h * .9f) { gfx::vgrad(g, x, y + h - 38, w, 38, {0, 0, 0, 0}, {0, 0, 0, .9f}); label(TINY, note, x + w / 2, y + h - 13, WHITE, w - 8, 1); }
  }
  // Destaque largo: a capa ampliada e escura de fundo, com a capa inteira na frente.
  void hero(const tv::Title& t, float x, float y, float w, float h) {
    gfx::rect(g, x - 1, y - 1, w + 2, h + 2, {.45f, .55f, .48f, .6f}, 8);
    gfx::vgrad(g, x, y, w, h, rgb(0x14301a), rgb(0x050a07), 7);
    const auto* slot = posters.get(t.poster, SDL_GetTicks());
    float ph = h - 20, pw = ph * 2 / 3;
    if (slot && slot->fills) {
      float slice = float(posters.W) / w * h / posters.H;
      gfx::imagePart(g, slot->tex, x, y, w, h, 0, .12f, 1, .12f + slice, {.42f, .46f, .42f, 1});
      gfx::vgrad(g, x, y + h * .45f, w, h * .55f, {0, 0, 0, 0}, {.01f, .03f, .02f, .92f});
      gfx::rect(g, x + (w - pw) / 2 - 2, y + 8, pw + 4, ph + 4, rgb(0xffffff, .75f), 4);
      gfx::imagePart(g, slot->tex, x + (w - pw) / 2, y + 10, pw, ph, 0, 0, 1, 1, WHITE);
    } else if (slot) gfx::imagePart(g, slot->tex, x + (w - pw) / 2, y + 10, pw, ph, 0, 0, 1, 1, WHITE);
    else icon(PLAY, x + w / 2, y + h / 2, 64, rgb(0xffffff, .7f));
  }
  void meta(const tv::Title& t, const std::string& extra, float x, float cy, float maxW) {
    float end = x + maxW; bool first = true;
    auto part = [&](const std::string& s, Color c) {
      if (s.empty() || x > end - 30) return;
      if (!first) { gfx::rect(g, x, cy - 8, 1, 16, rgb(0xffffff, .3f)); x += 12; }
      first = false;
      x += label(SMALL, s, x, cy, c, end - x) + 12;
    };
    part(t.year ? std::to_string(t.year) : "", WHITE);
    if (t.rating > 0) { char n[16]; std::snprintf(n, sizeof(n), "Nota %.1f", t.rating); if (char* p = std::strchr(n, '.')) *p = ','; part(n, LIME); }
    part(extra, WHITE);
    std::string q = t.quality.substr(0, t.quality.find("  "));
    float room = end - x - (q.empty() ? 0 : gfx::textWidth(g, TINY, q) + 40);
    if (room > 40) part(gfx::ellipsize(g, SMALL, groupLabel(t.group), room), WHITE);
    if (!q.empty()) {
      float w = gfx::textWidth(g, TINY, q) + 14;
      if (x + w <= end) { gfx::rect(g, x, cy - 11, w, 22, WHITE, 5); gfx::rect(g, x + 1.5f, cy - 9.5f, w - 3, 19, rgb(0x0b140e), 4); label(TINY, q, x + 7, cy, WHITE, 90); }
    }
  }
  void button(const std::string& name, int symbol, float x, float y, float w, float h, bool on, bool main) {
    if (on) focus(x, y, w, h, 8);
    else if (main) gfx::vgrad(g, x, y, w, h, rgb(0x2f7a0c), rgb(0x1b4c06), 8);
    else panel(x, y, w, h, 8);
    float t = gfx::textWidth(g, BODY, name), left = x + (w - t - 34) / 2;
    icon(symbol, left + 11, y + h / 2, 22, WHITE);
    label(BODY, name, left + 34, y + h / 2, WHITE, w - 50);
  }
  void scrollbar(float x, float y, float h, int first, int rows, int total) {
    if (total <= rows) return;
    float k = std::max(26.f, h * rows / total);
    gfx::rect(g, x, y, 5, h, rgb(0xffffff, .12f), 2); gfx::rect(g, x, y + (h - k) * first / (total - rows), 5, k, GREEN, 2);
  }
  void pager(const View& v, float cx, float cy) {
    int total = (int)v.cats[(size_t)v.cat].items.size(), pages = std::max(1, (total + 11) / 12), page = v.sel / 12 + 1;
    label(SMALL, std::to_string(page) + " / " + std::to_string(pages), cx, cy, WHITE, 120, 1);
    icon(ARROW, cx - 52, cy, -16, rgb(0xffffff, page > 1 ? 1 : .3f)); icon(ARROW, cx + 52, cy, 16, rgb(0xffffff, page < pages ? 1 : .3f));
  }
  void seasonBar(View& v, float x, float y, float w, float h, bool on) {
    const auto& s = v.seasons[(size_t)v.season];
    if (on) focus(x, y, w, h, 8);
    else { gfx::rect(g, x, y, w, h, rgb(0x5bdc12, .75f), 8); gfx::vgrad(g, x + 1, y + 1, w - 2, h - 2, rgb(0x17380f), rgb(0x0c1f08), 7); }
    label(BODY, "Temporada " + std::to_string(s.number), x + w / 2 - 48, y + h / 2, WHITE, 180, 1);
    label(SMALL, "(" + std::to_string(s.to - s.from) + (s.to - s.from == 1 ? " episódio)" : " episódios)"), x + w / 2 + 24, y + h / 2, WHITE, 130);
    icon(ARROW, x + 18, y + h / 2, -16, rgb(0xffffff, v.season > 0 ? 1 : .3f));
    icon(ARROW, x + w - 18, y + h / 2, 16, rgb(0xffffff, v.season + 1 < (int)v.seasons.size() ? 1 : .3f));
  }
  std::string resumeText(const tv::Title& t, const View& v) {
    const auto& e = t.items[v.next];
    if (!v.series) return v.resume && v.resumeAt > 0 ? "Continuar (" + std::to_string(std::max(1, int(v.resumeAt / 60))) + " min)" : "Assistir Agora";
    return (v.resume ? "Continuar (T" : "Assistir (T") + std::to_string(e.season) + ":E" + std::to_string(e.number) + ")";
  }

  // ------------------------------------------------------------ telas
  void catalogScreen() {
    auto& v = view();
    pick(v);
    header(v.series ? "Séries" : "Filmes");
    tabs(v.series ? 3 : 2);
    std::string count = std::to_string(titles(v).size()) + (v.series ? titles(v).size() == 1 ? " série na sua lista" : " séries na sua lista" : titles(v).size() == 1 ? " filme na sua lista" : " filmes na sua lista");
    if (titles(v).empty()) {
      panel(240, 220, 800, 300);
      icon(v.series ? SERIES : FILM, 640, 284, 60, GREEN);
      label(TITLE, v.series ? "Sua lista ainda não tem séries" : "Sua lista ainda não tem filmes", 640, 348, WHITE, 740, 1);
      lines(BODY, v.series ? "Aqui entram os episódios em MP4 ou MKV, com nome do tipo Série S01E02." : "Aqui entram os vídeos em MP4 ou MKV que vierem na sua lista M3U.", 640, 392, 28, MUTED, 700, 2, 1);
      button(v.series ? "Ver canais de séries" : "Ver canais de filmes", TV, 470, 446, 340, 46, true, true);
      footer({{'A', "Abrir"}, {'B', "Voltar"}, {'Y', "Buscar"}}, count, true);
      return;
    }
    if (v.open) opened(v); else browse(v);
    const char* a = v.open ? (v.focus == F_GRID ? "Selecionar" : "Assistir") : v.focus == F_CATS ? "Abrir" : v.series && v.focus == F_GRID ? "Ver episódios" : v.focus == F_GRID ? "Assistir" : "Selecionar";
    footer({{'A', a}, {'B', "Voltar"}, {'X', "Favoritar"}, {'Y', "Buscar"}}, count, true);
  }
  void browse(View& v) {
    panel(27, 134, 228, 504);
    const int rows = 11;
    v.catTop = std::clamp(v.catTop, std::max(0, v.cat - rows + 1), v.cat);
    for (int i = 0; i < rows && v.catTop + i < (int)v.cats.size(); ++i) {
      int k = v.catTop + i; float y = 139 + i * 45;
      const auto& c = v.cats[(size_t)k];
      if (k == v.cat && v.focus == F_CATS) focus(32, y, 218, 42);
      else if (k == v.cat) { gfx::rect(g, 32, y, 218, 42, rgb(0x5bdc12, .8f), 10); gfx::vgrad(g, 33, y + 1, 216, 40, rgb(0x1d4a10), rgb(0x0f2a0a), 9); }
      else if (i && k != v.cat + 1) gfx::rect(g, 42, y - 2, 198, 1, rgb(0xffffff, .10f));
      icon(c.icon, 54, y + 21, 24, WHITE);
      std::string n = " (" + std::to_string(c.items.size()) + ")";
      float w = gfx::textWidth(g, SMALL, n);
      float used = label(SMALL, c.label, 76, y + 21, WHITE, 168 - w);
      label(SMALL, n, 76 + used, y + 21, WHITE, 90);
    }
    const auto& items = v.cats[(size_t)v.cat].items;
    int row = v.sel / 4, total = ((int)items.size() + 3) / 4, first = row / 3 * 3;
    if (row % 3 == 2) ++first;  // a fileira cortada nunca é a escolhida
    first = std::clamp(first, 0, std::max(0, total - 2));
    for (int i = 0; i < 12 && first * 4 + i < (int)items.size(); ++i) {
      float x = 274 + (i % 4) * 149.f, y = 136 + (i / 4) * 187.f;
      bool on = first * 4 + i == v.sel;
      if (!on) poster(titles(v)[(size_t)items[(size_t)(first * 4 + i)]], x, y, 137, 176, i < 8 ? 176 : 106, false);
    }
    int at = v.sel - first * 4;
    if (at >= 0 && at < 12) poster(titles(v)[(size_t)items[(size_t)v.sel]], 274 + (at % 4) * 149.f, 136 + (at / 4) * 187.f, 137, 176, 176, true);
    scrollbar(866, 136, 480, first, 2, total);
    pager(v, 566, 634);
    auto* t = current(v);
    if (!t) return;
    const float X = 886, W = 366;
    bool side = v.focus == F_SIDE;
    if (!v.series) {
      float up = t->plot.empty() ? 0 : 66;  // com sinopse o destaque encolhe
      hero(*t, X, 136, W, 226 - up);
      lines(H2, t->name, X, 386 - up, 27, WHITE, W, 2);
      bool two = gfx::textWidth(g, H2, t->name) > W;
      meta(*t, lengthOf(t->items[0].index), X, (two ? 442 : 418) - up, W);
      if (up) lines(SMALL, t->plot, X, two ? 404 : 380, 21, rgb(0xd5ddd7), W, (two ? 3 : 4) + (v.resume && v.resumeAt > 0 ? 0 : v.resume ? 0 : 2));
      if (v.resume && v.resumeAt > 0) if (const Seen* s = seen(t->items[0].index)) { gfx::rect(g, X, 470, W, 6, rgb(0xffffff, .2f), 3); gfx::rect(g, X, 470, W * float(s->at / s->total), 6, GREEN, 3); }
      auto options = sideOptions(v, *t);
      for (size_t i = 0; i < options.size(); ++i) button(options[i].name, options[i].icon, X, 638 - 50.f * (options.size() - i) + 4, W, 44, side && v.side == (int)i, i == 0);
      return;
    }
    hero(*t, X, 136, W, 164);
    label(H2, t->name, X, 322, WHITE, W);
    if (pending(*t)) {
      meta(*t, "", X, 350, W);
      lines(SMALL, t->plot, X, 384, 22, rgb(0xd5ddd7), W, 7);
      episodesNote(*t, X, 560, W, side);
      return;
    }
    meta(*t, v.seasons.size() == 1 ? "1 temporada" : std::to_string(v.seasons.size()) + " temporadas", X, 350, W);
    seasonBar(v, X, 370, W, 34, side && v.side == 0);
    const auto& s = v.seasons[(size_t)v.season]; int n = int(s.to - s.from);
    v.epTop = std::clamp(v.epTop, std::max(0, v.ep - 4), v.ep);
    panel(X, 408, W, 146, 8);
    for (int i = 0; i < 5 && v.epTop + i < n; ++i) {
      int k = v.epTop + i; float y = 412 + i * 28;
      const auto& e = t->items[s.from + (size_t)k];
      const Seen* w = seen(e.index);
      if (k == v.ep) { if (side && v.side == 1) focus(X + 4, y, W - 8, 27, 6); icon(PLAY, X + 16, y + 13, 14, side && v.side == 1 ? WHITE : GREEN); }
      std::string time = lengthOf(e.index);
      float right = X + W - 14;
      if (w && w->done()) { icon(CHECK, right - 8, y + 13, 18, k == v.ep && side && v.side == 1 ? WHITE : GREEN); right -= 26; }
      if (!time.empty()) { label(TINY, time, right, y + 13, WHITE, 80, 2); right -= gfx::textWidth(g, TINY, time) + 10; }
      label(TINY, itemName(*t, e, false), X + 32, y + 13, WHITE, right - X - 34);
    }
    const auto& e = t->items[s.from + (size_t)v.ep];
    button("Assistir Episódio " + std::to_string(e.number), PLAY, X, 560, W, 38, side && v.side == 2, true);
    button("Ver Todas as Temporadas", LIST, X, 602, W, 36, side && v.side == 3, false);
  }
  void episodesNote(const tv::Title& t, float x, float y, float w, bool on) {
    if (t.info == 3) { label(SMALL, "Não consegui buscar os episódios.", x, y - 22, WHITE, w); button("Tentar de novo", BOLT, x, y, w, 44, on, true); }
    else label(BODY, "Buscando os episódios", x + w / 2, y + 22, LIME, w, 1);
  }
  struct Option { std::string name; int icon; int action; };  // 0 = continuar/assistir, 1 = do começo, 2 = favoritar
  std::vector<Option> sideOptions(const View& v, const tv::Title& t) {
    if (pending(t)) return {{t.info == 3 ? "Tentar de novo" : "Buscando os episódios", t.info == 3 ? BOLT : HISTORY, 3}, {favorite(starOf(t)) ? "Tirar dos Favoritos" : "Adicionar aos Favoritos", STAR, 2}};
    std::vector<Option> out{{resumeText(t, v), PLAY, 0}};
    if (v.resume) out.push_back({v.series ? "Desde o Primeiro Episódio" : "Assistir do Começo", ARROW, 1});
    out.push_back({favorite(starOf(t)) ? "Tirar dos Favoritos" : "Adicionar aos Favoritos", STAR, 2});
    return out;
  }
  void opened(View& v) {
    const auto& cat = v.cats[(size_t)v.cat]; const auto& items = cat.items;
    panel(24, 134, 470, 34, 8);
    label(BODY, cat.label + " (" + std::to_string(items.size()) + ")", 40, 151, WHITE, 420);
    int row = v.sel / 4, total = ((int)items.size() + 3) / 4, first = std::clamp(row / 3 * 3, 0, std::max(0, total - 1));
    for (int pass = 0; pass < 2; ++pass) for (int i = 0; i < 12 && first * 4 + i < (int)items.size(); ++i) {
      bool on = first * 4 + i == v.sel;
      if (on != (pass == 1)) continue;
      const auto& t = titles(v)[(size_t)items[(size_t)(first * 4 + i)]];
      int seasons = 0, last = -1;
      for (auto& e : t.items) if (e.season != last) { ++seasons; last = e.season; }
      float x = 26 + (i % 4) * 119.f, y = 178 + (i / 4) * 149.f;
      if (on && v.focus != F_GRID) { gfx::rect(g, x - 3, y - 3, 114, 146, GREEN, 7); }
      poster(t, x, y, 108, 140, 140, on && v.focus == F_GRID, pending(t) ? "" : seasons == 1 ? "1 Temporada" : std::to_string(seasons) + " Temporadas");
    }
    pager(v, 259, 634);
    auto* t = current(v);
    if (!t) return;
    const float X = 506, W = 378;
    panel(X, 134, W, 504);
    float shift = t->plot.empty() ? 0 : 66;
    hero(*t, X + 1, 135, W - 2, 206 - shift);
    lines(TITLE, t->name, X + 16, 366 - shift, 30, WHITE, W - 32, 2);
    bool two = gfx::textWidth(g, TITLE, t->name) > W - 32;
    float y = (two ? 428 : 402) - shift;
    meta(*t, "", X + 16, y, W - 32);
    if (shift) lines(SMALL, t->plot, X + 16, y + 62, 21, rgb(0xd5ddd7), W - 32, (two ? 3 : 4) + (v.resume && !pending(*t) ? 0 : 2));
    if (!pending(*t)) label(BODY, (v.seasons.size() == 1 ? "1 Temporada" : std::to_string(v.seasons.size()) + " Temporadas") + "  •  " + (t->items.size() == 1 ? "1 Episódio" : std::to_string(t->items.size()) + " Episódios"), X + 16, y + 32, LIME, W - 32);
    auto options = sideOptions(v, *t);
    for (size_t i = 0; i < options.size(); ++i) button(options[i].name, options[i].icon, X + 14, 628 - 50.f * (options.size() - i) + 4, W - 28, 44, v.focus == F_SIDE && v.side == (int)i, i == 0);

    const float E = 896, EW = 357;
    panel(E, 134, EW, 504);
    label(BODY, "Episódios", E + 14, 154, WHITE, 200);
    if (pending(*t)) { lines(BODY, t->info == 3 ? "Não consegui buscar os episódios." : "Buscando os episódios", E + EW / 2, 376, 26, t->info == 3 ? WHITE : LIME, EW - 40, 2, 1); return; }
    seasonBar(v, E + 10, 172, EW - 20, 36, v.focus == F_EPS && v.side == 0);
    const auto& s = v.seasons[(size_t)v.season]; int n = int(s.to - s.from);
    const int rows = 6;
    v.epTop = std::clamp(v.epTop, std::max(0, v.ep - rows + 1), v.ep);
    for (int i = 0; i < rows && v.epTop + i < n; ++i) {
      int k = v.epTop + i; float ey = 218 + i * 69;
      const auto& e = t->items[s.from + (size_t)k]; const auto& c = list.channels[(size_t)e.index];
      const Seen* w = seen(e.index);
      bool on = k == v.ep && v.focus == F_EPS && v.side == 1;
      if (on) focus(E + 8, ey, EW - 24, 66); else if (i) gfx::rect(g, E + 14, ey - 2, EW - 36, 1, rgb(0xffffff, .10f));
      thumb(c, *t, E + 13, ey + 5, 98, 56);
      if (w && w->done()) icon(CHECK, E + 99, ey + 48, 22, LIME);
      auto parsed = tv::parseName(c.name);
      const std::string& name = parsed.episode;
      label(SMALL, "E" + std::to_string(e.number) + (name.empty() ? "" : " – " + name), E + 121, ey + 20, WHITE, 208);
      std::string time = lengthOf(e.index);
      label(TINY, w && !w->done() ? "Parou em " + std::to_string(std::max(1, int(w->at / 60))) + " min" : w ? "Assistido" : !parsed.quality.empty() ? parsed.quality : "Temporada " + std::to_string(e.season), E + 121, ey + 43, on ? WHITE : MUTED, 140);
      if (!time.empty()) label(TINY, time, E + EW - 26, ey + 43, WHITE, 80, 2);
      if (w && !w->done() && w->total > 0) { gfx::rect(g, E + 121, ey + 56, 204, 4, rgb(0xffffff, .25f), 2); gfx::rect(g, E + 121, ey + 56, 204 * float(w->at / w->total), 4, on ? WHITE : GREEN, 2); }
    }
    scrollbar(E + EW - 11, 218, 412, v.epTop, rows, n);
  }
  // Miniatura do episódio: a imagem dele, ou um recorte da capa da série.
  void thumb(const tv::Channel& c, const tv::Title& t, float x, float y, float w, float h) {
    gfx::rect(g, x - 1, y - 1, w + 2, h + 2, {.45f, .55f, .48f, .6f}, 4);
    gfx::vgrad(g, x, y, w, h, rgb(0x1b3a22), rgb(0x08110b), 3);
    const auto* slot = posters.get(c.logo.empty() ? t.poster : c.logo, SDL_GetTicks());
    if (!slot) { icon(PLAY, x + w / 2, y + h / 2, 22, rgb(0xffffff, .6f)); return; }
    float part = float(posters.W) / w * h / posters.H, top = slot->fills ? .16f : (1 - part) / 2;
    gfx::imagePart(g, slot->tex, x, y, w, h, 0, top, 1, top + part, WHITE);
  }

  // ------------------------------------------------------------ controle
  void step(int by, uint64_t now) { at += by; resumeAt = 0; if (const Seen* s = seen(queue[(size_t)at]); s && !s->done()) resumeAt = s->at; tune(now, 0); }
  static int tabOf(Screen s) { return s == LIVE ? 1 : s == MOVIES ? 2 : s == SHOWS ? 3 : s == FAVORITES ? 4 : s == HISTORIC ? 5 : s == SETTINGS ? 6 : s == ABOUT ? 7 : 0; }
  int tabNow() const { return tabOf(screen == SEARCHING ? searchFrom : screen); }
  void goHome() { screen = HOME; bar = homeBar; menu = 0; refeature(); }
  void openTab(int to) {
    bar = false; homeBar = true;
    if (to == 0) { screen = HOME; zone = CATS; refeature(); }
    else if (to == 1) openLive(0); else if (to < 4) openCatalog(to == 3); else if (to < 6) openShelf(to == 5); else if (to == 6) openSettings();
    else { screen = ABOUT; newsTop = 0; }
  }
  void shoulder(int by) { openTab((tabNow() + by + tabCount) % tabCount); }  // LB e RB passam pelas abas
  // O foco está na primeira linha da tela? Aí cima vai para o menu.
  bool atTop() {
    if (screen == HOME) return zone == CATS;
    if (screen == LIVE) return inList ? sel == 0 : group == 0 && kind < 0;
    if (screen == SETTINGS) return inForm ? row == 0 : pane == 0;
    if (screen == ABOUT) return newsTop == 0;
    if (shelfOn()) { auto& s = shelf(); return (s.focus == Shelf::CATS ? screen == SEARCHING ? searchRow : s.cat : s.focus == Shelf::LIST ? s.sel : s.side) == 0; }
    auto& v = view();
    return titles(v).empty() || (v.focus == F_CATS ? v.cat == 0 : v.focus == F_GRID ? v.sel < 4 : v.side == 0);
  }
  void barInput(bool down, bool left, bool right, bool a, bool b, bool y, bool lb, bool rb) {
    if (lb || rb) { shoulder(rb ? 1 : -1); return; }
    if (y) { if (screen == SEARCHING) { bar = false; shelf().focus = Shelf::CATS; } else openSearch(); return; }
    if (b) { if (screen == HOME) quit = true; else { homeBar = true; goHome(); } return; }
    if (left && menu > 0) --menu;
    if (right && menu + 1 < tabCount) ++menu;
    if (down || (a && menu == tabNow() && screen != SEARCHING)) bar = false;  // volta para onde estava na tela
    else if (a) openTab(menu);
  }
  void star(View& v, uint64_t now) { if (auto* t = current(v)) toggleFavorite(starOf(*t), now, t->name); }
  void act(View& v, uint64_t now) {
    auto options = sideOptions(v, *current(v));
    int action = options[(size_t)std::min(v.side, (int)options.size() - 1)].action;
    if (action == 3) retryEpisodes(v); else if (action == 2) star(v, now); else watch(v, action == 1 ? 0 : v.next, action == 1, now);
  }
  void retryEpisodes(View& v) { if (auto* t = current(v); t && t->info == 3) { t->info = 0; detailAsked = false; } }
  bool changeSeason(View& v, int by) {
    if (v.season + by < 0 || v.season + by >= (int)v.seasons.size()) return false;
    v.season += by; v.ep = v.epTop = 0; return true;
  }
  void catalogInput(uint64_t now, bool up, bool down, bool left, bool right, bool a, bool b, bool x) {
    auto& v = view();
    if (titles(v).empty()) {
      if (a) openLive(0, (int)(v.series ? tv::Kind::Series : tv::Kind::Movies));
      if (b) goHome();
      return;
    }
    pick(v);
    if (b && v.open && v.back >= 0) { screen = (Screen)v.back; v.back = -1; v.open = false; buildShelf(); return; }
    if (x) { star(v, now); return; }
    int n = (int)v.cats[(size_t)v.cat].items.size();
    if (v.focus == F_CATS) {
      int to = std::clamp(v.cat + (down ? 1 : up ? -1 : 0), 0, (int)v.cats.size() - 1);
      if (to != v.cat) { v.cat = to; v.sel = 0; }
      if (right || a) v.focus = F_GRID;
      if (b) goHome();
      return;
    }
    if (v.focus == F_GRID) {
      if (left) { if (v.sel % 4) --v.sel; else if (!v.open) v.focus = F_CATS; }
      else if (right) { if (v.sel % 4 < 3 && v.sel + 1 < n) ++v.sel; else { v.focus = F_SIDE; v.side = v.open || !v.series ? 0 : 2; } }
      else if (up) { if (v.sel >= 4) v.sel -= 4; }
      else if (down) { if (v.sel + 4 < n) v.sel += 4; else if (v.sel / 4 < (n - 1) / 4) v.sel = n - 1; }
      else if (a) { if (!v.series) watch(v, v.next, false, now); else { v.open = true; v.focus = F_SIDE; v.side = 0; } }
      else if (b) { if (v.open) v.open = false; else v.focus = F_CATS; }
      return;
    }
    if (b) { if (v.open) { v.open = false; } v.focus = F_GRID; return; }
    if (v.series && pending(*current(v))) {
      if (v.focus == F_EPS) v.focus = F_SIDE;
      if (left) { v.focus = F_GRID; return; }
      if (v.open) { v.side = std::clamp(v.side + (down ? 1 : up ? -1 : 0), 0, 1); if (a) act(v, now); }
      else if (a) retryEpisodes(v);
      return;
    }
    bool episodes = v.focus == F_EPS || (v.series && !v.open);
    if (!episodes) {  // botões do filme, ou da série aberta
      int most = (int)sideOptions(v, *current(v)).size() - 1;
      v.side = std::clamp(v.side + (down ? 1 : up ? -1 : 0), 0, most);
      if (left) v.focus = F_GRID;
      if (right && v.open) { v.focus = F_EPS; v.side = 1; }
      if (a) act(v, now);
      return;
    }
    const auto& s = v.seasons[(size_t)v.season]; int last = int(s.to - s.from) - 1, bottom = v.open ? 1 : 3;
    if (left && !(v.side == 0 && changeSeason(v, -1))) { v.focus = v.open ? F_SIDE : F_GRID; v.side = 0; return; }
    if (right) { if (v.side <= 1) changeSeason(v, 1); return; }
    if (down) { if (v.side == 1 && v.ep < last) ++v.ep; else if (v.side < bottom) ++v.side; }
    if (up) { if (v.side == 1 && v.ep > 0) --v.ep; else if (v.side > 0) --v.side; }
    if (a) {
      if (v.side == 3) { v.open = true; v.focus = F_EPS; v.side = 0; }
      else if (v.side) watch(v, v.seasons[(size_t)v.season].from + (size_t)v.ep, false, now);
      else if (!changeSeason(v, 1)) { v.season = 0; v.ep = v.epTop = 0; }
    }
  }
