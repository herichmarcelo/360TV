  // Incluído dentro de struct App: Favoritos e Histórico, com canais, filmes e séries na mesma lista.
  struct Kept { enum { Live, Movie, Show } type; int index; int seen = -1; };  // index: canal na lista, ou título no catálogo; seen: posição no histórico
  struct Shelf {
    std::vector<Kept> all, rows;
    int cat = 0, sel = 0, top = 0, side = 0, missing = 0;  // missing = guardados que não estão na lista de agora
    enum { CATS, LIST, SIDE } focus = CATS;
    bool sure = false;
  } shelves[3];  // favoritos, histórico e resultado da busca
  bool shelfOn() const { return screen == FAVORITES || screen == HISTORIC || screen == SEARCHING; }
  Shelf& shelf() { return shelves[screen == HISTORIC ? 1 : screen == SEARCHING ? 2 : 0]; }
  struct ShelfCat { const char* name; int icon; };
  std::vector<ShelfCat> shelfCats() const {
    if (screen == FAVORITES) return {{"Tudo", STAR}, {"Canais", TV}, {"Filmes", FILM}, {"Séries", SERIES}};
    return {{"Tudo", HISTORY}, {"Canais", TV}, {"Filmes", FILM}, {"Séries", SERIES}, {"Continuar", PLAY}, {"Limpar histórico", WARN}};
  }
  bool inCat(const Kept& k, int cat) const {
    if (cat == 4) return k.type == Kept::Show || (k.type == Kept::Movie && !history[(size_t)k.seen].done());
    return cat == 0 || (int)k.type == cat - 1;
  }
  tv::Title* keptTitle(const Kept& k) { return k.type == Kept::Live ? nullptr : &(k.type == Kept::Show ? catalog.series : catalog.movies)[(size_t)k.index]; }
  int keptChannel(const Kept& k) { auto* t = keptTitle(k); return t ? starOf(*t) : k.index; }
  Kept* chosen() { auto& s = shelf(); return s.rows.empty() ? nullptr : &s.rows[(size_t)s.sel]; }

  void buildShelf() {
    if (screen == SEARCHING) { searchNow(); return; }
    auto& s = shelf();
    s.all.clear(); s.missing = 0;
    auto each = [&](auto&& take) {
      for (int i : catalog.live) take(Kept{Kept::Live, i});
      for (int i = 0; i < (int)catalog.movies.size(); ++i) take(Kept{Kept::Movie, i});
      for (int i = 0; i < (int)catalog.series.size(); ++i) take(Kept{Kept::Show, i});
    };
    if (screen == FAVORITES) {
      each([&](Kept k) { if (favorite(keptChannel(k))) s.all.push_back(k); });
      s.missing = std::max(0, (int)favorites.size() - (int)s.all.size());
    } else {
      // Do mais recente para o mais antigo. A série aparece uma vez, pelo último episódio visto.
      std::unordered_map<std::string, int> at;
      std::vector<Kept> found(history.size(), Kept{Kept::Live, -1});
      for (int i = (int)history.size() - 1; i >= 0; --i) {
        const auto& url = history[(size_t)i].url; size_t tail = url.rfind("#serie-");
        at[tail == std::string::npos || config.kind != tv::SourceConfig::Xtream ? url : url.substr(tail)] = i;
      }
      auto put = [&](const std::string& key, Kept k) { if (auto it = at.find(key); it != at.end()) { k.seen = it->second; if (found[(size_t)k.seen].index < 0) found[(size_t)k.seen] = k; return true; } return false; };
      if (!at.empty()) each([&](Kept k) {
        auto* t = keptTitle(k);
        if (k.type != Kept::Show) { put(list.channels[(size_t)keptChannel(k)].url, k); return; }
        if (t->show) { put("#serie-" + std::to_string(t->show), k); return; }
        int best = -1;
        for (auto& e : t->items) if (auto it = at.find(list.channels[(size_t)e.index].url); it != at.end() && (best < 0 || it->second < best)) best = it->second;
        if (best >= 0) { k.seen = best; found[(size_t)best] = k; }
      });
      for (auto& k : found) if (k.index >= 0) s.all.push_back(k);
      s.missing = 0;
      for (auto& h : history) if (at.count(h.url) && found[(size_t)at[h.url]].index < 0 && h.url.rfind("#serie-") == std::string::npos) ++s.missing;
      for (auto& k : s.all) if (k.type == Kept::Show && !keptTitle(k)->show) for (auto& e : keptTitle(k)->items) if (auto it = at.find(list.channels[(size_t)e.index].url); it != at.end() && it->second != k.seen) --s.missing;
    }
    pickShelf();
  }
  void pickShelf() {
    auto& s = shelf();
    s.rows.clear(); s.sure = false;
    if (s.cat < 5) for (auto& k : s.all) if (inCat(k, s.cat)) s.rows.push_back(k);
    s.sel = std::clamp(s.sel, 0, std::max(0, (int)s.rows.size() - 1)); s.side = 0;
    if (s.rows.empty()) s.focus = Shelf::CATS;
  }
  void openShelf(bool past) {
    screen = past ? HISTORIC : FAVORITES;
    auto& s = shelf(); s.cat = s.sel = s.top = 0; s.focus = Shelf::LIST;
    buildShelf();
  }

  // ------------------------------------------------------------ ações
  enum { K_PLAY, K_START, K_OPEN, K_STAR, K_REMOVE };
  std::vector<Option> keptOptions(const Kept& k) {
    std::vector<Option> out;
    auto* t = keptTitle(k);
    if (k.type == Kept::Live) out = {{"Assistir", PLAY, K_PLAY}};
    else if (k.type == Kept::Show) out = {{"Abrir a série", LIST, K_OPEN}};
    else {
      const Seen* s = seen(t->items[0].index); bool part = s && !s->done() && s->at > 0;
      out = {{part ? "Continuar (" + std::to_string(std::max(1, int(s->at / 60))) + " min)" : "Assistir Agora", PLAY, K_PLAY}};
      if (part) out.push_back({"Assistir do Começo", ARROW, K_START});
    }
    if (screen == FAVORITES) out.push_back({"Tirar dos Favoritos", STAR, K_STAR});
    else out.push_back({favorite(keptChannel(k)) ? "Tirar dos Favoritos" : "Adicionar aos Favoritos", STAR, K_STAR});
    if (screen == HISTORIC) out.push_back({"Tirar do Histórico", WARN, K_REMOVE});
    return out;
  }
  void doKept(int action, uint64_t now) {
    Kept k = *chosen(); auto* t = keptTitle(k); auto& s = shelf();
    if (action == K_STAR) {
      toggleFavorite(keptChannel(k), now, t ? t->name : "");
      if (screen == FAVORITES) buildShelf();
      return;
    }
    if (action == K_REMOVE) {
      std::set<std::string> gone; std::string tail;
      if (!t) gone.insert(list.channels[(size_t)k.index].url); else for (auto& e : t->items) gone.insert(list.channels[(size_t)e.index].url);
      if (t && t->show) tail = "#serie-" + std::to_string(t->show);
      history.erase(std::remove_if(history.begin(), history.end(), [&](auto& h) {
        size_t p = h.url.rfind("#serie-"); return gone.count(h.url) || (!tail.empty() && p != std::string::npos && h.url.compare(p, std::string::npos, tail) == 0); }), history.end());
      say(saveHistory() ? "Saiu do histórico" : "Não consegui salvar o histórico", now);
      buildShelf();
      return;
    }
    if (action == K_OPEN) {
      int back = screen, index = k.index;
      openCatalog(true);
      auto& v = view(); v.cat = 0; v.sel = index; pick(v);
      v.open = true; v.focus = F_SIDE; v.side = 0; v.back = back;
      return;
    }
    if (t) { const Seen* h = seen(t->items[0].index); play({t->items[0].index}, 0, now, action == K_START || !h || h->done() ? 0 : h->at); return; }
    std::vector<int> from; int index = 0;  // cima e baixo passam pelos canais desta mesma lista
    for (int i = 0; i < (int)s.rows.size(); ++i) if (s.rows[(size_t)i].type == Kept::Live) { if (i == s.sel) index = (int)from.size(); from.push_back(s.rows[(size_t)i].index); }
    play(from, index, now);
  }
  void backToShelf() {  // ao sair do player: a lista pode ter mudado de ordem
    int channel = queue[(size_t)at];
    buildShelf();
    auto& s = shelf();
    for (int i = 0; i < (int)s.rows.size(); ++i) { auto* t = keptTitle(s.rows[(size_t)i]); if ((t ? t->items[0].index : s.rows[(size_t)i].index) == channel) s.sel = i; }
  }
  void shelfInput(uint64_t now, bool up, bool down, bool left, bool right, bool a, bool b, bool x) {
    auto& s = shelf();
    int cats = (int)shelfCats().size();
    if (s.focus == Shelf::CATS) {
      int to = std::clamp(s.cat + (down ? 1 : up ? -1 : 0), 0, cats - 1);
      if (to != s.cat) { s.cat = to; s.sel = s.top = 0; pickShelf(); return; }
      if (b) { screen = HOME; refeature(); return; }
      if (s.cat == 5) {
        if (a && !history.empty()) {
          if (!s.sure) s.sure = true;
          else { history.clear(); say(saveHistory() ? "Histórico apagado" : "Não consegui apagar o histórico", now); s.cat = 0; buildShelf(); }
        }
        return;
      }
      if ((right || a) && !s.rows.empty()) s.focus = Shelf::LIST;
      return;
    }
    if (x) { doKept(K_STAR, now); return; }
    if (s.focus == Shelf::LIST) {
      s.sel = std::clamp(s.sel + (down ? 1 : up ? -1 : 0), 0, (int)s.rows.size() - 1);
      if (left || b) s.focus = Shelf::CATS;
      else if (right) { s.focus = Shelf::SIDE; s.side = 0; }
      else if (a) doKept(keptOptions(*chosen())[0].action, now);
      return;
    }
    auto options = keptOptions(*chosen());
    s.side = std::clamp(s.side + (down ? 1 : up ? -1 : 0), 0, (int)options.size() - 1);
    if (left || b) { s.focus = Shelf::LIST; return; }
    if (a) doKept(options[(size_t)s.side].action, now);
  }

  // ------------------------------------------------------------ tela
  std::string keptNote(const Kept& k) {
    auto* t = keptTitle(k);
    if (!t) if (auto a = airing(k.index); a.now) return "Agora: " + a.now->title;
    if (!t) return "Canal  •  " + groupLabel(primary(list.channels[(size_t)k.index].group));
    std::string out = k.type == Kept::Movie ? "Filme" : "Série";
    if (screen == HISTORIC && k.type == Kept::Show) {
      const auto& url = history[(size_t)k.seen].url;
      for (auto& e : t->items) if (e.number && list.channels[(size_t)e.index].url == url) return out + "  •  T" + std::to_string(e.season) + ":E" + std::to_string(e.number);
      return out;
    }
    if (t->year) out += "  •  " + std::to_string(t->year);
    if (!t->group.empty()) out += "  •  " + groupLabel(t->group);
    return out;
  }
  void savedScreen(uint64_t now) {
    bool past = screen == HISTORIC, finding = screen == SEARCHING;
    auto& s = shelf(); auto cats = shelfCats();
    header(finding ? "Busca" : past ? "Histórico" : "Favoritos");
    tabs(finding ? -1 : past ? 4 : 3);
    panel(27, 134, 228, 504);
    if (finding) drawSearchKeys(now);
    else for (int i = 0; i < (int)cats.size(); ++i) {
      float y = 139 + i * 45 + (i == 5 ? 12 : 0);
      if (i == s.cat && s.focus == Shelf::CATS) focus(32, y, 218, 42);
      else if (i == s.cat) { gfx::rect(g, 32, y, 218, 42, rgb(0x5bdc12, .8f), 10); gfx::vgrad(g, 33, y + 1, 216, 40, rgb(0x1d4a10), rgb(0x0f2a0a), 9); }
      icon(cats[(size_t)i].icon, 54, y + 21, 24, WHITE);
      int n = 0; for (auto& k : s.all) n += i < 5 && inCat(k, i);
      label(SMALL, i == 5 ? cats[(size_t)i].name : std::string(cats[(size_t)i].name) + " (" + std::to_string(n) + ")", 76, y + 21, WHITE, 168);
    }
    if (s.missing) lines(TINY, s.missing == 1 ? "1 item guardado não está na lista de agora." : std::to_string(s.missing) + " itens guardados não estão na lista de agora.", 44, 584, 20, MUTED, 196, 3);
    std::string count = std::to_string(s.all.size()) + (past ? " no histórico" : s.all.size() == 1 ? " favorito" : " favoritos");
    if (finding) count = !searchTotal ? "" : searchTotal > s.all.size() ? "Mostrando " + std::to_string(s.all.size()) + " de " + std::to_string(searchTotal) : std::to_string(searchTotal) + (searchTotal == 1 ? " resultado" : " resultados");
    bool typingName = finding && s.focus == Shelf::CATS;
    panel(268, 134, 602, 504);
    if (s.cat == 5) {
      icon(WARN, 569, 290, 56, LIME);
      label(TITLE, history.empty() ? "O histórico está vazio" : s.sure ? "Apagar tudo mesmo?" : "Limpar histórico", 569, 352, WHITE, 540, 1);
      lines(BODY, history.empty() ? "" : "Apaga o que você assistiu e onde parou em cada vídeo. Os favoritos ficam.", 569, 394, 28, MUTED, 500, 2, 1);
      if (!history.empty()) button(s.sure ? "Aperte A para confirmar" : "Apagar tudo", WARN, 409, 460, 320, 46, true, true);
      footer({{'A', "Selecionar"}, {'B', "Voltar"}}, count, true);
      return;
    }
    if (s.rows.empty() && finding) {
      searchEmpty();
      footer({{'A', "Digitar"}, {'X', "Apagar"}, {'Y', "Espaço"}, {'B', "Voltar"}}, count, true);
      return;
    }
    if (s.rows.empty()) {
      icon(cats[(size_t)s.cat].icon, 569, 300, 56, GREEN);
      label(TITLE, past ? "Nada por aqui ainda" : "Nenhum favorito aqui", 569, 362, WHITE, 540, 1);
      lines(BODY, past ? "Canais entram depois de meio minuto, e filmes e séries depois de 15 segundos." : "Aperte X em cima de um canal, filme ou série para guardar aqui.", 569, 404, 28, MUTED, 500, 2, 1);
      footer({{'A', "Abrir"}, {'B', "Voltar"}, {'Y', "Buscar"}}, count, true);
      return;
    }
    const int visible = 7;
    s.top = std::clamp(s.top, std::max(0, s.sel - visible + 1), s.sel);
    for (int i = 0; i < visible && s.top + i < (int)s.rows.size(); ++i) {
      const auto& k = s.rows[(size_t)(s.top + i)]; auto* t = keptTitle(k); float y = 139 + i * 71;
      const auto& c = list.channels[(size_t)keptChannel(k)];
      bool on = s.top + i == s.sel;
      if (on && s.focus == Shelf::LIST) focus(274, y, 580, 66);
      else if (on) gfx::rect(g, 274, y, 580, 66, rgb(0x5bdc12, .22f), 10);
      else if (i && s.top + i != s.sel + 1) gfx::rect(g, 284, y - 3, 560, 1, rgb(0xffffff, .10f));
      if (t) thumb(c, *t, 282, y + 6, 94, 54); else badge(c, 282, y + 6, 94, 54, H2);
      const Seen* h = k.seen >= 0 ? &history[(size_t)k.seen] : k.type == Kept::Movie ? seen(t->items[0].index) : nullptr;
      if (h && h->total <= 0) h = nullptr;
      bool star = (past || finding) && favorite(keptChannel(k));
      label(BODY, t ? t->name : c.name, 392, y + 22, WHITE, star ? 408 : 440);
      if (star) icon(STAR, 836, y + 22, 20, on ? WHITE : LIME);
      std::string right = !h ? "" : h->done() ? "Assistido" : "Parou em " + std::to_string(std::max(1, int(h->at / 60))) + " min";
      if (!right.empty()) label(TINY, right, 844, y + 45, on ? WHITE : MUTED, 140, 2);
      label(SMALL, keptNote(k), 392, y + 45, on ? WHITE : MUTED, right.empty() ? 440 : 310);
      if (h && !h->done()) { gfx::rect(g, 392, y + 58, 452, 3, rgb(0xffffff, .22f), 1); gfx::rect(g, 392, y + 58, 452 * float(std::min(1., h->at / h->total)), 3, on ? WHITE : GREEN, 1); }
    }
    scrollbar(859, 142, 488, s.top, visible, (int)s.rows.size());

    const float X = 886, W = 366;
    const auto& k = *chosen(); auto* t = keptTitle(k); const auto& c = list.channels[(size_t)keptChannel(k)];
    auto options = keptOptions(k);
    float bottom = 642 - 50.f * options.size();
    if (t) {
      hero(*t, X, 136, W, 170);
      lines(H2, t->name, X, 332, 27, WHITE, W, 2);
      float y = gfx::textWidth(g, H2, t->name) > W ? 388 : 364;
      meta(*t, k.type == Kept::Movie ? lengthOf(t->items[0].index) : pending(*t) ? "" : std::to_string(t->items.size()) + (t->items.size() == 1 ? " episódio" : " episódios"), X, y, W);
      if (!t->plot.empty()) lines(SMALL, t->plot, X, y + 30, 21, rgb(0xd5ddd7), W, std::max(1, int((bottom - y - 34) / 21)));
    } else {
      gfx::rect(g, X - 1, 135, W + 2, 172, {.45f, .55f, .48f, .6f}, 8);
      gfx::vgrad(g, X, 136, W, 170, rgb(0x14301a), rgb(0x050a07), 7);
      badge(c, X + 98, 173, 170, 96, BIG);
      label(H2, c.name, X, 332, WHITE, W);
      label(SMALL, groupLabel(primary(c.group)), X, 362, MUTED, W);
      guideBox(k.index, X, 396, W, bottom - 14, false);
    }
    for (size_t i = 0; i < options.size(); ++i) button(options[i].name, options[i].icon, X, bottom + 50.f * i, W, 44, s.focus == Shelf::SIDE && s.side == (int)i, i == 0);
    if (typingName) { footer({{'A', "Digitar"}, {'X', "Apagar"}, {'Y', "Espaço"}, {'B', "Voltar"}}, count, true); return; }
    const char* a = s.focus == Shelf::CATS ? "Abrir" : s.focus == Shelf::SIDE ? "Selecionar" : k.type == Kept::Show ? "Abrir a série" : "Assistir";
    footer({{'A', a}, {'B', "Voltar"}, {'X', favorite(keptChannel(k)) ? "Tirar favorito" : "Favoritar"}, {'Y', finding ? "Digitar" : "Buscar"}}, count, true);
  }
