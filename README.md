# MEthanol for NBT Manager

Standalone development project for a manual ethanol blend planner on
BMW NBT Evo (iDrive 6), using the NBTFoundry SDK and NBT Manager. It does
not require the original Custom-ID6-Apps installer or any of its apps,
BMW framework binaries, or the legacy QNX 6.5 SDK.

**Not installable yet.** The ARM proof exposes only a locked screen and
runs a synthetic arithmetic check at startup. No editable vehicle UI,
packaging, signing, target configuration, or installation is enabled.
The desktop-only rotary preview uses synthetic preset inputs and is not
compiled into ARM/QNX builds.

## Build and test

Run `make test` with make, GCC and G++ to check the planner without an
SDK or a vehicle. It tests the expected synthetic blend, input bounds,
confirm/cancel, unreachable blend, insufficient room, and invalid input.

For NBT Manager development, use
[NBTFoundry SDK at 0ea6d572](https://github.com/NBTFoundry/sdk/tree/0ea6d572efcde40a8f32a22d41b224fd50cd980b)
with all of its Git submodules initialized. Install NBTFoundry toolchain
1.3.0 according to the SDK's instructions (`make toolchain` in SDK).
Then build the locked proof:

    make module NBT_SDK_DIR=/absolute/path/to/sdk

On Linux with X11, EGL and GLES development libraries, run
`make host NBT_SDK_DIR=/absolute/path/to/sdk` and launch
`./build/methanol-host` to try the simulator. Turn/arrow to select or
adjust; press/Enter to edit or confirm; BACK/Backspace cancels an edit.
This is UI development, not fuel guidance for a real car.

## Vehicle release requirements

- Verify fresh, independent Park and zero-speed readings on the intended
  firmware. Missing, stale and contradictory data must keep edits locked.
- Verify camera/parking-sensor priority, focus loss, clean close/reopen and
  reboot. Validate matching manager/runner versions and a recovery plan.
- Confirm the real hardware and installation path before making any
  package. Do not substitute synthetic inputs or disable safety checks.

See [DISCLAIMER.md](DISCLAIMER.md) and [NOTICE.md](NOTICE.md).
