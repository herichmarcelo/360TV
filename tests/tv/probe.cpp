// Abre vários canais de uma vez, sem janela, com o mesmo player do app. Uso: tv-probe lista.m3u [segundos] [máximo] [em paralelo]
#include "tv/player.hpp"
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  std::ifstream f(argv[1], std::ios::binary);
  std::string text((std::istreambuf_iterator<char>(f)), {});
  auto list = tv::parseM3u(text).channels;
  double seconds = argc > 2 ? std::atof(argv[2]) : 12;
  size_t limit = argc > 3 ? (size_t)std::atoi(argv[3]) : 20, parallel = argc > 4 ? (size_t)std::atoi(argv[4]) : 6, next = 0;
  if (list.size() > limit) list.resize(limit);
  if (!SDL_Init(SDL_INIT_EVENTS) || !tvnet::init()) return 2;
  av_log_set_level(AV_LOG_FATAL);
  struct Run { size_t index; uint64_t began, playing = 0; std::unique_ptr<tv::Session> s; };
  std::vector<Run> runs; std::vector<std::unique_ptr<tv::Session>> old;
  std::map<std::string, int> totals;
  while (next < list.size() || !runs.empty()) {
    while (runs.size() < parallel && next < list.size()) {
      auto& c = list[next];
      runs.push_back({next, SDL_GetTicks(), 0, std::make_unique<tv::Session>(tvnet::Request{c.url, c.agent, c.referrer}, nullptr, 2)}); ++next;
    }
    for (size_t i = 0; i < runs.size();) {
      auto& r = runs[i]; auto& s = *r.s;
      if (auto frame = s.update(SDL_GetTicksNS())) s.recycle(std::move(frame));
      uint64_t now = SDL_GetTicks();
      if (!r.playing && s.state == tv::State::Playing) r.playing = now;
      bool done = s.state == tv::State::Failed || s.state == tv::State::Ended;
      if (!done && now - r.began < (r.playing ? r.playing - r.began + seconds * 1000 : 30000)) { ++i; continue; }
      std::string result = r.playing ? "TOCA" : s.problem() == tv::Problem::None ? "sem imagem em 30 s" : tv::problemText(s.problem());
      ++totals[result];
      std::printf("%-34.34s %-52s", list[r.index].name.c_str(), result.c_str());
      if (r.playing) std::printf(" %dx%d inicio %.1fs quadros %u perdidos %u paradas %u saltos %u som %s pos %.1f", s.width.load(), s.height.load(), (r.playing - r.began) / 1000.0,
                                 s.shown, s.dropped, s.stalls, s.jumps.load(), s.hasAudio ? "sim" : s.soundUnsupported ? "NAO SUPORTADO" : "nao", s.position());
      else std::printf(" [%s]", s.detail().c_str());
      std::printf("\n"); std::fflush(stdout);
      s.cancel(); old.push_back(std::move(r.s)); runs.erase(runs.begin() + (long)i);
    }
    old.erase(std::remove_if(old.begin(), old.end(), [](auto& s) { return s->finished(); }), old.end());
    SDL_Delay(5);
  }
  old.clear();
  for (auto& t : totals) std::printf("%4d  %s\n", t.second, t.first.c_str());
  SDL_Quit();
  return 0;
}
