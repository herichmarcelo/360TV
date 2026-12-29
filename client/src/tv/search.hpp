// Procura por nome, sem ligar para acento, maiúscula, espaço ou pontuação. Sem rede e sem interface.
#pragma once
#include <string>
#include <string_view>

namespace tv {
// "Ação & Reação (HD)" -> "acao reacao hd"
inline std::string fold(std::string_view s) {
  static const char* latin = "aaaaaaaceeeeiiiidnooooo ouuuuyts";  // U+00C0 a U+00DF; as minúsculas ficam 32 adiante
  std::string out; bool gap = false;
  for (size_t i = 0; i < s.size(); ++i) {
    unsigned char c = (unsigned char)s[i]; char put = ' ';
    if (c >= 'A' && c <= 'Z') put = char(c + 32);
    else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) put = char(c);
    else if (c == 0xC3 && i + 1 < s.size()) { put = latin[((unsigned char)s[++i] & 63) % 32]; }
    else if (c == 0xCC && i + 1 < s.size()) { ++i; continue; }  // acento solto, depois da letra
    else if (c == 0xE2) i += 2;  // aspas curvas, travessões e símbolos: valem espaço
    else if (c >= 0xC4) put = char(c);
    else if (c >= 0x80) { if (!out.empty() && (unsigned char)out.back() >= 0x80 && !gap) { out += char(c); continue; } }
    if (put == ' ') { gap = !out.empty(); continue; }
    if (gap) out += ' ';
    gap = false; out += put;
  }
  return out;
}
// O nome como se procura: sem "(720p)", "(1080i)" e avisos entre colchetes, para "72" não achar todo canal em 720p.
inline std::string searchable(std::string_view s) {
  std::string kept;
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '(' || s[i] == '[') {
      size_t end = s.find(s[i] == '(' ? ')' : ']', i);
      if (end != std::string_view::npos) {
        auto in = s.substr(i + 1, end - i - 1);
        size_t n = 0; while (n < in.size() && in[n] >= '0' && in[n] <= '9') ++n;
        if (s[i] == '[' || (n > 2 && n + 1 == in.size() && (in[n] == 'p' || in[n] == 'i'))) { kept += ' '; i = end; continue; }
      }
    }
    kept += s[i];
  }
  auto out = fold(kept);
  return out.empty() ? fold(s) : out;
}
// 0 = começa igual, 1 = palavras inteiras ou começo delas, 2 = pedaço de palavra, -1 = não tem. Os dois textos já dobrados.
inline int matchName(std::string_view name, std::string_view query) {
  if (query.empty()) return -1;
  auto glued = [&](size_t at) {  // "sportv2" acha "SporTV 2", e "sportv 2" acha "SporTV2"
    size_t q = 0;
    while (q < query.size()) {
      if (query[q] == ' ') { ++q; continue; }
      while (at < name.size() && name[at] == ' ') ++at;
      if (at >= name.size() || name[at] != query[q]) return false;
      ++at; ++q;
    }
    return true;
  };
  if (glued(0)) return 0;
  int worst = 1;
  for (size_t from = 0; from < query.size() && worst >= 0;) {
    size_t end = query.find(' ', from); if (end == std::string_view::npos) end = query.size();
    auto word = query.substr(from, end - from); from = end + 1;
    if (word.empty()) continue;
    int best = -1;
    for (size_t p = name.find(word); p != std::string_view::npos; p = name.find(word, p + 1)) { best = 2; if (!p || name[p - 1] == ' ') { best = 1; break; } }
    worst = best < 0 ? -1 : worst > best ? worst : best;
  }
  if (worst >= 0) return worst;
  for (size_t p = name.find(' '); p != std::string_view::npos; p = name.find(' ', p + 1)) if (glued(p + 1)) return 1;
  return -1;
}
}  // namespace tv
