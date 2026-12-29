// Instalação segura de uma versão nova do 360TV. O app só prepara o arquivo; quem troca é o lançador (default.xex), antes de abrir.
// Máquina de estados adaptada de client/src/update/app.cpp do Tube360 v0.4.1 (MIT, Pedro Henrique Quadro).
//   staged   = 360tv.next.xex baixado e conferido, espera o lançador
//   swapping = lançador no meio da troca (o diário é gravado antes de cada passo: pode faltar energia)
//   trial    = versão nova abrindo; se ela não confirmar, o próximo início volta para a anterior
//   good     = confirmada      rollback = a nova não abriu      told = rollback já avisado na tela
#pragma once
#include <algorithm>
#include <climits>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include "update/common.hpp"

namespace tv {
struct Release { int build = 0; std::string version, date; std::vector<std::string> items; };
struct Manifest { int build = 0, size = 0; std::string version, date, url, hash; std::vector<Release> changes; };

inline bool plainText(const std::string& s, size_t most) {
  return !s.empty() && s.size() <= most && std::none_of(s.begin(), s.end(), [](unsigned char c) { return c < 32 || c == 127; });
}
// [{build, version, date, items: [...]}, ...], da mais nova para a mais antiga.
inline bool decodeReleases(const updates::J& j, std::vector<Release>& out) {
  out.clear();
  if (!j.is<updates::A>() || j.get<updates::A>().empty() || j.get<updates::A>().size() > 60) return false;
  int last = INT_MAX;
  for (auto& e : j.get<updates::A>()) {
    Release r;
    r.build = updates::number(updates::get(e, "build"), 1, INT_MAX - 1); r.version = updates::text(e, "version"); r.date = updates::text(e, "date");
    const auto& items = updates::get(e, "items");
    if (r.build < 1 || r.build >= last || !plainText(r.version, 20) || !plainText(r.date, 20) || !items.is<updates::A>() || items.get<updates::A>().size() > 30) return false;
    for (auto& i : items.get<updates::A>()) { r.items.push_back(updates::text(i)); if (!plainText(r.items.back(), 400)) return false; }
    last = r.build;
    out.push_back(std::move(r));
  }
  return true;
}
inline bool decodeManifest(const std::string& raw, Manifest& m) {
  updates::J j; m = {};
  if (raw.size() > updates::maxDocument || !updates::parse(raw, j) || updates::number(updates::get(j, "schema"), 1, 1) != 1 || updates::text(j, "app") != "360tv") return false;
  m.size = updates::number(updates::get(j, "size"), 4, 64 * 1024 * 1024);
  m.url = updates::text(j, "url"); m.hash = updates::text(j, "sha256");
  if (!decodeReleases(updates::get(j, "changes"), m.changes)) return false;
  m.build = m.changes[0].build; m.version = m.changes[0].version; m.date = m.changes[0].date;
  return m.size >= 4 && updates::ascii(m.url, 1024) && m.url.find_first_of(" \\@\"") == std::string::npos && m.hash.size() == 64 &&
         m.hash.find_first_not_of("0123456789abcdef") == std::string::npos;
}

class UpdateStore {
  std::string dir, key, bytes, sig, phase;
  int highest;
  bool valid = true;
  std::string journal() const { return dir + "360tv-atualizacao.json"; }
  bool save() {
    using namespace updates;
    return write(journal(), J(O{{"phase", J(phase)}, {"highest", J(double(highest))}, {"bytes", J(bytes)}, {"signature", J(sig)}}).serialize());
  }
  bool checkPending(const Manifest& m) const {
    FILE* f = std::fopen(pending().c_str(), "rb");
    if (!f) return false;
    char magic[4]; bool ok = std::fread(magic, 1, 4, f) == 4 && std::string(magic, 4) == "XEX2";
    if (std::fseek(f, 0, SEEK_END) || std::ftell(f) != m.size) ok = false;
    std::fclose(f);
    return ok && updates::fileHash(pending()) == m.hash;
  }
  static bool move(const std::string& from, const std::string& to) { return std::rename(from.c_str(), to.c_str()) == 0; }
  static bool drop(const std::string& path) { return !updates::exists(path) || std::remove(path.c_str()) == 0; }
  bool restore(std::string& error) {
    phase = "rollback";
    if (!save()) { error = "journal"; return false; }
    if (updates::exists(previous())) {
      if (!drop(failed())) { error = "remove_failed"; return false; }
      if (updates::exists(app()) && !move(app(), failed())) { error = "move_failed"; return false; }
      if (!move(previous(), app())) { error = "restore"; return false; }
    }
    if (!updates::exists(app())) { error = "missing_backup"; return false; }
    drop(failed());  // só ocupa espaço: o diário já impede que ela seja oferecida de novo
    error.clear();
    return true;
  }

public:
  std::string app() const { return dir + "360tv.xex"; }
  std::string pending() const { return dir + "360tv.next.xex"; }
  std::string previous() const { return dir + "360tv.previous.xex"; }
  std::string failed() const { return dir + "360tv.failed.xex"; }

  UpdateStore(std::string directory, std::string publicKey, int runningBuild) : dir(std::move(directory)), key(std::move(publicKey)), highest(runningBuild) {
    using namespace updates;
    auto raw = updates::read(journal(), maxDocument * 3);
    if (raw.empty()) { valid = !exists(journal()); return; }
    J j; Manifest m;
    valid = parse(raw, j);
    if (!valid) return;
    phase = text(j, "phase"); bytes = text(j, "bytes"); sig = text(j, "signature");
    int h = number(get(j, "highest"), 1, INT_MAX);
    static const char* phases[] = {"staged", "swapping", "trial", "good", "rollback", "told"};
    valid = h > 0 && verify(bytes, sig, key) && decodeManifest(bytes, m) && h >= m.build && std::any_of(std::begin(phases), std::end(phases), [&](const char* p) { return phase == p; });
    if (valid) highest = std::max(h, runningBuild);
  }
  bool ok() const { return valid; }
  int newest() const { return highest; }  // maior versão já instalada ou recusada: só acima disso é novidade
  const std::string& state() const { return phase; }
  bool staged(Manifest& m) const { return valid && phase == "staged" && decodeManifest(bytes, m); }

  bool stage(const std::string& raw, const std::string& signature, std::string& error) {
    Manifest m;
    if (!valid) {  // diário ilegível: recomeça do zero, o app que está rodando é o bom
      if (!drop(journal())) { error = "disk"; return false; }
      valid = true; phase.clear();
    }
    if (!updates::verify(raw, signature, key) || !decodeManifest(raw, m)) { error = "signature"; return false; }
    if (m.build <= highest || phase == "trial" || phase == "swapping") { error = "version"; return false; }
    if (!checkPending(m)) { error = "hash"; return false; }
    auto old = std::make_tuple(bytes, sig, phase, highest);
    bytes = raw; sig = signature; phase = "staged"; highest = m.build;
    if (!save()) { std::tie(bytes, sig, phase, highest) = old; error = "disk"; return false; }
    error.clear();
    return true;
  }
  // Só o lançador chama: devolve o que abrir, ou vazio com o motivo em error.
  std::string prepare(std::string& error) {
    using updates::exists;
    error.clear();
    if (!valid) {
      if (exists(app())) return app();
      if (exists(previous())) return previous();
      error = "missing_app"; return {};
    }
    if (phase == "trial" || phase == "rollback") return restore(error) ? app() : "";
    if (phase == "staged" || phase == "swapping") {
      Manifest m; bool checked = false;
      if (!decodeManifest(bytes, m)) { error = "signature"; return exists(app()) ? app() : ""; }
      if (phase == "staged") {
        if (!exists(app())) { error = "missing_app"; return {}; }
        if (!checkPending(m)) {  // apagado ou estragado depois de baixar: segue na versão atual e pode baixar de novo
          drop(pending()); drop(journal()); error = "pending"; return app();
        }
        checked = true;
        if (!drop(previous())) { error = "backup"; return app(); }
        phase = "swapping";
        if (!save()) { error = "journal"; return app(); }
      }
      if (exists(pending())) {
        if (!checked && !checkPending(m)) { error = "hash"; return restore(error) ? app() : ""; }
        if (!exists(previous())) {
          if (!move(app(), previous())) { error = "backup"; return exists(app()) ? app() : ""; }
        } else if (exists(app())) { error = "ambiguous"; return app(); }
        if (!move(pending(), app())) return restore(error) ? app() : "";
      }
      if (!exists(previous()) || updates::fileHash(app()) != m.hash) return restore(error) ? app() : "";
      phase = "trial";
      if (!save()) return restore(error) ? app() : "";
    }
    if (!exists(app())) { error = "missing_app"; return {}; }
    return app();
  }
  bool launchFailed(std::string& error) { return valid && phase == "trial" && restore(error); }
  // O app novo chama depois de desenhar os primeiros quadros.
  bool confirm(int runningBuild) {
    Manifest m;
    if (!valid || phase != "trial" || !decodeManifest(bytes, m) || m.build != runningBuild) return false;
    phase = "good";
    if (!save()) return false;
    drop(previous());
    return true;
  }
  bool tellRollback() {  // verdadeiro uma vez só
    if (!valid || phase != "rollback") return false;
    phase = "told"; save();
    return true;
  }
};

// Usado pelo lançador do console e pelo teste. open() só volta se não conseguiu abrir.
inline std::string launch(const std::string& dir, const std::string& key, const std::function<void(const std::string&)>& open, const std::function<void(const std::string&)>& log) {
  UpdateStore store(dir, key, 1);
  std::string error, path = store.prepare(error);
  log("fase=" + store.state() + " abrir=" + path + " aviso=" + error);
  if (path.empty()) return error;
  open(path);
  log("não abriu " + path);
  if (store.launchFailed(error)) { open(store.app()); log("a versão anterior também não abriu"); }
  return "launch";
}
}  // namespace tv
