/*
 * heroes-remoto — "Brisa Heroes Remoto" (0.1, 21/12/2026): o Heroes III (VCMI) roda inteiro no servidor de casa; o
 * tablet só mostra o vídeo (H.264 pelo VPU, protocolo BTL1 da Tela Remota) e devolve os toques.
 *
 * Reaproveita do cliente da Tela Remota (projetos/brisa-tela/cliente): rede.c (BTL1 + canal de comandos),
 * decod-vpu.c / decod-lavc.c, desenho-gl.c (GLES2) e audio.c (Opus → ALSA). Este arquivo é só a "cara" do jogo:
 *   - tela cheia, sem barra; um botão pequeno (≡) no canto abre o menu: Esc, Enter, zoom do mapa −/+, Sair;
 *   - tocar = clique; SEGURAR (0,5 s) = botão direito apertado até soltar (no Heroes a janela de informação só fica
 *     aberta com o botão apertado); ARRASTAR = botão esquerdo arrastando (o servidor liga adventure.leftButtonDrag:
 *     rola o mapa; nas outras telas move barras e controles);
 *   - "Conectando…" e erros claros numa janela por cima do vídeo; a partida continua no servidor se o Wi-Fi cair, e
 *     o app reconecta sozinho na mesma partida (o servidor nunca reinicia o jogo por troca de espectador).
 * Configuração: /mnt/sd/heroes.conf (servidor=http://<servidor>:8098/heroes  token=...), permissão 600.
 * Estado para o teste automático: /tmp/heroes-remoto-estado (uma linha chave=valor, regravada a cada segundo).
 * Diagnóstico: /tmp/heroes-remoto.log. HEROES_MEDE=1: mede toque→imagem com a MARCA do servidor (comando "x").
 */
#define _GNU_SOURCE
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <X11/keysym.h>
#include <X11/Xutil.h>
#include <cairo/cairo-xlib.h>
#include <pthread.h>
#include <signal.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <math.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>
#include "estacao.h"
#include "decod.h"
#include "desenho-gl.h"
#include "audio.h"
#include "rede.h"

#define VERSAO "0.2"
#define ALCA 44            /* botão do menu (canto superior esquerdo), área de toque 52 */
#define SEGURA_MS 500      /* segurar parado = botão direito */
#define LIMIAR 12          /* px até virar arrasto */
#define REPIQUE 70000      /* µs: soltar e apertar de novo em menos disso = o mesmo gesto (o touch repica) */

static Display *d; static Window win, vwin, hwin, swin, mwin; static int W = 800, H = 480, scr;
static cairo_surface_t *hsup, *ssup, *msup; static cairo_t *hcr, *scr_c, *mcr;
static Servidor srv; static Decod *dec, *dec_sw, *dec_velho; static int sem_gl, usa_vpu;
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t cond_vis = PTHREAD_COND_INITIALIZER;
static Quadro pendente; static int tem_pendente, pipe_acorda[2], visivel = 1, saindo;
static char estado[240] = "Conectando ao servidor…", titulo[160], info_audio[32] = "", erro_srv[200];
static int64_t offset_us; static double lat_ms, rtt_ms, kbps, qps, marca_ms; static int conectado, recusado;
static long quadros_total, quadros_vistos; static Mapa mapa;
static int fluxo_fd = -1, pedido_w, pedido_h, conectado_w, conectado_h;
static long n_toque, n_segura, n_arrasto, n_reconexoes; static int menu_aberto;
static long fim_base = -1; static int fim_jogo;   /* saídas voluntárias do VCMI (servidor, "q ... fim=N") */
static char srv_q[160];   /* última resposta "q" do servidor (eventos injetados) */

static int le_conf(void) {
    const char *arq = getenv("HEROES_CONF") ? getenv("HEROES_CONF") : "/mnt/sd/heroes.conf";
    FILE *f = fopen(arq, "r"); if (!f) return -1;
    char l[600], url_s[400] = "";
    while (fgets(l, sizeof l, f)) {
        l[strcspn(l, "\r\n")] = 0;
        if (!strncmp(l, "servidor=", 9)) snprintf(url_s, sizeof url_s, "%s", l + 9);
        else if (!strncmp(l, "token=", 6)) snprintf(srv.token, sizeof srv.token, "%s", l + 6);
    }
    fclose(f); memset(l, 0, sizeof l);
    return url_s[0] && srv.token[0] ? rede_le_url(url_s, &srv) : -1;
}
static void acorda(void) { char c = 1; if (write(pipe_acorda[1], &c, 1) < 0) { /* pipe cheio: já vai acordar */ } }

static void resposta(const char *l) {
    pthread_mutex_lock(&trava);
    if (l[0] == 'p') {
        long long id, tc, ts;
        if (sscanf(l, "p %lld %lld %lld", &id, &tc, &ts) == 3) {
            int64_t ag = agora_us(); double r = (ag - tc) / 1000.0;
            rtt_ms = rtt_ms ? rtt_ms * 0.7 + r * 0.3 : r;
            if (r < rtt_ms * 1.5 || !offset_us) offset_us = ts - (tc + ag) / 2;
        }
    } else if (l[0] == 'u' && l[1] == ' ') {
        const char *tab = strchr(l + 2, '\t'); if (tab) snprintf(titulo, sizeof titulo, "%s", tab + 1);
        erro_srv[0] = 0;   /* o "e Faltam..." do servidor vem logo depois do "u", na mesma resposta */
    } else if (l[0] == 'e' && !strncmp(l, "e Faltam", 8)) snprintf(erro_srv, sizeof erro_srv, "%s", l + 2);   /* os outros "e" (rede) são tratados pelo fluxo */
    else if (l[0] == 'q' && l[1] == ' ') {
        snprintf(srv_q, sizeof srv_q, "%s", l + 2);
        /* 0.2 (pedido do Alan, 21/12): "Sair" por dentro do jogo fecha o app. O servidor conta as saídas voluntárias do VCMI
           (código 0; crash não conta) em "fim=N"; a 1ª resposta é a base, e qualquer mudança depois dela = o jogador saiu. */
        const char *f = strstr(l, " fim=");
        if (f) { long n = strtol(f + 5, NULL, 10); if (fim_base < 0 || n < fim_base) fim_base = n; else if (n > fim_base) fim_jogo = 1; }   /* n < base: contêiner reiniciou (contador zerado) */
    }
    pthread_mutex_unlock(&trava);
    if (l[0] == 'e') acorda();
}

/* ---------------------------------------------------------------- fluxo (igual ao da Tela Remota) */
static int64_t marca_env; static int marca_estado = -1, mede_marca, falhas_vpu, n_info_total;
static void confere_marca(const Quadro *q) {
    if (q->fmt != QF_I420 && q->fmt != QF_NV12) return;
    int y = q->p[0][12 * q->passo[0] + 12], ref = q->p[0][40 * q->passo[0] + 12];
    int e = y < 40 && ref - y > 50;
    if (marca_env && marca_estado >= 0 && e != marca_estado) { marca_ms = (agora_us() - marca_env) / 1000.0; marca_env = 0; }
    marca_estado = e;
}
static void publica(Decod *de) {
    Quadro q;
    while (de->pega(de, &q)) {
        falhas_vpu = 0;
        if (mede_marca) confere_marca(&q);
        pthread_mutex_lock(&trava);
        if (de != dec) { pthread_mutex_unlock(&trava); de->solta(de, &q); continue; }
        if (tem_pendente) pendente.de->solta(pendente.de, &pendente);
        pendente = q; tem_pendente = 1; quadros_total++;
        pthread_mutex_unlock(&trava);
        acorda();
    }
}
static void troca_dec(Decod *novo) {
    pthread_mutex_lock(&trava);
    if (tem_pendente) { pendente.de->solta(pendente.de, &pendente); tem_pendente = 0; }
    dec_velho = dec; dec = novo;
    pthread_mutex_unlock(&trava);
}
static void troca_vpu(const char *motivo) {
    Decod *n = decod_vpu_abre();
    if (n) n->ao_quadro = publica;
    registra("decodificador: recriando o VPU (%s)%s", motivo, n ? "" : " — falhou");
    if (n) troca_dec(n);
}
static void *fluxo(void *u) {
    (void)u; uint8_t *buf = NULL; size_t cap = 0; mede_marca = getenv("HEROES_MEDE") != NULL;
    while (!saindo) {
        pthread_mutex_lock(&trava);
        while (!visivel && !saindo) pthread_cond_wait(&cond_vis, &trava);   /* escondido: sem rede, sem CPU (o jogo segue no servidor) */
        int qw = pedido_w, qh = pedido_h;
        pthread_mutex_unlock(&trava);
        if (saindo) break;
        int fd = fluxo_abre(&srv, qw, qh);
        if (fd < 0) {
            pthread_mutex_lock(&trava);
            recusado = fd == -2;
            if (recusado) snprintf(estado, sizeof estado, "O servidor recusou o token (confira /mnt/sd/heroes.conf)");
            else snprintf(estado, sizeof estado, "Servidor do Heroes fora do ar (%s:%d) — tentando de novo…", srv.host, srv.porta);
            conectado = 0; pthread_mutex_unlock(&trava); acorda();
            sleep(fd == -2 ? 10 : 3);
            continue;
        }
        pthread_mutex_lock(&trava); fluxo_fd = fd; conectado_w = qw; conectado_h = qh; recusado = 0; pthread_mutex_unlock(&trava);
        registra("fluxo: conectado, pedido %dx%d", qw, qh);
        int64_t t_con = agora_us(), t_janela = agora_us();
        Cabec c; long bytes = 0; double dec_ms = 0; int rapido = 0, chave_ok = 0, n_estat = 0;
        while (!saindo && visivel && fluxo_le(fd, &c, &buf, &cap) == 0) {
            bytes += c.n + 16;
            if (c.tipo == 'I') {
                char *a = strstr((char *)buf, "audio="); char ad[32] = "nenhum"; if (a) sscanf(a + 6, "%31s", ad);
                if (strcmp(ad, info_audio)) { audio_para(); snprintf(info_audio, sizeof info_audio, "%s", ad); audio_inicia(ad); }
                pthread_mutex_lock(&trava); conectado = 1; snprintf(estado, sizeof estado, "Esperando a imagem…"); pthread_mutex_unlock(&trava);
                cmd_poe("i"); acorda();
                if (usa_vpu && n_info_total++ > 0) troca_vpu("sequência nova do servidor");
                chave_ok = 0;
            } else if (c.tipo == 'V') {
                if (!chave_ok && !(c.flags & 1)) continue;
                chave_ok = 1;
                int64_t t0 = agora_us();
                int re = dec->envia(dec, buf, c.n, c.ts_us, c.flags & 1);
                if (re == -2 && usa_vpu) {
                    if (dec_sw) { registra("decodificador: VPU parou, usando o software nesta sessão"); troca_dec(dec_sw); dec_sw = NULL; usa_vpu = 0; }
                    rapido = 0; dec_ms = 0;
                }
                if (re < 0) { chave_ok = 0; cmd_poe("c"); continue; }
                if (!dec->ao_quadro) publica(dec);
                double dt = (agora_us() - t0) / 1000.0; dec_ms = dec_ms ? dec_ms * 0.9 + dt * 0.1 : dt;
                if (dec->rapido && !rapido && dec_ms > 50) { dec->rapido(dec, 1); rapido = 1; }
                else if (dec->rapido && rapido && dec_ms < 25) { dec->rapido(dec, 0); rapido = 0; }
            } else if (c.tipo == 'A') audio_poe(buf, c.n);
            int64_t ag = agora_us();
            if (ag - t_janela >= 1000000) {
                double s = (ag - t_janela) / 1e6;
                pthread_mutex_lock(&trava); kbps = bytes * 8 / s / 1000; qps = quadros_total / s; quadros_total = 0; pthread_mutex_unlock(&trava);
                if (++n_estat % 10 == 0) registra("estat: %.1f qps, %.0f kbit/s, decodificar %.1f ms (%s)", qps, kbps, dec_ms, dec->nome);
                bytes = 0; t_janela = ag;
                if (mede_marca && !marca_env) { marca_env = agora_us(); cmd_poe("x"); }
                acorda();
            }
        }
        pthread_mutex_lock(&trava); fluxo_fd = -1; pthread_mutex_unlock(&trava);
        close(fd);
        registra("fluxo: fechado depois de %.0f s", (agora_us() - t_con) / 1e6);
        pthread_mutex_lock(&trava); conectado = 0; n_reconexoes++;
        if (!saindo && visivel) snprintf(estado, sizeof estado, "Conexão caiu — reconectando (a partida continua no servidor)…");
        pthread_mutex_unlock(&trava);
        acorda();
        if (!saindo && visivel) sleep(1);
    }
    free(buf);
    return NULL;
}

/* ---------------------------------------------------------------- desenho (cairo) das janelas pequenas */
static int st_visivel = 1, st_w = 520, st_h = 170;   /* st_w/st_h: ajustados no desenho (F6b) */
static void desenha_alca(void) {
    tema_carrega();
    cairo_push_group(hcr);
    est_cor(hcr, "#000000", 1); cairo_paint(hcr);
    est_cor(hcr, "#2b3a4a", 1); est_ret(hcr, 2, 2, ALCA - 4, ALCA - 4, 9); cairo_fill(hcr);
    est_cor(hcr, "#e8eef5", 1);
    for (int i = 0; i < 3; i++) { est_ret(hcr, 11, 13 + i * 8, ALCA - 22, 3, 1.5); cairo_fill(hcr); }
    cairo_pop_group_to_source(hcr); cairo_paint(hcr); cairo_surface_flush(hsup);
}
/* F6b (24/12): janelas de estado e menu que cabem na tela (retrato 480: eram 520 e 560 de largura) e crescem com o
   texto: o estado quebra em até 4 linhas, a linha de números do menu em até 2. A altura certa sai do desenho; mudou →
   a janela X é redimensionada e recentrada (só quando muda: raro). Prévia sem X: HEROES_REMOTO_PNG. */
static const char *previa_dec;      /* prévia: nome do decodificador */
static void janela_ajusta(Window w, cairo_surface_t *s, int *ww, int *hh, int nw, int nh) {
    if (nw == *ww && nh == *hh) return;
    *ww = nw; *hh = nh;
    if (d && w) { XMoveResizeWindow(d, w, (W - nw) / 2, (H - nh) / 2, nw, nh); cairo_xlib_surface_set_size(s, nw, nh); }
}
static int st_larg(void) { return W - 24 < 520 ? W - 24 : 520; }
static int mw_larg(void) { return W - 24 < 560 ? W - 24 : 560; }
static void desenha_status(void) {
    tema_carrega(); zonas_limpa();
    pthread_mutex_lock(&trava);
    char e[240]; snprintf(e, sizeof e, "%s", erro_srv[0] ? erro_srv : estado);
    int ruim = recusado || erro_srv[0] || strstr(estado, "fora do ar");
    pthread_mutex_unlock(&trava);
    {   /* tamanho: 170 de altura enquanto o texto cabe em 1 linha (o desenho de antes) */
        char L[4][160]; int nw = st_larg(), n = est_quebra(scr_c, e, nw - 40, 14, 0, L, 4);
        double fim = 70 + (n - 1) * est_entrelinha(14) + 0.25 * 14 * EST_FONTE + 10;
        int nh = 170; if (nh - 66 < fim) nh = (int)ceil(fim) + 66;
        janela_ajusta(swin, ssup, &st_w, &st_h, nw, nh);
    }
    cairo_push_group(scr_c);
    est_cor(scr_c, "#000000", 1); cairo_paint(scr_c);
    est_cartao(scr_c, 0, 0, st_w, st_h, 0);
    est_cor(scr_c, T.texto, 1); est_texto(scr_c, "Heroes Remoto", 20, 34, 18, 1, 0, st_w - 40);
    est_cor(scr_c, ruim ? T.perigo : T.texto2, 1); est_texto_caixa(scr_c, e, 20, 70 - 0.95 * 14 * EST_FONTE, st_w - 40, 14, 0, 4, 0);
    est_botao(scr_c, st_w - 140, st_h - 66, 120, 50, "Sair", T.perigo, 16);
    cairo_pop_group_to_source(scr_c); cairo_paint(scr_c); cairo_surface_flush(ssup);
}
static int mw_w = 560, mw_h = 330;
enum { M_VOLTA = 1, M_ESC, M_ENTER, M_ZMENOS, M_ZMAIS, M_SAIR, M_ESPACO };
static struct { double x, y, w, h; } mz[8];
static void desenha_menu(void) {
    tema_carrega();
    char st[200];
    pthread_mutex_lock(&trava);
    snprintf(st, sizeof st, "%s · %.0f ms · RTT %.0f ms · %.0f q/s · %.0f kbit/s · %s", conectado ? "conectado" : "sem conexão",
             lat_ms, rtt_ms, qps, kbps, dec ? dec->nome : previa_dec ? previa_dec : "-");
    pthread_mutex_unlock(&trava);
    char L[2][160]; int nw = mw_larg(), n = est_quebra(mcr, st, nw - 48, 12, 0, L, 2);
    double extra = (n - 1) * est_entrelinha(12);
    janela_ajusta(mwin, msup, &mw_w, &mw_h, nw, 330 + (int)ceil(extra));
    cairo_push_group(mcr);
    est_fundo(mcr, mw_w, mw_h);
    est_cartao(mcr, 6, 6, mw_w - 12, mw_h - 12, 0);
    est_cor(mcr, T.texto, 1); est_texto(mcr, "Heroes Remoto", 24, 40, 18, 1, 0, mw_w - 48);
    est_cor(mcr, T.texto2, 1); est_texto_caixa(mcr, st, 24, 66 - 0.95 * 12 * EST_FONTE, mw_w - 48, 12, 0, 2, 0);
    static const char *ROT[8] = {"", "Voltar ao jogo", "Esc", "Enter", "Zoom −", "Zoom +", "Sair", "Espaço"};
    double bx = 24, by = 90 + extra, bw = (mw_w - 48 - 24) / 3, bh = 64;
    int ordem[7] = {M_ESC, M_ENTER, M_ESPACO, M_ZMENOS, M_ZMAIS, M_SAIR, M_VOLTA};
    for (int i = 0; i < 6; i++) {
        int k = ordem[i]; double x = bx + (i % 3) * (bw + 12), y = by + (i / 3) * (bh + 12);
        est_botao(mcr, x, y, bw, bh, ROT[k], k == M_SAIR ? T.perigo : "#5b7894", 17);
        mz[k].x = x; mz[k].y = y; mz[k].w = bw; mz[k].h = bh;
    }
    double y = by + 2 * (bh + 12);
    est_botao(mcr, bx, y, mw_w - 48, bh, ROT[M_VOLTA], T.destaque, 18);
    mz[M_VOLTA].x = bx; mz[M_VOLTA].y = y; mz[M_VOLTA].w = mw_w - 48; mz[M_VOLTA].h = bh;
    cairo_pop_group_to_source(mcr); cairo_paint(mcr); cairo_surface_flush(msup);
}
static int menu_zona(int x, int y) {
    for (int k = 1; k < 8; k++) if (mz[k].w > 0 && x >= mz[k].x - 6 && x < mz[k].x + mz[k].w + 6 && y >= mz[k].y - 6 && y < mz[k].y + mz[k].h + 6) return k;
    return 0;
}

/* ---------------------------------------------------------------- vídeo */
static void mostra_quadro(void) {
    char lixo[64]; while (read(pipe_acorda[0], lixo, sizeof lixo) > 0) {}
    Quadro q; int tem = 0;
    pthread_mutex_lock(&trava);
    if (tem_pendente) { q = pendente; tem_pendente = 0; tem = 1; }
    pthread_mutex_unlock(&trava);
    if (!tem) return;
    if (!sem_gl) gl_quadro(&q);
    int64_t lat = agora_us() + offset_us - q.ts_us;
    q.de->solta(q.de, &q);
    if (!sem_gl) gl_desenha(W, H, &mapa);
    quadros_vistos++;
    pthread_mutex_lock(&trava);
    Decod *v = dec_velho; if (v && !(tem_pendente && pendente.de == v)) dec_velho = NULL; else v = NULL;
    pthread_mutex_unlock(&trava);
    if (v) v->fecha(v);
    double l = lat / 1000.0; if (l > 0 && l < 10000) lat_ms = lat_ms ? lat_ms * 0.9 + l * 0.1 : l;
}
static int remoto(int x, int y, int *rx, int *ry) {
    if (mapa.qw <= 0 || mapa.dw <= 0) return 0;
    *rx = (int)((x - mapa.ox) * mapa.qw / mapa.dw); *ry = (int)((y - mapa.oy) * mapa.qh / mapa.dh);
    if (*rx < 0) *rx = 0;
    if (*ry < 0) *ry = 0;
    if (*rx >= mapa.qw) *rx = mapa.qw - 1;
    if (*ry >= mapa.qh) *ry = mapa.qh - 1;
    return 1;
}
static void tamanho_pedido(void) {   /* 5:3 (a tela do jogo no servidor), o maior que cabe na janela */
    int w = W, h = w * 3 / 5;
    if (h > H) { h = H; w = h * 5 / 3; }
    w &= ~1; h &= ~1;
    pthread_mutex_lock(&trava);
    int muda = w != pedido_w || h != pedido_h;
    pedido_w = w; pedido_h = h;
    if (muda && fluxo_fd >= 0 && (w != conectado_w || h != conectado_h)) shutdown(fluxo_fd, SHUT_RDWR);
    pthread_mutex_unlock(&trava);
    if (muda) registra("tamanho pedido: %dx%d (janela %dx%d)", w, h, W, H);
}
static void avisa_standby(void) {
    FILE *f = fopen("/tmp/standby-tela.pid", "r"); int pid = 0;
    if (f) { if (fscanf(f, "%d", &pid) != 1) pid = 0; fclose(f); }
    if (pid > 1) kill(pid, SIGUSR1);
}
static void grava_estado(void) {   /* para o teste automático (heroes-remoto-teste) */
    FILE *f = fopen("/tmp/heroes-remoto-estado.novo", "w"); if (!f) return;
    pthread_mutex_lock(&trava);
    fprintf(f, "versao=%s conectado=%d quadros=%ld qps=%.1f kbps=%.0f lat_ms=%.0f rtt_ms=%.0f marca_ms=%.0f dec=%s "
               "toques=%ld segura=%ld arrastos=%ld reconexoes=%ld video=%dx%d janela=%dx%d menu=%d srv_q=%s estado=%s\n",
            VERSAO, conectado, quadros_vistos, qps, kbps, lat_ms, rtt_ms, marca_ms, dec ? (usa_vpu ? "vpu" : "software") : "-",
            n_toque, n_segura, n_arrasto, n_reconexoes, conectado_w, conectado_h, W, H, menu_aberto, srv_q[0] ? srv_q : "-",
            erro_srv[0] ? "erro-servidor" : recusado ? "token-recusado" : conectado ? "ok"
            : strstr(estado, "fora do ar") ? "sem-conexao" : "conectando");   /* sem-conexao = o aviso já está na tela */
    pthread_mutex_unlock(&trava);
    fclose(f); rename("/tmp/heroes-remoto-estado.novo", "/tmp/heroes-remoto-estado");
}
static void abre_menu(int abrir) {
    menu_aberto = abrir;
    if (abrir) { XMoveWindow(d, mwin, (W - mw_w) / 2, (H - mw_h) / 2); XMapRaised(d, mwin); desenha_menu(); }
    else { XUnmapWindow(d, mwin); if (!sem_gl) gl_desenha(W, H, &mapa); }
}
static volatile sig_atomic_t pediu_sair;
static void ao_sinal(int s) { (void)s; pediu_sair = 1; }

int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "--versao")) { printf("heroes-remoto %s\n", VERSAO); return 0; }
    signal(SIGPIPE, SIG_IGN);
    EST_TEXTO_RESPONSIVO = 1;   /* F6b (24/12): rótulos com limite abreviam / "…" em vez de encolher sem fim */
    if (getenv("HEROES_REMOTO_PNG")) {   /* prévia sem X, rede nem GL (F6b): HEROES_REMOTO_TELA = config | conectando | erro | menu */
        tema_carrega(); const char *tl = getenv("HEROES_REMOTO_TELA") ? getenv("HEROES_REMOTO_TELA") : "config";
        if (getenv("HEROES_REMOTO_W")) W = atoi(getenv("HEROES_REMOTO_W"));
        if (getenv("HEROES_REMOTO_H")) H = atoi(getenv("HEROES_REMOTO_H"));
        cairo_surface_t *tela = cairo_image_surface_create(CAIRO_FORMAT_RGB24, W, H); cairo_t *c = cairo_create(tela);
        cairo_set_source_rgb(c, 0, 0, 0); cairo_paint(c);
        int menu = !strcmp(tl, "menu");
        if (!strcmp(tl, "config")) snprintf(estado, sizeof estado, "Configure o servidor em /mnt/sd/heroes.conf (servidor= e token=)");
        else if (!strcmp(tl, "conectando")) snprintf(estado, sizeof estado, "Conexão caiu — reconectando (a partida continua no servidor)…");
        else if (!strcmp(tl, "erro")) snprintf(erro_srv, sizeof erro_srv, "O servidor recusou a conexão: o token do /mnt/sd/heroes.conf não confere com o do servidor (veja o LEIA-ME do Heroes Remoto)");
        if (menu) { conectado = 1; lat_ms = 38; rtt_ms = 12; qps = 30; kbps = 2480; previa_dec = "vpu (cedrus H.264)"; }
        cairo_t **pc = menu ? &mcr : &scr_c; *pc = c; ssup = msup = tela;
        for (int k = 0; k < 2; k++) {   /* 1ª passada: só mede (acerta largura/altura); 2ª: desenha no lugar */
            int ww = menu ? mw_w : st_w, hh = menu ? mw_h : st_h;
            /* sem clip: com ele o grupo do desenho nasce no recorte e o log das caixas sai fora do lugar (o fundo da tela é preto) */
            cairo_save(c); cairo_translate(c, (W - ww) / 2, (H - hh) / 2);
            if (k == 0) { cairo_push_group(c); if (menu) desenha_menu(); else desenha_status(); cairo_pattern_destroy(cairo_pop_group(c)); }
            else if (menu) desenha_menu(); else desenha_status();
            cairo_restore(c);
            if (k == 0 && est_tlog_ok > 0) { /* o log da medida não conta: refaz o arquivo */ fclose(est_tlog_f); est_tlog_f = fopen(getenv("EST_TEXTO_LOG"), "w"); }
        }
        cairo_surface_write_to_png(tela, getenv("HEROES_REMOTO_PNG")); return 0;
    }
    if (!(d = XOpenDisplay(NULL))) return 1;
    tema_carrega();
    if (est_ja_aberto(d, "heroes-remoto")) return 0;
    struct sigaction sa = {0}; sa.sa_handler = ao_sinal; sigaction(SIGTERM, &sa, NULL); sigaction(SIGINT, &sa, NULL);
    scr = DefaultScreen(d); W = DisplayWidth(d, scr); H = DisplayHeight(d, scr);
    st_w = st_larg(); mw_w = mw_larg();   /* F6b: cabe no retrato (480) */
    win = XCreateSimpleWindow(d, RootWindow(d, scr), 0, 0, W, H, 0, 0, BlackPixel(d, scr));
    est_janela_app(d, win, "Heroes Remoto", "heroes-remoto");
    /* tela cheia ANTES de mapear: a janela GL nasce do tamanho final (redimensionar janela GL arrisca a GPU, docs/30) */
    Atom st = XInternAtom(d, "_NET_WM_STATE", False), fs = XInternAtom(d, "_NET_WM_STATE_FULLSCREEN", False);
    XChangeProperty(d, win, st, XA_ATOM, 32, PropModeReplace, (unsigned char *)&fs, 1);
    XSelectInput(d, win, ExposureMask | StructureNotifyMask | KeyPressMask | VisibilityChangeMask);
    vwin = XCreateSimpleWindow(d, win, 0, 0, W, H, 0, 0, BlackPixel(d, scr));
    XSelectInput(d, vwin, ExposureMask | ButtonPressMask | ButtonReleaseMask | ButtonMotionMask);
    hwin = XCreateSimpleWindow(d, win, 0, 0, ALCA, ALCA, 0, 0, BlackPixel(d, scr));
    XSelectInput(d, hwin, ExposureMask | ButtonPressMask | ButtonReleaseMask);
    swin = XCreateSimpleWindow(d, win, (W - st_w) / 2, (H - st_h) / 2, st_w, st_h, 0, 0, BlackPixel(d, scr));
    XSelectInput(d, swin, ExposureMask | ButtonPressMask | ButtonReleaseMask);
    mwin = XCreateSimpleWindow(d, win, (W - mw_w) / 2, (H - mw_h) / 2, mw_w, mw_h, 0, 0, BlackPixel(d, scr));
    XSelectInput(d, mwin, ExposureMask | ButtonPressMask | ButtonReleaseMask);
    XMapWindow(d, vwin); XMapRaised(d, hwin); XMapRaised(d, swin); XMapRaised(d, win); XSync(d, False);
    Visual *vis = DefaultVisual(d, scr);
    hsup = cairo_xlib_surface_create(d, hwin, vis, ALCA, ALCA); hcr = cairo_create(hsup);
    ssup = cairo_xlib_surface_create(d, swin, vis, st_w, st_h); scr_c = cairo_create(ssup);
    msup = cairo_xlib_surface_create(d, mwin, vis, mw_w, mw_h); mcr = cairo_create(msup);
    sem_gl = gl_inicia(d, vwin) != 0;
    if (pipe2(pipe_acorda, O_NONBLOCK | O_CLOEXEC)) return 1;
    if ((dec = decod_vpu_abre())) { dec->ao_quadro = publica; dec_sw = decod_lavc_abre(); usa_vpu = 1; } else dec = decod_lavc_abre();
    registra("heroes-remoto %s: decodificador %s", VERSAO, dec ? dec->nome : "nenhum");
    if (!dec) { fprintf(stderr, "heroes-remoto: sem decodificador H.264\n"); return 1; }
    int configurado = le_conf() == 0, inicia = 0;
    pthread_t tf = 0;
    if (!configurado) snprintf(estado, sizeof estado, "Configure o servidor em /mnt/sd/heroes.conf (servidor= e token=)");
    else if (sem_gl) snprintf(estado, sizeof estado, "Sem OpenGL ES: não dá para mostrar o vídeo");
    else { cmd_inicia(&srv, resposta); inicia = 1; snprintf(estado, sizeof estado, "Conectando a %s…", srv.host); }
    int64_t t_inicio = agora_us() + 300000;   /* o tamanho da janela assenta (WM) antes de pedir o vídeo */
    desenha_alca(); desenha_status();

    int dedo = 0, px = 0, py = 0, arrasta = 0, longo = 0, alvo = -1, ux = 0, uy = 0;
    int64_t t_aperta = 0, t_solta = 0, t_move = 0; int pend = 0, pend_x = 0, pend_y = 0; int64_t pend_prazo = 0;   /* pend: 't' | 'u' | 'B' */
    int mov_pend = 0, mx_ = 0, my_ = 0;
    time_t ult_seg = 0, ult_standby = 0; int64_t ult_ping = 0;
    for (;;) {
        while (!XPending(d)) {
            if (pediu_sair) goto fim;
            pthread_mutex_lock(&trava); int fj = fim_jogo; pthread_mutex_unlock(&trava);
            if (fj) { registra("o jogo foi fechado por dentro (Sair no Heroes): fechando o app"); goto fim; }
            int64_t ag = agora_us();
            if (inicia && ag >= t_inicio) { tamanho_pedido(); if (!tf) pthread_create(&tf, NULL, fluxo, NULL); t_inicio = INT64_MAX; }
            if (pend && ag >= pend_prazo) {   /* o gesto terminou de verdade (sem repique) */
                if (pend == 't') { cmd_poe("t %d %d", pend_x, pend_y); n_toque++; }
                else if (pend == 'u') cmd_poe("u %d %d", pend_x, pend_y);
                else if (pend == 'B') cmd_poe("B %d %d", pend_x, pend_y);
                pend = 0;
            }
            if (dedo && !arrasta && !longo && ag - t_aperta >= SEGURA_MS * 1000LL) {   /* segurou parado: botão direito apertado */
                int rx, ry; longo = 1; n_segura++;
                if (remoto(px, py, &rx, &ry)) cmd_poe("b %d %d", rx, ry);
            }
            if (mov_pend && ag - t_move >= 33000) {   /* arrasto: no máximo ~30 movimentos por segundo na rede */
                int rx, ry; if (remoto(mx_, my_, &rx, &ry)) cmd_poe("m %d %d", rx, ry);
                mov_pend = 0; t_move = ag;
            }
            if (inicia && ag - ult_ping >= 2000000) { ult_ping = ag; cmd_poe("q"); }   /* o relógio (p) e o "i" o rede.c já manda */
            int64_t prazo = 1000000;
            if (pend && pend_prazo - ag < prazo) prazo = pend_prazo - ag;
            if (dedo && !arrasta && !longo) { int64_t r = t_aperta + SEGURA_MS * 1000LL - ag; if (r < prazo) prazo = r; }
            if (mov_pend) { int64_t r = t_move + 33000 - ag; if (r < prazo) prazo = r; }
            if (t_inicio != INT64_MAX && t_inicio - ag < prazo) prazo = t_inicio - ag;
            if (prazo < 1000) prazo = 1000;
            fd_set f; FD_ZERO(&f); FD_SET(ConnectionNumber(d), &f); FD_SET(pipe_acorda[0], &f);
            int mx = ConnectionNumber(d) > pipe_acorda[0] ? ConnectionNumber(d) : pipe_acorda[0];
            struct timeval tv = {prazo / 1000000, prazo % 1000000};
            if (select(mx + 1, &f, NULL, NULL, &tv) > 0 && FD_ISSET(pipe_acorda[0], &f)) mostra_quadro();
            /* janela de estado: some quando a imagem chega; volta se cair */
            pthread_mutex_lock(&trava); int quer = !conectado || erro_srv[0] || quadros_vistos == 0; pthread_mutex_unlock(&trava);
            if (quer != st_visivel) { st_visivel = quer; if (quer) { XMapRaised(d, swin); desenha_status(); } else XUnmapWindow(d, swin); }
            time_t agt = time(NULL);
            if (agt != ult_seg) {
                ult_seg = agt; grava_estado();
                if (st_visivel) desenha_status();
                if (menu_aberto) desenha_menu();
            }
            if (conectado && visivel && agt - ult_standby >= 20) { ult_standby = agt; avisa_standby(); }
        }
        XEvent e; XNextEvent(d, &e);
        if (est_pediu_fechar(&e)) break;
        if (e.type == Expose && e.xexpose.count == 0) {
            if (e.xany.window == hwin) desenha_alca();
            else if (e.xany.window == swin) desenha_status();
            else if (e.xany.window == mwin) desenha_menu();
            else if (e.xany.window == vwin && !sem_gl) gl_desenha(W, H, &mapa);
        } else if (e.type == ConfigureNotify && e.xany.window == win && (e.xconfigure.width != W || e.xconfigure.height != H)) {
            W = e.xconfigure.width; H = e.xconfigure.height;
            XMoveResizeWindow(d, vwin, 0, 0, W, H); XMoveWindow(d, swin, (W - st_w) / 2, (H - st_h) / 2);
            if (menu_aberto) XMoveWindow(d, mwin, (W - mw_w) / 2, (H - mw_h) / 2);
            if (st_visivel) desenha_status();   /* F6b: girou → a largura das janelas acompanha (janela_ajusta) */
            if (menu_aberto) desenha_menu();
            if (t_inicio == INT64_MAX) tamanho_pedido();
            if (!sem_gl) gl_desenha(W, H, &mapa);
        } else if (e.type == VisibilityNotify && e.xany.window == win) {
            pthread_mutex_lock(&trava); visivel = e.xvisibility.state != VisibilityFullyObscured; pthread_cond_signal(&cond_vis); pthread_mutex_unlock(&trava);
        } else if (e.type == KeyPress) {   /* teclado físico/virtual: repassa (Esc, Enter, letras de atalho do Heroes) */
            char b[16]; KeySym ks = 0; XLookupString(&e.xkey, b, sizeof b, &ks, NULL);
            const char *nome = XKeysymToString(ks);
            if (nome && !(ks >= XK_Shift_L && ks <= XK_Hyper_R)) cmd_poe("k %s%s", e.xkey.state & ControlMask ? "ctrl+" : "", nome);
        } else if (e.xany.window == vwin && e.type == ButtonPress && e.xbutton.button == 1) {
            int64_t ag = agora_us(); int x = e.xbutton.x, y = e.xbutton.y;
            if (pend && ag - t_solta < REPIQUE) {   /* repique do touch: continua o mesmo gesto */
                if (pend == 't') { /* toque: vale a posição do 1º aperto */ }
                pend = 0; dedo = 1; registra("toque: repique %lld ms", (long long)((ag - t_solta) / 1000));
                continue;
            }
            if (pend) { /* gesto anterior ainda pendente: manda já */
                if (pend == 't') { cmd_poe("t %d %d", pend_x, pend_y); n_toque++; } else if (pend == 'u') cmd_poe("u %d %d", pend_x, pend_y); else cmd_poe("B %d %d", pend_x, pend_y);
                pend = 0;
            }
            dedo = 1; px = ux = x; py = uy = y; arrasta = 0; longo = 0; t_aperta = ag;
        } else if (e.xany.window == vwin && e.type == MotionNotify) {
            while (XCheckTypedWindowEvent(d, vwin, MotionNotify, &e)) {}
            if (!dedo) continue;
            int x = e.xmotion.x, y = e.xmotion.y;
            if (!arrasta && !longo && (abs(x - px) > LIMIAR || abs(y - py) > LIMIAR)) {
                int rx, ry; arrasta = 1; n_arrasto++;
                if (remoto(px, py, &rx, &ry)) cmd_poe("d %d %d", rx, ry);
                t_move = 0;
            }
            if (arrasta) { mx_ = ux = x; my_ = uy = y; mov_pend = 1; }
        } else if (e.xany.window == vwin && e.type == ButtonRelease && e.xbutton.button == 1) {
            if (!dedo) continue;
            int64_t ag = agora_us(); dedo = 0; t_solta = ag; int rx, ry;
            if (arrasta) {
                if (mov_pend && remoto(mx_, my_, &rx, &ry)) cmd_poe("m %d %d", rx, ry);
                mov_pend = 0;
                if (remoto(ux, uy, &rx, &ry)) { pend = 'u'; pend_x = rx; pend_y = ry; }
            } else if (longo) {
                if (remoto(px, py, &rx, &ry)) { pend = 'B'; pend_x = rx; pend_y = ry; }
            } else if (remoto(px, py, &rx, &ry)) { pend = 't'; pend_x = rx; pend_y = ry; }   /* posição do APERTAR: o dedo deriva ao soltar */
            pend_prazo = ag + REPIQUE;
        } else if (e.xany.window == hwin && e.type == ButtonPress && e.xbutton.button == 1) {
            alvo = 1;
        } else if (e.xany.window == hwin && e.type == ButtonRelease && e.xbutton.button == 1) {
            if (alvo == 1) abre_menu(!menu_aberto);
            alvo = -1;
        } else if (e.xany.window == swin && e.type == ButtonPress && e.xbutton.button == 1) {
            alvo = (e.xbutton.x >= st_w - 150 && e.xbutton.y >= st_h - 76) ? 2 : -1;
        } else if (e.xany.window == swin && e.type == ButtonRelease && e.xbutton.button == 1) {
            if (alvo == 2 && e.xbutton.x >= st_w - 150 && e.xbutton.y >= st_h - 76) goto fim;
            alvo = -1;
        } else if (e.xany.window == mwin && e.type == ButtonPress && e.xbutton.button == 1) {
            alvo = 100 + menu_zona(e.xbutton.x, e.xbutton.y);
        } else if (e.xany.window == mwin && e.type == ButtonRelease && e.xbutton.button == 1) {
            int z = menu_zona(e.xbutton.x, e.xbutton.y);
            if (alvo == 100 + z) switch (z) {
                case M_VOLTA: abre_menu(0); break;
                case M_ESC: cmd_poe("k Escape"); abre_menu(0); break;
                case M_ENTER: cmd_poe("k Return"); abre_menu(0); break;
                case M_ESPACO: cmd_poe("k space"); abre_menu(0); break;
                case M_ZMENOS: { int rx, ry; if (remoto(W / 2, H / 2, &rx, &ry)) cmd_poe("w 0 1 %d %d", rx, ry); break; }
                case M_ZMAIS: { int rx, ry; if (remoto(W / 2, H / 2, &rx, &ry)) cmd_poe("w 0 -1 %d %d", rx, ry); break; }
                case M_SAIR: goto fim;
            }
            alvo = -1;
        }
    }
fim:
    registra("saindo");
    if (dedo && longo) cmd_poe("B %d %d", px, py);   /* nunca deixar o botão direito preso no servidor */
    pthread_mutex_lock(&trava); saindo = 1; pthread_cond_signal(&cond_vis); pthread_mutex_unlock(&trava);
    audio_para();
    if (configurado && !sem_gl) cmd_para();
    gl_fecha();   /* GPU: desmonta o GL antes de sair (docs/30) */
    memset(srv.token, 0, sizeof srv.token);
    unlink("/tmp/heroes-remoto-estado");
    (void)tf;
    return 0;
}
