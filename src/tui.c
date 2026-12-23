/* curseslight - gestionnaire de serveurs Minecraft
 * tui.c : interface ncurses (tableau de bord, console, joueurs,
 *         sauvegardes, paramètres, Java, création de serveur).
 */
#define _GNU_SOURCE
#include "tui.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "backup.h"
#include "config.h"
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
#include "ui.h"
#include "util.h"

/* ================================================================== */
/* État des serveurs (rafraîchi périodiquement)                        */
/* ================================================================== */

typedef struct {
	Server cfg;
	SvcStatus st;
	Rcon rcon;
	int rcon_err;
	double rcon_next;
	PlayerList pl;
	int pl_ok;
	double last_list;
	long long rss_kb;
	double cpu;
} SV;

static SV *g_sv;
static int g_nsv;
static SysInfo g_si;
static double g_last_poll;
static int g_linger = -1;
static volatile sig_atomic_t g_quit;

static double mono(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static SV *sv_find(const char *name)
{
	for (int i = 0; i < g_nsv; i++)
		if (!strcmp(g_sv[i].cfg.name, name))
			return &g_sv[i];
	return NULL;
}

static void sv_poll(int force);
static void fw_maybe_propose(void);
static int g_fw_state = -1; /* voir fw_state() */

static void sv_reload(void)
{
	Server *list;
	int n = server_list(&list);
	SV *nv = xcalloc((size_t)(n ? n : 1), sizeof(SV));
	for (int i = 0; i < n; i++) {
		SV *old = sv_find(list[i].name);
		if (old) {
			nv[i] = *old;
			old->rcon.fd = -1; /* connexion transférée */
		} else {
			rcon_init(&nv[i].rcon);
		}
		nv[i].cfg = list[i];
	}
	for (int i = 0; i < g_nsv; i++)
		rcon_close(&g_sv[i].rcon);
	free(g_sv);
	free(list);
	g_sv = nv;
	g_nsv = n;
	sv_poll(1);
}

static void sv_poll_one(SV *sv, double now, int force)
{
	svc_status(&sv->cfg, &sv->st);
	sv->rss_kb = 0;
	sv->cpu = 0;
	if (sv->st.pid > 0)
		proc_stats(sv->st.pid, &sv->rss_kb, &sv->cpu);
	if (sv->st.state != SVC_RUNNING) {
		rcon_close(&sv->rcon);
		sv->pl_ok = 0;
		sv->rcon_err = 0;
		return;
	}
	if (!rcon_is_open(&sv->rcon) && (now >= sv->rcon_next || force)) {
		sv->rcon_err = server_rcon(&sv->cfg, &sv->rcon);
		if (sv->rcon_err != RCON_OK)
			sv->rcon_next = now + 5;
		else
			sv->last_list = 0;
	}
	if (rcon_is_open(&sv->rcon) && (force || now - sv->last_list >= 5)) {
		char *resp = NULL;
		if (rcon_command(&sv->rcon, "list", &resp) == RCON_OK) {
			sv->pl_ok = players_parse_list(resp, &sv->pl) == 0;
		} else {
			sv->pl_ok = 0;
		}
		free(resp);
		sv->last_list = now;
	}
}

static void sv_poll(int force)
{
	double now = mono();
	if (!force && now - g_last_poll < 2.0)
		return;
	g_last_poll = now;
	sysinfo_update(&g_si);
	g_fw_state = fw_state();
	for (int i = 0; i < g_nsv; i++)
		sv_poll_one(&g_sv[i], now, force);
}

/* Rafraîchit immédiatement un seul serveur (après une action). */
static void sv_refresh(SV *sv)
{
	sv_poll_one(sv, mono(), 1);
}

static const char *sv_state(const SV *sv, int *attr)
{
	switch (sv->st.state) {
	case SVC_RUNNING:
		if (rcon_is_open(&sv->rcon)) {
			*attr = A_OK;
			return _(M_ST_ONLINE);
		}
		if (sv->rcon_err == RCON_EAUTH) {
			*attr = A_ERR;
			return _(M_ST_RCON_REFUSED);
		}
		*attr = A_WARN;
		return _(M_ST_STARTING);
	case SVC_STARTING: *attr = A_WARN; return _(M_ST_STARTING);
	case SVC_RESTARTING: *attr = A_WARN; return _(M_ST_RESTARTING);
	case SVC_STOPPING: *attr = A_WARN; return _(M_ST_STOPPING);
	case SVC_FAILED: *attr = A_ERR; return _(M_ST_CRASHED);
	default: *attr = A_DIMC; return _(M_ST_STOPPED);
	}
}

static const char *type_label(const Server *s)
{
	if (!strcmp(s->type, "vanilla"))
		return "Vanilla";
	if (!strcmp(s->type, "forge"))
		return "Forge";
	if (!strcmp(s->type, "neoforge"))
		return "NeoForge";
	if (!strcmp(s->type, "fabric"))
		return "Fabric";
	return _(M_TYPE_CUSTOM_SHORT);
}

/* ================================================================== */
/* Actions                                                            */
/* ================================================================== */

static void act_start(SV *sv)
{
	char err[1024] = "";
	if (svc_is_active(sv->st.state)) {
		ui_flash(A_WARN, _(M_ALREADY_RUNNING), sv->cfg.name);
		return;
	}
	ui_wait(sv->cfg.name, _(M_STARTING_WAIT));
	if (svc_start(&sv->cfg, err, sizeof(err)) < 0) {
		ui_message(_(M_ERROR), err);
		return;
	}
	ui_flash(A_OK, _(M_STARTED), sv->cfg.name);
	sv_refresh(sv);
}

static void act_stop(SV *sv)
{
	char err[1024] = "";
	if (!svc_is_active(sv->st.state)) {
		ui_flash(A_WARN, _(M_NOT_RUNNING), sv->cfg.name);
		return;
	}
	if (sv->pl_ok && sv->pl.online > 0) {
		char q[256];
		snprintf(q, sizeof(q), _(M_CONFIRM_STOP_PLAYERS), sv->pl.online);
		if (!ui_confirm(sv->cfg.name, q))
			return;
	}
	rcon_close(&sv->rcon);
	if (svc_stop(&sv->cfg, 0, err, sizeof(err)) < 0) {
		ui_message(_(M_ERROR), err);
		return;
	}
	ui_flash(A_OK, _(M_STOPPING), sv->cfg.name);
	sv_refresh(sv);
}

static void act_restart(SV *sv)
{
	char err[1024] = "";
	if (!svc_is_active(sv->st.state)) {
		act_start(sv);
		return;
	}
	ui_wait(sv->cfg.name, _(M_RESTARTING_WAIT));
	rcon_close(&sv->rcon);
	if (svc_restart(&sv->cfg, err, sizeof(err)) < 0) {
		ui_message(_(M_ERROR), err);
		return;
	}
	ui_flash(A_OK, _(M_RESTARTED), sv->cfg.name);
	sv_refresh(sv);
}

/* Exécute une commande RCON et renvoie la réponse (à libérer) ou NULL. */
static char *sv_rcon(SV *sv, const char *cmd)
{
	if (sv->st.state != SVC_RUNNING) {
		ui_flash(A_ERR, "%s", _(M_MUST_RUN));
		return NULL;
	}
	if (!rcon_is_open(&sv->rcon))
		sv->rcon_err = server_rcon(&sv->cfg, &sv->rcon);
	if (!rcon_is_open(&sv->rcon)) {
		ui_flash(A_ERR, "%s", sv->rcon_err == RCON_EAUTH ? _(M_RCON_AUTH) : _(M_RCON_UNAVAILABLE));
		return NULL;
	}
	char *resp = NULL;
	if (rcon_command(&sv->rcon, cmd, &resp) != RCON_OK) {
		ui_flash(A_ERR, "%s", _(M_RCON_UNAVAILABLE));
		return NULL;
	}
	return resp;
}

/* ================================================================== */
/* Console                                                            */
/* ================================================================== */

enum { LK_LOG, LK_CMD, LK_RESP, LK_INFO, LK_ERR };

typedef struct {
	char *text;
	int kind;
} LogLine;

typedef struct {
	LogLine *v;
	int n, cap;
} LogBuf;

#define LOG_MAX 5000

static void log_add(LogBuf *b, int kind, const char *text)
{
	/* Connexions RCON de curseslight lui-même : du bruit dans la console. */
	if (kind == LK_LOG && strstr(text, "RCON Client /127.0.0.1"))
		return;
	if (b->n >= LOG_MAX) {
		int drop = 1000;
		for (int i = 0; i < drop; i++)
			free(b->v[i].text);
		memmove(b->v, b->v + drop, sizeof(LogLine) * (size_t)(b->n - drop));
		b->n -= drop;
	}
	if (b->n == b->cap) {
		b->cap = b->cap ? b->cap * 2 : 512;
		b->v = xrealloc(b->v, sizeof(LogLine) * (size_t)b->cap);
	}
	char *t = xstrdup(text);
	/* Retire les caractères de contrôle (codes ANSI, tabulations...). */
	char *w = t;
	for (char *p = t; *p; p++) {
		if (*p == '\033') {
			if (p[1] == '[') {
				p += 2;
				while (*p && !(*p >= '@' && *p <= '~'))
					p++;
				if (!*p)
					break;
			}
			continue;
		}
		if (*p == '\t')
			*w++ = ' ';
		else if ((unsigned char)*p >= 32)
			*w++ = *p;
	}
	*w = '\0';
	strip_mc_colors(t);
	b->v[b->n].text = t;
	b->v[b->n].kind = kind;
	b->n++;
}

static void log_add_multi(LogBuf *b, int kind, const char *text)
{
	char *c = xstrdup(text), *save = NULL;
	int any = 0;
	for (char *l = strtok_r(c, "\n", &save); l; l = strtok_r(NULL, "\n", &save)) {
		log_add(b, kind, l);
		any = 1;
	}
	if (!any && kind == LK_RESP)
		log_add(b, kind, _(M_NO_RESPONSE));
	free(c);
}

static void log_free(LogBuf *b)
{
	for (int i = 0; i < b->n; i++)
		free(b->v[i].text);
	free(b->v);
	memset(b, 0, sizeof(*b));
}

typedef struct {
	char path[PATH_MAX];
	FILE *f;
	ino_t ino;
	long off;
	char partial[8192];
	int opened_once;
} Tail;

static void tail_poll(Tail *t, LogBuf *b)
{
	struct stat st;
	if (stat(t->path, &st) < 0) {
		if (t->f) {
			fclose(t->f);
			t->f = NULL;
		}
		return;
	}
	if (!t->f || st.st_ino != t->ino || st.st_size < t->off) {
		if (t->f)
			fclose(t->f);
		t->f = fopen(t->path, "r");
		if (!t->f)
			return;
		t->ino = st.st_ino;
		t->partial[0] = '\0';
		if (!t->opened_once) {
			/* Première ouverture : on affiche la fin du fichier. */
			t->off = st.st_size > 65536 ? (long)st.st_size - 65536 : 0;
			fseek(t->f, t->off, SEEK_SET);
			if (t->off > 0) {
				char skip[8192];
				if (fgets(skip, sizeof(skip), t->f))
					t->off += (long)strlen(skip);
			}
		} else {
			t->off = 0;
			log_add(b, LK_INFO, _(M_LOG_NEW_FILE));
		}
		t->opened_once = 1;
	}
	if (st.st_size <= t->off)
		return;
	fseek(t->f, t->off, SEEK_SET);
	char buf[8192];
	size_t r;
	while ((r = fread(buf, 1, sizeof(buf) - 1, t->f)) > 0) {
		t->off += (long)r;
		buf[r] = '\0';
		char *p = buf;
		for (;;) {
			char *nl = strchr(p, '\n');
			if (!nl) {
				size_t pl = strlen(t->partial), l = strlen(p);
				if (pl + l < sizeof(t->partial)) {
					memcpy(t->partial + pl, p, l + 1);
				}
				break;
			}
			*nl = '\0';
			if (t->partial[0]) {
				size_t pl = strlen(t->partial);
				sstrcpy(t->partial + pl, sizeof(t->partial) - pl, p);
				log_add(b, LK_LOG, t->partial);
				t->partial[0] = '\0';
			} else {
				log_add(b, LK_LOG, p);
			}
			p = nl + 1;
		}
	}
	clearerr(t->f);
}

static int log_attr(const LogLine *l)
{
	switch (l->kind) {
	case LK_CMD: return A_KEY;
	case LK_RESP: return A_INFO;
	case LK_INFO: return COLOR_PAIR(CP_MAGENTA) | A_BOLD;
	case LK_ERR: return A_ERR;
	}
	const char *t = l->text;
	if (strstr(t, "/ERROR]") || strstr(t, "/FATAL]") || strstr(t, "Exception") || str_starts(t, "\tat "))
		return A_ERR;
	if (strstr(t, "/WARN]"))
		return A_WARN;
	if (strstr(t, "joined the game") || strstr(t, "left the game") || strstr(t, "Done ("))
		return A_OK;
	if (strstr(t, "<"))
		return 0; /* chat */
	return 0;
}

#define HIST_MAX 200

typedef struct {
	char *v[HIST_MAX];
	int n;
} History;

static void hist_path(const Server *s, char *out, size_t len)
{
	snprintf(out, len, "%s/history-%s.txt", g_paths.cache, s->name);
}

static void hist_load(History *h, const Server *s)
{
	char p[PATH_MAX];
	hist_path(s, p, sizeof(p));
	char *d = read_file(p, NULL);
	if (!d)
		return;
	char *save = NULL;
	for (char *l = strtok_r(d, "\n", &save); l && h->n < HIST_MAX; l = strtok_r(NULL, "\n", &save))
		h->v[h->n++] = xstrdup(l);
	free(d);
}

static void hist_add(History *h, const Server *s, const char *cmd)
{
	if (h->n && !strcmp(h->v[h->n - 1], cmd))
		return;
	if (h->n == HIST_MAX) {
		free(h->v[0]);
		memmove(h->v, h->v + 1, sizeof(char *) * (HIST_MAX - 1));
		h->n--;
	}
	h->v[h->n++] = xstrdup(cmd);
	char p[PATH_MAX];
	hist_path(s, p, sizeof(p));
	FILE *f = fopen(p, "w");
	if (f) {
		for (int i = 0; i < h->n; i++)
			fprintf(f, "%s\n", h->v[i]);
		fclose(f);
	}
}

static void hist_free(History *h)
{
	for (int i = 0; i < h->n; i++)
		free(h->v[i]);
	h->n = 0;
}

static void draw_status_line(SV *sv, int y)
{
	int a;
	const char *st = sv_state(sv, &a);
	move(y, 0);
	attron(A_HEADER);
	for (int i = 0; i < COLS; i++)
		addch(' ');
	attroff(A_HEADER);
	char left[256];
	snprintf(left, sizeof(left), " %s  %s  %s %s", _(M_CONSOLE), sv->cfg.name, type_label(&sv->cfg),
		 sv->cfg.mc_version);
	ui_text(y, 0, COLS, A_HEADER, left, 0);
	char right[256], up[32] = "", mem[32] = "";
	if (sv->st.pid > 0) {
		fmt_duration(sv->st.uptime, up, sizeof(up));
		fmt_bytes(sv->rss_kb * 1024, mem, sizeof(mem));
	}
	if (sv->pl_ok)
		snprintf(right, sizeof(right), "%s %s | %s %d/%d | %s | %.0f%% CPU | %s ", ui_glyph_dot(1), st,
			 _(M_PLAYERS), sv->pl.online, sv->pl.max, mem, sv->cpu, up);
	else
		snprintf(right, sizeof(right), "%s %s ", ui_glyph_dot(svc_is_active(sv->st.state)), st);
	int rl = (int)utf8_len(right);
	ui_text(y, COLS - rl, rl, A_HEADER, right, 0);
}

static void screen_players(const char *name);

static void screen_console(const char *name)
{
	SV *sv = sv_find(name);
	if (!sv)
		return;
	LogBuf lb = {0};
	Tail tail = {0};
	server_log_path(&sv->cfg, tail.path, sizeof(tail.path));
	History hist = {0};
	hist_load(&hist, &sv->cfg);
	int hpos = hist.n;
	LineEdit le;
	le_set(&le, "");
	int scroll = 0;
	if (!file_exists(tail.path))
		log_add(&lb, LK_INFO, _(M_LOG_NONE_YET));
	log_add(&lb, LK_INFO, _(M_CONSOLE_HELP));
	char saved_input[1024] = "";

	for (;;) {
		if (g_quit)
			break;
		sv = sv_find(name);
		if (!sv)
			break;
		sv_poll(0);
		tail_poll(&tail, &lb);
		if (ui_too_small(60, 12)) {
			wint_t c;
			if (ui_getkey(200, &c) == OK && c == 'q')
				break;
			continue;
		}

		erase();
		draw_status_line(sv, 0);
		int h = LINES - 3, w = COLS;
		/* Lignes visuelles (avec retour à la ligne), du bas vers le haut. */
		int need = h + scroll;
		int total_rows = 0;
		for (int i = lb.n - 1; i >= 0; i--) {
			int len = (int)utf8_len(lb.v[i].text);
			total_rows += len ? (len + w - 1) / w : 1;
		}
		if (scroll > total_rows - h)
			scroll = total_rows - h > 0 ? total_rows - h : 0;
		need = h + scroll;
		int row = 0; /* rangée visuelle depuis le bas */
		for (int i = lb.n - 1; i >= 0 && row < need; i--) {
			const char *t = lb.v[i].text;
			int len = (int)utf8_len(t);
			int nrows = len ? (len + w - 1) / w : 1;
			int attr = log_attr(&lb.v[i]);
			for (int k = nrows - 1; k >= 0 && row < need; k--, row++) {
				if (row < scroll)
					continue;
				int y = 1 + h - 1 - (row - scroll);
				const char *chunk = t + utf8_bytes_for(t, (size_t)(k * w));
				ui_text(y, 0, w, attr, chunk, 0);
			}
		}
		if (scroll > 0)
			ui_textf(1, COLS - 30, 30, A_SEL, " %s ", _(M_SCROLLED));
		ui_draw_flash();
		ui_hints(sv->st.state == SVC_RUNNING ? _(M_HINT_CONSOLE) : _(M_HINT_CONSOLE_STOPPED));
		move(LINES - 2, 0);
		clrtoeol();
		ui_text(LINES - 2, 0, 2, A_KEY, "> ", 0);
		curs_set(1);
		le_draw(&le, LINES - 2, 2, COLS - 3, 0);
		refresh();

		wint_t ch;
		int rc = ui_getkey(150, &ch);
		if (rc == ERR)
			continue;
		if (rc == KEY_CODE_YES) {
			switch (ch) {
			case KEY_PPAGE: scroll += h - 2; continue;
			case KEY_NPAGE: scroll = scroll > h - 2 ? scroll - (h - 2) : 0; continue;
			case KEY_UP:
				if (hpos > 0) {
					if (hpos == hist.n)
						le_get(&le, saved_input, sizeof(saved_input));
					hpos--;
					le_set(&le, hist.v[hpos]);
				}
				continue;
			case KEY_DOWN:
				if (hpos < hist.n) {
					hpos++;
					le_set(&le, hpos == hist.n ? saved_input : hist.v[hpos]);
				}
				continue;
			case KEY_F(2):
				curs_set(0);
				screen_players(name);
				continue;
			case KEY_F(5): curs_set(0); act_start(sv); continue;
			case KEY_F(6): curs_set(0); act_stop(sv); continue;
			case KEY_F(7): curs_set(0); act_restart(sv); continue;
			case KEY_RESIZE: clear(); continue;
			case KEY_ENTER: break;
			default: le_key(&le, rc, ch); continue;
			}
		} else if (ch == UI_KEY_ESC) {
			if (scroll > 0) {
				scroll = 0;
				continue;
			}
			break;
		} else if (ch != '\r' && ch != '\n') {
			le_key(&le, rc, ch);
			continue;
		}
		/* Entrée : envoi de la commande */
		char cmd[1024];
		le_get(&le, cmd, sizeof(cmd));
		trim(cmd);
		if (!*cmd)
			continue;
		le_set(&le, "");
		hist_add(&hist, &sv->cfg, cmd);
		hpos = hist.n;
		saved_input[0] = '\0';
		scroll = 0;
		const char *c = cmd[0] == '/' ? cmd + 1 : cmd;
		char echo[1100];
		snprintf(echo, sizeof(echo), "> %s", c);
		log_add(&lb, LK_CMD, echo);
		if (sv->st.state != SVC_RUNNING) {
			log_add(&lb, LK_ERR, _(M_MUST_RUN));
			continue;
		}
		if (!rcon_is_open(&sv->rcon))
			sv->rcon_err = server_rcon(&sv->cfg, &sv->rcon);
		char *resp = NULL;
		if (!rcon_is_open(&sv->rcon) || rcon_command(&sv->rcon, c, &resp) != RCON_OK) {
			log_add(&lb, LK_ERR, sv->rcon_err == RCON_EAUTH ? _(M_RCON_AUTH) : _(M_RCON_UNAVAILABLE));
		} else {
			/* Par RCON, le serveur colle les lignes de « help » sans retour à la
			 * ligne : on recoupe avant chaque commande. */
			if (str_starts(c, "help") && !strchr(resp, '\n')) {
				char *nr = xmalloc(strlen(resp) * 2 + 1), *w = nr;
				for (const char *p = resp; *p; p++) {
					if (*p == '/' && p > resp && p[-1] != ' ' && p[-1] != '/' && p[1] >= 'a' && p[1] <= 'z')
						*w++ = '\n';
					*w++ = *p;
				}
				*w = '\0';
				free(resp);
				resp = nr;
			}
			log_add_multi(&lb, LK_RESP, resp);
		}
		free(resp);
	}
	curs_set(0);
	if (tail.f)
		fclose(tail.f);
	log_free(&lb);
	hist_free(&hist);
}

/* ================================================================== */
/* Joueurs                                                            */
/* ================================================================== */

static void screen_players(const char *name)
{
	int tab = 0, sel = 0;
	const MsgId tabs[] = {M_TAB_ONLINE, M_TAB_WHITELIST, M_TAB_OPS, M_TAB_BANNED};
	char(*list)[48] = NULL;
	int n = 0;
	double last_load = 0;
	for (;;) {
		if (g_quit)
			break;
		SV *sv = sv_find(name);
		if (!sv)
			break;
		sv_poll(0);
		if (mono() - last_load > 2) {
			free(list);
			list = NULL;
			n = 0;
			if (tab == 0) {
				if (sv->pl_ok) {
					list = xcalloc((size_t)(sv->pl.n ? sv->pl.n : 1), 48);
					for (int i = 0; i < sv->pl.n; i++)
						sstrcpy(list[i], 48, sv->pl.names[i]);
					n = sv->pl.n;
				}
			} else {
				PlayerFile pf = tab == 1 ? PF_WHITELIST : tab == 2 ? PF_OPS : PF_BANNED;
				n = players_read_file(&sv->cfg, pf, &list);
			}
			last_load = mono();
		}
		if (sel >= n)
			sel = n ? n - 1 : 0;
		if (ui_too_small(60, 12)) {
			wint_t c;
			if (ui_getkey(200, &c) == OK && c == UI_KEY_ESC)
				break;
			continue;
		}
		erase();
		char title[128];
		snprintf(title, sizeof(title), "%s : %s", _(M_PLAYERS), name);
		ui_box(0, 0, LINES - 2, COLS, title, A_TITLE);
		int x = 2;
		for (int i = 0; i < 4; i++) {
			char t[64];
			snprintf(t, sizeof(t), " %d %s ", i + 1, _(tabs[i]));
			int l = (int)utf8_len(t);
			ui_text(1, x, l, i == tab ? A_SEL : 0, t, 0);
			x += l + 1;
		}
		/* État de la whitelist */
		char pp[PATH_MAX];
		snprintf(pp, sizeof(pp), "%s/server.properties", sv->cfg.dir);
		KV kv;
		kv_init(&kv);
		kv_load(&kv, pp);
		int wl_on = !strcmp(kv_get(&kv, "white-list", "false"), "true");
		kv_free(&kv);
		if (tab == 0 && sv->pl_ok)
			ui_textf(2, 2, COLS - 4, A_DIMC, _(M_ONLINE_COUNT), sv->pl.online, sv->pl.max);
		if (tab == 1)
			ui_textf(2, 2, COLS - 4, wl_on ? A_OK : A_WARN, "%s",
				 wl_on ? _(M_WHITELIST_ON) : _(M_WHITELIST_OFF));
		int h = LINES - 6;
		int top = sel >= h ? sel - h + 1 : 0;
		for (int i = 0; i < h && top + i < n; i++)
			ui_text(3 + i, 2, COLS - 4, top + i == sel ? A_SEL : 0, list[top + i], 1);
		if (n == 0)
			ui_text(3, 2, COLS - 4, A_DIMC,
				tab == 0 && sv->st.state != SVC_RUNNING ? _(M_MUST_RUN) : _(M_EMPTY_LIST), 0);
		ui_draw_flash();
		static const MsgId hints[] = {M_HINT_PL_ONLINE, M_HINT_PL_WHITELIST, M_HINT_PL_OPS, M_HINT_PL_BANNED};
		ui_hints(_(hints[tab]));
		refresh();

		wint_t ch;
		int rc = ui_getkey(500, &ch);
		if (rc == ERR)
			continue;
		const char *who = n ? list[sel] : NULL;
		char cmd[256] = "", input[64] = "";
		if (rc == KEY_CODE_YES) {
			if (ch == KEY_UP && sel > 0)
				sel--;
			else if (ch == KEY_DOWN && sel + 1 < n)
				sel++;
			else if (ch == KEY_LEFT || ch == KEY_RIGHT) {
				tab = (tab + (ch == KEY_LEFT ? 3 : 1)) % 4;
				sel = 0;
				last_load = 0;
			} else if (ch == KEY_RESIZE)
				clear();
			continue;
		}
		if (ch == UI_KEY_ESC || ch == 'q')
			break;
		if (ch == '\t') {
			tab = (tab + 1) % 4;
			sel = 0;
			last_load = 0;
			continue;
		}
		if (ch >= '1' && ch <= '4') {
			tab = (int)(ch - '1');
			sel = 0;
			last_load = 0;
			continue;
		}
		char reason[128] = "";
		switch (ch) {
		case 'a':
			if (tab == 0)
				break;
			if (!ui_input(_(M_ADD_PLAYER), _(M_ASK_PLAYER_NAME), input, sizeof(input)) || !*input)
				break;
			snprintf(cmd, sizeof(cmd), "%s %s",
				 tab == 1 ? "whitelist add" : tab == 2 ? "op" : "ban", input);
			break;
		case 'd':
			if (!who || tab == 0)
				break;
			snprintf(cmd, sizeof(cmd), "%s %s",
				 tab == 1 ? "whitelist remove" : tab == 2 ? "deop" : "pardon", who);
			break;
		case 'k':
			if (!who || tab != 0)
				break;
			if (!ui_input(_(M_KICK), _(M_ASK_REASON), reason, sizeof(reason)))
				break;
			snprintf(cmd, sizeof(cmd), "kick %s %s", who, reason);
			break;
		case 'b':
			if (!who || tab != 0)
				break;
			if (!ui_input(_(M_BAN), _(M_ASK_REASON), reason, sizeof(reason)))
				break;
			snprintf(cmd, sizeof(cmd), "ban %s %s", who, reason);
			break;
		case 'o':
			if (who && tab == 0)
				snprintf(cmd, sizeof(cmd), "op %s", who);
			break;
		case 'w':
			if (who && tab == 0)
				snprintf(cmd, sizeof(cmd), "whitelist add %s", who);
			break;
		case 't':
			if (tab == 1)
				snprintf(cmd, sizeof(cmd), "whitelist %s", wl_on ? "off" : "on");
			break;
		}
		if (!*cmd)
			continue;
		trim(cmd);
		char *resp = sv_rcon(sv, cmd);
		if (resp) {
			ui_flash(A_INFO, "%s", *resp ? resp : cmd);
			free(resp);
			/* Le serveur réécrit ses fichiers JSON : on laisse un instant. */
			usleep(300000);
			sv->last_list = 0;
			sv_refresh(sv);
			last_load = 0;
		}
	}
	free(list);
}

/* ================================================================== */
/* Sauvegardes                                                        */
/* ================================================================== */

static const char *sched_label(const char *s)
{
	if (!strcmp(s, "hourly"))
		return _(M_SCHED_HOURLY);
	if (!strcmp(s, "daily"))
		return _(M_SCHED_DAILY);
	if (!strcmp(s, "weekly"))
		return _(M_SCHED_WEEKLY);
	return _(M_SCHED_OFF);
}

static void screen_backups(const char *name)
{
	int sel = 0;
	BackupInfo *v = NULL;
	int n = -1;
	for (;;) {
		if (g_quit)
			break;
		SV *sv = sv_find(name);
		if (!sv)
			break;
		sv_poll(0);
		if (n < 0)
			n = backup_list(&sv->cfg, &v);
		if (sel >= n)
			sel = n ? n - 1 : 0;
		if (ui_too_small(60, 12)) {
			wint_t c;
			if (ui_getkey(200, &c) == OK && c == UI_KEY_ESC)
				break;
			continue;
		}
		erase();
		char title[128], bdir[PATH_MAX];
		snprintf(title, sizeof(title), "%s : %s", _(M_BACKUPS), name);
		ui_box(0, 0, LINES - 2, COLS, title, A_TITLE);
		server_backup_dir(&sv->cfg, bdir, sizeof(bdir));
		ui_textf(1, 2, COLS - 4, A_DIMC, _(M_BACKUP_HEADER), sched_label(sv->cfg.backup_schedule),
			 sv->cfg.backup_keep, bdir);
		long long total = 0;
		for (int i = 0; i < n; i++)
			total += v[i].size;
		char tb[32];
		fmt_bytes(total, tb, sizeof(tb));
		ui_textf(2, 2, COLS - 4, A_DIMC, _(M_BACKUP_TOTAL), n, tb);
		int h = LINES - 6;
		int top = sel >= h ? sel - h + 1 : 0;
		for (int i = 0; i < h && top + i < n; i++) {
			BackupInfo *b = &v[top + i];
			char date[32], size[32], line[512];
			fmt_time(b->mtime, date, sizeof(date));
			fmt_bytes(b->size, size, sizeof(size));
			snprintf(line, sizeof(line), "%-17s %10s   %s", date, size, b->file);
			ui_text(3 + i, 2, COLS - 4, top + i == sel ? A_SEL : 0, line, 1);
		}
		if (n == 0)
			ui_text(3, 2, COLS - 4, A_DIMC, _(M_NO_BACKUP), 0);
		ui_draw_flash();
		ui_hints(_(M_HINT_BACKUPS));
		refresh();

		wint_t ch;
		int rc = ui_getkey(1000, &ch);
		if (rc == ERR)
			continue;
		if (rc == KEY_CODE_YES) {
			if (ch == KEY_UP && sel > 0)
				sel--;
			else if (ch == KEY_DOWN && sel + 1 < n)
				sel++;
			else if (ch == KEY_RESIZE)
				clear();
			continue;
		}
		if (ch == UI_KEY_ESC || ch == 'q')
			break;
		char err[1024] = "", out[PATH_MAX] = "";
		if (ch == 'n') {
			char tag[64] = "";
			if (!ui_input(_(M_NEW_BACKUP), _(M_ASK_BACKUP_TAG), tag, sizeof(tag)))
				continue;
			/* Le libellé finit dans le nom de fichier : on le nettoie. */
			for (char *p = tag; *p; p++)
				if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') ||
				      *p == '-' || *p == '_'))
					*p = '_';
			ui_wait(_(M_BACKUPS), _(M_BACKUP_RUNNING));
			if (backup_create(&sv->cfg, tag, out, sizeof(out), err, sizeof(err)) < 0)
				ui_message(_(M_ERROR), err);
			else
				ui_flash(A_OK, _(M_BACKUP_DONE), out);
		} else if (ch == 'r' && n) {
			if (svc_is_active(sv->st.state) || sv->st.state == SVC_STOPPING) {
				ui_message(_(M_RESTORE), _(M_ERR_MUST_STOP));
				continue;
			}
			char q[1024];
			snprintf(q, sizeof(q), _(M_CONFIRM_RESTORE), v[sel].file);
			if (!ui_confirm(_(M_RESTORE), q))
				continue;
			ui_wait(_(M_RESTORE), _(M_RESTORE_RUNNING));
			if (backup_restore(&sv->cfg, v[sel].path, err, sizeof(err)) < 0)
				ui_message(_(M_ERROR), err);
			else
				ui_flash(A_OK, "%s", _(M_RESTORE_DONE));
		} else if (ch == 'd' && n) {
			char q[1024];
			snprintf(q, sizeof(q), _(M_CONFIRM_DELETE_BACKUP), v[sel].file);
			if (ui_confirm(_(M_DELETE), q)) {
				if (unlink(v[sel].path) < 0)
					ui_message(_(M_ERROR), strerror(errno));
			}
		} else {
			continue;
		}
		free(v);
		v = NULL;
		n = -1;
	}
	free(v);
}

/* ================================================================== */
/* server.properties                                                  */
/* ================================================================== */

static int prop_protected(const char *k)
{
	return !strcmp(k, "enable-rcon") || !strcmp(k, "rcon.port") || !strcmp(k, "rcon.password") ||
	       !strcmp(k, "server-port");
}

static void screen_properties(const char *name)
{
	int sel = 0, top = 0;
	for (;;) {
		if (g_quit)
			break;
		SV *sv = sv_find(name);
		if (!sv)
			break;
		sv_poll(0);
		char path[PATH_MAX];
		snprintf(path, sizeof(path), "%s/server.properties", sv->cfg.dir);
		KV kv;
		kv_init(&kv);
		kv_load(&kv, path);
		int idx[1024], n = 0;
		for (int i = 0; i < kv.n && n < 1024; i++)
			if (kv.lines[i].key)
				idx[n++] = i;
		if (sel >= n)
			sel = n ? n - 1 : 0;
		if (ui_too_small(60, 12)) {
			kv_free(&kv);
			wint_t c;
			if (ui_getkey(200, &c) == OK && c == UI_KEY_ESC)
				break;
			continue;
		}
		erase();
		char title[128];
		snprintf(title, sizeof(title), "server.properties : %s", name);
		ui_box(0, 0, LINES - 2, COLS, title, A_TITLE);
		ui_text(1, 2, COLS - 4, A_DIMC, _(M_PROPS_INFO), 0);
		int h = LINES - 5;
		if (sel < top)
			top = sel;
		if (sel >= top + h)
			top = sel - h + 1;
		int kw = 32;
		for (int i = 0; i < h && top + i < n; i++) {
			KVLine *l = &kv.lines[idx[top + i]];
			int prot = prop_protected(l->key);
			int a = top + i == sel ? A_SEL : (prot ? A_DIMC : 0);
			char line[1024];
			const char *val = !strcmp(l->key, "rcon.password") ? "********" : l->value;
			snprintf(line, sizeof(line), "%-*s %s", kw, l->key, val);
			ui_text(2 + i, 2, COLS - 4, a, line, 1);
		}
		if (n == 0)
			ui_text(2, 2, COLS - 4, A_DIMC, _(M_PROPS_EMPTY), 0);
		ui_draw_flash();
		ui_hints(_(M_HINT_PROPS));
		refresh();

		wint_t ch;
		int rc = ui_getkey(1000, &ch);
		if (rc == ERR) {
			kv_free(&kv);
			continue;
		}
		if (rc == KEY_CODE_YES) {
			switch (ch) {
			case KEY_UP: if (sel > 0) sel--; break;
			case KEY_DOWN: if (sel + 1 < n) sel++; break;
			case KEY_PPAGE: sel = sel > h ? sel - h : 0; break;
			case KEY_NPAGE: sel = sel + h < n ? sel + h : (n ? n - 1 : 0); break;
			case KEY_RESIZE: clear(); break;
			case KEY_ENTER: ch = '\n'; rc = OK; break;
			}
		}
		if (rc == OK && (ch == UI_KEY_ESC || ch == 'q')) {
			kv_free(&kv);
			break;
		}
		if (rc == OK && (ch == '\n' || ch == '\r') && n) {
			KVLine *l = &kv.lines[idx[sel]];
			if (prop_protected(l->key)) {
				ui_message(l->key, _(M_PROP_PROTECTED));
			} else {
				char val[512];
				sstrcpy(val, sizeof(val), l->value);
				int changed = 0;
				if (!strcmp(val, "true") || !strcmp(val, "false")) {
					sstrcpy(val, sizeof(val), !strcmp(val, "true") ? "false" : "true");
					changed = 1;
				} else {
					char prompt[256];
					snprintf(prompt, sizeof(prompt), _(M_ASK_PROP_VALUE), l->key);
					changed = ui_input(l->key, prompt, val, sizeof(val));
				}
				if (changed) {
					kv_set(&kv, l->key, val);
					if (kv_save(&kv, path) < 0)
						ui_message(_(M_ERROR), strerror(errno));
					else
						ui_flash(A_OK, _(M_PROP_SAVED), l->key, val);
				}
			}
		}
		kv_free(&kv);
	}
}

/* ================================================================== */
/* Java                                                               */
/* ================================================================== */

/* Propose un Java pour une version requise. Renvoie 1 et le chemin si choisi. */
static int choose_java(int required, const char *current, char *out, size_t outlen)
{
	JavaInstall *j;
	ui_wait("Java", _(M_JAVA_DETECTING));
	int n = java_detect(&j, 0);
	const JavaInstall *best = java_best_for(required);
	char **items = xcalloc((size_t)n + 2, sizeof(char *));
	int sel = n;
	for (int i = 0; i < n; i++) {
		const char *mark = "";
		if (best == &j[i])
			mark = _(M_RECOMMENDED);
		else if (j[i].major < required)
			mark = _(M_TOO_OLD);
		items[i] = xasprintf("Java %-3d %-14s %s %s", j[i].major, j[i].version, j[i].path, mark);
		if (current && !strcmp(current, j[i].path))
			sel = i;
		else if (best == &j[i] && (!current || !*current || sel == n))
			sel = i;
	}
	items[n] = xasprintf(_(M_JAVA_DOWNLOAD_ITEM), required);
	items[n + 1] = xstrdup(_(M_JAVA_ENTER_PATH));
	char title[128];
	snprintf(title, sizeof(title), _(M_JAVA_CHOOSE), required);
	int r = ui_menu(title, (const char *const *)items, n + 2, sel, 0);
	for (int i = 0; i < n + 2; i++)
		free(items[i]);
	free(items);
	if (r < 0)
		return 0;
	if (r < n) {
		sstrcpy(out, outlen, j[r].path);
		return 1;
	}
	if (r == n) {
		char err[1024] = "", label[128];
		snprintf(label, sizeof(label), "Eclipse Temurin %d", required);
		if (java_download(required, ui_dl_progress, label, out, outlen, err, sizeof(err)) < 0) {
			ui_message(_(M_ERROR), err);
			return 0;
		}
		return 1;
	}
	char path[PATH_MAX] = "";
	if (!ui_input("Java", _(M_ASK_JAVA_PATH), path, sizeof(path)) || !*path)
		return 0;
	int major;
	if (java_probe(path, &major, NULL, 0) < 0) {
		ui_message(_(M_ERROR), _(M_JAVA_INVALID));
		return 0;
	}
	sstrcpy(out, outlen, path);
	return 1;
}

static void screen_java(void)
{
	int sel = 0;
	JavaInstall *j;
	ui_wait("Java", _(M_JAVA_DETECTING));
	int n = java_detect(&j, 1);
	for (;;) {
		if (g_quit)
			break;
		sv_poll(0);
		if (ui_too_small(60, 12)) {
			wint_t c;
			if (ui_getkey(200, &c) == OK && c == UI_KEY_ESC)
				break;
			continue;
		}
		erase();
		ui_box(0, 0, LINES - 2, COLS, _(M_JAVA_TITLE), A_TITLE);
		ui_text(1, 2, COLS - 4, A_DIMC, _(M_JAVA_INFO), 0);
		for (int i = 0; i < n && i < LINES - 5; i++) {
			char line[PATH_MAX + 128];
			int is_def = !strcmp(g_conf.default_java, j[i].path);
			int users = 0;
			for (int k = 0; k < g_nsv; k++)
				if (!strcmp(g_sv[k].cfg.java, j[i].path))
					users++;
			snprintf(line, sizeof(line), "Java %-3d %-16s %s%s%s", j[i].major, j[i].version, j[i].path,
				 is_def ? _(M_DEFAULT_MARK) : "", j[i].managed ? " (curseslight)" : "");
			ui_text(3 + i, 2, COLS - 4, i == sel ? A_SEL : 0, line, 1);
			if (users) {
				char u[64];
				snprintf(u, sizeof(u), _(M_JAVA_USED_BY), users);
				int ul = (int)utf8_len(u);
				ui_text(3 + i, COLS - 3 - ul, ul, i == sel ? A_SEL : A_DIMC, u, 0);
			}
		}
		if (n == 0)
			ui_text(3, 2, COLS - 4, A_WARN, _(M_JAVA_NONE), 0);
		ui_draw_flash();
		ui_hints(_(M_HINT_JAVA));
		refresh();
		wint_t ch;
		int rc = ui_getkey(1000, &ch);
		if (rc == ERR)
			continue;
		if (rc == KEY_CODE_YES) {
			if (ch == KEY_UP && sel > 0)
				sel--;
			else if (ch == KEY_DOWN && sel + 1 < n)
				sel++;
			else if (ch == KEY_RESIZE)
				clear();
			continue;
		}
		if (ch == UI_KEY_ESC || ch == 'q')
			break;
		if (ch == 'd' && n) {
			sstrcpy(g_conf.default_java, sizeof(g_conf.default_java), j[sel].path);
			config_save();
			ui_flash(A_OK, _(M_JAVA_DEFAULT_SET), j[sel].path);
		} else if (ch == 'r') {
			ui_wait("Java", _(M_JAVA_DETECTING));
			n = java_detect(&j, 1);
		} else if (ch == 't') {
			const char *items[] = {"Java 25 (Minecraft 26.x+)", "Java 21 (Minecraft 1.20.5 - 1.21.x)",
					       "Java 17 (Minecraft 1.18 - 1.20.4)", "Java 11", "Java 8 (Minecraft <= 1.16)"};
			const int majors[] = {25, 21, 17, 11, 8};
			int r = ui_menu(_(M_JAVA_DOWNLOAD), items, 5, 1, 0);
			if (r < 0)
				continue;
			char out[PATH_MAX], err[1024] = "", label[64];
			snprintf(label, sizeof(label), "Eclipse Temurin %d", majors[r]);
			if (java_download(majors[r], ui_dl_progress, label, out, sizeof(out), err, sizeof(err)) < 0)
				ui_message(_(M_ERROR), err);
			else
				ui_flash(A_OK, _(M_JAVA_INSTALLED), out);
			n = java_detect(&j, 0);
		}
	}
}

/* ================================================================== */
/* Paramètres d'un serveur                                            */
/* ================================================================== */

static int ask_int(const char *title, const char *prompt, int cur, int min, int max, int *out)
{
	char buf[32];
	snprintf(buf, sizeof(buf), "%d", cur);
	for (;;) {
		if (!ui_input(title, prompt, buf, sizeof(buf)))
			return 0;
		char *end;
		long v = strtol(buf, &end, 10);
		if (*buf && !*end && v >= min && v <= max) {
			*out = (int)v;
			return 1;
		}
		char e[128];
		snprintf(e, sizeof(e), _(M_ERR_RANGE), min, max);
		ui_message(_(M_ERROR), e);
	}
}

/* Vérifie un port de jeu ; renvoie 1 s'il est utilisable. */
static int check_port(int port, const char *self)
{
	char msg[256];
	if (server_port_taken(port, self) || server_port_taken(port + 10000, self)) {
		snprintf(msg, sizeof(msg), _(M_ERR_PORT_TAKEN), port, port + 10000);
		ui_message(_(M_ERROR), msg);
		return 0;
	}
	if (!port_is_free(port) || !port_is_free(port + 10000)) {
		snprintf(msg, sizeof(msg), _(M_WARN_PORT_BUSY), port, port + 10000);
		return ui_confirm(_(M_WARNING), msg);
	}
	return 1;
}

static void screen_settings(const char *name)
{
	int sel = 0;
	for (;;) {
		if (g_quit)
			break;
		SV *sv = sv_find(name);
		if (!sv)
			break;
		sv_poll(0);
		Server *s = &sv->cfg;
		const int sysd = svc_use_systemd();
		char items[10][PATH_MAX + 64];
		int n = 0;
		snprintf(items[n++], sizeof(items[0]), "%s %d %s", upad(_(M_SET_MEMORY), 28), s->memory_mb, _(M_MB));
		snprintf(items[n++], sizeof(items[0]), "%s %s", upad(_(M_SET_JAVA), 28), s->java);
		snprintf(items[n++], sizeof(items[0]), "%s %s", upad(_(M_SET_JVM_ARGS), 28), *s->jvm_args ? s->jvm_args : "-");
		snprintf(items[n++], sizeof(items[0]), "%s %d  (RCON %d)", upad(_(M_SET_PORT), 28), s->port, s->rcon_port);
		snprintf(items[n++], sizeof(items[0]), "%s %s", upad(_(M_SET_AUTORESTART), 28),
			 s->autorestart ? _(M_YES) : _(M_NO));
		snprintf(items[n++], sizeof(items[0]), "%s %s", upad(_(M_SET_AUTOSTART), 28),
			 !sysd ? _(M_NEEDS_SYSTEMD) : s->autostart ? _(M_YES) : _(M_NO));
		snprintf(items[n++], sizeof(items[0]), "%s %s", upad(_(M_SET_BACKUP_SCHED), 28),
			 !sysd ? _(M_NEEDS_SYSTEMD) : sched_label(s->backup_schedule));
		snprintf(items[n++], sizeof(items[0]), "%s %d", upad(_(M_SET_BACKUP_KEEP), 28), s->backup_keep);
		if (ui_too_small(60, 14)) {
			wint_t c;
			if (ui_getkey(200, &c) == OK && c == UI_KEY_ESC)
				break;
			continue;
		}
		erase();
		char title[128];
		snprintf(title, sizeof(title), "%s : %s", _(M_SETTINGS), name);
		ui_box(0, 0, LINES - 2, COLS, title, A_TITLE);
		ui_text(1, 2, COLS - 4, A_DIMC, _(M_SETTINGS_INFO), 0);
		for (int i = 0; i < n; i++)
			ui_text(3 + i, 2, COLS - 4, i == sel ? A_SEL : 0, items[i], 1);
		ui_textf(4 + n, 2, COLS - 4, A_DIMC, "%s : %s", _(M_FOLDER), s->dir);
		ui_draw_flash();
		ui_hints(_(M_HINT_SETTINGS));
		refresh();
		wint_t ch;
		int rc = ui_getkey(1000, &ch);
		if (rc == ERR)
			continue;
		if (rc == KEY_CODE_YES) {
			if (ch == KEY_UP && sel > 0)
				sel--;
			else if (ch == KEY_DOWN && sel + 1 < n)
				sel++;
			else if (ch == KEY_RESIZE)
				clear();
			if (ch != KEY_ENTER)
				continue;
		} else if (ch == UI_KEY_ESC || ch == 'q') {
			break;
		} else if (ch != '\n' && ch != '\r') {
			continue;
		}
		Server ns = *s;
		int changed = 0, v;
		switch (sel) {
		case 0:
			changed = ask_int(_(M_SET_MEMORY), _(M_ASK_MEMORY), s->memory_mb, 512, 262144, &ns.memory_mb);
			break;
		case 1: {
			int req = java_required_for_mc(s->mc_version[0] ? s->mc_version : "1.21");
			changed = choose_java(req, s->java, ns.java, sizeof(ns.java));
			break;
		}
		case 2:
			changed = ui_input(_(M_SET_JVM_ARGS), _(M_ASK_JVM_ARGS), ns.jvm_args, sizeof(ns.jvm_args));
			break;
		case 3:
			if (ask_int(_(M_SET_PORT), _(M_ASK_PORT), s->port, 1024, 55535, &v) && v != s->port &&
			    check_port(v, s->name)) {
				ns.port = v;
				ns.rcon_port = v + 10000;
				changed = 1;
			}
			break;
		case 4: ns.autorestart = !s->autorestart; changed = 1; break;
		case 5:
			if (sysd) {
				ns.autostart = !s->autostart;
				changed = 1;
			}
			break;
		case 6:
			if (sysd) {
				const char *k[] = {"off", "hourly", "daily", "weekly"};
				const char *items2[] = {_(M_SCHED_OFF), _(M_SCHED_HOURLY), _(M_SCHED_DAILY),
							_(M_SCHED_WEEKLY)};
				int cur = 0;
				for (int i = 0; i < 4; i++)
					if (!strcmp(k[i], s->backup_schedule))
						cur = i;
				int r = ui_menu(_(M_SET_BACKUP_SCHED), items2, 4, cur, 0);
				if (r >= 0) {
					sstrcpy(ns.backup_schedule, sizeof(ns.backup_schedule), k[r]);
					changed = 1;
				}
			}
			break;
		case 7:
			changed = ask_int(_(M_SET_BACKUP_KEEP), _(M_ASK_BACKUP_KEEP), s->backup_keep, 1, 1000,
					  &ns.backup_keep);
			break;
		}
		if (!changed)
			continue;
		char err[1024] = "";
		if (server_save(&ns) < 0) {
			ui_message(_(M_ERROR), strerror(errno));
			continue;
		}
		*s = ns;
		/* Le port et le RCON sont recopiés dans server.properties au démarrage,
		 * mais on le fait tout de suite pour rester cohérent. */
		if (!svc_is_active(sv->st.state))
			server_sync_properties(s);
		if (svc_install(s, err, sizeof(err)) < 0)
			ui_message(_(M_ERROR), err);
		else
			ui_flash(A_OK, "%s", svc_is_active(sv->st.state) ? _(M_SAVED_RESTART) : _(M_SAVED));
		if (sel == 3)
			fw_maybe_propose();
	}
}

/* ================================================================== */
/* Suppression                                                        */
/* ================================================================== */

static int delete_server(const char *name)
{
	SV *sv = sv_find(name);
	if (!sv)
		return 0;
	char msg[512], typed[64] = "";
	snprintf(msg, sizeof(msg), _(M_CONFIRM_DELETE_SERVER), name, sv->cfg.dir, name);
	if (!ui_input(_(M_DELETE_SERVER), msg, typed, sizeof(typed)) || strcmp(typed, name) != 0) {
		ui_flash(A_WARN, "%s", _(M_CANCELLED));
		return 0;
	}
	int del_backups = 0;
	BackupInfo *b;
	int nb = backup_list(&sv->cfg, &b);
	free(b);
	if (nb > 0) {
		snprintf(msg, sizeof(msg), _(M_CONFIRM_DELETE_BACKUPS), nb);
		del_backups = ui_confirm(_(M_DELETE_SERVER), msg);
	}
	ui_wait(_(M_DELETE_SERVER), _(M_DELETING));
	rcon_close(&sv->rcon);
	char err[512];
	svc_stop(&sv->cfg, 1, err, sizeof(err));
	svc_uninstall(&sv->cfg);
	rm_rf(sv->cfg.dir);
	if (del_backups) {
		char bdir[PATH_MAX];
		server_backup_dir(&sv->cfg, bdir, sizeof(bdir));
		rm_rf(bdir);
	}
	char hp[PATH_MAX];
	hist_path(&sv->cfg, hp, sizeof(hp));
	unlink(hp);
	sv_reload();
	ui_flash(A_OK, _(M_DELETED), name);
	fw_maybe_propose();
	return 1;
}

/* ================================================================== */
/* Mods                                                               */
/* ================================================================== */

static int mods_locked(SV *sv)
{
	if (svc_is_active(sv->st.state) || sv->st.state == SVC_STOPPING) {
		ui_message(_(M_MODS_TITLE), _(M_MODS_MUST_STOP));
		return 1;
	}
	return 0;
}

/* Recherche sur Modrinth puis installation (avec dépendances). */
static void mods_search_install(SV *sv, const ModInfo *inst, int ninst)
{
	char q[128] = "", err[1024] = "";
	if (!ui_input(_(M_MODS_SEARCH), _(M_ASK_MOD_SEARCH), q, sizeof(q)))
		return;
	trim(q);
	ui_wait(_(M_MODS_SEARCH), _(M_MODS_SEARCHING));
	MrProject *p;
	int n;
	if (mr_search(q, server_loader(&sv->cfg), sv->cfg.mc_version, &p, &n, err, sizeof(err)) < 0) {
		ui_message(_(M_ERROR), err);
		return;
	}
	if (!n) {
		ui_message(_(M_MODS_SEARCH), _(M_MODS_NO_RESULT));
		free(p);
		return;
	}
	char **items = xcalloc((size_t)n, sizeof(char *));
	for (int i = 0; i < n; i++) {
		int installed = 0;
		for (int k = 0; k < ninst; k++)
			if (!strcmp(inst[k].project_id, p[i].id))
				installed = 1;
		char d[64];
		if (p[i].downloads >= 1000000)
			snprintf(d, sizeof(d), "%.1fM", (double)p[i].downloads / 1e6);
		else if (p[i].downloads >= 1000)
			snprintf(d, sizeof(d), "%.0fk", (double)p[i].downloads / 1e3);
		else
			snprintf(d, sizeof(d), "%lld", p[i].downloads);
		items[i] = xasprintf("%s %6s  %s%s", upad(p[i].title, 32), d, installed ? _(M_MODS_INSTALLED_MARK) : "",
				     p[i].description);
	}
	char title[256];
	snprintf(title, sizeof(title), _(M_MODS_RESULTS), q, server_loader(&sv->cfg), sv->cfg.mc_version);
	int r = ui_menu(title, (const char *const *)items, n, 0, 0);
	for (int i = 0; i < n; i++)
		free(items[i]);
	free(items);
	if (r < 0) {
		free(p);
		return;
	}
	char pid[16];
	sstrcpy(pid, sizeof(pid), p[r].id);
	free(p);
	ui_wait(_(M_MODS_SEARCH), _(M_MODS_RESOLVING));
	ModPlan *plan;
	int np;
	if (mods_plan(&sv->cfg, pid, inst, ninst, &plan, &np, err, sizeof(err)) < 0) {
		ui_message(_(M_ERROR), err);
		return;
	}
	char msg[4096];
	snprintf(msg, sizeof(msg), "%s\n\n", _(M_MODS_PLAN));
	for (int i = 0; i < np; i++) {
		size_t l = strlen(msg);
		snprintf(msg + l, sizeof(msg) - l, "  %s %s %s\n", plan[i].p.title, plan[i].v.version_number,
			 plan[i].is_dep ? _(M_MODS_DEP) : "");
	}
	size_t l = strlen(msg);
	snprintf(msg + l, sizeof(msg) - l, "\n%s", _(M_MODS_CONFIRM_INSTALL));
	if (ui_confirm(_(M_MODS_SEARCH), msg)) {
		if (mods_install(&sv->cfg, plan, np, ui_dl_progress, err, sizeof(err)) < 0)
			ui_message(_(M_ERROR), err);
		else
			ui_flash(A_OK, _(M_MODS_INSTALLED), np);
	}
	free(plan);
}

static void mods_do_updates(SV *sv, const ModInfo *m, int n)
{
	char err[1024] = "";
	ui_wait(_(M_MODS_TITLE), _(M_MODS_CHECKING));
	MrVersion *up;
	int cnt;
	if (mods_updates(&sv->cfg, m, n, &up, &cnt, err, sizeof(err)) < 0) {
		ui_message(_(M_ERROR), err);
		free(up);
		return;
	}
	if (!cnt) {
		ui_message(_(M_MODS_TITLE), _(M_MODS_NO_UPDATE));
		free(up);
		return;
	}
	char msg[4096];
	snprintf(msg, sizeof(msg), _(M_MODS_UPDATES), cnt);
	strcat(msg, "\n\n");
	for (int i = 0; i < n; i++)
		if (up[i].id[0]) {
			size_t l = strlen(msg);
			snprintf(msg + l, sizeof(msg) - l, "  %s : %s -> %s\n", mod_name(&m[i]), mod_version(&m[i]),
				 up[i].version_number);
		}
	size_t l = strlen(msg);
	snprintf(msg + l, sizeof(msg) - l, "\n%s", _(M_MODS_CONFIRM_INSTALL));
	if (ui_confirm(_(M_MODS_TITLE), msg)) {
		int done = 0;
		for (int i = 0; i < n; i++)
			if (up[i].id[0]) {
				if (mods_update_one(&sv->cfg, &m[i], &up[i], ui_dl_progress, err, sizeof(err)) < 0) {
					ui_message(_(M_ERROR), err);
					break;
				}
				done++;
			}
		ui_flash(A_OK, _(M_MODS_UPDATED), done);
	}
	free(up);
}

static void screen_mods(const char *name)
{
	SV *sv0 = sv_find(name);
	if (!sv0)
		return;
	if (!server_loader(&sv0->cfg)) {
		ui_message(_(M_MODS_TITLE), _(M_MOD_NO_LOADER));
		return;
	}
	ModInfo *m = NULL;
	int n = 0, sel = 0, reload = 1;
	char err[1024] = "";
	for (;;) {
		if (g_quit)
			break;
		SV *sv = sv_find(name);
		if (!sv)
			break;
		sv_poll(0);
		if (reload) {
			free(m);
			ui_wait(_(M_MODS_TITLE), _(M_MODS_SCANNING));
			mods_scan(&sv->cfg, 1, &m, &n, err, sizeof(err));
			if (err[0])
				ui_flash(A_WARN, "%s", err);
			reload = 0;
		}
		if (sel >= n)
			sel = n ? n - 1 : 0;
		if (ui_too_small(70, 14)) {
			wint_t c;
			if (ui_getkey(200, &c) == OK && c == UI_KEY_ESC)
				break;
			continue;
		}
		erase();
		char title[256];
		snprintf(title, sizeof(title), "%s : %s", _(M_MODS_TITLE), name);
		ui_box(0, 0, LINES - 2, COLS, title, A_TITLE);
		int active = 0;
		for (int i = 0; i < n; i++)
			active += m[i].enabled;
		ui_textf(1, 2, COLS - 4, A_DIMC, _(M_MODS_HEADER), type_label(&sv->cfg), sv->cfg.loader_version,
			 sv->cfg.mc_version, n, active);
		int y = 2;
		if (svc_is_active(sv->st.state) || sv->st.state == SVC_STOPPING)
			ui_text(y++, 2, COLS - 4, A_WARN, _(M_MODS_RUNNING), 0);
		int list_top = y + 1;
		ui_textf(y, 2, COLS - 4, A_TITLE, "     %s %s %s", upad(_(M_MODS_COL), 38), upad("VERSION", 26),
			 "SOURCE");
		int h = LINES - 5 - list_top;
		int top = sel >= h ? sel - h + 1 : 0;
		for (int i = 0; i < h && top + i < n; i++) {
			ModInfo *mi = &m[top + i];
			char line[512];
			snprintf(line, sizeof(line), " %s %s %s %s %s", mi->enabled ? "[x]" : "[ ]", upad(mod_name(mi), 38),
				 upad(mod_version(mi), 26),
				 upad(mi->project_id[0] ? _(M_MODS_SOURCE_MR) : _(M_MODS_SOURCE_MANUAL), 9),
				 mod_client_only(mi) ? _(M_MODS_CLIENT_WARN) : "");
			int a = top + i == sel ? A_SEL : !mi->enabled ? A_DIMC : mod_client_only(mi) ? A_WARN : 0;
			ui_text(list_top + i, 2, COLS - 4, a, line, 1);
		}
		if (n == 0)
			ui_text(list_top, 4, COLS - 8, A_DIMC, _(M_MODS_EMPTY_HINT), 0);
		else
			ui_textf(LINES - 4, 2, COLS - 4, A_DIMC, "%s", m[sel].file);
		ui_draw_flash();
		ui_hints(_(M_HINT_MODS));
		refresh();

		wint_t ch;
		int rc = ui_getkey(1000, &ch);
		if (rc == ERR)
			continue;
		if (rc == KEY_CODE_YES) {
			if (ch == KEY_UP && sel > 0)
				sel--;
			else if (ch == KEY_DOWN && sel + 1 < n)
				sel++;
			else if (ch == KEY_PPAGE)
				sel = sel > h ? sel - h : 0;
			else if (ch == KEY_NPAGE)
				sel = sel + h < n ? sel + h : (n ? n - 1 : 0);
			else if (ch == KEY_RESIZE)
				clear();
			continue;
		}
		if (ch == UI_KEY_ESC || ch == 'q')
			break;
		err[0] = '\0';
		switch (ch) {
		case '/':
		case 's':
			if (!mods_locked(sv)) {
				mods_search_install(sv, m, n);
				reload = 1;
			}
			break;
		case '+':
			if (!mods_locked(sv)) {
				char src[PATH_MAX] = "";
				if (ui_input(_(M_MODS_TITLE), _(M_ASK_MOD_FILE), src, sizeof(src)) && *src) {
					trim(src);
					if (mods_add(&sv->cfg, src, ui_dl_progress, err, sizeof(err)) < 0)
						ui_message(_(M_ERROR), err);
					else
						ui_flash(A_OK, _(M_MODS_INSTALLED), 1);
					reload = 1;
				}
			}
			break;
		case ' ':
			if (n && !mods_locked(sv)) {
				if (mods_toggle(&sv->cfg, &m[sel], err, sizeof(err)) < 0)
					ui_message(_(M_ERROR), err);
				reload = 1;
			}
			break;
		case 'd':
			if (n && !mods_locked(sv)) {
				char q[512];
				snprintf(q, sizeof(q), _(M_MODS_CONFIRM_REMOVE), mod_name(&m[sel]), m[sel].file);
				if (ui_confirm(_(M_MODS_TITLE), q)) {
					if (mods_remove(&sv->cfg, &m[sel], err, sizeof(err)) < 0)
						ui_message(_(M_ERROR), err);
					reload = 1;
				}
			}
			break;
		case 'u':
			if (!mods_locked(sv)) {
				mods_do_updates(sv, m, n);
				reload = 1;
			}
			break;
		case 'e': {
			char out[PATH_MAX], msg[PATH_MAX + 512];
			int nref, nemb;
			ui_wait(_(M_MODS_TITLE), _(M_MODS_EXPORTING));
			if (modpack_export(&sv->cfg, out, sizeof(out), &nref, &nemb, err, sizeof(err)) < 0) {
				ui_message(_(M_ERROR), err);
			} else {
				snprintf(msg, sizeof(msg), _(M_MODS_EXPORTED), out, nref, nemb);
				size_t l = strlen(msg);
				snprintf(msg + l, sizeof(msg) - l, "\n\n%s", _(M_MODS_EXPORT_HELP));
				ui_message(_(M_MODS_EXPORT), msg);
			}
			break;
		}
		case 'r':
			reload = 1;
			break;
		}
	}
	free(m);
}

/* ================================================================== */
/* Détail d'un serveur                                                */
/* ================================================================== */

static void screen_server(const char *name)
{
	enum { A_CONSOLE, A_START, A_STOP, A_RESTART, A_PLAYERS, A_MODS, A_BACKUPS, A_PROPS, A_SETTINGS, A_DELETE };
	const struct {
		int act;
		const char *key;
		MsgId label;
	} menu[] = {
		{A_CONSOLE, "c", M_MENU_CONSOLE},   {A_START, "s", M_MENU_START},     {A_STOP, "x", M_MENU_STOP},
		{A_RESTART, "r", M_MENU_RESTART},   {A_PLAYERS, "p", M_MENU_PLAYERS}, {A_MODS, "m", M_MENU_MODS},
		{A_BACKUPS, "b", M_MENU_BACKUPS},
		{A_PROPS, "e", M_MENU_PROPS},       {A_SETTINGS, "o", M_MENU_SETTINGS}, {A_DELETE, "D", M_MENU_DELETE},
	};
	const int nm = (int)ARRAY_LEN(menu);
	int sel = 0;
	SV *sv0 = sv_find(name);
	if (!sv0)
		return;
	ui_wait(name, _(M_COMPUTING_SIZE));
	long long size = dir_size(sv0->cfg.dir);
	for (;;) {
		if (g_quit)
			break;
		SV *sv = sv_find(name);
		if (!sv)
			break;
		sv_poll(0);
		Server *s = &sv->cfg;
		if (ui_too_small(70, 20)) {
			wint_t c;
			if (ui_getkey(200, &c) == OK && c == UI_KEY_ESC)
				break;
			continue;
		}
		erase();
		char title[128];
		snprintf(title, sizeof(title), "%s : %s", _(M_SERVER), name);
		int aw = 28, iw = COLS - aw;
		ui_box(0, 0, LINES - 2, iw, title, A_TITLE);
		ui_box(0, iw, LINES - 2, aw, _(M_ACTIONS), A_TITLE);

		int y = 2, lw = iw >= 90 ? 26 : 18, vw = iw - lw - 4;
		int a;
		const char *st = sv_state(sv, &a);
		char buf[1024], tmp[64], tmp2[64];
#define ROW(label, attr, ...)                                                                                          \
	do {                                                                                                           \
		ui_text(y, 2, lw, A_DIMC, label, 0);                                                                   \
		ui_textf(y, 2 + lw, vw, attr, __VA_ARGS__);                                                            \
		y++;                                                                                                   \
	} while (0)
		if (!strcmp(s->type, "forge"))
			ROW(_(M_LBL_TYPE), 0, "Forge %s (Minecraft %s)", s->loader_version, s->mc_version);
		else
			ROW(_(M_LBL_TYPE), 0, "%s %s", type_label(s), s->mc_version);
		if (sv->st.pid > 0) {
			fmt_duration(sv->st.uptime, tmp, sizeof(tmp));
			ROW(_(M_LBL_STATE), a, "%s %s  (%s %s, pid %d)", ui_glyph_dot(1), st, _(M_SINCE), tmp,
			    sv->st.pid);
		} else {
			ROW(_(M_LBL_STATE), a, "%s %s", ui_glyph_dot(svc_is_active(sv->st.state)), st);
		}
		if (sv->pl_ok) {
			buf[0] = '\0';
			for (int i = 0; i < sv->pl.n; i++) {
				size_t l = strlen(buf);
				snprintf(buf + l, sizeof(buf) - l, "%s%s", i ? ", " : "", sv->pl.names[i]);
			}
			ROW(_(M_PLAYERS), 0, "%d/%d  %s", sv->pl.online, sv->pl.max, buf);
		} else {
			ROW(_(M_PLAYERS), A_DIMC, "-");
		}
		const char *pip = public_ip_get();
		ROW(_(M_LBL_ADDR_PUBLIC), A_OK, "%s:%d", pip ? pip : "...", s->port);
		ROW(_(M_LBL_ADDR_LOCAL), 0, "%s:%d", g_si.local_ip[0] ? g_si.local_ip : "127.0.0.1", s->port);
		ROW(_(M_LBL_RCON), A_DIMC, "127.0.0.1:%d", s->rcon_port);
		if (sv->st.pid > 0) {
			fmt_bytes(sv->rss_kb * 1024, tmp, sizeof(tmp));
			ROW(_(M_LBL_MEMORY), 0, "%s / %d %s   CPU %.0f%%", tmp, s->memory_mb, _(M_MB), sv->cpu);
		} else {
			ROW(_(M_LBL_MEMORY), 0, "%d %s", s->memory_mb, _(M_MB));
		}
		ROW("Java", 0, "%s", s->java);
		y++;
		ROW(_(M_SET_AUTORESTART), 0, "%s", s->autorestart ? _(M_YES) : _(M_NO));
		ROW(_(M_SET_AUTOSTART), 0, "%s", !svc_use_systemd() ? _(M_NEEDS_SYSTEMD) : s->autostart ? _(M_YES) : _(M_NO));
		ROW(_(M_SET_BACKUP_SCHED), 0, "%s (%s %d)", sched_label(s->backup_schedule), _(M_KEEP), s->backup_keep);
		fmt_bytes(size, tmp2, sizeof(tmp2));
		ROW(_(M_FOLDER), A_DIMC, "%s (%s)", s->dir, tmp2);
#undef ROW
		for (int i = 0; i < nm; i++) {
			char l[128];
			snprintf(l, sizeof(l), " %s  %s", menu[i].key, _(menu[i].label));
			ui_text(2 + i, iw + 2, aw - 4, i == sel ? A_SEL : (menu[i].act == A_DELETE ? A_ERR : 0), l, 1);
		}
		ui_draw_flash();
		ui_hints(_(M_HINT_SERVER));
		refresh();

		wint_t ch;
		int rc = ui_getkey(1000, &ch);
		if (rc == ERR)
			continue;
		int act = -1;
		if (rc == KEY_CODE_YES) {
			if (ch == KEY_UP)
				sel = sel > 0 ? sel - 1 : nm - 1;
			else if (ch == KEY_DOWN)
				sel = (sel + 1) % nm;
			else if (ch == KEY_ENTER)
				act = menu[sel].act;
			else if (ch == KEY_RESIZE)
				clear();
		} else if (ch == UI_KEY_ESC || ch == 'q') {
			break;
		} else if (ch == '\n' || ch == '\r') {
			act = menu[sel].act;
		} else {
			for (int i = 0; i < nm; i++)
				if ((wint_t)menu[i].key[0] == ch)
					act = menu[i].act;
		}
		switch (act) {
		case A_CONSOLE: screen_console(name); break;
		case A_START: act_start(sv); break;
		case A_STOP: act_stop(sv); break;
		case A_RESTART: act_restart(sv); break;
		case A_PLAYERS: screen_players(name); break;
		case A_MODS: screen_mods(name); break;
		case A_BACKUPS: screen_backups(name); size = dir_size(sv->cfg.dir); break;
		case A_PROPS: screen_properties(name); break;
		case A_SETTINGS: screen_settings(name); break;
		case A_DELETE:
			if (delete_server(name))
				return;
			break;
		}
	}
}

/* ================================================================== */
/* Création d'un serveur                                              */
/* ================================================================== */

static int pick_vanilla(Server *s, char *jar_url, size_t ul, char *sha1, size_t sl, int *java_req)
{
	char err[1024] = "";
	ui_wait("Vanilla", _(M_LOADING_VERSIONS));
	McVersion *v;
	int n;
	if (mojang_versions(&v, &n, err, sizeof(err)) < 0) {
		ui_message(_(M_ERROR), err);
		return 0;
	}
	int snaps = 0;
	int result = 0;
	for (;;) {
		char **items = xcalloc((size_t)n + 1, sizeof(char *));
		int *map = xcalloc((size_t)n + 1, sizeof(int));
		int k = 0;
		items[k] = xstrdup(snaps ? _(M_HIDE_SNAPSHOTS) : _(M_SHOW_SNAPSHOTS));
		map[k++] = -1;
		for (int i = 0; i < n; i++) {
			if (!snaps && strcmp(v[i].type, "release"))
				continue;
			items[k] = xasprintf("%-24s %s", v[i].id, strcmp(v[i].type, "release") ? v[i].type : "");
			map[k++] = i;
		}
		int r = ui_menu(_(M_ASK_VERSION), (const char *const *)items, k, 1, 1);
		int pick = r >= 0 ? map[r] : -2;
		for (int i = 0; i < k; i++)
			free(items[i]);
		free(items);
		free(map);
		if (pick == -2)
			break;
		if (pick == -1) {
			snaps = !snaps;
			continue;
		}
		ui_wait("Vanilla", _(M_LOADING_VERSIONS));
		if (mojang_server_info(&v[pick], jar_url, ul, sha1, sl, java_req, err, sizeof(err)) < 0) {
			ui_message(_(M_ERROR), err);
			continue;
		}
		sstrcpy(s->type, sizeof(s->type), "vanilla");
		sstrcpy(s->mc_version, sizeof(s->mc_version), v[pick].id);
		sstrcpy(s->launch, sizeof(s->launch), "jar:server.jar");
		result = 1;
		break;
	}
	free(v);
	return result;
}

static int pick_forge(Server *s, int *java_req)
{
	char err[1024] = "";
	ui_wait("Forge", _(M_LOADING_VERSIONS));
	ForgeVersion *v;
	int n;
	if (forge_versions(&v, &n, err, sizeof(err)) < 0) {
		ui_message(_(M_ERROR), err);
		return 0;
	}
	char **items = xcalloc((size_t)n + 1, sizeof(char *));
	for (int i = 0; i < n; i++)
		items[i] = xasprintf("Minecraft %-9s Forge %-14s %s", v[i].mc, v[i].forge,
				     v[i].recommended ? _(M_FORGE_RECOMMENDED) : _(M_FORGE_LATEST));
	items[n] = xstrdup(_(M_FORGE_OTHER));
	int r = ui_menu(_(M_ASK_VERSION), (const char *const *)items, n + 1, 0, 1);
	for (int i = 0; i <= n; i++)
		free(items[i]);
	free(items);
	int ok = 0;
	if (r >= 0 && r < n) {
		sstrcpy(s->mc_version, sizeof(s->mc_version), v[r].mc);
		sstrcpy(s->loader_version, sizeof(s->loader_version), v[r].forge);
		ok = 1;
	} else if (r == n) {
		char buf[96] = "";
		if (ui_input("Forge", _(M_ASK_FORGE_VERSION), buf, sizeof(buf))) {
			char *dash = strchr(buf, '-');
			if (dash) {
				*dash = '\0';
				trim(buf);
				trim(dash + 1);
				sstrcpy(s->mc_version, sizeof(s->mc_version), buf);
				sstrcpy(s->loader_version, sizeof(s->loader_version), dash + 1);
				ok = *buf && dash[1];
			}
			if (!ok)
				ui_message(_(M_ERROR), _(M_ERR_FORGE_FORMAT));
		}
	}
	free(v);
	if (ok) {
		sstrcpy(s->type, sizeof(s->type), "forge");
		*java_req = java_required_for_mc(s->mc_version);
	}
	return ok;
}

static int pick_custom(Server *s, char *jar, size_t jl, int *java_req)
{
	for (;;) {
		if (!ui_input(_(M_TYPE_CUSTOM), _(M_ASK_JAR_PATH), jar, jl) || !*jar)
			return 0;
		if (jar[0] == '~') {
			char tmp[PATH_MAX];
			snprintf(tmp, sizeof(tmp), "%s%s", getenv("HOME") ? getenv("HOME") : "", jar + 1);
			sstrcpy(jar, jl, tmp);
		}
		if (file_exists(jar) && str_ends(jar, ".jar"))
			break;
		ui_message(_(M_ERROR), _(M_ERR_JAR));
	}
	char ver[48] = "";
	ui_input(_(M_TYPE_CUSTOM), _(M_ASK_MC_VERSION_OPT), ver, sizeof(ver));
	trim(ver);
	sstrcpy(s->type, sizeof(s->type), "custom");
	sstrcpy(s->mc_version, sizeof(s->mc_version), ver);
	const char *base = strrchr(jar, '/');
	base = base ? base + 1 : jar;
	snprintf(s->launch, sizeof(s->launch), "jar:%s", base);
	*java_req = *ver ? java_required_for_mc(ver) : 21;
	return 1;
}

static int pick_neoforge(Server *s, int *java_req)
{
	char err[1024] = "";
	ui_wait("NeoForge", _(M_LOADING_VERSIONS));
	NeoVersion *v;
	int n;
	if (neoforge_versions(&v, &n, err, sizeof(err)) < 0) {
		ui_message(_(M_ERROR), err);
		return 0;
	}
	char **items = xcalloc((size_t)n + 1, sizeof(char *));
	for (int i = 0; i < n; i++)
		items[i] = xasprintf("Minecraft %s NeoForge %s %s", upad(v[i].mc, 9), upad(v[i].version, 16),
				     v[i].beta ? _(M_BETA) : "");
	items[n] = xstrdup(_(M_NEOFORGE_OTHER));
	int r = ui_menu(_(M_ASK_VERSION), (const char *const *)items, n + 1, 0, 1);
	for (int i = 0; i <= n; i++)
		free(items[i]);
	free(items);
	int ok = 0;
	if (r >= 0 && r < n) {
		sstrcpy(s->mc_version, sizeof(s->mc_version), v[r].mc);
		sstrcpy(s->loader_version, sizeof(s->loader_version), v[r].version);
		ok = 1;
	} else if (r == n) {
		char buf[64] = "";
		if (ui_input("NeoForge", _(M_ASK_NEOFORGE_VERSION), buf, sizeof(buf))) {
			trim(buf);
			ok = neoforge_mc_of(buf, s->mc_version, sizeof(s->mc_version)) == 0;
			if (ok)
				sstrcpy(s->loader_version, sizeof(s->loader_version), buf);
			else
				ui_message(_(M_ERROR), _(M_ERR_NEOFORGE_FORMAT));
		}
	}
	free(v);
	if (ok) {
		sstrcpy(s->type, sizeof(s->type), "neoforge");
		ui_wait("NeoForge", _(M_LOADING_VERSIONS));
		*java_req = mojang_java_for(s->mc_version);
	}
	return ok;
}

static int pick_fabric(Server *s, int *java_req)
{
	char err[1024] = "";
	ui_wait("Fabric", _(M_LOADING_VERSIONS));
	char(*v)[32];
	int n;
	if (fabric_game_versions(&v, &n, err, sizeof(err)) < 0) {
		ui_message(_(M_ERROR), err);
		return 0;
	}
	char **items = xcalloc((size_t)(n ? n : 1), sizeof(char *));
	for (int i = 0; i < n; i++)
		items[i] = xasprintf("Minecraft %s", v[i]);
	int r = ui_menu(_(M_ASK_VERSION), (const char *const *)items, n, 0, 1);
	for (int i = 0; i < n; i++)
		free(items[i]);
	free(items);
	if (r >= 0) {
		sstrcpy(s->mc_version, sizeof(s->mc_version), v[r]);
		sstrcpy(s->type, sizeof(s->type), "fabric");
		s->loader_version[0] = '\0'; /* dernière version stable */
		ui_wait("Fabric", _(M_LOADING_VERSIONS));
		*java_req = mojang_java_for(s->mc_version);
	}
	free(v);
	return r >= 0;
}

static int pick_modpack(Server *s, char *file, size_t flen, PackInfo *pi, int *java_req)
{
	char err[1024] = "";
	for (;;) {
		if (!ui_input(_(M_TYPE_MODPACK), _(M_ASK_PACK_PATH), file, flen) || !*file)
			return 0;
		trim(file);
		if (file[0] == '~') {
			char tmp[PATH_MAX];
			snprintf(tmp, sizeof(tmp), "%s%s", getenv("HOME") ? getenv("HOME") : "", file + 1);
			sstrcpy(file, flen, tmp);
		}
		if (!file_exists(file)) {
			ui_message(_(M_ERROR), _(M_ERR_PACK_FILE));
			continue;
		}
		ui_wait(_(M_TYPE_MODPACK), _(M_PACK_READING));
		if (modpack_inspect(file, pi, err, sizeof(err)) < 0) {
			ui_message(_(M_ERROR), err);
			continue;
		}
		break;
	}
	/* Loader non détecté (server pack sans indication) : on le demande. */
	if (!pi->type[0]) {
		const char *types[] = {"Forge", "NeoForge", "Fabric"};
		const char *keys[] = {"forge", "neoforge", "fabric"};
		int t = ui_menu(_(M_ASK_PACK_LOADER), types, 3, 0, 0);
		if (t < 0)
			return 0;
		sstrcpy(pi->type, sizeof(pi->type), keys[t]);
	}
	if (!pi->mc[0] && (!ui_input(_(M_TYPE_MODPACK), _(M_ASK_MC_VERSION), pi->mc, sizeof(pi->mc)) || !*pi->mc))
		return 0;
	trim(pi->mc);
	if (!pi->loader[0] && strcmp(pi->type, "fabric")) {
		if (!strcmp(pi->type, "neoforge")) {
			NeoVersion *nv;
			int n;
			if (neoforge_versions(&nv, &n, err, sizeof(err)) == 0) {
				for (int i = 0; i < n; i++)
					if (!strcmp(nv[i].mc, pi->mc))
						sstrcpy(pi->loader, sizeof(pi->loader), nv[i].version);
				free(nv);
			}
		}
		if (!ui_input(_(M_TYPE_MODPACK), _(M_ASK_LOADER_VERSION), pi->loader, sizeof(pi->loader)) ||
		    !*pi->loader)
			return 0;
		trim(pi->loader);
	}
	char msg[1024], files[64] = "";
	if (pi->kind == PACK_MRPACK)
		snprintf(files, sizeof(files), _(M_PACK_FILES), pi->nserver, pi->nfiles);
	snprintf(msg, sizeof(msg), _(M_PACK_CONFIRM), pi->name, pi->type, pi->loader[0] ? pi->loader : "-", pi->mc,
		 files);
	if (!ui_confirm(_(M_TYPE_MODPACK), msg))
		return 0;
	sstrcpy(s->type, sizeof(s->type), pi->type);
	sstrcpy(s->mc_version, sizeof(s->mc_version), pi->mc);
	sstrcpy(s->loader_version, sizeof(s->loader_version), pi->loader);
	ui_wait(_(M_TYPE_MODPACK), _(M_LOADING_VERSIONS));
	*java_req = mojang_java_for(s->mc_version);
	return 1;
}

static void wizard_create(void)
{
	char name[64] = "", msg[1024], err[1024] = "";
	for (;;) {
		if (!ui_input(_(M_NEW_SERVER), _(M_ASK_NAME), name, sizeof(name)))
			return;
		trim(name);
		char dir[PATH_MAX];
		snprintf(dir, sizeof(dir), "%s/%s", g_paths.servers, name);
		if (!valid_name(name))
			ui_message(_(M_ERROR), _(M_ERR_NAME));
		else if (server_exists(name) || dir_exists(dir))
			ui_message(_(M_ERROR), _(M_ERR_NAME_EXISTS));
		else
			break;
	}
	Server s;
	server_defaults(&s, name);
	enum { T_VANILLA, T_FORGE, T_NEOFORGE, T_FABRIC, T_MODPACK, T_CUSTOM };
	const char *types[] = {"Vanilla (Mojang)", "Forge", "NeoForge", "Fabric", _(M_TYPE_MODPACK), _(M_TYPE_CUSTOM)};
	int t = ui_menu(_(M_ASK_TYPE), types, 6, 0, 0);
	if (t < 0)
		return;
	char jar_url[512] = "", sha1[64] = "", custom_jar[PATH_MAX] = "", pack_file[PATH_MAX] = "";
	PackInfo pack;
	int java_req = 21, ok = 0;
	switch (t) {
	case T_VANILLA: ok = pick_vanilla(&s, jar_url, sizeof(jar_url), sha1, sizeof(sha1), &java_req); break;
	case T_FORGE: ok = pick_forge(&s, &java_req); break;
	case T_NEOFORGE: ok = pick_neoforge(&s, &java_req); break;
	case T_FABRIC: ok = pick_fabric(&s, &java_req); break;
	case T_MODPACK: ok = pick_modpack(&s, pack_file, sizeof(pack_file), &pack, &java_req); break;
	default: ok = pick_custom(&s, custom_jar, sizeof(custom_jar), &java_req); break;
	}
	if (!ok)
		return;

	/* Mémoire par défaut : un quart de la RAM, entre 1 et 4 Go (vanilla),
	 * plus pour les serveurs moddés et les modpacks. */
	long long total_mb = g_si.mem_total_kb / 1024;
	int def = (int)(total_mb / 4 / 512 * 512);
	int lo = t == T_MODPACK ? 6144 : (t == T_VANILLA || t == T_CUSTOM) ? 1024 : 4096;
	int hi = t == T_MODPACK ? 8192 : (t == T_VANILLA || t == T_CUSTOM) ? 4096 : 6144;
	if (def < lo)
		def = lo;
	if (def > hi)
		def = hi;
	if (def > total_mb * 3 / 4)
		def = (int)(total_mb * 3 / 4 / 512 * 512);
	if (def < 1024)
		def = 1024;
	char prompt[512];
	char tb[32];
	fmt_bytes(g_si.mem_avail_kb * 1024, tb, sizeof(tb));
	snprintf(prompt, sizeof(prompt), _(M_ASK_MEMORY_NEW), tb);
	if (!ask_int(_(M_NEW_SERVER), prompt, def, 512, 262144, &s.memory_mb))
		return;

	if (!choose_java(java_req, NULL, s.java, sizeof(s.java)))
		return;

	int port = server_alloc_port(NULL);
	for (;;) {
		if (!ask_int(_(M_NEW_SERVER), _(M_ASK_PORT), port, 1024, 55535, &port))
			return;
		if (check_port(port, NULL))
			break;
	}
	s.port = port;
	s.rcon_port = port + 10000;
	s.autorestart = ui_confirm(_(M_NEW_SERVER), _(M_ASK_AUTORESTART));
	if (svc_use_systemd())
		s.autostart = ui_confirm(_(M_NEW_SERVER), _(M_ASK_AUTOSTART));
	if (!ui_confirm(_(M_EULA_TITLE), _(M_EULA_TEXT))) {
		ui_message(_(M_NEW_SERVER), _(M_EULA_REFUSED));
		return;
	}

	/* ---- Installation ---- */
	InstallUI iui = {ui_dl_progress, ui_run_logged};
	int rc;
	if (t == T_VANILLA) {
		rc = install_vanilla(&s, jar_url, sha1, &iui, err, sizeof(err));
	} else if (t == T_MODPACK) {
		rc = modpack_install(&s, pack_file, &pack, &iui, err, sizeof(err));
	} else if (t == T_CUSTOM) {
		ui_wait(_(M_NEW_SERVER), _(M_COPYING));
		rc = install_custom(&s, custom_jar, err, sizeof(err));
	} else {
		rc = install_loader(&s, &iui, err, sizeof(err));
	}
	if (rc < 0) {
		snprintf(msg, sizeof(msg), _(M_ERR_INSTALL), err);
		if (ui_confirm(_(M_ERROR), msg))
			rm_rf(s.dir);
		return;
	}
	if (install_finish(&s, err, sizeof(err)) < 0)
		ui_message(_(M_ERROR), err);
	sv_reload();
	fw_maybe_propose();
	snprintf(msg, sizeof(msg), _(M_CREATED), s.name);
	if (ui_confirm(_(M_NEW_SERVER), msg)) {
		SV *sv = sv_find(s.name);
		if (sv)
			act_start(sv);
	}
}

/* ================================================================== */
/* Pare-feu                                                           */
/* ================================================================== */

/* Commande root non interactive, avec repli sur sudo interactif si un mot
 * de passe est demandé (sudo -n renvoie 1). */
static int fw_priv_tui(const char *sub)
{
	int rc = fw_priv(sub, NULL, 0);
	if (rc == 1) {
		ui_suspend();
		printf("\n%s\n\n", _(M_FW_SUDO_INTRO));
		rc = fw_priv(sub, NULL, 1);
		ui_resume();
	}
	return rc;
}

static void wait_enter(void)
{
	printf("\n%s", _(M_PRESS_ENTER));
	fflush(stdout);
	int ch;
	while ((ch = getchar()) != '\n' && ch != EOF)
		;
}

static void fw_apply_tui(void)
{
	if (!fw_nft_available()) {
		ui_message(_(M_FIREWALL), _(M_FW_NO_NFT));
		return;
	}
	FwPorts p;
	fw_desired(&p, NULL, NULL);
	ui_suspend();
	printf("\n%s\n\n", _(M_FW_SUDO_INTRO));
	int rc = fw_priv("_apply", &p, 1);
	if (rc != 0)
		wait_enter();
	ui_resume();
	clear();
	if (rc != 0) {
		ui_flash(A_ERR, _(M_FW_APPLY_FAILED), rc);
		return;
	}
	int r = ui_countdown(_(M_FIREWALL), _(M_FW_CONFIRM_TUI), fw_timeout());
	if (r == 1) {
		rc = fw_priv_tui("_confirm");
		if (rc == 0)
			ui_flash(A_OK, "%s", _(M_FW_CONFIRMED));
		else if (rc == 3)
			ui_message(_(M_FIREWALL), _(M_FW_TOO_LATE));
		else
			ui_flash(A_ERR, _(M_FW_APPLY_FAILED), rc);
	} else if (r == 0) {
		rc = fw_priv_tui("_rollback");
		ui_flash(rc == 0 || rc == 3 ? A_WARN : A_ERR, "%s", _(M_FW_ROLLED_BACK));
	} else {
		ui_message(_(M_FIREWALL), _(M_FW_TOO_LATE));
	}
	g_fw_state = fw_state();
}

static void fw_maybe_propose(void)
{
	if (fw_state() == 0 && ui_confirm(_(M_FIREWALL), _(M_FW_PROPOSE)))
		fw_apply_tui();
	g_fw_state = fw_state();
}

/* "8080", "19132/udp" -> port et protocole. */
static int parse_port_spec(const char *s, int *port, int *udp)
{
	char *end;
	long v = strtol(s, &end, 10);
	if (v < 1 || v > 65535)
		return -1;
	*udp = 0;
	if (*end == '/') {
		if (!strcasecmp(end + 1, "udp"))
			*udp = 1;
		else if (strcasecmp(end + 1, "tcp"))
			return -1;
	} else if (*end) {
		return -1;
	}
	*port = (int)v;
	return 0;
}

static void manual_ports_edit(int port, int udp, int add)
{
	char *list = udp ? g_conf.fw_udp : g_conf.fw_tcp;
	int v[FW_MAX_PORTS], n = 0;
	fw_parse_list(list, v, &n, FW_MAX_PORTS);
	FwPorts tmp = {0};
	for (int i = 0; i < n; i++)
		if (add || v[i] != port)
			fw_add(&tmp, v[i], 0);
	if (add)
		fw_add(&tmp, port, 0);
	fw_format_list(tmp.tcp, tmp.ntcp, list, sizeof(g_conf.fw_tcp));
	config_save();
}

static void screen_firewall(void)
{
	int sel = 0;
	const char *other = fw_other_firewall();
	for (;;) {
		if (g_quit)
			break;
		sv_poll(0);
		FwRule *rules;
		int nr;
		FwPorts want, have;
		fw_desired(&want, &rules, &nr);
		int configured = fw_applied(&have) >= 0;
		if (ui_too_small(70, 16)) {
			free(rules);
			wint_t c;
			if (ui_getkey(200, &c) == OK && c == UI_KEY_ESC)
				break;
			continue;
		}
		erase();
		ui_box(0, 0, LINES - 2, COLS, _(M_FIREWALL), A_TITLE);
		int st = fw_state();
		ui_text(1, 2, 14, A_DIMC, _(M_FW_LBL_STATE), 0);
		ui_text(1, 16, COLS - 18, st == 1 ? A_OK : A_WARN,
			st == 1 ? _(M_FW_ST_ACTIVE) : st == 0 ? _(M_FW_ST_OUTDATED) : _(M_FW_ST_NONE), 0);
		ui_text(2, 2, 14, A_DIMC, _(M_FW_LBL_ENGINE), 0);
		if (fw_nft_available())
			ui_text(2, 16, COLS - 18, 0, _(M_FW_ENGINE), 0);
		else
			ui_text(2, 16, COLS - 18, A_ERR, _(M_FW_NO_NFT), 0);
		int y = 3;
		if (other)
			ui_textf(y++, 2, COLS - 4, A_WARN, _(M_FW_OTHER), other);
		y++;
		ui_text(y++, 2, COLS - 4, 0, _(M_FW_POLICY), 0);
		int list_top = y;
		int h = LINES - 3 - list_top;
		if (sel >= nr)
			sel = nr ? nr - 1 : 0;
		int top = sel >= h ? sel - h + 1 : 0;
		for (int i = 0; i < h && top + i < nr; i++) {
			FwRule *r = &rules[top + i];
			char line[256];
			int in_have = 0;
			const int *hv = r->udp ? have.udp : have.tcp;
			int hn = r->udp ? have.nudp : have.ntcp;
			for (int k = 0; k < hn; k++)
				if (hv[k] == r->port)
					in_have = 1;
			snprintf(line, sizeof(line), "  %5d/%s   %s %s", r->port, r->udp ? "udp" : "tcp", upad(r->what, 30),
				 configured && !in_have ? _(M_FW_NEW) : "");
			ui_text(list_top + i, 2, COLS - 4, top + i == sel ? A_SEL : 0, line, 1);
		}
		/* Ports encore ouverts mais qui ne sont plus souhaités. */
		int extra_y = list_top + (nr < h ? nr : h);
		for (int pass = 0; pass < 2 && configured; pass++) {
			const int *hv = pass ? have.udp : have.tcp;
			int hn = pass ? have.nudp : have.ntcp;
			const int *wv = pass ? want.udp : want.tcp;
			int wn = pass ? want.nudp : want.ntcp;
			for (int k = 0; k < hn && extra_y < LINES - 3; k++) {
				int found = 0;
				for (int j = 0; j < wn; j++)
					if (wv[j] == hv[k])
						found = 1;
				if (!found)
					ui_textf(extra_y++, 2, COLS - 4, A_DIMC, "  %5d/%s   %s", hv[k], pass ? "udp" : "tcp",
						 _(M_FW_WILL_CLOSE));
			}
		}
		ui_draw_flash();
		ui_hints(_(M_HINT_FIREWALL));
		refresh();

		wint_t ch;
		int rc = ui_getkey(1000, &ch);
		FwRule cur = nr ? rules[sel] : (FwRule){0};
		free(rules);
		if (rc == ERR)
			continue;
		if (rc == KEY_CODE_YES) {
			if (ch == KEY_UP && sel > 0)
				sel--;
			else if (ch == KEY_DOWN && sel + 1 < nr)
				sel++;
			else if (ch == KEY_RESIZE)
				clear();
			continue;
		}
		if (ch == UI_KEY_ESC || ch == 'q')
			break;
		if (ch == 'a') {
			fw_apply_tui();
		} else if (ch == '+') {
			char buf[32] = "";
			int port, udp;
			if (!ui_input(_(M_FIREWALL), _(M_FW_ASK_PORT), buf, sizeof(buf)) || !*buf)
				continue;
			trim(buf);
			if (parse_port_spec(buf, &port, &udp) < 0) {
				ui_message(_(M_ERROR), _(M_FW_ERR_PORT));
				continue;
			}
			manual_ports_edit(port, udp, 1);
			ui_flash(A_OK, _(M_FW_PORT_ADDED), port, udp ? "udp" : "tcp");
		} else if (ch == '-') {
			if (!nr || strcmp(cur.what, _(M_FW_MANUAL))) {
				ui_flash(A_WARN, "%s", _(M_FW_ONLY_MANUAL));
				continue;
			}
			manual_ports_edit(cur.port, cur.udp, 0);
			ui_flash(A_OK, _(M_FW_PORT_REMOVED), cur.port, cur.udp ? "udp" : "tcp");
		} else if (ch == 'd') {
			if (!configured || !ui_confirm(_(M_FIREWALL), _(M_FW_CONFIRM_DISABLE)))
				continue;
			ui_suspend();
			printf("\n%s\n\n", _(M_FW_SUDO_INTRO));
			int r = fw_priv("_disable", NULL, 1);
			if (r != 0)
				wait_enter();
			ui_resume();
			clear();
			ui_flash(r == 0 ? A_OK : A_ERR, "%s", r == 0 ? _(M_FW_DISABLED) : _(M_ERROR));
		}
		g_fw_state = fw_state();
	}
}

/* ================================================================== */
/* Tableau de bord                                                    */
/* ================================================================== */

static void draw_dashboard(int sel, int *top)
{
	erase();
	int th = 9;
	int iw = COLS * 34 / 100;
	if (iw < 34)
		iw = 34;
	int pw = COLS - iw;

	/* ---- Bannière (si le terminal est assez grand) ---- */
	static const char *banner[4][2] = {
		{"  ___ _   _ ___  ___ ___ ___ ", "_    ___ ___ _  _ _____"},
		{" / __| | | | _ \\/ __| __/ __|", " |  |_ _/ __| || |_   _|"},
		{"| (__| |_| |   /\\__ \\ _|\\__ \\", " |__ | | (_ | __ | | |"},
		{" \\___|\\___/|_|_\\|___/___|___/", "____|___\\___|_||_| |_|"},
	};
	int oy = 0;
	if (LINES >= 31 && COLS >= 60) {
		oy = 5; /* 4 lignes de logo + 1 ligne vide */
		for (int i = 0; i < 4; i++) {
			ui_text(i, 1, 29, COLOR_PAIR(CP_MAGENTA) | A_BOLD, banner[i][0], 0);
			ui_text(i, 30, 24, A_WARN, banner[i][1], 0);
		}
		if (COLS >= 90) {
			char tag[160];
			snprintf(tag, sizeof(tag), "v%s  %s", CSL_VERSION, _(M_TAGLINE));
			ui_text(3, 57, COLS - 58, A_DIMC, tag, 0);
		}
	}

	/* ---- Informations ---- */
	ui_box(oy, 0, th, iw, _(M_INFORMATIONS), A_DIMC);
	int lw = 14, vw = iw - lw - 3;
	int online = 0;
	for (int i = 0; i < g_nsv; i++)
		if (svc_is_active(g_sv[i].st.state))
			online++;
	ui_textf(oy + 1, 2, iw - 4, A_TITLE, "curseslight %s", CSL_VERSION);
	ui_text(oy + 2, 2, lw, A_DIMC, _(M_LBL_HOST), 0);
	ui_text(oy + 2, 2 + lw, vw, 0, g_si.hostname, 0);
	ui_text(oy + 3, 2, lw, A_DIMC, _(M_LBL_LOCAL_IP), 0);
	ui_text(oy + 3, 2 + lw, vw, 0, g_si.local_ip[0] ? g_si.local_ip : "-", 0);
	ui_text(oy + 4, 2, lw, A_DIMC, _(M_LBL_PUBLIC_IP), 0);
	const char *pip = public_ip_get();
	ui_text(oy + 4, 2 + lw, vw, pip ? A_OK : A_DIMC, pip ? pip : "...", 0);
	ui_text(oy + 5, 2, lw, A_DIMC, _(M_LBL_BACKEND), 0);
	if (svc_use_systemd() && g_linger == 0)
		ui_textf(oy + 5, 2 + lw, vw, A_WARN, "systemd (%s)", _(M_NO_LINGER_SHORT));
	else
		ui_text(oy + 5, 2 + lw, vw, svc_use_systemd() ? 0 : A_WARN, svc_backend_name(), 0);
	ui_text(oy + 6, 2, lw, A_DIMC, _(M_LBL_SERVERS), 0);
	ui_textf(oy + 6, 2 + lw, vw, online ? A_OK : 0, _(M_SERVERS_ONLINE), online, g_nsv);
	ui_text(oy + 7, 2, lw, A_DIMC, _(M_FIREWALL), 0);
	ui_text(oy + 7, 2 + lw, vw, g_fw_state == 1 ? A_OK : A_WARN,
		g_fw_state == 1 ? _(M_FW_SHORT_ON) : g_fw_state == 0 ? _(M_FW_SHORT_OUTDATED) : _(M_FW_SHORT_OFF), 0);

	/* ---- Performance ---- */
	ui_box(oy, iw, th, pw, _(M_PERFORMANCE), A_DIMC);
	int bx = iw + 10, bw = pw - 10 - 24;
	if (bw < 10)
		bw = 10;
	char a[32], b[32];
	ui_text(oy + 1, iw + 2, 8, A_DIMC, "CPU", 0);
	ui_bar(oy + 1, bx, bw, g_si.cpu_pct / 100.0);
	ui_textf(oy + 1, bx + bw + 1, 22, 0, "%5.1f%% (%d %s)", g_si.cpu_pct, g_si.ncpu, _(M_CORES));
	long long used = g_si.mem_total_kb - g_si.mem_avail_kb;
	ui_text(oy + 2, iw + 2, 8, A_DIMC, "RAM", 0);
	ui_bar(oy + 2, bx, bw, g_si.mem_total_kb ? (double)used / (double)g_si.mem_total_kb : 0);
	fmt_bytes(used * 1024, a, sizeof(a));
	fmt_bytes(g_si.mem_total_kb * 1024, b, sizeof(b));
	ui_textf(oy + 2, bx + bw + 1, 22, 0, "%s / %s", a, b);
	ui_text(oy + 3, iw + 2, 8, A_DIMC, _(M_DISK), 0);
	long long du = g_si.disk_total - g_si.disk_free;
	ui_bar(oy + 3, bx, bw, g_si.disk_total ? (double)du / (double)g_si.disk_total : 0);
	fmt_bytes(du, a, sizeof(a));
	fmt_bytes(g_si.disk_total, b, sizeof(b));
	ui_textf(oy + 3, bx + bw + 1, 22, 0, "%s / %s", a, b);
	ui_text(oy + 4, iw + 2, 8, A_DIMC, "Swap", 0);
	long long su = g_si.swap_total_kb - g_si.swap_free_kb;
	ui_bar(oy + 4, bx, bw, g_si.swap_total_kb ? (double)su / (double)g_si.swap_total_kb : 0);
	fmt_bytes(su * 1024, a, sizeof(a));
	fmt_bytes(g_si.swap_total_kb * 1024, b, sizeof(b));
	ui_textf(oy + 4, bx + bw + 1, 22, 0, "%s / %s", a, b);
	char up[32];
	fmt_duration(g_si.uptime_s, up, sizeof(up));
	ui_textf(oy + 5, iw + 2, pw - 4, 0, "%s %.2f %.2f %.2f    %s %s", _(M_LOAD), g_si.load[0], g_si.load[1],
		 g_si.load[2], _(M_UPTIME), up);
	ui_text(oy + 6, iw + 2, pw - 4, A_DIMC, g_si.os, 0);

	/* ---- Serveurs ---- */
	int sh = LINES - 2 - th - oy;
	ui_box(oy + th, 0, sh, COLS, _(M_SERVERS), A_DIMC);
	int show_cpu = COLS >= 92, show_up = COLS >= 102;
	char hdr[512];
	snprintf(hdr, sizeof(hdr), "  %s %s %s %s %s %s %s", upad(_(M_COL_NAME), 16), upad(_(M_COL_TYPE), 8),
		 upad(_(M_COL_VERSION), 10), upad(_(M_COL_PORT), 6), upad(_(M_COL_STATE), 14),
		 upad(_(M_COL_PLAYERS), 8), upad(_(M_COL_RAM), 9));
	if (show_cpu)
		strcat(hdr, " CPU   ");
	if (show_up) {
		strcat(hdr, " ");
		strcat(hdr, _(M_COL_UPTIME));
	}
	ui_text(oy + th + 1, 1, COLS - 2, A_TITLE, hdr, 0);
	int lh = sh - 3;
	if (sel < *top)
		*top = sel;
	if (sel >= *top + lh)
		*top = sel - lh + 1;
	for (int i = 0; i < lh && *top + i < g_nsv; i++) {
		SV *sv = &g_sv[*top + i];
		int y = oy + th + 2 + i;
		int is_sel = *top + i == sel;
		int x = 1;
		if (is_sel) {
			attron(A_SEL);
			mvhline(y, 1, ' ', COLS - 2);
			attroff(A_SEL);
		}
		int base = is_sel ? A_SEL : 0;
		ui_text(y, x, 2, base, is_sel ? ui_glyph_arrow() : " ", 0);
		x += 2;
		ui_text(y, x, 16, base | A_BOLD, sv->cfg.name, 0);
		x += 17;
		ui_text(y, x, 8, base, type_label(&sv->cfg), 0);
		x += 9;
		ui_text(y, x, 10, base, sv->cfg.mc_version[0] ? sv->cfg.mc_version : "?", 0);
		x += 11;
		ui_textf(y, x, 6, base, "%d", sv->cfg.port);
		x += 7;
		int sa;
		const char *st = sv_state(sv, &sa);
		ui_textf(y, x, 14, is_sel ? (int)A_SEL : sa, "%s %s", ui_glyph_dot(svc_is_active(sv->st.state)), st);
		x += 15;
		if (sv->pl_ok)
			ui_textf(y, x, 8, base, "%d/%d", sv->pl.online, sv->pl.max);
		else
			ui_text(y, x, 8, base, "-", 0);
		x += 9;
		char mem[32] = "-";
		if (sv->st.pid > 0)
			fmt_bytes(sv->rss_kb * 1024, mem, sizeof(mem));
		ui_text(y, x, 9, base, mem, 0);
		x += 10;
		if (show_cpu) {
			if (sv->st.pid > 0)
				ui_textf(y, x, 6, base, "%.0f%%", sv->cpu);
			else
				ui_text(y, x, 6, base, "-", 0);
			x += 7;
		}
		if (show_up) {
			char u[32] = "-";
			if (sv->st.pid > 0)
				fmt_duration(sv->st.uptime, u, sizeof(u));
			ui_text(y, x, COLS - x - 2, base, u, 0);
		}
	}
	if (g_nsv == 0)
		ui_text(oy + th + 3, 4, COLS - 8, A_WARN, _(M_NO_SERVER), 0);
	ui_draw_flash();
	ui_hints(_(M_HINT_DASHBOARD));
}

static void help_screen(void)
{
	char text[4096];
	snprintf(text, sizeof(text), _(M_HELP_TEXT), g_paths.home, svc_backend_name());
	ui_message(_(M_HELP), text);
}

static void on_signal(int sig)
{
	(void)sig;
	g_quit = 1;
}

int tui_run(const char *console_for)
{
	signal(SIGINT, on_signal);
	signal(SIGTERM, on_signal);
	signal(SIGHUP, on_signal);
	signal(SIGPIPE, SIG_IGN);
	ui_init();
	public_ip_start();
	ui_wait("curseslight", _(M_LOADING));
	svc_use_systemd();
	g_linger = svc_linger();
	sysinfo_update(&g_si);
	sv_reload();
	if (svc_use_systemd() && g_linger == 0)
		ui_flash(A_WARN, "%s", _(M_NO_LINGER));

	if (console_for) {
		if (sv_find(console_for))
			screen_console(console_for);
		else
			ui_message(_(M_ERROR), _(M_ERR_UNKNOWN_SERVER));
		ui_end();
		return 0;
	}

	int sel = 0, top = 0;
	while (!g_quit) {
		sv_poll(0);
		if (sel >= g_nsv)
			sel = g_nsv ? g_nsv - 1 : 0;
		if (ui_too_small(80, 20)) {
			wint_t c;
			int rc = ui_getkey(300, &c);
			if (rc == OK && c == 'q')
				break;
			continue;
		}
		draw_dashboard(sel, &top);
		refresh();
		wint_t ch;
		int rc = ui_getkey(500, &ch);
		if (rc == ERR)
			continue;
		SV *sv = g_nsv ? &g_sv[sel] : NULL;
		char name[64] = "";
		if (sv)
			sstrcpy(name, sizeof(name), sv->cfg.name);
		if (rc == KEY_CODE_YES) {
			switch (ch) {
			case KEY_UP: if (sel > 0) sel--; break;
			case KEY_DOWN: if (sel + 1 < g_nsv) sel++; break;
			case KEY_HOME: sel = 0; break;
			case KEY_END: sel = g_nsv ? g_nsv - 1 : 0; break;
			case KEY_ENTER: if (sv) screen_server(name); break;
			case KEY_F(1): help_screen(); break;
			case KEY_F(10): g_quit = 1; break;
			case KEY_RESIZE: clear(); break;
			}
			continue;
		}
		switch (ch) {
		case 'q': g_quit = 1; break;
		case '\n':
		case '\r': if (sv) screen_server(name); break;
		case 'n': wizard_create(); break;
		case 's': if (sv) act_start(sv); break;
		case 'x': if (sv) act_stop(sv); break;
		case 'r': if (sv) act_restart(sv); break;
		case 'c': if (sv) screen_console(name); break;
		case 'p': if (sv) screen_players(name); break;
		case 'b': if (sv) screen_backups(name); break;
		case 'j': screen_java(); break;
		case 'f': screen_firewall(); break;
		case 'l':
			sstrcpy(g_conf.lang, sizeof(g_conf.lang), i18n_lang() == LANG_FR ? "en" : "fr");
			i18n_set(g_conf.lang);
			config_save();
			break;
		case '?':
		case 'h': help_screen(); break;
		}
		/* Revenir sur le même serveur après un rechargement de la liste. */
		for (int i = 0; i < g_nsv; i++)
			if (!strcmp(g_sv[i].cfg.name, name))
				sel = i;
	}
	for (int i = 0; i < g_nsv; i++)
		rcon_close(&g_sv[i].rcon);
	ui_end();
	int running = 0;
	for (int i = 0; i < g_nsv; i++)
		if (svc_is_active(g_sv[i].st.state))
			running++;
	if (running)
		printf(_(M_EXIT_RUNNING), running);
	return 0;
}
