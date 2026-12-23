/* curseslight - gestionnaire de serveurs Minecraft
 * java.c : détection et téléchargement des environnements Java.
 */
#define _GNU_SOURCE
#include "java.h"

#include <dirent.h>
#include <glob.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/utsname.h>
#include <unistd.h>

#include "config.h"

static JavaInstall *g_javas;
static int g_njavas = -1;

int java_probe(const char *path, int *major, char *version, size_t vlen)
{
	const char *argv[] = {path, "-version", NULL};
	char *out = NULL;
	int rc = run_cmd(argv, NULL, &out, 1);
	if (rc != 0 || !out) {
		free(out);
		return -1;
	}
	/* Ignore les lignes "Picked up JAVA_TOOL_OPTIONS" : on cherche ' version "'. */
	char *p = strstr(out, " version \"");
	if (!p) {
		free(out);
		return -1;
	}
	p += 10;
	char *e = strchr(p, '"');
	if (!e) {
		free(out);
		return -1;
	}
	*e = '\0';
	if (version)
		sstrcpy(version, vlen, p);
	int m = atoi(p);
	if (m == 1) { /* 1.8.0_xxx -> 8 */
		char *dot = strchr(p, '.');
		m = dot ? atoi(dot + 1) : 1;
	}
	if (major)
		*major = m;
	free(out);
	return 0;
}

static void add_candidate(char ***list, int *n, int *cap, const char *path)
{
	char real[PATH_MAX];
	if (!realpath(path, real) || access(real, X_OK) != 0)
		return;
	for (int i = 0; i < *n; i++)
		if (strcmp((*list)[i], real) == 0)
			return;
	if (*n == *cap) {
		*cap = *cap ? *cap * 2 : 16;
		*list = xrealloc(*list, sizeof(char *) * (size_t)*cap);
	}
	(*list)[(*n)++] = xstrdup(real);
}

static void add_glob(char ***list, int *n, int *cap, const char *pattern)
{
	glob_t g;
	if (glob(pattern, 0, NULL, &g) == 0) {
		for (size_t i = 0; i < g.gl_pathc; i++)
			add_candidate(list, n, cap, g.gl_pathv[i]);
	}
	globfree(&g);
}

static int cmp_java(const void *a, const void *b)
{
	const JavaInstall *x = a, *y = b;
	if (x->major != y->major)
		return y->major - x->major;
	return strcmp(x->path, y->path);
}

int java_detect(JavaInstall **out, int force)
{
	if (g_njavas >= 0 && !force) {
		*out = g_javas;
		return g_njavas;
	}
	free(g_javas);
	g_javas = NULL;
	g_njavas = 0;

	char **cand = NULL;
	int n = 0, cap = 0;
	char pat[PATH_MAX];
	snprintf(pat, sizeof(pat), "%s/*/bin/java", g_paths.java);
	add_glob(&cand, &n, &cap, pat);
	add_glob(&cand, &n, &cap, "/usr/lib/jvm/*/bin/java");
	add_glob(&cand, &n, &cap, "/usr/lib/jvm/*/jre/bin/java");
	add_glob(&cand, &n, &cap, "/usr/lib64/jvm/*/bin/java");
	add_glob(&cand, &n, &cap, "/usr/java/*/bin/java");
	add_glob(&cand, &n, &cap, "/opt/java/*/bin/java");
	add_glob(&cand, &n, &cap, "/opt/*/bin/java");
	const char *h = getenv("HOME");
	if (h) {
		snprintf(pat, sizeof(pat), "%s/.sdkman/candidates/java/*/bin/java", h);
		add_glob(&cand, &n, &cap, pat);
		snprintf(pat, sizeof(pat), "%s/.jdks/*/bin/java", h);
		add_glob(&cand, &n, &cap, pat);
	}
	const char *jh = getenv("JAVA_HOME");
	if (jh && *jh) {
		snprintf(pat, sizeof(pat), "%s/bin/java", jh);
		add_candidate(&cand, &n, &cap, pat);
	}
	const char *path = getenv("PATH");
	if (path) {
		char *pc = xstrdup(path), *save = NULL;
		for (char *d = strtok_r(pc, ":", &save); d; d = strtok_r(NULL, ":", &save)) {
			snprintf(pat, sizeof(pat), "%s/java", d);
			if (access(pat, X_OK) == 0)
				add_candidate(&cand, &n, &cap, pat);
		}
		free(pc);
	}

	g_javas = xcalloc((size_t)(n ? n : 1), sizeof(JavaInstall));
	for (int i = 0; i < n; i++) {
		JavaInstall *j = &g_javas[g_njavas];
		if (java_probe(cand[i], &j->major, j->version, sizeof(j->version)) == 0) {
			sstrcpy(j->path, sizeof(j->path), cand[i]);
			j->managed = str_starts(cand[i], g_paths.java);
			g_njavas++;
		}
		free(cand[i]);
	}
	free(cand);
	qsort(g_javas, (size_t)g_njavas, sizeof(JavaInstall), cmp_java);
	*out = g_javas;
	return g_njavas;
}

const JavaInstall *java_best_for(int req)
{
	JavaInstall *j;
	int n = java_detect(&j, 0);
	const JavaInstall *best = NULL;
	for (int i = 0; i < n; i++) {
		if (j[i].major == req)
			return &j[i];
		if (j[i].major > req && (!best || j[i].major < best->major))
			best = &j[i];
	}
	return best;
}

int java_required_for_mc(const char *v)
{
	int a = 0, b = 0, c = 0;
	if (sscanf(v, "%d.%d.%d", &a, &b, &c) < 2)
		return 21; /* snapshot ou inconnu : Java récent */
	if (a > 1) /* nouvelle numérotation (26.x...) */
		return 25;
	if (b > 20 || (b == 20 && c >= 5))
		return 21;
	if (b >= 18)
		return 17;
	if (b == 17)
		return 16;
	return 8;
}

static const char *adoptium_arch(void)
{
	struct utsname u;
	if (uname(&u) < 0)
		return "x64";
	if (!strcmp(u.machine, "x86_64"))
		return "x64";
	if (!strcmp(u.machine, "aarch64") || !strcmp(u.machine, "arm64"))
		return "aarch64";
	if (str_starts(u.machine, "armv7") || str_starts(u.machine, "armv6"))
		return "arm";
	if (!strcmp(u.machine, "ppc64le"))
		return "ppc64le";
	if (!strcmp(u.machine, "s390x"))
		return "s390x";
	if (!strcmp(u.machine, "riscv64"))
		return "riscv64";
	return "x64";
}

int java_download(int major, dl_progress_fn cb, void *ud, char *out_path, size_t outlen, char *err,
		  size_t errlen)
{
	char archive[PATH_MAX], dest[PATH_MAX], url[512];
	snprintf(archive, sizeof(archive), "%s/temurin-%d.tar.gz", g_paths.cache, major);
	snprintf(dest, sizeof(dest), "%s/temurin-%d", g_paths.java, major);
	const char *kinds[] = {"jre", "jdk"};
	int ok = 0;
	for (size_t k = 0; k < 2 && !ok; k++) {
		snprintf(url, sizeof(url),
			 "https://api.adoptium.net/v3/binary/latest/%d/ga/linux/%s/%s/hotspot/normal/eclipse", major,
			 adoptium_arch(), kinds[k]);
		ok = dl_to_file(url, archive, cb, ud, err, errlen) == 0;
	}
	if (!ok)
		return -1;
	rm_rf(dest);
	mkdir_p(dest, 0755);
	const char *argv[] = {"tar", "-xzf", archive, "-C", dest, "--strip-components=1", NULL};
	char *out = NULL;
	int rc = run_cmd(argv, NULL, &out, 1);
	unlink(archive);
	if (rc != 0) {
		snprintf(err, errlen, "tar: %s", out ? out : "?");
		free(out);
		rm_rf(dest);
		return -1;
	}
	free(out);
	char jp[PATH_MAX];
	snprintf(jp, sizeof(jp), "%s/bin/java", dest);
	int m = 0;
	if (java_probe(jp, &m, NULL, 0) < 0) {
		snprintf(err, errlen, "%s ?", jp);
		return -1;
	}
	sstrcpy(out_path, outlen, jp);
	JavaInstall *dummy;
	java_detect(&dummy, 1);
	return 0;
}
