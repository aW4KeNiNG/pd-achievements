//! Test game for the pd_achievements package: a port of c/test_game/src/main.c
//! to Zig, option for option, so the three test games (Lua, C and Zig) can be
//! compared side by side in the Simulator.

const std = @import("std");
const playdate = @import("playdate");
const achievements = @import("achievements");

pub const panic = playdate.panic.handlers;

/// A test hook of the C library (c/src/pda_internal.h): drops the toasts' state
/// so they can be configured again, here to switch styles at runtime.
extern fn pda__toasts_reset() void;

var pd: *playdate.PlaydateAPI = undefined;
var cursor: c_int = 0;

/// Same data as c/test_game/src/main.c. The game's metadata comes from pdxinfo.
const defs = [_]achievements.Achievement{
    .{ .id = "test_achievement", .name = "Achievement 1 Name", .description = "Achievement 1 Description", .icon = "test", .icon_locked = "test_locked" },
    .{ .id = "test_achievement_2", .name = "Achievement 2 Name", .description = "Achievement 2 Description", .score_value = 0, .icon = "test", .icon_locked = "test_locked" },
    .{ .id = "test_achievement_3", .name = "Achievement 3 Name", .description = "Achievement 3 Description", .icon = "test", .progress_max = 5 },
    .{ .id = "test_achievement_4", .name = "Achievement 4 Name", .description = "Achievement 4 Description", .is_secret = true, .progress_max = 5 },
    .{ .id = "test_achievement_5", .name = "Achievement 5 Name", .description = "Achievement 5 Description", .is_secret = true, .icon_locked = "test_locked" },
};

fn toggle(id: [:0]const u8) void {
    if (achievements.isGranted(id)) {
        pd.system.logToConsole("revoking %s", id.ptr);
        _ = achievements.revoke(id);
    } else {
        pd.system.logToConsole("granting %s", id.ptr);
        _ = achievements.grant(id);
    }
}
fn toggle1() void {
    toggle("test_achievement");
}
fn toggle2() void {
    toggle("test_achievement_2");
}
fn progress3Minus() void {
    _ = achievements.advance("test_achievement_3", -1);
}
fn progress3Plus() void {
    _ = achievements.advance("test_achievement_3", 1);
}
fn progress4Minus() void {
    _ = achievements.advance("test_achievement_4", -1);
}
fn progress4Plus() void {
    _ = achievements.advance("test_achievement_4", 1);
}
fn toggle5() void {
    toggle("test_achievement_5");
}
fn grantInvalid() void {
    _ = achievements.grant("invalid");
}
fn revokeInvalid() void {
    _ = achievements.revoke("invalid");
}
fn saveExport() void {
    pd.system.logToConsole("saving/exporting");
    achievements.save();
}

// ---- random games under /Shared, to test the viewer ----

/// Mirrors test_game/generate_data.lua. The same generator and seed as the C
/// game, so both generate the same games.
var rng_state: u32 = 12345;

fn rnd(lo: i32, hi: i32) i32 {
    rng_state = rng_state *% 1103515245 +% 12345;
    return lo + @as(i32, @intCast((rng_state >> 16) % @as(u32, @intCast(hi - lo + 1))));
}

/// Formats into `buf`, with a terminating zero. Every buffer here is sized for
/// the longest string its format can make.
fn fmtZ(buf: []u8, comptime fmt: []const u8, args: anytype) [:0]const u8 {
    return std.mem.printSentinel(buf, fmt, args, 0) catch @panic("buffer too small");
}

fn writeToFile(userdata: ?*anyopaque, str: [*c]const u8, len: c_int) callconv(.c) void {
    const file: *playdate.SDFile = @ptrCast(userdata.?);
    _ = pd.file.write(file, str, @intCast(len));
}

fn addKey(e: *playdate.JSONEncoder, key: []const u8) void {
    e.addTableMember(e, key.ptr, @intCast(key.len));
}
fn addString(e: *playdate.JSONEncoder, key: []const u8, value: []const u8) void {
    addKey(e, key);
    e.writeString(e, value.ptr, @intCast(value.len));
}
fn addInt(e: *playdate.JSONEncoder, key: []const u8, value: i32) void {
    addKey(e, key);
    e.writeInt(e, value);
}

fn generate() void {
    for (1..11) |g| {
        var id_buf: [64]u8 = undefined;
        const id = fmtZ(&id_buf, "com.example.achievementtest_generated_{d}", .{g});
        var dir_buf: [128]u8 = undefined;
        const dir = fmtZ(&dir_buf, "/Shared/Achievements/{s}", .{id});
        _ = pd.file.mkdir(dir.ptr);
        var path_buf: [160]u8 = undefined;
        const path = fmtZ(&path_buf, "{s}/Achievements.json", .{dir});
        const f = pd.file.open(path.ptr, .{ .write = true }) orelse continue;

        var e: playdate.JSONEncoder = undefined;
        pd.json.initEncoder(&e, writeToFile, f, 1);
        var name_buf: [64]u8 = undefined;
        const name = fmtZ(&name_buf, "Generated Example {d}", .{g});
        var desc_buf: [128]u8 = undefined;
        const desc = fmtZ(&desc_buf, "Auto-generated random game data for achievement viewer testing. (#{d})", .{g});
        e.startTable(&e);
        addString(&e, "specVersion", "1.0.0");
        addString(&e, "gameID", id);
        addString(&e, "name", name);
        addString(&e, "author", "Procedural Generation");
        addString(&e, "description", desc);
        addString(&e, "version", "0.0.0");
        addKey(&e, "achievements");
        e.startArray(&e);
        const n: usize = @intCast(rnd(10, 20));
        for (1..n + 1) |i| {
            var aid_buf: [64]u8 = undefined;
            const aid = fmtZ(&aid_buf, "generated_achievement_{d}", .{i});
            var an_buf: [64]u8 = undefined;
            const an = fmtZ(&an_buf, "Generated Achievement {d}", .{i});
            e.addArrayMember(&e);
            e.startTable(&e);
            addString(&e, "id", aid);
            addString(&e, "name", an);
            addString(&e, "description", "Auto-generated random achievement for achievement viewer testing.");
            const score = rnd(0, 3);
            if (score != 1) addInt(&e, "scoreValue", score);
            if (rnd(0, 1) != 0) {
                addKey(&e, "isSecret");
                e.writeTrue(&e);
            }
            const now: i32 = @bitCast(pd.system.getSecondsSinceEpoch(null));
            if (rnd(0, 1) != 0) {
                const max = rnd(5, 20);
                addInt(&e, "progressMax", max);
                const p = rnd(0, max);
                if (p != 0) addInt(&e, "progress", p);
                if (p == max) addInt(&e, "grantedAt", now - rnd(0, 86400));
            } else if (rnd(0, 1) != 0) {
                addInt(&e, "grantedAt", now - rnd(0, 86400));
            }
            e.endTable(&e);
        }
        e.endArray(&e);
        e.endTable(&e);
        _ = pd.file.close(f);
    }
    pd.system.logToConsole("generated 10 games");
}

// ---- toasts and viewer ----

fn toastsSetup(mini: bool) void {
    pda__toasts_reset();
    achievements.toasts.init(.{
        .toast_on_grant = true,
        .toast_on_advance = true,
        .toast_on_advance_fraction = 0.5,
        .num_description_lines = 1,
        .mini_mode = mini,
    });
}
fn regularToasts() void {
    toastsSetup(false);
}
fn miniToasts() void {
    toastsSetup(true);
}

/// Another game's data, loaded by "launch viewer test1" and freed when the
/// viewer closes.
var foreign: ?*achievements.GameData = null;

fn viewerReturned(userdata: ?*anyopaque) callconv(.c) void {
    _ = userdata;
    pd.system.logToConsole("viewer closed");
    if (foreign) |data| {
        data.deinit();
        foreign = null;
    }
}

fn launchViewer() void {
    _ = achievements.viewer.launch(.{ .num_description_lines = 1, .return_fn = viewerReturned });
}

fn launchViewerTest1() void {
    foreign = achievements.crossgame.getData("com.example.achievementtest_generated_1");
    const data = foreign orelse {
        pd.system.logToConsole("generate random data first");
        return;
    };
    if (!achievements.viewer.launch(.{ .num_description_lines = 1, .game_data = data, .return_fn = viewerReturned })) {
        data.deinit();
        foreign = null;
    }
}

// ---- menu ----

const Option = struct { label: [:0]const u8, run: *const fn () void };

const options = [_]Option{
    .{ .label = "GENERATE RANDOM DATA", .run = generate },
    .{ .label = "LAUNCH VIEWER", .run = launchViewer },
    .{ .label = "launch viewer test1", .run = launchViewerTest1 },
    .{ .label = "set to regular toasts", .run = regularToasts },
    .{ .label = "set to mini toasts", .run = miniToasts },
    .{ .label = "grant/revoke 1", .run = toggle1 },
    .{ .label = "grant/revoke 2", .run = toggle2 },
    .{ .label = "achievement 3 progress -1", .run = progress3Minus },
    .{ .label = "achievement 3 progress +1", .run = progress3Plus },
    .{ .label = "achievement 4 progress -1", .run = progress4Minus },
    .{ .label = "achievement 4 progress +1", .run = progress4Plus },
    .{ .label = "grant/revoke 5", .run = toggle5 },
    .{ .label = "grant invalid", .run = grantInvalid },
    .{ .label = "revoke invalid", .run = revokeInvalid },
    .{ .label = "save/export data", .run = saveExport },
};
const option_count: c_int = options.len;

fn onEvent(event: achievements.Event, id: [*:0]const u8, previous_progress: c_int, userdata: ?*anyopaque) callconv(.c) void {
    _ = userdata;
    pd.system.logToConsole("event %d for %s (previous progress %d)", @backingInt(event), id, previous_progress);
}

fn drawText(s: [:0]const u8, x: c_int, y: c_int) void {
    _ = pd.graphics.drawText(s.ptr, s.len, .ASCII, x, y);
}

// Same look as the Lua test game: black screen, white text in a 20 px grid
// scrolled to keep the selection visible, a filled circle marking the row.
const row_h: c_int = 20;
const grid_x: c_int = 10;
const grid_y: c_int = 10;
const grid_w: c_int = 390;
const grid_h: c_int = 230;

const black: playdate.Color = @backingInt(playdate.SolidColor.Black);
const white: playdate.Color = @backingInt(playdate.SolidColor.White);

var scroll: c_int = 0;

fn update(userdata: ?*anyopaque) callconv(.c) c_int {
    _ = userdata;
    if (achievements.viewer.hasLaunched()) {
        _ = achievements.viewer.update();
        return 1;
    }
    var pushed: playdate.Buttons = .{};
    pd.system.getButtonState(null, &pushed, null);
    if (pushed.down) cursor = @mod(cursor + 1, option_count);
    if (pushed.up) cursor = @mod(cursor + option_count - 1, option_count);
    if (pushed.a) options[@intCast(cursor)].run();

    var max_scroll = option_count * row_h - grid_h;
    if (max_scroll < 0) max_scroll = 0;
    if (cursor * row_h < scroll) scroll = cursor * row_h;
    if ((cursor + 1) * row_h > scroll + grid_h) scroll = (cursor + 1) * row_h - grid_h;
    if (scroll > max_scroll) scroll = max_scroll;
    if (scroll < 0) scroll = 0;

    pd.graphics.clear(black);
    pd.graphics.setClipRect(grid_x, grid_y, grid_w, grid_h);
    pd.graphics.setDrawMode(.FillWhite);
    for (options, 0..) |option, index| {
        const i: c_int = @intCast(index);
        const y = grid_y + i * row_h - scroll;
        if (y + row_h <= grid_y or y >= grid_y + grid_h) continue;
        if (i == cursor) pd.graphics.fillEllipse(grid_x, y + @divTrunc(row_h, 2) - 3, 6, 6, 0.0, 360.0, white);
        drawText(option.label, grid_x + 10, y);
    }
    pd.graphics.setDrawMode(.Copy);
    pd.graphics.clearClipRect();
    achievements.toasts.update();
    pd.system.drawFPS(0, 0);
    return 1;
}

pub export fn eventHandler(api: *playdate.PlaydateAPI, event: playdate.SystemEvent, arg: u32) callconv(.c) c_int {
    _ = arg;
    if (event == .Init) {
        playdate.panic.init(api);
        pd = api;
        achievements.init(pd, .{ .achievements = &defs }) catch |err| {
            pd.system.logToConsole("pda_init failed: %s", @errorName(err).ptr);
        };
        achievements.setEventCallback(onEvent, null);
        toastsSetup(false);
        pd.system.setUpdateCallback(update, null);
    }
    return 0;
}
