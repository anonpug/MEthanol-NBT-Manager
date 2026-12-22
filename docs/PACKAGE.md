# MEthanol package and permissions

Since 0.3.0 the vehicle build is a native QNX 6.5 program that NBT Manager starts itself. Earlier builds were SDK modules run by NBT Manager's `nbt-runner`. The change is needed because only a native program gets NBT Manager's diagnostics channel, which carries the engine's ethanol reading. The program is built with the same pinned SDK and toolchain and links only the car's own libraries (`libscreen`, `libEGL`, `libGLESv2`, `libsocket`, `libm`, `libc`).

| Item | MEthanol |
| --- | --- |
| Application identity | `methanol`; keep it stable across updates, each with a higher sequence |
| Target | `nbt_6.5_armv7`; platform `qnx6.5-armv7le` (NBT Evo) or `qnx6.5-x86` (original NBT); pinned SDK `c3399906` (v0.22.0) and toolchain 1.4.0 |
| Payload | A native QNX program (`make native`), with no NBT module note, so no `runner` |
| Bridge | 1.24, for the `mhd-monitor` diagnostics class: NBT Manager 0.45.0 or later |
| Required | `show`, `controller` |
| Optional | `status`, `live-settings`, `car-data` limited to `sensors.fuel`, `diag` limited to engine `12` with classes `read` and `mhd-monitor`, `companion` (the read-only phone page) |
| Settings | Accent color (default orange), Debug log |
| Icon and name | `release/icon.png` (drawn by `tools/make_icon.py`) and `MEthanol`, in the signed assets; these need `--compress zstd` |

`mhd-monitor` lets the app ask the engine computer for MHD's read-only monitor block, `2C 88 01`. `read` is for engines without MHD: the app then asks for BMW's own ethanol value (`22 550D`) and, if the engine lists it (`01 40`), the OBD one (`01 52`). NBT Manager's `read` class allows other data reads too; the app sends only these four requests. The engine's own value is only shown; no recipe is made from it. It can't write, clear fault codes, run tests or change sessions. Without the diagnostics or car-data permission, the Tank page says so and Manual entry still works.

`companion` ("phone screen" in NBT Manager's install review) gives the app one page in the NBT Manager phone app. `FuelMenu::phone_page()` writes it from the same state and rules as the dashboard, once a second. It has only titles, text and progress bars, so the phone has nothing to tap and can't change a plan; the app never reads phone events. Without the permission nothing else changes.

`release/package.args` describes the native program. `make module` still builds the older SDK module for size comparisons, but don't package the module with this file: a module needs the `runner` permission.

## Off-car checks

```sh
make test
make test-ui NBT_SDK_DIR=/absolute/path/to/sdk
make check-native NBT_SDK_DIR=/absolute/path/to/sdk
```

`check-native` builds `build/methanol` and checks that it's an ARM QNX executable without the module note, plus the repository's declaration preflight. With `QNX_CPU=x86` it builds `build-x86/methanol` for the original NBT and checks that it's an Intel 386 QNX executable that imports only `libc`, `libm` and `libsocket` and carries a `DT_HASH` table. Package that one with `--platform qnx6.5-x86` and name it `MEthanol-<version>-x86.nbt`. It doesn't sign anything or connect to a car.

NBT Manager's car data gives the latest value it holds and a sequence number, not when it was measured. The app treats the fuel level as the latest value Manager has, and an engine ethanol reading as current for 6.5 seconds.

## What to verify on the vehicle

1. The update from a module build (0.2.0-beta.4 or earlier) to this native build installs and opens. The package format allows it, but it hasn't been tried on a car yet.
2. NBT Manager's install review lists car data (fuel level) and engine diagnostics (engine data, read only).
3. The phone app's page for MEthanol opens, follows the dashboard's E%, fuel level and recipe, and says the app isn't running after MEthanol closes.
4. Camera and parking-sensor screens still take over and hand back, BACK exits, and the app reopens cleanly.
