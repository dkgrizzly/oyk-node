/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

#ifndef OYK_PICO_PICOTERM_INPUT_HPP
#define OYK_PICO_PICOTERM_INPUT_HPP

#include "oyk_pico_config.h"
#include "oyk_portable.hpp"
#include "pico_picoterm_vga.hpp"

/*
 * picoTerm (pT) Mutually Exclusive Input Controller:
 *   1. PS/2  : KB on GP12(CLK)/GP13(DAT), Mouse on GP10(CLK)/GP11(DAT)
 *   2. ADB   : Single-wire GP7 (Apple Desktop Bus KB addr 2 + Mouse addr 3)
 *   3. USB-A : GP14(D+)/GP15(D-) via PIO1 (Pico-PIO-USB HID + Hub)
 *   Plus debounced physical SW1 button on GP6 (active-LOW) cycling modes.
 */

enum PicoTermInputMode {
    PICOTERM_INPUT_NONE = 0,
    PICOTERM_INPUT_PS2  = 1,
    PICOTERM_INPUT_ADB  = 2,
    PICOTERM_INPUT_USBA = 3
};

typedef void (*PicoTermInputNoticeFn)(const char* notice, void* ctx);

class PicoTermInput {
public:
    PicoTermInput();

    void init(PicoTermVga* vga, PicoTermInputNoticeFn notice_cb, void* notice_ctx);
    PicoTermInputMode probe_and_select();
    int  select_mode(PicoTermInputMode mode);
    void cycle_sw1_mode(oyk_u32 now_ms);
    void poll(oyk_u32 now_ms);

    size_t read_vt100(oyk_u8* out, size_t cap);

    PicoTermInputMode active_mode() const { return active_mode_; }
    int  auto_mode() const { return auto_mode_; }
    int  usba_standby() const { return usba_standby_; }
    const char* active_mode_label() const;
    int  sw1_cycle_step() const { return sw1_step_; }
    int  ps2_active() const { return active_mode_ == PICOTERM_INPUT_PS2; }
    int  adb_active() const { return active_mode_ == PICOTERM_INPUT_ADB; }
    int  usba_active() const { return active_mode_ == PICOTERM_INPUT_USBA; }

    /* HID / USB-A forwarding hooks (from rhport 1 callbacks) */
    void on_usb_hid_kbd_report(const oyk_u8 report[8]);
    void on_usb_hid_mouse_report(oyk_u8 buttons, int dx, int dy);

    /* Host simulation & decoder test hooks */
    void sim_set_probe_presence(int has_ps2, int has_adb, int has_usba);
    void sim_inject_ps2_scancode(oyk_u8 byte);
    void sim_inject_ps2_mouse(const oyk_u8 pkt[3]);
    void sim_inject_adb_kbd(oyk_u8 b0, oyk_u8 b1);
    void sim_inject_adb_mouse(oyk_u8 b0, oyk_u8 b1);
    void sim_press_sw1(oyk_u32 now_ms);

private:
    void deinit_active_backend();
    void enqueue_vt_bytes(const oyk_u8* data, size_t len);
    void enqueue_vt_str(const char* s);
    void update_mouse_state(int dx, int dy, oyk_u8 buttons);
    void emit_notice(const char* text);

    void decode_ps2_byte(oyk_u8 b);
    void decode_ps2_mouse_byte(oyk_u8 b);
    void decode_adb_kbd_byte(oyk_u8 raw);
    void emit_hid_usage(oyk_u8 usage, oyk_u8 mods);

    PicoTermVga* vga_;
    PicoTermInputNoticeFn notice_cb_;
    void* notice_ctx_;
    PicoTermInputMode active_mode_;
    int auto_mode_;
    int usba_standby_;
    int sw1_step_;

    /* VT100 input queue */
    oyk_u8 vt_q_[256];
    size_t vt_head_;
    size_t vt_tail_;
    size_t vt_count_;

    /* PS/2 state */
    int ps2_break_;
    int ps2_ext_;
    oyk_u8 ps2_shift_;
    oyk_u8 ps2_ctrl_;
    oyk_u8 ps2_mouse_buf_[3];
    int ps2_mouse_pos_;

    /* ADB state */
    oyk_u8 adb_shift_;
    oyk_u8 adb_ctrl_;
    oyk_u32 adb_last_poll_ms_;

    /* USB HID previous report */
    oyk_u8 hid_prev_keys_[6];

    /* Shared mouse position */
    int mouse_x_;
    int mouse_y_;
    oyk_u8 mouse_btns_;

    /* Debounced SW1 state */
    int sw1_prev_low_;
    oyk_u32 sw1_last_edge_ms_;

    /* Host probe simulation flags */
    int sim_has_ps2_;
    int sim_has_adb_;
    int sim_has_usba_;
};

#endif /* OYK_PICO_PICOTERM_INPUT_HPP */
