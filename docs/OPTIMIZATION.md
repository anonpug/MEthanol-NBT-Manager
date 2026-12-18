# MEthanol optimization and readiness notes

## What the target build is for

MEthanol's target is BMW NBT Evo iDrive 6 through NBT Manager. The locked ARM build is a launch and layout check, not the operational planner and not an installable release. No synthetic fuel quantities belong in the vehicle binary. Desktop/offscreen runs are tests only.

## Design and performance rules

- Preserve the 1280 × 480 graphite dashboard, three panels, one preset row, separate OPTION settings and large fuel amounts. Verify scaling at 800 × 480 and 1440 × 540 instead of assuming every screen has the same geometry.
- Keep BMW-style orange as the default and give accent selection a clear way back to that default. Selection color must not replace labels, focus or warnings, and changing color does not change the active fuel plan.
- Measure exact baseline and candidate using the same [pinned NBTFoundry ABI and toolchain](https://github.com/NBTFoundry/sdk/blob/0ea6d572efcde40a8f32a22d41b224fd50cd980b/docs/native-apps.md). Report development module file size separately from loaded memory. The locked module does not include the full planner UI, so neither number predicts the eventual install size. Describe renderer numbers as off-car measurements.
- Prefer reducing repeated rendering and unused release metadata over replacing a working C/C++ integration. A rewrite that still links the same graphics runtime and fonts is not a demonstrated size win.

## ARM development module size

Against the clean `961d1231` baseline, the locked ARM module went from **2,050,288 to 1,937,100 bytes** (5.5% smaller). The build uses size optimization for the app and omits nonloaded DWARF debug sections by default. The same pinned SDK, ABI note, verification symbols, unwind data, and fonts are retained. A separate diagnostic build can keep DWARF. This is not the size of a finished install package.

## Off-car rendering measurements

The dashboard replaces the many small gauge/stripe objects with a small number of bounded draw primitives. The Live Data chart uses a single polyline rather than separate objects for each tiny segment. These changes reduce SDK scene work without a new framebuffer or image asset. In a seven-run host benchmark (24 forced full frames per run, pinned SDK), the median locked dashboard at 1280 × 480 fell from 2.840 ms to 1.016 ms and direct LVGL objects fell from 211 to 52. At 800 × 480 it was 2.326 → 0.674 ms; at 1440 × 540, 2.864 → 1.203 ms. The preview Live Data chart with all 12 points used 56 objects instead of 228 in a separate count, and chronological chart ordering was verified through wraparound. The portable state struct measured 1,256 bytes on the pinned ARM compiler, down from 1,520; the current locked ARM app does not instantiate that full planner state. A second alternating baseline/candidate harness measured 1.795 → 1.174 ms at 1280 × 480. It also checked 48 frames spanning eight dimensions and six states: every pixel matched except the deliberate accent underline. These are off-car drawings, not car frame rate or latency.

## Idle and health checks

The entry point validates the first frame before READY, sends healthy idle beats without repaints, and separates health-check mode from real SHOW requests. It frees the rendered frame while keeping the health-check lease. A 12-launch Linux fixture measured resident memory 100 ms after READY at 6,180 → 3,626 KiB median. This is a headless check measurement, not planner memory on the car. The normal X11 path could not be run in this environment; an off-car software GL surface separately verified accent update, idle frame behavior, SHOW, and clean stop.

## Accent compatibility

The shared palette has five named choices: BMW-style orange, blue, green, lavender and rose. An unknown or absent preference falls back to orange. The draft app declaration uses Manager's normal named app settings flow for the target (OPTION on the app's row in Manager, where supported). Persistence belongs to Manager's signed settings mechanism, not a direct write from MEthanol. No private keys or signed package are provided. The module treats the setting as visual only. In the pinned ARM layout, the default or chosen accent colors the thin header underline; the warning, lock message, and gauge retain distinct colors. It does not use accent, phone connectivity or a Manager setting to change fuel inputs, unlock planner controls or infer whether the car is parked.

## Gate for a car test

Use the documented [NBT Manager developer route](https://nbtfoundry.github.io/developers.html), after verifying the exact head-unit build and recovery path. There still needs to be a target planner with verified, fresh Park and zero-speed inputs, preemption handling, physical rotary control and first-frame readiness, then a privately signed package tested while parked. Live capacity estimation needs its own independently verified sources. App appearance settings are separate from all vehicle/fuel safety gates.

## Parked acceptance checklist

1. Run the installer's read-only Connect step over wired ENET. Record the detected firmware and compatibility result, with identifiers redacted. Stop on any access or install prompt.
2. For a parked test release, verify the installed Manager/runner combination, signing identity, and recovery route. Do not assume coexistence with existing M Apps from a format check.
3. Verify a supported provider independently establishes Park and exact zero speed with known units, freshness, and loss-of-context behavior. Confirm that stale or missing readings, camera or parking aids, and focus loss leave all recipe edits locked.
4. Verify opening, showing, changing the cosmetic accent, closing, and recovery on the actual display. Use manual fuel inputs first. Do not treat a reported fuel level as measured tank capacity.

## Additional stability fixes

Invalid readings cannot become valid by replaying the same producer timestamp. Chart recording no longer copies the history window for each sample and retained samples stay in order. The blend solver also accepts a representable minimum fill that was previously rejected by an overly strict numerical boundary. Builds reject floating-point options that would discard invalid-data checks.

The blend suite, including 16,000 seeded cases and subnormal edge cases, also ran against the pinned ARM compiler's math object under Cortex-A9 user-mode emulation. This is a math check, not an iDrive or QNX simulation. Full-width source labels were checked on actual SDK frames; long labels can use spare space without moving the right-aligned values that already fit.

## Verification gates for an off-car candidate

1. Run the portable and offscreen UI regression suites from a clean checkout, including invalid and repeated sensor fixtures and every accent choice.
2. Compare actual SDK frames against the prior layout at 1280 × 480 and at both alternate sizes. Explain any intended changes; do not replace screenshots with mockups.
3. Rebuild the ARM module from frozen sources, verify the module against the pinned SDK, check control-lock/no-preview boundaries, and repeat the build to detect unstable output. None of these replaces the parked acceptance checklist.
