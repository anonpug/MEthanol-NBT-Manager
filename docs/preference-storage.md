# MEthanol preference storage

Since the save-settings change (after 0.2.0-beta.2), the vehicle build keeps
its settings with this adapter. `ManagerSettingsStore` in `src/app_ui.hpp`
loads once at a user launch and saves through `FuelMenu` (`src/fuel_menu.hpp`)
when a value actually changes; the vehicle build (the native program since
0.3.0, the ARM module before) is built with `ME_PREFS_MANAGER_QNX6=1`. The
native build reads `/dev/urandom` for its stage-file names, because the car's C
library has no `getentropy`. Off-car fixtures pass. The app log of 0.2.0-beta.4
on the car showed settings restored on relaunch; power loss is not yet
confirmed, nor the native build's saving.

What is kept: target blend, fill type and amount, tolerance, ethanol source
(Auto from the engine, or Manual), fuel level source, tank size, units, both
pump blends, the accent, NBT Manager's accent setting at the time of the save,
the manual ethanol in the tank (with the ethanol source on Auto, the last value
entered by hand is kept as the Manual value), a hand-entered Fuel in tank, and
the fueling state: a held plan, the last plan after *Fill done*, and the waits
for a new level and a new blend, so a restart while fueling (iDrive turning off
at the pump) comes back where it was. The car's fuel level and the engine's
reading are not kept; they are read again. Also kept: the dashboard's four
target buttons, Max blend, the three pump stations, the fill history, and a
fill still being checked against the engine's reading after a drive. Record
`MEW9` (`ME_PREF_BYTES + 236` bytes): the `MEW8` layout below, then eight
words before the checksum: more fueling flags (a Manual ethanol entered before
the last fill, kept only as where its editor starts; a fill still settling, or
settled short of its plan; a rise seen after *Yes*), the blend an earlier fill
still owes (its reference level, amount added, blend, the ethanol before it
and a second accepted reading, each milli + 1 where it may be none), the
blend reading the last *Fill done* also accepts, and a reserved zero word.
Since 0.4.0-beta.10 the same layout is sealed as `MEWA` (0.4.0-beta.10 only);
its flags add one bit (a sub-liter *Fill done* whose level may still rise).
0.4.0-beta.11 and beta.12 sealed it as `MEWB`; its flags add two more bits
(an older build's blend wait still on, and a rise of 1 L or more seen while
the plan was held). 0.4.0-beta.13 sealed it as `MEWC`, with the same flags. Since 0.4.0-beta.14
it is sealed as `MEWD` (0.4.0-beta.14 to 0.5.0-beta.2): its last word (reserved
and zero before) holds the lowest settled fuel level the planner tracks
(milliliters + 1, 0 = none): since Manual ethanol was entered, or since a
checked fill closed. Since 0.4.0-beta.15 it is saved in 0.25 L steps, never
above the tracked level, so slow fuel use doesn't rewrite the file on every
reading. Before a level settles, the lowest reading so far is saved. Since
0.4.0-beta.16 every reading counts toward it, the word holds the lowest
level since fuel was used before an unmeasured *Fill done* while that fill
waits, and with Auto ethanol and no check waiting it holds the low for the
kept Manual value. Since 0.4.0-beta.17, with Auto ethanol, a check waiting
and a plan held, it holds the lower of that fill's low and the held plan's
low, and a restored held plan takes it as its own low. With Manual ethanol
only confirmed readings count toward it (one that bounced straight back up
doesn't). After a restart it is a lower bound (up to 0.25 L below
the real low), so a refill caught through it may be slightly smaller than
2 L (before 1.0.3: 1 L with Manual ethanol, 0.5 L for History). A `MEWD` record
with Manual ethanol, the car's level and no level at all (none read before
closing, and no plan held or fill being checked) makes its Manual value need
entering. A `MEWC` record loads with that word unknown, so a
Manual ethanol value it saved needs entering, and an earlier fill's pending
check ends at the first level after the restart. A `MEWB` or `MEWA` record loads with the
same words but may still carry state an older build left (beta.11 re-saved
older records as `MEWB`), so it is treated like `MEW9` below: its Manual value
needs entering, a pending blend wait takes the stricter rule, a verified
History entry stays closed, and the held plan's rise is taken from its older
rise bit. A `MEW9` record (0.4.0-beta.8 or beta.9) loads with the same words but
is treated as an older build's: a Manual value it saved (with Auto or Manual
ethanol selected) is kept only as where its editor starts, a blend it left pending waits for two minutes
of steady engine readings (neither the plan's blend nor the blends before it
are trusted), and a History entry it recorded is never reopened from its
measured volume alone.

The record is now `MEWF`: `MEWE` (below) with ten more words before the
checksum, for mid-fill correction and blend uncertainty. The first holds the held plan's correction in
its low 8 bits (bit 0 on, bit 1 entered but to be entered again, then two bits
each for how to finish and which fuels are left), from bit 8 the same mark as
History's for the fill not in it yet, and from bit 16 two bits for each History
entry (0 the plan's amounts, 1 adjusted, 2 entered). Four words follow in
thousandths of a liter: flex and gasoline entered so far, then flex and gasoline
still to add. Then one word for each station's pump ranges and one for the
ranges the held or last plan was made with, each four bytes (gasoline lowest and
highest, flex lowest and highest; percent plus 1, 0 when not set). The last word
is 1 when Blend uncertainty is on. A `MEWE` record loads with no correction, no
ranges and Blend uncertainty off.

After 0.5.0-beta.2 the record first became `MEWE`: `MEWD` with four
more words before the checksum. The first holds three flags (Tank size
confirmed, Max blend confirmed, and fuel that went in without a Start fill and
whose blend Auto still waits for; the other low bits are zero) and, from bit 8,
six 4-bit sources (0 unknown, 1 MHD, 2 BMW, 3 OBD, 4 entered by hand) for the
checked fill's pre-fill ethanol, the same of a check set aside, the pre-fill
ethanol, the owed one, the plan's ethanol, and the accepted blend. The second
is the engine's blend last accepted as the tank's (milli-percent + 1, 0 = none),
followed in steps of 2 points. The third is the lowest settled fuel level since
then (milliliters + 1, 0 = none), saved in 0.25 L steps. The fourth,
zero before 1.0.0, says which pump blends the driver entered or confirmed (bit
0 to 2 the gasoline of stations 1 to 3, bit 3 to 5 their flex fuel). A record with an unknown flag or source is refused. In a
`MEWD` record the sources are unknown, so a fill it was still checking ends
unchecked and its pump suggestion is dropped; `MEWC` and older come from builds
that read only MHD's value from the engine, so there they count as MHD's.

`MEW8` (`ME_PREF_BYTES + 204` bytes, the same layout as `MEW6` and `MEW7`;
MEW8 adds fueling flags and stores the held or last plan's pump blends in
the word MEW7 reserved as zero): magic, accent, tank ethanol
(milli-percent + 1, 0 = none), Manager accent (0 = unknown), preferences
(including the 8-fill history), the fueling state (flags, including whether
Ethanol in tank was entered by hand after the *Fill done*, then eleven
milli-liter or milli-percent values: fill reference level, amount added, blend
and pre-fill ethanol; the plan's level, total, target, ethanol, flex and gas;
the hand-entered Fuel in tank), the extras (one byte per target button; Max
blend, station in use, stations saved and the check stage; each station's
gasoline and flex blends; the checked fill's pre-fill level and ethanol, pump
blends, flex and gas added and target; the suggested flex blend + 1 (0 = none)
with the station that fill used in its top byte (3 = not known); an earlier check set aside
by a *Fill done* whose fill isn't known yet, with its station and the same
values; the liters the car measured going in for each history entry + 1,
0 = not measured; a reserved zero word), FNV-1a checksum. The app saves it when
a press changes it, and when a wait or a blend check ends on its own. A fill
recorded as matched stays so across a restart only while the record says it is
being checked, or set aside for a newer *Fill done*; otherwise it loads as not
checked. `MEW6` (0.4.0-beta.3) loads as `MEW7` without the entered-ethanol flag. A
plan held or kept as the last plan that ends above Max blend (possible in
records from 0.4.0-beta.2) is released when the record loads, keeping any
wait for the fill. `MEW5` (`ME_PREF_BYTES + 132`) loads without a pump suggestion, and
with a check underway's station not known: the engine's reading is still
recorded, but no station's pump is estimated from it.
`MEW4` (`ME_PREF_BYTES + 68`) loads with the default buttons, no Max blend and
its pump blends as station 1. `MEW3` (`ME_PREF_BYTES + 20`),
`MEW2`, `MEW1` and bare preference records still load, with no fueling state. In `MEW2` and older records, Manual ethanol was
the only choice, not a choice the user made, so the native build (0.3.0 and
later) opens them with the ethanol source on Auto and keeps the entered value
for Manual. When NBT Manager's accent setting differs from the one saved,
Manager's wins and the record is updated once. A color of the paler palette
used before 1.0.0 loads as the one that replaced it (`theme::from_saved`). `MEW8` (0.4.0-beta.5 to
beta.7) loads with none of MEW9's words: a fill whose amount was measured is
still treated as settling, so a later rise is counted as part of it.

**Files and rolling back.** The record is saved as
`methanol-settings-v16.bin` (0.5.0-beta.3 to beta.5 used
`methanol-settings-v15.bin`, unreleased builds before
mid-fill correction used `methanol-settings-v14.bin`, 0.4.0-beta.14 to 0.5.0-beta.2 used
`methanol-settings-v13.bin`, 0.4.0-beta.13 `methanol-settings-v12.bin`,
0.4.0-beta.11 and beta.12 `methanol-settings-v11.bin`,
0.4.0-beta.10 `methanol-settings-v10.bin`).
When that file doesn't exist yet, the record in `methanol-settings-v15.bin`,
else `methanol-settings-v14.bin`,
else `methanol-settings-v13.bin`
(0.4.0-beta.14 to 0.5.0-beta.2), else `methanol-settings-v12.bin`
(0.4.0-beta.13), else `methanol-settings-v11.bin`
(0.4.0-beta.11 and beta.12), else `methanol-settings-v10.bin`
(0.4.0-beta.10), else `methanol-settings-v9.bin` (0.4.0-beta.8 and beta.9), else
`methanol-settings-v8.bin` (0.4.0-beta.5 to beta.7), else
`methanol-settings.bin` (0.4.0-beta.4), else `methanol-preferences.bin`
(0.4.0-beta.3 and older), is loaded once; none of them is ever written again. An older build rolled back to keeps using its own
file, so changes made there don't overwrite what the newer build saved, and
returning picks up the newer settings. Changes made on the older build stay
in its own file and don't carry over.

### Going back from 1.0.0

1.0.0 marks which pump blends were confirmed, in a word that was zero before.
0.5.0-beta.5 and older refuse a record with such a mark and would start from
the defaults. That is why 1.0.0 has a file of its own: it reads
`methanol-settings-v15.bin` once and leaves it unchanged.

- **Back to 0.5.0-beta.3, beta.4 or beta.5** (a build with the same signing
  key): it opens with the settings, History and fueling state it had just before
  the update. Nothing entered in 1.0.0 is there, including fills. If a plan was
  held at the update, that version shows it as ready to pump again: press
  **Cancel held plan** there before planning.
- **Back to an older version:** the same, from that version's own file.
- **Then to 1.0.0 again:** it opens with 1.0.0's own settings as last saved.
  Nothing changed in the older version is carried over, so check Fuel in tank,
  the ethanol and any held plan if fuel went in meanwhile.
- **From the community catalog's 1.0.0 to a 0.x beta:** the signing keys
  differ, so 1.0.0 must be uninstalled first. That erases all of the settings
  files and History, and the beta starts as a new install.
- **Test builds from commit `276d39b`** (0.5.0-beta.6, never published) wrote
  the mark to `methanol-settings-v15.bin`. After one of those, 0.5.0-beta.5
  can't read its settings and asks for Tank size and Max blend again.

A plan held by an older version loads as a record only: no amounts, **Fill
done** or correction until Tank size, Max blend and both pump blends are
confirmed. Confirming another value ends it, as **Cancel held plan** does. If its
ethanol was the engine's own value, or of unknown origin (0.4.0-beta.14 to
0.5.0-beta.2 with Auto ethanol), only Cancel is left.

## Contract

- Use only the Manager-provisioned absolute `NBT_DATA_DIR`.
  [Manager v0.42.0's bridge contract](https://github.com/NBTFoundry/manager/blob/v0.42.0/docs/app-bridge.md#3-settings-for-larger-applications-live-settings)
  provides it even during health checks. Its app-owned data survives updates and
  rollback. `settings` is reserved to the manager. This adapter writes only
  `methanol-settings-v16.bin` and exclusively created same-directory stage files,
  and reads `methanol-settings-v15.bin`, then `methanol-settings-v14.bin`, then `methanol-settings-v13.bin`, then `methanol-settings-v12.bin`, then `methanol-settings-v11.bin`, then `methanol-settings-v10.bin`, then `methanol-settings-v9.bin`, then `methanol-settings-v8.bin`, then
  `methanol-settings.bin`, then
  `methanol-preferences.bin`, only when that file is missing.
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
  silently overwrite it on restart, or report success. The app writes the same
  record again a few times, 15 s apart, and says the save wasn't confirmed
  until one returns `Ok`.
- The existing versioned checksummed codec is unchanged. Invalid/missing data
  leaves the caller untouched. Existing supported wrapped and bare encodings
  remain readable. Nonfinal history becomes `ME_FILL_UNVERIFIED` on save and
  load, except the newest entry while the record says its blend check is
  underway (`check` 2) or set aside for a newer Fill done (`check` 1 with the
  earlier check kept): that entry stays `ME_FILL_MATCHED` and its check
  resumes. Otherwise this preserves what was planned as history without resuming verification,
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
- `ME_PREFS_MANAGER_QNX6=1` explicitly selects that path for the vehicle build (native
  program or ARM module).
  NBT Manager v0.44.0 uses runner SDK `f15e022`; its runner and module runtime
  are unchanged from `b22a11d` (only UI kit commits differ). The module ABI does not expose the ownership,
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
- Still to confirm on the car: settings survive a normal app exit and restart,
  the Display page reports *Settings are kept between launches* after a change,
  and an update's health check writes nothing (it never calls the store).
  Hardware/media durability beyond the documented QNX contract remains untested.

## Re-run portable checks

In a checkout with the adapter and workspace source:
`sh tests/run_preference_store.sh`. `tests/test_fuel_menu.cpp` covers the menu
side: restore, writes only on change, failed-write retry, and accent precedence. These fixtures
exercise only file handling and preference bytes under a new temporary directory.

Since 0.5.0-beta.2, a launch that finds no settings file, one it can't decode,
or one it can't read shows no plan until **Tank size** and **Max blend** are
confirmed (each entered once, changed or not), and saves nothing before that,
so a restart asks again. When `methanol-settings-v16.bin` couldn't be decoded,
the first save after the confirmation copies it to
`methanol-settings-v16.damaged` (replacing an older copy) before the new file
replaces it; if that save fails, the damaged file is still in place and the next
launch asks again. A record from before `MEWE` doesn't say whether either
was confirmed: a Tank size other than 60 L and a Max blend other than 100 count
as entered by the driver, and one still at its default is asked for once. Such
settings are saved as usual meanwhile, so confirming one survives a restart.

Since 1.0.0 the same goes for the two pump blends of each pump station, except
that they don't hold back saving: no plan is shown until both blends of the
station in use are entered or confirmed. A saved blend other than the default
(E10 gasoline, E75 flex fuel) counts as entered by the driver.
