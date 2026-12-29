// Abre um filme por HTTP, salta para vários pontos e confere se a imagem e o relógio chegam lá. Uso: tv-seek-test endereço...
#include "tv/player.hpp"
#include <cstdio>

static bool wait(tv::Session& s, double target, int ms) {  // tocando, com quadros novos e o relógio perto do alvo
  unsigned shown = s.shown;
  for (uint64_t end = SDL_GetTicks() + (uint64_t)ms; SDL_GetTicks() < end; SDL_Delay(4)) {
    if (auto f = s.update(SDL_GetTicksNS())) s.recycle(std::move(f));
    if (s.state == tv::State::Failed) return false;
    if (s.state == tv::State::Playing && s.shown > shown + 15) return std::fabs(s.position() - target) < 14;
  }
  return false;
}
int main(int argc, char** argv) {
  if (!SDL_Init(SDL_INIT_EVENTS) || !tvnet::init()) return 2;
  av_log_set_level(AV_LOG_FATAL);
  int bad = 0;
  for (int i = 1; i < argc; ++i) {
    std::string url = argv[i];
    uint64_t began = SDL_GetTicks();
    tv::Session s({url}, nullptr, 2);
    bool ok = wait(s, 0, 30000);
    double open = (SDL_GetTicks() - began) / 1000., d = s.duration;
    std::printf("%-40.40s %s %dx%d %.0fs abre em %.1fs", url.substr(url.rfind('/') + 1).c_str(), ok ? "ok" : "FALHOU", s.width.load(), s.height.load(), d, open);
    if (!ok) std::printf(" [%s %s]", tv::problemText(s.problem()), s.detail().c_str());
    for (double at : {.5, .1, .8}) if (ok) {
      uint64_t t = SDL_GetTicks();
      s.seek(d * at);
      ok = wait(s, d * at, 25000);
      std::printf("  %.0f%%:%s %.1fs", at * 100, ok ? "ok" : "FALHOU", (SDL_GetTicks() - t) / 1000.);
    }
    if (ok) {  // três saltos seguidos: vale o último; depois, o fim
      s.seek(d * .3); s.seek(d * .6); s.seek(d * .2); ok = wait(s, d * .2, 25000);
      std::printf("  seguidos:%s", ok ? "ok" : "FALHOU");
      s.seek(d);
      for (uint64_t end = SDL_GetTicks() + 25000; SDL_GetTicks() < end && s.state != tv::State::Ended && s.state != tv::State::Failed; SDL_Delay(4)) if (auto f = s.update(SDL_GetTicksNS())) s.recycle(std::move(f));
      ok = ok && s.state == tv::State::Ended;
      std::printf("  fim:%s", s.state == tv::State::Ended ? "ok" : "FALHOU");
    }
    std::printf("  som:%s\n", s.hasAudio ? "sim" : "nao"); std::fflush(stdout);
    bad += !ok;
  }
  SDL_Quit();
  return bad != 0;
}
