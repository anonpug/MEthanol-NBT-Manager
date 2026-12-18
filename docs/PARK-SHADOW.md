# Park response shadow test

This proposed development probe is a separate app, not a planner update. It is for a brief parked check from Android/iDrive. It reports how an observational Park candidate reacts to the gear information it can see on NBT Manager 0.42.0. It has no fuel controls, approvals, recipes, planner mutations, or persistent data. Neither its output nor its presence can enable the installed planner.

## Observable cases

- A correctly structured `driving.gear` display value matching the [MShift candidate P mapping](STATIONARY-BRIDGE.md) is **reported Park**, not authenticated engagement and not permission.
- A valid different display value ends the reported Park candidate. Missing/unsupported/malformed observations, a backwards/broken sequence, app restart or interruption must not show a positive candidate. Still no edits.
- A cached P and a sequence that continues increasing cannot prove the underlying source is alive. Always keep the UI explicit about the distinction. Do not treat a receipt timestamp, a timer reset, or not seeing a gear change as evidence that the source is alive.
- Scope the probe to the documented gear stream only, request no network or diagnostic permission, and make no writes or record raw observations. Use ordinary Manager authorization and short BACK. No auto-start.
- Use a host fixture to cover Park → non-Park, missing source, stalled, restart, and repeat/cached P. On the car only run a normal parked snapshot or native menu preemption without moving the vehicle or changing gear. The source and access contracts must remain separate from the real planner's future authority provider.

No unlocked app or additional in-car test is authorized by this design document.
