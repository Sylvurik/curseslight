/* curseslight - gestionnaire de serveurs Minecraft
 * mods.h : mods d'un serveur (dossier mods/), installation depuis Modrinth.
 */
#ifndef CSL_MODS_H
#define CSL_MODS_H

#include "download.h"
#include "modrinth.h"
#include "server.h"

typedef struct {
	char file[256]; /* nom réel dans mods/ (avec .disabled si désactivé) */
	int enabled;
	char sha1[41];
	long long size;
	long mtime;
	/* Identification Modrinth (vide si inconnu) */
	char project_id[16], version_id[16];
	char title[128], version[64], url[512];
	char client_side[16], server_side[16];
	/* Métadonnées lues dans le .jar (mods hors Modrinth) */
	char jar_name[128], jar_version[64];
	int jar_client_only;
} ModInfo;

typedef struct {
	MrVersion v;
	MrProject p;
	int is_dep; /* installé comme dépendance */
} ModPlan;

/* Loader Modrinth du serveur (forge, neoforge, fabric) ou NULL. */
const char *server_loader(const Server *s);
void mods_dir(const Server *s, char *out, size_t len);

/* Liste les mods. online : identifie les nouveaux fichiers sur Modrinth
 * (résultat mis en cache dans .curseslight-mods.json). Trié par nom affiché. */
int mods_scan(const Server *s, int online, ModInfo **out, int *n, char *err, size_t errlen);
const char *mod_name(const ModInfo *m);
const char *mod_version(const ModInfo *m);
/* Vrai si le mod est connu pour ne fonctionner que côté client. */
int mod_client_only(const ModInfo *m);

int mods_toggle(const Server *s, const ModInfo *m, char *err, size_t errlen);
int mods_remove(const Server *s, const ModInfo *m, char *err, size_t errlen);

/* Prépare l'installation d'un projet Modrinth et de ses dépendances
 * obligatoires absentes. Refuse un mod « client uniquement ». */
int mods_plan(const Server *s, const char *project, const ModInfo *inst, int ninst, ModPlan **plan, int *n,
	      char *err, size_t errlen);
int mods_install(const Server *s, const ModPlan *plan, int n, dl_progress_fn cb, char *err, size_t errlen);
/* Ajoute un .jar depuis un chemin local ou une URL http(s). */
int mods_add(const Server *s, const char *src, dl_progress_fn cb, char *err, size_t errlen);

/* Mises à jour disponibles : up[i].id rempli si une version plus récente
 * existe pour m[i] (mods actifs identifiés sur Modrinth). */
int mods_updates(const Server *s, const ModInfo *m, int n, MrVersion **up, int *count, char *err, size_t errlen);
int mods_update_one(const Server *s, const ModInfo *m, const MrVersion *v, dl_progress_fn cb, char *err,
		    size_t errlen);

/* Lit nom/version d'un .jar de mod (fabric.mod.json, mods.toml). */
void mod_read_jar_meta(const char *path, ModInfo *m);

#endif
