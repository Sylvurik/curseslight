/* curseslight - gestionnaire de serveurs Minecraft
 * install.h : installation d'un nouveau serveur (commun à l'interface et à
 *             la ligne de commande).
 */
#ifndef CSL_INSTALL_H
#define CSL_INSTALL_H

#include "download.h"
#include "server.h"

/* Lance une commande longue (installeur Forge) en affichant sa sortie. */
typedef int (*install_run_fn)(const char *title, const char *const argv[], const char *cwd, const char *logfile);

typedef struct {
	dl_progress_fn progress; /* ud = libellé (const char *) */
	install_run_fn run;
} InstallUI;

/* Chaque fonction crée s->dir et y installe le serveur. s->type,
 * s->mc_version, s->launch... sont mis à jour. */
int install_vanilla(Server *s, const char *jar_url, const char *sha1, const InstallUI *ui, char *err, size_t errlen);
int install_forge(Server *s, const InstallUI *ui, char *err, size_t errlen);
int install_custom(Server *s, const char *src_jar, char *err, size_t errlen);
/* s->mc_version et s->loader_version doivent être remplis. */
int install_neoforge(Server *s, const InstallUI *ui, char *err, size_t errlen);
int install_fabric(Server *s, const InstallUI *ui, char *err, size_t errlen);
/* Installe le loader indiqué par s->type (vanilla, forge, neoforge, fabric)
 * pour s->mc_version / s->loader_version. Pour vanilla, va chercher le jar
 * chez Mojang. */
int install_loader(Server *s, const InstallUI *ui, char *err, size_t errlen);
/* Termine la création : eula.txt, curseslight.conf, server.properties, script de
 * lancement, unités systemd. À n'appeler qu'après accord sur l'EULA. */
int install_finish(Server *s, char *err, size_t errlen);

/* Lance une commande en affichant sa sortie dans le terminal (mode texte). */
int install_run_plain(const char *title, const char *const argv[], const char *cwd, const char *logfile);

#endif
