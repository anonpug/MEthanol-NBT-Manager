# Stationary editor context for MEthanol

## What Manager 0.42.0 actually provides

The four relevant, read-only CarData subscriptions are `driving.gear`, `driving.speedActual`, `sensors.PDCStatus` and `hmi.graphicalContext`. On Manager 0.42.0 those properties are watched for changes and also fetched asynchronously. Both paths feed the same publisher. The stream record contains a per-property host sequence and text, not the originating sample time or validity. The publisher advances its sequence for offered bounded text, including repeat values; a later sequence therefore does not prove a fresh physical sample. A reread, a settings update, a Manager poll clock, or the state file's modification time cannot repair this.

Manager's phone logic has internal recognition of raw zero speed and reverse. That does not define Park for a third-party app. The proposed raw MOST Park table is not proof of the encoding in CDS or on NBTevo_P18362I. Focus is a separate question: Manager can pause, hide and restore an app for camera, warnings or another screen. A SHOW request or resumption alone is not proof of continued driver intent or fresh parked conditions.

Sources: [callback and publisher](https://github.com/NBTFoundry/manager/blob/v0.42.0/plugin/phone_car_values.cpp#L12-L58), [poller](https://github.com/NBTFoundry/manager/blob/v0.42.0/plugin/phone_runtime.cpp#L154-L161), [sequence writer](https://github.com/NBTFoundry/manager/blob/v0.42.0/plugin/car_data.cpp#L131-L169), [SDK reader](https://github.com/NBTFoundry/sdk/blob/b22a11d80fc6f38dd98489c7e6d9f0a29490578e/src/car_data.cpp#L44-L65), [controller and preemption behavior](https://github.com/NBTFoundry/manager/blob/v0.42.0/docs/controller-input.md).

## Proposed verified input boundary (not in 0.42.0)

A read-only, opt-in Manager/SDK capability could provide an expiring stationary context for the specific app and foreground session. It must be backed by verified observations, not a renamed cached CDS stream:

- Proven Park encoding and independent exact-zero speed with explicit quality, source identity and fresh acquisition evidence on the target. Unsupported platforms report unavailable. Compare the original signal to zero before unit conversion or rounding.
- Monotonic production ages with documented bounds per source, replay protection and a bounded pair skew. If upstream timestamps are unavailable, a documented bounded fresh acquisition contract is required. Callback delivery time alone does not qualify.
- Affirmative display/controller ownership and non-preempted state. Bind the context to an ephemeral focus generation; revoke on pause, app switch, camera, PDC, any unknown state, a missing heartbeat, clock anomaly, or either signal becoming old or non-affirmative.
- After any revocation, drop queued actions and invalidate in-progress edits, approvals and actionable plans. Keep stored preferences and history inert. Require newly valid independent observations and a newly generated deliberate input before re-arming.
- Default to locked on bad data, including pure polling with no proven acquisition freshness. No bypass in the package, no test mode reachable on a signed car build, and never auto-start the planner during install health checks.

## First validation pass

Use development fixtures to exercise positive/negative values, repeats, delayed delivery, loss and regain within one poll batch, restarts, and preemption. On the parked car, validate launch, controller return, normal iDrive screen priority and whether Manager grants the documented fields. A parked, read-only observation can show whether a signal is delivered, but cannot establish a source's worst-case physical measurement age or validate an unproven gear mapping. Do not change gears or drive to test a development build. Until the evidence is complete the vehicle build remains read-only; manual fuel inputs never authorize vehicle motion or fuel-system actions.

## Independent cross-check: CalgonDD MShift v2.0.1

The vehicle owner reports MShift shows correct gear and speed on this BMW. The public source provides candidate meanings, not an app safety grant or proof of the version that was installed:

- [MShift subscribes to `driving.gear`](https://github.com/CalgonDD/Custom-ID6-Apps/blob/v2.0.1/source/native/src/mshift.cpp#L447-L459), the same property confirmed to reach the separate probe on this car. Its [display mapping](https://github.com/CalgonDD/Custom-ID6-Apps/blob/v2.0.1/source/native/src/shift_view.h#L30-L36) treats numeric token 3 as Park based on road observations. Confirm the mapping on the intended firmware before promoting it to a trusted adapter; the first probe intentionally suppressed the numerical gear token. Do not assume a gear value reported by another property or transport has the same mapping.
- [MShift receives speed through its OBD worker](https://github.com/CalgonDD/Custom-ID6-Apps/blob/v2.0.1/source/native/src/collector.c#L1178-L1194), not from Manager's `driving.speedActual` cache. The legacy worker can reuse the previous whole-km/h value between speed reads, then issue a combined frame with a later time. Freshness of that frame is not freshness of the speed, and display zero does not establish physical standstill. Keep that route separate from candidate Park evidence or an exact-zero provider.
- This is useful provenance for a narrow Park cross-check and for identifying a false proof to reject. No new grant, app integration or car operation follows from these observations alone.

Manager's [documented diagnostic API at its exact SDK pin](https://github.com/NBTFoundry/sdk/blob/b22a11d80fc6f38dd98489c7e6d9f0a29490578e/docs/api.md#L312-L332) is for native programs, not SDK modules or guests. The MEthanol package uses the SDK runner module. Do not add a diagnostic grant expecting to reuse the MShift worker route, and do not read MShift's private loopback data as a stable app contract. Those frames don't establish independent immutable source age.

## Narrow candidate: authoritative Park for manual calculation

The owner prefers a Park-only requirement for the manual fuel calculator rather than taking a second speed reading. Investigate this as a narrower contract, not as permission to use the stock cached gear value or change the installed build. The repository's current EditGate and staged manual session still require independent Park and zero-speed evidence; this note does not change either.

A prospective Park-only calculator would need affirmative, trusted **actual transmission Park engagement** rather than a selector request, a dashboard label, absence of Reverse, or a cached gear value. Require documented source validity and age bounds, promptly revoke on leaving Park or any missing/invalid/stalled observation and screen preemption, and do not restore operational quantities or queued approvals on return. Prove that contract on the intended firmware before changing the predicate. This would cover manual calculations only, with no vehicle commands or automatic approval; it does not establish the accuracy of fuel, speed, or other live readings.
