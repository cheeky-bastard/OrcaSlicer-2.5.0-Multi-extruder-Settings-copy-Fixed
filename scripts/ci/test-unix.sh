#!/usr/bin/env bash
set -euo pipefail
build_dir="$1"
run_tests() {
    local name="$1" filter="$2" result="$build_dir/test-results-$1.txt" exe='' candidate
    for candidate in \
        "$build_dir/tests/$name/${name}_tests" \
        "$build_dir/tests/$name/Release/${name}_tests" \
        "$build_dir/tests/$name/${name}_tests.app/Contents/MacOS/${name}_tests" \
        "$build_dir/tests/$name/Release/${name}_tests.app/Contents/MacOS/${name}_tests"; do
        if [ -x "$candidate" ]; then exe="$candidate"; break; fi
    done
    if [ -z "$exe" ]; then
        printf 'Missing executable for %s tests under %s\n' "$name" "$build_dir/tests/$name" >&2
        return 1
    fi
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
run_tests fff_print "$(selector Nonplanar BackgroundCancellation SharedProcess MultiFilament Cooling GCodeProcessor SkirtBrim PaintedModifier Print Flow Perimeters RetractionSplit HalfHeightWalls MixedFilament)"
