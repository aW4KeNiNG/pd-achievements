#ifndef PDA_INTERNAL_H
#define PDA_INTERNAL_H

#include <stdbool.h>
#include <stddef.h>
#include "pd_api.h"
#include "pd_achievements.h"

#define PDA_SPEC_VERSION        "1.0.0"
#define PDA_SHARED_ROOT         "/Shared/Achievements/"
#define PDA_DATA_FILE_NAME      "Achievements.json"
#define PDA_IMAGES_SUBDIR       "AchievementImages/"
#define PDA_IMAGES_VERSION_FILE "_last_seen_version.txt"
#define PDA_PDXINFO_LINE_MAX    256
/* Read mode for files under /Shared; verify_game showed every mode works on the simulator. */
#define PDA_SHARED_READ_MODE    (kFileRead | kFileReadData)

/* memory */
void* pda__alloc(PlaydateAPI* pd, size_t size);
void  pda__free(PlaydateAPI* pd, void* p);
char* pda__strdup(PlaydateAPI* pd, const char* s);
char* pda__format(PlaydateAPI* pd, const char* fmt, ...);

/* paths (returned strings are owned by the caller) */
char* pda__path_game_root(PlaydateAPI* pd, const char* game_id);
char* pda__path_data_file(PlaydateAPI* pd, const char* game_id);
char* pda__path_images_dir(PlaydateAPI* pd, const char* game_id);
char* pda__path_images_version(PlaydateAPI* pd, const char* game_id);
char* pda__force_extension(PlaydateAPI* pd, const char* path, const char* ext);
char* pda__dirname(PlaydateAPI* pd, const char* path);

/* files */
bool  pda__file_exists(PlaydateAPI* pd, const char* path);
bool  pda__dir_exists(PlaydateAPI* pd, const char* path);
bool  pda__mkdir_p(PlaydateAPI* pd, const char* path);
char* pda__read_file(PlaydateAPI* pd, const char* path, FileOptions mode, size_t* out_len);
bool  pda__write_file(PlaydateAPI* pd, const char* path, const void* data, size_t len);
bool  pda__copy_file(PlaydateAPI* pd, const char* src, const char* dst);

/* logging */
void  pda__log(PlaydateAPI* pd, bool quiet, const char* fmt, ...);

/* pdxinfo */
typedef struct {
	char* name;
	char* author;
	char* description;
	char* version;
	char* bundle_id;
	int   build_number;
} pda__pdxinfo_t;

bool  pda__read_pdxinfo(PlaydateAPI* pd, pda__pdxinfo_t* out);
void  pda__free_pdxinfo(PlaydateAPI* pd, pda__pdxinfo_t* info);
void  pda__strip_user_prefix(char* bundle_id);

/* core helpers */
int   pda__score(const pda_achievement_def_t* def);
float pda__completion_of(const pda_game_data_t* d);
PlaydateAPI* pda__pd(void);                                /* NULL before pda_init */
void  pda__reset_for_tests(void);

/* toasts test hooks */
typedef struct { bool toasting; int queue_len; int phase; float anim; int x, y, w, h; bool mini; int checkbox_frame, mask_frame; } pda__toasts_debug_t;
void  pda__toasts_debug(pda__toasts_debug_t* out);   /* phase: 0 idle, 1 in, 2 pause, 3 out, 4 after */
void  pda__toasts_reset(void);                       /* drop state, unhook events, free the card bitmap */

/* viewer test hooks */
typedef struct {
	bool launched; int phase;          /* 0 idle, 1 animating in, 2 main, 3 animating out */
	float scroll, max_scroll, scroll_speed;
	int sort_order; int about_anim;    /* -1 = about screen closed */
	int num_hidden, num_completed, possible_score, completion_score; float completion;
	int count; int order[64];          /* sorted achievement indices (definition order) */
	int card_height;
} pda__viewer_debug_t;
void  pda__viewer_debug(pda__viewer_debug_t* out);
void  pda__viewer_reset(void);

#endif
