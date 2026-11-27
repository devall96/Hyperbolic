// Hyperbolic: native high-quality mixer for the three games' sound engine.
//
// The games share one engine (their developer's own), in two versions: The
// Legacy of Goku has the first, the two later games the second. Facts for
// Buu's Fury, read from the game's code and confirmed against its own mix
// (VERIFY below); The Legacy of Goku II is the same at other addresses:
//
//   The sound IRQ plays two 0x400-sample rings (FIFO A and B, 8-bit) and calls
//   `refill(state)` to mix the stretch of ring it has just played, which is
//   heard one lap (0x400 samples) later. refill works in blocks of up to 0x200
//   samples: a 15-channel music player and a sound-effects mixer each call
//   `voice_mix(voice, accum, count)` for their voices, adding into a 32-bit
//   buffer at state+0x9C4, and `convert` then shifts and clamps that buffer
//   into the rings. The music player runs its tracker tick between runs of
//   voice_mix, so one block can hold several runs of one voice.
//
//   Voice (0x60 bytes): +00 position and +04 step, signed with 14 fraction
//   bits; +08 pointer to signed 8-bit samples; +0C volume word (low 16 bits
//   FIFO A, high 16 bits FIFO B; 0x40 = unity); +10 bit 0 active; +11 bit 0
//   loop, bit 1 ping-pong, bit 2 now running backwards; +1C |step|; +20 loop
//   start and +24 end, same fixed point. voice_mix adds volume * sample with
//   no interpolation; convert takes each 16-bit half >> 6 and clamps to 8 bits.
//
// The Legacy of Goku's version: 16 voices of 0x40 bytes, the same position,
// step and sample fields, flags at +0C/+0D, |step| +18, loop start +1C, end
// +20, and byte volumes at +0E/+0F used by one of three inner loops (one
// channel, both channels, or one volume each). Its mix buffer holds two
// separate 16-bit sums per sample, and its backwards ping-pong turn-around
// lands at 2*start - pos - |step|*n where the later games use + |step|*n.
// It mixes at 2^24 / 1200 Hz, the later games at 2^24 / 1050 Hz.
//
// What this does: at every voice_mix call it notes the voice's parameters and
// where in the output those samples will fall (read-only), and render() plays
// the same notes one lap later, like the hardware, but resampled straight to
// the output grid in floating point with band-limited (windowed-sinc)
// interpolation, short volume ramps instead of steps, and a soft knee instead
// of the hard 8-bit clamp. The instrument samples themselves are cleaned of
// their 8-bit rounding grain first (Dequantizer below), and a gentle treble
// lift keeps some of the brightness the console's stepped output had. The
// game still decides every note, pitch and volume.
//
//   HYPERBOLIC_WEBFOOT_DEQUANT=0   play the samples' raw 8-bit values
//   HYPERBOLIC_WEBFOOT_TREBLE=<dB> treble lift above about 3.5 kHz (default 3)
//
//   HYPERBOLIC_WEBFOOT_VERIFY=1  rebuilds the game's exact integer mix from the
//       same notes and compares it with the game's own buffer at every
//       convert, to prove the voice model. The result is in the exit summary.
//   HYPERBOLIC_WEBFOOT_DUMP=1    prints the first sight of each voice.
#include "webfoot_audio.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <vector>

#include "gba_audio.h"
#include "runtime_arm.h"

namespace {

struct Layout {
    const char* name;
    int version;            // 1: The Legacy of Goku. 2: the two later games.
    uint32_t voice_mix;     // (voice*, accum*, count)
    uint32_t refill;        // version 2: (state*). Version 1: no argument.
    uint32_t convert;       // (ringA*, ringB*, accum*, count)
    uint32_t state;         // version 1: the state block's fixed address
    uint32_t accum;         // version 2: offset from the state. Version 1: address.
    double guest_rate;      // FIFO sample rate (Hz)
    // Version 1 picks one of three inner loops per voice (voice + 0x14):
    uint32_t loop_one;      // volume V[0xE] into channel V[0xF] (0 = A, 1 = B)
    uint32_t loop_both;     // volume V[0xE] into both
    uint32_t loop_stereo;   // V[0xE] into A, V[0xF] into B
};

// Where things are in a voice record.
struct VoiceOffsets {
    int size, active, flags, abs_step, loop_start, end;
};
constexpr VoiceOffsets kVoiceV1 = {0x40, 0x0C, 0x0D, 0x18, 0x1C, 0x20};
constexpr VoiceOffsets kVoiceV2 = {0x60, 0x10, 0x11, 0x1C, 0x20, 0x24};

constexpr int kFrac = 14;
constexpr int kRing = 0x400;       // samples from mixing to hearing
constexpr int kBlockMax = 0x200;

// ---- 8-bit de-quantisation (the method of TempleFrog's mixer) ----------------
// The instruments are signed 8-bit PCM: every sample carries up to +-0.5 LSB of
// rounding error, heard as grit that follows the music (worst on soft notes,
// because the engine applies volume after the rounding). A sample is cleaned
// once, off the audio path, by projection onto convex sets: repeatedly
// low-pass the waveform, then put every value back inside the +-0.5 interval
// its 8-bit code allows. The result never moves further from any sample than
// the original rounding did, so transients and real detail stay; smooth
// passages lose the grain. Until a sample is ready the renderer plays the raw
// bytes, so audio never waits on the worker.
struct CleanRegion {
    std::vector<float> y;
    std::atomic<bool> ready{false};
};

class Dequantizer {
public:
    Dequantizer() {
        const char* e = std::getenv("HYPERBOLIC_WEBFOOT_DEQUANT");
        enabled_ = !(e && e[0] == '0');
    }
    ~Dequantizer() {
        {
            std::lock_guard<std::mutex> lk(mu_);
            stop_ = true;
        }
        cv_.notify_all();
        if (worker_.joinable()) worker_.join();
    }

    // Emulation thread only. `raw` is `count` sample bytes at ROM address `addr`.
    std::shared_ptr<CleanRegion> get(uint32_t addr, const uint8_t* raw, std::size_t count) {
        if (!enabled_ || !raw || count < 8 || count > (1u << 20)) return nullptr;
        const uint64_t key = (static_cast<uint64_t>(addr) << 32) | count;
        auto it = cache_.find(key);
        if (it != cache_.end()) return it->second;
        auto r = std::make_shared<CleanRegion>();
        if (cache_.size() > 4096) cache_.clear();   // bound memory; samples re-clean on demand
        cache_[key] = r;
        Job job{r, std::vector<int8_t>(reinterpret_cast<const int8_t*>(raw),
                                       reinterpret_cast<const int8_t*>(raw) + count)};
        {
            std::lock_guard<std::mutex> lk(mu_);
            jobs_.push_back(std::move(job));
            if (!worker_.joinable()) worker_ = std::thread([this] { run(); });
        }
        cv_.notify_one();
        return r;
    }

    std::size_t cleaned() const { return cleaned_.load(); }

private:
    struct Job { std::shared_ptr<CleanRegion> r; std::vector<int8_t> q; };

    void run() {
        for (;;) {
            Job job;
            {
                std::unique_lock<std::mutex> lk(mu_);
                cv_.wait(lk, [this] { return stop_ || !jobs_.empty(); });
                if (stop_) return;
                job = std::move(jobs_.front());
                jobs_.pop_front();
            }
            clean(job);
            ++cleaned_;
        }
    }

    static void clean(Job& job) {
        // Low-pass: 31-tap Hann-windowed sinc at 0.36 cycles/sample (72% of
        // the sample's own Nyquist): above it an 8-bit instrument is mostly
        // rounding noise.
        constexpr int kHalf = 15;
        constexpr double kCut = 0.36;
        constexpr double kPi = 3.14159265358979323846;
        static const std::array<float, 2 * kHalf + 1> h = [] {
            std::array<float, 2 * kHalf + 1> t{};
            double sum = 0.0;
            for (int k = -kHalf; k <= kHalf; ++k) {
                const double x = k;
                const double sinc = k == 0 ? 2.0 * kCut : std::sin(2.0 * kPi * kCut * x) / (kPi * x);
                const double win = 0.5 + 0.5 * std::cos(kPi * x / (kHalf + 1));
                t[k + kHalf] = static_cast<float>(sinc * win);
                sum += sinc * win;
            }
            for (float& v : t) v = static_cast<float>(v / sum);
            return t;
        }();
        const std::size_t n = job.q.size();
        std::vector<float> y(n), tmp(n);
        for (std::size_t i = 0; i < n; ++i) y[i] = job.q[i];
        for (int it = 0; it < 24; ++it) {
            for (std::size_t i = 0; i < n; ++i) {
                float acc = 0.0f;
                for (int k = -kHalf; k <= kHalf; ++k) {
                    const std::ptrdiff_t j = std::clamp<std::ptrdiff_t>(
                        static_cast<std::ptrdiff_t>(i) + k, 0, static_cast<std::ptrdiff_t>(n) - 1);
                    acc += h[k + kHalf] * y[static_cast<std::size_t>(j)];
                }
                tmp[i] = acc;
            }
            for (std::size_t i = 0; i < n; ++i)
                y[i] = std::clamp(tmp[i], job.q[i] - 0.5f, job.q[i] + 0.5f);
        }
        job.r->y = std::move(y);
        job.r->ready.store(true, std::memory_order_release);
    }

    bool enabled_ = true;
    std::map<uint64_t, std::shared_ptr<CleanRegion>> cache_;
    std::mutex mu_;
    std::condition_variable cv_;
    std::deque<Job> jobs_;
    std::thread worker_;
    std::atomic<std::size_t> cleaned_{0};
    bool stop_ = false;
};

// ---- band-limited interpolation ----------------------------------------------
// A 16-tap Lanczos-windowed sinc (a = 8), tabulated over 1024 sub-sample
// phases. Unlike a cubic it stays flat up to the sample's own Nyquist, so the
// instruments keep all the treble they were recorded with, and it leaves none
// of the images a cubic lets through.
constexpr int kTaps = 8;          // each side
constexpr int kPhases = 1024;
struct SincTable {
    float w[kPhases + 1][2 * kTaps];
    SincTable() {
        constexpr double kPi = 3.14159265358979323846;
        for (int ph = 0; ph <= kPhases; ++ph) {
            const double frac = static_cast<double>(ph) / kPhases;
            double sum = 0.0;
            for (int k = 0; k < 2 * kTaps; ++k) {
                const double x = (k - (kTaps - 1)) - frac;
                double v;
                if (std::fabs(x) < 1e-9) v = 1.0;
                else if (std::fabs(x) >= kTaps) v = 0.0;
                else {
                    const double px = kPi * x;
                    v = std::sin(px) / px * std::sin(px / kTaps) / (px / kTaps);
                }
                w[ph][k] = static_cast<float>(v);
                sum += v;
            }
            for (int k = 0; k < 2 * kTaps; ++k) w[ph][k] = static_cast<float>(w[ph][k] / sum);
        }
    }
};
const SincTable& sinc_table() { static const SincTable t; return t; }

// One straight run of a voice: output sample k0.. reads the source at
// pos0 + (k - k0) * step.
struct Piece {
    int k0;
    int n;
    int32_t pos0;
    int32_t step;
};

// One voice_mix call.
struct Segment {
    uint64_t g0 = 0;        // first output sample (count since start)
    int count = 0;
    const int8_t* data = nullptr;
    std::shared_ptr<CleanRegion> clean;   // de-quantised samples, once ready
    int32_t loop_start = 0, end = 0;
    bool loops = false;
    float vol_a = 0, vol_b = 0;
    uint32_t vol_word = 0;
    std::vector<Piece> pieces;
    int silent_from = 0;    // a one-shot that ran out: silent from this k on
};

struct Track {
    std::deque<Segment> segs;
    float gain_a = 0, gain_b = 0;   // smoothed volumes
    int piece_hint = 0;
};

int32_t div_trunc(int32_t a, int32_t b) { return b ? a / b : 0; }

// What voice_mix does with a voice for `count` samples (see the header).
void plan_pieces(Segment& s, int32_t pos, int32_t step, int32_t abs_step, uint8_t flags,
                 int count, int version) {
    int k = 0, rem = count;
    s.silent_from = count;
    auto add = [&](int n, int32_t p, int32_t st) {
        if (n > 0) s.pieces.push_back(Piece{k, n, p, st});
    };
    if (abs_step <= 0) {
        add(rem, pos, 0);
        return;
    }
    if (!(flags & 1)) {                       // one-shot
        const int64_t reach = static_cast<int64_t>(pos) + static_cast<int64_t>(step) * rem;
        if (s.end > reach) {
            add(rem, pos, step);
        } else {
            const int n = std::clamp(div_trunc(s.end + abs_step - 1 - pos, abs_step), 0, rem);
            add(n, pos, step);
            s.silent_from = n;
        }
        return;
    }
    for (int guard = 0; rem > 0 && guard < 4096; ++guard) {
        const int64_t reach = static_cast<int64_t>(pos) + static_cast<int64_t>(step) * rem;
        if (!(flags & 2)) {                   // forward loop
            if (s.end > reach) { add(rem, pos, step); return; }
            const int n = div_trunc(s.end + abs_step - 1 - pos, abs_step);
            if (n <= 0 || n > rem) { add(rem, pos, step); return; }
            add(n, pos, abs_step);
            pos = pos + abs_step * n - (s.end - s.loop_start);
            k += n; rem -= n;
        } else if (flags & 4) {               // ping-pong, going back
            if (!(s.loop_start > reach)) { add(rem, pos, step); return; }
            const int n = div_trunc(pos + abs_step - 1 - s.loop_start, abs_step);
            if (n <= 0 || n > rem) { add(rem, pos, step); return; }
            add(n, pos, step);
            pos = version == 1 ? 2 * s.loop_start - pos - abs_step * n
                               : 2 * s.loop_start - pos + abs_step * n;
            flags &= static_cast<uint8_t>(~4u);
            step = abs_step;
            k += n; rem -= n;
        } else {                              // ping-pong, going forward
            if (s.end > reach) { add(rem, pos, step); return; }
            const int n = div_trunc(s.end + abs_step - 1 - pos, abs_step);
            if (n <= 0 || n > rem) { add(rem, pos, step); return; }
            add(n, pos, step);
            pos = 2 * s.end - pos - abs_step * n - 1;
            flags |= 4;
            step = -abs_step;
            k += n; rem -= n;
        }
    }
}

class WebfootSource final : public gba::ExternalDirectSource {
public:
    explicit WebfootSource(const Layout& layout) : L(layout) {
        auto on = [](const char* name) {
            const char* e = std::getenv(name);
            return e && e[0] && e[0] != '0';
        };
        dump_ = on("HYPERBOLIC_WEBFOOT_DUMP");
        verify_ = on("HYPERBOLIC_WEBFOOT_VERIFY");
        double treble_db = 3.0;
        if (const char* e = std::getenv("HYPERBOLIC_WEBFOOT_TREBLE"); e && e[0])
            treble_db = std::clamp(std::atof(e), -12.0, 12.0);
        treble_gain_ = static_cast<float>(std::pow(10.0, treble_db / 20.0));
    }

    std::size_t hook_pcs(uint32_t* out, std::size_t max) const override {
        const uint32_t pcs[] = {L.voice_mix, L.refill, L.convert};
        std::size_t n = 0;
        for (uint32_t pc : pcs)
            if (n < max) out[n++] = pc;
        return n;
    }

    void on_hook(uint32_t pc, bool, const gba::MemView& mem) override {
        if (pc == L.refill) on_refill(mem);
        else if (pc == L.convert) on_convert(mem);
        else if (pc == L.voice_mix) on_voice(mem);
    }

    bool render(uint32_t grid_rate, float& fifo_a, float& fifo_b) override {
        if (grid_rate == 0) return false;
        play_g_ += L.guest_rate / static_cast<double>(grid_rate);
        ++render_calls_;
        if (!anchored_ || unsupported_ > 0) return false;
        // Nothing mixed for a while (a state load, the engine stopped): let
        // the hardware path play until the engine is heard from again.
        if (play_g_ > static_cast<double>(mixed_total_) + 2.0 * kRing) return false;

        const double t = play_g_;
        // Volume ramps: about 1.5 ms to reach a new level.
        const float ramp = 1.0f - std::exp(-1.0f / (0.0015f * static_cast<float>(grid_rate)));
        float a = 0, b = 0;
        for (auto& [addr, tr] : tracks_) {
            while (!tr.segs.empty() &&
                   t >= static_cast<double>(tr.segs.front().g0 + tr.segs.front().count)) {
                tr.segs.pop_front();
                tr.piece_hint = 0;
            }
            float target_a = 0, target_b = 0, sample = 0;
            if (!tr.segs.empty() && t >= static_cast<double>(tr.segs.front().g0)) {
                const Segment& s = tr.segs.front();
                const double k = t - static_cast<double>(s.g0);
                if (k < s.silent_from && !s.pieces.empty()) {
                    while (tr.piece_hint + 1 < static_cast<int>(s.pieces.size()) &&
                           k >= s.pieces[tr.piece_hint + 1].k0)
                        ++tr.piece_hint;
                    const Piece& p = s.pieces[std::min<std::size_t>(tr.piece_hint, s.pieces.size() - 1)];
                    const double pos = (static_cast<double>(p.pos0) +
                                        (k - p.k0) * static_cast<double>(p.step)) /
                                       static_cast<double>(1 << kFrac);
                    sample = interpolate(s, pos);
                    target_a = s.vol_a;
                    target_b = s.vol_b;
                }
            }
            tr.gain_a += (target_a - tr.gain_a) * ramp;
            tr.gain_b += (target_b - tr.gain_b) * ramp;
            a += sample * tr.gain_a;
            b += sample * tr.gain_b;
        }
        // HYPERBOLIC_WEBFOOT_MUTE=1: play nothing from here, to hear (or
        // record) what reaches the output without going through this mixer.
        static const bool mute = [] {
            const char* e = std::getenv("HYPERBOLIC_WEBFOOT_MUTE");
            return e && e[0] && e[0] != '0';
        }();
        if (treble_gain_ != 1.0f) {
            // Corner near 3.5 kHz.
            const float coeff = 1.0f - std::exp(-2.0f * 3.14159265f * 3500.0f / static_cast<float>(grid_rate));
            a = shelf(a, shelf_a_, coeff);
            b = shelf(b, shelf_b_, coeff);
        }
        fifo_a = mute ? 0.0f : knee(a);
        fifo_b = mute ? 0.0f : knee(b);
        ++rendered_;
        return true;
    }

    void reset() override {
        tracks_.clear();
        anchored_ = false;
        mixed_total_ = 0;
        block_g0_ = 0;
        block_converted_ = 0;
        play_g_ = 0;
        unsupported_ = 0;
        std::fill(std::begin(pred_), std::end(pred_), 0u);
    }

    void log_summary(const char* when) const override {
        std::fprintf(stderr,
                     "[hyperbolic:audio] %s (%s): refills=%llu voice runs=%llu rendered=%llu of %llu "
                     "grid samples, re-anchored %llu times, unsupported voices=%llu\n",
                     L.name, when, refills_, voice_runs_, rendered_, render_calls_, reanchors_,
                     unsupported_total_);
        std::fprintf(stderr, "[hyperbolic:audio] instrument samples cleaned: %zu\n", dequant_.cleaned());
        if (unknown_loops_)
            std::fprintf(stderr, "[hyperbolic:audio] %llu voice runs used an inner loop this mixer "
                                 "does not know\n", unknown_loops_);
        if (verify_)
            std::fprintf(stderr,
                         "[hyperbolic:audio] verify: %llu of %llu mixed samples identical to the "
                         "game's own (%llu differ)\n",
                         verify_ok_, verify_ok_ + verify_bad_, verify_bad_);
    }

private:
    static float knee(float x) {
        // The game clamps at +-127 (8-bit). Stay linear to 96, then ease in.
        const float ax = std::fabs(x);
        if (ax <= 96.0f) return x;
        const float y = 96.0f + 31.0f * std::tanh((ax - 96.0f) / 31.0f);
        return x < 0 ? -y : y;
    }

    // Sample `i` of a voice, staying inside what the voice can reach.
    static float tap(const Segment& s, int i) {
        const int end = s.end >> kFrac;
        const int ls = s.loop_start >> kFrac;
        if (i < 0) i = 0;
        if (i >= end) {
            if (s.loops && end > ls) i = ls + (i - end) % (end - ls);
            else i = end - 1;
        }
        if (i < 0) return 0.0f;
        if (s.clean && s.clean->ready.load(std::memory_order_acquire) &&
            static_cast<std::size_t>(i) < s.clean->y.size())
            return s.clean->y[static_cast<std::size_t>(i)];
        return static_cast<float>(s.data[i]);
    }

    static float interpolate(const Segment& s, double pos) {
        const double fl = std::floor(pos);
        const int i = static_cast<int>(fl);
        const float* w = sinc_table().w[static_cast<int>((pos - fl) * kPhases + 0.5)];
        float acc = 0.0f;
        for (int k = 0; k < 2 * kTaps; ++k) acc += w[k] * tap(s, i + k - (kTaps - 1));
        return acc;
    }

    // First-order treble shelf: x plus a share of x's high-passed part.
    float shelf(float x, float& lp_state, float coeff) const {
        lp_state += (x - lp_state) * coeff;
        return x + (treble_gain_ - 1.0f) * (x - lp_state);
    }

    void on_refill(const gba::MemView& mem) {
        ++refills_;
        state_ = L.version == 1 ? L.state : g_cpu.R[0];
        const uint32_t pos_at = L.version == 1 ? 8u : 4u;
        uint32_t pos = 0, mixed = 0;
        if (!mem.u32(state_ + pos_at, pos) || !mem.u32(state_ + pos_at + 4, mixed)) return;
        const uint32_t n = (pos - mixed) & (kRing - 1);
        // The play cursor, counted like the mixed samples: what was mixed
        // before this call plus the n played since, minus one lap.
        const double now = static_cast<double>(mixed_total_) + n - kRing;
        if (dump_ && refills_ % 10 == 0 && refills_ < 1500)
            std::fprintf(stderr, "WF pll #%llu n=%u now-play=%.1f render_calls=%llu\n", refills_, n,
                         now - play_g_, render_calls_);
        if (!anchored_ || std::fabs(play_g_ - now) > 96.0) {
            if (anchored_) ++reanchors_;
            play_g_ = now;
            anchored_ = true;
            since_anchor_ = 0;
        } else {
            // The IRQ reports the cursor in steps of 16 samples: follow its
            // average rather than jumping. Quickly at first (a fresh anchor
            // can be a few milliseconds off), then slowly.
            play_g_ += (now - play_g_) * (++since_anchor_ < 400 ? 0.01 : 0.001);
        }
        if (n >= (L.version == 1 ? 0x41u : 0x40u)) {
            // The blocks of this refill start where the last one ended.
            block_g0_ = mixed_total_;
            block_converted_ = 0;
            mixed_total_ += n;
            fresh_block_ = true;
        }
        if (dump_ && refills_ <= 6)
            std::fprintf(stderr, "WF refill #%llu state=%08X pos=%X mixed=%X n=%X\n", refills_,
                         state_, pos, mixed, n);
    }

    // convert(ringA, ringB, accum, count): one or two calls per block.
    void on_convert(const gba::MemView& mem) {
        const uint32_t accum = g_cpu.R[2];
        const uint32_t count = g_cpu.R[3];
        const uint32_t base = accum_base();
        if (!state_ || accum < base || count > kBlockMax) return;
        const uint32_t off = (accum - base) / 4;
        if (verify_ && off + count <= kBlockMax) {
            for (uint32_t i = 0; i < count; ++i) {
                uint32_t have = 0;
                if (!mem.u32(accum + i * 4, have)) continue;
                if (have == pred_[off + i]) ++verify_ok_;
                else if (++verify_bad_ <= 8)
                    std::fprintf(stderr, "WF verify: block sample %u game=%08X mine=%08X\n", off + i,
                                 have, pred_[off + i]);
            }
        }
        block_converted_ += count;
        block_open_ = false;   // the next voice run starts a new block
    }

    void on_voice(const gba::MemView& mem) {
        const uint32_t v = g_cpu.R[0];
        const uint32_t accum = g_cpu.R[1];
        const int count = static_cast<int>(g_cpu.R[2]);
        if (!state_ || count <= 0 || count > kBlockMax) return;
        const uint32_t base = accum_base();
        if (accum < base) return;
        const int off = static_cast<int>((accum - base) / 4);
        if (off + count > kBlockMax) return;
        if (!block_open_) {
            // First run of a new block: it starts after what was converted.
            if (!fresh_block_) block_g0_ += block_converted_;
            fresh_block_ = false;
            block_converted_ = 0;
            block_open_ = true;
            std::fill(std::begin(pred_), std::end(pred_), 0u);
        }
        const VoiceOffsets& O = L.version == 1 ? kVoiceV1 : kVoiceV2;
        const uint8_t* p = mem.slice(v, static_cast<std::size_t>(O.size));
        if (!p || !(p[O.active] & 1)) return;
        ++voice_runs_;
        auto w = [&](int o) { uint32_t x; std::memcpy(&x, p + o, 4); return x; };
        Segment s;
        s.g0 = block_g0_ + static_cast<uint64_t>(off);
        s.count = count;
        s.loop_start = static_cast<int32_t>(w(O.loop_start));
        s.end = static_cast<int32_t>(w(O.end));
        s.loops = (p[O.flags] & 1) != 0;
        if (L.version == 1) {
            // Which inner loop the game picked says where the volumes go.
            const uint32_t fn = w(0x14) & ~1u;
            uint32_t a = 0, b = 0;
            if (fn == L.loop_one) (p[0x0F] ? b : a) = p[0x0E];
            else if (fn == L.loop_both) a = b = p[0x0E];
            else if (fn == L.loop_stereo) { a = p[0x0E]; b = p[0x0F]; }
            else if (p[0x0E] || p[0x0F]) ++unknown_loops_;
            s.vol_word = a | (b << 16);
        } else {
            s.vol_word = w(0x0C);
        }
        s.vol_a = static_cast<float>(s.vol_word & 0xFFFFu) / 64.0f;
        s.vol_b = static_cast<float>(s.vol_word >> 16) / 64.0f;
        const uint32_t ptr = w(0x08);
        const int samples = s.end >> kFrac;
        const uint8_t* data = samples > 0 ? mem.slice(ptr, static_cast<std::size_t>(samples) + 1) : nullptr;
        if (dump_ && dumped_ < 60) {
            ++dumped_;
            std::fprintf(stderr, "WF voice=%08X g0=%llu count=%d pos=%08X step=%08X ptr=%08X vol=%08X "
                                 "flags=%02X loop=%08X end=%08X\n", v, static_cast<unsigned long long>(s.g0),
                         count, w(0), w(4), ptr, s.vol_word, p[O.flags], w(O.loop_start), w(O.end));
        }
        // Samples live in the ROM, which stays put for the session. A voice
        // playing from RAM could change under us: keep the hardware mix then.
        if (!data || (ptr >> 24) != 0x08) {
            if (s.vol_word != 0) {
                ++unsupported_total_;
                unsupported_ = 1;
                unsupported_until_ = s.g0 + count + kRing;
            }
            return;
        }
        if (unsupported_ && s.g0 > unsupported_until_) unsupported_ = 0;
        s.data = reinterpret_cast<const int8_t*>(data);
        s.clean = dequant_.get(ptr, data, static_cast<std::size_t>(samples));
        plan_pieces(s, static_cast<int32_t>(w(0)), static_cast<int32_t>(w(4)),
                    static_cast<int32_t>(w(O.abs_step)), p[O.flags], count, L.version);
        if (verify_ && s.vol_word != 0) {
            for (const Piece& pc : s.pieces) {
                int64_t pos = pc.pos0;
                for (int i = 0; i < pc.n; ++i, pos += pc.step) {
                    const int idx = static_cast<int>(pos >> kFrac);
                    const int32_t smp = (idx >= 0 && idx <= samples) ? s.data[idx] : 0;
                    uint32_t& acc = pred_[off + pc.k0 + i];
                    if (L.version == 1) {
                        // Two separate 16-bit sums.
                        const uint32_t lo = (acc + (s.vol_word & 0xFFFFu) * static_cast<uint32_t>(smp)) & 0xFFFFu;
                        const uint32_t hi = ((acc >> 16) + (s.vol_word >> 16) * static_cast<uint32_t>(smp)) & 0xFFFFu;
                        acc = lo | (hi << 16);
                    } else {
                        // One 32-bit multiply-add carries both.
                        acc += s.vol_word * static_cast<uint32_t>(smp);
                    }
                }
            }
        }
        if (s.vol_word == 0) return;   // silent run: nothing to play
        Track& tr = tracks_[v];
        if (tr.segs.size() > 64) tr.segs.pop_front();
        tr.segs.push_back(std::move(s));
    }

    uint32_t accum_base() const { return L.version == 1 ? L.accum : state_ + L.accum; }

    const Layout L;
    unsigned long long unknown_loops_ = 0;
    unsigned since_anchor_ = 0;
    Dequantizer dequant_;
    float treble_gain_ = 1.0f;
    float shelf_a_ = 0.0f, shelf_b_ = 0.0f;
    bool dump_ = false, verify_ = false;
    uint32_t state_ = 0;
    std::map<uint32_t, Track> tracks_;
    bool anchored_ = false, block_open_ = false, fresh_block_ = false;
    uint64_t mixed_total_ = 0, block_g0_ = 0, block_converted_ = 0;
    double play_g_ = 0;
    int unsupported_ = 0;
    uint64_t unsupported_until_ = 0;
    uint32_t pred_[kBlockMax] = {};
    int dumped_ = 0;
    unsigned long long refills_ = 0, voice_runs_ = 0, rendered_ = 0, render_calls_ = 0,
                       reanchors_ = 0, unsupported_total_ = 0, verify_ok_ = 0, verify_bad_ = 0;
};

}  // namespace

gba::ExternalDirectSource* hyperbolic_webfoot_source(const char* game_id) {
    // Buu's Fury (USA). The FIFO timer runs at 2^24 / 1050 Hz.
    static WebfootSource buu(Layout{"Buu's Fury", 2, 0x0803E152u, 0x0803F296u, 0x080491B4u, 0,
                                    0x9C4u, 16777216.0 / 1050.0, 0, 0, 0});
    // The Legacy of Goku II (USA): the same engine and rate, other addresses.
    static WebfootSource log2(Layout{"The Legacy of Goku II", 2, 0x0801FA72u, 0x08020BD8u,
                                     0x080236F0u, 0, 0x9C4u, 16777216.0 / 1050.0, 0, 0, 0});
    // The Legacy of Goku (USA): the engine's first version, at 2^24 / 1200 Hz.
    static WebfootSource log(Layout{"The Legacy of Goku", 1, 0x0800A80Eu, 0x0800AB3Eu, 0x08008A60u,
                                    0x03003D2Cu, 0x03003F90u, 16777216.0 / 1200.0, 0x03003D44u,
                                    0x03003DECu, 0x03003EBCu});
    if (std::strcmp(game_id, "buu") == 0) return &buu;
    if (std::strcmp(game_id, "log2") == 0) return &log2;
    if (std::strcmp(game_id, "log") == 0) return &log;
    return nullptr;
}
