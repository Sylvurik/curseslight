/* mcsm - Minecraft Server Manager
 * sources.h : versions et téléchargement des serveurs Vanilla (Mojang) et Forge.
 */
#ifndef MCSM_SOURCES_H
#define MCSM_SOURCES_H

#include "download.h"

typedef struct {
	char id[48];
	char type[24]; /* release, snapshot, old_beta, old_alpha */
	char url[300];
} McVersion;

/* Liste des versions Mojang, de la plus récente à la plus ancienne.
 * Utilise le cache local si le réseau est indisponible. */
int mojang_versions(McVersion **out, int *count, char *err, size_t errlen);
/* Récupère l'URL du jar serveur, son SHA-1 et la version de Java requise. */
int mojang_server_info(const McVersion *v, char *jar_url, size_t ulen, char *sha1, size_t slen, int *java_major,
		       char *err, size_t errlen);
/* Vérifie le SHA-1 d'un fichier (avec sha1sum). 0 si identique ou si sha1sum absent. */
int verify_sha1(const char *path, const char *sha1);

typedef struct {
	char mc[32];
	char forge[48];
	int recommended; /* 1 = recommandée, 0 = dernière */
} ForgeVersion;

int forge_versions(ForgeVersion **out, int *count, char *err, size_t errlen);
/* Télécharge l'installeur Forge dans dest. */
int forge_download_installer(const char *mc, const char *forge, const char *dest, dl_progress_fn cb, void *ud,
			     char *err, size_t errlen);
/* Après installation, détermine comment lancer le serveur :
 * "args:<fichier unix_args.txt>" (Forge 1.17+) ou "jar:<fichier>". 0 si trouvé. */
int forge_detect_launch(const char *dir, const char *mc, const char *forge, char *launch, size_t len);

/* Compare deux numéros de version ("1.20.1" < "1.20.10"). */
int version_cmp(const char *a, const char *b);

#endif
