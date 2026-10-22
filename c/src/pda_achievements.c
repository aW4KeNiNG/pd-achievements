/*
	PlaydateSquad Achievements Library — C reference implementation
	Core module: initialization, granting, progress, persistence.

	Released to the public domain under the Unlicense <https://unlicense.org>.
*/
#include <stdlib.h>
#include <string.h>
#include "pda_internal.h"

typedef struct {
	PlaydateAPI* pd;
	bool initialized;
	bool quiet;
	bool save_on_change;
	int  build_number;
	pda_game_data_t data;
	pda__pdxinfo_t pdxinfo;      /* owns the strings the data view may point to */
	pda_event_fn event_fn;
	void* event_ud;
} pda__state_t;

static pda__state_t s;

#define LOG(...) pda__log(s.pd, s.quiet, __VA_ARGS__)

int pda__score(const pda_achievement_def_t* def)
{
	if (def->score_value == 0) return 1;
	if (def->score_value == PDA_SCORE_OPTIONAL) return 0;
	return def->score_value;
}

static void free_state(void)
{
	if (s.pd) {
		pda__free(s.pd, s.data.achievements);
		pda__free_pdxinfo(s.pd, &s.pdxinfo);
	}
	memset(&s, 0, sizeof s);
}

void pda__reset_for_tests(void)
{
	free_state();
}

static pda_achievement_t* find(const char* id)
{
	if (!s.initialized || !id) return NULL;
	for (int i = 0; i < s.data.count; i++)
		if (strcmp(s.data.achievements[i].def.id, id) == 0) return &s.data.achievements[i];
	return NULL;
}

static void emit(pda_event_t ev, const char* id, int previous_progress)
{
	if (s.event_fn) s.event_fn(ev, id, previous_progress, s.event_ud);
}

/* Lua validate_gamedata: configured value, else pdxinfo value (logged), else warning. */
static void resolve_field(const char** slot, const char* configured, const char* from_pdxinfo, const char* field)
{
	if (configured) { *slot = configured; return; }
	if (from_pdxinfo) {
		*slot = from_pdxinfo;
		LOG("%s not configured: defaulting to \"%s\"", field, from_pdxinfo);
		return;
	}
	*slot = NULL;
	LOG("WARNING: %s not configured AND not present in pdxinfo metadata", field);
}

static pda_result_t validate_def(const pda_achievement_def_t* d)
{
	if (!d->id) { LOG("expected 'id' to be a string, got NULL"); return PDA_ERR_INVALID_FIELD; }
	if (!d->name) { LOG("expected 'name' to be a string, got NULL"); return PDA_ERR_INVALID_FIELD; }
	if (!d->description) { LOG("expected 'description' to be a string, got NULL"); return PDA_ERR_INVALID_FIELD; }
	if (d->score_value < 0 && d->score_value != PDA_SCORE_OPTIONAL) { LOG("field 'scoreValue' cannot be less than 0"); return PDA_ERR_INVALID_FIELD; }
	if (d->progress_max < 0) { LOG("field 'progressMax' cannot be less than 0"); return PDA_ERR_INVALID_FIELD; }
	if (d->icon_locked && !d->icon) LOG("WARNING: achievement '%s' has iconLocked without icon; the schema requires both", d->id);
	return PDA_OK;
}

/* ---------- JSON output helper shared by the local save and the shared export ---------- */
static void write_cb(void* ud, const char* str, int len)
{
	s.pd->file->write((SDFile*)ud, str, (unsigned)len);
}

static void write_json_file(const char* path, int pretty, void (*body)(json_encoder*))
{
	SDFile* f = s.pd->file->open(path, kFileWrite);
	if (!f) {
		LOG("achievements: cannot write '%s': %s", path, s.pd->file->geterr());
		return;
	}
	json_encoder e;
	s.pd->json->initEncoder(&e, write_cb, f, pretty);
	body(&e);
	s.pd->file->close(f);
}

/* ---------- local save: {"grantedAt":{id:secs},"progress":{id:n}} ---------- */
typedef enum { SEC_NONE, SEC_GRANTED, SEC_PROGRESS } save_section;
typedef struct { save_section section; int depth; } save_ctx;

static void sv_error(json_decoder* d, const char* err, int line)
{
	(void)d;
	LOG("achievements: cannot parse %s (line %d): %s", PDA_DATA_FILE_NAME, line, err);
}

static void sv_will(json_decoder* d, const char* name, json_value_type type)
{
	save_ctx* c = d->userdata;
	c->depth++;
	if (c->depth == 2 && type == kJSONTable && name) {
		if (strcmp(name, "grantedAt") == 0) c->section = SEC_GRANTED;
		else if (strcmp(name, "progress") == 0) c->section = SEC_PROGRESS;
		else c->section = SEC_NONE;
	}
}

static void* sv_did(json_decoder* d, const char* name, json_value_type type)
{
	(void)name; (void)type;
	save_ctx* c = d->userdata;
	c->depth--;
	if (c->depth < 2) c->section = SEC_NONE;
	return NULL;
}

static void sv_value(json_decoder* d, const char* key, json_value value)
{
	save_ctx* c = d->userdata;
	if (c->depth != 2 || c->section == SEC_NONE) return;
	if (value.type != kJSONInteger && value.type != kJSONFloat) return;
	pda_achievement_t* a = find(key);
	if (!a) return;
	if (c->section == SEC_GRANTED) a->granted_at = (uint32_t)json_intValue(value);
	else if (a->def.progress_max > 0) a->progress = json_intValue(value);
}

static int read_cb(void* ud, uint8_t* buf, int len)
{
	return s.pd->file->read((SDFile*)ud, buf, (unsigned)len);
}

static void load_local_save(void)
{
	SDFile* f = s.pd->file->open(PDA_DATA_FILE_NAME, kFileReadData);
	if (!f) return;
	save_ctx ctx = { SEC_NONE, 0 };
	json_decoder dec;
	memset(&dec, 0, sizeof dec);
	dec.decodeError = sv_error;
	dec.willDecodeSublist = sv_will;
	dec.didDecodeTableValue = sv_value;
	dec.didDecodeSublist = sv_did;
	dec.userdata = &ctx;
	json_reader reader = { read_cb, f };
	json_value out;
	s.pd->json->decode(&dec, reader, &out);
	s.pd->file->close(f);
}

static void save_body(json_encoder* e)
{
	e->startTable(e);
	e->addTableMember(e, "grantedAt", 9);
	e->startTable(e);
	for (int i = 0; i < s.data.count; i++) {
		const pda_achievement_t* a = &s.data.achievements[i];
		if (a->granted_at == 0) continue;
		e->addTableMember(e, a->def.id, (int)strlen(a->def.id));
		e->writeInt(e, (int)a->granted_at);
	}
	e->endTable(e);
	e->addTableMember(e, "progress", 8);
	e->startTable(e);
	for (int i = 0; i < s.data.count; i++) {
		const pda_achievement_t* a = &s.data.achievements[i];
		if (a->progress <= 0) continue;
		e->addTableMember(e, a->def.id, (int)strlen(a->def.id));
		e->writeInt(e, a->progress);
	}
	e->endTable(e);
	e->endTable(e);
}

static void write_local_save(void)
{
	write_json_file(PDA_DATA_FILE_NAME, 0, save_body);
}

/* ---------- shared export: the file readers like Trophy Case consume ---------- */
static void add_str(json_encoder* e, const char* key, const char* v)
{
	if (!v) return;
	e->addTableMember(e, key, (int)strlen(key));
	e->writeString(e, v, (int)strlen(v));
}
static void add_int(json_encoder* e, const char* key, int v)
{
	e->addTableMember(e, key, (int)strlen(key));
	e->writeInt(e, v);
}
static void add_true(json_encoder* e, const char* key)
{
	e->addTableMember(e, key, (int)strlen(key));
	e->writeTrue(e);
}

static void export_body(json_encoder* e)
{
	e->startTable(e);
	add_str(e, "specVersion", s.data.spec_version);
	add_str(e, "gameID", s.data.game_id);
	add_str(e, "name", s.data.name);
	add_str(e, "author", s.data.author);
	add_str(e, "description", s.data.description);
	add_str(e, "version", s.data.version);
	add_str(e, "iconPath", s.data.icon_path);
	add_str(e, "cardPath", s.data.card_path);
	e->addTableMember(e, "achievements", 12);
	e->startArray(e);
	for (int i = 0; i < s.data.count; i++) {
		const pda_achievement_t* a = &s.data.achievements[i];
		const pda_achievement_def_t* d = &a->def;
		e->addArrayMember(e);
		e->startTable(e);
		add_str(e, "id", d->id);
		add_str(e, "name", d->name);
		add_str(e, "description", d->description);
		add_str(e, "descriptionLocked", d->description_locked);
		add_str(e, "icon", d->icon);
		add_str(e, "iconLocked", d->icon_locked);
		if (d->is_secret) add_true(e, "isSecret");
		if (d->progress_max != 0) {
			add_int(e, "progressMax", d->progress_max);
			if (a->progress != 0) add_int(e, "progress", a->progress);
			if (d->progress_is_percentage) add_true(e, "progressIsPercentage");
		}
		if (pda__score(d) != 1) add_int(e, "scoreValue", pda__score(d));
		if (a->granted_at != 0) add_int(e, "grantedAt", (int)a->granted_at);
		e->endTable(e);
	}
	e->endArray(e);
	e->endTable(e);
}

static void export_shared(void)
{
	char* path = pda__path_data_file(s.pd, s.data.game_id);
	write_json_file(path, 1, export_body);
	pda__free(s.pd, path);
}

/* ---------- image export: copies icons into /Shared once per build number ---------- */
typedef struct { char** paths; int count; } copied_list;

static bool was_copied(const copied_list* l, const char* path)
{
	for (int i = 0; i < l->count; i++) if (strcmp(l->paths[i], path) == 0) return true;
	return false;
}

/* rel: path without extension as configured; dst_dir: directory ending in '/' */
static void copy_image(const char* rel, const char* dst_dir, copied_list* l)
{
	char* src = pda__force_extension(s.pd, rel, ".pdi");
	if (!src) return;
	if (was_copied(l, src)) { pda__free(s.pd, src); return; }
	char* dst = pda__format(s.pd, "%s%s", dst_dir, src);
	if (dst) { pda__copy_file(s.pd, src, dst); pda__free(s.pd, dst); }
	l->paths[l->count++] = src;   /* kept for de-duplication; freed by the caller */
}

static void export_images(void)
{
	char* dir = pda__path_images_dir(s.pd, s.data.game_id);
	char* verpath = pda__path_images_version(s.pd, s.data.game_id);
	char* root = pda__path_game_root(s.pd, s.data.game_id);
	if (!dir || !verpath || !root) goto done;
	pda__mkdir_p(s.pd, dir);

	size_t len;
	char* ver = pda__read_file(s.pd, verpath, PDA_SHARED_READ_MODE, &len);
	if (ver) {
		long seen = strtol(ver, NULL, 10);
		pda__free(s.pd, ver);
		if (seen >= (long)s.build_number) goto done;
	}

	copied_list l = { NULL, 0 };
	l.paths = pda__alloc(s.pd, (size_t)(2 * s.data.count + 2) * sizeof(char*));
	if (!l.paths) goto done;
	for (int i = 0; i < s.data.count; i++) {
		const pda_achievement_def_t* d = &s.data.achievements[i].def;
		if (d->icon) copy_image(d->icon, dir, &l);
		if (d->icon_locked) copy_image(d->icon_locked, dir, &l);
	}
	if (s.data.icon_path) copy_image(s.data.icon_path, root, &l);
	if (s.data.card_path) copy_image(s.data.card_path, root, &l);
	for (int i = 0; i < l.count; i++) pda__free(s.pd, l.paths[i]);
	pda__free(s.pd, l.paths);

	char* buf = pda__format(s.pd, "%d", s.build_number);
	if (buf) {
		pda__write_file(s.pd, verpath, buf, strlen(buf));
		pda__free(s.pd, buf);
	}

done:
	pda__free(s.pd, dir);
	pda__free(s.pd, verpath);
	pda__free(s.pd, root);
}

/* ---------- public API ---------- */
pda_result_t pda_init(PlaydateAPI* pd, const pda_config_t* cfg)
{
	if (s.initialized) {
		pda__log(pd, false, "achievements: already initialized");
		return PDA_ERR_ALREADY_INITIALIZED;
	}
	if (!pd || !cfg || cfg->achievement_count < 0 || (cfg->achievement_count > 0 && !cfg->achievements)) {
		if (pd) pda__log(pd, false, "achievements: invalid configuration");
		return PDA_ERR_INVALID_FIELD;
	}
	memset(&s, 0, sizeof s);
	s.pd = pd;
	s.quiet = cfg->quiet;
	s.save_on_change = cfg->save_on_grant_or_revoke;

	LOG("------");
	LOG("Initializing achievements...");

	pda__read_pdxinfo(pd, &s.pdxinfo);
	s.build_number = s.pdxinfo.build_number;

	resolve_field(&s.data.name, cfg->name, s.pdxinfo.name, "name");
	resolve_field(&s.data.author, cfg->author, s.pdxinfo.author, "author");
	resolve_field(&s.data.description, cfg->description, s.pdxinfo.description, "description");
	resolve_field(&s.data.version, cfg->version, s.pdxinfo.version, "version");

	if (cfg->game_id) {
		s.data.game_id = cfg->game_id;
	} else if (s.pdxinfo.bundle_id) {
		pda__strip_user_prefix(s.pdxinfo.bundle_id);
		s.data.game_id = s.pdxinfo.bundle_id;
		LOG("gameID not configured: defaulting to \"%s\"", s.data.game_id);
	} else {
		LOG("ERROR: gameID not configured AND bundleID not present in pdxinfo metadata");
		free_state();
		return PDA_ERR_MISSING_GAME_ID;
	}
	s.data.spec_version = PDA_SPEC_VERSION;
	s.data.icon_path = cfg->icon_path;
	s.data.card_path = cfg->card_path;
	LOG("game version saved as \"%s\"", s.data.version ? s.data.version : "");
	LOG("specification version saved as \"%s\"", s.data.spec_version);

	if (cfg->achievement_count == 0) LOG("WARNING: no achievements configured");

	s.data.count = cfg->achievement_count;
	if (s.data.count > 0) {
		s.data.achievements = pda__alloc(pd, (size_t)s.data.count * sizeof(pda_achievement_t));
		if (!s.data.achievements) { free_state(); return PDA_ERR_OUT_OF_MEMORY; }
	}
	for (int i = 0; i < s.data.count; i++) {
		const pda_achievement_def_t* d = &cfg->achievements[i];
		pda_result_t r = validate_def(d);
		if (r != PDA_OK) { free_state(); return r; }
		for (int j = 0; j < i; j++) {
			if (strcmp(cfg->achievements[j].id, d->id) == 0) {
				LOG("achievement id '%s' defined multiple times", d->id);
				free_state();
				return PDA_ERR_DUPLICATE_ID;
			}
		}
		s.data.achievements[i].def = *d;
	}
	s.initialized = true;   /* find() works from here on */

	load_local_save();

	char* root = pda__path_game_root(pd, s.data.game_id);
	pda__mkdir_p(pd, root);
	pda__free(pd, root);
	export_shared();
	export_images();

	LOG("files exported to /Shared");
	LOG("Achievements have been initialized!");
	LOG("------");
	return PDA_OK;
}

const pda_achievement_t* pda_get_info(const char* id)
{
	return find(id);
}

bool pda_is_granted(const char* id)
{
	const pda_achievement_t* a = find(id);
	return a && a->granted_at != 0;
}

const pda_game_data_t* pda_game_data(void)
{
	return s.initialized ? &s.data : NULL;
}

void pda_set_event_callback(pda_event_fn fn, void* userdata)
{
	s.event_fn = fn;
	s.event_ud = userdata;
}

void pda_get_event_callback(pda_event_fn* fn, void** userdata)
{
	if (fn) *fn = s.event_fn;
	if (userdata) *userdata = s.event_ud;
}

bool pda_grant(const char* id)
{
	pda_achievement_t* a = find(id);
	if (!a) {
		LOG("attempt to grant unconfigured achievement '%s'", id ? id : "(null)");
		return false;
	}
	uint32_t now = s.pd->system->getSecondsSinceEpoch(NULL);
	if (a->granted_at != 0 && a->granted_at <= now) return false;
	a->granted_at = now;
	emit(PDA_EVENT_GRANT, a->def.id, a->progress);
	if (s.save_on_change) pda_save();
	return true;
}

bool pda_revoke(const char* id)
{
	pda_achievement_t* a = find(id);
	if (!a) {
		LOG("attempt to revoke unconfigured achievement '%s'", id ? id : "(null)");
		return false;
	}
	a->granted_at = 0;
	emit(PDA_EVENT_REVOKE, a->def.id, a->progress);
	if (s.save_on_change) pda_save();
	return true;
}

bool pda_advance_to(const char* id, int value)
{
	pda_achievement_t* a = find(id);
	if (!a) {
		LOG("attempt to progress unconfigured achievement '%s'", id ? id : "(null)");
		return false;
	}
	if (a->def.progress_max == 0) {
		LOG("attempt to progress an achievement without a configured 'progressMax'");
		return false;
	}
	int previous = a->progress;
	int progress = value < 0 ? 0 : value > a->def.progress_max ? a->def.progress_max : value;
	if (progress == a->def.progress_max) pda_grant(a->def.id);
	else if (a->granted_at != 0) pda_revoke(a->def.id);
	a->progress = progress;
	emit(PDA_EVENT_ADVANCE, a->def.id, previous);
	return true;
}

bool pda_advance(const char* id, int delta)
{
	pda_achievement_t* a = find(id);
	if (!a) {
		LOG("attempt to progress unconfigured achievement '%s'", id ? id : "(null)");
		return false;
	}
	if (a->def.progress_max == 0) {
		LOG("attempt to progress an achievement without a configured 'progressMax'");
		return false;
	}
	return pda_advance_to(a->def.id, a->progress + delta);
}

float pda__completion_of(const pda_game_data_t* d)
{
	float total = 0.0f, obtained = 0.0f;
	for (int i = 0; d && i < d->count; i++) {
		const pda_achievement_t* a = &d->achievements[i];
		float w = (float)pda__score(&a->def);
		total += w;
		if (a->granted_at != 0) obtained += w;
		else if (a->def.progress_max > 0 && a->progress > 0) obtained += w * ((float)a->progress / (float)a->def.progress_max);
	}
	return total > 0.0f ? obtained / total : 1.0f;
}

float pda_completion_percentage(void)
{
	return pda__completion_of(s.initialized ? &s.data : NULL);
}

PlaydateAPI* pda__pd(void)
{
	return s.initialized ? s.pd : NULL;
}

void pda_save(void)
{
	if (!s.initialized) return;
	export_shared();
	write_local_save();
}
