#include <cstdio>
#include "tv/search.hpp"
static int failures = 0, checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { std::printf("FALHOU linha %d: %s\n", __LINE__, #x); ++failures; } } while (0)
int main() {
  using namespace tv;
  CHECK(fold("Ação & Reação (HD)") == "acao reacao hd" && fold("ÀÉÎÕÜ çÑ") == "aeiou cn" && fold("  ").empty() && fold("--A--") == "a" && fold("Zoë’s") == "zoe s");
  CHECK(fold("A\xCC\x81gua") == "agua" && fold("Канал 1") == "Канал 1" && fold("\xC3") .empty());
  auto m = [](const char* n, const char* q) { return matchName(fold(n), fold(q)); };
  CHECK(m("SporTV 2 (1080p)", "sportv2") == 0 && m("SporTV2", "sportv 2") == 0 && m("Pluto SporTV 2", "sportv2") == 1);
  CHECK(m("Ação Total", "acao") == 0 && m("Pluto TV Filmes Ação", "acao pluto") == 1 && m("Reação", "acao") == 2);
  CHECK(m("A&E", "ae") == 0 && m("Canal A&E", "ae") == 1 && m("Band", "globo") == -1 && m("Band", "") == -1 && m("Band", "band news") == -1);
  CHECK(m("O Senhor dos Anéis", "aneis senhor") == 1 && m("O Senhor dos Anéis", "nhor an") == 2);
  CHECK(searchable("SBT Cuiaba (818p)") == "sbt cuiaba" && searchable("AWTV (1080i) [Geo-blocked] X") == "awtv x" && searchable("Canal (2)") == "canal 2" && searchable("ESPN (Brazil) (720p)") == "espn brazil");
  CHECK(searchable("[REC]") == "rec" && searchable("Aberto (720p") == "aberto 720p" && searchable("(1984)") == "1984");
  if (failures) std::printf("%d falhas\n", failures); else std::printf("busca: %d conferências, tudo certo\n", checks);
  return failures != 0;
}
