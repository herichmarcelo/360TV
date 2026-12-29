#!/usr/bin/env python3
"""Embute as imagens e o changelog do 360TV no executável: assim uma atualização troca um arquivo só.

Uso: tv-embed.py saida.c arquivo [arquivo ...]"""
from pathlib import Path
import sys

out, files = Path(sys.argv[1]), sorted(map(Path, sys.argv[2:]), key=lambda p: p.name)
if not files:
    raise SystemExit('nenhum arquivo')
lines = ['// Gerado por tools/tv-embed.py', '#include <stddef.h>', '#include <string.h>']
for i, path in enumerate(files):
    data = path.read_bytes()
    lines.append(f'static const unsigned char file_{i}[] = {{')
    lines += [','.join(map(str, data[k:k + 32])) + ',' for k in range(0, len(data), 32)]
    lines.append('};')
lines.append('const unsigned char* tv_asset(const char* name, size_t* size) {')
lines += [f'  if (!strcmp(name, "{p.name}")) {{ *size = sizeof file_{i}; return file_{i}; }}' for i, p in enumerate(files)]
lines += ['  return NULL;', '}', '']
out.write_text('\n'.join(lines))
