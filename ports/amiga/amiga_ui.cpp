/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

#include "amiga_ui.hpp"
#include "amiga_capture.hpp"
#include "oyk_logo_data.hpp"
#include "oyk_meta.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __AMIGA__
#include <exec/execbase.h>
#include <exec/libraries.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/gfx.h>
#include <graphics/rastport.h>
#include <graphics/view.h>
#include <libraries/gadtools.h>
#include <utility/tagitem.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/gadtools.h>
extern struct ExecBase* SysBase;
#endif

static void am_copy(char* dst, size_t cap, const char* src) {
    if (!dst || cap == 0U) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1U;
    if (n > 0U) memcpy(dst, src, n);
    dst[n] = '\0';
}

struct AmHitZone {
    int x;
    int y;
    int w;
    int h;
    int action;
};

enum AmFieldId {
    AMF_NONE = -1,
    AMF_CALLSIGN = 0,
    AMF_ALIAS,
    AMF_TERM_SSID,
    AMF_BBS_SSID,
    AMF_BBS_MAIL_DIR,
    AMF_BBS_FILES_DIR,
    AMF_CHAT_SSID,
    AMF_CHAT_TOPIC,
    AMF_RIG_HOST,
    AMF_RIG_PORT,
    AMF_RIG_POLL,
    AMF_PRN_DEV,
    AMF_PRN_BAUD,
    AMF_WIZ_ID,
    AMF_WIZ_DESC,
    AMF_WIZ_DEV,
    AMF_WIZ_BAUD,
    AMF_WIZ_HOST,
    AMF_WIZ_PORT,
    AMF_WIZ_MASK,
    AMF_EDIT_HOST,
    AMF_EDIT_PORT,
    AMF_EDIT_MASK,
    AMF_EDIT_DEV,
    AMF_EDIT_BAUD,
    AMF_PEER_ID,
    AMF_PEER_CALL,
    AMF_PEER_EP,
    AMF_KB_CALL,
    AMF_KB_REASON,
    AMF_KB_DUR,
    AMF_TERM_INPUT
};

struct OykAmigaUiState {
    OykPortableNode*   node;
    OykAmigaNetState*  net;
    int                exec_ver;
    int                has_gadtools;
    int                is_private_screen;
    int                locked_to_native;
    int                scr_w;
    int                scr_h;
    int                cli_x;
    int                cli_y;
    int                cli_w;
    int                cli_h;
    int                scr_depth;
    int                scr_colors;
    int                active_screen;
    int                modal_scr;
    int                settings_tab;
    int                sel_iface;
    int                sel_peer;
    int                sel_conn;
    int                sel_ban;
    int                running;
    int                hit_count;
    AmHitZone          hits[64];
    OykConfig          draft_cfg;
    OykIfaceConfig     draft_iface;
    OykPeerConfig      draft_peer;
    int                peer_is_add;
    OykGuiAddIfaceWizard wiz;
    OykGuiThemeCtrl    theme_ctrl;
    OykThemeConfig     os_native_pal;
    OykThemeConfig     active_theme;
    int                focus_field;
    int                dd_open;
    int                dd_kind;
    int                dd_x;
    int                dd_y;
    int                dd_w;
    int                dd_sel;
    char               callsign_str[16];
    char               alias_str[16];
    char               term_ssid_str[8];
    char               bbs_ssid_str[8];
    char               chat_ssid_str[8];
    char               rig_port_str[8];
    char               rig_poll_str[8];
    char               prn_baud_str[16];
    char               wiz_port_str[8];
    char               wiz_baud_str[16];
    char               edit_port_str[8];
    char               edit_baud_str[16];
    char               peer_ep_str[80];
    char               kb_call[16];
    char               kb_reason[48];
    char               kb_dur[16];
    int                kb_hard;
    int                kb_sel;
    int                kb_no_auto;
    char               term_input[64];
    char               err_msg[96];
    int                console_draw_count;
    int                modal_draw_count;
    oyk_u32            last_console_bg;
    oyk_u32            last_modal_bg;
    int                pen_bg;
    int                pen_fg;
    int                pen_shine;
    int                pen_shadow;
    int                pen_panel;
    int                pen_accent;
    int                pen_accent_fg;
    int                pen_status_bg;
    int                pen_status_fg;
    char               modal_title[64];
#ifdef __AMIGA__
    struct Screen*     scr;
    struct Screen*     owned_scr;
    struct Window*     win;
    struct RastPort*   rp;
    struct Window*     modal_win;
    struct RastPort*   modal_rp;
    APTR               vi;
    struct Menu*       menu_strip;
    int                menu_is_gadtools;
    struct Library*    gt_lib;
#endif
};

#ifdef __AMIGA__
static struct NewMenu s_am_newmenu[24];
static char s_am_item_labels[18][36];
static struct Menu s_am_ks13_menus[3];
static struct MenuItem s_am_ks13_items[18];
static struct IntuiText s_am_ks13_texts[18];

static void am_install_menus(OykAmigaUiState* ui) {
    if (!ui || !ui->win || ui->menu_strip) return;
    const int n_cnt = oyk_gui_node_menu_count_ex(1, 0);
    const int h_cnt = oyk_gui_help_menu_count(1);
    if (ui->has_gadtools && ui->gt_lib && ui->scr) {
        ui->vi = GetVisualInfoA(ui->scr, NULL);
        if (ui->vi) {
            memset(s_am_newmenu, 0, sizeof(s_am_newmenu));
            int idx = 0;
            int lbl_idx = 0;
            s_am_newmenu[idx].nm_Type = NM_TITLE;
            s_am_newmenu[idx].nm_Label = const_cast<STRPTR>("Node");
            ++idx;
            for (int i = 0; i < n_cnt && i < 11 && idx < 15; ++i) {
                const OykGuiMenuItem* mi = oyk_gui_node_menu_item_ex(i, 1, 0);
                if (!mi) continue;
                s_am_newmenu[idx].nm_Type = NM_ITEM;
                if (mi->is_separator) {
                    s_am_newmenu[idx].nm_Label = NM_BARLABEL;
                } else {
                    am_copy(s_am_item_labels[lbl_idx], sizeof(s_am_item_labels[lbl_idx]), mi->label);
                    s_am_newmenu[idx].nm_Label = reinterpret_cast<STRPTR>(s_am_item_labels[lbl_idx]);
                    ++lbl_idx;
                }
                s_am_newmenu[idx].nm_UserData = reinterpret_cast<APTR>(static_cast<LONG>(mi->action));
                ++idx;
            }
            s_am_newmenu[idx].nm_Type = NM_TITLE;
            s_am_newmenu[idx].nm_Label = const_cast<STRPTR>("Window");
            ++idx;
            s_am_newmenu[idx].nm_Type = NM_ITEM;
            s_am_newmenu[idx].nm_Label = const_cast<STRPTR>("Operator Console");
            s_am_newmenu[idx].nm_UserData = reinterpret_cast<APTR>(static_cast<LONG>(OYK_ACT_WIN_BASE));
            ++idx;
            s_am_newmenu[idx].nm_Type = NM_TITLE;
            s_am_newmenu[idx].nm_Label = const_cast<STRPTR>("Help");
            ++idx;
            for (int h = 0; h < h_cnt && idx < 23; ++h) {
                const OykGuiMenuItem* hi = oyk_gui_help_menu_item(h, 1);
                if (!hi) continue;
                s_am_newmenu[idx].nm_Type = NM_ITEM;
                if (hi->is_separator) {
                    s_am_newmenu[idx].nm_Label = NM_BARLABEL;
                } else {
                    am_copy(s_am_item_labels[lbl_idx], sizeof(s_am_item_labels[lbl_idx]), hi->label);
                    s_am_newmenu[idx].nm_Label = reinterpret_cast<STRPTR>(s_am_item_labels[lbl_idx]);
                    ++lbl_idx;
                }
                s_am_newmenu[idx].nm_UserData = reinterpret_cast<APTR>(static_cast<LONG>(hi->action));
                ++idx;
            }
            s_am_newmenu[idx].nm_Type = NM_END;

            struct Menu* m = CreateMenusA(s_am_newmenu, NULL);
            if (m) {
                if (LayoutMenusA(m, ui->vi, NULL)) {
                    SetMenuStrip(ui->win, m);
                    ui->menu_strip = m;
                    ui->menu_is_gadtools = 1;
                    return;
                }
                FreeMenus(m);
            }
        }
        if (ui->vi) {
            FreeVisualInfo(ui->vi);
            ui->vi = NULL;
        }
    }

    /* Kickstart 1.3 fallback native Intuition MenuStrip */
    memset(s_am_ks13_menus, 0, sizeof(s_am_ks13_menus));
    memset(s_am_ks13_items, 0, sizeof(s_am_ks13_items));
    memset(s_am_ks13_texts, 0, sizeof(s_am_ks13_texts));
    for (int i = 0; i < n_cnt && i < 11; ++i) {
        const OykGuiMenuItem* mi = oyk_gui_node_menu_item_ex(i, 1, 0);
        am_copy(s_am_item_labels[i], sizeof(s_am_item_labels[i]),
                (mi && !mi->is_separator) ? mi->label : "------------------------");
        s_am_ks13_texts[i].FrontPen = 0;
        s_am_ks13_texts[i].BackPen = 1;
        s_am_ks13_texts[i].DrawMode = JAM1;
        s_am_ks13_texts[i].IText = s_am_item_labels[i];
        s_am_ks13_items[i].NextItem = (i + 1 < n_cnt && i + 1 < 11) ? &s_am_ks13_items[i + 1] : NULL;
        s_am_ks13_items[i].TopEdge = static_cast<WORD>(i * 10);
        s_am_ks13_items[i].Width = 224;
        s_am_ks13_items[i].Height = 10;
        s_am_ks13_items[i].Flags = ITEMTEXT | HIGHCOMP | ((mi && mi->is_separator) ? 0 : ITEMENABLED);
        s_am_ks13_items[i].ItemFill = reinterpret_cast<APTR>(&s_am_ks13_texts[i]);
    }
    s_am_ks13_texts[11].FrontPen = 0;
    s_am_ks13_texts[11].BackPen = 1;
    s_am_ks13_texts[11].DrawMode = JAM1;
    s_am_ks13_texts[11].IText = const_cast<char*>("Operator Console");
    s_am_ks13_items[11].Width = 152;
    s_am_ks13_items[11].Height = 10;
    s_am_ks13_items[11].Flags = ITEMTEXT | ITEMENABLED | HIGHCOMP;
    s_am_ks13_items[11].ItemFill = reinterpret_cast<APTR>(&s_am_ks13_texts[11]);

    for (int h = 0; h < h_cnt && h < 4; ++h) {
        const OykGuiMenuItem* hi = oyk_gui_help_menu_item(h, 1);
        int slot = 12 + h;
        am_copy(s_am_item_labels[slot], sizeof(s_am_item_labels[slot]),
                (hi && !hi->is_separator) ? hi->label : "------------------------");
        s_am_ks13_texts[slot].FrontPen = 0;
        s_am_ks13_texts[slot].BackPen = 1;
        s_am_ks13_texts[slot].DrawMode = JAM1;
        s_am_ks13_texts[slot].IText = s_am_item_labels[slot];
        s_am_ks13_items[slot].NextItem = (h + 1 < h_cnt && h + 1 < 4) ? &s_am_ks13_items[slot + 1] : NULL;
        s_am_ks13_items[slot].TopEdge = static_cast<WORD>(h * 10);
        s_am_ks13_items[slot].Width = 224;
        s_am_ks13_items[slot].Height = 10;
        s_am_ks13_items[slot].Flags = ITEMTEXT | HIGHCOMP | ((hi && hi->is_separator) ? 0 : ITEMENABLED);
        s_am_ks13_items[slot].ItemFill = reinterpret_cast<APTR>(&s_am_ks13_texts[slot]);
    }

    s_am_ks13_menus[0].NextMenu = &s_am_ks13_menus[1];
    s_am_ks13_menus[0].LeftEdge = 4;
    s_am_ks13_menus[0].Width = 52;
    s_am_ks13_menus[0].Height = 10;
    s_am_ks13_menus[0].Flags = MENUENABLED;
    s_am_ks13_menus[0].MenuName = "Node";
    s_am_ks13_menus[0].FirstItem = &s_am_ks13_items[0];

    s_am_ks13_menus[1].NextMenu = &s_am_ks13_menus[2];
    s_am_ks13_menus[1].LeftEdge = 64;
    s_am_ks13_menus[1].Width = 64;
    s_am_ks13_menus[1].Height = 10;
    s_am_ks13_menus[1].Flags = MENUENABLED;
    s_am_ks13_menus[1].MenuName = "Window";
    s_am_ks13_menus[1].FirstItem = &s_am_ks13_items[11];

    s_am_ks13_menus[2].LeftEdge = 136;
    s_am_ks13_menus[2].Width = 52;
    s_am_ks13_menus[2].Height = 10;
    s_am_ks13_menus[2].Flags = MENUENABLED;
    s_am_ks13_menus[2].MenuName = "Help";
    s_am_ks13_menus[2].FirstItem = &s_am_ks13_items[12];

    SetMenuStrip(ui->win, &s_am_ks13_menus[0]);
    ui->menu_strip = &s_am_ks13_menus[0];
    ui->menu_is_gadtools = 0;
}

static void am_remove_menus(OykAmigaUiState* ui) {
    if (!ui) return;
    if (ui->menu_strip) {
        if (ui->win) ClearMenuStrip(ui->win);
        if (ui->menu_is_gadtools) FreeMenus(ui->menu_strip);
        ui->menu_strip = NULL;
    }
    if (ui->vi) {
        FreeVisualInfo(ui->vi);
        ui->vi = NULL;
    }
}
#endif

#ifdef __AMIGA__
static oyk_u32 am_query_pen_rgb(struct Screen* scr, int pen, oyk_u32 fallback) {
    if (!scr || !scr->ViewPort.ColorMap) return fallback;
    int ks = SysBase ? static_cast<int>(SysBase->LibNode.lib_Version) : 34;
    if (ks >= 39) {
        ULONG rgb32[3];
        GetRGB32(scr->ViewPort.ColorMap, static_cast<ULONG>(pen), 1UL, rgb32);
        oyk_u32 r = static_cast<oyk_u32>((rgb32[0] >> 24) & 0xFFUL);
        oyk_u32 g = static_cast<oyk_u32>((rgb32[1] >> 24) & 0xFFUL);
        oyk_u32 b = static_cast<oyk_u32>((rgb32[2] >> 24) & 0xFFUL);
        return (r << 16) | (g << 8) | b;
    }
    LONG rgb4 = GetRGB4(scr->ViewPort.ColorMap, pen);
    if (rgb4 < 0) return fallback;
    oyk_u32 r = static_cast<oyk_u32>(((rgb4 >> 8) & 0x0F) * 17U);
    oyk_u32 g = static_cast<oyk_u32>(((rgb4 >> 4) & 0x0F) * 17U);
    oyk_u32 b = static_cast<oyk_u32>((rgb4 & 0x0F) * 17U);
    return (r << 16) | (g << 8) | b;
}

static void am_set_pen_rgb(struct Screen* scr, int pen, oyk_u32 rgb) {
    if (!scr) return;
    int ks = SysBase ? static_cast<int>(SysBase->LibNode.lib_Version) : 34;
    unsigned int r8 = static_cast<unsigned int>((rgb >> 16) & 0xFFU);
    unsigned int g8 = static_cast<unsigned int>((rgb >> 8)  & 0xFFU);
    unsigned int b8 = static_cast<unsigned int>(rgb & 0xFFU);
    if (ks >= 39) {
        SetRGB32(&scr->ViewPort,
                 static_cast<ULONG>(pen),
                 static_cast<ULONG>(r8) * 0x01010101UL,
                 static_cast<ULONG>(g8) * 0x01010101UL,
                 static_cast<ULONG>(b8) * 0x01010101UL);
    } else {
        SetRGB4(&scr->ViewPort, pen, r8 >> 4, g8 >> 4, b8 >> 4);
    }
}
#endif

void oyk_amiga_query_os_native_theme(struct Screen* scr, OykThemeConfig* out_pal) {
    if (!out_pal) return;
    oyk_theme_init_builtin(out_pal, 1);
    am_copy(out_pal->name, sizeof(out_pal->name), "native");
    out_pal->is_dark_base = 0;

    oyk_u32 c_bg = 0xAAAAAAUL;     /* WB 2.x/3.x default gray pen 0 */
    oyk_u32 c_fg = 0x000000UL;     /* WB 2.x/3.x default black pen 1 */
    oyk_u32 c_shine = 0xFFFFFFUL;  /* WB 2.x/3.x default shine pen 2 */
    oyk_u32 c_fill = 0x6688BBUL;   /* WB 2.x/3.x default Amiga blue pen 3 */

#ifdef __AMIGA__
    if (scr) {
        int pen_bg = 0, pen_fg = 1, pen_sh = 2, pen_fl = 3, pen_ft = 1;
        int ks = SysBase ? static_cast<int>(SysBase->LibNode.lib_Version) : 34;
        if (ks >= 36) {
            struct DrawInfo* di = GetScreenDrawInfo(scr);
            if (di && di->dri_NumPens > FILLTEXTPEN) {
                pen_bg = di->dri_Pens[BACKGROUNDPEN];
                pen_fg = di->dri_Pens[TEXTPEN];
                pen_sh = di->dri_Pens[SHINEPEN];
                pen_fl = di->dri_Pens[FILLPEN];
                pen_ft = di->dri_Pens[FILLTEXTPEN];
            }
            if (di) FreeScreenDrawInfo(scr, di);
        }
        c_bg    = am_query_pen_rgb(scr, pen_bg, c_bg);
        c_fg    = am_query_pen_rgb(scr, pen_fg, c_fg);
        c_shine = am_query_pen_rgb(scr, pen_sh, c_shine);
        c_fill  = am_query_pen_rgb(scr, pen_fl, c_fill);
        out_pal->colors[OYK_TR_SELECTION_FG] = am_query_pen_rgb(scr, pen_ft, 0xFFFFFFUL);
    }
#endif

    out_pal->colors[OYK_TR_BG]           = c_bg;
    out_pal->colors[OYK_TR_FG]           = c_fg;
    out_pal->colors[OYK_TR_BORDER]       = c_fg;
    out_pal->colors[OYK_TR_HEADER_BG]    = c_fill;
    out_pal->colors[OYK_TR_HEADER_FG]    = c_shine;
    out_pal->colors[OYK_TR_STATUS_BG]    = c_fill;
    out_pal->colors[OYK_TR_STATUS_FG]    = c_shine;
    out_pal->colors[OYK_TR_BUTTON_BG]    = c_shine;
    out_pal->colors[OYK_TR_BUTTON_FG]    = c_fg;
    out_pal->colors[OYK_TR_SELECTION_BG] = c_fill;
    out_pal->colors[OYK_TR_PANEL_BG]     = c_bg;
    out_pal->colors[OYK_TR_PANEL_FG]     = c_fg;
    out_pal->colors[OYK_TR_INPUT_BG]     = c_shine;
    out_pal->colors[OYK_TR_INPUT_FG]     = c_fg;
    out_pal->colors[OYK_TR_ACCENT]       = c_fill;
}

static void am_apply_pens_and_palette(OykAmigaUiState* ui) {
    if (!ui) return;
    OykThemeConfig effective;
    int locked = 1;
    oyk_amiga_resolve_effective_theme(ui->scr_colors, &ui->os_native_pal,
                                      &ui->active_theme, &effective, &locked);
    ui->locked_to_native = locked;
    ui->active_theme = effective;

    if (locked) {
        /* Standard Amiga Intuition Workbench pens (KS 1.3 / 2.04 / 3.1 / AROS): never alter shared palette. */
        ui->pen_bg        = 0;
        ui->pen_fg        = 1;
        ui->pen_shine     = 2;
        ui->pen_shadow    = 1;
        ui->pen_panel     = 0;
        ui->pen_accent    = 3;
        ui->pen_accent_fg = 2;
        ui->pen_status_bg = 3;
        ui->pen_status_fg = 2;
#ifdef __AMIGA__
        if (ui->scr && ui->exec_ver >= 36) {
            struct DrawInfo* di = GetScreenDrawInfo(ui->scr);
            if (di && di->dri_NumPens > FILLTEXTPEN) {
                ui->pen_bg        = di->dri_Pens[BACKGROUNDPEN];
                ui->pen_fg        = di->dri_Pens[TEXTPEN];
                ui->pen_shine     = di->dri_Pens[SHINEPEN];
                ui->pen_shadow    = di->dri_Pens[SHADOWPEN];
                ui->pen_panel     = di->dri_Pens[BACKGROUNDPEN];
                ui->pen_accent    = di->dri_Pens[FILLPEN];
                ui->pen_accent_fg = di->dri_Pens[FILLTEXTPEN];
                ui->pen_status_bg = di->dri_Pens[FILLPEN];
                ui->pen_status_fg = di->dri_Pens[FILLTEXTPEN];
            }
            if (di) FreeScreenDrawInfo(ui->scr, di);
        }
#endif
    } else {
        /* >= 32 colors unlocked: map pens 4..26 to live OYK theme roles cleanly while preserving 0..3 backdrop/menus. */
        ui->pen_bg        = 4;
        ui->pen_fg        = 5;
        ui->pen_panel     = 6;
        ui->pen_accent    = 7;
        ui->pen_accent_fg = 8;
        ui->pen_status_bg = 9;
        ui->pen_status_fg = 10;
        ui->pen_shine     = 2;
        ui->pen_shadow    = 1;
#ifdef __AMIGA__
        if (ui->scr) {
            am_set_pen_rgb(ui->scr, 0, effective.colors[OYK_TR_PANEL_BG]);
            am_set_pen_rgb(ui->scr, 1, effective.colors[OYK_TR_PANEL_FG]);
            am_set_pen_rgb(ui->scr, 2, effective.colors[OYK_TR_SELECTION_FG]);
            am_set_pen_rgb(ui->scr, 3, effective.colors[OYK_TR_ACCENT]);
            am_set_pen_rgb(ui->scr, ui->pen_bg,        effective.colors[OYK_TR_BG]);
            am_set_pen_rgb(ui->scr, ui->pen_fg,        effective.colors[OYK_TR_FG]);
            am_set_pen_rgb(ui->scr, ui->pen_panel,     effective.colors[OYK_TR_PANEL_BG]);
            am_set_pen_rgb(ui->scr, ui->pen_accent,    effective.colors[OYK_TR_ACCENT]);
            am_set_pen_rgb(ui->scr, ui->pen_accent_fg, effective.colors[OYK_TR_SELECTION_FG]);
            am_set_pen_rgb(ui->scr, ui->pen_status_bg, effective.colors[OYK_TR_STATUS_BG]);
            am_set_pen_rgb(ui->scr, ui->pen_status_fg, effective.colors[OYK_TR_STATUS_FG]);
            for (int r = 0; r < OYK_THEME_COLOR_COUNT && (11 + r) < ui->scr_colors; ++r) {
                am_set_pen_rgb(ui->scr, 11 + r, effective.colors[r]);
            }
        }
#endif
    }
}

static void am_fill_rect(const OykAmigaUiState* ui, int x, int y, int w, int h, int pen) {
#ifdef __AMIGA__
    if (!ui || !ui->rp || w <= 0 || h <= 0) return;
    SetAPen(ui->rp, static_cast<ULONG>(pen));
    RectFill(ui->rp, x, y, x + w - 1, y + h - 1);
#else
    (void)ui; (void)x; (void)y; (void)w; (void)h; (void)pen;
#endif
}

static void am_bevel_box(const OykAmigaUiState* ui, int x, int y, int w, int h, int recessed) {
#ifdef __AMIGA__
    if (!ui || !ui->rp || w < 3 || h < 3) return;
    int tl = recessed ? ui->pen_shadow : ui->pen_shine;
    int br = recessed ? ui->pen_shine : ui->pen_shadow;
    SetAPen(ui->rp, static_cast<ULONG>(tl));
    Move(ui->rp, x, y + h - 1);
    Draw(ui->rp, x, y);
    Draw(ui->rp, x + w - 1, y);
    SetAPen(ui->rp, static_cast<ULONG>(br));
    Move(ui->rp, x + w - 1, y + 1);
    Draw(ui->rp, x + w - 1, y + h - 1);
    Draw(ui->rp, x + 1, y + h - 1);
#else
    (void)ui; (void)x; (void)y; (void)w; (void)h; (void)recessed;
#endif
}

static void am_draw_text(const OykAmigaUiState* ui, int x, int y, const char* s,
                         int fg_pen, int bg_pen, int max_chars) {
#ifdef __AMIGA__
    if (!ui || !ui->rp || !s || !s[0] || max_chars <= 0) return;
    char buf[120];
    size_t lim = static_cast<size_t>(max_chars);
    if (lim >= sizeof(buf)) lim = sizeof(buf) - 1U;
    size_t n = strlen(s);
    if (n > lim) {
        if (lim > 3U) {
            memcpy(buf, s, lim - 3U);
            memcpy(buf + lim - 3U, "...", 3);
            buf[lim] = '\0';
        } else {
            memcpy(buf, s, lim);
            buf[lim] = '\0';
        }
    } else {
        memcpy(buf, s, n + 1U);
    }
    SetDrMd(ui->rp, JAM2);
    SetAPen(ui->rp, static_cast<ULONG>(fg_pen));
    SetBPen(ui->rp, static_cast<ULONG>(bg_pen));
    Move(ui->rp, x, y + ui->rp->TxBaseline);
    Text(ui->rp, reinterpret_cast<CONST_STRPTR>(buf), static_cast<ULONG>(strlen(buf)));
#else
    (void)ui; (void)x; (void)y; (void)s; (void)fg_pen; (void)bg_pen; (void)max_chars;
#endif
}

static void am_reset_hits(OykAmigaUiState* ui) {
    if (ui) ui->hit_count = 0;
}

static void am_add_hit(OykAmigaUiState* ui, int x, int y, int w, int h, int action) {
    if (!ui || ui->hit_count >= 64 || w <= 0 || h <= 0) return;
    AmHitZone& z = ui->hits[ui->hit_count++];
    z.x = x;
    z.y = y;
    z.w = w;
    z.h = h;
    z.action = action;
}

static void am_draw_checkbox(const OykAmigaUiState* ui, int x, int y, int checked,
                             const char* label, int label_pen, int max_chars) {
    int sz = oyk_gui_control_box_size(8);
    if (sz < 9) sz = 9;
    am_fill_rect(ui, x, y, sz, sz, ui->pen_bg);
    am_bevel_box(ui, x, y, sz, sz, 1);
#ifdef __AMIGA__
    if (checked && ui && ui->rp) {
        SetAPen(ui->rp, static_cast<ULONG>(ui->pen_accent));
        Move(ui->rp, x + 2, y + sz / 2);
        Draw(ui->rp, x + sz / 2 - 1, y + sz - 3);
        Draw(ui->rp, x + sz - 2, y + 2);
        Move(ui->rp, x + 2, y + sz / 2 + 1);
        Draw(ui->rp, x + sz / 2 - 1, y + sz - 2);
        Draw(ui->rp, x + sz - 2, y + 3);
    }
#else
    (void)checked;
#endif
    if (label && label[0]) {
        am_draw_text(ui, x + sz + 5, y + 1, label, label_pen, ui->pen_panel, max_chars);
    }
}

static void am_draw_radio(const OykAmigaUiState* ui, int x, int y, int selected,
                          const char* label, int label_pen, int max_chars) {
    int sz = oyk_gui_control_box_size(8);
    if (sz < 9) sz = 9;
#ifdef __AMIGA__
    if (ui && ui->rp) {
        int r = sz / 2;
        int cx = x + r;
        int cy = y + r;
        am_fill_rect(ui, x + 1, y + 1, sz - 2, sz - 2, ui->pen_bg);
        SetAPen(ui->rp, static_cast<ULONG>(ui->pen_shadow));
        Move(ui->rp, cx - 2, y);
        Draw(ui->rp, cx + 2, y);
        Draw(ui->rp, x + sz - 1, cy - 2);
        Draw(ui->rp, x + sz - 1, cy + 2);
        SetAPen(ui->rp, static_cast<ULONG>(ui->pen_shine));
        Move(ui->rp, x + sz - 1, cy + 2);
        Draw(ui->rp, cx + 2, y + sz - 1);
        Draw(ui->rp, cx - 2, y + sz - 1);
        Draw(ui->rp, x, cy + 2);
        SetAPen(ui->rp, static_cast<ULONG>(ui->pen_shadow));
        Move(ui->rp, x, cy + 2);
        Draw(ui->rp, x, cy - 2);
        Draw(ui->rp, cx - 2, y);
        if (selected) {
            am_fill_rect(ui, cx - 2, cy - 2, 5, 5, ui->pen_accent);
        }
    }
#else
    (void)selected;
#endif
    if (label && label[0]) {
        am_draw_text(ui, x + sz + 5, y + 1, label, label_pen, ui->pen_panel, max_chars);
    }
}

static void am_draw_field_row_ex(OykAmigaUiState* ui, int x, int y, const char* label,
                                 const char* value, int label_w, int box_w, int field_id) {
    if (label && label[0]) {
        am_draw_text(ui, x, y + 2, label, ui->pen_fg, ui->pen_panel, label_w / 8);
    }
    int bx = x + label_w;
    int focused = (ui && field_id != AMF_NONE && ui->focus_field == field_id);
    am_fill_rect(ui, bx, y, box_w, 12, ui->pen_bg);
    am_bevel_box(ui, bx, y, box_w, 12, 1);
    if (focused) {
        am_bevel_box(ui, bx + 1, y + 1, box_w - 2, 10, 0);
    }
    char disp[96];
    am_copy(disp, sizeof(disp), value ? value : "");
    if (focused && strlen(disp) + 1U < sizeof(disp)) {
        strcat(disp, "_");
    }
    if (disp[0]) {
        am_draw_text(ui, bx + 4, y + 2, disp, ui->pen_fg, ui->pen_bg, (box_w - 8) / 8);
    }
    if (ui && field_id != AMF_NONE) {
        am_add_hit(ui, bx, y, box_w, 12, 600 + field_id);
    }
}

static void am_draw_field_row(const OykAmigaUiState* ui, int x, int y, const char* label,
                              const char* value, int label_w, int box_w) {
    am_draw_field_row_ex(const_cast<OykAmigaUiState*>(ui), x, y, label, value,
                         label_w, box_w, AMF_NONE);
}

static void am_draw_dropdown_row(OykAmigaUiState* ui, int x, int y, const char* label,
                                 const char* value, int label_w, int box_w,
                                 int dd_id, int kind) {
    if (label && label[0]) {
        am_draw_text(ui, x, y + 2, label, ui->pen_fg, ui->pen_panel, label_w / 8);
    }
    int bx = x + label_w;
    am_fill_rect(ui, bx, y, box_w, 12, ui->pen_panel);
    am_bevel_box(ui, bx, y, box_w, 12, 0);
    if (value && value[0]) {
        am_draw_text(ui, bx + 4, y + 2, value, ui->pen_fg, ui->pen_panel, (box_w - 18) / 8);
    }
    am_draw_text(ui, bx + box_w - 12, y + 2, "v", ui->pen_fg, ui->pen_panel, 1);
    am_add_hit(ui, bx, y, box_w, 12, 700 + dd_id);
    (void)kind;
}

static int am_swatch_pen_for_role(const OykAmigaUiState* ui, int role_idx) {
    if (!ui->locked_to_native) return 11 + role_idx;
    oyk_u32 col = ui->active_theme.colors[role_idx];
    int r = static_cast<int>((col >> 16) & 0xFFU);
    int g = static_cast<int>((col >> 8) & 0xFFU);
    int b = static_cast<int>(col & 0xFFU);
    static const int kNativeRgb[4][3] = {
        { 170, 170, 170 }, /* pen_bg / panel (WB grey) */
        {   0,   0,   0 }, /* pen_fg / shadow (black) */
        { 255, 255, 255 }, /* pen_shine (white) */
        { 102, 136, 187 }  /* pen_accent (WB blue) */
    };
    const int pens[4] = { ui->pen_panel, ui->pen_fg, ui->pen_shine, ui->pen_accent };
    int best_idx = 0;
    long best_dist = 1000000L;
    for (int i = 0; i < 4; ++i) {
        long dr = r - kNativeRgb[i][0];
        long dg = g - kNativeRgb[i][1];
        long db = b - kNativeRgb[i][2];
        long d = dr * dr + dg * dg + db * db;
        if (d < best_dist) {
            best_dist = d;
            best_idx = i;
        }
    }
    return pens[best_idx];
}

static void am_draw_panel(const OykAmigaUiState* ui, int x, int y, int w, int h, const char* title) {
    am_fill_rect(ui, x, y, w, h, ui->pen_panel);
    am_bevel_box(ui, x, y, w, h, 1);
    am_fill_rect(ui, x + 1, y + 1, w - 2, 11, ui->pen_accent);
    if (title && title[0]) {
        am_draw_text(ui, x + 6, y + 2, title, ui->pen_accent_fg, ui->pen_accent, (w - 12) / 8);
    }
}

static void am_draw_button(const OykAmigaUiState* ui, int x, int y, int w, int h,
                           const char* label, int is_primary) {
    int bg = is_primary ? ui->pen_accent : ui->pen_panel;
    int fg = is_primary ? ui->pen_accent_fg : ui->pen_fg;
    am_fill_rect(ui, x, y, w, h, bg);
#ifdef __AMIGA__
    if (ui && ui->has_gadtools && ui->gt_lib && ui->vi && ui->rp) {
        struct TagItem btags[2];
        btags[0].ti_Tag = GT_VisualInfo;
        btags[0].ti_Data = reinterpret_cast<ULONG>(ui->vi);
        btags[1].ti_Tag = TAG_DONE;
        btags[1].ti_Data = 0;
        DrawBevelBoxA(ui->rp, static_cast<WORD>(x), static_cast<WORD>(y),
                      static_cast<WORD>(w), static_cast<WORD>(h), btags);
    } else {
        am_bevel_box(ui, x, y, w, h, 0);
    }
#else
    am_bevel_box(ui, x, y, w, h, 0);
#endif
    if (label && label[0]) {
        int max_c = (w - 8) / 8;
        if (max_c < 1) max_c = 1;
        int len = static_cast<int>(strlen(label));
        if (len > max_c) len = max_c;
        int tx = x + (w - len * 8) / 2;
        if (tx < x + 4) tx = x + 4;
        int ty = y + (h - 8) / 2;
        if (ty < y + 1) ty = y + 1;
        am_draw_text(ui, tx, ty, label, fg, bg, max_c);
    }
}

static void am_draw_listview_header(const OykAmigaUiState* ui, int x, int y, int w,
                                    int ncols, const int* col_x, const char* const* cols,
                                    int bg, int fg) {
    am_fill_rect(ui, x, y, w, 10, bg);
    for (int c = 0; c < ncols; ++c) {
        if (cols[c] && cols[c][0]) {
            am_draw_text(ui, col_x[c], y + 1, cols[c], fg, bg, 24);
        }
    }
}

static void am_draw_listview_row(const OykAmigaUiState* ui, int x, int y, int w, int h,
                                 int selected, int ncols, const int* col_x,
                                 const char* const* cells, const int* max_c,
                                 int norm_bg, int norm_fg) {
    int bg = selected ? ui->pen_accent : norm_bg;
    int fg = selected ? ui->pen_accent_fg : norm_fg;
    am_fill_rect(ui, x, y, w, h, bg);
    for (int c = 0; c < ncols; ++c) {
        if (cells[c] && cells[c][0]) {
            am_draw_text(ui, col_x[c], y + 1, cells[c], fg, bg, max_c[c]);
        }
    }
}

static void am_draw_console(OykAmigaUiState* ui) {
    OykPortableNode* node = ui->node;
    const OykConfig& cfg = node->config();
    int cx = (ui->cli_w > 0) ? ui->cli_x : 0;
    int cy = (ui->cli_h > 0) ? ui->cli_y : 0;
    int cw = (ui->cli_w > 0) ? ui->cli_w : ui->scr_w;
    int ch = (ui->cli_h > 0) ? ui->cli_h : ui->scr_h;
    if (cw < 400) cw = 620;
    if (ch < 160) ch = 224;

    ++ui->console_draw_count;
    ui->last_console_bg = ui->active_theme.colors[OYK_TR_BG];
    am_reset_hits(ui);

    /* Repaint entire window client interior (full-screen background repaint on theme change) */
    am_fill_rect(ui, cx, cy, cw, ch, ui->pen_bg);

    /* Top Status Banner with canonical header */
    char cs[16], al[16], hdr[128];
    oyk_format_callsign(&cfg.callsign, cs, sizeof(cs));
    oyk_format_callsign(&cfg.alias, al, sizeof(al));
    sprintf(hdr, OYK_PRODUCT_NAME ": %s (%s) | Up: 0s | Conns: %d",
            cs, al, node->total_active_connections());
    int bx = cx + 6;
    int bw = cw - 12;
    int by_top = cy + 2;
    am_fill_rect(ui, bx, by_top, bw, 13, ui->pen_status_bg);
    am_bevel_box(ui, bx, by_top, bw, 13, 0);
    am_draw_text(ui, bx + 6, by_top + 2, hdr, ui->pen_status_fg, ui->pen_status_bg,
                 (bw - 12) / 8);

    int y0 = by_top + 16;
    int half = (bw - 6) / 2;
    int top_h = (ch >= 320) ? 88 : 50;
    am_draw_panel(ui, bx, y0, half, top_h, "Interfaces");
    {
        int ix[4] = { bx + 6, bx + 72, bx + 164, bx + 208 };
        const char* ih[4] = { "Port", "Type", "State", "RX/TX" };
        int iw[4] = { 8, 11, 5, 10 };
        am_draw_listview_header(ui, bx + 2, y0 + 13, half - 4, 4, ix, ih, ui->pen_panel, ui->pen_fg);
        int max_top_rows = (top_h - 24) / 10;
        for (int i = 0; i < cfg.iface_count && i < max_top_rows; ++i) {
            const OykIfaceRuntime& rt = node->iface(i);
            char rxtx[20];
            sprintf(rxtx, "%lu/%lu",
                    static_cast<unsigned long>(rt.rx_frames),
                    static_cast<unsigned long>(rt.tx_frames));
            const char* cells[4] = { cfg.ifaces[i].id, cfg.ifaces[i].type, rt.running ? "UP" : "DN", rxtx };
            am_draw_listview_row(ui, bx + 2, y0 + 24 + i * 10, half - 4, 9, 0, 4, ix, cells, iw,
                                 ui->pen_panel, ui->pen_fg);
        }
    }

    int rx = bx + half + 6;
    am_draw_panel(ui, rx, y0, half, top_h, "Last 5 New Callsigns Heard");
    {
        int hx[4] = { rx + 6, rx + 28, rx + 110, rx + 168 };
        const char* hh[4] = { "#", "Callsign", "Port", "Heard" };
        int hw[4] = { 3, 10, 7, 10 };
        am_draw_listview_header(ui, rx + 2, y0 + 13, half - 4, 4, hx, hh, ui->pen_panel, ui->pen_fg);
        int max_top_rows = (top_h - 24) / 10;
        for (int i = 0; i < node->new_heard_count() && i < max_top_rows; ++i) {
            const OykNewHeard& he = node->new_heard(i);
            char idx_s[12];
            sprintf(idx_s, "%d", i + 1);
            const char* cells[4] = { idx_s, he.callsign, he.iface_id, he.time_hms };
            am_draw_listview_row(ui, rx + 2, y0 + 24 + i * 10, half - 4, 9, 0, 4, hx, cells, hw,
                                 ui->pen_panel, ui->pen_fg);
        }
    }

    int conn_y = y0 + top_h + 3;
    int ch_box = (ch >= 320) ? 86 : 48;
    am_draw_panel(ui, bx, conn_y, bw, ch_box, "Active Connections");
    {
        int cx_c[6] = { bx + 6, bx + 42, bx + 130, bx + 206, bx + 258, bx + 354 };
        const char* ch_c[6] = { "ID", "Callsign", "Port", "Dir", "State", "Since" };
        int cw_c[6] = { 4, 10, 8, 6, 10, 10 };
        am_draw_listview_header(ui, bx + 2, conn_y + 13, bw - 4, 6, cx_c, ch_c, ui->pen_panel, ui->pen_fg);
        int max_conn_rows = (ch_box - 24) / 10;
        int shown_c = 0;
        for (int i = 0; i < node->max_sessions() && shown_c < max_conn_rows; ++i) {
            const OykSession& s = node->session_slot(i);
            if (s.state == OYK_SESS_FREE) continue;
            char scs[16], id_s[12];
            oyk_format_callsign(&s.remote_call, scs, sizeof(scs));
            sprintf(id_s, "%lu", static_cast<unsigned long>(s.id));
            const char* pname = (s.iface_idx >= 0 && s.iface_idx < cfg.iface_count)
                                    ? cfg.ifaces[s.iface_idx].id : "local";
            const char* cells[6] = {
                id_s, scs, pname,
                s.is_local_term ? "LOCAL" : "IN",
                (s.state == OYK_SESS_CONNECTED) ? "CONNECTED" : "OPENING",
                s.since_hms
            };
            am_draw_listview_row(ui, bx + 2, conn_y + 24 + shown_c * 10, bw - 4, 9, 0,
                                 6, cx_c, cells, cw_c, ui->pen_panel, ui->pen_fg);
            ++shown_c;
        }
    }

    int ly = conn_y + ch_box + 3;
    int bar_y = cy + ch - 18;
    int lh = bar_y - ly - 3;
    if (lh > 28) {
        am_draw_panel(ui, bx, ly, bw, lh, "Node Activity Log");
        int max_r = (lh - 16) / 10;
        int total = node->console_log_count();
        int start = (total > max_r) ? (total - max_r) : 0;
        for (int i = start; i < total; ++i) {
            const char* ln = node->console_log_line(i);
            if (ln) am_draw_text(ui, bx + 6, ly + 14 + (i - start) * 10, ln, ui->pen_fg, ui->pen_panel, (bw - 12) / 8);
        }
    }

    am_draw_text(ui, bx + 2, bar_y + 3, oyk_gui_status_text(node->status_level()),
                 ui->pen_fg, ui->pen_bg, 44);
    {
        const char* pill = oyk_gui_format_incoming_pill(node->accept_incoming(), 0);
        int pill_len = static_cast<int>(strlen(pill));
        int ref_w = static_cast<int>(strlen(" INCOMING: ALLOW ")) * 8 + 4;
        int pill_w = pill_len * 8 + 16;
        if (pill_w < ref_w) pill_w = ref_w;
        int pill_x = bx + bw - pill_w;
        int pill_tx = pill_x + (pill_w - pill_len * 8) / 2;
        am_fill_rect(ui, pill_x, bar_y + 1, pill_w, 13, ui->pen_panel);
        am_bevel_box(ui, pill_x, bar_y + 1, pill_w, 13, 0);
        am_draw_text(ui, pill_tx, bar_y + 3, pill, ui->pen_fg, ui->pen_panel, pill_len);
    }
}

static void am_sync_modal_window(OykAmigaUiState* ui) {
    if (!ui) return;
    int scr = ui->active_screen;
#ifdef __AMIGA__
    if (scr == OYK_SCR_MAIN || scr == OYK_SCR_MENU) {
        if (ui->modal_win) {
            ClearMenuStrip(ui->modal_win);
            CloseWindow(ui->modal_win);
            ui->modal_win = NULL;
            ui->modal_rp = NULL;
            ui->modal_scr = OYK_SCR_MAIN;
        }
        return;
    }
    if (ui->modal_win && ui->modal_scr == scr) {
        return;
    }
    if (ui->modal_win) {
        ClearMenuStrip(ui->modal_win);
        CloseWindow(ui->modal_win);
        ui->modal_win = NULL;
        ui->modal_rp = NULL;
        ui->modal_scr = OYK_SCR_MAIN;
    }
    const char* title = oyk_gui_screen_title(scr);
    if (scr == OYK_SCR_PEERS || scr == OYK_SCR_THEME) {
        title = oyk_gui_screen_title(OYK_SCR_SETTINGS);
    }
    strncpy(ui->modal_title, title ? title : "Dialog", sizeof(ui->modal_title) - 1);
    ui->modal_title[sizeof(ui->modal_title) - 1] = '\0';

    int bar_h = (ui->scr && ui->scr->BarHeight > 0) ? (ui->scr->BarHeight + 2) : 12;
    int mw = (ui->scr_w > 590) ? 580 : (ui->scr_w - 20);
    int mh = (ui->scr_h >= 360) ? 280 : (ui->scr_h - bar_h - 10);
    int mx = (ui->scr_w - mw) / 2;
    int my = bar_h + 2 + (ui->scr_h - bar_h - 4 - mh) / 2;
    if (my < bar_h + 2) my = bar_h + 2;

    struct NewWindow mnw;
    memset(&mnw, 0, sizeof(mnw));
    mnw.LeftEdge = static_cast<WORD>(mx);
    mnw.TopEdge = static_cast<WORD>(my);
    mnw.Width = static_cast<WORD>(mw);
    mnw.Height = static_cast<WORD>(mh);
    mnw.DetailPen = 0;
    mnw.BlockPen = 1;
    mnw.IDCMPFlags = IDCMP_CLOSEWINDOW | IDCMP_VANILLAKEY | IDCMP_MOUSEBUTTONS | IDCMP_REFRESHWINDOW | IDCMP_MENUPICK;
    mnw.Flags = WFLG_DRAGBAR | WFLG_DEPTHGADGET | WFLG_CLOSEGADGET | WFLG_ACTIVATE | WFLG_SMART_REFRESH;
    mnw.Title = reinterpret_cast<STRPTR>(ui->modal_title);
    mnw.Screen = ui->scr;
    mnw.Type = ui->scr ? (ui->owned_scr ? CUSTOMSCREEN : PUBLICSCREEN) : WBENCHSCREEN;
    if (!ui->scr && ui->exec_ver < 36) mnw.Type = WBENCHSCREEN;

    ui->modal_win = OpenWindow(&mnw);
    if (ui->modal_win) {
        ui->modal_rp = ui->modal_win->RPort;
        ui->modal_scr = scr;
        if (ui->menu_strip) SetMenuStrip(ui->modal_win, ui->menu_strip);
    }
#else
    (void)scr;
#endif
}

static void am_sync_draft_to_strs(OykAmigaUiState* ui) {
    if (!ui) return;
    oyk_format_callsign(&ui->draft_cfg.callsign, ui->callsign_str, sizeof(ui->callsign_str));
    oyk_format_callsign(&ui->draft_cfg.alias, ui->alias_str, sizeof(ui->alias_str));
    sprintf(ui->term_ssid_str, "%u", static_cast<unsigned int>(ui->draft_cfg.terminal_ssid));
    sprintf(ui->bbs_ssid_str, "%u", static_cast<unsigned int>(ui->draft_cfg.bbs_ssid));
    sprintf(ui->chat_ssid_str, "%u", static_cast<unsigned int>(ui->draft_cfg.chat_ssid));
    sprintf(ui->rig_port_str, "%u", static_cast<unsigned int>(ui->draft_cfg.rig_port));
    sprintf(ui->rig_poll_str, "%d", ui->draft_cfg.rig_poll_sec);
    sprintf(ui->prn_baud_str, "%lu", static_cast<unsigned long>(ui->draft_cfg.printer_baud));
}

static void am_sync_wiz_strs(OykAmigaUiState* ui) {
    if (!ui) return;
    sprintf(ui->wiz_baud_str, "%lu",
            static_cast<unsigned long>(ui->wiz.draft.baud ? ui->wiz.draft.baud : 9600UL));
    sprintf(ui->wiz_port_str, "%u", static_cast<unsigned int>(ui->wiz.draft.port));
}

static void am_sync_edit_iface_strs(OykAmigaUiState* ui) {
    if (!ui) return;
    sprintf(ui->edit_port_str, "%u", static_cast<unsigned int>(ui->draft_iface.port));
    sprintf(ui->edit_baud_str, "%lu", static_cast<unsigned long>(ui->draft_iface.baud));
}

static void am_sync_peer_strs(OykAmigaUiState* ui) {
    if (!ui) return;
    if (ui->draft_peer.host[0]) {
        sprintf(ui->peer_ep_str, "%s:%u", ui->draft_peer.host,
                static_cast<unsigned int>(ui->draft_peer.port));
    } else {
        ui->peer_ep_str[0] = '\0';
    }
}

static void am_open_screen(OykAmigaUiState* ui, int scr, int tab) {
    if (!ui || !ui->node) return;
    ui->dd_open = 0;
    ui->focus_field = AMF_NONE;
    ui->err_msg[0] = '\0';
    ui->active_screen = scr;
    if (scr == OYK_SCR_SETTINGS || scr == OYK_SCR_PEERS || scr == OYK_SCR_THEME) {
        ui->draft_cfg = ui->node->config();
        am_sync_draft_to_strs(ui);
        ui->settings_tab = (scr == OYK_SCR_PEERS) ? 4 : ((scr == OYK_SCR_THEME) ? 7 : tab);
        if (ui->settings_tab == 0) ui->focus_field = AMF_CALLSIGN;
        else if (ui->settings_tab == 1) ui->focus_field = AMF_BBS_SSID;
        else if (ui->settings_tab == 2) ui->focus_field = AMF_CHAT_SSID;
        else if (ui->settings_tab == 5) ui->focus_field = AMF_RIG_HOST;
        else if (ui->settings_tab == 6) ui->focus_field = AMF_PRN_DEV;
    } else if (scr == OYK_SCR_ADD_IFACE) {
        ui->draft_cfg = ui->node->config();
        oyk_gui_wiz_init(&ui->wiz, &ui->draft_cfg, OYK_DRV_ALL);
        am_sync_wiz_strs(ui);
    } else if (scr == OYK_SCR_EDIT_IFACE) {
        ui->draft_cfg = ui->node->config();
        if (ui->draft_cfg.iface_count > 0) {
            int idx = (ui->sel_iface >= 0 && ui->sel_iface < ui->draft_cfg.iface_count) ? ui->sel_iface : 0;
            ui->sel_iface = idx;
            ui->draft_iface = ui->draft_cfg.ifaces[idx];
            am_sync_edit_iface_strs(ui);
            ui->focus_field = AMF_EDIT_HOST;
        }
    } else if (scr == OYK_SCR_EDIT_PEER) {
        ui->draft_cfg = ui->node->config();
        if (ui->peer_is_add) {
            memset(&ui->draft_peer, 0, sizeof(ui->draft_peer));
            if (ui->draft_cfg.iface_count > 0) {
                am_copy(ui->draft_peer.interface_id, sizeof(ui->draft_peer.interface_id),
                        ui->draft_cfg.ifaces[0].id);
            }
            ui->draft_peer.allow_inbound = 1;
            ui->draft_peer.allow_outbound = 1;
        } else if (ui->draft_cfg.peer_count > 0) {
            int idx = (ui->sel_peer >= 0 && ui->sel_peer < ui->draft_cfg.peer_count) ? ui->sel_peer : 0;
            ui->sel_peer = idx;
            ui->draft_peer = ui->draft_cfg.peers[idx];
        } else {
            memset(&ui->draft_peer, 0, sizeof(ui->draft_peer));
        }
        am_sync_peer_strs(ui);
        ui->focus_field = AMF_PEER_ID;
    } else if (scr == OYK_SCR_KICK || scr == OYK_SCR_BAN) {
        OykKickBanPicker kbp;
        oyk_kb_init(&kbp, (scr == OYK_SCR_BAN) ? OYK_KB_MODE_BAN : OYK_KB_MODE_KICK, 4);
        oyk_kb_populate_from_portable(&kbp, ui->node);
        ui->kb_sel = (kbp.user_count > 0) ? 0 : -1;
        ui->kb_no_auto = 0;
        if (kbp.user_count > 0) {
            oyk_kb_base_callsign(kbp.users[0].callsign, ui->kb_call, sizeof(ui->kb_call));
        } else {
            ui->kb_call[0] = '\0';
        }
        am_copy(ui->kb_reason, sizeof(ui->kb_reason),
                (scr == OYK_SCR_BAN) ? "BANNED BY OPERATOR" : "KICKED BY OPERATOR");
        am_copy(ui->kb_dur, sizeof(ui->kb_dur), "permanent");
        ui->kb_hard = 0;
        ui->focus_field = AMF_KB_CALL;
    } else if (scr == OYK_SCR_TERMINAL) {
        ui->focus_field = AMF_TERM_INPUT;
    }
}

static void am_flush_draft_strs(OykAmigaUiState* ui) {
    if (!ui) return;
    OykCallsign c;
    if (oyk_parse_callsign(ui->callsign_str, &c)) ui->draft_cfg.callsign = c;
    if (oyk_parse_callsign(ui->alias_str, &c)) ui->draft_cfg.alias = c;
    unsigned long v = strtoul(ui->term_ssid_str, NULL, 10);
    if (v <= 15UL) ui->draft_cfg.terminal_ssid = static_cast<oyk_u8>(v);
    v = strtoul(ui->bbs_ssid_str, NULL, 10);
    if (v <= 15UL) ui->draft_cfg.bbs_ssid = static_cast<oyk_u8>(v);
    v = strtoul(ui->chat_ssid_str, NULL, 10);
    if (v <= 15UL) ui->draft_cfg.chat_ssid = static_cast<oyk_u8>(v);
    v = strtoul(ui->rig_port_str, NULL, 10);
    if (v > 0UL && v <= 65535UL) ui->draft_cfg.rig_port = static_cast<oyk_u16>(v);
    int p = atoi(ui->rig_poll_str);
    if (p > 0) ui->draft_cfg.rig_poll_sec = p;
    v = strtoul(ui->prn_baud_str, NULL, 10);
    if (v > 0UL) ui->draft_cfg.printer_baud = static_cast<oyk_u32>(v);
}

static int am_field_ptr(OykAmigaUiState* ui, int fid, char** out_buf, size_t* out_cap, int* out_num) {
    if (!ui || fid < 0) return 0;
    int num = 0;
    char* b = NULL;
    size_t cap = 0;
    switch (fid) {
    case AMF_CALLSIGN:      b = ui->callsign_str; cap = sizeof(ui->callsign_str); break;
    case AMF_ALIAS:         b = ui->alias_str; cap = sizeof(ui->alias_str); break;
    case AMF_TERM_SSID:     b = ui->term_ssid_str; cap = sizeof(ui->term_ssid_str); num = 1; break;
    case AMF_BBS_SSID:      b = ui->bbs_ssid_str; cap = sizeof(ui->bbs_ssid_str); num = 1; break;
    case AMF_BBS_MAIL_DIR:  b = ui->draft_cfg.bbs_mail_path; cap = sizeof(ui->draft_cfg.bbs_mail_path); break;
    case AMF_BBS_FILES_DIR: b = ui->draft_cfg.bbs_files_path; cap = sizeof(ui->draft_cfg.bbs_files_path); break;
    case AMF_CHAT_SSID:     b = ui->chat_ssid_str; cap = sizeof(ui->chat_ssid_str); num = 1; break;
    case AMF_CHAT_TOPIC:    b = ui->draft_cfg.chat_topic; cap = sizeof(ui->draft_cfg.chat_topic); break;
    case AMF_RIG_HOST:      b = ui->draft_cfg.rig_host; cap = sizeof(ui->draft_cfg.rig_host); break;
    case AMF_RIG_PORT:      b = ui->rig_port_str; cap = sizeof(ui->rig_port_str); num = 1; break;
    case AMF_RIG_POLL:      b = ui->rig_poll_str; cap = sizeof(ui->rig_poll_str); num = 1; break;
    case AMF_PRN_DEV:       b = ui->draft_cfg.printer_device; cap = sizeof(ui->draft_cfg.printer_device); break;
    case AMF_PRN_BAUD:      b = ui->prn_baud_str; cap = sizeof(ui->prn_baud_str); num = 1; break;
    case AMF_WIZ_ID:        b = ui->wiz.draft.id; cap = sizeof(ui->wiz.draft.id); break;
    case AMF_WIZ_DESC:      b = ui->wiz.draft.description; cap = sizeof(ui->wiz.draft.description); break;
    case AMF_WIZ_DEV:       b = ui->wiz.draft.device; cap = sizeof(ui->wiz.draft.device); break;
    case AMF_WIZ_BAUD:      b = ui->wiz_baud_str; cap = sizeof(ui->wiz_baud_str); num = 1; break;
    case AMF_WIZ_HOST:      b = ui->wiz.draft.host; cap = sizeof(ui->wiz.draft.host); break;
    case AMF_WIZ_PORT:      b = ui->wiz_port_str; cap = sizeof(ui->wiz_port_str); num = 1; break;
    case AMF_WIZ_MASK:      b = ui->wiz.draft.netmask; cap = sizeof(ui->wiz.draft.netmask); break;
    case AMF_EDIT_HOST:     b = ui->draft_iface.host; cap = sizeof(ui->draft_iface.host); break;
    case AMF_EDIT_PORT:     b = ui->edit_port_str; cap = sizeof(ui->edit_port_str); num = 1; break;
    case AMF_EDIT_MASK:     b = ui->draft_iface.netmask; cap = sizeof(ui->draft_iface.netmask); break;
    case AMF_EDIT_DEV:      b = ui->draft_iface.device; cap = sizeof(ui->draft_iface.device); break;
    case AMF_EDIT_BAUD:     b = ui->edit_baud_str; cap = sizeof(ui->edit_baud_str); num = 1; break;
    case AMF_PEER_ID:       b = ui->draft_peer.id; cap = sizeof(ui->draft_peer.id); break;
    case AMF_PEER_CALL:     b = ui->draft_peer.callsign; cap = sizeof(ui->draft_peer.callsign); break;
    case AMF_PEER_EP:       b = ui->peer_ep_str; cap = sizeof(ui->peer_ep_str); break;
    case AMF_KB_CALL:       b = ui->kb_call; cap = sizeof(ui->kb_call); break;
    case AMF_KB_REASON:     b = ui->kb_reason; cap = sizeof(ui->kb_reason); break;
    case AMF_KB_DUR:        b = ui->kb_dur; cap = sizeof(ui->kb_dur); break;
    case AMF_TERM_INPUT:    b = ui->term_input; cap = sizeof(ui->term_input); break;
    default: return 0;
    }
    if (out_buf) *out_buf = b;
    if (out_cap) *out_cap = cap;
    if (out_num) *out_num = num;
    return 1;
}

static int am_dd_count(const OykAmigaUiState* ui, int dd_id) {
    if (dd_id == 7) {
        return (ui && ui->draft_cfg.iface_count > 0) ? ui->draft_cfg.iface_count : 1;
    }
    int kind = OYK_CHOICE_LEARNED_NODE;
    if (dd_id == 1) kind = OYK_CHOICE_RIG_PROTOCOL;
    else if (dd_id == 2) kind = OYK_CHOICE_PRINTER_PROTOCOL;
    else if (dd_id == 3 || dd_id == 5) kind = OYK_CHOICE_FLOW_CONTROL;
    else if (dd_id == 4 || dd_id == 6) kind = OYK_CHOICE_LEARNED_IFACE;
    return oyk_gui_choice_count(kind);
}

static const char* am_dd_label(const OykAmigaUiState* ui, int dd_id, int idx) {
    if (dd_id == 7) {
        if (ui && idx >= 0 && idx < ui->draft_cfg.iface_count) {
            return ui->draft_cfg.ifaces[idx].id;
        }
        return "axudp0";
    }
    int kind = OYK_CHOICE_LEARNED_NODE;
    if (dd_id == 1) kind = OYK_CHOICE_RIG_PROTOCOL;
    else if (dd_id == 2) kind = OYK_CHOICE_PRINTER_PROTOCOL;
    else if (dd_id == 3 || dd_id == 5) kind = OYK_CHOICE_FLOW_CONTROL;
    else if (dd_id == 4 || dd_id == 6) kind = OYK_CHOICE_LEARNED_IFACE;
    return oyk_gui_choice_label(kind, idx);
}

static int am_dd_current_idx(const OykAmigaUiState* ui, int dd_id) {
    if (!ui) return 0;
    if (dd_id == 0) {
        return (ui->draft_cfg.learned_peer_policy >= OYK_LEARN_NONE &&
                ui->draft_cfg.learned_peer_policy <= OYK_LEARN_BOTH)
                   ? static_cast<int>(ui->draft_cfg.learned_peer_policy - OYK_LEARN_NONE)
                   : 0;
    }
    if (dd_id == 1) {
        for (int i = 0; i < oyk_gui_choice_count(OYK_CHOICE_RIG_PROTOCOL); ++i) {
            if (strcmp(ui->draft_cfg.rig_protocol, oyk_gui_choice_label(OYK_CHOICE_RIG_PROTOCOL, i)) == 0) return i;
        }
        return 0;
    }
    if (dd_id == 2) {
        for (int i = 0; i < oyk_gui_choice_count(OYK_CHOICE_PRINTER_PROTOCOL); ++i) {
            if (strcmp(ui->draft_cfg.printer_protocol, oyk_gui_choice_label(OYK_CHOICE_PRINTER_PROTOCOL, i)) == 0) return i;
        }
        return 0;
    }
    if (dd_id == 3) return static_cast<int>(ui->wiz.draft.flow_control);
    if (dd_id == 4) return static_cast<int>(ui->wiz.draft.learned_peer_policy);
    if (dd_id == 5) return static_cast<int>(ui->draft_iface.flow_control);
    if (dd_id == 6) return static_cast<int>(ui->draft_iface.learned_peer_policy);
    if (dd_id == 7) {
        for (int i = 0; i < ui->draft_cfg.iface_count; ++i) {
            if (strcmp(ui->draft_peer.interface_id, ui->draft_cfg.ifaces[i].id) == 0) return i;
        }
        return 0;
    }
    return 0;
}

static void am_dd_apply(OykAmigaUiState* ui, int dd_id, int idx) {
    if (!ui) return;
    if (dd_id == 0) {
        if (idx >= 0 && idx < 4) {
            ui->draft_cfg.learned_peer_policy = static_cast<oyk_u8>(OYK_LEARN_NONE + idx);
        }
    } else if (dd_id == 1) {
        am_copy(ui->draft_cfg.rig_protocol, sizeof(ui->draft_cfg.rig_protocol),
                oyk_gui_choice_label(OYK_CHOICE_RIG_PROTOCOL, idx));
    } else if (dd_id == 2) {
        am_copy(ui->draft_cfg.printer_protocol, sizeof(ui->draft_cfg.printer_protocol),
                oyk_gui_choice_label(OYK_CHOICE_PRINTER_PROTOCOL, idx));
    } else if (dd_id == 3) {
        ui->wiz.draft.flow_control = static_cast<oyk_u8>(idx);
    } else if (dd_id == 4) {
        ui->wiz.draft.learned_peer_policy = static_cast<oyk_u8>(idx);
    } else if (dd_id == 5) {
        ui->draft_iface.flow_control = static_cast<oyk_u8>(idx);
    } else if (dd_id == 6) {
        ui->draft_iface.learned_peer_policy = static_cast<oyk_u8>(idx);
    } else if (dd_id == 7) {
        if (idx >= 0 && idx < ui->draft_cfg.iface_count) {
            am_copy(ui->draft_peer.interface_id, sizeof(ui->draft_peer.interface_id),
                    ui->draft_cfg.ifaces[idx].id);
        }
    }
}

static void am_apply_cfg_to_node(OykAmigaUiState* ui, int close_to_main) {
    if (!ui || !ui->node) return;
    OykConfigApplyResult* res = new OykConfigApplyResult();
    if (!res) return;
    memset(res, 0, sizeof(*res));
    if (ui->theme_ctrl.active_name[0]) {
        am_copy(ui->draft_cfg.theme_name, sizeof(ui->draft_cfg.theme_name),
                ui->theme_ctrl.active_name);
    }
    ui->node->apply_config(&ui->draft_cfg, ui->draft_cfg.source_path[0] ? 1 : 0, res);
    if (!res->applied) {
        am_copy(ui->err_msg, sizeof(ui->err_msg),
                res->error[0] ? res->error : "Configuration update failed.");
    } else {
        ui->err_msg[0] = '\0';
        if (close_to_main) {
            ui->active_screen = OYK_SCR_MAIN;
        }
    }
    delete res;
}

static void am_tab_next_field(OykAmigaUiState* ui) {
    if (!ui) return;
    static const int kTab0[] = { AMF_CALLSIGN, AMF_ALIAS, AMF_TERM_SSID };
    static const int kTab1[] = { AMF_BBS_SSID, AMF_BBS_MAIL_DIR, AMF_BBS_FILES_DIR };
    static const int kTab2[] = { AMF_CHAT_SSID, AMF_CHAT_TOPIC };
    static const int kTab5[] = { AMF_RIG_HOST, AMF_RIG_PORT, AMF_RIG_POLL };
    static const int kTab6[] = { AMF_PRN_DEV, AMF_PRN_BAUD };
    static const int kWiz1[] = { AMF_WIZ_ID, AMF_WIZ_DESC };
    static const int kWiz2Ser[] = { AMF_WIZ_DEV, AMF_WIZ_BAUD };
    static const int kWiz2Net[] = { AMF_WIZ_HOST, AMF_WIZ_PORT, AMF_WIZ_MASK };
    static const int kEditIface[] = { AMF_EDIT_HOST, AMF_EDIT_PORT, AMF_EDIT_MASK, AMF_EDIT_DEV, AMF_EDIT_BAUD };
    static const int kPeer[] = { AMF_PEER_ID, AMF_PEER_CALL, AMF_PEER_EP };
    static const int kKb[] = { AMF_KB_CALL, AMF_KB_REASON, AMF_KB_DUR };

    const int* list = NULL;
    int n = 0;
    int scr = ui->active_screen;
    if (scr == OYK_SCR_SETTINGS) {
        if (ui->settings_tab == 0) { list = kTab0; n = 3; }
        else if (ui->settings_tab == 1) { list = kTab1; n = 3; }
        else if (ui->settings_tab == 2) { list = kTab2; n = 2; }
        else if (ui->settings_tab == 5) { list = kTab5; n = 3; }
        else if (ui->settings_tab == 6) { list = kTab6; n = 2; }
    } else if (scr == OYK_SCR_ADD_IFACE) {
        if (ui->wiz.step == 1) { list = kWiz1; n = 2; }
        else if (ui->wiz.step == 2) {
            if (ui->wiz.draft.device[0] || strcmp(ui->wiz.draft.type, "kiss-serial") == 0) {
                list = kWiz2Ser; n = 2;
            } else {
                list = kWiz2Net; n = 3;
            }
        }
    } else if (scr == OYK_SCR_EDIT_IFACE) {
        list = kEditIface; n = (strcmp(ui->draft_iface.type, "kiss-serial") == 0) ? 5 : 3;
    } else if (scr == OYK_SCR_EDIT_PEER) {
        list = kPeer; n = 3;
    } else if (scr == OYK_SCR_KICK || scr == OYK_SCR_BAN) {
        list = kKb; n = (scr == OYK_SCR_BAN) ? 3 : 2;
    }
    if (!list || n <= 0) return;
    for (int i = 0; i < n; ++i) {
        if (list[i] == ui->focus_field) {
            ui->focus_field = list[(i + 1) % n];
            return;
        }
    }
    ui->focus_field = list[0];
}

static void am_sync_wiz_step_fields(OykAmigaUiState* ui) {
    if (!ui) return;
    if (ui->wiz.step == 2) {
        unsigned long bv = strtoul(ui->wiz_baud_str, NULL, 10);
        if (bv > 0UL) ui->wiz.draft.baud = static_cast<oyk_u32>(bv);
        unsigned long pv = strtoul(ui->wiz_port_str, NULL, 10);
        if (pv > 0UL && pv <= 65535UL) ui->wiz.draft.port = static_cast<oyk_u16>(pv);
    }
}

static int am_handle_action(OykAmigaUiState* ui, int act) {
    if (!ui || !ui->node) return 0;
    if (ui->dd_open && act >= 750 && act < 780) {
        int idx = act - 750;
        am_dd_apply(ui, ui->dd_open - 1, idx);
        ui->dd_open = 0;
        return 1;
    }
    if (ui->dd_open && act != 700 + (ui->dd_open - 1)) {
        ui->dd_open = 0;
        if (act < 100) return 1;
    }

    if (act >= 600 && act < 650) {
        ui->focus_field = act - 600;
        return 1;
    }
    if (act >= 700 && act < 720) {
        int id = act - 700;
        ui->dd_open = (ui->dd_open == id + 1) ? 0 : (id + 1);
        ui->dd_sel = am_dd_current_idx(ui, id);
        return 1;
    }
    if (act >= 800 && act < 820) {
        ui->sel_iface = act - 800;
        return 1;
    }
    if (act >= 820 && act < 840) {
        ui->sel_peer = act - 820;
        return 1;
    }
    if (act >= 840 && act < 860) {
        ui->sel_ban = act - 840;
        return 1;
    }
    if (act >= 860 && act < 880) {
        int u = act - 860;
        OykKickBanPicker kbp;
        oyk_kb_init(&kbp, (ui->active_screen == OYK_SCR_BAN) ? OYK_KB_MODE_BAN : OYK_KB_MODE_KICK, 4);
        oyk_kb_populate_from_portable(&kbp, ui->node);
        if (u >= 0 && u < kbp.user_count) {
            ui->kb_sel = u;
            oyk_kb_base_callsign(kbp.users[u].callsign, ui->kb_call, sizeof(ui->kb_call));
        }
        return 1;
    }

    if (act == 999) {
        oyk_gui_theme_revert(&ui->theme_ctrl);
        ui->draft_cfg = ui->node->config();
        ui->dd_open = 0;
        ui->err_msg[0] = '\0';
        ui->active_screen = OYK_SCR_MAIN;
        return 1;
    }
    if (act >= 100 && act < 108) {
        am_flush_draft_strs(ui);
        ui->dd_open = 0;
        ui->active_screen = OYK_SCR_SETTINGS;
        ui->settings_tab = act - 100;
        ui->focus_field = (ui->settings_tab == 0) ? AMF_CALLSIGN
                        : ((ui->settings_tab == 1) ? AMF_BBS_SSID
                        : ((ui->settings_tab == 2) ? AMF_CHAT_SSID
                        : ((ui->settings_tab == 5) ? AMF_RIG_HOST
                        : ((ui->settings_tab == 6) ? AMF_PRN_DEV : AMF_NONE))));
        return 1;
    }
    if (act >= 200 && act < 205) {
        oyk_gui_wiz_select_driver(&ui->wiz, &ui->draft_cfg, act - 200);
        am_sync_wiz_strs(ui);
        return 1;
    }
    if (act == 210) {
        am_sync_wiz_step_fields(ui);
        oyk_gui_wiz_back(&ui->wiz);
        am_sync_wiz_strs(ui);
        ui->focus_field = (ui->wiz.step == 1) ? AMF_WIZ_ID : AMF_NONE;
        return 1;
    }
    if (act == 211) {
        am_sync_wiz_step_fields(ui);
        if (ui->wiz.step >= 3) {
            if (oyk_gui_wiz_commit(&ui->wiz, &ui->draft_cfg, ui->err_msg, sizeof(ui->err_msg))) {
                am_apply_cfg_to_node(ui, 0);
                if (!ui->err_msg[0]) {
                    ui->sel_iface = (ui->draft_cfg.iface_count > 0) ? (ui->draft_cfg.iface_count - 1) : 0;
                    ui->active_screen = OYK_SCR_SETTINGS;
                    ui->settings_tab = 3;
                }
            }
        } else {
            if (oyk_gui_wiz_advance(&ui->wiz, &ui->draft_cfg)) {
                ui->err_msg[0] = '\0';
                am_sync_wiz_strs(ui);
                if (ui->wiz.step == 1) ui->focus_field = AMF_WIZ_ID;
                else if (ui->wiz.step == 2) {
                    ui->focus_field = (ui->wiz.draft.device[0] || strcmp(ui->wiz.draft.type, "kiss-serial") == 0)
                                        ? AMF_WIZ_DEV : AMF_WIZ_HOST;
                } else ui->focus_field = AMF_NONE;
            } else {
                am_copy(ui->err_msg, sizeof(ui->err_msg), ui->wiz.error);
            }
        }
        return 1;
    }

    switch (act) {
    case 301: ui->draft_cfg.amiga_private_screen = !ui->draft_cfg.amiga_private_screen; return 1;
    case 302: ui->draft_cfg.accept_incoming = !ui->draft_cfg.accept_incoming; return 1;
    case 303: ui->draft_cfg.bbs_enabled = !ui->draft_cfg.bbs_enabled; return 1;
    case 304: ui->draft_cfg.bbs_files_enabled = !ui->draft_cfg.bbs_files_enabled; return 1;
    case 305: ui->draft_cfg.chat_enabled = !ui->draft_cfg.chat_enabled; return 1;
    case 306: ui->draft_cfg.rig_enabled = !ui->draft_cfg.rig_enabled; return 1;
    case 307: ui->draft_cfg.printer_enabled = !ui->draft_cfg.printer_enabled; return 1;
    case 308: ui->draft_cfg.printer_condensed = !ui->draft_cfg.printer_condensed; return 1;
    case 310: ui->wiz.draft.block_inbound = !ui->wiz.draft.block_inbound; return 1;
    case 311: ui->wiz.draft.block_outbound = !ui->wiz.draft.block_outbound; return 1;
    case 312: ui->wiz.draft.allow_same_interface = !ui->wiz.draft.allow_same_interface; return 1;
    case 313: ui->draft_iface.block_inbound = !ui->draft_iface.block_inbound; return 1;
    case 314: ui->draft_iface.block_outbound = !ui->draft_iface.block_outbound; return 1;
    case 315: ui->draft_iface.allow_same_interface = !ui->draft_iface.allow_same_interface; return 1;
    case 316: ui->draft_peer.allow_inbound = !ui->draft_peer.allow_inbound; return 1;
    case 317: ui->draft_peer.allow_outbound = !ui->draft_peer.allow_outbound; return 1;
    case 318: ui->draft_peer.auto_learned = !ui->draft_peer.auto_learned; return 1;
    case 319: ui->kb_hard = !ui->kb_hard; return 1;
    case 330:
        am_flush_draft_strs(ui);
        am_apply_cfg_to_node(ui, 1);
        return 1;
    case 331: {
        unsigned long pv = strtoul(ui->edit_port_str, NULL, 10);
        if (pv > 0UL && pv <= 65535UL) ui->draft_iface.port = static_cast<oyk_u16>(pv);
        unsigned long bv = strtoul(ui->edit_baud_str, NULL, 10);
        if (bv > 0UL) ui->draft_iface.baud = static_cast<oyk_u32>(bv);
        if (ui->sel_iface >= 0 && ui->sel_iface < ui->draft_cfg.iface_count) {
            ui->draft_cfg.ifaces[ui->sel_iface] = ui->draft_iface;
            am_apply_cfg_to_node(ui, 0);
            if (!ui->err_msg[0]) {
                ui->active_screen = OYK_SCR_SETTINGS;
                ui->settings_tab = 3;
            }
        }
        return 1;
    }
    case 332: {
        const char* colon = strrchr(ui->peer_ep_str, ':');
        if (colon) {
            size_t hlen = static_cast<size_t>(colon - ui->peer_ep_str);
            if (hlen >= sizeof(ui->draft_peer.host)) hlen = sizeof(ui->draft_peer.host) - 1U;
            memcpy(ui->draft_peer.host, ui->peer_ep_str, hlen);
            ui->draft_peer.host[hlen] = '\0';
            ui->draft_peer.port = static_cast<oyk_u16>(strtoul(colon + 1, NULL, 10));
        } else {
            am_copy(ui->draft_peer.host, sizeof(ui->draft_peer.host), ui->peer_ep_str);
        }
        if (oyk_gui_peer_commit(&ui->draft_cfg, ui->peer_is_add ? -1 : ui->sel_peer,
                                &ui->draft_peer, ui->err_msg, sizeof(ui->err_msg))) {
            am_apply_cfg_to_node(ui, 0);
            if (!ui->err_msg[0]) {
                if (ui->peer_is_add && ui->draft_cfg.peer_count > 0) {
                    ui->sel_peer = ui->draft_cfg.peer_count - 1;
                }
                ui->active_screen = OYK_SCR_PEERS;
                ui->settings_tab = 4;
            }
        }
        return 1;
    }
    case 333:
        ui->peer_is_add = 1;
        am_open_screen(ui, OYK_SCR_EDIT_PEER, 4);
        return 1;
    case 334:
        if (ui->sel_peer >= 0 && ui->sel_peer < ui->draft_cfg.peer_count) {
            for (int k = ui->sel_peer; k + 1 < ui->draft_cfg.peer_count; ++k) {
                ui->draft_cfg.peers[k] = ui->draft_cfg.peers[k + 1];
            }
            --ui->draft_cfg.peer_count;
            if (ui->sel_peer >= ui->draft_cfg.peer_count && ui->sel_peer > 0) --ui->sel_peer;
            am_apply_cfg_to_node(ui, 0);
        }
        return 1;
    case 335:
        ui->peer_is_add = 0;
        am_open_screen(ui, OYK_SCR_EDIT_PEER, 4);
        return 1;
    case 336:
        am_open_screen(ui, OYK_SCR_EDIT_IFACE, 3);
        return 1;
    case 337:
        am_open_screen(ui, OYK_SCR_ADD_IFACE, 3);
        return 1;
    case 338:
        if (ui->sel_ban >= 0 && ui->sel_ban < ui->node->ban_count()) {
            const OykBanEntry& be = ui->node->ban_entry(ui->sel_ban);
            char msg[64];
            ui->node->unban_callsign(be.key, msg, sizeof(msg));
            if (ui->sel_ban >= ui->node->ban_count() && ui->sel_ban > 0) --ui->sel_ban;
        }
        return 1;
    case 339: {
        char msg[64];
        if (ui->active_screen == OYK_SCR_BAN) {
            ui->node->ban_callsign(ui->kb_call,
                                   ui->kb_hard ? (0x07UL | OYK_BAN_HARD_BAN) : 0x07UL,
                                   ui->kb_reason, ui->kb_dur, msg, sizeof(msg));
        } else {
            ui->node->kick_callsign(ui->kb_call, ui->kb_reason, msg, sizeof(msg));
        }
        ui->active_screen = OYK_SCR_BANS;
        return 1;
    }
    case 340: {
        char perr[64];
        ui->node->persist_auto_learned_peers(perr, sizeof(perr));
        ui->running = 0;
        return 1;
    }
    case 341:
        ui->node->discard_auto_learned_peers();
        ui->running = 0;
        return 1;
    case 342:
        ui->term_input[0] = '\0';
        return 1;
    case 401:
        if (!ui->locked_to_native) oyk_gui_theme_cycle(&ui->theme_ctrl, -1);
        return 1;
    case 402:
        if (!ui->locked_to_native) oyk_gui_theme_cycle(&ui->theme_ctrl, 1);
        return 1;
    default:
        break;
    }
    if (act >= 0 && act < 100) {
        am_open_screen(ui, act, (act == OYK_SCR_PEERS) ? 4 : ui->settings_tab);
        return 1;
    }
    return 0;
}

static void am_handle_menu_action(OykAmigaUiState* ui, int act_id) {
    if (!ui || !ui->node) return;
    if (act_id == OYK_ACT_ALLOW_INCOMING) {
        ui->node->set_accept_incoming(1);
    } else if (act_id == OYK_ACT_DENY_INCOMING) {
        ui->node->set_accept_incoming(0);
    } else if (act_id == OYK_ACT_LOCAL_TERM) {
        am_open_screen(ui, OYK_SCR_TERMINAL, 0);
    } else if (act_id == OYK_ACT_FILES) {
        am_open_screen(ui, OYK_SCR_FILES, 0);
    } else if (act_id == OYK_ACT_RIG) {
        am_open_screen(ui, OYK_SCR_RIG, 0);
    } else if (act_id == OYK_ACT_SETTINGS) {
        am_open_screen(ui, OYK_SCR_SETTINGS, 0);
    } else if (act_id == OYK_ACT_BANS) {
        am_open_screen(ui, OYK_SCR_BANS, 0);
    } else if (act_id == OYK_ACT_KICK) {
        am_open_screen(ui, OYK_SCR_KICK, 0);
    } else if (act_id == OYK_ACT_BAN) {
        am_open_screen(ui, OYK_SCR_BAN, 0);
    } else if (act_id == OYK_ACT_TERM_HELP) {
        am_open_screen(ui, OYK_SCR_TERM_HELP, 0);
    } else if (act_id == OYK_ACT_ABOUT) {
        am_open_screen(ui, OYK_SCR_ABOUT, 0);
    } else if (act_id == OYK_ACT_EXIT) {
        if (ui->node->auto_learned_peer_count() > 0) {
            am_open_screen(ui, OYK_SCR_EXIT_PEERS, 0);
        } else {
            ui->running = 0;
        }
    }
}

static int am_handle_key(OykAmigaUiState* ui, int code) {
    if (!ui) return 0;
    if (code == 27) {
        if (ui->dd_open) {
            ui->dd_open = 0;
            return 1;
        }
        if (ui->active_screen != OYK_SCR_MAIN) {
            oyk_gui_theme_revert(&ui->theme_ctrl);
            ui->draft_cfg = ui->node->config();
            ui->active_screen = OYK_SCR_MAIN;
            return 1;
        }
        return 0;
    }
    if (ui->active_screen == OYK_SCR_MAIN) return 0;
    if (code == '\t') {
        am_tab_next_field(ui);
        return 1;
    }
    if (code == '\r' || code == '\n') {
        if (ui->active_screen == OYK_SCR_SETTINGS) return am_handle_action(ui, 330);
        if (ui->active_screen == OYK_SCR_ADD_IFACE) return am_handle_action(ui, 211);
        if (ui->active_screen == OYK_SCR_EDIT_IFACE) return am_handle_action(ui, 331);
        if (ui->active_screen == OYK_SCR_EDIT_PEER) return am_handle_action(ui, 332);
        if (ui->active_screen == OYK_SCR_KICK || ui->active_screen == OYK_SCR_BAN) return am_handle_action(ui, 339);
        if (ui->active_screen == OYK_SCR_TERMINAL) return am_handle_action(ui, 342);
        return am_handle_action(ui, 999);
    }
    char* fbuf = NULL;
    size_t fcap = 0;
    int fnum = 0;
    if (am_field_ptr(ui, ui->focus_field, &fbuf, &fcap, &fnum)) {
        return oyk_gui_edit_key(fbuf, fcap, code, fnum);
    }
    return 0;
}

static void am_draw_modal(OykAmigaUiState* ui) {
    int scr = ui->active_screen;
    int mx = 36, my = 20;
    int mw = ui->scr_w - 72;
    int mh = ui->scr_h - 44;
    if (mw < 420) mw = 560;
    if (mh < 160) mh = 206;

#ifdef __AMIGA__
    struct RastPort* saved_rp = ui->rp;
    if (scr != OYK_SCR_MENU && ui->modal_win && ui->modal_rp) {
        ui->rp = ui->modal_rp;
        mx = ui->modal_win->BorderLeft;
        my = ui->modal_win->BorderTop;
        mw = ui->modal_win->Width - ui->modal_win->BorderLeft - ui->modal_win->BorderRight;
        mh = ui->modal_win->Height - ui->modal_win->BorderTop - ui->modal_win->BorderBottom;
    }
#endif

    ++ui->modal_draw_count;
    ui->last_modal_bg = ui->active_theme.colors[OYK_TR_BG];

    if (scr == OYK_SCR_MENU) {
        return;
    }

    am_fill_rect(ui, mx, my, mw, mh, ui->pen_panel);

    int lx = mx + 10;
    int ty = my + 6;
    int bw = mw - 20;
    int by = my + mh - 20;
    const OykConfig& cfg = ui->draft_cfg;
    char buf[128], nbuf[32];

    int dd_x = 0, dd_y = 0, dd_w = 120;
    if (scr == OYK_SCR_SETTINGS || scr == OYK_SCR_PEERS || scr == OYK_SCR_THEME) {
        int active_tab = (scr == OYK_SCR_PEERS) ? 4 : ((scr == OYK_SCR_THEME) ? 7 : ui->settings_tab);
        int tx = lx;
        int tw = bw / 8;
        for (int t = 0; t < oyk_gui_settings_tab_count(); ++t) {
            int sel = (t == active_tab);
            const char* tt = oyk_gui_settings_tab_title_ex(t, 1, 0, (tw < 68) ? 1 : 0);
            am_fill_rect(ui, tx, ty, tw - 2, 13, sel ? ui->pen_accent : ui->pen_panel);
            am_bevel_box(ui, tx, ty, tw - 2, 13, sel ? 1 : 0);
            am_draw_text(ui, tx + 3, ty + 2, tt,
                         sel ? ui->pen_accent_fg : ui->pen_fg,
                         sel ? ui->pen_accent : ui->pen_panel, (tw - 5) / 8);
            am_add_hit(ui, tx, ty, tw - 2, 13, 100 + t);
            tx += tw;
        }

        if (active_tab == 0) {
            am_draw_field_row_ex(ui, lx, ty + 20, "Callsign:", ui->callsign_str, 84, 108, AMF_CALLSIGN);
            am_draw_field_row_ex(ui, lx + 204, ty + 20, "Alias:", ui->alias_str, 54, 96, AMF_ALIAS);
            am_draw_field_row_ex(ui, lx + 368, ty + 20, "Term SSID:", ui->term_ssid_str, 84, 52, AMF_TERM_SSID);
            am_draw_checkbox(ui, lx, ty + 38, cfg.accept_incoming,
                             "Accept Incoming Connections", ui->pen_fg, 32);
            am_add_hit(ui, lx, ty + 38, 260, 12, 302);
            am_draw_checkbox(ui, lx, ty + 53, cfg.amiga_private_screen,
                             "Own Private Screen (Default: OFF / Workbench)", ui->pen_fg, 48);
            am_add_hit(ui, lx, ty + 53, 400, 12, 301);
            am_draw_dropdown_row(ui, lx, ty + 68, "Learned Policy:",
                                 oyk_gui_format_learned_policy(cfg.learned_peer_policy),
                                 124, 120, 0, OYK_CHOICE_LEARNED_NODE);
            if (ui->dd_open == 1) { dd_x = lx + 124; dd_y = ty + 80; dd_w = 120; }
            sprintf(buf, "Display: %dx%dx%d (%d clr)  Theme: %s",
                    ui->scr_w, ui->scr_h, ui->scr_depth, ui->scr_colors,
                    ui->theme_ctrl.active_name);
            am_draw_text(ui, lx, ty + 86, buf, ui->pen_fg, ui->pen_panel, bw / 8);
        } else if (active_tab == 1) {
            am_draw_checkbox(ui, lx, ty + 20, cfg.bbs_enabled,
                             "Enable Packet BBS Store & Forward", ui->pen_fg, 36);
            am_add_hit(ui, lx, ty + 20, 320, 12, 303);
            am_draw_field_row_ex(ui, lx + 340, ty + 20, "SSID:", ui->bbs_ssid_str, 52, 60, AMF_BBS_SSID);
            am_draw_checkbox(ui, lx, ty + 35, cfg.bbs_files_enabled,
                             "Enable BBS Shared Files Area", ui->pen_fg, 36);
            am_add_hit(ui, lx, ty + 35, 320, 12, 304);
            am_draw_field_row_ex(ui, lx, ty + 52, "Mail Dir:", ui->draft_cfg.bbs_mail_path, 96, 360, AMF_BBS_MAIL_DIR);
            am_draw_field_row_ex(ui, lx, ty + 68, "Files Dir:", ui->draft_cfg.bbs_files_path, 96, 360, AMF_BBS_FILES_DIR);
        } else if (active_tab == 2) {
            am_draw_checkbox(ui, lx, ty + 20, cfg.chat_enabled,
                             "Enable Real-Time CHAT Conference Bridge", ui->pen_fg, 44);
            am_add_hit(ui, lx, ty + 20, 380, 12, 305);
            am_draw_field_row_ex(ui, lx, ty + 38, "CHAT SSID:", ui->chat_ssid_str, 96, 80, AMF_CHAT_SSID);
            am_draw_field_row_ex(ui, lx, ty + 54, "Default Topic:", ui->draft_cfg.chat_topic, 120, 320, AMF_CHAT_TOPIC);
        } else if (active_tab == 3) {
            int ix[4] = { lx + 2, lx + 80, lx + 176, lx + 346 };
            const char* ih[4] = { "ID", "Driver", "Endpoint / Device", "Policy" };
            int iw[4] = { 10, 12, 22, 22 };
            am_draw_listview_header(ui, lx, ty + 18, bw, 4, ix, ih, ui->pen_bg, ui->pen_fg);
            for (int i = 0; i < cfg.iface_count && i < 5; ++i) {
                char pol[32];
                if (cfg.ifaces[i].device[0]) {
                    sprintf(nbuf, "%s @ %lu", cfg.ifaces[i].device,
                            static_cast<unsigned long>(cfg.ifaces[i].baud));
                } else {
                    sprintf(nbuf, "%s:%u", cfg.ifaces[i].host,
                            static_cast<unsigned int>(cfg.ifaces[i].port));
                }
                sprintf(pol, "IN:%s OUT:%s %s",
                        cfg.ifaces[i].block_inbound ? "N" : "Y",
                        cfg.ifaces[i].block_outbound ? "N" : "Y",
                        oyk_gui_format_learned_policy(cfg.ifaces[i].learned_peer_policy));
                const char* cells[4] = { cfg.ifaces[i].id, cfg.ifaces[i].type, nbuf, pol };
                am_draw_listview_row(ui, lx, ty + 30 + i * 11, bw, 10, (i == ui->sel_iface),
                                     4, ix, cells, iw, ui->pen_panel, ui->pen_fg);
                am_add_hit(ui, lx, ty + 30 + i * 11, bw, 10, 800 + i);
            }
            am_draw_button(ui, lx, by, 96, 15, "Add Iface", 0);
            am_add_hit(ui, lx, by, 96, 15, 337);
            am_draw_button(ui, lx + 104, by, 96, 15, "Edit Iface", 0);
            am_add_hit(ui, lx + 104, by, 96, 15, 336);
        } else if (active_tab == 4) {
            int px[5] = { lx + 2, lx + 78, lx + 164, lx + 252, lx + 422 };
            const char* ph[5] = { "ID", "Callsign", "Interface", "Endpoint", "Policy" };
            int pw[5] = { 10, 10, 11, 22, 10 };
            am_draw_listview_header(ui, lx, ty + 18, bw, 5, px, ph, ui->pen_bg, ui->pen_fg);
            for (int p = 0; p < cfg.peer_count && p < 6; ++p) {
                char ep[48];
                sprintf(ep, "%s:%u", cfg.peers[p].host, static_cast<unsigned int>(cfg.peers[p].port));
                const char* cells[5] = {
                    cfg.peers[p].id, cfg.peers[p].callsign, cfg.peers[p].interface_id,
                    ep, cfg.peers[p].auto_learned ? "AUTO" : "STATIC"
                };
                am_draw_listview_row(ui, lx, ty + 30 + p * 11, bw, 10, (p == ui->sel_peer),
                                     5, px, cells, pw, ui->pen_panel, ui->pen_fg);
                am_add_hit(ui, lx, ty + 30 + p * 11, bw, 10, 820 + p);
            }
            am_draw_button(ui, lx, by, 92, 15, "Add Peer...", 0);
            am_add_hit(ui, lx, by, 92, 15, 333);
            am_draw_button(ui, lx + 98, by, 86, 15, "Edit Peer", 0);
            am_add_hit(ui, lx + 98, by, 86, 15, 335);
            am_draw_button(ui, lx + 190, by, 68, 15, "Delete", 0);
            am_add_hit(ui, lx + 190, by, 68, 15, 334);
        } else if (active_tab == 5) {
            am_draw_checkbox(ui, lx, ty + 20, cfg.rig_enabled,
                             "Enable Rig CAT Transceiver Control", ui->pen_fg, 40);
            am_add_hit(ui, lx, ty + 20, 340, 12, 306);
            am_draw_dropdown_row(ui, lx, ty + 38, "Protocol:",
                                 cfg.rig_protocol[0] ? cfg.rig_protocol : "rigctld", 96, 130,
                                 1, OYK_CHOICE_RIG_PROTOCOL);
            if (ui->dd_open == 2) { dd_x = lx + 96; dd_y = ty + 50; dd_w = 130; }
            am_draw_field_row_ex(ui, lx + 246, ty + 38, "Host:", ui->draft_cfg.rig_host, 56, 150, AMF_RIG_HOST);
            am_draw_field_row_ex(ui, lx, ty + 54, "CAT Port:", ui->rig_port_str, 96, 90, AMF_RIG_PORT);
            am_draw_field_row_ex(ui, lx + 246, ty + 54, "Poll (s):", ui->rig_poll_str, 72, 74, AMF_RIG_POLL);
        } else if (active_tab == 6) {
            am_draw_checkbox(ui, lx, ty + 20, cfg.printer_enabled,
                             "Enable Line Printer Packet Log", ui->pen_fg, 40);
            am_add_hit(ui, lx, ty + 20, 340, 12, 307);
            am_draw_field_row_ex(ui, lx, ty + 38, "Device:",
                                 ui->draft_cfg.printer_device[0] ? ui->draft_cfg.printer_device : "PRT:",
                                 96, 150, AMF_PRN_DEV);
            am_draw_dropdown_row(ui, lx + 266, ty + 38, "Proto:",
                                 cfg.printer_protocol[0] ? cfg.printer_protocol : "epson", 64, 110,
                                 2, OYK_CHOICE_PRINTER_PROTOCOL);
            if (ui->dd_open == 3) { dd_x = lx + 330; dd_y = ty + 50; dd_w = 110; }
            am_draw_field_row_ex(ui, lx, ty + 54, "Baud Rate:", ui->prn_baud_str, 96, 110, AMF_PRN_BAUD);
            am_draw_checkbox(ui, lx + 246, ty + 55, cfg.printer_condensed,
                             "Condensed 132-col Print", ui->pen_fg, 24);
            am_add_hit(ui, lx + 246, ty + 55, 220, 12, 308);
        } else if (active_tab == 7) {
            am_draw_button(ui, lx, ty + 18, 24, 14, "<", 0);
            am_add_hit(ui, lx, ty + 18, 24, 14, 401);
            am_draw_button(ui, lx + 28, ty + 18, 24, 14, ">", 0);
            am_add_hit(ui, lx + 28, ty + 18, 24, 14, 402);
            if (ui->locked_to_native) {
                sprintf(buf, "Theme: native (OS Native %d clr)", ui->scr_colors);
            } else {
                sprintf(buf, "Theme: %s", ui->theme_ctrl.active_name);
            }
            am_draw_text(ui, lx + 60, ty + 21, buf, ui->pen_fg, ui->pen_panel, (bw - 64) / 8);
            am_draw_text(ui, lx, ty + 36, "Role                Color      Preview",
                         ui->pen_fg, ui->pen_panel, bw / 8);
            for (int i = 0; i < 8; ++i) {
                int ry = ty + 48 + i * 11;
                sprintf(buf, "%-18s  #%06lX",
                        oyk_theme_role_label(i),
                        static_cast<unsigned long>(ui->active_theme.colors[i] & 0xFFFFFFUL));
                am_draw_text(ui, lx, ry, buf, ui->pen_fg, ui->pen_panel, 34);
                int sw_pen = am_swatch_pen_for_role(ui, i);
                am_fill_rect(ui, lx + 250, ry + 1, 68, 9, sw_pen);
                am_bevel_box(ui, lx + 250, ry + 1, 68, 9, 0);
            }
        }
        if (ui->err_msg[0]) {
            am_draw_text(ui, lx, by - 14, ui->err_msg, ui->pen_accent, ui->pen_panel, bw / 8);
        }
        am_draw_button(ui, mx + mw - 164, by, 72, 15, "Cancel", 0);
        am_add_hit(ui, mx + mw - 164, by, 72, 15, 999);
        am_draw_button(ui, mx + mw - 84, by, 72, 15, "Save", 1);
        am_add_hit(ui, mx + mw - 84, by, 72, 15, 330);
    } else if (scr == OYK_SCR_ADD_IFACE) {
        int st = ui->wiz.step;
        sprintf(buf, "Step %d of 4: %s", st + 1, oyk_gui_wiz_step_prompt(&ui->wiz));
        am_draw_text(ui, lx, ty + 2, buf, ui->pen_fg, ui->pen_panel, bw / 8);
        if (st == 0) {
            for (int i = 0; i < 5; ++i) {
                int ry = ty + 18 + i * 14;
                am_draw_radio(ui, lx + 4, ry, i == ui->wiz.selected_driver_idx,
                              oyk_gui_wiz_driver_type(ui->wiz.driver_mask, i), ui->pen_fg, 16);
                am_draw_text(ui, lx + 150, ry,
                             oyk_gui_wiz_driver_desc(ui->wiz.driver_mask, i),
                             ui->pen_fg, ui->pen_panel, 44);
                am_add_hit(ui, lx + 4, ry, 460, 12, 200 + i);
            }
        } else if (st == 1) {
            am_draw_field_row(ui, lx, ty + 20, "Driver:", ui->wiz.draft.type, 108, 120);
            am_draw_field_row_ex(ui, lx, ty + 38, "Interface ID:", ui->wiz.draft.id, 108, 160, AMF_WIZ_ID);
            am_draw_field_row_ex(ui, lx, ty + 56, "Description:", ui->wiz.draft.description, 108, 320, AMF_WIZ_DESC);
        } else if (st == 2) {
            if (ui->wiz.draft.device[0] || strcmp(ui->wiz.draft.type, "kiss-serial") == 0) {
                am_draw_field_row_ex(ui, lx, ty + 18, "Device:", ui->wiz.draft.device, 104, 150, AMF_WIZ_DEV);
                am_draw_field_row_ex(ui, lx, ty + 34, "Baud Rate:", ui->wiz_baud_str, 104, 100, AMF_WIZ_BAUD);
                am_draw_dropdown_row(ui, lx + 230, ty + 34, "Flow Control:",
                                     oyk_gui_format_flow_control(ui->wiz.draft.flow_control),
                                     104, 110, 3, OYK_CHOICE_FLOW_CONTROL);
                if (ui->dd_open == 4) { dd_x = lx + 334; dd_y = ty + 46; dd_w = 110; }
            } else {
                am_draw_field_row_ex(ui, lx, ty + 18, "Bind Host:", ui->wiz.draft.host, 104, 150, AMF_WIZ_HOST);
                am_draw_field_row_ex(ui, lx + 272, ty + 18, "Port:", ui->wiz_port_str, 48, 80, AMF_WIZ_PORT);
                am_draw_field_row_ex(ui, lx, ty + 34, "Netmask:", ui->wiz.draft.netmask, 104, 150, AMF_WIZ_MASK);
            }
            am_draw_checkbox(ui, lx, ty + 52, !ui->wiz.draft.block_inbound, "Allow Inbound", ui->pen_fg, 16);
            am_add_hit(ui, lx, ty + 52, 136, 12, 310);
            am_draw_checkbox(ui, lx + 150, ty + 52, !ui->wiz.draft.block_outbound, "Allow Outbound", ui->pen_fg, 16);
            am_add_hit(ui, lx + 150, ty + 52, 144, 12, 311);
            am_draw_checkbox(ui, lx + 310, ty + 52, ui->wiz.draft.allow_same_interface, "Same-Interface", ui->pen_fg, 16);
            am_add_hit(ui, lx + 310, ty + 52, 144, 12, 312);
            am_draw_dropdown_row(ui, lx, ty + 68, "Learned Policy:",
                                 oyk_gui_format_learned_policy(ui->wiz.draft.learned_peer_policy),
                                 120, 120, 4, OYK_CHOICE_LEARNED_IFACE);
            if (ui->dd_open == 5) { dd_x = lx + 120; dd_y = ty + 80; dd_w = 120; }
        } else {
            char sum[320];
            oyk_gui_wiz_format_summary(&ui->wiz, sum, sizeof(sum), 0);
            int sy = ty + 18;
            const char* p = sum;
            while (*p && sy < by - 12) {
                const char* nl = strchr(p, '\n');
                char ln[88];
                size_t len = nl ? static_cast<size_t>(nl - p) : strlen(p);
                if (len >= sizeof(ln)) len = sizeof(ln) - 1U;
                memcpy(ln, p, len);
                ln[len] = '\0';
                am_draw_text(ui, lx, sy, ln, ui->pen_fg, ui->pen_panel, bw / 8);
                sy += 11;
                p = nl ? (nl + 1) : "";
            }
        }
        if (ui->err_msg[0]) {
            am_draw_text(ui, lx, by - 14, ui->err_msg, ui->pen_accent, ui->pen_panel, bw / 8);
        }
        am_draw_button(ui, lx, by, 72, 15, "< Back", 0);
        am_add_hit(ui, lx, by, 72, 15, 210);
        am_draw_button(ui, mx + mw - 166, by, 72, 15, "Cancel", 0);
        am_add_hit(ui, mx + mw - 166, by, 72, 15, 999);
        am_draw_button(ui, mx + mw - 86, by, 74, 15, (st >= 3) ? "Finish" : "Next >", 1);
        am_add_hit(ui, mx + mw - 86, by, 74, 15, 211);
    } else if (scr == OYK_SCR_EDIT_IFACE) {
        const OykIfaceConfig& ifc = ui->draft_iface;
        am_draw_field_row(ui, lx, ty + 6, "Interface ID:", ifc.id, 112, 120);
        am_draw_field_row(ui, lx + 250, ty + 6, "Driver:", ifc.type, 64, 120);
        if (strcmp(ifc.type, "kiss-serial") == 0) {
            am_draw_field_row_ex(ui, lx, ty + 22, "Device:", ui->draft_iface.device, 112, 150, AMF_EDIT_DEV);
            am_draw_field_row_ex(ui, lx + 280, ty + 22, "Baud:", ui->edit_baud_str, 48, 80, AMF_EDIT_BAUD);
            am_draw_dropdown_row(ui, lx + 280, ty + 38, "Flow:",
                                 oyk_gui_format_flow_control(ifc.flow_control),
                                 48, 108, 5, OYK_CHOICE_FLOW_CONTROL);
            if (ui->dd_open == 6) { dd_x = lx + 328; dd_y = ty + 50; dd_w = 108; }
        } else {
            am_draw_field_row_ex(ui, lx, ty + 22, "Bind Host:", ui->draft_iface.host, 112, 150, AMF_EDIT_HOST);
            am_draw_field_row_ex(ui, lx + 280, ty + 22, "Port:", ui->edit_port_str, 48, 80, AMF_EDIT_PORT);
            am_draw_field_row_ex(ui, lx, ty + 38, "Netmask:", ui->draft_iface.netmask, 112, 150, AMF_EDIT_MASK);
        }
        am_draw_checkbox(ui, lx, ty + 55, !ifc.block_inbound, "Allow Inbound", ui->pen_fg, 16);
        am_add_hit(ui, lx, ty + 55, 136, 12, 313);
        am_draw_checkbox(ui, lx + 150, ty + 55, !ifc.block_outbound, "Allow Outbound", ui->pen_fg, 16);
        am_add_hit(ui, lx + 150, ty + 55, 144, 12, 314);
        am_draw_checkbox(ui, lx + 310, ty + 55, ifc.allow_same_interface, "Same-Interface", ui->pen_fg, 16);
        am_add_hit(ui, lx + 310, ty + 55, 144, 12, 315);
        am_draw_dropdown_row(ui, lx, ty + 72, "Learned Policy:",
                             oyk_gui_format_learned_policy(ifc.learned_peer_policy),
                             120, 120, 6, OYK_CHOICE_LEARNED_IFACE);
        if (ui->dd_open == 7) { dd_x = lx + 120; dd_y = ty + 84; dd_w = 120; }
        am_draw_button(ui, mx + mw - 164, by, 72, 15, "Cancel", 0);
        am_add_hit(ui, mx + mw - 164, by, 72, 15, 999);
        am_draw_button(ui, mx + mw - 84, by, 72, 15, "Save", 1);
        am_add_hit(ui, mx + mw - 84, by, 72, 15, 331);
    } else if (scr == OYK_SCR_EDIT_PEER) {
        const OykPeerConfig& pr = ui->draft_peer;
        am_draw_field_row_ex(ui, lx, ty + 8, "Peer ID:", ui->draft_peer.id, 96, 120, AMF_PEER_ID);
        am_draw_field_row_ex(ui, lx + 236, ty + 8, "Callsign:", ui->draft_peer.callsign, 80, 120, AMF_PEER_CALL);
        am_draw_dropdown_row(ui, lx, ty + 24, "Interface:", pr.interface_id, 96, 120, 7, 0);
        if (ui->dd_open == 8) { dd_x = lx + 96; dd_y = ty + 36; dd_w = 120; }
        am_draw_field_row_ex(ui, lx + 236, ty + 24, "Endpoint:", ui->peer_ep_str, 80, 170, AMF_PEER_EP);
        am_draw_checkbox(ui, lx, ty + 44, pr.allow_inbound, "Allow Inbound", ui->pen_fg, 16);
        am_add_hit(ui, lx, ty + 44, 136, 12, 316);
        am_draw_checkbox(ui, lx + 150, ty + 44, pr.allow_outbound, "Allow Outbound", ui->pen_fg, 16);
        am_add_hit(ui, lx + 150, ty + 44, 144, 12, 317);
        am_draw_checkbox(ui, lx + 310, ty + 44, pr.auto_learned, "Auto-Learned", ui->pen_fg, 16);
        am_add_hit(ui, lx + 310, ty + 44, 136, 12, 318);
        if (ui->err_msg[0]) {
            am_draw_text(ui, lx, by - 14, ui->err_msg, ui->pen_accent, ui->pen_panel, bw / 8);
        }
        am_draw_button(ui, mx + mw - 164, by, 72, 15, "Cancel", 0);
        am_add_hit(ui, mx + mw - 164, by, 72, 15, 999);
        am_draw_button(ui, mx + mw - 84, by, 72, 15, "Save", 1);
        am_add_hit(ui, mx + mw - 84, by, 72, 15, 332);
    } else if (scr == OYK_SCR_BANS) {
        int bcol_x[4] = { lx + 2, lx + 82, lx + 206, lx + 304 };
        const char* bcol_h[4] = {
            oyk_gui_table_column(OYK_TBL_BANS, 0),
            oyk_gui_table_column(OYK_TBL_BANS, 1),
            oyk_gui_table_column(OYK_TBL_BANS, 2),
            oyk_gui_table_column(OYK_TBL_BANS, 4)
        };
        int bcol_w[4] = { 10, 16, 12, 22 };
        am_draw_listview_header(ui, lx, ty + 4, bw, 4, bcol_x, bcol_h, ui->pen_bg, ui->pen_fg);
        for (int i = 0; i < ui->node->ban_count() && i < 5; ++i) {
            const OykBanEntry& be = ui->node->ban_entry(i);
            const char* cells[4] = { be.key, be.banned_at, be.lift_at, be.reason };
            am_draw_listview_row(ui, lx, ty + 18 + i * 11, bw, 10, (i == ui->sel_ban),
                                 4, bcol_x, cells, bcol_w, ui->pen_panel, ui->pen_fg);
            am_add_hit(ui, lx, ty + 18 + i * 11, bw, 10, 840 + i);
        }
        am_draw_button(ui, lx,       by, 68, 15, "Unban",   0);
        am_add_hit(ui, lx, by, 68, 15, 338);
        am_draw_button(ui, lx + 74,  by, 74, 15, "Kick...", 0);
        am_add_hit(ui, lx + 74,  by, 74, 15, OYK_SCR_KICK);
        am_draw_button(ui, lx + 154, by, 68, 15, "Ban...",  0);
        am_add_hit(ui, lx + 154, by, 68, 15, OYK_SCR_BAN);
        am_draw_button(ui, mx + mw - 84, by, 72, 15, "Close", 1);
        am_add_hit(ui, mx + mw - 84, by, 72, 15, 999);
    } else if (scr == OYK_SCR_KICK || scr == OYK_SCR_BAN) {
        OykKickBanPicker kbp;
        oyk_kb_init(&kbp, (scr == OYK_SCR_BAN) ? OYK_KB_MODE_BAN : OYK_KB_MODE_KICK, 4);
        oyk_kb_populate_from_portable(&kbp, ui->node);
        int kx[2] = { lx + 2, lx + 168 };
        const char* kh[2] = {
            oyk_gui_table_column(OYK_TBL_KICK_BAN_USERS, 0),
            oyk_gui_table_column(OYK_TBL_KICK_BAN_USERS, 1)
        };
        int kw[2] = { 14, 12 };
        am_draw_listview_header(ui, lx, ty + 2, bw, 2, kx, kh, ui->pen_bg, ui->pen_fg);
        for (int u = 0; u < kbp.user_count && u < 3; ++u) {
            const char* cells[2] = { kbp.users[u].callsign, kbp.users[u].since_hms };
            am_draw_listview_row(ui, lx, ty + 16 + u * 11, bw, 10, (u == ui->kb_sel),
                                 2, kx, cells, kw, ui->pen_panel, ui->pen_fg);
            am_add_hit(ui, lx, ty + 16 + u * 11, bw, 10, 860 + u);
        }
        am_draw_field_row_ex(ui, lx, ty + 52, "Callsign:", ui->kb_call, 80, 120, AMF_KB_CALL);
        am_draw_field_row_ex(ui, lx + 216, ty + 52, "Reason:", ui->kb_reason, 64, 196, AMF_KB_REASON);
        if (scr == OYK_SCR_BAN) {
            am_draw_checkbox(ui, lx, ty + 70, ui->kb_hard, "Hard Ban", ui->pen_fg, 16);
            am_add_hit(ui, lx, ty + 70, 110, 12, 319);
            am_draw_field_row_ex(ui, lx + 140, ty + 68, "Duration:", ui->kb_dur, 80, 100, AMF_KB_DUR);
        }
        am_draw_button(ui, mx + mw - 168, by, 72, 15, "Cancel", 0);
        am_add_hit(ui, mx + mw - 168, by, 72, 15, 999);
        am_draw_button(ui, mx + mw - 88, by, 76, 15, (scr == OYK_SCR_BAN) ? "Ban" : "Kick", 1);
        am_add_hit(ui, mx + mw - 88, by, 76, 15, 339);
    } else if (scr == OYK_SCR_YAPP_UPLOAD) {
        am_draw_text(ui, lx, ty + 8, "Select file to upload via YAPP:", ui->pen_fg, ui->pen_panel, bw / 8);
        am_draw_field_row(ui, lx, ty + 26, "File:", OYK_FIXTURE_YAPP_UP_PATH, 56, bw - 80);
        am_draw_button(ui, mx + mw - 168, by, 72, 15, "Cancel", 0);
        am_add_hit(ui, mx + mw - 168, by, 72, 15, 999);
        am_draw_button(ui, mx + mw - 88, by, 76, 15, "Send", 1);
        am_add_hit(ui, mx + mw - 88, by, 76, 15, 999);
    } else if (scr == OYK_SCR_YAPP_DOWNLOAD) {
        am_draw_text(ui, lx, ty + 8,
                     "Receiving: " OYK_FIXTURE_YAPP_DN_FILE " -> incoming/" OYK_FIXTURE_YAPP_DN_FILE,
                     ui->pen_fg, ui->pen_panel, bw / 8);
        am_draw_text(ui, lx, ty + 26, "Progress: 64% (16384 / 25600 bytes)",
                     ui->pen_fg, ui->pen_panel, bw / 8);
        am_draw_button(ui, mx + mw - 88, by, 76, 15, "Cancel", 1);
        am_add_hit(ui, mx + mw - 88, by, 76, 15, 999);
    } else if (scr == OYK_SCR_EXIT_PEERS) {
        sprintf(buf, "%d auto-learned peer(s) found during session.",
                ui->node->auto_learned_peer_count());
        am_draw_text(ui, lx, ty + 10, buf, ui->pen_fg, ui->pen_panel, bw / 8);
        am_draw_text(ui, lx, ty + 26, "Keep learned peers in configuration before exit?",
                     ui->pen_fg, ui->pen_panel, bw / 8);
        am_draw_button(ui, lx, by, 106, 15, "Save & Exit", 1);
        am_add_hit(ui, lx, by, 106, 15, 340);
        am_draw_button(ui, lx + 112, by, 76, 15, "Discard", 0);
        am_add_hit(ui, lx + 112, by, 76, 15, 341);
        am_draw_button(ui, lx + 194, by, 114, 15, "Review Peers", 0);
        am_add_hit(ui, lx + 194, by, 114, 15, OYK_SCR_PEERS);
        am_draw_button(ui, mx + mw - 84, by, 72, 15, "Cancel", 0);
        am_add_hit(ui, mx + mw - 84, by, 72, 15, 999);
    } else if (scr == OYK_SCR_TERMINAL) {
        am_draw_text(ui, lx, ty + 2, "Session: N0CALL-11 BBS | EOL: LF | Wrap: ON",
                     ui->pen_fg, ui->pen_panel, bw / 8);
        am_fill_rect(ui, lx, ty + 14, bw, mh - 96, ui->pen_bg);
        am_bevel_box(ui, lx, ty + 14, bw, mh - 96, 1);
        am_draw_text(ui, lx + 6, ty + 19, "Welcome to N0CALL-11 Packet BBS on Amiga Workbench",
                     ui->pen_fg, ui->pen_bg, (bw - 12) / 8);
        am_draw_text(ui, lx + 6, ty + 31, "Type 'LIST' or 'B' to disconnect from BBS.",
                     ui->pen_fg, ui->pen_bg, (bw - 12) / 8);
        am_draw_text(ui, lx + 6, ty + 43, "14:21:08  Msg #42  ALL  de R3MOTE-1: Net tonight",
                     ui->pen_fg, ui->pen_bg, (bw - 12) / 8);
        am_fill_rect(ui, lx, by - 36, bw, 13, ui->pen_status_bg);
        am_draw_text(ui, lx + 4, by - 33, oyk_term_hotkey_bar_text(0, 0),
                     ui->pen_status_fg, ui->pen_status_bg, 24);
        {
            char rstatus[96];
            oyk_term_format_status_right(1, OYK_FIXTURE_LOCAL_BBS, 1, "LF",
                                         rstatus, sizeof(rstatus));
            int rw_px = static_cast<int>(strlen(rstatus)) * 8 + 4;
            if (bw - rw_px > 110) {
                am_draw_text(ui, lx + bw - rw_px, by - 33, rstatus,
                             ui->pen_status_fg, ui->pen_status_bg, 48);
            }
        }
        am_draw_field_row_ex(ui, lx, by - 20, "Input:", ui->term_input, 56, bw - 134, AMF_TERM_INPUT);
        am_draw_button(ui, lx + bw - 70, by - 21, 70, 14, "Send", 1);
        am_add_hit(ui, lx + bw - 70, by - 21, 70, 14, 342);
        am_draw_button(ui, mx + mw - 84, by, 72, 15, "Close", 0);
        am_add_hit(ui, mx + mw - 84, by, 72, 15, 999);
    } else if (scr == OYK_SCR_TERM_HELP) {
        am_draw_text(ui, lx, ty + 2, "Command prefix: Ctrl-A (press Ctrl-A, then hotkey)",
                     ui->pen_fg, ui->pen_panel, bw / 8);
        am_fill_rect(ui, lx, ty + 14, bw, mh - 62, ui->pen_bg);
        am_bevel_box(ui, lx, ty + 14, bw, mh - 62, 1);
        for (int hi = 0; hi < oyk_term_help_count() && hi < 8; ++hi) {
            const OykTermHelpEntry* he = oyk_term_help_entry(hi);
            if (!he) continue;
            char row[96];
            sprintf(row, "%-9.9s %-36.36s %s", he->key_label, he->action, he->alt_key);
            am_draw_text(ui, lx + 6, ty + 19 + hi * 11, row,
                         ui->pen_fg, ui->pen_bg, (bw - 12) / 8);
        }
        am_draw_button(ui, mx + mw - 84, by, 72, 15, "Close", 1);
        am_add_hit(ui, mx + mw - 84, by, 72, 15, 999);
    } else if (scr == OYK_SCR_FILES) {
        int pw = (bw - 10) / 2;
        int fx1[2] = { lx + 4, lx + pw - 58 };
        const char* fh[2] = { "Name", "Size" };
        int fw1[2] = { 21, 7 };
        const char* fr1a[2] = { "R3MOTE-1", "<DIR>" };
        const char* fr1b[2] = { "PACKETS.TXT", "2048 B" };
        int fx2[2] = { lx + pw + 14, lx + bw - 58 };
        int fw2[2] = { 21, 7 };
        const char* fr2a[2] = { "bulletins", "<DIR>" };
        const char* fr2b[2] = { "README.TXT", "1420 B" };
        am_draw_text(ui, lx, ty + 2, "Incoming: /", ui->pen_fg, ui->pen_panel, pw / 8);
        am_draw_text(ui, lx + pw + 10, ty + 2, "Files: /", ui->pen_fg, ui->pen_panel, pw / 8);
        am_fill_rect(ui, lx, ty + 15, pw, mh - 64, ui->pen_bg);
        am_bevel_box(ui, lx, ty + 15, pw, mh - 64, 1);
        am_fill_rect(ui, lx + pw + 10, ty + 15, pw, mh - 64, ui->pen_bg);
        am_bevel_box(ui, lx + pw + 10, ty + 15, pw, mh - 64, 1);
        am_draw_listview_header(ui, lx + 2, ty + 17, pw - 4, 2, fx1, fh, ui->pen_panel, ui->pen_fg);
        am_draw_listview_row(ui, lx + 2, ty + 28, pw - 4, 10, 1, 2, fx1, fr1a, fw1, ui->pen_bg, ui->pen_fg);
        am_draw_listview_row(ui, lx + 2, ty + 39, pw - 4, 10, 0, 2, fx1, fr1b, fw1, ui->pen_bg, ui->pen_fg);
        am_draw_listview_header(ui, lx + pw + 12, ty + 17, pw - 4, 2, fx2, fh, ui->pen_panel, ui->pen_fg);
        am_draw_listview_row(ui, lx + pw + 12, ty + 28, pw - 4, 10, 1, 2, fx2, fr2a, fw2, ui->pen_bg, ui->pen_fg);
        am_draw_listview_row(ui, lx + pw + 12, ty + 39, pw - 4, 10, 0, 2, fx2, fr2b, fw2, ui->pen_bg, ui->pen_fg);
        am_draw_button(ui, lx,       by, 64, 15, "Upload",  0);
        am_draw_button(ui, lx + 68,  by, 68, 15, "Approve", 1);
        am_draw_button(ui, lx + 140, by, 62, 15, "Rename",  0);
        am_draw_button(ui, lx + 206, by, 64, 15, "New Dir", 0);
        am_draw_button(ui, lx + 274, by, 60, 15, "Delete",  0);
        am_draw_button(ui, lx + 338, by, 50, 15, "View",    0);
        am_draw_button(ui, mx + mw - 76, by, 64, 15, "Close", 0);
        am_add_hit(ui, mx + mw - 76, by, 64, 15, 999);
    } else if (scr == OYK_SCR_ABOUT) {
        const int px_h = (ui->scr_w >= 512 && ui->scr_h <= 300) ? 1 : 2;
        for (int py = 0; py < 32; ++py) {
            for (int px = 0; px < 32; ++px) {
                unsigned char pval = kOykLogoSolid32Pal[py * 32 + px];
                if (pval == 0U) continue;
                int pen = (pval == 2U) ? ui->pen_shine
                        : ((pval == 3U) ? ui->pen_fg : ui->pen_accent);
                am_fill_rect(ui, lx + px * 2, ty + 6 + py * px_h, 2, px_h, pen);
            }
        }
        const int tx = lx + 74;
        const int tc = (bw > 90) ? ((bw - 90) / 8) : 16;
        char abuf[1024];
        oyk_gui_format_about_text(OYK_ABOUT_STD_CPP98, OYK_ABOUT_RADIO_STD,
                                  OYK_ABOUT_GW_ALL, OYK_NOTICE_AMIGA,
                                  abuf, sizeof(abuf));
        char wlines[40][80];
        int total_wl = 0;
        const char* p = abuf;
        while (*p && total_wl < 40) {
            const char* nl = strchr(p, '\n');
            size_t len = nl ? static_cast<size_t>(nl - p) : strlen(p);
            if (len == 0U) {
                wlines[total_wl++][0] = '\0';
            } else {
                OykTermWrapSpan spans[8];
                int scnt = oyk_term_wrap_line(p, len, tc, spans, 8);
                for (int k = 0; k < scnt && total_wl < 40; ++k) {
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
        int vis_rows = (by - 8 - (ty + 4)) / 10;
        if (vis_rows < 1) vis_rows = 1;
        for (int r = 0; r < vis_rows && r < total_wl; ++r) {
            if (wlines[r][0]) {
                am_draw_text(ui, tx, ty + 4 + r * 10, wlines[r], ui->pen_fg, ui->pen_panel, tc);
            }
        }
        if (total_wl > vis_rows) {
            int sbx = mx + mw - 18;
            int sby = ty + 2;
            int sbh = (by - 8) - sby;
            int trk_h = sbh - 20;
            int th_h = (trk_h * vis_rows) / total_wl;
            if (th_h < 10) th_h = 10;
            if (th_h > trk_h) th_h = trk_h;
            am_fill_rect(ui, sbx, sby, 12, sbh, ui->pen_bg);
            am_bevel_box(ui, sbx, sby, 12, sbh, 1);
            am_bevel_box(ui, sbx, sby, 12, 10, 0);
            am_bevel_box(ui, sbx, sby + sbh - 10, 12, 10, 0);
            am_fill_rect(ui, sbx + 2, sby + 11, 8, th_h, ui->pen_accent);
            am_bevel_box(ui, sbx + 2, sby + 11, 8, th_h, 0);
        }
        am_draw_button(ui, mx + mw - 84, by, 72, 15, "OK", 1);
        am_add_hit(ui, mx + mw - 84, by, 72, 15, 999);
    } else {
        am_draw_text(ui, lx, ty + 10, "Hamlib rigctld CAT: Port 4532 / serial.device @ 9600",
                     ui->pen_fg, ui->pen_panel, bw / 8);
        am_draw_button(ui, mx + mw - 84, by, 72, 15, "Close", 1);
        am_add_hit(ui, mx + mw - 84, by, 72, 15, 999);
    }
    if (ui->dd_open > 0 && dd_w > 0) {
        const int dd_id = ui->dd_open - 1;
        const int cnt = am_dd_count(ui, dd_id);
        const int cur = am_dd_current_idx(ui, dd_id);
        const int dh = cnt * 11 + 4;
        if (dd_y + dh > my + mh - 2) dd_y = my + mh - dh - 2;
        am_fill_rect(ui, dd_x, dd_y, dd_w, dh, ui->pen_bg);
        am_bevel_box(ui, dd_x, dd_y, dd_w, dh, 0);
        for (int i = 0; i < cnt; ++i) {
            int sel = (i == cur);
            int bg = sel ? ui->pen_accent : ui->pen_bg;
            int fg = sel ? ui->pen_accent_fg : ui->pen_fg;
            int iy = dd_y + 2 + i * 11;
            am_fill_rect(ui, dd_x + 2, iy, dd_w - 4, 10, bg);
            am_draw_text(ui, dd_x + 5, iy + 1, am_dd_label(ui, dd_id, i), fg, bg, (dd_w - 10) / 8);
            am_add_hit(ui, dd_x + 2, iy, dd_w - 4, 10, 750 + i);
        }
    }
#ifdef __AMIGA__
    ui->rp = saved_rp;
#endif
}

static void am_redraw(OykAmigaUiState* ui) {
    if (!ui || !ui->node) return;
    oyk_gui_theme_resolve(&ui->theme_ctrl, &ui->active_theme);
    am_apply_pens_and_palette(ui);
    am_draw_console(ui);
    am_sync_modal_window(ui);
    if (ui->active_screen != OYK_SCR_MAIN) {
        am_draw_modal(ui);
    }
}

static void am_on_theme_preview(const OykThemeConfig* pal, const char* active_name, void* ctx) {
    (void)active_name;
    OykAmigaUiState* ui = static_cast<OykAmigaUiState*>(ctx);
    if (!ui) return;
    if (ui->locked_to_native) {
        ui->active_theme = ui->os_native_pal;
    } else if (pal) {
        ui->active_theme = *pal;
    }
    am_redraw(ui);
}

#ifdef __AMIGA__
static int am_open_display(OykAmigaUiState* ui, int use_private, int force_depth) {
    ui->exec_ver = SysBase ? static_cast<int>(SysBase->LibNode.lib_Version) : 34;
    ui->has_gadtools = oyk_amiga_has_gadtools(ui->exec_ver);
    if (ui->has_gadtools) {
        ui->gt_lib = OpenLibrary(reinterpret_cast<CONST_STRPTR>("gadtools.library"), 36);
        if (!ui->gt_lib) ui->has_gadtools = 0;
        else GadToolsBase = ui->gt_lib;
    }

    int target_depth = (force_depth > 0) ? force_depth : 5;
    if (use_private || force_depth > 0) {
        ui->is_private_screen = 1;
        if (ui->exec_ver >= 36) {
            struct TagItem stags[7];
            stags[0].ti_Tag = SA_Width;     stags[0].ti_Data = 640;
            stags[1].ti_Tag = SA_Height;    stags[1].ti_Data = 256;
            stags[2].ti_Tag = SA_Depth;     stags[2].ti_Data = static_cast<ULONG>(target_depth);
            stags[3].ti_Tag = SA_Title;     stags[3].ti_Data = reinterpret_cast<ULONG>("OYK Amateur Radio Packet Node");
            stags[4].ti_Tag = SA_Type;      stags[4].ti_Data = CUSTOMSCREEN;
            stags[5].ti_Tag = SA_DisplayID; stags[5].ti_Data = HIRES_KEY;
            stags[6].ti_Tag = TAG_DONE;     stags[6].ti_Data = 0;
            ui->owned_scr = OpenScreenTagList(NULL, stags);
        }
        if (!ui->owned_scr) {
            struct NewScreen ns;
            memset(&ns, 0, sizeof(ns));
            ns.Width = 640;
            ns.Height = 256;
            ns.Depth = static_cast<WORD>(target_depth <= 4 ? target_depth : 4);
            ns.DetailPen = 0;
            ns.BlockPen = 1;
            ns.ViewModes = HIRES;
            ns.Type = CUSTOMSCREEN;
            ns.DefaultTitle = const_cast<STRPTR>(OYK_PRODUCT_NAME);
            ui->owned_scr = OpenScreen(&ns);
        }
        ui->scr = ui->owned_scr;
    }

    if (!ui->scr) {
        ui->is_private_screen = 0;
        if (ui->exec_ver >= 36) {
            ui->scr = LockPubScreen(reinterpret_cast<CONST_STRPTR>("Workbench"));
        }
    }

    int scr_w = ui->scr ? ui->scr->Width : 640;
    int scr_h = ui->scr ? ui->scr->Height : 256;
    int bar_h = (ui->scr && ui->scr->BarHeight > 0) ? (ui->scr->BarHeight + 2) : 12;

    struct NewWindow nw;
    memset(&nw, 0, sizeof(nw));
    nw.LeftEdge = 4;
    nw.TopEdge = static_cast<WORD>(bar_h);
    nw.Width = static_cast<WORD>(scr_w - 8);
    nw.Height = static_cast<WORD>(scr_h - bar_h - 2);
    nw.DetailPen = 0;
    nw.BlockPen = 1;
    nw.IDCMPFlags = IDCMP_CLOSEWINDOW | IDCMP_VANILLAKEY | IDCMP_MOUSEBUTTONS | IDCMP_REFRESHWINDOW | IDCMP_MENUPICK;
    nw.Flags = WFLG_DRAGBAR | WFLG_DEPTHGADGET | WFLG_CLOSEGADGET | WFLG_ACTIVATE | WFLG_SMART_REFRESH;
    nw.Title = const_cast<STRPTR>(OYK_PRODUCT_NAME);
    nw.Screen = ui->scr;
    nw.Type = ui->scr ? (ui->owned_scr ? CUSTOMSCREEN : PUBLICSCREEN) : WBENCHSCREEN;
    if (!ui->scr && ui->exec_ver < 36) nw.Type = WBENCHSCREEN;

    ui->win = OpenWindow(&nw);
    if (!ui->win) return 0;
    if (!ui->scr) ui->scr = ui->win->WScreen;
    ui->rp = ui->win->RPort;
    ui->scr_w = ui->scr ? ui->scr->Width : ui->win->Width;
    ui->scr_h = ui->scr ? ui->scr->Height : ui->win->Height;
    ui->cli_x = ui->win->BorderLeft;
    ui->cli_y = ui->win->BorderTop;
    ui->cli_w = ui->win->Width - ui->win->BorderLeft - ui->win->BorderRight;
    ui->cli_h = ui->win->Height - ui->win->BorderTop - ui->win->BorderBottom;
    if (ui->scr && ui->scr->RastPort.BitMap) {
        ui->scr_depth = (ui->exec_ver >= 39)
                            ? static_cast<int>(GetBitMapAttr(ui->scr->RastPort.BitMap, BMA_DEPTH))
                            : static_cast<int>(ui->scr->RastPort.BitMap->Depth);
    } else {
        ui->scr_depth = 2;
    }
    ui->scr_colors = oyk_amiga_colors_from_depth(ui->scr_depth);
    am_install_menus(ui);
    return 1;
}

static void am_close_display(OykAmigaUiState* ui) {
    am_remove_menus(ui);
    if (ui->modal_win) {
        ClearMenuStrip(ui->modal_win);
        CloseWindow(ui->modal_win);
        ui->modal_win = NULL;
        ui->modal_rp = NULL;
        ui->modal_scr = OYK_SCR_MAIN;
    }
    if (ui->win) {
        CloseWindow(ui->win);
        ui->win = NULL;
    }
    if (ui->owned_scr) {
        CloseScreen(ui->owned_scr);
        ui->owned_scr = NULL;
        ui->scr = NULL;
    } else if (ui->scr) {
        if (ui->exec_ver >= 36) UnlockPubScreen(NULL, ui->scr);
        ui->scr = NULL;
    }
    if (ui->gt_lib) {
        CloseLibrary(ui->gt_lib);
        ui->gt_lib = NULL;
    }
}
#endif

static void am_seed_demo_node(OykAmigaUiState* ui) {
    OykPortableNode* node = ui->node;
    OykConfig seed = node->config();
    oyk_parse_callsign("N0CALL-7", &seed.callsign);
    oyk_parse_callsign("OYKNOD", &seed.alias);
    seed.iface_count = 2;
    memset(&seed.ifaces[0], 0, sizeof(OykIfaceConfig));
    strcpy(seed.ifaces[0].id, "axudp0");
    strcpy(seed.ifaces[0].type, "axudp");
    strcpy(seed.ifaces[0].host, "127.0.0.1");
    seed.ifaces[0].port = 10093U;
    strcpy(seed.ifaces[0].netmask, "255.0.0.0");
    seed.ifaces[0].block_inbound = 0;
    seed.ifaces[0].block_outbound = 0;

    memset(&seed.ifaces[1], 0, sizeof(OykIfaceConfig));
    strcpy(seed.ifaces[1].id, "serial0");
    strcpy(seed.ifaces[1].type, "kiss-serial");
    strcpy(seed.ifaces[1].device, "serial.device");
    seed.ifaces[1].baud = 9600UL;
    seed.ifaces[1].block_inbound = 0;
    seed.ifaces[1].block_outbound = 0;

    seed.peer_count = 2;
    memset(&seed.peers[0], 0, sizeof(OykPeerConfig));
    strcpy(seed.peers[0].id, "remote0");
    strcpy(seed.peers[0].callsign, "R3MOTE-7");
    strcpy(seed.peers[0].interface_id, "axudp0");
    strcpy(seed.peers[0].host, "12.34.56.78");
    seed.peers[0].port = 10093U;
    seed.peers[0].allow_inbound = 1;
    seed.peers[0].allow_outbound = 1;

    memset(&seed.peers[1], 0, sizeof(OykPeerConfig));
    strcpy(seed.peers[1].id, "auto1");
    strcpy(seed.peers[1].callsign, "R3MOTE-1");
    strcpy(seed.peers[1].interface_id, "serial0");
    strcpy(seed.peers[1].host, "145.050");
    seed.peers[1].auto_learned = 1;

    OykConfigApplyResult res;
    node->apply_config(&seed, 0, &res);
    node->set_iface_status(0, 1, "UP");
    node->set_iface_status(1, 1, "UP");

    OykFrame rx_f;
    memset(&rx_f, 0, sizeof(rx_f));
    oyk_parse_callsign("N0CALL-7", &rx_f.dst);
    oyk_parse_callsign("R3MOTE-1", &rx_f.src);
    rx_f.control = 0x3FU; /* SABM+P */
    node->on_rx_frame(0, &rx_f, 0x7F000002UL, 10093U, 0U);

    oyk_u32 sid = 0;
    OykCallsign rcall;
    int isloc = 0;
    char err_b[96];
    err_b[0] = '\0';
    node->open_local_terminal(0, "BBS", &sid, &rcall, &isloc, err_b, sizeof(err_b));
    node->ban_callsign("R3MOTE-9", 0x07UL, "Beacon flood", "7d", err_b, sizeof(err_b));
    node->log_message(OYK_LOG_INFO, "OYK NODE started on Amiga Workbench");
    node->log_message(OYK_LOG_INFO, ui->net ? ui->net->caps.backend_summary : "AmigaOS");

    oyk_gui_wiz_init(&ui->wiz, &node->config(), OYK_DRV_ALL);
    oyk_gui_wiz_select_driver(&ui->wiz, &node->config(), 2);
}

static void am_capture_native_menu(OykAmigaUiState* ui, const char* bmp_path) {
#ifdef __AMIGA__
    if (!ui || !ui->scr) return;
    struct RastPort* srp = &ui->scr->RastPort;
    struct RastPort* saved_rp = ui->rp;
    ui->rp = srp;

    int bar_h = (ui->scr->BarHeight > 0) ? (ui->scr->BarHeight + 1) : 11;
    am_fill_rect(ui, 0, 0, ui->scr_w, bar_h, ui->pen_shine);
    am_fill_rect(ui, 0, bar_h - 1, ui->scr_w, 1, ui->pen_fg);

    int tx = 6;
    struct Menu* nm = ui->menu_strip;
    int node_x = 4;
    int node_w = 52;
    if (nm) {
        node_x = nm->LeftEdge;
        node_w = nm->Width;
    }
    for (struct Menu* m = nm; m; m = m->NextMenu) {
        const char* mname = m->MenuName ? reinterpret_cast<const char*>(m->MenuName) : "";
        int mx = (m->LeftEdge > 0) ? m->LeftEdge : tx;
        int mw = (m->Width > 0) ? m->Width : (static_cast<int>(strlen(mname)) * 8 + 16);
        int is_node = (m == nm);
        if (is_node) {
            am_fill_rect(ui, mx, 0, mw, bar_h - 1, ui->pen_fg);
            am_draw_text(ui, mx + 6, 1, mname, ui->pen_shine, ui->pen_fg, 16);
        } else {
            am_draw_text(ui, mx + 6, 1, mname, ui->pen_fg, ui->pen_shine, 16);
        }
        tx = mx + mw + 8;
    }
    if (!nm) {
        am_fill_rect(ui, node_x, 0, node_w, bar_h - 1, ui->pen_fg);
        am_draw_text(ui, node_x + 6, 1, "Node", ui->pen_shine, ui->pen_fg, 12);
        am_draw_text(ui, node_x + node_w + 10, 1, "Window", ui->pen_fg, ui->pen_shine, 12);
        am_draw_text(ui, node_x + node_w + 74, 1, "Help", ui->pen_fg, ui->pen_shine, 12);
    }

    const int cnt = oyk_gui_node_menu_count_ex(1, 0);
    int seps = 0, acts = 0;
    for (int i = 0; i < cnt; ++i) {
        const OykGuiMenuItem* gi = oyk_gui_node_menu_item_ex(i, 1, 0);
        if (!gi) continue;
        if (gi->is_separator) ++seps;
        else ++acts;
    }
    int mmx = node_x;
    int mmy = bar_h;
    int mmw = 248;
    int mmh = seps * 6 + acts * 11 + 6;
    int my_pos = mmy + 3;
    am_fill_rect(ui, mmx, mmy, mmw, mmh, ui->pen_shine);
    am_bevel_box(ui, mmx, mmy, mmw, mmh, 0);
    am_fill_rect(ui, mmx, mmy, mmw, 1, ui->pen_fg);
    am_fill_rect(ui, mmx, mmy + mmh - 1, mmw, 1, ui->pen_fg);
    am_fill_rect(ui, mmx, mmy, 1, mmh, ui->pen_fg);
    am_fill_rect(ui, mmx + mmw - 1, mmy, 1, mmh, ui->pen_fg);

    for (int i = 0; i < cnt; ++i) {
        const OykGuiMenuItem* gi = oyk_gui_node_menu_item_ex(i, 1, 0);
        if (!gi) continue;
        if (gi->is_separator) {
            am_fill_rect(ui, mmx + 4, my_pos + 2, mmw - 8, 1, ui->pen_fg);
            my_pos += 6;
        } else {
            int hl = (i == 0);
            int fg_c = hl ? ui->pen_shine : ui->pen_fg;
            int bg_c = hl ? ui->pen_fg : ui->pen_shine;
            if (hl) {
                am_fill_rect(ui, mmx + 2, my_pos, mmw - 4, 10, ui->pen_fg);
            }
            am_draw_text(ui, mmx + 8, my_pos + 1, gi->label, fg_c, bg_c, 28);
            my_pos += 11;
        }
    }
    ui->rp = saved_rp;
    oyk_amiga_capture_screen_bmp(bmp_path, ui->scr);
    ShowTitle(ui->scr, TRUE);
#else
    (void)ui; (void)bmp_path;
#endif
}

struct AmGalleryStep {
    int         scr;
    int         tab;
    int         wiz_step;
    const char* bmp_path;
};

static const AmGalleryStep kAmGallery[26] = {
    { OYK_SCR_MAIN,          0, 0, "DH0:AM_MAIN.BMP"  },
    { OYK_SCR_MENU,          0, 0, "DH0:AM_MENU.BMP"  },
    { OYK_SCR_SETTINGS,      0, 0, "DH0:AM_SET1.BMP"  },
    { OYK_SCR_SETTINGS,      1, 0, "DH0:AM_SET2.BMP"  },
    { OYK_SCR_SETTINGS,      2, 0, "DH0:AM_SET3.BMP"  },
    { OYK_SCR_SETTINGS,      3, 0, "DH0:AM_SET4.BMP"  },
    { OYK_SCR_PEERS,         4, 0, "DH0:AM_PEER.BMP"  },
    { OYK_SCR_SETTINGS,      5, 0, "DH0:AM_SET6.BMP"  },
    { OYK_SCR_SETTINGS,      6, 0, "DH0:AM_SET7.BMP"  },
    { OYK_SCR_ADD_IFACE,     0, 0, "DH0:AM_ADD1.BMP"  },
    { OYK_SCR_ADD_IFACE,     0, 1, "DH0:AM_ADD2.BMP"  },
    { OYK_SCR_ADD_IFACE,     0, 2, "DH0:AM_ADD3.BMP"  },
    { OYK_SCR_ADD_IFACE,     0, 3, "DH0:AM_ADD4.BMP"  },
    { OYK_SCR_EDIT_IFACE,    0, 0, "DH0:AM_EDTI.BMP"  },
    { OYK_SCR_EDIT_PEER,     0, 0, "DH0:AM_EDTP.BMP"  },
    { OYK_SCR_BANS,          0, 0, "DH0:AM_BANS.BMP"  },
    { OYK_SCR_KICK,          0, 0, "DH0:AM_KICK.BMP"  },
    { OYK_SCR_BAN,           0, 0, "DH0:AM_BAN.BMP"   },
    { OYK_SCR_EXIT_PEERS,    0, 0, "DH0:AM_EXIT.BMP"  },
    { OYK_SCR_SETTINGS,      7, 0, "DH0:AM_THME.BMP"  },
    { OYK_SCR_TERMINAL,      0, 0, "DH0:AM_TML.BMP"   },
    { OYK_SCR_TERM_HELP,     0, 0, "DH0:AM_TMLH.BMP"  },
    { OYK_SCR_FILES,         0, 0, "DH0:AM_FILE.BMP"  },
    { OYK_SCR_YAPP_UPLOAD,   0, 0, "DH0:AM_YAPPU.BMP" },
    { OYK_SCR_YAPP_DOWNLOAD, 0, 0, "DH0:AM_YAPPD.BMP" },
    { OYK_SCR_ABOUT,         0, 0, "DH0:AM_ABT.BMP"   }
};

int oyk_amiga_ui_run(OykPortableNode* node,
                     OykAmigaNetState* net,
                     int use_private_screen,
                     int ui_test_mode) {
    if (!node) return 1;
    OykAmigaUiState* ui = new OykAmigaUiState();
    if (!ui) return 1;
    memset(ui, 0, sizeof(*ui));
    ui->node = node;
    ui->net = net;
    ui->running = 1;
    ui->active_screen = OYK_SCR_MAIN;
    ui->scr_w = 640;
    ui->scr_h = 256;
    ui->scr_depth = 2;
    ui->scr_colors = 4;

#ifdef __AMIGA__
    struct Library* ilib = OpenLibrary(reinterpret_cast<CONST_STRPTR>("intuition.library"), 33);
    struct Library* glib = OpenLibrary(reinterpret_cast<CONST_STRPTR>("graphics.library"), 33);
    if (!ilib || !glib) {
        if (glib) CloseLibrary(glib);
        if (ilib) CloseLibrary(ilib);
        delete ui;
        return 1;
    }
    IntuitionBase = reinterpret_cast<struct IntuitionBase*>(ilib);
    GfxBase = reinterpret_cast<struct GfxBase*>(glib);
    if (!am_open_display(ui, use_private_screen, 0)) {
        CloseLibrary(glib);
        CloseLibrary(ilib);
        delete ui;
        return 1;
    }
    oyk_amiga_query_os_native_theme(ui->scr, &ui->os_native_pal);
#else
    (void)use_private_screen;
    oyk_amiga_query_os_native_theme(NULL, &ui->os_native_pal);
#endif

    ui->draft_cfg = node->config();
    oyk_gui_wiz_init(&ui->wiz, NULL, OYK_DRV_ALL);
    oyk_gui_theme_init(&ui->theme_ctrl, &ui->draft_cfg, 1, ui->os_native_pal.is_dark_base);
    oyk_gui_theme_set_os_native(&ui->theme_ctrl, &ui->os_native_pal);
    oyk_gui_theme_set_preview_cb(&ui->theme_ctrl, am_on_theme_preview, ui);
    ui->active_theme = ui->os_native_pal;

    if (ui_test_mode) {
        am_seed_demo_node(ui);
        ui->draft_cfg = node->config();
        am_sync_draft_to_strs(ui);
        if (ui->draft_cfg.iface_count > 0) ui->draft_iface = ui->draft_cfg.ifaces[0];
        am_sync_edit_iface_strs(ui);
        if (ui->draft_cfg.peer_count > 0) ui->draft_peer = ui->draft_cfg.peers[0];
        am_sync_peer_strs(ui);
        am_copy(ui->kb_call, sizeof(ui->kb_call), OYK_FIXTURE_REMOTE_BASE);
        am_copy(ui->kb_dur, sizeof(ui->kb_dur), "permanent");
        am_copy(ui->term_input, sizeof(ui->term_input), "LIST");
        for (int i = 0; i < 26; ++i) {
            ui->active_screen = kAmGallery[i].scr;
            ui->settings_tab = kAmGallery[i].tab;
            ui->wiz.step = kAmGallery[i].wiz_step;
            ui->focus_field = (kAmGallery[i].scr == OYK_SCR_TERMINAL) ? AMF_TERM_INPUT : AMF_NONE;
            am_copy(ui->kb_reason, sizeof(ui->kb_reason),
                    (kAmGallery[i].scr == OYK_SCR_BAN) ? "BANNED BY OPERATOR" : "KICKED BY OPERATOR");
            am_redraw(ui);
#ifdef __AMIGA__
            if (kAmGallery[i].scr == OYK_SCR_MENU) {
                am_capture_native_menu(ui, kAmGallery[i].bmp_path);
            } else {
                oyk_amiga_capture_screen_bmp(kAmGallery[i].bmp_path, ui->scr);
            }
#endif
        }
        oyk_amiga_finish_test();
#ifdef __AMIGA__
        am_close_display(ui);
        CloseLibrary(glib);
        CloseLibrary(ilib);
#endif
        delete ui;
        return 0;
    }

    am_redraw(ui);
#ifdef __AMIGA__
    while (ui->running) {
        ULONG sigmask = (1UL << ui->win->UserPort->mp_SigBit);
        if (ui->modal_win && ui->modal_win->UserPort) {
            sigmask |= (1UL << ui->modal_win->UserPort->mp_SigBit);
        }
        Wait(sigmask);
        struct MsgPort* ports[2];
        ports[0] = (ui->modal_win && ui->modal_win->UserPort) ? ui->modal_win->UserPort : NULL;
        ports[1] = ui->win->UserPort;
        for (int pi = 0; pi < 2; ++pi) {
            struct MsgPort* mp = ports[pi];
            if (!mp) continue;
            int from_modal = (pi == 0);
            struct IntuiMessage* imsg;
            while ((imsg = reinterpret_cast<struct IntuiMessage*>(GetMsg(mp))) != NULL) {
                ULONG cls = imsg->Class;
                UWORD code = imsg->Code;
                WORD mx_ev = imsg->MouseX;
                WORD my_ev = imsg->MouseY;
                ReplyMsg(reinterpret_cast<struct Message*>(imsg));
                if (cls == IDCMP_CLOSEWINDOW) {
                    if (from_modal && ui->active_screen != OYK_SCR_MAIN) {
                        oyk_gui_theme_revert(&ui->theme_ctrl);
                        ui->active_screen = OYK_SCR_MAIN;
                        am_redraw(ui);
                    } else if (!from_modal && ui->active_screen == OYK_SCR_MAIN) {
                        ui->running = 0;
                    }
                } else if (cls == IDCMP_MENUPICK) {
                    UWORD mcode = code;
                    while (mcode != MENUNULL) {
                        struct MenuItem* mitem = ui->menu_strip ? ItemAddress(ui->menu_strip, mcode) : NULL;
                        UWORD next_sel = mitem ? mitem->NextSelect : MENUNULL;
                        {
                            int mnum = MENUNUM(mcode);
                            int inum = ITEMNUM(mcode);
                            int act_id = OYK_ACT_NONE;
                            if (mnum == 0) {
                                const OykGuiMenuItem* gi = oyk_gui_node_menu_item_ex(inum, 1, 0);
                                if (gi) act_id = gi->action;
                            } else if (mnum == 1 && inum == 0) {
                                ui->active_screen = OYK_SCR_MAIN;
                            } else if (mnum == 2) {
                                const OykGuiMenuItem* hi = oyk_gui_help_menu_item(inum, 1);
                                if (hi && !hi->is_separator) act_id = hi->action;
                            }
                            if (act_id != OYK_ACT_NONE) {
                                am_handle_menu_action(ui, act_id);
                            }
                            am_redraw(ui);
                        }
                        mcode = next_sel;
                    }
                } else if (cls == IDCMP_MOUSEBUTTONS && code == SELECTDOWN) {
                    int act = -1;
                    for (int hi = ui->hit_count - 1; hi >= 0; --hi) {
                        const AmHitZone& z = ui->hits[hi];
                        if (mx_ev >= z.x && mx_ev < z.x + z.w && my_ev >= z.y && my_ev < z.y + z.h) {
                            act = z.action;
                            break;
                        }
                    }
                    if (act >= 0 && am_handle_action(ui, act)) {
                        am_redraw(ui);
                    } else if (ui->dd_open) {
                        ui->dd_open = 0;
                        am_redraw(ui);
                    }
                } else if (cls == IDCMP_VANILLAKEY) {
                    if (am_handle_key(ui, static_cast<int>(code))) {
                        am_redraw(ui);
                    }
                } else if (cls == IDCMP_REFRESHWINDOW) {
                    struct Window* rw = (from_modal && ui->modal_win) ? ui->modal_win : ui->win;
                    BeginRefresh(rw);
                    am_redraw(ui);
                    EndRefresh(rw, TRUE);
                }
            }
        }
        oyk_amiga_net_poll(net);
    }
    am_close_display(ui);
    CloseLibrary(glib);
    CloseLibrary(ilib);
#endif
    delete ui;
    return 0;
}

void oyk_amiga_ui_show_fatal(const char* msg) {
    fprintf(stderr, "OYK-Node Fatal: %s\n", msg ? msg : "unknown error");
}

int oyk_amiga_ui_run_theme_preview_self_test(OykPortableNode* node,
                                             OykAmigaNetState* net,
                                             int screen_depth,
                                             int* out_locked_low,
                                             int* out_bg_changes,
                                             int* out_fg_changes) {
    if (!node) return 0;
    OykAmigaUiState* ui = new OykAmigaUiState();
    if (!ui) return 0;
    memset(ui, 0, sizeof(*ui));
    ui->node = node;
    ui->net = net;
    ui->active_screen = OYK_SCR_THEME;
    ui->scr_w = 640;
    ui->scr_h = 256;
    ui->scr_depth = screen_depth;
    ui->scr_colors = oyk_amiga_colors_from_depth(screen_depth);

#ifdef __AMIGA__
    struct Library* ilib = OpenLibrary(reinterpret_cast<CONST_STRPTR>("intuition.library"), 33);
    struct Library* glib = OpenLibrary(reinterpret_cast<CONST_STRPTR>("graphics.library"), 33);
    if (!ilib || !glib) {
        if (glib) CloseLibrary(glib);
        if (ilib) CloseLibrary(ilib);
        delete ui;
        return 0;
    }
    IntuitionBase = reinterpret_cast<struct IntuitionBase*>(ilib);
    GfxBase = reinterpret_cast<struct GfxBase*>(glib);
    if (!am_open_display(ui, (screen_depth >= 5) ? 1 : 0, (screen_depth >= 5) ? screen_depth : 0)) {
        CloseLibrary(glib);
        CloseLibrary(ilib);
        delete ui;
        return 0;
    }
    /* Ensure target depth reflected cleanly if private screen succeeded */
    if (screen_depth >= 5 && ui->scr_colors < 32) {
        ui->scr_depth = screen_depth;
        ui->scr_colors = oyk_amiga_colors_from_depth(screen_depth);
    }
    oyk_amiga_query_os_native_theme(ui->scr, &ui->os_native_pal);
#else
    oyk_amiga_query_os_native_theme(NULL, &ui->os_native_pal);
#endif

    ui->draft_cfg = node->config();
    oyk_gui_theme_init(&ui->theme_ctrl, &ui->draft_cfg, 1, ui->os_native_pal.is_dark_base);
    oyk_gui_theme_set_os_native(&ui->theme_ctrl, &ui->os_native_pal);
    oyk_gui_theme_set_preview_cb(&ui->theme_ctrl, am_on_theme_preview, ui);
    ui->active_theme = ui->os_native_pal;
    am_redraw(ui);

    int ok = 1;
    int bg_changes = 0, fg_changes = 0;
    if (oyk_amiga_policy_allows_custom_themes(ui->scr_colors) == 0) {
        /* Low color (<32 colors): must remain locked to OS native pens! */
        oyk_gui_theme_select(&ui->theme_ctrl, "dark");
        if (!ui->locked_to_native || ui->last_console_bg != ui->os_native_pal.colors[OYK_TR_BG]) {
            ok = 0;
        }
        if (out_locked_low) *out_locked_low = ui->locked_to_native;
    } else {
        /* >=32 colors: full live whole-screen preview across dark, light, custom, native! */
        if (out_locked_low) *out_locked_low = ui->locked_to_native;
        oyk_u32 prev_cbg = ui->last_console_bg;
        oyk_u32 prev_mbg = ui->last_modal_bg;
        int prev_cdraw = ui->console_draw_count;
        int prev_mdraw = ui->modal_draw_count;
        const char* seq[4] = { "dark", "light", NULL, "native" };
        char terr[64];
        for (int i = 0; i < 4; ++i) {
            if (seq[i]) {
                oyk_gui_theme_select(&ui->theme_ctrl, seq[i]);
            } else {
                oyk_gui_theme_set_role_rgb(&ui->theme_ctrl, OYK_TR_BG, 0x334455UL,
                                           terr, sizeof(terr));
            }
            if (ui->console_draw_count > prev_cdraw && ui->last_console_bg != prev_cbg) ++bg_changes;
            if (ui->modal_draw_count > prev_mdraw && ui->last_modal_bg != prev_mbg) ++fg_changes;
            prev_cbg = ui->last_console_bg;
            prev_mbg = ui->last_modal_bg;
            prev_cdraw = ui->console_draw_count;
            prev_mdraw = ui->modal_draw_count;
        }
        oyk_gui_theme_select(&ui->theme_ctrl, "light");
        oyk_gui_theme_revert(&ui->theme_ctrl);
        if (strcmp(ui->theme_ctrl.active_name, "native") != 0 ||
            ui->last_console_bg != ui->os_native_pal.colors[OYK_TR_BG]) {
            ok = 0;
        }
        if (bg_changes < 4 || fg_changes < 4) ok = 0;
    }

    if (out_bg_changes) *out_bg_changes = bg_changes;
    if (out_fg_changes) *out_fg_changes = fg_changes;

#ifdef __AMIGA__
    am_close_display(ui);
    CloseLibrary(glib);
    CloseLibrary(ilib);
#endif
    delete ui;
    return ok;
}

int oyk_amiga_ui_run_interactive_self_test(OykPortableNode* node,
                                           OykAmigaNetState* net) {
    if (!node) return 0;
    OykAmigaUiState* ui = new OykAmigaUiState();
    if (!ui) return 0;
    memset(ui, 0, sizeof(*ui));
    ui->node = node;
    ui->net = net;
    ui->active_screen = OYK_SCR_MAIN;
    ui->draft_cfg = node->config();
    oyk_gui_theme_init(&ui->theme_ctrl, &ui->draft_cfg, 1, 0);

    int ok = 1;
    const int orig_ifaces = node->config().iface_count;
    const int orig_peers = node->config().peer_count;

    /* 1. Settings checkbox, text edit, dropdown, and Save persistence */
    am_open_screen(ui, OYK_SCR_SETTINGS, 0);
    am_handle_action(ui, 302); /* Toggle Accept Incoming OFF in draft */
    if (ui->draft_cfg.accept_incoming != 0 || node->config().accept_incoming != 1) ok = 0;
    am_handle_action(ui, 700); /* Open Learned Policy dropdown */
    am_handle_action(ui, 750 + 3); /* BOTH (index 3 in OYK_CHOICE_LEARNED_NODE) */
    am_handle_action(ui, 600 + AMF_ALIAS);
    am_handle_key(ui, 'X');
    am_handle_action(ui, 330); /* Save */
    if (node->config().accept_incoming != 0 ||
        node->config().learned_peer_policy != OYK_LEARN_BOTH) {
        ok = 0;
    }

    /* 2. Add Interface Wizard Finish commits new interface */
    am_open_screen(ui, OYK_SCR_ADD_IFACE, 3);
    am_handle_action(ui, 200); /* axudp */
    am_handle_action(ui, 211); /* -> step 1 */
    am_handle_action(ui, 211); /* -> step 2 */
    am_handle_action(ui, 704); /* Learned Policy dropdown */
    am_handle_action(ui, 750 + 4); /* BOTH */
    am_handle_action(ui, 211); /* -> step 3 */
    am_handle_action(ui, 211); /* Finish */
    if (node->config().iface_count != orig_ifaces + 1) ok = 0;

    /* 3. Add Peer commits new peer */
    am_handle_action(ui, 333); /* Add Peer... */
    ui->focus_field = AMF_PEER_ID;
    am_handle_key(ui, 'P');
    am_handle_key(ui, '2');
    am_handle_key(ui, '\t');
    am_handle_key(ui, 'W');
    am_handle_key(ui, '1');
    am_handle_key(ui, 'A');
    am_handle_key(ui, 'W');
    am_handle_key(ui, '\t');
    const char* ep = "10.0.0.2:10093";
    for (int i = 0; ep[i]; ++i) am_handle_key(ui, ep[i]);
    am_handle_action(ui, 332); /* Save */
    if (node->config().peer_count != orig_peers + 1) ok = 0;

    /* 4. Help menu -> Terminal Hotkey Help */
    am_handle_menu_action(ui, OYK_ACT_TERM_HELP);
    if (ui->active_screen != OYK_SCR_TERM_HELP) ok = 0;

    delete ui;
    return ok;
}
