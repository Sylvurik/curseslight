/* curseslight - gestionnaire de serveurs Minecraft
 * ui.h : primitives d'affichage ncurses (cadres, barres, boîtes de dialogue).
 */
#ifndef CSL_UI_H
#define CSL_UI_H

#define _XOPEN_SOURCE_EXTENDED 1
#include <ncursesw/curses.h>
#include <stddef.h>
#include <wchar.h>

enum {
	CP_NORMAL = 1,
	CP_TITLE,
	CP_SEL,
	CP_OK,
	CP_WARN,
	CP_ERR,
	CP_DIM,
	CP_INFO,
	CP_KEY,
	CP_HEADER,
	CP_MAGENTA,
};

#define A_TITLE (COLOR_PAIR(CP_TITLE) | A_BOLD)
#define A_SEL (COLOR_PAIR(CP_SEL) | A_BOLD)
#define A_OK (COLOR_PAIR(CP_OK) | A_BOLD)
#define A_WARN (COLOR_PAIR(CP_WARN) | A_BOLD)
#define A_ERR (COLOR_PAIR(CP_ERR) | A_BOLD)
#define A_DIMC (COLOR_PAIR(CP_DIM) | A_BOLD)
#define A_INFO (COLOR_PAIR(CP_INFO))
#define A_KEY (COLOR_PAIR(CP_KEY) | A_BOLD)
#define A_HEADER (COLOR_PAIR(CP_HEADER))

void ui_init(void);
void ui_end(void);
int ui_utf8(void); /* vrai si le terminal est en UTF-8 */
/* Suspend/reprend ncurses (pour lancer un programme interactif). */
void ui_suspend(void);
void ui_resume(void);

/* Lecture d'une touche avec délai (ms). Renvoie ERR si rien.
 * *is_key vaut 1 pour une touche spéciale (KEY_*). */
int ui_getkey(int timeout_ms, wint_t *ch);
#define UI_KEY_ESC 27

void ui_box(int y, int x, int h, int w, const char *title, int attr);
/* Écrit s (UTF-8) en tronquant à w caractères ; si pad, complète avec des espaces. */
void ui_text(int y, int x, int w, int attr, const char *s, int pad);
void ui_textf(int y, int x, int w, int attr, const char *fmt, ...) __attribute__((format(printf, 5, 6)));
/* Barre de remplissage façon vumètre : [|||||.....] */
void ui_bar(int y, int x, int w, double frac);
/* Ligne d'aide en bas de l'écran : "Entrée:ouvrir|n:nouveau|q:quitter" */
void ui_hints(const char *hints);
/* Message temporaire affiché au-dessus de la ligne d'aide. */
void ui_flash(int attr, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void ui_draw_flash(void);
const char *ui_glyph_dot(int on);
const char *ui_glyph_arrow(void);
int ui_too_small(int min_w, int min_h);

/* Boîtes de dialogue modales. */
void ui_message(const char *title, const char *text);
int ui_confirm(const char *title, const char *text);
/* Saisie d'une ligne. Renvoie 1 si validée. buf contient la valeur initiale. */
int ui_input(const char *title, const char *prompt, char *buf, size_t len);
/* Liste de choix. filterable : la frappe filtre la liste. Renvoie l'indice ou -1. */
int ui_menu(const char *title, const char *const *items, int n, int sel, int filterable);
/* Question oui/non avec compte à rebours. text contient un %d (secondes
 * restantes). Renvoie 1 (oui), 0 (non) ou -1 (délai écoulé). */
int ui_countdown(const char *title, const char *text, int seconds);
/* Fenêtre d'attente (non bloquante, s'efface au prochain dessin). */
void ui_wait(const char *title, const char *text);
/* Rappel de progression pour les téléchargements (ud = libellé). */
int ui_dl_progress(void *ud, long long now, long long total);
/* Lance une commande et affiche sa sortie en direct. Renvoie le code de sortie. */
int ui_run_logged(const char *title, const char *const argv[], const char *cwd, const char *logfile);

/* ---- Éditeur de ligne (saisie, console) ---- */
typedef struct {
	wchar_t buf[512];
	int len, cur, scroll;
} LineEdit;

void le_set(LineEdit *le, const char *utf8);
/* Traite une touche ; renvoie 1 si elle a été consommée. */
int le_key(LineEdit *le, int rc, wint_t ch);
void le_draw(LineEdit *le, int y, int x, int w, int attr);
void le_get(const LineEdit *le, char *out, size_t len);

#endif
