#!/bin/bash
# Tests avec les vrais services (Modrinth, Fabric, NeoForge, Mojang) et de
# vrais serveurs Minecraft. Nécessite Internet, Java 21 et quelques Go de RAM.
#   make test-network
set -u
cd "$(dirname "$0")/.."
MCSM="$PWD/mcsm"
export MCSM_HOME="$(mktemp -d)" LANG=C.UTF-8
trap '"$MCSM" stop fab >/dev/null 2>&1; "$MCSM" stop neo >/dev/null 2>&1; rm -rf "$MCSM_HOME"' EXIT
printf 'lang=fr\nbackend=direct\nbase_port=46565\n' > "$MCSM_HOME/mcsm.conf"
pass=0; fail=0
check() { local d="$1"; shift; if "$@" >/dev/null 2>&1; then echo "  OK   $d"; pass=$((pass+1)); else echo "  FAIL $d"; fail=$((fail+1)); fi; }
wait_done() { for _ in $(seq 120); do grep -q "Done (" "$MCSM_HOME/servers/$1/logs/latest.log" 2>/dev/null && return 0; sleep 2; done; return 1; }
MC=1.21.1

echo "== Fabric $MC"
check "create --fabric" "$MCSM" create fab --fabric $MC --memory 2048 --accept-eula
check "mods search" bash -c "'$MCSM' mods fab search lithium | grep -q '^lithium '"
check "mods add lithium" "$MCSM" mods fab add lithium
check "mods add appleskin (+ Fabric API en dépendance)" bash -c "'$MCSM' mods fab add appleskin | grep -q 'Fabric API'"
check "mod client refusé (sodium)" bash -c "! '$MCSM' mods fab add sodium"
check "list : 3 mods identifiés" bash -c "[ \$('$MCSM' mods fab list | grep -c Modrinth) -eq 3 ]"
check "disable / enable" bash -c "'$MCSM' mods fab disable appleskin && ls '$MCSM_HOME/servers/fab/mods' | grep -q disabled && '$MCSM' mods fab enable appleskin"
check "export .mrpack" "$MCSM" mods fab export
check "start" "$MCSM" start fab
check "serveur prêt" wait_done fab
check "mods chargés" grep -q "Loading [0-9]* mods" "$MCSM_HOME/servers/fab/logs/latest.log"
check "RCON (vrai serveur)" bash -c "'$MCSM' cmd fab list | grep -q 'players online'"
check "modification refusée serveur démarré" bash -c "! '$MCSM' mods fab remove lithium"
check "stop" "$MCSM" stop fab
F=$(ls "$MCSM_HOME"/exports/*.mrpack | head -1)
check "import du modpack exporté" "$MCSM" create imp --modpack "$F" --memory 2048 --accept-eula
check "mêmes mods après import" bash -c "[ \$('$MCSM' mods imp list | grep -c Modrinth) -eq 3 ]"

echo "== NeoForge $MC"
check "create --neoforge" "$MCSM" create neo --neoforge $MC --memory 3072 --accept-eula
check "mods add jei (+ dépendance)" "$MCSM" mods neo add jei
check "start" "$MCSM" start neo
check "serveur prêt" wait_done neo
check "JEI chargé" grep -qi "jei" "$MCSM_HOME/servers/neo/logs/latest.log"
check "RCON" bash -c "'$MCSM' cmd neo list | grep -q 'players online'"
check "stop" "$MCSM" stop neo

echo
echo "Réseau : $pass OK, $fail échec(s)"
[ $fail -eq 0 ]
