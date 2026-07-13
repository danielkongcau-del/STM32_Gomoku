$ErrorActionPreference = "Stop"

$ProjectRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
$ElfPath = Join-Path $ProjectRoot "Debug\ATK_GOMOKU.elf"
$CubeIdeRoot = "D:\STM32CubeIDE\STM32CubeIDE_1.18.0\STM32CubeIDE"
$PluginsRoot = Join-Path $CubeIdeRoot "plugins"

if (-not (Test-Path -LiteralPath $ElfPath)) {
    throw "ELF not found: $ElfPath. Build ATK_GOMOKU Debug first."
}

$ProgrammerCli = Get-ChildItem -Path $PluginsRoot -Directory -Filter "com.st.stm32cube.ide.mcu.externaltools.cubeprogrammer.win32_*" |
    Sort-Object Name -Descending |
    ForEach-Object { Join-Path $_.FullName "tools\bin\STM32_Programmer_CLI.exe" } |
    Where-Object { Test-Path -LiteralPath $_ } |
    Select-Object -First 1

if (-not $ProgrammerCli) {
    throw "STM32_Programmer_CLI.exe was not found under: $PluginsRoot"
}

Write-Host "Programming $ElfPath"
& $ProgrammerCli -c port=SWD mode=UR reset=HWrst -w $ElfPath -v -rst
exit $LASTEXITCODE
