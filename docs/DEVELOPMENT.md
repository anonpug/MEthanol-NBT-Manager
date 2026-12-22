# Build and test MEthanol

These are development builds, not install packages. The editable UI uses synthetic inputs and is excluded from ARM builds.

## Test the portable planner

With Make, GCC, G++ and Python 3 installed:

```sh
make test
```

The tests cover blend math with distinct and in-place inputs, fill modes, profiles, saved targets, sustained and stale readings, US-gallon conversion, and preference round trips. Build stamps recheck the compiler inputs before using cached objects.

Run `bash tests/run_preference_store.sh` for storage tests, including simulated write, sync, and rename failures.

`make test-asan NBT_SDK_DIR=/absolute/path/to/sdk` runs the portable, screen and storage tests again with memory-error and undefined-behavior detection (GCC's AddressSanitizer and UBSan), in `build-asan`. It takes about four minutes; any finding fails it.

## Check a package with NBT Manager's own checker

`tools/verify_package.sh` packages a built program with NBT Manager's `tools/package.py` and reads it back with its `nbt-verify`, using a throwaway key it makes and deletes. It needs NBT Manager's checkout (0.50.3) with `make "$PWD/build/nbt-verify"` run in it, `zstd` and `openssl`:

```sh
tools/verify_package.sh /path/to/manager /path/to/manager/build/nbt-verify build/methanol
tools/verify_package.sh /path/to/manager /path/to/manager/build/nbt-verify build-x86/methanol qnx6.5-x86
```

To check a finished, signed release instead, set `PACKAGE` to the `.nbt` file and `PUBLIC_KEY` to the public key it is signed for. The private key is never needed.

## Build the car program

Keep the checkout, `BUILD_DIR`, the SDK and the toolchain in folders whose paths have no spaces: `make` splits paths at spaces, so the SDK-based targets stop with a message naming the path instead of building.

Use the [NBTFoundry SDK v0.22.0](https://github.com/NBTFoundry/sdk/tree/c3399906da518ff4d2f926921561b990761aa5e0) with all Git submodules initialized, and toolchain **1.4.0** (`make toolchain` in the SDK checkout). Then run:

```sh
make check-native NBT_SDK_DIR=/absolute/path/to/sdk
```

For the original NBT (Intel x86), add `QNX_CPU=x86`: the same program builds into `build-x86/methanol` (`make check-native QNX_CPU=x86 NBT_SDK_DIR=...`). The Makefile points the SDK at the toolchain's i686 target and leaves out the SDK's ARM-only flags, and stops if the SDK's own flag lines change. The x86 program links none of the unit's graphics libraries; `src/x86_no_gles.c` answers the SDK's unused OpenGL calls.

This builds `build/methanol`, the native QNX program that is packaged for the car since 0.3.0, with the engine ethanol reading (`ME_ENGINE_DIAG`), and checks its shape and the package declaration. See [package and permissions](PACKAGE.md). To package it, run NBT Manager's `tools/package.py` with `@release/package.args`, `--icon release/icon.png --name MEthanol`, a version, a sequence higher than the installed one, your key and the program; the icon needs zstd compression, the default.

## Release from a cloud build

This is for packages signed with the owner's key. For NBTFoundry's community catalog, which builds and signs the app itself, see [the community catalog](CATALOG.md).

Since the release after 0.5.0-beta.4, GitHub builds both car programs and the owner's PC only checks, packages and signs them. The signing key never leaves that PC and is never given to GitHub.

Every push to `main` that changes more than documentation runs the [Tests workflow](../.github/workflows/test.yml). It keeps the two unsigned programs with their checksums as the artifact `car-programs-<commit>` for 90 days, and once **all** its tests pass, GitHub signs a record of the commit and workflow that built them. A change to only `docs/` or `.md` files runs no tests and builds nothing, because neither the tests nor the programs read them. So release from the app commit that was tested, merge the release notes after it, and tag that merge; no second wait for tests is needed. If an app commit has no run, start the workflow by hand on `main` (`workflow_dispatch`).

On the signing PC, in a fresh clone at the commit being released, with the GitHub CLI signed in:

```sh
COMMIT=<full commit on main>
gh run list --workflow test.yml --branch main --commit "$COMMIT"   # wait until it has succeeded
gh run download <run id> --name "car-programs-$COMMIT" --dir ../cloud-$COMMIT
python tools/check_cloud_build.py ../cloud-$COMMIT "$COMMIT"
```

On Windows, run the check with a regular Python install, not the Microsoft Store one: that one can't see the GitHub CLI's sign-in, so the check stops and asks for `gh auth login`.

The check stops unless the checksums match, each file is a program for its head unit, and GitHub's record says this repository's workflow built exactly those bytes from that commit on `main`. If it stops, sign nothing. Don't go around it: fix the cause, or build both programs on the PC as below.

Then [package](#package-for-your-car) as before, with `methanol-armle-v7` as the program for the NBT Evo and `methanol-x86` with `--platform qnx6.5-x86` for the original NBT, and check that the executable in each signed package is that file. Put the printed SHA-256 values and the run's link in the build record.

The NBT Evo program built on Linux is a few bytes different from one built on Windows, because the two builds of the same compiler optimize `src/main.cpp` differently. Compare it with another Linux build, not a Windows one. The original NBT program is the same from both.

## Package for your car

Use NBT Manager 0.45.0 or newer and install the `zstd` command. Set the version and sequence for your build; the sequence should be higher than the version already installed on the car. Keep your private signing key on your computer. Updates to an existing install need the same signing key.

```sh
make check-native NBT_SDK_DIR=/absolute/path/to/sdk
VERSION=<version>    # placeholder: the version you are packaging, e.g. 0.4.0-beta.N
SEQUENCE=<sequence>  # placeholder: higher than the sequence installed on the car
python3 /path/to/manager/tools/package.py @release/package.args \
  --version "$VERSION" --sequence "$SEQUENCE" \
  --icon release/icon.png --name MEthanol \
  --key /path/to/your/private.pem --output "MEthanol-$VERSION.nbt" build/methanol
```

Use the [NBT Manager developer-key instructions](https://nbtfoundry.github.io/developers.html) to enroll the matching **public** key on your car. Then send the package through the paired phone app and approve it in iDrive while parked. The public release is signed with the maintainer's key. It is not a substitute for a package signed with your own approved key.

See [the Windows packaging notes](ON-CAR-VALIDATION.md) for the documented `zstd` and `--name` workarounds. Never package the desktop preview or simulated readings.

## Building on Windows

The maintainer's Windows builds use this setup; WSL has not been tried.

- **Car program (`make check-native`):** Git Bash with MSYS2's `make` 4.4.1 first on `PATH`, Windows Python 3, and the SDK's Windows toolchain 1.4.0. One SDK library step (the LVGL archive, 483 objects) can exceed the Windows command-line limit. Run that same `llvm-ar rcs` command with its object list in a response file (`@file`), then run `make` again. Nothing in the SDK or toolchain is changed.
- **Desktop tests (`make test`, `make test-ui`, `bash tests/run_preference_store.sh`):** Cygwin with GCC, G++, make and Python 3. `test-ui` renders offscreen and needs no display.
- **Not on Windows:** `make check-lifecycle` and the desktop preview need Linux with X11, EGL and GLES.

## Build the older ARM module

```sh
make module NBT_SDK_DIR=/absolute/path/to/sdk
```

The SDK module (`build/methanol.so`) is how 0.2.0 betas were packaged. It has no engine ethanol reading, because modules don't get the diagnostics channel. It is kept for size comparisons; don't package it with `release/package.args`, which describes the native program.

## Off-car rendering and lifecycle checks

On Linux with X11, EGL and GLES development libraries installed:

```sh
make host NBT_SDK_DIR=/absolute/path/to/sdk
./build/methanol-host
```

Press OPTION (Tab on desktop) to open Fuel Settings from the dashboard. In settings, turn the controller or use the arrow keys to select and adjust. BACK or Backspace returns to the dashboard when no field is being edited. Press the controller or Enter to edit or confirm. BACK or Backspace cancels an edit. The preview starts in US gallons with BMW Orange selected. Change units in Vehicle and units and the accent in Appearance. Screen data are synthetic. Preferences and history are not saved across app restarts by this build. Do not use sample values for fueling. The desktop preview is a developer test, not a product release.

Use `make test-ui NBT_SDK_DIR=/absolute/path/to/sdk` for the offscreen UI regression suite without X11, and run `NBT_SDK_DIR=/absolute/path/to/sdk tests/render_gallery.sh /path/to/output` for the older desktop-preview gallery (locked and preview frames, not the README images).

The README screenshots in `docs/assets/vehicle/` come from the vehicle-mode offscreen test, which writes each page it checks as a 1280×480 PPM when given an output folder:

```sh
make test-ui NBT_SDK_DIR=/absolute/path/to/sdk
build/test-fuel-menu /path/to/captures
python3 tools/ppm_to_png.py docs/assets/vehicle /path/to/captures/plan-ready.ppm
```

Convert only the images the README uses (`docs/assets/vehicle/*.png` names the set). The converter writes lossless RGB PNGs, so an unchanged page gives the same pixels. With the host X11, EGL and GLES development libraries installed, `make check-lifecycle NBT_SDK_DIR=/absolute/path/to/sdk` exercises the locked entry point under the host SDK. None of these targets connects to a vehicle.

## ARM size and diagnostic builds

The default ARM target optimizes application code for size and omits nonloaded DWARF debugging sections. It retains the ABI note, required export, ARM mapping symbols, SDK fonts and unwind data. For diagnostics, keep DWARF in a separate output directory:

```sh
make module BUILD_DIR=build-dwarf ME_KEEP_DWARF=1 NBT_SDK_DIR=/absolute/path/to/sdk
```

The unsigned source declaration in `release/package.args` records the settings and the permissions the native program asks for. It is not a release package.

For the real-user-surface part of the off-car lifecycle test on Linux, make `Xvfb`, `xvfb-run`, `xauth`, and software EGL available. The test reports a skip for that portion if they are unavailable; a headless check alone is not proof of visible repaint behavior.

## Further reading

- [Engine ethanol probe](../probes/ethanol/README.md), a separate read-only diagnostic tool.
- [Preference storage](preference-storage.md), [tank-capacity notes](CAPACITY.md), [performance](OPTIMIZATION.md), [review fixes](REVIEW-FIXES.md), and the [parity checklist](PARITY.md).
- [Older desktop preview images](assets/settings), for development reference. They do not represent the vehicle menu.
