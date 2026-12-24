# Brisa Heroes Remoto: desenho

O Heroes of Might and Magic III (motor livre **VCMI 1.7.5**) roda inteiro num **servidor Docker**; o tablet só mostra
a tela (vídeo H.264 + som Opus) e manda o toque. É uma **segunda vertente**: o Heroes III local do Brisa (`vcmi`)
continua existindo; o remoto não o substitui.

## 1. Problema

- No tablet (1 núcleo Cortex-A8), o turno da IA leva ~10 s num mapa pequeno: a IA do VCMI roda no processo do
  jogador, e o "modo servidor" do VCMI não alivia.
- O VCMI exige tela lógica de no mínimo 800×600. Em 800×480 a interface fica em **80%**.

## 2. Arquitetura

```
 tablet (app heroes-remoto)                         <servidor> (contêiner brisa-heroes)
 ┌──────────────────────────┐  GET /heroes/fluxo   ┌───────────────────────────────────────────────┐
 │ VPU (H.264) → GLES2      │◄─────────────────────┤ heroes-servidor.py = tela-servidor.py (BTL1)  │
 │ Opus → ALSA              │  BTL1: H.264 + Opus  │   + troca das partes do navegador pelo jogo   │
 │ toque → t/b/B/d/m/u/w    │─────────────────────►│ xdotool → Xvfb ← VCMI 1.7.5                   │
 └──────────────────────────┘  POST /heroes/e      │ PulseAudio nulo → Opus                        │
        TCP 8098 (abrir no firewall entre o tablet e o servidor)                                 │
                                                   │ volumes: brisa-heroes-dados (só leitura)       │
                                                   │          brisa-heroes-jogo (saves, settings)   │
                                                   └───────────────────────────────────────────────┘
```

### 2.1 Transporte: BTL1 (o protocolo do Navegador Brisa), e não VNC

| Critério | BTL1 | VNC (libvncclient) |
|---|---|---|
| Decodificação no tablet | **VPU** (H.264): pouca CPU mesmo com a tela toda mudando | software (Tight/ZRLE na CPU); cada mudança grande custa CPU |
| Tela que muda muito (animação do mapa, batalha) | custo fixo por quadro (vídeo) | piora com a área alterada |
| Latência toque → tela | ~160 ms na Wi-Fi, com descarte no servidor quando a fila passa de 300 ms | sem controle de fila |
| Som | Opus junto, sincronizado | não tem |
| Toque do jogo | comandos de texto simples; comandos novos entram sem quebrar nada | botões do mouse do RFB, sem "segurar" com prazo próprio nem reconexão pronta |

O servidor **importa** o `tela-servidor.py` do [brisa-tela](https://github.com/Brisa-OS/brisa-tela) sem alterá-lo
(`heroes-servidor.py` troca só as funções do navegador), e o cliente usa os mesmos `rede.c`, `decod-vpu.c`,
`decod-lavc.c`, `desenho-gl.c` e `audio.c`. O que for otimizado num vale para os dois.

### 2.2 Rede e segurança

- **Porta própria TCP 8098.** Se o tablet e o servidor estão em redes diferentes, libere só `<ip do tablet>` →
  `<servidor>` TCP 8098 no firewall da rede.
- No servidor, cadeia `BRISA-HEROES` no `DOCKER-USER` (`servidor/firewall-docker.sh`, serviço
  `brisa-heroes-firewall.service`, configuração `/etc/brisa-heroes/firewall.conf` com `TABLET_IP` e `ADMIN_REDE`):
  - a 8098 só aceita o tablet e a rede de administração;
  - o contêiner **não abre conexão nenhuma** (o jogo não precisa de rede), nem para a Internet nem para a LAN.
- Rede Docker própria `brisa-heroes` (172.29.0.0/24).
- **Token:** `/etc/brisa-heroes/heroes.env` no servidor (`TELA_TOKEN=`, root 600, gerado pelo `implanta.sh`); no
  tablet, `/mnt/sd/heroes.conf` (`servidor=http://<servidor>:8098/heroes` e `token=`, permissão 600). Sem token, o
  servidor responde 403. O token nunca vai para o repositório.

### 2.3 Resolução e legibilidade

- **Limite do VCMI:** altura lógica mínima de 600. Em 480 px de altura a interface nunca passa de 80%, em qualquer
  resolução.
- **Padrão:** tela virtual **1000×600 a 100%**, reduzida no servidor para 800×480 (filtro 4-tap, `HEROES_REDUZ`). O
  tablet recebe o vídeo no tamanho exato (1:1, sem escala na GPU). Também foi medida 1600×960 a 160% (filtro xBRZ2):
  no 800×480 que chega ao tablet os quadros ficam indistinguíveis, com ~25% a mais de CPU no servidor.
- O cliente pede o tamanho dele em `/fluxo?w=&h=`. Só o vídeo muda: a tela do jogo fica fixa. Em retrato, o lançador
  vira a tela para paisagem; o app também funciona em retrato, com faixas.

### 2.4 Toque

| Gesto no tablet | Comando BTL1 | No VCMI do servidor |
|---|---|---|
| tocar | `t x y` (posição do APERTAR; filtro de repique de 70 ms) | clique esquerdo |
| **segurar 0,5 s** | `b x y` … `B x y` ao soltar | botão direito **apertado enquanto o dedo estiver na tela**: a janela de informação do Heroes só fica aberta assim |
| arrastar | `d` → `m` (≤ 30/s) → `u` | botão esquerdo arrastando: rola o mapa; nas outras telas move barras e controles |
| ≡ no canto superior esquerdo | menu do app | Esc, Enter, Espaço, Zoom −/+, Voltar ao jogo, Sair |

O teclado do sistema não é aberto (app GL em tela cheia); jogos salvos ficam com o nome automático do VCMI.

### 2.5 Partida contínua e repouso

- O VCMI roda no contêiner o tempo todo; o tablet entra e sai. Queda do Wi-Fi ou sair do app não mexem no jogo: o app
  reconecta sozinho (5 s sem bytes = conexão morta) e volta à **mesma partida**.
- "Sair" pelo menu do jogo fecha também o app do tablet: o `sessao-heroes.sh` conta as saídas voluntárias do VCMI, o
  servidor anuncia `fim=N` e o cliente fecha quando N sobe. Um crash do VCMI não conta: ele reabre e o app continua.
- **Repouso sem espectador:** depois de `HEROES_OCIOSO_S` (60 s) sem tablet conectado, o servidor desliga a captura e
  o x264 e congela o VCMI com **SIGSTOP**, inclusive no meio do turno da IA. O tablet que conecta acorda tudo antes do
  1º quadro (SIGCONT + pipeline novo). Em repouso, o contêiner gasta 1–2% de CPU.
- Salvamentos e configuração no volume `brisa-heroes-jogo` (sobrevivem a recriar o contêiner). Proteção contra `/tmp`
  velho (limpeza no `sessao-heroes.sh` + tmpfs).

### 2.6 Som

O VCMI toca no PulseAudio nulo do contêiner (`SDL_AUDIODRIVER=pulseaudio`), e o servidor manda Opus a 48 kbit/s.

## 3. Dados do jogo (proprietários)

- Os dados do Heroes III **são do jogador** (cópia legítima, ex.: GOG ou CD original) e **não vêm junto** com este
  projeto: nunca no repositório, na loja, na imagem do sistema nem no GitHub.
- No servidor, ficam só no volume Docker `brisa-heroes-dados` (montado só leitura em `/dados/Heroes3`), copiados por
  `servidor/carrega-dados.sh <pasta com os dados> usuario@<servidor>` (tar pelo SSH, sem cópia intermediária).

## 4. Arquivos

| Caminho | O que é |
|---|---|
| `servidor/Dockerfile.vcmi` | compila o VCMI 1.7.5 (mesmas opções do tablet + IA Nullkiller2) numa imagem própria, refeita só se faltar |
| `servidor/Dockerfile` | imagem final: Debian 13 + Xvfb + PulseAudio + GStreamer + o VCMI compilado |
| `servidor/heroes-servidor.py` | importa o `tela-servidor.py` e troca: tela fixa + redução, coordenadas, entrada de jogo (`b`/`B`), comandos de teste, `/heroes/captura` (PNG) |
| `servidor/sessao-heroes.sh`, `vcmi-config.py` | Xvfb, PulseAudio, VCMI (reabre se sair) e as chaves obrigatórias do `settings.json` |
| `servidor/docker-compose.yml`, `firewall-docker.sh`, `implanta.sh`, `carrega-dados.sh`, `mede-resolucao.sh` | contêiner, firewall, instalação, carga dos dados, medição de resolução |
| `cliente/heroes-remoto.c` + `Makefile` | app do tablet (usa os módulos de `brisa-tela/cliente`) |
| `cliente/heroes-remoto-teste`, `heroes-remoto-toque.c` | teste automático no tablet e o dedo virtual (uinput) |
| `cliente/teste-pc.sh`, `cliente/teste-pc/` | o cliente no PC (contêiner com Xvfb + Mesa, decodificação por software) |
| `buildroot/heroes-remoto/`, `loja/heroes-remoto.receita` | pacote do Buildroot e receita da loja do Brisa |

## 5. Instalação e operação

```bash
# do seu PC, com acesso SSH ao servidor (Docker instalado)
TABLET_IP=<ip do tablet> ADMIN_REDE="<ip do seu PC>/32" servidor/implanta.sh usuario@<servidor>
servidor/carrega-dados.sh <pasta com os dados do Heroes3> usuario@<servidor>
```

- Logs: `docker logs brisa-heroes`; o do jogo em `/tmp/vcmi.log` do contêiner.
- Captura da tela do servidor: `curl -H "X-Tela-Token: …" http://<servidor>:8098/heroes/captura > tela.png`.

## 6. Teste automático (`heroes-remoto-teste`, no tablet)

Roda por SSH, sem ninguém tocando: confere a GPU antes e depois, aborta se houver toque humano e confere a janela
antes de cada toque. Passos: servidor fora do ar → aviso claro; conecta, imagem chega e o vídeo flui; dedo virtual;
tocar = clique; segurar = `b`+`B` (a janela de informação aparece com o dedo na tela e some ao soltar); arrastar;
CPU, RAM e forks; sair e voltar = mesmo processo do VCMI (mesma partida); crash do VCMI → app continua; Sair pelo
jogo → app fecha. Relatório em `/tmp/heroes-remoto-teste.txt`.

## 7. Versões

- **0.1:** jogo inteiro no servidor, BTL1 com VPU no tablet (13–15 q/s, ~900 kbit/s, CPU do tablet ~35%, RAM ~20 MB),
  toque/segurar/arrastar, reconexão na mesma partida, repouso sem espectador.
- **0.2:** "Sair" pelo menu do jogo fecha o app do tablet; crash do VCMI não derruba o app.

## 8. Ideias para depois

- Lupa no cliente (ampliar 2× uma região, na GPU) para letras maiores que 80%.
- Pinça → zoom do mapa (XInput2 multitoque no cliente).
- Teclado próprio (desenhado no app) para nomear jogos salvos.
