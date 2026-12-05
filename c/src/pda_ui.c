/*
	PlaydateSquad Achievements Library — C reference implementation
	Shared UI layer: what toasts.lua and viewer.lua take from CoreLibs, plus the card they both draw.

	Released to the public domain under the Unlicense <https://unlicense.org>.
*/
#include <string.h>
#include "pda_ui.h"

/* ---------- easing (playdate.easingFunctions) ---------- */
float pda_ui_in_quad(float t, float b, float c, float d) { t /= d; return c * t * t + b; }
float pda_ui_in_cubic(float t, float b, float c, float d) { t /= d; return c * t * t * t + b; }
float pda_ui_out_cubic(float t, float b, float c, float d) { t = t / d - 1.0f; return c * (t * t * t + 1.0f) + b; }
float pda_ui_in_quint(float t, float b, float c, float d) { t /= d; return c * t * t * t * t * t + b; }
float pda_ui_out_quint(float t, float b, float c, float d) { t = t / d - 1.0f; return c * (t * t * t * t * t + 1.0f) + b; }
float pda_ui_out_back(float t, float b, float c, float d, float s) { t = t / d - 1.0f; return c * (t * t * ((s + 1.0f) * t + s) + 1.0f) + b; }

/* ---------- dither ---------- */
static const uint8_t BAYER8[8][8] = {
	{  0, 32,  8, 40,  2, 34, 10, 42 }, { 48, 16, 56, 24, 50, 18, 58, 26 },
	{ 12, 44,  4, 36, 14, 46,  6, 38 }, { 60, 28, 52, 20, 62, 30, 54, 22 },
	{  3, 35, 11, 43,  1, 33,  9, 41 }, { 51, 19, 59, 27, 49, 17, 57, 25 },
	{ 15, 47,  7, 39, 13, 45,  5, 37 }, { 63, 31, 55, 23, 61, 29, 53, 21 },
};

/* Lua gfx.setDitherPattern(transparency, Bayer8x8): a translucent veil, not a two-tone fill.
   LCDPattern is 8 rows of pixel data (bit 1 = white) followed by 8 rows of mask (bit 1 = painted).
   Pixels below the threshold must stay out of the mask so whatever is behind shows through. */
void pda_ui_dither(LCDSolidColor color, float transparency, LCDPattern out)
{
	if (transparency < 0.0f) transparency = 0.0f;
	if (transparency > 1.0f) transparency = 1.0f;
	int threshold = (int)(transparency * 64.0f + 0.5f);   /* pixels with bayer < threshold are NOT painted */
	for (int y = 0; y < 8; y++) {
		uint8_t data = 0, mask = 0;
		for (int x = 0; x < 8; x++) {
			uint8_t bit = (uint8_t)(0x80 >> x);
			if (BAYER8[y][x] < threshold) continue;       /* left transparent, so what is behind shows through */
			mask |= bit;
			if (color == kColorWhite) data |= bit;        /* data bit 1 = white, 0 = black */
		}
		out[y] = data;
		out[8 + y] = mask;
	}
}

LCDColor pda_ui_color(pda_color_t c)
{
	return c == PDA_COLOR_WHITE ? kColorWhite : c == PDA_COLOR_NONE ? kColorClear : kColorBlack;
}

/* ---------- date, scale ---------- */
static void put2(char* p, int v) { p[0] = (char)('0' + v / 10); p[1] = (char)('0' + v % 10); }
char* pda_ui_format_date(PlaydateAPI* pd, uint32_t epoch, char* buf)
{
	struct PDDateTime dt;
	pd->system->convertEpochToDateTime(epoch, &dt);
	int y = dt.year;
	buf[0] = (char)('0' + y / 1000); buf[1] = (char)('0' + (y / 100) % 10); buf[2] = (char)('0' + (y / 10) % 10); buf[3] = (char)('0' + y % 10);
	buf[4] = '-'; put2(buf + 5, dt.month); buf[7] = '-'; put2(buf + 8, dt.day); buf[10] = 0;
	return buf;
}

int pda_ui_display_scale(PlaydateAPI* pd)
{
	int w = pd->display->getWidth();
	return w > 0 ? LCD_COLUMNS / w : 1;
}

/* ---------- asset cache ---------- */
typedef enum { K_FONT, K_BITMAP, K_TABLE, K_SAMPLE } kind_t;
typedef struct { char* path; kind_t kind; void* ptr; AudioSample* sample; } entry_t;
#define CACHE_MAX 64
static entry_t cache[CACHE_MAX];
static int cache_count;
static char* missing[16];   /* paths already reported as missing, to log once */
static int missing_count;

static void* cache_find(const char* path, kind_t kind)
{
	for (int i = 0; i < cache_count; i++) if (cache[i].kind == kind && strcmp(cache[i].path, path) == 0) return cache[i].ptr;
	return NULL;
}

static void report_missing(PlaydateAPI* pd, const char* path, const char* err)
{
	for (int i = 0; i < missing_count; i++) if (strcmp(missing[i], path) == 0) return;
	if (missing_count < 16) missing[missing_count++] = pda__strdup(pd, path);
	pda__log(pd, false, "achievements ui: cannot load '%s': %s", path, err ? err : "not found");
}

static void* cache_put(PlaydateAPI* pd, const char* path, kind_t kind, void* ptr, AudioSample* sample)
{
	if (!ptr) return NULL;
	if (cache_count >= CACHE_MAX) { pda__log(pd, false, "achievements ui: asset cache full, '%s' not cached", path); return ptr; }
	entry_t* e = &cache[cache_count++];
	e->path = pda__strdup(pd, path); e->kind = kind; e->ptr = ptr; e->sample = sample;
	return ptr;
}

LCDFont* pda_ui_font(PlaydateAPI* pd, const char* path)
{
	void* p = cache_find(path, K_FONT);
	if (p) return p;
	const char* err = NULL;
	LCDFont* f = pd->graphics->loadFont(path, &err);
	if (!f) { report_missing(pd, path, err); return NULL; }
	return cache_put(pd, path, K_FONT, f, NULL);
}

LCDBitmap* pda_ui_bitmap(PlaydateAPI* pd, const char* path)
{
	void* p = cache_find(path, K_BITMAP);
	if (p) return p;
	const char* err = NULL;
	LCDBitmap* b = pd->graphics->loadBitmap(path, &err);
	if (!b) { report_missing(pd, path, err); return NULL; }
	return cache_put(pd, path, K_BITMAP, b, NULL);
}

LCDBitmapTable* pda_ui_table(PlaydateAPI* pd, const char* path)
{
	void* p = cache_find(path, K_TABLE);
	if (p) return p;
	const char* err = NULL;
	LCDBitmapTable* t = pd->graphics->loadBitmapTable(path, &err);
	if (!t) { report_missing(pd, path, err); return NULL; }
	return cache_put(pd, path, K_TABLE, t, NULL);
}

SamplePlayer* pda_ui_sample(PlaydateAPI* pd, const char* path)
{
	void* p = cache_find(path, K_SAMPLE);
	if (p) return p;
	AudioSample* s = pd->sound->sample->load(path);
	if (!s) { report_missing(pd, path, "no such sample"); return NULL; }
	SamplePlayer* player = pd->sound->sampleplayer->newPlayer();
	pd->sound->sampleplayer->setSample(player, s);
	return cache_put(pd, path, K_SAMPLE, player, s);
}

void pda_ui_clear_cache(PlaydateAPI* pd)
{
	for (int i = 0; i < cache_count; i++) {
		entry_t* e = &cache[i];
		switch (e->kind) {
			case K_FONT: break;   /* the SDK has no freeFont */
			case K_BITMAP: pd->graphics->freeBitmap(e->ptr); break;
			case K_TABLE: pd->graphics->freeBitmapTable(e->ptr); break;
			case K_SAMPLE: pd->sound->sampleplayer->freePlayer(e->ptr); pd->sound->sample->freeSample(e->sample); break;
		}
		pda__free(pd, e->path);
	}
	cache_count = 0;
	for (int i = 0; i < missing_count; i++) pda__free(pd, missing[i]);
	missing_count = 0;
}

int pda_ui_cache_count(void) { return cache_count; }

bool pda_ui_load_fonts(PlaydateAPI* pd, const char* asset_path, pda_ui_fonts_t* f)
{
	char* p;
	f->title = pda_ui_font(pd, "/System/Fonts/Roobert-20-Medium");
	f->name_locked = pda_ui_font(pd, "/System/Fonts/Roobert-11-Medium");
	f->name_granted = pda_ui_font(pd, "/System/Fonts/Roobert-11-Bold");
	p = pda__format(pd, "%s/Nontendo-Light", asset_path); f->desc_locked = p ? pda_ui_font(pd, p) : NULL; pda__free(pd, p);
	p = pda__format(pd, "%s/Nontendo-Bold", asset_path); f->desc_granted = p ? pda_ui_font(pd, p) : NULL; pda__free(pd, p);
	p = pda__format(pd, "%s/font-Bitmore", asset_path); f->status = p ? pda_ui_font(pd, p) : NULL; pda__free(pd, p);
	return f->title && f->name_locked && f->name_granted && f->desc_locked && f->desc_granted && f->status;
}

/* ---------- text ---------- */
int pda_ui_text_height(PlaydateAPI* pd, LCDFont* font, const char* text, int max_w, int max_h, int leading)
{
	if (!text || !*text || max_w <= 0 || max_h <= 0) return 0;
	int h = pd->graphics->getTextHeightForMaxWidth(font, text, strlen(text), max_w, kUTF8Encoding, kWrapWord, 0, leading);
	return h < max_h ? h : max_h;
}

void pda_ui_draw_text(PlaydateAPI* pd, LCDFont* font, const char* text, int x, int y, int max_w, int max_h, PDTextAlignment align, int leading, int tracking)
{
	if (!text || !*text || max_w <= 0 || max_h <= 0) return;
	pd->graphics->setFont(font);
	pd->graphics->setTextLeading(leading);
	pd->graphics->setTextTracking(tracking);
	pd->graphics->drawTextInRect(text, strlen(text), kUTF8Encoding, x, y, max_w, max_h, kWrapWord, align);
	pd->graphics->setTextTracking(0);
	pd->graphics->setTextLeading(0);
}

int pda_ui_text_width(PlaydateAPI* pd, LCDFont* font, const char* text, int tracking)
{
	return text ? pd->graphics->getTextWidth(font, text, strlen(text), kUTF8Encoding, tracking) : 0;
}

/* ---------- icons ---------- */
LCDBitmap* pda_ui_icon(PlaydateAPI* pd, const char* asset_path, const pda_game_data_t* game, const pda_achievement_t* a, bool locked)
{
	const char* rel = locked ? a->def.icon_locked : a->def.icon;
	LCDBitmap* b = NULL;
	if (rel) {
		const pda_game_data_t* local = pda_game_data();
		bool foreign = !local || !game || !game->game_id || strcmp(local->game_id, game->game_id) != 0;
		if (foreign && game && game->game_id) {
			char* dir = pda__path_images_dir(pd, game->game_id);
			char* full = dir ? pda__format(pd, "%s%s", dir, rel) : NULL;
			pda__free(pd, dir);
			if (full) { b = pda_ui_bitmap(pd, full); pda__free(pd, full); }
		} else {
			b = pda_ui_bitmap(pd, rel);
		}
	}
	if (!b) {
		char* p = pda__format(pd, "%s/%s", asset_path, locked ? "default_icon_locked" : "default_icon");
		if (p) { b = pda_ui_bitmap(pd, p); pda__free(pd, p); }
	}
	return b;
}

/* ---------- sound ---------- */
void pda_ui_play(PlaydateAPI* pd, SamplePlayer* player, float volume, float rate)
{
	if (!player || volume <= 0.0f) return;
	pd->sound->sampleplayer->setVolume(player, volume, volume);
	pd->sound->sampleplayer->play(player, 1, rate);
}

/* ---------- card (toasts.lua drawCard + viewer.lua drawCard, unified) ---------- */
#define LAYOUT_MARGIN 8
#define LAYOUT_SPACING 4
#define LAYOUT_ICON_SIZE 32
#define LAYOUT_ICON_SPACING 8
#define LAYOUT_STATUS_SPACING 10
#define LAYOUT_STATUS_TWEAK_Y (-1)
#define CHECKBOX_SIZE 15
#define PROGRESS_BAR_HEIGHT 8
#define PROGRESS_BAR_OUTLINE 1
#define PROGRESS_BAR_CORNER 2
#define CARD_CORNER 6
#define CARD_OUTLINE 2
#define MINI_MARGIN 6
#define MINI_SPACING 7
#define SHADOW_CORNER 8
#define SHADOW_ALPHA 0.25f
#define DESC_LEADING 3
#define STATUS_TRACKING 1

static LCDBitmap* asset_bitmap(PlaydateAPI* pd, const char* asset_path, const char* name)
{
	char* p = pda__format(pd, "%s/%s", asset_path, name);
	LCDBitmap* b = p ? pda_ui_bitmap(pd, p) : NULL;
	pda__free(pd, p);
	return b;
}
static LCDBitmapTable* asset_table(PlaydateAPI* pd, const char* asset_path, const char* name)
{
	char* p = pda__format(pd, "%s/%s", asset_path, name);
	LCDBitmapTable* t = p ? pda_ui_table(pd, p) : NULL;
	pda__free(pd, p);
	return t;
}
static int table_count(PlaydateAPI* pd, LCDBitmapTable* t) { int n = 0; if (t) pd->graphics->getBitmapTableInfo(t, &n, NULL); return n; }
static int bitmap_width(PlaydateAPI* pd, LCDBitmap* b) { int w = 0; if (b) pd->graphics->getBitmapData(b, &w, NULL, NULL, NULL, NULL); return w; }
static int bitmap_height(PlaydateAPI* pd, LCDBitmap* b) { int h = 0; if (b) pd->graphics->getBitmapData(b, NULL, &h, NULL, NULL, NULL); return h; }

/* Lua: the granted icon masked by mask_anim[frame], drawn over the locked icon */
static void draw_icon_frame(PlaydateAPI* pd, LCDBitmap* locked, LCDBitmap* granted, int x, int y, int mask_frame, LCDBitmapTable* mask_anim)
{
	pd->graphics->drawBitmap(locked, x, y, kBitmapUnflipped);
	LCDBitmap* mask = mask_anim ? pd->graphics->getTableBitmap(mask_anim, mask_frame - 1) : NULL;
	if (mask) pd->graphics->setStencilImage(mask, 0);
	pd->graphics->drawBitmap(granted, x, y, kBitmapUnflipped);
	if (mask) pd->graphics->setStencilImage(NULL, 0);
}

void pda_ui_draw_card(PlaydateAPI* pd, const pda_card_t* c)
{
	const struct playdate_graphics* g = pd->graphics;
	const pda_achievement_def_t* d = &c->ach->def;
	int w = c->width, h = c->height;
	int margin = c->mini ? MINI_MARGIN : LAYOUT_MARGIN;
	LCDBitmap* icon_granted = pda_ui_icon(pd, c->asset_path, c->game, c->ach, false);
	LCDBitmap* icon_locked = pda_ui_icon(pd, c->asset_path, c->game, c->ach, true);
	LCDBitmap* cb_locked = asset_bitmap(pd, c->asset_path, "check_box");
	LCDBitmap* cb_granted = asset_bitmap(pd, c->asset_path, "check_box_checked");
	LCDBitmapTable* cb_anim = asset_table(pd, c->asset_path, "check_box_anim");
	LCDBitmapTable* mask_anim = asset_table(pd, c->asset_path, "mask_anim");
	int icon_w = bitmap_width(pd, c->granted ? icon_granted : icon_locked);
	int icon_x = w - margin - icon_w;
	int icon_size = icon_w < LAYOUT_ICON_SIZE ? icon_w : LAYOUT_ICON_SIZE;

	if (c->update_minimally) {
		if (c->checkbox_frame > 0 && cb_anim) {
			LCDBitmap* f = g->getTableBitmap(cb_anim, c->checkbox_frame - 1);
			if (f) g->drawBitmap(f, margin, h - bitmap_height(pd, f) - margin, kBitmapUnflipped);
		}
		if (c->mask_frame > 0 && icon_locked && icon_granted) {
			int n = table_count(pd, mask_anim);
			if (c->mask_frame >= n) g->drawBitmap(icon_granted, icon_x, margin, kBitmapUnflipped);
			else draw_icon_frame(pd, icon_locked, icon_granted, icon_x, margin, c->mask_frame, mask_anim);
		}
		return;
	}

	if (c->shadow != PDA_COLOR_NONE && c->shadow_size > 0) {
		LCDPattern p;
		LCDSolidColor sc = pda_ui_color(c->shadow) == kColorWhite ? kColorWhite : kColorBlack;
		if (c->invert) sc = sc == kColorWhite ? kColorBlack : kColorWhite;
		pda_ui_dither(sc, SHADOW_ALPHA, p);
		g->fillRoundRect(c->shadow_size, c->shadow_size, w, h, SHADOW_CORNER, (LCDColor)p);
	}
	g->fillRoundRect(0, 0, w, h, CARD_CORNER, kColorWhite);
	g->drawRoundRect(1, 1, w - 2, h - 2, CARD_CORNER, CARD_OUTLINE, kColorBlack);

	/* icon */
	if (c->mask_frame > 0 && icon_locked && icon_granted && c->mask_frame < table_count(pd, mask_anim))
		g->drawBitmap(icon_locked, icon_x, margin, kBitmapUnflipped);   /* first animated frame looks locked */
	else {
		LCDBitmap* icon = c->granted ? icon_granted : icon_locked;
		if (icon) g->drawBitmap(icon, icon_x, margin, kBitmapUnflipped);
		else icon_size = 0;
	}

	/* name and description */
	int text_w = w - 2 * LAYOUT_MARGIN - LAYOUT_ICON_SPACING - (c->mini ? LAYOUT_ICON_SIZE : icon_size);
	LCDFont* name_font = c->mini ? (c->granted ? c->fonts->desc_granted : c->fonts->desc_locked) : (c->granted ? c->fonts->name_granted : c->fonts->name_locked);
	if (c->mini) {
		pda_ui_draw_text(pd, name_font, d->name, MINI_MARGIN, MINI_MARGIN + 2, text_w, h - 2 * LAYOUT_MARGIN - CHECKBOX_SIZE, kAlignTextLeft, 0, 0);
	} else {
		int name_max_h = h - 2 * LAYOUT_MARGIN - LAYOUT_SPACING - CHECKBOX_SIZE;
		int name_h = pda_ui_text_height(pd, name_font, d->name, text_w, name_max_h, 0);
		pda_ui_draw_text(pd, name_font, d->name, LAYOUT_MARGIN, LAYOUT_MARGIN, text_w, name_max_h, kAlignTextLeft, 0, 0);
		LCDFont* desc_font = c->granted ? c->fonts->desc_granted : c->fonts->desc_locked;
		int remaining = h - 2 * LAYOUT_MARGIN - 2 * LAYOUT_SPACING - name_h - CHECKBOX_SIZE;
		if (remaining >= g->getFontHeight(desc_font)) {
			const char* desc = (d->description_locked && !c->granted) ? d->description_locked : d->description;
			pda_ui_draw_text(pd, desc_font, desc, LAYOUT_MARGIN, LAYOUT_MARGIN + name_h + LAYOUT_SPACING, text_w, remaining, kAlignTextLeft, DESC_LEADING, 0);
		}
	}

	/* checkbox */
	if (c->checkbox_frame > 0 && cb_anim) {
		LCDBitmap* f = g->getTableBitmap(cb_anim, c->checkbox_frame - 1);
		if (f) g->drawBitmap(f, margin, h - CHECKBOX_SIZE - margin, kBitmapUnflipped);
	} else {
		LCDBitmap* cb = c->granted ? cb_granted : cb_locked;
		if (cb) g->drawBitmap(cb, margin, h - CHECKBOX_SIZE - margin, kBitmapUnflipped);
	}

	/* status text */
	LCDFont* sf = c->fonts->status;
	int status_w = 0;
	int status_h = g->getFontHeight(sf);
	if (c->mini) {
		if (c->show_unlocked_text) {
			const char* t = d->is_secret ? "Secret achievement!" : "Achievement unlocked!";
			pda_ui_draw_text(pd, sf, t, MINI_MARGIN + CHECKBOX_SIZE + MINI_MARGIN - 1, h - MINI_MARGIN - status_h + LAYOUT_STATUS_TWEAK_Y, w, status_h, kAlignTextLeft, 0, STATUS_TRACKING);
		} else if (!c->granted && d->progress_max == 0) {
			int tw = pda_ui_text_width(pd, sf, "Locked", STATUS_TRACKING);
			pda_ui_draw_text(pd, sf, "Locked", w - tw - MINI_MARGIN - LAYOUT_ICON_SIZE - LAYOUT_SPACING - 1, h - MINI_MARGIN - status_h + LAYOUT_STATUS_TWEAK_Y, tw + 2, status_h, kAlignTextLeft, 0, STATUS_TRACKING);
		}
		status_w = LAYOUT_ICON_SIZE;
	} else if (c->show_date) {
		/* viewer: right-aligned "Unlocked on YYYY-MM-DD" or "Locked" */
		char date[16];
		char* t = c->granted ? pda__format(pd, "Unlocked on %s", pda_ui_format_date(pd, c->ach->granted_at ? c->ach->granted_at : pd->system->getSecondsSinceEpoch(NULL), date)) : pda__strdup(pd, "Locked");
		if (t) {
			status_w = pda_ui_text_width(pd, sf, t, STATUS_TRACKING);
			pda_ui_draw_text(pd, sf, t, w - LAYOUT_MARGIN - status_w, h - LAYOUT_MARGIN - status_h + LAYOUT_STATUS_TWEAK_Y, status_w + 2, status_h, kAlignTextLeft, 0, STATUS_TRACKING);
			pda__free(pd, t);
		}
		if (c->granted && (d->is_secret || pda__score(d) == 0)) {
			const char* extra = d->is_secret ? "Secret achievement" : "Optional achievement";
			pda_ui_draw_text(pd, sf, extra, LAYOUT_MARGIN + CHECKBOX_SIZE + LAYOUT_SPACING, h - LAYOUT_MARGIN - status_h + LAYOUT_STATUS_TWEAK_Y, w - 2 * LAYOUT_MARGIN - LAYOUT_SPACING - CHECKBOX_SIZE, status_h, kAlignTextLeft, 0, STATUS_TRACKING);
		}
	} else {
		/* toast: left of the progress bar */
		const char* t = c->granted ? (d->is_secret ? "Secret achievement unlocked!" : "Achievement unlocked!") : "Locked";
		status_w = pda_ui_text_width(pd, sf, t, STATUS_TRACKING);
		pda_ui_draw_text(pd, sf, t, LAYOUT_MARGIN + CHECKBOX_SIZE + LAYOUT_SPACING + 3, h - LAYOUT_MARGIN - status_h + LAYOUT_STATUS_TWEAK_Y, status_w + 2, status_h, kAlignTextLeft, 0, STATUS_TRACKING);
	}

	/* progress bar */
	if (!c->granted && d->progress_max > 0) {
		int max = d->progress_max;
		int prog = c->progress < 0 ? 0 : c->progress > max ? max : c->progress;
		char* text;
		float frac;
		if (d->progress_is_percentage) {
			int pct = prog * 100 / max;
			text = pda__format(pd, "%d%%", pct);
			frac = (float)pct / 100.0f;
		} else {
			text = pda__format(pd, (c->mini || c->show_date) ? "%d/%d" : "%d / %d", prog, max);
			frac = (float)prog / (float)max;
		}
		if (text) {
			int tw = pda_ui_text_width(pd, sf, text, STATUS_TRACKING);
			int spacing = c->mini ? MINI_SPACING : LAYOUT_STATUS_SPACING;
			int pmargin = c->mini ? MINI_MARGIN : LAYOUT_MARGIN;
			/* The toast puts its status text left of the bar; the viewer and the mini toast put it right of the progress text. */
			bool status_right = c->mini || c->show_date;
			int xdiff = status_right ? 0 : status_w + 5;
			int xdiff_text = status_right ? -status_w : 5;
			pda_ui_draw_text(pd, sf, text, w - pmargin - spacing - tw + xdiff_text, h - pmargin - status_h + LAYOUT_STATUS_TWEAK_Y, tw + 2, status_h, kAlignTextLeft, 0, STATUS_TRACKING);
			int bar_w = w - 2 * LAYOUT_MARGIN - LAYOUT_STATUS_SPACING - status_w - LAYOUT_STATUS_SPACING - tw - LAYOUT_SPACING - CHECKBOX_SIZE;
			if (c->mini) bar_w += 2 * LAYOUT_STATUS_SPACING - 2 * MINI_MARGIN;
			int bar_x = pmargin + CHECKBOX_SIZE + spacing + xdiff;
			int bar_y = h - pmargin - CHECKBOX_SIZE / 2 - PROGRESS_BAR_HEIGHT / 2;
			LCDPattern half; pda_ui_dither(kColorBlack, 0.5f, half);
			g->fillRoundRect(bar_x, bar_y, (int)(frac * (float)bar_w), PROGRESS_BAR_HEIGHT, PROGRESS_BAR_CORNER, (LCDColor)half);
			g->drawRoundRect(bar_x, bar_y, bar_w, PROGRESS_BAR_HEIGHT, PROGRESS_BAR_CORNER, PROGRESS_BAR_OUTLINE, kColorBlack);
			pda__free(pd, text);
		}
	}
}
