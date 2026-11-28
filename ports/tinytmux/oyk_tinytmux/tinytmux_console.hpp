/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

#ifndef OYK_TINYTMUX_CONSOLE_HPP
#define OYK_TINYTMUX_CONSOLE_HPP

#include "oyk_tinytmux_config.h"
#include "oyk_vt_console.hpp"
#include "tinytmux_psram.hpp"
#include "lwip_net_bridge.hpp"

typedef OykVtTxFn TinyTmuxConsoleTxFn;

enum TinyTmuxViewMode {
    TMUX_VIEW_CONSOLE = OYK_VT_VIEW_CONSOLE,
    TMUX_VIEW_MENU = OYK_VT_VIEW_MENU,
    TMUX_VIEW_SETTINGS = OYK_VT_VIEW_SETTINGS,
    TMUX_VIEW_LOCAL_TERM = OYK_VT_VIEW_LOCAL_TERM,
    TMUX_VIEW_FILES = OYK_VT_VIEW_FILES,
    TMUX_VIEW_RIG = OYK_VT_VIEW_RIG,
    TMUX_VIEW_PSRAM = OYK_VT_VIEW_HW,
    TMUX_VIEW_BOOTLOADER = OYK_VT_VIEW_REBOOT,
    TMUX_VIEW_STORAGE = OYK_VT_VIEW_STORAGE,
    TMUX_VIEW_ABOUT = OYK_VT_VIEW_ABOUT,
    TMUX_VIEW_YAPP_UPLOAD = OYK_VT_VIEW_YAPP_UPLOAD,
    TMUX_VIEW_YAPP_DOWNLOAD = OYK_VT_VIEW_YAPP_DOWNLOAD
};

enum TinyTmuxTermType {
    TMUX_TERM_VT100 = OYK_VT_TERM_VT100,
    TMUX_TERM_VT220 = OYK_VT_TERM_VT220,
    TMUX_TERM_VT340 = OYK_VT_TERM_VT340,
    TMUX_TERM_XTERM256 = OYK_VT_TERM_XTERM256
};

class TinyTmuxConsole {
public:
    TinyTmuxConsole();

    void init(OykPortableNode* node, TinyTmuxConsoleTxFn tx_fn, void* tx_ctx);
    void set_net_bridge(TinyTmuxNetBridge* bridge) { bridge_ = bridge; }
    void set_now_ms(oyk_u32 now_ms) {
        now_ms_ = now_ms;
        vt_.set_now_ms(now_ms);
    }
    void tick(oyk_u32 now_ms) {
        now_ms_ = now_ms;
        vt_.tick(now_ms);
    }

    void on_usb_connect() { vt_.on_usb_connect(); }
    void render() { vt_.render(); }
    void feed_input(const oyk_u8* data, size_t len) { vt_.feed_input(data, len); }
    void on_local_term_event(oyk_u32 sid, int event_type,
                             const oyk_u8* data, size_t len, const char* reason) {
        vt_.on_local_term_event(sid, event_type, data, len, reason);
    }

    void open_yapp_upload() { vt_.open_yapp_upload(); }
    void open_yapp_download(const char* filename, oyk_u32 transferred, oyk_u32 total) {
        vt_.open_yapp_download(filename, transferred, total);
    }

    TinyTmuxTermType term_type() const { return static_cast<TinyTmuxTermType>(vt_.term_type()); }
    const char* term_type_label() const { return vt_.term_type_label(); }
    int term_rows() const { return vt_.term_rows(); }
    int term_cols() const { return vt_.term_cols(); }
    TinyTmuxViewMode view_mode() const { return static_cast<TinyTmuxViewMode>(vt_.view_mode()); }
    int prompt_kind() const { return static_cast<int>(vt_.prompt_kind()); }
    int settings_tab() const { return vt_.settings_tab(); }
    int current_settings_sel() const { return vt_.settings_sel(); }
    int storage_sel() const { return vt_.storage_sel(); }
    int files_tab() const { return vt_.files_tab(); }
    int has_active_terminal() const { return vt_.has_active_terminal(); }
    const char* status_line() const { return vt_.status_line(); }

    TinyTmuxNetBridge* bridge() const { return bridge_; }
    oyk_u32 now_ms() const { return now_ms_; }
    oyk_u32 last_marchc_redraw_ms_;

private:
    OykVtConsole vt_;
    OykVtPlatformOps ops_;
    TinyTmuxNetBridge* bridge_;
    oyk_u32 now_ms_;
};

#endif /* OYK_TINYTMUX_CONSOLE_HPP */
