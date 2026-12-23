// Checks how src/game_build.cpp copes when the system refuses to start the
// compiler (security software on Windows does), with a stand-in game kit: no
// ROM, no Zig. This one program is the test and, copied into the kit under
// their names, the pretend zig and gba_recompile.
//
//   cmake -DHYPERBOLIC_BUILD_TESTS=ON ... && ctest -R game_build      or by hand:
//   g++ -std=c++20 -pthread -Isrc tests/game_build_test.cpp src/game_build.cpp -o out/game_build_test
//   out/game_build_test
//
// The waits between tries are the real ones, so it takes about 40 seconds.
#include "game_build.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

std::string env(const char* name) {
    const char* v = std::getenv(name);
    return v ? v : "";
}

void put_env(const char* name, const std::string& value) {
#if defined(_WIN32)
    _putenv_s(name, value.c_str());
#else
    setenv(name, value.c_str(), 1);
#endif
}

std::string slurp(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

// Takes one of `count` refusals; false once they are used up. Creating a
// directory is atomic, so compilers running at once never share one.
bool take_refusal(int count) {
    std::error_code ec;
    for (int i = 0; i < count; ++i)
        if (fs::create_directory(fs::path(env("FAKE_STATE")) / std::to_string(i), ec)) return true;
    return false;
}

int fake_recompile(const std::vector<std::string>& args) {
    fs::path out;
    for (size_t i = 0; i + 1 < args.size(); ++i)
        if (args[i] == "--out") out = args[i + 1];
    for (int i = 0; i < 6; ++i)
        std::ofstream(out / ("recompiled_00" + std::to_string(i) + ".cpp")) << "// stand-in\n";
    return 0;
}

int fake_zig(const std::vector<std::string>& args) {
    const std::string mode = env("FAKE_MODE");
    const int count = std::atoi(env("FAKE_COUNT").c_str());
    std::string source, out;
    for (size_t i = 0; i + 1 < args.size(); ++i) {
        if (args[i] == "-c") source = args[i + 1];
        if (args[i] == "-o") out = args[i + 1];
    }
    const bool link = source.empty();
    // The words Zig 0.17.1 prints.
    auto refuse = [&](const char* why) {
        std::fprintf(stderr, "%s:1:1: error: failed to evaluate zig clang '%s': failed to spawn: %s\n",
                     source.c_str(), args[0].c_str(), why);
        return 1;
    };
    if (mode == "refuse" && !link && take_refusal(count)) return refuse("AccessDenied");
    if (mode == "refuse-link" && link && take_refusal(count)) return refuse("AccessDenied");
    if (mode == "no-memory" && !link) return refuse("SystemResources");
    if (mode == "compile-error" && source.find("recompiled_000") != std::string::npos) {
        std::fprintf(stderr, "recompiled_000.cpp:3:5: error: expected ';' after expression\n");
        return 1;
    }
    std::ofstream(out) << "made\n";
    return 0;
}

int failures = 0;
void check(bool ok, const std::string& what) {
    std::printf("  %s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}

struct Outcome {
    bool built = false;
    bool blocked = false;
    std::string error, log;
    double seconds = 0;
    fs::path dir;
};

Outcome build(const fs::path& self, const fs::path& root, const std::string& name,
              const std::string& mode, int count, bool zig_may_run = true) {
    std::printf("%s\n", name.c_str());
    Outcome o;
    o.dir = root / name;
    const fs::path kit = o.dir / "gamekit";
    fs::create_directories(kit / "zig");
    fs::create_directories(kit / "sdk");
    fs::create_directories(o.dir / "state");
    const std::string ext = self.extension().string();
    fs::copy_file(self, kit / ("gba_recompile" + ext));
    fs::copy_file(self, kit / "zig" / ("zig" + ext));
    if (!zig_may_run)
        fs::permissions(kit / "zig" / ("zig" + ext), fs::perms::owner_read | fs::perms::owner_write);
    std::ofstream(kit / "KIT_ID") << "test\n";
    std::ofstream(kit / "sdk" / "module_glue.cpp") << "// stand-in\n";
    put_env("FAKE_MODE", mode);
    put_env("FAKE_COUNT", std::to_string(count));
    put_env("FAKE_STATE", (o.dir / "state").string());
    const HbBuildPaths paths = hb_build_paths(o.dir.string(), "test");
    const auto start = std::chrono::steady_clock::now();
    o.built = hb_build_module(paths, HbModule::Cart, "none", "test", nullptr, &o.error, &o.blocked);
    o.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    o.log = slurp(fs::path(paths.out_dir) / "build.log");
    check(o.built == hb_module_current(paths, HbModule::Cart, "test"), "a module is in place only after success");
    check(!fs::exists(fs::path(paths.out_dir) / "work-test-cart"), "the work folder is gone");
    return o;
}

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

}  // namespace

int main(int argc, char** argv) {
    const std::vector<std::string> args(argv, argv + argc);
    const std::string role = fs::path(args[0]).stem().string();
    if (role == "zig") return fake_zig(args);
    if (role == "gba_recompile") return fake_recompile(args);

    const fs::path self = fs::absolute(args[0]);
    const auto stamp = std::chrono::system_clock::now().time_since_epoch().count();
    // With a space, as in the players' folders.
    const fs::path root = fs::temp_directory_path() / ("hyperbolic build test " + std::to_string(stamp));
    fs::create_directories(root);

    Outcome o = build(self, root, "never refused", "ok", 0);
    check(o.built && !o.blocked && o.error.empty(), "builds");
    check(!has(o.log, "refused") && o.seconds < 1.0, "without a retry or a wait");

    o = build(self, root, "refused three times, then allowed", "refuse", 3);
    check(o.built && !o.blocked && o.error.empty(), "builds: " + o.error);
    check(has(o.log, "AccessDenied"), "build.log names the refusal");
    check(has(o.log, "trying again in 1 s"), "build.log shows the retry");

    o = build(self, root, "always refused", "refuse", 1000);
    check(!o.built && o.blocked, "fails as blocked");
    check(has(o.error, "security software") && has(o.error, (o.dir / "gamekit").string()) &&
              has(o.error, "native/build.log"),
          "the message names the cause, the folder and the log: " + o.error);
    check(has(o.log, "5 in a row") && !has(o.log, "6 in a row"), "gives up at the fifth refusal in a row");
    check(has(o.log, " sources, 1 at once"), "ends one at a time");
    check(o.seconds > 14 && o.seconds < 25, "after about 15 s: " + std::to_string(o.seconds));

    o = build(self, root, "a compile error", "compile-error", 0);
    check(!o.built && !o.blocked, "fails, not as blocked");
    check(has(o.error, "Compiling failed") && has(o.error, "expected ';'"), "the message has the error: " + o.error);
    check(!has(o.log, "refused") && o.seconds < 1.0, "at once");

    o = build(self, root, "the linker refused twice, then allowed", "refuse-link", 2);
    check(o.built && !o.blocked && o.error.empty(), "builds: " + o.error);

    o = build(self, root, "never enough memory", "no-memory", 0);
    check(!o.built && !o.blocked && has(o.error, "SystemResources"), "fails without blaming security software: " + o.error);

#if !defined(_WIN32)
    o = build(self, root, "zig itself may not run", "ok", 0, false);
    check(!o.built && o.blocked && has(o.log, "posix_spawn error 13"), "fails as blocked, with the system's error code");
#endif

    std::error_code ec;
    fs::remove_all(root, ec);
    std::printf(failures ? "%d checks failed\n" : "all checks passed\n", failures);
    return failures ? 1 : 0;
}
