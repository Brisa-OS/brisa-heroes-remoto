#!/bin/bash
# sessao-heroes.sh — sobe a tela virtual do Brisa Heroes Remoto e o servidor (dentro do contêiner brisa-heroes).
#   Xvfb (HEROES_TELA) + PulseAudio só com o sink nulo "tela" + VCMI (reiniciado se sair: volta ao menu) +
#   heroes-servidor.py em primeiro plano (se ele cair, o contêiner reinicia; a partida em andamento se perde só nesse
#   caso: queda do Wi-Fi ou troca de espectador NÃO mexem no jogo).
# Dados do jogo (proprietários, do próprio jogador): volume em HEROES_DADOS (/dados/Heroes3, só leitura).
set -u
: "${TELA_DISPLAY:=:99}" "${HEROES_TELA:=1600x960}" "${HEROES_ESCALA:=160}" "${HEROES_DADOS:=/dados/Heroes3}"
export DISPLAY=$TELA_DISPLAY TELA_DISPLAY HEROES_TELA HEROES_ESCALA HEROES_DADOS
export XDG_RUNTIME_DIR=${XDG_RUNTIME_DIR:-/tmp/xdg-$(id -u)}; mkdir -p "$XDG_RUNTIME_DIR"; chmod 700 "$XDG_RUNTIME_DIR"
: "${XDG_DATA_HOME:=$HOME/jogo/dados}" "${XDG_CONFIG_HOME:=$HOME/jogo/config}"
export XDG_DATA_HOME XDG_CONFIG_HOME

# sobras de um contêiner REINICIADO (o reboot do host reinicia sem recriar; 21/12 o brisa-tela ficou em laço por isto):
# trava do Xvfb e pid do PulseAudio velhos impedem os dois de subir
n=${DISPLAY#:}; rm -f "/tmp/.X$n-lock" "/tmp/.X11-unix/X$n"; rm -rf "$XDG_RUNTIME_DIR/pulse"

Xvfb "$DISPLAY" -screen 0 "${HEROES_TELA}x24" -nolisten tcp -noreset -dpi 96 >/dev/null 2>&1 &
for _ in $(seq 50); do xdpyinfo >/dev/null 2>&1 && break; sleep 0.1; done

pulseaudio --daemonize=no --exit-idle-time=-1 -n --log-target=stderr --log-level=error \
    --load="module-native-protocol-unix" \
    --load="module-null-sink sink_name=tela rate=48000 channels=2 sink_properties=device.description=Heroes" \
    --load="module-always-sink" &
for _ in $(seq 50); do pactl info >/dev/null 2>&1 && break; sleep 0.1; done
pactl set-default-sink tela 2>/dev/null
export PULSE_SINK=tela SDL_AUDIODRIVER=pulseaudio

# dados do jogador → pasta de dados do VCMI (links; o volume é só leitura). Salvamentos ficam no volume "jogo".
V=$XDG_DATA_HOME/vcmi; mkdir -p "$V"
for p in Data Maps Mp3; do
    o=$(find "$HEROES_DADOS" -maxdepth 1 -iname "$p" 2>/dev/null | head -1)
    [ -n "$o" ] && ln -sfn "$o" "$V/$p"
done

jogo() {
    python3 /app/vcmi-config.py
    # sem gerenciador de janelas: SDL não deve esperar "foco" para desenhar nem minimizar ao perder o foco
    SDL_VIDEO_MINIMIZE_ON_FOCUS_LOSS=0 vcmiclient
}
(
    while :; do
        if [ -e "$V/Data" ]; then
            jogo >>/tmp/vcmi.log 2>&1; rc=$?; echo "== vcmi saiu ($rc) $(date)" >>/tmp/vcmi.log
            # Sair por dentro do jogo = código 0 → conta uma "saída voluntária"; o heroes-servidor anuncia no "q" (fim=N) e o
            # tablet fecha o app. Crash (134/139...) ou docker stop (143) não contam: o tablet espera o VCMI voltar.
            if [ "$rc" = 0 ]; then read -r nf < /tmp/heroes-fim 2>/dev/null || nf=0; echo $((nf + 1)) > /tmp/heroes-fim; fi
        else
            echo "== faltam os dados do jogo em $HEROES_DADOS $(date)" >>/tmp/vcmi.log; sleep 28
        fi
        sleep 2
    done
) &

exec python3 /app/heroes-servidor.py
