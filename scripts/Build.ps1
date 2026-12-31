# Builds XINPUT1_3.dll. Needs Visual Studio 2022 (the free Build Tools are enough) with "Desktop development with C++".
$ErrorActionPreference = 'Stop'
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) { throw 'Visual Studio 2022 or its Build Tools were not found, see docs\building.md' }
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'Visual Studio is there, but without "Desktop development with C++", see docs\building.md' }

# The game is 32 bit, so this needs the compiler for x86
$env:PATH = "$(Split-Path $vswhere);$env:PATH"
cmd /c "`"$vs\VC\Auxiliary\Build\vcvarsamd64_x86.bat`" >nul && set" | ForEach-Object {
    if ($_ -match '^([^=]+)=(.*)$') { Set-Item -Path "env:$($Matches[1])" -Value $Matches[2] }
}
$vcpkg = "$vs\VC\vcpkg", $env:VCPKG_INSTALLATION_ROOT | Where-Object { $_ -and (Test-Path "$_\scripts\buildsystems\vcpkg.cmake") } | Select-Object -First 1
if (-not $vcpkg) { throw 'vcpkg is missing, add it in the Visual Studio Installer, see docs\building.md' }
$env:VCPKG_ROOT = $vcpkg
$cmake = "$vs\Common7\IDE\CommonExtensions\Microsoft\CMake"
$env:PATH = "$cmake\CMake\bin;$cmake\Ninja;$env:PATH"

$root = Split-Path $PSScriptRoot
Push-Location $root
try {
    cmake --preset release
    if ($LASTEXITCODE) { throw 'configure failed' }
    cmake --build --preset release
    if ($LASTEXITCODE) { throw 'build failed' }
} finally { Pop-Location }

$dll = Get-Item "$root\build\bin\XINPUT1_3.dll"
''
"Done: $($dll.FullName)"
"SHA-256: $((Get-FileHash $dll).Hash.ToLower())"
