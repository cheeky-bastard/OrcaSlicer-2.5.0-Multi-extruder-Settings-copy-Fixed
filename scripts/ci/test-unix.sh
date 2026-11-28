#!/usr/bin/env bash
set -euo pipefail
build_dir="$1"
run_tests() {
    local name="$1" filter="$2" result="$build_dir/test-results-$1.txt" exe="$build_dir/tests/$1/$1_tests"
    if [ ! -x "$exe" ]; then exe="$build_dir/tests/$name/Release/$name"_tests; fi
    if ! "$exe" "$filter" --rng-seed 252 --reporter console --out "$result"; then
        cat "$result"
        return 1
    fi
    tail -n 5 "$result"
}
selector() {
    local tag result=''
    for tag in "$@"; do
        result+="${result:+,}[$tag]~[Benchmark]~[.]~[NotWorking]"
    done
    printf '%s' "$result"
}
run_tests libslic3r "$(selector Nonplanar ProcessSync ProcessVariants Config PresetCache SketchImport AppConfig PresetImport)"
run_tests fff_print "$(selector Nonplanar BackgroundCancellation SharedProcess MultiFilament Cooling GCodeProcessor SkirtBrim PaintedModifier Print Flow Perimeters RetractionSplit)"
