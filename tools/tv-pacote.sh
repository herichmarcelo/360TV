#!/usr/bin/env bash
# Compila o 360TV já com o endereço de atualização e monta os arquivos da release em saida/. NÃO publica.
#   tools/tv-pacote.sh dono/nome
set -euo pipefail
cd "$(dirname "$0")/.."
repo=${1:?uso: tools/tv-pacote.sh dono/nome}
key=${TV_KEY:-$HOME/.config/360tv/atualizacao.pem}
set -a; . "${TUBE360_BUILD_ENV:-$HOME/.config/tube360/build.env}"; set +a
APP_NAME=360TV TV_UPDATE_URL="https://github.com/$repo/releases/latest/download/" bash tools/tv-xbox.sh
rm -rf saida; mkdir -p saida/360TV
python3 tools/tv-release.py --key "$key" --xex client/build-x360/360tv.xex --out saida --repo "$repo"
cp client/build-x360/360tv-launcher.xex saida/360TV/default.xex
cp client/build-x360/360tv.xex client/assets/inter-{300,400,600,700}.ttf LICENSE THIRD_PARTY.md saida/360TV/
cp client/assets/OFL-Inter.txt saida/360TV/
cp client/assets/tv-lista.m3u saida/360TV/lista.m3u
sed 's/$/\r/' client/assets/tv-LEIA-ME.txt > saida/360TV/LEIA-ME.txt
cp -r client/assets/capa-aurora saida/
(cd saida && python3 -m zipfile -c 360TV.zip 360TV capa-aurora)
python3 - <<'E'
import json
c = json.load(open('client/assets/tv/novidades.json', encoding='utf-8'))['changes'][0]
open('saida/versao', 'w').write(c['version'])
open('saida/notas.md', 'w', encoding='utf-8').write('\n'.join('- ' + i for i in c['items']) + '\n\n**Para instalar:** baixe o `360TV.zip`, copie a pasta `360TV` para o console e abra o `default.xex`. Os outros arquivos são usados pela atualização dentro do app.\n\nVersão de teste, conferida no PC. Se algo falhar no console, abra uma issue com os arquivos `.log`.\n')
E
ls -la saida saida/360TV
