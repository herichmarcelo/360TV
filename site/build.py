#!/usr/bin/env python3
"""Monta o site do 360TV: a página do app em /app/ e os redirecionamentos em volta.

  python3 site/build.py SAIDA --repo dono/nome
A versão e as novidades vêm de client/assets/tv/novidades.json, o mesmo arquivo que o app mostra."""
import argparse, html, json, re, shutil
from pathlib import Path

here = Path(__file__).resolve().parent
p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
p.add_argument('out', type=Path)
p.add_argument('--repo', required=True)
a = p.parse_args()
if not re.fullmatch(r'[A-Za-z0-9-]+/[A-Za-z0-9._-]+', a.repo):
    p.error('--repo deve ser dono/nome')
owner, name = a.repo.split('/')
repo, site = f'https://github.com/{a.repo}', f'https://{owner.lower()}.github.io/{name}'
changes = json.loads((here.parent / 'client/assets/tv/novidades.json').read_text(encoding='utf-8'))['changes']
e = html.escape
news = ''.join(f'<h3>{e(c["version"])}<span>{e(c["date"])}</span></h3><ul>{"".join(f"<li>{e(i)}</li>" for i in c["items"])}</ul>' for c in changes[:3])
news += f'<p style="margin-top:26px"><a href="{repo}/releases">Todas as versões</a></p>'

fonts = a.out / 'app/fonts'
for d in (fonts, a.out / 'app/img'):
    d.mkdir(parents=True, exist_ok=True)
for f in (here / 'app/img').iterdir():
    shutil.copyfile(f, a.out / 'app/img' / f.name)
for w in (400, 600, 700):
    shutil.copyfile(here.parent / f'client/assets/inter-{w}.ttf', fonts / f'inter-{w}.ttf')
shutil.copyfile(here.parent / 'client/assets/OFL-Inter.txt', fonts / 'OFL-Inter.txt')
page = (here / 'app/index.html').read_text(encoding='utf-8')
for key, value in {'SITE': site, 'REPO': repo, 'VERSAO': e(changes[0]['version']), 'NOVIDADES': news}.items():
    page = page.replace('{{' + key + '}}', value)
assert '{{' not in page
(a.out / 'app/index.html').write_text(page, encoding='utf-8', newline='\n')


def redirect(path, to, title, text):
    """Página que leva a outra: na hora com meta refresh, e com link para quem o navegador não levar."""
    f = a.out / path
    f.parent.mkdir(parents=True, exist_ok=True)
    f.write_text(f'''<!doctype html>
<html lang="pt-BR"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>{title}</title><meta http-equiv="refresh" content="0; url={to}"><link rel="canonical" href="{to if to.startswith("http") else site + "/app/"}">
<style>body{{margin:0;min-height:100vh;display:grid;place-items:center;background:#040805;color:#f4f8f4;font:18px/1.6 system-ui,sans-serif;text-align:center}}a{{color:#a6ff3d}}main{{padding:20px}}</style>
</head><body><main><p>{text}</p><p><a href="{to}">Toque aqui se não abrir sozinho</a></p></main></body></html>
''', encoding='utf-8', newline='\n')


redirect('index.html', 'app/', '360TV', 'Abrindo a página do 360TV')
redirect('baixar/index.html', f'{repo}/releases/latest/download/360TV.zip', 'Baixar o 360TV', 'O download do 360TV vai começar')
redirect('novidades/index.html', f'{repo}/releases', 'Novidades do 360TV', 'Abrindo as versões do 360TV')
redirect('github/index.html', repo, '360TV no GitHub', 'Abrindo o 360TV no GitHub')
redirect('404.html', f'{site}/app/', 'Página não encontrada', 'Essa página não existe. Abrindo a do 360TV')
(a.out / '.nojekyll').touch()
print(f'site em {a.out}: {site}/')
