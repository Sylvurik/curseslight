/* curseslight - gestionnaire de serveurs Minecraft
 * sysinfo.c : informations sur la machine (CPU, RAM, disque, IP...).
 */
#define _GNU_SOURCE
#include "sysinfo.h"

#include <arpa/inet.h>
#include <dirent.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/statvfs.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>

#include "config.h"
#include "download.h"
#include "util.h"

static unsigned long long g_prev_total, g_prev_idle;

static void read_cpu(SysInfo *si)
{
	FILE *f = fopen("/proc/stat", "r");
	if (!f)
		return;
	unsigned long long v[10] = {0};
	int n = fscanf(f, "cpu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu", &v[0], &v[1], &v[2], &v[3],
		       &v[4], &v[5], &v[6], &v[7], &v[8], &v[9]);
	fclose(f);
	if (n < 4)
		return;
	/* guest/guest_nice sont déjà inclus dans user/nice */
	unsigned long long total = 0;
	for (int i = 0; i < 8; i++)
		total += v[i];
	unsigned long long idle = v[3] + v[4];
	if (g_prev_total && total > g_prev_total) {
		unsigned long long dt = total - g_prev_total, di = idle - g_prev_idle;
		si->cpu_pct = 100.0 * (double)(dt - di) / (double)dt;
	}
	g_prev_total = total;
	g_prev_idle = idle;
}

static void read_mem(SysInfo *si)
{
	FILE *f = fopen("/proc/meminfo", "r");
	if (!f)
		return;
	char line[256];
	while (fgets(line, sizeof(line), f)) {
		long long v;
		if (sscanf(line, "MemTotal: %lld", &v) == 1)
			si->mem_total_kb = v;
		else if (sscanf(line, "MemAvailable: %lld", &v) == 1)
			si->mem_avail_kb = v;
		else if (sscanf(line, "SwapTotal: %lld", &v) == 1)
			si->swap_total_kb = v;
		else if (sscanf(line, "SwapFree: %lld", &v) == 1)
			si->swap_free_kb = v;
	}
	fclose(f);
}

static void read_local_ip(SysInfo *si)
{
	struct ifaddrs *ifa = NULL;
	si->local_ip[0] = '\0';
	if (getifaddrs(&ifa) < 0)
		return;
	for (struct ifaddrs *i = ifa; i; i = i->ifa_next) {
		if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET)
			continue;
		if (i->ifa_flags & IFF_LOOPBACK || !(i->ifa_flags & IFF_UP))
			continue;
		/* On ignore les interfaces docker/virtuelles si possible. */
		if (str_starts(i->ifa_name, "docker") || str_starts(i->ifa_name, "br-") ||
		    str_starts(i->ifa_name, "veth") || str_starts(i->ifa_name, "virbr"))
			continue;
		inet_ntop(AF_INET, &((struct sockaddr_in *)i->ifa_addr)->sin_addr, si->local_ip,
			  sizeof(si->local_ip));
		break;
	}
	freeifaddrs(ifa);
}

static void read_os(SysInfo *si)
{
	if (si->os[0])
		return;
	char *d = read_file("/etc/os-release", NULL);
	if (d) {
		char *p = strstr(d, "PRETTY_NAME=");
		if (p) {
			p += 12;
			if (*p == '"')
				p++;
			char *e = strpbrk(p, "\"\n");
			if (e)
				*e = '\0';
			sstrcpy(si->os, sizeof(si->os), p);
		}
		free(d);
	}
	if (!si->os[0]) {
		struct utsname u;
		if (uname(&u) == 0)
			snprintf(si->os, sizeof(si->os), "%s %s", u.sysname, u.release);
	}
}

void sysinfo_update(SysInfo *si)
{
	si->ncpu = (int)sysconf(_SC_NPROCESSORS_ONLN);
	read_cpu(si);
	read_mem(si);
	if (getloadavg(si->load, 3) < 0)
		si->load[0] = si->load[1] = si->load[2] = 0;
	char *u = read_file("/proc/uptime", NULL);
	if (u) {
		si->uptime_s = atol(u);
		free(u);
	}
	struct statvfs vf;
	if (statvfs(g_paths.home, &vf) == 0) {
		si->disk_total = (long long)vf.f_blocks * (long long)vf.f_frsize;
		si->disk_free = (long long)vf.f_bavail * (long long)vf.f_frsize;
	}
	gethostname(si->hostname, sizeof(si->hostname) - 1);
	read_local_ip(si);
	read_os(si);
}

/* ---------------- IP publique ---------------- */

static pthread_mutex_t g_ip_lock = PTHREAD_MUTEX_INITIALIZER;
static char g_public_ip[64];
static int g_ip_started;

static int looks_like_ip(const char *s)
{
	struct in_addr a4;
	struct in6_addr a6;
	return inet_pton(AF_INET, s, &a4) == 1 || inet_pton(AF_INET6, s, &a6) == 1;
}

static void *ip_thread(void *arg)
{
	(void)arg;
	const char *urls[] = {"https://api.ipify.org", "https://ifconfig.me/ip", "http://checkip.dyndns.org/"};
	char res[64] = "?";
	for (size_t i = 0; i < ARRAY_LEN(urls); i++) {
		char *body = NULL;
		if (dl_to_mem(urls[i], &body, NULL, NULL, 0) < 0)
			continue;
		char *p = body;
		/* checkip.dyndns.org : "...Current IP Address: 1.2.3.4</body>..." */
		char *c = strstr(body, "Address:");
		if (c) {
			p = c + 8;
			char *e = strchr(p, '<');
			if (e)
				*e = '\0';
		}
		trim(p);
		if (looks_like_ip(p)) {
			sstrcpy(res, sizeof(res), p);
			free(body);
			break;
		}
		free(body);
	}
	pthread_mutex_lock(&g_ip_lock);
	sstrcpy(g_public_ip, sizeof(g_public_ip), res);
	pthread_mutex_unlock(&g_ip_lock);
	return NULL;
}

void public_ip_start(void)
{
	if (g_ip_started)
		return;
	g_ip_started = 1;
	pthread_t t;
	if (pthread_create(&t, NULL, ip_thread, NULL) == 0)
		pthread_detach(t);
}

const char *public_ip_get(void)
{
	static char copy[64];
	pthread_mutex_lock(&g_ip_lock);
	sstrcpy(copy, sizeof(copy), g_public_ip);
	pthread_mutex_unlock(&g_ip_lock);
	return copy[0] ? copy : NULL;
}

/* ---------------- Processus ---------------- */

typedef struct {
	int pid;
	unsigned long long ticks;
	double t;
} ProcSample;

static ProcSample g_samples[64];

static double now_s(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

/* Lit /proc/pid/stat ; renvoie les champs après le nom du processus. */
static int read_stat_fields(int pid, char *buf, size_t len, char **after)
{
	char path[64];
	snprintf(path, sizeof(path), "/proc/%d/stat", pid);
	FILE *f = fopen(path, "r");
	if (!f)
		return -1;
	size_t n = fread(buf, 1, len - 1, f);
	fclose(f);
	buf[n] = '\0';
	char *p = strrchr(buf, ')');
	if (!p)
		return -1;
	*after = p + 2; /* champ 3 : état */
	return 0;
}

int proc_stats(int pid, long long *rss_kb, double *cpu_pct)
{
	char buf[1024], *p;
	if (pid <= 0 || read_stat_fields(pid, buf, sizeof(buf), &p) < 0)
		return -1;
	/* champs 3.. : state ppid pgrp session tty tpgid flags minflt cminflt majflt cmajflt utime stime */
	unsigned long long ut = 0, st = 0;
	long rss_pages = 0;
	char state;
	int ppid;
	if (sscanf(p, "%c %d %*d %*d %*d %*d %*u %*u %*u %*u %*u %llu %llu %*d %*d %*d %*d %*d %*d %*u %*u %ld",
		   &state, &ppid, &ut, &st, &rss_pages) < 5)
		return -1;
	if (rss_kb)
		*rss_kb = rss_pages * (sysconf(_SC_PAGESIZE) / 1024);
	if (cpu_pct) {
		double t = now_s();
		unsigned long long ticks = ut + st;
		long hz = sysconf(_SC_CLK_TCK);
		ProcSample *s = NULL, *free_slot = NULL, *oldest = &g_samples[0];
		for (size_t i = 0; i < ARRAY_LEN(g_samples); i++) {
			if (g_samples[i].pid == pid) {
				s = &g_samples[i];
				break;
			}
			if (!g_samples[i].pid && !free_slot)
				free_slot = &g_samples[i];
			if (g_samples[i].t < oldest->t)
				oldest = &g_samples[i];
		}
		*cpu_pct = 0;
		if (s && t > s->t && ticks >= s->ticks) {
			*cpu_pct = 100.0 * (double)(ticks - s->ticks) / (double)hz / (t - s->t);
		} else if (!s) {
			s = free_slot ? free_slot : oldest;
		}
		s->pid = pid;
		s->ticks = ticks;
		s->t = t;
	}
	return 0;
}

long proc_uptime(int pid)
{
	char buf[1024], *p;
	if (pid <= 0 || read_stat_fields(pid, buf, sizeof(buf), &p) < 0)
		return -1;
	/* champ 22 : starttime (en ticks depuis le boot) ; p pointe sur le champ 3 */
	char *tok = p;
	for (int i = 3; i < 22 && tok; i++) {
		tok = strchr(tok, ' ');
		if (tok)
			tok++;
	}
	if (!tok)
		return -1;
	unsigned long long start = strtoull(tok, NULL, 10);
	char *u = read_file("/proc/uptime", NULL);
	if (!u)
		return -1;
	double up = atof(u);
	free(u);
	return (long)(up - (double)start / (double)sysconf(_SC_CLK_TCK));
}

int proc_first_child(int pid)
{
	DIR *d = opendir("/proc");
	if (!d)
		return 0;
	struct dirent *e;
	int found = 0;
	while ((e = readdir(d))) {
		int p = atoi(e->d_name);
		if (p <= 0)
			continue;
		char buf[1024], *a;
		if (read_stat_fields(p, buf, sizeof(buf), &a) < 0)
			continue;
		char st;
		int ppid;
		if (sscanf(a, "%c %d", &st, &ppid) == 2 && ppid == pid) {
			found = p;
			break;
		}
	}
	closedir(d);
	return found;
}
