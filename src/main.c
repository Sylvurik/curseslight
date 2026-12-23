/* curseslight - gestionnaire de serveurs Minecraft
 * main.c : point d'entrée, commandes en ligne de commande.
 *
 * Sans argument, curseslight lance l'interface ncurses. Les sous-commandes
 * permettent de piloter les serveurs depuis un script (cron, ssh...).
 */
#define _GNU_SOURCE
#include <locale.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include "backup.h"
#include "config.h"
#include "download.h"
#include "firewall.h"
#include "i18n.h"
#include "install.h"
#include "modpack.h"
#include "mods.h"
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
	printf(_(M_USAGE), CSL_VERSION);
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
		fprintf(stderr, "curseslight: %s : %s\n", name, _(M_ERR_UNKNOWN_SERVER));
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
		printf("%s %s %s %s %s %s\n", upad(_(M_COL_NAME), 16), upad(_(M_COL_TYPE), 8),
		       upad(_(M_COL_VERSION), 10), upad(_(M_COL_PORT), 6), upad(_(M_COL_STATE), 12), _(M_COL_PLAYERS));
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
		printf("%-16s %s %-10s %-6d %s %s\n", v[i].name,
		       upad(!strcmp(v[i].type, "vanilla")	 ? "Vanilla"
			    : !strcmp(v[i].type, "forge")	 ? "Forge"
			    : !strcmp(v[i].type, "neoforge") ? "NeoForge"
			    : !strcmp(v[i].type, "fabric")	 ? "Fabric"
							 : _(M_TYPE_CUSTOM_SHORT),
			    8),
		       v[i].mc_version, v[i].port, upad(state_name(st.state), 12), players);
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
		fprintf(stderr, "curseslight: %s\n", err);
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
		fprintf(stderr, "curseslight: %s\n", err);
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
		fprintf(stderr, "curseslight: %s\n", err);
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
		fprintf(stderr, "curseslight: %s\n", rc == RCON_EAUTH ? _(M_RCON_AUTH) : _(M_RCON_UNAVAILABLE));
		return 1;
	}
	char *resp = NULL;
	if (rcon_command(&r, c, &resp) != RCON_OK) {
		fprintf(stderr, "curseslight: %s\n", _(M_RCON_UNAVAILABLE));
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
		fprintf(stderr, "curseslight: %s\n", err);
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
		fprintf(stderr, "curseslight: %s\n", err);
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

/* curseslight create <nom> (--vanilla V | --forge MC[-FORGE] | --jar F) [options] --accept-eula */
static int cmd_create(int argc, char **argv)
{
	const char *name = argv[0];
	const char *vanilla = NULL, *forge = NULL, *jar = NULL, *java = NULL;
	const char *neoforge = NULL, *fabric = NULL, *modpack = NULL;
	int memory = 0, port = 0, autorestart = 1, autostart = 0, eula = 0;
	for (int i = 1; i < argc; i++) {
		const char *o = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
		if (!strcmp(o, "--vanilla") && v) { vanilla = v; i++; }
		else if (!strcmp(o, "--forge") && v) { forge = v; i++; }
		else if (!strcmp(o, "--jar") && v) { jar = v; i++; }
		else if (!strcmp(o, "--neoforge") && v) { neoforge = v; i++; }
		else if (!strcmp(o, "--fabric") && v) { fabric = v; i++; }
		else if (!strcmp(o, "--modpack") && v) { modpack = v; i++; }
		else if (!strcmp(o, "--java") && v) { java = v; i++; }
		else if (!strcmp(o, "--memory") && v) { memory = atoi(v); i++; }
		else if (!strcmp(o, "--port") && v) { port = atoi(v); i++; }
		else if (!strcmp(o, "--no-autorestart")) autorestart = 0;
		else if (!strcmp(o, "--autostart")) autostart = 1;
		else if (!strcmp(o, "--accept-eula")) eula = 1;
		else { fprintf(stderr, "curseslight: option ? %s\n", o); return 2; }
	}
	if (!valid_name(name)) {
		fprintf(stderr, "curseslight: %s\n", _(M_ERR_NAME));
		return 2;
	}
	Server s;
	server_defaults(&s, name);
	if (server_exists(name) || dir_exists(s.dir)) {
		fprintf(stderr, "curseslight: %s\n", _(M_ERR_NAME_EXISTS));
		return 1;
	}
	if (!!vanilla + !!forge + !!jar + !!neoforge + !!fabric + !!modpack != 1 || (memory && memory < 512)) {
		usage();
		return 2;
	}
	if (!memory)
		memory = modpack ? 6144 : (neoforge || fabric || forge) ? 4096 : 2048;
	if (!eula) {
		fprintf(stderr, "%s\n", _(M_EULA_CLI));
		return 2;
	}
	char err[1024] = "", jar_url[512] = "", sha1[64] = "";
	int req = 21;
	PackInfo pack;
	if (vanilla) {
		McVersion *v;
		int n;
		if (mojang_versions(&v, &n, err, sizeof(err)) < 0) {
			fprintf(stderr, "curseslight: %s\n", err);
			return 1;
		}
		int k = -1;
		for (int i = 0; i < n && k < 0; i++)
			if (!strcmp(vanilla, "latest") ? !strcmp(v[i].type, "release") : !strcmp(v[i].id, vanilla))
				k = i;
		if (k < 0) {
			fprintf(stderr, "curseslight: %s ?\n", vanilla);
			free(v);
			return 1;
		}
		sstrcpy(s.mc_version, sizeof(s.mc_version), v[k].id);
		int rc = mojang_server_info(&v[k], jar_url, sizeof(jar_url), sha1, sizeof(sha1), &req, err, sizeof(err));
		free(v);
		if (rc < 0) {
			fprintf(stderr, "curseslight: %s\n", err);
			return 1;
		}
	} else if (neoforge) {
		/* "1.21.1" (dernière NeoForge) ou "21.1.77" (version précise) */
		NeoVersion *nv;
		int n;
		if (neoforge_versions(&nv, &n, err, sizeof(err)) < 0) {
			fprintf(stderr, "curseslight: %s\n", err);
			return 1;
		}
		for (int i = 0; i < n && !s.loader_version[0]; i++)
			if (!strcmp(nv[i].mc, neoforge)) {
				sstrcpy(s.mc_version, sizeof(s.mc_version), nv[i].mc);
				sstrcpy(s.loader_version, sizeof(s.loader_version), nv[i].version);
			}
		free(nv);
		if (!s.loader_version[0]) {
			if (neoforge_mc_of(neoforge, s.mc_version, sizeof(s.mc_version)) < 0) {
				fprintf(stderr, "curseslight: NeoForge %s ?\n", neoforge);
				return 1;
			}
			sstrcpy(s.loader_version, sizeof(s.loader_version), neoforge);
		}
		sstrcpy(s.type, sizeof(s.type), "neoforge");
		req = mojang_java_for(s.mc_version);
	} else if (fabric) {
		/* "1.21.4" ou "1.21.4:0.16.10" (version du loader) */
		char buf[96];
		sstrcpy(buf, sizeof(buf), fabric);
		char *colon = strchr(buf, ':');
		if (colon) {
			*colon = '\0';
			sstrcpy(s.loader_version, sizeof(s.loader_version), colon + 1);
		}
		sstrcpy(s.mc_version, sizeof(s.mc_version), buf);
		sstrcpy(s.type, sizeof(s.type), "fabric");
		req = mojang_java_for(s.mc_version);
	} else if (modpack) {
		if (modpack_inspect(modpack, &pack, err, sizeof(err)) < 0) {
			fprintf(stderr, "curseslight: %s\n", err);
			return 1;
		}
		if (!pack.type[0] || !pack.mc[0]) {
			fprintf(stderr, "curseslight: %s\n", _(M_PACK_UNKNOWN_LOADER));
			return 1;
		}
		printf(_(M_PACK_INFO), pack.name, pack.type, pack.loader, pack.mc);
		printf("\n");
		sstrcpy(s.type, sizeof(s.type), pack.type);
		sstrcpy(s.mc_version, sizeof(s.mc_version), pack.mc);
		sstrcpy(s.loader_version, sizeof(s.loader_version), pack.loader);
		req = mojang_java_for(s.mc_version);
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
				fprintf(stderr, "curseslight: %s\n", err);
				return 1;
			}
			/* La liste est triée : recommandée d'abord pour chaque version. */
			for (int i = 0; i < n && !s.loader_version[0]; i++)
				if (!strcmp(fv[i].mc, buf))
					sstrcpy(s.loader_version, sizeof(s.loader_version), fv[i].forge);
			free(fv);
			if (!s.loader_version[0]) {
				fprintf(stderr, "curseslight: Forge %s ?\n", buf);
				return 1;
			}
		}
		sstrcpy(s.mc_version, sizeof(s.mc_version), buf);
		sstrcpy(s.type, sizeof(s.type), "forge");
		req = mojang_java_for(buf);
	}
	if (java) {
		sstrcpy(s.java, sizeof(s.java), java);
	} else {
		const JavaInstall *j = java_best_for(req);
		if (!j) {
			fprintf(stderr, "curseslight: ");
			fprintf(stderr, _(M_ERR_NO_JAVA), req, req, req);
			fprintf(stderr, "\n");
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
	int rc = vanilla   ? install_vanilla(&s, jar_url, sha1, &iui, err, sizeof(err))
	       : modpack   ? modpack_install(&s, modpack, &pack, &iui, err, sizeof(err))
	       : neoforge || fabric || forge ? install_loader(&s, &iui, err, sizeof(err))
				    : install_custom(&s, jar, err, sizeof(err));
	if (rc < 0 || install_finish(&s, err, sizeof(err)) < 0) {
		fprintf(stderr, "curseslight: %s\n", err);
		rm_rf(s.dir); /* dossier créé par nous : on ne laisse rien de partiel */
		return 1;
	}
	printf(_(M_CREATED_CLI), s.name, s.port, s.java);
	printf("\n");
	return 0;
}

/* ---------------- Pare-feu ---------------- */

static void fw_print_rules(void)
{
	FwPorts want, have;
	FwRule *rules;
	int nr;
	fw_desired(&want, &rules, &nr);
	int configured = fw_applied(&have) >= 0;
	printf("%s\n", _(M_FW_CLI_OPEN));
	for (int i = 0; i < nr; i++) {
		int in = 0;
		const int *hv = rules[i].udp ? have.udp : have.tcp;
		int hn = rules[i].udp ? have.nudp : have.ntcp;
		for (int k = 0; k < hn; k++)
			if (hv[k] == rules[i].port)
				in = 1;
		printf("  %5d/%s  %s %s\n", rules[i].port, rules[i].udp ? "udp" : "tcp", upad(rules[i].what, 24),
		       configured && !in ? _(M_FW_NEW) : "");
	}
	free(rules);
}

/* Confirmation non interactive, puis interactive si sudo demande un mot de passe. */
static int fw_priv_cli(const char *sub)
{
	int rc = fw_priv(sub, NULL, 0);
	if (rc == 1)
		rc = fw_priv(sub, NULL, 1);
	return rc;
}

static int fw_cli_apply(int yes)
{
	if (!fw_nft_available()) {
		fprintf(stderr, "curseslight: %s\n", _(M_FW_NO_NFT));
		return 1;
	}
	FwPorts p;
	fw_desired(&p, NULL, NULL);
	int rc = fw_priv("_apply", &p, 1);
	if (rc != 0) {
		fprintf(stderr, _(M_FW_APPLY_FAILED), rc);
		fprintf(stderr, "\n");
		return 1;
	}
	int ok = yes;
	if (!yes) {
		int t = fw_timeout();
		printf(_(M_FW_CONFIRM_CLI), t - 2);
		fflush(stdout);
		struct pollfd pfd = {0, POLLIN, 0};
		char line[64] = "";
		/* On laisse 2 s de marge avant la restauration automatique. */
		if (poll(&pfd, 1, (t - 2) * 1000) > 0 && fgets(line, sizeof(line), stdin))
			ok = line[0] == 'o' || line[0] == 'O' || line[0] == 'y' || line[0] == 'Y';
		else
			printf("\n");
	}
	rc = fw_priv_cli(ok ? "_confirm" : "_rollback");
	if (ok && rc == 3) {
		printf("%s\n", _(M_FW_TOO_LATE));
		return 1;
	}
	return ok && rc == 0 ? 0 : 1;
}

static int cmd_firewall(int argc, char **argv)
{
	const char *sub = argc > 0 ? argv[0] : "status";
	if (!strcmp(sub, "status")) {
		int st = fw_state();
		const char *kv = i18n_lang() == LANG_FR ? "%s\u00a0: %s\n" : "%s: %s\n";
		printf(kv, _(M_FIREWALL), st == 1 ? _(M_FW_ST_ACTIVE) : st == 0 ? _(M_FW_CLI_OUTDATED) : _(M_FW_CLI_OFF));
		printf(kv, _(M_FW_LBL_ENGINE), fw_nft_available() ? "nftables (inet curseslight)" : _(M_FW_NO_NFT));
		const char *o = fw_other_firewall();
		if (o) {
			printf(_(M_FW_OTHER), o);
			printf("\n");
		}
		fw_print_rules();
		if (st != 1)
			printf("%s\n", _(M_FW_CLI_HINT_APPLY));
		return st == 1 ? 0 : 3;
	}
	if (!strcmp(sub, "apply"))
		return fw_cli_apply(argc > 1 && !strcmp(argv[1], "--yes"));
	if (!strcmp(sub, "disable"))
		return fw_priv("_disable", NULL, 1) == 0 ? 0 : 1;
	if ((!strcmp(sub, "allow") || !strcmp(sub, "deny")) && argc > 1) {
		char *end;
		long port = strtol(argv[1], &end, 10);
		int udp = !strcasecmp(end, "/udp");
		if (port < 1 || port > 65535 || (*end && !udp && strcasecmp(end, "/tcp"))) {
			fprintf(stderr, "curseslight: %s\n", _(M_FW_ERR_PORT));
			return 2;
		}
		char *list = udp ? g_conf.fw_udp : g_conf.fw_tcp;
		int v[FW_MAX_PORTS], n = 0;
		fw_parse_list(list, v, &n, FW_MAX_PORTS);
		FwPorts tmp = {0};
		for (int k = 0; k < n; k++)
			if (strcmp(sub, "deny") || v[k] != port)
				fw_add(&tmp, v[k], 0);
		if (!strcmp(sub, "allow"))
			fw_add(&tmp, (int)port, 0);
		fw_format_list(tmp.tcp, tmp.ntcp, list, sizeof(g_conf.fw_tcp));
		config_save();
		fw_print_rules();
		printf("%s\n", _(M_FW_CLI_HINT_APPLY));
		return 0;
	}
	usage();
	return 2;
}

/* ---------------- Mods ---------------- */

static int find_mod(const ModInfo *m, int n, const char *q)
{
	int found = -1, count = 0;
	for (int i = 0; i < n; i++)
		if (!strcmp(m[i].file, q) || !strcasecmp(mod_name(&m[i]), q))
			return i;
	for (int i = 0; i < n; i++)
		if (strcasestr(m[i].file, q) || strcasestr(mod_name(&m[i]), q)) {
			found = i;
			count++;
		}
	if (count > 1) {
		fprintf(stderr, "curseslight: ");
		fprintf(stderr, _(M_MODS_AMBIGUOUS), q);
		fprintf(stderr, "\n");
		return -2;
	}
	if (found < 0) {
		fprintf(stderr, "curseslight: ");
		fprintf(stderr, _(M_MODS_NOT_FOUND), q);
		fprintf(stderr, "\n");
	}
	return found;
}

static int ask_yes(void)
{
	char line[16];
	if (!fgets(line, sizeof(line), stdin))
		return 0;
	return line[0] == 'o' || line[0] == 'O' || line[0] == 'y' || line[0] == 'Y';
}

static int cmd_mods(int argc, char **argv)
{
	if (argc < 1) {
		usage();
		return 2;
	}
	Server s;
	if (load_or_die(argv[0], &s) < 0)
		return 1;
	const char *sub = argc > 1 ? argv[1] : "list";
	const char *arg = argc > 2 ? argv[2] : NULL;
	const char *loader = server_loader(&s);
	char err[1024] = "";
	if (!loader && strcmp(sub, "list")) {
		fprintf(stderr, "curseslight: %s\n", _(M_MOD_NO_LOADER));
		return 1;
	}
	int modify = !strcmp(sub, "add") || !strcmp(sub, "remove") || !strcmp(sub, "enable") ||
		     !strcmp(sub, "disable") || !strcmp(sub, "update");
	if (modify) {
		SvcStatus st;
		svc_status(&s, &st);
		if (st.state != SVC_STOPPED && st.state != SVC_FAILED) {
			fprintf(stderr, "curseslight: %s\n", _(M_MODS_MUST_STOP));
			return 1;
		}
	}
	if (!strcmp(sub, "search")) {
		char q[512] = "";
		for (int i = 2; i < argc; i++) {
			size_t l = strlen(q);
			snprintf(q + l, sizeof(q) - l, "%s%s", i > 2 ? " " : "", argv[i]);
		}
		MrProject *p;
		int n;
		if (mr_search(q, loader, s.mc_version, &p, &n, err, sizeof(err)) < 0) {
			fprintf(stderr, "curseslight: %s\n", err);
			return 1;
		}
		for (int i = 0; i < n; i++) {
			char dl[32];
			snprintf(dl, sizeof(dl), "%lld", p[i].downloads);
			printf("%s %s %10s  %s\n", upad(p[i].slug, 28), upad(p[i].title, 36), dl, p[i].description);
		}
		if (!n)
			printf("%s\n", _(M_MODS_NO_RESULT));
		free(p);
		return 0;
	}
	ModInfo *m;
	int n;
	mods_scan(&s, 1, &m, &n, err, sizeof(err));
	int rc = 0;
	if (!strcmp(sub, "list")) {
		for (int i = 0; i < n; i++)
			printf("%s %s %-9s %s%s\n", upad(mod_name(&m[i]), 36), upad(mod_version(&m[i]), 24),
			       m[i].url[0] || m[i].project_id[0] ? _(M_MODS_SOURCE_MR) : _(M_MODS_SOURCE_MANUAL),
			       m[i].enabled ? "" : _(M_MODS_DISABLED), mod_client_only(&m[i]) ? _(M_MODS_CLIENT_WARN) : "");
		if (!n)
			printf("%s\n", _(M_MODS_NONE));
	} else if (!strcmp(sub, "add") && arg) {
		int is_file = strchr(arg, '/') || str_ends(arg, ".jar") || str_starts(arg, "http");
		if (is_file) {
			if (mods_add(&s, arg, cli_progress, err, sizeof(err)) < 0)
				rc = 1;
			else {
				printf(_(M_MODS_INSTALLED), 1);
				printf("\n");
			}
		} else {
			ModPlan *plan;
			int np;
			if (mods_plan(&s, arg, m, n, &plan, &np, err, sizeof(err)) < 0) {
				rc = 1;
			} else {
				printf("%s\n", _(M_MODS_PLAN));
				for (int i = 0; i < np; i++) {
					int already = 0;
					for (int k = 0; k < n; k++)
						if (!strcmp(m[k].project_id, plan[i].v.project_id))
							already = 1;
					printf("  %s %s %s\n", upad(plan[i].p.title, 36), plan[i].v.version_number,
					       plan[i].is_dep ? _(M_MODS_DEP) : already ? _(M_MODS_ALREADY) : "");
				}
				if (mods_install(&s, plan, np, cli_progress, err, sizeof(err)) < 0)
					rc = 1;
				else {
					printf(_(M_MODS_INSTALLED), np);
					printf("\n");
				}
				free(plan);
			}
		}
	} else if ((!strcmp(sub, "remove") || !strcmp(sub, "enable") || !strcmp(sub, "disable")) && arg) {
		int i = find_mod(m, n, arg);
		if (i < 0)
			rc = 1;
		else if (!strcmp(sub, "remove"))
			rc = mods_remove(&s, &m[i], err, sizeof(err)) < 0;
		else if ((!strcmp(sub, "enable")) != m[i].enabled)
			rc = mods_toggle(&s, &m[i], err, sizeof(err)) < 0;
		if (!rc)
			printf("%s : %s\n", mod_name(&m[i]), sub);
	} else if (!strcmp(sub, "update")) {
		MrVersion *up;
		int cnt;
		if (mods_updates(&s, m, n, &up, &cnt, err, sizeof(err)) < 0) {
			rc = 1;
		} else if (cnt == 0) {
			printf("%s\n", _(M_MODS_NO_UPDATE));
		} else {
			printf(_(M_MODS_UPDATES), cnt);
			printf("\n");
			for (int i = 0; i < n; i++)
				if (up[i].id[0])
					printf("  %s %s -> %s\n", upad(mod_name(&m[i]), 36), mod_version(&m[i]),
					       up[i].version_number);
			int go = arg && !strcmp(arg, "--yes");
			if (!go) {
				printf("%s", _(M_MODS_CONFIRM_UPDATE));
				fflush(stdout);
				go = ask_yes();
			}
			int done = 0;
			for (int i = 0; go && i < n && rc == 0; i++)
				if (up[i].id[0]) {
					if (mods_update_one(&s, &m[i], &up[i], cli_progress, err, sizeof(err)) < 0)
						rc = 1;
					else
						done++;
				}
			if (go) {
				printf(_(M_MODS_UPDATED), done);
				printf("\n");
			}
		}
		free(up);
	} else if (!strcmp(sub, "export")) {
		char out[PATH_MAX];
		int nref, nemb;
		if (modpack_export(&s, out, sizeof(out), &nref, &nemb, err, sizeof(err)) < 0)
			rc = 1;
		else {
			printf(_(M_MODS_EXPORTED), out, nref, nemb);
			printf("\n");
		}
	} else {
		usage();
		rc = 2;
	}
	if (rc == 1 && err[0])
		fprintf(stderr, "curseslight: %s\n", err);
	free(m);
	return rc;
}

static int cmd_info(void)
{
	SysInfo si = {0};
	sysinfo_update(&si);
	usleep(300000);
	sysinfo_update(&si);
	char a[32], b[32];
	printf("curseslight %s\n", CSL_VERSION);
	printf("%s %s (%s)\n", upad(_(M_LBL_HOST), 14), si.hostname, si.os);
	printf("%s %s\n", upad(_(M_LBL_LOCAL_IP), 14), si.local_ip);
	public_ip_start();
	const char *ip = NULL;
	for (int i = 0; i < 50 && !(ip = public_ip_get()); i++)
		usleep(100000);
	printf("%s %s\n", upad(_(M_LBL_PUBLIC_IP), 14), ip ? ip : "?");
	printf("%s %.1f%% (%d %s), %s %.2f %.2f %.2f\n", upad("CPU", 14), si.cpu_pct, si.ncpu, _(M_CORES), _(M_LOAD),
	       si.load[0], si.load[1], si.load[2]);
	fmt_bytes((si.mem_total_kb - si.mem_avail_kb) * 1024, a, sizeof(a));
	fmt_bytes(si.mem_total_kb * 1024, b, sizeof(b));
	printf("%s %s / %s\n", upad("RAM", 14), a, b);
	fmt_bytes(si.disk_total - si.disk_free, a, sizeof(a));
	fmt_bytes(si.disk_total, b, sizeof(b));
	printf("%s %s / %s (%s)\n", upad(_(M_DISK), 14), a, b, g_paths.home);
	fmt_duration(si.uptime_s, a, sizeof(a));
	printf("%s %s\n", upad(_(M_UPTIME), 14), a);
	printf("%s %s\n", upad(_(M_LBL_BACKEND), 14), svc_backend_name());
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
			printf("curseslight %s\n", CSL_VERSION);
			return 0;
		} else
			break;
	}
	/* Partie root du pare-feu (lancée par curseslight via sudo) : ne touche pas à
	 * la configuration de l'utilisateur root. */
	if (i + 1 < argc && !strcmp(argv[i], "firewall") && argv[i + 1][0] == '_') {
		i18n_set(lang);
		return fw_root_main(argc - i - 1, argv + i + 1);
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
	if (!strcmp(cmd, "firewall") || !strcmp(cmd, "fw"))
		return cmd_firewall(argc - i - 1, argv + i + 1);
	if (!a1) {
		usage();
		return 2;
	}
	if (!strcmp(cmd, "create"))
		return cmd_create(argc - i - 1, argv + i + 1);
	if (!strcmp(cmd, "mods"))
		return cmd_mods(argc - i - 1, argv + i + 1);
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
