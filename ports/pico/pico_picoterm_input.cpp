/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

#include "pico_picoterm_input.hpp"

#include <stdio.h>
#include <string.h>

static PicoTermInput* s_input_inst = NULL;

/* USB HID Boot Keyboard Usage IDs [0x04..0x27] -> unshifted/shifted ASCII */
static char hid_usage_to_ascii(oyk_u8 u, int shift) {
    if (u >= 0x04U && u <= 0x1DU) {
        return static_cast<char>((shift ? 'A' : 'a') + (u - 0x04U));
    }
    static const char* const kNumNorm = "1234567890";
    static const char* const kNumShft = "!@#$%^&*()";
    if (u >= 0x1EU && u <= 0x27U) {
        return shift ? kNumShft[u - 0x1EU] : kNumNorm[u - 0x1EU];
    }
    switch (u) {
        case 0x28U: return '\r';
        case 0x29U: return 0x1B;
        case 0x2AU: return 0x7F;
        case 0x2BU: return '\t';
        case 0x2CU: return ' ';
        case 0x2DU: return shift ? '_' : '-';
        case 0x2EU: return shift ? '+' : '=';
        case 0x2FU: return shift ? '{' : '[';
        case 0x30U: return shift ? '}' : ']';
        case 0x31U: return shift ? '|' : '\\';
        case 0x33U: return shift ? ':' : ';';
        case 0x34U: return shift ? '"' : '\'';
        case 0x35U: return shift ? '~' : '`';
        case 0x36U: return shift ? '<' : ',';
        case 0x37U: return shift ? '>' : '.';
        case 0x38U: return shift ? '?' : '/';
        default:    return 0;
    }
}

/* PS/2 Set 2 basic make code table (0x00..0x7F) -> ASCII (0 if special) */
static char ps2_set2_to_ascii(oyk_u8 sc, int shift) {
    switch (sc) {
        case 0x0DU: return '\t';
        case 0x0EU: return shift ? '~' : '`';
        case 0x15U: return shift ? 'Q' : 'q';
        case 0x16U: return shift ? '!' : '1';
        case 0x1AU: return shift ? 'Z' : 'z';
        case 0x1BU: return shift ? 'S' : 's';
        case 0x1CU: return shift ? 'A' : 'a';
        case 0x1DU: return shift ? 'W' : 'w';
        case 0x1EU: return shift ? '@' : '2';
        case 0x21U: return shift ? 'C' : 'c';
        case 0x22U: return shift ? 'X' : 'x';
        case 0x23U: return shift ? 'D' : 'd';
        case 0x24U: return shift ? 'E' : 'e';
        case 0x25U: return shift ? '$' : '4';
        case 0x26U: return shift ? '#' : '3';
        case 0x29U: return ' ';
        case 0x2AU: return shift ? 'V' : 'v';
        case 0x2BU: return shift ? 'F' : 'f';
        case 0x2CU: return shift ? 'T' : 't';
        case 0x2DU: return shift ? 'R' : 'r';
        case 0x2EU: return shift ? '%' : '5';
        case 0x31U: return shift ? 'N' : 'n';
        case 0x32U: return shift ? 'B' : 'b';
        case 0x33U: return shift ? 'H' : 'h';
        case 0x34U: return shift ? 'G' : 'g';
        case 0x35U: return shift ? 'Y' : 'y';
        case 0x36U: return shift ? '^' : '6';
        case 0x3AU: return shift ? 'M' : 'm';
        case 0x3BU: return shift ? 'J' : 'j';
        case 0x3CU: return shift ? 'U' : 'u';
        case 0x3DU: return shift ? '&' : '7';
        case 0x3EU: return shift ? '*' : '8';
        case 0x41U: return shift ? '<' : ',';
        case 0x42U: return shift ? 'K' : 'k';
        case 0x43U: return shift ? 'I' : 'i';
        case 0x44U: return shift ? 'O' : 'o';
        case 0x45U: return shift ? ')' : '0';
        case 0x46U: return shift ? '(' : '9';
        case 0x49U: return shift ? '>' : '.';
        case 0x4AU: return shift ? '?' : '/';
        case 0x4BU: return shift ? 'L' : 'l';
        case 0x4CU: return shift ? ':' : ';';
        case 0x4DU: return shift ? 'P' : 'p';
        case 0x4EU: return shift ? '_' : '-';
        case 0x52U: return shift ? '"' : '\'';
        case 0x54U: return shift ? '{' : '[';
        case 0x55U: return shift ? '+' : '=';
        case 0x5AU: return '\r';
        case 0x5BU: return shift ? '}' : ']';
        case 0x5DU: return shift ? '|' : '\\';
        case 0x66U: return 0x7F;
        case 0x76U: return 0x1B;
        default:    return 0;
    }
}

/* ADB keycode (0..127) -> ASCII */
static char adb_key_to_ascii(oyk_u8 code, int shift) {
    switch (code) {
        case 0x00U: return shift ? 'A' : 'a';
        case 0x01U: return shift ? 'S' : 's';
        case 0x02U: return shift ? 'D' : 'd';
        case 0x03U: return shift ? 'F' : 'f';
        case 0x04U: return shift ? 'H' : 'h';
        case 0x05U: return shift ? 'G' : 'g';
        case 0x06U: return shift ? 'Z' : 'z';
        case 0x07U: return shift ? 'X' : 'x';
        case 0x08U: return shift ? 'C' : 'c';
        case 0x09U: return shift ? 'V' : 'v';
        case 0x0BU: return shift ? 'B' : 'b';
        case 0x0CU: return shift ? 'Q' : 'q';
        case 0x0DU: return shift ? 'W' : 'w';
        case 0x0EU: return shift ? 'E' : 'e';
        case 0x0FU: return shift ? 'R' : 'r';
        case 0x10U: return shift ? 'Y' : 'y';
        case 0x11U: return shift ? 'T' : 't';
        case 0x12U: return shift ? '!' : '1';
        case 0x13U: return shift ? '@' : '2';
        case 0x14U: return shift ? '#' : '3';
        case 0x15U: return shift ? '$' : '4';
        case 0x16U: return shift ? '^' : '6';
        case 0x17U: return shift ? '%' : '5';
        case 0x18U: return shift ? '+' : '=';
        case 0x19U: return shift ? '(' : '9';
        case 0x1AU: return shift ? '&' : '7';
        case 0x1BU: return shift ? '_' : '-';
        case 0x1CU: return shift ? '*' : '8';
        case 0x1DU: return shift ? ')' : '0';
        case 0x1EU: return shift ? '}' : ']';
        case 0x1FU: return shift ? 'O' : 'o';
        case 0x20U: return shift ? 'U' : 'u';
        case 0x21U: return shift ? '{' : '[';
        case 0x22U: return shift ? 'I' : 'i';
        case 0x23U: return shift ? 'P' : 'p';
        case 0x24U: return '\r';
        case 0x25U: return shift ? 'L' : 'l';
        case 0x26U: return shift ? 'J' : 'j';
        case 0x27U: return shift ? '"' : '\'';
        case 0x28U: return shift ? 'K' : 'k';
        case 0x29U: return shift ? ':' : ';';
        case 0x2AU: return shift ? '|' : '\\';
        case 0x2BU: return shift ? '<' : ',';
        case 0x2CU: return shift ? '?' : '/';
        case 0x2DU: return shift ? 'N' : 'n';
        case 0x2EU: return shift ? 'M' : 'm';
        case 0x2FU: return shift ? '>' : '.';
        case 0x30U: return '\t';
        case 0x31U: return ' ';
        case 0x32U: return shift ? '~' : '`';
        case 0x33U: return 0x7F;
        case 0x35U: return 0x1B;
        default:    return 0;
    }
}

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE

#include "pico/stdlib.h"
#include "hardware/gpio.h"
#include "hardware/irq.h"

/* PS/2 bit-bang frame accumulators driven by falling-edge IRQ on CLK */
static volatile oyk_u16 s_ps2_kb_shift = 0U;
static volatile oyk_u8 s_ps2_kb_bit = 0U;
static volatile oyk_u8 s_ps2_kb_ring[32];
static volatile oyk_u8 s_ps2_kb_head = 0U;
static volatile oyk_u8 s_ps2_kb_tail = 0U;

static volatile oyk_u16 s_ps2_mse_shift = 0U;
static volatile oyk_u8 s_ps2_mse_bit = 0U;
static volatile oyk_u8 s_ps2_mse_ring[32];
static volatile oyk_u8 s_ps2_mse_head = 0U;
static volatile oyk_u8 s_ps2_mse_tail = 0U;

static void ps2_gpio_irq(uint gpio, uint32_t events) {
    if (!(events & GPIO_IRQ_EDGE_FALL)) return;
    if (gpio == OYK_PICOTERM_PS2_KB_CLK) {
        oyk_u16 bit = gpio_get(OYK_PICOTERM_PS2_KB_DAT) ? 1U : 0U;
        oyk_u8 idx = s_ps2_kb_bit;
        if (idx == 0U && bit == 0U) {
            s_ps2_kb_shift = 0U;
            s_ps2_kb_bit = 1U;
        } else if (idx >= 1U && idx <= 8U) {
            s_ps2_kb_shift |= static_cast<oyk_u16>(bit << (idx - 1U));
            s_ps2_kb_bit++;
        } else if (idx == 9U) {
            s_ps2_kb_bit++;
        } else if (idx == 10U) {
            if (bit == 1U) {
                oyk_u8 nh = static_cast<oyk_u8>((s_ps2_kb_head + 1U) & 31U);
                if (nh != s_ps2_kb_tail) {
                    s_ps2_kb_ring[s_ps2_kb_head] = static_cast<oyk_u8>(s_ps2_kb_shift & 0xFFU);
                    s_ps2_kb_head = nh;
                }
            }
            s_ps2_kb_bit = 0U;
        } else {
            s_ps2_kb_bit = 0U;
        }
    } else if (gpio == OYK_PICOTERM_PS2_MSE_CLK) {
        oyk_u16 bit = gpio_get(OYK_PICOTERM_PS2_MSE_DAT) ? 1U : 0U;
        oyk_u8 idx = s_ps2_mse_bit;
        if (idx == 0U && bit == 0U) {
            s_ps2_mse_shift = 0U;
            s_ps2_mse_bit = 1U;
        } else if (idx >= 1U && idx <= 8U) {
            s_ps2_mse_shift |= static_cast<oyk_u16>(bit << (idx - 1U));
            s_ps2_mse_bit++;
        } else if (idx == 9U) {
            s_ps2_mse_bit++;
        } else if (idx == 10U) {
            if (bit == 1U) {
                oyk_u8 nh = static_cast<oyk_u8>((s_ps2_mse_head + 1U) & 31U);
                if (nh != s_ps2_mse_tail) {
                    s_ps2_mse_ring[s_ps2_mse_head] = static_cast<oyk_u8>(s_ps2_mse_shift & 0xFFU);
                    s_ps2_mse_head = nh;
                }
            }
            s_ps2_mse_bit = 0U;
        } else {
            s_ps2_mse_bit = 0U;
        }
    }
}

static void hw_init_ps2_pins(int enable) {
    const uint pins[4] = {
        OYK_PICOTERM_PS2_KB_CLK, OYK_PICOTERM_PS2_KB_DAT,
        OYK_PICOTERM_PS2_MSE_CLK, OYK_PICOTERM_PS2_MSE_DAT
    };
    s_ps2_kb_bit = 0U;
    s_ps2_mse_bit = 0U;
    s_ps2_kb_head = s_ps2_kb_tail = 0U;
    s_ps2_mse_head = s_ps2_mse_tail = 0U;
    for (int i = 0; i < 4; ++i) {
        gpio_set_irq_enabled(pins[i], GPIO_IRQ_EDGE_FALL, false);
        gpio_init(pins[i]);
        gpio_set_dir(pins[i], GPIO_IN);
        gpio_pull_up(pins[i]);
    }
    if (enable) {
        gpio_set_irq_enabled_with_callback(OYK_PICOTERM_PS2_KB_CLK, GPIO_IRQ_EDGE_FALL, true, ps2_gpio_irq);
        gpio_set_irq_enabled(OYK_PICOTERM_PS2_MSE_CLK, GPIO_IRQ_EDGE_FALL, true);
    }
}

static int hw_ps2_send_byte(uint clk_pin, uint dat_pin, oyk_u8 val) {
    /* Host-to-device PS/2 request: hold CLK low 100us, pull DAT low, release CLK */
    gpio_set_dir(clk_pin, GPIO_OUT);
    gpio_put(clk_pin, 0);
    sleep_us(120);
    gpio_set_dir(dat_pin, GPIO_OUT);
    gpio_put(dat_pin, 0);
    gpio_set_dir(clk_pin, GPIO_IN);

    oyk_u8 parity = 1U;
    for (int i = 0; i < 8; ++i) {
        absolute_time_t dl = make_timeout_time_us(2000);
        while (gpio_get(clk_pin) != 0) {
            if (time_reached(dl)) { gpio_set_dir(dat_pin, GPIO_IN); return 0; }
        }
        oyk_u8 bit = static_cast<oyk_u8>((val >> i) & 1U);
        parity ^= bit;
        gpio_put(dat_pin, bit);
        dl = make_timeout_time_us(2000);
        while (gpio_get(clk_pin) == 0) {
            if (time_reached(dl)) { gpio_set_dir(dat_pin, GPIO_IN); return 0; }
        }
    }
    absolute_time_t dl = make_timeout_time_us(2000);
    while (gpio_get(clk_pin) != 0) {
        if (time_reached(dl)) { gpio_set_dir(dat_pin, GPIO_IN); return 0; }
    }
    gpio_put(dat_pin, parity);
    dl = make_timeout_time_us(2000);
    while (gpio_get(clk_pin) == 0) {
        if (time_reached(dl)) { gpio_set_dir(dat_pin, GPIO_IN); return 0; }
    }
    gpio_set_dir(dat_pin, GPIO_IN);
    return 1;
}

static int hw_probe_ps2() {
    hw_init_ps2_pins(0);
    sleep_us(200);
    int ok = 0;
    if (gpio_get(OYK_PICOTERM_PS2_KB_CLK) && gpio_get(OYK_PICOTERM_PS2_KB_DAT)) {
        if (hw_ps2_send_byte(OYK_PICOTERM_PS2_KB_CLK, OYK_PICOTERM_PS2_KB_DAT, 0xFFU)) ok = 1;
    }
    if (!ok && gpio_get(OYK_PICOTERM_PS2_MSE_CLK) && gpio_get(OYK_PICOTERM_PS2_MSE_DAT)) {
        if (hw_ps2_send_byte(OYK_PICOTERM_PS2_MSE_CLK, OYK_PICOTERM_PS2_MSE_DAT, 0xFFU)) ok = 1;
    }
    hw_init_ps2_pins(0);
    return ok;
}

static void hw_init_adb_pin(int enable) {
    gpio_init(OYK_PICOTERM_ADB_DAT_PIN);
    gpio_set_dir(OYK_PICOTERM_ADB_DAT_PIN, GPIO_IN);
    if (enable) gpio_pull_up(OYK_PICOTERM_ADB_DAT_PIN);
}

static void adb_send_bit(int bit) {
    gpio_set_dir(OYK_PICOTERM_ADB_DAT_PIN, GPIO_OUT);
    gpio_put(OYK_PICOTERM_ADB_DAT_PIN, 0);
    sleep_us(bit ? 35 : 65);
    gpio_set_dir(OYK_PICOTERM_ADB_DAT_PIN, GPIO_IN);
    sleep_us(bit ? 65 : 35);
}

static int adb_talk_r0(oyk_u8 addr, oyk_u8 out_bytes[2]) {
    if (!gpio_get(OYK_PICOTERM_ADB_DAT_PIN)) return 0;
    /* Attention 800us low + 70us sync high */
    gpio_set_dir(OYK_PICOTERM_ADB_DAT_PIN, GPIO_OUT);
    gpio_put(OYK_PICOTERM_ADB_DAT_PIN, 0);
    sleep_us(800);
    gpio_set_dir(OYK_PICOTERM_ADB_DAT_PIN, GPIO_IN);
    sleep_us(70);

    /* Command byte: [addr:4][Talk=1100:2][Reg=00:2] */
    oyk_u8 cmd = static_cast<oyk_u8>(((addr & 0x0FU) << 4) | 0x0CU);
    for (int i = 7; i >= 0; --i) adb_send_bit((cmd >> i) & 1);
    adb_send_bit(0); /* stop bit */

    /* Stop-to-start wait up to 260us */
    absolute_time_t dl = make_timeout_time_us(260);
    while (gpio_get(OYK_PICOTERM_ADB_DAT_PIN) != 0) {
        if (time_reached(dl)) return 0;
    }
    /* Start bit */
    dl = make_timeout_time_us(150);
    while (gpio_get(OYK_PICOTERM_ADB_DAT_PIN) == 0) { if (time_reached(dl)) return 0; }
    dl = make_timeout_time_us(150);
    while (gpio_get(OYK_PICOTERM_ADB_DAT_PIN) != 0) { if (time_reached(dl)) return 0; }

    for (int b = 0; b < 2; ++b) {
        oyk_u8 val = 0U;
        for (int i = 7; i >= 0; --i) {
            dl = make_timeout_time_us(150);
            uint32_t t0 = time_us_32();
            while (gpio_get(OYK_PICOTERM_ADB_DAT_PIN) == 0) { if (time_reached(dl)) return 0; }
            uint32_t low_us = time_us_32() - t0;
            dl = make_timeout_time_us(150);
            uint32_t t1 = time_us_32();
            while (gpio_get(OYK_PICOTERM_ADB_DAT_PIN) != 0) { if (time_reached(dl)) break; }
            uint32_t high_us = time_us_32() - t1;
            if (high_us > low_us) val |= static_cast<oyk_u8>(1U << i);
        }
        out_bytes[b] = val;
    }
    return 1;
}

static int hw_probe_adb() {
    hw_init_adb_pin(1);
    oyk_u8 tmp[2];
    int ok = adb_talk_r0(2U, tmp) || adb_talk_r0(3U, tmp);
    hw_init_adb_pin(0);
    return ok;
}

static void hw_init_sw1_pin() {
    gpio_init(OYK_PICOTERM_SW1_PIN);
    gpio_set_dir(OYK_PICOTERM_SW1_PIN, GPIO_IN);
    gpio_pull_up(OYK_PICOTERM_SW1_PIN);
}

#endif

PicoTermInput::PicoTermInput()
    : vga_(NULL),
      notice_cb_(NULL),
      notice_ctx_(NULL),
      active_mode_(PICOTERM_INPUT_NONE),
      auto_mode_(1),
      usba_standby_(0),
      sw1_step_(0),
      vt_head_(0),
      vt_tail_(0),
      vt_count_(0),
      ps2_break_(0),
      ps2_ext_(0),
      ps2_shift_(0),
      ps2_ctrl_(0),
      ps2_mouse_pos_(0),
      adb_shift_(0),
      adb_ctrl_(0),
      adb_last_poll_ms_(0),
      mouse_x_(320),
      mouse_y_(240),
      mouse_btns_(0),
      sw1_prev_low_(0),
      sw1_last_edge_ms_(0),
      sim_has_ps2_(0),
      sim_has_adb_(0),
      sim_has_usba_(0) {
    memset(vt_q_, 0, sizeof(vt_q_));
    memset(ps2_mouse_buf_, 0, sizeof(ps2_mouse_buf_));
    memset(hid_prev_keys_, 0, sizeof(hid_prev_keys_));
}

void PicoTermInput::init(PicoTermVga* vga, PicoTermInputNoticeFn notice_cb, void* notice_ctx) {
    vga_ = vga;
    notice_cb_ = notice_cb;
    notice_ctx_ = notice_ctx;
    s_input_inst = this;
    active_mode_ = PICOTERM_INPUT_NONE;
    auto_mode_ = 1;
    usba_standby_ = 0;
    sw1_step_ = 0;
#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
    hw_init_sw1_pin();
    hw_init_ps2_pins(0);
    hw_init_adb_pin(0);
#endif
}

void PicoTermInput::emit_notice(const char* text) {
    if (notice_cb_ && text) notice_cb_(text, notice_ctx_);
}

void PicoTermInput::deinit_active_backend() {
#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
    if (active_mode_ == PICOTERM_INPUT_PS2) {
        hw_init_ps2_pins(0);
    } else if (active_mode_ == PICOTERM_INPUT_ADB) {
        hw_init_adb_pin(0);
    }
#endif
    ps2_break_ = 0;
    ps2_ext_ = 0;
    ps2_mouse_pos_ = 0;
    active_mode_ = PICOTERM_INPUT_NONE;
    usba_standby_ = 0;
}

int PicoTermInput::select_mode(PicoTermInputMode mode) {
    if (mode != PICOTERM_INPUT_NONE && active_mode_ == mode) {
        if (vga_) vga_->set_clock_mode(mode == PICOTERM_INPUT_USBA ? 1 : 0);
        return 1;
    }
    deinit_active_backend();
    active_mode_ = mode;
    if (vga_) vga_->set_clock_mode(mode == PICOTERM_INPUT_USBA ? 1 : 0);
#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
    if (mode == PICOTERM_INPUT_PS2) {
        hw_init_ps2_pins(1);
    } else if (mode == PICOTERM_INPUT_ADB) {
        hw_init_adb_pin(1);
    }
#endif
    return 1;
}

PicoTermInputMode PicoTermInput::probe_and_select() {
    auto_mode_ = 1;
    /* Priority order: PS/2 -> ADB -> USB-A -> USB-A hot-plug standby */
#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
    if (hw_probe_ps2()) {
        select_mode(PICOTERM_INPUT_PS2);
        return active_mode_;
    }
    if (hw_probe_adb()) {
        select_mode(PICOTERM_INPUT_ADB);
        return active_mode_;
    }
    select_mode(PICOTERM_INPUT_USBA);
    usba_standby_ = 1;
    return active_mode_;
#else
    if (sim_has_ps2_) {
        select_mode(PICOTERM_INPUT_PS2);
        usba_standby_ = 0;
    } else if (sim_has_adb_) {
        select_mode(PICOTERM_INPUT_ADB);
        usba_standby_ = 0;
    } else if (sim_has_usba_) {
        select_mode(PICOTERM_INPUT_USBA);
        usba_standby_ = 0;
    } else {
        select_mode(PICOTERM_INPUT_USBA);
        usba_standby_ = 1;
    }
    return active_mode_;
#endif
}

void PicoTermInput::cycle_sw1_mode(oyk_u32 now_ms) {
    if (static_cast<oyk_u32>(now_ms - sw1_last_edge_ms_) < 40UL && sw1_last_edge_ms_ != 0UL) {
        return;
    }
    sw1_last_edge_ms_ = now_ms;
    /* Cycle: Auto -> PS/2 -> USB-A -> ADB -> Auto */
    sw1_step_ = (sw1_step_ + 1) % 4;
    if (sw1_step_ == 1) {
        auto_mode_ = 0;
        select_mode(PICOTERM_INPUT_PS2);
        emit_notice("Input: PS/2");
    } else if (sw1_step_ == 2) {
        auto_mode_ = 0;
        select_mode(PICOTERM_INPUT_USBA);
        emit_notice("Input: USB-A");
    } else if (sw1_step_ == 3) {
        auto_mode_ = 0;
        select_mode(PICOTERM_INPUT_ADB);
        emit_notice("Input: ADB");
    } else {
        probe_and_select();
        emit_notice(active_mode_ == PICOTERM_INPUT_PS2
                        ? "Input: Auto (PS/2)"
                        : (active_mode_ == PICOTERM_INPUT_ADB ? "Input: Auto (ADB)" : "Input: Auto (USB-A)"));
    }
}

const char* PicoTermInput::active_mode_label() const {
    if (active_mode_ == PICOTERM_INPUT_PS2) return "PS/2";
    if (active_mode_ == PICOTERM_INPUT_ADB) return "ADB";
    if (active_mode_ == PICOTERM_INPUT_USBA) return usba_standby_ ? "USB*" : "USB";
    return "NONE";
}

void PicoTermInput::enqueue_vt_bytes(const oyk_u8* data, size_t len) {
    for (size_t i = 0; i < len; ++i) {
        if (vt_count_ >= sizeof(vt_q_)) break;
        vt_q_[vt_head_] = data[i];
        vt_head_ = (vt_head_ + 1U) % sizeof(vt_q_);
        vt_count_++;
    }
}

void PicoTermInput::enqueue_vt_str(const char* s) {
    if (!s) return;
    enqueue_vt_bytes(reinterpret_cast<const oyk_u8*>(s), strlen(s));
}

size_t PicoTermInput::read_vt100(oyk_u8* out, size_t cap) {
    if (!out || cap == 0) return 0;
    size_t got = 0;
    while (got < cap && vt_count_ > 0) {
        out[got++] = vt_q_[vt_tail_];
        vt_tail_ = (vt_tail_ + 1U) % sizeof(vt_q_);
        vt_count_--;
    }
    return got;
}

void PicoTermInput::update_mouse_state(int dx, int dy, oyk_u8 buttons) {
    int nx = mouse_x_ + dx;
    int ny = mouse_y_ + dy;
    if (nx < 0) nx = 0;
    if (nx > 639) nx = 639;
    if (ny < 0) ny = 0;
    if (ny > 479) ny = 479;
    mouse_x_ = nx;
    mouse_y_ = ny;
    if (vga_) vga_->set_mouse_pos(mouse_x_, mouse_y_, 1);

    oyk_u8 changed = static_cast<oyk_u8>(buttons ^ mouse_btns_);
    mouse_btns_ = buttons;
    if (changed) {
        int col = (mouse_x_ / 8) + 1;
        int row = ((mouse_y_ >= 2 ? mouse_y_ - 2 : 0) / 19) + 1;
        if (row > 25) row = 25;
        int btn_id = (changed & 1U) ? 0 : ((changed & 2U) ? 2 : 1);
        int down = (buttons & changed) ? 1 : 0;
        char seq[24];
        sprintf(seq, "\033[<%d;%d;%d%c", btn_id, col, row, down ? 'M' : 'm');
        enqueue_vt_str(seq);
    }
}

void PicoTermInput::decode_ps2_byte(oyk_u8 b) {
    if (b == 0xF0U) { ps2_break_ = 1; return; }
    if (b == 0xE0U) { ps2_ext_ = 1; return; }

    if (b == 0x12U || b == 0x59U) {
        ps2_shift_ = ps2_break_ ? 0U : 1U;
        ps2_break_ = 0; ps2_ext_ = 0;
        return;
    }
    if (b == 0x14U) {
        ps2_ctrl_ = ps2_break_ ? 0U : 1U;
        ps2_break_ = 0; ps2_ext_ = 0;
        return;
    }

    int is_break = ps2_break_;
    int is_ext = ps2_ext_;
    ps2_break_ = 0;
    ps2_ext_ = 0;
    if (is_break) return;

    if (is_ext) {
        if (b == 0x75U) enqueue_vt_str("\033[A");
        else if (b == 0x72U) enqueue_vt_str("\033[B");
        else if (b == 0x74U) enqueue_vt_str("\033[C");
        else if (b == 0x6BU) enqueue_vt_str("\033[D");
        else if (b == 0x6CU) enqueue_vt_str("\033[H");
        else if (b == 0x69U) enqueue_vt_str("\033[F");
        else if (b == 0x7DU) enqueue_vt_str("\033[5~");
        else if (b == 0x7AU) enqueue_vt_str("\033[6~");
        else if (b == 0x71U) enqueue_vt_str("\033[3~");
        else if (b == 0x5AU) enqueue_vt_str("\r");
        return;
    }

    if (b == 0x05U) { enqueue_vt_str("\033OP"); return; }
    if (b == 0x06U) { enqueue_vt_str("\033OQ"); return; }
    if (b == 0x04U) { enqueue_vt_str("\033OR"); return; }
    if (b == 0x0CU) { enqueue_vt_str("\033OS"); return; }
    if (b == 0x01U) { enqueue_vt_str("\033[20~"); return; }
    if (b == 0x09U) { enqueue_vt_str("\033[21~"); return; }

    char ch = ps2_set2_to_ascii(b, ps2_shift_);
    if (ch != 0) {
        if (ps2_ctrl_ && ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z'))) {
            oyk_u8 ctrl_b = static_cast<oyk_u8>((ch >= 'a') ? (ch - 'a' + 1) : (ch - 'A' + 1));
            enqueue_vt_bytes(&ctrl_b, 1U);
        } else {
            oyk_u8 ub = static_cast<oyk_u8>(ch);
            enqueue_vt_bytes(&ub, 1U);
        }
    }
}

void PicoTermInput::decode_ps2_mouse_byte(oyk_u8 b) {
    if (ps2_mouse_pos_ == 0 && !(b & 0x08U)) return; /* Always-1 sync bit */
    ps2_mouse_buf_[ps2_mouse_pos_++] = b;
    if (ps2_mouse_pos_ == 3) {
        ps2_mouse_pos_ = 0;
        oyk_u8 st = ps2_mouse_buf_[0];
        int dx = static_cast<int>(ps2_mouse_buf_[1]) - ((st & 0x10U) ? 256 : 0);
        int dy = -(static_cast<int>(ps2_mouse_buf_[2]) - ((st & 0x20U) ? 256 : 0));
        update_mouse_state(dx, dy, static_cast<oyk_u8>(st & 0x07U));
    }
}

void PicoTermInput::decode_adb_kbd_byte(oyk_u8 raw) {
    if (raw == 0xFFU) return;
    int released = (raw & 0x80U) ? 1 : 0;
    oyk_u8 code = static_cast<oyk_u8>(raw & 0x7FU);
    if (code == 0x38U || code == 0x7BU) { adb_shift_ = released ? 0U : 1U; return; }
    if (code == 0x36U || code == 0x7DU) { adb_ctrl_ = released ? 0U : 1U; return; }
    if (released) return;

    if (code == 0x7EU) { enqueue_vt_str("\033[A"); return; }
    if (code == 0x7DU) { enqueue_vt_str("\033[B"); return; }
    if (code == 0x7CU) { enqueue_vt_str("\033[C"); return; }
    if (code == 0x7BU) { enqueue_vt_str("\033[D"); return; }
    if (code == 0x65U) { enqueue_vt_str("\033[20~"); return; }
    if (code == 0x6DU) { enqueue_vt_str("\033[21~"); return; }

    char ch = adb_key_to_ascii(code, adb_shift_);
    if (ch != 0) {
        if (adb_ctrl_ && ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z'))) {
            oyk_u8 ctrl_b = static_cast<oyk_u8>((ch >= 'a') ? (ch - 'a' + 1) : (ch - 'A' + 1));
            enqueue_vt_bytes(&ctrl_b, 1U);
        } else {
            oyk_u8 ub = static_cast<oyk_u8>(ch);
            enqueue_vt_bytes(&ub, 1U);
        }
    }
}

void PicoTermInput::emit_hid_usage(oyk_u8 usage, oyk_u8 mods) {
    int shift = (mods & 0x22U) ? 1 : 0;
    int ctrl  = (mods & 0x11U) ? 1 : 0;
    if (usage == 0x52U) { enqueue_vt_str("\033[A"); return; }
    if (usage == 0x51U) { enqueue_vt_str("\033[B"); return; }
    if (usage == 0x4FU) { enqueue_vt_str("\033[C"); return; }
    if (usage == 0x50U) { enqueue_vt_str("\033[D"); return; }
    if (usage == 0x4AU) { enqueue_vt_str("\033[H"); return; }
    if (usage == 0x4DU) { enqueue_vt_str("\033[F"); return; }
    if (usage == 0x4BU) { enqueue_vt_str("\033[5~"); return; }
    if (usage == 0x4EU) { enqueue_vt_str("\033[6~"); return; }
    if (usage == 0x4CU) { enqueue_vt_str("\033[3~"); return; }
    if (usage == 0x42U) { enqueue_vt_str("\033[20~"); return; }
    if (usage == 0x43U) { enqueue_vt_str("\033[21~"); return; }

    char ch = hid_usage_to_ascii(usage, shift);
    if (ch != 0) {
        if (ctrl && ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z'))) {
            oyk_u8 cb = static_cast<oyk_u8>((ch >= 'a') ? (ch - 'a' + 1) : (ch - 'A' + 1));
            enqueue_vt_bytes(&cb, 1U);
        } else {
            oyk_u8 ub = static_cast<oyk_u8>(ch);
            enqueue_vt_bytes(&ub, 1U);
        }
    }
}

void PicoTermInput::on_usb_hid_kbd_report(const oyk_u8 report[8]) {
    if (active_mode_ != PICOTERM_INPUT_USBA || !report) return;
    usba_standby_ = 0;
    oyk_u8 mods = report[0];
    for (int i = 2; i < 8; ++i) {
        oyk_u8 u = report[i];
        if (u == 0U) continue;
        int already = 0;
        for (int p = 0; p < 6; ++p) {
            if (hid_prev_keys_[p] == u) { already = 1; break; }
        }
        if (!already) emit_hid_usage(u, mods);
    }
    memcpy(hid_prev_keys_, report + 2, 6U);
}

void PicoTermInput::on_usb_hid_mouse_report(oyk_u8 buttons, int dx, int dy) {
    if (active_mode_ != PICOTERM_INPUT_USBA) return;
    usba_standby_ = 0;
    update_mouse_state(dx, dy, static_cast<oyk_u8>(buttons & 0x07U));
}

void PicoTermInput::poll(oyk_u32 now_ms) {
#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
    int sw1_low = (gpio_get(OYK_PICOTERM_SW1_PIN) == 0) ? 1 : 0;
    if (sw1_low && !sw1_prev_low_) {
        cycle_sw1_mode(now_ms);
    }
    sw1_prev_low_ = sw1_low;

    if (active_mode_ == PICOTERM_INPUT_PS2) {
        while (s_ps2_kb_tail != s_ps2_kb_head) {
            oyk_u8 b = s_ps2_kb_ring[s_ps2_kb_tail];
            s_ps2_kb_tail = static_cast<oyk_u8>((s_ps2_kb_tail + 1U) & 31U);
            decode_ps2_byte(b);
        }
        while (s_ps2_mse_tail != s_ps2_mse_head) {
            oyk_u8 b = s_ps2_mse_ring[s_ps2_mse_tail];
            s_ps2_mse_tail = static_cast<oyk_u8>((s_ps2_mse_tail + 1U) & 31U);
            decode_ps2_mouse_byte(b);
        }
    } else if (active_mode_ == PICOTERM_INPUT_ADB) {
        if (static_cast<oyk_u32>(now_ms - adb_last_poll_ms_) >= 12UL) {
            adb_last_poll_ms_ = now_ms;
            oyk_u8 d[2];
            if (adb_talk_r0(2U, d)) {
                decode_adb_kbd_byte(d[0]);
                decode_adb_kbd_byte(d[1]);
            }
            if (adb_talk_r0(3U, d)) {
                int dy = static_cast<int>(d[0] & 0x3FU) - ((d[0] & 0x40U) ? 64 : 0);
                int dx = static_cast<int>(d[1] & 0x3FU) - ((d[1] & 0x40U) ? 64 : 0);
                oyk_u8 btn = (!(d[0] & 0x80U)) ? 1U : 0U;
                if (dx != 0 || dy != 0 || btn != mouse_btns_) {
                    update_mouse_state(dx, dy, btn);
                }
            }
        }
    }
#else
    (void)now_ms;
#endif
}

void PicoTermInput::sim_set_probe_presence(int has_ps2, int has_adb, int has_usba) {
    sim_has_ps2_ = has_ps2 ? 1 : 0;
    sim_has_adb_ = has_adb ? 1 : 0;
    sim_has_usba_ = has_usba ? 1 : 0;
}

void PicoTermInput::sim_inject_ps2_scancode(oyk_u8 byte) {
    if (active_mode_ == PICOTERM_INPUT_PS2) decode_ps2_byte(byte);
}

void PicoTermInput::sim_inject_ps2_mouse(const oyk_u8 pkt[3]) {
    if (active_mode_ == PICOTERM_INPUT_PS2 && pkt) {
        decode_ps2_mouse_byte(pkt[0]);
        decode_ps2_mouse_byte(pkt[1]);
        decode_ps2_mouse_byte(pkt[2]);
    }
}

void PicoTermInput::sim_inject_adb_kbd(oyk_u8 b0, oyk_u8 b1) {
    if (active_mode_ == PICOTERM_INPUT_ADB) {
        decode_adb_kbd_byte(b0);
        decode_adb_kbd_byte(b1);
    }
}

void PicoTermInput::sim_inject_adb_mouse(oyk_u8 b0, oyk_u8 b1) {
    if (active_mode_ == PICOTERM_INPUT_ADB) {
        int dy = static_cast<int>(b0 & 0x3FU) - ((b0 & 0x40U) ? 64 : 0);
        int dx = static_cast<int>(b1 & 0x3FU) - ((b1 & 0x40U) ? 64 : 0);
        oyk_u8 btn = (!(b0 & 0x80U)) ? 1U : 0U;
        update_mouse_state(dx, dy, btn);
    }
}

void PicoTermInput::sim_press_sw1(oyk_u32 now_ms) {
    cycle_sw1_mode(now_ms);
}
