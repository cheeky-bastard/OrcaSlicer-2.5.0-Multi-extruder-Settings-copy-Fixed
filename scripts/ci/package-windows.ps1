$ErrorActionPreference = 'Stop'
$version = [regex]::Match((Get-Content -Raw version.inc), 'set\(SoftFever_VERSION "([^"]+)"\)').Groups[1].Value
$label = "$version-$($env:GITHUB_SHA.Substring(0,8))"
New-Item -ItemType Directory -Path dist -Force | Out-Null
New-Item -ItemType Directory -Path build/OrcaSlicer/data_dir -Force | Out-Null
Copy-Item -LiteralPath CREDITS.md,NOTICE.md -Destination build/OrcaSlicer
$installer = @(Get-ChildItem -LiteralPath build -Filter 'OrcaSlicer-Nonplanar_Windows_Installer_*_x64.exe')
if ($installer.Count -ne 1) { throw 'Expected exactly one Windows installer' }
Copy-Item -LiteralPath $installer[0].FullName -Destination "dist/OrcaSlicer-Nonplanar-$label-Windows-x64-installer.exe"
Compress-Archive -Path build/OrcaSlicer/* -DestinationPath "dist/OrcaSlicer-Nonplanar-$label-Windows-x64-portable.zip"
