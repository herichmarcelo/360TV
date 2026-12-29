// Do arquivo PNG/JPG para o tamanho da tela: corta a borda vazia, reduz por média e escolhe o fundo que dá contraste.
// Quem inclui já trouxe o stb_image.h.
#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace logo {
constexpr int W = 128, H = 80;           // logos
constexpr int posterW = 160, posterH = 240;  // capas
struct Image { std::vector<uint8_t> rgba; bool lightTile = false, opaque = false, fills = false; };

// SVG não abre aqui, mas a Wikimedia entrega o mesmo desenho em PNG.
inline std::string address(const std::string& url) {
  // Capas do TMDB vêm em "original" (até 24 MB abertas); 342 de largura sobra para a tela.
  if (size_t p = url.find("image.tmdb.org/t/p/"); p != std::string::npos) {
    p += 19; size_t end = url.find('/', p);
    if (end != std::string::npos) return url.substr(0, p) + "w342" + url.substr(end);
  }
  const std::string host = "https://upload.wikimedia.org/wikipedia/";
  if (url.size() < host.size() + 4 || url.compare(0, host.size(), host) || url.find("/thumb/") != std::string::npos) return url;
  std::string end = url.substr(url.size() - 4);
  if (end != ".svg" && end != ".SVG") return url;
  size_t project = url.find('/', host.size()), name = url.rfind('/');
  if (project == std::string::npos || name <= project) return url;
  return url.substr(0, project) + "/thumb" + url.substr(project) + "/250px-" + url.substr(name + 1) + ".png";
}

// cover: a imagem preenche a capa toda, cortando a sobra.
inline bool reduce(const uint8_t* px, int w, int h, Image& out, int W = logo::W, int H = logo::H, bool cover = false) {
  int x0 = w, y0 = h, x1 = -1, y1 = -1;
  for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) if (px[((size_t)y * w + x) * 4 + 3] > 12) { x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = y; }
  if (x1 < 0) return false;
  int cw = x1 - x0 + 1, ch = y1 - y0 + 1;
  // Foto deitada também preenche; logo com fundo transparente aparece inteiro.
  size_t clear = 0;
  if (cover) for (int y = y0; y <= y1; ++y) for (int x = x0; x <= x1; ++x) clear += px[((size_t)y * w + x) * 4 + 3] < 128;
  out.fills = cover && clear * 20 < (size_t)cw * ch;
  if (out.fills) {
    if (cw * H > ch * W) { int want = std::max(1, ch * W / H); x0 += (cw - want) / 2; cw = want; }
    else { int want = std::max(1, cw * H / W); y0 += (ch - want) / 2; ch = want; }
  }
  float scale = std::min({float(W) / cw, float(H) / ch, out.fills ? 100.f : 2.f});  // desenho minúsculo não estica sem limite
  int tw = std::clamp(int(cw * scale + .5f), 1, W), th = std::clamp(int(ch * scale + .5f), 1, H), ox = (W - tw) / 2, oy = (H - th) / 2;
  if (out.fills) { tw = W; th = H; ox = oy = 0; }
  out.rgba.assign((size_t)W * H * 4, 0);
  size_t solid = 0, dark = 0, light = 0; uint64_t mean[3] = {};
  for (int y = 0; y < th; ++y) for (int x = 0; x < tw; ++x) {
    int ax = x0 + int((int64_t)x * cw / tw), bx = std::max(ax + 1, x0 + int((int64_t)(x + 1) * cw / tw));
    int ay = y0 + int((int64_t)y * ch / th), by = std::max(ay + 1, y0 + int((int64_t)(y + 1) * ch / th));
    uint64_t c[3] = {}, a = 0;
    for (int sy = ay; sy < by; ++sy) for (int sx = ax; sx < bx; ++sx) {
      const uint8_t* p = px + ((size_t)sy * w + sx) * 4;
      a += p[3]; for (int k = 0; k < 3; ++k) c[k] += p[k] * p[3];
    }
    uint8_t* to = &out.rgba[((size_t)(oy + y) * W + ox + x) * 4];
    if (!a) continue;
    for (int k = 0; k < 3; ++k) to[k] = uint8_t(c[k] / a);
    to[3] = uint8_t(a / (uint64_t(bx - ax) * (by - ay)));
    if (to[3] > 128) {
      int l = (to[0] * 77 + to[1] * 150 + to[2] * 29) >> 8;
      ++solid; dark += l < 70; light += l > 190; for (int k = 0; k < 3; ++k) mean[k] += to[k];
    }
  }
  if (!solid) return false;
  // A cor escondida dos pontos vazios aparece na borda quando a imagem é reduzida de novo: usa a cor média.
  for (size_t i = 0; i < out.rgba.size(); i += 4) if (!out.rgba[i + 3]) for (int k = 0; k < 3; ++k) out.rgba[i + k] = uint8_t(mean[k] / solid);
  out.opaque = solid >= size_t(tw) * th * 97 / 100;
  out.lightTile = !out.opaque && dark * 4 > solid && dark > light;
  return true;
}
inline bool decode(const std::string& file, Image& out, int W = logo::W, int H = logo::H, bool cover = false) {
  int w = 0, h = 0, n = 0;
  auto* bytes = (const stbi_uc*)file.data();
  if (file.empty() || !stbi_info_from_memory(bytes, (int)file.size(), &w, &h, &n)) return false;
  if (w < 1 || h < 1 || w > 4096 || h > 4096 || (int64_t)w * h > 4000000) return false;  // 16 MB já abertos: o limite do console
  uint8_t* px = stbi_load_from_memory(bytes, (int)file.size(), &w, &h, &n, 4);
  if (!px) return false;
  bool ok = reduce(px, w, h, out, W, H, cover);
  stbi_image_free(px);
  return ok;
}
}  // namespace logo
