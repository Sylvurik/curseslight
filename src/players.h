/* curseslight - gestionnaire de serveurs Minecraft
 * players.h : joueurs connectés, whitelist, opérateurs, bannis.
 */
#ifndef CSL_PLAYERS_H
#define CSL_PLAYERS_H

#include "server.h"

#define MAX_PLAYERS 256

typedef struct {
	int online, max;
	int n;
	char names[MAX_PLAYERS][17];
} PlayerList;

/* Analyse la réponse de la commande "list". 0 si reconnue. */
int players_parse_list(const char *resp, PlayerList *pl);

typedef enum { PF_WHITELIST, PF_OPS, PF_BANNED, PF_BANNED_IPS } PlayerFile;

/* Lit les noms (ou IP) d'un fichier JSON du serveur (*out à libérer). */
int players_read_file(const Server *s, PlayerFile f, char (**out)[48]);

#endif
