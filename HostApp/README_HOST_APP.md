# ATK_GOMOKU Host App

This folder contains the PC-side Gomoku AI console, serial bridge, and Rapfi
engine assets used by the `ATK_GOMOKU` STM32 firmware.

## Current Layout

- `prebuilt/RAPFI25/`: working Rapfi 2025 Gomocup package.
- `prebuilt/RAPFI25/pbrain-rapfi_avx2.exe`: selected engine for this PC.
- `rapfi-master/`: Rapfi source package for reference or future rebuilds.
- `tools/gomoku_ai_panel.py`: desktop GUI for the board, serial link, and AI.
- `tools/gomoku_ai_bridge.py`: command-line serial bridge between STM32 and Rapfi.

## STM32 Serial Protocol

All messages are ASCII lines ending with `\n` or `\r\n`.

STM32 to PC:

```text
NEW
BEGIN
MOVE 7 7
ACK 7 7
ACK AI 7 7
ACK AI_FIRST
PING
```

PC to STM32:

```text
READY
BUSY
NEW
HUMAN 7 7
AI 7 7
PING
PONG
ERR reason
```

Coordinates are zero-based for a 15x15 board.

`HUMAN x y` mirrors a PC-side human move onto the LCD. `AI x y` mirrors the
Rapfi move. `NEW` clears the LCD board and starts a fresh game. The GUI sends
quiet `READY` or `BUSY` status heartbeats after connecting so the board can
self-correct the LED state if a transient serial line is missed.

## Run

Install the Python serial dependency once:

```powershell
python -m pip install -r .\HostApp\requirements.txt
```

Launch the desktop AI console:

```powershell
powershell -ExecutionPolicy Bypass -File .\HostApp\run_gomoku_ai_console.ps1
```

For a double-click launch, use the project-root batch file:

```text
run_gomoku_ai_console.bat
```

The panel auto-detects the ST-LINK Virtual COM Port and opens it by default.
Close ATK-XCOM before running the bridge, because only one program can open the
STM32 serial port.

```powershell
powershell -ExecutionPolicy Bypass -File .\HostApp\run_gomoku_serial_bridge.ps1
```

Engine-only smoke test, no serial port needed:

```powershell
python .\HostApp\tools\gomoku_ai_bridge.py --self-test
```

## Source Build Notes

The current local MinGW compiler is GCC 8.1.0. It fails building Rapfi because its
Windows `std::filesystem` implementation is incomplete. Use one of these instead:

- LLVM/Clang for Windows plus CMake and Ninja.
- MSYS2 UCRT64 with `mingw-w64-ucrt-x86_64-gcc`, `cmake`, and `ninja`.
- Visual Studio Build Tools with C++ workload and ClangCL.

Runtime engine files and network weights are kept only under `prebuilt/RAPFI25/`
to avoid duplicate large assets.
