// Hyperbolic: builds the game modules from the player's ROM and BIOS (see game_build.h).
#include "game_build.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>
#include <vector>

#if __has_include("launcher_i18n.h")
#include "launcher_i18n.h"
#define HB_HAVE_I18N 1
#endif

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <fcntl.h>
#include <spawn.h>
#if defined(__APPLE__)
#include <sys/xattr.h>
#endif
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace fs = std::filesystem;

namespace {

#if defined(_WIN32)
constexpr const char* kExe = ".exe";
constexpr const char* kLib = ".dll";
#elif defined(__APPLE__)
constexpr const char* kExe = "";
constexpr const char* kLib = ".dylib";
#else
constexpr const char* kExe = "";
constexpr const char* kLib = ".so";
#endif

// Bump when the way modules are compiled changes in a way the game kit's id
// would not show (flags, glue): every player's modules are then rebuilt.
constexpr const char* kBuildRecipe = "recipe-1";

const char* hb_text(const char* english) {
#if defined(HB_HAVE_I18N)
    return launcher_i18n_text(english);
#else
    return english;
#endif
}

std::string module_stem(const HbBuildPaths& paths, HbModule which) {
    return which == HbModule::Cart ? paths.game_id + "-cart" : "gba-bios";
}

std::string read_text(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

std::string trim(std::string s) {
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
    return s;
}

// FNV-1a of the parts of the game's config the recompiler reads: a new
// function map rebuilds the module, a new window title or colour setting
// ([video], [audio], [runtime], and the file paths) does not.
std::string config_id(const HbBuildPaths& paths) {
    std::istringstream in(read_text(fs::u8path(paths.config)));
    unsigned long long h = 1469598103934665603ull;
    std::string line;
    bool skip = false;
    while (std::getline(in, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        const size_t at = line.find_first_not_of(" \t");
        if (at == std::string::npos || line[at] == '#') continue;
        if (line[at] == '[' && line.compare(at, 2, "[[") != 0)
            skip = line.compare(at, 7, "[video]") == 0 || line.compare(at, 9, "[runtime]") == 0 ||
                   line.compare(at, 5, "[rom]") == 0 || line.compare(at, 6, "[save]") == 0 ||
                   line.compare(at, 7, "[audio]") == 0;
        else if (line[at] == '[')
            skip = false;
        if (skip) continue;
        for (unsigned char c : line) h = (h ^ c) * 1099511628211ull;
        h = (h ^ '\n') * 1099511628211ull;
    }
    char buf[20];
    std::snprintf(buf, sizeof(buf), "%016llx", h);
    return buf;
}

std::string stamp_text(const HbBuildPaths& paths, HbModule which, const std::string& sha1) {
    return trim(read_text(fs::u8path(paths.kit_dir) / "KIT_ID")) + "\n" + kBuildRecipe + "\n" +
           (which == HbModule::Cart ? config_id(paths) + "\n" : std::string()) + sha1 + "\n";
}

// ---- running the recompiler and the compiler, without a console window ----

#if defined(_WIN32)
std::wstring widen(const std::string& s) { return fs::u8path(s).wstring(); }

std::wstring quote_arg(const std::wstring& a) {
    if (!a.empty() && a.find_first_of(L" \t\"") == std::wstring::npos) return a;
    std::wstring out = L"\"";
    size_t slashes = 0;
    for (wchar_t c : a) {
        if (c == L'\\') { ++slashes; continue; }
        if (c == L'"') out.append(slashes * 2 + 1, L'\\');
        else out.append(slashes, L'\\');
        slashes = 0;
        out.push_back(c);
    }
    out.append(slashes * 2, L'\\');
    out.push_back(L'"');
    return out;
}
#endif

struct ToolRun {
    int code = -1;           // the tool's exit code; -1 when it did not start or was killed
    long os_error = 0;       // why it could not start: GetLastError() or errno
    const char* step = "";   // the system call that failed
};

ToolRun not_started(long os_error, const char* step) {
    ToolRun r;
    r.os_error = os_error ? os_error : -1;
    r.step = step;
    return r;
}

// Runs argv[0] with the arguments, its output going to `log_path`.
ToolRun run_tool(const std::vector<std::string>& argv, const fs::path& log_path) {
#if defined(_WIN32)
    std::wstring cmd;
    for (const auto& a : argv) {
        if (!cmd.empty()) cmd.push_back(L' ');
        cmd += quote_arg(widen(a));
    }
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE log = CreateFileW(log_path.wstring().c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa,
                             CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (log == INVALID_HANDLE_VALUE)
        return not_started(static_cast<long>(GetLastError()), "CreateFile");
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = log;
    si.hStdError = log;
    PROCESS_INFORMATION pi{};
    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(0);
    const BOOL ok = CreateProcessW(nullptr, buf.data(), nullptr, nullptr, TRUE,
                                   CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, nullptr,
                                   nullptr, &si, &pi);
    const DWORD start_error = ok ? 0 : GetLastError();
    CloseHandle(log);
    if (!ok) return not_started(static_cast<long>(start_error), "CreateProcess");
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    ToolRun r;
    r.code = static_cast<int>(code);
    return r;
#else
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 1, log_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    posix_spawn_file_actions_adddup2(&fa, 1, 2);
    std::vector<char*> args;
    for (const auto& a : argv) args.push_back(const_cast<char*>(a.c_str()));
    args.push_back(nullptr);
    pid_t pid = 0;
    const int rc = posix_spawn(&pid, args[0], &fa, nullptr, args.data(), environ);
    posix_spawn_file_actions_destroy(&fa);
    if (rc != 0) return not_started(rc, "posix_spawn");
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) return not_started(errno, "waitpid");
    }
    ToolRun r;
    r.code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    return r;
#endif
}

void set_env(const char* name, const std::string& value) {
#if defined(_WIN32)
    SetEnvironmentVariableW(widen(name).c_str(), widen(value).c_str());
    _putenv_s(name, value.c_str());
#else
    setenv(name, value.c_str(), 1);
#endif
}

std::string path_string(const fs::path& p) {
    const auto u8 = p.u8string();
    return std::string(u8.begin(), u8.end());
}

void append_file(std::ofstream& to, const fs::path& from, const std::string& title) {
    to << "---- " << title << " ----\n" << read_text(from) << "\n";
}

// A game kit unpacked from a browser download keeps com.apple.quarantine on
// every file. The player approves Hyperbolic itself once, but macOS would hold
// each tool Hyperbolic starts until it is approved too (zig waits on a prompt
// with no window to show it). The kit is ours and is ad-hoc signed; clearing
// the flag leaves the signature as it was. Best effort: a read-only kit (an
// app run from a translocated or locked location) keeps it.
void clear_kit_quarantine(const fs::path& kit) {
#if defined(__APPLE__)
    std::error_code ec;
    removexattr(kit.c_str(), "com.apple.quarantine", XATTR_NOFOLLOW);
    for (auto it = fs::recursive_directory_iterator(kit, ec);
         !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        removexattr(it->path().c_str(), "com.apple.quarantine", XATTR_NOFOLLOW);
    }
#else
    (void)kit;
#endif
}

// The last lines of a tool's output, for the error the player sees.
std::string tail_lines(const fs::path& p, int count) {
    std::string text = trim(read_text(p));
    // A tool killed before it wrote anything (e.g. by Gatekeeper) leaves an empty log.
    if (text.empty()) return "(no output; the tool was stopped or could not start)";
    size_t pos = text.size();
    for (int i = 0; i < count && pos != std::string::npos && pos > 0; ++i)
        pos = text.rfind('\n', pos - 1);
    return pos == std::string::npos ? text : text.substr(pos + 1);
}

// ---- when the system refuses to start the compiler --------------------------
//
// `zig c++` starts zig.exe a second time as clang, and once more as the linker.
// Security software can refuse any of those starts, for a moment (while it
// scans) or for good. Zig then fails with "failed to spawn: AccessDenied",
// which on Windows is CreateProcess error 5. That is no fault in the code being
// compiled, so it is tried again, more gently; a compile error never is.

struct Refusal {
    bool refused = false;     // the system, not the compiler, stopped this: worth another try
    bool access = false;      // access was denied: security software, or permissions
    bool start = true;        // a program could not start (false: a file could not be opened)
    std::string detail;       // for build.log and the error text
};

bool is_access_error(long e) {
#if defined(_WIN32)
    // ACCESS_DENIED, VIRUS_INFECTED, ACCESS_DISABLED_BY_POLICY (AppLocker and
    // the like), SYSTEM_INTEGRITY_POLICY_VIOLATION (Smart App Control).
    return e == 5 || e == 225 || e == 1260 || e == 4551;
#else
    return e == EACCES || e == EPERM;
#endif
}

Refusal find_refusal(const ToolRun& run, const fs::path& log) {
    Refusal r;
    if (run.os_error) {
        r.refused = true;
        r.access = is_access_error(run.os_error);
        r.start = std::strcmp(run.step, "CreateFile") != 0;
        r.detail = std::string(run.step) + " error " + std::to_string(run.os_error);
        return r;
    }
    if (run.code == 0) return r;
#if defined(_WIN32)
    if (static_cast<unsigned>(run.code) == 0xC0000022u) {  // STATUS_ACCESS_DENIED while starting
        r.refused = r.access = true;
        r.detail = "exit code 0xC0000022";
        return r;
    }
#endif
    // Zig's own errors, by the names it prints (Zig 0.17.1: src/Compilation.zig,
    // lib/std/Io/Threaded.zig windowsCreateProcess).
    const std::string text = read_text(log);
    static const std::string kSpawn = "failed to spawn: ";
    const size_t at = text.find(kSpawn);
    if (at != std::string::npos) {
        const size_t from = at + kSpawn.size();
        size_t to = from;
        while (to < text.size() && std::isalnum(static_cast<unsigned char>(text[to]))) ++to;
        const std::string name = text.substr(from, to - from);
        r.refused = true;
        r.access = name == "AccessDenied" || name == "PermissionDenied";
        r.detail = "zig failed to spawn: " + name;
#if defined(_WIN32)
        if (name == "AccessDenied") r.detail += " (Windows error 5)";
        else if (name == "FileBusy") r.detail += " (Windows error 32)";
#endif
        return r;
    }
    if (text.find(": AccessDenied") != std::string::npos) {
        r.refused = r.access = true;
        r.start = false;
        r.detail = "zig could not open a file: AccessDenied";
    }
    return r;
}

// How often and how gently to try again, for one module build. The waits grow
// (1, 2, 4, 8 seconds) while nothing gets through and start over once something
// does. Five refusals in a row, or a minute of waiting in all, end the build.
class Retry {
public:
    // How many compilers to run at once: all, then a quarter, then one by one.
    unsigned parallel(unsigned cores) const {
        return refusals_ == 0 ? cores : refusals_ == 1 ? std::max(1u, cores / 4) : 1u;
    }
    void progressed() { in_a_row_ = 0; }
    // Waits and returns true, or returns false when it is time to give up.
    bool again(std::ofstream& log, const std::string& what, const Refusal& why) {
        ++refusals_;
        ++in_a_row_;
        log << "refused: " << what << ": " << why.detail << " (refusal " << refusals_ << ", "
            << in_a_row_ << " in a row)\n";
        const int wait = 1 << (in_a_row_ - 1);
        if (in_a_row_ >= kMaxInARow || waited_ + wait > kMaxWaitSeconds) {
            log << "giving up after waiting " << waited_ << " s in all" << std::endl;
            return false;
        }
        log << "trying again in " << wait << " s" << std::endl;
        std::this_thread::sleep_for(std::chrono::seconds(wait));
        waited_ += wait;
        return true;
    }

private:
    static constexpr int kMaxInARow = 5;
    static constexpr int kMaxWaitSeconds = 60;
    int refusals_ = 0;
    int in_a_row_ = 0;
    int waited_ = 0;
};

// What the player reads when the compiler stays blocked. Launchers may cut a
// long message, so what happened and the folder come first.
std::string blocked_text(const std::string& folder) {
#if defined(_WIN32)
    const char* what = hb_text("Windows or security software stopped Hyperbolic's compiler (zig.exe). "
                               "Look for it in your security software's history and allow this folder:");
#else
    const char* what = hb_text("Your system or security software stopped Hyperbolic's compiler (zig). "
                               "Check that programs may run from this folder:");
#endif
    return std::string(what) + " " + folder + "\n" +
           hb_text("Then build the game again. If it still fails, send native/build.log with a bug report.");
}

}  // namespace

HbBuildPaths hb_build_paths(const std::string& exe_dir, const std::string& game_id) {
    HbBuildPaths p;
    p.exe_dir = exe_dir;
    p.game_id = game_id;
    // The AppImage runs the kit straight from its read-only image (AppRun).
    const char* kit = std::getenv("HYPERBOLIC_KIT_DIR");
    p.kit_dir = kit && kit[0] ? std::string(kit) : path_string(fs::u8path(exe_dir) / "gamekit");
    p.out_dir = path_string(fs::u8path(exe_dir) / "native");
    p.config = path_string(fs::u8path(exe_dir) / "games" / game_id / "game.toml");
    return p;
}

bool hb_build_kit_present(const HbBuildPaths& paths) {
    std::error_code ec;
    const fs::path kit = fs::u8path(paths.kit_dir);
    return fs::exists(kit / "KIT_ID", ec) &&
           fs::exists(kit / (std::string("gba_recompile") + kExe), ec) &&
           fs::exists(kit / "zig" / (std::string("zig") + kExe), ec);
}

std::string hb_module_path(const HbBuildPaths& paths, HbModule which) {
    return path_string(fs::u8path(paths.out_dir) / (module_stem(paths, which) + kLib));
}

bool hb_module_current(const HbBuildPaths& paths, HbModule which, const std::string& sha1) {
    std::error_code ec;
    const fs::path module = fs::u8path(hb_module_path(paths, which));
    if (!fs::exists(module, ec)) return false;
    fs::path stamp = module;
    stamp += ".stamp";
    return read_text(stamp) == stamp_text(paths, which, sha1);
}

namespace {

// A stand-in for recompiled code, for hb_kit_selftest: one function and a
// dispatch table, written the way gba_recompile writes them.
constexpr const char* kSelfTestSource = R"(// Hyperbolic game kit self-test.
#include "runtime_arm.h"
#include "native_program.h"
extern "C" void gf_selftest_08000000(void) { g_cpu.R[0] += 1u; }
extern "C" const DispatchEntry kDispatchTable[] = {{0x08000000u, 0u, 0u, gf_selftest_08000000}};
extern "C" const unsigned kDispatchTableLen = 1;
)";

bool build_module(const HbBuildPaths& paths, HbModule which, const std::string& source_path,
                  const std::string& sha1, const HbProgress& progress, std::string* error,
                  bool selftest, bool* blocked) {
    std::string scratch;
    std::string& err = error ? *error : scratch;
    auto report = [&](float f, const char* english) {
        if (progress) progress(f, hb_text(english));
    };
    std::error_code ec;
    const fs::path kit = fs::u8path(paths.kit_dir);
    const fs::path out = fs::u8path(paths.out_dir);
    const bool cart = which == HbModule::Cart;
    const fs::path work = out / ("work-" + module_stem(paths, which));
    const fs::path gen = work / "generated";
    const fs::path module = fs::u8path(hb_module_path(paths, which));
    fs::path stamp = module;
    stamp += ".stamp";
    const fs::path log_path = out / "build.log";

    if (!hb_build_kit_present(paths)) {
        err = hb_text("Hyperbolic's game kit is missing; reinstall Hyperbolic.");
        return false;
    }
    clear_kit_quarantine(kit);
    fs::create_directories(out, ec);
    fs::remove_all(work, ec);
    fs::create_directories(gen, ec);
    if (ec) {
        err = "could not create " + path_string(gen) + ": " + ec.message();
        return false;
    }
    std::ofstream log(log_path, std::ios::app);
    log << "==== " << module_stem(paths, which) << " from " << sha1 << "\n";
    // The compiler's own cache (its C runtime, built once) stays between
    // builds; anything made from the game stays in the work folder, which goes
    // when the build ends.
    set_env("ZIG_GLOBAL_CACHE_DIR", path_string(out / "zig-cache"));
    set_env("ZIG_LOCAL_CACHE_DIR", path_string(work / "zig-local"));

    // 1. Recompile the ROM or BIOS into C++.
    const unsigned cores = std::max(1u, std::thread::hardware_concurrency());
    Retry retry;
    // Ends a build the system would not let run.
    auto refused = [&](const char* english, const std::string& what, const Refusal& why) {
        // (A kit that went missing part-way was quarantined.)
        if (why.access || !hb_build_kit_present(paths)) {
            if (blocked) *blocked = true;
            err = blocked_text(why.start ? paths.kit_dir : paths.out_dir);
        } else {
            err = std::string(hb_text(english)) + ": " + what + ": " + why.detail;
        }
        fs::remove_all(work, ec);
        return false;
    };
    if (selftest) {
        std::ofstream(gen / "selftest.cpp", std::ios::binary) << kSelfTestSource;
    } else {
    report(0.02f, cart ? "Recompiling your ROM" : "Recompiling your BIOS");
    unsigned shards = 2;
    while (shards < cores && shards < 16) shards *= 2;
    std::vector<std::string> recompile = {path_string(kit / (std::string("gba_recompile") + kExe))};
    if (cart) {
        recompile.insert(recompile.end(),
                         {"--rom", source_path, "--config",
                          paths.config, "--max-functions",
                          "65536", "--codegen-shards", std::to_string(shards)});
    } else {
        recompile.insert(recompile.end(), {"--bios", source_path, "--config",
                                           path_string(kit / "gba_bios.toml")});
    }
    recompile.insert(recompile.end(), {"--out", path_string(gen)});
    const fs::path recompile_log = work / "recompile.log";
    int rc = 0;
    for (;;) {
        const ToolRun run = run_tool(recompile, recompile_log);
        rc = run.code;
        // Its output can't be trusted to name a refusal the way zig's does.
        if (!run.os_error) break;
        const Refusal why = find_refusal(run, recompile_log);
        if (!retry.again(log, "gba_recompile", why))
            return refused("Recompiling failed", "gba_recompile", why);
    }
    retry.progressed();
    append_file(log, recompile_log, "gba_recompile");
    if (rc != 0) {
        err = std::string(hb_text("Recompiling failed")) + " (" + std::to_string(rc) + "): " +
              tail_lines(recompile_log, 3);
        fs::remove_all(work, ec);
        return false;
    }
    }

    // 2. Compile every source, several at once, biggest first.
    struct Job {
        fs::path source;
        fs::path object;
        uintmax_t size = 0;
        std::vector<std::string> extra;
    };
    std::vector<Job> jobs;
    for (const auto& entry : fs::directory_iterator(gen, ec)) {
        if (entry.path().extension() != ".cpp") continue;
        Job j;
        j.source = entry.path();
        j.object = work / (entry.path().stem().string() + ".o");
        j.size = entry.file_size(ec);
        jobs.push_back(j);
    }
    {
        Job glue;
        glue.source = kit / "sdk" / "module_glue.cpp";
        glue.object = work / "module_glue.o";
        glue.size = 1;
        glue.extra = {cart ? "-DGBARECOMP_MODULE_CART" : "-DGBARECOMP_MODULE_BIOS",
                      "-DGBARECOMP_MODULE_SOURCE_SHA1=\"" + sha1 + "\""};
        jobs.push_back(glue);
    }
    std::sort(jobs.begin(), jobs.end(), [](const Job& a, const Job& b) { return a.size > b.size; });
    uintmax_t total = 0;
    for (const auto& j : jobs) total += j.size;

    const std::string zig = path_string(kit / "zig" / (std::string("zig") + kExe));
#if defined(_WIN32)
    const std::string target = "x86_64-windows-gnu";
#elif defined(__APPLE__)
    // Apple Silicon, macOS 14 or later. Zig carries the libSystem stub, so
    // players need no Xcode; the linker ad-hoc signs the dylib.
    const std::string target = "aarch64-macos.14.0";
#else
    const std::string target = "x86_64-linux-gnu.2.27";
#endif
    std::vector<std::string> common = {
        // zig cc turns on UBSan checks below -O2; they would slow the game.
        zig, "c++", "-target", target, "-std=c++20", "-g0", "-w", "-fno-exceptions", "-fno-rtti",
        "-fno-sanitize=all",
        "-I" + path_string(kit / "sdk"), "-I" + path_string(gen)};
#if !defined(_WIN32)
    common.insert(common.end(), {"-fPIC", "-fvisibility=hidden"});
#endif
    if (!cart) common.push_back("-D_start=gbarecomp_bios_reset_start");

    report(0.1f, cart ? "Compiling the game" : "Compiling the BIOS");
    std::atomic<uintmax_t> done_bytes{0};
    std::mutex mutex;
    std::vector<size_t> pending(jobs.size());
    for (size_t i = 0; i < pending.size(); ++i) pending[i] = i;
    // One round, unless the system refuses to start a compiler: then the round
    // stops handing out work, and what is left runs in a gentler one.
    for (int round = 1; !pending.empty(); ++round) {
        std::atomic<size_t> next{0};
        std::atomic<bool> failed{false};
        std::atomic<bool> stopped{false};
        bool any_done = false;
        std::string first_error;
        std::vector<size_t> left;
        Refusal why;
        std::string why_source;
        auto worker = [&]() {
            for (;;) {
                if (failed || stopped) return;
                const size_t at = next.fetch_add(1);
                if (at >= pending.size()) return;
                const Job& j = jobs[pending[at]];
                std::vector<std::string> argv = common;
                // Same optimisation as Hyperbolic's own build of this code.
                const bool code = j.source.stem().string().rfind("recompiled", 0) == 0 ||
                                  j.source.stem().string().rfind("bios_recompiled", 0) == 0;
                argv.push_back(code ? "-O1" : "-O2");
                argv.insert(argv.end(), j.extra.begin(), j.extra.end());
                argv.insert(argv.end(), {"-c", path_string(j.source), "-o", path_string(j.object)});
                // A log of its own per round: on Windows a compiler still running
                // can hold the last one open.
                const fs::path jlog = work / (j.source.stem().string() + "." + std::to_string(round) + ".log");
                const ToolRun run = run_tool(argv, jlog);
                const Refusal refusal = find_refusal(run, jlog);
                std::lock_guard<std::mutex> lock(mutex);
                append_file(log, jlog, j.source.filename().string());
                if (refusal.refused) {
                    left.push_back(pending[at]);
                    if (!stopped) {
                        why = refusal;
                        why_source = j.source.filename().string();
                    }
                    stopped = true;
                    return;
                }
                if (run.code != 0) {
                    if (!failed) first_error = j.source.filename().string() + ": " + tail_lines(jlog, 3);
                    failed = true;
                    return;
                }
                any_done = true;
                done_bytes += j.size;
                if (progress)
                    progress(0.1f + 0.8f * static_cast<float>(done_bytes) / static_cast<float>(total),
                             hb_text(cart ? "Compiling the game" : "Compiling the BIOS"));
            }
        };
        const unsigned parallel =
            std::min<unsigned>(retry.parallel(cores), static_cast<unsigned>(pending.size()));
        log << "compiling " << pending.size() << " sources, " << parallel << " at once" << std::endl;
        std::vector<std::thread> threads;
        for (unsigned t = 0; t < parallel; ++t) threads.emplace_back(worker);
        for (auto& t : threads) t.join();
        if (failed) {
            err = std::string(hb_text("Compiling failed")) + ": " + first_error;
            fs::remove_all(work, ec);
            return false;
        }
        if (any_done) retry.progressed();
        for (size_t at = next; at < pending.size(); ++at) left.push_back(pending[at]);
        pending = left;
        if (!pending.empty() && !retry.again(log, why_source, why))
            return refused("Compiling failed", why_source, why);
    }
    retry.progressed();

    // 3. Link the module, then swap it in.
    report(0.92f, "Linking");
    fs::path temp = module;
    temp += ".new";
    std::vector<std::string> link = {zig, "c++", "-target", target, "-shared", "-nostdlib++",
                                     "-O2", "-fno-sanitize=all", "-o", path_string(temp)};
#if defined(__APPLE__)
    // ld64-style: every symbol must resolve inside the module or libSystem
    // (host calls go through gbarecomp_module_host); dyld binds eagerly anyway.
    link.push_back("-Wl,-install_name,@rpath/" + module_stem(paths, which) + kLib);
#elif !defined(_WIN32)
    link.push_back("-Wl,-z,now");
#endif
    for (const auto& j : jobs) link.push_back(path_string(j.object));
    const fs::path link_log = work / "link.log";
    int link_rc = 0;
    for (;;) {
        // Zig keeps what it finished in its cache, so each try has less to do.
        const ToolRun run = run_tool(link, link_log);
        link_rc = run.code;
        append_file(log, link_log, "link");
        const Refusal why = find_refusal(run, link_log);
        if (!why.refused) break;
        if (!retry.again(log, "link", why)) return refused("Linking failed", "link", why);
    }
    if (link_rc != 0 || !fs::exists(temp, ec)) {
        err = std::string(hb_text("Linking failed")) + ": " + tail_lines(link_log, 3);
        fs::remove_all(work, ec);
        return false;
    }
    fs::remove(module, ec);
    fs::remove(stamp, ec);
    fs::rename(temp, module, ec);
    if (ec) {
        err = "could not write " + path_string(module) + ": " + ec.message();
        fs::remove_all(work, ec);
        return false;
    }
    // The Windows linker leaves an import library and debug info beside the
    // DLL; nothing uses them.
    for (const auto& entry : fs::directory_iterator(out, ec)) {
        const auto ext = entry.path().extension();
        if (ext == ".lib" || ext == ".pdb") fs::remove(entry.path(), ec);
    }
    {
        std::ofstream s(stamp, std::ios::binary);
        s << stamp_text(paths, which, sha1);
    }
    fs::remove_all(work, ec);
    report(1.0f, "Done");
    log << "==== done\n";
    return true;
}

}  // namespace

bool hb_build_module(const HbBuildPaths& paths, HbModule which, const std::string& source_path,
                     const std::string& sha1, const HbProgress& progress, std::string* error,
                     bool* blocked) {
    return build_module(paths, which, source_path, sha1, progress, error, false, blocked);
}

std::string hb_kit_selftest(const HbBuildPaths& paths, std::string* error) {
    HbBuildPaths p = paths;
    p.game_id = "selftest";
    p.out_dir = path_string(fs::u8path(paths.out_dir) / "selftest");
    std::error_code ec;
    fs::remove_all(fs::u8path(p.out_dir), ec);
    if (!build_module(p, HbModule::Cart, std::string(), "selftest", nullptr, error, true, nullptr))
        return {};
    return hb_module_path(p, HbModule::Cart);
}
