#include "tv/m3u.hpp"
#include <cstdio>
#include <fstream>
#include <iterator>

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FALHOU linha %d: %s\n", __LINE__, #x); ++failures; } } while (0)

int main(int argc, char** argv) {
  using namespace tv;
  auto p = parseM3u("\xEF\xBB\xBF#EXTM3U x-tvg-url=\"http://guia/epg.xml\"\r\n"
      "#EXTINF:-1 tvg-id=\"a.br\" tvg-logo=\"http://l/a.png\" group-title=\"Filmes, Séries\",Canal A, o melhor\r\n"
      "#EXTVLCOPT:http-user-agent=Meu Agente\r\n#EXTVLCOPT:http-referrer=http://r/\r\nhttp://s/a.m3u8\r\n"
      "\r\n#EXTINF:-1,Sem Atributos\n#EXTGRP:Notícias\nHTTPS://s/b.ts\n"
      "#EXTINF:-1,Endereço ruim\nfile:///etc/passwd\n#EXTINF:-1 tvg-logo=\"sem fim,Canal C\nhttp://s/c.m3u8");
  CHECK(p.epgUrl == "http://guia/epg.xml");
  CHECK(p.channels.size() == 3);
  CHECK(p.channels[0].name == "Canal A, o melhor");
  CHECK(p.channels[0].group == "Filmes, Séries");
  CHECK(p.channels[0].logo == "http://l/a.png" && p.channels[0].epg == "a.br");
  CHECK(p.channels[0].agent == "Meu Agente" && p.channels[0].referrer == "http://r/");
  CHECK(p.channels[0].url == "http://s/a.m3u8");
  CHECK(matches(p.channels[0], Kind::Movies) && matches(p.channels[0], Kind::Series) && !matches(p.channels[0], Kind::Sports));
  CHECK(p.channels[1].name == "Sem Atributos" && p.channels[1].group == "Notícias" && p.channels[1].agent.empty());
  CHECK(matches(p.channels[1], Kind::News));
  CHECK(p.channels[2].name == "Canal C" && p.channels[2].logo.empty());
  CHECK(parseM3u("").channels.empty());
  auto small = parseM3u("#EXTINF:-1,A\nhttp://a\n#EXTINF:-1,B\nhttp://b\n", 1);
  CHECK(small.channels.size() == 1 && small.truncated);
  for (int i = 1; i < argc; ++i) {
    std::ifstream f(argv[i], std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(f)), {});
    auto list = parseM3u(text);
    std::printf("%s: %zu canais\n", argv[i], list.channels.size());
    CHECK(!list.channels.empty());
  }
  std::printf(failures ? "%d falhas\n" : "m3u: tudo certo\n", failures);
  return failures != 0;
}
