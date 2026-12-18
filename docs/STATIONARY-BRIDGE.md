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
