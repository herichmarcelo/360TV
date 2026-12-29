// Separa a lista em canais, filmes e séries, e tira do nome o que é ano, qualidade, temporada e episódio.
// Sem rede e sem interface.
#pragma once
#include <cstdlib>
#include <string>
#include <unordered_map>
#include <vector>

#include "tv/m3u.hpp"

namespace tv {
struct Parsed { std::string title, episode, quality; int year = 0, season = 0, number = 0; };  // number > 0 = é episódio
struct Episode { int index = 0, season = 1, number = 0; };
struct Title {
  std::string name, group, quality, poster;
  int year = 0;
  std::vector<Episode> items;  // filme: um item; série: em ordem de temporada e episódio
  int show = 0, star = -1;     // série do Xtream: o número dela e o item que a representa na lista
  int info = 0;                // detalhes: 0 = não pedidos, 2 = chegaram, 3 = falharam
  double rating = 0;
  std::string plot;
};
struct Catalog { std::vector<int> live; std::vector<Title> movies, series; };

inline bool digit(char c) { return c >= '0' && c <= '9'; }
inline bool wordChar(char c) { return digit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (unsigned char)c >= 128; }
inline std::string tidy(std::string s) {
  auto junk = [](char c) { return (unsigned char)c <= ' ' || c == '-' || c == '|' || c == ':' || c == '.' || c == '_' || c == ','; };
  while (!s.empty() && junk(s.back())) s.pop_back();
  size_t i = 0;
  while (i < s.size() && junk(s[i])) ++i;
  return s.substr(i);
}
// S01E02, s1 e2, T01E02, T1:E2 e 1x02.
inline bool episodeMark(const std::string& s, size_t& from, size_t& to, int& season, int& number) {
  auto num = [&](size_t& p, int most) { int v = 0, n = 0; while (p < s.size() && digit(s[p]) && n < most) { v = v * 10 + (s[p++] - '0'); ++n; } return n && (p >= s.size() || !digit(s[p])) ? v : -1; };
  for (size_t i = 0; i < s.size(); ++i) {
    if (i && wordChar(s[i - 1])) continue;
    char c = char(s[i] | 32);
    size_t p = i;
    if (c == 's' || c == 't') {
      ++p; int a = num(p, 2);
      if (a < 0) continue;
      while (p < s.size() && (s[p] == ' ' || s[p] == ':' || s[p] == '.' || s[p] == '-')) ++p;
      if (p >= s.size() || (s[p] | 32) != 'e') continue;
      ++p; if (p < s.size() && (s[p] | 32) == 'p') ++p;
      int b = num(p, 4);
      if (b < 0) continue;
      season = a; number = b; from = i; to = p; return true;
    }
    if (digit(s[i])) {
      int a = num(p, 2);
      if (a < 0 || p >= s.size() || (s[p] | 32) != 'x') continue;
      ++p; size_t start = p; int b = num(p, 3);
      if (b < 0 || p - start < 2 || (p < s.size() && wordChar(s[p]))) continue;  // "10x10" é nome, "1x02" é episódio... e "1920x1080" não passa no num
      season = a; number = b; from = i; to = p; return true;
    }
  }
  return false;
}
inline int yearOf(const std::string& s) {
  if (s.size() != 4) return 0;
  for (char c : s) if (!digit(c)) return 0;
  int y = std::atoi(s.c_str());
  return y >= 1895 && y <= 2035 ? y : 0;
}
// Palavra final ou entre colchetes que é etiqueta, não nome. Devolve a qualidade para mostrar ("" = só descarta).
inline bool tag(const std::string& word, std::string& quality) {
  static const char* map[][2] = {{"4k", "4K"}, {"uhd", "4K"}, {"2160p", "4K"}, {"fhd", "Full HD"}, {"1080p", "Full HD"}, {"full hd", "Full HD"}, {"hd", "HD"}, {"720p", "HD"},
      {"sd", "SD"}, {"480p", "SD"}, {"360p", "SD"}, {"cam", "CAM"}, {"hdcam", "CAM"}, {"h265", ""}, {"h264", ""}, {"hevc", ""}, {"leg", "LEG"}, {"legendado", "LEG"}, {"l", "LEG"},
      {"dub", ""}, {"dublado", ""}, {"dual", ""}, {"dual audio", ""}, {"nacional", ""}};
  auto w = lower(word);
  for (auto& m : map) if (w == m[0]) {
    if (*m[1] && quality.find(m[1]) == std::string::npos) quality = quality.empty() ? m[1] : quality + "  " + m[1];
    return true;
  }
  return false;
}
inline std::string stripTags(std::string s, Parsed& out) {
  for (size_t at = 0; at < s.size();) {  // (2024) [HD] {LEG}
    char open = s[at], close = open == '(' ? ')' : open == '[' ? ']' : open == '{' ? '}' : 0;
    size_t end = close ? s.find(close, at) : std::string::npos;
    if (end == std::string::npos) { ++at; continue; }
    std::string in = tidy(s.substr(at + 1, end - at - 1));
    int y = yearOf(in);
    if (y) out.year = y;
    if (y || in.empty() || tag(in, out.quality)) s = s.substr(0, at) + " " + s.substr(end + 1); else at = end + 1;
  }
  s = tidy(s);
  while (true) {  // "Nome - 2024 HD": só com separador ou etiqueta; "Blade Runner 2049" e "1917" ficam inteiros
    size_t sp = s.find_last_of(" -|");
    if (sp == std::string::npos) break;
    std::string word = s.substr(sp + 1);
    int y = out.year ? 0 : yearOf(word);
    std::string before = s.substr(0, sp + 1);
    bool split = false;
    for (size_t i = before.size(); i-- && !wordChar(before[i]);) if (before[i] == '-' || before[i] == '|') split = true;
    if (y && split && !tidy(before).empty()) out.year = y;
    else if (word.size() < 2 || !tag(word, out.quality)) break;
    s = tidy(before);
  }
  for (size_t two; (two = s.find("  ")) != std::string::npos;) s.erase(two, 1);
  return s;
}
inline Parsed parseName(const std::string& raw) {
  Parsed out;
  size_t from, to;
  if (episodeMark(raw, from, to, out.season, out.number)) {
    out.title = stripTags(raw.substr(0, from), out);
    out.episode = stripTags(raw.substr(to), out);
    if (out.title.empty()) out.title = out.episode;
  } else out.title = stripTags(raw, out);
  if (out.title.empty()) out.title = raw;
  return out;
}
// "FILMES | AÇÃO", "Séries - Drama", "VOD: Terror" -> só o gênero.
inline std::string genre(const std::string& group) {
  std::string g = group.substr(0, group.find(';'));
  auto l = lower(g);
  for (const char* p : {"filmes", "filme", "movies", "movie", "séries", "series", "sÉries", "série", "sÉrie", "serie", "vod", "canais"}) {
    std::string prefix = p;
    if (!starts(l, prefix) || l.size() == prefix.size()) continue;
    size_t at = prefix.size();
    while (at < g.size() && g[at] == ' ') ++at;
    if (at < g.size() && (g[at] == '|' || g[at] == '-' || g[at] == ':' || g[at] == '/' || g[at] == '>')) return tidy(g.substr(at + 1));
  }
  return tidy(g);
}
enum class Media { Live, Movie, Episode };
inline Media mediaOf(const Channel& c, const Parsed& p) {
  auto url = lower(c.url.substr(0, c.url.find_first_of("?#")));
  bool file = false;
  for (const char* e : {".mp4", ".mkv", ".m4v", ".mov", ".avi", ".webm"}) if (url.size() > 4 && url.find(e, url.size() - std::string(e).size()) != std::string::npos) file = true;
  bool series = url.find("/series/") != std::string::npos, movie = url.find("/movie/") != std::string::npos;
  if (!file && !series && !movie) return Media::Live;
  return p.number > 0 || (series && p.season > 0) ? Media::Episode : Media::Movie;
}
inline Catalog buildCatalog(Playlist& list) {
  Catalog out;
  std::unordered_map<std::string, size_t> shows;
  for (int i = 0; i < (int)list.channels.size(); ++i) {
    auto& c = list.channels[(size_t)i];
    if (c.show) {
      Parsed p; auto name = stripTags(c.name, p);
      Title t{name.empty() ? c.name : name, genre(c.group), p.quality, c.logo, p.year ? p.year : c.year, {{i, 1, 0}}};
      t.show = c.show; t.star = i; t.rating = c.rating; t.plot = c.plot;
      out.series.push_back(std::move(t));
      continue;
    }
    if (mediaOf(c, Parsed{}) == Media::Live) { out.live.push_back(i); continue; }  // canal: o nome fica como veio
    auto p = parseName(c.name);
    auto kind = mediaOf(c, p);
    c.vod = true;
    if (kind == Media::Movie) {
      Title t{p.title, genre(c.group), p.quality, c.logo, p.year ? p.year : c.year, {{i, 0, 0}}};
      t.rating = c.rating; t.plot = c.plot;
      out.movies.push_back(std::move(t)); continue;
    }
    auto key = lower(p.title);
    auto it = shows.find(key);
    if (it == shows.end()) { it = shows.emplace(key, out.series.size()).first; out.series.push_back({p.title, genre(c.group), p.quality, c.logo, p.year, {}}); }
    auto& t = out.series[it->second];
    if (t.poster.empty()) t.poster = c.logo;
    if (!t.year) t.year = p.year;
    t.items.push_back({i, p.season, p.number});
  }
  for (auto& t : out.series) std::stable_sort(t.items.begin(), t.items.end(), [](auto& a, auto& b) { return a.season != b.season ? a.season < b.season : a.number < b.number; });
  return out;
}
}  // namespace tv
