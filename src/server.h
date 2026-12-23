/* curseslight - gestionnaire de serveurs Minecraft
 * server.h : configuration d'un serveur Minecraft géré par curseslight.
 */
#ifndef CSL_SERVER_H
#define CSL_SERVER_H

#include "rcon.h"
#include "util.h"

typedef struct {
	char name[33];
	char dir[PATH_MAX];
	char type[16];           /* vanilla | forge | custom */
	char mc_version[48];
	char loader_version[48]; /* version de Forge */
	char launch[PATH_MAX];   /* jar:<fichier> ou args:<fichier> (relatif au dossier) */
	char java[PATH_MAX];
	int memory_mb;
	char jvm_args[512];
	int port;
	int rcon_port;
	char rcon_password[48];
	int autorestart;
	int autostart;
	char backup_schedule[16]; /* off | hourly | daily | weekly */
	int backup_keep;
} Server;

void server_defaults(Server *s, const char *name);
int server_load(const char *name, Server *s);
int server_save(const Server *s);
int server_exists(const char *name);
/* Liste des serveurs triés par nom (*out à libérer). */
int server_list(Server **out);

/* Propose un port de jeu libre (et son port RCON = port + 10000). */
int server_alloc_port(const char *exclude_name);
/* Vrai si le port est utilisé par un autre serveur curseslight. */
int server_port_taken(int port, const char *exclude_name);

/* Écrit eula.txt (eula=true). À n'appeler qu'après accord de l'utilisateur. */
int server_accept_eula(const Server *s);
/* Met à jour server.properties (port, RCON) depuis la configuration curseslight. */
int server_sync_properties(const Server *s);
/* (Re)génère le script de lancement curseslight-start.sh. */
int server_write_start_script(const Server *s);
/* Nom du monde (level-name de server.properties). */
void server_level_name(const Server *s, char *out, size_t len);
/* Chemin du fichier de log principal. */
void server_log_path(const Server *s, char *out, size_t len);
void server_backup_dir(const Server *s, char *out, size_t len);
/* Ouvre une connexion RCON vers le serveur (127.0.0.1). */
int server_rcon(const Server *s, Rcon *r);

#endif
