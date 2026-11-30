/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

#include "mac_ui.hpp"
#include "mac_capture.hpp"
#include "oyk_logo_data.hpp"
#include "oyk_meta.h"
#include "oyk_rig.hpp"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <MacTypes.h>
#include <Quickdraw.h>
#include <Fonts.h>
#include <Windows.h>
#include <Menus.h>
#include <Dialogs.h>
#include <Events.h>
#include <ToolUtils.h>
#include <Devices.h>
#include <Files.h>
#include <StandardFile.h>
#include <Memory.h>
#include <OSUtils.h>
#include <Gestalt.h>
#include <LowMem.h>
#if defined(__has_include)
#  if __has_include(<Appearance.h>)
#    include <Appearance.h>
#    define OYK_HAVE_APPEARANCE_H 1
#  endif
#endif

#ifndef gdDevType
#  define gdDevType 0
#endif

static void mu_copy(char* dst, size_t cap, const char* src) {
    if (!dst || cap == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1U;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static void mu_c2p(const char* src, Str255 dst) {
    if (!src) { dst[0] = 0; return; }
    size_t n = strlen(src);
    if (n > 255U) n = 255U;
    dst[0] = static_cast<unsigned char>(n);
    if (n > 0U) memcpy(dst + 1, src, n);
}

static void mu_p2c(ConstStr255Param src, char* dst, size_t cap) {
    if (!dst || cap == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t n = static_cast<size_t>(src[0]);
    if (n >= cap) n = cap - 1U;
    if (n > 0U) memcpy(dst, src + 1, n);
    dst[n] = '\0';
}

enum McHitAction {
    MC_HIT_NONE = 0,
    MC_HIT_ACTION,
    MC_HIT_SET_SCREEN,
    MC_HIT_CLOSE_MODAL,
    MC_HIT_TAB,
    MC_HIT_WIZ_DRIVER,
    MC_HIT_WIZ_NEXT,
    MC_HIT_WIZ_BACK,
    MC_HIT_TOGGLE_INCOMING,
    MC_HIT_CHECKBOX,
    MC_HIT_FIELD,
    MC_HIT_DROPDOWN,
    MC_HIT_SAVE_SETTINGS,
    MC_HIT_SAVE_EDIT_IFACE,
    MC_HIT_SAVE_EDIT_PEER,
    MC_HIT_DEL_IFACE,
    MC_HIT_ADD_PEER,
    MC_HIT_EDIT_PEER,
    MC_HIT_DEL_PEER,
    MC_HIT_SEL_IFACE,
    MC_HIT_SEL_PEER,
    MC_HIT_SEL_BAN,
    MC_HIT_UNBAN,
    MC_HIT_KICK_BAN_COMMIT,
    MC_HIT_TERM_SEND,
    MC_HIT_FILE_UPLOAD,
    MC_HIT_THEME_NEXT,
    MC_HIT_THEME_PREV,
    MC_HIT_THEME_APPLY,
    MC_HIT_THEME_CANCEL,
    MC_HIT_QUIT_NOW
};

enum McCheckboxId {
    MC_CB_NODE_INCOMING = 1,
    MC_CB_NODE_BBS_CHAT,
    MC_CB_BBS_ENABLED,
    MC_CB_BBS_FILES,
    MC_CB_CHAT_ENABLED,
    MC_CB_RIG_ENABLED,
    MC_CB_PRN_ENABLED,
    MC_CB_PRN_CONDENSED,
    MC_CB_WIZ_INBOUND,
    MC_CB_WIZ_OUTBOUND,
    MC_CB_WIZ_SAME,
    MC_CB_EIF_INBOUND,
    MC_CB_EIF_OUTBOUND,
    MC_CB_EIF_SAME,
    MC_CB_PEER_INBOUND,
    MC_CB_PEER_OUTBOUND,
    MC_CB_PEER_AUTO,
    MC_CB_BAN_HARD
};

enum McDropdownId {
    MC_DD_NODE_LEARNED = 1,
    MC_DD_WIZ_LEARNED,
    MC_DD_WIZ_FLOW,
    MC_DD_EIF_LEARNED,
    MC_DD_EIF_FLOW,
    MC_DD_RIG_PROTO,
    MC_DD_PRN_PROTO,
    MC_DD_PEER_IFACE
};

struct McHitZone {
    Rect rect;
    int kind;
    int arg;
};

struct McFieldZone {
    Rect rect;
    int field_id;
    char* buf;
    size_t cap;
    int numeric_only;
};

static const int MC_MAX_TOOL_WINS = 10;

struct McWinSlot {
    WindowPtr win;
    int screen_id;
    int canonical_id;
    int is_blocking;
    McHitZone hits[32];
    int hit_count;
    McFieldZone fields[12];
    int field_count;
    int focused_field;
    ControlHandle ctrls[16];
    int ctrl_kind[16];
    int ctrl_arg[16];
    int ctrl_count;
    Rect def_btn_rect;
    int has_def_btn;
    int controls_valid;
};

struct OykMacUiState {
    OykPortableNode* node;
    OykMacNetState* net;
    WindowPtr main_win;
    WindowPtr modal_win;
    int scr_w;
    int scr_h;
    int has_color;
    int is_1bit;
    int running;
    int active_screen; /* OykGuiScreenId */
    int settings_tab;  /* 0..7 (0..6 when is_1bit) */
    int sel_iface;
    int sel_peer;
    int peer_edit_idx; /* -1 = Add Peer, >= 0 = Edit Peer */
    int sel_conn;
    int sel_ban;
    int sel_theme_role;
    int show_term_help;
    int ctrl_a_pending;

    OykConfig draft_cfg;
    OykIfaceConfig edit_iface_draft;
    OykPeerConfig edit_peer_draft;
    OykGuiAddIfaceWizard wiz;
    OykGuiThemeCtrl theme_ctrl;
    OykThemeConfig active_theme;
    OykTermEolParser term_eol;
    char term_lines[28][128];
    int term_line_count;
    char term_input[96];
    char status_msg[96];

    /* Editable string representations bound to fields */
    char ed_callsign[16];
    char ed_alias[16];
    char ed_term_ssid[8];
    char ed_bbs_call[16];
    char ed_bbs_ssid[8];
    char ed_chat_call[16];
    char ed_chat_ssid[8];
    char ed_rig_port[8];
    char ed_rig_poll[8];
    char ed_prn_baud[12];
    char ed_wiz_port[12];
    char ed_wiz_baud[12];
    char ed_eif_port[12];
    char ed_peer_port[12];
    char ed_kb_call[16];
    char ed_kb_reason[48];
    char ed_kb_dur[24];
    int  kb_hard_ban;
    char feedback[96];

    McHitZone main_hits[8];
    int main_hit_count;
    McWinSlot tool_wins[MC_MAX_TOOL_WINS];
    int tool_win_count;
    McWinSlot* cur_slot;
    int building_controls;
    int in_test_mode;
    char fmt_buf[256];
    int console_draw_count;
    int modal_draw_count;
    oyk_u32 last_console_bg;
    oyk_u32 last_modal_bg;
};

static int g_mc_layout_only = 0;

static oyk_u32 mc_u32_from_rgb(const RGBColor& c) {
    oyk_u32 r = static_cast<oyk_u32>((c.red >> 8) & 0xFFU);
    oyk_u32 g = static_cast<oyk_u32>((c.green >> 8) & 0xFFU);
    oyk_u32 b = static_cast<oyk_u32>((c.blue >> 8) & 0xFFU);
    return (r << 16) | (g << 8) | b;
}

static oyk_u32 mc_luma(oyk_u32 rgb) {
    oyk_u32 r = (rgb >> 16) & 0xFFUL;
    oyk_u32 g = (rgb >> 8) & 0xFFUL;
    oyk_u32 b = rgb & 0xFFUL;
    return (r * 299UL + g * 587UL + b * 114UL) / 1000UL;
}

void oyk_mac_query_os_native_theme(void* win_ptr, int has_color_qd, OykThemeConfig* out_pal) {
    if (!out_pal) return;
    memset(out_pal, 0, sizeof(*out_pal));
    mu_copy(out_pal->name, sizeof(out_pal->name), "native");
    out_pal->is_dark_base = 0;

    if (!has_color_qd) {
        out_pal->colors[OYK_TR_BG]           = 0xFFFFFFUL;
        out_pal->colors[OYK_TR_FG]           = 0x000000UL;
        out_pal->colors[OYK_TR_PANEL_BG]     = 0xFFFFFFUL;
        out_pal->colors[OYK_TR_PANEL_FG]     = 0x000000UL;
        out_pal->colors[OYK_TR_HEADER_BG]    = 0x000000UL;
        out_pal->colors[OYK_TR_HEADER_FG]    = 0xFFFFFFUL;
        out_pal->colors[OYK_TR_STATUS_BG]    = 0xFFFFFFUL;
        out_pal->colors[OYK_TR_STATUS_FG]    = 0x000000UL;
        out_pal->colors[OYK_TR_BORDER]       = 0x000000UL;
        out_pal->colors[OYK_TR_ACCENT]       = 0x000000UL;
        out_pal->colors[OYK_TR_SELECTION_BG] = 0x000000UL;
        out_pal->colors[OYK_TR_SELECTION_FG] = 0xFFFFFFUL;
        out_pal->colors[OYK_TR_BUTTON_BG]    = 0xFFFFFFUL;
        out_pal->colors[OYK_TR_BUTTON_FG]    = 0x000000UL;
        out_pal->colors[OYK_TR_INPUT_BG]     = 0xFFFFFFUL;
        out_pal->colors[OYK_TR_INPUT_FG]     = 0x000000UL;
        out_pal->colors[OYK_TR_OK]           = 0x000000UL;
        out_pal->colors[OYK_TR_WARN]         = 0x000000UL;
        out_pal->colors[OYK_TR_ERROR]        = 0x000000UL;
        return;
    }

    /* Classic Mac OS System 7 / Platinum Color QuickDraw baseline */
    out_pal->colors[OYK_TR_BG]           = 0xFFFFFFUL;
    out_pal->colors[OYK_TR_FG]           = 0x000000UL;
    out_pal->colors[OYK_TR_PANEL_BG]     = 0xDDDDDDUL;
    out_pal->colors[OYK_TR_PANEL_FG]     = 0x222222UL;
    out_pal->colors[OYK_TR_HEADER_BG]    = 0xCCCCCCUL;
    out_pal->colors[OYK_TR_HEADER_FG]    = 0x000000UL;
    out_pal->colors[OYK_TR_STATUS_BG]    = 0xDDDDDDUL;
    out_pal->colors[OYK_TR_STATUS_FG]    = 0x000000UL;
    out_pal->colors[OYK_TR_BORDER]       = 0x555555UL;
    out_pal->colors[OYK_TR_ACCENT]       = 0x3366CCUL;
    out_pal->colors[OYK_TR_SELECTION_BG] = 0xCCCCFFUL;
    out_pal->colors[OYK_TR_SELECTION_FG] = 0x000000UL;
    out_pal->colors[OYK_TR_BUTTON_BG]    = 0xEEEEEEUL;
    out_pal->colors[OYK_TR_BUTTON_FG]    = 0x000000UL;
    out_pal->colors[OYK_TR_INPUT_BG]     = 0xFFFFFFUL;
    out_pal->colors[OYK_TR_INPUT_FG]     = 0x000000UL;
    out_pal->colors[OYK_TR_OK]           = 0x1F8F4EUL;
    out_pal->colors[OYK_TR_WARN]         = 0xAA6600UL;
    out_pal->colors[OYK_TR_ERROR]        = 0xCC2222UL;

    /* Query window/system default WCTabHandle (System 6.0.8 - Mac OS 9.2.2) */
    AuxWinHandle aux = NULL;
    WindowPtr wp = static_cast<WindowPtr>(win_ptr);
    if (wp) GetAuxWin(wp, &aux);
    if (!aux || !(**aux).awCTable) {
        aux = NULL;
        GetAuxWin(NULL, &aux);
    }
    if (aux && (**aux).awCTable) {
        CTabHandle ct = (**aux).awCTable;
        short max_idx = (**ct).ctSize;
        for (short i = 0; i <= max_idx && i < 16; ++i) {
            short entry = (**ct).ctTable[i].value;
            oyk_u32 col = mc_u32_from_rgb((**ct).ctTable[i].rgb);
            if (entry == wContentColor) {
                out_pal->colors[OYK_TR_BG] = col;
                out_pal->colors[OYK_TR_INPUT_BG] = col;
            } else if (entry == wFrameColor) {
                out_pal->colors[OYK_TR_BORDER] = col;
            } else if (entry == wTextColor) {
                out_pal->colors[OYK_TR_FG] = col;
                out_pal->colors[OYK_TR_INPUT_FG] = col;
                out_pal->colors[OYK_TR_BUTTON_FG] = col;
                out_pal->colors[OYK_TR_STATUS_FG] = col;
            } else if (entry == wTitleBarColor) {
                out_pal->colors[OYK_TR_HEADER_BG] = col;
                out_pal->colors[OYK_TR_HEADER_FG] = (mc_luma(col) < 120UL) ? 0xFFFFFFUL : 0x000000UL;
            } else if (entry == wHiliteColor) {
                out_pal->colors[OYK_TR_ACCENT] = col;
            }
        }
    }

    /* Query user Highlight Color from Color Control Panel (LowMem 0x0DA0) */
    volatile unsigned long hilite_addr = 0x0DA0UL;
    const volatile RGBColor* hrgb_ptr = reinterpret_cast<const volatile RGBColor*>(hilite_addr);
    RGBColor hrgb;
    hrgb.red = hrgb_ptr->red;
    hrgb.green = hrgb_ptr->green;
    hrgb.blue = hrgb_ptr->blue;
    oyk_u32 hcol = mc_u32_from_rgb(hrgb);
    out_pal->colors[OYK_TR_SELECTION_BG] = hcol;
    out_pal->colors[OYK_TR_SELECTION_FG] = (mc_luma(hcol) < 140UL) ? 0xFFFFFFUL : 0x000000UL;

#ifdef OYK_HAVE_APPEARANCE_H
    long app_attr = 0;
    if (Gestalt(gestaltAppearanceAttr, &app_attr) == noErr &&
        (app_attr & (1L << gestaltAppearanceExists)) != 0L) {
        RGBColor ac;
        if (GetThemeBrushAsColor(kThemeBrushDocumentWindowBackground, 8, true, &ac) == noErr) {
            out_pal->colors[OYK_TR_BG] = mc_u32_from_rgb(ac);
        }
        if (GetThemeBrushAsColor(kThemeBrushDialogBackgroundActive, 8, true, &ac) == noErr) {
            out_pal->colors[OYK_TR_PANEL_BG] = mc_u32_from_rgb(ac);
            out_pal->colors[OYK_TR_STATUS_BG] = out_pal->colors[OYK_TR_PANEL_BG];
        }
        if (GetThemeTextColor(kThemeTextColorDialogActive, 8, true, &ac) == noErr) {
            out_pal->colors[OYK_TR_FG] = mc_u32_from_rgb(ac);
            out_pal->colors[OYK_TR_PANEL_FG] = out_pal->colors[OYK_TR_FG];
        }
    }
#endif

    out_pal->is_dark_base = (mc_luma(out_pal->colors[OYK_TR_BG]) < 100UL) ? 1 : 0;
}

static RGBColor mc_rgb(oyk_u32 c) {
    RGBColor out;
    out.red   = static_cast<unsigned short>(((c >> 16) & 0xFFU) * 257U);
    out.green = static_cast<unsigned short>(((c >> 8)  & 0xFFU) * 257U);
    out.blue  = static_cast<unsigned short>((c & 0xFFU) * 257U);
    return out;
}

static void mc_set_fg(const OykMacUiState* ui, oyk_u32 rgb) {
    if (ui && ui->has_color) {
        RGBColor c = mc_rgb(rgb);
        RGBForeColor(&c);
    } else {
        ForeColor(blackColor);
    }
}

static void mc_set_bg(const OykMacUiState* ui, oyk_u32 rgb) {
    if (ui && ui->has_color) {
        RGBColor c = mc_rgb(rgb);
        RGBBackColor(&c);
    } else {
        BackColor(whiteColor);
    }
}

static void mc_fill_color(const OykMacUiState* ui, const Rect* r, oyk_u32 rgb, const Pattern* bw_pat) {
    if (g_mc_layout_only) return;
    if (ui && ui->has_color) {
        RGBColor prev;
        GetForeColor(&prev);
        RGBColor c = mc_rgb(rgb);
        RGBForeColor(&c);
        PaintRect(r);
        RGBForeColor(&prev);
    } else {
        FillRect(r, bw_pat ? bw_pat : &qd.white);
    }
}

static void mc_frame_rect(const Rect* r) {
    if (!g_mc_layout_only && r) FrameRect(r);
}

static void mc_move_line(int x1, int y1, int x2, int y2) {
    if (!g_mc_layout_only) {
        MoveTo(static_cast<short>(x1), static_cast<short>(y1));
        LineTo(static_cast<short>(x2), static_cast<short>(y2));
    }
}

static void mc_draw_text(int x, int y, const char* s) {
    if (g_mc_layout_only || !s || !s[0]) return;
    static Str255 ps;
    mu_c2p(s, ps);
    MoveTo(static_cast<short>(x), static_cast<short>(y));
    DrawString(ps);
}

static void mc_draw_text_clip(int x, int y, const char* s, int max_chars) {
    if (g_mc_layout_only || !s || !s[0] || max_chars <= 0) return;
    char tmp[160];
    size_t lim = static_cast<size_t>(max_chars);
    if (lim >= sizeof(tmp)) lim = sizeof(tmp) - 1U;
    size_t n = strlen(s);
    if (n > lim) {
        if (lim > 3U) {
            memcpy(tmp, s, lim - 3U);
            memcpy(tmp + lim - 3U, "...", 3);
            tmp[lim] = '\0';
        } else {
            memcpy(tmp, s, lim);
            tmp[lim] = '\0';
        }
    } else {
        memcpy(tmp, s, n + 1U);
    }
    mc_draw_text(x, y, tmp);
}

static void mc_add_hit(OykMacUiState* ui, const Rect& r, int kind, int arg) {
    if (!ui) return;
    if (ui->cur_slot) {
        if (!ui->building_controls) return;
        McWinSlot* sl = ui->cur_slot;
        if (sl->hit_count >= 32) return;
        sl->hits[sl->hit_count].rect = r;
        sl->hits[sl->hit_count].kind = kind;
        sl->hits[sl->hit_count].arg = arg;
        ++sl->hit_count;
    } else {
        if (ui->main_hit_count >= 8) return;
        ui->main_hits[ui->main_hit_count].rect = r;
        ui->main_hits[ui->main_hit_count].kind = kind;
        ui->main_hits[ui->main_hit_count].arg = arg;
        ++ui->main_hit_count;
    }
}

static void mc_add_field_zone(OykMacUiState* ui, const Rect& r, int field_id,
                              char* buf, size_t cap, int numeric_only) {
    if (!ui || !ui->cur_slot || !ui->building_controls || !buf || cap == 0U) return;
    McWinSlot* sl = ui->cur_slot;
    if (sl->field_count < 12) {
        McFieldZone* f = &sl->fields[sl->field_count++];
        f->rect = r;
        f->field_id = field_id;
        f->buf = buf;
        f->cap = cap;
        f->numeric_only = numeric_only;
        if (sl->focused_field == 0) {
            sl->focused_field = field_id;
        }
    }
    mc_add_hit(ui, r, MC_HIT_FIELD, field_id);
}

static void mc_draw_inv_bar_text(const OykMacUiState* ui, const Rect* r,
                                 int tx, int ty, const char* txt, int max_chars,
                                 oyk_u32 color_bg, oyk_u32 color_fg) {
    if (g_mc_layout_only || !ui || !r) return;
    TextFont(4);
    TextSize(9);
    TextMode(srcOr);
    if (ui->has_color) {
        mc_fill_color(ui, r, color_bg, &qd.black);
        mc_set_fg(ui, color_fg);
        mc_draw_text_clip(tx, ty, txt, max_chars);
    } else {
        FillRect(r, &qd.white);
        ForeColor(blackColor);
        BackColor(whiteColor);
        mc_draw_text_clip(tx, ty, txt, max_chars);
        InvertRect(r);
    }
    mc_set_fg(ui, ui->active_theme.colors[OYK_TR_FG]);
}

static ControlHandle mc_add_native_control(OykMacUiState* ui, const Rect* r,
                                           const char* label, short proc_id,
                                           short val, int hit_kind, int hit_arg) {
    if (!ui || !ui->cur_slot || !ui->cur_slot->win || !ui->building_controls) return NULL;
    McWinSlot* sl = ui->cur_slot;
    if (sl->ctrl_count >= 16) return NULL;
    static Str255 ps;
    mu_c2p(label ? label : "", ps);
    int idx = sl->ctrl_count;
    sl->ctrl_kind[idx] = hit_kind;
    sl->ctrl_arg[idx] = hit_arg;
    ControlHandle ch = NewControl(sl->win, r, ps, false, val, 0, 1,
                                  proc_id, static_cast<long>(idx));
    if (ch) {
        HidePen();
        ShowControl(ch);
        ShowPen();
        sl->ctrls[sl->ctrl_count++] = ch;
    }
    return ch;
}

static void mc_draw_button(OykMacUiState* ui, int x, int y, int w, int h,
                           const char* label, int is_default, int hit_kind, int hit_arg) {
    Rect r;
    int eff_h = (h < 20) ? 20 : h;
    SetRect(&r, static_cast<short>(x), static_cast<short>(y),
            static_cast<short>(x + w), static_cast<short>(y + eff_h));
    if (ui && ui->building_controls && ui->cur_slot) {
        mc_add_native_control(ui, &r, label, pushButProc, 0, hit_kind, hit_arg);
        if (is_default) {
            ui->cur_slot->def_btn_rect = r;
            ui->cur_slot->has_def_btn = 1;
        }
    }
    mc_add_hit(ui, r, hit_kind, hit_arg);
}

static void mc_draw_checkbox(OykMacUiState* ui, int x, int y, int checked,
                             const char* label, int hit_kind, int hit_arg) {
    static Str255 ps;
    mu_c2p(label ? label : "", ps);
    short tw = 80;
    if (ui && ui->building_controls) {
        TextFont(0);
        TextSize(12);
        tw = StringWidth(ps);
        TextFont(4);
        TextSize(9);
    }
    int right_edge = x + tw + 28;
    if (ui && ui->cur_slot && ui->cur_slot->win &&
        right_edge > ui->cur_slot->win->portRect.right - 8) {
        right_edge = ui->cur_slot->win->portRect.right - 8;
    }
    Rect r;
    SetRect(&r, static_cast<short>(x), static_cast<short>(y - 12),
            static_cast<short>(right_edge), static_cast<short>(y + 4));
    if (ui && ui->building_controls && ui->cur_slot) {
        mc_add_native_control(ui, &r, label, checkBoxProc, checked ? 1 : 0, hit_kind, hit_arg);
    }
    mc_add_hit(ui, r, hit_kind, hit_arg);
}

static void mc_draw_radio(OykMacUiState* ui, int x, int y, int selected,
                          const char* label, int hit_kind, int hit_arg) {
    static Str255 ps;
    mu_c2p(label ? label : "", ps);
    short tw = 80;
    if (ui && ui->building_controls) {
        TextFont(0);
        TextSize(12);
        tw = StringWidth(ps);
        TextFont(4);
        TextSize(9);
    }
    int right_edge = x + tw + 28;
    if (ui && ui->cur_slot && ui->cur_slot->win &&
        right_edge > ui->cur_slot->win->portRect.right - 8) {
        right_edge = ui->cur_slot->win->portRect.right - 8;
    }
    Rect r;
    SetRect(&r, static_cast<short>(x), static_cast<short>(y - 12),
            static_cast<short>(right_edge), static_cast<short>(y + 4));
    if (ui && ui->building_controls && ui->cur_slot) {
        mc_add_native_control(ui, &r, label, radioButProc, selected ? 1 : 0, hit_kind, hit_arg);
    }
    mc_add_hit(ui, r, hit_kind, hit_arg);
}

static void mc_draw_edit_field_row(OykMacUiState* ui, int x, int y,
                                    const char* label, const char* value, int box_w,
                                    int field_id, char* buf, size_t cap, int numeric_only) {
    Rect fr;
    SetRect(&fr, static_cast<short>(x + 118), static_cast<short>(y - 10),
            static_cast<short>(x + 118 + box_w), static_cast<short>(y + 3));
    if (ui && ui->building_controls && field_id > 0 && buf && cap > 0U) {
        mc_add_field_zone(ui, fr, field_id, buf, cap, numeric_only);
    }
    if (g_mc_layout_only) return;
    int focused = (ui && ui->cur_slot && field_id > 0 && ui->cur_slot->focused_field == field_id) ? 1 : 0;
    mc_set_fg(ui, ui->active_theme.colors[OYK_TR_FG]);
    mc_draw_text(x, y, label);
    mc_fill_color(ui, &fr, ui->active_theme.colors[OYK_TR_INPUT_BG], &qd.white);
    if (focused) {
        Rect f_out = fr;
        InsetRect(&f_out, -1, -1);
        mc_set_fg(ui, ui->active_theme.colors[OYK_TR_ACCENT]);
        FrameRect(&f_out);
    }
    mc_set_fg(ui, ui->active_theme.colors[OYK_TR_BORDER]);
    FrameRect(&fr);
    mc_set_fg(ui, ui->active_theme.colors[OYK_TR_INPUT_FG]);
    const char* show_v = (buf && buf[0]) ? buf : (value ? value : "");
    int max_ch = (box_w - 10) / 6;
    if (max_ch < 1) max_ch = 1;
    if (focused) {
        char disp[164];
        size_t sl = strlen(show_v);
        if (sl >= sizeof(disp) - 2U) sl = sizeof(disp) - 2U;
        memcpy(disp, show_v, sl);
        disp[sl] = '|';
        disp[sl + 1U] = '\0';
        mc_draw_text_clip(x + 122, y, disp, max_ch);
    } else {
        mc_draw_text_clip(x + 122, y, show_v, max_ch);
    }
    mc_set_fg(ui, ui->active_theme.colors[OYK_TR_FG]);
}

static void mc_draw_field_row(OykMacUiState* ui, int x, int y,
                              const char* label, const char* value, int box_w) {
    mc_draw_edit_field_row(ui, x, y, label, value, box_w, 0, NULL, 0U, 0);
}

static void mc_draw_dropdown_row(OykMacUiState* ui, int x, int y,
                                 const char* label, const char* value,
                                 int box_w, int dd_id) {
    Rect pr;
    SetRect(&pr, static_cast<short>(x + 118), static_cast<short>(y - 11),
            static_cast<short>(x + 118 + box_w), static_cast<short>(y + 4));
    if (ui && ui->building_controls && dd_id > 0) {
        mc_add_hit(ui, pr, MC_HIT_DROPDOWN, dd_id);
    }
    if (g_mc_layout_only) return;
    mc_set_fg(ui, ui->active_theme.colors[OYK_TR_FG]);
    mc_draw_text(x, y, label);
    mc_fill_color(ui, &pr, ui->active_theme.colors[OYK_TR_BUTTON_BG], &qd.white);
    mc_set_fg(ui, ui->active_theme.colors[OYK_TR_BORDER]);
    FrameRect(&pr);
    /* Classic Mac pop-up menu 1px right/bottom drop shadow */
    MoveTo(pr.right, static_cast<short>(pr.top + 2));
    LineTo(pr.right, pr.bottom);
    MoveTo(static_cast<short>(pr.left + 2), pr.bottom);
    LineTo(pr.right, pr.bottom);
    mc_set_fg(ui, ui->active_theme.colors[OYK_TR_BUTTON_FG]);
    mc_draw_text_clip(x + 123, y, value ? value : "", (box_w - 22) / 6);
    /* Downward disclosure triangle inside right side of pop-up box */
    int tx = pr.right - 12;
    int ty = pr.top + 5;
    for (int row = 0; row < 4; ++row) {
        MoveTo(static_cast<short>(tx + row), static_cast<short>(ty + row));
        LineTo(static_cast<short>(tx + 6 - row), static_cast<short>(ty + row));
    }
    mc_set_fg(ui, ui->active_theme.colors[OYK_TR_FG]);
}

static void mc_draw_listview_header(const OykMacUiState* ui, int x, int y_base, int w,
                                    int ncols, const int* col_x, const char* const* cols) {
    if (g_mc_layout_only) return;
    Rect hr;
    SetRect(&hr, static_cast<short>(x), static_cast<short>(y_base - 10),
            static_cast<short>(x + w), static_cast<short>(y_base + 3));
    mc_fill_color(ui, &hr, ui->active_theme.colors[OYK_TR_PANEL_BG], &qd.white);
    mc_set_fg(ui, ui->active_theme.colors[OYK_TR_PANEL_FG]);
    for (int c = 0; c < ncols; ++c) {
        if (cols[c] && cols[c][0]) {
            mc_draw_text(col_x[c], y_base, cols[c]);
        }
    }
    mc_set_fg(ui, ui->active_theme.colors[OYK_TR_FG]);
}

static void mc_draw_listview_row(const OykMacUiState* ui, int x, int y_base, int w,
                                 int selected, int ncols, const int* col_x,
                                 const char* const* cells, const int* max_c) {
    if (g_mc_layout_only) return;
    Rect rr;
    SetRect(&rr, static_cast<short>(x), static_cast<short>(y_base - 10),
            static_cast<short>(x + w), static_cast<short>(y_base + 3));
    TextFont(4);
    TextSize(9);
    TextMode(srcOr);
    if (selected) {
        if (ui->has_color) {
            mc_fill_color(ui, &rr, ui->active_theme.colors[OYK_TR_SELECTION_BG], &qd.black);
            mc_set_fg(ui, ui->active_theme.colors[OYK_TR_SELECTION_FG]);
        } else {
            FillRect(&rr, &qd.white);
            ForeColor(blackColor);
            BackColor(whiteColor);
        }
    } else {
        mc_fill_color(ui, &rr, ui->active_theme.colors[OYK_TR_BG], &qd.white);
        mc_set_fg(ui, ui->active_theme.colors[OYK_TR_FG]);
    }
    for (int c = 0; c < ncols; ++c) {
        if (cells[c] && cells[c][0]) {
            mc_draw_text_clip(col_x[c], y_base, cells[c], max_c[c]);
        }
    }
    if (selected && !ui->has_color) {
        InvertRect(&rr);
    }
    mc_set_fg(ui, ui->active_theme.colors[OYK_TR_FG]);
}

static void mc_draw_box(OykMacUiState* ui, int x, int y, int w, int h, const char* title) {
    if (g_mc_layout_only) return;
    Rect r;
    SetRect(&r, static_cast<short>(x), static_cast<short>(y),
            static_cast<short>(x + w), static_cast<short>(y + h));
    mc_fill_color(ui, &r, ui->active_theme.colors[OYK_TR_BG], &qd.white);
    mc_set_fg(ui, ui->active_theme.colors[OYK_TR_BORDER]);
    FrameRect(&r);

    Rect bar;
    SetRect(&bar, static_cast<short>(x), static_cast<short>(y),
            static_cast<short>(x + w), static_cast<short>(y + 16));
    mc_draw_inv_bar_text(ui, &bar, x + 6, y + 12, title, (w - 12) / 6,
                         ui->active_theme.colors[OYK_TR_HEADER_BG],
                         ui->active_theme.colors[OYK_TR_HEADER_FG]);
}

static void mc_append_term_line(OykMacUiState* ui, const char* line) {
    if (!ui || !line) return;
    if (ui->term_line_count >= 28) {
        for (int i = 0; i + 1 < 28; ++i) {
            mu_copy(ui->term_lines[i], 128, ui->term_lines[i + 1]);
        }
        ui->term_line_count = 27;
    }
    mu_copy(ui->term_lines[ui->term_line_count++], 128, line);
}

static void mc_draw_main_console(OykMacUiState* ui) {
    const OykConfig& cfg = ui->node->config();
    int w = ui->main_win->portRect.right - ui->main_win->portRect.left;
    int h = ui->main_win->portRect.bottom - ui->main_win->portRect.top;
    int compact = (w < 540) ? 1 : 0;

    ui->cur_slot = NULL;
    ui->main_hit_count = 0;
    ++ui->console_draw_count;
    ui->last_console_bg = ui->active_theme.colors[OYK_TR_BG];

    Rect full = ui->main_win->portRect;
    mc_fill_color(ui, &full, ui->active_theme.colors[OYK_TR_BG], &qd.white);

    /* Row 1: Node Banner */
    Rect bnr;
    SetRect(&bnr, 4, 4, static_cast<short>(w - 4), 24);
    if (ui->has_color) {
        mc_fill_color(ui, &bnr, ui->active_theme.colors[OYK_TR_HEADER_BG], &qd.black);
        mc_set_fg(ui, ui->active_theme.colors[OYK_TR_HEADER_FG]);
    } else {
        FillRect(&bnr, &qd.black);
        TextMode(srcBic);
    }
    char call_s[16];
    oyk_format_callsign(&cfg.callsign, call_s, sizeof(call_s));
    char alias_s[16];
    oyk_format_callsign(&cfg.alias, alias_s, sizeof(alias_s));
    char header[160];
    oyk_gui_format_console_header(call_s, alias_s, ui->node->uptime_seconds(),
                                  ui->node->total_active_connections(),
                                  ui->node->accept_incoming(), compact,
                                  header, sizeof(header));
    TextFont(4);
    TextSize(9);
    mc_draw_text_clip(10, 17, header, (w - 20) / 6);
    TextMode(srcOr);
    ForeColor(blackColor);
    mc_set_fg(ui, ui->active_theme.colors[OYK_TR_FG]);

    /* Side-by-side: Interfaces (left) & Last 5 New Callsigns Heard (right) */
    int mid_x = (w * 54) / 100;
    int top_h = (h >= 340) ? (h * 32) / 100 : 72;
    if (top_h < 68) top_h = 68;
    mc_draw_box(ui, 4, 28, mid_x - 6, top_h, "Interfaces");
    mc_draw_box(ui, mid_x + 2, 28, w - mid_x - 6, top_h, "Last 5 New Callsigns Heard");

    TextFont(4);
    TextSize(9);
    {
        int if_x[4] = { 10, 68, 134, 184 };
        const char* if_h[4] = {
            oyk_gui_table_column(OYK_TBL_IFACES, 0),
            oyk_gui_table_column(OYK_TBL_IFACES, 1),
            oyk_gui_table_column(OYK_TBL_IFACES, 3),
            oyk_gui_table_column(OYK_TBL_IFACES, 4)
        };
        int if_w[4] = { 9, 10, 6, 12 };
        mc_draw_listview_header(ui, 6, 56, mid_x - 10, 4, if_x, if_h);
        for (int i = 0; i < cfg.iface_count && i < 4 && i < ui->node->iface_count(); ++i) {
            const OykIfaceRuntime& rt = ui->node->iface(i);
            char rxtx[24];
            sprintf(rxtx, "%lu/%lu",
                    static_cast<unsigned long>(rt.rx_frames),
                    static_cast<unsigned long>(rt.tx_frames));
            const char* cells[4] = { cfg.ifaces[i].id, cfg.ifaces[i].type, rt.running ? "UP" : "DOWN", rxtx };
            mc_draw_listview_row(ui, 6, 70 + i * 13, mid_x - 10, 0, 4, if_x, cells, if_w);
        }
    }

    {
        int hd_x[4] = { mid_x + 8, mid_x + 28, mid_x + 92, mid_x + 142 };
        const char* hd_h[4] = {
            oyk_gui_table_column(OYK_TBL_HEARD, 0),
            oyk_gui_table_column(OYK_TBL_HEARD, 1),
            oyk_gui_table_column(OYK_TBL_HEARD, 2),
            oyk_gui_table_column(OYK_TBL_HEARD, 3)
        };
        int hd_w[4] = { 3, 10, 8, 10 };
        mc_draw_listview_header(ui, mid_x + 4, 56, w - mid_x - 12, 4, hd_x, hd_h);
        for (int i = 0; i < ui->node->new_heard_count() && i < 5; ++i) {
            const OykNewHeard& he = ui->node->new_heard(i);
            char idx_s[12];
            sprintf(idx_s, "%d", i + 1);
            const char* cells[4] = { idx_s, he.callsign, he.iface_id, he.time_hms };
            mc_draw_listview_row(ui, mid_x + 4, 70 + i * 13, w - mid_x - 12, 0, 4, hd_x, cells, hd_w);
        }
    }

    /* Middle: Active Connections */
    int conn_y = 28 + top_h + 4;
    int conn_h = (h >= 340) ? (h * 25) / 100 : 62;
    if (conn_h < 56) conn_h = 56;
    mc_draw_box(ui, 4, conn_y, w - 8, conn_h, "Active Connections");
    int cn_x[6] = { 10, 38, 112, 174, 224, 300 };
    const char* cn_h[6] = {
        oyk_gui_table_column(OYK_TBL_CONNECTIONS, 0),
        oyk_gui_table_column(OYK_TBL_CONNECTIONS, 1),
        oyk_gui_table_column(OYK_TBL_CONNECTIONS, 2),
        oyk_gui_table_column(OYK_TBL_CONNECTIONS, 3),
        oyk_gui_table_column(OYK_TBL_CONNECTIONS, 4),
        oyk_gui_table_column(OYK_TBL_CONNECTIONS, 5)
    };
    int cn_w[6] = { 4, 11, 9, 7, 11, 10 };
    mc_draw_listview_header(ui, 6, conn_y + 28, w - 12, 6, cn_x, cn_h);

    int shown_c = 0;
    for (int i = 0; i < ui->node->max_sessions() && shown_c < 3; ++i) {
        const OykSession& s = ui->node->session_slot(i);
        if (s.state == OYK_SESS_FREE) continue;
        char cs[16], id_s[12];
        oyk_format_callsign(&s.remote_call, cs, sizeof(cs));
        sprintf(id_s, "%lu", static_cast<unsigned long>(s.id));
        const char* pname = (s.iface_idx >= 0 && s.iface_idx < cfg.iface_count)
                                ? cfg.ifaces[s.iface_idx].id : "local";
        const char* cells[6] = {
            id_s, cs, pname,
            s.is_local_term ? "LOCAL" : "IN",
            (s.state == OYK_SESS_CONNECTED) ? "CONNECTED" : "OPENING",
            s.since_hms
        };
        mc_draw_listview_row(ui, 6, conn_y + 42 + shown_c * 13, w - 12, 0, 6, cn_x, cells, cn_w);
        ++shown_c;
    }
    if (shown_c == 0) {
        mc_draw_text(10, conn_y + 44, "(no active connections)");
    }

    /* Bottom: Node Activity Log + Action Bar */
    int log_y = conn_y + conn_h + 4;
    int bar_y = h - 25;
    int log_h = bar_y - log_y - 4;
    if (log_h > 36) {
        mc_draw_box(ui, 4, log_y, w - 8, log_h, "Node Activity Log");
        int max_rows = (log_h - 22) / 12;
        int total_l = ui->node->console_log_count();
        int start = (total_l > max_rows) ? (total_l - max_rows) : 0;
        for (int i = start; i < total_l; ++i) {
            const char* ln = ui->node->console_log_line(i);
            if (!ln) continue;
            mc_draw_text_clip(10, log_y + 28 + (i - start) * 12, ln, (w - 20) / 6);
        }
    }

    /* Bottom status severity left + incoming indicator right (no redundant quick-action buttons) */
    int slvl = ui->node->status_level();
    const char* stxt = oyk_gui_status_text(slvl);
    if (ui->has_color) {
        oyk_u32 scol = (slvl >= OYK_STATUS_ERROR) ? 0xB71C1CUL :
                       ((slvl == OYK_STATUS_WARN) ? 0xB7791FUL : ui->active_theme.colors[OYK_TR_STATUS_FG]);
        mc_set_fg(ui, scol);
    }
    mc_draw_text(8, bar_y + 14, stxt);

    const char* pill = oyk_gui_format_incoming_pill(ui->node->accept_incoming(), 0);
    TextFont(4);
    TextSize(9);
    Str255 ppill, pfull;
    mu_c2p(pill, ppill);
    mu_c2p(" INCOMING: ALLOW ", pfull);
    int pill_w = static_cast<int>(StringWidth(pfull)) + 6;
    if (pill_w < 114) pill_w = 114;
    int pill_tw = static_cast<int>(StringWidth(ppill));
    Rect pill_r;
    SetRect(&pill_r, static_cast<short>(w - pill_w - 6), static_cast<short>(bar_y + 1),
            static_cast<short>(w - 6), static_cast<short>(bar_y + 19));
    oyk_u32 pill_bg = ui->node->accept_incoming() ? ui->active_theme.colors[OYK_TR_OK]
                                                  : ui->active_theme.colors[OYK_TR_ERROR];
    mc_fill_color(ui, &pill_r, pill_bg, &qd.white);
    if (ui->has_color) {
        mc_set_fg(ui, (mc_luma(pill_bg) < 140UL) ? 0xFFFFFFUL : 0x000000UL);
    } else {
        ForeColor(blackColor);
    }
    mc_draw_text(pill_r.left + (pill_w - pill_tw) / 2, bar_y + 13, pill);
    ForeColor(blackColor);
    FrameRect(&pill_r);
    mc_set_fg(ui, ui->active_theme.colors[OYK_TR_FG]);
    mc_add_hit(ui, pill_r, MC_HIT_TOGGLE_INCOMING, 0);
}

static void mc_sync_menus(const OykMacUiState* ui);
static void mc_render_slot_body(OykMacUiState* ui, McWinSlot* slot);

static int mc_canonical_slot_screen(int scr) {
    if (scr == OYK_SCR_PEERS || scr == OYK_SCR_THEME) return OYK_SCR_SETTINGS;
    return scr;
}

static McWinSlot* mc_find_slot_by_canonical(OykMacUiState* ui, int can_scr) {
    if (!ui) return NULL;
    for (int i = 0; i < ui->tool_win_count; ++i) {
        if (ui->tool_wins[i].canonical_id == can_scr) return &ui->tool_wins[i];
    }
    return NULL;
}

static McWinSlot* mc_find_slot_by_win(OykMacUiState* ui, WindowPtr wp) {
    if (!ui || !wp) return NULL;
    for (int i = 0; i < ui->tool_win_count; ++i) {
        if (ui->tool_wins[i].win == wp) return &ui->tool_wins[i];
    }
    return NULL;
}

static McWinSlot* mc_find_blocking_slot(OykMacUiState* ui) {
    if (!ui) return NULL;
    for (int i = ui->tool_win_count - 1; i >= 0; --i) {
        if (ui->tool_wins[i].is_blocking) return &ui->tool_wins[i];
    }
    return NULL;
}

static void mc_paint_window(OykMacUiState* ui, WindowPtr wp) {
    if (!ui || !wp) return;
    GrafPtr save_port = NULL;
    GetPort(&save_port);
    SetPort(wp);
    oyk_gui_theme_resolve(&ui->theme_ctrl, &ui->active_theme);
    mc_set_bg(ui, ui->active_theme.colors[OYK_TR_BG]);
    mc_set_fg(ui, ui->active_theme.colors[OYK_TR_FG]);

    if (wp == ui->main_win) {
        mc_draw_main_console(ui);
    } else {
        McWinSlot* slot = mc_find_slot_by_win(ui, wp);
        if (slot) {
            ui->cur_slot = slot;
            ui->building_controls = 0;
            g_mc_layout_only = 0;
            mc_render_slot_body(ui, slot);
            TextFont(0);
            TextSize(12);
            TextMode(srcOr);
            mc_set_bg(ui, ui->active_theme.colors[OYK_TR_BG]);
            if (ui->has_color) {
                mc_set_fg(ui, ui->active_theme.colors[OYK_TR_FG]);
            } else {
                ForeColor(blackColor);
                BackColor(whiteColor);
            }
            DrawControls(slot->win);
            if (slot->has_def_btn) {
                Rect outer = slot->def_btn_rect;
                InsetRect(&outer, -4, -4);
                PenSize(3, 3);
                ForeColor(blackColor);
                FrameRoundRect(&outer, 16, 16);
                PenNormal();
            }
            mc_set_fg(ui, ui->active_theme.colors[OYK_TR_FG]);
            TextFont(4);
            TextSize(9);
            ui->cur_slot = NULL;
        }
    }
    if (save_port) SetPort(save_port);
}

static void mc_load_slot_buffers(OykMacUiState* ui, int scr) {
    if (!ui) return;
    if (scr == OYK_SCR_SETTINGS || scr == OYK_SCR_PEERS || scr == OYK_SCR_THEME) {
        oyk_format_callsign(&ui->draft_cfg.callsign, ui->ed_callsign, sizeof(ui->ed_callsign));
        oyk_format_callsign(&ui->draft_cfg.alias, ui->ed_alias, sizeof(ui->ed_alias));
        sprintf(ui->ed_term_ssid, "%u", static_cast<unsigned int>(ui->draft_cfg.terminal_ssid));
        OykCallsign bcall;
        oyk_config_resolved_bbs_callsign(&ui->draft_cfg, &bcall);
        oyk_format_callsign(&bcall, ui->ed_bbs_call, sizeof(ui->ed_bbs_call));
        sprintf(ui->ed_bbs_ssid, "%u", static_cast<unsigned int>(ui->draft_cfg.bbs_ssid));
        OykCallsign ccall;
        oyk_config_resolved_chat_callsign(&ui->draft_cfg, &ccall);
        oyk_format_callsign(&ccall, ui->ed_chat_call, sizeof(ui->ed_chat_call));
        sprintf(ui->ed_chat_ssid, "%u", static_cast<unsigned int>(ui->draft_cfg.chat_ssid));
        sprintf(ui->ed_rig_port, "%u", static_cast<unsigned int>(ui->draft_cfg.rig_port));
        sprintf(ui->ed_rig_poll, "%u", static_cast<unsigned int>(ui->draft_cfg.rig_poll_sec));
        sprintf(ui->ed_prn_baud, "%lu", static_cast<unsigned long>(ui->draft_cfg.printer_baud));
    } else if (scr == OYK_SCR_ADD_IFACE) {
        sprintf(ui->ed_wiz_baud, "%lu", static_cast<unsigned long>(ui->wiz.draft.baud));
        sprintf(ui->ed_wiz_port, "%u", static_cast<unsigned int>(ui->wiz.draft.port));
    } else if (scr == OYK_SCR_EDIT_IFACE) {
        if (ui->sel_iface >= 0 && ui->sel_iface < ui->draft_cfg.iface_count) {
            ui->edit_iface_draft = ui->draft_cfg.ifaces[ui->sel_iface];
        } else if (ui->draft_cfg.iface_count > 0) {
            ui->sel_iface = 0;
            ui->edit_iface_draft = ui->draft_cfg.ifaces[0];
        } else {
            memset(&ui->edit_iface_draft, 0, sizeof(ui->edit_iface_draft));
        }
        if (ui->edit_iface_draft.device[0] || strcmp(ui->edit_iface_draft.type, "kiss-serial") == 0) {
            sprintf(ui->ed_eif_port, "%lu", static_cast<unsigned long>(ui->edit_iface_draft.baud));
        } else {
            sprintf(ui->ed_eif_port, "%u", static_cast<unsigned int>(ui->edit_iface_draft.port));
        }
    } else if (scr == OYK_SCR_EDIT_PEER) {
        if (ui->peer_edit_idx < 0) {
            memset(&ui->edit_peer_draft, 0, sizeof(ui->edit_peer_draft));
            sprintf(ui->edit_peer_draft.id, "peer%d", ui->draft_cfg.peer_count);
            if (ui->draft_cfg.iface_count > 0) {
                mu_copy(ui->edit_peer_draft.interface_id, sizeof(ui->edit_peer_draft.interface_id),
                        ui->draft_cfg.ifaces[0].id);
            } else {
                mu_copy(ui->edit_peer_draft.interface_id, sizeof(ui->edit_peer_draft.interface_id), "axudp0");
            }
            mu_copy(ui->edit_peer_draft.host, sizeof(ui->edit_peer_draft.host), "127.0.0.1");
            ui->edit_peer_draft.port = 10093U;
            ui->edit_peer_draft.allow_inbound = 1;
            ui->edit_peer_draft.allow_outbound = 1;
        } else if (ui->peer_edit_idx < ui->draft_cfg.peer_count) {
            ui->edit_peer_draft = ui->draft_cfg.peers[ui->peer_edit_idx];
        } else {
            memset(&ui->edit_peer_draft, 0, sizeof(ui->edit_peer_draft));
        }
        sprintf(ui->ed_peer_port, "%u", static_cast<unsigned int>(ui->edit_peer_draft.port));
    } else if (scr == OYK_SCR_KICK || scr == OYK_SCR_BAN) {
        mu_copy(ui->ed_kb_call, sizeof(ui->ed_kb_call), OYK_FIXTURE_REMOTE_BASE);
        mu_copy(ui->ed_kb_reason, sizeof(ui->ed_kb_reason),
                (scr == OYK_SCR_BAN) ? "BANNED BY OPERATOR" : "KICKED BY OPERATOR");
        mu_copy(ui->ed_kb_dur, sizeof(ui->ed_kb_dur), "permanent");
        ui->kb_hard_ban = 0;
    }
}

static void mc_commit_slot_buffers(OykMacUiState* ui, int scr) {
    if (!ui) return;
    if (scr == OYK_SCR_SETTINGS || scr == OYK_SCR_PEERS || scr == OYK_SCR_THEME) {
        if (ui->ed_callsign[0]) {
            oyk_parse_callsign(ui->ed_callsign, &ui->draft_cfg.callsign);
        }
        oyk_parse_callsign(ui->ed_alias, &ui->draft_cfg.alias);
        oyk_u8 ts = ui->draft_cfg.terminal_ssid;
        if (oyk_gui_parse_ssid_str(ui->ed_term_ssid, &ts)) ui->draft_cfg.terminal_ssid = ts;

        if (ui->ed_bbs_call[0]) {
            OykCallsign bc;
            if (oyk_parse_callsign(ui->ed_bbs_call, &bc)) {
                ui->draft_cfg.bbs_callsign = bc;
            }
        }
        oyk_u8 bs = ui->draft_cfg.bbs_ssid;
        if (oyk_gui_parse_ssid_str(ui->ed_bbs_ssid, &bs)) ui->draft_cfg.bbs_ssid = bs;

        if (ui->ed_chat_call[0]) {
            OykCallsign cc;
            if (oyk_parse_callsign(ui->ed_chat_call, &cc)) {
                ui->draft_cfg.chat_callsign = cc;
            }
        }
        oyk_u8 cs = ui->draft_cfg.chat_ssid;
        if (oyk_gui_parse_ssid_str(ui->ed_chat_ssid, &cs)) ui->draft_cfg.chat_ssid = cs;

        oyk_u16 rp = ui->draft_cfg.rig_port;
        if (oyk_gui_parse_port_str(ui->ed_rig_port, &rp)) ui->draft_cfg.rig_port = rp;
        int rpoll = atoi(ui->ed_rig_poll);
        if (rpoll > 0) ui->draft_cfg.rig_poll_sec = static_cast<oyk_u16>(rpoll);

        unsigned long pbaud = strtoul(ui->ed_prn_baud, NULL, 10);
        if (pbaud > 0UL) ui->draft_cfg.printer_baud = static_cast<oyk_u32>(pbaud);
    } else if (scr == OYK_SCR_ADD_IFACE) {
        if (strcmp(ui->wiz.draft.type, "kiss-serial") == 0) {
            unsigned long b = strtoul(ui->ed_wiz_baud, NULL, 10);
            if (b > 0UL) ui->wiz.draft.baud = static_cast<oyk_u32>(b);
        } else {
            oyk_u16 p = ui->wiz.draft.port;
            if (oyk_gui_parse_port_str(ui->ed_wiz_port, &p)) ui->wiz.draft.port = p;
        }
    } else if (scr == OYK_SCR_EDIT_IFACE) {
        if (ui->edit_iface_draft.device[0] || strcmp(ui->edit_iface_draft.type, "kiss-serial") == 0) {
            unsigned long b = strtoul(ui->ed_eif_port, NULL, 10);
            if (b > 0UL) ui->edit_iface_draft.baud = static_cast<oyk_u32>(b);
        } else {
            oyk_u16 p = ui->edit_iface_draft.port;
            if (oyk_gui_parse_port_str(ui->ed_eif_port, &p)) ui->edit_iface_draft.port = p;
        }
    } else if (scr == OYK_SCR_EDIT_PEER) {
        oyk_u16 pp = ui->edit_peer_draft.port;
        if (oyk_gui_parse_port_str(ui->ed_peer_port, &pp)) ui->edit_peer_draft.port = pp;
    }
}

static int mc_checkbox_toggle(OykMacUiState* ui, int cb_id) {
    if (!ui) return 0;
    switch (cb_id) {
        case MC_CB_NODE_INCOMING:
            ui->draft_cfg.accept_incoming = !ui->draft_cfg.accept_incoming;
            return ui->draft_cfg.accept_incoming ? 1 : 0;
        case MC_CB_NODE_BBS_CHAT:
            ui->draft_cfg.bbs_enabled = !ui->draft_cfg.bbs_enabled;
            ui->draft_cfg.chat_enabled = ui->draft_cfg.bbs_enabled;
            return ui->draft_cfg.bbs_enabled ? 1 : 0;
        case MC_CB_BBS_ENABLED:
            ui->draft_cfg.bbs_enabled = !ui->draft_cfg.bbs_enabled;
            return ui->draft_cfg.bbs_enabled ? 1 : 0;
        case MC_CB_BBS_FILES:
            ui->draft_cfg.bbs_files_enabled = !ui->draft_cfg.bbs_files_enabled;
            return ui->draft_cfg.bbs_files_enabled ? 1 : 0;
        case MC_CB_CHAT_ENABLED:
            ui->draft_cfg.chat_enabled = !ui->draft_cfg.chat_enabled;
            return ui->draft_cfg.chat_enabled ? 1 : 0;
        case MC_CB_RIG_ENABLED:
            ui->draft_cfg.rig_enabled = !ui->draft_cfg.rig_enabled;
            return ui->draft_cfg.rig_enabled ? 1 : 0;
        case MC_CB_PRN_ENABLED:
            ui->draft_cfg.printer_enabled = !ui->draft_cfg.printer_enabled;
            return ui->draft_cfg.printer_enabled ? 1 : 0;
        case MC_CB_PRN_CONDENSED:
            ui->draft_cfg.printer_condensed = !ui->draft_cfg.printer_condensed;
            return ui->draft_cfg.printer_condensed ? 1 : 0;
        case MC_CB_WIZ_INBOUND:
            ui->wiz.draft.block_inbound = !ui->wiz.draft.block_inbound;
            return !ui->wiz.draft.block_inbound ? 1 : 0;
        case MC_CB_WIZ_OUTBOUND:
            ui->wiz.draft.block_outbound = !ui->wiz.draft.block_outbound;
            return !ui->wiz.draft.block_outbound ? 1 : 0;
        case MC_CB_WIZ_SAME:
            ui->wiz.draft.allow_same_interface = !ui->wiz.draft.allow_same_interface;
            return ui->wiz.draft.allow_same_interface ? 1 : 0;
        case MC_CB_EIF_INBOUND:
            ui->edit_iface_draft.block_inbound = !ui->edit_iface_draft.block_inbound;
            return !ui->edit_iface_draft.block_inbound ? 1 : 0;
        case MC_CB_EIF_OUTBOUND:
            ui->edit_iface_draft.block_outbound = !ui->edit_iface_draft.block_outbound;
            return !ui->edit_iface_draft.block_outbound ? 1 : 0;
        case MC_CB_EIF_SAME:
            ui->edit_iface_draft.allow_same_interface = !ui->edit_iface_draft.allow_same_interface;
            return ui->edit_iface_draft.allow_same_interface ? 1 : 0;
        case MC_CB_PEER_INBOUND:
            ui->edit_peer_draft.allow_inbound = !ui->edit_peer_draft.allow_inbound;
            return ui->edit_peer_draft.allow_inbound ? 1 : 0;
        case MC_CB_PEER_OUTBOUND:
            ui->edit_peer_draft.allow_outbound = !ui->edit_peer_draft.allow_outbound;
            return ui->edit_peer_draft.allow_outbound ? 1 : 0;
        case MC_CB_PEER_AUTO:
            ui->edit_peer_draft.auto_learned = !ui->edit_peer_draft.auto_learned;
            return ui->edit_peer_draft.auto_learned ? 1 : 0;
        case MC_CB_BAN_HARD:
            ui->kb_hard_ban = !ui->kb_hard_ban;
            return ui->kb_hard_ban ? 1 : 0;
        default:
            return 0;
    }
}

static void mc_persist_and_apply(OykMacUiState* ui) {
    if (!ui || !ui->node) return;
    static OykConfigApplyResult res;
    int save_flag = ui->in_test_mode ? 0 : 1;
    ui->node->apply_config(&ui->draft_cfg, save_flag, &res);
    oyk_mac_net_sync_ifaces(ui->net, &ui->node->config());
    if (save_flag && (!res.saved_to_disk || !ui->node->config().source_path[0])) {
        (void)oyk_config_save(&ui->node->config(), "NODE.CFG");
    }
    if (!ui->in_test_mode && ui->main_win) {
        GrafPtr sp = NULL;
        GetPort(&sp);
        SetPort(ui->main_win);
        InvalRect(&ui->main_win->portRect);
        if (sp) SetPort(sp);
    }
}

static void mc_apply_dropdown_choice(OykMacUiState* ui, McWinSlot* slot, int dd_id, int idx) {
    if (!ui || idx < 0) return;
    switch (dd_id) {
        case MC_DD_NODE_LEARNED:
            if (idx < 4) ui->draft_cfg.learned_peer_policy = static_cast<oyk_u8>(idx + 1);
            break;
        case MC_DD_WIZ_LEARNED:
            if (idx < 5) ui->wiz.draft.learned_peer_policy = static_cast<oyk_u8>(idx);
            break;
        case MC_DD_WIZ_FLOW:
            if (idx < 3) ui->wiz.draft.flow_control = static_cast<oyk_u8>(idx);
            break;
        case MC_DD_EIF_LEARNED:
            if (idx < 5) ui->edit_iface_draft.learned_peer_policy = static_cast<oyk_u8>(idx);
            break;
        case MC_DD_EIF_FLOW:
            if (idx < 3) ui->edit_iface_draft.flow_control = static_cast<oyk_u8>(idx);
            break;
        case MC_DD_RIG_PROTO: {
            const char* v = oyk_gui_choice_label(OYK_CHOICE_RIG_PROTOCOL, idx);
            if (v && v[0]) mu_copy(ui->draft_cfg.rig_protocol, sizeof(ui->draft_cfg.rig_protocol), v);
            break;
        }
        case MC_DD_PRN_PROTO: {
            const char* v = oyk_gui_choice_label(OYK_CHOICE_PRINTER_PROTOCOL, idx);
            if (v && v[0]) mu_copy(ui->draft_cfg.printer_protocol, sizeof(ui->draft_cfg.printer_protocol), v);
            break;
        }
        case MC_DD_PEER_IFACE:
            if (idx < ui->draft_cfg.iface_count) {
                mu_copy(ui->edit_peer_draft.interface_id, sizeof(ui->edit_peer_draft.interface_id),
                        ui->draft_cfg.ifaces[idx].id);
            }
            break;
        default:
            break;
    }
    if (slot && slot->win && !ui->in_test_mode) {
        GrafPtr sp = NULL;
        GetPort(&sp);
        SetPort(slot->win);
        InvalRect(&slot->win->portRect);
        if (sp) SetPort(sp);
    }
}

static void mc_show_popup_menu(OykMacUiState* ui, McWinSlot* slot, const Rect& rect, int dd_id) {
    if (!ui || !slot || !slot->win) return;
    int choice_kind = -1;
    int cur_idx = 0;
    int count = 0;
    if (dd_id == MC_DD_NODE_LEARNED) {
        choice_kind = OYK_CHOICE_LEARNED_NODE;
        int pol = static_cast<int>(ui->draft_cfg.learned_peer_policy);
        cur_idx = (pol >= 1 && pol <= 4) ? (pol - 1) : 1;
    } else if (dd_id == MC_DD_WIZ_LEARNED) {
        choice_kind = OYK_CHOICE_LEARNED_IFACE;
        cur_idx = static_cast<int>(ui->wiz.draft.learned_peer_policy);
    } else if (dd_id == MC_DD_WIZ_FLOW) {
        choice_kind = OYK_CHOICE_FLOW_CONTROL;
        cur_idx = static_cast<int>(ui->wiz.draft.flow_control);
    } else if (dd_id == MC_DD_EIF_LEARNED) {
        choice_kind = OYK_CHOICE_LEARNED_IFACE;
        cur_idx = static_cast<int>(ui->edit_iface_draft.learned_peer_policy);
    } else if (dd_id == MC_DD_EIF_FLOW) {
        choice_kind = OYK_CHOICE_FLOW_CONTROL;
        cur_idx = static_cast<int>(ui->edit_iface_draft.flow_control);
    } else if (dd_id == MC_DD_RIG_PROTO) {
        choice_kind = OYK_CHOICE_RIG_PROTOCOL;
        count = oyk_gui_choice_count(choice_kind);
        for (int i = 0; i < count; ++i) {
            if (strcmp(oyk_gui_choice_label(choice_kind, i), ui->draft_cfg.rig_protocol) == 0) {
                cur_idx = i;
                break;
            }
        }
    } else if (dd_id == MC_DD_PRN_PROTO) {
        choice_kind = OYK_CHOICE_PRINTER_PROTOCOL;
        count = oyk_gui_choice_count(choice_kind);
        for (int i = 0; i < count; ++i) {
            if (strcmp(oyk_gui_choice_label(choice_kind, i), ui->draft_cfg.printer_protocol) == 0) {
                cur_idx = i;
                break;
            }
        }
    } else if (dd_id == MC_DD_PEER_IFACE) {
        count = ui->draft_cfg.iface_count;
        for (int i = 0; i < count; ++i) {
            if (strcmp(ui->draft_cfg.ifaces[i].id, ui->edit_peer_draft.interface_id) == 0) {
                cur_idx = i;
                break;
            }
        }
    }
    if (choice_kind >= 0) count = oyk_gui_choice_count(choice_kind);
    if (count <= 0) return;
    if (cur_idx < 0 || cur_idx >= count) cur_idx = 0;

    MenuHandle pm = NewMenu(145, "\p");
    if (!pm) return;
    static Str255 pitem;
    for (int i = 0; i < count; ++i) {
        const char* lbl = (choice_kind >= 0)
            ? oyk_gui_choice_label(choice_kind, i)
            : ui->draft_cfg.ifaces[i].id;
        AppendMenu(pm, "\px");
        mu_c2p(lbl ? lbl : "", pitem);
        SetMenuItemText(pm, static_cast<short>(i + 1), pitem);
        CheckItem(pm, static_cast<short>(i + 1), (i == cur_idx) ? true : false);
    }
    InsertMenu(pm, -1);
    GrafPtr sp = NULL;
    GetPort(&sp);
    SetPort(slot->win);
    Point gpt;
    gpt.h = rect.left;
    gpt.v = rect.top;
    LocalToGlobal(&gpt);
    if (sp) SetPort(sp);

    long res = PopUpMenuSelect(pm, gpt.v, gpt.h, static_cast<short>(cur_idx + 1));
    DeleteMenu(145);
    DisposeMenu(pm);
    short chosen = static_cast<short>(res & 0xFFFFL);
    if (chosen > 0 && chosen <= count) {
        mc_apply_dropdown_choice(ui, slot, dd_id, static_cast<int>(chosen - 1));
    }
}

static void mc_rebuild_slot_controls(OykMacUiState* ui, McWinSlot* slot) {
    if (!ui || !slot || !slot->win) return;
    GrafPtr save_port = NULL;
    GetPort(&save_port);
    SetPort(slot->win);
    KillControls(slot->win);
    slot->ctrl_count = 0;
    slot->has_def_btn = 0;
    slot->hit_count = 0;
    slot->field_count = 0;
    slot->focused_field = 0;
    ui->cur_slot = slot;
    ui->building_controls = 1;
    g_mc_layout_only = 1;
    mc_render_slot_body(ui, slot);
    g_mc_layout_only = 0;
    ui->building_controls = 0;
    ui->cur_slot = NULL;
    slot->controls_valid = 1;
    if (!ui->in_test_mode) {
        InvalRect(&slot->win->portRect);
    }
    if (save_port) SetPort(save_port);
}

static void mc_update_front_state(OykMacUiState* ui) {
    if (!ui) return;
    WindowPtr fw = FrontWindow();
    McWinSlot* fslot = mc_find_slot_by_win(ui, fw);
    if (fslot) {
        ui->modal_win = fslot->win;
        ui->active_screen = fslot->screen_id;
    } else if (ui->tool_win_count > 0) {
        ui->modal_win = ui->tool_wins[ui->tool_win_count - 1].win;
        ui->active_screen = (fw == ui->main_win) ? OYK_SCR_MAIN
                                                 : ui->tool_wins[ui->tool_win_count - 1].screen_id;
    } else {
        ui->modal_win = NULL;
        ui->active_screen = OYK_SCR_MAIN;
    }
}

static void mc_close_slot(OykMacUiState* ui, McWinSlot* slot) {
    if (!ui || !slot) return;
    int idx = static_cast<int>(slot - ui->tool_wins);
    if (idx < 0 || idx >= ui->tool_win_count) return;
    int was_settings = (slot->canonical_id == OYK_SCR_SETTINGS) ? 1 : 0;
    if (slot->win) {
        GrafPtr save_port = NULL;
        GetPort(&save_port);
        SetPort(slot->win);
        KillControls(slot->win);
        if (save_port && save_port != slot->win) SetPort(save_port);
        DisposeWindow(slot->win);
    }
    for (int i = idx; i + 1 < ui->tool_win_count; ++i) {
        ui->tool_wins[i] = ui->tool_wins[i + 1];
    }
    --ui->tool_win_count;
    memset(&ui->tool_wins[ui->tool_win_count], 0, sizeof(McWinSlot));
    if (was_settings) {
        oyk_gui_theme_revert(&ui->theme_ctrl);
    }
    mc_update_front_state(ui);
    mc_sync_menus(ui);
}

static void mc_close_all_tool_wins(OykMacUiState* ui) {
    if (!ui) return;
    while (ui->tool_win_count > 0) {
        mc_close_slot(ui, &ui->tool_wins[ui->tool_win_count - 1]);
    }
}

static McWinSlot* mc_open_or_focus_screen(OykMacUiState* ui, int scr) {
    if (!ui) return NULL;
    if (scr == OYK_SCR_MAIN || scr == OYK_SCR_MENU) {
        if (ui->main_win && !ui->in_test_mode) {
            SelectWindow(ui->main_win);
        }
        mc_update_front_state(ui);
        mc_sync_menus(ui);
        return NULL;
    }
    int can_scr = mc_canonical_slot_screen(scr);
    if (ui->is_1bit && scr == OYK_SCR_THEME) {
        scr = OYK_SCR_SETTINGS;
        ui->settings_tab = 0;
    }
    McWinSlot* existing = mc_find_slot_by_canonical(ui, can_scr);
    if (existing) {
        int prev_scr = existing->screen_id;
        existing->screen_id = scr;
        if (scr == OYK_SCR_PEERS) ui->settings_tab = 4;
        else if (scr == OYK_SCR_THEME && !ui->is_1bit) ui->settings_tab = 7;
        else if (ui->is_1bit && ui->settings_tab >= 7) ui->settings_tab = 0;
        mc_load_slot_buffers(ui, scr);
        if (scr == OYK_SCR_EDIT_PEER && existing->win) {
            static Str255 pt;
            mu_c2p((ui->peer_edit_idx < 0) ? "Add Peer" : "Edit Peer", pt);
            SetWTitle(existing->win, pt);
        }
        if (!ui->in_test_mode) {
            SelectWindow(existing->win);
        }
        if (prev_scr != scr || !existing->controls_valid) {
            mc_rebuild_slot_controls(ui, existing);
        }
        ui->modal_win = existing->win;
        ui->active_screen = existing->screen_id;
        mc_sync_menus(ui);
        return existing;
    }
    if (ui->tool_win_count >= MC_MAX_TOOL_WINS) {
        return &ui->tool_wins[ui->tool_win_count - 1];
    }
    int mw = (ui->scr_w >= 620) ? 540 : 464;
    int mh = (ui->scr_h >= 460) ? 350 : 258;
    int cascade = ui->tool_win_count * 16;
    int left = (ui->scr_w - mw) / 2 + cascade;
    int top = (ui->scr_h - mh) / 2 + 10 + cascade;
    if (left + mw > ui->scr_w - 6) left = ui->scr_w - 6 - mw;
    if (left < 12) left = 12;
    if (top < 44) top = 44;
    if (top + mh > ui->scr_h - 6) {
        top = ui->scr_h - 6 - mh;
        if (top < 42) top = 42;
    }
    Rect mrect;
    SetRect(&mrect, static_cast<short>(left), static_cast<short>(top),
            static_cast<short>(left + mw), static_cast<short>(top + mh));
    const char* title = (scr == OYK_SCR_EDIT_PEER && ui->peer_edit_idx < 0)
                            ? "Add Peer"
                            : oyk_gui_screen_title(can_scr);
    static Str255 ptitle;
    mu_c2p(title ? title : "Dialog", ptitle);
    WindowPtr nwin = NULL;
    if (ui->has_color) {
        nwin = NewCWindow(0, &mrect, ptitle, true, noGrowDocProc,
                          reinterpret_cast<WindowPtr>(-1L), true, 0L);
    } else {
        nwin = NewWindow(0, &mrect, ptitle, true, noGrowDocProc,
                         reinterpret_cast<WindowPtr>(-1L), true, 0L);
    }
    if (!nwin) return NULL;
    McWinSlot* slot = &ui->tool_wins[ui->tool_win_count++];
    memset(slot, 0, sizeof(*slot));
    slot->win = nwin;
    slot->screen_id = scr;
    slot->canonical_id = can_scr;
    slot->is_blocking = oyk_gui_is_modal_screen(scr) ? 1 : 0;
    if (scr == OYK_SCR_PEERS) ui->settings_tab = 4;
    else if (scr == OYK_SCR_THEME && !ui->is_1bit) ui->settings_tab = 7;
    else if (ui->is_1bit && ui->settings_tab >= 7) ui->settings_tab = 0;
    if (scr == OYK_SCR_SETTINGS || scr == OYK_SCR_PEERS || scr == OYK_SCR_THEME) {
        ui->draft_cfg = ui->node->config();
    }
    mc_load_slot_buffers(ui, scr);
    mc_rebuild_slot_controls(ui, slot);
    ui->modal_win = nwin;
    ui->active_screen = scr;
    mc_sync_menus(ui);
    return slot;
}

static void mc_render_slot_body(OykMacUiState* ui, McWinSlot* slot) {
    if (!ui || !slot || !slot->win) return;
    Rect box = slot->win->portRect;
    int mh = box.bottom - box.top;
    int scr = slot->screen_id;

    if (!g_mc_layout_only) {
        ++ui->modal_draw_count;
        ui->last_modal_bg = ui->active_theme.colors[OYK_TR_BG];
    }

    mc_fill_color(ui, &box, ui->active_theme.colors[OYK_TR_BG], &qd.white);
    mc_set_fg(ui, ui->active_theme.colors[OYK_TR_FG]);
    int lx = box.left + 12;
    int ty = box.top + 20;
    int bw = box.right - box.left - 24;
    int by = box.bottom - 28;
    TextFont(4);
    TextSize(9);

    if (scr == OYK_SCR_SETTINGS || scr == OYK_SCR_PEERS || scr == OYK_SCR_THEME) {
        int tab_cnt = oyk_gui_settings_tab_count_ex2(1, ui->is_1bit ? 0 : 1);
        int active_tab = (scr == OYK_SCR_PEERS) ? 4 : ((scr == OYK_SCR_THEME && !ui->is_1bit) ? 7 : ui->settings_tab);
        if (active_tab >= tab_cnt) active_tab = 0;
        int tx = lx;
        int tw = bw / tab_cnt;
        for (int t = 0; t < tab_cnt; ++t) {
            Rect tr;
            SetRect(&tr, static_cast<short>(tx), static_cast<short>(ty - 12),
                    static_cast<short>(tx + tw - 2), static_cast<short>(ty + 4));
            int sel = (t == active_tab);
            const char* ttitle = oyk_gui_settings_tab_title_ex(t, 1, 0, (tw < 58) ? 1 : 0);
            if (sel) {
                mc_draw_inv_bar_text(ui, &tr, tx + 3, ty, ttitle, (tw - 4) / 6,
                                     ui->active_theme.colors[OYK_TR_SELECTION_BG],
                                     ui->active_theme.colors[OYK_TR_SELECTION_FG]);
            } else {
                mc_fill_color(ui, &tr, ui->active_theme.colors[OYK_TR_BG], &qd.white);
                mc_set_fg(ui, ui->active_theme.colors[OYK_TR_FG]);
                TextFont(4);
                TextSize(9);
                mc_draw_text_clip(tx + 3, ty, ttitle, (tw - 4) / 6);
            }
            mc_set_fg(ui, ui->active_theme.colors[OYK_TR_BORDER]);
            mc_frame_rect(&tr);
            mc_set_fg(ui, ui->active_theme.colors[OYK_TR_FG]);
            mc_add_hit(ui, tr, MC_HIT_TAB, t);
            tx += tw;
        }
        mc_move_line(lx, ty + 8, lx + bw, ty + 8);

        if (active_tab == 7) {
            char tsel[96];
            sprintf(tsel, "Theme: < %s >", ui->theme_ctrl.active_name);
            mc_draw_text(lx, ty + 24, tsel);
            mc_draw_button(ui, box.right - 140, ty + 10, 26, 20, "<", 0, MC_HIT_THEME_PREV, 0);
            mc_draw_button(ui, box.right - 108, ty + 10, 26, 20, ">", 0, MC_HIT_THEME_NEXT, 0);

            char hdr[64];
            sprintf(hdr, "%-20s %-10s %s",
                    oyk_gui_table_column(OYK_TBL_THEME, 0),
                    oyk_gui_table_column(OYK_TBL_THEME, 1),
                    oyk_gui_table_column(OYK_TBL_THEME, 2));
            mc_set_fg(ui, ui->active_theme.colors[OYK_TR_PANEL_FG]);
            mc_draw_text(lx, ty + 40, hdr);
            mc_set_fg(ui, ui->active_theme.colors[OYK_TR_FG]);

            int max_r = (mh > 300) ? OYK_THEME_COLOR_COUNT : 8;
            int step_y = (mh > 300) ? 12 : 14;
            for (int r = 0; r < max_r && r < OYK_THEME_COLOR_COUNT; ++r) {
                oyk_u32 col = ui->active_theme.colors[r];
                char hex_s[12];
                oyk_theme_format_hex(col, hex_s, sizeof(hex_s));
                char row[64];
                sprintf(row, "%-20s %-10s", oyk_theme_role_label(r), hex_s);
                int ry = ty + 52 + r * step_y;
                mc_set_fg(ui, ui->active_theme.colors[OYK_TR_FG]);
                mc_draw_text_clip(lx, ry, row, (bw - 70) / 6);
                Rect sw;
                SetRect(&sw, static_cast<short>(lx + bw - 58), static_cast<short>(ry - 9),
                        static_cast<short>(lx + bw - 8), static_cast<short>(ry + 1));
                const Pattern* pats[4] = { &qd.black, &qd.dkGray, &qd.gray, &qd.ltGray };
                mc_fill_color(ui, &sw, col, pats[r & 3]);
                mc_set_fg(ui, ui->active_theme.colors[OYK_TR_BORDER]);
                mc_frame_rect(&sw);
                mc_set_fg(ui, ui->active_theme.colors[OYK_TR_FG]);
            }
            mc_draw_button(ui, box.right - 176, by, 78, 20, "Cancel", 0, MC_HIT_THEME_CANCEL, 0);
            mc_draw_button(ui, box.right - 92, by, 78, 20, "Apply", 1, MC_HIT_THEME_APPLY, 0);
        } else if (active_tab == 4) {
            int px[5] = { lx + 2, lx + 64, lx + 138, lx + 206, lx + 344 };
            const char* ph[5] = {
                oyk_gui_table_column(OYK_TBL_PEERS, 0),
                oyk_gui_table_column(OYK_TBL_PEERS, 1),
                oyk_gui_table_column(OYK_TBL_PEERS, 2),
                oyk_gui_table_column(OYK_TBL_PEERS, 3),
                oyk_gui_table_column(OYK_TBL_PEERS, 4)
            };
            int pw[5] = { 9, 10, 10, 21, 10 };
            mc_draw_listview_header(ui, lx, ty + 24, bw, 5, px, ph);
            for (int p = 0; p < ui->draft_cfg.peer_count && p < 8; ++p) {
                char ep[32];
                sprintf(ep, "%s:%u", ui->draft_cfg.peers[p].host,
                        static_cast<unsigned int>(ui->draft_cfg.peers[p].port));
                const char* cells[5] = {
                    ui->draft_cfg.peers[p].id, ui->draft_cfg.peers[p].callsign,
                    ui->draft_cfg.peers[p].interface_id, ep,
                    ui->draft_cfg.peers[p].auto_learned ? "AUTO" : "STATIC"
                };
                int ry = ty + 40 + p * 14;
                mc_draw_listview_row(ui, lx, ry, bw, (p == ui->sel_peer), 5, px, cells, pw);
                Rect rr;
                SetRect(&rr, static_cast<short>(lx), static_cast<short>(ry - 10),
                        static_cast<short>(lx + bw), static_cast<short>(ry + 3));
                mc_add_hit(ui, rr, MC_HIT_SEL_PEER, p);
            }
            mc_draw_button(ui, lx,       by, 78, 20, "Add Peer...",  0, MC_HIT_ADD_PEER,  0);
            mc_draw_button(ui, lx + 84,  by, 80, 20, "Edit Peer...", 0, MC_HIT_EDIT_PEER, 0);
            mc_draw_button(ui, lx + 170, by, 62, 20, "Delete",       0, MC_HIT_DEL_PEER,  0);
            mc_draw_button(ui, box.right - 92, by, 78, 20, "Close", 1, MC_HIT_CLOSE_MODAL, 0);
        } else if (active_tab == 1) {
            mc_draw_checkbox(ui, lx, ty + 24, ui->draft_cfg.bbs_enabled,
                             "Enable Packet BBS", MC_HIT_CHECKBOX, MC_CB_BBS_ENABLED);
            mc_draw_edit_field_row(ui, lx, ty + 42, "BBS Callsign:", ui->ed_bbs_call, 180,
                                   10, ui->ed_bbs_call, sizeof(ui->ed_bbs_call), 0);
            mc_draw_edit_field_row(ui, lx, ty + 60, "BBS SSID:", ui->ed_bbs_ssid, 80,
                                   11, ui->ed_bbs_ssid, sizeof(ui->ed_bbs_ssid), 1);
            mc_draw_edit_field_row(ui, lx, ty + 78, "Mail Path:",
                                   ui->draft_cfg.bbs_mail_path[0] ? ui->draft_cfg.bbs_mail_path : ":mail:", 180,
                                   12, ui->draft_cfg.bbs_mail_path, sizeof(ui->draft_cfg.bbs_mail_path), 0);
            mc_draw_edit_field_row(ui, lx, ty + 96, "Files Path:",
                                   ui->draft_cfg.bbs_files_path[0] ? ui->draft_cfg.bbs_files_path : ":files:", 180,
                                   13, ui->draft_cfg.bbs_files_path, sizeof(ui->draft_cfg.bbs_files_path), 0);
            mc_draw_checkbox(ui, lx, ty + 114, ui->draft_cfg.bbs_files_enabled,
                             "Enable BBS Files Area", MC_HIT_CHECKBOX, MC_CB_BBS_FILES);
            mc_draw_button(ui, box.right - 176, by, 78, 20, "Cancel", 0, MC_HIT_CLOSE_MODAL, 0);
            mc_draw_button(ui, box.right - 92, by, 78, 20, "Save", 1, MC_HIT_SAVE_SETTINGS, 0);
        } else if (active_tab == 2) {
            mc_draw_checkbox(ui, lx, ty + 24, ui->draft_cfg.chat_enabled,
                             "Enable Multi-User CHAT", MC_HIT_CHECKBOX, MC_CB_CHAT_ENABLED);
            mc_draw_edit_field_row(ui, lx, ty + 44, "CHAT Callsign:", ui->ed_chat_call, 180,
                                   20, ui->ed_chat_call, sizeof(ui->ed_chat_call), 0);
            mc_draw_edit_field_row(ui, lx, ty + 62, "CHAT SSID:", ui->ed_chat_ssid, 80,
                                   21, ui->ed_chat_ssid, sizeof(ui->ed_chat_ssid), 1);
            mc_draw_edit_field_row(ui, lx, ty + 80, "Default Topic:",
                                   ui->draft_cfg.chat_topic[0] ? ui->draft_cfg.chat_topic : "Lobby", 180,
                                   22, ui->draft_cfg.chat_topic, sizeof(ui->draft_cfg.chat_topic), 0);
            mc_draw_button(ui, box.right - 176, by, 78, 20, "Cancel", 0, MC_HIT_CLOSE_MODAL, 0);
            mc_draw_button(ui, box.right - 92, by, 78, 20, "Save", 1, MC_HIT_SAVE_SETTINGS, 0);
        } else if (active_tab == 3) {
            int ix[4] = { lx + 2, lx + 64, lx + 148, lx + 318 };
            const char* ih[4] = { "ID", "Driver", "Endpoint", "Policy" };
            int iw[4] = { 9, 12, 24, 18 };
            mc_draw_listview_header(ui, lx, ty + 24, bw, 4, ix, ih);
            for (int i = 0; i < ui->draft_cfg.iface_count && i < 6; ++i) {
                const OykIfaceConfig& ic = ui->draft_cfg.ifaces[i];
                char ep[40], pol[28];
                if (ic.device[0]) sprintf(ep, "%s @ %lu", ic.device, static_cast<unsigned long>(ic.baud));
                else sprintf(ep, "%s:%u", ic.host, static_cast<unsigned int>(ic.port));
                sprintf(pol, "IN:%s OUT:%s", ic.block_inbound ? "N" : "Y", ic.block_outbound ? "N" : "Y");
                const char* cells[4] = { ic.id, ic.type, ep, pol };
                int ry = ty + 40 + i * 14;
                mc_draw_listview_row(ui, lx, ry, bw, (i == ui->sel_iface), 4, ix, cells, iw);
                Rect rr;
                SetRect(&rr, static_cast<short>(lx), static_cast<short>(ry - 10),
                        static_cast<short>(lx + bw), static_cast<short>(ry + 3));
                mc_add_hit(ui, rr, MC_HIT_SEL_IFACE, i);
            }
            mc_draw_button(ui, lx,       by, 84, 20, "Add Iface...", 0, MC_HIT_SET_SCREEN, OYK_SCR_ADD_IFACE);
            mc_draw_button(ui, lx + 92,  by, 76, 20, "Edit...",      0, MC_HIT_SET_SCREEN, OYK_SCR_EDIT_IFACE);
            mc_draw_button(ui, lx + 174, by, 62, 20, "Delete",       0, MC_HIT_DEL_IFACE,  0);
            mc_draw_button(ui, box.right - 92, by, 78, 20, "Close", 1, MC_HIT_CLOSE_MODAL, 0);
        } else if (active_tab == 5) {
            mc_draw_checkbox(ui, lx, ty + 24, ui->draft_cfg.rig_enabled,
                             "Enable Radio / Rig Control", MC_HIT_CHECKBOX, MC_CB_RIG_ENABLED);
            mc_draw_dropdown_row(ui, lx, ty + 44, "Protocol:",
                                 ui->draft_cfg.rig_protocol[0] ? ui->draft_cfg.rig_protocol : "rigctld",
                                 140, MC_DD_RIG_PROTO);
            mc_draw_edit_field_row(ui, lx, ty + 62, "Host / Addr:",
                                   ui->draft_cfg.rig_host[0] ? ui->draft_cfg.rig_host : "127.0.0.1", 180,
                                   50, ui->draft_cfg.rig_host, sizeof(ui->draft_cfg.rig_host), 0);
            mc_draw_edit_field_row(ui, lx, ty + 80, "Port:", ui->ed_rig_port, 80,
                                   51, ui->ed_rig_port, sizeof(ui->ed_rig_port), 1);
            mc_draw_edit_field_row(ui, lx, ty + 98, "Poll (sec):", ui->ed_rig_poll, 80,
                                   52, ui->ed_rig_poll, sizeof(ui->ed_rig_poll), 1);
            mc_draw_button(ui, box.right - 176, by, 78, 20, "Cancel", 0, MC_HIT_CLOSE_MODAL, 0);
            mc_draw_button(ui, box.right - 92, by, 78, 20, "Save", 1, MC_HIT_SAVE_SETTINGS, 0);
        } else if (active_tab == 6) {
            mc_draw_checkbox(ui, lx, ty + 24, ui->draft_cfg.printer_enabled,
                             "Enable Direct Line-by-Line Printer Logging", MC_HIT_CHECKBOX, MC_CB_PRN_ENABLED);
            mc_draw_edit_field_row(ui, lx, ty + 44, "Device / Port:",
                                   ui->draft_cfg.printer_device[0] ? ui->draft_cfg.printer_device : ".BOut", 180,
                                   60, ui->draft_cfg.printer_device, sizeof(ui->draft_cfg.printer_device), 0);
            mc_draw_dropdown_row(ui, lx, ty + 62, "Protocol:",
                                 ui->draft_cfg.printer_protocol[0] ? ui->draft_cfg.printer_protocol : "generic",
                                 140, MC_DD_PRN_PROTO);
            mc_draw_edit_field_row(ui, lx, ty + 80, "Baud Rate:", ui->ed_prn_baud, 80,
                                   61, ui->ed_prn_baud, sizeof(ui->ed_prn_baud), 1);
            mc_draw_checkbox(ui, lx, ty + 100, ui->draft_cfg.printer_condensed,
                             "132-Column Condensed Mode", MC_HIT_CHECKBOX, MC_CB_PRN_CONDENSED);
            mc_draw_button(ui, box.right - 176, by, 78, 20, "Cancel", 0, MC_HIT_CLOSE_MODAL, 0);
            mc_draw_button(ui, box.right - 92, by, 78, 20, "Save", 1, MC_HIT_SAVE_SETTINGS, 0);
        } else {
            int lpol = static_cast<int>(ui->draft_cfg.learned_peer_policy);
            int npol_idx = (lpol >= 1 && lpol <= 4) ? (lpol - 1) : 1;
            mc_draw_edit_field_row(ui, lx, ty + 26, "Node Callsign:", ui->ed_callsign, 140,
                                   1, ui->ed_callsign, sizeof(ui->ed_callsign), 0);
            mc_draw_edit_field_row(ui, lx, ty + 44, "Node Alias:", ui->ed_alias, 96,
                                   2, ui->ed_alias, sizeof(ui->ed_alias), 0);
            mc_draw_edit_field_row(ui, lx + 230, ty + 44, "Term SSID:", ui->ed_term_ssid, 48,
                                   3, ui->ed_term_ssid, sizeof(ui->ed_term_ssid), 1);
            mc_draw_checkbox(ui, lx, ty + 66, ui->draft_cfg.accept_incoming,
                             "Accept Incoming Connections", MC_HIT_CHECKBOX, MC_CB_NODE_INCOMING);
            mc_draw_checkbox(ui, lx, ty + 84, ui->draft_cfg.bbs_enabled,
                             "Enable Packet BBS & CHAT", MC_HIT_CHECKBOX, MC_CB_NODE_BBS_CHAT);
            mc_draw_dropdown_row(ui, lx, ty + 104, "Learned Policy:",
                                 oyk_gui_choice_label(OYK_CHOICE_LEARNED_NODE, npol_idx),
                                 120, MC_DD_NODE_LEARNED);
            mc_draw_button(ui, box.right - 176, by, 78, 20, "Cancel", 0, MC_HIT_CLOSE_MODAL, 0);
            mc_draw_button(ui, box.right - 92, by, 78, 20, "Save", 1, MC_HIT_SAVE_SETTINGS, 0);
        }
    } else if (scr == OYK_SCR_ADD_IFACE) {
        mc_draw_text_clip(lx, ty, oyk_gui_wiz_step_prompt(&ui->wiz), bw / 6);
        char step_s[48];
        sprintf(step_s, "Step %d of 4", ui->wiz.step + 1);
        mc_draw_text(lx, ty + 16, step_s);
        if (ui->wiz.step == 0) {
            int cnt = oyk_gui_wiz_driver_count(ui->wiz.driver_mask);
            for (int i = 0; i < cnt; ++i) {
                int ry = ty + 35 + i * 16;
                mc_draw_radio(ui, lx + 4, ry,
                              i == ui->wiz.selected_driver_idx,
                              oyk_gui_wiz_driver_type(ui->wiz.driver_mask, i),
                              MC_HIT_WIZ_DRIVER, i);
                mc_draw_text_clip(lx + 118, ry,
                                  oyk_gui_wiz_driver_desc(ui->wiz.driver_mask, i),
                                  (bw - 122) / 6);
                Rect dr;
                SetRect(&dr, static_cast<short>(lx + 4), static_cast<short>(ry - 12),
                        static_cast<short>(lx + bw), static_cast<short>(ry + 4));
                mc_add_hit(ui, dr, MC_HIT_WIZ_DRIVER, i);
            }
        } else if (ui->wiz.step == 1) {
            mc_draw_field_row(ui, lx, ty + 40, "Driver:", ui->wiz.draft.type, 140);
            mc_draw_edit_field_row(ui, lx, ty + 58, "Interface ID:", ui->wiz.draft.id, 180,
                                   30, ui->wiz.draft.id, sizeof(ui->wiz.draft.id), 0);
            mc_draw_edit_field_row(ui, lx, ty + 76, "Description:",
                                   ui->wiz.draft.description, bw - 130,
                                   31, ui->wiz.draft.description, sizeof(ui->wiz.draft.description), 0);
        } else if (ui->wiz.step == 2) {
            if (strcmp(ui->wiz.draft.type, "kiss-serial") == 0) {
                mc_draw_edit_field_row(ui, lx, ty + 36, "Device:", ui->wiz.draft.device, 160,
                                       32, ui->wiz.draft.device, sizeof(ui->wiz.draft.device), 0);
                mc_draw_edit_field_row(ui, lx, ty + 54, "Baud Rate:", ui->ed_wiz_baud, 110,
                                       33, ui->ed_wiz_baud, sizeof(ui->ed_wiz_baud), 1);
                mc_draw_dropdown_row(ui, lx, ty + 72, "Flow Control:",
                                     oyk_gui_format_flow_control(ui->wiz.draft.flow_control),
                                     120, MC_DD_WIZ_FLOW);
            } else {
                mc_draw_edit_field_row(ui, lx, ty + 36, "Bind Host:", ui->wiz.draft.host, 150,
                                       34, ui->wiz.draft.host, sizeof(ui->wiz.draft.host), 0);
                mc_draw_edit_field_row(ui, lx, ty + 54, "Port:", ui->ed_wiz_port, 90,
                                       35, ui->ed_wiz_port, sizeof(ui->ed_wiz_port), 1);
                mc_draw_edit_field_row(ui, lx, ty + 72, "Netmask:", ui->wiz.draft.netmask, 150,
                                       36, ui->wiz.draft.netmask, sizeof(ui->wiz.draft.netmask), 0);
            }
            mc_draw_checkbox(ui, lx, ty + 92, !ui->wiz.draft.block_inbound,
                             "Allow Inbound", MC_HIT_CHECKBOX, MC_CB_WIZ_INBOUND);
            mc_draw_checkbox(ui, lx + 135, ty + 92, !ui->wiz.draft.block_outbound,
                             "Allow Outbound", MC_HIT_CHECKBOX, MC_CB_WIZ_OUTBOUND);
            mc_draw_checkbox(ui, lx + 275, ty + 92, ui->wiz.draft.allow_same_interface,
                             "Same-Interface", MC_HIT_CHECKBOX, MC_CB_WIZ_SAME);
            mc_draw_dropdown_row(ui, lx, ty + 112, "Learned Policy:",
                                 oyk_gui_format_learned_policy(ui->wiz.draft.learned_peer_policy),
                                 120, MC_DD_WIZ_LEARNED);
        } else {
            static char sum[320];
            oyk_gui_wiz_format_summary(&ui->wiz, sum, sizeof(sum), 0);
            int y = ty + 34;
            const char* p = sum;
            while (*p && y < by - 14) {
                const char* nl = strchr(p, '\n');
                char line[88];
                size_t len = nl ? static_cast<size_t>(nl - p) : strlen(p);
                if (len >= sizeof(line)) len = sizeof(line) - 1U;
                memcpy(line, p, len);
                line[len] = '\0';
                mc_draw_text_clip(lx, y, line, bw / 6);
                y += 13;
                p = nl ? (nl + 1) : "";
            }
        }
        if (ui->feedback[0]) {
            mc_set_fg(ui, ui->active_theme.colors[OYK_TR_ERROR]);
            mc_draw_text_clip(lx, by - 10, ui->feedback, bw / 6);
            mc_set_fg(ui, ui->active_theme.colors[OYK_TR_FG]);
        }
        mc_draw_button(ui, lx, by, 72, 20, "Back", 0, MC_HIT_WIZ_BACK, 0);
        mc_draw_button(ui, box.right - 176, by, 78, 20, "Cancel", 0, MC_HIT_CLOSE_MODAL, 0);
        mc_draw_button(ui, box.right - 92, by, 78, 20,
                       (ui->wiz.step >= 3) ? "Finish" : "Next >", 1, MC_HIT_WIZ_NEXT, 0);
    } else if (scr == OYK_SCR_EDIT_IFACE) {
        mc_draw_edit_field_row(ui, lx, ty + 8, "Interface ID:", ui->edit_iface_draft.id, 140,
                               40, ui->edit_iface_draft.id, sizeof(ui->edit_iface_draft.id), 0);
        mc_draw_field_row(ui, lx, ty + 26, "Driver Type:",
                          ui->edit_iface_draft.type[0] ? ui->edit_iface_draft.type : "axudp", 140);
        if (ui->edit_iface_draft.device[0] || strcmp(ui->edit_iface_draft.type, "kiss-serial") == 0) {
            mc_draw_edit_field_row(ui, lx, ty + 44, "Serial Dev:", ui->edit_iface_draft.device, 160,
                                   41, ui->edit_iface_draft.device, sizeof(ui->edit_iface_draft.device), 0);
            mc_draw_edit_field_row(ui, lx, ty + 62, "Baud Rate:", ui->ed_eif_port, 110,
                                   42, ui->ed_eif_port, sizeof(ui->ed_eif_port), 1);
            mc_draw_dropdown_row(ui, lx, ty + 80, "Flow Control:",
                                 oyk_gui_format_flow_control(ui->edit_iface_draft.flow_control),
                                 160, MC_DD_EIF_FLOW);
        } else {
            mc_draw_edit_field_row(ui, lx, ty + 44, "Bind / Host:", ui->edit_iface_draft.host, 160,
                                   41, ui->edit_iface_draft.host, sizeof(ui->edit_iface_draft.host), 0);
            mc_draw_edit_field_row(ui, lx, ty + 62, "Port:", ui->ed_eif_port, 110,
                                   42, ui->ed_eif_port, sizeof(ui->ed_eif_port), 1);
            mc_draw_edit_field_row(ui, lx, ty + 80, "Netmask:", ui->edit_iface_draft.netmask, 160,
                                   43, ui->edit_iface_draft.netmask, sizeof(ui->edit_iface_draft.netmask), 0);
        }
        mc_draw_checkbox(ui, lx, ty + 100, !ui->edit_iface_draft.block_inbound,
                         "Allow Inbound", MC_HIT_CHECKBOX, MC_CB_EIF_INBOUND);
        mc_draw_checkbox(ui, lx + 135, ty + 100, !ui->edit_iface_draft.block_outbound,
                         "Allow Outbound", MC_HIT_CHECKBOX, MC_CB_EIF_OUTBOUND);
        mc_draw_checkbox(ui, lx + 275, ty + 100, ui->edit_iface_draft.allow_same_interface,
                         "Same-Interface", MC_HIT_CHECKBOX, MC_CB_EIF_SAME);
        mc_draw_dropdown_row(ui, lx, ty + 118, "Learned Policy:",
                             oyk_gui_format_learned_policy(ui->edit_iface_draft.learned_peer_policy),
                             120, MC_DD_EIF_LEARNED);
        mc_draw_button(ui, box.right - 176, by, 78, 20, "Cancel", 0, MC_HIT_CLOSE_MODAL, 0);
        mc_draw_button(ui, box.right - 92, by, 78, 20, "Save", 1, MC_HIT_SAVE_EDIT_IFACE, 0);
    } else if (scr == OYK_SCR_EDIT_PEER) {
        mc_draw_edit_field_row(ui, lx, ty + 8, "Peer ID:", ui->edit_peer_draft.id, 150,
                               70, ui->edit_peer_draft.id, sizeof(ui->edit_peer_draft.id), 0);
        mc_draw_edit_field_row(ui, lx, ty + 26, "Callsign:", ui->edit_peer_draft.callsign, 120,
                               71, ui->edit_peer_draft.callsign, sizeof(ui->edit_peer_draft.callsign), 0);
        mc_draw_dropdown_row(ui, lx, ty + 44, "Interface:",
                             ui->edit_peer_draft.interface_id[0] ? ui->edit_peer_draft.interface_id : "axudp0",
                             140, MC_DD_PEER_IFACE);
        mc_draw_edit_field_row(ui, lx, ty + 62, "Host / DMR:", ui->edit_peer_draft.host, 160,
                               72, ui->edit_peer_draft.host, sizeof(ui->edit_peer_draft.host), 0);
        mc_draw_edit_field_row(ui, lx, ty + 80, "UDP Port:", ui->ed_peer_port, 100,
                               73, ui->ed_peer_port, sizeof(ui->ed_peer_port), 1);
        mc_draw_checkbox(ui, lx, ty + 102, ui->edit_peer_draft.allow_inbound,
                         "Allow Inbound", MC_HIT_CHECKBOX, MC_CB_PEER_INBOUND);
        mc_draw_checkbox(ui, lx + 140, ty + 102, ui->edit_peer_draft.allow_outbound,
                         "Allow Outbound", MC_HIT_CHECKBOX, MC_CB_PEER_OUTBOUND);
        mc_draw_checkbox(ui, lx + 280, ty + 102, ui->edit_peer_draft.auto_learned,
                         "Auto-Learned", MC_HIT_CHECKBOX, MC_CB_PEER_AUTO);
        mc_draw_button(ui, box.right - 176, by, 78, 20, "Cancel", 0, MC_HIT_CLOSE_MODAL, 0);
        mc_draw_button(ui, box.right - 92, by, 78, 20, "Save", 1, MC_HIT_SAVE_EDIT_PEER, 0);
    } else if (scr == OYK_SCR_BANS) {
        int bx_c[4] = { lx + 2, lx + 82, lx + 188, lx + 286 };
        const char* bh_c[4] = {
            oyk_gui_table_column(OYK_TBL_BANS, 0),
            oyk_gui_table_column(OYK_TBL_BANS, 1),
            oyk_gui_table_column(OYK_TBL_BANS, 2),
            oyk_gui_table_column(OYK_TBL_BANS, 4)
        };
        int bw_c[4] = { 10, 16, 12, 18 };
        mc_draw_listview_header(ui, lx, ty + 4, bw, 4, bx_c, bh_c);
        for (int b = 0; b < ui->node->ban_count() && b < 6; ++b) {
            const OykBanEntry& be = ui->node->ban_entry(b);
            const char* cells[4] = { be.key, be.banned_at, be.lift_at, be.reason };
            int ry = ty + 20 + b * 14;
            mc_draw_listview_row(ui, lx, ry, bw, (b == ui->sel_ban), 4, bx_c, cells, bw_c);
            Rect rr;
            SetRect(&rr, static_cast<short>(lx), static_cast<short>(ry - 10),
                    static_cast<short>(lx + bw), static_cast<short>(ry + 3));
            mc_add_hit(ui, rr, MC_HIT_SEL_BAN, b);
        }
        mc_draw_button(ui, lx,       by, 64, 20, "Unban",   0, MC_HIT_UNBAN, 0);
        mc_draw_button(ui, lx + 68,  by, 70, 20, "Kick...", 0, MC_HIT_SET_SCREEN, OYK_SCR_KICK);
        mc_draw_button(ui, lx + 142, by, 68, 20, "Ban...",  0, MC_HIT_SET_SCREEN, OYK_SCR_BAN);
        mc_draw_button(ui, box.right - 92, by, 78, 20, "Close", 1, MC_HIT_CLOSE_MODAL, 0);
    } else if (scr == OYK_SCR_KICK || scr == OYK_SCR_BAN) {
        OykKickBanPicker kbp;
        oyk_kb_init(&kbp, (scr == OYK_SCR_BAN) ? OYK_KB_MODE_BAN : OYK_KB_MODE_KICK, 4);
        oyk_kb_populate_from_portable(&kbp, ui->node);
        int kx[2] = { lx + 2, lx + 148 };
        const char* kh[2] = {
            oyk_gui_table_column(OYK_TBL_KICK_BAN_USERS, 0),
            oyk_gui_table_column(OYK_TBL_KICK_BAN_USERS, 1)
        };
        int kw[2] = { 14, 12 };
        mc_draw_listview_header(ui, lx, ty + 2, bw, 2, kx, kh);
        for (int u = 0; u < kbp.user_count && u < 4; ++u) {
            const char* cells[2] = { kbp.users[u].callsign, kbp.users[u].since_hms };
            mc_draw_listview_row(ui, lx, ty + 18 + u * 14, bw, (u == 0), 2, kx, cells, kw);
        }
        mc_draw_edit_field_row(ui, lx, ty + 78, "Callsign:", ui->ed_kb_call, 120,
                               80, ui->ed_kb_call, sizeof(ui->ed_kb_call), 0);
        mc_draw_edit_field_row(ui, lx, ty + 96, "Reason:", ui->ed_kb_reason, 240,
                               81, ui->ed_kb_reason, sizeof(ui->ed_kb_reason), 0);
        if (scr == OYK_SCR_BAN) {
            mc_draw_checkbox(ui, lx, ty + 116, ui->kb_hard_ban,
                             "Hard Ban", MC_HIT_CHECKBOX, MC_CB_BAN_HARD);
            mc_draw_edit_field_row(ui, lx + 140, ty + 114, "Duration:", ui->ed_kb_dur, 96,
                                   82, ui->ed_kb_dur, sizeof(ui->ed_kb_dur), 0);
        }
        mc_draw_button(ui, box.right - 176, by, 78, 20, "Cancel", 0, MC_HIT_CLOSE_MODAL, 0);
        mc_draw_button(ui, box.right - 92, by, 78, 20,
                       (scr == OYK_SCR_BAN) ? "Ban" : "Kick", 1, MC_HIT_KICK_BAN_COMMIT, 0);
    } else if (scr == OYK_SCR_YAPP_UPLOAD) {
        mc_draw_text(lx, ty + 10, "Select file to upload via YAPP:");
        mc_draw_field_row(ui, lx, ty + 28, "File:", OYK_FIXTURE_YAPP_UP_PATH, bw - 80);
        mc_draw_button(ui, box.right - 176, by, 78, 20, "Cancel", 0, MC_HIT_CLOSE_MODAL, 0);
        mc_draw_button(ui, box.right - 92, by, 78, 20, "Send", 1, MC_HIT_CLOSE_MODAL, 0);
    } else if (scr == OYK_SCR_YAPP_DOWNLOAD) {
        mc_draw_text_clip(lx, ty + 10,
                          "Receiving: " OYK_FIXTURE_YAPP_DN_FILE " -> :incoming:" OYK_FIXTURE_YAPP_DN_FILE,
                          bw / 6);
        mc_draw_text(lx, ty + 30, "Progress: 64% (16384 / 25600 bytes)");
        mc_draw_button(ui, box.right - 92, by, 78, 20, "Cancel", 1, MC_HIT_CLOSE_MODAL, 0);
    } else if (scr == OYK_SCR_EXIT_PEERS) {
        OykGuiExitPrompt ep;
        oyk_gui_build_exit_prompt(1, ui->node->total_active_connections(), &ep);
        const char* p = ep.body;
        int y = ty + 16;
        while (*p) {
            const char* nl = strchr(p, '\n');
            char line[96];
            size_t len = nl ? static_cast<size_t>(nl - p) : strlen(p);
            if (len >= sizeof(line)) len = sizeof(line) - 1U;
            memcpy(line, p, len);
            line[len] = '\0';
            mc_draw_text_clip(lx, y, line, bw / 6);
            y += 16;
            p = nl ? (nl + 1) : "";
        }
        mc_draw_button(ui, lx, by, 102, 20, "Save & Quit", 1, MC_HIT_QUIT_NOW, 0);
        mc_draw_button(ui, lx + 108, by, 68, 20, "Discard", 0, MC_HIT_QUIT_NOW, 0);
        mc_draw_button(ui, lx + 182, by, 106, 20, "Review Peers", 0, MC_HIT_SET_SCREEN, OYK_SCR_PEERS);
        mc_draw_button(ui, box.right - 82, by, 68, 20, "Cancel", 0, MC_HIT_CLOSE_MODAL, 0);
    } else if (scr == OYK_SCR_TERMINAL) {
        mc_draw_text_clip(lx, ty, "Session: N0CALL-11 BBS (LOCAL) | EOL: CR", bw / 6);
        Rect term_r;
        SetRect(&term_r, static_cast<short>(lx), static_cast<short>(ty + 6),
                static_cast<short>(lx + bw), static_cast<short>(by - 40));
        mc_fill_color(ui, &term_r, ui->active_theme.colors[OYK_TR_BG], &qd.white);
        mc_frame_rect(&term_r);
        int cols = (bw - 12) / 6;
        int y = term_r.top + 13;
        for (int i = 0; i < ui->term_line_count && y < term_r.bottom - 4; ++i) {
            OykTermWrapSpan spans[4];
            int scnt = oyk_term_wrap_line(ui->term_lines[i], strlen(ui->term_lines[i]),
                                          cols, spans, 4);
            for (int k = 0; k < scnt && y < term_r.bottom - 4; ++k) {
                char seg[128];
                size_t slen = spans[k].len;
                if (slen >= sizeof(seg)) slen = sizeof(seg) - 1U;
                memcpy(seg, ui->term_lines[i] + spans[k].start, slen);
                seg[slen] = '\0';
                mc_draw_text(lx + 6, y, seg);
                y += 12;
            }
        }
        Rect hk_r;
        SetRect(&hk_r, static_cast<short>(lx), static_cast<short>(by - 36),
                static_cast<short>(lx + bw), static_cast<short>(by - 22));
        if (!g_mc_layout_only) {
            TextFont(4);
            TextSize(9);
            TextMode(srcOr);
            if (ui->has_color) {
                mc_fill_color(ui, &hk_r, ui->active_theme.colors[OYK_TR_SELECTION_BG], &qd.black);
                mc_set_fg(ui, ui->active_theme.colors[OYK_TR_SELECTION_FG]);
            } else {
                FillRect(&hk_r, &qd.white);
                ForeColor(blackColor);
                BackColor(whiteColor);
            }
            mc_draw_text_clip(lx + 4, by - 26, oyk_term_hotkey_bar_text(0, ui->ctrl_a_pending), bw / 6 - 1);
            {
                char rstatus[96];
                oyk_term_format_status_right(1, OYK_FIXTURE_LOCAL_BBS, 1,
                                             oyk_term_eol_label(&ui->term_eol),
                                             rstatus, sizeof(rstatus));
                int rx = (lx + bw - 4) - static_cast<int>(strlen(rstatus)) * 6;
                if (rx > lx + 96) {
                    mc_draw_text(rx, by - 26, rstatus);
                }
            }
            if (!ui->has_color) {
                InvertRect(&hk_r);
            }
            mc_set_fg(ui, ui->active_theme.colors[OYK_TR_FG]);
        }
        char in_ln[110];
        sprintf(in_ln, "Prompt [%s]> %s_", oyk_term_eol_label(&ui->term_eol), ui->term_input);
        mc_draw_text_clip(lx, by - 9, in_ln, bw / 6);
        mc_draw_button(ui, box.right - 176, by, 78, 20, "Send", 1, MC_HIT_TERM_SEND, 0);
        mc_draw_button(ui, box.right - 92, by, 78, 20, "Close", 0, MC_HIT_CLOSE_MODAL, 0);
    } else if (scr == OYK_SCR_TERM_HELP) {
        mc_draw_text(lx, ty, "Command prefix: Ctrl-A (press Ctrl-A, then hotkey)");
        Rect hr;
        SetRect(&hr, static_cast<short>(lx), static_cast<short>(ty + 8),
                static_cast<short>(lx + bw), static_cast<short>(by - 8));
        mc_fill_color(ui, &hr, ui->active_theme.colors[OYK_TR_BG], &qd.white);
        mc_frame_rect(&hr);
        TextFont(4);
        TextSize(9);
        int hy = hr.top + 14;
        for (int hi = 0; hi < oyk_term_help_count() && hy < hr.bottom - 6; ++hi) {
            const OykTermHelpEntry* he = oyk_term_help_entry(hi);
            if (!he) continue;
            char row[96];
            sprintf(row, "%-9.9s  %-34.34s  %-10.10s", he->key_label, he->action, he->alt_key);
            mc_draw_text_clip(lx + 6, hy, row, (bw - 12) / 6);
            hy += 13;
        }
        mc_draw_button(ui, box.right - 92, by, 78, 20, "Close", 1, MC_HIT_CLOSE_MODAL, 0);
    } else if (scr == OYK_SCR_FILES) {
        int half = bw / 2 - 4;
        mc_draw_box(ui, lx, ty - 6, half, by - ty - 6, "Incoming: :");
        mc_draw_box(ui, lx + half + 8, ty - 6, half, by - ty - 6, "Files: :");
        TextFont(4);
        TextSize(9);
        int fx1[2] = { lx + 6, lx + half - 54 };
        const char* fh1[2] = { "Name", "Size" };
        int fw1[2] = { 21, 7 };
        mc_draw_listview_header(ui, lx + 2, ty + 22, half - 4, 2, fx1, fh1);

        int fx2[2] = { lx + half + 14, lx + bw - 54 };
        const char* fh2[2] = { "Name", "Size" };
        int fw2[2] = { 21, 7 };
        mc_draw_listview_header(ui, lx + half + 10, ty + 22, half - 4, 2, fx2, fh2);

        const char* fr1a[2] = { "R3MOTE-1", "<DIR>" };
        const char* fr1b[2] = { "PACKETS.TXT", "2048 B" };
        mc_draw_listview_row(ui, lx + 2, ty + 36, half - 4, 1, 2, fx1, fr1a, fw1);
        mc_draw_listview_row(ui, lx + 2, ty + 49, half - 4, 0, 2, fx1, fr1b, fw1);

        const char* fr2a[2] = { "bulletins", "<DIR>" };
        const char* fr2b[2] = { "README.TXT", "1420 B" };
        mc_draw_listview_row(ui, lx + half + 10, ty + 36, half - 4, 1, 2, fx2, fr2a, fw2);
        mc_draw_listview_row(ui, lx + half + 10, ty + 49, half - 4, 0, 2, fx2, fr2b, fw2);

        mc_draw_button(ui, lx,       by, 58, 20, "Upload",  0, MC_HIT_FILE_UPLOAD, 0);
        mc_draw_button(ui, lx + 62,  by, 66, 20, "Approve", 1, MC_HIT_NONE, 0);
        mc_draw_button(ui, lx + 132, by, 58, 20, "Rename",  0, MC_HIT_NONE, 0);
        mc_draw_button(ui, lx + 194, by, 62, 20, "New Dir", 0, MC_HIT_NONE, 0);
        mc_draw_button(ui, lx + 260, by, 56, 20, "Delete",  0, MC_HIT_NONE, 0);
        mc_draw_button(ui, lx + 320, by, 46, 20, "View",    0, MC_HIT_NONE, 0);
        mc_draw_button(ui, box.right - 66, by, 54, 20, "Close", 0, MC_HIT_CLOSE_MODAL, 0);
    } else if (scr == OYK_SCR_ABOUT) {
        const int scale = ui->has_color ? 2 : 1;
        const int logo_sz = 32 * scale;
        const int lx_logo = lx;
        const int ty_logo = ty + 8;
        if (!g_mc_layout_only) {
            for (int py = 0; py < 32; ++py) {
                for (int px = 0; px < 32; ++px) {
                    if (ui->has_color) {
                        unsigned char pval = kOykLogoSolid32Pal[py * 32 + px];
                        if (pval == 0U) continue;
                        oyk_u32 col = (pval == 2U) ? 0xFFFFFFUL : ((pval == 3U) ? 0x0F1B28UL : 0x1E354DUL);
                        Rect pr;
                        SetRect(&pr,
                                static_cast<short>(lx_logo + px * scale),
                                static_cast<short>(ty_logo + py * scale),
                                static_cast<short>(lx_logo + (px + 1) * scale),
                                static_cast<short>(ty_logo + (py + 1) * scale));
                        mc_fill_color(ui, &pr, col, &qd.black);
                    } else {
                        unsigned char b = kOykLogoLine32Bits[py * 4 + (px >> 3)];
                        if ((b & (0x80U >> (px & 7))) == 0U) continue;
                        Rect pr;
                        SetRect(&pr,
                                static_cast<short>(lx_logo + px),
                                static_cast<short>(ty_logo + py),
                                static_cast<short>(lx_logo + px + 1),
                                static_cast<short>(ty_logo + py + 1));
                        mc_fill_color(ui, &pr, 0x000000UL, &qd.black);
                    }
                }
            }
            const int tx = lx + logo_sz + 12;
            const int tw = (bw > logo_sz + 40) ? ((bw - logo_sz - 28) / 6) : 28;
            static char abuf[1024];
            oyk_gui_format_about_text(OYK_ABOUT_STD_CPP98, OYK_ABOUT_RADIO_STD,
                                      OYK_ABOUT_GW_ALL, OYK_NOTICE_MACCLASSIC,
                                      abuf, sizeof(abuf));
            TextFont(4);
            TextSize(9);
            static char wlines[48][80];
            int total_wl = 0;
            const char* p = abuf;
            while (*p && total_wl < 48) {
                const char* nl = strchr(p, '\n');
                size_t len = nl ? static_cast<size_t>(nl - p) : strlen(p);
                if (len == 0U) {
                    wlines[total_wl++][0] = '\0';
                } else {
                    OykTermWrapSpan spans[8];
                    int scnt = oyk_term_wrap_line(p, len, tw, spans, 8);
                    for (int k = 0; k < scnt && total_wl < 48; ++k) {
                        size_t slen = spans[k].len;
                        if (slen >= sizeof(wlines[0])) slen = sizeof(wlines[0]) - 1U;
                        memcpy(wlines[total_wl], p + spans[k].start, slen);
                        wlines[total_wl][slen] = '\0';
                        ++total_wl;
                    }
                }
                if (!nl) break;
                p = nl + 1;
            }
            int vis_rows = (by - 12 - (ty + 8)) / 12;
            if (vis_rows < 1) vis_rows = 1;
            for (int r = 0; r < vis_rows && r < total_wl; ++r) {
                if (wlines[r][0]) mc_draw_text_clip(tx, ty + 8 + r * 12, wlines[r], tw);
            }
            if (total_wl > vis_rows) {
                Rect sbar, up_r, dn_r, thumb_r;
                int sb_x = box.right - 16;
                int sb_top = ty - 2;
                int sb_bot = by - 8;
                SetRect(&sbar, static_cast<short>(sb_x), static_cast<short>(sb_top),
                        static_cast<short>(sb_x + 12), static_cast<short>(sb_bot));
                mc_fill_color(ui, &sbar, ui->active_theme.colors[OYK_TR_PANEL_BG], &qd.ltGray);
                mc_set_fg(ui, ui->active_theme.colors[OYK_TR_BORDER]);
                mc_frame_rect(&sbar);
                SetRect(&up_r, sbar.left, sbar.top, sbar.right, static_cast<short>(sbar.top + 11));
                SetRect(&dn_r, sbar.left, static_cast<short>(sbar.bottom - 11), sbar.right, sbar.bottom);
                mc_fill_color(ui, &up_r, ui->active_theme.colors[OYK_TR_BUTTON_BG], &qd.white);
                mc_fill_color(ui, &dn_r, ui->active_theme.colors[OYK_TR_BUTTON_BG], &qd.white);
                mc_frame_rect(&up_r);
                mc_frame_rect(&dn_r);
                int trk_h = (sb_bot - sb_top) - 24;
                int th_h = (trk_h * vis_rows) / total_wl;
                if (th_h < 10) th_h = 10;
                if (th_h > trk_h) th_h = trk_h;
                SetRect(&thumb_r, static_cast<short>(sbar.left + 1), static_cast<short>(sbar.top + 12),
                        static_cast<short>(sbar.right - 1), static_cast<short>(sbar.top + 12 + th_h));
                mc_fill_color(ui, &thumb_r, ui->active_theme.colors[OYK_TR_ACCENT], &qd.white);
                mc_frame_rect(&thumb_r);
            }
        }
        mc_draw_button(ui, box.right - 92, by, 78, 20, "OK", 1, MC_HIT_CLOSE_MODAL, 0);
    } else {
        mc_draw_text(lx, ty + 14, "Radio CAT / Hamlib Rig Control");
        mc_draw_text(lx, ty + 34, "Protocol:   Hamlib rigctld (port 4532)");
        mc_draw_text(lx, ty + 52, "Serial/CAT: Modem (.AOut) @ 9600 bps");
        mc_draw_text(lx, ty + 70, "Frequency:  145.050 MHz (FM)");
        mc_draw_button(ui, box.right - 92, by, 78, 20, "Close", 1, MC_HIT_CLOSE_MODAL, 0);
    }
}

static short mc_find_node_menu_left(MenuHandle nm) {
    if (!nm) return 38;
    Handle ml = LMGetMenuList();
    if (!ml || !*ml) return 38;
    const unsigned char* base = reinterpret_cast<const unsigned char*>(*ml);
    short last_off = *reinterpret_cast<const short*>(base);
    for (int off = 6; off <= static_cast<int>(last_off); off += 6) {
        MenuHandle mh = *reinterpret_cast<MenuHandle const*>(base + off);
        if (mh == nm) {
            return *reinterpret_cast<const short*>(base + off + 4);
        }
    }
    return 38;
}

static void mc_sync_menus(const OykMacUiState* ui);

static void mc_draw_native_menu_for_capture(OykMacUiState* ui, const char* fname) {
    if (!ui) return;
    mc_sync_menus(ui);
    DrawMenuBar();
    HiliteMenu(131);

    MenuHandle nm = GetMenuHandle(131);
    if (!nm) {
        oyk_mac_capture_screen_bmp(fname, ui->has_color);
        HiliteMenu(0);
        return;
    }
    CalcMenuSize(nm);
    short bar_h = LMGetMBarHeight();
    if (bar_h <= 0) bar_h = 20;
    short mleft = mc_find_node_menu_left(nm);
    short mw = (**nm).menuWidth;
    short mh = (**nm).menuHeight;
    if (mw <= 0) mw = 210;
    if (mh <= 0) mh = 150;

    GrafPtr save_port = NULL;
    GetPort(&save_port);
    GrafPtr wmgr = NULL;
    if (ui->has_color) {
        CGrafPtr cwmgr = NULL;
        GetCWMgrPort(&cwmgr);
        wmgr = reinterpret_cast<GrafPtr>(cwmgr);
    } else {
        GetWMgrPort(&wmgr);
    }
    if (!wmgr) wmgr = LMGetWMgrPort();

    if (wmgr) {
        SetPort(wmgr);
        ClipRect(&qd.screenBits.bounds);
        ForeColor(blackColor);
        BackColor(whiteColor);
        PenNormal();
        TextMode(srcOr);

        Rect mrect, frect;
        SetRect(&mrect, mleft, bar_h, static_cast<short>(mleft + mw), static_cast<short>(bar_h + mh));
        frect = mrect;
        InsetRect(&frect, -1, -1);
        EraseRect(&mrect);
        FrameRect(&frect);
        /* Authentic Macintosh 1px drop shadow */
        MoveTo(frect.right, static_cast<short>(frect.top + 3));
        LineTo(frect.right, frect.bottom);
        MoveTo(static_cast<short>(frect.left + 3), frect.bottom);
        LineTo(frect.right, frect.bottom);

        if ((**nm).menuProc) {
            LoadResource((**nm).menuProc);
            if (*(**nm).menuProc) {
                HLock((**nm).menuProc);
                short old_top_item = LMGetTopMenuItem();
                short old_at_bot = LMGetAtMenuBottom();
                LMSetTopMenuItem(bar_h);
                LMSetAtMenuBottom(static_cast<short>(bar_h + mh));
                Point zero_pt;
                zero_pt.h = 0;
                zero_pt.v = 0;
                short which_item = 0;
#if TARGET_RT_MAC_CFM
                CallUniversalProc(reinterpret_cast<UniversalProcPtr>(*(**nm).menuProc),
                                  uppMenuDefProcInfo,
                                  static_cast<short>(mDrawMsg),
                                  nm, &mrect, zero_pt, &which_item);
#else
                MenuDefProcPtr mdef = reinterpret_cast<MenuDefProcPtr>(StripAddress(*(**nm).menuProc));
                if (mdef) {
                    mdef(mDrawMsg, nm, &mrect, zero_pt, &which_item);
                }
#endif
                LMSetTopMenuItem(old_top_item);
                LMSetAtMenuBottom(old_at_bot);
                HUnlock((**nm).menuProc);
            }
        }
    }
    if (save_port) SetPort(save_port);
    oyk_mac_capture_screen_bmp(fname, ui->has_color);
    HiliteMenu(0);
    DrawMenuBar();
}

static void mc_redraw(OykMacUiState* ui) {
    if (!ui || !ui->main_win) return;
    mc_paint_window(ui, ui->main_win);
    for (int i = 0; i < ui->tool_win_count; ++i) {
        McWinSlot* slot = &ui->tool_wins[i];
        if (!slot->win) continue;
        if (!slot->controls_valid) {
            mc_rebuild_slot_controls(ui, slot);
        }
        mc_paint_window(ui, slot->win);
    }
}

static void mc_on_theme_preview(const OykThemeConfig* pal, const char* active_name, void* ctx) {
    (void)active_name;
    OykMacUiState* ui = static_cast<OykMacUiState*>(ctx);
    if (!ui) return;
    if (pal) ui->active_theme = *pal;
    if (ui->in_test_mode) {
        mc_redraw(ui);
    } else {
        GrafPtr save_port = NULL;
        GetPort(&save_port);
        if (ui->main_win) {
            SetPort(ui->main_win);
            InvalRect(&ui->main_win->portRect);
        }
        for (int i = 0; i < ui->tool_win_count; ++i) {
            if (ui->tool_wins[i].win) {
                SetPort(ui->tool_wins[i].win);
                InvalRect(&ui->tool_wins[i].win->portRect);
            }
        }
        if (save_port) SetPort(save_port);
    }
}

static void mc_pick_file(OykMacUiState* ui) {
    if (ui->net->caps.has_std_file_7) {
        StandardFileReply reply;
        SFTypeList tl;
        tl[0] = 'TEXT';
        StandardGetFile(NULL, -1, tl, &reply);
        if (reply.sfGood) {
            mu_p2c(reply.sfFile.name, ui->status_msg, sizeof(ui->status_msg));
        }
    } else {
        SFReply reply;
        Point pt;
        pt.h = 80;
        pt.v = 80;
        SFTypeList tl;
        tl[0] = 'TEXT';
        SFGetFile(pt, "\pSelect File", NULL, -1, tl, NULL, &reply);
        if (reply.good) {
            mu_p2c(reply.fName, ui->status_msg, sizeof(ui->status_msg));
        }
    }
}

static void mc_sync_menus(const OykMacUiState* ui) {
    MenuHandle nm = GetMenuHandle(131);
    if (nm) {
        if (ui->node->accept_incoming()) {
            DisableItem(nm, 1);
            EnableItem(nm, 2);
            CheckItem(nm, 1, true);
            CheckItem(nm, 2, false);
        } else {
            EnableItem(nm, 1);
            DisableItem(nm, 2);
            CheckItem(nm, 1, false);
            CheckItem(nm, 2, true);
        }
        DisableItem(nm, 3);
        DisableItem(nm, 9);
        EnableItem(nm, 10);
    }
    MenuHandle wm = GetMenuHandle(132);
    if (wm) {
        while (CountMItems(wm) > 1) {
            DeleteMenuItem(wm, CountMItems(wm));
        }
        WindowPtr fw = FrontWindow();
        short item_idx = 1;
        CheckItem(wm, 1, (fw == ui->main_win));
        for (int i = 0; i < ui->tool_win_count; ++i) {
            const McWinSlot* sl = &ui->tool_wins[i];
            if (!sl->win || sl->is_blocking) continue;
            const char* wt = oyk_gui_screen_title(sl->canonical_id);
            static Str255 pwt;
            mu_c2p(wt ? wt : "Tool", pwt);
            InsertMenuItem(wm, pwt, item_idx);
            ++item_idx;
            CheckItem(wm, item_idx, (fw == sl->win));
        }
    }
}

static void mc_dispatch_action(OykMacUiState* ui, int action) {
    switch (action) {
        case OYK_ACT_ALLOW_INCOMING:
            ui->node->set_accept_incoming(1);
            if (!ui->in_test_mode && ui->main_win) {
                GrafPtr sp = NULL;
                GetPort(&sp);
                SetPort(ui->main_win);
                InvalRect(&ui->main_win->portRect);
                if (sp) SetPort(sp);
            }
            break;
        case OYK_ACT_DENY_INCOMING:
            ui->node->set_accept_incoming(0);
            if (!ui->in_test_mode && ui->main_win) {
                GrafPtr sp = NULL;
                GetPort(&sp);
                SetPort(ui->main_win);
                InvalRect(&ui->main_win->portRect);
                if (sp) SetPort(sp);
            }
            break;
        case OYK_ACT_LOCAL_TERM:
            mc_open_or_focus_screen(ui, OYK_SCR_TERMINAL);
            break;
        case OYK_ACT_FILES:
            mc_open_or_focus_screen(ui, OYK_SCR_FILES);
            break;
        case OYK_ACT_RIG:
            mc_open_or_focus_screen(ui, OYK_SCR_RIG);
            break;
        case OYK_ACT_SETTINGS:
            ui->draft_cfg = ui->node->config();
            ui->settings_tab = 0;
            mc_open_or_focus_screen(ui, OYK_SCR_SETTINGS);
            break;
        case OYK_ACT_BANS:
            mc_open_or_focus_screen(ui, OYK_SCR_BANS);
            break;
        case OYK_ACT_KICK:
            mc_open_or_focus_screen(ui, OYK_SCR_KICK);
            break;
        case OYK_ACT_BAN:
            mc_open_or_focus_screen(ui, OYK_SCR_BAN);
            break;
        case OYK_ACT_EXIT:
            if (ui->node->auto_learned_peer_count() > 0) {
                mc_open_or_focus_screen(ui, OYK_SCR_EXIT_PEERS);
            } else {
                ui->running = 0;
            }
            break;
        default:
            break;
    }
    mc_sync_menus(ui);
}

static void mc_handle_menu(OykMacUiState* ui, long choice) {
    if (choice == 0L) return;
    short mid = static_cast<short>((choice >> 16) & 0xFFFFL);
    short item = static_cast<short>(choice & 0xFFFFL);
    if (mid == 128) {
        if (item == 1) {
            mc_open_or_focus_screen(ui, OYK_SCR_ABOUT);
        } else {
            static Str255 da_name;
            GetMenuItemText(GetMenuHandle(128), item, da_name);
            OpenDeskAcc(da_name);
        }
    } else if (mid == 131) {
        const OykGuiMenuItem* mi = oyk_gui_node_menu_item_ex(item - 1, 1, 0);
        if (mi) mc_dispatch_action(ui, mi->action);
    } else if (mid == 132) {
        if (item == 1) {
            if (ui->main_win) SelectWindow(ui->main_win);
            mc_update_front_state(ui);
            mc_sync_menus(ui);
        } else {
            int target_idx = static_cast<int>(item - 2);
            int cur_idx = 0;
            for (int i = 0; i < ui->tool_win_count; ++i) {
                if (!ui->tool_wins[i].win || ui->tool_wins[i].is_blocking) continue;
                if (cur_idx == target_idx) {
                    SelectWindow(ui->tool_wins[i].win);
                    ui->modal_win = ui->tool_wins[i].win;
                    ui->active_screen = ui->tool_wins[i].screen_id;
                    mc_sync_menus(ui);
                    break;
                }
                ++cur_idx;
            }
        }
    } else if (mid == 133) {
        mc_open_or_focus_screen(ui, OYK_SCR_TERM_HELP);
    }
    HiliteMenu(0);
}

static void mc_seed_gallery_fixture(OykMacUiState* ui) {
    OykPortableNode* n = ui->node;
    char lbuf[112];
    n->log_message(OYK_LOG_INFO, "OYK NODE started on Classic Macintosh");
    sprintf(lbuf, "Driver: %s", ui->net->caps.backend_summary);
    n->log_message(OYK_LOG_INFO, lbuf);

    /* Simulate inbound SABM from R3MOTE-1 (matching 127.0.0.x netmask) for Heard & Connections */
    OykFrame rx_f;
    memset(&rx_f, 0, sizeof(rx_f));
    oyk_parse_callsign("N0CALL-7", &rx_f.dst);
    oyk_parse_callsign("R3MOTE-1", &rx_f.src);
    rx_f.control = 0x3FU; /* SABM+P */
    rx_f.has_pid = 0;
    n->on_rx_frame(0, &rx_f, 0x7F000002UL, 10093U, 0U);
    n->set_iface_status(0, 1, "UP");

    oyk_u32 sid = 0;
    OykCallsign rcall;
    int isloc = 0;
    char err_b[96];
    err_b[0] = '\0';
    n->open_local_terminal(0, "BBS", &sid, &rcall, &isloc, err_b, sizeof(err_b));
    n->ban_callsign("R3MOTE-9", 1UL, "Flooding", "7d", err_b, sizeof(err_b));

    /* Seed sample terminal session lines */
    mc_append_term_line(ui, "*** Connected to N0CALL-11 via local BBS");
    mc_append_term_line(ui, "Welcome to N0CALL-11 Packet BBS (YAPP-C enabled).");
    mc_append_term_line(ui, "Msg#  Date    From      Subject");
    mc_append_term_line(ui, "  104 Nov 26  R3MOTE-1  AXUDP link tests on System 6.0.8");
    mc_append_term_line(ui, "  105 Nov 26  N0CALL    Cross-port oyk_gui parity confirmed");
    mc_append_term_line(ui, "N0CALL-11> L");
    mu_copy(ui->term_input, sizeof(ui->term_input), "B");

    /* Seed sample files + wizard state for clear screenshots */
    oyk_gui_wiz_init(&ui->wiz, &n->config(), OYK_DRV_ALL);
    oyk_gui_wiz_select_driver(&ui->wiz, &n->config(), 2); /* kiss-serial */
    mu_copy(ui->wiz.draft.id, sizeof(ui->wiz.draft.id), "kiss0");
    mu_copy(ui->wiz.draft.device, sizeof(ui->wiz.draft.device), "Modem");
    ui->wiz.draft.baud = 9600UL;
}

static void mc_run_capture_tour(OykMacUiState* ui) {
    struct FlowCap {
        int scr;
        int tab;
        int wiz_step;
        const char* suffix;
    };
    static const FlowCap kFlows[26] = {
        { OYK_SCR_MAIN,          0, 0, "main"             },
        { OYK_SCR_MENU,          0, 0, "menu"             },
        { OYK_SCR_SETTINGS,      0, 0, "settings"         },
        { OYK_SCR_SETTINGS,      1, 0, "settings_bbs"     },
        { OYK_SCR_SETTINGS,      2, 0, "settings_chat"    },
        { OYK_SCR_SETTINGS,      3, 0, "settings_ifaces"  },
        { OYK_SCR_PEERS,         4, 0, "peers"            },
        { OYK_SCR_SETTINGS,      5, 0, "settings_rig"     },
        { OYK_SCR_SETTINGS,      6, 0, "settings_printer" },
        { OYK_SCR_ADD_IFACE,     0, 0, "add_iface_1"      },
        { OYK_SCR_ADD_IFACE,     0, 1, "add_iface_2"      },
        { OYK_SCR_ADD_IFACE,     0, 2, "add_iface_3"      },
        { OYK_SCR_ADD_IFACE,     0, 3, "add_iface_4"      },
        { OYK_SCR_EDIT_IFACE,    0, 0, "edit_iface"       },
        { OYK_SCR_EDIT_PEER,     0, 0, "edit_peer"        },
        { OYK_SCR_BANS,          0, 0, "bans"             },
        { OYK_SCR_KICK,          0, 0, "kick"             },
        { OYK_SCR_BAN,           0, 0, "ban"              },
        { OYK_SCR_EXIT_PEERS,    0, 0, "exit"             },
        { OYK_SCR_SETTINGS,      7, 0, "settings_theme"   },
        { OYK_SCR_TERMINAL,      0, 0, "terminal"         },
        { OYK_SCR_TERM_HELP,     0, 0, "terminal_help"    },
        { OYK_SCR_FILES,         0, 0, "files"            },
        { OYK_SCR_YAPP_UPLOAD,   0, 0, "yapp_upload"      },
        { OYK_SCR_YAPP_DOWNLOAD, 0, 0, "yapp_download"    },
        { OYK_SCR_ABOUT,         0, 0, "about"            }
    };

    ui->in_test_mode = 1;
    mc_seed_gallery_fixture(ui);
    for (int i = 0; i < 26; ++i) {
        if (ui->is_1bit && kFlows[i].scr == OYK_SCR_SETTINGS && kFlows[i].tab == 7) {
            continue;
        }
        char fname[48];
        sprintf(fname, "%s_%s.bmp",
                ui->has_color ? "mccl" : "mcbw",
                kFlows[i].suffix);
        mc_close_all_tool_wins(ui);
        if (kFlows[i].scr == OYK_SCR_MENU) {
            ui->active_screen = OYK_SCR_MAIN;
            ui->settings_tab = 0;
            mc_redraw(ui);
            mc_draw_native_menu_for_capture(ui, fname);
            continue;
        }
        ui->settings_tab = kFlows[i].tab;
        ui->wiz.step = kFlows[i].wiz_step;
        if (kFlows[i].scr != OYK_SCR_MAIN) {
            mc_open_or_focus_screen(ui, kFlows[i].scr);
        } else {
            ui->active_screen = OYK_SCR_MAIN;
        }
        mc_redraw(ui);
        oyk_mac_capture_screen_bmp(fname, ui->has_color);
    }
    mc_close_all_tool_wins(ui);
    oyk_mac_finish_test_and_shutdown(0);
}

static void mc_refresh_settings_if_open(OykMacUiState* ui) {
    McWinSlot* sslot = mc_find_slot_by_canonical(ui, OYK_SCR_SETTINGS);
    if (sslot) {
        mc_load_slot_buffers(ui, sslot->screen_id);
        mc_rebuild_slot_controls(ui, sslot);
    }
}

static void mc_apply_hit(OykMacUiState* ui, McWinSlot* src_slot, int kind, int arg) {
    if (!ui) return;
    ui->feedback[0] = '\0';
    if (kind == MC_HIT_SET_SCREEN) {
        if (src_slot && src_slot->screen_id == OYK_SCR_EXIT_PEERS) {
            mc_close_slot(ui, src_slot);
        }
        if (arg == OYK_SCR_ADD_IFACE) {
            oyk_gui_wiz_init(&ui->wiz, &ui->draft_cfg, OYK_DRV_ALL);
        }
        mc_open_or_focus_screen(ui, arg);
    } else if (kind == MC_HIT_CLOSE_MODAL) {
        if (src_slot) mc_close_slot(ui, src_slot);
    } else if (kind == MC_HIT_TAB) {
        if (ui->is_1bit && arg >= 7) return;
        ui->settings_tab = arg;
        if (src_slot) {
            src_slot->screen_id = OYK_SCR_SETTINGS;
            ui->active_screen = OYK_SCR_SETTINGS;
            mc_rebuild_slot_controls(ui, src_slot);
        }
    } else if (kind == MC_HIT_FIELD) {
        if (src_slot) {
            src_slot->focused_field = arg;
            if (!ui->in_test_mode && src_slot->win) {
                GrafPtr sp = NULL;
                GetPort(&sp);
                SetPort(src_slot->win);
                InvalRect(&src_slot->win->portRect);
                if (sp) SetPort(sp);
            }
        }
    } else if (kind == MC_HIT_DROPDOWN) {
        if (src_slot) {
            for (int hi = src_slot->hit_count - 1; hi >= 0; --hi) {
                if (src_slot->hits[hi].kind == MC_HIT_DROPDOWN &&
                    src_slot->hits[hi].arg == arg) {
                    mc_show_popup_menu(ui, src_slot, src_slot->hits[hi].rect, arg);
                    break;
                }
            }
        }
    } else if (kind == MC_HIT_CHECKBOX) {
        int new_val = mc_checkbox_toggle(ui, arg);
        if (src_slot) {
            for (int ri = 0; ri < src_slot->ctrl_count; ++ri) {
                if (src_slot->ctrl_kind[ri] == MC_HIT_CHECKBOX &&
                    src_slot->ctrl_arg[ri] == arg && src_slot->ctrls[ri]) {
                    SetControlValue(src_slot->ctrls[ri], new_val ? 1 : 0);
                }
            }
        }
    } else if (kind == MC_HIT_SAVE_SETTINGS) {
        mc_commit_slot_buffers(ui, OYK_SCR_SETTINGS);
        mc_persist_and_apply(ui);
        if (src_slot) mc_close_slot(ui, src_slot);
    } else if (kind == MC_HIT_SAVE_EDIT_IFACE) {
        mc_commit_slot_buffers(ui, OYK_SCR_EDIT_IFACE);
        if (oyk_gui_validate_iface_draft(&ui->draft_cfg, ui->sel_iface, &ui->edit_iface_draft,
                                         ui->feedback, sizeof(ui->feedback))) {
            if (ui->sel_iface >= 0 && ui->sel_iface < ui->draft_cfg.iface_count) {
                ui->draft_cfg.ifaces[ui->sel_iface] = ui->edit_iface_draft;
            }
            mc_persist_and_apply(ui);
            mc_refresh_settings_if_open(ui);
            if (src_slot) mc_close_slot(ui, src_slot);
        }
    } else if (kind == MC_HIT_SAVE_EDIT_PEER) {
        mc_commit_slot_buffers(ui, OYK_SCR_EDIT_PEER);
        if (oyk_gui_peer_commit(&ui->draft_cfg, ui->peer_edit_idx, &ui->edit_peer_draft,
                                ui->feedback, sizeof(ui->feedback))) {
            ui->sel_peer = (ui->peer_edit_idx < 0) ? (ui->draft_cfg.peer_count - 1) : ui->peer_edit_idx;
            mc_persist_and_apply(ui);
            mc_refresh_settings_if_open(ui);
            if (src_slot) mc_close_slot(ui, src_slot);
        }
    } else if (kind == MC_HIT_SEL_IFACE) {
        ui->sel_iface = arg;
        if (src_slot && src_slot->win && !ui->in_test_mode) {
            GrafPtr sp = NULL;
            GetPort(&sp);
            SetPort(src_slot->win);
            InvalRect(&src_slot->win->portRect);
            if (sp) SetPort(sp);
        }
    } else if (kind == MC_HIT_SEL_PEER) {
        ui->sel_peer = arg;
        if (src_slot && src_slot->win && !ui->in_test_mode) {
            GrafPtr sp = NULL;
            GetPort(&sp);
            SetPort(src_slot->win);
            InvalRect(&src_slot->win->portRect);
            if (sp) SetPort(sp);
        }
    } else if (kind == MC_HIT_SEL_BAN) {
        ui->sel_ban = arg;
        if (src_slot && src_slot->win && !ui->in_test_mode) {
            GrafPtr sp = NULL;
            GetPort(&sp);
            SetPort(src_slot->win);
            InvalRect(&src_slot->win->portRect);
            if (sp) SetPort(sp);
        }
    } else if (kind == MC_HIT_ADD_PEER) {
        ui->peer_edit_idx = -1;
        mc_open_or_focus_screen(ui, OYK_SCR_EDIT_PEER);
    } else if (kind == MC_HIT_EDIT_PEER) {
        if (ui->draft_cfg.peer_count > 0) {
            if (ui->sel_peer < 0 || ui->sel_peer >= ui->draft_cfg.peer_count) ui->sel_peer = 0;
            ui->peer_edit_idx = ui->sel_peer;
            mc_open_or_focus_screen(ui, OYK_SCR_EDIT_PEER);
        }
    } else if (kind == MC_HIT_DEL_PEER) {
        if (ui->sel_peer >= 0 && ui->sel_peer < ui->draft_cfg.peer_count) {
            for (int i = ui->sel_peer; i + 1 < ui->draft_cfg.peer_count; ++i) {
                ui->draft_cfg.peers[i] = ui->draft_cfg.peers[i + 1];
            }
            --ui->draft_cfg.peer_count;
            if (ui->sel_peer >= ui->draft_cfg.peer_count && ui->sel_peer > 0) --ui->sel_peer;
            mc_persist_and_apply(ui);
            if (src_slot) mc_rebuild_slot_controls(ui, src_slot);
        }
    } else if (kind == MC_HIT_DEL_IFACE) {
        if (ui->sel_iface >= 0 && ui->sel_iface < ui->draft_cfg.iface_count &&
            ui->draft_cfg.iface_count > 1) {
            for (int i = ui->sel_iface; i + 1 < ui->draft_cfg.iface_count; ++i) {
                ui->draft_cfg.ifaces[i] = ui->draft_cfg.ifaces[i + 1];
            }
            --ui->draft_cfg.iface_count;
            if (ui->sel_iface >= ui->draft_cfg.iface_count && ui->sel_iface > 0) --ui->sel_iface;
            mc_persist_and_apply(ui);
            if (src_slot) mc_rebuild_slot_controls(ui, src_slot);
        }
    } else if (kind == MC_HIT_UNBAN) {
        if (ui->sel_ban >= 0 && ui->sel_ban < ui->node->ban_count()) {
            const OykBanEntry& be = ui->node->ban_entry(ui->sel_ban);
            char uerr[64];
            ui->node->unban_callsign(be.key, uerr, sizeof(uerr));
            if (ui->sel_ban >= ui->node->ban_count() && ui->sel_ban > 0) --ui->sel_ban;
            if (src_slot) mc_rebuild_slot_controls(ui, src_slot);
        }
    } else if (kind == MC_HIT_KICK_BAN_COMMIT) {
        if (src_slot && ui->ed_kb_call[0]) {
            if (src_slot->screen_id == OYK_SCR_BAN) {
                ui->node->ban_callsign(ui->ed_kb_call, ui->kb_hard_ban ? 1UL : 0UL,
                                       ui->ed_kb_reason, ui->ed_kb_dur,
                                       ui->feedback, sizeof(ui->feedback));
            } else {
                ui->node->kick_callsign(ui->ed_kb_call, ui->ed_kb_reason,
                                        ui->feedback, sizeof(ui->feedback));
            }
            mc_close_slot(ui, src_slot);
            McWinSlot* bslot = mc_find_slot_by_canonical(ui, OYK_SCR_BANS);
            if (bslot) mc_rebuild_slot_controls(ui, bslot);
        }
    } else if (kind == MC_HIT_WIZ_DRIVER) {
        oyk_gui_wiz_select_driver(&ui->wiz, &ui->draft_cfg, arg);
        mc_load_slot_buffers(ui, OYK_SCR_ADD_IFACE);
        if (src_slot) {
            for (int ri = 0; ri < src_slot->ctrl_count; ++ri) {
                if (src_slot->ctrl_kind[ri] == MC_HIT_WIZ_DRIVER && src_slot->ctrls[ri]) {
                    SetControlValue(src_slot->ctrls[ri], (src_slot->ctrl_arg[ri] == arg) ? 1 : 0);
                }
            }
        }
    } else if (kind == MC_HIT_WIZ_NEXT) {
        mc_commit_slot_buffers(ui, OYK_SCR_ADD_IFACE);
        if (ui->wiz.step < 3) {
            if (!oyk_gui_wiz_advance(&ui->wiz, &ui->draft_cfg)) {
                mu_copy(ui->feedback, sizeof(ui->feedback), ui->wiz.error);
            }
            mc_load_slot_buffers(ui, OYK_SCR_ADD_IFACE);
            if (src_slot) mc_rebuild_slot_controls(ui, src_slot);
        } else {
            if (oyk_gui_wiz_commit(&ui->wiz, &ui->draft_cfg, ui->feedback, sizeof(ui->feedback))) {
                ui->sel_iface = ui->draft_cfg.iface_count - 1;
                mc_persist_and_apply(ui);
                mc_refresh_settings_if_open(ui);
                if (src_slot) mc_close_slot(ui, src_slot);
            } else if (src_slot && src_slot->win && !ui->in_test_mode) {
                GrafPtr sp = NULL;
                GetPort(&sp);
                SetPort(src_slot->win);
                InvalRect(&src_slot->win->portRect);
                if (sp) SetPort(sp);
            }
        }
    } else if (kind == MC_HIT_WIZ_BACK) {
        mc_commit_slot_buffers(ui, OYK_SCR_ADD_IFACE);
        oyk_gui_wiz_back(&ui->wiz);
        mc_load_slot_buffers(ui, OYK_SCR_ADD_IFACE);
        if (src_slot) mc_rebuild_slot_controls(ui, src_slot);
    } else if (kind == MC_HIT_TOGGLE_INCOMING) {
        int next_val = !ui->node->accept_incoming();
        ui->node->set_accept_incoming(next_val);
        ui->draft_cfg.accept_incoming = next_val;
        mc_sync_menus(ui);
        if (ui->main_win && !ui->in_test_mode) {
            GrafPtr sp = NULL;
            GetPort(&sp);
            SetPort(ui->main_win);
            InvalRect(&ui->main_win->portRect);
            if (sp) SetPort(sp);
        }
    } else if (kind == MC_HIT_FILE_UPLOAD) {
        mc_pick_file(ui);
    } else if (kind == MC_HIT_TERM_SEND) {
        if (ui->term_input[0]) {
            mc_append_term_line(ui, ui->term_input);
            ui->term_input[0] = '\0';
        }
        if (src_slot && src_slot->win && !ui->in_test_mode) {
            GrafPtr sp = NULL;
            GetPort(&sp);
            SetPort(src_slot->win);
            InvalRect(&src_slot->win->portRect);
            if (sp) SetPort(sp);
        }
    } else if (kind == MC_HIT_THEME_NEXT) {
        oyk_gui_theme_cycle(&ui->theme_ctrl, 1);
    } else if (kind == MC_HIT_THEME_PREV) {
        oyk_gui_theme_cycle(&ui->theme_ctrl, -1);
    } else if (kind == MC_HIT_THEME_APPLY) {
        mu_copy(ui->draft_cfg.theme_name, sizeof(ui->draft_cfg.theme_name),
                ui->theme_ctrl.active_name);
        mc_persist_and_apply(ui);
        mu_copy(ui->theme_ctrl.saved_name, sizeof(ui->theme_ctrl.saved_name),
                ui->theme_ctrl.active_name);
        ui->theme_ctrl.dirty = 0;
        if (src_slot) mc_close_slot(ui, src_slot);
    } else if (kind == MC_HIT_THEME_CANCEL) {
        oyk_gui_theme_revert(&ui->theme_ctrl);
        if (src_slot) mc_close_slot(ui, src_slot);
    } else if (kind == MC_HIT_QUIT_NOW) {
        ui->running = 0;
    }
    mc_sync_menus(ui);
}

int oyk_mac_ui_run(OykPortableNode* node, OykMacNetState* net, int ui_test_mode) {
    OykMacUiState* ui = new OykMacUiState();
    if (!ui) return 1;
    memset(ui, 0, sizeof(*ui));
    ui->node = node;
    ui->net = net;
    ui->running = 1;
    ui->active_screen = OYK_SCR_MAIN;
    ui->has_color = net->caps.has_color_qd;
    ui->in_test_mode = ui_test_mode ? 1 : 0;

    /* Switch Mac II to 8-bit 256-color Color QuickDraw when supported. */
    if (ui->has_color) {
        GDHandle gd = GetMainDevice();
        if (gd && (**gd).gdPMap && (**(**gd).gdPMap).pixelSize < 8) {
            if (HasDepth(gd, 8, 1 << gdDevType, 1)) {
                SetDepth(gd, 8, 1 << gdDevType, 1);
            }
        }
    }
    ui->is_1bit = ui->has_color ? 0 : 1;
    if (!ui->is_1bit) {
        GDHandle gd = GetMainDevice();
        if (gd && (**gd).gdPMap && (**(**gd).gdPMap).pixelSize <= 1) {
            ui->is_1bit = 1;
        }
    }

    ui->scr_w = static_cast<int>(qd.screenBits.bounds.right - qd.screenBits.bounds.left);
    ui->scr_h = static_cast<int>(qd.screenBits.bounds.bottom - qd.screenBits.bounds.top);
    if (ui->has_color) {
        GDHandle gd = GetMainDevice();
        if (gd) {
            ui->scr_w = static_cast<int>((**gd).gdRect.right - (**gd).gdRect.left);
            ui->scr_h = static_cast<int>((**gd).gdRect.bottom - (**gd).gdRect.top);
        }
    }

    Handle mbar = GetNewMBar(128);
    if (mbar) {
        SetMenuBar(mbar);
        AppendResMenu(GetMenuHandle(128), 'DRVR');
        DrawMenuBar();
    }

    Rect wrect;
    SetRect(&wrect, 6, 42, static_cast<short>(ui->scr_w - 6),
            static_cast<short>(ui->scr_h - 6));
    Str255 wtitle;
    mu_c2p(oyk_gui_screen_title(OYK_SCR_MAIN), wtitle);
    if (ui->has_color) {
        ui->main_win = NewCWindow(NULL, &wrect, wtitle, true, noGrowDocProc,
                                  reinterpret_cast<WindowPtr>(-1L), true, 0L);
    } else {
        ui->main_win = NewWindow(NULL, &wrect, wtitle, true, noGrowDocProc,
                                 reinterpret_cast<WindowPtr>(-1L), true, 0L);
    }
    if (!ui->main_win) {
        delete ui;
        return 1;
    }

    ui->draft_cfg = node->config();
    oyk_gui_wiz_init(&ui->wiz, &node->config(), OYK_DRV_ALL);
    OykThemeConfig os_pal;
    oyk_mac_query_os_native_theme(ui->main_win, ui->has_color, &os_pal);
    oyk_gui_theme_init(&ui->theme_ctrl, &ui->draft_cfg, 1, os_pal.is_dark_base);
    oyk_gui_theme_set_os_native(&ui->theme_ctrl, &os_pal);
    oyk_gui_theme_set_preview_cb(&ui->theme_ctrl, mc_on_theme_preview, ui);
    oyk_term_eol_init(&ui->term_eol, OYK_TERM_EOL_CR, 1);
    mc_sync_menus(ui);
    if (ui_test_mode) {
        mc_run_capture_tour(ui);
        mc_close_all_tool_wins(ui);
        DisposeWindow(ui->main_win);
        delete ui;
        return 0;
    }

    mc_paint_window(ui, ui->main_win);

    unsigned long next_tick = TickCount();
    while (ui->running) {
        EventRecord ev;
        Boolean got = false;
        if (net->caps.has_wait_next_event) {
            got = WaitNextEvent(everyEvent, &ev, 6L, NULL);
        } else {
            SystemTask();
            got = GetNextEvent(everyEvent, &ev);
        }

        if (got) {
            if (ev.what == mouseDown) {
                WindowPtr wp = NULL;
                short part = FindWindow(ev.where, &wp);
                if (part == inMenuBar) {
                    mc_handle_menu(ui, MenuSelect(ev.where));
                } else if (part == inSysWindow) {
                    SystemClick(&ev, wp);
                } else {
                    McWinSlot* blk = mc_find_blocking_slot(ui);
                    if (blk && wp != blk->win &&
                        (part == inContent || part == inDrag || part == inGoAway)) {
                        SysBeep(1);
                        SelectWindow(blk->win);
                    } else if (part == inGoAway) {
                        if (TrackGoAway(wp, ev.where)) {
                            McWinSlot* cl_slot = mc_find_slot_by_win(ui, wp);
                            if (cl_slot) {
                                mc_close_slot(ui, cl_slot);
                            } else if (wp == ui->main_win) {
                                ui->running = 0;
                            }
                        }
                    } else if (part == inDrag) {
                        Rect drag_r = qd.screenBits.bounds;
                        InsetRect(&drag_r, 4, 24);
                        DragWindow(wp, ev.where, &drag_r);
                    } else if (part == inContent) {
                        McWinSlot* cslot = mc_find_slot_by_win(ui, wp);
                        if (wp == ui->main_win || cslot != NULL) {
                            if (wp != FrontWindow()) {
                                SelectWindow(wp);
                                mc_update_front_state(ui);
                                mc_sync_menus(ui);
                            } else {
                                SetPort(wp);
                                Point pt = ev.where;
                                GlobalToLocal(&pt);
                                ControlHandle hit_ctl = NULL;
                                short cpart = cslot ? FindControl(pt, wp, &hit_ctl) : 0;
                                if (cpart != 0 && hit_ctl != NULL) {
                                    if (TrackControl(hit_ctl, pt, NULL) != 0) {
                                        long idx = GetControlReference(hit_ctl);
                                        if (idx >= 0 && idx < cslot->ctrl_count &&
                                            cslot->ctrls[idx] == hit_ctl) {
                                            mc_apply_hit(ui, cslot, cslot->ctrl_kind[idx],
                                                         cslot->ctrl_arg[idx]);
                                        }
                                    }
                                } else if (cslot) {
                                    for (int i = cslot->hit_count - 1; i >= 0; --i) {
                                        if (PtInRect(pt, &cslot->hits[i].rect)) {
                                            mc_apply_hit(ui, cslot, cslot->hits[i].kind,
                                                         cslot->hits[i].arg);
                                            break;
                                        }
                                    }
                                } else {
                                    for (int i = ui->main_hit_count - 1; i >= 0; --i) {
                                        if (PtInRect(pt, &ui->main_hits[i].rect)) {
                                            mc_apply_hit(ui, NULL, ui->main_hits[i].kind,
                                                         ui->main_hits[i].arg);
                                            break;
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            } else if (ev.what == keyDown || ev.what == autoKey) {
                char ch = static_cast<char>(ev.message & charCodeMask);
                if ((ev.modifiers & cmdKey) != 0) {
                    mc_handle_menu(ui, MenuKey(ch));
                } else if (ch == 0x1B) {
                    McWinSlot* fslot = mc_find_slot_by_win(ui, FrontWindow());
                    if (fslot) {
                        mc_close_slot(ui, fslot);
                    }
                } else {
                    McWinSlot* fslot = mc_find_slot_by_win(ui, FrontWindow());
                    if (fslot && fslot->screen_id == OYK_SCR_TERMINAL) {
                        if (ui->ctrl_a_pending) {
                            ui->ctrl_a_pending = 0;
                            int tcmd = oyk_term_decode_ctrl_a_cmd(static_cast<unsigned char>(ch));
                            if (tcmd == OYK_TCMD_CONSOLE) {
                                if (ui->main_win) SelectWindow(ui->main_win);
                                mc_update_front_state(ui);
                                mc_sync_menus(ui);
                            } else if (tcmd == OYK_TCMD_CYCLE_EOL) {
                                oyk_term_eol_cycle_mode(&ui->term_eol);
                            } else if (tcmd == OYK_TCMD_CLEAR) {
                                ui->term_line_count = 0;
                            } else if (tcmd == OYK_TCMD_HELP) {
                                mc_open_or_focus_screen(ui, OYK_SCR_TERM_HELP);
                            }
                        } else if (ch == 0x01) {
                            ui->ctrl_a_pending = 1;
                        } else if (ch == '\r' || ch == '\n') {
                            mc_append_term_line(ui, ui->term_input);
                            ui->term_input[0] = '\0';
                        } else if (ch == '\b' || ch == 0x7F) {
                            size_t tl = strlen(ui->term_input);
                            if (tl > 0) ui->term_input[tl - 1U] = '\0';
                        } else if (static_cast<unsigned char>(ch) >= 0x20U) {
                            size_t tl = strlen(ui->term_input);
                            if (tl + 1U < sizeof(ui->term_input)) {
                                ui->term_input[tl] = ch;
                                ui->term_input[tl + 1U] = '\0';
                            }
                        }
                        if (fslot->win) {
                            GrafPtr sp = NULL;
                            GetPort(&sp);
                            SetPort(fslot->win);
                            InvalRect(&fslot->win->portRect);
                            if (sp) SetPort(sp);
                        }
                    } else if (fslot && fslot->field_count > 0) {
                        if (ch == '\t') {
                            int cur_i = 0;
                            for (int fi = 0; fi < fslot->field_count; ++fi) {
                                if (fslot->fields[fi].field_id == fslot->focused_field) {
                                    cur_i = fi;
                                    break;
                                }
                            }
                            int next_i = (cur_i + 1) % fslot->field_count;
                            fslot->focused_field = fslot->fields[next_i].field_id;
                            if (fslot->win) {
                                GrafPtr sp = NULL;
                                GetPort(&sp);
                                SetPort(fslot->win);
                                InvalRect(&fslot->win->portRect);
                                if (sp) SetPort(sp);
                            }
                        } else if ((ch == '\r' || ch == '\n' || ch == 0x03) && fslot->has_def_btn) {
                            for (int hi = fslot->hit_count - 1; hi >= 0; --hi) {
                                if (fslot->hits[hi].rect.left == fslot->def_btn_rect.left &&
                                    fslot->hits[hi].rect.top == fslot->def_btn_rect.top) {
                                    mc_apply_hit(ui, fslot, fslot->hits[hi].kind, fslot->hits[hi].arg);
                                    break;
                                }
                            }
                        } else {
                            McFieldZone* af = NULL;
                            for (int fi = 0; fi < fslot->field_count; ++fi) {
                                if (fslot->fields[fi].field_id == fslot->focused_field) {
                                    af = &fslot->fields[fi];
                                    break;
                                }
                            }
                            if (!af) af = &fslot->fields[0];
                            if (af && oyk_gui_edit_key(af->buf, af->cap,
                                                       static_cast<unsigned char>(ch),
                                                       af->numeric_only)) {
                                if (fslot->win) {
                                    GrafPtr sp = NULL;
                                    GetPort(&sp);
                                    SetPort(fslot->win);
                                    InvalRect(&fslot->win->portRect);
                                    if (sp) SetPort(sp);
                                }
                            }
                        }
                    }
                }
            } else if (ev.what == updateEvt) {
                WindowPtr uwp = reinterpret_cast<WindowPtr>(ev.message);
                BeginUpdate(uwp);
                mc_paint_window(ui, uwp);
                EndUpdate(uwp);
            } else if (ev.what == activateEvt) {
                WindowPtr awp = reinterpret_cast<WindowPtr>(ev.message);
                int is_active = ((ev.modifiers & activeFlag) != 0) ? 1 : 0;
                McWinSlot* aslot = mc_find_slot_by_win(ui, awp);
                if (aslot) {
                    GrafPtr sp = NULL;
                    GetPort(&sp);
                    SetPort(awp);
                    for (int ci = 0; ci < aslot->ctrl_count; ++ci) {
                        if (aslot->ctrls[ci]) {
                            HiliteControl(aslot->ctrls[ci], is_active ? 0 : 255);
                        }
                    }
                    if (sp) SetPort(sp);
                }
                if (is_active) {
                    mc_update_front_state(ui);
                    mc_sync_menus(ui);
                }
            }
        }

        oyk_mac_net_poll(net);
        unsigned long now = TickCount();
        if (now - next_tick >= 60UL) {
            next_tick = now;
            node->tick();
        }
    }

    mc_close_all_tool_wins(ui);
    DisposeWindow(ui->main_win);
    delete ui;
    return 0;
}

void oyk_mac_ui_show_fatal(const char* msg) {
    Str255 ps;
    mu_c2p(msg ? msg : "Fatal error", ps);
    ParamText(ps, "\p", "\p", "\p");
    Alert(128, NULL);
}

int oyk_mac_ui_run_theme_preview_self_test(OykPortableNode* node,
                                           OykMacNetState* net,
                                           int* out_bg_changes,
                                           int* out_fg_changes) {
    if (!node || !net) return 0;
    OykMacUiState* ui = new OykMacUiState();
    if (!ui) return 0;
    memset(ui, 0, sizeof(*ui));
    ui->node = node;
    ui->net = net;
    ui->running = 1;
    ui->in_test_mode = 1;
    ui->active_screen = OYK_SCR_THEME;
    ui->has_color = net->caps.has_color_qd;
    ui->is_1bit = 0; /* Color-mode self-test exercises Tab 8 Theme preview explicitly */
    ui->scr_w = static_cast<int>(qd.screenBits.bounds.right - qd.screenBits.bounds.left);
    ui->scr_h = static_cast<int>(qd.screenBits.bounds.bottom - qd.screenBits.bounds.top);
    if (ui->has_color) {
        GDHandle gd = GetMainDevice();
        if (gd) {
            ui->scr_w = static_cast<int>((**gd).gdRect.right - (**gd).gdRect.left);
            ui->scr_h = static_cast<int>((**gd).gdRect.bottom - (**gd).gdRect.top);
        }
    }

    Rect wrect;
    SetRect(&wrect, 6, 42, static_cast<short>(ui->scr_w - 6),
            static_cast<short>(ui->scr_h - 6));
    if (ui->has_color) {
        ui->main_win = NewCWindow(NULL, &wrect, "\pOYK Theme Test", true, noGrowDocProc,
                                  reinterpret_cast<WindowPtr>(-1L), true, 0L);
    } else {
        ui->main_win = NewWindow(NULL, &wrect, "\pOYK Theme Test", true, noGrowDocProc,
                                 reinterpret_cast<WindowPtr>(-1L), true, 0L);
    }
    if (!ui->main_win) {
        delete ui;
        return 0;
    }

    ui->draft_cfg = node->config();
    OykThemeConfig os_pal;
    oyk_mac_query_os_native_theme(ui->main_win, ui->has_color, &os_pal);
    oyk_gui_theme_init(&ui->theme_ctrl, &ui->draft_cfg, 1, os_pal.is_dark_base);
    oyk_gui_theme_set_os_native(&ui->theme_ctrl, &os_pal);
    oyk_gui_theme_set_preview_cb(&ui->theme_ctrl, mc_on_theme_preview, ui);
    mc_open_or_focus_screen(ui, OYK_SCR_THEME);
    mc_redraw(ui);

    int ok = 1;
    if (strcmp(ui->theme_ctrl.active_name, "native") != 0) ok = 0;

    int bg_changes = 0;
    int fg_changes = 0;
    oyk_u32 prev_cbg = ui->last_console_bg;
    oyk_u32 prev_mbg = ui->last_modal_bg;
    int prev_cdraw = ui->console_draw_count;
    int prev_mdraw = ui->modal_draw_count;
    RGBColor prev_cpx = {0, 0, 0};
    RGBColor prev_mpx = {0, 0, 0};
    if (ui->has_color) {
        SetPort(ui->main_win);
        GetCPixel(12, 12, &prev_cpx);
        SetPort(ui->modal_win ? ui->modal_win : ui->main_win);
        GetCPixel(20, 20, &prev_mpx);
    }

    const char* seq[4] = { "dark", "light", NULL, "native" };
    char terr[64];
    for (int i = 0; i < 4; ++i) {
        if (seq[i]) {
            oyk_gui_theme_select(&ui->theme_ctrl, seq[i]);
        } else {
            oyk_gui_theme_set_role_rgb(&ui->theme_ctrl, OYK_TR_BG, 0x334455UL,
                                       terr, sizeof(terr));
        }
        if (ui->console_draw_count > prev_cdraw && ui->last_console_bg != prev_cbg) {
            if (ui->has_color) {
                RGBColor cur_cpx;
                SetPort(ui->main_win);
                GetCPixel(12, 12, &cur_cpx);
                if (memcmp(&cur_cpx, &prev_cpx, sizeof(RGBColor)) != 0) ++bg_changes;
                prev_cpx = cur_cpx;
            } else {
                ++bg_changes;
            }
        }
        if (ui->modal_draw_count > prev_mdraw && ui->last_modal_bg != prev_mbg) {
            if (ui->has_color) {
                RGBColor cur_mpx;
                SetPort(ui->modal_win ? ui->modal_win : ui->main_win);
                GetCPixel(20, 20, &cur_mpx);
                if (memcmp(&cur_mpx, &prev_mpx, sizeof(RGBColor)) != 0) ++fg_changes;
                prev_mpx = cur_mpx;
            } else {
                ++fg_changes;
            }
        }
        prev_cbg = ui->last_console_bg;
        prev_mbg = ui->last_modal_bg;
        prev_cdraw = ui->console_draw_count;
        prev_mdraw = ui->modal_draw_count;
    }

    /* Switch to light then revert via Cancel path back to native */
    oyk_gui_theme_select(&ui->theme_ctrl, "light");
    oyk_gui_theme_revert(&ui->theme_ctrl);
    if (strcmp(ui->theme_ctrl.active_name, "native") != 0 ||
        ui->last_console_bg != os_pal.colors[OYK_TR_BG] ||
        ui->last_modal_bg != os_pal.colors[OYK_TR_BG]) {
        ok = 0;
    }

    if (out_bg_changes) *out_bg_changes = bg_changes;
    if (out_fg_changes) *out_fg_changes = fg_changes;
    if (bg_changes < 4 || fg_changes < 4) ok = 0;

    mc_close_all_tool_wins(ui);
    DisposeWindow(ui->main_win);
    delete ui;
    return ok;
}

int oyk_mac_ui_run_multiwindow_self_test(OykPortableNode* node,
                                         OykMacNetState* net) {
    if (!node || !net) return 0;
    OykMacUiState* ui = new OykMacUiState();
    if (!ui) return 0;
    memset(ui, 0, sizeof(*ui));
    ui->node = node;
    ui->net = net;
    ui->running = 1;
    ui->in_test_mode = 1;
    ui->has_color = net->caps.has_color_qd;
    ui->is_1bit = 0; /* Color-mode self-test exercises Tab 8 Theme preview explicitly */
    ui->scr_w = static_cast<int>(qd.screenBits.bounds.right - qd.screenBits.bounds.left);
    ui->scr_h = static_cast<int>(qd.screenBits.bounds.bottom - qd.screenBits.bounds.top);
    if (ui->has_color) {
        GDHandle gd = GetMainDevice();
        if (gd) {
            ui->scr_w = static_cast<int>((**gd).gdRect.right - (**gd).gdRect.left);
            ui->scr_h = static_cast<int>((**gd).gdRect.bottom - (**gd).gdRect.top);
        }
    }

    if (!GetMenuHandle(132)) {
        Handle mbar = GetNewMBar(128);
        if (mbar) {
            SetMenuBar(mbar);
        }
    }

    Rect wrect;
    SetRect(&wrect, 6, 42, static_cast<short>(ui->scr_w - 6),
            static_cast<short>(ui->scr_h - 6));
    if (ui->has_color) {
        ui->main_win = NewCWindow(NULL, &wrect, "\pOYK MW Test", true, noGrowDocProc,
                                  reinterpret_cast<WindowPtr>(-1L), true, 0L);
    } else {
        ui->main_win = NewWindow(NULL, &wrect, "\pOYK MW Test", true, noGrowDocProc,
                                 reinterpret_cast<WindowPtr>(-1L), true, 0L);
    }
    if (!ui->main_win) {
        delete ui;
        return 0;
    }

    ui->draft_cfg = node->config();
    OykThemeConfig os_pal;
    oyk_mac_query_os_native_theme(ui->main_win, ui->has_color, &os_pal);
    oyk_gui_theme_init(&ui->theme_ctrl, &ui->draft_cfg, 1, os_pal.is_dark_base);
    oyk_gui_theme_set_os_native(&ui->theme_ctrl, &os_pal);

    McWinSlot* s_set = mc_open_or_focus_screen(ui, OYK_SCR_SETTINGS);
    McWinSlot* s_trm = mc_open_or_focus_screen(ui, OYK_SCR_TERMINAL);
    McWinSlot* s_abt = mc_open_or_focus_screen(ui, OYK_SCR_ABOUT);

    int ok = 1;
    if (ui->tool_win_count != 3 || !s_set || !s_trm || !s_abt) ok = 0;
    if (!s_set || !s_trm || !s_abt ||
        s_set->win == NULL || s_trm->win == NULL || s_abt->win == NULL ||
        s_set->win == s_trm->win || s_set->win == s_abt->win || s_trm->win == s_abt->win) {
        ok = 0;
    }
    MenuHandle wm = GetMenuHandle(132);
    if (wm && CountMItems(wm) != 4) ok = 0;

    if (s_set && s_set->win && s_set->ctrl_count > 0 && s_set->ctrls[0]) {
        ControlHandle orig_ctl = s_set->ctrls[0];
        GrafPtr sp = NULL;
        GetPort(&sp);

        /* Simulate BeginUpdate / paint / EndUpdate on Settings and Console windows */
        SetPort(s_set->win);
        InvalRect(&s_set->win->portRect);
        BeginUpdate(s_set->win);
        mc_paint_window(ui, s_set->win);
        EndUpdate(s_set->win);
        if (!EmptyRgn(reinterpret_cast<WindowPeek>(s_set->win)->updateRgn)) ok = 0;
        if (s_set->ctrls[0] != orig_ctl) ok = 0;

        SetPort(ui->main_win);
        InvalRect(&ui->main_win->portRect);
        BeginUpdate(ui->main_win);
        mc_paint_window(ui, ui->main_win);
        EndUpdate(ui->main_win);
        if (!EmptyRgn(reinterpret_cast<WindowPeek>(ui->main_win)->updateRgn)) ok = 0;

        if (sp) SetPort(sp);
    } else {
        ok = 0;
    }

    SelectWindow(ui->main_win);
    mc_update_front_state(ui);
    if (ui->tool_win_count != 3) ok = 0;

    mc_close_all_tool_wins(ui);
    DisposeWindow(ui->main_win);
    delete ui;
    return ok;
}

int oyk_mac_ui_run_interactive_self_test(OykPortableNode* node,
                                         OykMacNetState* net) {
    if (!node || !net) return 0;
    OykMacUiState* ui = new OykMacUiState();
    OykConfig* saved_cfg = new OykConfig();
    if (!ui || !saved_cfg) {
        if (ui) delete ui;
        if (saved_cfg) delete saved_cfg;
        return 0;
    }
    memset(ui, 0, sizeof(*ui));
    *saved_cfg = node->config();
    ui->node = node;
    ui->net = net;
    ui->running = 1;
    ui->in_test_mode = 1;
    ui->has_color = net->caps.has_color_qd;
    ui->is_1bit = ui->has_color ? 0 : 1;
    if (!ui->is_1bit) {
        GDHandle gd = GetMainDevice();
        if (gd && (**gd).gdPMap && (**(**gd).gdPMap).pixelSize <= 1) {
            ui->is_1bit = 1;
        }
    }
    ui->scr_w = static_cast<int>(qd.screenBits.bounds.right - qd.screenBits.bounds.left);
    ui->scr_h = static_cast<int>(qd.screenBits.bounds.bottom - qd.screenBits.bounds.top);
    if (!GetMenuHandle(133)) {
        Handle mbar = GetNewMBar(128);
        if (mbar) SetMenuBar(mbar);
    }

    Rect wrect;
    SetRect(&wrect, 6, 42, static_cast<short>(ui->scr_w - 6), static_cast<short>(ui->scr_h - 6));
    ui->main_win = NewWindow(NULL, &wrect, "\pOYK Int Test", true, noGrowDocProc,
                             reinterpret_cast<WindowPtr>(-1L), true, 0L);
    if (!ui->main_win) {
        delete saved_cfg;
        delete ui;
        return 0;
    }

    int ok = 1;
    ui->draft_cfg = *saved_cfg;
    OykThemeConfig os_pal;
    oyk_mac_query_os_native_theme(ui->main_win, ui->has_color, &os_pal);
    oyk_gui_theme_init(&ui->theme_ctrl, &ui->draft_cfg, 1, os_pal.is_dark_base);
    oyk_gui_theme_set_os_native(&ui->theme_ctrl, &os_pal);

    /* 1. 1-bit hides Theme tab (7 tabs, no Tab 7 hit zone) */
    ui->is_1bit = 1;
    McWinSlot* s_set = mc_open_or_focus_screen(ui, OYK_SCR_SETTINGS);
    if (!s_set) ok = 0;
    int tab_cnt = 0;
    int has_tab7 = 0;
    ControlHandle inc_cb = NULL;
    if (s_set) {
        for (int i = 0; i < s_set->hit_count; ++i) {
            if (s_set->hits[i].kind == MC_HIT_TAB) {
                ++tab_cnt;
                if (s_set->hits[i].arg == 7) has_tab7 = 1;
            }
        }
        for (int ci = 0; ci < s_set->ctrl_count; ++ci) {
            if (s_set->ctrl_kind[ci] == MC_HIT_CHECKBOX && s_set->ctrl_arg[ci] == MC_CB_NODE_INCOMING) {
                inc_cb = s_set->ctrls[ci];
            }
        }
    }
    if (tab_cnt != 7 || has_tab7 != 0 || inc_cb == NULL) ok = 0;

    /* 2. Checkbox state sync & deferred apply until Save */
    int orig_in = ui->draft_cfg.accept_incoming ? 1 : 0;
    if (inc_cb && GetControlValue(inc_cb) != orig_in) ok = 0;
    mc_apply_hit(ui, s_set, MC_HIT_CHECKBOX, MC_CB_NODE_INCOMING);
    if (ui->draft_cfg.accept_incoming == orig_in) ok = 0;
    if (inc_cb && GetControlValue(inc_cb) != (ui->draft_cfg.accept_incoming ? 1 : 0)) ok = 0;
    if (node->config().accept_incoming != orig_in) ok = 0; /* Not committed before Save */

    /* 3. Field focus + typing + Learned Policy dropdown + Save */
    mc_apply_hit(ui, s_set, MC_HIT_FIELD, 1); /* Node Callsign */
    if (!s_set || s_set->focused_field != 1) ok = 0;
    oyk_gui_edit_key(ui->ed_callsign, sizeof(ui->ed_callsign), 0x15, 0);
    const char* ncall = "K9MAC-5";
    for (int k = 0; ncall[k]; ++k) {
        oyk_gui_edit_key(ui->ed_callsign, sizeof(ui->ed_callsign), ncall[k], 0);
    }
    mc_apply_dropdown_choice(ui, s_set, MC_DD_NODE_LEARNED, 3); /* both = 4 */
    if (ui->draft_cfg.learned_peer_policy != OYK_LEARN_BOTH) ok = 0;
    mc_apply_hit(ui, s_set, MC_HIT_SAVE_SETTINGS, 0);
    if (node->config().callsign.ssid != 5 || strcmp(node->config().callsign.base, "K9MAC") != 0 ||
        node->config().learned_peer_policy != OYK_LEARN_BOTH ||
        node->config().accept_incoming == orig_in) {
        ok = 0;
    }

    /* 4. Add Interface Wizard Finish commits new interface */
    int orig_ifaces = ui->draft_cfg.iface_count;
    mc_apply_hit(ui, NULL, MC_HIT_SET_SCREEN, OYK_SCR_ADD_IFACE);
    McWinSlot* s_wiz = mc_find_slot_by_canonical(ui, OYK_SCR_ADD_IFACE);
    if (!s_wiz) ok = 0;
    mc_apply_hit(ui, s_wiz, MC_HIT_WIZ_DRIVER, 4); /* telnet */
    mc_apply_hit(ui, s_wiz, MC_HIT_WIZ_NEXT, 0);   /* step 1 -> 2 */
    mc_apply_hit(ui, s_wiz, MC_HIT_WIZ_NEXT, 0);   /* step 2 -> 3 */
    mc_apply_dropdown_choice(ui, s_wiz, MC_DD_WIZ_LEARNED, 1); /* none */
    mc_apply_hit(ui, s_wiz, MC_HIT_WIZ_NEXT, 0);   /* step 3 -> 4 (Review) */
    mc_apply_hit(ui, s_wiz, MC_HIT_WIZ_NEXT, 0);   /* Finish */
    if (ui->draft_cfg.iface_count != orig_ifaces + 1 ||
        node->config().iface_count != orig_ifaces + 1) {
        ok = 0;
    }

    /* 5. Peers tab Add Peer commits new peer */
    int orig_peers = ui->draft_cfg.peer_count;
    mc_apply_hit(ui, NULL, MC_HIT_ADD_PEER, 0);
    McWinSlot* s_peer = mc_find_slot_by_canonical(ui, OYK_SCR_EDIT_PEER);
    if (!s_peer) ok = 0;
    strcpy(ui->edit_peer_draft.id, "macpeer");
    strcpy(ui->edit_peer_draft.callsign, "W6TST-9");
    strcpy(ui->edit_peer_draft.host, "127.0.0.9");
    mc_apply_hit(ui, s_peer, MC_HIT_SAVE_EDIT_PEER, 0);
    if (ui->draft_cfg.peer_count != orig_peers + 1 ||
        node->config().peer_count != orig_peers + 1) {
        ok = 0;
    }

    /* 6. Help menu opens Terminal Hotkey Help, Apple menu opens About, Terminal has no Help btn */
    mc_handle_menu(ui, (133L << 16) | 1L);
    if (!mc_find_slot_by_canonical(ui, OYK_SCR_TERM_HELP)) ok = 0;
    mc_handle_menu(ui, (128L << 16) | 1L);
    if (!mc_find_slot_by_canonical(ui, OYK_SCR_ABOUT)) ok = 0;
    McWinSlot* s_term = mc_open_or_focus_screen(ui, OYK_SCR_TERMINAL);
    if (!s_term || s_term->ctrl_count != 2) ok = 0;
    if (s_term) {
        for (int ci = 0; ci < s_term->ctrl_count; ++ci) {
            if (s_term->ctrl_kind[ci] == MC_HIT_CLOSE_MODAL || s_term->ctrl_kind[ci] == MC_HIT_TERM_SEND) continue;
            ok = 0; /* Only Send and Close buttons should exist on Terminal */
        }
    }

    /* Restore original node config */
    static OykConfigApplyResult rres;
    node->apply_config(saved_cfg, 0, &rres);
    mc_close_all_tool_wins(ui);
    DisposeWindow(ui->main_win);
    delete saved_cfg;
    delete ui;
    return ok;
}
