#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 KR4OYK - David Kuder
"""Cross-TUI parity validator checking canonical layout invariants across all TUI captures."""

import json
import os
import re
import sys

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
if SCRIPT_DIR not in sys.path:
    sys.path.insert(0, SCRIPT_DIR)

import render_ui_png as rup  # noqa: E402

BUTTON_RE = re.compile(r"\[ ([^\[\]]*?\S[^\[\]]*?) \]")
BUTTON_FLOWS = ("add_iface_1", "add_iface_2", "add_iface_3", "add_iface_4",
                "edit_iface", "edit_peer", "bans", "kick", "ban",
                "exit", "yapp_upload", "yapp_download")


def ansi_to_lines_and_bg(path: str):
    with open(path, "rb") as f:
        rgb_grid = rup.parse_ansi_screen(f.read())
    lines = ["".join(cell[0] for cell in row) for row in rgb_grid]
    bg_grid = [[cell[2] for cell in row] for row in rgb_grid]
    return lines, bg_grid


def dosbuf_to_lines_and_bg(path: str):
    with open(path, "rb") as f:
        raw = f.read()
    row_bytes = rup.COLS * 2
    rows = len(raw) // row_bytes
    lines = []
    bg_grid = []
    idx = 0
    for _ in range(rows):
        chars = []
        bgs = []
        for _ in range(rup.COLS):
            code = raw[idx]
            attr = raw[idx + 1]
            idx += 2
            chars.append(rup.CP437_UNICODE.get(code, chr(code) if 0x20 <= code <= 0x7E else " "))
            bgs.append((attr >> 4) & 0x0F)
        lines.append("".join(chars))
        bg_grid.append(bgs)
    return lines, bg_grid


def meta_to_lines_and_bg(path: str):
    with open(path, "r", encoding="utf-8") as f:
        data = json.load(f)
    return data.get("lines", []), None


def load_port_captures(cap_dir: str) -> dict:
    ports = {}
    for fname in sorted(os.listdir(cap_dir)):
        fpath = os.path.join(cap_dir, fname)
        if fname.endswith(".ansi"):
            stem = fname[:-5]
            loader = ansi_to_lines_and_bg
        elif fname.endswith(".dosbuf"):
            stem = fname[:-7]
            loader = dosbuf_to_lines_and_bg
        elif fname.endswith(".meta.json"):
            stem = fname[:-10]
            loader = meta_to_lines_and_bg
        else:
            continue
        for prefix in ("ncurses", "vt100", "dos_gfx", "dos", "tinytmux", "picoterm", "pico", "esp32c6", "lyra", "ti99"):
            tag = prefix + "_"
            if stem.startswith(tag):
                flow = stem[len(tag):]
                ports.setdefault(prefix, {})[flow] = loader(fpath)
                break
    return ports


def _find_modal_button_row(lines: list, bg_grid):
    """Locate (row_idx, left_b, right_b, modal_bg) for the frontmost modal's bottom button row."""
    border_chars = set("|│║")
    corner_bl = set("+└╚")
    corner_br = set("+┘╝")
    hdiv_l = set("+├╟")
    horiz_chars = set("-─═")
    candidates = []
    for r_idx in range(len(lines) - 2, 2, -1):
        row = lines[r_idx]
        above = lines[r_idx - 1]
        below = lines[r_idx + 1]
        if r_idx >= len(bg_grid):
            continue
        for c in range(1, len(row)):
            if not (row[c] in border_chars and c < len(below) and below[c] in corner_bl
                    and c < len(above) and above[c] in hdiv_l):
                continue
            left_b = c
            right_b = -1
            for rc in range(len(row) - 2, left_b, -1):
                if row[rc] in border_chars and rc < len(below) and below[rc] in corner_br:
                    right_b = rc
                    break
            if right_b <= left_b + 3:
                continue
            if not all(k < len(below) and below[k] in horiz_chars for k in range(left_b + 1, right_b)):
                continue
            samples = []
            for sr in range(max(2, r_idx - 3), r_idx + 1):
                if sr < len(lines) and sr < len(bg_grid):
                    sline = lines[sr]
                    sbg = bg_grid[sr]
                    for sc in range(left_b + 1, min(right_b, len(sline), len(sbg))):
                        if sline[sc] == " ":
                            samples.append(sbg[sc])
            if not samples:
                continue
            modal_bg = max(set(samples), key=samples.count)
            candidates.append((r_idx, left_b, right_b, modal_bg))
    if not candidates:
        return None
    # Prefer nested frontmost modal (narrower box drawn inside an outer modal's bounds)
    return min(candidates, key=lambda item: (item[2] - item[1], -item[0]))


def check_button_tightness(port: str, flow: str, lines: list, bg_grid, errors: list) -> None:
    if bg_grid is None or flow not in BUTTON_FLOWS:
        return
    border_chars = set("|│║")
    if port == "vt100":
        found_buttons = 0
        for r_idx, line in enumerate(lines):
            if r_idx < 3 or r_idx >= len(bg_grid):
                continue
            matches = list(BUTTON_RE.finditer(line))
            if not matches:
                continue
            bg_row = bg_grid[r_idx]
            first_s = matches[0].start()
            last_e = matches[-1].end()
            left_b = max((c for c in range(first_s) if line[c] in border_chars), default=-1)
            right_b = min((c for c in range(last_e, len(line)) if line[c] in border_chars), default=-1)
            if left_b < 0 or right_b <= left_b:
                continue
            for m in matches:
                found_buttons += 1
                s, e = m.start(), m.end()
                if s - 1 <= left_b or e >= right_b or line[s - 1] != " " or line[e] != " ":
                    errors.append(f"[{port}/{flow}] row {r_idx}: mono button {m.group(0)!r} missing 1-cell padding")
        if found_buttons == 0:
            errors.append(f"[{port}/{flow}] expected canonical ' [ Label ] ' button controls")
        return

    found_row = _find_modal_button_row(lines, bg_grid)
    if found_row is None:
        return
    r_idx, left_b, right_b, modal_bg = found_row
    line = lines[r_idx]
    bg_row = bg_grid[r_idx]
    spans = []
    c = left_b + 1
    end_c = min(right_b, len(line), len(bg_row))
    while c < end_c:
        if bg_row[c] != modal_bg:
            s = c
            bval = bg_row[c]
            while c < end_c and bg_row[c] == bval:
                c += 1
            seg = line[s:c]
            if seg.strip():
                spans.append((s, c, seg))
        else:
            c += 1
    if not spans:
        errors.append(f"[{port}/{flow}] expected colored modal button controls on row {r_idx}")
        return
    prev_end = None
    for s, e, seg in spans:
        if "[" in seg or "]" in seg:
            errors.append(f"[{port}/{flow}] row {r_idx}: color button {seg!r} must not use [ ] brackets")
        if len(seg) < 3 or seg[0] != " " or seg[-1] != " ":
            errors.append(f"[{port}/{flow}] row {r_idx}: color button {seg!r} missing 1-cell padding")
        if prev_end is not None and (s - prev_end) < 2:
            errors.append(f"[{port}/{flow}] row {r_idx}: button {seg!r} lacks >=2 gap cells")
        prev_end = e


def check_flow(port: str, flow: str, lines: list, bg_grid, errors: list) -> None:
    text = "\n".join(lines)
    row0 = lines[0] if lines else ""
    is_mono = (port in ("vt100", "picoterm"))

    def need(sub: str, desc: str = "") -> None:
        if sub not in text:
            errors.append(f"[{port}/{flow}] missing {desc or repr(sub)}")

    if flow in ("settings", "settings_bbs", "settings_chat", "settings_ifaces",
                "settings_rig", "settings_printer", "add_iface", "add_iface_1",
                "add_iface_2", "add_iface_3", "add_iface_4", "edit_iface",
                "peers", "edit_peer", "bans", "kick", "terminate", "ban", "exit",
                "settings_theme", "terminal_help", "files",
                "yapp_upload", "yapp_download", "about"):
        # Inspect modal top border rows (exclude row 0 menu bar)
        top_border_ok = any((" X " in ln) for ln in lines[1:])
        has_mono_x = ("[X]" in text)
        if port.startswith("picocalc"):
            if has_mono_x:
                errors.append(f"[{port}/{flow}] forbidden '[X]' close button on mouseless PicoCalc modal")
        elif is_mono:
            if not has_mono_x:
                errors.append(f"[{port}/{flow}] missing monochrome modal close button '[X]'")
        else:
            if has_mono_x:
                errors.append(f"[{port}/{flow}] forbidden bracketed '[X]' close button on color TUI modal")
            if not top_border_ok:
                errors.append(f"[{port}/{flow}] missing modal close button ' X '")
    elif flow in ("main", "terminal"):
        if "[X]" in text:
            errors.append(f"[{port}/{flow}] unexpected '[X]' close button outside modal")

    if flow == "main":
        if "Node" not in row0 or "Help" not in row0:
            errors.append(f"[{port}/main] Row 1 missing 'Node'/'Help' menu bar: {row0!r}")
        if "F9:Terminal" not in row0 or "F10:Menu" not in row0:
            errors.append(f"[{port}/main] Row 1 missing 'F9:Terminal'/'F10:Menu' hint: {row0!r}")
        if is_mono:
            if "[INCOMING:" in text:
                errors.append(f"[{port}/main] monochrome status bar must not wrap INCOMING in brackets")
            if "| INCOMING: ALLOW" not in text and "| INCOMING: DENY" not in text:
                errors.append(f"[{port}/main] monochrome status bar missing '| INCOMING: ALLOW/DENY' separator")
        need("Interfaces")
        need("Last 5")
        need("Active Connections")
        need("Activity Log")
    elif flow == "menu":
        need("Allow Incoming")
        need("Settings")
        if "About OYK" in text:
            errors.append(f"[{port}/menu] Node Menu must omit 'About OYK' (belongs in Help menu)")
    elif flow in ("settings", "settings_bbs", "settings_chat", "settings_ifaces",
                  "settings_rig", "settings_printer"):
        if "Node" not in row0:
            errors.append(f"[{port}/{flow}] Settings must float over main console (Row 1 missing 'Node'): {row0!r}")
        need("Node Settings")
        for tab in ("1:Node", "2:BBS", "3:CHAT", "4:Ifaces", "5:Peers", "6:Rig"):
            need(tab, f"canonical tab {tab}")
        has_7_prn = ("7:Prn" in text) and ("8:Thm" in text or "8:Theme" in text)
        has_7_no_prn = ("7:Thm" in text or "7:Theme" in text) and (port.startswith("picocalc") or port == "picoterm")
        if not (has_7_prn or has_7_no_prn):
            errors.append(f"[{port}/{flow}] missing canonical Theme tab ('8:Thm'/'8:Theme' or '7:Thm')")
        if flow == "settings_bbs":
            need("BBS")
        elif flow == "settings_chat":
            need("CHAT")
        elif flow == "settings_ifaces":
            need("axudp")
        elif flow == "settings_rig":
            need("Rig")
        elif flow == "settings_printer":
            need("Printer")
    elif flow == "add_iface_1":
        need("Add Interface")
        need("axudp")
    elif flow == "add_iface_2":
        need("Add Interface")
        need("Interface ID")
    elif flow in ("add_iface", "add_iface_3"):
        need("Add Interface")
        need("Same-Iface")
    elif flow == "add_iface_4":
        need("Add Interface")
        need("Review")
    elif flow == "about":
        need("About OYK")
        need("Radio Protocols:")
        if "GPL-3.0 or later" not in text and "GPL-3.0-or-later" not in text:
            errors.append(f"[{port}/{flow}] missing GPL-3.0 license notice")
        need(".-------------.", "ASCII logo top")
        need("O Y K", "ASCII logo O Y K")
        need("N O D E", "ASCII logo N O D E")
    elif flow == "edit_iface":
        need("Edit Interface")
        need("Same-Iface")
    elif flow == "peers":
        need("5:Peers")
        need("ID")
        need("Callsign")
    elif flow == "edit_peer":
        need("Edit Peer")
        need("Allow Inbound")
        need("Allow Outbound")
    elif flow == "bans":
        need("Existing Bans")
        need("Callsign")
    elif flow == "kick":
        need("Kick Connected User")
        need("Callsign")
        need("Since")
    elif flow == "yapp_upload":
        need("YAPP Upload")
        need("Upload")
    elif flow == "yapp_download":
        need("YAPP Download")
        need("%")
        need("bytes")
    elif flow == "ban":
        if "Ban Callsign" not in text and "Ban / Unban Callsign" not in text:
            errors.append(f"[{port}/{flow}] missing 'Ban Callsign' / 'Ban / Unban Callsign'")
        need("Callsign")
    elif flow == "exit":
        need("Auto-Learned Peers")
    elif flow == "settings_theme":
        need("Node Settings")
        if ("8:Thm" not in text and "8:Theme" not in text
                and not ((port.startswith("picocalc") or port == "picoterm") and ("7:Thm" in text or "7:Theme" in text))):
            errors.append(f"[{port}/{flow}] missing canonical Theme tab")
        if is_mono:
            need("Theme Mode")
        else:
            need("Preview")
        need("Lt/Rt:")
    elif flow == "terminal":
        if "Node" not in row0 or "Help" not in row0 or "F9:Console" not in row0 or "F10:Menu" not in row0:
            errors.append(f"[{port}/terminal] Row 1 missing unified terminal menu bar: {row0!r}")
        need("Ctrl-A Z:Help", "Ctrl-A Help hint")
        need("Echo:", "Echo status indicator")
        if ("| CR" not in text and "| LF" not in text and "| CRLF" not in text):
            errors.append(f"[{port}/terminal] missing EOL indicator ('| CR'/'| LF'/'| CRLF')")
        if "Terminal Output" in text:
            errors.append(f"[{port}/terminal] forbidden inner 'Terminal Output' box label")
    elif flow == "terminal_help":
        need("Terminal Hotkey Help")
        need("Command prefix: Ctrl-A")
        need("Z / ?")
    elif flow == "files":
        need("Incoming:")
        need("Files:")

    check_button_tightness(port, flow, lines, bg_grid, errors)


def main() -> int:
    if len(sys.argv) != 2:
        print("Usage: check_tui_parity.py <capture_dir>", file=sys.stderr)
        return 2
    cap_dir = sys.argv[1]
    ports = load_port_captures(cap_dir)
    if not ports:
        print(f"No TUI captures found in {cap_dir}", file=sys.stderr)
        return 1

    errors = []
    for port, flows in sorted(ports.items()):
        for flow, (lines, bg_grid) in sorted(flows.items()):
            check_flow(port, flow, lines, bg_grid, errors)

    if errors:
        print("Cross-TUI parity check FAILED:", file=sys.stderr)
        for e in errors:
            print("  -", e, file=sys.stderr)
        return 1

    summary = ", ".join(f"{p}({len(f)})" for p, f in sorted(ports.items()))
    print(f"[PASS] Cross-TUI parity check passed: {summary}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
