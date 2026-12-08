# Foresight

*The AI is slow, but the vehicle does not have to wait for it.*

**Demo video:** <https://youtu.be/j7EwiZ2ukSw>

![Scene 4 in the viewer, replayed from a recording made on QNX in step mode: after the AIs are killed and restarted, a child steps out; Foresight's reflex steers 6 ms of simulated time after it sees her and the car passes 0.4 m clear, while the other three cars react after 197 ms and hit her at 31 km/h](viewer/screenshots/qnx-20261202-4c08041-scene4-last.png)

*Scene 4, replayed from the recording made on QNX in step mode: after the AIs are killed and restarted, a
child steps out. Foresight's reflex steers 6 ms (of simulated time) after it sees her, and the car passes
0.4 m clear; the other three cars (the AI alone, and the AI with each of two brake rules) react after
197 ms and hit her at 31 km/h. In the host simulation's held-out test, 10 of 359 kill runs with a child
end like this. Measured on QNX 8.0 under QEMU, on a Windows laptop under WSL 2. Not representative of
hardware.*

- **What it is.** A driving AI that decides every 100 ms prepares for what it cannot wait for: each cycle
  it imagines the next quarter of a second and fits a small reflex, which a loop applies to fast sensor
  signals every millisecond of simulated time until the AI decides again.
- **Step mode,** in which every run here on QNX is made: the simulator advances one simulated millisecond
  at a time and waits for each loop, and each AI with work in that millisecond, to finish it, so each run
  is reproducible bit for bit.
- **On QNX 8.0** (in QEMU, built with the SDP's `qcc -Vgcc_ntox86_64`): the simulator, the AIs and loops
  of four vehicles, a fault injector, a recorder and slm run as separate processes.
- **What was shown.** On 4,500 scenarios it had never seen (a host simulation, criteria fixed in advance)
  it failed in 8.3% of its 1,000 runs with an object in the lane, against 12.9% for the best of five brake
  rules (chosen after the run; p = 3.5e-09), and in 14.8% of 1,000 with a child, against 16.4% (p = 0.048,
  not adjusted for testing two classes). On QNX, all 1,204 runs of the equivalence set (301 scenarios, four
  vehicles each) compute the same bits as the host build.
- **How to see it, without QNX.** `make view-replay` replays the five scenes recorded on QNX in a browser
  (it needs only Python 3). The Python experiment and the C build's runs and tests on the host need no QNX
  either: an x86_64 Linux PC with what "Quick start" below lists.
- **Begun** on 29 November 2026.

Results obtained on QNX (this recording and the 1,204 equivalence runs): Measured on QNX 8.0 under QEMU, on
a Windows laptop under WSL 2. Not representative of hardware.

```mermaid
flowchart LR
    sim["fs_sim<br/>the simulator: four worlds,<br/>one per vehicle"]
    ai["fs_ai (x4)<br/>the AI: a cycle every 100 ms;<br/>foresight's fits a reflex"]
    loop["fs_loop (x4)<br/>the 1 kHz loop"]
    slm["fs_slm<br/>the image's slm, run with<br/>our configuration"]
    fault["fs_fault<br/>kills the AIs at the<br/>scenario's kill time"]
    sim -- "frame of tick k<br/>(shared memory)" --> loop
    sim -- "observation<br/>(shared memory)" --> ai
    ai -- "command, and the reflex in one of<br/>three slots with a header (shared memory)" --> loop
    loop -- "command of tick k<br/>(shared memory)" --> sim
    sim -. "pulse: tick k" .-> loop
    sim -. "pulse: the AI's tick" .-> ai
    loop -. "pulse: done" .-> sim
    slm -. "configuration: each AI,<br/>repair restart" .-> ai
    fault -. "SIGKILL" .-> ai
```

## What the design does

- Every 100 ms a driving AI (a small neural network) imagines what may show up in the next quarter of a
  second in the scene ahead (a child stepping out between parked cars, an object appearing in the lane),
  runs itself on each imagined future (to 0.27 s after its observation), and fits a small reflex of fixed
  size to its own answers.
- A loop at 1 kHz evaluates that reflex on cheap fast signals (range and range rate per zone, wheel speed)
  and adds its output to the AI's command in the same tick; for a hazard in the path that lies outside the
  reflex's envelope and that the AI does not track, it brakes fully. A reflex is valid until 1.0 s after
  the AI's observation.
- When the AI dies or stalls: 150 ms after the AI's last command, the loop starts a controlled stop and
  stops using the reflex; until the last reflex expires, its street thresholds still detect hazards, and a
  hazard in the path gets full braking. Our configuration of slm gives each AI the repair setting
  `restart` (`tests/target/fs_slm.sh`).
- "The AI is slow" is configured: the network itself is small, and its 100 ms latency (a cycle every
  100 ms, with its command and reflex taking effect 100 ms after its observation) stands for a large model,
  while the imagination's work per cycle is real.

The target is QNX 8.0 on x86_64 in QEMU, with the whole loop (simulator, AI, 1 kHz loop) on the target.
Category: Automotive and Mobility.

## Results

The feasibility experiment of v2 (the reflex) ended in a GO on 30 November 2026, and the QNX build followed.

- The earlier design, a table of prepared responses (the second design of feasibility/), did not beat a simple
  emergency-brake rule in any scenario class where braking alone fails; see
  [feasibility/RESULTS.md](feasibility/RESULTS.md) (29 November).
- Its successor, v2, replaces the table with a reflex: every 100 ms the AI fits a small
  function of fixed size to its imagined futures, and the 1 kHz loop evaluates it on the fast
  signals. In a host simulation on fresh held-out seeds it met the go criteria fixed before its
  run ([feasibility/CRITERIA-3.md](feasibility/CRITERIA-3.md)). With an object in the lane it
  failed in 8.3% of 1000 scenarios, against 12.9% for the best of five brake rules (chosen after
  the run; exact two-sided McNemar p = 3.5e-09), a rule that braked at -5 m/s^2 or harder for
  72% of the pedestrians who stayed out of the path. With a child stepping out: 14.8% against
  16.4% (p = 0.048; the pass rule tested two classes, child and object, and this p is not
  adjusted for that). In no class did it fail significantly more often than the AI alone, nor
  more than 1 percentage point more often. Its phantom braking for a pedestrian
  who stays out of the path was not significantly more frequent than the best brake rule's, and
  at most 1 point higher. It covers the child and the object only (no slip or gust reflex), and
  it misses four bars of the second design's criteria that were reported but did not decide (G2,
  G3, the second half of G4 and G5; RESULTS-3's opening counts three, and its verdict list gives G3
  apart); see
  [feasibility/RESULTS-3.md](feasibility/RESULTS-3.md) (30 November).
- What the missed bars mean, both ways: full braking on every hazard the same loop detects
  (foresight-brake) failed as often as foresight with the child (148 of 1000 each) and less often in the
  out-of-catalogue (ooc) and kill classes (6.0% against 8.8%, 7.2% against 9.5%), but twice as often with the
  object (16.4% against 8.3%), and it braked at -5 m/s^2 or harder for 53% of the pedestrians who stayed
  out of the path. In class kill, the class built for the AI's death, foresight (57 of 600) failed as
  often as the plain rule brake-ttc (57) and two runs less often than brake-ttc-hand (59).

What is built (2 December 2026):
- the port to C of the reference's random generator, maths, vehicle model, world and sensors, network,
  the AI's timing and two of its five brake rules (brake-lane and brake-ttc-hand), and of foresight's AI
  (its predicted drive, the street's thresholds, the imagined futures and the reflex's fit) and of its
  1 kHz loop, each tested against data recorded from the Python reference;
- the simulator, the 1 kHz loops and the AIs of all four vehicles (the AI alone, brake-lane,
  brake-ttc-hand and foresight) as QNX processes, run in lockstep (step mode), with the reflex handed
  from foresight's AI to its loop through shared memory, and the image's slm, which this project's scripts
  start under a name of their own, `fs_slm`, with a configuration that gives each AI the repair setting
  `restart` (see "On QNX");
- every one of this project's own programs (fs_sim, the loops, the AIs, fs_fault, fs_rec) gives up root
  when it starts and asks to keep only the abilities it uses (`fs_slm`, which the scripts start as root,
  does not), under a security policy written for this project ([image/fs.secpol](image/fs.secpol)); the
  image starts procnto with the option `-P 21` (`scripts/image.sh`), and of our programs only `fs_sim` (for
  55, real-time mode) and the loops (for 60) keep the PRIORITY ability, while the AIs run at 20;
- a viewer ([viewer/](viewer/), designed in [viewer/DESIGN.md](viewer/DESIGN.md)) that replays five
  scenes recorded on QNX in step mode
  ([reports/scenes/qnx-20261202-4c08041.jsonl.gz](reports/scenes/qnx-20261202-4c08041.jsonl.gz)): the 20
  runs are bit for bit the host build's, and each scene's stream is the host build's byte for byte, apart
  from the texts that say where it was recorded; on it the stream test
  ([reports/scenes/scene-test-20261202-4c08041-qnx.txt](reports/scenes/scene-test-20261202-4c08041-qnx.txt))
  and the headless viewer test
  ([reports/scenes/viewer-test-20261202-4c08041.txt](reports/scenes/viewer-test-20261202-4c08041.txt)) pass,
  and [viewer/screenshots/](viewer/screenshots/) holds frames of it;
- planted defects, each with a test aimed at it ([tests/mutations/](tests/mutations/)); the 36 whose tests
  run on the host are each caught by it (below).

Every run of the vehicles on QNX here is in step mode. Step mode makes every run reproducible: on all 1,204
runs the QNX build matches the host build bit for bit and the Python reference in outcome. We publish no
emulator timings. Every result here obtained on QNX (E3, E4, S5 and S6, and the recording) is labelled:
Measured on QNX 8.0 under QEMU, on a Windows laptop under WSL 2. Not representative of hardware.

Two runs have the same outcome when they end the same way (no failure, or the same kind of
failure: the hazard (the child, a pedestrian, an animal or the object), a parked car, the oncoming car, the
road edge, a spin), in the same tick (or
both at the scenario's end), with impact speeds within 0.01 m/s for a collision, and, for a
pedestrian who stays out of the path, the same phantom-braking verdicts at -5 and -3 m/s^2. All four
vehicles give the reference's outcome in this sense in all 1,204 runs of the equivalence set's 301
scenarios: with the C closed loop on the host (E2,
[reports/e2-20261202-4c08041.txt](reports/e2-20261202-4c08041.txt)), and on QNX under QEMU in step mode,
the class in which the AI is killed included (E3,
[reports/e3-20261202-4c08041.txt](reports/e3-20261202-4c08041.txt)), where all 1,204 runs also compute
the same bits as the host build (E4). The per-run lines of both, with each run's outcome and digest, are
[reports/e2-lines-20261202-4c08041.txt](reports/e2-lines-20261202-4c08041.txt) and
[reports/e3-lines-20261202-4c08041.txt](reports/e3-lines-20261202-4c08041.txt) (made on QNX under QEMU: these
lines have no header of their own, and E3's labelled transcript gives their SHA-256). One of these scenarios, kill 3050010, counts as the same outcome
although the build's commands differ from the reference's after the kill: one of the AI's cycles falls
in the kill's tick but before the kill time; the reference's code still runs it and releases its output
while the AI is dead; the build's AI, once killed, publishes nothing until it is restarted (S6
checks it), and so the vehicles' braking after the kill differs from
the reference's. Its outcome is the same for all four vehicles, and the build's behaviour was kept. On
all 4,500 held-out scenarios of RESULTS-3, foresight in the C build on the host gives the reference's outcome
in 4,498 ([reports/heldout-20261202-a2211c0.txt](reports/heldout-20261202-a2211c0.txt)); the two that
differ, kill 3050186 and 3050326, are this same kill-tick case, and the frozen reference run with the
build's kill timing gives the C build's outcome in both ([tools/killtick_diag.py](tools/killtick_diag.py),
[reports/killtick-diag-20261202-ae7b11e.txt](reports/killtick-diag-20261202-ae7b11e.txt)). The reference
prepares the part of each reflex that the loop needs after a death (its predicted drive and street
thresholds past 0.4 s) only in scenarios with a kill, and so does the build; preparing it in every scenario
changes no outcome on those 4,500 scenarios (C build on the host, the same transcript). On
QNX the reflex's handover between foresight's processes (S5) and the AI's death and restart (S6) pass
their tests ([reports/target-tests-20261202-s5s6-4c08041.txt](reports/target-tests-20261202-s5s6-4c08041.txt)),
and each of the 36 planted defects whose tests run on the host is caught by the test aimed at it
([reports/mutation-tests-20261202-host-4c08041.txt](reports/mutation-tests-20261202-host-4c08041.txt)).
The host tests: [reports/host-tests-20261202-4c08041.txt](reports/host-tests-20261202-4c08041.txt). The
rates are those of RESULTS-3 (the Python reference on the host): the QNX build is shown to be the same
design, not re-measured.

The loop has two checks beyond the reference, hardening that never fires in the 1,204 runs: E2's
per-run lines, each run's digest of every tick's command included, are the same as those of the build
without them. It rejects a command from the AI that is not usable (a number in it not finite, the
command outside the network's range, or an observation time outside [0, now]), which then counts as no
command; and foresight's loop counts its AI late before its first command too, 150 ms after the AI's
first cycle, where the reference never does. Each has a test, with a planted NaN for the first, and a
planted defect.

- [feasibility/](feasibility/): a host experiment in Python and NumPy that trains the network,
  generates the imagined situations and measures how often realistic scenarios match one of
  them, and whether the vehicle beats a simple emergency-brake rule where braking alone fails.
  Each design's criteria were fixed before its final run: [CRITERIA-3.md](feasibility/CRITERIA-3.md)
  for v2 (the reflex), [CRITERIA-2.md](feasibility/CRITERIA-2.md) for the table (the second design),
  and [CRITERIA.md](feasibility/CRITERIA.md) for the first design, which was never run to a result.
  Results: [RESULTS-3.md](feasibility/RESULTS-3.md) (v2) and [RESULTS.md](feasibility/RESULTS.md)
  (the table). Their runs used NumPy 2.5.5 and Python 3.14.4; to remake RESULTS-3's run, pin those
  versions (the documents' `pip install numpy` takes the newest NumPy). RESULTS.md's runs cannot be
  remade from this repository (see "About this repository").
- [notes/prior-art.md](notes/prior-art.md): related work. The parts of Foresight are not new;
  the claim is the combination and its implementation on QNX.

No result in this repository is a statement about QNX's own software, and none compares
operating systems. The results are of this project's own software; those obtained on QEMU say so,
and they do not stand for hardware.

## Limitations

- Foresight's main failure mode is a child first seen just outside the corridor in which the reflex
  may brake: the reflex steers, but brakes no harder than the AI until the child is in the corridor.
  It is 130 of foresight's 148 child failures in RESULTS-3's run
  ([feasibility/RESULTS-3.md](feasibility/RESULTS-3.md)), and it is a stated limitation, not fixed.
  Scene 5 of the viewer shows one.
- The in-path rule takes the road as straight: every hazard scenario of the experiment has a straight
  road.
- The four AIs and `fs_fault` run as one user, 983: our configuration does not keep them from writing
  one another's objects or signalling one another, which is accepted for the demo. The policy also lets
  each loop connect to the other loops' channels, and a loop does not check who sent a pulse.
- Real-time mode (`fs_sim -R`) is in the code; it is experimental, and its results are not published.

## Quick start: the first ten minutes

On an x86_64 Linux host whose processor has FMA (the port of NumPy's tanh is compiled for it), with GCC,
make and Python 3 (the host steps need no QNX, and no NumPy). Each step says what it prints when it passes;
the times are those of a laptop with 20 hardware threads.

1. Download the reference data, the release asset
   [foresight-build-data.tar.xz](../../releases/download/build-data/foresight-build-data.tar.xz)
   (105,244,168 bytes, SHA-256 `f596fcaf7e35827e03cd47cbf16e9c5afac26a586f65c37bebcc584dda340aeb`, as in
   `tests/data/build-data-archive.sha256`), into `build/` in the repository (`mkdir -p build` first), and
   unpack it:
   `python3 -B -I tools/unpack_build_data.py build/foresight-build-data.tar.xz`. It checks the archive and
   each file, and prints `unpack_build_data: ... 22 files into build/data, ...`. (Saved anywhere else in
   the repository but its root, the archive would make every later record say that the tree has changes.)
2. `make equiv-host`: E2, the 1,204 runs on the host against the reference (about 5 minutes). It
   prints `E2 (host): 1204 of 1204 runs with the reference's outcome`, then four lines of `301 of 301`.
3. `make host-test`: the host tests H1 to H11 and the others, with ASan and UBSan, and the handover under
   ThreadSanitizer (about 37 minutes, of which H11's handover stress test takes about 19 and prints nothing
   meanwhile). It ends with
   `host tests: all passed`.
4. `make scene-test`: the stream test on the recording in `reports/scenes/`. It ends with
   `test_scene_stream: 1042 passed, 0 failed` and `PASS` (the transcript's 1045 include three checks
   against PLAN.md, which is not published; here an "info" line says they are not made).
5. `make view-replay`: prints `viewer: http://127.0.0.1:8643/  (replay of qnx-20261202-4c08041.jsonl.gz, ... lines)`;
   open that address. Space pauses, the arrow keys step a frame, PageDown goes to the next scene, H shows a
   scene's honesty panel. Or, with no server:
   `python3 -B -I tools/static_replay.py reports/scenes/qnx-20261202-4c08041.jsonl.gz build/replay.html` makes
   one page that holds the recording (about 9 MB), to open in a browser from the file.
6. `make viewer-test` (needs Chromium or Chrome on the PATH, or, under WSL, Chrome or Edge on the Windows
   side): the page driven headless through every scene. It ends with `viewer-test PASS`.

Optional: `make data-test` tests the reference data's tools; `make mutation-test-host` plants each defect
whose test runs on the host and requires the test to catch it (it prints `ALL 36 DEFECTS CAUGHT` and ends
with `== result: PASS ==`).
Making `build/data` yourself instead
of step 1 is optional too: `tools/record_inputs.py` and `tools/record_traces.py` make it from the Python
reference in `feasibility/`, and they refuse any NumPy but 2.5.5 (the final run's, with Python 3.14.4).
NumPy's results may differ in their last bits on a CPU with different SIMD support; the files then differ
from those the tests were written for, and the SHA-256 check that starts `make host-test` fails.

## On QNX

### How it runs

All of these but `fs_slm` are this project's own programs (`src/`); the test scripts (`tests/target/`)
start them on the target, and the diagram at the top shows what crosses between them. Each of ours gives up
root as it starts, keeps only the abilities listed in `src/common/privilege.h`, and takes the type that
`image/fs.secpol` gives it.

| process | user, type | priority (as our code sets it) | role |
|---|---|---|---|
| `fs_sim` | 981, `fs_sim_t` | 10 RR in step mode | the four worlds and the time master: in step mode it pulses each loop for each tick and each AI at its cycles, and waits for each |
| `fs_loop` (one per vehicle) | 982, `fs_loop_t` | 60 FIFO | the 1 kHz loop: adopts the AI's command (and foresight's reflex), computes the vehicle's command of each tick |
| `fs_ai` (one per vehicle) | 983, `fs_ai_t` | 20 RR | the AI: a cycle every 100 ms at the scenario's phase; foresight's also imagines and fits the reflex |
| `fs_fault` | 983 (group 985), `fs_fault_t` | 58 FIFO, the priority our `fs_slm` configuration gives it | kills the four AIs with SIGKILL at the scenario's kill time |
| `fs_rec` | 984, `fs_rec_t` | | the recorder: reads the truth object `fs_sim` writes with `-T` and writes the viewer's stream |
| `fs_slm` | root | | the image's `slm`, started by our scripts under its own name with its own access point, so that the system's `slm` is never touched |

- **Message passing.** Each of `fs_sim`, the loops and the AIs attaches a channel under a name of its own
  (`name_attach()`, `src/common/ipc.c`), and between them only pulses cross: `fs_sim` to the loops and the
  AIs ("tick k"), each loop to `fs_sim` ("done"). An AI connects to no channel: everything it says goes
  through its own shared object, which `fs_sim` and its loop read.
- **Shared memory.** Every object but one, `/fs-rec` (below), has one writer, and its readers map it
  read-only (`src/common/shm.h`):
  `/fs-run` (the run: scenario, phase, kill time), `/fs-v<k>-frame` (the fast signals of tick k, from
  `fs_sim` to loop k), `/fs-v<k>-obs` (the AI's observations), `/fs-v<k>-cmd` (loop k's command of each
  tick, to `fs_sim`), `/fs-v<k>-ai` (AI k's command with its release tick), `/fs-fault` (what `fs_fault` has
  carried out, for `fs_sim`), and the truth object that only `fs_rec` reads. The exception is
  `/fs-rec` (`src/common/truth.h`), in which `fs_rec` writes how many records it has taken; `fs_sim` makes it,
  writing its magic number and version, together with the truth object and keeps its mapping writable, though after
  that it only reads it. A record that a reader may copy while it is being written sits behind a sequence word, and its
  data are 64-bit atomic words written and read only with relaxed atomic stores and loads, so that no copy is a
  data race under the C11 memory model (`src/common/seqword.h`; a compile-time check requires those atomics to be
  lock-free; `make tsan-test` runs the handover's writer and reader as threads under ThreadSanitizer, which
  reports no data race: [reports/tsan-20261202-4c08041.txt](reports/tsan-20261202-4c08041.txt)).
- **The reflex handover.** Foresight's AI publishes each reflex into one of three slots in its object and
  then names it in a one-word header (publication number and slot); the loop copies the named slot under
  the slot's sequence word, and adopts the copy only if the sequence word is even and unchanged, the
  checksum, magic number, sizes and publication number match, every number it reads is finite, its
  observation is newer than that of the reflex in use, and its release tick has come; else it keeps the
  reflex it has (`src/common/handover.c`; H11 on the host, S5 on
  the target, with a stress run of a writer and a reader on two processors).
- **The security policy.** [image/fs.secpol](image/fs.secpol) gives each process a type of its own and
  allows each only what it uses; the image is built with it (`scripts/image.sh`). S8 tries, as the AI,
  what it must not be able to do (write or remove the simulator's and the loops' objects, connect to their
  channels, signal them, raise its priority above 20) and, as the loop, to write an AI's object, and
  requires each to be refused; S9 checks each process's ids, type, abilities and priorities while a batch
  runs.
- **Priorities.** Our image starts procnto with the option `-P 21` (`scripts/image.sh`). Our code keeps the
  PRIORITY ability for the loops at 60 only and for `fs_sim` at 55 only (real-time mode), and none for the
  AIs, which run at 20; our `fs_slm` configuration gives `fs_fault` the priority 58 FIFO
  (`<SLM:priority>58f</SLM:priority>`), and `fs_fault` gives the PRIORITY ability up with root. The boot
  check and S8 require a process of ours without the PRIORITY ability (as the AI) to be allowed 20 RR and
  refused 21 RR.
- **The AI's death and restart.** Our configuration of `fs_slm` (`tests/target/fs_slm.sh`) gives each AI
  the repair setting `restart` (`<SLM:repair>restart</SLM:repair>`), and each loop a dependency on its AI
  (`<SLM:depend>`; the AI's entry has a `<SLM:waitfor>` on its name) and the repair setting `none`. At the
  scenario's kill time `fs_fault` sends SIGKILL to the four AIs; a restarted AI waits for the scenario's
  restart time before it publishes again. S6 checks one restart per kill, nothing published while an AI is
  dead, and every run bit for bit the host build's.

### Running it

It needs the QNX SDP 8.0 (not included) with its environment set, KVM, libvirt's default network bridge
and an ssh key (`~/.ssh/id_ed25519`, or `FS_SSH_KEY`; `scripts/env.sh`). In order:

1. `scripts/vm-create.sh` (once): makes the VM's directory with mkqnximage.
2. `make`: cross-builds the programs and the target's tests with the SDP.
3. `make equiv-host` (step 2 of the quick start), if not done: E3 and E4 compare with its lines.
4. With the VM stopped: `make image` builds the VM's image with the policy, `-P 21` and the boot check.
5. In a terminal of its own: `scripts/vm-run.sh` starts the VM; the console shows
   `foresight boot check: PASS (...)` once the image has run one kill scenario under `fs_slm` and compared
   it with the host build.
6. `make equiv-step`: E3 and E4 in step mode on the VM. It prints
   `E3 (step mode on QNX): 1204 of 1204 runs with the reference's outcome (1204 expected)` and
   `E4 (QNX against the host build): 1204 of 1204 runs bit for bit the same (commands of every tick, final state)`.
7. `make target-test`: S5, S6, S8 and S9 on the VM. It ends with `ALL PASS` and `== result: PASS ==`.
8. `make scenes-qnx`: records the five scenes on the VM and runs the stream test on the recording.
9. `make viewer-test` on that recording.

Saboteur found eight gaps in this project's tests, and these tests came from it: AF062, AF066 and AF070 in
H9 (`tests/host/test_tick.c`), AF041 and BF043 in S9, and AF042, AF056 and BF058 in
`tests/target/s14_policy_required.sh`, `s10_stall.sh` and `s20_rt_fault.sh`, which `make target-test` does not
run (name them to `scripts/run_target_tests.sh`; the last two use real-time mode).

## About this repository

The project was built in a working repository that is not published. This repository is its
public cut, in one commit: the code, the tests, the scripts, the viewer and the transcripts of the
final runs. Not in it:

- **PLAN.md**, the working plan. Comments in the code and the tests cite its sections and decisions
  ("PLAN.md 5.1", "decision 32"); this README and viewer/DESIGN.md hold what a reader needs of them.
  Review tags in some comments (such as "C1B-SIM-2" or "DR-2") name findings of the working repository's
  reviews, and "the independent review" (its findings F1 to F13 and its section 8) is a review of this
  repository's first version; none of these reviews is published.
- The other notes and the reports of the work (`notes/` holds only prior-art.md here, `reports/`
  only the final transcripts; among those left out is the owner's brief, which some files name as
  `notes/brief.md`), the three reference frames the viewer's layout was drawn after (their
  generator, [viewer/reference/gen5.py](viewer/reference/gen5.py), is here), and the transcripts
  of earlier runs.
- The transcripts of the tests that look at the target itself (stage 0, the security tests S8 and
  S9, the boot check), of the six planted defects whose tests run on the VM, of the timings on QEMU
  (M3, the fit kernel) and of real-time mode; their scripts are here.
- The working repository's history. This repository is one commit, so every commit of this project
  that a file names is the working repository's (`bcfe765` is Trimaran's): the transcripts in `reports/`
  name the commit each was made at; `feasibility/` and comments name the frozen Python reference,
  `dce0abc` (`feasibility/fs` here is that version: `tools/record_inputs.py` checks its SHA-256 sums),
  and other commits of the work; and the feasibility documents' "commit history", which shows their
  criteria committed before their final runs, is that repository's too.
- What changed after the final runs. The transcripts in `reports/` were made at `4c08041`, but for those
  of the held-out check (`reports/heldout-*` and `reports/killtick-20261202-a2211c0.txt`), made at `a2211c0`,
  which adds to `843a53b`'s code only that check's tools (`tools/export_scenarios.py heldout`,
  `scripts/heldout.sh`, their tests and the Makefile's `heldout`), and the diagnosis
  (`reports/killtick-diag-20261202-ae7b11e.txt`), made at `ae7b11e` with `tools/killtick_diag.py` against the C
  build's lines of `reports/killtick-20261202-4c08041.txt`. `4c08041` changes how the processes copy the
  records they share (as 64-bit atomic words, so that the copies are correct under the C11 memory model), and
  no number they compute: E2's and E3's per-run lines, the recording's frames and the five kill scenarios' lines
  are byte for byte those made at `843a53b` and `a2211c0`. This repository's code is `4c08041`'s, but for what
  this copy changes: comments in `scripts/image.sh`, `scripts/host-repair.sh`, `.gitignore`, the `Makefile`,
  `src/common/handover.h` and `src/ai/fs_ai.c`, and the folder `viewer/reference/gen5.py` writes to. Only records and documents changed after it, the tests from Saboteur (end of "Running it"), which
  came after the transcripts here, and the comments and printed lines of `scripts/image.sh` and
  `image/boot_check.sh`, comments of `image/fs.secpol`, and comments and two printed lines of seven scripts in
  `tests/target/` and of `tests/mutations/make-patches.py`, that describe the image's and slm's settings (7
  December). Each transcript is what a
  script printed: `scripts/record.sh` for E2, E3 and E4, the host tests, the ThreadSanitizer test, the data
  test, the stream test, the held-out check, the five kill scenarios and the diagnosis, and the target tests,
  the planted defects, the recording and the viewer test their own scripts; the export of the held-out
  scenarios (with NumPy 2.5.5, from a `git archive` of `a2211c0`) is a transcript of its own.
  The scripts print the QEMU label under the header of the three made on QNX (E3, S5 and S6, and the
  recording's). In this repository the run ids keep their dates but not their times of day, and the S5
  and S6 transcript leaves out the target's system line (`uname`) and the handover reader's counts of its
  polls.
- The second design's code. [feasibility/RESULTS.md](feasibility/RESULTS.md)'s runs were made at
  the working repository's commit `9a9e4cc`. Here `feasibility/evaluate.py`'s vehicles `foresight`
  and `foresight-brake` are v2's and its tick-by-tick comparison counts v2's modes, so
  RESULTS.md's "Reproduce" run command runs v2, not the table, and its report command (the
  second design's) cannot read that output (v2's report is `report3.py`); the table's results are the files
  kept in [feasibility/results/](feasibility/results/) (`final-primary.*` and `final-secondary.*`).
- The stream test numbers its checks S1 to S13 ([viewer/DESIGN.md](viewer/DESIGN.md) 6.1); they
  are not the tests on the target (S5, S6, S8 and S9 above). Without PLAN.md it says in an "info" line
  that its three checks against PLAN.md are not made.

## AI-assisted development

This project is developed with AI assistance: code and documentation are written with Claude
(Anthropic) through Claude Code, and the commits it contributed to (the working repository's, and this
repository's one commit) carry a `Co-Authored-By` line.

## Third-party code

- [src/math/musl/](src/math/musl/): sin, cos, tan, atan, atan2, asin, hypot, exp, log1p, floor and
  scalbn of musl 1.2.6 and the musl files they use (`__rem_pio2.c`, `exp_data.c` and the others
  SOURCE.md lists), copied unchanged, under musl's MIT licence; `libm.h` is our file but holds helpers
  copied from musl's internal header, under the same licence; `fs_musl.h` and `compat/` are ours.
  musl's copyright and licence notice is kept with them in [COPYRIGHT](src/math/musl/COPYRIGHT)
  (some files also keep their own Sun Microsystems or Arm notices), and
  [SOURCE.md](src/math/musl/SOURCE.md) says where they come from and how they were checked. Both builds,
  the host's and the QNX one, compile these copies with the `Makefile`'s `MUSLFLAGS` (the QNX build adds
  `-D_QNX_SOURCE` and the include folder `compat/`) under names of their own (`fs_sin` and the others; [fs_musl.h](src/math/musl/fs_musl.h)), and our code calls
  those names.
- [src/math/np_tanh.c](src/math/np_tanh.c): NumPy's float64 tanh (derived by NumPy from Intel SVML),
  ported to C (one value at a time, and four at a time with AVX2) with its table unchanged, under
  NumPy's BSD licence ([LICENSE-numpy-svml.txt](src/math/LICENSE-numpy-svml.txt)) and Intel's notice on
  the SVML source it comes from ([LICENSE-intel-svml.txt](src/math/LICENSE-intel-svml.txt), BSD-3-Clause);
  [src/math/SOURCE.md](src/math/SOURCE.md) says where each comes from.
- [src/rng/](src/rng/): NumPy's PCG64, SeedSequence and normal generator, ported, with NumPy's
  ziggurat table header copied unchanged, under NumPy's BSD licence, NumPy's random module's licence
  (NCSA and BSD), and the MIT licences of PCG (with the notice of NumPy's `pcg64.h` and `pcg64.c`),
  SeedSequence and the ziggurat (from Julia); the licences and where the files come from are in
  [src/rng/numpy/](src/rng/numpy/) ([SOURCE.md](src/rng/numpy/SOURCE.md)).
- [src/common/fs_num.h](src/common/fs_num.h) (`np_clip`, `np_sum`, `np_pairwise`, `np_arange`) and
  [src/model/vehicle.h](src/model/vehicle.h) (`fs_clip`): small ports of NumPy 2.5.5's C code, under
  NumPy's BSD licence ([src/rng/numpy/LICENSE-numpy.txt](src/rng/numpy/LICENSE-numpy.txt)).
- Files that say they are copied or adapted from Trimaran (its commit `bcfe765`): Trimaran is the
  author's earlier QNX project, under the same MIT licence and copyright.

## Licence

MIT; see [LICENSE](LICENSE). Apart from the third-party files listed above, which keep their
own notices, the repository holds this project's own sources and scripts. The QNX SDP, its
headers, libraries and images are not in it.
