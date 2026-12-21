/* Tests unitaires de mcsm (fonctions sans réseau ni interface). */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../src/config.h"
#include "../src/firewall.h"
#include "../src/i18n.h"
#include "../src/java.h"
#include "../src/players.h"
#include "../src/rcon.h"
#include "../src/server.h"
#include "../src/sources.h"

static int g_fail, g_pass;
#define CHECK(cond)                                                                                                    \
	do {                                                                                                           \
		if (cond) {                                                                                            \
			g_pass++;                                                                                      \
		} else {                                                                                               \
			g_fail++;                                                                                      \
			printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);                                       \
		}                                                                                                      \
	} while (0)

static void touch(const char *dir, const char *rel)
{
	char p[PATH_MAX];
	snprintf(p, sizeof(p), "%s/%s", dir, rel);
	char d[PATH_MAX];
	sstrcpy(d, sizeof(d), p);
	*strrchr(d, '/') = '\0';
	mkdir_p(d, 0755);
	write_file(p, "x\n", 2, 0644);
}

int main(void)
{
	char tmpl[] = "/tmp/mcsm-unit-XXXXXX";
	char *home = mkdtemp(tmpl);
	setenv("MCSM_HOME", home, 1);
	config_init();
	i18n_set("fr");

	/* --- réponse de "list" --- */
	PlayerList pl;
	CHECK(players_parse_list("There are 2 of a max of 20 players online: Alice, Bob", &pl) == 0);
	CHECK(pl.online == 2 && pl.max == 20 && pl.n == 2 && !strcmp(pl.names[1], "Bob"));
	CHECK(players_parse_list("There are 0 of a max of 10 players online: ", &pl) == 0);
	CHECK(pl.online == 0 && pl.max == 10 && pl.n == 0);
	CHECK(players_parse_list("There are 1/8 players online:\nSteve", &pl) == 0);
	CHECK(pl.online == 1 && pl.max == 8 && pl.n == 1 && !strcmp(pl.names[0], "Steve"));
	CHECK(players_parse_list("Unknown command", &pl) < 0);

	/* --- versions --- */
	CHECK(version_cmp("1.20.1", "1.20.10") < 0);
	CHECK(version_cmp("1.21", "1.20.6") > 0);
	CHECK(version_cmp("1.20.1", "1.20.1") == 0);
	CHECK(java_required_for_mc("1.21.4") == 21);
	CHECK(java_required_for_mc("1.20.5") == 21);
	CHECK(java_required_for_mc("1.20.4") == 17);
	CHECK(java_required_for_mc("1.18.2") == 17);
	CHECK(java_required_for_mc("1.17.1") == 16);
	CHECK(java_required_for_mc("1.16.5") == 8);
	CHECK(java_required_for_mc("1.12.2") == 8);

	/* --- couleurs Minecraft --- */
	char col[] = "\xc2\xa7" "aVert \xc2\xa7lgras\xc2\xa7r fin";
	strip_mc_colors(col);
	CHECK(!strcmp(col, "Vert gras fin"));

	/* --- détection du lancement Forge --- */
	char d[PATH_MAX], launch[PATH_MAX];
	snprintf(d, sizeof(d), "%s/forge-new", home);
	touch(d, "libraries/net/minecraftforge/forge/1.20.1-47.3.0/unix_args.txt");
	CHECK(forge_detect_launch(d, "1.20.1", "47.3.0", launch, sizeof(launch)) == 0);
	CHECK(!strcmp(launch, "args:libraries/net/minecraftforge/forge/1.20.1-47.3.0/unix_args.txt"));

	snprintf(d, sizeof(d), "%s/forge-runsh", home);
	mkdir_p(d, 0755);
	char p[PATH_MAX];
	snprintf(p, sizeof(p), "%s/run.sh", d);
	const char *runsh = "#!/bin/sh\njava @user_jvm_args.txt @libraries/net/minecraftforge/forge/1.21-51.0.1/unix_args.txt \"$@\"\n";
	write_file(p, runsh, strlen(runsh), 0755);
	CHECK(forge_detect_launch(d, "1.21", "51.0.0", launch, sizeof(launch)) == 0);
	CHECK(!strcmp(launch, "args:libraries/net/minecraftforge/forge/1.21-51.0.1/unix_args.txt"));

	snprintf(d, sizeof(d), "%s/forge-old", home);
	touch(d, "forge-1.12.2-14.23.5.2859-installer.jar");
	touch(d, "forge-1.12.2-14.23.5.2859.jar");
	CHECK(forge_detect_launch(d, "1.12.2", "14.23.5.2859", launch, sizeof(launch)) == 0);
	CHECK(!strcmp(launch, "jar:forge-1.12.2-14.23.5.2859.jar"));

	snprintf(d, sizeof(d), "%s/forge-none", home);
	touch(d, "forge-1.12.2-installer.jar");
	CHECK(forge_detect_launch(d, "1.12.2", "x", launch, sizeof(launch)) < 0);

	/* --- script de lancement --- */
	Server s;
	server_defaults(&s, "unit");
	mkdir_p(s.dir, 0755);
	sstrcpy(s.java, sizeof(s.java), "/opt/my java/bin/java");
	s.memory_mb = 4096;
	sstrcpy(s.launch, sizeof(s.launch), "args:libraries/net/minecraftforge/forge/1.20.1-47.3.0/unix_args.txt");
	touch(s.dir, "user_jvm_args.txt");
	CHECK(server_write_start_script(&s) == 0);
	snprintf(p, sizeof(p), "%s/mcsm-start.sh", s.dir);
	char *sc = read_file(p, NULL);
	CHECK(sc && strstr(sc, "exec '/opt/my java/bin/java' -Xms2048M -Xmx4096M"));
	CHECK(sc && strstr(sc, "@user_jvm_args.txt @libraries/net/minecraftforge/forge/1.20.1-47.3.0/unix_args.txt nogui"));
	free(sc);
	sstrcpy(s.launch, sizeof(s.launch), "jar:it's.jar");
	server_write_start_script(&s);
	sc = read_file(p, NULL);
	CHECK(sc && strstr(sc, "-jar 'it'\\''s.jar' nogui"));
	free(sc);

	/* --- server.properties : commentaires conservés, RCON forcé --- */
	snprintf(p, sizeof(p), "%s/server.properties", s.dir);
	const char *props = "#Minecraft server properties\n#date\nmotd=Mon serveur\nserver-port=1234\nenable-rcon=false\n";
	write_file(p, props, strlen(props), 0644);
	s.port = 25570;
	s.rcon_port = 35570;
	sstrcpy(s.rcon_password, sizeof(s.rcon_password), "secret");
	CHECK(server_sync_properties(&s) == 0);
	char *pr = read_file(p, NULL);
	CHECK(pr && str_starts(pr, "#Minecraft server properties\n#date\nmotd=Mon serveur\n"));
	CHECK(pr && strstr(pr, "server-port=25570\n") && strstr(pr, "enable-rcon=true\n"));
	CHECK(pr && strstr(pr, "rcon.port=35570\n") && strstr(pr, "rcon.password=secret\n"));
	free(pr);

	/* --- sauvegarde / rechargement de mcsm.conf --- */
	s.autorestart = 0;
	sstrcpy(s.backup_schedule, sizeof(s.backup_schedule), "daily");
	CHECK(server_save(&s) == 0);
	Server t;
	CHECK(server_load("unit", &t) == 0);
	CHECK(t.port == 25570 && t.memory_mb == 4096 && !t.autorestart && !strcmp(t.backup_schedule, "daily"));
	CHECK(!strcmp(t.java, "/opt/my java/bin/java"));
	CHECK(server_load("../etc", &t) < 0);

	/* --- pare-feu : listes de ports, règles, ports SSH --- */
	FwPorts fp = {0};
	fw_add(&fp, 25566, 0);
	fw_add(&fp, 22, 0);
	fw_add(&fp, 25566, 0);
	fw_add(&fp, 70000, 0);
	fw_add(&fp, 19132, 1);
	char fl[256];
	fw_format_list(fp.tcp, fp.ntcp, fl, sizeof(fl));
	CHECK(!strcmp(fl, "22,25566") && fp.nudp == 1);
	FwPorts fq = {0};
	fw_parse_list("25566, 22 ,x,0", fq.tcp, &fq.ntcp, FW_MAX_PORTS);
	fw_add(&fq, 19132, 1);
	CHECK(fw_equal(&fp, &fq));
	char *rs = fw_ruleset(&fp);
	CHECK(str_starts(rs, "# mcsm-firewall tcp=22,25566 udp=19132\n"));
	CHECK(strstr(rs, "policy drop;") && strstr(rs, "tcp dport { 22,25566 } accept"));
	CHECK(strstr(rs, "udp dport { 19132 } accept") && strstr(rs, "ct state established,related accept"));
	CHECK(strstr(rs, "delete table inet mcsm\ntable inet mcsm {"));
	free(rs);
	snprintf(p, sizeof(p), "%s/sshd_config", home);
	const char *sshd = "# Port 9999\n  Port 2222\nPort\t2223\nPasswordAuthentication no\n";
	write_file(p, sshd, strlen(sshd), 0644);
	setenv("MCSM_SSHD_CONFIG", p, 1);
	unsetenv("SSH_CONNECTION");
	FwPorts sp = {0};
	fw_ssh_ports(&sp);
	CHECK(sp.ntcp == 2 && sp.tcp[0] == 2222 && sp.tcp[1] == 2223);
	setenv("SSH_CONNECTION", "192.168.1.10 51000 192.168.1.20 2200", 1);
	memset(&sp, 0, sizeof(sp));
	fw_ssh_ports(&sp);
	CHECK(sp.ntcp == 3 && sp.tcp[0] == 2200);
	setenv("MCSM_SSHD_CONFIG", "/nonexistent", 1);
	unsetenv("SSH_CONNECTION");
	memset(&sp, 0, sizeof(sp));
	fw_ssh_ports(&sp);
	CHECK(sp.ntcp == 1 && sp.tcp[0] == 22);

	rm_rf(home);
	printf("Tests unitaires : %d OK, %d échec(s)\n", g_pass, g_fail);
	return g_fail ? 1 : 0;
}
