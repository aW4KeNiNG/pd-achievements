/*
	PlaydateSquad Achievements Library — C reference implementation
	Crossgame module: read the shared achievement data written by other games.

	Released to the public domain under the Unlicense <https://unlicense.org>.
*/
#include <stdlib.h>
#include <string.h>
#include "pda_internal.h"

/* The Lua module raises if the core is not loaded; here there is no pd to log through, so calls just fail. */
#define REQUIRE_PD(pd, fail) PlaydateAPI* pd = pda__pd(); if (!pd) { return fail; }

bool pda_crossgame_game_played(const char* game_id)
{
	REQUIRE_PD(pd, false);
	if (!game_id) return false;
	char* root = pda__path_game_root(pd, game_id);
	bool played = root && pda__dir_exists(pd, root);
	pda__free(pd, root);
	return played;
}

/* ---------- list_games ---------- */
typedef struct { PlaydateAPI* pd; char** ids; int count; int cap; } list_ctx;

static void list_cb(const char* name, void* ud)
{
	list_ctx* c = ud;
	size_t n = strlen(name);
	if (n < 2 || name[n - 1] != '/') return;   /* only subfolders */
	if (c->count == c->cap) {
		int cap = c->cap ? c->cap * 2 : 8;
		char** grown = c->pd->system->realloc(c->ids, (size_t)cap * sizeof(char*));
		if (!grown) return;
		c->ids = grown; c->cap = cap;
	}
	c->ids[c->count] = pda__format(c->pd, "%.*s", (int)(n - 1), name);
	if (c->ids[c->count]) c->count++;
}

int pda_crossgame_list_games(char*** out_ids)
{
	if (out_ids) *out_ids = NULL;
	REQUIRE_PD(pd, -1);
	if (!out_ids) return -1;
	list_ctx c = { pd, NULL, 0, 0 };
	if (pd->file->listfiles(PDA_SHARED_ROOT, list_cb, &c, 0) != 0) {
		pda_crossgame_free_list(c.ids, c.count);
		return -1;
	}
	*out_ids = c.ids;
	return c.count;
}

void pda_crossgame_free_list(char** ids, int count)
{
	PlaydateAPI* pd = pda__pd();
	if (!pd || !ids) return;
	for (int i = 0; i < count; i++) pda__free(pd, ids[i]);
	pda__free(pd, ids);
}

/* ---------- get_data: two SAX passes over the shared file ---------- */
typedef struct {
	PlaydateAPI* pd;
	pda_game_data_t* data;   /* NULL on the counting pass */
	int depth;               /* 1 = root table, 2 = achievements array, 3 = one achievement */
	bool in_achievements;
	int index;               /* achievement being filled (pass 2) or counted (pass 1), 1-based */
	bool failed;
} load_ctx;

static void ld_error(json_decoder* d, const char* err, int line)
{
	load_ctx* c = d->userdata;
	c->failed = true;
	pda__log(c->pd, false, "crossgame: cannot parse shared file (line %d): %s", line, err);
}

static void ld_will(json_decoder* d, const char* name, json_value_type type)
{
	load_ctx* c = d->userdata;
	c->depth++;
	if (c->depth == 2 && type == kJSONArray && name && strcmp(name, "achievements") == 0) c->in_achievements = true;
	if (c->depth == 3 && c->in_achievements && type == kJSONTable) c->index++;
}

static void* ld_did(json_decoder* d, const char* name, json_value_type type)
{
	(void)name; (void)type;
	load_ctx* c = d->userdata;
	if (c->depth == 2) c->in_achievements = false;
	c->depth--;
	return NULL;
}

static char* dup_str(load_ctx* c, json_value v)
{
	return v.type == kJSONString ? pda__strdup(c->pd, v.data.stringval) : NULL;
}

static bool truthy(json_value v) { return v.type == kJSONTrue || (v.type == kJSONInteger && v.data.intval != 0); }

static void ld_value(json_decoder* d, const char* key, json_value v)
{
	load_ctx* c = d->userdata;
	if (!c->data) return;   /* counting pass */
	if (c->depth == 1) {
		pda_game_data_t* g = c->data;
		if (strcmp(key, "specVersion") == 0) g->spec_version = dup_str(c, v);
		else if (strcmp(key, "gameID") == 0) g->game_id = dup_str(c, v);
		else if (strcmp(key, "name") == 0) g->name = dup_str(c, v);
		else if (strcmp(key, "author") == 0) g->author = dup_str(c, v);
		else if (strcmp(key, "description") == 0) g->description = dup_str(c, v);
		else if (strcmp(key, "version") == 0) g->version = dup_str(c, v);
		else if (strcmp(key, "iconPath") == 0) g->icon_path = dup_str(c, v);
		else if (strcmp(key, "cardPath") == 0) g->card_path = dup_str(c, v);
		return;
	}
	if (c->depth != 3 || !c->in_achievements || c->index < 1 || c->index > c->data->count) return;
	pda_achievement_t* a = &c->data->achievements[c->index - 1];
	if (strcmp(key, "id") == 0) a->def.id = dup_str(c, v);
	else if (strcmp(key, "name") == 0) a->def.name = dup_str(c, v);
	else if (strcmp(key, "description") == 0) a->def.description = dup_str(c, v);
	else if (strcmp(key, "descriptionLocked") == 0) a->def.description_locked = dup_str(c, v);
	else if (strcmp(key, "icon") == 0) a->def.icon = dup_str(c, v);
	else if (strcmp(key, "iconLocked") == 0) a->def.icon_locked = dup_str(c, v);
	else if (strcmp(key, "isSecret") == 0) a->def.is_secret = truthy(v);
	else if (strcmp(key, "progressIsPercentage") == 0) a->def.progress_is_percentage = truthy(v);
	else if (strcmp(key, "progressMax") == 0) a->def.progress_max = json_intValue(v);
	else if (strcmp(key, "progress") == 0) a->progress = json_intValue(v);
	else if (strcmp(key, "grantedAt") == 0) a->granted_at = (uint32_t)json_intValue(v);
	else if (strcmp(key, "scoreValue") == 0) { int sv = json_intValue(v); a->def.score_value = sv == 0 ? PDA_SCORE_OPTIONAL : sv; }
}

static bool run_pass(load_ctx* c, const char* text)
{
	json_decoder dec;
	memset(&dec, 0, sizeof dec);
	dec.decodeError = ld_error;
	dec.willDecodeSublist = ld_will;
	dec.didDecodeTableValue = ld_value;
	dec.didDecodeSublist = ld_did;
	dec.userdata = c;
	c->depth = 0; c->in_achievements = false; c->index = 0; c->failed = false;
	json_value out;
	c->pd->json->decodeString(&dec, text, &out);
	return !c->failed;
}

static void free_str(PlaydateAPI* pd, const char* s) { pda__free(pd, (void*)s); }

void pda_crossgame_free_data(pda_game_data_t* d)
{
	PlaydateAPI* pd = pda__pd();
	if (!pd || !d) return;
	for (int i = 0; i < d->count; i++) {
		pda_achievement_def_t* a = &d->achievements[i].def;
		free_str(pd, a->id); free_str(pd, a->name); free_str(pd, a->description);
		free_str(pd, a->description_locked); free_str(pd, a->icon); free_str(pd, a->icon_locked);
	}
	pda__free(pd, d->achievements);
	free_str(pd, d->game_id); free_str(pd, d->name); free_str(pd, d->author); free_str(pd, d->description);
	free_str(pd, d->version); free_str(pd, d->spec_version); free_str(pd, d->icon_path); free_str(pd, d->card_path);
	pda__free(pd, d);
}

pda_game_data_t* pda_crossgame_get_data(const char* game_id)
{
	REQUIRE_PD(pd, NULL);
	if (!game_id) return NULL;
	char* path = pda__path_data_file(pd, game_id);
	size_t len;
	char* text = path ? pda__read_file(pd, path, PDA_SHARED_READ_MODE, &len) : NULL;
	pda__free(pd, path);
	if (!text) {
		pda__log(pd, false, "crossgame: no achievement data for game '%s' was found.", game_id);
		return NULL;
	}
	load_ctx c = { pd, NULL, 0, false, 0, false };
	pda_game_data_t* d = NULL;
	if (!run_pass(&c, text)) goto fail;
	d = pda__alloc(pd, sizeof *d);
	if (!d) goto fail;
	d->count = c.index;
	if (d->count > 0) {
		d->achievements = pda__alloc(pd, (size_t)d->count * sizeof(pda_achievement_t));
		if (!d->achievements) goto fail;
	}
	c.data = d;
	if (!run_pass(&c, text)) goto fail;
	if (!d->spec_version) {
		pda__log(pd, false, "crossgame: achievement file for '%s' was found but not valid.", game_id);
		goto fail;
	}
	d->completion_percentage = pda__completion_of(d);
	pda__free(pd, text);
	return d;
fail:
	pda_crossgame_free_data(d);
	pda__free(pd, text);
	return NULL;
}

/* ---------- load_image ---------- */
LCDBitmap* pda_crossgame_load_image(const char* game_id, const char* path)
{
	REQUIRE_PD(pd, NULL);
	if (!game_id || !path) return NULL;
	char* dir = pda__path_images_dir(pd, game_id);
	char* full = dir ? pda__format(pd, "%s%s", dir, path) : NULL;
	pda__free(pd, dir);
	if (!full) return NULL;
	const char* err = NULL;
	LCDBitmap* bmp = pd->graphics->loadBitmap(full, &err);
	if (!bmp) pda__log(pd, false, "crossgame: cannot load image '%s': %s", full, err ? err : "unknown error");
	pda__free(pd, full);
	return bmp;
}
