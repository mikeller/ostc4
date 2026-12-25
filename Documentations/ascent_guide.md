# Ascent rate field with target rate (experimental)

An optional bottom left field of the T7 dive screen of the OSTC 4 and OSTC 5
helps to hold a chosen ascent rate, down to about 1 m/min. It shows

* the vertical speed as a number with the unit and the direction of the movement,
* a vertical bar of the speed against the configured target rate.

The goal of the field is to hold the target: neither slower nor faster. In deep
technical diving an ascent which is too slow adds on-gassing time, especially of
helium, so "too slow" is a deviation as well as "too fast".

It is an informational display aid. It does not change the decompression
calculation, the assumed ascent rates, the maximum ascent rate warning, the
existing ascent rate indicator or the colour of the depth. A target ascent rate
never implies that an ascent is permitted: a ceiling or another constraint
still applies, and a stationary depth (for example at a deco stop) is a normal
condition that is never marked as a deviation.

The feature is experimental until it has been validated on hardware, see
"Hardware acceptance test" below.

## Where it is implemented

| File | Content |
|------|---------|
| `Common/Inc/ascent_guide_cfg.h` | configuration type and limits (also used by `settings.h`) |
| `Discovery/Src/ascent_guide.c`, `Discovery/Inc/ascent_guide.h` | estimator, target selection, colour classification, bar geometry and drawing, unit conversion (standard C only, tested on the host) |
| `Discovery/Src/data_central.c` | `ascentGuide_update()`: feeds the module from the state in use, once per display cycle (called from `base.c`), and reads the decompression state and the safety stop countdown |
| `Discovery/Src/t7.c` | the field (painter, text) |
| `Discovery/Src/tMenuEditCvOption.c`, `tMenuCvOption.c`, `tMenuCvOptionText.c` | target configuration page in the custom view options |
| `Discovery/Src/tMenuEdit.c` | `EXIT_TO_NEXT_MENU` is also accepted from a switch or button (it was only handled while a number was edited) |
| `Discovery/Src/settings.c`, `Common/Inc/settings.h` | settings (`ascentGuide`), migration, validation |
| `tests/ascent_guide` | host test |

Only the T7 dive screen is changed. The big font screen (T3), gauge (T5) and apnea
(T6) screens are unchanged. The bar is drawn through a small painter interface
and a layout structure, so it can be used for another screen later.

## Vertical speed measurement

The existing ascent rate of the RTE (`evaluateAscentSpeed()` in
`Small_CPU/Src/scheduler.c`) is left untouched. It differentiates the pressure
over 400 ms, ignores everything below 1 m/min and needs six consecutive readings
before it reports a rate. It cannot show 0.5 or 1 m/min, which the host test
confirms (steady state error of the existing estimate: -0.5 m/min at 0.5 m/min
and -1.0 m/min at 1 m/min).

Measurement path (from the source): MS5803 pressure and temperature conversions
alternate, so a new pressure value exists every 200 ms. The RTE averages the
pressure every 100 ms with a weight of 1/11 (about 1.1 s time constant), resolves
0.1 mbar, and time stamps every 100 ms frame with its own tick
(`pressure_uTick`). The main CPU converts the pressure to depth with the salinity
setting.

The guide runs its own estimator on the main CPU: a least squares line through the
depth samples of the last 10 s, using the RTE time stamps (ring of 68 samples,
the depth and the time since the sample before, about 0.4 kB of RAM, no
allocation, fixed execution time). It is called from the
main loop, not from the interrupt that receives the data. Samples closer than
150 ms are skipped. The estimate is unavailable (shown as `---`, never as 0.0)
until 8 s of data exist and when

* the newest sample is older than 1.5 s,
* there is a gap of more than 2 s, the time stamps run backwards, or the depth
  jumps by more than 4 m/s (the history is discarded),

A sample which is NaN or infinite, and a sample with the time stamp of the one
before, are skipped without discarding the history. They make the estimate
unavailable through the first rule: when no valid sample arrives for 1.5 s. If
this lasts more than 2 s, the next valid sample finds a gap and discards the
history (the second rule), so the estimate is unavailable again until 8 s of
data exist, although the newest sample is fresh.

The time stamps are 32 bit and unsigned, so a wrap of the tick is handled.

Measured on synthetic traces (`make -C tests/ascent_guide report`; the pressure
noise of 0.2 mbar per conversion is an assumption, not a measurement):

| | result |
|---|---|
| steady state error, 0.5 to 20 m/min and -1 to -20 m/min | < 0.001 m/min mean, 0.005 m/min standard deviation |
| 50 % / 90 % of a change of the ascent rate | 6.1 s / 9.3 s (independent of the size of the step) |
| constant depth with depth motion of 3 / 5 / 10 cm amplitude (3 to 8 s period) | standard deviation 0.05 / 0.08 / 0.17 m/min |
| lost, repeated and invalid samples, time stamp jitter | no significant change |

The pressure noise is not the limit, depth motion from surge and fin movement is:
the estimate follows the real vertical motion. The 10 s window is a compromise
between that noise and the delay. These are figures of the model, the behaviour in
water must be checked on hardware.

Cost (build of this change against its base, `arm-none-eabi-gcc` 9-2020-q2, `-O2`):
about +6.5 kB code, +48 bytes data and +0.5 kB bss in the main firmware. The estimate is evaluated once per
100 ms display cycle, two loops over at most 68 samples (estimated from the code
at a few thousand cycles, not measured on a unit).

The display resolution is 0.1 m/min (0.1 ft/min). It is not an accuracy claim:
the pressure sensor tolerance and the salinity setting limit the absolute
accuracy.

## Target rate

Configured on the surface, on the custom view options page of the menu (the page
of the compass and timer options), line **Ascent rate**. Rates and depths are
stored in 0.1 m/min and metres and edited in the unit system of the device (m/min
and m, or ft/min and ft). The page reads, from the bottom of the dive upwards:

```
Target rate:      00.0 m/min          rate at the bottom, at all depths unless a line below applies
[] <= 000 m       00.0 m/min          optional: this rate at this depth and shallower
[] <= 000 m       00.0 m/min
[] <= 000 m       00.0 m/min
```

* **Target rate** is the target at the bottom. It is the rate which applies at all
  depths, unless one of the lines below applies, 0.5 to 20.0 m/min. It is not the
  maximum ascent rate warning (30 m/min), which is not changed. Without a target
  rate there is no target: the field shows the number with the normal colour and a
  bar without target tick.
* Each optional line replaces the target rate at its depth and shallower
  (1 to 250 m). The depth of the line itself belongs to the line: with a line
  `<= 30 m`, 30.0 m uses the rate of the line, 30.1 m the rate below it. If several
  enabled lines apply, the line with the **smallest** depth wins. The lines can be
  entered in any order.
* A disabled line is ignored whatever it contains. An enabled line without depth
  or rate, with a value out of range, or with the same depth as another enabled
  line gives no target. Such a line is marked with `!`; for a duplicate depth
  all lines with that depth are marked. A line which is complete and has a
  depth of its own is never marked. If the target rate is missing while a line is
  enabled, the line of the target rate is marked.
* The rate changes only after the depth has passed the depth of a line by 0.5 m,
  in both directions, so that the target does not change back and forth around a
  stop: on the way up the rate of the line `<= 6 m` is taken at 5.5 m or less, on
  the way down it is kept to 6.5 m.
* The unit of the rate is per minute (m/min, ft/min) on every line.
* All values are not set (0) in a new or reset configuration and no schedule is
  built in. Stored values that are out of range are reset to "not set" at start
  (`check_and_correct_settings()`).

### Editing

* ENTER on the target rate edits it digit by digit, as in the other pages.
* ENTER on the checkbox of a line checks it and continues directly with the depth
  and the rate of that line (depth, then the rate, then the cursor stays on the
  line). ENTER on a checked box unchecks it and stays on the checkbox.
* To change the values of a line which is already checked, move to the line with
  NEXT and press ENTER; it does not have to be unchecked.
* Unchecking a line only unchecks it: its depth and rate are kept (also in the
  stored settings), so they are not lost when the line is switched off for a
  while. Checking the line again continues with the depth field, which shows the
  stored depth and rate, to be accepted or changed. Only a line which
  has never been used starts with depth and rate 0 (not set), and nothing is
  filled in by default. An enabled line whose depth or rate is not set is marked
  `!` and gives no target until both values are valid.

### Example (illustration for development and test only)

This is **not a recommended schedule and not a default**. It is the profile used by
the host test, to show how the lines combine:

```
Target rate:      9.0 m/min
[x] <= 60 m       6.0 m/min
[x] <= 30 m       3.0 m/min
[x] <=  6 m       1.0 m/min
```

| Depth | Target |
|---|---|
| deeper than 60 m | 9.0 m/min |
| 60 m to deeper than 30 m | 6.0 m/min |
| 30 m to deeper than 6 m | 3.0 m/min |
| 6 m and shallower | 1.0 m/min |

## The field

The field "Ascent rate" is a bottom left field like the others. It is the last
entry of the field list, so the left button reaches it after the compass (and CO2)
field, before the empty field and the start of the list again. It can also be
selected as the standard field: Custom views > Field primary > Ascent rate. The
existing bottom left fields are not changed or reordered, and the stored field
numbers keep their meaning. It replaces only the selected field; the ppO2 of the
central box is not touched. There is no separate setting for the cycling: after
the update, the field appears in the cycle for everybody, as every new field
does.

Layout (screen without flip, field 248 x 138 pixel):

* label (font T24, top line, rows 109 to 136) "Ascent rate", the name of the
  option line and the page title (125 pixel; German "Aufstiegsrate" 144 pixel;
  limit 220, the bar track starts at x = 229 and the arrow heads of the bar at
  x = 231),
* unit (font T24, line beneath the label, rows 81 to 108) "m/min" or "ft/min"
  (73 and 72 pixel; limit 80). The two lines are written as two lines of one text
  of a copy of the window of the field, with the spacing of the window height minus
  two lines (137 rows, 150 rows flipped), so that they follow each other in both
  orientations: flipped, the label is at rows 122 to 149 and the unit at rows 94 to
  121. The gap to the number (ink up to row 79) is 6 rows unflipped and 20 rows
  flipped,
* the speed (font T105) at the lower edge of the field: one decimal below 10, none
  above; `---` if there is no valid estimate. A descent has a leading minus sign
  (for example "-3.0"), an ascent has none. A speed which shows as 0.0 has no
  sign, whatever its direction, so "-0.0" never appears. A descent is shown in the
  normal colour. The widest texts are "999" (160 pixel) and "-999" (198 pixel; the
  speed is limited to 999) and stay clear of the bar track (x = 229),
* a direction arrow (x = 175 to 205, left of the bar) for ascent (up) and descent
  (down), none if the number shows 0.0. The arrow is left out if the number would
  come within 4 pixel of it: this happens for a descent of 100 or more (for example
  "-100", 198 pixel), where the minus sign shows the direction. "-99" (144 pixel)
  and "-9.9" (166 pixel) leave room for the arrow,
* a vertical bar at x = 229 .. 240, in the column of the ascent bar of the depth
  field, but thinner (8 instead of 12 pixel) and with a track, a long target tick
  and a zero tick, which the bar of the depth field does not have.

Bar rules:

* The bar fills from the zero tick: up for an ascent, down for a descent, empty
  for a stationary depth.
* Zero is at 75 % of the bar height from the top, the target tick (3 rows, 8
  columns longer on both sides) at 30 %. Both stay in place when the target
  changes, the scale changes: the target is always 0.45 bar heights above zero. At
  a target of 1 m/min, 0.1 m/min is 5 pixel, the range is up to 1.66 m/min up and
  0.55 m/min down.
* A subdued band shows the tolerance around the target.
* The bar saturates at the ends of the range and then shows an arrow head, the
  number stays valid.
* The target tick is cut out of the bar where the bar covers it.
* Without a valid speed the bar is empty, the number is `---` in grey.
* Without a target there is no target tick and no tolerance band and the scale is
  that of a target of 10 m/min.

The bar is the same information as the colour: the end of the bar against the
target tick shows too slow or too fast without the colour.

### Colour

One classification gives the colour of the number, the arrow and the bar.

| Condition | Colour |
|---|---|
| no valid speed or target, stationary depth, descent, drift (below 30 % of the target), range not held long enough | normal information colour |
| ascent within the tolerance of the target | green |
| ascent below the tolerance, for 10 s | yellow |
| ascent above the tolerance, for 3 s | red |
| existing excessive ascent warning (`warnings.ascentRateHigh`, 30 m/min) | red, at once |

**Red on this field is relative to the target.** It appears at 1.3 m/min for a
target of 1 m/min, below the 15.1 m/min at which the depth reading turns red and
the 30 m/min of the warning. The depth reading and its ascent bar (the existing
indicator) are not changed and do not know the target. Red does not mean the same
in the two places; the position of the end of the bar against the target tick shows
the same deviation without the colour.

Constants (`ascent_guide.h`) and why:

| Constant | Value | Reason |
|---|---|---|
| tolerance | max(0.3 m/min, 20 % of the target) | The estimate varies by 0.08 m/min (5 cm depth motion) to 0.17 m/min (10 cm) standard deviation. 0.3 m/min is wide enough that these do not leave the range at a target of 1 m/min, and the colour of a stationary diver cannot reach the range with up to 10 cm of motion. 20 % is the request, and above 1.5 m/min it dominates. The tolerance is a user interface value, no safety limit. |
| range limits | on target from max(target - tolerance, 0.5 target) | A low target must not make a stationary depth "on target". |
| hysteresis | 50 % of the tolerance | The range is left only beyond that, so that noise at a limit does not flicker. |
| drift limit | max(0.15 m/min, 30 % of the target) | A speed below that is no ascent: neutral, not too slow (stationary at a depth with depth motion). A real, but very slow ascent is therefore not yellow either. |
| too slow persistence | 10 s | The estimate needs 6.1 s to 50 % and 9.3 s to 90 % of a step (6 to 9 s for the start of an ascent). A diver who accelerates over 10 s is never shown too slow, one who needs 20 s is (17 of 40 traces at 3 m/min). |
| too fast persistence | 3 s | With 0 s and a tolerance of 0.2 m/min, 7 % of the time at 10 cm depth motion were red although the target was held; with 0.3 m/min and 3 s there are no false red up to 15 cm. |
| grace time | 15 s | After a change of the target (a depth boundary) neither too slow nor too fast is shown, and the persistence starts after it. The estimate needs 9 s and the diver a few seconds to follow: without it every change of the target to a lower rate gave red for about 10 s although the diver followed at once. A diver who reacts after 40 s is shown red. |
| stop or ceiling margin | 3 m | No too slow while the depth is within 3 m of the next stop or of the ceiling, while a safety stop countdown is running, or if the decompression state is older than 2 minutes or not calculated yet. The deco state and the safety stop countdown are only read. |

Red (too fast) is not suppressed by a stop and the warning never waits for any of
this.

All the figures are from the host test with its assumptions, not from a unit.

## Settings compatibility

Header `0xFFFF0033`. Older settings are migrated: the configuration is "not set".
Everything else is kept. A reset of
the settings gives the same result. The stored configuration is 8 bytes:
`baseRate_dm`, `enable` (bits 0 to 2: the lines),
`depth_m[3]`, `rate_dm[3]`.
`LLC_AscentRate` was added behind the optional fields, so stored field numbers do
not change.

The settings are stored as a journal of records in the external flash, and the
loader (`ext_flash_read_settings()`) stops at a record whose header is newer than
the last one it has read. This is the behaviour of the base firmware for every
change of the settings header, it is not specific to this field. Two
consequences are worth knowing, because the guide adds a header version:

* After an update the old `0xFFFF0032` record is still the first one. Changes
  made after the first start are appended as `0xFFFF0033` records behind it. The
  next start reads the old record first and stops there, so those changes (all
  settings changed since the update, not only the targets) are lost if the unit
  is restarted without a normal shutdown. A normal shutdown (`gotoSleep()`)
  writes the active settings to the start of the settings area, which removes
  the old record. After an update, switch the unit off normally once before
  relying on the settings.
* A firmware without this feature reads only the part of a longer record which it
  knows and does not skip the rest, so its next save can start inside the
  `0xFFFF0033` record. After going back to an older firmware, switch off
  normally once and check the settings before relying on them.

Neither is changed by this feature. A change of the journal loader would affect
the settings of every version and is not part of it. Both follow from reading
the loader and the writer; they have not been tried on a unit.

## Tests

```
make test                          # state ids and ascent guide
make -C tests/ascent_guide report  # estimator and colour figures, example bars
make -C tests/ascent_guide render  # images of the field in build/images
```

The test covers the estimator (steady state, noise, transitions, depth motion,
lost/repeated/invalid samples, jitter, initialisation, stale data, gaps, jumps,
backwards and wrapping time, ring overflow), the target selection (every order
of entry, the depth of a line itself, overlapping lines, disabled and incomplete
lines, equal depths, no base rate, hysteresis in both directions), the
validation and the `!` markers (valid profiles are never marked, each invalid
configuration marks exactly the lines which prevent the target), the classification limits with hysteresis, persistence, grace time,
stop and ceiling input and warning precedence, the colour with depth traces (a
diver who holds the target, a stationary diver, start and stop of an ascent,
slow and fast ascents, a change of the target, an ascent along a ceiling), the
bar geometry and saturation, the unit conversion and number format, and that the
shapes stay inside the field and do not touch the texts. The images show the
shapes drawn by the painter interface and the text as boxes; they are not
captures of the firmware.

## Limitations

* Only the T7 screen; no sound or vibration feedback.
* The estimate follows depth motion of a few centimetres with a period of a few
  seconds. At 10 cm the colour is stable at the target in the model; at 20 cm a
  stationary diver can briefly be "on target".
* A very slow ascent (below 30 % of the target) is neutral, not yellow.
* "Too slow" waits at least 10 s, and 25 s after a change of the target.
* The host test covers the logic (estimator, target selection, validation and
  markers, classification, bar geometry). The text rendering (fonts, centring,
  clipping, flip), the menu editing flow, the redraw of the `!` markers and the
  field cycling are not covered by it and have to be checked in the simulator
  or on a unit.
* French, Italian and Spanish texts fall back to English.

## Hardware acceptance test

Use a pressure chamber or a controllable pressure source with a reference
pressure sensor (about 0.1 mbar resolution) for steps 1 to 5, a test tank or pool
with a marked line for step 6. Test an OSTC 4 and an OSTC 5, unflipped and
flipped.

1. Settings: update a unit with settings from the previous firmware. Check that
   the custom views and the standard field are unchanged, that the target rate is
   not set, that the target rate and the lines can
   be entered, survive a normal shutdown and restart (switch off normally once
   after the update first, see "Settings compatibility") and are reset by
   Reset all. Check the editing: checking a line continues with its depth and
   rate, an already checked line can be edited without unchecking it, the base
   rate stays editable, unchecking only unchecks and keeps the depth and rate of
   the line, checking it again shows these values in the depth and rate fields
   (a line never used shows 0, not set), and the page can be left at any point.
   Enter invalid values (the same depth twice, an enabled line without rate) and
   check that the `!` marker shows
   on exactly the lines which prevent the target, disappears as soon as the line
   is complete or unchecked, and that the display is neutral while there is no
   target. Repeat in metric and imperial.
2. Accuracy: stationary for 10 min (0.0, 0.1 at most, normal colour); ramps at
   0.5, 1, 2, 3, 6, 9, 12 m/min up and 1 and 10 m/min down. Record the display
   against the reference after 20 s. A descent shows a minus sign ("-1.0",
   "-10") with the down arrow, a stationary depth shows "0.0" without a sign,
   and an ascent shows no sign. Acceptance (proposal): within 0.1 m/min up to
   3 m/min, within 0.3 m/min above.
3. Response and colour: a ramp at the target (green, no yellow or red during the
   start and after the stop); 55 % of the target (normal colour, yellow after
   about 17 s); 150 % of the target (red after about 14 s). A stop: normal colour.
   Check that the bar against the target tick shows the same.
4. Target change: a profile with a line `<= 30 m` and a lower rate there; cross
   the boundary with a ramp that follows within 5 s (no yellow, no red), and one
   that does not (red after the 15 s grace time). Check that the target of the bar
   changes at 29.5 m on the way up and does not change back before 30.5 m on the
   way down.
5. Stop and ceiling: with a decompression obligation, ascend slowly along the
   ceiling and at the stops: never yellow. Ascend slower than the target between
   the stops, more than 3 m below the next stop: yellow after 10 s. Check a dive
   without deco (no stop information): yellow only as described. Also check the
   first minutes of a dive (deco state not yet calculated: no yellow), and the
   safety stop of a dive without deco: while the countdown runs, a slow drift
   upwards is never yellow.
6. Warning and the existing functions: ramp to above 30 m/min: red at once, the
   existing ascent graph, depth colour and warnings behave as before. Compare a
   simulated deco dive (ceiling, stops, TTS, planner) and a log of an identical
   profile with the previous firmware: no difference. Check that the red at the
   target-relative limit (for example 1.3 m/min for 1 m/min) does not appear at
   the depth reading.
7. Data loss: disturb the RTE link and check that `---` appears within 2 s and no
   0.0 is shown.
8. Usability: ascend along a line at 1 m/min and at the profile rates in calm and
   moving water. Check legibility, the bar at the target, the delay, the colour
   flicker, the difference between this bar and the bar of the depth field, and the
   behaviour at a deco stop, in OC and CCR.
9. Display: the field in all colour schemes, flipped display, imperial units, 1, 2
   and 3 digit numbers, saturation, no target, no data, warnings in the central box
   (ppO2 low, sensor), automatic return of the field, field cycling, the label
   and the unit line beneath it in English and German, metric and imperial ("m/min"
   and "ft/min"): check that the unit line follows the label, does not touch the
   number, and that the label stays clear of the bar track and the arrow heads of
   the saturated bar, in the flipped display as well (there the lines are 13 rows
   higher and the gap to the number is larger). Check the descent: a minus sign
   and the down arrow for "-3.0", "-9.9" and "-12" (the arrow clear of the number),
   in ft/min up to "-99", and for a descent of 100 ft/min or more the minus sign
   without the arrow, without the number touching the bar; "0.0" never has a sign.
10. Field cycle: in a dive (simulator or real), press the left button repeatedly
    from each standard field in turn. Check that the cycle visits every existing
    field in its previous order (only the fields which are available for the dive
    mode, as before), shows "Ascent rate" after the compass (after CO2 if that is
    enabled) and then the empty field, and starts again with the first field. Check
    that no other field is skipped or repeated. Select "Ascent rate" as standard
    field (Custom views > Field primary) and check that it is shown at the start of
    the dive and after the automatic return of the field, and that the previous
    standard field of an updated unit is unchanged. Check the same in the
    flipped display.

Report the firmware version, the unit, the results and any deviation.
