// 360TV: player de IPTV para o Xbox 360. O mesmo código roda no PC (janela do SDL) e no console (vulkan4xenon).
// Base gráfica e de rede: Tube360 v0.4.1 (MIT, Pedro Henrique Quadro); veja LICENSE.
#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
#undef STB_TRUETYPE_IMPLEMENTATION
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#include "stb_image.h"

#include "gfx.hpp"
#include "tv/m3u.hpp"
#include "tv/catalog.hpp"
#include "tv/player.hpp"
#include "tv/logos.hpp"
#include "tv/updater.hpp"
#include "tv/source.hpp"
#include "tv/guide.hpp"
#include "tv/search.hpp"
#include "tv/update_key.hpp"

extern "C" const unsigned char* tv_asset(const char* name, size_t* size);  // tools/tv-embed.py

#ifdef __XSDK__
#include "xsdk/net.h"
#include "xsdk/xam.h"
// O console começa com 16 KB de recepção por conexão; 63 KB dão folga ao vídeo (mesmo valor do Tube360).
extern "C" const XsdkNetworkLimits xsdk_network_limits = {32, 8, 63, 16};
#endif

using gfx::Color;
using gfx::rgb;

namespace {
enum Font { BODY, SMALL, H2, TITLE, LOGO, NAME, CLOCK, BIG, TINY };
enum Icon { TV, FILM, SERIES, RADIO, STAR, HISTORY, GEAR, INFO, GLOBE, MUSIC, KIDS, ALL, SEARCH, BALL, PLAY, ARROW, CHECK, LIST, HEART, BOLT, WARN, GHOST, PLANET };
const Color WHITE = rgb(0xffffff), MUTED = rgb(0xa9b3ac), GREEN = rgb(0x5bdc12), LIME = rgb(0xa6ff3d), PANEL = {.03f, .055f, .045f, .84f};

struct Input {
  enum { UP, DOWN, LEFT, RIGHT, A, B, X, Y, LB, RB, START, N };
  bool held[N] = {}, fired[N] = {};
  uint64_t since[N] = {}, last[N] = {};
  void set(int b, bool down, uint64_t now) {
    if (down && !held[b]) { fired[b] = true; since[b] = last[b] = now; }
    held[b] = down;
  }
  void tick(uint64_t now) {
    for (int b = UP; b <= RIGHT; ++b) if (held[b] && now - since[b] > 380 && now - last[b] > 80) { fired[b] = true; last[b] = now; }
  }
  bool hit(int b) { bool f = fired[b]; fired[b] = false; return f; }
};

// Nomes de grupo das listas públicas em inglês, traduzidos só para a tela.
std::string groupLabel(const std::string& group) {
  static const char* names[][2] = {{"General", "Geral"}, {"Undefined", "Outros"}, {"Entertainment", "Entretenimento"}, {"Movies", "Filmes"},
      {"Series", "Séries"}, {"News", "Notícias"}, {"Religious", "Religiosos"}, {"Kids", "Infantil"}, {"Music", "Músicas"}, {"Sports", "Esportes"},
      {"Culture", "Cultura"}, {"Education", "Educação"}, {"Legislative", "Legislativo"}, {"Documentary", "Documentários"}, {"Animation", "Animação"},
      {"Lifestyle", "Estilo de vida"}, {"Business", "Negócios"}, {"Comedy", "Comédia"}, {"Classic", "Clássicos"}, {"Family", "Família"},
      {"Cooking", "Culinária"}, {"Travel", "Viagem"}, {"Outdoor", "Ar livre"}, {"Public", "Públicos"}, {"Shop", "Compras"}, {"Weather", "Clima"},
      {"Science", "Ciência"}, {"Relax", "Relaxar"}, {"Interactive", "Interativo"}};
  for (auto& n : names) if (group == n[0]) return n[1];
  return group.empty() ? "Outros" : group;
}

struct App {
  gfx::Gfx& g;
  std::string dir;
  gfx::Tex background, icons;
  tv::Playlist list;
  tv::Images logos{logo::W, logo::H, false, "logos", 64, 1024}, posters{logo::posterW, logo::posterH, true, "capas", 48, 400};
  tv::Catalog catalog;
  std::vector<int> rank;  // número do canal ao vivo, por posição na lista
  std::set<std::string> favorites;  // por endereço do canal
  Input in;
  bool quit = false;

  enum Screen { HOME, LIVE, PLAYER, MOVIES, SHOWS, ABOUT, SETTINGS, FAVORITES, HISTORIC, SEARCHING } screen = HOME;
  enum Zone { MENU, CATS, ROW } zone = MENU;
  int menu = 0, cat = 0, card = 0;
  std::vector<int> featured;

  std::vector<std::string> groups;  // vazio = todos; "*" = favoritos
  std::vector<int> shown;
  int group = 0, sel = 0, top = 0, groupTop = 0;
  bool inList = false;
  int kind = -1;                    // filtro vindo das categorias da tela inicial
  std::string toast; uint64_t toastUntil = 0;

  // Player: a sessão atual, as que ainda estão fechando e a fila por onde cima/baixo troca de canal.
  std::unique_ptr<tv::Session> session;
  std::vector<std::unique_ptr<tv::Session>> closing;
  std::vector<int> queue;
  int at = 0, playing = -1;  // playing = item da sessão aberta; at já pode ser o próximo
  Screen origin = HOME;
  SDL_AudioStream* audio = nullptr;
  gfx::Video video;
  float aspect = 0;
  uint64_t startAt = 0, infoUntil = 0, retryAt = 0, playedAt = 0, statsAt = 0;
  int retries = 0;
  double resumeAt = 0, seekWant = -1;  // onde começar / para onde o controle está avançando
  uint64_t seekAt = 0, endedAt = 0, savedAt = 0;
#include "tv/app_catalog.inc"
#include "tv/app_update.inc"
#include "tv/app_settings.inc"
#include "tv/app_saved.inc"
#include "tv/app_guide.inc"
#include "tv/app_search.inc"

  explicit App(gfx::Gfx& gfx, std::string folder) : g(gfx), dir(std::move(folder)) {}
  // Antes do SDL_Quit: as threads e o som dependem dele.
  void close() {
    updater.close(); source.close(); guides.close(); stopSession(); closing.clear();
    logos.close(g); posters.close(g);
    LOG("capas: %u baixadas, %u guardadas, %u sem imagem", posters.downloaded, posters.fromDisk, posters.failed);
    LOG("logos: %u baixados, %u guardados, %u sem imagem", logos.downloaded, logos.fromDisk, logos.failed);
    g.video = nullptr;
    if (video.set) gfx::videoDestroy(g, video);
    if (audio) SDL_DestroyAudioStream(audio);
    audio = nullptr;
  }

  // ------------------------------------------------------------ reprodução
  void stopSession() {
    if (session) { remember(SDL_GetTicks()); session->cancel(); closing.push_back(std::move(session)); }
    if (audio) { SDL_PauseAudioStreamDevice(audio); SDL_ClearAudioStream(audio); }
    video.ready = false;  // o canal novo não mostra a última imagem do anterior
  }
  void tune(uint64_t now, uint64_t wait) {
    stopSession();
    startAt = now + wait; retryAt = playedAt = 0; retries = 0; infoUntil = now + 5000; seekWant = -1; endedAt = 0;
  }
  bool vod() const { return !queue.empty() && list.channels[(size_t)queue[(size_t)at]].vod; }
  void play(const std::vector<int>& from, int index, uint64_t now, double begin = 0) {
    if (from.empty()) return;
    queue = from; at = index; origin = screen; screen = PLAYER;
    logos.forget(); posters.forget(); resumeAt = begin;
    tune(now, 0);
  }
  void leave() {
    stopSession(); screen = origin; toastUntil = 0; startAt = retryAt = 0;
    if (origin == MOVIES || origin == SHOWS) {
      auto& v = view(); auto& t = *current(v); int item = at;
      buildCats(v);  // "Continuar" pode ter mudado; o título escolhido continua o mesmo
      if (&t != current(v)) { v.cat = 0; v.sel = int(&t - titles(v).data()); }
      pick(v); aim(v, v.series ? (size_t)item : 0);
      return;
    }
    if (origin == FAVORITES || origin == HISTORIC || origin == SEARCHING) { backToShelf(); return; }
    if (origin == HOME) { if (at < (int)featured.size()) card = at; }
    else { filter(); if (at < (int)shown.size()) sel = at; if (shown.empty()) inList = false; }
  }
  // Uma vez por quadro, depois de gfx::begin.
  void pump(uint64_t now) {
    closing.erase(std::remove_if(closing.begin(), closing.end(), [](auto& s) { return s->finished(); }), closing.end());
    // Quem passa canais depressa não abre um monte de conexões: espera soltar o botão e as antigas fecharem.
    if (startAt && now >= startAt && closing.size() < 3) {
      const auto& c = list.channels[(size_t)queue[(size_t)at]];
      LOG("player: abrindo canal %d", queue[(size_t)at] + 1);
      session = std::make_unique<tv::Session>(tvnet::Request{c.url, c.agent, c.referrer}, audio, 4, c.vod ? resumeAt : 0);
      startAt = 0; playing = queue[(size_t)at];
    }
    if (!session) return;
    if (seekWant >= 0 && now >= seekAt) { session->seek(seekWant); seekWant = -1; }
    if (vod() && now - savedAt > 60000 && session->state == tv::State::Playing) remember(now);
    if (session->state == tv::State::Ended && vod()) {
      if (!endedAt) { endedAt = now; infoUntil = now + 5000; remember(now); }
      else if (at + 1 < (int)queue.size() && now - endedAt > 8000) { step(1, now); return; }
    }
    if (now - statsAt > 10000) {  // para saber pelo log se o console dá conta do canal
      statsAt = now;
      LOG("player: %dx%d, %u mostrados, %u perdidos, %u paradas, %u KB", session->width.load(), session->height.load(), session->shown, session->dropped, session->stalls, (unsigned)(session->bytes / 1024));
    }
    auto before = session->state;
    if (auto f = session->update(SDL_GetTicksNS())) {
      if (f->w != video.w || f->h != video.h || !video.set) { if (video.set) gfx::videoDestroy(g, video); gfx::videoCreate(g, video, f->w, f->h); }
      gfx::videoUpload(g, video, f->yuv.data(), f->yuv.size(), f->pts);
      video.bt709 = f->bt709; video.fullRange = f->fullRange; aspect = f->aspect;
      session->recycle(std::move(f));
    }
    if (before == session->state) { if (retryAt && now >= retryAt) { retryAt = 0; int keep = retries; tune(now, 0); retries = keep; } return; }
    if (session->state == tv::State::Playing) { if (!playedAt) { playedAt = now; infoUntil = now + 5000; LOG("player: tocando %dx%d", session->width.load(), session->height.load()); } }
    else if (session->state == tv::State::Failed) {
      LOG("player: %s [%s]", tv::problemText(session->problem()), session->detail().c_str());
      if (playedAt && now - playedAt > 60000) retries = 0;
      if (playedAt && session->live && retries < 3) { ++retries; retryAt = now + 2000u * (unsigned)retries; }  // caiu no meio: volta sozinho
    }
  }
  void player(uint64_t now) {
    gfx::rect(g, 0, 0, 1280, 720, rgb(0x000000));
    const auto& c = list.channels[(size_t)queue[(size_t)at]];
    bool movie = c.vod, more = movie && at + 1 < (int)queue.size();
    auto state = session ? session->state : tv::State::Connecting;
    if (video.ready && aspect > 0) {
      float pixel = g.pixelAspect;
      g.pixelAspect *= float(video.w) / float(video.h) / aspect;  // SD com pixel não quadrado
      gfx::videoQuad(g, 0, 0, 1280, 720);
      g.pixelAspect = pixel;
    }
    bool failed = state == tv::State::Failed && !retryAt, paused = session && session->paused;
    if (failed || state == tv::State::Ended) {
      panel(340, 250, 600, 170);
      std::string text = tv::problemText(session->problem());
      if (movie) for (auto& r : {std::pair<const char*, const char*>{"deste canal", "deste vídeo"}, {"a este canal", "a este vídeo"}, {"Este canal", "Este vídeo"}, {"O canal", "O servidor"}, {"do canal", "do vídeo"}, {"Canal com", "Vídeo com"}})
        if (size_t p = text.find(r.first); p != std::string::npos) text.replace(p, std::strlen(r.first), r.second);
      bool next = more && state == tv::State::Ended;
      if (next) text = "Próximo episódio em " + std::to_string(endedAt && now - endedAt < 8000 ? 8 - int((now - endedAt) / 1000) : 1);
      label(H2, next ? text : state == tv::State::Ended ? "O vídeo terminou" : text, 640, 306, WHITE, 550, 1);
      label(BODY, next ? "Aperte A para ir agora ou B para voltar" : movie ? "Aperte A para tocar de novo ou B para voltar" : "Aperte A para tentar de novo ou troque de canal", 640, 356, MUTED, 550, 1);
    } else if (state != tv::State::Playing) {
      gfx::rect(g, 500, 300, 280, 110, {0, 0, 0, .62f}, 14);
      for (int i = 0; i < 3; ++i) {
        float wave = .5f + .5f * std::sin(float(now % 1200) / 1200 * 6.2832f - i * .9f);
        gfx::rect(g, 602.f + i * 32, 326, 14, 14, {GREEN.r, GREEN.g, GREEN.b, .25f + .75f * wave}, 7);
      }
      label(BODY, retryAt ? "Sinal caiu, reconectando" : state == tv::State::Buffering ? "Carregando" : "Conectando", 640, 374, WHITE, 270, 1);
    } else if (paused) {
      gfx::rect(g, 590, 310, 100, 100, {0, 0, 0, .62f}, 50);
      gfx::rect(g, 620, 336, 14, 48, WHITE, 3); gfx::rect(g, 646, 336, 14, 48, WHITE, 3);
    }
    if (now >= infoUntil && state == tv::State::Playing && !paused) return;
    gfx::vgrad(g, 0, 470, 1280, 250, {0, 0, 0, 0}, {0, 0, 0, .92f});
    if (movie) { movieBar(now, c, failed || state == tv::State::Ended, paused, more); return; }
    badge(c, 52, 556, 104, 64, H2);
    char number[16]; std::snprintf(number, sizeof(number), "%03d", rank[(size_t)queue[(size_t)at]]);
    int index = queue[(size_t)at]; auto air = airing(index);
    float line = air.now || air.next ? 560 : 572;
    label(TITLE, number, 180, line, GREEN, 80);
    label(TITLE, c.name, 244, line, WHITE, 640);
    if (air.now) {
      label(BODY, air.now->title, 180, 590, WHITE, 640);
      guideBar(*air.now, 180, 606, 640);
      label(SMALL, hour(air.now->start) + " às " + hour(air.now->stop) + (air.next ? "    A seguir: " + air.next->title : ""), 180, 628, MUTED, 1050);
    } else if (air.next) label(BODY, "A seguir, às " + hour(air.next->start) + ": " + air.next->title, 180, 594, MUTED, 640);
    else label(BODY, groupLabel(primary(c.group)), 180, 606, MUTED, 400);
    if (favorite(queue[(size_t)at])) icon(STAR, 1216, 572, 26, LIME);
    if (session && state == tv::State::Playing) {
      std::string info = std::to_string(session->width.load()) + "x" + std::to_string(session->height.load());
      if (session->live) info = "AO VIVO   " + info;
      if (!session->hasAudio) info = (session->soundUnsupported ? "Som sem suporte   " : "Sem som   ") + info;
      label(BODY, info, 1232, 602, WHITE, 400, 2);
    }
    footer({{'A', failed || state == tv::State::Ended ? "Tentar de novo" : paused ? "Continuar" : "Pausar"}, {'B', "Voltar"}, {'X', "Favoritar"}});
  }

  static std::string timeText(double seconds) {
    int s = std::max(0, int(seconds)); char out[16];
    if (s >= 3600) std::snprintf(out, sizeof(out), "%d:%02d:%02d", s / 3600, s / 60 % 60, s % 60); else std::snprintf(out, sizeof(out), "%d:%02d", s / 60, s % 60);
    return out;
  }
  void movieBar(uint64_t, const tv::Channel& c, bool over, bool paused, bool more) {
    auto p = tv::parseName(c.name);
    label(TITLE, p.title, 52, 552, WHITE, 900);
    std::string under = p.number ? "T" + std::to_string(p.season) + ":E" + std::to_string(p.number) + (p.episode.empty() ? "" : " – " + p.episode) : p.year ? std::to_string(p.year) : "";
    label(BODY, under, 52, 584, MUTED, 800);
    double total = session ? session->duration.load() : 0, pos = seekWant >= 0 ? seekWant : session ? session->position() : resumeAt;
    if (session && session->width) {
      std::string info = std::to_string(session->width.load()) + "x" + std::to_string(session->height.load());
      if (!session->hasAudio && playedAt) info = (session->soundUnsupported ? "Som sem suporte   " : "") + info;
      label(BODY, info, 1232, 584, WHITE, 420, 2);
    }
    float width = 1180;
    gfx::rect(g, 52, 607, width, 7, rgb(0xffffff, .25f), 3);
    if (total > 0) {
      float x = width * float(std::clamp(pos / total, 0., 1.));
      gfx::rect(g, 52, 607, std::max(7.f, x), 7, GREEN, 3); gfx::rect(g, 52 + x - 8, 602, 17, 17, WHITE, 8.5f);
      label(SMALL, timeText(total), 1232, 634, WHITE, 120, 2);
    }
    label(SMALL, timeText(pos), 52, 634, WHITE, 120);
    if (more) footer({{'A', over ? "Continuar" : paused ? "Continuar" : "Pausar"}, {'B', "Voltar"}, {'Y', "Próximo episódio"}}, "Esquerda e direita: 15 segundos");
    else footer({{'A', over ? "Tocar de novo" : paused ? "Continuar" : "Pausar"}, {'B', "Voltar"}}, "Esquerda e direita: 15 segundos");
  }

  // ------------------------------------------------------------ dados
  static std::string read(const std::string& path) {
    std::string out;
    if (FILE* f = std::fopen(path.c_str(), "rb")) {
      char buf[16384];
      for (size_t n; (n = std::fread(buf, 1, sizeof(buf), f)) > 0;) out.append(buf, n);
      std::fclose(f);
    }
    return out;
  }
  bool texture(const char* file, gfx::Tex& t) {
    size_t size = 0;
    const auto* bytes = tv_asset(file, &size);
    int w = 0, h = 0, n = 0;
    unsigned char* px = !bytes ? nullptr : stbi_load_from_memory(bytes, (int)size, &w, &h, &n, 4);
    if (!px) { LOG("imagem ausente ou inválida: %s", file); return false; }
    t = gfx::makeImage(g, w, h, VK_FORMAT_R8G8B8A8_UNORM, true);
    gfx::upload(g, t, px, (size_t)w * h * 4);
    stbi_image_free(px);
    return true;
  }
  bool load() {
    if (!texture("tv-fundo.png", background) || !texture("tv-icones.png", icons) || !startUpdates()) return false;
    std::string text = read(dir + "favoritos.txt");
    for (size_t at = 0; at < text.size();) {
      size_t end = std::min(text.find('\n', at), text.size());
      if (end > at) favorites.insert(text.substr(at, end - at));
      at = end + 1;
    }
    loadHistory();
    startSource();
    logos.start(dir); posters.start(dir);
    return true;
  }
  static std::string primary(const std::string& group) { return group.substr(0, group.find(';')); }
  bool favorite(int i) const { return favorites.count(list.channels[(size_t)i].url) > 0; }
  void refeature() {  // favoritos primeiro; completa com o começo da lista
    featured.clear();
    for (int pass = 0; pass < 2; ++pass)
      for (int i : catalog.live) if (featured.size() < 24 && favorite(i) == (pass == 0)) featured.push_back(i);
    card = std::clamp(card, 0, std::max(0, (int)featured.size() - 1));
  }
  bool saveFavorites() {
    return tv::replaceFile(dir + "favoritos.txt", [&](FILE* f) { bool ok = true; for (auto& u : favorites) ok = std::fprintf(f, "%s\n", u.c_str()) > 0 && ok; return ok; });
  }
  void toggleFavorite(int i, uint64_t now, std::string name = "") {
    const auto& c = list.channels[(size_t)i];
    if (name.empty()) name = c.name;
    bool add = !favorite(i);
    if (add) favorites.insert(c.url); else favorites.erase(c.url);
    bool ok = saveFavorites();
    say(!ok ? "Não consegui salvar os favoritos" : add ? name + " nos favoritos" : name + " saiu dos favoritos", now);
  }
  void say(std::string text, uint64_t now) { toast = std::move(text); toastUntil = now + 2500; }
  void filter() {
    shown.clear();
    const auto& name = groups[(size_t)group];
    for (int i : catalog.live) {
      const auto& c = list.channels[(size_t)i];
      bool ok = kind >= 0 ? tv::matches(c, (tv::Kind)kind) : name.empty() || (name == "*" ? favorite(i) : primary(c.group) == name);
      if (ok) shown.push_back(i);
    }
    sel = std::clamp(sel, 0, std::max(0, (int)shown.size() - 1));
  }
  void openLive(int groupIndex, int category = -1) {
    screen = LIVE; group = groupIndex; kind = category; sel = top = 0; inList = category >= 0; filter();
    if (shown.empty()) inList = false;
  }

  // ------------------------------------------------------------ desenho
  void icon(int i, float cx, float cy, float size, Color c) {
    float u = (i % 8) / 8.f, v = (i / 8) / 3.f, w = 1 / 8.f;
    if (size < 0) { size = -size; u += w; w = -w; }  // tamanho negativo = espelhado (seta para a esquerda)
    gfx::imagePart(g, icons, cx - size / 2, cy - size / 2, size, size, u, v, u + w, v + 1 / 3.f, c);
  }
  float center(int font, float cy) const {  // topo da linha para a maiúscula ficar centrada em cy
    const auto& f = g.fonts[(size_t)font];
    return cy - f.ascent + .36f * f.size;
  }
  float label(int font, const std::string& s, float x, float cy, Color c, float maxW, int align = 0) {
    return gfx::text(g, font, gfx::ellipsize(g, font, s, maxW), x, center(font, cy), c, align);
  }
  void panel(float x, float y, float w, float h, float r = 12) {
    gfx::rect(g, x, y, w, h, {.30f, .42f, .34f, .42f}, r);
    gfx::rect(g, x + 1, y + 1, w - 2, h - 2, PANEL, r - 1);
  }
  void focus(float x, float y, float w, float h, float r = 10) {  // item verde cheio, com brilho em volta
    gfx::rect(g, x, y, w, h, {.36f, .95f, .08f, .40f}, r, 14);
    gfx::rect(g, x - 1, y - 1, w + 2, h + 2, LIME, r + 1);
    gfx::vgrad(g, x + 1, y + 1, w - 2, h - 2, rgb(0x56c514), rgb(0x2a7d05), r - 1);
  }
  void outline(float x, float y, float w, float h, float r = 10) {  // cartão escuro com borda acesa
    gfx::rect(g, x, y, w, h, {.36f, .95f, .08f, .45f}, r, 14);
    gfx::rect(g, x - 3, y - 3, w + 6, h + 6, LIME, r + 3);
    gfx::vgrad(g, x, y, w, h, rgb(0x1d4a10), rgb(0x0f2a0a), r);
  }
  void section(const char* name, float x, float cy) {
    gfx::rect(g, x, cy - 10, 5, 20, GREEN, 2);
    label(H2, name, x + 16, cy, WHITE, 400);
  }
  void header(const char* where) {
    float x = 52 + gfx::text(g, LOGO, "360", 52, center(LOGO, 52), GREEN);
    x += gfx::text(g, LOGO, "TV", x, center(LOGO, 52), WHITE) + 22;
    gfx::rect(g, x, 32, 2, 40, rgb(0xffffff, .5f));
    label(TITLE, where, x + 24, 52, WHITE, 500);
    std::time_t t = std::time(nullptr);
    if (const std::tm* now = std::localtime(&t)) {
      char clock[16], date[24];
      std::strftime(clock, sizeof(clock), "%H:%M", now); std::strftime(date, sizeof(date), "%d/%m/%Y", now);
      float w = gfx::textWidth(g, BODY, date);
      label(BODY, date, 1232, 52, WHITE, 200, 2);
      label(CLOCK, clock, 1232 - w - 24, 52, WHITE, 200, 2);
    }
  }
  void footer(std::initializer_list<std::pair<char, const char*>> hints, const std::string& right = "", bool shoulders = false) {
    gfx::rect(g, 32, 652, 1216, 1, rgb(0xffffff, .14f));
    float x = 66;
    for (auto& h : hints) {
      Color c = h.first == 'A' ? rgb(0x4fae12) : h.first == 'B' ? rgb(0xc81e1e) : h.first == 'X' ? rgb(0x1667d9) : rgb(0xe0a800);
      gfx::rect(g, x - 14, 668, 28, 28, c, 14);
      gfx::text(g, SMALL, std::string(1, h.first), x, center(SMALL, 682), WHITE, 1);
      x += 24 + label(BODY, h.second, x + 24, 682, WHITE, 260) + 44;
    }
    if (shoulders) {
      for (const char* n : {"LB", "RB"}) { gfx::rect(g, x - 14, 671, 34, 22, WHITE, 5); gfx::rect(g, x - 12.5f, 672.5f, 31, 19, rgb(0x0b140e), 4); label(TINY, n, x + 3, 682, WHITE, 30, 1); x += 40; }
      label(BODY, "Trocar de aba", x - 8, 682, WHITE, 200);
    }
    label(SMALL, !right.empty() ? right : source.stage ? "Atualizando a sua lista" : std::to_string(catalog.live.size()) + (catalog.live.size() == 1 ? " canal na sua lista" : " canais na sua lista"), 1232, 682, MUTED, 360, 2);
  }
  // O logo do canal; enquanto não chega, ou se não existe, iniciais sobre uma cor fixa por canal.
  void badge(const tv::Channel& c, float x, float y, float w, float h, int font) {
    // Com vídeo na tela só o canal atual pode pedir logo, e depois que a imagem firmou.
    uint64_t now = SDL_GetTicks();
    if (const auto* slot = logos.get(c.logo, now, screen != PLAYER || (playedAt && now - playedAt > 1500))) {
      gfx::rect(g, x, y, w, h, slot->lightTile ? rgb(0xeef2ef) : rgb(0x16241c), 7);
      float pad = slot->opaque ? 2 : 5, scale = std::min((w - 2 * pad) / logo::W, (h - 2 * pad) / logo::H), iw = logo::W * scale, ih = logo::H * scale;
      gfx::image(g, slot->tex, x + (w - iw) / 2, y + (h - ih) / 2, iw, ih);
      return;
    }
    unsigned hash = 2166136261u;
    for (unsigned char ch : c.name) hash = (hash ^ ch) * 16777619u;
    static const unsigned colors[] = {0x1f5fbf, 0xb3261e, 0x7a3fc4, 0x0f8a7a, 0xb86a00, 0x3d7a1f, 0xa8326e, 0x44566c};
    gfx::rect(g, x, y, w, h, rgb(colors[hash % 8]), 7);
    std::string text; bool start = true;
    for (size_t i = 0; i < c.name.size() && text.size() < 3; ++i) {
      unsigned char ch = (unsigned char)c.name[i];
      bool word = (ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || ch >= 128;
      if (ch == '(' || ch == '[') break;
      if (word && start && ch < 128) text += (char)(ch >= 'a' && ch <= 'z' ? ch - 32 : ch);
      start = !word;
    }
    gfx::text(g, font, text, x + w / 2, center(font, y + h / 2), WHITE, 1);
  }
  void preview(const tv::Channel* c, float x, float y, float w, float h) {
    gfx::rect(g, x - 2, y - 2, w + 4, h + 4, {.45f, .55f, .48f, .7f}, 11);
    gfx::vgrad(g, x, y, w, h, rgb(0x14231a), rgb(0x070c09), 9);
    icon(c ? PLAY : TV, x + w / 2, y + h / 2 - 16, 68, rgb(0xffffff, .85f));
    label(BODY, c ? c->name : "Nenhum canal", x + w / 2, y + h / 2 + 48, MUTED, w - 60, 1);
  }
  void home() {
    header("Início");
    static const struct { const char* name; int icon; } items[] = {{"TV ao Vivo", TV}, {"Filmes", FILM}, {"Séries", SERIES}, {"Rádios", RADIO},
        {"Favoritos", STAR}, {"Assistidos", HISTORY}, {"Configurações", GEAR}, {"Sobre", INFO}};
    panel(30, 98, 246, 540);
    for (int i = 0; i < 8; ++i) {
      float y = 106 + i * 65;
      bool on = i == menu && zone == MENU;
      if (on) focus(36, y, 234, 58);
      else if (i == menu) gfx::rect(g, 36, y, 234, 58, rgb(0x5bdc12, .16f), 10);
      if (!on && i < 7 && i + 1 != menu) gfx::rect(g, 50, y + 61, 206, 1, rgb(0xffffff, .10f));
      icon(items[i].icon, 72, y + 29, 32, WHITE);
      label(BODY, items[i].name, 108, y + 29, WHITE, 140);
      if (on) icon(ARROW, 252, y + 29, 20, WHITE);
      if (i == 7 && hasUpdate()) { gfx::rect(g, 170, y + 19, 62, 20, on ? WHITE : GREEN, 10); label(TINY, "NOVA", 201, y + 29, rgb(0x0c1a0a), 60, 1); }
    }
    const tv::Channel* c = featured.empty() ? nullptr : &list.channels[(size_t)featured[(size_t)card]];
    panel(802, 98, 450, 246);
    preview(c, 300, 100, 494, 242);
    if (c) {
      badge(*c, 824, 120, 92, 56, H2);
      label(TITLE, c->name, 934, 134, WHITE, 300);
      gfx::rect(g, 934, 154, 100, 26, rgb(0x5bdc12, .9f), 13); gfx::rect(g, 936, 156, 96, 22, rgb(0x0f2a0a), 11);
      gfx::rect(g, 944, 163, 8, 8, GREEN, 4); label(SMALL, "AO VIVO", 957, 167, WHITE, 80);
      if (favorite(featured[(size_t)card])) icon(STAR, 1054, 167, 22, LIME);
      label(SMALL, groupLabel(primary(c->group)), 824, 202, MUTED, 410);
      guideBox(featured[(size_t)card], 824, 234, 406, 328, false);
    } else {
      label(H2, "Coloque sua lista", 824, 136, WHITE, 400);
      label(SMALL, source.stage ? progressText() : "Abra Configurações e escolha de onde ela vem", 824, 170, MUTED, 410);
    }
    section("Categorias", 300, 372);
    static const struct { const char* name; int icon; tv::Kind kind; } cats[] = {{"Esportes", BALL, tv::Kind::Sports}, {"Filmes", FILM, tv::Kind::Movies},
        {"Séries", SERIES, tv::Kind::Series}, {"Notícias", GLOBE, tv::Kind::News}, {"Músicas", MUSIC, tv::Kind::Music},
        {"Infantil", KIDS, tv::Kind::Kids}, {"Todos", ALL, tv::Kind::All}};
    for (int i = 0; i < 7; ++i) {
      float x = 300 + i * 137, y = 394;
      if (zone == CATS && i == cat) outline(x, y, 128, 90); else { panel(x, y, 128, 90, 10); }
      icon(cats[i].icon, x + 64, y + 34, 38, WHITE);
      label(BODY, cats[i].name, x + 64, y + 70, WHITE, 120, 1);
    }
    section("Canais em Destaque", 300, 514);
    int first = std::clamp(card - 3, 0, std::max(0, (int)featured.size() - 7));
    for (int i = 0; i < 7 && first + i < (int)featured.size(); ++i) {
      float x = 300 + i * 137, y = 536;
      const auto& ch = list.channels[(size_t)featured[(size_t)(first + i)]];
      if (zone == ROW && first + i == card) outline(x, y, 128, 98); else panel(x, y, 128, 98, 10);
      badge(ch, x + 12, y + 16, 104, 66, TITLE);
    }
    if (first > 0) icon(ARROW, 288, 585, -18, WHITE);
    if (first + 7 < (int)featured.size()) icon(ARROW, 1262, 585, 18, WHITE);
    if (zone == ROW) footer({{'A', "Assistir"}, {'B', "Voltar"}, {'X', "Favoritar"}, {'Y', "Buscar"}});
    else footer({{'A', "Selecionar"}, {'B', zone == MENU ? "Sair" : "Voltar"}, {'Y', "Buscar"}});
  }
  void live() {
    header(kind >= 0 ? "Categoria" : "TV ao Vivo");
    tabs(0);
    panel(30, 134, 246, 504);
    const int rows = 8;
    groupTop = std::clamp(groupTop, std::max(0, group - rows + 1), group);
    for (int i = 0; i < rows && groupTop + i < (int)groups.size(); ++i) {
      int k = groupTop + i; float y = 141 + i * 62;
      bool on = k == group && kind < 0;
      if (on && !inList) focus(36, y, 234, 52);
      else if (on) gfx::rect(g, 36, y, 234, 52, rgb(0x5bdc12, .22f), 10);
      icon(groups[(size_t)k].empty() ? TV : groups[(size_t)k] == "*" ? STAR : ALL, 64, y + 26, 24, WHITE);
      label(BODY, groups[(size_t)k].empty() ? "Todos os Canais" : groups[(size_t)k] == "*" ? "Favoritos" : groupLabel(groups[(size_t)k]), 90, y + 26, WHITE, 174);
    }
    panel(288, 134, 480, 504);
    top = std::clamp(top, std::max(0, sel - rows + 1), sel);
    for (int i = 0; i < rows && top + i < (int)shown.size(); ++i) {
      int k = top + i, index = shown[(size_t)k]; float y = 141 + i * 62;
      const auto& c = list.channels[(size_t)index];
      if (k == sel && inList) focus(294, y, 454, 52);
      else if (i) gfx::rect(g, 306, y - 5, 430, 1, rgb(0xffffff, .10f));
      char number[16]; std::snprintf(number, sizeof(number), "%03d", rank[(size_t)index]);
      label(BODY, number, 308, y + 26, WHITE, 70);
      badge(c, 376, y + 6, 62, 40, BODY);
      bool star = favorite(index);
      auto air = airing(index);
      label(BODY, c.name, 452, y + (air.now ? 16 : 26), WHITE, star ? 254 : 284);
      if (air.now) label(TINY, air.now->title, 452, y + 38, k == sel && inList ? WHITE : MUTED, star ? 254 : 284);
      if (star) icon(STAR, 728, y + 26, 20, LIME);
    }
    if (shown.empty()) label(BODY, list.channels.empty() ? "Coloque sua lista em Configurações" : "Nenhum canal aqui", 528, 368, MUTED, 440, 1);
    if ((int)shown.size() > rows) {
      float h = std::max(30.f, 488.f * rows / shown.size()), y = 142 + (488 - h) * top / (shown.size() - rows);
      gfx::rect(g, 756, 142, 5, 488, rgb(0xffffff, .12f), 2); gfx::rect(g, 756, y, 5, h, GREEN, 2);
    }
    const tv::Channel* c = shown.empty() ? nullptr : &list.channels[(size_t)shown[(size_t)sel]];
    preview(c, 784, 136, 466, 262);
    if (c) {
      label(TITLE, c->name, 784, 424, WHITE, 466);
      label(SMALL, groupLabel(primary(c->group)), 784, 453, MUTED, 466);
      gfx::rect(g, 784, 470, 466, 1, rgb(0xffffff, .14f));
      guideBox(shown[(size_t)sel], 784, 492, 466, 636, true);
    }
    footer({{'A', inList ? "Assistir" : "Abrir"}, {'B', "Voltar"}, {'X', "Favoritar"}, {'Y', "Buscar"}}, "", true);
  }
  void draw(uint64_t now) {
    // O fundo é do tamanho do canvas; em TV 4:3 ele estica junto com a margem de segurança.
    gfx::image(g, background, 0, 0, 1280, 720);
    if (screen == PLAYER) player(now); else if (screen == HOME) home(); else if (screen == LIVE) live(); else if (screen == ABOUT) about(); else if (screen == SETTINGS) settings(now); else if (shelfOn()) savedScreen(now); else catalogScreen();
    if (dialog) drawDialog(now);
    if (typing) drawKeyboard(now);
    if (now < toastUntil) {
      std::string text = gfx::ellipsize(g, BODY, toast, 900);
      float w = gfx::textWidth(g, BODY, text) + 56;
      gfx::rect(g, 640 - w / 2, 588, w, 46, GREEN, 23); gfx::rect(g, 641 - w / 2, 589, w - 2, 44, rgb(0x0c1a0a), 22);
      gfx::text(g, BODY, text, 640, center(BODY, 611), WHITE, 1);
    }
  }

  // ------------------------------------------------------------ controle
  void update(uint64_t now) {
    bool up = in.hit(Input::UP), down = in.hit(Input::DOWN), left = in.hit(Input::LEFT), right = in.hit(Input::RIGHT);
    bool a = in.hit(Input::A), b = in.hit(Input::B), x = in.hit(Input::X);
    bool y = in.hit(Input::Y), lb = in.hit(Input::LB), rb = in.hit(Input::RB), start = in.hit(Input::START);
    if (dialog) { dialogInput(now, up, down, left, right, a, b); return; }
    if (typing) { keyboardInput(up, down, left, right, a, b, x, y, lb, rb, start); return; }
    if (screen == SETTINGS && (waiting || inForm || !(lb || rb))) { settingsInput(now, up, down, left, right, a, b); return; }
    if (screen == ABOUT) { aboutInput(up, down, a, b); return; }
    if ((lb || rb) && screen != PLAYER && screen != HOME) { shoulder(rb ? 1 : -1); return; }
    if (screen == SEARCHING && shelf().focus == Shelf::CATS) { searchKeysInput(up, down, left, right, a, b, x, y, start); return; }
    if (y && screen == SEARCHING) { shelf().focus = Shelf::CATS; return; }
    if (y && screen != PLAYER) { openSearch(); return; }
    if (shelfOn()) { shelfInput(now, up, down, left, right, a, b, x); return; }
    if (screen == MOVIES || screen == SHOWS) { catalogInput(now, up, down, left, right, a, b, x); return; }
    if (screen == PLAYER && vod()) {
      if (b) { leave(); return; }
      if (y && at + 1 < (int)queue.size()) { step(1, now); return; }
      if (up || down || x || y) infoUntil = now + 5000;
      if (!session) return;
      if ((left || right) && session->canSeek()) {
        double from = seekWant >= 0 ? seekWant : session->position();
        seekWant = std::clamp(from + (right ? 15 : -15), 0., std::max(0., session->duration - 5));
        seekAt = now + 450; infoUntil = now + 5000;
      }
      if (a) {
        if (session->state == tv::State::Ended && at + 1 < (int)queue.size()) step(1, now);
        else if (session->state == tv::State::Ended) { resumeAt = 0; tune(now, 0); }
        else if (session->state == tv::State::Failed) { if (playedAt) resumeAt = session->position(); tune(now, 0); }
        else { session->pause(!session->paused); infoUntil = now + 3000; }
      }
      return;
    }
    if (screen == PLAYER) {
      if (b) { leave(); return; }
      if (up || down) { at = (at + (down ? 1 : (int)queue.size() - 1)) % (int)queue.size(); tune(now, 350); return; }
      if (left || right || y) infoUntil = now + 5000;
      if (x) { toggleFavorite(queue[(size_t)at], now); infoUntil = now + 5000; }
      if (a && session) {
        if (session->state == tv::State::Failed || session->state == tv::State::Ended) tune(now, 0);
        else { session->pause(!session->paused); infoUntil = now + 3000; }
      }
      return;
    }
    if (screen == HOME) {
      if (zone == MENU) {
        if (up && menu > 0) --menu;
        if (down && menu < 7) ++menu;
        if (right) zone = CATS;
        if (b) quit = true;
        if (a) {
          if (menu == 0) openLive(0);
          else if (menu == 1) openCatalog(false);
          else if (menu == 2) openCatalog(true);
          else if (menu == 4) openShelf(false);
          else if (menu == 5) openShelf(true);
          else if (menu == 6) openSettings();
          else if (menu == 7) { screen = ABOUT; newsTop = 0; }
          else say("Essa tela ainda está sendo feita", now);
        }
      } else if (zone == CATS) {
        if (left) { if (cat > 0) --cat; else zone = MENU; }
        if (right && cat < 6) ++cat;
        if (down && !featured.empty()) zone = ROW;
        if (b) zone = MENU;
        static const tv::Kind kinds[] = {tv::Kind::Sports, tv::Kind::Movies, tv::Kind::Series, tv::Kind::News, tv::Kind::Music, tv::Kind::Kids, tv::Kind::All};
        if (a && cat == 1 && !catalog.movies.empty()) openCatalog(false);
        else if (a && cat == 2 && !catalog.series.empty()) openCatalog(true);
        else if (a) openLive(0, cat == 6 ? -1 : (int)kinds[cat]);
      } else {
        if (left) { if (card > 0) --card; else zone = MENU; }
        if (right && card + 1 < (int)featured.size()) ++card;
        if (up) zone = CATS;
        if (b) zone = MENU;
        if (x) toggleFavorite(featured[(size_t)card], now);
        if (a) play(featured, card, now);
      }
      return;
    }
    if (!inList) {
      int before = group;
      if (up && group > 0) --group;
      if (down && group + 1 < (int)groups.size()) ++group;
      if (group != before || ((up || down) && kind >= 0)) { kind = -1; sel = top = 0; filter(); }
      if ((right || a) && !shown.empty()) inList = true;
      if (b) { screen = HOME; refeature(); }
      return;
    }
    int step = up ? -1 : down ? 1 : 0;
    if (step && !shown.empty()) sel = std::clamp(sel + step, 0, (int)shown.size() - 1);
    if (x && !shown.empty()) {
      toggleFavorite(shown[(size_t)sel], now);
      if (kind < 0 && groups[(size_t)group] == "*") { filter(); if (shown.empty()) inList = false; }
    }
    if (a) { play(shown, sel, now); return; }
    if (left) inList = false;
    if (b) { if (kind >= 0) { screen = HOME; refeature(); } else inList = false; }
  }
};

bool reopen = false;  // a versão nova entra: abre o lançador de novo
int run() {
#ifdef __XSDK__
  std::string dir;
  SDL_SetHint("SDL_AUDIO_XSDK_HARDWARE_THREAD", "1");
  bool ok = SDL_Init(SDL_INIT_GAMEPAD | SDL_INIT_EVENTS);
  yt::placeThread("presentation", 0, 2);
#else
  std::string dir = std::getenv("TV_ASSETS") ? std::getenv("TV_ASSETS") : "assets";
  if (!dir.empty() && dir.back() != '/') dir += '/';
  bool ok = SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD);
#endif
  if (!ok) { LOG("SDL: %s", SDL_GetError()); return 1; }
  static gfx::Gfx g{};
  if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) LOG("som indisponível: %s", SDL_GetError());  // sem som o vídeo ainda toca
  // Só no PC: TV_SHOT grava a tela e sai (TV_SHOT_MS = quanto esperar depois dos botões); TV_KEYS aperta botões antes (u d l r a b x), um a cada 4 quadros.
  const char *shot = nullptr, *keys = "";
  uint64_t shotWait = 0, keysEnd = 0;
#ifndef __XSDK__
  shot = std::getenv("TV_SHOT");
  if (std::getenv("TV_SHOT_MS")) shotWait = std::strtoull(std::getenv("TV_SHOT_MS"), nullptr, 10);
  if (std::getenv("TV_KEYS")) keys = std::getenv("TV_KEYS");
#endif
  g.readback = shot != nullptr;
  if (!gfx::init(g, 1280, 720, "360TV")) { LOG("vídeo: %s", SDL_GetError()); return 1; }
  auto layout = display::layout(g.extent.width, g.extent.height, 0, gfx::outputAspect());
  // As telas são desenhadas em 1280x720; em 4:3 a largura inteira cabe na área útil.
  g.scale = layout.scale; g.scaleX = layout.scaleX * layout.width / 1280; g.insetX = layout.insetX; g.insetY = layout.insetY;
  if (!gfx::loadFonts(g, dir, {{"inter-600.ttf", 20}, {"inter-600.ttf", 17}, {"inter-600.ttf", 22}, {"inter-600.ttf", 27},
                               {"inter-700.ttf", 42}, {"inter-600.ttf", 20}, {"inter-600.ttf", 27}, {"inter-700.ttf", 34}, {"inter-600.ttf", 15}})) { LOG("fontes não carregaram"); return 1; }
  App app(g, dir);
  if (!app.load()) return 1;
  SDL_AudioSpec spec{SDL_AUDIO_F32, 2, tv::Session::rate};
  app.audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
  if (!app.audio) LOG("som não abriu: %s", SDL_GetError());
  g.video = &app.video;
  av_log_set_level(AV_LOG_FATAL);  // sinal ao vivo com defeito encheria o log
  SDL_Gamepad* pad = nullptr;
  size_t key = 0;
  for (uint64_t frame = 0; !app.quit; ++frame) {
    uint64_t now = SDL_GetTicks();
    auto& in = app.in;
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      if (e.type == SDL_EVENT_QUIT) app.quit = true;
      if (e.type == SDL_EVENT_GAMEPAD_ADDED && !pad) pad = SDL_OpenGamepad(e.gdevice.which);
      if (e.type == SDL_EVENT_GAMEPAD_REMOVED && pad && e.gdevice.which == SDL_GetGamepadID(pad)) { SDL_CloseGamepad(pad); pad = nullptr; }
#ifndef __XSDK__
      if ((e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP) && !e.key.repeat) {
        auto k = e.key.key;
        int b = k == SDLK_UP ? Input::UP : k == SDLK_DOWN ? Input::DOWN : k == SDLK_LEFT ? Input::LEFT : k == SDLK_RIGHT ? Input::RIGHT
              : k == SDLK_RETURN ? Input::A : k == SDLK_ESCAPE ? Input::B : k == SDLK_X ? Input::X : k == SDLK_Y ? Input::Y : k == SDLK_Q ? Input::LB : k == SDLK_E ? Input::RB : k == SDLK_TAB ? Input::START : -1;
        if (b >= 0) in.set(b, e.type == SDL_EVENT_KEY_DOWN, now);
      }
#endif
    }
    if (pad) {
      auto bt = [&](SDL_GamepadButton b) { return SDL_GetGamepadButton(pad, b); };
      float lx = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX) / 32767.f, ly = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY) / 32767.f;
      in.set(Input::UP, bt(SDL_GAMEPAD_BUTTON_DPAD_UP) || ly < -.6f, now); in.set(Input::DOWN, bt(SDL_GAMEPAD_BUTTON_DPAD_DOWN) || ly > .6f, now);
      in.set(Input::LEFT, bt(SDL_GAMEPAD_BUTTON_DPAD_LEFT) || lx < -.6f, now); in.set(Input::RIGHT, bt(SDL_GAMEPAD_BUTTON_DPAD_RIGHT) || lx > .6f, now);
      in.set(Input::A, bt(SDL_GAMEPAD_BUTTON_SOUTH), now); in.set(Input::B, bt(SDL_GAMEPAD_BUTTON_EAST), now);
      in.set(Input::LB, bt(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER), now); in.set(Input::RB, bt(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER), now);
      in.set(Input::X, bt(SDL_GAMEPAD_BUTTON_WEST), now); in.set(Input::Y, bt(SDL_GAMEPAD_BUTTON_NORTH), now); in.set(Input::START, bt(SDL_GAMEPAD_BUTTON_START), now);
    }
    if (frame % 4 == 3 && keys[key]) {
      static const char map[] = "udlrabxy[]s";
      if (const char* at = std::strchr(map, keys[key++])) in.fired[at - map] = true;
    }
    in.tick(now);
    if (frame == 90) { app.updater.healthy(); app.updater.check(); }
    app.updatePump(now);
    app.sourcePump(now);
    app.guidePump(now);
    app.searchPump();
    app.update(now);
    gfx::begin(g);
    app.logos.pump(g); app.posters.pump(g);
    app.pump(now);
    app.draw(now);
    bool shoot = shot && !keys[key] && frame >= 8 + 4 * key;
    if (shoot && !keysEnd) keysEnd = now;
    shoot = shoot && now - keysEnd >= shotWait;
    gfx::end(g, shoot ? shot : nullptr);
    if (shoot) app.quit = true;
  }
  vkDeviceWaitIdle(g.dev);
  if (app.session) LOG("player: %u quadros mostrados, %u perdidos, %u paradas", app.session->shown, app.session->dropped, app.session->stalls);
  reopen = app.reopen;
  app.close();
  LOG("360TV saindo");
  SDL_Quit();
  return 0;
}
}  // namespace

int main(int, char**) {
#ifdef __XSDK__
  boot_open("", "app");
#else
  boot_open(std::getenv("TV_ASSETS") ? std::getenv("TV_ASSETS") : "assets", "app");
#endif
  boot_environment();
  boot_network();
  int result = run();
  boot_event("end", "app.exit", "result=%d", result);
  boot_close();
#ifdef __XSDK__
  if (reopen) xsdk_launch("game:\\default.xex", nullptr, 0);  // só volta se não conseguiu: aí sai para o Aurora
#endif
  return result;
}
