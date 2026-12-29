# Frame times

Measured with `tools\perf\run_suite.ps1` on 2026-11-27, on one Windows 11 PC (2560x1440, 280 Hz display, Direct3D 11
renderer). Every number comes from per-frame timings of real windowed runs, not from an fps average. The raw CSVs
and reports are under `build\captures\perf\<label>\<game>\` (not in git).

## What a run is

Each game has one scripted route from power-on with a fresh save (`tools\perf\make_trace.py`): boot and logos, the
menus, the opening scenes and dialogue, then walking around the first area with an attack swing every second. Each
route is run four times, two "cold" (the runtime's `recomp_cache` cleared first) and two "warm".

| Game | Frames | Segments |
| --- | ---: | --- |
| The Legacy of Goku | 7,800 | boot 0, menus 1200, story text 1400, overworld 2700 |
| The Legacy of Goku II | 8,400 | boot 0, menus 1500, dialogue 2300, overworld 3400 |
| Buu's Fury | 10,800 | boot 0, menus 900, intro scenes 1400, dialogue 5000, overworld 6900 |

Not covered yet: a real fight (the route only swings at the air), later areas, the pause menu and saving, and the
adaptive widescreen. Cold and warm runs are the same in practice on this route: it stays in code that is
built ahead of time. Some later parts of the games run in a slower fallback mode.

## Results

Target frame time is 16.743 ms (59.73 Hz). "Lows" are the average of the slowest 1% and 0.1% of frames, as fps.
"Stutter" counts consecutive frames that differ by more than 4 ms. The figures are the worst of the four runs.

| Build | Game | 1% low | 0.1% low | p99.9 | Max | Over 25 ms | Over 50 ms | Stutter |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Hyperbolic, before the fix | The Legacy of Goku | 46.9 | 27.9 | 33.6 ms | 50.4 ms | 18 | 1 | 36 |
| Hyperbolic | The Legacy of Goku | 55.7 | 42.2 | 17.5 ms | 50.5 ms | 2 | 1 | 4 |
| mstan standalone (8923b79) | The Legacy of Goku | 57.9 | 57.2 | 17.4 ms | 17.7 ms | 0 | 0 | 0 |
| Hyperbolic, before the fix | The Legacy of Goku II | 57.1 | 50.8 | 17.5 ms | 33.5 ms | 1 | 0 | 2 |
| Hyperbolic | The Legacy of Goku II | 57.8 | 56.9 | 17.5 ms | 17.8 ms | 0 | 0 | 0 |
| mstan standalone (v0.0.6) | The Legacy of Goku II | 56.9 | 48.6 | 17.4 ms | 33.5 ms | 2 | 0 | 4 |
| Hyperbolic, before the fix | Buu's Fury | 53.1 | 31.0 | 17.7 ms | 34.4 ms | 10 | 0 | 20 |
| Hyperbolic | Buu's Fury | 57.9 | 57.0 | 17.4 ms | 18.0 ms | 0 | 0 | 0 |
| mstan standalone (v0.0.10) | Buu's Fury | 53.1 | 31.0 | 18.1 ms | 34.0 ms | 10 | 0 | 20 |

In the overworld segment every build holds the target: 1% lows of 57.7 to 57.9 fps and no frame over 19 ms in any
Hyperbolic run. One run of mstan's Legacy of Goku II build had a single 25.6 ms frame there; it did not repeat.

Present pacing: 99.8% to 100% of frames within 2 ms of the target in every run.

## The long frames, and their cause

Every frame over 25 ms in the first measurement was a present that covered two game frames, at the same frame
number in all four runs, during scene loads and logo changes (Buu's Fury: frames 944, 1466, 1652, 2204, 2402, 2409,
3405, 3548, 4821, 4828). The host was idle in each: the time is in the pacer, not in the game, the renderer or the
present.

Cause: gbarecomp presents a frame when the game yields at VBlank, and it can only yield once the game is back in
User/System mode outside an interrupt handler. These games do long work inside the VBlank handler when a scene
loads. When that ran past the end of the frame, the runtime saw its frame counter two ahead, waited two frame times
on that present, and then saw no change at the next VBlank and skipped that picture entirely. One picture stayed up
for 33 ms and the next was never shown.

Fix (gbarecomp `1b43a93` and `82a75d1` on Hyperbolic's branch): the late present is paced as the one frame it is, and
the following picture is presented too. The game's own execution is untouched: step count, cycle count and end
state of a route are identical with and without it. mstan's Buu's Fury and Legacy of Goku II builds show the same
long frames at the same frame numbers, so this is in the shared engine and worth offering upstream.

mstan's Legacy of Goku build pins an older engine that drops the same pictures (it presents the same number of
frames as Hyperbolic did before the fix) but does not wait for them, so its frame times look clean while the game
briefly runs ahead of real time.

Still there in The Legacy of Goku on Hyperbolic:

- Frame 272, 50 ms, once at start-up: the game runs two frames with interrupts off right after the BIOS logo and
  cannot yield (`GBARECOMP_PRESENT_SKIP_TRACE=1` reports it at PC 0x08009702). The screen is between logos.
- Frame 1195, 33 ms, once at the change to the title screen. Cause not found yet: it is not caught by the fix and
  not reported by the skip trace.

## Running it

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools\perf\run_suite.ps1 -Game all -Label mychange
```

Each game is compared with `tools\perf\baseline_<game>.json` and the run fails when the lows are more than 2% worse
or there are more long frames. `-SaveBaseline` replaces the baselines. `-Standalone -Exe <exe> -StandaloneDir <dir>
-Rom <rom> -Bios <bios>` runs one game's route on a standalone port; `tools\perf\build_standalone.sh` builds mstan's
three from source.

On Linux and the Steam Deck, `tools/perf/run_suite.sh` runs the same routes, with the same CSVs and the same report:

```bash
tools/perf/run_suite.sh -g all -l mychange -e ~/.local/share/Hyperbolic/Hyperbolic   # the AppImage's copy
tools/perf/run_suite.sh -g all -l mychange -e build/Hyperbolic                       # a source build
```

The games must be built first (start each one once). It compares with `tools/perf/baseline_linux_<game>.json`, not
with the Windows baselines, which come from another machine and OS; `--save-baseline` makes the Linux ones.

## Linux: a low-end laptop (28 Nov 2026)

The AppImage built by GitHub Actions (`Hyperbolic-0.1.0-linux-x86_64.AppImage`) on a Linux Mint 22.3 laptop:
Intel Core i5-10210U, integrated Intel UHD 620, 16 GB, X11 (Cinnamon), 1920x1080 at 60 Hz, on mains power.
`run_suite.sh -g all`, two cold and two warm runs per game, enhanced audio on, real BIOS. These runs are the Linux
baselines (`tools/perf/baseline_linux_<game>.json`).

| Game | Avg fps | 1% low | 0.1% low | Longest frame | Over 25 ms | Stutter |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| The Legacy of Goku | 59.72 | 57.46 | 43.4 | 50.2 ms | 2 | 4 |
| The Legacy of Goku II | 59.74 | 59.64-59.67 | 59.39-59.64 | 16.8-17.0 ms | 0 | 0 |
| Buu's Fury | 59.74 | 59.61-59.67 | 59.09-59.65 | 16.8-18.5 ms | 0 | 0 |

The Legacy of Goku's two long frames are the same two as on Windows, in every run: frame 272 (50 ms, between the
logos) and frame 1195 (33 ms, as the title appears), both from the game itself (see above). Its menus, story text
and overworld have no frame over 16.8 ms. Cold and warm runs match: no compile or load hitches. Present pacing was
within 2 ms of the target on 99.97-100% of frames.

On the same laptop, building all three games and the BIOS from the ROMs (`--prepare`, cold Zig cache) took 2 min
5 s, and each game's frame 1200 rendered headless was bit-identical to the Windows build's. Not measured yet: a
Steam Deck, Wayland, and a person playing.

## Widescreen and enhanced audio

The same suite, later the same day, with each feature switched on, compared with the baselines above.

**Adaptive widescreen** (`-Widescreen`, 288 pixels wide): all twelve runs pass. No frame over 19 ms in The Legacy of
Goku II or Buu's Fury; The Legacy of Goku keeps its two start-up frames. In Buu's Fury's overworld the game's own
work per frame goes from about 1.5 ms to about 4.9 ms.

**Enhanced audio** (on by default; the final version with cleaned samples and sinc interpolation): it adds 0.15 to
0.2 ms of game time per frame in each game.

| Game | Runs passing | 1% low | 0.1% low | Over 25 ms |
| --- | --- | ---: | ---: | --- |
| The Legacy of Goku | 4 of 4 | 55.8 | 42.1 | 2 (the start-up frames) |
| The Legacy of Goku II | 4 of 4 | 57.8 | 56.9 | 0 |
| Buu's Fury | 7 of 8 | 57.8 | 57.0 | 0, except one run |

One Buu's Fury run had two stalls of about 100 ms, four seconds apart, in the overworld (frames 8254 and 8474), with
the time in the game step, which normally takes under 2 ms there. It did not repeat in the three other runs of that
suite or in four more runs afterwards. Audio clips were being played on the PC during that run; the cause is not
established. An earlier, similar one-off in The Legacy of Goku II (13 frames over 25 ms in one run, while other
work was running on the PC) did not repeat in eight later runs either.

## Controller plug and unplug froze the game (found and fixed 28 Nov 2026)

The Buu's Fury stalls on the real BIOS were not the game. Two of eight timed runs had bursts of 0.25 to 0.46 s
freezes in the first minute; twenty more runs of the same opening (`tools/perf/stall_hunt.py`, 12 uncapped and 8
real time) had none. Windows logged the DualSense dropping off USB ("surprise removed", Kernel-PnP event 1010) at
16:31:15 on 27 Nov, the same second as the second burst (16:31:15 to 16:31:18). The first burst (about 16:25:03 to
16:25:11) has no device event; other work was running on the PC then, so its cause is not proven.

Confirmed on purpose: a 2-minute real-time run while the DualSense's USB cable was pulled and plugged back several
times (`stall_hunt.py --runs 1 --frames 7500 --label unplug-before`) had **71 freezes of 130 to 196 ms** (3.1 s in
all), several after each plug or unplug and spread over a few seconds, and 277 ms of audio running dry.

Why: the engine pumps SDL events from inside the game step every 512 dispatched blocks
(`gbarecomp/src/runtime/runtime.cpp`, `pump_host_input()` in the dispatch loop) as well as once per frame. After a
device change SDL 2.32 re-scans game devices (HIDAPI, DirectInput, RawInput, XInput) during the next event pump, on
that thread, which is the game thread. The frame-phase CSV books it as game time (`guest_us`). The same happens in
mstan's own builds; it is the shared engine, not Hyperbolic's code.

SDL's raw-input driver made it worse: it listens on SDL's device-notification window, which belonged to the game
thread, and takes the same joystick lock for every device change and pad report.

**Fix** (gbarecomp `hyperbolic/main` `99f73b0`, `host_window.cpp`; `src/main.cpp`): SDL's device notifications run
on SDL's own joystick thread (`SDL_HINT_JOYSTICK_THREAD`), `SDL_PumpEvents` no longer updates joysticks
(`SDL_HINT_AUTO_UPDATE_JOYSTICKS=0`), and a controller thread calls `SDL_JoystickUpdate` every 2 ms. The game thread
uses SDL's controller API only while the controller thread is between updates (it waits at most 0.5 ms); during a
re-scan it keeps the last controller state and leaves controller events queued for the next pump. ImGui's backend
no longer opens controllers itself. Desktop only; `GBARECOMP_PAD_THREAD=0` restores the old path.

**After** (`--label unplug-after2`, 1 minute, DualSense unplugged and replugged six times): no game step over
6.4 ms, longest frame gap 21.7 ms, no audio running dry. The controller thread took 36 re-scans over 20 ms (up to
166 ms) without the game noticing; 306 pumps went without the controller for a moment. A first attempt that only
moved `SDL_JoystickUpdate` still froze 135 to 175 ms per plug, because of the raw-input window above.

## Buu's Fury on the real BIOS, and the controller fix (28 Nov 2026)

After all three games moved to the player's BIOS, Buu's Fury's route became 285 frames longer (11,085 frames; see
`tools/perf/make_trace.py`). Its earlier stalls on the real BIOS were the controller freeze above. With the fix,
all three games were timed again (`run_suite.ps1 -Label padthread -Repeats 1`: one cold and one warm run each;
cold and warm behave alike because all three games run fully static):

| Game | Run | 1% low | 0.1% low | p99.9 | Longest | Over 25 ms | Stutter |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| The Legacy of Goku | cold / warm | 55.9 / 55.9 | 42.4 / 42.5 | 17.4 / 17.4 ms | 50.5 / 50.6 ms | 2 / 2 | 4 / 4 |
| The Legacy of Goku II | cold / warm | 58.0 / 57.9 | 57.3 / 56.5 | 17.3 / 17.4 ms | 17.5 / 19.2 ms | 0 / 0 | 0 / 0 |
| Buu's Fury | cold / warm | 58.1 / 57.8 | 57.8 / 57.1 | 17.3 / 17.5 ms | 17.4 / 17.7 ms | 0 / 0 | 0 / 0 |

The Legacy of Goku and The Legacy of Goku II match their baselines; The Legacy of Goku keeps its two start-up frames
(272 and 1195). Buu's Fury's run is the new `tools/perf/baseline_buu.json`. The controller thread's slowest update
in these runs was 0.3 ms, and no pump went without the controller. (Gemini was open in Chrome during the Buu's Fury
runs; neither showed a hitch.)
