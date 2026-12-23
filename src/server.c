/* curseslight - gestionnaire de serveurs Minecraft
 * server.c : configuration d'un serveur Minecraft géré par curseslight.
 */
#define _GNU_SOURCE
#include "server.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "config.h"

void server_defaults(Server *s, const char *name)
{
	memset(s, 0, sizeof(*s));
	sstrcpy(s->name, sizeof(s->name), name);
	snprintf(s->dir, sizeof(s->dir), "%s/%s", g_paths.servers, name);
	sstrcpy(s->type, sizeof(s->type), "vanilla");
	sstrcpy(s->launch, sizeof(s->launch), "jar:server.jar");
	sstrcpy(s->java, sizeof(s->java), g_conf.default_java[0] ? g_conf.default_java : "java");
	s->memory_mb = 2048;
	s->port = 25565;
	s->rcon_port = 35565;
	s->autorestart = 1;
	s->autostart = 0;
	sstrcpy(s->backup_schedule, sizeof(s->backup_schedule), "off");
	s->backup_keep = g_conf.backup_keep;
}

static void conf_path(const char *name, char *out, size_t len)
{
	snprintf(out, len, "%s/%s/curseslight.conf", g_paths.servers, name);
}

/* Ancien nom du fichier de configuration (mcsm) */
static void legacy_conf_path(const char *name, char *out, size_t len)
{
	snprintf(out, len, "%s/%s/mcsm.conf", g_paths.servers, name);
}

int server_exists(const char *name)
{
	char p[PATH_MAX];
	conf_path(name, p, sizeof(p));
	if (file_exists(p))
		return 1;
	legacy_conf_path(name, p, sizeof(p));
	return file_exists(p);
}

int server_load(const char *name, Server *s)
{
	if (!valid_name(name))
		return -1;
	char p[PATH_MAX], old[PATH_MAX];
	conf_path(name, p, sizeof(p));
	legacy_conf_path(name, old, sizeof(old));
	if (!file_exists(p) && file_exists(old))
		rename(old, p); /* migration depuis mcsm */
	KV kv;
	kv_init(&kv);
	if (kv_load(&kv, p) < 0)
		return -1;
	server_defaults(s, name);
	sstrcpy(s->type, sizeof(s->type), kv_get(&kv, "type", s->type));
	sstrcpy(s->mc_version, sizeof(s->mc_version), kv_get(&kv, "mc_version", ""));
	sstrcpy(s->loader_version, sizeof(s->loader_version), kv_get(&kv, "loader_version", ""));
	sstrcpy(s->launch, sizeof(s->launch), kv_get(&kv, "launch", s->launch));
	sstrcpy(s->java, sizeof(s->java), kv_get(&kv, "java", s->java));
	s->memory_mb = kv_get_int(&kv, "memory_mb", s->memory_mb);
	sstrcpy(s->jvm_args, sizeof(s->jvm_args), kv_get(&kv, "jvm_args", ""));
	s->port = kv_get_int(&kv, "port", s->port);
	s->rcon_port = kv_get_int(&kv, "rcon_port", s->port + 10000);
	sstrcpy(s->rcon_password, sizeof(s->rcon_password), kv_get(&kv, "rcon_password", ""));
	s->autorestart = kv_get_int(&kv, "autorestart", 1);
	s->autostart = kv_get_int(&kv, "autostart", 0);
	sstrcpy(s->backup_schedule, sizeof(s->backup_schedule), kv_get(&kv, "backup_schedule", "off"));
	s->backup_keep = kv_get_int(&kv, "backup_keep", g_conf.backup_keep);
	kv_free(&kv);
	if (!s->rcon_password[0]) {
		random_password(s->rcon_password, 33);
		server_save(s);
	}
	return 0;
}

int server_save(const Server *s)
{
	char p[PATH_MAX];
	conf_path(s->name, p, sizeof(p));
	KV kv;
	kv_init(&kv);
	if (kv_load(&kv, p) < 0)
		kv_set(&kv, NULL, "# Configuration curseslight de ce serveur (modifiable depuis l'interface)");
	kv_set(&kv, "type", s->type);
	kv_set(&kv, "mc_version", s->mc_version);
	kv_set(&kv, "loader_version", s->loader_version);
	kv_set(&kv, "launch", s->launch);
	kv_set(&kv, "java", s->java);
	kv_set_int(&kv, "memory_mb", s->memory_mb);
	kv_set(&kv, "jvm_args", s->jvm_args);
	kv_set_int(&kv, "port", s->port);
	kv_set_int(&kv, "rcon_port", s->rcon_port);
	kv_set(&kv, "rcon_password", s->rcon_password);
	kv_set_int(&kv, "autorestart", s->autorestart);
	kv_set_int(&kv, "autostart", s->autostart);
	kv_set(&kv, "backup_schedule", s->backup_schedule);
	kv_set_int(&kv, "backup_keep", s->backup_keep);
	int rc = kv_save(&kv, p);
	chmod(p, 0600); /* contient le mot de passe RCON */
	kv_free(&kv);
	return rc;
}

static int cmp_server(const void *a, const void *b)
{
	return strcmp(((const Server *)a)->name, ((const Server *)b)->name);
}

int server_list(Server **out)
{
	*out = NULL;
	DIR *d = opendir(g_paths.servers);
	if (!d)
		return 0;
	int n = 0, cap = 0;
	Server *v = NULL;
	struct dirent *e;
	while ((e = readdir(d))) {
		if (e->d_name[0] == '.' || !valid_name(e->d_name) || !server_exists(e->d_name))
			continue;
		if (n == cap) {
			cap = cap ? cap * 2 : 8;
			v = xrealloc(v, sizeof(Server) * (size_t)cap);
		}
		if (server_load(e->d_name, &v[n]) == 0)
			n++;
	}
	closedir(d);
	if (n)
		qsort(v, (size_t)n, sizeof(Server), cmp_server);
	*out = v;
	return n;
}

int server_port_taken(int port, const char *exclude)
{
	Server *v;
	int n = server_list(&v);
	int taken = 0;
	for (int i = 0; i < n && !taken; i++) {
		if (exclude && !strcmp(v[i].name, exclude))
			continue;
		if (v[i].port == port || v[i].rcon_port == port)
			taken = 1;
	}
	free(v);
	return taken;
}

int server_alloc_port(const char *exclude)
{
	for (int p = g_conf.base_port; p < g_conf.base_port + 1000; p++) {
		if (server_port_taken(p, exclude) || server_port_taken(p + 10000, exclude))
			continue;
		if (!port_is_free(p) || !port_is_free(p + 10000))
			continue;
		return p;
	}
	return g_conf.base_port;
}

int server_accept_eula(const Server *s)
{
	char p[PATH_MAX];
	snprintf(p, sizeof(p), "%s/eula.txt", s->dir);
	const char *txt = "# Accepted through curseslight by the server owner (https://aka.ms/MinecraftEULA)\neula=true\n";
	return write_file(p, txt, strlen(txt), 0644);
}

int server_sync_properties(const Server *s)
{
	char p[PATH_MAX];
	snprintf(p, sizeof(p), "%s/server.properties", s->dir);
	KV kv;
	kv_init(&kv);
	if (kv_load(&kv, p) < 0) {
		kv_set(&kv, NULL, "#Minecraft server properties (created by curseslight)");
		kv_set(&kv, "motd", s->name);
	}
	kv_set_int(&kv, "server-port", s->port);
	kv_set(&kv, "enable-rcon", "true");
	kv_set_int(&kv, "rcon.port", s->rcon_port);
	kv_set(&kv, "rcon.password", s->rcon_password);
	kv_set(&kv, "broadcast-rcon-to-ops", "false");
	int rc = kv_save(&kv, p);
	chmod(p, 0600);
	kv_free(&kv);
	return rc;
}

/* Entoure une chaîne d'apostrophes pour sh. */
static void sh_quote(char *out, size_t len, const char *s)
{
	size_t o = 0;
	if (o < len - 1)
		out[o++] = '\'';
	for (; *s && o < len - 5; s++) {
		if (*s == '\'') {
			memcpy(out + o, "'\\''", 4);
			o += 4;
		} else {
			out[o++] = *s;
		}
	}
	if (o < len - 1)
		out[o++] = '\'';
	out[o] = '\0';
}

int server_write_start_script(const Server *s)
{
	char java[PATH_MAX + 16], target[PATH_MAX + 16], buf[8192];
	sh_quote(java, sizeof(java), s->java);
	int xms = s->memory_mb / 2 < 512 ? s->memory_mb : s->memory_mb / 2;
	/* "jar:fichier" ou "args:fichier" : ce qui suit le premier ":" */
	const char *what = strchr(s->launch, ':') ? strchr(s->launch, ':') + 1 : s->launch;
	sh_quote(target, sizeof(target), what);
	char launch[PATH_MAX + 64];
	if (str_starts(s->launch, "args:")) {
		char ujvm[PATH_MAX];
		snprintf(ujvm, sizeof(ujvm), "%s/user_jvm_args.txt", s->dir);
		snprintf(launch, sizeof(launch), "%s@%s", file_exists(ujvm) ? "@user_jvm_args.txt " : "", what);
	} else {
		snprintf(launch, sizeof(launch), "-jar %s", target);
	}
	int n = snprintf(buf, sizeof(buf),
			 "#!/bin/sh\n"
			 "# Généré par curseslight à chaque démarrage : ne pas modifier,\n"
			 "# changez plutôt les paramètres du serveur dans curseslight.\n"
			 "cd \"$(dirname \"$0\")\" || exit 1\n"
			 "exec %s -Xms%dM -Xmx%dM %s %s nogui\n",
			 java, xms, s->memory_mb, s->jvm_args, launch);
	char p[PATH_MAX];
	snprintf(p, sizeof(p), "%s/curseslight-start.sh", s->dir);
	return write_file(p, buf, (size_t)n, 0755);
}

void server_level_name(const Server *s, char *out, size_t len)
{
	char p[PATH_MAX];
	snprintf(p, sizeof(p), "%s/server.properties", s->dir);
	KV kv;
	kv_init(&kv);
	kv_load(&kv, p);
	const char *v = kv_get(&kv, "level-name", "world");
	sstrcpy(out, len, *v ? v : "world");
	kv_free(&kv);
}

void server_log_path(const Server *s, char *out, size_t len)
{
	snprintf(out, len, "%s/logs/latest.log", s->dir);
}

void server_backup_dir(const Server *s, char *out, size_t len)
{
	snprintf(out, len, "%s/%s", g_paths.backups, s->name);
}

int server_rcon(const Server *s, Rcon *r)
{
	return rcon_connect(r, "127.0.0.1", s->rcon_port, s->rcon_password, 3000);
}
