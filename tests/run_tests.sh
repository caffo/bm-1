#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# BM-1 tests: DSP unit tests, host simulator build, and all scripted scenarios (WAV + PNG output).
set -u
cd "$(dirname "$0")/.."
CC="${CC:-cc}"
B=app/build
OUT=$B/tests
FAIL=0
mkdir -p "$OUT" "$B/scenarios"
run() {
    name="$1"; shift
    if "$@" > "$OUT/$name.log" 2>&1; then
        echo "  ok   $name"
    else
        echo "  FAIL $name (see $OUT/$name.log)"
        tail -20 "$OUT/$name.log" | sed 's/^/       /'
        FAIL=1
        return 1
    fi
}

run bm-dsp-build $CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Wdouble-promotion -Werror -DEN_HOST -Iapp/dsp -Ibase/include \
    -o $OUT/bm_test tests/host/bm_test.c app/dsp/bm.c -lm
# bm_test's suites side by side, one job per core, the longest first: once with no arrangement chosen, and again with
# each chosen for every block, where arr, intros and detours are left out
# because they choose each number themselves. Job "main 0" is bm_test without the suites that run alone
dsp() {
    jobs="arr 0"
    for s in main vocals detours keys intros lead; do
        for k in 0 1 2 3 4 5 6 7 8 9 10 11 12; do
            case $s:$k in detours:[1-9]* | intros:[1-9]*) continue ;; esac
            jobs="$jobs $s $k"
        done
    done
    echo $jobs | xargs -n 2 -P "$(sysctl -n hw.ncpu 2>/dev/null || nproc)" sh -c '"$0" "$1" "$2" > "$0-$1-$2.log" 2>&1' "$OUT/bm_test"
    bad=0
    set -- $jobs
    while [ $# -gt 0 ]; do
        tail -1 "$OUT/bm_test-$1-$2.log" | grep -q '^bm [a-z]*: ok$' || {
            echo "bm_test $1 $2 (see $OUT/bm_test-$1-$2.log):"
            grep '^FAIL' "$OUT/bm_test-$1-$2.log"
            bad=1
        }
        shift 2
    done
    return $bad
}
run bm-dsp dsp
# render cost per preset, in seconds: figures only, because a busy machine doubles them
run bm-bench sh -c "$CC -O2 -ffp-contract=off -std=c99 -DEN_HOST -Iapp/dsp -Ibase/include \
    -o $OUT/bm_bench tests/host/bm_bench.c app/dsp/bm.c && $OUT/bm_bench"
sed 's/^/     /' "$OUT/bm-bench.log"
# a chosen detour's render and cost (tests/host/bm_detour.c): that it builds and renders, a preset's fourth pair and
# another's twelfth, no figure held
run bm-detour sh -c "$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Werror -DEN_HOST -Iapp/dsp -Ibase/include \
    -o $OUT/bm_detour tests/host/bm_detour.c app/dsp/bm.c -lm && $OUT/bm_detour 2 4 > /dev/null && $OUT/bm_detour 0 12 > /dev/null"
run manual python3 tests/manual_test.py
run bm-cost python3 tests/bm_cost_test.py
# the cost's growth (python3 tools/bm_cost.py growth, about eight minutes) runs on demand: see README.md
run host-build sh build.sh --host

for s in tests/scenarios/*.bm; do
    n=$(basename "$s" .bm)
    mkdir -p "$B/scenarios/$n"
    run "scenario-$n" "$B/host/bm_host" "$s" "$B/scenarios/$n"
done

[ $FAIL -eq 0 ] && echo "all tests passed" || echo "TESTS FAILED"
exit $FAIL
