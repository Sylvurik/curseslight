/* curseslight - gestionnaire de serveurs Minecraft
 * hash.h : empreintes SHA-1 et SHA-512 (vérification des téléchargements, identification
 *          des mods auprès de Modrinth).
 */
#ifndef CSL_HASH_H
#define CSL_HASH_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
	uint32_t h[5];
	uint64_t len;
	unsigned char buf[64];
	size_t nbuf;
} Sha1;

void sha1_init(Sha1 *c);
void sha1_update(Sha1 *c, const void *data, size_t len);
void sha1_final(Sha1 *c, unsigned char out[20]);
/* Empreinte hexadécimale (41 octets) d'un bloc mémoire ou d'un fichier. */
void sha1_hex(const void *data, size_t len, char out[41]);
int sha1_file(const char *path, char out[41]);

/* SHA-512 hexadécimal (129 octets) d'un fichier ou d'un bloc mémoire. */
int sha512_file(const char *path, char out[129]);
void sha512_hex(const void *data, size_t len, char out[129]);

#endif
