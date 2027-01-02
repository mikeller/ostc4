# Air breaks (hint)

An air break is a short period on a low ppO2 during a long decompression on a
high ppO2. It slows down the accumulation of CNS. The feature follows the usual
technical diving practice (for example IANTD style): once the CNS has reached
about 80 %, the diver alternates 5 minutes on a low ppO2 (about 0.5 bar) with
25 minutes on the high gas or setpoint.

The feature is off by default. It is a hint for the diver only: the
decompression calculation is not changed.

## Regime

* The regime starts when the CNS has reached the **CNS trigger** while a
  decompression stop is pending. A safety stop does not count.
* The diver then owes a break of **break time** on a ppO2 close to the **break
  ppO2**. After the break the diver stays **high ppO2 time** on the high gas or
  setpoint, then the next break is due, and so on.
* The regime ends when the decompression obligation ends, the dive ends or the
  feature is switched off. It does not end when the CNS falls below the trigger.
* The hint shows when to go on a break and when to go back to the high ppO2.

Defaults and ranges:

| Setting | Default | Range |
|---------|---------|-------|
| Air breaks | off | on / off |
| CNS trigger | 80 % | 20 .. 90 % |
| High ppO2 time | 25 min | 10 .. 60 min |
| Break time | 5 min | 3 .. 15 min |
| Break ppO2 | 0.50 bar | 0.21 .. 0.70 bar |

## What the hint uses, and what it does not do

* TTS and the decompression schedule do **not** model air breaks. They assume
  the dive stays on the high gas or setpoint, so a dive with air breaks takes
  longer than the TTS shows.
* On a closed circuit rebreather only the setpoints configured on the OSTC are
  considered for a break. On open circuit only the active OC gases are
  considered.
* On an eCCR in sensor mode the OSTC cannot switch the setpoint itself. The hint
  tells the diver to change the setpoint on the rebreather unit.
* PSCR is not supported. Gauge and apnea modes have no air break hint.

## Configuration

Configured on the surface, on the custom view options page of the menu (the page
of the compass, timer and ascent rate options), line **Air breaks**. The line
shows a tick box for the state and, when the feature is on, the settings as
`CNS trigger %`, `high time'/break time'` in minutes and the break ppO2 in bar,
for example `80% 25'/5' 0.50`.

Opening the line shows a page with the on / off switch and the four settings.
The number fields step through the allowed range and wrap around at its ends, so
no value outside of the range can be entered. The settings are saved when the
page is left. There is no entry in the dive menu in this version.

## Where it is implemented

| File | Content |
|------|---------|
| `Common/Inc/air_break_cfg.h` | configuration type, defaults and limits |
| `Discovery/Src/air_break.c`, `Discovery/Inc/air_break.h` | regime, sanitising of the configuration, stepping of the menu fields (standard C only, tested on the host) |
| `Discovery/Src/tMenuEditCvOption.c`, `tMenuCvOption.c`, `tMenuCvOptionText.c` | line and configuration page in the custom view options |
| `tests/air_break` | host test |
