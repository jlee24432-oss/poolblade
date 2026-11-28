# Makes the test build to give friends, in dist\:
#   Loopblade-<version>-test\               what is installed: the program without ASIO, the Homebrew plug-ins without the
#                                           stem network, the readme, the licence, the notices, and the source
#   Loopblade-<version>-test-windows.zip    the same, to unpack and run
#   LoopbladeSetup-<version>-test.exe       the same as a setup (Inno Setup, for the Windows user alone)
#   symbols\                                this build's Loopblade.pdb, kept here only, to read friends' crash dumps with
# The source comes from the last commit, so commit first. Usage: tools\make-friends.ps1 [-SkipBuild]
param([switch]$SkipBuild)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$git = 'C:\Program Files\Git\cmd\git.exe'
$iscc = Join-Path $env:LOCALAPPDATA 'Programs\Inno Setup 7\ISCC.exe'
Add-Type -AssemblyName System.IO.Compression.FileSystem

# ---- the source has to be what was built
if (& $git -C $root status --porcelain) { throw 'There are changes not committed: the source in the package comes from the last commit, so commit first' }
$version = ([regex]::Match((Get-Content "$root\CMakeLists.txt" -Raw), 'project\(Loopblade VERSION ([0-9.]+)')).Groups[1].Value
$build = "$root\build-Friends"

# ---- the program, without ASIO
if (-not $SkipBuild) {
    $bt = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools'
    $cm = "$bt\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
    $nj = "$bt\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe"
    if (-not $env:VSCMD_VER) { cmd /c "`"$bt\VC\Auxiliary\Build\vcvars64.bat`" >nul && set" | ForEach-Object { if ($_ -match '^([^=]+)=(.*)$') { Set-Item "env:$($matches[1])" $matches[2] } } }
    if (-not (Test-Path "$build\build.ninja")) { & $cm -S $root -B $build -G Ninja "-DCMAKE_MAKE_PROGRAM=$nj" -DCMAKE_BUILD_TYPE=Release -DLB_WITH_ASIO=OFF | Select-Object -Last 3 }
    & $cm --build $build --target Loopblade | Where-Object { $_ -match 'error|warning C|FAILED' }
    if ($LASTEXITCODE -ne 0) { throw 'The build failed' }
}
if ((Select-String -Path "$build\build.ninja" -SimpleMatch 'JUCE_ASIO=1' -List)) { throw 'build-Friends has ASIO in it: configure it with -DLB_WITH_ASIO=OFF' }

# ---- what is installed
$name = "Loopblade-$version-test"
$dist = "$root\dist"
$stage = "$dist\$name"
if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
New-Item -ItemType Directory "$stage\Source" -Force | Out-Null
Copy-Item "$build\bin\Loopblade.exe" $stage
Copy-Item "$root\build-Release\bin\Homebrew" "$stage\Homebrew" -Recurse
# the stem network SCRAPCAT carries: its licence for passing on was not checked
Get-ChildItem "$stage\Homebrew" -Recurse -File -Filter 'stems.bin' | Remove-Item -Force
Copy-Item "$root\tools\friends\README-FIRST.txt", "$root\tools\friends\NOTICE.txt", "$root\LICENSE.txt" $stage
& $git -C $root archive --format=zip --prefix=Loopblade/ -o "$stage\Source\Loopblade-source.zip" HEAD
if ($LASTEXITCODE -ne 0) { throw 'git archive failed' }
[IO.Compression.ZipFile]::CreateFromDirectory((Resolve-Path "$root\..\KO133\deps\JUCE-8.0.4").Path, "$stage\Source\JUCE-8.0.4-source.zip", [IO.Compression.CompressionLevel]::Optimal, $true)

# ---- kept here: the symbols that match this very program
New-Item -ItemType Directory "$dist\symbols\$name" -Force | Out-Null
Copy-Item "$build\bin\Loopblade.pdb", "$build\bin\Loopblade.exe" "$dist\symbols\$name" -Force

# ---- the zip and the setup
$zip = "$dist\$name-windows.zip"
if (Test-Path $zip) { Remove-Item $zip -Force }
[IO.Compression.ZipFile]::CreateFromDirectory($stage, $zip, [IO.Compression.CompressionLevel]::Optimal, $true)
if (Test-Path $iscc) {
    & $iscc /Q "/DStage=$stage" "/DOut=$dist" "/DAppVersion=$version" "$root\tools\friends\LoopbladeSetup.iss"
    if ($LASTEXITCODE -ne 0) { throw 'Inno Setup failed' }
} else { Write-Host 'Inno Setup is not installed: only the zip was made' }
Get-ChildItem $dist -File | Select-Object Name, @{ n = 'MB'; e = { [math]::Round($_.Length / 1MB, 1) } } | Format-Table -AutoSize
