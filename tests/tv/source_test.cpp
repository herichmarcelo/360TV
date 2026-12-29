#include <cstdio>
#ifndef LOG
#define LOG(...) (std::printf(__VA_ARGS__), std::printf("\n"))
#endif
#include "tv/source.hpp"

static int failures = 0, checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { std::printf("FALHOU linha %d: %s\n", __LINE__, #x); ++failures; } } while (0)

int main() {
  using namespace tv;
  // JSON em pedaços de qualquer tamanho dá sempre o mesmo resultado.
  std::string text = "\xEF\xBB\xBF[{\"name\":\"A\\u00e7\\u00e3o \\ud83d\\ude00\",\"id\":7,\"n\":null,\"x\":{\"id\":9},\"l\":[1,2]},{\"name\":\"B\\\"\\/\",\"id\":\"8\"}]";
  for (size_t cut = 1; cut < text.size(); ++cut) {
    std::vector<std::map<std::string, std::string>> got;
    Rows r([&](auto& row) { got.push_back(row); });
    for (size_t i = 0; i < text.size(); i += cut) r.json.feed(text.data() + i, std::min(cut, text.size() - i));
    bool ok = r.json.done && !r.json.broken && got.size() == 2 && got[0]["name"] == "Ação 😀" && got[0]["id"] == "7" && got[0]["n"].empty() && got[1]["name"] == "B\"/" && got[1]["id"] == "8";
    if (!ok) { std::printf("FALHOU json com pedaço de %zu\n", cut); ++failures; break; }
  }
  ++checks;
  for (const char* bad : {"<html>oi</html>", "[}", "{\"a\":\"\\uZZZZ\"}"}) { JsonStream j; j.feed(bad, std::strlen(bad)); CHECK(j.broken); }
  { JsonStream j; j.feed("[{\"a\":1}", 8); CHECK(!j.done && !j.broken); }
  { std::string deep(500, '['); JsonStream j; j.feed(deep.data(), deep.size()); CHECK(j.broken); }

  CHECK(serverOf(" servidor.com:8080/ ") == "http://servidor.com:8080");
  CHECK(serverOf("HTTPS://s.com/get.php?username=a&password=b") == "HTTPS://s.com");
  CHECK(serverOf("http://s.com:80/painel/player_api.php") == "http://s.com:80/painel");
  CHECK(serverOf("").empty() && serverOf("http://").empty());
  SourceConfig c;
  CHECK(loginFrom("http://s.com:8080/get.php?username=jo%40o&password=a%26b&type=m3u_plus&output=ts", c) && c.user == "jo@o" && c.pass == "a&b" && c.server == "http://s.com:8080");
  CHECK(!loginFrom("http://s.com/lista.m3u?username=a&password=b", c) && !loginFrom("http://s.com/get.php?username=a", c));
  CHECK(encode("a b&/ç~") == "a%20b%26%2F%C3%A7~" && decode("%zz%4") == "%zz%4");

  c.kind = SourceConfig::Xtream; c.expires = 1800000000; c.connections = 2; c.updated = 5; c.mark = fingerprint(c); c.guide = "http://g/x.xml.gz";
  auto d = parseConfig(configText(c));
  CHECK(d.kind == c.kind && d.server == c.server && d.user == c.user && d.pass == c.pass && d.expires == c.expires && d.connections == 2 && d.guide == c.guide && d.mark == fingerprint(d));
  d.pass += "x"; CHECK(d.mark != fingerprint(d));
  auto pc = parseConfig("\xEF\xBB\xBF# nota\r\n Fonte = XTREAM \r\nservidor = s.com:80\r\nusuario=u\r\nsenha=a=b#c\r\n");
  CHECK(pc.kind == SourceConfig::Xtream && pc.server == "http://s.com:80" && pc.pass == "a=b#c");
  CHECK(parseConfig("fonte=m3u\n").kind == SourceConfig::File && parseConfig("").kind == SourceConfig::File);
  CHECK(shorten("aéé", 2) == "a…" && shorten("abc", 3) == "abc");
  CHECK(ratingOf("7.8") > 7.7 && ratingOf("99") == 0 && ratingOf("") == 0 && yearIn("em 2019-03-01") == 2019 && yearIn("") == 0);

  InfoReader r; r.show = "Dark"; r.base = "http://s/series/u/p/"; r.tail = "#serie-3";
  std::string info = R"({"seasons":[{"season_number":1}],"info":{"name":"Dark","plot":" Some\ngente. ","rating":"8.7","releaseDate":"2017-12-01","genre":"Drama","backdrop_path":["x"]},
    "episodes":{"2":[{"id":"21","episode_num":1,"title":"Dark - S02E01 - Volta","container_extension":"mkv","season":2,"info":{"duration_secs":3000,"movie_image":"http://i/1.jpg"}}],
    "1":[{"id":12,"episode_num":"2","title":"Dark S01E02","container_extension":"mp4","season":1,"info":[]},{"id":"11","episode_num":1,"title":"Segredos","season":1},{"id":"../x","episode_num":3,"title":"ruim","season":1}]}})";
  for (char ch : info) r.json.feed(&ch, 1);
  r.sort();
  auto& e = r.out.episodes;
  CHECK(r.json.done && e.size() == 3 && r.out.plot == "Some gente." && r.out.rating > 8.6 && r.out.year == 2017);
  if (e.size() == 3) {
    CHECK(e[0].channel.name == "Dark S01E01 - Segredos" && e[0].channel.url == "http://s/series/u/p/11.mp4#serie-3");
    CHECK(e[1].channel.name == "Dark S01E02" && e[2].season == 2 && e[2].channel.name == "Dark S02E01 - Volta" && e[2].channel.seconds == 3000 && e[2].channel.logo == "http://i/1.jpg");
  }
  // Ida e volta da cópia guardada.
  Playlist list;
  Channel a; a.name = "Filme \"X\", o 1"; a.url = "http://s/movie/u/p/1.mkv"; a.group = "Ação"; a.year = 1999; a.rating = 7.5; a.agent = "Meu UA"; a.seconds = 60;
  Channel s; s.name = "Dark (2017)"; s.url = "http://s/series/u/p/serie-3"; s.show = 3; s.plot = "Uma \"cidade\"\nestranha, enfim"; s.rating = 8.7;
  Channel l; l.name = "Canal"; l.url = "http://s/live/u/p/2.ts";
  list.channels = {a, s, l}; list.epgUrl = "http://g/a.xml,http://g/b.xml.gz";
  std::string path = "/tmp/360tv-source-test.m3u";
  CHECK(saveList(path, list));
  std::string saved; if (FILE* f = std::fopen(path.c_str(), "rb")) { char b[4096]; saved.assign(b, std::fread(b, 1, sizeof(b), f)); std::fclose(f); } std::remove(path.c_str());
  auto again = parseM3u(saved, 60000, true);
  auto cat = buildCatalog(again);
  CHECK(again.epgUrl == list.epgUrl && again.channels.size() == 3 && again.channels[0].name == a.name && again.channels[0].agent == "Meu UA" && again.channels[1].plot == "Uma 'cidade' estranha, enfim");
  CHECK(cat.live.size() == 1 && cat.movies.size() == 1 && cat.series.size() == 1 && cat.movies[0].year == 1999 && cat.series[0].show == 3 && cat.series[0].name == "Dark" && cat.series[0].year == 2017 && cat.series[0].star == 1);
  CHECK(parseM3u(saved).channels[1].show == 0);  // de fora ninguém marca série
  // Leitor aos pedaços, e o que não é lista.
  std::string m3u = "#EXTM3U\r\n#EXTINF:-1,A\r\nhttp://a/1\r\n#EXTINF:-1,B\nhttp://a/2";
  for (size_t cut = 1; cut < m3u.size(); ++cut) { M3uReader m; for (size_t i = 0; i < m3u.size(); i += cut) m.feed(std::string_view(m3u).substr(i, cut)); m.finish(); if (m.out.channels.size() != 2 || m.out.channels[1].name != "B") { std::printf("FALHOU m3u com pedaço de %zu\n", cut); ++failures; break; } }
  ++checks;
  { M3uReader m; CHECK(!m.feed("#EXTM3U\n#EXT-X-VERSION:3\n") && m.stream); }
  { M3uReader m; CHECK(!m.feed(std::string(70000, 'G')) && m.stream); }
  if (failures) std::printf("%d falhas\n", failures); else std::printf("fonte da lista: %d conferências, tudo certo\n", checks);
  return failures != 0;
}
