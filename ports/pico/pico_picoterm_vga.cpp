/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

#include "pico_picoterm_vga.hpp"
#include "pico_picoterm_font_8x19.hpp"
#include "board_pico.hpp"

#include <stdio.h>
#include <string.h>

static PicoTermVga* s_active_vga = NULL;

/* 12x12 crisp 1-bit arrow cursor mask & white fill (MSB-left bit 11..0) */
static const oyk_u16 k_cursor_mask[12] = {
    0x800U, 0xC00U, 0xE00U, 0xF00U,
    0xF80U, 0xFC0U, 0xFE0U, 0xFF0U,
    0xFC0U, 0xEC0U, 0x860U, 0x060U
};
static const oyk_u16 k_cursor_fill[12] = {
    0x000U, 0x400U, 0x600U, 0x700U,
    0x780U, 0x7C0U, 0x7E0U, 0x700U,
    0x680U, 0x4C0U, 0x060U, 0x000U
};

static void compute_clocks(int usb_a_mode, const PicoBoardProfile* prof,
                           oyk_u32* sys_hz, oyk_u32* pix_hz) {
    if (!usb_a_mode) {
        *sys_hz = 125000000UL;
        *pix_hz = 25000000UL;
    } else if (prof && prof->mcu != PICO_MCU_RP2040) {
        *sys_hz = 240000000UL;
        *pix_hz = 24996000UL;
    } else {
        *sys_hz = 120000000UL;
        *pix_hz = 24996000UL;
    }
}

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE

#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "hardware/pio.h"
#include "hardware/pwm.h"
#include "pico_picoterm_vga.pio.h"

static int s_vga_hw_inited = 0;
static PIO s_vga_pio = pio0;
static uint s_vga_sm = 0U;
static uint s_vga_offset = 0U;
static uint s_hs_slice = 0U;
static int s_dma_ch = -1;
static oyk_u8 s_dma_lines[2][80];
static oyk_u8 s_blank_line[80];
static volatile int s_vga_line = 0;

static void configure_pwm_hsync(oyk_u32 sys_hz) {
    /* 31.447 kHz HSync (795 px/line), LOW for 96 px pulse */
    oyk_u32 wrap = (sys_hz == 125000000UL) ? 3974UL
                 : ((sys_hz == 240000000UL) ? 7631UL : 3815UL);
    oyk_u32 sync_lvl = (sys_hz == 125000000UL) ? 480UL
                     : ((sys_hz == 240000000UL) ? 922UL : 461UL);
    pwm_config cfg = pwm_get_default_config();
    pwm_config_set_clkdiv(&cfg, 1.0f);
    pwm_config_set_wrap(&cfg, static_cast<uint16_t>(wrap));
    pwm_config_set_output_polarity(&cfg, false, true);
    pwm_init(s_hs_slice, &cfg, false);
    pwm_set_chan_level(s_hs_slice, pwm_gpio_to_channel(OYK_PICOTERM_VGA_HS_PIN),
                       static_cast<uint16_t>(sync_lvl));
}

static void __isr vga_hsync_line_isr() {
    pwm_clear_irq(s_hs_slice);
    int line = s_vga_line;
    int next = line + 1;
    if (next >= 525) next = 0;
    s_vga_line = next;

    /* VSync negative pulse on lines 490..491 (480 active + 10 front porch) */
    gpio_put(OYK_PICOTERM_VGA_VS_PIN, (next >= 490 && next <= 491) ? 0 : 1);

    if (s_dma_ch >= 0) {
        if (next < 480 && s_active_vga) {
            oyk_u8* buf = s_dma_lines[next & 1];
            s_active_vga->render_scanline(next, buf);
            dma_channel_set_read_addr(s_dma_ch, buf, true);
        } else {
            dma_channel_set_read_addr(s_dma_ch, s_blank_line, true);
        }
    }
}

static void vga_hw_setup(oyk_u32 sys_hz) {
    if (!s_vga_hw_inited) {
        s_vga_hw_inited = 1;
        memset(s_blank_line, 0, sizeof(s_blank_line));
        memset(s_dma_lines, 0, sizeof(s_dma_lines));

        gpio_init(OYK_PICOTERM_VGA_VS_PIN);
        gpio_set_dir(OYK_PICOTERM_VGA_VS_PIN, GPIO_OUT);
        gpio_put(OYK_PICOTERM_VGA_VS_PIN, 1);

        gpio_set_function(OYK_PICOTERM_VGA_HS_PIN, GPIO_FUNC_PWM);
        s_hs_slice = pwm_gpio_to_slice_num(OYK_PICOTERM_VGA_HS_PIN);
        configure_pwm_hsync(sys_hz);

        s_vga_sm = pio_claim_unused_sm(s_vga_pio, true);
        s_vga_offset = pio_add_program(s_vga_pio, &picoterm_vga_program);
        pio_gpio_init(s_vga_pio, OYK_PICOTERM_VGA_VIDEO_PIN);
        pio_sm_set_consecutive_pindirs(s_vga_pio, s_vga_sm, OYK_PICOTERM_VGA_VIDEO_PIN, 1, true);

        pio_sm_config c = picoterm_vga_program_get_default_config(s_vga_offset);
        sm_config_set_out_pins(&c, OYK_PICOTERM_VGA_VIDEO_PIN, 1);
        sm_config_set_set_pins(&c, OYK_PICOTERM_VGA_VIDEO_PIN, 1);
        sm_config_set_out_shift(&c, false, true, 32);
        sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
        float div = static_cast<float>(sys_hz) / 50000000.0f;
        sm_config_set_clkdiv(&c, div);
        pio_sm_init(s_vga_pio, s_vga_sm, s_vga_offset, &c);

        s_dma_ch = dma_claim_unused_channel(true);
        dma_channel_config dc = dma_channel_get_default_config(s_dma_ch);
        channel_config_set_transfer_data_size(&dc, DMA_SIZE_32);
        channel_config_set_read_increment(&dc, true);
        channel_config_set_write_increment(&dc, false);
        channel_config_set_bswap(&dc, true);
        channel_config_set_dreq(&dc, pio_get_dreq(s_vga_pio, s_vga_sm, true));
        dma_channel_configure(s_dma_ch, &dc, &s_vga_pio->txf[s_vga_sm], s_blank_line, 20, false);

        pwm_clear_irq(s_hs_slice);
        pwm_set_irq_enabled(s_hs_slice, true);
        irq_set_exclusive_handler(PWM_IRQ_WRAP, vga_hsync_line_isr);
        irq_set_enabled(PWM_IRQ_WRAP, true);

        pio_sm_set_enabled(s_vga_pio, s_vga_sm, true);
        pwm_set_enabled(s_hs_slice, true);
    } else {
        pwm_set_enabled(s_hs_slice, false);
        configure_pwm_hsync(sys_hz);
        float div = static_cast<float>(sys_hz) / 50000000.0f;
        pio_sm_set_clkdiv(s_vga_pio, s_vga_sm, div);
        pwm_set_enabled(s_hs_slice, true);
    }
}

#endif

PicoTermVga::PicoTermVga()
    : vt_(NULL),
      usb_a_mode_(0),
      sys_clk_hz_(125000000UL),
      pixel_clk_hz_(25000000UL),
      mouse_x_(320),
      mouse_y_(240),
      mouse_vis_(0) {}

void PicoTermVga::init(const OykVt100* vt) {
    vt_ = vt;
    s_active_vga = this;
    set_clock_mode(0);
}

void PicoTermVga::set_clock_mode(int usb_a_mode) {
    usb_a_mode_ = usb_a_mode ? 1 : 0;
    const PicoBoardProfile* prof = pico_current_board_profile();
    oyk_u32 new_sys = 0UL;
    oyk_u32 new_pix = 0UL;
    compute_clocks(usb_a_mode_, prof, &new_sys, &new_pix);
    sys_clk_hz_ = new_sys;
    pixel_clk_hz_ = new_pix;
#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
    set_sys_clock_khz(static_cast<uint32_t>(new_sys / 1000UL), true);
    vga_hw_setup(new_sys);
    pico_uart_resync_baud();
#endif
}

void PicoTermVga::set_mouse_pos(int px, int py, int visible) {
    if (px < 0) px = 0;
    if (px > 639) px = 639;
    if (py < 0) py = 0;
    if (py > 479) py = 479;
    mouse_x_ = px;
    mouse_y_ = py;
    mouse_vis_ = visible ? 1 : 0;
}

void PicoTermVga::get_mouse_pos(int* out_px, int* out_py, int* out_visible) const {
    if (out_px) *out_px = mouse_x_;
    if (out_py) *out_py = mouse_y_;
    if (out_visible) *out_visible = mouse_vis_;
}

void PicoTermVga::render_scanline(int line_y, oyk_u8 out_row[80]) const {
    /* Vertical centering: 2 top black lines + 475 active lines (25 * 19) + 3 bottom black */
    if (!vt_ || line_y < 2 || line_y >= 477) {
        memset(out_row, 0, 80U);
        return;
    }
    const int text_y = line_y - 2;
    const int row = text_y / 19;
    const int sub = text_y % 19;
    const int cur_on = (!vt_->hide_cursor && vt_->cursor_y == row);

    for (int col = 0; col < 80; ++col) {
        const OykVtCell* cell = oyk_vt100_cell_at(vt_, static_cast<int16_t>(row), static_cast<int16_t>(col));
        oyk_u8 bits = 0U;
        if (cell) {
            if (!(cell->attr & OYK_VT_ATTR_INVISIBLE)) {
                bits = pico_picoterm_font_8x19_row(cell->glyph, sub);
            }
            if ((cell->attr & OYK_VT_ATTR_UNDERLINE) && sub == 16) {
                bits = 0xFFU;
            }
            int inv = (cell->attr & OYK_VT_ATTR_INVERSE) ? 1 : 0;
            if (cur_on && vt_->cursor_x == col && sub >= 14 && sub <= 16) {
                inv = !inv;
            }
            if (inv) bits = static_cast<oyk_u8>(~bits);
        }
        out_row[col] = bits;
    }

    if (mouse_vis_ && line_y >= mouse_y_ && line_y < mouse_y_ + 12) {
        int mr = line_y - mouse_y_;
        oyk_u16 mask = k_cursor_mask[mr];
        oyk_u16 fill = k_cursor_fill[mr];
        for (int dx = 0; dx < 12; ++dx) {
            int px = mouse_x_ + dx;
            if (px >= 640) break;
            oyk_u16 bit_sel = static_cast<oyk_u16>(0x800U >> dx);
            if (mask & bit_sel) {
                int byte_idx = px >> 3;
                oyk_u8 pbit = static_cast<oyk_u8>(0x80U >> (px & 7));
                if (fill & bit_sel) out_row[byte_idx] |= pbit;
                else out_row[byte_idx] &= static_cast<oyk_u8>(~pbit);
            }
        }
    }
}

void PicoTermVga::render_frame_mono(oyk_u8* out_640x480_pixels) const {
    if (!out_640x480_pixels) return;
    oyk_u8 packed[80];
    for (int y = 0; y < 480; ++y) {
        render_scanline(y, packed);
        oyk_u8* dst = out_640x480_pixels + static_cast<size_t>(y) * 640U;
        for (int bx = 0; bx < 80; ++bx) {
            oyk_u8 v = packed[bx];
            dst[bx * 8 + 0] = (v & 0x80U) ? 1U : 0U;
            dst[bx * 8 + 1] = (v & 0x40U) ? 1U : 0U;
            dst[bx * 8 + 2] = (v & 0x20U) ? 1U : 0U;
            dst[bx * 8 + 3] = (v & 0x10U) ? 1U : 0U;
            dst[bx * 8 + 4] = (v & 0x08U) ? 1U : 0U;
            dst[bx * 8 + 5] = (v & 0x04U) ? 1U : 0U;
            dst[bx * 8 + 6] = (v & 0x02U) ? 1U : 0U;
            dst[bx * 8 + 7] = (v & 0x01U) ? 1U : 0U;
        }
    }
}

int PicoTermVga::save_bmp(const char* path) const {
    if (!path || !path[0]) return 0;
    FILE* f = fopen(path, "wb");
    if (!f) return 0;

    /* 1-bit top-down 640x480 monochrome BMP (80 bytes/row * 480 = 38,400 bytes) */
    const oyk_u32 pixel_bytes = 80UL * 480UL;
    const oyk_u32 data_off = 14UL + 40UL + 8UL; /* header + dib + 2 palette entries */
    const oyk_u32 file_sz = data_off + pixel_bytes;

    oyk_u8 hdr[62];
    memset(hdr, 0, sizeof(hdr));
    hdr[0] = 'B'; hdr[1] = 'M';
    hdr[2] = static_cast<oyk_u8>(file_sz & 0xFFUL);
    hdr[3] = static_cast<oyk_u8>((file_sz >> 8) & 0xFFUL);
    hdr[4] = static_cast<oyk_u8>((file_sz >> 16) & 0xFFUL);
    hdr[5] = static_cast<oyk_u8>((file_sz >> 24) & 0xFFUL);
    hdr[10] = static_cast<oyk_u8>(data_off);

    hdr[14] = 40U;
    hdr[18] = static_cast<oyk_u8>(640U & 0xFFU);
    hdr[19] = static_cast<oyk_u8>((640U >> 8) & 0xFFU);
    /* Bottom-up height = +480 */
    hdr[22] = static_cast<oyk_u8>(480U & 0xFFU);
    hdr[23] = static_cast<oyk_u8>((480U >> 8) & 0xFFU);
    hdr[26] = 1U;  /* planes */
    hdr[28] = 1U;  /* 1 bpp */
    hdr[34] = static_cast<oyk_u8>(pixel_bytes & 0xFFUL);
    hdr[35] = static_cast<oyk_u8>((pixel_bytes >> 8) & 0xFFUL);
    hdr[36] = static_cast<oyk_u8>((pixel_bytes >> 16) & 0xFFUL);
    hdr[46] = 2U;  /* 2 palette colors */
    /* Palette[0] = Black (0,0,0), Palette[1] = Crisp Monochrome White (0xFF, 0xFF, 0xFF) */
    hdr[58] = 0xFFU; hdr[59] = 0xFFU; hdr[60] = 0xFFU; hdr[61] = 0U;

    fwrite(hdr, 1U, sizeof(hdr), f);
    oyk_u8 packed[80];
    for (int y = 479; y >= 0; --y) {
        render_scanline(y, packed);
        fwrite(packed, 1U, sizeof(packed), f);
    }
    fclose(f);
    return 1;
}
