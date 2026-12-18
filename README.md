<div align="center">
  <img src="docs/assets/methanol-banner.svg" alt="MEthanol · Ethanol blend planner · NBT Manager" width="960">
</div>

# MEthanol for NBT Manager

A standalone ethanol blend planner for **BMW NBT Evo (iDrive 6)**, built for **NBT Manager’s App Manager**. It does not use the original Custom-ID6-Apps installer, install other M Apps, or need BMW framework binaries or the legacy QNX 6.5 SDK.

[What it does](#what-it-does) · [Preview](#preview) · [Compatibility](#compatibility) · [Build and test](#build-and-test) · [Credits](#credits)

> [!IMPORTANT]
> **Development only. The complete planner is not released.** The private signed dashboard test has run on one BMW. Its fuel readings and controls remain locked. Planner features and settings below describe the tested off-car implementation, not features enabled on the car. No desktop product is being shipped.

## What it does

The dashboard keeps the original three-panel layout and six presets. **US gallons** are the default; choose **Liters** under **Vehicle and units**. **BMW Orange** (`#FF5500`) is the default accent, matching the [MTools Factory orange swatch](https://github.com/CalgonDD/Custom-ID6-Apps/blob/v2.0.1/source/native/tools/mtools_accent_pages.py#L22). Preview the five accents and restore the default under **Appearance**. The locked ARM module uses NBT Manager’s named **Accent color** setting for the header underline. Rotating through the off-car palette does not apply a color. Neither path changes fuel readings or warning colors. The car-side setting still needs head-unit validation. The gauge and signal colors stay distinct from the customizable accent.

| Feature | Where it stands |
| --- | --- |
| **Blend planner** | Full, partial, and minimum fills; target and tolerance; achievable range; review and lock a plan. |
| **Fuel setup** | Manual ethanol and fuel-level inputs, independent confirmations, three fuel profiles, and three saved targets. |
| **Verify and review** | The desktop preview exercises post-fill verification, fill history, and the sample trend with synthetic data. |
| **iDrive controls** | Turn and press to select presets. **OPTION** opens the two-pane settings menu. **BACK** cancels an edit or returns to the previous view. |

## Preview

<img src="docs/assets/methanol-desktop.png" alt="MEthanol dashboard showing the ethanol gauge, blend target and fuel amounts in US gallons" width="960">

*Actual 1280 × 480 app renders from the NBTFoundry UI toolkit with synthetic desktop inputs. These are not in-car screenshots or fueling instructions.*

<details>
<summary>Fuel Settings menu and all nine settings pages</summary>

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
<summary>What the current locked build shows</summary>

<img src="docs/assets/target-locked.png" alt="Locked dashboard with blank readings; Park and zero speed not verified" width="960">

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

## Before a vehicle release

- Confirm fresh, independent Park and zero-speed readings on the target firmware. Missing, stale or conflicting values must keep editing locked.
- Verify camera and parking-sensor priority, loss of focus, clean close/reopen and reboot behavior.
- Confirm the manager/runner combination and recovery path. A private release uses NBT Manager’s [supported developer-signing route](https://nbtfoundry.github.io/developers.html) and approval on iDrive. Do not use simulated vehicle inputs or disable safety checks.

## Credits

The portable planner comes from the [MEthanol work in Custom-ID6-Apps](https://github.com/anonpug/Custom-ID6-Apps/tree/f4be9163c3256dd62eccd03271a6e696d3642e3e). This standalone port uses the [NBTFoundry SDK](https://github.com/NBTFoundry/sdk). See [third-party notices](NOTICE.md), [licenses](LICENSE), and the [disclaimer](DISCLAIMER.md).
