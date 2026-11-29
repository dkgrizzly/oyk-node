/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

#include "lyra_console.hpp"
#include "lyra_fs.hpp"
#include "lyra_radio.hpp"

#include <stdio.h>
#include <string.h>

static void lyra_ops_banner_suffix(void* ctx, int picocalc_hw, int battery_pct,
                                   char* out, size_t out_sz) {
    LyraConsole* self = static_cast<LyraConsole*>(ctx);
    const LyraBoardProfile* prof = lyra_board_current_profile();
    char net_s[8], tmp[64];
    if (self && self->bridge()) self->bridge()->format_short_net_status(net_s, sizeof(net_s));
    else strcpy(net_s, "NONE");

    if (picocalc_hw) {
        if (battery_pct >= 0) {
            sprintf(tmp, "PC(LYRA) RM:%uM NT:%s BAT:%d%%",
                    static_cast<unsigned int>(prof->ram_mb), net_s, battery_pct);
        } else {
            sprintf(tmp, "PC(LYRA) RM:%uM NT:%s",
                    static_cast<unsigned int>(prof->ram_mb), net_s);
        }
    } else {
        sprintf(tmp, "%s RAM:%uM NT:%s",
                prof->id, static_cast<unsigned int>(prof->ram_mb), net_s);
    }
    strncpy(out, tmp, out_sz - 1U);
    out[out_sz - 1U] = '\0';
}

static void lyra_ops_config_applied(void* ctx) {
    LyraConsole* self = static_cast<LyraConsole*>(ctx);
    if (self && self->bridge()) self->bridge()->reconfig();
}

static void lyra_ops_render_hw(void* /*ctx*/, OykVtConsole* con) {
    const LyraBoardProfile* prof = lyra_board_current_profile();
    const LyraRadioState* rs = lyra_radio_state();
    char buf[128];
    OykTuiRect mr;
    oyk_tui_center_modal(con->term_rows(), con->term_cols(), 17, 70, &mr);
    const int top = mr.top + 1, left = mr.left + 1;
    con->draw_box(top, left, mr.h, mr.w, "Hardware & SMP Diagnostics", 1, con->modal_close_btn());
    con->draw_shadow(top, left, mr.h, mr.w);
    sprintf(buf, "\033[%d;%dHBoard Profile : %s (%s)", top + 2, left + 2, prof->id, prof->display_name);
    con->write_str(buf);
    sprintf(buf, "\033[%d;%dHSoC / Memory  : %s | %u MB DDR3L | %u MB SPI NAND",
            top + 3, left + 2,
            (prof->soc == LYRA_SOC_RK3506B) ? "RK3506B (3xA7+M0)" : "RK3506G2 (3xA7+M0)",
            static_cast<unsigned int>(prof->ram_mb),
            static_cast<unsigned int>(prof->nand_mb));
    con->write_str(buf);
    sprintf(buf, "\033[%d;%dHRTOS Runtime  : RT-Thread SMP + rk-hal", top + 4, left + 2);
    con->write_str(buf);
    sprintf(buf, "\033[%d;%dHNet / Radio   : %s (IP Ready: %s)",
            top + 5, left + 2, rs->status_text, rs->ip_transport_ready ? "YES" : "NO");
    con->write_str(buf);
    sprintf(buf, "\033[%d;%dHHardware UARTs: ser0 (uart1 0xFF0B0000)%s",
            top + 7, left + 2,
            (prof->uart_count > 1U) ? " | ser1 (uart2 0xFF0C0000)" : " (ser1 n/a on PicoCalc)");
    con->write_str(buf);
    sprintf(buf, "\033[%d;%dHAudio PWM     : %s",
            top + 8, left + 2,
            OYK_LYRA_ENABLE_AUDIO ? "RM_IO12 BEL ENABLED" : "OFF by default (opt-in RM_IO12)");
    con->write_str(buf);
    con->draw_hdiv(top + 14, left, mr.w);
    sprintf(buf, "\033[%d;%dH%s %-66.66s \033[0m", top + 15, left + 1, con->sgr_menubar(), "Esc:Return");
    con->write_str(buf);
}

static void lyra_ops_render_storage(void* /*ctx*/, OykVtConsole* con) {
    const LyraFsStatus* fs = lyra_fs_status();
    char buf[128];
    OykTuiRect mr;
    oyk_tui_center_modal(con->term_rows(), con->term_cols(), 18, 70, &mr);
    const int top = mr.top + 1, left = mr.left + 1;
    con->draw_box(top, left, mr.h, mr.w, "Storage Manager (SD / SPI NAND)", 1, con->modal_close_btn());
    con->draw_shadow(top, left, mr.h, mr.w);
    sprintf(buf, "\033[%d;%dHActive Medium : %s", top + 2, left + 2, fs->medium_label);
    con->write_str(buf);
    sprintf(buf, "\033[%d;%dHSD Card       : %s  | SPI NAND LittleFS: %s",
            top + 3, left + 2,
            fs->sd_present ? "DETECTED" : "ABSENT",
            fs->nand_ready ? "READY" : "N/A");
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

static void lyra_ops_storage_key(void* /*ctx*/, OykVtConsole* con, int key) {
    if (key == OYK_VTK_ESC) { con->close_modal_view(); con->render(); }
    else if (key == 'f' || key == 'F') {
        con->begin_prompt(OYK_VTP_CONFIRM_FORMAT, "Confirm Format", "");
    }
}

static int lyra_ops_do_format(void* /*ctx*/, const char* confirm_text, char* fb_out, size_t fb_sz) {
    if (lyra_fs_format_storage(confirm_text)) {
        strncpy(fb_out, "Storage formatted.", fb_sz - 1U);
        fb_out[fb_sz - 1U] = '\0';
        return 1;
    }
    strncpy(fb_out, "Format cancelled.", fb_sz - 1U);
    fb_out[fb_sz - 1U] = '\0';
    return 0;
}

static int lyra_ops_reboot_extra(void* /*ctx*/, OykVtConsole* /*con*/,
                                 char* l1, size_t s1, char* l2, size_t s2) {
    strncpy(l1, "Press Y or Enter to reboot Luckfox Lyra.", s1 - 1U);
    l1[s1 - 1U] = '\0';
    strncpy(l2, "Press P to request STM32 clean power off.", s2 - 1U);
    l2[s2 - 1U] = '\0';
    return 1;
}

static void lyra_ops_reboot_commit(void* /*ctx*/, int poweroff_req) {
    if (poweroff_req) lyra_board_poweroff(1U);
    else lyra_board_reboot();
}

static void lyra_ops_enter_passthru(void* ctx) {
    LyraConsole* self = static_cast<LyraConsole*>(ctx);
    if (self) self->enter_passthru();
}

static size_t lyra_pt_tx_display(const char* data, size_t len, void* ctx) {
    LyraConsole* self = static_cast<LyraConsole*>(ctx);
    return self ? self->pt_write_display(data, len) : 0U;
}

static int lyra_pt_open_serial(const char* port, oyk_u32 baud, oyk_u8 flow, void* ctx) {
    LyraConsole* self = static_cast<LyraConsole*>(ctx);
    return self ? self->pt_open_serial(port, baud, flow) : 0;
}

static void lyra_pt_close_serial(void* ctx) {
    LyraConsole* self = static_cast<LyraConsole*>(ctx);
    if (self) self->pt_close_serial();
}

static size_t lyra_pt_write_serial(const oyk_u8* data, size_t len, void* ctx) {
    LyraConsole* self = static_cast<LyraConsole*>(ctx);
    return self ? self->pt_write_serial(data, len) : 0U;
}

static size_t lyra_pt_read_serial(oyk_u8* out, size_t cap, void* ctx) {
    LyraConsole* self = static_cast<LyraConsole*>(ctx);
    return self ? self->pt_read_serial(out, cap) : 0U;
}

static int lyra_pt_save_config(const OykPassThruConfig* pt, void* ctx) {
    LyraConsole* self = static_cast<LyraConsole*>(ctx);
    return self ? self->pt_save_config(pt) : 0;
}

static void lyra_pt_exit_to_node(void* ctx) {
    LyraConsole* self = static_cast<LyraConsole*>(ctx);
    if (self) self->pt_exit_to_node();
}

LyraConsole::LyraConsole()
    : node_(NULL),
      bridge_(NULL),
      tx_fn_(NULL),
      tx_ctx_(NULL),
      passthru_uart_port_(-1),
      resume_cb_(NULL),
      resume_ctx_(NULL),
      standalone_deferred_(0) {
    memset(&ops_, 0, sizeof(ops_));
}

void LyraConsole::set_standalone_resume_cb(void (*cb)(void*), void* ctx, int deferred) {
    resume_cb_ = cb;
    resume_ctx_ = ctx;
    standalone_deferred_ = deferred ? 1 : 0;
}

size_t LyraConsole::pt_write_display(const char* data, size_t len) {
    if (!tx_fn_ || !data || len == 0) return 0U;
    return tx_fn_(data, len, tx_ctx_);
}

int LyraConsole::pt_open_serial(const char* port, oyk_u32 baud, oyk_u8 flow) {
    int u_idx = (port && (strcmp(port, "ser1") == 0 || strcmp(port, "uart2") == 0)) ? 1 : 0;
    if (!lyra_uart_info(u_idx)) {
        passthru_uart_port_ = -1;
        return 0;
    }
    LyraUartConfig ucfg;
    ucfg.baudrate = baud ? baud : 9600UL;
    ucfg.cts_rts = (flow == OYK_FLOW_HARDWARE) ? 1U : 0U;
    ucfg.role = LYRA_ROLE_KISS_TNC;
    if (!lyra_uart_init(u_idx, &ucfg)) {
        passthru_uart_port_ = -1;
        return 0;
    }
    passthru_uart_port_ = u_idx;
    return 1;
}

void LyraConsole::pt_close_serial() {
    passthru_uart_port_ = -1;
}

size_t LyraConsole::pt_write_serial(const oyk_u8* data, size_t len) {
    if (passthru_uart_port_ < 0 || !data || len == 0) return 0U;
    return lyra_uart_write(passthru_uart_port_, data, len);
}

size_t LyraConsole::pt_read_serial(oyk_u8* out, size_t cap) {
    if (passthru_uart_port_ < 0 || !out || cap == 0) return 0U;
    return lyra_uart_read(passthru_uart_port_, out, cap);
}

int LyraConsole::pt_save_config(const OykPassThruConfig* pt) {
    if (!node_ || !pt) return 0;
    OykConfig copy = node_->config();
    copy.passthru = *pt;
    copy.passthru.present = 1;
    OykConfigApplyResult res;
    return node_->apply_config(&copy, 1, &res);
}

void LyraConsole::pt_exit_to_node() {
    passthru_uart_port_ = -1;
    if (standalone_deferred_ && resume_cb_) {
        standalone_deferred_ = 0;
        resume_cb_(resume_ctx_);
    } else if (bridge_) {
        bridge_->reconfig();
    }
    vt_.render();
}

void LyraConsole::enter_passthru() {
    if (!ops_.has_passthru) return;
    const LyraBoardProfile* prof = lyra_board_current_profile();
    OykPassThruConfig ptcfg;
    if (node_) ptcfg = node_->config().passthru;
    else memset(&ptcfg, 0, sizeof(ptcfg));
    OykVtPassThruHooks h;
    memset(&h, 0, sizeof(h));
    h.tx_display = lyra_pt_tx_display;
    h.open_serial = lyra_pt_open_serial;
    h.close_serial = lyra_pt_close_serial;
    h.write_serial = lyra_pt_write_serial;
    h.read_serial = lyra_pt_read_serial;
    h.save_config = lyra_pt_save_config;
    h.on_exit_to_node = lyra_pt_exit_to_node;
    h.has_ser1 = (prof && prof->uart_count > 1U) ? 1 : 0;
    h.default_monochrome = 0;
    passthru_.init(&ptcfg, &h, this);
    passthru_.enter(vt_.term_rows(), vt_.term_cols());
}

void LyraConsole::maybe_autostart_passthru() {
    if (ops_.has_passthru && node_ && node_->config().passthru.autostart && !passthru_.active()) {
        enter_passthru();
    }
}

void LyraConsole::feed_input(const oyk_u8* data, size_t len) {
    if (passthru_.active()) passthru_.feed_input(data, len);
    else vt_.feed_input(data, len);
}

void LyraConsole::tick(oyk_u32 now_ms) {
    if (passthru_.active()) passthru_.poll();
    else vt_.tick(now_ms);
}

void LyraConsole::render() {
    if (!passthru_.active()) vt_.render();
}

void LyraConsole::init(OykPortableNode* node, LyraNetBridge* bridge,
                       LyraConsoleTxFn tx_fn, void* tx_ctx) {
    node_ = node;
    bridge_ = bridge;
    tx_fn_ = tx_fn;
    tx_ctx_ = tx_ctx;
    passthru_uart_port_ = -1;
    const LyraBoardProfile* prof = lyra_board_current_profile();
    int pcalc = (prof && prof->has_picocalc_hw) ? 1 : 0;

    memset(&ops_, 0, sizeof(ops_));
    ops_.plat_ctx = this;
#if defined(OYK_ENABLE_PRINTER) && !OYK_ENABLE_PRINTER
    ops_.enable_printer = 0;
#else
    ops_.enable_printer = pcalc ? 0 : 1;
#endif
    ops_.has_picocalc_hw = pcalc;
    ops_.has_flash_logging = 1;
    ops_.has_hw_view = 1;
    ops_.has_lora_view = 0;
    ops_.has_storage_view = 1;
    ops_.has_reboot_view = 1;
    ops_.has_passthru = pcalc ? 1 : 0;
    ops_.banner_prefix = OYK_PRODUCT_NAME;
    ops_.lterm_init_banner = "*** " OYK_PRODUCT_NAME " Local Terminal (Ctrl+A Z:Help  Ctrl+A B:BBS  Ctrl+A T:Chat)";
    ops_.about_std_line = OYK_ABOUT_STD_CPP98;
    ops_.about_radio_line = OYK_ABOUT_RADIO_STD;
    ops_.about_gw_line = OYK_ABOUT_GW_ALL;
    ops_.about_notice_line = pcalc ? (OYK_NOTICE_LYRA " " OYK_NOTICE_VT100) : OYK_NOTICE_LYRA;

    ops_.driver_count = 5;
    ops_.driver_names[0] = "axudp";
    ops_.driver_names[1] = "axip";
    ops_.driver_names[2] = "ppp";
    ops_.driver_names[3] = "kiss-serial";
    ops_.driver_names[4] = "kiss-bt";
    ops_.driver_descs[0] = "AX.25 over UDP/IPv4 via RMII / Wi-Fi / RNDIS";
    ops_.driver_descs[1] = "AX.25 over raw IP proto 93 via RMII / Wi-Fi";
    ops_.driver_descs[2] = "Point-to-Point Protocol over UART serial (ser0/ser1)";
    ops_.driver_descs[3] = "KISS TNC over UART serial (ser0/ser1)";
    ops_.driver_descs[4] = "KISS TNC over BLE / BT (Lyra Zero W)";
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

    ops_.menu_hw_label = " [P] Hardware & SMP Diag...       ";
    ops_.menu_storage_label = " [G] Storage Manager...           ";
    ops_.menu_reboot_label = " [U] Reboot / Power Off...        ";
    ops_.menu_passthru_label = " [V] VT100 Pass-Thru...           ";

    ops_.reboot_modal_title = "Reboot / Power Off System";
    ops_.reboot_btn_label = "Reboot";
    ops_.reboot_warn_line = "Safe reboot / STM32 clean power off (active sessions will drop).";
    ops_.reboot_idle_line = "Press Y or Enter to reboot Luckfox Lyra.";
    ops_.reboot_pending_msg = "Rebooting Luckfox Lyra (RT-Thread SMP)...";
    ops_.reboot_drain_ms = 300UL;

    ops_.format_banner_suffix = lyra_ops_banner_suffix;
    ops_.on_config_applied = lyra_ops_config_applied;
    ops_.render_hw_view = lyra_ops_render_hw;
    ops_.render_storage_view = lyra_ops_render_storage;
    ops_.handle_storage_key = lyra_ops_storage_key;
    ops_.do_format_storage = lyra_ops_do_format;
    ops_.get_reboot_extra_lines = lyra_ops_reboot_extra;
    ops_.on_reboot_commit = lyra_ops_reboot_commit;
    ops_.on_enter_passthru = lyra_ops_enter_passthru;

    vt_.set_ops(&ops_);
    vt_.init(node, tx_fn, tx_ctx);
}
