//! Build script of the pd-achievements Zig package. The root build.zig
//! re-exports `createModule`, `assetsDir` and `build` from here.

const std = @import("std");

/// Returns the `achievements` module for the target of `playdate`, the
/// bindings module the game already has (the one `addPdx` attaches to each
/// root module). It is reused rather than recreated: a second module with the
/// same root file fails the compilation, and sharing it makes
/// `*PlaydateAPI`, `*Bitmap` and the rest the same types the game uses.
pub fn createModule(b: *std.Build, playdate: *std.Build.Module) *std.Build.Module {
    return createModuleWith(b, playdate, .shim);
}

/// The library's resources. Copy them into the .pdx at
/// "achievements/assets", the C library's default `asset_path`.
pub fn assetsDir(b: *std.Build) std.Build.LazyPath {
    return ownPath(b, "achievements/assets");
}

/// Where the libc functions the C library calls come from. `.shim` is what
/// games get: no libc is linked, and zig/libc provides the missing functions
/// and minimal headers. `.system` links the target's libc instead, for the
/// integration test, whose fake Playdate API needs one.
const Libc = enum { shim, system };

fn createModuleWith(b: *std.Build, playdate: *std.Build.Module, libc: Libc) *std.Build.Module {
    const target = playdate.resolved_target orelse
        @panic("createModule: pass the playdate module that addPdx attached (mod.import_table.get(\"playdate\").?), which has a target");
    const t = target.result;
    const is_device = t.os.tag == .freestanding and t.cpu.arch.isThumb();
    const optimize = playdate.optimize orelse
        @panic("createModule: pass the playdate module that addPdx attached (mod.import_table.get(\"playdate\").?), which has an optimize mode");

    const shim = b.createModule(.{
        .root_source_file = ownPath(b, switch (libc) {
            .shim => "zig/libc/shim.zig",
            .system => "zig/tests/no_shim.zig",
        }),
        .target = target,
        .optimize = optimize,
    });

    const mod = b.createModule(.{
        .root_source_file = ownPath(b, "zig/src/achievements.zig"),
        .target = target,
        .optimize = optimize,
        .imports = &.{
            .{ .name = "playdate", .module = playdate },
            .{ .name = "shim", .module = shim },
        },
    });
    mod.addCSourceFiles(.{
        .root = ownPath(b, "c/src"),
        .files = &.{ "pda_achievements.c", "pda_internal.c", "pda_crossgame.c", "pda_ui.c", "pda_toasts.c", "pda_viewer.c" },
        .flags = &.{"-std=c99"},
    });

    if (libc == .shim) mod.addIncludePath(ownPath(b, "zig/libc/include"));
    mod.addIncludePath(ownPath(b, "c/src"));
    mod.addIncludePath(sdkCApiPath(b));

    mod.addCMacro("TARGET_EXTENSION", "1");
    if (is_device) {
        mod.addCMacro("TARGET_PLAYDATE", "1");
        // Same as the root module playdate.zig creates for the device ELF.
        mod.pic = true;
        mod.single_threaded = true;
        mod.strip = false;
    } else {
        mod.addCMacro("TARGET_SIMULATOR", "1");
    }
    if (libc == .system) mod.link_libc = true;
    return mod;
}

/// `$PLAYDATE_SDK_PATH/C_API`, where `pd_api.h` lives.
fn sdkCApiPath(b: *std.Build) std.Build.LazyPath {
    const sdk_path = b.graph.environ_map.get("PLAYDATE_SDK_PATH") orelse
        @panic("PLAYDATE_SDK_PATH is not set");
    return b.graph.cwdRelativePath(b.pathJoin(&.{ sdk_path, "C_API" }));
}

pub fn build(b: *std.Build) void {
    // A consumer imports this file for its helpers only; its own build graph
    // has nothing to configure here.
    if (b.pkg_hash.len != 0) return;

    const target = b.standardTargetOptions(.{});
    const optimize = b.standardOptimizeOption(.{});

    // Both dependencies are lazy so that a consumer never downloads them. Ask
    // for both before giving up: Zig then fetches them in one go and
    // configures again. translate_c is imported with `lazyImport` because a
    // plain `@import("translate_c")` is a compile error ("no module named
    // 'translate_c'") in a consumer that never fetched the lazy package;
    // with `lazyImport`, whatever follows is skipped at compile time while it
    // is not available.
    const playdate_dep = b.dependencyLazy("playdate", .{ .target = target, .optimize = optimize }) catch null;
    const translate_c = b.lazyImport(root_build_zig, "translate_c") orelse return;
    const playdate = playdate_dep orelse return;
    const Translator = translate_c.Translator;

    const shim = b.createModule(.{
        .root_source_file = b.path("zig/libc/shim.zig"),
        .target = target,
        .optimize = optimize,
    });

    const test_step = b.step("test", "Run the unit tests");

    const shim_tests = b.addTest(.{ .root_module = shim });
    test_step.dependOn(&b.addRunArtifact(shim_tests).step);

    // The shim next to the system libc: no duplicate symbols, strcmp works.
    const libc_link = b.addExecutable(.{
        .name = "libc_link",
        .root_module = b.createModule(.{
            .root_source_file = b.path("zig/tests/libc_link.zig"),
            .target = target,
            .optimize = optimize,
            .link_libc = true,
            .imports = &.{.{ .name = "shim", .module = shim }},
        }),
    });
    test_step.dependOn(&b.addRunArtifact(libc_link).step);

    // The bindings module of the playdate dependency, for the build target. Every
    // test root that reaches ffi.zig imports this one module.
    const playdate_mod = playdate.module("playdate");

    // ffi.zig for the build target. Later tests reuse it.
    const ffi = b.createModule(.{
        .root_source_file = b.path("zig/src/ffi.zig"),
        .target = target,
        .optimize = optimize,
        .imports = &.{.{ .name = "playdate", .module = playdate_mod }},
    });

    // The configuration types and their translation to the C structs.
    const config_tests = b.addTest(.{
        .root_module = b.createModule(.{
            .root_source_file = b.path("zig/src/config.zig"),
            .target = target,
            .optimize = optimize,
            .imports = &.{.{ .name = "playdate", .module = playdate_mod }},
        }),
    });
    test_step.dependOn(&b.addRunArtifact(config_tests).step);

    // The Zig layer over the real C library, run against the fake Playdate
    // API of the C tests. The fake needs a libc, so the module is the
    // `.system` variant: no shim, no minimal headers.
    const integration = b.createModule(.{
        .root_source_file = b.path("zig/tests/integration.zig"),
        .target = target,
        .optimize = optimize,
        .link_libc = true,
        .imports = &.{
            .{ .name = "achievements", .module = createModuleWith(b, playdate_mod, .system) },
            .{ .name = "playdate", .module = playdate_mod },
        },
    });
    integration.addCSourceFiles(.{
        .root = b.path("c/tests"),
        .files = &.{ "fake_pd.c", "fake_json.c" },
        .flags = &.{"-std=c99"},
    });
    integration.addIncludePath(b.path("c/tests"));
    integration.addIncludePath(b.path("c/src"));
    integration.addIncludePath(sdkCApiPath(b));
    integration.addCMacro("TARGET_SIMULATOR", "1");
    integration.addCMacro("TARGET_EXTENSION", "1");
    const integration_tests = b.addTest(.{ .root_module = integration });
    test_step.dependOn(&b.addRunArtifact(integration_tests).step);

    // pd_achievements.h translated to Zig, to check ffi.zig against.
    const translator: Translator = .init(b.dependency("translate_c", .{}), .{
        .name = "pda_c",
        .c_source_file = ownPath(b, "c/src/pd_achievements.h"),
        .target = target,
        .optimize = optimize,
        .link_libc = false,
    });
    translator.addIncludePath(ownPath(b, "zig/libc/include"));
    translator.addIncludePath(ownPath(b, "c/src"));
    translator.addIncludePath(sdkCApiPath(b));
    translator.defineCMacro("TARGET_EXTENSION", "1");
    translator.defineCMacro("TARGET_SIMULATOR", "1");

    const layout = b.addTest(.{
        .root_module = b.createModule(.{
            .root_source_file = b.path("zig/tests/layout.zig"),
            .target = target,
            .optimize = optimize,
            .imports = &.{
                .{ .name = "c", .module = translator.mod },
                .{ .name = "ffi", .module = ffi },
            },
        }),
    });
    test_step.dependOn(&b.addRunArtifact(layout).step);
}

// ---------------------------------------------------------------------------

/// The package's root build.zig, which re-exports `build` from this file. It
/// is the file a consumer's build graph registers for this package, not
/// `@This()`, which is zig/build.zig and is never registered.
const root_build_zig = @import("../build.zig");

/// A path inside this package, valid both when the package is the root (our
/// own `zig build test`) and when a consumer imports its build.zig.
///
/// `createModule` is called with the *caller's* `std.Build` (a consumer passes
/// its own root `b`, not one obtained through `b.dependency()`), so
/// `b.pkg_hash` is always the root graph's hash ("") regardless of whether
/// this package is the root or a dependency of someone else's build.zig -- it
/// cannot be used to tell the two cases apart. Instead, ask the build graph
/// whether the root build.zig is registered as a dependency's build.zig
/// anywhere in the graph.
fn ownPath(b: *std.Build, sub_path: []const u8) std.Build.LazyPath {
    if (comptime isRegisteredDependency(root_build_zig)) {
        return b.dependencyFromBuildZig(root_build_zig, .{}).path(sub_path);
    }
    return b.path(sub_path);
}

/// True when `build_zig` (the package's root build.zig) is some dependency's
/// build.zig in the current build graph, i.e. this package is being consumed
/// by another project's build.zig rather than running as the root build script
/// itself.
fn isRegisteredDependency(comptime build_zig: type) bool {
    const build_runner = @import("root");
    const deps = build_runner.dependencies;
    inline for (@typeInfo(deps.packages).@"struct".decl_names) |decl_name| {
        const pkg = @field(deps.packages, decl_name);
        if (@hasDecl(pkg, "build_zig") and pkg.build_zig == build_zig) return true;
    }
    return false;
}
