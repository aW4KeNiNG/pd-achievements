//! Minimal game consuming the pd_achievements package exactly as any game
//! would: by path from build.zig.zon, with the build.zig a game writes.

const std = @import("std");
const playdate = @import("playdate");
const pda = @import("pd_achievements");

pub fn build(b: *std.Build) !void {
    const optimize = b.standardOptimizeOption(.{});

    const pdx = try playdate.addPdx(b, .{
        .name = "pda_zig_test",
        .root_source_file = b.path("src/main.zig"),
        .pdxinfo = b.path("pdxinfo"),
        .optimize = optimize,
        .assets_dir = null,
        .extra_dirs = &.{
            .{ .source = b.path("images"), .dest = "" },
            .{ .source = pda.assetsDir(b), .dest = "achievements/assets" },
        },
    });
    for (pdx.modules) |mod| {
        mod.addImport("achievements", pda.createModule(b, mod.import_table.get("playdate").?));
    }

    b.installDirectory(.{
        .source_dir = pdx.pdx,
        .install_dir = .prefix,
        .install_subdir = "pda_zig_test.pdx",
    });
    const run = b.step("run", "Run in the simulator");
    run.dependOn(pdx.run_step);
    run.dependOn(b.getInstallStep());

    const dist = b.step("dist", "Package the device-only .pdx for release");
    dist.dependOn(pdx.dist_step);
}
