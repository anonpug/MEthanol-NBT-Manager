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
| UDS `22 F150`, `22 F101` | Identification, to find the engine computer's software for MHD's ethanol value |

The signed package allows the engine computer only, and reads only (`--bridge-diag 12:read`); NBT Manager refuses anything else before it leaves the head unit. No writes, fault-code reads or clears, tests or session changes. It does not read the VIN. An update's health check starts the program without opening diagnostics.

## On the car

Car stopped, ignition on or engine running. Open **MEthanol engine check** in App Manager and press the knob. The screen shows the route (the gateway through the MHD adapter, or the MOST tunnel), the ethanol value if the engine computer answers, the fuel type, which OBD lists answered, and the start of the two identification answers. Every answer is also written in full to the NBT Manager log (`engine check:` lines). BACK leaves.

Try it twice: once with the MHD adapter in the OBD port and once without it, so the MOST tunnel is used.

## Build

```sh
make test                                   # desktop model tests
make qnx NBT_SDK_DIR=/path/to/sdk           # SDK 0ea6d572, toolchain 1.3.0
python3 /path/to/manager/tools/package.py @package.args --version 0.1.0 --sequence 1 \
  --compress none --key /path/to/private.pem --output meethprobe-0.1.0.nbt build/meethprobe
```
