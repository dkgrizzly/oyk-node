/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

#ifndef OYK_PICO_PICOTERM_VGA_HPP
#define OYK_PICO_PICOTERM_VGA_HPP

#include "oyk_pico_config.h"
#include "oyk_portable.hpp"
#include "oyk_vt100.h"

/*
 * picoTerm (pT) Monochrome 640x480@60Hz VGA Scanline Engine:
 *   - VIDEO : GP18 (PIO0 pixel shifter + DMA ping-pong 80-byte scanlines)
 *   - VSync : GP19 (line-locked 60Hz negative pulse)
 *   - HSync : GP21 (Hardware PWM 31.45kHz negative pulse)
 *   - Grid  : 80 columns x 25 rows using crisp 8x19 monochrome bitmap font
 *             (640x475 active lines centered vertically: 2 top + 3 bottom black).
 */

class PicoTermVga {
public:
    PicoTermVga();

    void init(const OykVt100* vt);
    void set_clock_mode(int usb_a_mode);
    int  usb_a_clock_mode() const { return usb_a_mode_; }
    oyk_u32 sys_clk_hz() const { return sys_clk_hz_; }
    oyk_u32 pixel_clk_hz() const { return pixel_clk_hz_; }

    void set_mouse_pos(int px, int py, int visible);
    void get_mouse_pos(int* out_px, int* out_py, int* out_visible) const;

    void render_scanline(int line_y, oyk_u8 out_row[80]) const;
    void render_frame_mono(oyk_u8* out_640x480_pixels) const;
    int  save_bmp(const char* path) const;

    const OykVt100* vt() const { return vt_; }

private:
    const OykVt100* vt_;
    int usb_a_mode_;
    oyk_u32 sys_clk_hz_;
    oyk_u32 pixel_clk_hz_;
    int mouse_x_;
    int mouse_y_;
    int mouse_vis_;
};

#endif /* OYK_PICO_PICOTERM_VGA_HPP */
