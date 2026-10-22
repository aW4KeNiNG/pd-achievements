//! Links the libc shim next to the system libc, the way a game that needs
//! libc for its own reasons does in the simulator. The link must succeed
//! without duplicate symbols and `strcmp` must still work.

extern fn strcmp([*:0]const u8, [*:0]const u8) c_int;

comptime {
    _ = @import("shim");
}

pub fn main() !void {
    if (strcmp("abc", "abd") >= 0) return error.StrcmpBroken;
}
