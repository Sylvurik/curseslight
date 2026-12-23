/* curseslight - gestionnaire de serveurs Minecraft
 * zip.h : lecture et écriture d'archives zip (modpacks .mrpack, server packs,
 *         métadonnées des .jar de mods). Zip64 non géré.
 */
#ifndef CSL_ZIP_H
#define CSL_ZIP_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef struct {
	char *name;
	uint32_t csize, size, crc, local_off;
	uint16_t method;
} ZipEntry;

typedef struct {
	FILE *f;
	ZipEntry *e;
	int n;
} Zip;

int zip_open(Zip *z, const char *path);
void zip_close(Zip *z);
int zip_find(const Zip *z, const char *name);
/* Contenu d'une entrée (terminé par '\0', à libérer). NULL si erreur. */
char *zip_read(Zip *z, int idx, size_t *len);
/* Extrait une entrée dans un fichier (dossiers parents créés). */
int zip_extract(Zip *z, int idx, const char *dest);
/* Vrai si un chemin d'archive est sûr (relatif, sans "..", sans "\\"). */
int zip_safe_path(const char *p);

typedef struct {
	FILE *f;
	ZipEntry *e;
	int n, cap;
	uint32_t off;
} ZipWriter;

int zipw_open(ZipWriter *w, const char *path);
int zipw_add(ZipWriter *w, const char *name, const void *data, size_t len);
int zipw_add_file(ZipWriter *w, const char *name, const char *src);
int zipw_close(ZipWriter *w);

#endif
