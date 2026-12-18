# Parked transport check

This optional developer probe is a different application (`meparkprobe`), not an update to MEthanol. Its only purpose is to find out whether two documented Manager data streams reach **this** head unit. No planner code is linked. It does not change the installed dashboard, calibrate a gear, unlock anything, write to the car, or provide fuel instructions.

## What to do on a future, separately authorized car test

1. Use a safe place and park normally, with the parking brake set. Do not drive, shift, or start an engine for this check. Skip the test if you cannot stay parked.
2. If the separately developer-signed **Parked check** is already installed, open it, then press the controller knob once. No action in M Apps and no new pairing is needed for the check itself.
3. Wait ten seconds. If you choose to share results, type just the two status lines and their sequence labels (for example, “gear numeric, one sequence only; speed token zero, sequence advanced”). No screenshot, VIN, gear code, speed value, diagnostic report, location, or log is needed. Tap BACK to exit at any time. The probe never stores readings, transmits them or requests other permissions.

No vehicle or simulator was used for the offline tests. The app cannot verify that you are parked; **this is a parked-use procedure, not an interlock**. The transport fixture is local only and includes no NBT Manager installer.

## Reading the snapshot

- **Numeric gear** means only that the last sample had the expected integer shape. Its code is discarded without mapping; it is never labelled P, R, N or D.
- **Speed token zero/nonzero** describes only the last Manager value in this window, not verified current speed. Unavailable covers missing access, no readable file, a bad envelope, or a zero sequence; unrecognized covers unaccepted payload syntax.
- **One sequence only** is the baseline, not an update. **Sequence advanced** means a larger Manager publication number was seen for that property, irrespective of whether the upstream value changed. **Sequence interrupted** means a read failed after data arrived or a number went backward; the interrupted label sticks for the remainder of that window. The streams are considered independently.
- No source timestamp, source lifetime, proof of current physical conditions or qualification is supplied. Repeated values and cached deliveries are possible. A parked observation cannot qualify gear semantics or turn the sample into a safety signal. Keep the planner independent of this result.
- Reads are limited to once a second per property for ten seconds after the user's explicit selection. A long scheduling gap, missing, frozen or backwards clock, excessive loop count, or re-show during collection discards the snapshot. Health checks and idle launches do not call the app's car-data reader. Manager itself can establish/maintain named subscriptions for a granted app while it runs; the probe does not control Manager's own files/logs.

## Build and repeat the offline checks

Inside this folder:
```sh
make test
make module NBT_SDK_DIR=/path/to/NBTFoundry-sdk
# Optional Linux test fixture: requires Mesa EGL/GLES software renderer and host SDK build deps.
make fixture NBT_SDK_DIR=/path/to/NBTFoundry-sdk BUILD_DIR=build-host
```
The module uses the standalone project's clean NBTFoundry SDK pin `0ea6d572efcde40a8f32a22d41b224fd50cd980b` and its NBT toolchain. `build/meparkprobe.so` is an **unsigned module**, not a phone-installable package. `package.args` is an unsigned declaration for the standard signing workflow, not an exemption from it. Keep MEthanol and this package under separate identifiers and sequences; do not put this binary in MEthanol's package. Never commit signing keys.

The native fixture uses local synthetic CDS files, Linux inotify, an offscreen Mesa buffer and the SDK's actual controller decoder. It verifies that health-mode READY/heartbeat ignores SHOW and opens no CDS files, that an idle user launch does not open any, that both streams open ten times only after explicit selection, that the probe never writes their directory, and that short BACK releases the lease. Portable tests additionally exercise malformed input, independent advancement, gaps, timeout, interruption and isolation across sessions. The host executable is a test, not a product.

The release declaration can be checked **without signing** against the official Manager v0.42.0 checkout:
```sh
python3 -B tests/check_manager.py /path/to/NBTFoundry-manager-v0.42.0
```

**Contracts:** [pinned SDK CarData reader](https://github.com/NBTFoundry/sdk/blob/0ea6d572efcde40a8f32a22d41b224fd50cd980b/src/car_data.cpp), [Manager v0.42.0 app bridge §6](https://github.com/NBTFoundry/manager/blob/v0.42.0/docs/app-bridge.md#6-car-data-capability-car-data-bridge-16), [gear/speed callbacks](https://github.com/NBTFoundry/manager/blob/v0.42.0/plugin/phone_car_values.cpp), [CDS publication](https://github.com/NBTFoundry/manager/blob/v0.42.0/plugin/car_data.cpp) and [Manager's exact integer value shape](https://github.com/NBTFoundry/manager/blob/v0.42.0/src/gui/phone_wake.cpp). Manager's own sdk.ref and the standalone app's reproducible SDK checkout are separate pins; compatibility is asserted only for the declared bridge subset, not on-car function.
