/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

#include "pico_picoterm_console.hpp"
#include "pico_usb_host.hpp"

#include <string.h>

static void pt_nop_fill(void* /*ctx*/, uint16_t /*px*/, uint16_t /*py*/,
                        uint16_t /*pw*/, uint16_t /*ph*/, uint32_t /*bg_rgb24*/) {}
static void pt_nop_blit(void* /*ctx*/, uint16_t /*px*/, uint16_t /*py*/, uint16_t /*glyph*/,
                        const uint8_t* /*rows*/, uint8_t /*w*/, uint8_t /*h*/,
                        uint32_t /*fg_rgb24*/, uint32_t /*bg_rgb24*/, uint8_t /*attr*/) {}
static void pt_nop_cursor(void* /*ctx*/, uint16_t /*px*/, uint16_t /*py*/, uint8_t /*w*/, uint8_t /*h*/,
                          const OykVtCell* /*cell*/, uint32_t /*fg_rgb24*/, uint32_t /*bg_rgb24*/, int /*vis*/) {}

PicoTermConsole::PicoTermConsole()
    : console_(NULL),
      reply_len_(0),
      draining_replies_(0) {
    memset(&vt_, 0, sizeof(vt_));
    memset(reply_buf_, 0, sizeof(reply_buf_));
    last_notice_[0] = '\0';
}

void PicoTermConsole::init(PicoConsole* console) {
    console_ = console;
    reply_len_ = 0;
    draining_replies_ = 0;
    last_notice_[0] = '\0';

    OykVtRenderer r;
    memset(&r, 0, sizeof(r));
    r.ctx = this;
    r.fill_rect = pt_nop_fill;
    r.blit_glyph = pt_nop_blit;
    r.draw_cursor = pt_nop_cursor;

    OykVtCallbacks cbs;
    memset(&cbs, 0, sizeof(cbs));
    cbs.ctx = this;
    cbs.on_reply = PicoTermConsole::vt_reply_trampoline;

    oyk_vt100_init(&vt_, oyk_vt_font_4x8(), 80, 25, &r, &cbs);
    vga_.init(&vt_);
    input_.init(&vga_, PicoTermConsole::input_notice_trampoline, this);
    input_.probe_and_select();
    pico_usb_host_set_usba_enabled(input_.usba_active() ? 1 : 0);
}

void PicoTermConsole::connect_and_probe() {
    if (!console_) return;
    console_->set_input_mode_label(input_.active_mode_label());
    console_->on_usb_connect();
    /* Advertise monochrome VT100 (80x25) so OykVtConsole uses bracketed [ Label ] + ESC[7m */
    static const oyk_u8 kInitReplies[] = "\033[?1;2c\033[25;80R";
    console_->feed_input(kInitReplies, sizeof(kInitReplies) - 1U);
    oyk_vt100_flush(&vt_);
}

void PicoTermConsole::vt_reply_trampoline(void* ctx, const char* data, size_t len) {
    PicoTermConsole* self = static_cast<PicoTermConsole*>(ctx);
    if (!self || !data || len == 0) return;
    size_t room = sizeof(self->reply_buf_) - self->reply_len_;
    size_t n = (len < room) ? len : room;
    if (n > 0) {
        memcpy(self->reply_buf_ + self->reply_len_, data, n);
        self->reply_len_ += n;
    }
}

void PicoTermConsole::drain_vt_replies() {
    if (draining_replies_ || !console_ || reply_len_ == 0) return;
    draining_replies_ = 1;
    oyk_u8 tmp[64];
    size_t n = reply_len_;
    if (n > sizeof(tmp)) n = sizeof(tmp);
    memcpy(tmp, reply_buf_, n);
    reply_len_ = 0;
    console_->feed_input(tmp, n);
    draining_replies_ = 0;
}

void PicoTermConsole::input_notice_trampoline(const char* notice, void* ctx) {
    PicoTermConsole* self = static_cast<PicoTermConsole*>(ctx);
    if (!self || !notice) return;
    strncpy(self->last_notice_, notice, sizeof(self->last_notice_) - 1U);
    self->last_notice_[sizeof(self->last_notice_) - 1U] = '\0';
    pico_usb_host_set_usba_enabled(self->input_.usba_active() ? 1 : 0);
    if (self->console_) {
        self->console_->set_input_mode_label(self->input_.active_mode_label());
        self->console_->set_banner_notice(self->last_notice_);
        if (!self->console_->passthru_active()) self->console_->render();
    }
}

size_t PicoTermConsole::tx_trampoline(const char* data, size_t len, void* ctx) {
    PicoTermConsole* self = static_cast<PicoTermConsole*>(ctx);
    if (!self || !data || len == 0) return 0U;
    oyk_vt100_write(&self->vt_, data, len);
    self->drain_vt_replies();
    return len;
}

void PicoTermConsole::flush() {
    oyk_vt100_flush(&vt_);
}

void PicoTermConsole::poll_tick(oyk_u32 now_ms) {
    pico_usb_host_set_usba_enabled(input_.usba_active() ? 1 : 0);
    pico_usb_host_poll(&input_);
    input_.poll(now_ms);
    oyk_u8 in_buf[64];
    size_t got = input_.read_vt100(in_buf, sizeof(in_buf));
    if (got > 0 && console_) {
        console_->feed_input(in_buf, got);
    }
    drain_vt_replies();
    oyk_vt100_flush(&vt_);
}
