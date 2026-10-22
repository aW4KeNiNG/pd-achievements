//! Hand-written mirror of c/src/pd_achievements.h: the same structs with the
//! same field names and order, the enums, and the 30 functions under their C
//! names. No logic beyond a few accessors on the structs the Zig layer exposes.

const playdate = @import("playdate");

/// Pass as `score_value` to declare an optional achievement (scoreValue 0 in
/// the schema).
pub const PDA_SCORE_OPTIONAL: c_int = -1;

pub const pda_result_t = enum(c_int) { ok, already_initialized, missing_game_id, invalid_field, duplicate_id, out_of_memory };
pub const pda_event_t = enum(c_int) { grant, revoke, advance };
pub const pda_color_t = enum(c_int) { black, white, none };
pub const pda_sort_t = enum(c_int) { default, recent, progress, name };
pub const pda_summary_t = enum(c_int) { count, percent, score, none };

pub const pda_event_fn = *const fn (event: pda_event_t, id: [*:0]const u8, previous_progress: c_int, userdata: ?*anyopaque) callconv(.c) void;

pub const pda_achievement_def_t = extern struct {
    id: ?[*:0]const u8,
    name: ?[*:0]const u8,
    description: ?[*:0]const u8,
    description_locked: ?[*:0]const u8,
    icon: ?[*:0]const u8,
    icon_locked: ?[*:0]const u8,
    is_secret: bool,
    progress_max: c_int,
    progress_is_percentage: bool,
    score_value: c_int,
};

pub const pda_config_t = extern struct {
    game_id: ?[*:0]const u8,
    name: ?[*:0]const u8,
    author: ?[*:0]const u8,
    description: ?[*:0]const u8,
    version: ?[*:0]const u8,
    icon_path: ?[*:0]const u8,
    card_path: ?[*:0]const u8,
    achievements: ?[*]const pda_achievement_def_t,
    achievement_count: c_int,
    save_on_grant_or_revoke: bool,
    quiet: bool,
};

pub const pda_achievement_t = extern struct {
    def: pda_achievement_def_t,
    granted_at: u32,
    progress: c_int,

    pub fn isGranted(self: *const pda_achievement_t) bool {
        return self.granted_at != 0;
    }
};

pub const pda_game_data_t = extern struct {
    game_id: ?[*:0]const u8,
    name: ?[*:0]const u8,
    author: ?[*:0]const u8,
    description: ?[*:0]const u8,
    version: ?[*:0]const u8,
    spec_version: ?[*:0]const u8,
    icon_path: ?[*:0]const u8,
    card_path: ?[*:0]const u8,
    achievements: ?[*]pda_achievement_t,
    count: c_int,
    completion_percentage: f32,

    /// The achievements as a slice; empty when there are none.
    pub fn entries(self: *const pda_game_data_t) []const pda_achievement_t {
        const p = self.achievements orelse return &.{};
        if (self.count <= 0) return &.{};
        return p[0..@intCast(self.count)];
    }

    /// Frees data returned by `pda_crossgame_get_data`, and only that.
    pub fn deinit(self: *pda_game_data_t) void {
        pda_crossgame_free_data(self);
    }
};

pub const pda_toasts_config_t = extern struct {
    asset_path: ?[*:0]const u8,
    toast_on_grant: bool,
    toast_on_advance: bool,
    toast_on_advance_fraction: f32,
    num_description_lines: c_int,
    toast_from_top: bool,
    mini_mode: bool,
    invert: bool,
    sound_volume: f32,
    game_data: ?*const pda_game_data_t,
    shadow_color: pda_color_t,
    assume_granted: bool,
    no_unlock_animation: bool,
};

pub const pda_viewer_config_t = extern struct {
    asset_path: ?[*:0]const u8,
    num_description_lines: c_int,
    fade_color: pda_color_t,
    disable_about_screen: bool,
    invert_cards: bool,
    sound_volume: f32,
    sort_order: pda_sort_t,
    summary_mode: pda_summary_t,
    disable_background: bool,
    game_data: ?*const pda_game_data_t,
    update_fn: ?*const fn (fade: f32, userdata: ?*anyopaque) callconv(.c) void,
    return_fn: ?*const fn (userdata: ?*anyopaque) callconv(.c) void,
    userdata: ?*anyopaque,
};

// ---- core ----
pub extern fn pda_init(pd: *playdate.PlaydateAPI, config: ?*const pda_config_t) pda_result_t;
pub extern fn pda_get_info(id: ?[*:0]const u8) ?*const pda_achievement_t;
pub extern fn pda_is_granted(id: ?[*:0]const u8) bool;
pub extern fn pda_grant(id: ?[*:0]const u8) bool;
pub extern fn pda_revoke(id: ?[*:0]const u8) bool;
pub extern fn pda_advance_to(id: ?[*:0]const u8, value: c_int) bool;
pub extern fn pda_advance(id: ?[*:0]const u8, delta: c_int) bool;
pub extern fn pda_completion_percentage() f32;
pub extern fn pda_save() void;
pub extern fn pda_game_data() ?*const pda_game_data_t;
pub extern fn pda_set_event_callback(f: ?pda_event_fn, userdata: ?*anyopaque) void;
pub extern fn pda_get_event_callback(f: *?pda_event_fn, userdata: *?*anyopaque) void;

// ---- crossgame ----
pub extern fn pda_crossgame_game_played(game_id: ?[*:0]const u8) bool;
pub extern fn pda_crossgame_list_games(out_ids: *?[*][*:0]u8) c_int;
pub extern fn pda_crossgame_free_list(ids: ?[*][*:0]u8, count: c_int) void;
pub extern fn pda_crossgame_get_data(game_id: ?[*:0]const u8) ?*pda_game_data_t;
pub extern fn pda_crossgame_free_data(data: ?*pda_game_data_t) void;
pub extern fn pda_crossgame_load_image(game_id: ?[*:0]const u8, path: ?[*:0]const u8) ?*playdate.Bitmap;

// ---- toasts ----
pub extern fn pda_toasts_init(config: ?*const pda_toasts_config_t) void;
pub extern fn pda_toasts_toast(id: ?[*:0]const u8) bool;
pub extern fn pda_toasts_is_toasting() bool;
pub extern fn pda_toasts_abort() void;
pub extern fn pda_toasts_update() void;
pub extern fn pda_toasts_set_volume(v: f32) void;

// ---- viewer ----
pub extern fn pda_viewer_init(config: ?*const pda_viewer_config_t) bool;
pub extern fn pda_viewer_launch(config: ?*const pda_viewer_config_t) bool;
pub extern fn pda_viewer_update() bool;
pub extern fn pda_viewer_force_exit() void;
pub extern fn pda_viewer_has_launched() bool;
pub extern fn pda_viewer_set_volume(v: f32) void;
