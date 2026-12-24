#!/bin/bash
# implanta.sh [usuario@servidor] — instala/atualiza o Brisa Heroes Remoto num servidor com Docker (rodado do notebook).
#   1. copia servidor/ + tela-servidor.py (do projeto brisa-tela, sem alterá-lo) para /opt/brisa-heroes;
#   2. cria /etc/brisa-heroes/heroes.env (token aleatório, root 600) e firewall.conf, SE não existirem;
#   3. instala o brisa-heroes-firewall.service (DOCKER-USER) e sobe o contêiner (docker compose up -d --build).
# Não toca em outros contêineres. As fontes do VCMI (vcmi-1.7.5.tar.gz + fuzzylite) vêm do dl do Buildroot (FONTES=).
# Variáveis: TABLET_IP, ADMIN_REDE (quem pode acessar a porta), FONTES, JOBS (padrão 6, para não disputar CPU com outros serviços).
set -euo pipefail
DEST=${1:?uso: implanta.sh usuario@servidor}
AQUI=$(cd "$(dirname "$0")" && pwd)
TELA_SRV=${TELA_SRV:-$AQUI/../../brisa-tela/servidor/tela-servidor.py}
FONTES=${FONTES:-$HOME/build/ainol-a13/buildroot/dl/vcmi}
: "${TABLET_IP:?defina TABLET_IP}" "${ADMIN_REDE:?defina ADMIN_REDE}" "${JOBS:=6}"
ssh "$DEST" 'sudo install -d -m 755 /opt/brisa-heroes/fontes && sudo chown -R "$(id -un)" /opt/brisa-heroes'
for f in Dockerfile Dockerfile.vcmi docker-compose.yml heroes-servidor.py sessao-heroes.sh vcmi-config.py firewall-docker.sh; do
    scp -q "$AQUI/$f" "$DEST:/opt/brisa-heroes/$f"
done
scp -q "$TELA_SRV" "$DEST:/opt/brisa-heroes/tela-servidor.py"
ssh "$DEST" 'test -s /opt/brisa-heroes/fontes/vcmi-1.7.5.tar.gz' || scp -q "$FONTES/vcmi-1.7.5.tar.gz" "$DEST:/opt/brisa-heroes/fontes/"
ssh "$DEST" 'test -s /opt/brisa-heroes/fontes/fuzzylite.tar.gz' || scp -q "$FONTES"/fuzzylite-*.tar.gz "$DEST:/opt/brisa-heroes/fontes/fuzzylite.tar.gz"
ssh "$DEST" "TABLET_IP='$TABLET_IP' ADMIN_REDE='$ADMIN_REDE' JOBS='$JOBS' bash -s" <<'REMOTO'
set -euo pipefail
cd /opt/brisa-heroes
chmod 755 heroes-servidor.py sessao-heroes.sh vcmi-config.py firewall-docker.sh
sudo install -d -m 700 /etc/brisa-heroes
if ! sudo test -s /etc/brisa-heroes/heroes.env; then
    t=$(openssl rand -hex 24)
    printf 'TELA_TOKEN=%s\n' "$t" | sudo tee /etc/brisa-heroes/heroes.env >/dev/null; unset t
    sudo chmod 600 /etc/brisa-heroes/heroes.env
    echo "token novo gerado em /etc/brisa-heroes/heroes.env"
fi
printf 'TABLET_IP="%s"\nADMIN_REDE="%s"\nPORTA=8098\nREDE_CONTEINER=172.29.0.0/24\n' "$TABLET_IP" "$ADMIN_REDE" \
    | sudo tee /etc/brisa-heroes/firewall.conf >/dev/null
sudo tee /etc/systemd/system/brisa-heroes-firewall.service >/dev/null <<'UNIT'
[Unit]
Description=Brisa Heroes Remoto: regras DOCKER-USER
After=docker.service
Requires=docker.service
PartOf=docker.service
[Service]
Type=oneshot
RemainAfterExit=yes
ExecStart=/opt/brisa-heroes/firewall-docker.sh aplicar
ExecStop=/opt/brisa-heroes/firewall-docker.sh limpar
[Install]
WantedBy=docker.service
UNIT
sudo systemctl daemon-reload
sudo systemctl enable brisa-heroes-firewall.service >/dev/null 2>&1
sudo systemctl restart brisa-heroes-firewall.service
# o VCMI é compilado uma vez só (imagem própria); a imagem final é rápida
if ! sudo docker image inspect brisa-heroes-vcmi:1.7.5 >/dev/null 2>&1; then
    sudo nice -n 15 ionice -c3 docker build -f Dockerfile.vcmi --build-arg JOBS="$JOBS" -t brisa-heroes-vcmi:1.7.5 .
fi
sudo nice -n 15 ionice -c3 docker compose -f /opt/brisa-heroes/docker-compose.yml build
sudo docker compose -f /opt/brisa-heroes/docker-compose.yml up -d
sudo docker ps --filter name=brisa-heroes --format '{{.Names}} {{.Status}} {{.Ports}}'
REMOTO
