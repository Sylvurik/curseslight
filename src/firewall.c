/* curseslight - gestionnaire de serveurs Minecraft
 * firewall.c : pare-feu nftables (table dédiée "inet curseslight").
 * Voir firewall.h pour le fonctionnement général.
 */
#define _GNU_SOURCE
#include "firewall.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "config.h"
#include "i18n.h"
#include "server.h"
#include "util.h"

#define FW_DEFAULT_TIMEOUT 60

/* Chemins (modifiables par variables d'environnement pour les tests ;
 * sudo les efface de toute façon en usage normal). */
static const char *env_or(const char *var, const char *def)
{
	const char *v = getenv(var);
	return v && *v ? v : def;
}
static const char *etc_dir(void) { return env_or("CSL_FW_ETC", "/etc/curseslight"); }
static const char *run_dir(void) { return env_or("CSL_FW_RUN", "/run/curseslight"); }
/* Emplacement du pare-feu installé sous l'ancien nom (mcsm). */
static const char *legacy_etc_dir(void) { return env_or("CSL_FW_LEGACY_ETC", "/etc/mcsm"); }
static const char *unit_dir(void) { return env_or("CSL_FW_UNITDIR", "/etc/systemd/system"); }

static void path_in(const char *dir, const char *name, char *out, size_t len)
{
	snprintf(out, len, "%s/%s", dir, name);
}

/* ------------------------------------------------------------------ */
/* Listes de ports                                                     */
/* ------------------------------------------------------------------ */

static void add_sorted(int *v, int *n, int port)
{
	if (port < 1 || port > 65535 || *n >= FW_MAX_PORTS)
		return;
	int i = 0;
	while (i < *n && v[i] < port)
		i++;
	if (i < *n && v[i] == port)
		return;
	memmove(v + i + 1, v + i, sizeof(int) * (size_t)(*n - i));
	v[i] = port;
	(*n)++;
}

void fw_add(FwPorts *p, int port, int udp)
{
	if (udp)
		add_sorted(p->udp, &p->nudp, port);
	else
		add_sorted(p->tcp, &p->ntcp, port);
}

int fw_equal(const FwPorts *a, const FwPorts *b)
{
	return a->ntcp == b->ntcp && a->nudp == b->nudp &&
	       !memcmp(a->tcp, b->tcp, sizeof(int) * (size_t)a->ntcp) &&
	       !memcmp(a->udp, b->udp, sizeof(int) * (size_t)a->nudp);
}

void fw_parse_list(const char *s, int *out, int *n, int max)
{
	while (s && *s) {
		while (*s && !isdigit((unsigned char)*s))
			s++;
		if (!*s)
			break;
		char *end;
		long v = strtol(s, &end, 10);
		s = end;
		if (*n < max)
			add_sorted(out, n, (int)v);
	}
}

void fw_format_list(const int *v, int n, char *out, size_t len)
{
	out[0] = '\0';
	for (int i = 0; i < n; i++) {
		size_t l = strlen(out);
		snprintf(out + l, len - l, "%s%d", i ? "," : "", v[i]);
	}
}

/* ------------------------------------------------------------------ */
/* Côté utilisateur : ce qu'il faut ouvrir                             */
/* ------------------------------------------------------------------ */

static int sshd_ports_from(const char *file, FwPorts *p)
{
	char *d = read_file(file, NULL);
	if (!d)
		return 0;
	int found = 0;
	char *save = NULL;
	for (char *l = strtok_r(d, "\n", &save); l; l = strtok_r(NULL, "\n", &save)) {
		while (*l == ' ' || *l == '\t')
			l++;
		if (strncasecmp(l, "Port", 4) == 0 && (l[4] == ' ' || l[4] == '\t')) {
			int port = atoi(l + 5);
			if (port > 0) {
				fw_add(p, port, 0);
				found = 1;
			}
		}
	}
	free(d);
	return found;
}

void fw_ssh_ports(FwPorts *p)
{
	int found = 0;
	/* Port de la connexion SSH en cours : "ip_client port_client ip_serveur port_serveur" */
	const char *sc = getenv("SSH_CONNECTION");
	if (sc) {
		int port = 0;
		if (sscanf(sc, "%*s %*s %*s %d", &port) == 1 && port > 0) {
			fw_add(p, port, 0);
			found = 1;
		}
	}
	const char *cfg = env_or("CSL_SSHD_CONFIG", "/etc/ssh/sshd_config");
	if (sshd_ports_from(cfg, p))
		found = 1;
	char pat[PATH_MAX];
	snprintf(pat, sizeof(pat), "%s.d/*.conf", cfg);
	glob_t g;
	if (glob(pat, 0, NULL, &g) == 0)
		for (size_t i = 0; i < g.gl_pathc; i++)
			if (sshd_ports_from(g.gl_pathv[i], p))
				found = 1;
	globfree(&g);
	if (!found)
		fw_add(p, 22, 0);
}

static void push_rule(FwRule **rules, int *n, int *cap, int port, int udp, const char *what)
{
	if (!rules)
		return;
	if (*n == *cap) {
		*cap = *cap ? *cap * 2 : 16;
		*rules = xrealloc(*rules, sizeof(FwRule) * (size_t)*cap);
	}
	FwRule *r = &(*rules)[(*n)++];
	r->port = port;
	r->udp = udp;
	sstrcpy(r->what, sizeof(r->what), what);
}

void fw_desired(FwPorts *p, FwRule **rules, int *nrules)
{
	memset(p, 0, sizeof(*p));
	int n = 0, cap = 0;
	if (rules)
		*rules = NULL;
	FwPorts ssh = {0};
	fw_ssh_ports(&ssh);
	for (int i = 0; i < ssh.ntcp; i++) {
		fw_add(p, ssh.tcp[i], 0);
		push_rule(rules, &n, &cap, ssh.tcp[i], 0, "SSH");
	}
	Server *v;
	int ns = server_list(&v);
	for (int i = 0; i < ns; i++) {
		fw_add(p, v[i].port, 0);
		push_rule(rules, &n, &cap, v[i].port, 0, v[i].name);
		/* Port "query" (UDP) si activé dans server.properties. */
		char pp[PATH_MAX];
		snprintf(pp, sizeof(pp), "%s/server.properties", v[i].dir);
		KV kv;
		kv_init(&kv);
		kv_load(&kv, pp);
		if (!strcmp(kv_get(&kv, "enable-query", "false"), "true")) {
			int q = kv_get_int(&kv, "query.port", v[i].port);
			char what[64];
			snprintf(what, sizeof(what), "%s (query)", v[i].name);
			fw_add(p, q, 1);
			push_rule(rules, &n, &cap, q, 1, what);
		}
		kv_free(&kv);
	}
	free(v);
	int extra[FW_MAX_PORTS], ne = 0;
	fw_parse_list(g_conf.fw_tcp, extra, &ne, FW_MAX_PORTS);
	for (int i = 0; i < ne; i++) {
		fw_add(p, extra[i], 0);
		push_rule(rules, &n, &cap, extra[i], 0, _(M_FW_MANUAL));
	}
	ne = 0;
	fw_parse_list(g_conf.fw_udp, extra, &ne, FW_MAX_PORTS);
	for (int i = 0; i < ne; i++) {
		fw_add(p, extra[i], 1);
		push_rule(rules, &n, &cap, extra[i], 1, _(M_FW_MANUAL));
	}
	if (nrules)
		*nrules = n;
}

static int parse_header(const char *file, const char *tag, FwPorts *p)
{
	char *d = read_file(file, NULL);
	if (!d)
		return -1;
	/* Première ligne : "# curseslight-firewall tcp=22,25565 udp=" */
	int ok = -1;
	if (str_starts(d, tag)) {
		char *nl = strchr(d, '\n');
		if (nl)
			*nl = '\0';
		char *t = strstr(d, "tcp="), *u = strstr(d, "udp=");
		if (u)
			u[-1] = '\0';
		if (t)
			fw_parse_list(t + 4, p->tcp, &p->ntcp, FW_MAX_PORTS);
		if (u)
			fw_parse_list(u + 4, p->udp, &p->nudp, FW_MAX_PORTS);
		ok = 0;
	}
	free(d);
	return ok;
}

int fw_applied(FwPorts *p)
{
	memset(p, 0, sizeof(*p));
	char f[PATH_MAX];
	path_in(etc_dir(), "firewall.nft", f, sizeof(f));
	if (parse_header(f, "# curseslight-firewall ", p) == 0)
		return 0;
	memset(p, 0, sizeof(*p));
	path_in(legacy_etc_dir(), "firewall.nft", f, sizeof(f));
	return parse_header(f, "# mcsm-firewall ", p) == 0 ? 1 : -1;
}

int fw_state(void)
{
	FwPorts a, d;
	int r = fw_applied(&a);
	if (r < 0)
		return -1;
	if (r == 1)
		return 0; /* pare-feu de l'ancien nom (mcsm) : à réappliquer */
	fw_desired(&d, NULL, NULL);
	return fw_equal(&a, &d) ? 1 : 0;
}

static const char *find_nft(void)
{
	static char path[PATH_MAX];
	const char *e = getenv("CSL_NFT");
	if (e && *e)
		return e;
	const char *cands[] = {"/usr/sbin/nft", "/sbin/nft", "/usr/bin/nft", "/usr/local/sbin/nft"};
	for (size_t i = 0; i < ARRAY_LEN(cands); i++)
		if (access(cands[i], X_OK) == 0) {
			sstrcpy(path, sizeof(path), cands[i]);
			return path;
		}
	return NULL;
}

int fw_nft_available(void)
{
	return find_nft() != NULL;
}

const char *fw_other_firewall(void)
{
	const char *names[] = {"ufw", "firewalld"};
	for (size_t i = 0; i < ARRAY_LEN(names); i++) {
		const char *argv[] = {"systemctl", "is-active", "--quiet", names[i], NULL};
		if (run_cmd(argv, NULL, NULL, 0) == 0)
			return names[i];
	}
	return NULL;
}

int fw_timeout(void)
{
	int t = atoi(env_or("CSL_FW_TIMEOUT", "0"));
	return t >= 5 && t <= 600 ? t : FW_DEFAULT_TIMEOUT;
}

int fw_priv(const char *sub, const FwPorts *p, int interactive)
{
	const char *argv[24];
	int a = 0;
	int root = geteuid() == 0;
	if (!root) {
		argv[a++] = "sudo";
		if (!interactive)
			argv[a++] = "-n";
		argv[a++] = "--";
	}
	argv[a++] = self_exe();
	argv[a++] = "--lang";
	argv[a++] = i18n_lang() == LANG_EN ? "en" : "fr";
	argv[a++] = "firewall";
	argv[a++] = sub;
	char tcp[1024], udp[1024], to[16];
	if (p) {
		fw_format_list(p->tcp, p->ntcp, tcp, sizeof(tcp));
		fw_format_list(p->udp, p->nudp, udp, sizeof(udp));
		snprintf(to, sizeof(to), "%d", fw_timeout());
		argv[a++] = "--tcp";
		argv[a++] = tcp;
		argv[a++] = "--udp";
		argv[a++] = udp;
		argv[a++] = "--timeout";
		argv[a++] = to;
	}
	argv[a] = NULL;
	if (!interactive)
		return run_cmd(argv, NULL, NULL, 0);
	/* Mode interactif : le terminal est partagé (invite du mot de passe sudo). */
	fflush(stdout);
	pid_t pid = fork();
	if (pid < 0)
		return -1;
	if (pid == 0) {
		execvp(argv[0], (char *const *)argv);
		_exit(127);
	}
	int st;
	while (waitpid(pid, &st, 0) < 0)
		if (errno != EINTR)
			return -1;
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* ------------------------------------------------------------------ */
/* Règles nftables                                                     */
/* ------------------------------------------------------------------ */

char *fw_ruleset(const FwPorts *p)
{
	char tcp[1024], udp[1024];
	fw_format_list(p->tcp, p->ntcp, tcp, sizeof(tcp));
	fw_format_list(p->udp, p->nudp, udp, sizeof(udp));
	char tset[1200] = "", uset[1200] = "";
	if (p->ntcp)
		snprintf(tset, sizeof(tset), "\t\ttcp dport { %s } accept comment \"curseslight\"\n", tcp);
	if (p->nudp)
		snprintf(uset, sizeof(uset), "\t\tudp dport { %s } accept comment \"curseslight\"\n", udp);
	return xasprintf("# curseslight-firewall tcp=%s udp=%s\n"
			 "# Généré par curseslight (curseslight firewall). Ne pas modifier : relancez « curseslight firewall apply ».\n"
			 "# Les trois lignes suivantes remplacent la table de façon atomique.\n"
			 "table inet curseslight\n"
			 "delete table inet curseslight\n"
			 "table inet curseslight {\n"
			 "\tchain input {\n"
			 "\t\ttype filter hook input priority filter; policy drop;\n"
			 "\t\tiif \"lo\" accept\n"
			 "\t\tct state established,related accept\n"
			 "\t\tct state invalid drop\n"
			 "\t\tmeta l4proto { icmp, ipv6-icmp } accept\n"
			 "\t\tudp sport 67 udp dport 68 accept comment \"DHCP\"\n"
			 "\t\tudp sport 547 udp dport 546 accept comment \"DHCPv6\"\n"
			 "%s%s"
			 "\t}\n"
			 "}\n",
			 tcp, udp, tset, uset);
}

/* ------------------------------------------------------------------ */
/* Côté root                                                           */
/* ------------------------------------------------------------------ */

static int nft_run(const char *a1, const char *a2, const char *a3, const char *a4, char **out)
{
	const char *nft = find_nft();
	if (!nft) {
		if (out)
			*out = xstrdup("nft: introuvable / not found");
		return -1;
	}
	const char *argv[] = {nft, a1, a2, a3, a4, NULL};
	char *o = NULL;
	int rc = run_cmd(argv, NULL, &o, 1);
	if (out)
		*out = o;
	else
		free(o);
	return rc;
}

static int systemd_present(void)
{
	return dir_exists("/run/systemd/system") || getenv("CSL_FW_FORCE_SYSTEMD");
}

static void systemctl(const char *a1, const char *a2)
{
	const char *argv[] = {"systemctl", a1, a2, NULL};
	run_cmd(argv, NULL, NULL, 0);
}

static void service_install(const char *rules)
{
	if (!systemd_present())
		return;
	char unit[PATH_MAX];
	path_in(unit_dir(), "curseslight-firewall.service", unit, sizeof(unit));
	const char *nft = find_nft();
	char *txt = xasprintf("# Généré par curseslight - recharge le pare-feu curseslight au démarrage\n"
			      "[Unit]\n"
			      "Description=curseslight firewall (nftables table inet curseslight)\n"
			      "DefaultDependencies=no\n"
			      "Wants=network-pre.target\n"
			      "Before=network-pre.target shutdown.target\n"
			      "After=nftables.service firewalld.service ufw.service\n"
			      "Conflicts=shutdown.target\n"
			      "\n"
			      "[Service]\n"
			      "Type=oneshot\n"
			      "RemainAfterExit=yes\n"
			      "ExecStart=%s -f %s\n"
			      "\n"
			      "[Install]\n"
			      "WantedBy=sysinit.target\n",
			      nft ? nft : "/usr/sbin/nft", rules);
	char *old = read_file(unit, NULL);
	int same = old && !strcmp(old, txt);
	free(old);
	if (!same) {
		mkdir_p(unit_dir(), 0755);
		write_file(unit, txt, strlen(txt), 0644);
		systemctl("daemon-reload", NULL);
	}
	free(txt);
	systemctl("enable", "curseslight-firewall.service");
}

static void service_remove(void)
{
	if (!systemd_present())
		return;
	char unit[PATH_MAX];
	path_in(unit_dir(), "curseslight-firewall.service", unit, sizeof(unit));
	if (!file_exists(unit))
		return;
	systemctl("disable", "curseslight-firewall.service");
	unlink(unit);
	systemctl("daemon-reload", NULL);
}

typedef struct {
	char cur[PATH_MAX], prev[PATH_MAX], newf[PATH_MAX], pend[PATH_MAX];
} FwFiles;

static void files(FwFiles *f)
{
	path_in(etc_dir(), "firewall.nft", f->cur, sizeof(f->cur));
	path_in(etc_dir(), "firewall.nft.prev", f->prev, sizeof(f->prev));
	path_in(etc_dir(), "firewall.nft.new", f->newf, sizeof(f->newf));
	path_in(run_dir(), "firewall.pending", f->pend, sizeof(f->pend));
}

/* Lit le fichier "pid first" d'une application en attente de confirmation. */
static int read_pending(const FwFiles *f, int *pid, int *first)
{
	char *d = read_file(f->pend, NULL);
	if (!d)
		return -1;
	*pid = 0;
	*first = 0;
	sscanf(d, "%d %d", pid, first);
	free(d);
	return 0;
}

static void stop_pending(const FwFiles *f, int *first)
{
	int pid, fst;
	if (read_pending(f, &pid, &fst) < 0)
		return;
	if (pid > 0)
		kill(pid, SIGTERM);
	unlink(f->pend);
	if (first)
		*first = fst;
}

/* Revient à l'état d'avant la dernière application non confirmée. */
static void do_rollback(const FwFiles *f, int first)
{
	if (!first && file_exists(f->prev)) {
		copy_file(f->prev, f->cur, 0644);
		nft_run("-f", f->cur, NULL, NULL, NULL);
	} else {
		nft_run("delete", "table", "inet", "curseslight", NULL);
		unlink(f->cur);
		service_remove();
	}
}

/* Processus détaché qui restaure les anciennes règles sans confirmation. */
static void spawn_rollback_daemon(const FwFiles *f, int first, int timeout)
{
	pid_t pid = fork();
	if (pid < 0)
		return;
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
		char buf[64];
		int n = snprintf(buf, sizeof(buf), "%d %d\n", (int)getpid(), first);
		write_file(f->pend, buf, (size_t)n, 0600);
		for (int i = 0; i < timeout; i++) {
			sleep(1);
			int p, fs;
			/* Confirmé (fichier supprimé) ou remplacé par une autre application. */
			if (read_pending(f, &p, &fs) < 0 || p != (int)getpid())
				_exit(0);
		}
		do_rollback(f, first);
		unlink(f->pend);
		_exit(0);
	}
	waitpid(pid, NULL, 0);
	/* Attendre que le processus ait écrit son fichier, pour qu'une
	 * confirmation immédiate le trouve. */
	for (int i = 0; i < 40 && !file_exists(f->pend); i++)
		usleep(50000);
}

/* Supprime le pare-feu installé sous l'ancien nom (mcsm). Appelé seulement
 * une fois les nouvelles règles confirmées, pour ne jamais rester sans
 * protection. */
static void legacy_cleanup(void)
{
	char p[PATH_MAX];
	path_in(legacy_etc_dir(), "firewall.nft", p, sizeof(p));
	char unit[PATH_MAX];
	path_in(unit_dir(), "mcsm-firewall.service", unit, sizeof(unit));
	if (!file_exists(p) && !file_exists(unit))
		return;
	nft_run("delete", "table", "inet", "mcsm", NULL);
	unlink(p);
	path_in(legacy_etc_dir(), "firewall.nft.prev", p, sizeof(p));
	unlink(p);
	rmdir(legacy_etc_dir());
	if (systemd_present() && file_exists(unit)) {
		systemctl("disable", "mcsm-firewall.service");
		unlink(unit);
		systemctl("daemon-reload", NULL);
	}
}

static int root_apply(int argc, char **argv)
{
	FwPorts p = {0};
	int timeout = FW_DEFAULT_TIMEOUT;
	for (int i = 1; i + 1 < argc; i += 2) {
		if (!strcmp(argv[i], "--tcp"))
			fw_parse_list(argv[i + 1], p.tcp, &p.ntcp, FW_MAX_PORTS);
		else if (!strcmp(argv[i], "--udp"))
			fw_parse_list(argv[i + 1], p.udp, &p.nudp, FW_MAX_PORTS);
		else if (!strcmp(argv[i], "--timeout"))
			timeout = atoi(argv[i + 1]);
	}
	if (timeout < 0 || timeout > 600)
		timeout = FW_DEFAULT_TIMEOUT;
	if (p.ntcp == 0) { /* au minimum SSH : refuser une liste vide */
		fprintf(stderr, "curseslight: %s\n", _(M_FW_ERR_NO_PORTS));
		return 2;
	}
	if (!find_nft()) {
		fprintf(stderr, "curseslight: %s\n", _(M_FW_NO_NFT));
		return 2;
	}
	FwFiles f;
	files(&f);
	if (mkdir_p(etc_dir(), 0755) < 0 || mkdir_p(run_dir(), 0700) < 0) {
		fprintf(stderr, "curseslight: %s: %s\n", etc_dir(), strerror(errno));
		return 2;
	}
	/* 1. Écrire et vérifier les nouvelles règles sans rien toucher. */
	char *txt = fw_ruleset(&p);
	int w = write_file(f.newf, txt, strlen(txt), 0644);
	free(txt);
	char *out = NULL;
	if (w < 0 || nft_run("-c", "-f", f.newf, NULL, &out) != 0) {
		fprintf(stderr, "curseslight: %s\n%s\n", _(M_FW_ERR_CHECK), out ? out : strerror(errno));
		free(out);
		unlink(f.newf);
		return 2;
	}
	free(out);
	/* 2. Mémoriser l'état à restaurer. Si une application précédente n'est
	 * pas encore confirmée, on garde l'état d'avant celle-ci. */
	int first = 0, pid;
	if (read_pending(&f, &pid, &first) == 0) {
		stop_pending(&f, &first);
	} else if (file_exists(f.cur)) {
		copy_file(f.cur, f.prev, 0644);
		first = 0;
	} else {
		unlink(f.prev);
		first = 1;
	}
	/* 3. Charger. */
	if (rename(f.newf, f.cur) < 0 || nft_run("-f", f.cur, NULL, NULL, &out) != 0) {
		fprintf(stderr, "curseslight: %s\n%s\n", _(M_FW_ERR_LOAD), out ? out : strerror(errno));
		free(out);
		do_rollback(&f, first);
		return 2;
	}
	free(out);
	service_install(f.cur);
	char tcp[1024], udp[1024];
	fw_format_list(p.tcp, p.ntcp, tcp, sizeof(tcp));
	fw_format_list(p.udp, p.nudp, udp, sizeof(udp));
	printf(_(M_FW_APPLIED), tcp, *udp ? udp : "-");
	printf("\n");
	if (!systemd_present())
		printf("%s\n", _(M_FW_NO_PERSIST));
	if (timeout > 0)
		spawn_rollback_daemon(&f, first, timeout);
	else
		legacy_cleanup();
	return 0;
}

int fw_root_main(int argc, char **argv)
{
	if (geteuid() != 0) {
		fprintf(stderr, "curseslight: %s\n", _(M_FW_NEED_ROOT));
		return 2;
	}
	umask(022);
	FwFiles f;
	files(&f);
	const char *sub = argv[0];
	if (!strcmp(sub, "_apply"))
		return root_apply(argc, argv);
	if (!strcmp(sub, "_confirm")) {
		int pid, first;
		if (read_pending(&f, &pid, &first) < 0) {
			printf("%s\n", _(M_FW_NOTHING_PENDING));
			return 3;
		}
		stop_pending(&f, NULL);
		legacy_cleanup();
		printf("%s\n", _(M_FW_CONFIRMED));
		return 0;
	}
	if (!strcmp(sub, "_rollback")) {
		int pid, first;
		if (read_pending(&f, &pid, &first) < 0) {
			printf("%s\n", _(M_FW_NOTHING_PENDING));
			return 3;
		}
		stop_pending(&f, &first);
		do_rollback(&f, first);
		printf("%s\n", _(M_FW_ROLLED_BACK));
		return 0;
	}
	if (!strcmp(sub, "_disable")) {
		stop_pending(&f, NULL);
		nft_run("delete", "table", "inet", "curseslight", NULL);
		unlink(f.cur);
		unlink(f.prev);
		service_remove();
		legacy_cleanup();
		printf("%s\n", _(M_FW_DISABLED));
		return 0;
	}
	fprintf(stderr, "curseslight: firewall %s ?\n", sub);
	return 2;
}
