# Puts the networks beside the program, so that stem separation works as soon as it is installed.
$to = Join-Path $PSScriptRoot '..\build-Release\bin\Models'
New-Item -ItemType Directory -Force $to | Out-Null
$voice = "$env:LOCALAPPDATA\Programs\Ultimate Vocal Remover\models\MDX_Net_Models\UVR-MDX-NET-Inst_HQ_5.onnx"
if (-not (Test-Path "$to\vocals.onnx")) { if (Test-Path $voice) { Copy-Item $voice "$to\vocals.onnx" } else { 'The voice network was not found' } }
# Demucs v4 (Meta, MIT), as converted by StemSplitio: huggingface.co/StemSplitio/htdemucs-onnx, commit d54ed9eb
$four = Join-Path $PSScriptRoot '..\deps\models\htdemucs\htdemucs_fp16weights.onnx'
if (-not (Test-Path "$to\four.onnx")) { if (Test-Path $four) { Copy-Item $four "$to\four.onnx" } else { 'The four-stem network was not found' } }
