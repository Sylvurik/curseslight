/* curseslight - gestionnaire de serveurs Minecraft
 * players.c : joueurs connectés, whitelist, opérateurs, bannis.
 */
#define _GNU_SOURCE
#include "players.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../third_party/cJSON.h"

/* Formats connus :
 *  "There are 2 of a max of 20 players online: Alice, Bob"   (1.13+)
 *  "There are 2/20 players online:Alice, Bob"                 (anciennes versions)
 */
int players_parse_list(const char *resp, PlayerList *pl)
{
	memset(pl, 0, sizeof(*pl));
	const char *p = resp;
	while (*p && !isdigit((unsigned char)*p))
		p++;
	if (!*p)
		return -1;
	pl->online = (int)strtol(p, (char **)&p, 10);
	while (*p && !isdigit((unsigned char)*p) && *p != ':')
		p++;
	if (isdigit((unsigned char)*p))
		pl->max = (int)strtol(p, (char **)&p, 10);
	const char *colon = strchr(p, ':');
	if (!colon)
		return 0;
	colon++;
	char *copy = xstrdup(colon);
	char *save = NULL;
	for (char *t = strtok_r(copy, ",\n", &save); t && pl->n < MAX_PLAYERS; t = strtok_r(NULL, ",\n", &save)) {
		trim(t);
		/* Certaines versions ajoutent l'UUID entre parenthèses. */
		char *paren = strchr(t, ' ');
		if (paren)
			*paren = '\0';
		if (*t)
			sstrcpy(pl->names[pl->n++], sizeof(pl->names[0]), t);
	}
	free(copy);
	return 0;
}

int players_read_file(const Server *s, PlayerFile f, char (**out)[48])
{
	static const char *files[] = {"whitelist.json", "ops.json", "banned-players.json", "banned-ips.json"};
	*out = NULL;
	char p[PATH_MAX];
	snprintf(p, sizeof(p), "%s/%s", s->dir, files[f]);
	char *data = read_file(p, NULL);
	if (!data)
		return 0;
	cJSON *root = cJSON_Parse(data);
	free(data);
	if (!cJSON_IsArray(root)) {
		cJSON_Delete(root);
		return 0;
	}
	int n = cJSON_GetArraySize(root), k = 0;
	char(*v)[48] = xcalloc((size_t)(n ? n : 1), 48);
	cJSON *it;
	cJSON_ArrayForEach(it, root)
	{
		cJSON *name = cJSON_GetObjectItemCaseSensitive(it, f == PF_BANNED_IPS ? "ip" : "name");
		if (cJSON_IsString(name))
			sstrcpy(v[k++], 48, name->valuestring);
	}
	cJSON_Delete(root);
	*out = v;
	return k;
}
