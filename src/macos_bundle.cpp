// Hyperbolic on macOS: run a Hyperbolic.app from a writable data folder (see macos_bundle.h).
//
// Hyperbolic keeps saves, settings, mods, logs and the game built from the
// player's ROM (native/) next to its program, the same portable layout as the
// Windows zip. A signed .app must not change, so, like the Linux AppImage
// (packaging/linux/AppRun), the program runs from a data folder:
//
//   $HYPERBOLIC_HOME, else $RECOMPLAUNCHER_DATA (RecompLauncher's folder for
//   this game), else Hyperbolic-data next to the .app when an empty
//   portable.txt sits beside it, else ~/Library/Application Support/Hyperbolic
//
// Shipped files are copied there when the app is a different build; roms/,
// bios/, saves/, logs/, native/, *.ini, *.cfg and mods/state.toml are never
// touched. The game kit and HQx stay in the bundle.
#include "macos_bundle.h"

#if defined(__APPLE__)

#include <algorithm>
#include <mach-o/dyld.h>
#include <sys/xattr.h>
#include <unistd.h>

#include <climits>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

namespace fs = std::filesystem;

namespace {

std::string read_all(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

fs::path pick_data_folder(const fs::path& app) {
    for (const char* name : {"HYPERBOLIC_HOME", "RECOMPLAUNCHER_DATA"}) {
        const char* v = std::getenv(name);
        if (v && v[0]) return fs::path(v);
    }
    std::error_code ec;
    if (fs::exists(app.parent_path() / "portable.txt", ec))
        return app.parent_path() / "Hyperbolic-data";
    const char* home = std::getenv("HOME");
    return fs::path(home && home[0] ? home : "/tmp") / "Library" / "Application Support" /
           "Hyperbolic";
}

// Copies a file or a folder tree from the bundle into the data folder, owner-
// writable. Not fs::copy(recursive): it keeps the bundle's modes, so from a
// read-only app (installed by another user, or locked) a copied folder would
// come out read-only and refuse its own contents, and the next update could
// not overwrite a copied file.
bool copy_writable(const fs::path& from, const fs::path& to) {
    std::error_code ec;
    const auto put_file = [&](const fs::path& src, const fs::path& dst) {
        if (fs::exists(dst, ec))
            fs::permissions(dst, fs::perms::owner_write, fs::perm_options::add, ec);
        ec.clear();
        fs::copy_file(src, dst, fs::copy_options::overwrite_existing, ec);
        if (!ec) fs::permissions(dst, fs::perms::owner_write, fs::perm_options::add, ec);
    };
    if (!fs::is_directory(from, ec)) {
        put_file(from, to);
        return !ec;
    }
    fs::create_directories(to, ec);
    fs::permissions(to, fs::perms::owner_all, fs::perm_options::add, ec);
    for (auto it = fs::recursive_directory_iterator(from, ec);
         !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        const fs::path dst = to / fs::relative(it->path(), from, ec);
        if (ec) break;
        if (it->is_symlink(ec)) {
            fs::remove(dst, ec);
            fs::copy_symlink(it->path(), dst, ec);
        } else if (it->is_directory(ec)) {
            fs::create_directories(dst, ec);
            fs::permissions(dst, fs::perms::owner_all, fs::perm_options::add, ec);
        } else {
            put_file(it->path(), dst);
        }
    }
    return !ec;
}

// Copies what the app ships into the data folder, once per build.
void sync_shipped_files(const fs::path& resources, const fs::path& data) {
    std::error_code ec;
    const std::string stamp = read_all(resources / ".build-stamp");
    if (!stamp.empty() && read_all(data / ".build-stamp") == stamp) return;

    // Replace the mod packages the app ships, and only those: packages the player
    // added stay. The list says what earlier versions put there, so a preloaded
    // mod that is no longer shipped goes too. Each line is ID/VERSION: another
    // version of the same mod is the player's.
    const fs::path shipped = resources / "mods" / "packages", list = data / "mods" / ".shipped";
    std::string names = read_all(list), now;
    for (auto it = fs::directory_iterator(shipped, ec); !ec && it != fs::directory_iterator(); it.increment(ec))
        for (auto v = fs::directory_iterator(it->path(), ec); !ec && v != fs::directory_iterator(); v.increment(ec))
            now += it->path().filename().string() + "/" + v->path().filename().string() + "\n";
    names += "\n" + now;
    for (std::size_t at = 0; at < names.size();) {
        const std::size_t end = std::min(names.find('\n', at), names.size());
        const std::string name = names.substr(at, end - at);
        const std::size_t slash = name.find('/');
        if (slash != std::string::npos && slash > 0 && slash + 1 < name.size() && name[0] != '.' &&
            name[slash + 1] != '.' && name.find('/', slash + 1) == std::string::npos)
            fs::remove_all(data / "mods" / "packages" / name, ec);
        at = end + 1;
    }
    bool ok = true;
    for (const char* item : {"assets", "games", "third-party", "licenses",
                             "recomplauncher.json", "README.txt", "THIRD_PARTY_NOTICES.md"}) {
        const fs::path from = resources / item;
        if (fs::exists(from, ec)) ok = copy_writable(from, data / item) && ok;
    }
    if (fs::exists(resources / "mods" / "packages", ec)) {
        fs::create_directories(data / "mods", ec);
        ok = copy_writable(resources / "mods" / "packages", data / "mods" / "packages") && ok;
        std::ofstream(list, std::ios::binary) << now;
    }
    for (const char* dir : {"roms", "bios", "saves"}) fs::create_directories(data / dir, ec);
    for (const char* hint : {"roms/PUT YOUR ROMS HERE.txt", "bios/PUT YOUR BIOS HERE.txt"}) {
        if (fs::exists(resources / hint, ec)) ok = copy_writable(resources / hint, data / hint) && ok;
    }
    // Only a complete copy is stamped: a failed one is tried again next start.
    if (ok) std::ofstream(data / ".build-stamp", std::ios::binary) << stamp;
    else std::fprintf(stderr, "[hyperbolic] could not copy all of the app's files to %s\n", data.c_str());
}

bool quarantined(const fs::path& p) {
    return getxattr(p.c_str(), "com.apple.quarantine", nullptr, 0, 0, XATTR_NOFOLLOW) >= 0;
}

void clear_quarantine(const fs::path& root) {
    std::error_code ec;
    removexattr(root.c_str(), "com.apple.quarantine", XATTR_NOFOLLOW);
    for (auto it = fs::recursive_directory_iterator(root, ec);
         !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
        removexattr(it->path().c_str(), "com.apple.quarantine", XATTR_NOFOLLOW);
}

// The game kit to run. The player approves Hyperbolic once, but macOS holds
// every quarantined tool Hyperbolic starts on a prompt with no window (zig
// never returns). The kit's flag is cleared in place when the app's folder is
// writable; an app opened where it was downloaded runs from a read-only
// translocated copy instead, so the kit is copied into the data folder (once
// per build) and run from there.
fs::path usable_kit(const fs::path& kit, const fs::path& data, const std::string& stamp) {
    const fs::path zig = kit / "zig" / "zig";
    if (!quarantined(zig)) return kit;
    clear_quarantine(kit);
    if (!quarantined(zig)) return kit;
    std::error_code ec;
    const fs::path copy = data / "gamekit";
    if (read_all(copy / ".build-stamp") != stamp || quarantined(copy / "zig" / "zig")) {
        fs::remove_all(copy, ec);
        if (!copy_writable(kit, copy)) {
            std::fprintf(stderr, "[hyperbolic] cannot copy the game kit to %s\n", copy.c_str());
            return kit;
        }
        clear_quarantine(copy);
        std::ofstream(copy / ".build-stamp", std::ios::binary) << stamp;
    }
    std::fprintf(stderr, "[hyperbolic] the app is quarantined and read-only (opened where it was "
                         "downloaded?): running the game kit from %s\n", copy.c_str());
    return copy;
}

}  // namespace

std::string hyperbolic_macos_executable_path() {
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::vector<char> buf(size + 1, '\0');
    if (_NSGetExecutablePath(buf.data(), &size) != 0) return {};
    char real[PATH_MAX];
    return realpath(buf.data(), real) ? std::string(real) : std::string(buf.data());
}

std::string hyperbolic_macos_enter_data_folder() {
    const fs::path exe = hyperbolic_macos_executable_path();
    const fs::path macos = exe.parent_path();
    const fs::path contents = macos.parent_path();
    if (exe.empty() || macos.filename() != "MacOS" || contents.filename() != "Contents")
        return {};
    const fs::path resources = contents / "Resources";
    const fs::path app = contents.parent_path();

    const fs::path data = pick_data_folder(app);
    std::error_code ec;
    fs::create_directories(data, ec);
    if (ec) {
        std::fprintf(stderr, "[hyperbolic] cannot create the data folder %s: %s\n",
                     data.c_str(), ec.message().c_str());
        return {};
    }
    sync_shipped_files(resources, data);
    // The picker starts this program again for each game: the copy must land
    // in this same folder even if what chose it (a portable.txt, a launcher's
    // variable) changes in between.
    setenv("HYPERBOLIC_HOME", data.c_str(), 1);

    // The game kit runs from the bundle; only what it builds lands in native/.
    if (!std::getenv("HYPERBOLIC_KIT_DIR")) {
        const fs::path kit = fs::exists(resources / "gamekit", ec) ? resources / "gamekit"
                                                                   : macos / "gamekit";
        const fs::path use = usable_kit(kit, data, read_all(resources / ".build-stamp"));
        setenv("HYPERBOLIC_KIT_DIR", use.c_str(), 1);
    }
    // A relative --game path still means the folder Hyperbolic was started from.
    if (!std::getenv("HYPERBOLIC_CALLER_CWD")) {
        char cwd[PATH_MAX];
        if (getcwd(cwd, sizeof(cwd))) setenv("HYPERBOLIC_CALLER_CWD", cwd, 1);
    }
    if (chdir(data.c_str()) != 0) {
        std::fprintf(stderr, "[hyperbolic] cannot enter the data folder %s\n", data.c_str());
        return {};
    }
    return (data / "Hyperbolic").string();
}

#else

std::string hyperbolic_macos_enter_data_folder() { return {}; }
std::string hyperbolic_macos_executable_path() { return {}; }

#endif
