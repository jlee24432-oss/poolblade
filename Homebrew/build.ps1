param([string]$Target="all")
# Builds Loopblade's copies of the Homebrew plug-ins, then puts them in Loopblade's Homebrew folder (never Program Files).
$bt="C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools"
$cm="$bt\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
$nj="$bt\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe"
if(-not $env:VSCMD_VER){ cmd /c "`"$bt\VC\Auxiliary\Build\vcvars64.bat`" >nul && set" | ForEach-Object { if($_ -match '^([^=]+)=(.*)$'){ Set-Item "env:$($matches[1])" $matches[2] } } }
$dir="$PSScriptRoot\build"
if(-not (Test-Path "$dir\build.ninja")){ & $cm -S $PSScriptRoot -B $dir -G Ninja "-DCMAKE_MAKE_PROGRAM=$nj" "-DCMAKE_BUILD_TYPE=Release" | Select-Object -Last 6 }
& $cm --build $dir --target $Target | Where-Object { $_ -match 'error|warning C|FAILED' } | Select-Object -First 40
"exit $LASTEXITCODE"
