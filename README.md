<div align="center">
  <img src="docs/assets/methanol-banner.svg" alt="MEthanol · Ethanol blend planner · NBT Manager" width="960">
</div>

# MEthanol for NBT Manager

A standalone ethanol blend planner for **BMW NBT Evo (iDrive 6)**, built for **NBT Manager’s App Manager**. It does not use the original Custom-ID6-Apps installer, install other M Apps, or need BMW framework binaries or the legacy QNX 6.5 SDK.

[Status](#status) · [What it does](#what-it-does) · [Preview](#preview) · [Compatibility](#compatibility) · [Build and test](#build-and-test) · [Credits](#credits)

> [!IMPORTANT]
> **Beta, not road-certified.** The owner's vehicle builds have no gear or Park gate: every setting can be changed at any time, so use it while stopped. The fuel level can come from the car (iDrive `sensors.fuel`); ethanol content and pump blends are always entered by hand. Install and on-car behavior of the current build still need a parked check.

## Status

| Tested on the car | Tested off the car | Still needed |
| --- | --- | --- |
| Dashboard smoke build, tap BACK to App Manager, read-only gear and speed delivery to a separate probe. | Simplified four-page fuel settings on the real rotary dispatch and offscreen renderer; car fuel level with change-only delivery, Manager re-subscription, unreadable and over-capacity values; settings kept between launches, including failed and unconfirmed writes; signed-package format checks. | Install over the previous build, `sensors.fuel` delivery and its units on this car, settings surviving an app restart, and everything listed in the [on-car record](docs/ON-CAR-VALIDATION.md). |

[On-car smoke-test record](docs/ON-CAR-VALIDATION.md) · [Park-only rules](docs/PARK-ONLY.md) · [Native Park event bench](docs/PARK-EVENTS.md)

## What it does

The dashboard keeps the original three-panel layout and six presets. **US gallons** are the default; choose **Liters** on the **Tank** page. **BMW Orange** (`#FF5500`) is the default accent, matching the [MTools Factory orange swatch](https://github.com/CalgonDD/Custom-ID6-Apps/blob/v2.0.1/source/native/tools/mtools_accent_pages.py#L22); pick another under **Display** or with NBT Manager's **Accent color** setting. A color picked in the app stays until you pick another or change Manager's setting.

On the car, **OPTION** opens four pages:

| Page | What is on it |
| --- | --- |
| **Plan** | Target blend, fill type (full tank, partial fill, or the minimum to reach the target), fill amount, tolerance. *Use closest reachable blend* when the target is out of reach; *Done fueling: update tank* afterwards. |
| **Tank** | Ethanol in tank, Fuel level (**Auto (from car)** or Manual), Fuel in tank, Tank size (preset to the US 340i's 60 L / 15.85 gal), Units. |
| **Pump fuel** | The ethanol content posted on the gasoline and flex fuel pumps. |
| **Display** | Accent color and *Restore BMW Orange*. |

Values are used as soon as they are saved; there are no separate confirmation steps. Turn to change a value (quick turns move faster), press to save, BACK to cancel.

**Settings kept between launches.** Everything on the four pages and the entered **Ethanol in tank** is saved when you change it and restored the next time the app opens. **Fuel in tank** is not kept, because it changes as you drive: the car's value is read again, or enter it again in Manual. The file is `methanol-preferences.bin` in the app's own NBT Manager data folder; it is written only on a launch from the menu, never during an update's health check, and only when a value actually changes. The **Display** page says whether saving works on your head unit. See [preference storage](docs/preference-storage.md).

**Automatic fuel level.** With car data allowed in NBT Manager, the app reads iDrive's `sensors.fuel` value (`tanklevel`, liters). iDrive only sends it when the level changes, so the app keeps the last value it received while it runs. The dashboard and the open page update by themselves when it changes, for example while fueling. If the value is missing, unreadable or larger than Tank size, the Tank page says so; set Fuel level to Manual to type it from the gauge.

## Preview

<img src="docs/assets/vehicle/dashboard-ready.png" alt="MEthanol dashboard with E20 in the tank, fuel level from the car, and the amounts of flex fuel and gasoline to add for E40" width="960">

<details>
<summary>The car's four Fuel Settings pages</summary>

<img src="docs/assets/vehicle/plan-ready.png" alt="Plan page" width="960">
<img src="docs/assets/vehicle/tank-auto.png" alt="Tank page with the fuel level from the car" width="960">
<img src="docs/assets/vehicle/tank-manual.png" alt="Tank page with a manual fuel level" width="960">
<img src="docs/assets/vehicle/pump-fuel.png" alt="Pump fuel page" width="960">
<img src="docs/assets/vehicle/display.png" alt="Display page with Blue selected and settings kept between launches" width="960">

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

<details>
<summary>Locked dashboard development preview</summary>

<img src="docs/assets/target-locked.png" alt="Locked dashboard with blank readings; Verified Park required" width="960">

*Off-car render of the locked layout, without simulated vehicle data.*

</details>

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
| NBT Manager ARM module | Built with the pinned SDK and passed the NBTFoundry ABI 1.1 checker. This verifies the module format, not vehicle behavior. |
| BMW NBT Evo ID6, `NBTevo_P18362I` | The owner verified the locked dashboard and BACK tap (0.1.0-smoke.2) on NBT Manager 0.42.0. The 0.2.0 betas, with the planner editable, have not been confirmed on the car yet. |
| NBT Manager 0.42.0 to 0.44.0 | Packages are made with Manager's `tools/package.py`, which is identical in 0.42.0 and 0.44.0, as are the car-data plugin and the app data folder. 0.44.0 needs no app changes; it only adds an optional `NBT_MOTION=off` hint, which this app does not need because it has no animations. |

MEthanol is intended to open in **NBT Manager’s App Manager**, not as an app under **My Vehicle**. Building this source alone does not create a signed package. See the [vehicle smoke-test record](docs/ON-CAR-VALIDATION.md) and [manual planner integration checks](docs/MANUAL-PLANNER.md).

## NBTFoundry template

MEthanol follows the official template’s module and Manager lifecycle. See the [template compatibility and preflight guide](docs/NBT-TEMPLATE.md) for the checks we can run off-car and what still needs the vehicle.

## Build and test

Run `make test` with Make, GCC, G++ and Python 3 to test the planner without an SDK or a vehicle. See the [review fixes](docs/REVIEW-FIXES.md) for what changed and what still blocks installation. The [developer guide](docs/DEVELOPMENT.md) covers the pinned SDK, ARM build, and off-car checks. The [parity and release checklist](docs/PARITY.md) separates the preview from vehicle features that still need validation.

## Park gate

The owner's vehicle builds since 0.2.0-beta.1 have **no gear or Park gate**, by the owner's choice, for a car that is not road-legal. The earlier Park-only work stays in the repository for any build meant for other cars:

- Verify a trusted baseline of actual Park engagement and loss-aware updates on the head unit. Leaving Park, missing or conflicting evidence, or a lost feed must lock editing; a cached P never qualifies.
- Confirm the [native event prototype](docs/PARK-EVENTS.md) against the real interface. The 4,410 host-only assertions exercise simulated transitions and loss, not proof of stock Manager's gear interface.

Either way, check camera and parking-sensor priority, focus loss, clean close/reopen and reboot behavior on the car. Private packages use NBT Manager’s [developer-signing route](https://nbtfoundry.github.io/developers.html) and separate approval on iDrive. Neither test fixtures nor simulated readings are part of a signed vehicle build.

## Credits

The portable planner comes from the [MEthanol work in Custom-ID6-Apps](https://github.com/anonpug/Custom-ID6-Apps/tree/f4be9163c3256dd62eccd03271a6e696d3642e3e). This standalone port uses the [NBTFoundry SDK](https://github.com/NBTFoundry/sdk). See [third-party notices](NOTICE.md), [licenses](LICENSE), and the [disclaimer](DISCLAIMER.md).
