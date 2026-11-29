/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */
#ifndef OYK_TI99_VDP_H
#define OYK_TI99_VDP_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TI99_VDP_ROWS_MAX       30
#define TI99_VDP_COLS_80        80
#define TI99_VDP_COLS_40        40

/* F18A / VDP Pattern Generator Table custom glyphs (0x80..0x8D) */
#define TI99_GLYPH_TL           ((char)0x80)
#define TI99_GLYPH_H            ((char)0x81)
#define TI99_GLYPH_TR           ((char)0x82)
#define TI99_GLYPH_V            ((char)0x83)
#define TI99_GLYPH_BL           ((char)0x84)
#define TI99_GLYPH_BR           ((char)0x85)
#define TI99_GLYPH_LT           ((char)0x86)
#define TI99_GLYPH_RT           ((char)0x87)
#define TI99_GLYPH_TT           ((char)0x88)
#define TI99_GLYPH_BT           ((char)0x89)
#define TI99_GLYPH_SB_U         ((char)0x8A)
#define TI99_GLYPH_SB_D         ((char)0x8B)
#define TI99_GLYPH_SB_TH        ((char)0x8C)
#define TI99_GLYPH_SB_TR        ((char)0x8D)

typedef struct Ti99VdpState {
    uint8_t is_f18a;
    uint8_t cols;
    uint8_t rows;
    uint8_t fg_color;
    uint8_t bg_color;
    uint8_t screen[TI99_VDP_ROWS_MAX][TI99_VDP_COLS_80];
    uint8_t attr[TI99_VDP_ROWS_MAX][TI99_VDP_COLS_80];
} Ti99VdpState;

int ti99_vdp_init(Ti99VdpState *vdp, int prefer_f18a);
void ti99_vdp_clear(Ti99VdpState *vdp, uint8_t attr);
void ti99_vdp_putc(Ti99VdpState *vdp, int row, int col, char ch, uint8_t attr);
void ti99_vdp_puts(Ti99VdpState *vdp, int row, int col, const char *s, uint8_t attr);
void ti99_vdp_fill(Ti99VdpState *vdp, int r, int c, int h, int w, char ch, uint8_t attr);
const uint8_t *ti99_vdp_custom_glyph_8x8(uint8_t ch);
int ti99_vdp_find_text(const Ti99VdpState *vdp, const char *needle);

#ifdef __cplusplus
}
#endif

#endif /* OYK_TI99_VDP_H */
