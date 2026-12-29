// Procura e baixa versões novas do 360TV numa thread própria; a tela só copia o estado.
// O endereço pode ser qualquer um: só vale o que estiver assinado com a chave do projeto.
#pragma once
#include <SDL3/SDL.h>

#include <atomic>
#include <string>

#include "tv/http.hpp"
#include "tv/update_store.hpp"
#include "yt/thread.hpp"

#ifndef TV_UPDATE_URL
#define TV_UPDATE_URL ""  // definido na compilação quando o repositório existir; sem ele, só atualizacao-url.txt
#endif

namespace tv {
class Updater {
public:
  enum State { Idle, Checking, Current, Available, Downloading, Ready, CheckFailed, DownloadFailed, NoAddress };
  struct Status { State state = Idle; Manifest app; int percent = 0; std::string error; bool restored = false; };

  void start(const std::string& folder, const std::string& publicKey, int runningBuild) {
    dir = folder; key = publicKey; build = runningBuild;
    base = trim(updates::read(dir + "atualizacao-url.txt", 1024));
    if (base.empty()) base = TV_UPDATE_URL;
    if (!base.empty() && base.back() != '/') base += '/';
    if (base.compare(0, 8, "https://") && base.compare(0, 7, "http://")) base.clear();
    thread = yt::worker([](void* p) { ((Updater*)p)->work(); return 0; }, "atualizar", this);
  }
  void close() {
    SDL_LockMutex(mu); quit = true; halt = true; SDL_BroadcastCondition(cv); SDL_UnlockMutex(mu);
    if (thread) SDL_WaitThread(thread, nullptr);
    thread = nullptr;
  }
  ~Updater() { close(); SDL_DestroyCondition(cv); SDL_DestroyMutex(mu); }
  // Primeiros quadros na tela: esta versão abre, não precisa voltar para a anterior.
  void healthy() { ask(wantConfirm); }
  void check() { ask(wantCheck); }
  void download() { ask(wantDownload); }
  void cancel() { halt = true; }
  bool poll(Status& out, unsigned& seen) {
    if (seen == revision) return false;
    SDL_LockMutex(mu); out = status; seen = revision; SDL_UnlockMutex(mu);
    return true;
  }

private:
  std::string dir, key, base, bytes, sig;
  int build = 1;
  SDL_Mutex* mu = SDL_CreateMutex();
  SDL_Condition* cv = SDL_CreateCondition();
  SDL_Thread* thread = nullptr;
  std::atomic_bool halt{false};
  bool quit = false, wantConfirm = false, wantCheck = false, wantDownload = false;
  std::atomic<unsigned> revision{0};
  Status status;

  static std::string trim(std::string s) {
    while (!s.empty() && (unsigned char)s.back() <= ' ') s.pop_back();
    if (s.compare(0, 3, "\xEF\xBB\xBF") == 0) s.erase(0, 3);  // Bloco de Notas
    return s;
  }
  void ask(bool& what) { SDL_LockMutex(mu); what = true; SDL_BroadcastCondition(cv); SDL_UnlockMutex(mu); }
  void publish(const Status& s) { SDL_LockMutex(mu); status = s; ++revision; SDL_UnlockMutex(mu); }
  void work() {
    tvnet::Http http;
    while (true) {
      bool confirm = false, look = false, get = false;
      SDL_LockMutex(mu);
      while (!quit && !wantConfirm && !wantCheck && !wantDownload) SDL_WaitCondition(cv, mu);
      if (wantConfirm) std::swap(confirm, wantConfirm);
      else if (!quit) { std::swap(look, wantCheck); std::swap(get, wantDownload); halt = false; }
      bool end = quit && !confirm;
      SDL_UnlockMutex(mu);
      if (end) return;
      if (confirm) {
        UpdateStore store(dir, key, build);
        if (store.confirm(build)) LOG("atualização: versão nova confirmada");
        if (store.tellRollback()) { Status s = status; s.restored = true; publish(s); LOG("atualização: a versão nova não abriu, voltou a anterior"); }
      }
      if (look) search(http);
      if (get) fetch(http);
    }
  }
  void search(tvnet::Http& http) {
    Status s; s.restored = status.restored;
    UpdateStore store(dir, key, build);
    if (store.staged(s.app)) { s.state = Ready; publish(s); return; }
    if (base.empty()) { s.state = NoAddress; publish(s); return; }
    s.state = Checking; publish(s);
    std::string body, signature;
    auto a = http.text({base + "atualizacao.json", "", "", 15000}, halt, body, updates::maxDocument);
    auto b = a.ok() ? http.text({base + "atualizacao.json.sig", "", "", 15000}, halt, signature, 200) : a;
    if (halt) return;
    Manifest m;
    if (!a.ok() || !b.ok()) { s.state = CheckFailed; s.error = "network"; LOG("atualização: não consultei, http %ld %s", b.status, b.detail.c_str()); }
    else if (!updates::verify(body, signature, key) || !decodeManifest(body, m)) { s.state = CheckFailed; s.error = "signature"; LOG("atualização: resposta recusada, assinatura ou formato"); }
    else if (m.build <= store.newest()) { s.state = Current; LOG("atualização: já é a mais nova"); }
    else { s.state = Available; s.app = m; bytes = body; sig = signature; LOG("atualização: versão %s disponível", m.version.c_str()); }
    publish(s);
  }
  void fetch(tvnet::Http& http) {
    Status s = status;
    if (s.state != Available && s.state != DownloadFailed) return;
    const Manifest& m = s.app;
    s.state = Downloading; s.percent = 0; s.error.clear(); publish(s);
    UpdateStore store(dir, key, build);
    std::string part = store.pending() + ".part", url = m.url.find("://") == std::string::npos ? base + m.url : m.url;
    // Fora do teste em rede local (http escolhido no arquivo de endereço), só https.
    bool allowed = url.compare(0, 8, "https://") == 0 || (base.compare(0, 7, "http://") == 0 && url.compare(0, 7, "http://") == 0);
    if (!allowed) s.error = "address";
    else if (!updates::exists(store.app())) s.error = "setup";
    std::remove(store.failed().c_str());
    long long have = 0; bool disk = false;
    FILE* f = s.error.empty() ? std::fopen(part.c_str(), "wb") : nullptr;
    if (!f && s.error.empty()) s.error = "disk";
    for (int tries = 0; f && !halt && !disk && have < m.size && tries < 5;) {
      long long before = have;
      auto r = http.get({url, "", "", 0, have}, halt, [&](const char* data, size_t n) {
        if (have + (long long)n > m.size) return false;
        if (std::fwrite(data, 1, n, f) != n) { disk = true; return false; }
        have += (long long)n;
        int percent = int(have * 100 / m.size);
        if (percent != s.percent) { s.percent = percent; publish(s); }
        return true;
      });
      if (r.fail == tvnet::Fail::Sink) break;
      if (r.noRange) { f = std::freopen(part.c_str(), "wb", f); have = before = 0; }
      if (have < m.size) LOG("atualização: download parou em %lld, http %ld %s", have, r.status, r.detail.c_str());
      if (have > before) tries = 0;
      ++tries;
      if (have < m.size && !halt) for (int i = 0; i < 10 && !halt; ++i) SDL_Delay(100);
    }
    if (f && std::fclose(f)) disk = true;
    if (halt) { std::remove(part.c_str()); s.state = Available; publish(s); LOG("atualização: download cancelado"); return; }
    if (s.error.empty()) {
      if (disk) s.error = "disk";
      else if (have != m.size) s.error = "network";
      else if (updates::fileHash(part) != m.hash) s.error = "hash";
      else {
        std::remove(store.pending().c_str());
        if (std::rename(part.c_str(), store.pending().c_str())) s.error = "disk"; else store.stage(bytes, sig, s.error);
      }
    }
    if (s.error.empty()) s.state = Ready;
    else { s.state = DownloadFailed; std::remove(part.c_str()); std::remove(store.pending().c_str()); }
    LOG("atualização: %s", s.error.empty() ? "pronta para instalar" : s.error.c_str());
    publish(s);
  }
};
}  // namespace tv
