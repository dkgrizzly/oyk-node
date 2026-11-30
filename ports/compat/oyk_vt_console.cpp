/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

#include "oyk_vt_console.hpp"
#include "oyk_rig.hpp"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void vt_str_copy(char* dst, size_t cap, const char* src) {
    if (!dst || cap == 0U) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1U;
    if (n > 0U) memcpy(dst, src, n);
    dst[n] = '\0';
}

static int vt_strieq_ci(const char* a, const char* b) {
    if (!a || !b) return 0;
    while (*a && *b) {
        char ca = *a++;
        char cb = *b++;
        if (ca >= 'a' && ca <= 'z') ca = static_cast<char>(ca - 32);
        if (cb >= 'a' && cb <= 'z') cb = static_cast<char>(cb - 32);
        if (ca != cb) return 0;
    }
    return (*a == *b) ? 1 : 0;
}

static oyk_u8 vt_cycle_lpol(oyk_u8 cur, int dir) {
    return static_cast<oyk_u8>((static_cast<int>(cur) + dir + 5) % 5);
}

static const char* vt_format_sgr(int slot, oyk_u32 fg_rgb, oyk_u32 bg_rgb,
                                 int use_bg, int bold, OykVtTermType tt) {
    static char bufs[12][32];
    char* b = bufs[slot % 12];
    if (tt >= OYK_VT_TERM_XTERM256) {
        int fg = oyk_rgb_to_xterm256(fg_rgb);
        if (use_bg) {
            int bg = oyk_rgb_to_xterm256(bg_rgb);
            sprintf(b, "\033[%s38;5;%d;48;5;%dm", bold ? "1;" : "", fg, bg);
        } else {
            sprintf(b, "\033[%s38;5;%dm", bold ? "1;" : "", fg);
        }
        return b;
    }
    int fg16 = oyk_rgb_to_ansi16(fg_rgb);
    int fgc = (fg16 < 8) ? (30 + fg16) : (82 + fg16);
    if (use_bg) {
        int bg16 = oyk_rgb_to_ansi16(bg_rgb);
        int bgc = (bg16 < 8) ? (40 + bg16) : (92 + bg16);
        sprintf(b, "\033[%s%d;%dm", bold ? "1;" : "", fgc, bgc);
    } else {
        sprintf(b, "\033[%s%dm", bold ? "1;" : "", fgc);
    }
    return b;
}

static void vt_push_lterm_line(char lines[32][200], int* count, const char* s) {
    if (!s || !count) return;
    if (*count < 32) {
        vt_str_copy(lines[*count], 200U, s);
        (*count)++;
    } else {
        for (int i = 1; i < 32; ++i) {
            memcpy(lines[i - 1], lines[i], 200U);
        }
        vt_str_copy(lines[31], 200U, s);
    }
}

static void vt_init_default_ops(OykVtPlatformOps* ops) {
    memset(ops, 0, sizeof(*ops));
    ops->enable_printer = 1;
    ops->has_flash_logging = 1;
    ops->has_storage_view = 1;
    ops->has_reboot_view = 1;
    ops->banner_prefix = OYK_PRODUCT_NAME;
    ops->lterm_init_banner = "*** " OYK_PRODUCT_NAME " Local Terminal (Ctrl+A Z:Help  Ctrl+A B:BBS  Ctrl+A T:Chat)";
    ops->about_std_line = OYK_ABOUT_STD_CPP98;
    ops->about_radio_line = OYK_ABOUT_RADIO_STD;
    ops->about_gw_line = OYK_ABOUT_GW_ALL;
    ops->about_notice_line = OYK_NOTICE_NONE;
    ops->driver_count = 5;
    ops->driver_names[0] = "axudp";
    ops->driver_names[1] = "axip";
    ops->driver_names[2] = "ppp";
    ops->driver_names[3] = "kiss-serial";
    ops->driver_names[4] = "kiss-bt";
    ops->driver_descs[0] = "AX.25 over UDP/IPv4";
    ops->driver_descs[1] = "AX.25 over raw IP proto 93";
    ops->driver_descs[2] = "Point-to-Point Protocol over UART serial";
    ops->driver_descs[3] = "KISS TNC over UART serial";
    ops->driver_descs[4] = "KISS TNC over Bluetooth";
    ops->driver_def_ep[0] = "0.0.0.0";
    ops->driver_def_ep[1] = "0.0.0.0";
    ops->driver_def_ep[2] = "ser0";
    ops->driver_def_ep[3] = "ser1";
    ops->driver_def_ep[4] = "bt0";
    ops->driver_def_port[0] = "10093";
    ops->driver_def_port[1] = "";
    ops->driver_def_port[2] = "115200";
    ops->driver_def_port[3] = "9600";
    ops->driver_def_port[4] = "9600";
    ops->menu_hw_label = " [P] Hardware Diagnostics...       ";
    ops->menu_storage_label = " [G] Storage Manager...            ";
    ops->menu_lora_label = NULL;
    ops->menu_reboot_label = " [U] Reboot / Bootloader...        ";
    ops->menu_passthru_label = " [V] VT100 Pass-Thru...           ";
    ops->reboot_modal_title = "Reboot / Bootloader";
    ops->reboot_btn_label = "Reboot";
    ops->reboot_warn_line = "System will disconnect active sessions before rebooting.";
    ops->reboot_idle_line = "Press Y or Enter to reboot, or Esc to cancel.";
    ops->reboot_pending_msg = "Rebooting system...";
    ops->reboot_drain_ms = 300UL;
}

OykVtConsole::OykVtConsole()
    : node_(NULL), tx_fn_(NULL), tx_ctx_(NULL),
      term_type_(OYK_VT_TERM_VT100), term_rows_(25), term_cols_(80), view_(OYK_VT_VIEW_CONSOLE),
      prompt_kind_(OYK_VTP_NONE), active_menu_(0), menu_sel_(0), help_menu_sel_(0), settings_tab_(0), settings_iface_field_(0),
      rig_prompt_sub_(0), theme_scroll_(0), theme_preview_dirty_(0), about_scroll_(0),
      files_focus_btn_(0), fm_preview_active_(0), storage_sel_(0),
      reboot_pending_(0), reboot_poweroff_(0), reboot_ms_(0), now_ms_(0),
      prompt_len_(0), yapp_dl_bytes_(OYK_FIXTURE_YAPP_DN_BYTES), yapp_dl_total_(OYK_FIXTURE_YAPP_DN_TOTAL),
      wiz_edit_idx_(0), wiz_step_(0), wiz_drv_(0), wiz_last_drv_(0),
      wiz_focus_(0), wiz_btn_(0), wiz_flags_(0), wiz_flow_(0),
      lterm_sid_(0), lterm_is_local_(0), lterm_opening_(0), lterm_scroll_(0),
      lterm_ctrl_a_(0), lterm_help_open_(0),
      lterm_line_count_(0), lterm_curline_len_(0), lterm_input_len_(0),
      esc_state_(0), esc_len_(0), x10_len_(0), mouse_enabled_(0), esc_ms_(0), last_ms_(0),
      battery_pct_(-1) {
    vt_init_default_ops(&ops_);
    memset(settings_sel_, 0, sizeof(settings_sel_));
    memset(&file_mgr_, 0, sizeof(file_mgr_));
    fm_preview_buf_[0] = '\0';
    oyk_config_init_default(&draft_);
    prompt_label_[0] = '\0';
    prompt_buf_[0] = '\0';
    status_fb_[0] = '\0';
    dialog_fb_[0] = '\0';
    vt_str_copy(yapp_dl_file_, sizeof(yapp_dl_file_), OYK_FIXTURE_YAPP_DN_FILE);
    oyk_kb_init(&kb_picker_, OYK_KB_MODE_KICK, 5);
    bans_btn_ = 1;
    ban_call_tmp_[0] = '\0';
    ban_iface_tmp_[0] = '\0';
    wiz_id_[0] = '\0';
    wiz_desc_[0] = '\0';
    wiz_ep_[0] = '\0';
    wiz_port_[0] = '\0';
    wiz_mask_[0] = '\0';
    wiz_peer_[0] = '\0';
    wiz_err_[0] = '\0';
    memset(lterm_lines_, 0, sizeof(lterm_lines_));
    lterm_curline_[0] = '\0';
    lterm_input_[0] = '\0';
    esc_buf_[0] = '\0';
    memset(x10_buf_, 0, sizeof(x10_buf_));
    render_scratch_[0] = '\0';
    tmp1_[0] = '\0';
    tmp2_[0] = '\0';
    oyk_term_eol_init(&lterm_eol_, OYK_TERM_EOL_CR, 1);
}

void OykVtConsole::set_ops(const OykVtPlatformOps* ops) {
    if (ops) {
        ops_ = *ops;
    } else {
        vt_init_default_ops(&ops_);
    }
    if (ops_.driver_count <= 0 || ops_.driver_count > 7) {
        ops_.driver_count = 5;
    }
}

void OykVtConsole::init(OykPortableNode* node, OykVtTxFn tx_fn, void* tx_ctx) {
    node_ = node;
    tx_fn_ = tx_fn;
    tx_ctx_ = tx_ctx;
    term_type_ = OYK_VT_TERM_VT100;
    term_rows_ = 25;
    term_cols_ = 80;
    view_ = OYK_VT_VIEW_CONSOLE;
    prompt_kind_ = OYK_VTP_NONE;
    mouse_enabled_ = 0;
    esc_state_ = 0;
    esc_len_ = 0;
    x10_len_ = 0;
    if (node_) draft_ = node_->config();
    lterm_line_count_ = 0;
    lterm_curline_len_ = 0;
    lterm_curline_[0] = '\0';
    lterm_scroll_ = 0;
    lterm_opening_ = 0;
    oyk_term_eol_init(&lterm_eol_, OYK_TERM_EOL_CR, 1);
    vt_push_lterm_line(lterm_lines_, &lterm_line_count_,
                       ops_.lterm_init_banner ? ops_.lterm_init_banner : "*** Local Terminal Ready");
}

const char* OykVtConsole::term_type_label() const {
    switch (term_type_) {
        case OYK_VT_TERM_VT220:    return "VT220";
        case OYK_VT_TERM_VT340:    return "VT340";
        case OYK_VT_TERM_XTERM256: return "xterm-256";
        default:                   return "VT100";
    }
}

void OykVtConsole::set_status_line(const char* s) {
    vt_str_copy(status_fb_, sizeof(status_fb_), s);
}

void OykVtConsole::set_dialog_fb(const char* s) {
    vt_str_copy(dialog_fb_, sizeof(dialog_fb_), s);
}

void OykVtConsole::write_str(const char* s) {
    if (tx_fn_ && s && s[0]) {
        tx_fn_(s, strlen(s), tx_ctx_);
    }
}

int OykVtConsole::settings_tab_count() const {
    return oyk_gui_settings_tab_count_ex(ops_.enable_printer);
}

int OykVtConsole::theme_tab_index() const {
    return settings_tab_count() - 1;
}

int OykVtConsole::is_monochrome_theme_mode() const {
    return (term_type_ == OYK_VT_TERM_VT100) ? 1 : 0;
}

const OykConfig* OykVtConsole::active_theme_cfg() const {
    if (view_ == OYK_VT_VIEW_SETTINGS && settings_tab_ == theme_tab_index() && theme_preview_dirty_) {
        return &draft_;
    }
    return node_ ? &node_->config() : NULL;
}

int OykVtConsole::modal_close_btn() const {
    return ops_.has_picocalc_hw ? 0 : 1;
}

const char* OykVtConsole::sgr_border() const {
    if (term_type_ < OYK_VT_TERM_VT220) {
        const OykConfig* c = active_theme_cfg();
        return (c && vt_strieq_ci(c->theme_name, "light")) ? "\033[7m" : "";
    }
    OykThemeConfig tc;
    oyk_theme_resolve_effective(active_theme_cfg(), 0, 1, &tc);
    return vt_format_sgr(0, tc.colors[OYK_TR_BORDER], tc.colors[OYK_TR_BG], 0, 0, term_type_);
}

const char* OykVtConsole::sgr_title() const {
    if (term_type_ < OYK_VT_TERM_VT220) return "\033[1m";
    OykThemeConfig tc;
    oyk_theme_resolve_effective(active_theme_cfg(), 0, 1, &tc);
    return vt_format_sgr(1, tc.colors[OYK_TR_ACCENT], tc.colors[OYK_TR_BG], 0, 1, term_type_);
}

const char* OykVtConsole::sgr_header() const {
    if (term_type_ < OYK_VT_TERM_VT220) return "\033[1m";
    OykThemeConfig tc;
    oyk_theme_resolve_effective(active_theme_cfg(), 0, 1, &tc);
    return vt_format_sgr(2, tc.colors[OYK_TR_HEADER_FG], tc.colors[OYK_TR_HEADER_BG], 1, 1, term_type_);
}

const char* OykVtConsole::sgr_menubar() const {
    if (term_type_ < OYK_VT_TERM_VT220) return "\033[7m";
    OykThemeConfig tc;
    oyk_theme_resolve_effective(active_theme_cfg(), 0, 1, &tc);
    return vt_format_sgr(3, tc.colors[OYK_TR_BUTTON_FG], tc.colors[OYK_TR_BUTTON_BG], 1, 0, term_type_);
}

const char* OykVtConsole::sgr_menusel() const {
    if (term_type_ < OYK_VT_TERM_VT220) return "\033[7m";
    OykThemeConfig tc;
    oyk_theme_resolve_effective(active_theme_cfg(), 0, 1, &tc);
    return vt_format_sgr(4, tc.colors[OYK_TR_SELECTION_FG], tc.colors[OYK_TR_SELECTION_BG], 1, 1, term_type_);
}

const char* OykVtConsole::sgr_list_hdr() const {
    if (term_type_ < OYK_VT_TERM_VT220) return "\033[1;7m";
    OykThemeConfig tc;
    oyk_theme_resolve_effective(active_theme_cfg(), 0, 1, &tc);
    return vt_format_sgr(5, tc.colors[OYK_TR_PANEL_FG], tc.colors[OYK_TR_PANEL_BG], 1, 1, term_type_);
}

const char* OykVtConsole::sgr_sel() const {
    if (term_type_ < OYK_VT_TERM_VT220) return "\033[7m";
    OykThemeConfig tc;
    oyk_theme_resolve_effective(active_theme_cfg(), 0, 1, &tc);
    return vt_format_sgr(6, tc.colors[OYK_TR_SELECTION_FG], tc.colors[OYK_TR_SELECTION_BG], 1, 1, term_type_);
}

const char* OykVtConsole::sgr_warn() const {
    if (term_type_ < OYK_VT_TERM_VT220) return "\033[1m";
    OykThemeConfig tc;
    oyk_theme_resolve_effective(active_theme_cfg(), 0, 1, &tc);
    return vt_format_sgr(7, tc.colors[OYK_TR_WARN], tc.colors[OYK_TR_STATUS_BG], 1, 1, term_type_);
}

const char* OykVtConsole::sgr_status_ok() const {
    if (term_type_ < OYK_VT_TERM_VT220) return "\033[7m";
    OykThemeConfig tc;
    oyk_theme_resolve_effective(active_theme_cfg(), 0, 1, &tc);
    return vt_format_sgr(8, tc.colors[OYK_TR_OK], tc.colors[OYK_TR_STATUS_BG], 1, 1, term_type_);
}

const char* OykVtConsole::sgr_status_deny() const {
    if (term_type_ < OYK_VT_TERM_VT220) return "\033[1;7m";
    OykThemeConfig tc;
    oyk_theme_resolve_effective(active_theme_cfg(), 0, 1, &tc);
    return vt_format_sgr(9, tc.colors[OYK_TR_ERROR], tc.colors[OYK_TR_STATUS_BG], 1, 1, term_type_);
}

const char* OykVtConsole::sgr_status_err() const {
    if (term_type_ < OYK_VT_TERM_VT220) return "\033[1;7m";
    OykThemeConfig tc;
    oyk_theme_resolve_effective(active_theme_cfg(), 0, 1, &tc);
    return vt_format_sgr(10, tc.colors[OYK_TR_ERROR], tc.colors[OYK_TR_STATUS_BG], 1, 1, term_type_);
}

OYK_NOINLINE void OykVtConsole::draw_box(int row, int col, int h, int w, const char* title,
                                         int clear_interior, int with_close) {
    if (h < 2 || w < 4) return;
    char line[160];
    int inner = w - 2;
    if (inner > 130) inner = 130;

    sprintf(line, "\033[%d;%dH%s\033(0l", row, col, sgr_border());
    write_str(line);
    for (int i = 0; i < inner; ++i) line[i] = 'q';
    line[inner] = 'k';
    line[inner + 1] = '\0';
    write_str(line);
    write_str("\033(B\033[0m");

    if (title && title[0] && inner > 4) {
        int max_t = with_close ? (inner - 9) : (inner - 4);
        if (max_t > 68) max_t = 68;
        if (max_t > 2) {
            sprintf(line, "\033[%d;%dH%s %.*s \033[0m", row, col + 2, sgr_title(), max_t, title);
            write_str(line);
        }
    }

    if (with_close && w >= 12) {
        int close_col = col + w - 5;
        const char* csgr = (term_type_ >= OYK_VT_TERM_VT220) ? "\033[1;37;41m" : "\033[7m";
        const char* clbl = (term_type_ >= OYK_VT_TERM_VT220) ? " X " : "[X]";
        sprintf(line, "\033[%d;%dH%s%s\033[0m", row, close_col, csgr, clbl);
        write_str(line);
    }

    for (int r = 1; r < h - 1; ++r) {
        if (clear_interior) {
            sprintf(line, "\033[%d;%dH%s\033(0x\033(B\033[0m%*s%s\033(0x\033(B\033[0m",
                    row + r, col, sgr_border(), inner, "", sgr_border());
        } else {
            sprintf(line, "\033[%d;%dH%s\033(0x\033(B\033[0m\033[%d;%dH%s\033(0x\033(B\033[0m",
                    row + r, col, sgr_border(), row + r, col + w - 1, sgr_border());
        }
        write_str(line);
    }

    sprintf(line, "\033[%d;%dH%s\033(0m", row + h - 1, col, sgr_border());
    write_str(line);
    for (int i = 0; i < inner; ++i) line[i] = 'q';
    line[inner] = 'j';
    line[inner + 1] = '\0';
    write_str(line);
    write_str("\033(B\033[0m");
}

OYK_NOINLINE void OykVtConsole::draw_shadow(int row, int col, int h, int w) {
    if (h < 2 || w < 4) return;
    const int max_cols = term_cols_;
    const int max_rows = term_rows_;
    const char* sattr = (term_type_ >= OYK_VT_TERM_VT220) ? "\033[0;90;40m" : "\033[0m";
    int r_end = row + h;
    int c_right = col + w;
    if (c_right <= max_cols) {
        int rw = (c_right + 1 <= max_cols) ? 2 : 1;
        for (int r = row + 1; r <= r_end && r < max_rows; ++r) {
            if (r < 1) continue;
            sprintf(render_scratch_, "\033[%d;%dH%s\033(0%s\033(B\033[0m",
                    r, c_right, sattr, (rw == 2) ? "aa" : "a");
            write_str(render_scratch_);
        }
    }
    if (r_end >= 1 && r_end < max_rows) {
        int bx = col + 2;
        if (bx <= max_cols) {
            int bw = w - 2;
            if (bx + bw - 1 > max_cols) bw = max_cols - bx + 1;
            if (bw > 0) {
                if (bw > 134) bw = 134;
                for (int i = 0; i < bw; ++i) tmp1_[i] = 'a';
                tmp1_[bw] = '\0';
                sprintf(render_scratch_, "\033[%d;%dH%s\033(0%s\033(B\033[0m",
                        r_end, bx, sattr, tmp1_);
                write_str(render_scratch_);
            }
        }
    }
}

void OykVtConsole::draw_hdiv(int row, int col, int w) {
    if (w < 4) return;
    char line[160];
    int inner = w - 2;
    if (inner > 130) inner = 130;
    sprintf(line, "\033[%d;%dH%s\033(0t", row, col, sgr_border());
    write_str(line);
    for (int i = 0; i < inner; ++i) line[i] = 'q';
    line[inner] = 'u';
    line[inner + 1] = '\0';
    write_str(line);
    write_str("\033(B\033[0m");
}

void OykVtConsole::tui_get_size_cb(void* ctx, int* out_rows, int* out_cols) {
    const OykVtConsole* c = static_cast<const OykVtConsole*>(ctx);
    if (out_rows) *out_rows = c ? c->term_rows_ : 25;
    if (out_cols) *out_cols = c ? c->term_cols_ : 80;
}

OYK_NOINLINE void OykVtConsole::tui_put_text_cb(void* ctx, int row, int col, int max_w, int style, const char* text) {
    OykVtConsole* c = static_cast<OykVtConsole*>(ctx);
    if (!c || max_w <= 0) return;
    if (max_w > 132) max_w = 132;
    const char* sgr = "\033[0m";
    switch (style) {
        case OYK_TUI_STYLE_BORDER:
        case OYK_TUI_STYLE_DLG_BORDER: sgr = c->sgr_border(); break;
        case OYK_TUI_STYLE_TITLE:      sgr = c->sgr_title(); break;
        case OYK_TUI_STYLE_HEADER:     sgr = c->sgr_header(); break;
        case OYK_TUI_STYLE_STATUS:
        case OYK_TUI_STYLE_MENU_BAR:
        case OYK_TUI_STYLE_DLG_BAR:    sgr = c->sgr_menubar(); break;
        case OYK_TUI_STYLE_MENU_SEL:
        case OYK_TUI_STYLE_DLG_SEL:    sgr = c->sgr_sel(); break;
        case OYK_TUI_STYLE_LIST_HDR:   sgr = c->sgr_list_hdr(); break;
        case OYK_TUI_STYLE_OK:
        case OYK_TUI_STYLE_ALLOW:      sgr = c->sgr_status_ok(); break;
        case OYK_TUI_STYLE_DENY:       sgr = c->sgr_status_deny(); break;
        case OYK_TUI_STYLE_WARN:       sgr = c->sgr_warn(); break;
        case OYK_TUI_STYLE_ERROR:      sgr = c->sgr_status_err(); break;
        case OYK_TUI_STYLE_CLOSE_BTN:
            sgr = (c->term_type_ >= OYK_VT_TERM_VT220) ? "\033[1;37;41m" : "\033[7m";
            break;
        default: sgr = "\033[0m"; break;
    }
    const char* txt = text ? text : "";
    sprintf(c->render_scratch_, "\033[%d;%dH%s%-*.*s\033[0m", row + 1, col + 1, sgr, max_w, max_w, txt);
    c->write_str(c->render_scratch_);
}

void OykVtConsole::tui_put_box_cb(void* ctx, int top, int left, int h, int w,
                                  int /*bdr*/, int /*fill*/, int fill_interior) {
    OykVtConsole* c = static_cast<OykVtConsole*>(ctx);
    if (c) c->draw_box(top + 1, left + 1, h, w, NULL, fill_interior, 0);
}

void OykVtConsole::tui_put_hdiv_cb(void* ctx, int row, int left, int w, int /*style*/) {
    OykVtConsole* c = static_cast<OykVtConsole*>(ctx);
    if (c) c->draw_hdiv(row + 1, left + 1, w);
}

void OykVtConsole::tui_put_shadow_cb(void* ctx, int top, int left, int h, int w) {
    OykVtConsole* c = static_cast<OykVtConsole*>(ctx);
    if (c) c->draw_shadow(top + 1, left + 1, h, w);
}

OykTuiBackend OykVtConsole::make_tui_backend() {
    OykTuiBackend b;
    memset(&b, 0, sizeof(b));
    b.ctx = this;
    b.get_size = OykVtConsole::tui_get_size_cb;
    b.put_text = OykVtConsole::tui_put_text_cb;
    b.put_box = OykVtConsole::tui_put_box_cb;
    b.put_hdiv = OykVtConsole::tui_put_hdiv_cb;
    b.put_shadow = OykVtConsole::tui_put_shadow_cb;
    b.is_monochrome = is_monochrome_theme_mode();
    return b;
}

void OykVtConsole::send_size_probe() {
    write_str("\033[s\033[999;999H\033[6n\033[u");
}

void OykVtConsole::on_usb_connect() {
    term_type_ = OYK_VT_TERM_VT100;
    term_rows_ = 25;
    term_cols_ = 80;
    mouse_enabled_ = 0;
    esc_state_ = 0;
    esc_len_ = 0;
    x10_len_ = 0;
    write_str("\033[c\033[>c");
    send_size_probe();
    render();
}

void OykVtConsole::disable_mouse() {
    if (mouse_enabled_) {
        mouse_enabled_ = 0;
        write_str("\033[?1006l\033[?1000l");
    }
}

void OykVtConsole::render() {
    if (!node_ || !tx_fn_) return;
    if (term_type_ >= OYK_VT_TERM_VT220) {
        write_str("\033[?25l");
    }
    switch (view_) {
        case OYK_VT_VIEW_LOCAL_TERM:    render_local_term(); break;
        case OYK_VT_VIEW_FILES:         render_console(); render_files(); break;
        case OYK_VT_VIEW_RIG:           render_console(); render_rig(); break;
        case OYK_VT_VIEW_SETTINGS:      render_console(); render_settings(); break;
        case OYK_VT_VIEW_STORAGE:
            render_console();
            if (ops_.render_storage_view) ops_.render_storage_view(ops_.plat_ctx, this);
            break;
        case OYK_VT_VIEW_HW:
            render_console();
            if (ops_.render_hw_view) ops_.render_hw_view(ops_.plat_ctx, this);
            break;
        case OYK_VT_VIEW_LORA:
            render_console();
            if (ops_.render_lora_view) ops_.render_lora_view(ops_.plat_ctx, this);
            break;
        case OYK_VT_VIEW_REBOOT:        render_console(); render_reboot(); break;
        case OYK_VT_VIEW_ABOUT:         render_console(); render_about(); break;
        case OYK_VT_VIEW_YAPP_UPLOAD:   render_local_term(); render_yapp_upload(); break;
        case OYK_VT_VIEW_YAPP_DOWNLOAD: render_local_term(); render_yapp_download(); break;
        case OYK_VT_VIEW_MENU:          render_console(); render_menu(); break;
        default:                        render_console(); break;
    }
    if (prompt_kind_ == OYK_VTP_ADD_WIZARD) render_wizard_modal();
    else if (prompt_kind_ == OYK_VTP_EDIT_IFACE) render_edit_iface_modal();
    else if (prompt_kind_ == OYK_VTP_EDIT_PEER) render_edit_peer_modal();
    else if (prompt_kind_ == OYK_VTP_TERM_SID) render_terminate_modal();
    else if (prompt_kind_ == OYK_VTP_BANS) render_bans_modal();
    else if (prompt_kind_ == OYK_VTP_KICK || prompt_kind_ == OYK_VTP_BAN_CALL) render_kick_ban_picker_modal();
    else if (prompt_kind_ == OYK_VTP_CONFIRM_FORMAT) render_confirm_format_modal();
    else if (prompt_kind_ == OYK_VTP_SET_TEXT ||
             prompt_kind_ == OYK_VTP_LTERM_CONNECT ||
             prompt_kind_ == OYK_VTP_FM_UPLOAD ||
             prompt_kind_ == OYK_VTP_FM_MKDIR ||
             prompt_kind_ == OYK_VTP_FM_RENAME ||
             prompt_kind_ == OYK_VTP_RIG_INPUT) render_text_prompt();
    else if ((view_ == OYK_VT_VIEW_LOCAL_TERM || view_ == OYK_VT_VIEW_CONSOLE) && lterm_help_open_) render_local_term_help_modal();
}

OYK_NOINLINE void OykVtConsole::render_console() {
    char call_s[16], al_s[16], suf[48];
    oyk_format_callsign(&node_->config().callsign, call_s, sizeof(call_s));
    if (node_->config().alias.base[0]) {
        oyk_format_callsign(&node_->config().alias, al_s, sizeof(al_s));
    } else {
        al_s[0] = '\0';
    }
    suf[0] = '\0';
    if (ops_.format_banner_suffix) {
        ops_.format_banner_suffix(ops_.plat_ctx, ops_.has_picocalc_hw, battery_pct_, suf, sizeof(suf));
    }

    OykTuiConsoleLayout lay;
    oyk_tui_compute_console_layout(term_rows_, term_cols_, &lay);
    const int ncols = lay.cols;

    write_str("\033[H\033[2J");
    {
        OykTuiBackend mb = make_tui_backend();
        oyk_tui_draw_menu_bar_ex(&mb, ncols, 0, (view_ == OYK_VT_VIEW_MENU) ? (active_menu_ + 1) : 0, NULL);
    }

    if (al_s[0]) {
        sprintf(tmp1_, " %s: %s (%s) | Up:%lus | C:%d%s%s",
                ops_.banner_prefix ? ops_.banner_prefix : OYK_PRODUCT_NAME,
                call_s, al_s,
                static_cast<unsigned long>(node_->uptime_seconds()),
                node_->total_active_connections(),
                suf[0] ? " | " : "", suf);
    } else {
        sprintf(tmp1_, " %s: %s | Up:%lus | C:%d%s%s",
                ops_.banner_prefix ? ops_.banner_prefix : OYK_PRODUCT_NAME,
                call_s,
                static_cast<unsigned long>(node_->uptime_seconds()),
                node_->total_active_connections(),
                suf[0] ? " | " : "", suf);
    }
    sprintf(render_scratch_, "\033[2;1H%s%-*.*s\033[0m", sgr_header(), ncols, ncols, tmp1_);
    write_str(render_scratch_);

    if (lay.too_small) {
        sprintf(render_scratch_, "\033[4;2HTerminal too small (%dx%d). Minimum: 60x16.", ncols, lay.rows);
        write_str(render_scratch_);
        return;
    }

    draw_box(lay.iface_box.top + 1, lay.iface_box.left + 1,
             lay.iface_box.h, lay.iface_box.w, "Interfaces", 0, 0);
    draw_box(lay.heard_box.top + 1, lay.heard_box.left + 1,
             lay.heard_box.h, lay.heard_box.w, "Last 5 New Callsigns Heard", 0, 0);
    sprintf(render_scratch_, "\033[%d;%dH%s\033(0w\033(B\033[0m",
            lay.heard_box.top + 1, lay.heard_box.left + 1, sgr_border());
    write_str(render_scratch_);

    const int iw = lay.iface_box.w - 2;
    const int hw = lay.heard_box.w - 2;
    const int il = lay.iface_box.left + 2;
    const int hl = lay.heard_box.left + 2;
    const int top_hdr_row = lay.iface_box.top + 2;

    sprintf(tmp1_, " %-8s %-11s %-2s %-15s", "Port", "Type", "C", "Status");
    sprintf(tmp2_, " %-2s %-9s %-7s %-8s", "#", "Callsign", "Iface", "Time");
    sprintf(render_scratch_, "\033[%d;%dH%s%-*.*s\033[0m\033[%d;%dH%s%-*.*s\033[0m",
            top_hdr_row, il, sgr_list_hdr(), iw, iw, tmp1_,
            top_hdr_row, hl, sgr_list_hdr(), hw, hw, tmp2_);
    write_str(render_scratch_);

    const int top_vis = (lay.iface_vis_rows > lay.heard_vis_rows) ? lay.iface_vis_rows : lay.heard_vis_rows;
    for (int i = 0; i < top_vis; ++i) {
        if (i < lay.iface_vis_rows && i < node_->iface_count()) {
            const OykIfaceRuntime& r = node_->iface(i);
            sprintf(tmp1_, " %-8.8s %-11.11s %-2d %-15.15s",
                    r.cfg.id, r.cfg.type, node_->active_connections_on(i), r.status);
        } else {
            tmp1_[0] = '\0';
        }
        if (i < lay.heard_vis_rows && i < node_->new_heard_count()) {
            const OykNewHeard& nh = node_->new_heard(i);
            sprintf(tmp2_, " %d %-9.9s %-7.7s %-8.8s", i + 1, nh.callsign, nh.iface_id, nh.time_hms);
        } else {
            tmp2_[0] = '\0';
        }
        sprintf(render_scratch_, "\033[%d;%dH%-*.*s\033[%d;%dH%-*.*s",
                top_hdr_row + 1 + i, il, iw, iw, tmp1_,
                top_hdr_row + 1 + i, hl, hw, hw, tmp2_);
        write_str(render_scratch_);
    }

    sprintf(tmp1_, "Active Connections (%d) | Bans: %d",
            node_->total_active_connections(), node_->ban_count());
    draw_box(lay.conn_box.top + 1, lay.conn_box.left + 1,
             lay.conn_box.h, lay.conn_box.w, tmp1_, 0, 0);
    const int cw = lay.conn_box.w - 2;
    sprintf(tmp1_, " %-4s %-10s %-8s %-8s %-43s", "#", "Callsign", "Iface", "Since", "Service / Role");
    sprintf(render_scratch_, "\033[%d;%dH%s%-*.*s\033[0m",
            lay.conn_box.top + 2, lay.conn_box.left + 2, sgr_list_hdr(), cw, cw, tmp1_);
    write_str(render_scratch_);

    int shown = 0;
    for (int i = 0; i < node_->max_sessions() && shown < lay.conn_vis_rows; ++i) {
        const OykSession& s = node_->session_slot(i);
        if (s.state == OYK_SESS_CONNECTED) {
            oyk_format_callsign(&s.remote_call, tmp2_, 16U);
            const char* role = s.restricted_ban ? "BAN NOTICE"
                                                : (s.in_bbs ? "BBS"
                                                            : (s.in_chat ? "CHAT"
                                                                         : (s.is_local_term ? "LOCAL TERM" : "NODE SHELL")));
            sprintf(tmp1_, " #%-3lu %-10.10s %-8.8s %-8.8s %-43.43s",
                    static_cast<unsigned long>(s.id), tmp2_,
                    (s.iface_idx >= 0) ? node_->iface(s.iface_idx).cfg.id : "local",
                    s.since_hms, role);
            sprintf(render_scratch_, "\033[%d;%dH%-*.*s",
                    lay.conn_box.top + 3 + shown, lay.conn_box.left + 2, cw, cw, tmp1_);
            write_str(render_scratch_);
            ++shown;
        }
    }
    for (int r = shown; r < lay.conn_vis_rows; ++r) {
        sprintf(render_scratch_, "\033[%d;%dH%-*.*s",
                lay.conn_box.top + 3 + r, lay.conn_box.left + 2, cw, cw,
                (r == 0 && shown == 0) ? " (no active connections)" : "");
        write_str(render_scratch_);
    }

    draw_box(lay.log_box.top + 1, lay.log_box.left + 1,
             lay.log_box.h, lay.log_box.w, "Node Activity Log", 0, 0);
    const int lw = lay.log_box.w - 2;
    const int lvis = lay.log_vis_rows;
    const int tot_logs = node_->console_log_count();
    const int start_log = (tot_logs > lvis) ? (tot_logs - lvis) : 0;
    for (int i = 0; i < lvis; ++i) {
        const char* ln = ((start_log + i) < tot_logs) ? node_->console_log_line(start_log + i) : "";
        sprintf(render_scratch_, "\033[%d;%dH%-*.*s", lay.log_box.top + 2 + i, lay.log_box.left + 2, lw, lw, ln ? ln : "");
        write_str(render_scratch_);
    }

    OykTuiBackend b = make_tui_backend();
    const int st_lvl = node_->status_level();
    const char* left_txt = status_fb_[0] ? status_fb_ : oyk_gui_status_text(st_lvl);
    oyk_tui_draw_status_bar_ex(&b, lay.status_row, ncols, st_lvl, left_txt, node_->accept_incoming(), 0);
}

void OykVtConsole::build_menu_entries(const char* out_labels[16], int out_keys[16],
                                      int out_is_sep[16], int* out_total, int* out_act_count) const {
    int n = 0;
    out_labels[n] = " [A] Allow Incoming Connections   "; out_keys[n] = 'a'; out_is_sep[n] = 0; ++n;
    out_labels[n] = " [D] Deny Incoming Connections    "; out_keys[n] = 'd'; out_is_sep[n] = 0; ++n;
    out_labels[n] = NULL;                                 out_keys[n] = 0;   out_is_sep[n] = 1; ++n;
    out_labels[n] = " [L] Local Terminal...            "; out_keys[n] = 'l'; out_is_sep[n] = 0; ++n;
    if (ops_.has_passthru && ops_.menu_passthru_label) {
        out_labels[n] = ops_.menu_passthru_label;         out_keys[n] = 'v'; out_is_sep[n] = 0; ++n;
    }
    out_labels[n] = " [F] Manage Files Area...         "; out_keys[n] = 'f'; out_is_sep[n] = 0; ++n;
    out_labels[n] = " [R] Radio Control...             "; out_keys[n] = 'r'; out_is_sep[n] = 0; ++n;
    out_labels[n] = " [S] Settings...                  "; out_keys[n] = 's'; out_is_sep[n] = 0; ++n;
    out_labels[n] = " [B] Kick / Ban Users...          "; out_keys[n] = 'b'; out_is_sep[n] = 0; ++n;
    if (ops_.has_lora_view && ops_.menu_lora_label) {
        out_labels[n] = ops_.menu_lora_label;             out_keys[n] = 'k'; out_is_sep[n] = 0; ++n;
    }
    if (ops_.has_hw_view && ops_.menu_hw_label) {
        out_labels[n] = ops_.menu_hw_label;               out_keys[n] = 'p'; out_is_sep[n] = 0; ++n;
    }
    if (ops_.has_storage_view && ops_.menu_storage_label) {
        out_labels[n] = ops_.menu_storage_label;          out_keys[n] = 'g'; out_is_sep[n] = 0; ++n;
    }
    if (ops_.has_reboot_view && ops_.menu_reboot_label) {
        out_labels[n] = ops_.menu_reboot_label;           out_keys[n] = 'u'; out_is_sep[n] = 0; ++n;
    }
    out_labels[n] = NULL;                                 out_keys[n] = 0;   out_is_sep[n] = 1; ++n;
    out_labels[n] = " [X] Close Menu                   "; out_keys[n] = 'x'; out_is_sep[n] = 0; ++n;
    int acts = 0;
    for (int i = 0; i < n; ++i) {
        if (!out_is_sep[i]) ++acts;
    }
    if (out_total) *out_total = n;
    if (out_act_count) *out_act_count = acts;
}

OYK_NOINLINE void OykVtConsole::render_menu() {
    if (active_menu_ == 1) {
        OykTuiBackend hb = make_tui_backend();
        oyk_tui_draw_help_menu(&hb, help_menu_sel_);
        return;
    }
    const char* labels[16];
    int keys[16], seps[16];
    int total = 0, acts = 0;
    build_menu_entries(labels, keys, seps, &total, &acts);
    const int box_h = total + 2;
    draw_box(2, 2, box_h, 36, "Node Menu", 1, 0);
    draw_shadow(2, 2, box_h, 36);
    int act_idx = 0;
    for (int i = 0; i < total; ++i) {
        int r = 3 + i;
        if (seps[i]) {
            draw_hdiv(r, 2, 36);
        } else {
            sprintf(render_scratch_, "\033[%d;3H%s%.34s\033[0m",
                    r, (act_idx == menu_sel_) ? sgr_menusel() : "", labels[i]);
            write_str(render_scratch_);
            ++act_idx;
        }
    }
}

int OykVtConsole::settings_tab_item_count(int tab) const {
    const int th_tab = theme_tab_index();
    if (tab == 0) return ops_.has_flash_logging ? 12 : 11;
    if (tab == 1) return 8;
    if (tab == 2) return 6;
    if (tab == 3) return draft_.iface_count;
    if (tab == 4) return draft_.peer_count;
    if (tab == th_tab) return is_monochrome_theme_mode() ? 1 : OYK_THEME_COLOR_COUNT;
    return 6;
}

OYK_NOINLINE void OykVtConsole::render_settings_node_tab(int top, int left) {
    static const char* const kNodeLabels[12] = {
        "Node Callsign", "Node Alias", "Terminal SSID (0-15)",
        "Welcome Message", "Info Message",
        "Allow Incoming (Default)", "Learned Peer Policy", "New User Welcome",
        "Interfaces File", "Peers File", "Themes File", "Allow Logging to Flash"
    };
    const int cnt = settings_tab_item_count(0);
    for (int i = 0; i < cnt && i < 12; ++i) {
        char val[48], cs[16];
        val[0] = '\0';
        if (i == 0) oyk_format_callsign(&draft_.callsign, val, sizeof(val));
        else if (i == 1) { if (draft_.alias.base[0]) oyk_format_callsign(&draft_.alias, val, sizeof(val)); else strcpy(val, "(none)"); }
        else if (i == 2) { OykCallsign tc; oyk_config_resolved_terminal_callsign(&draft_, &tc); oyk_format_callsign(&tc, cs, sizeof(cs)); sprintf(val, "%u (%s)", static_cast<unsigned int>(draft_.terminal_ssid), cs); }
        else if (i == 3) vt_str_copy(val, 41U, draft_.welcome_text);
        else if (i == 4) vt_str_copy(val, 41U, draft_.info_text);
        else if (i == 5) strcpy(val, draft_.accept_incoming ? "[ON]" : "[OFF]");
        else if (i == 6) strcpy(val, oyk_format_learned_policy(draft_.learned_peer_policy));
        else if (i == 7) { if (draft_.new_user_welcome[0]) vt_str_copy(val, 41U, draft_.new_user_welcome); else strcpy(val, "(use default)"); }
        else if (i == 8) { if (draft_.interfaces_file[0]) vt_str_copy(val, 41U, draft_.interfaces_file); else strcpy(val, "<inline>"); }
        else if (i == 9) { if (draft_.peers_file[0]) vt_str_copy(val, 41U, draft_.peers_file); else strcpy(val, "<inline>"); }
        else if (i == 10) { if (draft_.themes_file[0]) vt_str_copy(val, 41U, draft_.themes_file); else strcpy(val, "<inline>"); }
        else strcpy(val, draft_.allow_flash_logging ? "[ON]" : "[OFF]");

        sprintf(render_scratch_, "\033[%d;%dH%s %-26.26s : %-40.40s\033[0m",
                top + 3 + i, left + 2, (i == settings_sel_[0]) ? sgr_sel() : "", kNodeLabels[i], val);
        write_str(render_scratch_);
    }
}

OYK_NOINLINE void OykVtConsole::render_settings_theme_tab(int top, int left, int w) {
    const int th_tab = theme_tab_index();
    if (is_monochrome_theme_mode()) {
        int is_inv = vt_strieq_ci(draft_.theme_name, "light") ? 1 : 0;
        const char* mlbl = oyk_gui_theme_mono_label(is_inv, 1);
        sprintf(render_scratch_, "\033[%d;%dHTheme Mode : < %-12.12s >",
                top + 4, left + 3, mlbl);
        write_str(render_scratch_);
        sprintf(render_scratch_, "\033[%d;%dH%s%-70.70s\033[0m",
                top + 17, left + 2, sgr_warn(),
                dialog_fb_[0] ? dialog_fb_ : "Press Lt/Rt to toggle Normal/Inverted.");
        write_str(render_scratch_);
        draw_hdiv(top + 18, left, w);
        sprintf(render_scratch_, "\033[%d;%dH%s %-70.70s \033[0m",
                top + 19, left + 1, sgr_menubar(), "Lt/Rt:Theme  S/F2:Save  Esc:Cancel");
        write_str(render_scratch_);
        return;
    }

    const char* active = draft_.theme_name[0] ? draft_.theme_name : "dark";
    OykThemeConfig pal;
    oyk_theme_resolve_effective(&draft_, 0, 1, &pal);
    sprintf(render_scratch_, "\033[%d;%dHTheme  : < %-18.18s > (%s)",
            top + 3, left + 2, active,
            oyk_theme_is_builtin(active) ? "Built-in" : "Custom");
    write_str(render_scratch_);
    sprintf(render_scratch_, "\033[%d;%dH%s %-24s %-12s %-10s \033[0m",
            top + 4, left + 2, sgr_list_hdr(),
            oyk_gui_table_column(OYK_TBL_THEME, 0),
            oyk_gui_table_column(OYK_TBL_THEME, 1),
            oyk_gui_table_column(OYK_TBL_THEME, 2));
    write_str(render_scratch_);
    const int vis_rows = 11;
    int sel = settings_sel_[th_tab];
    if (sel < theme_scroll_) theme_scroll_ = sel;
    if (sel >= theme_scroll_ + vis_rows) theme_scroll_ = sel - vis_rows + 1;
    for (int r = 0; r < vis_rows && (theme_scroll_ + r) < OYK_THEME_COLOR_COUNT; ++r) {
        int idx = theme_scroll_ + r;
        char hx[12];
        oyk_theme_format_hex(pal.colors[idx], hx, sizeof(hx));
        sprintf(render_scratch_, "\033[%d;%dH%s %-24.24s %-12.12s\033[0m ",
                top + 5 + r, left + 2,
                (idx == sel) ? sgr_sel() : "",
                oyk_theme_role_label(idx), hx);
        write_str(render_scratch_);
        write_str(vt_format_sgr(11, pal.colors[idx], pal.colors[idx], 1, 0, term_type_));
        write_str("    \033[0m");
    }
    if (wiz_btn_) {
        sprintf(render_scratch_, "\033[%d;%dH%s (#RRGGBB): %s %-12.12s \033[0m",
                top + 17, left + 2, oyk_theme_role_label(sel), sgr_sel(), wiz_id_);
        write_str(render_scratch_);
        draw_hdiv(top + 18, left, w);
        sprintf(render_scratch_, "\033[%d;%dH%s %-70.70s \033[0m",
                top + 19, left + 1, sgr_menubar(), "Enter:Apply Hex  Esc:Cancel Edit");
        write_str(render_scratch_);
        return;
    }
    sprintf(render_scratch_, "\033[%d;%dH%s%-70.70s\033[0m",
            top + 17, left + 2, sgr_warn(),
            dialog_fb_[0] ? dialog_fb_ : "Live preview active (unsaved). Press S/F2 to save or Esc to revert.");
    write_str(render_scratch_);
    draw_hdiv(top + 18, left, w);
    sprintf(render_scratch_, "\033[%d;%dH%s %-70.70s \033[0m",
            top + 19, left + 1, sgr_menubar(), "Lt/Rt:Theme  Enter:Edit  X:Del  S/F2:Save  Esc:Cancel");
    write_str(render_scratch_);
}

OYK_NOINLINE void OykVtConsole::render_settings_list_tab(int top, int left) {
    if (settings_tab_ == 3) {
        sprintf(render_scratch_, "\033[%d;%dH%s %-8s %-13s %-21s %-23s\033[0m",
                top + 3, left + 2, sgr_list_hdr(), "ID", "Type", "Dev/Host", "Port/Baud");
        write_str(render_scratch_);
        if (draft_.iface_count == 0) {
            sprintf(render_scratch_, "\033[%d;%dH (no interfaces configured; press N to add)", top + 4, left + 2);
            write_str(render_scratch_);
        } else {
            for (int i = 0; i < draft_.iface_count && i < 12; ++i) {
                const OykIfaceConfig& ic = draft_.ifaces[i];
                const char* loc = ic.device[0] ? ic.device : ic.host;
                char pb[28];
                sprintf(pb, "%u/%lu", static_cast<unsigned int>(ic.port), static_cast<unsigned long>(ic.baud));
                sprintf(render_scratch_, "\033[%d;%dH%s %-8.8s %-13.13s %-21.21s %-23.23s\033[0m",
                        top + 4 + i, left + 2, (i == settings_sel_[3]) ? sgr_sel() : "",
                        ic.id, ic.type, loc, pb);
                write_str(render_scratch_);
            }
        }
        sprintf(render_scratch_, "\033[%d;%dH%s %-70.70s \033[0m",
                top + 19, left + 1, sgr_menubar(), "N/A:New  Enter/E:Edit  D:Del  S/F2:Save  Esc:Cancel");
        write_str(render_scratch_);
    } else {
        sprintf(render_scratch_, "\033[%d;%dH%s %-9s %-9s %-7s %-20s %-7s %-11s\033[0m",
                top + 3, left + 2, sgr_list_hdr(), "ID", "Callsign", "Iface", "Endpoint", "ACL", "Tag");
        write_str(render_scratch_);
        if (draft_.peer_count == 0) {
            sprintf(render_scratch_, "\033[%d;%dH (no peers configured; press A to add)", top + 4, left + 2);
            write_str(render_scratch_);
        } else {
            for (int i = 0; i < draft_.peer_count && i < 12; ++i) {
                const OykPeerConfig& pc = draft_.peers[i];
                char ep[26], acl[10];
                if (pc.host[0] && pc.port > 0) sprintf(ep, "%.14s:%u", pc.host, static_cast<unsigned int>(pc.port));
                else if (pc.host[0]) sprintf(ep, "%.19s", pc.host);
                else strcpy(ep, "(any)");
                sprintf(acl, "%s/%s", pc.allow_inbound ? "IN" : "--", pc.allow_outbound ? "OUT" : "---");
                sprintf(render_scratch_, "\033[%d;%dH%s %-9.9s %-9.9s %-7.7s %-20.20s %-7.7s %-11.11s\033[0m",
                        top + 4 + i, left + 2, (i == settings_sel_[4]) ? sgr_sel() : "",
                        pc.id, pc.callsign, pc.interface_id, ep, acl,
                        pc.auto_learned ? "[AUTO]" : "");
                write_str(render_scratch_);
            }
        }
        sprintf(render_scratch_, "\033[%d;%dH%s %-70.70s \033[0m",
                top + 19, left + 1, sgr_menubar(), "A:Add  E:Edit  D:Del  I:In  O:Out  K:KeepAuto  S/F2:Save  Esc:Back");
        write_str(render_scratch_);
    }
}

OYK_NOINLINE void OykVtConsole::render_settings() {
    static const char* const kBbsLabels[8] = {
        "Enable Packet BBS", "BBS SSID (0-15)", "Callsign Override", "BBS Alias",
        "Enable BBS Files Area", "Files Area Root Path", "Mail Storage Path", "BBS Welcome Message"
    };
    static const char* const kChatLabels[6] = {
        "Enable Multi-User CHAT", "CHAT SSID (0-15)", "Callsign Override", "CHAT Alias",
        "Default Topic", "CHAT Welcome Message"
    };
    static const char* const kRigLabels[6] = {
        "Enable Rig Control", "Protocol (rigctl/radiofoundry)", "Radio Host / IP",
        "Port (4532 / 4191)", "Poll Interval (sec)", "RadioFoundry Notify"
    };
    static const char* const kPrnLabels[6] = {
        "Enable Line Printer", "Device (usb-printer/serN)", "Protocol (generic/mx80/escp2)",
        "Serial Baud Rate", "Printer Log Mask (0x..)", "Condensed 132-Col Mode"
    };

    const int ntabs = settings_tab_count();
    const int th_tab = theme_tab_index();
    OykTuiRect mr;
    oyk_tui_center_modal(term_rows_, term_cols_, 21, 74, &mr);
    const int top = mr.top + 1;
    const int left = mr.left + 1;
    draw_box(top, left, mr.h, mr.w, "Node Settings", 1, modal_close_btn());
    draw_shadow(top, left, mr.h, mr.w);
    {
        OykTuiBackend tb = make_tui_backend();
        const char* tab_titles[8];
        for (int t = 0; t < ntabs && t < 8; ++t) {
            tab_titles[t] = oyk_gui_settings_tab_title_ex(t, ops_.enable_printer, 1, 1);
        }
        oyk_tui_draw_tabs(&tb, mr.top + 1, mr.left + 1, mr.w - 2, tab_titles, ntabs, settings_tab_);
    }
    draw_hdiv(top + 2, left, mr.w);

    if (settings_tab_ == th_tab) {
        render_settings_theme_tab(top, left, mr.w);
        return;
    }
    if (settings_tab_ == 0) {
        render_settings_node_tab(top, left);
    } else if (settings_tab_ == 3 || settings_tab_ == 4) {
        render_settings_list_tab(top, left);
        sprintf(render_scratch_, "\033[%d;%dH%s%-70.70s\033[0m",
                top + 17, left + 2, sgr_warn(),
                dialog_fb_[0] ? dialog_fb_ : "Edit settings, then press S or F2 to Save & Apply.");
        write_str(render_scratch_);
        draw_hdiv(top + 18, left, mr.w);
        return;
    } else {
        int cnt = settings_tab_item_count(settings_tab_);
        const char* const* labels = (settings_tab_ == 1) ? kBbsLabels
                                  : ((settings_tab_ == 2) ? kChatLabels
                                                          : ((settings_tab_ == 5) ? kRigLabels : kPrnLabels));
        for (int i = 0; i < cnt && i < 12; ++i) {
            char val[48], cs[16];
            val[0] = '\0';
            if (settings_tab_ == 1) {
                if (i == 0) strcpy(val, draft_.bbs_enabled ? "[ON]" : "[OFF]");
                else if (i == 1) { OykCallsign bc; oyk_config_resolved_bbs_callsign(&draft_, &bc); oyk_format_callsign(&bc, cs, sizeof(cs)); sprintf(val, "%u (%s)", static_cast<unsigned int>(draft_.bbs_ssid), cs); }
                else if (i == 2) { if (draft_.bbs_callsign.base[0]) oyk_format_callsign(&draft_.bbs_callsign, val, sizeof(val)); else strcpy(val, "(auto)"); }
                else if (i == 3) { if (draft_.bbs_alias.base[0]) oyk_format_callsign(&draft_.bbs_alias, val, sizeof(val)); else strcpy(val, "(none)"); }
                else if (i == 4) strcpy(val, draft_.bbs_files_enabled ? "[ON]" : "[OFF]");
                else if (i == 5) vt_str_copy(val, 41U, draft_.bbs_files_path);
                else if (i == 6) vt_str_copy(val, 41U, draft_.bbs_mail_path);
                else vt_str_copy(val, 41U, draft_.bbs_welcome);
            } else if (settings_tab_ == 2) {
                if (i == 0) strcpy(val, draft_.chat_enabled ? "[ON]" : "[OFF]");
                else if (i == 1) { OykCallsign cc; oyk_config_resolved_chat_callsign(&draft_, &cc); oyk_format_callsign(&cc, cs, sizeof(cs)); sprintf(val, "%u (%s)", static_cast<unsigned int>(draft_.chat_ssid), cs); }
                else if (i == 2) { if (draft_.chat_callsign.base[0]) oyk_format_callsign(&draft_.chat_callsign, val, sizeof(val)); else strcpy(val, "(auto)"); }
                else if (i == 3) { if (draft_.chat_alias.base[0]) oyk_format_callsign(&draft_.chat_alias, val, sizeof(val)); else strcpy(val, "(none)"); }
                else if (i == 4) vt_str_copy(val, 41U, draft_.chat_topic);
                else vt_str_copy(val, 41U, draft_.chat_welcome);
            } else if (settings_tab_ == 5) {
                if (i == 0) strcpy(val, draft_.rig_enabled ? "[ON]" : "[OFF]");
                else if (i == 1) vt_str_copy(val, 41U, draft_.rig_protocol[0] ? draft_.rig_protocol : "none");
                else if (i == 2) vt_str_copy(val, 41U, draft_.rig_host);
                else if (i == 3) sprintf(val, "%u", static_cast<unsigned int>(draft_.rig_port));
                else if (i == 4) sprintf(val, "%u", static_cast<unsigned int>(draft_.rig_poll_sec));
                else strcpy(val, draft_.rig_notify ? "[ON]" : "[OFF]");
            } else {
                if (i == 0) strcpy(val, draft_.printer_enabled ? "[ON]" : "[OFF]");
                else if (i == 1) vt_str_copy(val, 41U, draft_.printer_device[0] ? draft_.printer_device : "(none)");
                else if (i == 2) vt_str_copy(val, 41U, draft_.printer_protocol[0] ? draft_.printer_protocol : "generic");
                else if (i == 3) sprintf(val, "%lu", static_cast<unsigned long>(draft_.printer_baud ? draft_.printer_baud : 9600UL));
                else if (i == 4) sprintf(val, "0x%lX", static_cast<unsigned long>(draft_.printer_level));
                else strcpy(val, draft_.printer_condensed ? "[ON]" : "[OFF]");
            }
            sprintf(render_scratch_, "\033[%d;%dH%s %-26.26s : %-40.40s\033[0m",
                    top + 3 + i, left + 2, (i == settings_sel_[settings_tab_]) ? sgr_sel() : "", labels[i], val);
            write_str(render_scratch_);
        }
    }
    sprintf(render_scratch_, "\033[%d;%dH%s%-70.70s\033[0m",
            top + 17, left + 2, sgr_warn(),
            dialog_fb_[0] ? dialog_fb_ : "Edit settings, then press S or F2 to Save & Apply.");
    write_str(render_scratch_);
    draw_hdiv(top + 18, left, mr.w);
    sprintf(render_scratch_, "\033[%d;%dH%s %-70.70s \033[0m",
            top + 19, left + 1, sgr_menubar(),
            ops_.enable_printer ? "Tab/1-8:Tabs  Up/Dn:Select  Enter/E:Edit  S/F2:Save  Esc:Cancel"
                                : "Tab/1-7:Tabs  Up/Dn:Select  Enter/E:Edit  S/F2:Save  Esc:Cancel");
    write_str(render_scratch_);
}

void OykVtConsole::refresh_files_lists() {
    if (!node_) return;
    char froot[128];
    oyk_config_resolve_bbs_files(&node_->config(), froot, sizeof(froot));
    if (strcmp(file_mgr_.files.root, froot) != 0 || !file_mgr_.inc.root[0]) {
        oyk_gui_filemgr_init(&file_mgr_, OYK_FIXTURE_INCOMING_DIR, froot);
    } else {
        oyk_gui_filemgr_refresh(&file_mgr_);
    }
}

void OykVtConsole::render_files() {
    OykTuiBackend b = make_tui_backend();
    oyk_tui_draw_dual_pane_modal_ex(&b, term_rows_, term_cols_, &file_mgr_,
                                    files_focus_btn_, "Manage BBS Files Area",
                                    fm_preview_buf_, fm_preview_active_,
                                    modal_close_btn());
}

void OykVtConsole::open_yapp_upload() {
    refresh_files_lists();
    file_mgr_.active_pane = 1;
    view_ = OYK_VT_VIEW_YAPP_UPLOAD;
}

void OykVtConsole::open_yapp_download(const char* filename, oyk_u32 transferred, oyk_u32 total) {
    vt_str_copy(yapp_dl_file_, sizeof(yapp_dl_file_),
                (filename && filename[0]) ? filename : OYK_FIXTURE_YAPP_DN_FILE);
    yapp_dl_bytes_ = transferred;
    yapp_dl_total_ = (total > 0UL) ? total : OYK_FIXTURE_YAPP_DN_TOTAL;
    view_ = OYK_VT_VIEW_YAPP_DOWNLOAD;
}

OYK_NOINLINE void OykVtConsole::render_yapp_upload() {
    OykTuiRect mr;
    oyk_tui_center_modal(term_rows_, term_cols_, 17, 68, &mr);
    const int top = mr.top + 1, left = mr.left + 1;
    draw_box(top, left, mr.h, mr.w, oyk_gui_screen_title(OYK_SCR_YAPP_UPLOAD), 1, modal_close_btn());
    draw_shadow(top, left, mr.h, mr.w);
    const OykGuiFilePane& p = file_mgr_.files;
    sprintf(render_scratch_, "\033[%d;%dHSource Path : files/%s", top + 2, left + 2, p.rel);
    write_str(render_scratch_);
    sprintf(render_scratch_, "\033[%d;%dH%s %-42s %-14s \033[0m",
            top + 3, left + 2, sgr_list_hdr(), "Filename", "Size");
    write_str(render_scratch_);
    int vis = 8;
    for (int i = 0; i < vis && i < p.count; ++i) {
        const OykBbsDirEntry& e = p.entries[i];
        char sz[16];
        if (e.is_parent) strcpy(sz, "<UP>");
        else if (e.is_dir) strcpy(sz, "<DIR>");
        else sprintf(sz, "%lu B", static_cast<unsigned long>(e.size));
        sprintf(render_scratch_, "\033[%d;%dH%s %-42.42s %-14.14s \033[0m",
                top + 4 + i, left + 2, (i == p.sel) ? sgr_sel() : "", e.name, sz);
        write_str(render_scratch_);
    }
    draw_hdiv(top + mr.h - 3, left, mr.w);
    OykTuiBackend b = make_tui_backend();
    OykTuiButton btns[2];
    btns[0].label = "Upload"; btns[0].enabled = 1;
    btns[1].label = "Cancel"; btns[1].enabled = 1;
    oyk_tui_draw_button_row(&b, mr.top + mr.h - 2, mr.left + 2, mr.w - 4,
                            btns, 2, 0, "Enter:Upload  Esc:Cancel");
}

OYK_NOINLINE void OykVtConsole::render_yapp_download() {
    OykTuiRect mr;
    oyk_tui_center_modal(term_rows_, term_cols_, 13, 64, &mr);
    const int top = mr.top + 1, left = mr.left + 1;
    draw_box(top, left, mr.h, mr.w, oyk_gui_screen_title(OYK_SCR_YAPP_DOWNLOAD), 1, modal_close_btn());
    draw_shadow(top, left, mr.h, mr.w);

    int pct = (yapp_dl_total_ > 0UL)
        ? static_cast<int>((yapp_dl_bytes_ * 100UL) / yapp_dl_total_)
        : OYK_FIXTURE_YAPP_DN_PCT;
    if (pct > 100) pct = 100;
    char bar[32];
    int filled = (pct * 24) / 100;
    for (int i = 0; i < 24; ++i) bar[i] = (i < filled) ? '#' : '.';
    bar[24] = '\0';

    sprintf(render_scratch_, "\033[%d;%dHFile     : %s", top + 2, left + 3, yapp_dl_file_);
    write_str(render_scratch_);
    sprintf(render_scratch_, "\033[%d;%dHDirection: Receiving via YAPP protocol", top + 3, left + 3);
    write_str(render_scratch_);
    sprintf(render_scratch_, "\033[%d;%dHProgress : [%s] %d%%", top + 5, left + 3, bar, pct);
    write_str(render_scratch_);
    sprintf(render_scratch_, "\033[%d;%dHBytes    : %lu / %lu bytes",
            top + 7, left + 3,
            static_cast<unsigned long>(yapp_dl_bytes_),
            static_cast<unsigned long>(yapp_dl_total_));
    write_str(render_scratch_);
    draw_hdiv(top + mr.h - 3, left, mr.w);
    OykTuiBackend b = make_tui_backend();
    OykTuiButton btns[1];
    btns[0].label = "Cancel"; btns[0].enabled = 1;
    oyk_tui_draw_button_row(&b, mr.top + mr.h - 2, mr.left + 2, mr.w - 4,
                            btns, 1, 0, "Ctrl-X / Esc: Cancel");
}

OYK_NOINLINE void OykVtConsole::render_rig() {
    if (ops_.render_rig_view) {
        ops_.render_rig_view(ops_.plat_ctx, this);
        return;
    }
    OykTuiRect mr;
    oyk_tui_center_modal(term_rows_, term_cols_, 15, 68, &mr);
    const int top = mr.top + 1, left = mr.left + 1;
    draw_box(top, left, mr.h, mr.w, "Radio Control (Hamlib / RadioFoundry)", 1, modal_close_btn());
    draw_shadow(top, left, mr.h, mr.w);
    const OykConfig& cfg = node_->config();
    if (!cfg.rig_enabled) {
        sprintf(render_scratch_, "\033[%d;%dHRig control is DISABLED. Configure in Settings -> Rig.", top + 2, left + 2);
        write_str(render_scratch_);
    } else {
        OykRigStatus st;
        oyk_rig_status_init(&st, oyk_rig_parse_protocol(cfg.rig_protocol));
        oyk_rig_format_summary(&st, tmp1_, sizeof(tmp1_));
        sprintf(render_scratch_, "\033[%d;%dHProtocol : %-14s  Target: %s:%u",
                top + 2, left + 2,
                oyk_rig_protocol_name(st.protocol),
                cfg.rig_host[0] ? cfg.rig_host : "(none)",
                static_cast<unsigned int>(cfg.rig_port ? cfg.rig_port : oyk_rig_default_port(st.protocol)));
        write_str(render_scratch_);
        sprintf(render_scratch_, "\033[%d;%dHRadio    : %.54s", top + 4, left + 2, tmp1_);
        write_str(render_scratch_);
    }
    draw_hdiv(top + 12, left, mr.w);
    sprintf(render_scratch_, "\033[%d;%dH%s %-64.64s \033[0m", top + 13, left + 1, sgr_menubar(), "Esc:Close");
    write_str(render_scratch_);
}

OYK_NOINLINE void OykVtConsole::render_reboot() {
    char call_s[16];
    oyk_format_callsign(&node_->config().callsign, call_s, sizeof(call_s));
    const int auto_cnt = node_->auto_learned_peer_count();
    OykTuiRect mr;
    if (reboot_pending_) {
        oyk_tui_center_modal(term_rows_, term_cols_, 7, 60, &mr);
        const int top = mr.top + 1, left = mr.left + 1;
        draw_box(top, left, mr.h, mr.w,
                 ops_.reboot_modal_title ? ops_.reboot_modal_title : "Reboot", 1, modal_close_btn());
        draw_shadow(top, left, mr.h, mr.w);
        oyk_u32 elapsed = (now_ms_ >= reboot_ms_) ? (now_ms_ - reboot_ms_) : 0UL;
        int disc_left = node_->disconnecting_count();
        if (ops_.reboot_drain_ms > 500UL) {
            sprintf(render_scratch_, "\033[%d;%dHNotifying users & draining AX.25 disconnects (%d left, %lu/%lums)...",
                    top + 2, left + 2, disc_left,
                    static_cast<unsigned long>(elapsed), static_cast<unsigned long>(ops_.reboot_drain_ms));
        } else {
            sprintf(render_scratch_, "\033[%d;%dH%s", top + 2, left + 2,
                    ops_.reboot_pending_msg ? ops_.reboot_pending_msg : "Rebooting...");
        }
        write_str(render_scratch_);
        sprintf(render_scratch_, "\033[%d;%dH%s73 de %s\033[0m", top + 3, left + 2, sgr_title(), call_s);
        write_str(render_scratch_);
        return;
    }
    if (auto_cnt > 0) {
        oyk_tui_center_modal(term_rows_, term_cols_, 13, 72, &mr);
        const int top = mr.top + 1, left = mr.left + 1;
        draw_box(top, left, mr.h, mr.w, oyk_gui_screen_title(OYK_SCR_EXIT_PEERS), 1, modal_close_btn());
        draw_shadow(top, left, mr.h, mr.w);
        sprintf(render_scratch_, "\033[%d;%dH%d auto-learned peer(s) added during this session.", top + 2, left + 2, auto_cnt);
        write_str(render_scratch_);
        sprintf(render_scratch_, "\033[%d;%dHSave to peers config, discard, or review before exiting?", top + 4, left + 2);
        write_str(render_scratch_);
        sprintf(render_scratch_, "\033[%d;%dHS:Save & Exit  D:Discard  R:Review Peers  N/Esc:Cancel", top + 6, left + 2);
        write_str(render_scratch_);
        draw_hdiv(top + 10, left, mr.w);
        OykTuiBackend b = make_tui_backend();
        OykTuiButton btns[4];
        btns[0].label = "Save & Exit";  btns[0].enabled = 1;
        btns[1].label = "Discard";      btns[1].enabled = 1;
        btns[2].label = "Review Peers"; btns[2].enabled = 1;
        btns[3].label = "Cancel";       btns[3].enabled = 1;
        oyk_tui_draw_button_row(&b, mr.top + 11, mr.left + 2, mr.w - 4, btns, 4, 0, NULL);
    } else {
        oyk_tui_center_modal(term_rows_, term_cols_, 12, 68, &mr);
        const int top = mr.top + 1, left = mr.left + 1;
        draw_box(top, left, mr.h, mr.w,
                 ops_.reboot_modal_title ? ops_.reboot_modal_title : "Reboot", 1, modal_close_btn());
        draw_shadow(top, left, mr.h, mr.w);
        int active = node_->total_active_connections();
        if (ops_.get_reboot_extra_lines &&
            ops_.get_reboot_extra_lines(ops_.plat_ctx, this, tmp1_, sizeof(tmp1_), tmp2_, sizeof(tmp2_))) {
            sprintf(render_scratch_, "\033[%d;%dH%.64s", top + 2, left + 2, tmp1_);
            write_str(render_scratch_);
            sprintf(render_scratch_, "\033[%d;%dH%.64s", top + 3, left + 2, tmp2_);
            write_str(render_scratch_);
        } else {
            sprintf(render_scratch_, "\033[%d;%dH%.64s (%d active connection(s))",
                    top + 2, left + 2,
                    ops_.reboot_idle_line ? ops_.reboot_idle_line : "Press Y to confirm reboot.", active);
            write_str(render_scratch_);
        }
        if (ops_.reboot_warn_line && ops_.reboot_warn_line[0]) {
            sprintf(render_scratch_, "\033[%d;%dH%s %.62s \033[0m",
                    top + 5, left + 2, sgr_sel(), ops_.reboot_warn_line);
            write_str(render_scratch_);
        }
        draw_hdiv(top + 9, left, mr.w);
        OykTuiBackend b = make_tui_backend();
        OykTuiButton btns[2];
        btns[0].label = ops_.reboot_btn_label ? ops_.reboot_btn_label : "Reboot";
        btns[0].enabled = 1;
        btns[1].label = "Cancel";
        btns[1].enabled = 1;
        oyk_tui_draw_button_row(&b, mr.top + 10, mr.left + 2, mr.w - 4,
                                btns, 2, 0, "Y/Enter:Confirm  N/Esc:Cancel");
    }
}

void OykVtConsole::render_about() {
    OykTuiBackend b = make_tui_backend();
    oyk_tui_draw_about_modal_notices(&b, term_rows_, term_cols_,
                                     ops_.about_std_line,
                                     ops_.about_radio_line,
                                     ops_.about_gw_line,
                                     ops_.about_notice_line,
                                     about_scroll_,
                                     modal_close_btn());
}

OYK_NOINLINE void OykVtConsole::render_local_term() {
    OykTuiTermLayout tlay;
    oyk_tui_compute_term_layout(term_rows_, term_cols_, &tlay);
    const int ncols = tlay.cols;
    const int body_w = (ncols > 2) ? (ncols - 2) : 1;
    const int body_h = (tlay.body_rows > 0) ? tlay.body_rows : 1;
    const int show_live = (lterm_curline_len_ > 0) ? 1 : 0;

    int total_rows = 0;
    for (int i = 0; i < lterm_line_count_; ++i) {
        total_rows += oyk_term_count_wrapped_rows(lterm_lines_[i], strlen(lterm_lines_[i]), body_w);
    }
    if (show_live) {
        lterm_curline_[lterm_curline_len_] = '\0';
        total_rows += oyk_term_count_wrapped_rows(lterm_curline_, static_cast<size_t>(lterm_curline_len_), body_w);
    }
    int max_scroll = (total_rows > body_h) ? (total_rows - body_h) : 0;
    if (lterm_scroll_ > max_scroll) lterm_scroll_ = max_scroll;
    if (lterm_scroll_ < 0) lterm_scroll_ = 0;
    int first_vis = max_scroll - lterm_scroll_;

    write_str("\033[H\033[2J");
    {
        OykTuiBackend tb = make_tui_backend();
        oyk_tui_draw_menu_bar_ex(&tb, ncols, 1, (view_ == OYK_VT_VIEW_MENU) ? 1 : 0, NULL);
    }

    int vis_idx = 0;
    int out_row = 0;
    const int nlines = lterm_line_count_ + show_live;
    for (int li = 0; li < nlines && out_row < body_h; ++li) {
        const char* ln = (li < lterm_line_count_) ? lterm_lines_[li] : lterm_curline_;
        OykTermWrapSpan spans[16];
        int sc = oyk_term_wrap_line(ln, strlen(ln), body_w, spans, 16);
        for (int si = 0; si < sc && out_row < body_h; ++si) {
            if (vis_idx >= first_vis) {
                size_t slen = spans[si].len;
                if (slen >= sizeof(tmp1_)) slen = sizeof(tmp1_) - 1U;
                memcpy(tmp1_, ln + spans[si].start, slen);
                tmp1_[slen] = '\0';
                sprintf(render_scratch_, "\033[%d;2H%-*.*s", tlay.body_top + 1 + out_row, body_w, body_w, tmp1_);
                write_str(render_scratch_);
                ++out_row;
            }
            ++vis_idx;
        }
    }
    {
        OykTuiBackend tb = make_tui_backend();
        tmp2_[0] = '\0';
        if (lterm_sid_ != 0 && node_) {
            for (int si = 0; si < node_->max_sessions(); ++si) {
                const OykSession& s = node_->session_slot(si);
                if (s.state == OYK_SESS_CONNECTED && s.id == lterm_sid_) {
                    oyk_format_callsign(&s.remote_call, tmp2_, 16U);
                    break;
                }
            }
        }
        oyk_tui_draw_term_status_bar(&tb, tlay.hotkey_row, ncols,
                                     (lterm_sid_ != 0) ? 1 : 0, tmp2_, 1,
                                     oyk_term_eol_label(&lterm_eol_), lterm_ctrl_a_, NULL);
    }
    int in_avail = (ncols > 3) ? (ncols - 3) : 1;
    size_t in_start = 0;
    int cur_col = 0;
    oyk_term_input_slice(lterm_input_len_, in_avail, &in_start, &cur_col);
    sprintf(render_scratch_, "\033[%d;1H> %-*.*s\033[%d;%dH",
            tlay.input_row + 1, in_avail, in_avail, lterm_input_ + in_start,
            tlay.input_row + 1, 3 + cur_col);
    write_str(render_scratch_);
}

void OykVtConsole::render_local_term_help_modal() {
    OykTuiBackend b = make_tui_backend();
    oyk_tui_draw_term_help_modal_ex(&b, term_rows_, term_cols_, modal_close_btn());
}

void OykVtConsole::wizard_apply_driver_defaults() {
    wiz_last_drv_ = wiz_drv_;
    const char* drv = ops_.driver_names[wiz_drv_];
    oyk_derive_default_iface_id(&draft_, drv, wiz_id_, sizeof(wiz_id_));
    wiz_desc_[0] = '\0';
    wiz_mask_[0] = '\0';
    wiz_peer_[0] = '\0';
    vt_str_copy(wiz_ep_, sizeof(wiz_ep_), ops_.driver_def_ep[wiz_drv_] ? ops_.driver_def_ep[wiz_drv_] : "");
    vt_str_copy(wiz_port_, sizeof(wiz_port_), ops_.driver_def_port[wiz_drv_] ? ops_.driver_def_port[wiz_drv_] : "");
    wiz_flags_ = 0x23U;
    wiz_flow_ = static_cast<oyk_u8>(OYK_FLOW_HARDWARE);
}

int OykVtConsole::driver_is_serial(int drv_idx) const {
    if (drv_idx < 0 || drv_idx >= ops_.driver_count || !ops_.driver_names[drv_idx]) return 0;
    const char* d = ops_.driver_names[drv_idx];
    return (vt_strieq_ci(d, "ppp") || vt_strieq_ci(d, "kiss-serial") ||
            vt_strieq_ci(d, "kiss-bt") || vt_strieq_ci(d, "usb-cdc-serial")) ? 1 : 0;
}

int OykVtConsole::driver_is_axip(int drv_idx) const {
    if (drv_idx < 0 || drv_idx >= ops_.driver_count || !ops_.driver_names[drv_idx]) return 0;
    return vt_strieq_ci(ops_.driver_names[drv_idx], "axip");
}

int OykVtConsole::driver_is_ip_net(int drv_idx) const {
    if (drv_idx < 0 || drv_idx >= ops_.driver_count || !ops_.driver_names[drv_idx]) return 0;
    const char* d = ops_.driver_names[drv_idx];
    return (vt_strieq_ci(d, "axudp") || vt_strieq_ci(d, "usb-cdc-net")) ? 1 : 0;
}

int OykVtConsole::wizard_step_field_count() const {
    if (wiz_step_ == 1) return 2;
    if (wiz_step_ == 2) {
        if (driver_is_ip_net(wiz_drv_)) return 8;
        if (driver_is_axip(wiz_drv_)) return 7;
        if (driver_is_serial(wiz_drv_)) return 7;
        return 6;
    }
    return 0;
}

int OykVtConsole::edit_iface_field_count() const {
    if (driver_is_ip_net(wiz_drv_)) return 11;
    if (driver_is_axip(wiz_drv_)) return 10;
    if (driver_is_serial(wiz_drv_)) return 10;
    return 9;
}

void OykVtConsole::commit_iface_fields(int slot) {
    if (slot < 0 || slot >= OYK_MAX_INTERFACES) return;
    OykIfaceConfig& ic = draft_.ifaces[slot];
    int is_new = (slot >= draft_.iface_count) ? 1 : 0;
    memset(&ic, 0, sizeof(ic));
    vt_str_copy(ic.id, sizeof(ic.id), wiz_id_);
    vt_str_copy(ic.type, sizeof(ic.type), ops_.driver_names[wiz_drv_]);
    vt_str_copy(ic.description, sizeof(ic.description), wiz_desc_);
    if (driver_is_serial(wiz_drv_)) {
        vt_str_copy(ic.device, sizeof(ic.device), wiz_ep_);
        ic.baud = static_cast<oyk_u32>(strtoul(wiz_port_, NULL, 10));
        if (ic.baud == 0) ic.baud = (vt_strieq_ci(ic.type, "ppp")) ? 115200UL : 9600UL;
        ic.flow_control = wiz_flow_;
    } else {
        vt_str_copy(ic.host, sizeof(ic.host), wiz_ep_);
        ic.port = driver_is_axip(wiz_drv_) ? 0U : static_cast<oyk_u16>(strtoul(wiz_port_, NULL, 10));
        vt_str_copy(ic.netmask, sizeof(ic.netmask), wiz_mask_);
        if (wiz_peer_[0] && (driver_is_ip_net(wiz_drv_) || driver_is_axip(wiz_drv_))) {
            OykPeerEntry pe;
            memset(&pe, 0, sizeof(pe));
            if (oyk_parse_peer_spec(wiz_peer_, pe.callsign, sizeof(pe.callsign),
                                    &pe.ip, &pe.port, driver_is_axip(wiz_drv_) ? 0U : 10093U)) {
                ic.peers[0] = pe;
                ic.peer_count = 1;
            }
        }
    }
    ic.block_inbound = (wiz_flags_ & 1U) ? 0 : 1;
    ic.block_outbound = (wiz_flags_ & 2U) ? 0 : 1;
    ic.allow_same_interface = (wiz_flags_ & 0x20U) ? 1 : 0;
    ic.learned_peer_policy = static_cast<oyk_u8>((wiz_flags_ >> 2) & 0x07U);
    if (is_new) {
        draft_.iface_count++;
        settings_sel_[3] = slot;
        sprintf(dialog_fb_, "Added interface %s in draft (press S/F2 to save).", ic.id);
    } else {
        sprintf(dialog_fb_, "Updated interface %s in draft (press S/F2 to save).", ic.id);
    }
}

void OykVtConsole::open_add_iface_wizard() {
    if (draft_.iface_count >= OYK_MAX_INTERFACES) {
        strcpy(dialog_fb_, "Maximum interface slots reached.");
        render();
        return;
    }
    prompt_kind_ = OYK_VTP_ADD_WIZARD;
    wiz_edit_idx_ = -1;
    wiz_step_ = 0;
    wiz_drv_ = 0;
    wiz_last_drv_ = -1;
    wiz_focus_ = 0;
    wiz_btn_ = 1;
    wiz_err_[0] = '\0';
    wizard_apply_driver_defaults();
    render();
}

void OykVtConsole::open_edit_iface_dialog(int idx) {
    if (idx < 0 || idx >= draft_.iface_count) return;
    prompt_kind_ = OYK_VTP_EDIT_IFACE;
    wiz_edit_idx_ = idx;
    wiz_focus_ = 0;
    wiz_btn_ = 0;
    wiz_err_[0] = '\0';
    const OykIfaceConfig& ic = draft_.ifaces[idx];
    wiz_drv_ = 0;
    for (int i = 0; i < ops_.driver_count; ++i) {
        if (vt_strieq_ci(ic.type, ops_.driver_names[i])) { wiz_drv_ = i; break; }
    }
    wiz_last_drv_ = wiz_drv_;
    vt_str_copy(wiz_id_, sizeof(wiz_id_), ic.id);
    vt_str_copy(wiz_desc_, sizeof(wiz_desc_), ic.description);
    vt_str_copy(wiz_ep_, sizeof(wiz_ep_), ic.device[0] ? ic.device : ic.host);
    if (driver_is_serial(wiz_drv_)) {
        sprintf(wiz_port_, "%lu", static_cast<unsigned long>(ic.baud ? ic.baud : 9600UL));
    } else if (!driver_is_axip(wiz_drv_)) {
        sprintf(wiz_port_, "%u", static_cast<unsigned int>(ic.port));
    } else {
        wiz_port_[0] = '\0';
    }
    vt_str_copy(wiz_mask_, sizeof(wiz_mask_), ic.netmask);
    wiz_peer_[0] = '\0';
    if (ic.peer_count > 0 && (driver_is_ip_net(wiz_drv_) || driver_is_axip(wiz_drv_))) {
        oyk_format_peer_spec(&ic.peers[0], wiz_peer_, sizeof(wiz_peer_));
    }
    wiz_flags_ = static_cast<oyk_u8>((ic.block_inbound ? 0U : 1U) |
                                     (ic.block_outbound ? 0U : 2U) |
                                     ((ic.learned_peer_policy & 0x07U) << 2) |
                                     (ic.allow_same_interface ? 0x20U : 0U));
    wiz_flow_ = ic.flow_control;
    render();
}

OYK_NOINLINE void OykVtConsole::render_wizard_modal() {
    char prog[24];
    OykTuiRect mr;
    oyk_tui_center_modal(term_rows_, term_cols_, 19, 68, &mr);
    const int top = mr.top + 1, left = mr.left + 1, w = mr.w;
    draw_box(top, left, mr.h, w, "Add Interface", 1, modal_close_btn());
    draw_shadow(top, left, mr.h, w);
    int fill = (wiz_step_ + 1) * 2;
    for (int i = 0; i < 8; ++i) prog[i] = (i < fill) ? '#' : '.';
    prog[8] = '\0';
    sprintf(render_scratch_, "\033[%d;%dH%s[%s] %d/4\033[0m", top, left + w - 20, sgr_title(), prog, wiz_step_ + 1);
    write_str(render_scratch_);

    const char* drv = ops_.driver_names[wiz_drv_];
    const char* hdr = "Select driver (1-5 or Up/Dn, Enter:Next):";
    if (wiz_step_ == 1) hdr = "Enter a unique interface ID and optional description:";
    else if (wiz_step_ == 2) hdr = "Configure endpoint, direction controls, and learned policy:";
    else if (wiz_step_ == 3) hdr = "Review interface configuration before committing:";
    sprintf(render_scratch_, "\033[%d;%dH%s %-62.62s \033[0m", top + 1, left + 2, sgr_title(), hdr);
    write_str(render_scratch_);

    const int ain = (wiz_flags_ & 1U) ? 1 : 0;
    const int aout = (wiz_flags_ & 2U) ? 1 : 0;
    const int asame = (wiz_flags_ & 0x20U) ? 1 : 0;
    const oyk_u8 lpol = static_cast<oyk_u8>((wiz_flags_ >> 2) & 0x07U);

    const int is_ser = driver_is_serial(wiz_drv_);
    const int is_axip = driver_is_axip(wiz_drv_);
    const int is_ipnet = driver_is_ip_net(wiz_drv_);
    if (wiz_step_ == 0) {
        sprintf(render_scratch_, "\033[%d;%dH%s %-2s %-15s %-44s \033[0m",
                top + 2, left + 1, sgr_list_hdr(), "#", "Driver", "Description");
        write_str(render_scratch_);
        for (int i = 0; i < ops_.driver_count; ++i) {
            sprintf(render_scratch_, "\033[%d;%dH%s %d. %-15.15s %-44.44s \033[0m",
                    top + 3 + i, left + 1, (i == wiz_drv_) ? sgr_sel() : "",
                    i + 1, ops_.driver_names[i], ops_.driver_descs[i]);
            write_str(render_scratch_);
        }
    } else if (wiz_step_ == 1) {
        sprintf(render_scratch_, "\033[%d;%dHDriver       : %s", top + 3, left + 3, drv);
        write_str(render_scratch_);
        sprintf(render_scratch_, "\033[%d;%dHInterface ID : %s %-36.36s \033[0m",
                top + 5, left + 3, (wiz_focus_ == 0) ? sgr_menubar() : "", wiz_id_);
        write_str(render_scratch_);
        sprintf(render_scratch_, "\033[%d;%dHDescription  : %s %-36.36s \033[0m",
                top + 7, left + 3, (wiz_focus_ == 1) ? sgr_menubar() : "", wiz_desc_);
        write_str(render_scratch_);
    } else if (wiz_step_ == 2) {
        const char* ep_lbl = is_ser ? "Serial/BT Dev  " : "Bind Host/DMR  ";
        sprintf(render_scratch_, "\033[%d;%dHInterface    : %s (%s)", top + 2, left + 3, wiz_id_, drv);
        write_str(render_scratch_);
        int r = top + 4, fi = 0;
        sprintf(render_scratch_, "\033[%d;%dH%s: %s %-36.36s \033[0m",
                r++, left + 3, ep_lbl, (wiz_focus_ == fi) ? sgr_menubar() : "", wiz_ep_);
        write_str(render_scratch_); ++fi;
        if (!is_axip) {
            const char* p_lbl = is_ser ? "Baud Rate      " : (vt_strieq_ci(drv, "telnet") ? "TCP Port       " : "UDP Port       ");
            sprintf(render_scratch_, "\033[%d;%dH%s: %s %-36.36s \033[0m",
                    r++, left + 3, p_lbl, (wiz_focus_ == fi) ? sgr_menubar() : "", wiz_port_);
            write_str(render_scratch_); ++fi;
        }
        if (is_ser) {
            sprintf(render_scratch_, "\033[%d;%dHFlow Control   : %s < %s > \033[0m",
                    r++, left + 3, (wiz_focus_ == fi) ? sgr_menubar() : "", oyk_gui_format_flow_control(wiz_flow_));
            write_str(render_scratch_); ++fi;
        }
        if (is_ipnet || is_axip) {
            sprintf(render_scratch_, "\033[%d;%dHNetmask (opt)  : %s %-36.36s \033[0m",
                    r++, left + 3, (wiz_focus_ == fi) ? sgr_menubar() : "", wiz_mask_);
            write_str(render_scratch_); ++fi;
            sprintf(render_scratch_, "\033[%d;%dHPeer (opt)     : %s %-36.36s \033[0m",
                    r++, left + 3, (wiz_focus_ == fi) ? sgr_menubar() : "", wiz_peer_);
            write_str(render_scratch_); ++fi;
        }
        sprintf(render_scratch_, "\033[%d;%dHAllow Inbound  : %s %-12.12s \033[0m",
                r++, left + 3, (wiz_focus_ == fi) ? sgr_menubar() : "", ain ? "[ON]" : "[OFF]");
        write_str(render_scratch_); ++fi;
        sprintf(render_scratch_, "\033[%d;%dHAllow Outbound : %s %-12.12s \033[0m",
                r++, left + 3, (wiz_focus_ == fi) ? sgr_menubar() : "", aout ? "[ON]" : "[OFF]");
        write_str(render_scratch_); ++fi;
        sprintf(render_scratch_, "\033[%d;%dHSame-Iface Fwd : %s %-12.12s \033[0m",
                r++, left + 3, (wiz_focus_ == fi) ? sgr_menubar() : "", asame ? "[ON]" : "[OFF]");
        write_str(render_scratch_); ++fi;
        sprintf(render_scratch_, "\033[%d;%dHLearned Policy : %s < %s > \033[0m",
                r, left + 3, (wiz_focus_ == fi) ? sgr_menubar() : "", oyk_format_learned_policy(lpol));
        write_str(render_scratch_);
    } else {
        sprintf(render_scratch_, "\033[%d;%dHDriver       : %-46.46s", top + 3, left + 3, drv);
        write_str(render_scratch_);
        sprintf(render_scratch_, "\033[%d;%dHInterface ID : %-46.46s", top + 4, left + 3, wiz_id_);
        write_str(render_scratch_);
        sprintf(render_scratch_, "\033[%d;%dHEndpoint     : %-46.46s", top + 5, left + 3, wiz_ep_);
        write_str(render_scratch_);
        sprintf(render_scratch_, "\033[%d;%dHPolicy       : In=%s  Out=%s  SameIf=%s  Learn=%s",
                top + 7, left + 3, ain ? "ON" : "OFF", aout ? "ON" : "OFF",
                asame ? "ON" : "OFF", oyk_format_learned_policy(lpol));
        write_str(render_scratch_);
        sprintf(render_scratch_, "\033[%d;%dH%sPress Finish to add this interface to Settings draft.\033[0m",
                top + 9, left + 3, sgr_title());
        write_str(render_scratch_);
    }

    if (wiz_err_[0]) {
        sprintf(render_scratch_, "\033[%d;%dH%s %-62.62s \033[0m", top + 15, left + 2, sgr_warn(), wiz_err_);
        write_str(render_scratch_);
    }
    draw_hdiv(top + 16, left, w);
    int fcnt = wizard_step_field_count();
    int on_bar = (wiz_step_ == 0 || wiz_step_ == 3 || wiz_focus_ == fcnt);
    OykTuiBackend b = make_tui_backend();
    OykTuiButton btns[3];
    btns[0].label = "< Back"; btns[0].enabled = (wiz_step_ > 0) ? 1 : 0;
    btns[1].label = (wiz_step_ == 3) ? "Finish" : "Next >"; btns[1].enabled = 1;
    btns[2].label = "Cancel"; btns[2].enabled = 1;
    oyk_tui_draw_button_row(&b, mr.top + 17, mr.left + 2, mr.w - 4,
                            btns, 3, on_bar ? wiz_btn_ : -1,
                            (wiz_step_ > 0) ? "B:Back  Esc:Cancel" : "1-5:Pick  Esc:Cancel");
}

OYK_NOINLINE void OykVtConsole::render_edit_iface_modal() {
    OykTuiRect mr;
    oyk_tui_center_modal(term_rows_, term_cols_, 19, 68, &mr);
    const int top = mr.top + 1, left = mr.left + 1, w = mr.w;
    draw_box(top, left, mr.h, w, "Edit Interface", 1, modal_close_btn());
    draw_shadow(top, left, mr.h, w);
    sprintf(render_scratch_, "\033[%d;%dH%s %-62.62s \033[0m",
            top + 1, left + 2, sgr_title(), "Edit interface settings and select Save to update draft:");
    write_str(render_scratch_);

    const int ain = (wiz_flags_ & 1U) ? 1 : 0;
    const int aout = (wiz_flags_ & 2U) ? 1 : 0;
    const int asame = (wiz_flags_ & 0x20U) ? 1 : 0;
    const oyk_u8 lpol = static_cast<oyk_u8>((wiz_flags_ >> 2) & 0x07U);

    const int is_ser = driver_is_serial(wiz_drv_);
    const int is_axip = driver_is_axip(wiz_drv_);
    const int is_ipnet = driver_is_ip_net(wiz_drv_);
    sprintf(tmp1_, "< %s >", ops_.driver_names[wiz_drv_]);
    sprintf(render_scratch_, "\033[%d;%dHDriver (Lt/Rt) : %s %-36.36s \033[0m",
            top + 3, left + 3, (wiz_focus_ == 0) ? sgr_menubar() : "", tmp1_);
    write_str(render_scratch_);
    sprintf(render_scratch_, "\033[%d;%dHInterface ID   : %s %-36.36s \033[0m",
            top + 4, left + 3, (wiz_focus_ == 1) ? sgr_menubar() : "", wiz_id_);
    write_str(render_scratch_);
    sprintf(render_scratch_, "\033[%d;%dHDescription    : %s %-36.36s \033[0m",
            top + 5, left + 3, (wiz_focus_ == 2) ? sgr_menubar() : "", wiz_desc_);
    write_str(render_scratch_);
    sprintf(render_scratch_, "\033[%d;%dH%s: %s %-36.36s \033[0m",
            top + 6, left + 3, is_ser ? "Serial/BT Dev  " : "Host / DMR ID  ",
            (wiz_focus_ == 3) ? sgr_menubar() : "", wiz_ep_);
    write_str(render_scratch_);

    int r = top + 7, fi = 4;
    if (!is_axip) {
        sprintf(render_scratch_, "\033[%d;%dH%s: %s %-36.36s \033[0m",
                r++, left + 3, is_ser ? "Baud Rate      " : (vt_strieq_ci(ops_.driver_names[wiz_drv_], "telnet") ? "TCP Port       " : "UDP Port       "),
                (wiz_focus_ == fi) ? sgr_menubar() : "", wiz_port_);
        write_str(render_scratch_); ++fi;
    }
    if (is_ser) {
        sprintf(render_scratch_, "\033[%d;%dHFlow Control   : %s < %s > \033[0m",
                r++, left + 3, (wiz_focus_ == fi) ? sgr_menubar() : "", oyk_gui_format_flow_control(wiz_flow_));
        write_str(render_scratch_); ++fi;
    }
    if (is_ipnet || is_axip) {
        sprintf(render_scratch_, "\033[%d;%dHNetmask (opt)  : %s %-36.36s \033[0m",
                r++, left + 3, (wiz_focus_ == fi) ? sgr_menubar() : "", wiz_mask_);
        write_str(render_scratch_); ++fi;
        sprintf(render_scratch_, "\033[%d;%dHStatic Peer    : %s %-36.36s \033[0m",
                r++, left + 3, (wiz_focus_ == fi) ? sgr_menubar() : "", wiz_peer_);
        write_str(render_scratch_); ++fi;
    }
    sprintf(render_scratch_, "\033[%d;%dHAllow Inbound  : %s %-12.12s \033[0m",
            r++, left + 3, (wiz_focus_ == fi) ? sgr_menubar() : "", ain ? "[ON]" : "[OFF]");
    write_str(render_scratch_); ++fi;
    sprintf(render_scratch_, "\033[%d;%dHAllow Outbound : %s %-12.12s \033[0m",
            r++, left + 3, (wiz_focus_ == fi) ? sgr_menubar() : "", aout ? "[ON]" : "[OFF]");
    write_str(render_scratch_); ++fi;
    sprintf(render_scratch_, "\033[%d;%dHSame-Iface Fwd : %s %-12.12s \033[0m",
            r++, left + 3, (wiz_focus_ == fi) ? sgr_menubar() : "", asame ? "[ON]" : "[OFF]");
    write_str(render_scratch_); ++fi;
    sprintf(render_scratch_, "\033[%d;%dHLearned Policy : %s < %s > \033[0m",
            r, left + 3, (wiz_focus_ == fi) ? sgr_menubar() : "", oyk_format_learned_policy(lpol));
    write_str(render_scratch_);

    if (wiz_err_[0]) {
        sprintf(render_scratch_, "\033[%d;%dH%s %-62.62s \033[0m", top + 15, left + 2, sgr_warn(), wiz_err_);
        write_str(render_scratch_);
    }
    draw_hdiv(top + 16, left, w);
    int fcnt = edit_iface_field_count();
    OykTuiBackend b = make_tui_backend();
    OykTuiButton btns[2];
    btns[0].label = " Save "; btns[0].enabled = 1;
    btns[1].label = "Cancel"; btns[1].enabled = 1;
    oyk_tui_draw_button_row(&b, mr.top + 17, mr.left + 2, mr.w - 4,
                            btns, 2, (wiz_focus_ == fcnt) ? wiz_btn_ : -1,
                            "Up/Dn:Field  Enter:Save");
}

void OykVtConsole::open_edit_peer_dialog(int idx) {
    prompt_kind_ = OYK_VTP_EDIT_PEER;
    wiz_edit_idx_ = idx;
    wiz_focus_ = (idx >= 0) ? 0 : 1;
    wiz_btn_ = 0;
    wiz_err_[0] = '\0';
    if (idx >= 0 && idx < draft_.peer_count) {
        const OykPeerConfig& pc = draft_.peers[idx];
        vt_str_copy(wiz_id_, sizeof(wiz_id_), pc.id);
        vt_str_copy(ban_call_tmp_, sizeof(ban_call_tmp_), pc.callsign);
        vt_str_copy(wiz_desc_, sizeof(wiz_desc_), pc.description);
        vt_str_copy(ban_iface_tmp_, sizeof(ban_iface_tmp_), pc.interface_id);
        vt_str_copy(wiz_ep_, sizeof(wiz_ep_), pc.host);
        if (pc.port > 0) sprintf(wiz_port_, "%u", static_cast<unsigned int>(pc.port));
        else wiz_port_[0] = '\0';
        wiz_step_ = (pc.allow_inbound ? 1 : 0) | (pc.allow_outbound ? 2 : 0);
        wiz_last_drv_ = 1;
    } else {
        wiz_id_[0] = '\0';
        ban_call_tmp_[0] = '\0';
        wiz_desc_[0] = '\0';
        ban_iface_tmp_[0] = '\0';
        if (draft_.iface_count > 0) vt_str_copy(ban_iface_tmp_, sizeof(ban_iface_tmp_), draft_.ifaces[0].id);
        wiz_ep_[0] = '\0';
        wiz_port_[0] = '\0';
        wiz_step_ = 3;
        wiz_last_drv_ = 0;
    }
    render();
}

void OykVtConsole::commit_peer_fields(int slot) {
    if (slot < 0 || slot >= OYK_MAX_CONFIG_PEERS) return;
    int is_new = (slot >= draft_.peer_count) ? 1 : 0;
    OykCallsign cs;
    oyk_parse_callsign(ban_call_tmp_, &cs);
    char cfmt[16];
    oyk_format_callsign(&cs, cfmt, sizeof(cfmt));
    OykPeerConfig& pc = draft_.peers[slot];
    memset(&pc, 0, sizeof(pc));
    vt_str_copy(pc.id, sizeof(pc.id), wiz_id_);
    vt_str_copy(pc.callsign, sizeof(pc.callsign), cfmt);
    vt_str_copy(pc.description, sizeof(pc.description), wiz_desc_);
    vt_str_copy(pc.interface_id, sizeof(pc.interface_id), ban_iface_tmp_);
    vt_str_copy(pc.host, sizeof(pc.host), wiz_ep_);
    pc.port = wiz_port_[0] ? static_cast<oyk_u16>(strtoul(wiz_port_, NULL, 10)) : 0;
    pc.allow_inbound = (wiz_step_ & 1) ? 1 : 0;
    pc.allow_outbound = (wiz_step_ & 2) ? 1 : 0;
    pc.auto_learned = 0;
    if (is_new) {
        draft_.peer_count++;
        settings_sel_[4] = slot;
        sprintf(dialog_fb_, "Added peer %s in draft (press S/F2 to save).", pc.id);
    } else {
        sprintf(dialog_fb_, "Updated peer %s in draft (press S/F2 to save).", pc.id);
    }
}

OYK_NOINLINE void OykVtConsole::render_edit_peer_modal() {
    OykTuiRect mr;
    oyk_tui_center_modal(term_rows_, term_cols_, 18, 64, &mr);
    const int top = mr.top + 1, left = mr.left + 1, w = mr.w;
    draw_box(top, left, mr.h, w, (wiz_edit_idx_ >= 0) ? "Edit Peer" : "Add Peer", 1, modal_close_btn());
    draw_shadow(top, left, mr.h, w);
    sprintf(render_scratch_, "\033[%d;%dH%s %-58.58s \033[0m",
            top + 1, left + 2, sgr_title(), "Configure peer mapping and inbound/outbound permissions:");
    write_str(render_scratch_);
    sprintf(render_scratch_, "\033[%d;%dHPeer ID        : %s %-36.36s \033[0m",
            top + 3, left + 3, (wiz_focus_ == 0) ? sgr_menubar() : "", wiz_id_);
    write_str(render_scratch_);
    sprintf(render_scratch_, "\033[%d;%dHCallsign       : %s %-36.36s \033[0m",
            top + 4, left + 3, (wiz_focus_ == 1) ? sgr_menubar() : "", ban_call_tmp_);
    write_str(render_scratch_);
    sprintf(render_scratch_, "\033[%d;%dHDescription    : %s %-36.36s \033[0m",
            top + 5, left + 3, (wiz_focus_ == 2) ? sgr_menubar() : "", wiz_desc_);
    write_str(render_scratch_);
    sprintf(render_scratch_, "\033[%d;%dHInterface (Lt/Rt): %s < %-12.12s > \033[0m",
            top + 6, left + 3, (wiz_focus_ == 3) ? sgr_menubar() : "", ban_iface_tmp_);
    write_str(render_scratch_);
    sprintf(render_scratch_, "\033[%d;%dHHost / DMR ID  : %s %-36.36s \033[0m",
            top + 7, left + 3, (wiz_focus_ == 4) ? sgr_menubar() : "", wiz_ep_);
    write_str(render_scratch_);
    sprintf(render_scratch_, "\033[%d;%dHPort (opt)     : %s %-36.36s \033[0m",
            top + 8, left + 3, (wiz_focus_ == 5) ? sgr_menubar() : "", wiz_port_);
    write_str(render_scratch_);
    sprintf(render_scratch_, "\033[%d;%dHAllow Inbound  : %s %-12.12s \033[0m",
            top + 10, left + 3, (wiz_focus_ == 6) ? sgr_menubar() : "", (wiz_step_ & 1) ? "[ON]" : "[OFF]");
    write_str(render_scratch_);
    sprintf(render_scratch_, "\033[%d;%dHAllow Outbound : %s %-12.12s \033[0m",
            top + 11, left + 3, (wiz_focus_ == 7) ? sgr_menubar() : "", (wiz_step_ & 2) ? "[ON]" : "[OFF]");
    write_str(render_scratch_);
    if (wiz_err_[0]) {
        sprintf(render_scratch_, "\033[%d;%dH%s %-58.58s \033[0m", top + 14, left + 2, sgr_warn(), wiz_err_);
        write_str(render_scratch_);
    }
    draw_hdiv(top + 15, left, w);
    OykTuiBackend b = make_tui_backend();
    OykTuiButton btns[2];
    btns[0].label = " Save "; btns[0].enabled = 1;
    btns[1].label = "Cancel"; btns[1].enabled = 1;
    oyk_tui_draw_button_row(&b, mr.top + 16, mr.left + 2, mr.w - 4,
                            btns, 2, (wiz_focus_ == 8) ? wiz_btn_ : -1,
                            "Up/Dn:Field  Enter:Save");
}

void OykVtConsole::open_terminate_dialog() {
    if (!node_ || node_->total_active_connections() == 0) {
        strcpy(status_fb_, "No active connections to terminate.");
        render();
        return;
    }
    prompt_kind_ = OYK_VTP_TERM_SID;
    wiz_edit_idx_ = 0;
    render();
}

OYK_NOINLINE void OykVtConsole::render_terminate_modal() {
    OykTuiRect mr;
    oyk_tui_center_modal(term_rows_, term_cols_, 16, 64, &mr);
    const int top = mr.top + 1, left = mr.left + 1, h = mr.h, w = mr.w;
    draw_box(top, left, h, w, "Terminate Active Connection", 1, modal_close_btn());
    draw_shadow(top, left, h, w);
    sprintf(render_scratch_, "\033[%d;%dH%s %-5s %-11s %-10s %-30s \033[0m",
            top + 2, left + 2, sgr_list_hdr(), "ID", "Callsign", "Port", "State");
    write_str(render_scratch_);
    int row = 0;
    const int list_h = h - 6;
    for (int i = 0; i < node_->max_sessions() && row < list_h; ++i) {
        const OykSession& s = node_->session_slot(i);
        if (s.state == OYK_SESS_CONNECTED) {
            char cs[16], id_s[16];
            oyk_format_callsign(&s.remote_call, cs, sizeof(cs));
            sprintf(id_s, "#%lu", static_cast<unsigned long>(s.id));
            const char* ifid = (s.iface_idx >= 0) ? node_->iface(s.iface_idx).cfg.id : "local";
            sprintf(render_scratch_, "\033[%d;%dH%s %-5s %-11.11s %-10.10s %-30.30s \033[0m",
                    top + 3 + row, left + 2,
                    (row == wiz_edit_idx_) ? sgr_sel() : "",
                    id_s, cs, ifid, "[CONNECTED]");
            write_str(render_scratch_);
            ++row;
        }
    }
    if (row == 0) {
        sprintf(render_scratch_, "\033[%d;%dH(no active connections)", top + 4, left + 4);
        write_str(render_scratch_);
    }
    draw_hdiv(top + h - 3, left, w);
    sprintf(render_scratch_, "\033[%d;%dHUp/Down: select | Enter: terminate | Esc: cancel",
            top + h - 2, left + 2);
    write_str(render_scratch_);
}

void OykVtConsole::open_bans_dialog() {
    prompt_kind_ = OYK_VTP_BANS;
    wiz_edit_idx_ = 0;
    bans_btn_ = 1;
    wiz_err_[0] = '\0';
    render();
}

void OykVtConsole::open_kick_dialog() {
    oyk_kb_init(&kb_picker_, OYK_KB_MODE_KICK, 5);
    oyk_kb_populate_from_portable(&kb_picker_, node_);
    prompt_kind_ = OYK_VTP_KICK;
    wiz_err_[0] = '\0';
    render();
}

void OykVtConsole::open_ban_dialog() {
    oyk_kb_init(&kb_picker_, OYK_KB_MODE_BAN, 5);
    oyk_kb_populate_from_portable(&kb_picker_, node_);
    prompt_kind_ = OYK_VTP_BAN_CALL;
    wiz_err_[0] = '\0';
    render();
}

OYK_NOINLINE void OykVtConsole::render_bans_modal() {
    OykTuiRect mr;
    oyk_tui_center_modal(term_rows_, term_cols_, 19, 74, &mr);
    const int top = mr.top + 1, left = mr.left + 1, h = mr.h, w = mr.w;
    draw_box(top, left, h, w, oyk_gui_screen_title(OYK_SCR_BANS), 1, modal_close_btn());
    draw_shadow(top, left, h, w);

    int bcnt = node_->ban_count();
    sprintf(render_scratch_, "\033[%d;%dHActive Bans (%d):", top + 2, left + 2, bcnt);
    write_str(render_scratch_);
    sprintf(render_scratch_, "\033[%d;%dH%s %-10s %-5s %-16s %-34s \033[0m",
            top + 3, left + 2, sgr_list_hdr(), "Callsign", "Type", "Lift At", "Reason");
    write_str(render_scratch_);
    const int list_h = 9;
    if (bcnt == 0) {
        sprintf(render_scratch_, "\033[%d;%dH(no active bans)", top + 5, left + 4);
        write_str(render_scratch_);
    } else {
        if (wiz_edit_idx_ >= bcnt) wiz_edit_idx_ = bcnt - 1;
        int off = (wiz_edit_idx_ >= list_h) ? (wiz_edit_idx_ - list_h + 1) : 0;
        for (int i = 0; i < list_h && (off + i) < bcnt; ++i) {
            const OykBanEntry& e = node_->ban_entry(off + i);
            sprintf(render_scratch_, "\033[%d;%dH%s %-10.10s %-5s %-16.16s %-34.34s \033[0m",
                    top + 4 + i, left + 2,
                    ((off + i) == wiz_edit_idx_) ? sgr_sel() : "",
                    e.key, (e.flags & OYK_BAN_HARD_BAN) ? "HARD" : "SOFT",
                    e.lift_at, e.reason);
            write_str(render_scratch_);
        }
    }
    if (wiz_err_[0]) {
        sprintf(render_scratch_, "\033[%d;%dH%s %-68.68s \033[0m", top + h - 4, left + 2, sgr_warn(), wiz_err_);
        write_str(render_scratch_);
    }
    draw_hdiv(top + h - 3, left, w);
    OykTuiBackend b = make_tui_backend();
    OykTuiButton btns[4];
    btns[0].label = "Unban";   btns[0].enabled = (bcnt > 0) ? 1 : 0;
    btns[1].label = "Kick..."; btns[1].enabled = 1;
    btns[2].label = "Ban...";  btns[2].enabled = 1;
    btns[3].label = "Close";   btns[3].enabled = 1;
    oyk_tui_draw_button_row(&b, mr.top + h - 2, mr.left + 2, w - 4, btns, 4, bans_btn_, NULL);
}

OYK_NOINLINE void OykVtConsole::render_kick_ban_picker_modal() {
    OykTuiRect mr;
    oyk_tui_center_modal(term_rows_, term_cols_, 20, 72, &mr);
    const int top = mr.top + 1, left = mr.left + 1, h = mr.h, w = mr.w;
    const int is_ban = (kb_picker_.mode == OYK_KB_MODE_BAN) ? 1 : 0;
    draw_box(top, left, h, w, oyk_gui_screen_title(is_ban ? OYK_SCR_BAN : OYK_SCR_KICK),
             1, modal_close_btn());
    draw_shadow(top, left, h, w);

    const int in_foc = (kb_picker_.focus_zone == OYK_KB_FOCUS_CALLSIGN) ? 1 : 0;
    int slen = static_cast<int>(strlen(kb_picker_.input));
    int s0 = kb_picker_.sel_start;
    int s1 = kb_picker_.sel_end;
    if (s0 < 0 || s0 > slen) s0 = slen;
    if (s1 < s0 || s1 > slen) s1 = s0;
    int pad = (16 > slen) ? (16 - slen) : 0;
    sprintf(tmp1_, "%.*s", s0, kb_picker_.input);
    sprintf(tmp2_, "%.*s", s1 - s0, kb_picker_.input + s0);
    sprintf(render_scratch_, "\033[%d;%dHCallsign: %s%s%s%s%s%s%-*s\033[0m",
            top + 2, left + 2,
            in_foc ? sgr_sel() : sgr_menubar(), tmp1_,
            (s1 > s0) ? sgr_menusel() : "", tmp2_,
            in_foc ? sgr_sel() : sgr_menubar(),
            (s1 < slen) ? (kb_picker_.input + s1) : "", pad, "");
    write_str(render_scratch_);

    const int l_foc = (kb_picker_.focus_zone == OYK_KB_FOCUS_LIST) ? 1 : 0;
    sprintf(render_scratch_, "\033[%d;%dH%s %-20s %-16s %-26s \033[0m",
            top + 4, left + 2, sgr_list_hdr(),
            oyk_gui_table_column(OYK_TBL_KICK_BAN_USERS, 0),
            oyk_gui_table_column(OYK_TBL_KICK_BAN_USERS, 1), "");
    write_str(render_scratch_);
    if (kb_picker_.user_count == 0) {
        sprintf(render_scratch_, "\033[%d;%dH(no active inbound users)", top + 5, left + 4);
        write_str(render_scratch_);
    } else {
        for (int i = 0; i < kb_picker_.visible_rows && (kb_picker_.scroll_offset + i) < kb_picker_.user_count; ++i) {
            int ui_idx = kb_picker_.scroll_offset + i;
            const OykKickBanUser& u = kb_picker_.users[ui_idx];
            int hi = (ui_idx == kb_picker_.selected_idx);
            sprintf(render_scratch_, "\033[%d;%dH%s %-20.20s %-16.16s %-26s \033[0m",
                    top + 5 + i, left + 2,
                    hi ? (l_foc ? sgr_menusel() : sgr_sel()) : "",
                    u.callsign, u.since_hms, "");
            write_str(render_scratch_);
        }
    }

    sprintf(render_scratch_, "\033[%d;%dHReason  : %s %-56.56s \033[0m",
            top + 11, left + 2,
            (kb_picker_.focus_zone == OYK_KB_FOCUS_REASON) ? sgr_sel() : sgr_menubar(),
            kb_picker_.reason);
    write_str(render_scratch_);
    if (is_ban) {
        sprintf(render_scratch_, "\033[%d;%dHBan Type: %s < %-4s > \033[0m   Duration: %s %-15.15s \033[0m",
                top + 13, left + 2,
                (kb_picker_.focus_zone == OYK_KB_FOCUS_BAN_TYPE) ? sgr_sel() : sgr_menubar(),
                kb_picker_.ban_hard ? "Hard" : "Soft",
                (kb_picker_.focus_zone == OYK_KB_FOCUS_BAN_DUR) ? sgr_sel() : sgr_menubar(),
                kb_picker_.duration);
        write_str(render_scratch_);
    }
    if (wiz_err_[0]) {
        sprintf(render_scratch_, "\033[%d;%dH%s %-66.66s \033[0m", top + h - 4, left + 2, sgr_warn(), wiz_err_);
        write_str(render_scratch_);
    }
    draw_hdiv(top + h - 3, left, w);
    OykTuiBackend b = make_tui_backend();
    OykTuiButton btns[2];
    btns[0].label = is_ban ? " Ban  " : " Kick "; btns[0].enabled = 1;
    btns[1].label = "Cancel"; btns[1].enabled = 1;
    int b_act = -1;
    if (kb_picker_.focus_zone == OYK_KB_FOCUS_BTN_OK) b_act = 0;
    else if (kb_picker_.focus_zone == OYK_KB_FOCUS_BTN_CXL) b_act = 1;
    oyk_tui_draw_button_row(&b, mr.top + h - 2, mr.left + 2, w - 4,
                            btns, 2, b_act, "Tab:Focus  Up/Dn:Pick  Esc:Back");
}

void OykVtConsole::render_ban_modal() {
    render_kick_ban_picker_modal();
}

void OykVtConsole::render_confirm_format_modal() {
    OykTuiRect mr;
    oyk_tui_center_modal(term_rows_, term_cols_, 9, 60, &mr);
    const int top = mr.top + 1, left = mr.left + 1;
    draw_box(top, left, mr.h, mr.w, "CONFIRM DESTRUCTIVE FORMAT", 1, modal_close_btn());
    draw_shadow(top, left, mr.h, mr.w);
    sprintf(render_scratch_, "\033[%d;%dHType FORMAT to erase active storage and press Enter:", top + 2, left + 2);
    write_str(render_scratch_);
    sprintf(render_scratch_, "\033[%d;%dH> %s%-16.16s\033[0m", top + 4, left + 2, sgr_sel(), prompt_buf_);
    write_str(render_scratch_);
    draw_hdiv(top + 6, left, mr.w);
    sprintf(render_scratch_, "\033[%d;%dH%s %-56.56s \033[0m", top + 7, left + 1, sgr_menubar(), "Enter:Confirm   Esc:Cancel");
    write_str(render_scratch_);
}

void OykVtConsole::render_text_prompt() {
    OykTuiRect mr;
    oyk_tui_center_modal(term_rows_, term_cols_, 7, 56, &mr);
    const int top = mr.top + 1, left = mr.left + 1;
    draw_box(top, left, mr.h, mr.w, prompt_label_[0] ? prompt_label_ : "Edit Setting", 1, modal_close_btn());
    draw_shadow(top, left, mr.h, mr.w);
    sprintf(render_scratch_, "\033[%d;%dH%s> %-48.48s\033[0m", top + 2, left + 2, sgr_sel(), prompt_buf_);
    write_str(render_scratch_);
    draw_hdiv(top + 4, left, mr.w);
    sprintf(render_scratch_, "\033[%d;%dH%s %-52.52s \033[0m", top + 5, left + 1, sgr_menubar(), "Enter:OK   Esc:Cancel");
    write_str(render_scratch_);
}

void OykVtConsole::begin_prompt(OykVtPromptKind kind, const char* label, const char* prefill) {
    vt_str_copy(prompt_label_, sizeof(prompt_label_), label);
    vt_str_copy(prompt_buf_, sizeof(prompt_buf_), prefill);
    prompt_len_ = strlen(prompt_buf_);
    prompt_kind_ = kind;
    render();
}

void OykVtConsole::begin_rig_prompt(int sub_id, const char* label, const char* prefill) {
    rig_prompt_sub_ = sub_id;
    begin_prompt(OYK_VTP_RIG_INPUT, label, prefill);
}

void OykVtConsole::open_settings(int tab) {
    if (node_) draft_ = node_->config();
    const int ntabs = settings_tab_count();
    settings_tab_ = (tab >= 0 && tab < ntabs) ? tab : 0;
    memset(settings_sel_, 0, sizeof(settings_sel_));
    if (tab == 4) {
        for (int i = 0; i < draft_.peer_count; ++i) {
            if (draft_.peers[i].auto_learned) {
                settings_sel_[4] = i;
                break;
            }
        }
    }
    theme_scroll_ = 0;
    theme_preview_dirty_ = 0;
    wiz_btn_ = 0;
    wiz_id_[0] = '\0';
    dialog_fb_[0] = '\0';
    view_ = OYK_VT_VIEW_SETTINGS;
    render();
}

void OykVtConsole::commit_settings() {
    if (!node_) return;
    OykConfigApplyResult res;
    int save_ok = node_->apply_config(&draft_, 1, &res);
    if (ops_.on_config_applied) ops_.on_config_applied(ops_.plat_ctx);
    if (save_ok && res.saved_to_disk) {
        strcpy(dialog_fb_, "Settings saved & applied.");
        strcpy(status_fb_, "Settings saved & applied.");
    } else if (res.applied) {
        strcpy(dialog_fb_, "Applied IN MEMORY ONLY (read-only/no config file).");
        strcpy(status_fb_, "Settings applied IN MEMORY ONLY.");
    } else {
        vt_str_copy(dialog_fb_, sizeof(dialog_fb_), res.error[0] ? res.error : "Apply failed.");
        vt_str_copy(status_fb_, sizeof(status_fb_), dialog_fb_);
    }
}

void OykVtConsole::edit_current_settings_field() {
    int idx = settings_sel_[settings_tab_];
    if (settings_tab_ == 3) {
        if (idx >= 0 && idx < draft_.iface_count) open_edit_iface_dialog(idx);
        return;
    }
    if (settings_tab_ == 4) {
        if (idx >= 0 && idx < draft_.peer_count) open_edit_peer_dialog(idx);
        return;
    }
    char pre[96];
    pre[0] = '\0';
    const char* lbl = "Edit Value";
    if (settings_tab_ == 0) {
        if (idx == 5) { draft_.accept_incoming = !draft_.accept_incoming; render(); return; }
        if (idx == 6) { draft_.learned_peer_policy = vt_cycle_lpol(draft_.learned_peer_policy, 1); render(); return; }
        if (idx == 11 && ops_.has_flash_logging) { draft_.allow_flash_logging = !draft_.allow_flash_logging; render(); return; }
        if (idx == 0) { lbl = "Node Callsign"; oyk_format_callsign(&draft_.callsign, pre, sizeof(pre)); }
        else if (idx == 1) { lbl = "Node Alias"; oyk_format_callsign(&draft_.alias, pre, sizeof(pre)); }
        else if (idx == 2) { lbl = "Terminal SSID (0-15)"; sprintf(pre, "%u", static_cast<unsigned int>(draft_.terminal_ssid)); }
        else if (idx == 3) { lbl = "Welcome Message"; vt_str_copy(pre, sizeof(pre), draft_.welcome_text); }
        else if (idx == 4) { lbl = "Info Message"; vt_str_copy(pre, sizeof(pre), draft_.info_text); }
        else if (idx == 7) { lbl = "New User Welcome"; vt_str_copy(pre, sizeof(pre), draft_.new_user_welcome); }
        else if (idx == 8) { lbl = "Interfaces File"; vt_str_copy(pre, sizeof(pre), draft_.interfaces_file); }
        else if (idx == 9) { lbl = "Peers File"; vt_str_copy(pre, sizeof(pre), draft_.peers_file); }
        else { lbl = "Themes File"; vt_str_copy(pre, sizeof(pre), draft_.themes_file); }
    } else if (settings_tab_ == 1) {
        if (idx == 0) { draft_.bbs_enabled = !draft_.bbs_enabled; render(); return; }
        if (idx == 4) { draft_.bbs_files_enabled = !draft_.bbs_files_enabled; render(); return; }
        if (idx == 1) { lbl = "BBS SSID (0-15)"; sprintf(pre, "%u", static_cast<unsigned int>(draft_.bbs_ssid)); }
        else if (idx == 2) { lbl = "BBS Callsign"; oyk_format_callsign(&draft_.bbs_callsign, pre, sizeof(pre)); }
        else if (idx == 3) { lbl = "BBS Alias"; oyk_format_callsign(&draft_.bbs_alias, pre, sizeof(pre)); }
        else if (idx == 5) { lbl = "BBS Files Root"; vt_str_copy(pre, sizeof(pre), draft_.bbs_files_path); }
        else if (idx == 6) { lbl = "BBS Mail Path"; vt_str_copy(pre, sizeof(pre), draft_.bbs_mail_path); }
        else { lbl = "BBS Welcome"; vt_str_copy(pre, sizeof(pre), draft_.bbs_welcome); }
    } else if (settings_tab_ == 2) {
        if (idx == 0) { draft_.chat_enabled = !draft_.chat_enabled; render(); return; }
        if (idx == 1) { lbl = "CHAT SSID (0-15)"; sprintf(pre, "%u", static_cast<unsigned int>(draft_.chat_ssid)); }
        else if (idx == 2) { lbl = "CHAT Callsign"; oyk_format_callsign(&draft_.chat_callsign, pre, sizeof(pre)); }
        else if (idx == 3) { lbl = "CHAT Alias"; oyk_format_callsign(&draft_.chat_alias, pre, sizeof(pre)); }
        else if (idx == 4) { lbl = "Default Topic"; vt_str_copy(pre, sizeof(pre), draft_.chat_topic); }
        else { lbl = "CHAT Welcome"; vt_str_copy(pre, sizeof(pre), draft_.chat_welcome); }
    } else if (settings_tab_ == 5) {
        if (idx == 0) { draft_.rig_enabled = !draft_.rig_enabled; render(); return; }
        if (idx == 1) { strcpy(draft_.rig_protocol, vt_strieq_ci(draft_.rig_protocol, "rigctl") ? "radiofoundry" : "rigctl"); render(); return; }
        if (idx == 5) { draft_.rig_notify = !draft_.rig_notify; render(); return; }
        if (idx == 2) { lbl = "Radio Host / IP"; vt_str_copy(pre, sizeof(pre), draft_.rig_host); }
        else if (idx == 3) { lbl = "Rig Port"; sprintf(pre, "%u", static_cast<unsigned int>(draft_.rig_port)); }
        else { lbl = "Poll Interval (sec)"; sprintf(pre, "%u", static_cast<unsigned int>(draft_.rig_poll_sec)); }
    } else {
        if (idx == 0) { draft_.printer_enabled = !draft_.printer_enabled; render(); return; }
        if (idx == 2) {
            if (vt_strieq_ci(draft_.printer_protocol, "generic")) strcpy(draft_.printer_protocol, "mx80");
            else if (vt_strieq_ci(draft_.printer_protocol, "mx80")) strcpy(draft_.printer_protocol, "escp2");
            else strcpy(draft_.printer_protocol, "generic");
            render(); return;
        }
        if (idx == 5) { draft_.printer_condensed = !draft_.printer_condensed; render(); return; }
        if (idx == 1) { lbl = "Printer Device"; vt_str_copy(pre, sizeof(pre), draft_.printer_device); }
        else if (idx == 3) { lbl = "Printer Baud"; sprintf(pre, "%lu", static_cast<unsigned long>(draft_.printer_baud ? draft_.printer_baud : 9600UL)); }
        else { lbl = "Printer Log Mask"; sprintf(pre, "0x%lX", static_cast<unsigned long>(draft_.printer_level)); }
    }
    begin_prompt(OYK_VTP_SET_TEXT, lbl, pre);
}

OYK_NOINLINE void OykVtConsole::commit_prompt() {
    OykVtPromptKind pk = prompt_kind_;
    char val[96];
    vt_str_copy(val, sizeof(val), prompt_buf_);
    prompt_kind_ = OYK_VTP_NONE;
    if (pk == OYK_VTP_LTERM_CONNECT) {
        if (val[0]) open_local_term_target(val);
        else render();
        return;
    }
    if (pk == OYK_VTP_FM_UPLOAD) {
        int ex = 0;
        if (val[0]) oyk_gui_filemgr_upload(&file_mgr_, val, 1, &ex);
        render(); return;
    }
    if (pk == OYK_VTP_FM_MKDIR) {
        if (val[0]) oyk_gui_filemgr_mkdir(&file_mgr_, val);
        render(); return;
    }
    if (pk == OYK_VTP_FM_RENAME) {
        if (val[0]) oyk_gui_filemgr_rename(&file_mgr_, val);
        render(); return;
    }
    if (pk == OYK_VTP_RIG_INPUT) {
        if (ops_.commit_rig_prompt) ops_.commit_rig_prompt(ops_.plat_ctx, this, val);
        render(); return;
    }
    int idx = settings_sel_[settings_tab_];
    if (settings_tab_ == 0) {
        if (idx == 0) oyk_parse_callsign(val, &draft_.callsign);
        else if (idx == 1) { if (!val[0]) memset(&draft_.alias, 0, sizeof(draft_.alias)); else oyk_parse_callsign(val, &draft_.alias); }
        else if (idx == 2) {
            oyk_u8 s = 0;
            if (oyk_parse_ssid_str(val, &s)) draft_.terminal_ssid = s;
            else strcpy(dialog_fb_, "Invalid SSID (must be integer 0..15).");
        }
        else if (idx == 3) vt_str_copy(draft_.welcome_text, sizeof(draft_.welcome_text), val);
        else if (idx == 4) vt_str_copy(draft_.info_text, sizeof(draft_.info_text), val);
        else if (idx == 7) vt_str_copy(draft_.new_user_welcome, sizeof(draft_.new_user_welcome), val);
        else if (idx == 8) vt_str_copy(draft_.interfaces_file, sizeof(draft_.interfaces_file), val);
        else if (idx == 9) vt_str_copy(draft_.peers_file, sizeof(draft_.peers_file), val);
        else if (idx == 10) vt_str_copy(draft_.themes_file, sizeof(draft_.themes_file), val);
    } else if (settings_tab_ == 1) {
        if (idx == 1) {
            oyk_u8 s = 0;
            if (oyk_parse_ssid_str(val, &s)) draft_.bbs_ssid = s;
            else strcpy(dialog_fb_, "Invalid SSID (must be integer 0..15).");
        }
        else if (idx == 2) { if (!val[0]) memset(&draft_.bbs_callsign, 0, sizeof(draft_.bbs_callsign)); else oyk_parse_callsign(val, &draft_.bbs_callsign); }
        else if (idx == 3) { if (!val[0]) memset(&draft_.bbs_alias, 0, sizeof(draft_.bbs_alias)); else oyk_parse_callsign(val, &draft_.bbs_alias); }
        else if (idx == 5) vt_str_copy(draft_.bbs_files_path, sizeof(draft_.bbs_files_path), val);
        else if (idx == 6) vt_str_copy(draft_.bbs_mail_path, sizeof(draft_.bbs_mail_path), val);
        else if (idx == 7) vt_str_copy(draft_.bbs_welcome, sizeof(draft_.bbs_welcome), val);
    } else if (settings_tab_ == 2) {
        if (idx == 1) {
            oyk_u8 s = 0;
            if (oyk_parse_ssid_str(val, &s)) draft_.chat_ssid = s;
            else strcpy(dialog_fb_, "Invalid SSID (must be integer 0..15).");
        }
        else if (idx == 2) { if (!val[0]) memset(&draft_.chat_callsign, 0, sizeof(draft_.chat_callsign)); else oyk_parse_callsign(val, &draft_.chat_callsign); }
        else if (idx == 3) { if (!val[0]) memset(&draft_.chat_alias, 0, sizeof(draft_.chat_alias)); else oyk_parse_callsign(val, &draft_.chat_alias); }
        else if (idx == 4) vt_str_copy(draft_.chat_topic, sizeof(draft_.chat_topic), val);
        else if (idx == 5) vt_str_copy(draft_.chat_welcome, sizeof(draft_.chat_welcome), val);
    } else if (settings_tab_ == 5) {
        if (idx == 2) vt_str_copy(draft_.rig_host, sizeof(draft_.rig_host), val);
        else if (idx == 3) { long p = strtol(val, NULL, 10); if (p > 0 && p <= 65535L) draft_.rig_port = static_cast<oyk_u16>(p); }
        else if (idx == 4) { long p = strtol(val, NULL, 10); if (p >= 0 && p <= 3600L) draft_.rig_poll_sec = static_cast<oyk_u16>(p); }
    } else if (settings_tab_ == 6 && ops_.enable_printer) {
        if (idx == 1) vt_str_copy(draft_.printer_device, sizeof(draft_.printer_device), val);
        else if (idx == 3) { long b = strtol(val, NULL, 10); if (b >= 300L) draft_.printer_baud = static_cast<oyk_u32>(b); }
        else if (idx == 4) oyk_parse_log_mask(val, &draft_.printer_level);
    }
    render();
}

void OykVtConsole::on_local_term_event(oyk_u32 sid, int event_type,
                                       const oyk_u8* data, size_t len, const char* reason) {
    if (sid != lterm_sid_) {
        if (lterm_opening_ && lterm_sid_ == 0 && sid != 0) {
            lterm_sid_ = sid;
        } else {
            return;
        }
    }
    if (event_type == 1) {
        vt_push_lterm_line(lterm_lines_, &lterm_line_count_, "*** Connected.");
        lterm_scroll_ = 0;
    } else if (event_type == 2 && data && len > 0) {
        int in_csi = 0;
        for (size_t i = 0; i < len; ++i) {
            oyk_u8 ch = data[i];
            if (in_csi) {
                if (ch >= 0x40U && ch <= 0x7EU) in_csi = 0;
                continue;
            }
            if (ch == 0x1BU) {
                if (i + 1 < len && data[i + 1] == '[') { in_csi = 1; ++i; }
                continue;
            }
            if (ch >= 0x80U) ch = static_cast<oyk_u8>('?');
            int act = oyk_term_eol_feed_byte(&lterm_eol_, ch);
            if (act == OYK_TERM_ACT_NEWLINE) {
                lterm_curline_[lterm_curline_len_] = '\0';
                vt_push_lterm_line(lterm_lines_, &lterm_line_count_, lterm_curline_);
                lterm_curline_len_ = 0;
                lterm_scroll_ = 0;
            } else if (act == OYK_TERM_ACT_BS) {
                if (lterm_curline_len_ > 0) {
                    --lterm_curline_len_;
                    lterm_curline_[lterm_curline_len_] = '\0';
                }
            } else if (act == OYK_TERM_ACT_CHAR && (ch == '\t' || (ch >= 0x20U && ch <= 0x7EU))) {
                if (lterm_curline_len_ >= 199) {
                    lterm_curline_[lterm_curline_len_] = '\0';
                    vt_push_lterm_line(lterm_lines_, &lterm_line_count_, lterm_curline_);
                    lterm_curline_len_ = 0;
                }
                lterm_curline_[lterm_curline_len_++] = (ch == '\t') ? ' ' : static_cast<char>(ch);
                lterm_curline_[lterm_curline_len_] = '\0';
                lterm_scroll_ = 0;
            }
        }
    } else if (event_type == 3) {
        if (lterm_curline_len_ > 0) {
            lterm_curline_[lterm_curline_len_] = '\0';
            vt_push_lterm_line(lterm_lines_, &lterm_line_count_, lterm_curline_);
            lterm_curline_len_ = 0;
        }
        lterm_sid_ = 0;
        lterm_is_local_ = 0;
        char msg[80];
        sprintf(msg, "*** Disconnected (%s)", reason ? reason : "Closed");
        vt_push_lterm_line(lterm_lines_, &lterm_line_count_, msg);
        lterm_scroll_ = 0;
    }
    if (!lterm_opening_ && view_ == OYK_VT_VIEW_LOCAL_TERM) render();
}

void OykVtConsole::feed_input(const oyk_u8* data, size_t len) {
    if (!data || len == 0) return;
    for (size_t i = 0; i < len; ++i) {
        handle_char(data[i], last_ms_);
    }
}

void OykVtConsole::tick(oyk_u32 now_ms) {
    now_ms_ = now_ms;
    last_ms_ = now_ms;
    if (esc_state_ == 1 && (now_ms - esc_ms_) >= 150UL) {
        esc_state_ = 0;
        esc_len_ = 0;
        handle_key_code(OYK_VTK_ESC);
    }
    if (reboot_pending_) {
        oyk_u32 drain = ops_.reboot_drain_ms ? ops_.reboot_drain_ms : 300UL;
        int disc_left = node_ ? node_->disconnecting_count() : 0;
        if ((now_ms - reboot_ms_) >= drain || (disc_left == 0 && ops_.reboot_drain_ms == 0UL)) {
            reboot_pending_ = 0;
            if (node_ && ops_.reboot_drain_ms > 500UL) node_->finish_shutdown();
            if (ops_.on_reboot_commit) ops_.on_reboot_commit(ops_.plat_ctx, reboot_poweroff_);
        }
    }
    if (ops_.on_tick) {
        ops_.on_tick(ops_.plat_ctx, this, now_ms);
    }
}

OYK_NOINLINE void OykVtConsole::handle_mouse_event(int row1, int col1, int kind) {
    if (!node_) return;
    const int r0 = row1 - 1;
    const int c0 = col1 - 1;
    if (prompt_kind_ != OYK_VTP_NONE) {
        if (kind == 4) handle_key_code(OYK_VTK_UP);
        else if (kind == 5) handle_key_code(OYK_VTK_DOWN);
        else if (kind == 2) handle_key_code(OYK_VTK_ESC);
        else if (kind == 0) {
            OykTuiRect mr;
            if (prompt_kind_ == OYK_VTP_BAN_CALL) {
                oyk_tui_center_modal(term_rows_, term_cols_, wiz_btn_ ? 6 : 21, wiz_btn_ ? 46 : 74, &mr);
                if (modal_close_btn() && oyk_tui_hit_close_btn(&mr, r0, c0)) { handle_key_code(OYK_VTK_ESC); return; }
            } else {
                int ph = 7, pw = 56;
                if (prompt_kind_ == OYK_VTP_TERM_SID) { ph = 16; pw = 64; }
                else if (prompt_kind_ == OYK_VTP_ADD_WIZARD || prompt_kind_ == OYK_VTP_EDIT_IFACE) { ph = 19; pw = 68; }
                else if (prompt_kind_ == OYK_VTP_EDIT_PEER) { ph = 18; pw = 64; }
                else if (prompt_kind_ == OYK_VTP_CONFIRM_FORMAT) { ph = 9; pw = 60; }
                oyk_tui_center_modal(term_rows_, term_cols_, ph, pw, &mr);
                if (modal_close_btn() && oyk_tui_hit_close_btn(&mr, r0, c0)) { handle_key_code(OYK_VTK_ESC); return; }
            }
        }
        return;
    }

    if (kind == 4 || kind == 5) {
        if (view_ == OYK_VT_VIEW_LOCAL_TERM) handle_key_code((kind == 4) ? OYK_VTK_PGUP : OYK_VTK_PGDN);
        else handle_key_code((kind == 4) ? OYK_VTK_UP : OYK_VTK_DOWN);
        return;
    }

    if ((view_ == OYK_VT_VIEW_LOCAL_TERM || view_ == OYK_VT_VIEW_CONSOLE) && lterm_help_open_) {
        if (kind == 2) { lterm_help_open_ = 0; render(); return; }
        if (kind == 0) {
            OykTuiRect mr;
            oyk_tui_center_modal(term_rows_, term_cols_, 19, 68, &mr);
            if (oyk_tui_hit_close_btn(&mr, r0, c0) || !oyk_tui_point_in_rect(&mr, r0, c0)) {
                lterm_help_open_ = 0;
                render();
            }
        }
        return;
    }

    if (kind == 2) {
        if (view_ == OYK_VT_VIEW_CONSOLE) handle_key_code(OYK_VTK_F10);
        else handle_key_code(OYK_VTK_ESC);
        return;
    }
    if (kind != 0) return;

    if (view_ == OYK_VT_VIEW_LOCAL_TERM) {
        OykTuiTermLayout tlay;
        oyk_tui_compute_term_layout(term_rows_, term_cols_, &tlay);
        if (r0 == tlay.hotkey_row) {
            if (c0 >= 1 && c0 <= 14) { lterm_ctrl_a_ = 0; lterm_help_open_ = 1; render(); }
            else if (c0 >= 16 && c0 <= 23) exec_local_term_cmd(OYK_TCMD_CONNECT);
            else if (c0 >= 25 && c0 <= 44) exec_local_term_cmd(OYK_TCMD_BBS);
            else if (c0 >= 46 && c0 <= 58) exec_local_term_cmd(OYK_TCMD_CYCLE_EOL);
            else if (c0 >= 60) exec_local_term_cmd(OYK_TCMD_CONSOLE);
        }
        return;
    }

    if (view_ == OYK_VT_VIEW_CONSOLE) {
        OykTuiConsoleLayout lay;
        oyk_tui_compute_console_layout(term_rows_, term_cols_, &lay);
        if (row1 == 1) {
            if (col1 >= 2 && col1 <= 7) handle_key_code(OYK_VTK_ALT_N);
            else if (col1 >= 9 && col1 <= 14) handle_key_code(OYK_VTK_ALT_H);
            else if (col1 >= term_cols_ - 11) handle_key_code(OYK_VTK_F10);
            else if (col1 >= term_cols_ - 33) handle_key_code(OYK_VTK_TAB);
        } else if (r0 == lay.status_row && c0 >= lay.cols - 20) {
            exec_menu_hotkey(node_->accept_incoming() ? 'd' : 'a');
        }
    } else if (view_ == OYK_VT_VIEW_MENU) {
        if (row1 == 1) {
            if (col1 >= 2 && col1 <= 7) { handle_key_code(OYK_VTK_ALT_N); return; }
            if (col1 >= 9 && col1 <= 14) { handle_key_code(OYK_VTK_ALT_H); return; }
        }
        if (active_menu_ == 1) {
            OykTuiRect hrect;
            hrect.top = 1; hrect.left = 8; hrect.h = 5; hrect.w = 32;
            if (!oyk_tui_point_in_rect(&hrect, r0, c0)) {
                handle_key_code(OYK_VTK_ESC);
                return;
            }
            if (r0 == 2) { help_menu_sel_ = 0; handle_key_code(OYK_VTK_ENTER); }
            else if (r0 == 4) { help_menu_sel_ = 1; handle_key_code(OYK_VTK_ENTER); }
            return;
        }
        const char* labels[15];
        int keys[15], seps[15], total = 0, acts = 0;
        build_menu_entries(labels, keys, seps, &total, &acts);
        if (row1 < 2 || row1 > 2 + total + 1 || col1 < 2 || col1 > 37) {
            handle_key_code(OYK_VTK_ESC);
            return;
        }
        int act_idx = 0;
        for (int i = 0; i < total; ++i) {
            if (seps[i]) continue;
            if (row1 == 3 + i) {
                menu_sel_ = act_idx;
                handle_key_code(OYK_VTK_ENTER);
                break;
            }
            ++act_idx;
        }
    } else if (view_ == OYK_VT_VIEW_SETTINGS) {
        OykTuiRect mr;
        oyk_tui_center_modal(term_rows_, term_cols_, 21, 74, &mr);
        if (modal_close_btn() && oyk_tui_hit_close_btn(&mr, r0, c0)) { handle_key_code(OYK_VTK_ESC); return; }
        const int top1 = mr.top + 1, left1 = mr.left + 1;
        const int ntabs = settings_tab_count();
        const int th_tab = theme_tab_index();
        if (row1 == top1 + 1) {
            int tx = left1 + 2;
            for (int t = 0; t < ntabs; ++t) {
                int tw = static_cast<int>(strlen(oyk_gui_settings_tab_title_ex(t, ops_.enable_printer, 1, 1))) + 2;
                if (col1 >= tx && col1 < tx + tw) {
                    settings_tab_ = t;
                    wiz_btn_ = 0;
                    render();
                    break;
                }
                tx += tw + 1;
            }
        } else if (settings_tab_ == th_tab && row1 == top1 + 3 && c0 >= mr.left + 10 && c0 <= mr.left + 36) {
            handle_key_code((c0 < mr.left + 22) ? OYK_VTK_LEFT : OYK_VTK_RIGHT);
        } else if (row1 == top1 + 19) {
            if (col1 >= left1 + 49) handle_key_code(OYK_VTK_ESC);
            else if (col1 >= left1 + 35) handle_key_code('s');
        } else {
            int row_base = top1 + ((settings_tab_ == th_tab) ? 5 : ((settings_tab_ == 3 || settings_tab_ == 4) ? 4 : 3));
            int cnt = settings_tab_item_count(settings_tab_);
            if (row1 >= row_base && row1 < row_base + cnt && row1 < top1 + 16) {
                int idx = (settings_tab_ == th_tab ? theme_scroll_ : 0) + (row1 - row_base);
                if (idx >= 0 && idx < cnt) {
                    if (idx == settings_sel_[settings_tab_]) handle_key_code(OYK_VTK_ENTER);
                    else { settings_sel_[settings_tab_] = idx; render(); }
                }
            }
        }
    } else if (view_ == OYK_VT_VIEW_REBOOT && !reboot_pending_) {
        OykTuiRect mr;
        int auto_cnt = node_ ? node_->auto_learned_peer_count() : 0;
        oyk_tui_center_modal(term_rows_, term_cols_, auto_cnt > 0 ? 13 : 12, auto_cnt > 0 ? 72 : 68, &mr);
        if (modal_close_btn() && oyk_tui_hit_close_btn(&mr, r0, c0)) { handle_key_code(OYK_VTK_ESC); return; }
        if (auto_cnt > 0) {
            OykTuiButton btns[4];
            btns[0].label = "Save & Exit"; btns[0].enabled = 1;
            btns[1].label = "Discard"; btns[1].enabled = 1;
            btns[2].label = "Review Peers"; btns[2].enabled = 1;
            btns[3].label = "Cancel"; btns[3].enabled = 1;
            int hit = oyk_tui_hit_button_row_ex(mr.top + 11, mr.left + 2, mr.w - 4, btns, 4, r0, c0, is_monochrome_theme_mode());
            if (hit == 0) handle_key_code('s');
            else if (hit == 1) handle_key_code('d');
            else if (hit == 2) handle_key_code('r');
            else if (hit == 3) handle_key_code(OYK_VTK_ESC);
        } else {
            OykTuiButton btns[2];
            btns[0].label = ops_.reboot_btn_label ? ops_.reboot_btn_label : "Reboot"; btns[0].enabled = 1;
            btns[1].label = "Cancel"; btns[1].enabled = 1;
            int hit = oyk_tui_hit_button_row_ex(mr.top + 10, mr.left + 2, mr.w - 4, btns, 2, r0, c0, is_monochrome_theme_mode());
            if (hit == 0) handle_key_code('y');
            else if (hit == 1) handle_key_code(OYK_VTK_ESC);
        }
    } else {
        OykTuiRect mr;
        int ph = (view_ == OYK_VT_VIEW_FILES) ? 21 : ((view_ == OYK_VT_VIEW_ABOUT) ? 18 : 17);
        int pw = (view_ == OYK_VT_VIEW_FILES || view_ == OYK_VT_VIEW_ABOUT) ? 76 : 70;
        oyk_tui_center_modal(term_rows_, term_cols_, ph, pw, &mr);
        if (modal_close_btn() && oyk_tui_hit_close_btn(&mr, r0, c0)) handle_key_code(OYK_VTK_ESC);
    }
}

void OykVtConsole::handle_char(oyk_u8 ch, oyk_u32 now_ms) {
    if (esc_state_ == 4) {
        x10_buf_[x10_len_++] = ch;
        if (x10_len_ >= 3U) {
            int cb = static_cast<int>(x10_buf_[0]) - 32;
            int col1 = static_cast<int>(x10_buf_[1]) - 32;
            int row1 = static_cast<int>(x10_buf_[2]) - 32;
            esc_state_ = 0; x10_len_ = 0;
            int kind = -1;
            if (cb == 64 || (cb & 0x43) == 64) kind = 4;
            else if (cb == 65 || (cb & 0x43) == 65) kind = 5;
            else if ((cb & 3) == 0) kind = 0;
            else if ((cb & 3) == 2) kind = 2;
            if (kind >= 0) handle_mouse_event(row1, col1, kind);
        }
        return;
    }
    if (esc_state_ == 0) {
        if (ch == 0x1BU) { esc_state_ = 1; esc_len_ = 0; esc_ms_ = now_ms; return; }
        if (ch == '\r' || ch == '\n') { handle_key_code(OYK_VTK_ENTER); return; }
        if (ch == '\t') { handle_key_code(OYK_VTK_TAB); return; }
        if (ch == 0x08U || ch == 0x7FU) { handle_key_code(OYK_VTK_BS); return; }
        handle_key_code(static_cast<int>(ch));
        return;
    }
    if (esc_state_ == 1) {
        if (ch == '[') { esc_state_ = 2; esc_len_ = 0; return; }
        if (ch == 'O') { esc_state_ = 3; esc_len_ = 0; return; }
        esc_state_ = 0;
        if (ch == 'n' || ch == 'N') { handle_key_code(OYK_VTK_ALT_N); return; }
        if (ch == 'h' || ch == 'H') { handle_key_code(OYK_VTK_ALT_H); return; }
        handle_key_code(OYK_VTK_ESC);
        if (ch == '\r' || ch == '\n') handle_key_code(OYK_VTK_ENTER);
        else if (ch == '\t') handle_key_code(OYK_VTK_TAB);
        else if (ch == 0x08U || ch == 0x7FU) handle_key_code(OYK_VTK_BS);
        else handle_key_code(static_cast<int>(ch));
        return;
    }
    if (esc_state_ == 2 && esc_len_ == 0 && ch == 'M') {
        esc_state_ = 4; x10_len_ = 0; return;
    }
    if (esc_len_ + 1 < sizeof(esc_buf_)) {
        esc_buf_[esc_len_++] = static_cast<char>(ch);
        esc_buf_[esc_len_] = '\0';
    }
    if (esc_state_ == 3) {
        esc_state_ = 0;
        if (ch == 'P') handle_key_code(OYK_VTK_F1);
        else if (ch == 'Q') handle_key_code(OYK_VTK_F2);
        else if (ch == 'R') handle_key_code(OYK_VTK_F3);
        else if (ch == 'S') handle_key_code(OYK_VTK_F4);
        else if (ch == 'A') handle_key_code(OYK_VTK_UP);
        else if (ch == 'B') handle_key_code(OYK_VTK_DOWN);
        else if (ch == 'C') handle_key_code(OYK_VTK_RIGHT);
        else if (ch == 'D') handle_key_code(OYK_VTK_LEFT);
        return;
    }
    if (ch >= '@' && ch <= '~') {
        esc_state_ = 0;
        if ((ch == 'M' || ch == 'm') && esc_buf_[0] == '<') {
            if (ch == 'm') return;
            const char* p = esc_buf_ + 1;
            int btn = atoi(p);
            const char* s1 = strchr(p, ';');
            if (!s1) return;
            int col1 = atoi(s1 + 1);
            const char* s2 = strchr(s1 + 1, ';');
            if (!s2) return;
            int row1 = atoi(s2 + 1);
            int kind = -1;
            if (btn == 64 || (btn & 0x43) == 64) kind = 4;
            else if (btn == 65 || (btn & 0x43) == 65) kind = 5;
            else if ((btn & 64) == 0) {
                if ((btn & 3) == 0) kind = 0;
                else if ((btn & 3) == 2) kind = 2;
            }
            if (kind >= 0) handle_mouse_event(row1, col1, kind);
            return;
        }
        if (ch == 'c' && (esc_buf_[0] == '?' || esc_buf_[0] == '>')) {
            if (esc_buf_[0] == '?') {
                if (strstr(esc_buf_, ";22") != NULL) term_type_ = OYK_VT_TERM_VT340;
                else if (strncmp(esc_buf_, "?1;", 3) == 0 || strcmp(esc_buf_, "?1") == 0) term_type_ = OYK_VT_TERM_VT100;
                else if (term_type_ < OYK_VT_TERM_VT220) term_type_ = OYK_VT_TERM_VT220;
            } else {
                term_type_ = OYK_VT_TERM_XTERM256;
            }
            if (term_type_ >= OYK_VT_TERM_VT340 && !mouse_enabled_) {
                mouse_enabled_ = 1;
                write_str("\033[?1000h\033[?1006h");
            }
            render();
            return;
        }
        if (ch == 'R' && esc_buf_[0] != '?') {
            const char* semi = strchr(esc_buf_, ';');
            if (semi) {
                int r = atoi(esc_buf_), c = atoi(semi + 1);
                if (r >= 24 && c >= 80) {
                    if (r > 50) r = 50;
                    if (c > 132) c = 132;
                    if (r != term_rows_ || c != term_cols_) {
                        term_rows_ = r; term_cols_ = c; render();
                    }
                }
            }
            return;
        }
        if (ch == 'A') handle_key_code(OYK_VTK_UP);
        else if (ch == 'B') handle_key_code(OYK_VTK_DOWN);
        else if (ch == 'C') handle_key_code(OYK_VTK_RIGHT);
        else if (ch == 'D') handle_key_code(OYK_VTK_LEFT);
        else if (ch == 'H') handle_key_code(OYK_VTK_HOME);
        else if (ch == 'F') handle_key_code(OYK_VTK_END);
        else if (ch == 'Z') handle_key_code(OYK_VTK_BACKTAB);
        else if (strcmp(esc_buf_, "1~") == 0) handle_key_code(OYK_VTK_HOME);
        else if (strcmp(esc_buf_, "3~") == 0) handle_key_code(OYK_VTK_DEL);
        else if (strcmp(esc_buf_, "4~") == 0) handle_key_code(OYK_VTK_END);
        else if (strcmp(esc_buf_, "5~") == 0) handle_key_code(OYK_VTK_PGUP);
        else if (strcmp(esc_buf_, "6~") == 0) handle_key_code(OYK_VTK_PGDN);
        else if (strcmp(esc_buf_, "11~") == 0) handle_key_code(OYK_VTK_F1);
        else if (strcmp(esc_buf_, "12~") == 0) handle_key_code(OYK_VTK_F2);
        else if (strcmp(esc_buf_, "13~") == 0) handle_key_code(OYK_VTK_F3);
        else if (strcmp(esc_buf_, "14~") == 0) handle_key_code(OYK_VTK_F4);
        else if (strcmp(esc_buf_, "20~") == 0) handle_key_code(OYK_VTK_F9);
        else if (strcmp(esc_buf_, "21~") == 0) handle_key_code(OYK_VTK_F10);
    }
}

void OykVtConsole::handle_key_code(int key) {
    if (prompt_kind_ != OYK_VTP_NONE) { handle_modal_key(key); return; }
    switch (view_) {
        case OYK_VT_VIEW_MENU:          handle_menu_key(key); break;
        case OYK_VT_VIEW_SETTINGS:      handle_settings_key(key); break;
        case OYK_VT_VIEW_FILES:         handle_files_key(key); break;
        case OYK_VT_VIEW_YAPP_UPLOAD:   handle_yapp_upload_key(key); break;
        case OYK_VT_VIEW_YAPP_DOWNLOAD: handle_yapp_download_key(key); break;
        case OYK_VT_VIEW_RIG:
            if (ops_.handle_rig_key) ops_.handle_rig_key(ops_.plat_ctx, this, key);
            else if (key == OYK_VTK_ESC) { view_ = OYK_VT_VIEW_CONSOLE; render(); }
            break;
        case OYK_VT_VIEW_STORAGE:
            if (ops_.handle_storage_key) ops_.handle_storage_key(ops_.plat_ctx, this, key);
            else if (key == OYK_VTK_ESC) { view_ = OYK_VT_VIEW_CONSOLE; render(); }
            break;
        case OYK_VT_VIEW_HW:
            if (ops_.handle_hw_key) ops_.handle_hw_key(ops_.plat_ctx, this, key);
            else if (key == OYK_VTK_ESC) { view_ = OYK_VT_VIEW_CONSOLE; render(); }
            break;
        case OYK_VT_VIEW_LORA:
            if (ops_.handle_lora_key) ops_.handle_lora_key(ops_.plat_ctx, this, key);
            else if (key == OYK_VTK_ESC) { view_ = OYK_VT_VIEW_CONSOLE; render(); }
            break;
        case OYK_VT_VIEW_REBOOT:        handle_reboot_key(key); break;
        case OYK_VT_VIEW_ABOUT:         handle_about_key(key); break;
        case OYK_VT_VIEW_LOCAL_TERM:    handle_local_term_key(key); break;
        default:                        handle_console_key(key); break;
    }
}

void OykVtConsole::exec_menu_hotkey(int key) {
    if (key == 'a' || key == 'A') {
        if (node_) node_->set_accept_incoming(1);
        strcpy(status_fb_, "New incoming connections are now ALLOWED.");
        render();
    } else if (key == 'd' || key == 'D') {
        if (node_) node_->set_accept_incoming(0);
        strcpy(status_fb_, "New incoming connections are now DENIED.");
        render();
    } else if (key == 'l' || key == 'L') {
        lterm_ctrl_a_ = 0; lterm_help_open_ = 0; view_ = OYK_VT_VIEW_LOCAL_TERM; render();
    } else if ((key == 'v' || key == 'V') && ops_.has_passthru) {
        view_ = OYK_VT_VIEW_CONSOLE;
        if (ops_.on_enter_passthru) ops_.on_enter_passthru(ops_.plat_ctx);
        else render();
    } else if (key == 'f' || key == 'F') {
        dialog_fb_[0] = '\0'; fm_preview_active_ = 0; files_focus_btn_ = 0; refresh_files_lists();
        view_ = OYK_VT_VIEW_FILES; render();
    } else if (key == 'r' || key == 'R') {
        dialog_fb_[0] = '\0'; view_ = OYK_VT_VIEW_RIG; render();
    } else if (key == 's' || key == 'S') {
        open_settings(0);
    } else if (key == 't' || key == 'T') {
        open_bans_dialog();
    } else if (key == 'b' || key == 'B') {
        open_bans_dialog();
    } else if ((key == 'k' || key == 'K') && ops_.has_lora_view) {
        view_ = OYK_VT_VIEW_LORA; render();
    } else if ((key == 'p' || key == 'P') && ops_.has_hw_view) {
        view_ = OYK_VT_VIEW_HW; render();
    } else if ((key == 'g' || key == 'G') && ops_.has_storage_view) {
        status_fb_[0] = '\0'; dialog_fb_[0] = '\0'; view_ = OYK_VT_VIEW_STORAGE; render();
    } else if ((key == 'u' || key == 'U') && ops_.has_reboot_view) {
        reboot_pending_ = 0; reboot_poweroff_ = 0; view_ = OYK_VT_VIEW_REBOOT; render();
    } else if (key == '?') {
        about_scroll_ = 0; view_ = OYK_VT_VIEW_ABOUT; render();
    }
}

void OykVtConsole::handle_console_key(int key) {
    if (lterm_help_open_) {
        if (key == OYK_VTK_ESC || key == OYK_VTK_ENTER || key == ' ') {
            lterm_help_open_ = 0;
            render();
        }
        return;
    }
    if (key == 0x0E || key == OYK_VTK_F10 || key == OYK_VTK_ALT_N) {
        active_menu_ = 0; view_ = OYK_VT_VIEW_MENU; menu_sel_ = 0; render();
    } else if (key == OYK_VTK_ALT_H) {
        active_menu_ = 1; view_ = OYK_VT_VIEW_MENU; help_menu_sel_ = 0; render();
    } else if (key == OYK_VTK_TAB || key == OYK_VTK_F9) {
        lterm_ctrl_a_ = 0; lterm_help_open_ = 0; view_ = OYK_VT_VIEW_LOCAL_TERM; render();
    } else if (key == 0x0C) {
        send_size_probe(); render();
    }
}

void OykVtConsole::handle_menu_key(int key) {
    if (key == OYK_VTK_ESC || key == OYK_VTK_F10 || key == 0x0E) {
        view_ = OYK_VT_VIEW_CONSOLE; render(); return;
    }
    if (key == OYK_VTK_ALT_N) {
        if (active_menu_ != 0) { active_menu_ = 0; menu_sel_ = 0; render(); }
        else { view_ = OYK_VT_VIEW_CONSOLE; render(); }
        return;
    }
    if (key == OYK_VTK_ALT_H) {
        if (active_menu_ != 1) { active_menu_ = 1; help_menu_sel_ = 0; render(); }
        else { view_ = OYK_VT_VIEW_CONSOLE; render(); }
        return;
    }
    if (key == OYK_VTK_LEFT || key == OYK_VTK_RIGHT) {
        active_menu_ = 1 - active_menu_;
        if (active_menu_ == 0) menu_sel_ = 0; else help_menu_sel_ = 0;
        render();
        return;
    }
    if (active_menu_ == 1) {
        if (key == OYK_VTK_UP || key == OYK_VTK_DOWN) {
            help_menu_sel_ = 1 - help_menu_sel_; render(); return;
        }
        if (key == OYK_VTK_HOME) { help_menu_sel_ = 0; render(); return; }
        if (key == OYK_VTK_END) { help_menu_sel_ = 1; render(); return; }
        int hchosen = 0;
        if (key == OYK_VTK_ENTER) hchosen = (help_menu_sel_ == 0) ? 'h' : '?';
        else if (key == 'h' || key == 'H') hchosen = 'h';
        else if (key == '?') hchosen = '?';
        if (!hchosen) return;
        view_ = OYK_VT_VIEW_CONSOLE;
        if (hchosen == 'h') {
            lterm_ctrl_a_ = 0;
            lterm_help_open_ = 1;
            render();
        } else {
            exec_menu_hotkey('?');
        }
        return;
    }
    if (key == 'x' || key == 'X') {
        view_ = OYK_VT_VIEW_CONSOLE; render(); return;
    }
    const char* labels[16];
    int keys[16], seps[16], total = 0, acts = 0;
    build_menu_entries(labels, keys, seps, &total, &acts);
    if (acts <= 0) return;

    int act_keys[16], ak = 0;
    for (int i = 0; i < total; ++i) {
        if (!seps[i]) act_keys[ak++] = keys[i];
    }
    if (key == OYK_VTK_UP) { menu_sel_ = (menu_sel_ + acts - 1) % acts; render(); return; }
    if (key == OYK_VTK_DOWN) { menu_sel_ = (menu_sel_ + 1) % acts; render(); return; }
    if (key == OYK_VTK_HOME) { menu_sel_ = 0; render(); return; }
    if (key == OYK_VTK_END) { menu_sel_ = acts - 1; render(); return; }

    int chosen = 0;
    if (key == OYK_VTK_ENTER) {
        chosen = act_keys[menu_sel_ % acts];
    } else {
        for (int i = 0; i < acts; ++i) {
            if (key == act_keys[i] || (act_keys[i] >= 'a' && act_keys[i] <= 'z' && key == (act_keys[i] - 32))) {
                chosen = act_keys[i];
                break;
            }
        }
    }
    if (!chosen) return;
    view_ = OYK_VT_VIEW_CONSOLE;
    if (chosen == 'x') render();
    else exec_menu_hotkey(chosen);
}

void OykVtConsole::cycle_theme_choice(int dir) {
    if (is_monochrome_theme_mode()) {
        int is_inv = vt_strieq_ci(draft_.theme_name, "light") ? 1 : 0;
        vt_str_copy(draft_.theme_name, sizeof(draft_.theme_name), is_inv ? "dark" : "light");
        theme_preview_dirty_ = 1;
        sprintf(dialog_fb_, "Mode: %s (S/F2:Save  Esc:Revert).",
                oyk_gui_theme_mono_label(!is_inv, 1));
        return;
    }
    const char* names[OYK_MAX_THEMES + 2];
    int n_names = 0;
    names[n_names++] = "dark";
    names[n_names++] = "light";
    for (int ti = 0; ti < draft_.theme_count && ti < OYK_MAX_THEMES; ++ti) {
        if (!oyk_theme_is_builtin(draft_.themes[ti].name)) names[n_names++] = draft_.themes[ti].name;
    }
    const char* cur = draft_.theme_name[0] ? draft_.theme_name : "dark";
    int ci = 0;
    for (int i = 0; i < n_names; ++i) { if (strcmp(names[i], cur) == 0) { ci = i; break; } }
    ci = (dir > 0) ? ((ci + 1) % n_names) : ((ci + n_names - 1) % n_names);
    vt_str_copy(draft_.theme_name, sizeof(draft_.theme_name), names[ci]);
    theme_preview_dirty_ = 1;
    sprintf(dialog_fb_, "Previewing '%.14s' (S/F2:Save  Esc:Revert).", draft_.theme_name);
}

OYK_NOINLINE void OykVtConsole::handle_settings_key(int key) {
    const int ntabs = settings_tab_count();
    const int th_tab = theme_tab_index();
    if (settings_tab_ == th_tab && wiz_btn_ && !is_monochrome_theme_mode()) {
        if (key == OYK_VTK_ESC) { wiz_btn_ = 0; render(); return; }
        if (key == OYK_VTK_ENTER) {
            oyk_u32 new_rgb = 0;
            if (!oyk_theme_parse_hex(wiz_id_, &new_rgb)) {
                strcpy(dialog_fb_, "Invalid #RRGGBB hex color."); wiz_btn_ = 0; render(); return;
            }
            const char* active = draft_.theme_name[0] ? draft_.theme_name : "dark";
            char tname[24];
            vt_str_copy(tname, sizeof(tname), active);
            if (oyk_theme_is_builtin(tname)) {
                if (draft_.theme_count >= OYK_MAX_THEMES) {
                    strcpy(dialog_fb_, "Maximum custom themes reached."); wiz_btn_ = 0; render(); return;
                }
                OykThemeConfig base_pal;
                oyk_theme_resolve_effective(&draft_, 0, 1, &base_pal);
                int dark_b = (strcmp(tname, "light") == 0) ? 0 : 1;
                char cname[24];
                oyk_theme_make_clone_name(&draft_, dark_b, cname, sizeof(cname));
                OykThemeConfig* nt = &draft_.themes[draft_.theme_count++];
                *nt = base_pal;
                nt->is_dark_base = dark_b ? 1 : 0;
                vt_str_copy(nt->name, sizeof(nt->name), cname);
                vt_str_copy(tname, sizeof(tname), nt->name);
            }
            int sel = settings_sel_[th_tab];
            for (int ti = 0; ti < draft_.theme_count; ++ti) {
                if (strcmp(draft_.themes[ti].name, tname) == 0) {
                    draft_.themes[ti].colors[sel] = new_rgb;
                    break;
                }
            }
            vt_str_copy(draft_.theme_name, sizeof(draft_.theme_name), tname);
            theme_preview_dirty_ = 1;
            sprintf(dialog_fb_, "Updated %s (%s).", tname, oyk_theme_role_label(sel));
            wiz_btn_ = 0; render(); return;
        }
        if (key == OYK_VTK_BS) { size_t n = strlen(wiz_id_); if (n > 0) wiz_id_[n - 1] = '\0'; render(); }
        else if (key >= 32 && key < 127) {
            size_t n = strlen(wiz_id_);
            if (n + 1 < sizeof(wiz_id_)) { wiz_id_[n] = static_cast<char>(key); wiz_id_[n + 1] = '\0'; }
            render();
        }
        return;
    }

    if (key == OYK_VTK_ESC) {
        theme_preview_dirty_ = 0;
        view_ = OYK_VT_VIEW_CONSOLE;
        strcpy(status_fb_, "Settings cancelled (no changes applied).");
        render();
        return;
    }
    if (key >= '1' && key <= ('0' + ntabs)) { settings_tab_ = key - '1'; render(); return; }
    if (key == OYK_VTK_TAB) { settings_tab_ = (settings_tab_ + 1) % ntabs; render(); return; }
    if (key == OYK_VTK_BACKTAB) { settings_tab_ = (settings_tab_ + ntabs - 1) % ntabs; render(); return; }
    if (key == OYK_VTK_LEFT || key == OYK_VTK_RIGHT) {
        if (settings_tab_ != th_tab) {
            settings_tab_ = (key == OYK_VTK_RIGHT) ? ((settings_tab_ + 1) % ntabs) : ((settings_tab_ + ntabs - 1) % ntabs);
            render(); return;
        }
        cycle_theme_choice((key == OYK_VTK_RIGHT) ? 1 : -1);
        render();
        return;
    }
    int cnt = settings_tab_item_count(settings_tab_);
    if (key == OYK_VTK_UP && cnt > 0) {
        settings_sel_[settings_tab_] = (settings_sel_[settings_tab_] + cnt - 1) % cnt; render(); return;
    }
    if (key == OYK_VTK_DOWN && cnt > 0) {
        settings_sel_[settings_tab_] = (settings_sel_[settings_tab_] + 1) % cnt; render(); return;
    }
    if (key == OYK_VTK_HOME && cnt > 0) { settings_sel_[settings_tab_] = 0; render(); return; }
    if (key == OYK_VTK_END && cnt > 0) { settings_sel_[settings_tab_] = cnt - 1; render(); return; }

    if (key == 's' || key == 'S' || key == OYK_VTK_F2) {
        commit_settings();
        theme_preview_dirty_ = 0;
        view_ = OYK_VT_VIEW_CONSOLE;
        render();
        return;
    }
    if (settings_tab_ == th_tab) {
        if (is_monochrome_theme_mode()) {
            if (key == ' ' || key == OYK_VTK_ENTER) { cycle_theme_choice(1); render(); }
            return;
        }
        if (key == 'x' || key == 'X' || key == 'd' || key == 'D') {
            if (draft_.theme_name[0] && !oyk_theme_is_builtin(draft_.theme_name)) {
                for (int ti = 0; ti < draft_.theme_count; ++ti) {
                    if (strcmp(draft_.themes[ti].name, draft_.theme_name) == 0) {
                        for (int k = ti; k + 1 < draft_.theme_count; ++k) draft_.themes[k] = draft_.themes[k + 1];
                        --draft_.theme_count;
                        break;
                    }
                }
                vt_str_copy(draft_.theme_name, sizeof(draft_.theme_name), "dark");
                theme_preview_dirty_ = 1;
            }
            render(); return;
        }
        if (key == 'e' || key == 'E' || key == OYK_VTK_ENTER) {
            OykThemeConfig pal;
            oyk_theme_resolve_effective(&draft_, 0, 1, &pal);
            oyk_theme_format_hex(pal.colors[settings_sel_[th_tab]], wiz_id_, sizeof(wiz_id_));
            wiz_btn_ = 1;
            render();
        }
        return;
    }
    if (settings_tab_ == 3) {
        if (key == 'n' || key == 'N' || key == 'a' || key == 'A') { open_add_iface_wizard(); return; }
        if ((key == 'e' || key == 'E' || key == OYK_VTK_ENTER) && draft_.iface_count > 0) {
            open_edit_iface_dialog(settings_sel_[3]); return;
        }
        if ((key == 'd' || key == 'D') && draft_.iface_count > 0) {
            int s = settings_sel_[3];
            for (int i = s; i + 1 < draft_.iface_count; ++i) draft_.ifaces[i] = draft_.ifaces[i + 1];
            --draft_.iface_count;
            if (settings_sel_[3] >= draft_.iface_count && settings_sel_[3] > 0) --settings_sel_[3];
            strcpy(dialog_fb_, "Removed interface from draft.");
            render(); return;
        }
    } else if (settings_tab_ == 4) {
        if (key == 'a' || key == 'A' || key == 'n' || key == 'N') { open_edit_peer_dialog(-1); return; }
        if ((key == 'e' || key == 'E' || key == OYK_VTK_ENTER) && draft_.peer_count > 0) {
            open_edit_peer_dialog(settings_sel_[4]); return;
        }
        if ((key == 'i' || key == 'I') && draft_.peer_count > 0) {
            draft_.peers[settings_sel_[4]].allow_inbound = !draft_.peers[settings_sel_[4]].allow_inbound; render(); return;
        }
        if ((key == 'o' || key == 'O') && draft_.peer_count > 0) {
            draft_.peers[settings_sel_[4]].allow_outbound = !draft_.peers[settings_sel_[4]].allow_outbound; render(); return;
        }
        if ((key == 'k' || key == 'K') && draft_.peer_count > 0) {
            draft_.peers[settings_sel_[4]].auto_learned = 0; render(); return;
        }
        if ((key == 'd' || key == 'D') && draft_.peer_count > 0) {
            int s = settings_sel_[4];
            for (int i = s; i + 1 < draft_.peer_count; ++i) draft_.peers[i] = draft_.peers[i + 1];
            --draft_.peer_count;
            if (settings_sel_[4] >= draft_.peer_count && settings_sel_[4] > 0) --settings_sel_[4];
            strcpy(dialog_fb_, "Removed peer from draft.");
            render(); return;
        }
    } else if (key == 'e' || key == 'E' || key == OYK_VTK_ENTER) {
        edit_current_settings_field();
    }
}

void OykVtConsole::handle_files_key(int key) {
    OykGuiFilePane* p = (file_mgr_.active_pane == 0) ? &file_mgr_.inc : &file_mgr_.files;
    if (fm_preview_active_) {
        if (key == OYK_VTK_ESC || key == OYK_VTK_ENTER || key == 'q' || key == 'Q' || key == 'v' || key == 'V') {
            fm_preview_active_ = 0; render();
        }
        return;
    }
    if (key == OYK_VTK_ESC) { view_ = OYK_VT_VIEW_CONSOLE; render(); return; }
    if (key == OYK_VTK_TAB || key == OYK_VTK_LEFT || key == OYK_VTK_RIGHT) {
        file_mgr_.active_pane = 1 - file_mgr_.active_pane; render(); return;
    }
    if (key == '1') { file_mgr_.active_pane = 0; render(); return; }
    if (key == '2') { file_mgr_.active_pane = 1; render(); return; }
    if (key == 'r' || key == 'R') {
        oyk_gui_filemgr_refresh(&file_mgr_); strcpy(file_mgr_.feedback, "Refreshed files lists."); render(); return;
    }
    if (key == OYK_VTK_UP && p->count > 0 && p->sel > 0) { --p->sel; render(); return; }
    if (key == OYK_VTK_DOWN && p->count > 0 && p->sel + 1 < p->count) { ++p->sel; render(); return; }
    if (key == OYK_VTK_BS || key == '<' || key == '-') { oyk_gui_filemgr_up(&file_mgr_, file_mgr_.active_pane); render(); return; }
    if (key == OYK_VTK_ENTER) {
        int act = oyk_gui_filemgr_activate(&file_mgr_, file_mgr_.active_pane);
        if (act == 0 && p->count > 0 && p->sel >= 0 && p->sel < p->count && !p->entries[p->sel].is_dir) {
            int trunc = 0;
            if (oyk_gui_filemgr_view(&file_mgr_, fm_preview_buf_, sizeof(fm_preview_buf_), &trunc)) fm_preview_active_ = 1;
        }
        render(); return;
    }
    if (key == 'a' || key == 'A') { int ex = 0; oyk_gui_filemgr_approve(&file_mgr_, 1, &ex); render(); return; }
    if (key == 'u' || key == 'U') { begin_prompt(OYK_VTP_FM_UPLOAD, "Upload local file path", ""); return; }
    if (key == 'n' || key == 'N') { begin_prompt(OYK_VTP_FM_MKDIR, "New subdirectory name", ""); return; }
    if (key == 'm' || key == 'M') {
        const char* cur = (p->count > 0 && p->sel >= 0 && p->sel < p->count && !p->entries[p->sel].is_parent) ? p->entries[p->sel].name : "";
        if (cur[0]) begin_prompt(OYK_VTP_FM_RENAME, "Rename entry to", cur);
        return;
    }
    if (key == 'd' || key == 'D') { oyk_gui_filemgr_delete(&file_mgr_); render(); return; }
    if (key == 'v' || key == 'V') {
        int trunc = 0;
        if (oyk_gui_filemgr_view(&file_mgr_, fm_preview_buf_, sizeof(fm_preview_buf_), &trunc)) fm_preview_active_ = 1;
        render();
    }
}

void OykVtConsole::handle_yapp_upload_key(int key) {
    OykGuiFilePane* p = &file_mgr_.files;
    if (key == OYK_VTK_ESC) { view_ = OYK_VT_VIEW_LOCAL_TERM; render(); return; }
    if (key == OYK_VTK_UP && p->count > 0 && p->sel > 0) { --p->sel; render(); return; }
    if (key == OYK_VTK_DOWN && p->count > 0 && p->sel + 1 < p->count) { ++p->sel; render(); return; }
    if (key == OYK_VTK_BS || key == '-') { oyk_gui_filemgr_up(&file_mgr_, 1); render(); return; }
    if (key == OYK_VTK_ENTER) {
        if (p->count > 0 && p->sel >= 0 && p->sel < p->count) {
            if (p->entries[p->sel].is_dir) {
                oyk_gui_filemgr_activate(&file_mgr_, 1);
                render();
            } else {
                open_yapp_download(p->entries[p->sel].name, p->entries[p->sel].size, p->entries[p->sel].size);
                render();
            }
        }
    }
}

void OykVtConsole::handle_yapp_download_key(int key) {
    if (key == OYK_VTK_ESC || key == OYK_VTK_ENTER || key == 0x18) {
        view_ = OYK_VT_VIEW_LOCAL_TERM;
        render();
    }
}

void OykVtConsole::handle_about_key(int key) {
    if (key == OYK_VTK_ESC || key == OYK_VTK_ENTER || key == 'q' || key == 'Q') {
        view_ = OYK_VT_VIEW_CONSOLE; render();
    } else if (key == OYK_VTK_DOWN) {
        ++about_scroll_; render();
    } else if (key == OYK_VTK_UP && about_scroll_ > 0) {
        --about_scroll_; render();
    }
}

void OykVtConsole::handle_reboot_key(int key) {
    if (reboot_pending_) return;
    const int auto_cnt = node_ ? node_->auto_learned_peer_count() : 0;
    if (key == OYK_VTK_ESC || key == 'n' || key == 'N') { view_ = OYK_VT_VIEW_CONSOLE; render(); return; }
    if (auto_cnt > 0) {
        if (key == 'e' || key == 'E' || key == 'r' || key == 'R') { open_settings(4); return; }
        if (key == 's' || key == 'S') {
            char err[64];
            node_->persist_auto_learned_peers(err, sizeof(err));
        } else if (key == 'd' || key == 'D') {
            node_->discard_auto_learned_peers();
        } else {
            return;
        }
    } else {
        if (ops_.handle_reboot_extra_key && ops_.handle_reboot_extra_key(ops_.plat_ctx, this, key)) {
            return;
        }
        if (key != 'y' && key != 'Y' && key != OYK_VTK_ENTER && key != 'p' && key != 'P') return;
        reboot_poweroff_ = (key == 'p' || key == 'P') ? 1 : 0;
    }
    if (node_ && ops_.reboot_drain_ms > 500UL) {
        char call_s[16], notice[128];
        oyk_format_callsign(&node_->config().callsign, call_s, sizeof(call_s));
        sprintf(notice, "\r*** Node %s going offline for firmware upgrade.\r", call_s);
        node_->begin_shutdown_with_notice(notice);
    }
    disable_mouse();
    reboot_pending_ = 1;
    reboot_ms_ = last_ms_;
    render();
}

void OykVtConsole::open_local_term_target(const char* target) {
    if (!node_ || !target || !target[0]) return;
    if (lterm_sid_ != 0) node_->close_local_terminal(lterm_sid_);
    lterm_sid_ = 0; lterm_curline_len_ = 0; lterm_curline_[0] = '\0'; lterm_scroll_ = 0;
    oyk_term_eol_init(&lterm_eol_, OYK_TERM_EOL_CR, 1);
    char err[64];
    lterm_opening_ = 1;
    int ok = node_->open_local_terminal(-1, target, &lterm_sid_, NULL, &lterm_is_local_, err, sizeof(err));
    lterm_opening_ = 0;
    if (!ok) vt_push_lterm_line(lterm_lines_, &lterm_line_count_, err);
    render();
}

int OykVtConsole::exec_local_term_cmd(int cmd) {
    switch (cmd) {
        case OYK_TCMD_CONNECT:
            begin_prompt(OYK_VTP_LTERM_CONNECT, "Connect (LOCAL/BBS/CHAT/CALL@ip)", "");
            return 0;
        case OYK_TCMD_LOCAL: open_local_term_target("LOCAL"); return 0;
        case OYK_TCMD_BBS:   open_local_term_target("BBS"); return 0;
        case OYK_TCMD_CHAT:  open_local_term_target("CHAT"); return 0;
        case OYK_TCMD_DISCONNECT:
            if (lterm_sid_ != 0 && node_) { node_->close_local_terminal(lterm_sid_); lterm_sid_ = 0; }
            render(); return 0;
        case OYK_TCMD_YAPP_SEND:
            open_yapp_upload();
            render();
            return 0;
        case OYK_TCMD_YAPP_ABORT:
            vt_push_lterm_line(lterm_lines_, &lterm_line_count_, "*** YAPP transfer aborted.");
            render(); return 0;
        case OYK_TCMD_CYCLE_EOL:
            oyk_term_eol_cycle_mode(&lterm_eol_);
            sprintf(tmp1_, "*** Terminal EOL set to %s.", oyk_term_eol_label(&lterm_eol_));
            vt_push_lterm_line(lterm_lines_, &lterm_line_count_, tmp1_);
            render(); return 0;
        case OYK_TCMD_PORTS:
            vt_push_lterm_line(lterm_lines_, &lterm_line_count_, "*** Configured Interfaces:");
            if (node_) {
                for (int pi = 0; pi < node_->iface_count(); ++pi) {
                    const OykIfaceRuntime& ir = node_->iface(pi);
                    sprintf(tmp1_, "  %-10s [%-8s] %s", ir.cfg.id, ir.cfg.type, ir.status);
                    vt_push_lterm_line(lterm_lines_, &lterm_line_count_, tmp1_);
                }
            }
            render(); return 0;
        case OYK_TCMD_CLEAR:
            lterm_line_count_ = 0; lterm_curline_len_ = 0; lterm_curline_[0] = '\0'; lterm_scroll_ = 0;
            render(); return 0;
        case OYK_TCMD_REDRAW:
            send_size_probe(); render(); return 0;
        case OYK_TCMD_CONSOLE:
            lterm_ctrl_a_ = 0; lterm_help_open_ = 0; view_ = OYK_VT_VIEW_CONSOLE; render(); return 1;
        case OYK_TCMD_SEND_CTRL_A:
            if (lterm_sid_ != 0 && node_) {
                oyk_u8 b = 0x01U;
                node_->send_local_bytes(lterm_sid_, &b, 1);
            } else {
                vt_push_lterm_line(lterm_lines_, &lterm_line_count_, "*** Not connected. Press Ctrl+A Z for help.");
            }
            render(); return 0;
        default: return 0;
    }
}

void OykVtConsole::handle_local_term_key(int key) {
    if (lterm_help_open_) {
        if (key == OYK_VTK_ESC || key == OYK_VTK_ENTER || key == ' ') {
            lterm_help_open_ = 0; render(); return;
        }
        int cmd = oyk_term_decode_ctrl_a_cmd(key);
        if (cmd != OYK_TCMD_NONE && cmd != OYK_TCMD_HELP && cmd != OYK_TCMD_CANCEL) {
            lterm_help_open_ = 0; exec_local_term_cmd(cmd);
        }
        return;
    }
    if (lterm_ctrl_a_) {
        lterm_ctrl_a_ = 0;
        int cmd = oyk_term_decode_ctrl_a_cmd(key);
        if (cmd == OYK_TCMD_CANCEL) { render(); return; }
        if (cmd == OYK_TCMD_HELP) { lterm_help_open_ = 1; render(); return; }
        if (cmd != OYK_TCMD_NONE) exec_local_term_cmd(cmd);
        else render();
        return;
    }
    if (key == 0x01) { lterm_ctrl_a_ = 1; render(); return; }
    if (key == OYK_VTK_ESC || key == OYK_VTK_TAB || key == OYK_VTK_F9) { exec_local_term_cmd(OYK_TCMD_CONSOLE); return; }
    if (key == OYK_VTK_F2) { exec_local_term_cmd(OYK_TCMD_CONNECT); return; }
    if (key == OYK_VTK_PGUP) { lterm_scroll_ += 6; render(); return; }
    if (key == OYK_VTK_PGDN) { lterm_scroll_ = (lterm_scroll_ > 6) ? (lterm_scroll_ - 6) : 0; render(); return; }
    if (key == OYK_VTK_HOME) { lterm_scroll_ = 10000; render(); return; }
    if (key == OYK_VTK_END)  { lterm_scroll_ = 0; render(); return; }
    if (key == OYK_VTK_ENTER) {
        lterm_input_[lterm_input_len_] = '\0';
        vt_str_copy(tmp1_, sizeof(tmp1_), lterm_input_);
        lterm_input_len_ = 0; lterm_input_[0] = '\0';
        sprintf(render_scratch_, "> %.190s", tmp1_);
        vt_push_lterm_line(lterm_lines_, &lterm_line_count_, render_scratch_);
        lterm_scroll_ = 0;
        if (lterm_sid_ != 0 && node_) {
            size_t eol_len = 0;
            const char* eol_s = oyk_term_eol_tx_bytes(&lterm_eol_, &eol_len);
            size_t ln = strlen(tmp1_);
            if (ln + eol_len < sizeof(tmp1_)) {
                memcpy(tmp1_ + ln, eol_s, eol_len);
                node_->send_local_bytes(lterm_sid_, reinterpret_cast<const oyk_u8*>(tmp1_), ln + eol_len);
            }
        } else {
            vt_push_lterm_line(lterm_lines_, &lterm_line_count_, "*** Not connected. Press Ctrl+A Z for help.");
        }
        render(); return;
    }
    if (key == OYK_VTK_BS && lterm_input_len_ > 0) {
        lterm_input_[--lterm_input_len_] = '\0'; render();
    } else if (key >= 32 && key < 127 && lterm_input_len_ + 4 < sizeof(lterm_input_)) {
        lterm_input_[lterm_input_len_++] = static_cast<char>(key);
        lterm_input_[lterm_input_len_] = '\0';
        render();
    }
}

int OykVtConsole::wizard_try_advance() {
    wiz_err_[0] = '\0';
    if (wiz_step_ == 0) {
        if (wiz_drv_ != wiz_last_drv_) wizard_apply_driver_defaults();
        wiz_step_ = 1; wiz_focus_ = 0; wiz_btn_ = 1; return 0;
    }
    if (wiz_step_ == 1) {
        if (!wiz_id_[0]) { strcpy(wiz_err_, "Interface ID cannot be empty."); wiz_focus_ = 0; return 0; }
        for (int i = 0; i < draft_.iface_count; ++i) {
            if (vt_strieq_ci(draft_.ifaces[i].id, wiz_id_)) {
                strcpy(wiz_err_, "Duplicate interface ID."); wiz_focus_ = 0; return 0;
            }
        }
        wiz_step_ = 2; wiz_focus_ = 0; wiz_btn_ = 1; return 0;
    }
    if (wiz_step_ == 2) {
        if (!wiz_ep_[0]) { strcpy(wiz_err_, "Endpoint cannot be empty."); wiz_focus_ = 0; return 0; }
        wiz_step_ = 3; wiz_focus_ = 0; wiz_btn_ = 1; return 0;
    }
    commit_iface_fields(draft_.iface_count);
    prompt_kind_ = OYK_VTP_NONE;
    return 1;
}

int OykVtConsole::edit_iface_try_save() {
    wiz_err_[0] = '\0';
    if (!wiz_id_[0]) { strcpy(wiz_err_, "Interface ID cannot be empty."); wiz_focus_ = 1; return 0; }
    for (int i = 0; i < draft_.iface_count; ++i) {
        if (i != wiz_edit_idx_ && vt_strieq_ci(draft_.ifaces[i].id, wiz_id_)) {
            strcpy(wiz_err_, "Duplicate interface ID."); wiz_focus_ = 1; return 0;
        }
    }
    commit_iface_fields(wiz_edit_idx_);
    prompt_kind_ = OYK_VTP_NONE;
    return 1;
}

int OykVtConsole::edit_peer_try_save() {
    wiz_err_[0] = '\0';
    OykCallsign cs;
    if (!oyk_parse_callsign(ban_call_tmp_, &cs)) { strcpy(wiz_err_, "Invalid AX.25 callsign."); wiz_focus_ = 1; return 0; }
    char cfmt[16];
    oyk_format_callsign(&cs, cfmt, sizeof(cfmt));
    if (!wiz_id_[0]) oyk_derive_default_peer_id(&draft_, cfmt, wiz_id_, sizeof(wiz_id_));
    if (wiz_ep_[0] && oyk_is_all_digits(wiz_ep_)) {
        oyk_u32 did = 0;
        if (!oyk_parse_dmr_id(wiz_ep_, &did)) { strcpy(wiz_err_, "Invalid DMR ID (allowed 1..16777214)."); wiz_focus_ = 4; return 0; }
    }
    int slot = (wiz_edit_idx_ >= 0) ? wiz_edit_idx_ : draft_.peer_count;
    commit_peer_fields(slot);
    prompt_kind_ = OYK_VTP_NONE;
    return 1;
}

void OykVtConsole::handle_wizard_key(int key) {
    if (key == OYK_VTK_ESC) { prompt_kind_ = OYK_VTP_NONE; strcpy(dialog_fb_, "Add interface cancelled."); render(); return; }
    if (key == 'b' || key == 'B' || key == 2) { if (wiz_step_ > 0) { --wiz_step_; wiz_focus_ = 0; render(); } return; }
    if (wiz_step_ == 0) {
        if (key >= '1' && key <= ('0' + ops_.driver_count)) { wiz_drv_ = key - '1'; wizard_apply_driver_defaults(); render(); return; }
        if (key == OYK_VTK_UP) { wiz_drv_ = (wiz_drv_ + ops_.driver_count - 1) % ops_.driver_count; wizard_apply_driver_defaults(); render(); return; }
        if (key == OYK_VTK_DOWN) { wiz_drv_ = (wiz_drv_ + 1) % ops_.driver_count; wizard_apply_driver_defaults(); render(); return; }
        if (key == OYK_VTK_ENTER) { wizard_try_advance(); render(); return; }
        return;
    }
    if (wiz_step_ == 3) {
        if (key == OYK_VTK_LEFT) wiz_btn_ = 0;
        else if (key == OYK_VTK_RIGHT) wiz_btn_ = (wiz_btn_ == 2) ? 2 : (wiz_btn_ + 1);
        else if (key == OYK_VTK_ENTER) {
            if (wiz_btn_ == 0) --wiz_step_;
            else if (wiz_btn_ == 2) prompt_kind_ = OYK_VTP_NONE;
            else wizard_try_advance();
        }
        render(); return;
    }
    int fcnt = wizard_step_field_count();
    if (key == OYK_VTK_UP) { wiz_focus_ = (wiz_focus_ + fcnt) % (fcnt + 1); render(); return; }
    if (key == OYK_VTK_DOWN || key == OYK_VTK_TAB) { wiz_focus_ = (wiz_focus_ + 1) % (fcnt + 1); render(); return; }
    if (wiz_focus_ == fcnt) {
        if (key == OYK_VTK_LEFT && wiz_btn_ > 0) --wiz_btn_;
        else if (key == OYK_VTK_RIGHT && wiz_btn_ < 2) ++wiz_btn_;
        else if (key == OYK_VTK_ENTER) {
            if (wiz_btn_ == 0) --wiz_step_;
            else if (wiz_btn_ == 2) prompt_kind_ = OYK_VTP_NONE;
            else wizard_try_advance();
        }
        render(); return;
    }
    if (wiz_step_ == 2) {
        if (driver_is_serial(wiz_drv_) && wiz_focus_ == 2) {
            if (key == ' ' || key == OYK_VTK_LEFT || key == OYK_VTK_RIGHT) {
                wiz_flow_ = static_cast<oyk_u8>(oyk_gui_cycle_flow_control(wiz_flow_, (key == OYK_VTK_LEFT) ? -1 : 1));
                render(); return;
            }
            if (key == OYK_VTK_ENTER) { wizard_try_advance(); render(); return; }
        }
        int tbase = driver_is_ip_net(wiz_drv_) ? 4 : ((driver_is_axip(wiz_drv_) || driver_is_serial(wiz_drv_)) ? 3 : 2);
        if (wiz_focus_ >= tbase) {
            int rel = wiz_focus_ - tbase;
            if (key == ' ' || key == OYK_VTK_LEFT || key == OYK_VTK_RIGHT) {
                if (rel == 0) wiz_flags_ ^= 1U;
                else if (rel == 1) wiz_flags_ ^= 2U;
                else if (rel == 2) wiz_flags_ ^= 0x20U;
                else {
                    oyk_u8 lp = vt_cycle_lpol(static_cast<oyk_u8>((wiz_flags_ >> 2) & 0x07U),
                                              (key == OYK_VTK_LEFT) ? -1 : 1);
                    wiz_flags_ = static_cast<oyk_u8>((wiz_flags_ & 0x23U) | ((lp & 0x07U) << 2));
                }
                render(); return;
            }
            if (key == OYK_VTK_ENTER) { wizard_try_advance(); render(); return; }
        }
    }
    char* tgt = NULL; size_t cap = 0;
    if (wiz_step_ == 1) {
        tgt = (wiz_focus_ == 0) ? wiz_id_ : wiz_desc_;
        cap = (wiz_focus_ == 0) ? sizeof(wiz_id_) : sizeof(wiz_desc_);
    } else {
        if (wiz_focus_ == 0) { tgt = wiz_ep_; cap = sizeof(wiz_ep_); }
        else if (driver_is_axip(wiz_drv_) && wiz_focus_ == 1) { tgt = wiz_mask_; cap = sizeof(wiz_mask_); }
        else if (driver_is_axip(wiz_drv_) && wiz_focus_ == 2) { tgt = wiz_peer_; cap = sizeof(wiz_peer_); }
        else if (wiz_focus_ == 1) { tgt = wiz_port_; cap = sizeof(wiz_port_); }
        else if (driver_is_ip_net(wiz_drv_) && wiz_focus_ == 2) { tgt = wiz_mask_; cap = sizeof(wiz_mask_); }
        else if (driver_is_ip_net(wiz_drv_) && wiz_focus_ == 3) { tgt = wiz_peer_; cap = sizeof(wiz_peer_); }
    }
    if (key == OYK_VTK_ENTER) { wizard_try_advance(); render(); return; }
    if (tgt && key == OYK_VTK_BS) { size_t n = strlen(tgt); if (n > 0) tgt[n - 1] = '\0'; render(); }
    else if (tgt && key >= 32 && key < 127) {
        size_t n = strlen(tgt);
        if (n + 1 < cap) { tgt[n] = static_cast<char>(key); tgt[n + 1] = '\0'; }
        render();
    }
}

void OykVtConsole::handle_edit_iface_key(int key) {
    if (key == OYK_VTK_ESC) { prompt_kind_ = OYK_VTP_NONE; strcpy(dialog_fb_, "Edit interface cancelled."); render(); return; }
    int fcnt = edit_iface_field_count();
    if (key == OYK_VTK_UP) { wiz_focus_ = (wiz_focus_ + fcnt) % (fcnt + 1); render(); return; }
    if (key == OYK_VTK_DOWN || key == OYK_VTK_TAB) { wiz_focus_ = (wiz_focus_ + 1) % (fcnt + 1); render(); return; }
    if (wiz_focus_ == fcnt) {
        if (key == OYK_VTK_LEFT || key == OYK_VTK_RIGHT) wiz_btn_ = 1 - wiz_btn_;
        else if (key == OYK_VTK_ENTER) { if (wiz_btn_ == 1) prompt_kind_ = OYK_VTP_NONE; else edit_iface_try_save(); }
        render(); return;
    }
    if (wiz_focus_ == 0) {
        if (key == OYK_VTK_LEFT || key == OYK_VTK_RIGHT) {
            wiz_drv_ = (key == OYK_VTK_LEFT) ? (wiz_drv_ + ops_.driver_count - 1) % ops_.driver_count
                                             : (wiz_drv_ + 1) % ops_.driver_count;
            render();
        } else if (key == OYK_VTK_ENTER) { edit_iface_try_save(); render(); }
        return;
    }
    int tbase = fcnt - 4;
    if (driver_is_serial(wiz_drv_) && wiz_focus_ == 5) {
        if (key == ' ' || key == OYK_VTK_LEFT || key == OYK_VTK_RIGHT) {
            wiz_flow_ = static_cast<oyk_u8>(oyk_gui_cycle_flow_control(wiz_flow_, (key == OYK_VTK_LEFT) ? -1 : 1));
            render(); return;
        }
        if (key == OYK_VTK_ENTER) { edit_iface_try_save(); render(); return; }
    }
    if (wiz_focus_ >= tbase) {
        int rel = wiz_focus_ - tbase;
        if (key == ' ' || key == OYK_VTK_LEFT || key == OYK_VTK_RIGHT) {
            if (rel == 0) wiz_flags_ ^= 1U;
            else if (rel == 1) wiz_flags_ ^= 2U;
            else if (rel == 2) wiz_flags_ ^= 0x20U;
            else {
                oyk_u8 lp = vt_cycle_lpol(static_cast<oyk_u8>((wiz_flags_ >> 2) & 0x07U),
                                          (key == OYK_VTK_LEFT) ? -1 : 1);
                wiz_flags_ = static_cast<oyk_u8>((wiz_flags_ & 0x23U) | ((lp & 0x07U) << 2));
            }
            render(); return;
        }
        if (key == OYK_VTK_ENTER) { edit_iface_try_save(); render(); return; }
    }
    char* tgt = NULL; size_t cap = 0;
    if (wiz_focus_ == 1) { tgt = wiz_id_; cap = sizeof(wiz_id_); }
    else if (wiz_focus_ == 2) { tgt = wiz_desc_; cap = sizeof(wiz_desc_); }
    else if (wiz_focus_ == 3) { tgt = wiz_ep_; cap = sizeof(wiz_ep_); }
    else if (driver_is_axip(wiz_drv_) && wiz_focus_ == 4) { tgt = wiz_mask_; cap = sizeof(wiz_mask_); }
    else if (driver_is_axip(wiz_drv_) && wiz_focus_ == 5) { tgt = wiz_peer_; cap = sizeof(wiz_peer_); }
    else if (wiz_focus_ == 4) { tgt = wiz_port_; cap = sizeof(wiz_port_); }
    else if (driver_is_ip_net(wiz_drv_) && wiz_focus_ == 5) { tgt = wiz_mask_; cap = sizeof(wiz_mask_); }
    else if (driver_is_ip_net(wiz_drv_) && wiz_focus_ == 6) { tgt = wiz_peer_; cap = sizeof(wiz_peer_); }
    if (key == OYK_VTK_ENTER) { edit_iface_try_save(); render(); }
    else if (tgt && key == OYK_VTK_BS) { size_t n = strlen(tgt); if (n > 0) tgt[n - 1] = '\0'; render(); }
    else if (tgt && key >= 32 && key < 127) {
        size_t n = strlen(tgt); if (n + 1 < cap) { tgt[n] = static_cast<char>(key); tgt[n + 1] = '\0'; } render();
    }
}

void OykVtConsole::handle_edit_peer_key(int key) {
    if (key == OYK_VTK_ESC) { prompt_kind_ = OYK_VTP_NONE; strcpy(dialog_fb_, "Edit peer cancelled."); render(); return; }
    if (key == OYK_VTK_UP) { wiz_focus_ = (wiz_focus_ + 8) % 9; render(); return; }
    if (key == OYK_VTK_DOWN || key == OYK_VTK_TAB) { wiz_focus_ = (wiz_focus_ + 1) % 9; render(); return; }
    if (wiz_focus_ == 8) {
        if (key == OYK_VTK_LEFT || key == OYK_VTK_RIGHT) wiz_btn_ = 1 - wiz_btn_;
        else if (key == OYK_VTK_ENTER || key == ' ') {
            if (wiz_btn_ == 1) prompt_kind_ = OYK_VTP_NONE; else edit_peer_try_save();
        }
        render(); return;
    }
    if (wiz_focus_ == 3) {
        if (key == OYK_VTK_LEFT || key == OYK_VTK_RIGHT || key == ' ') {
            if (draft_.iface_count > 0) {
                int idx = 0;
                for (int i = 0; i < draft_.iface_count; ++i) {
                    if (vt_strieq_ci(draft_.ifaces[i].id, ban_iface_tmp_)) { idx = i; break; }
                }
                idx = (key == OYK_VTK_LEFT) ? (idx + draft_.iface_count - 1) % draft_.iface_count
                                            : (idx + 1) % draft_.iface_count;
                vt_str_copy(ban_iface_tmp_, sizeof(ban_iface_tmp_), draft_.ifaces[idx].id);
            }
            render();
        } else if (key == OYK_VTK_ENTER) { edit_peer_try_save(); render(); }
        return;
    }
    if (wiz_focus_ == 6 || wiz_focus_ == 7) {
        if (key == ' ' || key == OYK_VTK_LEFT || key == OYK_VTK_RIGHT) {
            wiz_step_ ^= (wiz_focus_ == 6) ? 1 : 2; render();
        } else if (key == OYK_VTK_ENTER) { edit_peer_try_save(); render(); }
        return;
    }
    char* tgt = NULL; size_t cap = 0;
    if (wiz_focus_ == 0) { tgt = wiz_id_; cap = sizeof(wiz_id_); }
    else if (wiz_focus_ == 1) { tgt = ban_call_tmp_; cap = sizeof(ban_call_tmp_); }
    else if (wiz_focus_ == 2) { tgt = wiz_desc_; cap = sizeof(wiz_desc_); }
    else if (wiz_focus_ == 4) { tgt = wiz_ep_; cap = sizeof(wiz_ep_); }
    else if (wiz_focus_ == 5) { tgt = wiz_port_; cap = sizeof(wiz_port_); }
    if (key == OYK_VTK_ENTER) { edit_peer_try_save(); render(); }
    else if (tgt && key == OYK_VTK_BS) { size_t n = strlen(tgt); if (n > 0) tgt[n - 1] = '\0'; render(); }
    else if (tgt && key >= 32 && key < 127) {
        size_t n = strlen(tgt); if (n + 1 < cap) { tgt[n] = static_cast<char>(key); tgt[n + 1] = '\0'; } render();
    }
}

void OykVtConsole::handle_terminate_key(int key) {
    oyk_u32 sids[OYK_MAX_SESSIONS];
    int scnt = 0;
    for (int i = 0; i < node_->max_sessions() && scnt < OYK_MAX_SESSIONS; ++i) {
        if (node_->session_slot(i).state == OYK_SESS_CONNECTED) sids[scnt++] = node_->session_slot(i).id;
    }
    if (scnt == 0 || key == OYK_VTK_ESC) { prompt_kind_ = OYK_VTP_NONE; render(); return; }
    if (wiz_edit_idx_ >= scnt) wiz_edit_idx_ = scnt - 1;
    if (key == OYK_VTK_UP && wiz_edit_idx_ > 0) { --wiz_edit_idx_; render(); }
    else if (key == OYK_VTK_DOWN && wiz_edit_idx_ + 1 < scnt) { ++wiz_edit_idx_; render(); }
    else if (key == OYK_VTK_ENTER) {
        char msg[96];
        node_->terminate_session(sids[wiz_edit_idx_], msg, sizeof(msg));
        vt_str_copy(status_fb_, sizeof(status_fb_), msg);
        prompt_kind_ = OYK_VTP_NONE;
        render();
    }
}

OYK_NOINLINE void OykVtConsole::handle_bans_key(int key) {
    int bcnt = node_->ban_count();
    if (bcnt > 0 && wiz_edit_idx_ >= bcnt) wiz_edit_idx_ = bcnt - 1;
    if (key == OYK_VTK_ESC || key == 'c' || key == 'C') {
        prompt_kind_ = OYK_VTP_NONE;
        render();
        return;
    }
    if (key == OYK_VTK_UP && bcnt > 0) {
        wiz_edit_idx_ = (wiz_edit_idx_ + bcnt - 1) % bcnt;
        render(); return;
    }
    if (key == OYK_VTK_DOWN && bcnt > 0) {
        wiz_edit_idx_ = (wiz_edit_idx_ + 1) % bcnt;
        render(); return;
    }
    if (key == OYK_VTK_LEFT || key == OYK_VTK_BACKTAB) {
        bans_btn_ = (bans_btn_ + 3) % 4;
        if (bans_btn_ == 0 && bcnt == 0) bans_btn_ = 3;
        render(); return;
    }
    if (key == OYK_VTK_RIGHT || key == OYK_VTK_TAB) {
        bans_btn_ = (bans_btn_ + 1) % 4;
        if (bans_btn_ == 0 && bcnt == 0) bans_btn_ = 1;
        render(); return;
    }
    if ((key == 'u' || key == 'U') && bcnt > 0) {
        char msg[96];
        node_->unban_callsign(node_->ban_entry(wiz_edit_idx_).key, msg, sizeof(msg));
        vt_str_copy(wiz_err_, sizeof(wiz_err_), msg);
        vt_str_copy(status_fb_, sizeof(status_fb_), msg);
        render(); return;
    }
    if (key == 'k' || key == 'K') { open_kick_dialog(); return; }
    if (key == 'b' || key == 'B') { open_ban_dialog(); return; }
    if (key == OYK_VTK_ENTER || key == ' ') {
        if (bans_btn_ == 0 && bcnt > 0) {
            char msg[96];
            node_->unban_callsign(node_->ban_entry(wiz_edit_idx_).key, msg, sizeof(msg));
            vt_str_copy(wiz_err_, sizeof(wiz_err_), msg);
            vt_str_copy(status_fb_, sizeof(status_fb_), msg);
            render();
        } else if (bans_btn_ == 1) {
            open_kick_dialog();
        } else if (bans_btn_ == 2) {
            open_ban_dialog();
        } else {
            prompt_kind_ = OYK_VTP_NONE;
            render();
        }
    }
}

OYK_NOINLINE void OykVtConsole::handle_kick_ban_picker_key(int key) {
    const int is_ban = (kb_picker_.mode == OYK_KB_MODE_BAN) ? 1 : 0;
    if (key == OYK_VTK_ESC) { open_bans_dialog(); return; }

    /* Focus cycle order: Callsign -> List -> Reason -> [Ban Type -> Dur ->] Btn OK -> Btn Cancel */
    if (key == OYK_VTK_TAB || key == OYK_VTK_BACKTAB) {
        int order[7];
        int n = 0;
        order[n++] = OYK_KB_FOCUS_CALLSIGN;
        order[n++] = OYK_KB_FOCUS_LIST;
        order[n++] = OYK_KB_FOCUS_REASON;
        if (is_ban) {
            order[n++] = OYK_KB_FOCUS_BAN_TYPE;
            order[n++] = OYK_KB_FOCUS_BAN_DUR;
        }
        order[n++] = OYK_KB_FOCUS_BTN_OK;
        order[n++] = OYK_KB_FOCUS_BTN_CXL;
        int cur = 0;
        for (int i = 0; i < n; ++i) { if (order[i] == kb_picker_.focus_zone) { cur = i; break; } }
        int dir = (key == OYK_VTK_BACKTAB) ? -1 : 1;
        kb_picker_.focus_zone = order[(cur + n + dir) % n];
        render();
        return;
    }

    if (kb_picker_.focus_zone == OYK_KB_FOCUS_BTN_OK || kb_picker_.focus_zone == OYK_KB_FOCUS_BTN_CXL) {
        if (key == OYK_VTK_LEFT || key == OYK_VTK_RIGHT) {
            kb_picker_.focus_zone = (kb_picker_.focus_zone == OYK_KB_FOCUS_BTN_OK)
                                        ? OYK_KB_FOCUS_BTN_CXL : OYK_KB_FOCUS_BTN_OK;
            render(); return;
        }
        if (key == OYK_VTK_ENTER && kb_picker_.focus_zone == OYK_KB_FOCUS_BTN_CXL) {
            open_bans_dialog(); return;
        }
    }

    if (key == OYK_VTK_ENTER) {
        if (!kb_picker_.input[0]) {
            strcpy(wiz_err_, "Enter a callsign first.");
            render(); return;
        }
        char msg[96];
        int ok = 0;
        if (is_ban) {
            oyk_u32 flags = kb_picker_.ban_hard ? OYK_BAN_HARD_BAN : OYK_BAN_APPEAL_ALLOWED;
            ok = node_->ban_callsign(kb_picker_.input, flags,
                                     kb_picker_.reason[0] ? kb_picker_.reason : "BANNED BY OPERATOR",
                                     kb_picker_.duration[0] ? kb_picker_.duration : "permanent",
                                     msg, sizeof(msg));
        } else {
            ok = node_->kick_callsign(kb_picker_.input,
                                      kb_picker_.reason[0] ? kb_picker_.reason : "KICKED BY OPERATOR",
                                      msg, sizeof(msg));
        }
        if (ok) {
            vt_str_copy(status_fb_, sizeof(status_fb_), msg);
            open_bans_dialog();
            vt_str_copy(wiz_err_, sizeof(wiz_err_), msg);
            render();
        } else {
            vt_str_copy(wiz_err_, sizeof(wiz_err_), msg);
            render();
        }
        return;
    }

    if (oyk_kb_input_or_list_focused(&kb_picker_)) {
        if (key == OYK_VTK_UP) { oyk_kb_on_arrow(&kb_picker_, -1); render(); return; }
        if (key == OYK_VTK_DOWN) { oyk_kb_on_arrow(&kb_picker_, 1); render(); return; }
        if (key == OYK_VTK_BS) { oyk_kb_on_delete(&kb_picker_, 1); render(); return; }
        if (key == OYK_VTK_DEL) { oyk_kb_on_delete(&kb_picker_, 0); render(); return; }
        if (key >= 32 && key < 127) { oyk_kb_on_char(&kb_picker_, static_cast<char>(key)); render(); return; }
        return;
    }

    if (kb_picker_.focus_zone == OYK_KB_FOCUS_BAN_TYPE) {
        if (key == ' ' || key == OYK_VTK_LEFT || key == OYK_VTK_RIGHT) {
            kb_picker_.ban_hard = kb_picker_.ban_hard ? 0 : 1;
            render();
        }
        return;
    }

    char* tgt = (kb_picker_.focus_zone == OYK_KB_FOCUS_REASON)
                    ? kb_picker_.reason
                    : ((kb_picker_.focus_zone == OYK_KB_FOCUS_BAN_DUR) ? kb_picker_.duration : NULL);
    size_t cap = (kb_picker_.focus_zone == OYK_KB_FOCUS_REASON)
                     ? sizeof(kb_picker_.reason) : sizeof(kb_picker_.duration);
    if (!tgt) return;
    if (key == OYK_VTK_BS || key == OYK_VTK_DEL) {
        size_t n = strlen(tgt);
        if (n > 0) tgt[n - 1] = '\0';
        render();
    } else if (key >= 32 && key < 127) {
        size_t n = strlen(tgt);
        if (n + 1 < cap) { tgt[n] = static_cast<char>(key); tgt[n + 1] = '\0'; }
        render();
    }
}

void OykVtConsole::handle_ban_key(int key) {
    handle_kick_ban_picker_key(key);
}

void OykVtConsole::handle_modal_key(int key) {
    if (prompt_kind_ == OYK_VTP_ADD_WIZARD) { handle_wizard_key(key); return; }
    if (prompt_kind_ == OYK_VTP_EDIT_IFACE) { handle_edit_iface_key(key); return; }
    if (prompt_kind_ == OYK_VTP_EDIT_PEER) { handle_edit_peer_key(key); return; }
    if (prompt_kind_ == OYK_VTP_TERM_SID) { handle_terminate_key(key); return; }
    if (prompt_kind_ == OYK_VTP_BANS) { handle_bans_key(key); return; }
    if (prompt_kind_ == OYK_VTP_KICK || prompt_kind_ == OYK_VTP_BAN_CALL) {
        handle_kick_ban_picker_key(key); return;
    }
    if (prompt_kind_ == OYK_VTP_CONFIRM_FORMAT) {
        if (key == OYK_VTK_ESC) { prompt_kind_ = OYK_VTP_NONE; render(); return; }
        if (key == OYK_VTK_ENTER) {
            if (ops_.do_format_storage) {
                char fb[96];
                fb[0] = '\0';
                ops_.do_format_storage(ops_.plat_ctx, prompt_buf_, fb, sizeof(fb));
                vt_str_copy(status_fb_, sizeof(status_fb_), fb);
                vt_str_copy(dialog_fb_, sizeof(dialog_fb_), fb);
            }
            prompt_kind_ = OYK_VTP_NONE;
            render();
        } else if (key == OYK_VTK_BS && prompt_len_ > 0) {
            prompt_buf_[--prompt_len_] = '\0'; render();
        } else if (key >= 32 && key < 127 && prompt_len_ + 1 < sizeof(prompt_buf_)) {
            prompt_buf_[prompt_len_++] = static_cast<char>(key);
            prompt_buf_[prompt_len_] = '\0';
            render();
        }
        return;
    }
    if (key == OYK_VTK_ESC) { prompt_kind_ = OYK_VTP_NONE; render(); }
    else if (key == OYK_VTK_ENTER) { commit_prompt(); }
    else if (key == OYK_VTK_BS && prompt_len_ > 0) { prompt_buf_[--prompt_len_] = '\0'; render(); }
    else if (key >= 32 && key < 127 && prompt_len_ + 1 < sizeof(prompt_buf_)) {
        prompt_buf_[prompt_len_++] = static_cast<char>(key);
        prompt_buf_[prompt_len_] = '\0';
        render();
    }
}
