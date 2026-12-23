// Faux serveur Minecraft pour tester curseslight sans télécharger le vrai serveur.
// Imite : server.properties, logs/latest.log, dossier du monde, port du jeu,
// RCON (login, commandes, réponses découpées), whitelist/ops/bans en JSON,
// arrêt propre sur "stop" (code 0) ou SIGTERM (code 143).
// Variable d'environnement FAKE_CRASH_AFTER=N : plante (code 1) après N s.

import java.io.*;
import java.net.*;
import java.nio.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.text.SimpleDateFormat;
import java.util.*;
import java.util.concurrent.*;

public class FakeServer {
    static Properties props = new Properties();
    static PrintWriter log;
    static final List<String> players = new CopyOnWriteArrayList<>(List.of("Alice", "Bob"));
    static volatile boolean running = true;
    static volatile boolean saving = true;

    static synchronized void log(String level, String msg) {
        String t = new SimpleDateFormat("HH:mm:ss").format(new Date());
        log.println("[" + t + "] [Server thread/" + level + "]: " + msg);
        log.flush();
    }

    public static void main(String[] args) throws Exception {
        Path props_file = Paths.get("server.properties");
        if (Files.exists(props_file)) try (Reader r = Files.newBufferedReader(props_file)) { props.load(r); }
        if (!"true".equals(readEula())) { System.err.println("You need to agree to the EULA"); System.exit(1); }
        Files.createDirectories(Paths.get("logs"));
        Path latest = Paths.get("logs/latest.log");
        if (Files.exists(latest))
            Files.move(latest, Paths.get("logs/" + System.currentTimeMillis() + ".log"), StandardCopyOption.REPLACE_EXISTING);
        log = new PrintWriter(new FileWriter(latest.toFile(), true));
        log("INFO", "Starting minecraft server version FAKE-1.0");
        log("INFO", "Loading properties");
        String level = props.getProperty("level-name", "world");
        Path world = Paths.get(level);
        Files.createDirectories(world.resolve("region"));
        Files.writeString(world.resolve("level.dat"), "fake level " + System.currentTimeMillis());
        // Valeurs par défaut écrites comme le vrai serveur
        props.putIfAbsent("max-players", "20");
        props.putIfAbsent("white-list", "false");
        props.putIfAbsent("level-name", "world");
        props.putIfAbsent("difficulty", "easy");
        props.putIfAbsent("motd", "A Minecraft Server");
        saveProps();
        for (String f : List.of("whitelist.json", "ops.json", "banned-players.json", "banned-ips.json"))
            if (!Files.exists(Paths.get(f))) Files.writeString(Paths.get(f), "[]");

        int port = Integer.parseInt(props.getProperty("server-port", "25565"));
        ServerSocket game = new ServerSocket(port);
        Thread gt = new Thread(() -> { while (running) try { game.accept().close(); } catch (IOException e) { } });
        gt.setDaemon(true); gt.start();
        log("INFO", "Starting Minecraft server on *:" + port);
        Thread.sleep(500);
        log("INFO", "Done (0.5s)! For help, type \"help\"");
        for (String p : players) log("INFO", p + " joined the game");

        Runtime.getRuntime().addShutdownHook(new Thread(() -> {
            log("INFO", "Stopping server");
            log("INFO", "Saving worlds");
        }));

        if ("true".equals(props.getProperty("enable-rcon"))) {
            int rp = Integer.parseInt(props.getProperty("rcon.port", "25575"));
            ServerSocket rs = new ServerSocket(rp);
            log("INFO", "RCON running on 0.0.0.0:" + rp);
            Thread rt = new Thread(() -> {
                while (running) try { Socket s = rs.accept(); new Thread(() -> rconClient(s)).start(); } catch (IOException e) { }
            });
            rt.setDaemon(true); rt.start();
        }
        String crash = System.getenv("FAKE_CRASH_AFTER");
        long crashAt = crash != null ? System.currentTimeMillis() + Long.parseLong(crash) * 1000 : Long.MAX_VALUE;
        while (running) {
            Thread.sleep(200);
            if (System.currentTimeMillis() > crashAt) {
                log("ERROR", "Encountered an unexpected exception: java.lang.RuntimeException: fake crash");
                Runtime.getRuntime().halt(1);
            }
        }
        System.exit(0);
    }

    static String readEula() throws IOException {
        Properties e = new Properties();
        Path p = Paths.get("eula.txt");
        if (!Files.exists(p)) return "false";
        try (Reader r = Files.newBufferedReader(p)) { e.load(r); }
        return e.getProperty("eula", "false");
    }

    static synchronized void saveProps() throws IOException {
        try (Writer w = Files.newBufferedWriter(Paths.get("server.properties"))) {
            props.store(w, "Minecraft server properties");
        }
    }

    static int readInt(InputStream in) throws IOException {
        byte[] b = in.readNBytes(4);
        if (b.length < 4) throw new EOFException();
        return ByteBuffer.wrap(b).order(ByteOrder.LITTLE_ENDIAN).getInt();
    }

    static void send(OutputStream out, int id, int type, String payload) throws IOException {
        byte[] p = payload.getBytes(StandardCharsets.UTF_8);
        ByteBuffer bb = ByteBuffer.allocate(4 + 4 + 4 + p.length + 2).order(ByteOrder.LITTLE_ENDIAN);
        bb.putInt(4 + 4 + p.length + 2).putInt(id).putInt(type).put(p).put((byte) 0).put((byte) 0);
        out.write(bb.array());
        out.flush();
    }

    static void rconClient(Socket s) {
        log("INFO", "Thread RCON Client " + s.getInetAddress() + " started");
        boolean authed = false;
        try (s; InputStream in = s.getInputStream(); OutputStream out = s.getOutputStream()) {
            // Lecture identique au vrai serveur (RconClient) : un seul read() de
            // 1460 octets au plus, et fermeture si ce bloc ne contient pas
            // exactement UN paquet. La petite pause rend le problème
            // déterministe si un client envoie deux paquets d'affilée.
            byte[] buf = new byte[1460];
            while (running) {
                Thread.sleep(30);
                int i = in.read(buf, 0, 1460);
                if (i < 10) return;
                ByteBuffer bb = ByteBuffer.wrap(buf, 0, i).order(ByteOrder.LITTLE_ENDIAN);
                int len = bb.getInt();
                if (len != i - 4) {
                    log("WARN", "RCON: malformed packet (" + i + " bytes read, length " + len + "), closing");
                    return;
                }
                int id = bb.getInt();
                int type = bb.getInt();
                String payload = new String(buf, 12, Math.max(0, i - 14), StandardCharsets.UTF_8);
                if (type == 3) {
                    authed = payload.equals(props.getProperty("rcon.password"));
                    send(out, authed ? id : -1, 2, "");
                } else if (type == 2) {
                    if (!authed) { send(out, -1, 2, ""); continue; }
                    String resp = command(payload);
                    // Découpage comme le vrai serveur (4096 octets max par paquet)
                    byte[] rb = resp.getBytes(StandardCharsets.UTF_8);
                    if (rb.length == 0) send(out, id, 0, "");
                    for (int off = 0; off < rb.length; off += 4096)
                        send(out, id, 0, new String(rb, off, Math.min(4096, rb.length - off), StandardCharsets.UTF_8));
                    if (payload.equals("stop")) { running = false; return; }
                } else {
                    send(out, id, 0, "Unknown request " + Integer.toHexString(type));
                }
            }
        } catch (IOException | InterruptedException e) {
        } finally {
            log("INFO", "Thread RCON Client " + s.getInetAddress() + " shutting down");
        }
    }

    static synchronized String command(String cmd) {
        try {
            String[] a = cmd.trim().split("\\s+");
            String arg = a.length > 1 ? a[1] : "";
            switch (a[0]) {
                case "list":
                    return "There are " + players.size() + " of a max of " + props.getProperty("max-players") +
                        " players online: " + String.join(", ", players);
                case "say":
                    log("INFO", "[Rcon] " + cmd.substring(4));
                    return "";
                case "help": {
                    StringBuilder sb = new StringBuilder();
                    for (int i = 0; i < 300; i++) sb.append("/command").append(i).append(" <args>\n");
                    return sb.toString();
                }
                case "save-off": saving = false; return "Automatic saving is now disabled";
                case "save-on": saving = true; return "Automatic saving is now enabled";
                case "save-all":
                    Files.writeString(Paths.get(props.getProperty("level-name", "world"), "level.dat"), "saved " + System.currentTimeMillis());
                    return "Saved the game";
                case "stop":
                    log("INFO", "Stopping the server");
                    return "Stopping the server";
                case "kick":
                    if (players.remove(arg)) { log("INFO", arg + " left the game"); return "Kicked " + arg + ": Kicked by an operator"; }
                    return "No player was found";
                case "op": return editJson("ops.json", arg, true) ? "Made " + arg + " a server operator" : "Nothing changed";
                case "deop": return editJson("ops.json", arg, false) ? "Made " + arg + " no longer a server operator" : "Nothing changed";
                case "ban":
                    players.remove(arg);
                    return editJson("banned-players.json", arg, true) ? "Banned " + arg : "Nothing changed";
                case "pardon": return editJson("banned-players.json", arg, false) ? "Unbanned " + arg : "Nothing changed";
                case "whitelist":
                    if (arg.equals("on") || arg.equals("off")) {
                        props.setProperty("white-list", arg.equals("on") ? "true" : "false");
                        saveProps();
                        return "Whitelist is now turned " + arg;
                    }
                    String who = a.length > 2 ? a[2] : "";
                    if (arg.equals("add")) return editJson("whitelist.json", who, true) ? "Added " + who + " to the whitelist" : "Player is already whitelisted";
                    if (arg.equals("remove")) return editJson("whitelist.json", who, false) ? "Removed " + who + " from the whitelist" : "Player is not whitelisted";
                    return "Unknown whitelist command";
                default:
                    return "Unknown or incomplete command, see below for error\n" + cmd + "<--[HERE]";
            }
        } catch (IOException e) {
            return "error: " + e;
        }
    }

    // JSON minimaliste : [{"uuid":"...","name":"..."}, ...]
    static boolean editJson(String file, String name, boolean add) throws IOException {
        if (name.isEmpty()) return false;
        Path p = Paths.get(file);
        List<String> names = new ArrayList<>();
        String data = Files.exists(p) ? Files.readString(p) : "[]";
        java.util.regex.Matcher m = java.util.regex.Pattern.compile("\"name\"\\s*:\\s*\"([^\"]*)\"").matcher(data);
        while (m.find()) names.add(m.group(1));
        boolean changed = add ? !names.contains(name) && names.add(name) : names.remove(name);
        StringBuilder sb = new StringBuilder("[\n");
        for (int i = 0; i < names.size(); i++)
            sb.append("  {\"uuid\": \"00000000-0000-0000-0000-00000000000").append(i % 10).append("\", \"name\": \"")
              .append(names.get(i)).append("\"}").append(i + 1 < names.size() ? ",\n" : "\n");
        Files.writeString(p, sb.append("]").toString());
        return changed;
    }
}
