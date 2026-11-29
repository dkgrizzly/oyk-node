/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

#include "pico_console.hpp"
#include "pico_fs.hpp"
#include "pico_psram.hpp"
#include "pico_radio.hpp"

#include <stdio.h>
#include <string.h>

static void pico_ops_banner_suffix(void* ctx, int picocalc_hw, int battery_pct,
                                   char* out, size_t out_sz) {
    PicoConsole* self = static_cast<PicoConsole*>(ctx);
    const PicoPsramInfo* pi = pico_psram_info();
    const PicoBoardProfile* prof = pico_current_board_profile();
    char psram_s[8], rad_s[8];
    if (pi->size_bytes >= (8UL * 1024UL * 1024UL)) strcpy(psram_s, "8M");
    else if (pi->size_bytes > 0) strcpy(psram_s, "OK");
    else strcpy(psram_s, "NO");
    if (self && self->bridge()) self->bridge()->format_short_radio_status(rad_s, sizeof(rad_s));
    else strcpy(rad_s, "NONE");

    char tmp[96];
    if (prof && prof->has_picoterm_hw) {
        const char* in_lbl = (self && self->input_mode_label()[0]) ? self->input_mode_label() : "AUTO";
        const char* b_note = (self && self->banner_notice()[0]) ? self->banner_notice() : "";
        const char* sep = (b_note[0] && b_note[0] != ' ') ? " " : "";
        sprintf(tmp, "pT(%s) RF:%s IN:%s%s%s",
                (prof->mcu == PICO_MCU_RP2040) ? "2040" : "2350",
                rad_s, in_lbl, sep, b_note);
    } else if (picocalc_hw) {
        if (battery_pct >= 0) {
            sprintf(tmp, "PC(%s) PS:%s RF:%s BAT:%d%%",
                    (prof->mcu == PICO_MCU_RP2040) ? "2040" : "2350",
                    psram_s, rad_s, battery_pct);
        } else {
            sprintf(tmp, "PC(%s) PS:%s RF:%s",
                    (prof->mcu == PICO_MCU_RP2040) ? "2040" : "2350",
                    psram_s, rad_s);
        }
    } else {
        sprintf(tmp, "%s PSRAM:%s RF:%s", prof->board_id, psram_s, rad_s);
    }
    strncpy(out, tmp, out_sz - 1U);
    out[out_sz - 1U] = '\0';
}

static void pico_ops_config_applied(void* ctx) {
    PicoConsole* self = static_cast<PicoConsole*>(ctx);
    if (self && self->bridge()) self->bridge()->reconfig();
}

static void pico_ops_render_hw(void* /*ctx*/, OykVtConsole* con) {
    const PicoPsramInfo* pi = pico_psram_info();
    const PicoBoardProfile* prof = pico_current_board_profile();
    const PicoRadioState* rs = pico_radio_state();
    char buf[128];
    OykTuiRect mr;
    oyk_tui_center_modal(con->term_rows(), con->term_cols(), 17, 70, &mr);
    const int top = mr.top + 1, left = mr.left + 1;
    con->draw_box(top, left, mr.h, mr.w, "PSRAM & Hardware Diagnostics", 1, con->modal_close_btn());
    con->draw_shadow(top, left, mr.h, mr.w);
    sprintf(buf, "\033[%d;%dHBoard Profile : %s (%s)", top + 2, left + 2, prof->board_id, prof->board_label);
    con->write_str(buf);
    sprintf(buf, "\033[%d;%dHFlash / SRAM  : %lu MB Flash | %lu KB SRAM",
            top + 3, left + 2,
            static_cast<unsigned long>(prof->flash_bytes / (1024UL * 1024UL)),
            static_cast<unsigned long>(prof->sram_bytes / 1024UL));
    con->write_str(buf);
    sprintf(buf, "\033[%d;%dHPSRAM Status  : %s", top + 4, left + 2, pi->chip_label);
    con->write_str(buf);
    sprintf(buf, "\033[%d;%dHPSRAM Pool    : %lu / %lu bytes (SRAM fallback: %lu bytes)",
            top + 5, left + 2,
            static_cast<unsigned long>(pi->pool_used_bytes),
            static_cast<unsigned long>(pi->pool_total_bytes),
            static_cast<unsigned long>(pi->sram_fallback_used_bytes));
    con->write_str(buf);
    sprintf(buf, "\033[%d;%dHWireless Radio: %s (Wi-Fi: %s, BT: %s)",
            top + 7, left + 2,
            rs->module_present ? "PRESENT" : "ABSENT (non-fatal)",
            rs->wifi_enabled ? "ON" : "OFF",
            rs->bt_enabled ? "ON" : "OFF");
    con->write_str(buf);
    sprintf(buf, "\033[%d;%dHHardware UARTs: ser0 (UART0 TX=0/RX=1) | ser1 (UART1 TX=4/RX=5)", top + 8, left + 2);
    con->write_str(buf);
    con->draw_hdiv(top + 14, left, mr.w);
    sprintf(buf, "\033[%d;%dH%s %-66.66s \033[0m", top + 15, left + 1, con->sgr_menubar(), "Esc:Return");
    con->write_str(buf);
}

static void pico_ops_render_storage(void* /*ctx*/, OykVtConsole* con) {
    const PicoFsStatus* fs = pico_fs_status();
    char buf[128];
    OykTuiRect mr;
    oyk_tui_center_modal(con->term_rows(), con->term_cols(), 18, 70, &mr);
    const int top = mr.top + 1, left = mr.left + 1;
    con->draw_box(top, left, mr.h, mr.w, "Storage Manager (SD / QSPI Flash)", 1, con->modal_close_btn());
    con->draw_shadow(top, left, mr.h, mr.w);
    sprintf(buf, "\033[%d;%dHActive Medium : %s", top + 2, left + 2, fs->medium_label);
    con->write_str(buf);
    sprintf(buf, "\033[%d;%dHSD Card       : %s  | Flash KV: %s",
            top + 3, left + 2,
            fs->sd_present ? "DETECTED" : "ABSENT",
            fs->flash_ready ? "READY" : "N/A");
    con->write_str(buf);
    sprintf(buf, "\033[%d;%dHCapacity      : %lu KB Total (%lu KB Used)",
            top + 4, left + 2,
            static_cast<unsigned long>(fs->total_kb),
            static_cast<unsigned long>(fs->used_kb));
    con->write_str(buf);
    sprintf(buf, "\033[%d;%dH[ F ] Format Active Storage (Confirmation Modal Required)", top + 7, left + 2);
    con->write_str(buf);
    const char* fb = con->dialog_fb()[0] ? con->dialog_fb() : con->status_line();
    if (fb[0]) {
        sprintf(buf, "\033[%d;%dH%s%-60.60s\033[0m", top + 10, left + 2, con->sgr_warn(), fb);
        con->write_str(buf);
    }
    con->draw_hdiv(top + 15, left, mr.w);
    sprintf(buf, "\033[%d;%dH%s %-66.66s \033[0m",
            top + 16, left + 1, con->sgr_menubar(), "F:Format Active Storage   Esc:Back to Console");
    con->write_str(buf);
}

static void pico_ops_storage_key(void* /*ctx*/, OykVtConsole* con, int key) {
    if (key == OYK_VTK_ESC) { con->close_modal_view(); con->render(); }
    else if (key == 'f' || key == 'F') {
        con->begin_prompt(OYK_VTP_CONFIRM_FORMAT, "Confirm Format", "");
    }
}

static int pico_ops_do_format(void* /*ctx*/, const char* confirm_text, char* fb_out, size_t fb_sz) {
    if (pico_fs_format_storage(confirm_text)) {
        strncpy(fb_out, "Storage formatted.", fb_sz - 1U);
        fb_out[fb_sz - 1U] = '\0';
        return 1;
    }
    strncpy(fb_out, "Format cancelled.", fb_sz - 1U);
    fb_out[fb_sz - 1U] = '\0';
    return 0;
}

static void pico_ops_reboot_commit(void* /*ctx*/, int /*poweroff_req*/) {
    pico_board_enter_bootloader();
}

static void pico_ops_enter_passthru(void* ctx) {
    PicoConsole* self = static_cast<PicoConsole*>(ctx);
    if (self) self->enter_passthru();
}

static size_t pico_pt_tx_display(const char* data, size_t len, void* ctx) {
    PicoConsole* self = static_cast<PicoConsole*>(ctx);
    return self ? self->pt_write_display(data, len) : 0U;
}

static int pico_pt_open_serial(const char* port, oyk_u32 baud, oyk_u8 flow, void* ctx) {
    PicoConsole* self = static_cast<PicoConsole*>(ctx);
    return self ? self->pt_open_serial(port, baud, flow) : 0;
}

static void pico_pt_close_serial(void* ctx) {
    PicoConsole* self = static_cast<PicoConsole*>(ctx);
    if (self) self->pt_close_serial();
}

static size_t pico_pt_write_serial(const oyk_u8* data, size_t len, void* ctx) {
    PicoConsole* self = static_cast<PicoConsole*>(ctx);
    return self ? self->pt_write_serial(data, len) : 0U;
}

static size_t pico_pt_read_serial(oyk_u8* out, size_t cap, void* ctx) {
    PicoConsole* self = static_cast<PicoConsole*>(ctx);
    return self ? self->pt_read_serial(out, cap) : 0U;
}

static int pico_pt_save_config(const OykPassThruConfig* pt, void* ctx) {
    PicoConsole* self = static_cast<PicoConsole*>(ctx);
    return self ? self->pt_save_config(pt) : 0;
}

static void pico_pt_exit_to_node(void* ctx) {
    PicoConsole* self = static_cast<PicoConsole*>(ctx);
    if (self) self->pt_exit_to_node();
}

PicoConsole::PicoConsole()
    : node_(NULL),
      bridge_(NULL),
      tx_fn_(NULL),
      tx_ctx_(NULL),
      passthru_uart_port_(-1),
      resume_cb_(NULL),
      resume_ctx_(NULL),
      standalone_deferred_(0) {
    memset(&ops_, 0, sizeof(ops_));
    strcpy(input_mode_lbl_, "AUTO");
    banner_notice_[0] = '\0';
}

void PicoConsole::set_input_mode_label(const char* lbl) {
    if (!lbl || !lbl[0]) {
        strcpy(input_mode_lbl_, "AUTO");
        return;
    }
    strncpy(input_mode_lbl_, lbl, sizeof(input_mode_lbl_) - 1U);
    input_mode_lbl_[sizeof(input_mode_lbl_) - 1U] = '\0';
}

void PicoConsole::set_banner_notice(const char* msg) {
    if (!msg) {
        banner_notice_[0] = '\0';
        return;
    }
    strncpy(banner_notice_, msg, sizeof(banner_notice_) - 1U);
    banner_notice_[sizeof(banner_notice_) - 1U] = '\0';
}

void PicoConsole::set_standalone_resume_cb(void (*cb)(void*), void* ctx, int deferred) {
    resume_cb_ = cb;
    resume_ctx_ = ctx;
    standalone_deferred_ = deferred ? 1 : 0;
}

size_t PicoConsole::pt_write_display(const char* data, size_t len) {
    if (!tx_fn_ || !data || len == 0) return 0U;
    return tx_fn_(data, len, tx_ctx_);
}

int PicoConsole::pt_open_serial(const char* port, oyk_u32 baud, oyk_u8 flow) {
    int u_idx = (port && (strcmp(port, "ser1") == 0 || strcmp(port, "uart1") == 0)) ? 1 : 0;
    if (!pico_uart_info(u_idx)) {
        passthru_uart_port_ = -1;
        return 0;
    }
    PicoUartConfig ucfg;
    ucfg.baudrate = baud ? baud : 9600UL;
    ucfg.flow_control = (flow <= 2U) ? flow : static_cast<oyk_u8>(OYK_FLOW_HARDWARE);
    ucfg.role = PICO_ROLE_PASSTHRU;
    if (!pico_uart_init(u_idx, &ucfg)) {
        passthru_uart_port_ = -1;
        return 0;
    }
    passthru_uart_port_ = u_idx;
    return 1;
}

void PicoConsole::pt_close_serial() {
    passthru_uart_port_ = -1;
}

size_t PicoConsole::pt_write_serial(const oyk_u8* data, size_t len) {
    if (passthru_uart_port_ < 0 || !data || len == 0) return 0U;
    return pico_uart_write(passthru_uart_port_, data, len);
}

size_t PicoConsole::pt_read_serial(oyk_u8* out, size_t cap) {
    if (passthru_uart_port_ < 0 || !out || cap == 0) return 0U;
    return pico_uart_read(passthru_uart_port_, out, cap);
}

int PicoConsole::pt_save_config(const OykPassThruConfig* pt) {
    if (!node_ || !pt) return 0;
    OykConfig copy = node_->config();
    copy.passthru = *pt;
    copy.passthru.present = 1;
    OykConfigApplyResult res;
    return node_->apply_config(&copy, 1, &res);
}

void PicoConsole::pt_exit_to_node() {
    passthru_uart_port_ = -1;
    if (standalone_deferred_ && resume_cb_) {
        standalone_deferred_ = 0;
        resume_cb_(resume_ctx_);
    } else if (bridge_) {
        bridge_->reconfig();
    }
    vt_.render();
}

void PicoConsole::enter_passthru() {
    if (!ops_.has_passthru) return;
    const PicoBoardProfile* prof = pico_current_board_profile();
    OykPassThruConfig ptcfg;
    if (node_) ptcfg = node_->config().passthru;
    else memset(&ptcfg, 0, sizeof(ptcfg));
    OykVtPassThruHooks h;
    memset(&h, 0, sizeof(h));
    h.tx_display = pico_pt_tx_display;
    h.open_serial = pico_pt_open_serial;
    h.close_serial = pico_pt_close_serial;
    h.write_serial = pico_pt_write_serial;
    h.read_serial = pico_pt_read_serial;
    h.save_config = pico_pt_save_config;
    h.on_exit_to_node = pico_pt_exit_to_node;
    h.has_ser1 = (prof && prof->uart_count > 1U) ? 1 : 0;
    h.default_monochrome = (prof && prof->has_picoterm_hw) ? 1 : 0;
    passthru_.init(&ptcfg, &h, this);
    passthru_.enter(vt_.term_rows(), vt_.term_cols());
}

void PicoConsole::maybe_autostart_passthru() {
    if (ops_.has_passthru && node_ && node_->config().passthru.autostart && !passthru_.active()) {
        enter_passthru();
    }
}

void PicoConsole::feed_input(const oyk_u8* data, size_t len) {
    if (passthru_.active()) passthru_.feed_input(data, len);
    else vt_.feed_input(data, len);
}

void PicoConsole::tick(oyk_u32 now_ms) {
    if (passthru_.active()) passthru_.poll();
    else vt_.tick(now_ms);
}

void PicoConsole::render() {
    if (!passthru_.active()) vt_.render();
}

void PicoConsole::init(OykPortableNode* node, PicoNetBridge* bridge,
                       PicoConsoleTxFn tx_fn, void* tx_ctx) {
    node_ = node;
    bridge_ = bridge;
    tx_fn_ = tx_fn;
    tx_ctx_ = tx_ctx;
    passthru_uart_port_ = -1;
    const PicoBoardProfile* prof = pico_current_board_profile();
    int pcalc = (prof && prof->has_picocalc_hw) ? 1 : 0;
    int pterm = (prof && prof->has_picoterm_hw) ? 1 : 0;

    memset(&ops_, 0, sizeof(ops_));
    ops_.plat_ctx = this;
#if defined(OYK_ENABLE_PRINTER) && !OYK_ENABLE_PRINTER
    ops_.enable_printer = 0;
#else
    ops_.enable_printer = (pcalc || pterm) ? 0 : 1;
#endif
    ops_.has_picocalc_hw = pcalc;
    ops_.has_flash_logging = 1;
    ops_.has_hw_view = 1;
    ops_.has_lora_view = 0;
    ops_.has_storage_view = 1;
    ops_.has_reboot_view = 1;
    ops_.has_passthru = (pcalc || pterm) ? 1 : 0;
    ops_.banner_prefix = OYK_PRODUCT_NAME;
    ops_.lterm_init_banner = "*** " OYK_PRODUCT_NAME " Local Terminal (Ctrl+A Z:Help  Ctrl+A B:BBS  Ctrl+A T:Chat)";
    ops_.about_std_line = OYK_ABOUT_STD_CPP98;
    ops_.about_radio_line = OYK_ABOUT_RADIO_STD;
    ops_.about_gw_line = OYK_ABOUT_GW_ALL;
    ops_.about_notice_line = pterm ? OYK_NOTICE_PICOTERM
                                   : (pcalc ? (OYK_NOTICE_PICO " " OYK_NOTICE_VT100) : OYK_NOTICE_PICO);

    ops_.driver_count = pterm ? 7 : 5;
    ops_.driver_names[0] = "axudp";
    ops_.driver_names[1] = "axip";
    ops_.driver_names[2] = "ppp";
    ops_.driver_names[3] = "kiss-serial";
    ops_.driver_names[4] = "kiss-bt";
    ops_.driver_descs[0] = "AX.25 over UDP/IPv4 via Wi-Fi / CYW43 / RM2";
    ops_.driver_descs[1] = "AX.25 over raw IP proto 93 via Wi-Fi / CYW43 / RM2";
    ops_.driver_descs[2] = "Point-to-Point Protocol over UART serial (ser0/ser1)";
    ops_.driver_descs[3] = "KISS TNC over UART serial (ser0/ser1)";
    ops_.driver_descs[4] = "KISS TNC over Bluetooth SPP / CYW43 / RM2";
    ops_.driver_def_ep[0] = "0.0.0.0";
    ops_.driver_def_ep[1] = "0.0.0.0";
    ops_.driver_def_ep[2] = "ser0";
    ops_.driver_def_ep[3] = "ser0";
    ops_.driver_def_ep[4] = "bt0";
    ops_.driver_def_port[0] = "10093";
    ops_.driver_def_port[1] = "";
    ops_.driver_def_port[2] = "115200";
    ops_.driver_def_port[3] = "9600";
    ops_.driver_def_port[4] = "9600";
    if (pterm) {
        ops_.driver_names[5] = "usb-cdc-serial";
        ops_.driver_names[6] = "usb-cdc-net";
        ops_.driver_descs[5] = "USB CDC-ACM serial (PPP or KISS) on MicroUSB host";
        ops_.driver_descs[6] = "USB CDC-NCM / ECM Ethernet AXUDP on MicroUSB host";
        ops_.driver_def_ep[5] = "usb0";
        ops_.driver_def_ep[6] = "0.0.0.0";
        ops_.driver_def_port[5] = "115200";
        ops_.driver_def_port[6] = "10093";
    }

    ops_.menu_hw_label = " [P] PSRAM Diagnostics...         ";
    ops_.menu_storage_label = " [G] Storage Manager...           ";
    ops_.menu_reboot_label = " [U] Enter BOOTSEL (UF2)...       ";
    ops_.menu_passthru_label = " [V] VT100 Pass-Thru...           ";

    ops_.reboot_modal_title = "BOOTSEL / Firmware Upgrade";
    ops_.reboot_btn_label = "BOOTSEL";
    ops_.reboot_warn_line = "USB Mass Storage (RPI-RP2 / RP2350) will mount for UF2 flash.";
    ops_.reboot_idle_line = "Press Y or Enter to enter BOOTSEL firmware upgrade mode.";
    ops_.reboot_pending_msg = "Entering RP2040/RP2350 BOOTSEL (UF2)...";
    ops_.reboot_drain_ms = 300UL;

    ops_.format_banner_suffix = pico_ops_banner_suffix;
    ops_.on_config_applied = pico_ops_config_applied;
    ops_.render_hw_view = pico_ops_render_hw;
    ops_.render_storage_view = pico_ops_render_storage;
    ops_.handle_storage_key = pico_ops_storage_key;
    ops_.do_format_storage = pico_ops_do_format;
    ops_.on_reboot_commit = pico_ops_reboot_commit;
    ops_.on_enter_passthru = pico_ops_enter_passthru;

    vt_.set_ops(&ops_);
    vt_.init(node, tx_fn, tx_ctx);
}
