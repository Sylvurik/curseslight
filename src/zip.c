/* curseslight - gestionnaire de serveurs Minecraft
 * zip.c : lecture et écriture d'archives zip avec zlib.
 */
#define _GNU_SOURCE
#include "zip.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <zlib.h>

#include "util.h"

static uint16_t rd16(const unsigned char *p)
{
	return (uint16_t)(p[0] | p[1] << 8);
}

static uint32_t rd32(const unsigned char *p)
{
	return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

void zip_close(Zip *z)
{
	if (z->f)
		fclose(z->f);
	for (int i = 0; i < z->n; i++)
		free(z->e[i].name);
	free(z->e);
	memset(z, 0, sizeof(*z));
}

int zip_open(Zip *z, const char *path)
{
	memset(z, 0, sizeof(*z));
	z->f = fopen(path, "rb");
	if (!z->f)
		return -1;
	if (fseeko(z->f, 0, SEEK_END) < 0)
		goto fail;
	off_t size = ftello(z->f);
	if (size < 22)
		goto fail;
	/* Fin du répertoire central : dans les 64 Ko + 22 derniers octets. */
	size_t tail = size < 65557 ? (size_t)size : 65557;
	unsigned char *buf = xmalloc(tail);
	fseeko(z->f, size - (off_t)tail, SEEK_SET);
	if (fread(buf, 1, tail, z->f) != tail) {
		free(buf);
		goto fail;
	}
	long eocd = -1;
	for (long i = (long)tail - 22; i >= 0; i--)
		if (rd32(buf + i) == 0x06054b50) {
			eocd = i;
			break;
		}
	if (eocd < 0) {
		free(buf);
		goto fail;
	}
	uint16_t count = rd16(buf + eocd + 10);
	uint32_t cd_size = rd32(buf + eocd + 12), cd_off = rd32(buf + eocd + 16);
	free(buf);
	if (cd_off == 0xFFFFFFFF || (off_t)cd_off + cd_size > size)
		goto fail; /* zip64 ou archive abîmée */
	unsigned char *cd = xmalloc(cd_size ? cd_size : 1);
	fseeko(z->f, cd_off, SEEK_SET);
	if (fread(cd, 1, cd_size, z->f) != cd_size) {
		free(cd);
		goto fail;
	}
	z->e = xcalloc(count ? count : 1, sizeof(ZipEntry));
	size_t p = 0;
	for (int i = 0; i < count; i++) {
		if (p + 46 > cd_size || rd32(cd + p) != 0x02014b50)
			break;
		uint16_t nlen = rd16(cd + p + 28), xlen = rd16(cd + p + 30), clen = rd16(cd + p + 32);
		if (p + 46 + nlen > cd_size)
			break;
		ZipEntry *e = &z->e[z->n++];
		e->method = rd16(cd + p + 10);
		e->crc = rd32(cd + p + 16);
		e->csize = rd32(cd + p + 20);
		e->size = rd32(cd + p + 24);
		e->local_off = rd32(cd + p + 42);
		e->name = xmalloc((size_t)nlen + 1);
		memcpy(e->name, cd + p + 46, nlen);
		e->name[nlen] = '\0';
		p += 46 + (size_t)nlen + xlen + clen;
	}
	free(cd);
	return 0;
fail:
	zip_close(z);
	return -1;
}

int zip_find(const Zip *z, const char *name)
{
	for (int i = 0; i < z->n; i++)
		if (!strcmp(z->e[i].name, name))
			return i;
	return -1;
}

/* Positionne le fichier au début des données d'une entrée. */
static int seek_data(Zip *z, const ZipEntry *e)
{
	unsigned char h[30];
	if (fseeko(z->f, e->local_off, SEEK_SET) < 0 || fread(h, 1, 30, z->f) != 30 || rd32(h) != 0x04034b50)
		return -1;
	return fseeko(z->f, (off_t)e->local_off + 30 + rd16(h + 26) + rd16(h + 28), SEEK_SET);
}

/* Décompresse une entrée vers un FILE* ou un tampon mémoire. */
static int inflate_entry(Zip *z, const ZipEntry *e, FILE *out, unsigned char *mem)
{
	if (e->csize == 0xFFFFFFFF || e->size == 0xFFFFFFFF)
		return -1;
	if (seek_data(z, e) < 0)
		return -1;
	unsigned char in[65536], ob[65536];
	uint32_t left = e->csize, crc = (uint32_t)crc32(0L, Z_NULL, 0);
	size_t written = 0;
	if (e->method == 0) {
		while (left) {
			size_t n = left < sizeof(in) ? left : sizeof(in);
			if (fread(in, 1, n, z->f) != n)
				return -1;
			crc = (uint32_t)crc32(crc, in, (uInt)n);
			if (out && fwrite(in, 1, n, out) != n)
				return -1;
			if (mem)
				memcpy(mem + written, in, n);
			written += n;
			left -= (uint32_t)n;
		}
	} else if (e->method == 8) {
		z_stream zs;
		memset(&zs, 0, sizeof(zs));
		if (inflateInit2(&zs, -MAX_WBITS) != Z_OK)
			return -1;
		int rc = Z_OK;
		while (rc != Z_STREAM_END) {
			if (zs.avail_in == 0 && left) {
				size_t n = left < sizeof(in) ? left : sizeof(in);
				if (fread(in, 1, n, z->f) != n)
					break;
				zs.next_in = in;
				zs.avail_in = (uInt)n;
				left -= (uint32_t)n;
			}
			zs.next_out = ob;
			zs.avail_out = sizeof(ob);
			rc = inflate(&zs, Z_NO_FLUSH);
			if (rc != Z_OK && rc != Z_STREAM_END)
				break;
			size_t got = sizeof(ob) - zs.avail_out;
			if (written + got > e->size) {
				rc = Z_DATA_ERROR;
				break;
			}
			crc = (uint32_t)crc32(crc, ob, (uInt)got);
			if (out && fwrite(ob, 1, got, out) != got) {
				rc = Z_ERRNO;
				break;
			}
			if (mem)
				memcpy(mem + written, ob, got);
			written += got;
			if (rc != Z_STREAM_END && zs.avail_in == 0 && !left && got == 0)
				break;
		}
		inflateEnd(&zs);
		if (rc != Z_STREAM_END)
			return -1;
	} else {
		return -1; /* méthode non gérée */
	}
	return (written == e->size && crc == e->crc) ? 0 : -1;
}

char *zip_read(Zip *z, int idx, size_t *len)
{
	if (idx < 0 || idx >= z->n)
		return NULL;
	const ZipEntry *e = &z->e[idx];
	if (e->size > 256u * 1024 * 1024)
		return NULL;
	unsigned char *mem = xmalloc((size_t)e->size + 1);
	if (inflate_entry(z, e, NULL, mem) < 0) {
		free(mem);
		return NULL;
	}
	mem[e->size] = '\0';
	if (len)
		*len = e->size;
	return (char *)mem;
}

int zip_extract(Zip *z, int idx, const char *dest)
{
	if (idx < 0 || idx >= z->n)
		return -1;
	char dir[PATH_MAX];
	sstrcpy(dir, sizeof(dir), dest);
	char *slash = strrchr(dir, '/');
	if (slash) {
		*slash = '\0';
		if (*dir && mkdir_p(dir, 0755) < 0)
			return -1;
	}
	char tmp[PATH_MAX];
	snprintf(tmp, sizeof(tmp), "%s.part", dest);
	FILE *out = fopen(tmp, "wb");
	if (!out)
		return -1;
	int rc = inflate_entry(z, &z->e[idx], out, NULL);
	if (fclose(out) != 0)
		rc = -1;
	if (rc == 0 && rename(tmp, dest) < 0)
		rc = -1;
	if (rc < 0)
		unlink(tmp);
	return rc;
}

int zip_safe_path(const char *p)
{
	if (!*p || p[0] == '/' || strchr(p, '\\') || strchr(p, ':'))
		return 0;
	/* Aucun composant ".." */
	const char *s = p;
	while (*s) {
		const char *e = strchr(s, '/');
		size_t l = e ? (size_t)(e - s) : strlen(s);
		if (l == 2 && s[0] == '.' && s[1] == '.')
			return 0;
		if (!e)
			break;
		s = e + 1;
	}
	return 1;
}

/* ---------------- Écriture ---------------- */

static void wr16(unsigned char *p, uint16_t v)
{
	p[0] = (unsigned char)v;
	p[1] = (unsigned char)(v >> 8);
}

static void wr32(unsigned char *p, uint32_t v)
{
	p[0] = (unsigned char)v;
	p[1] = (unsigned char)(v >> 8);
	p[2] = (unsigned char)(v >> 16);
	p[3] = (unsigned char)(v >> 24);
}

static void dos_time(uint16_t *t, uint16_t *d)
{
	time_t now = time(NULL);
	struct tm tm;
	localtime_r(&now, &tm);
	*t = (uint16_t)(tm.tm_hour << 11 | tm.tm_min << 5 | tm.tm_sec / 2);
	*d = (uint16_t)((tm.tm_year - 80) << 9 | (tm.tm_mon + 1) << 5 | tm.tm_mday);
}

int zipw_open(ZipWriter *w, const char *path)
{
	memset(w, 0, sizeof(*w));
	w->f = fopen(path, "wb");
	return w->f ? 0 : -1;
}

int zipw_add(ZipWriter *w, const char *name, const void *data, size_t len)
{
	if (!w->f || len > 0x7FFFFFFF)
		return -1;
	uLong bound = compressBound((uLong)len) + 64;
	unsigned char *comp = xmalloc(bound);
	z_stream zs;
	memset(&zs, 0, sizeof(zs));
	if (deflateInit2(&zs, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK) {
		free(comp);
		return -1;
	}
	zs.next_in = (Bytef *)data;
	zs.avail_in = (uInt)len;
	zs.next_out = comp;
	zs.avail_out = (uInt)bound;
	int rc = deflate(&zs, Z_FINISH);
	size_t clen = bound - zs.avail_out;
	deflateEnd(&zs);
	if (rc != Z_STREAM_END) {
		free(comp);
		return -1;
	}
	uint16_t method = 8;
	const unsigned char *payload = comp;
	if (clen >= len) { /* incompressible : stocké tel quel */
		method = 0;
		payload = data;
		clen = len;
	}
	uint32_t crc = (uint32_t)crc32(crc32(0L, Z_NULL, 0), data, (uInt)len);
	size_t nlen = strlen(name);
	unsigned char h[30];
	uint16_t t, d;
	dos_time(&t, &d);
	wr32(h, 0x04034b50);
	wr16(h + 4, 20);
	wr16(h + 6, 0x0800); /* noms en UTF-8 */
	wr16(h + 8, method);
	wr16(h + 10, t);
	wr16(h + 12, d);
	wr32(h + 14, crc);
	wr32(h + 18, (uint32_t)clen);
	wr32(h + 22, (uint32_t)len);
	wr16(h + 26, (uint16_t)nlen);
	wr16(h + 28, 0);
	int ok = fwrite(h, 1, 30, w->f) == 30 && fwrite(name, 1, nlen, w->f) == nlen &&
		 fwrite(payload, 1, clen, w->f) == clen;
	free(comp);
	if (!ok)
		return -1;
	if (w->n == w->cap) {
		w->cap = w->cap ? w->cap * 2 : 32;
		w->e = xrealloc(w->e, sizeof(ZipEntry) * (size_t)w->cap);
	}
	ZipEntry *e = &w->e[w->n++];
	e->name = xstrdup(name);
	e->crc = crc;
	e->csize = (uint32_t)clen;
	e->size = (uint32_t)len;
	e->method = method;
	e->local_off = w->off;
	w->off += (uint32_t)(30 + nlen + clen);
	return 0;
}

int zipw_add_file(ZipWriter *w, const char *name, const char *src)
{
	size_t len;
	char *data = read_file(src, &len);
	if (!data)
		return -1;
	int rc = zipw_add(w, name, data, len);
	free(data);
	return rc;
}

int zipw_close(ZipWriter *w)
{
	if (!w->f)
		return -1;
	uint32_t cd_start = w->off, cd_size = 0;
	int ok = 1;
	uint16_t t, d;
	dos_time(&t, &d);
	for (int i = 0; i < w->n; i++) {
		ZipEntry *e = &w->e[i];
		size_t nlen = strlen(e->name);
		unsigned char h[46];
		memset(h, 0, sizeof(h));
		wr32(h, 0x02014b50);
		wr16(h + 4, 0x0314); /* Unix, version 2.0 */
		wr16(h + 6, 20);
		wr16(h + 8, 0x0800);
		wr16(h + 10, e->method);
		wr16(h + 12, t);
		wr16(h + 14, d);
		wr32(h + 16, e->crc);
		wr32(h + 20, e->csize);
		wr32(h + 24, e->size);
		wr16(h + 28, (uint16_t)nlen);
		wr32(h + 38, 0100644u << 16); /* droits rw-r--r-- */
		wr32(h + 42, e->local_off);
		if (fwrite(h, 1, 46, w->f) != 46 || fwrite(e->name, 1, nlen, w->f) != nlen)
			ok = 0;
		cd_size += (uint32_t)(46 + nlen);
	}
	unsigned char end[22];
	memset(end, 0, sizeof(end));
	wr32(end, 0x06054b50);
	wr16(end + 8, (uint16_t)w->n);
	wr16(end + 10, (uint16_t)w->n);
	wr32(end + 12, cd_size);
	wr32(end + 16, cd_start);
	if (fwrite(end, 1, 22, w->f) != 22)
		ok = 0;
	if (fclose(w->f) != 0)
		ok = 0;
	for (int i = 0; i < w->n; i++)
		free(w->e[i].name);
	free(w->e);
	memset(w, 0, sizeof(*w));
	return ok ? 0 : -1;
}
