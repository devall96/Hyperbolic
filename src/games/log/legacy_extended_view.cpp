#include "legacy_extended_view.h"

#include <algorithm>
#include <iterator>
#include <cstddef>
#include <cstdint>
#include <cstdio>

#include "gba_bus.h"
#include "gba_ppu.h"
#include "runtime_bus_bridge.h"

extern "C" unsigned g_ws_active;
extern "C" unsigned g_ws_extra_left;
extern "C" unsigned g_ws_extra_right;

namespace legacy {
namespace {

// (Hyperbolic change: the field code below reads the game's complete map
// instead of only the loaded part, and frames the view at the map's edges.)
//
// A map is a grid of authored 30x20-tile screens. Its descriptor (pointer at
// 0x03000600) starts with the grid's columns and rows as halfwords and holds,
// from +0x20, one table of ROM pointers per plane, row by row; a null pointer
// is an empty screen. The game copies the 2x2 screens around its camera into
// EWRAM (column and row of the first at 0x03004638) and swaps them whenever
// the camera crosses a screen border. Those copies are preferred, since the
// game may have changed them; every other screen comes from the ROM. Sampling
// only the copies left the margins empty near each border.
constexpr std::uint32_t kMapPointer = 0x03000600u;
constexpr std::uint32_t kCamera = 0x03000608u;
constexpr std::uint32_t kLoadedWindow = 0x03004634u;
constexpr int kMaxMapScreens = 64;
constexpr std::uint32_t kFieldSources[4] = {
    0u, 0x02000000u, 0x020012C0u, 0x02002580u,
};
constexpr int kScreenTilesWide = 30;
constexpr int kScreenTilesHigh = 20;
constexpr std::uint32_t kScreenBytes = 0x4B0u;

struct Map {
    std::uint32_t planes[4] = {};
    int columns = 0, rows = 0;
    int loaded_column = 0, loaded_row = 0;
    int loaded_columns = 0, loaded_rows = 0;
};

struct FieldFrame {
    gba::GbaBus* bus = nullptr;
    int last_y = -1;
    int camera_x = 0;
    int camera_y = 0;
    bool valid = false;
    int shift = 0;
    Map map;
};

FieldFrame g_field;

gba::GbaBus* active_bus() {
    return gbarecomp::active_bus();
}

std::uint16_t ewram16(gba::GbaBus* bus, std::uint32_t address) {
    if (!bus || address < 0x02000000u || address + 1u >= 0x02040000u)
        return 0;
    const std::uint8_t* p = bus->ewram_ptr() + address - 0x02000000u;
    return static_cast<std::uint16_t>(p[0]) |
        static_cast<std::uint16_t>(p[1] << 8);
}

std::uint32_t le(const std::uint8_t* p, unsigned bytes) {
    std::uint32_t value = 0;
    for (unsigned i = 0; i < bytes; ++i)
        value |= static_cast<std::uint32_t>(p[i]) << (8u * i);
    return value;
}

std::uint32_t iwram(gba::GbaBus* bus, std::uint32_t address, unsigned bytes) {
    return le(bus->iwram_ptr() + address - 0x03000000u, bytes);
}

int iwram_s16(gba::GbaBus* bus, std::uint32_t address) {
    return static_cast<std::int16_t>(iwram(bus, address, 2u));
}

// `bytes` readable bytes at a ROM address, or null.
const std::uint8_t* rom_at(gba::GbaBus* bus, std::uint32_t address,
                           std::size_t bytes) {
    if (address < 0x08000000u) return nullptr;
    const std::size_t offset = address - 0x08000000u;
    if (offset > bus->rom_size() || bytes > bus->rom_size() - offset) return nullptr;
    return bus->rom_ptr() + offset;
}

bool read_map(gba::GbaBus* bus, Map* map) {
    if (!bus) return false;
    const std::uint8_t* head = rom_at(bus, iwram(bus, kMapPointer, 4u), 0x2Cu);
    if (!head) return false;
    map->columns = static_cast<std::int16_t>(le(head, 2u));
    map->rows = static_cast<std::int16_t>(le(head + 2, 2u));
    if (map->columns < 1 || map->columns > kMaxMapScreens ||
        map->rows < 1 || map->rows > kMaxMapScreens ||
        // The same size again in tiles: a cheap check that this is a map.
        le(head + 4, 2u) != static_cast<unsigned>(map->columns * kScreenTilesWide) ||
        le(head + 6, 2u) != static_cast<unsigned>(map->rows * kScreenTilesHigh)) {
        return false;
    }
    const std::size_t table =
        static_cast<std::size_t>(map->columns) * map->rows * 4u;
    for (unsigned plane = 0; plane < 3u; ++plane) {
        map->planes[plane + 1u] = le(head + 0x20 + plane * 4u, 4u);
        if (!rom_at(bus, map->planes[plane + 1u], table)) return false;
    }
    map->loaded_columns = static_cast<int>(iwram(bus, kLoadedWindow, 1u));
    map->loaded_rows = static_cast<int>(iwram(bus, kLoadedWindow + 1u, 1u));
    map->loaded_column = iwram_s16(bus, kLoadedWindow + 4u);
    map->loaded_row = iwram_s16(bus, kLoadedWindow + 6u);
    return true;
}

// How far the native picture moves inside the wide one so that the view stays
// on the map. Zero wherever the map continues on both sides.
int view_shift(const Map& map, int camera_x) {
    const int left = static_cast<int>(g_ws_extra_left);
    const int right = static_cast<int>(g_ws_extra_right);
    const int minimum = left - camera_x;
    const int maximum = map.columns * kScreenTilesWide * 8 - 240 - right - camera_x;
    if (minimum > maximum) return 0;
    if (minimum > 0) return minimum;
    return maximum < 0 ? maximum : 0;
}

bool is_overworld(gba::GbaBus* bus) {
    if (!bus) return false;
    const std::uint16_t dispcnt = bus->io().read16(0x000u);
    if ((dispcnt & 0x1FC7u) != 0x1F40u)
        return false;

    // The standalone game assigns the HUD to BG0/screen block 28 and the
    // three scrolling world planes to consecutive blocks 29..31.
    for (int bg = 0; bg < 4; ++bg) {
        const std::uint16_t cnt =
            bus->io().read16(0x008u + static_cast<std::uint32_t>(bg * 2));
        if (((cnt >> 8) & 0x1Fu) != static_cast<unsigned>(28 + bg) ||
            ((cnt >> 14) & 3u) != 0u) {
            return false;
        }
    }
    return true;
}

// Outside the map: false.
bool field_entry(gba::GbaBus* bus, const Map& map, int bg,
                 int tile_x, int tile_y, std::uint16_t* out) {
    if (bg < 1 || bg > 3 || tile_x < 0 || tile_y < 0) return false;
    const int column = tile_x / kScreenTilesWide;
    const int row = tile_y / kScreenTilesHigh;
    if (column >= map.columns || row >= map.rows) return false;
    const std::uint32_t offset = static_cast<std::uint32_t>(
        ((tile_y % kScreenTilesHigh) * kScreenTilesWide +
         tile_x % kScreenTilesWide) * 2);

    const int x = column - map.loaded_column;
    const int y = row - map.loaded_row;
    if (x >= 0 && x < std::min(map.loaded_columns, 2) &&
        y >= 0 && y < std::min(map.loaded_rows, 2)) {
        *out = ewram16(bus, kFieldSources[bg] +
            static_cast<std::uint32_t>(y * 2 + x) * kScreenBytes + offset);
        return true;
    }
    const std::uint8_t* slot = rom_at(bus, map.planes[bg] +
        static_cast<std::uint32_t>(row * map.columns + column) * 4u, 4u);
    if (!slot) return false;
    const std::uint32_t screen = le(slot, 4u);
    if (screen == 0u) {
        *out = 0u;
        return true;
    }
    const std::uint8_t* tiles = rom_at(bus, screen, kScreenBytes);
    if (!tiles) return false;
    *out = static_cast<std::uint16_t>(le(tiles + offset, 2u));
    return true;
}

// When the game goes to another map it sets the pointer first and copies the
// screens a frame later. Until then its copies are the old place's, and the rest
// of the picture would come from the new one.
bool copies_belong_to_map(gba::GbaBus* bus, const Map& map) {
    int same = 0, compared = 0;
    for (int tile = 0; tile < kScreenTilesWide * kScreenTilesHigh; tile += 13) {
        const int column = map.loaded_column, row = map.loaded_row;
        if (column < 0 || column >= map.columns || row < 0 || row >= map.rows) return false;
        const std::uint8_t* slot = rom_at(bus, map.planes[3] +
            static_cast<std::uint32_t>(row * map.columns + column) * 4u, 4u);
        const std::uint8_t* tiles = slot ? rom_at(bus, le(slot, 4u), kScreenBytes) : nullptr;
        if (!tiles) return true;   // an empty screen says nothing
        ++compared;
        same += ewram16(bus, kFieldSources[3] + static_cast<std::uint32_t>(tile * 2)) ==
            le(tiles + tile * 2, 2u);
    }
    return same * 2 >= compared;
}

// The game unpacks a screen's graphics when the camera comes near it, later than
// the wide view shows it. Until then its tiles are blank and the white backdrop
// shines through.
bool tile_is_blank(const gba::GbaBus* bus, std::uint16_t entry, unsigned control) {
    if ((entry & 0x03FFu) == 0u) return false;   // empty on purpose
    const std::uint32_t bytes = (control & 0x80u) ? 64u : 32u;
    const std::uint32_t at = ((control >> 2) & 3u) * 0x4000u + (entry & 0x03FFu) * bytes;
    if (at + bytes > 0x10000u) return false;
    const std::uint8_t* tile = bus->vram_ptr() + at;
    return std::all_of(tile, tile + bytes, [](std::uint8_t pixel) { return pixel == 0u; });
}

std::uint16_t hardware_entry(
    gba::GbaBus* bus, int bg, int hardware_x, int screen_y) {
    const std::uint16_t cnt =
        bus->io().read16(0x008u + static_cast<std::uint32_t>(bg * 2));
    const std::uint32_t vram_base =
        static_cast<std::uint32_t>((cnt >> 8) & 0x1Fu) * 0x800u;
    const int hofs = bus->io().read16(
        0x010u + static_cast<std::uint32_t>(bg * 4)) & 0xFF;
    const int vofs = bus->io().read16(
        0x012u + static_cast<std::uint32_t>(bg * 4)) & 0xFF;
    const int tile_x = ((hardware_x + hofs) & 0xFF) >> 3;
    const int tile_y = ((screen_y + vofs) & 0xFF) >> 3;
    const std::uint32_t offset =
        static_cast<std::uint32_t>((tile_y * 32 + tile_x) * 2);
    const std::uint8_t* vram = bus->vram_ptr();
    return static_cast<std::uint16_t>(vram[vram_base + offset]) |
        static_cast<std::uint16_t>(vram[vram_base + offset + 1u] << 8);
}

void resolve_field_camera(gba::GbaBus* bus, int screen_y) {
    const bool new_frame =
        g_field.bus != bus || screen_y < g_field.last_y;
    g_field.bus = bus;
    g_field.last_y = screen_y;
    if (!new_frame) return;

    g_field.valid = false;
    g_field.shift = 0;
    Map map;
    if (!g_ws_active || !is_overworld(bus) || !read_map(bus, &map) ||
        !copies_belong_to_map(bus, map)) return;

    // The scroll registers hold what this picture shows, but only their low
    // eight bits matter to the 256-pixel ring. The game's camera supplies the
    // rest; it can already be a step ahead, so take the nearest match.
    const auto nearest = [](int camera, int scroll) {
        return camera + static_cast<std::int8_t>(
            static_cast<std::uint8_t>(scroll - camera));
    };
    const int camera_x = nearest(iwram_s16(bus, kCamera), bus->io().read16(0x014u));
    const int camera_y = nearest(iwram_s16(bus, kCamera + 2u), bus->io().read16(0x016u));

    // Draw margins only while the map agrees with what is on the screen.
    constexpr int probes_x[] = {4, 44, 84, 124, 164, 204, 236};
    constexpr int probes_y[] = {4, 36, 68, 100, 132, 156};
    int score = 0;
    int probes = 0;
    for (int y : probes_y) {
        for (int x : probes_x) {
            for (int bg = 1; bg <= 3; ++bg) {
                std::uint16_t entry = 0;
                ++probes;
                if (camera_x + x >= 0 && camera_y + y >= 0 &&
                    field_entry(bus, map, bg, (camera_x + x) >> 3,
                                (camera_y + y) >> 3, &entry) &&
                    entry == hardware_entry(bus, bg, x, y)) {
                    ++score;
                }
            }
        }
    }
    if (score >= probes * 3 / 4) {
        g_field.map = map;
        g_field.camera_x = camera_x;
        g_field.camera_y = camera_y;
        g_field.shift = view_shift(map, camera_x);
        g_field.valid = true;
    }
}

// While Goku flies, a counter takes the place of the health bar: a little ball,
// 16x16 at native X=6, and beside it a box with the points left, drawn on BG0
// like the text boxes. Both go to the corner of the wide view.
constexpr int kCounterColumns = 88;   // the box ends before this native column
constexpr int kCounterRows = 32;
bool is_flight_ball(std::uint16_t attr0, std::uint16_t attr1, std::uint16_t attr2) {
    return (attr0 & 0xFF00u) == 0x0000u && ((attr0 & 0xFFu) <= 12u || (attr0 & 0xFFu) >= 224u) &&
        attr1 == 0x4006u && ((attr2 >> 10) & 3u) == 1u;
}
bool flight_counter_shown(const gba::GbaBus* bus) {
    // Not while a text box reaches up here: beside the counter BG0 is empty.
    const std::uint8_t* text = bus->vram_ptr() + 28u * 0x800u;
    for (int row = 0; row < kCounterRows / 8; ++row)
        for (int column = kCounterColumns / 8; column < 30; ++column) {
            const std::uint8_t* entry = text + (row * 32 + column) * 2;
            if (entry[0] != text[29 * 2] || entry[1] != text[29 * 2 + 1]) return false;
        }
    const std::uint8_t* oam = bus->oam_ptr();
    for (unsigned slot = 0; slot < 8u; ++slot) {
        const std::uint8_t* entry = oam + slot * 8u;
        if (is_flight_ball(static_cast<std::uint16_t>(entry[0] | (entry[1] << 8)),
                           static_cast<std::uint16_t>(entry[2] | (entry[3] << 8)),
                           static_cast<std::uint16_t>(entry[4] | (entry[5] << 8)))) return true;
    }
    return false;
}

// Moves the three field planes together at the map's edges. BG0 (text boxes)
// stays centred, except for the flight counter, which goes to the corner.
extern "C" int legacy_bg_x_provider(
    int bg, int output_x, int screen_y, int* out_hardware_x) {
    gba::GbaBus* bus = active_bus();
    if (!out_hardware_x || bg < 0 || bg > 3) return 0;
    if (bg == 0) {
        static int line = -1;
        static bool counter = false;
        if (screen_y >= kCounterRows) return 0;
        if (output_x == 0 || line != screen_y) {
            line = screen_y;
            counter = bus && g_ws_active && is_overworld(bus) && flight_counter_shown(bus);
        }
        if (!counter || g_ws_extra_left == 0u) return 0;
        const int x = output_x - static_cast<int>(g_ws_extra_left);
        if (output_x < kCounterColumns) {
            *out_hardware_x = output_x;
            return 1;
        }
        return x >= 0 && x < kCounterColumns ? -1 : 0;
    }
    resolve_field_camera(bus, screen_y);
    if (!g_field.valid || g_field.shift == 0) return 0;
    *out_hardware_x =
        output_x - static_cast<int>(g_ws_extra_left) + g_field.shift;
    return 1;
}

extern "C" int legacy_tilemap_provider(
    int bg, int hardware_x, int screen_y, std::uint16_t* out_entry) {
    gba::GbaBus* bus = active_bus();
    if (!out_entry || !g_ws_active || bg < 1 || bg > 3 || !is_overworld(bus)) {
        return hardware_x >= 0 && hardware_x < 240
            ? gba::kWsTilemapKeepWrapped : gba::kWsTilemapUnavailable;
    }
    resolve_field_camera(bus, screen_y);
    // The first original column, too (g_ws_tilemap_first_column).
    const int otherwise = hardware_x >= 0 && hardware_x < 240
        ? gba::kWsTilemapKeepWrapped : gba::kWsTilemapUnavailable;
    if (!g_field.valid) return otherwise;

    const int world_x = g_field.camera_x + hardware_x;
    const int world_y = g_field.camera_y + screen_y;
    if (world_x < 0 || world_y < 0 ||
        !field_entry(bus, g_field.map, bg, world_x >> 3, world_y >> 3, out_entry)) {
        return otherwise;
    }
    // The ground under everything: carry on what lies nearer to the original
    // picture until the right piece is there.
    if (bg == 3) {
        const unsigned control = bus->io().read16(0x00Eu);
        static int asked_x = -1, asked_y = -1, asked_line = -1;
        static std::uint16_t asked_entry = 0, answer = 0;
        const bool known = asked_x == (world_x >> 3) && asked_y == (world_y >> 3) &&
            asked_line == screen_y && asked_entry == *out_entry;
        if (known) {
            *out_entry = answer;
            return gba::kWsTilemapReplace;
        }
        asked_x = world_x >> 3;
        asked_y = world_y >> 3;
        asked_line = screen_y;
        asked_entry = *out_entry;
        if (tile_is_blank(bus, *out_entry, control)) {
            const int step = hardware_x < 120 ? 1 : -1;
            for (int away = 1; away <= 60; ++away) {
                std::uint16_t near = 0;
                if (!field_entry(bus, g_field.map, bg, (world_x >> 3) + step * away,
                                 world_y >> 3, &near)) break;
                if ((near & 0x03FFu) != 0u && !tile_is_blank(bus, near, control)) {
                    *out_entry = near;
                    break;
                }
            }
        }
        answer = *out_entry;
    }
    return gba::kWsTilemapReplace;
}

// The health/energy group at the top left: four pieces at one height, priority 1.
// The game changes their tiles and palettes as it needs room for other things
// (the middle ones lost palette 14 after an item was picked up), so only the
// complete group in its places counts.
bool is_status_group_piece(const gba::GbaBus* bus, std::uint16_t attr0,
                           std::uint16_t attr1, std::uint16_t attr2) {
    struct Piece { std::uint16_t shape, attr1; };
    static constexpr Piece kPieces[] = {
        {0x0000u, 0x4008u}, {0x0000u, 0x4018u}, {0x4000u, 0x8028u}, {0x0000u, 0x4048u}};
    const unsigned y = attr0 & 0xFFu;
    const auto matches = [y](const Piece& piece, unsigned a0, unsigned a1, unsigned a2) {
        return a0 == (piece.shape | y) && a1 == piece.attr1 && ((a2 >> 10) & 3u) == 1u;
    };
    if (y > 8u && y < 224u) return false;
    if (std::none_of(std::begin(kPieces), std::end(kPieces), [&](const Piece& piece) {
            return matches(piece, attr0, attr1, attr2); })) return false;
    const std::uint8_t* oam = bus->oam_ptr();
    unsigned found = 0;
    for (unsigned slot = 0; slot < 8u; ++slot) {
        const std::uint8_t* entry = oam + slot * 8u;
        for (unsigned i = 0; i < 4u; ++i)
            if (matches(kPieces[i], entry[0] | (entry[1] << 8), entry[2] | (entry[3] << 8),
                        entry[4] | (entry[5] << 8))) found |= 1u << i;
    }
    return found == 15u;
}

extern "C" int legacy_hud_obj_x_provider(
    int oam_index, std::uint16_t attr0, std::uint16_t attr1,
    std::uint16_t attr2, int* out_x) {
    gba::GbaBus* bus = active_bus();
    if (!out_x || !g_ws_active || !is_overworld(bus)) return 0;

    const int x = attr1 & 0x1FFu;
    const int y = attr0 & 0xFFu;

    // The health/energy group at top-left is four pieces at Y=8 (less while it
    // slides out over the top edge) and X=8, 24,
    // 40 and 72, priority 1. In play they are OAM 0..3.
    // During dialogue the speaker's portrait (palette 7, priority 0, at 16,24)
    // takes OAM 0 and the group moves to 1..4 with other tiles, so the group
    // is recognised by its pieces, not by its slots. (Hyperbolic change: the
    // original rule, OAM 0..3 with X<96 and Y<32, pulled the portrait to the
    // screen edge and left the group's last piece behind.)
    // Other slots belong to world actors and props; in particular Bulma uses
    // the high-numbered slots near native X=216 and must remain camera-relative.
    const unsigned priority = (attr2 >> 10) & 3u;
    const unsigned palette = attr2 >> 12;
    if (oam_index >= 0 && oam_index < 8 &&
        (is_status_group_piece(bus, attr0, attr1, attr2) || is_flight_ball(attr0, attr1, attr2))) {
        *out_x = x - static_cast<int>(g_ws_extra_left);
        return 1;
    }

    // The guest emitter preserves all nine OAM X bits, but native hardware
    // interprets 256..511 as a signed off-left coordinate. Widening the
    // clipping rectangle makes 256..(240 + extra_right) valid authored
    // positions in the right margin, so keep those values unsigned. Values
    // above the widened right edge are the ordinary wrapped representation of
    // negative left-margin coordinates and remain signed.
    //
    // The widened clip guarantees that no submitted world OBJ lies in the
    // unused gap between the right and left ranges, making this unambiguous
    // without depending on actor types, OAM slots, or scene-specific tables.
    //
    // At the map's edges world objects move with the field; the speaker's
    // portrait in a dialogue belongs to the text box and stays with it.
    const bool portrait = oam_index == 0 && y == 24 && (x == 16 || x == 192) &&
        (attr0 >> 14) == 0u && (attr1 >> 14) == 2u && priority == 0u && palette == 7u;
    if (portrait) {
        *out_x = x;
        return 1;
    }
    const int shift = g_field.valid ? g_field.shift : 0;
    const int widened_right =
        240 + static_cast<int>(g_ws_extra_right) + shift;
    *out_x = (x <= widened_right ? x : x - 512) - shift;
    return 1;
}

// The standalone engine has two immutable clipping rectangles, both encoded
// as signed halfwords (left, top, right, bottom) = (0, 0, 240, 160):
//
//   0x08011E14: single-piece world sprites (tested by 0x0800AEFC)
//   0x08011E1C: animated/multi-piece sprites (tested by 0x0800AF80)
//
// Keep their vertical bounds faithful. In adaptive view, widen the horizontal
// coordinate space symmetrically; the PPU subsequently adds extra_left when it
// places world OBJ pixels in the extended framebuffer.
extern "C" int legacy_view_rom_read16(
    std::uint32_t address, std::uint16_t original,
    std::uint16_t* out_value) {
    if (!out_value || !g_ws_active ||
        address < 0x08011E14u || address > 0x08011E20u) return 0;
    Map map;
    gba::GbaBus* bus = active_bus();
    const int shift = is_overworld(bus) && read_map(bus, &map)
        ? view_shift(map, iwram_s16(bus, kCamera)) : 0;

    switch (address) {
        case 0x08011E14u:
        case 0x08011E1Cu:
            if (original != 0u) return 0;
            *out_value = static_cast<std::uint16_t>(
                shift - static_cast<std::int32_t>(g_ws_extra_left));
            return 1;
        case 0x08011E18u:
        case 0x08011E20u:
            if (original != 240u) return 0;
            *out_value = static_cast<std::uint16_t>(
                240 + static_cast<std::int32_t>(g_ws_extra_right) + shift);
            return 1;
        default:
            return 0;
    }
}

}  // namespace

bool in_single_screen_room() {
    gba::GbaBus* bus = active_bus();
    Map map;
    return is_overworld(bus) && read_map(bus, &map) && map.columns < 2;
}

// A single-screen room has nothing beside it: it gets the native picture with
// the player's side bars. Two screens already fill the widest view (480 pixels). The rule
// must not look at the current margins, which this answer switches off.
bool has_authored_view() {
    gba::GbaBus* bus = active_bus();
    Map map;
    return is_overworld(bus) && read_map(bus, &map) && map.columns >= 2 &&
        copies_belong_to_map(bus, map);
}

void install_extended_view(std::uint32_t, std::uint32_t) {
    g_field = {};
    gba::g_ws_tilemap_provider = &legacy_tilemap_provider;
    gba::g_ws_authored_margin_layers = 1;
    gba::g_ws_tilemap_first_column = 8;
    gba::g_ws_bg_x_provider = &legacy_bg_x_provider;
    gba::g_ws_bg_x_provider_layers = 0xFu;
    gba::g_ws_obj_attr_x_provider = &legacy_hud_obj_x_provider;
    gba::g_rom_read16_override = &legacy_view_rom_read16;
    std::fprintf(stderr,
        "[legacy:view] authored map grid + edge framing + edge HUD + adaptive "
        "world OBJ clipping enabled\n");
}

}  // namespace legacy
