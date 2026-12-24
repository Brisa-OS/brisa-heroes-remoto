/* audio-nulo.c — som desligado no teste de PC (o audio.c da Tela usa a API do FFmpeg 4.4 do tablet; o Debian 13
 * tem o FFmpeg 7). O som é conferido no tablet. */
#include "audio.h"
int audio_inicia(const char *desc) { (void)desc; return 0; }
void audio_poe(const uint8_t *d, size_t n) { (void)d; (void)n; }
int audio_fila_ms(void) { return 0; }
void audio_para(void) {}
