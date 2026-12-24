/* heroes-remoto-toque.c — dedo(s) virtual(is) pelo uinput para o teste automático do Brisa Heroes Remoto (cópia do
 * imperios-toque do projeto brisa-imperios, src/toque-teste.c, com outro nome de dispositivo).
 * Mesma técnica do brisa-texto-teste: um touchscreen "imperios-teste-toque" com as faixas do silead; o X aplica a
 * calibração e a rotação dele, e nós usamos a inversa para acertar o pixel pedido.
 * Uso (DISPLAY=:0): heroes-remoto-toque < roteiro   — uma ordem por linha:
 *   toque X Y | segura X Y MS | arrasta X0 Y0 X1 Y1 MS | caixa X0 Y0 X1 Y1 MS | dois X0 Y0 X1 Y1 DX DY MS | pinca CX CY D0 D1 MS | espera MS
 *   cada linha é respondida com "ok" no stdout depois de feita (o roteiro pode ser um pipe interativo). */
#include <X11/Xlib.h>
#include <X11/extensions/XInput2.h>
#include <X11/extensions/XTest.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#define NOME_DEV "heroes-teste-toque"
static Display *d; static int W, H;
static int ui = -1, ax0, ax1 = 4095, ay0, ay1 = 4095, tid = 300;
static double C[6], Ci[6];

static void ms(int t) { struct timespec s = {t / 1000, (t % 1000) * 1000000L}; nanosleep(&s, NULL); }

static void le_faixas_silead(void)
{
    DIR *dir = opendir("/sys/class/input"); struct dirent *e; char p[300], nome[128];
    if (!dir) return;
    while ((e = readdir(dir))) {
        if (strncmp(e->d_name, "event", 5)) continue;
        snprintf(p, sizeof p, "/sys/class/input/%s/device/name", e->d_name);
        FILE *f = fopen(p, "r"); if (!f) continue;
        int eh = fgets(nome, sizeof nome, f) && strstr(nome, "silead"); fclose(f);
        if (!eh) continue;
        snprintf(p, sizeof p, "/dev/input/%s", e->d_name);
        int fd = open(p, O_RDONLY); if (fd < 0) break;
        struct input_absinfo ai;
        if (!ioctl(fd, EVIOCGABS(ABS_X), &ai) && ai.maximum > ai.minimum) { ax0 = ai.minimum; ax1 = ai.maximum; }
        if (!ioctl(fd, EVIOCGABS(ABS_Y), &ai) && ai.maximum > ai.minimum) { ay0 = ai.minimum; ay1 = ai.maximum; }
        close(fd); break;
    }
    closedir(dir);
}
static void abs_setup(int code, int mn, int mx)
{
    struct uinput_abs_setup s; memset(&s, 0, sizeof s); s.code = code; s.absinfo.minimum = mn; s.absinfo.maximum = mx;
    ioctl(ui, UI_SET_ABSBIT, code); ioctl(ui, UI_ABS_SETUP, &s);
}
static int cria_toque(void)
{
    le_faixas_silead();
    ui = open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (ui < 0) { fprintf(stderr, "ERRO: /dev/uinput: %s\n", strerror(errno)); return 0; }
    ioctl(ui, UI_SET_EVBIT, EV_KEY); ioctl(ui, UI_SET_KEYBIT, BTN_TOUCH);
    ioctl(ui, UI_SET_EVBIT, EV_ABS); ioctl(ui, UI_SET_PROPBIT, INPUT_PROP_DIRECT);
    abs_setup(ABS_X, ax0, ax1); abs_setup(ABS_Y, ay0, ay1);
    abs_setup(ABS_MT_SLOT, 0, 9); abs_setup(ABS_MT_POSITION_X, ax0, ax1); abs_setup(ABS_MT_POSITION_Y, ay0, ay1);
    abs_setup(ABS_MT_TRACKING_ID, 0, 65535);
    struct uinput_setup us; memset(&us, 0, sizeof us);
    us.id.bustype = BUS_VIRTUAL; us.id.vendor = 0x1209; us.id.product = 0xb7e5; us.id.version = 1;
    snprintf(us.name, sizeof us.name, NOME_DEV);
    if (ioctl(ui, UI_DEV_SETUP, &us) < 0 || ioctl(ui, UI_DEV_CREATE) < 0) { fprintf(stderr, "ERRO: UI_DEV_CREATE: %s\n", strerror(errno)); return 0; }
    return 1;
}
static int le_prop9(int dev, const char *nome, double *m)
{
    Atom a = XInternAtom(d, nome, True); if (a == None) return 0;
    Atom tipo; int fmt; unsigned long n, resto; unsigned char *v = NULL;
    if (XIGetProperty(d, dev, a, 0, 9, False, AnyPropertyType, &tipo, &fmt, &n, &resto, &v) != Success || !v) return 0;
    int ok = fmt == 32 && n == 9; if (ok) for (int i = 0; i < 9; i++) m[i] = ((float *)v)[i];
    XFree(v); return ok;
}
static int espera_x(void)
{
    double CAL[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1}, CTM[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1}; int achou = 0;
    for (int t = 0; t < 80 && !achou; t++) {
        int n; XIDeviceInfo *di = XIQueryDevice(d, XIAllDevices, &n);
        for (int i = 0; di && i < n; i++)
            if (!strcmp(di[i].name, NOME_DEV) && di[i].use != XIMasterPointer) {
                le_prop9(di[i].deviceid, "libinput Calibration Matrix", CAL);
                le_prop9(di[i].deviceid, "Coordinate Transformation Matrix", CTM); achou = 1; break;
            }
        if (di) XIFreeDeviceInfo(di);
        if (!achou) ms(100);
    }
    if (!achou) { fprintf(stderr, "ERRO: o X não adotou o %s\n", NOME_DEV); return 0; }
    double M[6];
    M[0] = CTM[0] * CAL[0] + CTM[1] * CAL[3]; M[1] = CTM[0] * CAL[1] + CTM[1] * CAL[4]; M[2] = CTM[0] * CAL[2] + CTM[1] * CAL[5] + CTM[2];
    M[3] = CTM[3] * CAL[0] + CTM[4] * CAL[3]; M[4] = CTM[3] * CAL[1] + CTM[4] * CAL[4]; M[5] = CTM[3] * CAL[2] + CTM[4] * CAL[5] + CTM[5];
    C[0] = M[0] * W; C[1] = M[1] * W; C[2] = M[2] * W; C[3] = M[3] * H; C[4] = M[4] * H; C[5] = M[5] * H;
    double det = C[0] * C[4] - C[1] * C[3];
    if (fabs(det) < 1e-9) return 0;
    Ci[0] = C[4] / det; Ci[1] = -C[1] / det; Ci[3] = -C[3] / det; Ci[4] = C[0] / det;
    Ci[2] = -(Ci[0] * C[2] + Ci[1] * C[5]); Ci[5] = -(Ci[3] * C[2] + Ci[4] * C[5]);
    ms(400);
    return 1;
}
static void bruto(int sx, int sy, int *rx, int *ry)
{
    double nx = Ci[0] * sx + Ci[1] * sy + Ci[2], ny = Ci[3] * sx + Ci[4] * sy + Ci[5];
    *rx = ax0 + (int)lround(nx * (ax1 - ax0)); *ry = ay0 + (int)lround(ny * (ay1 - ay0));
    if (*rx < ax0) *rx = ax0;
    if (*rx > ax1) *rx = ax1;
    if (*ry < ay0) *ry = ay0;
    if (*ry > ay1) *ry = ay1;
}
static void emite(int t, int c, int v) { struct input_event e; memset(&e, 0, sizeof e); e.type = t; e.code = c; e.value = v; if (write(ui, &e, sizeof e) < 0) {} }
static void syn(void) { emite(EV_SYN, SYN_REPORT, 0); }
static void baixa(int slot, int x, int y)
{
    int rx, ry; bruto(x, y, &rx, &ry);
    emite(EV_ABS, ABS_MT_SLOT, slot); emite(EV_ABS, ABS_MT_TRACKING_ID, ++tid);
    emite(EV_ABS, ABS_MT_POSITION_X, rx); emite(EV_ABS, ABS_MT_POSITION_Y, ry);
    if (slot == 0) { emite(EV_KEY, BTN_TOUCH, 1); emite(EV_ABS, ABS_X, rx); emite(EV_ABS, ABS_Y, ry); }
}
static void move(int slot, int x, int y)
{
    int rx, ry; bruto(x, y, &rx, &ry);
    emite(EV_ABS, ABS_MT_SLOT, slot); emite(EV_ABS, ABS_MT_POSITION_X, rx); emite(EV_ABS, ABS_MT_POSITION_Y, ry);
    if (slot == 0) { emite(EV_ABS, ABS_X, rx); emite(EV_ABS, ABS_Y, ry); }
}
static void sobe(int slot, int ultimo) { emite(EV_ABS, ABS_MT_SLOT, slot); emite(EV_ABS, ABS_MT_TRACKING_ID, -1); if (ultimo) emite(EV_KEY, BTN_TOUCH, 0); }

/* "texto UTF-8": digita como o teclado virtual (svkbd): para cada letra, o keysym (Unicode 0x1000000 + código, ou a
 * letra latina conhecida) vai para um keycode livre com XChangeKeyboardMapping, aperta e solta pelo XTest e devolve o
 * keycode vazio. Testa o caminho real dos acentos (o xdotool type parou no "é" em 20/12). */
static int kc_livre(void)
{
    int min, max, por; XDisplayKeycodes(d, &min, &max);
    KeySym *m = XGetKeyboardMapping(d, min, max - min + 1, &por);
    int livre = 0;
    for (int k = max; k >= min && !livre; k--) {
        int vazio = 1;
        for (int j = 0; j < por; j++) if (m[(k - min) * por + j] != NoSymbol) vazio = 0;
        if (vazio) livre = k;
    }
    XFree(m);
    return livre;
}

static void digita(const char *s)
{
    int kc = kc_livre();
    if (!kc) { fprintf(stderr, "sem keycode livre\n"); return; }
    for (const unsigned char *p = (const unsigned char *)s; *p; ) {
        unsigned cp; int n;
        if (*p < 0x80) { cp = *p; n = 1; }
        else if ((*p & 0xE0) == 0xC0) { cp = (*p & 0x1F) << 6 | (p[1] & 0x3F); n = 2; }
        else if ((*p & 0xF0) == 0xE0) { cp = (*p & 0x0F) << 12 | (p[1] & 0x3F) << 6 | (p[2] & 0x3F); n = 3; }
        else { p++; continue; }
        p += n;
        if (cp == '\n' || cp == '\r') continue;
        KeySym ks = cp < 0x100 ? (KeySym)cp : (KeySym)(0x1000000 + cp);   /* Latin-1 tem keysym = código */
        KeySym par[2] = {ks, ks};
        XChangeKeyboardMapping(d, kc, 2, par, 1); XSync(d, False); ms(60);
        XTestFakeKeyEvent(d, kc, True, 0); XTestFakeKeyEvent(d, kc, False, 0); XSync(d, False); ms(60);
    }
    KeySym nada[2] = {NoSymbol, NoSymbol};
    XChangeKeyboardMapping(d, kc, 2, nada, 1); XSync(d, False);
}

static void tecla(const char *nome)
{
    KeyCode kc = XKeysymToKeycode(d, XStringToKeysym(nome));
    if (!kc) return;
    XTestFakeKeyEvent(d, kc, True, 0); XTestFakeKeyEvent(d, kc, False, 0); XSync(d, False); ms(80);
}

int main(void)
{
    d = XOpenDisplay(NULL);
    if (!d) { fprintf(stderr, "ERRO: sem DISPLAY\n"); return 1; }
    W = DisplayWidth(d, DefaultScreen(d)); H = DisplayHeight(d, DefaultScreen(d));
    if (!cria_toque() || !espera_x()) return 1;
    printf("pronto %d %d\n", W, H); fflush(stdout);
    char l[256];
    while (fgets(l, sizeof l, stdin)) {
        int a[8] = {0};
        char cmd[16] = "";
        int n = sscanf(l, "%15s %d %d %d %d %d %d %d", cmd, &a[0], &a[1], &a[2], &a[3], &a[4], &a[5], &a[6]);
        if (n < 1) continue;
        if (!strcmp(cmd, "toque")) { baixa(0, a[0], a[1]); syn(); ms(80); sobe(0, 1); syn(); ms(120); }
        /* toque duplo como o de um dedo de verdade (~200 ms entre os dois); com dois "toque" seguidos pelo shell o
         * intervalo passava de 380 ms e ficava no limite da janela de 400 ms do jogo (rodada 11: falhou 2 vezes) */
        else if (!strcmp(cmd, "duplo")) { for (int q = 0; q < 2; q++) { baixa(0, a[0], a[1]); syn(); ms(70); sobe(0, 1); syn(); ms(q ? 120 : 110); } }
        else if (!strcmp(cmd, "segura")) { baixa(0, a[0], a[1]); syn(); ms(a[2]); sobe(0, 1); syn(); ms(120); }
        else if (!strcmp(cmd, "arrasta") || !strcmp(cmd, "caixa")) {   /* caixa: segura 650 ms parado e depois arrasta */
            baixa(0, a[0], a[1]); syn(); ms(!strcmp(cmd, "caixa") ? 650 : 60);
            int k = a[4] / 16 < 1 ? 1 : a[4] / 16;
            for (int i = 1; i <= k; i++) { move(0, a[0] + (a[2] - a[0]) * i / k, a[1] + (a[3] - a[1]) * i / k); syn(); ms(16); }
            ms(80); sobe(0, 1); syn(); ms(120);
        } else if (!strcmp(cmd, "dois")) {   /* dois dedos andando juntos DX,DY */
            baixa(0, a[0], a[1]); baixa(1, a[2], a[3]); syn(); ms(60);
            int k = a[6] / 16 < 1 ? 1 : a[6] / 16;
            for (int i = 1; i <= k; i++) {
                move(0, a[0] + a[4] * i / k, a[1] + a[5] * i / k); move(1, a[2] + a[4] * i / k, a[3] + a[5] * i / k); syn(); ms(16);
            }
            ms(60); sobe(1, 0); sobe(0, 1); syn(); ms(150);
        } else if (!strcmp(cmd, "pinca")) {   /* dois dedos na horizontal, distância D0 → D1 */
            int cx = a[0], cy = a[1], d0 = a[2], d1 = a[3];
            baixa(0, cx - d0 / 2, cy); baixa(1, cx + d0 / 2, cy); syn(); ms(60);
            int k = a[4] / 16 < 1 ? 1 : a[4] / 16;
            for (int i = 1; i <= k; i++) { int dd = d0 + (d1 - d0) * i / k; move(0, cx - dd / 2, cy); move(1, cx + dd / 2, cy); syn(); ms(16); }
            ms(60); sobe(1, 0); sobe(0, 1); syn(); ms(150);
        } else if (!strcmp(cmd, "espera")) ms(a[0]);
        else if (!strcmp(cmd, "texto")) { char *t = l + 6; t[strcspn(t, "\n")] = 0; digita(t); }
        else if (!strcmp(cmd, "tecla")) { char nome[32] = ""; sscanf(l + 6, "%31s", nome); tecla(nome); }
        printf("ok %s\n", cmd); fflush(stdout);
    }
    ioctl(ui, UI_DEV_DESTROY);
    return 0;
}
