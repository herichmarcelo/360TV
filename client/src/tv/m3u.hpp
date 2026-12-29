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

// maxChannels protege os 512 MB do console de listas gigantes.
inline Playlist parseM3u(std::string_view text, size_t maxChannels = 60000) {
  Playlist out;
  if (starts(text, "\xEF\xBB\xBF")) text.remove_prefix(3);
  Channel next;
  bool open = false;
  while (!text.empty()) {
    size_t eol = text.find('\n');
    std::string_view line = trim(text.substr(0, eol));
    text = eol == std::string_view::npos ? std::string_view{} : text.substr(eol + 1);
    if (line.empty()) continue;
    if (starts(line, "#EXTM3U")) {
      out.epgUrl = attribute(line, "x-tvg-url");
      if (out.epgUrl.empty()) out.epgUrl = attribute(line, "url-tvg");
    } else if (starts(line, "#EXTINF")) {
      next = {};
      next.seconds = std::max(0, std::atoi(std::string(line.substr(8, 12)).c_str()));
      next.name = title(line); next.logo = attribute(line, "tvg-logo");
      next.group = attribute(line, "group-title"); next.epg = attribute(line, "tvg-id");
      if (next.name.empty()) next.name = attribute(line, "tvg-name");
      open = true;
    } else if (starts(line, "#EXTGRP:")) {
      if (open && next.group.empty()) next.group = std::string(trim(line.substr(8)));
    } else if (starts(line, "#EXTVLCOPT:")) {
      auto option = line.substr(11);
      if (starts(option, "http-user-agent=")) next.agent = std::string(option.substr(16));
      else if (starts(option, "http-referrer=")) next.referrer = std::string(option.substr(14));
    } else if (line.front() != '#') {
      auto scheme = lower(line.substr(0, 8));
      if (starts(scheme, "http://") || starts(scheme, "https://")) {
        if (out.channels.size() >= maxChannels) { out.truncated = true; break; }
        next.url = std::string(line);
        if (next.name.empty()) next.name = next.url.substr(next.url.find_last_of('/') + 1);
        out.channels.push_back(std::move(next));
      }
      next = {}; open = false;
    }
  }
  return out;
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
