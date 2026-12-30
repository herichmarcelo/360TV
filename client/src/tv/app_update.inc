  // Incluído dentro de struct App: aviso de versão nova, changelog e a tela Sobre.
  tv::Updater updater;
  tv::Updater::Status fresh;
  std::vector<tv::Release> releases;  // changelog desta versão, embutido no app
  unsigned freshSeen = 0;
  bool dialog = false, asked = false, reopen = false;
  int choice = 0, newsTop = 0, newsMax = 0, skipped = 0;
  struct News { std::string text; int kind; };  // 0 = versão, 1 = item, 2 = continuação do item
  std::vector<News> dialogNews, aboutNews;

  std::vector<News> newsRows(const std::vector<tv::Release>& from, int above, float maxW) {
    std::vector<News> out;
    for (auto& r : from) {
      if (r.build <= above) continue;
      out.push_back({"Versão " + r.version + "  •  " + r.date, 0});
      for (auto& i : r.items) { int k = 1; for (auto& line : gfx::wrap(g, BODY, i, maxW - 26, 6)) { out.push_back({line, k}); k = 2; } }
    }
    return out;
  }
  static std::string megabytes(int bytes) { char t[24]; std::snprintf(t, sizeof(t), "%.1f MB", bytes / 1048576.); if (char* p = std::strchr(t, '.')) *p = ','; return t; }
  bool startUpdates() {
    size_t size = 0;
    const auto* data = tv_asset("novidades.json", &size);
    updates::J j;
    if (!data || !updates::parse(std::string((const char*)data, size), j) || !tv::decodeReleases(updates::get(j, "changes"), releases)) { LOG("novidades.json inválido"); return false; }
    aboutNews = newsRows(releases, 0, 640);
    skipped = std::atoi(read(dir + "atualizacao-adiada.txt").c_str());
    updater.start(dir, tv::updateKey, releases[0].build);
    LOG("360TV %s, build %d", releases[0].version.c_str(), releases[0].build);
    return true;
  }
  bool hasUpdate() const { return fresh.app.build > releases[0].build; }
  void updatePump(uint64_t now) {
    if (updater.poll(fresh, freshSeen)) {
      if (hasUpdate()) dialogNews = newsRows(fresh.app.changes, releases[0].build, 760);
      if (fresh.restored && !asked) { say("A versão nova não abriu. Voltei para a " + releases[0].version, now); toastUntil = now + 8000; }
    }
    // Só interrompe na tela inicial, e uma vez por abertura. "Agora não" vale até sair outra versão.
    if (!asked && screen == HOME && (fresh.state == tv::Updater::Ready || (fresh.state == tv::Updater::Available && fresh.app.build != skipped))) openDialog();
  }
  void openDialog() { asked = dialog = true; choice = newsTop = 0; }
  std::string updateProblem() const {
    const auto& e = fresh.error;
    if (e == "disk") return "Não consegui gravar. Veja se há espaço livre no HD ou pendrive.";
    if (e == "signature" || e == "hash") return "O arquivo não passou na verificação. Nada foi alterado.";
    if (e == "setup") return "Falta o 360tv.xex. Copie a pasta 360TV completa uma vez.";
    return "A internet falhou no meio. Nada foi alterado.";
  }
  void newsList(const std::vector<News>& news, float x, float y, float w, int rows) {
    newsMax = std::max(0, (int)news.size() - rows);
    newsTop = std::clamp(newsTop, 0, newsMax);
    for (int i = 0; i < rows && newsTop + i < (int)news.size(); ++i) {
      const auto& n = news[(size_t)(newsTop + i)]; float cy = y + 13 + i * 27;
      if (n.kind == 0) label(H2, n.text, x, cy, LIME, w);
      else { if (n.kind == 1) gfx::rect(g, x + 4, cy - 3, 6, 6, GREEN, 3); label(BODY, n.text, x + 24, cy, WHITE, w - 24); }
    }
    scrollbar(x + w + 14, y, rows * 27.f, newsTop, rows, (int)news.size());
  }
  void choices(std::initializer_list<const char*> names, std::initializer_list<int> icons) {
    float w = 372, x = 640 - (names.size() * (w + 16) - 16) / 2; int i = 0;
    auto symbol = icons.begin();
    for (auto* n : names) { button(n, *symbol++, x, 548, w, 48, choice == i, false); x += w + 16; ++i; }
  }
  void drawDialog(uint64_t now) {
    using U = tv::Updater;
    gfx::rect(g, 0, 0, 1280, 720, {0, 0, 0, .72f});
    gfx::rect(g, 0, 640, 1280, 80, rgb(0x040805));  // o rodapé da tela de trás não aparece por baixo
    gfx::rect(g, 209, 69, 862, 552, {.36f, .95f, .08f, .30f}, 16, 18);
    gfx::rect(g, 209, 69, 862, 552, rgb(0x3c8f14), 16); gfx::rect(g, 211, 71, 858, 548, rgb(0x0a130d), 15);
    bool ready = fresh.state == U::Ready, busy = fresh.state == U::Downloading;
    icon(ready ? CHECK : BOLT, 256, 114, 40, LIME);
    label(TITLE, ready ? "Atualização pronta" : busy ? "Baixando a atualização" : fresh.state == U::DownloadFailed ? "A atualização não terminou" : "Saiu uma versão nova", 290, 104, WHITE, 740);
    label(SMALL, "Você tem a " + releases[0].version + "  •  Nova: " + fresh.app.version + "  •  " + fresh.app.date + "  •  " + megabytes(fresh.app.size), 290, 136, MUTED, 740);
    gfx::rect(g, 240, 166, 800, 1, rgb(0xffffff, .16f));
    newsList(dialogNews, 246, 180, 760, 12);
    gfx::rect(g, 240, 512, 800, 1, rgb(0xffffff, .16f));
    if (busy) {
      gfx::rect(g, 246, 562, 660, 10, rgb(0xffffff, .2f), 5);
      gfx::rect(g, 246, 562, std::max(10.f, 660 * fresh.percent / 100.f), 10, GREEN, 5);
      label(BODY, fresh.percent < 100 ? std::to_string(fresh.percent) + "%" : "Conferindo", 1034, 567, WHITE, 120, 2);
      label(SMALL, "Não desligue o Xbox", 246, 534, MUTED, 600);
    } else {
      label(SMALL, ready ? "A troca acontece ao abrir o 360TV de novo. Sua lista e seus favoritos ficam." : fresh.state == U::DownloadFailed ? updateProblem() : "Sua lista, favoritos e histórico não mudam.", 640, 530, ready || fresh.state != U::DownloadFailed ? MUTED : WHITE, 780, 1);
      if (ready) choices({"Reabrir agora", "Depois"}, {CHECK, HISTORY});
      else choices({fresh.state == U::DownloadFailed ? "Tentar de novo" : "Atualizar agora", "Agora não"}, {BOLT, HISTORY});
    }
    if (busy) footer({{'B', "Cancelar"}}, "360TV " + releases[0].version);
    else footer({{'A', "Selecionar"}, {'B', ready ? "Depois" : "Agora não"}}, newsMax ? "Cima e baixo: ver tudo" : "360TV " + releases[0].version);
    (void)now;
  }
  void dialogInput(uint64_t now, bool up, bool down, bool left, bool right, bool a, bool b) {
    using U = tv::Updater;
    if (up) --newsTop;
    if (down) ++newsTop;
    newsTop = std::clamp(newsTop, 0, newsMax);
    if (fresh.state == U::Downloading) { if (b) updater.cancel(); return; }
    if (left) choice = 0;
    if (right) choice = 1;
    if (b) { a = true; choice = 1; }
    if (!a) return;
    if (fresh.state == U::Ready) { dialog = false; if (choice == 0) { reopen = quit = true; } else say("A versão nova entra na próxima vez que abrir", now); return; }
    if (choice == 0) { updater.download(); return; }
    dialog = false; skipped = fresh.app.build;
    updates::write(dir + "atualizacao-adiada.txt", std::to_string(skipped) + "\n");
    say("Quando quiser, a atualização fica em Sobre", now);
  }
  void about() {
    using U = tv::Updater;
    header("Sobre");
    tabs(7);
    panel(30, 134, 400, 504);
    float x = 64 + gfx::text(g, BIG, "360", 64, center(BIG, 178), GREEN);
    gfx::text(g, BIG, "TV", x, center(BIG, 178), WHITE);
    label(H2, "Versão " + releases[0].version, 64, 224, WHITE, 330);
    label(SMALL, releases[0].date, 64, 250, MUTED, 330);
    gfx::rect(g, 64, 274, 332, 1, rgb(0xffffff, .14f));
    std::string line = fresh.state == U::Checking ? "Procurando atualização" : fresh.state == U::Available || fresh.state == U::DownloadFailed ? "A versão " + fresh.app.version + " está disponível."
        : fresh.state == U::Ready ? "A versão " + fresh.app.version + " está pronta para instalar." : fresh.state == U::Current ? "Você já tem a versão mais nova."
        : fresh.state == U::CheckFailed ? fresh.error == "signature" ? "A resposta não passou na verificação." : "Não consegui consultar agora. Veja a internet e tente de novo."
        : fresh.state == U::NoAddress ? "As atualizações pela internet ainda não foram ligadas nesta versão." : "Aperte A para procurar atualização.";
    lines(BODY, line, 64, 302, 26, fresh.state == U::Available || fresh.state == U::Ready ? LIME : WHITE, 332, 3);
    button(hasUpdate() ? "Ver atualização" : "Procurar atualização", hasUpdate() ? BOLT : SEARCH, 64, 382, 332, 48, true, true);
    gfx::rect(g, 64, 454, 332, 1, rgb(0xffffff, .14f));
    lines(SMALL, "Feito sobre o Tube360 v0.4.1, de Pedro Henrique Quadro (licença MIT). Os canais e vídeos são da lista que você colocar.", 64, 482, 24, MUTED, 332, 6);
    panel(446, 134, 806, 504);
    section("Novidades", 472, 162);
    newsList(aboutNews, 476, 188, 730, 16);
    footer({{'A', hasUpdate() ? "Ver atualização" : "Procurar"}, {'B', "Voltar"}}, newsMax ? "Cima e baixo: ver tudo" : "360TV " + releases[0].version, true);
  }
  void aboutInput(bool up, bool down, bool a, bool b) {
    if (up) --newsTop;
    if (down) ++newsTop;
    newsTop = std::clamp(newsTop, 0, newsMax);
    if (b) { goHome(); return; }
    if (a) { if (hasUpdate()) openDialog(); else if (fresh.state != tv::Updater::Checking) updater.check(); }
  }
