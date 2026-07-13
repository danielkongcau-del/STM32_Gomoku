#!/usr/bin/env python3
"""Serial bridge between an STM32 Gomoku UI and the Rapfi engine.

STM32 serial protocol, all lines are ASCII and newline terminated:
  NEW            reset engine/game state, reply READY
  BEGIN          ask AI to play first, reply AI x y
  MOVE x y       human played at zero-based board coordinate, reply AI x y
  PING           reply PONG

Coordinates are zero-based and match Piskvork/Rapfi coordinates.
"""

from __future__ import annotations

import argparse
import os
import queue
import re
import subprocess
import sys
import threading
import time
from pathlib import Path


MOVE_RE = re.compile(r"^\s*(?:MOVE\s*(?:,|\s)\s*)?(\d+)\s*(?:,|\s+)\s*(\d+)\s*$", re.IGNORECASE)
AI_MOVE_RE = re.compile(r"^\s*(\d+)\s*,\s*(\d+)\s*$")


class RapfiError(RuntimeError):
    pass


def hidden_subprocess_kwargs() -> dict[str, object]:
    if os.name != "nt":
        return {}

    startupinfo = subprocess.STARTUPINFO()
    startupinfo.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    startupinfo.wShowWindow = subprocess.SW_HIDE
    return {
        "creationflags": subprocess.CREATE_NO_WINDOW,
        "startupinfo": startupinfo,
    }


def log_rapfi_line(line: str) -> None:
    if sys.stdout is None:
        return
    try:
        print(f"rapfi: {line}", flush=True)
    except Exception:
        pass


class RapfiEngine:
    def __init__(self, exe: Path, workdir: Path, board_size: int, timeout_turn_ms: int):
        self.exe = exe
        self.workdir = workdir
        self.board_size = board_size
        self.timeout_turn_ms = timeout_turn_ms
        self.proc: subprocess.Popen[str] | None = None
        self.lines: queue.Queue[str] = queue.Queue()
        self.reader: threading.Thread | None = None

    def start(self) -> None:
        if self.proc is not None:
            if self.proc.poll() is None:
                return
            self.proc = None
            self._clear_lines()
        if not self.exe.exists():
            raise RapfiError(f"engine not found: {self.exe}")

        self._clear_lines()
        proc = subprocess.Popen(
            [str(self.exe)],
            cwd=str(self.workdir),
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            encoding="utf-8",
            errors="replace",
            bufsize=1,
            **hidden_subprocess_kwargs(),
        )
        self.proc = proc
        self.reader = threading.Thread(target=self._read_stdout, args=(proc,), daemon=True)
        self.reader.start()
        try:
            self._send(f"START {self.board_size}")
            line = self._read_result(timeout=15)
            if line != "OK":
                raise RapfiError(f"START failed: {line}")
            self._send(f"INFO timeout_turn {self.timeout_turn_ms}")
        except Exception:
            self.stop()
            raise

    def reset(self) -> None:
        self.stop()
        self._clear_lines()
        self.start()

    def stop(self) -> None:
        proc = self.proc
        self.proc = None
        if proc is None:
            return
        try:
            if proc.stdin:
                proc.stdin.write("END\n")
                proc.stdin.flush()
        except Exception:
            pass
        try:
            proc.terminate()
            proc.wait(timeout=2)
        except Exception:
            proc.kill()
            try:
                proc.wait(timeout=2)
            except Exception:
                pass
        self._clear_lines()

    def begin(self) -> tuple[int, int]:
        self.start()
        self._send(f"INFO timeout_turn {self.timeout_turn_ms}")
        self._send("BEGIN")
        return self._read_move(timeout=max(5, self.timeout_turn_ms / 1000 + 5))

    def turn(self, x: int, y: int) -> tuple[int, int]:
        self.start()
        self._send(f"INFO timeout_turn {self.timeout_turn_ms}")
        self._send(f"TURN {x},{y}")
        return self._read_move(timeout=max(5, self.timeout_turn_ms / 1000 + 5))

    def _send(self, command: str) -> None:
        if self.proc is None or self.proc.stdin is None:
            raise RapfiError("engine process is not running")
        if self.proc.poll() is not None:
            self.proc = None
            raise RapfiError("engine process exited")
        self.proc.stdin.write(command + "\n")
        self.proc.stdin.flush()

    def _read_stdout(self, proc: subprocess.Popen[str]) -> None:
        if proc.stdout is None:
            return
        for raw in proc.stdout:
            line = raw.strip()
            if line:
                self.lines.put(line)

    def _clear_lines(self) -> None:
        while True:
            try:
                self.lines.get_nowait()
            except queue.Empty:
                break

    def _read_result(self, timeout: float) -> str:
        deadline = time.time() + timeout
        while time.time() < deadline:
            try:
                line = self.lines.get(timeout=0.1)
            except queue.Empty:
                continue
            log_rapfi_line(line)
            if line.startswith("MESSAGE"):
                continue
            return line
        raise RapfiError("timeout waiting for Rapfi")

    def _read_move(self, timeout: float) -> tuple[int, int]:
        line = self._read_result(timeout)
        match = AI_MOVE_RE.match(line)
        if not match:
            raise RapfiError(f"expected move from Rapfi, got: {line}")
        return int(match.group(1)), int(match.group(2))


def parse_move(line: str) -> tuple[int, int] | None:
    match = MOVE_RE.match(line)
    if not match:
        return None
    return int(match.group(1)), int(match.group(2))


def write_serial(ser, line: str) -> None:
    payload = (line + "\r\n").encode("ascii")
    ser.write(payload)
    ser.flush()
    print(f"stm32 <= {line}", flush=True)


def run_serial_bridge(args: argparse.Namespace) -> int:
    try:
        import serial
    except ModuleNotFoundError as exc:
        raise SystemExit("pyserial is missing. Install it with: python -m pip install -r requirements.txt") from exc

    engine = RapfiEngine(args.engine, args.workdir, args.size, args.timeout_turn)
    engine.start()
    print(f"Opening serial port {args.port} at {args.baud} baud", flush=True)
    print("Close ATK-XCOM or any other serial monitor before running this bridge.", flush=True)

    with serial.Serial(args.port, args.baud, timeout=0.2) as ser:
        write_serial(ser, "READY")
        while True:
            raw = ser.readline()
            if not raw:
                continue
            line = raw.decode("ascii", errors="ignore").strip()
            if not line:
                continue
            print(f"stm32 => {line}", flush=True)

            if line.startswith("["):
                continue
            upper = line.upper()
            try:
                if upper == "PING":
                    write_serial(ser, "PONG")
                elif upper.startswith("ACK"):
                    continue
                elif upper.startswith("ERR"):
                    continue
                elif upper in {"NEW", "RESET"}:
                    write_serial(ser, "BUSY")
                    engine.reset()
                    write_serial(ser, "READY")
                elif upper in {"BEGIN", "AI_BEGIN"}:
                    engine.reset()
                    x, y = engine.begin()
                    write_serial(ser, f"AI {x} {y}")
                else:
                    move = parse_move(line)
                    if move is None:
                        write_serial(ser, "ERR unknown command")
                        continue
                    x, y = move
                    if not (0 <= x < args.size and 0 <= y < args.size):
                        write_serial(ser, "ERR move out of range")
                        continue
                    ax, ay = engine.turn(x, y)
                    write_serial(ser, f"AI {ax} {ay}")
            except RapfiError as exc:
                write_serial(ser, f"ERR {exc}")


def self_test(args: argparse.Namespace) -> int:
    engine = RapfiEngine(args.engine, args.workdir, args.size, args.timeout_turn)
    try:
        engine.start()
        x, y = engine.begin()
        print(f"SELFTEST OK: AI {x} {y}")
        return 0
    finally:
        engine.stop()


def main(argv: list[str]) -> int:
    root = Path(__file__).resolve().parents[1]
    default_engine = root / "prebuilt" / "RAPFI25" / "pbrain-rapfi_avx2.exe"

    parser = argparse.ArgumentParser(description="STM32 Gomoku serial bridge for Rapfi.")
    parser.add_argument("--port", default="COM3")
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument("--engine", type=Path, default=default_engine)
    parser.add_argument("--workdir", type=Path, default=None)
    parser.add_argument("--size", type=int, default=15)
    parser.add_argument("--timeout-turn", type=int, default=1000)
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args(argv)

    args.engine = args.engine.resolve()
    args.workdir = (args.workdir or args.engine.parent).resolve()

    if args.self_test:
        return self_test(args)
    return run_serial_bridge(args)


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
