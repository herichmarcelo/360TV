#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#include "stb_image.h"
#include "tv/logo_image.hpp"
#include <cstdio>
#include <cstring>

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FALHOU linha %d: %s\n", __LINE__, #x); ++failures; } } while (0)

int main() {
  using namespace logo;
  CHECK(address("https://upload.wikimedia.org/wikipedia/commons/c/ce/A_B.svg") == "https://upload.wikimedia.org/wikipedia/commons/thumb/c/ce/A_B.svg/250px-A_B.svg.png");
  CHECK(address("https://upload.wikimedia.org/wikipedia/commons/c/ce/A.png") == "https://upload.wikimedia.org/wikipedia/commons/c/ce/A.png");
  CHECK(address("https://x.com/a.svg") == "https://x.com/a.svg");
  CHECK(address("") == "");
  auto make = [](int w, int h, int bx, int by, int bw, int bh, uint8_t v) {
    std::vector<uint8_t> px((size_t)w * h * 4, 0);
    for (int y = by; y < by + bh; ++y) for (int x = bx; x < bx + bw; ++x) { auto* p = &px[((size_t)y * w + x) * 4]; p[0] = p[1] = p[2] = v; p[3] = 255; }
    return px;
  };
  Image i;
  auto px = make(1000, 1000, 300, 400, 320, 200, 200);  // borda vazia em volta: tem de sumir
  CHECK(reduce(px.data(), 1000, 1000, i) && i.opaque && i.rgba.size() == size_t(W) * H * 4);
  CHECK(i.rgba[3] == 255 && i.rgba[0] == 200 && i.rgba[i.rgba.size() - 1] == 255);
  px = make(400, 100, 0, 0, 400, 100, 90);  // largo: centralizado
  CHECK(reduce(px.data(), 400, 100, i) && i.rgba[3] == 0 && i.rgba[(size_t(H / 2) * W) * 4 + 3] == 255 && i.rgba[0] == 90);
  px = make(4, 4, 0, 0, 4, 4, 90);
  CHECK(reduce(px.data(), 4, 4, i) && i.rgba[(size_t(H / 2) * W + W / 2) * 4 + 3] == 255 && i.rgba[(size_t(H / 2) * W) * 4 + 3] == 0);
  px = make(128, 80, 0, 0, 40, 80, 5);  // letras pretas sobre transparente pedem fundo claro
  for (int y = 0; y < 80; ++y) { auto* p = &px[((size_t)y * 128 + 127) * 4]; p[3] = 255; }
  CHECK(reduce(px.data(), 128, 80, i) && i.lightTile && !i.opaque);
  px = make(300, 300, 0, 0, 200, 300, 77);  // capa em pé preenche; deitada aparece inteira
  CHECK(reduce(px.data(), 300, 300, i, posterW, posterH, true) && i.fills && i.rgba.size() == size_t(posterW) * posterH * 4 && i.rgba[3] == 255 && i.rgba[0] == 77);
  px = make(300, 100, 0, 0, 300, 100, 77);
  CHECK(reduce(px.data(), 300, 100, i, posterW, posterH, true) && i.fills && i.rgba[3] == 255);
  for (int y = 20; y < 80; ++y) for (int x = 20; x < 280; ++x) px[((size_t)y * 300 + x) * 4 + 3] = 0;  // logo vazado
  CHECK(reduce(px.data(), 300, 100, i, posterW, posterH, true) && !i.fills && i.rgba[3] == 0);
  CHECK(address("https://image.tmdb.org/t/p/original/a.jpg") == "https://image.tmdb.org/t/p/w342/a.jpg");
  px = make(10, 10, 0, 0, 0, 0, 0);
  CHECK(!reduce(px.data(), 10, 10, i));
  CHECK(!decode("", i) && !decode("<svg></svg>", i));
  std::printf(failures ? "%d falhas\n" : "logos: tudo certo\n", failures);
  return failures != 0;
}
