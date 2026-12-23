// Checks how src/game_build.cpp copes when the system refuses to start the
// compiler (security software on Windows does), with a stand-in game kit: no
// ROM, no Zig. This one program is the test and, copied into the kit under
// their names, the pretend zig and gba_recompile.
//
//   cmake -DHYPERBOLIC_BUILD_TESTS=ON ... && ctest -R game_build      or by hand:
//   g++ -std=c++20 -pthread -Isrc tests/game_build_test.cpp src/game_build.cpp -o out/game_build_test
//   out/game_build_test
//   out/game_build_test full FOLDER     only this: building in FOLDER, on a disk that is full
//
// The waits between tries are the real ones, so it takes about a minute.
#include "game_build.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#if !defined(_WIN32)
#include <csignal>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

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
    // A compiler of the copy that was killed is still at work in this folder.
    const fs::path state = env("FAKE_STATE");
    if (env("FAKE_MODE") == "linger" && fs::exists(state / "0") && !fs::exists(state / "ended")) return 1;
    for (int i = 0; i < 6; ++i)
        std::ofstream(out / ("recompiled_00" + std::to_string(i) + ".cpp")) << "// stand-in\n";
    return 0;
}

void nap(double seconds) { std::this_thread::sleep_for(std::chrono::duration<double>(seconds)); }

int fake_zig(const std::vector<std::string>& args) {
    const std::string mode = env("FAKE_MODE");
    if (args.size() == 2 && args[1] == "work") {   // the child of "busy" below
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(7);
        volatile unsigned n = 0;
        while (std::chrono::steady_clock::now() < end) n = n + 1;
        return 0;
    }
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
    if (mode == "slow") nap(0.4);
    if (mode == "linger" && !link && take_refusal(count)) {
        nap(2.5);
        std::ofstream(fs::path(env("FAKE_STATE")) / "ended") << "\n";
    }
    if (mode == "endless" && !link) nap(600);
    if (mode == "stall" && link && take_refusal(count)) nap(600);
    if (mode == "stall-compile" && !link && take_refusal(count)) nap(600);
    if (mode == "policy" && !link) return static_cast<int>(0xC0E90002u);
    // Waits, idle itself, for a child that works longer than the stall limit.
    if (mode == "busy" && link && std::system((args[0].find(' ') == std::string::npos
            ? args[0] + " work" : "\"\"" + args[0] + "\" work\"").c_str()) != 0) return 1;
    // What a second build in the same folder would trip over.
    if (!link && !fs::exists(source)) {
        std::fprintf(stderr, "error: no such file: %s\n", source.c_str());
        return 1;
    }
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

// A folder with a stand-in kit; the pretend tools read `mode` and `count`.
void make_kit(const fs::path& self, const fs::path& dir, const std::string& mode, int count) {
    const fs::path kit = dir / "gamekit";
    fs::create_directories(kit / "zig");
    fs::create_directories(kit / "sdk");
    fs::create_directories(dir / "state");
    const std::string ext = self.extension().string();
    fs::copy_file(self, kit / ("gba_recompile" + ext));
    fs::copy_file(self, kit / "zig" / ("zig" + ext));
    std::ofstream(kit / "KIT_ID") << "test\n";
    std::ofstream(kit / "sdk" / "module_glue.cpp") << "// stand-in\n";
    put_env("FAKE_MODE", mode);
    put_env("FAKE_COUNT", std::to_string(count));
    put_env("FAKE_STATE", (dir / "state").string());
}

Outcome build(const fs::path& self, const fs::path& root, const std::string& name,
              const std::string& mode, int count, bool zig_may_run = true) {
    std::printf("%s\n", name.c_str());
    Outcome o;
    o.dir = root / name;
    make_kit(self, o.dir, mode, count);
    if (!zig_may_run)
        fs::permissions(o.dir / "gamekit" / "zig" / ("zig" + self.extension().string()),
                        fs::perms::owner_read | fs::perms::owner_write);
    const HbBuildPaths paths = hb_build_paths(o.dir.string(), "test");
    const auto start = std::chrono::steady_clock::now();
    o.built = hb_build_module(paths, HbModule::Cart, "none", "test", nullptr, &o.error, &o.blocked);
    o.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    o.log = slurp(fs::path(paths.out_dir) / "build.log");
    check(o.built == hb_module_current(paths, HbModule::Cart, "test"), "a module is in place only after success");
    check(!fs::exists(fs::path(paths.out_dir) / "work-test-cart"), "the work folder is gone");
    return o;
}

// Another copy of Hyperbolic: this program again, building `game` in `dir`.
// "crash" ends it, without any cleaning up, as soon as the build has started;
// "killed" once a compiler is at work that takes a while. In "no-writing" it may
// create files but not write to them. Returns 0, 1, or 3 for the folder message.
int other_copy(const std::vector<std::string>& args) {
    const std::string how = args.size() > 4 ? args[4] : "";
#if !defined(_WIN32)
    if (how == "no-writing") {
        std::signal(SIGXFSZ, SIG_IGN);
        const rlimit none{0, 0};
        setrlimit(RLIMIT_FSIZE, &none);
    }
#endif
    std::thread([&] {
        while (how == "killed") {
            if (fs::exists(fs::path(env("FAKE_STATE")) / "0")) std::_Exit(9);
            nap(0.01);
        }
    }).detach();
    std::string error;
    const bool ok = hb_build_module(hb_build_paths(args[2], args[3]), HbModule::Cart, "none", "test",
        [&](float f, const std::string&) { if (how == "crash" && f > 0.05f) std::_Exit(9); }, &error);
    if (!ok) std::fprintf(stderr, "  the other copy: %s\n", error.c_str());
    return ok ? 0 : error.find("may be read-only") != std::string::npos ? 3 : 1;
}
int start_copy(const fs::path& self, const fs::path& dir, const std::string& game, const std::string& more = "") {
    std::string cmd = "\"" + self.string() + "\" copy \"" + dir.string() + "\" " + game + " " + more;
#if defined(_WIN32)
    cmd = "\"" + cmd + "\"";   // cmd.exe takes the outer pair away
#endif
    return std::system(cmd.c_str());
}

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

}  // namespace

int main(int argc, char** argv) {
    const std::vector<std::string> args(argv, argv + argc);
    const std::string role = fs::path(args[0]).stem().string();
    if (role == "zig") return fake_zig(args);
    if (role == "gba_recompile") return fake_recompile(args);
    if (args.size() > 3 && args[1] == "copy") return other_copy(args);

    const fs::path self = fs::absolute(args[0]);
    const auto stamp = std::chrono::system_clock::now().time_since_epoch().count();
    // With a space, as in the players' folders.
    const fs::path root = fs::temp_directory_path() / ("hyperbolic build test " + std::to_string(stamp));
    fs::create_directories(root);

    if (args.size() == 3 && args[1] == "full") {
        std::printf("a full disk\n");
        const fs::path dir = fs::absolute(args[2]);
        make_kit(self, root / "full", "ok", 0);
        HbBuildPaths paths = hb_build_paths((root / "full").string(), "test");
        paths.out_dir = dir.string();
        std::string error;
        check(!hb_build_module(paths, HbModule::Cart, "none", "test", nullptr, &error), "does not build");
        check(has(error, "disk is full") && has(error, dir.string()) && !has(error, "read-only"), "says so: " + error);
        std::error_code gone;
        fs::remove_all(root, gone);
        return failures ? 1 : 0;
    }

    Outcome o = build(self, root, "never refused", "ok", 0);
    check(o.built && !o.blocked && o.error.empty(), "builds");
    check(!has(o.log, "refused") && o.seconds < 1.0, "without a retry or a wait");

    o = build(self, root, "refused three times, then allowed", "refuse", 3);
    check(o.built && !o.blocked && o.error.empty(), "builds: " + o.error);
    check(has(o.log, "AccessDenied"), "build.log names the refusal");
    check(has(o.log, "trying again in 1 s"), "build.log shows the retry");

    o = build(self, root, "always refused", "refuse", 1000);
    check(!o.built && o.blocked, "fails as blocked");
    check(has(o.error, "security software") && has(o.error, "zig") && has(o.error, (o.dir / "gamekit").string()) &&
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
    for (const bool same : {true, false}) {
        std::printf("two copies at once, %s\n", same ? "the same game" : "two games");
        const fs::path dir = root / (same ? "two copies" : "two games");
        make_kit(self, dir, "slow", 0);
        int a = -1, b = -1;
        std::thread first([&] { a = start_copy(self, dir, "test"); });
        std::thread second([&] { nap(0.6); b = start_copy(self, dir, same ? "test" : "other"); });
        first.join();
        second.join();
        check(a == 0 && b == 0, "both succeed");
        const std::string log = slurp(dir / "native" / "build.log");
        size_t builds = 0;
        for (size_t at = 0; (at = log.find("==== done", at)) != std::string::npos; ++at) ++builds;
        check(builds == (same ? 1u : 2u), "every module is built once: " + std::to_string(builds));
    }

    std::printf("a copy that crashed while building\n");
    make_kit(self, root / "crashed", "ok", 0);
    start_copy(self, root / "crashed", "test", "crash");
    check(fs::exists(root / "crashed" / "native" / "build.lock"), "left its lock file");
    const auto start = std::chrono::steady_clock::now();
    check(start_copy(self, root / "crashed", "test") == 0 &&
              std::chrono::steady_clock::now() - start < std::chrono::seconds(3), "the next one builds at once");

#if !defined(_WIN32)   // (Windows ends the compilers with the program: a job object)
    std::printf("a copy that was killed while a compiler was at work\n");
    make_kit(self, root / "killed", "linger", 1);
    start_copy(self, root / "killed", "test", "killed");
    check(!fs::exists(root / "killed" / "state" / "ended"), "the compiler is still at work");
    check(start_copy(self, root / "killed", "test") == 0, "the next one waits for it, then builds");

    std::printf("a folder that takes files but nothing in them\n");
    make_kit(self, root / "no writing", "ok", 0);
    const int status = start_copy(self, root / "no writing", "test", "no-writing");
    check(WIFEXITED(status) && WEXITSTATUS(status) == 3, "the message is about the folder");
#endif

    std::printf("a kit dated in the future\n");
    const fs::path dated = root / "dated" / "gamekit" / "zig" / "lib.zig";
    make_kit(self, root / "dated", "ok", 0);
    std::ofstream(dated) << "stand-in\n";
    const fs::path old = root / "dated" / "gamekit" / "KIT_ID";
    fs::last_write_time(old, fs::file_time_type::clock::now() - std::chrono::hours(500));
    const auto old_date = fs::last_write_time(old);
    fs::last_write_time(dated, fs::file_time_type::clock::now() + std::chrono::hours(14));
    check(start_copy(self, root / "dated", "test") == 0, "builds");
    check(fs::last_write_time(dated) < fs::file_time_type::clock::now(), "the future date is gone");
    check(fs::last_write_time(old) == old_date, "a past date stays");

#if defined(_WIN32)
    o = build(self, root, "blocked by an App Control policy", "policy", 0);
    check(!o.built && o.blocked && has(o.error, "Smart App Control") && has(o.error, "zig.exe"), "says so: " + o.error);
    check(o.seconds < 3 && !has(o.log, "trying again"), "at once, without another try");

    put_env("HYPERBOLIC_STALL_SECONDS", "3");
    o = build(self, root, "the linker got stuck twice", "stall", 2);
    check(o.built && o.error.empty(), "builds: " + o.error);
    check(has(o.log, "stopped responding"), "build.log says so");
    o = build(self, root, "a compiler got stuck once", "stall-compile", 1);
    check(o.built && o.error.empty(), "builds: " + o.error);
    o = build(self, root, "the linker always gets stuck", "stall", 1000);
    check(!o.built && !o.blocked && has(o.error, "stopped responding"), "gives up: " + o.error);
    check(o.seconds > 8 && o.seconds < 20, "after three tries: " + std::to_string(o.seconds));
    o = build(self, root, "a slow tool that works in a child", "busy", 0);
    check(o.built && o.seconds > 6 && !has(o.log, "refused"), "is left alone: " + o.error);
#else
    if (geteuid() != 0) {   // (root may write anywhere)
        std::printf("a read-only native folder\n");
        const fs::path dir = root / "read-only";
        make_kit(self, dir, "ok", 0);
        fs::create_directories(dir / "native");
        chmod((dir / "native").c_str(), 0555);
        std::string error;
        bool blocked = false;
        const auto begun = std::chrono::steady_clock::now();
        const bool built = hb_build_module(hb_build_paths(dir.string(), "test"), HbModule::Cart, "none", "test",
                                           nullptr, &error, &blocked);
        check(!built && !blocked && has(error, "read-only") && has(error, (dir / "native").string()), "says so: " + error);
        check(std::chrono::steady_clock::now() - begun < std::chrono::seconds(1), "at once");
        chmod((dir / "native").c_str(), 0755);
    }
#endif

    // Last: a cancelled build stays cancelled.
    std::printf("the window is closed while compiling\n");
    std::thread closer([] { nap(1.0); hb_cancel_build(); });
    o = build(self, root, "closed", "endless", 0);
    closer.join();
    check(!o.built && !o.blocked && o.error.empty() && o.seconds < 4, "ends the compilers: " + std::to_string(o.seconds));

    fs::remove_all(root, ec);
    std::printf(failures ? "%d checks failed\n" : "all checks passed\n", failures);
    return failures ? 1 : 0;
}
