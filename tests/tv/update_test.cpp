// Troca de versão do 360TV: caminho feliz, queda de energia em cada passo, versão que não abre e arquivos adulterados.
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>

#include "monocypher/monocypher-ed25519.h"
#include "tv/update_key.hpp"
#include "tv/update_store.hpp"

using namespace tv;
static int checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { std::printf("atualização: FALHOU linha %d: %s\n", __LINE__, #x); return 1; } } while (0)
static std::string hex(const uint8_t* b, size_t n) { std::string s; char t[3]; while (n--) { std::snprintf(t, 3, "%02x", *b++); s += t; } return s; }

int main(int argc, char** argv) {
  if (argc == 2) {  // faz o papel do lançador numa pasta de teste
    launch(argv[1], updateKey, [](const std::string&) { std::exit(0); }, [](const std::string& s) { std::printf("%s\n", s.c_str()); });
    return 1;
  }
  uint8_t seed[32] = {7}, secret[64], pub[32];
  crypto_ed25519_key_pair(secret, pub, seed);
  std::string key = hex(pub, 32), root = "/tmp/tv-update-test-XXXXXX", error;
  if (!mkdtemp(root.data())) return 1;
  auto sign = [&](const std::string& s) { uint8_t out[64]; crypto_ed25519_sign(out, secret, (const uint8_t*)s.data(), s.size()); return hex(out, 64) + "\n"; };
  auto manifest = [&](int build, const std::string& xex) {
    return "{\"schema\":1,\"app\":\"360tv\",\"size\":" + std::to_string(xex.size()) + ",\"sha256\":\"" + updates::sha256(xex) + "\",\"url\":\"360tv.xex\",\"changes\":[{\"build\":" +
           std::to_string(build) + ",\"version\":\"0." + std::to_string(build) + "\",\"date\":\"01/01/2027\",\"items\":[\"Novidade é ótima\"]}]}";
  };
  int n = 0;
  auto fresh = [&] { std::string d = root + "/" + std::to_string(++n) + "/"; mkdir(d.c_str(), 0700); updates::write(d + "360tv.xex", "XEX2velha"); return d; };
  auto file = [](const std::string& p) { return updates::read(p, 1 << 20); };
  const std::string novo = "XEX2nova versao", doc = manifest(6, novo), sig = sign(doc);
  Manifest m;
  CHECK(decodeManifest(doc, m) && m.build == 6 && m.changes[0].items[0] == "Novidade é ótima");
  CHECK(!decodeManifest(manifest(6, "x"), m));  // pequeno demais
  auto stage = [&](const std::string& d) { UpdateStore s(d, key, 5); updates::write(s.pending(), novo); return s.stage(doc, sig, error); };

  // Feliz: prepara, troca, confirma, não oferece de novo.
  auto d = fresh();
  CHECK(stage(d));
  { UpdateStore s(d, key, 5); CHECK(s.staged(m) && s.newest() == 6); }
  { UpdateStore s(d, key, 1); CHECK(s.prepare(error) == d + "360tv.xex" && error.empty() && s.state() == "trial"); }
  CHECK(file(d + "360tv.xex") == novo && file(d + "360tv.previous.xex") == "XEX2velha");
  { UpdateStore s(d, key, 6); CHECK(s.confirm(6) && s.newest() == 6 && !updates::exists(d + "360tv.previous.xex")); }
  { UpdateStore s(d, key, 1); CHECK(s.prepare(error) == d + "360tv.xex" && s.state() == "good"); }
  CHECK(file(d + "360tv.xex") == novo);

  // Versão nova trava antes de confirmar: o próximo início volta, avisa uma vez e não oferece mais.
  d = fresh(); CHECK(stage(d));
  { UpdateStore s(d, key, 1); s.prepare(error); }
  { UpdateStore s(d, key, 1); CHECK(s.prepare(error) == d + "360tv.xex" && s.state() == "rollback"); }
  CHECK(file(d + "360tv.xex") == "XEX2velha" && !updates::exists(d + "360tv.failed.xex"));
  { UpdateStore s(d, key, 5); CHECK(s.newest() == 6 && !s.confirm(5) && s.tellRollback()); }
  { UpdateStore s(d, key, 5); CHECK(!s.tellRollback() && s.newest() == 6); CHECK(!stage(d) && error == "version"); }
  { std::string x = "XEX2conserto", j = manifest(7, x); UpdateStore s(d, key, 5); updates::write(s.pending(), x); CHECK(s.stage(j, sign(j), error)); }
  { UpdateStore s(d, key, 1); s.prepare(error); CHECK(file(d + "360tv.xex") == "XEX2conserto"); }

  // O console recusa abrir a nova: volta na mesma hora.
  d = fresh(); CHECK(stage(d));
  { std::vector<std::string> opened; auto r = launch(d, key, [&](const std::string& p) { opened.push_back(file(p)); }, [](const std::string&) {});
    CHECK(r == "launch" && opened.size() == 2 && opened[0] == novo && opened[1] == "XEX2velha"); }

  // Falta energia: depois do diário, depois do primeiro e do segundo movimento.
  for (int step = 0; step < 3; ++step) {
    d = fresh(); CHECK(stage(d));
    std::string j = file(d + "360tv-atualizacao.json"); size_t p = j.find("\"staged\""); CHECK(p != std::string::npos);
    updates::write(d + "360tv-atualizacao.json", j.replace(p, 8, "\"swapping\""));
    if (step > 0) CHECK(!std::rename((d + "360tv.xex").c_str(), (d + "360tv.previous.xex").c_str()));
    if (step > 1) CHECK(!std::rename((d + "360tv.next.xex").c_str(), (d + "360tv.xex").c_str()));
    UpdateStore s(d, key, 1);
    CHECK(s.prepare(error) == d + "360tv.xex" && s.state() == "trial" && file(d + "360tv.xex") == novo && file(d + "360tv.previous.xex") == "XEX2velha");
  }
  // Falta energia no meio da volta: entre os dois movimentos do rollback.
  d = fresh(); CHECK(stage(d));
  { UpdateStore s(d, key, 1); s.prepare(error); }
  { std::string j = file(d + "360tv-atualizacao.json"); size_t p = j.find("\"trial\""); updates::write(d + "360tv-atualizacao.json", j.replace(p, 7, "\"rollback\"")); }
  CHECK(!std::rename((d + "360tv.xex").c_str(), (d + "360tv.failed.xex").c_str()));
  { UpdateStore s(d, key, 1); CHECK(s.prepare(error) == d + "360tv.xex" && file(d + "360tv.xex") == "XEX2velha"); }

  // Arquivo baixado some ou estraga: segue na atual e a versão volta a ser oferecida.
  d = fresh(); CHECK(stage(d)); updates::write(d + "360tv.next.xex", "XEX2adulterado!");
  { UpdateStore s(d, key, 1); CHECK(s.prepare(error) == d + "360tv.xex" && file(d + "360tv.xex") == "XEX2velha"); }
  { UpdateStore s(d, key, 5); CHECK(s.newest() == 5); } CHECK(stage(d));
  // Assinatura de outra pessoa, documento mexido, versão velha.
  d = fresh(); { UpdateStore s(d, key, 5); updates::write(s.pending(), novo); std::string bad = sig; bad[0] = bad[0] == '0' ? '1' : '0';
    CHECK(!s.stage(doc, bad, error) && error == "signature"); CHECK(!s.stage(doc + " ", sig, error)); }
  { UpdateStore s(d, key, 6); updates::write(s.pending(), novo); CHECK(!s.stage(doc, sig, error) && error == "version"); }
  // Diário corrompido não impede abrir, e uma atualização nova conserta.
  updates::write(d + "360tv-atualizacao.json", "{lixo");
  { UpdateStore s(d, key, 1); CHECK(s.prepare(error) == d + "360tv.xex"); } CHECK(stage(d));
  // Sem o app: diz o que falta.
  d = fresh(); std::remove((d + "360tv.xex").c_str());
  CHECK(launch(d, key, [](const std::string&) {}, [](const std::string&) {}) == "missing_app");
  if (std::system(("rm -r " + root).c_str())) return 1;
  std::printf("atualização: %d verificações certas\n", checks);
}
