#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
heroes-servidor — "Brisa Heroes Remoto", lado do servidor (0.1, 21/12/2026).

Reaproveita o servidor da Tela Remota (tela-servidor.py, protocolo BTL1: H.264 + Opus por HTTP, entrada em texto)
SEM alterá-lo: o módulo é importado e só as partes do navegador são trocadas por partes do jogo:
  - tela fixa: o Xvfb tem o tamanho escolhido para o VCMI (HEROES_TELA, p.ex. 1600x960 com interface 160%); o tablet
    pede o tamanho DELE em /fluxo?w=&h= e o servidor reduz a imagem (videoscale) para esse tamanho, sem mexer no X;
  - coordenadas do tablet (pixels do vídeo) → pixels da tela virtual;
  - entrada de jogo: tocar = clique; segurar = botão direito APERTADO enquanto o dedo estiver na tela (no Heroes a
    janela de informação só fica aberta com o botão apertado); arrastar = botão esquerdo arrastando (com
    adventure.leftButtonDrag o VCMI rola o mapa; nas outras telas move controles deslizantes); roda = zoom do mapa;
  - sem navegador: endereço, voltar, versão dos sites etc. são ignorados.

Comandos novos (opcionais, regra de compatibilidade da BTL1 §5; o tela-servidor responde "?" aos desconhecidos):
  b x y   aperta o botão direito (início do "segurar")       B x y   solta o botão direito
  q       estado da entrada: "q n=<eventos> ult=<último comando, em pixels da tela virtual>"
  D       diagnóstico: "D dados=sim|nao vcmi=sim|nao pid=<pid do VCMI> tela=WxH escala=N ..."
  H       impressão da tela para os testes: "H v1 v2 ... v960" (tela reduzida a 40x24, tons de cinza 0–255)
Rotas novas: GET <prefixo>/captura (PNG da tela virtual, para testes) e as do tela-servidor (fluxo, e, estado).
Variáveis: as do tela-servidor (TELA_TOKEN, TELA_PREFIXO=/heroes, TELA_ESCUTA=0.0.0.0:8098, TELA_QPS...) e
  HEROES_OCIOSO_S (60: sem espectador por esse tempo → jogo congelado e captura pausada; 0 = nunca),
  HEROES_TELA (1600x960), HEROES_ESCALA (160), HEROES_REDUZ (método do videoscale: 0 vizinho, 1 bilinear,
  4 4-tap, 5 lanczos...; padrão 4), HEROES_DADOS (/dados/Heroes3).
"""
import collections
import importlib.util
import os
import signal
import subprocess
import sys
import threading
import time

AQUI = os.path.dirname(os.path.abspath(__file__))
os.environ.setdefault('TELA_PREFIXO', '/heroes')
os.environ.setdefault('TELA_ESCUTA', '0.0.0.0:8098')
os.environ.setdefault('TELA_NAVEGADOR', 'nenhum')
os.environ.setdefault('TELA_QPS', '15')
os.environ.setdefault('TELA_KBPS', '900')
os.environ.setdefault('TELA_LARG', '800')
os.environ.setdefault('TELA_ALT', '480')
TELA = os.environ.get('HEROES_TELA', '1600x960')
os.environ['TELA_MAX'] = TELA
SW, SH = (int(v) for v in TELA.split('x'))
REDUZ = os.environ.get('HEROES_REDUZ', '4')
DADOS = os.environ.get('HEROES_DADOS', '/dados/Heroes3')
VERSAO = '0.2'

_spec = importlib.util.spec_from_file_location('tela_servidor', os.path.join(AQUI, 'tela-servidor.py'))
T = importlib.util.module_from_spec(_spec)
sys.modules['tela_servidor'] = T
_spec.loader.exec_module(T)
Gst = T.Gst
log = T.log

# ---------------------------------------------------------------- redução com filtro melhor (texto legível)
_parse_original = Gst.parse_launch


def _parse_launch(desc):
    return _parse_original(desc.replace('! videoscale !', f'! videoscale method={REDUZ} !', 1))


Gst.parse_launch = _parse_launch

# ---------------------------------------------------------------- tela fixa


def define_tamanho(w, h):
    """O tablet pede o tamanho dele: só o vídeo muda (a tela virtual do jogo fica do tamanho de HEROES_TELA)."""
    w = max(320, min(SW, w)) & ~1
    h = max(200, min(SH, h)) & ~1
    with T.TAM_TRAVA:
        if (w, h) == (T.W, T.H) and T.PIPE is not None:
            return
        T.W, T.H = w, h
        if T.PIPE is not None:
            T.PIPE.set_state(Gst.State.NULL)
        T.monta_pipeline()
        log(f'vídeo: {w}x{h} (tela do jogo {SW}x{SH})')


def janela_vcmi():
    return T._x('xdotool', 'search', '--onlyvisible', '--class', 'vcmiclient').split()


def encaixa_navegador():
    """Sem gerenciador de janelas: o VCMI fica em 0,0 do tamanho da tela e com o foco (teclas)."""
    for j in janela_vcmi():
        g = T._x('xdotool', 'getwindowgeometry', j)
        if f'Geometry: {SW}x{SH}' not in g or 'Position: 0,0' not in g:
            T._x('xdotool', 'windowmove', j, '0', '0', 'windowsize', j, str(SW), str(SH))
        if T._x('xdotool', 'getwindowfocus').strip() != j:
            T._x('xdotool', 'windowfocus', j)


_tit = {'t': 0.0, 'v': ''}


def pagina_atual():
    if time.time() - _tit['t'] > 2:
        _tit['t'] = time.time()
        js = janela_vcmi()
        _tit['v'] = T._x('xdotool', 'getwindowname', js[0]).strip()[:120] if js else ''
    return 'heroes://', _tit['v'] or ('VCMI' if tem_dados() else 'faltam os dados do jogo')


def tem_dados():
    d = os.path.join(DADOS, 'Data')
    try:
        return any(f.lower() == 'h3bitmap.lod' for f in os.listdir(d))
    except OSError:
        return False


T.define_tamanho = define_tamanho
T.encaixa_navegador = encaixa_navegador
T.janelas_navegador = janela_vcmi
T.pagina_atual = pagina_atual
T.navega = lambda texto: None
T.define_ua = lambda modo: None

# ---------------------------------------------------------------- entrada do jogo
EVENTOS = collections.deque(maxlen=200)   # (monotônico, comando em pixels da tela virtual): para os testes
EV_N = [0]


class InjetorHeroes(T.Injetor):
    @staticmethod
    def _xy(p):
        x = int(int(p[0]) * SW / max(1, T.W))
        y = int(int(p[1]) * SH / max(1, T.H))
        return str(max(0, min(SW - 1, x))), str(max(0, min(SH - 1, y)))

    def lote(self, linhas):
        resp, xdo = [], []
        for ln in linhas:
            if not ln:
                continue
            cmd, _, resto = ln.partition(' ')
            p = resto.split()
            try:
                if cmd in ('t', 'r', 'b', 'B', 'd', 'm', 'u'):
                    x, y = self._xy(p)
                    xdo += ['mousemove', x, y]
                    xdo += {'t': ['click', '1'], 'r': ['click', '3'], 'b': ['mousedown', '3'], 'B': ['mouseup', '3'],
                            'd': ['mousedown', '1'], 'm': [], 'u': ['mouseup', '1']}[cmd]
                    if cmd != 'm':
                        EV_N[0] += 1
                        EVENTOS.append((time.monotonic(), f'{cmd} {x} {y}'))
                elif cmd == 'w':   # roda: zoom do mapa de aventura (e rolagem das listas)
                    dy = int(p[1])
                    if len(p) >= 4:
                        xdo += ['mousemove'] + list(self._xy(p[2:4]))
                    if dy:
                        xdo += ['click', '--repeat', str(min(abs(dy), 20)), '--delay', '15', '5' if dy > 0 else '4']
                        EV_N[0] += 1
                        EVENTOS.append((time.monotonic(), f'w {dy}'))
                elif cmd == 'k':
                    if T.RE_TECLA.match(resto):
                        xdo += ['key', '--clearmodifiers', resto]
                        EV_N[0] += 1
                        EVENTOS.append((time.monotonic(), f'k {resto}'))
                elif cmd == 's':
                    if resto:
                        xdo += ['type', '--delay', '12', '--', resto[:200]]
                elif cmd == 'i':
                    u, tit = pagina_atual()
                    resp.append(f'u {u}\t{tit}')
                    if not tem_dados():
                        resp.append('e Faltam os dados do jogo no servidor (veja o LEIA-ME do Brisa Heroes Remoto)')
                elif cmd == 'p':
                    resp.append(f'p {p[0]} {p[1]} {T.agora_us()}')
                elif cmd == 'c':
                    T.pede_chave()
                elif cmd == 'x':
                    T.inverte_marca()
                    resp.append(f'x {T.agora_us()} {int(T.MARCA["ligada"])}')
                elif cmd == 'q':
                    resp.append(f'q n={EV_N[0]} ult={EVENTOS[-1][1] if EVENTOS else "-"} fim={saidas_vcmi()}')
                elif cmd == 'Z':   # TESTE: simula crash do VCMI (SIGABRT; não conta como saída voluntária)
                    for p in _pid_vcmi():
                        try:
                            os.kill(int(p), signal.SIGABRT)
                        except OSError:
                            pass
                    resp.append('Z ok')
                elif cmd == 'R':   # estado do repouso (teste)
                    resp.append(f'R {"sim" if REPOUSO["em"] else "nao"}')
                elif cmd == 'H':
                    resp.append('H ' + ' '.join(str(b) for b in impressao()))
                elif cmd == 'D':
                    pid = (T._x('pgrep', '-o', '-x', 'vcmiclient') or '-').split()[0]
                    resp.append(f'D dados={"sim" if tem_dados() else "nao"} vcmi={"sim" if janela_vcmi() else "nao"} pid={pid} '
                                f'tela={SW}x{SH} escala={os.environ.get("HEROES_ESCALA", "?")} video={T.W}x{T.H} '
                                f'versao={VERSAO}')
                # n/v/a/f/A/T/E (navegador): ignorados
            except (ValueError, IndexError):
                resp.append(f'e comando inválido: {ln[:40]}')
        self._xdo(xdo)
        return resp


T.Injetor = InjetorHeroes
T.INJ = InjetorHeroes()

# ---------------------------------------------------------------- captura PNG (testes e prova)
_cap_trava = threading.Lock()


def captura_png():
    with _cap_trava:
        p = Gst.parse_launch(f'ximagesrc display-name={T.CFG["TELA_DISPLAY"]} use-damage=false show-pointer=true '
                             'num-buffers=1 ! videoconvert ! pngenc ! appsink name=s sync=false')
        p.set_state(Gst.State.PLAYING)
        s = p.get_by_name('s').emit('try-pull-sample', 5 * Gst.SECOND)
        dados = None
        if s:
            b = s.get_buffer()
            dados = b.extract_dup(0, b.get_size())
        p.set_state(Gst.State.NULL)
        return dados


def impressao():
    """Tela inteira reduzida a 40x24 (cinza): o teste compara antes/durante/depois de um gesto (janela de
    informação aberta = diferença grande; animação do mapa = diferença pequena)."""
    with _cap_trava:
        p = Gst.parse_launch(f'ximagesrc display-name={T.CFG["TELA_DISPLAY"]} use-damage=false show-pointer=false '
                             'num-buffers=1 ! videoconvert ! videoscale method=1 '
                             '! video/x-raw,format=GRAY8,width=40,height=24 ! appsink name=s sync=false')
        p.set_state(Gst.State.PLAYING)
        s = p.get_by_name('s').emit('try-pull-sample', 5 * Gst.SECOND)
        dados = b''
        if s:
            b = s.get_buffer()
            dados = b.extract_dup(0, b.get_size())[:960]
        p.set_state(Gst.State.NULL)
        return dados


# ---------------------------------------------------------------- repouso sem espectador (21/12)
# Sem tablet conectado o contêiner não deve gastar CPU (141% no menu, medido): depois de HEROES_OCIOSO_S sem espectador
# o pipeline é desligado (captura e x264 param) e o VCMI recebe SIGSTOP (congela no ponto em que está, inclusive no
# meio do turno da IA). O espectador novo acorda tudo (SIGCONT + pipeline novo) antes do 1º quadro: é a mesma partida.
OCIOSO_S = float(os.environ.get('HEROES_OCIOSO_S', '60'))
REPOUSO = {'em': False, 'desde': time.monotonic()}
_rep_trava = threading.Lock()


def saidas_vcmi():
    """Quantas vezes o jogador saiu do VCMI por dentro do jogo (sessao-heroes.sh grava /tmp/heroes-fim)."""
    try:
        with open('/tmp/heroes-fim') as f:
            return int(f.read().strip() or 0)
    except (OSError, ValueError):
        return 0


def _pid_vcmi():
    return [p for p in T._x('pgrep', '-x', 'vcmiclient').split() if p.isdigit()]


def acorda_jogo():
    with _rep_trava:
        REPOUSO['desde'] = time.monotonic()
        if not REPOUSO['em']:
            return
        for p in _pid_vcmi():
            try:
                os.kill(int(p), signal.SIGCONT)
            except OSError:
                pass
        with T.TAM_TRAVA:   # pipeline novo (sequência H.264 nova, relógio limpo) em vez de retomar o pausado
            if T.PIPE is not None:
                T.PIPE.set_state(Gst.State.NULL)
            T.monta_pipeline()
        REPOUSO['em'] = False
        log('repouso: espectador chegou, jogo e captura retomados')


def vigia_repouso():
    while OCIOSO_S > 0:
        time.sleep(5)
        with _rep_trava:
            if T.ESPECT['btl'] is not None:
                REPOUSO['desde'] = time.monotonic()
                continue
            if REPOUSO['em'] or time.monotonic() - REPOUSO['desde'] < OCIOSO_S:
                continue
            pids = _pid_vcmi()
            if not pids:
                continue   # VCMI ainda subindo (ou reiniciando): espera
            if T.PIPE is not None:
                T.PIPE.set_state(Gst.State.NULL)   # captura e x264 desligados
            for p in pids:
                try:
                    os.kill(int(p), signal.SIGSTOP)
                except OSError:
                    pass
            REPOUSO['em'] = True
            log(f'repouso: {OCIOSO_S:.0f} s sem espectador, jogo congelado e captura pausada')


_fluxo_original = T.Tratador._fluxo


def _fluxo(self, formato):
    acorda_jogo()
    _fluxo_original(self, formato)


T.Tratador._fluxo = _fluxo

_GET_original = T.Tratador.do_GET


def do_GET(self):
    rota = T.urllib.parse.urlsplit(self.path).path
    if rota == T.PREF + '/captura':
        if not self._autoriza():
            return
        png = captura_png()
        if not png:
            self._texto(503, 'sem captura\n')
            return
        self.send_response(200)
        self.send_header('Content-Type', 'image/png')
        self.send_header('Content-Length', str(len(png)))
        self.send_header('Cache-Control', 'no-store')
        self.end_headers()
        self.wfile.write(png)
        return
    _GET_original(self)


T.Tratador.do_GET = do_GET
T.Tratador.server_version = f'brisa-heroes/{VERSAO}'

if __name__ == '__main__':
    log(f'brisa-heroes-servidor {VERSAO}: tela do jogo {SW}x{SH}, escala {os.environ.get("HEROES_ESCALA", "?")}%, '
        f'redução método {REDUZ}, dados {"ok" if tem_dados() else "AUSENTES"}')
    threading.Thread(target=vigia_repouso, daemon=True).start()
    T.main()
