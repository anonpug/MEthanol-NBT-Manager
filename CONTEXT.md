# MEthanol for iDrive 6

An ethanol blend planner on the BMW screen, run by NBT Manager. The driver picks
a target such as E40 and it says how much gasoline and flex fuel to add.
C and C++11. A native program for NBT Evo, with a beta build for original NBT.

## Where to go

Read PROJECT_STATE.md for where things stand, then the folder's CONTEXT.md.

| Job | Folder |
| --- | --- |
| Change a screen, a button or a color | src |
| Change the blend math | src (src/core) |
| Fix a bug | src, then tests |
| Build, package, release, car checks | docs |
| Change the version text or package permissions | release |
| Read the engine computer without the app | probes |
| Check a build or redraw the icon | tools |

## Leave alone

- legal: its files go into the app package. Add nothing else there.
- LICENSES, LICENSE: license texts.
- build folders: made by the build.

## Rules

- BMW Orange is the default accent color. No pastel colors.
- A recipe must never come from an unproven ethanol or fuel reading.
- Never lock a control because the car is moving.
- Never commit keys, a VIN or private data.
- Run `make test` after a code change.
