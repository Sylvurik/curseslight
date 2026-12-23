#!/bin/bash
# Tests avec les vrais services (Modrinth, Fabric, NeoForge, Mojang) et de
# vrais serveurs Minecraft. Nécessite Internet, Java 21 et quelques Go de RAM.
#   make test-network
set -u
cd "$(dirname "$0")/.."
CSL="$PWD/curseslight"
export CURSESLIGHT_HOME="$(mktemp -d)" LANG=C.UTF-8
trap '"$CSL" stop fab >/dev/null 2>&1; "$CSL" stop neo >/dev/null 2>&1; rm -rf "$CURSESLIGHT_HOME"' EXIT
printf 'lang=fr\nbackend=direct\nbase_port=46565\n' > "$CURSESLIGHT_HOME/curseslight.conf"
pass=0; fail=0
check() { local d="$1"; shift; if "$@" >/dev/null 2>&1; then echo "  OK   $d"; pass=$((pass+1)); else echo "  FAIL $d"; fail=$((fail+1)); fi; }
wait_done() { for _ in $(seq 120); do grep -q "Done (" "$CURSESLIGHT_HOME/servers/$1/logs/latest.log" 2>/dev/null && return 0; sleep 2; done; return 1; }
MC=1.21.1

echo "== Fabric $MC"
check "create --fabric" "$CSL" create fab --fabric $MC --memory 2048 --accept-eula
check "mods search" bash -c "'$CSL' mods fab search lithium | grep -q '^lithium '"
check "mods add lithium" "$CSL" mods fab add lithium
check "mods add appleskin (+ Fabric API en dépendance)" bash -c "'$CSL' mods fab add appleskin | grep -q 'Fabric API'"
check "mod client refusé (sodium)" bash -c "! '$CSL' mods fab add sodium"
check "list : 3 mods identifiés" bash -c "[ \$('$CSL' mods fab list | grep -c Modrinth) -eq 3 ]"
check "disable / enable" bash -c "'$CSL' mods fab disable appleskin && ls '$CURSESLIGHT_HOME/servers/fab/mods' | grep -q disabled && '$CSL' mods fab enable appleskin"
check "export .mrpack" "$CSL" mods fab export
check "start" "$CSL" start fab
check "serveur prêt" wait_done fab
check "mods chargés" grep -q "Loading [0-9]* mods" "$CURSESLIGHT_HOME/servers/fab/logs/latest.log"
check "RCON (vrai serveur)" bash -c "'$CSL' cmd fab list | grep -q 'players online'"
check "modification refusée serveur démarré" bash -c "! '$CSL' mods fab remove lithium"
check "stop" "$CSL" stop fab
F=$(ls "$CURSESLIGHT_HOME"/exports/*.mrpack | head -1)
check "import du modpack exporté" "$CSL" create imp --modpack "$F" --memory 2048 --accept-eula
check "mêmes mods après import" bash -c "[ \$('$CSL' mods imp list | grep -c Modrinth) -eq 3 ]"

echo "== NeoForge $MC"
check "create --neoforge" "$CSL" create neo --neoforge $MC --memory 3072 --accept-eula
check "mods add jei (+ dépendance)" "$CSL" mods neo add jei
check "start" "$CSL" start neo
check "serveur prêt" wait_done neo
check "JEI chargé" grep -qi "jei" "$CURSESLIGHT_HOME/servers/neo/logs/latest.log"
check "RCON" bash -c "'$CSL' cmd neo list | grep -q 'players online'"
check "stop" "$CSL" stop neo

echo
echo "Réseau : $pass OK, $fail échec(s)"
[ $fail -eq 0 ]
