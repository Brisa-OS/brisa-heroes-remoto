#!/bin/bash
# carrega-dados.sh <pasta do Heroes3> usuario@servidor — copia os dados ORIGINAIS do jogo (do próprio jogador) para o
# volume Docker "brisa-heroes-dados" do servidor, sem cópia intermediária em disco (tar pelo SSH).
# A pasta precisa ter Data/ (h3bitmap.lod, h3sprite.lod, heroes3.snd...), e de preferência Maps/ e Mp3/.
# Os dados nunca vão para o repositório, a loja, a imagem do sistema ou o GitHub.
set -euo pipefail
ORIG=${1:?uso: carrega-dados.sh <pasta Heroes3> usuario@servidor}
DEST=${2:?uso: carrega-dados.sh <pasta Heroes3> usuario@servidor}
ls "$ORIG"/Data/[Hh]3[Bb][Ii][Tt][Mm][Aa][Pp].[Ll][Oo][Dd] >/dev/null 2>&1 || { echo "falta Data/H3bitmap.lod em $ORIG"; exit 2; }
ssh "$DEST" 'sudo docker volume create brisa-heroes-dados >/dev/null'
tar -C "$ORIG" -cf - Data $( [ -d "$ORIG/Maps" ] && echo Maps ) $( [ -d "$ORIG/Mp3" ] && echo Mp3 ) \
  | ssh "$DEST" 'sudo docker run -i --rm --network none -v brisa-heroes-dados:/dados debian:trixie-slim \
        sh -c "mkdir -p /dados/Heroes3 && tar -C /dados/Heroes3 -xf - && chown -R 1000:1000 /dados/Heroes3 && du -sh /dados/Heroes3"'
