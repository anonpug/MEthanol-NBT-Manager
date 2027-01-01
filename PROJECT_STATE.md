# Project state

Updated 2027-01-01. Keep this short and current: replace old lines, do not add a log.

## Version

- 1.0.3, merged to main.
- NBTFoundry's community catalog has 1.0.2. 1.0.3 was submitted on 2027-01-01 and waits for their review: [pull request 50](https://github.com/NBTFoundry/community-apps/pull/50).
- Pull request 103 (README install text) is open.

## Decisions

- No recipe from an ethanol value the app cannot trust.
- A fuel feed that starts over counts again after 5 minutes.
- With manual ethanol, a refill needs a rise of 2 L.

## Done

- 1.0.3: eight bugs, including a second push on the menu entry changing the target.

## Known issues

- A fill of about 2 L or less without Start fill can be missed.
- "Pumped as shown?" left unanswered for 2 L of driving asks for Ethanol in tank.
- One nonsense fuel level from the car is used at once.
- Auto ethanol waits 5 minutes if a slope lifts the gauge by 2 L.

## Test results

- CI on main passed (portable, memory-error, UI and native builds) on 2027-01-01.
- 1.0.3 has not been tried in a car. Simulated tests only.

## Next steps

- Answer the maintainer's comments on pull request 50, if any. Nothing announces them here, so look there.
- In a car: docs/ON-CAR-VALIDATION.md, "What to try for 1.0.3".
