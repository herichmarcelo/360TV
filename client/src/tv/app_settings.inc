  // Incluído dentro de struct App: Configurações (de onde vem a lista), teclado na tela e detalhes do Xtream.
  tv::Source source;
  tv::SourceConfig config, draft;       // em uso / o que está sendo digitado
  std::unique_ptr<tv::Loaded> arrived;  // lista nova esperando uma hora boa para entrar
  unsigned listAge = 0;
  int pane = 0, row = 0;
  bool inForm = false, waiting = false, sure = false;  // waiting = pedida aqui, com a pessoa esperando
  std::string problem;
  bool typing = false, caps = false;
  std::string typed, typingName; std::string* typingInto = nullptr;
  size_t cursor = 0; int keyRow = 1, keyCol = 0;
  bool detailSeries = false, detailAsked = false; int detailOf = -1; uint64_t detailSince = 0;

  // ------------------------------------------------------------ lista em uso
  static int starOf(const tv::Title& t) { return t.star >= 0 ? t.star : t.items[0].index; }
  static bool pending(const tv::Title& t) { return t.show && t.info != 2; }  // série do Xtream ainda sem os episódios
  void index() {
    rank.assign(list.channels.size(), 0);
    for (size_t i = 0; i < catalog.live.size(); ++i) rank[(size_t)catalog.live[i]] = int(i) + 1;
    std::set<std::string> unique;
    for (int i : catalog.live) unique.insert(primary(list.channels[(size_t)i].group));
    groups = {"", "*"};
    groups.insert(groups.end(), unique.begin(), unique.end());
    std::sort(groups.begin() + 2, groups.end(), [](auto& a, auto& b) { return groupLabel(a) < groupLabel(b); });
    group = sel = top = groupTop = card = 0; kind = -1; inList = false; shown.clear();
    for (auto& v : views) v = View{};
    for (auto& s : shelves) s = Shelf{};
    forgetNames();
    ++listAge; detailOf = -1; detailAsked = false;
    refeature(); resetGuide();
    LOG("lista: %u itens%s; %u ao vivo, %u filmes, %u séries", (unsigned)list.channels.size(), list.truncated ? " (cortada)" : "", (unsigned)catalog.live.size(), (unsigned)catalog.movies.size(), (unsigned)catalog.series.size());
  }
  void startSource() {
    std::string saved = read(dir + "fonte.txt");
    config = tv::parseConfig(saved);
    if (saved.empty()) saveConfig();  // deixa o modelo pronto para quem prefere preencher pelo PC
    draft = config; pane = config.kind;
    bool kept = false;
    if (config.kind == tv::SourceConfig::File) list = tv::parseM3u(read(dir + "lista.m3u"));
    else if (config.mark == tv::fingerprint(config)) { list = tv::parseM3u(read(source.cache(dir)), tv::Source::most, true); kept = !list.channels.empty(); }
    catalog = tv::buildCatalog(list);
    index();
    source.start(dir); guides.start(dir);
    long long now = (long long)std::time(nullptr);
    if (config.kind != tv::SourceConfig::File && (!kept || now < config.updated || now - config.updated > 86400)) source.load(config, false);
  }
  std::string summary() const {
    auto n = [](size_t c, const char* one, const char* many) { return std::to_string(c) + " " + (c == 1 ? one : many); };
    return n(catalog.live.size(), "canal", "canais") + ", " + n(catalog.movies.size(), "filme", "filmes") + " e " + n(catalog.series.size(), "série", "séries");
  }
  bool saveConfig() { auto text = tv::configText(config); return tv::replaceFile(dir + "fonte.txt", [&](FILE* f) { return std::fwrite(text.data(), 1, text.size(), f) == text.size(); }); }
  void adopt(tv::Loaded& r, uint64_t now) {
    bool file = r.config.kind == tv::SourceConfig::File;
    std::remove(source.cache(dir).c_str());
    config = r.config; config.mark = file ? "" : tv::fingerprint(config);
    bool ok = saveConfig();
    if (!file) ok = std::rename(source.fresh(dir).c_str(), source.cache(dir).c_str()) == 0 && ok;
    list = std::move(r.list); catalog = std::move(r.catalog);
    index();
    if (!r.manual) return;
    draft = config; pane = config.kind; row = 0; inForm = false; problem.clear();
    say(ok ? "Lista pronta: " + summary() : "A lista abriu, mas não consegui gravar no Xbox", now); toastUntil = now + 5000;
  }
  void useFile(uint64_t now) {
    source.cancel(); arrived.reset(); waiting = false;
    tv::Loaded r; r.manual = true; r.config = draft; r.config.kind = tv::SourceConfig::File; r.config.updated = r.config.expires = 0; r.config.connections = 0;
    r.list = tv::parseM3u(read(dir + "lista.m3u")); r.catalog = tv::buildCatalog(r.list);
    adopt(r, now);
    if (list.channels.empty()) { problem = "Não achei canais no arquivo lista.m3u."; toastUntil = 0; }
  }
  void loadDraft() {
    using C = tv::SourceConfig;
    problem.clear();
    draft.kind = pane == 1 ? C::M3u : C::Xtream;
    if (pane == 1) {
      if (draft.url.empty()) { problem = "Escreva o endereço da lista."; return; }
      auto l = tv::lower(draft.url);
      if (!tv::starts(l, "http://") && !tv::starts(l, "https://")) draft.url = "http://" + draft.url;
    } else {
      draft.server = tv::serverOf(draft.server);
      if (draft.server.empty() || draft.user.empty() || draft.pass.empty()) { problem = "Preencha servidor, usuário e senha."; return; }
    }
    arrived.reset(); waiting = true;
    source.load(draft, true);
  }
  void forget(uint64_t now) {
    if (config.kind == pane || (!draft.user.empty() && tv::queryValue(draft.guide, "username") == draft.user)) draft.guide.clear();
    if (pane == 1) draft.url.clear();
    else {
      // Os favoritos e o histórico guardam endereços com o usuário e a senha dentro.
      std::string part = "/" + tv::encode(draft.user) + "/" + tv::encode(draft.pass) + "/";
      if (!draft.user.empty() && !draft.pass.empty()) {
        for (auto it = favorites.begin(); it != favorites.end();) if (it->find(part) != std::string::npos) it = favorites.erase(it); else ++it;
        history.erase(std::remove_if(history.begin(), history.end(), [&](auto& s) { return s.url.find(part) != std::string::npos; }), history.end());
        saveFavorites(); saveHistory();
      }
      if (tv::queryValue(draft.url, "username") == draft.user) draft.url.clear();
      draft.server.clear(); draft.user.clear(); draft.pass.clear();
    }
    int was = pane;
    if (config.kind == pane) { useFile(now); std::remove(source.fresh(dir).c_str()); problem.clear(); }
    else { auto keep = config; config = draft; config.kind = keep.kind; config.updated = keep.updated; config.expires = keep.expires; config.connections = keep.connections; config.mark = keep.mark; saveConfig(); }
    pane = was; row = 0; inForm = false;
    say("Dados apagados deste Xbox", now);
  }
  void sourcePump(uint64_t now) {
    if (auto r = source.take()) arrived = std::move(r);
    if (arrived && !arrived->ok) {
      if (arrived->manual) { problem = arrived->error; waiting = false; }
      else say(list.channels.empty() ? "Não consegui baixar a lista. Veja em Configurações" : "Não consegui atualizar a lista agora", now);
      arrived.reset();
    }
    // A pedida na tela entra na hora; a automática só na tela inicial, para não mudar nada embaixo de quem está navegando.
    if (arrived && (arrived->manual || (screen == HOME && !dialog))) { waiting = false; auto r = std::move(arrived); adopt(*r, now); }
    details(now);
  }

  // ------------------------------------------------------------ sinopse, nota e episódios do Xtream
  static std::string movieId(const std::string& url) {
    size_t slash = url.rfind('/'), dot = url.find('.', slash);
    return url.substr(slash + 1, dot == std::string::npos ? dot : dot - slash - 1);
  }
  void details(uint64_t now) {
    tv::Info info;
    if (source.answer(info) && info.age == listAge) {
      auto& all = info.series ? catalog.series : catalog.movies;
      auto& t = all[(size_t)info.star];
      if (!info.ok) t.info = 3;
      else {
        if (!info.plot.empty()) t.plot = info.plot;
        if (!t.year) t.year = info.year;
        if (t.rating <= 0) t.rating = info.rating;
        if (t.group.empty() && !info.genre.empty()) t.group = info.genre;
        if (info.series) {
          t.items.clear();
          for (auto& e : info.episodes) { t.items.push_back({(int)list.channels.size(), e.season, e.number}); list.channels.push_back(std::move(e.channel)); }
          rank.resize(list.channels.size(), 0);
          if (views[1].picked == info.star) { views[1].picked = -1; views[1].side = 0; if (!views[1].open && views[1].focus == F_SIDE) views[1].side = 2; }
        } else if (int& s = list.channels[(size_t)t.items[0].index].seconds; !s) s = info.seconds;
        t.info = 2;
      }
    }
    if (config.kind != tv::SourceConfig::Xtream) return;
    tv::Title* t = nullptr; bool series = false;
    if (screen == MOVIES || screen == SHOWS) { series = view().series; t = current(view()); }
    else if (shelfOn()) { if (auto* k = chosen()) { series = k->type == Kept::Show; t = keptTitle(*k); } }
    if (!t) return;
    int at = int(t - (series ? catalog.series : catalog.movies).data());
    if (at != detailOf || series != detailSeries) { detailOf = at; detailSeries = series; detailSince = now; detailAsked = false; }
    if (t->info || detailAsked || now - detailSince < 350 || (series && !t->show)) return;  // quem passa depressa não pede nada
    detailAsked = true;
    source.ask(config, at, series, t->show, series ? "" : movieId(list.channels[(size_t)t->items[0].index].url), t->name, listAge);
  }

  // ------------------------------------------------------------ tela
  struct Field { const char* name; std::string* value; bool secret; const char* hint = "Aperte A para escrever"; };
  std::vector<Field> fields() {
    Field guide{"Endereço do guia de programação (opcional)", &draft.guide, false, pane == config.kind && !list.epgUrl.empty() ? "Usando o guia que veio na lista" : "Aperte A para escrever"};
    if (pane == 0) return {guide};
    if (pane == 1) return {{"Endereço da lista", &draft.url, false}, guide};
    if (pane == 2) return {{"Servidor", &draft.server, false}, {"Usuário", &draft.user, false}, {"Senha", &draft.pass, true}};
    return {};
  }
  bool canForget() const { return pane == 1 ? !draft.url.empty() : pane == 2 && !(draft.server.empty() && draft.user.empty() && draft.pass.empty()); }
  void openSettings() { screen = SETTINGS; draft = config; pane = config.kind; row = 0; inForm = sure = false; problem.clear(); }
  static std::string dateText(long long when, const char* format) {
    std::time_t t = (std::time_t)when; char out[32] = {};
    if (const std::tm* d = std::localtime(&t)) std::strftime(out, sizeof(out), format, d);
    return out;
  }
  std::string progressText() const {
    static const char* names[] = {"Conectando", "Conectando", "Baixando os canais", "Baixando os filmes", "Baixando as séries", "Organizando a lista"};
    int s = source.stage, n = source.count;
    std::string count = std::to_string(n);
    for (int i = (int)count.size() - 3; i > 0; i -= 3) count.insert((size_t)i, ".");
    return std::string(names[std::clamp(s, 0, 5)]) + (n && s > 1 ? "  •  " + count + " itens" : "");
  }
  void settings(uint64_t now) {
    header("Configurações");
    tabs(5);
    panel(30, 134, 356, 504);
    section("Sua lista vem de", 50, 164);
    static const struct { const char* name; int icon; } kinds[] = {{"Arquivo no Xbox", LIST}, {"Endereço M3U", GLOBE}, {"Login Xtream", TV}};
    for (int i = 0; i < 3; ++i) {
      float y = 192 + i * 62;
      bool on = i == pane && !inForm;
      if (on) focus(40, y, 336, 54);
      else if (i == pane) gfx::rect(g, 40, y, 336, 54, rgb(0x5bdc12, .22f), 10);
      else if (i && i != pane + 1) gfx::rect(g, 54, y - 5, 308, 1, rgb(0xffffff, .10f));
      icon(kinds[i].icon, 70, y + 27, 28, WHITE);
      label(BODY, kinds[i].name, 100, y + 27, WHITE, 180);
      if (i == config.kind) { gfx::rect(g, 290, y + 16, 74, 22, on ? WHITE : GREEN, 11); label(TINY, "EM USO", 327, y + 27, rgb(0x0c1a0a), 70, 1); }
    }
    gfx::rect(g, 54, 392, 308, 1, rgb(0xffffff, .14f));
    auto amount = [&](int symbol, size_t n, const char* one, const char* many, float y) { icon(symbol, 66, y, 24, GREEN); label(BODY, std::to_string(n) + " " + (n == 1 ? one : many), 92, y, WHITE, 270); };
    amount(TV, catalog.live.size(), "canal ao vivo", "canais ao vivo", 422);
    amount(FILM, catalog.movies.size(), "filme", "filmes", 456);
    amount(SERIES, catalog.series.size(), "série", "séries", 490);
    float y = 530;
    if (config.kind && config.updated) { label(SMALL, "Atualizada em " + dateText(config.updated, "%d/%m/%Y às %H:%M"), 54, y, MUTED, 316); y += 26; }
    if (config.kind == tv::SourceConfig::Xtream && config.expires) { label(SMALL, "Conta vence em " + dateText(config.expires, "%d/%m/%Y"), 54, y, config.expires - (long long)std::time(nullptr) < 5 * 86400 ? LIME : MUTED, 316); y += 26; }
    if (config.kind == tv::SourceConfig::Xtream && config.connections) { label(SMALL, "Telas ao mesmo tempo: " + std::to_string(config.connections), 54, y, MUTED, 316); y += 26; }
    if (config.kind != tv::SourceConfig::Xtream && !guideUrls().empty()) { label(SMALL, guides.loading ? "Baixando o guia" : guide.count ? "Guia para " + std::to_string(guide.shows.size()) + (guide.shows.size() == 1 ? " canal" : " canais") : guideFailed ? "O guia não baixou" : "O guia não tem estes canais", 54, y, MUTED, 316); y += 26; }
    if (list.truncated) label(SMALL, "Lista cortada em 60 mil itens", 54, y, LIME, 316);

    panel(402, 134, 850, 504);
    section(kinds[pane].name, 428, 164);
    static const char* about[] = {"O app lê o arquivo lista.m3u que está na pasta do 360TV. Para trocar, copie outro por cima pelo pendrive ou por FTP.",
        "Cole aqui o endereço que termina em .m3u, .m3u8 ou get.php. Se for de um painel Xtream, ele entra pelo login e traz sinopse e nota.",
        "Use os dados que o seu provedor passou. O servidor é o endereço com a porta, como servidor.com:8080"};
    lines(SMALL, about[pane], 428, 200, 24, MUTED, 800, 2);
    auto all = fields();
    float top = 244;
    for (size_t i = 0; i < all.size(); ++i, top += 76) {
      bool on = inForm && row == (int)i && !waiting;
      label(SMALL, all[i].name, 428, top + 8, on ? LIME : MUTED, 400);
      if (on) { gfx::rect(g, 428, top + 22, 798, 44, {.36f, .95f, .08f, .40f}, 8, 12); gfx::rect(g, 426, top + 20, 802, 48, LIME, 9); }
      else gfx::rect(g, 427, top + 21, 800, 46, rgb(0xffffff, .22f), 9);
      gfx::rect(g, 428, top + 22, 798, 44, rgb(0x0b140e), 8);
      std::string shown;
      if (all[i].secret) for (size_t k = 0; k < std::min<size_t>(all[i].value->size(), 16); ++k) shown += "•"; else shown = *all[i].value;
      label(BODY, shown.empty() ? all[i].hint : shown, 444, top + 44, shown.empty() ? rgb(0xffffff, .38f) : WHITE, 760);
    }
    if (waiting) {
      float w = 160, x = 428 + (798 - w) * (.5f - .5f * std::cos(float(now % 2400) / 2400 * 6.2832f));
      gfx::rect(g, 428, top + 26, 798, 8, rgb(0xffffff, .16f), 4); gfx::rect(g, x, top + 26, w, 8, GREEN, 4);
      label(BODY, progressText(), 428, top + 60, WHITE, 780);
      footer({{'B', "Cancelar"}}, "Listas grandes demoram alguns minutos");
      return;
    }
    auto buttons = actions();
    for (size_t i = 0; i < buttons.size(); ++i) button(buttons[i].name, buttons[i].icon, 428 + i * 407.f, top + 6, 391, 46, inForm && row == (int)(all.size() + i), i == 0);
    if (!problem.empty()) { icon(WARN, 440, top + 82, 24, LIME); lines(BODY, problem, 462, top + 82, 26, WHITE, 760, 2); }
    else if (pane && pane != config.kind) lines(SMALL, "Pelo PC é mais fácil: abra o arquivo fonte.txt da pasta do 360TV, preencha e abra o app de novo. O que você escrever fica guardado nele, sem proteção.", 428, top + 82, 24, MUTED, 800, 2);
    bool field = inForm && row < (int)all.size();
    footer({{'A', !inForm ? "Abrir" : field ? "Escrever" : "Selecionar"}, {'B', "Voltar"}}, "360TV " + releases[0].version, !inForm);
  }
  std::vector<Option> actions() const {
    if (!pane) return {{config.kind == 0 ? "Ler o arquivo de novo" : "Usar este arquivo", LIST, 0}};
    std::vector<Option> out{{config.kind == pane ? "Atualizar a lista" : pane == 1 ? "Carregar a lista" : "Entrar", CHECK, 1}};
    if (canForget()) out.push_back({sure ? "Aperte A para confirmar" : "Apagar estes dados", WARN, 2});
    return out;
  }
  void settingsInput(uint64_t now, bool up, bool down, bool left, bool right, bool a, bool b) {
    if (waiting) { if (b) { source.cancel(); waiting = false; arrived.reset(); say("Cancelado. A lista de antes continua", now); } return; }
    if (typing) return;
    if (!inForm) {
      int to = std::clamp(pane + (down ? 1 : up ? -1 : 0), 0, 2);
      if (to != pane) { pane = to; row = 0; problem.clear(); }
      if (right || a) { inForm = true; row = 0; }
      if (b) { screen = HOME; refeature(); }
      return;
    }
    int count = (int)fields().size(), last = count + (int)actions().size() - 1;
    int before = row;
    if (b) { inForm = sure = false; return; }
    if (row < count) { if (left) inForm = false; if (up && row > 0) --row; if (down) ++row; }
    else {
      if (left) { if (row > count) --row; else inForm = false; }
      if (right && row < last) ++row;
      if (up && count) row = count - 1;
    }
    if (row != before || !inForm) { sure = false; return; }
    if (!a) return;
    if (row < count) { auto f = fields()[(size_t)row]; typing = true; typingInto = f.value; typingName = f.name; typed = *f.value; cursor = typed.size(); keyRow = 1; keyCol = 0; caps = false; problem.clear(); return; }
    int action = actions()[(size_t)(row - count)].action;
    if (action == 0) useFile(now);
    else if (action == 1) loadDraft();
    else if (!sure) sure = true;
    else { sure = false; forget(now); }
  }

  // ------------------------------------------------------------ teclado
  static constexpr int charRows = 5, keyRows = 7;
  const char* keyLine(int r) const {
    static const char* low[] = {"1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm._/", ":@?&=%#+!$"};
    static const char* high[] = {"1234567890", "QWERTYUIOP", "ASDFGHJKL'", "ZXCVBNM,;\\", "*()[]{}~^|"};
    return (caps ? high : low)[r];
  }
  static const char* quick(int c) { static const char* parts[] = {"http://", "https://", ".com", ":8080", "/get.php"}; return parts[c]; }
  static size_t back(const std::string& s, size_t at) { if (at) --at; while (at && ((unsigned char)s[at] & 0xC0) == 0x80) --at; return at; }
  static size_t ahead(const std::string& s, size_t at) { if (at < s.size()) ++at; while (at < s.size() && ((unsigned char)s[at] & 0xC0) == 0x80) ++at; return at; }
  void drawKeyboard(uint64_t now) {
    gfx::rect(g, 0, 0, 1280, 720, {0, 0, 0, .72f});
    gfx::rect(g, 0, 640, 1280, 80, rgb(0x040805));
    gfx::rect(g, 209, 69, 862, 552, {.36f, .95f, .08f, .30f}, 16, 18);
    gfx::rect(g, 209, 69, 862, 552, rgb(0x3c8f14), 16); gfx::rect(g, 211, 71, 858, 548, rgb(0x0a130d), 15);
    label(TITLE, typingName, 246, 104, WHITE, 760);
    gfx::rect(g, 245, 131, 790, 50, rgb(0xffffff, .3f), 9); gfx::rect(g, 246, 132, 788, 48, rgb(0x050a07), 8);
    size_t from = 0;  // o cursor fica sempre à vista
    while (from < cursor && gfx::textWidth(g, BODY, typed.substr(from, cursor - from)) > 740) from = ahead(typed, from);
    std::string shown = typed.substr(from);
    while (!shown.empty() && gfx::textWidth(g, BODY, shown) > 756) shown.resize(back(shown, shown.size()));
    gfx::text(g, BODY, shown, 262, center(BODY, 156), WHITE);
    if (now % 1000 < 600) gfx::rect(g, 262 + gfx::textWidth(g, BODY, typed.substr(from, cursor - from)), 143, 2, 26, LIME);
    auto key = [&](float x, float y, float w, bool on, const std::string& name, int font) {
      if (on) focus(x, y, w, 46, 8); else panel(x, y, w, 46, 8);
      label(font, name, x + w / 2, y + 23, WHITE, w - 8, 1);
    };
    for (int r = 0; r < charRows; ++r) for (int c = 0; c < 10; ++c) key(245 + c * 79.f, 198 + r * 54.f, 75, r == keyRow && c == keyCol, std::string(1, keyLine(r)[c]), H2);
    static const char* tools[] = {"Maiúsculas", "Espaço", "Apagar", "Limpar", "Pronto"};
    for (int c = 0; c < 5; ++c) {
      key(245 + c * 158.f, 474, 154, keyRow == 5 && keyCol / 2 == c, quick(c), BODY);
      key(245 + c * 158.f, 528, 154, keyRow == 6 && keyCol / 2 == c, c == 0 && caps ? "Minúsculas" : tools[c], BODY);
    }
    gfx::rect(g, 245 + 4 * 158.f + 8, 578, 138, 3, GREEN, 1);
    label(TINY, "LB e RB andam no texto", 640, 598, MUTED, 760, 1);
    footer({{'A', "Digitar"}, {'X', "Apagar"}, {'Y', caps ? "Minúsculas" : "Maiúsculas"}, {'B', "Cancelar"}}, "START: pronto");
  }
  void put(const std::string& s) { if (typed.size() + s.size() > 500) return; typed.insert(cursor, s); cursor += s.size(); }
  void erase() { size_t to = back(typed, cursor); typed.erase(to, cursor - to); cursor = to; }
  void finishTyping() {
    *typingInto = std::string(tv::trim(typed)); typing = false;
    int count = (int)fields().size();
    if (row < count) ++row;  // já deixa no próximo campo, ou no botão
  }
  void keyboardInput(bool up, bool down, bool left, bool right, bool a, bool b, bool x, bool y, bool lb, bool rb, bool start) {
    if (b) { typing = false; return; }
    if (start) { finishTyping(); return; }
    int wide = keyRow >= charRows ? 2 : 1;
    if (up) keyRow = (keyRow + keyRows - 1) % keyRows;
    if (down) keyRow = (keyRow + 1) % keyRows;
    if (left) keyCol = (keyCol + 10 - wide) % 10;
    if (right) keyCol = (keyCol + wide) % 10;
    if (lb) cursor = back(typed, cursor);
    if (rb) cursor = ahead(typed, cursor);
    if (x) erase();
    if (y) caps = !caps;
    if (!a) return;
    if (keyRow < charRows) put(std::string(1, keyLine(keyRow)[keyCol]));
    else if (keyRow == 5) put(quick(keyCol / 2));
    else switch (keyCol / 2) {
      case 0: caps = !caps; break;
      case 1: put(" "); break;
      case 2: erase(); break;
      case 3: typed.clear(); cursor = 0; break;
      case 4: finishTyping(); break;
    }
  }
