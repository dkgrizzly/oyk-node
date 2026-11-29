/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

#ifndef OYK_PICO_PICOTERM_CONSOLE_HPP
#define OYK_PICO_PICOTERM_CONSOLE_HPP

#include "oyk_pico_config.h"
#include "oyk_vt100.h"
#include "pico_console.hpp"
#include "pico_picoterm_vga.hpp"
#include "pico_picoterm_input.hpp"

/*
 * picoTerm (pT) Local 80x25 Monochrome VGA Console:
 * Integrates oyk-vt100 (monochrome [ Label ] + inverse ESC[7m focus),
 * PicoTermVga scanline raster (640x480@60Hz), and PicoTermInput
 * (PS/2 / ADB / USB-A mutually exclusive input + SW1 mode switch).
 */

class PicoTermConsole {
public:
    PicoTermConsole();

    void init(PicoConsole* console);
    void connect_and_probe();
    void poll_tick(oyk_u32 now_ms);
    void flush();

    const OykVt100* vt() const { return &vt_; }
    OykVt100* vt() { return &vt_; }
    PicoTermVga* vga() { return &vga_; }
    const PicoTermVga* vga() const { return &vga_; }
    PicoTermInput* input() { return &input_; }
    const PicoTermInput* input() const { return &input_; }
    const char* last_notice() const { return last_notice_; }

    static size_t tx_trampoline(const char* data, size_t len, void* ctx);

private:
    static void vt_reply_trampoline(void* ctx, const char* data, size_t len);
    static void input_notice_trampoline(const char* notice, void* ctx);
    void drain_vt_replies();

    PicoConsole* console_;
    OykVt100 vt_;
    PicoTermVga vga_;
    PicoTermInput input_;
    oyk_u8 reply_buf_[64];
    size_t reply_len_;
    int draining_replies_;
    char last_notice_[48];
};

#endif /* OYK_PICO_PICOTERM_CONSOLE_HPP */
