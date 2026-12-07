## Failures (collision, spin or leaving the road), with 95% Wilson intervals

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

## Foresight: triggers, matches, fallbacks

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

## False matches (foresight against the same triggers with braking only)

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

## Foresight against the brake rule (paired, exact McNemar)

| class | n | foresight fails | best rule | rule fails | foresight worse | foresight better | p |
|---|---|---|---|---|---|---|---|
| child | 600 | 15.7% | brake-hand | 15.8% | 7 | 8 | 1 |
| object | 600 | 13.0% | brake-hand | 13.8% | 16 | 21 | 0.51 |
| slip | 600 | 9.8% | normal | 9.7% | 2 | 1 | 1 |
| gust | 200 | 0.5% | normal | 1.0% | 0 | 1 | 1 |
| ooc | 200 | 7.0% | brake-hand | 8.5% | 0 | 3 | 0.25 |
| kill | 200 | 7.5% | brake-latch | 8.5% | 3 | 5 | 0.73 |

## Every class against the AI alone and the AI with the brake rule (same seeds, paired, exact McNemar)

"worse": foresight failed and the other did not; "better": the reverse. The brake rule for the verdict is the better of its two variants in each class (chosen after the run, which favours it).

| class | n | AI alone fails | brake-latch | brake-hand | foresight | vs AI alone: worse / better / p | vs brake-latch | vs brake-hand | vs the brake rule (better variant) |
|---|---|---|---|---|---|---|---|---|---|
| child | 600 | 95 (15.8%) | 112 | 95 | 94 (15.7%) | 9 / 10 / 1 | 15 / 33 / 0.013 | 7 / 8 / 1 | brake-hand: 7 / 8 / 1 |
| object | 600 | 86 (14.3%) | 104 | 83 | 78 (13.0%) | 22 / 30 / 0.33 | 32 / 58 / 0.008 | 16 / 21 / 0.51 | brake-hand: 16 / 21 / 0.51 |
| slip | 600 | 58 (9.7%) | 369 | 126 | 59 (9.8%) | 2 / 1 / 1 | 0 / 310 / 9.6e-94 | 1 / 68 / 2.4e-19 | brake-hand: 1 / 68 / 2.4e-19 |
| gust | 200 | 2 (1.0%) | 9 | 3 | 1 (0.5%) | 0 / 1 / 1 | 0 / 8 / 0.0078 | 0 / 2 / 0.5 | brake-hand: 0 / 2 / 0.5 |
| ooc | 200 | 17 (8.5%) | 24 | 17 | 14 (7.0%) | 0 / 3 / 0.25 | 0 / 10 / 0.002 | 0 / 3 / 0.25 | brake-hand: 0 / 3 / 0.25 |
| kill | 200 | 20 (10.0%) | 17 | 18 | 15 (7.5%) | 1 / 6 / 0.12 | 3 / 5 / 0.73 | 1 / 4 / 0.38 | brake-latch: 3 / 5 / 0.73 |

## How often foresight did something the baselines did not

Tick by tick on the same seed: a tick "differs" from a baseline when the applied steering differs by more than 0.01 rad or the acceleration demand by more than 1 m/s^2 (or the baseline had already failed). "Both" is the AI alone and the brake rule of the class (its better variant).

| class | scenarios | with an applied answer | answer differed from both (scenarios) | answer ticks that differed from both | first answer tick differed from both | any intervention differed from both (scenarios) | answer ticks: network / brake / hold |
|---|---|---|---|---|---|---|---|
| child | 600 | 208 | 207 (99.5%) | 32945 of 34748 (94.8%) | 204 of 208 | 439 (73.2%) | 3357 / 29335 / 2056 |
| object | 600 | 574 | 367 (63.9%) | 116993 of 179070 (65.3%) | 177 of 574 | 502 (83.7%) | 5890 / 163891 / 9289 |
| slip | 600 | 520 | 44 (8.5%) | 5471 of 90234 (6.1%) | 10 of 520 | 421 (70.2%) | 5111 / 612 / 84511 |
| gust | 200 | 121 | 53 (43.8%) | 7934 of 30856 (25.7%) | 27 of 121 | 127 (63.5%) | 16106 / 2593 / 12157 |
| ooc | 200 | 35 | 35 (100.0%) | 5550 of 6221 (89.2%) | 35 of 35 | 153 (76.5%) | 258 / 5963 / 0 |
| kill | 200 | 49 | 49 (100.0%) | 13265 of 17329 (76.5%) | 48 of 49 | 200 (100.0%) | 1054 / 16275 / 0 |

## Verdict against CRITERIA-2.md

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

## Reaction time, stopping distance, impact speed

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
