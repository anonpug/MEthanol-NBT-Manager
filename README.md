# MEthanol for iDrive 6

**Plan your next ethanol blend on your BMW’s screen.** Pick a target like E40 (40% ethanol) and see how much gasoline and flex fuel to add.

[Install from the NBT Manager phone app](#install) · [Releases](https://github.com/NBTFoundry/community-apps/releases) · [Changelog](CHANGELOG.md)

<img src="docs/assets/vehicle/dashboard-engine.png" alt="MEthanol on iDrive 6 showing the current ethanol percentage, target blend, and amounts of gasoline and flex fuel to add" width="960">

> **Not fully tested yet.** Recent versions have not had a full test in a car, and MEthanol has never been run on an original NBT. Check every recipe yourself before adding fuel, and please [open an issue](https://github.com/anonpug/MEthanol-NBT-Manager/issues) if anything goes wrong.

*Preview of the iDrive interface with example readings, not an in-car photo.*

**Plan** · Choose a target and how much of the tank you want to fill.

<img src="docs/assets/vehicle/plan-ready.png" alt="Plan settings for target blend, fill type, and tolerance" width="960">

<details>
<summary>See more screens: Tank, Pump fuel, Correct pumped amount, Blend uncertainty, Display, and History</summary>

**Tank** · Check the data sources, tank size, and units.

<img src="docs/assets/vehicle/tank-engine.png" alt="Tank settings with automatic ethanol and fuel level selected" width="960">

**Pump fuel** · Save the ethanol percentages for up to three stations, and turn on blend uncertainty if you want it.

<img src="docs/assets/vehicle/pump-fuel.png" alt="Pump fuel settings with a station selector, separate gasoline and flex fuel percentages, and Blend uncertainty set to Off" width="960">

**Correct pumped amount** · Pumped something else? Enter what went in and pick a way to finish.

<img src="docs/assets/vehicle/fix-review.png" alt="Plan page after entering 3.60 gallons of flex fuel, offering to fill to 15.00 gallons at E38.9, reach E40 at 14.47 gallons, or stop at E41.9" width="960">

**Blend uncertainty** · With pump ranges entered, see the blends a recipe could end at.

<img src="docs/assets/vehicle/range-held.png" alt="Plan page during a fill with an E40 target, showing Possible E38 to E42 as an estimate from the pump ranges" width="960">

**Display** · Pick an accent color and set your four target buttons.

<img src="docs/assets/vehicle/display.png" alt="Display settings showing accent choices and editable target buttons" width="960">

**History** · Review a recent plan and the ethanol percentage the engine reported afterward.

<img src="docs/assets/vehicle/history.png" alt="History with a planned E40 fill and an engine-reported E37" width="960">

</details>

## Install

MEthanol opens in **NBT Manager → App Manager**, not in BMW’s **My Vehicle** menu. Screens of 800×480 get a compact layout.

**Recommended: [NBT Manager 0.51.1](https://github.com/NBTFoundry/manager/releases/tag/v0.51.1) or newer.** In older versions, a first press on **Install** can be ignored. On the original NBT, 0.51.0 also shows a false *shim not loaded* message each time it opens. The minimum versions are below.

- **NBT Evo (iDrive 6):** needs NBT Manager 0.45.0 or newer. The fuel settings open with **OPTION**.
- **Original NBT (Intel x86), beta:** needs NBT Manager **0.50.3** or newer (its release notes fix app startup and App Manager navigation on that unit). Not yet tested on such a car. **OPTION** goes to iDrive there, so open the fuel settings by choosing **Custom** on the dashboard, and leave them with **BACK**.

**BACK** goes one step back, and on the dashboard one press closes the app. From NBT Manager 0.57, the number keys keep running your iDrive favorites while MEthanol is open.

MEthanol is in [NBTFoundry's community catalog](https://nbtfoundry.github.io/#app-methanol), which builds and signs it. You don't need a developer key or a downloaded file.

1. In the [NBT Manager phone app](https://github.com/NBTFoundry/mobile-app), turn on **More → Settings → Beta releases**. NBTFoundry still lists every MEthanol version as a beta.
2. With the car parked and paired, choose **MEthanol** on the **Apps** tab, install it, and approve it on iDrive.
3. Open **MEthanol** from **App Manager**. Enable car data and engine data if you want automatic readings. You can enter either value by hand instead.

**Have a 0.x beta installed?** Those were signed with another key, so the catalog version can't install over one. Write down your settings first, then uninstall the beta: that erases its settings and History. [How to move](docs/CATALOG.md#moving-from-a-developer-signed-beta).

To install a build of your own instead, [build and sign it with your developer key](docs/DEVELOPMENT.md#package-for-your-car). The [0.x betas](https://github.com/anonpug/MEthanol-NBT-Manager/releases) only install on cars that trust the key they were signed with.

**Use while parked.** Check your tank size, pump labels, and planned blend before adding fuel. Settings are saved in a file of their own for each settings format, so going back to an older build and changing settings there no longer erases them ([details](docs/preference-storage.md#going-back-from-100)). [Vehicle testing](docs/ON-CAR-VALIDATION.md#what-has-been-verified-on-a-car-2026-12-22) is still open.

## Plan a fill

1. Open the fuel settings (**OPTION** on NBT Evo; **Custom** on the dashboard on the original NBT). In **Tank**, confirm the tank size and check the current fuel level and ethanol reading. The default is **60 L (15.85 US gal)** for a U.S. 2017 BMW 340i xDrive sedan, not an automatic capacity reading. On a first run, or when the saved settings can't be used, no plan is shown until you press **Tank size** and **Max blend (tune)** to confirm them; settings are saved from then on, and a damaged settings file is kept aside as `methanol-settings-v16.damaged`. After an update from 0.5.0-beta.2 or older, whichever of the two still has its default is asked for once.
2. In **Pump fuel**, enter the ethanol percentage shown on each pump. **Gasoline pump** and **Flex fuel pump** start at E10 and E75, marked *confirm*; no recipe is shown until you have pressed and saved both, even if they are right. Each pump station asks for its own. On the dashboard, pick a target button or choose **Custom**. In **Plan**, choose **Full tank**, **Partial**, or **Minimum**.
3. Select **Start fill** to keep the recipe on screen while fueling; it needs a fuel level read just now and, with Auto E%, two engine readings in a row that agree (about 2 seconds). Select **Fill done** when finished (with a held recipe, it works even if the fuel level can't be read at that moment). The next recipe waits until the fuel level has settled at its new value (about 20 seconds) and, with MHD, until the E% has settled: it can swing well above or below the tank's blend while the new fuel mixes in. A reading at the plan's blend counts after 30 seconds, another steady one after 2 minutes (5 if it is far off). After a fill that should change the blend, the old E% doesn't count: drive until the reading moves, or set Ethanol source to Manual and enter it. If it still hasn't moved once about 4 L (1 gal) of that fill has been used, the fill didn't change the blend, and the reading counts after 5 steady minutes. If no fuel went in after all, open the fuel settings (as in step 1) and choose **Plan → No fuel added: plan again** to plan from the tank as it is. (While the level and E% haven't changed, the dashboard button still offers **Start fill** for the same recipe; it shows **No fuel** once that recipe no longer applies.)
4. **Pumped something else?** Keep the fill open and choose **Plan → Correct pumped amount**. Enter the total flex and gasoline pumped so far, from the pump displays, and pick one of the ways to finish: the planned total, the least extra fuel, or stop there. The dashboard then shows only what is still to add. Enter totals each time, not just the last bit.
5. **Always use Start fill and Fill done when you fuel.** With Auto E%, if the car's level rises by 2 L or more without them, recipes wait until the engine's E% has held steady for 5 minutes. That is a safeguard, not proof: the reading can stay at the old blend until you drive, so after an unlogged fill, drive until it has changed (or enter Ethanol in tank in Manual mode) before trusting a new recipe. A smaller top-up, or a level you type in by hand, isn't noticed. With Manual E%, a rise without Start fill already asks for a new Ethanol in tank.

## On your phone

The NBT Manager phone app can show MEthanol's readings and recipes: open the car, choose **MEthanol → Phone page**. It lists the current E%, fuel level, target, the recipe on the dashboard, and what your other target buttons would need. During a fill it shows how much has gone in.

It's view only: targets and fills are still set on iDrive. MEthanol has to be running on iDrive, and the phone reads new values about every 2 seconds. While iDrive shows another screen, NBT Manager pauses the app and the phone keeps its last page, so check the car's screen before pumping. NBT Manager lists it as **phone screen** when you approve the install.

## Features at a glance

- **Live readings or manual entry.** The car supplies fuel level. A supported MHD flex-fuel tune supplies its active E%, which is not an independent fuel test. Without MHD, the app looks for the engine's own ethanol value and shows it, but never makes a recipe from it, because an engine without a working ethanol sensor can report a fixed, wrong number: set **Ethanol source** to **Manual** and enter the tank's blend. Manual entry works on every car.
- **Saved setup.** Keep up to three pump profiles and four custom target buttons. US gallons and BMW Orange are the defaults; switch to liters or choose a different accent.
- **Mid-fill correction.** Overshot the flex, or a pump ran dry? Enter what went in and get what is still to add, within the tank size and Max blend. It relies on the amounts you enter; the car measures only the total.
- **Blend uncertainty (optional, off by default).** On the Pump fuel page, enter the lowest and highest ethanol content each pump may hold to see the blends a recipe could end at. A recipe that could end above Max blend is withheld. It is an estimate from your entries, not a measurement.
- **Fill progress and recent history.** See progress when iDrive reports the level rising. History keeps up to eight fills and can compare a planned blend with the engine’s reading. Pump suggestions are estimates; each applies only to the station that fill used, and only while its pump values are unchanged. They hold only if the pumps gave the planned amounts, because the car's fuel level measures the total, not the split. Verify the pump value before applying one.
- **Target limit.** `Max blend (tune)` caps the target you can select and the blend a plan ends at, including one the tolerance setting would move above it.

[Changelog](CHANGELOG.md) · [Build and test](docs/DEVELOPMENT.md) · [Compatibility](docs/COMPATIBILITY.md) · [Vehicle validation](docs/ON-CAR-VALIDATION.md) · [Credits](CREDITS.md) · [License](LICENSE) · [Disclaimer](DISCLAIMER.md)
