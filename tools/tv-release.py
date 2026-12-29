#!/usr/bin/env python3
"""Monta os arquivos de uma versão do 360TV: 360tv.xex, atualizacao.json e a assinatura. NÃO publica nada.

O changelog vem de client/assets/tv/novidades.json: a primeira entrada é a versão que está saindo.
  tv-release.py --key ~/.config/360tv/atualizacao.pem --xex client/build-x360/360tv.xex --out saida [--repo dono/nome]
Sem --repo, o app baixa o 360tv.xex da mesma pasta do atualizacao.json (teste em rede local)."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys

root = Path(__file__).resolve().parent.parent
p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
p.add_argument('--key', type=Path, required=True)
p.add_argument('--xex', type=Path, required=True)
p.add_argument('--out', type=Path, required=True)
p.add_argument('--news', type=Path, default=root / 'client/assets/tv/novidades.json')
p.add_argument('--repo')
a = p.parse_args()

xex = a.xex.read_bytes()
if xex[:4] != b'XEX2' or len(xex) > 64 << 20:
    p.error('esperado um XEX2 de até 64 MB')
changes = json.loads(a.news.read_text(encoding='utf-8'))['changes']
if [c['build'] for c in changes] != sorted({c['build'] for c in changes}, reverse=True):
    p.error('builds do changelog devem ser únicos, do maior para o menor')
for c in changes:
    if not re.fullmatch(r'[0-9A-Za-z.+-]{1,20}', c['version']) or not c['items'] or len(c['items']) > 30:
        p.error(f'versão ou itens inválidos: {c["version"]}')
    for text in c['items']:
        if not 1 <= len(text.encode()) <= 400 or any(ord(ch) < 32 for ch in text):
            p.error(f'item vazio ou longo demais em {c["version"]}')
if a.repo and not re.fullmatch(r'[A-Za-z0-9-]+/[A-Za-z0-9._-]+', a.repo):
    p.error('--repo deve ser dono/nome')
url = f'https://github.com/{a.repo}/releases/download/v{changes[0]["version"]}/360tv.xex' if a.repo else '360tv.xex'
a.out.mkdir(parents=True, exist_ok=True)
doc = json.dumps(dict(schema=1, app='360tv', size=len(xex), sha256=hashlib.sha256(xex).hexdigest(), url=url, changes=changes[:60]), ensure_ascii=False, indent=1) + '\n'
if len(doc.encode()) > 65536:
    p.error('changelog passou de 64 KB: tire as versões mais antigas')
(a.out / '360tv.xex').write_bytes(xex)
target = a.out / 'atualizacao.json'
target.write_text(doc, encoding='utf-8', newline='\n')
subprocess.run([sys.executable, str(root / 'tools/sign-updates.py'), '--key', str(a.key), 'sign', str(target)], check=True, stdout=subprocess.DEVNULL)
print(f'versão {changes[0]["version"]} build {changes[0]["build"]} em {a.out} (nada foi publicado)')
