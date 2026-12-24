🇧🇷 Português · [🇺🇸 English](README.en.md)

# Brisa Heroes Remoto

**Heroes of Might and Magic III** pelo [VCMI](https://vcmi.eu) (motor livre, 1.7.5) rodando **inteiro num servidor de
casa** (contêiner Docker). Um **cliente leve** recebe a tela como vídeo H.264 + som Opus e devolve os toques. Feito para
o tablet do Brisa OS (Allwinner A13, 1 núcleo), onde o turno do computador levava ~10 s: no servidor, a IA tem um
processador de verdade.

Usa o protocolo **BTL1** e o servidor do [Navegador Brisa](https://github.com/Brisa-OS/brisa-tela) (antiga Tela Remota) sem alterá-los: o `heroes-servidor.py`
importa o `tela-servidor.py` e troca só as partes do navegador pelas do jogo, e o cliente usa os mesmos módulos de rede,
vídeo (VPU do A13 ou software), desenho (GLES2) e som.

Desenho completo (arquitetura, toque, repouso, segurança): [`docs/desenho.md`](docs/desenho.md).

## Os dados do jogo são seus

O VCMI é livre, mas **os arquivos do Heroes III não são**. Este repositório, a loja do Brisa e a imagem do sistema
**não trazem dado nenhum do jogo**. Você precisa ter o jogo original (**Shadow of Death** ou **Complete**, de CD ou do
GOG; a *HD Edition* não serve) e copiar para o **seu** servidor:

1. Ache as pastas `Data`, `Maps` e `Mp3` da instalação do jogo (no GOG: `C:\GOG Games\HoMM 3 Complete`). A `Data`
   precisa ter `H3bitmap.lod`, `H3sprite.lod` e `H3ab_bmp.lod`.
2. Copie a pasta (com as três subpastas) para o computador de onde você instala o servidor, por exemplo `~/Heroes3`.
3. Rode: `servidor/carrega-dados.sh ~/Heroes3 usuario@servidor`. Os arquivos vão para o volume Docker
   `brisa-heroes-dados` (montado só leitura no contêiner), sem cópia intermediária.
4. Confira: `sudo docker exec brisa-heroes ls /dados/Heroes3/Data` e, no app, a tela do jogo aparece (sem os dados o
   app avisa "Faltam os dados do jogo no servidor").

Os jogos salvos e as configurações ficam em outro volume (`brisa-heroes-jogo`).

## Partes

| Pasta | O que é |
|---|---|
| `servidor/` | `Dockerfile` (compila o VCMI 1.7.5; Debian 13 + Xvfb + PulseAudio + GStreamer), `heroes-servidor.py`, `sessao-heroes.sh`, `vcmi-config.py`, `docker-compose.yml`, `firewall-docker.sh`, `implanta.sh`, `carrega-dados.sh` |
| `cliente/` | app `heroes-remoto` (C: X11 + cairo + GLES2), teste automático `heroes-remoto-teste` e dedo virtual `heroes-remoto-toque` (uinput); `teste-pc/` roda o cliente num PC/Xvfb |

## Instalar o servidor

Precisa de Docker com compose e do `tela-servidor.py` do projeto `brisa-tela` (o `implanta.sh` copia), além das fontes
do VCMI 1.7.5 e do FuzzyLite (o `implanta.sh` usa as do Buildroot; outro lugar: `FONTES=`).

```sh
TABLET_IP=<ip do tablet> ADMIN_REDE="<ip do seu PC>/32" servidor/implanta.sh usuario@servidor
servidor/carrega-dados.sh ~/Heroes3 usuario@servidor
```

- Porta **TCP 8098** (abrir no firewall entre o tablet e o servidor). No servidor, a cadeia `DOCKER-USER` só deixa o
  tablet e o seu PC chegarem nela, e o contêiner não abre conexão nenhuma (o jogo não precisa de rede).
- Token: `/etc/brisa-heroes/heroes.env` (`TELA_TOKEN=`, root 600), gerado na 1ª instalação.
- Compilar o VCMI leva ~1 h com 6 threads (`JOBS=`).

## Tablet

App da loja **"Heroes III Remoto"**. Configuração em `/mnt/sd/heroes.conf` (permissão 600):

```
servidor=http://<servidor>:8098/heroes
token=<o mesmo do heroes.env>
```

Toque: **tocar** = clique; **segurar** = botão direito apertado (informação, como no jogo original); **arrastar** =
rolar o mapa e mover controles; **≡** no canto = menu (Esc, Enter, Espaço, zoom −/+, Sair). Se o Wi-Fi cair, a partida
continua no servidor e o app volta a ela sozinho.

## Versões

| Componente | Versão |
|---|---|
| servidor | 0.2 (`heroes-servidor.py`, VCMI 1.7.5, `tela-servidor.py` 0.2.0) |
| cliente | 0.2 |
| protocolo | BTL1 + comandos `b`/`B` (botão direito), `q`, `D`, `H` (testes) e rota `/heroes/captura` |

Licença do código deste repositório: GPL-3.0 ou posterior. VCMI: GPL-2.0 ou posterior.
