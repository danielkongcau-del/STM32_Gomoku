#!/usr/bin/env python3
"""Desktop Gomoku AI serial console for STM32 + Rapfi."""

from __future__ import annotations

import queue
import re
import sys
import threading
import time
import tkinter as tk
from pathlib import Path

import customtkinter as ctk
import serial
from serial.tools import list_ports

from gomoku_ai_bridge import RapfiEngine, RapfiError, parse_move


ROOT = Path(__file__).resolve().parents[1]
DEFAULT_ENGINE = ROOT / "prebuilt" / "RAPFI25" / "pbrain-rapfi_avx2.exe"
BOARD_SIZE = 15
SERIAL_TX_GAP_SEC = 0.08
SERIAL_ACK_TIMEOUT_MS = 1500

EMPTY = 0
BLACK = 1
WHITE = 2


def color_name(color: int) -> str:
    if color == BLACK:
        return "Black"
    if color == WHITE:
        return "White"
    return "-"


class GomokuBoard(ctk.CTkFrame):
    def __init__(self, master, size: int, on_point_clicked):
        super().__init__(master, corner_radius=18, fg_color="#151a22")
        self.size = size
        self.on_point_clicked = on_point_clicked
        self.board = [[EMPTY for _ in range(size)] for _ in range(size)]
        self.last_move: tuple[int, int] | None = None
        self.hover: tuple[int, int] | None = None
        self.canvas_width = 620
        self.canvas_height = 620
        self.side = 612
        self.origin_x = 4.0
        self.origin_y = 4.0
        self.label_band = 44.0
        self.board_x0 = 44.0
        self.board_y0 = 44.0
        self.board_size = 560.0
        self.board_edge = 14.0
        self.grid_x0 = self.board_x0 + self.board_edge
        self.grid_y0 = self.board_y0 + self.board_edge
        self.cell = (self.board_size - 2 * self.board_edge) / (size - 1)

        self.canvas = tk.Canvas(
            self,
            width=self.canvas_width,
            height=self.canvas_height,
            highlightthickness=0,
            bg="#151a22",
        )
        self.canvas.pack(padx=14, pady=14, fill="both", expand=True)
        self.canvas.bind("<Configure>", self._resize)
        self.canvas.bind("<Button-1>", self._click)
        self.canvas.bind("<Motion>", self._motion)
        self.canvas.bind("<Leave>", self._leave)
        self.draw()

    def set_board(self, board: list[list[int]], last_move: tuple[int, int] | None) -> None:
        self.board = [row[:] for row in board]
        self.last_move = last_move
        self.draw()

    def _resize(self, event) -> None:
        if event.width != self.canvas_width or event.height != self.canvas_height:
            self.draw()

    def _update_metrics(self) -> None:
        width = max(260, self.canvas.winfo_width() or self.canvas_width)
        height = max(260, self.canvas.winfo_height() or self.canvas_height)
        self.canvas_width = width
        self.canvas_height = height

        self.side = max(252, min(width, height) - 8)
        self.origin_x = (width - self.side) / 2
        self.origin_y = (height - self.side) / 2
        self.label_band = max(24, min(36, self.side * 0.045))
        shadow_room = max(12, min(14, self.side * 0.018))
        self.board_x0 = self.origin_x + self.label_band
        self.board_y0 = self.origin_y + self.label_band
        self.board_size = self.side - self.label_band - shadow_room
        self.board_edge = max(9, min(15, self.board_size * 0.02))
        self.grid_x0 = self.board_x0 + self.board_edge
        self.grid_y0 = self.board_y0 + self.board_edge
        self.cell = (self.board_size - 2 * self.board_edge) / (self.size - 1)

    def _point_to_pixel(self, x: int, y: int) -> tuple[float, float]:
        return self.grid_x0 + x * self.cell, self.grid_y0 + y * self.cell

    def _pixel_to_point(self, px: float, py: float) -> tuple[int, int] | None:
        x = round((px - self.grid_x0) / self.cell)
        y = round((py - self.grid_y0) / self.cell)
        if not (0 <= x < self.size and 0 <= y < self.size):
            return None
        gx, gy = self._point_to_pixel(x, y)
        if abs(px - gx) <= self.cell * 0.45 and abs(py - gy) <= self.cell * 0.45:
            return x, y
        return None

    def _click(self, event) -> None:
        point = self._pixel_to_point(event.x, event.y)
        if point is not None:
            self.on_point_clicked(*point)

    def _motion(self, event) -> None:
        point = self._pixel_to_point(event.x, event.y)
        if point != self.hover:
            self.hover = point
            self.draw()

    def _leave(self, _event) -> None:
        if self.hover is not None:
            self.hover = None
            self.draw()

    def draw(self) -> None:
        c = self.canvas
        self._update_metrics()
        c.delete("all")
        self._draw_board_background(c)
        self._draw_grid(c)
        self._draw_stones(c)
        self._draw_hover(c)

    def _draw_board_background(self, c: tk.Canvas) -> None:
        c.create_rectangle(0, 0, self.canvas_width, self.canvas_height, fill="#151a22", width=0)
        x0, y0 = self.board_x0, self.board_y0
        x1, y1 = self.board_x0 + self.board_size, self.board_y0 + self.board_size
        c.create_rectangle(x0 + 8, y0 + 10, x1 + 8, y1 + 10, fill="#0b0e13", width=0)
        c.create_rectangle(x0, y0, x1, y1, fill="#d5a356", outline="#f4cf8b", width=2)
        for i in range(20):
            shade = "#d9aa60" if i % 2 == 0 else "#cf994b"
            y = y0 + 8 + i * ((self.board_size - 16) / 19)
            c.create_line(x0 + 5, y, x1 - 5, y, fill=shade, width=1)

    def _draw_grid(self, c: tk.Canvas) -> None:
        grid = "#312716"
        for i in range(self.size):
            x0, y0 = self._point_to_pixel(0, i)
            x1, y1 = self._point_to_pixel(self.size - 1, i)
            c.create_line(x0, y0, x1, y1, fill=grid, width=1)
            x0, y0 = self._point_to_pixel(i, 0)
            x1, y1 = self._point_to_pixel(i, self.size - 1)
            c.create_line(x0, y0, x1, y1, fill=grid, width=1)

        for sx, sy in [(3, 3), (7, 7), (11, 11), (3, 11), (11, 3)]:
            x, y = self._point_to_pixel(sx, sy)
            r = max(3, min(5, self.cell * 0.09))
            c.create_oval(x - r, y - r, x + r, y + r, fill="#3a2b15", width=0)

        label_font_size = 11 if self.side >= 440 else 10
        label_font = ("Segoe UI", label_font_size, "bold")
        label_fill = "#e6bd73"
        top_label_y = self.board_y0 - self.label_band * 0.52
        left_label_x = self.board_x0 - self.label_band * 0.52

        for i in range(self.size):
            x, _ = self._point_to_pixel(i, 0)
            text = str(i)
            c.create_text(x, top_label_y, text=text, fill=label_fill, font=label_font)
            _, y = self._point_to_pixel(0, i)
            c.create_text(left_label_x, y, text=text, fill=label_fill, font=label_font)

    def _draw_stones(self, c: tk.Canvas) -> None:
        radius = self.cell * 0.39
        for y, row in enumerate(self.board):
            for x, stone in enumerate(row):
                if stone == EMPTY:
                    continue
                cx, cy = self._point_to_pixel(x, y)
                c.create_oval(cx - radius + 3, cy - radius + 4, cx + radius + 3, cy + radius + 4, fill="#6b4b20", width=0)
                if stone == BLACK:
                    c.create_oval(cx - radius, cy - radius, cx + radius, cy + radius, fill="#111317", outline="#2a2e35", width=2)
                    c.create_oval(cx - radius * 0.5, cy - radius * 0.55, cx - radius * 0.1, cy - radius * 0.15, fill="#2b3037", width=0)
                else:
                    c.create_oval(cx - radius, cy - radius, cx + radius, cy + radius, fill="#f2eee5", outline="#c9bfae", width=2)
                    c.create_oval(cx - radius * 0.5, cy - radius * 0.55, cx - radius * 0.1, cy - radius * 0.15, fill="#ffffff", width=0)

        if self.last_move is not None:
            x, y = self.last_move
            cx, cy = self._point_to_pixel(x, y)
            c.create_oval(cx - 7, cy - 7, cx + 7, cy + 7, outline="#4ea1ff", width=3)

    def _draw_hover(self, c: tk.Canvas) -> None:
        if self.hover is None:
            return
        x, y = self.hover
        if self.board[y][x] != EMPTY:
            return
        cx, cy = self._point_to_pixel(x, y)
        r = self.cell * 0.34
        c.create_oval(cx - r, cy - r, cx + r, cy + r, outline="#4ea1ff", width=2, dash=(4, 3))


class GomokuPanel(ctk.CTk):
    def __init__(self):
        super().__init__()
        ctk.set_appearance_mode("Dark")
        ctk.set_default_color_theme("blue")

        self.title("STM32 Gomoku AI Console")
        self.geometry("1280x820")
        self.minsize(1120, 740)
        self.configure(fg_color="#0d1118")

        self.board = [[EMPTY for _ in range(BOARD_SIZE)] for _ in range(BOARD_SIZE)]
        self.last_move: tuple[int, int] | None = None
        self.move_count = 0
        self.human_color = BLACK
        self.ai_color = WHITE
        self.game_state = "Idle"
        self.busy = False
        self.game_over = False
        self.game_id = 0

        self.engine_lock = threading.Lock()
        self.engine = RapfiEngine(DEFAULT_ENGINE, DEFAULT_ENGINE.parent, BOARD_SIZE, 1000)
        self.engine_ready = False

        self.serial_conn = None
        self.serial_lock = threading.Lock()
        self.serial_running = threading.Event()
        self._last_serial_tx = 0.0
        self.ui_queue: queue.Queue[tuple[str, object]] = queue.Queue()
        self._closing = False
        self._poll_after_id: str | None = None
        self._heartbeat_after_id: str | None = None
        self.pending_local_move: tuple[int, int] | None = None
        self.pending_ai_move: tuple[int, int, int] | None = None
        self.pending_ai_first = False
        self._pending_ack_after_id: str | None = None
        self._last_log_message: str | None = None
        self._last_log_count = 0
        self._last_log_start: str | None = None

        self._build_layout()
        self.refresh_ports()
        self._poll_after_id = self.after(80, self._poll_ui_queue)
        self.after(300, self.auto_connect_serial)
        self.protocol("WM_DELETE_WINDOW", self.on_close)

    def _build_layout(self) -> None:
        self.grid_columnconfigure(0, weight=1)
        self.grid_columnconfigure(1, weight=0)
        self.grid_rowconfigure(0, weight=1)
        self.grid_rowconfigure(1, weight=0)

        board_wrap = ctk.CTkFrame(self, fg_color="#111722", corner_radius=22)
        board_wrap.grid(row=0, column=0, sticky="nsew", padx=(22, 12), pady=(18, 10))
        board_wrap.grid_columnconfigure(0, weight=1)
        board_wrap.grid_rowconfigure(0, weight=1)

        self.board_view = GomokuBoard(board_wrap, BOARD_SIZE, self.on_board_click)
        self.board_view.grid(row=0, column=0, sticky="nsew", padx=14, pady=14)

        sidebar = ctk.CTkFrame(
            self,
            width=360,
            fg_color="#111722",
            corner_radius=22,
        )
        sidebar.grid(row=0, column=1, rowspan=2, sticky="nsew", padx=(12, 22), pady=(18, 18))
        sidebar.grid_propagate(False)
        sidebar.grid_columnconfigure(0, weight=1)

        self.connection_badge = ctk.CTkLabel(
            sidebar,
            text="Serial: closed",
            fg_color="#29313d",
            corner_radius=14,
            padx=12,
            pady=5,
            font=("Segoe UI", 12, "bold"),
        )
        self.connection_badge.pack(fill="x", padx=12, pady=(12, 4))

        self._build_serial_card(sidebar)
        self._build_engine_card(sidebar)
        self._build_game_card(sidebar)
        self._build_manual_card(sidebar)

        log_frame = ctk.CTkFrame(self, fg_color="#111722", corner_radius=20)
        log_frame.grid(row=1, column=0, sticky="ew", padx=(22, 12), pady=(8, 18))
        log_frame.grid_columnconfigure(0, weight=1)
        ctk.CTkLabel(log_frame, text="Event Log", font=("Segoe UI", 16, "bold")).grid(row=0, column=0, sticky="w", padx=16, pady=(12, 0))
        ctk.CTkButton(log_frame, text="Clear", width=80, command=self.clear_log).grid(row=0, column=1, sticky="e", padx=16, pady=(12, 0))
        self.log_box = ctk.CTkTextbox(log_frame, height=150, fg_color="#0b0f15", text_color="#d8e1ee", border_width=0, font=("Consolas", 12))
        self.log_box.grid(row=1, column=0, columnspan=2, sticky="ew", padx=16, pady=14)
        self.log("Panel ready. Detecting STM32 serial port.")

    def _section_title(self, master, text: str, row: int) -> None:
        ctk.CTkLabel(master, text=text, font=("Segoe UI", 14, "bold"), text_color="#dce7f5").grid(row=row, column=0, columnspan=2, sticky="w", padx=14, pady=(12, 5))

    def _build_serial_card(self, parent) -> None:
        card = ctk.CTkFrame(parent, fg_color="#18202b", corner_radius=18)
        card.pack(fill="x", padx=12, pady=(8, 6))
        card.grid_columnconfigure(0, weight=1)
        card.grid_columnconfigure(1, weight=0)
        self._section_title(card, "Serial Link", 0)

        self.port_var = tk.StringVar(value="COM3")
        self.port_menu = ctk.CTkOptionMenu(card, values=["COM3"], variable=self.port_var, width=180, height=30, font=("Segoe UI", 12))
        self.port_menu.grid(row=1, column=0, sticky="ew", padx=(14, 6), pady=4)
        ctk.CTkButton(card, text="Refresh", width=78, height=30, font=("Segoe UI", 12), command=self.refresh_ports).grid(row=1, column=1, padx=(0, 14), pady=4)

        self.baud_var = tk.StringVar(value="115200")
        ctk.CTkEntry(card, textvariable=self.baud_var, height=30, font=("Segoe UI", 12)).grid(row=2, column=0, sticky="ew", padx=(14, 6), pady=4)
        self.serial_button = ctk.CTkButton(card, text="Open", width=78, height=30, font=("Segoe UI", 12), command=self.toggle_serial, fg_color="#2d7dd2")
        self.serial_button.grid(row=2, column=1, padx=(0, 14), pady=4)

        self.serial_status = ctk.CTkLabel(card, text="Closed", text_color="#9fb0c6", font=("Segoe UI", 12))
        self.serial_status.grid(row=3, column=0, columnspan=2, sticky="w", padx=14, pady=(2, 10))

    def _build_engine_card(self, parent) -> None:
        card = ctk.CTkFrame(parent, fg_color="#18202b", corner_radius=18)
        card.pack(fill="x", padx=12, pady=6)
        card.grid_columnconfigure(0, weight=1)
        card.grid_columnconfigure(1, weight=0)
        self._section_title(card, "Rapfi Engine", 0)

        self.timeout_var = tk.StringVar(value="1000")
        ctk.CTkLabel(card, text="Turn time (ms)", text_color="#9fb0c6", font=("Segoe UI", 12)).grid(row=1, column=0, sticky="w", padx=14)
        ctk.CTkEntry(card, textvariable=self.timeout_var, width=82, height=30, font=("Segoe UI", 12)).grid(row=1, column=1, padx=(0, 14), pady=3)

        self.engine_button = ctk.CTkButton(card, text="Start Engine", height=32, font=("Segoe UI", 12), command=self.toggle_engine)
        self.engine_button.grid(row=2, column=0, columnspan=2, sticky="ew", padx=14, pady=(6, 4))
        self.engine_status = ctk.CTkLabel(card, text="Engine idle", text_color="#9fb0c6", wraplength=300, justify="left", font=("Segoe UI", 12))
        self.engine_status.grid(row=3, column=0, columnspan=2, sticky="w", padx=14, pady=(2, 10))

    def _build_game_card(self, parent) -> None:
        card = ctk.CTkFrame(parent, fg_color="#18202b", corner_radius=18)
        card.pack(fill="x", padx=12, pady=6)
        card.grid_columnconfigure((0, 1), weight=1)
        self._section_title(card, "Game Control", 0)

        self.game_status_label = ctk.CTkLabel(card, text="Idle | 0 moves | last -", text_color="#9fb0c6", font=("Segoe UI", 12), anchor="w")
        self.game_status_label.grid(row=1, column=0, columnspan=2, sticky="ew", padx=14, pady=(0, 4))

        ctk.CTkButton(card, text="Reset Game", height=32, font=("Segoe UI", 12), command=self.new_game, fg_color="#2d7dd2").grid(row=2, column=0, sticky="ew", padx=(14, 5), pady=4)
        ctk.CTkButton(card, text="AI First", height=32, font=("Segoe UI", 12), command=self.ai_first).grid(row=2, column=1, sticky="ew", padx=(5, 14), pady=4)

        self.auto_send_var = tk.BooleanVar(value=True)
        ctk.CTkCheckBox(card, text="Sync PC moves to STM32", font=("Segoe UI", 12), variable=self.auto_send_var).grid(row=3, column=0, columnspan=2, sticky="w", padx=14, pady=(6, 10))

    def _build_manual_card(self, parent) -> None:
        card = ctk.CTkFrame(parent, fg_color="#18202b", corner_radius=18)
        card.pack(fill="x", padx=12, pady=6)
        card.grid_columnconfigure(0, weight=1)
        self._section_title(card, "Raw Serial", 0)
        self.raw_var = tk.StringVar(value="PING")
        ctk.CTkEntry(card, textvariable=self.raw_var, height=30, font=("Segoe UI", 12)).grid(row=1, column=0, sticky="ew", padx=(14, 6), pady=(2, 10))
        ctk.CTkButton(card, text="Send", width=78, height=30, font=("Segoe UI", 12), command=self.send_raw_serial).grid(row=1, column=1, padx=(0, 14), pady=(2, 10))

    def refresh_ports(self) -> None:
        port_infos = list(list_ports.comports())
        ports = [p.device for p in port_infos]
        if not ports:
            ports = ["COM3"]
        self.port_menu.configure(values=ports)
        preferred = self._detect_stm32_port(port_infos)
        if preferred is not None and self.serial_conn is None:
            self.port_var.set(preferred)
        elif self.port_var.get() not in ports:
            self.port_var.set("COM3" if "COM3" in ports else ports[0])
        self.log(f"Ports: {', '.join(ports)}")

    def _detect_stm32_port(self, port_infos) -> str | None:
        best_device = None
        best_score = 0
        for info in port_infos:
            text = " ".join(
                str(value or "")
                for value in (
                    getattr(info, "device", ""),
                    getattr(info, "description", ""),
                    getattr(info, "manufacturer", ""),
                    getattr(info, "hwid", ""),
                )
            ).lower()
            score = 0
            if getattr(info, "vid", None) == 0x0483:
                score += 100
            if "stlink" in text or "st-link" in text:
                score += 80
            if "stmicroelectronics" in text:
                score += 40
            if "virtual com port" in text:
                score += 20
            if "bluetooth" in text:
                score -= 80
            if score > best_score:
                best_score = score
                best_device = info.device
        return best_device

    def auto_connect_serial(self) -> None:
        if self._closing or self.serial_conn is not None:
            return
        port_infos = list(list_ports.comports())
        preferred = self._detect_stm32_port(port_infos)
        if preferred is None:
            self.log("STM32 serial port not found for auto-connect")
            return
        self.port_var.set(preferred)
        self.log(f"Auto-connecting STM32 serial port: {preferred}")
        self.open_serial(auto=True)

    def toggle_serial(self) -> None:
        if self.serial_conn is not None:
            self.close_serial()
        else:
            self.open_serial()

    def open_serial(self, auto: bool = False) -> None:
        try:
            baud = int(self.baud_var.get())
            self.serial_conn = serial.Serial(self.port_var.get(), baud, timeout=0.2)
        except Exception as exc:
            self.serial_conn = None
            prefix = "Auto serial open failed" if auto else "Serial open failed"
            self.log(f"{prefix}: {exc}")
            self.serial_status.configure(text=f"Open failed: {exc}", text_color="#ff8585")
            return

        self.serial_running.set()
        threading.Thread(target=self._serial_reader, daemon=True).start()
        self.serial_button.configure(text="Close", fg_color="#c24141")
        self.serial_status.configure(text=f"Open: {self.port_var.get()} @ {baud}", text_color="#7ee787")
        self.connection_badge.configure(text="Serial: open", fg_color="#1f7a4d")
        self.log(f"Serial opened: {self.port_var.get()} @ {baud}")
        self.new_game(notify_stm32=True, reset_engine=self.engine_ready)
        self._schedule_heartbeat()

    def close_serial(self) -> None:
        self.serial_running.clear()
        self._cancel_heartbeat()
        had_pending = self._has_pending_sync()
        self._clear_pending_local_move()
        if had_pending:
            self.busy = False
            self._update_status("Serial closed")
        with self.serial_lock:
            conn = self.serial_conn
            self.serial_conn = None
            if conn is not None:
                try:
                    conn.close()
                except Exception:
                    pass
        self.serial_button.configure(text="Open", fg_color="#2d7dd2")
        self.serial_status.configure(text="Closed", text_color="#9fb0c6")
        self.connection_badge.configure(text="Serial: closed", fg_color="#29313d")
        self.log("Serial closed")

    def _serial_reader(self) -> None:
        while self.serial_running.is_set():
            conn = self.serial_conn
            if conn is None:
                break
            try:
                raw = conn.readline()
            except Exception as exc:
                if self.serial_running.is_set():
                    self.ui_queue.put(("serial_error", exc))
                break
            if not raw:
                continue
            line = raw.decode("ascii", errors="ignore").strip()
            if line:
                self.ui_queue.put(("serial_line", line))

    def write_serial(self, line: str, log_tx: bool = True) -> bool:
        with self.serial_lock:
            conn = self.serial_conn
            if conn is None:
                if log_tx:
                    self.log(f"Serial not open; not sent: {line}")
                return False
            try:
                now = time.monotonic()
                wait = SERIAL_TX_GAP_SEC - (now - self._last_serial_tx)
                if wait > 0:
                    time.sleep(wait)
                conn.write((line + "\r\n").encode("ascii"))
                conn.flush()
                self._last_serial_tx = time.monotonic()
                if log_tx:
                    self.log(f"TX  {line}")
                return True
            except Exception as exc:
                self.log(f"Serial write failed: {exc}")
                return False

    def _schedule_heartbeat(self) -> None:
        self._cancel_heartbeat()
        self._heartbeat_after_id = self.after(1000, self._send_heartbeat)

    def _cancel_heartbeat(self) -> None:
        if self._heartbeat_after_id is not None:
            try:
                self.after_cancel(self._heartbeat_after_id)
            except Exception:
                pass
            self._heartbeat_after_id = None

    def _send_heartbeat(self) -> None:
        self._heartbeat_after_id = None
        if self._closing or self.serial_conn is None:
            return
        if not self._has_pending_sync():
            self.write_serial("BUSY" if self.busy else "READY", log_tx=False)
        self._heartbeat_after_id = self.after(1000, self._send_heartbeat)

    def send_raw_serial(self) -> None:
        line = self.raw_var.get().strip()
        if line:
            self.write_serial(line)

    def toggle_engine(self) -> None:
        if self.busy:
            self.log("Engine is busy; wait before changing engine state")
            return
        if self.engine_ready:
            self.stop_engine()
        else:
            self.start_engine_async()

    def start_engine_async(self) -> None:
        if self.busy:
            return
        self.busy = True
        timeout_ms = self._timeout_ms()
        self.engine_status.configure(text="Starting engine...", text_color="#ffd166")
        self.engine_button.configure(state="disabled")
        self.write_serial("BUSY", log_tx=False)

        def worker():
            try:
                with self.engine_lock:
                    self.engine.timeout_turn_ms = timeout_ms
                    self.engine.start()
                self.ui_queue.put(("engine_started", None))
            except Exception as exc:
                self.ui_queue.put(("engine_error", exc))

        threading.Thread(target=worker, daemon=True).start()

    def stop_engine(self) -> None:
        with self.engine_lock:
            self.engine.stop()
        self.engine_ready = False
        self.engine_button.configure(text="Start Engine", state="normal")
        self.engine_status.configure(text="Engine idle", text_color="#9fb0c6")
        self.log("Engine stopped")

    def new_game(self, notify_stm32: bool = True, reset_engine: bool = True) -> None:
        self.game_id += 1
        self._clear_pending_local_move()
        self.game_over = False
        self.busy = False
        self.board = [[EMPTY for _ in range(BOARD_SIZE)] for _ in range(BOARD_SIZE)]
        self.last_move = None
        self.move_count = 0
        self.human_color = BLACK
        self.ai_color = WHITE
        self.board_view.set_board(self.board, self.last_move)
        self._update_status("New game")
        self.log("New game: human Black, AI White")
        if reset_engine and self.engine_ready:
            self._reset_engine_async()
        if notify_stm32 and self.serial_conn is not None:
            self.write_serial("NEW")

    def _reset_engine_async(self) -> None:
        timeout_ms = self._timeout_ms()
        reset_game_id = self.game_id
        self.busy = True
        self.engine_status.configure(text="Resetting engine...", text_color="#ffd166")
        self.engine_button.configure(state="disabled")
        self.write_serial("BUSY", log_tx=False)

        def worker():
            try:
                with self.engine_lock:
                    self.engine.timeout_turn_ms = timeout_ms
                    self.engine.reset()
                self.ui_queue.put(("engine_reset", reset_game_id))
            except Exception as exc:
                self.ui_queue.put(("engine_error", exc))

        threading.Thread(target=worker, daemon=True).start()

    def ai_first(self) -> None:
        if self.busy:
            return
        reset_sent = False
        if self.move_count != 0 or self.game_over:
            self.new_game(notify_stm32=False, reset_engine=False)
            reset_sent = self.auto_send_var.get() and self.serial_conn is not None
        self.ai_color = BLACK
        self.human_color = WHITE
        if reset_sent:
            self.log("STM32 board will reset for AI first")

        if self.auto_send_var.get():
            if self.serial_conn is None:
                self.log("Serial is closed; AI first not started to keep LCD synchronized")
                self._update_status("Serial closed")
                return
            if not self.write_serial("AI_FIRST"):
                self._update_status("Serial error")
                return
            self.pending_ai_first = True
            self.busy = True
            self._update_status("Syncing AI first")
            self._schedule_pending_ack_timeout()
            return

        self._request_ai_begin(send_to_stm32=self.auto_send_var.get(), reset_engine=True)

    def on_board_click(self, x: int, y: int) -> None:
        self.handle_human_move(x, y, source="LOCAL")

    def handle_human_move(self, x: int, y: int, source: str) -> None:
        if self.game_over:
            self.log(f"Game is over; move ignored from {source}: {x},{y}")
            if source == "STM32":
                self.write_serial("ERR game over")
            return
        if self.busy:
            self.log("AI is thinking; move ignored")
            if source == "STM32":
                self.write_serial("ERR busy")
            return
        if not self._can_place_stone(x, y):
            self.log(f"Illegal move from {source}: {x},{y}")
            if source == "STM32":
                self.write_serial("ERR illegal move")
            return

        if source == "LOCAL" and self.auto_send_var.get():
            if self.serial_conn is None:
                self.log("Serial is closed; PC move not played to keep LCD synchronized")
                self._update_status("Serial closed")
                return
            if not self.write_serial(f"HUMAN {x} {y}"):
                self._update_status("Serial error")
                return
            self.pending_local_move = (x, y)
            self.busy = True
            self._update_status("Syncing move")
            self._schedule_pending_ack_timeout()
            return

        self._commit_human_move(x, y, source, send_ai_to_stm32=self.auto_send_var.get())

    def _commit_human_move(self, x: int, y: int, source: str, send_ai_to_stm32: bool) -> None:
        if not self._place_stone(x, y, self.human_color):
            self.log(f"Illegal move from {source}: {x},{y}")
            if source == "STM32":
                self.write_serial("ERR illegal move")
            return
        self.log(f"{source} move: {color_name(self.human_color)} {x},{y}")
        if self._has_win(x, y, self.human_color):
            self._finish_game("Human wins")
            return
        if self._is_board_full():
            self._finish_game("Draw")
            return
        self._request_ai_turn(x, y, send_to_stm32=send_ai_to_stm32)

    def _schedule_pending_ack_timeout(self) -> None:
        self._cancel_pending_ack_timeout()
        self._pending_ack_after_id = self.after(SERIAL_ACK_TIMEOUT_MS, self._pending_ack_timeout)

    def _cancel_pending_ack_timeout(self) -> None:
        if self._pending_ack_after_id is not None:
            try:
                self.after_cancel(self._pending_ack_after_id)
            except Exception:
                pass
            self._pending_ack_after_id = None

    def _clear_pending_local_move(self) -> None:
        self._cancel_pending_ack_timeout()
        self.pending_local_move = None
        self.pending_ai_move = None
        self.pending_ai_first = False

    def _has_pending_sync(self) -> bool:
        return self.pending_local_move is not None or self.pending_ai_move is not None or self.pending_ai_first

    def _pending_ack_timeout(self) -> None:
        move = self.pending_local_move
        ai_move = self.pending_ai_move
        ai_first = self.pending_ai_first
        recover = move is not None or ai_move is not None or ai_first
        self._pending_ack_after_id = None
        self.pending_local_move = None
        self.pending_ai_move = None
        self.pending_ai_first = False
        self.busy = False
        if move is not None:
            self._update_status("Sync timeout")
            self.log(f"STM32 did not ACK PC move: {move[0]},{move[1]}")
        elif ai_move is not None:
            self._update_status("Sync timeout")
            self.log(f"STM32 did not ACK AI move: {ai_move[1]},{ai_move[2]}")
        elif ai_first:
            self._update_status("Sync timeout")
            self.log("STM32 did not ACK AI first")
        if recover:
            self.log("Sync lost; resetting the game on both sides")
            self.new_game(notify_stm32=self.serial_conn is not None, reset_engine=self.engine_ready)

    def _handle_stm32_ack(self, x: int, y: int) -> None:
        expected = self.pending_local_move
        if expected != (x, y):
            self.log(f"Unexpected STM32 ACK: {x},{y}")
            return
        self._clear_pending_local_move()
        self.busy = False
        self._commit_human_move(x, y, "LOCAL", send_ai_to_stm32=True)

    def _handle_stm32_ai_first_ack(self) -> None:
        if not self.pending_ai_first:
            self.log("Unexpected STM32 ACK: AI_FIRST")
            return
        self._clear_pending_local_move()
        self.busy = False
        self._request_ai_begin(send_to_stm32=True, reset_engine=True)

    def _handle_stm32_ai_ack(self, x: int, y: int) -> None:
        expected = self.pending_ai_move
        if expected is None:
            self.log(f"Unexpected STM32 ACK for AI move: {x},{y}")
            return
        game_id, expected_x, expected_y = expected
        if (expected_x, expected_y) != (x, y):
            self.log(f"Unexpected STM32 ACK for AI move: {x},{y}")
            return
        self._clear_pending_local_move()
        self.busy = False
        self._commit_ai_move(game_id, x, y)

    def _request_ai_begin(self, send_to_stm32: bool, reset_engine: bool = False) -> None:
        if self.game_over:
            return
        game_id = self.game_id
        timeout_ms = self._timeout_ms()
        self.busy = True
        self._update_status("AI thinking")
        if send_to_stm32:
            self.write_serial("BUSY", log_tx=False)

        def worker():
            try:
                with self.engine_lock:
                    self.engine.timeout_turn_ms = timeout_ms
                    if reset_engine:
                        self.engine.reset()
                    x, y = self.engine.begin()
                self.ui_queue.put(("ai_move", (game_id, x, y, send_to_stm32)))
            except Exception as exc:
                self.ui_queue.put(("engine_error", exc))

        threading.Thread(target=worker, daemon=True).start()

    def _request_ai_turn(self, x: int, y: int, send_to_stm32: bool) -> None:
        if self.game_over:
            return
        game_id = self.game_id
        timeout_ms = self._timeout_ms()
        self.busy = True
        self._update_status("AI thinking")
        if send_to_stm32:
            self.write_serial("BUSY", log_tx=False)

        def worker():
            try:
                with self.engine_lock:
                    self.engine.timeout_turn_ms = timeout_ms
                    ax, ay = self.engine.turn(x, y)
                self.ui_queue.put(("ai_move", (game_id, ax, ay, send_to_stm32)))
            except Exception as exc:
                self.ui_queue.put(("engine_error", exc))

        threading.Thread(target=worker, daemon=True).start()

    def _handle_ai_move(self, game_id: int, x: int, y: int, send_to_stm32: bool) -> None:
        if game_id != self.game_id:
            self.log(f"Stale AI move ignored: {x},{y}")
            return
        if self.game_over:
            self.busy = False
            self.log(f"Game is over; AI move ignored: {x},{y}")
            return
        if not self.engine_ready:
            self.engine_ready = True
            self.engine_button.configure(text="Stop Engine", state="normal")
            self.engine_status.configure(text="Engine ready: Rapfi AVX2", text_color="#7ee787")
        if not self._can_place_stone(x, y):
            self.busy = False
            self.log(f"AI produced illegal move: {x},{y}")
            self._update_status("AI error")
            return
        if send_to_stm32:
            if self.serial_conn is None:
                self.busy = False
                self.log("Serial is closed; AI move not played to keep LCD synchronized")
                self._update_status("Serial closed")
                return
            if not self.write_serial(f"AI {x} {y}"):
                self.busy = False
                self._update_status("Serial error")
                return
            self.pending_ai_move = (game_id, x, y)
            self.busy = True
            self._update_status("Syncing AI move")
            self._schedule_pending_ack_timeout()
            return
        self.busy = False
        self._commit_ai_move(game_id, x, y)

    def _commit_ai_move(self, game_id: int, x: int, y: int) -> None:
        if game_id != self.game_id:
            self.log(f"Stale AI move ignored: {x},{y}")
            return
        if self.game_over:
            self.busy = False
            self.log(f"Game is over; AI move ignored: {x},{y}")
            return
        if not self._place_stone(x, y, self.ai_color):
            self.log(f"AI produced illegal move: {x},{y}")
            self._update_status("AI error")
            return
        self.log(f"AI move: {color_name(self.ai_color)} {x},{y}")
        if self._has_win(x, y, self.ai_color):
            self._finish_game("AI wins")
        elif self._is_board_full():
            self._finish_game("Draw")
        else:
            self._update_status("Human turn")

    def _place_stone(self, x: int, y: int, color: int) -> bool:
        if not self._can_place_stone(x, y):
            return False
        self.board[y][x] = color
        self.last_move = (x, y)
        self.move_count += 1
        self.board_view.set_board(self.board, self.last_move)
        self._update_status()
        return True

    def _can_place_stone(self, x: int, y: int) -> bool:
        return 0 <= x < BOARD_SIZE and 0 <= y < BOARD_SIZE and self.board[y][x] == EMPTY

    def _has_win(self, x: int, y: int, color: int) -> bool:
        for dx, dy in [(1, 0), (0, 1), (1, 1), (1, -1)]:
            count = 1
            for sign in (1, -1):
                nx, ny = x + dx * sign, y + dy * sign
                while 0 <= nx < BOARD_SIZE and 0 <= ny < BOARD_SIZE and self.board[ny][nx] == color:
                    count += 1
                    nx += dx * sign
                    ny += dy * sign
            if count >= 5:
                return True
        return False

    def _is_board_full(self) -> bool:
        return self.move_count >= BOARD_SIZE * BOARD_SIZE

    def _finish_game(self, state: str) -> None:
        self.game_over = True
        self.busy = False
        self._update_status(state)
        self.log(f"Game over: {state}")

    def _update_status(self, state: str | None = None) -> None:
        if state is not None:
            self.game_state = state
        last = "-" if self.last_move is None else f"{self.last_move[0]},{self.last_move[1]}"
        if hasattr(self, "game_status_label"):
            self.game_status_label.configure(text=f"{self.game_state} | {self.move_count} moves | last {last}")

    def _timeout_ms(self) -> int:
        try:
            value = int(self.timeout_var.get())
        except ValueError:
            value = 1000
        return max(100, min(value, 10000))

    def _poll_ui_queue(self) -> None:
        if self._closing:
            return
        try:
            while True:
                kind, payload = self.ui_queue.get_nowait()
                if kind == "serial_line":
                    self._handle_serial_line(str(payload))
                elif kind == "serial_error":
                    self.log(f"Serial error: {payload}")
                    self.close_serial()
                elif kind == "engine_started":
                    self.busy = False
                    self.engine_ready = True
                    self.engine_button.configure(text="Stop Engine", state="normal")
                    self.engine_status.configure(text="Engine ready: Rapfi AVX2", text_color="#7ee787")
                    self.write_serial("READY", log_tx=False)
                    self.log("Engine ready")
                elif kind == "engine_reset":
                    reset_game_id = int(payload)
                    if reset_game_id == self.game_id:
                        self.busy = False
                        self.engine_ready = True
                        self.engine_button.configure(text="Stop Engine", state="normal")
                        self.engine_status.configure(text="Engine ready: Rapfi AVX2", text_color="#7ee787")
                        self.write_serial("READY", log_tx=False)
                        self.log("Engine reset")
                    else:
                        self.log("Stale engine reset ignored")
                elif kind == "engine_error":
                    self.busy = False
                    self.engine_ready = False
                    self.engine_button.configure(text="Start Engine", state="normal")
                    self.engine_status.configure(text=f"Engine error: {payload}", text_color="#ff8585")
                    self.write_serial("ERR engine error", log_tx=False)
                    if not self.game_over:
                        self._update_status("Engine error")
                    self.log(f"Engine error: {payload}")
                elif kind == "ai_move":
                    game_id, x, y, send_to_stm32 = payload
                    self._handle_ai_move(int(game_id), int(x), int(y), bool(send_to_stm32))
        except queue.Empty:
            pass
        if not self._closing:
            self._poll_after_id = self.after(80, self._poll_ui_queue)

    def _handle_serial_line(self, line: str) -> None:
        upper = line.upper()
        if upper == "PONG" or upper == "[TX] PONG":
            return
        self.log(f"RX  {line}")
        if line.startswith("["):
            return
        if upper == "PING":
            self.write_serial("PONG")
        elif upper == "ACK AI_FIRST":
            self._handle_stm32_ai_first_ack()
        elif upper.startswith("ACK AI "):
            move = parse_move(line[6:])
            if move is None:
                self.log(f"Bad STM32 ACK: {line}")
                return
            self._handle_stm32_ai_ack(move[0], move[1])
        elif upper.startswith("ACK"):
            move = parse_move(line[3:])
            if move is None:
                self.log(f"Bad STM32 ACK: {line}")
                return
            self._handle_stm32_ack(move[0], move[1])
        elif upper.startswith("ERR"):
            self.log(f"STM32 error: {line}")
            had_pending = self._has_pending_sync()
            self._clear_pending_local_move()
            self.busy = False
            self._update_status("STM32 error")
            if had_pending:
                self.log("Sync rejected by STM32; resetting the game on both sides")
                self.new_game(notify_stm32=self.serial_conn is not None, reset_engine=self.engine_ready)
        elif upper in {"NEW", "RESET"}:
            self.new_game(notify_stm32=False)
            self.write_serial("READY")
        elif upper in {"BEGIN", "AI_BEGIN"}:
            if self.busy:
                self.write_serial("ERR busy")
                return
            if self.move_count != 0 or self.game_over:
                self.new_game(notify_stm32=False, reset_engine=False)
            self.ai_color = BLACK
            self.human_color = WHITE
            self._request_ai_begin(send_to_stm32=True, reset_engine=True)
        else:
            move = parse_move(line)
            if move is None:
                self.write_serial("ERR unknown command")
                return
            self.handle_human_move(move[0], move[1], source="STM32")

    def clear_log(self) -> None:
        self.log_box.configure(state="normal")
        self.log_box.delete("1.0", "end")
        self.log_box.configure(state="disabled")
        self._last_log_message = None
        self._last_log_count = 0
        self._last_log_start = None

    def log(self, message: str) -> None:
        stamp = time.strftime("%H:%M:%S")
        if message == self._last_log_message:
            self._last_log_count += 1
            return

        self.log_box.configure(state="normal")
        self._last_log_message = message
        self._last_log_count = 1
        self._last_log_start = self.log_box.index("end-1c")
        self.log_box.insert("end", f"[{stamp}] {message}\n")
        self.log_box.see("end")
        self.log_box.configure(state="disabled")

    def on_close(self) -> None:
        self._closing = True
        if self._poll_after_id is not None:
            try:
                self.after_cancel(self._poll_after_id)
            except Exception:
                pass
            self._poll_after_id = None
        self._clear_pending_local_move()
        try:
            self.close_serial()
        except Exception:
            pass
        try:
            self.engine.stop()
        except Exception:
            pass
        self.destroy()


def main() -> int:
    app = GomokuPanel()
    app.mainloop()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
