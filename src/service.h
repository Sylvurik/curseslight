/* curseslight - gestionnaire de serveurs Minecraft
 * service.h : lancement des serveurs en arrière-plan.
 *
 * Deux modes :
 *  - systemd (services utilisateur) : une unité curseslight-<nom>.service par
 *    serveur, redémarrage automatique, démarrage au boot, sauvegardes
 *    programmées par des timers ;
 *  - direct (repli si systemd --user n'est pas disponible) : le serveur est
 *    lancé détaché par un petit script qui gère le redémarrage automatique.
 */
#ifndef CSL_SERVICE_H
#define CSL_SERVICE_H

#include "server.h"

typedef enum {
	SVC_STOPPED,
	SVC_STARTING,
	SVC_RUNNING,
	SVC_STOPPING,
	SVC_RESTARTING,
	SVC_FAILED
} SvcState;

typedef struct {
	SvcState state;
	int pid;     /* pid du processus java (0 si arrêté) */
	long uptime; /* secondes */
} SvcStatus;

int svc_use_systemd(void);
const char *svc_backend_name(void);
/* 1 si le "linger" systemd est actif, 0 sinon, -1 si inconnu. */
int svc_linger(void);

/* Écrit/actualise les unités systemd (service + timer de sauvegarde). */
int svc_install(const Server *s, char *err, size_t errlen);
int svc_uninstall(const Server *s);

int svc_start(const Server *s, char *err, size_t errlen);
/* wait=0 : rend la main immédiatement (l'arrêt se poursuit en arrière-plan). */
int svc_stop(const Server *s, int wait, char *err, size_t errlen);
int svc_restart(const Server *s, char *err, size_t errlen);
int svc_status(const Server *s, SvcStatus *st);
int svc_is_active(SvcState st); /* démarré, en démarrage ou en redémarrage */

#endif
