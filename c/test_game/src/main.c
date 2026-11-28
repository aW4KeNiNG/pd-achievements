#include <stdio.h>
#include <string.h>
#include "pd_achievements.h"
#include "pda_internal.h"   /* pda__toasts_reset, to switch toast styles at runtime */

static PlaydateAPI* pd;
static int cursor;

/* Same data as test_game/main.lua */
static const pda_achievement_def_t DEFS[] = {
	{ .id = "test_achievement",   .name = "Achievement 1 Name", .description = "Achievement 1 Description", .icon = "test", .icon_locked = "test_locked" },
	{ .id = "test_achievement_2", .name = "Achievement 2 Name", .description = "Achievement 2 Description", .score_value = PDA_SCORE_OPTIONAL, .icon = "test", .icon_locked = "test_locked" },
	{ .id = "test_achievement_3", .name = "Achievement 3 Name", .description = "Achievement 3 Description", .icon = "test", .progress_max = 5 },
	{ .id = "test_achievement_4", .name = "Achievement 4 Name", .description = "Achievement 4 Description", .is_secret = true, .progress_max = 5 },
	{ .id = "test_achievement_5", .name = "Achievement 5 Name", .description = "Achievement 5 Description", .is_secret = true, .icon_locked = "test_locked" },
};

static void toggle(const char* id)
{
	if (pda_is_granted(id)) { pd->system->logToConsole("revoking %s", id); pda_revoke(id); }
	else { pd->system->logToConsole("granting %s", id); pda_grant(id); }
}
static void o_toggle1(void) { toggle("test_achievement"); }
static void o_toggle2(void) { toggle("test_achievement_2"); }
static void o_3m(void) { pda_advance("test_achievement_3", -1); }
static void o_3p(void) { pda_advance("test_achievement_3", 1); }
static void o_4m(void) { pda_advance("test_achievement_4", -1); }
static void o_4p(void) { pda_advance("test_achievement_4", 1); }
static void o_toggle5(void) { toggle("test_achievement_5"); }
static void o_grant_invalid(void) { pda_grant("invalid"); }
static void o_revoke_invalid(void) { pda_revoke("invalid"); }
static void o_save(void) { pd->system->logToConsole("saving/exporting"); pda_save(); }

/* Mirrors test_game/generate_data.lua: random games under /Shared for viewer testing. */
static unsigned rng_state = 12345u;
static int rnd(int lo, int hi) { rng_state = rng_state * 1103515245u + 12345u; return lo + (int)((rng_state >> 16) % (unsigned)(hi - lo + 1)); }

static void wcb(void* ud, const char* str, int len) { pd->file->write((SDFile*)ud, str, (unsigned)len); }
static void add_s(json_encoder* e, const char* k, const char* v) { e->addTableMember(e, k, (int)strlen(k)); e->writeString(e, v, (int)strlen(v)); }
static void add_i(json_encoder* e, const char* k, int v) { e->addTableMember(e, k, (int)strlen(k)); e->writeInt(e, v); }

static void o_generate(void)
{
	for (int g = 1; g <= 10; g++) {
		char* id; pd->system->formatString(&id, "com.example.achievementtest_generated_%d", g);
		char* dir; pd->system->formatString(&dir, "/Shared/Achievements/%s", id);
		pd->file->mkdir(dir);
		char* path; pd->system->formatString(&path, "%s/Achievements.json", dir);
		SDFile* f = pd->file->open(path, kFileWrite);
		if (f) {
			json_encoder e; pd->json->initEncoder(&e, wcb, f, 1);
			char* name; pd->system->formatString(&name, "Generated Example %d", g);
			char* desc; pd->system->formatString(&desc, "Auto-generated random game data for achievement viewer testing. (#%d)", g);
			e.startTable(&e);
			add_s(&e, "specVersion", "1.0.0"); add_s(&e, "gameID", id); add_s(&e, "name", name);
			add_s(&e, "author", "Procedural Generation"); add_s(&e, "description", desc); add_s(&e, "version", "0.0.0");
			e.addTableMember(&e, "achievements", 12); e.startArray(&e);
			int n = rnd(10, 20);
			for (int i = 1; i <= n; i++) {
				char* aid; pd->system->formatString(&aid, "generated_achievement_%d", i);
				char* an; pd->system->formatString(&an, "Generated Achievement %d", i);
				e.addArrayMember(&e); e.startTable(&e);
				add_s(&e, "id", aid); add_s(&e, "name", an);
				add_s(&e, "description", "Auto-generated random achievement for achievement viewer testing.");
				int score = rnd(0, 3); if (score != 1) add_i(&e, "scoreValue", score);
				if (rnd(0, 1)) { e.addTableMember(&e, "isSecret", 8); e.writeTrue(&e); }
				int now = (int)pd->system->getSecondsSinceEpoch(NULL);
				if (rnd(0, 1)) { int max = rnd(5, 20); add_i(&e, "progressMax", max); int p = rnd(0, max); if (p) add_i(&e, "progress", p); if (p == max) add_i(&e, "grantedAt", now - rnd(0, 86400)); }
				else if (rnd(0, 1)) add_i(&e, "grantedAt", now - rnd(0, 86400));
				e.endTable(&e);
				pd->system->realloc(aid, 0); pd->system->realloc(an, 0);
			}
			e.endArray(&e); e.endTable(&e);
			pd->file->close(f);
			pd->system->realloc(name, 0); pd->system->realloc(desc, 0);
		}
		pd->system->realloc(path, 0); pd->system->realloc(dir, 0); pd->system->realloc(id, 0);
	}
	pd->system->logToConsole("generated 10 games");
}

static pda_game_data_t* toasts_foreign;   /* must stay valid while the toasts use it */
static void toasts_setup(bool mini)
{
	pda__toasts_reset();
	pda_toasts_config_t c = { .toast_on_grant = true, .toast_on_advance = true, .toast_on_advance_fraction = 0.5f, .num_description_lines = 1, .mini_mode = mini };
	pda_toasts_init(&c);
	if (toasts_foreign) { pda_crossgame_free_data(toasts_foreign); toasts_foreign = NULL; }
}
static void o_regular(void) { toasts_setup(false); }
static void o_mini(void) { toasts_setup(true); }
static void toasts_use(pda_game_data_t* data)
{
	pda_toasts_config_t c = { .game_data = data };
	pda_toasts_init(&c);   /* switching data drops pending toasts, so the old data can be freed now */
	if (toasts_foreign && toasts_foreign != data) pda_crossgame_free_data(toasts_foreign);
	toasts_foreign = data;
}
static void o_toasts_test1(void)
{
	pda_game_data_t* d = pda_crossgame_get_data("com.example.achievementtest_generated_1");
	if (!d) { pd->system->logToConsole("generate random data first"); return; }
	toasts_use(d);
}
static void o_toasts_local(void) { toasts_use(NULL); }

static pda_game_data_t* foreign;
static void viewer_returned(void* ud) { (void)ud; pd->system->logToConsole("viewer closed"); if (foreign) { pda_crossgame_free_data(foreign); foreign = NULL; } }
static void o_viewer(void)
{
	pda_viewer_config_t c = { .num_description_lines = 1, .return_fn = viewer_returned };
	pda_viewer_launch(&c);
}
static void o_viewer_test1(void)
{
	foreign = pda_crossgame_get_data("com.example.achievementtest_generated_1");
	if (!foreign) { pd->system->logToConsole("generate random data first"); return; }
	pda_viewer_config_t c = { .num_description_lines = 1, .game_data = foreign, .return_fn = viewer_returned };
	if (!pda_viewer_launch(&c)) { pda_crossgame_free_data(foreign); foreign = NULL; }
}

typedef struct { const char* label; void (*fn)(void); } option_t;
static const option_t OPTIONS[] = {
	{ "GENERATE RANDOM DATA", o_generate }, { "LAUNCH VIEWER", o_viewer }, { "launch viewer test1", o_viewer_test1 },
	{ "set to regular toasts", o_regular }, { "set to mini toasts", o_mini },
	{ "toasts for test1", o_toasts_test1 }, { "toasts for local", o_toasts_local },
	{ "grant/revoke 1", o_toggle1 }, { "grant/revoke 2", o_toggle2 },
	{ "achievement 3 progress -1", o_3m }, { "achievement 3 progress +1", o_3p },
	{ "achievement 4 progress -1", o_4m }, { "achievement 4 progress +1", o_4p },
	{ "grant/revoke 5", o_toggle5 }, { "grant invalid", o_grant_invalid }, { "revoke invalid", o_revoke_invalid },
	{ "save/export data", o_save },
};
#define NOPTIONS ((int)(sizeof OPTIONS / sizeof OPTIONS[0]))

static void on_event(pda_event_t ev, const char* id, int prev, void* ud)
{
	(void)ud;
	pd->system->logToConsole("event %d for %s (previous progress %d)", (int)ev, id, prev);
}

static void draw_text(const char* s, int x, int y) { pd->graphics->drawText(s, strlen(s), kASCIIEncoding, x, y); }

/* Same look as the Lua test game: black screen, white text in a 20 px grid
   scrolled to keep the selection visible, a filled circle marking the row. */
#define ROW_H 20
#define GRID_X 10
#define GRID_Y 10
#define GRID_W 390
#define GRID_H 230

static int scroll;

static int update(void* ud)
{
	(void)ud;
	if (pda_viewer_has_launched()) { pda_viewer_update(); return 1; }
	PDButtons pushed;
	pd->system->getButtonState(NULL, &pushed, NULL);
	if (pushed & kButtonDown) cursor = (cursor + 1) % NOPTIONS;
	if (pushed & kButtonUp) cursor = (cursor + NOPTIONS - 1) % NOPTIONS;
	if (pushed & kButtonA) OPTIONS[cursor].fn();

	int max_scroll = NOPTIONS * ROW_H - GRID_H;
	if (max_scroll < 0) max_scroll = 0;
	if (cursor * ROW_H < scroll) scroll = cursor * ROW_H;
	if ((cursor + 1) * ROW_H > scroll + GRID_H) scroll = (cursor + 1) * ROW_H - GRID_H;
	if (scroll > max_scroll) scroll = max_scroll;
	if (scroll < 0) scroll = 0;

	pd->graphics->clear(kColorBlack);
	pd->graphics->setClipRect(GRID_X, GRID_Y, GRID_W, GRID_H);
	pd->graphics->setDrawMode(kDrawModeFillWhite);
	for (int i = 0; i < NOPTIONS; i++) {
		int y = GRID_Y + i * ROW_H - scroll;
		if (y + ROW_H <= GRID_Y || y >= GRID_Y + GRID_H) continue;
		if (i == cursor) pd->graphics->fillEllipse(GRID_X, y + ROW_H / 2 - 3, 6, 6, 0.0f, 360.0f, kColorWhite);
		draw_text(OPTIONS[i].label, GRID_X + 10, y);
	}
	pd->graphics->setDrawMode(kDrawModeCopy);
	pd->graphics->clearClipRect();
	pda_toasts_update();
	pd->system->drawFPS(0, 0);
	return 1;
}

#ifdef _WINDLL
__declspec(dllexport)
#endif
int eventHandler(PlaydateAPI* api, PDSystemEvent event, uint32_t arg)
{
	(void)arg;
	if (event == kEventInit) {
		pd = api;
		pda_config_t c = { .achievements = DEFS, .achievement_count = PDA_COUNT(DEFS) };   /* metadata from pdxinfo */
		pda_result_t r = pda_init(pd, &c);
		if (r != PDA_OK) pd->system->logToConsole("pda_init failed: %d", (int)r);
		pda_set_event_callback(on_event, NULL);
		toasts_setup(false);
		pd->system->setUpdateCallback(update, NULL);
	}
	return 0;
}
