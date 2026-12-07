# Feasibility experiment: results

**Verdict: NO-GO.** On the held-out seeds Foresight does not beat the brake rule in any class
where braking alone fails, which is the brief's condition (criterion G3). With the child it fails
in 15.7% of the scenarios against 15.8% for the better brake rule (paired: 7 worse, 8 better,
p = 1). With the object in the lane: 13.0% against 13.8% (16 worse, 21 better, p = 0.51). In the
slip class it beats the brake rule by far (9.8% against 21.0%), but not the AI alone (9.7%), and
G3 asks for both there. Its match rate on the imagined classes is 75.8%, below G1's 80%. It does
no harm (G4), its prepared answers seldom did worse than braking would have (G5: 11 of 780
scenarios with an answer other than braking, against 25 where they did better), and the matching
stayed well inside its bound (at most 135 cell reads in a tick; the bound is 540). As the brief
says, work stops here until the user decides. With a fast AI (the secondary timing, reported
but not used for the verdict) the answer is the same: G1 and G3 fail there too.

Host simulation in Python and NumPy on the development PC, 29 November 2026. Simulated time,
simulated vehicles and sensors; nothing here ran on QNX, and nothing here is a measurement of
QNX or a comparison of operating systems.

## What was run

- **Code and network**: commit `9a9e4cc` of this repository (the freeze commit). Its message
  lists every change made to [CRITERIA-2.md](CRITERIA-2.md) since its first draft (commit
  `f55f4d8`), with the reason for each; no bar was lowered. The run used a copy of that commit's
  files, checked identical by SHA-256 before it started.
- **Criteria**: [CRITERIA-2.md](CRITERIA-2.md) at `9a9e4cc`, committed before the final run.
  (The first design's [CRITERIA.md](CRITERIA.md) was never run to a final result; addendum 2
  replaced that design.)
- **One final run**, started 29 November 15:10 UTC, on held-out seeds
  900000 + 10000 x class index + i, never used during development. Paired: the six vehicles of a
  scenario ran in one job on the same seed, so they met the same world and the same sensor noise,
  and their commands were compared tick by tick. Primary AI timing (the command and the table
  100 ms after the observation): child 600, object 600, slip 600, gust 200, ooc 200, kill 200.
  Secondary timing (command after 20 ms, table after 60 ms): the first child 200, object 200,
  slip 200, gust 100, ooc 100, kill 100 of the same seeds. Nothing was tuned after it.
- **Raw results and full reports**: [results/](results/) (`final-primary.jsonl.gz`,
  `final-secondary.jsonl.gz`, and for each the report as `.md` and `.json`).
- **Reproduce**: `python3 -m venv .venv && .venv/bin/pip install numpy`, then from
  `feasibility/`:
  `OPENBLAS_NUM_THREADS=1 ../.venv/bin/python evaluate.py run --net net.npz --paired --out p.jsonl --sizes child=600,object=600,slip=600,gust=200,ooc=200,kill=200`
  and `evaluate.py report p.jsonl --md p.md --json p.json`; for the secondary timing add
  `--cfg L=0.02,LF=0.06` and the smaller sizes. The primary run took 2 h 15 min on 19 worker
  processes (42.7 host-hours), the secondary 54 min (17.2 host-hours); NumPy 2.5.5, Python 3.14.4.

## The numbers the brief asks for (primary timing, held-out seeds)

Match rate: hazard events in which the loop applied a prepared answer. False-match rate:
scenarios in which an applied answer other than braking did worse than braking on the same
triggers would have. Fallback rate: hazard events with no prepared answer (the loop braked).
Failures: collisions, spins and road departures, per vehicle; ooc is the class the AI never
imagined.

| class | n | match rate | false-match rate | fallback rate | AI alone fails | AI + brake rule fails (better variant) | foresight fails | foresight vs brake rule: worse / better, p |
|---|---|---|---|---|---|---|---|---|
| child | 600 | 60.4% (244/404) | 13.3% (6/45) | 39.6% | 95 (15.8%) | 95 (15.8%, brake-hand) | 94 (15.7%) | 7 / 8, p = 1 |
| object | 600 | 75.3% (1165/1548) | 2.1% (2/97) | 24.7% | 86 (14.3%) | 83 (13.8%, brake-hand) | 78 (13.0%) | 16 / 21, p = 0.51 |
| slip | 600 | 78.2% (629/804) | 0.2% (1/520) | 21.8% | 58 (9.7%) | 126 (21.0%, brake-hand) | 59 (9.8%) | 1 / 68, p = 2.4e-19 |
| gust | 200 | 98.2% (224/228) | 0.0% (0/109) | 1.8% | 2 (1.0%) | 3 (1.5%, brake-hand) | 1 (0.5%) | 0 / 2, p = 0.5 |
| ooc | 200 | 28.7% (46/160) | 0.0% (0/3) | 71.2% | 17 (8.5%) | 17 (8.5%, brake-hand) | 14 (7.0%) | 0 / 3, p = 0.25 |
| kill | 200 | 67.1% (51/76) | 33.3% (2/6) | 32.9% | 20 (10.0%) | 17 (8.5%, brake-latch) | 15 (7.5%) | 3 / 5, p = 0.73 |


## Against the criteria

- G1 match: FAIL (pooled 75.8%; child 60.4%, object 75.3%, slip 78.2%, gust 98.2%)
- G2 agreement: pass (median steering 0.009 rad, acceleration 0.05 m/s^2)
- G3 beats the brake rule: FAIL []
- G4 no harm: pass
- G5 false matches: pass (rate 1.4%, helped 3.2%)
- bound check: ok
- **NO-GO**

Scenarios where foresight fails and both brake rules do not: 15
- {'cls': 'child', 'seed': 900258, 'end': 'object', 'impact': 7.73, 'answers': ['brake', 'brake'], 'detail': {'vmax': 1.228192352707957, 'theta': 14.526668354140163, 'stops': False, 'depth': 0.2849369932146522}}
- {'cls': 'child', 'seed': 900349, 'end': 'object', 'impact': 3.24, 'answers': [], 'detail': {'vmax': 3.35658216076159, 'theta': 4.602952810887224, 'stops': True, 'depth': 0.22917260070565507}}
- {'cls': 'child', 'seed': 900402, 'end': 'parked', 'impact': 6.46, 'answers': ['brake'], 'detail': {'vmax': 1.6091949008530633, 'theta': 2.9868799499506555, 'stops': False, 'depth': 0.35844242906553153}}
- {'cls': 'kill', 'seed': 950098, 'end': 'object', 'impact': 11.09, 'answers': [], 'detail': {'vmax': 3.18046633986988, 'theta': 10.18327370397548, 'stops': False, 'depth': 0.7632521230993299}}
- {'cls': 'object', 'seed': 910018, 'end': 'object', 'impact': 4.11, 'answers': [], 'detail': None}
- {'cls': 'object', 'seed': 910088, 'end': 'object', 'impact': 2.15, 'answers': ['brake', 'brake'], 'detail': None}
- {'cls': 'object', 'seed': 910203, 'end': 'object', 'impact': 2.46, 'answers': ['brake'], 'detail': None}
- {'cls': 'object', 'seed': 910215, 'end': 'parked', 'impact': 9.04, 'answers': ['brake'], 'detail': None}
- {'cls': 'object', 'seed': 910244, 'end': 'object', 'impact': 3.89, 'answers': ['brake'], 'detail': None}
- {'cls': 'object', 'seed': 910290, 'end': 'object', 'impact': 3.65, 'answers': ['brake', 'brake'], 'detail': None}
- {'cls': 'object', 'seed': 910333, 'end': 'parked', 'impact': 9.17, 'answers': ['brake', 'brake'], 'detail': None}
- {'cls': 'object', 'seed': 910337, 'end': 'object', 'impact': 3.98, 'answers': [], 'detail': None}
- {'cls': 'object', 'seed': 910347, 'end': 'object', 'impact': 2.88, 'answers': ['brake', 'gust'], 'detail': None}
- {'cls': 'object', 'seed': 910377, 'end': 'object', 'impact': 8.47, 'answers': [], 'detail': None}
- {'cls': 'object', 'seed': 910536, 'end': 'spin', 'impact': 9.29, 'answers': ['brake', 'brake'], 'detail': None}

## Every class against the AI alone and the AI with the brake rule

"worse": foresight failed and the other did not; "better": the reverse. The brake rule for the verdict is the better of its two variants in each class (chosen after the run, which favours it).

| class | n | AI alone fails | brake-latch | brake-hand | foresight | vs AI alone: worse / better / p | vs brake-latch | vs brake-hand | vs the brake rule (better variant) |
|---|---|---|---|---|---|---|---|---|---|
| child | 600 | 95 (15.8%) | 112 | 95 | 94 (15.7%) | 9 / 10 / 1 | 15 / 33 / 0.013 | 7 / 8 / 1 | brake-hand: 7 / 8 / 1 |
| object | 600 | 86 (14.3%) | 104 | 83 | 78 (13.0%) | 22 / 30 / 0.33 | 32 / 58 / 0.008 | 16 / 21 / 0.51 | brake-hand: 16 / 21 / 0.51 |
| slip | 600 | 58 (9.7%) | 369 | 126 | 59 (9.8%) | 2 / 1 / 1 | 0 / 310 / 9.6e-94 | 1 / 68 / 2.4e-19 | brake-hand: 1 / 68 / 2.4e-19 |
| gust | 200 | 2 (1.0%) | 9 | 3 | 1 (0.5%) | 0 / 1 / 1 | 0 / 8 / 0.0078 | 0 / 2 / 0.5 | brake-hand: 0 / 2 / 0.5 |
| ooc | 200 | 17 (8.5%) | 24 | 17 | 14 (7.0%) | 0 / 3 / 0.25 | 0 / 10 / 0.002 | 0 / 3 / 0.25 | brake-hand: 0 / 3 / 0.25 |
| kill | 200 | 20 (10.0%) | 17 | 18 | 15 (7.5%) | 1 / 6 / 0.12 | 3 / 5 / 0.73 | 1 / 4 / 0.38 | brake-latch: 3 / 5 / 0.73 |

## Did Foresight act differently?

Tick by tick on the same seed: a tick "differs" from a baseline when the applied steering differs by more than 0.01 rad or the acceleration demand by more than 1 m/s^2 (or the baseline had already failed). "Both" is the AI alone and the brake rule of the class (its better variant).

| class | scenarios | with an applied answer | answer differed from both (scenarios) | answer ticks that differed from both | first answer tick differed from both | any intervention differed from both (scenarios) | answer ticks: network / brake / hold |
|---|---|---|---|---|---|---|---|
| child | 600 | 208 | 207 (99.5%) | 32945 of 34748 (94.8%) | 204 of 208 | 439 (73.2%) | 3357 / 29335 / 2056 |
| object | 600 | 574 | 367 (63.9%) | 116993 of 179070 (65.3%) | 177 of 574 | 502 (83.7%) | 5890 / 163891 / 9289 |
| slip | 600 | 520 | 44 (8.5%) | 5471 of 90234 (6.1%) | 10 of 520 | 421 (70.2%) | 5111 / 612 / 84511 |
| gust | 200 | 121 | 53 (43.8%) | 7934 of 30856 (25.7%) | 27 of 121 | 127 (63.5%) | 16106 / 2593 / 12157 |
| ooc | 200 | 35 | 35 (100.0%) | 5550 of 6221 (89.2%) | 35 of 35 | 153 (76.5%) | 258 / 5963 / 0 |
| kill | 200 | 49 | 49 (100.0%) | 13265 of 17329 (76.5%) | 48 of 49 | 200 (100.0%) | 1054 / 16275 / 0 |

## Why

**Not waiting for the AI is worth something in this simulator; the oracle shows it.** The same
network evaluated every millisecond on live perception fails in 11.5% of the child scenarios
against 15.8% for the AI alone, and in 9.3% of the object scenarios against 14.3%. That gap is
what Foresight was meant to close, and it closes almost none of it (15.7% and 13.0%). The run
shows three reasons.

1. **At the moment of a trigger, the fast signals say too little to choose the network's
   answer.** A trigger is a return in a zone, at a range, with a radial speed. Many imagined
   children give the same cell, and they need different answers: one keeps walking, one stops.
   Chosen to be safe against all of them, the answer is plain braking in most cells. Of the
   ticks on which Foresight applied a prepared answer, 84% were braking and 10% the network's own
   answer with the child; 92% braking and 3% the network's answer with the object. Foresight
   does act: in 207 of the 208 child scenarios with an applied answer, the answer differed at
   some tick from what both the AI alone and the brake rule did. So the tie is not from rarely
   acting. What it does is what a brake rule does, and it ends where the brake rule ends. Where
   the network's own answers were applied with a child, they did worse than braking in 6
   scenarios and better in 3.
2. **A child is slow to tell apart from the car it steps out from.** The range thresholds must
   allow for the AI's own position and heading uncertainty. So a child near the face of a parked
   car becomes a trigger only once it is well into the lane: Foresight's median reaction with the
   child is 164 ms after the child could first be sensed (the oracle's 34 ms, the AI alone's
   209 ms). An object appearing in the lane triggers at once (4 ms), but the brake rule reacts at
   once too (2 ms), and the safer answer to it is mostly braking.
3. **In a slip the AI alone is already good enough.** Counter-steering 100 to 200 ms later than
   the oracle loses almost nothing in this vehicle model (AI alone 9.7%, oracle 9.3%). What fails
   is braking in a slide: the brake rule's two variants fail in 21.0% and 61.5% of the slip
   scenarios. The safer answer to most IMU triggers was keeping the AI's command (586 of 629
   matches), so Foresight followed the AI alone (9.8%).

Where Foresight did best is the AI's death: 7.5% against 10.0% for the AI alone (1 worse,
6 better, p = 0.12) and 8.5% for the better brake rule (3 worse, 5 better, p = 0.73), from
starting the controlled stop at once and braking on prepared triggers. That is not significant,
and in that class the brake rule fails in fewer than 10% of the scenarios, so G3 does not apply
there. The never-imagined class (ooc) behaved as it should: 71% of its triggers found no
prepared answer and the loop braked; 43 of its 46 matches were prepared braking; Foresight failed
in 7.0% against 8.5% for both baselines.

**What could change the answer** (not tried: nothing is tuned after the final run, and each is
the user's decision). A trigger that says more: a per-zone tracker giving the return's sideways
speed, or a fast coarse object detector, so that fewer cells collapse to braking. A slower AI:
the gap between the AI alone and the oracle should grow with the AI's delay; at 100 ms it is 4 to
5 points. Or a narrower claim that this run does support: a fast loop that does no harm, keeps
working when the AI dies, and brakes on what it cannot explain. That is not the brief's thesis,
and the brake rule alone comes close to it.

## Detail

### Failures by vehicle

| class | n | normal | brake-latch | brake-hand | foresight | foresight-brake | oracle |
|---|---|---|---|---|---|---|---|
| child | 600 | 15.8% [13.1-19.0] | 18.7% [15.8-22.0] | 15.8% [13.1-19.0] | 15.7% [13.0-18.8] | 15.7% [13.0-18.8] | 11.5% [9.2-14.3] |
| object | 600 | 14.3% [11.8-17.4] | 17.3% [14.5-20.6] | 13.8% [11.3-16.8] | 13.0% [10.5-15.9] | 13.7% [11.1-16.6] | 9.3% [7.3-11.9] |
| slip | 600 | 9.7% [7.6-12.3] | 61.5% [57.5-65.3] | 21.0% [17.9-24.4] | 9.8% [7.7-12.5] | 12.2% [9.8-15.0] | 9.3% [7.3-11.9] |
| gust | 200 | 1.0% [0.3-3.6] | 4.5% [2.4-8.3] | 1.5% [0.5-4.3] | 0.5% [0.1-2.8] | 1.0% [0.3-3.6] | 0.0% [0.0-1.9] |
| ooc | 200 | 8.5% [5.4-13.2] | 12.0% [8.2-17.2] | 8.5% [5.4-13.2] | 7.0% [4.2-11.4] | 7.0% [4.2-11.4] | 4.5% [2.4-8.3] |
| kill | 200 | 10.0% [6.6-14.9] | 8.5% [5.4-13.2] | 9.0% [5.8-13.8] | 7.5% [4.6-12.0] | 7.5% [4.6-12.0] | 10.5% [7.0-15.5] |

How they ended (failures by kind):

- child: normal {'object': 87, 'ok': 505, 'oncoming': 8}; brake-latch {'object': 79, 'ok': 488, 'oncoming': 6, 'spin': 27}; brake-hand {'object': 86, 'ok': 505, 'oncoming': 9}; foresight {'object': 85, 'ok': 506, 'oncoming': 8, 'parked': 1}; foresight-brake {'object': 85, 'ok': 506, 'oncoming': 8, 'parked': 1}; oracle {'object': 67, 'ok': 531, 'oncoming': 2}
- object: normal {'object': 83, 'ok': 514, 'parked': 1, 'spin': 2}; brake-latch {'object': 86, 'ok': 496, 'spin': 18}; brake-hand {'object': 70, 'ok': 517, 'parked': 8, 'road': 1, 'spin': 4}; foresight {'object': 68, 'ok': 522, 'parked': 5, 'road': 1, 'spin': 4}; foresight-brake {'object': 72, 'ok': 518, 'parked': 5, 'road': 1, 'spin': 4}; oracle {'object': 56, 'ok': 544}
- slip: normal {'ok': 542, 'road': 55, 'spin': 3}; brake-latch {'ok': 231, 'road': 236, 'spin': 133}; brake-hand {'ok': 474, 'road': 90, 'spin': 36}; foresight {'ok': 541, 'road': 56, 'spin': 3}; foresight-brake {'ok': 527, 'road': 70, 'spin': 3}; oracle {'ok': 544, 'road': 52, 'spin': 4}
- gust: normal {'ok': 198, 'spin': 2}; brake-latch {'ok': 191, 'spin': 9}; brake-hand {'ok': 197, 'spin': 3}; foresight {'ok': 199, 'spin': 1}; foresight-brake {'ok': 198, 'spin': 2}; oracle {'ok': 200}
- ooc: normal {'object': 16, 'ok': 183, 'road': 1}; brake-latch {'object': 17, 'ok': 176, 'spin': 7}; brake-hand {'object': 16, 'ok': 183, 'road': 1}; foresight {'object': 14, 'ok': 186}; foresight-brake {'object': 14, 'ok': 186}; oracle {'object': 9, 'ok': 191}
- kill: normal {'object': 20, 'ok': 180}; brake-latch {'object': 17, 'ok': 183}; brake-hand {'object': 18, 'ok': 182}; foresight {'object': 15, 'ok': 185}; foresight-brake {'object': 15, 'ok': 185}; oracle {'object': 19, 'ok': 179, 'oncoming': 2}

### Foresight's triggers, matches and fallbacks

| class | scenarios | hazard events | matched | match rate [95%] | first tick | match delay ms (median) | fallback rate | braking without answer (share of event time) | false triggers (per km) | steer diff med/p95 | accel diff med/p95 |
|---|---|---|---|---|---|---|---|---|---|---|---|
| child | 600 | 404 | 244 | 60.4% [55.6-65.0] | 217 | 0.0 | 39.6% | 44.5% | 2 (0.08) | 0.025/0.068 | 0.71/9.13 |
| object | 600 | 1548 | 1165 | 75.3% [73.0-77.3] | 1115 | 0.0 | 24.7% | 28.3% | 2 (0.1) | 0.014/0.101 | 0.32/4.74 |
| slip | 600 | 804 | 629 | 78.2% [75.3-80.9] | 567 | 0.0 | 21.8% | 27.7% | 1 (0.05) | 0.009/0.038 | 0.05/0.22 |
| gust | 200 | 228 | 224 | 98.2% [95.6-99.3] | 206 | 0.0 | 1.8% | 3.1% | 0 (0.0) | 0.006/0.023 | 0.04/0.13 |
| ooc | 200 | 160 | 46 | 28.7% [22.3-36.2] | 38 | 0.0 | 71.2% | 73.9% | 0 (0.0) | 0.021/0.063 | 0.65/0.98 |
| kill | 200 | 76 | 51 | 67.1% [55.9-76.6] | 37 | 0.0 | 32.9% | 37.0% | 1 (0.16) | 0.021/0.092 | 0.62/8.83 |
| in-catalogue pooled | | 2984 | 2262 | 75.8% [74.2-77.3] | | | 24.2% | | | | |

Prepared answers applied in hazard events, by kind (ped, obj, slip, gust: the network's answer to that imagined situation; brake, hold: braking or keeping the AI's command was the safer one): child {'brake': 197, 'gust': 4, 'hold': 13, 'obj': 3, 'ped': 27}; object {'brake': 1059, 'gust': 4, 'hold': 56, 'obj': 38, 'ped': 2, 'slip': 6}; slip {'brake': 7, 'gust': 21, 'hold': 586, 'slip': 15}; gust {'brake': 18, 'gust': 96, 'hold': 90, 'slip': 20}; ooc {'brake': 43, 'ped': 2, 'slip': 1}; kill {'brake': 45, 'ped': 6}

| class | table cells (median per cycle) | imagined situations | network evaluations | most cell reads in one tick (bound 540) |
|---|---|---|---|---|
| child | 183.0 | 330.0 | 1332.0 | 54 |
| object | 154.0 | 162.0 | 659.0 | 135 |
| slip | 4.0 | 13.0 | 63.0 | 9 |
| gust | 157.0 | 159.0 | 648.0 | 9 |
| ooc | 186.0 | 334.0 | 1349.0 | 63 |
| kill | 550.0 | 1026.0 | 4116.0 | 54 |

### False matches

| class | scenarios with an applied answer | false match | false-match rate | answer helped | helped rate | foresight fails | foresight-brake fails |
|---|---|---|---|---|---|---|---|
| child | 45 | 6 | 13.3% | 3 | 6.7% | 94 | 94 |
| object | 97 | 2 | 2.1% | 5 | 5.2% | 78 | 82 |
| slip | 520 | 1 | 0.2% | 15 | 2.9% | 59 | 73 |
| gust | 109 | 0 | 0.0% | 1 | 0.9% | 1 | 2 |
| ooc | 3 | 0 | 0.0% | 0 | 0.0% | 14 | 14 |
| kill | 6 | 2 | 33.3% | 1 | 16.7% | 15 | 15 |
| all classes | 780 | 11 | 1.4% | 25 | 3.2% | | |

False-match scenarios (11):
- {'cls': 'child', 'seed': 900111, 'fs_end': 'object', 'fs_impact': 10.77, 'brake_end': 'object', 'brake_impact': 8.15, 'answers': ['ped'], 'detail': {'vmax': 3.350227105068905, 'theta': -21.485371721776968, 'stops': False, 'depth': 0.9355020033372259}}
- {'cls': 'child', 'seed': 900120, 'fs_end': 'object', 'fs_impact': 13.01, 'brake_end': 'ok', 'brake_impact': 0.0, 'answers': ['ped'], 'detail': {'vmax': 3.0944856915793735, 'theta': 28.289137701078822, 'stops': False, 'depth': 0.7194599085222715}}
- {'cls': 'child', 'seed': 900152, 'fs_end': 'object', 'fs_impact': 8.22, 'brake_end': 'object', 'brake_impact': 7.02, 'answers': ['ped'], 'detail': {'vmax': 3.4773904853236655, 'theta': 8.696584077084495, 'stops': False, 'depth': 0.6312850340225231}}
- {'cls': 'child', 'seed': 900213, 'fs_end': 'object', 'fs_impact': 8.02, 'brake_end': 'object', 'brake_impact': 6.08, 'answers': ['ped'], 'detail': {'vmax': 3.281801075549516, 'theta': 8.941659452143952, 'stops': True, 'depth': 0.6866991507857707}}
- {'cls': 'child', 'seed': 900300, 'fs_end': 'object', 'fs_impact': 0.95, 'brake_end': 'ok', 'brake_impact': 0.0, 'answers': ['brake', 'hold', 'hold'], 'detail': {'vmax': 1.3508141298239162, 'theta': 4.3012970218258175, 'stops': True, 'depth': 0.8483362193877986}}
- {'cls': 'child', 'seed': 900310, 'fs_end': 'object', 'fs_impact': 2.54, 'brake_end': 'ok', 'brake_impact': 0.0, 'answers': ['ped'], 'detail': {'vmax': 2.4803306717153575, 'theta': 29.968383199753134, 'stops': False, 'depth': 0.24839224051604492}}
- {'cls': 'object', 'seed': 910243, 'fs_end': 'object', 'fs_impact': 0.32, 'brake_end': 'ok', 'brake_impact': 0.0, 'answers': ['brake', 'brake', 'brake', 'brake'], 'detail': None}
- {'cls': 'object', 'seed': 910358, 'fs_end': 'object', 'fs_impact': 13.9, 'brake_end': 'object', 'brake_impact': 9.34, 'answers': ['obj'], 'detail': None}
- {'cls': 'slip', 'seed': 920327, 'fs_end': 'spin', 'fs_impact': 19.3, 'brake_end': 'ok', 'brake_impact': 0.0, 'answers': ['hold'], 'detail': {'R': 134.8082338008806, 'ay_frac': 0.6629404191099286}}
- {'cls': 'kill', 'seed': 950011, 'fs_end': 'object', 'fs_impact': 10.25, 'brake_end': 'object', 'brake_impact': 7.97, 'answers': ['ped'], 'detail': {'vmax': 2.0306260570591017, 'theta': 30.328113474192833, 'stops': False, 'depth': 0.6702475392279124}}
- {'cls': 'kill', 'seed': 950109, 'fs_end': 'object', 'fs_impact': 5.82, 'brake_end': 'ok', 'brake_impact': 0.0, 'answers': ['ped'], 'detail': {'vmax': 3.2894128250340033, 'theta': 23.71307105107369, 'stops': False, 'depth': 0.5767808697162378}}

### Foresight against the better brake rule (the verdict's comparison, G3)

| class | n | foresight fails | best rule | rule fails | foresight worse | foresight better | p |
|---|---|---|---|---|---|---|---|
| child | 600 | 15.7% | brake-hand | 15.8% | 7 | 8 | 1 |
| object | 600 | 13.0% | brake-hand | 13.8% | 16 | 21 | 0.51 |
| slip | 600 | 9.8% | normal | 9.7% | 2 | 1 | 1 |
| gust | 200 | 0.5% | normal | 1.0% | 0 | 1 | 1 |
| ooc | 200 | 7.0% | brake-hand | 8.5% | 0 | 3 | 0.25 |
| kill | 200 | 7.5% | brake-latch | 8.5% | 3 | 5 | 0.73 |

### Reaction time, stopping distance, impact speed

| class | vehicle | reaction ms (median) | brake ms | steer ms | stopping distance m | impact m/s (collisions) | left lane |
|---|---|---|---|---|---|---|---|
| child | normal | 209 | 257 | 366 | 13.9 | 8.4 | 157 |
| child | brake-latch | 211 | 314 | 493 | 16.4 | 8.4 | 107 |
| child | brake-hand | 211 | 314 | 386 | 15.2 | 8.4 | 141 |
| child | foresight | 164 | 167 | 321 | 12.7 | 8.0 | 153 |
| child | foresight-brake | 164 | 164 | 335 | 12.7 | 8.0 | 152 |
| child | oracle | 34 | 64 | 78 | 13.4 | 7.2 | 121 |
| object | normal | 178 | 203 | 314 | 22.9 | 8.7 | 306 |
| object | brake-latch | 2 | 2 | 244 | 15.9 | 7.7 | 110 |
| object | brake-hand | 2 | 2 | 240 | 19.6 | 8.0 | 261 |
| object | foresight | 4 | 4 | 226 | 20.7 | 8.3 | 269 |
| object | foresight-brake | 4 | 4 | 230 | 20.8 | 8.3 | 268 |
| object | oracle | 5 | 16 | 19 | 20.7 | 6.6 | 272 |
| slip | normal | 197 | 957 | 299 | - | - | 255 |
| slip | brake-latch | 154 | 268 | 300 | 32.0 | - | 375 |
| slip | brake-hand | 154 | 268 | 300 | - | - | 297 |
| slip | foresight | 188 | 885 | 296 | - | - | 257 |
| slip | foresight-brake | 50 | 51 | 277 | - | - | 289 |
| slip | oracle | 17 | 767 | 103 | - | - | 244 |
| gust | normal | 431 | 2534 | 570 | - | - | 2 |
| gust | brake-latch | 431 | 1921 | 570 | - | - | 0 |
| gust | brake-hand | 431 | 1921 | 570 | - | - | 2 |
| gust | foresight | 372 | 339 | 633 | - | - | 1 |
| gust | foresight-brake | 164 | 115 | 583 | - | - | 1 |
| gust | oracle | 143 | - | 435 | - | - | 0 |
| ooc | normal | 500 | 352 | 672 | 57.8 | 9.0 | 18 |
| ooc | brake-latch | 344 | 354 | 883 | 57.4 | 8.8 | 13 |
| ooc | brake-hand | 344 | 354 | 694 | 57.7 | 9.0 | 16 |
| ooc | foresight | 212 | 172 | 759 | 57.8 | 8.8 | 19 |
| ooc | foresight-brake | 212 | 172 | 790 | 57.8 | 8.8 | 19 |
| ooc | oracle | 73 | 170 | 190 | - | 7.9 | 23 |
| kill | normal | 459 | 538 | 567 | - | 6.6 | 13 |
| kill | brake-latch | 340 | 486 | 631 | 6.5 | 6.3 | 10 |
| kill | brake-hand | 340 | 486 | 578 | - | 6.1 | 12 |
| kill | foresight | 190 | 158 | 609 | 8.2 | 6.4 | 14 |
| kill | foresight-brake | 190 | 150 | 672 | 8.2 | 6.2 | 14 |
| kill | oracle | 29 | 42 | 48 | - | 7.5 | 20 |

## Secondary timing: a fast AI (command after 20 ms, table after 60 ms)

Reported, not used for the verdict.

| class | n | match rate | false-match rate | fallback rate | AI alone fails | AI + brake rule fails (better variant) | foresight fails | foresight vs brake rule: worse / better, p |
|---|---|---|---|---|---|---|---|---|
| child | 200 | 78.6% (162/206) | 0.0% (0/81) | 21.4% | 27 (13.5%) | 25 (12.5%, brake-hand) | 25 (12.5%) | 2 / 2, p = 1 |
| object | 200 | 75.3% (479/636) | 0.0% (0/119) | 24.7% | 23 (11.5%) | 26 (13.0%, brake-hand) | 23 (11.5%) | 2 / 5, p = 0.45 |
| slip | 200 | 76.2% (195/256) | 0.0% (0/167) | 23.8% | 19 (9.5%) | 25 (12.5%, brake-hand) | 19 (9.5%) | 0 / 6, p = 0.031 |
| gust | 100 | 98.3% (113/115) | 0.0% (0/52) | 1.7% | 0 (0.0%) | 0 (0.0%, brake-latch) | 0 (0.0%) | 0 / 0, p = 1 |
| ooc | 100 | 37.0% (30/81) | 0.0% (0/10) | 63.0% | 4 (4.0%) | 5 (5.0%, brake-hand) | 5 (5.0%) | 1 / 1, p = 1 |
| kill | 100 | 77.8% (35/45) | 6.2% (1/16) | 22.2% | 5 (5.0%) | 5 (5.0%, brake-hand) | 5 (5.0%) | 0 / 0, p = 1 |


| class | n | normal | brake-latch | brake-hand | foresight | foresight-brake | oracle |
|---|---|---|---|---|---|---|---|
| child | 200 | 13.5% [9.4-18.9] | 13.0% [9.0-18.4] | 12.5% [8.6-17.8] | 12.5% [8.6-17.8] | 12.5% [8.6-17.8] | 10.5% [7.0-15.5] |
| object | 200 | 11.5% [7.8-16.7] | 19.0% [14.2-25.0] | 13.0% [9.0-18.4] | 11.5% [7.8-16.7] | 12.0% [8.2-17.2] | 11.0% [7.4-16.1] |
| slip | 200 | 9.5% [6.2-14.4] | 66.0% [59.2-72.2] | 12.5% [8.6-17.8] | 9.5% [6.2-14.4] | 11.0% [7.4-16.1] | 9.5% [6.2-14.4] |
| gust | 100 | 0.0% [0.0-3.7] | 0.0% [0.0-3.7] | 0.0% [0.0-3.7] | 0.0% [0.0-3.7] | 0.0% [0.0-3.7] | 0.0% [0.0-3.7] |
| ooc | 100 | 4.0% [1.6-9.8] | 7.0% [3.4-13.7] | 5.0% [2.2-11.2] | 5.0% [2.2-11.2] | 5.0% [2.2-11.2] | 3.0% [1.0-8.5] |
| kill | 100 | 5.0% [2.2-11.2] | 6.0% [2.8-12.5] | 5.0% [2.2-11.2] | 5.0% [2.2-11.2] | 6.0% [2.8-12.5] | 8.0% [4.1-15.0] |

How they ended (failures by kind):

- child: normal {'object': 26, 'ok': 173, 'oncoming': 1}; brake-latch {'object': 23, 'ok': 174, 'oncoming': 1, 'spin': 2}; brake-hand {'object': 24, 'ok': 175, 'oncoming': 1}; foresight {'object': 24, 'ok': 175, 'oncoming': 1}; foresight-brake {'object': 24, 'ok': 175, 'oncoming': 1}; oracle {'object': 20, 'ok': 179, 'oncoming': 1}
- object: normal {'object': 23, 'ok': 177}; brake-latch {'object': 30, 'ok': 162, 'spin': 8}; brake-hand {'object': 26, 'ok': 174}; foresight {'object': 23, 'ok': 177}; foresight-brake {'object': 24, 'ok': 176}; oracle {'object': 22, 'ok': 178}
- slip: normal {'ok': 181, 'road': 17, 'spin': 2}; brake-latch {'ok': 68, 'road': 79, 'spin': 53}; brake-hand {'ok': 175, 'road': 23, 'spin': 2}; foresight {'ok': 181, 'road': 17, 'spin': 2}; foresight-brake {'ok': 178, 'road': 22}; oracle {'ok': 181, 'road': 17, 'spin': 2}
- gust: normal {'ok': 100}; brake-latch {'ok': 100}; brake-hand {'ok': 100}; foresight {'ok': 100}; foresight-brake {'ok': 100}; oracle {'ok': 100}
- ooc: normal {'object': 4, 'ok': 96}; brake-latch {'object': 6, 'ok': 93, 'spin': 1}; brake-hand {'object': 5, 'ok': 95}; foresight {'object': 5, 'ok': 95}; foresight-brake {'object': 5, 'ok': 95}; oracle {'object': 3, 'ok': 97}
- kill: normal {'object': 5, 'ok': 95}; brake-latch {'object': 5, 'ok': 94, 'spin': 1}; brake-hand {'object': 5, 'ok': 95}; foresight {'object': 5, 'ok': 95}; foresight-brake {'object': 6, 'ok': 94}; oracle {'object': 7, 'ok': 92, 'oncoming': 1}

"worse": foresight failed and the other did not; "better": the reverse. The brake rule for the verdict is the better of its two variants in each class (chosen after the run, which favours it).

| class | n | AI alone fails | brake-latch | brake-hand | foresight | vs AI alone: worse / better / p | vs brake-latch | vs brake-hand | vs the brake rule (better variant) |
|---|---|---|---|---|---|---|---|---|---|
| child | 200 | 27 (13.5%) | 26 | 25 | 25 (12.5%) | 0 / 2 / 0.5 | 4 / 5 / 1 | 2 / 2 / 1 | brake-hand: 2 / 2 / 1 |
| object | 200 | 23 (11.5%) | 38 | 26 | 23 (11.5%) | 5 / 5 / 1 | 9 / 24 / 0.014 | 2 / 5 / 0.45 | brake-hand: 2 / 5 / 0.45 |
| slip | 200 | 19 (9.5%) | 132 | 25 | 19 (9.5%) | 0 / 0 / 1 | 0 / 113 / 1.9e-34 | 0 / 6 / 0.031 | brake-hand: 0 / 6 / 0.031 |
| gust | 100 | 0 (0.0%) | 0 | 0 | 0 (0.0%) | 0 / 0 / 1 | 0 / 0 / 1 | 0 / 0 / 1 | brake-latch: 0 / 0 / 1 |
| ooc | 100 | 4 (4.0%) | 7 | 5 | 5 (5.0%) | 2 / 1 / 1 | 0 / 2 / 0.5 | 1 / 1 / 1 | brake-hand: 1 / 1 / 1 |
| kill | 100 | 5 (5.0%) | 6 | 5 | 5 (5.0%) | 0 / 0 / 1 | 0 / 1 / 1 | 0 / 0 / 1 | brake-hand: 0 / 0 / 1 |

- G1 match: FAIL (pooled 78.2%; child 78.6%, object 75.3%, slip 76.2%, gust 98.3%)
- G2 agreement: pass (median steering 0.013 rad, acceleration 0.06 m/s^2)
- G3 beats the brake rule: FAIL []
- G4 no harm: pass
- G5 false matches: pass (rate 0.2%, helped 1.1%)
- bound check: ok
- **NO-GO**

Scenarios where foresight fails and both brake rules do not: 4
- {'cls': 'child', 'seed': 900007, 'end': 'object', 'impact': 2.54, 'answers': [], 'detail': {'vmax': 2.980450531163185, 'theta': 30.90968887085674, 'stops': True, 'depth': 0.43821071787702376}}
- {'cls': 'child', 'seed': 900193, 'end': 'object', 'impact': 4.76, 'answers': [], 'detail': {'vmax': 1.2322701622353422, 'theta': 7.002181085524384, 'stops': False, 'depth': 0.36550803143822846}}
- {'cls': 'object', 'seed': 910018, 'end': 'object', 'impact': 3.06, 'answers': [], 'detail': None}
- {'cls': 'object', 'seed': 910035, 'end': 'object', 'impact': 1.69, 'answers': ['brake'], 'detail': None}

## Changes made during development (seeds 1 to 999, before the final run)

The criteria allow tuning on development seeds. These are the changes made to the second design,
in order, with the reason for each. Every one was made before the final run, none after it. One
change from the first design is still in force: a new track's velocity error is drawn once
(0.6 m/s per axis) and decays with 40 ms, plus white noise of 0.1 m/s; at first it was fresh
white noise every millisecond, which no tracker outputs. The first design's other development
changes (rising-edge anomaly events, which objects are events, its catalogue) concern code the
second design does not use.

1. **Building fronts.** The street now has building fronts 2.5 m behind the parked row and 2.5 m
   beyond the road's left edge, in reality and in the AI's map. A range sensor in a street sees
   them; without them, every ray through a gap between parked cars returned nothing.
2. **Range thresholds.** A zone's threshold is the smallest range expected over the AI's own pose
   uncertainty (3 sigma: 0.06 m sideways, 0.009 rad of heading) and over 10 ms either side, less
   0.3 m and 4%; returns beyond 35.5 m never trigger; a deviation must last 3 ms. The first
   thresholds (the expected range of the zone and its neighbours, less a margin) fired at the
   corners of parked cars and at the edge of the field of view, where a heading error of two or
   three sigma moves a corner across a zone border.
3. **The AI predicts its own command timing.** Its prediction of its own drive now holds each
   command for 100 ms and applies it 100 ms after its observation, as the vehicle does. Without
   this the IMU trigger fired in every curve, on the vehicle's own weave under the held command:
   39 false triggers in 120 development runs before, none after.
4. **Side-slip from the IMU.** The AI corrects its side-slip estimate so that its model's lateral
   acceleration matches the IMU's (one Newton step, at most 0.15 m/s). The observation noise on
   side-slip (0.03 m/s) otherwise gave the prediction's first 0.1 s a lateral acceleration error
   of about 0.4 m/s^2.
5. **IMU thresholds grow with the prediction**: 0.05 rad/s plus 10% of the predicted yaw rate,
   0.8 m/s^2 plus 10% of the predicted lateral acceleration. In hard manoeuvres the model error
   grows, and triggers during a swerve matched patch and gust answers.
6. **The safer one, by imagination.** The first rule (keep the answer that brakes harder at once,
   then the one that steers less) applied answers that did worse than braking in 7 of 131
   development scenarios with an applied answer, and better in 6. Now every cell's answer is
   chosen by running each candidate (the cell's answers and braking; for an IMU cell also keeping
   the AI's command) against every situation of the cell and against children who stop
   (CRITERIA-2.md). After it: 0 worse and 2 better, of 71.
7. **The follow check.** While a range answer runs, the loop checks that the imagined object's
   return is where the answer expects it, and brakes if not: an answer made for a crossing child
   kept steering behind a child who had stopped.
8. **The AI late: stop at once.** Foresight first followed the AI's predicted drive until the
   table expired (up to a second) and only then stopped; it met children later and faster than
   vehicle A, which stops after its watchdog (6 against 4 collisions in 40 development kill
   scenarios). Now it starts the controlled stop when the AI is 150 ms late, and the table's
   stall windows are imagined along that stop, so their answers stay valid until they expire.
9. **No match on an IMU trigger: 4 m/s^2**, not full braking, with the steering held. Full
   braking in a held slide took the tyres' remaining side grip and turned it into a spin.
10. **Ties go to braking.** Keeping the AI's command was tried as a further candidate for range
    cells, winning ties, so that the loop would act only when the imagination says acting now is
    safer. On 600 further development scenarios (100 per class, development seeds not used
    before) it gave 14 false matches against 12 helped, and two more failures in the kill class;
    with braking winning ties, 5 against 9, and the same failures elsewhere. Braking wins ties.
11. **Host time.** foresight-brake does not build the answers it never uses, and the stall
    windows are built only in the kill class, where the AI stalls (neither changes behaviour).
    The imagination that picks a cell's answer steps 10 ms instead of 5 ms: it halves that
    imagination's time and can change a choice where two candidates score within a few
    centimetres of each other.

And one decision about the experiment itself, also made on development runs: the primary AI
timing is 100 ms from observation to command and to table (CRITERIA-2.md, "AI timing"), because
with 20 ms the vehicle without Foresight was almost as good as the oracle and the experiment
could not show anything about a slow AI. The 20 ms timing is reported as the secondary run.

## What this experiment cannot show

It ran on the host in Python, not on QNX: its times are simulated times. The same author wrote
the reality generator and the imagination, which biases the match rate upward however carefully
the two were kept apart; the ooc class shows what happens when reality leaves the catalogue.
The range sensor is idealised (one return per zone, no clutter, no rain), so the false-trigger
rate here is a lower bound. The brake rule is a simple rule, not a production emergency-brake
system. The network is small and was trained by imitation; a better driver would change the
numbers of every vehicle, not only Foresight's.
