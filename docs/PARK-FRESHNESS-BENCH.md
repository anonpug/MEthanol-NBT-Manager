# Park freshness bench

This is a host-only simulation using the same `ManualSession` that implements the staged Park-only planner. It does not run an in-car Manager build or connect to a physical vehicle. The ARM module does not link these tests. No new application was signed or installed.

## Reproduce

From the repository root, with GCC/G++ and Make:
```sh
make test-park-bench
make test
```
The bench passed 519 assertions both as an optimized host test and with AddressSanitizer/UndefinedBehaviorSanitizer (leak checking disabled in the observed sandbox). It requires no SDK, signing key, network, diagnostics or vehicle. The simulated clocks and thresholds are test values, not vehicle configuration.

## What was demonstrated

A Manager-style cache can continue publishing numeric P and new local receipt times and sequence numbers after the simulated authoritative Park source stops. The planner never treats the cache as an input. Existing edit authority expires at its configured fixture deadline even if the last producer observation is replayed. A delayed Park observation acquired before the loss cannot re-arm it. A fresh qualifying Park observation opens a new session; a previously rendered page or queued press cannot use that session. New presentation, neutral controller and a fresh action are required. Non-Park, unknown, ambiguous observations and preemption invalidate the grant immediately. Speed is not an authorization input.

## Independent Manager prototype boundary

In a private bench fork, the qualified event would be separate from the Manager 0.42.0 gear display path, with an explicit lifecycle and revocation. A future *real* adapter must establish exact-car actual Park engagement, original monotonic acquisition time with bounded age, ordered source observations and a valid source lifetime. Disconnection, new producer lifetime, invalid observation, unknown time, focus loss, and timeout must revoke explicitly. A granted, receive-only channel would need its own origin and lifecycle validation; neither an untrusted payload nor an ordinary app-visible shared file proves producer authority. The bench provides only test events and no way to enable or replace a live source.

Public source shows why Manager's current published data isn't that interface: the [periodic get](https://github.com/NBTFoundry/manager/blob/v0.42.0/plugin/phone_runtime.cpp#L154-L162) and the [gear callback](https://github.com/NBTFoundry/manager/blob/v0.42.0/plugin/phone_car_values.cpp#L48-L53) can feed [a new publication number](https://github.com/NBTFoundry/manager/blob/v0.42.0/plugin/car_data.cpp#L131-L169) without exporting original acquisition age. A firmware source that gives actual Park engagement and trusted freshness to this app has not been established. That, rather than another parked screenshot or an additional speed check, is the release blocker.

### Prototype of the separate source adapter

`tests/park_ingress_bench.cpp` models the proposed Manager-side intake separately from the MEthanol consumer. It accepts only already-qualified simulated engagement events and rejects stale, uncertain, restarted, or disconnected producers. It does not implement a source, transport, signing, or firmware patch. Its additional 116 checks passed in a separate UBSan build. Compilation is deliberately rejected without the host-only opt-in and for the head-unit target.

```sh
c++ -std=c++11 -O2 -Wall -Wextra -Werror -pedantic \
  -DNBT_HOST_PARK_BENCH_ONLY tests/park_ingress_bench.cpp -o /tmp/park-ingress-bench
/tmp/park-ingress-bench
```

A private Manager experiment would own an ingress beside its [plugin lifecycle and poller](https://github.com/NBTFoundry/manager/blob/v0.42.0/plugin/plugin.cpp#L180-L194). The stock [CDS delegate type](https://github.com/NBTFoundry/manager/blob/v0.42.0/plugin/framework.hpp#L35-L51) supplies a value string only. Do not wire that callback to the positive input of the prototype or copy this host fixture into a car package.
