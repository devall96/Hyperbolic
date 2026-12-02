// Hyperbolic: log file and the checks a --game start makes (see launch_checks.h).
#include "launch_checks.h"

#include "../gbarecomp/src/gba/sha1.h"
#include "mod_runtime.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <io.h>
#else
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace {

bool has_own_output() {
#if defined(_WIN32)
    const HANDLE h = GetStdHandle(STD_ERROR_HANDLE);
    if (h == nullptr || h == INVALID_HANDLE_VALUE) return false;
    return GetFileType(h) != FILE_TYPE_UNKNOWN;
#elif defined(__APPLE__)
    // Opened from Finder (or by a launcher through `open`), the output goes
    // nowhere: keep a log unless Hyperbolic runs in a terminal.
    return isatty(fileno(stderr)) != 0;
#else
    return true;  // Linux: only RecompLauncher starts switch to the file.
#endif
}

bool lower_ext_is(const fs::path& p, const char* ext) {
    std::string e = p.extension().string();
    for (auto& c : e) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return e == ext;
}

std::string find_bios(const std::string& exe_dir) {
    std::error_code ec;
    const fs::path stock = fs::u8path(exe_dir) / "bios" / "gba_bios.bin";
    if (fs::exists(stock, ec)) {
        const auto u8 = stock.u8string();
        return std::string(u8.begin(), u8.end());
    }
    std::ifstream cfg(fs::u8path(exe_dir) / "bios.cfg");   // the picker's remembered choice
    std::string cached;
    if (std::getline(cfg, cached)) {
        while (!cached.empty() && (cached.back() == '\r' || cached.back() == ' ')) cached.pop_back();
        fs::path p = fs::u8path(cached);
        if (p.is_relative()) p = fs::u8path(exe_dir) / p;
        if (!cached.empty() && fs::exists(p, ec)) {
            const auto u8 = p.u8string();
            return std::string(u8.begin(), u8.end());
        }
    }
    return {};
}

int fail(int code, const char* message) {
    std::fprintf(stderr, "[hyperbolic] %s (exit %d)\n", message, code);
    std::fflush(stderr);
    return code;
}

}  // namespace

void hyperbolic_start_log(const std::string& exe_dir) {
    const char* rl = std::getenv("RECOMPLAUNCHER");
    if (has_own_output() && !(rl && rl[0] == '1')) return;
    std::error_code ec;
    const fs::path dir = fs::path(exe_dir) / "logs";
    fs::create_directories(dir, ec);
    if (ec) return;
    // Keep the last five runs.
    for (int i = 3; i >= 0; --i) {
        const fs::path from = dir / (i ? "hyperbolic." + std::to_string(i) + ".log" : "hyperbolic.log");
        const fs::path to = dir / ("hyperbolic." + std::to_string(i + 1) + ".log");
        if (fs::exists(from, ec)) fs::rename(from, to, ec);
    }
    const std::string path = (dir / "hyperbolic.log").string();
    if (!std::freopen(path.c_str(), "w", stdout)) return;
#if defined(_WIN32)
    _dup2(_fileno(stdout), _fileno(stderr));
#else
    dup2(fileno(stdout), fileno(stderr));
#endif
    std::setvbuf(stdout, nullptr, _IOLBF, 4096);
    std::setvbuf(stderr, nullptr, _IONBF, 0);
}

std::string hyperbolic_find_bios(const std::string& exe_dir) { return find_bios(exe_dir); }

bool hyperbolic_is_retail_bios(const std::string& path) {
    std::error_code ec;
    if (path.empty() || fs::file_size(fs::u8path(path), ec) != 16384u || ec) return false;
    return hyperbolic_file_sha1(path) == "300c20df6731a33952ded8c436f7f186d25d3492";
}

std::string hyperbolic_retail_bios(const std::string& exe_dir) {
    const std::string bios = find_bios(exe_dir);
    return hyperbolic_is_retail_bios(bios) ? bios : std::string();
}

void hyperbolic_remember_bios(const std::string& exe_dir, const std::string& path) {
    std::error_code ec;
    const fs::path abs = fs::absolute(fs::u8path(path), ec);
    const auto u8 = (ec ? fs::u8path(path) : abs).u8string();
    std::ofstream out(fs::u8path(exe_dir) / "bios.cfg", std::ios::trunc);
    out << std::string(u8.begin(), u8.end()) << "\n";
}

std::string hyperbolic_file_sha1(const std::string& path) {
    std::ifstream in(fs::u8path(path), std::ios::binary);
    if (!in) return {};
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return gba::sha1(bytes.data(), bytes.size()).hex();
}

int hyperbolic_check_game(std::string& rom_path, const std::string& exe_dir,
                          const HbGame& game, std::string* rom_sha1) {
    std::ifstream in(fs::u8path(rom_path), std::ios::binary);
    if (!in) return fail(kExitRomMissing, "could not open the ROM");
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();

    if (lower_ext_is(fs::u8path(rom_path), ".zip") ||
        (bytes.size() >= 4 && bytes[0] == 'P' && bytes[1] == 'K' && bytes[2] == 3 && bytes[3] == 4)) {
        std::vector<uint8_t> rom;
        std::string name, error;
        if (!gbarecomp::mod_runtime_zip_read_file(bytes, ".gba", rom, &name, &error))
            return fail(kExitZipWithoutRom, ("no usable .gba ROM in the zip: " + error).c_str());
        // Unpack next to the game's other files, so the runtime reads a plain ROM.
        std::error_code ec;
        const fs::path dir = fs::path(exe_dir) / "roms";
        fs::create_directories(dir, ec);
        const fs::path out = dir / fs::u8path(name).filename();
        std::ifstream existing(out, std::ios::binary);
        const std::vector<uint8_t> have((std::istreambuf_iterator<char>(existing)), std::istreambuf_iterator<char>());
        existing.close();
        if (have != rom) {
            std::ofstream file(out, std::ios::binary | std::ios::trunc);
            if (!file.write(reinterpret_cast<const char*>(rom.data()), static_cast<std::streamsize>(rom.size())))
                return fail(kExitRomMissing, "could not unpack the ROM from the zip");
        }
        std::fprintf(stderr, "[hyperbolic] using %s from the zip\n", name.c_str());
        const auto u8 = out.u8string();
        rom_path.assign(u8.begin(), u8.end());
        bytes.swap(rom);
    }

    const std::string sha = gba::sha1(bytes.data(), bytes.size()).hex();
    if (sha != game.sha1) {
        const HbGame* other = hb_game_for_sha1(sha);
        const std::string why = other
            ? std::string("this ROM is ") + other->title + ", not " + game.title
            : std::string("this ROM isn't ") + game.title + " (USA)";
        return fail(kExitWrongRom, why.c_str());
    }
    if (rom_sha1) *rom_sha1 = sha;
    return 0;
}
