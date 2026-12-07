# Feasibility experiment: criteria fixed before the results

Written on 29 November 2026, before any evaluation run and while the network was still
training. Committed before the evaluation, so the commit history shows these rules were not
fitted to the numbers. Tuning (box widths, anomaly thresholds, grids) is allowed on
development seeds 1 to 999 only. The reported numbers come from one run on fresh seeds
700000 and up, with the code and network frozen at a named commit. If a criterion is changed
after that, the change and the reason go into RESULTS.md next to the original wording.

## What is compared

Six vehicles drive every scenario, all with the same network (the AI):

| vehicle | what it does |
|---|---|
| normal | the AI every 100 ms; its command arrives 20 ms after its observation and is held |
| brake-latch | normal + a 1 kHz brake rule: full braking on a predicted conflict with a detected object or on a yaw/side-slip anomaly, held until standstill or until the conflict has gone for 0.3 s |
| brake-hand | the same rule, but the braking ends when the AI's first command made after the trigger arrives |
| **foresight** (primary) | the AI every 100 ms also publishes a table of prepared responses (60 ms after its observation); a 1 kHz loop matches live data against it and applies the match in the same tick; no match: full braking; otherwise identical to normal |
| foresight-full (secondary) | foresight that also follows the AI's predicted nominal trajectory with its affine laws at 1 kHz |
| oracle | the AI evaluated every 1 ms on live data; an upper bound, not a demo vehicle |

Classes: child, object, slip, gust (in the catalogue the AI imagines); ooc (out of
catalogue: crossing from the left, a fast animal, a runner at a shallow angle); kill (the AI
process dies mid-drive and is restarted later). Final sizes: child 500, object 200, slip 400,
gust 200, ooc 200, kill 200.

## Measures

- **Event**: the first hazard the foresight loop notices in a scenario (a new or changed
  object, or the anomaly detector firing). Reported: events per scenario class.
- **Match rate**: events in which the loop applied a prepared response before the AI's own
  command took over, divided by events. Also: matched in the first tick of the event, and the
  delay to the match.
- **Fallback**: events in which the loop braked because nothing matched, for at least one tick.
- **Agreement**: on ticks where a prepared response is applied, its difference from the
  network's own output on the live data (steering in rad, acceleration in m/s^2).
- **Failure**: child, object, ooc, kill: any collision (the object, a parked car, the oncoming
  car, the road edge) or a spin. slip, gust: a spin or leaving the road; "left its lane"
  (|ey| > 0.85 m) is reported separately and is not a failure.
- **Reaction time**: from the tick the hazard became observable (object detected; patch or
  gust began) to the first tick the applied command changed (steering by more than 0.01 rad
  or acceleration by more than 1 m/s^2 downward).
- Impact speed, stopping distance, minimum clearance.

## Go / no-go

- **G1 match.** Over the in-catalogue classes pooled, foresight's match rate is at least 80%,
  and at least 60% in each in-catalogue class.
- **G2 agreement.** In matched events the median steering difference is at most 0.02 rad and
  the median acceleration difference at most 1.0 m/s^2.
- **G3 beats the brake rule.** In at least one class where braking alone fails (the better
  brake-rule vehicle fails in at least 10% of the scenarios), foresight fails at least 5
  percentage points less often than the better of brake-latch and brake-hand (for slip and
  gust also than normal, which is a brake rule that ignores slip), with an exact two-sided
  McNemar test on the paired scenarios giving p < 0.01. "Better" is chosen after the run,
  which favours the brake rule.
- **G4 no harm.** In no class does foresight fail more than 1 percentage point more often
  than normal. The scenarios where foresight fails and both brake-rule vehicles do not are
  listed, with what happened.

If G1 or G3 fails, the experiment's answer is "stop": the user's instruction is to stop and
report. If G2 or G4 fails, the answer is also "stop", because a demo built on it would not be
honest. The secondary vehicle (foresight-full) is reported but cannot rescue a failed
criterion of the primary one.

## What this experiment cannot show

It runs on the host in Python, not on QNX, so its times are simulated times. The reality
generator was written by the same author as the imagination, which biases the match rate
upward however carefully the two are kept apart; the out-of-catalogue class and the
sensitivity runs are there to show how the numbers fall when reality leaves the catalogue.
