/* curseslight - gestionnaire de serveurs Minecraft
 * sources.c : versions et téléchargement des serveurs Vanilla (Mojang) et Forge.
 */
#define _GNU_SOURCE
#include "sources.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../third_party/cJSON.h"
#include "java.h"
#include "hash.h"
#include "config.h"
#include "i18n.h"
#include "util.h"

#define MOJANG_MANIFEST "https://piston-meta.mojang.com/mc/game/version_manifest_v2.json"
#define FORGE_PROMOS "https://files.minecraftforge.net/net/minecraftforge/forge/promotions_slim.json"
#define FORGE_MAVEN "https://maven.minecraftforge.net/net/minecraftforge/forge"
#define NEOFORGE_VERSIONS "https://maven.neoforged.net/api/maven/versions/releases/net/neoforged/neoforge"
#define NEOFORGE_MAVEN "https://maven.neoforged.net/releases/net/neoforged/neoforge"
#define FABRIC_META "https://meta.fabricmc.net/v2/versions"

/* Télécharge une URL JSON, avec repli sur une copie en cache. */
static char *fetch_cached(const char *url, const char *cache_name, char *err, size_t errlen)
{
	char cpath[PATH_MAX];
	snprintf(cpath, sizeof(cpath), "%s/%s", g_paths.cache, cache_name);
	char *body = NULL;
	size_t len = 0;
	if (dl_to_mem(url, &body, &len, err, errlen) == 0) {
		write_file(cpath, body, len, 0644);
		return body;
	}
	return read_file(cpath, NULL); /* peut être NULL : err est rempli */
}

int version_cmp(const char *a, const char *b)
{
	while (*a && *b) {
		if (isdigit((unsigned char)*a) && isdigit((unsigned char)*b)) {
			long x = strtol(a, (char **)&a, 10);
			long y = strtol(b, (char **)&b, 10);
			if (x != y)
				return x < y ? -1 : 1;
		} else {
			if (*a != *b)
				return (unsigned char)*a < (unsigned char)*b ? -1 : 1;
			a++;
			b++;
		}
	}
	return *a ? 1 : (*b ? -1 : 0);
}

int mojang_versions(McVersion **out, int *count, char *err, size_t errlen)
{
	*out = NULL;
	*count = 0;
	char *body = fetch_cached(MOJANG_MANIFEST, "version_manifest_v2.json", err, errlen);
	if (!body)
		return -1;
	cJSON *root = cJSON_Parse(body);
	free(body);
	cJSON *vers = root ? cJSON_GetObjectItemCaseSensitive(root, "versions") : NULL;
	if (!cJSON_IsArray(vers)) {
		snprintf(err, errlen, "version_manifest_v2.json: %s", _(M_ERR_BAD_JSON));
		cJSON_Delete(root);
		return -1;
	}
	int n = cJSON_GetArraySize(vers);
	McVersion *v = xcalloc((size_t)(n ? n : 1), sizeof(McVersion));
	int k = 0;
	cJSON *it;
	cJSON_ArrayForEach(it, vers)
	{
		cJSON *id = cJSON_GetObjectItemCaseSensitive(it, "id");
		cJSON *type = cJSON_GetObjectItemCaseSensitive(it, "type");
		cJSON *url = cJSON_GetObjectItemCaseSensitive(it, "url");
		if (!cJSON_IsString(id) || !cJSON_IsString(url))
			continue;
		sstrcpy(v[k].id, sizeof(v[k].id), id->valuestring);
		sstrcpy(v[k].type, sizeof(v[k].type), cJSON_IsString(type) ? type->valuestring : "");
		sstrcpy(v[k].url, sizeof(v[k].url), url->valuestring);
		k++;
	}
	cJSON_Delete(root);
	*out = v;
	*count = k;
	return 0;
}

int mojang_server_info(const McVersion *v, char *jar_url, size_t ulen, char *sha1, size_t slen, int *java_major,
		       char *err, size_t errlen)
{
	char cname[96];
	snprintf(cname, sizeof(cname), "version-%s.json", v->id);
	char *body = fetch_cached(v->url, cname, err, errlen);
	if (!body)
		return -1;
	cJSON *root = cJSON_Parse(body);
	free(body);
	int rc = -1;
	cJSON *server = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(root, "downloads"), "server");
	cJSON *url = cJSON_GetObjectItemCaseSensitive(server, "url");
	cJSON *sh = cJSON_GetObjectItemCaseSensitive(server, "sha1");
	if (cJSON_IsString(url)) {
		sstrcpy(jar_url, ulen, url->valuestring);
		sstrcpy(sha1, slen, cJSON_IsString(sh) ? sh->valuestring : "");
		cJSON *jm = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(root, "javaVersion"),
							     "majorVersion");
		*java_major = cJSON_IsNumber(jm) ? jm->valueint : 8;
		rc = 0;
	} else {
		snprintf(err, errlen, _(M_ERR_NO_SERVER_JAR), v->id);
	}
	cJSON_Delete(root);
	return rc;
}

int verify_sha1(const char *path, const char *sha1)
{
	if (!sha1 || !*sha1)
		return 0;
	char h[41];
	if (sha1_file(path, h) < 0)
		return -1;
	return strcasecmp(h, sha1) == 0 ? 0 : -1;
}

/* ---------------- Forge ---------------- */

static int cmp_forge(const void *a, const void *b)
{
	const ForgeVersion *x = a, *y = b;
	int c = version_cmp(y->mc, x->mc);
	if (c)
		return c;
	return y->recommended - x->recommended;
}

int forge_versions(ForgeVersion **out, int *count, char *err, size_t errlen)
{
	*out = NULL;
	*count = 0;
	char *body = fetch_cached(FORGE_PROMOS, "forge_promotions_slim.json", err, errlen);
	if (!body)
		return -1;
	cJSON *root = cJSON_Parse(body);
	free(body);
	cJSON *promos = cJSON_GetObjectItemCaseSensitive(root, "promos");
	if (!cJSON_IsObject(promos)) {
		snprintf(err, errlen, "promotions_slim.json: %s", _(M_ERR_BAD_JSON));
		cJSON_Delete(root);
		return -1;
	}
	int n = cJSON_GetArraySize(promos);
	ForgeVersion *v = xcalloc((size_t)(n ? n : 1), sizeof(ForgeVersion));
	int k = 0;
	cJSON *it;
	cJSON_ArrayForEach(it, promos)
	{
		if (!cJSON_IsString(it) || !it->string)
			continue;
		const char *key = it->string; /* "1.20.1-recommended" */
		const char *dash = strrchr(key, '-');
		if (!dash)
			continue;
		int rec = strcmp(dash + 1, "recommended") == 0;
		if (!rec && strcmp(dash + 1, "latest") != 0)
			continue;
		char mc[32];
		size_t l = (size_t)(dash - key);
		if (l >= sizeof(mc))
			continue;
		memcpy(mc, key, l);
		mc[l] = '\0';
		/* Les très vieilles versions (avant 1.8) ont des URL irrégulières. */
		if (version_cmp(mc, "1.8") < 0)
			continue;
		/* Pas de doublon si "latest" == "recommended". */
		int dup = 0;
		for (int i = 0; i < k; i++)
			if (!strcmp(v[i].mc, mc) && !strcmp(v[i].forge, it->valuestring)) {
				if (rec)
					v[i].recommended = 1;
				dup = 1;
			}
		if (dup)
			continue;
		sstrcpy(v[k].mc, sizeof(v[k].mc), mc);
		sstrcpy(v[k].forge, sizeof(v[k].forge), it->valuestring);
		v[k].recommended = rec;
		k++;
	}
	cJSON_Delete(root);
	qsort(v, (size_t)k, sizeof(ForgeVersion), cmp_forge);
	*out = v;
	*count = k;
	return 0;
}

int forge_download_installer(const char *mc, const char *forge, const char *dest, dl_progress_fn cb, void *ud,
			     char *err, size_t errlen)
{
	char url[512];
	/* Format courant : 1.20.1-47.3.0 ; ancien format : 1.8.9-11.15.1.2318-1.8.9 */
	snprintf(url, sizeof(url), "%s/%s-%s/forge-%s-%s-installer.jar", FORGE_MAVEN, mc, forge, mc, forge);
	if (dl_to_file(url, dest, cb, ud, err, errlen) == 0)
		return 0;
	/* On garde l'erreur de l'URL principale, plus parlante. */
	char first[1024];
	sstrcpy(first, sizeof(first), err);
	snprintf(url, sizeof(url), "%s/%s-%s-%s/forge-%s-%s-%s-installer.jar", FORGE_MAVEN, mc, forge, mc, mc, forge,
		 mc);
	if (dl_to_file(url, dest, cb, ud, NULL, 0) == 0)
		return 0;
	sstrcpy(err, errlen, first);
	return -1;
}

int installer_detect_launch(const char *dir, const char *maven_dir, char *launch, size_t len)
{
	char p[PATH_MAX];
	/* Forge/NeoForge 1.17+ : arguments dans un fichier. */
	snprintf(p, sizeof(p), "%s/libraries/%s/unix_args.txt", dir, maven_dir);
	if (file_exists(p)) {
		snprintf(launch, len, "args:libraries/%s/unix_args.txt", maven_dir);
		return 0;
	}
	/* Sinon, on cherche dans run.sh une référence à unix_args.txt. */
	snprintf(p, sizeof(p), "%s/run.sh", dir);
	char *run = read_file(p, NULL);
	if (run) {
		char *u = strstr(run, "unix_args.txt");
		if (u) {
			char *s = u;
			while (s > run && s[-1] != '@' && s[-1] != ' ' && s[-1] != '\n')
				s--;
			u[13] = '\0';
			snprintf(launch, len, "args:%s", s);
			free(run);
			return 0;
		}
		free(run);
	}
	/* Forge <= 1.16 : un jar forge-*.jar (pas l'installeur). */
	DIR *d = opendir(dir);
	if (!d)
		return -1;
	struct dirent *e;
	char best[256] = "";
	while ((e = readdir(d))) {
		if ((str_starts(e->d_name, "forge-") || str_starts(e->d_name, "neoforge-")) &&
		    str_ends(e->d_name, ".jar") && !strstr(e->d_name, "installer")) {
			/* préfère celui qui n'est pas "-universal" si les deux existent */
			if (!best[0] || strstr(best, "universal"))
				sstrcpy(best, sizeof(best), e->d_name);
		}
	}
	closedir(d);
	if (!best[0])
		return -1;
	snprintf(launch, len, "jar:%s", best);
	return 0;
}

int forge_detect_launch(const char *dir, const char *mc, const char *forge, char *launch, size_t len)
{
	char m[256];
	snprintf(m, sizeof(m), "net/minecraftforge/forge/%s-%s", mc, forge);
	return installer_detect_launch(dir, m, launch, len);
}

int mojang_java_for(const char *mc)
{
	McVersion *v;
	int n;
	char err[256];
	int req = java_required_for_mc(mc);
	if (mojang_versions(&v, &n, err, sizeof(err)) < 0)
		return req;
	for (int i = 0; i < n; i++)
		if (!strcmp(v[i].id, mc)) {
			char url[300], sha[64];
			int j;
			if (mojang_server_info(&v[i], url, sizeof(url), sha, sizeof(sha), &j, err, sizeof(err)) == 0)
				req = j;
			break;
		}
	free(v);
	return req;
}

/* ---------------- NeoForge ---------------- */

int neoforge_mc_of(const char *nf, char *mc, size_t len)
{
	int a = 0, b = 0, c = 0;
	int n = sscanf(nf, "%d.%d.%d", &a, &b, &c);
	if (n < 2 || a == 0)
		return -1; /* snapshots (0.25w14...) ignorés */
	if (a < 26) /* ancien schéma : 21.1.x -> 1.21.1, 21.0.x -> 1.21 */
		snprintf(mc, len, b ? "1.%d.%d" : "1.%d", a, b);
	else /* nouveau schéma : 26.4.1.x -> 26.4.1, 26.4.0.x -> 26.4 */
		snprintf(mc, len, c ? "%d.%d.%d" : "%d.%d", a, b, c);
	return 0;
}

static int cmp_neo(const void *x, const void *y)
{
	return version_cmp(((const NeoVersion *)y)->mc, ((const NeoVersion *)x)->mc);
}

int neoforge_versions(NeoVersion **out, int *count, char *err, size_t errlen)
{
	*out = NULL;
	*count = 0;
	char *body = fetch_cached(NEOFORGE_VERSIONS, "neoforge_versions.json", err, errlen);
	if (!body)
		return -1;
	cJSON *root = cJSON_Parse(body);
	free(body);
	cJSON *vers = cJSON_GetObjectItemCaseSensitive(root, "versions");
	if (!cJSON_IsArray(vers)) {
		snprintf(err, errlen, "neoforge: %s", _(M_ERR_BAD_JSON));
		cJSON_Delete(root);
		return -1;
	}
	int cap = 64, n = 0;
	NeoVersion *v = xcalloc((size_t)cap, sizeof(NeoVersion));
	cJSON *it;
	cJSON_ArrayForEach(it, vers)
	{
		if (!cJSON_IsString(it))
			continue;
		char mc[32];
		if (neoforge_mc_of(it->valuestring, mc, sizeof(mc)) < 0)
			continue;
		int beta = strstr(it->valuestring, "beta") || strstr(it->valuestring, "alpha");
		int k;
		for (k = 0; k < n; k++)
			if (!strcmp(v[k].mc, mc))
				break;
		if (k == n) {
			if (n == cap) {
				cap *= 2;
				v = xrealloc(v, sizeof(NeoVersion) * (size_t)cap);
			}
			memset(&v[n], 0, sizeof(NeoVersion));
			sstrcpy(v[n].mc, sizeof(v[n].mc), mc);
			n++;
		}
		/* Garder la plus récente, en préférant les versions stables. */
		NeoVersion *e = &v[k];
		int better = !e->version[0] || (e->beta && !beta) ||
			     (e->beta == beta && version_cmp(it->valuestring, e->version) > 0);
		if (better) {
			sstrcpy(e->version, sizeof(e->version), it->valuestring);
			e->beta = beta;
		}
	}
	cJSON_Delete(root);
	qsort(v, (size_t)n, sizeof(NeoVersion), cmp_neo);
	*out = v;
	*count = n;
	return 0;
}

int neoforge_download_installer(const char *version, const char *dest, dl_progress_fn cb, void *ud, char *err,
				size_t errlen)
{
	char url[512];
	snprintf(url, sizeof(url), "%s/%s/neoforge-%s-installer.jar", NEOFORGE_MAVEN, version, version);
	return dl_to_file(url, dest, cb, ud, err, errlen);
}

/* ---------------- Fabric ---------------- */

int fabric_game_versions(char (**out)[32], int *count, char *err, size_t errlen)
{
	*out = NULL;
	*count = 0;
	char *body = fetch_cached(FABRIC_META "/game", "fabric_game.json", err, errlen);
	if (!body)
		return -1;
	cJSON *root = cJSON_Parse(body);
	free(body);
	if (!cJSON_IsArray(root)) {
		snprintf(err, errlen, "fabric: %s", _(M_ERR_BAD_JSON));
		cJSON_Delete(root);
		return -1;
	}
	int n = cJSON_GetArraySize(root), k = 0;
	char(*v)[32] = xcalloc((size_t)(n ? n : 1), 32);
	cJSON *it;
	cJSON_ArrayForEach(it, root)
	{
		cJSON *ver = cJSON_GetObjectItemCaseSensitive(it, "version");
		if (cJSON_IsString(ver) && cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(it, "stable")))
			sstrcpy(v[k++], 32, ver->valuestring);
	}
	cJSON_Delete(root);
	*out = v;
	*count = k;
	return 0;
}

static int fabric_first_stable(const char *what, const char *cache, char *out, size_t len, char *err, size_t errlen)
{
	char url[256];
	snprintf(url, sizeof(url), "%s/%s", FABRIC_META, what);
	char *body = fetch_cached(url, cache, err, errlen);
	if (!body)
		return -1;
	cJSON *root = cJSON_Parse(body);
	free(body);
	int rc = -1;
	cJSON *it;
	cJSON_ArrayForEach(it, root)
	{
		cJSON *ver = cJSON_GetObjectItemCaseSensitive(it, "version");
		if (cJSON_IsString(ver) && cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(it, "stable"))) {
			sstrcpy(out, len, ver->valuestring);
			rc = 0;
			break;
		}
	}
	/* Pas de version marquée stable : on prend la première. */
	if (rc < 0 && cJSON_IsArray(root) && cJSON_GetArraySize(root) > 0) {
		cJSON *ver = cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(root, 0), "version");
		if (cJSON_IsString(ver)) {
			sstrcpy(out, len, ver->valuestring);
			rc = 0;
		}
	}
	cJSON_Delete(root);
	if (rc < 0)
		snprintf(err, errlen, "fabric %s: %s", what, _(M_ERR_BAD_JSON));
	return rc;
}

int fabric_latest(char *loader, size_t ll, char *installer, size_t il, char *err, size_t errlen)
{
	if (fabric_first_stable("loader", "fabric_loader.json", loader, ll, err, errlen) < 0)
		return -1;
	return fabric_first_stable("installer", "fabric_installer.json", installer, il, err, errlen);
}

int fabric_download_server(const char *mc, const char *loader, const char *installer, const char *dest,
			   dl_progress_fn cb, void *ud, char *err, size_t errlen)
{
	char url[512];
	snprintf(url, sizeof(url), "%s/loader/%s/%s/%s/server/jar", FABRIC_META, mc, loader, installer);
	return dl_to_file(url, dest, cb, ud, err, errlen);
}
