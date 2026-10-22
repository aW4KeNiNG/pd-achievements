//! Zig package wrapping the pd-achievements C library. The implementation
//! lives in zig/build.zig; this file only re-exports it.

const impl = @import("zig/build.zig");

pub const createModule = impl.createModule;
pub const assetsDir = impl.assetsDir;
pub const build = impl.build;
