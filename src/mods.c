/* curseslight - gestionnaire de serveurs Minecraft
 * mods.c : mods d'un serveur (dossier mods/), installation depuis Modrinth.
 */
#define _GNU_SOURCE
#include "mods.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../third_party/cJSON.h"
#include "i18n.h"
#include "hash.h"
#include "util.h"
#include "zip.h"

const char *server_loader(const Server *s)
{
	if (!strcmp(s->type, "forge"))
		return "forge";
	if (!strcmp(s->type, "neoforge"))
		return "neoforge";
	if (!strcmp(s->type, "fabric"))
		return "fabric";
	return NULL;
}

void mods_dir(const Server *s, char *out, size_t len)
{
	snprintf(out, len, "%s/mods", s->dir);
}

const char *mod_name(const ModInfo *m)
{
	if (m->title[0])
		return m->title;
	if (m->jar_name[0])
		return m->jar_name;
	return m->file;
}

const char *mod_version(const ModInfo *m)
{
	if (m->version[0])
		return m->version;
	return m->jar_version[0] ? m->jar_version : "?";
}

int mod_client_only(const ModInfo *m)
{
	return !strcmp(m->server_side, "unsupported") || m->jar_client_only;
}

/* ---------------- Métadonnées d'un .jar ---------------- */

/* Valeur d'une clé TOML simple (cle = "valeur") dans la section [[mods]]. */
static void toml_value(const char *toml, const char *key, char *out, size_t len)
{
	const char *mods = strstr(toml, "[[mods]]");
	const char *p = mods ? mods : toml;
	size_t kl = strlen(key);
	while ((p = strstr(p, key))) {
		int start = p == toml || p[-1] == '\n' || p[-1] == ' ' || p[-1] == '\t';
		const char *q = p + kl;
		while (*q == ' ' || *q == '\t')
			q++;
		if (start && *q == '=') {
			q++;
			while (*q == ' ' || *q == '\t')
				q++;
			char quote = *q;
			if (quote == '"' || quote == '\'') {
				q++;
				const char *e = strchr(q, quote);
				if (e) {
					size_t l = (size_t)(e - q) < len - 1 ? (size_t)(e - q) : len - 1;
					memcpy(out, q, l);
					out[l] = '\0';
					return;
				}
			}
		}
		p += kl;
	}
}

void mod_read_jar_meta(const char *path, ModInfo *m)
{
	Zip z;
	if (zip_open(&z, path) < 0)
		return;
	int i = zip_find(&z, "fabric.mod.json");
	if (i >= 0) {
		char *d = zip_read(&z, i, NULL);
		cJSON *j = d ? cJSON_Parse(d) : NULL;
		free(d);
		const cJSON *n = cJSON_GetObjectItemCaseSensitive(j, "name");
		const cJSON *v = cJSON_GetObjectItemCaseSensitive(j, "version");
		const cJSON *env = cJSON_GetObjectItemCaseSensitive(j, "environment");
		if (cJSON_IsString(n))
			sstrcpy(m->jar_name, sizeof(m->jar_name), n->valuestring);
		if (cJSON_IsString(v))
			sstrcpy(m->jar_version, sizeof(m->jar_version), v->valuestring);
		m->jar_client_only = cJSON_IsString(env) && !strcmp(env->valuestring, "client");
		cJSON_Delete(j);
	} else {
		i = zip_find(&z, "META-INF/neoforge.mods.toml");
		if (i < 0)
			i = zip_find(&z, "META-INF/mods.toml");
		if (i >= 0) {
			char *d = zip_read(&z, i, NULL);
			if (d) {
				toml_value(d, "displayName", m->jar_name, sizeof(m->jar_name));
				toml_value(d, "version", m->jar_version, sizeof(m->jar_version));
				free(d);
			}
			/* ${file.jarVersion} : version dans le manifeste du jar */
			if (strstr(m->jar_version, "${")) {
				m->jar_version[0] = '\0';
				int mf = zip_find(&z, "META-INF/MANIFEST.MF");
				char *d2 = mf >= 0 ? zip_read(&z, mf, NULL) : NULL;
				char *iv = d2 ? strstr(d2, "Implementation-Version:") : NULL;
				if (iv) {
					iv += 23;
					while (*iv == ' ')
						iv++;
					char *e = strpbrk(iv, "\r\n");
					if (e)
						*e = '\0';
					sstrcpy(m->jar_version, sizeof(m->jar_version), iv);
				}
				free(d2);
			}
		}
	}
	zip_close(&z);
}

/* ---------------- Cache .curseslight-mods.json ---------------- */

static void cache_path(const Server *s, char *out, size_t len)
{
	snprintf(out, len, "%s/.curseslight-mods.json", s->dir);
}

/* Nom sans le suffixe .disabled (clé du cache : le renommage garde la date). */
static void base_name(const char *file, char *out, size_t len)
{
	sstrcpy(out, len, file);
	size_t l = strlen(out);
	if (l > 9 && !strcmp(out + l - 9, ".disabled"))
		out[l - 9] = '\0';
}

#define CSTR(o, k, field) sstrcpy(field, sizeof(field), cJSON_IsString(cJSON_GetObjectItemCaseSensitive(o, k)) ? cJSON_GetObjectItemCaseSensitive(o, k)->valuestring : "")

static int from_cache(const cJSON *cache, ModInfo *m, int *checked)
{
	char key[256];
	base_name(m->file, key, sizeof(key));
	const cJSON *o = cJSON_GetObjectItemCaseSensitive(cache, key);
	if (!cJSON_IsObject(o))
		return -1;
	const cJSON *sz = cJSON_GetObjectItemCaseSensitive(o, "size"), *mt = cJSON_GetObjectItemCaseSensitive(o, "mtime");
	if (!cJSON_IsNumber(sz) || !cJSON_IsNumber(mt) || (long long)sz->valuedouble != m->size ||
	    (long)mt->valuedouble != m->mtime)
		return -1;
	CSTR(o, "sha1", m->sha1);
	CSTR(o, "project_id", m->project_id);
	CSTR(o, "version_id", m->version_id);
	CSTR(o, "title", m->title);
	CSTR(o, "version", m->version);
	CSTR(o, "url", m->url);
	CSTR(o, "client_side", m->client_side);
	CSTR(o, "server_side", m->server_side);
	CSTR(o, "jar_name", m->jar_name);
	CSTR(o, "jar_version", m->jar_version);
	m->jar_client_only = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "jar_client_only"));
	*checked = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "checked"));
	return m->sha1[0] ? 0 : -1;
}

static void save_cache(const Server *s, const ModInfo *v, const int *checked, int n)
{
	cJSON *root = cJSON_CreateObject();
	for (int i = 0; i < n; i++) {
		char key[256];
		base_name(v[i].file, key, sizeof(key));
		cJSON *o = cJSON_AddObjectToObject(root, key);
		cJSON_AddNumberToObject(o, "size", (double)v[i].size);
		cJSON_AddNumberToObject(o, "mtime", (double)v[i].mtime);
		cJSON_AddStringToObject(o, "sha1", v[i].sha1);
		cJSON_AddBoolToObject(o, "checked", checked[i]);
		cJSON_AddStringToObject(o, "project_id", v[i].project_id);
		cJSON_AddStringToObject(o, "version_id", v[i].version_id);
		cJSON_AddStringToObject(o, "title", v[i].title);
		cJSON_AddStringToObject(o, "version", v[i].version);
		cJSON_AddStringToObject(o, "url", v[i].url);
		cJSON_AddStringToObject(o, "client_side", v[i].client_side);
		cJSON_AddStringToObject(o, "server_side", v[i].server_side);
		cJSON_AddStringToObject(o, "jar_name", v[i].jar_name);
		cJSON_AddStringToObject(o, "jar_version", v[i].jar_version);
		cJSON_AddBoolToObject(o, "jar_client_only", v[i].jar_client_only);
	}
	char *txt = cJSON_Print(root);
	cJSON_Delete(root);
	char p[PATH_MAX];
	cache_path(s, p, sizeof(p));
	write_file(p, txt, strlen(txt), 0644);
	free(txt);
}

static int cmp_mod(const void *a, const void *b)
{
	return strcasecmp(mod_name(a), mod_name(b));
}

int mods_scan(const Server *s, int online, ModInfo **out, int *n, char *err, size_t errlen)
{
	*out = NULL;
	*n = 0;
	if (err && errlen)
		err[0] = '\0';
	char dir[PATH_MAX];
	mods_dir(s, dir, sizeof(dir));
	DIR *d = opendir(dir);
	if (!d)
		return 0;
	int cap = 32, cnt = 0;
	ModInfo *v = xcalloc((size_t)cap, sizeof(ModInfo));
	struct dirent *e;
	while ((e = readdir(d))) {
		int en = str_ends(e->d_name, ".jar");
		int dis = str_ends(e->d_name, ".jar.disabled");
		if (!en && !dis)
			continue;
		char p[PATH_MAX];
		snprintf(p, sizeof(p), "%s/%s", dir, e->d_name);
		struct stat st;
		if (stat(p, &st) < 0 || !S_ISREG(st.st_mode))
			continue;
		if (cnt == cap) {
			cap *= 2;
			v = xrealloc(v, sizeof(ModInfo) * (size_t)cap);
		}
		ModInfo *m = &v[cnt++];
		memset(m, 0, sizeof(*m));
		sstrcpy(m->file, sizeof(m->file), e->d_name);
		m->enabled = en;
		m->size = (long long)st.st_size;
		m->mtime = (long)st.st_mtime;
	}
	closedir(d);

	char cp[PATH_MAX], oldcp[PATH_MAX];
	cache_path(s, cp, sizeof(cp));
	snprintf(oldcp, sizeof(oldcp), "%s/.mcsm-mods.json", s->dir);
	if (!file_exists(cp) && file_exists(oldcp))
		rename(oldcp, cp); /* migration depuis mcsm */
	char *cdata = read_file(cp, NULL);
	cJSON *cache = cdata ? cJSON_Parse(cdata) : NULL;
	free(cdata);
	int *checked = xcalloc((size_t)(cnt ? cnt : 1), sizeof(int));
	for (int i = 0; i < cnt; i++) {
		if (from_cache(cache, &v[i], &checked[i]) == 0)
			continue;
		char p[PATH_MAX];
		snprintf(p, sizeof(p), "%s/%s", dir, v[i].file);
		sha1_file(p, v[i].sha1);
		mod_read_jar_meta(p, &v[i]);
		checked[i] = 0;
	}
	cJSON_Delete(cache);

	/* Identification sur Modrinth des fichiers pas encore vérifiés. */
	if (online) {
		char(*hs)[41] = xcalloc((size_t)(cnt ? cnt : 1), 41);
		int *idx = xcalloc((size_t)(cnt ? cnt : 1), sizeof(int));
		int nh = 0;
		for (int i = 0; i < cnt; i++)
			if (!checked[i] && v[i].sha1[0]) {
				sstrcpy(hs[nh], 41, v[i].sha1);
				idx[nh++] = i;
			}
		MrVersion *found = NULL;
		if (nh && mr_from_hashes(hs, nh, &found, err, errlen) == 0) {
			char(*pids)[16] = xcalloc((size_t)nh, 16);
			int np = 0;
			for (int k = 0; k < nh; k++) {
				ModInfo *m = &v[idx[k]];
				checked[idx[k]] = 1;
				if (!found[k].id[0])
					continue;
				sstrcpy(m->project_id, sizeof(m->project_id), found[k].project_id);
				sstrcpy(m->version_id, sizeof(m->version_id), found[k].id);
				sstrcpy(m->version, sizeof(m->version), found[k].version_number);
				/* URL gardée seulement si c'est bien ce fichier (fichier principal). */
				if (!strcasecmp(found[k].sha1, m->sha1))
					sstrcpy(m->url, sizeof(m->url), found[k].url);
				sstrcpy(pids[np++], 16, found[k].project_id);
			}
			MrProject *pr = NULL;
			int npr = 0;
			if (np && mr_projects(pids, np, &pr, &npr, err, errlen) == 0) {
				for (int i = 0; i < cnt; i++)
					for (int k = 0; k < npr; k++)
						if (v[i].project_id[0] && !strcmp(v[i].project_id, pr[k].id)) {
							sstrcpy(v[i].title, sizeof(v[i].title), pr[k].title);
							sstrcpy(v[i].client_side, sizeof(v[i].client_side), pr[k].client_side);
							sstrcpy(v[i].server_side, sizeof(v[i].server_side), pr[k].server_side);
						}
			}
			free(pr);
			free(pids);
		}
		free(found);
		free(hs);
		free(idx);
	}
	save_cache(s, v, checked, cnt);
	free(checked);
	if (cnt)
		qsort(v, (size_t)cnt, sizeof(ModInfo), cmp_mod);
	*out = v;
	*n = cnt;
	return 0;
}

/* ---------------- Actions ---------------- */

int mods_toggle(const Server *s, const ModInfo *m, char *err, size_t errlen)
{
	char dir[PATH_MAX], from[PATH_MAX], to[PATH_MAX];
	mods_dir(s, dir, sizeof(dir));
	snprintf(from, sizeof(from), "%s/%s", dir, m->file);
	if (m->enabled) {
		snprintf(to, sizeof(to), "%s.disabled", from);
	} else {
		char b[256];
		base_name(m->file, b, sizeof(b));
		snprintf(to, sizeof(to), "%s/%s", dir, b);
	}
	if (rename(from, to) < 0) {
		snprintf(err, errlen, "%s: %s", m->file, strerror(errno));
		return -1;
	}
	return 0;
}

int mods_remove(const Server *s, const ModInfo *m, char *err, size_t errlen)
{
	char dir[PATH_MAX], p[PATH_MAX];
	mods_dir(s, dir, sizeof(dir));
	snprintf(p, sizeof(p), "%s/%s", dir, m->file);
	if (unlink(p) < 0) {
		snprintf(err, errlen, "%s: %s", m->file, strerror(errno));
		return -1;
	}
	return 0;
}

static int plan_has(const ModPlan *plan, int n, const char *pid)
{
	for (int i = 0; i < n; i++)
		if (!strcmp(plan[i].v.project_id, pid))
			return 1;
	return 0;
}

int mods_plan(const Server *s, const char *project, const ModInfo *inst, int ninst, ModPlan **out, int *n,
	      char *err, size_t errlen)
{
	*out = NULL;
	*n = 0;
	const char *loader = server_loader(s);
	if (!loader) {
		snprintf(err, errlen, "%s", _(M_MOD_NO_LOADER));
		return -1;
	}
	int cap = 8, cnt = 0;
	ModPlan *plan = xcalloc((size_t)cap, sizeof(ModPlan));
	/* File d'attente : identifiants de projet (ou de version pour les
	 * dépendances qui en imposent une). */
	char queue[128][16];
	int qver[128], qh = 0, qt = 0;
	sstrcpy(queue[qt], 16, project);
	qver[qt++] = 0;
	int rc = 0;
	while (qh < qt) {
		char *id = queue[qh];
		int is_version = qver[qh];
		int first = qh == 0;
		qh++;
		ModPlan pl;
		memset(&pl, 0, sizeof(pl));
		if (is_version ? mr_version(id, &pl.v, err, errlen) < 0
			       : mr_best_version(id, loader, s->mc_version, &pl.v, err, errlen) < 0) {
			if (first) {
				rc = -1;
				break;
			}
			continue; /* dépendance introuvable pour cette version : on l'ignore */
		}
		if (plan_has(plan, cnt, pl.v.project_id))
			continue;
		int installed = 0;
		for (int i = 0; i < ninst; i++)
			if (!strcmp(inst[i].project_id, pl.v.project_id))
				installed = 1;
		if (installed && !first)
			continue;
		if (mr_project(pl.v.project_id, &pl.p, err, errlen) < 0) {
			if (first) {
				rc = -1;
				break;
			}
			continue;
		}
		if (!strcmp(pl.p.server_side, "unsupported")) {
			if (first) {
				snprintf(err, errlen, _(M_MOD_CLIENT_ONLY), pl.p.title);
				rc = -1;
				break;
			}
			continue; /* dépendance purement client : inutile sur le serveur */
		}
		pl.is_dep = !first;
		if (cnt == cap) {
			cap *= 2;
			plan = xrealloc(plan, sizeof(ModPlan) * (size_t)cap);
		}
		plan[cnt++] = pl;
		for (int k = 0; k < pl.v.ndeps && qt < 128; k++) {
			const MrDep *dp = &pl.v.deps[k];
			if (strcmp(dp->type, "required"))
				continue;
			if (dp->version_id[0]) {
				sstrcpy(queue[qt], 16, dp->version_id);
				qver[qt++] = 1;
			} else {
				sstrcpy(queue[qt], 16, dp->project_id);
				qver[qt++] = 0;
			}
		}
	}
	if (rc < 0) {
		free(plan);
		return -1;
	}
	*out = plan;
	*n = cnt;
	return 0;
}

static int download_version(const Server *s, const MrVersion *v, const char *label, dl_progress_fn cb, char *err,
			    size_t errlen)
{
	if (!v->url[0] || !v->filename[0] || strchr(v->filename, '/')) {
		snprintf(err, errlen, "%s : %s", label, _(M_ERR_BAD_JSON));
		return -1;
	}
	char dir[PATH_MAX], dest[PATH_MAX];
	mods_dir(s, dir, sizeof(dir));
	mkdir_p(dir, 0755);
	snprintf(dest, sizeof(dest), "%s/%s", dir, v->filename);
	if (dl_to_file(v->url, dest, cb, (void *)label, err, errlen) < 0)
		return -1;
	if (v->sha1[0]) {
		char h[41];
		if (sha1_file(dest, h) < 0 || strcasecmp(h, v->sha1)) {
			unlink(dest);
			snprintf(err, errlen, "%s : %s", v->filename, _(M_ERR_SHA1));
			return -1;
		}
	}
	return 0;
}

int mods_install(const Server *s, const ModPlan *plan, int n, dl_progress_fn cb, char *err, size_t errlen)
{
	for (int i = 0; i < n; i++)
		if (download_version(s, &plan[i].v, plan[i].p.title, cb, err, errlen) < 0)
			return -1;
	return 0;
}

int mods_add(const Server *s, const char *src, dl_progress_fn cb, char *err, size_t errlen)
{
	char dir[PATH_MAX], dest[PATH_MAX], name[256];
	mods_dir(s, dir, sizeof(dir));
	mkdir_p(dir, 0755);
	int url = str_starts(src, "http://") || str_starts(src, "https://");
	char path[PATH_MAX];
	if (!url && src[0] == '~')
		snprintf(path, sizeof(path), "%s%s", getenv("HOME") ? getenv("HOME") : "", src + 1);
	else
		sstrcpy(path, sizeof(path), src);
	/* Nom du fichier : dernier élément, sans paramètres d'URL. */
	const char *b = strrchr(path, '/');
	sstrcpy(name, sizeof(name), b ? b + 1 : path);
	char *q = strpbrk(name, "?#");
	if (q)
		*q = '\0';
	if (!str_ends(name, ".jar") || !zip_safe_path(name)) {
		snprintf(err, errlen, "%s", _(M_ERR_JAR));
		return -1;
	}
	snprintf(dest, sizeof(dest), "%s/%s", dir, name);
	if (url) {
		if (dl_to_file(path, dest, cb, name, err, errlen) < 0)
			return -1;
	} else if (copy_file(path, dest, 0644) < 0) {
		snprintf(err, errlen, "%s: %s", path, strerror(errno));
		return -1;
	}
	/* Refuser les mods déclarés « client uniquement ». */
	ModInfo m;
	memset(&m, 0, sizeof(m));
	Zip z;
	if (zip_open(&z, dest) < 0) {
		unlink(dest);
		snprintf(err, errlen, "%s : %s", name, _(M_ERR_JAR));
		return -1;
	}
	zip_close(&z);
	mod_read_jar_meta(dest, &m);
	if (m.jar_client_only) {
		unlink(dest);
		snprintf(err, errlen, _(M_MOD_CLIENT_ONLY), m.jar_name[0] ? m.jar_name : name);
		return -1;
	}
	return 0;
}

int mods_updates(const Server *s, const ModInfo *m, int n, MrVersion **up, int *count, char *err, size_t errlen)
{
	*up = xcalloc((size_t)(n ? n : 1), sizeof(MrVersion));
	*count = 0;
	const char *loader = server_loader(s);
	if (!loader)
		return 0;
	char(*hs)[41] = xcalloc((size_t)(n ? n : 1), 41);
	int *idx = xcalloc((size_t)(n ? n : 1), sizeof(int));
	int nh = 0;
	for (int i = 0; i < n; i++)
		if (m[i].enabled && m[i].project_id[0]) {
			sstrcpy(hs[nh], 41, m[i].sha1);
			idx[nh++] = i;
		}
	MrVersion *res = NULL;
	int rc = 0;
	if (nh && mr_updates(hs, nh, loader, s->mc_version, &res, err, errlen) < 0)
		rc = -1;
	for (int k = 0; rc == 0 && k < nh; k++) {
		const ModInfo *mi = &m[idx[k]];
		if (res[k].id[0] && strcmp(res[k].id, mi->version_id) && strcasecmp(res[k].sha1, mi->sha1)) {
			(*up)[idx[k]] = res[k];
			(*count)++;
		}
	}
	free(res);
	free(hs);
	free(idx);
	return rc;
}

int mods_update_one(const Server *s, const ModInfo *m, const MrVersion *v, dl_progress_fn cb, char *err,
		    size_t errlen)
{
	if (download_version(s, v, mod_name(m), cb, err, errlen) < 0)
		return -1;
	if (strcmp(v->filename, m->file)) {
		char dir[PATH_MAX], p[PATH_MAX];
		mods_dir(s, dir, sizeof(dir));
		snprintf(p, sizeof(p), "%s/%s", dir, m->file);
		unlink(p);
	}
	return 0;
}
