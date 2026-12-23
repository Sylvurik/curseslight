/* curseslight - gestionnaire de serveurs Minecraft
 * backup.h : sauvegarde et restauration des mondes.
 */
#ifndef CSL_BACKUP_H
#define CSL_BACKUP_H

#include "server.h"

typedef struct {
	char file[256]; /* nom du fichier (dans ~/.curseslight/backups/<serveur>/) */
	char path[PATH_MAX];
	long long size;
	time_t mtime;
} BackupInfo;

/* Crée une sauvegarde (monde + fichiers de configuration). Si le serveur
 * tourne, utilise RCON (save-off / save-all flush / save-on) pour obtenir une
 * copie cohérente. tag peut être NULL. Applique ensuite la rotation. */
int backup_create(const Server *s, const char *tag, char *out_path, size_t outlen, char *err, size_t errlen);
/* Liste des sauvegardes, la plus récente en premier (*out à libérer). */
int backup_list(const Server *s, BackupInfo **out);
/* Restaure une sauvegarde (serveur arrêté). Une sauvegarde de l'état actuel
 * est faite avant. */
int backup_restore(const Server *s, const char *path, char *err, size_t errlen);
/* Supprime les sauvegardes au-delà de s->backup_keep. */
void backup_rotate(const Server *s);

#endif
