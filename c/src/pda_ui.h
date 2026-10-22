/*
	PlaydateSquad Achievements Library — C reference implementation
	Shared UI layer (internal): easing, dither, text, asset cache, the achievement card.
*/
#ifndef PDA_UI_H
#define PDA_UI_H
#include "pda_internal.h"

/* easing, Lua signature (t, b, c, d): t in [0,d], returns b..b+c */
float pda_ui_in_quad(float t, float b, float c, float d);
float pda_ui_in_cubic(float t, float b, float c, float d);
float pda_ui_out_cubic(float t, float b, float c, float d);
float pda_ui_in_quint(float t, float b, float c, float d);
float pda_ui_out_quint(float t, float b, float c, float d);
float pda_ui_out_back(float t, float b, float c, float d, float s);   /* s = overshoot, Lua default 1.70158 */

/* Bayer 8x8 dither as an LCDColor: transparency 0 = solid color, 1 = nothing drawn */
void  pda_ui_dither(LCDSolidColor color, float transparency, LCDPattern out);
LCDColor pda_ui_color(pda_color_t c);                  /* PDA_COLOR_* -> kColor* */

/* date "YYYY-MM-DD", buffer of at least 11 bytes; returns buf */
char* pda_ui_format_date(PlaydateAPI* pd, uint32_t epoch, char* buf);
int   pda_ui_display_scale(PlaydateAPI* pd);           /* LCD_COLUMNS / getWidth() */

/* asset cache (64 entries, shared by toasts and viewer); NULL if missing (logged once) */
LCDFont*        pda_ui_font(PlaydateAPI* pd, const char* path);
LCDBitmap*      pda_ui_bitmap(PlaydateAPI* pd, const char* path);
LCDBitmapTable* pda_ui_table(PlaydateAPI* pd, const char* path);
SamplePlayer*   pda_ui_sample(PlaydateAPI* pd, const char* path);
void            pda_ui_clear_cache(PlaydateAPI* pd);   /* frees everything (tests / shutdown) */
int             pda_ui_cache_count(void);

/* fonts used by both UI modules; loads on first use */
typedef struct { LCDFont* title; LCDFont* name_locked; LCDFont* name_granted; LCDFont* desc_locked; LCDFont* desc_granted; LCDFont* status; } pda_ui_fonts_t;
bool  pda_ui_load_fonts(PlaydateAPI* pd, const char* asset_path, pda_ui_fonts_t* out);

/* text helpers: measured height is min(wrapped height, max_h) */
int   pda_ui_text_height(PlaydateAPI* pd, LCDFont* font, const char* text, int max_w, int max_h, int leading);
void  pda_ui_draw_text(PlaydateAPI* pd, LCDFont* font, const char* text, int x, int y, int max_w, int max_h, PDTextAlignment align, int leading, int tracking);
int   pda_ui_text_width(PlaydateAPI* pd, LCDFont* font, const char* text, int tracking);

/* achievement icon for local or foreign game data; falls back to default icons; NULL if none */
LCDBitmap* pda_ui_icon(PlaydateAPI* pd, const char* asset_path, const pda_game_data_t* game, const pda_achievement_t* a, bool locked);

/* sound */
void  pda_ui_play(PlaydateAPI* pd, SamplePlayer* player, float volume, float rate);

/* card */
typedef struct {
	const pda_achievement_t* ach;
	const pda_game_data_t* game;
	const pda_ui_fonts_t* fonts;
	const char* asset_path;
	int width, height;
	bool granted;
	int progress;
	bool mini;
	int checkbox_frame;      /* 0 = static; 1..N = animation frame */
	int mask_frame;          /* 0 = static; 1..N = icon mask animation frame */
	bool show_unlocked_text; /* toast: "Achievement unlocked!" */
	bool show_date;          /* viewer: "Unlocked on YYYY-MM-DD" */
	bool invert;
	pda_color_t shadow;      /* PDA_COLOR_NONE = no shadow */
	int shadow_size;
	bool update_minimally;   /* redraw only checkbox and icon over an existing render */
} pda_card_t;
void  pda_ui_draw_card(PlaydateAPI* pd, const pda_card_t* c);   /* draws at (0,0) of the current context */
#endif
