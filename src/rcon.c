/* curseslight - gestionnaire de serveurs Minecraft
 * rcon.c : client du protocole RCON de Minecraft.
 *
 * Paquet : int32 longueur (LE), int32 id, int32 type, charge utile, 0, 0.
 * Types : 3 = login, 2 = commande, 0 = réponse.
 * Les réponses longues sont découpées en plusieurs paquets : après la
 * commande on envoie un paquet de type inconnu, le serveur y répond
 * après la fin de la réponse, ce qui sert de marqueur de fin.
 */
#define _GNU_SOURCE
#include "rcon.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include "util.h"

#define RCON_LOGIN 3
#define RCON_CMD 2
#define RCON_RESP 0
#define RCON_SENTINEL 100
#define RCON_MAX_PAYLOAD 1446 /* limite des requêtes côté serveur */
/* Taille à partir de laquelle une réponse a pu être découpée (4096 octets
 * par paquet côté serveur, avec une marge pour l'UTF-8). */
#define RCON_FRAGMENT_MIN 4000

void rcon_init(Rcon *r)
{
	r->fd = -1;
	r->next_id = 1;
}

int rcon_is_open(const Rcon *r)
{
	return r->fd >= 0;
}

void rcon_close(Rcon *r)
{
	if (r->fd >= 0)
		close(r->fd);
	r->fd = -1;
}

static int write_all(int fd, const void *buf, size_t len)
{
	const char *p = buf;
	while (len) {
		ssize_t w = send(fd, p, len, MSG_NOSIGNAL);
		if (w < 0) {
			if (errno == EINTR)
				continue;
			return -1;
		}
		p += w;
		len -= (size_t)w;
	}
	return 0;
}

static int read_all(int fd, void *buf, size_t len)
{
	char *p = buf;
	while (len) {
		ssize_t r = recv(fd, p, len, 0);
		if (r < 0 && errno == EINTR)
			continue;
		if (r <= 0)
			return -1;
		p += r;
		len -= (size_t)r;
	}
	return 0;
}

static void put32(unsigned char *p, int32_t v)
{
	uint32_t u = (uint32_t)v;
	p[0] = u & 0xff;
	p[1] = (u >> 8) & 0xff;
	p[2] = (u >> 16) & 0xff;
	p[3] = (u >> 24) & 0xff;
}

static int32_t get32(const unsigned char *p)
{
	return (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
}

static int send_packet(Rcon *r, int32_t id, int32_t type, const char *payload)
{
	size_t pl = strlen(payload);
	if (pl > RCON_MAX_PAYLOAD)
		pl = RCON_MAX_PAYLOAD;
	size_t total = 4 + 4 + 4 + pl + 2;
	unsigned char *buf = xmalloc(total);
	put32(buf, (int32_t)(total - 4));
	put32(buf + 4, id);
	put32(buf + 8, type);
	memcpy(buf + 12, payload, pl);
	buf[12 + pl] = 0;
	buf[13 + pl] = 0;
	int rc = write_all(r->fd, buf, total);
	free(buf);
	return rc;
}

/* Lit un paquet ; *payload alloué. */
static int recv_packet(Rcon *r, int32_t *id, int32_t *type, char **payload)
{
	unsigned char hdr[4];
	if (read_all(r->fd, hdr, 4) < 0)
		return -1;
	int32_t len = get32(hdr);
	if (len < 10 || len > 1024 * 1024)
		return -1;
	unsigned char *buf = xmalloc((size_t)len + 1);
	if (read_all(r->fd, buf, (size_t)len) < 0) {
		free(buf);
		return -1;
	}
	*id = get32(buf);
	*type = get32(buf + 4);
	size_t pl = (size_t)len - 10;
	char *s = xmalloc(pl + 1);
	memcpy(s, buf + 8, pl);
	s[pl] = '\0';
	free(buf);
	*payload = s;
	return 0;
}

int rcon_connect(Rcon *r, const char *host, int port, const char *password, int timeout_ms)
{
	rcon_close(r);
	struct addrinfo hints = {0}, *res = NULL;
	hints.ai_family = AF_UNSPEC;
	hints.ai_socktype = SOCK_STREAM;
	char ps[16];
	snprintf(ps, sizeof(ps), "%d", port);
	if (getaddrinfo(host, ps, &hints, &res) != 0 || !res)
		return RCON_ECONN;
	int fd = socket(res->ai_family, res->ai_socktype | SOCK_CLOEXEC, res->ai_protocol);
	if (fd < 0) {
		freeaddrinfo(res);
		return RCON_ECONN;
	}
	/* Connexion non bloquante avec délai. */
	int fl = fcntl(fd, F_GETFL);
	fcntl(fd, F_SETFL, fl | O_NONBLOCK);
	int c = connect(fd, res->ai_addr, res->ai_addrlen);
	freeaddrinfo(res);
	if (c < 0 && errno != EINPROGRESS) {
		close(fd);
		return RCON_ECONN;
	}
	if (c < 0) {
		struct pollfd pfd = {fd, POLLOUT, 0};
		int soerr = 0;
		socklen_t sl = sizeof(soerr);
		if (poll(&pfd, 1, timeout_ms) <= 0 || getsockopt(fd, SOL_SOCKET, SO_ERROR, &soerr, &sl) < 0 ||
		    soerr) {
			close(fd);
			return RCON_ECONN;
		}
	}
	fcntl(fd, F_SETFL, fl);
	struct timeval tv = {timeout_ms / 1000, (timeout_ms % 1000) * 1000};
	setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
	setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
	int one = 1;
	setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
	r->fd = fd;

	int32_t id = r->next_id++;
	if (send_packet(r, id, RCON_LOGIN, password) < 0) {
		rcon_close(r);
		return RCON_ECONN;
	}
	/* Certains serveurs envoient d'abord une réponse vide de type 0. */
	for (int i = 0; i < 2; i++) {
		int32_t rid, rtype;
		char *pl = NULL;
		if (recv_packet(r, &rid, &rtype, &pl) < 0) {
			rcon_close(r);
			return RCON_ECONN;
		}
		free(pl);
		if (rid == -1) {
			rcon_close(r);
			return RCON_EAUTH;
		}
		if (rtype == RCON_CMD && rid == id)
			return RCON_OK;
	}
	rcon_close(r);
	return RCON_EAUTH;
}

static void append(char **out, size_t *n, size_t *cap, const char *s)
{
	size_t l = strlen(s);
	if (*n + l + 1 > *cap) {
		while (*n + l + 1 > *cap)
			*cap *= 2;
		*out = xrealloc(*out, *cap);
	}
	memcpy(*out + *n, s, l + 1);
	*n += l;
}

/* Le serveur Minecraft lit au plus 1460 octets d'un coup et ferme la
 * connexion si ce bloc ne contient pas exactement un paquet : on n'envoie
 * donc jamais deux paquets d'affilée. Le marqueur de fin n'est envoyé
 * qu'une fois la commande lue par le serveur (première réponse reçue), et
 * seulement si la réponse peut être découpée (paquets de 4096 octets). */
int rcon_command(Rcon *r, const char *cmd, char **resp)
{
	*resp = NULL;
	if (r->fd < 0)
		return RCON_ECONN;
	int32_t id = r->next_id++;
	if (send_packet(r, id, RCON_CMD, cmd) < 0) {
		rcon_close(r);
		return RCON_EIO;
	}
	size_t cap = 256, n = 0;
	char *out = xmalloc(cap);
	out[0] = '\0';
	int32_t rid, rtype;
	char *pl = NULL;
	/* Première réponse à la commande. */
	for (;;) {
		if (recv_packet(r, &rid, &rtype, &pl) < 0)
			goto io_error;
		if (rid == id)
			break;
		free(pl); /* réponse à une requête précédente : ignorée */
	}
	size_t first = strlen(pl);
	append(&out, &n, &cap, pl);
	free(pl);
	if (first >= RCON_FRAGMENT_MIN) {
		/* Réponse peut-être découpée : le serveur enverra la réponse au
		 * marqueur après toutes les parties restantes. */
		int32_t sid = r->next_id++;
		if (send_packet(r, sid, RCON_SENTINEL, "") < 0)
			goto io_error;
		for (;;) {
			if (recv_packet(r, &rid, &rtype, &pl) < 0)
				goto io_error;
			if (rid == sid) {
				free(pl);
				break;
			}
			if (rid == id)
				append(&out, &n, &cap, pl);
			free(pl);
		}
	}
	strip_mc_colors(out);
	*resp = out;
	return RCON_OK;
io_error:
	free(out);
	rcon_close(r);
	return RCON_EIO;
}

void rcon_set_timeout(Rcon *r, int timeout_ms)
{
	if (r->fd < 0)
		return;
	struct timeval tv = {timeout_ms / 1000, (timeout_ms % 1000) * 1000};
	setsockopt(r->fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
	setsockopt(r->fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
}

void strip_mc_colors(char *s)
{
	char *w = s;
	for (char *p = s; *p;) {
		/* '§' en UTF-8 : C2 A7 */
		if ((unsigned char)p[0] == 0xC2 && (unsigned char)p[1] == 0xA7) {
			p += 2;
			if (*p)
				p++;
			continue;
		}
		*w++ = *p++;
	}
	*w = '\0';
}
