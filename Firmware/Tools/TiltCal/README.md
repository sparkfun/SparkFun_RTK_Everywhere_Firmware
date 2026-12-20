# Tilt geometry calibration

Measures, on a real unit, the vectors the tilt IMU needs:

- **Club vector**: pole tip to antenna phase center. If it is wrong, tilted points read high or low.
- **Lever arm**: IMU origin to antenna phase center (`LEVER_ARM` in the installed frame, `LEVER_ARM2` in the
  IMU sensor frame).
- **Install rotation**: raw IMU sensor frame to installed frame, as a check of `INSTALL_ANGLE`.

It also reports how high the IMU's own tip position reads at each lean angle.

The firmware side is `TiltCal.ino`. The session runs on the unit with audio cues and is saved to LittleFS.
Pull the file over USB and analyze it on a PC.

## What you need

- A tilt unit (Facet FP with IM19 or IM26, or Torch) running this firmware, with tilt compensation on
  and the correct pole length set
- RTK Fix (NTRIP or radio corrections), open sky
- A fixed mark the pole tip can't slip from: a survey nail, punch mark or a divot in concrete
- 10 to 15 minutes

## Start a session

1. Connect to the USB console. Open **System > Debug hardware > 30) Tilt geometry calibration**.
2. Choose **1** to start now, or **2** to start at the next power on (for the field, without a laptop).
   Auto-start clears itself once a session completes.
3. Close the menus. The unit records only while the menus are closed.

## In the field

Put the pole tip on the mark and keep it there for the whole session. Wait for RTK Fix and, if tilt
compensation is on, rock the pole until tilt compensation starts as usual.

**Static poses.** Hold the pole plumb (bubble centered) and still until the chime. Then lean it to about
15, 30 and 45 degrees and walk around the mark, holding still at each angle until the chime. Every new
angle and direction is recorded once: 3 plumb poses (lean away between them) plus 8 directions at each
angle, 27 in all.

| Sound | Meaning |
|---|---|
| Slow low ticks | Getting close to an angle that is still needed |
| Faster ticks | Closer |
| Fast high ticks | At the angle: hold still |
| Slow high ticks (once a second) | Holding: recording, about 5 seconds |
| Rising chime | Pose recorded: move to another angle or direction |
| Falling notes | Moved too early: pose dropped, hold again |
| Low double beep | Already have this angle and direction: lean another way |
| Long low beep every 5 seconds | Waiting: no RTK Fix or no IMU data (the console says which) |
| Rising arpeggio | Step done |

On the Facet FP the ticks also rise in pitch as you get closer. The Torch has one pitch, so go by the tick rate.

**Twist** (three short beeps). Hold the pole near plumb, tip on the mark, and twist it back and forth about
its own axis, quickly. A short high beep marks each 20%. The arpeggio means done.

**Rock** (two long beeps). Keep the tip on the mark and rock the pole back and forth up to about 30 degrees,
changing direction (front-back, side to side, diagonals). The fanfare means the session is complete.

At the end of the static poses the unit prints its own vertical fit to the console, if one is connected.

## Pull and analyze

```
python tiltcal_pull.py COM72 --out sessions
python tiltcal_analyze.py sessions/tiltcal_01.csv
```

`tiltcal_pull.py` drives the menus, checks every file's length and CRC, and saves it. Use `--listen` to
press the keys yourself. Delete old sessions from the menu (**e**) once they are pulled: a session is about
1 to 2MB and LittleFS holds about 3.5MB.

Needs Python 3 with `numpy` and `pyserial` (`matplotlib` for `--plot`).

## Reading the results

- **Full fit** uses roll, pitch and heading and is the one to use. The **vertical fit** (also run on the unit)
  needs no heading but is noisier, since GNSS height is noisier than horizontal position.
- **Measured CLUB_VECTOR** compared with the configured one: a length difference is a pole length or phase
  center error. Horizontal terms mean the antenna is off the pole axis in the IMU frame.
- **Up vs plumb** in the IMU tip table is the clearest sign of reading high: it compares the IMU's tip height
  when tilted with its height when plumb, and doesn't depend on the fitted tip.
- **Raw to installed rotation** should match `INSTALL_ANGLE` (for `0,180,0`, a 180 degree turn about Y).
- **Lever arm** comes from the static fit minus the IMU origin found in the twist and rock steps. Its error is
  mostly the static fit's. GNSS errors are correlated over minutes, so run two or three sessions and
  compare before changing any value in `settings.h`.

## CSV rows

| Row | Fields |
|---|---|
| `H` | key, value: firmware, IMU firmware, install angle, lever arm, pole length, phase center |
| `G` | ms, time of day, lat, lon, ellipsoid height, horizontal accuracy, fix type, carrier solution, SIV |
| `N` | ms, IMU time (hhmmss.sss), IMU tip lat, lon, height, roll, pitch, heading (radians), status |
| `M` | ms, IMU time, accelerometer x y z (g), gyro x y z (rad/s), IMU sensor frame |
| `P` | one averaged static pose (columns listed in the file header) |
| `E` | ms, step, event |
| `R` | results of the fit run on the unit |

`N` and `M` rows are logged at 5Hz during the static poses and at the full rate (100Hz) during twist and rock.
