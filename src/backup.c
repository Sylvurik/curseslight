/* curseslight - gestionnaire de serveurs Minecraft
 * backup.c : sauvegarde et restauration des mondes.
 */
#define _GNU_SOURCE
#include "backup.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "config.h"
#include "i18n.h"
#include "rcon.h"
#include "service.h"

static int safe_level(const char *l)
{
	return *l && !strchr(l, '/') && strcmp(l, ".") && strcmp(l, "..");
}

static int create(const Server *s, const char *tag, int rotate, char *out_path, size_t outlen, char *err,
		  size_t errlen)
{
	char level[256];
	server_level_name(s, level, sizeof(level));
	if (!safe_level(level)) {
		snprintf(err, errlen, _(M_ERR_LEVEL_NAME), level);
		return -1;
	}
	char bdir[PATH_MAX];
	server_backup_dir(s, bdir, sizeof(bdir));
	if (mkdir_p(bdir, 0755) < 0) {
		snprintf(err, errlen, "%s: %s", bdir, strerror(errno));
		return -1;
	}

	/* Éléments à inclure (seulement ceux qui existent). */
	char cand[20][300];
	int nc = 0;
	snprintf(cand[nc++], 300, "%s", level);
	snprintf(cand[nc++], 300, "%s_nether", level);
	snprintf(cand[nc++], 300, "%s_the_end", level);
	const char *files[] = {"server.properties", "ops.json", "whitelist.json", "banned-players.json",
			       "banned-ips.json", "eula.txt", "curseslight.conf", "mcsm.conf", "mods", "config", "defaultconfigs"};
	for (size_t i = 0; i < ARRAY_LEN(files); i++)
		snprintf(cand[nc++], 300, "%s", files[i]);
	const char *argv[32];
	int a = 0;
	char tmp[PATH_MAX], final[PATH_MAX];
	time_t now = time(NULL);
	struct tm tm;
	localtime_r(&now, &tm);
	char ts[32];
	strftime(ts, sizeof(ts), "%Y%m%d-%H%M%S", &tm);
	snprintf(final, sizeof(final), "%s/%s-%s%s%s.tar.gz", bdir, s->name, ts, tag && *tag ? "-" : "",
		 tag ? tag : "");
	snprintf(tmp, sizeof(tmp), "%s.partial", final);
	argv[a++] = "tar";
	argv[a++] = "-czf";
	argv[a++] = tmp;
	argv[a++] = "-C";
	argv[a++] = s->dir;
	int has_world = 0;
	for (int i = 0; i < nc; i++) {
		char p[PATH_MAX];
		snprintf(p, sizeof(p), "%s/%s", s->dir, cand[i]);
		if (file_exists(p) || dir_exists(p)) {
			argv[a++] = cand[i];
			if (i == 0)
				has_world = 1;
		}
	}
	argv[a] = NULL;
	if (!has_world) {
		snprintf(err, errlen, _(M_ERR_NO_WORLD), level);
		return -1;
	}

	/* Serveur en marche : on suspend l'écriture du monde pendant la copie. */
	SvcStatus st;
	svc_status(s, &st);
	Rcon r;
	rcon_init(&r);
	int saved_off = 0;
	if (st.state == SVC_RUNNING || st.state == SVC_STARTING) {
		if (server_rcon(s, &r) != RCON_OK) {
			snprintf(err, errlen, "%s", _(M_ERR_BACKUP_RCON));
			return -1;
		}
		/* save-all flush peut prendre du temps sur un gros monde. */
		rcon_set_timeout(&r, 120000);
		char *resp = NULL;
		rcon_command(&r, "save-off", &resp);
		free(resp);
		resp = NULL;
		saved_off = 1;
		rcon_command(&r, "save-all flush", &resp);
		free(resp);
		sleep(1);
	}
	char *out = NULL;
	int rc = run_cmd(argv, NULL, &out, 1);
	if (saved_off) {
		char *resp = NULL;
		if (!rcon_is_open(&r))
			server_rcon(s, &r);
		rcon_command(&r, "save-on", &resp);
		free(resp);
		rcon_close(&r);
	}
	/* tar renvoie 1 si un fichier a changé pendant la lecture : acceptable. */
	if (rc != 0 && rc != 1) {
		snprintf(err, errlen, "tar (%d): %s", rc, out ? out : "");
		free(out);
		unlink(tmp);
		return -1;
	}
	free(out);
	if (rename(tmp, final) < 0) {
		snprintf(err, errlen, "%s: %s", final, strerror(errno));
		unlink(tmp);
		return -1;
	}
	if (out_path)
		sstrcpy(out_path, outlen, final);
	if (rotate)
		backup_rotate(s);
	return 0;
}

int backup_create(const Server *s, const char *tag, char *out_path, size_t outlen, char *err, size_t errlen)
{
	return create(s, tag, 1, out_path, outlen, err, errlen);
}

static int cmp_backup(const void *a, const void *b)
{
	/* Les noms contiennent la date : tri décroissant = plus récent d'abord. */
	return strcmp(((const BackupInfo *)b)->file, ((const BackupInfo *)a)->file);
}

int backup_list(const Server *s, BackupInfo **out)
{
	*out = NULL;
	char bdir[PATH_MAX];
	server_backup_dir(s, bdir, sizeof(bdir));
	DIR *d = opendir(bdir);
	if (!d)
		return 0;
	int n = 0, cap = 0;
	BackupInfo *v = NULL;
	struct dirent *e;
	char prefix[64];
	snprintf(prefix, sizeof(prefix), "%s-", s->name);
	while ((e = readdir(d))) {
		if (!str_starts(e->d_name, prefix) || !str_ends(e->d_name, ".tar.gz"))
			continue;
		if (n == cap) {
			cap = cap ? cap * 2 : 16;
			v = xrealloc(v, sizeof(BackupInfo) * (size_t)cap);
		}
		BackupInfo *b = &v[n];
		sstrcpy(b->file, sizeof(b->file), e->d_name);
		snprintf(b->path, sizeof(b->path), "%s/%s", bdir, e->d_name);
		struct stat stt;
		if (stat(b->path, &stt) < 0)
			continue;
		b->size = (long long)stt.st_size;
		b->mtime = stt.st_mtime;
		n++;
	}
	closedir(d);
	if (n)
		qsort(v, (size_t)n, sizeof(BackupInfo), cmp_backup);
	*out = v;
	return n;
}

void backup_rotate(const Server *s)
{
	if (s->backup_keep <= 0)
		return;
	BackupInfo *v;
	int n = backup_list(s, &v);
	for (int i = s->backup_keep; i < n; i++)
		unlink(v[i].path);
	free(v);
}

int backup_restore(const Server *s, const char *path, char *err, size_t errlen)
{
	SvcStatus st;
	svc_status(s, &st);
	if (st.state != SVC_STOPPED && st.state != SVC_FAILED) {
		snprintf(err, errlen, "%s", _(M_ERR_MUST_STOP));
		return -1;
	}
	if (!file_exists(path)) {
		snprintf(err, errlen, "%s: %s", path, strerror(ENOENT));
		return -1;
	}
	/* Sauvegarde de sécurité de l'état actuel (sans rotation, pour ne pas
	 * supprimer l'archive qu'on s'apprête à restaurer). */
	char level[256];
	server_level_name(s, level, sizeof(level));
	if (!safe_level(level)) {
		snprintf(err, errlen, _(M_ERR_LEVEL_NAME), level);
		return -1;
	}
	char p[PATH_MAX];
	snprintf(p, sizeof(p), "%s/%s", s->dir, level);
	if (dir_exists(p) && create(s, "pre-restore", 0, NULL, 0, err, errlen) < 0)
		return -1;
	/* Vérifie l'archive avant de toucher au monde actuel. */
	const char *test[] = {"tar", "-tzf", path, NULL};
	if (run_cmd(test, NULL, NULL, 0) != 0) {
		snprintf(err, errlen, _(M_ERR_BAD_ARCHIVE), path);
		return -1;
	}
	const char *suffix[] = {"", "_nether", "_the_end"};
	for (size_t i = 0; i < ARRAY_LEN(suffix); i++) {
		snprintf(p, sizeof(p), "%s/%s%s", s->dir, level, suffix[i]);
		rm_rf(p);
	}
	const char *argv[] = {"tar", "-xzf", path, "-C", s->dir, NULL};
	char *out = NULL;
	int rc = run_cmd(argv, NULL, &out, 1);
	if (rc != 0) {
		snprintf(err, errlen, "tar (%d): %s", rc, out ? out : "");
		free(out);
		return -1;
	}
	free(out);
	/* Archive faite avant le renommage : son mcsm.conf est inutile. */
	snprintf(p, sizeof(p), "%s/mcsm.conf", s->dir);
	unlink(p);
	/* L'archive peut contenir un ancien curseslight.conf : on garde la config actuelle,
	 * mais on recale server.properties sur les ports/RCON actuels. */
	server_save(s);
	server_sync_properties(s);
	return 0;
}
