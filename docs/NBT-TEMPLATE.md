# Using the NBTFoundry template with MEthanol

MEthanol uses the official [NBTFoundry template](https://github.com/NBTFoundry/template) as a reference for its app ID, module target, Manager lifecycle and package declaration. It does not replace the existing app or copy the template's example UI. The upstream template's SDK pin and optional touch/gamepad capabilities differ; MEthanol keeps the separately verified pin and only the capabilities it uses.

| Item | MEthanol |
| --- | --- |
| Application identity | `methanol`; keep it stable across updates |
| Target | `nbt_6.5_armv7`, pinned SDK and ARM toolchain |
| Runner | Required `runner` capability; bridge 1.7 declared as the minimum for the capabilities used |
| Appearance | Manager's enum-based app settings; default BMW-style orange |
| Fuel/vehicle data | No new capability granted. No simulated readings in the ARM module. |

The template is a working lifecycle example, not evidence that a specific head unit exposes verified fuel readings, usable Park information, or exact zero speed. MEthanol keeps its own first-frame health checks and renderer. The [pinned SDK UI guide](https://github.com/NBTFoundry/sdk/blob/0ea6d572efcde40a8f32a22d41b224fd50cd980b/docs/ui.md) is the reference for the LVGL framebuffer and controller-style UI tests; those verify appearance and focus off-car, not physical iDrive behavior. In particular, using the template's newer optional inputs or copying its defaults does not validate those features on this firmware.

## Off-car checks

```sh
make test
make test-ui NBT_SDK_DIR=/absolute/path/to/sdk
make check-package NBT_SDK_DIR=/absolute/path/to/sdk
```

The package preflight checks the locked development module and its unsigned release inputs. The module's idle loop uses the runner's sleep API on ARM rather than depending on the unsupported polling wait; the locked native test fixture exercises the same idle path. The interactive off-car preview retains the SDK’s normal event wait. It does not sign or produce an install package, enroll a key, or connect to a car.

Planner editing needs independently verified, fresh, compatible Park and exact-zero-speed inputs, plus visibility, focus and preemption evidence. The isolated test boundary models that decision without inventing a provider or connecting it to the current ARM dashboard. An unknown or stale reading is not proof the car is stationary. The [Manager v0.32.4 car-data bridge](https://github.com/NBTFoundry/manager/blob/v0.32.4/docs/app-bridge.md#6-car-data-capability-car-data-bridge-16) returns a latest value and sequence; a new app polling timestamp is not the producer's measurement time. Do not promote cached values into permission to edit.

## What to verify on the vehicle

1. Get the installer's read-only wired ENET Connect result, with any VIN redacted. Do not approve access or install at this step.
2. Verify the exact Manager/runner combination and supported recovery path. An ABI check or matching template does not prove coexistence with existing apps. Do not assume a first installation has the same rollback-style health checks as an update.
3. Verify trustworthy producer readings and stationary-only controller behavior on the actual head unit. Keep manual fuel entry as the first planner target. Live capacity estimates are a separate evidence requirement.
4. Only after those checks, use the documented [developer signing route](https://nbtfoundry.github.io/developers.html) for an explicitly approved, parked test and rollback acceptance.
