//! The Zig layer over the real C library, run against the fake Playdate API
//! of the C tests (c/tests/fake_pd.c and fake_json.c). The C library's own
//! suites cover its logic; these tests check that each wrapper reaches the
//! right C function and translates its arguments and results.

const std = @import("std");
const playdate = @import("playdate");
const achievements = @import("achievements");

const testing = std.testing;
const crossgame = achievements.crossgame;

// The fake API (c/tests/fake_pd.h).
extern fn fake_pd_create() *playdate.PlaydateAPI;
extern fn fake_pd_get() *playdate.PlaydateAPI;
extern fn fake_fs_put_str(path: [*:0]const u8, s: [*:0]const u8) void;
extern fn fake_set_time(secs: c_uint) void;
extern fn fake_alloc_live() c_int;
extern fn fake_bitmaps_live() c_int;
extern fn fake_players_live() c_int;

// Test hooks of the C library (c/src/pda_internal.h and pda_ui.h).
extern fn pda__reset_for_tests() void;
extern fn pda__toasts_reset() void;
extern fn pda__viewer_reset() void;
extern fn pda_ui_clear_cache(pd: *playdate.PlaydateAPI) void;
extern fn pda__viewer_debug(out: *ViewerDebug) void;

/// pda__viewer_debug_t of c/src/pda_internal.h.
const ViewerDebug = extern struct {
    launched: bool,
    phase: c_int,
    scroll: f32,
    max_scroll: f32,
    scroll_speed: f32,
    sort_order: c_int,
    about_anim: c_int,
    num_hidden: c_int,
    num_completed: c_int,
    possible_score: c_int,
    completion_score: c_int,
    completion: f32,
    count: c_int,
    order: [64]c_int,
    card_height: c_int,
};

// The game of c/tests/test_core.c.
const PDXINFO = "name=Achievement Test\nauthor=You, Inc\ndescription=Testing grounds for adding achievements.\n" ++
    "bundleID=com.example.achievementtest\nversion=0.2\nbuildNumber=4\n";

const GAME_ID = "com.example.achievementtest";

const DEFS = [_]achievements.Achievement{
    .{ .id = "test_achievement", .name = "Achievement 1 Name", .description = "Achievement 1 Description", .icon = "test", .icon_locked = "test_locked" },
    .{ .id = "test_achievement_2", .name = "Achievement 2 Name", .description = "Achievement 2 Description", .score_value = 0, .icon = "test", .icon_locked = "test_locked" },
    .{ .id = "test_achievement_3", .name = "Achievement 3 Name", .description = "Achievement 3 Description", .icon = "test", .progress_max = 5 },
    .{ .id = "test_achievement_4", .name = "Achievement 4 Name", .description = "Achievement 4 Description", .is_secret = true, .progress_max = 5 },
    .{ .id = "test_achievement_5", .name = "Achievement 5 Name", .description = "Achievement 5 Description", .is_secret = true, .icon_locked = "test_locked" },
};

const CONFIG: achievements.Config = .{ .game_id = GAME_ID, .achievements = &DEFS };

comptime {
    // Zig compiles only what is referenced. This takes in the wrappers no
    // test calls, such as crossgame.loadImage and the setVolume functions.
    testing.refAllDecls(achievements);
    testing.refAllDecls(achievements.toasts);
    testing.refAllDecls(achievements.viewer);
    testing.refAllDecls(achievements.crossgame);
    testing.refAllDecls(achievements.GameList);
}

/// A fresh fake API holding the game's pdxinfo.
fn setUp() *playdate.PlaydateAPI {
    const pd = freshApi();
    fake_fs_put_str("bundle:pdxinfo", PDXINFO);
    return pd;
}

/// A fresh fake API with an empty file system. It first drops whatever state
/// a failed test left in the library, while the fake allocator still knows
/// its blocks, so that one failure does not cascade into the next tests.
fn freshApi() *playdate.PlaydateAPI {
    resetLibrary();
    return fake_pd_create();
}

/// The teardown of the C suites (c/tests/test_toasts.c, test_viewer.c): the
/// UI modules first, then their asset cache, then the core.
fn resetLibrary() void {
    pda__toasts_reset();
    pda__viewer_reset();
    pda_ui_clear_cache(fake_pd_get());
    pda__reset_for_tests();
}

fn tearDown() !void {
    resetLibrary();
    testing.expectEqual(0, fake_alloc_live()) catch |err| {
        std.debug.print("{d} blocks leaked\n", .{fake_alloc_live()});
        return err;
    };
    testing.expectEqual(0, fake_bitmaps_live()) catch |err| {
        std.debug.print("{d} bitmaps leaked\n", .{fake_bitmaps_live()});
        return err;
    };
    testing.expectEqual(0, fake_players_live()) catch |err| {
        std.debug.print("{d} sample players leaked\n", .{fake_players_live()});
        return err;
    };
}

fn expectNear(expected: f32, actual: f32) !void {
    if (!std.math.approxEqAbs(f32, expected, actual, 1e-5)) {
        std.debug.print("expected {d}, found {d}\n", .{ expected, actual });
        return error.TestExpectedApproxEq;
    }
}

/// The library's resources as the fake API looks them up: any content does,
/// only the paths matter. The viewer needs the fonts to initialize.
fn putAssets() void {
    const files = [_][:0]const u8{
        "check_box.pdi",           "check_box_checked.pdi",          "default_icon.pdi",
        "default_icon_locked.pdi", "check_box_anim-table-15-15.pdi", "mask_anim-table-32-32.pdi",
        "back_button.pdi",         "about_button.pdi",               "about_screen.pdi",
        "Nontendo-Light.pft",      "Nontendo-Bold.pft",              "font-Bitmore.pft",
        "toastSound.pda",          "toastProgressSound.pda",         "launchSound.pda",
        "exitSound.pda",           "sortSound.pda",                  "scrollSound.pda",
    };
    inline for (files) |name| fake_fs_put_str("bundle:achievements/assets/" ++ name, "x");
    fake_fs_put_str("bundle:test.pdi", "x");
    fake_fs_put_str("bundle:test_locked.pdi", "x");
}

test "init exposes game data" {
    const pd = setUp();
    try achievements.init(pd, CONFIG);

    const data = achievements.gameData();
    try testing.expectEqual(5, data.count);
    try testing.expectEqual(5, data.entries()[2].def.progress_max);
    try testing.expectEqualStrings("1.0.0", std.mem.span(data.spec_version.?));
    try tearDown();
}

test "init maps C errors" {
    var pd = setUp();
    try achievements.init(pd, CONFIG);
    try testing.expectError(error.AlreadyInitialized, achievements.init(pd, CONFIG));

    // Neither pdxinfo nor game_id.
    pda__reset_for_tests();
    pd = fake_pd_create();
    try testing.expectError(error.MissingGameId, achievements.init(pd, .{ .achievements = &DEFS }));

    pda__reset_for_tests();
    pd = fake_pd_create();
    const repeated = [_]achievements.Achievement{ DEFS[0], DEFS[1], DEFS[0] };
    try testing.expectError(error.DuplicateId, achievements.init(pd, .{ .game_id = GAME_ID, .achievements = &repeated }));
    try tearDown();
}

test "grant revoke round trip" {
    const pd = setUp();
    try achievements.init(pd, CONFIG);
    fake_set_time(1000);

    try testing.expect(achievements.grant("test_achievement"));
    try testing.expect(!achievements.grant("test_achievement"));
    try testing.expect(achievements.isGranted("test_achievement"));
    try testing.expectEqual(1000, achievements.getInfo("test_achievement").?.granted_at);
    try testing.expect(achievements.revoke("test_achievement"));
    try testing.expect(!achievements.isGranted("test_achievement"));
    try tearDown();
}

test "advanceTo clamps grants and revokes" {
    const pd = setUp();
    try achievements.init(pd, CONFIG);
    // A grant stamps the current time, and a stamp of 0 reads as not granted.
    fake_set_time(500);

    try testing.expect(achievements.advanceTo("test_achievement_3", 7));
    const info = achievements.getInfo("test_achievement_3").?;
    try testing.expectEqual(5, info.progress);
    try testing.expect(info.isGranted());

    try testing.expect(achievements.advance("test_achievement_3", -1));
    try testing.expectEqual(4, info.progress);
    try testing.expect(!info.isGranted());
    try tearDown();
}

test "unknown ids fail softly" {
    const pd = setUp();
    try achievements.init(pd, CONFIG);

    try testing.expect(!achievements.grant("nope"));
    try testing.expect(achievements.getInfo("nope") == null);
    // No progress_max: not incremental.
    try testing.expect(!achievements.advance("test_achievement", 1));
    try tearDown();
}

test "completionPercentage weights scores" {
    const pd = setUp();
    try achievements.init(pd, CONFIG);
    fake_set_time(500);

    // Weights 1, 0 (optional), 1, 1, 1: a total of 4.
    try testing.expect(achievements.grant("test_achievement"));
    try expectNear(0.25, achievements.completionPercentage());
    try testing.expect(achievements.advanceTo("test_achievement_3", 2));
    try expectNear(0.35, achievements.completionPercentage());
    try tearDown();
}

const Recorded = struct {
    count: u32 = 0,
    event: ?achievements.Event = null,
    id: ?[*:0]const u8 = null,
};

fn rec(event: achievements.Event, id: [*:0]const u8, previous_progress: c_int, userdata: ?*anyopaque) callconv(.c) void {
    _ = previous_progress;
    const state: *Recorded = @ptrCast(@alignCast(userdata.?));
    state.count += 1;
    state.event = event;
    // The definitions live as long as the program, and their ids with them.
    state.id = id;
}

test "event callback sees transitions" {
    const pd = setUp();
    try achievements.init(pd, CONFIG);
    fake_set_time(1000);

    var state: Recorded = .{};
    achievements.setEventCallback(rec, &state);
    try testing.expect(achievements.grant("test_achievement"));
    try testing.expectEqual(1, state.count);
    try testing.expectEqual(achievements.Event.grant, state.event.?);
    try testing.expectEqualStrings("test_achievement", std.mem.span(state.id.?));

    const cb = achievements.getEventCallback();
    try testing.expect(cb.f == &rec);
    try testing.expect(cb.userdata == @as(?*anyopaque, &state));
    try tearDown();
}

test "empty achievement list" {
    const pd = setUp();
    try achievements.init(pd, .{ .game_id = GAME_ID, .achievements = &.{} });

    try testing.expectEqual(1.0, achievements.completionPercentage());
    try testing.expectEqual(0, achievements.gameData().entries().len);
    try tearDown();
}

test "crossgame before init fails softly" {
    _ = setUp();

    try testing.expect(crossgame.listGames() == null);
    try testing.expect(crossgame.getData("x") == null);
    try testing.expect(!crossgame.gamePlayed("x"));
    try tearDown();
}

test "crossgame round trip without leaks" {
    const pd = setUp();
    try achievements.init(pd, CONFIG);
    achievements.save();

    try testing.expect(crossgame.gamePlayed(GAME_ID));

    const list = crossgame.listGames().?;
    var listed = false;
    for (list.ids()) |id| {
        if (std.mem.eql(u8, std.mem.span(id), GAME_ID)) listed = true;
    }
    try testing.expect(listed);

    const data = crossgame.getData(GAME_ID).?;
    try testing.expectEqual(5, data.count);

    // Freed before the teardown, which unloads the library they free through.
    list.deinit();
    data.deinit();
    try tearDown();
}

test "getData missing game" {
    const pd = setUp();
    try achievements.init(pd, CONFIG);

    try testing.expect(crossgame.getData("com.example.missing") == null);
    try tearDown();
}

test "toasts and viewer wrappers" {
    const pd = setUp();
    putAssets();
    try achievements.init(pd, CONFIG);

    achievements.toasts.init(.{});
    try testing.expect(!achievements.toasts.toast("nope"));
    try testing.expect(achievements.toasts.toast("test_achievement"));
    try testing.expect(achievements.toasts.isToasting());
    achievements.toasts.abort();

    try testing.expect(achievements.viewer.init(.{}));
    try testing.expect(achievements.viewer.launch(null));
    try testing.expect(achievements.viewer.hasLaunched());
    // Already running.
    try testing.expect(!achievements.viewer.launch(null));
    achievements.viewer.forceExit();
    try tearDown();
}

/// Another game's shared data (c/tests/test_crossgame.c shows the format): two
/// achievements, where the game of CONFIG has five.
const OTHER_ID = "com.other.one";
const OTHER_JSON =
    \\{"specVersion":"1.0.0","gameID":"com.other.one","name":"Other","achievements":[
    \\{"id":"x","name":"X","description":"DX","grantedAt":123},
    \\{"id":"y","name":"Y","description":"DY"}]}
;

/// How many achievements the viewer is showing.
fn viewerCount() c_int {
    var debug: ViewerDebug = undefined;
    pda__viewer_debug(&debug);
    return debug.count;
}

/// Closes the viewer and runs its exit animation out.
fn closeViewer() !void {
    achievements.viewer.forceExit();
    var frames: u32 = 0;
    while (achievements.viewer.update()) : (frames += 1) {
        if (frames > 100) return error.ViewerDidNotExit;
    }
    try testing.expect(!achievements.viewer.hasLaunched());
}

/// What a game does to show another game's achievements: get its data, show
/// it, and free it once the viewer has closed, which has forgotten it by then.
fn showForeignGame() !void {
    const foreign = crossgame.getData(OTHER_ID).?;
    try testing.expect(achievements.viewer.launch(.{ .game_data = foreign }));
    try testing.expectEqual(2, viewerCount());
    try closeViewer();
    foreign.deinit();
}

test "viewer launch with null game_data shows the local game after foreign data" {
    const pd = setUp();
    putAssets();
    try achievements.init(pd, CONFIG);
    fake_fs_put_str("/Shared/Achievements/" ++ OTHER_ID ++ "/Achievements.json", OTHER_JSON);

    try showForeignGame();
    try testing.expect(achievements.viewer.launch(.{}));
    try testing.expectEqual(5, viewerCount());
    try closeViewer();
    try tearDown();
}

test "viewer init with null game_data goes back to the local game after foreign data" {
    const pd = setUp();
    putAssets();
    try achievements.init(pd, CONFIG);
    fake_fs_put_str("/Shared/Achievements/" ++ OTHER_ID ++ "/Achievements.json", OTHER_JSON);

    try showForeignGame();
    try testing.expect(achievements.viewer.init(.{}));
    // null keeps the configuration just made.
    try testing.expect(achievements.viewer.launch(null));
    try testing.expectEqual(5, viewerCount());
    try closeViewer();
    try tearDown();
}

/// Another game's data, freed by `freeShown` when the viewer has closed.
var shown: ?*achievements.GameData = null;

fn freeShown(userdata: ?*anyopaque) callconv(.c) void {
    _ = userdata;
    if (shown) |data| data.deinit();
    shown = null;
}

test "viewer forgets foreign data on close, so return_fn can free it" {
    const pd = setUp();
    putAssets();
    try achievements.init(pd, CONFIG);
    fake_fs_put_str("/Shared/Achievements/" ++ OTHER_ID ++ "/Achievements.json", OTHER_JSON);

    shown = crossgame.getData(OTHER_ID).?;
    try testing.expect(achievements.viewer.launch(.{ .game_data = shown, .return_fn = freeShown }));
    try testing.expectEqual(2, viewerCount());
    try closeViewer();
    try testing.expect(shown == null);
    // null keeps the configuration, but the foreign data is already gone.
    try testing.expect(achievements.viewer.launch(null));
    try testing.expectEqual(5, viewerCount());
    try closeViewer();
    try tearDown();
}

test "automatic toasts follow the local game" {
    const pd = setUp();
    putAssets();
    try achievements.init(pd, CONFIG);

    achievements.toasts.init(.{ .toast_on_grant = true });
    try testing.expect(!achievements.toasts.isToasting());
    try testing.expect(achievements.grant("test_achievement"));
    try testing.expect(achievements.toasts.isToasting());
    try tearDown();
}

test "automatic toasts also follow the local game's data given explicitly" {
    const pd = setUp();
    putAssets();
    try achievements.init(pd, CONFIG);

    achievements.toasts.init(.{ .toast_on_grant = true, .game_data = achievements.gameData() });
    try testing.expect(achievements.grant("test_achievement"));
    try testing.expect(achievements.toasts.isToasting());
    try tearDown();
}

test "toasts.init without game_data drops foreign data and its toasts" {
    const pd = setUp();
    putAssets();
    try achievements.init(pd, CONFIG);
    fake_fs_put_str("/Shared/Achievements/" ++ OTHER_ID ++ "/Achievements.json", OTHER_JSON);

    const foreign = crossgame.getData(OTHER_ID).?;
    achievements.toasts.init(.{ .toast_on_grant = true, .game_data = foreign });
    // No automatic toasts for another game's data.
    try testing.expect(achievements.grant("test_achievement"));
    try testing.expect(!achievements.toasts.isToasting());
    try testing.expect(achievements.toasts.toast("x"));
    try testing.expect(achievements.toasts.isToasting());

    // Back to the local game: the pending toast goes, so the data can too.
    achievements.toasts.init(.{});
    try testing.expect(!achievements.toasts.isToasting());
    foreign.deinit();
    try testing.expect(!achievements.toasts.toast("x"));
    try testing.expect(achievements.grant("test_achievement_2"));
    try testing.expect(achievements.toasts.isToasting());
    try tearDown();
}
