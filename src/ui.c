/* curseslight - gestionnaire de serveurs Minecraft
 * ui.c : primitives d'affichage ncurses (cadres, barres, boîtes de dialogue).
 */
#define _GNU_SOURCE
#include "ui.h"

#include <errno.h>
#include <fcntl.h>
#include <langinfo.h>
#include <locale.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "i18n.h"
#include "util.h"

static int g_utf8;
static char g_flash[256];
static int g_flash_attr;
static time_t g_flash_until;
static WINDOW *g_wait_bg; /* écran sous une fenêtre d'attente */

void ui_init(void)
{
	setlocale(LC_ALL, "");
	g_utf8 = strcmp(nl_langinfo(CODESET), "UTF-8") == 0;
	/* En UTF-8, dessiner les cadres avec les caractères Unicode plutôt que
	 * le jeu de caractères alternatif (mieux supporté par PuTTY, etc.). */
	if (g_utf8)
		setenv("NCURSES_NO_UTF8_ACS", "1", 0);
	set_escdelay(25);
	initscr();
	cbreak();
	noecho();
	nonl();
	keypad(stdscr, TRUE);
	curs_set(0);
	if (has_colors()) {
		start_color();
		use_default_colors();
		init_pair(CP_NORMAL, -1, -1);
		init_pair(CP_TITLE, COLOR_CYAN, -1);
		init_pair(CP_SEL, COLOR_WHITE, COLOR_BLUE);
		init_pair(CP_OK, COLOR_GREEN, -1);
		init_pair(CP_WARN, COLOR_YELLOW, -1);
		init_pair(CP_ERR, COLOR_RED, -1);
		init_pair(CP_DIM, COLOR_BLACK, -1);
		init_pair(CP_INFO, COLOR_CYAN, -1);
		init_pair(CP_KEY, COLOR_YELLOW, -1);
		init_pair(CP_HEADER, COLOR_BLACK, COLOR_CYAN);
		init_pair(CP_MAGENTA, COLOR_MAGENTA, -1);
		/* Le "gris" (noir gras) est illisible sur certains terminaux 8 couleurs. */
		if (COLORS >= 16)
			init_pair(CP_DIM, 8, -1);
	}
}

void ui_end(void)
{
	endwin();
}

int ui_utf8(void)
{
	return g_utf8;
}

void ui_suspend(void)
{
	def_prog_mode();
	endwin();
}

void ui_resume(void)
{
	reset_prog_mode();
	refresh();
}

int ui_getkey(int timeout_ms, wint_t *ch)
{
	timeout(timeout_ms);
	int rc = get_wch(ch);
	return rc;
}

const char *ui_glyph_dot(int on)
{
	if (g_utf8)
		return on ? "\xe2\x97\x8f" : "\xe2\x97\x8b"; /* ● ○ */
	return on ? "*" : "o";
}

const char *ui_glyph_arrow(void)
{
	return g_utf8 ? "\xe2\x96\xb6" : ">"; /* ▶ */
}

int ui_too_small(int min_w, int min_h)
{
	if (COLS >= min_w && LINES >= min_h)
		return 0;
	erase();
	ui_textf(0, 0, COLS, A_WARN, _(M_TERM_TOO_SMALL), min_w, min_h, COLS, LINES);
	refresh();
	return 1;
}

void ui_text(int y, int x, int w, int attr, const char *s, int pad)
{
	if (w <= 0 || y < 0 || y >= LINES || x >= COLS)
		return;
	if (x + w > COLS)
		w = COLS - x;
	size_t nb = utf8_bytes_for_width(s, (size_t)w);
	attron(attr);
	mvaddnstr(y, x, s, (int)nb);
	if (pad) {
		char tmp[2048];
		size_t l = nb < sizeof(tmp) - 1 ? nb : sizeof(tmp) - 1;
		memcpy(tmp, s, l);
		tmp[l] = '\0';
		int used = (int)utf8_width(tmp);
		if (used > w)
			used = w;
		for (int i = used; i < w; i++)
			addch(' ');
	}
	attroff(attr);
}

void ui_textf(int y, int x, int w, int attr, const char *fmt, ...)
{
	char buf[2048];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	ui_text(y, x, w, attr, buf, 0);
}

void ui_box(int y, int x, int h, int w, const char *title, int attr)
{
	if (h < 2 || w < 2)
		return;
	attron(attr);
	mvaddch(y, x, ACS_ULCORNER);
	mvhline(y, x + 1, ACS_HLINE, w - 2);
	mvaddch(y, x + w - 1, ACS_URCORNER);
	mvvline(y + 1, x, ACS_VLINE, h - 2);
	mvvline(y + 1, x + w - 1, ACS_VLINE, h - 2);
	mvaddch(y + h - 1, x, ACS_LLCORNER);
	mvhline(y + h - 1, x + 1, ACS_HLINE, w - 2);
	mvaddch(y + h - 1, x + w - 1, ACS_LRCORNER);
	attroff(attr);
	if (title && *title) {
		char t[256];
		snprintf(t, sizeof(t), " %s ", title);
		ui_text(y, x + 2, w - 4, A_TITLE, t, 0);
	}
}

void ui_bar(int y, int x, int w, double frac)
{
	if (w < 4)
		return;
	if (frac < 0)
		frac = 0;
	if (frac > 1)
		frac = 1;
	int inner = w - 2;
	int filled = (int)(frac * inner + 0.5);
	mvaddch(y, x, '[');
	for (int i = 0; i < inner; i++) {
		if (i < filled) {
			double pos = (double)(i + 1) / inner;
			int a = pos > 0.85 ? A_ERR : (pos > 0.66 ? A_WARN : A_OK);
			attron(a);
			addch('|');
			attroff(a);
		} else {
			attron(A_DIMC);
			addch('.');
			attroff(A_DIMC);
		}
	}
	addch(']');
}

void ui_hints(const char *hints)
{
	/* Un écran principal se redessine : l'écran mémorisé est périmé. */
	if (g_wait_bg) {
		delwin(g_wait_bg);
		g_wait_bg = NULL;
	}
	int y = LINES - 1;
	move(y, 0);
	clrtoeol();
	int x = 1;
	char *copy = xstrdup(hints), *save = NULL;
	for (char *t = strtok_r(copy, "|", &save); t; t = strtok_r(NULL, "|", &save)) {
		char *colon = strchr(t, ':');
		if (!colon)
			continue;
		*colon = '\0';
		int kl = (int)utf8_len(t), ll = (int)utf8_len(colon + 1);
		if (x + kl + ll + 2 >= COLS)
			break;
		ui_text(y, x, kl, A_KEY, t, 0);
		ui_text(y, x + kl + 1, ll, 0, colon + 1, 0);
		x += kl + ll + 3;
	}
	free(copy);
}

void ui_flash(int attr, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(g_flash, sizeof(g_flash), fmt, ap);
	va_end(ap);
	/* Une seule ligne */
	for (char *p = g_flash; *p; p++)
		if (*p == '\n')
			*p = ' ';
	g_flash_attr = attr;
	g_flash_until = time(NULL) + 5;
}

void ui_draw_flash(void)
{
	if (!g_flash[0] || time(NULL) > g_flash_until)
		return;
	move(LINES - 2, 0);
	clrtoeol();
	ui_text(LINES - 2, 1, COLS - 2, g_flash_attr, g_flash, 0);
}

/* ---------------- Boîtes de dialogue ----------------
 * Chaque dialogue modal sauvegarde l'écran en dessous et le restaure en
 * partant. Les fenêtres d'attente (ui_wait, progression) mémorisent l'écran
 * d'avant leur premier affichage : le dialogue suivant repart de celui-ci. */


static void wait_bg_save(void)
{
	if (!g_wait_bg)
		g_wait_bg = dupwin(stdscr);
}

static WINDOW *dlg_begin(void)
{
	if (g_wait_bg) {
		overwrite(g_wait_bg, stdscr);
		delwin(g_wait_bg);
		g_wait_bg = NULL;
	}
	return dupwin(stdscr);
}

static void dlg_end(WINDOW *save)
{
	if (!save)
		return;
	overwrite(save, stdscr);
	delwin(save);
	refresh();
}

/* Découpe un texte en lignes d'au plus w caractères. */
static int wrap(const char *text, int w, char lines[][512], int maxl)
{
	int n = 0;
	const char *p = text;
	while (*p && n < maxl) {
		const char *nl = strchr(p, '\n');
		size_t seg = nl ? (size_t)(nl - p) : strlen(p);
		char para[2048];
		if (seg >= sizeof(para))
			seg = sizeof(para) - 1;
		memcpy(para, p, seg);
		para[seg] = '\0';
		const char *q = para;
		if (!*q)
			lines[n++][0] = '\0';
		while (*q && n < maxl) {
			size_t chars = utf8_len(q);
			if ((int)chars <= w) {
				sstrcpy(lines[n++], 512, q);
				break;
			}
			size_t cut = utf8_bytes_for(q, (size_t)w);
			size_t sp = cut;
			while (sp > 0 && q[sp] != ' ')
				sp--;
			if (sp == 0)
				sp = cut;
			size_t l = sp < 511 ? sp : 511;
			memcpy(lines[n], q, l);
			lines[n][l] = '\0';
			n++;
			q += sp;
			while (*q == ' ')
				q++;
		}
		if (!nl)
			break;
		p = nl + 1;
	}
	return n;
}

typedef struct {
	int y, x, h, w;
} Rect;

static Rect dialog_rect(int want_w, int lines)
{
	Rect r;
	r.w = want_w > COLS - 4 ? COLS - 4 : want_w;
	if (r.w < 20)
		r.w = COLS;
	r.h = lines + 4;
	if (r.h > LINES - 2)
		r.h = LINES - 2;
	r.y = (LINES - r.h) / 2;
	r.x = (COLS - r.w) / 2;
	return r;
}

static void clear_rect(Rect r)
{
	for (int i = 0; i < r.h; i++) {
		move(r.y + i, r.x);
		for (int j = 0; j < r.w; j++)
			addch(' ');
	}
}

static void draw_text_dialog(const char *title, const char *text, const char *footer, int attr)
{
	static char lines[64][512];
	int w = COLS - 8 > 76 ? 76 : COLS - 8;
	int n = wrap(text, w - 4, lines, 64);
	Rect r = dialog_rect(w, n + (footer ? 2 : 0));
	clear_rect(r);
	ui_box(r.y, r.x, r.h, r.w, title, attr);
	for (int i = 0; i < n && i < r.h - 4; i++)
		ui_text(r.y + 2 + i, r.x + 2, r.w - 4, 0, lines[i], 0);
	if (footer)
		ui_text(r.y + r.h - 2, r.x + 2, r.w - 4, A_KEY, footer, 0);
}

void ui_message(const char *title, const char *text)
{
	WINDOW *save = dlg_begin();
	for (;;) {
		draw_text_dialog(title, text, _(M_PRESS_KEY), A_TITLE);
		refresh();
		wint_t ch;
		int rc = ui_getkey(-1, &ch);
		if (rc == KEY_CODE_YES && ch == KEY_RESIZE) {
			clear();
			continue;
		}
		if (rc != ERR)
			break;
	}
	dlg_end(save);
}

int ui_confirm(const char *title, const char *text)
{
	WINDOW *save = dlg_begin();
	int result = -1;
	while (result < 0) {
		draw_text_dialog(title, text, _(M_YES_NO), A_WARN);
		refresh();
		wint_t ch;
		int rc = ui_getkey(-1, &ch);
		if (rc == KEY_CODE_YES) {
			if (ch == KEY_RESIZE)
				clear();
			continue;
		}
		if (rc == ERR)
			continue;
		if (ch == 'o' || ch == 'O' || ch == 'y' || ch == 'Y')
			result = 1;
		else if (ch == 'n' || ch == 'N' || ch == UI_KEY_ESC || ch == 'q')
			result = 0;
	}
	dlg_end(save);
	return result;
}

int ui_countdown(const char *title, const char *text, int seconds)
{
	WINDOW *save = dlg_begin();
	time_t end = time(NULL) + seconds;
	int result = -2;
	while (result == -2) {
		int left = (int)(end - time(NULL));
		if (left <= 0) {
			result = -1;
			break;
		}
		char buf[2048];
		snprintf(buf, sizeof(buf), text, left);
		draw_text_dialog(title, buf, _(M_YES_NO), A_WARN);
		refresh();
		wint_t ch;
		int rc = ui_getkey(250, &ch);
		if (rc == KEY_CODE_YES && ch == KEY_RESIZE)
			clear();
		if (rc != OK)
			continue;
		if (ch == 'o' || ch == 'O' || ch == 'y' || ch == 'Y')
			result = 1;
		else if (ch == 'n' || ch == 'N' || ch == UI_KEY_ESC)
			result = 0;
	}
	dlg_end(save);
	return result;
}

void ui_wait(const char *title, const char *text)
{
	wait_bg_save();
	draw_text_dialog(title, text, NULL, A_TITLE);
	refresh();
}

int ui_input(const char *title, const char *prompt, char *buf, size_t len)
{
	WINDOW *save = dlg_begin();
	LineEdit le;
	le_set(&le, buf);
	curs_set(1);
	int ok = -1;
	while (ok < 0) {
		static char lines[16][512];
		int w = COLS - 8 > 70 ? 70 : COLS - 8;
		int n = wrap(prompt, w - 4, lines, 16);
		Rect r = dialog_rect(w, n + 4);
		clear_rect(r);
		ui_box(r.y, r.x, r.h, r.w, title, A_TITLE);
		for (int i = 0; i < n; i++)
			ui_text(r.y + 2 + i, r.x + 2, r.w - 4, 0, lines[i], 0);
		ui_text(r.y + r.h - 2, r.x + 2, r.w - 4, A_KEY, _(M_INPUT_HINT), 0);
		le_draw(&le, r.y + 3 + n, r.x + 2, r.w - 4, A_SEL);
		refresh();
		wint_t ch;
		int rc = ui_getkey(-1, &ch);
		if (rc == ERR)
			continue;
		if (rc == KEY_CODE_YES && ch == KEY_RESIZE) {
			clear();
			continue;
		}
		if (rc == OK && ch == UI_KEY_ESC)
			ok = 0;
		else if ((rc == OK && (ch == '\r' || ch == '\n')) || (rc == KEY_CODE_YES && ch == KEY_ENTER))
			ok = 1;
		else
			le_key(&le, rc, ch);
	}
	curs_set(0);
	dlg_end(save);
	if (ok)
		le_get(&le, buf, len);
	return ok;
}

static int match_filter(const char *item, const char *filter)
{
	if (!*filter)
		return 1;
	return strcasestr(item, filter) != NULL;
}

int ui_menu(const char *title, const char *const *items, int n, int sel, int filterable)
{
	WINDOW *save = dlg_begin();
	int *vis = xmalloc(sizeof(int) * (size_t)(n ? n : 1));
	char filter[64] = "";
	int top = 0, cur = 0, result = -2;
	int first = 1;
	while (result == -2) {
		int nv = 0;
		for (int i = 0; i < n; i++)
			if (match_filter(items[i], filter))
				vis[nv++] = i;
		if (first) {
			for (int i = 0; i < nv; i++)
				if (vis[i] == sel)
					cur = i;
			first = 0;
		}
		if (cur >= nv)
			cur = nv ? nv - 1 : 0;
		int maxw = (int)utf8_len(title) + 6;
		for (int i = 0; i < n; i++) {
			int l = (int)utf8_len(items[i]) + 6;
			if (l > maxw)
				maxw = l;
		}
		if (maxw < 40)
			maxw = 40;
		int rows = nv < 3 ? 3 : nv;
		Rect r = dialog_rect(maxw, rows + (filterable ? 2 : 0));
		int list_h = r.h - 4 - (filterable ? 2 : 0);
		if (cur < top)
			top = cur;
		if (cur >= top + list_h)
			top = cur - list_h + 1;
		clear_rect(r);
		ui_box(r.y, r.x, r.h, r.w, title, A_TITLE);
		for (int i = 0; i < list_h && top + i < nv; i++) {
			int idx = vis[top + i];
			int a = (top + i == cur) ? A_SEL : 0;
			ui_text(r.y + 2 + i, r.x + 2, r.w - 4, a, items[idx], 1);
		}
		if (nv == 0)
			ui_text(r.y + 2, r.x + 2, r.w - 4, A_DIMC, _(M_NO_MATCH), 0);
		if (top > 0)
			ui_text(r.y + 1, r.x + r.w - 4, 2, A_DIMC, "^", 0);
		if (top + list_h < nv)
			ui_text(r.y + r.h - 2 - (filterable ? 2 : 0), r.x + r.w - 4, 2, A_DIMC, "v", 0);
		if (filterable)
			ui_textf(r.y + r.h - 2, r.x + 2, r.w - 4, A_KEY, "%s %s_", _(M_FILTER), filter);
		refresh();
		wint_t ch;
		int rc = ui_getkey(-1, &ch);
		if (rc == ERR)
			continue;
		if (rc == KEY_CODE_YES) {
			switch (ch) {
			case KEY_UP: cur = cur > 0 ? cur - 1 : (nv ? nv - 1 : 0); break;
			case KEY_DOWN: cur = cur + 1 < nv ? cur + 1 : 0; break;
			case KEY_PPAGE: cur = cur > list_h ? cur - list_h : 0; break;
			case KEY_NPAGE: cur = cur + list_h < nv ? cur + list_h : (nv ? nv - 1 : 0); break;
			case KEY_HOME: cur = 0; break;
			case KEY_END: cur = nv ? nv - 1 : 0; break;
			case KEY_ENTER: if (nv) result = vis[cur]; break;
			case KEY_BACKSPACE:
				if (filterable && *filter)
					filter[strlen(filter) - 1] = '\0';
				break;
			case KEY_RESIZE: clear(); break;
			}
			continue;
		}
		if (ch == UI_KEY_ESC) {
			result = -1;
		} else if (ch == '\r' || ch == '\n') {
			if (nv)
				result = vis[cur];
		} else if (ch == 127 || ch == 8) {
			if (filterable && *filter)
				filter[strlen(filter) - 1] = '\0';
		} else if (filterable && ch >= 32 && ch < 127 && strlen(filter) < sizeof(filter) - 1) {
			size_t l = strlen(filter);
			filter[l] = (char)ch;
			filter[l + 1] = '\0';
			cur = 0;
			top = 0;
		} else if (!filterable && ch == 'q') {
			result = -1;
		}
	}
	free(vis);
	dlg_end(save);
	return result;
}

int ui_dl_progress(void *ud, long long now, long long total)
{
	static struct timespec last;
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	long ms = (t.tv_sec - last.tv_sec) * 1000 + (t.tv_nsec - last.tv_nsec) / 1000000;
	if (ms < 100 && now != total)
		return 0;
	last = t;
	wait_bg_save();
	const char *label = ud;
	int w = COLS - 8 > 70 ? 70 : COLS - 8;
	Rect r = dialog_rect(w, 3);
	clear_rect(r);
	ui_box(r.y, r.x, r.h, r.w, _(M_DOWNLOADING), A_TITLE);
	ui_text(r.y + 2, r.x + 2, r.w - 4, 0, label, 0);
	char a[32], b[32];
	fmt_bytes(now, a, sizeof(a));
	if (total > 0) {
		fmt_bytes(total, b, sizeof(b));
		ui_bar(r.y + 3, r.x + 2, r.w - 24, (double)now / (double)total);
		ui_textf(r.y + 3, r.x + r.w - 21, 20, 0, "%s / %s", a, b);
	} else {
		ui_textf(r.y + 3, r.x + 2, r.w - 4, 0, "%s", a);
	}
	ui_text(r.y + 4, r.x + 2, r.w - 4, A_DIMC, _(M_ESC_CANCEL), 0);
	refresh();
	/* Échap pour annuler */
	wint_t ch;
	if (ui_getkey(0, &ch) == OK && ch == UI_KEY_ESC)
		return 1;
	return 0;
}

int ui_run_logged(const char *title, const char *const argv[], const char *cwd, const char *logfile)
{
	pid_t pid = spawn_cmd(argv, cwd, logfile);
	if (pid < 0)
		return -1;
	int status = 0, done = 0, cancelled = 0;
	while (!done) {
		pid_t w = waitpid(pid, &status, WNOHANG);
		if (w == pid)
			done = 1;
		/* Affiche les dernières lignes du journal. */
		erase();
		ui_box(0, 0, LINES - 1, COLS, title, A_TITLE);
		size_t len = 0;
		char *data = read_file(logfile, &len);
		if (data) {
			int h = LINES - 3;
			/* remonte de h lignes depuis la fin */
			int count = 0;
			char *p = data + len;
			while (p > data && count <= h) {
				p--;
				if (*p == '\n')
					count++;
			}
			if (*p == '\n')
				p++;
			int y = 1;
			char *save = NULL;
			for (char *l = strtok_r(p, "\n", &save); l && y < LINES - 2; l = strtok_r(NULL, "\n", &save)) {
				for (char *c = l; *c; c++)
					if (*c == '\r' || *c == '\t')
						*c = ' ';
				ui_text(y++, 2, COLS - 4, 0, l, 0);
			}
			free(data);
		}
		ui_hints(_(M_HINT_RUNNING));
		refresh();
		wint_t ch;
		int rc = ui_getkey(done ? 0 : 300, &ch);
		if (!done && rc == OK && ch == UI_KEY_ESC) {
			if (ui_confirm(title, _(M_CONFIRM_CANCEL))) {
				kill(pid, SIGTERM);
				cancelled = 1;
			}
		}
	}
	if (cancelled)
		return -2;
	return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

/* ---------------- Éditeur de ligne ---------------- */

void le_set(LineEdit *le, const char *utf8)
{
	memset(le, 0, sizeof(*le));
	size_t n = mbstowcs(le->buf, utf8 ? utf8 : "", ARRAY_LEN(le->buf) - 1);
	if (n == (size_t)-1)
		n = 0;
	le->buf[n] = 0;
	le->len = (int)n;
	le->cur = le->len;
}

int le_key(LineEdit *le, int rc, wint_t ch)
{
	if (rc == KEY_CODE_YES) {
		switch (ch) {
		case KEY_LEFT: if (le->cur > 0) le->cur--; return 1;
		case KEY_RIGHT: if (le->cur < le->len) le->cur++; return 1;
		case KEY_HOME: le->cur = 0; return 1;
		case KEY_END: le->cur = le->len; return 1;
		case KEY_BACKSPACE:
			if (le->cur > 0) {
				wmemmove(le->buf + le->cur - 1, le->buf + le->cur, (size_t)(le->len - le->cur + 1));
				le->cur--;
				le->len--;
			}
			return 1;
		case KEY_DC:
			if (le->cur < le->len) {
				wmemmove(le->buf + le->cur, le->buf + le->cur + 1, (size_t)(le->len - le->cur));
				le->len--;
			}
			return 1;
		}
		return 0;
	}
	if (rc != OK)
		return 0;
	if (ch == 127 || ch == 8)
		return le_key(le, KEY_CODE_YES, KEY_BACKSPACE);
	if (ch == 1) { /* Ctrl-A */
		le->cur = 0;
		return 1;
	}
	if (ch == 5) { /* Ctrl-E */
		le->cur = le->len;
		return 1;
	}
	if (ch == 21) { /* Ctrl-U : efface tout */
		le->len = le->cur = 0;
		le->buf[0] = 0;
		return 1;
	}
	if (ch < 32 || ch == 127)
		return 0;
	if (le->len >= (int)ARRAY_LEN(le->buf) - 1)
		return 1;
	wmemmove(le->buf + le->cur + 1, le->buf + le->cur, (size_t)(le->len - le->cur + 1));
	le->buf[le->cur++] = (wchar_t)ch;
	le->len++;
	return 1;
}

void le_draw(LineEdit *le, int y, int x, int w, int attr)
{
	if (w < 2)
		return;
	if (le->cur < le->scroll)
		le->scroll = le->cur;
	if (le->cur >= le->scroll + w)
		le->scroll = le->cur - w + 1;
	attron(attr);
	move(y, x);
	for (int i = 0; i < w; i++)
		addch(' ');
	int n = le->len - le->scroll;
	if (n > w)
		n = w;
	if (n > 0)
		mvaddnwstr(y, x, le->buf + le->scroll, n);
	attroff(attr);
	move(y, x + le->cur - le->scroll);
}

void le_get(const LineEdit *le, char *out, size_t len)
{
	size_t n = wcstombs(out, le->buf, len - 1);
	if (n == (size_t)-1)
		n = 0;
	out[n] = '\0';
}
