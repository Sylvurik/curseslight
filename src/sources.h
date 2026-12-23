/* curseslight - gestionnaire de serveurs Minecraft
 * sources.h : versions et téléchargement des serveurs Vanilla (Mojang) et Forge.
 */
#ifndef CSL_SOURCES_H
#define CSL_SOURCES_H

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
/* Vérifie le SHA-1 d'un fichier. 0 si identique (ou si sha1 est vide). */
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

/* Version de Java requise par une version de Minecraft, d'après Mojang
 * (repli sur une estimation si le réseau est indisponible). */
int mojang_java_for(const char *mc);

/* Détermine le lancement après un installeur Forge/NeoForge.
 * maven_dir : ex. "net/neoforged/neoforge/21.1.77". */
int installer_detect_launch(const char *dir, const char *maven_dir, char *launch, size_t len);

/* ---- NeoForge (Minecraft 1.20.2 et plus) ---- */
typedef struct {
	char mc[32];
	char version[48]; /* dernière version (stable si possible) */
	int beta;
} NeoVersion;

/* Une entrée par version de Minecraft, la plus récente d'abord. */
int neoforge_versions(NeoVersion **out, int *count, char *err, size_t errlen);
/* Version de Minecraft correspondant à une version de NeoForge (ex. 21.1.77 -> 1.21.1). */
int neoforge_mc_of(const char *nf, char *mc, size_t len);
int neoforge_download_installer(const char *version, const char *dest, dl_progress_fn cb, void *ud, char *err,
				size_t errlen);

/* ---- Fabric ---- */
/* Versions de Minecraft gérées par Fabric (stables), la plus récente d'abord. */
int fabric_game_versions(char (**out)[32], int *count, char *err, size_t errlen);
/* Dernières versions stables du loader et de l'installeur. */
int fabric_latest(char *loader, size_t ll, char *installer, size_t il, char *err, size_t errlen);
/* Télécharge le lanceur serveur Fabric (fabric-server-launch.jar). */
int fabric_download_server(const char *mc, const char *loader, const char *installer, const char *dest,
			   dl_progress_fn cb, void *ud, char *err, size_t errlen);

/* Compare deux numéros de version ("1.20.1" < "1.20.10"). */
int version_cmp(const char *a, const char *b);

#endif
