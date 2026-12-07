#!/usr/bin/env python3
"""Makes the patches of tests/mutations/ again from the code as it is now (PLAN.md 9.3).
Copied from Trimaran's tests/mutations/make-patches.py (bcfe765, MIT) and adapted.

    python3 tests/mutations/make-patches.py [name ...]      default: every defect

A patch stops applying when the lines around its change are edited; "make mutation-test" then says
DOES NOT APPLY. Each defect is therefore also kept here, as a list of replacements (file, text as it is,
text with the defect). Every "text as it is" must occur exactly once in its file; if one does not, the
script stops and names it, and the defect has to be looked at by a person: the code it was aimed at has
changed.

Writes one <name>.patch per defect into this directory and prints how many lines each changes. It
changes nothing else, and it does not run anything: the tests aimed at each defect are named in MANIFEST.
"""
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))

RNG = 'src/rng/rng.c'
HO = 'src/common/handover.c'
AI = 'src/ai/fs_ai.c'
RUN = 'src/sim/run.c'
LOOP = 'src/loop/fs_loop.c'

# fs_ho_poll's checks, each of which some defects below remove
HO_ODD = "    if (q0 & 1u) return reject(r, hw, FS_HO_R_ODD);\n"
HO_TORN = "    if (atomic_load_explicit(&s->seq, memory_order_relaxed) != q0) return reject(r, hw, FS_HO_R_TORN);\n"

# foresight's loop: the tick (src/loop/reflex_tick.c) and the held command (src/loop/hold.c); the lines of the
# tick that more than one defect below changes
TICK = 'src/loop/reflex_tick.c'
HOLD = 'src/loop/hold.c'
HOLDH = 'src/loop/hold.h'
# fs_hold_late (hold.h): foresight's loop counts its AI late (the tick's stall); the lines that more than one defect
# below changes
HOLD_LATE = ("    double since = h->cmd_obs_t >= 0.0 ? h->last_out_t : h->t_start;\n"
             "    return t - since > FS_P + 0.05;\n")
# fs_cmd_ok (hold.c): decision 61's usability check of a command
HOLD_OK = ("    /* the comparisons are false for NaN, so a NaN in u or t_obs fails them as well */\n"
           "    return p->u[0] >= -FS_CMD_STEER_MAX && p->u[0] <= FS_CMD_STEER_MAX && p->u[1] >= FS_CMD_ACC_MIN &&\n"
           "           p->u[1] <= FS_CMD_ACC_MAX && p->t_obs >= 0.0 && p->t_obs <= t && isfinite(p->kappa) && isfinite(p->mu) &&\n"
           "           isfinite(p->epsi) && isfinite(p->ey);\n")
TICK_EXPIRY = "    if (!R || t > R->t_obs + FS_T_VALID) {\n"
TICK_INS = "    int ins = !stall && R->has_model && fs_rx_inside(R, z);\n"
TICK_MODE3 = "    if (!inpath || (R->has_model && !stall && fs_rx_is_known(R, s_dr, tau, x, ylo, yhi))) {\n"

# name -> [(file, text as it is, text with the defect), ...]
DEFECTS = {
    # ---- the reflex handover (PLAN.md 3; src/common/handover.c, src/ai/fs_ai.c), H11 and S5 ----
    # D1: the header is stored before the slot is written. fs_ho_begin, as soon as the slot's sequence word
    # is odd, names the slot in the header with the next publication number, so the header names a slot
    # while the writer is still writing it (fs_ho_publish later stores the same word again).
    'd01-header-before-slot-written': [
        (HO,
         "    atomic_thread_fence(memory_order_release);\n    return &w->body.rx;\n",
         "    atomic_thread_fence(memory_order_release);\n"
         "    /* DEFECT: the header names this slot, with the next publication number, before it is written */\n"
         "    atomic_store_explicit(&h->header, ((fs_ho_last_pubno(h) + 1u) << 2) | ((uint64_t)slot & 3u),\n"
         "                          memory_order_release);\n"
         "    return &w->body.rx;\n"),
    ],
    # D2: the loop skips the sequence check. fs_ho_poll reads the named slot's sequence word but checks it
    # neither before the copy (even) nor after it (unchanged): a slot being written, or written during the
    # copy, goes on to the other checks.
    'd02-no-sequence-check': [
        (HO, HO_ODD, "    /* DEFECT: the sequence word is not checked, neither before the copy nor after it */\n"),
        (HO, HO_TORN, ""),
    ],
    # D3: the loop skips the checksum.
    'd03-no-checksum-check': [
        (HO,
         "    if (fs_ho_checksum(b) != c->check) return reject(r, hw, FS_HO_R_CHECKSUM);\n",
         "    /* DEFECT: the checksum is not checked */\n"),
    ],
    # D4: the loop uses the shared slot in place instead of its copy. fs_ho_poll still copies and checks the
    # copy, but the reflex it gives the loop is the one in the AI's shared slot: its words, read in place as the
    # payload (PLAN.md decision 68).
    'd04-shared-slot-in-place': [
        (HO,
         "    if (out) *out = &c->body.rx;\n",
         "    /* DEFECT: the shared slot, in place, not the private copy */\n"
         "    if (out) *out = &((const struct fs_ho_body *)(const void *)s->body)->rx;\n"),
    ],
    # D5: the AI writes into the named slot. fs_ho_next_slot, which gives the AI the slot to write into, is
    # one short: with nothing pending it gives the slot the header names.
    'd05-writes-named-slot': [
        (HO,
         "    return (named + 1 + (pending != 0)) % FS_HO_SLOTS;\n",
         "    return (named + (pending != 0)) % FS_HO_SLOTS;   /* DEFECT: with nothing pending, the named slot */\n"),
    ],
    # D6: publication before the release tick. Foresight's AI names each reflex in the header as soon as it
    # has written it, in its cycle's tick, L (100 ticks) before the reflex's release tick. fs_ho_poll does not
    # adopt a reflex before its release tick (FS_HO_NOT_YET), and by that tick the header already names the
    # next one, so the loop adopts none; fs_sim reads the header between ticks and counts the reflexes named
    # before their release tick ("# header" line), which S5 requires to be 0. fs_ai is not built for the host.
    # Named one tick early (release_tick <= k + 1), as D6 was first planted, is an equivalent mutant in step
    # mode: fs_sim pulses an AI only in its cycle ticks, which are its release ticks (P = L = LF, the same
    # double; in all 19,509 cycle times of the 301 scenarios the release tick of a cycle's output is the next
    # cycle's tick), so the AI never runs in the tick before a release, and the defect changes no bit of any
    # step run. S5 runs step mode only (in real-time mode, c154935, the AI runs on its own timer).
    'd06-reflex-named-early': [
        (AI,
         "        fs_ho_end(&me->ho, &ho_w, slot, rxp.pubno, rxp.release_tick);\n",
         "        fs_ho_end(&me->ho, &ho_w, slot, rxp.pubno, rxp.release_tick);\n"
         "        /* DEFECT: named as soon as written, in its cycle's tick, L before its release tick */\n"
         "        fs_ho_publish(&me->ho, slot, rxp.pubno);\n"
         "        me->rx_published++;\n"
         "        rxp.has = 0;\n"),
    ],
    # D30: the finiteness check removed: a reflex with NaN or an infinity where the loop reads is adopted.
    'd30-no-finiteness-check': [
        (HO,
         "    if (!finite_ok(&b->rx)) return reject(r, hw, FS_HO_R_NONFINITE);\n",
         "    (void)finite_ok;   /* DEFECT: the finiteness check is not made */\n"),
    ],
    # D31: the size check removed: the payload's size, n, the flags and the counts are not checked against
    # their bounds (and the finiteness check then reads as far as n says).
    'd31-no-size-check': [
        (HO,
         "    if (!sizes_ok(b)) return reject(r, hw, FS_HO_R_SIZE);\n",
         "    (void)sizes_ok;   /* DEFECT: the size check is not made */\n"),
    ],
    # D32: the time check removed: a reflex observed at or after its release tick's time, or not later than
    # the reflex in use, is adopted.
    'd32-no-time-check': [
        (HO,
         "    if (!(b->rx.t_obs < fs_tick_time(b->release_tick)) || (r->has && !(b->rx.t_obs > r->copy[r->cur].body.rx.t_obs)))\n"
         "        return reject(r, hw, FS_HO_R_TIME);\n",
         "    /* DEFECT: the observation time is not checked */\n"),
    ],
    # D33 (a part of D2): the sequence word is checked before the copy and not after it, so a copy torn by a
    # write that began during it is not noticed by the sequence word. Only the stress run makes such copies.
    'd33-no-sequence-check-after-copy': [
        (HO, HO_TORN, "    /* DEFECT: the sequence word is not read again after the copy */\n"),
    ],
    # D34: the loop adopts a reflex before its release tick (fs_ho_poll's wait for it removed).
    'd34-adopted-before-release': [
        (HO,
         "    if (k < b->release_tick) return FS_HO_NOT_YET;\n",
         "    /* DEFECT: adopted at any tick, before its release tick too */\n"),
    ],
    # D35: the magic number and version not checked.
    'd35-no-magic-check': [
        (HO,
         "    if (b->magic != FS_HO_MAGIC || b->version != FS_HO_VERSION) return reject(r, hw, FS_HO_R_MAGIC);\n",
         "    /* DEFECT: the magic number and version are not checked */\n"),
    ],
    # D36: the slot's publication number not compared with the header's.
    'd36-no-pubno-check': [
        (HO,
         "    if (b->pubno != hw >> 2) return reject(r, hw, FS_HO_R_PUBNO);\n",
         "    /* DEFECT: the slot's publication number is not compared with the header's */\n"),
    ],
    # D37: the header's slot index not checked: a header naming slot 3 (there are three, 0 to 2) is read.
    'd37-no-header-slot-check': [
        (HO,
         "    if (idx >= FS_HO_SLOTS) return reject(r, hw, FS_HO_R_HEADER);\n",
         "    /* DEFECT: the header's slot index is not checked */\n"),
    ],
    # ---- foresight's loop (PLAN.md 4.1, 4.2; src/loop/reflex_tick.c, src/loop/hold.c), H9 ----
    # H9 drives the loop with the fast signals and releases of the reference's eight recorded runs and must
    # give the reference's mode and command on every tick; its synthetic run also takes the AI's lateness,
    # the AI alone's watchdog (before and after the first command) and the reflex's expiry through every
    # boundary, tick by tick, including ticks whose time is exactly on the boundary.
    # D7: expiry ignored: a reflex is used until the next one comes, however old.
    'd07-expiry-ignored': [
        (TICK, TICK_EXPIRY, "    if (!R) { /* DEFECT: expiry ignored: a reflex is used until the next one */\n"),
    ],
    # D8: expiry tested with >= instead of >: a reflex expires one tick early when that tick's time is exactly
    # t_obs + T_VALID. No recorded run has such a tick at an expiry where the mode would differ; H9's
    # synthetic run has 266.
    'd08-expiry-one-tick-early': [
        (TICK, TICK_EXPIRY, "    if (!R || t >= R->t_obs + FS_T_VALID) { /* DEFECT: >= for >, one tick early */\n"),
    ],
    # D9: the stall threshold at 250 ms instead of 150 ms: foresight's loop counts the AI late after the AI
    # alone's watchdog (FS_WATCHDOG, 0.25 s), not after P + 0.05.
    'd09-late-after-250ms': [
        (HOLDH, HOLD_LATE,
         "    double since = h->cmd_obs_t >= 0.0 ? h->last_out_t : h->t_start;\n"
         "    return t - since > FS_WATCHDOG; /* DEFECT: 250 ms */\n"),
    ],
    # D10: no controlled stop when late: the AI's held command stays the loop's base command when the AI is
    # late (in modes 5, 2 and 3).
    'd10-no-stop-when-late': [
        (TICK,
         "    if (stall) {\n"
         "        double kappa, mu;\n"
         "        fs_hold_road(hold, &kappa, &mu);\n"
         "        fs_cstop_law(f->vw, f->r, kappa, uh);\n"
         "    } else {\n"
         "        uh[0] = hold->cmd[0];\n"
         "        uh[1] = hold->cmd[1];\n"
         "    }\n",
         "    /* DEFECT: no controlled stop when the AI is late: its held command, late or not */\n"
         "    uh[0] = hold->cmd[0];\n"
         "    uh[1] = hold->cmd[1];\n"),
    ],
    # D11: the reflex used while late: inside the envelope the reflex's output is applied whether the AI is
    # late or not.
    'd11-reflex-used-when-late': [
        (TICK, TICK_INS, "    int ins = R->has_model && fs_rx_inside(R, z); /* DEFECT: used while the AI is late */\n"),
    ],
    # D12: the in-path rule removed (the reflex brakes for hazards outside the corridor): the reflex's
    # braking is applied whether or not the hazard is in the path. D28 removes the rule's other use.
    'd12-reflex-brakes-outside-path': [
        (TICK, "        double a = inpath ? py_min(uh[1] + d[1], uh[1]) : uh[1];\n",
         "        double a = py_min(uh[1] + d[1], uh[1]); /* DEFECT: in the path or not */\n"),
    ],
    # D13: the envelope check removed: while the AI is not late the reflex is used for every hazard.
    'd13-envelope-check-removed': [
        (TICK, TICK_INS, "    int ins = !stall && R->has_model; /* DEFECT: the envelope check removed */\n"),
    ],
    # D14: the 20-tick re-entry rule removed: a hazard that has left the envelope gets the reflex again on its
    # first tick back inside, not after ENV_BACK (20) ticks inside.
    'd14-no-reentry-wait': [
        (TICK, "    if (ins && (!F->ev_left || F->incnt >= FS_ENV_BACK)) {\n",
         "    if (ins) { /* DEFECT: the 20-tick re-entry rule removed */\n"),
    ],
    # D21 (mode 0, the AI's command): fs_hold_adopt takes the acceleration from the record it replaces two
    # lines later, so the loop holds the new command's steering with the previous command's acceleration
    # (0 before the first).
    'd21-ai-command-stale-acceleration': [
        (HOLD, "    h->cmd[1] = p->u[1];\n",
         "    h->cmd[1] = h->meas.u[1]; /* DEFECT: the previous command's acceleration */\n"),
    ],
    # D22 (mode 1, the reflex): the reflex's steering is taken from its acceleration output.
    'd22-reflex-steers-with-acceleration': [
        (TICK, "        u[0] = np_clip(uh[0] + d[0], -0.5, 0.5);\n",
         "        u[0] = np_clip(uh[0] + d[1], -0.5, 0.5); /* DEFECT: steering from the acceleration output */\n"),
    ],
    # D23 (mode 2, full braking): a hazard in the path that the reflex does not handle gets -6 m/s^2, not
    # full braking (-10).
    'd23-full-braking-at-6': [
        (TICK, "    u[1] = -10.0;\n    return FS_MODE_BRAKE;\n",
         "    u[1] = -6.0; /* DEFECT: -6 m/s^2, not full braking */\n    return FS_MODE_BRAKE;\n"),
    ],
    # D24 (mode 3, the AI's command for a hazard outside the reflex): the exception for the object the AI
    # tracks is dropped, so a tracked hazard in the path gets full braking instead of the AI's command.
    'd24-tracked-hazard-gets-braking': [
        (TICK, TICK_MODE3, "    if (!inpath) { /* DEFECT: a hazard the AI tracks gets full braking */\n"),
    ],
    # D25 (mode 5, the controlled stop): cstop_law decelerates at -3 m/s^2, not -4.
    'd25-controlled-stop-at-3': [
        (HOLD, "    u[1] = -4.0;\n", "    u[1] = -3.0; /* DEFECT: -3 m/s^2, not -4 */\n"),
    ],
    # D26 (stall at startup): last_out_t starts far in the future instead of at 0.0, so the AI alone's
    # watchdog (which the brake rules use too) never fires before the AI's first command: an AI stalled at
    # startup goes unnoticed. Foresight's loop does not change: before the first command nothing is late for
    # it (it counts from the AI's first cycle, decision 62). No recorded run has an AI silent at startup; H9's
    # synthetic run has.
    'd26-startup-stall-not-noticed': [
        (HOLD, "    h->last_out_t = 0.0;\n",
         "    h->last_out_t = 1e9; /* DEFECT: never silent before the first command */\n"),
    ],
    # D27 (stall at startup, the other way): foresight's loop counts the AI late before its first command from the
    # run's start (t = 0) instead of from the AI's first cycle (decision 62), so it makes the controlled stop from
    # 150 ms after the start until a first command that comes later. (Planted first, before decision 62, as the
    # cmd_obs_t >= 0.0 test dropped; the same catch.)
    'd27-late-before-first-command': [
        (HOLDH, HOLD_LATE,
         "    double since = h->cmd_obs_t >= 0.0 ? h->last_out_t : 0.0; /* DEFECT: from the run's start */\n"
         "    return t - since > FS_P + 0.05;\n"),
    ],
    # D42 (decision 61, beyond the reference): the usability check removed: fs_cmd_ok accepts every command, so the
    # loop adopts one with a NaN or an infinity in it, or outside its range.
    'd42-no-command-check': [
        (HOLD, HOLD_OK, "    (void)p;\n    (void)t;\n    return 1; /* DEFECT: every command is usable */\n"),
    ],
    # D43 (decision 62, beyond the reference): undone: foresight's loop never counts its AI late before its first
    # command (the reference's rule), so an AI that never commands goes unnoticed.
    'd43-not-late-before-first-command': [
        (HOLDH, HOLD_LATE,
         "    return h->cmd_obs_t >= 0.0 && t - h->last_out_t > FS_P + 0.05; /* DEFECT: the reference's rule */\n"),
    ],
    # D28 (the in-path rule, its other use): a hazard outside the path that the reflex does not handle gets
    # full braking instead of the AI's command (only one the AI tracks keeps the AI's command).
    'd28-hazard-outside-path-gets-braking': [
        (TICK, TICK_MODE3,
         "    if (R->has_model && !stall && fs_rx_is_known(R, s_dr, tau, x, ylo, yhi)) { /* DEFECT: path or not */\n"),
    ],
    # ---- the brake rules (src/loop/rules.c), H10 ----
    # D15: brake-lane's corridor 0.1 m wider. The corridor is |y| <= W_PATH (HALF_W + 0.3 m, a half-width);
    # for brake-lane, the rule without lateral motion (predict == 0), it becomes W_PATH + 0.05 m, so the
    # corridor is 0.1 m wider in all. brake-ttc-hand's corridor is unchanged.
    'd15-lane-corridor-wider': [
        ('src/loop/rules.c',
         "            if (fabs(y) <= FS_RULE_W_PATH) return 1;\n",
         "            /* DEFECT: brake-lane's corridor (the rule without lateral motion) 0.1 m wider, 0.05 m on each side */\n"
         "            if (fabs(y) <= (predict ? FS_RULE_W_PATH : FS_RULE_W_PATH + 0.05)) return 1;\n"),
    ],
    # D16: brake-ttc-hand released at standstill instead of at the AI's next command: its full braking ends
    # when the wheel speed is below 0.1 m/s (brake-ttc's standstill test in the reference), not when the AI's
    # first command made after the trigger arrives. brake-lane is unchanged.
    'd16-ttc-hand-released-at-standstill': [
        ('src/loop/rules.c',
         "        if (h->cmd_obs_t >= r->t_trig) {\n",
         "        /* DEFECT: brake-ttc-hand brakes until standstill, not until the AI's next command */\n"
         "        if (r->variant == FS_RULE_TTC_HAND ? f->vw < 0.1 : h->cmd_obs_t >= r->t_trig) {\n"),
    ],
    # ---- the RNG (src/rng/rng.c), H1 ----
    # D17: one normal draw skipped in the RNG. The process's 1000th call of fs_rng_normal, which every noise
    # draw of the simulation and of the AI's futures goes through, discards one standard normal before it
    # draws the one it returns, so from there on the stream is one normal behind NumPy's.
    'd17-normal-draw-skipped': [
        (RNG,
         "double fs_rng_normal(struct fs_rng *r, double loc, double scale)\n{\n",
         "double fs_rng_normal(struct fs_rng *r, double loc, double scale)\n{\n"
         "    static unsigned long calls; /* DEFECT: the process's 1000th normal draw is skipped */\n"
         "    if (++calls == 1000) {\n"
         "        (void)fs_rng_standard_normal(r);\n"
         "    }\n"),
    ],
    # ---- the AI's death and restart (PLAN.md 4.2, 4.3; src/ai/fs_ai.c), S6 on the VM ----
    # D18: outputs computed before a kill published after it. Each AI keeps the commands it has computed and
    # not yet published in its own object (a field added to struct fs_ai_obj), at the end of every tick's
    # work; a restarted AI finds them there and publishes them as soon as it starts, while it is still
    # counted as dead (or, if it is back only after the outage, as its first publication).
    'd18-pending-published-after-kill': [
        (AI,
         "        rx_pubno = fs_ho_last_pubno(&me->ho);\n",
         "        rx_pubno = fs_ho_last_pubno(&me->ho);\n"
         "        /* DEFECT: what the killed AI had computed and not yet published is published now */\n"
         "        for (int i = 0; i < me->nkept && i < 4; i++) {\n"
         "            fs_words_store(me->pub, &me->kept[i], sizeof me->kept[i]);\n"
         "            atomic_store_explicit(&me->pubno, ++pubno, memory_order_release);\n"
         "        }\n"
         "        me->nkept = 0;\n"),
        (AI,
         "        atomic_store_explicit(&me->done_tick, k, memory_order_release);\n",
         "        /* DEFECT: the outputs not yet published are kept in the object */\n"
         "        memcpy(me->kept, pend, sizeof pend[0] * (size_t)npend);\n"
         "        me->nkept = npend;\n"
         "        atomic_store_explicit(&me->done_tick, k, memory_order_release);\n"),
        ('src/common/shm.h',
         "    struct fs_ho ho;                   /* foresight: the reflex's three slots and header (PLAN.md 3) */\n"
         "};\n",
         "    struct fs_ho ho;                   /* foresight: the reflex's three slots and header (PLAN.md 3) */\n"
         "    /* DEFECT: the AI's outputs not yet published, kept where a restarted AI finds them */\n"
         "    int32_t nkept;\n"
         "    struct fs_ai_pub kept[4];\n"
         "};\n"),
    ],
    # D19: the restarted AI does not wait for the scenario's restart time: it resumes its grid at the first
    # point at or after the kill time, as if it had not been away. In step mode fs_sim pulses it first at the
    # grid's first point at or after the restart time, where every cycle from the kill on is due at once
    # (at least 4: the outage is 0.4 to 1.5 s): foresight's AI stops at the second ("a reflex still pending
    # at a new cycle"), the others at the fifth if there is one ("too many outputs pending"). fs_sim, waiting
    # for that tick, sees the AI end (fs_slm's configuration gives it the repair setting restart: a new incarnation) and stops the batch with status 1; an
    # AI that did not end would publish its backlog in one tick, which fs_sim's "# timing" line counts.
    'd19-restart-time-not-awaited': [
        (AI,
         "        while (next_cycle < run->t_restart) next_cycle += FS_P;\n",
         "        while (next_cycle < run->t_kill) next_cycle += FS_P;   /* DEFECT: from the kill time, not the restart time */\n"),
    ],
    # ---- fs_sim's guard on each wait for another process (DR-2; src/sim/fs_sim.c), S6 on the VM ----
    # D40: a loop stops answering partway through a step batch. From tick 100 of the batch's second run on, the
    # loop of vehicle 0 (fs_loop.c, step mode) does its tick and writes its command but never sends fs_sim its
    # "done" pulse; it stays alive, waiting for pulses that no longer come. It prints once, on stderr (fs_slm's
    # log, which S6 prints), the wall-clock second at which it stopped answering, so that the transcript shows
    # how long the batch took to end. Nothing else ends the wait: fs_sim's guard (FS_SIM_GUARD_S, 60 s) must
    # stop the batch with its line ("nothing within 60 s while waiting for the loops to be done with their
    # tick, tick 100, run 2"), well before S6's STEP_LIMIT.
    'd40-loop-stops-answering': [
        (LOOP,
         "#include <string.h>\n",
         "#include <string.h>\n"
         "#include <time.h>   /* DEFECT: the time the loop stops answering */\n"),
        (LOOP,
         "        tick(k, &f, 0);\n"
         "        if (fs_pulse(sim, FS_PRIO_SIM_STEP, FS_PULSE_DONE, v) == -1) return die(\"pulse\");\n",
         "        tick(k, &f, 0);\n"
         "        /* DEFECT: from tick 100 of the second run on, vehicle 0's loop does its tick but never says it is done */\n"
         "        if (v == 0 && run_no == 2 && k >= 100) {\n"
         "            if (k == 100)\n"
         "                fprintf(stderr, \"fs_loop 0: stops answering after tick %d of run %d, at %lld s (time())\\n\", k,\n"
         "                        run_no, (long long)time(NULL));\n"
         "            continue;\n"
         "        }\n"
         "        if (fs_pulse(sim, FS_PRIO_SIM_STEP, FS_PULSE_DONE, v) == -1) return die(\"pulse\");\n"),
    ],
    # D41 (review C1, C1B-SIM-2): a restarted AI that ends again before it reaches its object. The object counts
    # the incarnations that reach it only, so fs_sim's and S6's checks of the incarnation never see this
    # process; S6 counts the AI's processes by their start lines (fs_ai.c) and sees one too many. Vehicle 0's
    # AI, once it has given up root: a process that finds its object there (a restart) and can make /fs-d41
    # (the first restart of the batch) ends at once; a process that finds no object (the batch's first) removes
    # /fs-d41 if a batch before left it, so the defect happens in every batch.
    'd41-restarted-ai-ends-before-its-object': [
        (AI,
         "#include <errno.h>\n",
         "#include <errno.h>\n"
         "#include <fcntl.h>      /* DEFECT: shm_open */\n"
         "#include <sys/mman.h>   /* DEFECT: shm_open */\n"),
        (AI,
         "    if (fs_not_root(FS_WHO_AI) != 0) return 1;\n",
         "    if (fs_not_root(FS_WHO_AI) != 0) return 1;\n"
         "    /* DEFECT: vehicle 0's first restarted AI ends at once, before it reaches its object */\n"
         "    if (v == 0) {\n"
         "        int d41_fd = shm_open(\"/fs-v0-ai\", O_RDONLY, 0);\n"
         "        if (d41_fd == -1) {\n"
         "            shm_unlink(\"/fs-d41\");\n"
         "        } else {\n"
         "            close(d41_fd);\n"
         "            d41_fd = shm_open(\"/fs-d41\", O_RDWR | O_CREAT | O_EXCL, 0600);\n"
         "            if (d41_fd != -1) {\n"
         "                fprintf(stderr, \"fs_ai 0: ends before it reaches its object (D41)\\n\");\n"
         "                return 1;\n"
         "            }\n"
         "        }\n"
         "    }\n"),
    ],
    # ---- the AI's death in the host build (PLAN.md 4.2, decisions 19 and 22; src/sim/run.c), E2 ----
    # The host build's closed loop has the semantics of the AI's death that S6 compares the QNX build with,
    # bit for bit (equiv-host.txt). E2 checks them against the reference's outcomes; the AI alone's runs
    # (E2: normal, 6 s) are enough to catch both defects below.
    # D38: what the AI computed before the kill and had not released is released after it, during the
    # outage (the host build's D18).
    'd38-host-pending-released-after-kill': [
        (RUN,
         "        if (k == k_kill) npend = 0;\n",
         "        /* DEFECT: what the AI has not released at the kill is kept, and released during the outage */\n"),
    ],
    # D39: the AI back one cycle before the restart time: it starts the grid's last cycle before the restart
    # time (the host build's D19).
    'd39-host-back-one-cycle-early': [
        (RUN,
         "            int dead = scn->has_kill && k >= k_kill && next_cycle < scn->t_restart;\n",
         "            int dead = scn->has_kill && k >= k_kill && next_cycle + FS_P < scn->t_restart;   /* DEFECT: back one cycle early */\n"),
    ],
    # ---- the security policy (PLAN.md 3.3, 5.3), S8 ----
    # D20: the policy lets the AI write the loop's object. What keeps the AI out of the loop's object is the
    # object's mode and owner (PLAN.md 3.3; image/fs.secpol has no rule on shared objects): the loop's object,
    # /fs-v<k>-cmd, is made with mode 0666 instead of 0644, so the AI's user (and every other) may open it
    # read-write. S8 is aimed at it ("the AI cannot write or remove /fs-v<k>-cmd").
    'd20-ai-may-write-loop-object': [
        ('src/common/shm.c',
         "    if (fchmod(fd, 0644) == -1 || ftruncate(fd, (off_t)size) == -1) {\n",
         "    /* DEFECT: the loop's object (/fs-v<k>-cmd) can be written by every user, the AI's among them */\n"
         "    if (fchmod(fd, (mode_t)(strstr(name, \"-cmd\") ? 0666 : 0644)) == -1 || ftruncate(fd, (off_t)size) == -1) {\n"),
    ],
}


def make(name, edits):
    files = {}
    for path, old, new in edits:
        if path not in files:
            with open(os.path.join(ROOT, path)) as f:
                files[path] = f.read()
        n = files[path].count(old)
        if n != 1:
            sys.exit(f"{name}: {path}: the text to change occurs {n} times, not once:\n{old}")
        if old == new:
            sys.exit(f"{name}: {path}: the text with the defect is the text as it is")
        files[path] = files[path].replace(old, new)
    patch = ''
    for path, text in files.items():
        with tempfile.NamedTemporaryFile('w', suffix=os.path.splitext(path)[1], delete=False) as tmp:
            tmp.write(text)
        r = subprocess.run(['diff', '-u', '--label', 'a/' + path, '--label', 'b/' + path,
                            os.path.join(ROOT, path), tmp.name], capture_output=True, text=True)
        os.remove(tmp.name)
        if r.returncode != 1:
            sys.exit(f"{name}: {path}: diff gave status {r.returncode}: {r.stderr}")
        patch += r.stdout
    with open(os.path.join(HERE, name + '.patch'), 'w') as f:
        f.write(patch)
    changed = sum(1 for line in patch.splitlines()
                  if line.startswith(('+', '-')) and not line.startswith(('+++', '---')))
    print(f"{name}: {changed} changed lines")


def main():
    names = [a[:-len('.patch')] if a.endswith('.patch') else a for a in sys.argv[1:]]
    for name in names:
        if name not in DEFECTS:
            sys.exit(f"no defect named {name} in make-patches.py")
    for name, edits in DEFECTS.items():
        if not names or name in names:
            make(name, edits)


if __name__ == '__main__':
    main()
