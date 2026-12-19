# On-car MEthanol validation

## Confirmed on 2026-12-18

- Vehicle: 2017 BMW 340i xDrive sedan, NBT Evo ID6 `NBTevo_P18362I`, standard iDrive controller.
- The owner reported NBT Manager 0.42.0 installed and M Apps still working.
- Owner-signed `methanol` version `0.1.0-smoke.1`, sequence 1, was installed and launched through App Manager. The photographed dashboard showed the expected locked controls and blank fuel readings. No photo, personal identifiers or keys are stored in this repository.
- Source `68cfdaa889746a9d723557ce7afded9fcb3600d1` produced the matching checked ARM module, SHA-256 `2bbc30329e682a9f5cf8e84e729c4221e1bccfcb0d2c26c649e772faa8830425`.
- The owner reported that holding BACK returned to App Manager and tapping BACK again returned to iDrive. Tapping BACK inside the locked dashboard did nothing. Accent changes, warning/camera preemption, restart behavior and planner features are not confirmed.

## Planner release gates

1. **Navigation:** A single BACK from the dashboard exits to App Manager. In settings a single BACK cancels the in-progress edit or navigates up one level. Preserve the escape hold, no invisible input after preemption, and no input or app data mutation in the Manager's update health check.
2. **Manual data first:** Never instantiate the simulated preview as a vehicle session. Fresh installs have blank fuel level, ethanol and pump composition until the driver enters and confirms their sources. No assumed tank size or synthetic chart points. Preserve the dashboard proportions, gallons by default, selectable liters and BMW orange.
3. **Editor context:** Explicit trusted foreground, independent fresh Park and exact-zero speed, and immediate revoke on camera/PDC, focus loss, malformed observations, stale data or a clock discontinuity. Validate before each mutation and final confirmation. Discard staged edits and reacquire evidence after loss; a Manager SHOW request alone is not proof of focus. Never classify a driving observation by rounding it to zero.
4. **Preferences:** Keep app-local state under Manager's documented private data directory. No writes in the update health check. A missing or invalid preference record is not a saved fuel confirmation. Do not persist a stationary grant or resurrect an approved plan after restart.
5. **On-car validation:** First test no-edit behavior, open/close/reopen and focus behavior while stationary. Test negative, contradictory, timeout and resumption cases off-car or on a properly isolated bench. Do not ask the driver to move the car for a test. Only consider a functional candidate when the producer semantics and safety evidence are confirmed; roll back or uninstall if the candidate behaves unexpectedly.

## Evidence required before connecting the editor gate

[Manager 0.42.0's bridge](https://github.com/NBTFoundry/manager/blob/v0.42.0/docs/app-bridge.md) documents scoped, read-only car-data access. A subscribed latest value and its bridge sequence do not by themselves prove the producer time or continuous validity of the sensor value. A named gear field is not evidence of its raw Park encoding on this firmware. An internal diagnostic or phone guard is not an app entitlement. Do not use an internal guard, inferred raw code, or a poll timestamp to feed the editor gate.

Automatic tank size, live trends and post-fill verification remain separate tasks. See [capacity evidence](CAPACITY.md).

## Negative acceptance cases

- Check no foreground, a single proof, replay/future timestamps, clock failure, expired age/skew, provider restarts, tiny nonzero speed and disconnected controller. Assert no apply, no actionable quantities, no revived authorization.
- Open a draft, begin verification or finish a calculation, then revoke focus or stationary evidence. Clear the entire active session even if revoke and reacquire arrive in the same event batch. Reject the old input queue before translating operator actions. Require controls to be released, a newly rendered page and a new press against that page.
- A fresh file cannot silently approve the core defaults for fuel composition. Require the driver to explicitly select or enter both composition values, see them before approval and reapprove whenever a relevant value changes. A restored PLANNED/MATCHED record may not resume verification or serve as a recipe.
- Interrupt preference writes. Missing/invalid records must leave the app locked and avoid partially restored settings. Keep update health checks data-read-only and free of vehicle subscriptions, queued user actions and persistence.
- On a parked car, exercise launch, short BACK, held BACK, controller release/reopen, native MENU and any available camera button that works in Park. Do not shift or drive for tests. See [the exact-version bridge evidence and gaps](STATIONARY-BRIDGE.md).

## Locked navigation update

`0.1.0-smoke.2` (sequence 2) updates the installed `methanol` package in place with the same owner-controlled signer and the same capabilities. It exits on both short and held BACK. Controller datagrams were replayed off-car through the real SDK decoder, including a held startup button that must not count, normal locked input that must not exit, and clean lease release. The prior build failed the short-tap negative control. The portable test suites and ARM ABI 1.1 checks passed.

- Source for this signed dashboard-only update: `9cf4cbdd9f6e2ff5e94abf41d7a9bdb26ae6c7a9`.
- ARM module SHA-256: `492bcefd3e0364ae6253bc8b20769062af85badd1f4150d5602dbff546f2d7d5`.
- Signed package SHA-256: `aa8aec2d875fcf14b7a4ccf35368c66308c1d9a690647b36db05e69d52937321`.
- The owner signed locally with a key that stayed on their computer. We validated the signed manifest and module bytes. Physical short BACK is not confirmed yet. The update does not enable fuel controls, read vehicle signals or change Manager itself.
- Keep the previous owner-signed app package. Manager's update health check tests launch health, not physical controller behavior. Do not interpret app update recovery as a full head-unit recovery guarantee.

The [preference storage adapter](preference-storage.md) is a separately tested source-only candidate. It is not in the signed update, retains no live edit authority, and has not been exercised on the head unit.

## Parked transport check: confirmed on 2026-12-18

On the same head unit and Manager 0.42.0, the separate owner-signed [Parked Check](../probes/parked/README.md) ran successfully. The owner shared the coarse output, not the raw data:

| Scoped property | Parsed observation | Manager sequence |
| --- | --- | --- |
| `driving.gear` | Numeric token, unmapped | Advanced |
| `driving.speedActual` | Zero token | Advanced |

This is positive evidence for field delivery and accepted value shapes on the tested setup; it is not an authoritative Park or standstill reading. As noted in [the stationary bridge evidence](STATIONARY-BRIDGE.md), Manager can advance the sequence after repeating a cached value. Neither upstream measurement time nor the gear value or mapping was captured. No deliberate gear change or moving-car test was requested. Leave the editor locked. The next engineering work is to establish a documented, fresh stationary-context source, not to repeat this transport check.

Probe source `f9fe25c8c1f6358f8bf5122d1dfa25eabf366665`; module SHA-256 `d4c75a2c007121c366a29852a3d9f6da20dd704ada2b5f7e3523604fbd7cc521`; signed probe SHA-256 `13aeb8e5aa32dc0bd1e3354101d241c6e5198a9687a07db0b031f3938c0c90af`.

## Ungated manual planner: 0.2.0-beta.1 (sequence 3)

The owner chose to remove the Park gate for this build: the manual fuel planner is always editable and reads no vehicle data. This supersedes the editor-context release gate above for this package only. Fuel level, ethanol and pump composition stay manual entries. Package permissions are unchanged from smoke.2 (`show,controller,runner`; optional `status,live-settings`; no car-data).

- Source: branch `feature/manual-editor-ungated`, commit `4a2a19e` (ported from `a48c92d` onto `f380c19`, plus a dashboard footer that no longer claims controls are locked).
- Built on Windows with SDK `0ea6d572`, toolchain 1.3.0 (Windows x86-64, SDK-pinned SHA-256) and MSYS2 make 4.4.1. The LVGL archive (483 objects) exceeded the Windows command-line limit, so it was created with the same pinned `llvm-ar rcs` and an identical object list via a response file; SDK and toolchain were unmodified.
- `make test` (all portable suites, 10 package-contract tests) passed with GCC 14 (Cygwin). `make check-package` passed: SDK `check_module.py` reports a valid NBT module (ABI 1.1) and the repository preflight passed.
- ARM module SHA-256: `13d75d94186012e21a70486c16a1bdd398a6e36f5666489629a942348190e5f1` (1,986,096 bytes).
- Packaged with NBT Manager `v0.42.0` (`2c9196f`) `tools/package.py --compress none`, app `methanol`, version `0.2.0-beta.1`, sequence 3, signed locally by the owner's existing developer key.
- Independently verified: NBTMGR1 framing, exact manifest, payload identical to the built module, RSA-3072/SHA-256 signature with the owner's public key (fingerprint `b0f8f484c9eef21d`), the same key verifies installed smoke.2 (sequence 2), and identical permissions.
- Signed package SHA-256: `669c3bd8efc580a62e717cc733269fa6dbbca35753c57dbf561fc207a01a6a55` (1,987,059 bytes).

Not run on this Windows machine: `make test-ui`, `make check-lifecycle` and the host preview (they need Linux X11/EGL/GLES). Not yet confirmed on the car: install/update over smoke.2, launch, dashboard layout and BMW orange, OPTION opens Fuel Settings, knob editing of every manual field, gallons default and liters switch, accent change from Manager and in-app Appearance, settings BACK steps up one level, short BACK on the dashboard exits, held BACK, and camera/warning preemption and resume. Preferences are not persisted by this build; entries reset when the app restarts.

## Simplified settings and car fuel level: 0.2.0-beta.2 (sequence 4)

Source `56970d7`. Built with the pinned SDK (`0ea6d57`) and toolchain 1.3.0; packaged with NBT Manager v0.42.0 `tools/package.py` (`--compress none`) and signed locally with the owner's existing developer key.

- Module SHA-256 `61f578a69161028a926e644102bdd91a2620521dc643d4390dc19d3c7ae4e05a` (1,981,900 bytes); package SHA-256 `d6b80ca08b76f09a80e3b98d196573e4f3897d7f6bd72c9783380e41ac2c5294` (1,982,952 bytes).
- Independent check: NBTMGR1 framing, exact manifest, payload identical to the built module, RSA-3072/SHA-256 signature verified with the owner's public key, which also verifies 0.1.0-smoke.2 (sequence 2) and 0.2.0-beta.1 (sequence 3). Sequence 4 is higher than both.
- Permission change, the only one: `bridge-optional` gains `car-data`, and `bridge-cds=sensors.fuel` is new. NBT Manager may ask to approve it on update.

Passed off the car: `make test` (all portable suites, 10 package-contract tests, new `sensors.fuel` parser cases), `make test-ui` under Cygwin GCC (existing UI regressions, the old manual UI suite, and the new `test-fuel-menu`), `make check-package` (SDK `check_module.py`: valid NBT module ABI 1.1; repository preflight). Not run here: `make check-lifecycle` and the host window preview (they need the SDK's GLES2 host back end).

Needs a parked on-car check:

1. Installs as an update (NBT Manager shows and accepts the `car-data` permission for `sensors.fuel`) and launches.
2. Tank page shows **Fuel level: Auto (from car)** and a **Fuel in tank** value that matches the fuel gauge within a gallon, and the value stays after a minute with the engine running and the car parked. If it reads about 3.8 times too high or low, `tanklevel` is not liters on this car: report the value.
3. If the Tank page says *Car data is off* or *Waiting for the car's fuel level* for more than a few seconds, `sensors.fuel` is not delivered on this car; Manual still works. With `debug_log=on`, the app logs each `sensors.fuel` value it receives.
4. OPTION opens the four pages; turn, press and BACK behave as on the Fuel Settings footer; Units switches gallons and liters; Display changes the accent and restores BMW Orange; short BACK on the dashboard exits.
5. With ethanol entered, the dashboard shows flex fuel, gasoline and total to add for the target; *Done fueling: update tank* sets the tank ethanol to the planned blend.

## Settings kept between launches: 0.2.0-beta.3 (sequence 5)

Source `4b6a2eb` (branch `feature/save-settings`). Built with the pinned SDK (`0ea6d57`) and toolchain 1.3.0; packaged with NBT Manager `tools/package.py` (`--compress none`; the file is identical in v0.42.0 and v0.44.0) and signed locally with the owner's existing developer key.

- Module SHA-256 `498a310e7e21614360c859f11684a07a617aec258b149ada4da03d7be070d65b` (1,993,620 bytes); package SHA-256 `e3fac164791fcf6c1db532c0fd3d30cc09372dd31958fffd47c583d3e4890dc8` (1,994,672 bytes).
- Independent check: NBTMGR1 framing, exact manifest, payload identical to the built module, RSA-3072/SHA-256 signature verified with the owner's public key, which also verifies 0.1.0-smoke.2, 0.2.0-beta.1 and 0.2.0-beta.2. Sequence 5 is higher than all three (2, 3, 4). Permissions are identical to beta.2.
 The vehicle build saves its settings in `methanol-preferences.bin` in NBT Manager's data folder for the app (see [preference storage](preference-storage.md)), only on a launch from the menu and only when a value changes. It also redraws the dashboard and the open page by itself when the car's fuel level changes, and lets a changed NBT Manager accent setting win over a color saved in the app.

Passed off the car: `make test`, `make test-ui` under Cygwin GCC (including the restore, write-only-on-change, failed-write retry, accent precedence and live-redraw checks in `test-fuel-menu`), `tests/run_preference_store.sh` (file store with injected write, sync and rename faults, both host and QNX6 branches), and `make check-package` (SDK `check_module.py`: valid NBT module ABI 1.1, no undefined imports; repository preflight). Not run here: `make check-lifecycle` (needs the SDK's GLES2 host back end).

Needs a parked on-car check:

1. Change the target, units, tank size, a pump blend, the color and Ethanol in tank; the Display page says *Settings are kept between launches*.
2. Leave the app with BACK and open it again: every changed value is back, and Fuel in tank comes from the car again (or reads *Not entered* in Manual).
3. Restart the head unit, or wait for it to sleep and wake, and open the app: the values are still there.
4. Change NBT Manager's Accent color setting while the app is closed: the app opens in that color.
5. With Fuel level on Auto, the dashboard's fuel remaining changes by itself while fueling, without turning the knob.
