#include "legacy2_extended_view.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "gba_bus.h"
#include "gba_ppu.h"
#include "runtime_arm.h"
#include "runtime_bus_bridge.h"

extern "C" unsigned g_ws_active;
extern "C" unsigned g_ws_extra_left;
extern "C" unsigned g_ws_extra_right;

namespace legacy2 {
namespace {

// Legacy II keeps four decoded 32x32-tile chunks per field layer. The cache
// slots rotate as the camera crosses chunk boundaries, so the adjacent bytes
// in EWRAM are not a stable 64x64 authored plane. Resolve each live layer
// object, honor its chunk-owner table, and decode uncached ROM descriptors.
constexpr std::uint32_t kFieldLayerVtable = 0x08023868u;
constexpr std::uint32_t kFieldResourceVtable = 0x080056A1u;
constexpr std::size_t kFieldChunkBytes = 0x800u;
constexpr std::uint32_t kCameraLeft = 0x0300109Cu;
constexpr std::uint32_t kCameraRight = 0x030010A4u;
std::uint32_t g_field_objects[4] = {};
std::unordered_map<
    std::uint32_t, std::array<std::uint8_t, kFieldChunkBytes>>
    g_decoded_chunks;
std::unordered_set<std::uint32_t> g_failed_chunks;
std::unordered_map<std::uint32_t, std::pair<int, int>>
    g_content_x_bounds;
struct FieldEpoch {
    gba::GbaBus* bus = nullptr;
    std::uint64_t frame = 0;
    unsigned long long state = 0;
    std::uint32_t map = 0;
    bool valid = false;
} g_field_epoch;

struct FramingInputs {
    std::array<std::uint32_t, 4> resources{};
    std::array<int, 4> scroll{};
    unsigned left = 0, right = 0;
    bool operator==(const FramingInputs&) const = default;
};
FramingInputs g_framing_inputs;
bool g_framing_valid = false;
int g_framing_shift = 0;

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

std::uint32_t ewram32(gba::GbaBus* bus, std::uint32_t address) {
    return static_cast<std::uint32_t>(ewram16(bus, address)) |
        (static_cast<std::uint32_t>(ewram16(bus, address + 2u)) << 16);
}

std::uint8_t mem8(gba::GbaBus* bus, std::uint32_t address) {
    if (!bus) return 0;
    if (address >= 0x02000000u && address < 0x02040000u)
        return bus->ewram_ptr()[address - 0x02000000u];
    if (address >= 0x08000000u &&
        address - 0x08000000u < bus->rom_size()) {
        return bus->rom_ptr()[address - 0x08000000u];
    }
    return 0;
}

std::uint16_t mem16(gba::GbaBus* bus, std::uint32_t address) {
    return static_cast<std::uint16_t>(mem8(bus, address)) |
        static_cast<std::uint16_t>(mem8(bus, address + 1u) << 8);
}

std::uint32_t mem32(gba::GbaBus* bus, std::uint32_t address) {
    return static_cast<std::uint32_t>(mem16(bus, address)) |
        (static_cast<std::uint32_t>(mem16(bus, address + 2u)) << 16);
}

class FieldBitReader {
public:
    FieldBitReader(gba::GbaBus* bus, std::uint32_t address)
        : bus_(bus), address_(address) {}

    std::uint32_t bits(unsigned count) {
        if (count > 31u) {
            ok_ = false;
            return 0u;
        }
        std::uint32_t value = 0u;
        while (count--)
            value = (value << 1) | bit();
        return value;
    }

    bool ok() const { return ok_; }

private:
    std::uint32_t bit() {
        if (remaining_ == 0u) {
            if (!bus_ || address_ < 0x08000000u ||
                address_ - 0x08000000u + 4u > bus_->rom_size()) {
                ok_ = false;
                return 0u;
            }
            word_ = mem32(bus_, address_);
            address_ += 4u;
            remaining_ = 32u;
        }
        const std::uint32_t value = word_ >> 31;
        word_ <<= 1;
        --remaining_;
        return value;
    }

    gba::GbaBus* bus_ = nullptr;
    std::uint32_t address_ = 0u;
    std::uint32_t word_ = 0u;
    unsigned remaining_ = 0u;
    bool ok_ = true;
};

template <std::size_t kBytes>
bool decode_field_chunk(
    gba::GbaBus* bus, std::uint32_t descriptor,
    std::array<std::uint8_t, kBytes>* out) {
    if (!bus || !out || descriptor < 0x08000000u ||
        descriptor - 0x08000000u + 8u > bus->rom_size())
        return false;

    const std::uint32_t kind = mem32(bus, descriptor);
    const std::uint32_t output_size = mem32(bus, descriptor + 4u);
    if (output_size != kBytes)
        return false;

    if (kind == 0u) {
        if (descriptor - 0x08000000u + 8u + output_size >
            bus->rom_size())
            return false;
        for (std::size_t i = 0; i < out->size(); ++i) {
            (*out)[i] = mem8(bus, descriptor + 8u +
                static_cast<std::uint32_t>(i));
        }
        return true;
    }
    if (kind != 1u && kind != 2u)
        return false;

    FieldBitReader reader(bus, descriptor + 8u);
    std::size_t produced = 0u;
    unsigned distance_bits = 8u;
    unsigned literal_bits = kind;
    std::uint32_t literal_base = 0u;
    std::uint32_t last_distance = 1u;

    auto append = [&](std::uint32_t value) {
        if (produced >= out->size()) return false;
        (*out)[produced++] = static_cast<std::uint8_t>(value);
        return true;
    };
    auto copy = [&](std::uint32_t distance, std::uint32_t length) {
        if (distance == 0u || distance > produced ||
            length > out->size() - produced)
            return false;
        while (length--) {
            (*out)[produced] = (*out)[produced - distance];
            ++produced;
        }
        return true;
    };
    auto gamma = [&]() {
        std::uint32_t value = 1u;
        do {
            value = (value << 1) | reader.bits(1u);
        } while (reader.bits(1u) != 0u && reader.ok());
        return value;
    };

    bool terminated = false;
    for (unsigned commands = 0; commands < 65536u && !terminated;
         ++commands) {
        if (reader.bits(1u) != 0u) {
            if (literal_bits > 24u ||
                !append(reader.bits(literal_bits) + literal_base))
                return false;
            continue;
        }

        if (reader.bits(1u) != 0u) {
            const std::uint32_t code = gamma();
            std::uint32_t distance = 0u;
            std::uint32_t length = 0u;
            if (code == 2u) {
                distance = last_distance;
                length = gamma();
            } else {
                if (distance_bits > 24u || code < 3u)
                    return false;
                distance =
                    reader.bits(distance_bits) +
                    ((code - 3u) << distance_bits);
                last_distance = distance;
                length = gamma();
                if (distance >= 0x10000u)
                    length += 3u;
                else if (distance >= 0x37FFu)
                    length += 2u;
                else if (distance >= 0x027Fu)
                    length += 1u;
                else if (distance <= 0x007Fu)
                    length += 4u;
            }
            if (!copy(distance, length))
                return false;
            continue;
        }

        if (reader.bits(1u) == 0u) {
            const std::uint32_t distance = reader.bits(7u);
            if (distance != 0u) {
                last_distance = distance;
                if (!copy(distance, reader.bits(2u) + 2u))
                    return false;
            } else {
                const unsigned code = reader.bits(2u);
                if (code == 0u) {
                    terminated = true;
                } else {
                    distance_bits = reader.bits(code + 3u);
                }
            }
            continue;
        }

        const int short_code =
            static_cast<int>(reader.bits(4u)) - 1;
        if (short_code == 0) {
            if (!append(0u)) return false;
        } else if (short_code > 0) {
            if (!copy(static_cast<unsigned>(short_code), 1u))
                return false;
        } else if (reader.bits(1u) != 0u) {
            do {
                for (unsigned i = 0; i < 256u; ++i) {
                    if (!append(reader.bits(8u))) return false;
                }
            } while (reader.bits(1u) != 0u && reader.ok());
        } else {
            literal_base = 0u;
            literal_bits = 7u + reader.bits(1u);
            if (literal_bits == 7u)
                literal_base = reader.bits(8u);
        }
        if (!reader.ok())
            return false;
    }
    return reader.ok() && terminated && produced == out->size();
}

const std::uint8_t* decoded_field_chunk(
    gba::GbaBus* bus, std::uint32_t descriptor) {
    const auto found = g_decoded_chunks.find(descriptor);
    if (found != g_decoded_chunks.end())
        return found->second.data();
    if (g_failed_chunks.contains(descriptor))
        return nullptr;

    std::array<std::uint8_t, kFieldChunkBytes> decoded{};
    if (!decode_field_chunk(bus, descriptor, &decoded)) {
        g_failed_chunks.insert(descriptor);
        return nullptr;
    }
    const auto inserted =
        g_decoded_chunks.emplace(descriptor, std::move(decoded));
    return inserted.first->second.data();
}

// The field's background layout, whatever width is being shown.
bool is_field_scene(gba::GbaBus* bus) {
    if (!bus) return false;
    const std::uint16_t dispcnt = bus->io().read16(0x000u);
    // (Hyperbolic change: all four backgrounds had to be on. The game switches
    // one off when it is done with it, such as the beam of an electric gate.)
    if ((dispcnt & 7u) != 0u || (dispcnt & 0x1040u) != 0x1040u ||
        (dispcnt & 0x0F00u) == 0u)
        return false;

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

bool is_overworld(gba::GbaBus* bus) {
    return g_ws_active && is_field_scene(bus);
}

// The background a field object draws to is the low byte at +0x0C. (Hyperbolic
// change: it was taken from the resource, but in houses all four resources say
// 0, so three layers were lost beyond the original 240 pixels.)
unsigned object_layer(gba::GbaBus* bus, std::uint32_t object) {
    return ewram32(bus, object + 0x0Cu) & 0xFFu;
}

bool field_object_valid(
    gba::GbaBus* bus, std::uint32_t object, int layer) {
    if (!bus || object < 0x02000000u ||
        object + 0x2030u >= 0x02040000u) {
        return false;
    }
    if (ewram32(bus, object + 0x08u) != kFieldLayerVtable)
        return false;

    const std::uint32_t resource = ewram32(bus, object + 0x10u);
    if (resource < 0x08000000u ||
        resource - 0x08000000u + 0x18u >= bus->rom_size() ||
        mem32(bus, resource) != kFieldResourceVtable) {
        return false;
    }
    const unsigned chunk_columns = mem8(bus, resource + 0x14u);
    const unsigned chunk_rows = mem8(bus, resource + 0x15u);
    return object_layer(bus, object) == static_cast<unsigned>(layer) &&
        chunk_columns > 0u && chunk_rows > 0u &&
        chunk_columns * chunk_rows <= 0xFFu;
}

void resolve_field_objects(gba::GbaBus* bus) {
    if (!bus) return;
    const auto* ppu = gbarecomp::active_ppu();
    const std::uint64_t frame = ppu ? ppu->frame_count() : g_runtime_vblank_starts;
    const std::uint8_t* map_bytes = bus->iwram_ptr() + 0x2084u;
    const std::uint32_t map = static_cast<std::uint32_t>(map_bytes[0]) |
        (static_cast<std::uint32_t>(map_bytes[1]) << 8) |
        (static_cast<std::uint32_t>(map_bytes[2]) << 16) |
        (static_cast<std::uint32_t>(map_bytes[3]) << 24);
    if (g_field_epoch.valid && g_field_epoch.bus == bus &&
        g_field_epoch.frame == frame && g_field_epoch.state == g_runtime_state_epoch &&
        g_field_epoch.map == map) {
        return;
    }
    const bool same_scene = g_field_epoch.valid && g_field_epoch.bus == bus &&
        g_field_epoch.state == g_runtime_state_epoch && g_field_epoch.map == map;
    g_field_epoch = {bus, frame, g_runtime_state_epoch, map, true};
    g_framing_valid = false;
    bool current = true;
    for (int layer = 0; layer < 4; ++layer)
        current &= field_object_valid(bus, g_field_objects[layer], layer);
    if (same_scene && current) return;

    for (std::uint32_t& object : g_field_objects)
        object = 0u;
    for (std::uint32_t offset = 0; offset + 0x2030u < 0x40000u;
         offset += 4u) {
        const std::uint32_t object = 0x02000000u + offset;
        if (ewram32(bus, object + 0x08u) != kFieldLayerVtable)
            continue;
        const unsigned layer = object_layer(bus, object);
        if (layer < 4u &&
            field_object_valid(bus, object, static_cast<int>(layer))) {
            g_field_objects[layer] = object;
        }
    }
}

bool field_entry(
    gba::GbaBus* bus, std::uint32_t object, int world_x, int world_y,
    std::uint16_t* out_entry) {
    if (!bus || !out_entry || world_x < 0 || world_y < 0)
        return false;

    const std::uint32_t resource = ewram32(bus, object + 0x10u);
    const unsigned chunk_columns = mem8(bus, resource + 0x14u);
    const unsigned chunk_rows = mem8(bus, resource + 0x15u);
    if (chunk_columns == 0u || chunk_rows == 0u ||
        static_cast<unsigned>(world_x) >= chunk_columns * 256u ||
        static_cast<unsigned>(world_y) >= chunk_rows * 256u) {
        return false;
    }

    const unsigned tile_x = static_cast<unsigned>(world_x) >> 3;
    const unsigned tile_y = static_cast<unsigned>(world_y) >> 3;
    const unsigned chunk_x = tile_x >> 5;
    const unsigned chunk_y = tile_y >> 5;
    const unsigned chunk_index = chunk_y * chunk_columns + chunk_x;
    if (chunk_index > 0xFEu)
        return false;

    std::uint32_t chunk = 0u;
    for (unsigned slot = 0; slot < 4u; ++slot) {
        if (mem8(bus, object + 0x24u + slot) == chunk_index) {
            chunk = object + 0x30u +
                static_cast<std::uint32_t>(slot) * kFieldChunkBytes;
            break;
        }
    }
    const unsigned local_x = tile_x & 31u;
    const unsigned local_y = tile_y & 31u;
    const std::uint32_t offset =
        static_cast<std::uint32_t>((local_y * 32u + local_x) * 2u);
    if (chunk != 0u) {
        *out_entry = ewram16(bus, chunk + offset);
        return true;
    }

    const std::uint32_t descriptor =
        mem32(bus, resource + 0x18u + chunk_index * 4u);
    const std::uint8_t* decoded =
        decoded_field_chunk(bus, descriptor);
    if (!decoded)
        return false;
    *out_entry = static_cast<std::uint16_t>(decoded[offset]) |
        static_cast<std::uint16_t>(decoded[offset + 1u] << 8);
    return true;
}

int layer_scroll_x(gba::GbaBus* bus, int bg) {
    // Signed: a camera a pixel left of the map must not read as 65535.
    return static_cast<std::int16_t>(bus->io().read16(
        0x010u + static_cast<std::uint32_t>(bg * 4)));
}

// (Hyperbolic addition.) Layers that move with the camera one to one are the
// field. Slower ones are scenery far behind it; they end somewhere else and
// must not decide how wide the scene is.
bool is_scenery(gba::GbaBus* bus, std::uint32_t object) {
    return mem32(bus, ewram32(bus, object + 0x10u) + 0x04u) != 0x400u;
}
// Slower than the field: far behind it. A faster layer passes in front; it is
// one picture and does not go on past its end.
bool is_far_scenery(gba::GbaBus* bus, std::uint32_t object) {
    return mem32(bus, ewram32(bus, object + 0x10u) + 0x04u) < 0x400u;
}

bool field_content_x_bounds(
    gba::GbaBus* bus, std::uint32_t object,
    int* out_min_x, int* out_max_x);

bool field_screen_entry(
    gba::GbaBus* bus, int bg, int hardware_x, int screen_y,
    std::uint16_t* out_entry) {
    if (!bus || !out_entry || bg < 0 || bg > 3)
        return false;
    resolve_field_objects(bus);
    const std::uint32_t object = g_field_objects[bg];
    if (!object)
        return false;

    // Unlike the PPU, the Webfoot engine retains the full authored scroll in
    // the upper bits of BGxHOFS/VOFS. Do not truncate those values to the
    // hardware's 9-bit ring: the high bits select the resource chunk.
    const std::uint32_t bg_io =
        0x010u + static_cast<std::uint32_t>(bg * 4);
    const int scroll_x =
        static_cast<std::int16_t>(bus->io().read16(bg_io));
    const int scroll_y =
        static_cast<std::int16_t>(bus->io().read16(bg_io + 2u));
    int world_x = scroll_x + hardware_x;
    // Scenery goes on past its end by repeating its last 256 pixels, one
    // authored chunk. Only the added margins ever get there.
    int content_min = 0, content_max = 0;
    if (is_far_scenery(bus, object) &&
        field_content_x_bounds(bus, object, &content_min, &content_max) &&
        content_max - content_min >= 240) {
        // Three maps have a sky of exactly one screen: that repeats as a whole.
        const int period = std::min(content_max - content_min, 256);
        while (world_x < content_min) world_x += period;
        while (world_x >= content_max) world_x -= period;
    }
    return field_entry(
        bus, object, world_x, scroll_y + screen_y, out_entry);
}

bool field_content_x_bounds(
    gba::GbaBus* bus, std::uint32_t object,
    int* out_min_x, int* out_max_x) {
    if (!bus || !out_min_x || !out_max_x)
        return false;
    const std::uint32_t resource = ewram32(bus, object + 0x10u);
    const auto cached = g_content_x_bounds.find(resource);
    if (cached != g_content_x_bounds.end()) {
        *out_min_x = cached->second.first;
        *out_max_x = cached->second.second;
        return cached->second.first < cached->second.second;
    }

    const unsigned chunk_columns = mem8(bus, resource + 0x14u);
    const unsigned chunk_rows = mem8(bus, resource + 0x15u);
    if (chunk_columns == 0u || chunk_rows == 0u)
        return false;

    int minimum_tile = std::numeric_limits<int>::max();
    int maximum_tile = -1;
    for (unsigned chunk_y = 0; chunk_y < chunk_rows; ++chunk_y) {
        for (unsigned chunk_x = 0; chunk_x < chunk_columns; ++chunk_x) {
            const unsigned chunk_index =
                chunk_y * chunk_columns + chunk_x;
            const std::uint32_t descriptor =
                mem32(bus, resource + 0x18u + chunk_index * 4u);
            const std::uint8_t* decoded =
                decoded_field_chunk(bus, descriptor);
            if (!decoded)
                continue;
            for (unsigned local_y = 0; local_y < 32u; ++local_y) {
                for (unsigned local_x = 0; local_x < 32u; ++local_x) {
                    const unsigned offset =
                        (local_y * 32u + local_x) * 2u;
                    const std::uint16_t entry =
                        static_cast<std::uint16_t>(decoded[offset]) |
                        static_cast<std::uint16_t>(
                            decoded[offset + 1u] << 8);
                    if ((entry & 0x03FFu) == 0u)
                        continue;
                    const int tile_x = static_cast<int>(
                        chunk_x * 32u + local_x);
                    minimum_tile = std::min(minimum_tile, tile_x);
                    maximum_tile = std::max(maximum_tile, tile_x);
                }
            }
        }
    }
    if (maximum_tile < minimum_tile) {
        // Empty/unsupported immutable resources are also complete results.
        // Retrying their whole plane for every actor or tile cannot add data.
        g_content_x_bounds.emplace(resource, std::pair<int, int>{0, 0});
        return false;
    }

    const std::pair<int, int> bounds{
        minimum_tile * 8, (maximum_tile + 1) * 8};
    g_content_x_bounds.emplace(resource, bounds);
    *out_min_x = bounds.first;
    *out_max_x = bounds.second;
    return true;
}

// Where a field layer begins and ends for framing. In front of a distant view
// a path can be narrow, with nothing but that view beside it: it then counts
// with a whole map piece, or the picture would be framed
// around the path alone. (Hyperbolic addition.)
bool field_extent(gba::GbaBus* bus, std::uint32_t object, int* out_min, int* out_max) {
    if (!field_content_x_bounds(bus, object, out_min, out_max)) return false;
    bool scenery = false;
    for (int bg = 0; bg < 4; ++bg)
        scenery |= g_field_objects[bg] && is_scenery(bus, g_field_objects[bg]);
    if (scenery && *out_max - *out_min < 256) {
        // At most one piece in all, also where the path crosses a border.
        if (*out_min / 256 == (*out_max - 1) / 256) *out_min = *out_min / 256 * 256;
        *out_max = *out_min + 256;
    }
    return true;
}

int calculate_view_shift(gba::GbaBus* bus) {
    if (!bus) return 0;
    resolve_field_objects(bus);
    FramingInputs inputs;
    inputs.left = g_ws_extra_left;
    inputs.right = g_ws_extra_right;
    for (int bg = 0; bg < 4; ++bg) {
        inputs.resources[bg] = ewram32(bus, g_field_objects[bg] + 0x10u);
        inputs.scroll[bg] = layer_scroll_x(bus, bg);
    }
    if (g_framing_valid && inputs == g_framing_inputs)
        return g_framing_shift;
    int minimum = std::numeric_limits<int>::max();
    int maximum = std::numeric_limits<int>::min();
    bool constrained = false;
    for (int bg = 0; bg < 4; ++bg) {
        const std::uint32_t object = g_field_objects[bg];
        int content_min = 0;
        int content_max = 0;
        if (!object || is_scenery(bus, object) || !field_extent(
                bus, object, &content_min, &content_max)) {
            continue;
        }
        const int scroll = inputs.scroll[bg];
        // Layers compose one scene. Sparse foregrounds and overlay resources
        // must not restrict the view to the intersection of their occupied
        // columns: that pins the whole scene while the native camera moves.
        minimum = std::min(
            minimum, static_cast<int>(g_ws_extra_left) +
                content_min - scroll);
        maximum = std::max(
            maximum, content_max - scroll - 240 -
                static_cast<int>(g_ws_extra_right));
        constrained = true;
    }
    int shift = 0;
    if (constrained) {
        if (minimum <= maximum) {
            if (minimum > 0) shift = minimum;
            else if (maximum < 0) shift = maximum;
        } else shift = minimum + (maximum - minimum) / 2;
    }
    // Only the added margins may be used up; the game's own picture stays in view.
    shift = std::clamp(shift, -static_cast<int>(g_ws_extra_right), static_cast<int>(g_ws_extra_left));
    g_framing_inputs = inputs;
    g_framing_shift = shift;
    g_framing_valid = true;
    return shift;
}

// Where a map is narrower than the view there are bars beside it. The health
// strip then starts at the map's edge and not half on top of the bar. Rooms
// with a wide black surround are different: there it stays in the corner of the
// screen. (Hyperbolic addition; elsewhere this is zero.)
constexpr int kThinBar = 40;
bool fills_beside_map(gba::GbaBus* bus);
int hud_inset(gba::GbaBus* bus) {
    if (fills_beside_map(bus)) return 0;
    const int shift = calculate_view_shift(bus);
    int left = std::numeric_limits<int>::max();
    int right = std::numeric_limits<int>::min();
    for (int bg = 0; bg < 4; ++bg) {
        const std::uint32_t object = g_field_objects[bg];
        int content_min = 0, content_max = 0;
        if (!object || is_scenery(bus, object) ||
            !field_extent(bus, object, &content_min, &content_max))
            continue;
        const int origin = static_cast<int>(g_ws_extra_left) - layer_scroll_x(bus, bg);
        left = std::min(left, origin + content_min);
        right = std::max(right, origin + content_max);
    }
    const int view = 240 + static_cast<int>(g_ws_extra_left + g_ws_extra_right);
    if (left >= right || right - left >= view) return 0;
    const int inset = std::max(0, left - shift);
    return inset <= kThinBar ? inset : 0;
}

// (Hyperbolic addition.) Weather such as rain is a layer without a field map,
// drawn half transparent over the scene and made to repeat every 256 pixels,
// just as the hardware does. In the wide picture it goes on repeating over the
// added margins, as far as the map reaches. For opaque layers without a map see
// is_endless_layer.
bool is_weather_layer(gba::GbaBus* bus, int bg) {
    if (g_field_objects[bg]) return false;
    const unsigned blend = bus->io().read16(0x050u);
    return ((blend >> 6) & 3u) == 1u && ((blend >> bg) & 1u) != 0u;
}

// An endless pattern far below or behind the map, such as the land and clouds
// under a flying airship: it belongs to no map object and scrolls by itself, so
// it repeats every 256 pixels and goes on to the edges of the view.
bool is_endless_layer(gba::GbaBus* bus, int bg) {
    if (g_field_objects[bg] || is_weather_layer(bus, bg)) return false;
    return std::any_of(std::begin(g_field_objects), std::end(g_field_objects),
                       [](std::uint32_t object) { return object != 0u; });
}

bool framed_in_black(gba::GbaBus* bus);

// Whether such a pattern is really drawn: then there is no bar beside the map.
// Not where the map frames it in black, such as the sky behind the windows of
// an aircraft: beside the cabin the black goes on.
bool fills_beside_map(gba::GbaBus* bus) {
    static std::uint64_t asked = std::numeric_limits<std::uint64_t>::max();
    static unsigned long long epoch = 0;
    static bool answer = false;
    const auto* ppu = gbarecomp::active_ppu();
    const std::uint64_t frame = ppu ? ppu->frame_count() : 0;
    if (frame == asked && epoch == g_runtime_state_epoch) return answer;
    asked = frame;
    epoch = g_runtime_state_epoch;
    answer = false;
    const unsigned control = bus->io().read16(0x000u);
    for (int bg = 0; bg < 4; ++bg) {
        if ((control & (0x0100u << bg)) == 0u || !is_endless_layer(bus, bg)) continue;
        const std::uint8_t* map = bus->vram_ptr() + 0xE000u + static_cast<unsigned>(bg) * 0x800u;
        for (unsigned at = 0; at < 0x800u; at += 2u)
            if (map[at] != 0u || (map[at + 1u] & 3u) != 0u) return answer = !framed_in_black(bus);
    }
    return answer;
}

// The part of the wide picture the map covers, in output columns.
bool fills_beside_map(gba::GbaBus* bus);
void map_columns(gba::GbaBus* bus, int* out_left, int* out_right) {
    if (fills_beside_map(bus)) {   // no edge: the view is full
        *out_left = 0;
        *out_right = 240 + static_cast<int>(g_ws_extra_left + g_ws_extra_right);
        return;
    }
    int left = std::numeric_limits<int>::max();
    int right = std::numeric_limits<int>::min();
    for (int bg = 0; bg < 4; ++bg) {
        const std::uint32_t object = g_field_objects[bg];
        int content_min = 0, content_max = 0;
        if (!object || is_scenery(bus, object) ||
            !field_extent(bus, object, &content_min, &content_max))
            continue;
        const int origin = static_cast<int>(g_ws_extra_left) - layer_scroll_x(bus, bg) - calculate_view_shift(bus);
        left = std::min(left, origin + content_min);
        right = std::max(right, origin + content_max);
    }
    *out_left = left;
    *out_right = right;
}

// The flying map: a ground seen in perspective, which the engine widens by
// itself. BG1 is a sky that repeats. BG0 is 240 pixels wide and holds two
// things: the outline of the small map in the top right corner, which moves out
// to the corner of the wide view, and below it the haze over the horizon, which
// goes on by repeating its first 160 columns. (Hyperbolic addition.)
constexpr int kFlyingMapRows = 56;
constexpr int kFlyingMapLeft = 160;
bool is_flying_map(gba::GbaBus* bus) {
    if (!bus) return false;
    auto& io = bus->io();
    return (io.read16(0x000u) & 0x0707u) == 0x0701u &&
        io.read16(0x008u) == 0x1C83u && io.read16(0x00Au) == 0x1D83u &&
        io.read16(0x00Cu) == 0xBE83u;
}

int flying_bg0_x(int output_x, int screen_y, int* out_hardware_x) {
    const int x = output_x - static_cast<int>(g_ws_extra_left);
    if (screen_y < kFlyingMapRows) {
        *out_hardware_x = x - static_cast<int>(g_ws_extra_right);
        return *out_hardware_x >= kFlyingMapLeft && *out_hardware_x < 240 ? 1 : -1;
    }
    if (x >= 0 && x < 240) return 0;
    *out_hardware_x = x < 0 ? 159 - (-x - 1) % 160 : (x - 240) % 160;
    return 1;
}

// The ground itself (BG2) is a 512x512 ring. Every frame the game copies into it
// only the tiles its own 240-pixel view needs, so the added margins would show
// tiles left from other places. The whole ground is in the ROM: a grid of
// packed 32x32-tile pieces, unpacked here once. (Hyperbolic addition.)
//
// The object behind it: +0x00 its table, +0x04 the map (pieces across and down
// at +4 and +5, one pointer each from +8), +0x50/+0x54 the piece the camera is
// over. The screen's coordinates are the world's modulo 512; besides, the
// game's 32-bit sums wrap them into -512..511, anywhere on the way down the
// picture. The ring does not notice, the world does: the middle of a line is
// never 512 pixels from the camera, which tells which of the repeats it is.
constexpr std::uint32_t kFlyingGroundVtable = 0x08023E7Cu;
constexpr int kGroundPieceTiles = 32;
struct FlyingGround {
    std::uint32_t object = 0, map = 0;
    std::uint64_t searched = 0;   // frame of the last search, plus one
    int columns = 0, rows = 0;
    std::vector<std::uint8_t> tiles;
} g_flying_ground;

bool load_flying_ground(gba::GbaBus* bus, std::uint32_t map) {
    FlyingGround& ground = g_flying_ground;
    if (map == ground.map) return !ground.tiles.empty();
    ground.map = map;
    ground.tiles.clear();
    ground.columns = mem8(bus, map + 4u);
    ground.rows = mem8(bus, map + 5u);
    if (ground.columns == 0 || ground.rows == 0 || ground.columns * ground.rows > 1024) return false;
    const int stride = ground.columns * kGroundPieceTiles;
    std::vector<std::uint8_t> tiles(static_cast<std::size_t>(stride * ground.rows * kGroundPieceTiles));
    std::array<std::uint8_t, kGroundPieceTiles * kGroundPieceTiles> piece{};
    for (int i = 0; i < ground.columns * ground.rows; ++i) {
        const std::uint32_t source = mem32(bus, map + 8u + static_cast<std::uint32_t>(i) * 4u);
        if (!decode_field_chunk(bus, source, &piece)) return false;
        std::uint8_t* out = tiles.data() +
            i / ground.columns * kGroundPieceTiles * stride + i % ground.columns * kGroundPieceTiles;
        for (int row = 0; row < kGroundPieceTiles; ++row)
            std::copy_n(piece.data() + row * kGroundPieceTiles, kGroundPieceTiles, out + row * stride);
    }
    ground.tiles = std::move(tiles);
    return true;
}

extern "C" int legacy2_affine_map_provider(
    int bg, int, int center_x, int center_y, gba::WsAffineMap* out) {
    gba::GbaBus* bus = active_bus();
    if (bg != 2 || !out || !g_ws_active || !is_flying_map(bus)) return 0;
    FlyingGround& ground = g_flying_ground;
    const auto is_ground = [bus](std::uint32_t object) {
        const std::uint32_t map = ewram32(bus, object + 4u);
        return ewram32(bus, object) == kFlyingGroundVtable &&
            map >= 0x08000000u && map - 0x08000000u + 8u < bus->rom_size();
    };
    if (!ground.object || !is_ground(ground.object)) {
        const auto* ppu = gbarecomp::active_ppu();
        const std::uint64_t frame = (ppu ? ppu->frame_count() : g_runtime_vblank_starts) + 1u;
        ground.object = 0;
        if (ground.searched == frame) return 0;
        ground.searched = frame;
        for (std::uint32_t at = 0x02000000u; at + 0x2458u <= 0x02040000u && !ground.object; at += 4u)
            if (is_ground(at)) ground.object = at;
        if (!ground.object) return 0;
    }
    if (!load_flying_ground(bus, ewram32(bus, ground.object + 4u))) return 0;
    const int column = static_cast<int>(ewram32(bus, ground.object + 0x50u));
    const int row = static_cast<int>(ewram32(bus, ground.object + 0x54u));
    if (column < 0 || column >= ground.columns || row < 0 || row >= ground.rows) return 0;
    const auto origin = [](int piece, int center) {
        const int camera = piece % 2 * 256 + 128;
        return piece / 2 * 512 - ((center - camera + 512) & ~1023);
    };
    *out = {ground.tiles.data(), ground.columns * kGroundPieceTiles, ground.rows * kGroundPieceTiles,
            origin(column, center_x), origin(row, center_y)};
    return 1;
}

// How far a layer moves when the wide view is shifted at the edge of a map. The
// view stands still there while the camera goes on, so each layer has to give
// back what the camera moved it: the field all of it, distant scenery only its
// share (its speed is the resource's +0x04, 1024 for the field). Keeping what
// the game rounds off makes it stand still and not tremble by a pixel.
int layer_view_shift(gba::GbaBus* bus, int bg, int shift) {
    const std::uint32_t object = g_field_objects[bg];
    if (shift == 0 || !object || !is_scenery(bus, object)) return shift;
    const int speed = static_cast<int>(mem32(bus, ewram32(bus, object + 0x10u) + 0x04u));
    if (speed < 0 || speed > 4096) return shift;
    for (int layer = 0; layer < 4; ++layer) {
        if (!g_field_objects[layer] || is_scenery(bus, g_field_objects[layer])) continue;
        return ((speed * layer_scroll_x(bus, layer) & 1023) + speed * shift) >> 10;
    }
    return shift;
}

extern "C" int legacy2_bg_x_provider(
    int bg, int output_x, int screen_y, int* out_hardware_x) {
    gba::GbaBus* bus = active_bus();
    if (out_hardware_x && bg == 0 && g_ws_active && is_flying_map(bus))
        return flying_bg0_x(output_x, screen_y, out_hardware_x);
    if (!out_hardware_x || bg < 0 || bg > 3 || !is_overworld(bus))
        return 0;

    const int hardware_x =
        output_x - static_cast<int>(g_ws_extra_left);
    const int shift = calculate_view_shift(bus);
    if (is_weather_layer(bus, bg)) {
        // Once per line: this is asked for every pixel.
        static int line = -1, left = 0, right = 0;
        if (output_x == 0 || line != screen_y) {
            line = screen_y;
            map_columns(bus, &left, &right);
        }
        if (output_x < left || output_x >= right) return -1;
    }
    if (shift == 0)
        return 0;
    static int shift_line[4] = {-1, -1, -1, -1}, layer_shift[4] = {};
    if (output_x == 0 || shift_line[bg] != screen_y) {
        shift_line[bg] = screen_y;
        layer_shift[bg] = layer_view_shift(bus, bg, shift);
    }
    *out_hardware_x = hardware_x + layer_shift[bg];
    return 1;
}

#if defined(GBARECOMP_WIDE_BG_SAMPLER_API)
int legacy2_bg_x_row_provider(int bg, int screen_y, int out_width,
                             int native_left, gba::WsBgXSpan* spans, int capacity) {
    if (!spans || capacity < 1 || out_width <= 0 || bg < 0 || bg > 3)
        return 0;
    gba::GbaBus* bus = active_bus();
    // A fresh picture must also see a same-frame restore/re-render. Any first
    // BG row can prepare it; BG3 is not required to exist or be sampled.
    if (screen_y == 0) g_field_epoch.valid = false;
    if (bg == 0 && g_ws_active && is_flying_map(bus)) {
        // The same mapping as above, cut where it stops being continuous.
        int count = 0;
        for (int x = 0; x < out_width;) {
            if (count == capacity) return 0;
            int source = 0;
            const int begin = x;
            const int action = flying_bg0_x(x, screen_y, &source);
            for (++x; x < out_width; ++x) {
                int next = 0;
                if (flying_bg0_x(x, screen_y, &next) != action ||
                    (action > 0 && next != source + x - begin)) break;
            }
            spans[count++] = {begin, x, action > 0 ? source : begin - native_left, 1, action};
        }
        return count;
    }
    const int shift = is_overworld(bus)
        ? layer_view_shift(bus, bg, calculate_view_shift(bus)) : 0;
    const int action = shift ? 1 : 0;
    if (bus && is_overworld(bus) && is_weather_layer(bus, bg)) {
        int left = 0, right = 0;
        map_columns(bus, &left, &right);
        left = std::clamp(left, 0, out_width);
        right = std::clamp(right, left, out_width);
        if (capacity < 3) return 0;
        int count = 0;
        if (left > 0) spans[count++] = {0, left, 0, 1, -1};
        if (right > left)
            spans[count++] = {left, right, left - native_left + shift, 1, action};
        if (right < out_width) spans[count++] = {right, out_width, 0, 1, -1};
        return count;
    }
    spans[0] = {0, out_width, -native_left + shift, 1, action};
    return 1;
}
#endif

extern "C" int legacy2_tilemap_provider(
    int bg, int hardware_x, int screen_y, std::uint16_t* out_entry) {
    gba::GbaBus* bus = active_bus();
    if (out_entry && bg == 1 && g_ws_active && is_flying_map(bus)) return gba::kWsTilemapKeepWrapped;
    if (!out_entry || bg < 0 || bg > 3 || !is_overworld(bus))
        return gba::kWsTilemapUnavailable;
    if (field_screen_entry(bus, bg, hardware_x, screen_y, out_entry))
        return gba::kWsTilemapReplace;
    return is_weather_layer(bus, bg) || (is_endless_layer(bus, bg) && fills_beside_map(bus))
        ? gba::kWsTilemapKeepWrapped : gba::kWsTilemapUnavailable;
}

// (Hyperbolic addition.) Text boxes are built from the largest object sizes
// (64x64, 32x64), scaled as they open, in 8-bit colour and in front of
// everything. They belong to the screen and do not move with the field.
bool is_text_box_piece(std::uint16_t attr0, std::uint16_t attr1,
                       std::uint16_t attr2) {
    return (attr0 & 0x2300u) == 0x2100u && (attr1 >> 14) == 3u &&
        (attr2 & 0x0C00u) == 0u;
}

// (Hyperbolic addition.) The area-name banner is a full-width row of eight
// pieces: seven 32x16 at x=0,32..192 and one 16x16 at x=224, all in 8-bit
// colour at one height, with consecutive tiles 16 apart. It is part of the
// screen, not of the field, so it must not take the field's framing shift. The
// complete row is required; no single piece is distinctive enough.
bool is_area_banner_piece(const gba::GbaBus* bus, std::uint16_t attr0,
                          std::uint16_t attr1, std::uint16_t attr2) {
    const auto shape0 = [](unsigned value) { return value & 0xE000u; };
    const auto expected0 = [](unsigned piece) { return piece < 7u ? 0x6000u : 0x2000u; };
    const auto expected1 = [](unsigned piece) {
        return (piece < 7u ? 0x8000u : 0x4000u) | (piece * 32u);
    };
    const unsigned y = attr0 & 0xFFu;
    const unsigned x = attr1 & 0x1FFu;
    if (y < 96u || y >= 160u || x > 224u || (x & 31u) != 0u) return false;
    const unsigned own = x / 32u;
    const unsigned tile = attr2 & 0x03FFu;
    if (shape0(attr0) != expected0(own) || (attr1 & 0xC1FFu) != expected1(own) ||
        tile < own * 16u) return false;
    const unsigned first = tile - own * 16u;
    const std::uint8_t* oam = bus->oam_ptr();
    unsigned found = 0;
    for (unsigned slot = 0; slot < 128; ++slot) {
        const std::uint8_t* entry = oam + slot * 8;
        const unsigned a0 = entry[0] | (entry[1] << 8);
        const unsigned a1 = entry[2] | (entry[3] << 8);
        const unsigned a2 = entry[4] | (entry[5] << 8);
        const unsigned piece = (a1 & 0x1FFu) / 32u;
        if ((a0 & 0xFFu) != y || piece > 7u || shape0(a0) != expected0(piece) ||
            (a1 & 0xC1FFu) != expected1(piece) ||
            (a2 & 0x03FFu) != first + piece * 16u) continue;
        found |= 1u << piece;
    }
    return found == 0xFFu;
}

// (Hyperbolic addition.) The health strip is three 8-bit pieces at y=8 and
// x=8, 40 and 56 whose tiles follow each other. Its first tile differs from
// scene to scene (0x268 in some, 0x358 in the opening area), so it is
// recognised by the complete group and not by fixed tile numbers. When a scene
// starts or ends the game slides the whole strip out over the top edge and
// back, so any height from there down to y=8 counts.
bool hud_height(unsigned y) { return y <= 8u || y >= 224u; }

bool is_health_strip_piece(const gba::GbaBus* bus, std::uint16_t attr0,
                           std::uint16_t attr1, std::uint16_t attr2) {
    struct Piece { std::uint16_t attr0, attr1; unsigned tile_offset; };
    static constexpr Piece kPieces[] = {
        {0x6000u, 0x8008u, 0u}, {0x2000u, 0x4028u, 16u}, {0x6000u, 0x8038u, 24u}};
    const unsigned graphic = attr2 & 0x0FFFu;
    const unsigned height = attr0 & 0xFFu;
    if (!hud_height(height)) return false;
    const Piece* own = nullptr;
    for (const Piece& piece : kPieces)
        if ((piece.attr0 | height) == attr0 && piece.attr1 == attr1) own = &piece;
    if (!own || (graphic & 0x03FFu) < own->tile_offset) return false;
    const unsigned first = graphic - own->tile_offset;
    const std::uint8_t* oam = bus->oam_ptr();
    unsigned found = 0;
    for (unsigned slot = 0; slot < 128; ++slot) {
        const std::uint8_t* entry = oam + slot * 8;
        const unsigned a0 = entry[0] | (entry[1] << 8);
        const unsigned a1 = entry[2] | (entry[3] << 8);
        const unsigned a2 = (entry[4] | (entry[5] << 8)) & 0x0FFFu;
        for (unsigned i = 0; i < 3u; ++i)
            if (a0 == (kPieces[i].attr0 | height) && a1 == kPieces[i].attr1 &&
                a2 == first + kPieces[i].tile_offset) found |= 1u << i;
    }
    return found == 7u;
}

// (Hyperbolic addition.) Whatever is drawn in 8-bit colour in front of
// everything belongs to the screen: health strip, status icons, text boxes,
// name banners. Nothing in the field is drawn that far in front. What the game
// keeps in a top corner goes to that corner of the wide view.
bool is_screen_piece(std::uint16_t attr0, std::uint16_t attr2) {
    return (attr0 & 0x2000u) != 0u && (attr2 & 0x0C00u) == 0u;
}
bool is_right_corner_piece(std::uint16_t attr0, std::uint16_t attr1) {
    const unsigned x = attr1 & 0x1FFu;
    return hud_height(attr0 & 0xFFu) && (attr1 >> 14) < 2u && x >= 160u && x < 240u;
}

extern "C" int legacy2_obj_x_provider(
    int oam_index, std::uint16_t attr0, std::uint16_t attr1,
    std::uint16_t attr2, int* out_x) {
    gba::GbaBus* bus = active_bus();
    // The markers on the small map of the flying view are 8x8 and move with it.
    if (out_x && g_ws_active && is_flying_map(bus) && (attr0 & 0xE000u) == 0x2000u &&
        (attr1 & 0xC000u) == 0u && (attr0 & 0xFFu) < kFlyingMapRows &&
        (attr1 & 0x1FFu) >= kFlyingMapLeft && (attr1 & 0x1FFu) < 240u) {
        *out_x = (attr1 & 0x1FFu) + static_cast<int>(g_ws_extra_right);
        return 1;
    }
    if (!out_x || !is_overworld(bus)) return 0;

    const int x = attr1 & 0x1FFu;
    const int y = attr0 & 0xFFu;

    // OAM allocation changes when the area-name banner disappears: health
    // moves from slots 8..10 to 0..2, and actors follow immediately. Identify
    // these reserved screen graphics by their tiles and positions instead of
    // treating the first eleven slots as overlays.
    const unsigned tile = attr2 & 0x03FFu;
    const bool health = (x < 96 && y < 32 &&
        (tile == 0x268u || tile == 0x278u || tile == 0x280u)) ||
        is_health_strip_piece(bus, attr0, attr1, attr2);
    const bool area_name = y >= 112 && y <= 160 &&
        tile >= 0x1F0u && tile <= 0x260u;
    if (health || area_name || is_text_box_piece(attr0, attr1, attr2) ||
        is_area_banner_piece(bus, attr0, attr1, attr2)) {
        *out_x = health ? x - static_cast<int>(g_ws_extra_left) + hud_inset(bus) : x;
        return 1;
    }

    if (is_screen_piece(attr0, attr2)) {
        const int signed_x = x < 256 ? x : x - 512;
        *out_x = is_right_corner_piece(attr0, attr1)
            ? signed_x + static_cast<int>(g_ws_extra_right) - hud_inset(bus) : signed_x;
        return 1;
    }

    // Preserve positive authored positions in the new right margin while
    // retaining the hardware's wrapped representation for off-left objects.
    const int view_shift = calculate_view_shift(bus);
    const int widened_right = 240 +
        static_cast<int>(g_ws_extra_right) + view_shift;
    const int world_x = x <= widened_right ? x : x - 512;
    *out_x = world_x - view_shift;
    // (Hyperbolic addition.) Someone waiting for a cue just beyond the original
    // picture, where the map has already ended, would stand in the black.
    static constexpr int kWidths[3][4] = {{8, 16, 32, 64}, {16, 32, 32, 64}, {8, 8, 16, 32}};
    const unsigned shape = attr0 >> 14;
    const int width = shape > 2u ? 64
        : kWidths[shape][attr1 >> 14] * ((attr0 & 0x0300u) == 0x0300u ? 2 : 1);
    if (world_x + width <= 0 || world_x >= 240) {
        int left = 0, right = 0;
        map_columns(bus, &left, &right);
        const int first = *out_x + static_cast<int>(g_ws_extra_left);
        if (left < right && (first >= right || first + width <= left)) *out_x = -512;
    }
    return 1;
}

extern "C" int legacy2_bus_read_override(
    std::uint32_t pc, std::uint32_t address, std::uint32_t width,
    std::uint32_t original, std::uint32_t* out_value) {
    gba::GbaBus* bus = active_bus();
    if (!out_value || width != 4u || !is_overworld(bus))
        return 0;

    // The field actor renderer has two rectangle-intersection paths. Widen
    // only their reads of the camera's horizontal bounds, leaving the camera
    // object itself untouched so tile streaming, scrolling, and actor world
    // positions retain native behavior.
    const bool actor_visibility_left =
        pc == 0x08007212u || pc == 0x08007AEAu;
    const bool actor_visibility_right =
        pc == 0x0800720Cu || pc == 0x08007AE4u;
    if (actor_visibility_left && address == kCameraLeft) {
        const int extension =
            static_cast<int>(g_ws_extra_left) -
            calculate_view_shift(bus);
        *out_value = original - static_cast<std::uint32_t>(extension);
        return 1;
    }
    if (actor_visibility_right && address == kCameraRight) {
        const int extension =
            static_cast<int>(g_ws_extra_right) +
            calculate_view_shift(bus);
        *out_value = original + static_cast<std::uint32_t>(extension);
        return 1;
    }
    return 0;
}

// What a background tile looks like: nothing, plain black (the space around a
// room is drawn like that), something with holes, or a full picture.
enum class TileLook { kClear, kFlat, kHoles, kFull };

unsigned background_colour(gba::GbaBus* bus, unsigned index) {
    const std::uint8_t* at = bus->pal_ptr() + (index & 0xFFu) * 2u;
    return at[0] | (static_cast<unsigned>(at[1]) << 8);
}

// While a scene fades in, every colour starts out black.
bool faded_out(gba::GbaBus* bus) {
    for (unsigned i = 0; i < 256u; ++i) {
        const unsigned colour = background_colour(bus, i);
        if ((colour & 31u) >= 8u || ((colour >> 5) & 31u) >= 8u || ((colour >> 10) & 31u) >= 8u)
            return false;
    }
    return true;
}

TileLook tile_look(gba::GbaBus* bus, int bg, std::uint16_t entry, bool faded) {
    const unsigned control = bus->io().read16(0x008u + static_cast<std::uint32_t>(bg * 2));
    const std::uint32_t bytes = (control & 0x80u) ? 64u : 32u;
    const std::uint32_t at = ((control >> 2) & 3u) * 0x4000u + (entry & 0x03FFu) * bytes;
    if ((entry & 0x03FFu) == 0u) return TileLook::kClear;
    if (at + bytes > 0x10000u) return TileLook::kFull;
    const std::uint8_t* tile = bus->vram_ptr() + at;
    if (std::all_of(tile, tile + bytes, [tile](std::uint8_t pixel) { return pixel == tile[0]; }))
    {
        if (tile[0] == 0u) return TileLook::kClear;
        const unsigned index = (control & 0x80u) ? tile[0] : ((entry >> 12) * 16u + (tile[0] & 15u));
        return faded || background_colour(bus, index) == 0u ? TileLook::kFlat : TileLook::kFull;
    }
    return std::find(tile, tile + bytes, std::uint8_t{0}) != tile + bytes
        ? TileLook::kHoles : TileLook::kFull;
}

// Is there a piece of the map to see at this place, or only black? The topmost
// tile decides: a room's black can lie over an ordinary floor. Layers that are
// blended over the rest, such as light and shadow, don't count.
bool shows_map(gba::GbaBus* bus, int x, int y, bool faded) {
    const unsigned blend = bus->io().read16(0x050u);
    const bool see_through = ((blend >> 6) & 3u) == 1u && (bus->io().read16(0x052u) & 0x1F00u) != 0u;
    bool drawn = false;
    for (unsigned priority = 0; priority < 4u; ++priority) {
        for (int bg = 0; bg < 4; ++bg) {
            std::uint16_t entry = 0;
            if (!g_field_objects[bg] || (see_through && ((blend >> bg) & 1u) != 0u) ||
                (bus->io().read16(0x008u + static_cast<std::uint32_t>(bg * 2)) & 3u) != priority ||
                !field_screen_entry(bus, bg, x, y, &entry)) continue;
            const TileLook look = tile_look(bus, bg, entry, faded);
            if (look == TileLook::kFlat) return drawn;
            if (look == TileLook::kFull) return true;
            drawn |= look == TileLook::kHoles;
        }
    }
    return drawn;
}

// Is the map painted black along both of its sides?
bool framed_in_black(gba::GbaBus* bus) {
    int left = std::numeric_limits<int>::max(), right = std::numeric_limits<int>::min();
    for (int bg = 0; bg < 4; ++bg) {
        const std::uint32_t object = g_field_objects[bg];
        int content_min = 0, content_max = 0;
        if (!object || is_scenery(bus, object) ||
            !field_content_x_bounds(bus, object, &content_min, &content_max)) continue;
        left = std::min(left, content_min - layer_scroll_x(bus, bg));
        right = std::max(right, content_max - layer_scroll_x(bus, bg));
    }
    if (left >= right) return false;
    int black = 0;
    for (int y = 4; y < 160; y += 8)
        for (const int x : {left, right - 8})
            for (int bg = 0; bg < 4; ++bg) {
                std::uint16_t entry = 0;
                if (g_field_objects[bg] && field_screen_entry(bus, bg, x, y, &entry) &&
                    tile_look(bus, bg, entry, false) == TileLook::kFlat) { ++black; break; }
            }
    return black >= 36;   // of 40 places
}

}  // namespace

// (Hyperbolic addition.) Some outdoor places are narrower than the wide
// picture, a few of them just one original screen. The picture then takes the
// map's own width and the host fills the rest with the player's side bars.
// Rooms with black around or inside them (houses) keep the full width, since
// there the black belongs to the scene. Returns 0 where the map needs no limit.
// The answer must not depend on the current margins, which it changes.
int narrow_scene_width() {
    gba::GbaBus* bus = active_bus();
    if (!bus || is_flying_map(bus)) return 0;
    // Title, menus, story pictures: drawn for the original screen, nothing beside it.
    if (!is_field_scene(bus)) return 240;
    resolve_field_objects(bus);
    int left = std::numeric_limits<int>::max();
    int right = std::numeric_limits<int>::min();
    std::array<std::uint32_t, 4> resources{};
    bool scenery = false;
    for (int bg = 0; bg < 4; ++bg) {
        const std::uint32_t object = g_field_objects[bg];
        int content_min = 0, content_max = 0;
        if (!object) continue;
        resources[bg] = ewram32(bus, object + 0x10u);
        scenery |= is_far_scenery(bus, object);
        if (is_scenery(bus, object) || !field_extent(bus, object, &content_min, &content_max)) continue;
        const int origin = -layer_scroll_x(bus, bg);
        left = std::min(left, origin + content_min);
        right = std::max(right, origin + content_max);
    }
    // No map at all, only four plain layers at the very back: a full-screen
    // picture such as the clouds of "You have died!". It has no more to show.
    if (std::none_of(std::begin(g_field_objects), std::end(g_field_objects),
                     [](std::uint32_t object) { return object != 0u; })) {
        bool picture = true;
        for (std::uint32_t bg = 0; bg < 4; ++bg)
            picture &= (bus->io().read16(0x008u + bg * 2u) & 3u) == 3u;
        return picture ? 240 : 0;
    }
    if (left >= right || right - left < 240 || right - left >= 480) return 0;
    // Frieza's landing: the inside of the ship and the ground outside share one
    // map with ragged ends, and the scene only ever shows the original picture.
    if (resources[3] == 0x0866FFC0u) return 240;
    // A view into the distance: open air. Its gaps are filled by the scenery,
    // which scrolls differently, so counting tiles would say nothing.
    // One piece wide, the original picture is all there is: the scenery is no
    // wider either.
    if (scenery) return right - left <= 256 ? 240 : right - left;

    // Looked at when the map changes, and again shortly after, once its tiles
    // are sure to be loaded.
    static std::array<std::uint32_t, 4> known{};
    static bool open_air = false;
    static std::uint64_t since = 0;
    static int looks = 0;
    static bool in_the_dark = true;
    const auto* ppu = gbarecomp::active_ppu();
    const std::uint64_t frame = ppu ? ppu->frame_count() : 0;
    if (resources != known || frame < since) {
        known = resources;
        since = frame;
        looks = 0;
        in_the_dark = true;
    }
    static constexpr std::uint64_t kLooks[] = {0, 10, 40, 90};
    // One more look as soon as the scene has faded in enough to tell black.
    const bool faded = in_the_dark && faded_out(bus);
    const bool due = looks < 4 && frame - since >= kLooks[looks];
    if (due || (in_the_dark && !faded)) {
        looks += due;
        in_the_dark = faded;
        int cells = 0, empty = 0;
        for (int y = -1024; y < 1024; y += 8) {
            int row_cells = 0, row_empty = 0;
            for (int x = left; x < right; x += 8) {
                const bool drawn = shows_map(bus, x, y, faded);
                ++row_cells;
                row_empty += !drawn;
            }
            if (row_empty == row_cells) continue;   // above or below the map
            cells += row_cells;
            empty += row_empty;
        }
        open_air = cells > 0 && empty * 50 < cells;
    }
    return open_air ? right - left : 0;
}

void install_extended_view(std::uint32_t, std::uint32_t) {
    for (std::uint32_t& object : g_field_objects)
        object = 0u;
    g_decoded_chunks.clear();
    g_failed_chunks.clear();
    g_content_x_bounds.clear();
    g_field_epoch = {};
    g_framing_valid = false;
    gba::g_ws_tilemap_provider = &legacy2_tilemap_provider;
    gba::g_ws_authored_margin_layers = 1;
    gba::g_ws_bg_x_provider = &legacy2_bg_x_provider;
    gba::g_ws_bg_x_provider_layers =
        (1u << 0) | (1u << 1) | (1u << 2) | (1u << 3);
    gba::g_ws_obj_attr_x_provider = &legacy2_obj_x_provider;
    gba::g_ws_affine_map_provider = &legacy2_affine_map_provider;
    g_flying_ground = {};
    g_runtime_bus_read_override = &legacy2_bus_read_override;
#if defined(GBARECOMP_WIDE_BG_SAMPLER_API)
    // Mapping is affine within a row and authored entries are constant inside
    // an unwrapped 8x8 cell. The shared engine owns tile-span preparation and
    // occlusion; no sampler mutates guest state or depends on callback count.
    gba::publish_read_only_wide_bg_providers(&legacy2_bg_x_row_provider, true);
#endif
    std::fprintf(stderr,
        "[legacy2:view] authored BG0..BG3 chunk resources + adaptive boundary "
        "framing + edge HUD + expanded actor visibility enabled\n");
}

}  // namespace legacy2
