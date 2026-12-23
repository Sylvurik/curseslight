/* curseslight - gestionnaire de serveurs Minecraft
 * config.c : chemins, configuration globale, fichiers clé=valeur.
 */
#define _GNU_SOURCE
#include "config.h"

#include <errno.h>
#include <pwd.h>
#include <sys/stat.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

Paths g_paths;
GlobalConf g_conf;
int g_migrated;

static const char *home_dir(void)
{
	const char *h = getenv("HOME");
	if (h && *h)
		return h;
	struct passwd *pw = getpwuid(getuid());
	return pw ? pw->pw_dir : "/tmp";
}

int config_init(void)
{
	const char *h = home_dir();
	const char *mh = getenv("CURSESLIGHT_HOME");
	if (!mh || !*mh)
		mh = getenv("MCSM_HOME"); /* ancien nom de la variable */
	if (mh && *mh) {
		sstrcpy(g_paths.home, sizeof(g_paths.home), mh);
	} else {
		snprintf(g_paths.home, sizeof(g_paths.home), "%s/.curseslight", h);
		/* Migration depuis l'ancien nom (mcsm) : on déplace ~/.mcsm et on
		 * laisse un lien ~/.mcsm -> .curseslight, pour que les services encore
		 * lancés avec les anciens chemins continuent de fonctionner. */
		char old[PATH_MAX];
		snprintf(old, sizeof(old), "%s/.mcsm", h);
		struct stat st;
		if (lstat(g_paths.home, &st) < 0 && lstat(old, &st) == 0 && S_ISDIR(st.st_mode) &&
		    rename(old, g_paths.home) == 0) {
			if (symlink(".curseslight", old) < 0)
				fprintf(stderr, "curseslight: lien %s : %s\n", old, strerror(errno));
			g_migrated = 1;
		}
	}
	snprintf(g_paths.servers, sizeof(g_paths.servers), "%s/servers", g_paths.home);
	snprintf(g_paths.backups, sizeof(g_paths.backups), "%s/backups", g_paths.home);
	snprintf(g_paths.java, sizeof(g_paths.java), "%s/java", g_paths.home);
	snprintf(g_paths.cache, sizeof(g_paths.cache), "%s/cache", g_paths.home);
	snprintf(g_paths.conf, sizeof(g_paths.conf), "%s/curseslight.conf", g_paths.home);
	const char *xdg = getenv("XDG_CONFIG_HOME");
	if (xdg && *xdg)
		snprintf(g_paths.unitdir, sizeof(g_paths.unitdir), "%s/systemd/user", xdg);
	else
		snprintf(g_paths.unitdir, sizeof(g_paths.unitdir), "%s/.config/systemd/user", h);

	const char *dirs[] = {g_paths.home, g_paths.servers, g_paths.backups, g_paths.java, g_paths.cache};
	for (size_t i = 0; i < ARRAY_LEN(dirs); i++)
		if (mkdir_p(dirs[i], 0755) < 0) {
			fprintf(stderr, "curseslight: impossible de créer %s\n", dirs[i]);
			return -1;
		}

	if (!file_exists(g_paths.conf)) {
		char oldconf[PATH_MAX];
		snprintf(oldconf, sizeof(oldconf), "%s/mcsm.conf", g_paths.home);
		if (file_exists(oldconf))
			rename(oldconf, g_paths.conf);
	}
	KV kv;
	kv_init(&kv);
	int existed = kv_load(&kv, g_paths.conf) == 0;
	sstrcpy(g_conf.lang, sizeof(g_conf.lang), kv_get(&kv, "lang", "auto"));
	sstrcpy(g_conf.backend, sizeof(g_conf.backend), kv_get(&kv, "backend", "auto"));
	g_conf.base_port = kv_get_int(&kv, "base_port", 25565);
	g_conf.backup_keep = kv_get_int(&kv, "backup_keep", 5);
	sstrcpy(g_conf.default_java, sizeof(g_conf.default_java), kv_get(&kv, "default_java", ""));
	sstrcpy(g_conf.fw_tcp, sizeof(g_conf.fw_tcp), kv_get(&kv, "firewall_tcp", ""));
	sstrcpy(g_conf.fw_udp, sizeof(g_conf.fw_udp), kv_get(&kv, "firewall_udp", ""));
	kv_free(&kv);
	if (!existed)
		config_save();
	return 0;
}

int config_save(void)
{
	KV kv;
	kv_init(&kv);
	if (kv_load(&kv, g_paths.conf) < 0) {
		kv_set(&kv, NULL, "# Configuration globale de curseslight");
		kv_set(&kv, NULL, "# lang = auto | fr | en ; backend = auto | systemd | direct");
	}
	kv_set(&kv, "lang", g_conf.lang);
	kv_set(&kv, "backend", g_conf.backend);
	kv_set_int(&kv, "base_port", g_conf.base_port);
	kv_set_int(&kv, "backup_keep", g_conf.backup_keep);
	kv_set(&kv, "default_java", g_conf.default_java);
	kv_set(&kv, "firewall_tcp", g_conf.fw_tcp);
	kv_set(&kv, "firewall_udp", g_conf.fw_udp);
	int rc = kv_save(&kv, g_paths.conf);
	kv_free(&kv);
	return rc;
}

/* ------------------------------------------------------------------ */

void kv_init(KV *kv)
{
	memset(kv, 0, sizeof(*kv));
}

static void kv_push(KV *kv, char *key, char *value)
{
	if (kv->n == kv->cap) {
		kv->cap = kv->cap ? kv->cap * 2 : 32;
		kv->lines = xrealloc(kv->lines, sizeof(KVLine) * (size_t)kv->cap);
	}
	kv->lines[kv->n].key = key;
	kv->lines[kv->n].value = value;
	kv->n++;
}

int kv_load(KV *kv, const char *path)
{
	char *data = read_file(path, NULL);
	if (!data)
		return -1;
	char *p = data;
	/* Découpage à la main (strtok sauterait les lignes vides). */
	while (*p) {
		char *nl = strchr(p, '\n');
		if (nl)
			*nl = '\0';
		size_t l = strlen(p);
		if (l && p[l - 1] == '\r')
			p[l - 1] = '\0';
		char *line = p;
		char *t = line;
		while (*t == ' ' || *t == '\t')
			t++;
		char *eq = strchr(t, '=');
		if (*t == '#' || *t == '!' || *t == '\0' || !eq) {
			kv_push(kv, NULL, xstrdup(line));
		} else {
			*eq = '\0';
			char *k = xstrdup(t), *v = xstrdup(eq + 1);
			trim(k);
			trim(v);
			kv_push(kv, k, v);
		}
		if (!nl)
			break;
		p = nl + 1;
	}
	free(data);
	return 0;
}

int kv_save(const KV *kv, const char *path)
{
	size_t cap = 256, n = 0;
	char *buf = xmalloc(cap);
	for (int i = 0; i < kv->n; i++) {
		const KVLine *l = &kv->lines[i];
		size_t need = strlen(l->value) + (l->key ? strlen(l->key) + 1 : 0) + 2;
		while (n + need >= cap) {
			cap *= 2;
			buf = xrealloc(buf, cap);
		}
		if (l->key)
			n += (size_t)sprintf(buf + n, "%s=%s\n", l->key, l->value);
		else
			n += (size_t)sprintf(buf + n, "%s\n", l->value);
	}
	int rc = write_file(path, buf, n, 0644);
	free(buf);
	return rc;
}

const char *kv_get(const KV *kv, const char *key, const char *def)
{
	for (int i = 0; i < kv->n; i++)
		if (kv->lines[i].key && strcmp(kv->lines[i].key, key) == 0)
			return kv->lines[i].value;
	return def;
}

int kv_get_int(const KV *kv, const char *key, int def)
{
	const char *v = kv_get(kv, key, NULL);
	if (!v || !*v)
		return def;
	char *end;
	long r = strtol(v, &end, 10);
	return *end ? def : (int)r;
}

void kv_set(KV *kv, const char *key, const char *value)
{
	if (key) {
		for (int i = 0; i < kv->n; i++)
			if (kv->lines[i].key && strcmp(kv->lines[i].key, key) == 0) {
				free(kv->lines[i].value);
				kv->lines[i].value = xstrdup(value);
				return;
			}
	}
	kv_push(kv, key ? xstrdup(key) : NULL, xstrdup(value));
}

void kv_set_int(KV *kv, const char *key, int value)
{
	char b[32];
	snprintf(b, sizeof(b), "%d", value);
	kv_set(kv, key, b);
}

void kv_free(KV *kv)
{
	for (int i = 0; i < kv->n; i++) {
		free(kv->lines[i].key);
		free(kv->lines[i].value);
	}
	free(kv->lines);
	kv_init(kv);
}
