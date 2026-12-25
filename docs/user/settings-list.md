# Settings of the unit

These are the settings that the add-on shows. [Change a setting of the unit](settings.md) tells how to change one.

The unit reports the range of each setting, and the add-on's page shows it. The add-on doesn't change the settings that are marked with "no". Some of them drive the valves or scale the flow sensors. Others are for commissioning or for a new unit, or have an effect that isn't fully known.

The firmware also hides some settings, such as the factory calibration.

## Fan speeds

| Name | Key | Unit | Can be changed | What it influences |
|---|---|---|---|---|
| Low speed | `low_speed` | rpm | yes | Fan speed in low mode. |
| Medium demand | `medium_demand` | % | yes | Fixed demand in medium mode. The demand of a zone doesn't change it. |
| High speed | `high_speed` | rpm | yes | Fan speed in high mode, and the highest speed in auto. |
| Low speed, lower limit | `low_speed_min` | rpm | yes | Lowest value for the low speed. |
| Low speed, upper limit | `low_speed_max` | rpm | yes | Highest value for the low speed. |
| High speed, lower limit | `high_speed_min` | rpm | yes | Lowest value for the high speed. |
| High speed, upper limit | `high_speed_max` | rpm | yes | Highest value for the high speed, and for the fan speed override. |
| Speed levels as flow | `speed_as_flow` |  | no | Changes the low speed, the medium demand and the high speed to flows. Its full effect is unknown. |

## Temperature and bypass

| Name | Key | Unit | Can be changed | What it influences |
|---|---|---|---|---|
| Desired indoor temperature | `desired_temperature` | °C | yes | Above this extract temperature, the unit may cool with outside air. TDES on the display shows whole degrees. |
| Supply temperature offset | `supply_offset` | K | yes | How much cooler than the desired temperature the supply air may be while cooling. |
| Minimum outside temperature for cooling | `cooling_min_outside` | °C | yes | With colder outside air, the unit doesn't cool with it. |
| Bypass hysteresis | `bypass_hysteresis` | K | yes | Temperature range in which the bypass stays where it is. |
| Bypass response | `bypass_gain` |  | yes | How far the bypass moves for each degree of difference. |
| Delay before cooling | `cooling_delay` | h | yes | Wait after a start or after entering heat recovery. The firmware of the fan may have swapped the two delays. |
| Delay before heat recovery | `heating_delay` | h | yes | Wait after leaving heat recovery. |

## Frost protection

| Name | Key | Unit | Can be changed | What it influences |
|---|---|---|---|---|
| Frost protection temperature | `frost_temperature` | °C | yes | Temperature of the incoming outside air at which frost protection starts. |
| Frost time before slowing down | `frost_delay` | h | yes | How long the frost valve may stay fully open before the fan slows down. |
| Extra frost time at high speed | `frost_delay_high` | h | yes | Added to the frost time at high speed. |
| Frost speed step | `frost_speed_step` | rpm | yes | How much the fan slows down in each step. |
| Frost valve lock, new unit | `frost_lock_first` | h | no | Run time before the frost valve may move for the first time. |
| Frost valve lock after a start | `frost_lock_start` | min | yes | How long the frost valve stays closed after every start. |

## Minimum ventilation

The unit uses the night minimum for its number of floors, CO₂ sensors, and occupants. "2 CO₂ sensors" means two or more, and "3 occupants" means three or more. Itho calls one sensor "Optima 1", and two or more "Optima 2".

| Name | Key | Unit | Can be changed | What it influences |
|---|---|---|---|---|
| Occupants | `occupants` |  | yes | Chooses the night minimum. 3 means three or more. The remotes use it too. |
| Floors | `floors` |  | yes | Chooses between the values for one floor and for two floors. The remotes use it too. |
| Minimum demand, one floor | `min_demand_1f` | % | yes | Lowest demand in CO₂ control. |
| Minimum demand, two floors | `min_demand_2f` | % | yes | Lowest demand in CO₂ control. |
| Night minimum, one floor, 1 CO₂ sensor, 1 occupant | `night_min_1f_o1_1` | % | yes | Lowest demand of the sleeping zone in auto-night. |
| Night minimum, one floor, 1 CO₂ sensor, 2 occupants | `night_min_1f_o1_2` | % | yes | Lowest demand of the sleeping zone in auto-night. |
| Night minimum, one floor, 1 CO₂ sensor, 3 occupants | `night_min_1f_o1_3` | % | yes | Lowest demand of the sleeping zone in auto-night. |
| Night minimum, two floors, 1 CO₂ sensor, 1 occupant | `night_min_2f_o1_1` | % | yes | Lowest demand of the sleeping zone in auto-night. |
| Night minimum, two floors, 1 CO₂ sensor, 2 occupants | `night_min_2f_o1_2` | % | yes | Lowest demand of the sleeping zone in auto-night. |
| Night minimum, two floors, 1 CO₂ sensor, 3 occupants | `night_min_2f_o1_3` | % | yes | Lowest demand of the sleeping zone in auto-night. |
| Night minimum, one floor, 2 CO₂ sensors, 1 occupant | `night_min_1f_o2_1` | % | yes | Lowest demand of the sleeping zone in auto-night. |
| Night minimum, one floor, 2 CO₂ sensors, 2 occupants | `night_min_1f_o2_2` | % | yes | Lowest demand of the sleeping zone in auto-night. |
| Night minimum, one floor, 2 CO₂ sensors, 3 occupants | `night_min_1f_o2_3` | % | yes | Lowest demand of the sleeping zone in auto-night. |
| Night minimum, two floors, 2 CO₂ sensors, 1 occupant | `night_min_2f_o2_1` | % | yes | Lowest demand of the sleeping zone in auto-night. |
| Night minimum, two floors, 2 CO₂ sensors, 2 occupants | `night_min_2f_o2_2` | % | yes | Lowest demand of the sleeping zone in auto-night. |
| Night minimum, two floors, 2 CO₂ sensors, 3 occupants | `night_min_2f_o2_3` | % | yes | Lowest demand of the sleeping zone in auto-night. |

## Summer night boost

| Name | Key | Unit | Can be changed | What it influences |
|---|---|---|---|---|
| Summer night boost | `night_boost` |  | yes | Switches the boost on. The other boost settings do nothing without it. |
| Boost temperature threshold | `night_boost_threshold` | °C | yes | Outside temperature above which degree hours add up. |
| Boost degree hours | `night_boost_degree_hours` | °C·h | yes | How warm the day must have been before the boost starts. |
| Boost maximum | `night_boost_max` | % | yes | Highest demand that the boost reaches. |
| Boost increase | `night_boost_ramp` | %/min | yes | How fast the boost builds up. |

## Air quality

| Name | Key | Unit | Can be changed | What it influences |
|---|---|---|---|---|
| Good air quality | `co2_good` | ppm | yes | CO₂ level that counts as 100 % air quality. It probably changes only what the unit reports. |
| Poor air quality | `co2_poor` | ppm | yes | CO₂ level that counts as 0 % air quality. It probably changes only what the unit reports. |

## Presence and humidity sensors

These settings do nothing without a presence or humidity sensor.

| Name | Key | Unit | Can be changed | What it influences |
|---|---|---|---|---|
| Presence demand, phase 1 | `presence_demand_1` | % | yes | Demand after someone comes in. |
| Presence demand, phase 2 | `presence_demand_2` | % | yes | Demand when someone stays longer. |
| Time until phase 2 | `presence_phase_time` | s | yes | How long someone has to be there before phase 2. |
| Run-on time, phase 1 | `presence_run_on_1` | s | yes | How long phase 1 lasts after the last movement. |
| Run-on time, phase 2 | `presence_run_on_2` | s | yes | How long phase 2 lasts after the last movement. |
| Humidity rise | `humidity_rise` | % | yes | Rise in humidity that starts extra ventilation. |

## Commissioning

| Name | Key | Unit | Can be changed | What it influences |
|---|---|---|---|---|
| Living zone supply flow | `flow_living` | m³/h | yes | Flow at full demand. It takes effect after a restart of the fan. |
| Sleeping zone supply flow | `flow_sleeping` | m³/h | yes | Flow at full demand. It takes effect after a restart of the fan. |
| Extract flow | `flow_extract` | m³/h | yes | Flow of the whole house at full demand. It takes effect after a restart of the fan. |
| Extract flow correction | `extract_correction` | m³/h | yes | Added to the flow target on the extract side. |
| Supply flow correction | `supply_correction` | m³/h | yes | Added to the flow target on the supply side. |
| Supply flow sensor factor | `supply_sensor_factor` |  | no | Scales the measured supply flow. |
| Extract flow sensor factor | `extract_sensor_factor` |  | no | Scales the measured extract flow. |
| Commissioning flow | `commissioning_flow` | m³/h | no | A new value makes the fan regulate to this flow at once. |
| Time limit for manual modes | `manual_time_limit` | min | yes | Time until a remote goes back to auto. |

## Valve drive and radio

| Name | Key | Unit | Can be changed | What it influences |
|---|---|---|---|---|
| Frost valve closed position | `frost_valve_closed` | steps | no | Needed to calculate the position of the frost valve. |
| Extra calibration steps | `valve_extra_steps` | steps | no | How far each valve is driven past its end at a start. |
| Valve speed | `valve_speed` | steps/s | no | Step rate of the valve motors. |
| Valve acceleration | `valve_acceleration` | steps/s² | no | Acceleration of the valve motors. |
| Allowed error, frost valve | `valve_error_frost` | steps | no | Error before a move counts as failed, and the play in the gears. |
| Allowed error, bypass | `valve_error_bypass` | steps | no | Error before a move counts as failed, and the play in the gears. |
| Allowed error, sleeping zone valve | `valve_error_sleeping` | steps | no | Error before a move counts as failed, and the play in the gears. |
| Allowed error, living zone valve | `valve_error_living` | steps | no | Error before a move counts as failed, and the play in the gears. |
| Radio setting | `radio_setting` |  | no | The fan passes it to the RF bridge. Its meaning is unknown. |
