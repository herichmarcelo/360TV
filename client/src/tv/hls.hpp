// Leitura das playlists HLS (.m3u8). Só texto: sem rede.
#pragma once
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

#include "tv/m3u.hpp"

namespace hls {
using tv::starts;
using tv::trim;

struct Variant { std::string url, codecs, audio; int width = 0, height = 0; double fps = 0; long long bandwidth = 0; };
struct Master { std::vector<Variant> variants; std::vector<std::string> splitAudio; };  // splitAudio: grupos com áudio em playlist própria
struct Segment { std::string url; double duration = 0; std::string keyUrl, iv; };
enum class Trouble { None, Empty, Drm, Fmp4, ByteRange };
struct Media { long long first = 0; double target = 6; bool ended = false; Trouble trouble = Trouble::None; std::vector<Segment> segments; long long last() const { return first + (long long)segments.size() - 1; } };

// Atributo de uma linha #EXT-X-...:A=1,B="x,y"
inline std::string attribute(std::string_view line, std::string_view key) {
  size_t at = line.find(':');
  if (at == std::string_view::npos) return {};
  for (++at; at < line.size();) {
    size_t eq = line.find('=', at);
    if (eq == std::string_view::npos) break;
    auto name = trim(line.substr(at, eq - at));
    std::string_view value;
    size_t next;
    if (eq + 1 < line.size() && line[eq + 1] == '"') {
      size_t close = line.find('"', eq + 2);
      if (close == std::string_view::npos) break;
      value = line.substr(eq + 2, close - eq - 2); next = line.find(',', close);
    } else { next = line.find(',', eq); value = trim(line.substr(eq + 1, next == std::string_view::npos ? next : next - eq - 1)); }
    if (name == key) return std::string(value);
    if (next == std::string_view::npos) break;
    at = next + 1;
  }
  return {};
}
inline std::string resolve(const std::string& base, std::string_view ref) {
  auto scheme = tv::lower(ref.substr(0, 8));
  if (starts(scheme, "http://") || starts(scheme, "https://")) return std::string(ref);
  size_t host = base.find("://");
  if (host == std::string::npos || ref.empty()) return {};
  if (starts(ref, "//")) return base.substr(0, host + 1) + std::string(ref);
  auto path = std::string_view(base).substr(0, base.find_first_of("?#"));
  if (ref.front() == '?') return std::string(path) + std::string(ref);
  size_t root = path.find('/', host + 3);
  std::string origin(path.substr(0, root));
  if (ref.front() == '/') return origin + std::string(ref);
  if (root == std::string_view::npos) return origin + "/" + std::string(ref);
  return std::string(path.substr(0, path.rfind('/') + 1)) + std::string(ref);
}
template <class F> void lines(std::string_view text, F&& each) {
  while (!text.empty()) {
    size_t eol = text.find('\n');
    auto line = trim(text.substr(0, eol));
    text = eol == std::string_view::npos ? std::string_view{} : text.substr(eol + 1);
    if (!line.empty()) each(line);
  }
}
inline bool isMaster(std::string_view text) { return text.find("#EXT-X-STREAM-INF") != std::string_view::npos; }

inline Master parseMaster(std::string_view text, const std::string& base) {
  Master out;
  Variant next; bool open = false;
  lines(text, [&](std::string_view line) {
    if (starts(line, "#EXT-X-MEDIA:")) {
      if (attribute(line, "TYPE") == "AUDIO" && !attribute(line, "URI").empty()) out.splitAudio.push_back(attribute(line, "GROUP-ID"));
    } else if (starts(line, "#EXT-X-STREAM-INF:")) {
      next = {}; open = true;
      next.codecs = tv::lower(attribute(line, "CODECS")); next.audio = attribute(line, "AUDIO");
      std::sscanf(attribute(line, "RESOLUTION").c_str(), "%dx%d", &next.width, &next.height);
      next.fps = std::atof(attribute(line, "FRAME-RATE").c_str()); next.bandwidth = std::atoll(attribute(line, "BANDWIDTH").c_str());
    } else if (open && line.front() != '#') {
      next.url = resolve(base, line);
      if (!next.url.empty()) out.variants.push_back(next);
      open = false;
    }
  });
  return out;
}
enum class Choice { Ok, NoVideo, SplitAudio };
// O melhor até 720p e 30 fps, que é o alvo do 360; acima disso, só o menor disponível.
inline Choice choose(const Master& master, Variant& out) {
  bool split = false;
  double best = -1e18;
  for (const auto& v : master.variants) {
    if (!v.codecs.empty() && v.codecs.find("avc") == std::string::npos) continue;  // H.265, AV1 ou só áudio
    if (v.height > 1088) continue;
    if (!v.audio.empty() && std::find(master.splitAudio.begin(), master.splitAudio.end(), v.audio) != master.splitAudio.end()) { split = true; continue; }
    double score = v.height == 0 ? 1 : v.height <= 720 ? 1000 + v.height : -v.height;
    if (v.fps > 31) score -= .5;
    score += std::min<double>(v.bandwidth, 9e6) / 1e8;
    if (score > best) { best = score; out = v; }
  }
  return best > -1e18 ? Choice::Ok : split ? Choice::SplitAudio : Choice::NoVideo;
}
inline Media parseMedia(std::string_view text, const std::string& base) {
  Media out;
  double duration = 0;
  std::string keyUrl, iv;
  lines(text, [&](std::string_view line) {
    if (starts(line, "#EXT-X-MEDIA-SEQUENCE:")) out.first = std::atoll(std::string(line.substr(22)).c_str());
    else if (starts(line, "#EXT-X-TARGETDURATION:")) out.target = std::clamp(std::atof(std::string(line.substr(22)).c_str()), 1.0, 30.0);
    else if (starts(line, "#EXT-X-ENDLIST")) out.ended = true;
    else if (starts(line, "#EXT-X-MAP:")) out.trouble = Trouble::Fmp4;
    else if (starts(line, "#EXT-X-BYTERANGE:")) out.trouble = Trouble::ByteRange;
    else if (starts(line, "#EXT-X-KEY:")) {
      auto method = attribute(line, "METHOD"), format = attribute(line, "KEYFORMAT");
      keyUrl.clear(); iv.clear();
      if (method == "AES-128" && (format.empty() || format == "identity")) {
        keyUrl = resolve(base, attribute(line, "URI")); iv = attribute(line, "IV");
        if (keyUrl.empty()) out.trouble = Trouble::Drm;
      } else if (method != "NONE") out.trouble = Trouble::Drm;  // proteção comercial: não é para este player
    } else if (starts(line, "#EXTINF:")) duration = std::atof(std::string(line.substr(8)).c_str());
    else if (line.front() != '#') {
      out.segments.push_back({resolve(base, line), duration, keyUrl, iv});
      duration = 0;
    }
  });
  if (out.segments.empty() && out.trouble == Trouble::None) out.trouble = Trouble::Empty;
  return out;
}
// IV explícito em hexadecimal ou, sem ele, o número do segmento.
inline bool vectorFor(const Segment& s, long long sequence, unsigned char out[16]) {
  std::fill(out, out + 16, (unsigned char)0);
  if (s.iv.empty()) { for (int i = 0; i < 8; ++i) out[15 - i] = (unsigned char)((unsigned long long)sequence >> (8 * i)); return true; }
  auto hex = tv::lower(s.iv);
  if (!starts(hex, "0x") || hex.size() > 34) return false;
  int at = 31;
  for (size_t i = hex.size(); i > 2; --i, --at) {
    char c = hex[i - 1];
    int n = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
    if (n < 0) return false;
    out[at / 2] |= (unsigned char)(at % 2 ? n : n << 4);
  }
  return true;
}
}  // namespace hls
