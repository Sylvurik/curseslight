/* curseslight - gestionnaire de serveurs Minecraft
 * util.c : petites fonctions utilitaires.
 */
#define _GNU_SOURCE
#include "util.h"
#include "i18n.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <netinet/in.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>

void *xmalloc(size_t n)
{
	void *p = malloc(n ? n : 1);
	if (!p) {
		perror("malloc");
		exit(1);
	}
	return p;
}

void *xcalloc(size_t n, size_t sz)
{
	void *p = calloc(n ? n : 1, sz ? sz : 1);
	if (!p) {
		perror("calloc");
		exit(1);
	}
	return p;
}

void *xrealloc(void *p, size_t n)
{
	p = realloc(p, n ? n : 1);
	if (!p) {
		perror("realloc");
		exit(1);
	}
	return p;
}

char *xstrdup(const char *s)
{
	char *d = strdup(s ? s : "");
	if (!d) {
		perror("strdup");
		exit(1);
	}
	return d;
}

char *xasprintf(const char *fmt, ...)
{
	va_list ap;
	char *s = NULL;
	va_start(ap, fmt);
	if (vasprintf(&s, fmt, ap) < 0) {
		perror("vasprintf");
		exit(1);
	}
	va_end(ap);
	return s;
}

void sstrcpy(char *dst, size_t dstlen, const char *src)
{
	if (!dstlen)
		return;
	if (!src)
		src = "";
	size_t n = strlen(src);
	if (n >= dstlen)
		n = dstlen - 1;
	memcpy(dst, src, n);
	dst[n] = '\0';
}

void trim(char *s)
{
	size_t n = strlen(s);
	while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\n' || s[n - 1] == '\r'))
		s[--n] = '\0';
	size_t i = 0;
	while (s[i] == ' ' || s[i] == '\t')
		i++;
	if (i)
		memmove(s, s + i, n - i + 1);
}

int str_starts(const char *s, const char *prefix)
{
	return strncmp(s, prefix, strlen(prefix)) == 0;
}

int str_ends(const char *s, const char *suffix)
{
	size_t a = strlen(s), b = strlen(suffix);
	return a >= b && strcmp(s + a - b, suffix) == 0;
}

size_t utf8_len(const char *s)
{
	size_t n = 0;
	for (; *s; s++)
		if (((unsigned char)*s & 0xC0) != 0x80)
			n++;
	return n;
}

size_t utf8_bytes_for(const char *s, size_t nchars)
{
	size_t i = 0, c = 0;
	while (s[i]) {
		if (((unsigned char)s[i] & 0xC0) != 0x80) {
			if (c == nchars)
				break;
			c++;
		}
		i++;
	}
	return i;
}

/* Largeur du caractère en tête de s, et nombre d'octets qu'il occupe. */
static int char_width(const char *s, size_t *bytes)
{
	mbstate_t st;
	memset(&st, 0, sizeof(st));
	wchar_t wc;
	size_t r = mbrtowc(&wc, s, MB_CUR_MAX, &st);
	if (r == (size_t)-1 || r == (size_t)-2 || r == 0) {
		/* locale non UTF-8 ou octet invalide : avancer d'un caractère UTF-8 */
		size_t n = 1;
		while (s[n] && ((unsigned char)s[n] & 0xC0) == 0x80)
			n++;
		*bytes = n;
		return 1;
	}
	*bytes = r;
	int w = wcwidth(wc);
	return w < 0 ? 1 : w;
}

size_t utf8_width(const char *s)
{
	size_t w = 0, b;
	while (*s) {
		w += (size_t)char_width(s, &b);
		s += b;
	}
	return w;
}

size_t utf8_bytes_for_width(const char *s, size_t cols)
{
	size_t used = 0, b, i = 0;
	while (s[i]) {
		int w = char_width(s + i, &b);
		if (used + (size_t)w > cols)
			break;
		used += (size_t)w;
		i += b;
	}
	return i;
}

void sanitize_line(char *s)
{
	for (; *s; s++)
		if ((unsigned char)*s < 32 || *s == 127)
			*s = ' ';
}

const char *upad(const char *s, int width)
{
	static char bufs[8][512];
	static int k;
	char *b = bufs[k++ % 8];
	sstrcpy(b, sizeof(bufs[0]), s);
	size_t n = strlen(b);
	for (int w = (int)utf8_width(b); w < width && n < sizeof(bufs[0]) - 1; w++)
		b[n++] = ' ';
	b[n] = '\0';
	return b;
}

int file_exists(const char *path)
{
	struct stat st;
	return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

int dir_exists(const char *path)
{
	struct stat st;
	return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

int mkdir_p(const char *path, mode_t mode)
{
	char tmp[PATH_MAX];
	sstrcpy(tmp, sizeof(tmp), path);
	size_t len = strlen(tmp);
	if (len && tmp[len - 1] == '/')
		tmp[len - 1] = '\0';
	for (char *p = tmp + 1; *p; p++) {
		if (*p == '/') {
			*p = '\0';
			if (mkdir(tmp, mode) < 0 && errno != EEXIST)
				return -1;
			*p = '/';
		}
	}
	if (mkdir(tmp, mode) < 0 && errno != EEXIST)
		return -1;
	return 0;
}

char *read_file(const char *path, size_t *len)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		return NULL;
	size_t cap = 4096, n = 0;
	char *buf = xmalloc(cap);
	size_t r;
	while ((r = fread(buf + n, 1, cap - n - 1, f)) > 0) {
		n += r;
		if (cap - n - 1 == 0) {
			cap *= 2;
			buf = xrealloc(buf, cap);
		}
	}
	fclose(f);
	buf[n] = '\0';
	if (len)
		*len = n;
	return buf;
}

int write_file(const char *path, const char *data, size_t len, mode_t mode)
{
	char tmp[PATH_MAX];
	snprintf(tmp, sizeof(tmp), "%s.tmp.%d", path, (int)getpid());
	int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, mode);
	if (fd < 0)
		return -1;
	size_t off = 0;
	while (off < len) {
		ssize_t w = write(fd, data + off, len - off);
		if (w < 0) {
			if (errno == EINTR)
				continue;
			close(fd);
			unlink(tmp);
			return -1;
		}
		off += (size_t)w;
	}
	if (fsync(fd) < 0 || close(fd) < 0) {
		unlink(tmp);
		return -1;
	}
	if (rename(tmp, path) < 0) {
		unlink(tmp);
		return -1;
	}
	return 0;
}

int copy_file(const char *src, const char *dst, mode_t mode)
{
	int in = open(src, O_RDONLY);
	if (in < 0)
		return -1;
	int out = open(dst, O_WRONLY | O_CREAT | O_TRUNC, mode);
	if (out < 0) {
		close(in);
		return -1;
	}
	char buf[65536];
	ssize_t r;
	int rc = 0;
	while ((r = read(in, buf, sizeof(buf))) > 0) {
		ssize_t off = 0;
		while (off < r) {
			ssize_t w = write(out, buf + off, (size_t)(r - off));
			if (w < 0) {
				rc = -1;
				break;
			}
			off += w;
		}
		if (rc)
			break;
	}
	if (r < 0)
		rc = -1;
	close(in);
	if (close(out) < 0)
		rc = -1;
	return rc;
}

static int rm_cb(const char *path, const struct stat *sb, int flag, struct FTW *ftw)
{
	(void)sb;
	(void)flag;
	(void)ftw;
	return remove(path);
}

int rm_rf(const char *path)
{
	struct stat st;
	if (lstat(path, &st) < 0)
		return errno == ENOENT ? 0 : -1;
	return nftw(path, rm_cb, 32, FTW_DEPTH | FTW_PHYS);
}

static long long g_du_total;
static int du_cb(const char *path, const struct stat *sb, int flag, struct FTW *ftw)
{
	(void)path;
	(void)ftw;
	if (flag == FTW_F)
		g_du_total += (long long)sb->st_blocks * 512;
	return 0;
}

long long dir_size(const char *path)
{
	g_du_total = 0;
	if (nftw(path, du_cb, 32, FTW_PHYS) < 0)
		return -1;
	return g_du_total;
}

long long file_size(const char *path)
{
	struct stat st;
	if (stat(path, &st) < 0)
		return -1;
	return (long long)st.st_size;
}

void fmt_bytes(long long b, char *buf, size_t len)
{
	static const char *fr[] = {"o", "Ko", "Mo", "Go", "To"}, *en[] = {"B", "KB", "MB", "GB", "TB"};
	const char **u = i18n_lang() == LANG_FR ? fr : en;
	double v = (double)b;
	int i = 0;
	while (v >= 1024 && i < 4) {
		v /= 1024;
		i++;
	}
	if (i == 0)
		snprintf(buf, len, "%lld %s", b, u[0]);
	else
		snprintf(buf, len, "%.1f %s", v, u[i]);
}

void fmt_duration(long s, char *buf, size_t len)
{
	if (s < 0)
		s = 0;
	long d = s / 86400, h = (s % 86400) / 3600, m = (s % 3600) / 60;
	if (d)
		snprintf(buf, len, i18n_lang() == LANG_FR ? "%ldj%02ldh" : "%ldd%02ldh", d, h);
	else if (h)
		snprintf(buf, len, "%ldh%02ld", h, m);
	else
		snprintf(buf, len, "%ldm%02lds", m, s % 60);
}

void fmt_time(time_t t, char *buf, size_t len)
{
	struct tm tm;
	localtime_r(&t, &tm);
	strftime(buf, len, "%Y-%m-%d %H:%M", &tm);
}

int valid_name(const char *n)
{
	size_t l = strlen(n);
	if (l < 1 || l > 32)
		return 0;
	for (size_t i = 0; i < l; i++) {
		char c = n[i];
		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
		      c == '-'))
			return 0;
	}
	return 1;
}

void random_password(char *buf, size_t len)
{
	static const char cs[] = "abcdefghijkmnopqrstuvwxyzABCDEFGHJKLMNPQRSTUVWXYZ23456789";
	unsigned char rnd[128];
	size_t n = len - 1 < sizeof(rnd) ? len - 1 : sizeof(rnd);
	int fd = open("/dev/urandom", O_RDONLY);
	ssize_t got = fd >= 0 ? read(fd, rnd, n) : -1;
	if (fd >= 0)
		close(fd);
	if (got != (ssize_t)n) {
		srand((unsigned)time(NULL) ^ (unsigned)getpid());
		for (size_t i = 0; i < n; i++)
			rnd[i] = (unsigned char)rand();
	}
	for (size_t i = 0; i < n; i++)
		buf[i] = cs[rnd[i] % (sizeof(cs) - 1)];
	buf[n] = '\0';
}

static void child_setup(const char *cwd, int outfd, int errfd)
{
	int devnull = open("/dev/null", O_RDWR);
	if (devnull >= 0)
		dup2(devnull, STDIN_FILENO);
	dup2(outfd >= 0 ? outfd : devnull, STDOUT_FILENO);
	dup2(errfd >= 0 ? errfd : devnull, STDERR_FILENO);
	if (cwd && chdir(cwd) < 0)
		_exit(127);
	/* Ferme les descripteurs hérités (sockets RCON, etc.). */
	for (int fd = 3; fd < 1024; fd++)
		close(fd);
}

int run_cmd(const char *const argv[], const char *cwd, char **out, int with_stderr)
{
	int pfd[2] = {-1, -1};
	if (out) {
		*out = NULL;
		if (pipe(pfd) < 0)
			return -1;
	}
	pid_t pid = fork();
	if (pid < 0) {
		if (out) {
			close(pfd[0]);
			close(pfd[1]);
		}
		return -1;
	}
	if (pid == 0) {
		int o = out ? pfd[1] : -1;
		child_setup(cwd, o, (out && with_stderr) ? o : -1);
		execvp(argv[0], (char *const *)argv);
		_exit(127);
	}
	if (out) {
		close(pfd[1]);
		size_t cap = 1024, n = 0;
		char *buf = xmalloc(cap);
		ssize_t r;
		for (;;) {
			if (cap - n < 512) {
				cap *= 2;
				buf = xrealloc(buf, cap);
			}
			r = read(pfd[0], buf + n, cap - n - 1);
			if (r < 0 && errno == EINTR)
				continue;
			if (r <= 0)
				break;
			n += (size_t)r;
		}
		buf[n] = '\0';
		close(pfd[0]);
		*out = buf;
	}
	int status;
	while (waitpid(pid, &status, 0) < 0) {
		if (errno != EINTR)
			return -1;
	}
	if (WIFEXITED(status))
		return WEXITSTATUS(status);
	return -1;
}

pid_t spawn_cmd(const char *const argv[], const char *cwd, const char *logfile)
{
	pid_t pid = fork();
	if (pid < 0)
		return -1;
	if (pid == 0) {
		int fd = logfile ? open(logfile, O_WRONLY | O_CREAT | O_TRUNC, 0644) : -1;
		child_setup(cwd, fd, fd);
		execvp(argv[0], (char *const *)argv);
		_exit(127);
	}
	return pid;
}

int port_is_free(int port)
{
	int fd = socket(AF_INET, SOCK_STREAM, 0);
	if (fd < 0)
		return 1;
	int one = 1;
	setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
	struct sockaddr_in a;
	memset(&a, 0, sizeof(a));
	a.sin_family = AF_INET;
	a.sin_port = htons((uint16_t)port);
	a.sin_addr.s_addr = htonl(INADDR_ANY);
	int ok = bind(fd, (struct sockaddr *)&a, sizeof(a)) == 0;
	close(fd);
	return ok;
}

const char *self_exe(void)
{
	static char path[PATH_MAX];
	if (!path[0]) {
		ssize_t n = readlink("/proc/self/exe", path, sizeof(path) - 1);
		if (n < 0)
			sstrcpy(path, sizeof(path), "curseslight");
		else
			path[n] = '\0';
	}
	return path;
}
