/* curseslight - gestionnaire de serveurs Minecraft
 * rcon.h : client du protocole RCON de Minecraft.
 */
#ifndef CSL_RCON_H
#define CSL_RCON_H

typedef struct {
	int fd;
	int next_id;
} Rcon;

enum { RCON_OK = 0, RCON_ECONN = -1, RCON_EAUTH = -2, RCON_EIO = -3 };

void rcon_init(Rcon *r);
int rcon_is_open(const Rcon *r);
/* Connexion + authentification. timeout_ms s'applique aussi aux lectures. */
int rcon_connect(Rcon *r, const char *host, int port, const char *password, int timeout_ms);
/* Envoie une commande ; *resp reçoit la réponse complète (codes couleur §
 * retirés), à libérer. En cas d'erreur d'E/S, la connexion est fermée. */
int rcon_command(Rcon *r, const char *cmd, char **resp);
void rcon_close(Rcon *r);
/* Change le délai d'attente des lectures (commandes lentes, ex. save-all). */
void rcon_set_timeout(Rcon *r, int timeout_ms);

/* Retire les codes de mise en forme Minecraft (§x) d'une chaîne, sur place. */
void strip_mc_colors(char *s);

#endif
