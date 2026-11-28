# Puts Loopblade's own copies of the seven Homebrew plug-ins beside Loopblade, so they are part of the program.
# They are built from Homebrew\ with Homebrew\build.ps1. The plug-ins installed for Live are never touched; with
# -Installed this copies those instead, as before Loopblade had copies of its own. A plug-in that a running Loopblade
# holds open cannot be replaced: it is named, and the rest are copied.
param([string[]]$Bins = @("$PSScriptRoot\..\build-Release\bin"), [switch]$Installed)
$built = "$PSScriptRoot\..\Homebrew\build"
$where = [ordered]@{
    "AC3D"     = "$built\KO133\Acid3_artefacts\Release\VST3\AC3D.vst3"
    "BEAT-8"   = "$built\KO133\Beat8_artefacts\Release\VST3\BEAT-8.vst3"
    "GRAIN-6"  = "$built\KO133\Grain6_artefacts\Release\VST3\GRAIN-6.vst3"
    "PUNCH-12" = "$built\KO133\Punch12_artefacts\Release\VST3\PUNCH-12.vst3"
    "SCRAPCAT" = "$built\ScrapCat\ScrapCat_artefacts\Release\VST3\SCRAPCAT.vst3"
    "TRIVET"   = "$built\Trivet\Trivet_artefacts\Release\VST3\TRIVET.vst3"
    "VOICE-4"  = "$built\KO133\Voice4_artefacts\Release\VST3\VOICE-4.vst3"
}
foreach ($bin in $Bins) {
    foreach ($n in $where.Keys) {
        $src = if ($Installed) { "C:\Program Files\Common Files\VST3\$n.vst3" } else { $where[$n] }
        if (-not (Test-Path $src)) { "missing: $n ($src)"; continue }
        $src = (Resolve-Path $src).Path
        $dst = Join-Path $bin "Homebrew\$n.vst3"
        $held = $false
        Get-ChildItem $src -Recurse -File | Where-Object { $_.Name -notmatch '\.old' } | ForEach-Object {
            $to = Join-Path $dst $_.FullName.Substring($src.Length + 1)
            New-Item -ItemType Directory -Force (Split-Path $to) | Out-Null
            try { Copy-Item $_.FullName $to -Force -ErrorAction Stop } catch { $held = $true }
        }
        if ($held) { "in use, not replaced: $n (close Loopblade and run this again)" }
    }
    "{0}: {1:n0} MB" -f $bin, ((Get-ChildItem "$bin\Homebrew" -Recurse -File | Measure-Object Length -Sum).Sum / 1MB)
}
