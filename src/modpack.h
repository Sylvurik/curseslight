/* curseslight - gestionnaire de serveurs Minecraft
 * modpack.h : import de modpacks (.mrpack Modrinth, « server packs » .zip)
 *             et export d'un modpack client pour les joueurs.
 */
#ifndef CSL_MODPACK_H
#define CSL_MODPACK_H

#include "install.h"
#include "server.h"

enum { PACK_MRPACK = 1, PACK_ZIP = 2 };

typedef struct {
	int kind;
	char name[128], version[64];
	char type[16]; /* forge | neoforge | fabric | "" (inconnu) */
	char mc[48], loader[48];
	int nfiles, nserver; /* .mrpack : fichiers au total / pour le serveur */
	int preinstalled;    /* .zip : loader déjà installé dans le pack */
	char prefix[256];    /* .zip : dossier racine commun à retirer */
	char launch[PATH_MAX];
} PackInfo;

/* Analyse un fichier de modpack sans rien installer. */
int modpack_inspect(const char *file, PackInfo *pi, char *err, size_t errlen);
/* Installe le modpack dans s->dir (s->type, s->mc_version, s->loader_version
 * doivent être remplis, éventuellement depuis PackInfo). */
int modpack_install(Server *s, const char *file, const PackInfo *pi, const InstallUI *ui, char *err, size_t errlen);
/* Exporte un modpack client (.mrpack) avec les mods actifs du serveur (sauf
 * ceux qui ne servent que côté serveur). */
int modpack_export(const Server *s, char *out_path, size_t outlen, int *nref, int *nembed, char *err,
		   size_t errlen);

#endif
