/* curseslight - gestionnaire de serveurs Minecraft
 * service.c : lancement des serveurs en arrière-plan (systemd ou direct).
 */
#define _GNU_SOURCE
#include "service.h"

#include <errno.h>
#include <fcntl.h>
#include <pwd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "config.h"
#include "i18n.h"
#include "sysinfo.h"

static int g_systemd = -1;

int svc_use_systemd(void)
{
	if (g_systemd >= 0)
		return g_systemd;
	if (!strcmp(g_conf.backend, "direct")) {
		g_systemd = 0;
	} else {
		const char *argv[] = {"systemctl", "--user", "show-environment", NULL};
		int ok = run_cmd(argv, NULL, NULL, 0) == 0;
		g_systemd = ok;
		if (!ok && !strcmp(g_conf.backend, "systemd"))
			fprintf(stderr, "curseslight: systemctl --user indisponible, mode direct utilisé\n");
	}
	return g_systemd;
}

const char *svc_backend_name(void)
{
	return svc_use_systemd() ? "systemd --user" : _(M_BACKEND_DIRECT);
}

int svc_linger(void)
{
	if (!svc_use_systemd())
		return -1;
	struct passwd *pw = getpwuid(getuid());
	if (!pw)
		return -1;
	const char *argv[] = {"loginctl", "show-user", pw->pw_name, "-p", "Linger", "--value", NULL};
	char *out = NULL;
	int rc = run_cmd(argv, NULL, &out, 0);
	int r = -1;
	if (rc == 0 && out) {
		trim(out);
		r = !strcmp(out, "yes");
	}
	free(out);
	return r;
}

static int systemctl(const char *a1, const char *a2, const char *a3, const char *a4, char *err, size_t errlen)
{
	const char *argv[8] = {"systemctl", "--user"};
	int i = 2;
	if (a1)
		argv[i++] = a1;
	if (a2)
		argv[i++] = a2;
	if (a3)
		argv[i++] = a3;
	if (a4)
		argv[i++] = a4;
	argv[i] = NULL;
	char *out = NULL;
	int rc = run_cmd(argv, NULL, &out, 1);
	if (rc != 0 && err) {
		if (out)
			trim(out);
		snprintf(err, errlen, "systemctl %s %s : %s", a1 ? a1 : "", a2 ? a2 : "", out && *out ? out : "?");
	}
	free(out);
	return rc == 0 ? 0 : -1;
}

/* ---- Ancien nom (mcsm) ----
 * Un serveur lancé avant le renommage tourne sous mcsm-<nom>.service. On
 * continue de piloter cette unité tant qu'elle est active, puis on la
 * remplace par curseslight-<nom>.service dès que le serveur est arrêté. */
static int legacy_unit_present(const Server *s)
{
	char p[PATH_MAX];
	snprintf(p, sizeof(p), "%s/mcsm-%s.service", g_paths.unitdir, s->name);
	return file_exists(p);
}

static void unit_name(const Server *s, char *out, size_t len)
{
	snprintf(out, len, "%s-%s.service", legacy_unit_present(s) ? "mcsm" : "curseslight", s->name);
}

static int unit_active(const char *unit)
{
	const char *argv[] = {"systemctl", "--user", "is-active", "--quiet", unit, NULL};
	return run_cmd(argv, NULL, NULL, 0) == 0;
}

/* Retire les anciennes unités mcsm-* d'un serveur arrêté. 1 si migré. */
static int migrate_legacy_units(const Server *s)
{
	if (!legacy_unit_present(s))
		return 0;
	char unit[128], timer[128], p[PATH_MAX];
	snprintf(unit, sizeof(unit), "mcsm-%s.service", s->name);
	if (unit_active(unit))
		return 0; /* encore en marche : on attend son arrêt */
	snprintf(timer, sizeof(timer), "mcsm-backup-%s.timer", s->name);
	systemctl("disable", "--now", timer, NULL, NULL, 0);
	systemctl("disable", unit, NULL, NULL, NULL, 0);
	const char *files[] = {"mcsm-%s.service", "mcsm-backup-%s.timer", "mcsm-backup-%s.service"};
	for (size_t i = 0; i < ARRAY_LEN(files); i++) {
		char f[128];
		snprintf(f, sizeof(f), files[i], s->name);
		snprintf(p, sizeof(p), "%s/%s", g_paths.unitdir, f);
		unlink(p);
	}
	systemctl("daemon-reload", NULL, NULL, NULL, NULL, 0);
	systemctl("reset-failed", unit, NULL, NULL, NULL, 0);
	/* L'ancien script de lancement ne sert plus. */
	snprintf(p, sizeof(p), "%s/mcsm-start.sh", s->dir);
	unlink(p);
	return 1;
}

/* Écrit un fichier seulement si son contenu change. Renvoie 1 si modifié. */
static int write_if_changed(const char *path, const char *content)
{
	char *old = read_file(path, NULL);
	int same = old && !strcmp(old, content);
	free(old);
	if (same)
		return 0;
	if (write_file(path, content, strlen(content), 0644) < 0)
		return -1;
	return 1;
}

static const char *calendar_for(const char *sched)
{
	if (!strcmp(sched, "hourly"))
		return "hourly";
	if (!strcmp(sched, "daily"))
		return "*-*-* 04:00:00";
	if (!strcmp(sched, "weekly"))
		return "Mon *-*-* 04:00:00";
	return NULL;
}

int svc_install(const Server *s, char *err, size_t errlen)
{
	if (!svc_use_systemd())
		return 0;
	migrate_legacy_units(s);
	if (legacy_unit_present(s))
		return 0; /* ancienne unité encore active : installée à son arrêt */
	if (mkdir_p(g_paths.unitdir, 0755) < 0) {
		snprintf(err, errlen, "%s: %s", g_paths.unitdir, strerror(errno));
		return -1;
	}
	char unit[128], path[PATH_MAX], buf[4096];
	unit_name(s, unit, sizeof(unit));
	snprintf(path, sizeof(path), "%s/%s", g_paths.unitdir, unit);
	snprintf(buf, sizeof(buf),
		 "# Généré par curseslight - ne pas modifier à la main\n"
		 "[Unit]\n"
		 "Description=Minecraft server %s (curseslight)\n"
		 "StartLimitIntervalSec=600\n"
		 "StartLimitBurst=5\n"
		 "\n"
		 "[Service]\n"
		 "Type=simple\n"
		 "WorkingDirectory=%s\n"
		 "ExecStart=\"%s/curseslight-start.sh\"\n"
		 "Restart=%s\n"
		 "RestartSec=10\n"
		 "KillSignal=SIGTERM\n"
		 "TimeoutStopSec=120\n"
		 "SuccessExitStatus=0 143\n"
		 "StandardInput=null\n"
		 "\n"
		 "[Install]\n"
		 "WantedBy=default.target\n",
		 s->name, s->dir, s->dir, s->autorestart ? "on-failure" : "no");
	int changed = write_if_changed(path, buf);
	if (changed < 0) {
		snprintf(err, errlen, "%s: %s", path, strerror(errno));
		return -1;
	}

	/* Timer de sauvegarde automatique. */
	char tsvc[PATH_MAX], ttim[PATH_MAX], tname[128];
	snprintf(tname, sizeof(tname), "curseslight-backup-%s.timer", s->name);
	snprintf(tsvc, sizeof(tsvc), "%s/curseslight-backup-%s.service", g_paths.unitdir, s->name);
	snprintf(ttim, sizeof(ttim), "%s/%s", g_paths.unitdir, tname);
	const char *cal = calendar_for(s->backup_schedule);
	if (cal) {
		snprintf(buf, sizeof(buf),
			 "# Généré par curseslight - ne pas modifier à la main\n"
			 "[Unit]\n"
			 "Description=Backup of Minecraft server %s (curseslight)\n"
			 "\n"
			 "[Service]\n"
			 "Type=oneshot\n"
			 "Environment=\"CURSESLIGHT_HOME=%s\"\n"
			 "ExecStart=\"%s\" backup %s auto\n",
			 s->name, g_paths.home, self_exe(), s->name);
		int c1 = write_if_changed(tsvc, buf);
		snprintf(buf, sizeof(buf),
			 "# Généré par curseslight - ne pas modifier à la main\n"
			 "[Unit]\n"
			 "Description=Backup timer of Minecraft server %s (curseslight)\n"
			 "\n"
			 "[Timer]\n"
			 "OnCalendar=%s\n"
			 "Persistent=true\n"
			 "RandomizedDelaySec=300\n"
			 "\n"
			 "[Install]\n"
			 "WantedBy=timers.target\n",
			 s->name, cal);
		int c2 = write_if_changed(ttim, buf);
		if (c1 > 0 || c2 > 0)
			changed = 1;
	} else if (file_exists(ttim)) {
		systemctl("disable", "--now", tname, NULL, NULL, 0);
		unlink(ttim);
		unlink(tsvc);
		changed = 1;
	}

	if (changed && systemctl("daemon-reload", NULL, NULL, NULL, err, errlen) < 0)
		return -1;
	if (cal && systemctl("enable", "--now", tname, NULL, err, errlen) < 0)
		return -1;
	if (systemctl(s->autostart ? "enable" : "disable", unit, NULL, NULL, err, errlen) < 0)
		return -1;
	return 0;
}

int svc_uninstall(const Server *s)
{
	if (!svc_use_systemd())
		return 0;
	char unit[128], tname[128], p[PATH_MAX];
	if (legacy_unit_present(s)) {
		snprintf(unit, sizeof(unit), "mcsm-%s.service", s->name);
		systemctl("stop", unit, NULL, NULL, NULL, 0);
		migrate_legacy_units(s);
	}
	unit_name(s, unit, sizeof(unit));
	snprintf(tname, sizeof(tname), "curseslight-backup-%s.timer", s->name);
	systemctl("disable", "--now", tname, NULL, NULL, 0);
	systemctl("disable", "--now", unit, NULL, NULL, 0);
	snprintf(p, sizeof(p), "%s/%s", g_paths.unitdir, unit);
	unlink(p);
	snprintf(p, sizeof(p), "%s/%s", g_paths.unitdir, tname);
	unlink(p);
	snprintf(p, sizeof(p), "%s/curseslight-backup-%s.service", g_paths.unitdir, s->name);
	unlink(p);
	systemctl("daemon-reload", NULL, NULL, NULL, NULL, 0);
	systemctl("reset-failed", unit, NULL, NULL, NULL, 0);
	return 0;
}

/* ---------------- Mode direct ---------------- */

static void pidfile_path(const Server *s, char *out, size_t len)
{
	snprintf(out, len, "%s/.curseslight.pid", s->dir);
}

/* pid du script superviseur s'il tourne encore (nouveau ou ancien nom). */
static int direct_wrapper_pid(const Server *s)
{
	char p[PATH_MAX];
	pidfile_path(s, p, sizeof(p));
	char *d = read_file(p, NULL);
	if (!d) {
		snprintf(p, sizeof(p), "%s/.mcsm.pid", s->dir);
		d = read_file(p, NULL);
	}
	if (!d)
		return 0;
	int pid = atoi(d);
	free(d);
	if (pid <= 0 || kill(pid, 0) < 0)
		return 0;
	/* Vérifie qu'il s'agit bien de notre script (pid réutilisé ?). */
	char cp[64];
	snprintf(cp, sizeof(cp), "/proc/%d/cmdline", pid);
	size_t len = 0;
	char *cmd = read_file(cp, &len);
	int ours = 0;
	if (cmd) {
		for (size_t i = 0; i < len; i++)
			if (!cmd[i])
				cmd[i] = ' ';
		ours = strstr(cmd, "curseslight-run.sh") != NULL || strstr(cmd, "mcsm-run.sh") != NULL;
		free(cmd);
	}
	return ours ? pid : 0;
}

static int direct_start(const Server *s, char *err, size_t errlen)
{
	if (direct_wrapper_pid(s))
		return 0;
	char run[PATH_MAX], buf[2048];
	snprintf(run, sizeof(run), "%s/curseslight-run.sh", s->dir);
	snprintf(buf, sizeof(buf),
		 "#!/bin/sh\n"
		 "# Généré par curseslight (mode direct, sans systemd)\n"
		 "cd \"$(dirname \"$0\")\" || exit 1\n"
		 "echo $$ > .curseslight.pid\n"
		 "rm -f .curseslight.exit\n"
		 "mkdir -p logs\n"
		 "trap 'kill -TERM $child 2>/dev/null; wait $child; echo 143 > .curseslight.exit; rm -f .curseslight.pid; exit 0' TERM\n"
		 "fails=0\n"
		 "while :; do\n"
		 "  ./curseslight-start.sh >> logs/curseslight-console.log 2>&1 &\n"
		 "  child=$!\n"
		 "  wait $child\n"
		 "  code=$?\n"
		 "  echo $code > .curseslight.exit\n"
		 "  if [ $code -eq 0 ] || [ $code -eq 143 ]; then break; fi\n"
		 "  [ %d -eq 1 ] || break\n"
		 "  fails=$((fails+1)); [ $fails -ge 5 ] && break\n"
		 "  sleep 10\n"
		 "done\n"
		 "rm -f .curseslight.pid\n",
		 s->autorestart);
	if (write_file(run, buf, strlen(buf), 0755) < 0) {
		snprintf(err, errlen, "%s: %s", run, strerror(errno));
		return -1;
	}
	/* Double fork + setsid : le serveur survit à la fermeture de curseslight. */
	pid_t pid = fork();
	if (pid < 0) {
		snprintf(err, errlen, "fork: %s", strerror(errno));
		return -1;
	}
	if (pid == 0) {
		setsid();
		signal(SIGHUP, SIG_IGN);
		if (fork() != 0)
			_exit(0);
		int fd = open("/dev/null", O_RDWR);
		dup2(fd, 0);
		dup2(fd, 1);
		dup2(fd, 2);
		for (int i = 3; i < 1024; i++)
			close(i);
		if (chdir(s->dir) < 0)
			_exit(1);
		execl("/bin/sh", "sh", run, (char *)NULL);
		_exit(127);
	}
	waitpid(pid, NULL, 0);
	/* Laisse le temps au script d'écrire son pid. */
	for (int i = 0; i < 20 && !direct_wrapper_pid(s); i++)
		usleep(50000);
	return 0;
}

static int direct_stop(const Server *s, int wait)
{
	int w = direct_wrapper_pid(s);
	if (!w)
		return 0;
	kill(w, SIGTERM);
	if (!wait)
		return 0;
	for (int i = 0; i < 1200 && direct_wrapper_pid(s); i++)
		usleep(100000);
	w = direct_wrapper_pid(s);
	if (w) {
		int c = proc_first_child(w);
		if (c)
			kill(c, SIGKILL);
		kill(w, SIGKILL);
	}
	return 0;
}

static int direct_status(const Server *s, SvcStatus *st)
{
	int w = direct_wrapper_pid(s);
	if (!w) {
		char p[PATH_MAX];
		snprintf(p, sizeof(p), "%s/.curseslight.exit", s->dir);
		char *d = read_file(p, NULL);
		int code = d ? atoi(d) : 0;
		free(d);
		st->state = (code != 0 && code != 143) ? SVC_FAILED : SVC_STOPPED;
		return 0;
	}
	/* sh -> curseslight-start.sh (exec java) */
	int c = proc_first_child(w);
	char cp[64];
	snprintf(cp, sizeof(cp), "/proc/%d/comm", c);
	char *comm = c ? read_file(cp, NULL) : NULL;
	int sleeping = comm && str_starts(comm, "sleep");
	free(comm);
	if (!c || sleeping) { /* entre deux tentatives de redémarrage */
		st->state = SVC_RESTARTING;
		return 0;
	}
	st->state = SVC_RUNNING;
	st->pid = c;
	st->uptime = proc_uptime(c);
	return 0;
}

/* ---------------- Interface commune ---------------- */

static int prepare(const Server *s, char *err, size_t errlen)
{
	if (server_sync_properties(s) < 0 || server_write_start_script(s) < 0) {
		snprintf(err, errlen, "%s: %s", s->dir, strerror(errno));
		return -1;
	}
	return svc_install(s, err, errlen);
}

int svc_start(const Server *s, char *err, size_t errlen)
{
	if (prepare(s, err, errlen) < 0)
		return -1;
	if (!svc_use_systemd())
		return direct_start(s, err, errlen);
	char unit[128];
	unit_name(s, unit, sizeof(unit));
	systemctl("reset-failed", unit, NULL, NULL, NULL, 0);
	return systemctl("start", unit, NULL, NULL, err, errlen);
}

int svc_stop(const Server *s, int wait, char *err, size_t errlen)
{
	if (!svc_use_systemd())
		return direct_stop(s, wait);
	char unit[128];
	unit_name(s, unit, sizeof(unit));
	int rc = systemctl(wait ? "stop" : "--no-block", wait ? unit : "stop", wait ? NULL : unit, NULL, err, errlen);
	if (rc == 0 && wait && migrate_legacy_units(s))
		svc_install(s, err, errlen);
	return rc;
}

int svc_restart(const Server *s, char *err, size_t errlen)
{
	/* Ancienne unité en marche : on l'arrête pour redémarrer sous le nouveau nom. */
	if (svc_use_systemd() && legacy_unit_present(s)) {
		char unit[128];
		snprintf(unit, sizeof(unit), "mcsm-%s.service", s->name);
		if (systemctl("stop", unit, NULL, NULL, err, errlen) < 0)
			return -1;
		return svc_start(s, err, errlen);
	}
	if (prepare(s, err, errlen) < 0)
		return -1;
	if (!svc_use_systemd()) {
		direct_stop(s, 1);
		return direct_start(s, err, errlen);
	}
	char unit[128];
	unit_name(s, unit, sizeof(unit));
	systemctl("reset-failed", unit, NULL, NULL, NULL, 0);
	return systemctl("--no-block", "restart", unit, NULL, err, errlen);
}

int svc_status(const Server *s, SvcStatus *st)
{
	memset(st, 0, sizeof(*st));
	if (!svc_use_systemd())
		return direct_status(s, st);
	char unit[128];
	unit_name(s, unit, sizeof(unit));
	const char *argv[] = {"systemctl", "--user", "show", unit, "-p", "ActiveState", "-p", "SubState",
			      "-p", "MainPID", NULL};
	char *out = NULL;
	if (run_cmd(argv, NULL, &out, 0) != 0 || !out) {
		free(out);
		return -1;
	}
	char active[32] = "", sub[32] = "";
	int pid = 0;
	char *save = NULL;
	for (char *l = strtok_r(out, "\n", &save); l; l = strtok_r(NULL, "\n", &save)) {
		if (str_starts(l, "ActiveState="))
			sstrcpy(active, sizeof(active), l + 12);
		else if (str_starts(l, "SubState="))
			sstrcpy(sub, sizeof(sub), l + 9);
		else if (str_starts(l, "MainPID="))
			pid = atoi(l + 8);
	}
	free(out);
	if (!strcmp(active, "active"))
		st->state = SVC_RUNNING;
	else if (!strcmp(active, "activating"))
		st->state = !strcmp(sub, "auto-restart") ? SVC_RESTARTING : SVC_STARTING;
	else if (!strcmp(active, "deactivating"))
		st->state = SVC_STOPPING;
	else if (!strcmp(active, "failed"))
		st->state = SVC_FAILED;
	else
		st->state = SVC_STOPPED;
	st->pid = pid;
	if (pid > 0)
		st->uptime = proc_uptime(pid);
	return 0;
}

int svc_is_active(SvcState st)
{
	return st == SVC_RUNNING || st == SVC_STARTING || st == SVC_RESTARTING;
}
