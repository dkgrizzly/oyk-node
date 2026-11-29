<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 KR4OYK - David Kuder -->

# Agent & Contributor Guidelines

This file defines mandatory rules for AI coding agents and contributors working in this repository.

## 1. SPDX & Copyright Headers

Every source, build, script, configuration, and documentation file created or modified in this repository MUST include an SPDX license identifier and copyright header matching the comment style of its neighboring files:

- **C++20 headers & sources** (`include/`, `src/`, `tests/test_node.cpp`):
  ```cpp
  // SPDX-License-Identifier: GPL-3.0-or-later
  // Copyright (C) 2026 KR4OYK - David Kuder
  ```
- **Portable C++98 / Windows RC files** (`ports/`, `tests/test_portable.cpp`):
  ```c
  /* SPDX-License-Identifier: GPL-3.0-or-later */
  /* Copyright (C) 2026 KR4OYK - David Kuder */
  ```
- **Scripts, CMake files, Makefiles, and `.cfg` files** (`CMakeLists.txt`, `makefile*`, `*.sh`, `configs/*.cfg`):
  ```sh
  # SPDX-License-Identifier: GPL-3.0-or-later
  # Copyright (C) 2026 KR4OYK - David Kuder
  ```
  *(For shell scripts with a shebang such as `#!/usr/bin/env bash`, keep the shebang on line 1 and place the SPDX and copyright lines immediately below it.)*
- **Markdown files** (`*.md`):
  ```markdown
  <!-- SPDX-License-Identifier: GPL-3.0-or-later -->
  <!-- Copyright (C) 2026 KR4OYK - David Kuder -->
  ```
- **Verbatim third-party documents** (`LICENSE`, `docs/specs/rfc*.txt`): Do NOT modify or prepend headers to verbatim external specification or license texts.

## 2. Language Convention

- Use **US English** spelling and phrasing consistently in all code identifiers, comments, documentation, and Git commit messages (for example: `color`, `behavior`, `initialize`, `license`, `center`).

## 3. Forking & Attribution Rules

When working in a **fork** of this repository:

1. **Preserve all attribution and licensing files**: Keep `LICENSE`, `AUTHORS`, and every existing `SPDX-License-Identifier` and `Copyright` line intact across all files.
2. **Append, never replace**: Add the fork owner's / user's copyright line **below** the existing copyright line(s) from this repository — **never** in place of them.
3. **Notify the user explicitly**: Tell the user when their copyright line has been added below the upstream copyright line(s) and that upstream attribution (`LICENSE`, `AUTHORS`, SPDX, and original copyright notices) has been preserved.

Example in a forked C++ file:
```cpp
// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 KR4OYK - David Kuder
// Copyright (C) 2026 <Fork Author Name>
```

## 4. Technical Invariants

- **Build & verify**: Run `cmake --build build -j && ctest --test-dir build --output-on-failure` (or `./scripts/ci.sh --quick` for SPDX, docs, secrets, `1,024 B` portable stack check, `-DOYK_WERROR=ON`, and `-DOYK_SANITIZE=ON` ASan/UBSan checks) after changes.
- **Portable core (`ports/compat/`)**: Must remain strict C++98 with zero STL, zero exceptions, zero RTTI, 16-bit-safe integer widths (`sizeof(int) == 2`), and every function's static stack frame within `<= 1,024` bytes (`python3 scripts/check_stack.py --limit 1024`).
- **Governance checks**: Keep `python3 scripts/check_spdx.py` and `python3 scripts/check_docs.py` passing cleanly whenever adding files or documentation.
- **Config line endings**: Config I/O must accept `CRLF`, `CR`, and `LF`, write `CRLF` by default on MS-DOS/Windows and `LF` on POSIX, preserve original line endings on write-back, and let `node.cfg`'s first line ending override mixed line endings without changing AX.25/KISS/Telnet wire protocols.
- **Opt-in ports**: Keep `BUILD_MSDOS_PORT`, `BUILD_MSDOS_GFX_PORT`, `BUILD_WIN16_PORT`, `BUILD_WINDOWS_PORT`, `BUILD_TINYTMUX_PORT`, `BUILD_PICO_PORT`, `BUILD_LYRA_PORT`, `BUILD_ESP32C6_PORT`, `BUILD_MACCLASSIC_PORT`, `BUILD_GSOS_PORT`, `BUILD_AMIGA_PORT`, `BUILD_ATARIST_PORT`, `BUILD_M88K_PORT`, `BUILD_ATT3B2_PORT`, `BUILD_TI99_PORT`, `BUILD_OPENVMS_PORT`, and `BUILD_OS2_PORT` `OFF` by default (`BUILD_MACOS_PORT` defaults `OFF` outside Apple hosts and `ON` on `APPLE`); `oyk-node-gtk` builds automatically when `libgtk2.0-dev` is installed.
- **Shared GUI & TUI middleware**: Keep cross-port menu schemas, screen titles, table columns, wizard validation rules, exit prompts, and theme controllers in `ports/compat/oyk_gui.*` (`oyk_gui_theme.cpp` for portable builds) alongside `ports/compat/oyk_tui.*` and `ports/compat/oyk_term.*` so GTK+ 2.0, Windows, Classic Macintosh, macOS, Amiga Workbench, and Atari ST stay synchronized. The ClockworkPi PicoCalc VT100 terminal emulator lives in the standalone submodule `third_party/oyk-vt100` (`dkgrizzly/oyk-vt100`).

## 5. Cross-Port Feature Parity & UI Consistency

- **Feature parity**: Whenever possible, maintain feature parity across all ports (POSIX ncurses, X11 GTK+ 2.0, Windows 16/32/64-bit, MS-DOS, Teensy 4.1 / TinyTMUX, Raspberry Pi Pico & ClockworkPi PicoCalc, Luckfox Lyra RT-Thread SMP & ClockworkPi PicoCalc, ESP32-C6 M5Stack Unit C6L, Classic Macintosh, Apple IIGS GS/OS, Amiga Workbench, Atari ST GEM, macOS, Android, and future ports). New functionality, configuration options, and operator workflows added to one port should be implemented across the other ports in the same change unless prevented by target hardware or OS constraints.
- **Family Lineage Rule**:
  - **TUI family** (`ncurses`, `vt100`, `dos`, `dos_gfx`, `tinytmux`, `pico`, `picocalc`, `lyra`, `picocalc_lyra`, `esp32c6`, `m88k`, `att3b2`, `ti99`, `openvms`, `os2`): Every TUI build MUST maintain visual, keyboard/mouse navigation, and unit-test parity with the TUI family via `ports/compat/oyk_tui.*` (`lyra` and `picocalc_lyra` enforce 23-screen parity via automated unit tests in `tests/test_lyra.cpp` and `oyk_lyra_tui_parity_test` without duplicating gallery screenshots in `docs/user/ui-gallery.md`; `m88k`, `att3b2`, and `openvms` console enforce 23-screen parity via `ports/sysv/sysv_tui.*`, `tests/test_m88k.cpp`, `tests/test_att3b2.cpp`, and `tests/test_openvms.cpp`; `ti99` enforces F18A/40-col 26-screen parity with custom 8x8 box-drawing & scrollbar glyphs `0x80`–`0x8D` via `ports/ti99/ti99_vdp.*`, `ports/ti99/ti99_tui.*`, and `tests/test_ti99.cpp`; `os2` VIO console enforces 23-screen parity via `ports/os2/os2_console_main.cpp` and `tests/test_os2.cpp`).
  - **GUI family** (`gtk`, `win`, `win16`, `macclassic`, `macos`, `gsos`, `amiga`, `atarist`, `m88k_motif`, `openvms_motif`, `os2_pm`): Every desktop and retro GUI build MUST maintain visual, interactive, and unit-test parity with the GUI family and the parent build from which it was derived via `ports/compat/oyk_gui.*` (`gsos_core.*` for strict C89 65C816, `ports/sysv/sysv_motif_ui.*` for OSF/Motif 1.2 / DECwindows Motif 1.2, `ports/os2/os2_pm_main.cpp` for OS/2 Presentation Manager).
  - **Mobile platforms** (`android`, future `ios`): Mobile ports follow Android Material 3 or OS Human Interface Guidelines and are excluded from strict desktop visual layout parity, while maintaining functional and unit-test parity including the **Last 5 New Callsigns Heard (`MHEARD`)** console card and 8 Settings sections (with `Theme` as Section 8 and duplicated `Peers`/`Theme` items removed from the Material 3 navigation drawer).
- **Consistent UI & dialog layouts**: Maintain a consistent structure, navigation flow, logical grouping (such as tabs and menu organization), and control layout across all ports for every screen and dialog created.
- **Bracketless Controls & Visual Separation Contract**:
  - Use square brackets (`[ Label ]`, `[X]`, `[INCOMING: ALLOW]`) ONLY on monochrome or plain-text VT100/VT220 terminals where background fill color is unavailable to bound controls, marking focused items via inverse video (`ESC[7m`).
  - All GUI builds (use native/drawn controls) and all color TUI builds (use background fills) MUST omit square brackets around buttons, incoming badges, and action items.
- **Non-Duplicated Hint & Persistent TUI Menu Bar Contract**:
  - TUI builds place `Tab/F9:Term` / `F9:Console` and `Ctrl-N:Menu` ONLY in the top-right Row 1 menu bar (NEVER repeated in bottom status bars) and keep Row 1 persistent across all screens including Local Terminal, highlighting ` Node ` ONLY when `Node Menu` is open.
  - Local Terminal's status bar displays ONLY `Ctrl-A Z:Help` on the left and `Connected (<call>) | Echo:<ON|OFF> | <EOL>` (or `Disconnected | ...`) on the right.
  - GUI dropdown menus MUST left-align item text cleanly without `[Key]` brackets, right-align native shortcuts cleanly in variable-width fonts, omit trailing blank rows, and align all listview/menu columns by pixel bounds rather than space padding.
- **Scrollable About Dialog Contract**:
  - About dialogs leave blank lines above and below the copyright/license block, use `"Radio Protocols"`, omit the gateway line when no gateway protocols are compiled in, word-wrap cleanly to dialog width, and render a visible scrollbar (TUI right border thumb or GUI scrolled viewport / drawn scrollbar) whenever content overflows.
- **Modal Preemption & Hotkey Discipline Contract (ALL current and future ports)**:
  - **Strict Modal Preemption**: Any open modal dialog MUST strictly preempt all global hotkeys (`Ctrl-N`, `F10`, `Tab` terminal toggle, `F9`, `Alt-N`, etc.) — no global shortcut may open another menu/modal or switch views while a modal dialog is open.
  - **Closed-Menu Single-Letter Hotkey Prohibition**: Single-letter menu hotkeys (`s`, `m`, `a`, `b`, `t`, `k`, `f`, `c`, `p`, `r`, `q`, `x`, `?`, etc.) MUST NOT be active when the `Node Menu` is closed; they apply ONLY while the `Node Menu` dropdown is open.
  - **Escape Key Popup Dismissal**: Every open popup window, modal dialog, or dropdown menu MUST be dismissible with the `Esc` key (or Back / `Esc` on Mobile).
  - **Platform Menu Hotkey & Native OS Menu Bar Policy**:
    - **TUI builds** (`ncurses`, `dos`, `dos_gfx`, `tinytmux`, `pico`, `picocalc`, `lyra`, `picocalc_lyra`, `esp32c6`, `m88k`, `att3b2`, `ti99`, `openvms`, `os2`): Open the `Node Menu` with `Ctrl-N` (`0x0E`, with `F10` retained as a legacy alias) and toggle Local Terminal with `Tab`/`F9`.
    - **Windows / X11 / Motif / OS/2 PM GUI** (`gtk`, `win`, `win16`, `os2_pm`, `m88k_motif`, `openvms_motif`): Open the native `Node` menu via `Alt-N` (`_Node` / `&Node` / `~Node` / `XmNmnemonic = 'N'`).
    - **Native Menu-Bar Desktop & Retro GUI** (`macos`, `macclassic`, `amiga`, `atarist`, `gsos`): MUST use their true OS-native menu bar implementations (`NSMenu`, Mac Toolbox `SetMenuBar`/`MenuSelect`, Amiga Intuition/GadTools `CreateMenus`/`SetMenuStrip`/`IDCMP_MENUPICK` via right-click & hold on the screen bar, Atari GEM AES `menu_bar`/`MN_SELECTED`, Apple IIGS GS/OS Menu Manager `<OS/Menu.h>`) and MUST NOT bind a keyboard hotkey to open a custom popup menu.
  - **Unified GUI Menu Bar Contract**:
    - **Apple IIGS GS/OS**: Displays ONLY a single `[oyk-logo-line-tiny 15x11] Node` menu bar item (highlighted when open); omit unimplemented `Apple`/`File`/`Edit`/`View`/`Window`/`Help` and `"Apple IIGS GS/OS"` text.
    - **Classic Macintosh**: Native Apple menu + `Node`, `Window`, `Help` (drop `File`/`Edit`).
    - **Atari ST**: Displays `oyk-logo-line-tiny` (15x11) in the menu bar alongside `Node`, `Window`, `Help` matching Classic Mac (drop `File`/`Edit`/`View`).
    - **Modern macOS**: True native `NSMenu` bar with `"OYK NODE"` app menu (containing the Node menu items) + `Window` + `Help` (eliminate `File` and `Edit`).
    - **Amiga Workbench**: OS-native Intuition/GadTools `Node`, `Window`, `Help` menus activated via right-click & hold on the screen bar.
    - **Windows (`win`/`win16`), GTK+ 2.0, Motif (`openvms_motif`/`m88k_motif`), OS/2 PM**: `Node`, `Window`, `Help`.
    - **`Window` Menu**: Lists all open non-modal windows (Main Console, Local Terminal, YAPP Upload, YAPP Download) to raise/focus them.
    - **`Help` Menu**: Contains a single `"About..."` item opening the About OYK NODE dialog (ports with a `Help` menu omit `About` from `Node`; GS/OS and TUIs keep `About` in `Node`).
  - **Consolidated Bans / Kick / Ban Contract**:
    - `Terminate Connection` and `Ban / Unban Callsign` are consolidated into one flow under a single `Kick / Ban Users...` action (`26` canonical screens total across all ports, omitting `settings_printer` on `picocalc` and `android`: `main`, `menu`, `settings`, `settings_bbs`, `settings_chat`, `settings_ifaces`, `peers`, `settings_rig`, `settings_printer`, `add_iface_1`..`4`, `edit_iface`, `edit_peer`, `bans`, `kick`, `ban`, `exit`, `settings_theme`, `terminal`, `terminal_help`, `files`, `yapp_upload`, `yapp_download`, `about`).
    - Window 1 (`bans`: Existing Bans) displays existing bans with `Unban`, `Kick...`, `Ban...`, and `Close` buttons at the bottom.
    - `Kick...` (`kick`) and `Ban...` (`ban`) open a dual-focus picker showing active **inbound non-local** connections (`Callsign` with `-SSID` and `Since` time counter, excluding local and outgoing connections), a simultaneous callsign input box, a `Reason` field (defaults `"KICKED BY OPERATOR"` / `"BANNED BY OPERATOR"` sent in the user sign-off notice before disconnect), and inline `Ban Type` (`Soft`/`Hard`) + `Duration` on Ban.
    - Autocomplete & arrow navigation apply ONLY while the callsign input box or user list has focus: `Up`/`Down` wraps past ends, copies ONLY the base callsign (no `-SSID`), and tries prefix match when nothing is selected; typing autocompletes from the list, selects/scrolls to the matching row, and leaves the suggested suffix highlighted after the cursor; `Delete`/`Backspace` removes the suggestion, deselects the row, and suppresses autocomplete until another character is typed (preventing loops).
    - **Mouseless PicoCalc Rule**: PicoCalc hardware builds (`picocalc_pico*`, `picocalc_lyra*` where `has_picocalc_hw == 1`) do not support local mouse navigation and MUST omit `[X]` close boxes on popup/modal windows; dismiss popups via `Esc`. Non-PicoCalc USB serial builds keep `[X]` for VT340/xterm mouse support.
- **Canonical TUI Layout Contract**: Every text-mode or framebuffer-TUI port (`ncurses`, `dos`, `dos_gfx`, `tinytmux`, `pico`, `picocalc`, `esp32c6`) MUST derive screen and popup geometry through the shared C++98 TUI middle layer (`ports/compat/oyk_tui.*`) and preserve these structural invariants:
  - **Dynamic Full-Display Fill**: Both Main Console and Local Terminal MUST detect and fill the entire available display grid (`getmaxyx`/`KEY_RESIZE` on `ncurses`, BIOS/BDA columns & rows on DOS text, mode dimensions `width/8 x height/char_h` on DOS-GFX, and ANSI CPR `\033[s\033[999;999H\033[6n\033[u` probe clamped to `[24..50] x [80..132]` with `80x25` fallback on TinyTMUX, Pico, and ESP32-C6).
  - **Main Console**: Row 1 menu bar (` Node ` highlighted + `Tab/F9:Term` + `Ctrl-N:Menu`), Row 2 status banner with `[INCOMING: ALLOW]`/`[INCOMING: DENY]` (or `[IN:ALLOW]`/`[IN:DENY]`), side-by-side `Interfaces` and `Last 5 New Callsigns Heard`, `Active Connections`, `Node Activity Log`, and bottom status bar.
  - **Drop-Down `Node Menu`**: Floating box anchored below Row 1 with horizontal dividers, `[Key]` hotkeys (excluding duplicated `Peers`/`Theme` shortcuts), arrow/hotkey/mouse navigation, L-shaped drop shadow, and NO `[X]` close button.
  - **Floating Modal Rule**: `Node Settings`, `Add Interface`, `Edit Interface`, `Edit Peer`, `Terminate Active Connection`, `Ban / Unban Callsign`, `Auto-Learned Peers` exit/bootloader prompt, `Terminal Hotkey Help`, and dual-pane `File Manager` MUST render as centered floating framed dialogs over the live main console (or live terminal for `Terminal Hotkey Help`) with L-shaped drop shadows (never full-screen clears) AND a clickable `[X]` close button in the top-right title border (`rect.left + rect.w - 5`) except on mouseless PicoCalc builds (`has_picocalc_hw == 1`).
  - **TUI Button Tightness Rule**: Interactive dialog action buttons MUST render via `oyk_tui_draw_button_row()` with exactly 1 outer space cell matching the button background around `[ Label ]` (`" [ Label ] "`) and 2 modal-fill gap cells between adjacent buttons (no background bleeding past the button bounds).
  - **Local Terminal Rule**: Borderless full-width viewport without an inner `"Terminal Output"` frame; status/hotkey bar placed between the output viewport and input line displaying `"Ctrl-A Z:Help"` (and `"Tab/F9:Console"` on TUI ports) plus `[EOL:...]`, `[Echo:...]`, and session status.
  - **Jailed Dual-Pane File Manager Rule**: Displays side-by-side `Incoming:` (left) and `Files:` (right) panes supporting interactive subdirectory navigation strictly jailed to their assigned filesystem roots; `".."` parent navigation appears ONLY inside subdirectories and NEVER when viewing an assigned root.
  - **Brand Logo & Icon Contract**: All ports MUST display the brand assets staged in `assets/` (regenerated cleanly via `python3 scripts/generate_icons.py`):
    - **App & Titlebar Icons**: GUI ports (`gtk`, `win`, `win16`, `macos`, `macclassic`, `amiga`, `android`) use the solid emblem (`assets/oyk-logo-solid*`) for application/launcher/titlebar icons (using line-art `assets/oyk-logo-line*` on 1-bit monochrome displays and Android monochrome notification icons).
    - **About Dialogs**: Every GUI `About` dialog places the logo on the left (`solid` on color displays, `line` on 1-bit monochrome) and shifts all About text cleanly to the right, keeping the text left-aligned within its column. Every TUI `About` modal (`ncurses`, `dos`, `dos_gfx`, `tinytmux`, `pico`, `esp32c6`) uses `oyk_tui_draw_about_modal()` rendering the exact 15×10 ASCII logo from `assets/oyk-logo.txt` on the left with left-aligned text on the right.
  - **Settings Modal (`8` Canonical Tabs including Tab 8 `Theme`)**: Box titled `Node Settings` containing all 8 canonical tabs (`1:Node`, `2:BBS`, `3:CHAT`, `4:Ifaces`, `5:Peers`, `6:Rig`, `7:Prn`, `8:Theme` — or `8:Thm` on narrow TUI headers) inside the top row of the modal, a horizontal divider below the tabs, body rows, feedback line, horizontal divider, and a single bottom keybar inside the modal. Tab 8 (`Theme`) renders the `< theme >` selector, `Role / Key / Color / Preview` table with distinct per-row preview swatches, and whole-screen live preview (gallery capture `*_settings_theme.png`; direct `Peers`/`Theme` entries are omitted from `Node Menu`).
  - **Terminate Connection Modal**: Box titled `Terminate Active Connection` with styled table header `ID    Callsign    Port       State`, columnar session rows, and a horizontal divider above the bottom keybar.
- **Canonical GUI Layout Contract**: Every desktop and retro GUI port MUST implement all 23 canonical screens (`main`, `menu`, `settings`, `settings_bbs`, `settings_chat`, `settings_ifaces`, `peers`, `settings_rig`, `settings_printer`, `add_iface_1`..`add_iface_4`, `edit_iface`, `edit_peer`, `terminate`, `ban`, `exit`, `settings_theme`, `terminal`, `terminal_help`, `files`, `about`) with interactive mouse hit-testing and keyboard navigation:
  - **Native Host Window Frames & Controls**: GUI ports MUST render main and modal windows with authentic OS/toolkit non-client window frames (titlebars, borders, close buttons) wherever supported by the host: X11 window manager (`xfwm4`) for GTK+ 2.0, Win32 virtual desktop frames for Windows/Wine, QuickDraw `NewWindow`/`NewCWindow` (`noGrowDocProc` positioned at `top >= 42` below the menu bar) on Classic Macintosh, Intuition `WFLG_DRAGBAR | WFLG_CLOSEGADGET` windows (never `WFLG_BORDERLESS | WFLG_BACKDROP`) on Amiga Workbench, GEM AES `wind_create`/`wind_open` (`NAME | CLOSER | MOVER`) windows on Atari ST/TT with `oyk_gui_control_height()` & `oyk_gui_vertical_text_offset()` proportional centering across 16px ST Mono and 8px TT VGA fonts, and a framed GS/OS Platinum desktop window with top-left close squares (never `"[X]"`) on Apple IIGS.
  - **Desktop-Framed Modal Captures**: GTK+ 2.0 (`gdk_window_get_frame_extents` + `gdk_get_default_root_window`) and Windows/Wine (`UnionRect` + `GetDC(NULL)`) gallery captures MUST capture the root/desktop union of the framed main console window and centered framed modal dialog so the parent window stays visible behind dialogs.
  - **Native or Rich Graphical Controls & ListViews**: GUI ports MUST use native host radio and checkbox widgets where provided (`GtkCheckButton`/`GtkRadioButton`, Win32 `BS_AUTOCHECKBOX`/`BS_AUTORADIOBUTTON`, Material `Checkbox`/`RadioButton`). Where a retro toolkit lacks built-in vector controls (`macclassic`, `gsos`, `amiga`, `atarist`), ports MUST draw bespoke graphical checkboxes (framed box + vector checkmark), circular/octagonal radio indicators (ring + filled center dot), framed input rows (`_draw_field_row`), and column-aligned highlighted ListView rows (`_draw_listview_row`, inverted on 1-bit displays). Text mimics (`[x]`, `[*]`, `[ ]`, `(x)`, `(*)`, `( )`, or `[X]` on GS/OS) are FORBIDDEN in GUI ports.
  - **Main Console & Floating Modals**: Top OS menu bar (with duplicated `Peers`/`Theme` items removed), `OYK PACKET NODE: <call> (<alias>) | Uptime: ... | Active Connections: <n>` header with distinct `[INCOMING: ALLOW]`/`[INCOMING: DENY]` badge, high-contrast column headers in `Interfaces`, `Last 5 New Callsigns Heard`, and `Active Connections`, `Node Activity Log`, quick-action footer, and centered floating framed dialogs with right-aligned action buttons.
  - **Canonical Dialog Bodies**: `Node Settings` renders all 8 canonical tab bodies (`1:Node`, `2:BBS`, `3:CHAT`, `4:Ifaces`, `5:Peers`, `6:Rig`, `7:Prn`, `8:Theme`, with `<`/`>` cycle buttons, accurate per-role swatches, and whole-screen live preview on Tab 8); `Add Interface` uses the 4-step wizard (`Step 1: Driver` -> `Step 2: Identity` -> `Step 3: Endpoint & Policy` -> `Step 4: Review Summary`) with graphical radio drivers and policy checkboxes/selectors; `Edit Interface`, `Edit Peer`, and `Ban` use framed input fields + graphical checkboxes including `Allow Same-Interface` and `Learned Peer Policy`; `Auto-Learned Peers` exit prompt provides all 4 buttons (`Save & Exit`, `Discard`, `Review Peers`, `Cancel`); `Terminal` provides a viewport + `"Ctrl-A Z:Help"` bar between viewport & `Input:` field + `[ Send ]`, with modal `Terminal Hotkey Help`; `Files` provides side-by-side jailed `Incoming:` and `Files:` dual panes with subdirectory support and `..` shown only inside subdirectories.
- **Canonical Unit-Test Parity Contract**: Every C++ port test suite MUST invoke `oyk_run_shared_port_parity_tests` (`ports/compat/oyk_port_parity_tests.hpp`), and strict C89 ports (`gsos`, `sysv`) MUST execute equivalent C89 parity checks (`ports/gsos/test_gsos.c`, `tests/test_gsos.cpp`). Furthermore, **every port test suite (TUI, GUI, Mobile, current and future)** MUST contain unit tests verifying modal preemption of global hotkeys and `Esc` dismissal (and closed-menu single-letter hotkey rejection on TUI builds). Compliance is enforced by `python3 scripts/check_port_parity.py` during `./scripts/ci.sh --quick`.
- **Permitted platform exceptions**:
  - **Desktop vs Text File Dialogs**: Desktop and retro GUI ports render the jailed side-by-side dual-pane `File Manager` with optional host file-picker integration for Upload, while text-mode builds (`ncurses`, MS-DOS, MS-DOS Graphical, TinyTMUX VT100, Pico, ESP32-C6) render the built-in jailed Norton/Midnight Commander-style dual-pane File Manager.
  - **Mobile platforms**: Android and future iOS ports use flexible portrait/landscape layouts with native left slide-in navigation drawers (below the top app bar, toggled/dismissed via the top-left menu icon, Back, or outside tap without a Close/OK button), full-screen `Terminal` views (not modal dialogs), and full-screen `Files` views giving both `Incoming` and `Files` panes equal 50/50 weight of remaining space (stacked vertically in portrait, side-by-side in landscape), while preserving MHEARD display, `"Ctrl-A Z:Help"`, `..` root-jail behavior, and the 3 landscape gallery captures (`main_landscape`, `terminal_landscape`, `files_landscape`).

## 6. UI Gallery Maintenance

- **Keep screenshots synchronized with UI tests**: Whenever UI flow unit tests, dialogs, wizards, or operator screens are added or modified across any port (`tests/test_ncurses_ui.py`, `tests/test_portable.cpp`, `tests/test_tinytmux.cpp`, `tests/test_pico.cpp`, `tests/test_esp32c6.cpp`, `src/ui/gtk2_ui.cpp`, `ports/windows/win_main.cpp`, `ports/macclassic/mac_ui.cpp`, `ports/macos/macos_main.mm`, `ports/gsos/gsos_ui.c`, `ports/amiga/amiga_ui.cpp`, `ports/atarist/atari_ui.cpp`, or `ports/android/app/src/test/java/com/kr4oyk/oyknode/OykUiGalleryTest.kt`), update the corresponding UI capture hooks and regenerate `docs/user/ui-gallery.md`, native full-size `docs/user/images/ui-gallery/*.png`, and scaled thumbnails `docs/user/images/ui-gallery/thumbs/*.png` before committing. Serial-terminal-only embedded ports (`tinytmux`, `pico`, `esp32c6`) are still captured and checked by `scripts/check_tui_parity.py` and rendered to gitignored `build/ui-inspect/*.png` (without thumbnails) for visual inspection, while `vt100` provides the committed monochrome P31 phosphor VT100/VT220 gallery captures and `picocalc` stays in the gallery.
- **Regeneration & parity check command**: Run `./scripts/generate_ui_gallery.sh` (which runs `scripts/check_tui_parity.py` across all TUI captures, `Xvfb` for GTK+ 2.0, Wine for Windows, Mini vMac for Classic Mac, GSplus for GS/OS, FS-UAE for Amiga, Hatari for Atari ST, and Robolectric for Android, preserving 100% native capture resolution and generating 4-column Markdown thumbnail tables) and visually inspect representative full-size PNG outputs (`docs/user/images/ui-gallery/*.png` and `build/ui-inspect/*.png`) plus `docs/user/ui-gallery.md` before committing.

## 7. Secrets, Credentials & Privileged Information

- **Never commit secrets or credentials**: Do NOT commit API keys, personal access tokens, OAuth/JWT secrets, SSH/PGP/TLS private keys, Android `.jks`/`.keystore` signing files, Wi-Fi passwords/PSKs, `.env` files, `local.properties`, `google-services.json`, or live operator configs (`node.cfg`, `peers.cfg`, `banlist.cfg`) containing real passwords or private infrastructure endpoints.
- **No hardcoded local paths or identities**: Never hardcode personal machine paths (`/home/<user>/`, `/Users/<user>/`, `C:\Users\<user>\`) in source code, unit tests, configs, or scripts; use relative paths, environment variables, or CMake variables instead.
- **Runtime secret injection**: Load signing keys, passwords, and API credentials exclusively from environment variables (e.g., `OYK_ANDROID_KEYSTORE_PASS`, `OYK_ANDROID_KEY_PASS`) or gitignored local files.
- **Mandatory pre-commit & pre-push scan**: Run `python3 scripts/check_secrets.py` (pending changes) or `python3 scripts/check_secrets.py --staged` (staged changes only) before every commit, and `python3 scripts/check_secrets.py --unpushed` before pushing or tagging a release. Optional full-repo audits remain available via `--all` (all tracked files) and `--history` (entire git history). If any secret or privileged credential is ever found in the working tree or commits, stop immediately and alert the user so the credential can be rotated and scrubbed.
