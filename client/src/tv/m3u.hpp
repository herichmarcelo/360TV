// Leitor de listas M3U do 360TV. Sem rede e sem interface: recebe o texto e devolve os canais.
#pragma once
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace tv {
struct Channel {
  std::string name, url, logo, group, epg, agent, referrer;
  int seconds = 0;   // duração do #EXTINF, quando a lista informa
  bool vod = false;  // filme ou episódio; quem decide é o catálogo
  int show = 0, year = 0;  // show: número da série no Xtream; os episódios vêm depois
  double rating = 0;
  std::string plot;
};
struct Playlist {
  std::vector<Channel> channels;
  std::string epgUrl;
  bool truncated = false;
};

inline std::string_view trim(std::string_view s) {
  while (!s.empty() && (unsigned char)s.front() <= ' ') s.remove_prefix(1);
  while (!s.empty() && (unsigned char)s.back() <= ' ') s.remove_suffix(1);
  return s;
}
inline std::string lower(std::string_view s) {
  std::string out(s);
  for (char& c : out) if (c >= 'A' && c <= 'Z') c = char(c + 32);
  return out;
}
// Valor de chave="valor"; a chave precisa começar depois de espaço, para "logo" não casar com "tvg-logo".
inline std::string attribute(std::string_view line, std::string_view key) {
  for (size_t at = line.find(key); at != std::string_view::npos; at = line.find(key, at + 1)) {
    size_t p = at + key.size();
    if (at == 0 || (unsigned char)line[at - 1] > ' ' || p + 1 >= line.size() || line[p] != '=' || line[p + 1] != '"') continue;
    size_t end = line.find('"', p + 2);
    if (end == std::string_view::npos) return {};
    return std::string(trim(line.substr(p + 2, end - p - 2)));
  }
  return {};
}
// O nome vem depois da primeira vírgula fora de aspas (nomes e grupos podem ter vírgula).
inline std::string title(std::string_view line) {
  bool quoted = false;
  for (size_t i = 0; i < line.size(); ++i) {
    if (line[i] == '"') quoted = !quoted;
    else if (line[i] == ',' && !quoted) return std::string(trim(line.substr(i + 1)));
  }
  size_t comma = line.rfind(',');
  return comma == std::string_view::npos ? std::string{} : std::string(trim(line.substr(comma + 1)));
}
inline bool starts(std::string_view s, std::string_view p) { return s.substr(0, p.size()) == p; }

// Lê a lista aos pedaços, conforme chega da rede. most protege os 512 MB do console; own = cópia guardada pelo próprio app.
class M3uReader {
public:
  Playlist out;
  bool stream = false;  // não é lista: é o vídeo de um canal, ou a lista de trechos dele
  explicit M3uReader(size_t most = 60000, bool own = false) : most(most), own(own) {}
  bool feed(std::string_view s) {  // false = não precisa de mais nada
    while (!s.empty() && !out.truncated && !stream) {
      size_t eol = s.find('\n');
      if (rest.empty() && eol != std::string_view::npos) line(s.substr(0, eol));
      else {
        rest.append(s.substr(0, eol));
        if (rest.size() > 65536) { stream = true; break; }
        if (eol != std::string_view::npos) { line(rest); rest.clear(); }
      }
      s = eol == std::string_view::npos ? std::string_view{} : s.substr(eol + 1);
    }
    return !out.truncated && !stream;
  }
  void finish() { if (!rest.empty() && !out.truncated && !stream) line(rest); rest.clear(); }

private:
  size_t most;
  bool own, first = true, open = false;
  std::string rest;
  Channel next;
  void line(std::string_view text) {
    if (first && starts(text, "\xEF\xBB\xBF")) text.remove_prefix(3);
    first = false;
    text = trim(text);
    if (text.empty()) return;
    if (starts(text, "#EXTM3U")) {
      out.epgUrl = attribute(text, "x-tvg-url");
      for (const char* key : {"url-tvg", "tvg-url"}) if (out.epgUrl.empty()) out.epgUrl = attribute(text, key);
    } else if (starts(text, "#EXTINF")) {
      next = {};
      next.seconds = std::max(0, std::atoi(std::string(text.substr(std::min<size_t>(8, text.size()), 12)).c_str()));
      next.name = title(text); next.logo = attribute(text, "tvg-logo");
      next.group = attribute(text, "group-title"); next.epg = attribute(text, "tvg-id");
      if (next.name.empty()) next.name = attribute(text, "tvg-name");
      if (own) {
        next.show = std::atoi(attribute(text, "x-serie").c_str()); next.year = std::atoi(attribute(text, "x-ano").c_str());
        next.rating = std::atof(attribute(text, "x-nota").c_str()); next.plot = attribute(text, "x-sinopse");
      }
      open = true;
    } else if (starts(text, "#EXTGRP:")) {
      if (open && next.group.empty()) next.group = std::string(trim(text.substr(8)));
    } else if (starts(text, "#EXTVLCOPT:")) {
      auto option = text.substr(11);
      if (starts(option, "http-user-agent=")) next.agent = std::string(option.substr(16));
      else if (starts(option, "http-referrer=")) next.referrer = std::string(option.substr(14));
    } else if (starts(text, "#EXT-X-")) { if (out.channels.empty()) stream = true; }
    else if (text.front() != '#') {
      auto scheme = lower(text.substr(0, 8));
      if (starts(scheme, "http://") || starts(scheme, "https://")) {
        if (out.channels.size() >= most) { out.truncated = true; return; }
        next.url = std::string(text);
        if (next.name.empty()) next.name = next.url.substr(next.url.find_last_of('/') + 1);
        out.channels.push_back(std::move(next));
      }
      next = {}; open = false;
    }
  }
};
inline Playlist parseM3u(std::string_view text, size_t most = 60000, bool own = false) {
  M3uReader reader(most, own);
  reader.feed(text); reader.finish();
  return std::move(reader.out);
}

enum class Kind { All, Sports, Movies, Series, News, Music, Kids };
// As listas misturam português e inglês ("Movies;Series", "FILMES | AÇÃO"): procura por pedaços.
inline bool matches(const Channel& c, Kind kind) {
  if (kind == Kind::All) return true;
  static const std::vector<std::string> words[] = {
      {}, {"sport", "esporte", "futebol"}, {"movie", "filme", "cine"}, {"series", "série", "serie", "novela"},
      {"news", "notícia", "noticia", "jornal"}, {"music", "música", "musica"}, {"kids", "infantil", "animation", "desenho"}};
  auto group = lower(c.group);
  for (const auto& w : words[(int)kind]) if (group.find(w) != std::string::npos) return true;
  return false;
}
}  // namespace tv
