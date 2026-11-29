/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

#ifndef OYK_VT_PASSTHRU_HPP
#define OYK_VT_PASSTHRU_HPP

/*
 * Strict C++98 / <= 1,024 B Stack Reusable VT100 Pass-Thru Serial Bridge
 * shared across picoTerm (80x25 monochrome VGA) and ClockworkPi PicoCalc
 * (Pico & Luckfox Lyra builds).
 */

#include "oyk_portable.hpp"
#include "oyk_tui.hpp"
#include "oyk_vt_console.hpp"

enum OykVtPassThruOverlay {
    OYK_PT_OVL_NONE = 0,
    OYK_PT_OVL_SETTINGS = 1,
    OYK_PT_OVL_HELP = 2
};

struct OykVtPassThruHooks {
    OykVtTxFn tx_display;
    int    (*open_serial)(const char* port, oyk_u32 baud, oyk_u8 flow, void* ctx);
    void   (*close_serial)(void* ctx);
    size_t (*write_serial)(const oyk_u8* data, size_t len, void* ctx);
    size_t (*read_serial)(oyk_u8* out, size_t cap, void* ctx);
    int    (*save_config)(const OykPassThruConfig* pt, void* ctx);
    void   (*on_exit_to_node)(void* ctx);
    int has_ser1;
    int default_monochrome;
};

class OykVtPassThru {
public:
    OykVtPassThru();

    void init(const OykPassThruConfig* cfg, const OykVtPassThruHooks* hooks, void* ctx);
    void enter(int rows, int cols);
    void leave();
    void resize(int rows, int cols);
    void poll();
    void feed_input(const oyk_u8* data, size_t len);

    int active() const { return active_; }
    int serial_open() const { return serial_open_; }
    OykVtPassThruOverlay overlay() const { return overlay_; }
    const OykPassThruConfig& config() const { return cfg_; }
    const char* status_msg() const { return status_msg_; }

    int settings_focus() const { return set_focus_; }
    int settings_btn() const { return set_btn_; }
    const OykPassThruConfig& draft() const { return draft_; }

private:
    void tx_disp_str(const char* s);
    void draw_box(int top, int left, int h, int w, const char* title);
    void draw_hdiv(int row, int left, int w);
    void render_settings();
    void render_help();
    void close_overlay();
    void reopen_serial();
    void flush_hold_buf();
    void send_serial_byte(oyk_u8 ch);
    void handle_overlay_key(int key);
    void commit_settings(int do_save);

    OykPassThruConfig cfg_;
    OykPassThruConfig draft_;
    OykVtPassThruHooks hooks_;
    void* ctx_;
    int active_;
    int serial_open_;
    int ctrl_a_;
    OykVtPassThruOverlay overlay_;
    int rows_;
    int cols_;
    int set_focus_;
    int set_btn_;
    char status_msg_[80];
    oyk_u8 rx_hold_[256];
    size_t rx_hold_len_;
    char scratch_[256];
};

#endif /* OYK_VT_PASSTHRU_HPP */
