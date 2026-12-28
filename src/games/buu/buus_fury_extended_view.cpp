#include "buus_fury_extended_view.h"

#include <array>
#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <limits>
#include <unordered_map>
#include <utility>
#include <vector>

#include "gba_bus.h"
#include "gba_ppu.h"
#include "runtime_arm.h"
#include "runtime_bus_bridge.h"

extern "C" unsigned g_ws_active;
extern "C" unsigned g_ws_extra_left;
extern "C" unsigned g_ws_extra_right;

namespace buus_fury {
namespace {

// Buu's Fury keeps a four-entry cache of decompressed 32x32 chunks for each
// authored overworld layer and streams their visible rings into VRAM screen
// blocks 28..31. A 480-pixel view can cross three chunk columns, so a margin
// occasionally needs one chunk beyond those four native caches. The resource
// layout and variable-bit LZ decoder below mirror the renderer at 0x08007C12
// and the ARM routine installed at 0x03000040.
constexpr std::uint32_t kFieldLayerVtable = 0x08049410u;
constexpr std::uint32_t kEndlessLayerVtable = 0x080498B0u;
constexpr std::uint32_t kSceneCamera = 0x030019A4u;
constexpr std::uint32_t kCameraLeft = 0x030019BCu;
constexpr std::uint32_t kCameraRight = 0x030019C4u;
constexpr std::uint32_t kCameraX = 0x030019CCu;
constexpr std::uint32_t kCameraY = 0x030019D0u;
constexpr std::size_t kFieldChunkBytes = 0x800u;
constexpr int kActorCullPadding = 32;
std::uint32_t g_field_objects[4] = {};
gba::GbaBus* g_field_objects_bus = nullptr;
std::uint64_t g_field_objects_frame = std::numeric_limits<std::uint64_t>::max();
std::uint64_t g_field_objects_epoch = std::numeric_limits<std::uint64_t>::max();
#if defined(BUUS_FURY_VIEW_TEST)
unsigned g_field_scans = 0;
#endif
std::unordered_map<
    std::uint32_t, std::array<std::uint8_t, kFieldChunkBytes>>
    g_decoded_chunks;
std::unordered_map<std::uint32_t, std::pair<int, int>>
    g_content_x_bounds;
int g_render_view_shift = 0;
int g_render_view_line = -1;
std::array<int, 4> g_render_layer_lag{};
std::array<int, 4> g_render_layer_shift{};
std::array<std::uint32_t, 4> g_endless_resources{};   // the speeds of endless patterns, see layer_view_shift
int g_render_map_left = 0, g_render_map_right = 0;   // the map's columns on this line, for weather

struct ObjXHistory {
    std::uint16_t attr0_shape = 0;
    std::uint16_t attr1_shape = 0;
    std::uint16_t attr2 = 0;
    int raw_y = 0;
    int resolved_x = 0;
    bool valid = false;
};

// Where an object keeps its world position: X at `offset`, Y in the next word.
struct AnchorField {
    std::uint16_t offset = 0;
    std::uint8_t fraction_bits = 0;
};

struct ActorHistory {
    std::uint32_t object = 0;
    std::uint32_t generation = 0;
    AnchorField field;
};

// Every drawing test that compares an object with the camera rectangle. Each
// object kind carries its own copy, and all of them need the widened bounds or
// that kind disappears at the hardware screen's edge. Tests that decide
// behavior instead (projectile lifetime, interaction lists) stay native.
struct CameraTest {
    std::uint32_t right_pc, left_pc;
    std::uint8_t object_register;
    AnchorField field;
};
constexpr CameraTest kCameraTests[] = {
    {0x08010210u, 0x08010216u, 4, {0x1A0u, 8}},  // actor
    {0x08010292u, 0x0801029Cu, 4, {0x1A0u, 8}},  // its auxiliary piece
    {0x08019BFEu, 0x08019C06u, 0, {0x28u, 0}},
    {0x0800CBC6u, 0x0800CBC0u, 4, {0x44u, 0}},   // tests its center only
    {0x0800CF54u, 0x0800CF5Au, 0, {0x24u, 0}},   // ground objects
    {0x0800DA68u, 0x0800DA6Eu, 0, {0x18u, 0}},
    {0x0802A926u, 0x0802A92Cu, 0, {0x20u, 0}},
    {0x08036BD0u, 0x08036BD6u, 0, {0x20u, 0}},
};

// Sprite writers that instead test every piece, already relative to the
// camera, against a constant {0, 0, 240, 160}.
struct ScreenTest {
    std::uint32_t right_pc, left_pc, rectangle;
};
constexpr ScreenTest kScreenTests[] = {
    {0x08021788u, 0x0802178Eu, 0x087251C8u},
    {0x08028A54u, 0x08028A62u, 0x0874EAB4u},
    {0x08028E1Au, 0x08028E28u, 0x0874EAECu},
    {0x0802A61Cu, 0x0802A62Au, 0x087502ACu},
    {0x08035802u, 0x08035810u, 0x08759510u},
    {0x080372DCu, 0x080372E8u, 0x0875F81Cu},
    {0x0803820Cu, 0x0803821Au, 0x0876CD28u},
    {0x0803865Eu, 0x0803866Cu, 0x0876E0CCu},
};
constexpr std::uint32_t kFirstScreenRectangle = 0x087251C8u;
constexpr std::uint32_t kLastScreenRectangle = 0x0876E0CCu;

std::array<ObjXHistory, 128> g_previous_obj_x{};
std::array<ObjXHistory, 128> g_current_obj_x{};
std::array<ActorHistory, 128> g_actor_history{};
std::size_t g_actor_history_cursor = 0;
std::uint32_t g_obj_x_generation = 1;

gba::GbaBus* active_bus() {
    return gbarecomp::active_bus();
}

std::uint32_t ewram32(gba::GbaBus* bus, std::uint32_t address) {
    if (!bus || address < 0x02000000u || address + 3u >= 0x02040000u)
        return 0;
    const std::uint8_t* p = bus->ewram_ptr() + address - 0x02000000u;
    return static_cast<std::uint32_t>(p[0]) |
        (static_cast<std::uint32_t>(p[1]) << 8) |
        (static_cast<std::uint32_t>(p[2]) << 16) |
        (static_cast<std::uint32_t>(p[3]) << 24);
}

std::uint8_t mem8(gba::GbaBus* bus, std::uint32_t address) {
    if (!bus) return 0;
    if (address >= 0x02000000u && address < 0x02040000u)
        return bus->ewram_ptr()[address - 0x02000000u];
    if (address >= 0x03000000u && address < 0x03008000u)
        return bus->iwram_ptr()[address - 0x03000000u];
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

int distance(int a, int b) {
    return std::abs(a - b);
}

struct HealthStripPiece {
    std::uint16_t attr0;
    std::uint16_t attr1;
    unsigned tile_offset;
};

// The guest lays out the three priority-1, 8-bit health strip pieces at
// x=8,40,56 and y=8. Their tiles are contiguous in OBJ VRAM, but the
// allocation starts at different tiles in different field scenes.
// (Hyperbolic change: the height is left out here and compared separately.
// When a scene starts or ends the game slides the whole strip out over the top
// edge and back, so any height from there down to y=8 counts.)
constexpr std::array<HealthStripPiece, 3> kHealthStrip{{
    {0x6000u, 0x8008u, 0u},
    {0x2000u, 0x4028u, 16u},
    {0x6000u, 0x8038u, 24u},
}};
bool hud_height(unsigned y) { return y <= 8u || y >= 224u; }

// The flashing STAT badge sits beside the strip while stat points are unspent.
constexpr std::uint16_t kStatBadgeAttr0 = 0x2000u;
constexpr std::uint16_t kStatBadgeAttr1 = 0x405Cu;

bool health_strip_present(const gba::GbaBus* bus, unsigned first_graphic,
                          unsigned height) {
    const auto read16 = [](const std::uint8_t* p) {
        return static_cast<unsigned>(p[0]) | (static_cast<unsigned>(p[1]) << 8);
    };
    const std::uint8_t* oam = bus->oam_ptr();
    unsigned present = 0;
    for (unsigned slot = 0; slot < 128; ++slot) {
        const std::uint8_t* entry = oam + slot * 8;
        for (std::size_t i = 0; i < kHealthStrip.size(); ++i) {
            const HealthStripPiece& piece = kHealthStrip[i];
            if (read16(entry) == (piece.attr0 | height) && read16(entry + 2) == piece.attr1 &&
                (read16(entry + 4) & 0x0FFFu) == first_graphic + piece.tile_offset) {
                present |= 1u << i;
            }
        }
        if (present == (1u << kHealthStrip.size()) - 1u) return true;
    }
    return false;
}

bool is_health_strip_piece(const gba::GbaBus* bus, std::uint16_t attr0,
                           std::uint16_t attr1, unsigned graphic) {
    if ((graphic & 0x0C00u) != 0x0400u) return false;
    const unsigned height = attr0 & 0xFFu;
    if (!hud_height(height)) return false;
    if (attr0 == (kStatBadgeAttr0 | height) && attr1 == kStatBadgeAttr1) {
        const std::uint8_t* oam = bus->oam_ptr();
        for (unsigned slot = 0; slot < 128; ++slot) {
            const std::uint8_t* entry = oam + slot * 8;
            if (static_cast<unsigned>(entry[0] | (entry[1] << 8)) ==
                    (kHealthStrip[0].attr0 | height) &&
                (entry[2] | (entry[3] << 8)) == kHealthStrip[0].attr1 &&
                health_strip_present(bus, (entry[4] | (entry[5] << 8)) & 0x0FFFu, height))
                return true;
        }
        return false;
    }
    const auto role = std::find_if(kHealthStrip.begin(), kHealthStrip.end(),
        [=](const HealthStripPiece& piece) {
            return (piece.attr0 | height) == attr0 && piece.attr1 == attr1;
        });
    if (role == kHealthStrip.end() || (graphic & 0x03FFu) < role->tile_offset)
        return false;
    return health_strip_present(bus, graphic - role->tile_offset, height);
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

bool adjacent_obj_generation(std::uint32_t generation) {
    return generation == g_obj_x_generation ||
        generation + 1u == g_obj_x_generation;
}

void remember_actor(gba::GbaBus* bus, std::uint32_t object, AnchorField field) {
    if (object < 0x02000000u ||
        object + field.offset + 7u >= 0x02040000u) {
        return;
    }
    const std::uint32_t vtable = mem32(bus, object);
    if (vtable < 0x08000000u || vtable >= 0x0A000000u)
        return;

    for (ActorHistory& actor : g_actor_history) {
        if (actor.object == object) {
            actor.generation = g_obj_x_generation;
            actor.field = field;
            return;
        }
    }
    ActorHistory& actor = g_actor_history[
        g_actor_history_cursor++ % g_actor_history.size()];
    actor.object = object;
    actor.generation = g_obj_x_generation;
    actor.field = field;
}

// Where the widened culling lets the game place object pieces, in native screen
// coordinates. A piece can stick out of its actor's own bounds by its full size.
struct ObjectRange {
    int left = 0, right = 0;
    bool touches(int x, int width) const { return x + width > left && x < right; }
};

ObjectRange submitted_range(int view_shift) {
    constexpr int reach = kActorCullPadding + 64;
    return {view_shift - static_cast<int>(g_ws_extra_left) - reach,
            view_shift + 240 + static_cast<int>(g_ws_extra_right) + reach};
}

bool match_actor_x(gba::GbaBus* bus, const ObjectRange& range,
                   int raw_x, int raw_y, int* out_x) {
    if (!bus || !out_x) return false;

    const int camera_x =
        static_cast<std::int32_t>(mem32(bus, kCameraX));
    const int camera_y =
        static_cast<std::int32_t>(mem32(bus, kCameraY));
    int best_score = std::numeric_limits<int>::max();
    int best_x = raw_x;
    for (const ActorHistory& actor : g_actor_history) {
        if (!actor.object || !adjacent_obj_generation(actor.generation))
            continue;
        const std::uint32_t vtable = mem32(bus, actor.object);
        if (vtable < 0x08000000u || vtable >= 0x0A000000u)
            continue;

        const int actor_x = static_cast<std::int32_t>(
            mem32(bus, actor.object + actor.field.offset)) >>
            actor.field.fraction_bits;
        const int actor_y = static_cast<std::int32_t>(
            mem32(bus, actor.object + actor.field.offset + 4u)) >>
            actor.field.fraction_bits;
        const int expected_x = actor_x - camera_x;
        const int expected_y = actor_y - camera_y;
        // The visibility test also sees actors it then rejects; those drew
        // nothing and must not claim another actor's pieces.
        if (!range.touches(expected_x, 1)) continue;
        const int dy = distance(raw_y, expected_y);
        if (dy > 96) continue;

        const int candidates[] = {raw_x, raw_x - 512};
        for (const int candidate : candidates) {
            const int dx = distance(candidate, expected_x);
            if (dx > 96) continue;
            const int score = dx + dy;
            if (score < best_score) {
                best_score = score;
                best_x = candidate;
            }
        }
    }
    if (best_score == std::numeric_limits<int>::max())
        return false;
    *out_x = best_x;
    return true;
}

int object_width(std::uint16_t attr0, std::uint16_t attr1) {
    static constexpr std::uint8_t kWidth[3][4] = {
        {8, 16, 32, 64}, {16, 32, 32, 64}, {8, 8, 16, 32}};
    const unsigned shape = attr0 >> 14;
    if (shape > 2u) return 8;
    const int width = kWidth[shape][attr1 >> 14];
    return (attr0 & 0x0300u) == 0x0300u ? width * 2 : width;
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
        for (std::size_t i = 0; i < out->size(); ++i)
            (*out)[i] = mem8(bus, descriptor + 8u +
                static_cast<std::uint32_t>(i));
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

    std::array<std::uint8_t, kFieldChunkBytes> decoded{};
    if (!decode_field_chunk(bus, descriptor, &decoded))
        return nullptr;
    const auto inserted =
        g_decoded_chunks.emplace(descriptor, std::move(decoded));
    return inserted.first->second.data();
}

bool field_object_valid(
    gba::GbaBus* bus, std::uint32_t object, int layer) {
    if (!bus || object < 0x02000000u || object + 0x4Bu >= 0x02040000u)
        return false;
    if (ewram32(bus, object) != kFieldLayerVtable ||
        (ewram32(bus, object + 4u) & 0xFFu) !=
            static_cast<unsigned>(layer)) {
        return false;
    }
    const std::uint32_t resource = ewram32(bus, object + 8u);
    // +0x3C/+0x40 are 10-bit fixed-point parallax scales copied from
    // resource+0x04/+0x08 (1024 = 1x), not field dimensions. Zero is a layer
    // that does not follow the camera that way, such as a shadow sweeping past.
    const std::uint32_t scale_x = ewram32(bus, object + 0x3Cu);
    const std::uint32_t scale_y = ewram32(bus, object + 0x40u);
    return resource >= 0x08000000u &&
        resource - 0x08000000u + 0x18u < bus->rom_size() &&
        scale_x <= 4096u && scale_y <= 4096u;
}

void resolve_field_objects(gba::GbaBus* bus) {
    const auto* ppu = gbarecomp::active_ppu();
    const auto frame = ppu ? ppu->frame_count() : 0;
    // A layer is optional. Cache absence as well as presence for this frame,
    // rather than walking all EWRAM again for every margin pixel. State loads
    // have a separate epoch because their frame number can repeat.
    if (bus == g_field_objects_bus && frame == g_field_objects_frame &&
        g_runtime_state_epoch == g_field_objects_epoch) return;
    g_field_objects_bus = bus;
    g_field_objects_frame = frame;
    g_field_objects_epoch = g_runtime_state_epoch;
    bool current = true;
    for (int layer = 0; layer < 4; ++layer)
        current &= field_object_valid(bus, g_field_objects[layer], layer);
    if (current) return;
#if defined(BUUS_FURY_VIEW_TEST)
    ++g_field_scans;
#endif

    for (std::uint32_t& object : g_field_objects)
        object = 0u;
    g_endless_resources = {};
    for (std::uint32_t offset = 0; offset + 0x4Cu <= 0x40000u;
         offset += 4u) {
        const std::uint32_t object = 0x02000000u + offset;
        const std::uint32_t table = ewram32(bus, object);
        if (table == kEndlessLayerVtable) {
            const std::uint32_t layer = ewram32(bus, object + 4u) & 0xFFu;
            const std::uint32_t resource = ewram32(bus, object + 8u);
            if (layer < 4u && resource >= 0x08000000u &&
                resource - 0x08000000u + 0x1Cu < bus->rom_size())
                g_endless_resources[layer] = resource;
        }
        if (table != kFieldLayerVtable)
            continue;
        const unsigned layer = ewram32(bus, object + 4u) & 0xFFu;
        if (layer < 4u &&
            field_object_valid(bus, object, static_cast<int>(layer))) {
            g_field_objects[layer] = object;
        }
    }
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

bool field_entry(
    gba::GbaBus* bus, std::uint32_t object, int world_x, int world_y,
    std::uint16_t* out_entry) {
    if (!bus || !out_entry || world_x < 0 || world_y < 0)
        return false;

    const std::uint32_t resource = ewram32(bus, object + 0x08u);
    const unsigned chunk_columns = mem8(bus, resource + 0x14u);
    const unsigned chunk_rows = mem8(bus, resource + 0x15u);
    if (chunk_columns == 0u || chunk_rows == 0u)
        return false;

    // The resource's chunk grid is the authored map extent. Each descriptor
    // expands to one 32x32-tile (256x256-pixel) field chunk.
    if (static_cast<unsigned>(world_x) >= chunk_columns * 256u ||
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

    // The renderer owns four fixed 32x32 physical caches beginning at +0x4C.
    // object+0x20 records which resource chunk currently occupies each slot.
    // The four pointers at +0x10 are instead the current 2x2 screen-quadrant
    // assignment; they rotate and may point at the shared blank map when the
    // camera crosses a resource edge. Pairing an owner byte with the same
    // +0x10 index therefore produces the stale margin seam seen while walking.
    std::uint32_t chunk = 0;
    for (unsigned slot = 0; slot < 4; ++slot) {
        if (mem8(bus, object + 0x20u + slot) == chunk_index) {
            chunk = object + 0x4Cu +
                static_cast<std::uint32_t>(slot) * kFieldChunkBytes;
            break;
        }
    }
    const unsigned local_x = tile_x & 31u;
    const unsigned local_y = tile_y & 31u;
    const std::uint32_t offset =
        static_cast<std::uint32_t>((local_y * 32u + local_x) * 2u);
    if (chunk == 0u) {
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

    if (!((chunk >= 0x02000000u && chunk + offset + 1u < 0x02040000u) ||
          (chunk >= 0x08000000u &&
           chunk + offset + 1u - 0x08000000u < bus->rom_size()))) {
        return false;
    }
    *out_entry = mem16(bus, chunk + offset);
    return true;
}

bool is_scenery(gba::GbaBus* bus, std::uint32_t object);
bool is_far_scenery(gba::GbaBus* bus, std::uint32_t object);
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
    if (!field_object_valid(bus, object, bg))
        return false;

    // +0x34/+0x38 are the layer's parallax offsets, not the camera. The renderer
    // writes the absolute layer scroll to BGxHOFS/VOFS, all 16 bits of it.
    // (Hyperbolic change: the high part was taken from the object's current
    // chunk, +0x24/+0x28. The game moves that on while the picture is still
    // being drawn, which left a black strip for a frame at a chunk boundary.)
    const std::uint32_t bg_io =
        0x010u + static_cast<std::uint32_t>(bg * 4);
    const int layer_scroll_x =
        static_cast<std::int16_t>(bus->io().read16(bg_io));
    const int layer_scroll_y =
        static_cast<std::int16_t>(bus->io().read16(bg_io + 2u));
    int world_x = layer_scroll_x + hardware_x;
    // (Hyperbolic addition.) Scenery goes on past its end by repeating its
    // last 256 pixels, the width of one authored chunk. Only the added margins
    // ever get here; the game's own 240 pixels always lie inside.
    int content_min = 0, content_max = 0;
    if (is_far_scenery(bus, object) &&
        field_content_x_bounds(bus, object, &content_min, &content_max) &&
        content_max - content_min >= 240) {
        // Two maps have a sky of exactly one screen: that repeats as a whole.
        const int period = std::min(content_max - content_min, 256);
        while (world_x < content_min) world_x += period;
        while (world_x >= content_max) world_x -= period;
    }
    return field_entry(
        bus, object, world_x, layer_scroll_y + screen_y, out_entry);
}

int register_scroll_x(gba::GbaBus* bus, int bg) {
    return static_cast<std::int16_t>(bus->io().read16(
        0x010u + static_cast<std::uint32_t>(bg * 4)));
}

// (Hyperbolic addition.) The game moves its layers one after the other. When it
// has a new map piece to unpack it is late with the last one, and for part of
// that frame the layer still stands where the camera was before. All layers of
// the field share the camera: register minus the layer's own offset (+0x34) is
// the same for each, apart from whole pieces of 256 pixels. This is how far a
// layer is behind the first one, zero when nothing is late.
int layer_lag(gba::GbaBus* bus, int bg) {
    int reference = 0;
    while (reference < bg && (!g_field_objects[reference] ||
                              is_scenery(bus, g_field_objects[reference]))) ++reference;
    const std::uint32_t object = g_field_objects[bg];
    if (reference == bg || !object || is_scenery(bus, object)) return 0;
    const auto camera = [bus](int layer) {
        return static_cast<std::uint32_t>(register_scroll_x(bus, layer)) -
            ewram32(bus, g_field_objects[layer] + 0x34u);
    };
    const int lag = static_cast<std::int8_t>((camera(reference) - camera(bg)) & 0xFFu);
    return lag >= -16 && lag <= 16 ? lag : 0;
}

int layer_scroll_x(gba::GbaBus* bus, int bg) {
    return register_scroll_x(bus, bg) + layer_lag(bus, bg);
}

bool field_content_x_bounds(
    gba::GbaBus* bus, std::uint32_t object,
    int* out_min_x, int* out_max_x) {
    if (!bus || !out_min_x || !out_max_x)
        return false;
    const std::uint32_t resource = ewram32(bus, object + 0x08u);
    const auto cached = g_content_x_bounds.find(resource);
    if (cached != g_content_x_bounds.end()) {
        *out_min_x = cached->second.first;
        *out_max_x = cached->second.second;
        return true;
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
    if (maximum_tile < minimum_tile)
        return false;

    const std::pair<int, int> bounds{
        minimum_tile * 8, (maximum_tile + 1) * 8};
    g_content_x_bounds.emplace(resource, bounds);
    *out_min_x = bounds.first;
    *out_max_x = bounds.second;
    return true;
}

// (Hyperbolic addition.) Layers that move with the camera one to one are the
// field; slower ones are scenery behind it (clouds, sky) and end elsewhere.
bool is_scenery(gba::GbaBus* bus, std::uint32_t object) {
    return ewram32(bus, object + 0x3Cu) != 1024u;
}
// Slower than the field: far behind it. A faster layer passes in front, such as
// a big shadow; it is one picture and does not go on past its end.
bool is_far_scenery(gba::GbaBus* bus, std::uint32_t object) {
    return ewram32(bus, object + 0x3Cu) < 1024u;
}

int calculate_view_shift(gba::GbaBus* bus) {
    if (!bus)
        return 0;
    resolve_field_objects(bus);
    int minimum = std::numeric_limits<int>::max();
    int maximum = std::numeric_limits<int>::min();
    bool constrained = false;
    // (Hyperbolic change: only the field decides the framing. Counting the
    // scenery as well split the difference between two edges, so that both the
    // ground and the sky stopped short of the picture's sides. And the widest
    // field layer counts: a small foreground piece must not narrow the scene.)
    bool field = false;
    for (int bg = 0; bg < 4; ++bg)
        field |= g_field_objects[bg] && !is_scenery(bus, g_field_objects[bg]);
    for (int bg = 0; bg < 4; ++bg) {
        const std::uint32_t object = g_field_objects[bg];
        int content_min = 0;
        int content_max = 0;
        if (!object || (field && is_scenery(bus, object)) ||
            !field_content_x_bounds(
                bus, object, &content_min, &content_max)) {
            continue;
        }
        const int scroll = layer_scroll_x(bus, bg);
        minimum = std::min(
            minimum, static_cast<int>(g_ws_extra_left) +
                content_min - scroll);
        maximum = std::max(
            maximum, content_max - scroll - 240 -
                static_cast<int>(g_ws_extra_right));
        constrained = true;
    }
    if (!constrained)
        return 0;

    // Keep the widened view inside the authored field. In ordinary areas the
    // centered framing (zero) already fits. Near either field boundary slide
    // the native viewport within the host output instead of requesting
    // nonexistent map pixels and then manufacturing a mirrored/repeated fill.
    int shift = 0;
    if (minimum <= maximum) {
        if (minimum > 0)
            shift = minimum;
        else if (maximum < 0)
            shift = maximum;
    } else {
        // A field narrower than the requested host view cannot fill it.
        shift = minimum + (maximum - minimum) / 2;
    }

    // Decorative layers can end inside a larger field. Framing may use only
    // the added margins: it must not cancel native camera movement or move
    // the native viewport (and its actors) out of the host output.
    return std::clamp(shift, -static_cast<int>(g_ws_extra_right),
                      static_cast<int>(g_ws_extra_left));
}

// Where a map is narrower than the view there are bars beside it. The health
// strip then starts at the map's edge and not half on top of the bar. Rooms
// with a wide black surround are different: there it stays in the corner of the
// screen. (Hyperbolic addition; elsewhere this is zero.)
constexpr int kThinBar = 40;
bool fills_beside_map(gba::GbaBus* bus);
int hud_inset(gba::GbaBus* bus) {
    if (fills_beside_map(bus)) return 0;
    int left = std::numeric_limits<int>::max();
    int right = std::numeric_limits<int>::min();
    for (int bg = 0; bg < 4; ++bg) {
        const std::uint32_t object = g_field_objects[bg];
        int content_min = 0, content_max = 0;
        if (!object) continue;
        if (is_scenery(bus, object)) return 0;   // it goes on beside the map: no bars
        if (!field_content_x_bounds(bus, object, &content_min, &content_max)) continue;
        const int origin = static_cast<int>(g_ws_extra_left) - layer_scroll_x(bus, bg);
        left = std::min(left, origin + content_min);
        right = std::max(right, origin + content_max);
    }
    const int view = 240 + static_cast<int>(g_ws_extra_left + g_ws_extra_right);
    if (left >= right || right - left >= view) return 0;
    const int inset = std::max(0, left - g_render_view_shift);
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
    if (g_field_objects[bg] || !g_endless_resources[static_cast<std::size_t>(bg)] ||
        is_weather_layer(bus, bg)) return false;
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
        if (!object || !field_content_x_bounds(bus, object, &content_min, &content_max))
            continue;
        const int origin = static_cast<int>(g_ws_extra_left) - layer_scroll_x(bus, bg) - g_render_view_shift;
        left = std::min(left, origin + content_min);
        right = std::max(right, origin + content_max);
    }
    *out_left = left;
    *out_right = right;
}

// The flying map: a ground seen in perspective, which the engine widens by
// itself. BG1 is a sky that repeats. BG0 is 240 pixels wide and holds two
// things: the outline of the small map in the top right corner, which moves out
// to the corner of the wide view, and below it the haze over the horizon, a
// plain gradient that goes on by repeating as a whole. (Hyperbolic addition,
// like the one in The Legacy of Goku II.)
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
    *out_hardware_x = (x + 480) % 240;
    return 1;
}

// The ground itself (BG2) is a 512x512 ring. Every frame the game copies into it
// only the tiles its own 240-pixel view needs, so the added margins would show
// tiles left from other places. The whole ground is in the ROM: a grid of
// packed 32x32-tile pieces, unpacked here once.
//
// The object behind it: +0x00 its table, +0x04 the map (pieces across and down
// at +4 and +5, one pointer each from +8). Unlike in The Legacy of Goku II the
// screen's coordinates are the world's own, not wrapped.
constexpr std::uint32_t kFlyingGroundVtable = 0x08049C84u;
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

extern "C" int buus_fury_affine_map_provider(
    int bg, int, int, int, gba::WsAffineMap* out) {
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
        const std::uint64_t frame = (ppu ? ppu->frame_count() : 0) + 1u;
        ground.object = 0;
        if (ground.searched == frame) return 0;
        ground.searched = frame;
        for (std::uint32_t at = 0x02000000u; at + 0x58u <= 0x02040000u && !ground.object; at += 4u)
            if (is_ground(at)) ground.object = at;
        if (!ground.object) return 0;
    }
    if (!load_flying_ground(bus, ewram32(bus, ground.object + 4u))) return 0;
    *out = {ground.tiles.data(), ground.columns * kGroundPieceTiles, ground.rows * kGroundPieceTiles, 0, 0};
    return 1;
}

// The buildings on that ground are scaled objects. The game (0x0800CBA8) leaves
// one out when it stands outside the box its own view covers (the camera
// rectangle) or when its picture lies outside the original 240 columns: beyond
// 240, or further left than twice its width. That width is read just before the
// test. For a building that shows only in the added margins it is given as
// larger, and one on the right gets its position minus 512, which is the same
// nine bits in the object list. (The routine that draws them is interpreted and
// its reads can't be changed, so the stored position has to be the final one.)
// Every other building is left to the game alone; which ones those are is worked
// out here first, because its own projection is slow and there are a hundred.
// It never draws more than 16 scaled objects (0x0800CC70); the margins only get
// what the original picture leaves of them.
constexpr std::uint32_t kBuildingBoxPcs[] = {0x0800CBC0u, 0x0800CBCEu, 0x0800CBC6u, 0x0800CBD4u};
constexpr std::uint32_t kBuildingScreenXPc = 0x0800CC20u;
constexpr std::uint32_t kBuildingWidthPc = 0x0800CC24u;
constexpr int kAnyWidth = 1024;
constexpr std::uint32_t kFlyingCamera = 0x030019A4u;
std::uint32_t g_margin_building = 0;
std::uint64_t flying_frame() {
    const auto* ppu = gbarecomp::active_ppu();
    return ppu ? ppu->frame_count() : 0;
}
// Where the buildings in the right margin were put, for the widest pictures.
struct RightBuilding { std::int16_t x = 0; std::uint64_t frame = 0; bool set = false; };
std::array<RightBuilding, 32> g_right_buildings{};
std::size_t g_right_buildings_cursor = 0;

// The left edge a building's picture has on the screen, as at 0x0802F1C6 and
// 0x0800CC06. Not known (false) when it is behind the camera or too far away.
bool building_screen_x(gba::GbaBus* bus, std::uint32_t object, int* out_x) {
    const auto camera = [bus](std::uint32_t offset) {
        return static_cast<std::int64_t>(static_cast<std::int32_t>(mem32(bus, kFlyingCamera + offset)));
    };
    const auto field = [bus, object](std::uint32_t offset) {
        return static_cast<std::int64_t>(static_cast<std::int32_t>(ewram32(bus, object + offset)));
    };
    const std::int64_t x = field(0x44u) << 10, y = field(0x48u) << 10, z = field(0x54u);
    // The view matrix: three columns from +0x5C, then the shift.
    const auto turned = [&](std::uint32_t row) {
        return ((x * camera(0x5Cu + row) + y * camera(0x68u + row) + z * camera(0x74u + row)) >> 10) +
            camera(0x80u + row);
    };
    const std::int64_t depth = turned(8u);
    if (depth <= 0 || depth > camera(0x14u)) return false;
    const std::int64_t scale = std::max<std::int64_t>(0x80, (depth * 10) >> 12);
    *out_x = static_cast<int>(turned(0u) * 120 / depth + 120 - field(0x3Cu) / scale - field(0x34u));
    return true;
}

bool shows_in_original(int x, int width) { return x + 2 * width > 0 && x < 240; }

// Room for buildings in the margins: the 16 scaled objects less those the
// original columns show right now, and one to spare for the next frame.
constexpr int kScaledObjects = 16;
bool take_margin_place(gba::GbaBus* bus) {
    static std::uint64_t counted = std::numeric_limits<std::uint64_t>::max();
    static unsigned long long epoch = 0;
    static int left = 0;
    const auto* ppu = gbarecomp::active_ppu();
    const std::uint64_t frame = ppu ? ppu->frame_count() : 0;
    if (frame != counted || epoch != g_runtime_state_epoch) {
        counted = frame;
        epoch = g_runtime_state_epoch;
        std::uint32_t used = 0;
        const std::uint8_t* oam = bus->oam_ptr();
        for (unsigned slot = 0; slot < 128u; ++slot) {
            const std::uint8_t* entry = oam + slot * 8u;
            const auto attr0 = static_cast<std::uint16_t>(entry[0] | (entry[1] << 8));
            const auto attr1 = static_cast<std::uint16_t>(entry[2] | (entry[3] << 8));
            if ((attr0 & 0x0100u) == 0u) continue;
            const int raw = attr1 & 0x1FFu;
            const int x = raw < 256 ? raw : raw - 512;
            if (x < 240 && x + object_width(attr0, attr1) > 0) used |= 1u << ((attr1 >> 9) & 31u);
        }
        left = kScaledObjects - 1 - std::popcount(used);
    }
    return left > 0 && left-- > 0;
}

int flying_building_read(gba::GbaBus* bus, std::uint32_t pc, std::uint32_t address,
                         std::uint32_t original, std::uint32_t* out_value) {
    if (!g_ws_active || !is_flying_map(bus)) return 0;
    const std::uint32_t object = g_cpu.R[4];
    const int width = static_cast<int>(ewram32(bus, object + 0x34u));
    if (pc == kBuildingBoxPcs[0] && address == kCameraLeft) {
        int x = 0;
        const bool margin = building_screen_x(bus, object, &x) && !shows_in_original(x, width) &&
            x + 2 * width > -static_cast<int>(g_ws_extra_left) &&
            x < 240 + static_cast<int>(g_ws_extra_right) && take_margin_place(bus);
        g_margin_building = margin ? object : 0u;
    }
    if (!g_margin_building || g_margin_building != object) return 0;
    for (unsigned side = 0; side < 4u; ++side) {
        if (pc != kBuildingBoxPcs[side] || address != kCameraLeft + side * 4u) continue;
        *out_value = side < 2u ? 0x80000000u : 0x7FFFFFFFu;
        return 1;
    }
    // The division just before leaves this address behind for reads of its own.
    if (pc == kBuildingScreenXPc && address == g_cpu.R[13] + 4u) {
        const int x = static_cast<int>(original) - static_cast<int>(g_cpu.R[0]) - width;
        const bool right = x >= 240;
        if (shows_in_original(x, width)) {   // not expected; the box was not asked
            g_margin_building = 0;
            *out_value = original + 512u;
            return 1;
        }
        if (right)
            g_right_buildings[g_right_buildings_cursor++ % g_right_buildings.size()] =
                {static_cast<std::int16_t>(x), flying_frame(), true};
        *out_value = original + static_cast<std::uint32_t>(kAnyWidth - (right ? 512 : 0));
        return 1;
    }
    if (pc == kBuildingWidthPc && address == object + 0x34u) {
        g_margin_building = 0;
        *out_value = original + kAnyWidth;
        return 1;
    }
    return 0;
}

// How far a layer moves when the wide view is shifted at the edge of a map. The
// view stands still there while the camera goes on, so each layer has to give
// back what the camera moved it: the field all of it, a distant sky or the land
// under an airship only its share. The game (0x08008924) places a layer at
// (speed * camera + offset + time * drift) >> 10; keeping what that rounds off
// makes the layer stand still and not tremble by a pixel. (Hyperbolic addition.)
int layer_view_shift(gba::GbaBus* bus, int bg, int shift) {
    if (shift == 0) return 0;
    const std::uint32_t object = g_field_objects[bg];
    const std::uint32_t endless = object ? 0u : g_endless_resources[static_cast<std::size_t>(bg)];
    if (!object && !endless) return shift;
    const auto word = [bus](std::uint32_t address) {
        return static_cast<std::int64_t>(static_cast<std::int32_t>(mem32(bus, address)));
    };
    const std::int64_t speed = object ? ewram32(bus, object + 0x3Cu) : word(endless + 4u);
    if (speed == 1024 || speed < 0 || speed > 4096) return shift;
    // The camera as this line shows it: what the field's register says, which
    // the camera's own, newer value completes to more than eight bits.
    std::int64_t camera = word(kSceneCamera + 0x18u);
    for (int layer = 0; layer < 4; ++layer) {
        const std::uint32_t field = g_field_objects[layer];
        if (!field || is_scenery(bus, field)) continue;
        const auto shown = static_cast<std::uint32_t>(register_scroll_x(bus, layer)) -
            ewram32(bus, field + 0x34u);
        camera += static_cast<std::int8_t>((shown - static_cast<std::uint32_t>(camera)) & 0xFFu);
        break;
    }
    std::int64_t position = speed * camera;
    if (endless) {
        const std::int64_t drift = word(endless + 0x14u);
        position += word(endless + 0x0Cu) + word(kSceneCamera + 0x30u) +
            word(kSceneCamera + 0x40u) * drift;
        // The clock may be one step ahead of the picture.
        if (static_cast<std::int16_t>(position >> 10) != register_scroll_x(bus, bg)) position -= drift;
    }
    return static_cast<int>(((position & 1023) + speed * shift) >> 10);
}

extern "C" int buus_fury_bg_x_provider(
    int bg, int output_x, int screen_y, int* out_hardware_x) {
    gba::GbaBus* bus = active_bus();
    if (out_hardware_x && bg == 0 && g_ws_active && is_flying_map(bus))
        return flying_bg0_x(output_x, screen_y, out_hardware_x);
    if (!out_hardware_x || bg < 0 || bg > 3 || !is_overworld(bus))
        return 0;

    const int hardware_x =
        output_x - static_cast<int>(g_ws_extra_left);
    // Rendering visits BG3 first and begins at output (0,0). Refresh the
    // framing once per composed frame rather than rescanning resource bounds
    // in this per-pixel callback.
    // (Hyperbolic change: once per line. When the game is late it moves the
    // camera while the picture is being drawn; framing the rest of it for the
    // old position left a black strip at the edge of the map for one frame.)
    const bool new_line = screen_y != g_render_view_line;
    if (new_line) {
        g_render_view_line = screen_y;
        g_render_view_shift = calculate_view_shift(bus);
        for (int layer = 0; layer < 4; ++layer)
        {
            g_render_layer_lag[static_cast<std::size_t>(layer)] = layer_lag(bus, layer);
            g_render_layer_shift[static_cast<std::size_t>(layer)] =
                layer_view_shift(bus, layer, g_render_view_shift);
        }
        map_columns(bus, &g_render_map_left, &g_render_map_right);
    }
    // A new picture. Not tied to BG3, which a scene can switch off.
    if (new_line && screen_y == 0) {
        g_previous_obj_x = g_current_obj_x;
        g_current_obj_x = {};
        if (++g_obj_x_generation == 0) {
            g_previous_obj_x = {};
            g_current_obj_x = {};
            g_actor_history = {};
            g_obj_x_generation = 1;
        }
    }

    // This is placement of the native viewport within a wider host surface,
    // not movement of the guest camera.
    const int shift = g_render_layer_shift[static_cast<std::size_t>(bg)];
    if (is_weather_layer(bus, bg)) {
        if (output_x < g_render_map_left || output_x >= g_render_map_right) return -1;
    }
    const int lag = g_render_layer_lag[static_cast<std::size_t>(bg)];
    if (shift == 0 && lag == 0)
        return 0;

    *out_hardware_x = hardware_x + shift + lag;
    return 1;
}

extern "C" int buus_fury_tilemap_provider(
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

// (Hyperbolic addition.) 8-bit pieces in front of the field, level with the
// health strip and listed right beside it belong to the screen: the enemy's
// health bar, status icons. Damage numbers are drawn as far in front, so the
// place in the list counts too. What the game keeps on the right goes to the
// right corner of the wide view.
bool is_top_screen_piece(const gba::GbaBus* bus, int oam_index,
                         std::uint16_t attr0, std::uint16_t attr2) {
    if ((attr0 & 0x2300u) != 0x2000u || ((attr2 >> 10) & 3u) > 1u ||
        !hud_height(attr0 & 0xFFu) || oam_index < 0) return false;
    const std::uint8_t* oam = bus->oam_ptr();
    for (int slot = std::max(0, oam_index - 6); slot <= std::min(127, oam_index + 6); ++slot) {
        const std::uint8_t* entry = oam + slot * 8;
        const unsigned height = attr0 & 0xFFu;
        if (static_cast<unsigned>(entry[0] | (entry[1] << 8)) == (kHealthStrip[0].attr0 | height) &&
            (entry[2] | (entry[3] << 8)) == kHealthStrip[0].attr1 &&
            health_strip_present(bus, (entry[4] | (entry[5] << 8)) & 0x0FFFu, height)) return true;
    }
    return false;
}

// (Hyperbolic addition.) The markers on the small map of the flying view are 8x8
// and move with it. Buildings in the right margin have positions the console
// reads as far left of the picture; whichever reading is in view is the right one.
int flying_obj_x(std::uint16_t attr0, std::uint16_t attr1, std::uint16_t attr2, int* out_x) {
    const int x = attr1 & 0x1FFu;
    const int right = 240 + static_cast<int>(g_ws_extra_right);
    // The markers are in front of everything, small buildings are not. The arrow
    // can stick out of the map at the ends of the world.
    const unsigned y = attr0 & 0xFFu;
    if ((attr0 & 0xE000u) == 0x2000u && (attr1 & 0xC000u) == 0u && (attr2 & 0x0C00u) == 0u &&
        (y < kFlyingMapRows + 16u || y >= 240u) && x >= kFlyingMapLeft - 16 && x < 256) {
        *out_x = x + static_cast<int>(g_ws_extra_right);
        return 1;
    }
    const int width = object_width(attr0, attr1);
    bool plain = x < right;
    if (plain && x >= 256 && x - 512 + width > -static_cast<int>(g_ws_extra_left)) {
        // Only the widest pictures leave both possible.
        const std::uint64_t now = flying_frame();
        plain = std::any_of(g_right_buildings.begin(), g_right_buildings.end(), [=](const RightBuilding& b) {
            return b.set && b.x == x && b.frame <= now && now - b.frame <= 2u; });
    }
    *out_x = plain ? x : x - 512;
    return 1;
}

extern "C" int buus_fury_obj_x_provider(
    int oam_index, std::uint16_t attr0, std::uint16_t attr1,
    std::uint16_t attr2, int* out_x) {
    gba::GbaBus* bus = active_bus();
    if (out_x && g_ws_active && is_flying_map(bus)) return flying_obj_x(attr0, attr1, attr2, out_x);
    if (!out_x || !is_overworld(bus)) return 0;

    const int x = attr1 & 0x1FFu;
    const int y = attr0 & 0xFFu;

    // HUD pieces can move between OAM slots, which dialogue also reuses.
    // Keep the established anchors for the known graphics and recognize the
    // complete native strip when its tile allocation moves.
    const unsigned graphic = attr2 & 0x0FFFu;
    if ((x < 96 && y < 32 &&
         (graphic == 0x0766u || graphic == 0x0776u || graphic == 0x077Eu)) ||
        is_health_strip_piece(bus, attr0, attr1, graphic)) {
        *out_x = x - static_cast<int>(g_ws_extra_left) + hud_inset(bus);
        return 1;
    }

    if (is_text_box_piece(attr0, attr1, attr2) ||
        is_area_banner_piece(bus, attr0, attr1, attr2)) {
        *out_x = x;
        return 1;
    }

    if (is_top_screen_piece(bus, oam_index, attr0, attr2)) {
        const int screen_x = x < 256 ? x : x - 512;
        *out_x = screen_x >= 152 ? screen_x + static_cast<int>(g_ws_extra_right) - hud_inset(bus)
            : screen_x < 128 ? screen_x - static_cast<int>(g_ws_extra_left) + hud_inset(bus)
            : screen_x;
        return 1;
    }

    const int view_shift = g_render_view_shift;
    // OAM stores nine bits of X, so a piece is at either x or x - 512. When only
    // one of them is a place the game draws at, that one is right, whatever
    // object happens to be parked 512 pixels away.
    const ObjectRange range = submitted_range(view_shift);
    const int width = object_width(attr0, attr1);
    const bool plain = range.touches(x, width);
    const bool wrapped = range.touches(x - 512, width);
    int world_x = plain ? x : x - 512;
    const int raw_y = y >= 160 ? y - 256 : y;
    // The widest views leave both readings possible near their edges. Resolve
    // those against live actor anchors first. The renderer compacts surviving
    // pieces into different OAM slots as a composite actor leaves, so the
    // continuity fallback matches piece attributes across the complete previous
    // frame rather than assuming that an OAM index is a persistent identity.
    bool resolved = !(plain && wrapped) ||
        match_actor_x(bus, range, x, raw_y, &world_x);
    if (oam_index >= 0 && oam_index < 128) {
        if (!resolved) {
            int best_distance = std::numeric_limits<int>::max();
            for (const ObjXHistory& history : g_previous_obj_x) {
                const bool same_piece =
                    history.valid &&
                    history.attr0_shape == (attr0 & 0xFF00u) &&
                    history.attr1_shape == (attr1 & 0xFE00u) &&
                    history.attr2 == attr2 &&
                    distance(history.raw_y, raw_y) <= 8;
                if (!same_piece) continue;

                const int candidates[] = {x, x - 512};
                for (const int candidate : candidates) {
                    const int dx = distance(candidate, history.resolved_x);
                    if (dx < best_distance) {
                        best_distance = dx;
                        world_x = candidate;
                    }
                }
            }
        }
        ObjXHistory& history =
            g_current_obj_x[static_cast<std::size_t>(oam_index)];
        history.attr0_shape = attr0 & 0xFF00u;
        history.attr1_shape = attr1 & 0xFE00u;
        history.attr2 = attr2;
        history.raw_y = raw_y;
        history.resolved_x = world_x;
        history.valid = true;
    }
    *out_x = world_x - view_shift;
    // (Hyperbolic addition.) Someone waiting for a cue just beyond the original
    // picture, where the map has already ended, would stand in the black.
    const int first = *out_x + static_cast<int>(g_ws_extra_left);
    const bool outside = world_x + width <= 0 || world_x >= 240;
    if (outside && g_render_map_left < g_render_map_right &&
        (first >= g_render_map_right || first + width <= g_render_map_left)) *out_x = -512;
    return 1;
}

extern "C" int buus_fury_bus_read_override(
    std::uint32_t pc, std::uint32_t address, std::uint32_t width,
    std::uint32_t original, std::uint32_t* out_value) {
    // Every guest load comes through here, so reject by place or address first.
    if (!out_value || width != 4u) return 0;
    if (pc - kBuildingBoxPcs[0] <= kBuildingWidthPc - kBuildingBoxPcs[0] &&
        flying_building_read(active_bus(), pc, address, original, out_value)) return 1;
    const bool camera = address == kCameraLeft || address == kCameraRight;
    if (!camera && address - kFirstScreenRectangle >
            kLastScreenRectangle + 8u - kFirstScreenRectangle) return 0;

    gba::GbaBus* bus = active_bus();
    bool left = false;
    if (camera) {
        const CameraTest* test = nullptr;
        for (const CameraTest& candidate : kCameraTests) {
            if (pc == (address == kCameraLeft ? candidate.left_pc
                                              : candidate.right_pc)) {
                test = &candidate;
                break;
            }
        }
        if (!test || !is_overworld(bus)) return 0;
        remember_actor(bus, g_cpu.R[test->object_register], test->field);
        left = address == kCameraLeft;
    } else {
        const ScreenTest* test = nullptr;
        for (const ScreenTest& candidate : kScreenTests) {
            if ((pc == candidate.left_pc && address == candidate.rectangle) ||
                (pc == candidate.right_pc && address == candidate.rectangle + 8u)) {
                test = &candidate;
                break;
            }
        }
        if (!test || !is_overworld(bus)) return 0;
        left = pc == test->left_pc;
    }

    // Account for asymmetric boundary framing while leaving the camera,
    // streaming, and actor coordinates byte-for-byte native.
    const int view_shift = calculate_view_shift(bus);
    const int extension = kActorCullPadding + (left
        ? static_cast<int>(g_ws_extra_left) - view_shift
        : static_cast<int>(g_ws_extra_right) + view_shift);
    *out_value = original + static_cast<std::uint32_t>(left ? -extension : extension);
    return 1;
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
        resources[bg] = ewram32(bus, object + 0x08u);
        scenery |= is_far_scenery(bus, object);
        if (is_scenery(bus, object) || !field_content_x_bounds(bus, object, &content_min, &content_max)) continue;
        const int origin = -layer_scroll_x(bus, bg);
        left = std::min(left, origin + content_min);
        right = std::max(right, origin + content_max);
    }
    if (left >= right || right - left < 240 || right - left >= 480) return 0;
    // A view into the distance: open air. Its gaps are filled by the scenery,
    // which scrolls differently, so counting tiles would say nothing.
    if (scenery) return right - left;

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
    g_field_objects_bus = nullptr;
    g_field_objects_frame = std::numeric_limits<std::uint64_t>::max();
    g_field_objects_epoch = std::numeric_limits<std::uint64_t>::max();
    g_decoded_chunks.clear();
    g_content_x_bounds.clear();
    g_render_view_shift = 0;
    g_render_view_line = -1;
    g_render_layer_lag = {};
    g_render_layer_shift = {};
    g_endless_resources = {};
    g_previous_obj_x = {};
    g_current_obj_x = {};
    g_actor_history = {};
    g_actor_history_cursor = 0;
    g_obj_x_generation = 1;
    gba::g_ws_tilemap_provider = &buus_fury_tilemap_provider;
    gba::g_ws_authored_margin_layers = 1;
    gba::g_ws_bg_x_provider = &buus_fury_bg_x_provider;
    gba::g_ws_bg_x_provider_layers =
        (1u << 0) | (1u << 1) | (1u << 2) | (1u << 3);
    gba::g_ws_obj_attr_x_provider = &buus_fury_obj_x_provider;
    gba::g_ws_affine_map_provider = &buus_fury_affine_map_provider;
    g_flying_ground = {};
    g_margin_building = 0;
    g_right_buildings = {};
    g_runtime_bus_read_override = &buus_fury_bus_read_override;
    std::fprintf(stderr,
        "[buus-fury:view] authored BG0..BG3 field continuation + adaptive "
        "boundary framing + exact chunk decode + edge HUD + expanded actor "
        "visibility enabled\n");
}

}  // namespace buus_fury
