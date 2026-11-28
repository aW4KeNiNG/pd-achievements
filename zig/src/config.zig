//! Configuration types with real defaults, and their translation to the C
//! structs in ffi.zig.

const std = @import("std");
const ffi = @import("ffi.zig");

pub const Achievement = struct {
    id: [:0]const u8,
    name: [:0]const u8,
    description: [:0]const u8,
    description_locked: ?[:0]const u8 = null,
    icon: ?[:0]const u8 = null,
    icon_locked: ?[:0]const u8 = null,
    is_secret: bool = false,
    progress_max: u31 = 0,
    progress_is_percentage: bool = false,
    /// 0 = optional.
    score_value: u31 = 1,

    pub fn toC(self: Achievement) ffi.pda_achievement_def_t {
        return .{
            .id = self.id.ptr,
            .name = self.name.ptr,
            .description = self.description.ptr,
            .description_locked = cString(self.description_locked),
            .icon = cString(self.icon),
            .icon_locked = cString(self.icon_locked),
            .is_secret = self.is_secret,
            .progress_max = self.progress_max,
            .progress_is_percentage = self.progress_is_percentage,
            // In C, 0 means the default score (1) and PDA_SCORE_OPTIONAL an
            // explicit 0.
            .score_value = switch (self.score_value) {
                1 => 0,
                0 => ffi.PDA_SCORE_OPTIONAL,
                else => |v| v,
            },
        };
    }
};

pub const Config = struct {
    /// null -> bundleID from pdxinfo.
    game_id: ?[:0]const u8 = null,
    name: ?[:0]const u8 = null,
    author: ?[:0]const u8 = null,
    description: ?[:0]const u8 = null,
    version: ?[:0]const u8 = null,
    icon_path: ?[:0]const u8 = null,
    card_path: ?[:0]const u8 = null,
    achievements: []const Achievement,
    save_on_grant_or_revoke: bool = false,
    quiet: bool = false,

    /// The C library keeps pointers to the definitions and their strings, so
    /// the definitions go into a comptime array, which lives as long as the
    /// program, as do the comptime strings.
    pub fn toC(comptime self: Config) ffi.pda_config_t {
        const defs = comptime defs: {
            var array: [self.achievements.len]ffi.pda_achievement_def_t = undefined;
            for (self.achievements, &array) |a, *d| d.* = a.toC();
            break :defs array;
        };
        return .{
            .game_id = cString(self.game_id),
            .name = cString(self.name),
            .author = cString(self.author),
            .description = cString(self.description),
            .version = cString(self.version),
            .icon_path = cString(self.icon_path),
            .card_path = cString(self.card_path),
            .achievements = &defs,
            .achievement_count = defs.len,
            .save_on_grant_or_revoke = self.save_on_grant_or_revoke,
            .quiet = self.quiet,
        };
    }
};

pub const Color = ffi.pda_color_t;
pub const Sort = ffi.pda_sort_t;
pub const Summary = ffi.pda_summary_t;
pub const GameData = ffi.pda_game_data_t;

pub const ToastsConfig = struct {
    /// null -> "achievements/assets".
    asset_path: ?[:0]const u8 = null,
    toast_on_grant: bool = false,
    toast_on_advance: bool = false,
    /// 0 = every advance; (0, 1] = only when crossing multiples of that
    /// fraction.
    toast_on_advance_fraction: f32 = 0,
    /// 0 = no description.
    num_description_lines: u8 = 2,
    toast_from_top: bool = false,
    mini_mode: bool = false,
    invert: bool = false,
    /// 0 = silent.
    sound_volume: f32 = 1.0,
    /// null -> the local game. Keep other data alive until a later
    /// `toasts.init` replaces it; automatic toasts only appear for the local
    /// game's data.
    game_data: ?*const GameData = null,
    shadow_color: Color = .black,
    assume_granted: bool = false,
    unlock_animation: bool = true,

    pub fn toC(self: ToastsConfig) ffi.pda_toasts_config_t {
        return .{
            .asset_path = cString(self.asset_path),
            .toast_on_grant = self.toast_on_grant,
            .toast_on_advance = self.toast_on_advance,
            .toast_on_advance_fraction = self.toast_on_advance_fraction,
            .num_description_lines = descriptionLines(self.num_description_lines),
            .toast_from_top = self.toast_from_top,
            .mini_mode = self.mini_mode,
            .invert = self.invert,
            .sound_volume = volume(self.sound_volume),
            .game_data = self.game_data,
            .shadow_color = self.shadow_color,
            .assume_granted = self.assume_granted,
            .no_unlock_animation = !self.unlock_animation,
        };
    }
};

pub const ViewerConfig = struct {
    /// null -> "achievements/assets".
    asset_path: ?[:0]const u8 = null,
    /// 0 = no description.
    num_description_lines: u8 = 2,
    /// `.none` = no fade.
    fade_color: Color = .black,
    about_screen: bool = true,
    invert_cards: bool = false,
    /// 0 = silent.
    sound_volume: f32 = 1.0,
    sort_order: Sort = .default,
    summary_mode: Summary = .count,
    background: bool = true,
    /// null -> the local game. Forgotten when the viewer closes.
    game_data: ?*const GameData = null,
    /// Called every frame before drawing; `fade` goes from 0 to 1.
    update_fn: ?*const fn (fade: f32, userdata: ?*anyopaque) callconv(.c) void = null,
    /// Called when the viewer has closed.
    return_fn: ?*const fn (userdata: ?*anyopaque) callconv(.c) void = null,
    userdata: ?*anyopaque = null,

    pub fn toC(self: ViewerConfig) ffi.pda_viewer_config_t {
        return .{
            .asset_path = cString(self.asset_path),
            .num_description_lines = descriptionLines(self.num_description_lines),
            .fade_color = self.fade_color,
            .disable_about_screen = !self.about_screen,
            .invert_cards = self.invert_cards,
            .sound_volume = volume(self.sound_volume),
            .sort_order = self.sort_order,
            .summary_mode = self.summary_mode,
            .disable_background = !self.background,
            .game_data = self.game_data,
            .update_fn = self.update_fn,
            .return_fn = self.return_fn,
            .userdata = self.userdata,
        };
    }
};

fn cString(s: ?[:0]const u8) ?[*:0]const u8 {
    return if (s) |v| v.ptr else null;
}

/// In C, 0 lines means the default (2) and -1 none.
fn descriptionLines(lines: u8) c_int {
    return if (lines == 0) -1 else lines;
}

/// In C, 0 volume means the default (1.0) and -1 silent.
fn volume(v: f32) f32 {
    return if (v == 0) -1 else v;
}

// ---------------------------------------------------------------------------

const testing = std.testing;

fn noopUpdate(fade: f32, userdata: ?*anyopaque) callconv(.c) void {
    _ = fade;
    _ = userdata;
}

fn noopReturn(userdata: ?*anyopaque) callconv(.c) void {
    _ = userdata;
}

fn scoreOf(score_value: u31) c_int {
    const a: Achievement = .{ .id = "a", .name = "A", .description = "d", .score_value = score_value };
    return a.toC().score_value;
}

test "Achievement.toC maps defaults and optionals" {
    const a: Achievement = .{ .id = "id", .name = "name", .description = "desc" };
    const c = a.toC();

    try testing.expectEqualStrings("id", std.mem.span(c.id.?));
    try testing.expectEqualStrings("name", std.mem.span(c.name.?));
    try testing.expectEqualStrings("desc", std.mem.span(c.description.?));
    try testing.expect(c.description_locked == null);
    try testing.expect(c.icon == null);
    try testing.expect(c.icon_locked == null);
    try testing.expect(!c.is_secret);
    try testing.expectEqual(0, c.progress_max);
    try testing.expect(!c.progress_is_percentage);
    try testing.expectEqual(0, c.score_value);

    // Set optionals come through, and the plain fields are not swapped.
    const full: Achievement = .{
        .id = "id",
        .name = "name",
        .description = "desc",
        .description_locked = "locked desc",
        .icon = "icon",
        .icon_locked = "icon locked",
        .is_secret = true,
        .progress_max = 7,
        .progress_is_percentage = true,
    };
    const f = full.toC();
    try testing.expectEqualStrings("locked desc", std.mem.span(f.description_locked.?));
    try testing.expectEqualStrings("icon", std.mem.span(f.icon.?));
    try testing.expectEqualStrings("icon locked", std.mem.span(f.icon_locked.?));
    try testing.expect(f.is_secret);
    try testing.expectEqual(7, f.progress_max);
    try testing.expect(f.progress_is_percentage);
}

test "Achievement.toC maps score_value" {
    try testing.expectEqual(0, scoreOf(1));
    try testing.expectEqual(ffi.PDA_SCORE_OPTIONAL, scoreOf(0));
    try testing.expectEqual(5, scoreOf(5));
}

test "Config.toC builds a static definition array" {
    const achievements = [_]Achievement{
        .{ .id = "a", .name = "A", .description = "first" },
        .{ .id = "b", .name = "B", .description = "second" },
        .{ .id = "c", .name = "C", .description = "third" },
    };

    const unset = comptime (Config{ .achievements = &achievements }).toC();
    try testing.expectEqual(3, unset.achievement_count);
    try testing.expectEqualStrings("a", std.mem.span(unset.achievements.?[0].id.?));
    try testing.expectEqualStrings("b", std.mem.span(unset.achievements.?[1].id.?));
    try testing.expectEqualStrings("c", std.mem.span(unset.achievements.?[2].id.?));
    try testing.expect(unset.game_id == null);
    try testing.expect(!unset.quiet);
    try testing.expect(!unset.save_on_grant_or_revoke);

    const set = comptime (Config{
        .game_id = "g",
        .achievements = &achievements,
        .quiet = true,
        .save_on_grant_or_revoke = true,
    }).toC();
    try testing.expectEqualStrings("g", std.mem.span(set.game_id.?));
    try testing.expect(set.quiet);
    try testing.expect(set.save_on_grant_or_revoke);
}

test "ToastsConfig.toC resolves defaults" {
    const cfg: ToastsConfig = .{};
    const c = cfg.toC();

    try testing.expectEqual(2, c.num_description_lines);
    try testing.expectEqual(1.0, c.sound_volume);
    try testing.expect(!c.no_unlock_animation);
    try testing.expectEqual(Color.black, c.shadow_color);
    try testing.expect(c.asset_path == null);
    try testing.expect(c.game_data == null);
    try testing.expect(!c.toast_on_grant);
    try testing.expect(!c.toast_on_advance);
    try testing.expectEqual(0.0, c.toast_on_advance_fraction);
    try testing.expect(!c.toast_from_top);
    try testing.expect(!c.mini_mode);
    try testing.expect(!c.invert);
    try testing.expect(!c.assume_granted);
}

test "ToastsConfig.toC maps zero sentinels" {
    const cfg: ToastsConfig = .{ .num_description_lines = 0, .sound_volume = 0, .unlock_animation = false };
    const c = cfg.toC();

    try testing.expectEqual(-1, c.num_description_lines);
    try testing.expectEqual(-1.0, c.sound_volume);
    try testing.expect(c.no_unlock_animation);

    // Any other value goes through unchanged.
    const other: ToastsConfig = .{ .num_description_lines = 3, .sound_volume = 0.5 };
    const o = other.toC();
    try testing.expectEqual(3, o.num_description_lines);
    try testing.expectEqual(0.5, o.sound_volume);
    try testing.expect(!o.no_unlock_animation);
}

test "ToastsConfig.toC passes the plain fields through" {
    const data = std.mem.zeroes(GameData);
    const cfg: ToastsConfig = .{
        .asset_path = "assets",
        .toast_on_advance_fraction = 0.25,
        .game_data = &data,
        .shadow_color = .white,
    };
    const c = cfg.toC();

    try testing.expectEqualStrings("assets", std.mem.span(c.asset_path.?));
    try testing.expectEqual(0.25, c.toast_on_advance_fraction);
    try testing.expect(c.game_data == &data);
    try testing.expectEqual(Color.white, c.shadow_color);

    // Each flag lands in the C field of the same name and in no other.
    const flags = .{ "toast_on_grant", "toast_on_advance", "toast_from_top", "mini_mode", "invert", "assume_granted" };
    inline for (flags) |set| {
        var one: ToastsConfig = .{};
        @field(one, set) = true;
        const o = one.toC();
        inline for (flags) |name| {
            testing.expectEqual(comptime std.mem.eql(u8, name, set), @field(o, name)) catch |err| {
                std.debug.print("setting '{s}' gave the wrong value for '{s}'\n", .{ set, name });
                return err;
            };
        }
    }
}

test "ViewerConfig.toC resolves defaults" {
    const cfg: ViewerConfig = .{};
    const c = cfg.toC();

    try testing.expectEqual(2, c.num_description_lines);
    try testing.expectEqual(1.0, c.sound_volume);
    try testing.expect(!c.disable_about_screen);
    try testing.expect(!c.disable_background);
    try testing.expectEqual(Sort.default, c.sort_order);
    try testing.expectEqual(Summary.count, c.summary_mode);
    try testing.expectEqual(Color.black, c.fade_color);
    try testing.expect(c.asset_path == null);
    try testing.expect(c.game_data == null);
    try testing.expect(!c.invert_cards);
    try testing.expect(c.update_fn == null);
    try testing.expect(c.return_fn == null);
    try testing.expect(c.userdata == null);
}

test "ViewerConfig.toC maps sentinels and inversions" {
    var marker: u8 = 0;
    const cfg: ViewerConfig = .{
        .about_screen = false,
        .background = false,
        .num_description_lines = 0,
        .sound_volume = 0,
        .userdata = &marker,
        .return_fn = &noopReturn,
    };
    const c = cfg.toC();

    try testing.expect(c.disable_about_screen);
    try testing.expect(c.disable_background);
    try testing.expectEqual(-1, c.num_description_lines);
    try testing.expectEqual(-1.0, c.sound_volume);
    try testing.expect(c.userdata == @as(?*anyopaque, &marker));
    try testing.expect(c.return_fn == &noopReturn);

    // Any other value goes through unchanged.
    const other: ViewerConfig = .{ .num_description_lines = 4, .sound_volume = 0.5 };
    const o = other.toC();
    try testing.expectEqual(4, o.num_description_lines);
    try testing.expectEqual(0.5, o.sound_volume);
    try testing.expect(!o.disable_about_screen);
    try testing.expect(!o.disable_background);

    // Each inversion lands in its own field.
    const no_about: ViewerConfig = .{ .about_screen = false };
    try testing.expect(no_about.toC().disable_about_screen);
    try testing.expect(!no_about.toC().disable_background);
    const no_background: ViewerConfig = .{ .background = false };
    try testing.expect(!no_background.toC().disable_about_screen);
    try testing.expect(no_background.toC().disable_background);
}

test "ViewerConfig.toC passes the plain fields through" {
    const data = std.mem.zeroes(GameData);
    const cfg: ViewerConfig = .{
        .asset_path = "assets",
        .fade_color = .none,
        .invert_cards = true,
        .sort_order = .name,
        .summary_mode = .score,
        .game_data = &data,
        .update_fn = &noopUpdate,
    };
    const c = cfg.toC();

    try testing.expectEqualStrings("assets", std.mem.span(c.asset_path.?));
    try testing.expectEqual(Color.none, c.fade_color);
    try testing.expect(c.invert_cards);
    try testing.expect(!c.disable_about_screen);
    try testing.expect(!c.disable_background);
    try testing.expectEqual(Sort.name, c.sort_order);
    try testing.expectEqual(Summary.score, c.summary_mode);
    try testing.expect(c.game_data == &data);
    try testing.expect(c.update_fn == &noopUpdate);
}
