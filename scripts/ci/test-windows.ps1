$ErrorActionPreference = 'Stop'
foreach ($suite in @(@('libslic3r','[Nonplanar],[ProcessSync],[ProcessVariants]'),@('fff_print','[Nonplanar],[BackgroundCancellation],[SharedProcess]'))) {
    $name = $suite[0]
    $exe = "build/tests/$name/Release/$($name)_tests.exe"
    $result = "build/test-results-$name.txt"
    & $exe $suite[1] --rng-seed 252 --reporter console --out $result
    $code = $LASTEXITCODE
    Get-Content -LiteralPath $result -Tail 15
    if ($code -ne 0) { throw "$name tests failed ($code)" }
}
