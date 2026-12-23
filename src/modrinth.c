/* curseslight - gestionnaire de serveurs Minecraft
 * modrinth.c : client de l'API Modrinth.
 */
#define _GNU_SOURCE
#include "modrinth.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../third_party/cJSON.h"
#include "download.h"
#include "i18n.h"
#include "util.h"

#define MR_API "https://api.modrinth.com/v2"

static const char *jstr(const cJSON *o, const char *k)
{
	const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
	return cJSON_IsString(v) ? v->valuestring : "";
}

static cJSON *get_json(const char *url, char *err, size_t errlen)
{
	char *body = NULL;
	if (dl_to_mem(url, &body, NULL, err, errlen) < 0)
		return NULL;
	cJSON *j = cJSON_Parse(body);
	free(body);
	if (!j)
		snprintf(err, errlen, "Modrinth: %s", _(M_ERR_BAD_JSON));
	return j;
}

static void parse_project(const cJSON *o, MrProject *p)
{
	memset(p, 0, sizeof(*p));
	/* /search renvoie project_id, /project renvoie id */
	const char *id = jstr(o, "project_id");
	sstrcpy(p->id, sizeof(p->id), *id ? id : jstr(o, "id"));
	sstrcpy(p->slug, sizeof(p->slug), jstr(o, "slug"));
	sstrcpy(p->title, sizeof(p->title), jstr(o, "title"));
	sstrcpy(p->description, sizeof(p->description), jstr(o, "description"));
	sanitize_line(p->title);
	sanitize_line(p->description);
	const cJSON *d = cJSON_GetObjectItemCaseSensitive(o, "downloads");
	p->downloads = cJSON_IsNumber(d) ? (long long)d->valuedouble : 0;
	sstrcpy(p->client_side, sizeof(p->client_side), jstr(o, "client_side"));
	sstrcpy(p->server_side, sizeof(p->server_side), jstr(o, "server_side"));
}

static void parse_version(const cJSON *o, MrVersion *v)
{
	memset(v, 0, sizeof(*v));
	sstrcpy(v->id, sizeof(v->id), jstr(o, "id"));
	sstrcpy(v->project_id, sizeof(v->project_id), jstr(o, "project_id"));
	sstrcpy(v->name, sizeof(v->name), jstr(o, "name"));
	sstrcpy(v->version_number, sizeof(v->version_number), jstr(o, "version_number"));
	sstrcpy(v->type, sizeof(v->type), jstr(o, "version_type"));
	const cJSON *files = cJSON_GetObjectItemCaseSensitive(o, "files"), *f, *pick = NULL;
	cJSON_ArrayForEach(f, files)
	{
		if (!pick || cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(f, "primary")))
			pick = f;
		if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(f, "primary")))
			break;
	}
	if (pick) {
		sstrcpy(v->url, sizeof(v->url), jstr(pick, "url"));
		sstrcpy(v->filename, sizeof(v->filename), jstr(pick, "filename"));
		sstrcpy(v->sha1, sizeof(v->sha1), jstr(cJSON_GetObjectItemCaseSensitive(pick, "hashes"), "sha1"));
		const cJSON *sz = cJSON_GetObjectItemCaseSensitive(pick, "size");
		v->size = cJSON_IsNumber(sz) ? (long long)sz->valuedouble : 0;
	}
	const cJSON *deps = cJSON_GetObjectItemCaseSensitive(o, "dependencies"), *d;
	cJSON_ArrayForEach(d, deps)
	{
		if (v->ndeps >= MR_MAX_DEPS)
			break;
		MrDep *x = &v->deps[v->ndeps];
		sstrcpy(x->project_id, sizeof(x->project_id), jstr(d, "project_id"));
		sstrcpy(x->version_id, sizeof(x->version_id), jstr(d, "version_id"));
		sstrcpy(x->type, sizeof(x->type), jstr(d, "dependency_type"));
		if (x->project_id[0] || x->version_id[0])
			v->ndeps++;
	}
}

int mr_search(const char *query, const char *loader, const char *mc, MrProject **out, int *n, char *err,
	      size_t errlen)
{
	*out = NULL;
	*n = 0;
	char facets[512];
	snprintf(facets, sizeof(facets),
		 "[[\"project_type:mod\"],[\"categories:%s\"],[\"versions:%s\"],"
		 "[\"server_side:required\",\"server_side:optional\"]]",
		 loader, mc);
	char *q = dl_escape(query), *f = dl_escape(facets);
	char *url = xasprintf("%s/search?limit=50&index=relevance&query=%s&facets=%s", MR_API, q, f);
	free(q);
	free(f);
	cJSON *j = get_json(url, err, errlen);
	free(url);
	if (!j)
		return -1;
	cJSON *hits = cJSON_GetObjectItemCaseSensitive(j, "hits"), *h;
	int cnt = cJSON_GetArraySize(hits), k = 0;
	MrProject *v = xcalloc((size_t)(cnt ? cnt : 1), sizeof(MrProject));
	cJSON_ArrayForEach(h, hits) parse_project(h, &v[k++]);
	cJSON_Delete(j);
	*out = v;
	*n = k;
	return 0;
}

int mr_project(const char *id, MrProject *p, char *err, size_t errlen)
{
	char *e = dl_escape(id);
	char *url = xasprintf("%s/project/%s", MR_API, e);
	free(e);
	cJSON *j = get_json(url, err, errlen);
	free(url);
	if (!j)
		return -1;
	parse_project(j, p);
	cJSON_Delete(j);
	return p->id[0] ? 0 : -1;
}

int mr_projects(char (*ids)[16], int nids, MrProject **out, int *n, char *err, size_t errlen)
{
	*out = NULL;
	*n = 0;
	if (nids == 0)
		return 0;
	cJSON *arr = cJSON_CreateArray();
	for (int i = 0; i < nids; i++)
		cJSON_AddItemToArray(arr, cJSON_CreateString(ids[i]));
	char *ja = cJSON_PrintUnformatted(arr);
	cJSON_Delete(arr);
	char *e = dl_escape(ja);
	free(ja);
	char *url = xasprintf("%s/projects?ids=%s", MR_API, e);
	free(e);
	cJSON *j = get_json(url, err, errlen);
	free(url);
	if (!j)
		return -1;
	int cnt = cJSON_GetArraySize(j), k = 0;
	MrProject *v = xcalloc((size_t)(cnt ? cnt : 1), sizeof(MrProject));
	cJSON *it;
	cJSON_ArrayForEach(it, j) parse_project(it, &v[k++]);
	cJSON_Delete(j);
	*out = v;
	*n = k;
	return 0;
}

int mr_versions(const char *project, const char *loader, const char *mc, MrVersion **out, int *n, char *err,
		size_t errlen)
{
	*out = NULL;
	*n = 0;
	char l[64], g[64];
	snprintf(l, sizeof(l), "[\"%s\"]", loader);
	snprintf(g, sizeof(g), "[\"%s\"]", mc);
	char *pe = dl_escape(project), *le = dl_escape(l), *ge = dl_escape(g);
	char *url = xasprintf("%s/project/%s/version?loaders=%s&game_versions=%s", MR_API, pe, le, ge);
	free(pe);
	free(le);
	free(ge);
	cJSON *j = get_json(url, err, errlen);
	free(url);
	if (!j)
		return -1;
	int cnt = cJSON_GetArraySize(j), k = 0;
	MrVersion *v = xcalloc((size_t)(cnt ? cnt : 1), sizeof(MrVersion));
	cJSON *it;
	cJSON_ArrayForEach(it, j) parse_version(it, &v[k++]);
	cJSON_Delete(j);
	*out = v;
	*n = k;
	return 0;
}

int mr_best_version(const char *project, const char *loader, const char *mc, MrVersion *best, char *err,
		    size_t errlen)
{
	MrVersion *v;
	int n;
	if (mr_versions(project, loader, mc, &v, &n, err, errlen) < 0)
		return -1;
	int pick = -1;
	for (int i = 0; i < n && pick < 0; i++)
		if (!strcmp(v[i].type, "release"))
			pick = i;
	if (pick < 0 && n > 0)
		pick = 0;
	if (pick >= 0)
		*best = v[pick];
	free(v);
	if (pick < 0) {
		snprintf(err, errlen, _(M_MR_NO_VERSION), project, loader, mc);
		return -1;
	}
	return 0;
}

int mr_version(const char *id, MrVersion *v, char *err, size_t errlen)
{
	char *e = dl_escape(id);
	char *url = xasprintf("%s/version/%s", MR_API, e);
	free(e);
	cJSON *j = get_json(url, err, errlen);
	free(url);
	if (!j)
		return -1;
	parse_version(j, v);
	cJSON_Delete(j);
	return v->id[0] ? 0 : -1;
}

/* POST /version_files ou /version_files/update : réponse { sha1: version }. */
static int hashes_call(const char *endpoint, char (*sha1)[41], int n, const char *loader, const char *mc,
		       MrVersion **out, char *err, size_t errlen)
{
	*out = xcalloc((size_t)(n ? n : 1), sizeof(MrVersion));
	if (n == 0)
		return 0;
	cJSON *req = cJSON_CreateObject();
	cJSON *arr = cJSON_AddArrayToObject(req, "hashes");
	for (int i = 0; i < n; i++)
		cJSON_AddItemToArray(arr, cJSON_CreateString(sha1[i]));
	cJSON_AddStringToObject(req, "algorithm", "sha1");
	if (loader) {
		cJSON *l = cJSON_AddArrayToObject(req, "loaders");
		cJSON_AddItemToArray(l, cJSON_CreateString(loader));
		cJSON *g = cJSON_AddArrayToObject(req, "game_versions");
		cJSON_AddItemToArray(g, cJSON_CreateString(mc));
	}
	char *body = cJSON_PrintUnformatted(req);
	cJSON_Delete(req);
	char *url = xasprintf("%s/%s", MR_API, endpoint);
	char *resp = NULL;
	int rc = dl_post_json(url, body, &resp, err, errlen);
	free(url);
	free(body);
	if (rc < 0)
		return -1;
	cJSON *j = cJSON_Parse(resp);
	free(resp);
	if (!cJSON_IsObject(j)) {
		cJSON_Delete(j);
		snprintf(err, errlen, "Modrinth: %s", _(M_ERR_BAD_JSON));
		return -1;
	}
	for (int i = 0; i < n; i++) {
		const cJSON *v = cJSON_GetObjectItemCaseSensitive(j, sha1[i]);
		if (cJSON_IsObject(v))
			parse_version(v, &(*out)[i]);
	}
	cJSON_Delete(j);
	return 0;
}

int mr_from_hashes(char (*sha1)[41], int n, MrVersion **out, char *err, size_t errlen)
{
	return hashes_call("version_files", sha1, n, NULL, NULL, out, err, errlen);
}

int mr_updates(char (*sha1)[41], int n, const char *loader, const char *mc, MrVersion **out, char *err,
	       size_t errlen)
{
	return hashes_call("version_files/update", sha1, n, loader, mc, out, err, errlen);
}
