# curseslight

*La lumière légère des serveurs maudits.*

Le nom mêle trois idées : **curses**, pour ncurses, la bibliothèque de
l'interface en terminal ; la **malédiction**, comme les enchantements maudits
de Minecraft ; et **light**, à la fois la lumière et la légèreté (un seul
binaire en C, sans serveur web ni base de données).

Gestionnaire de serveurs Minecraft en ligne de commande, avec une interface
**ncurses**. Pensé pour une machine dédiée (par exemple un PC en DMZ derrière
une Freebox) sur laquelle tournent **plusieurs serveurs en même temps**.

- Création guidée d'un serveur : **Vanilla** (téléchargé chez Mojang),
  **Forge**, **NeoForge**, **Fabric** (installeurs officiels), **import d'un
  modpack** (`.mrpack` Modrinth ou « server pack » `.zip`) ou **jar
  personnel** (Spigot, Paper…), acceptation de l'EULA, choix de la mémoire, du
  port et de Java.
- **Mods** (serveurs Forge, NeoForge, Fabric) : recherche et installation
  depuis **Modrinth** avec les dépendances, mises à jour, activation et
  désactivation, ajout d'un `.jar`, refus des mods « client uniquement », et
  **export d'un modpack** pour que les joueurs aient les mêmes mods.
- Plusieurs serveurs sur la même machine : ports attribués automatiquement
  (25565, 25566…), un dossier par serveur.
- Les serveurs tournent en arrière-plan (**services systemd utilisateur**) :
  ils survivent à la fermeture de curseslight et à la déconnexion SSH, et peuvent
  démarrer au boot.
- **Console** : logs en direct et commandes d'administration envoyées par
  **RCON**, avec historique. On reprend la main à tout moment avec `curseslight`.
- **Infos machine** : CPU, RAM, disque, swap, charge, IP locale et IP publique,
  ainsi que RAM, CPU, joueurs et durée de fonctionnement de chaque serveur.
- **Joueurs** : connectés, whitelist, opérateurs, bannis ; expulser, bannir,
  op/deop, whitelist en une touche.
- **Sauvegardes** : à chaud (save-off / save-all / save-on), restauration,
  rotation, sauvegardes automatiques (toutes les heures, chaque jour ou chaque
  semaine) via des timers systemd.
- **Redémarrage automatique** en cas de crash.
- **Pare-feu** nftables pour une machine en DMZ : seuls SSH et les ports de
  jeu restent ouverts, avec restauration automatique en cas de problème.
- **Gestion de Java** : détection des Java installés, choix par serveur selon
  la version de Minecraft, téléchargement d'Eclipse Temurin si besoin.
- Interface en **français** et en **anglais** (touche `l`).

[Vidéo de démonstration (80 s)](docs/demo.mp4) (tournée avant le renommage)

![Tableau de bord](docs/tableau-de-bord.png)
![Console](docs/console.png)

## Installation

Dépendances (Debian / Ubuntu / Raspberry Pi OS) :

```bash
sudo apt install build-essential pkg-config libncurses-dev libcurl4-openssl-dev zlib1g-dev
```

Pour Fedora : `sudo dnf install gcc make ncurses-devel libcurl-devel zlib-devel`.
Pour Arch : `sudo pacman -S base-devel ncurses curl zlib`.

Compilation et installation :

```bash
make
make install-user        # dans ~/.local/bin (ou : sudo make install)
```

La commande s'appelle `curseslight`, avec l'alias court `csl`.

### Mise à jour depuis « mcsm » (ancien nom)

Rien à faire à la main : au premier lancement, `curseslight` reprend tout.

- Le dossier `~/.mcsm` devient `~/.curseslight`. Un lien `~/.mcsm` est
  laissé pour que les serveurs déjà lancés continuent de fonctionner.
- Les fichiers `mcsm.conf` sont renommés en `curseslight.conf`.
- Un serveur qui tourne encore sous l'ancien service `mcsm-<nom>.service`
  continue de tourner. Il passe sous `curseslight-<nom>.service` à son
  prochain arrêt ou redémarrage, sans coupure supplémentaire.
- Le pare-feu `inet mcsm` reste actif jusqu'à ce que tu appliques et
  confirmes le nouveau (`curseslight firewall apply`). Il est alors
  remplacé par `inet curseslight`.
- `make install-user` remplace l'ancienne commande `mcsm` par un lien vers
  `curseslight`, pour que tes habitudes et tes scripts continuent de
  fonctionner.

Java n'est pas obligatoire au départ : curseslight peut le télécharger (touche `j`,
puis `t`).

### Garder les serveurs allumés après déconnexion

Les serveurs sont des services systemd **utilisateur**. Pour qu'ils continuent
de tourner quand vous fermez votre session SSH, et pour qu'ils démarrent au
boot, activez une fois le « linger » :

```bash
sudo loginctl enable-linger $USER
```

curseslight affiche un avertissement tant que ce n'est pas fait. Sur une machine sans
systemd, curseslight passe en **mode direct** : les serveurs sont lancés détachés, le
redémarrage automatique fonctionne, mais pas le démarrage au boot ni les
sauvegardes programmées. Pour ces dernières, utilisez cron, par exemple
`0 4 * * * curseslight backup survie`.

## Utilisation

Lancez simplement `curseslight`.

| Écran | Touches |
|---|---|
| Tableau de bord | `Entrée` détail · `n` nouveau serveur · `s` démarrer · `x` arrêter · `r` redémarrer · `c` console · `p` joueurs · `b` sauvegardes · `f` pare-feu · `j` Java · `l` langue · `?` aide · `q` quitter |
| Détail d'un serveur | `c` console · `s`/`x`/`r` · `p` joueurs · `m` mods · `b` sauvegardes · `e` server.properties · `o` paramètres · `D` supprimer |
| Console | `Entrée` envoyer · `↑↓` historique · `PgPréc`/`PgSuiv` défiler · `F2` joueurs · `F5`/`F6`/`F7` démarrer/arrêter/redémarrer · `Échap` retour |
| Joueurs | `1`–`4` ou `←→` onglets · `k` expulser · `b` bannir · `o` op · `w` whitelist · `a` ajouter · `d` retirer · `t` activer la whitelist |
| Mods | `/` chercher sur Modrinth · `+` ajouter un `.jar` (fichier ou URL) · `espace` activer/désactiver · `d` retirer · `u` mises à jour · `e` exporter pour les joueurs |
| Sauvegardes | `n` nouvelle · `r` restaurer · `d` supprimer |

Quitter curseslight **n'arrête pas** les serveurs.

### En ligne de commande (scripts, cron, SSH)

```text
curseslight list                          liste des serveurs et leur état
curseslight status  <nom>                 code de sortie 0 si le serveur est en ligne
curseslight start | stop | restart <nom>
curseslight console <nom>                 ouvre directement la console
curseslight cmd <nom> <commande...>       ex. : curseslight cmd survie say Redémarrage dans 5 min
curseslight backup  <nom> [libellé]
curseslight backups <nom>
curseslight restore <nom> <fichier>       serveur arrêté
curseslight create  <nom> --vanilla <version|latest> | --forge <mc[-forge]> | --neoforge <mc|version>
             | --fabric <mc[:loader]> | --modpack <fichier.mrpack|.zip> | --jar <fichier>
             [--memory Mo] [--port N] [--java chemin] [--autostart] [--no-autorestart] --accept-eula
curseslight mods <nom> [list | search <texte> | add <mod|url|fichier> | remove <mod>
                 | enable <mod> | disable <mod> | update [--yes] | export]
curseslight firewall [apply|disable|allow|deny]   pare-feu (voir plus bas)
curseslight info                          infos machine (CPU, RAM, IP...)
curseslight java                          Java détectés
```

Options globales : `--lang fr|en`, `--version`.

## Mods et modpacks

![Mods](docs/mods.png)

Pour les serveurs **Forge**, **NeoForge** et **Fabric**, la touche `m` du
détail d'un serveur ouvre l'écran Mods. En ligne de commande, c'est
`curseslight mods <serveur>`.

- **Recherche sur [Modrinth](https://modrinth.com)** : les résultats sont
  filtrés sur le loader et la version de Minecraft du serveur, et seuls les
  mods utilisables côté serveur sont proposés. curseslight installe la bonne version
  et ses dépendances obligatoires (par exemple Fabric API), et vérifie
  l'empreinte de chaque fichier.
- **Mods « client uniquement »** (shaders, minimaps…) : ils sont refusés, car
  ils peuvent empêcher le serveur de démarrer.
- **Mises à jour** (`u`) : curseslight liste les nouvelles versions compatibles, puis
  les installe à ta demande.
- **Activer / désactiver** (`espace`) : le fichier est renommé en
  `.jar.disabled`, sans être supprimé.
- **Ajout manuel** (`+`) : un `.jar` local ou une URL, pour un mod absent de
  Modrinth.
- **Serveur arrêté obligatoire** : toute modification de mods demande que le
  serveur soit arrêté, puisque les mods ne sont chargés qu'au démarrage.
- **Export pour les joueurs** (`e`) : crée un modpack `.mrpack` dans
  `~/.curseslight/exports/`. Dans **Prism Launcher** (« Ajouter une instance »,
  puis « Importer ») ou dans l'**application Modrinth**, il installe
  Minecraft, le loader et les mêmes mods que le serveur. Les mods utiles
  seulement au serveur en sont exclus, et ceux absents de Modrinth sont
  inclus dans le fichier.

**Importer un modpack** (assistant « Nouveau serveur », ou
`curseslight create <nom> --modpack <fichier>`) :

- **`.mrpack`** (Modrinth) : curseslight installe le bon loader, télécharge les
  fichiers utiles au serveur et applique la configuration du pack.
- **« Server pack » `.zip`** (CurseForge, etc.) : curseslight extrait le pack et
  détecte le loader (installeur fourni, bibliothèques déjà installées ou
  `variables.txt`). S'il n'y arrive pas, il le demande.

Pour identifier les mods déjà présents, curseslight envoie leur empreinte à Modrinth.
Le résultat est mis en cache dans `.curseslight-mods.json`, dans le dossier du
serveur.

## Où sont les fichiers

```text
~/.curseslight/                     (ou $CURSESLIGHT_HOME)
├── curseslight.conf                configuration globale (langue, port de base, Java par défaut...)
├── servers/<nom>/           un dossier par serveur : jar, monde, server.properties...
│   ├── curseslight.conf            réglages curseslight du serveur (mémoire, Java, port, RCON...)
│   └── curseslight-start.sh        script de lancement, régénéré à chaque démarrage
├── backups/<nom>/           archives <nom>-AAAAMMJJ-HHMMSS.tar.gz
├── exports/                 modpacks exportés pour les joueurs (.mrpack)
├── java/                    Java téléchargés par curseslight
└── cache/                   listes de versions, historique des consoles
~/.config/systemd/user/curseslight-<nom>.service          service du serveur
~/.config/systemd/user/curseslight-backup-<nom>.{service,timer}
```

Une sauvegarde contient le monde (`world`, `world_nether`, `world_the_end`),
`server.properties`, les listes de joueurs (ops, whitelist, bans) et, pour
Forge, les dossiers `mods` et `config`.

## Sécurité : le pare-feu (machine en DMZ)

En DMZ, **tous** les ports de la machine sont exposés à Internet : il n'y a
aucune redirection à configurer sur la box, mais il faut un pare-feu. Le port
RCON (port du jeu + 10000) écoute en effet sur toutes les interfaces, car
Minecraft ne permet pas de le limiter à `127.0.0.1`.

curseslight installe et maintient un pare-feu **nftables** dans sa propre table
(`inet curseslight`), sans toucher aux autres règles :

- tout est **refusé en entrée**, sauf SSH, les ports de jeu des serveurs curseslight,
  le port « query » (UDP) s'il est activé, et les ports ajoutés à la main ;
- les ports **RCON restent fermés** depuis l'extérieur, curseslight y accède en local ;
- le ping (ICMP), le DHCP et les connexions déjà établies restent autorisés ;
- les règles sont rechargées au démarrage par le service
  `curseslight-firewall.service`.

![Pare-feu](docs/pare-feu.png)

Dans l'interface, la touche `f` ouvre l'écran Pare-feu (`a` appliquer,
`+` ouvrir un port, `d` désactiver). Après la création ou la suppression d'un
serveur, ou un changement de port, curseslight propose de mettre les règles à jour.
En ligne de commande :

```text
curseslight firewall                     état et ports ouverts
curseslight firewall apply [--yes]       appliquer les règles
curseslight firewall allow 8080          ouvrir un port à la main (ou 19132/udp)
curseslight firewall deny 8080           le retirer
curseslight firewall disable             supprimer le pare-feu curseslight
```

**Droits root** : appliquer les règles demande le mot de passe `sudo`. curseslight
reste un programme utilisateur et ne relance en root que la partie pare-feu
(`sudo curseslight firewall _apply ...`). Le fichier de règles est
`/etc/curseslight/firewall.nft`.

**Pas de risque de se bloquer dehors** :

- le port SSH est toujours ouvert, qu'il vienne de la connexion en cours ou de
  `/etc/ssh/sshd_config` (22 par défaut) ;
- après chaque application, il faut confirmer dans les 60 secondes, de
  préférence après avoir testé une **nouvelle** connexion SSH. Sans
  confirmation, par exemple si la connexion a été coupée, les anciennes règles
  sont restaurées automatiquement.

Prérequis : `sudo apt install nftables` si la commande `nft` est absente.

Si ufw ou firewalld sont aussi actifs, les deux pare-feu s'appliquent : un port
doit alors être ouvert dans les deux. curseslight le signale.

## Développement

```bash
make            # compile ./curseslight
make test       # tests unitaires, de bout en bout, et du pare-feu (en root)
```

Les tests de bout en bout utilisent un **faux serveur Minecraft**
(`tests/FakeServer.java`, compilé avec `javac`). Il imite les logs, RCON, les
listes de joueurs, `stop` et SIGTERM. Les tests tournent en mode direct, dans
un dossier temporaire, sans réseau. Le test du pare-feu
(`tests/firewall_test.sh`, lancé seulement en root) applique de vraies règles
nftables dans deux espaces réseau isolés reliés par une paire veth. Il vérifie
que le jeu et SSH passent, que RCON est bloqué, et que la restauration
automatique fonctionne. Le réseau de la machine n'est pas touché.

| Fichier | Rôle |
|---|---|
| `src/main.c` | ligne de commande |
| `src/tui.c`, `src/ui.c` | interface ncurses (écrans, boîtes de dialogue) |
| `src/firewall.c` | pare-feu nftables (partie utilisateur et partie root) |
| `src/service.c` | systemd (unités, timers) et mode direct |
| `src/rcon.c` | client RCON |
| `src/server.c`, `src/install.c` | configuration et installation des serveurs |
| `src/sources.c` | versions et installeurs Mojang, Forge, NeoForge, Fabric |
| `src/modrinth.c`, `src/mods.c` | API Modrinth, gestion des mods d'un serveur |
| `src/modpack.c` | import (.mrpack, server packs) et export de modpacks |
| `src/zip.c`, `src/hash.c` | archives zip (zlib), SHA-1 et SHA-512 |
| `src/java.c` | détection et téléchargement de Java |
| `src/backup.c`, `src/players.c`, `src/sysinfo.c` | sauvegardes, joueurs, infos machine |
| `src/i18n_strings.h` | tous les textes FR / EN |
| `third_party/cJSON.*` | analyseur JSON (licence MIT) |

Pour ajouter une langue : ajoutez une colonne dans `src/i18n_strings.h` et une
entrée dans `src/i18n.c`.
