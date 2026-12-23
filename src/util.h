/* curseslight - gestionnaire de serveurs Minecraft
 * util.h : petites fonctions utilitaires (fichiers, chaînes, processus).
 */
#ifndef CSL_UTIL_H
#define CSL_UTIL_H

#include <stddef.h>
#include <sys/types.h>

#define CSL_VERSION "1.1.0"

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

#define ARRAY_LEN(a) (sizeof(a) / sizeof((a)[0]))

void *xmalloc(size_t n);
void *xcalloc(size_t n, size_t sz);
void *xrealloc(void *p, size_t n);
char *xstrdup(const char *s);
char *xasprintf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* Copie bornée qui termine toujours la chaîne. */
void sstrcpy(char *dst, size_t dstlen, const char *src);
void trim(char *s);
int str_starts(const char *s, const char *prefix);
int str_ends(const char *s, const char *suffix);

/* Nombre de caractères (points de code) d'une chaîne UTF-8. */
size_t utf8_len(const char *s);
/* Nombre d'octets correspondant aux n premiers caractères. */
size_t utf8_bytes_for(const char *s, size_t nchars);
/* Complète s avec des espaces jusqu'à width caractères (pas octets), pour
 * aligner des colonnes contenant des accents. Tampon statique tournant
 * (8 appels max dans une même expression). */
const char *upad(const char *s, int width);
/* Largeur d'affichage en colonnes (caractères larges : 2, accents : 1). */
size_t utf8_width(const char *s);
/* Nombre d'octets qui tiennent dans cols colonnes. */
size_t utf8_bytes_for_width(const char *s, size_t cols);
/* Remplace les caractères de contrôle (retours à la ligne...) par des espaces. */
void sanitize_line(char *s);

int file_exists(const char *path);
int dir_exists(const char *path);
int mkdir_p(const char *path, mode_t mode);
char *read_file(const char *path, size_t *len);
/* Écriture atomique (fichier temporaire + rename). */
int write_file(const char *path, const char *data, size_t len, mode_t mode);
int copy_file(const char *src, const char *dst, mode_t mode);
int rm_rf(const char *path);
long long dir_size(const char *path);
long long file_size(const char *path);

void fmt_bytes(long long bytes, char *buf, size_t len);
void fmt_duration(long secs, char *buf, size_t len);
void fmt_time(time_t t, char *buf, size_t len);

/* Nom de serveur valide : [A-Za-z0-9_-], 1 à 32 caractères. */
int valid_name(const char *name);
void random_password(char *buf, size_t len);

/* Lance argv[0] (cherché dans PATH), attend la fin et renvoie le code de sortie
 * (-1 si le lancement échoue). Si out != NULL, la sortie standard (et la sortie
 * d'erreur si with_stderr) est capturée dans *out (à libérer). Sinon elle est
 * envoyée vers /dev/null. cwd peut être NULL. */
int run_cmd(const char *const argv[], const char *cwd, char **out, int with_stderr);

/* Lance une commande en arrière-plan, sortie dans logfile. Renvoie le pid. */
pid_t spawn_cmd(const char *const argv[], const char *cwd, const char *logfile);

/* Vrai si un port TCP est libre (bind possible). */
int port_is_free(int port);

/* Chemin absolu de l'exécutable courant. */
const char *self_exe(void);

#endif
