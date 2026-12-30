# 360TV

**IPTV nativo para Xbox 360 desbloqueado.** TV ao vivo, filmes e séries da sua lista M3U ou Xtream, direto no console, sem PC ligado.

[Site](https://herichmarcelo.github.io/360TV/) · [Baixar](https://github.com/herichmarcelo/360TV/releases/latest/download/360TV.zip) · [Versões](https://github.com/herichmarcelo/360TV/releases)

![Tela de Filmes do 360TV](site/app/img/filmes.jpg)

> **Versão de teste.** Num Xbox 360 real, a 0.3 tocou canais ao vivo. A 0.10 chegou pela atualização do próprio app e rodou com um login Xtream de cerca de 28 mil itens. Busca e guia foram testados só no PC. O 360TV não entrega lista: o login do teste é de quem testou.

## O que ele faz

- Canais ao vivo em HLS e MPEG-TS; filmes e episódios em MP4 e MKV (H.264, com som AAC, AC3 ou MP3).
- Lista por arquivo `lista.m3u`, endereço M3U ou login Xtream, com teclado na tela.
- Busca por nome ou número do canal, favoritos e histórico.
- Guia de programação (XMLTV ou do servidor Xtream), com o que passa agora em cada canal.
- Séries por temporada, continuar de onde parou, capas e logos. Sinopse e nota em servidores Xtream.
- Aviso de versão nova com o que mudou. As atualizações são assinadas, e o app volta sozinho para a anterior se a nova não abrir.

## É só um player

O 360TV reproduz a lista que você colocar. Ele não hospeda, não transmite, não vende e não fornece filmes, séries, canais nem listas de canais, e não indica provedores. O Xbox se conecta direto ao servidor da lista escolhida.

A única lista que vem junto é de teste, com vídeos de licença aberta guardados no Internet Archive. Use só conteúdo que você tem direito de assistir.

## Instalar

1. Baixe o `360TV.zip` e extraia.
2. Copie a pasta `360TV` inteira para `Usb0:\Apps\` (pendrive FAT32) ou `Hdd1:\Apps\` (FTP em modo binário).
3. Abra o `default.xex` pelo Aurora, Freestyle ou XeXMenu.
4. Em **Configurações**, escolha de onde vem a sua lista.

Seu login fica em texto simples na pasta do app. Não compartilhe a pasta depois de usar.

## Compilar

- PC (Linux): `tools/tv-pc.sh` compila e roda os testes.
- Xbox 360: `tools/tv-xbox.sh`, com o xsdk e o vulkan4xenon. Veja [docs/BUILD.md](docs/BUILD.md), que veio do projeto base.
- Lançar uma versão: [docs/360TV-ATUALIZACOES.md](docs/360TV-ATUALIZACOES.md).

O código do app está em `client/src/tv`, e o site em `site`.

## Créditos

Feito sobre o [Tube360 v0.4.1](https://github.com/revive360/tube360), de Pedro Henrique Quadro (MIT), que traz a base gráfica, de rede e de vídeo. O resto do código dele continua neste repositório. Usa [xsdk](https://github.com/xenosworks/xsdk), [vulkan4xenon](https://github.com/xenosworks/vulkan4xenon), FFmpeg e outros, listados em [THIRD_PARTY.md](THIRD_PARTY.md).

Licença [MIT](LICENSE). Projeto independente, sem ligação com a Microsoft nem com o Tube360.
