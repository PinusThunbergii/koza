# KZ T1

Board-specific pin mapping, polarity and power constraints belong here. Unknown wiring must remain explicit. The virtual board can exercise logical inputs and outputs without guessing pin directions on physical hardware.

On one physical T1 the EQ key reads low when held on GPIO4 with a pull-up (GPIO-03). GPIO1–3 passed a sequential output readback test (GPIO-04). A visual check confirmed the simulator mapping on that unit (GPIO-05). GPIO1 drives blue, GPIO2 green and GPIO3 red. All three are active-high.

The simulator and the returning RAM call share io.c. Only the latter uses pads.c to configure the measured loader profile (GPIO-06). Call t1_restore only after a successful t1_begin. See the [hardware results](../../docs/journal/bring-up.md).
