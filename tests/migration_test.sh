#!/bin/bash
# Migration depuis l'ancien nom (mcsm) : dossier ~/.mcsm, fichiers mcsm.conf,
# serveur lancé par l'ancienne version (mode direct) et ancienne unité
# systemd mcsm-<nom>.service (simulée avec un faux systemctl).
set -u
cd "$(dirname "$0")/.."
ROOT=$PWD
CSL="$ROOT/curseslight"
JAR="$ROOT/tests/build/fake-server.jar"
T="$(mktemp -d)"
export HOME="$T" LANG=C.UTF-8
unset CURSESLIGHT_HOME MCSM_HOME XDG_CONFIG_HOME
trap 'pkill -f "$T/" 2>/dev/null; rm -rf "$T"' EXIT
pass=0; fail=0
check() { local d="$1"; shift; if "$@" >/dev/null 2>&1; then echo "  OK   $d"; pass=$((pass+1)); else echo "  FAIL $d"; fail=$((fail+1)); fi; }
wait_for() { local t=$1; shift; for _ in $(seq $((t*5))); do "$@" >/dev/null 2>&1 && return 0; sleep 0.2; done; return 1; }
[ -f "$JAR" ] || { echo "Lancez d'abord make test (faux serveur)"; exit 1; }

echo "== Installation « mcsm » simulée, serveur en marche"
O="$T/.mcsm"; V="$O/servers/vieux"
mkdir -p "$V" "$O/backups/vieux" "$O/cache"
printf 'lang=fr\nbackend=direct\nbase_port=47565\n' > "$O/mcsm.conf"
cp "$JAR" "$V/server.jar"
echo "eula=true" > "$V/eula.txt"
cat > "$V/mcsm.conf" <<EOF
type=vanilla
mc_version=1.21.1
launch=jar:server.jar
java=$(command -v java)
memory_mb=512
port=47565
rcon_port=57565
rcon_password=secretsecretsecret
EOF
printf 'server-port=47565\nenable-rcon=true\nrcon.port=57565\nrcon.password=secretsecretsecret\n' > "$V/server.properties"
printf '#!/bin/sh\ncd "$(dirname "$0")" || exit 1\nexec java -Xmx512M -jar server.jar nogui\n' > "$V/mcsm-start.sh"
cat > "$V/mcsm-run.sh" <<'EOF'
#!/bin/sh
cd "$(dirname "$0")" || exit 1
echo $$ > .mcsm.pid
mkdir -p logs
trap 'kill -TERM $child 2>/dev/null; wait $child; echo 143 > .mcsm.exit; rm -f .mcsm.pid; exit 0' TERM
while :; do
  ./mcsm-start.sh >> logs/mcsm-console.log 2>&1 &
  child=$!
  wait $child
  code=$?
  echo $code > .mcsm.exit
  if [ $code -eq 0 ] || [ $code -eq 143 ]; then break; fi
  break
done
rm -f .mcsm.pid
EOF
chmod +x "$V"/*.sh
(cd "$V" && setsid sh ./mcsm-run.sh </dev/null >/dev/null 2>&1 &)
wait_for 30 grep -q "Done (" "$V/logs/latest.log"

echo "== Premier lancement de curseslight"
check "liste : le serveur est vu en ligne" bash -c "'$CSL' list | grep vieux | grep -q 'en ligne'"
check "~/.curseslight est un dossier" test -d "$T/.curseslight" -a ! -L "$T/.curseslight"
check "~/.mcsm est devenu un lien" test -L "$T/.mcsm"
check "configuration globale renommée" test -f "$T/.curseslight/curseslight.conf"
check "configuration du serveur renommée" test -f "$T/.curseslight/servers/vieux/curseslight.conf"
check "plus de mcsm.conf" test ! -e "$T/.curseslight/servers/vieux/mcsm.conf"
check "RCON avec l'ancienne configuration" bash -c "'$CSL' cmd vieux list | grep -q 'players online'"
check "sauvegarde à chaud" "$CSL" backup vieux
check "arrêt du serveur lancé par mcsm" "$CSL" stop vieux
check "serveur arrêté" bash -c "! '$CSL' status vieux"
check "redémarrage sous le nouveau nom" "$CSL" start vieux
check "nouveau script de lancement" wait_for 10 test -e "$T/.curseslight/servers/vieux/.curseslight.pid"
check "en ligne" wait_for 30 "$CSL" cmd vieux list
check "arrêt" "$CSL" stop vieux

echo "== Ancienne unité systemd (faux systemctl)"
mkdir -p "$T/bin" "$T/state" "$T/.config/systemd/user"
cat > "$T/bin/systemctl" <<EOF
#!/bin/sh
echo "\$*" >> "$T/systemctl.log"
[ "\$1" = --user ] && shift
case "\$1" in
  show-environment) exit 0;;
  is-active) [ -e "$T/state/\$3" ]; exit \$?;;
  start) touch "$T/state/\$2";;
  stop) rm -f "$T/state/\$2";;
  --no-block) [ "\$2" = stop ] && rm -f "$T/state/\$3";;
  show) if [ -e "$T/state/\$2" ]; then echo ActiveState=active; else echo ActiveState=inactive; fi; echo SubState=x; echo MainPID=0;;
esac
exit 0
EOF
chmod +x "$T/bin/systemctl"
printf 'lang=fr\nbackend=systemd\nbase_port=47565\n' > "$T/.curseslight/curseslight.conf"
U="$T/.config/systemd/user"
printf '[Service]\nExecStart=%s/.mcsm/servers/vieux/mcsm-start.sh\n' "$T" > "$U/mcsm-vieux.service"
touch "$U/mcsm-backup-vieux.timer" "$U/mcsm-backup-vieux.service" "$T/state/mcsm-vieux.service"
export PATH="$T/bin:$PATH"
check "état lu sur l'ancienne unité (active)" bash -c "'$CSL' status vieux | grep -q 'en ligne'"
check "pas de nouvelle unité tant que l'ancienne tourne" bash -c "'$CSL' list >/dev/null; [ ! -e '$U/curseslight-vieux.service' ]"
check "arrêt via l'ancienne unité" "$CSL" stop vieux
check "ancienne unité arrêtée" grep -q "stop mcsm-vieux.service" "$T/systemctl.log"
check "anciennes unités supprimées" bash -c "[ ! -e '$U/mcsm-vieux.service' ] && [ ! -e '$U/mcsm-backup-vieux.timer' ]"
check "nouvelle unité installée" grep -q "curseslight-start.sh" "$U/curseslight-vieux.service"
check "démarrage via la nouvelle unité" bash -c "'$CSL' start vieux && grep -q 'start curseslight-vieux.service' '$T/systemctl.log'"

echo
echo "Migration : $pass OK, $fail échec(s)"
[ $fail -eq 0 ]
