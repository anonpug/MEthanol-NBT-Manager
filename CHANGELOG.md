# Changelog

Release history for MEthanol for iDrive 6, newest first. For package hashes, build details, and what was tested on the car, see the [vehicle validation record](docs/ON-CAR-VALIDATION.md).

## 1.0.3

Eight bugs, found by reading the code again and by running thousands of simulated drives: fills with and without **Start fill**, restarts, a gauge that flickers, and car data that stops and starts over. Each has a test that fails on 1.0.2. Recipes are worked out as before, and the settings format is unchanged.

- **Pushing MEthanol's entry in iDrive twice no longer changes the target.** The second push reached the app once its page was up and pressed the first target button (E30). The same happened to a push made just as iDrive took the screen. A push now counts once the page has been there for half a second.
- **With ethanol entered by hand, a gauge that flickers by 1 L no longer asks for it again.** The car sends its fuel level in whole liters, so 1 L up is the gauge's smallest step. Held for 20 seconds, it was taken for fuel nobody logged, and **Ethanol in tank** had to be entered again: in 23 of 25 simulated tanks driven empty without any fill. It takes 2 L now, as with Auto, and none of them asks. (1 L was the rule since 0.4.0-beta.13.)
- **The fuel level counts again after the car's data starts over.** When NBT Manager is held up for a few seconds, it subscribes to the fuel level again and counts its messages from 1. If the level had changed meanwhile, it stayed *not confirmed*, with no recipe, until the app was closed and opened. It now counts once the new data has run for 5 minutes without starting over again, and the bottom line says so. This changes B16-01 (0.4.0-beta.17), which kept such a level out for good because an old message might be read again. NBT Manager deletes the old value before it subscribes again, so that can't happen.
- **A fill is noticed when the app is opened while pumping.** Without a settled level from before the fill, the fuel already in was taken as the tank's level, and a recipe could come from the old blend. A level that rises 2 L or more before it first settles now counts as a fill.
- **No fuel** is refused while the car shows 2 L or more above the lowest level since the plan, or above the first one since the app was opened.
- **The wait for a new ethanol reading ends after fuel was used and then added.** After a **Fill done** pressed by mistake, a drive and a real fill, a fill that didn't change the blend left *Waiting for ethanol* on for good. The reading now counts after 5 steady minutes, as after any fill nobody logged.
- **A fuel gauge that goes up by 1 L no longer starts that 5-minute wait again**, or ends History's check of the last fill. It takes 2 L now, as everywhere else with Auto.
- **The bottom line no longer says what is already over,** such as *Fill measured: waiting for new ethanol* beside the next recipe. It used to stay until the knob was turned.

Not tried in a car yet.

## 1.0.2

- **Newer app kit:** NBTFoundry SDK 0.29.2 and toolchain 1.6.0, from 0.22.0 and 1.4.0. On the original NBT it brings NBTFoundry's fixes for an app that closed when a call or the camera interrupted it, and for units whose display showed no picture.
- **A lost controller connection no longer counts as BACK.** If the link dropped while BACK was down, the app closed or went a page back. A press of any length still works as in 1.0.1.
- **A clearer dashboard:** the amounts under **ADD FUEL** and the tank capacity have more room, the buttons are taller, and the bottom line says that **BACK** closes the app. The fuel settings carry the same mark and name in the same place.

Recipes, readings and saved settings are unchanged. Not tried in a car yet.

## 1.0.1

- **One press of BACK is enough.** It closes the app from the dashboard and goes one step back in the fuel settings, however firmly it is pressed. A press longer than 0.4 seconds used to do nothing until it was held for 1.4.
- **The number keys keep running iDrive's favorites while the app is open.** Needs NBT Manager 0.57; on older versions they do nothing, as before.

Not tried in a car yet.

## 1.0.0

The first official release, for NBTFoundry's community catalog, for NBT Evo and the original NBT. **Not fully tested yet:** it has not had a full test in a car, and MEthanol has never been run on an original NBT. Please [open an issue](https://github.com/anonpug/MEthanol-NBT-Manager/issues) for any problem.

Changes since 0.5.0-beta.5, from NBTFoundry's review except for the new colors:

- **Both pump blends must be confirmed before a recipe.** A new install used the default E10 and E75 without asking. Now each pump station's **Gasoline pump** and **Flex fuel pump** must be entered or confirmed once (Pump fuel page).
- **The engine's own ethanol value no longer makes a recipe.** Without MHD, that value can be fixed and wrong on a car without a working ethanol sensor. It is still shown; set **Ethanol source** to **Manual** and enter the tank's blend to get a recipe. Nothing changes with MHD.
- **A plan held by an older version isn't used until its inputs are confirmed.** Updating with a plan held (after **Start fill**) could show amounts made from default pump blends, or from the engine's own ethanol value. It is now kept as *Old plan kept*, without amounts or **Fill done**. Confirm the pump blends as they were and it can be used again; enter another value, or press **Cancel held plan**, and it ends. A plan made with the engine's own ethanol value can only be cancelled.
- **Going back to a beta keeps that beta's settings.** This version saves to a new file, `methanol-settings-v16.bin`, reads 0.5.0-beta.5's once and never changes it ([going back to an older version](docs/preference-storage.md#going-back-from-100)).
- **New accent colors:** Electric Blue, Neon Green, Ultraviolet, Race Red and Racing Yellow replace the paler blue, green, lavender and rose. BMW Orange stays the default. A saved color becomes its replacement: lavender turns Ultraviolet and rose turns Race Red. NBT Manager's own **Accent color** setting shows orange again if it was lavender or rose.
- **New mark beside the name:** the app icon's orange tile with an E replaces the three slanted bars.

Installing:

- NBTFoundry builds and signs it, so no developer key is needed.
- It can't install over a 0.x beta, which has a different signing key. Uninstall the beta first; that erases its settings and History ([how to move](docs/CATALOG.md#moving-from-a-developer-signed-beta)).

## [0.5.0-beta.5](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.5.0-beta.5)

Package sequence: **41**. NBT Evo package SHA-256 `585d2dedd3b9b40372ed4cd3238d996d1e02419b96f162605c40b003f2f0faf0`; original NBT package SHA-256 `55154ae4538b5cc204b29270809af4fa655ec105d5c2b05021ce49f44a0b2376`. Not yet tested on the car.

- **Auto E% no longer waits forever after a fill that didn't change the blend.** If less fuel went in than planned, or the pump's fuel wasn't what its label said, the engine's E% may never move, and the dashboard kept saying *Drive, or set Manual*. Once about 4 L (1 gal) of the fill has been used, a reading that has held steady for 5 minutes now counts.
- **A corrected full tank can always be finished.** With the fuel level set to Manual, amounts rounded by the pump could add up to a few hundredths over Tank size, and **Fill done** answered *Tank not updated*.
- **Tank size can be raised while a held plan is paused for it.** When the car's level read higher than Tank size, the app said to check Tank size but wouldn't let it be changed. The held amounts stay as they are.
- **Faster response to the knob:** turns and presses are handled as they come.
- **Screens no longer keep an old message.** The dashboard could still say *Level still settling* when it was already waiting for the ethanol reading. The Tank page could name the wrong source for the engine's ethanol value. The correction review could miss that the car's level shows more fuel than was entered.
- **Five texts that were cut off** on 800x480 screens are shorter.

## [0.5.0-beta.4](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.5.0-beta.4)

Package sequence: **40**. NBT Evo package SHA-256 `710d81a573f6c1fa061b9b70bfe4d440474147c054cc1caca95f92fceb1ae341`; original NBT package SHA-256 `c26a940823f526b125bc7f6b76a0ce01aeff0c27bfa0bdd6b7c580634198cadb`. Not yet tested on the car.

- **No 30-second wait before the first recipe.** With Auto E%, the first recipe shows as soon as two engine readings in a row agree, about 2 seconds after the first one. A single odd reading still never makes a recipe. The waits after a fill, and after fuel added without **Start fill**, are unchanged.

## [0.5.0-beta.3](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.5.0-beta.3)

Package sequence: **39**. NBT Evo package SHA-256 `35658263824fe5f1a24633101bb26e02bbcd77ec4fe77d79117f9c9b65ca77ee`; original NBT package SHA-256 `a21ea7aea3c9887ea4c3096597baabcb496062aa1c5dcd5966bc32699f6c66ca`. Not yet tested on the car.

New: **mid-fill correction.** Pumped a different amount than the recipe said? While a fill is held, open **Plan → Correct pumped amount**, enter the total flex and gasoline pumped so far, and the app works out what is still to add to reach the target. It offers up to three ways to finish: keep the planned total, use the least extra fuel, or stop there. Each shows the final blend and the total, and nothing changes until you choose one.

- What you enter replaces the last entry; it is never added to it, and never to the car's own fuel level reading.
- If one of the fuels has run out, say so and only the other one is used. When the target can't be reached, the closest result is shown with its real blend.
- A finish that doesn't fit the tank or goes above Max blend isn't offered. **Stop here** always is once fuel was entered, marked when it is above Max blend.
- If the car's level has risen clearly more than the amounts entered, no recipe is shown until they are checked.
- The correction survives a restart. History marks such fills *adjusted* or *entered*, and no pump blend is suggested from them.

New: **blend uncertainty** (off unless you turn it on, on the **Pump fuel** page). Pumps rarely hold exactly what they post. Enter the lowest and highest ethanol content each pump may hold, and the dashboard, Plan page and phone page add the blends the recipe could end at, such as *Possible E38 to E42*.

- The recipe itself still uses the posted pump values. The range is an estimate from what you entered, with the tank's blend and the amounts taken as exact.
- Each station keeps its own ranges, also while it is off. Until both pumps have one, it says **Set pump ranges** instead of guessing.
- If the recipe could end above Max blend, it is withheld and says so. Target, pump values and limit are never changed for you.
- It follows a mid-fill correction. While a fill is held, it keeps the ranges the fill started with.

Fixes from the review of 0.5.0-beta.2 (B2-01 to B2-09). Not yet tested on the car.

What you'll notice after updating:

- **Tank size and Max blend may be asked for once.** Older versions could save the default 60 L tank and E100 limit without anyone confirming them. Whichever still has its default is asked for before the first recipe; a value you entered yourself is kept without asking, and so is everything else.
- **The first recipe waits for a steady E%.** With Auto E%, the first time after updating, or after switching Ethanol source or the engine value's source, the reading has to hold for 30 seconds. The settled blend is then remembered, so later starts with the same reading plan at once.
- **A forgotten Start fill is noticed with Auto E%.** If the car's level rises by 2 L or more without **Start fill**, recipes wait until the E% has held steady for 5 minutes, also when the fuel went in while the app was closed. Before, the app planned at once from the old E%.

Fixes:

- **One odd engine answer never makes a recipe** (B2-01). A reading 2 points or more off the settled blend is used only after about 4 seconds of matching answers; 4 points or more off starts the longer wait, as before.
- **MHD's E% comes back** (B2-03). If MHD refused the first request and the app fell back to the engine's own value, it now asks MHD again every 30 seconds and returns to its value.
- **Two ethanol sources are never compared** (B2-04). When the E% before a fill and the one after it come from different sources, History keeps the amount but doesn't mark the fill as checked, no pump blend is suggested from it, and the new reading must hold for 5 minutes. A fill 0.5.0-beta.2 was still checking ends unchecked, because its file doesn't say which source it used.
- **Refused frames on the NBT Evo** (B2-06). The app now reads the display's answer to each frame, tries again for about 10 seconds instead of closing, and tries for about 2.5 seconds at the start before it reports ready. On the original NBT each frame is sent once instead of twice.
- **A press acts only on what was lit on screen** (B2-08). Turning and pressing faster than the screen updates no longer picks a button or a setting you hadn't seen.
- **Phone page** (B2-07): next to a recipe it says that it stops updating while the car shows another screen. NBT Manager pauses the app then and keeps showing the last page; marking that page as old needs a change in NBT Manager.
- Settings move to `methanol-settings-v15.bin` (record `MEWF`). 0.5.0-beta.2's `methanol-settings-v13.bin` is read once and never written, so rolling back keeps its own settings.

## [0.5.0-beta.2](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.5.0-beta.2)

Package sequence: **38**. NBT Evo package SHA-256 `d383bc3fc542e03a17711badf96873413f21c0cf995b89512876b01cd6b48d13`; original NBT package SHA-256 `12e662cfc46474065362ff270c0634dc787114c36aa2258e788deb89f1b36b23`. Not yet tested on the car.

New:

- **Phone page (view only):** in the NBT Manager phone app, **MEthanol → Phone page** shows the current E%, fuel level, target, the dashboard's recipe, what your other target buttons would need, and how much has gone in during a fill. Nothing on it can change a plan. It adds one optional permission, listed as *phone screen* at install. Not yet tried on a car.

Fixes from a second review, made after the 0.5.0-beta.1 review fixes were merged:

- **First-run setup is saved:** confirming Tank size and Max blend without changing them said "Saved." but wrote nothing, so every launch asked again (also after a damaged save).
- **The next recipe waits for a settled E%:** while new fuel mixes in, the sensor can read far above or below the tank's blend (E55-60 on the way to E40) before it settles. With Auto E%, after a fill:
  - a reading within 1 point of the plan's blend counts after **30 seconds**, also when the fill was planned to keep the same blend (E40 into E40);
  - another steady reading counts after **2 minutes**, or **5 minutes** when it is 4 points or more off the blend expected, so a pause in a swing isn't taken for the result;
  - after a fill that should change the blend by 2 points or more, a reading still at the old E% never counts, however long it holds. Before, it counted after 2 minutes and could give a wrong next recipe, a wrong *Engine E..* in History and a wrong pump estimate. Drive until the reading moves, or enter Ethanol in tank (Manual);
  - if the reading later moves 4 points or more off the blend it settled at, recipes wait again until it is back or has held its new value for 5 minutes. Fuel added without **Start fill** can cause this too;
  - after a **Cancel** with fuel in, the blend can't be foreseen, so an unchanged steady reading still counts after 2 minutes.
- **A damaged settings file stays in place until its replacement is written:** a copy is kept as `methanol-settings-v13.damaged`. Before, a save that failed at that point (a full disk, say) let the next launch load an older version's settings without asking.
- The dashboard's footer updates when a fuel reading changes its message ("Fuel added since: waiting for ethanol.").
- **Original NBT:** the program now exports `kdMain`, which the unit's display library may ask for when the app starts. If the display refuses a frame, the app tries again for about 10 seconds instead of closing at the first one. Neither has been seen on a car.
- **Fuel level:** a reading without `range` or `reserve`, or with an extra number, is now used as long as `tanklevel` is valid.
- New [compatibility page](docs/COMPATIBILITY.md): supported cars, what was checked off the car, and what only a car can show.

Added since:

- **Ethanol from engines without MHD:** when the engine computer doesn't know MHD's request, the app asks for BMW's own ethanol value and then the standard OBD one, if the engine lists it. The dashboard and the Tank page say the value isn't MHD's. An answer of 0% or 100% is ignored, because an engine without an ethanol sensor can give either. Not yet seen working on a car: the 340i used for testing has neither value. With MHD nothing changes.
- **Permission:** the package now also asks to read engine data (`12:read+mhd-monitor`), still read only.
- **Checks:** the tests also run with memory-error detection, and each build is packaged with a throwaway key and read back by NBT Manager's own checker.
- Settings format unchanged (`methanol-settings-v13.bin`).

## [0.5.0-beta.1](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.5.0-beta.1)

Package sequence: **37**. NBT Evo package SHA-256 `7aabc2d82c0e112ee249482d65bb187082e77cf50c0ad3bd7237e76ed93c7ad2`; original NBT package SHA-256 `a4850b662007b2e1b9fa98bfbf3365766b06aa4068e8685164dadaf3272f70fe`. Two packages from one source and one app ID (`methanol`): the NBT Evo's, as before, and a new one for the original NBT. Not yet tested on the car.

- **The original NBT (Intel x86):** a second package, signed for the `qnx6.5-x86` platform. It's the same native program with the same features, including the live engine ethanol reading, built with `QNX_CPU=x86`. Its program needs only the unit's C, maths and socket libraries, because the original NBT opens its graphics libraries at run time and draws on the CPU. It hasn't been run on a real original NBT yet: whether the screen shows, and whether the engine reading works there, still need a parked test on such a car.
- **Fuel settings without OPTION:** on the original NBT, OPTION and MENU go to iDrive. There the dashboard says **CUSTOM: FUEL SETTINGS** and the page list says **BACK: dashboard**. **Custom** already opened the settings and BACK already left them. The NBT Evo keeps OPTION.
- **Smaller screens (800×480):** the dashboard and settings now fill the whole height with fonts sized for the narrower width, instead of shrinking the 1280×480 design with bands above and below. The 1280×480 layout is unchanged.
- **Tested off the car:** a new check renders every scene of the settings and dashboard tests at 800×480, 1280×480 and 1440×540, and fails if any text is cut short. Without the new layout it finds 253 cut labels at 800×480; with it, none at any size.
- **Build:** NBTFoundry SDK v0.22.0 (`c3399906`) and toolchain 1.4.0, from SDK 0.17.0 and toolchain 1.3.0. The package checker now checks each program against its CPU, so an ARM package can't carry an x86 program or the reverse.
- Settings format unchanged (`methanol-settings-v13.bin`).

## [0.4.0-beta.17](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.4.0-beta.17)

Package sequence: **36**. Package SHA-256 `6fe4a8320341d8bcbb45b8ed740fac8c0849660fc2ad562a97068e245dbc8de1`. Fixes from the 0.4.0-beta.16 review (B16-01 to B16-03). Not yet tested on the car.

- **A fuel level that can't be confirmed (B16-01):** when the car's fuel feed sends a level that contradicts the one in use and can't be placed (an old message seen again, a number that doesn't fit, a jump after NBT Manager started over), it is no longer accepted after a number of messages or a length of time: neither proves which run of NBT Manager sent it, and three replayed old readings could pass that test. It stays *Checking fuel level* (pump amounts hidden, **Start fill** waits) until the car's level agrees with the one in use again, or you set Fuel level to Manual and enter it. On the car, NBT Manager replaces its fuel value in place and clears it when it starts over, so this is not expected in normal use; if it shows while parked, setting Fuel level to Manual gets you going. While a fill waits, the dashboard now says *Checking fuel level* rather than *Waiting for fuel*.
- **Restart during a held plan (B16-02):** the lowest level while a plan is held is now saved, so after a restart, **Cancel** still ends an earlier fill's History check when fuel was used and added while the plan was held.
- **A brief low reading (B16-03):** with Manual ethanol, a lower fuel reading counts only once the next one doesn't bounce back above it, or it has held for 20 seconds. A one-second dip no longer asks for Ethanol in tank; a real fall followed by a refill still does. The message now says *Fuel level rose without Start fill* instead of claiming fuel was added.
- Settings format unchanged from beta.14 to beta.16 (`methanol-settings-v13.bin`); its saved level now also holds a held plan's low while a History check waits (Auto ethanol).

## [0.4.0-beta.16](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.4.0-beta.16)

Package sequence: **35**. Package SHA-256 `4c13e2753cc496d1178f76c0b10daf84a14aa7e2ff27b6562c009e46cd518af7`. Fixes from the 0.4.0-beta.15 review (B15-01 to B15-11). Not yet tested on the car.

- **Fuel level in doubt (B15-01, B15-02):** when the car's fuel feed sends a level that contradicts the one in use in a way that can't be placed (an old message seen again, a sequence number that doesn't fit, a jump after NBT Manager started over, a reading after a gap), the app now shows *Checking fuel level* in place of the pump amounts, and **Start fill** waits. Neither the old level nor the new one is planned with until at least three new messages with rising numbers agree on it over 10 seconds. One message reread, or two old ones, never counts. If the car sends only one new value and then nothing (parked), the app keeps waiting; switching Fuel level to Manual and entering it works meanwhile.
- **Manual ethanol and fuel nobody logged (B15-03, B15-07, B15-08, B15-09):**
  - Every fuel-level reading now lowers the level a refill is measured from, settled or not. So a refill started before the level settled, or right after a long slow fall, is caught (in the app and after a restart).
  - The level is watched while Auto ethanol is picked too, so switching Manual → Auto → Manual after a refill no longer brings the old value back. Restarting while Auto is on keeps that watch, unless a fill is waiting or being checked.
  - An ethanol value entered while the level is still settling belongs to the tank as it is then, and is no longer discarded when the level settles.
- **History after a restart or a second plan (B15-04, B15-05, B15-11):**
  - Fuel used before an unmeasured **Fill done** was seen is now saved, so after a restart a later refill isn't taken as that fill.
  - With Fuel level set to Manual while a check waits, the check keeps waiting for a typed-in level after a restart.
  - A drop and refill while a second plan was held, then **Cancel**, ends the earlier fill's check.
- **Messages (B15-06, B15-10):** a refill caught only by comparing with the level saved before a restart now says *Fuel level may have changed while the app was closed*. The saved level is kept up to 0.25 L below the real one (so a refill is never hidden), so after a restart a rise of about 0.75 L or more can already ask for Ethanol in tank, and a History check can end on a rise of about 0.25 L. *Fuel level rose* clears once a brief higher reading has passed.
- Settings format unchanged from beta.14 and beta.15 (`methanol-settings-v13.bin`); its saved level now also holds the post-**Fill done** low and, with Auto ethanol, the kept Manual value's low.

## [0.4.0-beta.15](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.4.0-beta.15)

Package sequence: **34**. Package SHA-256 `d2f05854abab0678458186ddca09f3fa13e6aa12073837e1adabbc4f925ffba5`. Fixes from the 0.4.0-beta.14 review (B14-01 to B14-04). Not yet tested on the car.

- **One stale fuel-level message left in the feed:** after NBT Manager restarts its feed, rereading the same message no longer counts as time. A level that contradicts the one in use counts only once *new* messages agreeing with it have spanned 10 seconds. Before, one old message that stayed in the feed for 10 seconds could plan more fuel than the tank had room for. A real new level still counts once its messages have spanned 10 seconds.
- **Closing the app before the first fuel level settled (Manual ethanol):** until a level settles, the lowest reading so far is saved as the level a restart compares with, so a refill made while the app was closed is caught even if the app closed within about 20 seconds of Manual ethanol being entered. If no level was read at all before closing, Ethanol in tank needs entering again after a restart (its last value is where the editor starts). Restarting during a held plan or a fill check is unchanged.
- **Pump amounts while the level is rising (Manual ethanol):** the dashboard and Plan page now show *Fuel level rose* in place of the pump amounts while a rise of 1 L or more is still settling, the same condition that makes **Start fill** wait. A brief higher reading brings the plan back without entering ethanol again.
- **Fewer saves while driving:** the saved fuel level now moves in 0.25 L steps and is always kept at or below the tracked level, so slow fuel use saves the settings about once per 0.25 L instead of on almost every reading, and a refill of 1 L or more after a restart is still caught.
- Settings format unchanged from beta.14 (`methanol-settings-v13.bin`), so rolling back to beta.14 keeps your settings.

## [0.4.0-beta.14](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.4.0-beta.14)

Package sequence: **33**. Package SHA-256 `1103f24c36e47f844e4c36c03bb6a7a1cf4f1581a2314bd896a93193ffaf0d89`. Fixes from the 0.4.0-beta.13 review (B13-01 to B13-03). Not yet tested on the car.

- **Delayed fuel-level messages after NBT Manager restarts its feed:** a level that contradicts the one in use now counts only once messages agreeing with it have stood for 10 seconds. Before, a second delayed message at the same old level counted as confirmation, so two stale messages could plan a fill bigger than the tank's free space. A genuine new level still counts after 10 seconds, whatever gaps its sequence numbers have.
- **A refill while the app was closed:** the app now saves the lowest settled fuel level it tracks. After a restart, a level above it (even exactly back at an earlier fill's level) is recognized as a refill: an earlier fill's History check ends instead of being verified with the new tank's blend, and no pump estimate is made from it. Settings from beta.13 don't have this level, so a pending check from beta.13 ends at the first level after updating.
- **Manual ethanol after an unplanned refill:**
  - While a rise of 1 L or more is still settling, **Start fill** waits (*Fuel level rose: wait for it to settle.*) instead of planning with the old Manual value. Once settled, Ethanol in tank needs entering again, as in beta.13.
  - After a restart, a level 1 L or more above the saved one is treated the same way. Settings from beta.13 have no saved level, so with Manual ethanol, Ethanol in tank needs entering once after updating.
  - Ordinary fuel use and brief higher readings still leave the Manual value in use. Auto ethanol is unchanged.
- **Settings:** saved to a new file, `methanol-settings-v13.bin` (record `MEWD`, the same layout with the saved level in its last word). beta.13's file is read once and never written, so rolling back keeps beta.13's own settings.

## [0.4.0-beta.13](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.4.0-beta.13)

Package sequence: **32**. Package SHA-256 `f8489749b516a03f039fe36a8200e2bac9cfe7543dfbe30293216360701b8ea6`. Fixes from the 0.4.0-beta.12 review (B12-01 to B12-19). Not yet tested on the car.

- **Fuel level after NBT Manager restarts its feed:** a level that contradicts the current one (0.5 L or more apart) counts only once it has stayed 10 seconds or a newer message confirms it, so an old level can't come back as the next sample. Levels that agree count at once, even with gaps in the sequence numbers, so a restarted feed no longer holds up History.
- **Fuel used, then a refill nobody planned:**
  - A refill after fuel was used stops History's check of the earlier fill, even after the new recipe is ready and also after an app restart. If the level dropped 2 L or more while the app was closed, the earlier fill's check ends, since a refill in between can't be ruled out.
  - After **Fill done**, if fuel is used before the fill shows on the gauge, a later rise is no longer taken as that fill. **No fuel** still works while the level stays low.
  - After switching Fuel level to Manual, History's check waits for a typed-in level. A typed-in level follows the same rules as the car's: 2 L or more below the fill ends **Pumped as shown?**, and a rise from the lowest level since is a refill of its own.
  - With Manual ethanol and the car's fuel level, a settled rise of 1 L or more without **Start fill** means the tank's blend may have changed: Ethanol in tank needs entering again, starting from the last value. (A refill while the app is closed isn't detected.)
- **Matching, to the milliliter:** the 0.2 L settling band and the fill's ±10% / 2 L match are compared to the milliliter, so the same fill matches whatever the level's decimals.
- **Messages:** **Done fueling** no longer says *Tank updated* while the blend is still unknown; it asks **Pumped as shown?** or says it is waiting for the new ethanol reading. *Fuel added since* clears once the wait for ethanol ends.
- **Pump estimates:** an estimate is applied only after it was on screen, for the station shown. None is offered when flex is less than a quarter of the fill, because the gasoline pump's blend then can't be told apart. Editing a station's pumps also clears an estimate set aside by a mistaken **Start**/**Done**.
- **Settings:** saved to a new file, `methanol-settings-v12.bin` (record `MEWC`). Settings from 0.4.0-beta.11 or beta.12 are read once and treated like beta.10's, so a Manual ethanol value needs entering once. Rolling back to beta.12 keeps beta.12's own settings.
- **Developer:** the native preflight finds the module note as Manager does (a PT_NOTE segment), not as text anywhere. The README's checklist link points to the current release. The Plan screenshot is refreshed, and docs/DEVELOPMENT.md describes how to regenerate the README screenshots.

## [0.4.0-beta.12](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.4.0-beta.12)

Package sequence: **31**. Package SHA-256 `7ab86c6f2cfdb5259d069c0503f6edca07bc4e968b3c4d9d4aa6ff6beea42e2d`. Fixes from the 0.4.0-beta.11 review (B11-01 to B11-15). Settings format unchanged from 0.4.0-beta.11. Not yet tested on the car.

- After NBT Manager restarts its fuel feed, a message that jumps back into the old feed's sequence numbers must stay in place 10 seconds before it counts, even if the app no longer remembers it.
- If fuel is used (the level settles 2 L lower) while **Pumped as shown?** is still unanswered, the question ends and Ethanol in tank has to be entered: a later refill can't be told from that fill.
- After fuel was used, a refill without a plan stops History's check of the earlier fill: its blend and station are no longer credited with the new fuel's reading.
- A mistaken **Start**/**Done** followed by **No fuel** brings back the earlier fill's pumps and split, so more fuel settling is still checked against the right plan.
- Settings from 0.4.0-beta.10: a verified fill stays closed, a pending ethanol wait uses the stricter 2-minute rule, a rise seen while a small plan was held is kept, and a Manual ethanol value has to be entered once.
- A new **Done fueling** waits, as **Start fill** does, while a sub-liter fill's level is still being watched; the *still settling* message clears when that wait ends.
- Every fuel-level threshold (0.5 L, 1 L, 2 L) is compared to the milliliter, whatever the decimals the car reports.
- A value in an editor is saved only after the editor has been on screen: two quick presses can't save a value you never saw.
- Display redraws when its save line changes (a retry that worked), also after leaving and coming back.
- Building with a space in the build folder's path now stops at once with a clear message for every target.

## [0.4.0-beta.11](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.4.0-beta.11)

Package sequence: **30**. Package SHA-256 `388f19fa71ba05a599cea8da9637e413ccf328b8a062965efa003c4c82968f01`. Fixes from the 0.4.0-beta.10 review (B10-01 to B10-19).

- **How long the app waits for the engine's blend after a fill (Auto ethanol), stated exactly** (unchanged by this release):
  - a steady reading within 1 point of the plan's blend counts after **30 seconds**;
  - a steady reading that has moved away from the blend before the fill (by half the planned change, 1 to 5 points) also counts after 30 seconds, as a fill that didn't go to plan;
  - any other steady reading (still near the old blend, or settings carried over from an older build with a blend pending) counts after **2 minutes**;
  - History's check of a matching fill counts the same steady run of readings, not a second wait after the 30 seconds: it verifies once that run has held for 2 minutes (so about 1½ minutes after the new recipe appears), with the car's fuel level read just now and settled.
- Settings move to `methanol-settings-v11.bin` (record `MEWB`). 0.4.0-beta.10's file (`methanol-settings-v10.bin`) and older ones are read once and never written, so rolling back keeps each build's own settings.
- An old fuel-level message from before NBT Manager started over stays recognized however many new ones arrive, so it can't make a stale level count at once.
- A restart keeps the stricter wait for settings from an older build, and a rise seen while a small plan was held.
- A Manual ethanol value from an older build's settings is only where the editor starts, also when Manual was already selected: enter it once.
- Ethanol in tank entered while the level is still settling after **Fill done** is the next fill's starting blend.
- Once fuel has been used after a fill (the level settles 2 L lower), that fill is closed: a later refill never changes its History amount. If **Pumped as shown?** is still open and fuel goes in without a plan, the question ends and the blend counts as unknown.
- History doesn't verify a fill, or suggest a pump blend, while the car's fuel level is missing, being re-checked after NBT Manager started over, or still settling.
- A Plan page row that wasn't drawn on screen (scrolled off) never acts on a press.
- A beta.9 fill confirmed with **Yes** just before updating still notices more fuel settling.
- A verified fill stays closed when you switch ethanol source.
- A plan of exactly 1.00 L is measured by the gauge like any larger fill (amounts compared to the milliliter).
- **Start fill** waits while a sub-liter fill's level is still being watched (about 20 seconds), so one rise can't count for two fills.
- Display (and any settings page) redraws once a failed save is retried successfully.
- A fill still short of its plan says *Less fuel than the plan*, and the message clears when the fill reaches the plan's amount.
- A held plan from older settings that rounds to 0.00 + 0.00 is released instead of offering **Fill done**.
- *Too small* now follows the two amounts as shown on screen (rounded as a pair).
- **No fuel** after a mistaken **Start**/**Done** brings back a finished pump-blend estimate.
- Building from a folder whose path contains a space now stops at once with a clear message.

## [0.4.0-beta.10](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.4.0-beta.10)

Package sequence: **29**. Package SHA-256 `3b55d6983ea06e743772e7b2318358bc87547a64e2f2050293c0f35d33b8b928`. Fixes from the 0.4.0-beta.9 review (B9-01 to B9-15).

- After a fill, a steady engine blend that the plan didn't expect now counts after **2 minutes** instead of 5 (the owner's choice). A blend matching the plan still counts after 30 seconds.
- Settings move to `methanol-settings-v10.bin` (record `MEWA`). Files from 0.4.0-beta.8 and beta.9 (`methanol-settings-v9.bin`) and older are read once and never written, so rolling back keeps each build's own settings.
- Settings carried over from an older build are treated with care: a Manual ethanol value saved while on Auto only sets where the editor starts, a blend left pending waits for 2 minutes of steady engine readings, and a verified History entry is never reopened or doubled.
- An ethanol value entered by hand after **No / not sure** is the next fill's starting blend; a rejected estimate never replaces it.
- A sub-liter plan whose fill the gauge saw as clearly larger is measured like any other fill, even if the level dips or briefly disappears before **Fill done**, or rises just after it.
- After NBT Manager restarts its fuel feed, an old message replayed once can no longer become the fuel level.
- History's blend check and pump suggestion wait while the car reports more fuel than Tank size.
- A mistaken Start/Done followed by **No fuel** keeps the earlier fill's watch, so more fuel arriving afterwards still updates History and asks for the new blend.
- A recipe whose amounts both round to 0.00 can't be held.
- A save that succeeds on retry clears the warning on the dashboard and on Display.
- A short fill's watch closes once fuel has been used, so a separate fill on another day is never counted as part of it.
- After a brief gauge blip the pump question is drawn again, and **Yes** acts only on a frame that showed the question with its amounts.
- A press right after leaving Settings acts only once the dashboard has been drawn again.
- A corrected fill amount is checked only with engine readings taken after the correction.
- A second late rise during an ethanol wait still settles and updates History.

## [0.4.0-beta.9](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.4.0-beta.9)

Package sequence: **28**. Package SHA-256 `30d43bc7b0dddaa65d224d922bc1f1d93b95b1d2f64709972aa801ce71616ee5`. Fixes from the 0.4.0-beta.8 follow-up review (B8-01 to B8-13).

- A settings file from 0.4.0-beta.7 or earlier, saved with Auto ethanol, no longer brings back its old Manual value as the tank's blend: Manual asks for a new entry (the old value stays where the editor starts). History and the other settings are kept.
- History's blend check and pump suggestion wait while the car reports more fuel than the fill measured, until that level settles.
- No new recipe is shown or held from the first higher reading after a fill (after **Yes**, during the check, or after a short stop) until it settles; the dashboard says *Level still settling*.
- A small plan (under 1 L) whose fill the gauge saw as clearly larger is measured like any other fill instead of being taken as planned.
- **Start fill** and the Plan page's fueling rows act only on what was on screen: amounts shown as dashes never count as shown, and a row built but not yet drawn waits for the next frame.
- **No fuel** after a mistaken Start and Done undoes it whole, including the checked fill's starting level, also after a restart.
- Several confirmed Manual fills in a row keep every earlier blend in mind: switching to Auto waits while the engine reads any of them, or anything between them.
- A fill that stops at more than one level on the way up is still the plan's fill once it settles there.
- A save the head unit didn't confirm is tried again a few times, and the app keeps saying so until one is confirmed.
- An old fuel-level message the app no longer remembers stands for 10 s before it can replace a newer level; a restarted level feed counts once it has run on.
- After a restart, a held plan stays paused until the car reports a level within Tank size.
- Shorter engine-refusal labels (**Ethanol refused** on the dashboard, *Update NBT Manager* on the Tank page) fit the screen.
- Test runner: `--only` with a name that matches no test now fails, and `make test-ui` checks that.

## [0.4.0-beta.8](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.4.0-beta.8)

Package sequence: **27**. Package SHA-256 `aba73258ff00da87090b92c68f0e3264435313c4395b0a7453e4847700d5500d`. Fixes from the merge #53 worker handoff (M53-01 to M53-22).

- A Manual ethanol value from before a fill stays only where its editor starts, also after a restart, a **Cancel** with fuel reported, or a trip to Auto and back. It shows as **--**, not as the tank's blend, and the Tank page shows *Enter new (was E10)*.
- **No fuel** brings back everything an earlier fill was still waiting for, including the blend it should reach, and a second confirmed Manual fill replaces the first fill's expected blend.
- A second **Fill done** never brings back a plan held again after a new blend contradicted it.
- **Start fill**, and **Fill done** without a held plan, need a fuel level read just now, from the dashboard and from the Plan page, and act only on the amounts on screen there (a held plan can finish while the level is missing; the fill is measured once it's back). **Start fill** keeps exactly the split shown, and a recipe shown as ready is one it holds (near Max blend, the rounded amounts are checked first).
- More fuel settling in later, during the blend check, after **Yes**, or after a stop on the way, counts as part of the same fill. A fill that reaches the plan's amount after a pause is checked as usual, and a fill whose amount changed is never verified from a pump split that can't explain it.
- A corrected amount is saved once it settles, a level entered by hand after **Cancel** ends the earlier check, and a restart while History checks a fill keeps that fill's starting level.
- A **Cancel** never rewrites an earlier, finished History entry.
- Switching Fuel level to Manual and back can't let **Yes** skip a reported rise.
- A Tank size conflict clears only on a level read just now: an old repeated message after an outage no longer clears it, and a restarted level feed clears it once it has run on.
- The **No fuel** warning counts as seen only when the screen with it was drawn.
- A failed settings save is tried again a few times, and a restored last plan needs the engine's blend to match before it can be held again.
- The pump question and press messages fit the 1280×480 screen: **Pumped as shown?** with *Flex 7.32 + gas 3.25 gal* on the dashboard and *7.32 + 3.25 gal* on the Plan page; in other units it asks **Pumped about this?**.
- Settings are saved as `methanol-settings-v9.bin` (record `MEW9`); beta.5 to beta.7's file is read once and never written, so rolling back keeps that build's own settings.

## [0.4.0-beta.7](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.4.0-beta.7)

Package sequence: **26**. Package SHA-256 `eeb44f10cb2b4e8adf74f6e1b7d134d0b1593f6b47731d875880ebb94920e0f2`. Fixes from the 0.4.0-beta.6 worker handoff (B6-01 to B6-18).

- A Manual ethanol value from before a fill is only where the editor starts: it isn't used to plan until you enter a new value or answer **Yes, pumped as shown**.
- A second **Fill done** or **Cancel** keeps the first fill's unresolved Auto blend check, and switching Manual to Auto after **Cancel** still waits for the engine's new blend.
- **Yes, pumped as shown** waits while the fuel level is arriving, unreadable or higher than measured. More fuel settling in later updates the amount added; if the plan's split can't explain it, the blend is unknown and no pump change is suggested.
- Fill actions count only a fuel level read just now: a stale or screened reading no longer authorizes **No fuel**, **Cancel** or holding the last plan again. An old repeated message can't clear a Tank size conflict.
- **No fuel** after reported fuel needs its warning to have been on screen before the second press, on the Plan page as well as the dashboard.
- A steady new blend seen while the last plan is held again stops **Cancel** bringing it back, also after a failed engine read or a restart.
- A long pause without reading the fuel level restarts the 20-second settle.
- A held plan keeps exactly the amounts shown across a restart, and a small plan that could be held stays held. A plan released for another reason no longer says it was over Max blend.
- Pump amounts shown in other units after a fill are marked **About**.
- **Start fill** holds only the amounts on screen: if they changed since they were drawn, the first press shows the new amounts.
- A brief fuel-level outage and **Cancel** no longer end an earlier fill's blend check.
- The fill check and pump suggestions consider every split the pumps can make, including only one pump, so a fill near a limit isn't rejected and no wrong station change is suggested.
- An open History page redraws when the amount added is corrected.
- The pump-check button and amounts are shorter, to fit the 1280×480 screen (**Yes**; *Flex 7.32 + gas 3.25 gal*).
- The desktop preview builds again, and the README describes the **No fuel** route as it works.

## [0.4.0-beta.6](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.4.0-beta.6)

Package sequence: **25**. Package SHA-256 `dbc0be3e5a2607a5972874da62c6cc0f88160950f20d85f6561337a03d86ed6c`. Fixes from the 0.4.0-beta.5 worker handoff.

- The fueling button acts only on what was on screen: a press queued in the same batch as one that changed it waits for the next frame, and a change of its label redraws the dashboard.
- **Pumped as shown?** keeps its own amounts (in the units shown now) through a target change, a restart and a switch to Auto and back; an unanswered or declined question still stands. More fuel settling in after it ends the question, and the blend is unknown.
- A steady new blend after **Fill done** stops the last plan for good, also after a failed engine read or a restart.
- Reported fuel is kept after **Cancel** and across a restart, also during a second held plan, and when an old plan from 0.4.0-beta.4 can't be restored. **Cancel** during a failed fuel-level read waits for the level. A **Manual** fuel level entered after it settles the amount.
- An old fuel-level message being screened pauses the 20-second settle, and an outage no longer forgets the messages already seen.
- A fuel level read well just now is a value for **Manual**, however long it has been unchanged.
- **Use closest reachable blend** is offered when the recipe can't be pumped as shown.
- The pump-check help is shorter, so it fits the screen.
- Under 1 L with Manual ethanol, **Fill done** counts as pumping the amounts shown, and the message says the blend is an estimate.

## [0.4.0-beta.5](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.4.0-beta.5)

Package sequence: **24**. Package SHA-256 `082314cd6958f69eb8216c3cc3d20cf09da3c158e0e9dbc38a15c19edc31be13`. Fixes from the 0.4.0-beta.4 worker handoff.

- **Manual ethanol with the car's fuel level:** after a fill whose amount matched, the app asks **Did you pump these amounts?** and shows the two pump amounts. **Yes, pumped as shown** carries the planned blend forward as an estimate; **No / not sure** leaves the blend unknown until you enter it. The car's gauge sees only the total, not each pump. Auto ethanol is unchanged.
- Fuel reported while a plan is held is remembered, also across a restart, so a dip back to the old level never brings the old recipe back.
- A held or last plan restored after a restart keeps its pump blends, so it's checked against units and Max blend the same way.
- After **Cancel** with fuel reported, the app waits for the level to settle before planning (or press **No fuel**), and an earlier fill's unfinished blend check ends unverified.
- The blend after a fill counts only from engine readings taken after the fill was measured. Switching from Manual to Auto after a Manual fill waits for the engine's new blend. A steady new blend stops the last plan from being held again.
- The fueling button does only what it showed: if the readings changed it since it was drawn, the first press shows the new label instead. **No fuel** after reported fuel needs a second press.
- A failed fuel-level read restarts the 20-second settle; gauge noise of a few hundredths no longer does.
- A Manual ethanol entered after **Fill done** stands when the amount differs from the plan.
- A busy engine (or another tester on the gateway) keeps the last reading until it expires on its own age.
- **Use closest reachable blend** only picks a blend whose amounts can be pumped as shown.
- A car fuel level read long ago is only a starting point for Manual: turn before it counts.
- The pump-check help shows the amounts as the dashboard does.
- Settings move to `methanol-settings-v8.bin`, so rolling back to 0.4.0-beta.4 can't erase them.

## [0.4.0-beta.4](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.4.0-beta.4)

Package sequence: **23**. Fixes from three reviews of 0.4.0-beta.3 and of the fixes that followed.

- After **Fill done**, the last plan is shown read only once the fuel level has moved, is missing, or is more than Tank size. **Start fill** never holds it again then, and **No fuel** is refused until the level is usable and hasn't risen.
- A plan saved by 0.4.0-beta.2 that ends above **Max blend** is released when the app starts. Any wait for that fill is kept.
- After a fill, the engine's new blend counts only once it has held for 30 seconds. A single odd reading no longer ends the wait. The wait always ends while the engine answers: a steady blend within 1 point of the plan's counts after 30 seconds, and any steady blend counts after 5 minutes, so an unchanged blend (E40 to E40) or a weaker pump no longer leaves Auto waiting.
- A fill counts only once the fuel level has held for 20 seconds without a gap in the car's data. A lower level, or **Cancel** after fuel went in, is no longer taken as "no fuel added".
- The car's fuel level measures the total that went in, not which pump it came from. History shows that measured total when the fill doesn't match the plan. A pump estimate is offered only if no split of that total explains the engine's reading, and only for the station the fill used (never for a check saved by 0.4.0-beta.2).
- An Ethanol in tank value entered after **Fill done** is never replaced by the plan's. Switching the ethanol source re-checks what a fill still waiting needs.
- A fill too small for the car's gauge (under 1 L) is completed by **Fill done**. A recipe too small to pump accurately is no longer shown.
- **Minimum** fill works for low targets near E0. Switching to Manual ends an unfinished check against the engine, so History no longer stays on "Checking". A settings page's footer updates when the sources change. **Use closest reachable blend** is hidden while a fill is still waiting, and the no-room message depends on the fill type.
- A pump estimate ends once its pump is edited, even if the edit is later undone. A failed engine read restarts the blend check.
- Settings are saved in a new file, `methanol-settings.bin` (format `MEW7`). Settings from earlier builds still load, and going back to an older build no longer erases newer settings.
- After **Cancel** with fuel already in, the footer says *Fuel went in before Cancel: check ethanol* instead of *Fill didn't match the plan*.
- A recipe too small to pump says *Choose another target* in Full and Minimum, which have no Fill amount.
- A busy answer from the engine computer (MHD's own logger asking at the same time, say) no longer restarts the 2-minute blend check or the 30-second wait.
- Settings from 0.4.0-beta.2 with a blend check underway keep saving after another fill. Before, every later save failed silently while still saying *Saved*. A setting that can't be written now always says it wasn't saved.
- Changing **Units** while a plan is held is refused when the held amounts, rounded in the other unit, would end above **Max blend** or off the plan. A held or last plan restored at launch gets the same check.
- Once the car has reported more fuel since **Start fill**, the old plan is never held again, even if a later reading dips back or the level goes missing. **Cancel** while the car's level is missing waits for the new blend instead of planning from the old one.
- An older fuel message seen again has to stay in place for 10 seconds in a row before it can replace a newer level. A newer reading in between restarts that time.
- An Ethanol in tank value entered after **Fill done** survives holding the last plan again and a restart.
- The pump estimate after a blend check holds only if the pumps gave the planned amounts, because the car's level measures the total, not the split. The Pump fuel page now says so, and the row reads *Pumped as planned? Flex E69*.

Release files: `MEthanol-0.4.0-beta.4.nbt` and `SHA256SUMS.txt`. Package SHA-256: `dc6c7b903e8bb7476e40cf6eb8f94a2e72532959eb702b590da3854882ec2f24`.

## [0.4.0-beta.3](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.4.0-beta.3)

Package sequence: **22**.

- **Max blend (tune)** now caps the blend a plan ends at, including one the tolerance setting would move above it.
- After **Fill done**, a new target or station no longer offers a recipe from an unchanged fuel level. The app waits until the level settles at a new value, or until you press **No fuel** (*No fuel added: plan again* on the Plan page). A fill counts once the level has held for about 20 seconds.
- Pump suggestions apply only to the station the fill used, impossible estimates are no longer offered, and the blend check needs a continuous run of fresh engine readings.
- A blend check set aside by a mistaken Start/Done survives a restart. History shows the measured amount for a fill that didn't match the plan.
- Rejected edits no longer change the plan, and History and Pump fuel update when a check finishes.
- Settings format `MEW6`. Settings from earlier builds load; a pump suggestion saved by 0.4.0-beta.2 is dropped. Don't change settings on an older build after going back to it.

Release files: `MEthanol-0.4.0-beta.3.nbt` and `SHA256SUMS.txt`. Package SHA-256: `b25a34bfe2ffe7d0ae838f283721b822834ee733f042636d6dbd46033e596e7a`.

## [0.4.0-beta.2](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.4.0-beta.2)

Package sequence: **21**.

- Changing pump stations after **Fill done** now updates the recipe for the selected station’s pumps.
- A mistaken Start/Done can preserve an earlier blend check when the app stays open and the fuel level later shows that nothing was added.

Release files: `MEthanol-0.4.0-beta.2.nbt` and `SHA256SUMS.txt`. Package SHA-256: `db1d4771c442ad5f84c5e817e42721cd22cc2d46aa558da77dab95340d8dbba8`.

## [0.4.0-beta.1](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.4.0-beta.1)

Package sequence: **20**.

- Added four editable target buttons, a **Max blend (tune)** target limit, three saved pump stations, and History for up to eight fills.
- Added a fuel-level progress indicator and a post-fill check that compares engine-reported E% with the plan and can suggest a flex-pump estimate.
- Reduced the package size. Existing 0.3.0 settings can be read by the new settings format.

## [0.3.0-beta.13](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.3.0-beta.13)

Package sequence: **19**.

- a target picked in the same instant the car's new fuel level arrives waits for that level, so a real fill is still checked.

## [0.3.0-beta.12](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.3.0-beta.12)

Package sequence: **18**.

- after a Start fill and Fill done with no fuel added, picking another preset or % plans again from the tank as it is, and shows why if the new target can't be reached, instead of *Waiting for fuel*.

## [0.3.0-beta.11](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.3.0-beta.11)

Package sequence: **17**.

- pressing the target you already have (the same preset, or Custom without turning) keeps the **Last plan**; only a real change drops it.

## [0.3.0-beta.10](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.3.0-beta.10)

Package sequence: **16**.

- a wait restored after a restart that then ends on its own is saved, so a later launch never checks the same fill again.

## [0.3.0-beta.9](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.3.0-beta.9)

Package sequence: **15**.

- after **Fill done** the last plan stays on screen until the fuel level changes, and **Start fill** holds it again; a Fill done with no fuel added no longer gets stuck; everything is kept across restarts, including a held plan, the after-fill waits and a hand-entered Fuel in tank (settings record `MEW4`); **Custom** opens Target blend without editing it.

## [0.3.0-beta.8](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.3.0-beta.8)

Package sequence: **14**.

- after **Fill done** the next plan waits for a new fuel level and, with Auto ethanol, for the engine's new blend; an interrupted fill isn't recorded as the planned blend; presses never act on a level that just arrived; Manual ethanol keeps your last entry; no button stays outlined for the target.

## [0.3.0-beta.7](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.3.0-beta.7)

Package sequence: **13**.

- a held plan pauses at once when the car reports more fuel than Tank size, showing *Check Tank size* instead of the amounts; after **Fill done** the app waits for a new fuel level from the car before offering another plan; **Start fueling** lands on **Done fueling**; the Display page's save line clears once nothing is left unsaved.

## [0.3.0-beta.6](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.3.0-beta.6)

Package sequence: **12**.

- fixes from a six-reviewer pass. **Fill done** refuses a car reading above Tank size; tank entries wait while a plan is held; a fuel reading can no longer move the highlighted Plan row onto another action; the first fuel reading is never left off screen; *Saved.* only when the head unit holds the value; the engine help names the right fix.

## [0.3.0-beta.5](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.3.0-beta.5)

Package sequence: **11**.

- when there is nothing to add, the ADD FUEL panel says why (for example *Tank is full* or *Target out of reach*) and where to fix it, instead of showing dashes.

## [0.3.0-beta.4](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.3.0-beta.4)

Package sequence: **10**.

- the dashboard footer warns when a change made there couldn't be saved, and *No plan to hold yet.* clears once a plan is ready.

## [0.3.0-beta.3](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.3.0-beta.3)

Package sequence: **9**.

- the dashboard's E85 button is now a fueling button. **Start fill** holds the plan at the pump and **Fill done** updates the tank afterwards, without opening the settings.

## [0.3.0-beta.2](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.3.0-beta.2)

Package sequence: **8**.

- **Start fueling: hold plan** keeps the amounts fixed while the tank fills, with **Done fueling** and **Cancel held plan** always available. Ethanol in tank no longer blinks to "--". Saved settings that can't be read are left untouched, and an unsaved change says so. Pressing a value without turning keeps it exactly.

## [0.3.0-beta.1](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.3.0-beta.1)

Package sequence: **7**.

- Added a live ethanol reading from a supported MHD flex-fuel tune, moved the vehicle build to a native program, and added the app icon.
- The release introduced the optional, read-only MHD monitor permission through NBT Manager 0.45.0 or newer. Automatic fuel level uses the optional iDrive fuel feed.

## [0.2.0-beta.4](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.2.0-beta.4)

Package sequence: **6**.

- Removed the in-app Park and speed checks; the planner is intended for use while stopped.

## [0.2.0-beta.3](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.2.0-beta.3)

Package sequence: **5**.

- Settings kept between launches; the dashboard updates by itself when the car's fuel level changes.

## [0.2.0-beta.2](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.2.0-beta.2)

Package sequence: **4**.

- Four-page Fuel Settings menu; fuel level read from the car.

## [0.2.0-beta.1](https://github.com/anonpug/MEthanol-NBT-Manager/releases/tag/v0.2.0-beta.1)

Package sequence: **3**.

- Manual fuel planner, editable at any time.

## Early smoke builds

- **0.1.0-smoke.2** (sequence 2): verified short BACK navigation in the locked smoke build.
- **0.1.0-smoke.1** (sequence 1): initial locked vehicle launch check.

See the [early vehicle validation record](docs/ON-CAR-VALIDATION.md#locked-navigation-update).
