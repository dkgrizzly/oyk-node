#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 KR4OYK - David Kuder
"""Enforce cross-port UI, graphical control, gallery, and unit-test parity."""

import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))

GALLERY_PREFIXES = (
    "ncurses",
    "vt100",
    "dos",
    "dos_gfx",
    "picocalc",
    "picoterm",
    "gtk",
    "openvms_motif",
    "win",
    "android",
    "macclassic_bw",
    "macclassic_color",
    "gsos",
    "amiga",
    "atarist_mono",
    "atarist_color",
    "ti99",
)

SERIAL_OMITTED_PREFIXES = (
    "tinytmux",
    "pico",
    "esp32c6",
)

GALLERY_SUFFIXES = (
    "main",
    "menu",
    "settings",
    "settings_bbs",
    "settings_chat",
    "settings_ifaces",
    "peers",
    "settings_rig",
    "settings_printer",
    "add_iface_1",
    "add_iface_2",
    "add_iface_3",
    "add_iface_4",
    "edit_iface",
    "edit_peer",
    "bans",
    "kick",
    "ban",
    "exit",
    "settings_theme",
    "terminal",
    "terminal_help",
    "files",
    "yapp_upload",
    "yapp_download",
    "about",
)

ANDROID_EXTRA_SUFFIXES = (
    "main_landscape",
    "terminal_landscape",
    "files_landscape",
)

RETRO_GUI_FILES = (
    "ports/macclassic/mac_ui.cpp",
    "ports/gsos/gsos_ui.c",
    "ports/amiga/amiga_ui.cpp",
    "ports/atarist/atari_ui.cpp",
)

TEXT_MIMIC_RE = re.compile(r'"[^"]*(?:\[[xX* ]\]|\([x* ]\))[^"]*"')


def read_text(rel_path):
    abs_path = os.path.join(ROOT, rel_path)
    with open(abs_path, "r", encoding="utf-8") as fh:
        return fh.read()


def check_gallery_completeness(errors):
    img_dir = os.path.join(ROOT, "docs", "user", "images", "ui-gallery")
    thumbs_dir = os.path.join(img_dir, "thumbs")
    for omitted in SERIAL_OMITTED_PREFIXES:
        for fname in os.listdir(img_dir) if os.path.isdir(img_dir) else ():
            if fname.startswith(f"{omitted}_") and fname.endswith(".png"):
                errors.append(f"Serial-only screenshot must not be committed to gallery: {fname}")
        for fname in os.listdir(thumbs_dir) if os.path.isdir(thumbs_dir) else ():
            if fname.startswith(f"{omitted}_") and fname.endswith(".png"):
                errors.append(f"Serial-only thumbnail must not be committed to gallery: {fname}")
    for prefix in GALLERY_PREFIXES:
        stale_sheet = os.path.join(img_dir, f"{prefix}_contact_sheet.png")
        if os.path.exists(stale_sheet):
            errors.append(f"Stale composite contact sheet still present: {os.path.relpath(stale_sheet, ROOT)}")
        stale_term = os.path.join(img_dir, f"{prefix}_terminate.png")
        if os.path.exists(stale_term):
            errors.append(f"Stale legacy terminate screenshot still present: {os.path.relpath(stale_term, ROOT)}")
        suffixes = [
            s for s in GALLERY_SUFFIXES
            if not (s == "settings_printer" and prefix in ("picocalc", "picoterm", "android"))
            and not (s == "settings_theme" and prefix == "macclassic_bw")
        ]
        if prefix in ("picocalc", "picoterm", "android"):
            stale_prn = os.path.join(img_dir, f"{prefix}_settings_printer.png")
            if os.path.exists(stale_prn):
                errors.append(f"Disabled printer screenshot still present: {os.path.relpath(stale_prn, ROOT)}")
        if prefix == "macclassic_bw":
            for stale_path in (
                os.path.join(img_dir, "macclassic_bw_settings_theme.png"),
                os.path.join(thumbs_dir, "macclassic_bw_settings_theme.png"),
            ):
                if os.path.exists(stale_path):
                    errors.append(f"1-bit Classic Mac must omit Theme screenshot: {os.path.relpath(stale_path, ROOT)}")
        if prefix == "android":
            suffixes.extend(ANDROID_EXTRA_SUFFIXES)
        for suffix in suffixes:
            path = os.path.join(img_dir, f"{prefix}_{suffix}.png")
            if not os.path.isfile(path) or os.path.getsize(path) == 0:
                errors.append(f"Missing or empty UI gallery image: {os.path.relpath(path, ROOT)}")
            tpath = os.path.join(thumbs_dir, f"{prefix}_{suffix}.png")
            if not os.path.isfile(tpath) or os.path.getsize(tpath) == 0:
                errors.append(f"Missing or empty UI gallery thumbnail: {os.path.relpath(tpath, ROOT)}")


def check_retro_gui_parity(errors):
    for rel_path in RETRO_GUI_FILES:
        src = read_text(rel_path)
        for token in ("_draw_checkbox", "_draw_radio", "_draw_field_row", "_draw_listview_row"):
            if token not in src:
                errors.append(f"{rel_path}: missing graphical helper '{token}'")
        matched_tabs = [t for t in range(8) if f"active_tab == {t}" in src]
        if len(matched_tabs) < 7:
            errors.append(
                f"{rel_path}: expected >=7 explicit 'active_tab == k' branches (+ else) for 8 tabs, found {matched_tabs}"
            )
        if "Review Peers" not in src:
            errors.append(f"{rel_path}: missing 4-button Exit action 'Review Peers'")
        if "learned_peer_policy" not in src and "Learned Policy" not in src:
            errors.append(f"{rel_path}: missing Learned Peer Policy UI control")
        if "Add Peer" not in src:
            errors.append(f"{rel_path}: missing 'Add Peer' button in Peers tab")
        if "allow_same_interface" not in src:
            errors.append(f"{rel_path}: missing allow_same_interface control")
        if rel_path == "ports/macclassic/mac_ui.cpp" and "oyk_gui_settings_tab_count_ex2" not in src:
            errors.append("ports/macclassic/mac_ui.cpp: missing oyk_gui_settings_tab_count_ex2 1-bit Theme omission")
        if rel_path == "ports/gsos/gsos_ui.c" and '"[X]"' in src:
            errors.append("ports/gsos/gsos_ui.c: forbidden '[X]' string in GS/OS Platinum title bar")
        if rel_path == "ports/atarist/atari_ui.cpp" and "oyk_gui_vertical_text_offset" not in src:
            errors.append("ports/atarist/atari_ui.cpp: missing oyk_gui_vertical_text_offset vertical centering")
        for lineno, line in enumerate(src.splitlines(), start=1):
            m = TEXT_MIMIC_RE.search(line)
            if not m:
                continue
            lit = m.group(0)
            if rel_path != "ports/gsos/gsos_ui.c" and '"[X]"' in line and (
                ("mw -" in line) or ("right -" in line) or ("close" in line.lower())
            ):
                continue
            errors.append(f"{rel_path}:{lineno}: forbidden text control mimic {lit}")


def check_native_and_android_parity(errors):
    for req_asset in (
        "ports/compat/oyk_logo_data.hpp",
        "ports/gsos/gsos_logo_data.h",
        "ports/windows/oyk_node.ico",
        "ports/macos/OYKNode.icns",
        "ports/amiga/OYKNode.info",
        "ports/macclassic/oyk_mac_icons.r",
        "ports/android/app/src/main/res/mipmap-xxhdpi/ic_launcher.png",
        "ports/android/app/src/main/res/drawable/ic_oyk_logo.png",
        "ports/android/app/src/main/res/drawable/ic_oyk_notif.png",
    ):
        if not os.path.isfile(os.path.join(ROOT, req_asset)):
            errors.append(f"Missing generated brand logo/icon asset: {req_asset}")

    gtk_src = read_text("src/ui/gtk2_ui.cpp")
    if "gtk_check_button_new" not in gtk_src or "gtk_combo_box_new" not in gtk_src:
        errors.append("src/ui/gtk2_ui.cpp: missing native GTK check/combo controls")
    if "gtk_hpaned_new" not in gtk_src:
        errors.append("src/ui/gtk2_ui.cpp: missing dual-pane GtkHPaned File Manager")
    if "Ctrl-A Z:Help" not in gtk_src and "oyk_term_hotkey_bar_text" not in gtk_src:
        errors.append("src/ui/gtk2_ui.cpp: missing Ctrl-A Z:Help terminal status bar")
    if "gtk_window_set_icon" not in gtk_src:
        errors.append("src/ui/gtk2_ui.cpp: missing GTK app/titlebar icon setup")
    for req_gtk in ('"_Node"', "gtk_attach_esc_close", "modal_open"):
        if req_gtk not in gtk_src:
            errors.append(f"src/ui/gtk2_ui.cpp: missing Alt-N/Esc/modal token '{req_gtk}'")
    if re.search(r"oyk_gui_format_incoming_pill\([^)]*\)\s*\+\s*1", gtk_src):
        errors.append("src/ui/gtk2_ui.cpp: stale '+ 1' slicing on oyk_gui_format_incoming_pill()")

    win_src = read_text("ports/windows/win_main.cpp")
    win_rc = read_text("ports/windows/oyk_win.rc")
    if "AUTOCHECKBOX" not in win_rc or "COMBOBOX" not in win_rc:
        errors.append("ports/windows/oyk_win.rc: missing native Win32 check/combo controls")
    if "IDD_TERM_HELP" not in win_rc:
        errors.append("ports/windows/oyk_win.rc: missing IDD_TERM_HELP modal")
    if "IDI_OYK_NODE" not in win_rc or "WM_SETICON" not in win_src:
        errors.append("ports/windows: missing native IDI_OYK_NODE / WM_SETICON icon wiring")
    if '"&Node"' not in win_rc or "g_settings_hwnd" not in win_src or "WM_DRAWITEM" not in win_src:
        errors.append("ports/windows: missing '&Node' Alt-N mnemonic, modeless g_settings_hwnd, or WM_DRAWITEM swatches")
    if "IDM_PEERS" in win_rc or "IDM_THEME" in win_rc:
        errors.append("ports/windows/oyk_win.rc: duplicated IDM_PEERS/IDM_THEME menu items still present")
    if "EM_SETSEL" not in win_src:
        errors.append("ports/windows/win_main.cpp: missing EM_SETSEL deselect in About/TermHelp dialogs")
    for swatch_src in (
        "ports/windows/win_main.cpp",
        "ports/macos/macos_main.mm",
        "src/ui/gtk2_ui.cpp",
        "ports/macclassic/mac_ui.cpp",
        "ports/atarist/atari_ui.cpp",
        "ports/amiga/amiga_ui.cpp",
        "ports/sysv/sysv_motif_ui.c",
    ):
        if "[####]" in read_text(swatch_src):
            errors.append(f"{swatch_src}: forbidden '[####]' theme swatch placeholder")
    for fake_overlay_file, fake_tok in (
        ("ports/atarist/atari_ui.cpp", "at_draw_menu_overlay"),
        ("ports/amiga/amiga_ui.cpp", "am_draw_menu_overlay"),
        ("ports/macclassic/mac_ui.cpp", "mc_draw_menu_overlay"),
    ):
        if fake_tok in read_text(fake_overlay_file):
            errors.append(f"{fake_overlay_file}: forbidden fake menu overlay '{fake_tok}'")
    for abbr_file in (
        "ports/compat/oyk_gui.cpp",
        "ports/ti99/ti99_tui.c",
        "ports/sysv/sysv_core.c",
    ):
        txt = read_text(abbr_file)
        if "IN:ALLOW" in txt or "IN:DENY" in txt:
            errors.append(f"{abbr_file}: forbidden abbreviated 'IN:ALLOW'/'IN:DENY' badge")
    for mono_tui_file in ("ports/compat/oyk_tui.cpp", "src/ui/ncurses_ui.cpp"):
        if "[INCOMING:" in read_text(mono_tui_file):
            errors.append(f"{mono_tui_file}: forbidden bracketed '[INCOMING:' monochrome badge")

    motif_src = read_text("ports/sysv/sysv_motif_ui.c")
    for req_xm in ("XmCreateToggleButton", "XmCreatePushButton", "XmCreateMainWindow", "XmATTACH_WIDGET"):
        if req_xm not in motif_src:
            errors.append(f"ports/sysv/sysv_motif_ui.c: missing native Motif widget '{req_xm}'")

    android_dlg = read_text("ports/android/app/src/main/java/com/kr4oyk/oyknode/OykDialogs.kt")
    if "OYK NODE, An Amateur Radio Packet Node by KR4OYK" not in android_dlg:
        errors.append("OykDialogs.kt: missing canonical About line1 header")
    dp_idx = android_dlg.find("Data Protocols: YAPP")
    gw_idx = android_dlg.find("Gateway Protocols: PPP, USB-NCM")
    if dp_idx < 0 or gw_idx < 0 or dp_idx > gw_idx:
        errors.append("OykDialogs.kt: About body must place 'Data Protocols: YAPP' before 'Gateway Protocols: PPP, USB-NCM'")

    os2_rc = read_text("ports/os2/oyk_os2.rc")
    os2_pm = read_text("ports/os2/os2_pm_main.cpp")
    for req_rc in ("AUTOCHECKBOX", "AUTORADIOBUTTON", "IDD_TERM_HELP", "IDI_OYK_NODE", "~Node"):
        if req_rc not in os2_rc:
            errors.append(f"ports/os2/oyk_os2.rc: missing native PM resource '{req_rc}'")
    if "IDM_PEERS" in os2_rc or "IDM_THEME" in os2_rc:
        errors.append("ports/os2/oyk_os2.rc: duplicated IDM_PEERS/IDM_THEME menu items still present")
    if "WM_SETICON" not in os2_pm or "FCF_TITLEBAR" not in os2_pm or "pm_open_modeless_dlg" not in os2_pm:
        errors.append("ports/os2/os2_pm_main.cpp: missing PM WM_SETICON / FCF_TITLEBAR / pm_open_modeless_dlg wiring")

    native_bar_checks = (
        ("ports/macclassic/mac_ui.cpp", ("MenuSelect", "mc_draw_native_menu_for_capture")),
        ("ports/macos/macos_main.mm", ("NSMenu", "modalWindow_")),
        ("ports/gsos/gsos_ui.c", ("MenuSelect", "oyk_gsos_global_hotkey_allowed")),
        ("ports/amiga/amiga_ui.cpp", ("SetMenuStrip", "IDCMP_MENUPICK")),
        ("ports/atarist/atari_ui.cpp", ("menu_bar", "MN_SELECTED")),
    )
    for rel_path, req_toks in native_bar_checks:
        src = read_text(rel_path)
        for tok in req_toks:
            if tok not in src:
                errors.append(f"{rel_path}: missing native OS menu bar / preemption token '{tok}'")

    android_models = read_text(
        "ports/android/app/src/main/java/com/kr4oyk/oyknode/OykModels.kt"
    )
    android_screens = read_text(
        "ports/android/app/src/main/java/com/kr4oyk/oyknode/OykScreens.kt"
    )
    android_dialogs = read_text(
        "ports/android/app/src/main/java/com/kr4oyk/oyknode/OykDialogs.kt"
    )
    android_combined = android_screens + "\n" + android_dialogs
    if "Last 5 New Callsigns Heard" not in android_screens:
        errors.append("Android OykScreens.kt: missing 'Last 5 New Callsigns Heard' card")
    if "Checkbox(" not in android_screens:
        errors.append("Android OykScreens.kt: missing Material Checkbox controls")
    if "ORIENTATION_LANDSCAPE" not in android_combined or "BoxWithConstraints" not in android_combined:
        errors.append("Android UI: missing portrait/landscape adaptive File Manager layout")
    if "Ctrl-A Z:Help" not in android_combined:
        errors.append("Android UI: missing 'Ctrl-A Z:Help' terminal hotkey bar")
    if 'THEME("Theme")' not in android_models or "SettingsTab.THEME" not in android_screens:
        errors.append("Android UI: missing Section 8 SettingsTab.THEME in Settings")
    if "modalOpen" not in android_screens:
        errors.append("Android OykScreens.kt: missing modalOpen preemption guard")
    for req_tok in ("node_menu_drawer", "node_menu_toggle", "terminal_fullscreen", "files_fullscreen", "ic_oyk_logo"):
        if req_tok not in android_combined:
            errors.append(f"Android UI: missing required mobile/brand token '{req_tok}'")

    android_tests = read_text(
        "ports/android/app/src/test/java/com/kr4oyk/oyknode/OykUiGalleryTest.kt"
    )
    if "Last 5 New Callsigns Heard" not in android_tests or "MHEARD" not in android_tests:
        errors.append("Android OykUiGalleryTest.kt: missing MHEARD unit-test coverage")
    for req_test in (
        "settingsHasSevenTabsWithoutPrinterIncludingThemeAndNoMenuDuplicates",
        "modalOpenPreemptsNodeMenuToggle",
        "themeSettingsTabCancelRevertsPreview",
    ):
        if req_test not in android_tests:
            errors.append(f"Android OykUiGalleryTest.kt: missing modal/menu parity test '{req_test}'")


def check_unit_test_parity(errors):
    cpp_test_files = (
        "ports/macclassic/test_macclassic.cpp",
        "ports/amiga/test_amiga.cpp",
        "ports/atarist/test_atarist.cpp",
        "tests/test_amiga_policy.cpp",
        "tests/test_atarist_policy.cpp",
        "tests/test_esp32c6.cpp",
        "tests/test_lyra.cpp",
        "tests/test_sysv.cpp",
        "tests/test_m88k.cpp",
        "tests/test_att3b2.cpp",
        "tests/test_ti99.cpp",
        "tests/test_openvms.cpp",
        "tests/test_os2.cpp",
    )
    for rel_path in cpp_test_files:
        src = read_text(rel_path)
        if "oyk_run_shared_port_parity_tests" not in src:
            errors.append(f"{rel_path}: missing call to oyk_run_shared_port_parity_tests")

    lyra_src = read_text("tests/test_lyra.cpp")
    for req in ("test_picocalc_cross_port_ui_parity", "test_lyra_standalone_ui_parity"):
        if req not in lyra_src:
            errors.append(f"tests/test_lyra.cpp: missing parity suite '{req}'")

    gsos_native = read_text("ports/gsos/test_gsos.c")
    for req in (
        "parity_parse_callsign_invalid",
        "parity_config_eol_parse",
        "parity_wiz_5_drivers_and_descs",
        "parity_console_header_and_pill",
        "parity_theme_cycle",
        "gui_modal_preemption_rules",
    ):
        if req not in gsos_native:
            errors.append(f"ports/gsos/test_gsos.c: missing C89 parity check '{req}'")

    gsos_host = read_text("tests/test_gsos.cpp")
    for req in (
        "oyk_gsos_format_console_header",
        "oyk_gsos_wiz_driver_desc",
        "oyk_gsos_theme_cycle",
        "oyk_gsos_global_hotkey_allowed",
    ):
        if req not in gsos_host:
            errors.append(f"tests/test_gsos.cpp: missing host GS/OS parity check '{req}'")

    ncurses_src = read_text("tests/test_ncurses_ui.py")
    if "preempt" not in ncurses_src.lower():
        errors.append("tests/test_ncurses_ui.py: missing modal preemption UI verification")

    win_src = read_text("ports/windows/win_main.cpp")
    if "IDC_LTERM_HELP" in win_src:
        errors.append("ports/windows/win_main.cpp: stale bottom-left Terminal Help button IDC_LTERM_HELP still present")
    if "oyk_gui_is_modeless_tool_screen" not in win_src:
        errors.append("ports/windows/win_main.cpp: missing --unit-test modeless/live-menu verification")

    # Standardized Help menu & TUI Row 1 Help entry parity
    for gui_help_path in (
        "src/ui/gtk2_ui.cpp",
        "ports/windows/oyk_win.rc",
        "ports/macos/macos_main.mm",
        "ports/sysv/sysv_motif_ui.c",
        "ports/os2/oyk_os2.rc",
        "ports/android/app/src/main/java/com/kr4oyk/oyknode/OykDialogs.kt",
        "ports/macclassic/mac_ui.cpp",
        "ports/amiga/amiga_ui.cpp",
        "ports/atarist/atari_ui.cpp",
        "ports/gsos/gsos_ui.c",
    ):
        gsrc = read_text(gui_help_path)
        if ("Terminal Hotkey Help" not in gsrc and
                "oyk_gui_help_menu" not in gsrc and
                "oyk_gsos_help_menu" not in gsrc):
            errors.append(f"{gui_help_path}: Help menu missing 'Terminal Hotkey Help...' item")

    for tui_bar_path in (
        "ports/compat/oyk_tui.cpp",
        "src/ui/ncurses_ui.cpp",
        "ports/sysv/sysv_tui.c",
        "ports/ti99/ti99_tui.c",
    ):
        if '" Help "' not in read_text(tui_bar_path):
            errors.append(f"{tui_bar_path}: Row 1 TUI menu bar missing ' Help ' entry")

    for test_path, fn_name in (
        ("ports/macclassic/test_macclassic.cpp", "oyk_mac_ui_run_interactive_self_test"),
        ("ports/amiga/test_amiga.cpp", "oyk_amiga_ui_run_interactive_self_test"),
        ("ports/atarist/test_atarist.cpp", "oyk_atari_ui_run_interactive_self_test"),
        ("ports/gsos/test_gsos.c", "oyk_gsos_ui_run_interactive_self_test"),
    ):
        if fn_name not in read_text(test_path):
            errors.append(f"{test_path}: missing call to interactive UI self-test '{fn_name}'")

    if "0x74747874" not in read_text("ports/macclassic/mac_fs.cpp"):
        errors.append("ports/macclassic/mac_fs.cpp: missing TeachText/SimpleText ('ttxt') Finder creator assignment")


def check_native_window_framing(errors):
    checks = (
        ("src/ui/gtk2_ui.cpp", ("gdk_window_get_frame_extents", "gdk_get_default_root_window"), ()),
        ("ports/windows/win_main.cpp", ("UnionRect",), ()),
        ("scripts/generate_ui_gallery.sh", ("xfwm4", "explorer /desktop="), ()),
        ("ports/macclassic/mac_ui.cpp", ("modal_win", "SetRect(&wrect, 6, 42,"), ()),
        ("ports/amiga/amiga_ui.cpp", ("WFLG_DRAGBAR", "WFLG_CLOSEGADGET"), ("WFLG_BORDERLESS",)),
        ("ports/atarist/atari_ui.cpp", ("wind_create", "wind_open"), ()),
    )
    for rel_path, required_tokens, forbidden_tokens in checks:
        src = read_text(rel_path)
        for tok in required_tokens:
            if tok not in src:
                errors.append(f"{rel_path}: missing native window framing token '{tok}'")
        for tok in forbidden_tokens:
            if tok in src:
                errors.append(f"{rel_path}: forbidden unframed window token '{tok}'")


def main():
    errors = []
    check_gallery_completeness(errors)
    check_retro_gui_parity(errors)
    check_native_and_android_parity(errors)
    check_native_window_framing(errors)
    check_unit_test_parity(errors)
    if errors:
        for err in errors:
            print(f"PARITY FAIL: {err}", file=sys.stderr)
        return 1
    print(
        "Port parity check passed: "
        f"{len(GALLERY_PREFIXES)} gallery sets, {len(RETRO_GUI_FILES)} retro GUI ports, "
        "Android MHEARD, and cross-port test parity verified."
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
