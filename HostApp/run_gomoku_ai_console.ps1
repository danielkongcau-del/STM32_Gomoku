$ErrorActionPreference = "Stop"
$env:PYTHONDONTWRITEBYTECODE = "1"

$Root = Split-Path -Parent $MyInvocation.MyCommand.Path
$Panel = Join-Path $Root "tools\gomoku_ai_panel.py"

python $Panel
