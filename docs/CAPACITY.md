# Tank capacity: specification vs. estimate

MEthanol treats a tank's nominal size and the amount currently in it as different inputs. Never use a remaining-fuel value, range-to-empty, or reserve value as the tank capacity.

## Practical first route

For the U.S. 2017 BMW 340i xDrive Sedan, [BMW's model-year technical sheet](https://www.press.bmwgroup.com/usa/article/attachment/T0216443EN_US/391755) lists 15.8 U.S. gallons; [BMW's technical data in liters](https://www.press.bmwgroup.com/global/article/attachment/T0214827EN/347575#page=29) gives approximately 60 L. These are rounded factory specifications for the model, not readings from a specific vehicle or confirmation of usable fill volume. Use the vehicle's own documentation for a different model, tank, or modification. The optional **340i xDrive Sedan (U.S. 2017)** factory shortcut is selected manually and confirmed separately. It sets the nominal capacity only, not the amount in the tank and not tank/fuel approval. It does not check a VIN, infer a model from firmware, or set anything by default.

## What a live estimate needs

Use a directly reported nominal tank capacity only if the vehicle and supported interface document the signal, units, and source. Otherwise, nominal capacity can be estimated from independently verified remaining liters divided by the remaining fraction. A fraction obtained by dividing those same liters by an already configured capacity is circular and proves nothing.

A usable pair needs independently trustworthy measurement timestamps (same monotonic clock or a verified mapping), producer identities for both observations, known units and the same reserve/usable-capacity convention, and readings close enough in time to represent the same tank state. Do not restamp a cached value with the current time. Ignore tank-end ranges where sender or rounding error dominates. Multiple agreeing pairs collected during a stable fuel-level plateau make a better suggestion, not proof that the tank's geometry, reserve and nominal capacity match an estimate. Reject stale, mismatched, implausible or conflicting data, and withdraw a displayed proposal when new liters are unpaired or the percentage conflicts. Accept only the estimate the user actually saw, then re-confirm tank and fuel inputs before planning. Never apply an estimate automatically or use it to bypass the separate tank/remaining-fuel confirmation.

## Regression checks

Off-car tests exercise both event orders, overlapping and separated observations, expired windows, duplicates, outliers, and missing ethanol data. They also check that a fresh direct fuel quantity above the configured capacity blocks fuel instructions instead of falling back to a lower estimated amount. Tank capacity changes revoke the old tank/remaining-fuel confirmation. A known conflict isn't resolved merely by losing its signal.

## What we verified about the integration

The [NBT Manager v0.32.4 car-data registry](https://github.com/NBTFoundry/manager/blob/v0.32.4/docs/car-data-properties.tsv#L231) lists `sensors.fuel` with remaining-fuel-related fields, not a documented nominal capacity and separate percent. The [pinned SDK reader](https://github.com/NBTFoundry/sdk/blob/0ea6d572efcde40a8f32a22d41b224fd50cd980b/include/nbt/app/car_data.hpp#L10-L24) returns the latest value and a sequence; polling is not a new producer measurement. The [Manager source](https://github.com/NBTFoundry/manager/blob/v0.32.4/plugin/car_data.cpp#L105-L145) uses an initial read and change callbacks rather than promising periodic producer sampling.

We have not verified the unit interpretation on `NBTevo_P18362I`, two independent fresh sources, or a supported direct nominal-capacity source on this car. The estimator is therefore exercised off-car with synthetic inputs; the current car build remains locked. No firmware, package, or vehicle changes are implied.

## Off-car examples

**Three agreeing synthetic pairs:**

![MEthanol sensor estimate ready for explicit review](assets/settings/18-sensor-estimate-ready.png)

**Separately chosen factory value:**

![MEthanol factory-capacity review with keep and apply choices](assets/settings/17-factory-preset-review.png)

These are synthetic/off-car renders, not evidence of live detection on a head unit.
