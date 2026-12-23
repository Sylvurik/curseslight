/* curseslight - gestionnaire de serveurs Minecraft
 * download.c : téléchargements HTTP(S) avec libcurl.
 */
#define _GNU_SOURCE
#include "download.h"

#include <curl/curl.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "i18n.h"
#include "util.h"

void dl_global_init(void)
{
	curl_global_init(CURL_GLOBAL_DEFAULT);
}

void dl_global_cleanup(void)
{
	curl_global_cleanup();
}

typedef struct {
	char *buf;
	size_t n, cap;
} MemBuf;

static size_t mem_write(char *ptr, size_t size, size_t nmemb, void *ud)
{
	MemBuf *m = ud;
	size_t len = size * nmemb;
	if (m->n + len + 1 > m->cap) {
		while (m->n + len + 1 > m->cap)
			m->cap = m->cap ? m->cap * 2 : 65536;
		m->buf = xrealloc(m->buf, m->cap);
	}
	memcpy(m->buf + m->n, ptr, len);
	m->n += len;
	m->buf[m->n] = '\0';
	return len;
}

typedef struct {
	dl_progress_fn cb;
	void *ud;
} Prog;

static int xferinfo(void *p, curl_off_t dltotal, curl_off_t dlnow, curl_off_t ultotal, curl_off_t ulnow)
{
	(void)ultotal;
	(void)ulnow;
	Prog *pr = p;
	return pr->cb ? pr->cb(pr->ud, (long long)dlnow, (long long)dltotal) : 0;
}

static CURL *mk_handle(char *errbuf)
{
	CURL *c = curl_easy_init();
	if (!c)
		return NULL;
	curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
	curl_easy_setopt(c, CURLOPT_MAXREDIRS, 10L);
	curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L);
	curl_easy_setopt(c, CURLOPT_USERAGENT, "curseslight/" CSL_VERSION);
	curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 15L);
	/* Abandon si moins de 1 octet/s pendant 60 s. */
	curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 1L);
	curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 60L);
	curl_easy_setopt(c, CURLOPT_ERRORBUFFER, errbuf);
	curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
	return c;
}

static void set_err(char *err, size_t errlen, CURLcode rc, const char *errbuf, const char *url)
{
	if (!err || !errlen)
		return;
	snprintf(err, errlen, _(M_ERR_DOWNLOAD), errbuf[0] ? errbuf : curl_easy_strerror(rc), url);
}

int dl_to_mem(const char *url, char **out, size_t *len, char *err, size_t errlen)
{
	char errbuf[CURL_ERROR_SIZE] = "";
	CURL *c = mk_handle(errbuf);
	if (!c)
		return -1;
	MemBuf m = {0};
	curl_easy_setopt(c, CURLOPT_URL, url);
	curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, mem_write);
	curl_easy_setopt(c, CURLOPT_WRITEDATA, &m);
	curl_easy_setopt(c, CURLOPT_TIMEOUT, 60L);
	CURLcode rc = curl_easy_perform(c);
	curl_easy_cleanup(c);
	if (rc != CURLE_OK) {
		set_err(err, errlen, rc, errbuf, url);
		free(m.buf);
		return -1;
	}
	if (!m.buf)
		m.buf = xstrdup("");
	*out = m.buf;
	if (len)
		*len = m.n;
	return 0;
}

int dl_to_file(const char *url, const char *path, dl_progress_fn cb, void *ud, char *err, size_t errlen)
{
	char errbuf[CURL_ERROR_SIZE] = "";
	char tmp[PATH_MAX];
	snprintf(tmp, sizeof(tmp), "%s.part", path);
	FILE *f = fopen(tmp, "wb");
	if (!f) {
		if (err && errlen)
			snprintf(err, errlen, "%s: %s", tmp, strerror(errno));
		return -1;
	}
	CURL *c = mk_handle(errbuf);
	if (!c) {
		fclose(f);
		return -1;
	}
	Prog pr = {cb, ud};
	curl_easy_setopt(c, CURLOPT_URL, url);
	curl_easy_setopt(c, CURLOPT_WRITEDATA, f);
	curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
	curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, xferinfo);
	curl_easy_setopt(c, CURLOPT_XFERINFODATA, &pr);
	CURLcode rc = curl_easy_perform(c);
	curl_easy_cleanup(c);
	int close_rc = fclose(f);
	if (rc != CURLE_OK || close_rc != 0) {
		set_err(err, errlen, rc, errbuf, url);
		unlink(tmp);
		return -1;
	}
	if (rename(tmp, path) < 0) {
		if (err && errlen)
			snprintf(err, errlen, "%s: %s", path, strerror(errno));
		unlink(tmp);
		return -1;
	}
	return 0;
}

int dl_post_json(const char *url, const char *json, char **out, char *err, size_t errlen)
{
	char errbuf[CURL_ERROR_SIZE] = "";
	CURL *c = mk_handle(errbuf);
	if (!c)
		return -1;
	MemBuf m = {0};
	struct curl_slist *h = curl_slist_append(NULL, "Content-Type: application/json");
	curl_easy_setopt(c, CURLOPT_URL, url);
	curl_easy_setopt(c, CURLOPT_HTTPHEADER, h);
	curl_easy_setopt(c, CURLOPT_POSTFIELDS, json);
	curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, mem_write);
	curl_easy_setopt(c, CURLOPT_WRITEDATA, &m);
	curl_easy_setopt(c, CURLOPT_TIMEOUT, 60L);
	CURLcode rc = curl_easy_perform(c);
	curl_easy_cleanup(c);
	curl_slist_free_all(h);
	if (rc != CURLE_OK) {
		set_err(err, errlen, rc, errbuf, url);
		free(m.buf);
		return -1;
	}
	*out = m.buf ? m.buf : xstrdup("");
	return 0;
}

char *dl_escape(const char *s)
{
	char *e = curl_easy_escape(NULL, s, 0);
	char *r = xstrdup(e ? e : "");
	curl_free(e);
	return r;
}
