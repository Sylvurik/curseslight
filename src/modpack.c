/* curseslight - gestionnaire de serveurs Minecraft
 * modpack.c : import de modpacks (.mrpack, server packs .zip) et export d'un
 *             modpack client (.mrpack) pour les joueurs.
 *
 * Format .mrpack : https://support.modrinth.com/en/articles/8802351
 *   modrinth.index.json  liste des fichiers (avec env.client / env.server)
 *   overrides/           copiés côté client et serveur
 *   server-overrides/    copiés côté serveur seulement
 */
#define _GNU_SOURCE
#include "modpack.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#include "../third_party/cJSON.h"
#include "config.h"
#include "hash.h"
#include "i18n.h"
#include "mods.h"
#include "sources.h"
#include "util.h"
#include "zip.h"

static const char *jstr(const cJSON *o, const char *k)
{
	const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
	return cJSON_IsString(v) ? v->valuestring : "";
}

/* ---------------- Analyse ---------------- */

static int inspect_mrpack(Zip *z, int idx, PackInfo *pi, char *err, size_t errlen)
{
	char *d = zip_read(z, idx, NULL);
	cJSON *j = d ? cJSON_Parse(d) : NULL;
	free(d);
	if (!cJSON_IsObject(j)) {
		snprintf(err, errlen, "modrinth.index.json : %s", _(M_ERR_BAD_JSON));
		cJSON_Delete(j);
		return -1;
	}
	pi->kind = PACK_MRPACK;
	sstrcpy(pi->name, sizeof(pi->name), jstr(j, "name"));
	sstrcpy(pi->version, sizeof(pi->version), jstr(j, "versionId"));
	const cJSON *deps = cJSON_GetObjectItemCaseSensitive(j, "dependencies");
	sstrcpy(pi->mc, sizeof(pi->mc), jstr(deps, "minecraft"));
	const struct {
		const char *key, *type;
	} loaders[] = {{"neoforge", "neoforge"}, {"forge", "forge"}, {"fabric-loader", "fabric"}};
	for (size_t i = 0; i < ARRAY_LEN(loaders); i++)
		if (*jstr(deps, loaders[i].key)) {
			sstrcpy(pi->type, sizeof(pi->type), loaders[i].type);
			sstrcpy(pi->loader, sizeof(pi->loader), jstr(deps, loaders[i].key));
			break;
		}
	if (!pi->type[0] && *jstr(deps, "quilt-loader")) {
		snprintf(err, errlen, "%s", _(M_PACK_QUILT));
		cJSON_Delete(j);
		return -1;
	}
	const cJSON *f;
	cJSON_ArrayForEach(f, cJSON_GetObjectItemCaseSensitive(j, "files"))
	{
		pi->nfiles++;
		if (strcmp(jstr(cJSON_GetObjectItemCaseSensitive(f, "env"), "server"), "unsupported"))
			pi->nserver++;
	}
	cJSON_Delete(j);
	return 0;
}

/* Dossier racine commun à toutes les entrées (ex. "MonPack-Server/"). */
static void common_prefix(const Zip *z, char *out, size_t len)
{
	out[0] = '\0';
	if (z->n == 0)
		return;
	const char *s = strchr(z->e[0].name, '/');
	if (!s)
		return;
	size_t l = (size_t)(s - z->e[0].name) + 1;
	for (int i = 1; i < z->n; i++)
		if (strncmp(z->e[i].name, z->e[0].name, l))
			return;
	if (l < len) {
		memcpy(out, z->e[0].name, l);
		out[l] = '\0';
	}
}

/* "forge-1.20.1-47.3.0-installer.jar" -> mc et version */
static int parse_installer_name(const char *name, PackInfo *pi)
{
	char b[256];
	sstrcpy(b, sizeof(b), name);
	if (!str_ends(b, "-installer.jar"))
		return -1;
	b[strlen(b) - 14] = '\0';
	if (str_starts(b, "neoforge-")) {
		sstrcpy(pi->loader, sizeof(pi->loader), b + 9);
		if (neoforge_mc_of(pi->loader, pi->mc, sizeof(pi->mc)) < 0)
			return -1;
		sstrcpy(pi->type, sizeof(pi->type), "neoforge");
		return 0;
	}
	if (str_starts(b, "forge-")) {
		char *v = b + 6, *dash = strchr(v, '-');
		if (!dash)
			return -1;
		*dash = '\0';
		sstrcpy(pi->mc, sizeof(pi->mc), v);
		sstrcpy(pi->loader, sizeof(pi->loader), dash + 1);
		sstrcpy(pi->type, sizeof(pi->type), "forge");
		return 0;
	}
	return -1;
}

static void parse_variables(const char *txt, PackInfo *pi)
{
	char *c = xstrdup(txt), *save = NULL;
	for (char *l = strtok_r(c, "\r\n", &save); l; l = strtok_r(NULL, "\r\n", &save)) {
		char *eq = strchr(l, '=');
		if (!eq)
			continue;
		*eq = '\0';
		char *k = l, *v = eq + 1;
		trim(k);
		trim(v);
		if (*v == '"') {
			v++;
			char *e = strchr(v, '"');
			if (e)
				*e = '\0';
		}
		if (!strcmp(k, "MINECRAFT_VERSION"))
			sstrcpy(pi->mc, sizeof(pi->mc), v);
		else if (!strcmp(k, "LOADER_VERSION"))
			sstrcpy(pi->loader, sizeof(pi->loader), v);
		else if (!strcmp(k, "LOADER_TYPE")) {
			if (!strcasecmp(v, "neoforge"))
				sstrcpy(pi->type, sizeof(pi->type), "neoforge");
			else if (!strcasecmp(v, "forge"))
				sstrcpy(pi->type, sizeof(pi->type), "forge");
			else if (!strcasecmp(v, "fabric"))
				sstrcpy(pi->type, sizeof(pi->type), "fabric");
		}
	}
	free(c);
}

static void inspect_zip(Zip *z, PackInfo *pi)
{
	pi->kind = PACK_ZIP;
	common_prefix(z, pi->prefix, sizeof(pi->prefix));
	size_t pl = strlen(pi->prefix);
	PackInfo from_vars = {0}, from_inst = {0}, from_libs = {0};
	for (int i = 0; i < z->n; i++) {
		const char *rel = z->e[i].name + pl;
		if (!strcmp(rel, "variables.txt")) {
			char *d = zip_read(z, i, NULL);
			if (d)
				parse_variables(d, &from_vars);
			free(d);
		} else if (!strchr(rel, '/') && str_ends(rel, "-installer.jar")) {
			parse_installer_name(rel, &from_inst);
		} else if (str_starts(rel, "libraries/net/minecraftforge/forge/") && !from_libs.type[0]) {
			char v[96];
			sstrcpy(v, sizeof(v), rel + 35);
			char *sl = strchr(v, '/'), *dash = strchr(v, '-');
			if (sl && dash && dash < sl) {
				*sl = '\0';
				*dash = '\0';
				sstrcpy(from_libs.mc, sizeof(from_libs.mc), v);
				sstrcpy(from_libs.loader, sizeof(from_libs.loader), dash + 1);
				sstrcpy(from_libs.type, sizeof(from_libs.type), "forge");
			}
		} else if (str_starts(rel, "libraries/net/neoforged/neoforge/") && !from_libs.type[0]) {
			char v[96];
			sstrcpy(v, sizeof(v), rel + 33);
			char *sl = strchr(v, '/');
			if (sl) {
				*sl = '\0';
				sstrcpy(from_libs.loader, sizeof(from_libs.loader), v);
				if (neoforge_mc_of(v, from_libs.mc, sizeof(from_libs.mc)) == 0)
					sstrcpy(from_libs.type, sizeof(from_libs.type), "neoforge");
			}
		} else if (!strcmp(rel, "fabric-server-launch.jar") || !strcmp(rel, "fabric-server-launcher.jar")) {
			sstrcpy(pi->type, sizeof(pi->type), "fabric");
			snprintf(pi->launch, sizeof(pi->launch), "jar:%s", rel);
			pi->preinstalled = 1;
		}
	}
	/* Priorité : loader déjà installé > installeur fourni > variables.txt */
	const PackInfo *src = from_libs.type[0] ? &from_libs : from_inst.type[0] ? &from_inst : &from_vars;
	if (src->type[0] && strcmp(pi->type, "fabric")) {
		sstrcpy(pi->type, sizeof(pi->type), src->type);
		pi->preinstalled = src == &from_libs;
	}
	if (!pi->mc[0])
		sstrcpy(pi->mc, sizeof(pi->mc), src->mc[0] ? src->mc : from_vars.mc);
	if (!pi->loader[0])
		sstrcpy(pi->loader, sizeof(pi->loader), src->loader[0] ? src->loader : from_vars.loader);
	/* Nom du pack : dossier racine ou nom de fichier (rempli par l'appelant). */
	if (pl) {
		sstrcpy(pi->name, sizeof(pi->name), pi->prefix);
		pi->name[pl - 1] = '\0';
	}
}

int modpack_inspect(const char *file, PackInfo *pi, char *err, size_t errlen)
{
	memset(pi, 0, sizeof(*pi));
	Zip z;
	if (zip_open(&z, file) < 0) {
		snprintf(err, errlen, _(M_PACK_BAD_FILE), file);
		return -1;
	}
	int rc = 0;
	int idx = zip_find(&z, "modrinth.index.json");
	if (idx >= 0)
		rc = inspect_mrpack(&z, idx, pi, err, errlen);
	else
		inspect_zip(&z, pi);
	zip_close(&z);
	if (rc == 0 && !pi->name[0]) {
		const char *b = strrchr(file, '/');
		sstrcpy(pi->name, sizeof(pi->name), b ? b + 1 : file);
	}
	return rc;
}

/* ---------------- Installation ---------------- */

/* Extrait les entrées commençant par prefix (retiré) dans dir. */
static int extract_tree(Zip *z, const char *prefix, const char *dir, char *err, size_t errlen)
{
	size_t pl = strlen(prefix);
	for (int i = 0; i < z->n; i++) {
		const char *name = z->e[i].name;
		if (strncmp(name, prefix, pl) || str_ends(name, "/"))
			continue;
		const char *rel = name + pl;
		if (!*rel)
			continue;
		if (!zip_safe_path(rel)) {
			snprintf(err, errlen, _(M_PACK_UNSAFE), name);
			return -1;
		}
		char dest[PATH_MAX];
		snprintf(dest, sizeof(dest), "%s/%s", dir, rel);
		if (zip_extract(z, i, dest) < 0) {
			snprintf(err, errlen, "%s : %s", name, _(M_PACK_BAD_ENTRY));
			return -1;
		}
	}
	return 0;
}

static int install_mrpack_files(Server *s, Zip *z, const InstallUI *ui, char *err, size_t errlen)
{
	int idx = zip_find(z, "modrinth.index.json");
	char *d = zip_read(z, idx, NULL);
	cJSON *j = d ? cJSON_Parse(d) : NULL;
	free(d);
	if (!j) {
		snprintf(err, errlen, "modrinth.index.json : %s", _(M_ERR_BAD_JSON));
		return -1;
	}
	int total = 0, k = 0, rc = 0;
	const cJSON *f, *files = cJSON_GetObjectItemCaseSensitive(j, "files");
	cJSON_ArrayForEach(f, files) if (strcmp(jstr(cJSON_GetObjectItemCaseSensitive(f, "env"), "server"),
						"unsupported")) total++;
	cJSON_ArrayForEach(f, files)
	{
		if (!strcmp(jstr(cJSON_GetObjectItemCaseSensitive(f, "env"), "server"), "unsupported"))
			continue;
		k++;
		const char *path = jstr(f, "path");
		if (!zip_safe_path(path)) {
			snprintf(err, errlen, _(M_PACK_UNSAFE), path);
			rc = -1;
			break;
		}
		char dest[PATH_MAX], dir[PATH_MAX], label[512];
		snprintf(dest, sizeof(dest), "%s/%s", s->dir, path);
		sstrcpy(dir, sizeof(dir), dest);
		*strrchr(dir, '/') = '\0';
		mkdir_p(dir, 0755);
		snprintf(label, sizeof(label), "[%d/%d] %s", k, total, path);
		const char *sha1 = jstr(cJSON_GetObjectItemCaseSensitive(f, "hashes"), "sha1");
		int ok = 0;
		const cJSON *u;
		cJSON_ArrayForEach(u, cJSON_GetObjectItemCaseSensitive(f, "downloads"))
		{
			if (!cJSON_IsString(u))
				continue;
			if (dl_to_file(u->valuestring, dest, ui ? ui->progress : NULL, label, err, errlen) == 0 &&
			    verify_sha1(dest, sha1) == 0) {
				ok = 1;
				break;
			}
		}
		if (!ok) {
			if (!err[0])
				snprintf(err, errlen, "%s : %s", path, _(M_ERR_SHA1));
			rc = -1;
			break;
		}
	}
	cJSON_Delete(j);
	if (rc < 0)
		return -1;
	/* overrides puis server-overrides (prioritaire) */
	if (extract_tree(z, "overrides/", s->dir, err, errlen) < 0 ||
	    extract_tree(z, "server-overrides/", s->dir, err, errlen) < 0)
		return -1;
	return 0;
}

int modpack_install(Server *s, const char *file, const PackInfo *pi, const InstallUI *ui, char *err, size_t errlen)
{
	err[0] = '\0';
	if (!s->type[0] || !strcmp(s->type, "custom") || !s->mc_version[0]) {
		snprintf(err, errlen, "%s", _(M_PACK_UNKNOWN_LOADER));
		return -1;
	}
	Zip z;
	if (zip_open(&z, file) < 0) {
		snprintf(err, errlen, _(M_PACK_BAD_FILE), file);
		return -1;
	}
	int rc = 0;
	if (mkdir_p(s->dir, 0755) < 0) {
		snprintf(err, errlen, "%s: %s", s->dir, strerror(errno));
		rc = -1;
	} else if (pi->kind == PACK_MRPACK) {
		/* Loader d'abord (il crée le dossier), puis les fichiers du pack. */
		rc = install_loader(s, ui, err, errlen);
		if (rc == 0)
			rc = install_mrpack_files(s, &z, ui, err, errlen);
	} else {
		rc = extract_tree(&z, pi->prefix, s->dir, err, errlen);
		if (rc == 0 && pi->preinstalled && pi->launch[0]) {
			sstrcpy(s->launch, sizeof(s->launch), pi->launch);
		} else if (rc == 0 && pi->preinstalled && strcmp(s->type, "fabric")) {
			char maven[256];
			if (!strcmp(s->type, "neoforge"))
				snprintf(maven, sizeof(maven), "net/neoforged/neoforge/%s", s->loader_version);
			else
				snprintf(maven, sizeof(maven), "net/minecraftforge/forge/%s-%s", s->mc_version,
					 s->loader_version);
			if (installer_detect_launch(s->dir, maven, s->launch, sizeof(s->launch)) < 0)
				rc = install_loader(s, ui, err, errlen);
		} else if (rc == 0) {
			rc = install_loader(s, ui, err, errlen);
		}
	}
	zip_close(&z);
	return rc;
}

/* ---------------- Export ---------------- */

static const char *loader_key(const char *type)
{
	if (!strcmp(type, "fabric"))
		return "fabric-loader";
	return type; /* forge, neoforge */
}

int modpack_export(const Server *s, char *out_path, size_t outlen, int *nref, int *nembed, char *err,
		   size_t errlen)
{
	*nref = *nembed = 0;
	ModInfo *m;
	int n;
	if (!server_loader(s)) {
		snprintf(err, errlen, "%s", _(M_MOD_NO_LOADER));
		return -1;
	}
	mods_scan(s, 1, &m, &n, err, errlen);
	err[0] = '\0';
	char dir[PATH_MAX], mdir[PATH_MAX], ts[32];
	snprintf(dir, sizeof(dir), "%s/exports", g_paths.home);
	mkdir_p(dir, 0755);
	mods_dir(s, mdir, sizeof(mdir));
	time_t now = time(NULL);
	struct tm tm;
	localtime_r(&now, &tm);
	strftime(ts, sizeof(ts), "%Y%m%d-%H%M", &tm);
	snprintf(out_path, outlen, "%s/%s-%s.mrpack", dir, s->name, ts);

	cJSON *root = cJSON_CreateObject();
	cJSON_AddNumberToObject(root, "formatVersion", 1);
	cJSON_AddStringToObject(root, "game", "minecraft");
	cJSON_AddStringToObject(root, "versionId", ts);
	char title[160];
	snprintf(title, sizeof(title), "%s (curseslight)", s->name);
	cJSON_AddStringToObject(root, "name", title);
	cJSON_AddStringToObject(root, "summary", _(M_PACK_SUMMARY));
	cJSON *files = cJSON_AddArrayToObject(root, "files");
	cJSON *deps = cJSON_AddObjectToObject(root, "dependencies");
	cJSON_AddStringToObject(deps, "minecraft", s->mc_version);
	if (s->loader_version[0])
		cJSON_AddStringToObject(deps, loader_key(s->type), s->loader_version);

	ZipWriter w;
	char tmp[PATH_MAX];
	snprintf(tmp, sizeof(tmp), "%s.part", out_path);
	if (zipw_open(&w, tmp) < 0) {
		snprintf(err, errlen, "%s: %s", tmp, strerror(errno));
		cJSON_Delete(root);
		free(m);
		return -1;
	}
	int rc = 0;
	for (int i = 0; i < n && rc == 0; i++) {
		if (!m[i].enabled)
			continue;
		/* Mods utiles seulement au serveur : pas dans le pack client. */
		if (!strcmp(m[i].client_side, "unsupported"))
			continue;
		char p[PATH_MAX], zpath[300];
		snprintf(p, sizeof(p), "%s/%s", mdir, m[i].file);
		if (m[i].url[0]) {
			char h512[129];
			if (sha512_file(p, h512) < 0) {
				rc = -1;
				break;
			}
			cJSON *f = cJSON_CreateObject();
			snprintf(zpath, sizeof(zpath), "mods/%s", m[i].file);
			cJSON_AddStringToObject(f, "path", zpath);
			cJSON *h = cJSON_AddObjectToObject(f, "hashes");
			cJSON_AddStringToObject(h, "sha1", m[i].sha1);
			cJSON_AddStringToObject(h, "sha512", h512);
			cJSON *env = cJSON_AddObjectToObject(f, "env");
			cJSON_AddStringToObject(env, "client", "required");
			cJSON_AddStringToObject(env, "server", "required");
			cJSON *dl = cJSON_AddArrayToObject(f, "downloads");
			cJSON_AddItemToArray(dl, cJSON_CreateString(m[i].url));
			cJSON_AddNumberToObject(f, "fileSize", (double)m[i].size);
			cJSON_AddItemToArray(files, f);
			(*nref)++;
		} else {
			/* Hors Modrinth : le jar est inclus dans le pack. */
			snprintf(zpath, sizeof(zpath), "overrides/mods/%s", m[i].file);
			if (zipw_add_file(&w, zpath, p) < 0)
				rc = -1;
			(*nembed)++;
		}
	}
	char *idx = cJSON_Print(root);
	cJSON_Delete(root);
	if (rc == 0 && zipw_add(&w, "modrinth.index.json", idx, strlen(idx)) < 0)
		rc = -1;
	free(idx);
	if (zipw_close(&w) < 0)
		rc = -1;
	free(m);
	if (rc < 0 || rename(tmp, out_path) < 0) {
		unlink(tmp);
		if (!err[0])
			snprintf(err, errlen, "%s: %s", out_path, strerror(errno));
		return -1;
	}
	return 0;
}
