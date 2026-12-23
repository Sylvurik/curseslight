#!/bin/bash
# Tests de bout en bout de curseslight avec un faux serveur Minecraft (tests/FakeServer.java).
# N'utilise ni le réseau ni systemd (mode "direct"), dans un dossier temporaire.
set -u
cd "$(dirname "$0")/.."
ROOT=$PWD
MCSM="$ROOT/curseslight"
BUILD="$ROOT/tests/build"
export CURSESLIGHT_HOME="$(mktemp -d)"
export LANG=C.UTF-8
trap 'pkill -f "$CURSESLIGHT_HOME" 2>/dev/null; rm -rf "$CURSESLIGHT_HOME"' EXIT

pass=0; fail=0
ok()   { echo "  OK   $*"; pass=$((pass+1)); }
ko()   { echo "  FAIL $*"; fail=$((fail+1)); }
check() { local d="$1"; shift; if "$@" >/dev/null 2>&1; then ok "$d"; else ko "$d"; fi; }
wait_for() { # wait_for <secondes> <commande...>
	local t=$1; shift
	for _ in $(seq $((t*5))); do "$@" >/dev/null 2>&1 && return 0; sleep 0.2; done
	return 1
}

echo "== Compilation du faux serveur"
mkdir -p "$BUILD/classes"
javac -d "$BUILD/classes" tests/FakeServer.java 2>/dev/null || { echo "javac indisponible"; exit 1; }
printf 'Main-Class: FakeServer\n' > "$BUILD/manifest.txt"
jar cfm "$BUILD/fake-server.jar" "$BUILD/manifest.txt" -C "$BUILD/classes" . || exit 1

mkdir -p "$CURSESLIGHT_HOME"
printf 'lang=fr\nbackend=direct\nbase_port=41565\nbackup_keep=3\n' > "$CURSESLIGHT_HOME/curseslight.conf"
JAVA=$(command -v java)

echo "== Création"
check "create refuse sans --accept-eula" bash -c "! '$MCSM' create alpha --jar '$BUILD/fake-server.jar'"
check "create alpha" "$MCSM" create alpha --jar "$BUILD/fake-server.jar" --memory 512 --java "$JAVA" --accept-eula
check "create beta"  "$MCSM" create beta  --jar "$BUILD/fake-server.jar" --memory 512 --java "$JAVA" --accept-eula
check "nom invalide refusé" bash -c "! '$MCSM' create 'a/b' --jar '$BUILD/fake-server.jar' --accept-eula"
check "doublon refusé" bash -c "! '$MCSM' create alpha --jar '$BUILD/fake-server.jar' --accept-eula"
A="$CURSESLIGHT_HOME/servers/alpha"; B="$CURSESLIGHT_HOME/servers/beta"
check "eula.txt" grep -q 'eula=true' "$A/eula.txt"
check "ports différents" bash -c "grep -q '^port=41565' '$A/curseslight.conf' && grep -q '^port=41566' '$B/curseslight.conf'"
check "rcon dans server.properties" bash -c "grep -q 'enable-rcon=true' '$A/server.properties' && grep -q 'rcon.port=51565' '$A/server.properties'"
check "curseslight.conf en 0600" bash -c "[ \$(stat -c %a '$A/curseslight.conf') = 600 ]"

echo "== Démarrage de deux serveurs"
check "start alpha" "$MCSM" start alpha
check "start beta" "$MCSM" start beta
check "alpha en ligne (RCON)" wait_for 30 "$MCSM" cmd alpha list
check "beta en ligne (RCON)" wait_for 30 "$MCSM" cmd beta list
check "status alpha = 0" "$MCSM" status alpha
"$MCSM" list
check "list affiche les joueurs" bash -c "'$MCSM' list | grep alpha | grep -q '2/20'"

echo "== Commandes RCON"
check "list" bash -c "'$MCSM' cmd alpha list | grep -q 'There are 2 of a max of 20 players online: Alice, Bob'"
check "réponse découpée (help > 4096 o)" bash -c "[ \$('$MCSM' cmd alpha help | grep -c '^/command') -eq 300 ]"
check "say + slash initial" bash -c "'$MCSM' cmd alpha /say Bonjour à tous && grep -q 'Bonjour à tous' '$A/logs/latest.log'"
check "op" bash -c "'$MCSM' cmd alpha op Carol | grep -q 'Made Carol' && grep -q Carol '$A/ops.json'"
check "whitelist add" bash -c "'$MCSM' cmd alpha whitelist add Dave && grep -q Dave '$A/whitelist.json'"
check "commandes séparées par serveur" bash -c "! grep -q Carol '$B/ops.json'"

echo "== Sauvegarde à chaud"
check "backup alpha (serveur en marche)" "$MCSM" backup alpha test
BK=$(ls "$CURSESLIGHT_HOME/backups/alpha/"*.tar.gz 2>/dev/null | head -1)
check "archive créée" test -f "$BK"
check "archive contient le monde" bash -c "tar -tzf '$BK' | grep -q 'world/level.dat'"
check "monde sauvegardé (save-all)" bash -c "tar -xzOf '$BK' world/level.dat | grep -q saved"
"$MCSM" backups alpha
for i in 1 2 3; do sleep 1; "$MCSM" backup alpha >/dev/null; done
check "rotation (3 gardées)" bash -c "[ \$(ls '$CURSESLIGHT_HOME/backups/alpha/' | wc -l) -eq 3 ]"
check "restore refusé serveur démarré" bash -c "! '$MCSM' restore alpha \$(ls '$CURSESLIGHT_HOME/backups/alpha/' | head -1)"

echo "== Arrêt"
check "stop alpha" "$MCSM" stop alpha
check "alpha arrêté" bash -c "! '$MCSM' status alpha"
check "arrêt propre (log)" grep -q 'Stopping server' "$A/logs/latest.log"
java_in() { for p in $(pgrep -x java); do [ "$(readlink /proc/$p/cwd)" = "$1" ] && return 0; done; return 1; }
check "plus de java dans alpha" bash -c "$(declare -f java_in); ! java_in '$A'"
check "java de beta toujours là" bash -c "$(declare -f java_in); java_in '$B'"
check "beta toujours en ligne" "$MCSM" cmd beta list

echo "== Restauration"
BK=$(ls -t "$CURSESLIGHT_HOME/backups/alpha/"*.tar.gz | head -1)
SAVED=$(tar -xzOf "$BK" world/level.dat)
echo "corrompu" > "$A/world/level.dat"
check "restore" "$MCSM" restore alpha "$(basename "$BK")"
check "monde restauré" bash -c "[ \"\$(cat '$A/world/level.dat')\" = '$SAVED' ]"
check "sauvegarde pre-restore créée" bash -c "ls '$CURSESLIGHT_HOME/backups/alpha/' | grep -q pre-restore"

echo "== Redémarrage automatique après crash"
"$MCSM" stop beta >/dev/null
FAKE_CRASH_AFTER=2 "$MCSM" start beta >/dev/null
check "beta a planté puis redémarré" wait_for 40 bash -c "[ \$(ls '$B/logs/' | wc -l) -ge 3 ]"
check "beta de nouveau joignable" wait_for 30 "$MCSM" cmd beta list
"$MCSM" stop beta >/dev/null
check "beta arrêté" bash -c "! '$MCSM' status beta"

echo "== Divers"
check "info" "$MCSM" info
check "anglais" bash -c "'$MCSM' --lang en list | grep -q NAME"
check "java" bash -c "'$MCSM' java | grep -q Java"

echo
echo "Résultat : $pass OK, $fail échec(s)"
[ $fail -eq 0 ]
