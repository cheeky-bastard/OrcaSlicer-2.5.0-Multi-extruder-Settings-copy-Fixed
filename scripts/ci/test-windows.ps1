$ErrorActionPreference = 'Stop'
foreach ($suite in @(
    @('libslic3r', @('Nonplanar','ProcessSync','ProcessVariants','Config','PresetCache','SketchImport','AppConfig','PresetImport')),
    @('fff_print', @('Nonplanar','BackgroundCancellation','SharedProcess','MultiFilament','Cooling','GCodeProcessor','SkirtBrim','PaintedModifier','Print','Flow','Perimeters','RetractionSplit','HalfHeightWalls','MixedFilament'))
)) {
    $name = $suite[0]
    $exe = "build/tests/$name/Release/$($name)_tests.exe"
    $result = "build/test-results-$name.txt"
    $filter = ($suite[1] | ForEach-Object { "[$_]~[Benchmark]~[.]~[NotWorking]" }) -join ','
    & $exe $filter --rng-seed 252 --reporter console --out $result
    $code = $LASTEXITCODE
    Get-Content -LiteralPath $result -Tail 15
    if ($code -ne 0) { throw "$name tests failed ($code)" }
}
