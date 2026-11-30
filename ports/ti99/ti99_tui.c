/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */
#include "ti99_tui.h"

#include <stdio.h>
#include <string.h>

/* TMS9918A / F18A attribute helpers: high nibble = FG, low nibble = BG */
#define TI99_ATTR_DESKTOP     0xF4U /* White on Dark Blue */
#define TI99_ATTR_TITLE       0x74U /* Cyan on Dark Blue */
#define TI99_ATTR_MENUBAR     0x1EU /* Black on Gray */
#define TI99_ATTR_MENUSEL     0x17U /* Black on Cyan */
#define TI99_ATTR_LIST_HDR    0x17U /* Black on Cyan */
#define TI99_ATTR_ALLOW       0xFCU /* White on Dark Green */
#define TI99_ATTR_DENY        0xF6U /* White on Dark Red */
#define TI99_ATTR_WARN        0x1BU /* Black on Light Yellow */
#define TI99_ATTR_ERR         0xF6U /* White on Dark Red */
#define TI99_ATTR_DLG         0xF1U /* White on Black */
#define TI99_ATTR_DLG_TITLE   0x71U /* Cyan on Black */
#define TI99_ATTR_CLOSE       0xF6U /* White on Dark Red */
#define TI99_ATTR_BTN         0x1EU /* Black on Gray */
#define TI99_ATTR_BTN_SEL     0x17U /* Black on Cyan */
#define TI99_ATTR_SHADOW      0xE1U /* Dim Gray on Black */

static const char *const kTi99LogoAscii[10] = {
    ".-------------.",
    "| .---------. |",
    "| | \\    _. | |",
    "| |  \\   /| | |",
    "| |   `-'   | |",
    "| | o.   .o | |",
    "| '---------' |",
    "|    O Y K    |",
    "|   N O D E   |",
    "'-------------'"
};

static void draw_box(Ti99VdpState *vdp, int r, int c, int h, int w,
                     const char *title, uint8_t attr, int with_close)
{
    int i;
    int j;
    uint8_t ttl_attr;
    if (h < 3 || w < 6) {
        return;
    }
    ttl_attr = ((attr & 0x0FU) == 0x01U) ? TI99_ATTR_DLG_TITLE : TI99_ATTR_TITLE;
    for (i = 0; i < h; ++i) {
        for (j = 0; j < w; ++j) {
            char ch = ' ';
            if (i == 0 && j == 0) {
                ch = TI99_GLYPH_TL;
            } else if (i == 0 && j == w - 1) {
                ch = TI99_GLYPH_TR;
            } else if (i == h - 1 && j == 0) {
                ch = TI99_GLYPH_BL;
            } else if (i == h - 1 && j == w - 1) {
                ch = TI99_GLYPH_BR;
            } else if (i == 0 || i == h - 1) {
                ch = TI99_GLYPH_H;
            } else if (j == 0 || j == w - 1) {
                ch = TI99_GLYPH_V;
            }
            ti99_vdp_putc(vdp, r + i, c + j, ch, attr);
        }
    }
    if (title && title[0] && w > 6) {
        char buf[68];
        int max_t = with_close ? (w - 9) : (w - 6);
        if (max_t > 60) {
            max_t = 60;
        }
        if (max_t > 1) {
            snprintf(buf, sizeof(buf), " %.*s ", max_t, title);
            ti99_vdp_puts(vdp, r, c + 2, buf, ttl_attr);
        }
    }
    if (with_close && w >= 10) {
        ti99_vdp_puts(vdp, r, c + w - 5, " X ", TI99_ATTR_CLOSE);
    }
}

static void draw_shadow(Ti99VdpState *vdp, int r, int c, int h, int w)
{
    int sr;
    int sc;
    if (!vdp || vdp->cols < 80) {
        return;
    }
    for (sr = r + 1; sr <= r + h && sr < (int)vdp->rows - 1; ++sr) {
        for (sc = c + w; sc < c + w + 2 && sc < (int)vdp->cols; ++sc) {
            vdp->attr[sr][sc] = TI99_ATTR_SHADOW;
        }
    }
    if (r + h < (int)vdp->rows - 1) {
        for (sc = c + 2; sc < c + w + 2 && sc < (int)vdp->cols; ++sc) {
            vdp->attr[r + h][sc] = TI99_ATTR_SHADOW;
        }
    }
}

static void draw_hsep(Ti99VdpState *vdp, int r, int c, int w, uint8_t attr)
{
    int j;
    ti99_vdp_putc(vdp, r, c, TI99_GLYPH_LT, attr);
    for (j = 1; j < w - 1; ++j) {
        ti99_vdp_putc(vdp, r, c + j, TI99_GLYPH_H, attr);
    }
    ti99_vdp_putc(vdp, r, c + w - 1, TI99_GLYPH_RT, attr);
}

static void draw_menu_bar(Ti99VdpState *vdp, int cols, int term_active, int menu_open)
{
    const char *hint = (cols >= 80)
        ? (term_active ? "F9:Console   F10:Menu " : "F9:Terminal  F10:Menu ")
        : (term_active ? "F9:Cons F10:Menu" : "F9:Term F10:Menu");
    int hlen = (int)strlen(hint);
    int hcol = cols - hlen;
    if (hcol < 16) {
        hcol = 16;
    }
    ti99_vdp_fill(vdp, 0, 0, 1, cols, ' ', TI99_ATTR_MENUBAR);
    ti99_vdp_puts(vdp, 0, 1, " Node ", (menu_open == 1) ? TI99_ATTR_MENUSEL : TI99_ATTR_MENUBAR);
    ti99_vdp_puts(vdp, 0, 8, " Help ", (menu_open == 2) ? TI99_ATTR_MENUSEL : TI99_ATTR_MENUBAR);
    ti99_vdp_puts(vdp, 0, hcol, hint, TI99_ATTR_MENUBAR);
}

static void draw_button_row(Ti99VdpState *vdp, int row, int col, int max_w,
                            const char *const *labels, int count, int focused_idx)
{
    int i;
    int x = col;
    char btn[32];
    ti99_vdp_fill(vdp, row, col, 1, max_w, ' ', TI99_ATTR_DLG);
    for (i = 0; i < count; ++i) {
        int bw;
        if (!labels[i]) {
            continue;
        }
        snprintf(btn, sizeof(btn), "  %s  ", labels[i]);
        bw = (int)strlen(btn);
        if (x + bw > col + max_w) {
            break;
        }
        ti99_vdp_puts(vdp, row, x, btn, (i == focused_idx) ? TI99_ATTR_BTN_SEL : TI99_ATTR_BTN);
        x += bw + 2;
    }
}

static void draw_settings_tabs(Ti99VdpState *vdp, int row, int col, int max_w,
                               int wide, int active_idx)
{
    static const char *const kTabsWide[8] = {
        "1:Node", "2:BBS", "3:CHAT", "4:Ifaces", "5:Peers", "6:Rig", "7:Prn", "8:Thm"
    };
    static const char *const kTabsNarrow[8] = {
        "1N", "2B", "3C", "4I", "5P", "6R", "7P", "8T"
    };
    int i;
    int x = col;
    char tb[20];
    ti99_vdp_fill(vdp, row, col, 1, max_w, ' ', TI99_ATTR_DLG);
    for (i = 0; i < 8; ++i) {
        int tw;
        const char *lbl = wide ? kTabsWide[i] : kTabsNarrow[i];
        snprintf(tb, sizeof(tb), " %s ", lbl);
        tw = (int)strlen(tb);
        if (x + tw > col + max_w) {
            break;
        }
        ti99_vdp_puts(vdp, row, x, tb, (i == active_idx) ? TI99_ATTR_MENUSEL : TI99_ATTR_MENUBAR);
        x += tw + (wide ? 1 : 0);
    }
}

static void render_main_console_ex(Ti99VdpState *vdp, const Ti99App *app, int menu_open)
{
    char line[82];
    int cols = (int)vdp->cols;
    int wide = (cols >= 80);
    int i;
    unsigned long up_h = (unsigned long)(app->node.uptime_sec / 3600UL);
    unsigned long up_m = (unsigned long)((app->node.uptime_sec % 3600UL) / 60UL);
    unsigned long up_s = (unsigned long)(app->node.uptime_sec % 60UL);

    ti99_vdp_clear(vdp, TI99_ATTR_DESKTOP);
    draw_menu_bar(vdp, cols, 0, menu_open);

    ti99_vdp_fill(vdp, 1, 0, 1, cols, ' ', TI99_ATTR_DESKTOP);
    if (wide) {
        snprintf(line, sizeof(line), " %s: %s (%s)  |  Up: %02lu:%02lu:%02lu  |  Active: %u",
                 OYK_PRODUCT_NAME, app->node.cfg.callsign, app->node.cfg.alias,
                 up_h, up_m, up_s, (unsigned)app->node.session_count);
    } else {
        snprintf(line, sizeof(line), " %s: %s (%s) Active:%u",
                 OYK_PRODUCT_NAME, app->node.cfg.callsign, app->node.cfg.alias,
                 (unsigned)app->node.session_count);
    }
    ti99_vdp_puts(vdp, 1, 0, line, TI99_ATTR_DESKTOP);

    if (wide) {
        const int lw = 44;
        const int rx = 43;
        const int rw = 37;
        draw_box(vdp, 2, 0, 7, lw, "Interfaces", TI99_ATTR_DESKTOP, 0);
        draw_box(vdp, 2, rx, 7, rw, "Last 5 New Callsigns Heard", TI99_ATTR_DESKTOP, 0);
        ti99_vdp_putc(vdp, 2, rx, TI99_GLYPH_TT, TI99_ATTR_DESKTOP);

        ti99_vdp_fill(vdp, 3, 1, 1, lw - 2, ' ', TI99_ATTR_LIST_HDR);
        ti99_vdp_puts(vdp, 3, 1, " Port    Type        Conn Status   RX/TX", TI99_ATTR_LIST_HDR);
        ti99_vdp_fill(vdp, 3, rx + 1, 1, rw - 2, ' ', TI99_ATTR_LIST_HDR);
        ti99_vdp_puts(vdp, 3, rx + 1, " #   Callsign   Port     Heard", TI99_ATTR_LIST_HDR);

        for (i = 0; i < (int)app->node.cfg.iface_count && i < 4; ++i) {
            const Ti99IfaceConfig *ifc = &app->node.cfg.ifaces[i];
            snprintf(line, sizeof(line), " %-7s %-11s 1    %-6s %lu/%lu",
                     ifc->name, ifc->driver, ifc->enabled ? "UP" : "DN",
                     (unsigned long)ifc->rx_packets, (unsigned long)ifc->tx_packets);
            ti99_vdp_puts(vdp, 4 + i, 1, line, TI99_ATTR_DESKTOP);
        }
        for (i = 0; i < (int)app->node.mheard_count && i < 4; ++i) {
            snprintf(line, sizeof(line), " %d.  %-10s %-8s 20:40:0%d",
                     i + 1, app->node.mheard[i],
                     (i == 0) ? "tipi0" : "rs232a", i + 1);
            ti99_vdp_puts(vdp, 4 + i, rx + 1, line, TI99_ATTR_DESKTOP);
        }

        draw_box(vdp, 9, 0, 6, 80, "Active Connections", TI99_ATTR_DESKTOP, 0);
        ti99_vdp_putc(vdp, 9, 0, TI99_GLYPH_LT, TI99_ATTR_DESKTOP);
        ti99_vdp_putc(vdp, 9, rx, TI99_GLYPH_BT, TI99_ATTR_DESKTOP);
        ti99_vdp_putc(vdp, 9, 79, TI99_GLYPH_RT, TI99_ATTR_DESKTOP);
        ti99_vdp_fill(vdp, 10, 1, 1, 78, ' ', TI99_ATTR_LIST_HDR);
        ti99_vdp_puts(vdp, 10, 1,
                      " ID   Callsign   Port     Dir      Since     State",
                      TI99_ATTR_LIST_HDR);
        for (i = 0; i < (int)app->node.session_count && i < 3; ++i) {
            const Ti99Session *ss = &app->node.sessions[i];
            snprintf(line, sizeof(line), " #%-3u %-10s %-8s %-8s %-9s %s",
                     (unsigned)ss->id, ss->callsign, ss->port_name,
                     ss->is_outbound ? "OUTBOUND" : "INBOUND",
                     ss->since_hms[0] ? ss->since_hms : "00:05:12", ss->state);
            ti99_vdp_puts(vdp, 11 + i, 1, line, TI99_ATTR_DESKTOP);
        }

        draw_box(vdp, 15, 0, 8, 80, "Node Activity Log", TI99_ATTR_DESKTOP, 0);
        ti99_vdp_putc(vdp, 15, 0, TI99_GLYPH_LT, TI99_ATTR_DESKTOP);
        ti99_vdp_putc(vdp, 15, 79, TI99_GLYPH_RT, TI99_ATTR_DESKTOP);
        for (i = 0; i < (int)app->node.log_count && i < 6; ++i) {
            ti99_vdp_puts(vdp, 16 + i, 2, app->node.logs[i], TI99_ATTR_DESKTOP);
        }
    } else {
        draw_box(vdp, 2, 0, 6, 40, "Interfaces", TI99_ATTR_DESKTOP, 0);
        for (i = 0; i < (int)app->node.cfg.iface_count && i < 3; ++i) {
            snprintf(line, sizeof(line), "%-7s %-11s %s",
                     app->node.cfg.ifaces[i].name,
                     app->node.cfg.ifaces[i].driver,
                     app->node.cfg.ifaces[i].enabled ? "UP" : "DN");
            ti99_vdp_puts(vdp, 3 + i, 2, line, TI99_ATTR_DESKTOP);
        }
        draw_box(vdp, 8, 0, 6, 40, "Last 5 New Callsigns Heard", TI99_ATTR_DESKTOP, 0);
        for (i = 0; i < (int)app->node.mheard_count && i < 4; ++i) {
            ti99_vdp_puts(vdp, 9 + i, 2, app->node.mheard[i], TI99_ATTR_DESKTOP);
        }
        draw_box(vdp, 14, 0, 5, 40, "Active Connections", TI99_ATTR_DESKTOP, 0);
        for (i = 0; i < (int)app->node.session_count && i < 3; ++i) {
            snprintf(line, sizeof(line), "%u %-10s %s",
                     (unsigned)app->node.sessions[i].id,
                     app->node.sessions[i].callsign,
                     app->node.sessions[i].state);
            ti99_vdp_puts(vdp, 15 + i, 2, line, TI99_ATTR_DESKTOP);
        }
        draw_box(vdp, 19, 0, 4, 40, "Node Activity Log", TI99_ATTR_DESKTOP, 0);
        if (app->node.log_count > 0) {
            ti99_vdp_puts(vdp, 20, 2, app->node.logs[app->node.log_count - 1], TI99_ATTR_DESKTOP);
        }
    }

    {
        const char *st_txt = (app->node.status_level >= 2U) ? "Error!"
                           : ((app->node.status_level == 1U) ? "Warning!" : "Ready.");
        uint8_t st_attr = (app->node.status_level >= 2U) ? TI99_ATTR_ERR
                        : ((app->node.status_level == 1U) ? TI99_ATTR_WARN : TI99_ATTR_MENUBAR);
        const char *inc = app->node.cfg.allow_incoming ? " INCOMING: ALLOW " : " INCOMING: DENY ";
        uint8_t inc_attr = app->node.cfg.allow_incoming ? TI99_ATTR_ALLOW : TI99_ATTR_DENY;
        int srow = (int)vdp->rows - 1;
        int inc_col = cols - (int)strlen(inc) - 1;
        if (inc_col < 1) {
            inc_col = 1;
        }
        ti99_vdp_fill(vdp, srow, 0, 1, cols, ' ', TI99_ATTR_MENUBAR);
        ti99_vdp_puts(vdp, srow, 1, st_txt, st_attr);
        ti99_vdp_puts(vdp, srow, inc_col, inc, inc_attr);
    }
}

static void render_local_terminal(Ti99VdpState *vdp, const Ti99App *app)
{
    char bar[82];
    int cols = (int)vdp->cols;
    int rows = (int)vdp->rows;
    int i;
    const char *eol_s = (app->term_eol == TI99_EOL_CRLF) ? "CRLF"
                      : ((app->term_eol == TI99_EOL_CR) ? "CR" : "LF");
    const char *remote = app->node.cfg.bbs_callsign[0] ? app->node.cfg.bbs_callsign : OYK_FIXTURE_LOCAL_BBS;

    ti99_vdp_clear(vdp, TI99_ATTR_DLG);
    draw_menu_bar(vdp, cols, 1, 0);

    for (i = 0; i < (int)app->term_count && i < rows - 3; ++i) {
        ti99_vdp_puts(vdp, 1 + i, 1, app->term_lines[i], TI99_ATTR_DLG);
    }

    ti99_vdp_fill(vdp, rows - 2, 0, 1, cols, ' ', TI99_ATTR_MENUBAR);
    ti99_vdp_puts(vdp, rows - 2, 1, "Ctrl-A Z:Help", TI99_ATTR_MENUBAR);
    snprintf(bar, sizeof(bar),
             (cols >= 80) ? "Connected (%s) | Echo:%s | %s"
                          : "Conn(%s) Echo:%s | %s",
             remote, app->term_echo ? "ON" : "OFF", eol_s);
    {
        int rcol = cols - (int)strlen(bar) - 1;
        if (rcol > 15) {
            ti99_vdp_puts(vdp, rows - 2, rcol, bar, TI99_ATTR_MENUBAR);
        }
    }

    ti99_vdp_fill(vdp, rows - 1, 0, 1, cols, ' ', TI99_ATTR_DLG);
    snprintf(bar, sizeof(bar), "> %s", app->term_input);
    ti99_vdp_puts(vdp, rows - 1, 0, bar, TI99_ATTR_DLG);
}

static int wrap_about_push_lines(char lines[][56], int max_lines, int width, const char *para)
{
    const char *p = para ? para : "";
    int count = 0;
    if (p[0] == '\0') {
        if (max_lines > 0) {
            lines[0][0] = '\0';
            return 1;
        }
        return 0;
    }
    while (*p && count < max_lines) {
        int len = (int)strlen(p);
        int take = (len <= width) ? len : width;
        if (len > width) {
            int sp = take;
            while (sp > 0 && p[sp] != ' ') {
                --sp;
            }
            if (sp > 0) {
                take = sp;
            }
        }
        if (take > 55) {
            take = 55;
        }
        memcpy(lines[count], p, (size_t)take);
        lines[count][take] = '\0';
        ++count;
        p += take;
        while (*p == ' ') {
            ++p;
        }
    }
    return count;
}

static void render_about_body(Ti99VdpState *vdp, const Ti99App *app,
                              int mr, int mc, int mh, int mw, int wide)
{
    int i;
    const char *const close_btn[1] = { "Close" };
    for (i = 0; i < 10 && i < mh - 5; ++i) {
        ti99_vdp_puts(vdp, mr + 2 + i, mc + 2, kTi99LogoAscii[i], TI99_ATTR_DLG);
    }
    if (wide) {
        static const char *const kParas[10] = {
            OYK_ABOUT_LINE1,
            OYK_ABOUT_STD_C99,
            OYK_ABOUT_MODULES,
            OYK_ABOUT_RADIO_STD,
            OYK_ABOUT_DATA_PROTO,
            "Gateway Protocols: TIPI TCP/UDP, RS232",
            "",
            OYK_ABOUT_COPYRIGHT,
            OYK_ABOUT_LICENSE,
            ""
        };
        char wrapped[24][56];
        int total = 0;
        int text_x = mc + 19;
        int avail_w = mw - 23;
        int body_h = mh - 5;
        int max_scroll;
        int scroll;
        int sb_col = mc + mw - 2;
        if (avail_w > 54) {
            avail_w = 54;
        }
        if (avail_w < 20) {
            avail_w = 20;
        }
        for (i = 0; i < 10 && total < 24; ++i) {
            total += wrap_about_push_lines(wrapped + total, 24 - total, avail_w, kParas[i]);
        }
        max_scroll = (total > body_h) ? (total - body_h) : 0;
        scroll = (int)app->about_scroll;
        if (scroll > max_scroll) {
            scroll = max_scroll;
        }
        for (i = 0; i < body_h && (scroll + i) < total; ++i) {
            ti99_vdp_puts(vdp, mr + 2 + i, text_x, wrapped[scroll + i], TI99_ATTR_DLG);
        }
        if (total > body_h && body_h >= 3) {
            int track = body_h - 2;
            int thumb_off = (max_scroll > 0) ? ((scroll * track) / (max_scroll + 1)) : 0;
            ti99_vdp_putc(vdp, mr + 2, sb_col, TI99_GLYPH_SB_U, TI99_ATTR_DLG_TITLE);
            for (i = 0; i < track; ++i) {
                ti99_vdp_putc(vdp, mr + 3 + i, sb_col,
                              (i == thumb_off) ? TI99_GLYPH_SB_TH : TI99_GLYPH_SB_TR,
                              TI99_ATTR_DLG_TITLE);
            }
            ti99_vdp_putc(vdp, mr + 2 + body_h - 1, sb_col, TI99_GLYPH_SB_D, TI99_ATTR_DLG_TITLE);
        }
    } else {
        ti99_vdp_puts(vdp, mr + 12, mc + 2, OYK_PRODUCT_NAME " TI-99/4A", TI99_ATTR_DLG);
    }
    draw_hsep(vdp, mr + mh - 3, mc, mw, TI99_ATTR_DLG);
    draw_button_row(vdp, mr + mh - 2, mc + 2, mw - 4, close_btn, 1, 0);
}

static void render_modal(Ti99VdpState *vdp, const Ti99App *app)
{
    int cols = (int)vdp->cols;
    int wide = (cols >= 80);
    int mr = 2;
    int mc = wide ? 3 : 1;
    int mh = 19;
    int mw = wide ? 74 : 38;
    char buf[82];
    int i;

    if (app->screen == TI99_SCR_MENU) {
        if (app->active_menu) {
            int hw = wide ? 32 : 30;
            draw_box(vdp, 1, 8, 5, hw, "Help", TI99_ATTR_DLG, 0);
            draw_shadow(vdp, 1, 8, 5, hw);
            ti99_vdp_puts(vdp, 2, 9, wide ? " [H] Terminal Hotkey Help...  " : " [H] Terminal Hotkey Help...", TI99_ATTR_MENUSEL);
            draw_hsep(vdp, 3, 8, hw, TI99_ATTR_DLG);
            ti99_vdp_puts(vdp, 4, 9, wide ? " [?] About OYK Node...        " : " [?] About OYK Node...      ", TI99_ATTR_DLG);
            return;
        }
        draw_box(vdp, 1, 0, 11, wide ? 34 : 30, "Node Menu", TI99_ATTR_DLG, 0);
        draw_shadow(vdp, 1, 0, 11, wide ? 34 : 30);
        ti99_vdp_puts(vdp, 2, 1, " [A] Allow Incoming Connections ", TI99_ATTR_MENUSEL);
        ti99_vdp_puts(vdp, 3, 1, " [D] Deny Incoming Connections  ", TI99_ATTR_DLG);
        draw_hsep(vdp, 4, 0, wide ? 34 : 30, TI99_ATTR_DLG);
        ti99_vdp_puts(vdp, 5, 1, " [T] Local Terminal...          ", TI99_ATTR_DLG);
        ti99_vdp_puts(vdp, 6, 1, " [F] Manage Files Area...       ", TI99_ATTR_DLG);
        ti99_vdp_puts(vdp, 7, 1, " [S] Settings...                ", TI99_ATTR_DLG);
        ti99_vdp_puts(vdp, 8, 1, " [B] Kick / Ban Users...        ", TI99_ATTR_DLG);
        draw_hsep(vdp, 9, 0, wide ? 34 : 30, TI99_ATTR_DLG);
        ti99_vdp_puts(vdp, 10, 1, " [Q] Exit Node                  ", TI99_ATTR_DLG);
        return;
    }

    if (app->screen == TI99_SCR_ABOUT) {
        mr = 3;
        mh = 15;
        mw = wide ? 74 : 38;
        mc = wide ? 3 : 1;
    } else if (app->screen == TI99_SCR_EXIT) {
        mr = 6;
        mh = 11;
        mw = wide ? 68 : 38;
        mc = wide ? 6 : 1;
    }

    draw_box(vdp, mr, mc, mh, mw, ti99_app_screen_title(app->screen), TI99_ATTR_DLG, 1);
    draw_shadow(vdp, mr, mc, mh, mw);

    switch (app->screen) {
    case TI99_SCR_SETTINGS:
    case TI99_SCR_SETTINGS_BBS:
    case TI99_SCR_SETTINGS_CHAT:
    case TI99_SCR_SETTINGS_IFACES:
    case TI99_SCR_PEERS:
    case TI99_SCR_SETTINGS_RIG:
    case TI99_SCR_SETTINGS_PRINTER:
    case TI99_SCR_THEME:
    {
        const char *const btns[2] = { "Save", "Cancel" };
        draw_settings_tabs(vdp, mr + 1, mc + 1, mw - 2, wide, (int)app->settings_tab);
        draw_hsep(vdp, mr + 2, mc, mw, TI99_ATTR_DLG);
        if (app->screen == TI99_SCR_SETTINGS) {
            snprintf(buf, sizeof(buf), "Callsign      : %s   Alias: %s",
                     app->node.cfg.callsign, app->node.cfg.alias);
            ti99_vdp_puts(vdp, mr + 4, mc + 2, buf, TI99_ATTR_DLG);
            snprintf(buf, sizeof(buf), "Terminal SSID : %u   T1: %us   N2: %u",
                     (unsigned)app->node.cfg.terminal_ssid,
                     (unsigned)app->node.cfg.t1_sec, (unsigned)app->node.cfg.n2_retries);
            ti99_vdp_puts(vdp, mr + 5, mc + 2, buf, TI99_ATTR_DLG);
            snprintf(buf, sizeof(buf), "Allow Incoming: %s",
                     app->node.cfg.allow_incoming ? "ON" : "OFF");
            ti99_vdp_puts(vdp, mr + 6, mc + 2, buf, TI99_ATTR_DLG);
        } else if (app->screen == TI99_SCR_SETTINGS_BBS) {
            snprintf(buf, sizeof(buf), "Enable BBS   : %s", app->node.cfg.bbs_enabled ? "ON" : "OFF");
            ti99_vdp_puts(vdp, mr + 4, mc + 2, buf, TI99_ATTR_DLG);
            snprintf(buf, sizeof(buf), "BBS Callsign : %s", app->node.cfg.bbs_callsign);
            ti99_vdp_puts(vdp, mr + 5, mc + 2, buf, TI99_ATTR_DLG);
            ti99_vdp_puts(vdp, mr + 6, mc + 2, "Files Area   : files", TI99_ATTR_DLG);
        } else if (app->screen == TI99_SCR_SETTINGS_CHAT) {
            snprintf(buf, sizeof(buf), "Enable CHAT   : %s", app->node.cfg.chat_enabled ? "ON" : "OFF");
            ti99_vdp_puts(vdp, mr + 4, mc + 2, buf, TI99_ATTR_DLG);
            snprintf(buf, sizeof(buf), "CHAT Callsign : %s", app->node.cfg.chat_callsign);
            ti99_vdp_puts(vdp, mr + 5, mc + 2, buf, TI99_ATTR_DLG);
            ti99_vdp_puts(vdp, mr + 6, mc + 2, "Default Topic : Lobby", TI99_ATTR_DLG);
        } else if (app->screen == TI99_SCR_SETTINGS_IFACES) {
            ti99_vdp_fill(vdp, mr + 3, mc + 1, 1, mw - 2, ' ', TI99_ATTR_LIST_HDR);
            ti99_vdp_puts(vdp, mr + 3, mc + 1, " ID      Type        Endpoint         Policy",
                          TI99_ATTR_LIST_HDR);
            for (i = 0; i < (int)app->node.cfg.iface_count && i < 6; ++i) {
                snprintf(buf, sizeof(buf), " %-7s %-11s %-16s IN/OUT",
                         app->node.cfg.ifaces[i].name,
                         app->node.cfg.ifaces[i].driver,
                         app->node.cfg.ifaces[i].endpoint);
                ti99_vdp_puts(vdp, mr + 4 + i, mc + 1, buf, (i == 0) ? TI99_ATTR_MENUSEL : TI99_ATTR_DLG);
            }
        } else if (app->screen == TI99_SCR_PEERS) {
            ti99_vdp_fill(vdp, mr + 3, mc + 1, 1, mw - 2, ' ', TI99_ATTR_LIST_HDR);
            ti99_vdp_puts(vdp, mr + 3, mc + 1, " ID      Callsign   Iface   Endpoint          In/Out",
                          TI99_ATTR_LIST_HDR);
            for (i = 0; i < (int)app->node.cfg.peer_count && i < 6; ++i) {
                snprintf(buf, sizeof(buf), " remote%d %-10s %-7s %-17s ON/ON",
                         i, app->node.cfg.peers[i].callsign,
                         app->node.cfg.peers[i].iface, app->node.cfg.peers[i].host);
                ti99_vdp_puts(vdp, mr + 4 + i, mc + 1, buf, (i == 0) ? TI99_ATTR_MENUSEL : TI99_ATTR_DLG);
            }
        } else if (app->screen == TI99_SCR_SETTINGS_RIG) {
            snprintf(buf, sizeof(buf), "Rig Control : %s", app->node.cfg.rig_enabled ? "ON" : "OFF");
            ti99_vdp_puts(vdp, mr + 4, mc + 2, buf, TI99_ATTR_DLG);
            snprintf(buf, sizeof(buf), "rigctld Host: %s:%u",
                     app->node.cfg.rig_host, (unsigned)app->node.cfg.rig_port);
            ti99_vdp_puts(vdp, mr + 5, mc + 2, buf, TI99_ATTR_DLG);
        } else if (app->screen == TI99_SCR_SETTINGS_PRINTER) {
            snprintf(buf, sizeof(buf), "Line Printer: %s", app->node.cfg.printer_enabled ? "ON" : "OFF");
            ti99_vdp_puts(vdp, mr + 4, mc + 2, buf, TI99_ATTR_DLG);
            snprintf(buf, sizeof(buf), "Protocol    : %s (%s)",
                     app->node.cfg.printer_driver, app->node.cfg.printer_dev);
            ti99_vdp_puts(vdp, mr + 5, mc + 2, buf, TI99_ATTR_DLG);
        } else {
            static const struct { const char *name; const char *hex; uint8_t sw; } kRoles[6] = {
                { "Background",     "#0000A8", 0x44U },
                { "Border",         "#55FFFF", 0x77U },
                { "Title Text",     "#FFFFFF", 0xFFU },
                { "Menu Bar",       "#CCCCCC", 0xEEU },
                { "Selection",      "#3BB021", 0xCCU },
                { "Warning Accent", "#D4C154", 0xAAU }
            };
            snprintf(buf, sizeof(buf), "Theme  : < %s >", app->node.cfg.theme_name);
            ti99_vdp_puts(vdp, mr + 3, mc + 2, buf, TI99_ATTR_DLG);
            ti99_vdp_fill(vdp, mr + 4, mc + 1, 1, mw - 2, ' ', TI99_ATTR_LIST_HDR);
            ti99_vdp_puts(vdp, mr + 4, mc + 2, "Role                      Color     Preview",
                          TI99_ATTR_LIST_HDR);
            for (i = 0; i < 6; ++i) {
                snprintf(buf, sizeof(buf), "%-24s  %-8s", kRoles[i].name, kRoles[i].hex);
                ti99_vdp_puts(vdp, mr + 5 + i, mc + 2, buf, (i == 0) ? TI99_ATTR_MENUSEL : TI99_ATTR_DLG);
                if (wide) {
                    ti99_vdp_puts(vdp, mr + 5 + i, mc + 40, "    ", kRoles[i].sw);
                }
            }
            ti99_vdp_puts(vdp, mr + 13, mc + 2, "Lt/Rt:Theme  S/F2:Save  Esc:Cancel", TI99_ATTR_DLG);
        }
        draw_hsep(vdp, mr + mh - 3, mc, mw, TI99_ATTR_DLG);
        draw_button_row(vdp, mr + mh - 2, mc + 2, mw - 4, btns, 2, 0);
        break;
    }

    case TI99_SCR_ADD_IFACE_1:
    {
        const char *const btns[3] = { "< Back", "Next >", "Cancel" };
        if (wide) {
            ti99_vdp_puts(vdp, mr, mc + mw - 21, " [##......] 1/4 ", TI99_ATTR_DLG_TITLE);
        }
        ti99_vdp_puts(vdp, mr + 2, mc + 2, "Step 1: Select Interface Driver", TI99_ATTR_DLG_TITLE);
        ti99_vdp_puts(vdp, mr + 4, mc + 3, "(*) axudp        TIPI AX.25 over UDP", TI99_ATTR_MENUSEL);
        ti99_vdp_puts(vdp, mr + 5, mc + 3, "( ) kiss-serial  RS232 Serial KISS TNC", TI99_ATTR_DLG);
        ti99_vdp_puts(vdp, mr + 6, mc + 3, "( ) kiss-tcp     TIPI KISS over TCP", TI99_ATTR_DLG);
        draw_hsep(vdp, mr + mh - 3, mc, mw, TI99_ATTR_DLG);
        draw_button_row(vdp, mr + mh - 2, mc + 2, mw - 4, btns, 3, 1);
        break;
    }

    case TI99_SCR_ADD_IFACE_2:
    {
        const char *const btns[3] = { "< Back", "Next >", "Cancel" };
        if (wide) {
            ti99_vdp_puts(vdp, mr, mc + mw - 21, " [####....] 2/4 ", TI99_ATTR_DLG_TITLE);
        }
        ti99_vdp_puts(vdp, mr + 2, mc + 2, "Step 2: Identity", TI99_ATTR_DLG_TITLE);
        ti99_vdp_puts(vdp, mr + 4, mc + 3, "Interface ID : tipi0", TI99_ATTR_DLG);
        ti99_vdp_puts(vdp, mr + 5, mc + 3, "Description  : TIPI UDP Radio Link", TI99_ATTR_DLG);
        draw_hsep(vdp, mr + mh - 3, mc, mw, TI99_ATTR_DLG);
        draw_button_row(vdp, mr + mh - 2, mc + 2, mw - 4, btns, 3, 1);
        break;
    }

    case TI99_SCR_ADD_IFACE_3:
    {
        const char *const btns[3] = { "< Back", "Next >", "Cancel" };
        if (wide) {
            ti99_vdp_puts(vdp, mr, mc + mw - 21, " [######..] 3/4 ", TI99_ATTR_DLG_TITLE);
        }
        ti99_vdp_puts(vdp, mr + 2, mc + 2, "Step 3: Endpoint & Policy", TI99_ATTR_DLG_TITLE);
        ti99_vdp_puts(vdp, mr + 4, mc + 3, "Bind Endpoint        : 0.0.0.0:10093", TI99_ATTR_DLG);
        ti99_vdp_puts(vdp, mr + 5, mc + 3, "Flow (kiss-serial)   : < hardware >", TI99_ATTR_DLG);
        ti99_vdp_puts(vdp, mr + 6, mc + 3, "Same-Iface Fwd       : OFF", TI99_ATTR_DLG);
        ti99_vdp_puts(vdp, mr + 7, mc + 3, "Learned Peer Policy  : < inherit >", TI99_ATTR_DLG);
        draw_hsep(vdp, mr + mh - 3, mc, mw, TI99_ATTR_DLG);
        draw_button_row(vdp, mr + mh - 2, mc + 2, mw - 4, btns, 3, 1);
        break;
    }

    case TI99_SCR_ADD_IFACE_4:
    {
        const char *const btns[3] = { "< Back", "Finish", "Cancel" };
        if (wide) {
            ti99_vdp_puts(vdp, mr, mc + mw - 21, " [########] 4/4 ", TI99_ATTR_DLG_TITLE);
        }
        ti99_vdp_puts(vdp, mr + 2, mc + 2, "Step 4: Review Configuration", TI99_ATTR_DLG_TITLE);
        ti99_vdp_puts(vdp, mr + 4, mc + 3, "Driver         : axudp", TI99_ATTR_DLG);
        ti99_vdp_puts(vdp, mr + 5, mc + 3, "Interface ID   : tipi0", TI99_ATTR_DLG);
        ti99_vdp_puts(vdp, mr + 6, mc + 3, "Bind Endpoint  : 0.0.0.0:10093", TI99_ATTR_DLG);
        draw_hsep(vdp, mr + mh - 3, mc, mw, TI99_ATTR_DLG);
        draw_button_row(vdp, mr + mh - 2, mc + 2, mw - 4, btns, 3, 1);
        break;
    }

    case TI99_SCR_EDIT_IFACE:
    {
        const char *const btns[2] = { "Save", "Cancel" };
        ti99_vdp_puts(vdp, mr + 2, mc + 2, "Interface            : tipi0 (axudp)", TI99_ATTR_DLG);
        ti99_vdp_puts(vdp, mr + 4, mc + 2, "Bind Endpoint        : 0.0.0.0:10093", TI99_ATTR_DLG);
        ti99_vdp_puts(vdp, mr + 5, mc + 2, "Flow (kiss-serial)   : < hardware >", TI99_ATTR_DLG);
        ti99_vdp_puts(vdp, mr + 6, mc + 2, "Same-Iface Fwd       : OFF", TI99_ATTR_DLG);
        ti99_vdp_puts(vdp, mr + 7, mc + 2, "Learned Peer Policy  : < inherit >", TI99_ATTR_DLG);
        draw_hsep(vdp, mr + mh - 3, mc, mw, TI99_ATTR_DLG);
        draw_button_row(vdp, mr + mh - 2, mc + 2, mw - 4, btns, 2, 0);
        break;
    }

    case TI99_SCR_EDIT_PEER:
    {
        const char *const btns[2] = { "Save", "Cancel" };
        ti99_vdp_puts(vdp, mr + 2, mc + 2, "Callsign       : " OYK_FIXTURE_REMOTE_NODE, TI99_ATTR_DLG);
        ti99_vdp_puts(vdp, mr + 4, mc + 2, "Host           : 12.34.56.78:10093", TI99_ATTR_DLG);
        ti99_vdp_puts(vdp, mr + 5, mc + 2, "Allow Inbound  : ON", TI99_ATTR_DLG);
        ti99_vdp_puts(vdp, mr + 6, mc + 2, "Allow Outbound : ON", TI99_ATTR_DLG);
        draw_hsep(vdp, mr + mh - 3, mc, mw, TI99_ATTR_DLG);
        draw_button_row(vdp, mr + mh - 2, mc + 2, mw - 4, btns, 2, 0);
        break;
    }

    case TI99_SCR_BANS:
    {
        const char *const btns_w[4] = { "Unban", "Kick...", "Ban...", "Close" };
        const char *const btns_n[4] = { "Unb", "Kick", "Ban", "Cls" };
        ti99_vdp_fill(vdp, mr + 2, mc + 1, 1, mw - 2, ' ', TI99_ATTR_LIST_HDR);
        ti99_vdp_puts(vdp, mr + 2, mc + 2, "Callsign   Type   Lift At          Reason", TI99_ATTR_LIST_HDR);
        if (app->node.ban_count == 0) {
            ti99_vdp_puts(vdp, mr + 4, mc + 2, "(no active bans)", TI99_ATTR_DLG);
        } else {
            for (i = 0; i < (int)app->node.ban_count && i < 6; ++i) {
                snprintf(buf, sizeof(buf), "%-10s %-6s permanent        %.22s",
                         app->node.bans[i].callsign,
                         app->node.bans[i].hard ? "HARD" : "SOFT",
                         app->node.bans[i].reason);
                ti99_vdp_puts(vdp, mr + 3 + i, mc + 2, buf, (i == 0) ? TI99_ATTR_MENUSEL : TI99_ATTR_DLG);
            }
        }
        draw_hsep(vdp, mr + mh - 3, mc, mw, TI99_ATTR_DLG);
        draw_button_row(vdp, mr + mh - 2, mc + 2, mw - 4,
                        wide ? btns_w : btns_n, 4, 1);
        break;
    }

    case TI99_SCR_KICK:
    {
        const char *const btns[2] = { "Kick", "Cancel" };
        int row_u = 0;
        ti99_vdp_fill(vdp, mr + 2, mc + 1, 1, mw - 2, ' ', TI99_ATTR_LIST_HDR);
        ti99_vdp_puts(vdp, mr + 2, mc + 2, "Callsign       Since", TI99_ATTR_LIST_HDR);
        for (i = 0; i < (int)app->node.session_count && row_u < 5; ++i) {
            if (app->node.sessions[i].is_local || app->node.sessions[i].is_outbound) {
                continue;
            }
            snprintf(buf, sizeof(buf), "%-14s %s",
                     app->node.sessions[i].callsign,
                     app->node.sessions[i].since_hms[0] ? app->node.sessions[i].since_hms : "00:05:12");
            ti99_vdp_puts(vdp, mr + 3 + row_u, mc + 2, buf,
                          (row_u == 0) ? TI99_ATTR_MENUSEL : TI99_ATTR_DLG);
            ++row_u;
        }
        ti99_vdp_puts(vdp, mr + 9, mc + 2, "Callsign : " OYK_FIXTURE_REMOTE_BASE, TI99_ATTR_DLG);
        ti99_vdp_puts(vdp, mr + 10, mc + 2, "Reason   : KICKED BY OPERATOR", TI99_ATTR_DLG);
        draw_hsep(vdp, mr + mh - 3, mc, mw, TI99_ATTR_DLG);
        draw_button_row(vdp, mr + mh - 2, mc + 2, mw - 4, btns, 2, 0);
        break;
    }

    case TI99_SCR_BAN:
    {
        const char *const btns[2] = { "Ban", "Cancel" };
        int row_u = 0;
        ti99_vdp_fill(vdp, mr + 2, mc + 1, 1, mw - 2, ' ', TI99_ATTR_LIST_HDR);
        ti99_vdp_puts(vdp, mr + 2, mc + 2, "Callsign       Since", TI99_ATTR_LIST_HDR);
        for (i = 0; i < (int)app->node.session_count && row_u < 4; ++i) {
            if (app->node.sessions[i].is_local || app->node.sessions[i].is_outbound) {
                continue;
            }
            snprintf(buf, sizeof(buf), "%-14s %s",
                     app->node.sessions[i].callsign,
                     app->node.sessions[i].since_hms[0] ? app->node.sessions[i].since_hms : "00:05:12");
            ti99_vdp_puts(vdp, mr + 3 + row_u, mc + 2, buf,
                          (row_u == 0) ? TI99_ATTR_MENUSEL : TI99_ATTR_DLG);
            ++row_u;
        }
        ti99_vdp_puts(vdp, mr + 8, mc + 2, "Callsign : " OYK_FIXTURE_REMOTE_BASE, TI99_ATTR_DLG);
        ti99_vdp_puts(vdp, mr + 9, mc + 2, "Reason   : BANNED BY OPERATOR", TI99_ATTR_DLG);
        ti99_vdp_puts(vdp, mr + 11, mc + 2, "Ban Type : (*) Soft   ( ) Hard", TI99_ATTR_DLG);
        ti99_vdp_puts(vdp, mr + 12, mc + 2, "Duration : permanent", TI99_ATTR_DLG);
        draw_hsep(vdp, mr + mh - 3, mc, mw, TI99_ATTR_DLG);
        draw_button_row(vdp, mr + mh - 2, mc + 2, mw - 4, btns, 2, 0);
        break;
    }

    case TI99_SCR_YAPP_UPLOAD:
    {
        const char *const btns[2] = { "Upload", "Cancel" };
        ti99_vdp_puts(vdp, mr + 2, mc + 2, "Source Path: files/", TI99_ATTR_DLG);
        ti99_vdp_fill(vdp, mr + 3, mc + 1, 1, mw - 2, ' ', TI99_ATTR_LIST_HDR);
        ti99_vdp_puts(vdp, mr + 3, mc + 2, "Filename                      Size", TI99_ATTR_LIST_HDR);
        ti99_vdp_puts(vdp, mr + 4, mc + 2, OYK_FIXTURE_YAPP_UP_PATH " (2480 B)", TI99_ATTR_MENUSEL);
        draw_hsep(vdp, mr + mh - 3, mc, mw, TI99_ATTR_DLG);
        draw_button_row(vdp, mr + mh - 2, mc + 2, mw - 4, btns, 2, 0);
        break;
    }

    case TI99_SCR_YAPP_DOWNLOAD:
    {
        const char *const btns[1] = { "Cancel" };
        ti99_vdp_puts(vdp, mr + 2, mc + 2, "File      : " OYK_FIXTURE_YAPP_DN_FILE, TI99_ATTR_DLG);
        ti99_vdp_puts(vdp, mr + 3, mc + 2, "Direction : Receiving via YAPP protocol", TI99_ATTR_DLG);
        ti99_vdp_puts(vdp, mr + 5, mc + 2, "Progress  : ################........ 64%", TI99_ATTR_ALLOW);
        ti99_vdp_puts(vdp, mr + 7, mc + 2, "Bytes     : 16384 / 25600 bytes", TI99_ATTR_DLG);
        draw_hsep(vdp, mr + mh - 3, mc, mw, TI99_ATTR_DLG);
        draw_button_row(vdp, mr + mh - 2, mc + 2, mw - 4, btns, 1, 0);
        break;
    }

    case TI99_SCR_EXIT:
    {
        const char *const btns_w[4] = { "Save & Exit", "Discard", "Review Peers", "Cancel" };
        const char *const btns_n[3] = { "Save", "Discard", "Cancel" };
        ti99_vdp_puts(vdp, mr + 2, mc + 2, "Auto-learned peers detected during this session.", TI99_ATTR_DLG);
        ti99_vdp_puts(vdp, mr + 3, mc + 2, "Save to config, discard, or review before exit?", TI99_ATTR_DLG);
        draw_hsep(vdp, mr + mh - 3, mc, mw, TI99_ATTR_DLG);
        draw_button_row(vdp, mr + mh - 2, mc + 2, mw - 4,
                        wide ? btns_w : btns_n, wide ? 4 : 3, 0);
        break;
    }

    case TI99_SCR_TERMINAL_HELP:
    {
        const char *const btns[1] = { "Close" };
        ti99_vdp_puts(vdp, mr + 2, mc + 2, "Command prefix: Ctrl-A", TI99_ATTR_DLG_TITLE);
        ti99_vdp_puts(vdp, mr + 4, mc + 2, "Z / ?    This Help", TI99_ATTR_DLG);
        ti99_vdp_puts(vdp, mr + 5, mc + 2, "B / T    Connect BBS / CHAT", TI99_ATTR_DLG);
        ti99_vdp_puts(vdp, mr + 6, mc + 2, "E        Cycle Line Ending (CR/LF/CRLF)", TI99_ATTR_DLG);
        ti99_vdp_puts(vdp, mr + 7, mc + 2, "X / F9   Return to Console", TI99_ATTR_DLG);
        draw_hsep(vdp, mr + mh - 3, mc, mw, TI99_ATTR_DLG);
        draw_button_row(vdp, mr + mh - 2, mc + 2, mw - 4, btns, 1, 0);
        break;
    }

    case TI99_SCR_FILES:
    {
        Ti99FileEntry inc[8];
        Ti99FileEntry fil[8];
        const char *const btns_w[4] = { "Upload", "Approve", "View", "Close" };
        const char *const btns_n[2] = { "Approve", "Close" };
        uint8_t ni = ti99_app_list_files(app, 0, inc, 8);
        uint8_t nf = ti99_app_list_files(app, 1, fil, 8);
        int mid = mw / 2;
        ti99_vdp_puts(vdp, mr + 1, mc + 2, "Incoming:", TI99_ATTR_MENUSEL);
        ti99_vdp_puts(vdp, mr + 1, mc + mid + 1, "Files:", TI99_ATTR_DLG_TITLE);
        ti99_vdp_fill(vdp, mr + 2, mc + 1, 1, mw - 2, ' ', TI99_ATTR_LIST_HDR);
        ti99_vdp_puts(vdp, mr + 2, mc + 2, "Name", TI99_ATTR_LIST_HDR);
        ti99_vdp_puts(vdp, mr + 2, mc + mid + 1, "Name", TI99_ATTR_LIST_HDR);
        for (i = 1; i < mh - 3; ++i) {
            ti99_vdp_putc(vdp, mr + i, mc + mid, TI99_GLYPH_V, TI99_ATTR_DLG);
        }
        for (i = 0; i < (int)ni && i < 8; ++i) {
            ti99_vdp_puts(vdp, mr + 3 + i, mc + 2, inc[i].name, (i == 0) ? TI99_ATTR_MENUSEL : TI99_ATTR_DLG);
        }
        for (i = 0; i < (int)nf && i < 8; ++i) {
            ti99_vdp_puts(vdp, mr + 3 + i, mc + mid + 1, fil[i].name, TI99_ATTR_DLG);
        }
        draw_hsep(vdp, mr + mh - 3, mc, mw, TI99_ATTR_DLG);
        draw_button_row(vdp, mr + mh - 2, mc + 2, mw - 4,
                        wide ? btns_w : btns_n, wide ? 4 : 2, 0);
        break;
    }

    case TI99_SCR_ABOUT:
        render_about_body(vdp, app, mr, mc, mh, mw, wide);
        break;

    default:
        break;
    }
}

void ti99_tui_render(Ti99VdpState *vdp, const Ti99App *app)
{
    if (!vdp || !app) {
        return;
    }
    if (app->screen == TI99_SCR_TERMINAL ||
        (app->screen == TI99_SCR_TERMINAL_HELP && app->term_help_from_term) ||
        app->screen == TI99_SCR_YAPP_UPLOAD ||
        app->screen == TI99_SCR_YAPP_DOWNLOAD) {
        render_local_terminal(vdp, app);
        if (app->screen != TI99_SCR_TERMINAL) {
            render_modal(vdp, app);
        }
        return;
    }
    render_main_console_ex(vdp, app, (app->screen == TI99_SCR_MENU) ? (app->active_menu ? 2 : 1) : 0);
    if (app->screen != TI99_SCR_MAIN) {
        render_modal(vdp, app);
    }
}
