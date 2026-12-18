# MEthanol preference storage: isolated candidate

This adapter is not included in the app entry point, ARM build recipes, preview,
package, or load/launch checks. It adds no live source and reads no vehicle
telemetry. It is an integration candidate, not evidence of a successful install
or persistence across power loss on a head unit.

## Contract for later integration

- Use only the Manager-provisioned absolute `NBT_DATA_DIR`.
  [Manager v0.42.0's bridge contract](https://github.com/NBTFoundry/manager/blob/v0.42.0/docs/app-bridge.md#3-settings-for-larger-applications-live-settings)
  provides it even during health checks. Its app-owned data survives updates and
  rollback. `settings` is reserved to the manager. This adapter uses only
  `methanol-preferences.bin` and exclusively created same-directory stage files.
  It never creates the data directory or falls back to another folder.
- Pass `Launch::UserApp` only when the SDK lifecycle independently identifies a
  foreground user launch (user mode, not check mode or service). The adapter
  additionally requires `NBT_LAUNCH=user` and rejects any given role except
  `app`; a normal app without the service grant has no role variable. In other
  modes it returns before any file or directory access.
- Load once into a new workspace, before any focus/vehicle/confirmation state.
  Save deliberately after accepted edits; do not invoke on a render loop or
  every heartbeat. Use a single serial writer, and do not claim a successful
  commit unless the result is `Ok`. `CommitUncertain` means the replacement
  became visible, but persistence could not be confirmed; do not roll back,
  silently overwrite it on restart, or report success.
- The existing versioned checksummed codec is unchanged. Invalid/missing data
  leaves the caller untouched. Existing supported wrapped and bare encodings
  remain readable. Nonfinal history becomes `ME_FILL_UNVERIFIED` on save and
  load. This preserves what was planned as history without resuming verification,
  reconstructing a fuel plan, or approving a remaining-fuel or ethanol reading.
  UI preferences, configured tank capacity, profiles and final history persist.
  Live samples, confirmations, context and snapshots do not.
- A failed pre-rename I/O step leaves the previous file intact. Once complete,
  file data is synced before the same-directory rename. The commit uses a
  directory sync on the native host backend or an additional regular-file sync
  after rename on the explicit Manager/QNX6 backend. A file abandoned by a crash
  before rename is never loaded as preferences. Do not add orphan cleanup to
  health checks or run a blanket deletion in the app directory.

## Capability verification and remaining proof

- The app's pinned [SDK module runtime](https://github.com/NBTFoundry/sdk/blob/0ea6d572efcde40a8f32a22d41b224fd50cd980b/module/runtime/sys.c)
  implements the required calls. Manager v0.42.0 uses a separate
  [runner pin](https://github.com/NBTFoundry/manager/blob/v0.42.0/sdk.ref);
  its [runner](https://github.com/NBTFoundry/sdk/blob/b22a11d80fc6f38dd98489c7e6d9f0a29490578e/runner/host_sys.c)
  forwards exclusive creation, rename, and file sync to QNX.
- [Manager's QNX storage validation](https://github.com/NBTFoundry/manager/blob/v0.42.0/src/storage/managed_root.cpp)
  requires writable QNX6 storage. The
  [QNX 6.5 SP1 Power-Safe filesystem guide](https://get.qnx.com/developers/docs/6.5.0SP1.update/com.qnx.doc.neutrino_user_guide/fsystems.html#Snapshots)
  documents a filesystem snapshot when a regular file is synced; it also
  documents limitations of the mount settings and physical media. Manager's
  [transaction barrier source](https://github.com/NBTFoundry/manager/blob/v0.42.0/src/storage/path_open.cpp)
  uses a writable regular sync file under QNX and directory sync only off-car.
  This candidate follows the equivalent per-app regular-file approach, never
  touching Manager transaction/sync files.
- `ME_PREFS_MANAGER_QNX6=1` explicitly selects that path; do not add the define
  to the released target yet. The module ABI does not expose the ownership,
  link identity or descriptor-relative/no-follow validation available on native
  POSIX. This backend depends on the Manager-provisioned directory and a
  trusted single-writer environment; it is not isolation from other processes
  under the same OS identity. Use the Manager's own declared choices for simple
  settings when that trust/proof is unavailable; that interface is not a store
  for arbitrary capacity numbers or history.
- Both host branches passed the local fixtures with faults injected into writes,
  pre-rename sync, rename, and post-rename sync. The QNX branch running on Linux
  checks syscall ordering, not QNX durability. A link-only ARM probe using
  SDK `0ea6d572…` and NBT toolchain 1.3.0 (Clang 17.0.6) linked with no
  undefined imports and passed the SDK module checker (ABI 1.1). The probe
  disables both methods and is not an app payload.
- Before enabling persistence on ARM, confirm the provisioned directory and
  regular-file sync/rename behavior on the target release, with a benign local
  scratch application and no live fuel-plan effects. Confirm no application
  file writes during install/update check or service mode, then confirm that
  explicit settings survive a normal app exit/restart. Hardware/media durability
  beyond the documented QNX contract remains untested.

## Re-run portable checks

In a checkout with the adapter and workspace source:
`sh tests/run_preference_store.sh`. In this isolated patch staging area, pass the
separately staged original `src` directory as its first argument. These fixtures
exercise only file handling and preference bytes under a new temporary directory.
