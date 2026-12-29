#!/usr/bin/env bash
# PUBLICA no GitHub: cria o repositório se faltar, envia o código, a release de saida/ e liga o site.
# Antes: tools/tv-pacote.sh dono/nome, e estar conectado com: gh auth login -s workflow
#   tools/tv-publicar.sh dono/nome
set -euo pipefail
cd "$(dirname "$0")/.."
repo=${1:?uso: tools/tv-publicar.sh dono/nome}
version=$(cat saida/versao)
[ "$(gh api user -q .login)" = "${repo%%/*}" ] || { echo "o gh está conectado em outra conta"; exit 1; }
[ -z "$(git status --porcelain)" ] || { echo "há mudanças sem commit"; exit 1; }
grep -q "github.com/$repo/releases/download/v$version/360tv.xex" saida/atualizacao.json || { echo "saida/ é de outro repositório ou versão"; exit 1; }
gh repo view "$repo" >/dev/null 2>&1 || gh repo create "$repo" --public --description "IPTV nativo para Xbox 360: TV ao vivo, filmes e séries da sua lista M3U ou Xtream" --homepage "https://${repo%%/*}.github.io/${repo##*/}/"
git remote get-url github >/dev/null 2>&1 || git remote add github "https://github.com/$repo.git"
git -c credential.helper= -c credential.helper='!gh auth git-credential' push github HEAD:main
gh release view "v$version" -R "$repo" >/dev/null 2>&1 || gh release create "v$version" -R "$repo" --target "$(git rev-parse HEAD)" --title "360TV $version" --notes-file saida/notas.md \
  saida/360TV.zip saida/360tv.xex saida/atualizacao.json saida/atualizacao.json.sig
gh api "repos/$repo/pages" >/dev/null 2>&1 || gh api -X POST "repos/$repo/pages" -f build_type=workflow >/dev/null
gh workflow run site.yml -R "$repo" --ref main
echo "publicado: https://github.com/$repo"
