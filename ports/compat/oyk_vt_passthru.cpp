/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

#include "oyk_vt_passthru.hpp"

#include <stdio.h>
#include <string.h>

static const oyk_u32 OYK_PT_BAUDS[9] = {
    300UL, 1200UL, 2400UL, 4800UL, 9600UL, 19200UL, 38400UL, 57600UL, 115200UL
};

static int pt_find_baud_idx(oyk_u32 baud) {
    for (int i = 0; i < 9; ++i) {
        if (OYK_PT_BAUDS[i] == baud) return i;
    }
    return 4; /* 9600 */
}

static oyk_u32 pt_cycle_baud(oyk_u32 cur, int dir) {
    int idx = pt_find_baud_idx(cur);
    idx = (idx + dir + 9) % 9;
    return OYK_PT_BAUDS[idx];
}

static oyk_u8 pt_cycle_flow(oyk_u8 cur, int dir) {
    int v = static_cast<int>(cur <= 2U ? cur : 0U);
    v = (v + dir + 3) % 3;
    return static_cast<oyk_u8>(v);
}

static oyk_u8 pt_cycle_eol(oyk_u8 cur, int dir) {
    /* Cycle CR (2) -> CRLF (1) -> LF (0) smoothly */
    static const oyk_u8 order[3] = {
        static_cast<oyk_u8>(OYK_EOL_CR),
        static_cast<oyk_u8>(OYK_EOL_CRLF),
        static_cast<oyk_u8>(OYK_EOL_LF)
    };
    int idx = 0;
    for (int i = 0; i < 3; ++i) {
        if (order[i] == cur) { idx = i; break; }
    }
    idx = (idx + dir + 3) % 3;
    return order[idx];
}

static const char* pt_format_eol(oyk_u8 eol) {
    if (eol == OYK_EOL_CRLF) return "CRLF";
    if (eol == OYK_EOL_LF) return "LF";
    return "CR";
}

OykVtPassThru::OykVtPassThru()
    : ctx_(NULL),
      active_(0),
      serial_open_(0),
      ctrl_a_(0),
      overlay_(OYK_PT_OVL_NONE),
      rows_(25),
      cols_(80),
      set_focus_(0),
      set_btn_(0),
      rx_hold_len_(0) {
    memset(&cfg_, 0, sizeof(cfg_));
    memset(&draft_, 0, sizeof(draft_));
    memset(&hooks_, 0, sizeof(hooks_));
    strcpy(cfg_.port, "ser0");
    cfg_.baud = 9600UL;
    cfg_.flow = static_cast<oyk_u8>(OYK_FLOW_XONXOFF);
    cfg_.eol = static_cast<oyk_u8>(OYK_EOL_CR);
    draft_ = cfg_;
    status_msg_[0] = '\0';
    scratch_[0] = '\0';
}

void OykVtPassThru::init(const OykPassThruConfig* cfg,
                         const OykVtPassThruHooks* hooks,
                         void* ctx) {
    memset(&hooks_, 0, sizeof(hooks_));
    if (hooks) hooks_ = *hooks;
    ctx_ = ctx;
    if (cfg) {
        cfg_ = *cfg;
    }
    if (!cfg_.port[0]) strcpy(cfg_.port, "ser0");
    if (!hooks_.has_ser1 && strcmp(cfg_.port, "ser1") == 0) {
        strcpy(cfg_.port, "ser0");
    }
    if (cfg_.baud == 0UL) cfg_.baud = 9600UL;
    if (cfg_.flow > 2U) cfg_.flow = static_cast<oyk_u8>(OYK_FLOW_XONXOFF);
    if (cfg_.eol > 2U) cfg_.eol = static_cast<oyk_u8>(OYK_EOL_CR);
    draft_ = cfg_;
    status_msg_[0] = '\0';
}

void OykVtPassThru::tx_disp_str(const char* s) {
    if (!s || !hooks_.tx_display) return;
    size_t len = strlen(s);
    if (len > 0) hooks_.tx_display(s, len, ctx_);
}

void OykVtPassThru::reopen_serial() {
    if (serial_open_ && hooks_.close_serial) {
        hooks_.close_serial(ctx_);
    }
    serial_open_ = 0;
    if (hooks_.open_serial) {
        serial_open_ = hooks_.open_serial(cfg_.port, cfg_.baud, cfg_.flow, ctx_) ? 1 : 0;
    }
}

void OykVtPassThru::enter(int rows, int cols) {
    rows_ = (rows >= 16) ? rows : 25;
    cols_ = (cols >= 40) ? cols : 80;
    active_ = 1;
    ctrl_a_ = 0;
    overlay_ = OYK_PT_OVL_NONE;
    rx_hold_len_ = 0;
    status_msg_[0] = '\0';

    reopen_serial();
    tx_disp_str("\033[0m\033[2J\033[H\033[?25h");
    sprintf(scratch_, "--- VT100 Pass-Thru: %s %lu %s%s (Ctrl+A Z:Help  Ctrl+A X:Node) ---\r\n",
            cfg_.port,
            static_cast<unsigned long>(cfg_.baud),
            oyk_format_serial_flow(cfg_.flow),
            serial_open_ ? "" : " [OPEN ERR]");
    tx_disp_str(scratch_);
}

void OykVtPassThru::leave() {
    if (serial_open_ && hooks_.close_serial) {
        hooks_.close_serial(ctx_);
    }
    serial_open_ = 0;
    active_ = 0;
    ctrl_a_ = 0;
    overlay_ = OYK_PT_OVL_NONE;
    rx_hold_len_ = 0;
}

void OykVtPassThru::resize(int rows, int cols) {
    rows_ = (rows >= 16) ? rows : 25;
    cols_ = (cols >= 40) ? cols : 80;
    if (overlay_ == OYK_PT_OVL_SETTINGS) render_settings();
    else if (overlay_ == OYK_PT_OVL_HELP) render_help();
}

void OykVtPassThru::flush_hold_buf() {
    if (rx_hold_len_ > 0 && hooks_.tx_display) {
        hooks_.tx_display(reinterpret_cast<const char*>(rx_hold_), rx_hold_len_, ctx_);
    }
    rx_hold_len_ = 0;
}

void OykVtPassThru::poll() {
    if (!active_ || !serial_open_ || !hooks_.read_serial) return;
    oyk_u8 buf[96];
    for (int iter = 0; iter < 4; ++iter) {
        size_t n = hooks_.read_serial(buf, sizeof(buf), ctx_);
        if (n == 0) break;
        if (overlay_ == OYK_PT_OVL_NONE) {
            if (hooks_.tx_display) {
                hooks_.tx_display(reinterpret_cast<const char*>(buf), n, ctx_);
            }
        } else {
            size_t avail = sizeof(rx_hold_) - rx_hold_len_;
            if (avail > 0) {
                size_t cp = (n <= avail) ? n : avail;
                memcpy(rx_hold_ + rx_hold_len_, buf, cp);
                rx_hold_len_ += cp;
            }
        }
    }
}

void OykVtPassThru::draw_box(int top, int left, int h, int w, const char* title) {
    if (h < 3 || w < 6) return;
    int inner = w - 2;
    if (inner > 100) inner = 100;
    const char* fill_sgr = hooks_.default_monochrome ? "\033[0m" : "\033[44;97m";
    const char* bdr_sgr = hooks_.default_monochrome ? "\033[1m" : "\033[44;96m";

    sprintf(scratch_, "\033[%d;%dH%s\033(0l", top, left, bdr_sgr);
    tx_disp_str(scratch_);
    for (int i = 0; i < inner; ++i) scratch_[i] = 'q';
    scratch_[inner] = 'k';
    scratch_[inner + 1] = '\0';
    tx_disp_str(scratch_);
    tx_disp_str("\033(B");

    if (title && title[0] && inner > 4) {
        sprintf(scratch_, "\033[%d;%dH %s ", top, left + 2, title);
        tx_disp_str(scratch_);
    }

    for (int r = 1; r < h - 1; ++r) {
        sprintf(scratch_, "\033[%d;%dH%s\033(0x\033(B%s%*s%s\033(0x\033(B",
                top + r, left, bdr_sgr, fill_sgr, inner, "", bdr_sgr);
        tx_disp_str(scratch_);
    }

    sprintf(scratch_, "\033[%d;%dH%s\033(0m", top + h - 1, left, bdr_sgr);
    tx_disp_str(scratch_);
    for (int i = 0; i < inner; ++i) scratch_[i] = 'q';
    scratch_[inner] = 'j';
    scratch_[inner + 1] = '\0';
    tx_disp_str(scratch_);
    tx_disp_str("\033(B\033[0m");
}

void OykVtPassThru::draw_hdiv(int row, int left, int w) {
    int inner = w - 2;
    if (inner < 2) return;
    if (inner > 100) inner = 100;
    const char* bdr_sgr = hooks_.default_monochrome ? "\033[1m" : "\033[44;96m";
    sprintf(scratch_, "\033[%d;%dH%s\033(0t", row, left, bdr_sgr);
    tx_disp_str(scratch_);
    for (int i = 0; i < inner; ++i) scratch_[i] = 'q';
    scratch_[inner] = 'u';
    scratch_[inner + 1] = '\0';
    tx_disp_str(scratch_);
    tx_disp_str("\033(B\033[0m");
}

void OykVtPassThru::render_settings() {
    OykTuiRect mr;
    oyk_tui_center_modal(rows_, cols_, 16, 62, &mr);
    const int top = mr.top + 1;
    const int left = mr.left + 1;
    draw_box(top, left, mr.h, mr.w, "VT100 Pass-Thru Settings");

    const char* base = hooks_.default_monochrome ? "\033[0m" : "\033[44;97m";
    const char* inv = hooks_.default_monochrome ? "\033[7m" : "\033[46;30m";
    const int mono = hooks_.default_monochrome ? 1 : 0;

    char val[32];
    for (int f = 0; f < 7; ++f) {
        const char* lbl = "";
        if (f == 0) {
            lbl = "Serial Port   :";
            sprintf(val, hooks_.has_ser1 ? "< %s >" : "%s (fixed)", draft_.port);
        } else if (f == 1) {
            lbl = "Baud Rate     :";
            sprintf(val, "< %lu >", static_cast<unsigned long>(draft_.baud));
        } else if (f == 2) {
            lbl = "Flow Control  :";
            sprintf(val, "< %s >", oyk_format_serial_flow(draft_.flow));
        } else if (f == 3) {
            lbl = "Local Echo    :";
            sprintf(val, "< %s >", draft_.echo ? "ON" : "OFF");
        } else if (f == 4) {
            lbl = "Transmit EOL  :";
            sprintf(val, "< %s >", pt_format_eol(draft_.eol));
        } else if (f == 5) {
            lbl = "Auto-Start    :";
            sprintf(val, "< %s >", draft_.autostart ? "ON" : "OFF");
        } else {
            lbl = "Standalone    :";
            sprintf(val, "< %s >", draft_.standalone ? "ON" : "OFF");
        }
        const char* vs = (set_focus_ == f) ? inv : base;
        sprintf(scratch_, "\033[%d;%dH%s %-15s %s %-24s %s\033[0m",
                top + 2 + f, left + 2, base, lbl, vs, val, base);
        tx_disp_str(scratch_);
    }

    if (status_msg_[0]) {
        sprintf(scratch_, "\033[%d;%dH%s%-56.56s\033[0m", top + 10, left + 2, base, status_msg_);
        tx_disp_str(scratch_);
    }

    draw_hdiv(top + mr.h - 4, left, mr.w);

    static const char* const BTNS[3] = {"Apply", "Save", "Cancel"};
    sprintf(scratch_, "\033[%d;%dH%s", top + mr.h - 3, left + 2, base);
    tx_disp_str(scratch_);
    for (int b = 0; b < 3; ++b) {
        int foc = (set_focus_ == 7 && set_btn_ == b);
        const char* bs = foc ? inv : (mono ? "\033[0m" : "\033[40;37m");
        if (mono) {
            sprintf(scratch_, "%s [ %s ] %s  ", bs, BTNS[b], base);
        } else {
            sprintf(scratch_, "%s  %s  %s  ", bs, BTNS[b], base);
        }
        tx_disp_str(scratch_);
    }
    sprintf(scratch_, "\033[%d;%dH%s%-56.56s\033[0m",
            top + mr.h - 2, left + 2, base,
            "Up/Dn:Field  Lt/Rt/Spc:Change  Enter:Select  Esc:Close");
    tx_disp_str(scratch_);
}

void OykVtPassThru::render_help() {
    OykTuiRect mr;
    oyk_tui_center_modal(rows_, cols_, 13, 60, &mr);
    const int top = mr.top + 1;
    const int left = mr.left + 1;
    draw_box(top, left, mr.h, mr.w, "VT100 Pass-Thru Help");

    const char* base = hooks_.default_monochrome ? "\033[0m" : "\033[44;97m";
    static const char* const LINES[7] = {
        "Ctrl+A X   : Exit Pass-Thru and start/return to OYK NODE",
        "Ctrl+A S   : Open Pass-Thru Serial & Mode Settings",
        "Ctrl+A A   : Send literal Ctrl+A (0x01) to serial port",
        "Ctrl+A Z   : Show this Help dialog",
        "",
        "Settings are saved under [passthru] in node.cfg.",
        "Standalone skips AX.25 node startup until Ctrl+A X."
    };
    for (int i = 0; i < 7; ++i) {
        sprintf(scratch_, "\033[%d;%dH%s%-55.55s\033[0m", top + 2 + i, left + 2, base, LINES[i]);
        tx_disp_str(scratch_);
    }
    draw_hdiv(top + mr.h - 3, left, mr.w);
    sprintf(scratch_, "\033[%d;%dH%s%-55.55s\033[0m",
            top + mr.h - 2, left + 2, base, "Press Esc or Enter to return to Pass-Thru.");
    tx_disp_str(scratch_);
}

void OykVtPassThru::close_overlay() {
    overlay_ = OYK_PT_OVL_NONE;
    status_msg_[0] = '\0';
    tx_disp_str("\033[0m\033[2J\033[H");
    sprintf(scratch_, "--- VT100 Pass-Thru: %s %lu %s%s (Ctrl+A Z:Help  Ctrl+A X:Node) ---\r\n",
            cfg_.port,
            static_cast<unsigned long>(cfg_.baud),
            oyk_format_serial_flow(cfg_.flow),
            serial_open_ ? "" : " [OPEN ERR]");
    tx_disp_str(scratch_);
    flush_hold_buf();
}

void OykVtPassThru::commit_settings(int do_save) {
    int need_reopen = (strcmp(cfg_.port, draft_.port) != 0 ||
                       cfg_.baud != draft_.baud ||
                       cfg_.flow != draft_.flow);
    cfg_ = draft_;
    cfg_.present = 1;
    if (need_reopen) reopen_serial();
    if (do_save && hooks_.save_config) {
        if (hooks_.save_config(&cfg_, ctx_)) {
            close_overlay();
        } else {
            strcpy(status_msg_, "Failed to save [passthru] settings.");
            render_settings();
        }
    } else {
        close_overlay();
    }
}

void OykVtPassThru::handle_overlay_key(int key) {
    if (overlay_ == OYK_PT_OVL_HELP) {
        if (key == OYK_VTK_ESC || key == OYK_VTK_ENTER || key == ' ') {
            close_overlay();
        }
        return;
    }
    if (overlay_ != OYK_PT_OVL_SETTINGS) return;

    if (key == OYK_VTK_ESC) {
        close_overlay();
        return;
    }
    if (key == OYK_VTK_UP) {
        set_focus_ = (set_focus_ + 7) % 8;
        render_settings();
        return;
    }
    if (key == OYK_VTK_DOWN || key == OYK_VTK_TAB) {
        set_focus_ = (set_focus_ + 1) % 8;
        render_settings();
        return;
    }
    if (set_focus_ == 7) {
        if (key == OYK_VTK_LEFT) {
            set_btn_ = (set_btn_ + 2) % 3;
            render_settings();
        } else if (key == OYK_VTK_RIGHT) {
            set_btn_ = (set_btn_ + 1) % 3;
            render_settings();
        } else if (key == OYK_VTK_ENTER || key == ' ') {
            if (set_btn_ == 2) close_overlay();
            else commit_settings(set_btn_ == 1 ? 1 : 0);
        }
        return;
    }

    int dir = 0;
    if (key == OYK_VTK_LEFT) dir = -1;
    else if (key == OYK_VTK_RIGHT || key == ' ') dir = 1;
    else if (key == OYK_VTK_ENTER) {
        commit_settings(0);
        return;
    }
    if (dir != 0) {
        if (set_focus_ == 0 && hooks_.has_ser1) {
            strcpy(draft_.port, (strcmp(draft_.port, "ser0") == 0) ? "ser1" : "ser0");
        } else if (set_focus_ == 1) {
            draft_.baud = pt_cycle_baud(draft_.baud, dir);
        } else if (set_focus_ == 2) {
            draft_.flow = pt_cycle_flow(draft_.flow, dir);
        } else if (set_focus_ == 3) {
            draft_.echo = draft_.echo ? 0U : 1U;
        } else if (set_focus_ == 4) {
            draft_.eol = pt_cycle_eol(draft_.eol, dir);
        } else if (set_focus_ == 5) {
            draft_.autostart = draft_.autostart ? 0U : 1U;
        } else if (set_focus_ == 6) {
            draft_.standalone = draft_.standalone ? 0U : 1U;
        }
        status_msg_[0] = '\0';
        render_settings();
    }
}

void OykVtPassThru::send_serial_byte(oyk_u8 ch) {
    if (hooks_.write_serial && serial_open_) {
        hooks_.write_serial(&ch, 1U, ctx_);
    }
    if (cfg_.echo && hooks_.tx_display) {
        hooks_.tx_display(reinterpret_cast<const char*>(&ch), 1U, ctx_);
    }
}

void OykVtPassThru::feed_input(const oyk_u8* data, size_t len) {
    if (!active_ || !data || len == 0) return;

    for (size_t i = 0; i < len; ++i) {
        oyk_u8 b = data[i];
        if (overlay_ != OYK_PT_OVL_NONE) {
            if (b == 0x1BU) {
                if (i + 2 < len && data[i + 1] == '[') {
                    char code = static_cast<char>(data[i + 2]);
                    i += 2;
                    if (code == 'A') handle_overlay_key(OYK_VTK_UP);
                    else if (code == 'B') handle_overlay_key(OYK_VTK_DOWN);
                    else if (code == 'C') handle_overlay_key(OYK_VTK_RIGHT);
                    else if (code == 'D') handle_overlay_key(OYK_VTK_LEFT);
                    continue;
                }
                handle_overlay_key(OYK_VTK_ESC);
                continue;
            }
            if (b == '\r' || b == '\n') handle_overlay_key(OYK_VTK_ENTER);
            else if (b == '\t') handle_overlay_key(OYK_VTK_TAB);
            else handle_overlay_key(static_cast<int>(b));
            continue;
        }

        if (ctrl_a_) {
            ctrl_a_ = 0;
            if (b == 'x' || b == 'X') {
                leave();
                if (hooks_.on_exit_to_node) hooks_.on_exit_to_node(ctx_);
                return;
            }
            if (b == 's' || b == 'S') {
                draft_ = cfg_;
                set_focus_ = 0;
                set_btn_ = 0;
                status_msg_[0] = '\0';
                overlay_ = OYK_PT_OVL_SETTINGS;
                render_settings();
                continue;
            }
            if (b == 'z' || b == 'Z' || b == '?') {
                overlay_ = OYK_PT_OVL_HELP;
                render_help();
                continue;
            }
            if (b == 'a' || b == 'A' || b == 0x01U) {
                send_serial_byte(0x01U);
                continue;
            }
            /* Forward unrecognised key cleanly */
        }

        if (b == 0x01U) {
            ctrl_a_ = 1;
            continue;
        }

        if (b == '\r') {
            if (cfg_.eol == OYK_EOL_CRLF) {
                send_serial_byte('\r');
                send_serial_byte('\n');
            } else if (cfg_.eol == OYK_EOL_LF) {
                send_serial_byte('\n');
            } else {
                send_serial_byte('\r');
            }
            continue;
        }

        send_serial_byte(b);
    }
}
