# On-car MEthanol validation

## Confirmed on 2026-12-18

- Vehicle: 2017 BMW 340i xDrive sedan, NBT Evo ID6 `NBTevo_P18362I`, standard iDrive controller.
- The owner reported NBT Manager 0.42.0 installed and M Apps still working.
- Owner-signed `methanol` version `0.1.0-smoke.1`, sequence 1, was installed and launched through App Manager. The photographed dashboard showed the expected locked controls and blank fuel readings. No photo, personal identifiers or keys are stored in this repository.
- Source `68cfdaa889746a9d723557ce7afded9fcb3600d1` produced the matching checked ARM module, SHA-256 `2bbc30329e682a9f5cf8e84e729c4221e1bccfcb0d2c26c649e772faa8830425`.
- The owner reported that holding BACK returned to App Manager and tapping BACK again returned to iDrive. Tapping BACK inside the locked dashboard did nothing. Accent changes, warning/camera preemption, restart behavior and planner features are not confirmed.

## Planner release gates

1. **Navigation:** A single BACK from the dashboard exits to App Manager. In settings a single BACK cancels the in-progress edit or navigates up one level. Preserve the escape hold, no invisible input after preemption, and no input or app data mutation in the Manager's update health check.
2. **Manual data first:** Never instantiate the simulated preview as a vehicle session. Fresh installs have blank fuel level, ethanol and pump composition until the driver enters and confirms their sources. No assumed tank size or synthetic chart points. Preserve the dashboard proportions, gallons by default, selectable liters and BMW orange.
3. **Editor context:** Explicit trusted foreground, independent fresh Park and exact-zero speed, and immediate revoke on camera/PDC, focus loss, malformed observations, stale data or a clock discontinuity. Validate before each mutation and final confirmation. Discard staged edits and reacquire evidence after loss; a Manager SHOW request alone is not proof of focus. Never classify a driving observation by rounding it to zero.
4. **Preferences:** Keep app-local state under Manager's documented private data directory. No writes in the update health check. A missing or invalid preference record is not a saved fuel confirmation. Do not persist a stationary grant or resurrect an approved plan after restart.
5. **On-car validation:** First test no-edit behavior, open/close/reopen and focus behavior while stationary. Test negative, contradictory, timeout and resumption cases off-car or on a properly isolated bench. Do not ask the driver to move the car for a test. Only consider a functional candidate when the producer semantics and safety evidence are confirmed; roll back or uninstall if the candidate behaves unexpectedly.

## Evidence required before connecting the editor gate

[Manager 0.42.0's bridge](https://github.com/NBTFoundry/manager/blob/v0.42.0/docs/app-bridge.md) documents scoped, read-only car-data access. A subscribed latest value and its bridge sequence do not by themselves prove the producer time or continuous validity of the sensor value. A named gear field is not evidence of its raw Park encoding on this firmware. An internal diagnostic or phone guard is not an app entitlement. Do not use an internal guard, inferred raw code, or a poll timestamp to feed the editor gate.

Automatic tank size, live trends and post-fill verification remain separate tasks. See [capacity evidence](CAPACITY.md).

## Negative acceptance cases

- Check no foreground, a single proof, replay/future timestamps, clock failure, expired age/skew, provider restarts, tiny nonzero speed and disconnected controller. Assert no apply, no actionable quantities, no revived authorization.
- Open a draft, begin verification or finish a calculation, then revoke focus or stationary evidence. Clear the entire active session even if revoke and reacquire arrive in the same event batch. Reject the old input queue before translating operator actions. Require controls to be released, a newly rendered page and a new press against that page.
- A fresh file cannot silently approve the core defaults for fuel composition. Require the driver to explicitly select or enter both composition values, see them before approval and reapprove whenever a relevant value changes. A restored PLANNED/MATCHED record may not resume verification or serve as a recipe.
- Interrupt preference writes. Missing/invalid records must leave the app locked and avoid partially restored settings. Keep update health checks data-read-only and free of vehicle subscriptions, queued user actions and persistence.
- On a parked car, exercise launch, short BACK, held BACK, controller release/reopen, native MENU and any available camera button that works in Park. Do not shift or drive for tests. See [the exact-version bridge evidence and gaps](STATIONARY-BRIDGE.md).

## Locked navigation update

`0.1.0-smoke.2` (sequence 2) updates the installed `methanol` package in place with the same owner-controlled signer and the same capabilities. It exits on both short and held BACK. Controller datagrams were replayed off-car through the real SDK decoder, including a held startup button that must not count, normal locked input that must not exit, and clean lease release. The prior build failed the short-tap negative control. The portable test suites and ARM ABI 1.1 checks passed.

- Source for this signed dashboard-only update: `9cf4cbdd9f6e2ff5e94abf41d7a9bdb26ae6c7a9`.
- ARM module SHA-256: `492bcefd3e0364ae6253bc8b20769062af85badd1f4150d5602dbff546f2d7d5`.
- Signed package SHA-256: `aa8aec2d875fcf14b7a4ccf35368c66308c1d9a690647b36db05e69d52937321`.
- The owner signed locally with a key that stayed on their computer. We validated the signed manifest and module bytes. Physical short BACK is not confirmed yet. The update does not enable fuel controls, read vehicle signals or change Manager itself.
- Keep the previous owner-signed app package. Manager's update health check tests launch health, not physical controller behavior. Do not interpret app update recovery as a full head-unit recovery guarantee.

The [preference storage adapter](preference-storage.md) is a separately tested source-only candidate. It is not in the signed update, retains no live edit authority, and has not been exercised on the head unit.

## Parked transport check: confirmed on 2026-12-18

On the same head unit and Manager 0.42.0, the separate owner-signed [Parked Check](../probes/parked/README.md) ran successfully. The owner shared the coarse output, not the raw data:

| Scoped property | Parsed observation | Manager sequence |
| --- | --- | --- |
| `driving.gear` | Numeric token, unmapped | Advanced |
| `driving.speedActual` | Zero token | Advanced |

This is positive evidence for field delivery and accepted value shapes on the tested setup; it is not an authoritative Park or standstill reading. As noted in [the stationary bridge evidence](STATIONARY-BRIDGE.md), Manager can advance the sequence after repeating a cached value. Neither upstream measurement time nor the gear value or mapping was captured. No deliberate gear change or moving-car test was requested. Leave the editor locked. The next engineering work is to establish a documented, fresh stationary-context source, not to repeat this transport check.

Probe source `f9fe25c8c1f6358f8bf5122d1dfa25eabf366665`; module SHA-256 `d4c75a2c007121c366a29852a3d9f6da20dd704ada2b5f7e3523604fbd7cc521`; signed probe SHA-256 `13aeb8e5aa32dc0bd1e3354101d241c6e5198a9687a07db0b031f3938c0c90af`.
