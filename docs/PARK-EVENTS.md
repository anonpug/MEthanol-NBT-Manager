# Native-only Park event path

Jesse wants to use the manual calculator via the iDrive knob, not a phone calculator. The target is a Park-only manual planner. Phone pairing remains an optional installation route, never a runtime input or editing dependency. No speed reading, control-unit command, or driver override is part of this design.

A trustworthy, loss-aware gear event stream is an alternative to a timestamp on every Park sample. The app needs:

1. A fresh, source-qualified baseline of **actual engaged transmission Park** from a new live stream, not a requested position, a visible P, or a restored Manager file.
2. Ordered producer transitions. Leaving Park, unknown data, a sequence gap, receiver overflow, source restart, or an EOF/disconnect must immediately withdraw the edit permission. The stream must prevent a later affirmative event from hiding a missed negative event.
3. Bounded detection when the underlying producer goes silent. A source-qualified heartbeat that covers the same ordered transition stream can do that, provided the end-to-end buffering/delivery bound is documented and verified. Periodic Manager cache reads, publisher ticks, or a heartbeat from the app transport alone are not evidence the gear producer is alive.
4. A positive, live Manager foreground lease and controller continuity. A preemption, pause, restart or reconnect invalidates prior permissions and discards any queued edits. The UI must acquire a new Park baseline for the new session and require a new controller action after a neutral state and a presented page. BACK never needs authorization.

## Stock interfaces and the provisional integration seam

- The [0.43.0 app bridge](https://github.com/NBTFoundry/manager/blob/v0.43.0/docs/app-bridge.md#6-car-data-capability-car-data-bridge-16) exports a latest-value publication, not the complete gear event stream. The [0.43.0 beta](https://github.com/NBTFoundry/manager/releases/tag/v0.43.0) and installed 0.42.0 have the same gear callback/publisher implementation for this purpose.
- Native display ownership changes are separate from gear. A managed show app can be [paused or restored by iDrive](https://github.com/NBTFoundry/manager/blob/v0.43.0/docs/controller-input.md#L386-L407). Resumption can be automatic after an interruption, and [SHOW acknowledges a request](https://github.com/NBTFoundry/manager/blob/v0.42.0/docs/app-bridge.md#L328-L345), not a fresh operator gesture or proof of gear. Neither resumed focus nor active controller traffic can qualify a stale Park reading.
- Native display choices are still possible with Manager's documented [iDrive app settings](https://github.com/NBTFoundry/manager/blob/v0.42.0/PROTOCOL.md#L553-L575). Accent or unit preferences are presentation; those choices are never allowed to configure an authorization provider.
- The [MOST bridge](https://github.com/NBTFoundry/manager/blob/v0.43.0/docs/most-bridge.md) can publish link state and count drops, but those notifications themselves can drop. It does not certify that a head-unit application will receive every physical Park transition or learn of source loss in a bounded time. Do not request more permissions merely to infer those guarantees.
- A future native adapter would sit on the Manager side at a **documented and source-qualified** gear ingress, before replacing events with latest-value publications. It would expose a separate read-only granted feed and terminal failure event/close, scoped to one app session. A genuine source, its Park semantics, and the producer-to-app liveness contract must be verified before enabling that grant in a package. This is not an implementation instruction to modify the working head unit.

## Bench scope

Exercise normal Park → non-Park, lost transition, disconnect, heartbeat starvation while a cache keeps reporting P, generation restart, application focus loss, and rejected old-edit callbacks. A new session with stale or ambiguous state remains locked. A qualifying new baseline, healthy producer stream and new controller event can enable the fixture's manual UI. Use synthetic/off-target inputs only; do not shift or drive a car to exercise a developer failure case.

This branch changes no installed app, grants or gear source. Hardware qualification is separate from these portable tests.

## Result: event-based host bench

The [guarded test fixture](../tests/native_park_events/test_park_transition.cpp) passed 4,410 assertions with strict GCC and with UBSan. It never treats a cache refresh as a producer heartbeat. The bound is tied to a challenged live source and ordered transition stream; there is no per-reading speed or acquisition timestamp. Loss, dropped transition, missed controller reset, stale challenges, restart and focus/stream generation changes all close permission. No old press may survive a loss/reopen. The stock Manager controller reset can be dropped, so the real design cannot depend on an ordinary queued reset message ([pause order](https://github.com/NBTFoundry/manager/blob/v0.42.0/src/process/app_pause.cpp#L16-L40), [queue delivery](https://github.com/NBTFoundry/manager/blob/v0.42.0/src/most/controller_feed.cpp#L224-L264)).

Host repeat command:
```sh
c++ -DME_HOST_PARK_TRANSITION_TEST=1 -std=c++11 -Wall -Wextra -Werror -pedantic -O2 \
  tests/native_park_events/test_park_transition.cpp -o /tmp/me-park-events
/tmp/me-park-events
```

This fixture is deliberately excluded from the app and rejects ARM/QNX compilation. A physical head unit still needs the genuine ordered delivery/loss/foreground guarantees rather than the bench's synthetic witnesses. The native manual editor is not enabled and no package was signed.
