#!/usr/bin/env python3
# vcmi-config.py — grava no settings.json do VCMI (volume "jogo") só as chaves que o servidor precisa; o resto das
# escolhas do jogador (som, velocidade, IA...) é mantido. Chamado pelo sessao-heroes.sh antes de cada início do jogo.
import json
import os
import sys

arq = os.path.join(os.environ.get('XDG_CONFIG_HOME', os.path.expanduser('~/.config')), 'vcmi', 'settings.json')
w, h = (int(v) for v in os.environ.get('HEROES_TELA', '1600x960').split('x'))
escala = int(os.environ.get('HEROES_ESCALA', '160'))
try:
    with open(arq) as f:
        s = json.load(f)
except (OSError, ValueError):
    s = {}


def poe(caminho, valor, so_se_falta=False):
    d = s
    for k in caminho[:-1]:
        d = d.setdefault(k, {})
    if so_se_falta and caminho[-1] in d:
        return
    d[caminho[-1]] = valor


# obrigatórias (a tela virtual e o jeito de tocar dependem delas)
poe(['video', 'resolution'], {'width': w, 'height': h, 'scaling': escala})
poe(['video', 'fullscreen'], True)            # janela sem borda do tamanho do Xvfb (não há gerenciador de janelas)
poe(['video', 'realFullscreen'], False)
poe(['video', 'showIntro'], False)
poe(['video', 'vsync'], False)
poe(['video', 'driver'], 'software')          # sem GPU no servidor: o renderizador de software do SDL (sem Mesa)
poe(['adventure', 'leftButtonDrag'], True)    # arrastar o dedo rola o mapa; tocar (sem arrastar) clica ao soltar
# padrões (o jogador pode mudar no próprio jogo)
# quadros do jogo = quadros do vídeo (15): acima disso é CPU jogada fora (21/12: 141% do contêiner no menu a 30 q/s)
poe(['video', 'targetfps'], int(os.environ.get('HEROES_QPS_JOGO', '15')))
poe(['video', 'upscalingFilter'], 'xbrz2', True)
poe(['video', 'fontScalingFactor'], 1.2, True)  # letras 1,2x (como no tablet); a altura lógica mínima (600) não deixa a
                                                # interface passar de 80% em 480 px de altura, então o ganho vem do texto
poe(['adventure', 'tileZoom'], 40, True)        # mapa em 125% (como no tablet); zoom −/+ no menu do app
poe(['general', 'language'], os.environ.get('HEROES_IDIOMA', 'portuguese'), True)
poe(['general', 'notifications'], False, True)
poe(['general', 'enableUiEnhancements'], True, True)
# log em "info" (o padrão do esquema é trace em arquivo: CPU e disco à toa; HEROES_LOG=trace para investigar)
poe(['logging', 'loggers'], [{'domain': 'global', 'level': os.environ.get('HEROES_LOG', 'info')},
                             {'domain': 'rng', 'level': 'info'}])
os.makedirs(os.path.dirname(arq), exist_ok=True)
with open(arq + '.novo', 'w') as f:
    json.dump(s, f, indent=1)
os.replace(arq + '.novo', arq)
print(f'vcmi-config: {w}x{h} escala {escala}% em {arq}', file=sys.stderr)
