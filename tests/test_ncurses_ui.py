#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 KR4OYK - David Kuder
"""End-to-end PTY UI flow test and optional ANSI screen capture for ncurses oyk-node."""

import fcntl
import os
import pty
import select
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import termios
import time


COLS = 80
ROWS = 25


def ax25_fcs(data: bytes) -> bytes:
    fcs = 0xFFFF
    for b in data:
        fcs ^= b
        for _ in range(8):
            if fcs & 1:
                fcs = (fcs >> 1) ^ 0x8408
            else:
                fcs >>= 1
    fcs ^= 0xFFFF
    return bytes((fcs & 0xFF, (fcs >> 8) & 0xFF))


def encode_ax25_call(call_str: str, last: bool, command_bit: bool) -> bytes:
    if "-" in call_str:
        base, ssid_s = call_str.split("-", 1)
        ssid = int(ssid_s)
    else:
        base, ssid = call_str, 0
    padded = (base.upper() + "      ")[:6]
    out = bytearray((ord(c) << 1) & 0xFE for c in padded)
    ctrl = 0x60 | ((ssid & 0x0F) << 1)
    if command_bit:
        ctrl |= 0x80
    if last:
        ctrl |= 0x01
    out.append(ctrl)
    return bytes(out)


def build_sabm_packet(dst: str, src: str) -> bytes:
    body = encode_ax25_call(dst, False, True) + encode_ax25_call(src, True, False) + b"\x3F"
    return body + ax25_fcs(body)


ACS_TO_UNICODE = {
    "l": "\u250c",
    "k": "\u2510",
    "m": "\u2514",
    "j": "\u2518",
    "q": "\u2500",
    "x": "\u2502",
    "t": "\u251c",
    "u": "\u2524",
    "w": "\u252c",
    "v": "\u2534",
    "n": "\u253c",
    "a": "\u2592",
    "`": "\u25c6",
    "~": "\u00b7",
}


class AnsiScreen:
    """Minimal 80x25 VT/ncurses screen tracker for assertions and standalone ANSI export."""

    def __init__(self, rows: int = ROWS, cols: int = COLS) -> None:
        self.rows = rows
        self.cols = cols
        self.grid = [[(" ", 7, 0, False, False) for _ in range(cols)] for _ in range(rows)]
        self.r = 0
        self.c = 0
        self.fg = 7
        self.bg = 0
        self.bold = False
        self.rev = False
        self.g0_acs = False
        self.state = "TEXT"
        self.esc_buf = ""

    def _clear_cell(self, r: int, c: int) -> None:
        if 0 <= r < self.rows and 0 <= c < self.cols:
            self.grid[r][c] = (" ", self.fg, self.bg, False, False)

    def _put_ch(self, ch: str) -> None:
        if self.g0_acs and ch in ACS_TO_UNICODE:
            ch = ACS_TO_UNICODE[ch]
        if 0 <= self.r < self.rows and 0 <= self.c < self.cols:
            self.grid[self.r][self.c] = (ch, self.fg, self.bg, self.bold, self.rev)
        if self.c + 1 < self.cols:
            self.c += 1

    def _apply_sgr(self, params_str: str) -> None:
        parts = [int(p) if p else 0 for p in params_str.split(";")] if params_str else [0]
        i = 0
        while i < len(parts):
            p = parts[i]
            if p == 0:
                self.fg, self.bg, self.bold, self.rev = 7, 0, False, False
            elif p == 1:
                self.bold = True
            elif p == 22:
                self.bold = False
            elif p == 7:
                self.rev = True
            elif p == 27:
                self.rev = False
            elif 30 <= p <= 37:
                self.fg = p - 30
            elif p == 39:
                self.fg = 7
            elif 40 <= p <= 47:
                self.bg = p - 40
            elif p == 49:
                self.bg = 0
            elif 90 <= p <= 97:
                self.fg = (p - 90) + 8
            elif 100 <= p <= 107:
                self.bg = (p - 100) + 8
            elif p == 38 and i + 2 < len(parts) and parts[i + 1] == 5:
                self.fg = parts[i + 2]
                i += 2
            elif p == 48 and i + 2 < len(parts) and parts[i + 1] == 5:
                self.bg = parts[i + 2]
                i += 2
            i += 1

    def feed(self, raw: bytes) -> None:
        s = raw.decode("utf-8", errors="replace")
        for ch in s:
            if self.state == "TEXT":
                if ch == "\x1b":
                    self.state = "ESC"
                    self.esc_buf = ""
                elif ch == "\r":
                    self.c = 0
                elif ch == "\n":
                    if self.r + 1 < self.rows:
                        self.r += 1
                elif ch == "\x08":
                    if self.c > 0:
                        self.c -= 1
                elif ch == "\x0e":
                    self.g0_acs = True
                elif ch == "\x0f":
                    self.g0_acs = False
                elif ord(ch) >= 0x20:
                    self._put_ch(ch)
            elif self.state == "ESC":
                if ch == "[":
                    self.state = "CSI"
                    self.esc_buf = ""
                elif ch == "(":
                    self.state = "SCS0"
                elif ch == ")":
                    self.state = "SCS1"
                elif ch in (">", "=", "M"):
                    self.state = "TEXT"
                else:
                    self.state = "TEXT"
            elif self.state == "SCS0":
                self.g0_acs = (ch == "0")
                self.state = "TEXT"
            elif self.state == "SCS1":
                self.state = "TEXT"
            elif self.state == "CSI":
                if 0x40 <= ord(ch) <= 0x7E:
                    self._handle_csi(self.esc_buf, ch)
                    self.state = "TEXT"
                else:
                    self.esc_buf += ch

    def _handle_csi(self, buf: str, final: str) -> None:
        if buf.startswith("?"):
            return
        nums = []
        if buf:
            for tok in buf.split(";"):
                nums.append(int(tok) if tok.isdigit() else 0)
        p1 = nums[0] if len(nums) >= 1 else 0
        p2 = nums[1] if len(nums) >= 2 else 0
        if final in ("H", "f"):
            self.r = max(0, min(self.rows - 1, (p1 or 1) - 1))
            self.c = max(0, min(self.cols - 1, (p2 or 1) - 1))
        elif final == "A":
            self.r = max(0, self.r - (p1 or 1))
        elif final == "B":
            self.r = min(self.rows - 1, self.r + (p1 or 1))
        elif final == "C":
            self.c = min(self.cols - 1, self.c + (p1 or 1))
        elif final == "D":
            self.c = max(0, self.c - (p1 or 1))
        elif final == "G":
            self.c = max(0, min(self.cols - 1, (p1 or 1) - 1))
        elif final == "d":
            self.r = max(0, min(self.rows - 1, (p1 or 1) - 1))
        elif final == "J":
            if p1 == 2:
                for rr in range(self.rows):
                    for cc in range(self.cols):
                        self._clear_cell(rr, cc)
                self.r, self.c = 0, 0
            elif p1 == 0:
                for cc in range(self.c, self.cols):
                    self._clear_cell(self.r, cc)
                for rr in range(self.r + 1, self.rows):
                    for cc in range(self.cols):
                        self._clear_cell(rr, cc)
        elif final == "K":
            if p1 == 0:
                for cc in range(self.c, self.cols):
                    self._clear_cell(self.r, cc)
            elif p1 == 1:
                for cc in range(0, self.c + 1):
                    self._clear_cell(self.r, cc)
            elif p1 == 2:
                for cc in range(self.cols):
                    self._clear_cell(self.r, cc)
        elif final == "m":
            self._apply_sgr(buf)
        elif final == "X":
            cnt = p1 or 1
            for k in range(cnt):
                if self.c + k < self.cols:
                    self._clear_cell(self.r, self.c + k)
        elif final == "b" and self.c > 0:
            prev = self.grid[self.r][self.c - 1]
            for _ in range(p1 or 1):
                if 0 <= self.c < self.cols:
                    self.grid[self.r][self.c] = prev
                    if self.c + 1 < self.cols:
                        self.c += 1

    def text(self) -> str:
        return "\n".join("".join(cell[0] for cell in row) for row in self.grid)

    def to_ansi(self) -> bytes:
        out = ["\x1b[2J\x1b[H"]
        prev_style = None
        for r in range(self.rows):
            out.append(f"\x1b[{r + 1};1H")
            for c in range(self.cols):
                ch, fg, bg, bold, rev = self.grid[r][c]
                style = (fg, bg, bold, rev)
                if style != prev_style:
                    fg_code = f"38;5;{fg}" if fg >= 16 else (f"{30 + fg}" if fg < 8 else f"{90 + (fg - 8)}")
                    bg_code = f"48;5;{bg}" if bg >= 16 else (f"{40 + bg}" if bg < 8 else f"{100 + (bg - 8)}")
                    seq = ["0"]
                    if bold:
                        seq.append("1")
                    if rev:
                        seq.append("7")
                    seq.append(fg_code)
                    seq.append(bg_code)
                    out.append(f"\x1b[{';'.join(seq)}m")
                    prev_style = style
                out.append(ch)
        out.append("\x1b[0m\r\n")
        return "".join(out).encode("utf-8")


def drain_and_wait(master_fd: int, scr: AnsiScreen, needle: str, timeout: float = 4.0) -> bytes:
    collected = bytearray()
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        rlist, _, _ = select.select([master_fd], [], [], 0.05)
        if master_fd in rlist:
            try:
                chunk = os.read(master_fd, 8192)
            except OSError:
                break
            if not chunk:
                break
            collected.extend(chunk)
            scr.feed(chunk)
            if needle and needle in scr.text():
                # Drain any immediate trailing repaint bytes
                time.sleep(0.05)
                while True:
                    r2, _, _ = select.select([master_fd], [], [], 0.02)
                    if master_fd not in r2:
                        break
                    try:
                        more = os.read(master_fd, 8192)
                    except OSError:
                        break
                    if not more:
                        break
                    collected.extend(more)
                    scr.feed(more)
                return bytes(collected)
    raise AssertionError(f"Timed out waiting for {needle!r}; screen was:\n{scr.text()}")


def drain_quiet(master_fd: int, scr: AnsiScreen, settle: float = 0.2) -> None:
    deadline = time.monotonic() + settle
    while time.monotonic() < deadline:
        rlist, _, _ = select.select([master_fd], [], [], 0.04)
        if master_fd not in rlist:
            continue
        try:
            chunk = os.read(master_fd, 8192)
        except OSError:
            break
        if not chunk:
            break
        scr.feed(chunk)


def save_cap(cap_dir: str, name: str, scr: AnsiScreen) -> None:
    if cap_dir:
        with open(os.path.join(cap_dir, f"ncurses_{name}.ansi"), "wb") as f:
            f.write(scr.to_ansi())


def main() -> int:
    exe = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else "./build/oyk-node")
    cap_dir = os.environ.get("OYK_UI_CAPTURE_DIR", "")
    if cap_dir:
        os.makedirs(cap_dir, exist_ok=True)

    probe = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    probe.bind(("127.0.0.1", 0))
    udp_port = probe.getsockname()[1]
    probe.close()

    tmp = tempfile.mkdtemp(prefix="oyk_ncurses_ui_")
    try:
        os.makedirs(os.path.join(tmp, "incoming", "R3MOTE-1"), exist_ok=True)
        os.makedirs(os.path.join(tmp, "files", "bulletins"), exist_ok=True)
        with open(os.path.join(tmp, "incoming", "R3MOTE-1", "fieldday.txt"), "w", encoding="utf-8") as f:
            f.write("Field Day 2026 operating plan and frequencies.\n")
        with open(os.path.join(tmp, "files", "bulletins", "welcome.txt"), "w", encoding="utf-8") as f:
            f.write("Welcome to N0CALL-11 Packet BBS Files Area.\n")
        with open(os.path.join(tmp, "files", "README.TXT"), "w", encoding="utf-8") as f:
            f.write("OYK NODE BBS File Index\n")
        cfg_path = os.path.join(tmp, "node.cfg")
        with open(cfg_path, "w", encoding="utf-8") as f:
            f.write(
                f"[node]\n"
                f"callsign = N0CALL-7\n"
                f"alias = OYKNOD\n"
                f"terminal_ssid = 1\n"
                f"logpath = logs\n"
                f"banlist = banlist.cfg\n"
                f"welcome = Welcome to N0CALL-7\n\n"
                f"[bbs]\n"
                f"enabled = true\n"
                f"callsign = N0CALL-11\n"
                f"files_path = files\n\n"
                f"[chat]\n"
                f"enabled = true\n"
                f"callsign = N0CALL-12\n\n"
                f"[interface axudp0]\n"
                f"type = axudp\n"
                f"bind_host = 127.0.0.1\n"
                f"bind_port = {udp_port}\n\n"
                f"[peer remote0]\n"
                f"callsign = R3MOTE-7\n"
                f"description = Remote PoPT Node\n"
                f"interface = axudp0\n"
                f"host = 12.34.56.78\n"
                f"allow_inbound = true\n"
                f"allow_outbound = true\n"
            )

        master_fd, slave_fd = pty.openpty()
        fcntl.ioctl(slave_fd, termios.TIOCSWINSZ, struct.pack("HHHH", ROWS, COLS, 0, 0))
        env = os.environ.copy()
        env["TERM"] = "xterm-256color"
        env["COLUMNS"] = str(COLS)
        env["LINES"] = str(ROWS)
        env["OYK_UI_YAPP_DEMO"] = "1"

        proc = subprocess.Popen(
            [exe, "--config", cfg_path],
            stdin=slave_fd,
            stdout=slave_fd,
            stderr=slave_fd,
            cwd=tmp,
            env=env,
            close_fds=True,
        )
        os.close(slave_fd)

        scr = AnsiScreen()
        try:
            drain_and_wait(master_fd, scr, "axudp0")

            # Inject a real AXUDP SABM so Main/Kick/Auto-Learned Exit show live state
            sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            sock.sendto(build_sabm_packet("N0CALL-7", "R3MOTE-1"), ("127.0.0.1", udp_port))
            sock.close()

            drain_and_wait(master_fd, scr, "R3MOTE-1")
            drain_quiet(master_fd, scr, 0.25)
            main_lines = scr.text().splitlines()
            assert "Ready." in main_lines[-1] and "INCOMING: ALLOW" in main_lines[-1], (
                f"Bottom status bar missing Ready./INCOMING: ALLOW:\n{scr.text()}"
            )
            save_cap(cap_dir, "main", scr)

            # 1a. Closed-menu single-letter hotkeys must be ignored when menu is closed
            for key in (b"s", b"m", b"q", b"t", b"f", b"?"):
                os.write(master_fd, key)
            drain_quiet(master_fd, scr, 0.15)
            main_txt = scr.text()
            assert "Node Settings" not in main_txt, f"Closed-menu key opened Settings:\n{main_txt}"
            assert "[A] Allow Incoming" not in main_txt, f"Closed-menu 'm' opened menu:\n{main_txt}"
            assert "Auto-Learned Peers" not in main_txt, f"Closed-menu 'q' opened Exit:\n{main_txt}"

            # 1b. Node Dropdown Menu via Ctrl-N and switching to Help menu via Right/Left arrows
            os.write(master_fd, b"\x0e")
            drain_and_wait(master_fd, scr, "[A] Allow Incoming")
            drain_quiet(master_fd, scr, 0.1)
            assert "[P] Peers" not in scr.text() and "[H] Theme" not in scr.text(), (
                f"Duplicated Peers/Theme shortcuts still in Node menu:\n{scr.text()}"
            )
            assert "[B] Kick / Ban Users..." in scr.text(), (
                f"Consolidated Kick/Ban missing in menu:\n{scr.text()}"
            )
            assert "[?] About" not in scr.text(), (
                f"About should live in Help menu, not Node menu:\n{scr.text()}"
            )
            save_cap(cap_dir, "menu", scr)
            os.write(master_fd, b"\x1bOC")
            drain_and_wait(master_fd, scr, "[H] Terminal Hotkey Help...")
            assert "[?] About OYK Node..." in scr.text(), (
                f"About item missing in Help menu:\n{scr.text()}"
            )
            os.write(master_fd, b"\x1bOD")
            drain_and_wait(master_fd, scr, "[A] Allow Incoming")
            os.write(master_fd, b"\x1b")
            drain_and_wait(master_fd, scr, "Radio Interfaces")

            # 2. Consolidated Bans -> Kick -> Ban modals (via Ctrl-N -> b)
            os.write(master_fd, b"\x0eb")
            drain_and_wait(master_fd, scr, "Existing Bans")
            drain_quiet(master_fd, scr, 0.15)
            save_cap(cap_dir, "bans", scr)

            # Open Kick picker (default focused button Kick...): test autocomplete, no-loop backspace, arrow copy
            os.write(master_fd, b"\r")
            drain_and_wait(master_fd, scr, "Kick Connected User")
            drain_quiet(master_fd, scr, 0.15)
            assert "R3MOTE-1" in scr.text() and "Since" in scr.text(), (
                f"Inbound user or Since missing in Kick modal:\n{scr.text()}"
            )
            os.write(master_fd, b"r")
            drain_and_wait(master_fd, scr, "R3MOTE")
            os.write(master_fd, b"\x7f")
            drain_quiet(master_fd, scr, 0.1)
            os.write(master_fd, b"\x1bOB")
            drain_and_wait(master_fd, scr, "R3MOTE")
            drain_quiet(master_fd, scr, 0.1)
            save_cap(cap_dir, "kick", scr)
            os.write(master_fd, b"\x1b")
            drain_and_wait(master_fd, scr, "Existing Bans")

            # Open Ban picker ('b' shortcut inside Existing Bans)
            os.write(master_fd, b"b")
            drain_and_wait(master_fd, scr, "Ban Callsign")
            drain_quiet(master_fd, scr, 0.15)
            assert "Duration:" in scr.text() and "Soft" in scr.text(), (
                f"Inline Ban options missing:\n{scr.text()}"
            )
            save_cap(cap_dir, "ban", scr)
            os.write(master_fd, b"\x1b")
            drain_and_wait(master_fd, scr, "Existing Bans")
            os.write(master_fd, b"\x1b")
            drain_quiet(master_fd, scr, 0.15)

            # 4. Settings (All 8 Canonical Tabs) + strict modal preemption
            os.write(master_fd, b"\x0es")
            drain_and_wait(master_fd, scr, "Node Settings")
            drain_quiet(master_fd, scr, 0.15)
            # Preemption check: global hotkeys Ctrl-N, F10, F9 must NOT open menu/terminal over Settings
            for gkey in (b"\x0e", b"\x1b[21~", b"\x1b[20~"):
                os.write(master_fd, gkey)
            drain_quiet(master_fd, scr, 0.1)
            assert "Node Settings" in scr.text() and "Ctrl-A Z:Help" not in scr.text(), (
                f"Global hotkey bypassed open Settings modal:\n{scr.text()}"
            )
            save_cap(cap_dir, "settings", scr)

            os.write(master_fd, b"2")
            drain_and_wait(master_fd, scr, "Enable Packet BBS")
            drain_quiet(master_fd, scr, 0.1)
            save_cap(cap_dir, "settings_bbs", scr)

            os.write(master_fd, b"3")
            drain_and_wait(master_fd, scr, "Enable Multi-User CHAT")
            drain_quiet(master_fd, scr, 0.1)
            save_cap(cap_dir, "settings_chat", scr)

            # 5. Settings Ifaces + Add Interface Wizard (Steps 1..4)
            os.write(master_fd, b"4")
            drain_and_wait(master_fd, scr, "axudp0")
            drain_quiet(master_fd, scr, 0.1)
            save_cap(cap_dir, "settings_ifaces", scr)

            os.write(master_fd, b"a")
            drain_and_wait(master_fd, scr, "Add Interface")
            drain_quiet(master_fd, scr, 0.1)
            save_cap(cap_dir, "add_iface_1", scr)

            os.write(master_fd, b"\r")
            drain_and_wait(master_fd, scr, "Interface ID")
            drain_quiet(master_fd, scr, 0.1)
            save_cap(cap_dir, "add_iface_2", scr)

            os.write(master_fd, b"\r")
            drain_and_wait(master_fd, scr, "Same-Iface Fwd")
            drain_quiet(master_fd, scr, 0.15)
            save_cap(cap_dir, "add_iface_3", scr)

            os.write(master_fd, b"\r")
            drain_and_wait(master_fd, scr, "Review interface")
            drain_quiet(master_fd, scr, 0.1)
            save_cap(cap_dir, "add_iface_4", scr)

            os.write(master_fd, b"\x1b")
            drain_and_wait(master_fd, scr, "Node Settings")

            # 6. Edit Interface Single View
            os.write(master_fd, b"e")
            drain_and_wait(master_fd, scr, "Edit Interface")
            drain_quiet(master_fd, scr, 0.15)
            save_cap(cap_dir, "edit_iface", scr)
            os.write(master_fd, b"\x1b")
            drain_and_wait(master_fd, scr, "Node Settings")

            # 7. Peers Tab
            os.write(master_fd, b"5")
            drain_and_wait(master_fd, scr, "R3MOTE-7")
            drain_quiet(master_fd, scr, 0.15)
            save_cap(cap_dir, "peers", scr)

            # 8. Edit Peer Modal
            os.write(master_fd, b"e")
            drain_and_wait(master_fd, scr, "Edit Peer")
            drain_quiet(master_fd, scr, 0.15)
            save_cap(cap_dir, "edit_peer", scr)
            os.write(master_fd, b"\x1b")
            drain_and_wait(master_fd, scr, "Node Settings")

            os.write(master_fd, b"6")
            drain_and_wait(master_fd, scr, "Enable Rig Control")
            drain_quiet(master_fd, scr, 0.1)
            save_cap(cap_dir, "settings_rig", scr)

            os.write(master_fd, b"7")
            drain_and_wait(master_fd, scr, "Enable Line Printer")
            drain_quiet(master_fd, scr, 0.1)
            save_cap(cap_dir, "settings_printer", scr)

            # 8b. Settings Tab 8 (Theme live preview whole-screen repaint + [X] close)
            os.write(master_fd, b"8")
            drain_and_wait(master_fd, scr, "Role")
            drain_quiet(master_fd, scr, 0.15)
            theme_txt = scr.text()
            assert "Node Settings" in theme_txt and "8:Thm" in theme_txt, f"Missing 8:Thm tab in Theme settings:\n{theme_txt}"
            assert " X " in theme_txt.splitlines()[2], f"Missing X close button in Settings modal title bar:\n{theme_txt}"
            save_cap(cap_dir, "settings_theme", scr)

            # Switch dark -> light and confirm BOTH background console & foreground modal change bg
            dark_bg_cell = scr.grid[10][1][2]
            dark_dlg_cell = scr.grid[5][7][2]
            os.write(master_fd, b"\x1bOC")
            drain_and_wait(master_fd, scr, "Previewing 'light'")
            drain_quiet(master_fd, scr, 0.1)
            light_bg_cell = scr.grid[10][1][2]
            light_dlg_cell = scr.grid[5][7][2]
            assert light_bg_cell != dark_bg_cell, f"Background console did not repaint on theme switch ({dark_bg_cell} -> {light_bg_cell})"
            assert light_dlg_cell != dark_dlg_cell, f"Foreground Theme modal did not repaint on theme switch ({dark_dlg_cell} -> {light_dlg_cell})"
            os.write(master_fd, b"\x1bOD")
            drain_and_wait(master_fd, scr, "Previewing 'dark'")
            drain_quiet(master_fd, scr, 0.1)
            assert scr.grid[10][1][2] == dark_bg_cell, "Background console did not revert on dark switch"
            assert scr.grid[5][7][2] == dark_dlg_cell, "Foreground modal did not revert on dark switch"

            os.write(master_fd, b"\x1b[<0;74;3M\x1b[<0;74;3m")
            drain_and_wait(master_fd, scr, "Radio Interfaces")
            assert "Node Settings" not in scr.text(), f"Settings modal did not close on [X] click:\n{scr.text()}"

            # 8d. Local Packet Terminal: Ctrl+A B BBS, Ctrl+A Z Help Overlay, EOL cycle, CHAT / passthrough
            os.write(master_fd, b"\t")
            drain_and_wait(master_fd, scr, "Ctrl-A Z:Help")
            assert "| CR" in scr.text(), f"Missing CR EOL indicator:\n{scr.text()}"
            os.write(master_fd, b"\x01b")
            drain_and_wait(master_fd, scr, "Packet BBS")
            os.write(master_fd, b"HELP\r")
            drain_and_wait(master_fd, scr, "BBS")
            drain_quiet(master_fd, scr, 0.2)
            save_cap(cap_dir, "terminal", scr)
            os.write(master_fd, b"\x01z")
            drain_and_wait(master_fd, scr, "Terminal Hotkey Help")
            drain_quiet(master_fd, scr, 0.1)
            save_cap(cap_dir, "terminal_help", scr)
            os.write(master_fd, b"e")
            drain_and_wait(master_fd, scr, "| CR*")
            os.write(master_fd, b"\x01e")
            drain_and_wait(master_fd, scr, "| LF*")
            os.write(master_fd, b"\x01e")
            drain_and_wait(master_fd, scr, "| CRLF*")
            os.write(master_fd, b"\x01e")
            drain_and_wait(master_fd, scr, "| CR")
            os.write(master_fd, b"\x01t")
            drain_and_wait(master_fd, scr, "Packet Chat")
            os.write(master_fd, b"/h\r")
            drain_and_wait(master_fd, scr, "/q")
            os.write(master_fd, b"/u\r")
            drain_quiet(master_fd, scr, 0.15)
            os.write(master_fd, b"\x1bOR")
            drain_and_wait(master_fd, scr, "YAPP Upload - Select File")
            drain_quiet(master_fd, scr, 0.1)
            save_cap(cap_dir, "yapp_upload", scr)
            os.write(master_fd, b"\x1b")
            drain_and_wait(master_fd, scr, "Ctrl-A Z:Help")
            os.write(master_fd, b"\x1b[18~")
            drain_and_wait(master_fd, scr, "YAPP Download Transfer")
            drain_quiet(master_fd, scr, 0.1)
            save_cap(cap_dir, "yapp_download", scr)
            os.write(master_fd, b"\x1b")
            drain_and_wait(master_fd, scr, "Ctrl-A Z:Help")
            os.write(master_fd, b"\x1b")
            drain_and_wait(master_fd, scr, "Returned to Operator Console")

            # 8e. Manage BBS Files Area dual-pane jailed modal (via Ctrl-N -> f)
            os.write(master_fd, b"\x0ef")
            drain_and_wait(master_fd, scr, "Manage BBS Files Area")
            assert "<UP>" not in scr.text(), f"Parent '..' must not appear at root:\n{scr.text()}"
            os.write(master_fd, b"\r")
            drain_and_wait(master_fd, scr, "fieldday.txt")
            assert "<UP>" in scr.text(), f"Parent '..' missing inside Incoming subdir:\n{scr.text()}"
            drain_quiet(master_fd, scr, 0.1)
            save_cap(cap_dir, "files", scr)
            os.write(master_fd, b"\x1b")
            drain_and_wait(master_fd, scr, "F9:Terminal")

            # 8f. About OYK-Node modal & Console Help->H (via Help menu: Alt-H -> h / ?)
            os.write(master_fd, b"\x1bhh")
            drain_and_wait(master_fd, scr, "Terminal Hotkey Help")
            os.write(master_fd, b"\x1b")
            drain_and_wait(master_fd, scr, "F9:Terminal")
            os.write(master_fd, b"\x1bh?")
            drain_and_wait(master_fd, scr, "About OYK")
            drain_quiet(master_fd, scr, 0.1)
            save_cap(cap_dir, "about", scr)
            os.write(master_fd, b"\x1b")
            drain_and_wait(master_fd, scr, "F9:Terminal")

            # 8c. Mouse support: SGR click on " Node " (row 1, col 4 1-based) opens Node menu,
            # wheel down selects item 2, right-click closes menu cleanly.
            os.write(master_fd, b"\x1b[<0;4;1M\x1b[<0;4;1m")
            drain_and_wait(master_fd, scr, "[A] Allow Incoming")
            os.write(master_fd, b"\x1b[<65;5;5M")
            os.write(master_fd, b"\x1b[<2;5;5M\x1b[<2;5;5m")
            drain_and_wait(master_fd, scr, "Radio Interfaces")
            assert "[A] Allow Incoming" not in scr.text(), f"Node menu did not close on right-click:\n{scr.text()}"

            # 9. Auto-Learned Peers Exit Modal (via Ctrl-N -> x) + verify 73 de N0CALL-7 stdout sign-off
            os.write(master_fd, b"\x0ex")
            drain_and_wait(master_fd, scr, "Auto-Learned Peers")
            drain_quiet(master_fd, scr, 0.15)
            save_cap(cap_dir, "exit", scr)
            os.write(master_fd, b"d")

            tail = bytearray()
            deadline = time.monotonic() + 5.0
            while time.monotonic() < deadline:
                rlist, _, _ = select.select([master_fd], [], [], 0.1)
                if master_fd in rlist:
                    try:
                        chunk = os.read(master_fd, 4096)
                    except OSError:
                        break
                    if not chunk:
                        break
                    tail.extend(chunk)
                elif proc.poll() is not None:
                    break
            rc = proc.wait(timeout=3)
            tail_txt = tail.decode("utf-8", errors="replace")
            assert rc == 0, f"Unexpected ncurses exit code: {rc}\nOutput tail:\n{tail_txt[-4000:]}"
            assert "73 de N0CALL-7" in tail_txt, f"Missing sign-off in stdout: {tail_txt!r}"
        finally:
            os.close(master_fd)
            if proc.poll() is None:
                proc.terminate()
                proc.wait(timeout=3)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)

    print("[PASS] test_ncurses_ui.py")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
