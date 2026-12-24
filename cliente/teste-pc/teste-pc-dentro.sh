#!/bin/sh
# teste-pc-dentro.sh — o cliente heroes-remoto num PC (Xvfb 800x480 + Mesa llvmpipe, VPU ausente → software),
# contra o servidor de verdade. Gestos pelo xdotool (mouse = dedo), conferidos no servidor (q/D). Saída em /saida.
# Variáveis: URL (http://127.0.0.1:8098/heroes), TOKEN (do heroes.env, vem pelo ambiente do docker run; não é gravado).
set -u
S=/saida; mkdir -p $S; R=$S/relatorio.txt; : > $R
ok=0; falha=0
anota() { echo "$*" | tee -a $R; }
confere() { if [ "$1" = 1 ]; then ok=$((ok + 1)); anota "PASSOU $2"; else falha=$((falha + 1)); anota "FALHOU $2"; fi; }
srv() { curl -s -m 8 -H "X-Tela-Token: $TOKEN" --data-binary "$1" "$URL/e"; }
srv_n() { srv q | sed -n 's/^q n=\([0-9]*\) .*/\1/p'; }
srv_ult() { srv q | sed -n 's/^q n=[0-9]* ult=\(.\).*/\1/p'; }
campo() { cat /tmp/heroes-remoto-estado 2>/dev/null | tr ' ' '\n' | awk -F= -v k="$1" '$1 == k { print $2; exit }'; }
espera() { _e=0; while [ $_e -lt $(($1 * 5)) ]; do eval "$2" && return 0; sleep 0.2; _e=$((_e + 1)); done; return 1; }
export DISPLAY=:7
Xvfb :7 -screen 0 800x480x24 -nolisten tcp >/dev/null 2>&1 &
espera 5 'xdpyinfo >/dev/null 2>&1'
printf 'servidor=%s\ntoken=%s\n' "$URL" "$TOKEN" > /tmp/heroes.conf; chmod 600 /tmp/heroes.conf
anota "servidor: $(srv D)"
HEROES_CONF=/tmp/heroes.conf heroes-remoto & P=$!
espera 30 '[ "$(campo conectado)" = 1 ] && [ -n "$(campo quadros)" ] && [ "$(campo quadros)" -gt 0 ]'; r=$?
confere $([ $r = 0 ] && echo 1) "PC1 conecta e a imagem chega (dec=$(campo dec), vídeo $(campo video))"
sleep 4; anota "       $(cat /tmp/heroes-remoto-estado)"
import -window root $S/pc-conectado.png 2>/dev/null; confere $([ -s $S/pc-conectado.png ] && echo 1) "PC2 captura do cliente"
n0=$(srv_n); xdotool mousemove 400 240 click 1; sleep 1.5; n1=$(srv_n); u=$(srv_ult)
confere $([ "$n1" = $((n0 + 1)) ] && [ "$u" = t ] && echo 1) "PC3 clique = 't' no servidor ($n0 → $n1, '$u')"
n0=$(srv_n); xdotool mousemove 400 240 mousedown 1; sleep 1.2; import -window root $S/pc-segurando.png 2>/dev/null; xdotool mouseup 1; sleep 1.5
n1=$(srv_n); u=$(srv_ult)
confere $([ "$n1" = $((n0 + 2)) ] && [ "$u" = B ] && echo 1) "PC4 segurar = b + B no servidor ($n0 → $n1, '$u')"
n0=$(srv_n); xdotool mousemove 520 300 mousedown 1; for i in 1 2 3 4 5 6 7 8 9 10; do xdotool mousemove_relative -- -20 -10; sleep 0.03; done; xdotool mouseup 1; sleep 1.5
n1=$(srv_n); u=$(srv_ult)
confere $([ "$n1" = $((n0 + 2)) ] && [ "$u" = u ] && echo 1) "PC5 arrastar = d + u no servidor ($n0 → $n1, '$u')"
xdotool mousemove 300 200 mousedown 1; for i in 1 2 3 4 5 6 7 8 9 10; do xdotool mousemove_relative -- 20 10; sleep 0.03; done; xdotool mouseup 1; sleep 1
pid0=$(srv D | sed -n 's/.*pid=\([0-9]*\).*/\1/p')
kill -TERM $P; espera 6 '! kill -0 $P 2>/dev/null'; confere $([ $? = 0 ] && echo 1) "PC6 sai com SIGTERM"
HEROES_CONF=/tmp/heroes.conf heroes-remoto & P=$!
espera 30 '[ "$(campo conectado)" = 1 ] && [ -n "$(campo quadros)" ] && [ "$(campo quadros)" -gt 0 ]'; r=$?
pid1=$(srv D | sed -n 's/.*pid=\([0-9]*\).*/\1/p')
confere $([ $r = 0 ] && [ -n "$pid0" ] && [ "$pid0" = "$pid1" ] && echo 1) "PC7 reconecta na mesma partida (pid $pid0 → $pid1)"
sleep 3; import -window root $S/pc-reconectado.png 2>/dev/null
kill -TERM $P; sleep 2; rm -f /tmp/heroes.conf
cp /tmp/heroes-remoto.log $S/ 2>/dev/null
anota "RESULTADO PC: $ok de $((ok + falha))"
