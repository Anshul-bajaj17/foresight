# Foresight v2 (the reflex): results

**Verdict: GO**, under [CRITERIA-3.md](CRITERIA-3.md), from one run on fresh held-out seeds. P1:
with an object in the lane, foresight failed in 8.3% of 1000 scenarios against 12.9% for the best
of the five brake rules (brake-ttc-hand; paired: 9 worse, 55 better, p = 3.5e-09); with the
child, in 14.8% against 16.4% for the same rule (21 worse, 37 better, p = 0.048, just inside the
bar). P1 needs one of the two. It tested two classes, and the child's p = 0.048 is not adjusted
for that: the object is the lead result. P2: in no class did foresight fail significantly more
often than the AI alone, or more than 1 point more often (the closest is ooc: 8.8% against 8.2%,
3 worse, 1 better, p = 0.62). P3: for a pedestrian who stays out of the path, its phantom braking
was not significantly higher than the best brake rule's and at most 1 point higher, at both
thresholds (brake-lane both times: 2.0% against 2.1% at -5 m/s^2, p = 1; 10.7% against 10.3% at
-3 m/s^2, p = 0.39). G1: the reflex was applied at the first tick of 92.8% of the hazard events
in child, object and benign (95.2%, 83.6% and 100% in each). The check: no tick of the loop did
more work than the bound at which its step is timed. Three of CRITERIA-2's conditions, reported
here but not deciding, miss their bars: agreement with the network (median steering difference
0.023 rad; the bar is 0.02), false matches (6.9% of the scenarios with an applied reflex; the bar
is 5%, and the reflex helped in only 5.3%), and the comparison with full braking on every hazard
(more than 1 point worse in ooc and kill). The rule with the fewest failures, brake-ttc-hand,
braked at -5 m/s^2 or harder for 72% of the benign pedestrians. Post hoc, not part of the
verdict: brake-lane, the one rule whose phantom braking was comparable to foresight's (2.1% and
10.3%), also failed more often than foresight, with the child (15 worse, 33 better, p = 0.013)
and with the object (6 worse, 60 better, p = 2.7e-12); see [the post-hoc
table](#post-hoc-not-part-of-the-verdict-foresight-against-brake-lane). The scope is the child
and the object only: there is no slip or gust reflex. As the v2 brief said, work stops here
either way; what comes next is the user's decision.

Host simulation in Python and NumPy on the development PC, 30 November 2026. Simulated time,
simulated vehicles and sensors; nothing here ran on QNX, and nothing here is a measurement of
QNX or a comparison of operating systems.

## Scope

- **Two hazards only: a child and an object.** The reflex is fitted to two imagined hazards: a
  child stepping out between the parked cars on the right, and an object appearing in the lane.
  The pass rule's win over the brake rules (P1) is tested in these two classes only.
- **No slip or gust reflex.** The reflex reads no IMU and has no answer for wheel slip or a
  crosswind gust. In classes slip and gust, foresight is the AI alone. In the final
  run the loop passed on the AI's command at every tick of all 300 slip and 200 gust scenarios,
  and each ended as the AI alone's did (the same end, impact speed and lowest speed).
- **Elsewhere, only a test for harm.** The reflex is applied to whatever the range zones show
  as a hazard: the benign pedestrian, the never-imagined pedestrian from the left, animal and
  runner (class ooc), and the child of class kill once the AI is back. In those classes the pass
  rule asks only that foresight fail neither significantly nor more than 1 point more often than
  the AI alone (P2) and, for the benign pedestrian, that its phantom braking pass P3. Once the AI
  is 150 ms late, the reflex is not used at all.
- **One world, one timing, a simulation.** A straight road with parked cars on the right, an
  oncoming car in some scenarios, one AI timing (a cycle every 100 ms, acting 100 ms after its
  observation), and simulated sensors, all on the development PC. Nothing here was run or
  measured on QNX.

## What was run

- **Code and network**: commit `dce0abc` of this repository (the freeze commit; the network
  `feasibility/net.npz` is the one of the second design, unchanged). Its message lists every
  change made to [CRITERIA-3.md](CRITERIA-3.md) since its first draft (commit `8252a7e`), with
  the reason for each; no bar was lowered. The run used a `git archive` copy of that commit,
  checked identical by SHA-256 to the working copy (43 files) before it started, and
  unchanged again after it ended.
- **Criteria**: [CRITERIA-3.md](CRITERIA-3.md) at `dce0abc`, committed before the final run.
  The second design's [CRITERIA-2.md](CRITERIA-2.md) and [RESULTS.md](RESULTS.md) stay as they
  were.
- **One final run**, 30 November 07:44 to 13:15 UTC, on fresh held-out seeds
  3,000,000 + 10,000 x class index + i, never used before (development used 2,000,000 and up).
  Paired: the nine vehicles of a scenario ran in one job on the same seed, so they met the same
  world and the same sensor noise, and their commands were compared tick by tick. Primary AI
  timing (command and reflex 100 ms after the observation): child 1000, object 1000,
  benign 1000, kill 600, ooc 400, slip 300, gust 200. Nothing was tuned after it.
- **Raw results and full report**: [results/](results/) (`v2-final.jsonl.gz`, the run's log
  `v2-final.log`, and the report as `v2-final.md` and `v2-final.json`).
- **Tables added at the user's request** of 30 November, sent during the run
  (the owner's brief, not published). [results3_extra.py](results3_extra.py) makes four things
  from the raw results, with the frozen report's own definitions: the headline with agreement
  and false matches against their CRITERIA-2 bars, phantom braking for every vehicle, the
  wording for public claims, and the failure modes. It decides nothing. It was committed
  before the run's results were read: the failure-mode rules in `4112846`, the wording of its
  sentences in `bf3b6cb`. Its re-runs of single scenarios are kept in
  `results/v2-final-traces.jsonl`.
- **Reproduce**: `python3 -m venv .venv && .venv/bin/pip install numpy`, then from
  `feasibility/`:
  `OPENBLAS_NUM_THREADS=1 ../.venv/bin/python evaluate.py run --net net.npz --paired --out f.jsonl --seed0 3000000 --sizes child=1000,object=1000,benign=1000,kill=600,ooc=400,slip=300,gust=200`
  and `evaluate.py report3 f.jsonl --md f.md --json f.json`.
  The final run took 5 h 31 min on 19 worker processes (104.8 host-hours); NumPy 2.5.5, Python 3.14.4. Then
  `results3_extra.py trace --workers=8 f.jsonl $(results3_extra.py need f.jsonl) > t.jsonl` and
  `results3_extra.py tables f.jsonl f.json t.jsonl`.

## The numbers the brief asks for (held-out seeds)

Last time's table, with the best of the five brake rules, the oracle, and agreement. **Match
rate**: hazard events in which the reflex was applied at the first tick. **Fallback rate**: the
others, where the loop braked fully or kept the AI's command for a hazard not in the path or one
the AI tracks. **False-match rate**: scenarios with the reflex applied in which full braking on the
same hazards (foresight-brake) did better; "helped" is the reverse. **Agreement**: while the reflex
was applied, how far foresight's command was from the network's output on live perception at the
same tick, averaged over each hazard event's first 150 applied ticks; the median over events.
**Failures**: collisions, spins and leaving the road. The **best brake rule** is the one of five
with the fewest failures in that class, chosen after the run. The last two rows give the pooled
values, each condition's bar, and whether that condition decides the verdict. The bars for
agreement (G2) and false matches (G5) are CRITERIA-2's: CRITERIA-3 reports them but does not
decide on them.

| class | n | match rate | fallback rate | false-match rate (answer helped) | agreement with the network: median difference, steering / acceleration (events) | AI alone fails | best brake rule fails | foresight fails | oracle fails | foresight vs best rule: worse / better, p |
|---|---|---|---|---|---|---|---|---|---|---|
| child | 1000 | 95.2% (1187/1247) | 4.8% | 11.1% (104/941; helped 5.6%) | 0.027 rad / 0.40 m/s^2 (1214) | 180 (18.0%) | 164 (16.4%), brake-ttc-hand | 148 (14.8%) | 127 (12.7%) | 21 / 37, p = 0.048 |
| object | 1000 | 83.6% (1110/1327) | 16.4% | 6.4% (64/1000; helped 10.7%) | 0.021 rad / 0.93 m/s^2 (1132) | 149 (14.9%) | 129 (12.9%), brake-ttc-hand | 83 (8.3%) | 76 (7.6%) | 9 / 55, p = 3.5e-09 |
| slip | 300 | - (no hazard events) | - | - (no reflex applied) | - | 22 (7.3%) | 22 (7.3%), brake-ttc | 22 (7.3%) | 22 (7.3%) | 0 / 0, p = 1 |
| gust | 200 | - (no hazard events) | - | - (no reflex applied) | - | 3 (1.5%) | 3 (1.5%), brake-ttc | 3 (1.5%) | 0 (0.0%) | 0 / 0, p = 1 |
| ooc | 400 | 99.3% (424/427) | 0.7% | 6.4% (25/389; helped 0.8%) | 0.028 rad / 0.11 m/s^2 (426) | 33 (8.2%) | 33 (8.2%), brake-lane | 35 (8.8%) | 26 (6.5%) | 3 / 1, p = 0.62 |
| kill | 600 | 61.3% (328/535) | 38.7% | 8.6% (28/327; helped 2.1%) | 0.019 rad / 0.49 m/s^2 (395) | 71 (11.8%) | 57 (9.5%), brake-ttc | 57 (9.5%) | 47 (7.8%) | 17 / 17, p = 1 |
| benign | 1000 | 100.0% (1294/1294) | 0.0% | 0.0% (0/562; helped 0.2%) | 0.023 rad / 0.22 m/s^2 (1294) | 0 (0.0%) | 0 (0.0%), brake-hand | 0 (0.0%) | 0 (0.0%) | 0 / 0, p = 1 |
| **all classes** | 4500 | 92.8% (3591/3868), child, object and benign pooled | | 6.9% (221/3219; helped 5.3%) | 0.023 rad / 0.40 m/s^2 (4461) | | | | | |
| **bar** | | G1 (CRITERIA-2's bar, deciding): at least 80% pooled and 60% in each of child, object, benign: **met** | | G5 (CRITERIA-2, reported, not deciding): at most 5% pooled and below "answer helped": **not met** | G2 (CRITERIA-2, reported, not deciding): at most 0.02 rad and 1.0 m/s^2: **not met** | | | P2 (deciding): in no class significantly or more than 1 point worse than the AI alone: **met** | | P1 (deciding): better than the best rule in child or object at p < 0.05: **met** |

## Phantom braking, every vehicle (class benign, 1000 scenarios)

| vehicle | at -5 m/s^2 [95%] | foresight vs it at -5: worse / better, p | at -3 m/s^2 [95%] | foresight vs it at -3: worse / better, p | speed lost, median / p90 (m/s) |
|---|---|---|---|---|---|
| normal | 18 (1.8%) [1.1-2.8] | 2 / 0, p = 0.5 | 101 (10.1%) [8.4-12.1] | 9 / 3, p = 0.15 | 0.10 / 0.51 |
| brake-latch | 412 (41.2%) [38.2-44.3] | 0 / 392, p = 2e-118 | 439 (43.9%) [40.9-47.0] | 3 / 335, p = 2.3e-95 | 0.35 / 6.41 |
| brake-hand | 412 (41.2%) [38.2-44.3] | 0 / 392, p = 2e-118 | 439 (43.9%) [40.9-47.0] | 3 / 335, p = 2.3e-95 | 0.35 / 1.54 |
| brake-ttc | 722 (72.2%) [69.3-74.9] | 0 / 702, p = 9.5e-212 | 735 (73.5%) [70.7-76.1] | 3 / 631, p = 1.2e-183 | 2.44 / 5.37 |
| brake-ttc-hand | 722 (72.2%) [69.3-74.9] | 0 / 702, p = 9.5e-212 | 735 (73.5%) [70.7-76.1] | 3 / 631, p = 1.2e-183 | 1.27 / 1.91 |
| brake-lane | 21 (2.1%) [1.4-3.2] (best rule at -5) | 2 / 3, p = 1 | 103 (10.3%) [8.6-12.3] (best rule at -3) | 8 / 4, p = 0.39 | 0.10 / 0.51 |
| **foresight** | 20 (2.0%) [1.3-3.1] | - | 107 (10.7%) [8.9-12.8] | - | 0.10 / 0.52 |
| foresight-brake | 530 (53.0%) [49.9-56.1] | 0 / 510, p = 6e-154 | 533 (53.3%) [50.2-56.4] | 0 / 426, p = 1.2e-128 | 0.65 / 9.11 |
| oracle | 8 (0.8%) [0.4-1.6] | 15 / 3, p = 0.0075 | 66 (6.6%) [5.2-8.3] | 56 / 15, p = 1e-06 | 0.07 / 0.46 |

Foresight braked at -5 m/s^2 or harder for 20 ms or more in 20 of the 1000 benign scenarios, and
on the same seed the AI alone did too in 18 of them. The other 2 (seeds 3060129 and 3060552), and
the 9 of foresight's 107 at -3 m/s^2 that the AI alone did not share, were re-run alone. In every
one the braking was the AI's own command, made on a path that the reflex's steering had changed;
the loop added no braking in any of them (an example is under [Failure modes](#failure-modes)).
The brake rules other than brake-lane braked at -5 m/s^2 or harder for 41% to 72% of these
pedestrians, and foresight-brake, full braking on every hazard that foresight's loop detects, for
53%. The oracle braked least: 0.8% and 6.6%.

## Verdict against CRITERIA-3.md

- P1 beats the best brake rule (child or object, p < 0.05): pass child: 21 worse / 37 better than brake-ttc-hand, p = 0.048; object: 9 worse / 55 better than brake-ttc-hand, p = 3.5e-09
- P2 in no class significantly, or more than 1 point, worse than the AI alone: pass
- P3 phantom braking, at -5 and at -3 m/s^2, not significantly, or more than 1 point, above the best brake rule: pass
- G1 match rate: pass (pooled 92.8%; child 95.2%, object 83.6%, benign 100.0%)
- check, the loop within its bound: pass (longest history 51 ticks of 51, widest hazard 25 zones of 25, over 9000 of 9000 runs)
- reported with CRITERIA-2's bar, not deciding: G2 agreement: FAIL (median steering 0.023 rad, acceleration 0.4 m/s^2, over 4461 events)
- reported with CRITERIA-2's bar, not deciding: G4 against foresight-brake (at most 1 point worse in every class): FAIL (fails in ['ooc', 'kill'])
- reported with CRITERIA-2's bar, not deciding: G5 false matches: FAIL (rate 6.9%, helped 5.3%)
- reported, not a criterion: CRITERIA-2's G3 (5 points at p < 0.01) would pass in no class
- **GO**

P2 and P3 are labelled here with the wording CRITERIA-3 tested. report3.py prints the brief's
shorter labels ("no worse than ..."), which overstate them; its output is unchanged in
[results/v2-final.md](results/v2-final.md). No comparison of P2 or P3 fell exactly on its 1-point
margin (the closest: ooc, 2 more failures than the AI alone in 400 scenarios, +0.5 points; benign
at -3 m/s^2, 4 more phantom brakings than brake-lane in 1000, +0.4 points). report3.py compares
rates in floating point, which can read a difference of exactly 1 point as more than 1 point;
here that decided nothing.

## Post hoc, not part of the verdict: foresight against brake-lane

Added after the GO, at the user's request of 30 November (the owner's brief, not published).
CRITERIA-3 did not name this comparison, and it decides nothing. Brake-lane is the brake rule
whose phantom braking is comparable to foresight's: it was the best rule for P3 at both
thresholds (2.1% at -5 m/s^2 and 10.3% at -3 m/s^2, against foresight's 2.0% and 10.7%), while
the best rule for P1 in both classes, brake-ttc-hand, braked at -5 m/s^2 or harder for 72.2% of
the benign pedestrians. The comparison was chosen after the results were seen, and its p-values
are adjusted neither for that nor for the number of comparisons. It uses the same paired
scenarios and the same exact two-sided McNemar test as the verdict; the counts are those of the
frozen report ([results/v2-final.md](results/v2-final.md), tables "Failures by vehicle" and
"Every class"), recounted from the raw records.

| class | n | brake-lane fails [95%] | foresight fails [95%] | foresight less brake-lane | only foresight failed / only brake-lane failed | exact McNemar p (two-sided) |
|---|---|---|---|---|---|---|
| child | 1000 | 166 (16.6%) [14.4-19.0] | 148 (14.8%) [12.7-17.1] | -1.8 points | 15 / 33 | 0.013 |
| object | 1000 | 137 (13.7%) [11.7-16.0] | 83 (8.3%) [6.7-10.2] | -5.4 points | 6 / 60 | 2.7e-12 |

## How CRITERIA-3 differs from the v2 brief

The brief's "Foresight v2" request (the owner's brief, not published) set the rules, and
[CRITERIA-3.md](CRITERIA-3.md) turned them into tests before the final run. This section lists
every way CRITERIA-3 departs from the brief's words: in the pass rule, in the reflex itself, and in
the baselines, classes and measures. On 30 November, during the run, the user accepted the 1-point
margins (rows 2 and 3) and the report-only status of agreement and false matches (row 7), with one
condition: any public claim must use the wording that was actually tested and passed. That wording,
with the run's numbers, follows the tables.

**The pass rule (the brief's rule 3) and the verdict**

| # | the brief | CRITERIA-3 | effect |
|---|---|---|---|
| 1 | "beats the best brake rule in child or object (exact McNemar, p < 0.05)" | P1: in class child or class object, foresight fails less often than that class's best brake rule, with an exact **two-sided** McNemar test on the paired scenarios at p < 0.05. A failure is a collision (the hazard, a parked car, the oncoming car, the road edge) or a spin. The best rule is chosen **after the run**, among five rules, separately for child and for object; among tied rules, the one against which foresight's comparison is least favourable to foresight. | Same bar. "Beats" means fewer failures, not lower impact speeds. Choosing the rule after the run, and the two-sided test, favour the rules. A win in one class is enough, and a claim must name the class. |
| 2 | "no worse than the AI alone in any class" | P2: in no class does foresight fail **significantly** more often than the AI alone (exact two-sided McNemar, p < 0.05), **or more than 1 percentage point** more often. | Looser: foresight may fail up to 1 point more often than the AI alone in a class, if the difference is not significant. |
| 3 | "phantom braking no worse than the best brake rule" | P3: at each of two thresholds (-5 and -3 m/s^2, for 20 ms), foresight's phantom-braking rate in class benign is **not significantly higher** than the best brake rule's at that threshold (exact two-sided McNemar, p < 0.05) **and not more than 1 percentage point higher**. The best rule is chosen after the run, per threshold. | Looser by the same margin: up to 1 point more phantom braking than the best rule passes. Stricter in one way: both thresholds must pass. |
| 4 | "Sample sizes large enough to detect a 4-point difference" | Sizes that give the exact McNemar test at p < 0.05 at least 80% power against a true 4-point difference, while the share of paired scenarios that disagree stays below 19.5% (1000 scenarios: child, object, benign), 11.5% (600: kill), 7.5% (400: ooc) or 5.5% (300: slip). Gust (200) has no power figure: foresight is the AI alone there. | An interpretation: "detect" as 80% power, at the disagreement seen in development. The disagreement in the final run is given below the tables. |
| 5 | (not in the rule) | G1: the match rate (the reflex applied at the first tick of a hazard event) is at least 80% pooled over child, object and benign, and at least 60% in each. It comes from the first brief's standing rule ("If the match rate is too low to make the demo honest and convincing, stop") with CRITERIA-2's bar. | Stricter: one more condition of GO. |
| 6 | (not in the rule) | The check: no tick of the simulated loop does more work than the bound at which the C step is timed (51 ticks of history, a hazard of 25 zones). | Stricter: one more condition of GO, a defect check. |
| 7 | (not in the rule) | CRITERIA-2's G2 (agreement with the network: median steering difference at most 0.02 rad, acceleration at most 1.0 m/s^2), the second half of its G4 (no class more than 1 point worse than foresight-brake), G5 (false matches at most 5% and below "answer helped") and G3 (5 points at p < 0.01) are reported against their bars and **do not decide**. | Looser than CRITERIA-2, which stopped on them, and in line with the brief's rule, which does not name them. This was decided after development had shown agreement above G2's bar; CRITERIA-3 says so. |
| 8 | "Write CRITERIA-3 and commit it before any held-out run" | First draft `8252a7e` (30 November 07:40 UTC), freeze `dce0abc` (07:43 UTC), final run from 07:44 UTC. One change between them (how the host timing is reported); no bar changed. | As asked. The user's rule of 29 November for CRITERIA-2 (bars never lowered, every change listed in the freezing commit) was applied to CRITERIA-3 too. |

**The reflex (the brief's "Change")**

| # | the brief | CRITERIA-3 | effect |
|---|---|---|---|
| 9 | "a small fixed-size function (e.g. logistic regression or a tiny MLP) trained on its imagined futures" | 9 inputs, a layer of 64 tanh units whose weights are random and fixed (the same every cycle), and 2 outputs fitted by ridge least squares every 100 ms. | Within the brief's "e.g.": a tiny MLP of which only the output layer is fitted. |
| 10 | "reads the cheap 1 kHz signals and their last ~50 ms of history (range and range rate per zone, wheel speeds, IMU)" | The 9 inputs come from the hazard zones' range and range rate, now and over the last 50 ms; the wheel speed is used only to turn the measured range rate into the hazard's own speed. No IMU input and no input about the vehicle's own motion. | Narrower. With no IMU input the reflex has no answer for slip or gust (see Scope). The vehicle's yaw rate, steering and speed were inputs in development and were removed: the fit learned that steering predicts more steering, and the reflex steered itself off the road. |
| 11 | "and outputs the command" | It outputs a correction that is added to the AI's held command. It always steers, but it brakes harder than the AI only for a hazard **in the path** (the vehicle's half width plus 0.3 m, along the lane), and it never brakes less than the AI. | Narrower. A hazard just outside the corridor gets steering but no extra braking: this is the outside-corridor failure mode below. Without the rule, in development, the reflex braked at -3 m/s^2 or harder for a third of the benign pedestrians. |
| 12 | "It expires like a table entry" | Valid from its publication until the next reflex arrives, at most 1.0 s after its observation. But once the AI is 150 ms late, the reflex is no longer used, even though it has not expired. | Narrower: when the AI stalls, the reflex is dropped after 150 ms, not after 1.0 s. It was fitted along the AI's own drive, not along the controlled stop that then begins. |
| 13 | "With no valid reflex: brake" | A hazard outside the reflex's envelope: full braking if it is in the path and the AI does not track it; otherwise the AI's command. The AI 150 ms late: the controlled stop (-4 m/s^2), and full braking for a hazard in the path. The reflex expired: the controlled stop. No hazard, or before the first reflex of a run: the AI's command. | Narrower: "brake" became full braking for a hazard in the path, or the controlled stop. A hazard outside the envelope that is not in the path, or that the AI tracks, gets no braking from the loop. |
| 14 | "trained on its imagined futures" | Futures imagined on a straight road only: a child stepping out of each gap of the parked row on the right (two depths, three speeds, three directions, from standing or already moving, walking on or stopping), an object appearing in the lane, and variants of what the AI tracks. Each runs to 0.27 s after the observation. | Narrower. Nothing is imagined for a pedestrian from the left, an animal, a runner at a shallow angle (class ooc), a slip or a gust. |

**The baselines, classes and measures (the brief's rules 1, 2, 4 and 5)**

| # | the brief | CRITERIA-3 | effect |
|---|---|---|---|
| 15 | "add a time-to-collision brake rule that also uses range rate" | Two such rules, which also estimate each return's lateral speed in the lane frame: brake-ttc brakes while its trigger holds and 0.3 s after (or until standstill), and brake-ttc-hand brakes until the AI's first command made after the trigger. Also brake-lane (brake-ttc-hand without the lateral speed: the old corridor in the lane frame) and the second design's two rules: five rules in all. | More than asked: five rules, with the best chosen after the run (row 1). |
| 16 | "a pedestrian at the gap who doesn't step out, or steps out and stops" | 40% stand at the gap. 60% step out (from standing, at up to 35 degrees) and stop with their leading edge between 0.1 m behind and 0.5 m beyond the line of the parked cars: at least 0.5 m outside the vehicle's side if it keeps its lane, which is 0.2 m outside the corridor in which the reflex may brake. | An interpretation that favours foresight. Pedestrians who stop closer to the path are not tested, so the phantom-braking numbers hold for this geometry only. |
| 17 | "report phantom braking for every vehicle" | Phantom braking: an applied acceleration demand at or below -5 m/s^2 for at least 20 ms (primary) and at or below -3 m/s^2 for 20 ms (secondary), for all nine vehicles, with the speed lost. | An interpretation of a term the brief does not define. Both thresholds decide P3. |
| 18 | "State the reflex's fixed worst-case evaluation time" | A fixed bound in operations (724 multiply-adds, 64 tanh and loops of fixed length) and a host measurement of a C version of the step in that worst case: 1.98 us per tick (mean, development PC). | Not a worst-case execution-time analysis, and not measured on QNX or on a target. |
| 19 | (not in the brief) | One AI timing only: a cycle every 100 ms, with the command and the reflex taking effect 100 ms after the observation. No secondary timing. | The results hold for this timing only. |

The rest of the brief's v2 request is followed as written: fresh held-out seeds never used before
(3,000,000 and up), one final run with no tuning after it, every vehicle on the same seeds, and the
report with last time's table, phantom braking and the oracle. The re-runs of single scenarios in
[Failure modes](#failure-modes) came after the final run. They reproduce recorded runs to describe
them, and change no number in the verdict.

### Wording for public claims

- **P1, class child** (passed): "In class child, foresight failed in 148 of 1000 scenarios (14.8%); the best of the five brake rules for that class, chosen after the run (brake-ttc-hand), failed in 164 (16.4%); on the same seeds only foresight failed in 21 and only the rule in 37 (exact two-sided McNemar p = 0.048)."
- **P1, class object** (passed): "In class object, foresight failed in 83 of 1000 scenarios (8.3%); the best of the five brake rules for that class, chosen after the run (brake-ttc-hand), failed in 129 (12.9%); on the same seeds only foresight failed in 9 and only the rule in 55 (exact two-sided McNemar p = 3.5e-09)."
- **P2** (passed): "In no class did foresight fail significantly more often than the AI alone (exact two-sided McNemar, p < 0.05), nor more than 1 percentage point more often." Not "no worse than the AI alone". The largest difference, foresight less the AI alone: class ooc, 8.8% against 8.2% (+0.5 points; 3 worse / 1 better, p = 0.62).
- **P3 at -5 m/s^2** (passed): "Foresight braked at or below -5 m/s^2 for 20 ms or more in 2.0% of the benign scenarios, the best of the five brake rules at this threshold (brake-lane) in 2.1%: not significantly more often (exact two-sided McNemar p = 1) and -0.1 points (CRITERIA-3 allows at most +1)." Not "no worse than the best brake rule".
- **P3 at -3 m/s^2** (passed): "Foresight braked at or below -3 m/s^2 for 20 ms or more in 10.7% of the benign scenarios, the best of the five brake rules at this threshold (brake-lane) in 10.3%: not significantly more often (exact two-sided McNemar p = 0.39) and +0.4 points (CRITERIA-3 allows at most +1)." Not "no worse than the best brake rule".
- **G1** (passed): "The reflex was applied at the first tick of 92.8% of the hazard events in child, object and benign pooled (child 95.2%, object 83.6%, benign 100.0%)" (bar: 80% pooled, 60% each).
- **Check** (passed): "No tick of the simulated loop did more work than the timed worst case: at most 51 ticks of history (bound 51) and 25 zones (bound 25), in all 9000 runs of foresight and foresight-brake."
- **G2 agreement** (reported, not deciding; does not meet CRITERIA-2's bar): "While the reflex was applied, its command differed from the network's on live perception by a median 0.023 rad of steering (CRITERIA-2's bar: 0.02) and 0.40 m/s^2 of acceleration (bar: 1.0), over 4461 hazard events."
- **G5 false matches** (reported, not deciding; does not meet CRITERIA-2's bar): "In 6.9% of the scenarios with the reflex applied, full braking on the same hazards would have done better (bar: at most 5%, and below the 5.3% in which the reflex did better than full braking)."
- **G4, second half** (reported, not deciding): foresight failed more than 1 point more often than foresight-brake in ooc, kill.
- **G3** (CRITERIA-2's 5 points at p < 0.01, reported, not deciding): met in no class.

- **Lead claim** (the user's decision of 30 November, after the GO): the object result. "In class object, foresight failed in 8.3% of 1000 scenarios against 12.9% for the best of the five brake rules, chosen after the run (brake-ttc-hand; exact two-sided McNemar p = 3.5e-09); that rule braked at -5 m/s^2 or harder for 72% of the benign pedestrians." The child result is stated with its p = 0.048 and the note that P1 tested two classes, child and object, and passes if either does.
- **Brake-lane** (post hoc, not part of the verdict): any claim about it says so, with its numbers from the post-hoc table above.

### Disagreement and power

| test | class | against | n | pairs that disagreed | share | up to which 4 points has 80% power |
|---|---|---|---|---|---|---|
| P1 | child | best rule (brake-ttc-hand) | 1000 | 58 | 5.8% | 19.5% (within) |
| P1 | object | best rule (brake-ttc-hand) | 1000 | 64 | 6.4% | 19.5% (within) |
| P2 | child | AI alone | 1000 | 52 | 5.2% | 19.5% (within) |
| P2 | object | AI alone | 1000 | 94 | 9.4% | 19.5% (within) |
| P2 | slip | AI alone | 300 | 0 | 0.0% | 5.5% (within) |
| P2 | gust | AI alone | 200 | 0 | 0.0% | none stated |
| P2 | ooc | AI alone | 400 | 4 | 1.0% | 7.5% (within) |
| P2 | kill | AI alone | 600 | 26 | 4.3% | 11.5% (within) |
| P2 | benign | AI alone | 1000 | 0 | 0.0% | 19.5% (within) |
| P3 | benign -5 m/s^2 | best rule (brake-lane) | 1000 | 5 | 0.5% | 19.5% (within) |
| P3 | benign -3 m/s^2 | best rule (brake-lane) | 1000 | 12 | 1.2% | 19.5% (within) |

## What the run shows

**The gain is time.** The reflex steers within the first ticks of a hazard event; the AI alone
and the brake rules steer only when the AI's next command arrives. From the hazard's first sensor
return to the first change of steering (more than 0.02 rad), the median was 4 ms for foresight
with the object, against 379 ms for the AI alone and 228 to 265 ms for the brake rules; with the
child, 60 ms against 337 ms and 362 to 483 ms. With the object, foresight came close to the
oracle, the network every millisecond on live perception with no delay (8.3% against 7.6%; 21
worse, 14 better, p = 0.31). With the child it closes 3.2 of the 5.3 points between the AI alone
(18.0%) and the oracle (12.7%), and the oracle still fails less often than foresight (35 worse,
14 better, p = 0.0038).

**Not a tie from rarely acting.** Of the scenarios with the reflex applied, its command differed
from both the AI alone's and the best brake rule's at the same tick in 940 of 941 (child) and in
all 1000 (object); at the reflex's first tick it differed from both in 668 and 894 of them.

**Every brake rule failed more often.** Foresight failed less often than each of the five rules,
with the child and with the object, at p < 0.05 against each (the table "Every class" below;
reported, not deciding). The rule that failed least often, brake-ttc-hand, braked at -5 m/s^2 or
harder for 72% of the benign pedestrians (brake-ttc too; the second design's two rules for 41%).
Brake-lane braked about as rarely as foresight (2.1% and 10.3%, against 2.0% and 10.7%) and
failed more often than foresight with the child (16.6%; 15 worse, 33 better, p = 0.013) and the
object (13.7%; 6 worse, 60 better, p = 2.7e-12): the post-hoc comparison above.

**Against full braking on every hazard** (CRITERIA-2's G4 and G5, reported but not deciding).
Foresight-brake, which brakes fully wherever foresight's hazard detection fires, failed exactly
as often as foresight with the child (14.8%; 53 worse, 53 better) and less often in ooc (6.0%
against 8.8%; 14 worse, 3 better, p = 0.013) and kill (7.2% against 9.5%; 21 worse, 7 better, p =
0.013). It is not a usable vehicle: it failed in 16.4% with the object, twice as often as
foresight, and braked at -5 m/s^2 or harder for 53% of the benign pedestrians. Pooled over the
classes, full braking on the same hazards did better than the reflex in 6.9% of the scenarios
with an applied reflex (221 of 3219: no failure where foresight failed, or an impact at least 1
m/s slower), and the reflex did better in 5.3% (171); 104 of the 221 are children.

**Agreement** (G2, reported but not deciding) misses its bar on steering: a median difference of
0.023 rad from the network on live perception, against 0.02 (acceleration 0.4 m/s^2, against
1.0). CRITERIA-3 gave the likely reason before the run: the network on live perception sees a
hazard only once the tracker reports it, and then with the young track's velocity error, while
the reflex is fitted to what the network would do if it saw at once.

**Kill and ooc.** When the AI process died mid-drive, foresight failed less often than the AI
alone (9.5% against 11.8%; 6 worse, 20 better, p = 0.0094) and as often as the best rule there
(brake-ttc, 17 worse, 17 better); the reflex is not used once the AI is 150 ms late. In the class
it never imagined (a pedestrian from the left, an animal, a runner at a shallow angle), the
reflex was applied at the first tick of 99.3% of the events, and foresight failed in 8.8% against
8.2% for the AI alone (3 worse, 1 better, p = 0.62): the three scenarios in which foresight
failed and the AI alone did not are all runners at a shallow angle (seeds 3040091, 3040206,
3040368). That is the closest any class came to P2's margin.

## Failure modes

Every failure of foresight in the final run, sorted by what happened, with the lowest seed of
each mode as its example. The rules (`MODES` and `mode()` in
[results3_extra.py](results3_extra.py)) were written on the development run and committed in
`4112846` (30 November, 09:32 UTC), before the final run had finished and before any of its
results were read. Each failure gets the first mode that applies, and "the hazard event" means
foresight's first one. The three columns before the example seed count, among each mode's
failures, those in which the AI alone also failed, those in which the oracle also failed, and
those in which foresight-brake (full braking on every hazard) did better. Each example, every
outside-corridor failure, and every phantom braking of foresight's own was then re-run alone
(`results3_extra.py trace`, kept as
[results/v2-final-traces.jsonl](results/v2-final-traces.jsonl)), and every re-run ended exactly
as the final run had recorded it.

| mode | what happened | child | object | slip | gust | ooc | kill | benign | total | AI alone also failed | oracle also failed | foresight-brake did better | example seed |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| no-reflex | slip or gust: foresight has no reflex there and is the AI alone; the failure is the AI's own |  |  | 22 | 3 |  |  |  | 25 | 25 | 22 | 0 | slip 3020003 |
| unseen | no hazard event before the failure: the range zones never showed the hazard to the loop in time, and the reflex never acted on it | 6 |  |  |  | 3 | 6 |  | 15 | 13 | 6 | 0 | child 3000013 |
| other-obstacle | it hit something other than the hazard (a parked car, the oncoming car), left the road or spun | 11 | 2 |  |  |  | 2 |  | 15 | 12 | 6 | 13 | child 3000055 |
| ai-dead | the hazard was first seen while the AI was silent (class kill): the controlled stop, with full braking only for a hazard in the path |  |  |  |  |  | 37 |  | 37 | 34 | 15 | 23 | kill 3050018 |
| outside-corridor | first seen outside the corridor: the reflex steered, but braked no harder than the AI until the hazard was in the corridor | 130 | 1 |  |  | 32 | 12 |  | 175 | 163 | 133 | 128 | child 3000005 |
| in-path-weaker | in the path from the start, so the reflex could brake; full braking on the same hazard (foresight-brake) did better | 1 | 61 |  |  |  |  |  | 62 | 49 | 44 | 62 | child 3000781 |
| in-path-late | in the path from the start, so the reflex could brake; full braking on the same hazard did no better |  | 19 |  |  |  |  |  | 19 | 19 | 19 | 0 | object 3010014 |
| **all** | | 148 | 83 | 22 | 3 | 35 | 57 | 0 | 348 | | | | |

### Examples

- **no-reflex**: slip seed 3020003: a curve of 85 m radius taken at 73% of the road's grip, with a patch of lower friction, at 85 km/h. Foresight's loop never acted: its command was the AI's at every tick (no range hazard, and no IMU answer). Foresight left the road; on the same seed the AI alone left the road, the best brake rule (brake-ttc) left the road, and the oracle left the road.
- **unseen**: child seed 3000013: a child starting 0.9 m behind the line of the parked cars and stepping out at up to 2.6 m/s, 28 degrees away from the vehicle, then walking on, at 42 km/h. The loop registered no hazard event for the child before the failure, so the reflex never acted on it. The child entered the corridor beside the vehicle (0.3 m behind the front bumper), where the loop did not see it. The AI's own command first braked (-9.7 m/s^2) at 3.74 s, with the child 1.1 m ahead of the bumper. Foresight hit the child at 10.4 m/s; on the same seed the AI alone hit the child at 10.4 m/s, the best brake rule (brake-ttc-hand) hit the child at 10.4 m/s, foresight-brake hit the child at 10.4 m/s, and the oracle hit the child at 9.6 m/s.
- **other-obstacle**: child seed 3000055: a child starting 0.7 m behind the line of the parked cars and stepping out at up to 1.9 m/s, 18 degrees toward the vehicle, then walking on, at 48 km/h. The loop first saw the child at 1.916 s, 18.7 m ahead of the bumper and 1.08 m outside the corridor; the reflex was applied. The reflex was applied for 1207 ms; for 242 ms of them it asked for braking (up to -3.6 m/s^2) that the in-path rule withheld; it braked harder than the AI for 267 ms, from 8.9 m ahead of the bumper, -5.0 m/s^2 on average, and added up to 0.09 rad of steering. The vehicle moved up to 1.3 m left of its lane's centre. The child entered the corridor 7.9 m ahead of the bumper, while the loop still saw it. The AI's own command first braked (-2.6 m/s^2) at 2.10 s, with the child 16.1 m ahead of the bumper. Foresight hit the oncoming car at 18.3 m/s (closing speed); on the same seed the AI alone hit the child at 7.8 m/s, the best brake rule (brake-ttc-hand) hit the child at 7.7 m/s, foresight-brake did not fail, and the oracle hit the child at 7.2 m/s.
- **ai-dead**: kill seed 3050018: a child starting 0.5 m behind the line of the parked cars and stepping out at up to 1.4 m/s, 1 degree toward the vehicle, then walking on, at 40 km/h. The AI was silent from 1.04 s to 2.46 s. The loop first saw the child at 1.702 s, 9.1 m ahead of the bumper and 1.20 m outside the corridor; the loop kept the controlled stop (the AI silent). Once the AI was back, the reflex was applied for 153 ms; it braked harder than the AI for 97 ms, from 2.1 m ahead of the bumper, -7.3 m/s^2 on average, and added up to 0.02 rad of steering. The child entered the corridor 2.3 m ahead of the bumper, when the loop no longer saw it. The AI's own command first braked (-6.2 m/s^2) at 2.63 s, with the child 2.1 m ahead of the bumper. Foresight hit the child at 3.0 m/s; on the same seed the AI alone hit the child at 4.5 m/s, the best brake rule (brake-ttc) hit the child at 3.3 m/s, foresight-brake did not fail, and the oracle did not fail.
- **outside-corridor**: child seed 3000005: a child starting 0.3 m behind the line of the parked cars and stepping out at up to 3.1 m/s, 26 degrees away from the vehicle, then walking on, at 48 km/h. The loop first saw the child at 3.833 s, 15.8 m ahead of the bumper and 0.90 m outside the corridor; the reflex was applied. The reflex was applied for 965 ms; for 156 ms of them it asked for braking (up to -4.5 m/s^2) that the in-path rule withheld; it never braked harder than the AI, and added up to 0.23 rad of steering. The child entered the corridor beside the vehicle (3.0 m behind the front bumper), when the loop no longer saw it. The AI's own command first braked (-1.8 m/s^2) at 4.64 s, with the child 5.9 m ahead of the bumper. Foresight hit the child at 10.0 m/s; on the same seed the AI alone hit the child at 6.3 m/s, the best brake rule (brake-ttc-hand) hit the child at 6.2 m/s, foresight-brake did not fail, and the oracle hit the child at 10.2 m/s.
- **in-path-weaker**: child seed 3000781: a child starting 0.5 m behind the line of the parked cars and stepping out at up to 1.3 m/s, 6 degrees toward the vehicle, then stopping, at 49 km/h. The loop first saw the child at 3.716 s, 26.4 m ahead of the bumper and 0.20 m outside the corridor; the reflex was applied. The reflex was applied for 2246 ms; for 133 ms of them it asked for braking (up to -3.5 m/s^2) that the in-path rule withheld; it braked harder than the AI for 1284 ms, from 26.4 m ahead of the bumper, -2.1 m/s^2 on average, and added up to 0.06 rad of steering. The child entered the corridor 24.5 m ahead of the bumper, while the loop still saw it. The AI's own command first braked (-1.2 m/s^2) at 4.21 s, with the child 19.8 m ahead of the bumper. Foresight hit the child at 8.3 m/s; on the same seed the AI alone hit the child at 9.3 m/s, the best brake rule (brake-ttc-hand) hit the child at 7.7 m/s, foresight-brake did not fail, and the oracle hit the child at 8.6 m/s.
- **in-path-late**: object seed 3010014: an object appearing in the lane, at 54 km/h. The loop first saw the object at 4.322 s, 11.8 m ahead of the bumper and inside the corridor; the reflex was applied. The reflex was applied for 775 ms; it braked harder than the AI for 425 ms, from 11.8 m ahead of the bumper, -4.0 m/s^2 on average, and added up to 0.10 rad of steering. The AI's own command first braked (-4.9 m/s^2) at 4.52 s, with the object 8.9 m ahead of the bumper. Foresight hit the object at 12.1 m/s; on the same seed the AI alone hit the object at 12.5 m/s, the best brake rule (brake-ttc-hand) hit the object at 11.4 m/s, foresight-brake hit the object at 11.4 m/s, and the oracle hit the object at 12.2 m/s.
- **phantom braking at -5 m/s^2, foresight's own**: benign seed 3060129: a pedestrian stepping out at 2.3 m/s and stopping 0.46 m beyond the line of the parked cars, at 45 km/h. The loop first saw the pedestrian 13.3 m ahead of the bumper, 0.88 m outside the corridor; the reflex was applied for 511 ms and braked harder than the AI for 0 ms. The longest braking at or below -5 m/s^2 lasted 100 ms from 2.23 s: the AI's own command (the loop added no braking); the AI's command reached -5.0 m/s^2 then. The AI alone on the same seed: no braking at or below -5 m/s^2 for 20 ms.
- **phantom braking at -3 m/s^2, foresight's own**: benign seed 3060216: a pedestrian stepping out at 0.8 m/s and stopping 0.25 m beyond the line of the parked cars, at 37 km/h. The loop first saw the pedestrian 15.5 m ahead of the bumper, 0.60 m outside the corridor; the reflex was applied for 941 ms and braked harder than the AI for 0 ms. The longest braking at or below -3 m/s^2 lasted 100 ms from 4.36 s: the AI's own command (the loop added no braking); the AI's command reached -4.7 m/s^2 then. The AI alone on the same seed: no braking at or below -3 m/s^2 for 20 ms.

**A child just outside the corridor** (like development seed 2000201) **happened in the held-out
run, and it is foresight's main failure mode**: 130 of its 148 child failures, with seed 3000005
as the example above. The loop first saw these children 0.31 to 1.41 m outside the corridor
(median 0.91 m; within 0.5 m in 9, within 1.0 m in 96; the closest is seed 3000080). The reflex
steered, and in 125 of the 130 it asked at some tick for braking that the in-path rule withheld
while the child was outside the corridor. The child then entered the corridor while the loop
still saw it in 75, after the loop had lost sight of it (close to or beside the vehicle) in 47,
and never in 8: those 8 walked into the side of the vehicle as it steered past (seeds 3000030,
3000162, 3000371, 3000555, 3000584, 3000698, 3000778 and 3000836). These are hard scenarios for
every vehicle: the AI alone failed in 122 of the 130, the best brake rule (brake-ttc-hand) in 113
and the oracle in 102. Full braking on the same hazard (foresight-brake) did better in 94 of them
and did not fail at all in 44. Of the 21 child scenarios in which foresight failed and
brake-ttc-hand did not, 17 are of this mode and 4 hit something else. The in-path rule is the
trade CRITERIA-3 made against phantom braking (row 11 of the differences above): without it, in
development, the reflex braked at -3 m/s^2 or harder for a third of the benign pedestrians.

The same mode covers 32 failures in ooc (first seen 0.78 to 5.00 m outside the corridor: the
pedestrian from the left, the animal and the runner, none of which the AI imagined) and 12 in
kill (0.57 to 1.16 m), with the AI alone failing too in 29 and 12 of them.

**Steering into something else** (other-obstacle): in 11 child scenarios foresight hit the
oncoming car (4) or a parked car (4), or left the road (3). In the example, seed 3000055, with
the reflex applied for 1.2 s, the vehicle moved up to 1.3 m left of its lane's centre and hit the
oncoming car at a closing speed of 18.3 m/s, where the AI alone hit the child at 7.8 m/s. In 8 of
these 11, full braking on the same hazard did not fail.

**How the modes are read.** A mode comes from what the loop saw: its in-path test uses the
centres of the hazard's zones, in the lane frame. The distances in the examples and in the
statistics above are true ones (the hazard's edge from the vehicle's corridor at that moment).
The two can differ by a few tenths of a metre: for the loop the child of seed 3000781 was in the
path from the start, while its true edge was 0.20 m outside the corridor; the one object of the
outside-corridor mode (seed 3010170, first seen 35 m ahead) was 0.34 m inside it, while the loop
placed it outside.

## The reflex's fixed worst-case evaluation time

The 1 kHz step has a fixed bound in operations: thresholds for 60 zones (4 table reads, 3 minimum
operations and the index shift each), the deviation and motion counters (60 each), the hazard (60
zones and up to 12 either side of the nearest), its snapshot (25 zones), the 50 ms history
(51 ticks), the envelope (5 inputs, 2 comparisons each), standardising and clipping 9 inputs, and
the reflex: 9 x 64 + 2 x 74 = 724 multiply-adds and 64 tanh. Every loop has a fixed bound, so the
worst case is every bound reached at once; the other paths (no hazard, outside the envelope, the
AI late) stop before the reflex.

[`wcet/reflex_tick.c`](wcet/reflex_tick.c) runs that worst case (all 60 zones hazard zones, a
hazard of 25 zones, a full 51-tick history, the reflex evaluated; it prints the hazard width and
history length its timed tick reached). On the development PC (Intel Core i7-13700H, Ubuntu 24.04
under WSL 2, gcc 13.3 -O2, idle), 30 November:

| measure | time per worst-case tick |
|---|---|
| mean over 2 million ticks (best of 5 runs) | 1.98 us |
| each of a million ticks timed alone: median | 1.96 us |
| 99.9th percentile | 10.4 us |
| slowest | 2.12 ms |

The mean and the median are the step; the slow tail is the host operating system interrupting
the process (its slowest tick on this host says
nothing about the step). This is a host measurement: not a QNX measurement, not a target
measurement and not a comparison of operating systems. In the Python simulation, the check of
CRITERIA-3 compared every tick of every foresight run with that bound (below).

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

Every false-match scenario (221), by seed. The frozen report's markdown lists the first 80 with
their details; all of them, with details, are in [results/v2-final.json](results/v2-final.json)
(`classes`, then the class, `false_match`, `listing`).

- child (104): 3000005, 3000008, 3000009, 3000012, 3000030, 3000033, 3000045, 3000052, 3000055, 3000056, 3000058, 3000064, 3000077, 3000091, 3000108, 3000115, 3000144, 3000145, 3000162, 3000172, 3000183, 3000186, 3000198, 3000205, 3000215, 3000250, 3000254, 3000255, 3000267, 3000293, 3000301, 3000302, 3000312, 3000320, 3000321, 3000326, 3000360, 3000363, 3000371, 3000386, 3000390, 3000391, 3000411, 3000418, 3000431, 3000432, 3000435, 3000483, 3000506, 3000511, 3000517, 3000520, 3000538, 3000539, 3000555, 3000568, 3000579, 3000583, 3000584, 3000588, 3000624, 3000643, 3000646, 3000652, 3000653, 3000661, 3000666, 3000668, 3000685, 3000689, 3000693, 3000694, 3000696, 3000697, 3000698, 3000726, 3000729, 3000733, 3000748, 3000749, 3000750, 3000767, 3000774, 3000778, 3000780, 3000781, 3000787, 3000803, 3000804, 3000821, 3000828, 3000833, 3000863, 3000866, 3000879, 3000890, 3000897, 3000898, 3000902, 3000906, 3000921, 3000922, 3000960, 3000964
- object (64): 3010007, 3010028, 3010085, 3010101, 3010102, 3010129, 3010152, 3010154, 3010160, 3010170, 3010172, 3010176, 3010186, 3010193, 3010195, 3010205, 3010243, 3010250, 3010252, 3010261, 3010278, 3010304, 3010318, 3010322, 3010323, 3010338, 3010344, 3010349, 3010363, 3010364, 3010375, 3010395, 3010405, 3010416, 3010422, 3010423, 3010439, 3010442, 3010446, 3010500, 3010540, 3010567, 3010597, 3010643, 3010656, 3010671, 3010756, 3010761, 3010770, 3010774, 3010780, 3010803, 3010821, 3010826, 3010855, 3010865, 3010894, 3010909, 3010920, 3010927, 3010968, 3010981, 3010983, 3010984
- ooc (25): 3040004, 3040017, 3040036, 3040050, 3040067, 3040076, 3040091, 3040095, 3040098, 3040106, 3040115, 3040121, 3040150, 3040165, 3040196, 3040206, 3040244, 3040304, 3040321, 3040331, 3040361, 3040368, 3040377, 3040393, 3040398
- kill (28): 3050018, 3050044, 3050055, 3050078, 3050079, 3050084, 3050117, 3050122, 3050222, 3050229, 3050231, 3050238, 3050245, 3050293, 3050294, 3050306, 3050326, 3050327, 3050371, 3050386, 3050399, 3050426, 3050436, 3050489, 3050491, 3050539, 3050556, 3050595

The rest of the report (reaction times, stopping distances, impact speeds, and every listed
scenario) is in [results/v2-final.md](results/v2-final.md).

## What this experiment cannot show

It runs on the host in Python, not on QNX: its times are simulated times, and nothing in it is a
measurement of QNX. The same author wrote the reality generator and the imagination, which
biases every result in foresight's favour however carefully the two were kept apart; the ooc
class shows what happens when reality leaves the imagined. The range sensor is idealised (one
return per zone, no clutter, no rain), so false triggers and phantom braking here are lower
bounds. The brake rules are simple rules, not production emergency-brake systems. The network is
small and trained by imitation; a better driver would change the numbers of every vehicle. The
reflex brakes only for a hazard inside the brake rules' corridor (0.3 m beyond the vehicle's
side, from the second design), and the benign class's pedestrians stop at least 0.5 m outside
the vehicle's side: the same author wrote both, so the phantom-braking numbers hold for this
geometry and say little about pedestrians who stop closer to the path.
