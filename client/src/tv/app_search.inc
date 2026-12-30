  // Incluído dentro de struct App: Busca. A lista e os detalhes são os mesmos de Favoritos e Histórico; muda a coluna da esquerda.
  static constexpr size_t searchMost = 300;
  std::string query;
  Screen searchFrom = HOME; bool searchBar = false;
  int searchRow = 0, searchCol = 0;
  size_t searchTotal = 0, searchKinds[3] = {};
  struct Name { std::string text; Kept what; };
  std::vector<Name> names; bool namesReady = false;  // os nomes já dobrados, na ordem canais, filmes, séries

  void forgetNames() { names.clear(); namesReady = false; }
  // Um pouco por quadro: 60 mil nomes de uma vez travariam a tela do console.
  void searchPump() {
    if (screen != SEARCHING || namesReady) return;
    size_t live = catalog.live.size(), movies = catalog.movies.size(), total = live + movies + catalog.series.size();
    names.reserve(total);
    for (int n = 0; n < 1500 && names.size() < total; ++n) {
      size_t i = names.size();
      if (i < live) { int c = catalog.live[i]; names.push_back({tv::searchable(list.channels[(size_t)c].name), {Kept::Live, c}}); }
      else if (i < live + movies) names.push_back({tv::fold(catalog.movies[i - live].name), {Kept::Movie, int(i - live)}});
      else names.push_back({tv::fold(catalog.series[i - live - movies].name), {Kept::Show, int(i - live - movies)}});
    }
    if (names.size() >= total) { namesReady = true; searchNow(); }
  }
  void searchNow() {
    auto& s = shelves[2];
    s.all.clear(); s.missing = 0; searchTotal = 0; for (auto& n : searchKinds) n = 0;
    auto q = tv::fold(query);
    bool number = !q.empty() && q.size() < 6 && q.find_first_not_of("0123456789") == std::string::npos;
    if (namesReady && (q.size() > 1 || number)) {
      std::vector<int> by[4];  // primeiro o canal com esse número, depois do mais parecido para o menos
      for (int i = 0; i < (int)names.size(); ++i) {
        const auto& n = names[(size_t)i];
        int r = number && n.what.type == Kept::Live && rank[(size_t)n.what.index] == std::atoi(q.c_str()) ? 0 : q.size() > 1 ? tv::matchName(n.text, q) + 1 : 0;
        if (!r && !(number && n.what.type == Kept::Live && rank[(size_t)n.what.index] == std::atoi(q.c_str()))) continue;
        by[r].push_back(i); ++searchTotal; ++searchKinds[(int)n.what.type];
      }
      for (auto& group : by) for (int i : group) if (s.all.size() < searchMost) s.all.push_back(names[(size_t)i].what);
    }
    s.rows = s.all; s.sel = std::clamp(s.sel, 0, std::max(0, (int)s.rows.size() - 1)); s.side = 0;
    if (s.rows.empty()) s.focus = Shelf::CATS;
  }
  void openSearch() {
    searchFrom = screen; screen = SEARCHING; searchBar = bar; bar = false;
    auto& s = shelves[2]; s.sel = s.top = 0; s.focus = Shelf::CATS;
    query.clear(); searchRow = searchCol = 0;
    searchNow();
  }
  void closeSearch() {  // os favoritos podem ter mudado enquanto isso
    screen = searchFrom; bar = searchBar; menu = tabNow();
    if (screen == HOME) refeature();
    else if (screen == LIVE) { filter(); if (shown.empty()) inList = false; }
    else if (screen == FAVORITES || screen == HISTORIC) buildShelf();
    else if (screen == MOVIES || screen == SHOWS) {
      auto& v = view(); auto* t = current(v);
      buildCats(v);
      if (t && t != current(v)) { v.cat = 0; v.sel = int(t - titles(v).data()); }
    }
  }

  static constexpr int searchCols = 6, searchLetters = 6, searchKeys = 9;
  static char searchKey(int r, int c) { return "abcdefghijklmnopqrstuvwxyz0123456789"[r * searchCols + c]; }
  void searchType(char c) { if (query.size() < 40 && !(c == ' ' && (query.empty() || query.back() == ' '))) { query += c; searchAgain(); } }
  void searchErase() { if (!query.empty()) { query.pop_back(); searchAgain(); } }
  void searchAgain() { shelves[2].sel = shelves[2].top = 0; searchNow(); }
  void searchKeysInput(bool up, bool down, bool left, bool right, bool a, bool b, bool x, bool y, bool start) {
    auto& s = shelves[2];
    if (b) { closeSearch(); return; }
    if (x) { searchErase(); return; }
    if (y) { searchType(' '); return; }
    if (up && searchRow > 0) --searchRow;
    if (down && searchRow + 1 < searchKeys) ++searchRow;
    bool wide = searchRow >= searchLetters;
    if (left && !wide && searchCol > 0) --searchCol;
    if ((start || (right && (wide || searchCol + 1 == searchCols)))) { if (!s.rows.empty()) s.focus = Shelf::LIST; return; }
    if (right) ++searchCol;
    if (!a) return;
    if (!wide) searchType(searchKey(searchRow, searchCol));
    else if (searchRow == searchLetters) searchType(' ');
    else if (searchRow == searchLetters + 1) searchErase();
    else { query.clear(); searchAgain(); }
  }
  void drawSearchKeys(uint64_t now) {
    auto& s = shelves[2]; bool on = s.focus == Shelf::CATS && !bar;
    gfx::rect(g, 35, 142, 212, 42, on ? LIME : rgb(0xffffff, .3f), 8); gfx::rect(g, 36, 143, 210, 40, rgb(0x050a07), 7);
    std::string text = query;
    while (gfx::textWidth(g, BODY, text) > 186) text.erase(0, 1);
    if (query.empty() && !on) label(SMALL, "Nome para buscar", 46, 163, rgb(0xffffff, .38f), 190);
    float w = gfx::text(g, BODY, text, 46, center(BODY, 163), WHITE);
    if (!text.empty() && text.back() == ' ') w = gfx::textWidth(g, BODY, text + ".") - gfx::textWidth(g, BODY, ".");
    if (on && now % 1000 < 600) gfx::rect(g, 47 + w, 151, 2, 24, LIME);
    for (int r = 0; r < searchLetters; ++r) for (int c = 0; c < searchCols; ++c) {
      float x = 35 + c * 35.5f, y = 194 + r * 42;
      if (on && r == searchRow && c == searchCol) focus(x + 1, y + 1, 32, 37, 6); else gfx::rect(g, x, y, 34, 39, rgb(0xffffff, .07f), 6);
      label(H2, std::string(1, char(searchKey(r, c) >= 'a' ? searchKey(r, c) - 32 : searchKey(r, c))), x + 17, y + 19.5f, WHITE, 34, 1);
    }
    static const char* tools[] = {"Espaço", "Apagar", "Limpar"};
    for (int i = 0; i < 3; ++i) {
      float y = 450 + i * 43;
      if (on && searchRow == searchLetters + i) focus(36, y + 1, 210, 38, 7); else gfx::rect(g, 35, y, 212, 39, rgb(0xffffff, .07f), 7);
      label(BODY, tools[i], 141, y + 19.5f, WHITE, 200, 1);
    }
    if (searchTotal) {
      auto n = [](size_t k, const char* one, const char* many) { return std::to_string(k) + " " + (k == 1 ? one : many); };
      std::string line = searchKinds[0] ? n(searchKinds[0], "canal", "canais") : "";
      if (searchKinds[1]) line += (line.empty() ? "" : ", ") + n(searchKinds[1], "filme", "filmes");
      if (searchKinds[2]) line += (line.empty() ? "" : ", ") + n(searchKinds[2], "série", "séries");
      lines(TINY, line, 44, searchTotal > 999 ? 592 : 602, 20, MUTED, 200, 2);
    }
  }
  void searchEmpty() {
    bool some = tv::fold(query).size() > 1;
    icon(SEARCH, 569, 300, 56, GREEN);
    label(TITLE, !namesReady ? "Preparando a busca" : list.channels.empty() ? "Coloque sua lista em Configurações" : some ? "Nada com esse nome" : "O que você quer ver?", 569, 362, WHITE, 540, 1);
    lines(BODY, !namesReady || list.channels.empty() ? "" : some ? "Tente só uma parte do nome." : "Escreva duas letras do nome de um canal, filme ou série, ou o número do canal.", 569, 404, 28, MUTED, 500, 2, 1);
  }
