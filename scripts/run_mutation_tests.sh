#!/bin/bash
# Mutation test (PLAN.md 9.3): does a test notice each planted defect? Adapted from Trimaran's
# scripts/run_mutation_tests.sh (bcfe765, MIT).
#
#   make mutation-test         every line of tests/mutations/MANIFEST
#   make mutation-test-host    only the lines whose tests all run on the host
#   scripts/run_mutation_tests.sh [--host] [patch ...]     a patch is named as in MANIFEST, without .patch
#
# tests/mutations/ holds one patch per defect, made by tests/mutations/make-patches.py, and MANIFEST, which
# names for each patch the tests aimed at it (H1 to H11 and E2 on the host, S<n> on the VM), options for
# them, a line their output must have, and what the defect is. For each patch the script
#   - copies the working tree (tracked files and new ones git does not ignore) into build/mut/<patch>/; of
#     build/ only build/data, as a link to the reference's traces, and build/equiv-host.txt, the digests of
#     the unchanged host build. The working tree itself is never patched;
#   - applies the patch to the copy, builds there what the named tests need, and runs them in the copy;
#   - judges: the defect is CAUGHT when a test fails and the output has a line matching the expected line.
# Before the patches, the same tests are run on the unchanged code (build/mut/_unchanged/): they must pass,
# and their output must not have the expected line. A test that fails anyway, or a line that is there
# anyway, shows nothing.
# The run fails if a defect survives, if a patch does not apply or the code with it does not build, if a
# test does not finish within FS_MUT_LIMIT seconds (default 1800, for each run of each test), or if the
# patches and MANIFEST do not match one to one.
#
# Tests named S<n> run on the VM. Their lines are skipped ("needs the VM: run with FS_MUT_TARGET=1") unless
# FS_MUT_TARGET=1. With it the script takes the VM's lock, builds the copy with make, runs
# scripts/run_target_tests.sh in the copy (which deploys the copy's programs) and, at the end, deploys the
# unchanged code again.
#
# One mutation test at a time runs in a tree (build/mut/.lock). FS_MUT_JOBS: make's jobs (default: the
# number of CPUs). FS_MUT_REPEAT=<k>: every line without repeat= in its options is run k times. Everything
# printed is also saved as reports/mutation-tests-<date>.txt; FS_REPORT_TAG=<tag> adds -<tag> (a tag ending
# in -wip is not kept by git). Each patch's logs are build/mut/<patch>.apply.log, .build.log and .run.log.
# A defect whose test is not written yet has its patch in tests/mutations/not-built/ and its MANIFEST line as a
# comment, "# <test> not built: not-built/<patch> | ...": it is not run, but every run of the whole list
# names it in its summary and checks that its patch still applies, and a run that would otherwise PASS
# ends INCOMPLETE (with --host, a line on the VM's tests is left out and named instead).
# Exit status: 0 if every defect was caught; 1 if one was not, or the run could not be made; 2 if every
# defect that was tried was caught and some were skipped because they need the VM, or are not built.
set -uo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd -P)"  # the physical path: git compares it with GIT_CEILING_DIRECTORIES
MUT="$ROOT/tests/mutations"
WORK="$ROOT/build/mut"
LIMIT="${FS_MUT_LIMIT:-1800}"
JOBS="${FS_MUT_JOBS:-$(nproc)}"
TARGET="${FS_MUT_TARGET:-0}"
DEFAULT_REPEAT="${FS_MUT_REPEAT:-1}"
VEHICLES=normal,brake-lane,brake-ttc-hand,foresight
# git in a copy must not find the working tree's repository above it
export GIT_CEILING_DIRECTORIES="$WORK"

trim() {
    local s="$1"
    s="${s#"${s%%[![:space:]]*}"}"
    s="${s%"${s##*[![:space:]]}"}"
    printf '%s' "$s"
}

# The host tests: the program and its arguments, exactly as "make host-test" runs them (the Makefile; checked
# against its recipe below). E2 (also called H12) is scripts/equiv_host.sh, whose arguments are the vehicles.
host_cmd() {
    case "$1" in
    H1) echo "build/host/test_rng tests/data/h1_rng.txt" ;;
    H2 | H2t) echo "build/host/test_math tests/data/h2_tanh.txt" ;;
    H3) echo "build/host/test_vehicle build/data/h3_vehicle.bin" ;;
    H4) echo "build/host/test_world build/data" ;;
    H5) echo "build/host/test_net build/data/h5_net.bin" ;;
    H6) echo "build/host/test_drive build/data/h6_reflex.bin build/data/h6_scenarios.txt" ;;
    H7) echo "build/host/test_futures build/data/h6_reflex.bin build/data/h6_scenarios.txt" ;;
    H8) echo "build/host/test_fit build/data/h6_reflex.bin" ;;
    H9) echo "build/host/test_tick build/data" ;;
    H10) echo "build/host/test_rules build/data/h10_rules.txt tests/data/scenarios-equiv.txt" ;;
    H11) echo "build/host/test_handover" ;;
    E2 | H12) echo "scripts/equiv_host.sh" ;;
    *) return 1 ;;
    esac
}
is_target() { [[ "$1" =~ ^S[0-9]+$ ]]; }

# ---------------------------------------------------------------- the list
# patch | tests | options | expected line | what
# A defect whose test is not written yet keeps its patch in tests/mutations/not-built/ and its line as a
# comment, "# S<n> not built: not-built/dNN-<name> | tests | options | expected line | what". Such a line is
# never run, but every run names it: a run that would otherwise PASS ends INCOMPLETE while one is there
# (with --host, a line on the VM's tests is left out and named, as the other lines on the VM are).
NAMES=()
NB_NAMES=()
declare -A TESTS OPTS WANT WHAT ENVS ARGS REPEAT NB_WHY NB_TESTS NB_WHAT
MANIFEST_ERR=()
NB_RE='^#[[:space:]]*([A-Z][A-Za-z0-9]*)[[:space:]]+not[[:space:]]+built:[[:space:]]*not-built/(d[0-9]+-[a-z0-9-]+)$'
while IFS='|' read -r f_name f_tests f_opts f_want f_what; do
    f_name=$(trim "$f_name")
    if [[ "$f_name" =~ $NB_RE ]]; then
        nb=${BASH_REMATCH[2]%.patch}
        if [ -n "${NB_WHY[$nb]+x}" ]; then
            MANIFEST_ERR+=("MANIFEST names not-built/$nb twice")
            continue
        fi
        NB_NAMES+=("$nb")
        NB_WHY[$nb]="${BASH_REMATCH[1]} not built"
        NB_TESTS[$nb]=$(trim "${f_tests:-}")
        NB_WHAT[$nb]=$(trim "${f_what:-}")
        continue
    fi
    case "$f_name" in '' | '#'*) continue ;; esac
    if [ -n "${TESTS[$f_name]+x}" ]; then
        MANIFEST_ERR+=("MANIFEST names $f_name twice")
        continue
    fi
    NAMES+=("$f_name")
    TESTS[$f_name]=$(trim "${f_tests:-}")
    OPTS[$f_name]=$(trim "${f_opts:-}")
    WANT[$f_name]=$(trim "${f_want:-}")
    WHAT[$f_name]=$(trim "${f_what:-}")
done <"$MUT/MANIFEST"

# parse_line <name>: checks the line's tests and reads its options into ENVS, ARGS[name/test] and REPEAT
parse_line() {
    local name="$1" part t w rest
    local -a tests parts words
    read -r -a tests <<<"${TESTS[$name]}"
    [ ${#tests[@]} -gt 0 ] || { echo "$name: no tests"; return 1; }
    for t in "${tests[@]}"; do
        host_cmd "$t" >/dev/null || is_target "$t" || { echo "$name: no test named $t"; return 1; }
        if is_target "$t"; then
            local nn
            nn=$(printf '%02d' "$((10#${t#S}))")
            [ "$(cd "$ROOT/tests/target" && ls s"$nn"_*.sh 2>/dev/null | grep -c .)" -eq 1 ] \
                || { echo "$name: $t is not one script tests/target/s${nn}_*.sh"; return 1; }
        fi
    done
    [ -n "${WANT[$name]}" ] || { echo "$name: no expected line"; return 1; }
    ENVS[$name]=""
    REPEAT[$name]="$DEFAULT_REPEAT"
    IFS=';' read -r -a parts <<<"${OPTS[$name]}"
    for part in "${parts[@]}"; do
        part=$(trim "$part")
        [ -n "$part" ] || continue
        t=""
        if [[ "$part" =~ ^([A-Z][0-9]+t?):(.*)$ ]]; then
            t=${BASH_REMATCH[1]}
            part=${BASH_REMATCH[2]}
            [[ " ${tests[*]} " == *" $t "* ]] || { echo "$name: options for $t, which the line does not name"; return 1; }
        fi
        rest=""
        read -r -a words <<<"$part"
        for w in "${words[@]}"; do
            if [[ "$w" =~ ^[A-Z_][A-Z0-9_]*= ]]; then
                ENVS[$name]+=" $w"
            elif [[ "$w" =~ ^repeat=([1-9][0-9]*)$ ]]; then
                REPEAT[$name]=${BASH_REMATCH[1]}
            else
                rest+=" $w"
            fi
        done
        if [ -n "$rest" ]; then
            if [ -z "$t" ]; then
                [ ${#tests[@]} -eq 1 ] || { echo "$name: arguments '$(trim "$rest")' name no test, and the line has ${#tests[@]}"; return 1; }
                t=${tests[0]}
            fi
            is_target "$t" && { echo "$name: $t takes no arguments (options for the VM's tests are NAME=value)"; return 1; }
            ARGS["$name/$t"]+="$rest"
        fi
    done
    ENVS[$name]=$(trim "${ENVS[$name]}")
    [[ "${REPEAT[$name]}" =~ ^[1-9][0-9]*$ ]] || { echo "$name: FS_MUT_REPEAT must be a number from 1"; return 1; }
}
needs_vm() {
    local t
    for t in ${TESTS[$1]:-${NB_TESTS[$1]:-}}; do is_target "$t" && return 0; done
    return 1
}
for nb in "${NB_NAMES[@]}"; do
    [ -z "${TESTS[$nb]+x}" ] || MANIFEST_ERR+=("MANIFEST names $nb both as a patch and as not built")
    [ -n "${NB_TESTS[$nb]}" ] || MANIFEST_ERR+=("MANIFEST's not-built line for $nb names no tests")
done

# ---------------------------------------------------------------- what to run
HOST_ONLY=0
ARGV=()
for a in "$@"; do
    case "$a" in
    --host) HOST_ONLY=1 ;;
    -*) echo "usage: scripts/run_mutation_tests.sh [--host] [patch ...]" >&2; exit 1 ;;
    *) ARGV+=("${a%.patch}") ;;
    esac
done
SELECTED=()
SEL_NB=()                              # the not-built lines this run names (all of them when it runs every line)
if [ ${#ARGV[@]} -gt 0 ]; then
    for name in "${ARGV[@]}"; do
        if [ -n "${NB_WHY[$name]+x}" ]; then
            MANIFEST_ERR+=("$name is not built (${NB_WHY[$name]}): its line in tests/mutations/MANIFEST is a comment until its test is written")
            continue
        fi
        [ -n "${TESTS[$name]+x}" ] || MANIFEST_ERR+=("no patch named $name in tests/mutations/MANIFEST")
        SELECTED+=("$name")
    done
else
    SELECTED=("${NAMES[@]}")
    SEL_NB=("${NB_NAMES[@]}")
fi
RUN_VM=0
for name in "${SELECTED[@]}"; do
    [ -n "${TESTS[$name]+x}" ] || continue
    if needs_vm "$name"; then
        [ "$HOST_ONLY" = 1 ] && [ ${#ARGV[@]} -gt 0 ] && MANIFEST_ERR+=("$name needs the VM, and --host runs only the host's lines")
        [ "$HOST_ONLY" = 0 ] && [ "$TARGET" = 1 ] && RUN_VM=1
    fi
done

mkdir -p "$ROOT/reports" "$WORK" || exit 1
# one mutation test at a time in this tree: they share build/mut/
exec 9>"$WORK/.lock"
flock -n 9 || { echo "another mutation test is running in this tree (build/mut/.lock)" >&2; exit 1; }
REPORT="$ROOT/reports/mutation-tests-$(date -u +%Y%m%d)${FS_REPORT_TAG:+-$FS_REPORT_TAG}.txt"
if [ "$RUN_VM" = 1 ] && [ ${#MANIFEST_ERR[@]} -eq 0 ]; then
    # shellcheck disable=SC1091
    . "$ROOT/scripts/env.sh" || exit 1
    # the copies' scripts (run_target_tests.sh, deploy.sh) run under this lock (FS_LOCK_TOKEN)
    fs_lock_vm "make mutation-test $*" || exit 1
fi

# ---------------------------------------------------------------- the copies
# copy_tree <dir>: the working tree as it is now, without build output and without what git ignores; of
# build/, the reference's traces (a link) and the unchanged host build's digests
copy_tree() {
    local dir="$1"
    case "$dir" in "$WORK"/?*) ;; *) echo "copy_tree: $dir is not under $WORK" >&2; return 1 ;; esac
    rm -rf "$dir" && mkdir -p "$dir/build" || return 1
    (cd "$ROOT" && git ls-files -co --exclude-standard -z | tar -cf - --ignore-failed-read --null -T - 2>/dev/null) \
        | tar -xf - -C "$dir" || return 1
    if [ -e "$ROOT/build/data" ]; then
        ln -s "$(readlink -f "$ROOT/build/data")" "$dir/build/data" || return 1
    fi
    if [ -f "$ROOT/build/equiv-host.txt" ]; then
        cp "$ROOT/build/equiv-host.txt" "$dir/build/" || return 1
    fi
    [ -f "$dir/Makefile" ]
}

# apply_patch <dir> <patch>: applies it to the copy and checks that every file it names has changed
apply_patch() {
    local dir="$1" patch="$2" f
    (cd "$dir" && git apply --whitespace=nowarn "$patch") || return 1
    while read -r f; do
        if cmp -s "$ROOT/$f" "$dir/$f"; then
            echo "$f is unchanged after the patch"
            return 1
        fi
    done < <(sed -n 's|^+++ b/\([^[:space:]]*\).*|\1|p' "$patch")
}

# build_for <dir> <log> <tests...>: makes in the copy what the tests need
build_for() {
    local dir="$1" log="$2" t cmd
    shift 2
    local -a targets=()
    for t in "$@"; do
        if is_target "$t"; then
            targets+=(all)
        elif [ "$t" = E2 ] || [ "$t" = H12 ]; then
            targets+=(build/host/fs_equiv)
        else
            cmd=$(host_cmd "$t")
            targets+=("${cmd%% *}")
        fi
    done
    mapfile -t targets < <(printf '%s\n' "${targets[@]}" | sort -u)
    make --no-print-directory -C "$dir" -j"$JOBS" "${targets[@]}" >"$log" 2>&1
}

# run_test <dir> <name> <test> <log>: runs one test of the line in the copy and appends its output to the log;
# the status is the test's, or 124 if it did not finish in time
run_test() {
    local dir="$1" name="$2" t="$3" log="$4" rc st nn
    local -a env_words=() args=() cmd=()
    read -r -a env_words <<<"${ENVS[$name]:-}"
    read -r -a args <<<"${ARGS[$name/$t]:-}"
    if is_target "$t"; then
        nn=$(printf '%02d' "$((10#${t#S}))")
        st=$(cd "$dir/tests/target" && ls s"$nn"_*.sh 2>/dev/null)
        if [ "$(printf '%s\n' "$st" | grep -c .)" -ne 1 ]; then
            echo "== $t: no single tests/target/s${nn}_*.sh" >>"$log"
            return 2
        fi
        st=${st%.sh}
        TOUCHED_VM=1
        echo "== $t: scripts/run_target_tests.sh $st${ENVS[$name]:+   FS_TEST_ENV=\"${ENVS[$name]}\"}" >>"$log"
        (cd "$dir" && FS_TEST_ENV="${ENVS[$name]:-}" FS_REPORT_TAG="mutation-wip" \
            timeout -k 30 "$LIMIT" scripts/run_target_tests.sh "$st") </dev/null >>"$log" 2>&1
        rc=$?
    else
        read -r -a cmd <<<"$(host_cmd "$t")"
        if [ "$t" = E2 ] || [ "$t" = H12 ]; then
            # the mutant's digests go to a file of their own: build/equiv-host.txt stays the unchanged build's
            [ ${#args[@]} -gt 0 ] || args=("$VEHICLES")
            args+=(build/equiv-host-mutation.txt)
        fi
        echo "== $t: ${env_words[*]}${env_words[*]:+ }${cmd[*]}${args[*]:+ ${args[*]}}" >>"$log"
        (cd "$dir" && env ${env_words[@]+"${env_words[@]}"} timeout -k 30 "$LIMIT" "${cmd[@]}" ${args[@]+"${args[@]}"}) \
            </dev/null >>"$log" 2>&1
        rc=$?
    fi
    [ $rc -eq 137 ] && rc=124
    echo "== $t: status $rc" >>"$log"
    return $rc
}

# section <log> <test>: the part of the log the test wrote (its first run in that log)
section() {
    awk -v t="$2" 'index($0, "== " t ": status ") == 1 { if (on) exit } on { print } index($0, "== " t ": ") == 1 { on = 1 }' "$1"
}

# what_test_said <log> <test>: the test's own summary line; for a test that a sanitizer stopped before it
# could print one, the sanitizer's summary
what_test_said() {
    local said
    said=$(section "$1" "$2" | grep -E -m1 '^[a-z_]+ \(H[0-9]+t?\): [0-9]+ checks, [0-9]+ failed$|^E2 \(host\): |^  FAIL  s[0-9]+|^TARGET TESTS FAIL|^ALL PASS$')
    [ -n "$said" ] || said=$(section "$1" "$2" | grep -E -m1 '^SUMMARY: [A-Za-z]+Sanitizer: ')
    [ -z "$said" ] || printf '%s\n' "$said" | cut -c1-160
}

# redeploy: with FS_MUT_TARGET=1, the VM is left with the unchanged code, as "make target-test" leaves it
TOUCHED_VM=0
REDEPLOYED=0
redeploy() {
    [ "$REDEPLOYED" = 0 ] || return 0
    REDEPLOYED=1
    echo "== the unchanged code is deployed again =="
    if [ -f "$WORK/_unchanged/Makefile" ] && (cd "$WORK/_unchanged" \
        && make --no-print-directory -j"$JOBS" all >"$WORK/_unchanged.restore.log" 2>&1 && scripts/deploy.sh >/dev/null); then
        echo "done"
        return 0
    fi
    echo "MUTATION TEST FAIL: could not build and deploy the unchanged code again (build/mut/_unchanged.restore.log)"
    return 1
}

# ---------------------------------------------------------------- the run
run() {
    local name n t key rc failed=0 n_caught=0 n_not=0 n_skip=0 n_left=0 i desc
    local -a run_names=() keys=()
    local -A base_log
    echo "== build =="
    gcc --version | head -1
    if [ -n "$(git -C "$ROOT" status --porcelain -- . ':!reports' 2>/dev/null)" ]; then
        echo "commit: $(git -C "$ROOT" rev-parse --short HEAD 2>/dev/null) with uncommitted changes"
    else
        echo "commit: $(git -C "$ROOT" rev-parse --short HEAD 2>/dev/null)"
    fi

    # The list must be readable, and the patches and the list must match one to one.
    if [ ${#MANIFEST_ERR[@]} -gt 0 ]; then
        printf 'MUTATION TEST FAIL: %s\n' "${MANIFEST_ERR[@]}"
        return 1
    fi
    for f in "$MUT"/*.patch; do
        [ -e "$f" ] || continue
        name=$(basename "$f" .patch)
        [ -n "${TESTS[$name]+x}" ] || { echo "MUTATION TEST FAIL: $name.patch has no line in tests/mutations/MANIFEST"; return 1; }
    done
    for name in "${NAMES[@]}"; do
        [ -f "$MUT/$name.patch" ] || { echo "MUTATION TEST FAIL: tests/mutations/MANIFEST names $name, and there is no $name.patch"; return 1; }
        parse_line "$name" >"$WORK/manifest.err" || { echo "MUTATION TEST FAIL: tests/mutations/MANIFEST: $(cat "$WORK/manifest.err")"; return 1; }
    done
    # the same for the defects not built: one patch in not-built/ for each "not built" line, and none elsewhere
    for f in "$MUT"/not-built/*.patch; do
        [ -e "$f" ] || continue
        name=$(basename "$f" .patch)
        [ -n "${NB_WHY[$name]+x}" ] || { echo "MUTATION TEST FAIL: not-built/$name.patch has no line '# <test> not built: not-built/$name | ...' in tests/mutations/MANIFEST"; return 1; }
    done
    for name in "${NB_NAMES[@]}"; do
        [ -f "$MUT/not-built/$name.patch" ] || { echo "MUTATION TEST FAIL: tests/mutations/MANIFEST names not-built/$name, and there is no not-built/$name.patch"; return 1; }
        [ ! -e "$MUT/$name.patch" ] || { echo "MUTATION TEST FAIL: $name.patch is in tests/mutations/ and its MANIFEST line says not built"; return 1; }
    done
    [ ${#SELECTED[@]} -gt 0 ] || { echo "MUTATION TEST FAIL: tests/mutations/MANIFEST names no patch"; return 1; }

    # The lines this run runs; the others are said to be skipped (or, with --host, left out). The lines not built
    # are named too: with --host those on the VM's tests are left out, the others make the run INCOMPLETE.
    local -a left=() nb_run=()
    for name in "${SELECTED[@]}"; do
        if needs_vm "$name" && [ "$HOST_ONLY" = 1 ]; then
            n_left=$((n_left + 1))
            left+=("$name")
        elif needs_vm "$name" && [ "$TARGET" != 1 ]; then
            n_skip=$((n_skip + 1))
        else
            run_names+=("$name")
        fi
    done
    for name in "${SEL_NB[@]}"; do
        if needs_vm "$name" && [ "$HOST_ONLY" = 1 ]; then
            n_left=$((n_left + 1))
            left+=("$name (${NB_WHY[$name]})")
        else
            nb_run+=("$name")
        fi
    done
    echo "patches: ${#run_names[@]} to run$([ $n_skip -gt 0 ] && echo ", $n_skip skipped (they need the VM)")$([ ${#nb_run[@]} -gt 0 ] && echo ", ${#nb_run[@]} not built (their tests are not written)")$([ $n_left -gt 0 ] && echo ", $n_left left out (--host: their tests run on the VM)")"
    [ $n_left -eq 0 ] || echo "left out: $(printf '%s, ' "${left[@]}" | sed 's/, $//')"

    echo "== the unchanged code: the tests aimed at the defects must pass (build/mut/_unchanged) =="
    copy_tree "$WORK/_unchanged" || { echo "MUTATION TEST FAIL: cannot copy the tree"; return 1; }
    (cd "$WORK/_unchanged" && sha256sum --quiet -c tests/data/build-data.sha256) >"$WORK/_unchanged.data.log" 2>&1 \
        || { cat "$WORK/_unchanged.data.log"; echo "MUTATION TEST FAIL: build/data is not the reference's traces the tests were written for (tests/data/build-data.sha256)"; return 1; }
    # this script's commands must be the ones make host-test runs
    local recipe
    recipe=$(make --no-print-directory -n -C "$WORK/_unchanged" host-test 2>/dev/null | sed -e ':a' -e '/\\$/{N;s/\\\n//;ba' -e '}' \
        | grep 'scripts/host_tests.sh' | tr -s ' \t' '  ')
    for t in H1 H2 H3 H4 H5 H6 H7 H8 H9 H10 H11; do
        [[ "$recipe --" == *"-- $(host_cmd "$t") --"* ]] || {
            echo "MUTATION TEST FAIL: scripts/run_mutation_tests.sh runs $t as '$(host_cmd "$t")', and make host-test does not"
            return 1
        }
    done
    for name in "${run_names[@]}"; do
        for t in ${TESTS[$name]}; do
            key="$t|${ARGS[$name/$t]:-}|${ENVS[$name]}"
            [ -n "${base_log[$key]+x}" ] && continue
            base_log[$key]=""
            keys+=("$key")
        done
    done
    if [ ${#keys[@]} -gt 0 ]; then
        # shellcheck disable=SC2046
        build_for "$WORK/_unchanged" "$WORK/_unchanged.build.log" $(printf '%s\n' "${keys[@]}" | cut -d'|' -f1) || {
            tail -20 "$WORK/_unchanged.build.log"
            echo "MUTATION TEST FAIL: the unchanged code does not build"
            return 1
        }
    fi
    i=0
    for key in "${keys[@]}"; do
        local t_name="${key%%|*}" by r reps=1
        desc=$(trim "$(printf '%s' "${key#*|}" | tr '|' ' ')")
        name=""
        # the line that brought this test in, for its arguments and environment; the most repeats of any
        for n in "${run_names[@]}"; do
            [[ " ${TESTS[$n]} " == *" $t_name "* ]] && [ "$t_name|${ARGS[$n/$t_name]:-}|${ENVS[$n]}" = "$key" ] || continue
            [ -n "$name" ] || name=$n
            [ "${REPEAT[$n]}" -gt "$reps" ] && reps=${REPEAT[$n]}
        done
        i=$((i + 1))
        base_log[$key]="$WORK/_unchanged.run$i.log"
        : >"${base_log[$key]}"
        for r in $(seq 1 "$reps"); do
            run_test "$WORK/_unchanged" "$name" "$t_name" "${base_log[$key]}"
            rc=$?
            by=$(what_test_said "${base_log[$key]}" "$t_name")
            if [ $rc -ne 0 ]; then
                tail -30 "${base_log[$key]}"
                echo "MUTATION TEST FAIL: $t_name${desc:+ ($desc)} does not pass on the unchanged code ($([ $rc -eq 124 ] \
                    && echo "not finished after $LIMIT s: FS_MUT_LIMIT" || echo "status $rc")$([ "$reps" -gt 1 ] && echo ", run $r of $reps"))"
                return 1
            fi
        done
        echo "  pass  $t_name${desc:+ ($desc)}$([ "$reps" -gt 1 ] && echo ", $reps runs"): ${by:-status 0}"
    done
    # the expected line of each defect must not be in the unchanged code's output
    for name in "${run_names[@]}"; do
        for t in ${TESTS[$name]}; do
            key="$t|${ARGS[$name/$t]:-}|${ENVS[$name]}"
            if grep -E -q -e "${WANT[$name]}" "${base_log[$key]}"; then
                echo "MUTATION TEST FAIL: $name: the unchanged code's output of $t has a line matching '${WANT[$name]}':"
                grep -E -m3 -e "${WANT[$name]}" "${base_log[$key]}" | sed 's/^/  | /'
                echo "  so that line shows nothing; MANIFEST must ask for a line that only a failure prints"
                return 1
            fi
        done
    done

    echo "== the defects, one at a time, each in build/mut/<patch> =="
    for name in "${SELECTED[@]}"; do
        local dir="$WORK/$name" verdict="" line="" t0 secs r reps ftests="" out=""
        needs_vm "$name" && [ "$HOST_ONLY" = 1 ] && continue
        if needs_vm "$name" && [ "$TARGET" != 1 ]; then
            echo "  skipped     $name: needs the VM: run with FS_MUT_TARGET=1"
            RESULTS+=("$(printf '  %-11s %-34s %s' skipped "$name" "${WHAT[$name]}")")
            continue
        fi
        t0=$(date +%s)
        reps=${REPEAT[$name]}
        rm -f "$WORK/$name".{apply,build,run}.log
        if ! copy_tree "$dir"; then
            echo "MUTATION TEST FAIL: cannot copy the tree"
            return 1
        elif ! apply_patch "$dir" "$MUT/$name.patch" >"$WORK/$name.apply.log" 2>&1; then
            verdict="DOES NOT APPLY: the code has changed under the patch; make it again (tests/mutations/make-patches.py)"
            out=$(sed 's/^/      | /' "$WORK/$name.apply.log")
        elif ! build_for "$dir" "$WORK/$name.build.log" ${TESTS[$name]}; then
            verdict="DOES NOT BUILD: the code with the patch is not a program, so no test was run"
            out=$(grep -E -m5 ': (fatal )?error:|\*\*\* ' "$WORK/$name.build.log" | cut -c1-200 | sed 's/^/      | /')
        else
            : >"$WORK/$name.run.log"
            for r in $(seq 1 "$reps"); do
                local rlog="$WORK/$name.run$r.tmp" timed=() failed_t=() mute=()
                : >"$rlog"
                for t in ${TESTS[$name]}; do
                    run_test "$dir" "$name" "$t" "$rlog"
                    rc=$?
                    if [ $rc -eq 124 ]; then
                        timed+=("$t")
                    elif [ $rc -ne 0 ]; then
                        failed_t+=("$t")
                        # a test on the VM must have failed by its own verdict, not by the deploy or ssh
                        is_target "$t" && ! section "$rlog" "$t" | grep -E -q '^  FAIL  s[0-9]+' && mute+=("$t (status $rc)")
                    fi
                done
                { [ "$reps" -gt 1 ] && echo "======== run $r of $reps"; cat "$rlog"; } >>"$WORK/$name.run.log"
                if [ ${#timed[@]} -gt 0 ]; then
                    verdict="DID NOT FINISH: ${timed[*]} still running after $LIMIT s; a test must fail, not wait for ever"
                elif [ ${#mute[@]} -gt 0 ]; then
                    verdict="NO VERDICT: ${mute[*]} ended without a failed test of its own"
                    out=$(for t in "${mute[@]}"; do section "$rlog" "${t%% *}" | tail -5; done | cut -c1-200 | sed 's/^/      | /')
                elif [ ${#failed_t[@]} -eq 0 ]; then
                    verdict="SURVIVED: every test named for it passed"
                elif ! grep -E -q -e "${WANT[$name]}" "$rlog"; then
                    verdict="CAUGHT, but the output has no line matching '${WANT[$name]}'"
                    out=$(for t in "${failed_t[@]}"; do what_test_said "$rlog" "$t"; done | sed 's/^/      | /')
                fi
                if [ -n "$verdict" ]; then
                    [ "$reps" -gt 1 ] && verdict="run $r of $reps: $verdict"
                    rm -f "$rlog"
                    break
                fi
                if [ "$r" -eq "$reps" ]; then
                    ftests="${failed_t[*]}"
                    by=$(for t in "${failed_t[@]}"; do what_test_said "$rlog" "$t"; done | paste -sd';' | sed 's/;/; /g')
                    line=$(grep -E -m1 -e "${WANT[$name]}" "$rlog" | cut -c1-200)
                fi
                rm -f "$rlog"
            done
        fi
        secs=$(($(date +%s) - t0))
        if [ -z "$verdict" ]; then
            echo "  caught      $name: by $ftests$([ "$reps" -gt 1 ] && echo " in all $reps runs") ($by), with \"$line\" ($secs s)"
            RESULTS+=("$(printf '  %-11s %-34s %s' caught "$name" "${WHAT[$name]}")")
            n_caught=$((n_caught + 1))
        else
            echo "  NOT CAUGHT  $name: $verdict ($secs s)"
            [ -n "$out" ] && echo "$out"
            RESULTS+=("$(printf '  %-11s %-34s %s' 'NOT CAUGHT' "$name" "$verdict")")
            n_not=$((n_not + 1))
            failed=1
        fi
    done

    # The defects whose tests are not written: nothing is run, but each is named, and its patch must still apply.
    local n_nb=0
    for name in "${nb_run[@]}"; do
        if (cd "$WORK/_unchanged" && git apply --check --whitespace=nowarn "$MUT/not-built/$name.patch") >"$WORK/$name.apply.log" 2>&1; then
            echo "  not built   $name: ${NB_WHY[$name]}: no test is aimed at it yet (${NB_TESTS[$name]}); its patch, not-built/$name.patch, applies"
            RESULTS+=("$(printf '  %-11s %-34s %s' 'not built' "$name" "${NB_WHY[$name]}: ${NB_WHAT[$name]}")")
            n_nb=$((n_nb + 1))
        else
            echo "  NOT CAUGHT  $name: ${NB_WHY[$name]}, and not-built/$name.patch DOES NOT APPLY: make it again (tests/mutations/make-patches.py)"
            sed 's/^/      | /' "$WORK/$name.apply.log"
            RESULTS+=("$(printf '  %-11s %-34s %s' 'NOT CAUGHT' "$name" "${NB_WHY[$name]}; not-built/$name.patch DOES NOT APPLY")")
            n_not=$((n_not + 1))
            failed=1
        fi
    done
    # with --host, the lines on the VM's tests are named in the summary too
    for name in "${left[@]}"; do
        RESULTS+=("$(printf '  %-11s %s' 'left out' "$name: its tests run on the VM")")
    done

    if [ "$TOUCHED_VM" = 1 ]; then
        redeploy || failed=1
    fi

    echo "== summary =="
    printf '%s\n' "${RESULTS[@]}"
    echo "$((n_caught + n_not + n_skip + n_nb)) planted defects: $n_caught caught, $n_not not caught, $n_skip skipped (need the VM)$([ $n_nb -gt 0 ] && echo ", $n_nb not built (no test yet)")$([ $n_left -gt 0 ] && echo "; $n_left left out (--host: their tests run on the VM)")"
    if [ $failed -ne 0 ]; then
        echo "== result: FAIL =="
        return 1
    fi
    if [ $n_skip -gt 0 ] || [ $n_nb -gt 0 ]; then
        echo "== result: INCOMPLETE: every defect run was caught$([ $n_skip -gt 0 ] && echo "; $n_skip need the VM (FS_MUT_TARGET=1)")$([ $n_nb -gt 0 ] && echo "; $n_nb not built: $(printf '%s, ' "${nb_run[@]}" | sed 's/, $//')") =="
        return 2
    fi
    echo "ALL $n_caught DEFECTS CAUGHT$([ $n_left -gt 0 ] && echo " (the host's lines; $n_left left out, named above)")"
    echo "== result: PASS =="
    return 0
}

RESULTS=()
{
    echo "Mutation test, $(date -u +%Y-%m-%d)"
    run
    rc=$?
    # a run that stopped early may have left a planted copy's programs on the VM
    if [ "$TOUCHED_VM" = 1 ] && [ "$REDEPLOYED" = 0 ]; then
        redeploy || rc=1
    fi
    exit "$rc"
} 2>&1 | tee "$REPORT"
rc=${PIPESTATUS[0]}
echo "transcript: ${REPORT#"$ROOT"/}"
exit "$rc"
