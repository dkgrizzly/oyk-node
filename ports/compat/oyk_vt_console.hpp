/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

#ifndef OYK_VT_CONSOLE_HPP
#define OYK_VT_CONSOLE_HPP

/*
 * Consolidated Strict C++98 / <= 1024 B Stack VT100/VT220/VT340/xterm-256 Console
 * shared across Teensy 4.1 (TinyTMUX), Raspberry Pi Pico / PicoCalc,
 * Luckfox Lyra RT-Thread / PicoCalc, and ESP32-C6 (M5Stack Unit C6L).
 */

#include "oyk_meta.h"
#include "oyk_portable.hpp"
#include "oyk_term.hpp"
#include "oyk_tui.hpp"
#include "oyk_gui.hpp"

typedef size_t (*OykVtTxFn)(const char* data, size_t len, void* ctx);

enum OykVtKeyCode {
    OYK_VTK_NONE = 0,
    OYK_VTK_UP = 1001,
    OYK_VTK_DOWN,
    OYK_VTK_RIGHT,
    OYK_VTK_LEFT,
    OYK_VTK_HOME,
    OYK_VTK_END,
    OYK_VTK_PGUP,
    OYK_VTK_PGDN,
    OYK_VTK_BACKTAB,
    OYK_VTK_F1,
    OYK_VTK_F2,
    OYK_VTK_F3,
    OYK_VTK_F4,
    OYK_VTK_F9,
    OYK_VTK_F10,
    OYK_VTK_ESC = 27,
    OYK_VTK_ENTER = 13,
    OYK_VTK_TAB = 9,
    OYK_VTK_BS = 127,
    OYK_VTK_DEL = 1020,
    OYK_VTK_ALT_N,
    OYK_VTK_ALT_H
};

enum OykVtTermType {
    OYK_VT_TERM_VT100 = 0,
    OYK_VT_TERM_VT220,
    OYK_VT_TERM_VT340,
    OYK_VT_TERM_XTERM256
};

enum OykVtView {
    OYK_VT_VIEW_CONSOLE = 0,
    OYK_VT_VIEW_MENU,
    OYK_VT_VIEW_SETTINGS,
    OYK_VT_VIEW_LOCAL_TERM,
    OYK_VT_VIEW_FILES,
    OYK_VT_VIEW_RIG,
    OYK_VT_VIEW_HW,
    OYK_VT_VIEW_LORA,
    OYK_VT_VIEW_STORAGE,
    OYK_VT_VIEW_REBOOT,
    OYK_VT_VIEW_ABOUT,
    OYK_VT_VIEW_YAPP_UPLOAD,
    OYK_VT_VIEW_YAPP_DOWNLOAD
};

enum OykVtPromptKind {
    OYK_VTP_NONE = 0,
    OYK_VTP_SET_TEXT,
    OYK_VTP_TERM_SID,
    OYK_VTP_BANS,
    OYK_VTP_KICK,
    OYK_VTP_BAN_CALL,
    OYK_VTP_ADD_WIZARD,
    OYK_VTP_EDIT_IFACE,
    OYK_VTP_EDIT_PEER,
    OYK_VTP_CONFIRM_FORMAT,
    OYK_VTP_LTERM_CONNECT,
    OYK_VTP_FM_UPLOAD,
    OYK_VTP_FM_MKDIR,
    OYK_VTP_FM_RENAME,
    OYK_VTP_RIG_INPUT
};

class OykVtConsole;

struct OykVtPlatformOps {
    void* plat_ctx;

    int enable_printer;
    int has_picocalc_hw;
    int has_flash_logging;
    int has_hw_view;
    int has_lora_view;
    int has_storage_view;
    int has_reboot_view;
    int has_passthru;

    const char* banner_prefix;
    const char* lterm_init_banner;
    const char* about_std_line;
    const char* about_radio_line;
    const char* about_gw_line;
    const char* about_notice_line;

    int driver_count;
    const char* driver_names[7];
    const char* driver_descs[7];
    const char* driver_def_ep[7];
    const char* driver_def_port[7];

    const char* menu_hw_label;      /* e.g. "[P] PSRAM Diagnostics..." */
    const char* menu_storage_label; /* e.g. "[G] Storage Manager..." */
    const char* menu_lora_label;     /* e.g. "[K] LoRa SX1262 Radio..." or NULL */
    const char* menu_reboot_label;   /* e.g. "[U] Enter BOOTSEL (UF2)..." */
    const char* menu_passthru_label; /* e.g. "[V] VT100 Pass-Thru..." */

    const char* reboot_modal_title;
    const char* reboot_btn_label;
    const char* reboot_warn_line;
    const char* reboot_idle_line;
    const char* reboot_pending_msg;
    oyk_u32 reboot_drain_ms;

    void (*format_banner_suffix)(void* ctx, int picocalc_hw, int battery_pct,
                                 char* out, size_t out_sz);
    void (*on_config_applied)(void* ctx);
    void (*on_tick)(void* ctx, OykVtConsole* con, oyk_u32 now_ms);

    void (*render_hw_view)(void* ctx, OykVtConsole* con);
    void (*handle_hw_key)(void* ctx, OykVtConsole* con, int key);

    void (*render_lora_view)(void* ctx, OykVtConsole* con);
    void (*handle_lora_key)(void* ctx, OykVtConsole* con, int key);

    void (*render_rig_view)(void* ctx, OykVtConsole* con);
    void (*handle_rig_key)(void* ctx, OykVtConsole* con, int key);
    void (*commit_rig_prompt)(void* ctx, OykVtConsole* con, const char* val);

    void (*render_storage_view)(void* ctx, OykVtConsole* con);
    void (*handle_storage_key)(void* ctx, OykVtConsole* con, int key);
    int  (*do_format_storage)(void* ctx, const char* confirm_text, char* fb_out, size_t fb_sz);

    int  (*get_reboot_extra_lines)(void* ctx, OykVtConsole* con, char* l1, size_t s1, char* l2, size_t s2);
    int  (*handle_reboot_extra_key)(void* ctx, OykVtConsole* con, int key);
    void (*on_reboot_commit)(void* ctx, int poweroff_req);
    void (*on_enter_passthru)(void* ctx);
};

class OykVtConsole {
public:
    OykVtConsole();

    void set_ops(const OykVtPlatformOps* ops);
    void init(OykPortableNode* node, OykVtTxFn tx_fn, void* tx_ctx);
    void on_usb_connect();
    void feed_input(const oyk_u8* data, size_t len);
    void set_now_ms(oyk_u32 now_ms) { now_ms_ = now_ms; }
    void tick(oyk_u32 now_ms);
    void render();

    void on_local_term_event(oyk_u32 sid, int event_type,
                             const oyk_u8* data, size_t len, const char* reason);

    void open_yapp_upload();
    void open_yapp_download(const char* filename, oyk_u32 transferred, oyk_u32 total);

    OykVtTermType term_type() const { return term_type_; }
    int term_rows() const { return term_rows_; }
    int term_cols() const { return term_cols_; }
    const char* term_type_label() const;
    OykVtView view_mode() const { return view_; }
    OykVtPromptKind prompt_kind() const { return prompt_kind_; }
    int settings_tab() const { return settings_tab_; }
    int settings_tab_count() const;
    int settings_sel() const { return settings_sel_[settings_tab_]; }
    int files_tab() const { return file_mgr_.active_pane; }
    int has_active_terminal() const { return (lterm_sid_ != 0) ? 1 : 0; }
    oyk_u32 local_term_sid() const { return lterm_sid_; }
    int mouse_enabled() const { return mouse_enabled_; }
    int reboot_pending() const { return reboot_pending_; }
    int reboot_poweroff() const { return reboot_poweroff_; }
    int storage_sel() const { return storage_sel_; }
    void set_storage_sel(int v) { storage_sel_ = v; }
    const char* status_line() const { return status_fb_; }
    const char* dialog_fb() const { return dialog_fb_; }
    void set_status_line(const char* s);
    void set_dialog_fb(const char* s);
    void set_battery_percent(int pct) { battery_pct_ = pct; }
    int battery_percent() const { return battery_pct_; }
    OykPortableNode* node() { return node_; }
    const OykPortableNode* node() const { return node_; }
    const OykVtPlatformOps& ops() const { return ops_; }
    void set_view(OykVtView v) { view_ = v; }
    void close_modal_view() { view_ = OYK_VT_VIEW_CONSOLE; }
    void begin_prompt(OykVtPromptKind kind, const char* label, const char* prefill);
    void begin_rig_prompt(int sub_id, const char* label, const char* prefill);
    int rig_prompt_sub() const { return rig_prompt_sub_; }

    /* Rendering primitives exposed to platform callbacks */
    void write_str(const char* s);
    void draw_box(int row, int col, int h, int w, const char* title, int clear_interior, int with_close = 0);
    void draw_shadow(int row, int col, int h, int w);
    void draw_hdiv(int row, int col, int w);
    int  modal_close_btn() const;
    const char* sgr_border() const;
    const char* sgr_title() const;
    const char* sgr_header() const;
    const char* sgr_menubar() const;
    const char* sgr_menusel() const;
    const char* sgr_list_hdr() const;
    const char* sgr_sel() const;
    const char* sgr_warn() const;
    const char* sgr_status_ok() const;
    const char* sgr_status_deny() const;
    const char* sgr_status_err() const;

    static void tui_get_size_cb(void* ctx, int* out_rows, int* out_cols);
    static void tui_put_text_cb(void* ctx, int row, int col, int max_w, int style, const char* text);
    static void tui_put_box_cb(void* ctx, int top, int left, int h, int w, int bdr, int fill, int clr);
    static void tui_put_hdiv_cb(void* ctx, int row, int left, int w, int style);
    static void tui_put_shadow_cb(void* ctx, int top, int left, int h, int w);
    OykTuiBackend make_tui_backend();

private:
    void send_size_probe();
    void disable_mouse();
    const OykConfig* active_theme_cfg() const;
    int theme_tab_index() const;
    int is_monochrome_theme_mode() const;
    void cycle_theme_choice(int dir);

    void render_console();
    void render_menu();
    void render_settings();
    void render_settings_node_tab(int top, int left);
    void render_settings_theme_tab(int top, int left, int w);
    void render_settings_list_tab(int top, int left);
    void render_files();
    void render_yapp_upload();
    void render_yapp_download();
    void render_rig();
    void render_reboot();
    void render_about();
    void render_local_term();
    void render_local_term_help_modal();
    void render_wizard_modal();
    void render_edit_iface_modal();
    void render_edit_peer_modal();
    void render_terminate_modal();
    void render_bans_modal();
    void render_kick_ban_picker_modal();
    void render_ban_modal();
    void render_confirm_format_modal();
    void render_text_prompt();

    void handle_char(oyk_u8 ch, oyk_u32 now_ms);
    void handle_key_code(int key);
    void handle_mouse_event(int row1, int col1, int kind);
    void handle_console_key(int key);
    void handle_menu_key(int key);
    void exec_menu_hotkey(int key);
    void handle_settings_key(int key);
    void handle_files_key(int key);
    void handle_yapp_upload_key(int key);
    void handle_yapp_download_key(int key);
    void handle_reboot_key(int key);
    void handle_about_key(int key);
    void handle_local_term_key(int key);
    void handle_modal_key(int key);
    void handle_wizard_key(int key);
    void handle_edit_iface_key(int key);
    void handle_edit_peer_key(int key);
    void handle_terminate_key(int key);
    void handle_bans_key(int key);
    void handle_kick_ban_picker_key(int key);
    void handle_ban_key(int key);

    void open_settings(int tab);
    void commit_settings();
    int settings_tab_item_count(int tab) const;
    void edit_current_settings_field();
    void commit_prompt();
    void open_local_term_target(const char* target);
    int  exec_local_term_cmd(int cmd);
    void refresh_files_lists();

    void open_add_iface_wizard();
    void open_edit_iface_dialog(int idx);
    void open_edit_peer_dialog(int idx);
    void open_terminate_dialog();
    void open_bans_dialog();
    void open_kick_dialog();
    void open_ban_dialog();
    void wizard_apply_driver_defaults();
    int driver_is_serial(int drv_idx) const;
    int driver_is_axip(int drv_idx) const;
    int driver_is_ip_net(int drv_idx) const;
    int wizard_step_field_count() const;
    int edit_iface_field_count() const;
    int wizard_try_advance();
    int edit_iface_try_save();
    int edit_peer_try_save();
    void commit_iface_fields(int slot);
    void commit_peer_fields(int slot);

    void build_menu_entries(const char* out_labels[16], int out_keys[16],
                            int out_is_sep[16], int* out_total, int* out_act_count) const;

    OykPortableNode* node_;
    OykVtTxFn tx_fn_;
    void* tx_ctx_;
    OykVtPlatformOps ops_;

    OykVtTermType term_type_;
    int term_rows_;
    int term_cols_;
    OykVtView view_;
    OykVtPromptKind prompt_kind_;
    int active_menu_;
    int menu_sel_;
    int help_menu_sel_;
    int settings_tab_;
    int settings_sel_[8];
    int settings_iface_field_;
    int rig_prompt_sub_;
    int theme_scroll_;
    int theme_preview_dirty_;
    int about_scroll_;
    OykGuiFileMgr file_mgr_;
    int files_focus_btn_;
    int fm_preview_active_;
    char fm_preview_buf_[512];
    int storage_sel_;
    int reboot_pending_;
    int reboot_poweroff_;
    oyk_u32 reboot_ms_;
    oyk_u32 now_ms_;

    OykConfig draft_;
    char prompt_label_[48];
    char prompt_buf_[96];
    size_t prompt_len_;
    char status_fb_[96];
    char dialog_fb_[96];

    char yapp_dl_file_[64];
    oyk_u32 yapp_dl_bytes_;
    oyk_u32 yapp_dl_total_;

    OykKickBanPicker kb_picker_;
    int bans_btn_;
    char ban_call_tmp_[16];
    char ban_iface_tmp_[16];
    int wiz_edit_idx_;
    int wiz_step_;
    int wiz_drv_;
    int wiz_last_drv_;
    int wiz_focus_;
    int wiz_btn_;
    char wiz_id_[24];
    char wiz_desc_[48];
    char wiz_ep_[40];
    char wiz_port_[12];
    char wiz_mask_[20];
    char wiz_peer_[32];
    oyk_u8 wiz_flags_;
    oyk_u8 wiz_flow_;
    char wiz_err_[64];

    oyk_u32 lterm_sid_;
    int lterm_is_local_;
    int lterm_opening_;
    int lterm_scroll_;
    int lterm_ctrl_a_;
    int lterm_help_open_;
    OykTermEolParser lterm_eol_;
    char lterm_lines_[32][200];
    int lterm_line_count_;
    char lterm_curline_[200];
    int lterm_curline_len_;
    char lterm_input_[160];
    size_t lterm_input_len_;

    int esc_state_;
    char esc_buf_[48];
    size_t esc_len_;
    oyk_u8 x10_buf_[4];
    oyk_u8 x10_len_;
    oyk_u8 mouse_enabled_;
    oyk_u32 esc_ms_;
    oyk_u32 last_ms_;
    int battery_pct_;

    char render_scratch_[384];
    char tmp1_[160];
    char tmp2_[160];
};

#endif /* OYK_VT_CONSOLE_HPP */
