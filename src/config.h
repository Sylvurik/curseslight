/* curseslight - gestionnaire de serveurs Minecraft
 * config.h : chemins, configuration globale, fichiers clé=valeur.
 */
#ifndef CSL_CONFIG_H
#define CSL_CONFIG_H

#include "util.h"

typedef struct {
	char home[PATH_MAX];    /* ~/.curseslight (ou $CURSESLIGHT_HOME) */
	char servers[PATH_MAX]; /* ~/.curseslight/servers */
	char backups[PATH_MAX]; /* ~/.curseslight/backups */
	char java[PATH_MAX];    /* ~/.curseslight/java (Java téléchargés) */
	char cache[PATH_MAX];   /* ~/.curseslight/cache */
	char conf[PATH_MAX];    /* ~/.curseslight/curseslight.conf */
	char unitdir[PATH_MAX]; /* ~/.config/systemd/user */
} Paths;

typedef struct {
	char lang[8];            /* auto | fr | en */
	char backend[16];        /* auto | systemd | direct */
	int base_port;           /* premier port de jeu proposé */
	int backup_keep;         /* nombre de sauvegardes conservées par défaut */
	char default_java[PATH_MAX];
	char fw_tcp[512]; /* ports TCP ouverts à la main dans le pare-feu */
	char fw_udp[512];
} GlobalConf;

extern Paths g_paths;
extern GlobalConf g_conf;
/* Vrai si ~/.mcsm (ancien nom) vient d'être migré vers ~/.curseslight. */
extern int g_migrated;

int config_init(void);  /* calcule les chemins, crée les dossiers, charge la conf */
int config_save(void);

/* ---- Fichiers clé=valeur (curseslight.conf, server.properties) ----
 * Les commentaires et l'ordre des lignes sont conservés. */
typedef struct {
	char *key;   /* NULL pour une ligne brute (commentaire, vide) */
	char *value; /* ou la ligne brute */
} KVLine;

typedef struct {
	KVLine *lines;
	int n, cap;
} KV;

void kv_init(KV *kv);
int kv_load(KV *kv, const char *path); /* 0 si ok, -1 si absent (kv vide) */
int kv_save(const KV *kv, const char *path);
const char *kv_get(const KV *kv, const char *key, const char *def);
int kv_get_int(const KV *kv, const char *key, int def);
void kv_set(KV *kv, const char *key, const char *value);
void kv_set_int(KV *kv, const char *key, int value);
void kv_free(KV *kv);

#endif
