# Bench model: live ethanol from a Zeitronix ECA

This is a host-side experiment alongside the native engine probe. It does not access the car, request a diagnostic service, or add permissions to MEthanol. It is not part of a vehicle package.

## What the tests on the car tell us

- The probe on this B58 reached the engine computer through MOST. The exact car/software tested does not advertise SAE OBD ethanol content (PID 52) and rejected the request. The OBD fuel-type label "gasoline" is not a measurement of E% and does not mean the flex-fuel sensor is absent.
- The vehicle planner reads `sensors.fuel`, which reports fuel quantity. It has no ethanol input from the car. Adding a plot or interpreting the tank-level value differently will not turn it into a sensor reading.
- The existing Dorch kit contains a Zeitronix analyzer and a Continental sensor. [Zeitronix's published ECA-2 CAN layout](https://zeitronix.com/Products/ECA/ECA2CAN.shtml) defines an integer percentage and a sensor-fault field, but CAN identification and timing are configurable. Confirm that the exact analyzer uses this layout and verify its configured frame identifier, format and rate before enabling the decoder.

## Source and handoff criteria

Compare the eventual iDrive reading against **Ethanol Content (CAN)** in [MHD Monitor](https://data.mhdtuning.com/downloads/MHD%20User%20Guide.pdf#page=45), not **Ethanol Content (Active)**, which may be overridden. Compare with the car stopped and use previously captured, authorized data for off-car replay; no tune changes or new diagnostic scan are needed for this test. A saved MHD log is useful as reference data, not a live source for iDrive.

A supported sender must establish its identity and deliver only this sensor's fresh data, not act as a general vehicle-bus bridge. Timestamp/ordering must be tied to the actual reception of a sensor reading; replaying cached values with a new arrival time is not proof of freshness. Invalidate on loss, reset, sensor fault or expiry. Treat E0 as valid only when the sensor explicitly reports it with healthy status. Keep stale or invalid live data blank and label any manual value separately. Do not automatically use an unverified reading in blend calculations.

A vendor-supported live telemetry interface would avoid adding hardware. No such MHD-to-Manager interface has been verified for this car. An independently verified receive-only sensor source is another option. Manager's [documented network permission](https://github.com/NBTFoundry/manager/blob/v0.44.0/docs/app-bridge.md#7-network-capability-net-bridge-16) can expose a scoped TCP port; this is the receiving half only, not a way for the head unit to see powertrain CAN. The current MEthanol SDK module does not expose native socket listeners, so a TCP test would use a separate native read-only receiver. Verify sender connectivity and permissions on a bench before any parked display test. A possible sensor-side attachment point is the analyzer's dedicated serial gauge port; Zeitronix documents the connector's purpose but a third-party packet format and compatible iDrive link are not established. Do not tap the vehicle bus or buy parts on the strength of this model.

## Run the checks

`make -C telemetry/zeitronix test` uses only a host C++11 compiler.
`make -C telemetry/zeitronix test-sanitize` also checks address and undefined behavior on supported host toolchains.
Fixtures cover all 65,536 percent/status byte pairs, invalid lengths and sources, E0 and E100, stale retransmits, clock rollback, loss, and reconnects. The decoder uses a provisional 1-second timeout (four factory update intervals); choose a release timeout based on the confirmed update rate and bench measurements, not on this default alone.
