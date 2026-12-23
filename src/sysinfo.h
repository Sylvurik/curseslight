/* curseslight - gestionnaire de serveurs Minecraft
 * sysinfo.h : informations sur la machine (CPU, RAM, disque, IP...).
 */
#ifndef CSL_SYSINFO_H
#define CSL_SYSINFO_H

typedef struct {
	double cpu_pct; /* 0..100, toute la machine */
	int ncpu;
	long long mem_total_kb, mem_avail_kb;
	long long swap_total_kb, swap_free_kb;
	double load[3];
	long uptime_s;
	long long disk_total, disk_free; /* octets, partition de ~/.curseslight */
	char hostname[64];
	char local_ip[64];
	char os[96];
} SysInfo;

void sysinfo_update(SysInfo *si);

/* IP publique, récupérée en arrière-plan (thread). */
void public_ip_start(void);
/* Renvoie la dernière IP connue ou NULL si pas encore connue. */
const char *public_ip_get(void);

/* Statistiques d'un processus : RAM résidente (Ko) et %CPU depuis l'appel
 * précédent pour ce pid (100 % = un cœur). 0 si ok. */
int proc_stats(int pid, long long *rss_kb, double *cpu_pct);
/* Secondes écoulées depuis le démarrage du processus. */
long proc_uptime(int pid);
/* Premier enfant direct de pid (ou 0). */
int proc_first_child(int pid);

#endif
