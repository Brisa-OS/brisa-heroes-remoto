# Cliente "heroes-remoto" no PC (x86, Xvfb + Mesa llvmpipe, decodificação por software): marco 3 e teste sem tablet.
# Contexto montado pelo teste-pc.sh: cliente/ + brisa-tela/cliente + comum/estacao.h.
FROM debian:trixie-slim
ENV DEBIAN_FRONTEND=noninteractive LANG=C.UTF-8
RUN apt-get update && apt-get install -y --no-install-recommends \
        build-essential pkg-config libx11-dev libcairo2-dev libegl-dev libgles-dev libavcodec-dev libavutil-dev \
        libasound2-dev libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev libgstreamer-plugins-bad1.0-dev \
        libegl-mesa0 libgl1-mesa-dri xvfb xdotool x11-utils imagemagick fonts-dejavu-core procps curl \
    && rm -rf /var/lib/apt/lists/*
COPY ctx/ /src/
RUN make -C /src/heroes COMUM=/src/comum TELA_CLI=/src/tela AUDIO=audio-nulo -B heroes-remoto && install -m 755 /src/heroes/heroes-remoto /usr/local/bin/
COPY teste-pc-dentro.sh /usr/local/bin/
CMD ["/usr/local/bin/teste-pc-dentro.sh"]
