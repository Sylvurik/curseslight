/* curseslight - gestionnaire de serveurs Minecraft
 * i18n.h : traductions (français / anglais).
 *
 * Les textes sont dans i18n_strings.h, sous la forme
 *   MSG(IDENTIFIANT, "texte français", "english text")
 * Pour ajouter une langue : ajouter une colonne et une entrée dans Lang.
 */
#ifndef CSL_I18N_H
#define CSL_I18N_H

typedef enum {
#define MSG(id, fr, en) id,
#include "i18n_strings.h"
#undef MSG
	M__COUNT
} MsgId;

typedef enum { LANG_FR = 0, LANG_EN = 1 } Lang;

/* Choisit la langue : "fr", "en" ou "auto" (variable LANG, français par défaut). */
void i18n_set(const char *lang);
Lang i18n_lang(void);
const char *i18n_get(MsgId id);

#define _(id) i18n_get(id)

#endif
