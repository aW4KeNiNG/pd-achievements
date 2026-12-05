/*
	PlaydateSquad Achievements Library — C reference implementation
	Viewer module: modal achievements screen that looks like part of the Playdate OS. Manual update only.

	Released to the public domain under the Unlicense <https://unlicense.org>.
*/
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "pda_ui.h"

/* ---------- constants (viewer.lua) ---------- */
#define SCREEN_W 400
#define SCREEN_H 240
#define FADE_AMOUNT 0.5f
#define FADE_FRAMES 16
#define CARD_CORNER 6
#define CARD_W 300
#define CARD_H_BASE 58
#define CARD_H_PER_LINE 16
#define CARD_H_MIN 64
#define CARD_OUTLINE 2
#define CARD_SPACING 8
#define SUMMARY_CARD_H 40
#define LAYOUT_MARGIN 8
#define TITLE_CORNER 6
#define TITLE_TWEAK_Y (-2)
#define TITLE_W CARD_W
#define TITLE_H 64
#define TITLE_SPACING CARD_SPACING
#define TITLE_HELP_MARGIN 4
#define TITLE_ARROW_X_MARGIN 16
#define TITLE_ARROW_Y_MARGIN 6
#define TITLE_ARROW_W 5
#define TITLE_ARROW_H 10
#define TITLE_ARROW_SPEED 0.3f
#define TITLE_ARROW_MAG 3.0f
#define BACK_X 4
#define BACK_Y (240 - 24)
#define BACK_START_Y 242
#define ABOUT_X 352
#define ABOUT_Y 216
#define ABOUT_START_Y 242
#define ABOUT_ANIM_FRAMES 12
#define ANIM_FRAMES 20
#define ANIM_OVERSHOOT 0.75f
#define SCROLL_ACCEL 0.75f
#define SCROLL_ACCEL_DOWN 2.0f
#define SCROLL_SPEED 16.0f
#define SCROLLBAR_W 6
#define SCROLLBAR_PAGE_W 10
#define SCROLLBAR_CORNER 4
#define SCROLLBAR_SPACING 6
#define SCROLLBAR_Y_BUFFER 10
#define CRANK_MULT 1.1f
#define STATUS_TRACKING 1
#define DEFAULT_ASSETS "achievements/assets"
#define VIEWER_REFRESH 50.0f

static const char* SORT_NAMES[] = { "default", "recent", "progress", "name" };

typedef struct { int x, y; bool hidden, visible; int draw_y; } card_t;

typedef struct {
	PlaydateAPI* pd;
	bool initialized;
	char* asset_path;
	int desc_lines;
	pda_color_t fade_color;
	bool about_enabled, invert, no_background;
	float volume;
	pda_sort_t sort;
	pda_summary_t summary;
	const pda_game_data_t* game;
	void (*update_fn)(float, void*);
	void (*return_fn)(void*);
	void* ud;
	pda_ui_fonts_t fonts;

	int card_h, card_spacing_anim;
	const pda_game_data_t* loaded;   /* game() the per-achievement arrays were sized for */
	int count;
	card_t* cards;         /* per slot */
	int* order;            /* slot -> achievement index */
	LCDBitmap** cache;     /* per achievement index */
	LCDBitmap* title_cache;
	LCDBitmap* summary_cache;
	LCDBitmap* backdrop;
	LCDBitmap* faded_backdrop;
	LCDBitmap* stencil;

	bool launched;
	int phase;             /* 0 idle, 1 in, 2 main, 3 out */
	int continuous_frame, anim_frame;
	float fade_amount, raw_anim_frac;
	float scroll, scroll_speed, max_scroll;
	int card_spacing;
	bool scroll_to_top;
	struct { int x, y; bool hidden, visible; } title;
	int num_completed, num_hidden, possible_score;
	float completion_score, completion_pct;
	int max_sort_text_w;
	int about_anim, about_speed;
	float backup_refresh;
	int backup_scale;
} viewer_t;

static viewer_t v;

/* ---------- helpers ---------- */
static const pda_game_data_t* game(void) { return v.game ? v.game : pda_game_data(); }
static const pda_achievement_t* ach(int idx) { return &game()->achievements[idx]; }
static bool is_hidden(int idx) { const pda_achievement_t* a = ach(idx); return a->def.is_secret && a->granted_at == 0; }
static int display_w(void) { return v.pd->display->getWidth(); }
static int display_h(void) { return v.pd->display->getHeight(); }

static LCDBitmap* asset(const char* name)
{
	char* p = pda__format(v.pd, "%s/%s", v.asset_path, name);
	LCDBitmap* b = p ? pda_ui_bitmap(v.pd, p) : NULL;
	pda__free(v.pd, p);
	return b;
}
static void play(const char* name, float rate)
{
	char* p = pda__format(v.pd, "%s/%s", v.asset_path, name);
	if (p) { pda_ui_play(v.pd, pda_ui_sample(v.pd, p), v.volume, rate); pda__free(v.pd, p); }
}
static void free_bitmap(LCDBitmap** b) { if (*b) { v.pd->graphics->freeBitmap(*b); *b = NULL; } }
static int bitmap_w(LCDBitmap* b) { int w = 0; if (b) v.pd->graphics->getBitmapData(b, &w, NULL, NULL, NULL, NULL); return w; }
static int bitmap_h(LCDBitmap* b) { int h = 0; if (b) v.pd->graphics->getBitmapData(b, NULL, &h, NULL, NULL, NULL); return h; }

static void clear_caches(void)
{
	for (int i = 0; i < v.count; i++) free_bitmap(&v.cache[i]);
	free_bitmap(&v.title_cache);
	free_bitmap(&v.summary_cache);
}

/* fill the screen with `color` at the given transparency (0 opaque, 1 invisible) */
static void fill_screen_dither(pda_color_t color, float transparency)
{
	if (color == PDA_COLOR_NONE) return;
	LCDPattern p;
	pda_ui_dither(color == PDA_COLOR_WHITE ? kColorWhite : kColorBlack, transparency, p);
	v.pd->graphics->fillRect(0, 0, display_w(), display_h(), (LCDColor)p);
}

/* Lua image:drawFaded(x, y, alpha, Bayer8x8): draw through an 8x8 tiled stencil */
static void draw_faded(LCDBitmap* img, int x, int y, float alpha)
{
	const struct playdate_graphics* g = v.pd->graphics;
	/* The SDK crashes on a tiled stencil whose width is not a multiple of 32, so the 8x8 pattern is repeated four times. */
	if (!v.stencil) v.stencil = g->newBitmap(32, 8, kColorWhite);
	if (!v.stencil) { g->drawBitmap(img, x, y, kBitmapUnflipped); return; }
	LCDPattern p;
	pda_ui_dither(kColorWhite, 1.0f - alpha, p);   /* 1 bits = drawn */
	g->pushContext(v.stencil);
	g->clear(kColorBlack);
	for (int row = 0; row < 8; row++)
		for (int col = 0; col < 32; col++)
			if (p[row] & (0x80 >> (col % 8))) g->setPixel(col, row, kColorWhite);
	g->popContext();
	g->setStencilImage(v.stencil, 1);
	g->drawBitmap(img, x, y, kBitmapUnflipped);
	g->setStencilImage(NULL, 0);
}

/* ---------- sorting (viewer.lua sortCards) ---------- */
static int cmp_default(const void* pa, const void* pb)
{
	int a = *(const int*)pa, b = *(const int*)pb;
	bool ha = is_hidden(a), hb = is_hidden(b);
	if (ha != hb) return ha ? 1 : -1;
	return a - b;
}
static int cmp_recent(const void* pa, const void* pb)
{
	int a = *(const int*)pa, b = *(const int*)pb;
	bool ha = is_hidden(a), hb = is_hidden(b);
	if (ha != hb) return ha ? 1 : -1;
	uint32_t ga = ach(a)->granted_at, gb = ach(b)->granted_at;
	if (ga && !gb) return -1;
	if (gb && !ga) return 1;
	if (ga && gb && ga != gb) return ga > gb ? -1 : 1;
	return a - b;
}
static int cmp_progress(const void* pa, const void* pb)
{
	int a = *(const int*)pa, b = *(const int*)pb;
	bool ha = is_hidden(a), hb = is_hidden(b);
	if (ha != hb) return ha ? 1 : -1;
	const pda_achievement_t* A = ach(a); const pda_achievement_t* B = ach(b);
	if (A->granted_at && !B->granted_at) return 1;
	if (B->granted_at && !A->granted_at) return -1;
	if (A->granted_at && B->granted_at) return a - b;
	int ma = A->def.progress_max, mb = B->def.progress_max;
	if (ma && !mb) return -1;
	if (mb && !ma) return 1;
	if (ma && mb) {
		float fa = (float)A->progress / (float)ma, fb = (float)B->progress / (float)mb;
		if (A->progress != B->progress && fa != fb) return fa > fb ? -1 : 1;
		if (ma != mb) return ma > mb ? -1 : 1;
	}
	return a - b;
}
static int cmp_name(const void* pa, const void* pb)
{
	int a = *(const int*)pa, b = *(const int*)pb;
	bool ha = is_hidden(a), hb = is_hidden(b);
	if (ha != hb) return ha ? 1 : -1;
	int c = strcmp(ach(a)->def.name, ach(b)->def.name);
	return c != 0 ? c : a - b;
}

static void sort_cards(void)
{
	for (int i = 0; i < v.count; i++) v.order[i] = i;
	int (*cmp)(const void*, const void*) =
		v.sort == PDA_SORT_RECENT ? cmp_recent : v.sort == PDA_SORT_PROGRESS ? cmp_progress : v.sort == PDA_SORT_NAME ? cmp_name : cmp_default;
	if (v.count > 1) qsort(v.order, (size_t)v.count, sizeof(int), cmp);
}

/* ---------- config / init ---------- */
static void apply_config(const pda_viewer_config_t* c)
{
	if (!c) return;
	if (c->asset_path) { pda__free(v.pd, v.asset_path); v.asset_path = pda__strdup(v.pd, c->asset_path); }
	if (c->num_description_lines != 0) v.desc_lines = c->num_description_lines < 0 ? 0 : c->num_description_lines;
	if (c->fade_color != PDA_COLOR_BLACK) v.fade_color = c->fade_color;
	if (c->disable_about_screen) v.about_enabled = false;
	if (c->invert_cards) v.invert = true;
	if (c->sound_volume != 0.0f) v.volume = c->sound_volume < 0.0f ? 0.0f : c->sound_volume;
	if (c->sort_order != PDA_SORT_DEFAULT) v.sort = c->sort_order;
	if (c->summary_mode != PDA_SUMMARY_COUNT) v.summary = c->summary_mode;
	if (c->disable_background) v.no_background = true;
	if (!v.launched) v.game = c->game_data;   /* every config sets it (NULL = local game); an open viewer keeps its data */
	if (c->update_fn) v.update_fn = c->update_fn;
	if (c->return_fn) v.return_fn = c->return_fn;
	if (c->userdata) v.ud = c->userdata;
}

static void set_constants(void)
{
	int h = CARD_H_BASE + v.desc_lines * CARD_H_PER_LINE;
	v.card_h = h < CARD_H_MIN ? CARD_H_MIN : h;
	v.card_spacing_anim = SCREEN_H - v.card_h;
}

static void free_arrays(void)
{
	clear_caches();
	pda__free(v.pd, v.cards); v.cards = NULL;
	pda__free(v.pd, v.order); v.order = NULL;
	pda__free(v.pd, v.cache); v.cache = NULL;
	v.count = 0;
	v.loaded = NULL;
}

static bool alloc_arrays(void)
{
	free_arrays();
	const pda_game_data_t* g = game();
	v.loaded = g;
	v.count = g ? g->count : 0;
	if (v.count == 0) return true;
	v.cards = pda__alloc(v.pd, (size_t)v.count * sizeof(card_t));
	v.order = pda__alloc(v.pd, (size_t)v.count * sizeof(int));
	v.cache = pda__alloc(v.pd, (size_t)v.count * sizeof(LCDBitmap*));
	if (!v.cards || !v.order || !v.cache) { free_arrays(); return false; }
	return true;
}

bool pda_viewer_init(const pda_viewer_config_t* c)
{
	PlaydateAPI* pd = pda__pd();
	if (!pd) return false;
	if (!v.initialized) {
		memset(&v, 0, sizeof v);
		v.pd = pd;
		v.asset_path = pda__strdup(pd, DEFAULT_ASSETS);
		v.desc_lines = 2;
		v.fade_color = PDA_COLOR_BLACK;
		v.about_enabled = true;
		v.volume = 1.0f;
		v.about_anim = -1;
		v.initialized = true;
	}
	apply_config(c);
	set_constants();
	if (!game()) { pda__log(pd, false, "ERROR: achievements.viewer.initialize() invalid gameData"); return false; }
	if (!pda_ui_load_fonts(pd, v.asset_path, &v.fonts)) { pda__log(pd, false, "ERROR: achievements.viewer: fonts not found under '%s'", v.asset_path); return false; }
	if (!v.cards || v.loaded != game() || v.count != game()->count) { if (!alloc_arrays()) return false; }
	return true;
}

void pda__viewer_reset(void)
{
	if (!v.initialized) { memset(&v, 0, sizeof v); return; }
	free_arrays();
	free_bitmap(&v.backdrop);
	free_bitmap(&v.faded_backdrop);
	free_bitmap(&v.stencil);
	pda__free(v.pd, v.asset_path);
	memset(&v, 0, sizeof v);
}

void pda_viewer_set_volume(float vol)
{
	if (v.initialized) v.volume = vol < 0.0f ? 0.0f : vol;
}

bool pda_viewer_has_launched(void) { return v.initialized && v.launched; }

/* viewer.lua reinitialize: counts, positions, sort */
static void reinit(void)
{
	v.continuous_frame = 0; v.anim_frame = 0; v.fade_amount = 0.0f; v.raw_anim_frac = 0.0f;
	v.scroll = 0.0f; v.scroll_speed = 0.0f; v.scroll_to_top = false; v.card_spacing = 10;
	v.title.x = SCREEN_W / 2 - TITLE_W / 2; v.title.y = 0; v.title.hidden = false; v.title.visible = false;
	v.num_completed = 0; v.possible_score = 0; v.completion_score = 0.0f; v.num_hidden = 0;
	v.about_anim = -1; v.about_speed = 0;
	free_bitmap(&v.summary_cache);
	for (int i = 0; i < v.count; i++) {
		const pda_achievement_t* a = ach(i);
		if (is_hidden(i)) v.num_hidden++;
		int score = pda__score(&a->def);
		v.possible_score += score;
		if (a->granted_at) { v.completion_score += (float)score; v.num_completed++; }
		else if (a->def.progress_max > 0 && a->progress > 0) v.completion_score += (float)score * ((float)a->progress / (float)a->def.progress_max);
		v.cards[i].x = SCREEN_W / 2 - CARD_W / 2;
		v.cards[i].y = TITLE_H + TITLE_SPACING + i * (v.card_h + CARD_SPACING);
		v.cards[i].hidden = false; v.cards[i].visible = false; v.cards[i].draw_y = v.cards[i].y;
	}
	v.completion_pct = v.possible_score > 0 ? v.completion_score / (float)v.possible_score : 1.0f;
	sort_cards();
	v.max_sort_text_w = 0;
	for (int i = 0; i < 4; i++) {
		int w = pda_ui_text_width(v.pd, v.fonts.status, SORT_NAMES[i], STATUS_TRACKING);
		if (w > v.max_sort_text_w) v.max_sort_text_w = w;
	}
	v.max_sort_text_w += 1;
}

static void compute_max_scroll(void)
{
	int max_card = v.count - v.num_hidden;
	int summary_space = v.num_hidden > 0 ? SUMMARY_CARD_H + CARD_SPACING : 0;
	int last_y = max_card > 0 ? v.cards[max_card - 1].y : TITLE_H + TITLE_SPACING - v.card_h;
	float ms = (float)(last_y + v.card_h - SCREEN_H + 2 * CARD_SPACING + summary_space);
	v.max_scroll = ms < 0.0f ? 0.0f : ms;
}

/* ---------- drawing ---------- */
static void draw_text_mode(LCDFont* font, const char* text, int x, int y, int w, int h, LCDBitmapDrawMode mode, int tracking)
{
	v.pd->graphics->setDrawMode(mode);
	pda_ui_draw_text(v.pd, font, text, x, y, w, h, kAlignTextLeft, 0, tracking);
	v.pd->graphics->setDrawMode(kDrawModeCopy);
}

static char* summary_text(void)
{
	switch (v.summary) {
		case PDA_SUMMARY_PERCENT: return pda__format(v.pd, "%d%% completed", (int)(100.0f * v.completion_pct));
		case PDA_SUMMARY_COUNT: return pda__format(v.pd, "Completed: %d / %d", v.num_completed, v.count);
		case PDA_SUMMARY_SCORE: {
			int whole = (int)v.completion_score;
			int tenths = (int)((v.completion_score - (float)whole) * 10.0f + 0.5f);
			if (tenths >= 10) { whole++; tenths = 0; }
			return tenths ? pda__format(v.pd, "Completion score: %d.%d / %d", whole, tenths, v.possible_score)
			              : pda__format(v.pd, "Completion score: %d / %d", whole, v.possible_score);
		}
		default: return NULL;
	}
}

static int round_i(float f) { return (int)floorf(f + 0.5f); }

/* Lua: fillPolygon with float vertices, half-width 2.5 and half-height 5 around (cx, cy). */
static void draw_sort_arrow(float cx, float cy, bool pointing_right)
{
	float hw = (float)TITLE_ARROW_W / 2.0f;
	float hh = (float)TITLE_ARROW_H / 2.0f;
	float tip = pointing_right ? cx + hw : cx - hw;
	float base = pointing_right ? cx - hw : cx + hw;
	int pts[6] = { round_i(base), round_i(cy - hh), round_i(tip), round_i(cy), round_i(base), round_i(cy + hh) };
	v.pd->graphics->fillPolygon(3, pts, kColorWhite, kPolygonFillNonZero);
}

static void draw_title(int x, int y)
{
	const struct playdate_graphics* g = v.pd->graphics;
	int w = TITLE_W, h = TITLE_H;
	if (!v.title_cache) {
		v.title_cache = g->newBitmap(w, h, kColorClear);
		if (!v.title_cache) return;
		g->pushContext(v.title_cache);
		g->fillRoundRect(0, 0, w, h, TITLE_CORNER, kColorWhite);
		g->fillRoundRect(1, 1, w - 2, h - 2, TITLE_CORNER, kColorBlack);
		int tw = pda_ui_text_width(v.pd, v.fonts.title, "Achievements", 0);
		int th = g->getFontHeight(v.fonts.title);
		draw_text_mode(v.fonts.title, "Achievements", w / 2 - tw / 2, h / 2 - th / 2 + TITLE_TWEAK_Y, tw + 2, th, kDrawModeFillWhite, 0);
		char* s = summary_text();
		if (s) {
			int sh = g->getFontHeight(v.fonts.status);
			draw_text_mode(v.fonts.status, s, LAYOUT_MARGIN, h - TITLE_HELP_MARGIN - sh, w, sh, kDrawModeFillWhite, STATUS_TRACKING);
			pda__free(v.pd, s);
		}
		g->popContext();
	}
	/* sort widget and arrows are redrawn on the cache every frame (Lua does the same) */
	g->pushContext(v.title_cache);
	int sh = g->getFontHeight(v.fonts.status);
	int label_w = pda_ui_text_width(v.pd, v.fonts.status, "Sort:", STATUS_TRACKING);
	const char* name = SORT_NAMES[v.sort];
	int name_w = pda_ui_text_width(v.pd, v.fonts.status, name, STATUS_TRACKING);
	g->fillRect(w / 2, h - TITLE_HELP_MARGIN - sh - 2, w / 2 - LAYOUT_MARGIN, sh + 4, kColorBlack);
	draw_text_mode(v.fonts.status, name, w - LAYOUT_MARGIN - TITLE_ARROW_X_MARGIN - v.max_sort_text_w + (v.max_sort_text_w / 2 - name_w / 2), h - TITLE_HELP_MARGIN - sh, name_w + 2, sh, kDrawModeFillWhite, STATUS_TRACKING);
	draw_text_mode(v.fonts.status, "Sort:", w - LAYOUT_MARGIN - label_w - 2 * TITLE_ARROW_X_MARGIN - v.max_sort_text_w, h - TITLE_HELP_MARGIN - sh, label_w + 2, sh, kDrawModeFillWhite, STATUS_TRACKING);
	float arrow = sinf(TITLE_ARROW_SPEED * (float)v.continuous_frame) * TITLE_ARROW_MAG;
	float tri_y = (float)h - (float)TITLE_ARROW_Y_MARGIN - (float)sh / 2.0f;
	draw_sort_arrow((float)(w - LAYOUT_MARGIN - TITLE_ARROW_X_MARGIN / 2) + arrow, tri_y, true);
	draw_sort_arrow((float)(w - LAYOUT_MARGIN - TITLE_ARROW_X_MARGIN - v.max_sort_text_w - TITLE_ARROW_X_MARGIN / 2) - arrow, tri_y, false);
	g->popContext();
	if (v.invert) g->setDrawMode(kDrawModeInverted);
	g->drawBitmap(v.title_cache, x, y, kBitmapUnflipped);
	if (v.invert) g->setDrawMode(kDrawModeCopy);
}

static void draw_secret_summary(int x, int y, int w, int h)
{
	const struct playdate_graphics* g = v.pd->graphics;
	if (!v.summary_cache) {
		v.summary_cache = g->newBitmap(w, h, kColorClear);
		if (!v.summary_cache) return;
		g->pushContext(v.summary_cache);
		g->fillRoundRect(0, 0, w, h, CARD_CORNER, kColorWhite);
		g->drawRoundRect(1, 1, w - 2, h - 2, CARD_CORNER, CARD_OUTLINE, kColorBlack);
		char* s = pda__format(v.pd, "+ %d secret achievement%s.", v.num_hidden, v.num_hidden == 1 ? "" : "s");
		if (s) {
			int tw = pda_ui_text_width(v.pd, v.fonts.name_locked, s, 0);
			int th = g->getFontHeight(v.fonts.name_locked);
			pda_ui_draw_text(v.pd, v.fonts.name_locked, s, w / 2 - tw / 2, h / 2 - th / 2, tw + 2, th, kAlignTextLeft, 0, 0);
			pda__free(v.pd, s);
		}
		g->popContext();
	}
	if (v.invert) g->setDrawMode(kDrawModeInverted);
	g->drawBitmap(v.summary_cache, x, y, kBitmapUnflipped);
	if (v.invert) g->setDrawMode(kDrawModeCopy);
}

static void draw_card(int idx, int x, int y)
{
	const struct playdate_graphics* g = v.pd->graphics;
	if (!v.cache[idx]) {
		v.cache[idx] = g->newBitmap(CARD_W, v.card_h, kColorClear);
		if (!v.cache[idx]) return;
		const pda_achievement_t* a = ach(idx);
		pda_card_t c;
		memset(&c, 0, sizeof c);
		c.ach = a; c.game = game(); c.fonts = &v.fonts; c.asset_path = v.asset_path;
		c.width = CARD_W; c.height = v.card_h;
		c.granted = a->granted_at != 0; c.progress = a->progress;
		c.show_date = true; c.shadow = PDA_COLOR_NONE;
		g->pushContext(v.cache[idx]);
		pda_ui_draw_card(v.pd, &c);
		g->popContext();
	}
	if (v.invert) g->setDrawMode(kDrawModeInverted);
	g->drawBitmap(v.cache[idx], x, y, kBitmapUnflipped);
	if (v.invert) g->setDrawMode(kDrawModeCopy);
}

static void draw_scrollbar(int x)
{
	const struct playdate_graphics* g = v.pd->graphics;
	if (v.max_scroll <= (float)CARD_SPACING) return;
	float page_frac = (float)SCREEN_H / (v.max_scroll + (float)SCREEN_H);
	if (page_frac < 0.25f) page_frac = 0.25f;
	float pos_frac = v.scroll / v.max_scroll;
	int limit = v.about_enabled ? ABOUT_Y + 4 : SCREEN_H;
	int total = limit - 2 * SCROLLBAR_Y_BUFFER;
	g->fillRoundRect(x, SCROLLBAR_Y_BUFFER, SCROLLBAR_W, total, SCROLLBAR_CORNER, kColorWhite);
	g->drawRoundRect(x + 1, SCROLLBAR_Y_BUFFER + 1, SCROLLBAR_W - 2, total - 2, SCROLLBAR_CORNER, 1, kColorBlack);
	int page_px = (int)(page_frac * (float)total);
	int start = (int)((float)(total - page_px) * pos_frac);
	int px = x + SCROLLBAR_W / 2 - SCROLLBAR_PAGE_W / 2;
	g->fillRoundRect(px, start + SCROLLBAR_Y_BUFFER, SCROLLBAR_PAGE_W, page_px, SCROLLBAR_CORNER, kColorWhite);
	g->drawRoundRect(px + 1, 1 + start + SCROLLBAR_Y_BUFFER, SCROLLBAR_PAGE_W - 2, page_px - 2, SCROLLBAR_CORNER, 1, kColorBlack);
}

static void draw_cards(int x, int y_off, int animating)
{
	int y = y_off - (int)v.scroll + CARD_SPACING;
	int bar_x = x + v.title.x + (TITLE_W > CARD_W ? TITLE_W : CARD_W) + SCROLLBAR_SPACING;
	int bar_hidden = SCREEN_W + SCROLLBAR_SPACING;
	float frac = animating > 0 ? pda_ui_out_quint(v.raw_anim_frac, 0, 1, 1) : pda_ui_in_quint(v.raw_anim_frac, 0, 1, 1);
	draw_scrollbar((int)((1.0f - frac) * (float)bar_hidden + frac * (float)bar_x));

	int extra = v.card_spacing;
	int count = 0;
	int title_y = y + v.title.y;
	v.title.visible = !v.title.hidden && title_y + TITLE_H > 0 && title_y < SCREEN_H;
	if (v.title.visible) count++;

	bool showed_summary = false;
	for (int i = 0; i < v.count; i++) {
		card_t* c = &v.cards[i];
		if (c->hidden) continue;
		int idx = v.order[i];
		c->draw_y = c->y + count * extra;
		if (!is_hidden(idx)) {
			count++;
			c->visible = y + c->draw_y + v.card_h > 0 && y + c->draw_y < SCREEN_H;
			if (c->visible) draw_card(idx, x + c->x, y + c->draw_y);
		} else if (!showed_summary && v.num_hidden > 0) {
			showed_summary = true;
			count++;
			c->visible = y + c->draw_y + SUMMARY_CARD_H > 0 && y + c->draw_y < SCREEN_H;
			if (c->visible) draw_secret_summary(x + c->x, y + c->draw_y, CARD_W, SUMMARY_CARD_H);
		} else {
			c->visible = false;
		}
	}
	if (v.title.visible) draw_title(x + v.title.x, title_y);
}

static void draw_buttons(float frac_in)
{
	const struct playdate_graphics* g = v.pd->graphics;
	LCDBitmap* back = asset("back_button");
	if (back) g->drawBitmap(back, (int)((float)BACK_X * frac_in + (float)BACK_X * (1.0f - frac_in)), (int)((float)BACK_Y * frac_in + (float)BACK_START_Y * (1.0f - frac_in)), kBitmapUnflipped);
	if (v.about_enabled) {
		LCDBitmap* about = asset("about_button");
		if (about) g->drawBitmap(about, ABOUT_X, (int)((float)ABOUT_Y * frac_in + (float)ABOUT_START_Y * (1.0f - frac_in)), kBitmapUnflipped);
	}
}

/* ---------- phases ---------- */
static void user_update(float fade) { if (v.update_fn) v.update_fn(fade, v.ud); }

static void animate_in(void)
{
	const struct playdate_graphics* g = v.pd->graphics;
	v.fade_amount += FADE_AMOUNT / (float)FADE_FRAMES;
	if (v.fade_amount >= FADE_AMOUNT) v.fade_amount = FADE_AMOUNT;
	user_update(v.fade_amount / FADE_AMOUNT);
	if (v.backdrop) g->drawBitmap(v.backdrop, 0, 0, kBitmapUnflipped);
	v.continuous_frame++;
	compute_max_scroll();
	if (!v.no_background) fill_screen_dither(v.fade_color, 1.0f - v.fade_amount);
	if (v.fade_amount >= FADE_AMOUNT && !v.faded_backdrop && v.backdrop) v.faded_backdrop = g->copyFrameBufferBitmap();

	v.raw_anim_frac = (float)v.anim_frame / (float)ANIM_FRAMES;
	float af = pda_ui_out_back((float)v.anim_frame, 0, ANIM_FRAMES, ANIM_FRAMES, ANIM_OVERSHOOT);
	int scroll_off = 0;
	if (v.anim_frame <= ANIM_FRAMES) {
		scroll_off = (int)((float)SCREEN_H - (float)SCREEN_H * (af / (float)ANIM_FRAMES));
		v.anim_frame++;
	}
	v.card_spacing = (int)((float)v.card_spacing_anim - (float)v.card_spacing_anim * (af / (float)ANIM_FRAMES));
	draw_cards(0, scroll_off, 1);
	draw_buttons(pda_ui_out_quint(v.raw_anim_frac, 0, 1, 1));

	if (v.fade_amount >= FADE_AMOUNT && v.anim_frame > ANIM_FRAMES) {
		v.card_spacing = 0;
		v.anim_frame = 0;
		v.phase = 2;
	}
}

static void finish_exit(void)
{
	const struct playdate_graphics* g = v.pd->graphics;
	if (v.backdrop) {
		float inv = 1.0f / (float)(v.backup_scale > 0 ? v.backup_scale : 1);
		g->drawScaledBitmap(v.backdrop, 0, 0, inv, inv);
	}
	v.pd->display->setRefreshRate(v.backup_refresh);
	v.pd->display->setScale((unsigned)(v.backup_scale > 0 ? v.backup_scale : 1));
	free_bitmap(&v.backdrop);
	free_bitmap(&v.faded_backdrop);
	clear_caches();
	v.launched = false;
	v.phase = 0;
	if (v.game) { v.game = NULL; free_arrays(); }   /* forget foreign data: return_fn may free it */
	if (v.return_fn) v.return_fn(v.ud);
}

static void animate_out(void)
{
	const struct playdate_graphics* g = v.pd->graphics;
	v.continuous_frame++;
	v.fade_amount += FADE_AMOUNT / (float)FADE_FRAMES;
	if (v.fade_amount >= FADE_AMOUNT) v.fade_amount = FADE_AMOUNT;
	user_update(1.0f - v.fade_amount / FADE_AMOUNT);
	if (v.backdrop) g->drawBitmap(v.backdrop, 0, 0, kBitmapUnflipped);
	if (!v.no_background) fill_screen_dither(v.fade_color, FADE_AMOUNT + v.fade_amount);

	v.raw_anim_frac = 1.0f - (float)v.anim_frame / (float)ANIM_FRAMES;
	float af = pda_ui_in_cubic((float)v.anim_frame, 0, ANIM_FRAMES, ANIM_FRAMES);
	int scroll_off = (int)((float)SCREEN_H * (af / (float)ANIM_FRAMES));
	v.card_spacing = (int)((float)v.card_spacing_anim * (af / (float)ANIM_FRAMES));
	draw_cards(0, scroll_off, -1);
	if (v.anim_frame <= ANIM_FRAMES) v.anim_frame++;
	draw_buttons(pda_ui_in_quint(v.raw_anim_frac, 0, 1, 1));

	if (v.fade_amount >= FADE_AMOUNT && v.anim_frame > ANIM_FRAMES) finish_exit();
}

static void begin_exit(void)
{
	v.anim_frame = 0;
	v.fade_amount = 0.0f;
	v.phase = 3;
	play("exitSound", 1.0f);
	for (int i = 0; i < v.count; i++) if (!v.cards[i].visible) v.cards[i].hidden = true;
	if (!v.title.visible) v.title.hidden = true;
}

static void main_update(void)
{
	const struct playdate_graphics* g = v.pd->graphics;
	user_update(1.0f);
	if (v.faded_backdrop) g->drawBitmap(v.faded_backdrop, 0, 0, kBitmapUnflipped);
	if (v.about_anim < 0) v.continuous_frame++;
	v.anim_frame++;
	compute_max_scroll();
	draw_cards(0, 0, 0);

	PDButtons current, pushed;
	v.pd->system->getButtonState(&current, &pushed, NULL);
	bool about_closed = v.about_anim < 0;

	if (about_closed && (pushed & (kButtonRight | kButtonLeft))) {
		int s = (int)v.sort;
		s = (pushed & kButtonRight) ? (s + 1) % 4 : (s + 3) % 4;
		v.sort = (pda_sort_t)s;
		sort_cards();
		play("sortSound", 1.0f);
		v.scroll_to_top = true;
	}

	float old_scroll = v.scroll;
	if (v.scroll_to_top) {
		v.scroll *= 0.7f;
		if (v.scroll < SCROLL_ACCEL) v.scroll = 0.0f;
		v.scroll_speed -= SCROLL_ACCEL_DOWN; if (v.scroll_speed < 0.0f) v.scroll_speed = 0.0f;
		v.scroll_to_top = v.scroll != 0.0f;
	} else {
		if ((current & kButtonUp) && about_closed) { v.scroll_speed += SCROLL_ACCEL; if (v.scroll_speed > SCROLL_SPEED) v.scroll_speed = SCROLL_SPEED; }
		else if ((current & kButtonDown) && about_closed) { v.scroll_speed -= SCROLL_ACCEL; if (v.scroll_speed < -SCROLL_SPEED) v.scroll_speed = -SCROLL_SPEED; }
		else if (v.scroll_speed > 0.0f) { v.scroll_speed -= SCROLL_ACCEL_DOWN; if (v.scroll_speed < 0.0f) v.scroll_speed = 0.0f; }
		else if (v.scroll_speed < 0.0f) { v.scroll_speed += SCROLL_ACCEL_DOWN; if (v.scroll_speed > 0.0f) v.scroll_speed = 0.0f; }

		if (v.scroll_speed != 0.0f) {
			float sign = v.scroll_speed > 0.0f ? 1.0f : -1.0f;
			float scroll_max = SCROLL_SPEED * sign;
			float amount = pda_ui_in_quad(v.scroll_speed, 0, scroll_max, scroll_max);
			v.scroll -= amount;
		}
		float change = about_closed ? v.pd->system->getCrankChange() : 0.0f;
		/* approximation of Lua's accelerated crank change: faster turns count more */
		float mag = change < 0.0f ? -change : change;
		float factor = 1.0f + (mag / 30.0f > 2.0f ? 2.0f : mag / 30.0f);
		v.scroll += CRANK_MULT * change * factor;
		if (v.scroll < 3.0f && v.scroll_speed == 0.0f) v.scroll -= 1.0f;
		if (v.scroll < 0.0f) { v.scroll = 0.0f; v.scroll_speed = 0.0f; }
		else if (v.scroll > v.max_scroll) { v.scroll = v.max_scroll; v.scroll_speed = 0.0f; }
		if ((int)(v.scroll / 32.0f) != (int)(old_scroll / 32.0f)) play("scrollSound", 1.0f);
	}

	draw_buttons(1.0f);

	if (pushed & kButtonB) {
		if (v.about_anim == ABOUT_ANIM_FRAMES) { play("exitSound", 1.2f); v.about_speed = -1; }
		else if (about_closed) { free_bitmap(&v.faded_backdrop); begin_exit(); return; }
	} else if (v.about_enabled && (pushed & kButtonA) && about_closed) {
		play("launchSound", 1.2f);
		v.about_speed = 1;
		v.about_anim = 0;
	}

	if (v.about_anim >= 0) {
		LCDBitmap* img = asset("about_screen");
		int iw = bitmap_w(img), ih = bitmap_h(img);
		v.about_anim += v.about_speed;
		if (v.about_speed > 0 && v.about_anim >= ABOUT_ANIM_FRAMES) {
			v.about_anim = ABOUT_ANIM_FRAMES;
			fill_screen_dither(v.fade_color, 0.5f);
			if (img) g->drawBitmap(img, SCREEN_W / 2 - iw / 2, SCREEN_H / 2 - ih / 2, kBitmapUnflipped);
		} else if (v.about_speed < 0 && v.about_anim <= 0) {
			v.about_anim = -1;
			v.about_speed = 0;
		} else {
			float f = (float)v.about_anim / (float)ABOUT_ANIM_FRAMES;
			fill_screen_dither(v.fade_color, 1.0f - f / 2.0f);
			if (img) draw_faded(img, SCREEN_W / 2 - iw / 2, SCREEN_H / 2 - ih / 2, f);
		}
		LCDBitmap* back = asset("back_button");
		if (back) g->drawBitmap(back, BACK_X, BACK_Y, kBitmapUnflipped);
	}
}

/* ---------- public ---------- */
bool pda_viewer_launch(const pda_viewer_config_t* c)
{
	if (v.initialized && v.launched) { pda__log(v.pd, false, "ERROR: achievement_viewer: can't run launch() more than once at a time"); return false; }
	if (!pda_viewer_init(c)) return false;   /* NULL keeps the config; re-sizes the arrays if the data changed */
	const struct playdate_graphics* g = v.pd->graphics;
	reinit();
	free_bitmap(&v.backdrop);
	free_bitmap(&v.faded_backdrop);
	v.backup_scale = pda_ui_display_scale(v.pd);
	v.backup_refresh = v.pd->display->getRefreshRate();
	if (!v.no_background) {
		LCDBitmap* shot = g->copyFrameBufferBitmap();
		if (shot && v.backup_scale != 1) {
			v.backdrop = g->newBitmap(SCREEN_W, SCREEN_H, kColorWhite);
			if (v.backdrop) {
				g->pushContext(v.backdrop);
				g->drawScaledBitmap(shot, 0, 0, (float)v.backup_scale, (float)v.backup_scale);
				g->popContext();
			}
			g->freeBitmap(shot);
		} else {
			v.backdrop = shot;
		}
	}
	clear_caches();
	v.launched = true;
	v.pd->display->setRefreshRate(VIEWER_REFRESH);
	v.pd->display->setScale(1);
	v.phase = 1;
	play("launchSound", 1.0f);
	return true;
}

bool pda_viewer_update(void)
{
	if (!v.initialized || !v.launched) return false;
	switch (v.phase) {
		case 1: animate_in(); break;
		case 2: main_update(); break;
		case 3: animate_out(); break;
		default: break;
	}
	return v.launched;
}

void pda_viewer_force_exit(void)
{
	if (!v.initialized || !v.launched || v.phase == 3) return;
	free_bitmap(&v.faded_backdrop);
	begin_exit();
}

void pda__viewer_debug(pda__viewer_debug_t* out)
{
	memset(out, 0, sizeof *out);
	out->launched = v.initialized && v.launched;
	out->phase = v.phase;
	out->scroll = v.scroll; out->max_scroll = v.max_scroll; out->scroll_speed = v.scroll_speed;
	out->sort_order = (int)v.sort; out->about_anim = v.about_anim;
	out->num_hidden = v.num_hidden; out->num_completed = v.num_completed;
	out->possible_score = v.possible_score; out->completion_score = (int)(v.completion_score * 10.0f + 0.5f);
	out->completion = v.completion_pct;
	out->count = v.count;
	for (int i = 0; i < v.count && i < 64; i++) out->order[i] = v.order[i];
	out->card_height = v.card_h;
}
