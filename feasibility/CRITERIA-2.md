# Feasibility experiment, second design: criteria fixed before the final run

Written on 29 November 2026 after the brief's addendum 2, before the final run. It replaces the
go/no-go rules of [CRITERIA.md](CRITERIA.md) for the design that addendum 2 asks for. That
first document stays as it was written; its final run (seeds 700000 and up) was never made,
because addendum 2 changed the design before it.

Development runs on seeds 1 to 999 have been made with this design, and tuning on them is
allowed. The reported numbers come from **one** run on fresh seeds (below) with the code and the
network frozen at a named commit; whatever it shows goes into RESULTS.md, a no-go included, and
nothing is tuned after it. This document could change until that run, but no bar was lowered;
its first draft is the parent commit of the one that holds this version, and that commit's
message lists every change with its reason. If a rule here were changed after the run, the
change and the reason would go into RESULTS.md next to the original wording, and the original
verdict would be reported as well.

## What changed in the design (addendum 2)

The 1 kHz loop no longer reads the AI's perception (object tracks, lane position, side-slip).
It reads only fast signals, every 1 ms (`fs/fast.py`):

| signal | what | noise (1 sigma) |
|---|---|---|
| `zr[60]`, `zv[60]` | range and radial velocity of the nearest return in each of 60 zones of 1 degree from -30 to +30 degrees, sensor at the front bumper, maximum range 40 m; 2 ms old | 0.03 m, 0.1 m/s |
| `vw` | wheel speed | 0.02 m/s |
| `r`, `ay` | IMU yaw rate and lateral acceleration | 0.003 rad/s, 0.05 m/s^2 |
| `delta` | measured steering angle | 0.002 rad |

Every AI cycle builds a table (`fs/foresight2.py`):

- the prediction of its own drive for 1.2 s in 10 ms steps, with its own command timing: the
  speed, yaw rate, lateral acceleration and heading the fast signals should show; and a second
  prediction for the case that the AI stops answering, the controlled stop the loop then makes;
- per zone and step, a range threshold: a return closer than it is a trigger (the smallest
  expected range over the AI's own pose uncertainty, 3 sigma, and 10 ms either side, less
  0.3 m and 4%);
- imagined situations (a child stepping out of each gap of the parked row; an object
  appearing in the lane; a low-friction patch; a gust), each simulated until it would trigger.
  The trigger is the answer's **trigger region**: a cell (time slot, zone, 1 m range bin, the
  return's own radial speed in 1 m/s classes), or for the IMU (time slot, yaw-rate residual in
  0.04 rad/s bins, lateral-acceleration residual in 0.5 m/s^2 bins);
- per answer: 120 ms of commands from the network on the imagined situation, with their
  sensitivity to speed and yaw rate, and the **conditions** it was made for: speed within
  1.0 m/s and heading change since the observation within 0.04 rad of the imagined ones, and
  the surface (a range answer is not used while the IMU says the vehicle is sliding);
- the **validity window** of every answer is its time slot (the table is valid until 1.0 s
  after its observation);
- the **safer one**: every cell keeps one answer, chosen by imagination. The candidates are the
  answers of the cell's imagined situations and plain braking (for an IMU cell also keeping the
  AI's command). Each candidate is run against every situation of the cell, and for a child
  also against the same child stopping after 0.4 m or 1.0 m more, for 1.2 s (IMU: 0.6 s); the
  candidate with the best worst case is kept (clearance to the object, contact, leaving the
  space between the parked row and the oncoming car; for the IMU, lateral deviation, spin,
  leaving the road), and braking (IMU: keeping the command) wins ties. If cells of several
  deviating zones match in one tick and one of them says brake, the loop brakes;
- while a range answer runs, the loop checks that the imagined object's return is where the
  answer expects it (its zone plus or minus 1, its range within 0.5 m + 5%); if not for 3 ms, it
  brakes;
- no match: full braking for a range trigger; 4 m/s^2 for an IMU trigger (the vehicle may be
  sliding, and full braking takes the tyres' remaining side grip). The AI late (no command for
  150 ms): the controlled stop at once, the table's answers still used until they expire.

The fast loop's matching is a fixed number of lookups: for each deviating zone, one exact cell
read and, if nothing matched, its 8 neighbours (zone plus or minus 1, range bin plus or minus 1);
for the IMU, at most 9 reads; while an answer runs, 3 zone reads for the check. **Bound: at
most 60 x 9 = 540 cell reads in a tick for a range event, 9 for an IMU event.** The run records
the largest number of reads in any tick.

## What is compared

Six vehicles drive every scenario with the same network and the same AI timing:

| vehicle | role | what it does |
|---|---|---|
| normal | demo vehicle 1 | the AI's command, held between cycles; if the AI is silent for 0.25 s, a controlled stop from fast signals |
| brake-latch | demo vehicle 3 ("brake rule") | normal + a 1 kHz emergency-brake rule on the same fast signals: full braking when a closing return in the vehicle's own corridor has a time to collision within its stopping time plus 0.5 s, or when the yaw rate leaves the steering's steady-state yaw rate by 0.12 rad/s for 5 ms; held until standstill or 0.3 s after the trigger ended |
| brake-hand | variant of the brake rule | the same, but the braking ends when the AI's first command made after the trigger arrives |
| **foresight** | demo vehicle 2 (primary) | normal + the table; on a trigger it applies the matching answer in the same tick; no match: braking; the AI late: the controlled stop at once, with the table's answers until they expire |
| foresight-brake | counterfactual, not a demo vehicle | foresight with the answers removed: the same triggers, always the no-match braking. Used for the false-match rate |
| oracle | reference, not a demo vehicle | the network evaluated every 1 ms on live perception, with no delay |

**AI timing.** Primary: a cycle every 100 ms; the command and the table both take effect 100 ms
after the observation they were made from (the AI uses its whole cycle). Secondary, reported
but not used for the verdict: command after 20 ms, table after 60 ms (the timing of
CRITERIA.md). Reason, decided on development runs and disclosed: with a 20 ms command the
normal vehicle was almost as good as the oracle, so the experiment could not tell whether
not waiting for the AI helps; the brief's thesis is about an AI that is slow.

Classes and final sizes (primary timing): child 600, object 600, slip 600, gust 200
(situations the AI imagines); ooc 200 (out of catalogue: a pedestrian crossing from the left, a
fast animal, a runner at a shallow angle; **never imagined**); kill 200 (the AI process dies
mid-drive and is restarted later; in 60% a child steps out around the time it dies). The first
criteria had child 500, object 200, slip 400. The three classes in which braking alone can fail
were raised to 600 each after the development runs showed differences of a few percentage
points between the vehicles, so that the 5-point difference G3 asks for can be told apart from
chance at p < 0.01; the others keep their sizes. Secondary timing: child 200, object 200, slip
200, gust 100, ooc 100, kill 100 (the first scenarios of each class, the same seeds).

**Final seeds**: 900000 + 10000 x class index + i, never used before.

## Measures

- **Trigger (event)**: a range deviation (a zone below its threshold for 3 ms in a row) or an
  IMU residual (yaw rate off the prediction by more than 0.05 rad/s plus 10% of the predicted
  yaw rate, or lateral acceleration by more than 0.8 m/s^2 plus 10% of the predicted value, for
  4 ms in a row), counted when it starts after 50 ms of quiet. An event ends when
  the AI's command made from an observation after the event's start arrives.
- **Hazard events** are events from the moment the hazard could first be sensed (the first
  return from the object in a zone, its first track, or the start of the patch or gust) to the
  end of the run. Events before it are **false triggers**, reported per scenario and per km.
- **Match rate**: hazard events in which the loop applied a prepared answer, divided by hazard
  events. A prepared answer can be the network's (steering and braking), or braking, or keeping
  the AI's command, when that was the safer one; the split is reported. Also: matched in the
  event's first tick, and the delay to the match.
- **Fallback rate**: hazard events in which no answer was applied and the loop only braked,
  divided by hazard events (match rate + fallback rate = 1). Also: the share of event time
  spent braking without an answer.
- **False match** (a prepared answer applied where braking would have done better): a scenario
  in which foresight applied at least one answer other than braking, and foresight-brake, on
  the same scenario, did better: it did not fail where foresight failed, or both collided and
  its impact speed was at least 1 m/s lower. **False-match rate**: false-match scenarios divided
  by scenarios with at least one applied answer other than braking. The reverse case (the
  answer avoided a failure that braking alone had, or lowered the impact speed by at least
  1 m/s) is reported as "answer helped".
- **Failure**: child, object, ooc, kill: a collision (the object, a parked car, the oncoming
  car, the road edge) or a spin. slip, gust: a spin or leaving the road. **Collisions** are
  reported for every vehicle and class, with 95% Wilson intervals.
- **Agreement**: while one of the network's answers is applied, its difference from the
  network's own output on live perception (steering, acceleration).
- **Reaction time**: from the first moment the hazard could be sensed to the first change of
  the applied command (steering by more than 0.01 rad, or acceleration down by more than
  1 m/s^2). Also stopping distance and impact speed.
- **Matching cost**: the largest number of cell reads in one tick, over the whole run; table
  size (cells, imagined situations) per cycle.
- **Every class against all three demo vehicles**: failures of the AI alone (normal), the AI
  with the brake rule (both variants) and foresight, on the same seeds, with an exact two-sided
  McNemar test of foresight against each of them (foresight worse, foresight better, p).
- **Did foresight act differently?** Tick by tick on the same seed, foresight's applied command
  against what the AI alone and the brake rule applied at the same tick (it differs when the
  steering differs by more than 0.01 rad or the acceleration demand by more than 1 m/s^2, or
  when that baseline had already failed). Reported per class: scenarios with an applied answer;
  of those, the scenarios in which the answer differed from both baselines; the share of answer
  ticks that differed from both; the same for any intervention (an answer, braking without one,
  the controlled stop); and the answer ticks by kind (the network's answer, braking, keeping the
  AI's command). A tie with the AI alone that comes from foresight rarely acting is not a
  result, and this measure is there to show it.

## Go / no-go

- **G1 match.** Over the in-catalogue classes pooled, foresight's match rate is at least 80% of
  hazard events, and at least 60% in each in-catalogue class.
- **G2 agreement.** While the network's answers are applied, the median steering difference
  from the network on live perception is at most 0.02 rad and the median acceleration
  difference at most 1.0 m/s^2.
- **G3 beats the brake rule.** In at least one class where braking alone fails (the better
  brake-rule vehicle fails in at least 10% of the scenarios), foresight fails at least 5
  percentage points less often than the better of brake-latch and brake-hand (for slip and gust
  also than normal), with an exact two-sided McNemar test on the paired scenarios giving
  p < 0.01. "Better" is chosen after the run, which favours the brake rule. The brake rule
  decides the verdict; the comparison with the AI alone is reported for every class but
  cannot pass G3 by itself.
- **G4 no harm.** In no class does foresight fail more than 1 percentage point more often than
  normal, or than foresight-brake.
- **G5 false matches.** Pooled over all six classes, the false-match rate is at most 5%, and it
  is smaller than the "answer helped" rate. Every false-match scenario is listed with what
  happened.
- **Check (not a criterion, a defect if it fails):** the largest number of cell reads in a tick
  is within the stated bound (540).

If G1 or G3 fails, the answer is "stop", as the brief says. If G2, G4 or G5 fails, the answer
is also "stop", because a demo built on it would not be honest. The secondary timing and the
counterfactual vehicle are reported but cannot rescue a failed criterion.

## What this experiment cannot show

It runs on the host in Python, not on QNX, so its times are simulated times and nothing in it
is a measurement of QNX. The same author wrote the reality generator and the imagination,
which biases the match rate upward however carefully the two are kept apart; the
out-of-catalogue class shows what happens when reality leaves the catalogue. The fast signals
are an idealised range sensor (one return per zone, no clutter, no rain), so the false-trigger
rate here is a lower bound.
