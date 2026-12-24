#!/bin/bash
# firewall-docker.sh aplicar|limpar|mostrar — regras do Brisa Heroes Remoto na cadeia DOCKER-USER (chamado pelo
# brisa-heroes-firewall.service). O ufw NÃO controla portas publicadas pelo Docker: por isso as regras ficam aqui.
#   1. a porta do serviço (8098) só aceita o tablet e a rede de administração (notebook);
#   2. o jogo não precisa de rede: o contêiner não abre conexão nenhuma (nem Internet, nem LAN). Respostas a conexões
#      abertas de fora (tablet → serviço) passam.
# Configuração: /etc/brisa-heroes/firewall.conf (TABLET_IP, ADMIN_REDE, PORTA, REDE_CONTEINER).
set -euo pipefail
. /etc/brisa-heroes/firewall.conf
C=BRISA-HEROES
limpar() {
    iptables -D DOCKER-USER -j "$C" 2>/dev/null || true
    iptables -F "$C" 2>/dev/null || true; iptables -X "$C" 2>/dev/null || true
}
aplicar() {
    limpar
    iptables -N "$C"
    iptables -A "$C" -m conntrack --ctstate ESTABLISHED,RELATED -j RETURN
    # 1. entrada na porta do serviço (o DNAT já trocou o destino; a porta original fica no conntrack)
    for o in $TABLET_IP $ADMIN_REDE; do
        iptables -A "$C" -p tcp -m conntrack --ctorigdstport "$PORTA" -s "$o" -j RETURN
    done
    iptables -A "$C" -p tcp -m conntrack --ctorigdstport "$PORTA" -j DROP
    # 2. saída do contêiner: nada (conexão nova a partir da rede do jogo é recusada)
    iptables -A "$C" -s "$REDE_CONTEINER" ! -d "$REDE_CONTEINER" -j REJECT
    iptables -A "$C" -j RETURN
    iptables -I DOCKER-USER 1 -j "$C"
}
case "${1:-mostrar}" in
    aplicar) aplicar ;;
    limpar) limpar ;;
    *) iptables -S "$C" ;;
esac
