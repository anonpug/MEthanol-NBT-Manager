# MEthanol engine check (`meethprobe`)

A separate, read-only app that finds out whether the head unit can read a live ethanol value from the engine computer (DME, diagnostic address `0x12`). It is not part of MEthanol and plans nothing.

## Why a native program

NBT Manager's diagnostics channel (`diag`, bridge 1.8) is open to native QNX programs only: the runner gives SDK modules, which MEthanol is, no diagnostics descriptor (SDK `docs/native-apps.md`). This probe is built with the NBT toolchain's QNX 6.5 target, without the QNX SDP, and links only the car's own libraries.

## What it sends

Only these requests, to the engine computer, when you press the knob (`probe.hpp`):

| Request | Why |
| --- | --- |
| OBD `01 00`, `01 20`, `01 40` | Which OBD values the engine computer lists as supported, including `0x52` |
| OBD `01 51` | Fuel type code |
| OBD `01 52` | Ethanol fuel % (SAE J1979: `A × 100 / 255`); repeated every 2 s when it answers, to compare with MHD |
| MHD `2C 88 01` | MHD+'s monitor block: a 38-byte `6C 88` answer with the tune's active ethanol % (0–100) in byte 17, as iDriveDeck reads it; repeated every 2 s when it answers (0.3.0, NBT Manager 0.45.0 or later). 0.2.0 asked `22 550D` here instead |
| UDS `22 F150`, `22 F101` | Identification, to find the engine computer's software for MHD's ethanol value |

The signed package allows the engine computer only, and reads only (`--bridge-diag 12:read+mhd-monitor`, bridge 1.24; `mhd-monitor` is exactly `2C 88 01`); NBT Manager refuses anything else before it leaves the head unit. No writes, fault-code reads or clears, tests or session changes. It does not read the VIN. An update's health check starts the program without opening diagnostics.

## On the car

Car stopped, ignition on or engine running. Open **MEthanol engine check** in App Manager and press the knob. The screen shows the route (the gateway through the MHD adapter, or the MOST tunnel), MHD's active ethanol and the OBD ethanol value if the engine computer answers them, the fuel type, and the start of the two identification answers. Every answer is also written in full to the NBT Manager log (`engine check:` lines). BACK leaves.

Try it twice: once with the MHD adapter in the OBD port and once without it, so the MOST tunnel is used.

## Build

```sh
make test                                   # desktop model tests
make qnx NBT_SDK_DIR=/path/to/sdk           # SDK 0ea6d572, toolchain 1.3.0
python3 /path/to/manager/tools/package.py @package.args --version 0.3.0 --sequence 3 \
  --compress none --key /path/to/private.pem --output meethprobe-0.3.0.nbt build/meethprobe
```

## Results on the car (2026-12-19, meethprobe 0.1.0)

2017 340i xDrive (F30, Gen1 B58, NBTevo_P18362I), NBT Manager 0.44, Dorch CAN flex fuel kit (Zeitronix ECA-CAN) with an MHD flex fuel tune. Car stopped, MHD Wi-Fi adapter in the OBD port. Four scans gave identical answers.

| Request | Answer | Meaning |
| --- | --- | --- |
| Route | MOST tunnel | The gateway route did not come up, even with the MHD adapter plugged in; NBT Manager fell back to the MOST diagnosis tunnel, which works. |
| `01 00` / `01 20` / `01 40` | `41 00 BE 3F A8 13` / `41 20 A0 07 B0 11` / `41 40 FE D0 84 11` | All three OBD support lists answer. |
| `01 51` | `41 51 01` | Fuel type: gasoline. |
| `01 52` | `7F 01 12` | Ethanol % is refused, and the `41-60` list does not mark it supported: MHD's flex fuel code does not publish ethanol through standard OBD. |
| `22 F150` | `62 F1 50 0F 24 28` | |
| `22 F101` | 68 bytes, 6 entries | Software list. Program (SWFL) `00003076` version `50 11 03`: software **`00003076501103`**, which matches `B58gen1/00003076501103.xdf` in [dmacpro91/BMW-XDFs](https://github.com/dmacpro91/BMW-XDFs). |

Full `22 F101` answer: `62 F1 01 01 01 00 06 26 11 18 8F 04 D2 01 00 00 00 10 00 00 01 00 00 30 74 03 13 0A 02 00 00 30 7D FF FF FF 06 00 00 30 75 00 01 20 08 00 00 30 76 50 11 03 0D 00 00 34 7E 50 11 04 05 00 00 27 42 00 91 06`. Read as BMW's software list: HWEL `00003074` 003.019.010, HWAP `0000307D`, BTLD `00003075` 000.001.032, SWFL `00003076` 080.017.003, class `0D` `0000347E` 080.017.004, CAFD `00002742` 000.145.006; header bytes `26 11 18` look like the last programming date (2026-11-18). This layout was read from memory of BMW's format, not checked against a specification.

## Still open: where the live ethanol value is

The engine computer holds MHD's live ethanol content (its CAN ECA settings are in the XDF for this software), but its memory address, size and scaling for `00003076501103` are not known. MHD's logger reads it (MHD's `UserChannels.xml` format describes a channel as an address, a size and a scaling), so MHD or the BMW-XDFs author may provide them. With them, the probe can define and read that value through the MOST tunnel with the `read` class (`2C` dynamic identifier, then `22`), each request within the tunnel's 16-byte limit, to compare with MHD before MEthanol uses it.

Other routes considered: a small CAN-to-Wi-Fi/Bluetooth adapter reading the ECA-CAN's own message and sending it to a native app through NBT Manager's `net` or `spp` channel (needs hardware and the ECA-CAN message format), or estimating the blend after each fill from the car's fuel level (no live reading).

## 0.2.0: BMW's own alcohol value

[iDriveDeck](https://github.com/inotbarnacle/iDriveDeck) (MIT) reads the tune's active ethanol with MHD+'s own monitor request `2C 88 01` (reply `6C 88`, 38 bytes, ethanol % in byte 17), which works on this car. NBT Manager's diagnostics policy cannot send it: the `read` class allows only `2C 01/02/03`, and every other request is refused on the head unit (status 2), whatever the package asks for. That would need a change in NBT Manager itself.

The live data app of [cauliflowermossgrape/idrive7-apps](https://github.com/cauliflowermossgrape/idrive7-apps) (`apps/live_data/useful.js`) reads "Ethanol in the fuel" from DID `550D`, with OBD `52` as its fallback. Its index (`builtin/sgbd_index.json`) maps this car's `22 F150` answer, `12 0F2428`, to `DME8FF_R`, whose description defines `550D` as `PROZENT_ALK_KRST`, "Prozent Alkohol im Kraftstoff", one unsigned byte × 0.39215686 %. A `22` read is in the `read` class and fits the MOST tunnel. Whether MHD's flex fuel code fills this BMW value is what 0.2.0 has to show on the car: compare its alcohol line with the ethanol % in MHD.

**Result on the car (2026-12-19, 0.2.0):** the engine computer refuses `22 550D` with `7F 22 31` (request out of range), through the MOST tunnel; the other answers are unchanged from 0.1.0. This Gen1 software does not have that identifier, so BMW's alcohol value is not a route on this car. What remains: MHD+'s `2C 88 01` monitor read, which works on the car but which NBT Manager's `read` class refuses (it would need NBT Manager to allow it), or `2C 02` with the ethanol variable's memory address for `00003076501103`, which is not known.

## 0.3.0: MHD's monitor block

NBT Manager 0.45.0 (bridge 1.24) added the diagnostics class `mhd-monitor` after [NBTFoundry/manager#15](https://github.com/NBTFoundry/manager/issues/15): exactly `2C 88 01`, nothing else. Packages need Manager 0.45.0's `tools/package.py` or later, and a car on an older Manager refuses the install. Through the MOST tunnel, NBT Manager accepts a positive answer starting `6C 88`; a unit without MHD+ answers `7F 2C`. 0.3.0 sends it after OBD `52` and shows byte 17 of the 38-byte answer on the second line; the log has every answer in full.

**Result on the car (2026-12-19, 0.3.0, NBT Manager 0.45 or later):** through the MOST tunnel, `2C 88 01` answers with a 38-byte `6C 88` block whose byte 17 reads **E10**, and the probe keeps reading it live every 2 s. The other answers are unchanged. Still to compare: the value against MHD's own ethanol reading, and after a fill that changes the blend.

MEthanol itself is an SDK module and cannot use the diagnostics channel; a live engine reading in MEthanol means building it as a native QNX program like this probe.
