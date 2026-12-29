#!/usr/bin/env bash
# Compila o 360TV para o PC, roda os testes e prepara client/build-tv/run (fontes, fundo, ícones).
set -euo pipefail
root=$(cd -- "$(dirname -- "$0")/.." && pwd)
cd "$root"
cmake -S client -B client/build-tv -DCMAKE_BUILD_TYPE=Release >/tmp/tv-conf.log 2>&1 || { tail -30 /tmp/tv-conf.log; exit 1; }
cmake --build client/build-tv -j"${JOBS:-3}" --target 360tv tv-m3u-test tv-catalog-test tv-hls-test tv-logo-test tv-update-test tv-source-test tv-guide-test tv-search-test tv-probe >/tmp/tv-build.log 2>&1 || { grep -nE "error|undefined" /tmp/tv-build.log | head -30; exit 1; }
grep -nE "src/tv/.*warning" /tmp/tv-build.log || true
run=client/build-tv/run
mkdir -p "$run"
cp client/assets/inter-*.ttf "$run/"
python3 tools/tv-assets.py client/assets/tv
client/build-tv/tv-hls-test
client/build-tv/tv-logo-test
client/build-tv/tv-update-test
client/build-tv/tv-source-test
client/build-tv/tv-guide-test
client/build-tv/tv-search-test
client/build-tv/tv-catalog-test
client/build-tv/tv-m3u-test "$@"
