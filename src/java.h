/* curseslight - gestionnaire de serveurs Minecraft
 * java.h : détection et téléchargement des environnements Java.
 */
#ifndef CSL_JAVA_H
#define CSL_JAVA_H

#include "download.h"
#include "util.h"

typedef struct {
	char path[PATH_MAX]; /* chemin réel de l'exécutable java */
	char version[48];    /* ex. 21.0.2 ou 1.8.0_392 */
	int major;           /* ex. 21, 8 */
	int managed;         /* téléchargé par curseslight (dans ~/.curseslight/java) */
} JavaInstall;

/* Détecte les Java installés (résultat mis en cache ; force=1 pour relancer). */
int java_detect(JavaInstall **out, int force);
/* Version d'un exécutable java donné. 0 si ok. */
int java_probe(const char *path, int *major, char *version, size_t vlen);
/* Choisit le meilleur Java pour une version majeure requise : la même version
 * si possible, sinon la plus petite supérieure. NULL si aucun. */
const JavaInstall *java_best_for(int required_major);
/* Version de Java requise pour une version de Minecraft (estimation). */
int java_required_for_mc(const char *mc_version);
/* Télécharge Eclipse Temurin (JRE) depuis l'API Adoptium dans ~/.curseslight/java.
 * Renvoie 0 et le chemin de l'exécutable java dans out_path. */
int java_download(int major, dl_progress_fn cb, void *ud, char *out_path, size_t outlen, char *err,
		  size_t errlen);

#endif
