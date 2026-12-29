#include "tv/hls.hpp"
#include "tv/player.hpp"
#include <cstdio>

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FALHOU linha %d: %s\n", __LINE__, #x); ++failures; } } while (0)

int main() {
  using namespace hls;
  const std::string base = "https://h.com/a/b/list.m3u8?t=1/2";
  CHECK(resolve(base, "seg.ts") == "https://h.com/a/b/seg.ts");
  CHECK(resolve(base, "/x.ts?k=1") == "https://h.com/x.ts?k=1");
  CHECK(resolve(base, "//cdn.com/x.ts") == "https://cdn.com/x.ts");
  CHECK(resolve(base, "?z=2") == "https://h.com/a/b/list.m3u8?z=2");
  CHECK(resolve(base, "HTTP://o/x") == "HTTP://o/x");
  CHECK(resolve("http://h.com", "x.ts") == "http://h.com/x.ts");
  CHECK(attribute("#EXT-X-KEY:METHOD=AES-128,URI=\"k?a=1,b=2\",IV=0x1", "URI") == "k?a=1,b=2");
  CHECK(attribute("#EXT-X-KEY:METHOD=AES-128,URI=\"k?IV=9\",IV=0x1", "IV") == "0x1");

  auto pick = [&](const char* text) { Variant v; auto c = choose(parseMaster(text, base), v); return std::make_pair(c, v.height); };
  CHECK(pick("#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=5000000,RESOLUTION=1920x1080,CODECS=\"avc1.64,mp4a.40\"\na\n"
             "#EXT-X-STREAM-INF:BANDWIDTH=2000000,RESOLUTION=1280x720\nb\n#EXT-X-STREAM-INF:RESOLUTION=640x360\nc\n") == std::make_pair(Choice::Ok, 720));
  CHECK(pick("#EXT-X-STREAM-INF:RESOLUTION=1920x1080\na\n") == std::make_pair(Choice::Ok, 1080));
  CHECK(pick("#EXT-X-STREAM-INF:RESOLUTION=1280x720,CODECS=\"hvc1.1\"\na\n").first == Choice::NoVideo);
  CHECK(pick("#EXT-X-MEDIA:TYPE=AUDIO,GROUP-ID=\"g\",URI=\"x\"\n#EXT-X-STREAM-INF:RESOLUTION=1280x720,AUDIO=\"g\"\na\n").first == Choice::SplitAudio);

  auto m = parseMedia("#EXTM3U\r\n#EXT-X-TARGETDURATION:6\r\n#EXT-X-MEDIA-SEQUENCE:41\r\n#EXT-X-KEY:METHOD=AES-128,URI=\"k\"\r\n#EXTINF:5.5,\r\ns1.ts\r\n"
                      "#EXT-X-KEY:METHOD=NONE\r\n#EXTINF:6,\r\ns2.ts\r\n", base);
  CHECK(m.trouble == Trouble::None && m.first == 41 && m.last() == 42 && !m.ended && m.segments[0].duration == 5.5);
  CHECK(m.segments[0].keyUrl == "https://h.com/a/b/k" && m.segments[1].keyUrl.empty());
  CHECK(parseMedia("#EXT-X-KEY:METHOD=SAMPLE-AES,URI=\"skd://x\"\n#EXTINF:1,\na\n", base).trouble == Trouble::Drm);
  CHECK(parseMedia("#EXT-X-MAP:URI=\"i.mp4\"\n#EXTINF:1,\na\n", base).trouble == Trouble::Fmp4);
  CHECK(parseMedia("#EXTM3U\n", base).trouble == Trouble::Empty);
  unsigned char iv[16];
  CHECK(vectorFor({}, 0x0102, iv) && iv[15] == 2 && iv[14] == 1 && iv[0] == 0);
  Segment s; s.iv = "0x0f000000000000000000000000000001";
  CHECK(vectorFor(s, 5, iv) && iv[0] == 0x0f && iv[15] == 1);
  s.iv = "0xzz"; CHECK(!vectorFor(s, 5, iv));

  // Salto de PTS: o vídeo salta antes do som, e os dois continuam na mesma linha.
  tv::Timeline t;
  CHECK(t.map(t.video, 100, .04) == 0);
  CHECK(std::fabs(t.map(t.audio, 100.02, .02) - .02) < 1e-6);
  CHECK(std::fabs(t.map(t.video, 100.04, .04) - .04) < 1e-6);
  CHECK(std::fabs(t.map(t.video, 5000, .04) - .08) < 1e-6);        // novo trecho
  CHECK(std::fabs(t.map(t.audio, 100.04, .02) - .04) < 1e-6);      // som ainda no antigo
  CHECK(std::fabs(t.map(t.audio, 4999.98, .02) - .06) < 1e-6);     // som entra no novo com o mesmo deslocamento
  CHECK(std::fabs(t.map(t.video, 5000.04, .04) - .12) < 1e-6);
  std::printf(failures ? "%d falhas\n" : "hls: tudo certo\n", failures);
  return failures != 0;
}
