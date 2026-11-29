/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

#ifndef OYK_LYRA_CONSOLE_HPP
#define OYK_LYRA_CONSOLE_HPP

#include "oyk_lyra_config.h"
#include "oyk_vt_console.hpp"
#include "oyk_vt_passthru.hpp"
#include "board_lyra.hpp"
#include "lyra_net_bridge.hpp"

typedef OykVtTxFn LyraConsoleTxFn;

enum LyraTermType {
    LYRA_TERM_VT100 = OYK_VT_TERM_VT100,
    LYRA_TERM_VT220 = OYK_VT_TERM_VT220,
    LYRA_TERM_VT340 = OYK_VT_TERM_VT340,
    LYRA_TERM_XTERM256 = OYK_VT_TERM_XTERM256
};

enum LyraConsoleView {
    LYRA_VIEW_CONSOLE = OYK_VT_VIEW_CONSOLE,
    LYRA_VIEW_MENU = OYK_VT_VIEW_MENU,
    LYRA_VIEW_SETTINGS = OYK_VT_VIEW_SETTINGS,
    LYRA_VIEW_LOCAL_TERM = OYK_VT_VIEW_LOCAL_TERM,
    LYRA_VIEW_FILES = OYK_VT_VIEW_FILES,
    LYRA_VIEW_RIG = OYK_VT_VIEW_RIG,
    LYRA_VIEW_HW = OYK_VT_VIEW_HW,
    LYRA_VIEW_STORAGE = OYK_VT_VIEW_STORAGE,
    LYRA_VIEW_REBOOT = OYK_VT_VIEW_REBOOT,
    LYRA_VIEW_ABOUT = OYK_VT_VIEW_ABOUT,
    LYRA_VIEW_YAPP_UPLOAD = OYK_VT_VIEW_YAPP_UPLOAD,
    LYRA_VIEW_YAPP_DOWNLOAD = OYK_VT_VIEW_YAPP_DOWNLOAD
};

enum LyraPromptKind {
    LYRA_PROMPT_NONE = OYK_VTP_NONE,
    LYRA_PROMPT_SET_TEXT = OYK_VTP_SET_TEXT,
    LYRA_PROMPT_TERM_SID = OYK_VTP_TERM_SID,
    LYRA_PROMPT_BANS = OYK_VTP_BANS,
    LYRA_PROMPT_KICK = OYK_VTP_KICK,
    LYRA_PROMPT_BAN_CALL = OYK_VTP_BAN_CALL,
    LYRA_PROMPT_ADD_WIZARD = OYK_VTP_ADD_WIZARD,
    LYRA_PROMPT_EDIT_IFACE = OYK_VTP_EDIT_IFACE,
    LYRA_PROMPT_EDIT_PEER = OYK_VTP_EDIT_PEER,
    LYRA_PROMPT_CONFIRM_FORMAT = OYK_VTP_CONFIRM_FORMAT,
    LYRA_PROMPT_LTERM_CONNECT = OYK_VTP_LTERM_CONNECT,
    LYRA_PROMPT_FM_UPLOAD = OYK_VTP_FM_UPLOAD,
    LYRA_PROMPT_FM_MKDIR = OYK_VTP_FM_MKDIR,
    LYRA_PROMPT_FM_RENAME = OYK_VTP_FM_RENAME
};

class LyraConsole {
public:
    LyraConsole();

    void init(OykPortableNode* node, LyraNetBridge* bridge,
              LyraConsoleTxFn tx_fn, void* tx_ctx);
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

    LyraTermType term_type() const { return static_cast<LyraTermType>(vt_.term_type()); }
    int term_rows() const { return vt_.term_rows(); }
    int term_cols() const { return vt_.term_cols(); }
    const char* term_type_label() const { return vt_.term_type_label(); }
    LyraConsoleView view_mode() const { return static_cast<LyraConsoleView>(vt_.view_mode()); }
    LyraPromptKind prompt_kind() const { return static_cast<LyraPromptKind>(vt_.prompt_kind()); }
    int settings_tab() const { return vt_.settings_tab(); }
    int settings_sel() const { return vt_.settings_sel(); }
    int files_tab() const { return vt_.files_tab(); }
    int has_active_terminal() const { return vt_.has_active_terminal(); }
    int reboot_pending() const { return vt_.reboot_pending(); }
    const char* status_line() const { return vt_.status_line(); }
    void set_battery_percent(int pct) { vt_.set_battery_percent(pct); }
    int battery_percent() const { return vt_.battery_percent(); }
    int passthru_active() const { return passthru_.active(); }
    const OykVtPassThru& passthru() const { return passthru_; }
    OykVtPassThru& passthru() { return passthru_; }

    LyraNetBridge* bridge() const { return bridge_; }
    OykPortableNode* node() const { return node_; }

private:
    OykVtConsole vt_;
    OykVtPlatformOps ops_;
    OykVtPassThru passthru_;
    OykPortableNode* node_;
    LyraNetBridge* bridge_;
    LyraConsoleTxFn tx_fn_;
    void* tx_ctx_;
    int passthru_uart_port_;
    void (*resume_cb_)(void*);
    void* resume_ctx_;
    int standalone_deferred_;
};

#endif /* OYK_LYRA_CONSOLE_HPP */
