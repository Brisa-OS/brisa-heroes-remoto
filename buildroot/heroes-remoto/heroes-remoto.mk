################################################################################
# heroes-remoto — Brisa Heroes Remoto (cliente; app da loja, receita loja/receitas/heroes-remoto.receita (aprovada pelo Alan 21/12), 21/12/2026)
# Código: projeto à parte (projetos/brisa-heroes-remoto/cliente), que usa partes do cliente da Tela Remota
# (projetos/brisa-tela/cliente: rede, VPU, GLES2, som). O scripts/03 copia projetos/ para $(BR2_EXTERNAL)/..
################################################################################
HEROES_REMOTO_VERSION = 0.2
HEROES_REMOTO_SITE = $(BR2_EXTERNAL_AINOL_PATH)/../projetos/brisa-heroes-remoto/cliente
HEROES_REMOTO_SITE_METHOD = local
HEROES_REMOTO_LICENSE = GPL-3.0+
HEROES_REMOTO_DEPENDENCIES = xlib_libX11 xlib_libXi xlib_libXtst cairo libegl libgles ffmpeg alsa-lib gstreamer1 \
	gst1-plugins-base gst1-plugins-bad host-pkgconf

define HEROES_REMOTO_BUILD_CMDS
	$(TARGET_MAKE_ENV) $(MAKE) -B -C $(@D) all CC="$(TARGET_CC)" CFLAGS="$(TARGET_CFLAGS)" LDFLAGS="$(TARGET_LDFLAGS)" \
		PKG_CONFIG="$(PKG_CONFIG_HOST_BINARY)" COMUM="$(BR2_EXTERNAL_AINOL_PATH)/package/comum" \
		TELA_CLI="$(BR2_EXTERNAL_AINOL_PATH)/../projetos/brisa-tela/cliente"
endef
define HEROES_REMOTO_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/heroes-remoto $(TARGET_DIR)/usr/bin/heroes-remoto
	$(INSTALL) -D -m 0755 $(@D)/heroes-remoto-toque $(TARGET_DIR)/usr/bin/heroes-remoto-toque
	$(INSTALL) -D -m 0755 $(@D)/heroes-remoto-teste $(TARGET_DIR)/usr/bin/heroes-remoto-teste
endef
$(eval $(generic-package))
