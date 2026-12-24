# brisa-heroes-servidor (Brisa Heroes Remoto): VCMI 1.7.5 (motor livre do Heroes of Might and Magic III) numa tela
# virtual (Xvfb), capturada e codificada pelo servidor da Tela Remota (tela-servidor.py, protocolo BTL1).
# Os DADOS do jogo (proprietários) NÃO entram na imagem: ficam no volume "dados" (ver LEIA-ME).
# O VCMI vem da imagem brisa-heroes-vcmi:1.7.5 (Dockerfile.vcmi, compilada uma vez); esta imagem leva ~1 min.

# ---------------------------------------------------------------- imagem final
FROM debian:trixie-slim
ENV DEBIAN_FRONTEND=noninteractive LANG=C.UTF-8
RUN apt-get update && apt-get install -y --no-install-recommends \
        tini xvfb x11-utils x11-xserver-utils xdotool pulseaudio pulseaudio-utils \
        python3 python3-gi gir1.2-gstreamer-1.0 \
        gstreamer1.0-plugins-base gstreamer1.0-plugins-good gstreamer1.0-plugins-bad \
        gstreamer1.0-plugins-ugly gstreamer1.0-x gstreamer1.0-pulseaudio \
        libboost-date-time1.83.0 libboost-filesystem1.83.0 libboost-locale1.83.0 libboost-program-options1.83.0 \
        libsdl2-2.0-0 libsdl2-image-2.0-0 libsdl2-mixer-2.0-0 libsdl2-ttf-2.0-0 \
        libminizip1t64 libtbb12 libsquish0 fonts-dejavu-core procps \
    && rm -rf /var/lib/apt/lists/* \
    && useradd -m -u 1000 heroes \
    && install -d -o heroes -g heroes -m 700 /home/heroes/jogo
COPY --from=brisa-heroes-vcmi:1.7.5 /opt/vcmi /opt/vcmi
# nenhuma biblioteca faltando (o build barra aqui, e não no 1º jogo)
RUN ! ldd /opt/vcmi/bin/vcmiclient /opt/vcmi/lib/vcmi/*.so /opt/vcmi/lib/vcmi/AI/*.so 2>&1 | grep "not found"
COPY tela-servidor.py heroes-servidor.py sessao-heroes.sh vcmi-config.py /app/
USER heroes
WORKDIR /home/heroes
# XDG_*: salvamentos, configuração e registros do VCMI no volume "jogo" (a partida sobrevive à recriação)
ENV PATH=/opt/vcmi/bin:$PATH XDG_DATA_HOME=/home/heroes/jogo/dados XDG_CONFIG_HOME=/home/heroes/jogo/config \
    XDG_CACHE_HOME=/home/heroes/jogo/cache TELA_ESCUTA=0.0.0.0:8098 TELA_PREFIXO=/heroes
EXPOSE 8098
ENTRYPOINT ["/usr/bin/tini", "--"]
CMD ["/app/sessao-heroes.sh"]
