#!/bin/bash
# teste-pc.sh usuario@servidor — roda o cliente heroes-remoto num contêiner (Xvfb) NO PRÓPRIO SERVIDOR, contra o
# brisa-heroes (rede do host → 127.0.0.1:8098, que não passa pelo DOCKER-USER). Resultado em logs/heroes-remoto/pc-<data>/.
# O token é lido no servidor (sudo) e passado só pelo ambiente do contêiner de teste; não é gravado no notebook.
set -euo pipefail
DEST=${1:?uso: teste-pc.sh usuario@servidor}
AQUI=$(cd "$(dirname "$0")" && pwd); P=$(cd "$AQUI/../../.." && pwd)
CTX=$(mktemp -d); trap 'rm -rf "$CTX"' EXIT
mkdir -p "$CTX/ctx/heroes" "$CTX/ctx/tela" "$CTX/ctx/comum"
cp "$AQUI"/{Makefile,heroes-remoto.c,heroes-remoto-toque.c} "$CTX/ctx/heroes/"; mkdir -p "$CTX/ctx/heroes/teste-pc"; cp "$AQUI/teste-pc/audio-nulo.c" "$CTX/ctx/heroes/teste-pc/"
cp "$P"/projetos/brisa-tela/cliente/*.[ch] "$CTX/ctx/tela/"
cp "$P"/buildroot-ext/package/comum/*.h "$CTX/ctx/comum/"
cp "$AQUI"/teste-pc/{Dockerfile,teste-pc-dentro.sh} "$CTX/"
ssh "$DEST" 'rm -rf /tmp/heroes-pc && mkdir -p /tmp/heroes-pc'
tar -C "$CTX" -cf - . | ssh "$DEST" 'tar -C /tmp/heroes-pc -xf -'
SAI="$P/logs/heroes-remoto/pc-$(date +%Y%m%d-%H%M)"; mkdir -p "$SAI"
ssh "$DEST" 'cd /tmp/heroes-pc && chmod +x teste-pc-dentro.sh && sudo nice -n 15 docker build -t brisa-heroes-pc-teste . > /tmp/heroes-pc/build.log 2>&1 \
  && rm -rf /tmp/heroes-pc/saida && mkdir -p /tmp/heroes-pc/saida \
  && sudo sh -c ". /etc/brisa-heroes/heroes.env; docker run --rm --network host -e URL=http://127.0.0.1:8098/heroes -e TOKEN=\$TELA_TOKEN -v /tmp/heroes-pc/saida:/saida brisa-heroes-pc-teste" ; sudo chown -R $(id -u) /tmp/heroes-pc/saida'
scp -q "$DEST":/tmp/heroes-pc/saida/* "$SAI/"
echo "resultado em $SAI"; tail -1 "$SAI/relatorio.txt"
