// Guia de programação: XMLTV (com ou sem gzip) para listas M3U, e get_short_epg para o Xtream.
// Tudo é lido aos pedaços: um guia aberto passa de 100 MB, e o console tem 512.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <deque>
#include <unordered_map>
#include <unordered_set>

#include "tv/source.hpp"

namespace tv {
struct Programme { long long start = 0, stop = 0; std::string title, text; };
struct Guide {
  std::unordered_map<std::string, std::vector<Programme>> shows;  // por chave do canal, em ordem de horário
  std::unordered_map<std::string, std::string> alias;             // nome do canal -> chave, quando o id da lista não bate
  std::string mark; long long fetched = 0;
  size_t count = 0;
};

// ---------------------------------------------------------------- chaves
// "1001Noites.br@SD" e "1001noites.BR" são o mesmo canal.
inline std::string guideId(const std::string& id) { auto s = lower(trim(id)); return s.substr(0, s.find('@')); }
// "GLOBO SP FHD [H265] (1080p)" e "Globo SP" também, e "TLC Latin America Brazil" é "TLC".
inline std::string guideName(const std::string& name) {
  static const char* plain[][2] = {{"áàâãäÁÀÂÃÄ", "a"}, {"éèêëÉÈÊË", "e"}, {"íìîïÍÌÎÏ", "i"}, {"óòôõöÓÒÔÕÖ", "o"}, {"úùûüÚÙÛÜ", "u"}, {"çÇ", "c"}, {"ñÑ", "n"}};
  std::string flat; int deep = 0;
  for (size_t i = 0; i < name.size(); ++i) {
    char c = name[i];
    if (c == '(' || c == '[') { ++deep; flat += ' '; continue; }
    if (c == ')' || c == ']') { if (deep) --deep; continue; }
    if (deep) continue;
    if ((unsigned char)c >= 0xC0 && i + 1 < name.size()) {
      std::string two = name.substr(i, 2); bool known = false;
      for (auto& p : plain) if (size_t at = std::string(p[0]).find(two); at != std::string::npos && at % 2 == 0) { flat += p[1]; known = true; break; }
      if (known) { ++i; continue; }
      flat += c;
    } else flat += c >= 'A' && c <= 'Z' ? char(c + 32) : c;
  }
  std::string out, word; std::vector<std::string> words;
  auto flush = [&] { for (const char* skip : {"hd", "fhd", "sd", "uhd", "4k", "h264", "h265", "hevc", "br"}) if (word == skip) word.clear(); if (!word.empty()) words.push_back(word); word.clear(); };
  for (char c : flat) if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || (unsigned char)c >= 128 || c == '+') word += c; else flush();
  flush();
  if (words.size() > 1 && words.back() == "brazil") {
    words.pop_back();
    if (words.size() > 2 && words.back() == "america" && words[words.size() - 2] == "latin") words.resize(words.size() - 2);
  }
  for (auto& w : words) out += w;
  return out.size() < 2 ? std::string{} : out;
}
inline std::string streamId(const std::string& url) {
  size_t slash = url.rfind('/'), dot = slash == std::string::npos ? slash : url.find('.', slash);
  return slash == std::string::npos ? std::string{} : url.substr(slash + 1, dot == std::string::npos ? dot : dot - slash - 1);
}

// ---------------------------------------------------------------- datas e textos
inline long long epochOf(int y, int m, int d, int hh, int mm, int ss) {
  y -= m <= 2; long long era = (y >= 0 ? y : y - 399) / 400; unsigned yoe = unsigned(y - era * 400), doy = (153u * unsigned(m + (m > 2 ? -3 : 9)) + 2) / 5 + unsigned(d) - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return (era * 146097 + (long long)doe - 719468) * 86400 + hh * 3600 + mm * 60 + ss;
}
// "20261229143000 -0300"; sem fuso, vale UTC, como manda o XMLTV. 0 = não deu para ler.
inline long long xmltvTime(std::string_view s) {
  s = trim(s);
  size_t n = 0; while (n < s.size() && s[n] >= '0' && s[n] <= '9') ++n;
  if (n < 8 || n > 14) return 0;
  std::string d(s.substr(0, n)); d.resize(14, '0');
  auto part = [&](int at, int len) { return std::atoi(d.substr((size_t)at, (size_t)len).c_str()); };
  int month = part(4, 2), day = part(6, 2);
  if (month < 1 || month > 12 || day < 1 || day > 31) return 0;
  long long t = epochOf(part(0, 4), month, day, part(8, 2), part(10, 2), part(12, 2));
  auto zone = trim(s.substr(n));
  if (zone.size() >= 5 && (zone[0] == '+' || zone[0] == '-')) {
    std::string z; for (char c : zone.substr(1)) if (c >= '0' && c <= '9') z += c;
    if (z.size() >= 4) { int off = std::atoi(z.substr(0, 2).c_str()) * 3600 + std::atoi(z.substr(2, 2).c_str()) * 60; t -= zone[0] == '-' ? -off : off; }
  }
  return t;
}
inline std::string base64(const std::string& s) {
  std::string out; unsigned bits = 0; int have = 0;
  for (char c : s) {
    int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' || c == '-' ? 62 : c == '/' || c == '_' ? 63 : -1;
    if (v < 0) continue;
    bits = bits << 6 | unsigned(v); have += 6;
    if (have >= 8) { have -= 8; out += char(bits >> have & 255); }
  }
  return out;
}
inline void addUtf8(std::string& out, unsigned c) {
  if (c < 32) out += ' ';
  else if (c < 0x80) out += char(c);
  else if (c < 0x800) { out += char(0xC0 | c >> 6); out += char(0x80 | (c & 63)); }
  else if (c < 0x10000) { out += char(0xE0 | c >> 12); out += char(0x80 | (c >> 6 & 63)); out += char(0x80 | (c & 63)); }
  else if (c < 0x110000) { out += char(0xF0 | c >> 18); out += char(0x80 | (c >> 12 & 63)); out += char(0x80 | (c >> 6 & 63)); out += char(0x80 | (c & 63)); }
}
inline std::string unescape(std::string_view s) {
  std::string out;
  for (size_t i = 0; i < s.size(); ++i) {
    size_t end = s[i] == '&' ? s.find(';', i) : std::string_view::npos;
    if (end == std::string_view::npos || end - i > 10) { out += s[i]; continue; }
    std::string n(s.substr(i + 1, end - i - 1));
    if (n == "amp") out += '&'; else if (n == "lt") out += '<'; else if (n == "gt") out += '>'; else if (n == "quot") out += '"'; else if (n == "apos") out += '\''; else if (n == "nbsp") out += ' ';
    else if (n.size() > 1 && n[0] == '#') addUtf8(out, (unsigned)std::strtoul(n.c_str() + (n[1] == 'x' || n[1] == 'X' ? 2 : 1), nullptr, n[1] == 'x' || n[1] == 'X' ? 16 : 10));
    else { out += s[i]; continue; }
    i = end;
  }
  return out;
}

// ---------------------------------------------------------------- gzip aos pedaços
// Cada passo (um símbolo, um cabeçalho) ou cabe no que já chegou, ou é desfeito e espera o próximo pedaço.
class Gunzip {
public:
  std::function<bool(const char*, size_t)> sink;
  bool broken = false, done = false;
  bool feed(const char* d, size_t n) {
    if (broken) return false;
    if (done) return true;
    if (at > 65536) { in.erase(0, at); at = 0; }
    in.append(d, n);
    while (!done && !broken) {
      size_t a = at; uint64_t b = bits; int h = have; dry = false;
      size_t before = out.size();
      step();
      if (dry) { at = a; bits = b; have = h; out.resize(before); break; }
      if (out.size() >= 98304 && !flush(32768)) return false;
    }
    return !broken && (!done || flush(0));
  }

private:
  enum { Head, Block, Stored, Codes } state = Head;
  std::string in, out;   // out guarda os últimos 32 KB já entregues, que as cópias ainda usam
  size_t at = 0, given = 0, left = 0;
  uint64_t bits = 0; int have = 0;
  bool dry = false, last = false;
  struct Table { uint16_t fast[1024]; uint16_t count[16], symbol[288]; } lit, dist;

  bool flush(size_t keep) {
    if (out.size() > given && !sink(out.data() + given, out.size() - given)) return false;
    given = out.size();
    if (out.size() > keep) { size_t cut = out.size() - keep; out.erase(0, cut); given -= cut; }
    return true;
  }
  void fill() { while (have <= 56 && at < in.size()) { bits |= (uint64_t)(unsigned char)in[at++] << have; have += 8; } }
  unsigned get(int n) {
    if (!n) return 0;
    if (have < n) fill();
    if (have < n) { dry = true; return 0; }
    unsigned v = unsigned(bits & ((1ull << n) - 1)); bits >>= n; have -= n; return v;
  }
  static bool build(Table& t, const uint8_t* len, int n) {
    std::memset(&t, 0, sizeof(t));
    for (int i = 0; i < n; ++i) ++t.count[len[i]];
    t.count[0] = 0;
    int left = 1; for (int i = 1; i < 16; ++i) { left = (left << 1) - t.count[i]; if (left < 0) return false; }
    uint16_t offs[16] = {}, code[16] = {};
    for (int i = 1; i < 15; ++i) offs[i + 1] = uint16_t(offs[i] + t.count[i]);
    for (int i = 1, c = 0; i < 16; ++i) { c = (c + (i > 1 ? t.count[i - 1] : 0)) << 1; code[i] = uint16_t(c); }
    for (int i = 0; i < n; ++i) if (int l = len[i]) {
      t.symbol[offs[l]++] = uint16_t(i);
      unsigned c = code[l]++;
      if (l > 10) continue;
      unsigned r = 0; for (int k = 0; k < l; ++k) r |= (c >> k & 1) << (l - 1 - k);
      for (; r < 1024; r += 1u << l) t.fast[r] = uint16_t(i << 4 | l);
    }
    return true;
  }
  int symbol(const Table& t) {
    if (have < 15) fill();
    if (unsigned f = t.fast[bits & 1023]) {
      int l = int(f & 15);
      if (l > have) { dry = true; return 0; }
      bits >>= l; have -= l; return int(f >> 4);
    }
    int code = 0, first = 0, index = 0;
    for (int l = 1; l < 16; ++l) {
      if (l > have) { dry = true; return 0; }
      code |= int(bits >> (l - 1) & 1);
      int n = t.count[l];
      if (code - n < first) { bits >>= l; have -= l; return t.symbol[index + (code - first)]; }
      index += n; first = (first + n) << 1; code <<= 1;
    }
    broken = true; return 0;
  }
  void step() {
    if (state == Head) {
      unsigned a = get(8), b = get(8), method = get(8), flags = get(8);
      get(16); get(16); get(16);
      if (dry) return;
      if (a != 31 || b != 139 || method != 8 || flags & 0xE0) { broken = true; return; }
      if (flags & 4) for (unsigned n = get(16); n-- && !dry;) get(8);
      if (flags & 8) while (!dry && get(8)) {}
      if (flags & 16) while (!dry && get(8)) {}
      if (flags & 2) get(16);
      if (!dry) state = Block;
    } else if (state == Block) {
      if (last) { done = true; return; }
      unsigned final = get(1), type = get(2);
      if (dry) return;
      if (type == 0) {
        get(have & 7);
        unsigned n = get(16), check = get(16);
        if (dry) return;
        if ((n ^ 0xFFFF) != check) { broken = true; return; }
        left = n; state = Stored;
      } else if (type == 1) {
        uint8_t len[288 + 30];
        for (int i = 0; i < 288; ++i) len[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
        for (int i = 0; i < 30; ++i) len[288 + i] = 5;
        build(lit, len, 288); build(dist, len + 288, 30); state = Codes;
      } else if (type == 2) {
        int nl = int(get(5)) + 257, nd = int(get(5)) + 1, nc = int(get(4)) + 4;
        static const uint8_t order[] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        uint8_t len[320] = {};
        for (int i = 0; i < nc; ++i) len[order[i]] = uint8_t(get(3));
        if (dry) return;
        if (nl > 286 || nd > 30 || !build(lit, len, 19)) { broken = true; return; }
        std::memset(len, 0, sizeof(len));
        for (int i = 0; i < nl + nd;) {
          int s = symbol(lit);
          if (dry || broken) return;
          if (s < 16) { len[i++] = uint8_t(s); continue; }
          uint8_t v = s == 16 && i ? len[i - 1] : 0;
          if (s == 16 && !i) { broken = true; return; }
          int n = s == 16 ? 3 + int(get(2)) : s == 17 ? 3 + int(get(3)) : 11 + int(get(7));
          if (dry) return;
          if (i + n > nl + nd) { broken = true; return; }
          while (n--) len[i++] = v;
        }
        if (!len[256] || !build(lit, len, nl) || !build(dist, len + nl, nd)) { broken = true; return; }
        state = Codes;
      } else { broken = true; return; }
      last = final;
    } else if (state == Stored) {
      if (!left) { state = Block; return; }
      unsigned c = get(8);
      if (!dry) { out += char(c); --left; }
    } else {
      static const uint16_t base[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
      static const uint8_t extra[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
      static const uint16_t dbase[] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
      static const uint8_t dextra[] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
      int s = symbol(lit);
      if (dry || broken) return;
      if (s < 256) { out += char(s); return; }
      if (s == 256) { state = Block; return; }
      if ((s -= 257) > 28) { broken = true; return; }
      size_t n = base[s] + get(extra[s]);
      int d = symbol(dist);
      if (dry || broken) return;
      if (d > 29) { broken = true; return; }
      size_t back = dbase[d] + get(dextra[d]);
      if (dry) return;
      if (back > out.size()) { broken = true; return; }
      for (size_t from = out.size() - back; n--; ++from) { char c = out[from]; out += c; }
    }
  }
};

// ---------------------------------------------------------------- XMLTV
struct GuideWants { std::unordered_set<std::string> ids, names; };  // o que a lista em uso tem
class XmltvReader {
public:
  static constexpr size_t most = 60000;  // programas guardados: uns 15 MB no pior caso
  XmltvReader(Guide& out, const GuideWants& wants, long long from, long long to) : out(out), wants(wants), from(from), to(to) {}
  bool any = false, wrong = false;  // any = é mesmo um XMLTV; wrong = é outra coisa
  bool feed(const char* d, size_t n) {
    for (size_t i = 0; i < n; ++i) {
      char c = d[i];
      if (mode == Text) {
        if (c == '<') { mode = Tag; tag.clear(); quote = 0; }
        else if (keep && text.size() < 4096) text += c;
        else if (!any && (unsigned char)c > ' ' && ++junk > 64) { wrong = true; return false; }
      } else if (mode == Tag) {
        if (quote) { if (c == quote) quote = 0; }
        else if (c == '>') { mode = Text; element(); if (wrong) return false; continue; }
        else if (c == '"' || c == '\'') quote = c;
        if (tag.size() < 2048) tag += c;
        if (tag.size() == 3 && tag == "!--") { mode = Comment; tail.clear(); }
        else if (tag.size() == 8 && tag == "![CDATA[") { mode = Cdata; tail.clear(); }
        else if (tag.size() >= 2 && tag[0] == '!') quote = 0;
      } else {  // comentário ou CDATA: vai até o fim marcado
        tail += c;
        if (mode == Cdata && keep && text.size() < 4096) { if (c == '&') text += "&amp;"; else text += c; }
        if (tail.size() > 3) tail.erase(0, 1);
        if (tail == (mode == Cdata ? "]]>" : "-->")) { if (mode == Cdata && keep && text.size() >= 3) text.resize(text.size() - 3); mode = Text; }
      }
    }
    return true;
  }

private:
  Guide& out; const GuideWants& wants; long long from, to;
  enum { Text, Tag, Comment, Cdata } mode = Text;
  std::string tag, text, tail, channel; char quote = 0;
  bool keep = false, latin = false, inShow = false, inChannel = false; int junk = 0;
  Programme next;

  static std::string attr(std::string_view t, std::string_view key) {
    for (size_t p = t.find(key); p != std::string_view::npos; p = t.find(key, p + 1)) {
      if (!p || (unsigned char)t[p - 1] > ' ') continue;
      size_t e = p + key.size(); while (e < t.size() && t[e] == ' ') ++e;
      if (e >= t.size() || t[e] != '=') continue;
      ++e; while (e < t.size() && t[e] == ' ') ++e;
      if (e >= t.size() || (t[e] != '"' && t[e] != '\'')) continue;
      size_t end = t.find(t[e], e + 1);
      return end == std::string_view::npos ? std::string{} : unescape(t.substr(e + 1, end - e - 1));
    }
    return {};
  }
  std::string clean(size_t limit) {
    std::string s = text;
    if (latin) { std::string u; for (char c : s) addUtf8(u, (unsigned char)c); s = u; }
    return shorten(std::string(trim(unescape(s))), limit);
  }
  void element() {
    size_t end = 0; while (end < tag.size() && (unsigned char)tag[end] > ' ') ++end;
    std::string name = tag.substr(0, end);
    if (!name.empty() && name.back() == '/') name.pop_back();
    if (name == "?xml") { auto e = lower(attr(tag, "encoding")); latin = e == "iso-8859-1" || e == "windows-1252" || e == "latin1"; }
    else if (name == "tv") any = true;
    else if (!any) { if (name.empty() || (name[0] != '!' && name[0] != '?')) wrong = true; }
    else if (name == "channel") { channel = guideId(attr(tag, "id")); inChannel = true; }
    else if (name == "/channel") inChannel = false;
    else if (name == "programme") {
      channel = guideId(attr(tag, "channel"));
      next = {}; next.start = xmltvTime(attr(tag, "start")); next.stop = xmltvTime(attr(tag, "stop"));
      inShow = !channel.empty() && next.start && next.start < to && (!next.stop || (next.stop > from && next.stop > next.start)) && (next.stop || next.start > from - 6 * 3600) && out.count < most && (wants.ids.count(channel) || used.count(channel));
    } else if (name == "/programme") {
      if (inShow && !next.title.empty()) { out.shows[channel].push_back(std::move(next)); ++out.count; }
      inShow = false;
    } else if ((name == "display-name" && inChannel) || ((name == "title" || name == "desc") && inShow)) { keep = tag.back() != '/'; text.clear(); return; }
    else if (keep && name == "/display-name") {
      auto n = guideName(clean(200));
      if (!n.empty() && wants.names.count(n) && out.alias.emplace(n, channel).second) used.insert(channel);
    } else if (keep && name == "/title") { if (next.title.empty()) next.title = clean(120); }
    else if (keep && name == "/desc") { if (next.text.empty()) next.text = clean(300); }
    else return;  // marca no meio do texto: não encerra o campo
    keep = false; text.clear();
  }
  std::unordered_set<std::string> used;
};
// Ordena, tira repetidos e completa o fim que faltar com o começo do seguinte.
inline void tidy(std::vector<Programme>& v) {
  std::stable_sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.start < b.start; });
  v.erase(std::unique(v.begin(), v.end(), [](auto& a, auto& b) { return a.start == b.start; }), v.end());
  for (size_t i = 0; i < v.size(); ++i) {
    long long after = i + 1 < v.size() ? v[i + 1].start : 0;
    if (!v[i].stop) v[i].stop = after ? after : v[i].start + 3600;
    else if (after && v[i].stop > after) v[i].stop = after;
  }
}

// Junta outro guia: cada canal fica inteiro com a primeira fonte que tiver programas dele, e nome sem programa não vale.
inline void mergeGuide(Guide& into, Guide&& part) {
  for (auto& s : part.shows) if (!s.second.empty()) { auto& to = into.shows[s.first]; if (to.empty()) { into.count += s.second.size(); to = std::move(s.second); } }
  for (auto& a : part.alias) if (into.shows.count(a.second)) into.alias.emplace(a.first, a.second);
}

// ---------------------------------------------------------------- cópia no Xbox
inline bool saveGuide(const std::string& path, const Guide& guide) {
  return replaceFile(path, [&](FILE* f) {
    std::string row = "360TVGUIA1\t" + guide.mark + "\t" + std::to_string(guide.fetched) + "\n";
    for (auto& a : guide.alias) row += "A\t" + a.first + "\t" + a.second + "\n";
    for (auto& s : guide.shows) {
      row += "C\t" + s.first + "\n";
      for (auto& p : s.second) row += "P\t" + std::to_string(p.start) + "\t" + std::to_string(p.stop) + "\t" + p.title + "\t" + p.text + "\n";
      if (row.size() > 60000) { if (std::fwrite(row.data(), 1, row.size(), f) != row.size()) return false; row.clear(); }
    }
    row += "F\n";
    return std::fwrite(row.data(), 1, row.size(), f) == row.size();
  });
}
inline bool readGuide(const std::string& path, const std::string& mark, long long now, Guide& guide) {
  FILE* f = std::fopen(path.c_str(), "rb");
  if (!f) return false;
  std::string rest; char buf[16384]; bool first = true, good = true, end = false; std::vector<Programme>* into = nullptr;
  auto line = [&](std::string_view l) {
    std::string_view c[5]; int n = 0;
    while (n < 5) { size_t t = n == 4 ? std::string_view::npos : l.find('\t'); c[n++] = l.substr(0, t); if (t == std::string_view::npos) break; l.remove_prefix(t + 1); }
    if (first) { first = false; good = n == 3 && c[0] == "360TVGUIA1" && c[1] == mark; if (good) { guide.mark = mark; guide.fetched = std::atoll(std::string(c[2]).c_str()); } }
    else if (c[0] == "A" && n == 3) guide.alias.emplace(std::string(c[1]), std::string(c[2]));
    else if (c[0] == "C" && n == 2) into = &guide.shows[std::string(c[1])];
    else if (c[0] == "P" && n == 5 && into) {
      Programme p; p.start = std::atoll(std::string(c[1]).c_str()); p.stop = std::atoll(std::string(c[2]).c_str()); p.title = c[3]; p.text = c[4];
      if (p.stop > now) { into->push_back(std::move(p)); ++guide.count; }
    } else if (c[0] == "F") end = true;
  };
  for (size_t n; good && (n = std::fread(buf, 1, sizeof(buf), f)) > 0;) {
    rest.append(buf, n);
    size_t from = 0;
    for (size_t e; good && (e = rest.find('\n', from)) != std::string::npos; from = e + 1) line(std::string_view(rest).substr(from, e - from));
    rest.erase(0, from);
  }
  std::fclose(f);
  return good && end;
}

// Resposta do get_short_epg: título e descrição vêm em base64.
struct ShortReader {
  JsonStream json;
  std::vector<Programme> out;
  std::map<std::string, std::string> row;
  ShortReader() {
    json.value = [this](const std::string& v) { if (json.path.size() == 3 && json.path[0].key == "epg_listings") row[json.path[2].key] = v; };
    json.closed = [this] {
      if (json.path.size() != 3) return;
      Programme p; p.start = std::atoll(row["start_timestamp"].c_str()); p.stop = std::atoll(row["stop_timestamp"].c_str());
      p.title = shorten(std::string(trim(base64(row["title"]))), 120); p.text = shorten(std::string(trim(base64(row["description"]))), 300);
      if (p.start > 0 && p.stop > p.start && !p.title.empty() && out.size() < 200) out.push_back(std::move(p));
      row.clear();
    };
  }
};

// ---------------------------------------------------------------- rede
class GuideSource {
public:
  struct Answer { std::string key; bool ok; std::vector<Programme> shows; };
  std::atomic_bool gentle{false};  // com vídeo na tela, o guia baixa devagar para não tomar a rede
  std::atomic_bool loading{false};
  static constexpr long long fresh = 12 * 3600;

  void start(const std::string& folder) { dir = folder; thread = yt::worker([](void* p) { ((GuideSource*)p)->loop(); return 0; }, "guia", this); }
  void close() {
    SDL_LockMutex(mu); quit = halt = leaving = true; SDL_BroadcastCondition(cv); SDL_UnlockMutex(mu);
    if (thread) SDL_WaitThread(thread, nullptr);
    thread = nullptr;
  }
  ~GuideSource() { close(); SDL_DestroyCondition(cv); SDL_DestroyMutex(mu); }
  static std::string cache(const std::string& dir) { return dir + "guia-guardado.txt"; }
  // urls: um ou mais endereços separados por vírgula. Sem endereço, só esquece o pedido anterior.
  void load(const std::string& urls, GuideWants&& w) {
    SDL_LockMutex(mu);
    wantedUrls = urls; wants = std::move(w); haveWanted = !urls.empty(); halt = true; loading = haveWanted;
    result.reset(); asked.clear(); answers.clear(); ++age;
    SDL_BroadcastCondition(cv); SDL_UnlockMutex(mu);
  }
  std::unique_ptr<Guide> take() { SDL_LockMutex(mu); auto r = std::move(result); SDL_UnlockMutex(mu); return r; }
  // Xtream: só os canais que estão na tela agora, no lugar dos pedidos de antes.
  void ask(const SourceConfig& c, const std::vector<std::string>& keys) {
    SDL_LockMutex(mu);
    config = c; asked.clear();
    for (auto& k : keys) if (k != busy && std::none_of(answers.begin(), answers.end(), [&](auto& a) { return a.key == k; })) asked.push_back(k);
    SDL_BroadcastCondition(cv); SDL_UnlockMutex(mu);
  }
  std::vector<Answer> replies() { SDL_LockMutex(mu); auto r = std::move(answers); answers.clear(); SDL_UnlockMutex(mu); return r; }

private:
  std::string dir, wantedUrls, busy;
  GuideWants wants;
  SourceConfig config;
  std::deque<std::string> asked;
  std::vector<Answer> answers;
  std::unique_ptr<Guide> result;
  SDL_Mutex* mu = SDL_CreateMutex();
  SDL_Condition* cv = SDL_CreateCondition();
  SDL_Thread* thread = nullptr;
  std::atomic_bool halt{false}, leaving{false};
  bool quit = false, haveWanted = false;
  unsigned age = 0;

  static std::string markOf(const std::string& urls, const GuideWants& w) {
    unsigned h = 2166136261u, sum = 0;
    auto mix = [](unsigned h, const std::string& s) { for (unsigned char c : s) h = (h ^ c) * 16777619u; return h; };
    h = mix(h, urls);
    for (auto* set : {&w.ids, &w.names}) for (auto& s : *set) sum += mix(2166136261u, s);  // soma: a ordem do conjunto não importa
    char t[20]; std::snprintf(t, sizeof(t), "%08x%08x", h, sum);
    return t;
  }
  void loop() {
    tvnet::Http http;
    while (true) {
      SDL_LockMutex(mu);
      while (!quit && !haveWanted && asked.empty()) SDL_WaitCondition(cv, mu);
      if (quit) { SDL_UnlockMutex(mu); return; }
      if (haveWanted) {
        std::string urls = wantedUrls; GuideWants w = wants; unsigned mine = age;
        haveWanted = halt = false;
        SDL_UnlockMutex(mu);
        std::unique_ptr<Guide> g;
        try { g = whole(http, urls, w); } catch (const std::bad_alloc&) { LOG("guia: não coube na memória"); g = std::make_unique<Guide>(); }
        SDL_LockMutex(mu);
        if (mine == age && g) { result = std::move(g); loading = false; }
        SDL_UnlockMutex(mu);
        continue;
      }
      busy = asked.front(); asked.pop_front();
      SourceConfig c = config; std::string key = busy; unsigned mine = age;
      SDL_UnlockMutex(mu);
      ShortReader reader;
      auto reply = http.get({c.server + "/player_api.php?username=" + encode(c.user) + "&password=" + encode(c.pass) + "&action=get_short_epg&stream_id=" + key + "&limit=12", "", "", 20000}, leaving,
                            [&](const char* d, size_t n) { return reader.json.feed(d, n); });
      tidy(reader.out);
      bool ok = reply.ok() && (reader.json.done || !reader.json.started);
      if (!ok) LOG("guia: um canal não veio, http %ld %s", reply.status, reply.detail.c_str());
      SDL_LockMutex(mu);
      busy.clear();
      if (mine == age) answers.push_back({key, ok, std::move(reader.out)});
      SDL_UnlockMutex(mu);
    }
  }
  // nullptr = interrompido; guia sem mark = não deu para baixar.
  std::unique_ptr<Guide> whole(tvnet::Http& http, const std::string& urls, const GuideWants& w) {
    auto g = std::make_unique<Guide>();
    long long now = (long long)std::time(nullptr);
    std::string mark = markOf(urls, w);
    bool kept = readGuide(cache(dir), mark, now, *g);
    if (kept && now >= g->fetched && now - g->fetched < fresh && g->count) { LOG("guia: guardado, %u canais, %u programas", (unsigned)g->shows.size(), (unsigned)g->count); return g; }
    auto n = std::make_unique<Guide>();
    int good = 0, tries = 0;
    for (size_t at = 0; at < urls.size() && tries < 4 && !halt;) {
      size_t end = std::min(urls.find(',', at), urls.size());
      std::string url(trim(std::string_view(urls).substr(at, end - at))); at = end + 1;
      if (url.empty()) continue;
      ++tries;
      auto l = lower(url);
      if (!starts(l, "http://") && !starts(l, "https://")) url = "http://" + url;
      Guide part; part.count = n->count;  // o limite de programas vale para a soma
      XmltvReader xml(part, w, now, now + 36 * 3600);
      Gunzip zip; zip.sink = [&](const char* d, size_t k) { return !halt && xml.feed(d, k); };
      int kind = 0; char first = 0; size_t bytes = 0;
      tvnet::Request q{url, "", "", 0}; q.silenceMs = 60000;
      auto reply = http.get(q, halt, [&](const char* d, size_t k) {
        bytes += k;
        if (gentle) SDL_Delay((Uint32)(k / 1024));  // perto de 1 MB por segundo
        for (; k && kind == 0; ++d, --k) {  // os dois primeiros bytes dizem se é gzip
          if (!first) { first = *d; if (first == 31) continue; }
          kind = first == 31 ? 2 : 1;
          if (kind == 2) { char head = 31; zip.feed(&head, 1); }
          break;
        }
        if (!k) return true;
        return kind == 2 ? zip.feed(d, k) : xml.feed(d, k);
      });
      if (halt) return nullptr;
      bool ok = xml.any && !xml.wrong && !zip.broken && reply.ok() && (kind != 2 || zip.done);
      bool some = part.count > n->count;
      LOG("guia: endereço %d %s, %u KB, http %ld %s", tries, ok ? "lido" : xml.any && some ? "lido em parte" : "falhou", (unsigned)(bytes / 1024), reply.status, reply.detail.c_str());
      if (!ok && !(xml.any && some)) continue;
      ++good;
      for (auto& s : part.shows) tidy(s.second);
      mergeGuide(*n, std::move(part));
    }
    if (halt) return nullptr;
    if (!good) { g->mark.clear(); return g; }  // fica com o que havia guardado, se houver
    n->mark = mark; n->fetched = now;
    LOG("guia: %u canais, %u programas", (unsigned)n->shows.size(), (unsigned)n->count);
    if (n->count && !saveGuide(cache(dir), *n)) LOG("guia: não consegui guardar a cópia");
    return n;
  }
};
}  // namespace tv
