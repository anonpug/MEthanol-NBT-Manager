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
| Dashboard smoke build, tap BACK to App Manager, read-only gear and speed delivery to a separate probe. | Simplified four-page fuel settings on the real rotary dispatch and offscreen renderer; car fuel level with change-only delivery, Manager re-subscription, unreadable and over-capacity values; signed-package format checks. | Install over the previous build, `sensors.fuel` delivery and its units on this car, and everything listed in the [on-car record](docs/ON-CAR-VALIDATION.md). |

[On-car smoke-test record](docs/ON-CAR-VALIDATION.md) · [Park-only rules](docs/PARK-ONLY.md) · [Native Park event bench](docs/PARK-EVENTS.md)

## What it does

The dashboard keeps the original three-panel layout and six presets. **US gallons** are the default; choose **Liters** on the **Tank** page. **BMW Orange** (`#FF5500`) is the default accent, matching the [MTools Factory orange swatch](https://github.com/CalgonDD/Custom-ID6-Apps/blob/v2.0.1/source/native/tools/mtools_accent_pages.py#L22); pick another under **Display** or with NBT Manager's **Accent color** setting.

On the car, **OPTION** opens four pages:

| Page | What is on it |
| --- | --- |
| **Plan** | Target blend, fill type (full tank, partial fill, or the minimum to reach the target), fill amount, tolerance. *Use closest reachable blend* when the target is out of reach; *Done fueling: update tank* afterwards. |
| **Tank** | Ethanol in tank, Fuel level (**Auto (from car)** or Manual), Fuel in tank, Tank size (preset to the US 340i's 60 L / 15.85 gal), Units. |
| **Pump fuel** | The ethanol content posted on the gasoline and flex fuel pumps. |
| **Display** | Accent color and *Restore BMW Orange*. |

Values are used as soon as they are saved; there are no separate confirmation steps. Turn to change a value (quick turns move faster), press to save, BACK to cancel. Settings are not yet saved between launches.

**Automatic fuel level.** With car data allowed in NBT Manager, the app reads iDrive's `sensors.fuel` value (`tanklevel`, liters). iDrive only sends it when the level changes, so the app keeps the last value it received while it runs. If the value is missing, unreadable or larger than Tank size, the Tank page says so; set Fuel level to Manual to type it from the gauge.

## Preview

<img src="docs/assets/vehicle/dashboard-ready.png" alt="MEthanol dashboard with E20 in the tank, fuel level from the car, and the amounts of flex fuel and gasoline to add for E40" width="960">

<details>
<summary>The car's four Fuel Settings pages</summary>

<img src="docs/assets/vehicle/plan-ready.png" alt="Plan page" width="960">
<img src="docs/assets/vehicle/tank-auto.png" alt="Tank page with the fuel level from the car" width="960">
<img src="docs/assets/vehicle/tank-manual.png" alt="Tank page with a manual fuel level" width="960">
<img src="docs/assets/vehicle/pump-fuel.png" alt="Pump fuel page" width="960">
<img src="docs/assets/vehicle/display.png" alt="Display page" width="960">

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

Under **Vehicle and units**, you can enter a capacity manually or explicitly select the factory specification for the **U.S. 2017 BMW 340i xDrive Sedan**. Automatic estimates require multiple independently fresh, compatible fuel observations and a separate confirmation. This has not been verified on a head unit. See [what capacity detection needs](docs/CAPACITY.md).

<details>
<summary>Alternate accent example (off-car)</summary>

<img src="docs/assets/settings/14-appearance-blue.png" alt="MEthanol color swatches with Blue selected, keeping the rotary focus visible" width="960">

<img src="docs/assets/15-dashboard-blue.png" alt="MEthanol preview dashboard with the Blue accent" width="960">

</details>

## Performance and release readiness

See [what changed and how it was tested](docs/OPTIMIZATION.md). Faster rendering, a smaller module and an appearance setting do not unlock the car planner.

## Compatibility

| Target | Status |
| --- | --- |
| Linux desktop | Planner tests and SDK-rendered dashboard and settings checks passed. The graphical preview requires X11, EGL and GLES development libraries. |
| NBT Manager ARM module | Built with the pinned SDK and passed the NBTFoundry ABI 1.1 checker. This verifies the module format, not vehicle behavior. |
| BMW NBT Evo ID6, `NBTevo_P18362I` | The owner verified the locked dashboard and BACK tap on NBT Manager 0.42.0. The interactive planner is not enabled. |

MEthanol is intended to open in **NBT Manager’s App Manager**, not as an app under **My Vehicle**. Building this source alone does not create a signed package. See the [vehicle smoke-test record](docs/ON-CAR-VALIDATION.md) and [manual planner integration checks](docs/MANUAL-PLANNER.md).

## NBTFoundry template

MEthanol follows the official template’s module and Manager lifecycle. See the [template compatibility and preflight guide](docs/NBT-TEMPLATE.md) for the checks we can run off-car and what still needs the vehicle.

## Build and test

Run `make test` with Make, GCC, G++ and Python 3 to test the planner without an SDK or a vehicle. See the [review fixes](docs/REVIEW-FIXES.md) for what changed and what still blocks installation. The [developer guide](docs/DEVELOPMENT.md) covers the pinned SDK, ARM build, and off-car checks. The [parity and release checklist](docs/PARITY.md) separates the preview from vehicle features that still need validation.

## Before enabling the planner in a vehicle build

- Verify a trusted baseline of actual Park engagement and loss-aware updates on the head unit. Leaving Park, missing or conflicting evidence, or a lost feed must lock editing; a cached P never qualifies.
- Verify camera and parking-sensor priority, focus loss, clean close/reopen and reboot behavior. A new session must not accept queued inputs, old confirmations or an interrupted fuel plan.
- Confirm the [native event prototype](docs/PARK-EVENTS.md) against the real interface. The 4,410 host-only assertions exercise simulated transitions and loss, not proof of stock Manager's gear interface.
- Any private package uses NBT Manager’s [developer-signing route](https://nbtfoundry.github.io/developers.html) and separate approval on iDrive. Neither test fixtures nor simulated readings are part of a signed vehicle build.

## Credits

The portable planner comes from the [MEthanol work in Custom-ID6-Apps](https://github.com/anonpug/Custom-ID6-Apps/tree/f4be9163c3256dd62eccd03271a6e696d3642e3e). This standalone port uses the [NBTFoundry SDK](https://github.com/NBTFoundry/sdk). See [third-party notices](NOTICE.md), [licenses](LICENSE), and the [disclaimer](DISCLAIMER.md).
