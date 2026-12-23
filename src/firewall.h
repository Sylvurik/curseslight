/* curseslight - gestionnaire de serveurs Minecraft
 * firewall.h : pare-feu nftables (table dédiée "inet curseslight").
 *
 * Politique : tout refuser en entrée, sauf la boucle locale, les connexions
 * déjà établies, l'ICMP, le DHCP, SSH et les ports de jeu des serveurs curseslight
 * (plus les ports ajoutés à la main). Les ports RCON restent donc fermés.
 *
 * curseslight tourne en utilisateur normal : il calcule les ports à ouvrir puis
 * relance « sudo curseslight firewall _apply ... ». La partie root écrit
 * /etc/curseslight/firewall.nft, le charge avec nft et installe un service systemd
 * pour le recharger au démarrage. Après chaque application, les anciennes
 * règles sont restaurées automatiquement si l'utilisateur ne confirme pas
 * dans le délai (protection contre une perte d'accès SSH).
 */
#ifndef CSL_FIREWALL_H
#define CSL_FIREWALL_H

#include <stddef.h>

#define FW_MAX_PORTS 128

typedef struct {
	int tcp[FW_MAX_PORTS];
	int ntcp;
	int udp[FW_MAX_PORTS];
	int nudp;
} FwPorts;

/* Une ligne de la liste des ports souhaités, avec son origine (pour l'affichage). */
typedef struct {
	int port;
	int udp;
	char what[64]; /* "SSH", nom du serveur, "manuel"... */
} FwRule;

void fw_add(FwPorts *p, int port, int udp);
int fw_equal(const FwPorts *a, const FwPorts *b);
/* "22,25565" -> ports (ignore les valeurs invalides). */
void fw_parse_list(const char *s, int *out, int *n, int max);
void fw_format_list(const int *v, int n, char *out, size_t len);

/* Ports SSH de la machine (connexion actuelle et sshd_config). */
void fw_ssh_ports(FwPorts *p);
/* Règles souhaitées : SSH + serveurs curseslight + ports manuels. rules peut être
 * NULL ; sinon *rules est alloué (à libérer) et *nrules rempli. */
void fw_desired(FwPorts *p, FwRule **rules, int *nrules);
/* Règles actuellement installées (lues dans /etc/curseslight/firewall.nft).
 * Renvoie 0 si le pare-feu curseslight est configuré, -1 sinon. */
int fw_applied(FwPorts *p);
/* 1 : configuré et à jour ; 0 : configuré mais à mettre à jour ;
 * -1 : pas configuré. */
int fw_state(void);
int fw_nft_available(void);
/* Nom d'un autre pare-feu actif (ufw, firewalld) ou NULL. */
const char *fw_other_firewall(void);
int fw_timeout(void);

/* Lance une commande privilégiée ("_apply", "_confirm", "_rollback",
 * "_disable") via sudo (ou directement si on est root).
 * interactive : le terminal est utilisé (mot de passe sudo). Sinon sudo -n.
 * Renvoie le code de sortie (0 ok, 3 rien à confirmer, autre = échec). */
int fw_priv(const char *sub, const FwPorts *p, int interactive);

/* Point d'entrée de la partie root (curseslight firewall _apply ...). */
int fw_root_main(int argc, char **argv);

/* Texte du fichier de règles nftables (à libérer). */
char *fw_ruleset(const FwPorts *p);

#endif
