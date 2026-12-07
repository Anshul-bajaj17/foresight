# Prior art: notes from the abstracts (29 November 2026)

Read from each paper's own page (or the publisher's typeset PDF on the author's site where the
publisher blocked access). These are paraphrases with links, not the abstracts; PLAN.md section
"Prior art" draws on them. Where only the abstract was available, that is said.

Entries 1 to 6 and the first claim paragraph at the end were written for the table of prepared responses
(the first design, never run to a result, and the second, NO-GO in [RESULTS.md](../feasibility/RESULTS.md)), and compare it as "Foresight";
the last paragraph states the claim for v2, the reflex, which is what is built.

1. **Speculative Policy Orchestration (SPO)**. Nguyen, Jin, Pokorny, Elmroth. arXiv:2603.19418,
   March 2026, conference submission. <https://arxiv.org/abs/2603.19418>.
   A cloud world model precomputes future (state, action) waypoints 2 to 10 control steps ahead
   and streams them to an edge buffer; at each 20 ms step the edge executes the next cached
   action if the observed state lies inside an epsilon-tube around the predicted state; otherwise
   it flushes the cache, holds still and replans synchronously. Adaptive horizon scaling grows or
   shrinks the prefetch depth from tracking error. Evaluated in simulation (RLBench, emulated
   150 ms round trip). No real-time OS, no per-tick latency measured.
   *Difference:* SPO caches one predicted future (the nominal path) and checks that the world
   stays on it; it does not prepare responses to situations that leave that path. Foresight's
   table is mostly the branches: what to do if a child steps out, the rear slips, a gust hits.

2. **Real-time chunking (RTC)**. Black, Galliker, Levine. "Real-Time Execution of Action
   Chunking Flow Policies", arXiv:2506.07339, NeurIPS 2025. <https://arxiv.org/abs/2506.07339>.
   Follow-up: Black, Ren, Equi, Levine, arXiv:2512.05964 (training-time action conditioning).
   The next chunk of actions (50 actions at 50 Hz) is generated while the current one runs;
   actions certain to execute are frozen and the rest inpainted. Timing holds while the delay
   stays under the chunk margin. About 97 ms of inference on an RTX 4090. No fallback for a late
   chunk was found in the paper; no RTOS.
   *Difference:* a chunk is open loop along one expected future; there is no matching of live
   sensor data against alternative futures and no defined behaviour when reality leaves the chunk.

3. **Contingency planning for automated vehicles.**
   a. Hardy and Campbell, "Contingency Planning Over Probabilistic Obstacle Predictions for
      Autonomous Road Vehicles", IEEE T-RO 29(4), 2013, doi:10.1109/TRO.2013.2254033 (abstract
      only). Optimises several contingency paths together, at run time, against probabilistic
      predictions of other vehicles. Simulation.
   b. Alsterda, Brown, Gerdes, "Contingency Model Predictive Control for Automated Vehicles",
      ACC 2019, doi:10.23919/ACC.2019.8815260, arXiv:1903.08818. One MPC with a nominal horizon
      and a parallel contingency horizon (e.g. ice) that share the first command, so the applied
      command always keeps an escape feasible. 11 ms average solve on an i7; tested on a real car
      on snow and ice. No detect-and-switch step (named as future work); no RTOS mentioned.
   c. Magdici and Althoff, "Fail-safe motion planning of autonomous vehicles", ITSC 2016,
      doi:10.1109/ITSC.2016.7795594 (abstract only). Always keeps an emergency manoeuvre to a
      stop that avoids every place other road users could occupy. Simulation on recorded traffic.
   *Difference:* contingency planning shapes the nominal plan so an escape stays possible, and
   the escape is computed by the same (slow) planner. Foresight does not change the nominal plan;
   it precomputes the escape commands themselves, many of them, and hands them to a separate 1 kHz
   loop that can switch within one tick and keeps switching while the planner is dead.
   The two are complementary: CMPC could be the AI.

4. **Explicit MPC.**
   a. Bemporad, Morari, Dua, Pistikopoulos, "The explicit linear quadratic regulator for
      constrained systems", Automatica 38(1), 2002, doi:10.1016/S0005-1098(01)00174-1.
   b. Alessio and Bemporad, "A survey on explicit model predictive control", LNCIS 384,
      Springer 2009, doi:10.1007/978-3-642-01094-1_29.
   Offline, multiparametric programming splits the state space into polyhedral regions, each with
   an affine control law; online, the controller finds the region containing the state and
   applies its law (sequential search or a binary tree; ~1 us in a cited hardware version). The
   survey covers states outside every region (weighted or least-violated law, then saturation).
   *Difference:* explicit MPC is a fixed, offline, exhaustive table for a linear model with
   convex constraints. Foresight's table is rebuilt every 100 ms, online, from a nonlinear learned
   policy, covers only situations imagined for the next second (with validity windows), and its
   answer outside every region is a defined safe action (brake), not an interpolated law.
   The affine-law-in-a-box form and the bounded search are borrowed from explicit MPC.

5. Related.
   a. Majumdar and Tedrake, "Funnel Libraries for Real-Time Robust Feedback Motion Planning",
      IJRR 36(8), 2017, arXiv:1601.04037. Offline (minutes per funnel) a library of manoeuvres
      with feedback controllers and certified funnels; at run time the next funnel that fits is
      chosen (~50 Hz worst case for a car); if none fits, a failsafe (stop) runs.
      *Difference:* the library is offline and generic; Foresight's entries are made online for
      the current scene by the AI itself, and carry validity windows.
   b. Sha, "Using simplicity to control complexity", IEEE Software 18(4), 2001,
      doi:10.1109/MS.2001.936213 (the Simplex architecture; only an index abstract was
      reachable). A simple verified controller backs up a complex one. Foresight's brake fallback
      and controlled stop are a Simplex-style safety layer; this is not new.

6. **Reflex**. Lin, Sun, Nasser, Jin, Li, Srinivasa, Lai, "Reflex: Fast Robot Policy Serving by
   Reusing and Correcting Past Actions", arXiv:2611.00524, 31 October 2026 (abstract only; added
   at the brief's addendum 2). <https://arxiv.org/abs/2611.00524>.
   A serving layer for expensive robot policies that caches whole action chunks from the
   policy's past executions; when a new observation is similar enough (a similarity learned from
   past decisions, aware of the actions), it reuses and assembles compatible chunks with a light
   residual correction, skipping the policy's backbone and action head. It tracks task progress
   and calls the original policy again when needed, to stop errors from piling up. The policy is
   not changed. Measured: latency 1.4 to 11 times better and throughput 2.0 to 2.2 times, with
   comparable task success, on representative workloads and real robots. No real-time OS or
   per-tick timing is mentioned in the abstract.
   *Difference:* Reflex reuses what the policy already did, for observations like ones it has
   seen, to save compute in normal operation. Foresight prepares answers for situations that have
   not happened yet (imagined for the current scene, every 100 ms), keyed by what they would look
   like in cheap fast signals, each with conditions and a validity window, matched in a bounded
   number of reads by a separate 1 kHz loop, with braking when nothing matches and the
   table carrying the vehicle while the AI is dead. Reflex is the closest in spirit (skip the
   expensive policy at run time and apply a prepared action with a correction); the difference is
   memoised past against speculated future, and serving efficiency against reaction time.

7. **LITHE**. Lim and Clites, "LITHE: Bridging Best-Effort Python and Real-Time C++ for
   Hot-Swapping Robotic Control Laws on Commodity Linux", arXiv:2603.07442, 8 March 2026,
   submitted to IROS 2026 (abstract only; added at the user's message of 30 November).
   <https://arxiv.org/abs/2603.07442>.
   A Python "Brain" and a C++ real-time "Spine" share one Raspberry Pi 4B. CPU isolation,
   lock-free inter-process communication, pipelined execution and multi-threaded dynamic linking
   let the Brain replace the Spine's control logic while its 1 kHz loop keeps running. Reported:
   a bounded worst-case execution time and release jitter under heavy load. A
   demonstration has an LLM supervisor identify the system online and evolve the controller.
   The abstract describes no fallback for a late or failed Brain.
   *Difference:* the closest architecture to Foresight's: a slow side swaps what a 1 kHz loop
   computes, through lock-free communication. LITHE swaps control laws that an agent develops
   over time for one robot. Foresight's AI fits a new reflex every 100 ms for the scene ahead,
   from futures it imagines, with a validity window, an envelope outside which the loop brakes,
   and a defined behaviour when the AI is late or dead. The hot swap itself is not new.

8. **Dual-AEB**. Zhang, Li, Wang, Sun, Jin, Bao, Rui, Yu, Ding, Li, Chen, "Dual-AEB: Synergizing
   Rule-Based and Multimodal Large Language Models for Effective Emergency Braking",
   arXiv:2410.08616, 11 October 2024; listed by OpenAlex as ICRA 2025
   (doi:10.1109/ICRA55743.2025.11128453) (abstract only; added at the user's message of
   30 November). <https://arxiv.org/abs/2410.08616>.
   An automatic emergency brake that pairs a conventional rule-based AEB (the fast part, for a
   quick response) with a multimodal large language model (the slow part, for understanding the
   scene); the authors call it the first to put such a model inside an AEB system. The abstract
   says nothing about how the two decisions are combined, about real-time operating systems or
   timing, or about a late slow part.
   *Difference:* in Dual-AEB the fast part is a fixed rule and the slow part reasons about the
   scene. In Foresight the fast part is not fixed: the slow AI refits it every 100 ms for the
   current scene. Fixed brake rules are Foresight's baselines (five in RESULTS-3, two in the
   demo), and its results are reported against them.

**What we can claim, and what not.** None of the parts is new: prepared responses, contingency
branches, lookup tables of affine laws with regions, a fast safety loop under a slow planner,
speculation to hide latency, reusing a policy's actions instead of running it (Reflex). What we
claim is the combination (a learned policy that every cycle imagines branches of the next
second, simulates each until it would show in cheap fast signals, and precomputes its own
response with that trigger region, conditions on the vehicle's own state and a validity window;
a 1 kHz loop that reads only fast signals, matches in a bounded number of reads and
switches within one tick; braking when nothing matches; the table carrying the vehicle through
the AI's death) and its implementation on QNX, with an honest account of when it
helps.

**For v2, the reflex (30 November).** The same holds. What we claim is the combination: a learned
policy that every 100 ms imagines branches of the next quarter of a second for the scene ahead, fits a small
reflex of fixed size to its own answers, and hands it to a 1 kHz loop that evaluates it
every millisecond on cheap fast signals, with a validity window, an envelope outside which the
loop brakes, and a defined behaviour when the AI is late or dead; and its implementation on QNX,
with an honest account of when it helps. Swapping what a 1 kHz loop computes while it runs
(LITHE), and a fast rule beside a slow model (Dual-AEB), are not new.
