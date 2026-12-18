# Park-only manual planner

The project owner selected Park-only for the manual calculator. A speed reading is not an authorization requirement for this candidate. Park-only is scoped to the manual fuel calculator, not to vehicle control, flashing, driver assistance, or a permission to operate while the vehicle can move. The signed 0.1.0-smoke.2 stays read-only and does not use this development interface.

## Trust boundary

- An authorized producer must establish **actual engaged Park**, not merely a selector position, a display's P label, the absence of Reverse, zero speed, or an old status. Source identity, valid semantics, sequence/epoch and acquisition age are requirements. Asynchronous cached fetches, bridge-file modification times and local receipt timestamps are not substitutes for true source validity.
- Lock immediately on verified non-Park, any unknown/invalid/contradictory data, disconnect, provider restart, rollback, evidence expiry, or camera/PDC/focus loss. Resume requires new independent frontend ownership and Park evidence from the new session, a successfully presented page, neutral input and a newly captured action bound to that page. None of those can be inferred from SHOW.
- Recheck authority at each mutation and plan approval. Lose authority before committing: discard drafts and actionable quantities. Preferences and inert historic records may persist, but never a parked grant, a prefilled manual observation, or a pending recipe.
- No speed reading, request, dependency or placeholder participates in the manual authorization decision. Other existing source-specific displays and earlier off-car comparison tests can still mention speed; they are not inputs to this candidate.

## Current hardware evidence

[On-car validation](ON-CAR-VALIDATION.md) shows a typed gear callback reaches NBTevo_P18362I. MShift provides a credible candidate mapping from numeric value 3 to displayed P on the same named property. Neither demonstration proves the property denotes actual engagement or that the Manager bridge cannot replay an old Park value. [Source investigation](STATIONARY-BRIDGE.md) explains the distinction. Stock NBT Manager 0.42.0 is not accepted as a proven Park provider on this evidence.

## Release acceptance

1. Confirm all manual calculator workflows work with no speed provider at all when the Park and UI proofs are valid. With no Park producer configured, the candidate remains locked even if other data are present.
2. Use an off-car test fixture to cover exact expiry boundaries, future and old stamps, same-sequence replay/conflict, lost transitions, last-known-Park after revocation, provider reset, camera/overlay, queued controller press, health-check isolation, and loss/recovery entirely between paints.
3. Verify Gear/Park transition and freshness semantics with official documentation or instrumented hardware on an isolated bench. Prove losses revoke permission and never permit a mutation under stale state. Do not ask a driver to change gear or move a car for this developer check. Test normal launch, exit and UI behavior while parked only after the data contract passes.
4. Keep shipping main, permissions and locked behavior unchanged until the verified provider exists. Check the combined build's ABI, manifest and reproducibility, then separately sign and review any car package. No car test or release is authorized by this note.

## Off-car result

The source-only manual session accepts no speed input. Portable planner tests, both offscreen UI suites, preference checks, 1,213 independently exercised authority/input cases and sanitizer runs passed. The actual ARMv7 compiler accepted the dormant manual UI/session. Its source-only integration was not linked into the vehicle app: the locked smoke.2 payload originally reproduced byte-for-byte, with unchanged ABI and permission declaration.

A separate appearance commit matches the MTools Factory orange swatch (`#FF5500`), updates the locked caption to “Verified Park required” without changing behavior, and refreshes the 16 changed off-car gallery images. The locked ARM rebuild with that appearance change passed ABI 1.1 and package preflight (unsigned module SHA-256 `8d3ff71131c79d4aa4ef55ef8a89322439a11be5e1ee22cdc47594cfc12cc6de`). No new package was signed or installed. The unresolved issue is verified live Park engagement on stock NBT Manager 0.42.0.
