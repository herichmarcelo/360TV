#include "tv/catalog.hpp"
#include <cstdio>

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FALHOU linha %d: %s\n", __LINE__, #x); ++failures; } } while (0)

int main() {
  using namespace tv;
  auto name = [](const char* raw, const char* title, int year, const char* quality) {
    auto p = parseName(raw);
    if (p.title != title || p.year != year || p.quality != quality || p.number) { std::printf("FALHOU \"%s\" -> \"%s\" %d \"%s\" e%d\n", raw, p.title.c_str(), p.year, p.quality.c_str(), p.number); ++failures; }
  };
  name("Matrix (1999)", "Matrix", 1999, "");
  name("Duna: Parte Dois (2024) [4K]", "Duna: Parte Dois", 2024, "4K");
  name("Duna - 2021 FHD", "Duna", 2021, "Full HD");
  name("Blade Runner 2049", "Blade Runner 2049", 0, "");
  name("Blade Runner 2049 (2017) LEG", "Blade Runner 2049", 2017, "LEG");
  name("1917", "1917", 0, "");
  name("2012 (2009)", "2012", 2009, "");
  name("Se7en [L]", "Se7en", 0, "LEG");
  name("O Auto da Compadecida (Nacional)", "O Auto da Compadecida", 0, "");
  name("(500) Dias com Ela", "(500) Dias com Ela", 0, "");
  name("Homem-Aranha", "Homem-Aranha", 0, "");
  name("Missão: Impossível - Efeito Fallout (2018)", "Missão: Impossível - Efeito Fallout", 2018, "");
  name("HD", "HD", 0, "");
  auto episode = [](const char* raw, const char* title, int s, int n, const char* ep) {
    auto p = parseName(raw);
    if (p.title != title || p.season != s || p.number != n || p.episode != ep) { std::printf("FALHOU \"%s\" -> \"%s\" s%d e%d \"%s\"\n", raw, p.title.c_str(), p.season, p.number, p.episode.c_str()); ++failures; }
  };
  episode("Dark S01E02", "Dark", 1, 2, "");
  episode("Dark (2017) S01 E02 - Mentiras", "Dark", 1, 2, "Mentiras");
  episode("Os Simpsons T35E10 [HD]", "Os Simpsons", 35, 10, "");
  episode("Chaves 1x02 O Festival", "Chaves", 1, 2, "O Festival");
  episode("One Piece S1E1015", "One Piece", 1, 1015, "");
  episode("Friends T1:E03", "Friends", 1, 3, "");
  CHECK(genre("FILMES | AÇÃO") == "AÇÃO" && genre("Séries - Drama") == "Drama" && genre("SÉRIES | FICÇÃO") == "FICÇÃO" && genre("Filmes") == "Filmes" && genre("Cinema") == "Cinema" && genre("VOD: Terror;x") == "Terror");
  auto list = parseM3u("#EXTM3U\n#EXTINF:-1,Canal Filmes 1x02\nhttp://a/live/1.m3u8\n#EXTINF:5400 group-title=\"Filmes | Drama\",Filme A (2001)\nhttp://a/movie/u/p/7.mp4?t=1\n"
      "#EXTINF:-1,Dark S01E02\nhttp://a/series/u/p/2.mkv\n#EXTINF:-1 tvg-logo=\"http://p\",DARK S01E01\nhttp://a/series/u/p/1.mkv\n#EXTINF:-1,Dark S02E01\nhttp://a/x.mp4\n#EXTINF:-1,TS\nhttp://a/9.ts\n");
  auto c = buildCatalog(list);
  CHECK(c.live.size() == 2 && c.movies.size() == 1 && c.series.size() == 1);
  if (failures == 0) {
    CHECK(c.movies[0].name == "Filme A" && c.movies[0].group == "Drama" && list.channels[1].seconds == 5400 && list.channels[1].vod && !list.channels[0].vod);
    auto& s = c.series[0];
    CHECK(s.items.size() == 3 && s.items[0].index == 3 && s.items[1].index == 2 && s.items[2].season == 2 && s.poster == "http://p");
  }
  if (failures) std::printf("%d falhas\n", failures); else std::puts("catalogo: tudo certo");
  return failures != 0;
}
