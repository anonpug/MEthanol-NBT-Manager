# MEthanol optimization and readiness notes

## What the target build is for

MEthanol's target is BMW NBT Evo iDrive 6 through NBT Manager. The locked ARM build is a launch and layout check, not the operational planner and not an installable release. No synthetic fuel quantities belong in the vehicle binary. Desktop/offscreen runs are tests only.

## Design and performance rules

- Preserve the 1280 × 480 graphite dashboard, three panels, one preset row, separate OPTION settings and large fuel amounts. Verify scaling at 800 × 480 and 1440 × 540 instead of assuming every screen has the same geometry.
- Keep BMW-style orange as the default and give accent selection a clear way back to that default. Selection color must not replace labels, focus or warnings, and changing color does not change the active fuel plan.
- Measure exact baseline and candidate using the same [pinned NBTFoundry ABI and toolchain](https://github.com/NBTFoundry/sdk/blob/c3399906da518ff4d2f926921561b990761aa5e0/docs/native-apps.md). Report development module file size separately from loaded memory. The locked module does not include the full planner UI, so neither number predicts the eventual install size. Describe renderer numbers as off-car measurements.
- Prefer reducing repeated rendering and unused release metadata over replacing a working C/C++ integration. A rewrite that still links the same graphics runtime and fonts is not a demonstrated size win.

## ARM development module size

Against the clean `961d1231` baseline, the locked ARM module went from **2,050,288 to 1,937,100 bytes** (5.5% smaller). The build uses size optimization for the app and omits nonloaded DWARF debug sections by default. The same pinned SDK, ABI note, verification symbols, unwind data, and fonts are retained. A separate diagnostic build can keep DWARF. This is not the size of a finished install package.

## Off-car rendering measurements

The dashboard replaces the many small gauge/stripe objects with a small number of bounded draw primitives. The Live Data chart uses a single polyline rather than separate objects for each tiny segment. These changes reduce SDK scene work without a new framebuffer or image asset. In a seven-run host benchmark (24 forced full frames per run, pinned SDK), the median locked dashboard at 1280 × 480 fell from 2.840 ms to 1.016 ms and direct LVGL objects fell from 211 to 52. At 800 × 480 it was 2.326 → 0.674 ms; at 1440 × 540, 2.864 → 1.203 ms. The preview Live Data chart with all 12 points used 56 objects instead of 228 in a separate count, and chronological chart ordering was verified through wraparound. The portable state struct measured 1,256 bytes on the pinned ARM compiler, down from 1,520; the current locked ARM app does not instantiate that full planner state. A second alternating baseline/candidate harness measured 1.795 → 1.174 ms at 1280 × 480. It also checked 48 frames spanning eight dimensions and six states: every pixel matched except the deliberate accent underline. These are off-car drawings, not car frame rate or latency.

## Idle and health checks

The entry point validates the first frame before READY, sends healthy idle beats without repaints, and separates health-check mode from real SHOW requests. It frees the rendered frame while keeping the health-check lease. A 12-launch Linux fixture measured resident memory 100 ms after READY at 6,180 → 3,626 KiB median. This is a headless check measurement, not planner memory on the car. The normal X11 path could not be run in this environment; an off-car software GL surface separately verified accent update, idle frame behavior, SHOW, and clean stop.

## Input response and idle work after 0.5.0-beta.4

The main loop used to sleep a fixed 25 ms between passes, so a turn or press waited up to that long before it was looked at. It now sleeps on the controller and touch descriptors with the SDK's own `Window::wait`, for at most 50 ms (`src/input_wait.hpp`). A wait that ends early without bringing input is followed by the old 25 ms sleep, so a closed link, or a build without `poll()`, can't make the loop spin.

Measured on Linux with the real entry point, SDK controller messages and a software-rendered X11 screen, two alternating runs of 60 presses each. These are not car timings.

| | 0.5.0-beta.4 | Now |
| --- | --- | --- |
| Press to changed screen, median | 17 to 18 ms | 7 ms |
| Press to changed screen, slowest | 31 ms | 9 ms |
| Loop passes a second while idle | 40 | 20 |
| CPU time while idle | 3.2 to 3.5 ms a second | 1.9 ms a second |

The same 340 scripted turns, presses and tilts gave the same screen after every step, the same phone page text and the same saved file with both programs. `make check-lifecycle` checks the wake-up, the idle pace and a lost controller link.

Looked at and left alone, because the gain is too small for the risk:

- **Recipes and the phone page.** One second's work (readings, plan, save check and all phone recipes) takes about 5 microseconds on the same PC. Caching it could only add stale values.
- **Drawing.** A full dashboard takes about 1.3 ms at 1280 x 480 there, most of it LVGL's own fills and letters.
- **Program size.** Building our own code for size saves 27 KB of a 2.3 MB program. Most of the rest is the SDK's fonts, pictures and libraries, which it links as a whole.
- **Logs and retries.** A refused frame is logged once per run of refusals and tried again every 250 ms; engine status is logged only when it changes; a failed save is retried four times, 15 s apart.

## Accent compatibility

The shared palette has six named choices: BMW-style orange, electric blue, neon green, ultraviolet, race red and racing yellow. A paler color saved by a version before 1.0.0 loads as the one that replaced it. An unknown or absent preference falls back to orange. The draft app declaration uses Manager's normal named app settings flow for the target (OPTION on the app's row in Manager, where supported). Persistence belongs to Manager's signed settings mechanism, not a direct write from MEthanol. No private keys or signed package are provided. The module treats the setting as visual only. In the pinned ARM layout, the default or chosen accent colors the thin header underline; the warning, lock message, and gauge retain distinct colors. It does not use accent, phone connectivity or a Manager setting to change fuel inputs.

## Before a car test

Use the documented [NBT Manager developer route](https://nbtfoundry.github.io/developers.html), after verifying the exact head-unit build and recovery path. The target planner still needs preemption handling, physical rotary control and first-frame readiness verified on the car, then a privately signed package tested with the car stopped. Live capacity estimation needs its own independently verified sources.

## Acceptance checklist

1. Run the installer's read-only Connect step over wired ENET. Record the detected firmware and compatibility result, with identifiers redacted. Stop on any access or install prompt.
2. For a test release, verify the installed Manager/runner combination, signing identity, and recovery route. Do not assume coexistence with other installed apps from a format check.
3. Confirm that stale or missing readings, camera or parking-aid preemption, and focus loss never leave an old value shown as current.
4. Verify opening, showing, changing the cosmetic accent, closing, and recovery on the actual display. Use manual fuel inputs first. Do not treat a reported fuel level as measured tank capacity.

## Additional stability fixes

Invalid readings cannot become valid by replaying the same producer timestamp. Chart recording no longer copies the history window for each sample and retained samples stay in order. The blend solver also accepts a representable minimum fill that was previously rejected by an overly strict numerical boundary. Builds reject floating-point options that would discard invalid-data checks.

The blend suite, including 16,000 seeded cases and subnormal edge cases, also ran against the pinned ARM compiler's math object under Cortex-A9 user-mode emulation. This is a math check, not an iDrive or QNX simulation. Full-width source labels were checked on actual SDK frames; long labels can use spare space without moving the right-aligned values that already fit.

## Verification gates for an off-car candidate

1. Run the portable and offscreen UI regression suites from a clean checkout, including invalid and repeated sensor fixtures and every accent choice.
2. Compare actual SDK frames against the prior layout at 1280 × 480 and at both alternate sizes. Explain any intended changes; do not replace screenshots with mockups.
3. Rebuild the ARM module from frozen sources, verify the module against the pinned SDK, check no-preview boundaries, and repeat the build to detect unstable output. None of these replaces the acceptance checklist.
