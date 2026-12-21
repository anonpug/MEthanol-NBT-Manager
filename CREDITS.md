# Credits

MEthanol is a standalone app for NBT Manager: it installs, updates and runs through NBT Manager alone. These projects helped make it, and this page says what each one contributed. Only NBT Manager and its SDK are needed to build or run it.

| Project | What it helped with |
| --- | --- |
| [MEthanol in Custom-ID6-Apps](https://github.com/anonpug/Custom-ID6-Apps/tree/f4be9163c3256dd62eccd03271a6e696d3642e3e), a fork of [CalgonDD's Custom-ID6-Apps](https://github.com/CalgonDD/Custom-ID6-Apps) | The original MEthanol. The blend math and planner state in `src/core/` are copied from it (MIT), and the dashboard layout and the six presets follow its design. The default BMW Orange (`#FF5500`) is the MTools factory-orange swatch. |
| [NBT Manager](https://github.com/NBTFoundry/manager) | The platform MEthanol runs on: install and signed updates, app settings, the car's fuel level (`sensors.fuel`) and the diagnostics channel. Its developer added the read-only `mhd-monitor` diagnostics class in 0.45.0 at our request ([NBTFoundry/manager#15](https://github.com/NBTFoundry/manager/issues/15)); that is how MEthanol reads the tune's ethanol. Packages are made with its `tools/package.py`. |
| [NBTFoundry SDK v0.22.0](https://github.com/NBTFoundry/sdk/tree/c3399906da518ff4d2f926921561b990761aa5e0) and toolchain 1.4.0 | The UI, controller input, offscreen test renderer, native QNX build and diagnostics client. A build input; not copied into this repository. |
| [NBTFoundry template](https://github.com/NBTFoundry/template/tree/e9cb3a7701e6887f7905c04db12d732916026c4f) | The program's entry point and parts of the build recipe (`src/main.cpp`, `Makefile`), MPL-2.0, Copyright (c) 2026 Fabien Poussin. |
| [iDriveDeck](https://github.com/inotbarnacle/iDriveDeck) | Showed that MHD's own monitor request (`2C 88 01`) carries the tune's active ethanol percentage in byte 17 of the answer. MEthanol reads the same value through NBT Manager. No code is copied. |
| [idrive7-apps](https://github.com/cauliflowermossgrape/idrive7-apps) | Pointed to BMW's own "ethanol in fuel" engine reading (`22 550D`), which the engine check probe tried first. This car's tuned engine computer refused it, which led to the MHD request. No code is copied. |
| [BMW-XDFs](https://github.com/dmacpro91/BMW-XDFs) | Confirmed that MHD's flex fuel support for this engine software (`00003076501103`) includes the CAN ethanol sensor, and matched the software version the probe read from the car. No files from it are included. |

MHD is a product of MHD Tuning. MEthanol is not affiliated with or endorsed by MHD Tuning, NBTFoundry, BMW AG or the authors above.

## Licenses and notices

- `src/core/` and its regression tests are MIT. The original project's notice, with its copyright lines, is in [`LICENSES/MIT.txt`](LICENSES/MIT.txt) and must stay with that code.
- Everything else is MPL-2.0 ([`LICENSE`](LICENSE)), including the parts derived from the NBTFoundry template.
- The NBTFoundry SDK, its toolchain and their third-party components are not in this repository. A release package contains a program built with them, so their notices apply to it.
- The dashboard, icon and repository artwork are drawn from shapes and the SDK's UI primitives; no OEM fonts or images are included. The icon is made by `tools/make_icon.py`.
