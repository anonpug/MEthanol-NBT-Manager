# Handover: 0.5.0-beta.1 review fixes, then 0.5.0-beta.2

> **Current release:** 1.0.2, in [NBTFoundry's community catalog](CATALOG.md), which builds and signs it; 1.0.0 was the first there. All are listed as betas. 1.0.3 is merged and waits for review there ([pull request 50](https://github.com/NBTFoundry/community-apps/pull/50)).
>
> **Newer than the rest of this page:** 0.5.0-beta.5 (sequence 41) is the last release signed with the owner's key, built by GitHub from `05ad349`; its [build record](ON-CAR-VALIDATION.md#all-head-units-050-beta5-sequence-41) lists what was checked and what to try in the car before the official release. It fixes fuel planning and screen bugs (PRs #93 and #94) and answers the knob faster (PR #92). 0.5.0-beta.4 is 0.5.0-beta.3 without the 30-second wait before the first recipe. 0.5.0-beta.3 holds the fixes from the review of 0.5.0-beta.2 (B2-01 to B2-09, status in the table below), the mid-fill correction and the optional blend uncertainty. The sections after it describe the earlier round and are kept for the build, test and release steps. The next package needs sequence 42 or higher.

## The review of 0.5.0-beta.2

Tests are named `review_b2_*` in `tests/test_fuel_menu.cpp`. Those for B2-01 to B2-05 and B2-08 fail on `be1402c`.

| Item | What | Status |
| --- | --- | --- |
| B2-01 | One unsteady engine answer made a recipe | **Fixed**: `blend_unproven()`; the accepted blend is saved. Since 0.5.0-beta.4 the first recipe needs only two answers in a row that agree, not 30 s of them (owner's decision: the tank is stable before a fill) |
| B2-02 | With Auto, fuel added without Start fill was planned with the old E% | **Fixed** from 2 L up: `watch_refill()`, then 5 minutes steady. A steady old reading in a parked car can still outlast that, and a level typed by hand isn't watched (README, Plan a fill step 4) |
| B2-03 | MHD was never asked again after the fallback | **Fixed**: `Reader`, every 30 s |
| B2-04 | Readings from two sources verified a fill and estimated a pump | **Fixed**: `Workspace::Origin` is saved with each kept value |
| B2-05 | Unconfirmed defaults of an older build counted as confirmed | **Fixed**: `Setup::Migrated` |
| B2-06 | NBT Evo: the swap's result was ignored, and a failed frame closed the app | **Fixed here**: `src/swap_result.c`, `src/repaint.hpp`; `tests/test_lifecycle.py` refuses frames. The SDK should return the result itself (`VideoEgl::swap`, `Window::show`) |
| B2-07 | The phone page doesn't show that it is old | **Partly**: a recipe carries a line that says when it stops updating. NBT Manager pauses the app and serves its last page, so an age or expiry has to come from there |
| B2-08 | A press could act on a focus not yet shown | **Fixed**: `painted_dash_focus_`, `painted_row_`, `frame_refused()` |
| B2-09 | The community catalog can't list the original NBT package | NBTFoundry's `community-apps`: needs its maintainers |
| O1 | Original NBT: each frame was posted twice | **Fixed** with B2-06 |
| O2 to O5 | Optional improvements | Not done |

The time limits (4 s, 30 s, 5 minutes) and the 2 L step are estimates, not measured on a car.

This document lets another worker continue from the GitHub repository alone. It covers where things stand, what's left, how to build and test, and how a release is made. Read it with the [review](#the-review-being-fixed), [DEVELOPMENT.md](DEVELOPMENT.md), [PACKAGE.md](PACKAGE.md) and the [vehicle validation record](ON-CAR-VALIDATION.md).

## Where things stand

- **Released:** [0.5.0-beta.1](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.5.0-beta.1), sequence 37, tag at `dc621c7`. Two packages: NBT Evo (`qnx6.5-armv7le`) and original NBT (`qnx6.5-x86`). Not yet tested on a car.
- **Work in progress:** branch `fix/050b1-review` (draft [PR #78](https://github.com/anonpug/MEthanol-NBT-Manager/pull/78)), based on `dc621c7`. Every commit on it passes all host tests listed under [Tests](#tests), and at `35b87c9` both car programs (ARM and x86) built and passed `check-native`. Nothing on it is merged, signed or published.
- **Next release:** 0.5.0-beta.2, **sequence 38** (higher than every package so far). The owner asked for the review findings to be confirmed and fixed, then merged, built and published.

## The review being fixed

An external source review of `cbcd8e2` (PR #76) found the items below. "Confirmed" means a test fails on `cbcd8e2` and passes on the branch. Tests for this review are named `review_*` in `tests/test_fuel_menu.cpp`, in `main()` before `defaults_and_pages`.

| Item | What | Status |
| --- | --- | --- |
| Gate 1 | Original NBT: the SDK's CPU present ignores the display's answer, so a refused frame earned READY or a "shown" receipt | **Fixed** (`src/repaint.hpp`; test `review_g1_refused_frame_is_not_shown`) |
| F1 | Cancel after a refill that stays below the held start reused old Manual E | **Fixed and confirmed** (`review_held_refill_invalidates_manual`) |
| F3 | Refill then drawdown during a hold let an earlier History row verify | **Fixed and confirmed** (`review_held_round_trip_ends_previous_check`) |
| F5 | A beta.16 held plan saved without its low let an earlier row verify | **Fixed and confirmed** (`review_beta16_saved_hold_without_low`, a real beta.16 record) |
| Gate 2 | First run assumes 60 L and the default Max blend | **Fixed** with F9: no plan, and nothing saved, until Tank size and Max blend are each entered once (`review_g2_f9_unconfirmed_setup_holds_plans`). A file with settings loads as before, with no prompt |
| Gate 3 | community-apps doesn't accept or forward the x86 inputs | Not this repo: NBTFoundry's `community-apps`. Ship Evo only to the catalog until they accept x86 |
| Gate 4 | Fit test's "last row" wraps back to the first | **Fixed** (`every_page_fits_each_screen` visits every focus position until it wraps, asserting it moves and ends; no cut labels found). F8's messages have their own test (see F8) |
| Gate 5 | README tells everyone to use OPTION; original-NBT steps and Manager version need their own section | **Fixed** (README: separate NBT Evo and original NBT lines; Manager 0.50.3+ for the original NBT) |
| Gate 6 | Catalog packaging uses `@release/package.args`, which lacks `--icon`/`--name`, and `check_package.py` refuses them | **Fixed** (declared in `release/package.args`, required exactly by the checker; test `test_branding_is_declared_exactly`). Paths are from the repository root: when packaging from elsewhere, pass `--icon` with a full path after the `@` file, as later options win |
| F2 | Switching Fuel level to Manual after a rise reused stale Manual E | **Fixed and confirmed** for a rise showing at the switch (`review_f2_manual_level_after_rise`, unchanged level as control). Not covered: a rise that arrives only after the level is already Manual (the watch is paused then) |
| F4 | A provisional low is lost on restart | **Fixed and confirmed**: the saved low includes a lower reading not yet confirmed (Manual ethanol), with no format change (`review_f4_provisional_low_kept_through_restart`, reopening 0.2 L above as control) |
| F6 | A batch of turns plus Select saves a value never shown | **Fixed and confirmed** (each turn clears the editor's "shown" mark; `review_f6_batch_turns_then_select`, with turn-show-press as the control) |
| F7 | A hard engine failure then Busy revives the old Auto E | **Fixed and confirmed** (Busy reuses the last good reading only if the failure count is unchanged; `review_f7_failure_then_busy_drops_old_reading`, with Busy alone as the control) |
| F8 | Some messages are cut at 800×480 and 1280×480 | **Fixed and confirmed**: 13 footer messages were cut (the longest at 76 characters); they are shortened with the instruction first. `review_f8_messages_fit_each_screen` renders every footer message at 800×480, 1280×480 and 1440×540, plus the car-level and engine error states and an adjusted plan on the Tank, Plan and dashboard screens. A new footer message belongs in its list |
| F9 | A corrupt or unreadable save loads defaults and allows plans | **Fixed** with gate 2 (same test, damaged and unreadable cases). The store copies an undecodable `methanol-settings-v13.bin` to `methanol-settings-v13.damaged` before its first save over it (`tests/test_preference_store.cpp`) |
| F10 | Cancel before the first level loses a current save's evidence | **Fixed and confirmed**: Cancel with a level read but not yet settled ends the earlier fill's check; a missing level still takes the existing doubt path (B6-14 unchanged). `review_f10_cancel_before_level_settles`, with a 31 s wait as control |
| F11 | Unlogged refill with the old E still reported plans at once | **Documented** (README, Plan a fill step 4). Not done: an optional hold in Auto after a large unlogged rise until the engine E% moves |
| F12 | An engine reply queued during suspend is stamped fresh | **Fixed** (`src/app_ui.hpp`: a reading is dated from its request, `r.at = tried`). No automated test: the engine thread runs only on the car; the host tests use a fake feed. A threaded test with the SDK `Diag` and a mock channel would cover it |
| Lower | History rounds very small fills to 0.0; CI has no native or screen-fit gate | History: **fixed** (two decimals when an amount would show 0.0; `review_history_small_amounts`). CI gate: **added** (`sdk` job in `.github/workflows/test.yml`: pinned SDK and toolchain, `test-ui`, both `check-native`) |

### Finished (as of 2026-12-21)

Gates 1, 2, 4, 5, 6 and findings F1 to F10 and F12, History small amounts, and the CI gate: fixed, each with a test (F4, F8 and the earlier ones fail on `cbcd8e2` and pass here; the gate 2/F9 test uses the new `setup_pending()` and so doesn't build on `cbcd8e2`, where a fresh store plans at once). F11: documented in the README. At this commit both car programs built and passed `check-native`.

### Still to finish

1. **F11 (optional)**: hold plans in Auto after a large unlogged rise until the engine's E% moves. Not done: it adds a wait the owner hasn't asked for.
2. **Gate 3** is in NBTFoundry's `community-apps` repository, not this one.
3. Release 0.5.0-beta.2 (sequence 38) as below, once the owner says so. Add its changelog entry then (gate 2/F9 adds a one-time confirmation on a first run or a damaged save; several footer messages are reworded).

### Notes for the open items

- **Don't change the saved settings format unless you must.** The current file is `methanol-settings-v16.bin` (record `MEWF`, with the pump blends' confirmed bits). Its decoder rejects unknown flag bits, so a new bit would make the last build with that file drop its settings after a rollback. If a new field is unavoidable, follow the earlier pattern: a new file name, read the old file once, never write it (see [preference-storage.md](preference-storage.md)).
- **Don't change the live E% reader's protocol or its 2 s polling.** F7 and F12 are about how a reply is aged and trusted, not how it is read.
- **Gate 2 / F9:** the owner has previously decided against extra prompts when they weren't needed. A first-run confirmation of Tank size (and Max blend) before plans, shown only on a genuinely fresh or damaged save, is the review's ask; keep existing confirmed settings untouched and keep the settings page simple.
- **F2:** `source_changed()` and the Manual level entry. Tie a Manual blend to the level it was confirmed at.
- **F4:** `saved_low()` and the provisional low (`prov_low_`, `confirm_low`).
- **F6:** `main.cpp`'s input loop: the editor's draft must be presented before Select saves it (there's already a "seen" mechanism for plans: `plan_amounts_seen()`).
- **F7:** `src/app_ui.hpp` feed bookkeeping (around the hard-failure count) and the reader consumer in `fuel_menu.hpp`.
- **F8:** extend `every_page_fits_each_screen` to the late/error/adjusted messages and every focus position (fixes Gate 4 too).
- **F10:** the hold clear and the attribution wait in `fuel_menu.hpp`.
- **F12:** `src/app_ui.hpp`: stamp a reply by its request's start, or drop replies older than the freshness limit after a resume.

## Building

Paths must not contain spaces.

1. NBTFoundry SDK **v0.29.2** (`eacb0088501d7a9792f8f5a72b4c65ac287cda1c`) with all submodules, and toolchain **1.6.0** (`make toolchain` in the SDK).
2. Host tests (Linux, macOS, or Cygwin on Windows):
   ```sh
   make test
   make test-ui NBT_SDK_DIR=/absolute/path/to/sdk
   sh tests/run_preference_store.sh
   (cd probes/ethanol && make test)
   ```
3. Car programs:
   ```sh
   make check-native NBT_SDK_DIR=/absolute/path/to/sdk                 # NBT Evo: build/methanol
   make check-native QNX_CPU=x86 NBT_SDK_DIR=/absolute/path/to/sdk     # original NBT: build-x86/methanol
   ```
   On Windows, one SDK archive step (the LVGL library) can exceed the command-line limit; rerun that `llvm-ar rcs` with a response file, then `make` again ([DEVELOPMENT.md](DEVELOPMENT.md)).

## Tests

A change is ready when all of these pass: `make test` (16,000 blend cases), `make test-ui` (every `RUN(...)` in `tests/test_fuel_menu.cpp`, including the screen-fit check: "Fit check: N labels in M renders" with no cut text), `tests/run_preference_store.sh`, the probe tests, `make test-package`, and `make check-native` for **both** CPUs. Run single fuel-menu tests with `build/test-fuel-menu --only=<name>`. For each finding, show the test fails on `cbcd8e2` and passes on the branch. GitHub CI runs the portable suites and, in its `sdk` job, `test-ui` and both `check-native` targets.

## Releasing 0.5.0-beta.2 (owner's machine)

> **Releases after 0.5.0-beta.4:** step 2 is replaced by GitHub's build of both programs, which the PC checks before signing: [Release from a cloud build](DEVELOPMENT.md#release-from-a-cloud-build). The other steps still apply, with the new version and the next sequence.

Only the owner signs. Their private key never leaves their PC, is never printed, uploaded or copied, and only the owner's go-ahead publishes.

1. Merge the PR once all tests pass (GitHub CI green).
2. Build both programs from `main` in fresh folders and run `check-native` for both.
3. Package with NBT Manager **0.50.3**'s `tools/package.py`: `@release/package.args --version 0.5.0-beta.2 --sequence 38 --compress zstd --icon release/icon.png --name MEthanol --key <owner key> --output MEthanol-0.5.0-beta.2.nbt build/methanol`; for the original NBT add `--platform qnx6.5-x86`, output `MEthanol-0.5.0-beta.2-x86.nbt`, program `build-x86/methanol`.
4. Verify each package independently against the protocol: framing, exact manifest (platform line per package), executable frame decodes to the build, assets are only `nbt/icon.png` and `nbt/name.txt`, the signature verifies with the owner's public key (SHA-256 fingerprint begins `b0f8f484c9eef21d`), sequence 38 above all earlier packages.
5. Add a build record to [ON-CAR-VALIDATION.md](ON-CAR-VALIDATION.md) and the hashes to the changelog in a docs PR; tag `v0.5.0-beta.2` at that merge.
6. Publish a pre-release with only the two `.nbt` files and `SHA256SUMS.txt`, then check the public downloads against the checksums.

## Standing decisions from the owner

- Native app for iDrive 6; no phone or desktop planner. The page in NBT Manager's phone app (owner's request, 2026-12-21) is view only: readings and recipes, no controls. App ID `methanol`; sequences always increase.
- Keep the layout, BMW orange `#FF5500` default, configurable accents, US gallons by default with liters selectable.
- No gear or speed lock. No confirmation on E%. E% is selectable and Manual keeps the last value. No permanent outline on the target button. Custom needs a press before editing. Everything is saved across restarts. Keep the main screen and the settings page simple.
- The long-settle wait is 2 minutes, but 5 for a reading 4 points or more off the blend expected, and never for the old blend after a fill that should have changed it (the owner's in-car readings swing to E55-60 on an E40 fill, 2026-12-21).
- The repository is a standalone app: no mentions of other repositories outside CREDITS.md.
- Official catalog listing (NBTFoundry) comes after the owner says the app is ready; Evo first, x86 opt-in until tested on a real original NBT.
