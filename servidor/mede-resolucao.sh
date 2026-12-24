#!/bin/bash
# mede-resolucao.sh usuario@servidor [tela:escala ...] — compara configurações da tela do jogo no contêiner brisa-heroes.
# Para cada uma: recria o contêiner com HEROES_TELA/HEROES_ESCALA, espera o VCMI, mede a CPU do contêiner (docker
# stats, média de 3 leituras) COM um espectador (fluxo lido pelo notebook por 25 s), SEM espectador (antes do repouso)
# e EM REPOUSO, e guarda a captura do vídeo que o tablet receberia (1 quadro decodificado do fluxo, 800x480) e a da tela.
# Resultado em logs/heroes-remoto/resolucao-<data>/. Volta à configuração do docker-compose.yml no fim.
# O token é lido no servidor a cada uso e não é gravado.
set -uo pipefail
DEST=${1:?uso: mede-resolucao.sh usuario@servidor [1600x960:160 1000x600:100 ...]}; shift
CONFS=${*:-1600x960:160 1000x600:100}
AQUI=$(cd "$(dirname "$0")" && pwd); P=$(cd "$AQUI/../../.." && pwd)
SAI="$P/logs/heroes-remoto/resolucao-$(date +%Y%m%d-%H%M)"; mkdir -p "$SAI"; R="$SAI/resultado.txt"
URL=http://${DEST#*@}:8098/heroes
tok() { ssh "$DEST" 'sudo sed -n "s/^TELA_TOKEN=//p" /etc/brisa-heroes/heroes.env'; }
cpu() { ssh "$DEST" 'for i in 1 2 3; do sudo docker stats --no-stream --format "{{.CPUPerc}}" brisa-heroes; done' | tr -d % | awk '{s+=$1} END {printf "%.0f", s/NR}'; }
sobe() {   # sobe TELA ESCALA OCIOSO
    ssh "$DEST" "cd /opt/brisa-heroes && sudo docker compose -f docker-compose.yml -f - up -d --force-recreate >/dev/null 2>&1 <<EOF
services:
  heroes:
    environment:
      HEROES_TELA: \"$1\"
      HEROES_ESCALA: \"$2\"
      HEROES_OCIOSO_S: \"$3\"
EOF"
    for _ in $(seq 60); do
        T=$(tok); r=$(curl -s -m 5 -H "X-Tela-Token: $T" --data-binary D "$URL/e"); unset T
        case "$r" in *vcmi=sim*) sleep 8; return 0 ;; esac; sleep 2
    done; return 1
}
echo "configuração | CPU com espectador | CPU sem espectador | CPU em repouso | kbit/s" | tee "$R"
for c in $CONFS; do
    tela=${c%%:*}; esc=${c##*:}
    sobe "$tela" "$esc" 40 || { echo "$c | VCMI não subiu" | tee -a "$R"; continue; }
    T=$(tok)
    curl -s -m 15 -H "X-Tela-Token: $T" -o "$SAI/tela-$tela.png" "$URL/captura"
    curl -s -m 25 -H "X-Tela-Token: $T" "$URL/fluxo?w=800&h=480" -o "$SAI/fluxo-$tela.bin" & F=$!
    sleep 8; c1=$(cpu); wait $F
    unset T
    sleep 6; c2=$(cpu)
    sleep 45; c3=$(cpu)
    kb=$(python3 -I -c "import os,sys; print(round(os.path.getsize(sys.argv[1])*8/25/1000))" "$SAI/fluxo-$tela.bin")
    # 1 quadro do vídeo como o tablet veria (H.264 extraído do BTL1 → PNG pelo GStreamer do notebook)
    python3 -I - "$SAI/fluxo-$tela.bin" "$SAI/video-$tela.h264" <<'E'
import struct, sys
d = open(sys.argv[1], 'rb').read(); o = open(sys.argv[2], 'wb'); i = 0
while i + 16 <= len(d):
    t, f, _, n, ts = struct.unpack('>cBHIQ', d[i:i + 16])
    if t == b'V': o.write(d[i + 16:i + 16 + n])
    i += 16 + n
E
    gst-launch-1.0 -q filesrc location="$SAI/video-$tela.h264" ! h264parse ! openh264dec ! videoconvert ! videorate \
        ! video/x-raw,framerate=1/1 ! pngenc snapshot=false ! multifilesink location="$SAI/video-$tela-%02d.png" max-files=3 2>/dev/null
    echo "$tela a $esc% | ${c1}% | ${c2}% | ${c3}% | $kb" | tee -a "$R"
done
# volta ao compose oficial
ssh "$DEST" 'cd /opt/brisa-heroes && sudo docker compose up -d --force-recreate >/dev/null 2>&1'
echo "capturas e vídeo em $SAI"
