# On-car MEthanol validation

## What has been verified on a car (2026-12-22)

One car: the owner's 2017 BMW 340i xDrive, NBT Evo ID6, Gen 1 B58 with an MHD flex-fuel tune.

| Path | On a car |
| --- | --- |
| Install, launch and run | Yes, 0.5.0-beta.5 (owner's report) |
| Automatic ethanol (MHD) and fuel level, with the blend shown from them | Yes, 0.5.0-beta.5 (owner's report); MHD's value also compared with MHD's own display on an earlier build |
| A real fill: **Start fill**, pumping, **Fill done** and the waits after it | Not yet |
| Mid-fill correction, blend uncertainty, pump estimate from a fill | Not yet |
| The changes made for 1.0.0: pump blend confirmation, no recipe from a reading that isn't MHD's, an older version's held plan kept as a record, the new mark | Not yet; tests and simulated renders only |
| 1.0.1: a firm press of BACK, and the number keys left to iDrive (NBT Manager 0.57) | Not yet; the BACK press is tested off the car with the SDK's controller input |
| 1.0.2: SDK 0.29.2, a lost controller link while BACK is down, the roomier dashboard | Not yet; tests and simulated renders only |
| 1.0.3: a second push on the app's entry, a gauge that flickers by 1 L with Manual ethanol, the fuel level after the car's data started over, a fill seen while the app opens, waits and messages that end | Not yet; tests and simulated drives only. [What to try](#what-to-try-for-103) |
| Any engine without MHD, or another engine than the B58 | Not yet |
| Original NBT (x86) | Never run on a car. NBTFoundry's simulator sweep passed at `276d39b` with Manager 0.52.0: install, launch, 15 s running, BACK, no crash; no vehicle data |

### What to try for 1.0.3

With the car stopped:

1. Note the target, close MEthanol and open it with two quick pushes on its entry. The dashboard shows with the same target.
2. At the pump, open MEthanol while the fuel is already going in, without **Start fill**. Once the gauge has settled, the dashboard waits for ethanol instead of showing a recipe.
3. Plan a fill, press **Start fill**, pump it, press **Fill done**, then drive until the next recipe shows. The bottom line no longer says that it waits for ethanol.
4. Set **Ethanol source** to **Manual** and enter the tank's blend. After a day or two of driving without a fill, the recipe still shows: the app hasn't asked for Ethanol in tank again.
5. Leave MEthanol open over a few drives with calls and the reversing camera. If *Level unconfirmed: wait 5 min or set Manual* ever shows, it is gone after about 5 minutes. Please note when it showed.

## Confirmed on 2026-12-18

- Vehicle: 2017 BMW 340i xDrive sedan, NBT Evo ID6 `NBTevo_P18362I`, standard iDrive controller.
- The owner reported NBT Manager 0.42.0 installed and its other apps still working.
- Owner-signed `methanol` version `0.1.0-smoke.1`, sequence 1, was installed and launched through App Manager. The photographed dashboard showed the expected locked controls and blank fuel readings. No photo, personal identifiers or keys are stored in this repository.
- Source `68cfdaa889746a9d723557ce7afded9fcb3600d1` produced the matching checked ARM module, SHA-256 `2bbc30329e682a9f5cf8e84e729c4221e1bccfcb0d2c26c649e772faa8830425`.
- The owner reported that holding BACK returned to App Manager and tapping BACK again returned to iDrive. Tapping BACK inside the locked dashboard did nothing. Accent changes, warning/camera preemption, restart behavior and planner features are not confirmed.

## Planner release gates

1. **Navigation:** A single BACK from the dashboard exits to App Manager. In settings a single BACK cancels the in-progress edit or navigates up one level. Preserve the escape hold, no invisible input after preemption, and no input or app data mutation in the Manager's update health check.
2. **Manual data first:** Never instantiate the simulated preview as a vehicle session. Fresh installs have blank fuel level, ethanol and pump composition until the driver enters and confirms their sources. No assumed tank size or synthetic chart points. Preserve the dashboard proportions, gallons by default, selectable liters and BMW orange.
3. **Preferences:** Keep app-local state under Manager's documented private data directory. No writes in the update health check. A missing or invalid preference record is not a saved fuel confirmation. Do not resurrect an approved plan after restart.
4. **On-car validation:** Test open/close/reopen and focus behavior with the car stopped. Test negative, contradictory, timeout and resumption cases off-car or on a properly isolated bench. Do not ask the driver to move the car for a test. Roll back or uninstall if the candidate behaves unexpectedly.

Automatic tank size, live trends and post-fill verification remain separate tasks. See [capacity evidence](CAPACITY.md).

## Negative acceptance cases

- Open a draft, begin verification or finish a calculation, then lose focus. Clear the entire active session even if the loss and the return arrive in the same event batch.
- A fresh file cannot silently approve the core defaults for fuel composition. Require the driver to explicitly select or enter both composition values, see them before approval and reapprove whenever a relevant value changes. A restored PLANNED/MATCHED record may not resume verification or serve as a recipe.
- Interrupt preference writes. Missing/invalid records must fall back to the defaults and avoid partially restored settings. Keep update health checks data-read-only and free of vehicle subscriptions, queued user actions and persistence.
- With the car stopped, exercise launch, short BACK, held BACK, controller release/reopen, native MENU and any available camera button. Do not drive for tests.

## Locked navigation update

`0.1.0-smoke.2` (sequence 2) updates the installed `methanol` package in place with the same owner-controlled signer and the same capabilities. It exits on both short and held BACK. Controller datagrams were replayed off-car through the real SDK decoder, including a held startup button that must not count, normal locked input that must not exit, and clean lease release. The prior build failed the short-tap negative control. The portable test suites and ARM ABI 1.1 checks passed.

- Source for this signed dashboard-only update: `9cf4cbdd9f6e2ff5e94abf41d7a9bdb26ae6c7a9`.
- ARM module SHA-256: `492bcefd3e0364ae6253bc8b20769062af85badd1f4150d5602dbff546f2d7d5`.
- Signed package SHA-256: `aa8aec2d875fcf14b7a4ccf35368c66308c1d9a690647b36db05e69d52937321`.
- The owner signed locally with a key that stayed on their computer. We validated the signed manifest and module bytes. Physical short BACK is not confirmed yet. The update does not enable fuel controls, read vehicle signals or change Manager itself.
- Keep the previous owner-signed app package. Manager's update health check tests launch health, not physical controller behavior. Do not interpret app update recovery as a full head-unit recovery guarantee.

The [preference storage adapter](preference-storage.md) is a separately tested source-only candidate. It is not in the signed update and has not been exercised on the head unit.

## Manual planner: 0.2.0-beta.1 (sequence 3)

The manual fuel planner is always editable and reads no vehicle data. Fuel level, ethanol and pump composition stay manual entries. Package permissions are unchanged from smoke.2 (`show,controller,runner`; optional `status,live-settings`; no car-data).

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

Needs an on-car check, with the car stopped:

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

Needs an on-car check, with the car stopped:

1. Change the target, units, tank size, a pump blend, the color and Ethanol in tank; the Display page says *Settings are kept between launches*.
2. Leave the app with BACK and open it again: every changed value is back, and Fuel in tank comes from the car again (or reads *Not entered* in Manual).
3. Restart the head unit, or wait for it to sleep and wake, and open the app: the values are still there.
4. Change NBT Manager's Accent color setting while the app is closed: the app opens in that color.
5. With Fuel level on Auto, the dashboard's fuel remaining changes by itself while fueling, without turning the knob.

## Park and speed lock removed: 0.2.0-beta.4 (sequence 6)

Source `e776138` (`main` after PR #5, which removed the Park and speed lock code, probes, benches and their tests from the app and the core planner). Built with the pinned SDK (`0ea6d572`) and toolchain 1.3.0; packaged with NBT Manager `tools/package.py` (`--compress none`; identical in v0.42.0 and v0.44.0) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`).

- Module SHA-256 `068e827c8768f1bf9b55db1366062a1b86ff32bb9480e9c7039bfb0519e90f26` (1,993,068 bytes). A clean, independent build reproduced the owner's module byte for byte.
- Package SHA-256 `61311b943189f33382cc6703626df36ef8c767606f6f77daeb19fe4283387864` (1,994,076 bytes).
- Independent check: NBTMGR1 framing, exact manifest, payload identical to the built module, RSA-3072/SHA-256 signature verified with the owner's public key, which also verifies 0.1.0-smoke.2, 0.2.0-beta.1, 0.2.0-beta.2 and 0.2.0-beta.3. Sequence 6 is higher than all of them (2 to 5).
- Permissions are identical to beta.2 and beta.3. The only manifest change is that the description no longer has the line *Editing is not gated on gear or speed.*

Passed off the car: `make test`, `make test-ui` under Cygwin GCC, `tests/run_preference_store.sh`, and `make check-package` (SDK `check_module.py`: valid NBT module ABI 1.1, no undefined imports; repository preflight). Not run here: `make check-lifecycle` (needs the SDK's GLES2 host back end).

Needs an on-car check, with the car stopped: it installs as an update over beta.3 and launches, settings saved by beta.3 are still there, and every setting can be edited. The beta.3 checks above still apply.

### Confirmed on the car (2026-12-19, from the app log)

- The 0.2.0-beta.4 update's install check passed (03:51), and it launched with car data granted (`car data available`).
- Settings are kept between launches: the first launch after the update logged `settings: none restored (status 2)` (no file yet), the next launch `settings: restored`.
- BACK closes it with status 0; when iDrive takes the screen it pauses (`paused while iDrive is shown`).

Not yet confirmed: the fuel level from the car against the gauge, settings after a head-unit restart, and a Manager accent change while the app is closed.

## Engine ethanol, native program and icon: 0.3.0-beta.1 (sequence 7)

Built from branch `feature/engine-ethanol` as a native QNX program (`make check-native`) with the pinned SDK (`0ea6d572`) and toolchain 1.3.0; packaged with NBT Manager 0.46.0's `tools/package.py` (`--compress zstd`, `--icon release/icon.png --name MEthanol`) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`). On Windows, `zstd` came from Python 3.14's standard library with the packager's exact settings, and the packager ran through a wrapper that only lets its `--name` temporary file be reopened; the package itself is unchanged by either.

- Program SHA-256 `0989da00fae75d9493d31194197d4f4a99dcca4dce39e2afee2eb5c989ee67d4` (2,285,268 bytes); it links only `libscreen`, `libEGL`, `libGLESv2`, `libsocket`, `libm` and `libc`, exports `kdMain` like the engine check that ran on the car, and has no module note.
- Package SHA-256 `98ba1cfad807b00e2d7910cef59262e1c59262af4b86fd1da48b12ce5690346f` (796,585 bytes).
- Independent check: NBTMGR2 framing and exact manifest; the executable frame (8 MiB window) decodes to the built program; the asset frame holds only `nbt/icon.png` (identical to `release/icon.png`) and `nbt/name.txt` (`MEthanol`); the RSA-3072/SHA-256 signature verifies with the owner's public key, which also verifies 0.2.0-beta.1 to beta.4. Sequence 7 is higher than all of them (3 to 6).
- Permissions: bridge 1.24; required `show,controller` (no `runner`); optional `status,live-settings,car-data,diag`; car data `sensors.fuel`; diagnostics `12:mhd-monitor`.

The engine check (`meethprobe` 0.3.0) had already read MHD's ethanol on this car through NBT Manager 0.45's `mhd-monitor`, over the MOST link with the MHD adapter in the OBD port: E10, matching MHD.

Passed off the car: `make test`; `make test-ui` under Cygwin GCC, with `test-fuel-menu`'s engine checks (answer format and refusals, Auto by default, Manual switching that keeps both values, live redraw only on a new value, expiry after 6.5 s, each unavailable state, `MEW3` keeping Manual and `MEW2` records opening in Auto); `tests/run_preference_store.sh`; `make check-native`; the package contract tests; the older `make module check-package` still builds. Not run here: `make check-lifecycle` (needs the SDK's GLES2 host back end).

Needs an on-car check, with the car stopped and NBT Manager 0.45.0 or later:

1. It installs as an update over 0.2.0-beta.4 (the first module-to-native update) and the install review lists engine diagnostics; NBT Manager's menu shows the new icon and the name MEthanol.
2. With the ignition on or the engine running, the Tank page shows *Ethanol source: Auto (from engine)* and the same E% as MHD, and the dashboard footer reads *Ethanol from engine, fuel level from car*.
3. With the ignition off, the Tank page says the engine isn't answering, and Manual still works.
4. Settings saved by beta.4 are still there; the ethanol entered in beta.4 is kept as the Manual value.
5. Camera and parking-sensor screens take over and hand back, and BACK exits.

## Plan held while fueling and review fixes: 0.3.0-beta.2 (sequence 8)

Built from `main` at `923818b` (PRs #14 and #15) as a native QNX program (`make check-native`) in a fresh build folder, with the pinned SDK (`0ea6d572`) and toolchain 1.3.0. Packaged with NBT Manager 0.46.0's `tools/package.py` (`--compress zstd`, `--icon release/icon.png --name MEthanol`) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`), with the same Windows `zstd` and `--name` workarounds as 0.3.0-beta.1.

- Program SHA-256 `9d351a33c99011e75d99c04b404c32900cc028803de6f7447d8bb15efaba0159` (2,287,216 bytes), identical to the build from the PR branch. The stricter `check_package.py --native` passed: the QNX loader `/usr/lib/ldqnx.so.2`, EABI5 soft-float, and only `libscreen`, `libEGL`, `libGLESv2`, `libsocket`, `libm` and `libc`.
- Package SHA-256 `05e0e184dbfb5a89a8a311b17dfd8aeec77dd1370e7440df4c586d727904a062` (797,495 bytes).
- Independent check: NBTMGR2 framing and exact manifest; the executable frame (8 MiB window) decodes to the built program; the asset frame holds only `nbt/icon.png` (identical to `release/icon.png`) and `nbt/name.txt` (`MEthanol`); the RSA-3072/SHA-256 signature verifies with the owner's public key, which also verifies smoke.2 and 0.2.0-beta.1 to 0.3.0-beta.1. Sequence 8 is higher than all of them (2 to 7).
- Permissions unchanged from 0.3.0-beta.1: bridge 1.24; required `show,controller`; optional `status,live-settings,car-data,diag`; car data `sensors.fuel`; diagnostics `12:mhd-monitor`.

Passed off the car: `make test` (including the package contract tests with the new native program cases); `make test-ui` under Cygwin GCC, including the new held-plan, unreadable-settings, save-notice, exact-volume, closest-blend, footer and engine-answer checks; `tests/run_preference_store.sh`; the engine check's tests; `make check-native`; `make module`. Not run here: `make check-lifecycle` (needs the SDK's GLES2 host back end); only its package-declaration check ran, and passed.

Needs an on-car check, with the car stopped:

1. It installs as an update over 0.3.0-beta.1 and keeps the saved settings.
2. With a plan ready, *Start fueling: hold plan* keeps the dashboard amounts fixed while Fuel in tank rises during fueling, including with the ignition off.
3. *Done fueling: update tank* and *Cancel held plan* both work and release the hold.
4. Ethanol in tank no longer blinks to "--" while the engine is answering.
5. Everything still open from 0.3.0-beta.1 above.

## Dashboard fueling button: 0.3.0-beta.3 (sequence 9)

Built from `main` at `ea9eac0` (PR #17) as a native QNX program (`make check-native`) in a fresh build folder, with the pinned SDK (`0ea6d572`) and toolchain 1.3.0. Packaged with NBT Manager 0.46.0's `tools/package.py` (`--compress zstd`, `--icon release/icon.png --name MEthanol`) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`), with the same Windows `zstd` and `--name` workarounds as 0.3.0-beta.1.

- Program SHA-256 `4adc700d982b5e2a79c07b6860d4eebc00fa818f349c16b83eb3e7fc39e22c35` (2,287,620 bytes), identical to the build from the PR branch. `check_package.py --native` passed.
- Package SHA-256 `cd540ca24b77d94c5701a96bcf1ee3ace17e1f96cd57a2dc9e9f06974629df58`.
- Independent check: NBTMGR2 framing and exact manifest; the executable frame (8 MiB window) decodes to the built program; the asset frame holds only `nbt/icon.png` (identical to `release/icon.png`) and `nbt/name.txt` (`MEthanol`); the RSA-3072/SHA-256 signature verifies with the owner's public key, which also verifies smoke.2 and 0.2.0-beta.1 to 0.3.0-beta.2. Sequence 9 is higher than all of them (2 to 8).
- Permissions unchanged from 0.3.0-beta.2.

Passed off the car: `make test`; `make test-ui` under Cygwin GCC, including the new `dashboard_fueling_button` test; `tests/run_preference_store.sh`; `make check-native`. Not run here: `make check-lifecycle` (needs the SDK's GLES2 host back end).

Needs an on-car check, with the car stopped:

1. It installs as an update over 0.3.0-beta.2 and keeps the saved settings.
2. The dashboard's fifth button reads *Start fill*; pressing it holds the plan, the button turns *Fill done* in the accent color, and the amounts stay fixed while fueling.
3. *Fill done* updates the tank and the button returns to *Start fill*.
4. While the plan is held, E30 to E60 leave the target alone and the footer says to press *Fill done* first.
5. Everything still open from 0.3.0-beta.2 above.

## Dashboard footer fixes: 0.3.0-beta.4 (sequence 10)

Built from `main` at `95d1c82` (PR #19) as a native QNX program (`make check-native`) in a fresh build folder, with the pinned SDK (`0ea6d572`) and toolchain 1.3.0. Packaged with NBT Manager 0.46.0's `tools/package.py` (`--compress zstd`, `--icon release/icon.png --name MEthanol`) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`), with the same Windows `zstd` and `--name` workarounds as 0.3.0-beta.1.

- Program SHA-256 `d2c86445743886b11b19b8b18775c55137bee7faee0388b4f33c2b0df617c564` (2,287,716 bytes), identical to the build from the PR branch. `check_package.py --native` passed.
- Package SHA-256 `467f6b5aa2d05da7db6c5bba2627712a0580d3607376b957994cf7ae247d3218`.
- Independent check: NBTMGR2 framing and exact manifest; the executable frame (8 MiB window) decodes to the built program; the asset frame holds only `nbt/icon.png` (identical to `release/icon.png`) and `nbt/name.txt` (`MEthanol`); the RSA-3072/SHA-256 signature verifies with the owner's public key, which also verifies smoke.2 and 0.2.0-beta.1 to 0.3.0-beta.3. Sequence 10 is higher than all of them (2 to 9).
- Permissions unchanged from 0.3.0-beta.3.

Passed off the car: `make test`; `make test-ui` under Cygwin GCC, including the new `dashboard_save_warning` test and a ready-plan case in `dashboard_fueling_button`; `tests/run_preference_store.sh`; `make check-native`. Not run here: `make check-lifecycle` (needs the SDK's GLES2 host back end).

Needs an on-car check, with the car stopped:

1. It installs as an update over 0.3.0-beta.3 and keeps the saved settings.
2. Pressing *Start fill* before the engine answers shows *No plan to hold yet.*; once the amounts appear, the footer returns to the source line.
3. Everything still open from 0.3.0-beta.3 above.

## Reasons in place of dashes: 0.3.0-beta.5 (sequence 11)

Built from `main` at `111b19e` (PR #21) as a native QNX program (`make check-native`) in a fresh build folder, with the pinned SDK (`0ea6d572`) and toolchain 1.3.0. Packaged with NBT Manager 0.46.0's `tools/package.py` (`--compress zstd`, `--icon release/icon.png --name MEthanol`) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`), with the same Windows `zstd` and `--name` workarounds as 0.3.0-beta.1.

- Program SHA-256 `ce6e82391d4b0b9da424699271c31ebe417be92e1bba843a6c6abfe3739f3a49` (2,289,280 bytes), identical to the build from the PR branch. `check_package.py --native` passed.
- Package SHA-256 `1d8d0abd0edf6e8ac38553f095af6f209611cda005541c5416671afd3840d127` (798,380 bytes).
- Independent check: NBTMGR2 framing and exact manifest; the executable frame (8 MiB window) decodes to the built program; the asset frame holds only `nbt/icon.png` (identical to `release/icon.png`) and `nbt/name.txt` (`MEthanol`); the RSA-3072/SHA-256 signature verifies with the owner's public key, which also verifies smoke.2 and 0.2.0-beta.1 to 0.3.0-beta.4. Sequence 11 is higher than all of them (2 to 10).
- Permissions unchanged from 0.3.0-beta.4.

Passed off the car: `make test`; `make test-ui` under Cygwin GCC, including the new `dashboard_no_plan_reason` test; `tests/run_preference_store.sh`; `make check-native`. Not run here: `make check-lifecycle` (needs the SDK's GLES2 host back end).

Needs an on-car check, with the car stopped:

1. It installs as an update over 0.3.0-beta.4 and keeps the saved settings. **Confirmed on the car on 2026-12-19** (owner's report).
2. With the ignition off (engine not answering), the ADD FUEL panel reads *Waiting for ethanol / Turn the ignition on*.
3. A target out of reach (for example E90 from E10) reads *Target out of reach / Closest blend: Plan page*; a full tank reads *Tank is full*.
4. Everything still open from 0.3.0-beta.4 above.

The owner also reported that the app otherwise seemed to work; items 2 to 4, including *Start fill* and *Fill done* at the pump, have not been checked one by one yet.

## Review fixes: 0.3.0-beta.6 (sequence 12)

Built from `main` at `d64443e` (PR #24) as a native QNX program (`make check-native`) in a fresh build folder, with the pinned SDK (`0ea6d572`) and toolchain 1.3.0. Packaged with NBT Manager 0.46.0's `tools/package.py` (`--compress zstd`, `--icon release/icon.png --name MEthanol`) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`), with the same Windows `zstd` and `--name` workarounds as 0.3.0-beta.1.

- Program SHA-256 `da2dd2b55d0dd31dc8f1981ca30c8d5eafd9feaa94ac93802fba46841f916c5b` (2,290,556 bytes), identical to the build from the PR branch. `check_package.py --native` passed.
- Package SHA-256 `31ad2945f992e5b94987593f2daa980b94d1faa6c8921afa20ac216da7d19602` (798,849 bytes).
- Independent check: NBTMGR2 framing and exact manifest; the executable frame (8 MiB window) decodes to the built program; the asset frame holds only `nbt/icon.png` (identical to `release/icon.png`) and `nbt/name.txt` (`MEthanol`); the RSA-3072/SHA-256 signature verifies with the owner's public key, which also verifies smoke.2 and 0.2.0-beta.1 to 0.3.0-beta.5. Sequence 12 is higher than all of them (2 to 11).
- Permissions unchanged from 0.3.0-beta.5.

Passed off the car: `make test`; `make test-ui` under Cygwin GCC, including the new `saved_only_when_written`, `fill_done_checks_the_tank`, `focus_stays_on_its_action`, `redraw_after_late_reading` and `engine_help_matches_the_answer` tests; `tests/run_preference_store.sh`; the engine check's tests; `make check-native`. Not run here: `make check-lifecycle` (needs the SDK's GLES2 host back end).

Needs an on-car check, with the car stopped:

1. It installs as an update over 0.3.0-beta.5 and keeps the saved settings.
2. With a plan held, the Tank page's Ethanol in tank, Fuel in tank and source rows say *Cancel the held plan to change this.*; *Fill done* still updates the tank after fueling.
3. The fuel level shown right after opening the app matches the car's, without touching the knob.
4. Everything still open from 0.3.0-beta.5 above.

## Pump-side fixes: 0.3.0-beta.7 (sequence 13)

Built from `main` at `eccd0e6` (PR #26) as a native QNX program (`make check-native`) in a fresh build folder, with the pinned SDK (`0ea6d572`) and toolchain 1.3.0. Packaged with NBT Manager 0.46.0's `tools/package.py` (`--compress zstd`, `--icon release/icon.png --name MEthanol`) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`), with the same Windows `zstd` and `--name` workarounds as 0.3.0-beta.1.

- Program SHA-256 `6323052d98dffae137f0c537ac6902a1338a43a29620b081a56ae90c22ae7ddb` (2,291,912 bytes), identical to the build from the PR branch. `check_package.py --native` passed.
- Package SHA-256 `5623ff7b9025fab76d931f56f834405cabf2bb55e00ab47913315ce239ab591c` (799,249 bytes).
- Independent check: NBTMGR2 framing and exact manifest; the executable frame (8 MiB window) decodes to the built program; the asset frame holds only `nbt/icon.png` (identical to `release/icon.png`) and `nbt/name.txt` (`MEthanol`); the RSA-3072/SHA-256 signature verifies with the owner's public key, which also verifies smoke.2 and 0.2.0-beta.1 to 0.3.0-beta.6. Sequence 13 is higher than all of them (2 to 12).
- Permissions unchanged from 0.3.0-beta.6.

Passed off the car: `make test`; `make test-ui` under Cygwin GCC, including the new `save_line_clears_on_revert`, `hold_focuses_done_fueling`, `conflict_pauses_held_plan` (shown to fail with the old car-feed check) and `wait_for_level_after_fill` tests; `tests/run_preference_store.sh`; `make check-native`. The paused and after-fill dashboards were rendered to check the text fits. Not run here: `make check-lifecycle` (needs the SDK's GLES2 host back end).

Needs an on-car check, with the car stopped:

1. It installs as an update over 0.3.0-beta.6 and keeps the saved settings.
2. After **Fill done** at the pump, the ADD FUEL panel shows *Waiting for fuel* until iDrive reports the new fuel level, then shows the next plan. Note how long iDrive takes to report it.
3. **Start fueling** on the Plan page lands on **Done fueling: update tank**.
4. Everything still open from 0.3.0-beta.6 and 0.3.0-beta.5 above.

## After-fill checks: 0.3.0-beta.8 (sequence 14)

Built from `main` at `780df28` (PR #28) as a native QNX program (`make check-native`) in a fresh build folder, with the pinned SDK (`0ea6d572`) and toolchain 1.3.0. Packaged with NBT Manager 0.46.0's `tools/package.py` (`--compress zstd`, `--icon release/icon.png --name MEthanol`) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`), with the same Windows `zstd` and `--name` workarounds as 0.3.0-beta.1.

- Program SHA-256 `df2ffbf46f9e2d8c51626a568771604d7a01bb405a2a746df8c9c1d8b7699741` (2,293,932 bytes), identical to the build from the PR branch. `check_package.py --native` passed.
- Package SHA-256 `e7387caa97be6441d4074e061ceafd0bde39dda5cfe2394154ee6a67f2773aeb` (800,103 bytes).
- Independent check: NBTMGR2 framing and exact manifest; the executable frame (8 MiB window) decodes to the built program; the asset frame holds only `nbt/icon.png` (identical to `release/icon.png`) and `nbt/name.txt` (`MEthanol`); the RSA-3072/SHA-256 signature verifies with the owner's public key, which also verifies smoke.2 and 0.2.0-beta.1 to 0.3.0-beta.7. Sequence 14 is higher than all of them (2 to 13).
- Permissions unchanged from 0.3.0-beta.7.

Passed off the car: `make test`; `make test-ui` under Cygwin GCC, including eight new tests for the two beta.7 review rounds (three shown to fail against beta.7's code); `tests/run_preference_store.sh`; the engine check's tests; `make check-native`. New messages were rendered to check they fit. Not run here: `make check-lifecycle` (needs the SDK's GLES2 host back end).

Needs an on-car check, with the car stopped:

1. It installs as an update over 0.3.0-beta.7 and keeps the saved settings.
2. After a fill and **Fill done**, the ADD FUEL panel shows *Waiting for fuel* until iDrive reports the new level (no wait if it already did while fueling), then *Waiting for ethanol* until MHD's reading moves after a short drive, then the next plan. CURRENT ETHANOL shows the live reading throughout.
3. Stopping a fill well short of the plan and pressing **Fill done** shows *Fill didn't match the plan: check ethanol*.
4. Switching Ethanol source to Manual shows the last value entered by hand.
5. Everything still open from 0.3.0-beta.7 and earlier above.

## Last plan and restarts: 0.3.0-beta.9 (sequence 15)

Built from `main` at `7a6d868` (PR #30) as a native QNX program (`make check-native`) in a fresh build folder, with the pinned SDK (`0ea6d572`) and toolchain 1.3.0. Packaged with NBT Manager 0.46.0's `tools/package.py` (`--compress zstd`, `--icon release/icon.png --name MEthanol`) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`), with the same Windows `zstd` and `--name` workarounds as 0.3.0-beta.1.

- Program SHA-256 `d2e6a1337a0b544134c4d68ed1365fe947cd5cbe942fac436f155479fad64a33` (2,296,884 bytes), identical to the build from the PR branch. `check_package.py --native` passed.
- Package SHA-256 `6468d4552d08facf8bb85900ef0718a428db2ccff5a6e051bc0c2d0032edce1e` (802,098 bytes).
- Independent check: NBTMGR2 framing and exact manifest; the executable frame (8 MiB window) decodes to the built program; the asset frame holds only `nbt/icon.png` (identical to `release/icon.png`) and `nbt/name.txt` (`MEthanol`); the RSA-3072/SHA-256 signature verifies with the owner's public key, which also verifies smoke.2 and 0.2.0-beta.1 to 0.3.0-beta.8. Sequence 15 is higher than all of them (2 to 14).
- Permissions unchanged from 0.3.0-beta.8. The settings record is now `MEW4`; `MEW3` and older records still load.

Passed off the car: `make test`; `make test-ui` under Cygwin GCC, including `accidental_start_and_done` (shown to fail against beta.8's code) and `restart_keeps_fueling_state`; `tests/run_preference_store.sh`; the engine check's tests; `make check-native`. The new dashboard state was rendered to check it fits. Not run here: `make check-lifecycle` (needs the SDK's GLES2 host back end).

Needs an on-car check, with the car stopped:

1. It installs as an update over 0.3.0-beta.8 and keeps the saved settings (the first `MEW3` → `MEW4` load on the head unit).
2. **Start fill** then **Fill done** with no fuel added: the ADD FUEL panel keeps the amounts, marked **Last plan**, and **Start fill** holds them again.
3. With a plan held, turning the ignition off and on (iDrive restarting) brings the app back with the plan still held and the same amounts.
4. **Custom** opens the Plan page on Target blend without editing; turning moves between settings, and a press starts the edit.
5. Everything still open from 0.3.0-beta.8 and earlier above.

## Restored-wait save fix: 0.3.0-beta.10 (sequence 16)

Built from `main` at `4cb7776` (PR #32) as a native QNX program (`make check-native`) in a fresh build folder, with the pinned SDK (`0ea6d572`) and toolchain 1.3.0. Packaged with NBT Manager 0.46.0's `tools/package.py` (`--compress zstd`, `--icon release/icon.png --name MEthanol`) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`), with the same Windows `zstd` and `--name` workarounds as 0.3.0-beta.1.

- Program SHA-256 `5eaa30fb84c1efd559f33c12811d2ceef6b5f326d02710937d05c0482d9f20fc` (2,297,092 bytes), identical to the build from the PR branch. `check_package.py --native` passed.
- Package SHA-256 `6e65301fb99c24b4221e655d31eabd92bd929d494f683774aa79e2351594a39e` (802,201 bytes).
- Independent check: NBTMGR2 framing and exact manifest; the executable frame (8 MiB window) decodes to the built program; the asset frame holds only `nbt/icon.png` (identical to `release/icon.png`) and `nbt/name.txt` (`MEthanol`); the RSA-3072/SHA-256 signature verifies with the owner's public key, which also verifies smoke.2 and 0.2.0-beta.1 to 0.3.0-beta.9. Sequence 16 is higher than all of them (2 to 15).
- Permissions and the `MEW4` settings record unchanged from 0.3.0-beta.9.

Passed off the car: `make test`; `make test-ui` under Cygwin GCC, including the extended `restart_keeps_fueling_state` (its saved-state check shown to fail against beta.9's code); `tests/run_preference_store.sh`; `make check-native`. Not run here: `make check-lifecycle` (needs the SDK's GLES2 host back end).

Needs an on-car check, with the car stopped: it installs as an update over 0.3.0-beta.9 (or earlier) and keeps the saved settings, then everything still open from 0.3.0-beta.9 above.

## Same target keeps the last plan: 0.3.0-beta.11 (sequence 17)

Built from `main` at `e4f0f99` (PR #34) as a native QNX program (`make check-native`) in a fresh build folder, with the pinned SDK (`0ea6d572`) and toolchain 1.3.0. Packaged with NBT Manager 0.46.0's `tools/package.py` (`--compress zstd`, `--icon release/icon.png --name MEthanol`) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`), with the same Windows `zstd` and `--name` workarounds as 0.3.0-beta.1.

- Program SHA-256 `bac2915bac6f9a2183451a7ff58fea54e26c94a29bab19fdc60a57c7801827d2` (2,297,312 bytes), identical to the build from the PR branch. `check_package.py --native` passed.
- Package SHA-256 `0b83a17abd0d8dbb0311c2e120bd81a0567486be9db7dedaf12377c49969d7d6` (802,157 bytes).
- Independent check: NBTMGR2 framing and exact manifest; the executable frame (8 MiB window) decodes to the built program; the asset frame holds only `nbt/icon.png` (identical to `release/icon.png`) and `nbt/name.txt` (`MEthanol`); the RSA-3072/SHA-256 signature verifies with the owner's public key, which also verifies smoke.2 and 0.2.0-beta.1 to 0.3.0-beta.10. Sequence 17 is higher than all of them (2 to 16).
- Permissions and the `MEW4` settings record unchanged from 0.3.0-beta.10.

Passed off the car: `make test`; `make test-ui` under Cygwin GCC, including the new same-target case in `accidental_start_and_done` (shown to fail against beta.10's code); `tests/run_preference_store.sh`; `make check-native`. During the beta.10 review, a `MEW3` file written to disk loaded through both file paths with the settings intact, and `make module` still built a valid module. Not run here: `make check-lifecycle` (needs the SDK's GLES2 host back end).

Needs an on-car check, with the car stopped: it installs as an update and keeps the saved settings; with **Last plan** showing, pressing the current target's preset keeps it; then everything still open from 0.3.0-beta.9 above.

## New target after Fill done plans again: 0.3.0-beta.12 (sequence 18)

Built from `main` at `cedcab8` (PR #36) as a native QNX program (`make check-native`) in a fresh build folder, with the pinned SDK (`0ea6d572`) and toolchain 1.3.0. Packaged with NBT Manager 0.46.0's `tools/package.py` (`--compress zstd`, `--icon release/icon.png --name MEthanol`) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`), with the same Windows `zstd` and `--name` workarounds as 0.3.0-beta.1.

- Program SHA-256 `d2f4bbcf85542b0bb6f9e7f7766f6d90da2fa60de30cc574bddd80ba831d00b9` (2,297,732 bytes), identical to the build from the PR branch. `check_package.py --native` passed.
- Package SHA-256 `1f03120715d76a419c5b81d81e908948aa658379cc2e531b8c9d68fdb73084f0` (802,298 bytes).
- Independent check: NBTMGR2 framing and exact manifest; the executable frame (8 MiB window) decodes to the built program; the asset frame holds only `nbt/icon.png` (identical to `release/icon.png`) and `nbt/name.txt` (`MEthanol`); the RSA-3072/SHA-256 signature verifies with the owner's public key, which also verifies smoke.2 and 0.2.0-beta.1 to 0.3.0-beta.11. Sequence 18 is higher than all of them (2 to 17).
- Permissions and the `MEW4` settings record unchanged from 0.3.0-beta.11.

Passed off the car: `make test`; `make test-ui` under Cygwin GCC, including the new cases in `accidental_start_and_done` (shown to fail against beta.11's code); `tests/run_preference_store.sh`; `make check-native`. During the beta.11 review, a randomized run of 3,000 fueling sessions with restarts found no saved-state, panel or button errors. Not run here: `make check-lifecycle` (needs the SDK's GLES2 host back end).

Needs an on-car check, with the car stopped: it installs as an update and keeps the saved settings; after **Start fill** then **Fill done** with no fuel added, picking another preset shows its recipe, and an out-of-reach Custom target shows *Target out of reach*; then everything still open from 0.3.0-beta.9 above.

## Replanning waits for an arriving level: 0.3.0-beta.13 (sequence 19)

Built from `main` at `8d418ab` (PR #38) as a native QNX program (`make check-native`) in a fresh build folder, with the pinned SDK (`0ea6d572`) and toolchain 1.3.0. Packaged with NBT Manager 0.46.0's `tools/package.py` (`--compress zstd`, `--icon release/icon.png --name MEthanol`) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`), with the same Windows `zstd` and `--name` workarounds as 0.3.0-beta.1.

- Program SHA-256 `e650e28683d5cf6136a7cf924676042042510e0cb32082dba4686e20d54cd80c` (2,297,992 bytes), identical to the build from the PR branch. `check_package.py --native` passed.
- Package SHA-256 `821e28df64aa7746937498ce76e90c7e0b8e60e9a4dd2ea2f21f4553766496fb` (802,311 bytes).
- Independent check: NBTMGR2 framing and exact manifest; the executable frame (8 MiB window) decodes to the built program; the asset frame holds only `nbt/icon.png` (identical to `release/icon.png`) and `nbt/name.txt` (`MEthanol`); the RSA-3072/SHA-256 signature verifies with the owner's public key, which also verifies smoke.2 and 0.2.0-beta.1 to 0.3.0-beta.12. Sequence 19 is higher than all of them (2 to 18).
- Permissions and the `MEW4` settings record unchanged from 0.3.0-beta.12.

Passed off the car: `make test`; `make test-ui` under Cygwin GCC, including the two new same-instant cases in `accidental_start_and_done` (the risen-level case shown to fail against beta.12's code); `tests/run_preference_store.sh`; `make check-native`. During the beta.12 review, a randomized run of 5,000 fueling sessions with restarts found no saved-state, panel or button errors. Not run here: `make check-lifecycle` (needs the SDK's GLES2 host back end).

Needs an on-car check, with the car stopped: it installs as an update and keeps the saved settings; then the 0.3.0-beta.12 checks and everything still open from 0.3.0-beta.9 above.

## Fill tools: 0.4.0-beta.1 (sequence 20)

The version moves to 0.4.0 for the new features and the new `MEW5` settings record. Built from `main` at `2baa02a` (PR #40) as a native QNX program (`make check-native`) in a fresh build folder, with the pinned SDK (`0ea6d572`) and toolchain 1.3.0. The car's copy is now stripped (`llvm-strip --strip-all`); the linked program with symbols, `methanol.full`, stays in the build folder for reading crash addresses. Packaged with NBT Manager 0.46.0's `tools/package.py` (`--compress zstd`, `--icon release/icon.png --name MEthanol`) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`), with the same Windows `zstd` and `--name` workarounds as 0.3.0-beta.1.

- Program SHA-256 `3b6101ebb6c9328991d20230ec2c4668a6223384dff389c2a80fba488be37ec9` (2,014,792 bytes), identical to the build from the PR branch. Its loaded segments are byte for byte those of `methanol.full`; only the ELF header's section-table fields differ. `check_package.py --native` passed.
- Package SHA-256 `6bd21149a17bd306ff3e3f86b7deff26602ae660920da99ed0ad46cef46c2f91` (743,608 bytes, 58,703 bytes smaller than 0.3.0-beta.13).
- Independent check: NBTMGR2 framing and exact manifest; the executable frame (8 MiB window) decodes to the built program; the asset frame holds only `nbt/icon.png` (identical to `release/icon.png`) and `nbt/name.txt` (`MEthanol`); the RSA-3072/SHA-256 signature verifies with the owner's public key, which also verifies smoke.2 and 0.2.0-beta.1 to 0.3.0-beta.13. Sequence 20 is higher than all of them (2 to 19).
- Permissions unchanged from 0.3.0-beta.13. Settings record `MEW5`; `MEW4` files load with the default target buttons, no Max blend, and their pump blends as station 1.

Passed off the car: `make test`; `make test-ui` under Cygwin GCC, with new tests for the target buttons and Max blend, pump stations, fill progress, History and the blend check (including a restart mid-check and applying the suggested flex blend), no history for a fill with no fuel, and loading `MEW4` settings; `tests/run_preference_store.sh`, including a fill still under check surviving a reload; `make check-native`. Not run here: `make check-lifecycle` (needs the SDK's GLES2 host back end).

Needs an on-car check, with the car stopped:

1. It installs as an update over 0.3.0-beta.13 and keeps the saved settings, with the pump blends as station 1.
2. Display: change Target button 1, and the dashboard's first button shows it.
3. Tank: set Max blend below a preset, and that preset is refused with the reason on the footer.
4. Pump fuel: switch stations and back; each keeps its own blends.
5. At the pump: after **Start fill**, the header shows *Added … of …* as the car's fuel level rises (only if iDrive updates the level while fueling).
6. After a matching fill with Auto ethanol and a drive: History shows *Checking*, then *Engine E..* once MHD's reading has held for 2 minutes, and the footer shows the blend check once.

Then everything still open from 0.3.0-beta.9 to 0.3.0-beta.13 above.

## Station switch and blend-check fixes: 0.4.0-beta.2 (sequence 21)

Built from `main` at `81dd656` (PR #42) as a native QNX program (`make check-native`, stripped as in 0.4.0-beta.1) in a fresh build folder, with the pinned SDK (`0ea6d572`) and toolchain 1.3.0. Packaged with NBT Manager 0.46.0's `tools/package.py` (`--compress zstd`, `--icon release/icon.png --name MEthanol`) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`), with the same Windows `zstd` and `--name` workarounds as 0.3.0-beta.1.

- Program SHA-256 `e3f99cc8ccc10b30ba6b46abd5e18defa75874eca25646c55d82033dceadeefe` (2,015,144 bytes), identical to the build from the PR branch. `check_package.py --native` passed.
- Package SHA-256 `db1d4771c442ad5f84c5e817e42721cd22cc2d46aa558da77dab95340d8dbba8` (743,759 bytes).
- Independent check: NBTMGR2 framing and exact manifest; the executable frame (8 MiB window) decodes to the built program; the asset frame holds only `nbt/icon.png` (identical to `release/icon.png`) and `nbt/name.txt` (`MEthanol`); the RSA-3072/SHA-256 signature verifies with the owner's public key, which also verifies smoke.2 and 0.2.0-beta.1 to 0.4.0-beta.1. Sequence 21 is higher than all of them (2 to 20).
- Permissions and the `MEW5` settings record unchanged from 0.4.0-beta.1.

What changed: switching *Pump station* after **Fill done** no longer leaves the old pumps' recipe on screen (it showed the old amounts under the new pump's label, and **Start fill** held them); after a Fill done with no fuel added, a pump blend or station change plans again from the current level. A **Start fill** and **Fill done** pressed by mistake while an earlier fill is being checked no longer abandons that check.

Passed off the car: `make test`; `make test-ui` under Cygwin GCC, including `station_switch_replans` and `check_survives_mistaken_done` (both shown to fail against 0.4.0-beta.1's code); `tests/run_preference_store.sh`; `make check-native`. Not run here: `make check-lifecycle` (needs the SDK's GLES2 host back end).

Needs an on-car check, with the car stopped: it installs as an update and keeps the saved settings; after **Fill done**, switching to a station with other pumps replaces the dashboard's amounts; then the 0.4.0-beta.1 checks above.

## Review fixes: 0.4.0-beta.3 (sequence 22)

Built from `main` at `5bb5d4a` (PR #44) as a native QNX program (`make check-native`, stripped as in 0.4.0-beta.1) in a fresh build folder, with the pinned SDK (`0ea6d572`) and toolchain 1.3.0. Packaged with NBT Manager 0.46.0's `tools/package.py` (`--compress zstd`, `--icon release/icon.png --name MEthanol`) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`), with the same Windows `zstd` and `--name` workarounds as 0.3.0-beta.1.

- Program SHA-256 `8d9b8910f1d83b4ff3b3dd9bfaa9dd8ef64e5df0769a5ba6558c3f4ddf2ab215` (2,022,452 bytes), identical to the build from the PR branch. `check_package.py --native` passed.
- Package SHA-256 `b25a34bfe2ffe7d0ae838f283721b822834ee733f042636d6dbd46033e596e7a` (747,503 bytes).
- Independent check: NBTMGR2 framing and exact manifest; the executable frame (8 MiB window) decodes to the built program; the asset frame holds only `nbt/icon.png` (identical to `release/icon.png`) and `nbt/name.txt` (`MEthanol`); the RSA-3072/SHA-256 signature verifies with the owner's public key, which also verifies 0.2.0-beta.1 to 0.4.0-beta.2. Sequence 22 is higher than all of them (3 to 21).
- Permissions unchanged from 0.4.0-beta.2. Settings record `MEW6`; `MEW5` files load without a pump suggestion, and `MEW4` and older as before.

What changed (the ten findings of the 0.4.0-beta.2 review): Max blend caps the blend a plan ends at, Tolerance included; after **Fill done** a new target, fill type, pump or station keeps waiting until the fuel level settles at a new value or the driver presses **No fuel** (*No fuel added: plan again* on the Plan page), and cancelling a last plan held again brings the wait back; a fill counts once the level has held 20 s, and History shows the measured amount for a fill that didn't match; a pump suggestion applies only to the station whose fill it came from, impossible estimates offer nothing, and the 2-minute steady check needs engine answers no more than 5 s apart; a check set aside by a mistaken Start and Done survives a restart; rejected edits change nothing; History and Pump fuel repaint when a check finishes; `make clean` accepts `methanol.full.map`.

Passed off the car: `make test`; `make test-ui` under Cygwin GCC, with new tests for each finding and for the `MEW6` and `MEW5` records; `tests/run_preference_store.sh`; the engine check's tests; `tests/test_package_contract.py`; `make check-native`; `make clean` with the map file present. The new tests weren't run against 0.4.0-beta.2's code (they use test hooks added here). Not run here: `make check-lifecycle` (needs the SDK's GLES2 host back end).

Needs an on-car check, with the car stopped:

1. It installs as an update over 0.4.0-beta.2 and keeps the saved settings (the first `MEW5` → `MEW6` load on the head unit).
2. After **Fill done** at the pump, the next plan appears about 20 s after iDrive's fuel level stops changing.
3. **Start fill** then **Fill done** with no fuel added, then a new preset: the panel says *Waiting for fuel*, the fueling button reads **No fuel**, and pressing it shows the new recipe.
4. Tank: with Max blend set, no plan ends above it (a full tank of high blend shows *Above Max blend*).

Then the 0.4.0-beta.1 checks above.

## Review fixes: 0.4.0-beta.4 (sequence 23)

Built from `main` at `960be08` (PRs #46 and #47) as a native QNX program (`make check-native`, stripped as in 0.4.0-beta.1) in a fresh build folder, with the pinned SDK (`0ea6d572`) and toolchain 1.3.0. Packaged with NBT Manager 0.46.0's `tools/package.py` (`--compress zstd`, `--icon release/icon.png --name MEthanol`) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`), with the same Windows `zstd` and `--name` workarounds as 0.3.0-beta.1.

- Program SHA-256 `657337fddb0014fb606010e8ba3bc8ca169f30bc711e50544565188626e01503` (2,029,812 bytes), identical to the build from the PR branch. `check_package.py --native` passed.
- Package SHA-256 `dc6c7b903e8bb7476e40cf6eb8f94a2e72532959eb702b590da3854882ec2f24` (751,395 bytes).
- Independent check: NBTMGR2 framing and exact manifest; the executable frame (8 MiB window) decodes to the built program; the asset frame holds only `nbt/icon.png` (identical to `release/icon.png`) and `nbt/name.txt` (`MEthanol`); the RSA-3072/SHA-256 signature verifies with the owner's public key, which also verifies 0.2.0-beta.1 to 0.4.0-beta.3. Sequence 23 is higher than all of them (3 to 22).
- Permissions unchanged from 0.4.0-beta.3. Settings move to `methanol-settings.bin` (format `MEW7`); the old `methanol-preferences.bin` is read once when the new file is missing and never written.

What changed: the fixes from the 0.4.0-beta.3 review (PR #46) and two later reviews (PR #47), listed in the [changelog](../CHANGELOG.md). In short: after a fill the app waits for a settled fuel level and a steady engine blend, and that wait always ends while the engine answers; it keeps evidence that fuel went in through dips, gaps and **Cancel**; held recipes stay within Max blend in either unit; pump estimates are shown as holding only for the planned amounts; and settings from 0.4.0-beta.2 keep saving.

Passed off the car: `make test` (16,000 blend cases); `make test-ui` under Cygwin GCC, with 37 new review tests, each failing on the code before its fix and passing after; `tests/run_preference_store.sh`, including going back to an older build; the engine check's tests; `tests/test_package_contract.py`; `make check-native`. Not run here: `make check-lifecycle` (needs the SDK's GLES2 host back end).

Needs an on-car check, with the car stopped:

1. It installs as an update over 0.4.0-beta.3 and keeps the saved settings (read once from the old file), and a changed setting survives a restart.
2. After a real fill, the fill counts about 20 s after iDrive's fuel level stops changing, and Auto waits for MHD's new blend to hold 30 s, ending even if it settles a point or two from the plan.
3. **Start fill** then **Fill done** by mistake, then **No fuel**: the last plan isn't held again once the level has moved.
4. **Cancel** mid-fill after fuel went in: the footer reads *Fuel went in before Cancel: check ethanol*, and the app waits for the new blend.
5. With MHD logging through its adapter, the blend check still completes.
6. The live E% reading and its 2 s refresh are unchanged.

Then the 0.4.0-beta.1 checks above.

## Handoff fixes: 0.4.0-beta.5 (sequence 24)

Built from `main` at `688227a` (PR #49) as a native QNX program (`make check-native`, stripped as in 0.4.0-beta.1) in a fresh build folder, with the pinned SDK (`0ea6d572`) and toolchain 1.3.0. Packaged with NBT Manager 0.46.0's `tools/package.py` (`--compress zstd`, `--icon release/icon.png --name MEthanol`) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`), with the same Windows `zstd` and `--name` workarounds as 0.3.0-beta.1.

- Program SHA-256 `fa6d1513e8a47a55047f56ff017f25ba9315edb71414c62f1a32acf5c70f675e` (2,034,740 bytes), identical to the build from the PR branch. `check_package.py --native` passed.
- Package SHA-256 `082314cd6958f69eb8216c3cc3d20cf09da3c158e0e9dbc38a15c19edc31be13` (753,907 bytes).
- Independent check: NBTMGR2 framing and exact manifest; the executable frame (8 MiB window) decodes to the built program; the asset frame holds only `nbt/icon.png` (identical to `release/icon.png`) and `nbt/name.txt` (`MEthanol`); the RSA-3072/SHA-256 signature verifies with the owner's public key, which also verifies 0.4.0-beta.1 to 0.4.0-beta.4. Sequence 24 is higher than all of them (20 to 23).
- Permissions unchanged from 0.4.0-beta.4. Settings move to `methanol-settings-v8.bin` (format `MEW8`); beta.4's `methanol-settings.bin`, else the older `methanol-preferences.bin`, is read once when the new file is missing and never written.

What changed: the fixes from the 0.4.0-beta.4 worker handoff (PR #49), listed in the [changelog](../CHANGELOG.md). In short: with Manual ethanol and the car's fuel level, a matching fill asks **Pumped as shown?** before the planned blend carries on; reported fuel is remembered across dips and restarts; restored plans keep their pump blends; the blend after a fill counts only from readings after the fill was measured; the fueling button does only what it showed; and a busy engine keeps its last reading.

Passed off the car: `make test` (16,000 blend cases); `make test-ui` under Cygwin GCC, with 14 new handoff tests, each failing on `22ad791` and passing after; `tests/run_preference_store.sh`, including going back to 0.4.0-beta.4; the engine check's tests; `tests/test_package_contract.py`; `make check-native`. Not run here: `make check-lifecycle` (needs the SDK's GLES2 host back end).

Needs an on-car check, with the car stopped:

1. It installs as an update over 0.4.0-beta.4 and keeps the saved settings (read once from beta.4's file), and a changed setting survives a restart.
2. With Manual ethanol and the car's fuel level, after a real fill, **Pumped as shown?** appears with the two pump amounts; **Yes, pumped as shown** carries the planned blend forward, and **No / not sure** asks for the blend.
3. **Start fill** then **Fill done** by mistake, then **No fuel**: works as before, and asks for a second press if the car reported more fuel.
4. **Cancel** mid-fill after fuel went in: the app waits for the level to settle, then for the new blend.
5. The live E% reading and its 2 s refresh are unchanged, including while MHD's logger is connected.

Then the 0.4.0-beta.1 checks above.

## Handoff fixes: 0.4.0-beta.6 (sequence 25)

Built from `main` at `5379725` (PR #51) as a native QNX program (`make check-native`, stripped as in 0.4.0-beta.1) in a fresh build folder, with the pinned SDK (`0ea6d572`) and toolchain 1.3.0. Packaged with NBT Manager 0.46.0's `tools/package.py` (`--compress zstd`, `--icon release/icon.png --name MEthanol`) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`), with the same Windows `zstd` and `--name` workarounds as 0.3.0-beta.1.

- Program SHA-256 `480920432b7d51746f391376c9e9e1bb06b1de96a7a88a545dc7e5c4399e6bcd` (2,035,972 bytes), identical to the build from the PR branch. `check_package.py --native` passed.
- Package SHA-256 `dbc0be3e5a2607a5972874da62c6cc0f88160950f20d85f6561337a03d86ed6c` (754,849 bytes).
- Independent check: NBTMGR2 framing and exact manifest; the executable frame decodes to the built program; the asset frame holds only `nbt/icon.png` (identical to `release/icon.png`) and `nbt/name.txt` (`MEthanol`); the RSA-3072/SHA-256 signature verifies with the owner's public key, which also verifies 0.4.0-beta.1 to 0.4.0-beta.5. Sequence 25 is higher than all of them (20 to 24).
- Permissions and the settings file (`methanol-settings-v8.bin`, `MEW8`) unchanged from 0.4.0-beta.5.

What changed: the fixes from the 0.4.0-beta.5 worker handoff (PR #51), listed in the [changelog](../CHANGELOG.md).

Passed off the car: `make test` (16,000 blend cases); `make test-ui` under Cygwin GCC, with 16 new handoff tests, each failing on `8c96046` and passing after; `tests/run_preference_store.sh`; the engine check's tests; `tests/test_package_contract.py`; `make check-native`. Not run here: `make check-lifecycle` (needs the SDK's GLES2 host back end).

Needs an on-car check, with the car stopped:

1. It installs as an update over 0.4.0-beta.5 and keeps the saved settings.
2. With Manual ethanol and the car's fuel level, **Pumped as shown?** shows the planned amounts in the current units, also after a restart, and **Yes** / **No / not sure** work.
3. Two quick presses on the fueling button never do something it didn't show.
4. **Cancel** mid-fill after fuel went in: the app waits for the level, then the blend.
5. The live E% reading and its 2 s refresh are unchanged.

Then the 0.4.0-beta.1 checks above.

## Handoff fixes: 0.4.0-beta.7 (sequence 26)

Built from `main` at `cfbd056` (PR #53) as a native QNX program (`make check-native`, stripped as in 0.4.0-beta.1) in a fresh build folder, with the pinned SDK (`0ea6d572`) and toolchain 1.3.0. Packaged with NBT Manager 0.46.0's `tools/package.py` (`--compress zstd`, `--icon release/icon.png --name MEthanol`) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`), with the same Windows `zstd` and `--name` workarounds as 0.3.0-beta.1.

- Program SHA-256 `9693974d6a1b481e0b74d012b55540c812f7efd2e99097d13d682c6f5124dc90` (2,042,180 bytes), identical to the build from the PR branch. `check_package.py --native` passed.
- Package SHA-256 `eeb44f10cb2b4e8adf74f6e1b7d134d0b1593f6b47731d875880ebb94920e0f2` (757,471 bytes).
- Independent check: NBTMGR2 framing and exact manifest; the executable frame decodes to the built program; the asset frame holds only `nbt/icon.png` (identical to `release/icon.png`) and `nbt/name.txt` (`MEthanol`); the RSA-3072/SHA-256 signature verifies with the owner's public key, which also verifies 0.4.0-beta.1 to 0.4.0-beta.6. Sequence 26 is higher than all of them (20 to 25).
- Permissions and the settings file (`methanol-settings-v8.bin`, `MEW8`) unchanged from 0.4.0-beta.6.

What changed: the fixes from the 0.4.0-beta.6 worker handoff (PR #53), listed in the [changelog](../CHANGELOG.md).

Passed off the car: `make test` (16,000 blend cases); `make test-ui` under Cygwin GCC, with 21 new handoff tests covering B6-01 to B6-17, each failing on `5d09da1` and passing after; a compile check for the desktop preview (B6-18); `tests/run_preference_store.sh`; the engine check's tests; `tests/test_package_contract.py`; `make check-native`. Not run here: `make check-lifecycle` (needs the SDK's GLES2 host back end).

Needs an on-car check, with the car stopped:

1. It installs as an update over 0.4.0-beta.6 and keeps the saved settings.
2. With Manual ethanol and the car's fuel level, **Pumped as shown?** fits the screen with its **Yes** button and amounts, and **Yes** waits while the fuel level is still settling.
3. **Start fill** after the amounts changed shows the new amounts first; a second press holds them.
4. A held plan keeps the same amounts after the app restarts.
5. The live E% reading and its 2 s refresh are unchanged.

Then the 0.4.0-beta.1 checks above.

## Handoff fixes: 0.4.0-beta.8 (sequence 27)

Built from `main` at `1712143` (PR #55) as a native QNX program (`make check-native`, stripped as in 0.4.0-beta.1) in a fresh build folder, with the pinned SDK (`0ea6d572`) and toolchain 1.3.0. Packaged with NBT Manager 0.46.0's `tools/package.py` (`--compress zstd`, `--icon release/icon.png --name MEthanol`) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`), with the same Windows `zstd` and `--name` workarounds as 0.3.0-beta.1.

- Program SHA-256 `cedab6af9ed6de61158c78e7f53fbc958b92d148251add4a2a296db3fb67499b` (2,048,212 bytes), identical to the build from the PR branch. `check_package.py --native` passed.
- Package SHA-256 `aba73258ff00da87090b92c68f0e3264435313c4395b0a7453e4847700d5500d` (760,459 bytes).
- Independent check: NBTMGR2 framing and exact manifest; the executable frame decodes to the built program; the asset frame holds only `nbt/icon.png` (identical to `release/icon.png`) and `nbt/name.txt` (`MEthanol`); the RSA-3072/SHA-256 signature verifies with the owner's public key, which also verifies 0.4.0-beta.1 to 0.4.0-beta.7. Sequence 27 is higher than all of them (20 to 26).
- Permissions unchanged from 0.4.0-beta.7. Settings move to `methanol-settings-v9.bin` (format `MEW9`); beta.7's `methanol-settings-v8.bin` is read once when the new file is missing and never written.

What changed: the fixes from the merge #53 worker handoff (PR #55), listed in the [changelog](../CHANGELOG.md).

Passed off the car: `make test` (16,000 blend cases); `make test-ui` under Cygwin GCC, with 22 new handoff tests covering M53-01 to M53-22, each failing on `cfbd056` and passing after (M53-14 checks the drawn labels for shortening); `tests/run_preference_store.sh`, with a new beta.7 settings-file case; the engine check's tests; `tests/test_package_contract.py`; `make check-native`. Not run here: `make check-lifecycle` (needs the SDK's GLES2 host back end).

Needs an on-car check, with the car stopped:

1. It installs as an update over 0.4.0-beta.7 and keeps the saved settings.
2. **Pumped as shown?** and its amounts fit the dashboard and the Plan page; in other units it asks **Pumped about this?**.
3. A Manual ethanol value from before a fill shows as **--**, and the Tank page offers *Enter new (was E…)*.
4. **Start fill** right after the iDrive fuel level stops updating waits for a fresh reading.
5. The live E% reading and its 2 s refresh are unchanged.

Then the 0.4.0-beta.1 checks above.

## All head units: 0.5.0-beta.5 (sequence 41)

The first release built by GitHub: both native QNX programs come from the [Tests run](https://github.com/anonpug/MEthanol-NBT-Manager/actions/runs/50992205170) on `main` at `05ad349` (PRs #90 and #92 to #94), with the pinned SDK (`c3399906`, v0.22.0) and toolchain 1.4.0. On the signing PC, `tools/check_cloud_build.py` confirmed the checksums and GitHub's signed record of that commit and workflow; no program was built there. Packaged with NBT Manager 0.50.3's `tools/package.py` (`9407108`; `@release/package.args --compress zstd`; `--platform qnx6.5-x86` for the original NBT) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`), with the same Windows temp-file wrapper as 0.5.0-beta.1.

- NBT Evo program SHA-256 `a1035faa8b50500b9d1c722a60bcca5fb85e4b78efa6d15c126009d102113575` (2,293,256 bytes).
- Original NBT program SHA-256 `32d422c13bae26f291d1935f34ebe77bb9e5f80f8d237355f7e9825a1b8aeb3f` (2,533,148 bytes).
- `MEthanol-0.5.0-beta.5.nbt` SHA-256 `585d2dedd3b9b40372ed4cd3238d996d1e02419b96f162605c40b003f2f0faf0` (851,265 bytes), platform `qnx6.5-armv7le`.
- `MEthanol-0.5.0-beta.5-x86.nbt` SHA-256 `55154ae4538b5cc204b29270809af4fa655ec105d5c2b05021ce49f44a0b2376` (928,197 bytes), platform `qnx6.5-x86`.
- Independent check of both: exact manifest, whose permission, setting and text lines match `release/package.args`; each executable frame decodes to GitHub's program; the asset frame holds only `nbt/icon.png` and `nbt/name.txt`; the RSA-3072/SHA-256 signature verifies with the owner's public key. The highest sequence among the earlier packages on the signing PC is 40.
- NBT Manager 0.50.3's own `nbt-verify` (`tools/verify_package.sh` with `PACKAGE` and `PUBLIC_KEY`, public key only) accepts both packages as uploaded to the release, each for its own platform, and refuses the NBT Evo package for `qnx6.5-x86`.
- Permissions and the settings file (`methanol-settings-v15.bin`, record `MEWF`) are unchanged from 0.5.0-beta.3.

What changed: four fuel planning fixes (PR #93), screens that kept an old message and cut-off texts (PR #94), and faster knob response (PR #92), listed in the [changelog](../CHANGELOG.md).

Passed off the car: all of GitHub's tests on `05ad349` (portable tests, all tests with memory-error detection, UI tests with the screen-fit check, both native builds, and packages signed with a throwaway key read back by NBT Manager's checker).

On 2026-12-22 the owner reported that it installs, runs and shows correct blends automatically, with no fill done yet. The checks below haven't been gone through one by one (NBT Evo, the owner's car).

Parked:

1. It installs as an update over the version on the car and keeps the saved settings, History, pump stations and Manual ethanol value. Tank size or Max blend is asked for once at most.
2. Turned quickly, the knob moves the selection one step per click, none skipped or doubled, and one press does one thing. The same after iDrive has taken the screen (camera, parking sensors) and given it back; the app stays open.
3. With Auto E%, the first recipe appears about 2 seconds after the first E% reading, and its E% matches the one shown by MHD.
4. If the first reading after a start is 4 or more points off the blend saved before, the recipe waits instead.
5. Checks 4 to 6 of 0.5.0-beta.3 below.

First fill (pump with the app on **Start fill**; read the screen only when stopped):

1. Note E%, fuel level and recipe, then **Start fill**. The amounts stay on screen while fueling, also when the engine's reading is gone with the ignition off.
2. **Fill done** doesn't give a new recipe from the old E%. The fuel level settles in about 20 seconds.
3. If E% moves, a recipe comes once it holds steady: 30 seconds at the planned blend, 2 minutes at another, 5 if that is far off.
4. If E% never moves, a recipe comes once about 4 L (1 gal) of the fill has been used and the reading has been steady for 5 minutes.
5. Note how long each wait took and the E% it settled at: these limits are estimates.

Original NBT: the same as for 0.5.0-beta.3 below. The app has never run on one.

## All head units: 0.5.0-beta.4 (sequence 40)

Built from `main` at `4b5fc11` (PRs #88 and #89) as two native QNX programs (`make check-native` and `make check-native QNX_CPU=x86`, stripped as in 0.4.0-beta.1) in a fresh clone, with the pinned SDK (`c3399906`, v0.22.0) and toolchain 1.4.0. Packaged with NBT Manager 0.50.3's `tools/package.py` (`9407108`; `@release/package.args --compress zstd`; `--platform qnx6.5-x86` for the original NBT) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`), with the same Windows temp-file wrapper as 0.5.0-beta.1.

- NBT Evo program SHA-256 `fc7616c419268c14b91d87317bc16a4570ea52a01b60f78b17dbd222b4523231` (2,291,368 bytes). `check_package.py` passed.
- Original NBT program SHA-256 `89d760a6364ea5e551b688101779eed0be73b9bbd05e648b83898a9034252dd3` (2,531,244 bytes). `check_package.py` passed. A Linux build of the same source gave the same program.
- `MEthanol-0.5.0-beta.4.nbt` SHA-256 `710d81a573f6c1fa061b9b70bfe4d440474147c054cc1caca95f92fceb1ae341` (850,268 bytes), platform `qnx6.5-armv7le`.
- `MEthanol-0.5.0-beta.4-x86.nbt` SHA-256 `c26a940823f526b125bc7f6b76a0ce01aeff0c27bfa0bdd6b7c580634198cadb` (927,442 bytes), platform `qnx6.5-x86`.
- Independent check of both: exact manifest, whose permission, setting and text lines match `release/package.args`; each executable frame decodes to its built program; the asset frame holds only `nbt/icon.png` and `nbt/name.txt`; the RSA-3072/SHA-256 signature verifies with the owner's public key. The highest sequence among the earlier packages on the signing PC is 39.
- NBT Manager 0.50.3's own `nbt-verify` (`tools/verify_package.sh` with `PACKAGE` and `PUBLIC_KEY`, public key only) accepts both packages as uploaded to the release, each for its own platform, and refuses the NBT Evo package for `qnx6.5-x86`.
- Permissions and the settings file (`methanol-settings-v15.bin`, record `MEWF`) are unchanged from 0.5.0-beta.3.

What changed: with Auto E%, the first recipe needs two engine readings in a row that agree instead of 30 seconds of them (PR #89). PR #88 changes only the README and its images.

Passed off the car: GitHub CI on `4b5fc11` (portable tests, all tests with memory-error detection, UI tests with the screen-fit check, both native builds, and packages signed with a throwaway key read back by NBT Manager's checker); `make check-native` for both CPUs again for this build.

Needs an on-car check, with the car stopped (NBT Evo, the owner's car):

1. It installs as an update over 0.5.0-beta.3 (or 0.5.0-beta.2) and keeps the saved settings, History, pump stations and Manual ethanol value.
2. With Auto E%, the first recipe appears about 2 seconds after the first E% reading, and the E% it uses matches the one shown by MHD.
3. If the first reading after a start is 4 or more points off the blend saved before, the recipe waits instead.
4. Checks 3 to 6 of 0.5.0-beta.3 below.

Original NBT: the same as for 0.5.0-beta.3 below.

## All head units: 0.5.0-beta.3 (sequence 39)

Built from `main` at `5d89f64` (PRs #84 to #86) as two native QNX programs (`make check-native` and `make check-native QNX_CPU=x86`, stripped as in 0.4.0-beta.1) in a fresh clone, with the pinned SDK (`c3399906`, v0.22.0) and toolchain 1.4.0. Packaged with NBT Manager 0.50.3's `tools/package.py` (`9407108`; `@release/package.args --compress zstd`; `--platform qnx6.5-x86` for the original NBT) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`), with the same Windows temp-file wrapper as 0.5.0-beta.1.

- NBT Evo program SHA-256 `cd7ab0fedfc4b793d10da05eb46cb7ad71cb7d1410e8be73ebdbae387dd3f537` (2,291,224 bytes). `check_package.py` passed.
- Original NBT program SHA-256 `83f00e6860dcf6e3fa29812d5aa9874b9f4ce1e0c79b37c3b447ca4f9fc13594` (2,531,132 bytes). `check_package.py` passed.
- `MEthanol-0.5.0-beta.3.nbt` SHA-256 `35658263824fe5f1a24633101bb26e02bbcd77ec4fe77d79117f9c9b65ca77ee` (850,266 bytes), platform `qnx6.5-armv7le`.
- `MEthanol-0.5.0-beta.3-x86.nbt` SHA-256 `a21ea7aea3c9887ea4c3096597baabcb496062aa1c5dcd5966bc32699f6c66ca` (927,156 bytes), platform `qnx6.5-x86`.
- Independent check of both: exact manifest, whose permission, setting and text lines match `release/package.args`; each executable frame decodes to its built program; the asset frame holds only `nbt/icon.png` and `nbt/name.txt`; the RSA-3072/SHA-256 signature verifies with the owner's public key. The highest sequence among the earlier packages on the signing PC is 38.
- Rebuilt: two more clean builds on the signing PC gave the same NBT Evo program. A Linux build gave the same original NBT program, but an NBT Evo program 96 bytes larger. There the source after preprocessing, the unoptimized compiler output, every other object and every linked library are identical; only the optimizer's output for `src/main.cpp` differs, between the Windows and Linux builds of the same compiler (clang 17.0.6). So an NBT Evo build made on Linux doesn't match the released file byte for byte.
- NBT Manager 0.50.3's own `nbt-verify` (`tools/verify_package.sh` with `PACKAGE` and `PUBLIC_KEY`, public key only) accepts both packages as uploaded to the release, each for its own platform, and refuses the NBT Evo package for `qnx6.5-x86`.
- Permissions unchanged from 0.5.0-beta.2. Settings move to `methanol-settings-v15.bin` (record `MEWF`); 0.5.0-beta.2's `methanol-settings-v13.bin` is read once and never written, so rolling back keeps its own settings.

What changed: the fixes from the 0.5.0-beta.2 review, the mid-fill correction and the optional blend uncertainty (PRs #84 to #86), listed in the [changelog](../CHANGELOG.md).

Passed off the car: GitHub CI on `5d89f64` (portable tests with 16,000 blend cases, all tests with memory-error detection, UI tests with the screen-fit check, both native builds, and packages signed with a throwaway key read back by NBT Manager's checker); `make check-native` for both CPUs again for this build.

Needs an on-car check, with the car stopped (NBT Evo, the owner's car):

1. It installs as an update over 0.5.0-beta.2 and keeps the saved settings, History, pump stations and Manual ethanol value. Tank size or Max blend is asked for once at most, and only if it still has its default.
2. With Auto E%, the first recipe appears after about 30 seconds of steady E%, and at once on later starts with the same reading.
3. The screen shows from the start, and the app stays open when iDrive takes the screen (camera, parking sensors) and gives it back.
4. While a fill is held, **Plan → Correct pumped amount** opens, offers ways to finish, and the dashboard then shows only what is still to add. It can be tried without fueling and ended with **Cancel**.
5. **Blend uncertainty** is off after the update, and nothing else on screen changes until it is turned on.
6. The live E% reading and its 2 s refresh are unchanged with MHD.

Original NBT: the 0.5.0-beta.1 checks below, plus that the app starts and the screen updates (each frame is now sent once).

## All head units: 0.5.0-beta.2 (sequence 38)

Built from `main` at `0877163` (PRs #78 to #82) as two native QNX programs (`make check-native` and `make check-native QNX_CPU=x86`, stripped as in 0.4.0-beta.1) in a fresh clone, with the pinned SDK (`c3399906`, v0.22.0) and toolchain 1.4.0. Packaged with NBT Manager 0.50.3's `tools/package.py` (`9407108`; `@release/package.args --compress zstd`; `--platform qnx6.5-x86` for the original NBT) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`), with the same Windows temp-file wrapper as 0.5.0-beta.1.

- NBT Evo program SHA-256 `927e1a0d3ce0e00032b5d3c80fb7254ba2f6297c7b1fc991e671714c0bee9c91` (2,255,756 bytes). `check_package.py` passed.
- Original NBT program SHA-256 `a24c034ced17f40a3ef8369aa0d1d11bb23f305713c695819f54486258c4482b` (2,490,432 bytes). `check_package.py` passed.
- `MEthanol-0.5.0-beta.2.nbt` SHA-256 `d383bc3fc542e03a17711badf96873413f21c0cf995b89512876b01cd6b48d13` (834,165 bytes), platform `qnx6.5-armv7le`.
- `MEthanol-0.5.0-beta.2-x86.nbt` SHA-256 `12e662cfc46474065362ff270c0634dc787114c36aa2258e788deb89f1b36b23` (911,693 bytes), platform `qnx6.5-x86`.
- Independent check of both: NBTMGR2 framing and exact manifest, whose permission, setting and text lines match `release/package.args` (bridge 1.24; required `show,controller`; optional `status,live-settings,car-data,diag,companion`; car data `sensors.fuel`; diagnostics `12:read+mhd-monitor`); each executable frame decodes to its built program; the asset frame holds only `nbt/icon.png` and `nbt/name.txt`; the RSA-3072/SHA-256 signature verifies with the owner's public key, which also verifies all 36 earlier MEthanol packages on the signing PC (sequences 3 to 37). Sequence 38 is higher than all of them.
- NBT Manager 0.50.3's own `nbt-verify` (`tools/verify_package.sh` with `PACKAGE` and `PUBLIC_KEY`, public key only) accepts both packages as uploaded to the release, each for its own platform, and refuses the NBT Evo package for `qnx6.5-x86`.
- Settings format unchanged (`methanol-settings-v13.bin`).
- A first beta.2 build from `50e01c1` (before PRs #79 to #82) was signed with the same version and sequence but never published; it is not this release.

What changed: the 0.5.0-beta.1 review fixes, the settled-E% wait, the phone page and the engine's own ethanol value (PRs #78 to #82), listed in the [changelog](../CHANGELOG.md).

Passed off the car: `make test` (16,000 blend cases); `make test-ui` against SDK v0.22.0, including the screen-fit check (11,250 labels in 531 renders, no cut text); `tests/run_preference_store.sh`; the engine check's tests; `make test-package` (15 tests); `make check-native` for both CPUs; GitHub CI on `0877163` (portable tests, all tests with memory-error detection, UI tests and native builds). On the signing PC the undefined-behaviour half of `make test-asan` ran clean; its compiler has no AddressSanitizer.

Needs an on-car check, with the car stopped (NBT Evo, the owner's car):

1. It installs as an update over 0.5.0-beta.1 and keeps the saved settings, History, pump stations and Manual ethanol value. App Manager lists the new optional *phone screen* permission and the engine read.
2. First-run setup, if shown, is asked only once.
3. The live E% reading and its 2 s refresh are unchanged with MHD; after a fill the next recipe waits for a settled reading as described in the changelog.
4. The phone page in the NBT Manager phone app shows E%, fuel level and the recipes, and changes nothing.

Original NBT: the 0.5.0-beta.1 checks above, plus that the app starts (it now exports `kdMain`).

## All head units: 0.5.0-beta.1 (sequence 37)

Built from `main` at `cbcd8e2` (PR #76) as two native QNX programs (`make check-native` and `make check-native QNX_CPU=x86`, stripped as in 0.4.0-beta.1) in fresh build folders, with the pinned SDK (`c3399906`, v0.22.0) and toolchain 1.4.0. Packaged with NBT Manager 0.50.3's `tools/package.py` (`--compress zstd`, `--icon release/icon.png --name MEthanol`; `--platform qnx6.5-x86` for the original NBT) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`), with the same Windows `zstd` and `--name` workarounds as 0.3.0-beta.1.

- NBT Evo program SHA-256 `f33ff67b5cc95bf14df34efa65cc7cbaced6eb3ac62a06565229da633d7e74ce` (ARM), identical to the build from the PR branch. `check_package.py --native --cpu armle-v7` passed.
- Original NBT program SHA-256 `0d4eedcd74159883a975c9eaf77b1c20ade4f3dfa9bddda7fb3998f578079604` (Intel 80386; imports only `libc.so.3`, `libm.so.2`, `libsocket.so.3`; has `DT_HASH`), identical to the build from the PR branch. `check_package.py --native --cpu x86` passed.
- `MEthanol-0.5.0-beta.1.nbt` SHA-256 `7aabc2d82c0e112ee249482d65bb187082e77cf50c0ad3bd7237e76ed93c7ad2` (825,715 bytes), platform `qnx6.5-armv7le`.
- `MEthanol-0.5.0-beta.1-x86.nbt` SHA-256 `a4850b662007b2e1b9fa98bfbf3365766b06aa4068e8685164dadaf3272f70fe` (902,119 bytes), platform `qnx6.5-x86`.
- Independent check of both: NBTMGR2 framing and exact manifest (same app ID, permissions and settings as 0.4.0-beta.17, apart from the platform line); each executable frame decodes to its built program; the asset frame holds only `nbt/icon.png` (identical to `release/icon.png`) and `nbt/name.txt` (`MEthanol`); the RSA-3072/SHA-256 signature verifies with the owner's public key, which also verifies every earlier MEthanol package on the signing PC. Sequence 37 is higher than all of them.
- Settings format unchanged (`methanol-settings-v13.bin`), so updating from or rolling back to 0.4.0-beta.17 keeps the settings.

What changed: original NBT (x86) package, compact 800×480 layout, CUSTOM/BACK hints on the original NBT, SDK v0.22.0 and toolchain 1.4.0 (PR #76), listed in the [changelog](../CHANGELOG.md).

Passed off the car: `make test` (16,000 blend cases); `make test-ui` under Cygwin GCC against SDK v0.22.0, including a new check that renders every settings and dashboard scene at 800×480, 1280×480 and 1440×540 with no cut text (3,471 labels in 180 renders); `tests/run_preference_store.sh`; the engine check's tests; the package contract tests, including CPU checks; `make check-native` for both CPUs; `make clean` on the x86 build folder; GitHub's portable CI. Not run here: `make check-lifecycle` (needs the SDK's GLES2 host back end).

Needs an on-car check, with the car stopped.

NBT Evo (this is the owner's car):

1. It installs as an update over 0.4.0-beta.17 and keeps the saved settings, History, pump stations and Manual ethanol value.
2. The 1280×480 dashboard and settings look the same as before; the page list's hint now reads *Turn: page | Press: open | OPTION: dashboard*.
3. The fuel level and the live E% reading with its 2 s refresh are unchanged.

Original NBT (no such car tested yet; NBT Manager's own original-NBT screen support is also not yet confirmed on a unit):

1. The package installs and MEthanol starts from App Manager (the program loads with only the unit's C, maths and socket libraries).
2. The screen shows the dashboard (drawn on the CPU through the unit's libKD), at its size.
3. The knob turns and presses, **Custom** opens the fuel settings and **BACK** returns, as the on-screen hints say.
4. The car's fuel level appears with car data allowed. Whether the MHD engine E% reading works there is unknown; Manual E% works either way.

Then the 0.4.0-beta.1 checks above.

## Review fixes: 0.4.0-beta.17 (sequence 36)

Built from `main` at `20006e6` (PR #73) as a native QNX program (`make check-native`, stripped as in 0.4.0-beta.1) in a fresh build folder, with the pinned SDK (`0ea6d572`) and toolchain 1.3.0. Packaged with NBT Manager 0.46.0's `tools/package.py` (`--compress zstd`, `--icon release/icon.png --name MEthanol`) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`), with the same Windows `zstd` and `--name` workarounds as 0.3.0-beta.1.

- Program SHA-256 `5405f90caf6990c256a8119080584310117ab2141f195c3f50ec2b1346891e54` (2,064,008 bytes), identical to the build from the PR branch. `check_package.py --native` passed.
- Package SHA-256 `6fe4a8320341d8bcbb45b8ed740fac8c0849660fc2ad562a97068e245dbc8de1` (767,956 bytes).
- Independent check: NBTMGR2 framing and exact manifest; the executable frame decodes to the built program; the asset frame holds only `nbt/icon.png` (identical to `release/icon.png`) and `nbt/name.txt` (`MEthanol`); the RSA-3072/SHA-256 signature verifies with the owner's public key, which also verifies every earlier MEthanol package and the three engine probes. Sequence 36 is higher than all of them.
- Permissions and the settings format (`methanol-settings-v13.bin`, record `MEWD`) unchanged from 0.4.0-beta.16, so rolling back keeps the settings.

What changed: the fixes from the 0.4.0-beta.16 review (PR #73), listed in the [changelog](../CHANGELOG.md).

Passed off the car: `make test` (16,000 blend cases); `make test-ui` under Cygwin GCC, with every fuel-menu test also run on its own and three new review tests covering B16-01 to B16-03 with their controls, each failing on `138c288` and passing after; `tests/run_preference_store.sh`; the engine check's tests; the package contract tests; `make check-native`. Not run here: `make check-lifecycle` (needs the SDK's GLES2 host back end).

Needs an on-car check, with the car stopped:

1. It installs as an update over 0.4.0-beta.16 and keeps the saved settings, History, pump stations and Manual ethanol value.
2. The fuel level appears and updates as before, including after iDrive restarts NBT Manager. *Checking fuel level* is not expected; if it shows, note when, and check that setting Fuel level to Manual clears it.
3. With Manual ethanol, a small dip in the fuel reading doesn't ask for Ethanol in tank; adding fuel without **Start fill** still does (*Fuel level rose without Start fill*).
4. The live E% reading and its 2 s refresh are unchanged.

Then the 0.4.0-beta.1 checks above.

## Review fixes: 0.4.0-beta.16 (sequence 35)

Built from `main` at `0319ef9` (PR #71) as a native QNX program (`make check-native`, stripped as in 0.4.0-beta.1) in a fresh build folder, with the pinned SDK (`0ea6d572`) and toolchain 1.3.0. Packaged with NBT Manager 0.46.0's `tools/package.py` (`--compress zstd`, `--icon release/icon.png --name MEthanol`) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`), with the same Windows `zstd` and `--name` workarounds as 0.3.0-beta.1.

- Program SHA-256 `a26942b46d09fe61f939ecbf00e89e1f6f19ad54fc15e5ae82c2bd35e90af601` (2,064,008 bytes), identical to the build from the PR branch. `check_package.py --native` passed.
- Package SHA-256 `4c13e2753cc496d1178f76c0b10daf84a14aa7e2ff27b6562c009e46cd518af7` (767,783 bytes).
- Independent check: NBTMGR2 framing and exact manifest; the executable frame decodes to the built program; the asset frame holds only `nbt/icon.png` (identical to `release/icon.png`) and `nbt/name.txt` (`MEthanol`); the RSA-3072/SHA-256 signature verifies with the owner's public key, which also verifies every earlier MEthanol package and the three engine probes. Sequence 35 is higher than all of them.
- Permissions and the settings format (`methanol-settings-v13.bin`, record `MEWD`) unchanged from 0.4.0-beta.15, so rolling back keeps the settings.

What changed: the fixes from the 0.4.0-beta.15 review (PR #71), listed in the [changelog](../CHANGELOG.md).

Passed off the car: `make test` (16,000 blend cases); `make test-ui` under Cygwin GCC, with every fuel-menu test also run on its own and eleven new review tests covering B15-01 to B15-11 with their controls, each failing on `99200ab` and passing after; `tests/run_preference_store.sh`; the engine check's tests; the package contract tests; `make check-native`. Not run here: `make check-lifecycle` (needs the SDK's GLES2 host back end).

Needs an on-car check, with the car stopped:

1. It installs as an update over 0.4.0-beta.15 and keeps the saved settings, History, pump stations and Manual ethanol value.
2. The fuel level appears and updates as before, including after iDrive restarts NBT Manager. If it shows *Checking fuel level* while parked, note how long it stays (the app waits for three new fuel messages over 10 s).
3. With Manual ethanol, Manual → Auto → Manual after adding fuel asks for Ethanol in tank instead of reusing the old value; without adding fuel the old value is kept.
4. The live E% reading and its 2 s refresh are unchanged.

Then the 0.4.0-beta.1 checks above.

## Review fixes: 0.4.0-beta.15 (sequence 34)

Built from `main` at `101860b` (PR #69) as a native QNX program (`make check-native`, stripped as in 0.4.0-beta.1) in a fresh build folder, with the pinned SDK (`0ea6d572`) and toolchain 1.3.0. Packaged with NBT Manager 0.46.0's `tools/package.py` (`--compress zstd`, `--icon release/icon.png --name MEthanol`) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`), with the same Windows `zstd` and `--name` workarounds as 0.3.0-beta.1.

- Program SHA-256 `51b817a06c49052574b0b604973b5558aa825b09c2d0d3a466d6c87f4ff09c6c` (2,062,136 bytes), identical to the build from the PR branch. `check_package.py --native` passed.
- Package SHA-256 `d2f05854abab0678458186ddca09f3fa13e6aa12073837e1adabbc4f925ffba5` (766,833 bytes).
- Independent check: NBTMGR2 framing and exact manifest; the executable frame decodes to the built program; the asset frame holds only `nbt/icon.png` (identical to `release/icon.png`) and `nbt/name.txt` (`MEthanol`); the RSA-3072/SHA-256 signature verifies with the owner's public key, which also verifies every earlier MEthanol package and the three engine probes. Sequence 34 is higher than all of them.
- Permissions and the settings format (`methanol-settings-v13.bin`, record `MEWD`) unchanged from 0.4.0-beta.14, so rolling back keeps the settings.

What changed: the fixes from the 0.4.0-beta.14 review (PR #69), listed in the [changelog](../CHANGELOG.md).

Passed off the car: `make test` (16,000 blend cases); `make test-ui` under Cygwin GCC, with every fuel-menu test also run on its own and four new review tests covering B14-01 to B14-04 with their controls, each failing on `71efad9` and passing after; `tests/run_preference_store.sh`; the engine check's tests; the package contract tests; `make check-native`. Not run here: `make check-lifecycle` (needs the SDK's GLES2 host back end).

Needs an on-car check, with the car stopped:

1. It installs as an update over 0.4.0-beta.14 and keeps the saved settings, History, pump stations and Manual ethanol value.
2. With Manual ethanol, adding fuel without **Start fill** replaces the dashboard's pump amounts with *Fuel level rose* until the level settles, then asks for Ethanol in tank.
3. Normal launch, BACK and reopen; the fuel level and E% show as before, and stay stable after iDrive restarts NBT Manager.
4. The live E% reading and its 2 s refresh are unchanged.

Then the 0.4.0-beta.1 checks above.

## Review fixes: 0.4.0-beta.14 (sequence 33)

Built from `main` at `905bc44` (PR #67) as a native QNX program (`make check-native`, stripped as in 0.4.0-beta.1) in a fresh build folder, with the pinned SDK (`0ea6d572`) and toolchain 1.3.0. Packaged with NBT Manager 0.46.0's `tools/package.py` (`--compress zstd`, `--icon release/icon.png --name MEthanol`) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`), with the same Windows `zstd` and `--name` workarounds as 0.3.0-beta.1.

- Program SHA-256 `4108d6ef63a7c66726744716f625d5ee40126975caf55718362421827bfc2192` (2,061,336 bytes), identical to the build from the PR branch. `check_package.py --native` passed.
- Package SHA-256 `1103f24c36e47f844e4c36c03bb6a7a1cf4f1581a2314bd896a93193ffaf0d89` (766,689 bytes).
- Independent check: NBTMGR2 framing and exact manifest; the executable frame decodes to the built program; the asset frame holds only `nbt/icon.png` (identical to `release/icon.png`) and `nbt/name.txt` (`MEthanol`); the RSA-3072/SHA-256 signature verifies with the owner's public key, which also verifies every earlier MEthanol package and the three engine probes. Sequence 33 is higher than all of them.
- Permissions unchanged from 0.4.0-beta.13. Settings move to `methanol-settings-v13.bin` (record `MEWD`, the `MEW9` layout with the saved fuel level in its last word); beta.13's `methanol-settings-v12.bin` is read once and never written, so rolling back keeps beta.13's own settings.

What changed: the fixes from the 0.4.0-beta.13 review (PR #67), listed in the [changelog](../CHANGELOG.md).

Passed off the car: `make test` (16,000 blend cases); `make test-ui` under Cygwin GCC, with every fuel-menu test also run on its own and three new review tests covering B13-01 to B13-03 with their controls, each failing on `625a803` and passing after; `tests/run_preference_store.sh`, with a new case for reading beta.13's file once (its `MEWC` record made with this build's encoder and relabelled, not a file written by beta.13); the engine check's tests; the package contract tests; `make check-native`. Not run here: `make check-lifecycle` (needs the SDK's GLES2 host back end).

Needs an on-car check, with the car stopped:

1. It installs as an update over 0.4.0-beta.13 and keeps the saved settings, History and pump stations; with Manual ethanol, Ethanol in tank asks to be entered once.
2. With Manual ethanol and the car's level, adding fuel without **Start fill** makes **Start fill** wait for the level to settle, then asks for Ethanol in tank.
3. The car's fuel level still updates promptly while parked, and after iDrive restarts NBT Manager a changed level appears within about 10 seconds.
4. The live E% reading and its 2 s refresh are unchanged.

Then the 0.4.0-beta.1 checks above.

## Review fixes: 0.4.0-beta.13 (sequence 32)

Built from `main` at `985b99b` (PR #65) as a native QNX program (`make check-native`, stripped as in 0.4.0-beta.1) in a fresh build folder, with the pinned SDK (`0ea6d572`) and toolchain 1.3.0. Packaged with NBT Manager 0.46.0's `tools/package.py` (`--compress zstd`, `--icon release/icon.png --name MEthanol`) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`), with the same Windows `zstd` and `--name` workarounds as 0.3.0-beta.1.

- Program SHA-256 `007ada48e480bd0b63958749cd439375ccc9f037cc1ff01b029509e92973b948` (2,060,712 bytes), identical to the build from the PR branch. `check_package.py --native` passed.
- Package SHA-256 `f8489749b516a03f039fe36a8200e2bac9cfe7543dfbe30293216360701b8ea6` (766,412 bytes).
- Independent check: NBTMGR2 framing and exact manifest; the executable frame decodes to the built program; the asset frame holds only `nbt/icon.png` (identical to `release/icon.png`) and `nbt/name.txt` (`MEthanol`); the RSA-3072/SHA-256 signature verifies with the owner's public key, which also verifies every earlier MEthanol package and the three engine probes. Sequence 32 is higher than all of them.
- Permissions unchanged from 0.4.0-beta.12. Settings move to `methanol-settings-v12.bin` (record `MEWC`, the `MEW9` layout with no new flags); beta.11 and beta.12's `methanol-settings-v11.bin` is read once and never written, so rolling back keeps that build's own settings.

What changed: the fixes from the 0.4.0-beta.12 review (PR #65), listed in the [changelog](../CHANGELOG.md).

Passed off the car: `make test` (16,000 blend cases); `make test-ui` under Cygwin GCC, with every fuel-menu test also run on its own and 16 new review tests covering B12-01 to B12-19, each failing on `9e77996` and passing after (B12-08's four cases each checked on their own; its `MEWB` records are made with this build's encoder and relabelled, not files written by beta.11 or beta.12); a new native-preflight case (B12-13) in `tests/test_package_contract.py`; `tests/run_preference_store.sh`, with a new case for reading beta.12's file once; the engine check's tests; `make check-native`. The README screenshots match the offscreen capture pixel for pixel (the Plan image was regenerated). Not run here: `make check-lifecycle` (needs the SDK's GLES2 host back end).

Needs an on-car check, with the car stopped:

1. It installs as an update over 0.4.0-beta.12 and keeps the saved settings, History and pump stations; with Manual ethanol, Ethanol in tank asks to be entered once.
2. After a fill, **Done fueling** shows *Pumped as shown?* (Manual ethanol) or a wait for the new ethanol reading (Auto), not *Tank updated*, until the blend is known.
3. With Manual ethanol and the car's level, a refill made without **Start fill** asks for Ethanol in tank again.
4. The car's fuel level still updates promptly while parked and after iDrive restarts NBT Manager.
5. The live E% reading and its 2 s refresh are unchanged.

Then the 0.4.0-beta.1 checks above.

## Review fixes: 0.4.0-beta.12 (sequence 31)

Built from `main` at `56f9636` (PR #63) as a native QNX program (`make check-native`, stripped as in 0.4.0-beta.1) in a fresh build folder, with the pinned SDK (`0ea6d572`) and toolchain 1.3.0. Packaged with NBT Manager 0.46.0's `tools/package.py` (`--compress zstd`, `--icon release/icon.png --name MEthanol`) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`), with the same Windows `zstd` and `--name` workarounds as 0.3.0-beta.1.

- Program SHA-256 `36bd7f4e1782c2d69615069d30d8c7aae4bdba4c133803e9c46867ebe965c78c` (2,056,200 bytes), identical to the build from the PR branch. `check_package.py --native` passed.
- Package SHA-256 `7ab86c6f2cfdb5259d069c0503f6edca07bc4e968b3c4d9d4aa6ff6beea42e2d` (764,577 bytes).
- Independent check: NBTMGR2 framing and exact manifest; the executable frame decodes to the built program; the asset frame holds only `nbt/icon.png` (identical to `release/icon.png`) and `nbt/name.txt` (`MEthanol`); the RSA-3072/SHA-256 signature verifies with the owner's public key, which also verifies every earlier MEthanol package and the three engine probes. Sequence 31 is higher than all of them.
- Permissions and the settings format (`MEWB`, `methanol-settings-v11.bin`) unchanged from 0.4.0-beta.11.

What changed: the fixes from the 0.4.0-beta.11 review (PR #63), listed in the [changelog](../CHANGELOG.md).

Passed off the car: `make test` (16,000 blend cases); `make test-ui` under Cygwin GCC, with 14 new review tests covering B11-01 to B11-13, each failing on `4db195d` and passing after (B11-04, 05, 06 and 09 start from records made with this build's encoder and relabelled `MEWA`, not files written by 0.4.0-beta.10); `tests/run_preference_store.sh`; the engine check's tests; `tests/test_package_contract.py`; `make check-native`. A space in the build folder's path now stops every target with a clear message (B11-15, checked by hand). Not run here: `make check-lifecycle` (needs the SDK's GLES2 host back end).

Needs an on-car check, with the car stopped:

1. It installs as an update over 0.4.0-beta.11 and keeps the saved settings, History and pump stations.
2. Right after a fill under 1 L, a new **Done fueling** shows that the last fill's level is still settling, and the message clears once the level settles.
3. Opening an editor and pressing twice quickly doesn't save a value that was never on screen.
4. The live E% reading and its 2 s refresh are unchanged.

Then the 0.4.0-beta.1 checks above.

## Review fixes: 0.4.0-beta.11 (sequence 30)

Built from `main` at `a3c8311` (PR #61) as a native QNX program (`make check-native`, stripped as in 0.4.0-beta.1) in a fresh build folder, with the pinned SDK (`0ea6d572`) and toolchain 1.3.0. Packaged with NBT Manager 0.46.0's `tools/package.py` (`--compress zstd`, `--icon release/icon.png --name MEthanol`) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`), with the same Windows `zstd` and `--name` workarounds as 0.3.0-beta.1.

- Program SHA-256 `c5635fea95a66550a2cde2d07e0365b9a36c668fd2db6436dab2fc7f7a6f9e07` (2,054,248 bytes), identical to the build from the PR branch. `check_package.py --native` passed.
- Package SHA-256 `388f19fa71ba05a599cea8da9637e413ccf328b8a062965efa003c4c82968f01` (763,931 bytes).
- Independent check: NBTMGR2 framing and exact manifest; the executable frame decodes to the built program; the asset frame holds only `nbt/icon.png` (identical to `release/icon.png`) and `nbt/name.txt` (`MEthanol`); the RSA-3072/SHA-256 signature verifies with the owner's public key, which also verifies every earlier MEthanol package (0.2.0-beta.1 to 0.4.0-beta.10) and the three engine probes. Sequence 30 is higher than all of them.
- Permissions unchanged from 0.4.0-beta.10. Settings move to `methanol-settings-v11.bin` (record `MEWB`, the `MEW9` layout with two more fueling flags); beta.10's `methanol-settings-v10.bin` is read once and never written, so rolling back keeps that build's own settings.

What changed: the fixes from the 0.4.0-beta.10 review (PR #61), listed in the [changelog](../CHANGELOG.md). The waits after a fill are unchanged; the changelog now states them exactly.

Passed off the car: `make test` (16,000 blend cases); `make test-ui` under Cygwin GCC, with 18 new review tests covering B10-01 to B10-17, each failing on `e648b72` and passing after (B10-04, 09 and 15 start from older-format records made with this build's encoder and relabelled `MEW9`, not files written by those builds); `tests/run_preference_store.sh`, with a new case for reading beta.10's file once; the engine check's tests; `tests/test_package_contract.py`; `make check-native`. The build now stops with a clear message for a path with a space (B10-19, checked by hand). Not run here: `make check-lifecycle` (needs the SDK's GLES2 host back end).

Needs an on-car check, with the car stopped:

1. It installs as an update over 0.4.0-beta.10 and keeps the saved settings, History and pump stations.
2. If Manual ethanol was in use with settings from 0.4.0-beta.9 or older, Ethanol in tank asks to be entered once.
3. Right after a fill under 1 L, **Start fill** says the last fill's level is still settling, then works about 20 seconds after the level settles.
4. A Plan page scrolled so **Done fueling** is off screen doesn't act until it's shown.
5. The live E% reading and its 2 s refresh are unchanged.

Then the 0.4.0-beta.1 checks above.

## Review fixes: 0.4.0-beta.10 (sequence 29)

Built from `main` at `ba89168` (PR #59) as a native QNX program (`make check-native`, stripped as in 0.4.0-beta.1) in a fresh build folder, with the pinned SDK (`0ea6d572`) and toolchain 1.3.0. Packaged with NBT Manager 0.46.0's `tools/package.py` (`--compress zstd`, `--icon release/icon.png --name MEthanol`) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`), with the same Windows `zstd` and `--name` workarounds as 0.3.0-beta.1.

- Program SHA-256 `1396cd6a783d8d062d06f99de4c84b8de9dbfe7ec500de686383921722a76d38` (2,052,708 bytes), identical to the build from the PR branch. `check_package.py --native` passed.
- Package SHA-256 `3b55d6983ea06e743772e7b2318358bc87547a64e2f2050293c0f35d33b8b928` (762,855 bytes).
- Independent check: NBTMGR2 framing and exact manifest; the executable frame decodes to the built program; the asset frame holds only `nbt/icon.png` (identical to `release/icon.png`) and `nbt/name.txt` (`MEthanol`); the RSA-3072/SHA-256 signature verifies with the owner's public key, which also verifies 0.4.0-beta.1 to 0.4.0-beta.9. Sequence 29 is higher than all of them (20 to 28).
- Permissions unchanged from 0.4.0-beta.9. Settings move to `methanol-settings-v10.bin` (record `MEWA`, the `MEW9` layout); beta.8 and beta.9's `methanol-settings-v9.bin` is read once and never written, so rolling back keeps that build's own settings.

What changed: the fixes from the 0.4.0-beta.9 review (PR #59), listed in the [changelog](../CHANGELOG.md), and the owner's choice of a 2-minute steady blend (was 5) after a fill when the engine's blend isn't the planned one.

Passed off the car: `make test` (16,000 blend cases); `make test-ui` under Cygwin GCC, with 15 new review tests covering B9-01 to B9-15, each failing on `f4e5c5b` and passing after (B9-01, 02 and 13 load settings records written by 0.4.0-beta.7's and beta.8's own code); `tests/run_preference_store.sh`, with a new case for reading beta.9's file once; the engine check's tests; `tests/test_package_contract.py`; `make check-native`. Not run here: `make check-lifecycle` (needs the SDK's GLES2 host back end).

Needs an on-car check, with the car stopped:

1. It installs as an update over 0.4.0-beta.9 (or beta.8) and keeps the saved settings, History and pump stations.
2. After a fill whose blend differs from the plan, the dashboard waits about 2 minutes of steady engine readings, then shows the new blend.
3. A Manual-ethanol fill still asks **Pumped as shown?**, and answering **No / not sure** then entering a value keeps that value for the next plan.
4. Returning from Settings with OPTION shows the dashboard before a press acts on it.
5. The live E% reading and its 2 s refresh are unchanged.

Then the 0.4.0-beta.1 checks above.

## Review fixes: 0.4.0-beta.9 (sequence 28)

Built from `main` at `d2f1370` (PR #57) as a native QNX program (`make check-native`, stripped as in 0.4.0-beta.1) in a fresh build folder, with the pinned SDK (`0ea6d572`) and toolchain 1.3.0. Packaged with NBT Manager 0.46.0's `tools/package.py` (`--compress zstd`, `--icon release/icon.png --name MEthanol`) and signed locally with the owner's existing developer key (public key SHA-256 `b0f8f484c9eef21d…`), with the same Windows `zstd` and `--name` workarounds as 0.3.0-beta.1.

- Program SHA-256 `29a9953e4b0ab963f7237741ead33dd4cd6c85b8340e0a73e47c4d4ea84d8809` (2,050,164 bytes), identical to the build from the PR branch. `check_package.py --native` passed.
- Package SHA-256 `30d43bc7b0dddaa65d224d922bc1f1d93b95b1d2f64709972aa801ce71616ee5` (761,539 bytes).
- Independent check: NBTMGR2 framing and exact manifest; the executable frame decodes to the built program; the asset frame holds only `nbt/icon.png` (identical to `release/icon.png`) and `nbt/name.txt` (`MEthanol`); the RSA-3072/SHA-256 signature verifies with the owner's public key, which also verifies 0.4.0-beta.1 to 0.4.0-beta.8. Sequence 28 is higher than all of them (20 to 27).
- Permissions and the settings format (`MEW9`, `methanol-settings-v9.bin`) unchanged from 0.4.0-beta.8.

What changed: the fixes from the 0.4.0-beta.8 follow-up review (PR #57), listed in the [changelog](../CHANGELOG.md).

Passed off the car: `make test` (16,000 blend cases); `make test-ui` under Cygwin GCC, with 12 new review tests covering B8-01 to B8-13, each failing on `4247c48` and passing after, plus a check that `--only` with an unknown test name fails (B8-10); `tests/run_preference_store.sh`; the engine check's tests; `tests/test_package_contract.py`; `make check-native`. Not run here: `make check-lifecycle` (needs the SDK's GLES2 host back end).

Needs an on-car check, with the car stopped:

1. It installs as an update over 0.4.0-beta.7 or 0.4.0-beta.8 and keeps the saved settings.
2. After a fill, a higher fuel level that is still settling shows *Level still settling* and no recipe until it settles.
3. The dashboard's refusal label reads **Ethanol refused** in full when NBT Manager refuses engine data (if this can be produced).
4. After restarting the app during a held plan, the plan is paused only until the car's fuel level arrives.
5. The live E% reading and its 2 s refresh are unchanged.

Then the 0.4.0-beta.1 checks above.
