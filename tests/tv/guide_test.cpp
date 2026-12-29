#include <cstdio>
#ifndef LOG
#define LOG(...) (std::printf(__VA_ARGS__), std::printf("\n"))
#endif
#include "tv/guide.hpp"

static int failures = 0, checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { std::printf("FALHOU linha %d: %s\n", __LINE__, #x); ++failures; } } while (0)
static std::string readAll(const char* path) { std::string s; if (FILE* f = std::fopen(path, "rb")) { char b[65536]; for (size_t n; (n = std::fread(b, 1, sizeof(b), f)) > 0;) s.append(b, n); std::fclose(f); } return s; }

// Sem argumentos: conferências. Com PASTA: abre cada .gz e compara com o arquivo sem .gz.
int main(int argc, char** argv) {
  using namespace tv;
  for (int i = 1; i < argc; ++i) {
    std::string zip = readAll((std::string(argv[i]) + ".gz").c_str()), plain = readAll(argv[i]);
    for (size_t cut : {size_t(1), size_t(7), size_t(1000), size_t(65536)}) {
      if (cut == 1 && zip.size() > 3000000) continue;
      std::string got; Gunzip z; z.sink = [&](const char* d, size_t n) { got.append(d, n); return true; };
      for (size_t at = 0; at < zip.size() && z.feed(zip.data() + at, std::min(cut, zip.size() - at)); at += cut) {}
      CHECK(!zip.empty() && z.done && !z.broken && got == plain);
    }
    std::string half; Gunzip z; z.sink = [&](const char* d, size_t n) { half.append(d, n); return true; };
    z.feed(zip.data(), zip.size() / 2); CHECK(!z.done);
    unsigned seed = 7; for (int k = 0; k < 200; ++k) {  // estragado: pode recusar, não pode quebrar
      std::string bad = zip.substr(0, 20000); for (int j = 0; j < 5; ++j) { seed = seed * 1103515245 + 12345; bad[10 + (seed >> 8) % (bad.size() - 10)] ^= char(1 << (seed >> 4 & 7)); }
      size_t total = 0; Gunzip b; b.sink = [&](const char*, size_t n) { return (total += n) < 50000000; }; b.feed(bad.data(), bad.size());
    }
  }
  CHECK(guideId("1001Noites.br@SD") == "1001noites.br" && guideId(" Globo.BR ") == "globo.br");
  CHECK(guideName("GLOBO São Paulo FHD [H265] (1080p)") == "globosaopaulo" && guideName("Globo Sao Paulo") == "globosaopaulo" && guideName("HD").empty() && guideName("SporTV 2") == "sportv2" && guideName("ÉPOCA") == "epoca");
  CHECK(guideName("TLC Latin America Brazil") == "tlc" && guideName("MTV Latin America") == "mtvlatinamerica" && guideName("TV Brasil") == "tvbrasil" && guideName("Travel Box Brazil") == "travelbox" && guideName("Brazil") == "brazil" && guideName("Pluto TV Anime BR") == "plutotvanime" && guideName("A&E Latin America Brazil") == guideName("A&E"));
  { Guide a, b, c; a.alias = {{"band", "vazio"}}; a.shows["x"] = {{1, 2, "A", ""}}; a.count = 1; b.alias = {{"band", "b"}}; b.shows["b"] = {{1, 2, "B", ""}}; b.shows["x"] = {{1, 3, "outro", ""}, {3, 4, "mais", ""}};
    mergeGuide(c, std::move(a)); mergeGuide(c, std::move(b)); CHECK(c.alias["band"] == "b" && c.count == 2 && c.shows["x"].size() == 1 && c.shows["x"][0].title == "A"); }
  CHECK(streamId("http://s/live/u/p/123.ts") == "123" && streamId("http://s/live/u/p/9") == "9");
  CHECK(xmltvTime("20261229143000 -0300") == 1798565400 && xmltvTime("20261229173000") == 1798565400 && xmltvTime("20261229173000 +0000") == 1798565400 && xmltvTime("202612291730") == 1798565400);
  CHECK(xmltvTime("") == 0 && xmltvTime("ontem") == 0 && xmltvTime("20261399000000") == 0 && epochOf(1970, 1, 1, 0, 0, 0) == 0 && epochOf(2024, 2, 29, 0, 0, 0) == 1709164800);
  CHECK(base64("Sm9ybmFsIGRhIE5vaXRl") == "Jornal da Noite" && base64("w6k=") == "é" && base64("").empty());
  CHECK(unescape("Tom &amp; Jerry &#233; &#xE9; &quot;a&quot; & b &x;") == "Tom & Jerry é é \"a\" & b &x;");

  long long now = 1798565400;
  std::string xml = "\xEF\xBB\xBF<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!DOCTYPE tv SYSTEM \"xmltv.dtd\">\n<!-- a > b <channel id=\"x\"> -->\n<tv date='2026'>\n"
    "<channel id=\"Cultura.br\"><display-name>TV Cultura</display-name><icon src=\"http://a/b.png\"/></channel>\n<channel id=\"77\"><display-name lang=\"pt\">Canal  Séte</display-name><display-name>7</display-name></channel><channel id=\"fora\"><display-name>Outro</display-name></channel>\n"
    "<programme start=\"20261229160000 +0000\" stop=\"20261229170000 +0000\" channel=\"cultura.br\"><title>Já acabou</title></programme>\n"
    "<programme start=\"20261229180000 +0000\" stop=\"20261229190000 +0000\" channel=\"Cultura.br\"><title lang=\"pt\">Depois</title><title lang=\"en\">Later</title></programme>\n"
    "<programme channel='Cultura.br' start='20261229140000 -0300' stop='20261229150000 -0300'><title>Agora &amp; j&#225;</title><sub-title>x</sub-title><desc><![CDATA[Texto <b>com</b> & marca]]></desc><category>News</category></programme>\n"
    "<programme start=\"20261229170000\" channel=\"77\"><title>Sem fim</title><desc/></programme><programme start=\"20261229174500\" channel=\"77\"><title>Seguinte</title></programme>\n"
    "<programme start=\"20261229170000\" stop=\"20261229180000\" channel=\"fora\"><title>Nada</title></programme><programme start=\"20270115170000\" stop=\"20270115180000\" channel=\"77\"><title>Longe</title></programme></tv>";
  GuideWants w; w.ids = {"cultura.br"}; w.names = {"canalsete", "tvcultura"};
  for (size_t cut : {1, 3, 64, 100000}) {
    Guide g; XmltvReader r(g, w, now, now + 36 * 3600);
    for (size_t i = 0; i < xml.size(); i += cut) r.feed(xml.data() + i, std::min(cut, xml.size() - i));
    for (auto& s : g.shows) tidy(s.second);
    auto& c = g.shows["cultura.br"]; auto& s = g.shows["77"];
    CHECK(r.any && !r.wrong && g.shows.size() == 2 && c.size() == 2 && s.size() == 2 && g.alias["canalsete"] == "77");
    if (c.size() == 2 && s.size() == 2) {
      CHECK(c[0].title == "Agora & já" && c[0].text == "Texto <b>com</b> & marca" && c[0].start == now - 1800 && c[0].stop == now + 1800 && c[1].title == "Depois");
      CHECK(s[0].title == "Sem fim" && s[0].stop == s[1].start && s[1].stop == s[1].start + 3600);
    }
    g.mark = "m"; g.fetched = now;
    std::string path = "/tmp/360tv-guide-test.txt"; Guide b, o;
    CHECK(saveGuide(path, g) && readGuide(path, "m", now, b) && b.shows["cultura.br"].size() == 2 && b.shows["cultura.br"][0].text == c[0].text && b.alias["canalsete"] == "77" && b.count == 4);
    CHECK(!readGuide(path, "outra", now, o) && o.shows.empty());
    std::string part = readAll(path.c_str()); part.resize(part.size() - 3); if (FILE* f = std::fopen(path.c_str(), "wb")) { std::fwrite(part.data(), 1, part.size(), f); std::fclose(f); }
    Guide c2; CHECK(!readGuide(path, "m", now, c2));  // cópia cortada não vale
    std::remove(path.c_str());
  }
  { Guide g; XmltvReader r(g, w, now, now + 1); std::string h = "<html><body>erro</body></html>"; r.feed(h.data(), h.size()); CHECK(r.wrong && !r.any); }
  { Guide g; XmltvReader r(g, w, now, now + 1); std::string h(200, 'x'); r.feed(h.data(), h.size()); CHECK(r.wrong); }
  { Guide g; XmltvReader r(g, w, now, now + 9999); std::string h = "<?xml version='1.0' encoding='ISO-8859-1'?><tv><programme start='20261229170000' stop='20261229180000' channel='cultura.br'><title>A\xE7\xE3o</title></programme></tv>"; r.feed(h.data(), h.size()); CHECK(g.shows["cultura.br"].size() == 1 && g.shows["cultura.br"][0].title == "Ação"); }
  std::string js = R"({"epg_listings":[{"id":"1","title":"Sm9ybmFsIGRhIE5vaXRl","description":"w6k=","start":"2026-12-29 14:00:00","end":"x","start_timestamp":"1798563600","stop_timestamp":"1798567200"},{"title":"","start_timestamp":1,"stop_timestamp":2}]})";
  ShortReader sr; for (char ch : js) sr.json.feed(&ch, 1);
  CHECK(sr.json.done && sr.out.size() == 1 && sr.out[0].title == "Jornal da Noite" && sr.out[0].text == "é" && sr.out[0].stop == 1798567200);
  { ShortReader e; std::string s = R"({"epg_listings":[]})"; e.json.feed(s.data(), s.size()); CHECK(e.json.done && e.out.empty()); }
  if (failures) std::printf("%d falhas\n", failures); else std::printf("guia: %d conferências, tudo certo\n", checks);
  return failures != 0;
}
