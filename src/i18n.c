/* curseslight - gestionnaire de serveurs Minecraft
 * i18n.c : traductions (français / anglais).
 */
#include "i18n.h"

#include <stdlib.h>
#include <string.h>

static const char *const g_fr[] = {
#define MSG(id, fr, en) fr,
#include "i18n_strings.h"
#undef MSG
};

static const char *const g_en[] = {
#define MSG(id, fr, en) en,
#include "i18n_strings.h"
#undef MSG
};

static Lang g_lang = LANG_FR;

void i18n_set(const char *lang)
{
	if (lang && !strcmp(lang, "en")) {
		g_lang = LANG_EN;
	} else if (lang && !strcmp(lang, "fr")) {
		g_lang = LANG_FR;
	} else {
		const char *v = getenv("LC_ALL");
		if (!v || !*v)
			v = getenv("LC_MESSAGES");
		if (!v || !*v)
			v = getenv("LANG");
		g_lang = (v && !strncmp(v, "en", 2)) ? LANG_EN : LANG_FR;
	}
}

Lang i18n_lang(void)
{
	return g_lang;
}

const char *i18n_get(MsgId id)
{
	if ((int)id < 0 || id >= M__COUNT)
		return "?";
	return g_lang == LANG_EN ? g_en[id] : g_fr[id];
}
