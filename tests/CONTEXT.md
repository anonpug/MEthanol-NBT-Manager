# tests: tests on a computer

`make test` needs no SDK. `make test-ui` and `make check-lifecycle` need the SDK. `make test-asan` adds memory checks.

## What to read

| Job | Read |
| --- | --- |
| Blend math | test_math_regressions.c, test_blend_range.cpp, test_fill_correction.cpp |
| State and recipe rules | test_state_regressions.c, test_workspace.cpp |
| The pages and fills as a driver uses them | test_fuel_menu.cpp (very long: search) |
| Saved settings | test_preference_store.cpp, run_preference_store.sh |
| Start, show, BACK | test_lifecycle.py, refuse_swap.c |
| Package and permissions | test_package_contract.py |
| Screen pictures | render_gallery.cpp, render_gallery.sh, test_ui_regressions.cpp |

## Skip unless the job is about it

- fixtures/: settings saved by old versions, as bytes.

## Careful

- Never edit fixtures to make a test pass.
- Create build/ui before running build/test-fuel-menu with it.
