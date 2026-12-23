/* curseslight - gestionnaire de serveurs Minecraft
 * install.c : installation d'un nouveau serveur.
 */
#define _GNU_SOURCE
#include "install.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "i18n.h"
#include "service.h"
#include "sources.h"

static int make_dir(Server *s, char *err, size_t errlen)
{
	if (mkdir_p(s->dir, 0755) < 0) {
		snprintf(err, errlen, "%s: %s", s->dir, strerror(errno));
		return -1;
	}
	return 0;
}

int install_vanilla(Server *s, const char *jar_url, const char *sha1, const InstallUI *ui, char *err, size_t errlen)
{
	if (make_dir(s, err, errlen) < 0)
		return -1;
	char dest[PATH_MAX], label[128];
	snprintf(dest, sizeof(dest), "%s/server.jar", s->dir);
	snprintf(label, sizeof(label), "Minecraft %s server.jar", s->mc_version);
	if (dl_to_file(jar_url, dest, ui ? ui->progress : NULL, label, err, errlen) < 0)
		return -1;
	if (verify_sha1(dest, sha1) < 0) {
		snprintf(err, errlen, "%s", _(M_ERR_SHA1));
		return -1;
	}
	sstrcpy(s->type, sizeof(s->type), "vanilla");
	sstrcpy(s->launch, sizeof(s->launch), "jar:server.jar");
	return 0;
}

int install_forge(Server *s, const InstallUI *ui, char *err, size_t errlen)
{
	if (make_dir(s, err, errlen) < 0)
		return -1;
	char inst[PATH_MAX], log[PATH_MAX], label[128];
	snprintf(inst, sizeof(inst), "%s/forge-installer.jar", s->dir);
	snprintf(log, sizeof(log), "%s/forge-installer.log", s->dir);
	snprintf(label, sizeof(label), "Forge %s-%s installer", s->mc_version, s->loader_version);
	if (forge_download_installer(s->mc_version, s->loader_version, inst, ui ? ui->progress : NULL, label, err,
				     errlen) < 0)
		return -1;
	const char *argv[] = {s->java, "-jar", "forge-installer.jar", "--installServer", NULL};
	install_run_fn run = ui && ui->run ? ui->run : install_run_plain;
	int rc = run(_(M_FORGE_INSTALLING), argv, s->dir, log);
	if (rc != 0) {
		snprintf(err, errlen, _(M_ERR_FORGE_INSTALL), rc, log);
		return -1;
	}
	if (forge_detect_launch(s->dir, s->mc_version, s->loader_version, s->launch, sizeof(s->launch)) < 0) {
		snprintf(err, errlen, _(M_ERR_FORGE_LAUNCH), s->dir);
		return -1;
	}
	unlink(inst);
	sstrcpy(s->type, sizeof(s->type), "forge");
	return 0;
}

int install_neoforge(Server *s, const InstallUI *ui, char *err, size_t errlen)
{
	if (make_dir(s, err, errlen) < 0)
		return -1;
	char inst[PATH_MAX], log[PATH_MAX], label[128];
	snprintf(inst, sizeof(inst), "%s/neoforge-installer.jar", s->dir);
	snprintf(log, sizeof(log), "%s/neoforge-installer.log", s->dir);
	snprintf(label, sizeof(label), "NeoForge %s installer", s->loader_version);
	if (neoforge_download_installer(s->loader_version, inst, ui ? ui->progress : NULL, label, err, errlen) < 0)
		return -1;
	const char *argv[] = {s->java, "-jar", "neoforge-installer.jar", "--install-server", ".", NULL};
	install_run_fn run = ui && ui->run ? ui->run : install_run_plain;
	int rc = run(_(M_NEOFORGE_INSTALLING), argv, s->dir, log);
	if (rc != 0) {
		snprintf(err, errlen, _(M_ERR_FORGE_INSTALL), rc, log);
		return -1;
	}
	char maven[256];
	snprintf(maven, sizeof(maven), "net/neoforged/neoforge/%s", s->loader_version);
	if (installer_detect_launch(s->dir, maven, s->launch, sizeof(s->launch)) < 0) {
		snprintf(err, errlen, _(M_ERR_FORGE_LAUNCH), s->dir);
		return -1;
	}
	unlink(inst);
	char jl[PATH_MAX];
	snprintf(jl, sizeof(jl), "%s.log", inst); /* journal créé par l'installeur à côté du jar */
	unlink(jl);
	sstrcpy(s->type, sizeof(s->type), "neoforge");
	return 0;
}

int install_fabric(Server *s, const InstallUI *ui, char *err, size_t errlen)
{
	if (make_dir(s, err, errlen) < 0)
		return -1;
	char inst[64] = "";
	char loader[48];
	if (fabric_latest(loader, sizeof(loader), inst, sizeof(inst), err, errlen) < 0)
		return -1;
	if (!s->loader_version[0])
		sstrcpy(s->loader_version, sizeof(s->loader_version), loader);
	char dest[PATH_MAX], label[128];
	snprintf(dest, sizeof(dest), "%s/fabric-server-launch.jar", s->dir);
	snprintf(label, sizeof(label), "Fabric %s (Minecraft %s)", s->loader_version, s->mc_version);
	if (fabric_download_server(s->mc_version, s->loader_version, inst, dest, ui ? ui->progress : NULL, label, err,
				   errlen) < 0)
		return -1;
	/* Le lanceur télécharge server.jar et les bibliothèques au premier démarrage. */
	sstrcpy(s->type, sizeof(s->type), "fabric");
	sstrcpy(s->launch, sizeof(s->launch), "jar:fabric-server-launch.jar");
	return 0;
}

int install_loader(Server *s, const InstallUI *ui, char *err, size_t errlen)
{
	if (!strcmp(s->type, "forge"))
		return install_forge(s, ui, err, errlen);
	if (!strcmp(s->type, "neoforge"))
		return install_neoforge(s, ui, err, errlen);
	if (!strcmp(s->type, "fabric"))
		return install_fabric(s, ui, err, errlen);
	/* vanilla : chercher le jar de cette version chez Mojang */
	McVersion *v;
	int n, rc = -1;
	if (mojang_versions(&v, &n, err, errlen) < 0)
		return -1;
	for (int i = 0; i < n; i++)
		if (!strcmp(v[i].id, s->mc_version)) {
			char url[512], sha1[64];
			int java;
			if (mojang_server_info(&v[i], url, sizeof(url), sha1, sizeof(sha1), &java, err, errlen) == 0)
				rc = install_vanilla(s, url, sha1, ui, err, errlen);
			free(v);
			return rc;
		}
	free(v);
	snprintf(err, errlen, "Minecraft %s ?", s->mc_version);
	return -1;
}

int install_custom(Server *s, const char *src_jar, char *err, size_t errlen)
{
	if (!file_exists(src_jar)) {
		snprintf(err, errlen, "%s: %s", src_jar, _(M_ERR_JAR));
		return -1;
	}
	if (make_dir(s, err, errlen) < 0)
		return -1;
	const char *base = strrchr(src_jar, '/');
	base = base ? base + 1 : src_jar;
	char dest[PATH_MAX];
	snprintf(dest, sizeof(dest), "%s/%s", s->dir, base);
	if (copy_file(src_jar, dest, 0644) < 0) {
		snprintf(err, errlen, "%s: %s", dest, strerror(errno));
		return -1;
	}
	sstrcpy(s->type, sizeof(s->type), "custom");
	snprintf(s->launch, sizeof(s->launch), "jar:%s", base);
	return 0;
}

int install_finish(Server *s, char *err, size_t errlen)
{
	if (!s->rcon_password[0])
		random_password(s->rcon_password, 33);
	if (server_accept_eula(s) < 0 || server_save(s) < 0 || server_sync_properties(s) < 0 ||
	    server_write_start_script(s) < 0) {
		snprintf(err, errlen, "%s: %s", s->dir, strerror(errno));
		return -1;
	}
	return svc_install(s, err, errlen);
}

int install_run_plain(const char *title, const char *const argv[], const char *cwd, const char *logfile)
{
	printf("%s\n", title);
	fflush(stdout);
	/* Sortie recopiée dans le terminal et dans le journal. */
	int pfd[2];
	if (pipe(pfd) < 0)
		return -1;
	pid_t pid = fork();
	if (pid < 0)
		return -1;
	if (pid == 0) {
		close(pfd[0]);
		dup2(pfd[1], 1);
		dup2(pfd[1], 2);
		close(pfd[1]);
		if (cwd && chdir(cwd) < 0)
			_exit(127);
		execvp(argv[0], (char *const *)argv);
		_exit(127);
	}
	close(pfd[1]);
	FILE *log = fopen(logfile, "w");
	char buf[4096];
	ssize_t r;
	while ((r = read(pfd[0], buf, sizeof(buf))) > 0) {
		fwrite(buf, 1, (size_t)r, stdout);
		fflush(stdout);
		if (log)
			fwrite(buf, 1, (size_t)r, log);
	}
	close(pfd[0]);
	if (log)
		fclose(log);
	int st;
	waitpid(pid, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
