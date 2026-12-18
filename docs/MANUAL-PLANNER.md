# Manual planner integration boundary

This is preparatory source and an off-car regression test, not an installer or a change to the shipped ARM behavior. The current target still draws a locked dashboard. The host preview is the only production source file that manufactures readings; its header intentionally rejects ARM and QNX builds.

`PlannerUi<Session>` shares the existing dashboard, units, presets, settings, manual fuel inputs, profiles and verification flow without needing a live-data provider. `target::ManualSession` has no connection to the vehicle, no telemetry reader, no persisted session, and no autonomous edit. An ordinary constructor, missing configuration or interrupted clock leaves it denied. The factory capacity option remains a user-selected spec, never vehicle detection.

Do not feed this session from application settings, a SHOW request, SDK-derived rotary gestures, guessed signals or read times assigned to producer-cache values. The future adapter needs authenticated, documented input observations confirmed on the intended firmware:

- Verified actual transmission Park engagement, bounded by its real producer sample time. The manual session does not consume speed. See the [Park-only contract](PARK-ONLY.md).
- Positive Manager foreground/focus evidence with producer time, consecutive observations, and immediate revocation for camera/parking-system preemption, screen loss or uncertain transport. A buffered or unlocked window by itself is not proof.
- Independent controller continuity and physical neutral/new-action observations. Bind each observation to the acknowledged rendered page and active lease **at capture**, before queueing. Keep all app-thread commits synchronous inside one authenticated `dispatch` step. Do not manufacture releases or sequence numbers from derived SDK gestures.

After a new foreground/parking lease, require new verified Park evidence, a successfully presented page, and a verified neutral controller observation before accepting a new control action. After any transport gap, revoke the view and flush the input queue. Use the frame ticket only when the actual render/show succeeded; never treat the ticket as evidence of foreground. Scope the integration to the same single app thread. Leave the provider and package capabilities unconfigured until these guarantees are independently verified.

Revocation closes the planner, erases drafts and confirmations, and drops any actionable plan and verification-in-progress. Prior fill records remain historical; an uncompleted record becomes unverified. The manual workflow requires explicit entered volumes and ethanol. Both pump compositions must be entered or selected through a user-saved profile before the displayed pair can be confirmed; internal defaults are not confirmations.

`make test-ui NBT_SDK_DIR=/absolute/path/to/pinned/sdk` runs the original preview tests and a separate real SDK offscreen manual test compiled **without** the preview define. The latter uses test-only observations to exercise the supported entry/confirm path, stale and retagged input, ticketless disconnect, expired/replayed Park or foreground, camera preemption, lockout and erased drafts. These tests prove app behavior under the named conditions, not that a Manager version exposes the required providers.
