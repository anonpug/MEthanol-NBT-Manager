# MEthanol review fixes

This change follows the [code review of `dc8b193`](https://github.com/anonpug/MEthanol-NBT-Manager/commit/dc8b1934e006cfefb74028939e3a305154b650de). These are source and test changes. They do not unlock the ARM dashboard or produce an install package.

## Fixed and tested off the car

- The UI separates the frozen recipe from current readings and shows the requested and calculated blend after a plan is locked. Verification reports the value actually saved, its source, and the difference from the predicted blend.
- Compiled regressions cover stable fast and slow sampling, focus loss, malformed or conflicting timestamps, and preference precision. Automatic capacity now needs independently fresh producer observations rather than repeated reads of a cached payload.
- Blend routines handle input/output aliasing without accepting an unreachable request. Invalid or ambiguous results don't leave stale fuel amounts, and display rounding keeps the shown amounts consistent with the total.
- The manager entry point checks a successful first frame before reporting ready and redraws on SHOW. Build input checks reject mixed SDK/toolchain revisions and don't reuse cached tests when compiler inputs change.

## Priorities for the app

- Distinguish the requested blend, the blend used to calculate the fuel amounts, and the measured value. Keep those meanings even after Lock or a source change.
- Don't show an old or unknown reading as current. Show which source supplied a reading and invalidate live approvals when foreground context or trustworthy samples are lost.
- Keep a stable, readable rotary interface and explicit reset/confirmation. Keep US gallons as the default with liters and original accent choices available.
- Leave unverified automatic capacity detection, real live-data integration, and new storage features out of a first parked test package. A manual-entry planner on verified parked controls is a smaller, clearer first target.
- Retain the Park and zero-speed protection. A verified equivalent provider can replace redundant implementation, not the safety behavior. Do not lock or edit a recipe from assumed or stale vehicle state.

## Still required before installing in a car

A working target planner, the exact firmware and supported Manager path, real Park/zero-speed and preemption evidence, a signed test package with a rollback path, and the parked head-unit acceptance checks. An ARM build or off-car render cannot verify those.
