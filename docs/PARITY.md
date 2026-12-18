# MEthanol parity and release checks

This is a standalone port of the original MEthanol design to NBT Manager. The reference is the [original ID6 design generator](https://github.com/anonpug/Custom-ID6-Apps/blob/f4be9163c3256dd62eccd03271a6e696d3642e3e/source/native/tools/make_methanol.py) and its [interactive design](https://github.com/anonpug/Custom-ID6-Apps/blob/f4be9163c3256dd62eccd03271a6e696d3642e3e/docs/MEthanol/MEthanol-tester.html).

## Layout and defaults

- Keep the 1280 × 480 dashboard on one screen: current ethanol and the segmented gauge on the left, target blend in the center, and flex fuel, gasoline, and total on the right. Keep E30, E40, E50, E60, E85, and Custom in one row.
- Keep advanced settings behind OPTION, separate from the dashboard.
- Default to BMW orange and US gallons. Keep liters selectable, without changing the actual blend or its inputs. All calculations use liters internally; display conversions happen at the UI boundary.

## Test a change

- Check full, partial, minimum, and unreachable plans against the core math tests. Include tank capacity limits, rounding across units, invalid values, and target/composition boundaries.
- Check confirm/cancel and the distinction between a suggested plan, a manually confirmed input, and a verified fill. Changes to relevant inputs must invalidate prior approvals.
- Check every settings route with the desktop renderer. Read the main dashboard without scrolling at 1280 × 480 and do not put live-looking defaults on the ARM build.
- Check the ARM build with the pinned SDK validator. A valid module is not evidence of vehicle compatibility.

## Head-unit validation still required

- Confirm the exact manager, runner and firmware combination and the rollback path.
- Verify independent fresh Park and exact zero-speed observations before ever enabling edits. Unknown, stale or contradictory readings remain locked.
- Verify camera and parking-sensor priority, focus loss, opening and closing the app, and reboot recovery.
- Verify which live readings are actually present on the target, and their units and freshness, before using them for automatic capacity, live trend, or automatic post-fill verification.
- Test physical controller shortcuts, settings persistence and coexistence on the intended firmware. Desktop screenshots and synthetic tests do not establish any of these.

## In the desktop preview

| Settings area | What can be tested | What needs the car |
| --- | --- | --- |
| Plan | Full, partial, and minimum fills; tolerance; reachable target; lock and reset | Confirm inputs against the real car before using the result |
| Sources and confirmation | Manual values and independent confirmation of ethanol, pump composition, and tank data | Automatic sources and actual availability, units, freshness, accuracy |
| Fuel profiles and saved targets | Three slots of each; save and load within the preview | Durable app-private storage on the head unit |
| Vehicle and units | Capacity and remaining-fuel entry; switch US gal or L | Real fuel-level source and automatic capacity acceptance with verified inputs |
| Verify fill and refueling history | Simulated state transitions and records | Live measured samples and verified post-fill readings |
| Live data | Synthetic preview only | Live readings, trend behavior, and interaction with other apps |
| Appearance | BMW-style orange default; alternate local accents | Target rendering, durable storage, and external theme integration |

## Known gaps from the original app

The standalone ARM build is a locked layout check, not the desktop feature set on the car. Preferences and history persist only for the desktop session; the portable preference codec is tested but is not connected to head-unit storage. Local palette presets are not synchronized with MTools. The recorded screenshots are SDK-rendered previews, not evidence of physical iDrive input, touchscreen behavior, or live vehicle operation.
