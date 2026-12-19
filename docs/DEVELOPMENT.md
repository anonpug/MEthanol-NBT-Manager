# Build and test MEthanol

These are development builds, not install packages. The editable UI uses synthetic inputs and is excluded from ARM builds.

## Test the portable planner

With Make, GCC, G++ and Python 3 installed:

```sh
make test
```

The tests cover blend math with distinct and in-place inputs, fill modes, profiles, saved targets, sustained and stale readings, US-gallon conversion, and preference round trips. Build stamps recheck the compiler inputs before using cached objects.

## Build the car program

Use the [NBTFoundry SDK at 0ea6d572](https://github.com/NBTFoundry/sdk/tree/0ea6d572efcde40a8f32a22d41b224fd50cd980b) with all Git submodules initialized, and toolchain **1.3.0** (`make toolchain` in the SDK checkout). Then run:

```sh
make check-native NBT_SDK_DIR=/absolute/path/to/sdk
```

This builds `build/methanol`, the native QNX program that is packaged for the car since 0.3.0, with the engine ethanol reading (`ME_ENGINE_DIAG`), and checks its shape and the package declaration. See [package and permissions](PACKAGE.md). To package it, run NBT Manager's `tools/package.py` with `@release/package.args`, `--icon release/icon.png --name MEthanol`, a version, a sequence higher than the installed one, your key and the program; the icon needs zstd compression, the default.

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

Use `make test-ui NBT_SDK_DIR=/absolute/path/to/sdk` for the offscreen UI regression suite without X11, and run `NBT_SDK_DIR=/absolute/path/to/sdk tests/render_gallery.sh /path/to/output` to regenerate the screenshots. With the host X11, EGL and GLES development libraries installed, `make check-lifecycle NBT_SDK_DIR=/absolute/path/to/sdk` exercises the locked entry point under the host SDK. None of these targets connects to a vehicle.

## ARM size and diagnostic builds

The default ARM target optimizes application code for size and omits nonloaded DWARF debugging sections. It retains the ABI note, required export, ARM mapping symbols, SDK fonts and unwind data. For diagnostics, keep DWARF in a separate output directory:

```sh
make module BUILD_DIR=build-dwarf ME_KEEP_DWARF=1 NBT_SDK_DIR=/absolute/path/to/sdk
```

The unsigned source declaration in `release/package.args` records the settings and the permissions the native program asks for. It is not a release package.

For the real-user-surface part of the off-car lifecycle test on Linux, make `Xvfb`, `xvfb-run`, `xauth`, and software EGL available. The test reports a skip for that portion if they are unavailable; a headless check alone is not proof of visible repaint behavior.
