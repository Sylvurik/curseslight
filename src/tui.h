/* curseslight - gestionnaire de serveurs Minecraft
 * tui.h : interface ncurses.
 */
#ifndef CSL_TUI_H
#define CSL_TUI_H

/* Lance l'interface. Si console_for n'est pas NULL, ouvre directement la
 * console de ce serveur. */
int tui_run(const char *console_for);

#endif
