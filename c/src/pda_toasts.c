/*
	PlaydateSquad Achievements Library — C reference implementation
	Toasts module: pop-ups when achievements are granted or advanced. Manual update only.

	Released to the public domain under the Unlicense <https://unlicense.org>.
*/
#include <string.h>
#include "pda_ui.h"

#define SCREEN_W 400
#define SCREEN_H 240
#define TOAST_W 300
#define TOAST_H_BASE 58
#define TOAST_H_PER_LINE 16
#define TOAST_H_MIN 64
#define TOAST_SPACING 12
#define TOAST_SHADOW 8
#define MINI_W 184
#define MINI_H 44
#define MINI_SPACING 7
#define MINI_SHADOW 5
#define ANIM_IN 0.25f
#define ANIM_PAUSE 4.0f
#define ANIM_PAUSE_NOANIM 3.0f
#define ANIM_OUT 0.25f
#define ANIM_AFTER 0.25f
#define ANIM_CB 0.5f
#define ANIM_CB_DELAY 0.0f
#define ANIM_ICON 0.5f
#define ANIM_ICON_DELAY 0.6f
#define MAX_STEP 0.25f   /* seconds: a stall (system menu, viewer, loading) doesn't skip the animation */
#define QUEUE_MAX 16
#define DEFAULT_ASSETS "achievements/assets"

typedef struct { const char* id; bool mini; bool anim; bool granted; int progress; } queued_t;

typedef struct {
	PlaydateAPI* pd;
	bool initialized;
	char* asset_path;
	bool on_grant, on_advance;
	float advance_fraction;
	int desc_lines;
	bool from_top, mini, invert, assume_granted, animate;
	float volume;
	pda_color_t shadow;
	const pda_game_data_t* game;
	pda_ui_fonts_t fonts;

	queued_t queue[QUEUE_MAX];
	int q_head, q_len;
	bool toasting, has_current;
	queued_t cur;
	float anim;
	bool has_last_ms; unsigned int last_ms;   /* clock of the previous update in this sequence */
	LCDBitmap* card;
	int toast_w, toast_h, shadow_size;
	int start_x, start_y, finish_x, finish_y;
	int cb_frames, mask_frames;

	bool hooked;
	pda_event_fn prev_fn; void* prev_ud;
	pda__toasts_debug_t dbg;
} toasts_t;

static toasts_t t;

/* ---------- lookup in local or foreign data ---------- */
static const pda_game_data_t* game(void) { return t.game ? t.game : pda_game_data(); }

static const pda_achievement_t* find_ach(const char* id)
{
	const pda_game_data_t* g = game();
	if (!g || !id) return NULL;
	for (int i = 0; i < g->count; i++) if (strcmp(g->achievements[i].def.id, id) == 0) return &g->achievements[i];
	return NULL;
}

/* ---------- event hook for automatic toasts (Lua wraps grant/advance) ---------- */
static void on_event(pda_event_t ev, const char* id, int previous, void* ud)
{
	(void)ud;
	if (t.prev_fn) t.prev_fn(ev, id, previous, t.prev_ud);
	if (!t.initialized || game() != pda_game_data()) return;   /* automatic toasts only for the local game */
	if (ev == PDA_EVENT_GRANT && t.on_grant) {
		pda_toasts_toast(id);
	} else if (ev == PDA_EVENT_ADVANCE && t.on_advance) {
		const pda_achievement_t* a = pda_get_info(id);
		if (!a || a->granted_at != 0 || a->def.is_secret) return;
		bool should;
		if (t.advance_fraction <= 0.0f) should = a->progress > previous;
		else {
			int section = (int)((float)a->def.progress_max * t.advance_fraction + 0.5f);
			if (section < 1) section = 1;
			should = a->progress / section > previous / section;
		}
		if (should) pda_toasts_toast(id);
	}
}

static void hook(void)
{
	bool want = t.on_grant || t.on_advance;
	if (want && !t.hooked) {
		pda_get_event_callback(&t.prev_fn, &t.prev_ud);
		pda_set_event_callback(on_event, NULL);
		t.hooked = true;
	} else if (!want && t.hooked) {
		pda_set_event_callback(t.prev_fn, t.prev_ud);
		t.hooked = false;
	}
}

/* ---------- init ---------- */
static void finish_sequence(void);

static void apply_config(const pda_toasts_config_t* c)
{
	if (!c) return;
	if (c->asset_path) { pda__free(t.pd, t.asset_path); t.asset_path = pda__strdup(t.pd, c->asset_path); }
	if (c->toast_on_grant) t.on_grant = true;
	if (c->toast_on_advance) t.on_advance = true;
	if (c->toast_on_advance_fraction != 0.0f) t.advance_fraction = c->toast_on_advance_fraction;
	if (c->num_description_lines != 0) t.desc_lines = c->num_description_lines < 0 ? 0 : c->num_description_lines;
	if (c->toast_from_top) t.from_top = true;
	if (c->mini_mode) t.mini = true;
	if (c->invert) t.invert = true;
	if (c->sound_volume != 0.0f) t.volume = c->sound_volume < 0.0f ? 0.0f : c->sound_volume;
	t.game = c->game_data;   /* every config sets it: NULL = the local game */
	if (c->shadow_color != PDA_COLOR_BLACK) t.shadow = c->shadow_color;
	if (c->assume_granted) t.assume_granted = true;
	if (c->no_unlock_animation) t.animate = false;
}

void pda_toasts_init(const pda_toasts_config_t* c)
{
	PlaydateAPI* pd = pda__pd();
	if (!pd) return;
	if (!t.initialized) {
		memset(&t, 0, sizeof t);
		t.pd = pd;
		t.asset_path = pda__strdup(pd, DEFAULT_ASSETS);
		t.desc_lines = 2;
		t.volume = 1.0f;
		t.animate = true;
		t.shadow = PDA_COLOR_BLACK;
		t.initialized = true;
	}
	const pda_game_data_t* before = game();
	apply_config(c);
	if (game() != before) { t.q_len = 0; t.q_head = 0; finish_sequence(); }   /* queued ids point into the old data */
	if (!game()) { pda__log(pd, false, "ERROR: achievements.toasts.initialize() invalid gameData"); return; }
	pda_ui_load_fonts(pd, t.asset_path, &t.fonts);
	if (pda_ui_display_scale(pd) > 1) { t.mini = true; t.shadow = PDA_COLOR_NONE; }
	hook();
}

void pda__toasts_reset(void)
{
	if (!t.initialized) { memset(&t, 0, sizeof t); return; }
	if (t.hooked) pda_set_event_callback(t.prev_fn, t.prev_ud);
	if (t.card) t.pd->graphics->freeBitmap(t.card);
	pda__free(t.pd, t.asset_path);
	memset(&t, 0, sizeof t);
}

void pda_toasts_set_volume(float v)
{
	if (t.initialized) t.volume = v < 0.0f ? 0.0f : v;
}

/* ---------- queue ---------- */
bool pda_toasts_toast(const char* id)
{
	if (!t.initialized) pda_toasts_init(NULL);
	if (!t.initialized) return false;
	const pda_achievement_t* a = find_ach(id);
	if (!a) { pda__log(t.pd, false, "ERROR: achievement_viewer: toast() called with invalid achievement %s", id ? id : "(null)"); return false; }
	if (t.q_len == QUEUE_MAX) { pda__log(t.pd, false, "achievements toasts: queue full, dropping oldest"); t.q_head = (t.q_head + 1) % QUEUE_MAX; t.q_len--; }
	queued_t* q = &t.queue[(t.q_head + t.q_len) % QUEUE_MAX];
	q->id = a->def.id; q->mini = t.mini; q->anim = t.animate;
	q->granted = t.assume_granted || a->granted_at != 0;
	q->progress = a->progress;
	t.q_len++;
	if (!t.toasting) {
		t.toasting = true;
		t.has_current = false;
		t.has_last_ms = false;   /* the first update steps 1/refresh */
	}
	return true;
}

bool pda_toasts_is_toasting(void) { return t.initialized && t.toasting; }

void pda_toasts_abort(void)
{
	if (!t.initialized || !t.toasting) return;
	t.q_len = 0; t.q_head = 0;
	if (t.has_current && t.anim < ANIM_IN + ANIM_PAUSE) t.anim = ANIM_IN + ANIM_PAUSE;
}

/* ---------- layout (Lua setConstants) ---------- */
static void set_constants(void)
{
	int aw = t.pd->display->getWidth(), ah = t.pd->display->getHeight();
	bool no_shadow = t.shadow == PDA_COLOR_NONE;
	if (t.cur.mini) {
		t.toast_w = MINI_W; t.toast_h = MINI_H;
		t.start_x = SCREEN_W / 2 - MINI_W / 2 - SCREEN_W / 2 + aw / 2;
		t.finish_x = t.start_x;
		t.start_y = SCREEN_H - SCREEN_H + ah;
		t.finish_y = SCREEN_H - MINI_H - MINI_SPACING - SCREEN_H + ah;
		if (t.from_top) { t.start_y = -TOAST_SPACING - t.toast_h; t.finish_y = MINI_SPACING - MINI_SHADOW; }
		else if (no_shadow) t.finish_y += MINI_SHADOW;
		t.shadow_size = no_shadow ? 0 : MINI_SHADOW;
	} else {
		t.toast_w = TOAST_W;
		int h = TOAST_H_BASE + t.desc_lines * TOAST_H_PER_LINE;
		t.toast_h = h < TOAST_H_MIN ? TOAST_H_MIN : h;
		t.start_x = SCREEN_W / 2 - TOAST_W / 2; t.finish_x = t.start_x;
		t.start_y = SCREEN_H;
		t.finish_y = SCREEN_H - TOAST_SPACING - t.toast_h;
		if (t.from_top) { t.start_y = -TOAST_SPACING - t.toast_h; t.finish_y = TOAST_SPACING - TOAST_SHADOW; }
		else if (no_shadow) t.finish_y += TOAST_SHADOW;
		t.shadow_size = no_shadow ? 0 : TOAST_SHADOW;
	}
}

static int table_frames(const char* name)
{
	char* p = pda__format(t.pd, "%s/%s", t.asset_path, name);
	LCDBitmapTable* tb = p ? pda_ui_table(t.pd, p) : NULL;
	pda__free(t.pd, p);
	int n = 0;
	if (tb) t.pd->graphics->getBitmapTableInfo(tb, &n, NULL);
	return n;
}

static int lerp_pos(float ratio, int from, int to)
{
	float v = ratio * (float)to + (1.0f - ratio) * (float)from;
	return (int)(v + (v >= 0 ? 0.5f : -0.5f));
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static int ceil_frames(int n, float ratio) { int f = (int)((float)n * ratio); if ((float)f < (float)n * ratio) f++; return clampi(f, 1, n); }

static void draw_card_at(int x, int y, int cb_frame, int mask_frame, bool full)
{
	const pda_achievement_t* a = find_ach(t.cur.id);
	if (!a) return;
	pda_card_t c;
	memset(&c, 0, sizeof c);
	c.ach = a; c.game = game(); c.fonts = &t.fonts; c.asset_path = t.asset_path;
	c.width = t.toast_w; c.height = t.toast_h;
	c.granted = t.cur.granted; c.progress = t.cur.progress; c.mini = t.cur.mini;
	c.checkbox_frame = cb_frame; c.mask_frame = mask_frame;
	c.show_unlocked_text = t.cur.granted; c.invert = t.invert;
	c.shadow = t.shadow; c.shadow_size = t.shadow_size;
	c.update_minimally = !full;
	if (full) {
		if (t.card) t.pd->graphics->freeBitmap(t.card);
		t.card = t.pd->graphics->newBitmap(t.toast_w + t.shadow_size, t.toast_h + t.shadow_size, kColorClear);
	}
	if (!t.card) return;
	t.pd->graphics->pushContext(t.card);
	pda_ui_draw_card(t.pd, &c);
	t.pd->graphics->popContext();
	if (t.invert) t.pd->graphics->setDrawMode(kDrawModeInverted);
	t.pd->graphics->drawBitmap(t.card, x, y, kBitmapUnflipped);
	if (t.invert) t.pd->graphics->setDrawMode(kDrawModeCopy);
	t.dbg.x = x; t.dbg.y = y; t.dbg.checkbox_frame = cb_frame; t.dbg.mask_frame = mask_frame;
}

static void finish_sequence(void)
{
	t.toasting = false; t.has_current = false;
	if (t.card) { t.pd->graphics->freeBitmap(t.card); t.card = NULL; }
	t.dbg.phase = 0;
}

/* Seconds since the previous update, so a refresh-rate change mid-toast doesn't
   stretch or shrink it (Lua reads the rate once per sequence). */
static float frame_step(void)
{
	unsigned int now = t.pd->system->getCurrentTimeMilliseconds();
	float step;
	if (!t.has_last_ms) {
		float rate = t.pd->display->getRefreshRate();
		step = 1.0f / (rate > 0.0f ? rate : 30.0f);
	} else {
		step = (float)(now - t.last_ms) / 1000.0f;   /* unsigned: wrap-safe */
		if (step > MAX_STEP) step = MAX_STEP;
	}
	t.last_ms = now; t.has_last_ms = true;
	return step;
}

/* ---------- update (Lua updateToast, manual mode) ---------- */
void pda_toasts_update(void)
{
	if (!t.initialized || !t.toasting) return;
	float step = frame_step();
	if (!t.has_current) {
		if (t.q_len == 0) { finish_sequence(); return; }
		t.cur = t.queue[t.q_head];
		t.q_head = (t.q_head + 1) % QUEUE_MAX; t.q_len--;
		t.has_current = true;
		t.anim = 0.0f;
		if (!t.cur.granted) t.cur.anim = false;
		set_constants();
		t.cb_frames = table_frames("check_box_anim");
		t.mask_frames = table_frames("mask_anim");
		char* snd = pda__format(t.pd, "%s/%s", t.asset_path, t.cur.granted ? "toastSound" : "toastProgressSound");
		if (snd) { pda_ui_play(t.pd, pda_ui_sample(t.pd, snd), t.volume, 1.0f); pda__free(t.pd, snd); }
		t.dbg.w = t.toast_w; t.dbg.h = t.toast_h; t.dbg.mini = t.cur.mini;
	}
	bool first = t.anim == 0.0f;
	t.anim += step;

	bool anim = t.cur.anim && t.cb_frames > 0 && t.mask_frames > 0;
	int cb = 0, mask = 0;   /* 0 = static state for the achievement */
	int x, y;

	if (t.anim <= ANIM_IN) {
		t.dbg.phase = 1;
		float r = pda_ui_out_cubic(t.anim / ANIM_IN, 0, 1, 1);
		x = lerp_pos(r, t.start_x, t.finish_x); y = lerp_pos(r, t.start_y, t.finish_y);
		if (anim) { cb = 1; mask = 1; }
	} else if (t.anim - ANIM_IN <= ANIM_PAUSE) {
		t.dbg.phase = 2;
		x = t.finish_x; y = t.finish_y;
		if (anim) {
			float cbr = (t.anim - ANIM_IN - ANIM_CB_DELAY) / ANIM_CB;
			float mr = (t.anim - ANIM_IN - ANIM_ICON_DELAY) / ANIM_ICON;
			cb = ceil_frames(t.cb_frames, cbr);
			mask = ceil_frames(t.mask_frames, mr);
		}
		if (t.anim - ANIM_IN >= ANIM_PAUSE_NOANIM)   /* Lua early-outs the pause unconditionally */
			t.anim = ANIM_IN + ANIM_PAUSE - step + 0.001f;
	} else if (t.anim - ANIM_IN - ANIM_PAUSE <= ANIM_OUT) {
		t.dbg.phase = 3;
		float r = pda_ui_in_cubic((t.anim - ANIM_IN - ANIM_PAUSE) / ANIM_OUT, 0, 1, 1);
		x = lerp_pos(r, t.finish_x, t.start_x); y = lerp_pos(r, t.finish_y, t.start_y);
		if (anim) { cb = t.cb_frames; mask = t.mask_frames; }
	} else if (t.anim - ANIM_IN - ANIM_PAUSE - ANIM_OUT <= ANIM_AFTER) {
		t.dbg.phase = 4;
		x = t.start_x; y = t.start_y;
		if (anim) { cb = t.cb_frames; mask = t.mask_frames; }
	} else {
		t.has_current = false;   /* next frame draws the next queued toast, or finishes */
		if (t.q_len == 0) finish_sequence();
		return;
	}
	draw_card_at(x, y, cb, mask, first);
}

void pda__toasts_debug(pda__toasts_debug_t* out)
{
	*out = t.dbg;
	out->toasting = t.initialized && t.toasting;
	out->queue_len = t.q_len;
	out->anim = t.anim;
	if (!t.toasting) out->phase = 0;
}
