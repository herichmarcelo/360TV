// Logos dos canais: baixa, reduz e guarda ao lado do app; a tela só pergunta por get() e desenha o que já chegou.
#pragma once
#include <SDL3/SDL.h>
#include <sys/stat.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <string>
#include <unordered_map>
#include <vector>

#include "tv/http.hpp"
#include "tv/logo_image.hpp"
#include "yt/thread.hpp"

namespace tv {
class Images {
public:
  const int W, H;
  Images(int w, int h, bool cover, const char* name, size_t slotsMax, size_t filesMax)
      : W(w), H(h), fill(cover), folder(name), maxSlots(slotsMax), files(filesMax), fileBytes(24 + size_t(w) * h * 4) {}
  struct Slot { gfx::Tex tex; std::string url; uint64_t used = 0; bool lightTile = false, opaque = false, fills = false; };
  unsigned downloaded = 0, fromDisk = 0, failed = 0;  // lidos no fim, para o log

  void start(const std::string& base) {
    disk = base + folder;
    mkdir(disk.c_str(), 0777);
    for (auto& t : threads) t = yt::worker([](void* p) { ((Images*)p)->work(); return 0; }, "logos", this);
  }
  void close(gfx::Gfx& g) {
    SDL_LockMutex(mu); stop = true; SDL_BroadcastCondition(cv); SDL_UnlockMutex(mu);
    for (auto& t : threads) { if (t) SDL_WaitThread(t, nullptr); t = nullptr; }
    vkDeviceWaitIdle(g.dev);
    for (auto& s : slots) {
      vkFreeDescriptorSets(g.dev, g.pool, 1, &s.tex.set);
      vkDestroyImageView(g.dev, s.tex.view, nullptr); vkDestroyImage(g.dev, s.tex.img, nullptr); vkFreeMemory(g.dev, s.tex.mem, nullptr);
    }
    slots.clear(); index.clear();
  }
  ~Images() { SDL_DestroyCondition(cv); SDL_DestroyMutex(mu); }

  // Nada ainda = nulo; com ask, entra na fila. O pedido mais novo passa na frente: é o que está na tela.
  const Slot* get(const std::string& url, uint64_t now, bool ask = true) {
    if (url.empty()) return nullptr;
    auto it = index.find(url);
    if (it != index.end()) { slots[it->second].used = frame; return &slots[it->second]; }
    if (!ask) return nullptr;
    SDL_LockMutex(mu);
    auto& s = states[url];
    if (!s.busy && now >= s.retryAt) {
      s.busy = true; queue.push_back(url);
      if (queue.size() > 40) { states[queue.front()].busy = false; queue.pop_front(); }
      SDL_SignalCondition(cv);
    }
    SDL_UnlockMutex(mu);
    return nullptr;
  }
  // Ao abrir um canal, o que não chegou deixa de disputar a rede com o vídeo.
  void forget() {
    SDL_LockMutex(mu);
    for (auto* q : {&queue, &slow}) { for (auto& url : *q) states[url].busy = false; q->clear(); }
    SDL_UnlockMutex(mu);
  }
  // Uma vez por quadro, depois de gfx::begin: no máximo um logo por quadro vai para a GPU.
  void pump(gfx::Gfx& g) {
    ++frame;
    Ready r;
    SDL_LockMutex(mu);
    bool any = !ready.empty();
    if (any) { r = std::move(ready.front()); ready.pop_front(); }
    SDL_UnlockMutex(mu);
    if (!any) return;
    size_t k = slots.size();
    if (k < maxSlots) {
      slots.emplace_back();
      slots[k].tex = gfx::makeImage(g, W, H, VK_FORMAT_R8G8B8A8_UNORM, true);
    } else {
      k = 0;
      for (size_t i = 1; i < slots.size(); ++i) if (slots[i].used < slots[k].used) k = i;
      if (slots[k].used + 3 >= frame) { release(r.url); return; }  // tudo em uso: pede de novo depois
      index.erase(slots[k].url);
      vkDeviceWaitIdle(g.dev);
    }
    gfx::upload(g, slots[k].tex, r.image.rgba.data(), r.image.rgba.size());
    slots[k].url = r.url; slots[k].used = frame; slots[k].lightTile = r.image.lightTile; slots[k].opaque = r.image.opaque; slots[k].fills = r.image.fills;
    index[r.url] = k;
    release(r.url);
  }

private:
  const bool fill;
  const char* folder;
  const size_t maxSlots, files, fileBytes;
  struct Ready { std::string url; logo::Image image; };
  struct Status { bool busy = false; uint64_t retryAt = 0; };
  SDL_Mutex* mu = SDL_CreateMutex();
  SDL_Condition* cv = SDL_CreateCondition();
  SDL_Thread* threads[2] = {};
  std::atomic_bool stop{false};
  std::string disk;
  std::deque<std::string> queue;
  std::deque<std::string> slow;  // Wikimedia: recusa rajadas (429), mas aceita um pedido a cada 3 s
  uint64_t slowAt = 0;
  std::deque<Ready> ready;
  std::unordered_map<std::string, Status> states;
  std::vector<Slot> slots;
  std::unordered_map<std::string, size_t> index;
  uint64_t frame = 10;

  void release(const std::string& url) { SDL_LockMutex(mu); states[url].busy = false; SDL_UnlockMutex(mu); }
  static uint64_t hash(const std::string& s) {
    uint64_t h = 14695981039346656037ull;
    for (unsigned char c : s) h = (h ^ c) * 1099511628211ull;
    return h;
  }
  // Número fixo de arquivos: um endereço novo na mesma vaga substitui o antigo.
  std::string file(uint64_t h) const { char n[24]; std::snprintf(n, sizeof(n), "/%03x.tvl", unsigned(h % files)); return disk + n; }
  bool load(uint64_t h, logo::Image& out) {
    std::string data(fileBytes + 1, 0);
    FILE* f = std::fopen(file(h).c_str(), "rb");
    if (!f) return false;
    size_t n = std::fread(data.data(), 1, data.size(), f);
    std::fclose(f);
    // O endereço vale no começo e no fim: arquivo cortado no meio da gravação não passa.
    if (n != fileBytes || std::memcmp(data.data(), "TVL1", 4) || std::memcmp(data.data() + 8, &h, 8) || std::memcmp(data.data() + fileBytes - 8, &h, 8)) return false;
    out.lightTile = data[4] != 0; out.opaque = data[5] != 0; out.fills = data[6] != 0;
    out.rgba.assign(data.begin() + 16, data.end() - 9);
    return true;
  }
  void save(uint64_t h, const logo::Image& image) {
    std::string data(fileBytes, 0);
    std::memcpy(data.data(), "TVL1", 4); data[4] = image.lightTile; data[5] = image.opaque; data[6] = image.fills;
    std::memcpy(data.data() + 8, &h, 8); std::memcpy(data.data() + 16, image.rgba.data(), image.rgba.size()); std::memcpy(data.data() + fileBytes - 8, &h, 8);
    if (FILE* f = std::fopen(file(h).c_str(), "wb")) { std::fwrite(data.data(), 1, data.size(), f); std::fclose(f); }
  }
  void work() {
    tvnet::Http http;
    std::string body;
    while (true) {
      SDL_LockMutex(mu);
      while (!stop && queue.empty() && (slow.empty() || SDL_GetTicks() < slowAt)) {
        if (slow.empty()) SDL_WaitCondition(cv, mu); else SDL_WaitConditionTimeout(cv, mu, 100);
      }
      if (stop) { SDL_UnlockMutex(mu); return; }
      bool paced = queue.empty();
      auto& from = paced ? slow : queue;
      std::string url = std::move(from.back()); from.pop_back();
      if (paced) slowAt = SDL_GetTicks() + 3500;
      SDL_UnlockMutex(mu);
      uint64_t h = hash(url);
      Ready r{url, {}};
      bool cached = !paced && load(h, r.image), ok = cached, broken = false, busyServer = false;
      if (!ok && !paced && url.find("://upload.wikimedia.org/") != std::string::npos) {
        SDL_LockMutex(mu);
        slow.push_back(url);
        if (slow.size() > 40) { states[slow.front()].busy = false; slow.pop_front(); }
        SDL_UnlockMutex(mu);
        continue;
      }
      if (!ok) {
        auto reply = http.text({logo::address(url), "", "", 12000}, stop, body, 3 * 1024 * 1024);
        if (stop) return;
        if (reply.ok()) { ok = logo::decode(body, r.image, W, H, fill); broken = !ok; if (ok) save(h, r.image); }
        else broken = reply.fail == tvnet::Fail::Sink || reply.status == 404 || reply.status == 410;
        busyServer = reply.status == 429;
        body.clear(); body.shrink_to_fit();
      }
      SDL_LockMutex(mu);
      if (ok) { ++(cached ? fromDisk : downloaded); ready.push_back(std::move(r)); }
      else if (busyServer && paced) { slowAt = SDL_GetTicks() + 8000; slow.push_front(url); }
      else { ++failed; auto& s = states[url]; s.busy = false; s.retryAt = broken ? UINT64_MAX : SDL_GetTicks() + (busyServer ? 15000 : 120000); }
      SDL_UnlockMutex(mu);
    }
  }
};
}  // namespace tv
