/* curseslight - gestionnaire de serveurs Minecraft
 * modrinth.h : client de l'API Modrinth (https://docs.modrinth.com/api/).
 */
#ifndef CSL_MODRINTH_H
#define CSL_MODRINTH_H

#include <stddef.h>

#define MR_MAX_DEPS 48

typedef struct {
	char id[16];
	char slug[96];
	char title[128];
	char description[300];
	long long downloads;
	char client_side[16]; /* required | optional | unsupported | unknown */
	char server_side[16];
} MrProject;

typedef struct {
	char project_id[16];
	char version_id[16];
	char type[16]; /* required | optional | incompatible | embedded */
} MrDep;

typedef struct {
	char id[16];
	char project_id[16];
	char name[128];
	char version_number[64];
	char type[16]; /* release | beta | alpha */
	char url[512];
	char filename[256];
	char sha1[41];
	long long size;
	int ndeps;
	MrDep deps[MR_MAX_DEPS];
} MrVersion;

/* Recherche de mods compatibles avec un loader (forge, neoforge, fabric) et une
 * version de Minecraft, utilisables côté serveur. */
int mr_search(const char *query, const char *loader, const char *mc, MrProject **out, int *n, char *err,
	      size_t errlen);
int mr_project(const char *id_or_slug, MrProject *p, char *err, size_t errlen);
/* Plusieurs projets d'un coup (ordre quelconque). */
int mr_projects(char (*ids)[16], int nids, MrProject **out, int *n, char *err, size_t errlen);
/* Versions d'un projet pour ce loader et cette version de Minecraft, la plus
 * récente d'abord. */
int mr_versions(const char *project, const char *loader, const char *mc, MrVersion **out, int *n, char *err,
		size_t errlen);
/* Meilleure version : la release la plus récente, sinon la plus récente. */
int mr_best_version(const char *project, const char *loader, const char *mc, MrVersion *v, char *err,
		    size_t errlen);
int mr_version(const char *id, MrVersion *v, char *err, size_t errlen);
/* Identifie des fichiers par leur SHA-1 : out[i].id est vide si inconnu. */
int mr_from_hashes(char (*sha1)[41], int n, MrVersion **out, char *err, size_t errlen);
/* Dernière version compatible pour chaque fichier (out[i].id vide si aucune). */
int mr_updates(char (*sha1)[41], int n, const char *loader, const char *mc, MrVersion **out, char *err,
	       size_t errlen);

#endif
