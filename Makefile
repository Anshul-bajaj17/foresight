# Foresight on QNX: cross-build for QNX 8.0 x86_64, and host-side builds. The plan is PLAN.md.
#
#   make              cross-build every target program into build/x86_64/
#   make stage0       stage 0 on the VM: a periodic 1 ms timer pulse and a shared memory object
#                     (scripts/stage0.sh; writes reports/stage0-<date>.txt)
#   make kernel       time the fit kernel on the VM (PLAN.md decision 6; scripts/run_kernel.sh;
#                     writes reports/kernel-<date>.txt)
#   make m3           M3, the AI's own work per cycle, on the VM (scripts/run_m3.sh; reports/m3-<date>.txt)
#   make m4           M4 (missed ticks, late publications) with M1 and M2, the real-time batch of S4 on the VM
#                     (scripts/run_m4.sh; reports/m4-<date>.txt; needs build/equiv-host.txt: make equiv-host)
#   make host-kernel  the fit kernel built for the host, for its checksums only
#   make tsan-test    the reflex handover under ThreadSanitizer (tests/host/test_ho_tsan.c; also in host-test)
#   make host-test    build and run the host tests (H1, H2, ...; PLAN.md 9.1), with ASan and UBSan; H3 to H10
#                     read the reference's traces in build/data (tools/record_inputs.py model,
#                     world, rules, reflex)
#   make equiv-host   equivalence E2 on the host (PLAN.md 6.2): the C closed loop against the reference's
#                     outcomes on the 301 scenarios (scripts/equiv_host.sh; build/equiv-host.txt), and PLAN.md
#                     6.4's reported items, which decide nothing (build/equiv-host-info.txt)
#   make equiv-info-test  the test of those reported items (tests/host/test_equiv_info.py; also in host-test)
#   make heldout      foresight on all 4,500 held-out seeds of RESULTS-3 (PLAN.md decision 66), host runs of our C
#                     build: the default build against RESULTS-3's outcomes, the test build -DFS_TEST_ALL_ROWS against
#                     the default build (scripts/heldout.sh; first tools/export_scenarios.py heldout, with NumPy 2.5.5)
#   make mutation-test       plant each defect of tests/mutations/ in turn in a copy under build/mut/<patch>/
#                     and require the tests aimed at it to fail (PLAN.md 9.3; scripts/run_mutation_tests.sh;
#                     reports/mutation-tests-<date>.txt). Lines with a test on the VM (S<n>) are skipped
#                     unless FS_MUT_TARGET=1, which needs the VM
#   make mutation-test-host  the same for the lines whose tests all run on the host
#   make image        build the VM's image with the programs, the boot check (with its scenario, the
#                     reference's outcomes and the host build's digests for it) and the security policy
#                     image/fs.secpol (scripts/image.sh; the VM must be stopped; PLAN.md 5.2, 11, S11)
#   make scenes       record the demo's five scenes from the C build on the host (scripts/record_scenes.sh;
#                     reports/scenes/), then the stream test on them (viewer/DESIGN.md 3, 6.1); it records only
#                     after make equiv-host on the same tree and build (build/equiv-host.id, DESIGN.md 3.2),
#                     and first checks that it refuses altered E2 records (tests/host/test_e2_guard.sh)
#   make scenes-qnx   record the five scenes on QNX in step mode (decision 37; scripts/record_scenes_qnx.sh: fs_sim -T
#                     and fs_rec on the VM, each scene checked bit for bit against the host build's stream;
#                     reports/scenes/qnx-*), then the stream test on them; it records only after make equiv-host and
#                     make equiv-step (E3 and E4, 1,204 of 1,204) on the same tree and build (build/step-target.id),
#                     and first checks that it refuses altered E3 and E4 records (tests/host/test_step_guard.sh)
#   make scene-test   the stream test (tests/host/test_scene_stream.py) on STREAM, or the newest stream
#   make view-replay  serve the viewer on 127.0.0.1:$(VIEW_PORT), replaying STREAM or the newest stream
#   make viewer-test  the headless viewer test (scripts/viewer_test.sh) on STREAM or the newest stream
#   make clean
#
# The VM must be running for stage0 and kernel (scripts/vm-run.sh).
# Adapted from Trimaran's Makefile (bcfe765, MIT).

QNX_SDP_DIR ?= $(HOME)/qnx800
export QNX_HOST   ?= $(QNX_SDP_DIR)/host/linux/x86_64
export QNX_TARGET ?= $(QNX_SDP_DIR)/target/qnx

QCC        := $(QNX_HOST)/usr/bin/qcc
HOSTCC     ?= gcc

# IEEE double arithmetic everywhere: nothing contracted into fused multiply-adds, no -ffast-math
# (PLAN.md 1.5). -fno-math-errno changes no result, only whether errno is set.
FPFLAGS    := -ffp-contract=off -fno-math-errno
WFLAGS     := -Wall -Wextra -Werror -Wconversion
QCFLAGS    := -Vgcc_ntox86_64 -std=c11 -D_QNX_SOURCE $(WFLAGS) -g -O2 $(FPFLAGS)
HOSTCFLAGS := -std=c11 $(WFLAGS) -g -O2 $(FPFLAGS)
SANITIZE   := -fsanitize=address,undefined -fno-omit-frame-pointer
# The copies of musl's math functions are compiled as musl ships them: fs_musl.h comes first and
# renames them (src/math/musl/), and two of musl's own style warnings are off. exp_data.h includes
# <features.h>; the QNX build takes an empty one from src/math/musl/compat (the host build uses its
# system's own).
MUSLFLAGS  := -std=c11 -Wall -Wextra -Werror -Wno-parentheses -Wno-maybe-uninitialized -g -O2 $(FPFLAGS) \
              -include src/math/musl/fs_musl.h

T := build/x86_64
H := build/host

MUSL_SRC := $(wildcard src/math/musl/*.c)
MUSL_HDR := src/math/musl/libm.h src/math/musl/fs_musl.h src/math/musl/exp_data.h src/math/fs_math.h
MUSL_T   := $(patsubst src/math/musl/%.c,$(T)/obj/musl/%.o,$(MUSL_SRC))
MUSL_H   := $(patsubst src/math/musl/%.c,$(H)/obj/musl/%.o,$(MUSL_SRC))
# the same, built with the sanitizers, for the host tests
MUSL_HS  := $(patsubst src/math/musl/%.c,$(H)/obj/musl-san/%.o,$(MUSL_SRC))

# NumPy's float64 tanh, ported (src/math/np_tanh.c); it needs the FMA instruction (compiled for it)
TANH_T   := $(T)/obj/np_tanh.o
TANH_H   := $(H)/obj/np_tanh.o
TANH_HS  := $(H)/obj/np_tanh-san.o
MATH_T   := $(MUSL_T) $(TANH_T)
MATH_H   := $(MUSL_H) $(TANH_H)
MATH_HS  := $(MUSL_HS) $(TANH_HS)

# NumPy's generator (src/rng/)
RNG_SRC  := src/rng/rng.c
RNG_HDR  := src/rng/fs_rng.h src/rng/numpy/ziggurat_constants.h src/math/fs_math.h

# The fit kernel in three builds (PLAN.md decision 6). They differ only in how the kernel's own loops
# are compiled; the tanh is the same object in all three, and all three are to compute the same bits
# (scripts/run_kernel.sh compares them).
KERNELS  := $(T)/fit_kernel $(T)/fit_kernel_avx2 $(T)/fit_kernel_avx2_o3
KERNEL_DEP := tools/kernel/fit_kernel.c $(MUSL_HDR)

# The port (PLAN.md 1.3): built for the target, and with the sanitizers for the host tests
INC      := -Isrc/common -Isrc/math -Isrc/rng -Isrc/model -Isrc/ai -Isrc/sim -Isrc/loop -Isrc/rec
PORT_SRC := src/common/fs_weights.c src/common/zones.c src/model/vehicle.c src/ai/net.c src/sim/scenario.c \
            src/sim/world.c src/rng/rng.c src/loop/hold.c src/loop/rules.c src/sim/run.c src/common/digest.c \
            src/common/reflex.c src/common/hazard.c src/ai/foresee.c src/loop/reflex_tick.c src/common/handover.c
PORT_HDR := $(wildcard src/*/*.h) src/rng/numpy/ziggurat_constants.h
PORT_T   := $(patsubst src/%.c,$(T)/obj/port/%.o,$(PORT_SRC))
PORT_HS  := $(patsubst src/%.c,$(H)/obj/san/%.o,$(PORT_SRC))
# and without the sanitizers, for the closed-loop runs on the host (E2: make equiv-host)
PORT_H   := $(patsubst src/%.c,$(H)/obj/opt/%.o,$(PORT_SRC))

# Foresight's AI on the target with -O3 -mavx2 (PLAN.md decision 13; no fused multiply-adds, so the same
# bits as the rest of the build)
AI_OPT_T := $(T)/obj/port/ai/foresee.o $(T)/obj/port/ai/net.o $(T)/obj/port/common/hazard.o \
            $(T)/obj/port/common/reflex.o
$(AI_OPT_T): QCFLAGS += -O3 -mavx2

# The processes (PLAN.md 2.1): fs_sim, the loops, the AIs and the fault injector, for the target
PROC_SRC := src/common/shm.c src/common/ipc.c
PROC_T   := $(patsubst src/%.c,$(T)/obj/port/%.o,$(PROC_SRC))
# Not root (PLAN.md 5.1): fs_drop_root() in every process, with QNX's libsecpol for the policy's type
PRIV_T   := $(T)/obj/port/common/privilege.o
PRIV_LIB := -lsecpol
PROGS    := $(T)/fs_sim $(T)/fs_loop $(T)/fs_ai $(T)/fs_fault $(T)/fs_rec
# the programs of the on-target tests (PLAN.md 9.2), deployed with the others: S5's ho_test, the ability probe,
# S8's and S9's sec_try, and fs_equiv for the image's boot check (S11), which compares fs_sim's lines with the
# reference's outcomes on the target as scripts/run_step.sh does on the host
TPROGS   := $(T)/ho_test $(T)/probe_abilities $(T)/sec_try $(T)/fs_equiv
# the security policy (image/fs.secpol), compiled as scripts/image.sh compiles it, to check it with every build
POLICY   := build/fs-secpol.bin

# the reference's traces for H3 to H10 (git-ignored, remade by tools/record_inputs.py; their SHA-256 sums
# are in tests/data/build-data.sha256)
DATA     := build/data

.PHONY: all stage0 kernel host-kernel host-test tsan-test equiv-host equiv-allrows heldout equiv-info-test equiv-step m3 m4 target-test target-test-realtime \
        mutation-test \
        mutation-test-host image scenes scenes-qnx scene-test view-replay viewer-test data-test clean
all: $(KERNELS) $(T)/obj/rng.o $(PORT_T) $(PROGS) $(TPROGS) $(POLICY)

$(T) $(T)/obj $(T)/obj/musl $(H) $(H)/obj $(H)/obj/musl $(H)/obj/musl-san:
	mkdir -p $@

$(T)/obj/musl/%.o: src/math/musl/%.c $(MUSL_HDR) | $(T)/obj/musl
	$(QCC) -Vgcc_ntox86_64 -D_QNX_SOURCE $(MUSLFLAGS) -Isrc/math/musl/compat -c -o $@ $<

$(H)/obj/musl/%.o: src/math/musl/%.c $(MUSL_HDR) | $(H)/obj/musl
	$(HOSTCC) $(MUSLFLAGS) -c -o $@ $<

$(H)/obj/musl-san/%.o: src/math/musl/%.c $(MUSL_HDR) | $(H)/obj/musl-san
	$(HOSTCC) $(MUSLFLAGS) $(SANITIZE) -c -o $@ $<

$(TANH_T): src/math/np_tanh.c src/math/fs_math.h | $(T)/obj
	$(QCC) $(QCFLAGS) -Isrc/math -c -o $@ $<

$(TANH_H): src/math/np_tanh.c src/math/fs_math.h | $(H)/obj
	$(HOSTCC) $(HOSTCFLAGS) -Isrc/math -c -o $@ $<

$(TANH_HS): src/math/np_tanh.c src/math/fs_math.h | $(H)/obj
	$(HOSTCC) $(HOSTCFLAGS) $(SANITIZE) -Isrc/math -c -o $@ $<

$(T)/obj/rng.o: $(RNG_SRC) $(RNG_HDR) | $(T)/obj
	$(QCC) $(QCFLAGS) -Isrc/math -c -o $@ $<

$(H)/obj/rng-san.o: $(RNG_SRC) $(RNG_HDR) | $(H)/obj
	$(HOSTCC) $(HOSTCFLAGS) $(SANITIZE) -Isrc/math -c -o $@ $<

$(T)/obj/port/%.o: src/%.c $(PORT_HDR)
	@mkdir -p $(dir $@)
	$(QCC) $(QCFLAGS) $(INC) -c -o $@ $<

$(T)/fs_sim: src/sim/fs_sim.c $(PORT_T) $(PROC_T) $(PRIV_T) $(MATH_T) $(PORT_HDR) | $(T)
	$(QCC) $(QCFLAGS) $(INC) -o $@ $< $(PORT_T) $(PROC_T) $(PRIV_T) $(MATH_T) $(PRIV_LIB) -lm

$(T)/fs_loop: src/loop/fs_loop.c $(PORT_T) $(PROC_T) $(PRIV_T) $(MATH_T) $(PORT_HDR) | $(T)
	$(QCC) $(QCFLAGS) $(INC) -o $@ $< $(PORT_T) $(PROC_T) $(PRIV_T) $(MATH_T) $(PRIV_LIB) -lm

$(T)/fs_ai: src/ai/fs_ai.c $(PORT_T) $(PROC_T) $(PRIV_T) $(MATH_T) $(PORT_HDR) | $(T)
	$(QCC) $(QCFLAGS) $(INC) -o $@ $< $(PORT_T) $(PROC_T) $(PRIV_T) $(MATH_T) $(PRIV_LIB) -lm

# The recorder (PLAN.md 2.1, decision 37): the truth object's records into the scenes' stream, with fs_scene's code
REC_SRC  := src/rec/rec.c src/sim/scene.c src/sim/feed.c
$(T)/fs_rec: src/rec/fs_rec.c $(REC_SRC) src/sim/scene_text.h $(PORT_T) $(PROC_T) $(PRIV_T) $(MATH_T) $(PORT_HDR) | $(T)
	$(QCC) $(QCFLAGS) $(INC) -o $@ $< $(REC_SRC) $(PORT_T) $(PROC_T) $(PRIV_T) $(MATH_T) $(PRIV_LIB) -lm

# The fault injector (PLAN.md 2.1, 4.4)
$(T)/fs_fault: src/fault/fs_fault.c $(PROC_T) $(PRIV_T) $(PORT_HDR) | $(T)
	$(QCC) $(QCFLAGS) $(INC) -o $@ $< $(PROC_T) $(PRIV_T) $(PRIV_LIB)

# What each process may do once it has given up root, to confirm its abilities on the target (PLAN.md 5.1)
$(T)/probe_abilities: tests/target/probe_abilities.c $(PROC_T) $(PRIV_T) $(PORT_HDR) | $(T)
	$(QCC) $(QCFLAGS) $(INC) -o $@ $< $(PROC_T) $(PRIV_T) $(PRIV_LIB)

# S8 and S9 (PLAN.md 5.3): what a process may not do once it has given up root as it does
$(T)/sec_try: tests/target/sec_try.c $(PROC_T) $(PRIV_T) $(PORT_HDR) | $(T)
	$(QCC) $(QCFLAGS) $(INC) -o $@ $< $(PROC_T) $(PRIV_T) $(PRIV_LIB)

# fs_equiv on the target, for the boot check's comparison (fs_equiv --outcomes; image/boot_check.sh)
$(T)/fs_equiv: src/sim/equiv_main.c $(PORT_T) $(MATH_T) $(PORT_HDR) | $(T)
	$(QCC) $(QCFLAGS) $(INC) -o $@ $< $(PORT_T) $(MATH_T) -lm

$(POLICY): image/fs.secpol
	@mkdir -p $(dir $@)
	$(dir $(QCC))secpolcompile -o $@ $<

# S5's program: the handover between two processes (tests/target/ho_test.c); a host build to try it out
$(T)/ho_test: tests/target/ho_test.c $(T)/obj/port/common/handover.o $(PROC_T) $(PORT_HDR) | $(T)
	$(QCC) $(QCFLAGS) $(INC) -o $@ $< $(T)/obj/port/common/handover.o $(PROC_T) -lm

$(H)/ho_test: tests/target/ho_test.c src/common/handover.c src/common/shm.c $(PORT_HDR) | $(H)
	$(HOSTCC) $(HOSTCFLAGS) $(SANITIZE) -D_DEFAULT_SOURCE $(INC) -o $@ $< src/common/handover.c src/common/shm.c -lrt

# the on-target tests (PLAN.md 9.2) on the running VM: S5, S6, S8 and S9 (tests/target/run_all.sh's default), with a
# transcript in reports/
target-test: all
	./scripts/run_target_tests.sh

# EXPERIMENTAL: S4 alone, real-time mode (fs_sim -R; decisions 41, 47 and 56). It is not part of target-test,
# and its results are not published.
target-test-realtime: all
	FS_REPORT_TAG=$${FS_REPORT_TAG:-s4-realtime} ./scripts/run_target_tests.sh s04_realtime

# E3 and E4 (PLAN.md 6.2), in part: step mode on the VM against the reference and the host build
equiv-step: all $(H)/fs_equiv
	./scripts/run_step.sh

$(H)/obj/san/%.o: src/%.c $(PORT_HDR)
	@mkdir -p $(dir $@)
	$(HOSTCC) $(HOSTCFLAGS) $(SANITIZE) $(INC) -c -o $@ $<

$(H)/obj/opt/%.o: src/%.c $(PORT_HDR)
	@mkdir -p $(dir $@)
	$(HOSTCC) $(HOSTCFLAGS) $(INC) -c -o $@ $<

$(H)/fs_equiv: src/sim/equiv_main.c $(PORT_H) $(MATH_H) | $(H)
	$(HOSTCC) $(HOSTCFLAGS) $(INC) -o $@ $< $(PORT_H) $(MATH_H) -lpthread

# E2 (PLAN.md 6.2): the C closed loop on the host against the reference's outcomes, 301 scenarios
equiv-host: $(H)/fs_equiv
	./scripts/equiv_host.sh

# The test build of PLAN.md decision 60: fs_equiv compiled with -DFS_TEST_ALL_ROWS, so that foresight's AI computes
# its rows past 0.4 s in every scenario (src/ai/foresee.h, fs_stall_slots), from objects of its own (no other build
# has the flag). make equiv-allrows runs E2 with it and requires every outcome to be the default build's
# (scripts/equiv_allrows.sh; make equiv-host first).
ALLROWS  := $(H)/allrows
PORT_A   := $(patsubst src/%.c,$(ALLROWS)/obj/%.o,$(PORT_SRC))

$(ALLROWS)/obj/%.o: src/%.c $(PORT_HDR)
	@mkdir -p $(dir $@)
	$(HOSTCC) $(HOSTCFLAGS) -DFS_TEST_ALL_ROWS $(INC) -c -o $@ $<

$(ALLROWS)/fs_equiv: src/sim/equiv_main.c $(PORT_A) $(MATH_H) $(PORT_HDR)
	@mkdir -p $(dir $@)
	$(HOSTCC) $(HOSTCFLAGS) -DFS_TEST_ALL_ROWS $(INC) -o $@ $< $(PORT_A) $(MATH_H) -lpthread

equiv-allrows: $(ALLROWS)/fs_equiv $(H)/fs_equiv
	./scripts/equiv_allrows.sh

# PLAN.md decision 66 (F5, the owner's decision of 2 December): foresight on every held-out seed of RESULTS-3, in both
# builds (scripts/heldout.sh); the parts in build/heldout come from tools/export_scenarios.py heldout (NumPy 2.5.5)
heldout: $(ALLROWS)/fs_equiv $(H)/fs_equiv
	./scripts/heldout.sh

# E2's reported items (PLAN.md 6.4; fs_equiv --ticks --mode-ticks --info) against the reference's per-tick records
# in build/data and its ticks by mode (tests/data/reference-mode-ticks.txt, from tools/export_mode_ticks.py)
equiv-info-test: $(H)/fs_equiv
	python3 -B -I tests/host/test_equiv_info.py

# The demo's stream (viewer/DESIGN.md 3): fs_scene runs one scene with the four vehicles through the host
# closed loop's observer (fs_run_observe) and writes it as JSON lines (src/sim/feed.c)
$(H)/fs_scene: src/sim/scene_main.c src/sim/scene.c src/sim/feed.c src/sim/scene_text.h $(PORT_HDR) $(PORT_H) $(MATH_H) | $(H)
	$(HOSTCC) $(HOSTCFLAGS) $(INC) -o $@ src/sim/scene_main.c src/sim/scene.c src/sim/feed.c $(PORT_H) $(MATH_H) -lpthread

# fs_rec's host check (decision 37; tests/host/test_rec_stream.sh): fs_rec's code fed the host closed loop's truth
# through a stand-in for fs_sim's and the loops' writes (src/rec/rec_host.c), with the sanitizers
$(H)/fs_rec_host: src/rec/rec_host.c $(REC_SRC) src/sim/scene_text.h $(PORT_HDR) $(PORT_HS) $(MATH_HS) | $(H)
	$(HOSTCC) $(HOSTCFLAGS) $(SANITIZE) $(INC) -o $@ $< $(REC_SRC) $(PORT_HS) $(MATH_HS) -lm -lpthread

# STREAM: a recorded stream (.jsonl or .jsonl.gz); empty, the scripts take the newest in reports/scenes
STREAM    ?=
VIEW_PORT ?= 8643

scenes: $(H)/fs_scene $(H)/fs_equiv
	./tests/host/test_e2_guard.sh
	./scripts/record_scenes.sh
	python3 -B -I tests/host/test_scene_stream.py "$$(cat build/scenes/last-stream.txt)"

scenes-qnx: all $(H)/fs_scene $(H)/fs_equiv
	./tests/host/test_step_guard.sh
	./scripts/record_scenes_qnx.sh
	python3 -B -I tests/host/test_scene_stream.py "$$(cat build/scenes-qnx/last-stream.txt)"

scene-test: $(H)/fs_equiv
	python3 -B -I tests/host/test_scene_stream.py $(STREAM)

view-replay:
	python3 -B viewer/serve.py replay $(STREAM) --port $(VIEW_PORT)

viewer-test:
	./scripts/viewer_test.sh $(STREAM)

$(T)/fit_kernel: $(KERNEL_DEP) $(MATH_T) | $(T)
	$(QCC) $(QCFLAGS) -Isrc/math -o $@ tools/kernel/fit_kernel.c $(MATH_T)

$(T)/fit_kernel_avx2: $(KERNEL_DEP) $(MATH_T) | $(T)
	$(QCC) $(QCFLAGS) -mavx2 -Isrc/math -o $@ tools/kernel/fit_kernel.c $(MATH_T)

$(T)/fit_kernel_avx2_o3: $(KERNEL_DEP) $(MATH_T) | $(T)
	$(QCC) $(QCFLAGS) -O3 -mavx2 -Isrc/math -o $@ tools/kernel/fit_kernel.c $(MATH_T)

$(H)/fit_kernel: $(KERNEL_DEP) $(MATH_H) | $(H)
	$(HOSTCC) $(HOSTCFLAGS) -Isrc/math -o $@ tools/kernel/fit_kernel.c $(MATH_H) -lpthread

host-kernel: $(H)/fit_kernel

# M3 (PLAN.md 8): the AI's own work per cycle, on the VM (scripts/run_m3.sh; reports/m3-<date>.txt)
$(T)/fs_m3: tests/timing/fs_m3.c tests/host/reflex_data.h $(PORT_T) $(MATH_T) $(PORT_HDR) | $(T)
	$(QCC) $(QCFLAGS) $(INC) -Itests/host -o $@ $< $(PORT_T) $(MATH_T) -lm

$(H)/fs_m3: tests/timing/fs_m3.c tests/host/reflex_data.h $(PORT_H) $(MATH_H) | $(H)
	$(HOSTCC) $(HOSTCFLAGS) $(INC) -Itests/host -o $@ $< $(PORT_H) $(MATH_H) -lpthread

m3: $(T)/fs_m3 $(H)/fs_m3
	./scripts/run_m3.sh

# M4 (PLAN.md 8, decision 23), with M1 and M2: S4's real-time batch on the VM with the loops' samples
# (scripts/run_m4.sh, tools/m4_report.py; reports/m4-<date>.txt)
m4: all $(H)/fs_equiv
	./scripts/run_m4.sh

# Host tests (PLAN.md 9.1), each against data recorded from the Python reference: in tests/data/ (H1, H2) and
# in build/data (H3 to H10; tests/data/build-data.sha256), both made by tools/record_inputs.py.
$(H)/test_rng: tests/host/test_rng.c tests/host/sha256.c tests/host/sha256.h tests/host/test.h $(H)/obj/rng-san.o \
               $(MATH_HS) | $(H)
	$(HOSTCC) $(HOSTCFLAGS) $(SANITIZE) -Isrc/rng -Itests/host -o $@ tests/host/test_rng.c tests/host/sha256.c \
	    $(H)/obj/rng-san.o $(MATH_HS)

$(H)/test_math: tests/host/test_math.c tests/host/sha256.c tests/host/sha256.h tests/host/test.h $(H)/obj/rng-san.o \
                $(MATH_HS) | $(H)
	$(HOSTCC) $(HOSTCFLAGS) $(SANITIZE) -Isrc/math -Isrc/rng -Itests/host -o $@ tests/host/test_math.c \
	    tests/host/sha256.c $(H)/obj/rng-san.o $(MATH_HS) -lm

TEST_DEP := tests/host/test.h tests/host/sha256.c tests/host/sha256.h $(PORT_HS) $(MATH_HS)
TEST_LINK = $(HOSTCC) $(HOSTCFLAGS) $(SANITIZE) $(INC) -Itests/host -o $@ $< tests/host/sha256.c $(PORT_HS) $(MATH_HS) \
            -lm -lpthread

$(H)/test_vehicle: tests/host/test_vehicle.c $(TEST_DEP) | $(H)
	$(TEST_LINK)

$(H)/test_net: tests/host/test_net.c $(TEST_DEP) | $(H)
	$(TEST_LINK)

$(H)/test_world: tests/host/test_world.c $(TEST_DEP) | $(H)
	$(TEST_LINK)

$(H)/test_rules: tests/host/test_rules.c $(TEST_DEP) | $(H)
	$(TEST_LINK)

$(H)/test_drive: tests/host/test_drive.c tests/host/reflex_data.h $(TEST_DEP) | $(H)
	$(TEST_LINK)

$(H)/test_futures: tests/host/test_futures.c tests/host/reflex_data.h $(TEST_DEP) | $(H)
	$(TEST_LINK)

$(H)/test_fit: tests/host/test_fit.c tests/host/reflex_data.h $(TEST_DEP) | $(H)
	$(TEST_LINK)

$(H)/test_tick: tests/host/test_tick.c tests/host/reflex_data.h $(TEST_DEP) | $(H)
	$(TEST_LINK)

$(H)/test_handover: tests/host/test_handover.c $(TEST_DEP) | $(H)
	$(TEST_LINK)

# the handover under ThreadSanitizer (PLAN.md decision 68): a build of its own, with no other sanitizer; -Wno-tsan,
# since GCC warns that ThreadSanitizer does not model atomic_thread_fence (the test says why that does not matter)
TSAN := -fsanitize=thread -Wno-tsan
$(H)/tsan/test_ho_tsan: tests/host/test_ho_tsan.c src/common/handover.c $(PORT_HDR) | $(H)
	@mkdir -p $(dir $@)
	$(HOSTCC) $(HOSTCFLAGS) $(TSAN) $(INC) -o $@ tests/host/test_ho_tsan.c src/common/handover.c -lm -lpthread

tsan-test: $(H)/tsan/test_ho_tsan
	tests/host/test_ho_tsan.sh $(H)/tsan/test_ho_tsan

# the stream's writer (viewer/DESIGN.md 3.7), alone
$(H)/test_feed: tests/host/test_feed.c src/sim/feed.c src/sim/feed.h tests/host/test.h | $(H)
	$(HOSTCC) $(HOSTCFLAGS) $(SANITIZE) -Isrc/sim -Itests/host -o $@ tests/host/test_feed.c src/sim/feed.c -lm

# p.c9's text with its times made by feed_fixed (viewer/DESIGN.md 3.5, PLAN.md decision 50), with the sanitizers
$(H)/test_scene_c9: tests/host/test_scene_c9.c src/sim/scene.c src/sim/feed.c src/sim/scene_text.h tests/host/test.h $(PORT_HDR) $(PORT_HS) $(MATH_HS) | $(H)
	$(HOSTCC) $(HOSTCFLAGS) $(SANITIZE) $(INC) -Itests/host -o $@ tests/host/test_scene_c9.c src/sim/scene.c src/sim/feed.c $(PORT_HS) $(MATH_HS) -lm -lpthread

# the closed loop's observer changes no bit (viewer/DESIGN.md 6.3)
$(H)/test_observe: tests/host/test_observe.c $(TEST_DEP) | $(H)
	$(TEST_LINK)

# Every host test runs, whatever the one before it gave (scripts/host_tests.sh); the summary names
# each that failed. The first checks that build/data holds the traces the tests were written for.
HOST_TESTS := $(H)/test_rng $(H)/test_math $(H)/test_vehicle $(H)/test_net $(H)/test_world $(H)/test_rules \
              $(H)/test_drive $(H)/test_futures $(H)/test_fit $(H)/test_tick $(H)/test_handover $(H)/test_feed \
              $(H)/test_observe $(H)/fs_scene $(H)/fs_rec_host $(H)/test_scene_c9 $(H)/tsan/test_ho_tsan
host-test: $(HOST_TESTS) $(H)/fs_equiv
	./scripts/host_tests.sh sha256sum --quiet -c tests/data/build-data.sha256 \
	    -- $(H)/test_rng tests/data/h1_rng.txt -- $(H)/test_math tests/data/h2_tanh.txt \
	    -- $(H)/test_vehicle $(DATA)/h3_vehicle.bin -- $(H)/test_net $(DATA)/h5_net.bin -- $(H)/test_world $(DATA) \
	    -- $(H)/test_rules $(DATA)/h10_rules.txt tests/data/scenarios-equiv.txt \
	    -- $(H)/test_drive $(DATA)/h6_reflex.bin $(DATA)/h6_scenarios.txt \
	    -- $(H)/test_futures $(DATA)/h6_reflex.bin $(DATA)/h6_scenarios.txt \
	    -- $(H)/test_fit $(DATA)/h6_reflex.bin -- $(H)/test_tick $(DATA) -- $(H)/test_handover \
	    -- $(H)/test_feed -- $(H)/test_observe tests/data/scenarios-equiv.txt \
	    -- tests/host/test_rec_stream.sh $(H) \
	    -- tests/host/test_equiv_info.py \
	    -- tests/host/test_m4_floor.py \
	    -- $(H)/test_scene_c9 -- tests/host/test_stream_formats.sh \
	    -- tests/host/test_equiv_allrows.sh \
	    -- tests/host/test_heldout.sh \
	    -- tests/host/test_ho_tsan.sh $(H)/tsan/test_ho_tsan

# The reference data as a release asset (PLAN.md decision 54): tools/pack_build_data.py packs build/data into one
# xz-compressed tar, and tools/unpack_build_data.py checks such an archive (tests/data/build-data-archive.sha256)
# and unpacks it into build/data (tests/data/build-data.sha256), so the host tests can run without NumPy. This
# tests the two tools on made-up data; host-test's first step checks build/data itself.
data-test:
	./scripts/host_tests.sh tests/host/test_build_data_pack.py

# Planted defects (PLAN.md 9.3): each patch of tests/mutations/ in a copy of the tree under build/mut/<patch>/,
# built and tested there; the tests tests/mutations/MANIFEST aims at it must fail with the line it names
# (scripts/run_mutation_tests.sh). The working tree is never patched.
mutation-test:
	./scripts/run_mutation_tests.sh

mutation-test-host:
	./scripts/run_mutation_tests.sh --host

# The VM's image (scripts/image.sh): the VM must be stopped; boot it afterwards with scripts/vm-run.sh. The host
# build of fs_equiv gives the boot check's scenario the host build's digests (image/boot_check.sh)
image: all $(H)/fs_equiv
	./scripts/image.sh

stage0:
	./scripts/stage0.sh

kernel: all host-kernel
	./scripts/run_kernel.sh

clean:
	rm -rf build
