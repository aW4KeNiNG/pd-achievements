# Playdate Achievements — Zig package

A Zig package for Playdate games written with playdate.zig. It compiles the [C reference implementation](../c/README.md) (`../c/src`) unchanged and puts a thin Zig layer on top: real default values, an error set and namespaces instead of zero-means-default structs and result codes. All the logic is the C library's, so the package writes the same files, in the same places, as the Lua and C libraries: viewers such as Trophy Case read them without changes, and a game that moves between the three keeps its players' progress.

It provides the same four modules as the C library: **core** (achievement management and persistence), **crossgame** (reading other games' data), **toasts** (unlock pop-ups) and **viewer** (in-game achievements screen). What each one does, the files it writes and its known deviations from the Lua library are described in [`../c/README.md`](../c/README.md); this document covers what is specific to Zig.

## Quickstart

1. Add the package to your game's `build.zig.zon`. The game also needs its `playdate` dependency (see playdate.zig's README). While working on both locally you can depend on a checkout by path instead, as `test_game/` does (`.pd_achievements = .{ .path = "../pd-achievements" }`).

```bash
zig fetch --save git+https://github.com/aW4KeNiNG/pd-achievements
```

Not installable by URL yet: the `playdate` dependency in the package's `build.zig.zon` is a `.path` outside the package root, which Zig 0.17 rejects in fetched packages. Until it becomes a URL, depend on a local checkout by `.path`, as `test_game/` does; the command above is for later.

2. Add the achievements module and the library's assets to the `.pdx` in your `build.zig`:

```zig
const std = @import("std");
const playdate = @import("playdate");
const pda = @import("pd_achievements");

pub fn build(b: *std.Build) !void {
    const optimize = b.standardOptimizeOption(.{});

    const pdx = try playdate.addPdx(b, .{
        .name = "mygame",
        .root_source_file = b.path("src/main.zig"),
        .pdxinfo = b.path("pdxinfo"),
        .optimize = optimize,
        .assets_dir = null, // or your own assets directory
        // Fonts, images and sounds of the toasts and the viewer.
        .extra_dirs = &.{
            .{ .source = pda.assetsDir(b), .dest = "achievements/assets" },
        },
    });
    // One achievements module per root module (three simulators and the
    // device), built on the game's own playdate module for that target.
    for (pdx.modules) |mod| {
        mod.addImport("achievements", pda.createModule(b, mod.import_table.get("playdate").?));
    }

    b.installDirectory(.{
        .source_dir = pdx.pdx,
        .install_dir = .prefix,
        .install_subdir = "mygame.pdx",
    });
    const run = b.step("run", "Run in the simulator");
    run.dependOn(pdx.run_step);
    run.dependOn(b.getInstallStep());

    const dist = b.step("dist", "Package the device-only .pdx for release");
    dist.dependOn(pdx.dist_step);
}
```

3. Declare your achievements and initialize once:

```zig
const playdate = @import("playdate");
const achievements = @import("achievements");

pub const panic = playdate.panic.handlers;

const defs = [_]achievements.Achievement{
    .{ .id = "first_win", .name = "First win", .description = "Win a round." },
    .{ .id = "collector", .name = "Collector", .description = "Collect 20 items.", .progress_max = 20 },
    .{ .id = "secret", .name = "Shh", .description = "You found it.", .is_secret = true },
};

fn update(userdata: ?*anyopaque) callconv(.c) c_int {
    _ = userdata;
    // ... update and draw your game, then:
    achievements.toasts.update();
    return 1;
}

pub export fn eventHandler(pd: *playdate.PlaydateAPI, event: playdate.SystemEvent, arg: u32) callconv(.c) c_int {
    _ = arg;
    if (event == .Init) {
        playdate.panic.init(pd);
        // Name, author, description, version and game ID come from pdxinfo.
        if (achievements.init(pd, .{ .achievements = &defs })) {
            achievements.toasts.init(.{ .toast_on_grant = true, .toast_on_advance = true });
        } else |err| {
            pd.system.logToConsole("achievements init failed: %s", @errorName(err).ptr);
        }
        pd.system.setUpdateCallback(update, null);
    }
    return 0;
}
```

4. During play:

```zig
_ = achievements.grant("first_win");
_ = achievements.advance("collector", 1);
achievements.save(); // writes the local save and the shared file under /Shared/Achievements/<gameID>/
```

## Requirements

- Zig 0.17.0 (`minimum_zig_version` in `build.zig.zon`) and the Playdate SDK 3.1.2, with `PLAYDATE_SDK_PATH` set. Your game's build needs the variable (`createModule` reads the SDK's C headers from `$PLAYDATE_SDK_PATH/C_API`), and so does this repository's `zig build test`.
- A playdate.zig version whose `PdxOptions` has `extra_dirs`, which is how the assets reach the `.pdx`.
- Nothing else: Zig compiles the C sources itself, no libc is linked, and the package adds no downloads of its own. Its `playdate` and `translate_c` dependencies are lazy and only used by this repository's tests, so a game's build never fetches them on this package's behalf (visible only with an empty Zig cache; a warm one already has them).

## Configuration

`achievements.init` takes its `Config` at compile time (`comptime cfg: Config`): the C library keeps pointers to the definitions and their strings, and comptime values live as long as the program. Every field has its real default, so a field left out has the value in the tables below.

`Config`:

| Field | Type | Default | Description |
|---|---|---|---|
| `achievements` | `[]const Achievement` | required | Your definitions. May be empty. |
| `game_id` | `?[:0]const u8` | `null` | Reverse-DNS id. `null` takes `bundleID` from `pdxinfo` with any `user.NNN.` prefix removed. |
| `name`, `author`, `description`, `version` | `?[:0]const u8` | `null` | `null` takes the matching `pdxinfo` key. |
| `icon_path` | `?[:0]const u8` | `null` | Optional 32x32 image path without extension. |
| `card_path` | `?[:0]const u8` | `null` | Optional 380x90 image path without extension. |
| `save_on_grant_or_revoke` | `bool` | `false` | Call `save()` automatically after `grant`/`revoke`. |
| `quiet` | `bool` | `false` | Suppress console logging. |

`Achievement` mirrors the schema:

| Field | Type | Default | Description |
|---|---|---|---|
| `id`, `name`, `description` | `[:0]const u8` | required | |
| `description_locked`, `icon`, `icon_locked` | `?[:0]const u8` | `null` | |
| `is_secret` | `bool` | `false` | |
| `progress_max` | `u31` | `0` | `0` means the achievement has no progress. |
| `progress_is_percentage` | `bool` | `false` | |
| `score_value` | `u31` | `1` | `0` declares an optional achievement worth 0 points (no `PDA_SCORE_OPTIONAL` here). |

The schema requires `icon` whenever `icon_locked` is present; the library logs a warning for definitions that set only `icon_locked` but still exports them (see the C README).

`toasts.Config`:

| Field | Type | Default | Description |
|---|---|---|---|
| `asset_path` | `?[:0]const u8` | `null` | Where the library's assets are in the `.pdx`. `null` is `"achievements/assets"`. |
| `toast_on_grant` | `bool` | `false` | Toast automatically on every grant. |
| `toast_on_advance` | `bool` | `false` | Toast automatically on advances. |
| `toast_on_advance_fraction` | `f32` | `0` | `0` toasts every advance; a value in (0, 1] only when progress crosses a multiple of that fraction. |
| `num_description_lines` | `u8` | `2` | `0` hides the description. |
| `toast_from_top` | `bool` | `false` | Slide in from the top instead of the bottom. |
| `mini_mode` | `bool` | `false` | Small toasts without description. |
| `invert` | `bool` | `false` | Black card with white text. |
| `sound_volume` | `f32` | `1.0` | `0` is silent. |
| `game_data` | `?*const GameData` | `null` | The achievements to toast. `null` is the local game; see the notes under Differences before passing data. |
| `shadow_color` | `Color` | `.black` | `.black`, `.white` or `.none` (no shadow). |
| `assume_granted` | `bool` | `false` | Show every toast as granted, even if the achievement is not. |
| `unlock_animation` | `bool` | `true` | Animate the checkbox of granted achievements. |

`viewer.Config`:

| Field | Type | Default | Description |
|---|---|---|---|
| `asset_path` | `?[:0]const u8` | `null` | As in `toasts.Config`. |
| `num_description_lines` | `u8` | `2` | `0` hides the description. |
| `fade_color` | `Color` | `.black` | Color the game frame fades to behind the viewer. `.none` does not fade. |
| `about_screen` | `bool` | `true` | Allow the about screen. |
| `invert_cards` | `bool` | `false` | White headers and black cards. |
| `sound_volume` | `f32` | `1.0` | `0` is silent. |
| `sort_order` | `Sort` | `.default` | `.default`, `.recent`, `.progress` or `.name`; the player can change it. |
| `summary_mode` | `Summary` | `.count` | `.count`, `.percent`, `.score` or `.none`. |
| `background` | `bool` | `true` | Show the captured frame behind the viewer. With `false`, draw something yourself in `update_fn`. |
| `game_data` | `?*const GameData` | `null` | The achievements to show. `null` is the local game. |
| `update_fn` | `?*const fn (fade: f32, userdata: ?*anyopaque) callconv(.c) void` | `null` | Called every frame before the viewer draws; `fade` goes from 0 to 1. |
| `return_fn` | `?*const fn (userdata: ?*anyopaque) callconv(.c) void` | `null` | Called when the viewer has closed. |
| `userdata` | `?*anyopaque` | `null` | Passed to both callbacks. |

The options mirror the Lua ones ([toasts](../docs/toasts.md), [viewer](../docs/viewer.md)) in snake case. Zero means zero: `num_description_lines = 0` hides descriptions and `sound_volume = 0` silences, where the C structs need -1 for both. The booleans that C negates are positive here: `unlock_animation`, `about_screen` and `background` replace `no_unlock_animation`, `disable_about_screen` and `disable_background`.

## API

Everything is in the `achievements` module you import: the core functions at the top level, the `toasts`, `viewer` and `crossgame` namespaces, and `achievements.ffi`, the raw C API (the 30 `pda_*` functions and the C structs and enums, under their C names, as in `pd_achievements.h`) for anything the Zig layer does not wrap. Achievement ids and paths are `[:0]const u8`, so string literals work.

Types:

- `Achievement`, `Config`: see Configuration. `InitError` is `AlreadyInitialized`, `MissingGameId`, `InvalidField`, `DuplicateId` or `OutOfMemory`.
- `Info`: an achievement's definition (`def`) and state (`granted_at`, `progress`, `isGranted()`). Its strings are `?[*:0]const u8`, as the C library stores them.
- `GameData`: a game's metadata, `count`, `completion_percentage`, `entries()` (the achievements as a slice of `Info`) and `deinit()`, which frees data returned by `crossgame.getData` and only that.
- `Event` (`.grant`, `.revoke`, `.advance`), `EventFn` and `EventCallback`.
- `Color` (`.black`, `.white`, `.none`), `Sort` (`.default`, `.recent`, `.progress`, `.name`), `Summary` (`.count`, `.percent`, `.score`, `.none`).

### Core

| Function | C function | Notes |
|---|---|---|
| `init(pd, comptime cfg: Config) InitError!void` | `pda_init` | Call once, on `.Init`. Reads `pdxinfo`, loads the local save, exports to `/Shared`, copies images. |
| `getInfo(id) ?*const Info` | `pda_get_info` | `null` if unknown. The pointer stays valid, and up to date, while the library is initialized. |
| `isGranted(id) bool` | `pda_is_granted` | |
| `grant(id) bool` | `pda_grant` | `false` if unknown or already granted. |
| `revoke(id) bool` | `pda_revoke` | `false` if unknown. |
| `advanceTo(id, value: i32) bool` | `pda_advance_to` | Clamps to `[0, progress_max]`; grants at the maximum, revokes below it. `false` if unknown or without `progress_max`. |
| `advance(id, delta: i32) bool` | `pda_advance` | `advanceTo` the current progress plus `delta`. |
| `completionPercentage() f32` | `pda_completion_percentage` | From 0 to 1, weighted by `score_value`; 1 when there is nothing to score. |
| `save() void` | `pda_save` | |
| `gameData() *const GameData` | `pda_game_data` | The local game's data. Only valid after a successful `init`. |
| `setEventCallback(f: ?EventFn, userdata) void` | `pda_set_event_callback` | One callback for grant, revoke and advance; `null` removes it. |
| `getEventCallback() EventCallback` | `pda_get_event_callback` | The current callback, to chain to it from a new one. |

```zig
fn onEvent(event: achievements.Event, id: [*:0]const u8, previous_progress: c_int, userdata: ?*anyopaque) callconv(.c) void {
    _ = userdata;
    pd.system.logToConsole("event %d for %s (previous progress %d)", @backingInt(event), id, previous_progress);
}

achievements.setEventCallback(onEvent, null);
```

Register your callback before calling `toasts.init` with `toast_on_grant` or `toast_on_advance`: the automatic toasts chain on the callback registered at that moment, and one registered later replaces them.

### Toasts

Manual integration: call `toasts.update()` at the end of your update callback, after your own drawing. It returns immediately when nothing is showing. Needs the core initialized.

| Function | C function | Notes |
|---|---|---|
| `toasts.init(cfg: toasts.Config) void` | `pda_toasts_init` | Optional; `toast()` initializes with the defaults. Configure once (see Differences). |
| `toasts.toast(id) bool` | `pda_toasts_toast` | Queues a toast (16 slots; the oldest is dropped when full). `false` if unknown. |
| `toasts.isToasting() bool` | `pda_toasts_is_toasting` | |
| `toasts.abort() void` | `pda_toasts_abort` | Empties the queue and hurries the current toast out. |
| `toasts.update() void` | `pda_toasts_update` | |
| `toasts.setVolume(v: f32) void` | `pda_toasts_set_volume` | `0` silences. Ignored until the toasts are initialized. |

### Viewer

A modal achievements screen. Manual integration: launch it after drawing your frame (the current frame buffer becomes the faded backdrop), then call `viewer.update()` instead of your own drawing while `viewer.hasLaunched()` is true:

```zig
fn update(userdata: ?*anyopaque) callconv(.c) c_int {
    _ = userdata;
    if (achievements.viewer.hasLaunched()) {
        _ = achievements.viewer.update();
        return 1;
    }
    gameUpdateAndDraw();
    achievements.toasts.update();
    return 1;
}

// After drawing, for instance when the player picks a menu entry:
_ = achievements.viewer.launch(.{ .num_description_lines = 1 });
```

| Function | C function | Notes |
|---|---|---|
| `viewer.init(cfg: viewer.Config) bool` | `pda_viewer_init` | Optional; preloads fonts and allocates per-achievement state. Needs the core initialized and the fonts in the asset path. Configure once (see Differences). |
| `viewer.launch(cfg: ?viewer.Config) bool` | `pda_viewer_launch` | `null` keeps the current configuration (see Differences). `false` while already open or if it cannot initialize. |
| `viewer.update() bool` | `pda_viewer_update` | `true` while the viewer is on screen. |
| `viewer.forceExit() void` | `pda_viewer_force_exit` | Starts the closing animation. |
| `viewer.hasLaunched() bool` | `pda_viewer_has_launched` | |
| `viewer.setVolume(v: f32) void` | `pda_viewer_set_volume` | `0` silences. Ignored until the viewer is initialized. |

Controls, refresh rate and display scale behave as the C README describes. Its note applies: there is no input-handler stack, so the game must ignore its own input while the viewer is open.

### Crossgame

Reads the shared data other games wrote, for building achievement viewers. Every function fails softly (`null` or `false`) before `init`.

| Function | C function | Notes |
|---|---|---|
| `crossgame.gamePlayed(game_id) bool` | `pda_crossgame_game_played` | |
| `crossgame.listGames() ?GameList` | `pda_crossgame_list_games` | `null` if `/Shared/Achievements/` does not exist. `GameList` has `ids()` (a slice of `[*:0]const u8`) and `deinit()`. |
| `crossgame.getData(game_id) ?*GameData` | `pda_crossgame_get_data` | An owned copy; `null` if missing or without `specVersion`. Free with `deinit()`. |
| `crossgame.loadImage(game_id, path) ?*playdate.Bitmap` | `pda_crossgame_load_image` | From the game's `AchievementImages/` folder; free with `pd.graphics.freeBitmap`. |

```zig
if (achievements.crossgame.listGames()) |list| {
    defer list.deinit();
    for (list.ids()) |id| pd.system.logToConsole("shared: %s", id);
}

if (achievements.crossgame.getData("com.example.other")) |data| {
    defer data.deinit();
    for (data.entries()) |info| {
        if (info.isGranted()) pd.system.logToConsole("granted: %s", info.def.id.?);
    }
}
```

Free lists and data while the library is initialized.

## Differences from the C library

- **`createModule` takes the game's own `playdate` module** (`mod.import_table.get("playdate").?`, inside the `for (pdx.modules)` loop), never a new one: Zig 0.17 rejects two modules with the same root file, and sharing it makes `*PlaydateAPI`, `*Bitmap` and the other types the same ones your game uses.
- **The assets go to `achievements/assets`**, the C library's default `asset_path`: pass `.{ .source = pda.assetsDir(b), .dest = "achievements/assets" }` in `extra_dirs`. Any other destination needs the same path as `asset_path` in `toasts.Config` and `viewer.Config`.
- **No libc is linked, in any target.** The C library needs seven functions that compiler_rt does not provide (`strcmp`, `strncmp`, `strchr`, `strrchr`, `memchr`, `strtol` and `qsort`, which are in `zig/libc/shim.zig`, with minimal headers in `zig/libc/include/`); compiler_rt supplies `mem*`, `strlen`, `sinf` and `floorf`. The shim's symbols are weak and hidden, so a game that links libc itself still builds, without duplicate symbols.
- **A second `toasts.init` or `viewer.init` keeps some earlier values.** The Zig layer always sends the full configuration, but the C library merges only the fields that are non-zero in it. A later `init` cannot set back a boolean to its default (`false`, or `true` for `unlock_animation`, `about_screen` and `background`), `toast_on_advance_fraction` to 0, a pointer to `null` (`asset_path`, `game_data`, the viewer's callbacks and `userdata`) or an enum to its first value (`shadow_color`, `fade_color`, `sort_order`, `summary_mode`): those keep the earlier value. `num_description_lines` and `sound_volume` are always applied, so a later call that does not set them resets them to 2 and 1.0. Configure once. The same applies to `viewer.launch(cfg)`, which configures the viewer on every call.
- **`viewer.Config.game_data = null` always shows the local game.** `viewer.init` and `viewer.launch(cfg)` send the local game's data explicitly; C would keep the pointer of an earlier call, which dangles once you free the other game's data. `viewer.launch(null)` still keeps the current configuration as it stands, so after showing another game's data, launch again with your own configuration: the one you normally use, with `game_data` left null.
- **`toasts.Config.game_data = null` is passed on as `null`, as in C.** C turns the automatic toasts (`toast_on_grant`, `toast_on_advance`) off whenever it is given data explicitly, the local game's too, so the wrapper cannot send the local data instead. A second call with `null` keeps the data of an earlier one, if any: if you pass another game's data to `toasts.init`, keep it alive for as long as you toast.
- **`score_value = 0` declares an optional achievement**, and `1` is the default; in C `0` is the default and `PDA_SCORE_OPTIONAL` is the explicit 0. `num_description_lines` and `sound_volume` also take 0 literally (see Configuration).
- **`init` returns an error set** instead of `pda_result_t`, and `gameData()` returns a non-optional pointer, valid only after a successful `init` (C returns `NULL` before it).
- **`GameData.entries()`** is the slice of achievements (C: the `achievements` array and `count`). It is not called `achievements()` because Zig does not allow a method named like a field. `deinit()` takes a mutable pointer, so calling it on `gameData()`, which is `*const`, does not compile.

## Building and testing

Host tests (no simulator needed), from the repository root:

```bash
zig build test
```

Requires `PLAYDATE_SDK_PATH`. The `playdate` dependency in the repository's `build.zig.zon` is a `.path` to a local playdate.zig checkout; point it at yours first. The first run also fetches `translate_c`. The tests are:

- the shim's seven functions against known cases (including a `libc_link` program that links the system libc next to the shim);
- the configuration types: defaults, the -1 sentinels, the inverted booleans and the translation to the C structs;
- the layout of every `extern` struct and enum in `src/ffi.zig` against `pd_achievements.h`, translated by `translate_c`, so a header change that `ffi.zig` does not follow fails the build;
- the Zig layer against the real C library and the fake Playdate API of the C tests (`c/tests/fake_pd.c`), including that freeing lists and data leaves no allocation behind.

The C logic itself is covered by the C library's own tests and is not repeated.

Test game for the simulator and device, `zig/test_game/`: a port of `c/test_game` with the same menu, built the way a game builds it (it depends on the package by path and uses `createModule` and `assetsDir` as in the Quickstart). Its `build.zig.zon` also has a local `playdate` path to adjust. From `zig/test_game`:

```bash
zig build                        # zig-out/pda_zig_test.pdx
zig build run                    # build and launch the Simulator
zig build dist --release=small   # device-only .pdx and .zip under zig-out/dist
```

The release package carries `achievements/assets` and `pdex.bin`.

The test game shares its bundle ID with the C test game, so clear the data of one before comparing them side by side: delete `Disk/Data/com.example.achievementtest` and `Disk/Shared/Achievements/com.example.achievementtest*` in the Simulator's `Disk/` folder (in the SDK folder by default). It also uses `pda__toasts_reset`, a test hook of the C library, to switch toast styles at runtime; a game should configure its toasts once.

## Known issues

- Calling `grant`, `revoke`, `advance` or `advanceTo` before a successful `init` (a failed `init` leaves the same state) crashes inside the C library's logger, which has no API pointer yet. `isGranted` and `getInfo` do not log, so they just return `false` or `null`. Call `init` first, as in the Quickstart.
- The deviations from the Lua library listed in the C README (toasts, viewer) apply here too.

## Status

- All four modules are wrapped, and `zig build test` is green.
- The test game builds for the three simulators and for the device, and starts in the Simulator, where `init` exports the shared file. Its menu has not yet been compared side by side with the Lua and C test games.
- Device: the `.pdx` builds and packages for ARM; not yet run on hardware.
