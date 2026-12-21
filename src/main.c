/* mcsm - Minecraft Server Manager
 * main.c : point d'entrée, commandes en ligne de commande.
 *
 * Sans argument, mcsm lance l'interface ncurses. Les sous-commandes
 * permettent de piloter les serveurs depuis un script (cron, ssh...).
 */
#define _GNU_SOURCE
#include <locale.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "backup.h"
#include "config.h"
#include "download.h"
#include "i18n.h"
#include "install.h"
#include "java.h"
#include "players.h"
#include "rcon.h"
#include "server.h"
#include "service.h"
#include "sources.h"
#include "sysinfo.h"
#include "tui.h"
#include "util.h"

static void usage(void)
{
	printf(_(M_USAGE), MCSM_VERSION);
}

static const char *state_name(SvcState s)
{
	switch (s) {
	case SVC_RUNNING: return _(M_ST_ONLINE);
	case SVC_STARTING: return _(M_ST_STARTING);
	case SVC_RESTARTING: return _(M_ST_RESTARTING);
	case SVC_STOPPING: return _(M_ST_STOPPING);
	case SVC_FAILED: return _(M_ST_CRASHED);
	default: return _(M_ST_STOPPED);
	}
}

static int load_or_die(const char *name, Server *s)
{
	if (server_load(name, s) < 0) {
		fprintf(stderr, "mcsm: %s : %s\n", name, _(M_ERR_UNKNOWN_SERVER));
		return -1;
	}
	return 0;
}

static int cmd_list(void)
{
	Server *v;
	int n = server_list(&v);
	if (!n)
		printf("%s\n", _(M_NO_SERVER));
	else
		printf("%-16s %-8s %-10s %-6s %-12s %s\n", _(M_COL_NAME), _(M_COL_TYPE), _(M_COL_VERSION),
		       _(M_COL_PORT), _(M_COL_STATE), _(M_COL_PLAYERS));
	for (int i = 0; i < n; i++) {
		SvcStatus st;
		svc_status(&v[i], &st);
		char players[32] = "-";
		if (st.state == SVC_RUNNING) {
			Rcon r;
			rcon_init(&r);
			char *resp = NULL;
			PlayerList pl;
			if (server_rcon(&v[i], &r) == RCON_OK && rcon_command(&r, "list", &resp) == RCON_OK &&
			    players_parse_list(resp, &pl) == 0)
				snprintf(players, sizeof(players), "%d/%d", pl.online, pl.max);
			free(resp);
			rcon_close(&r);
		}
		printf("%-16s %-8s %-10s %-6d %-12s %s\n", v[i].name,
		       !strcmp(v[i].type, "vanilla") ? "Vanilla" : !strcmp(v[i].type, "forge") ? "Forge" : _(M_TYPE_CUSTOM_SHORT), v[i].mc_version, v[i].port,
		       state_name(st.state), players);
	}
	free(v);
	return 0;
}

static int cmd_status(const char *name)
{
	Server s;
	if (load_or_die(name, &s) < 0)
		return 1;
	SvcStatus st;
	svc_status(&s, &st);
	printf("%s: %s", s.name, state_name(st.state));
	if (st.pid > 0) {
		long long rss = 0;
		double cpu;
		proc_stats(st.pid, &rss, &cpu);
		char up[32], mem[32];
		fmt_duration(st.uptime, up, sizeof(up));
		fmt_bytes(rss * 1024, mem, sizeof(mem));
		printf(" (pid %d, %s, %s)", st.pid, up, mem);
	}
	printf("\n");
	return st.state == SVC_RUNNING ? 0 : 3;
}

static int cmd_start(const char *name)
{
	Server s;
	if (load_or_die(name, &s) < 0)
		return 1;
	char err[1024] = "";
	if (svc_start(&s, err, sizeof(err)) < 0) {
		fprintf(stderr, "mcsm: %s\n", err);
		return 1;
	}
	printf(_(M_STARTED), s.name);
	printf("\n");
	return 0;
}

static int cmd_stop(const char *name)
{
	Server s;
	if (load_or_die(name, &s) < 0)
		return 1;
	char err[1024] = "";
	printf(_(M_STOPPING), s.name);
	printf("\n");
	fflush(stdout);
	if (svc_stop(&s, 1, err, sizeof(err)) < 0) {
		fprintf(stderr, "mcsm: %s\n", err);
		return 1;
	}
	return 0;
}

static int cmd_restart(const char *name)
{
	Server s;
	if (load_or_die(name, &s) < 0)
		return 1;
	char err[1024] = "";
	if (svc_restart(&s, err, sizeof(err)) < 0) {
		fprintf(stderr, "mcsm: %s\n", err);
		return 1;
	}
	printf(_(M_RESTARTED), s.name);
	printf("\n");
	return 0;
}

static int cmd_rcon(const char *name, int argc, char **argv)
{
	Server s;
	if (load_or_die(name, &s) < 0)
		return 1;
	char cmd[2048] = "";
	for (int i = 0; i < argc; i++) {
		size_t l = strlen(cmd);
		snprintf(cmd + l, sizeof(cmd) - l, "%s%s", i ? " " : "", argv[i]);
	}
	const char *c = cmd[0] == '/' ? cmd + 1 : cmd;
	Rcon r;
	rcon_init(&r);
	int rc = server_rcon(&s, &r);
	if (rc != RCON_OK) {
		fprintf(stderr, "mcsm: %s\n", rc == RCON_EAUTH ? _(M_RCON_AUTH) : _(M_RCON_UNAVAILABLE));
		return 1;
	}
	char *resp = NULL;
	if (rcon_command(&r, c, &resp) != RCON_OK) {
		fprintf(stderr, "mcsm: %s\n", _(M_RCON_UNAVAILABLE));
		rcon_close(&r);
		return 1;
	}
	if (*resp)
		printf("%s\n", resp);
	free(resp);
	rcon_close(&r);
	return 0;
}

static int cmd_backup(const char *name, const char *tag)
{
	Server s;
	if (load_or_die(name, &s) < 0)
		return 1;
	char out[PATH_MAX], err[1024] = "";
	if (backup_create(&s, tag, out, sizeof(out), err, sizeof(err)) < 0) {
		fprintf(stderr, "mcsm: %s\n", err);
		return 1;
	}
	printf(_(M_BACKUP_DONE), out);
	printf("\n");
	return 0;
}

static int cmd_backups(const char *name)
{
	Server s;
	if (load_or_die(name, &s) < 0)
		return 1;
	BackupInfo *v;
	int n = backup_list(&s, &v);
	for (int i = 0; i < n; i++) {
		char d[32], sz[32];
		fmt_time(v[i].mtime, d, sizeof(d));
		fmt_bytes(v[i].size, sz, sizeof(sz));
		printf("%-17s %10s  %s\n", d, sz, v[i].path);
	}
	if (!n)
		printf("%s\n", _(M_NO_BACKUP));
	free(v);
	return 0;
}

static int cmd_restore(const char *name, const char *file)
{
	Server s;
	if (load_or_die(name, &s) < 0)
		return 1;
	char path[PATH_MAX];
	if (strchr(file, '/')) {
		sstrcpy(path, sizeof(path), file);
	} else {
		char bdir[PATH_MAX];
		server_backup_dir(&s, bdir, sizeof(bdir));
		snprintf(path, sizeof(path), "%s/%s", bdir, file);
	}
	char err[1024] = "";
	if (backup_restore(&s, path, err, sizeof(err)) < 0) {
		fprintf(stderr, "mcsm: %s\n", err);
		return 1;
	}
	printf("%s\n", _(M_RESTORE_DONE));
	return 0;
}


static int cli_progress(void *ud, long long now, long long total)
{
	static long long last;
	if (total <= 0)
		return 0;
	if (now < last)
		last = 0; /* nouveau téléchargement */
	if (now != total && now - last < 1024 * 1024)
		return 0;
	if (now == total && last == total)
		return 0; /* déjà affiché */
	last = now;
	char a[32], b[32];
	fmt_bytes(now, a, sizeof(a));
	fmt_bytes(total, b, sizeof(b));
	fprintf(stderr, "\r%s : %s / %s   %s", (const char *)ud, a, b, now == total ? "\n" : "");
	return 0;
}

/* mcsm create <nom> (--vanilla V | --forge MC[-FORGE] | --jar F) [options] --accept-eula */
static int cmd_create(int argc, char **argv)
{
	const char *name = argv[0];
	const char *vanilla = NULL, *forge = NULL, *jar = NULL, *java = NULL;
	int memory = 2048, port = 0, autorestart = 1, autostart = 0, eula = 0;
	for (int i = 1; i < argc; i++) {
		const char *o = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
		if (!strcmp(o, "--vanilla") && v) { vanilla = v; i++; }
		else if (!strcmp(o, "--forge") && v) { forge = v; i++; }
		else if (!strcmp(o, "--jar") && v) { jar = v; i++; }
		else if (!strcmp(o, "--java") && v) { java = v; i++; }
		else if (!strcmp(o, "--memory") && v) { memory = atoi(v); i++; }
		else if (!strcmp(o, "--port") && v) { port = atoi(v); i++; }
		else if (!strcmp(o, "--no-autorestart")) autorestart = 0;
		else if (!strcmp(o, "--autostart")) autostart = 1;
		else if (!strcmp(o, "--accept-eula")) eula = 1;
		else { fprintf(stderr, "mcsm: option ? %s\n", o); return 2; }
	}
	if (!valid_name(name)) {
		fprintf(stderr, "mcsm: %s\n", _(M_ERR_NAME));
		return 2;
	}
	Server s;
	server_defaults(&s, name);
	if (server_exists(name) || dir_exists(s.dir)) {
		fprintf(stderr, "mcsm: %s\n", _(M_ERR_NAME_EXISTS));
		return 1;
	}
	if (!!vanilla + !!forge + !!jar != 1 || memory < 512) {
		usage();
		return 2;
	}
	if (!eula) {
		fprintf(stderr, "%s\n", _(M_EULA_CLI));
		return 2;
	}
	char err[1024] = "", jar_url[512] = "", sha1[64] = "";
	int req = 21;
	if (vanilla) {
		McVersion *v;
		int n;
		if (mojang_versions(&v, &n, err, sizeof(err)) < 0) {
			fprintf(stderr, "mcsm: %s\n", err);
			return 1;
		}
		int k = -1;
		for (int i = 0; i < n && k < 0; i++)
			if (!strcmp(vanilla, "latest") ? !strcmp(v[i].type, "release") : !strcmp(v[i].id, vanilla))
				k = i;
		if (k < 0) {
			fprintf(stderr, "mcsm: %s ?\n", vanilla);
			free(v);
			return 1;
		}
		sstrcpy(s.mc_version, sizeof(s.mc_version), v[k].id);
		int rc = mojang_server_info(&v[k], jar_url, sizeof(jar_url), sha1, sizeof(sha1), &req, err, sizeof(err));
		free(v);
		if (rc < 0) {
			fprintf(stderr, "mcsm: %s\n", err);
			return 1;
		}
	} else if (forge) {
		char buf[96];
		sstrcpy(buf, sizeof(buf), forge);
		char *dash = strchr(buf, '-');
		if (dash) {
			*dash = '\0';
			sstrcpy(s.loader_version, sizeof(s.loader_version), dash + 1);
		} else {
			ForgeVersion *fv;
			int n;
			if (forge_versions(&fv, &n, err, sizeof(err)) < 0) {
				fprintf(stderr, "mcsm: %s\n", err);
				return 1;
			}
			/* La liste est triée : recommandée d'abord pour chaque version. */
			for (int i = 0; i < n && !s.loader_version[0]; i++)
				if (!strcmp(fv[i].mc, buf))
					sstrcpy(s.loader_version, sizeof(s.loader_version), fv[i].forge);
			free(fv);
			if (!s.loader_version[0]) {
				fprintf(stderr, "mcsm: Forge %s ?\n", buf);
				return 1;
			}
		}
		sstrcpy(s.mc_version, sizeof(s.mc_version), buf);
		req = java_required_for_mc(buf);
	}
	if (java) {
		sstrcpy(s.java, sizeof(s.java), java);
	} else {
		const JavaInstall *j = java_best_for(req);
		if (!j) {
			fprintf(stderr, "mcsm: Java %d ? (--java)\n", req);
			return 1;
		}
		sstrcpy(s.java, sizeof(s.java), j->path);
	}
	s.memory_mb = memory;
	s.port = port ? port : server_alloc_port(NULL);
	s.rcon_port = s.port + 10000;
	if (s.port < 1024 || s.port > 55535 || server_port_taken(s.port, NULL) || server_port_taken(s.rcon_port, NULL)) {
		fprintf(stderr, _(M_ERR_PORT_TAKEN), s.port, s.rcon_port);
		fprintf(stderr, "\n");
		return 1;
	}
	s.autorestart = autorestart;
	s.autostart = autostart;
	InstallUI iui = {cli_progress, NULL};
	int rc = vanilla ? install_vanilla(&s, jar_url, sha1, &iui, err, sizeof(err))
	       : forge	 ? install_forge(&s, &iui, err, sizeof(err))
			 : install_custom(&s, jar, err, sizeof(err));
	if (rc < 0 || install_finish(&s, err, sizeof(err)) < 0) {
		fprintf(stderr, "mcsm: %s\n", err);
		rm_rf(s.dir); /* dossier créé par nous : on ne laisse rien de partiel */
		return 1;
	}
	printf(_(M_CREATED_CLI), s.name, s.port, s.java);
	printf("\n");
	return 0;
}

static int cmd_info(void)
{
	SysInfo si = {0};
	sysinfo_update(&si);
	usleep(300000);
	sysinfo_update(&si);
	char a[32], b[32];
	printf("mcsm %s\n", MCSM_VERSION);
	printf("%-14s %s (%s)\n", _(M_LBL_HOST), si.hostname, si.os);
	printf("%-14s %s\n", _(M_LBL_LOCAL_IP), si.local_ip);
	public_ip_start();
	const char *ip = NULL;
	for (int i = 0; i < 50 && !(ip = public_ip_get()); i++)
		usleep(100000);
	printf("%-14s %s\n", _(M_LBL_PUBLIC_IP), ip ? ip : "?");
	printf("%-14s %.1f%% (%d %s), %s %.2f %.2f %.2f\n", "CPU", si.cpu_pct, si.ncpu, _(M_CORES), _(M_LOAD),
	       si.load[0], si.load[1], si.load[2]);
	fmt_bytes((si.mem_total_kb - si.mem_avail_kb) * 1024, a, sizeof(a));
	fmt_bytes(si.mem_total_kb * 1024, b, sizeof(b));
	printf("%-14s %s / %s\n", "RAM", a, b);
	fmt_bytes(si.disk_total - si.disk_free, a, sizeof(a));
	fmt_bytes(si.disk_total, b, sizeof(b));
	printf("%-14s %s / %s (%s)\n", _(M_DISK), a, b, g_paths.home);
	fmt_duration(si.uptime_s, a, sizeof(a));
	printf("%-14s %s\n", _(M_UPTIME), a);
	printf("%-14s %s\n", _(M_LBL_BACKEND), svc_backend_name());
	if (svc_use_systemd() && svc_linger() == 0)
		printf("%s\n", _(M_NO_LINGER));
	return 0;
}

static int cmd_java(void)
{
	JavaInstall *j;
	int n = java_detect(&j, 1);
	for (int i = 0; i < n; i++)
		printf("Java %-3d %-16s %s%s\n", j[i].major, j[i].version, j[i].path,
		       !strcmp(g_conf.default_java, j[i].path) ? _(M_DEFAULT_MARK) : "");
	if (!n)
		printf("%s\n", _(M_JAVA_NONE));
	return 0;
}

int main(int argc, char **argv)
{
	setlocale(LC_ALL, "");
	signal(SIGPIPE, SIG_IGN);
	const char *lang = NULL;
	/* Options globales */
	int i = 1;
	for (; i < argc; i++) {
		if (!strcmp(argv[i], "--lang") && i + 1 < argc)
			lang = argv[++i];
		else if (!strcmp(argv[i], "--version") || !strcmp(argv[i], "-v")) {
			printf("mcsm %s\n", MCSM_VERSION);
			return 0;
		} else
			break;
	}
	if (config_init() < 0)
		return 1;
	i18n_set(lang ? lang : g_conf.lang);
	dl_global_init();
	atexit(dl_global_cleanup);

	if (i >= argc)
		return tui_run(NULL);

	const char *cmd = argv[i];
	const char *a1 = i + 1 < argc ? argv[i + 1] : NULL;
	const char *a2 = i + 2 < argc ? argv[i + 2] : NULL;
	if (!strcmp(cmd, "help") || !strcmp(cmd, "--help") || !strcmp(cmd, "-h")) {
		usage();
		return 0;
	}
	if (!strcmp(cmd, "list") || !strcmp(cmd, "ls"))
		return cmd_list();
	if (!strcmp(cmd, "info"))
		return cmd_info();
	if (!strcmp(cmd, "java"))
		return cmd_java();
	if (!a1) {
		usage();
		return 2;
	}
	if (!strcmp(cmd, "create"))
		return cmd_create(argc - i - 1, argv + i + 1);
	if (!strcmp(cmd, "status"))
		return cmd_status(a1);
	if (!strcmp(cmd, "start"))
		return cmd_start(a1);
	if (!strcmp(cmd, "stop"))
		return cmd_stop(a1);
	if (!strcmp(cmd, "restart"))
		return cmd_restart(a1);
	if (!strcmp(cmd, "console"))
		return tui_run(a1);
	if (!strcmp(cmd, "backup"))
		return cmd_backup(a1, a2);
	if (!strcmp(cmd, "backups"))
		return cmd_backups(a1);
	if (!strcmp(cmd, "restore") && a2)
		return cmd_restore(a1, a2);
	if ((!strcmp(cmd, "cmd") || !strcmp(cmd, "rcon")) && i + 2 < argc)
		return cmd_rcon(a1, argc - i - 2, argv + i + 2);
	usage();
	return 2;
}
