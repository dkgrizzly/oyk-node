/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

#ifndef OYK_PICO_PICOTERM_FONT_8X19_HPP
#define OYK_PICO_PICOTERM_FONT_8X19_HPP

#include "oyk_portable.hpp"

/*
 * 8x19 Monochrome VGA Bitmap Font for picoTerm (80x25 = 640x475 active lines
 * centered inside 640x480@60Hz). Supports printable ASCII (0x20..0x7E),
 * Latin-1 degree/middle-dot/diamond fallbacks, and procedural DEC Special
 * Graphics / Unicode box-drawing & block elements (U+2500..U+259F).
 */

oyk_u8 pico_picoterm_font_8x19_row(oyk_u16 glyph, int sub_row);

#endif /* OYK_PICO_PICOTERM_FONT_8X19_HPP */
