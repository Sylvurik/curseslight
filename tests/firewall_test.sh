#!/bin/bash
# Test réel du pare-feu de curseslight, dans des espaces réseau isolés :
#   curseslight-srv (la machine en DMZ, 10.99.0.1)  <-- veth -->  curseslight-cli (Internet, 10.99.0.2)
# Ne touche pas au réseau de la machine. Nécessite root, ip (iproute2) et nft.
set -u
cd "$(dirname "$0")/.."
ROOT=$PWD
if [ "$(id -u)" != 0 ] || ! command -v ip >/dev/null || ! command -v nft >/dev/null; then
	echo "Test pare-feu ignoré (root, ip et nft nécessaires)."
	exit 0
fi
T="$(mktemp -d)"
SRV=curseslight-srv-$$; CLI=curseslight-cli-$$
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
printf 'lang=fr\nbackend=direct\nbase_port=41565\n' > "$T/home/curseslight.conf"
mkdir -p "$T/legacy"
export CSL_FW_LEGACY_ETC="$T/legacy" PATH="$T/bin:$PATH" CURSESLIGHT_HOME="$T/home" CSL_FW_ETC="$T/etc" CSL_FW_RUN="$T/run" \
	CSL_FW_UNITDIR="$T/units" CSL_FW_FORCE_SYSTEMD=1 CSL_FW_TIMEOUT=6 CSL_SSHD_CONFIG="$T/sshd_config"
unset SSH_CONNECTION
S() { ip netns exec "$SRV" "$@"; }
M() { S "$ROOT/curseslight" "$@"; }
# Un serveur curseslight (port de jeu 41565, RCON 51565) ; pas besoin de le démarrer.
mkdir -p "$T/jar" && echo x > "$T/jar/server.jar"
"$ROOT/curseslight" create alpha --jar "$T/jar/server.jar" --java /bin/true --accept-eula >/dev/null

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

echo "== curseslight firewall apply"
check "état : non configuré (code 3)" bash -c "! '$ROOT/curseslight' firewall"
check "apply --yes" M firewall apply --yes
check "SSH 2222 joignable" reach 2222
check "jeu 41565 joignable" reach 41565
check "RCON 51565 bloqué" blocked 51565
check "port 8080 bloqué" blocked 8080
check "table inet curseslight chargée" bash -c "ip netns exec $SRV nft list table inet curseslight | grep -q 'policy drop'"
check "état : à jour (code 0)" "$ROOT/curseslight" firewall
check "service de démarrage installé" grep -q "ExecStart=.*nft -f $T/etc/firewall.nft" "$T/units/curseslight-firewall.service"
check "service activé" grep -q "enable curseslight-firewall.service" "$T/systemctl.log"
check "rien en attente après confirmation" bash -c "[ ! -e '$T/run/firewall.pending' ]"

echo "== Port ajouté à la main"
check "allow 8080" "$ROOT/curseslight" firewall allow 8080
check "état : à mettre à jour" bash -c "! '$ROOT/curseslight' firewall"
check "apply --yes" M firewall apply --yes
check "port 8080 joignable" reach 8080
check "RCON toujours bloqué" blocked 51565

echo "== Port UDP"
check "allow 19132/udp" "$ROOT/curseslight" firewall allow 19132/udp
check "apply --yes" M firewall apply --yes
check "règle UDP chargée" bash -c "ip netns exec $SRV nft list table inet curseslight | grep -q 'udp dport 19132 accept'"
"$ROOT/curseslight" firewall deny 19132/udp >/dev/null
check "deny 19132/udp + apply" M firewall apply --yes
check "règle UDP retirée" bash -c "! ip netns exec $SRV nft list table inet curseslight | grep -q 19132"

echo "== Refus de confirmer (réponse « n »)"
"$ROOT/curseslight" firewall deny 8080 >/dev/null
echo n | M firewall apply >/dev/null 2>&1
check "anciennes règles restaurées : 8080 de nouveau joignable" reach 8080

echo "== Sans réponse (connexion SSH perdue) : restauration automatique"
M firewall _apply --tcp 2222,41565 --udp "" --timeout 6 >/dev/null
check "nouvelles règles actives : 8080 bloqué" blocked 8080
check "restauration en attente" test -e "$T/run/firewall.pending"
sleep 8
check "après le délai : 8080 de nouveau joignable" reach 8080
check "plus rien en attente" bash -c "[ ! -e '$T/run/firewall.pending' ]"
check "confirmer trop tard renvoie 3" bash -c "M() { ip netns exec $SRV '$ROOT/curseslight' \"\$@\"; }; M firewall _confirm; [ \$? -eq 3 ]"

echo "== Sécurités"
check "liste de ports vide refusée" bash -c "! ip netns exec $SRV '$ROOT/curseslight' firewall _apply --tcp '' --udp ''"
check "règles inchangées après refus" reach 8080

echo "== Ancien pare-feu « mcsm » (avant le renommage)"
M firewall disable >/dev/null
printf '# mcsm-firewall tcp=2222 udp=\ntable inet mcsm\ndelete table inet mcsm\ntable inet mcsm {\n\tchain input {\n\t\ttype filter hook input priority filter; policy drop;\n\t\tiif "lo" accept\n\t\ttcp dport { 2222 } accept\n\t}\n}\n' > "$T/legacy/firewall.nft"
touch "$T/units/mcsm-firewall.service"
S nft -f "$T/legacy/firewall.nft"
check "ancienne table active : jeu bloqué" blocked 41565
check "état : à mettre à jour" bash -c "! '$ROOT/curseslight' firewall"
M firewall _apply --tcp 2222,41565 --udp "" --timeout 30 >/dev/null
check "ancienne table gardée tant que non confirmé" bash -c "ip netns exec $SRV nft list table inet mcsm"
check "annulation : ancienne table toujours là" bash -c "ip netns exec $SRV '$ROOT/curseslight' firewall _rollback && ip netns exec $SRV nft list table inet mcsm"
check "apply --yes (confirmé)" M firewall apply --yes
check "ancienne table supprimée" bash -c "! ip netns exec $SRV nft list table inet mcsm"
check "anciens fichiers supprimés" bash -c "[ ! -e '$T/legacy/firewall.nft' ] && [ ! -e '$T/units/mcsm-firewall.service' ]"
check "jeu joignable" reach 41565
check "SSH joignable" reach 2222

echo "== Désactivation"
check "disable" M firewall disable
check "table supprimée" bash -c "! ip netns exec $SRV nft list table inet curseslight"
check "RCON de nouveau exposé" reach 51565
check "fichier de règles supprimé" bash -c "[ ! -e '$T/etc/firewall.nft' ]"
check "service retiré" bash -c "[ ! -e '$T/units/curseslight-firewall.service' ]"

echo "== Première activation puis annulation : retour à « aucun pare-feu »"
M firewall _apply --tcp 2222 --udp "" --timeout 30 >/dev/null
check "jeu bloqué (pas dans la liste)" blocked 41565
check "rollback" M firewall _rollback
check "table supprimée" bash -c "! ip netns exec $SRV nft list table inet curseslight"
check "jeu de nouveau joignable" reach 41565

echo
echo "Pare-feu : $pass OK, $fail échec(s)"
[ $fail -eq 0 ]
