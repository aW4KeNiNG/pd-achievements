//! Achievements for Playdate games written with playdate.zig: a thin Zig
//! layer over the pd-achievements C library. `ffi` is the raw C API.

const playdate = @import("playdate");
const config = @import("config.zig");

pub const ffi = @import("ffi.zig");

pub const Achievement = config.Achievement;
pub const Config = config.Config;
pub const Color = config.Color;
pub const Sort = config.Sort;
pub const Summary = config.Summary;

/// An achievement's definition and its state. Strings are the C library's,
/// as it stores them.
pub const Info = ffi.pda_achievement_t;
/// A game's metadata and achievements: the local game's (`gameData`) or
/// another game's (`crossgame.getData`).
pub const GameData = ffi.pda_game_data_t;
pub const Event = ffi.pda_event_t;
/// Receives every grant, revoke and advance, with the progress before it.
pub const EventFn = ffi.pda_event_fn;

pub const EventCallback = struct { f: ?EventFn, userdata: ?*anyopaque };

pub const InitError = error{ AlreadyInitialized, MissingGameId, InvalidField, DuplicateId, OutOfMemory };

comptime {
    // zig/libc is outside this module's root directory, so the shim comes in
    // as a module of its own; importing it is what exports its functions.
    _ = @import("shim");
}

/// Call once, on `.Init`. Fields left null in `cfg` come from pdxinfo.
pub fn init(pd: *playdate.PlaydateAPI, comptime cfg: Config) InitError!void {
    const c = comptime cfg.toC();
    return switch (ffi.pda_init(pd, &c)) {
        .ok => {},
        .already_initialized => error.AlreadyInitialized,
        .missing_game_id => error.MissingGameId,
        .invalid_field => error.InvalidField,
        .duplicate_id => error.DuplicateId,
        .out_of_memory => error.OutOfMemory,
    };
}

/// null if `id` is unknown. The pointer stays valid, and up to date, while
/// the library is initialized.
pub fn getInfo(id: [:0]const u8) ?*const Info {
    return ffi.pda_get_info(id.ptr);
}

pub fn isGranted(id: [:0]const u8) bool {
    return ffi.pda_is_granted(id.ptr);
}

/// False if `id` is unknown or already granted.
pub fn grant(id: [:0]const u8) bool {
    return ffi.pda_grant(id.ptr);
}

/// False if `id` is unknown.
pub fn revoke(id: [:0]const u8) bool {
    return ffi.pda_revoke(id.ptr);
}

/// Sets the progress, clamped to [0, progress_max]. Reaching progress_max
/// grants the achievement and dropping below it revokes it. False if `id` is
/// unknown or has no progress_max.
pub fn advanceTo(id: [:0]const u8, value: i32) bool {
    return ffi.pda_advance_to(id.ptr, value);
}

/// `advanceTo` the current progress plus `delta`.
pub fn advance(id: [:0]const u8, delta: i32) bool {
    return ffi.pda_advance(id.ptr, delta);
}

/// From 0 to 1, weighted by each achievement's score_value and counting
/// partial progress. 1 when there is nothing to score.
pub fn completionPercentage() f32 {
    return ffi.pda_completion_percentage();
}

/// Writes the local save and the shared file other games read.
pub fn save() void {
    ffi.pda_save();
}

/// The local game's data. Only valid after a successful `init`.
pub fn gameData() *const GameData {
    return ffi.pda_game_data().?;
}

/// `f` null removes the callback.
pub fn setEventCallback(f: ?EventFn, userdata: ?*anyopaque) void {
    ffi.pda_set_event_callback(f, userdata);
}

/// The current callback, to chain to it from a new one.
pub fn getEventCallback() EventCallback {
    var cb: EventCallback = .{ .f = null, .userdata = null };
    ffi.pda_get_event_callback(&cb.f, &cb.userdata);
    return cb;
}

/// Pop-ups when achievements are granted or advanced.
pub const toasts = struct {
    pub const Config = config.ToastsConfig;

    /// Needs the core initialized. Configure once: a second call only
    /// changes the fields whose C value is not zero.
    ///
    /// A null `game_data` is passed on as null, not as the local game as the
    /// viewer does: the C library keeps the data of an earlier call, if any,
    /// and it turns the automatic toasts (`toast_on_grant`,
    /// `toast_on_advance`) off for any data given explicitly, the local
    /// game's too. So keep data given here alive for as long as the toasts
    /// are used.
    pub fn init(cfg: toasts.Config) void {
        const c = cfg.toC();
        ffi.pda_toasts_init(&c);
    }

    /// Queues a toast for `id`; false if it is unknown.
    pub fn toast(id: [:0]const u8) bool {
        return ffi.pda_toasts_toast(id.ptr);
    }

    pub fn isToasting() bool {
        return ffi.pda_toasts_is_toasting();
    }

    /// Empties the queue and hurries the current toast out.
    pub fn abort() void {
        ffi.pda_toasts_abort();
    }

    /// Call at the end of every frame, after drawing the game.
    pub fn update() void {
        ffi.pda_toasts_update();
    }

    /// 0 silences.
    pub fn setVolume(v: f32) void {
        ffi.pda_toasts_set_volume(v);
    }
};

/// The achievements screen.
pub const viewer = struct {
    pub const Config = config.ViewerConfig;

    /// Needs the core initialized and the fonts in the asset path. Configure
    /// once: a second call only changes the fields whose C value is not zero.
    pub fn init(cfg: viewer.Config) bool {
        const c = toC(cfg);
        return ffi.pda_viewer_init(&c);
    }

    /// Call after drawing the frame. False if the viewer is already running
    /// or cannot initialize.
    ///
    /// null shows the current configuration as it stands, including another
    /// game's data from an earlier call, which may have been freed since. After
    /// showing another game's data, launch again with your own configuration
    /// (the one you normally use, with `game_data` left null) to show the
    /// local game again.
    pub fn launch(cfg: ?viewer.Config) bool {
        const c = toC(cfg orelse return ffi.pda_viewer_launch(null));
        return ffi.pda_viewer_launch(&c);
    }

    /// A null `game_data` means the local game, as `viewer.Config` says, so it
    /// is sent as such. Sent as null, the C library would keep the data of an
    /// earlier call instead, and that may be another game's, freed since.
    fn toC(cfg: viewer.Config) ffi.pda_viewer_config_t {
        var c = cfg.toC();
        if (c.game_data == null) c.game_data = ffi.pda_game_data();
        return c;
    }

    /// Call every frame instead of drawing the game while it returns true.
    pub fn update() bool {
        return ffi.pda_viewer_update();
    }

    /// Starts the closing animation.
    pub fn forceExit() void {
        ffi.pda_viewer_force_exit();
    }

    pub fn hasLaunched() bool {
        return ffi.pda_viewer_has_launched();
    }

    /// 0 silences.
    pub fn setVolume(v: f32) void {
        ffi.pda_viewer_set_volume(v);
    }
};

/// Game ids from `crossgame.listGames`.
pub const GameList = struct {
    ptr: ?[*][*:0]u8,
    len: usize,

    pub fn ids(self: GameList) []const [*:0]const u8 {
        const p = self.ptr orelse return &.{};
        return p[0..self.len];
    }

    pub fn deinit(self: GameList) void {
        ffi.pda_crossgame_free_list(self.ptr, @intCast(self.len));
    }
};

/// The achievements other games have shared. Every function fails softly
/// (null or false) before `init`.
pub const crossgame = struct {
    /// True if `game_id` has a folder in the shared area.
    pub fn gamePlayed(game_id: [:0]const u8) bool {
        return ffi.pda_crossgame_game_played(game_id.ptr);
    }

    /// The games in the shared area; null if it does not exist. Free with
    /// `deinit` while the library is initialized.
    pub fn listGames() ?GameList {
        var ptr: ?[*][*:0]u8 = null;
        const n = ffi.pda_crossgame_list_games(&ptr);
        if (n < 0) return null;
        return .{ .ptr = ptr, .len = @intCast(n) };
    }

    /// A copy of the data `game_id` shared; null if missing or invalid. Free
    /// with `deinit` while the library is initialized.
    pub fn getData(game_id: [:0]const u8) ?*GameData {
        return ffi.pda_crossgame_get_data(game_id.ptr);
    }

    /// An image `game_id` shared, by its path within its image folder. Free
    /// it with `pd.graphics.freeBitmap`.
    pub fn loadImage(game_id: [:0]const u8, path: [:0]const u8) ?*playdate.Bitmap {
        return ffi.pda_crossgame_load_image(game_id.ptr, path.ptr);
    }
};
