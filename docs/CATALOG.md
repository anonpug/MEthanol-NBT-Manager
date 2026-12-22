# NBTFoundry's community catalog

How MEthanol is released through [NBTFoundry's community catalog](https://github.com/NBTFoundry/community-apps). NBTFoundry builds the app from a pinned commit of this repository and signs it with its own key, so it installs on any car with NBT Manager and no developer key. Checked 2026-12-22 against community-apps `688b9b1` and NBT Manager `ebb10d6`, the release workflow it uses.

## The entry

A submission is a pull request to community-apps that adds `apps/methanol.json`:

```json
{
  "repository": "anonpug/MEthanol-NBT-Manager",
  "commit": "<the 40-digit commit to build>",
  "version": "1.0.0",
  "sdk": "c3399906da518ff4d2f926921561b990761aa5e0",
  "build": "make -j\"$(nproc)\" check-native BUILD_DIR=build",
  "payload": "build/methanol",
  "x86": true,
  "name": "MEthanol",
  "summary": "Plans ethanol blends: how much gasoline and flex fuel to add for a target like E40. Not fully tested yet; please report problems on GitHub.",
  "license": "MPL-2.0 AND MIT",
  "category": "tool"
}
```

- `sdk` must be the commit in `tools/check_build.py`.
- `version` is `X.Y.Z` with no suffix. The catalog makes the package sequence from it (1.0.0 is 1000000).
- `release/notes/X.Y.Z.md` tops the release page, and `release/icon.png` is the catalog's icon.
- `"x86": true` also publishes the original NBT package. `BUILD_DIR=build` is for that build: the catalog reruns the same command with `QNX_CPU=x86` and takes the program from the same path, while the Makefile's default there is `build-x86`.

**Not fully tested:** 1.0.0 is submitted before a full test in a car, and MEthanol has never run on an original NBT. The owner chose to include both head units with a notice saying so, in the release notes and the catalog summary. Remove it from both once each unit has been tested.

## The page in the app

MEthanol's page in the NBT Manager phone app is put together from three places:

| Part of the page | Comes from |
| --- | --- |
| Name, line under it, category, first sentence, screenshot | The app's entry in `apps.json` in [NBTFoundry's website repository](https://github.com/NBTFoundry/NBTFoundry.github.io), with `cover` naming `site/screens/methanol.webp` there (8:3, WebP, at most 400 KB) |
| Icon | `release/icon.png`, copied from the released commit |
| What's new | `release/notes/X.Y.Z.md`: at most 24 lines of 300 characters; only `### ` headings and `- ` items keep their form |
| Gray text, Project and Licence | `--text` and `--property` in `release/package.args`: at most 20 lines of 120 plain characters, and 2048 bytes with everything else in the package description |
| Developer and the report button | This repository's owner and its issues, from the catalog entry |

The app isn't listed until its `apps.json` entry is there, which NBTFoundry adds. The cover is `docs/assets/vehicle/dashboard-engine.png` as a lossless WebP.

```json
{
  "id": "methanol",
  "repo": "NBTFoundry/community-apps",
  "name": "MEthanol",
  "title": "Ethanol blend planner",
  "summary": "Plans ethanol blends: how much gasoline and flex fuel to add for a target like E40. Not fully tested yet; please report problems on GitHub.",
  "license": "MPL-2.0 AND MIT",
  "category": "tool",
  "cover": "screens/methanol.webp",
  "iconSource": "release/icon.png",
  "platforms": {
    "qnx6.5-x86": {}
  }
}
```

## Before each submission

1. The version has been tried on a car, or its notes and summary say it hasn't.
2. `release/notes/X.Y.Z.md` and the changelog are on `main`, and the Tests workflow passed for the app code.
3. In a community-apps checkout with the entry added, their own checks pass:

   ```sh
   python3 -B -I tools/check_entries.py --reserved /path/to/NBTFoundry.github.io/apps.json --only methanol >matrix.json
   python3 -B -I tools/scan_sources.py --work /tmp/scan @matrix.json
   ```

An update is another pull request that changes `commit` and raises `version`. Every catalog release starts as a beta, whatever its number, until an NBTFoundry maintainer marks it stable.

## Moving from a developer-signed beta

NBT Manager updates an app only with packages signed by the key that first installed it. The catalog's key is not the key the 0.x betas were signed with, so the catalog version can't install over a beta. The beta has to be uninstalled first, and that erases the app's data folder: settings, pump stations and History. NBT Manager has no backup or export of that folder, and there is no supported way to carry it over.

1. Finish any open fill, so no recipe is held.
2. Write down, or photograph: Tank size, Units, Max blend and the source settings (**Tank**); each station's pump values and ranges (**Pump fuel**); fill type and tolerance (**Plan**); accent and target buttons (**Display**); and **History**, which can't be entered again.
3. Wait until the catalog version is available to install, then uninstall the beta in NBT Manager.
4. Install MEthanol from the phone app's Apps tab, approve its permissions, and enter the settings again.

The same applies in the other direction, so after 1.0.0 stay with one signing key.
