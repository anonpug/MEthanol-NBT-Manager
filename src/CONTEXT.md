# src: the app's code

`main.cpp` starts the program. `core/` is plain C: blend math and saved state.

## What to read

| Job | Read |
| --- | --- |
| Blend math | core/methanol_mix.c, core/methanol_mix.h |
| Recipe rules, fill tracking, fuel readings | core/methanol_state.c, then fuel_menu.hpp |
| Pages, knob, dashboard behavior | fuel_menu.hpp (search, do not read whole) |
| Correcting a pumped amount | fill_correction.hpp |
| Blend uncertainty | blend_range.hpp |
| Ethanol from the engine computer | engine_ethanol.hpp |
| Saved settings | preference_store.cpp, workspace.hpp, ../docs/preference-storage.md |
| Accent colors | theme.hpp |
| Phone page | phone_page.hpp |
| Car data wiring and diagnostics | app_ui.hpp |

## Skip unless the job is about it

- fuel_menu.hpp is about 4,500 lines: search for the function or page name.
- settings_ui.hpp, planner_ui.hpp, dashboard.hpp: also used by the desktop preview; check which build a change reaches.
- repaint.hpp, swap_result.c, input_wait.hpp, back_link.hpp, second_push.hpp: small fixes for display and input behavior.

## Careful

- Saved settings from older versions must still load.
- Do not undo the 1.0.3 fuel rules: a feed that starts over counts again after 5 minutes, and a refill needs a rise of 2 L.
