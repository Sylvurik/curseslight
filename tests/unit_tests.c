/* Tests unitaires de curseslight (fonctions sans réseau ni interface). */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../src/config.h"
#include "../src/firewall.h"
#include "../src/hash.h"
#include "../src/modpack.h"
#include "../src/mods.h"
#include "../src/zip.h"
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

#include <locale.h>
int main(void)
{
	setlocale(LC_ALL, "C.UTF-8");
	char tmpl[] = "/tmp/curseslight-unit-XXXXXX";
	char *home = mkdtemp(tmpl);
	setenv("CURSESLIGHT_HOME", home, 1);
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
	snprintf(p, sizeof(p), "%s/curseslight-start.sh", s.dir);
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

	/* --- sauvegarde / rechargement de curseslight.conf --- */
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
	CHECK(str_starts(rs, "# curseslight-firewall tcp=22,25566 udp=19132\n"));
	CHECK(strstr(rs, "policy drop;") && strstr(rs, "tcp dport { 22,25566 } accept"));
	CHECK(strstr(rs, "udp dport { 19132 } accept") && strstr(rs, "ct state established,related accept"));
	CHECK(strstr(rs, "delete table inet curseslight\ntable inet curseslight {"));
	free(rs);
	snprintf(p, sizeof(p), "%s/sshd_config", home);
	const char *sshd = "# Port 9999\n  Port 2222\nPort\t2223\nPasswordAuthentication no\n";
	write_file(p, sshd, strlen(sshd), 0644);
	setenv("CSL_SSHD_CONFIG", p, 1);
	unsetenv("SSH_CONNECTION");
	FwPorts sp = {0};
	fw_ssh_ports(&sp);
	CHECK(sp.ntcp == 2 && sp.tcp[0] == 2222 && sp.tcp[1] == 2223);
	setenv("SSH_CONNECTION", "192.168.1.10 51000 192.168.1.20 2200", 1);
	memset(&sp, 0, sizeof(sp));
	fw_ssh_ports(&sp);
	CHECK(sp.ntcp == 3 && sp.tcp[0] == 2200);
	setenv("CSL_SSHD_CONFIG", "/nonexistent", 1);
	unsetenv("SSH_CONNECTION");
	memset(&sp, 0, sizeof(sp));
	fw_ssh_ports(&sp);
	CHECK(sp.ntcp == 1 && sp.tcp[0] == 22);

	/* --- NeoForge : version de Minecraft --- */
	char mcv[32];
	CHECK(neoforge_mc_of("21.1.77", mcv, sizeof(mcv)) == 0 && !strcmp(mcv, "1.21.1"));
	CHECK(neoforge_mc_of("21.0.3-beta", mcv, sizeof(mcv)) == 0 && !strcmp(mcv, "1.21"));
	CHECK(neoforge_mc_of("20.4.237", mcv, sizeof(mcv)) == 0 && !strcmp(mcv, "1.20.4"));
	CHECK(neoforge_mc_of("26.4.1.4-beta", mcv, sizeof(mcv)) == 0 && !strcmp(mcv, "26.4.1"));
	CHECK(neoforge_mc_of("26.4.0.34-beta", mcv, sizeof(mcv)) == 0 && !strcmp(mcv, "26.4"));
	CHECK(neoforge_mc_of("0.25w14craftmine.3-beta", mcv, sizeof(mcv)) < 0);

	/* --- SHA-512 --- */
	char h512[129];
	sha512_hex("abc", 3, h512);
	CHECK(str_starts(h512, "ddaf35a193617aba") && str_ends(h512, "a54ca49f"));

	/* --- zip : écriture puis relecture --- */
	char zp[PATH_MAX], big[20000];
	for (size_t i = 0; i < sizeof(big); i++)
		big[i] = (char)('a' + i % 7);
	snprintf(zp, sizeof(zp), "%s/t.zip", home);
	ZipWriter zw;
	CHECK(zipw_open(&zw, zp) == 0);
	CHECK(zipw_add(&zw, "dir/big.txt", big, sizeof(big)) == 0);
	CHECK(zipw_add(&zw, "petit.txt", "été", strlen("été")) == 0);
	CHECK(zipw_close(&zw) == 0);
	Zip zr;
	CHECK(zip_open(&zr, zp) == 0 && zr.n == 2);
	size_t zl = 0;
	char *zd = zip_read(&zr, zip_find(&zr, "dir/big.txt"), &zl);
	CHECK(zd && zl == sizeof(big) && !memcmp(zd, big, sizeof(big)));
	free(zd);
	zd = zip_read(&zr, zip_find(&zr, "petit.txt"), NULL);
	CHECK(zd && !strcmp(zd, "été"));
	free(zd);
	snprintf(p, sizeof(p), "%s/extrait/a/b.txt", home);
	CHECK(zip_extract(&zr, zip_find(&zr, "dir/big.txt"), p) == 0 && file_size(p) == (long long)sizeof(big));
	zip_close(&zr);
	CHECK(zip_safe_path("mods/a.jar") && zip_safe_path("config/x/y.toml"));
	CHECK(!zip_safe_path("../etc/passwd") && !zip_safe_path("/etc/passwd") && !zip_safe_path("a/../../b"));
	CHECK(!zip_safe_path("c:\\x") && !zip_safe_path(""));

	/* --- métadonnées de jars de mods --- */
	snprintf(zp, sizeof(zp), "%s/client.jar", home);
	zipw_open(&zw, zp);
	const char *fmj = "{\"schemaVersion\":1,\"id\":\"x\",\"name\":\"Mon Shader\",\"version\":\"1.2\",\"environment\":\"client\"}";
	zipw_add(&zw, "fabric.mod.json", fmj, strlen(fmj));
	zipw_close(&zw);
	ModInfo mi;
	memset(&mi, 0, sizeof(mi));
	mod_read_jar_meta(zp, &mi);
	CHECK(!strcmp(mi.jar_name, "Mon Shader") && !strcmp(mi.jar_version, "1.2") && mi.jar_client_only);
	snprintf(zp, sizeof(zp), "%s/forge.jar", home);
	zipw_open(&zw, zp);
	const char *toml = "modLoader=\"javafml\"\n[[mods]]\nmodId=\"truc\"\nversion=\"${file.jarVersion}\"\ndisplayName=\"Truc Mod\"\n";
	const char *mf = "Manifest-Version: 1.0\r\nImplementation-Version: 3.4.5\r\n";
	zipw_add(&zw, "META-INF/neoforge.mods.toml", toml, strlen(toml));
	zipw_add(&zw, "META-INF/MANIFEST.MF", mf, strlen(mf));
	zipw_close(&zw);
	memset(&mi, 0, sizeof(mi));
	mod_read_jar_meta(zp, &mi);
	CHECK(!strcmp(mi.jar_name, "Truc Mod") && !strcmp(mi.jar_version, "3.4.5") && !mi.jar_client_only);

	/* --- analyse de modpacks --- */
	char perr[256];
	PackInfo pi;
	snprintf(zp, sizeof(zp), "%s/pack.mrpack", home);
	zipw_open(&zw, zp);
	const char *idx = "{\"formatVersion\":1,\"game\":\"minecraft\",\"versionId\":\"2.0\",\"name\":\"Mon Pack\","
			  "\"files\":[{\"path\":\"mods/a.jar\",\"env\":{\"client\":\"required\",\"server\":\"required\"}},"
			  "{\"path\":\"mods/shader.jar\",\"env\":{\"client\":\"required\",\"server\":\"unsupported\"}},"
			  "{\"path\":\"mods/b.jar\"}],"
			  "\"dependencies\":{\"minecraft\":\"1.21.1\",\"neoforge\":\"21.1.77\"}}";
	zipw_add(&zw, "modrinth.index.json", idx, strlen(idx));
	zipw_close(&zw);
	CHECK(modpack_inspect(zp, &pi, perr, sizeof(perr)) == 0);
	CHECK(pi.kind == PACK_MRPACK && !strcmp(pi.type, "neoforge") && !strcmp(pi.mc, "1.21.1"));
	CHECK(!strcmp(pi.loader, "21.1.77") && pi.nfiles == 3 && pi.nserver == 2 && !strcmp(pi.name, "Mon Pack"));

	snprintf(zp, sizeof(zp), "%s/serverpack.zip", home);
	zipw_open(&zw, zp);
	zipw_add(&zw, "ATM10-Server/variables.txt", "MINECRAFT_VERSION=1.21.1\nLOADER_TYPE=NeoForge\nLOADER_VERSION=21.1.90\n", 68);
	zipw_add(&zw, "ATM10-Server/mods/a.jar", "x", 1);
	zipw_close(&zw);
	CHECK(modpack_inspect(zp, &pi, perr, sizeof(perr)) == 0);
	CHECK(pi.kind == PACK_ZIP && !strcmp(pi.prefix, "ATM10-Server/") && !strcmp(pi.name, "ATM10-Server"));
	CHECK(!strcmp(pi.type, "neoforge") && !strcmp(pi.mc, "1.21.1") && !strcmp(pi.loader, "21.1.90") && !pi.preinstalled);

	snprintf(zp, sizeof(zp), "%s/forgepack.zip", home);
	zipw_open(&zw, zp);
	zipw_add(&zw, "forge-1.20.1-47.3.0-installer.jar", "x", 1);
	zipw_add(&zw, "mods/a.jar", "x", 1);
	zipw_close(&zw);
	CHECK(modpack_inspect(zp, &pi, perr, sizeof(perr)) == 0);
	CHECK(!strcmp(pi.type, "forge") && !strcmp(pi.mc, "1.20.1") && !strcmp(pi.loader, "47.3.0") && !pi.prefix[0]);

	snprintf(zp, sizeof(zp), "%s/neopre.zip", home);
	zipw_open(&zw, zp);
	zipw_add(&zw, "libraries/net/neoforged/neoforge/21.1.77/unix_args.txt", "x", 1);
	zipw_add(&zw, "run.sh", "x", 1);
	zipw_close(&zw);
	CHECK(modpack_inspect(zp, &pi, perr, sizeof(perr)) == 0);
	CHECK(!strcmp(pi.type, "neoforge") && !strcmp(pi.mc, "1.21.1") && pi.preinstalled);

	/* --- utilitaires d'affichage --- */
	CHECK(utf8_width("été") == 3 && !strcmp(upad("é", 3), "é  "));
	char sl[] = "ligne\nsuite\tfin";
	sanitize_line(sl);
	CHECK(!strcmp(sl, "ligne suite fin"));

	rm_rf(home);
	printf("Tests unitaires : %d OK, %d échec(s)\n", g_pass, g_fail);
	return g_fail ? 1 : 0;
}
