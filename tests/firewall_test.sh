#!/bin/bash
# Test réel du pare-feu de mcsm, dans des espaces réseau isolés :
#   mcsm-srv (la machine en DMZ, 10.99.0.1)  <-- veth -->  mcsm-cli (Internet, 10.99.0.2)
# Ne touche pas au réseau de la machine. Nécessite root, ip (iproute2) et nft.
set -u
cd "$(dirname "$0")/.."
ROOT=$PWD
if [ "$(id -u)" != 0 ] || ! command -v ip >/dev/null || ! command -v nft >/dev/null; then
	echo "Test pare-feu ignoré (root, ip et nft nécessaires)."
	exit 0
fi
T="$(mktemp -d)"
SRV=mcsm-srv-$$; CLI=mcsm-cli-$$
cleanup() {
	ip netns pids "$SRV" 2>/dev/null | xargs -r kill 2>/dev/null
	ip netns del "$SRV" 2>/dev/null; ip netns del "$CLI" 2>/dev/null
	rm -rf "$T"
}
trap cleanup EXIT

pass=0; fail=0
ok() { echo "  OK   $*"; pass=$((pass+1)); }
ko() { echo "  FAIL $*"; fail=$((fail+1)); }
check() { local d="$1"; shift; if "$@" >/dev/null 2>&1; then ok "$d"; else ko "$d"; fi; }

ip netns add "$SRV" && ip netns add "$CLI" || { echo "ip netns indisponible"; exit 1; }
ip link add name "v$$s" type veth peer name "v$$c"
ip link set "v$$s" netns "$SRV"; ip link set "v$$c" netns "$CLI"
ip -n "$SRV" addr add 10.99.0.1/24 dev "v$$s"; ip -n "$CLI" addr add 10.99.0.2/24 dev "v$$c"
for n in "$SRV" "$CLI"; do ip -n "$n" link set lo up; done
ip -n "$SRV" link set "v$$s" up; ip -n "$CLI" link set "v$$c" up

# Faux systemctl (enregistre les appels) et faux sshd_config.
mkdir -p "$T/bin" "$T/etc" "$T/run" "$T/units" "$T/home"
printf '#!/bin/sh\necho "$*" >> %s/systemctl.log\n[ "$1" = is-active ] && exit 3\nexit 0\n' "$T" > "$T/bin/systemctl"; chmod +x "$T/bin/systemctl"
printf 'Port 2222\n' > "$T/sshd_config"
printf 'lang=fr\nbackend=direct\nbase_port=41565\n' > "$T/home/mcsm.conf"
export PATH="$T/bin:$PATH" MCSM_HOME="$T/home" MCSM_FW_ETC="$T/etc" MCSM_FW_RUN="$T/run" \
	MCSM_FW_UNITDIR="$T/units" MCSM_FW_FORCE_SYSTEMD=1 MCSM_FW_TIMEOUT=6 MCSM_SSHD_CONFIG="$T/sshd_config"
unset SSH_CONNECTION
S() { ip netns exec "$SRV" "$@"; }
M() { S "$ROOT/mcsm" "$@"; }
# Un serveur mcsm (port de jeu 41565, RCON 51565) ; pas besoin de le démarrer.
mkdir -p "$T/jar" && echo x > "$T/jar/server.jar"
"$ROOT/mcsm" create alpha --jar "$T/jar/server.jar" --java /bin/true --accept-eula >/dev/null

# Écoute sur les ports à tester dans la "machine en DMZ".
S python3 -c '
import socket, threading
def serve(p):
    s = socket.socket(); s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(("0.0.0.0", p)); s.listen(50)
    while True:
        c, _ = s.accept(); c.close()
for p in (2222, 41565, 51565, 8080):
    threading.Thread(target=serve, args=(p,), daemon=True).start()
threading.Event().wait()' &
disown
sleep 1
reach() { ip netns exec "$CLI" nc -z -w 2 10.99.0.1 "$1"; }
blocked() { ! reach "$1"; }

echo "== Sans pare-feu"
check "jeu 41565 joignable" reach 41565
check "RCON 51565 joignable (exposé !)" reach 51565

echo "== mcsm firewall apply"
check "état : non configuré (code 3)" bash -c "! '$ROOT/mcsm' firewall"
check "apply --yes" M firewall apply --yes
check "SSH 2222 joignable" reach 2222
check "jeu 41565 joignable" reach 41565
check "RCON 51565 bloqué" blocked 51565
check "port 8080 bloqué" blocked 8080
check "table inet mcsm chargée" bash -c "ip netns exec $SRV nft list table inet mcsm | grep -q 'policy drop'"
check "état : à jour (code 0)" "$ROOT/mcsm" firewall
check "service de démarrage installé" grep -q "ExecStart=.*nft -f $T/etc/firewall.nft" "$T/units/mcsm-firewall.service"
check "service activé" grep -q "enable mcsm-firewall.service" "$T/systemctl.log"
check "rien en attente après confirmation" bash -c "[ ! -e '$T/run/firewall.pending' ]"

echo "== Port ajouté à la main"
check "allow 8080" "$ROOT/mcsm" firewall allow 8080
check "état : à mettre à jour" bash -c "! '$ROOT/mcsm' firewall"
check "apply --yes" M firewall apply --yes
check "port 8080 joignable" reach 8080
check "RCON toujours bloqué" blocked 51565

echo "== Port UDP"
check "allow 19132/udp" "$ROOT/mcsm" firewall allow 19132/udp
check "apply --yes" M firewall apply --yes
check "règle UDP chargée" bash -c "ip netns exec $SRV nft list table inet mcsm | grep -q 'udp dport 19132 accept'"
"$ROOT/mcsm" firewall deny 19132/udp >/dev/null
check "deny 19132/udp + apply" M firewall apply --yes
check "règle UDP retirée" bash -c "! ip netns exec $SRV nft list table inet mcsm | grep -q 19132"

echo "== Refus de confirmer (réponse « n »)"
"$ROOT/mcsm" firewall deny 8080 >/dev/null
echo n | M firewall apply >/dev/null 2>&1
check "anciennes règles restaurées : 8080 de nouveau joignable" reach 8080

echo "== Sans réponse (connexion SSH perdue) : restauration automatique"
M firewall _apply --tcp 2222,41565 --udp "" --timeout 6 >/dev/null
check "nouvelles règles actives : 8080 bloqué" blocked 8080
check "restauration en attente" test -e "$T/run/firewall.pending"
sleep 8
check "après le délai : 8080 de nouveau joignable" reach 8080
check "plus rien en attente" bash -c "[ ! -e '$T/run/firewall.pending' ]"
check "confirmer trop tard renvoie 3" bash -c "M() { ip netns exec $SRV '$ROOT/mcsm' \"\$@\"; }; M firewall _confirm; [ \$? -eq 3 ]"

echo "== Sécurités"
check "liste de ports vide refusée" bash -c "! ip netns exec $SRV '$ROOT/mcsm' firewall _apply --tcp '' --udp ''"
check "règles inchangées après refus" reach 8080

echo "== Désactivation"
check "disable" M firewall disable
check "table supprimée" bash -c "! ip netns exec $SRV nft list table inet mcsm"
check "RCON de nouveau exposé" reach 51565
check "fichier de règles supprimé" bash -c "[ ! -e '$T/etc/firewall.nft' ]"
check "service retiré" bash -c "[ ! -e '$T/units/mcsm-firewall.service' ]"

echo "== Première activation puis annulation : retour à « aucun pare-feu »"
M firewall _apply --tcp 2222 --udp "" --timeout 30 >/dev/null
check "jeu bloqué (pas dans la liste)" blocked 41565
check "rollback" M firewall _rollback
check "table supprimée" bash -c "! ip netns exec $SRV nft list table inet mcsm"
check "jeu de nouveau joignable" reach 41565

echo
echo "Pare-feu : $pass OK, $fail échec(s)"
[ $fail -eq 0 ]
