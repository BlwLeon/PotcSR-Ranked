# Builds the release and packs it for players: dist\PotcSR-<version>.zip with the DLL, a README and the licences.
# Players copy the DLL into the game folder themselves. Nothing is published.
# A release on GitHub needs the tag v<version> and two files: the zip for players and dist\XINPUT1_3.dll for the updater of the mod.
# It must not be marked as a pre-release, the updater does not see those.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
& (Join-Path $PSScriptRoot 'Build.ps1')
if ((Get-Content (Join-Path $root 'CMakeLists.txt') -Raw) -notmatch 'POTCSR_VERSION_NAME "([^"]+)"') { throw 'no version' }
$version = $Matches[1]
$dist = Join-Path $root 'dist'
$stage = Join-Path $dist "PotcSR-$version"
if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage -Recurse }
New-Item -ItemType Directory -Force $stage | Out-Null
Copy-Item (Join-Path $root 'build\bin\XINPUT1_3.dll') $stage
$text = [IO.File]::ReadAllText((Join-Path $root 'package\README.txt')).Replace('@VERSION@', $version)
[IO.File]::WriteAllText((Join-Path $stage 'README.txt'), $text, (New-Object Text.UTF8Encoding $true))

$licences = foreach ($name in 'imgui', 'minhook', 'nlohmann-json') {
    "==== $name ====`r`n" + [IO.File]::ReadAllText((Join-Path $root "build\vcpkg_installed\x86-windows-static\share\$name\copyright"))
}
$licences += "==== GameNetworkingSockets (headers) ====`r`n" + [IO.File]::ReadAllText((Join-Path $root 'third_party\gamenetworkingsockets\LICENSE'))
[IO.File]::WriteAllText((Join-Path $stage 'LICENSES.txt'), ($licences -join "`r`n`r`n"))

$zip = "$stage.zip"
Compress-Archive -Path $stage -DestinationPath $zip -Force
Copy-Item (Join-Path $stage 'XINPUT1_3.dll') $dist -Force
"$zip  $((Get-Item $zip).Length) bytes"
