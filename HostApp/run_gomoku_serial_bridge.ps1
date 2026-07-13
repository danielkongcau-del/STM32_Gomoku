$ErrorActionPreference = "Stop"
$env:PYTHONDONTWRITEBYTECODE = "1"

$Root = Split-Path -Parent $MyInvocation.MyCommand.Path
$Engine = Join-Path $Root "prebuilt\RAPFI25\pbrain-rapfi_avx2.exe"
$Bridge = Join-Path $Root "tools\gomoku_ai_bridge.py"

python $Bridge --port COM3 --baud 115200 --engine $Engine --size 15 --timeout-turn 1000
