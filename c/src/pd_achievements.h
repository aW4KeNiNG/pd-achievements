/*
	PlaydateSquad Achievements Library — C reference implementation
	https://github.com/PlaydateSquad/pd-achievements

	Released to the public domain under the Unlicense <https://unlicense.org>.
*/
#ifndef PD_ACHIEVEMENTS_H
#define PD_ACHIEVEMENTS_H

#include <stdbool.h>
#include <stdint.h>
#include "pd_api.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Pass as score_value to declare an optional achievement (scoreValue 0 in the schema). */
#define PDA_SCORE_OPTIONAL (-1)
#define PDA_COUNT(arr) ((int)(sizeof(arr) / sizeof((arr)[0])))

typedef struct {
	const char* id;                  /* required, unique within the game */
	const char* name;                /* required */
	const char* description;         /* required */
	const char* description_locked;  /* optional: shown while locked */
	const char* icon;                /* optional: 32x32 image path without extension */
	const char* icon_locked;         /* optional */
	bool        is_secret;
	int         progress_max;        /* 0 = not incremental */
	bool        progress_is_percentage;
	int         score_value;         /* 0 = default (1); PDA_SCORE_OPTIONAL = explicit 0 */
} pda_achievement_def_t;

typedef struct {
	const char* game_id;             /* NULL: bundleID from pdxinfo without the user.NNN. prefix */
	const char* name;                /* NULL: from pdxinfo */
	const char* author;              /* NULL: from pdxinfo */
	const char* description;         /* NULL: from pdxinfo */
	const char* version;             /* NULL: from pdxinfo */
	const char* icon_path;           /* optional: 32x32 list icon */
	const char* card_path;           /* optional: 380x90 card art */
	const pda_achievement_def_t* achievements;
	int  achievement_count;
	bool save_on_grant_or_revoke;
	bool quiet;                      /* suppress console logging */
} pda_config_t;

typedef struct {
	pda_achievement_def_t def;
	uint32_t granted_at;             /* seconds since 2000-01-01 UTC; 0 = not granted */
	int      progress;
} pda_achievement_t;

typedef struct {
	const char* game_id;
	const char* name;
	const char* author;
	const char* description;
	const char* version;
	const char* spec_version;
	const char* icon_path;
	const char* card_path;
	pda_achievement_t* achievements;
	int   count;
	float completion_percentage;     /* filled by the crossgame module */
} pda_game_data_t;

typedef enum {
	PDA_OK = 0,
	PDA_ERR_ALREADY_INITIALIZED,
	PDA_ERR_MISSING_GAME_ID,
	PDA_ERR_INVALID_FIELD,
	PDA_ERR_DUPLICATE_ID,
	PDA_ERR_OUT_OF_MEMORY
} pda_result_t;

typedef enum { PDA_EVENT_GRANT, PDA_EVENT_REVOKE, PDA_EVENT_ADVANCE } pda_event_t;
typedef enum { PDA_COLOR_BLACK = 0, PDA_COLOR_WHITE, PDA_COLOR_NONE } pda_color_t;
typedef void (*pda_event_fn)(pda_event_t event, const char* id, int previous_progress, void* userdata);

pda_result_t pda_init(PlaydateAPI* pd, const pda_config_t* config);
const pda_achievement_t* pda_get_info(const char* id);
bool  pda_is_granted(const char* id);
bool  pda_grant(const char* id);
bool  pda_revoke(const char* id);
bool  pda_advance_to(const char* id, int value);
bool  pda_advance(const char* id, int delta);
float pda_completion_percentage(void);
void  pda_save(void);
const pda_game_data_t* pda_game_data(void);
void  pda_set_event_callback(pda_event_fn fn, void* userdata);
void  pda_get_event_callback(pda_event_fn* fn, void** userdata);

/* ---- crossgame: read other games' shared achievement data (requires pda_init) ---- */
bool             pda_crossgame_game_played(const char* game_id);
int              pda_crossgame_list_games(char*** out_ids);      /* count, or -1; free with pda_crossgame_free_list */
void             pda_crossgame_free_list(char** ids, int count);
pda_game_data_t* pda_crossgame_get_data(const char* game_id);   /* NULL if missing or without specVersion */
void             pda_crossgame_free_data(pda_game_data_t* data);
LCDBitmap*       pda_crossgame_load_image(const char* game_id, const char* path);   /* free with pd->graphics->freeBitmap */

/* ---- toasts: pop-ups for granted / advanced achievements (manual update) ---- */
typedef struct {
	const char* asset_path;           /* NULL -> "achievements/assets" (copied on init) */
	bool  toast_on_grant;
	bool  toast_on_advance;
	float toast_on_advance_fraction;  /* 0 = every advance; (0,1] = only when crossing multiples of that fraction */
	int   num_description_lines;      /* 0 -> 2; -1 -> none */
	bool  toast_from_top;
	bool  mini_mode;
	bool  invert;
	float sound_volume;               /* 0 -> 1.0; -1 -> silent */
	const pda_game_data_t* game_data; /* NULL -> the local game; keep it valid until another config replaces it */
	pda_color_t shadow_color;         /* PDA_COLOR_BLACK default */
	bool  assume_granted;
	bool  no_unlock_animation;
} pda_toasts_config_t;

void pda_toasts_init(const pda_toasts_config_t* config);   /* NULL = defaults; calling again merges non-zero fields, game_data is always set */
bool pda_toasts_toast(const char* id);                     /* queues a toast; false if id unknown */
bool pda_toasts_is_toasting(void);
void pda_toasts_abort(void);                               /* drops the queue and slides the current toast out */
void pda_toasts_update(void);                              /* call at the end of your update, after drawing */
void pda_toasts_set_volume(float v);

/* ---- viewer: modal achievements screen (manual update) ---- */
typedef enum { PDA_SORT_DEFAULT = 0, PDA_SORT_RECENT, PDA_SORT_PROGRESS, PDA_SORT_NAME } pda_sort_t;
typedef enum { PDA_SUMMARY_COUNT = 0, PDA_SUMMARY_PERCENT, PDA_SUMMARY_SCORE, PDA_SUMMARY_NONE } pda_summary_t;

typedef struct {
	const char* asset_path;           /* NULL -> "achievements/assets" (copied on init) */
	int   num_description_lines;      /* 0 -> 2; -1 -> none */
	pda_color_t fade_color;           /* PDA_COLOR_BLACK default; PDA_COLOR_NONE = no fade */
	bool  disable_about_screen;
	bool  invert_cards;
	float sound_volume;               /* 0 -> 1.0; -1 -> silent */
	pda_sort_t sort_order;
	pda_summary_t summary_mode;
	bool  disable_background;
	const pda_game_data_t* game_data; /* NULL -> the local game; forgotten when the viewer closes */
	void (*update_fn)(float fade, void* userdata);   /* called every frame before drawing; fade 0..1 */
	void (*return_fn)(void* userdata);               /* called when the viewer has closed */
	void* userdata;
} pda_viewer_config_t;

bool pda_viewer_init(const pda_viewer_config_t* config);    /* NULL = defaults; calling again merges non-zero fields, game_data is always set */
bool pda_viewer_launch(const pda_viewer_config_t* config);  /* call after drawing your frame; NULL = current config */
bool pda_viewer_update(void);                               /* call instead of your drawing while it returns true */
void pda_viewer_force_exit(void);
bool pda_viewer_has_launched(void);
void pda_viewer_set_volume(float v);

#ifdef __cplusplus
}
#endif
#endif
