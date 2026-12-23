/* curseslight - gestionnaire de serveurs Minecraft
 * download.h : téléchargements HTTP(S) avec libcurl.
 */
#ifndef CSL_DOWNLOAD_H
#define CSL_DOWNLOAD_H

#include <stddef.h>

/* Rappel de progression : renvoyer une valeur non nulle pour annuler. */
typedef int (*dl_progress_fn)(void *ud, long long now, long long total);

void dl_global_init(void);
void dl_global_cleanup(void);

/* Télécharge en mémoire (*out terminé par '\0', à libérer). 0 si ok. */
int dl_to_mem(const char *url, char **out, size_t *len, char *err, size_t errlen);
/* Télécharge dans un fichier (via un fichier temporaire). 0 si ok. */
int dl_to_file(const char *url, const char *path, dl_progress_fn cb, void *ud, char *err, size_t errlen);

/* POST d'un corps JSON, réponse en mémoire (*out à libérer). 0 si ok. */
int dl_post_json(const char *url, const char *json, char **out, char *err, size_t errlen);
/* Encode une chaîne pour une URL (à libérer). */
char *dl_escape(const char *s);

#endif
