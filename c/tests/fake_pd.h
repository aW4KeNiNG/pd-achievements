#ifndef FAKE_PD_H
#define FAKE_PD_H
#include <stddef.h>
#include "pd_api.h"

PlaydateAPI* fake_pd_create(void);   /* builds the API and resets all state */
PlaydateAPI* fake_pd_get(void);      /* the same API without resetting (teardown helpers) */
void fake_pd_reset(void);

/* In-memory file system. Namespaced paths: "bundle:x", "data:x", "/Shared/x".
   Directories are stored with a trailing slash. */
void        fake_fs_put(const char* path, const void* data, size_t len);
void        fake_fs_put_str(const char* path, const char* s);
void        fake_fs_mkdir(const char* path);
const char* fake_fs_get(const char* path, size_t* len);
int         fake_fs_exists(const char* path);
int         fake_fs_is_dir(const char* path);
int         fake_fs_count(void);
void        fake_fs_dump(void);
int         fake_fs_put_host_file(const char* fake_path, const char* host_path);   /* 1 ok, 0 host file missing */
int         fake_fs_export(const char* fake_path, const char* host_path);          /* 1 ok */

/* System */
void        fake_set_time(unsigned int secs);
void        fake_set_ms(unsigned int ms);                 /* getCurrentTimeMilliseconds, starts at 0 */
void        fake_advance_ms(double ms);
int         fake_alloc_live(void);
size_t      fake_alloc_bytes(void);
const char* fake_log(void);
int         fake_log_contains(const char* s);
void        fake_log_clear(void);
int         fake_error_count(void);

/* Display */
void        fake_set_scale(int s);

/* Graphics (minimal): bitmaps are fake objects that remember their load path */
const char* fake_bitmap_path(LCDBitmap* b);
int         fake_bitmaps_live(void);
int         fake_gfx_calls(const char* name);
void        fake_gfx_last_draw_xy(int* x, int* y);
void        fake_gfx_last_rrect(int* x, int* w);   /* last drawRoundRect */
int         fake_bitmap_width(LCDBitmap* b);
int         fake_bitmap_height(LCDBitmap* b);

/* Sound */
void        fake_sound_last_play(const char** path, float* volume, float* rate);
int         fake_sound_play_count(void);
int         fake_players_live(void);

/* Display */
void        fake_set_refresh_rate(float r);
int         fake_get_scale(void);
float       fake_get_refresh_rate(void);

/* Input */
void        fake_set_buttons(PDButtons current, PDButtons pushed);   /* pushed is consumed by one getButtonState call */
void        fake_set_crank(float change);                            /* consumed by one getCrankChange call */

/* Fake JSON (fake_json.c) */
extern const struct playdate_json fake_json_api;

#endif
