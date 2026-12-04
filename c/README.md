# Playdate Achievements — C reference implementation

A C port of the Lua reference library, for games written against the Playdate C API. It writes the same files, in the same places, as the Lua library, so viewers such as Trophy Case read them without changes, and a game migrating from Lua to C keeps its players' progress.

This directory currently provides the **core** module (achievement management and persistence) the **crossgame** module (reading other games' data), the **toasts** module (unlock pop-ups) and the **viewer** module (in-game achievements screen).

## Quickstart

1. Copy `src/pd_achievements.h`, `src/pda_internal.h`, `src/pda_internal.c` and `src/pda_achievements.c` into your project and add the `.c` files to your build. Add `src/pda_crossgame.c` only if you read other games' data, and `src/pda_ui.h`, `src/pda_ui.c` plus `src/pda_toasts.c` and/or `src/pda_viewer.c` for the UI modules.
2. Copy `../achievements/assets/` into your game's `Source/` folder (needed by the UI modules; harmless for the core).
3. Declare your achievements and initialize once:

```c
#include "pd_achievements.h"

static const pda_achievement_def_t ACHIEVEMENTS[] = {
    { .id = "first_win", .name = "First win", .description = "Win a round." },
    { .id = "collector", .name = "Collector", .description = "Collect 20 items.", .progress_max = 20 },
    { .id = "secret", .name = "Shh", .description = "You found it.", .is_secret = true },
};

int eventHandler(PlaydateAPI* pd, PDSystemEvent event, uint32_t arg) {
    if (event == kEventInit) {
        pda_config_t config = { .achievements = ACHIEVEMENTS, .achievement_count = PDA_COUNT(ACHIEVEMENTS) };
        pda_init(pd, &config);   /* name, author, description, version and gameID come from pdxinfo */
    }
    return 0;
}
```

4. During play:

```c
pda_grant("first_win");
pda_advance("collector", 1);
pda_save();   /* writes the local save and the shared file under /Shared/Achievements/<gameID>/ */
```

## Configuration

| Field | Type | Description |
|---|---|---|
| `game_id` | `const char*` | Reverse-DNS id. Defaults to `bundleID` from `pdxinfo` with any `user.NNN.` prefix removed. |
| `name`, `author`, `description`, `version` | `const char*` | Default to the matching `pdxinfo` keys. |
| `icon_path` | `const char*` | Optional 32x32 image path without extension. |
| `card_path` | `const char*` | Optional 380x90 image path without extension. |
| `achievements`, `achievement_count` | array | Your definitions. `PDA_COUNT(arr)` gives the count. |
| `save_on_grant_or_revoke` | `bool` | Call `pda_save()` automatically after `pda_grant`/`pda_revoke`. Default `false`. |
| `quiet` | `bool` | Suppress console logging. Default `false`. |

Achievement definition fields mirror the schema: `id`, `name`, `description` (required); `description_locked`, `icon`, `icon_locked`, `is_secret`, `progress_max`, `progress_is_percentage`, `score_value`. An omitted field has the schema's default. Because C cannot tell an omitted `score_value` from `0`, use `PDA_SCORE_OPTIONAL` to declare an achievement worth 0 points.

The schema requires `icon` whenever `iconLocked` is present. The library logs a warning for definitions that set only `icon_locked` but still exports them, matching the Lua library's leniency.

## API

| Function | Lua equivalent | Notes |
|---|---|---|
| `pda_result_t pda_init(PlaydateAPI*, const pda_config_t*)` | `achievements.initialize` | Returns a code instead of raising. Reads `pdxinfo`, loads the local save, exports to `/Shared`, copies images. |
| `const pda_achievement_t* pda_get_info(const char* id)` | `achievements.getInfo` | `NULL` if unknown. |
| `bool pda_is_granted(const char* id)` | `achievements.isGranted` | |
| `bool pda_grant(const char* id)` | `achievements.grant` | `false` if unknown or already granted. |
| `bool pda_revoke(const char* id)` | `achievements.revoke` | |
| `bool pda_advance_to(const char* id, int value)` | `achievements.advanceTo` | Clamps to `[0, progress_max]`; grants at max, revokes below it. |
| `bool pda_advance(const char* id, int delta)` | `achievements.advance` | |
| `float pda_completion_percentage(void)` | `achievements.completionPercentage` | Weighted by `score_value`. |
| `void pda_save(void)` | `achievements.save` | |
| `const pda_game_data_t* pda_game_data(void)` | `achievements.gameData` | Read-only view used by the UI modules. |
| `void pda_set_event_callback(pda_event_fn, void*)` | (toasts hooks) | One callback for grant, revoke and advance events. `pda_get_event_callback` reads the current one so modules can chain. |

## Crossgame

Reads the shared data other games wrote, for building achievement viewers. Requires `pda_init` first.

| Function | Lua equivalent | Notes |
|---|---|---|
| `bool pda_crossgame_game_played(const char* game_id)` | `crossgame.gamePlayed` | |
| `int pda_crossgame_list_games(char*** out_ids)` | `crossgame.listGames` | Returns the count, or -1 if `/Shared/Achievements/` does not exist. Free with `pda_crossgame_free_list(ids, count)`. |
| `pda_game_data_t* pda_crossgame_get_data(const char* game_id)` | `crossgame.getData` | Owned copy with `completion_percentage` filled; `NULL` if missing or without `specVersion`. Free with `pda_crossgame_free_data`. An explicit `scoreValue` of 0 is stored as `PDA_SCORE_OPTIONAL`, like local definitions. |
| `LCDBitmap* pda_crossgame_load_image(const char* game_id, const char* path)` | `crossgame.loadImage` | Loads from the game's `AchievementImages/` folder; free with `pd->graphics->freeBitmap`. |

## Toasts

Pop-ups that mimic the Playdate OS when an achievement is granted or advanced. Manual integration only: call `pda_toasts_update()` at the end of your update callback, after your own drawing. It returns immediately when nothing is showing.

| Function | Lua equivalent | Notes |
|---|---|---|
| `void pda_toasts_init(const pda_toasts_config_t*)` | `toasts.initialize` | Optional; `toast()` calls it with defaults. Calling again merges the non-zero fields, except `game_data`, which every config sets. |
| `bool pda_toasts_toast(const char* id)` | `toasts.toast` | Queues a toast (16 slots; the oldest is dropped when full). |
| `bool pda_toasts_is_toasting(void)` | `toasts.isToasting` | |
| `void pda_toasts_abort(void)` | `toasts.abortToasts` | Drops the queue and slides the current toast out. |
| `void pda_toasts_update(void)` | `toasts.manualUpdate` | |
| `void pda_toasts_set_volume(float)` | `toasts.setVolume` | |

Configuration mirrors `toasts.lua` except `renderMode` (manual only). Zero means the Lua default; where the Lua default is not zero the field is named so that zero keeps it: `num_description_lines` 0 → 2 (use -1 for none), `sound_volume` 0 → 1 (use -1 for silent), `no_unlock_animation` instead of `animateUnlocking`. Automatic toasts (`toast_on_grant`, `toast_on_advance`) chain on the core event callback and keep calling any callback the game had registered.

`game_data` selects another game's data (from `pda_crossgame_get_data`); `NULL` means the local game. A `NULL` config keeps the current data, while any config sets it, so a config without `game_data` switches back to the local game. Switching to different data drops pending toasts at once, so the old data can be freed right after that `pda_toasts_init` call, and must stay valid until then. Automatic toasts only appear while the toasts use the local game's data.

Known deviations: "different data" means a different pointer (Lua compares `gameID`); `invert` inverts the whole card including icons; the pause lasts 3 s (the Lua constant of 4 s is cut short by its own early-out); the animation advances by the real time between `pda_toasts_update` calls (`getCurrentTimeMilliseconds`, at most 0.25 s per call, 1/refresh rate on the first frame), so a refresh-rate change mid-toast doesn't change its duration (Lua reads the refresh rate once per sequence and counts frames); text wrapping uses the SDK's `drawTextInRect`.

## Viewer

A modal achievements screen. Manual integration: launch it after drawing your frame (the current frame buffer becomes the faded backdrop), then call `pda_viewer_update()` instead of your own drawing while `pda_viewer_has_launched()` is true:

```c
static int update(void* ud) {
    if (pda_viewer_has_launched()) { pda_viewer_update(); return 1; }
    game_update_and_draw();
    pda_toasts_update();
    return 1;
}
```

| Function | Lua equivalent | Notes |
|---|---|---|
| `bool pda_viewer_init(const pda_viewer_config_t*)` | `viewer.initialize` | Optional; preloads fonts and allocates per-achievement state. |
| `bool pda_viewer_launch(const pda_viewer_config_t*)` | `viewer.launch` | `NULL` keeps the current configuration. Fails while already open. |
| `bool pda_viewer_update(void)` | (playdate.update override) | Returns `true` while the viewer is on screen. |
| `void pda_viewer_force_exit(void)` | `viewer.forceExit` | |
| `bool pda_viewer_has_launched(void)` | `viewer.hasLaunched` | |
| `void pda_viewer_set_volume(float)` | `viewer.setVolume` | |

The viewer sets the refresh rate to 50 and the display scale to 1 while open and restores both on exit (the scale is inferred from `pd->display->getWidth()`). D-pad up/down and the crank scroll, left/right change the sort order, A opens the about screen, B closes it or exits. `update_fn` receives the fade fraction every frame; `return_fn` runs when the viewer has closed.

`game_data` works as in the toasts: a `NULL` config keeps it, any config sets it, and `NULL` means the local game. Configs passed while the viewer is open don't change the data it shows. The viewer forgets the data when it closes, before `return_fn` runs, so `return_fn` can free it.

Known deviations: after showing another game's data, `pda_viewer_launch(NULL)` shows the local game (Lua reuses the previous `gameData`); the crank acceleration is an approximation of the Lua `acceleratedChange`; `invert_cards` inverts icons too; there is no input-handler stack, so the game must ignore its own input while the viewer is open.

## Files written

- `Achievements.json` in the game's data folder: `{"grantedAt":{...},"progress":{...}}`, identical to the Lua library's save file.
- `/Shared/Achievements/<gameID>/Achievements.json`: the standard file, validated against `../achievements.schema.json` by the test suite.
- `/Shared/Achievements/<gameID>/AchievementImages/…`: icons, re-copied when `buildNumber` in `pdxinfo` increases (tracked in `_last_seen_version.txt`).

## Differences from the Lua library

- Errors are logged and reported through return values; the game is never halted. Before a successful `pda_init` there is no `PlaydateAPI*` to log through, so calls such as `pda_grant` just return `false`.
- `progress`, `progress_max` and `score_value` are integers.
- Metadata comes from `pdxinfo`, which the C API does not expose directly; the library reads the file from the bundle.
- UI integration is manual: the game calls the library's update function from its own update callback.
- The toasts and the viewer don't copy the `game_data` they are given: it must stay valid while they use it (see [Toasts](#toasts) and [Viewer](#viewer) for when they let go of it).
- The library never calls libc `printf`-family functions: on the device they pull newlib's stdio syscalls into the link. It formats through `pd->system->vaFormatString` instead.

## Building and testing

Host tests (no simulator needed), from the repository root:

```bash
cmake -G "Unix Makefiles" -DCMAKE_MAKE_PROGRAM=mingw32-make -DCMAKE_C_COMPILER=gcc -S c -B c/build
cmake --build c/build
ctest --test-dir c/build --output-on-failure
```

Requires `PLAYDATE_SDK_PATH`, CMake 3.19+, a C99 compiler and Python 3 with `jsonschema` (`python -m pip install jsonschema`). On macOS and Linux drop the two generator flags. The tests compile the library against `tests/fake_pd.c`, an in-memory `PlaydateAPI` whose JSON encoder/decoder reproduces the callback contract observed on the real SDK (see `verify_game/results.txt`).

`tests/fixtures/lua_*.json` are written by hand following the Lua library's output rules; to replace them with real captures, run the Lua `test_game` in the simulator (grant achievement 1, advance achievement 3 twice, save) and copy the two `Achievements.json` files from `Disk/Data/…` and `Disk/Shared/Achievements/…`.

Test game for the simulator and device: see `test_game/CMakeLists.txt`; build with the same commands from `c/test_game`, adding `-DCMAKE_TOOLCHAIN_FILE=$PLAYDATE_SDK_PATH/C_API/buildsupport/arm.cmake` for the device.

`verify_game/` is a throwaway project that checks SDK assumptions (reading `pdxinfo` from the bundle, scaled display width, `/Shared` read modes, `mkdir` semantics, JSON callback order). Its results live in `verify_game/results.txt`.

Compiling `src/` with `-std=c99 -pedantic` reports a duplicate typedef inside the SDK's own `pd_api_sprite.h`; the library itself is clean under `-Wall -Wextra -Werror`.

## Status

- Core module: complete; host test suite green; simulator run of `test_game` verified init, export and image copy.
- Device: builds for ARM; not yet run on hardware.
- Crossgame module: complete; host tests green. The test game's "GENERATE RANDOM DATA" and "launch viewer test1" menu entries exercise it in the simulator.
- Toasts module: complete; host tests green; simulator-verified with the test game.
- Viewer module: complete; host tests green; test game entries "launch viewer" and "launch viewer test1" exercise it in the simulator.
