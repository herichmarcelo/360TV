// default.xex do 360TV: troca a versão se houver uma baixada e abre o 360tv.xex. Não usa rede nem envia nada.
#include <xsdk/display.h>
#include <xsdk/gpu.h>
#include <xsdk/log.h>
#include <xsdk/present.h>
#include <xsdk/text.h>
#include <xsdk/thread.h>
#include <xsdk/xam.h>

#include <cerrno>
#include <cstdio>

#include "boot_log.h"
#include "tv/update_key.hpp"
#include "tv/update_store.hpp"

namespace {
void note(const std::string& s) {
  xsdk_log_write("360TV lançador: %s", s.c_str());
  boot_event("info", "launcher", "%s", s.c_str());
  if (FILE* f = std::fopen("lancador.log", "a")) { std::fprintf(f, "%s\n", s.c_str()); std::fclose(f); }
}
// Tela de erro com a fonte embutida do xsdk; espera o B.
void fail(const std::string& reason) {
  bool gpu = NT_SUCCESS(xsdk_gpu_open()), present = false, text = false;
  uint32_t w = 0, h = 0;
  if (gpu) present = NT_SUCCESS(xsdk_present_open(XSDK_DISPLAY_720P, 2, 1, &w, &h));
  if (present) text = NT_SUCCESS(xsdk_text_open());
  std::string body = reason == "missing_app" ? "Falta o arquivo 360tv.xex.\nCopie a pasta 360TV completa de novo." : "O 360tv.xex nao abriu.\nCopie a pasta 360TV completa de novo.";
  body += "\n\nMotivo: " + reason + "\n\n[ B ]  Sair";
  uint32_t scale = w >= 1000 ? 2 : 1;
  for (bool released = false;;) {
    uint32_t address = 0;
    if (text && NT_SUCCESS(xsdk_present_begin(&address, 1000))) {
      xsdk_gpu_resolve(address, w, h, 0xFF0A130D); xsdk_gpu_set_target(w, h);
      xsdk_text_draw(60, 60, scale, 0xFF5BDC12, "360TV");
      xsdk_text_draw(60, 130, scale, 0xFFFFFFFF, body.c_str());
      xsdk_gpu_resolve(address, w, h, 0xFF0A130D); xsdk_present_end();
      xsdk_gpu_wait(xsdk_gpu_fence(), 1000);
    }
    bool down = false;
    for (uint32_t user = 0; user < 4; ++user) { INPUT_STATE state{}; if (!XamInputGetState(user, 0, &state)) down |= (state.gamepad.buttons & INPUT_GAMEPAD_B) != 0; }
    if (!down) released = true;
    if ((down && released) || !text) break;
    xsdk_thread_sleep(16);
  }
  if (text) xsdk_text_close();
  if (present) xsdk_present_close();
  if (gpu) xsdk_gpu_close();
}
}  // namespace

int main() {
  boot_open("", "launcher");
  boot_environment();
  std::remove("lancador.log");
  auto error = tv::launch("", tv::updateKey, [](const std::string& path) {
    // game: é a pasta de onde o Aurora abriu o app, no HD ou no pendrive.
    std::string full = "game:\\" + path;
    note("abrindo " + full);
    int r = xsdk_launch(full.c_str(), nullptr, 0);
    note("voltou " + std::to_string(r) + " errno " + std::to_string(errno));
  }, note);
  fail(error);
  return 1;
}
