// De onde vem a lista: arquivo ao lado do app, endereço M3U ou login Xtream. Tudo em threads próprias; a tela só recolhe o resultado.
// Endereço, usuário e senha nunca vão para o log.
#pragma once
#include <SDL3/SDL.h>

#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <functional>
#include <map>
#include <memory>
#include <string>

#include "tv/catalog.hpp"
#include "tv/http.hpp"
#include "tv/json_stream.hpp"
#include "yt/thread.hpp"

namespace tv {
struct SourceConfig {
  enum Kind { File, M3u, Xtream } kind = File;
  std::string url, server, user, pass, guide;  // guide: XMLTV escolhido pela pessoa; vazio = o que a lista indicar
  long long updated = 0, expires = 0;  // segundos desde 1970; 0 = nunca / não informado
  int connections = 0;
  std::string mark;  // de qual endereço ou login é a cópia guardada
};
struct Loaded {
  bool ok = false, manual = false;
  std::string error;
  SourceConfig config;
  Playlist list;
  Catalog catalog;
};
struct Info {  // detalhes de um filme, ou os episódios de uma série
  int star = 0; bool series = false; unsigned age = 0; bool ok = false;  // star = posição no catálogo
  std::string plot, genre; double rating = 0; int year = 0, seconds = 0;
  struct Item { Channel channel; int season, number; };
  std::vector<Item> episodes;
};

// ---------------------------------------------------------------- sem rede
inline std::string encode(const std::string& s) {
  std::string out; char t[4];
  for (unsigned char c : s) if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += char(c); else { std::snprintf(t, 4, "%%%02X", c); out += t; }
  return out;
}
inline std::string decode(const std::string& s) {
  std::string out;
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '%' && i + 2 < s.size() && std::isxdigit((unsigned char)s[i + 1]) && std::isxdigit((unsigned char)s[i + 2])) { out += char(std::strtol(s.substr(i + 1, 2).c_str(), nullptr, 16)); i += 2; }
    else out += s[i];
  }
  return out;
}
inline std::string queryValue(const std::string& url, const std::string& key) {
  for (size_t at = url.find('?'); at != std::string::npos; at = url.find('&', at + 1))
    if (url.compare(at + 1, key.size() + 1, key + "=") == 0) { size_t from = at + key.size() + 2; return decode(url.substr(from, url.find_first_of("&#", from) - from)); }
  return {};
}
// "servidor.com:8080" ou o endereço inteiro do painel -> "http://servidor.com:8080"
inline std::string serverOf(std::string s) {
  s = std::string(trim(s));
  auto l = lower(s);
  if (!starts(l, "http://") && !starts(l, "https://")) s = "http://" + s;
  size_t from = s.find("://") + 3, end = s.find_first_of("?#", from);
  if (end != std::string::npos) s.resize(end);
  auto low = lower(s);
  for (const char* tail : {"/get.php", "/player_api.php", "/xmltv.php", "/panel_api.php"}) if (size_t p = low.find(tail, from); p != std::string::npos) { s.resize(p); break; }
  while (s.size() > from && s.back() == '/') s.pop_back();
  return s.size() > from ? s : std::string{};
}
// Endereço do tipo .../get.php?username=X&password=Y é um login Xtream: por ele vêm sinopse e nota.
inline bool loginFrom(const std::string& url, SourceConfig& c) {
  if (lower(url).find("/get.php?") == std::string::npos) return false;
  c.user = queryValue(url, "username"); c.pass = queryValue(url, "password"); c.server = serverOf(url);
  return !c.user.empty() && !c.pass.empty() && !c.server.empty();
}
inline std::string shorten(std::string s, size_t most) {  // sem cortar no meio de uma letra acentuada
  for (char& c : s) if ((unsigned char)c < 32) c = ' ';
  if (s.size() <= most) return s;
  while (most && ((unsigned char)s[most] & 0xC0) == 0x80) --most;
  return s.substr(0, most) + "…";
}
inline double ratingOf(const std::string& s) { double r = std::atof(s.c_str()); return r > 0 && r <= 10 ? r : 0; }
inline int yearIn(const std::string& s) { for (size_t i = 0; i + 4 <= s.size(); ++i) if (int y = yearOf(s.substr(i, 4))) return y; return 0; }

inline std::string fingerprint(const SourceConfig& c) {
  unsigned h = 2166136261u;
  for (unsigned char ch : std::to_string(c.kind) + (c.kind == SourceConfig::M3u ? c.url : c.server + "\n" + c.user + "\n" + c.pass)) h = (h ^ ch) * 16777619u;
  char t[12]; std::snprintf(t, sizeof(t), "%08x", h);
  return t;
}
inline SourceConfig parseConfig(const std::string& text) {
  SourceConfig c;
  std::string kind;
  for (size_t at = 0; at < text.size();) {
    size_t end = std::min(text.find('\n', at), text.size());
    std::string row(trim(std::string_view(text).substr(at, end - at))); at = end + 1;
    if (starts(row, "\xEF\xBB\xBF")) row.erase(0, 3);
    size_t eq = row.find('=');
    if (row.empty() || row[0] == '#' || eq == std::string::npos) continue;
    auto key = lower(trim(std::string_view(row).substr(0, eq))); std::string v(trim(std::string_view(row).substr(eq + 1)));
    if (key == "fonte") kind = lower(v);
    else if (key == "endereco") c.url = v;
    else if (key == "guia") c.guide = v;
    else if (key == "servidor") c.server = v;
    else if (key == "usuario") c.user = v;
    else if (key == "senha") c.pass = v;
    else if (key == "atualizada") c.updated = std::atoll(v.c_str());
    else if (key == "vence") c.expires = std::atoll(v.c_str());
    else if (key == "copia") c.mark = v;
    else if (key == "conexoes") c.connections = std::atoi(v.c_str());
  }
  if (!c.server.empty()) c.server = serverOf(c.server);
  if (kind == "m3u" && !c.url.empty()) c.kind = SourceConfig::M3u;
  if (kind == "xtream" && !c.server.empty() && !c.user.empty()) c.kind = SourceConfig::Xtream;
  return c;
}
inline std::string configText(const SourceConfig& c) {
  static const char* kinds[] = {"arquivo", "m3u", "xtream"};
  return std::string("# 360TV: de onde vem a sua lista. fonte = arquivo, m3u ou xtream\r\nfonte=") + kinds[c.kind] + "\r\nendereco=" + c.url + "\r\nguia=" + c.guide + "\r\nservidor=" + c.server + "\r\nusuario=" + c.user +
         "\r\nsenha=" + c.pass + "\r\natualizada=" + std::to_string(c.updated) + "\r\nvence=" + std::to_string(c.expires) + "\r\nconexoes=" + std::to_string(c.connections) + "\r\ncopia=" + c.mark + "\r\n";
}
// Grava ao lado e troca no fim: desligar no meio não estraga o que já havia.
inline bool replaceFile(const std::string& path, const std::function<bool(FILE*)>& body) {
  std::string fresh = path + ".new";
  FILE* f = std::fopen(fresh.c_str(), "wb");
  if (!f) return false;
  bool ok = body(f);
  if (std::fclose(f)) ok = false;
  if (ok) { std::remove(path.c_str()); ok = std::rename(fresh.c_str(), path.c_str()) == 0; }
  if (!ok) std::remove(fresh.c_str());
  return ok;
}
// A cópia guardada é uma M3U comum, com o que veio do Xtream em atributos próprios (x-...).
inline bool saveList(const std::string& path, const Playlist& list) {
  return replaceFile(path, [&](FILE* f) {
    std::string row = "#EXTM3U";
    auto attr = [&](const char* key, std::string v) { if (v.empty()) return; for (char& c : v) if (c == '"') c = '\''; else if ((unsigned char)c < 32) c = ' '; row += ' '; row += key; row += "=\"" + v + "\""; };
    attr("x-tvg-url", list.epgUrl); row += "\n";
    for (auto& c : list.channels) {
      row += "#EXTINF:" + std::to_string(c.seconds > 0 ? c.seconds : -1);
      attr("tvg-id", c.epg); attr("tvg-logo", c.logo); attr("group-title", c.group);
      if (c.show) attr("x-serie", std::to_string(c.show));
      if (c.year) attr("x-ano", std::to_string(c.year));
      if (c.rating > 0) { char t[12]; std::snprintf(t, sizeof(t), "%.1f", c.rating); attr("x-nota", t); }
      attr("x-sinopse", c.plot);
      std::string name = c.name; for (char& ch : name) if ((unsigned char)ch < 32) ch = ' ';
      row += "," + name + "\n";
      if (!c.agent.empty()) row += "#EXTVLCOPT:http-user-agent=" + c.agent + "\n";
      if (!c.referrer.empty()) row += "#EXTVLCOPT:http-referrer=" + c.referrer + "\n";
      row += c.url + "\n";
      if (row.size() > 60000) { if (std::fwrite(row.data(), 1, row.size(), f) != row.size()) return false; row.clear(); }
    }
    return std::fwrite(row.data(), 1, row.size(), f) == row.size();
  });
}
// Cada objeto direto de uma lista ([{...}, ...] ou {"0": {...}, ...}) vira um mapa campo -> texto.
struct Rows {
  JsonStream json;
  std::map<std::string, std::string> row;
  explicit Rows(std::function<void(std::map<std::string, std::string>&)> each) {
    json.value = [this](const std::string& v) { if (json.path.size() == 2 && json.path[1].object) row[json.path[1].key] = v; };
    json.closed = [this, each] { if (json.path.size() == 2) { each(row); row.clear(); } };
  }
};
// get_series_info e get_vod_info
struct InfoReader {
  JsonStream json;
  Info out;
  std::string base, show, tail;  // base = servidor/series/usuario/senha/; tail = "#serie-7", para achar a série pelo histórico
  std::map<std::string, std::string> ep;
  InfoReader() {
    json.value = [this](const std::string& v) {
      auto& p = json.path;
      if (p.size() == 2 && p[0].key == "info") {
        const auto& k = p[1].key;
        if ((k == "plot" || k == "description") && out.plot.empty()) out.plot = shorten(std::string(trim(v)), 700);
        else if (k == "genre") out.genre = v;
        else if (k == "rating") out.rating = ratingOf(v);
        else if (k == "duration_secs") out.seconds = std::atoi(v.c_str());
        else if (k == "releasedate" || k == "releaseDate" || k == "release_date") out.year = yearIn(v);
      } else if (p[0].key == "episodes" && p.size() == 4) ep[p[3].key] = v;
      else if (p[0].key == "episodes" && p.size() == 5 && p[3].key == "info") ep["info." + p[4].key] = v;
    };
    json.closed = [this] {
      if (json.path.size() != 4 || json.path[0].key != "episodes") return;
      std::string id = ep["id"], ext = ep["container_extension"], title = ep["title"];
      auto p = parseName(title);
      int season = std::atoi(ep["season"].c_str()), number = std::atoi(ep["episode_num"].c_str());
      if (!season) season = std::atoi(json.path[1].key.c_str());
      if (!season) season = std::max(1, p.season);
      if (!number) number = p.number;
      std::string name = p.number ? p.episode : lower(p.title) == lower(show) ? "" : p.title;
      if (!id.empty() && id.find_first_not_of("0123456789") == std::string::npos) {
        char mark[24]; std::snprintf(mark, sizeof(mark), " S%02dE%02d", season, number);
        Channel c;
        c.name = show + mark + (name.empty() ? "" : " - " + name); c.url = base + id + "." + (ext.empty() ? "mp4" : ext) + tail; c.vod = true;
        c.logo = ep["info.movie_image"]; c.seconds = std::max(0, std::atoi(ep["info.duration_secs"].c_str()));
        if (out.episodes.size() < 5000) out.episodes.push_back({std::move(c), season, number});
      }
      ep.clear();
    };
  }
  void sort() { std::stable_sort(out.episodes.begin(), out.episodes.end(), [](auto& a, auto& b) { return a.season != b.season ? a.season < b.season : a.number < b.number; }); }
};

// ---------------------------------------------------------------- rede
class Source {
public:
  static constexpr size_t most = 60000;
  std::atomic<int> stage{0}, count{0};  // 0 parado, 1 conectando, 2 canais, 3 filmes, 4 séries, 5 organizando

  void start(const std::string& folder) {
    dir = folder;
    lists = yt::worker([](void* p) { ((Source*)p)->loadLoop(); return 0; }, "lista", this);
    details = yt::worker([](void* p) { ((Source*)p)->infoLoop(); return 0; }, "detalhes", this);
  }
  void close() {
    SDL_LockMutex(mu); quit = true; halt = leaving = true; SDL_BroadcastCondition(cv); SDL_UnlockMutex(mu);
    for (auto** t : {&lists, &details}) { if (*t) SDL_WaitThread(*t, nullptr); *t = nullptr; }
  }
  ~Source() { close(); SDL_DestroyCondition(cv); SDL_DestroyMutex(mu); }
  // A nova só toma o lugar da guardada quando o app a aceita.
  static std::string cache(const std::string& dir) { return dir + "lista-guardada.m3u"; }
  static std::string fresh(const std::string& dir) { return dir + "lista-nova.m3u"; }
  void load(const SourceConfig& c, bool manual) {
    SDL_LockMutex(mu); wanted = c; wantedManual = manual; haveWanted = true; halt = true; result.reset(); stage = 1;  // o pedido anterior, se houver, para aqui
    count = 0; SDL_BroadcastCondition(cv); SDL_UnlockMutex(mu);
  }
  void cancel() { SDL_LockMutex(mu); haveWanted = false; halt = true; result.reset(); stage = 0; SDL_UnlockMutex(mu); }
  std::unique_ptr<Loaded> take() { SDL_LockMutex(mu); auto r = std::move(result); SDL_UnlockMutex(mu); return r; }
  // Só interessa o último pedido: é o título que está na tela.
  void ask(const SourceConfig& c, int star, bool series, int show, const std::string& movie, const std::string& name, unsigned age) {
    SDL_LockMutex(mu); query = {c, star, series, show, movie, name, age}; haveQuery = true; SDL_BroadcastCondition(cv); SDL_UnlockMutex(mu);
  }
  bool answer(Info& out) { SDL_LockMutex(mu); bool any = haveInfo; if (any) { out = std::move(info); haveInfo = false; } SDL_UnlockMutex(mu); return any; }

private:
  struct Query { SourceConfig config; int star = 0; bool series = false; int show = 0; std::string movie, name; unsigned age = 0; } query;
  std::string dir;
  SDL_Mutex* mu = SDL_CreateMutex();
  SDL_Condition* cv = SDL_CreateCondition();
  SDL_Thread *lists = nullptr, *details = nullptr;
  std::atomic_bool halt{false}, leaving{false};
  bool quit = false, haveWanted = false, wantedManual = false, haveQuery = false, haveInfo = false;
  SourceConfig wanted;
  std::unique_ptr<Loaded> result;
  Info info;

  static std::string api(const SourceConfig& c, const std::string& action) {
    return c.server + "/player_api.php?username=" + encode(c.user) + "&password=" + encode(c.pass) + (action.empty() ? "" : "&action=" + action);
  }
  static std::string why(const tvnet::Reply& r) {
    using F = tvnet::Fail;
    if (r.fail == F::Dns) return "Não achei esse servidor. Confira o endereço.";
    if (r.fail == F::Timeout) return "O servidor demorou demais para responder.";
    if (r.fail == F::Tls) return "A conexão segura falhou. Confira a data do Xbox, ou tente com http.";
    if (r.fail != F::None) return "Não consegui conectar. Confira o endereço e a internet.";
    if (r.status == 401 || r.status == 403) return "O servidor recusou o acesso. Confira usuário e senha.";
    if (r.status == 404) return "O endereço não existe nesse servidor.";
    return "O servidor respondeu com erro " + std::to_string(r.status) + ".";
  }
  void loadLoop() {
    tvnet::Http http;
    while (true) {
      SDL_LockMutex(mu);
      while (!quit && !haveWanted) SDL_WaitCondition(cv, mu);
      if (quit) { SDL_UnlockMutex(mu); return; }
      auto r = std::make_unique<Loaded>();
      r->config = wanted; r->manual = wantedManual; haveWanted = halt = false;
      SDL_UnlockMutex(mu);
      try {
        SourceConfig login = r->config;
        if (r->config.kind == SourceConfig::Xtream) r->ok = xtream(http, *r);
        else if (loginFrom(r->config.url, login)) {  // tenta o caminho melhor; se o painel não tiver, vai de M3U
          login.kind = SourceConfig::Xtream; r->config = login;
          r->ok = xtream(http, *r);
          if (!r->ok && !halt) { auto keep = r->config.url, guide = r->config.guide; r->config = {}; r->config.guide = guide; r->config.kind = SourceConfig::M3u; r->config.url = keep; r->list = {}; r->error.clear(); stage = 1; count = 0; r->ok = m3u(http, *r); }
        } else r->ok = m3u(http, *r);
        if (r->ok && !halt) {
          stage = 5;
          r->config.updated = (long long)std::time(nullptr);
          if (!saveList(fresh(dir), r->list)) LOG("lista: não consegui guardar a cópia");
          r->list.channels.reserve(r->list.channels.size() + 2000);  // folga para os episódios que vêm depois
          r->catalog = buildCatalog(r->list);
        }
      } catch (const std::bad_alloc&) { r->ok = false; r->error = "A lista é grande demais para a memória do Xbox."; r->list = {}; r->catalog = {}; }
      LOG("lista: %s, %u itens, %s", r->ok ? "carregada" : "falhou", (unsigned)r->list.channels.size(), r->error.c_str());
      SDL_LockMutex(mu);
      if (!halt) { result = std::move(r); stage = 0; }
      SDL_UnlockMutex(mu);
    }
  }
  bool m3u(tvnet::Http& http, Loaded& r) {
    M3uReader reader(most);
    stage = 2;
    tvnet::Request q{r.config.url, "", "", 0}; q.silenceMs = 90000;  // painéis grandes demoram para começar a responder
    auto reply = http.get(q, halt, [&](const char* d, size_t n) { reader.feed({d, n}); count = (int)reader.out.channels.size(); return !reader.out.truncated && !reader.stream; });
    reader.finish();
    if (halt) return false;
    if (reader.stream) { r.error = "Esse endereço é de um canal só, não de uma lista."; return false; }
    if (!reply.ok() && !(reader.out.truncated && reply.fail == tvnet::Fail::Sink)) { r.error = why(reply); return false; }
    if (reader.out.channels.empty()) { r.error = "Esse endereço não trouxe uma lista M3U."; return false; }
    r.list = std::move(reader.out);
    return true;
  }
  bool rows(tvnet::Http& http, Loaded& r, const char* action, const std::function<void(std::map<std::string, std::string>&)>& each) {
    for (int tries = 0;; ++tries) {
      size_t before = r.list.channels.size();
      Rows reader([&](auto& row) { if (r.list.channels.size() < most) each(row); else r.list.truncated = true; });
      tvnet::Request q{api(r.config, action), "", "", 0}; q.silenceMs = 90000;
      auto reply = http.get(q, halt, [&](const char* d, size_t n) { reader.json.feed(d, n); count = (int)r.list.channels.size(); return !reader.json.broken && !r.list.truncated; });
      if (halt) return false;
      if (r.list.truncated) return true;
      if (reply.ok() && reader.json.done) return true;
      if (reply.ok() && !reader.json.started) return true;   // painel sem essa parte: resposta vazia
      if (reader.json.broken && !reader.json.started) return true;
      r.list.channels.resize(before);
      if (tries) { LOG("lista: %s, http %ld %s", action, reply.status, reply.detail.c_str()); r.error = reply.ok() || reader.json.broken ? "O servidor mandou uma resposta incompleta. Tente de novo." : why(reply); return false; }
      for (int i = 0; i < 10 && !halt; ++i) SDL_Delay(100);
    }
  }
  bool xtream(tvnet::Http& http, Loaded& r) {
    auto& c = r.config;
    std::map<std::string, std::string> user; std::string formats; bool seen = false;
    JsonStream login;
    login.value = [&](const std::string& v) {
      if (login.path[0].key != "user_info") return;
      seen = true;
      if (login.path.size() == 2) user[login.path[1].key] = v; else if (login.path.size() == 3 && login.path[1].key == "allowed_output_formats") formats += v + " ";
    };
    auto reply = http.get({api(c, ""), "", "", 30000}, halt, [&](const char* d, size_t n) { return login.feed(d, n); });
    if (halt) return false;
    if (reply.fail != tvnet::Fail::None && reply.fail != tvnet::Fail::Sink) { r.error = why(reply); return false; }
    if (reply.fail == tvnet::Fail::None && !reply.ok()) { r.error = why(reply); return false; }
    if (!seen) { r.error = "Esse servidor não respondeu como Xtream. Confira o endereço e a porta."; return false; }
    if (user["auth"] != "1" && user["auth"] != "true") { r.error = "Usuário ou senha incorretos."; return false; }
    auto status = lower(user["status"]);
    if (status == "expired") { r.error = "Essa conta está vencida."; return false; }
    if (status == "banned" || status == "disabled") { r.error = "Essa conta está bloqueada pelo provedor."; return false; }
    c.expires = std::atoll(user["exp_date"].c_str()); c.connections = std::atoi(user["max_connections"].c_str());
    std::string live = formats.empty() || formats.find("ts") != std::string::npos ? ".ts" : ".m3u8";
    std::string who = "/" + encode(c.user) + "/" + encode(c.pass) + "/";
    auto part = [&](int number, const char* cats, const char* items, const std::function<bool(std::map<std::string, std::string>&, Channel&)>& fill) {
      stage = number;
      std::map<std::string, std::string> names;
      if (!rows(http, r, cats, [&](auto& row) { names[row["category_id"]] = row["category_name"]; })) return false;
      return rows(http, r, items, [&](auto& row) {
        Channel ch;
        ch.name = std::string(trim(row["name"]));
        ch.group = names.count(row["category_id"]) ? names[row["category_id"]] : "";
        if (fill(row, ch) && !ch.name.empty()) r.list.channels.push_back(std::move(ch));
      });
    };
    auto number = [](const std::string& s) { return !s.empty() && s.size() < 10 && s.find_first_not_of("0123456789") == std::string::npos; };
    bool ok = part(2, "get_live_categories", "get_live_streams", [&](auto& row, Channel& ch) {
      if (!number(row["stream_id"])) return false;
      ch.url = c.server + "/live" + who + row["stream_id"] + live; ch.logo = row["stream_icon"]; ch.epg = row["epg_channel_id"]; return true; })
    && part(3, "get_vod_categories", "get_vod_streams", [&](auto& row, Channel& ch) {
      if (!number(row["stream_id"])) return false;
      std::string ext = row["container_extension"].empty() ? "mp4" : row["container_extension"];
      ch.url = c.server + "/movie" + who + row["stream_id"] + "." + ext; ch.logo = row["stream_icon"]; ch.rating = ratingOf(row["rating"]); ch.year = yearIn(row["year"]); return true; })
    && part(4, "get_series_categories", "get_series", [&](auto& row, Channel& ch) {
      if (!number(row["series_id"])) return false;
      ch.show = std::atoi(row["series_id"].c_str()); if (!ch.show) return false;
      ch.url = c.server + "/series" + who + "serie-" + row["series_id"]; ch.logo = row["cover"]; ch.rating = ratingOf(row["rating"]);
      ch.plot = shorten(std::string(trim(row["plot"])), 400); ch.year = yearIn(row["releaseDate"].empty() ? row["release_date"] : row["releaseDate"]); return true; });
    if (!ok) return false;
    if (r.list.channels.empty()) { r.error = "O login funcionou, mas a conta veio sem canais, filmes ou séries."; return false; }
    return true;
  }
  void infoLoop() {
    tvnet::Http http;
    while (true) {
      SDL_LockMutex(mu);
      while (!quit && !haveQuery) SDL_WaitCondition(cv, mu);
      if (quit) { SDL_UnlockMutex(mu); return; }
      Query q = std::move(query); haveQuery = false;
      SDL_UnlockMutex(mu);
      InfoReader reader;
      reader.show = q.name; reader.base = q.config.server + "/series/" + encode(q.config.user) + "/" + encode(q.config.pass) + "/";
      reader.tail = "#serie-" + std::to_string(q.show);
      std::string url = api(q.config, q.series ? "get_series_info&series_id=" + std::to_string(q.show) : "get_vod_info&vod_id=" + q.movie);
      // Só o fechamento do app interrompe: cancelar uma lista não derruba os episódios.
      auto reply = http.get({url, "", "", 30000}, leaving, [&](const char* d, size_t n) { return reader.json.feed(d, n); });
      reader.sort();
      reader.out.star = q.star; reader.out.series = q.series; reader.out.age = q.age;
      reader.out.ok = reply.ok() && reader.json.done && (!q.series || !reader.out.episodes.empty());
      if (!reader.out.ok) LOG("detalhes: não vieram, http %ld %s", reply.status, reply.detail.c_str());
      SDL_LockMutex(mu);
      if (quit) { SDL_UnlockMutex(mu); return; }
      info = std::move(reader.out); haveInfo = true;
      SDL_UnlockMutex(mu);
    }
  }
};
}  // namespace tv
