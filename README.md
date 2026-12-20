<div align="center">
  <img src="docs/assets/methanol-banner.svg" alt="MEthanol · Ethanol blend planner · NBT Manager" width="960">
</div>

# MEthanol for NBT Manager

A standalone ethanol blend planner for **BMW NBT Evo (iDrive 6)**, built for **NBT Manager’s App Manager**. It installs, updates and runs through NBT Manager alone, and needs no BMW framework binaries or legacy QNX 6.5 SDK. With an MHD flex fuel tune, it reads the tune's live ethanol content from the engine.

[Current build](#current-build) · [Status](#status) · [What it does](#what-it-does) · [Preview](#preview) · [Compatibility](#compatibility) · [Engine check](#engine-check) · [Build and test](#build-and-test) · [Credits](#credits)

> [!IMPORTANT]
> **Beta, not road-certified.** Every setting can be changed at any time, so use it while stopped. Ethanol in tank can come from the engine (MHD's flex fuel reading) and the fuel level from the car (iDrive `sensors.fuel`); pump blends are entered by hand. 0.3.0-beta.5 installed on the car and kept its settings; the current build's [on-car checklist](docs/ON-CAR-VALIDATION.md) is still open.

## Current build

**[MEthanol 0.4.0-beta.2](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.4.0-beta.2)**: app `methanol`, sequence 21, for **NBT Manager 0.45.0 or later** (0.46.0 is the latest).
`MEthanol-0.4.0-beta.2.nbt` SHA-256 `db1d4771c442ad5f84c5e817e42721cd22cc2d46aa558da77dab95340d8dbba8`.

- **Update NBT Manager first.** Reading MHD's ethanol needs its `mhd-monitor` permission, new in 0.45.0; older managers refuse the package and ask for an update.
- Send the `.nbt` from the NBT Manager phone app and approve it on iDrive with the car stopped. It installs as an update over earlier MEthanol builds and keeps their settings. Updating from a 0.2.0 build is an update from the older module build to a native program, which the package format allows but hasn't been confirmed on the car yet.
- New in 0.4.0-beta.2: switching pump station after **Fill done** replaces the dashboard's amounts with a recipe for the new pumps, and a Start and Done pressed by mistake no longer drops a blend check that's underway.
- New in 0.4.0-beta.1: your own target buttons (Display), Max blend for your tune (Tank), three pump stations (Pump fuel), a History page of the last 8 fills, a blend check after the drive that compares MHD's settled reading with the plan and can suggest the flex pump's real blend, fill progress in the header while fueling, and a smaller package. Settings from 0.3.0 carry over.
- New in 0.3.0-beta.13: a target picked in the same instant the car's new fuel level arrives waits for that level, so a real fill is still checked.
- New in beta.12: after a Start fill and Fill done with no fuel added, picking another preset or % plans again from the tank as it is, and shows why if the new target can't be reached, instead of *Waiting for fuel*.
- New in beta.11: pressing the target you already have (the same preset, or Custom without turning) keeps the **Last plan**; only a real change drops it.
- New in beta.10: a wait restored after a restart that then ends on its own is saved, so a later launch never checks the same fill again.
- New in beta.9: after **Fill done** the last plan stays on screen until the fuel level changes, and **Start fill** holds it again; a Fill done with no fuel added no longer gets stuck; everything is kept across restarts, including a held plan, the after-fill waits and a hand-entered Fuel in tank (settings record `MEW4`); **Custom** opens Target blend without editing it.
- New in beta.8: after **Fill done** the next plan waits for a new fuel level and, with Auto ethanol, for the engine's new blend; an interrupted fill isn't recorded as the planned blend; presses never act on a level that just arrived; Manual ethanol keeps your last entry; no button stays outlined for the target.
- New in beta.7: a held plan pauses at once when the car reports more fuel than Tank size, showing *Check Tank size* instead of the amounts; after **Fill done** the app waits for a new fuel level from the car before offering another plan; **Start fueling** lands on **Done fueling**; the Display page's save line clears once nothing is left unsaved.
- New in beta.6: fixes from a six-reviewer pass. **Fill done** refuses a car reading above Tank size; tank entries wait while a plan is held; a fuel reading can no longer move the highlighted Plan row onto another action; the first fuel reading is never left off screen; *Saved.* only when the head unit holds the value; the engine help names the right fix.
- New in beta.5: when there is nothing to add, the ADD FUEL panel says why (for example *Tank is full* or *Target out of reach*) and where to fix it, instead of showing dashes.
- New in beta.4: the dashboard footer warns when a change made there couldn't be saved, and *No plan to hold yet.* clears once a plan is ready.
- New in beta.3: the dashboard's E85 button is now a fueling button. **Start fill** holds the plan at the pump and **Fill done** updates the tank afterwards, without opening the settings.
- New in beta.2: **Start fueling: hold plan** keeps the amounts fixed while the tank fills, with **Done fueling** and **Cancel held plan** always available. Ethanol in tank no longer blinks to "--". Saved settings that can't be read are left untouched, and an unsaved change says so. Pressing a value without turning keeps it exactly.
- Permissions are the same since 0.3.0-beta.1: optional engine diagnostics limited to MHD's read-only monitor request, and car data limited to the fuel level (`sensors.fuel`).
- The package is signed with the owner's developer key. To install on your own car, build and sign it with your own key (see [Build and test](#build-and-test)).

| Version | Sequence | What changed |
| --- | --- | --- |
| [0.4.0-beta.2](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.4.0-beta.2) | 21 | Station switch replans; a blend check survives a mistaken Start and Done. |
| [0.4.0-beta.1](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.4.0-beta.1) | 20 | Own target buttons, Max blend, pump stations, History, blend check, fill progress, smaller package. |
| [0.3.0-beta.13](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.3.0-beta.13) | 19 | Replanning waits for an arriving fuel level. |
| [0.3.0-beta.12](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.3.0-beta.12) | 18 | A new target after an accidental Start and Done plans again. |
| [0.3.0-beta.11](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.3.0-beta.11) | 17 | Same target keeps the Last plan. |
| [0.3.0-beta.10](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.3.0-beta.10) | 16 | Saves a restored wait that ends on its own. |
| [0.3.0-beta.9](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.3.0-beta.9) | 15 | Last plan after Fill done; fueling state kept across restarts; Custom opens without editing. |
| [0.3.0-beta.8](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.3.0-beta.8) | 14 | After a fill, waits for new inputs and checks the amount; press timing; Manual E% keeps your last entry. |
| [0.3.0-beta.7](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.3.0-beta.7) | 13 | Held plan pauses on a reading above Tank size; waits for a new fuel level after Fill done. |
| [0.3.0-beta.6](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.3.0-beta.6) | 12 | Fixes from the beta.5 review: Fill done check, held tank entries, steady Plan focus, redraw, save notices, engine help. |
| [0.3.0-beta.5](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.3.0-beta.5) | 11 | The ADD FUEL panel says why there is nothing to add. |
| [0.3.0-beta.4](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.3.0-beta.4) | 10 | Dashboard footer: save warnings shown, stale no-plan message cleared. |
| [0.3.0-beta.3](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.3.0-beta.3) | 9 | Dashboard fueling button (Start fill / Fill done) in place of E85. |
| [0.3.0-beta.2](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.3.0-beta.2) | 8 | Plan held while fueling; fixes from the beta.1 code review. |
| [0.3.0-beta.1](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.3.0-beta.1) | 7 | Ethanol in tank read live from the engine (MHD); native program; app icon. |
| [0.2.0-beta.4](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.2.0-beta.4) | 6 | Park and speed lock code removed from the app and the core planner. Works the same as beta.3. |
| [0.2.0-beta.3](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.2.0-beta.3) | 5 | Settings kept between launches; the dashboard updates by itself when the car's fuel level changes. |
| [0.2.0-beta.2](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.2.0-beta.2) | 4 | Four-page Fuel Settings menu; fuel level read from the car. |
| [0.2.0-beta.1](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.2.0-beta.1) | 3 | Manual fuel planner, editable at any time. |

## Status

| Tested on the car | Tested off the car | Still needed |
| --- | --- | --- |
| 0.2.0-beta.4 installs, gets car data and restores its settings on relaunch. The read-only [engine check](#engine-check) read MHD's ethanol (E10, matching MHD) through NBT Manager 0.45's `mhd-monitor` over the MOST link. | The engine reading's answer format, Auto and Manual switching, live updates, expiry after 6.5 s and every unavailable state; the four Fuel Settings pages on the real rotary dispatch and offscreen renderer; car fuel level; settings kept between launches; the native program's shape; the signed package's format, assets and signature. | The update from beta.4 to this native build, the Tank page showing the same E% as MHD, and everything in the [on-car record](docs/ON-CAR-VALIDATION.md). |

[On-car smoke-test record](docs/ON-CAR-VALIDATION.md)

## What it does

The dashboard keeps the original three-panel layout. Its button row has four target buttons (E30, E40, E50 and E60 unless you change them on the **Display** page), a fueling button and **Custom**; the current target shows in TARGET BLEND, and a button is outlined only while the knob is on it. **Custom** opens the Plan page on **Target blend** without editing it: turning moves between the settings, and a press starts changing the target. At the pump, press **Start fill** to hold the plan, then **Fill done** when the tank is full: it updates the tank and releases the hold, with no need to open the settings. While the plan is held and the car's fuel level rises, the header shows how much has gone in, for example *Added 6.1 of 10.6 gal*. While the plan is held, the target buttons and the Tank page's ethanol and fuel entries wait until you press **Fill done** (or cancel the hold), and the footer says what each press did. If the car reports more fuel than Tank size, the held plan pauses at once: the ADD FUEL panel shows *Check Tank size* instead of the amounts, and **Fill done** waits until the reading is back within Tank size. After **Fill done**, the last plan stays on the dashboard (marked **Last plan**) until the car's fuel level changes, and **Start fill** holds it again, so a Start and Done pressed by mistake, or a fill that never started, loses nothing. An unchanged reading doesn't prove that no fuel went in, so picking another target (or fill type, fill amount, pump blend or pump station) drops the last plan but keeps waiting. If no fuel went in, say so: the fueling button reads **No fuel** while the app waits, and the Plan page has *No fuel added: plan again*. The app then plans from the tank as it is, and the ADD FUEL panel says why if the target can't be reached. Cancelling a last plan held again brings the wait back. If the level drops instead of rising (a drive with no fuel added), the tank is as it was and nothing waits. Otherwise the next plan waits for inputs that reflect the fill. With the car's fuel level, it waits for a level that moved from the one the fill was planned on and then held for 20 seconds, so a reading from a tank still filling, or a gauge still catching up, isn't taken as the fill (a level already reported while fueling counts once it has held; switching to Manual means entering the new level). With Auto ethanol, it waits for the engine's reading to move from the pre-fill blend, which happens once the new fuel reaches the sensor after a short drive; the live E% stays on screen meanwhile. The car's level also checks the fill: if the fuel added doesn't match the plan (an interrupted fill), the planned blend isn't recorded, and the app asks for the ethanol instead. Manual ethanol always starts from the last value you entered; a fill never replaces it. With Manual fuel level, a level the app can only guess (no car reading yet) has to be turned before it counts. When there is nothing to add, the **ADD FUEL** panel says why instead of showing dashes, for example *Tank is full*, *Target out of reach* or *Waiting for ethanol*, and where to fix it, including when NBT Manager hasn't allowed engine data or the tune has no MHD reading. **US gallons** are the default; choose **Liters** on the **Tank** page. **BMW Orange** (`#FF5500`) is the default accent; pick another under **Display** or with NBT Manager's **Accent color** setting. A color picked in the app stays until you pick another or change Manager's setting.

On the car, **OPTION** opens five pages:

| Page | What is on it |
| --- | --- |
| **Plan** | Target blend, fill type (full tank, partial fill, or the minimum to reach the target), fill amount, tolerance. *Use closest reachable blend* when the target is out of reach. *Start fueling: hold plan* at the pump keeps the amounts fixed while the tank fills; *Done fueling: update tank* afterwards, or *Cancel held plan*. These do the same as the dashboard's **Start fill** and **Fill done**. |
| **Tank** | Ethanol in tank, Ethanol source (**Auto (from engine)** or Manual), Fuel level (**Auto (from car)** or Manual), Fuel in tank, Tank size (preset to the US 340i's 60 L / 15.85 gal), Units, and **Max blend (tune)**: the highest E% your tune is set up for (*No limit* by default). Targets above it are refused, and lowering it lowers the target. A plan never ends above it, including one Tolerance would move past it. |
| **Pump fuel** | **Pump station** (1–3: each station keeps its own blends, so switching to a station you use loads its pumps), and the ethanol content posted on the gasoline and flex fuel pumps. After a blend check (below) that points to a different flex fuel blend, a *Use estimate E.. for flex fuel* row applies it to the station that fill used (*Station 1 flex: estimate E..* when you're at another station), and only while that station still has the pump values the fill used. |
| **Display** | Accent color, *Restore BMW Orange*, and **Target button 1–4**: the E% on the dashboard's four target buttons. |
| **History** | The last 8 fills, newest first: the target and the planned flex fuel and gasoline, and the engine's reading once a drive checked it (*Checking* until then; *Not checked* with Manual ethanol). A fill that didn't match the plan shows what the car measured going in instead, for example *Added 1.3 gal*. |

Values are used as soon as they are saved; there are no separate confirmation steps. Turn to change a value (quick turns move faster), press to save, BACK to cancel.

**Ethanol from the engine.** With an MHD flex fuel tune and engine diagnostics allowed in NBT Manager, **Ethanol in tank** shows the tune's active ethanol content and updates every 2 seconds while the app is open. The app sends only MHD's read-only monitor request (`2C 88 01`) to the engine computer, through NBT Manager's `mhd-monitor` permission; NBT Manager reaches the engine over the gateway or the MOST link, so it works with or without an adapter in the OBD port. If there is no reading, the Tank page says why (no permission, an older NBT Manager, no MHD tune, no answer with the ignition off), and the value is dropped if no new reading arrives for 6.5 seconds. Set **Ethanol source** to **Manual** to type it yourself; the manual value is kept separately. After **Done fueling: update tank** with the source on Auto, the planned blend becomes the Manual value, and the Tank page and dashboard keep showing the engine's reading.

**Blend check after a drive.** With Auto ethanol and a fill that matched the plan, the app watches MHD's reading once the new fuel reaches the sensor. When fresh readings, no more than 5 seconds apart, have held within 1 point for 2 minutes, that reading is recorded in **History** and shown once on the dashboard footer, for example *Blend check: planned E40, engine E40*. If the flex fuel at the pump must have been a different blend (the reading is 2 or more points off, the fill was at least 4 L of flex fuel, and it works out 3 or more points from the Pump fuel value), the footer says *Engine E37, planned E40: see Pump fuel*, and the Pump fuel page offers that blend as an estimate from the engine's E%. A reading no flex pump blend could explain (it works out above E100, or not above the gasoline pump) offers nothing. Nothing changes unless you press it.

**Settings kept between launches.** Everything on the five pages, the ethanol source and the manual **Ethanol in tank** is saved when you change it and restored the next time the app opens. Settings from 0.2.0 betas carry over: the ethanol source starts on Auto, and the ethanol you entered becomes the Manual value. A hand-entered **Fuel in tank** (Manual fuel level) is kept too, and so is where a fill stands: a held plan, the last plan after **Fill done**, and the waits for a new level and a new blend. If iDrive turns off while you're fueling, the app comes back exactly where it was. The car's own readings (its fuel level and the engine's E%) are read again. The file is `methanol-preferences.bin` in the app's own NBT Manager data folder; it is written only on a launch from the menu, never during an update's health check, and only when a value actually changes. The **Display** page says whether saving works on your head unit, and a change that couldn't be saved says so where you made it. A failed write is tried again with the next change, not on every knob click. If the saved file can't be read at launch (rather than missing), the app leaves it untouched for that launch. **Going back to an older build:** an older build can't read a newer settings file, and the first setting you change there replaces it, losing what that build doesn't know (target buttons, stations, History and the fill being checked). After rolling back, don't change settings on the older build if you plan to return. See [preference storage](docs/preference-storage.md).

**Automatic fuel level.** With car data allowed in NBT Manager, the app reads iDrive's `sensors.fuel` value (`tanklevel`, liters). iDrive only sends it when the level changes, so the app keeps the last value it received while it runs. The dashboard and the open page update by themselves when it changes, for example while fueling. If the value is missing, unreadable or larger than Tank size, the Tank page says so; set Fuel level to Manual to type it from the gauge.

## Preview

<img src="docs/assets/vehicle/dashboard-engine.png" alt="MEthanol dashboard with E10 from the engine, fuel level from the car, and the amounts of flex fuel and gasoline to add for E40" width="960">

<img src="docs/assets/vehicle/dashboard-fueling.png" alt="MEthanol dashboard while fueling: the plan is held and the fueling button reads Fill done" width="960">

<img src="docs/assets/vehicle/dashboard-fill-progress.png" alt="MEthanol dashboard while fueling, with the header showing Added 2.6 of 10.6 gal" width="960">

<img src="docs/assets/vehicle/dashboard-blend-check.png" alt="MEthanol dashboard after a drive: the footer says the engine reads E37 against a planned E40 and points to Pump fuel" width="960">

<img src="docs/assets/vehicle/dashboard-out-of-reach.png" alt="MEthanol dashboard with E90 selected: the ADD FUEL panel says Target out of reach and points to the closest blend on the Plan page" width="960">

<details>
<summary>The car's five Fuel Settings pages</summary>

<img src="docs/assets/vehicle/plan-ready.png" alt="Plan page" width="960">
<img src="docs/assets/vehicle/tank-engine.png" alt="Tank page with Ethanol in tank from the engine and the fuel level from the car" width="960">
<img src="docs/assets/vehicle/tank-engine-no-mhd.png" alt="Tank page saying the engine has no MHD ethanol reading" width="960">
<img src="docs/assets/vehicle/tank-manual.png" alt="Tank page with manual ethanol and fuel level, as in builds without engine data" width="960">
<img src="docs/assets/vehicle/pump-fuel.png" alt="Pump fuel page" width="960">
<img src="docs/assets/vehicle/display.png" alt="Display page with Blue selected and settings kept between launches" width="960">
<img src="docs/assets/vehicle/history.png" alt="History page with one fill to E40 that the engine read as E37" width="960">

</details>

*1280 × 480 offscreen renders of the vehicle settings from `tests/test_fuel_menu.cpp` with invented inputs: not in-car screenshots or fueling instructions. The renders below are the desktop development harness, which keeps the older nine-page menu.*

<img src="docs/assets/methanol-desktop.png" alt="MEthanol desktop harness dashboard" width="960">

<details>
<summary>Desktop harness: the older nine settings pages</summary>

**Fuel settings**

<img src="docs/assets/settings/01-fuel-settings.png" alt="MEthanol Fuel settings settings" width="960">

**Plan**

<img src="docs/assets/settings/02-plan.png" alt="MEthanol Plan settings" width="960">

**Sources and confirmation**

<img src="docs/assets/settings/03-sources-confirmation.png" alt="MEthanol Sources and confirmation settings" width="960">

**Fuel profiles**

<img src="docs/assets/settings/04-fuel-profiles.png" alt="MEthanol Fuel profiles settings" width="960">

**Vehicle and units**

<img src="docs/assets/settings/05-vehicle-units.png" alt="MEthanol Vehicle and units settings" width="960">

**Saved targets**

<img src="docs/assets/settings/06-saved-targets.png" alt="MEthanol Saved targets settings" width="960">

**Verify fill**

<img src="docs/assets/settings/07-verify-fill.png" alt="MEthanol Verify fill settings" width="960">

**Refueling history**

<img src="docs/assets/settings/08-refueling-history.png" alt="MEthanol Refueling history settings" width="960">

**Live data**

<img src="docs/assets/settings/09-live-data.png" alt="MEthanol Live data settings" width="960">

**Appearance**

<img src="docs/assets/settings/10-appearance.png" alt="MEthanol Appearance settings" width="960">

</details>

**Saved verification example (synthetic inputs)**

<img src="docs/assets/settings/13-verify-complete.png" alt="MEthanol Verify fill example showing predicted blend, saved measured blend, and difference" width="960">

## Tank capacity

On the car, **Tank size** on the **Tank** page starts at the factory specification for the **U.S. 2017 BMW 340i xDrive Sedan** (60 L / 15.85 gal); change it there if yours differs. The desktop harness's **Vehicle and units** page also has an automatic estimate, which needs several fresh, compatible fuel observations and a separate confirmation; it is not in the car build and has not been verified on a head unit. See [what capacity detection needs](docs/CAPACITY.md).

<details>
<summary>Alternate accent example (off-car)</summary>

<img src="docs/assets/settings/14-appearance-blue.png" alt="MEthanol color swatches with Blue selected, keeping the rotary focus visible" width="960">

<img src="docs/assets/15-dashboard-blue.png" alt="MEthanol preview dashboard with the Blue accent" width="960">

</details>

## Performance and release readiness

See [what changed and how it was tested](docs/OPTIMIZATION.md).

## Compatibility

| Target | Status |
| --- | --- |
| Linux desktop | Planner tests and SDK-rendered dashboard and settings checks passed. The graphical preview requires X11, EGL and GLES development libraries. |
| NBT Manager native program | Built with the pinned SDK and toolchain 1.3.0 as an ARM QNX 6.5 executable that links only the car's own libraries. This verifies the program's format, not vehicle behavior. |
| BMW NBT Evo ID6, `NBTevo_P18362I` | The owner's 2017 340i xDrive, MHD flex fuel tune. 0.2.0-beta.4 runs on it, and the engine check read MHD's ethanol there. 0.3.0-beta.1 has not been confirmed on the car yet. |
| NBT Manager 0.45.0 or later | Needed for the `mhd-monitor` permission (bridge 1.24). Packaged with the 0.46.0 `tools/package.py`; its diagnostics message format is the same as 0.44's, so the pinned SDK still fits. |

MEthanol is intended to open in **NBT Manager’s App Manager**, not as an app under **My Vehicle**. Building this source alone does not create a signed package. See the [vehicle smoke-test record](docs/ON-CAR-VALIDATION.md).

## Engine check

[`probes/ethanol`](probes/ethanol/README.md) is a separate read-only app, `meethprobe`, used to find and confirm the engine's ethanol reading on this car. It isn't part of MEthanol's package. Pressing the knob makes it send a fixed list of reads to the engine computer and show the answers on six lines, with every answer in full in NBT Manager's log:

- the OBD support lists and the OBD ethanol value (`01 52`), which this car refuses
- BMW's alcohol value (`22 550D`), also refused
- MHD's monitor block (`2C 88 01`), which gave E10, matching MHD
- the identification reads that found the engine software, `00003076501103`

It can't write, clear fault codes or run tests. Use it again if a tune or software update changes what the engine answers. It is built and signed the same way as MEthanol, with its own `package.args`; it needs NBT Manager 0.45.0 or later.

## Package and permissions

See [package and permissions](docs/PACKAGE.md) for what the package asks NBT Manager for, why it is a native program, and what still needs the vehicle.

## Build and test

| Command | What it does |
| --- | --- |
| `make test` | Blend math, planner state, settings record and package declaration tests. Needs only Make, GCC, G++ and Python 3: no SDK or car. |
| `tests/run_preference_store.sh` | The settings file store, with simulated write, sync and rename failures. |
| `make test-ui NBT_SDK_DIR=…` | Offscreen tests of the dashboard, the desktop preview and the car's Fuel Settings pages, including the engine ethanol reading. |
| `make check-native NBT_SDK_DIR=…` | Builds the car program, `build/methanol`, and checks its format and the package declaration. |
| `make module NBT_SDK_DIR=…` | The older SDK module, used up to 0.2.0-beta.4. Kept as a fallback until 0.3.0 is confirmed on the car; don't package it with `release/package.args`. |
| `make host NBT_SDK_DIR=…` | The desktop preview, on Linux with X11, EGL and GLES. |
| `make clean` | Removes the build folder. |

`NBT_SDK_DIR` is the pinned SDK (`0ea6d572`) with toolchain 1.3.0. The [developer guide](docs/DEVELOPMENT.md) has the details; the [review fixes](docs/REVIEW-FIXES.md) record an earlier code review.

To make an installable package, build the native program with the pinned SDK (`0ea6d572`, toolchain 1.3.0), check it, then sign it with NBT Manager 0.45.0 or later's `tools/package.py` and your own developer key. The icon needs zstd compression, the default, so install the `zstd` program. Use a sequence higher than the build already on the car:

```sh
make check-native NBT_SDK_DIR=/path/to/sdk
python3 /path/to/manager/tools/package.py @release/package.args \
  --version 0.3.0-beta.1 --sequence 7 --icon release/icon.png --name MEthanol \
  --key /path/to/your/private.pem --output MEthanol-0.3.0-beta.1.nbt build/methanol
```

The [parity and release checklist](docs/PARITY.md) separates the preview from vehicle features that still need validation.

## Before installing in a car

Update NBT Manager to 0.45.0 or later. Check camera and parking-sensor priority, focus loss, clean close/reopen and reboot behavior on the car. Private packages use NBT Manager’s [developer-signing route](https://nbtfoundry.github.io/developers.html) and separate approval on iDrive. Neither test fixtures nor simulated readings are part of a signed vehicle build.

## Credits

See [credits](CREDITS.md) for the projects that helped make MEthanol and what each one contributed, and the [licenses](LICENSE) and [disclaimer](DISCLAIMER.md).
