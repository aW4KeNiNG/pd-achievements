//! The few libc functions the C library needs that compiler_rt does not
//! provide (it already has memcpy, memset, memmove, memcmp, strlen, sinf and
//! floorf). They are exported weak and hidden, like compiler_rt's own symbols,
//! so a game that links a real libc still links without duplicate-symbol
//! errors, and behaves the same for the inputs the C library uses. Which
//! definition ends up in the program depends on the target (on Windows the
//! shim's own wins over the libc import).

const std = @import("std");
const builtin = @import("builtin");

comptime {
    if (!builtin.is_test) for (.{ "strcmp", "strncmp", "strchr", "strrchr", "memchr", "strtol", "qsort" }) |name|
        @export(&@field(@This(), name), .{ .name = name, .linkage = .weak, .visibility = .hidden });
}

/// The `unsigned char` C converts an `int` character argument to.
fn toByte(c: c_int) u8 {
    return @truncate(@as(c_uint, @bitCast(c)));
}

pub fn strcmp(a: [*:0]const u8, b: [*:0]const u8) callconv(.c) c_int {
    return switch (std.mem.orderZ(u8, a, b)) {
        .lt => -1,
        .eq => 0,
        .gt => 1,
    };
}

pub fn strncmp(a: [*:0]const u8, b: [*:0]const u8, n: usize) callconv(.c) c_int {
    // Never reads past the n-th byte, unlike std.mem.boundedOrderZ.
    var i: usize = 0;
    while (i < n) : (i += 1) {
        if (a[i] != b[i]) return @as(c_int, a[i]) - @as(c_int, b[i]);
        if (a[i] == 0) break;
    }
    return 0;
}

pub fn strchr(s: [*:0]const u8, c: c_int) callconv(.c) ?[*:0]u8 {
    // The terminator counts as part of the string.
    const with_terminator = s[0 .. std.mem.len(s) + 1];
    const i = std.mem.findScalar(u8, with_terminator, toByte(c)) orelse return null;
    return @constCast(s + i);
}

pub fn strrchr(s: [*:0]const u8, c: c_int) callconv(.c) ?[*:0]u8 {
    const with_terminator = s[0 .. std.mem.len(s) + 1];
    const i = std.mem.findScalarLast(u8, with_terminator, toByte(c)) orelse return null;
    return @constCast(s + i);
}

pub fn memchr(p: ?*const anyopaque, c: c_int, n: usize) callconv(.c) ?*anyopaque {
    const bytes: [*]const u8 = @ptrCast(p orelse return null);
    const i = std.mem.findScalar(u8, bytes[0..n], toByte(c)) orelse return null;
    return @ptrCast(@constCast(bytes + i));
}

/// Base 10 only, which is all the library parses (`buildNumber=` in pdxinfo).
/// Saturates on overflow, as C does; `errno` is not set.
pub fn strtol(s: [*:0]const u8, endptr: ?*[*:0]u8, base: c_int) callconv(.c) c_long {
    var end: usize = 0;
    const value = if (base == 10) parseDecimal(s, &end) else 0;
    if (endptr) |p| p.* = @constCast(s + end);
    return value;
}

/// Parses an optionally signed decimal number after any leading whitespace.
/// Sets `end` to the offset of the first byte it did not consume, or to 0 if
/// there were no digits.
fn parseDecimal(s: [*:0]const u8, end: *usize) c_long {
    var i: usize = 0;
    while (std.ascii.isWhitespace(s[i])) i += 1;

    var negative = false;
    if (s[i] == '+' or s[i] == '-') {
        negative = s[i] == '-';
        i += 1;
    }

    const first_digit = i;
    // Magnitude of the value being parsed, capped at the limit of its sign.
    const limit = @as(c_ulong, std.math.maxInt(c_long)) + @intFromBool(negative);
    var magnitude: c_ulong = 0;
    while (s[i] >= '0' and s[i] <= '9') : (i += 1) {
        const digit: c_ulong = s[i] - '0';
        magnitude = if (magnitude > (limit - digit) / 10) limit else magnitude * 10 + digit;
    }
    if (i == first_digit) {
        end.* = 0;
        return 0;
    }

    end.* = i;
    return @bitCast(if (negative) 0 -% magnitude else magnitude);
}

/// Insertion sort: quadratic, but the library sorts a handful of entries and
/// this needs no allocation.
pub fn qsort(
    base: ?*anyopaque,
    n: usize,
    size: usize,
    cmp: *const fn (?*const anyopaque, ?*const anyopaque) callconv(.c) c_int,
) callconv(.c) void {
    const bytes: [*]u8 = @ptrCast(base orelse return);
    var i: usize = 1;
    while (i < n) : (i += 1) {
        var j = i;
        while (j > 0) : (j -= 1) {
            const previous = bytes + (j - 1) * size;
            const current = bytes + j * size;
            if (cmp(previous, current) <= 0) break;
            for (previous[0..size], current[0..size]) |*x, *y| std.mem.swap(u8, x, y);
        }
    }
}

// ---------------------------------------------------------------------------

fn offsetOf(input: [*:0]const u8, result: ?[*:0]u8) ?usize {
    const p = result orelse return null;
    return @intFromPtr(p) - @intFromPtr(input);
}

test "strcmp orders bytes as unsigned" {
    try std.testing.expect(strcmp("a", "b") < 0);
    try std.testing.expect(strcmp("b", "a") > 0);
    try std.testing.expect(strcmp("abc", "abc") == 0);
    try std.testing.expect(strcmp("", "") == 0);
    try std.testing.expect(strcmp("\xff", "a") > 0);
}

test "strncmp stops at n and at NUL" {
    try std.testing.expect(strncmp("buildNumber=4", "buildNumber", 11) == 0);
    try std.testing.expect(strncmp("abc", "abd", 2) == 0);
    try std.testing.expect(strncmp("abc", "abd", 3) < 0);
    try std.testing.expect(strncmp("a", "a", 10) == 0);
}

test "strchr finds first and terminator" {
    const path = "a/b/c";
    try std.testing.expectEqual(@as(?usize, 1), offsetOf(path, strchr(path, '/')));
    const word = "abc";
    try std.testing.expectEqual(@as(?usize, null), offsetOf(word, strchr(word, 'z')));
    try std.testing.expectEqual(@as(?usize, 3), offsetOf(word, strchr(word, 0)));
}

test "strrchr finds last" {
    const path = "a/b/c";
    try std.testing.expectEqual(@as(?usize, 3), offsetOf(path, strrchr(path, '/')));
    const word = "abc";
    try std.testing.expectEqual(@as(?usize, null), offsetOf(word, strrchr(word, '.')));
}

test "memchr respects length" {
    const text = "key=value";
    const found: ?*anyopaque = memchr(text, '=', 9);
    try std.testing.expectEqual(@as(usize, 3), @intFromPtr(found.?) - @intFromPtr(text));
    try std.testing.expectEqual(@as(?*anyopaque, null), memchr(text, '=', 3));
}

/// Calls `strtol` on `text` and returns the parsed value and the end offset.
fn parse(text: [*:0]const u8, base: c_int) struct { value: c_long, end: usize } {
    var end: [*:0]u8 = undefined;
    const value = strtol(text, &end, base);
    return .{ .value = value, .end = @intFromPtr(end) - @intFromPtr(text) };
}

test "strtol base 10" {
    const plain = parse("4", 10);
    try std.testing.expectEqual(@as(c_long, 4), plain.value);
    try std.testing.expectEqual(@as(usize, 1), plain.end);

    const spaced = parse("  -12x", 10);
    try std.testing.expectEqual(@as(c_long, -12), spaced.value);
    try std.testing.expectEqual(@as(usize, 5), spaced.end);

    const signed = parse("+7", 10);
    try std.testing.expectEqual(@as(c_long, 7), signed.value);
    try std.testing.expectEqual(@as(usize, 2), signed.end);

    const none = parse("abc", 10);
    try std.testing.expectEqual(@as(c_long, 0), none.value);
    try std.testing.expectEqual(@as(usize, 0), none.end);
}

test "strtol stops at carriage return" {
    // A pdxinfo saved with CRLF line endings.
    const line = parse("4\r", 10);
    try std.testing.expectEqual(@as(c_long, 4), line.value);
    try std.testing.expectEqual(@as(usize, 1), line.end);
}

test "strtol rejects other bases" {
    const hex = parse("10", 16);
    try std.testing.expectEqual(@as(c_long, 0), hex.value);
    try std.testing.expectEqual(@as(usize, 0), hex.end);
}

fn compareFirstInt(a: ?*const anyopaque, b: ?*const anyopaque) callconv(.c) c_int {
    const x = @as(*const i32, @ptrCast(@alignCast(a.?))).*;
    const y = @as(*const i32, @ptrCast(@alignCast(b.?))).*;
    return if (x < y) -1 else if (x > y) 1 else 0;
}

test "qsort sorts ints and wide records" {
    // Nothing to sort: must not touch the (null) base.
    qsort(null, 0, @sizeOf(i32), compareFirstInt);

    var single = [_]i32{7};
    qsort(&single, single.len, @sizeOf(i32), compareFirstInt);
    try std.testing.expectEqualSlices(i32, &.{7}, &single);

    var ints = [_]i32{ 5, 3, 9, 1, 3 };
    qsort(&ints, ints.len, @sizeOf(i32), compareFirstInt);
    try std.testing.expectEqualSlices(i32, &.{ 1, 3, 3, 5, 9 }, &ints);

    // Records wider than the key: the whole record has to move with it.
    const Record = extern struct { key: i32, a: i32, b: i32 };
    comptime std.debug.assert(@sizeOf(Record) == 12);
    var records = [_]Record{
        .{ .key = 30, .a = 31, .b = 32 },
        .{ .key = 10, .a = 11, .b = 12 },
        .{ .key = 40, .a = 41, .b = 42 },
        .{ .key = 20, .a = 21, .b = 22 },
    };
    qsort(&records, records.len, @sizeOf(Record), compareFirstInt);
    for (records, 1..) |record, i| {
        const key: i32 = @intCast(i * 10);
        try std.testing.expectEqual(Record{ .key = key, .a = key + 1, .b = key + 2 }, record);
    }
}
