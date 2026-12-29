# Atualizações do 360TV

- `default.xex` é o lançador (`client/src/tv/launcher_x360.cpp`): troca a versão baixada e abre o `360tv.xex`. Não usa rede.
- `360tv.xex` é o app, com imagens e changelog embutidos (`client/assets/tv/`). Uma atualização troca só ele.
- O app busca `atualizacao.json` e `atualizacao.json.sig` em `TV_UPDATE_URL` (variável do `tools/tv-xbox.sh`), ou no endereço escrito em `atualizacao-url.txt` ao lado do app. Só aceita o que estiver assinado com a chave de `client/src/tv/update_key.hpp`.
- A versão nova precisa desenhar 90 quadros para ser confirmada; senão, o próximo início volta para a anterior e ela não é mais oferecida.

## Lançar uma versão

1. Acrescente a versão no topo de `client/assets/tv/novidades.json`, com `build` maior que todos os anteriores.
2. `TV_UPDATE_URL=https://github.com/DONO/REPO/releases/latest/download/ tools/tv-xbox.sh`
3. `python3 tools/tv-release.py --key ~/.config/360tv/atualizacao.pem --xex client/build-x360/360tv.xex --out saida --repo DONO/REPO`
4. Crie a release `vVERSÃO` no GitHub com os três arquivos de `saida`.

A chave privada nunca entra no repositório. Sem ela não há como atualizar quem já tem o app: guarde uma cópia.
O lançador não se atualiza sozinho.
