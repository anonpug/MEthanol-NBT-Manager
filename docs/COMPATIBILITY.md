# Compatibility

Which cars NBT Manager supports, what MEthanol was checked against for them, and what only a car can show. Reviewed 2026-12-21 against NBT Manager 0.51.0 and NBTFoundry's compatibility page. The app is built with SDK v0.29.2.

## Cars

| Head unit | Cars NBTFoundry lists | MEthanol package |
| --- | --- | --- |
| NBT Evo on ID6 (`NBTevo_…`, ARM, about 2016 to 2019) | BMW F20/F21, F22/F23, F30/F31/F34, F32/F33/F36, F15/F16, G30/G31, G11/G12, G01; MINI F54 to F60 with navigation; Toyota GR Supra A90; retrofits running ID6 | NBT Evo |
| Original NBT (`NBT_…`, Intel x86, about 2012 to 2016) | F-series 1 to 7 Series, X3 to X6, i3 and i8 with Navigation Professional. Beta in NBT Manager; use 0.50.3 or later | Original NBT |

NBT Manager doesn't support NBT Evo on the older ID4 menu, CIC, iDrive 7 or later, or the entry units, so neither does MEthanol.

## Checked off the car

- **Both programs** build and pass the native package check.
- **Screens:** no label is cut at 800×480, 1024×480, 1280×480, 1440×540 or 1920×720, in the BMW, MINI and Supra looks, with the unit set to English, Chinese or Japanese. The app's own text is English in every language.
- **Controllers:** NBT Manager turns both controller generations into the same key events. On the original NBT, OPTION goes to iDrive, so the settings open from **Custom**.
- **Tank sizes:** 1 US gal to 200 L, and the car's level is accepted up to 150 L.
- **Fuel level message:** only `tanklevel` is required. `range` and `reserve` may be missing, and a number the app doesn't know is ignored. A repeated field, text, a nested object or damaged JSON still makes the reading unusable.
- **Refused frames:** on both units, if the display refuses a frame, the app tries again every 250 ms and stops only after 40 refusals in a row (about 10 seconds). Before it reports ready it tries for about 2.5 seconds, inside NBT Manager's 5-second limit. SDK v0.29.2 ignores the display's answer, so the NBT Evo program reads `eglSwapBuffers`' result through the linker (`src/swap_result.c`), and the original NBT's posts each frame itself (`src/repaint.hpp`). Tested on a desktop window that refuses frames, not on a car.
- **Original NBT display:** the program exports `kdMain`, in case the unit's display library asks for it, and the package check requires it.

## Only a car can show

- **Refused frames:** whether a display ever refuses one (the reversing camera, for example), and that the app recovers.
- **Fuel level on a slope or while cornering:** that it doesn't settle 2 L or more above a lower settled level with no fuel added. That would make Auto E% wait 5 minutes for nothing, and Manual E% ask for Ethanol in tank again. The car's fuel message has whole liters, so 1 L up is its smallest step and is ignored.
- **Original NBT:** that the screen appears, the controller works, and fuel level and engine ethanol arrive. MEthanol has not been run on one.
- **Engine ethanol:** the MHD reading is confirmed on a Gen 1 B58 only. Compare other engines (N55, S55, N20, B48 and so on) with MHD's own display before relying on it. Without MHD, the app tries the engine's own ethanol value (BMW's, then OBD's) and says that it isn't MHD's. No car has been seen giving one yet, and an engine without an ethanol sensor could report a fixed, wrong number. The app shows it but makes no recipe from it: the driver sets Ethanol source to Manual and enters the tank's blend.
- **Fuel level:** that `tanklevel` is in liters and agrees with the gauge on each model, and that a car ever sends the shorter message above.
- **MINI and Supra:** how the app looks and handles in the car.

## Not offered

Touch input, imperial gallons, and app text in languages other than English.
