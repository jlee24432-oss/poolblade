param([string]$Target="lb_engine",[string]$Config="Release")
$bt="C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools"
$cm="$bt\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
$nj="$bt\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe"
if(-not $env:VSCMD_VER){ cmd /c "`"$bt\VC\Auxiliary\Build\vcvars64.bat`" >nul && set" | ForEach-Object { if($_ -match '^([^=]+)=(.*)$'){ Set-Item "env:$($matches[1])" $matches[2] } } }
$dir="$PSScriptRoot\build-$Config"
if(-not (Test-Path "$dir\build.ninja")){ & $cm -S $PSScriptRoot -B $dir -G Ninja "-DCMAKE_MAKE_PROGRAM=$nj" "-DCMAKE_BUILD_TYPE=$Config" | Select-Object -Last 6 }
& $cm --build $dir --target $Target | Where-Object { $_ -match 'error|warning|FAILED|ninja' -and $_ -notmatch '^\[.*Building' -and $_ -notmatch '^C:.*cl.exe' } | Select-Object -First 40
"exit $LASTEXITCODE"
