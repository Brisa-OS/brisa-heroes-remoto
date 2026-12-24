# Makefile do app "heroes-remoto" (Brisa Heroes Remoto). Reaproveita o cliente da Tela Remota (TELA_CLI): rede,
# decodificadores (VPU e software), desenho GLES2 e áudio. Só o rede.c é copiado com o registro próprio
# (/tmp/heroes-remoto.log em vez de /tmp/tela.log); os outros compilam direto de lá.
#   make CC=$O/host/bin/arm-linux-gcc PKG_CONFIG=$O/host/bin/pkg-config     (O = ~/build/ainol-a13/br-out-weston)
# No PC (teste): make PC=1   (sem VPU: decod-vpu.c entra igual; ele devolve NULL sem /dev/video do cedrus)
CC ?= cc
PKG_CONFIG ?= pkg-config
COMUM ?= ../../../buildroot-ext/package/comum
TELA_CLI ?= ../../brisa-tela/cliente
PKGS = x11 cairo cairo-xlib egl glesv2 libavcodec libavutil alsa gstreamer-1.0 gstreamer-app-1.0 gstreamer-video-1.0
CFLAGS ?= -O2
override CFLAGS += -std=gnu99 -Wall -Wextra -Wno-unused-parameter -I. -I$(COMUM) -I$(TELA_CLI) $(shell $(PKG_CONFIG) --cflags $(PKGS))
LIBS = $(shell $(PKG_CONFIG) --libs $(PKGS)) -lpthread -lm
# AUDIO=audio-nulo: sem som (teste no PC, FFmpeg novo); padrão: audio.c da Tela
AUDIO ?= audio
OBJ = heroes-remoto.o rede-heroes.o decod-lavc.o decod-vpu.o desenho-gl.o $(AUDIO).o
CAB = $(TELA_CLI)/decod.h $(TELA_CLI)/desenho-gl.h $(TELA_CLI)/audio.h $(TELA_CLI)/rede.h

all: heroes-remoto heroes-remoto-toque
heroes-remoto: $(OBJ)
	$(CC) $(LDFLAGS) -o $@ $(OBJ) $(LIBS)
# dedo virtual (uinput) do teste automático
heroes-remoto-toque: heroes-remoto-toque.c
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $< $(shell $(PKG_CONFIG) --libs x11 xi xtst) -lm
rede-heroes.c: $(TELA_CLI)/rede.c
	sed 's|/tmp/tela.log|/tmp/heroes-remoto.log|g' $< > $@
	grep -q heroes-remoto.log $@
heroes-remoto.o rede-heroes.o: %.o: %.c $(CAB)
	$(CC) $(CFLAGS) -c -o $@ $<
audio-nulo.o: teste-pc/audio-nulo.c $(CAB)
	$(CC) $(CFLAGS) -c -o $@ $<
decod-lavc.o decod-vpu.o desenho-gl.o audio.o: %.o: $(TELA_CLI)/%.c $(CAB)
	$(CC) $(CFLAGS) -c -o $@ $<
clean:
	rm -f heroes-remoto heroes-remoto-toque *.o rede-heroes.c
.PHONY: all clean
