/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

#ifndef OYK_ESP32C6_CONSOLE_HPP
#define OYK_ESP32C6_CONSOLE_HPP

#include "oyk_esp32c6_config.h"
#include "oyk_vt_console.hpp"
#include "board_esp32c6.hpp"
#include "esp32c6_lora.hpp"
#include "esp32c6_oled.hpp"
#include "esp32c6_fs.hpp"
#include "esp32c6_net_bridge.hpp"

typedef OykVtTxFn Esp32C6ConsoleTxFn;

enum Esp32C6TermType {
    C6L_TERM_VT100 = OYK_VT_TERM_VT100,
    C6L_TERM_VT220 = OYK_VT_TERM_VT220,
    C6L_TERM_VT340 = OYK_VT_TERM_VT340,
    C6L_TERM_XTERM256 = OYK_VT_TERM_XTERM256
};

enum Esp32C6ConsoleView {
    C6L_VIEW_CONSOLE = OYK_VT_VIEW_CONSOLE,
    C6L_VIEW_MENU = OYK_VT_VIEW_MENU,
    C6L_VIEW_SETTINGS = OYK_VT_VIEW_SETTINGS,
    C6L_VIEW_LOCAL_TERM = OYK_VT_VIEW_LOCAL_TERM,
    C6L_VIEW_FILES = OYK_VT_VIEW_FILES,
    C6L_VIEW_RIG = OYK_VT_VIEW_RIG,
    C6L_VIEW_LORA = OYK_VT_VIEW_LORA,
    C6L_VIEW_STORAGE = OYK_VT_VIEW_STORAGE,
    C6L_VIEW_HW = OYK_VT_VIEW_HW,
    C6L_VIEW_BOOTLOADER = OYK_VT_VIEW_REBOOT,
    C6L_VIEW_ABOUT = OYK_VT_VIEW_ABOUT,
    C6L_VIEW_YAPP_UPLOAD = OYK_VT_VIEW_YAPP_UPLOAD,
    C6L_VIEW_YAPP_DOWNLOAD = OYK_VT_VIEW_YAPP_DOWNLOAD
};

enum Esp32C6PromptKind {
    C6L_PROMPT_NONE = OYK_VTP_NONE,
    C6L_PROMPT_TERM_SID = OYK_VTP_TERM_SID,
    C6L_PROMPT_BANS = OYK_VTP_BANS,
    C6L_PROMPT_KICK = OYK_VTP_KICK,
    C6L_PROMPT_BAN_CALL = OYK_VTP_BAN_CALL,
    C6L_PROMPT_ADD_WIZARD = OYK_VTP_ADD_WIZARD,
    C6L_PROMPT_EDIT_IFACE = OYK_VTP_EDIT_IFACE,
    C6L_PROMPT_EDIT_PEER = OYK_VTP_EDIT_PEER,
    C6L_PROMPT_CONFIRM_FORMAT = OYK_VTP_CONFIRM_FORMAT,
    C6L_PROMPT_SET_TEXT = OYK_VTP_SET_TEXT,
    C6L_PROMPT_LTERM_CONNECT = OYK_VTP_LTERM_CONNECT,
    C6L_PROMPT_FM_UPLOAD = OYK_VTP_FM_UPLOAD,
    C6L_PROMPT_FM_MKDIR = OYK_VTP_FM_MKDIR,
    C6L_PROMPT_FM_RENAME = OYK_VTP_FM_RENAME
};

class Esp32C6Console {
public:
    Esp32C6Console();

    void init(OykPortableNode* node, Esp32C6NetBridge* bridge, Esp32C6ConsoleTxFn tx_fn, void* tx_ctx);
    void on_usb_connect() { vt_.on_usb_connect(); }
    void feed_input(const oyk_u8* data, size_t len) { vt_.feed_input(data, len); }
    void tick(oyk_u32 now_ms) { vt_.tick(now_ms); }
    void render() { vt_.render(); }
    void render_oled(Esp32C6OledSnapshot* out);

    void on_local_term_event(oyk_u32 sid, int event_type,
                             const oyk_u8* data, size_t len, const char* reason) {
        vt_.on_local_term_event(sid, event_type, data, len, reason);
    }

    void open_yapp_upload() { vt_.open_yapp_upload(); }
    void open_yapp_download(const char* filename, oyk_u32 transferred, oyk_u32 total) {
        vt_.open_yapp_download(filename, transferred, total);
    }

    Esp32C6TermType term_type() const { return static_cast<Esp32C6TermType>(vt_.term_type()); }
    Esp32C6ConsoleView view_mode() const { return static_cast<Esp32C6ConsoleView>(vt_.view_mode()); }
    Esp32C6PromptKind prompt_kind() const { return static_cast<Esp32C6PromptKind>(vt_.prompt_kind()); }
    int settings_tab() const { return vt_.settings_tab(); }
    int settings_sel() const { return vt_.settings_sel(); }
    int term_rows() const { return vt_.term_rows(); }
    int term_cols() const { return vt_.term_cols(); }
    int mouse_enabled() const { return vt_.mouse_enabled(); }
    int bootloader_pending() const { return vt_.reboot_pending(); }
    oyk_u32 local_term_sid() const { return vt_.local_term_sid(); }

    Esp32C6NetBridge* bridge() const { return bridge_; }

private:
    OykVtConsole vt_;
    OykVtPlatformOps ops_;
    Esp32C6NetBridge* bridge_;
};

#endif /* OYK_ESP32C6_CONSOLE_HPP */
