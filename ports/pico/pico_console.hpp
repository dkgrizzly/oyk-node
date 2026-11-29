/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

#ifndef OYK_PICO_CONSOLE_HPP
#define OYK_PICO_CONSOLE_HPP

#include "oyk_pico_config.h"
#include "oyk_vt_console.hpp"
#include "oyk_vt_passthru.hpp"
#include "board_pico.hpp"
#include "pico_net_bridge.hpp"

typedef OykVtTxFn PicoConsoleTxFn;

enum PicoTermType {
    PICO_TERM_VT100 = OYK_VT_TERM_VT100,
    PICO_TERM_VT220 = OYK_VT_TERM_VT220,
    PICO_TERM_VT340 = OYK_VT_TERM_VT340,
    PICO_TERM_XTERM256 = OYK_VT_TERM_XTERM256
};

enum PicoConsoleView {
    PICO_VIEW_CONSOLE = OYK_VT_VIEW_CONSOLE,
    PICO_VIEW_MENU = OYK_VT_VIEW_MENU,
    PICO_VIEW_SETTINGS = OYK_VT_VIEW_SETTINGS,
    PICO_VIEW_LOCAL_TERM = OYK_VT_VIEW_LOCAL_TERM,
    PICO_VIEW_FILES = OYK_VT_VIEW_FILES,
    PICO_VIEW_RIG = OYK_VT_VIEW_RIG,
    PICO_VIEW_PSRAM = OYK_VT_VIEW_HW,
    PICO_VIEW_STORAGE = OYK_VT_VIEW_STORAGE,
    PICO_VIEW_BOOTLOADER = OYK_VT_VIEW_REBOOT,
    PICO_VIEW_ABOUT = OYK_VT_VIEW_ABOUT,
    PICO_VIEW_YAPP_UPLOAD = OYK_VT_VIEW_YAPP_UPLOAD,
    PICO_VIEW_YAPP_DOWNLOAD = OYK_VT_VIEW_YAPP_DOWNLOAD
};

enum PicoPromptKind {
    PICO_PROMPT_NONE = OYK_VTP_NONE,
    PICO_PROMPT_SET_TEXT = OYK_VTP_SET_TEXT,
    PICO_PROMPT_TERM_SID = OYK_VTP_TERM_SID,
    PICO_PROMPT_BANS = OYK_VTP_BANS,
    PICO_PROMPT_KICK = OYK_VTP_KICK,
    PICO_PROMPT_BAN_CALL = OYK_VTP_BAN_CALL,
    PICO_PROMPT_ADD_WIZARD = OYK_VTP_ADD_WIZARD,
    PICO_PROMPT_EDIT_IFACE = OYK_VTP_EDIT_IFACE,
    PICO_PROMPT_EDIT_PEER = OYK_VTP_EDIT_PEER,
    PICO_PROMPT_CONFIRM_FORMAT = OYK_VTP_CONFIRM_FORMAT,
    PICO_PROMPT_LTERM_CONNECT = OYK_VTP_LTERM_CONNECT,
    PICO_PROMPT_FM_UPLOAD = OYK_VTP_FM_UPLOAD,
    PICO_PROMPT_FM_MKDIR = OYK_VTP_FM_MKDIR,
    PICO_PROMPT_FM_RENAME = OYK_VTP_FM_RENAME
};

class PicoConsole {
public:
    PicoConsole();

    void init(OykPortableNode* node, PicoNetBridge* bridge,
              PicoConsoleTxFn tx_fn, void* tx_ctx);
    void set_standalone_resume_cb(void (*cb)(void*), void* ctx, int deferred);
    void on_usb_connect() {
        vt_.on_usb_connect();
        maybe_autostart_passthru();
    }
    void maybe_autostart_passthru();
    void enter_passthru();
    size_t pt_write_display(const char* data, size_t len);
    int    pt_open_serial(const char* port, oyk_u32 baud, oyk_u8 flow);
    void   pt_close_serial();
    size_t pt_write_serial(const oyk_u8* data, size_t len);
    size_t pt_read_serial(oyk_u8* out, size_t cap);
    int    pt_save_config(const OykPassThruConfig* pt);
    void   pt_exit_to_node();
    void feed_input(const oyk_u8* data, size_t len);
    void tick(oyk_u32 now_ms);
    void render();

    void on_local_term_event(oyk_u32 sid, int event_type,
                             const oyk_u8* data, size_t len, const char* reason) {
        vt_.on_local_term_event(sid, event_type, data, len, reason);
    }

    void open_yapp_upload() { vt_.open_yapp_upload(); }
    void open_yapp_download(const char* filename, oyk_u32 transferred, oyk_u32 total) {
        vt_.open_yapp_download(filename, transferred, total);
    }

    PicoTermType term_type() const { return static_cast<PicoTermType>(vt_.term_type()); }
    int term_rows() const { return vt_.term_rows(); }
    int term_cols() const { return vt_.term_cols(); }
    const char* term_type_label() const { return vt_.term_type_label(); }
    PicoConsoleView view_mode() const { return static_cast<PicoConsoleView>(vt_.view_mode()); }
    PicoPromptKind prompt_kind() const { return static_cast<PicoPromptKind>(vt_.prompt_kind()); }
    int settings_tab() const { return vt_.settings_tab(); }
    int settings_sel() const { return vt_.settings_sel(); }
    int files_tab() const { return vt_.files_tab(); }
    int has_active_terminal() const { return vt_.has_active_terminal(); }
    int bootloader_pending() const { return vt_.reboot_pending(); }
    const char* status_line() const { return vt_.status_line(); }
    void set_battery_percent(int pct) { vt_.set_battery_percent(pct); }
    int battery_percent() const { return vt_.battery_percent(); }
    void set_input_mode_label(const char* lbl);
    void set_banner_notice(const char* msg);
    const char* input_mode_label() const { return input_mode_lbl_; }
    const char* banner_notice() const { return banner_notice_; }
    int passthru_active() const { return passthru_.active(); }
    const OykVtPassThru& passthru() const { return passthru_; }
    OykVtPassThru& passthru() { return passthru_; }

    PicoNetBridge* bridge() const { return bridge_; }
    OykPortableNode* node() const { return node_; }

private:
    OykVtConsole vt_;
    OykVtPlatformOps ops_;
    OykVtPassThru passthru_;
    OykPortableNode* node_;
    PicoNetBridge* bridge_;
    PicoConsoleTxFn tx_fn_;
    void* tx_ctx_;
    int passthru_uart_port_;
    void (*resume_cb_)(void*);
    void* resume_ctx_;
    int standalone_deferred_;
    char input_mode_lbl_[16];
    char banner_notice_[48];
};

#endif /* OYK_PICO_CONSOLE_HPP */
