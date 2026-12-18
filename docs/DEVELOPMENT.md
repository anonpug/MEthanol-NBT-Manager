# Build and test MEthanol

These are development builds, not install packages. The editable UI uses synthetic inputs and is excluded from ARM builds.

## Test the portable planner

With Make, GCC and G++ installed:

```sh
make test
```

The tests cover blend math and input bounds, fill modes, profiles, saved targets, verification state, US-gallon conversion, and validated preference serialization.

## Build the locked ARM module

Use the [NBTFoundry SDK at 0ea6d572](https://github.com/NBTFoundry/sdk/tree/0ea6d572efcde40a8f32a22d41b224fd50cd980b) with all Git submodules initialized. Install NBTFoundry toolchain **1.3.0** per the SDK's instructions (`make toolchain` in the SDK checkout). Then run:

```sh
make module NBT_SDK_DIR=/absolute/path/to/sdk
```

The result is the locked development module. It is not signed, packaged, or validated on a vehicle.

## Run the desktop preview

On Linux with X11, EGL and GLES development libraries installed:

```sh
make host NBT_SDK_DIR=/absolute/path/to/sdk
./build/methanol-host
```

Press OPTION (Tab on desktop) to open Fuel Settings from the dashboard. In settings, turn the controller or use the arrow keys to select and adjust. BACK or Backspace returns to the dashboard when no field is being edited. Press the controller or Enter to edit or confirm. BACK or Backspace cancels an edit. The preview starts in US gallons with BMW Orange selected. Change units in Vehicle and units and the accent in Appearance. Screen data are synthetic. Preferences and history are not saved across app restarts by this build. Do not use sample values for fueling.
