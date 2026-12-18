<div align="center">
  <img src="docs/assets/methanol-banner.svg" alt="MEthanol · Ethanol blend planner · NBT Manager" width="960">
</div>

# MEthanol for NBT Manager

A standalone ethanol blend planner for **BMW NBT Evo (iDrive 6)**, built for **NBT Manager’s App Manager**. It does not use the original Custom-ID6-Apps installer, install other M Apps, or need BMW framework binaries or the legacy QNX 6.5 SDK.

[What it does](#what-it-does) · [Preview](#preview) · [Compatibility](#compatibility) · [Build and test](#build-and-test) · [Credits](#credits)

> [!IMPORTANT]
> **Development only. No car installer is available.** The ARM build shows the styled dashboard with blank readings and locked controls and runs a synthetic math check. The editable preview runs on desktop only.

## What it does

| Feature | Where it stands |
| --- | --- |
| **Manual blend planning** | The planner calculates how much of two fuels to add from the entered tank volume, ethanol percentages and target. It does not read an ethanol sensor. |
| **iDrive-style rotary controls** | The desktop preview keeps the dashboard on one screen. Open settings with OPTION to select a field, adjust a value, and confirm or cancel with the controller-style controls. |
| **Input checks** | The planner flags invalid values, mixes that cannot reach the target, and plans that exceed available tank space. |

## Preview

<img src="docs/assets/methanol-desktop.png" alt="MEthanol desktop render showing Current Ethanol, Target Blend, Add Fuel, and six preset buttons" width="960">

*The app’s dashboard rendered at 1280 × 480 with the NBTFoundry UI toolkit and synthetic desktop inputs. This is not an in-car screenshot.*

<details>
<summary>Original design reference</summary>

<img src="docs/assets/planner-preview.svg" alt="Illustration of the original MEthanol dashboard with current ethanol, target blend, fuel amounts and presets" width="960">

*Original design reference: graphite panels, a cyan ethanol gauge, and a single E30–E85/Custom preset row. The dashboard is designed to fit on one screen, with advanced settings behind the OPTION button. This is an illustration with sample values, not a screenshot or fueling guidance.*

</details>

## Compatibility

| Target | Status |
| --- | --- |
| Linux desktop | Planner tests passed. The graphical preview requires X11, EGL and GLES development libraries. |
| NBT Manager ARM module | Built with the pinned SDK and passed the NBTFoundry ABI 1.1 checker. This verifies the module format, not vehicle behavior. |
| BMW NBT Evo ID6, `NBTevo_P18362I` | Development target; no in-car test yet. Running alongside M Apps has not been verified. |

MEthanol is intended to open in **NBT Manager’s App Manager**, not as an app under **My Vehicle**. No vehicle install should be attempted from this source build.

## Build and test

Run `make test` with Make, GCC and G++ to test the planner without an SDK or a vehicle. See the [developer guide](docs/DEVELOPMENT.md) for the pinned SDK, ARM build, and desktop controls.

## Before a vehicle release

- Confirm fresh, independent Park and zero-speed readings on the target firmware. Missing, stale or conflicting values must keep editing locked.
- Verify camera and parking-sensor priority, loss of focus, clean close/reopen and reboot behavior.
- Confirm the manager/runner combination, installation path and recovery plan before packaging. Do not use simulated vehicle inputs or disable safety checks.

## Credits

The portable planner comes from the [MEthanol work in Custom-ID6-Apps](https://github.com/anonpug/Custom-ID6-Apps/tree/f4be9163c3256dd62eccd03271a6e696d3642e3e). This standalone port uses the [NBTFoundry SDK](https://github.com/NBTFoundry/sdk). See [third-party notices](NOTICE.md), [licenses](LICENSE), and the [disclaimer](DISCLAIMER.md).
