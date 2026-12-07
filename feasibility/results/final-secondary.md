## Failures (collision, spin or leaving the road), with 95% Wilson intervals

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

## Foresight: triggers, matches, fallbacks

| class | scenarios | hazard events | matched | match rate [95%] | first tick | match delay ms (median) | fallback rate | braking without answer (share of event time) | false triggers (per km) | steer diff med/p95 | accel diff med/p95 |
|---|---|---|---|---|---|---|---|---|---|---|---|
| child | 200 | 206 | 162 | 78.6% [72.5-83.7] | 159 | 0.0 | 21.4% | 21.1% | 1 (0.13) | 0.032/0.076 | 0.17/5.44 |
| object | 200 | 636 | 479 | 75.3% [71.8-78.5] | 470 | 0.0 | 24.7% | 23.3% | 1 (0.14) | 0.023/0.069 | 0.26/5.23 |
| slip | 200 | 256 | 195 | 76.2% [70.6-81.0] | 185 | 0.0 | 23.8% | 25.0% | 0 (0.0) | 0.008/0.01 | 0.04/0.1 |
| gust | 100 | 115 | 113 | 98.3% [93.9-99.5] | 105 | 0.0 | 1.7% | 2.6% | 0 (0.0) | 0.004/0.012 | 0.04/0.05 |
| ooc | 100 | 81 | 30 | 37.0% [27.3-47.9] | 28 | 0.0 | 63.0% | 64.9% | 0 (0.0) | 0.01/0.068 | 3.31/8.91 |
| kill | 100 | 45 | 35 | 77.8% [63.7-87.5] | 30 | 0.0 | 22.2% | 41.0% | 9 (2.76) | 0.039/0.096 | 0.68/7.91 |
| in-catalogue pooled | | 1213 | 949 | 78.2% [75.8-80.5] | | | 21.8% | | | | |

Prepared answers applied in hazard events, by kind (ped, obj, slip, gust: the network's answer to that imagined situation; brake, hold: braking or keeping the AI's command was the safer one): child {'brake': 53, 'gust': 29, 'hold': 74, 'ped': 3, 'slip': 3}; object {'brake': 304, 'gust': 42, 'hold': 121, 'obj': 10, 'ped': 1, 'slip': 1}; slip {'brake': 2, 'gust': 2, 'hold': 187, 'slip': 4}; gust {'brake': 8, 'gust': 60, 'hold': 45}; ooc {'brake': 15, 'gust': 3, 'hold': 12}; kill {'brake': 22, 'gust': 2, 'hold': 6, 'ped': 5}

| class | table cells (median per cycle) | imagined situations | network evaluations | most cell reads in one tick (bound 540) |
|---|---|---|---|---|
| child | 184.0 | 331.0 | 1336.0 | 27 |
| object | 156.0 | 272.0 | 1102.0 | 36 |
| slip | 4.0 | 12.0 | 60.0 | 9 |
| gust | 157.0 | 159.0 | 648.0 | 9 |
| ooc | 186.0 | 333.0 | 1345.0 | 27 |
| kill | 552.0 | 1042.0 | 4182.0 | 27 |

## False matches (foresight against the same triggers with braking only)

| class | scenarios with an applied answer | false match | false-match rate | answer helped | helped rate | foresight fails | foresight-brake fails |
|---|---|---|---|---|---|---|---|
| child | 81 | 0 | 0.0% | 0 | 0.0% | 25 | 25 |
| object | 119 | 0 | 0.0% | 1 | 0.8% | 23 | 24 |
| slip | 167 | 0 | 0.0% | 3 | 1.8% | 19 | 22 |
| gust | 52 | 0 | 0.0% | 0 | 0.0% | 0 | 0 |
| ooc | 10 | 0 | 0.0% | 0 | 0.0% | 5 | 5 |
| kill | 16 | 1 | 6.2% | 1 | 6.2% | 5 | 6 |
| all classes | 445 | 1 | 0.2% | 5 | 1.1% | | |

False-match scenarios (1):
- {'cls': 'kill', 'seed': 950011, 'fs_end': 'object', 'fs_impact': 10.26, 'brake_end': 'object', 'brake_impact': 8.96, 'answers': ['ped'], 'detail': {'vmax': 2.0306260570591017, 'theta': 30.328113474192833, 'stops': False, 'depth': 0.6702475392279124}}

## Foresight against the brake rule (paired, exact McNemar)

| class | n | foresight fails | best rule | rule fails | foresight worse | foresight better | p |
|---|---|---|---|---|---|---|---|
| child | 200 | 12.5% | brake-hand | 12.5% | 2 | 2 | 1 |
| object | 200 | 11.5% | brake-hand | 13.0% | 2 | 5 | 0.45 |
| slip | 200 | 9.5% | normal | 9.5% | 0 | 0 | 1 |
| gust | 100 | 0.0% | brake-latch | 0.0% | 0 | 0 | 1 |
| ooc | 100 | 5.0% | brake-hand | 5.0% | 1 | 1 | 1 |
| kill | 100 | 5.0% | brake-hand | 5.0% | 0 | 0 | 1 |

## Every class against the AI alone and the AI with the brake rule (same seeds, paired, exact McNemar)

"worse": foresight failed and the other did not; "better": the reverse. The brake rule for the verdict is the better of its two variants in each class (chosen after the run, which favours it).

| class | n | AI alone fails | brake-latch | brake-hand | foresight | vs AI alone: worse / better / p | vs brake-latch | vs brake-hand | vs the brake rule (better variant) |
|---|---|---|---|---|---|---|---|---|---|
| child | 200 | 27 (13.5%) | 26 | 25 | 25 (12.5%) | 0 / 2 / 0.5 | 4 / 5 / 1 | 2 / 2 / 1 | brake-hand: 2 / 2 / 1 |
| object | 200 | 23 (11.5%) | 38 | 26 | 23 (11.5%) | 5 / 5 / 1 | 9 / 24 / 0.014 | 2 / 5 / 0.45 | brake-hand: 2 / 5 / 0.45 |
| slip | 200 | 19 (9.5%) | 132 | 25 | 19 (9.5%) | 0 / 0 / 1 | 0 / 113 / 1.9e-34 | 0 / 6 / 0.031 | brake-hand: 0 / 6 / 0.031 |
| gust | 100 | 0 (0.0%) | 0 | 0 | 0 (0.0%) | 0 / 0 / 1 | 0 / 0 / 1 | 0 / 0 / 1 | brake-latch: 0 / 0 / 1 |
| ooc | 100 | 4 (4.0%) | 7 | 5 | 5 (5.0%) | 2 / 1 / 1 | 0 / 2 / 0.5 | 1 / 1 / 1 | brake-hand: 1 / 1 / 1 |
| kill | 100 | 5 (5.0%) | 6 | 5 | 5 (5.0%) | 0 / 0 / 1 | 0 / 1 / 1 | 0 / 0 / 1 | brake-hand: 0 / 0 / 1 |

## How often foresight did something the baselines did not

Tick by tick on the same seed: a tick "differs" from a baseline when the applied steering differs by more than 0.01 rad or the acceleration demand by more than 1 m/s^2 (or the baseline had already failed). "Both" is the AI alone and the brake rule of the class (its better variant).

| class | scenarios | with an applied answer | answer differed from both (scenarios) | answer ticks that differed from both | first answer tick differed from both | any intervention differed from both (scenarios) | answer ticks: network / brake / hold |
|---|---|---|---|---|---|---|---|
| child | 200 | 109 | 67 (61.5%) | 6520 of 11422 (57.1%) | 53 of 109 | 93 (46.5%) | 2209 / 3955 / 5258 |
| object | 200 | 194 | 111 (57.2%) | 15585 of 32468 (48.0%) | 57 of 194 | 129 (64.5%) | 3429 / 20948 / 8091 |
| slip | 200 | 167 | 6 (3.6%) | 395 of 13580 (2.9%) | 1 of 167 | 67 (33.5%) | 431 / 169 / 12980 |
| gust | 100 | 54 | 15 (27.8%) | 966 of 8382 (11.5%) | 8 of 54 | 18 (18.0%) | 4721 / 613 / 3048 |
| ooc | 100 | 20 | 13 (65.0%) | 1004 of 2045 (49.1%) | 11 of 20 | 42 (42.0%) | 223 / 985 / 837 |
| kill | 100 | 30 | 29 (96.7%) | 5301 of 5955 (89.0%) | 29 of 30 | 100 (100.0%) | 1213 / 4318 / 424 |

## Verdict against CRITERIA-2.md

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

## Reaction time, stopping distance, impact speed

| class | vehicle | reaction ms (median) | brake ms | steer ms | stopping distance m | impact m/s (collisions) | left lane |
|---|---|---|---|---|---|---|---|
| child | normal | 133 | 196 | 274 | 10.5 | 7.4 | 38 |
| child | brake-latch | 133 | 281 | 425 | 9.7 | 7.9 | 28 |
| child | brake-hand | 133 | 281 | 290 | 13.0 | 7.6 | 37 |
| child | foresight | 113 | 132 | 230 | 15.4 | 7.0 | 35 |
| child | foresight-brake | 113 | 131 | 238 | 15.3 | 6.9 | 39 |
| child | oracle | 34 | 59 | 74 | 16.2 | 7.0 | 37 |
| object | normal | 99 | 116 | 217 | 19.4 | 8.9 | 90 |
| object | brake-latch | 2 | 2 | 192 | 14.8 | 7.9 | 32 |
| object | brake-hand | 2 | 2 | 230 | 18.0 | 8.0 | 82 |
| object | foresight | 4 | 4 | 160 | 19.9 | 8.6 | 84 |
| object | foresight-brake | 4 | 4 | 169 | 19.9 | 8.5 | 88 |
| object | oracle | 5 | 14 | 20 | 18.5 | 8.5 | 92 |
| slip | normal | 158 | 809 | 228 | - | - | 79 |
| slip | brake-latch | 148 | 265 | 226 | - | - | 134 |
| slip | brake-hand | 148 | 265 | 226 | - | - | 86 |
| slip | foresight | 155 | 828 | 228 | - | - | 79 |
| slip | foresight-brake | 74 | 53 | 218 | - | - | 85 |
| slip | oracle | 18 | 764 | 108 | - | - | 77 |
| gust | normal | 400 | - | 581 | - | - | 0 |
| gust | brake-latch | 400 | - | 581 | - | - | 0 |
| gust | brake-hand | 400 | - | 581 | - | - | 0 |
| gust | foresight | 391 | 239 | 556 | - | - | 0 |
| gust | foresight-brake | 195 | 100 | 538 | - | - | 0 |
| gust | oracle | 143 | - | 459 | - | - | 0 |
| ooc | normal | 933 | 332 | 1425 | - | 9.7 | 12 |
| ooc | brake-latch | 298 | 263 | 962 | 57.2 | 9.2 | 10 |
| ooc | brake-hand | 298 | 263 | 1372 | - | 10.0 | 12 |
| ooc | foresight | 332 | 266 | 459 | - | 8.9 | 12 |
| ooc | foresight-brake | 332 | 278 | 459 | - | 9.0 | 13 |
| ooc | oracle | 84 | 327 | 215 | - | 9.0 | 14 |
| kill | normal | 302 | 407 | 520 | - | 7.7 | 6 |
| kill | brake-latch | 254 | 428 | 562 | 6.1 | 7.6 | 4 |
| kill | brake-hand | 254 | 428 | 557 | - | 7.6 | 5 |
| kill | foresight | 142 | 182 | 396 | - | 6.9 | 5 |
| kill | foresight-brake | 140 | 127 | 528 | - | 7.0 | 5 |
| kill | oracle | 29 | 44 | 52 | - | 7.6 | 10 |
