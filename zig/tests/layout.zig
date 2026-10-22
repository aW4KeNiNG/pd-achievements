//! Compares the hand-written declarations in zig/src/ffi.zig with a machine
//! translation of c/src/pd_achievements.h, so the two cannot drift apart
//! silently. `c` is that translation; `ffi` is the file under test.

const std = @import("std");
const c = @import("c");
const ffi = @import("ffi");

/// `Z` must have the size, the alignment and the offset of every field (looked
/// up by name) that `C` has. Field types are not compared: they are spelled
/// differently on purpose (`?[*:0]const u8` against `[*c]const u8`).
fn expectSameLayout(comptime Z: type, comptime C: type) !void {
    try std.testing.expectEqual(@sizeOf(C), @sizeOf(Z));
    try std.testing.expectEqual(@alignOf(C), @alignOf(Z));
    // A field one side lacks would not show up in the offsets below when it
    // is the last one and fits in the padding.
    try std.testing.expectEqual(
        @typeInfo(C).@"struct".field_names.len,
        @typeInfo(Z).@"struct".field_names.len,
    );
    inline for (@typeInfo(Z).@"struct".field_names) |name| {
        std.testing.expectEqual(@offsetOf(C, name), @offsetOf(Z, name)) catch |err| {
            std.debug.print("field '{s}' of {s} is at a different offset than in C\n", .{ name, @typeName(Z) });
            return err;
        };
    }
}

test "structs match pd_achievements.h" {
    try expectSameLayout(ffi.pda_achievement_def_t, c.pda_achievement_def_t);
    try expectSameLayout(ffi.pda_config_t, c.pda_config_t);
    try expectSameLayout(ffi.pda_achievement_t, c.pda_achievement_t);
    try expectSameLayout(ffi.pda_game_data_t, c.pda_game_data_t);
    try expectSameLayout(ffi.pda_toasts_config_t, c.pda_toasts_config_t);
    try expectSameLayout(ffi.pda_viewer_config_t, c.pda_viewer_config_t);
}

test "enums match pd_achievements.h" {
    const eq = std.testing.expectEqual;

    // Passed by value, so the size matters as much as the values.
    try eq(@sizeOf(c.pda_result_t), @sizeOf(ffi.pda_result_t));
    try eq(@sizeOf(c.pda_event_t), @sizeOf(ffi.pda_event_t));
    try eq(@sizeOf(c.pda_color_t), @sizeOf(ffi.pda_color_t));
    try eq(@sizeOf(c.pda_sort_t), @sizeOf(ffi.pda_sort_t));
    try eq(@sizeOf(c.pda_summary_t), @sizeOf(ffi.pda_summary_t));

    try eq(c.PDA_OK, @backingInt(ffi.pda_result_t.ok));
    try eq(c.PDA_ERR_ALREADY_INITIALIZED, @backingInt(ffi.pda_result_t.already_initialized));
    try eq(c.PDA_ERR_MISSING_GAME_ID, @backingInt(ffi.pda_result_t.missing_game_id));
    try eq(c.PDA_ERR_INVALID_FIELD, @backingInt(ffi.pda_result_t.invalid_field));
    try eq(c.PDA_ERR_DUPLICATE_ID, @backingInt(ffi.pda_result_t.duplicate_id));
    try eq(c.PDA_ERR_OUT_OF_MEMORY, @backingInt(ffi.pda_result_t.out_of_memory));

    try eq(c.PDA_EVENT_GRANT, @backingInt(ffi.pda_event_t.grant));
    try eq(c.PDA_EVENT_REVOKE, @backingInt(ffi.pda_event_t.revoke));
    try eq(c.PDA_EVENT_ADVANCE, @backingInt(ffi.pda_event_t.advance));

    try eq(c.PDA_COLOR_BLACK, @backingInt(ffi.pda_color_t.black));
    try eq(c.PDA_COLOR_WHITE, @backingInt(ffi.pda_color_t.white));
    try eq(c.PDA_COLOR_NONE, @backingInt(ffi.pda_color_t.none));

    try eq(c.PDA_SORT_DEFAULT, @backingInt(ffi.pda_sort_t.default));
    try eq(c.PDA_SORT_RECENT, @backingInt(ffi.pda_sort_t.recent));
    try eq(c.PDA_SORT_PROGRESS, @backingInt(ffi.pda_sort_t.progress));
    try eq(c.PDA_SORT_NAME, @backingInt(ffi.pda_sort_t.name));

    try eq(c.PDA_SUMMARY_COUNT, @backingInt(ffi.pda_summary_t.count));
    try eq(c.PDA_SUMMARY_PERCENT, @backingInt(ffi.pda_summary_t.percent));
    try eq(c.PDA_SUMMARY_SCORE, @backingInt(ffi.pda_summary_t.score));
    try eq(c.PDA_SUMMARY_NONE, @backingInt(ffi.pda_summary_t.none));

    try eq(c.PDA_SCORE_OPTIONAL, ffi.PDA_SCORE_OPTIONAL);
}
