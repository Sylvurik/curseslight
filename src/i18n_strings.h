/* curseslight - gestionnaire de serveurs Minecraft
 * i18n_strings.h : tous les textes de l'interface.
 *   MSG(identifiant, "français", "english")
 * Les deux traductions doivent avoir les mêmes %s / %d, dans le même ordre.
 * Lignes d'aide (M_HINT_*) : "touche:libellé|touche:libellé".
 */

/* ---- Général ---- */
MSG(M_ERROR, "Erreur", "Error")
MSG(M_WARNING, "Attention", "Warning")
MSG(M_YES, "oui", "yes")
MSG(M_NO, "non", "no")
MSG(M_PRESS_KEY, "Appuyez sur une touche pour continuer", "Press any key to continue")
MSG(M_YES_NO, "[o] oui    [n] non", "[y] yes    [n] no")
MSG(M_INPUT_HINT, "Entrée : valider    Échap : annuler", "Enter: confirm    Esc: cancel")
MSG(M_FILTER, "Filtre :", "Filter:")
MSG(M_NO_MATCH, "(aucun résultat)", "(no match)")
MSG(M_ESC_CANCEL, "Échap : annuler", "Esc: cancel")
MSG(M_DOWNLOADING, "Téléchargement", "Downloading")
MSG(M_CONFIRM_CANCEL, "Interrompre l'opération en cours ?", "Abort the running operation?")
MSG(M_HINT_RUNNING, "Échap:interrompre", "Esc:abort")
MSG(M_TERM_TOO_SMALL, "Terminal trop petit : %dx%d minimum (actuellement %dx%d).",
    "Terminal too small: %dx%d minimum (currently %dx%d).")
MSG(M_LOADING, "Chargement...", "Loading...")
MSG(M_CANCELLED, "Annulé.", "Cancelled.")
MSG(M_SAVED, "Enregistré.", "Saved.")
MSG(M_SAVED_RESTART, "Enregistré. Redémarrez le serveur pour appliquer.",
    "Saved. Restart the server to apply.")
MSG(M_DELETE, "Supprimer", "Delete")
MSG(M_FOLDER, "Dossier", "Folder")
MSG(M_KEEP, "garder", "keep")
MSG(M_SINCE, "depuis", "for")
MSG(M_CORES, "cœurs", "cores")
MSG(M_DISK, "Disque", "Disk")
MSG(M_MB, "Mo", "MB")
MSG(M_LOAD, "Charge", "Load")
MSG(M_UPTIME, "Allumé depuis", "Uptime")
MSG(M_DEFAULT_MARK, "  [par défaut]", "  [default]")
MSG(M_NEEDS_SYSTEMD, "indisponible (systemd requis)", "unavailable (requires systemd)")
MSG(M_BACKEND_DIRECT, "direct (sans systemd)", "direct (no systemd)")

/* ---- États ---- */
MSG(M_ST_ONLINE, "en ligne", "online")
MSG(M_ST_STARTING, "démarrage", "starting")
MSG(M_ST_RESTARTING, "redémarrage", "restarting")
MSG(M_ST_STOPPING, "arrêt...", "stopping")
MSG(M_ST_CRASHED, "planté", "crashed")
MSG(M_ST_STOPPED, "arrêté", "stopped")
MSG(M_ST_RCON_REFUSED, "RCON refusé", "RCON denied")

/* ---- Tableau de bord ---- */
MSG(M_TAGLINE, "la lumière légère des serveurs maudits", "the light lantern of cursed servers")
MSG(M_INFORMATIONS, "Informations", "Information")
MSG(M_PERFORMANCE, "Performance", "Performance")
MSG(M_SERVERS, "Serveurs Minecraft", "Minecraft servers")
MSG(M_LBL_HOST, "Machine", "Host")
MSG(M_LBL_LOCAL_IP, "IP locale", "Local IP")
MSG(M_LBL_PUBLIC_IP, "IP publique", "Public IP")
MSG(M_LBL_BACKEND, "Lancement", "Runs with")
MSG(M_LBL_SERVERS, "Serveurs", "Servers")
MSG(M_SERVERS_ONLINE, "%d démarré(s) sur %d", "%d running of %d")
MSG(M_NO_LINGER_SHORT, "linger inactif", "linger off")
MSG(M_NO_LINGER,
    "Linger systemd inactif : les serveurs s'arrêteront à la déconnexion. Lancez : sudo loginctl enable-linger $USER",
    "systemd linger is off: servers will stop when you log out. Run: sudo loginctl enable-linger $USER")
MSG(M_COL_NAME, "NOM", "NAME")
MSG(M_COL_TYPE, "TYPE", "TYPE")
MSG(M_COL_VERSION, "VERSION", "VERSION")
MSG(M_COL_PORT, "PORT", "PORT")
MSG(M_COL_STATE, "ÉTAT", "STATE")
MSG(M_COL_PLAYERS, "JOUEURS", "PLAYERS")
MSG(M_COL_RAM, "RAM", "RAM")
MSG(M_COL_UPTIME, "DEPUIS", "UPTIME")
MSG(M_NO_SERVER, "Aucun serveur. Appuyez sur n pour en créer un.", "No server yet. Press n to create one.")
MSG(M_HINT_DASHBOARD,
    "Entrée:ouvrir|n:nouveau|?:aide|q:quitter|s:démarrer|x:arrêter|r:redémarrer|c:console|p:joueurs|b:sauvegardes|f:pare-feu|j:Java|l:English",
    "Enter:open|n:new|?:help|q:quit|s:start|x:stop|r:restart|c:console|p:players|b:backups|f:firewall|j:Java|l:Français")
MSG(M_EXIT_RUNNING, "%d serveur(s) toujours en marche en arrière-plan. Relancez curseslight pour reprendre la main.\n",
    "%d server(s) still running in the background. Run curseslight again to take back control.\n")
MSG(M_HELP, "Aide", "Help")
MSG(M_HELP_TEXT,
    "Tableau de bord : n nouveau serveur, Entrée détail, s/x/r démarrer/arrêter/redémarrer, c console, p joueurs, b sauvegardes, f pare-feu, j versions de Java, l langue, q quitter.\n"
    "\n"
    "Serveurs moddés (Forge, NeoForge, Fabric) : dans le détail d'un serveur, m ouvre les mods (recherche sur Modrinth, mises à jour, export d'un modpack pour les joueurs).\n"
    "\n"
    "Les serveurs tournent en arrière-plan : quitter curseslight ne les arrête pas. Relancez curseslight (ou curseslight console <nom>) pour reprendre la main.\n"
    "\n"
    "Console : tapez une commande Minecraft (sans /), Entrée pour l'envoyer via RCON. ↑↓ historique, PgPréc/PgSuiv défiler, F2 joueurs, F5/F6/F7 démarrer/arrêter/redémarrer.\n"
    "\n"
    "Sécurité (machine en DMZ) : tous les ports sont exposés à Internet, y compris RCON (port du jeu + 10000). Activez le pare-feu avec f : seuls SSH et les ports de jeu resteront ouverts.\n"
    "\n"
    "Données : %s\nLancement : %s",
    "Dashboard: n new server, Enter details, s/x/r start/stop/restart, c console, p players, b backups, f firewall, j Java versions, l language, q quit.\n"
    "\n"
    "Modded servers (Forge, NeoForge, Fabric): in a server's details, m opens the mods (Modrinth search, updates, modpack export for players).\n"
    "\n"
    "Servers run in the background: quitting curseslight does not stop them. Run curseslight again (or curseslight console <name>) to take back control.\n"
    "\n"
    "Console: type a Minecraft command (without /), Enter sends it through RCON. Up/Down history, PgUp/PgDn scroll, F2 players, F5/F6/F7 start/stop/restart.\n"
    "\n"
    "Security (host in a DMZ): every port is exposed to the Internet, RCON included (game port + 10000). Enable the firewall with f: only SSH and game ports will stay open.\n"
    "\n"
    "Data: %s\nRuns with: %s")

/* ---- Actions ---- */
MSG(M_ALREADY_RUNNING, "%s est déjà démarré.", "%s is already running.")
MSG(M_NOT_RUNNING, "%s n'est pas démarré.", "%s is not running.")
MSG(M_STARTING_WAIT, "Démarrage en cours...", "Starting...")
MSG(M_RESTARTING_WAIT, "Redémarrage en cours...", "Restarting...")
MSG(M_STARTED, "%s : démarrage lancé.", "%s: starting.")
MSG(M_STOPPING, "%s : arrêt en cours (sauvegarde du monde)...", "%s: stopping (saving the world)...")
MSG(M_RESTARTED, "%s : redémarrage lancé.", "%s: restarting.")
MSG(M_CONFIRM_STOP_PLAYERS, "%d joueur(s) connecté(s). Arrêter quand même ?", "%d player(s) online. Stop anyway?")
MSG(M_MUST_RUN, "Le serveur doit être démarré.", "The server must be running.")
MSG(M_RCON_UNAVAILABLE, "RCON indisponible (serveur arrêté ou encore en démarrage).",
    "RCON unavailable (server stopped or still starting).")
MSG(M_RCON_AUTH, "RCON : mot de passe refusé. Redémarrez le serveur depuis curseslight pour resynchroniser server.properties.",
    "RCON: password rejected. Restart the server from curseslight to resync server.properties.")
MSG(M_ERR_UNKNOWN_SERVER, "serveur inconnu", "unknown server")

/* ---- Détail d'un serveur ---- */
MSG(M_SERVER, "Serveur", "Server")
MSG(M_ACTIONS, "Actions", "Actions")
MSG(M_COMPUTING_SIZE, "Calcul de la taille du dossier...", "Computing folder size...")
MSG(M_LBL_TYPE, "Type", "Type")
MSG(M_LBL_STATE, "État", "State")
MSG(M_LBL_ADDR_PUBLIC, "Adresse publique", "Public address")
MSG(M_LBL_ADDR_LOCAL, "Adresse locale", "Local address")
MSG(M_LBL_RCON, "RCON", "RCON")
MSG(M_LBL_MEMORY, "Mémoire", "Memory")
MSG(M_MENU_CONSOLE, "Console", "Console")
MSG(M_MENU_START, "Démarrer", "Start")
MSG(M_MENU_STOP, "Arrêter", "Stop")
MSG(M_MENU_RESTART, "Redémarrer", "Restart")
MSG(M_MENU_PLAYERS, "Joueurs", "Players")
MSG(M_MENU_BACKUPS, "Sauvegardes", "Backups")
MSG(M_MENU_PROPS, "server.properties", "server.properties")
MSG(M_MENU_SETTINGS, "Paramètres", "Settings")
MSG(M_MENU_DELETE, "Supprimer le serveur", "Delete server")
MSG(M_HINT_SERVER, "↑↓:choisir|Entrée:valider|lettre:action directe|Échap:retour",
    "↑↓:select|Enter:run|letter:shortcut|Esc:back")
MSG(M_TYPE_CUSTOM, "Jar personnel (Spigot, Paper, Fabric...)", "Custom jar (Spigot, Paper, Fabric...)")
MSG(M_TYPE_CUSTOM_SHORT, "Perso", "Custom")

/* ---- Console ---- */
MSG(M_CONSOLE, "CONSOLE", "CONSOLE")
MSG(M_PLAYERS, "Joueurs", "Players")
MSG(M_CONSOLE_HELP, "Tapez une commande Minecraft (ex. : say Bonjour, list, op Pseudo) puis Entrée.",
    "Type a Minecraft command (e.g. say Hello, list, op Name) and press Enter.")
MSG(M_LOG_NONE_YET, "Pas encore de fichier logs/latest.log (le serveur n'a jamais démarré).",
    "No logs/latest.log yet (the server has never been started).")
MSG(M_LOG_NEW_FILE, "--- nouveau fichier de log ---", "--- new log file ---")
MSG(M_NO_RESPONSE, "(commande envoyée, pas de réponse)", "(command sent, no response)")
MSG(M_SCROLLED, "défilement : Échap pour revenir en bas", "scrolled: Esc to go back down")
MSG(M_HINT_CONSOLE, "Entrée:envoyer|↑↓:historique|PgPréc/PgSuiv:défiler|F2:joueurs|F6:arrêter|F7:redémarrer|Échap:retour",
    "Enter:send|↑↓:history|PgUp/PgDn:scroll|F2:players|F6:stop|F7:restart|Esc:back")
MSG(M_HINT_CONSOLE_STOPPED, "F5:démarrer|PgPréc/PgSuiv:défiler|Échap:retour", "F5:start|PgUp/PgDn:scroll|Esc:back")

/* ---- Joueurs ---- */
MSG(M_TAB_ONLINE, "En ligne", "Online")
MSG(M_TAB_WHITELIST, "Whitelist", "Whitelist")
MSG(M_TAB_OPS, "Opérateurs", "Operators")
MSG(M_TAB_BANNED, "Bannis", "Banned")
MSG(M_ONLINE_COUNT, "%d joueur(s) en ligne sur %d", "%d of %d players online")
MSG(M_WHITELIST_ON, "Whitelist ACTIVÉE : seuls ces joueurs peuvent se connecter.",
    "Whitelist ENABLED: only these players can join.")
MSG(M_WHITELIST_OFF, "Whitelist désactivée : tout le monde peut se connecter (t pour l'activer).",
    "Whitelist disabled: anyone can join (t to enable it).")
MSG(M_EMPTY_LIST, "(liste vide)", "(empty list)")
MSG(M_ADD_PLAYER, "Ajouter un joueur", "Add a player")
MSG(M_ASK_PLAYER_NAME, "Pseudo Minecraft :", "Minecraft username:")
MSG(M_KICK, "Expulser", "Kick")
MSG(M_BAN, "Bannir", "Ban")
MSG(M_ASK_REASON, "Raison (facultatif) :", "Reason (optional):")
MSG(M_HINT_PL_ONLINE, "←→/1-4:onglet|k:expulser|b:bannir|o:op|w:whitelist|Échap:retour",
    "←→/1-4:tab|k:kick|b:ban|o:op|w:whitelist|Esc:back")
MSG(M_HINT_PL_WHITELIST, "←→/1-4:onglet|a:ajouter|d:retirer|t:activer/désactiver|Échap:retour",
    "←→/1-4:tab|a:add|d:remove|t:toggle on/off|Esc:back")
MSG(M_HINT_PL_OPS, "←→/1-4:onglet|a:ajouter un op|d:retirer (deop)|Échap:retour",
    "←→/1-4:tab|a:add op|d:remove (deop)|Esc:back")
MSG(M_HINT_PL_BANNED, "←→/1-4:onglet|a:bannir|d:débannir (pardon)|Échap:retour",
    "←→/1-4:tab|a:ban|d:unban (pardon)|Esc:back")

/* ---- Sauvegardes ---- */
MSG(M_BACKUPS, "Sauvegardes", "Backups")
MSG(M_BACKUP_HEADER, "Automatique : %s, %d conservées. Dossier : %s", "Automatic: %s, keep %d. Folder: %s")
MSG(M_BACKUP_TOTAL, "%d sauvegarde(s), %s au total", "%d backup(s), %s in total")
MSG(M_NO_BACKUP, "Aucune sauvegarde pour l'instant (n pour en créer une).", "No backup yet (n to create one).")
MSG(M_HINT_BACKUPS, "↑↓:choisir|n:nouvelle sauvegarde|r:restaurer|d:supprimer|Échap:retour",
    "↑↓:select|n:new backup|r:restore|d:delete|Esc:back")
MSG(M_NEW_BACKUP, "Nouvelle sauvegarde", "New backup")
MSG(M_ASK_BACKUP_TAG, "Libellé (facultatif, ex. avant-maj) :", "Label (optional, e.g. before-update):")
MSG(M_BACKUP_RUNNING, "Sauvegarde en cours, merci de patienter...", "Backing up, please wait...")
MSG(M_BACKUP_DONE, "Sauvegarde créée : %s", "Backup created: %s")
MSG(M_RESTORE, "Restaurer", "Restore")
MSG(M_CONFIRM_RESTORE,
    "Restaurer %s ?\n\nLe monde actuel sera remplacé. Une sauvegarde de sécurité (pre-restore) est faite avant.",
    "Restore %s?\n\nThe current world will be replaced. A safety backup (pre-restore) is made first.")
MSG(M_RESTORE_RUNNING, "Restauration en cours...", "Restoring...")
MSG(M_RESTORE_DONE, "Restauration terminée.", "Restore complete.")
MSG(M_CONFIRM_DELETE_BACKUP, "Supprimer définitivement %s ?", "Permanently delete %s?")
MSG(M_ERR_MUST_STOP, "Arrêtez d'abord le serveur.", "Stop the server first.")
MSG(M_ERR_BACKUP_RCON,
    "Le serveur tourne mais RCON ne répond pas (encore en démarrage ?) : sauvegarde annulée pour éviter une copie incohérente.",
    "The server is running but RCON does not answer (still starting?): backup cancelled to avoid an inconsistent copy.")
MSG(M_ERR_LEVEL_NAME, "level-name invalide dans server.properties : %s", "Invalid level-name in server.properties: %s")
MSG(M_ERR_NO_WORLD, "Pas de monde « %s » à sauvegarder (le serveur a-t-il déjà démarré ?).",
    "No world \"%s\" to back up (has the server been started yet?).")
MSG(M_ERR_BAD_ARCHIVE, "Archive illisible : %s", "Unreadable archive: %s")
MSG(M_SCHED_OFF, "désactivée", "off")
MSG(M_SCHED_HOURLY, "toutes les heures", "hourly")
MSG(M_SCHED_DAILY, "tous les jours (4h)", "daily (4am)")
MSG(M_SCHED_WEEKLY, "toutes les semaines (lundi 4h)", "weekly (Monday 4am)")

/* ---- server.properties ---- */
MSG(M_PROPS_INFO, "Entrée : modifier (true/false bascule). Les changements s'appliquent au prochain démarrage.",
    "Enter: edit (true/false toggles). Changes apply on next start.")
MSG(M_PROPS_EMPTY, "Fichier vide : démarrez le serveur une fois pour le remplir.",
    "Empty file: start the server once to fill it.")
MSG(M_HINT_PROPS, "↑↓:choisir|Entrée:modifier|Échap:retour", "↑↓:select|Enter:edit|Esc:back")
MSG(M_PROP_PROTECTED, "Ce réglage est géré par curseslight (port et RCON). Changez le port dans Paramètres.",
    "This setting is managed by curseslight (port and RCON). Change the port in Settings.")
MSG(M_ASK_PROP_VALUE, "Nouvelle valeur pour %s :", "New value for %s:")
MSG(M_PROP_SAVED, "%s = %s (redémarrage nécessaire)", "%s = %s (restart required)")

/* ---- Paramètres ---- */
MSG(M_SETTINGS, "Paramètres", "Settings")
MSG(M_SETTINGS_INFO, "Entrée : modifier. Les changements s'appliquent au prochain démarrage.",
    "Enter: edit. Changes apply on next start.")
MSG(M_HINT_SETTINGS, "↑↓:choisir|Entrée:modifier|Échap:retour", "↑↓:select|Enter:edit|Esc:back")
MSG(M_SET_MEMORY, "Mémoire max (Xmx)", "Max memory (Xmx)")
MSG(M_SET_JAVA, "Java", "Java")
MSG(M_SET_JVM_ARGS, "Arguments JVM en plus", "Extra JVM arguments")
MSG(M_SET_PORT, "Port du jeu", "Game port")
MSG(M_SET_AUTORESTART, "Redémarrage auto (crash)", "Auto-restart (crash)")
MSG(M_SET_AUTOSTART, "Démarrage au boot", "Start at boot")
MSG(M_SET_BACKUP_SCHED, "Sauvegarde auto", "Automatic backup")
MSG(M_SET_BACKUP_KEEP, "Sauvegardes conservées", "Backups kept")
MSG(M_ASK_MEMORY, "Mémoire maximale en Mo (ex. 4096 pour 4 Go) :", "Maximum memory in MB (e.g. 4096 for 4 GB):")
MSG(M_ASK_JVM_ARGS, "Arguments Java supplémentaires (ex. -XX:+UseG1GC), vide si aucun :",
    "Extra Java arguments (e.g. -XX:+UseG1GC), empty for none:")
MSG(M_ASK_PORT,
    "Port du jeu (TCP). Le port RCON sera ce port + 10000. Machine en DMZ : aucune redirection à faire sur la box.",
    "Game port (TCP). The RCON port will be this port + 10000. Host in DMZ: no port forwarding needed on the router.")
MSG(M_ASK_BACKUP_KEEP, "Nombre de sauvegardes à conserver :", "Number of backups to keep:")
MSG(M_ERR_RANGE, "Valeur attendue entre %d et %d.", "Expected a value between %d and %d.")
MSG(M_ERR_PORT_TAKEN, "Le port %d ou %d est déjà utilisé par un autre serveur curseslight.",
    "Port %d or %d is already used by another curseslight server.")
MSG(M_WARN_PORT_BUSY, "Le port %d ou %d semble occupé par un autre programme. Continuer quand même ?",
    "Port %d or %d seems used by another program. Continue anyway?")

/* ---- Suppression ---- */
MSG(M_DELETE_SERVER, "Supprimer le serveur", "Delete server")
MSG(M_CONFIRM_DELETE_SERVER,
    "Le serveur %s et tout son dossier (%s), monde compris, seront supprimés définitivement.\n\nTapez son nom (%s) pour confirmer :",
    "Server %s and its whole folder (%s), world included, will be permanently deleted.\n\nType its name (%s) to confirm:")
MSG(M_CONFIRM_DELETE_BACKUPS, "Supprimer aussi ses %d sauvegarde(s) ?", "Also delete its %d backup(s)?")
MSG(M_DELETING, "Suppression en cours...", "Deleting...")
MSG(M_DELETED, "Serveur %s supprimé.", "Server %s deleted.")

/* ---- Java ---- */
MSG(M_JAVA_TITLE, "Versions de Java", "Java versions")
MSG(M_JAVA_INFO, "Minecraft 1.20.5+ : Java 21 ; 1.18 à 1.20.4 : Java 17 ; 1.16 et avant : Java 8.",
    "Minecraft 1.20.5+: Java 21; 1.18 to 1.20.4: Java 17; 1.16 and older: Java 8.")
MSG(M_JAVA_DETECTING, "Recherche des installations de Java...", "Looking for Java installations...")
MSG(M_JAVA_NONE, "Aucun Java trouvé. Appuyez sur t pour en télécharger un (Eclipse Temurin).",
    "No Java found. Press t to download one (Eclipse Temurin).")
MSG(M_HINT_JAVA, "↑↓:choisir|d:par défaut|t:télécharger|r:rafraîchir|Échap:retour",
    "↑↓:select|d:set default|t:download|r:refresh|Esc:back")
MSG(M_JAVA_USED_BY, "%d serveur(s)", "%d server(s)")
MSG(M_JAVA_DEFAULT_SET, "Java par défaut : %s", "Default Java: %s")
MSG(M_JAVA_DOWNLOAD, "Télécharger Java (Eclipse Temurin)", "Download Java (Eclipse Temurin)")
MSG(M_JAVA_INSTALLED, "Java installé : %s", "Java installed: %s")
MSG(M_JAVA_CHOOSE, "Choisir Java (Java %d requis)", "Choose Java (Java %d required)")
MSG(M_JAVA_DOWNLOAD_ITEM, "> Télécharger Java %d (Eclipse Temurin, dans ~/.curseslight/java)",
    "> Download Java %d (Eclipse Temurin, into ~/.curseslight/java)")
MSG(M_JAVA_ENTER_PATH, "> Saisir le chemin d'un exécutable java...", "> Enter the path of a java executable...")
MSG(M_ASK_JAVA_PATH, "Chemin complet de l'exécutable java :", "Full path of the java executable:")
MSG(M_JAVA_INVALID, "Ce fichier n'est pas un exécutable Java valide.", "This is not a valid Java executable.")
MSG(M_RECOMMENDED, "<- recommandé", "<- recommended")
MSG(M_TOO_OLD, "(trop ancien)", "(too old)")

/* ---- Création ---- */
MSG(M_NEW_SERVER, "Nouveau serveur", "New server")
MSG(M_ASK_NAME, "Nom du serveur (lettres, chiffres, - et _ ; ex. survie) :",
    "Server name (letters, digits, - and _; e.g. survival):")
MSG(M_ERR_NAME, "Nom invalide : 1 à 32 caractères parmi a-z, A-Z, 0-9, - et _.",
    "Invalid name: 1 to 32 characters among a-z, A-Z, 0-9, - and _.")
MSG(M_ERR_NAME_EXISTS, "Un serveur porte déjà ce nom.", "A server with this name already exists.")
MSG(M_ASK_TYPE, "Type de serveur", "Server type")
MSG(M_ASK_VERSION, "Version de Minecraft", "Minecraft version")
MSG(M_LOADING_VERSIONS, "Récupération de la liste des versions...", "Fetching the version list...")
MSG(M_SHOW_SNAPSHOTS, "> Afficher aussi les snapshots et anciennes versions",
    "> Also show snapshots and old versions")
MSG(M_HIDE_SNAPSHOTS, "> N'afficher que les versions stables", "> Show stable releases only")
MSG(M_FORGE_RECOMMENDED, "(recommandée)", "(recommended)")
MSG(M_FORGE_LATEST, "(dernière)", "(latest)")
MSG(M_FORGE_OTHER, "> Autre version (saisie manuelle)...", "> Other version (type it)...")
MSG(M_ASK_FORGE_VERSION, "Version au format minecraft-forge, ex. 1.20.1-47.2.0 :",
    "Version as minecraft-forge, e.g. 1.20.1-47.2.0:")
MSG(M_ERR_FORGE_FORMAT, "Format attendu : 1.20.1-47.2.0", "Expected format: 1.20.1-47.2.0")
MSG(M_ASK_JAR_PATH, "Chemin du fichier .jar du serveur :", "Path of the server .jar file:")
MSG(M_ERR_JAR, "Fichier .jar introuvable.", "No such .jar file.")
MSG(M_ASK_MC_VERSION_OPT, "Version de Minecraft (facultatif, sert à choisir Java) :",
    "Minecraft version (optional, used to pick Java):")
MSG(M_ASK_MEMORY_NEW, "Mémoire maximale du serveur en Mo (RAM disponible : %s) :",
    "Maximum server memory in MB (available RAM: %s):")
MSG(M_ASK_AUTORESTART, "Redémarrer automatiquement le serveur s'il plante ?",
    "Automatically restart the server if it crashes?")
MSG(M_ASK_AUTOSTART, "Démarrer ce serveur automatiquement au démarrage de la machine ?",
    "Start this server automatically when the machine boots?")
MSG(M_EULA_TITLE, "EULA Minecraft", "Minecraft EULA")
MSG(M_EULA_TEXT,
    "Pour faire tourner un serveur Minecraft, vous devez accepter le contrat de licence utilisateur final (EULA) de Minecraft :\n\nhttps://aka.ms/MinecraftEULA\n\nAcceptez-vous l'EULA ?",
    "To run a Minecraft server you must agree to the Minecraft End User License Agreement (EULA):\n\nhttps://aka.ms/MinecraftEULA\n\nDo you agree to the EULA?")
MSG(M_EULA_REFUSED, "Création annulée : l'acceptation de l'EULA est obligatoire.",
    "Creation cancelled: accepting the EULA is required.")
MSG(M_COPYING, "Copie du fichier...", "Copying file...")
MSG(M_FORGE_INSTALLING, "Installation de Forge (téléchargement des bibliothèques, peut prendre plusieurs minutes)",
    "Installing Forge (downloading libraries, may take a few minutes)")
MSG(M_NEOFORGE_INSTALLING, "Installation de NeoForge (téléchargement des bibliothèques, peut prendre plusieurs minutes)",
    "Installing NeoForge (downloading libraries, may take a few minutes)")
MSG(M_ERR_FORGE_INSTALL, "L'installeur Forge a échoué (code %d). Journal : %s",
    "The Forge installer failed (code %d). Log: %s")
MSG(M_ERR_FORGE_LAUNCH, "Installation Forge terminée mais impossible de trouver comment la lancer dans %s.",
    "Forge installed but could not find how to launch it in %s.")
MSG(M_ERR_SHA1, "Le fichier téléchargé est corrompu (SHA-1 incorrect).", "The downloaded file is corrupted (wrong SHA-1).")
MSG(M_ERR_INSTALL, "Installation impossible :\n%s\n\nSupprimer le dossier incomplet ?",
    "Installation failed:\n%s\n\nDelete the incomplete folder?")
MSG(M_CREATED, "Serveur %s créé ! Le démarrer maintenant ?\n\n(Le premier démarrage génère le monde : comptez une minute.)",
    "Server %s created! Start it now?\n\n(The first start generates the world: allow a minute.)")
MSG(M_ERR_NO_SERVER_JAR, "%s : pas de serveur officiel pour cette version", "%s: no official server for this version")
MSG(M_ERR_DOWNLOAD, "Téléchargement impossible : %s\n(%s)\n\nVérifiez la connexion Internet de la machine.",
    "Download failed: %s\n(%s)\n\nCheck the machine's Internet connection.")
MSG(M_ERR_BAD_JSON, "réponse JSON invalide", "invalid JSON response")

/* ---- Pare-feu ---- */
MSG(M_FIREWALL, "Pare-feu", "Firewall")
MSG(M_FW_SHORT_ON, "actif", "active")
MSG(M_FW_SHORT_OUTDATED, "à mettre à jour (f)", "needs update (f)")
MSG(M_FW_SHORT_OFF, "non configuré (f)", "not set up (f)")
MSG(M_FW_LBL_STATE, "État", "State")
MSG(M_FW_LBL_ENGINE, "Moteur", "Engine")
MSG(M_FW_ST_ACTIVE, "actif et à jour", "active and up to date")
MSG(M_FW_ST_OUTDATED, "actif, mais les règles ne correspondent plus aux serveurs : appuyez sur a pour mettre à jour",
    "active, but the rules no longer match the servers: press a to update")
MSG(M_FW_ST_NONE, "non configuré : appuyez sur a pour l'activer", "not set up: press a to enable it")
MSG(M_FW_ENGINE, "nftables, table dédiée « inet curseslight » (rechargée au démarrage par curseslight-firewall.service)",
    "nftables, dedicated table \"inet curseslight\" (reloaded at boot by curseslight-firewall.service)")
MSG(M_FW_NO_NFT, "nftables est absent. Installez-le : sudo apt install nftables",
    "nftables is missing. Install it: sudo apt install nftables")
MSG(M_FW_OTHER, "%s est aussi actif : les deux pare-feu s'appliquent, un port doit être ouvert dans les deux.",
    "%s is also active: both firewalls apply, a port must be open in both.")
MSG(M_FW_POLICY, "Tout est refusé en entrée sauf ces ports (les ports RCON restent fermés depuis l'extérieur) :",
    "All incoming traffic is refused except these ports (RCON ports stay closed from outside):")
MSG(M_FW_MANUAL, "ajouté à la main", "added manually")
MSG(M_FW_NEW, "<- sera ouvert", "<- will be opened")
MSG(M_FW_WILL_CLOSE, "<- sera fermé (plus utilisé)", "<- will be closed (no longer used)")
MSG(M_HINT_FIREWALL, "a:appliquer|+:ouvrir un port|-:retirer un port manuel|d:désactiver|Échap:retour",
    "a:apply|+:open a port|-:remove a manual port|d:disable|Esc:back")
MSG(M_FW_ASK_PORT, "Port à ouvrir (ex. 8080, ou 19132/udp pour Bedrock/Geyser) :",
    "Port to open (e.g. 8080, or 19132/udp for Bedrock/Geyser):")
MSG(M_FW_ERR_PORT, "Format attendu : un numéro de port (1-65535), suivi de /udp si besoin.",
    "Expected: a port number (1-65535), followed by /udp if needed.")
MSG(M_FW_PORT_ADDED, "Port %d/%s ajouté : appuyez sur a pour l'appliquer.", "Port %d/%s added: press a to apply.")
MSG(M_FW_PORT_REMOVED, "Port %d/%s retiré : appuyez sur a pour l'appliquer.", "Port %d/%s removed: press a to apply.")
MSG(M_FW_ONLY_MANUAL, "Seuls les ports ajoutés à la main peuvent être retirés ici.",
    "Only manually added ports can be removed here.")
MSG(M_FW_SUDO_INTRO, "curseslight : modification du pare-feu (droits administrateur nécessaires, mot de passe sudo).",
    "curseslight: changing the firewall (administrator rights needed, sudo password).")
MSG(M_PRESS_ENTER, "Appuyez sur Entrée pour revenir à curseslight.", "Press Enter to go back to curseslight.")
MSG(M_FW_APPLY_FAILED, "Échec de la modification du pare-feu (code %d).", "Failed to change the firewall (code %d).")
MSG(M_FW_CONFIRM_TUI,
    "Nouvelles règles appliquées.\n\nPour vérifier, ouvrez une NOUVELLE connexion SSH vers la machine (la connexion actuelle reste ouverte quoi qu'il arrive).\n\nTout fonctionne ? Sans réponse, les anciennes règles seront restaurées dans %d s.",
    "New rules applied.\n\nTo check, open a NEW SSH connection to the machine (the current one stays open whatever happens).\n\nIs everything working? Without an answer, the old rules will be restored in %d s.")
MSG(M_FW_PROPOSE, "Les ports des serveurs ont changé. Mettre à jour le pare-feu maintenant ? (mot de passe sudo)",
    "Server ports changed. Update the firewall now? (sudo password)")
MSG(M_FW_CONFIRM_DISABLE,
    "Désactiver le pare-feu curseslight ? Tous les ports de la machine redeviendront accessibles depuis Internet (DMZ).",
    "Disable the curseslight firewall? All ports of the machine will be reachable from the Internet again (DMZ).")
MSG(M_FW_APPLIED, "Pare-feu appliqué. Ports ouverts : TCP %s, UDP %s.", "Firewall applied. Open ports: TCP %s, UDP %s.")
MSG(M_FW_NO_PERSIST, "Attention : systemd absent, les règles seront perdues au redémarrage (relancez curseslight firewall apply).",
    "Warning: no systemd, rules will be lost on reboot (run curseslight firewall apply again).")
MSG(M_FW_CONFIRMED, "Pare-feu confirmé.", "Firewall confirmed.")
MSG(M_FW_ROLLED_BACK, "Anciennes règles du pare-feu restaurées.", "Previous firewall rules restored.")
MSG(M_FW_TOO_LATE, "Délai dépassé : les anciennes règles du pare-feu ont été restaurées. Réessayez avec a.",
    "Time is up: the previous firewall rules have been restored. Try again with a.")
MSG(M_FW_NOTHING_PENDING, "Aucune modification du pare-feu en attente de confirmation.",
    "No firewall change waiting for confirmation.")
MSG(M_FW_DISABLED, "Pare-feu curseslight désactivé.", "curseslight firewall disabled.")
MSG(M_FW_NEED_ROOT, "cette commande doit être lancée en root (via sudo).", "this command must run as root (through sudo).")
MSG(M_FW_ERR_NO_PORTS, "aucun port à ouvrir : refus (SSH serait bloqué).", "no port to open: refused (SSH would be blocked).")
MSG(M_FW_ERR_CHECK, "les règles générées sont refusées par nft :", "nft rejected the generated rules:")
MSG(M_FW_ERR_LOAD, "impossible de charger les règles, retour à l'état précédent :", "could not load the rules, back to the previous state:")
MSG(M_FW_CONFIRM_CLI,
    "Vérifiez dans une NOUVELLE connexion SSH que vous accédez toujours à la machine.\nConfirmer les nouvelles règles ? [o/N] (anciennes règles restaurées dans %d s) ",
    "Check from a NEW SSH connection that you can still reach the machine.\nConfirm the new rules? [y/N] (old rules restored in %d s) ")
MSG(M_FW_CLI_HINT_APPLY, "Pour appliquer : curseslight firewall apply", "To apply: curseslight firewall apply")
MSG(M_FW_CLI_OUTDATED, "à mettre à jour", "needs update")
MSG(M_FW_CLI_OFF, "non configuré", "not set up")
MSG(M_FW_CLI_OPEN, "Ports ouverts :", "Open ports:")

/* ---- Mods et modpacks ---- */
MSG(M_MR_NO_VERSION, "Aucune version de %s pour %s %s.", "No version of %s for %s %s.")
MSG(M_MOD_NO_LOADER, "Ce serveur n'utilise pas de loader de mods (Forge, NeoForge ou Fabric).",
    "This server does not use a mod loader (Forge, NeoForge or Fabric).")
MSG(M_MOD_CLIENT_ONLY, "%s ne fonctionne que côté client (joueurs) : installation refusée sur le serveur.",
    "%s only works on the client (players): refused on the server.")
MSG(M_PACK_QUILT, "Ce modpack utilise Quilt, qui n'est pas géré par curseslight.", "This modpack uses Quilt, which curseslight does not support.")
MSG(M_PACK_BAD_FILE, "Impossible de lire l'archive : %s", "Cannot read the archive: %s")
MSG(M_PACK_UNSAFE, "Chemin dangereux refusé dans le modpack : %s", "Unsafe path refused in the modpack: %s")
MSG(M_PACK_BAD_ENTRY, "fichier abîmé dans l'archive", "damaged file in the archive")
MSG(M_PACK_UNKNOWN_LOADER, "Loader ou version de Minecraft du modpack inconnus.", "Unknown modpack loader or Minecraft version.")
MSG(M_PACK_INFO, "Modpack « %s » : %s %s, Minecraft %s", "Modpack \"%s\": %s %s, Minecraft %s")
MSG(M_MODS_TITLE, "Mods", "Mods")
MSG(M_MODS_NONE, "Aucun mod installé.", "No mod installed.")
MSG(M_MODS_COL, "MOD", "MOD")
MSG(M_MODS_SOURCE_MR, "Modrinth", "Modrinth")
MSG(M_MODS_SOURCE_MANUAL, "manuel", "manual")
MSG(M_MODS_DISABLED, "désactivé", "disabled")
MSG(M_MODS_CLIENT_WARN, "client uniquement !", "client only!")
MSG(M_MODS_MUST_STOP, "Arrêtez le serveur avant de modifier ses mods.", "Stop the server before changing its mods.")
MSG(M_MODS_NOT_FOUND, "Mod introuvable : %s", "Mod not found: %s")
MSG(M_MODS_AMBIGUOUS, "Plusieurs mods correspondent à « %s » : précisez.", "Several mods match \"%s\": be more specific.")
MSG(M_MODS_PLAN, "À installer :", "To install:")
MSG(M_MODS_DEP, "(dépendance)", "(dependency)")
MSG(M_MODS_ALREADY, "(déjà installé, sera remplacé)", "(already installed, will be replaced)")
MSG(M_MODS_INSTALLED, "%d fichier(s) installé(s). Démarrez le serveur pour les charger.",
    "%d file(s) installed. Start the server to load them.")
MSG(M_MODS_NO_UPDATE, "Tous les mods sont à jour.", "All mods are up to date.")
MSG(M_MODS_UPDATES, "%d mise(s) à jour disponible(s) :", "%d update(s) available:")
MSG(M_MODS_CONFIRM_UPDATE, "Installer ces mises à jour ? [o/N] ", "Install these updates? [y/N] ")
MSG(M_MODS_UPDATED, "%d mod(s) mis à jour.", "%d mod(s) updated.")
MSG(M_MODS_EXPORTED, "Modpack client créé : %s\n%d mod(s) téléchargés depuis Modrinth par le launcher, %d inclus dans le fichier.",
    "Client modpack created: %s\n%d mod(s) downloaded from Modrinth by the launcher, %d included in the file.")
MSG(M_MODS_NO_RESULT, "Aucun résultat.", "No result.")
MSG(M_TYPE_MODPACK, "Importer un modpack (.mrpack ou server pack .zip)", "Import a modpack (.mrpack or server pack .zip)")
MSG(M_BETA, "(bêta)", "(beta)")
MSG(M_NEOFORGE_OTHER, "> Autre version de NeoForge (saisie manuelle)...", "> Other NeoForge version (type it)...")
MSG(M_ASK_NEOFORGE_VERSION, "Version de NeoForge, ex. 21.1.77 :", "NeoForge version, e.g. 21.1.77:")
MSG(M_ERR_NEOFORGE_FORMAT, "Format attendu : 21.1.77", "Expected format: 21.1.77")
MSG(M_ASK_PACK_PATH, "Chemin du modpack (.mrpack de Modrinth, ou server pack .zip de CurseForge...) :",
    "Path of the modpack (Modrinth .mrpack, or server pack .zip from CurseForge...):")
MSG(M_ERR_PACK_FILE, "Fichier introuvable.", "File not found.")
MSG(M_PACK_READING, "Lecture du modpack...", "Reading the modpack...")
MSG(M_ASK_PACK_LOADER, "Loader du modpack (non détecté)", "Modpack loader (not detected)")
MSG(M_ASK_MC_VERSION, "Version de Minecraft du modpack, ex. 1.20.1 :", "Minecraft version of the modpack, e.g. 1.20.1:")
MSG(M_ASK_LOADER_VERSION, "Version du loader, ex. 47.3.0 (Forge) ou 21.1.77 (NeoForge) :",
    "Loader version, e.g. 47.3.0 (Forge) or 21.1.77 (NeoForge):")
MSG(M_PACK_FILES, "\nFichiers pour le serveur : %d (sur %d)", "\nFiles for the server: %d (of %d)")
MSG(M_PACK_CONFIRM, "Modpack « %s »\n\nLoader : %s %s\nMinecraft : %s%s\n\nInstaller ce modpack ?",
    "Modpack \"%s\"\n\nLoader: %s %s\nMinecraft: %s%s\n\nInstall this modpack?")
MSG(M_MENU_MODS, "Mods", "Mods")
MSG(M_MODS_SEARCH, "Ajouter un mod (Modrinth)", "Add a mod (Modrinth)")
MSG(M_ASK_MOD_SEARCH, "Rechercher sur Modrinth (ex. jei, lithium, create) :", "Search Modrinth (e.g. jei, lithium, create):")
MSG(M_MODS_SEARCHING, "Recherche sur Modrinth...", "Searching Modrinth...")
MSG(M_MODS_RESULTS, "« %s » : mods %s pour Minecraft %s, utilisables sur un serveur", "\"%s\": %s mods for Minecraft %s, usable on a server")
MSG(M_MODS_INSTALLED_MARK, "[installé] ", "[installed] ")
MSG(M_MODS_RESOLVING, "Recherche des versions et des dépendances...", "Looking up versions and dependencies...")
MSG(M_MODS_CONFIRM_INSTALL, "Installer ?", "Install?")
MSG(M_MODS_CHECKING, "Recherche des mises à jour...", "Checking for updates...")
MSG(M_MODS_SCANNING, "Analyse des mods (identification sur Modrinth)...", "Scanning mods (identifying them on Modrinth)...")
MSG(M_MODS_HEADER, "%s %s, Minecraft %s : %d mod(s), %d actif(s)", "%s %s, Minecraft %s: %d mod(s), %d enabled")
MSG(M_MODS_RUNNING, "Serveur démarré : arrêtez-le pour ajouter, retirer ou mettre à jour des mods.",
    "Server running: stop it to add, remove or update mods.")
MSG(M_MODS_EMPTY_HINT, "Aucun mod. Appuyez sur / pour en chercher sur Modrinth, ou + pour ajouter un .jar.",
    "No mods. Press / to search Modrinth, or + to add a .jar.")
MSG(M_HINT_MODS, "/:chercher|+:ajouter .jar|espace:activer|d:retirer|u:mises à jour|e:exporter pour les joueurs|Échap:retour",
    "/:search|+:add .jar|space:toggle|d:remove|u:updates|e:export for players|Esc:back")
MSG(M_ASK_MOD_FILE, "Chemin ou URL d'un fichier .jar :", "Path or URL of a .jar file:")
MSG(M_MODS_CONFIRM_REMOVE, "Retirer %s ?\n\n(%s sera supprimé. Retirer un mod peut faire disparaître ses blocs et objets du monde.)",
    "Remove %s?\n\n(%s will be deleted. Removing a mod can make its blocks and items disappear from the world.)")
MSG(M_MODS_EXPORT, "Modpack pour les joueurs", "Modpack for players")
MSG(M_MODS_EXPORTING, "Création du modpack client...", "Creating the client modpack...")
MSG(M_MODS_EXPORT_HELP, "Envoyez ce fichier à vos joueurs : dans Prism Launcher (Ajouter une instance > Importer) ou l'application Modrinth (Importer un modpack), il installe Minecraft, le loader et les mêmes mods que le serveur.",
    "Send this file to your players: in Prism Launcher (Add Instance > Import) or the Modrinth app (Import a modpack), it installs Minecraft, the loader and the same mods as the server.")
MSG(M_ERR_NO_JAVA, "aucun Java %d installé. Installez-le (sudo apt install openjdk-%d-jre-headless) ou téléchargez-le avec curseslight (touche j puis t), ou indiquez --java <chemin>. (Java %d)",
    "no Java %d installed. Install it (sudo apt install openjdk-%d-jre-headless) or download it with curseslight (key j then t), or pass --java <path>. (Java %d)")
MSG(M_PACK_SUMMARY, "Mods du serveur, généré par curseslight. À importer dans Prism Launcher ou l'application Modrinth.",
    "Server mods, generated by curseslight. Import it into Prism Launcher or the Modrinth app.")

/* ---- Ligne de commande ---- */
MSG(M_EULA_CLI,
    "Ajoutez --accept-eula pour accepter l'EULA de Minecraft (https://aka.ms/MinecraftEULA).",
    "Add --accept-eula to agree to the Minecraft EULA (https://aka.ms/MinecraftEULA).")
MSG(M_CREATED_CLI, "Serveur %s créé (port %d, %s). Démarrez-le avec : curseslight start <nom>",
    "Server %s created (port %d, %s). Start it with: curseslight start <name>")
MSG(M_USAGE,
    "curseslight %s - gestionnaire de serveurs Minecraft\n"
    "\n"
    "Utilisation :\n"
    "  curseslight                          interface ncurses\n"
    "  curseslight list                     liste des serveurs et leur état\n"
    "  curseslight status  <nom>            état d'un serveur (code 0 si en ligne)\n"
    "  curseslight start|stop|restart <nom> démarrer / arrêter / redémarrer\n"
    "  curseslight console <nom>            console interactive (ncurses)\n"
    "  curseslight cmd <nom> <commande...>  envoyer une commande (RCON), ex. : curseslight cmd survie say Bonjour\n"
    "  curseslight backup  <nom> [libellé]  sauvegarder le monde\n"
    "  curseslight backups <nom>            lister les sauvegardes\n"
    "  curseslight restore <nom> <fichier>  restaurer une sauvegarde (serveur arrêté)\n"
    "  curseslight create <nom> --vanilla <version|latest> | --forge <mc[-forge]> | --neoforge <mc|version>\n"
    "               | --fabric <mc[:loader]> | --modpack <fichier.mrpack|.zip> | --jar <fichier>\n"
    "               [--memory Mo] [--port N] [--java chemin] [--autostart] [--no-autorestart] --accept-eula\n"
    "  curseslight firewall [apply [--yes] | disable | allow <port>[/udp] | deny <port>[/udp]]\n"
    "                                       pare-feu nftables (sans argument : état)\n"
    "  curseslight mods <nom> [list | search <texte> | add <mod|url|fichier> | remove <mod>\n"
    "                         | enable <mod> | disable <mod> | update [--yes] | export]\n"
    "                                       mods du serveur (Forge, NeoForge, Fabric) via Modrinth\n"
    "  curseslight info                     informations sur la machine\n"
    "  curseslight java                     versions de Java détectées\n"
    "\n"
    "Options : --lang fr|en, --version. Alias court : csl\n"
    "Données : ~/.curseslight (ou $CURSESLIGHT_HOME)\n",
    "curseslight %s - Minecraft server manager\n"
    "\n"
    "Usage:\n"
    "  curseslight                          ncurses interface\n"
    "  curseslight list                     list servers and their state\n"
    "  curseslight status  <name>           server state (exit code 0 if online)\n"
    "  curseslight start|stop|restart <name>\n"
    "  curseslight console <name>           interactive console (ncurses)\n"
    "  curseslight cmd <name> <command...>  send a command (RCON), e.g. curseslight cmd survival say Hello\n"
    "  curseslight backup  <name> [label]   back up the world\n"
    "  curseslight backups <name>           list backups\n"
    "  curseslight restore <name> <file>    restore a backup (server stopped)\n"
    "  curseslight create <name> --vanilla <version|latest> | --forge <mc[-forge]> | --neoforge <mc|version>\n"
    "               | --fabric <mc[:loader]> | --modpack <file.mrpack|.zip> | --jar <file>\n"
    "               [--memory MB] [--port N] [--java path] [--autostart] [--no-autorestart] --accept-eula\n"
    "  curseslight firewall [apply [--yes] | disable | allow <port>[/udp] | deny <port>[/udp]]\n"
    "                                       nftables firewall (no argument: status)\n"
    "  curseslight mods <name> [list | search <text> | add <mod|url|file> | remove <mod>\n"
    "                          | enable <mod> | disable <mod> | update [--yes] | export]\n"
    "                                       server mods (Forge, NeoForge, Fabric) through Modrinth\n"
    "  curseslight info                     machine information\n"
    "  curseslight java                     detected Java versions\n"
    "\n"
    "Options: --lang fr|en, --version. Short alias: csl\n"
    "Data: ~/.curseslight (or $CURSESLIGHT_HOME)\n")
