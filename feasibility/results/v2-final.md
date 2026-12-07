## The numbers (primary timing, held-out seeds)

Match rate: hazard events in which the reflex was applied at once. False-match rate: scenarios with an applied reflex in which braking on the same hazards (foresight-brake) did better. Fallback rate: hazard events in which it was not (the loop braked, or kept the AI's command for a hazard not in the path or one the AI tracks). Failures: collisions, spins, leaving the road. Phantom braking (class benign): at or below -5 m/s^2 (and -3 m/s^2) for at least 20 ms, for a pedestrian who never enters the path.

| class | n | match rate | false-match rate | fallback rate | AI alone fails | best brake rule fails | foresight fails | oracle fails | foresight vs best rule: worse / better, p |
|---|---|---|---|---|---|---|---|---|---|
| child | 1000 | 95.2% (1187/1247) | 11.1% (104/941) | 4.8% | 180 (18.0%) | 164 (16.4%), brake-ttc-hand | 148 (14.8%) | 127 (12.7%) | 21 / 37, p = 0.048 |
| object | 1000 | 83.6% (1110/1327) | 6.4% (64/1000) | 16.4% | 149 (14.9%) | 129 (12.9%), brake-ttc-hand | 83 (8.3%) | 76 (7.6%) | 9 / 55, p = 3.5e-09 |
| slip | 300 | 0.0% (0/0) | 0.0% (0/0) | 0.0% | 22 (7.3%) | 22 (7.3%), brake-ttc | 22 (7.3%) | 22 (7.3%) | 0 / 0, p = 1 |
| gust | 200 | 0.0% (0/0) | 0.0% (0/0) | 0.0% | 3 (1.5%) | 3 (1.5%), brake-ttc | 3 (1.5%) | 0 (0.0%) | 0 / 0, p = 1 |
| ooc | 400 | 99.3% (424/427) | 6.4% (25/389) | 0.7% | 33 (8.2%) | 33 (8.2%), brake-lane | 35 (8.8%) | 26 (6.5%) | 3 / 1, p = 0.62 |
| kill | 600 | 61.3% (328/535) | 8.6% (28/327) | 38.7% | 71 (11.8%) | 57 (9.5%), brake-ttc | 57 (9.5%) | 47 (7.8%) | 17 / 17, p = 1 |
| benign | 1000 | 100.0% (1294/1294) | 0.0% (0/562) | 0.0% | 0 (0.0%) | 0 (0.0%), brake-hand | 0 (0.0%) | 0 (0.0%) | 0 / 0, p = 1 |

Phantom braking, class benign (1000 scenarios; best brake rule chosen per threshold after the run):

| threshold | AI alone | best brake rule | foresight | oracle | foresight vs best rule: worse / better, p |
|---|---|---|---|---|---|
| -5 m/s^2 | 18 (1.8%) | 21 (2.1%), brake-lane | 20 (2.0%) | 8 (0.8%) | 2 / 3, p = 1 |
| -3 m/s^2 | 101 (10.1%) | 103 (10.3%), brake-lane | 107 (10.7%) | 66 (6.6%) | 8 / 4, p = 0.39 |

## Verdict against CRITERIA-3.md

- P1 beats the best brake rule (child or object, p < 0.05): pass child: 21 worse / 37 better than brake-ttc-hand, p = 0.048; object: 9 worse / 55 better than brake-ttc-hand, p = 3.5e-09
- P2 no worse than the AI alone in any class: pass
- P3 phantom braking no worse than the best brake rule: pass
- G1 match rate: pass (pooled 92.8%; child 95.2%, object 83.6%, benign 100.0%)
- check, the loop within its bound: pass (longest history 51 ticks of 51, widest hazard 25 zones of 25, over 9000 of 9000 runs)
- reported with CRITERIA-2's bar, not deciding: G2 agreement: FAIL (median steering 0.023 rad, acceleration 0.4 m/s^2, over 4461 events)
- reported with CRITERIA-2's bar, not deciding: G4 against foresight-brake (at most 1 point worse in every class): FAIL (fails in ['ooc', 'kill'])
- reported with CRITERIA-2's bar, not deciding: G5 false matches: FAIL (rate 6.9%, helped 5.3%)
- reported, not a criterion: CRITERIA-2's G3 (5 points at p < 0.01) would pass in no class
- **GO**

## P2 in detail: foresight against the AI alone and foresight-brake

| class | n | foresight | AI alone | worse / better, p | foresight-brake |
|---|---|---|---|---|---|
| child | 1000 | 14.8% | 18.0% | 10 / 42, p = 9.1e-06 | 14.8% |
| object | 1000 | 8.3% | 14.9% | 14 / 80, p = 2.1e-12 | 16.4% |
| slip | 300 | 7.3% | 7.3% | 0 / 0, p = 1 | 7.3% |
| gust | 200 | 1.5% | 1.5% | 0 / 0, p = 1 | 1.5% |
| ooc | 400 | 8.8% | 8.2% | 3 / 1, p = 0.62 | 6.0% |
| kill | 600 | 9.5% | 11.8% | 6 / 20, p = 0.0094 | 7.2% |
| benign | 1000 | 0.0% | 0.0% | 0 / 0, p = 1 | 0.1% |

## Failures by vehicle, with 95% Wilson intervals

| class | n | normal | brake-latch | brake-hand | brake-ttc | brake-ttc-hand | brake-lane | foresight | foresight-brake | oracle |
|---|---|---|---|---|---|---|---|---|---|---|
| child | 1000 | 18.0% [15.7-20.5] | 20.5% [18.1-23.1] | 17.2% [15.0-19.7] | 17.8% [15.6-20.3] | 16.4% [14.2-18.8] | 16.6% [14.4-19.0] | 14.8% [12.7-17.1] | 14.8% [12.7-17.1] | 12.7% [10.8-14.9] |
| object | 1000 | 14.9% [12.8-17.2] | 17.3% [15.1-19.8] | 13.6% [11.6-15.9] | 15.4% [13.3-17.8] | 12.9% [11.0-15.1] | 13.7% [11.7-16.0] | 8.3% [6.7-10.2] | 16.4% [14.2-18.8] | 7.6% [6.1-9.4] |
| slip | 300 | 7.3% [4.9-10.9] | 58.3% [52.7-63.8] | 13.3% [9.9-17.6] | 7.3% [4.9-10.9] | 7.3% [4.9-10.9] | 7.3% [4.9-10.9] | 7.3% [4.9-10.9] | 7.3% [4.9-10.9] | 7.3% [4.9-10.9] |
| gust | 200 | 1.5% [0.5-4.3] | 4.0% [2.0-7.7] | 2.0% [0.8-5.0] | 1.5% [0.5-4.3] | 1.5% [0.5-4.3] | 1.5% [0.5-4.3] | 1.5% [0.5-4.3] | 1.5% [0.5-4.3] | 0.0% [0.0-1.9] |
| ooc | 400 | 8.2% [5.9-11.4] | 12.0% [9.2-15.6] | 8.5% [6.1-11.6] | 10.0% [7.4-13.3] | 8.8% [6.4-11.9] | 8.2% [5.9-11.4] | 8.8% [6.4-11.9] | 6.0% [4.1-8.8] | 6.5% [4.5-9.4] |
| kill | 600 | 11.8% [9.5-14.7] | 10.2% [8.0-12.8] | 10.5% [8.3-13.2] | 9.5% [7.4-12.1] | 9.8% [7.7-12.5] | 10.5% [8.3-13.2] | 9.5% [7.4-12.1] | 7.2% [5.4-9.5] | 7.8% [5.9-10.3] |
| benign | 1000 | 0.0% [0.0-0.4] | 0.4% [0.2-1.0] | 0.0% [0.0-0.4] | 0.1% [0.0-0.6] | 0.0% [0.0-0.4] | 0.0% [0.0-0.4] | 0.0% [0.0-0.4] | 0.1% [0.0-0.6] | 0.0% [0.0-0.4] |

How they ended:

- child: normal {'object': 169, 'ok': 820, 'oncoming': 7, 'parked': 4}; brake-latch {'object': 154, 'ok': 795, 'oncoming': 3, 'spin': 48}; brake-hand {'object': 165, 'ok': 828, 'oncoming': 4, 'parked': 2, 'road': 1}; brake-ttc {'object': 162, 'ok': 822, 'oncoming': 4, 'parked': 3, 'spin': 9}; brake-ttc-hand {'object': 155, 'ok': 836, 'oncoming': 4, 'parked': 5}; brake-lane {'object': 159, 'ok': 834, 'oncoming': 5, 'parked': 2}; foresight {'object': 137, 'ok': 852, 'oncoming': 4, 'parked': 4, 'road': 3}; foresight-brake {'object': 137, 'ok': 852, 'oncoming': 2, 'spin': 9}; oracle {'object': 125, 'ok': 873, 'oncoming': 2}
- object: normal {'object': 139, 'ok': 851, 'parked': 9, 'road': 1}; brake-latch {'object': 145, 'ok': 827, 'spin': 28}; brake-hand {'object': 124, 'ok': 864, 'parked': 7, 'road': 1, 'spin': 4}; brake-ttc {'object': 139, 'ok': 846, 'road': 2, 'spin': 13}; brake-ttc-hand {'object': 117, 'ok': 871, 'parked': 7, 'road': 2, 'spin': 3}; brake-lane {'object': 122, 'ok': 863, 'parked': 11, 'road': 2, 'spin': 2}; foresight {'object': 81, 'ok': 917, 'parked': 2}; foresight-brake {'object': 142, 'ok': 836, 'spin': 22}; oracle {'object': 76, 'ok': 924}
- slip: normal {'ok': 278, 'road': 21, 'spin': 1}; brake-latch {'ok': 125, 'road': 112, 'spin': 63}; brake-hand {'ok': 260, 'road': 36, 'spin': 4}; brake-ttc {'ok': 278, 'road': 21, 'spin': 1}; brake-ttc-hand {'ok': 278, 'road': 21, 'spin': 1}; brake-lane {'ok': 278, 'road': 21, 'spin': 1}; foresight {'ok': 278, 'road': 21, 'spin': 1}; foresight-brake {'ok': 278, 'road': 21, 'spin': 1}; oracle {'ok': 278, 'road': 21, 'spin': 1}
- gust: normal {'ok': 197, 'spin': 3}; brake-latch {'ok': 192, 'spin': 8}; brake-hand {'ok': 196, 'spin': 4}; brake-ttc {'ok': 197, 'spin': 3}; brake-ttc-hand {'ok': 197, 'spin': 3}; brake-lane {'ok': 197, 'spin': 3}; foresight {'ok': 197, 'spin': 3}; foresight-brake {'ok': 197, 'spin': 3}; oracle {'ok': 200}
- ooc: normal {'object': 33, 'ok': 367}; brake-latch {'object': 41, 'ok': 352, 'spin': 7}; brake-hand {'object': 34, 'ok': 366}; brake-ttc {'object': 40, 'ok': 360}; brake-ttc-hand {'object': 35, 'ok': 365}; brake-lane {'object': 33, 'ok': 367}; foresight {'object': 35, 'ok': 365}; foresight-brake {'object': 24, 'ok': 376}; oracle {'object': 26, 'ok': 374}
- kill: normal {'object': 70, 'ok': 529, 'oncoming': 1}; brake-latch {'object': 59, 'ok': 539, 'oncoming': 1, 'spin': 1}; brake-hand {'object': 62, 'ok': 537, 'oncoming': 1}; brake-ttc {'object': 55, 'ok': 543, 'oncoming': 1, 'spin': 1}; brake-ttc-hand {'object': 58, 'ok': 541, 'oncoming': 1}; brake-lane {'object': 62, 'ok': 537, 'oncoming': 1}; foresight {'object': 55, 'ok': 543, 'oncoming': 1, 'road': 1}; foresight-brake {'object': 43, 'ok': 557}; oracle {'object': 47, 'ok': 553}
- benign: normal {'ok': 1000}; brake-latch {'ok': 996, 'spin': 4}; brake-hand {'ok': 1000}; brake-ttc {'object': 1, 'ok': 999}; brake-ttc-hand {'ok': 1000}; brake-lane {'ok': 1000}; foresight {'ok': 1000}; foresight-brake {'ok': 999, 'spin': 1}; oracle {'ok': 1000}

## Phantom braking by vehicle (class benign)

| vehicle | at -5 m/s^2 [95%] | at -3 m/s^2 [95%] | speed lost, median / p90 (m/s) |
|---|---|---|---|
| normal | 1.8% [1.1-2.8] | 10.1% [8.4-12.1] | 0.1 / 0.51 |
| brake-latch | 41.2% [38.2-44.3] | 43.9% [40.9-47.0] | 0.35 / 6.41 |
| brake-hand | 41.2% [38.2-44.3] | 43.9% [40.9-47.0] | 0.35 / 1.54 |
| brake-ttc | 72.2% [69.3-74.9] | 73.5% [70.7-76.1] | 2.44 / 5.37 |
| brake-ttc-hand | 72.2% [69.3-74.9] | 73.5% [70.7-76.1] | 1.27 / 1.91 |
| brake-lane | 2.1% [1.4-3.2] | 10.3% [8.6-12.3] | 0.1 / 0.51 |
| foresight | 2.0% [1.3-3.1] | 10.7% [8.9-12.8] | 0.1 / 0.52 |
| foresight-brake | 53.0% [49.9-56.1] | 53.3% [50.2-56.4] | 0.65 / 9.11 |
| oracle | 0.8% [0.4-1.6] | 6.6% [5.2-8.3] | 0.07 / 0.46 |

## Every class: foresight against every other vehicle (paired, exact McNemar: worse / better, p)

| class | n | normal | brake-latch | brake-hand | brake-ttc | brake-ttc-hand | brake-lane | foresight-brake | oracle |
|---|---|---|---|---|---|---|---|---|---|
| child | 1000 | 10 / 42, 9.1e-06 | 23 / 80, 1.5e-08 | 12 / 36, 0.00072 | 44 / 74, 0.0073 | 21 / 37, 0.048 | 15 / 33, 0.013 | 53 / 53, 1 | 35 / 14, 0.0038 |
| object | 1000 | 14 / 80, 2.1e-12 | 26 / 116, 9.1e-15 | 4 / 57, 4.9e-13 | 28 / 99, 1.7e-10 | 9 / 55, 3.5e-09 | 6 / 60, 2.7e-12 | 26 / 107, 7.2e-13 | 21 / 14, 0.31 |
| slip | 300 | 0 / 0, 1 | 0 / 153, 1.8e-46 | 0 / 18, 7.6e-06 | 0 / 0, 1 | 0 / 0, 1 | 0 / 0, 1 | 0 / 0, 1 | 0 / 0, 1 |
| gust | 200 | 0 / 0, 1 | 1 / 6, 0.12 | 0 / 1, 1 | 0 / 0, 1 | 0 / 0, 1 | 0 / 0, 1 | 0 / 0, 1 | 3 / 0, 0.25 |
| ooc | 400 | 3 / 1, 0.62 | 1 / 14, 0.00098 | 2 / 1, 1 | 8 / 13, 0.38 | 3 / 3, 1 | 3 / 1, 0.62 | 14 / 3, 0.013 | 9 / 0, 0.0039 |
| kill | 600 | 6 / 20, 0.0094 | 10 / 14, 0.54 | 7 / 13, 0.26 | 17 / 17, 1 | 11 / 13, 0.84 | 7 / 13, 0.26 | 21 / 7, 0.013 | 35 / 25, 0.25 |
| benign | 1000 | 0 / 0, 1 | 0 / 4, 0.12 | 0 / 0, 1 | 0 / 1, 1 | 0 / 0, 1 | 0 / 0, 1 | 0 / 1, 1 | 0 / 0, 1 |

## Did foresight act differently?

Tick by tick on the same seed: a tick differs from a vehicle when the applied steering differs by more than 0.01 rad or the acceleration demand by more than 1 m/s^2 (or that vehicle had already failed). "Both": the AI alone and the class's best brake rule. Ticks by mode: 0 the AI's command, 1 the reflex, 2 full braking outside the reflex, 3 the AI's command for a hazard outside the reflex, 5 the controlled stop.

| class | scenarios | with the reflex applied | reflex differed from both (scenarios) | reflex ticks that differed from both | first reflex tick differed from both | any intervention differed from both (scenarios) | ticks by mode 1 / 2 / 3 / 5 |
|---|---|---|---|---|---|---|---|
| child | 1000 | 941 | 940 (99.9%) | 912340 of 1424537 (64.0%) | 668 of 941 | 940 (94.0%) | 1424537 / 569 / 16190 / 0 |
| object | 1000 | 1000 | 1000 (100.0%) | 1679060 of 2347829 (71.5%) | 894 of 1000 | 1000 (100.0%) | 2347829 / 38186 / 17764 / 0 |
| slip | 300 | 0 | 0 (0.0%) | 0 of 0 (0.0%) | 0 of 0 | 0 (0.0%) | 0 / 0 / 0 / 0 |
| gust | 200 | 0 | 0 (0.0%) | 0 of 0 (0.0%) | 0 of 0 | 0 (0.0%) | 0 / 0 / 0 / 0 |
| ooc | 400 | 389 | 389 (100.0%) | 423288 of 784395 (54.0%) | 309 of 389 | 389 (97.2%) | 784395 / 0 / 2346 / 0 |
| kill | 600 | 327 | 326 (99.7%) | 241525 of 390097 (61.9%) | 242 of 327 | 600 (100.0%) | 390097 / 6518 / 41016 / 547457 |
| benign | 1000 | 562 | 556 (98.9%) | 215639 of 308069 (70.0%) | 395 of 562 | 556 (55.6%) | 308069 / 0 / 368 / 0 |

## Foresight's hazard events

| class | hazard events | reflex at once [95%] | braked at once | AI's command at once | in the path at onset | reflex share of event ticks | false triggers (per km) | futures / samples per cycle (median) | fit residual steering / acceleration |
|---|---|---|---|---|---|---|---|---|---|
| child | 1247 | 95.2% [93.9-96.2] | 3 | 57 | 54 | 98.8% | 8 (0.2) | 1399.0 / 11591.0 | 0.023 / 1.43 |
| object | 1327 | 83.6% [81.6-85.5] | 152 | 65 | 1251 | 97.7% | 2 (0.06) | 203.0 / 2345.0 | 0.019 / 1.14 |
| slip | 0 | - | 0 | 0 | 0 | 0.0% | 0 (0.0) | - / - | - / - |
| gust | 0 | - | 0 | 0 | 0 | 0.0% | 0 (0.0) | 195.0 / 2211.0 | 0.023 / 1.58 |
| ooc | 427 | 99.3% [98.0-99.8] | 0 | 3 | 3 | 99.7% | 2 (0.19) | 1416.0 / 12368.0 | 0.025 / 1.47 |
| kill | 535 | 61.3% [57.1-65.3] | 2 | 205 | 52 | 89.1% | 6 (0.31) | 1348.0 / 10744.0 | 0.022 / 1.33 |
| benign | 1294 | 100.0% [99.7-100.0] | 0 | 0 | 1 | 99.9% | 11 (0.24) | 1405.0 / 10657.0 | 0.024 / 1.53 |

## False matches (foresight against foresight-brake)

| class | scenarios with the reflex applied | false match | rate | answer helped | rate |
|---|---|---|---|---|---|
| child | 941 | 104 | 11.1% | 53 | 5.6% |
| object | 1000 | 64 | 6.4% | 107 | 10.7% |
| slip | 0 | 0 | 0.0% | 0 | 0.0% |
| gust | 0 | 0 | 0.0% | 0 | 0.0% |
| ooc | 389 | 25 | 6.4% | 3 | 0.8% |
| kill | 327 | 28 | 8.6% | 7 | 2.1% |
| benign | 562 | 0 | 0.0% | 1 | 0.2% |
| all | 3219 | 221 | 6.9% | 171 | 5.3% |

False-match scenarios (221):
- {'cls': 'child', 'seed': 3000005, 'fs': ('object', 9.98), 'brake': ('ok', 0.0), 'detail': {'vmax': 3.070746937442842, 'theta': 26.018604230952683, 'stops': False, 'depth': 0.28618103532603184}}
- {'cls': 'child', 'seed': 3000008, 'fs': ('object', 4.12), 'brake': ('object', 1.64), 'detail': {'vmax': 2.602515092809173, 'theta': -23.94529186032745, 'stops': False, 'depth': 0.5936231573601924}}
- {'cls': 'child', 'seed': 3000009, 'fs': ('object', 7.2), 'brake': ('object', 6.13), 'detail': {'vmax': 3.145517415134828, 'theta': -12.950251178277894, 'stops': False, 'depth': 0.395304964743977}}
- {'cls': 'child', 'seed': 3000012, 'fs': ('object', 5.29), 'brake': ('ok', 0.0), 'detail': {'vmax': 3.301233960270476, 'theta': -21.97207240782268, 'stops': False, 'depth': 0.47504236756823864}}
- {'cls': 'child', 'seed': 3000030, 'fs': ('object', 11.18), 'brake': ('object', 3.89), 'detail': {'vmax': 2.512832997255318, 'theta': 2.7201436756412676, 'stops': False, 'depth': 0.22828738361521977}}
- {'cls': 'child', 'seed': 3000033, 'fs': ('object', 3.41), 'brake': ('ok', 0.0), 'detail': {'vmax': 3.0549759467573323, 'theta': -15.07068051690025, 'stops': False, 'depth': 0.30096659058127084}}
- {'cls': 'child', 'seed': 3000045, 'fs': ('object', 9.47), 'brake': ('object', 8.11), 'detail': {'vmax': 3.2164649829472163, 'theta': 10.81338876776627, 'stops': False, 'depth': 0.9345672407739287}}
- {'cls': 'child', 'seed': 3000052, 'fs': ('object', 2.87), 'brake': ('ok', 0.0), 'detail': {'vmax': 2.1888323988736285, 'theta': 2.227385762711762, 'stops': False, 'depth': 0.6725646297316674}}
- {'cls': 'child', 'seed': 3000055, 'fs': ('oncoming', 18.33), 'brake': ('ok', 0.0), 'detail': {'vmax': 1.873126081132448, 'theta': -17.542966392138702, 'stops': False, 'depth': 0.6849227126872572}}
- {'cls': 'child', 'seed': 3000056, 'fs': ('object', 8.28), 'brake': ('object', 6.97), 'detail': {'vmax': 3.0311081279432788, 'theta': 15.820210343898076, 'stops': True, 'depth': 0.576072137054245}}
- {'cls': 'child', 'seed': 3000058, 'fs': ('parked', 10.88), 'brake': ('ok', 0.0), 'detail': {'vmax': 2.350981658067168, 'theta': 2.116990293226145, 'stops': True, 'depth': 0.5047811470718728}}
- {'cls': 'child', 'seed': 3000064, 'fs': ('parked', 8.8), 'brake': ('ok', 0.0), 'detail': {'vmax': 2.902793712284603, 'theta': 26.802849613742346, 'stops': False, 'depth': 0.6649174377713344}}
- {'cls': 'child', 'seed': 3000077, 'fs': ('object', 12.35), 'brake': ('object', 8.19), 'detail': {'vmax': 3.228971110281985, 'theta': -34.96991656558018, 'stops': False, 'depth': 0.2760255336103261}}
- {'cls': 'child', 'seed': 3000091, 'fs': ('object', 6.78), 'brake': ('object', 5.24), 'detail': {'vmax': 2.8044739481661014, 'theta': -26.135726979664767, 'stops': False, 'depth': 0.724022578028487}}
- {'cls': 'child', 'seed': 3000108, 'fs': ('object', 9.7), 'brake': ('ok', 0.0), 'detail': {'vmax': 3.0499288787163548, 'theta': 7.526134879706916, 'stops': False, 'depth': 0.6291171446119388}}
- {'cls': 'child', 'seed': 3000115, 'fs': ('object', 3.73), 'brake': ('ok', 0.0), 'detail': {'vmax': 2.5959486878798708, 'theta': -4.63551014018336, 'stops': True, 'depth': 0.5708132921644397}}
- {'cls': 'child', 'seed': 3000144, 'fs': ('object', 5.65), 'brake': ('ok', 0.0), 'detail': {'vmax': 2.481597527611119, 'theta': 27.916374673422084, 'stops': False, 'depth': 0.3079169676054261}}
- {'cls': 'child', 'seed': 3000145, 'fs': ('object', 7.41), 'brake': ('object', 5.23), 'detail': {'vmax': 2.124037805254531, 'theta': 23.75193739989819, 'stops': False, 'depth': 0.27099469743665}}
- {'cls': 'child', 'seed': 3000162, 'fs': ('object', 8.15), 'brake': ('object', 3.94), 'detail': {'vmax': 2.159945002701755, 'theta': -20.739123358249152, 'stops': False, 'depth': 0.8206774882812979}}
- {'cls': 'child', 'seed': 3000172, 'fs': ('object', 10.46), 'brake': ('object', 9.23), 'detail': {'vmax': 2.0587210288926863, 'theta': -0.019521848123766006, 'stops': False, 'depth': 0.5954209899735148}}
- {'cls': 'child', 'seed': 3000183, 'fs': ('object', 0.4), 'brake': ('ok', 0.0), 'detail': {'vmax': 2.089642308323919, 'theta': -19.352066853706994, 'stops': False, 'depth': 0.63494867023556}}
- {'cls': 'child', 'seed': 3000186, 'fs': ('object', 10.15), 'brake': ('object', 8.7), 'detail': {'vmax': 2.1460835667504203, 'theta': 20.783585878068898, 'stops': True, 'depth': 0.33390814816770575}}
- {'cls': 'child', 'seed': 3000198, 'fs': ('object', 5.76), 'brake': ('object', 3.47), 'detail': {'vmax': 2.7332086064620995, 'theta': 13.37952144896827, 'stops': False, 'depth': 0.7028969587554774}}
- {'cls': 'child', 'seed': 3000205, 'fs': ('object', 7.08), 'brake': ('ok', 0.0), 'detail': {'vmax': 2.9506574479877865, 'theta': -9.157791882884283, 'stops': False, 'depth': 0.3321951281599659}}
- {'cls': 'child', 'seed': 3000215, 'fs': ('object', 3.73), 'brake': ('ok', 0.0), 'detail': {'vmax': 3.418481134478675, 'theta': 16.62745045992827, 'stops': True, 'depth': 0.36477366618364393}}
- {'cls': 'child', 'seed': 3000250, 'fs': ('object', 5.4), 'brake': ('ok', 0.0), 'detail': {'vmax': 3.38186882560874, 'theta': 33.26435624457963, 'stops': False, 'depth': 0.9184024197121206}}
- {'cls': 'child', 'seed': 3000254, 'fs': ('object', 9.03), 'brake': ('object', 7.5), 'detail': {'vmax': 3.3275724764988275, 'theta': -33.667941260726444, 'stops': False, 'depth': 0.2868808411689899}}
- {'cls': 'child', 'seed': 3000255, 'fs': ('object', 7.32), 'brake': ('object', 5.76), 'detail': {'vmax': 1.791330515908989, 'theta': -17.317974746584678, 'stops': False, 'depth': 0.6425005524489307}}
- {'cls': 'child', 'seed': 3000267, 'fs': ('object', 4.0), 'brake': ('object', 2.36), 'detail': {'vmax': 1.7483847678077746, 'theta': -9.79110769429007, 'stops': False, 'depth': 0.7254975504219212}}
- {'cls': 'child', 'seed': 3000293, 'fs': ('object', 4.21), 'brake': ('object', 2.39), 'detail': {'vmax': 2.808287100404585, 'theta': -28.01093145547717, 'stops': False, 'depth': 0.9329754555545688}}
- {'cls': 'child', 'seed': 3000301, 'fs': ('object', 4.43), 'brake': ('object', 0.0), 'detail': {'vmax': 2.741057851321327, 'theta': -33.83266773506632, 'stops': False, 'depth': 0.814472151521483}}
- {'cls': 'child', 'seed': 3000302, 'fs': ('road', 9.88), 'brake': ('ok', 0.0), 'detail': {'vmax': 2.1856395227981498, 'theta': 19.916570476296783, 'stops': False, 'depth': 0.36631257414326907}}
- {'cls': 'child', 'seed': 3000312, 'fs': ('object', 6.8), 'brake': ('ok', 0.0), 'detail': {'vmax': 2.851816966925205, 'theta': 9.840549365777896, 'stops': True, 'depth': 0.2678667413702723}}
- {'cls': 'child', 'seed': 3000320, 'fs': ('oncoming', 17.75), 'brake': ('object', 0.0), 'detail': {'vmax': 1.831052464275444, 'theta': -17.61560053561221, 'stops': False, 'depth': 0.6385996043516672}}
- {'cls': 'child', 'seed': 3000321, 'fs': ('object', 5.29), 'brake': ('object', 3.31), 'detail': {'vmax': 2.3493499473202926, 'theta': -6.439096274687461, 'stops': True, 'depth': 0.8179422148379476}}
- {'cls': 'child', 'seed': 3000326, 'fs': ('object', 12.18), 'brake': ('object', 6.15), 'detail': {'vmax': 2.568167134316845, 'theta': -0.8117711856565961, 'stops': False, 'depth': 0.3028506034442715}}
- {'cls': 'child', 'seed': 3000360, 'fs': ('object', 5.98), 'brake': ('ok', 0.0), 'detail': {'vmax': 3.454103304877251, 'theta': -29.243575443370602, 'stops': False, 'depth': 0.35243451374776164}}
- {'cls': 'child', 'seed': 3000363, 'fs': ('object', 8.55), 'brake': ('ok', 0.0), 'detail': {'vmax': 2.9625856989712336, 'theta': -19.415776549227594, 'stops': False, 'depth': 0.38232367895201735}}
- {'cls': 'child', 'seed': 3000371, 'fs': ('object', 11.56), 'brake': ('object', 6.57), 'detail': {'vmax': 3.0887968821864016, 'theta': -16.145299464012787, 'stops': False, 'depth': 0.29066376262794924}}
- {'cls': 'child', 'seed': 3000386, 'fs': ('object', 10.12), 'brake': ('object', 9.07), 'detail': {'vmax': 2.2472602562503026, 'theta': 33.47022339615994, 'stops': False, 'depth': 0.3754872586446533}}
- {'cls': 'child', 'seed': 3000390, 'fs': ('object', 10.19), 'brake': ('object', 8.71), 'detail': {'vmax': 1.7269824820330975, 'theta': 19.097833780391632, 'stops': False, 'depth': 0.8567974948464514}}
- {'cls': 'child', 'seed': 3000391, 'fs': ('object', 6.77), 'brake': ('object', 5.39), 'detail': {'vmax': 2.5702348810567623, 'theta': -16.10307792535261, 'stops': False, 'depth': 0.3390185380435684}}
- {'cls': 'child', 'seed': 3000411, 'fs': ('object', 5.49), 'brake': ('ok', 0.0), 'detail': {'vmax': 1.5034923421396207, 'theta': 29.310738665841, 'stops': True, 'depth': 0.794219118001714}}
- {'cls': 'child', 'seed': 3000418, 'fs': ('object', 4.73), 'brake': ('ok', 0.0), 'detail': {'vmax': 1.5390499605854138, 'theta': 11.77200113386256, 'stops': False, 'depth': 0.9517742342227375}}
- {'cls': 'child', 'seed': 3000431, 'fs': ('object', 7.65), 'brake': ('ok', 0.0), 'detail': {'vmax': 2.7006643744908754, 'theta': -17.425152151123147, 'stops': True, 'depth': 0.575076387885547}}
- {'cls': 'child', 'seed': 3000432, 'fs': ('object', 11.36), 'brake': ('object', 8.96), 'detail': {'vmax': 2.748952913350958, 'theta': 11.366945197604245, 'stops': False, 'depth': 0.9657435982264613}}
- {'cls': 'child', 'seed': 3000435, 'fs': ('object', 1.08), 'brake': ('ok', 0.0), 'detail': {'vmax': 1.5152187431353272, 'theta': 15.979971973108832, 'stops': True, 'depth': 0.8027524668872752}}
- {'cls': 'child', 'seed': 3000483, 'fs': ('object', 7.88), 'brake': ('object', 6.29), 'detail': {'vmax': 2.5345714516258155, 'theta': 1.7716458444861516, 'stops': False, 'depth': 0.27316724881649357}}
- {'cls': 'child', 'seed': 3000506, 'fs': ('object', 8.53), 'brake': ('object', 4.75), 'detail': {'vmax': 2.9926041102996335, 'theta': -12.341786284609583, 'stops': False, 'depth': 0.32399173834247064}}
- {'cls': 'child', 'seed': 3000511, 'fs': ('object', 4.95), 'brake': ('ok', 0.0), 'detail': {'vmax': 2.7504040830748298, 'theta': 20.216619282069935, 'stops': False, 'depth': 0.6250919198299423}}
- {'cls': 'child', 'seed': 3000517, 'fs': ('object', 8.11), 'brake': ('object', 4.05), 'detail': {'vmax': 2.2561826748488745, 'theta': -6.190354622484012, 'stops': False, 'depth': 0.5666220776958438}}
- {'cls': 'child', 'seed': 3000520, 'fs': ('object', 8.65), 'brake': ('ok', 0.0), 'detail': {'vmax': 3.3840354105466552, 'theta': -3.850918345249408, 'stops': False, 'depth': 0.7560586495517387}}
- {'cls': 'child', 'seed': 3000538, 'fs': ('object', 9.45), 'brake': ('object', 8.21), 'detail': {'vmax': 2.7289017774701074, 'theta': -34.810237932922384, 'stops': True, 'depth': 0.9964093336763375}}
- {'cls': 'child', 'seed': 3000539, 'fs': ('object', 4.8), 'brake': ('object', 2.87), 'detail': {'vmax': 2.7066175557592485, 'theta': -33.82329947190211, 'stops': False, 'depth': 0.7568333619330618}}
- {'cls': 'child', 'seed': 3000555, 'fs': ('object', 9.06), 'brake': ('object', 6.0), 'detail': {'vmax': 2.690347379653068, 'theta': -18.57887746526597, 'stops': False, 'depth': 0.2536822265098946}}
- {'cls': 'child', 'seed': 3000568, 'fs': ('object', 6.47), 'brake': ('ok', 0.0), 'detail': {'vmax': 2.362011574331875, 'theta': 1.6440596281461242, 'stops': False, 'depth': 0.4047808726465202}}
- {'cls': 'child', 'seed': 3000579, 'fs': ('parked', 8.7), 'brake': ('ok', 0.0), 'detail': {'vmax': 3.3293529901230348, 'theta': 34.36967439225765, 'stops': False, 'depth': 0.5958680118045883}}
- {'cls': 'child', 'seed': 3000583, 'fs': ('object', 7.1), 'brake': ('object', 5.35), 'detail': {'vmax': 2.8253240821144905, 'theta': -19.398501154760968, 'stops': False, 'depth': 0.7874033632057829}}
- {'cls': 'child', 'seed': 3000584, 'fs': ('object', 7.26), 'brake': ('object', 3.76), 'detail': {'vmax': 3.02148078877654, 'theta': -33.87822202531695, 'stops': False, 'depth': 0.8310195931504281}}
- {'cls': 'child', 'seed': 3000588, 'fs': ('object', 10.32), 'brake': ('object', 9.32), 'detail': {'vmax': 2.3586230278008604, 'theta': -21.983112013381522, 'stops': False, 'depth': 0.6728170396927367}}
- {'cls': 'child', 'seed': 3000624, 'fs': ('object', 5.17), 'brake': ('ok', 0.0), 'detail': {'vmax': 2.902911217752807, 'theta': -7.543829459602133, 'stops': True, 'depth': 0.7316371292712036}}
- {'cls': 'child', 'seed': 3000643, 'fs': ('object', 5.28), 'brake': ('object', 2.56), 'detail': {'vmax': 2.4614814838989987, 'theta': 10.655332172966197, 'stops': False, 'depth': 0.8756958499320462}}
- {'cls': 'child', 'seed': 3000646, 'fs': ('object', 4.77), 'brake': ('ok', 0.0), 'detail': {'vmax': 1.61064712894627, 'theta': 17.339891886607944, 'stops': True, 'depth': 0.24994041417528942}}
- {'cls': 'child', 'seed': 3000652, 'fs': ('object', 12.35), 'brake': ('object', 11.19), 'detail': {'vmax': 3.020421510210565, 'theta': -21.434527371703453, 'stops': False, 'depth': 0.9293604643760227}}
- {'cls': 'child', 'seed': 3000653, 'fs': ('object', 1.53), 'brake': ('ok', 0.0), 'detail': {'vmax': 1.5886194375886977, 'theta': -17.32506813017923, 'stops': False, 'depth': 0.3636428026988148}}
- {'cls': 'child', 'seed': 3000661, 'fs': ('object', 2.3), 'brake': ('ok', 0.0), 'detail': {'vmax': 2.5760798984529774, 'theta': -29.997886351572483, 'stops': False, 'depth': 0.7879739433504536}}
- {'cls': 'child', 'seed': 3000666, 'fs': ('object', 4.87), 'brake': ('ok', 0.0), 'detail': {'vmax': 2.0927410116284024, 'theta': -29.729350915512445, 'stops': False, 'depth': 0.9944971141924508}}
- {'cls': 'child', 'seed': 3000668, 'fs': ('road', 8.61), 'brake': ('ok', 0.0), 'detail': {'vmax': 2.051227115834851, 'theta': -11.290523637290967, 'stops': False, 'depth': 0.5731686467706425}}
- {'cls': 'child', 'seed': 3000685, 'fs': ('object', 4.4), 'brake': ('ok', 0.0), 'detail': {'vmax': 2.439204415615277, 'theta': -8.711894550996242, 'stops': False, 'depth': 0.3414901081361904}}
- {'cls': 'child', 'seed': 3000689, 'fs': ('object', 2.18), 'brake': ('ok', 0.0), 'detail': {'vmax': 1.6784307821157771, 'theta': 21.5014645038437, 'stops': True, 'depth': 0.6080319278959951}}
- {'cls': 'child', 'seed': 3000693, 'fs': ('object', 8.86), 'brake': ('object', 7.26), 'detail': {'vmax': 1.5653774365134454, 'theta': 2.4731120329440017, 'stops': False, 'depth': 0.392847620762522}}
- {'cls': 'child', 'seed': 3000694, 'fs': ('object', 10.68), 'brake': ('object', 9.67), 'detail': {'vmax': 2.8591053180811823, 'theta': 6.57360316255798, 'stops': False, 'depth': 0.8074035514726361}}
- {'cls': 'child', 'seed': 3000696, 'fs': ('object', 10.12), 'brake': ('object', 8.58), 'detail': {'vmax': 2.999282632938874, 'theta': -19.172173884015436, 'stops': False, 'depth': 0.5107750898160726}}
- {'cls': 'child', 'seed': 3000697, 'fs': ('object', 6.89), 'brake': ('object', 3.83), 'detail': {'vmax': 3.2515178581390027, 'theta': -21.04224652556067, 'stops': False, 'depth': 0.9788908985977316}}
- {'cls': 'child', 'seed': 3000698, 'fs': ('object', 10.54), 'brake': ('object', 7.72), 'detail': {'vmax': 2.284810360266316, 'theta': 29.9809578936471, 'stops': False, 'depth': 0.9091258091334096}}
- {'cls': 'child', 'seed': 3000726, 'fs': ('object', 0.98), 'brake': ('ok', 0.0), 'detail': {'vmax': 1.6412350430362388, 'theta': 18.34529770336563, 'stops': True, 'depth': 0.6264767417500532}}
- {'cls': 'child', 'seed': 3000729, 'fs': ('road', 5.1), 'brake': ('ok', 0.0), 'detail': {'vmax': 2.209314965520173, 'theta': -16.16438502245278, 'stops': False, 'depth': 0.5900911010921962}}
- {'cls': 'child', 'seed': 3000733, 'fs': ('object', 6.78), 'brake': ('object', 3.0), 'detail': {'vmax': 1.5838741208578502, 'theta': -4.198628434862947, 'stops': False, 'depth': 0.9445159812446373}}
- {'cls': 'child', 'seed': 3000748, 'fs': ('object', 6.92), 'brake': ('object', 5.48), 'detail': {'vmax': 3.114986630062139, 'theta': -31.300472677629326, 'stops': False, 'depth': 0.2813794272382003}}
- {'cls': 'child', 'seed': 3000749, 'fs': ('object', 6.97), 'brake': ('ok', 0.0), 'detail': {'vmax': 3.227590819669257, 'theta': -30.60867722834466, 'stops': False, 'depth': 0.7788865852668374}}

## Reaction time, stopping distance, impact speed

| class | vehicle | reaction ms (median) | brake ms | steer ms | stopping distance m | impact m/s (collisions) |
|---|---|---|---|---|---|---|
| child | normal | 211 | 263 | 337 | 12.9 | 8.1 |
| child | brake-latch | 212 | 326 | 448 | 15.1 | 7.7 |
| child | brake-hand | 212 | 326 | 364 | 14.2 | 7.7 |
| child | brake-ttc | 204 | 306 | 483 | 10.5 | 7.0 |
| child | brake-ttc-hand | 213 | 315 | 362 | 14.4 | 7.6 |
| child | brake-lane | 213 | 303 | 366 | 14.9 | 7.9 |
| child | foresight | 45 | 311 | 60 | 12.7 | 7.9 |
| child | foresight-brake | 40 | 33 | 411 | 9.9 | 6.7 |
| child | oracle | 33 | 67 | 75 | 15.2 | 7.5 |
| object | normal | 180 | 200 | 379 | 21.7 | 8.9 |
| object | brake-latch | 2 | 2 | 228 | 13.8 | 7.7 |
| object | brake-hand | 2 | 2 | 230 | 19.2 | 7.5 |
| object | brake-ttc | 4 | 4 | 265 | 13.8 | 7.6 |
| object | brake-ttc-hand | 4 | 4 | 261 | 18.4 | 7.8 |
| object | brake-lane | 4 | 4 | 246 | 18.7 | 7.8 |
| object | foresight | 4 | 4 | 4 | 21.1 | 9.0 |
| object | foresight-brake | 4 | 4 | 248 | 11.5 | 7.8 |
| object | oracle | 5 | 15 | 25 | 21.0 | 8.0 |
| slip | normal | 200 | 940 | 296 | - | - |
| slip | brake-latch | 139 | 287 | 296 | - | - |
| slip | brake-hand | 139 | 287 | 296 | - | - |
| slip | brake-ttc | 200 | 940 | 296 | - | - |
| slip | brake-ttc-hand | 200 | 940 | 296 | - | - |
| slip | brake-lane | 200 | 940 | 296 | - | - |
| slip | foresight | 200 | 940 | 296 | - | - |
| slip | foresight-brake | 200 | 940 | 296 | - | - |
| slip | oracle | 14 | 778 | 96 | - | - |
| gust | normal | 446 | 2686 | 575 | - | - |
| gust | brake-latch | 446 | 2103 | 575 | - | - |
| gust | brake-hand | 446 | 2103 | 575 | - | - |
| gust | brake-ttc | 446 | 2686 | 575 | - | - |
| gust | brake-ttc-hand | 446 | 2686 | 575 | - | - |
| gust | brake-lane | 446 | 2686 | 575 | - | - |
| gust | foresight | 446 | 2686 | 575 | - | - |
| gust | foresight-brake | 446 | 2686 | 575 | - | - |
| gust | oracle | 157 | - | 422 | - | - |
| ooc | normal | 1108 | 654 | 1440 | - | 8.1 |
| ooc | brake-latch | 468 | 507 | 1136 | 35.6 | 7.6 |
| ooc | brake-hand | 468 | 507 | 1508 | - | 8.2 |
| ooc | brake-ttc | 390 | 628 | 1482 | 54.3 | 6.8 |
| ooc | brake-ttc-hand | 429 | 687 | 1701 | 55.0 | 7.3 |
| ooc | brake-lane | 479 | 402 | 1380 | - | 8.1 |
| ooc | foresight | 123 | 402 | 162 | 50.5 | 8.4 |
| ooc | foresight-brake | 118 | 123 | 1490 | 29.3 | 7.6 |
| ooc | oracle | 98 | 401 | 339 | - | 7.7 |
| kill | normal | 358 | 481 | 536 | 9.3 | 6.6 |
| kill | brake-latch | 330 | 459 | 574 | 7.6 | 6.3 |
| kill | brake-hand | 330 | 459 | 562 | 8.3 | 6.3 |
| kill | brake-ttc | 308 | 426 | 660 | 7.4 | 5.6 |
| kill | brake-ttc-hand | 308 | 413 | 598 | 6.8 | 5.8 |
| kill | brake-lane | 320 | 454 | 581 | 7.8 | 6.4 |
| kill | foresight | 285 | 422 | 347 | 8.4 | 6.4 |
| kill | foresight-brake | 44 | 40 | 772 | 6.3 | 5.9 |
| kill | oracle | 36 | 54 | 60 | 9.0 | 7.1 |
| benign | normal | 214 | 221 | 262 | - | - |
| benign | brake-latch | 214 | 659 | 263 | 17.2 | - |
| benign | brake-hand | 214 | 659 | 262 | - | - |
| benign | brake-ttc | 214 | 397 | 287 | 18.0 | 4.1 |
| benign | brake-ttc-hand | 215 | 394 | 271 | - | - |
| benign | brake-lane | 214 | 221 | 262 | - | - |
| benign | foresight | 157 | 222 | 159 | - | - |
| benign | foresight-brake | 157 | 85 | 258 | 14.1 | - |
| benign | oracle | 43 | 62 | 85 | - | - |

Scenarios where foresight fails and both the AI alone and the best brake rule do not: 21
- {'cls': 'child', 'seed': 3000012, 'end': 'object', 'impact': 5.29, 'detail': {'vmax': 3.301233960270476, 'theta': -21.97207240782268, 'stops': False, 'depth': 0.47504236756823864}}
- {'cls': 'child', 'seed': 3000058, 'end': 'parked', 'impact': 10.88, 'detail': {'vmax': 2.350981658067168, 'theta': 2.116990293226145, 'stops': True, 'depth': 0.5047811470718728}}
- {'cls': 'child', 'seed': 3000108, 'end': 'object', 'impact': 9.7, 'detail': {'vmax': 3.0499288787163548, 'theta': 7.526134879706916, 'stops': False, 'depth': 0.6291171446119388}}
- {'cls': 'child', 'seed': 3000183, 'end': 'object', 'impact': 0.4, 'detail': {'vmax': 2.089642308323919, 'theta': -19.352066853706994, 'stops': False, 'depth': 0.63494867023556}}
- {'cls': 'child', 'seed': 3000360, 'end': 'object', 'impact': 5.98, 'detail': {'vmax': 3.454103304877251, 'theta': -29.243575443370602, 'stops': False, 'depth': 0.35243451374776164}}
- {'cls': 'child', 'seed': 3000661, 'end': 'object', 'impact': 2.3, 'detail': {'vmax': 2.5760798984529774, 'theta': -29.997886351572483, 'stops': False, 'depth': 0.7879739433504536}}
- {'cls': 'child', 'seed': 3000729, 'end': 'road', 'impact': 5.1, 'detail': {'vmax': 2.209314965520173, 'theta': -16.16438502245278, 'stops': False, 'depth': 0.5900911010921962}}
- {'cls': 'child', 'seed': 3000749, 'end': 'object', 'impact': 6.97, 'detail': {'vmax': 3.227590819669257, 'theta': -30.60867722834466, 'stops': False, 'depth': 0.7788865852668374}}
- {'cls': 'child', 'seed': 3000833, 'end': 'object', 'impact': 7.71, 'detail': {'vmax': 3.065195988085706, 'theta': 5.52586947825862, 'stops': False, 'depth': 0.9595594643605749}}
- {'cls': 'object', 'seed': 3010129, 'end': 'object', 'impact': 12.72, 'detail': None}
- {'cls': 'object', 'seed': 3010304, 'end': 'object', 'impact': 6.94, 'detail': None}
- {'cls': 'object', 'seed': 3010364, 'end': 'object', 'impact': 10.82, 'detail': None}
- {'cls': 'object', 'seed': 3010442, 'end': 'object', 'impact': 11.48, 'detail': None}
- {'cls': 'object', 'seed': 3010821, 'end': 'object', 'impact': 6.18, 'detail': None}
- {'cls': 'ooc', 'seed': 3040091, 'end': 'object', 'impact': 8.86, 'detail': {'what': 'runner'}}
- {'cls': 'ooc', 'seed': 3040206, 'end': 'object', 'impact': 9.29, 'detail': {'what': 'runner'}}
- {'cls': 'ooc', 'seed': 3040368, 'end': 'object', 'impact': 9.76, 'detail': {'what': 'runner'}}
- {'cls': 'kill', 'seed': 3050016, 'end': 'object', 'impact': 8.53, 'detail': {'vmax': 1.3801987117862535, 'theta': 25.905340157762367, 'stops': False, 'depth': 0.21899095044102862}}
- {'cls': 'kill', 'seed': 3050044, 'end': 'object', 'impact': 5.82, 'detail': {'vmax': 1.5684755975328792, 'theta': -3.1918310419224767, 'stops': False, 'depth': 0.7403454373687759}}
- {'cls': 'kill', 'seed': 3050147, 'end': 'object', 'impact': 7.48, 'detail': {'vmax': 1.1274219230852496, 'theta': -16.36467930551526, 'stops': True, 'depth': 0.4000508806800223}}
- {'cls': 'kill', 'seed': 3050186, 'end': 'object', 'impact': 7.96, 'detail': {'vmax': 1.8223125581037078, 'theta': -24.44430736243597, 'stops': False, 'depth': 0.43995353655365455}}
