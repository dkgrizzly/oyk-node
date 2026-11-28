/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

#include "esp32c6_console.hpp"

#include <stdio.h>
#include <string.h>

static void c6l_ops_banner_suffix(void* ctx, int /*picocalc_hw*/, int /*battery_pct*/,
                                  char* out, size_t out_sz) {
    Esp32C6Console* self = static_cast<Esp32C6Console*>(ctx);
    char rad_s[12], tmp[48];
    if (self && self->bridge()) self->bridge()->format_short_radio_status(rad_s, sizeof(rad_s));
    else strcpy(rad_s, "NONE");
    sprintf(tmp, "UnitC6L OLED:P%d RF:%s", esp32c6_oled_page() + 1, rad_s);
    strncpy(out, tmp, out_sz - 1U);
    out[out_sz - 1U] = '\0';
}

static void c6l_ops_config_applied(void* ctx) {
    Esp32C6Console* self = static_cast<Esp32C6Console*>(ctx);
    if (self && self->bridge()) self->bridge()->reconfig();
}

static void c6l_ops_render_lora(void* /*ctx*/, OykVtConsole* con) {
    OykTuiRect mr;
    oyk_tui_center_modal(con->term_rows(), con->term_cols(), 14, 66, &mr);
    const int top = mr.top + 1, left = mr.left + 1;
    con->draw_box(top, left, mr.h, mr.w, "SX1262 LoRa Transceiver (Unit C6L)", 1, con->modal_close_btn());
    con->draw_shadow(top, left, mr.h, mr.w);
    const Esp32C6LoraConfig* lc = esp32c6_lora_config();
    const Esp32C6LoraStats* ls = esp32c6_lora_stats();
    char buf[160];
    sprintf(buf, "\033[%d;%dHFrequency  : %.3f MHz  (SF%u / CR 4/%u / %d dBm)",
            top + 2, left + 3, static_cast<double>(lc->freq_hz) / 1000000.0,
            static_cast<unsigned int>(lc->sf), static_cast<unsigned int>(lc->cr),
            static_cast<int>(lc->tx_power_dbm));
    con->write_str(buf);
    sprintf(buf, "\033[%d;%dHSPI2 Pins  : SCK=%u MOSI=%u MISO=%u CS=%u DIO1=%u BUSY=%u",
            top + 4, left + 3, OYK_C6L_SPI_SCK_PIN, OYK_C6L_SPI_MOSI_PIN,
            OYK_C6L_SPI_MISO_PIN, OYK_C6L_LORA_CS_PIN, OYK_C6L_LORA_DIO1_PIN, OYK_C6L_LORA_BUSY_PIN);
    con->write_str(buf);
    sprintf(buf, "\033[%d;%dHPI4IO RF   : 0x%02X (LNA/ANT/NRST)  RX:%lu TX:%lu RSSI:%d",
            top + 6, left + 3, static_cast<unsigned int>(esp32c6_board_pi4io_out_reg()),
            static_cast<unsigned long>(ls->rx_packets),
            static_cast<unsigned long>(ls->tx_packets), ls->last_rssi_dbm);
    con->write_str(buf);
    con->draw_hdiv(top + mr.h - 3, left, mr.w);
    sprintf(buf, "\033[%d;%dH%s %-62.62s \033[0m", top + mr.h - 2, left + 1, con->sgr_menubar(), "Esc:Close");
    con->write_str(buf);
}

static void c6l_ops_render_hw(void* /*ctx*/, OykVtConsole* con) {
    OykTuiRect mr;
    oyk_tui_center_modal(con->term_rows(), con->term_cols(), 16, 70, &mr);
    const int top = mr.top + 1, left = mr.left + 1;
    con->draw_box(top, left, mr.h, mr.w, "M5Stack Unit C6L Hardware Profile", 1, con->modal_close_btn());
    con->draw_shadow(top, left, mr.h, mr.w);
    const Esp32C6BoardProfile* p = esp32c6_current_board_profile();
    char buf[160];
    sprintf(buf, "\033[%d;%dHBoard      : %s", top + 2, left + 3, p->board_label);
    con->write_str(buf);
    sprintf(buf, "\033[%d;%dHSPI2/LoRa  : SCK=%u MOSI=%u MISO=%u CS=%u DIO1=%u BUSY=%u",
            top + 4, left + 3, p->spi_sck, p->spi_mosi, p->spi_miso,
            p->lora_cs, p->lora_dio1, p->lora_busy);
    con->write_str(buf);
    sprintf(buf, "\033[%d;%dHSSD1306    : 64x48 SPI CS=%u DC=%u RST=%u  Page=%d/4",
            top + 5, left + 3, p->oled_cs, p->oled_dc, p->oled_rst, esp32c6_oled_page() + 1);
    con->write_str(buf);
    sprintf(buf, "\033[%d;%dHPI4IO 0x43 : SDA=%u SCL=%u INT=%u  RGB=GPIO%u Buzzer=GPIO%u",
            top + 6, left + 3, p->i2c_sda, p->i2c_scl, p->pi4io_int, p->rgb_led_pin, p->buzzer_pin);
    con->write_str(buf);
    sprintf(buf, "\033[%d;%dHGrove ser0 : TX=GPIO%u RX=GPIO%u", top + 7, left + 3,
            p->grove_tx_pin, p->grove_rx_pin);
    con->write_str(buf);
    con->draw_hdiv(top + mr.h - 3, left, mr.w);
    sprintf(buf, "\033[%d;%dH%s %-66.66s \033[0m",
            top + mr.h - 2, left + 1, con->sgr_menubar(), "O:Cycle OLED Page  Esc:Close");
    con->write_str(buf);
}

static void c6l_ops_hw_key(void* /*ctx*/, OykVtConsole* con, int key) {
    if (key == OYK_VTK_ESC || key == OYK_VTK_ENTER || key == 'q' || key == 'Q') {
        con->close_modal_view(); con->render();
    } else if (key == 'o' || key == 'O') {
        esp32c6_oled_next_page(); con->render();
    }
}

static void c6l_ops_render_storage(void* /*ctx*/, OykVtConsole* con) {
    OykTuiRect mr;
    oyk_tui_center_modal(con->term_rows(), con->term_cols(), 15, 68, &mr);
    const int top = mr.top + 1, left = mr.left + 1;
    con->draw_box(top, left, mr.h, mr.w, "16 MB Flash LittleFS Storage Manager", 1, con->modal_close_btn());
    con->draw_shadow(top, left, mr.h, mr.w);
    const Esp32C6FsStatus* fs = esp32c6_fs_status();
    char buf[160];
    sprintf(buf, "\033[%d;%dHMedium     : %s", top + 2, left + 3, fs->medium_label);
    con->write_str(buf);
    sprintf(buf, "\033[%d;%dHCapacity   : %lu KB used / %lu KB total", top + 3, left + 3,
            static_cast<unsigned long>(fs->used_kb), static_cast<unsigned long>(fs->total_kb));
    con->write_str(buf);
    sprintf(buf, "\033[%d;%dHPartition  : offset=0x%lX size=0x%lX", top + 4, left + 3,
            static_cast<unsigned long>(fs->flash_partition_offset),
            static_cast<unsigned long>(fs->flash_partition_size));
    con->write_str(buf);
    sprintf(buf, "\033[%d;%dHFlash Logs : %s (wear guard)", top + 6, left + 3,
            con->node()->config().allow_flash_logging ? "ALLOWED" : "DISABLED");
    con->write_str(buf);
    if (con->dialog_fb()[0]) {
        sprintf(buf, "\033[%d;%dH%s%s\033[0m", top + mr.h - 4, left + 3, con->sgr_warn(), con->dialog_fb());
        con->write_str(buf);
    }
    con->draw_hdiv(top + mr.h - 3, left, mr.w);
    sprintf(buf, "\033[%d;%dH%s %-64.64s \033[0m", top + mr.h - 2, left + 1, con->sgr_menubar(),
            "S:Save node.cfg  L:Toggle Flash Logs  F:Format (type FORMAT)  Esc:Close");
    con->write_str(buf);
}

static void c6l_ops_storage_key(void* ctx, OykVtConsole* con, int key) {
    Esp32C6Console* self = static_cast<Esp32C6Console*>(ctx);
    if (key == OYK_VTK_ESC) { con->close_modal_view(); con->render(); return; }
    if (key == 'l' || key == 'L') {
        OykConfig cfg = con->node()->config();
        cfg.allow_flash_logging = cfg.allow_flash_logging ? 0 : 1;
        OykConfigApplyResult ar;
        con->node()->apply_config(&cfg, 0, &ar);
        con->set_dialog_fb(cfg.allow_flash_logging ? "Flash logging ALLOWED." : "Flash logging DISABLED.");
        con->render();
    } else if (key == 's' || key == 'S') {
        if (oyk_config_save(&con->node()->config(), "node.cfg")) con->set_dialog_fb("Saved node.cfg to Flash.");
        else con->set_dialog_fb("Failed to save node.cfg.");
        if (self && self->bridge()) self->bridge()->reconfig();
        con->render();
    } else if (key == 'f' || key == 'F') {
        con->begin_prompt(OYK_VTP_CONFIRM_FORMAT, "Confirm Format 16MB LittleFS", "");
    }
}

static int c6l_ops_do_format(void* /*ctx*/, const char* confirm_text, char* fb_out, size_t fb_sz) {
    if (esp32c6_fs_format_storage(confirm_text)) {
        strncpy(fb_out, "16MB Flash LittleFS formatted.", fb_sz - 1U);
        fb_out[fb_sz - 1U] = '\0';
        return 1;
    }
    strncpy(fb_out, "Format aborted (type exact FORMAT).", fb_sz - 1U);
    fb_out[fb_sz - 1U] = '\0';
    return 0;
}

static void c6l_ops_reboot_commit(void* /*ctx*/, int /*poweroff_req*/) {
    esp32c6_board_enter_bootloader();
}

Esp32C6Console::Esp32C6Console() : bridge_(NULL) {
    memset(&ops_, 0, sizeof(ops_));
}

void Esp32C6Console::init(OykPortableNode* node, Esp32C6NetBridge* bridge,
                          Esp32C6ConsoleTxFn tx_fn, void* tx_ctx) {
    bridge_ = bridge;
    memset(&ops_, 0, sizeof(ops_));
    ops_.plat_ctx = this;
    ops_.enable_printer = 1;
    ops_.has_picocalc_hw = 0;
    ops_.has_flash_logging = 1;
    ops_.has_hw_view = 1;
    ops_.has_lora_view = 1;
    ops_.has_storage_view = 1;
    ops_.has_reboot_view = 1;
    ops_.banner_prefix = OYK_PRODUCT_NAME;
    ops_.lterm_init_banner = "*** " OYK_PRODUCT_NAME " Local Terminal (Ctrl+A Z:Help  Ctrl+A B:BBS  Ctrl+A T:Chat)";
    ops_.about_std_line = OYK_ABOUT_STD_CPP98;
    ops_.about_radio_line = OYK_ABOUT_RADIO_LORA;
    ops_.about_gw_line = OYK_ABOUT_GW_ALL;
    ops_.about_notice_line = OYK_NOTICE_ESP32C6;

    ops_.driver_count = 5;
    ops_.driver_names[0] = "axudp";
    ops_.driver_names[1] = "axip";
    ops_.driver_names[2] = "ppp";
    ops_.driver_names[3] = "kiss-serial";
    ops_.driver_names[4] = "kiss-bt";
    ops_.driver_descs[0] = "AX.25 over UDP/IPv4 (Wi-Fi 6 / lwIP)";
    ops_.driver_descs[1] = "AX.25 over raw IP proto 93 (Wi-Fi 6)";
    ops_.driver_descs[2] = "Point-to-Point Protocol over Grove UART ser0";
    ops_.driver_descs[3] = "SX1262 LoRa KISS or Grove UART ser0 TNC";
    ops_.driver_descs[4] = "BLE 5 KISS over NimBLE GATT";
    ops_.driver_def_ep[0] = "0.0.0.0";
    ops_.driver_def_ep[1] = "0.0.0.0";
    ops_.driver_def_ep[2] = "ser0";
    ops_.driver_def_ep[3] = "lora0";
    ops_.driver_def_ep[4] = "bt0";
    ops_.driver_def_port[0] = "10093";
    ops_.driver_def_port[1] = "";
    ops_.driver_def_port[2] = "115200";
    ops_.driver_def_port[3] = "9600";
    ops_.driver_def_port[4] = "9600";

    ops_.menu_lora_label = " [K] SX1262 LoRa Radio...         ";
    ops_.menu_hw_label = " [P] Unit C6L Hardware...         ";
    ops_.menu_storage_label = " [G] 16MB LittleFS Storage...     ";
    ops_.menu_reboot_label = " [U] Reboot / ROM Bootloader...   ";

    ops_.reboot_modal_title = "Reset / ROM Bootloader";
    ops_.reboot_btn_label = "Reboot";
    ops_.reboot_warn_line = "ESP32-C6 Unit C6L will restart / enter ROM downloader.";
    ops_.reboot_idle_line = "Press Y or Enter to restart ESP32-C6 Unit C6L.";
    ops_.reboot_pending_msg = "Restarting ESP32-C6 Unit C6L...";
    ops_.reboot_drain_ms = 300UL;

    ops_.format_banner_suffix = c6l_ops_banner_suffix;
    ops_.on_config_applied = c6l_ops_config_applied;
    ops_.render_lora_view = c6l_ops_render_lora;
    ops_.render_hw_view = c6l_ops_render_hw;
    ops_.handle_hw_key = c6l_ops_hw_key;
    ops_.render_storage_view = c6l_ops_render_storage;
    ops_.handle_storage_key = c6l_ops_storage_key;
    ops_.do_format_storage = c6l_ops_do_format;
    ops_.on_reboot_commit = c6l_ops_reboot_commit;

    vt_.set_ops(&ops_);
    vt_.init(node, tx_fn, tx_ctx);
}

void Esp32C6Console::render_oled(Esp32C6OledSnapshot* out) {
    OykPortableNode* node = vt_.node();
    if (!node || !out) return;
    memset(out, 0, sizeof(*out));
    oyk_format_callsign(&node->config().callsign, out->callsign, sizeof(out->callsign));
    oyk_format_callsign(&node->config().alias, out->alias, sizeof(out->alias));
    out->accept_incoming = node->accept_incoming();
    out->active_conns = node->total_active_connections();
    out->uptime_sec = node->uptime_seconds();
    const Esp32C6LoraConfig* lc = esp32c6_lora_config();
    const Esp32C6LoraStats* ls = esp32c6_lora_stats();
    out->lora_freq_hz = lc->freq_hz;
    out->lora_rx_pkts = ls->rx_packets;
    out->lora_tx_pkts = ls->tx_packets;
    out->last_rssi_dbm = ls->last_rssi_dbm;
    const Esp32C6RadioState* rs = esp32c6_radio_state();
    out->wifi_connected = rs->wifi_connected;
    out->bt_enabled = rs->ble_enabled;
    out->wifi_ip_net = rs->ip_addr_net;
    out->grove_baud = 115200UL;
    if (node->new_heard_count() > 0) {
        const OykNewHeard& rh = node->new_heard(0);
        strncpy(out->last_heard, rh.callsign, sizeof(out->last_heard) - 1U);
        out->last_heard[sizeof(out->last_heard) - 1U] = '\0';
    }
    esp32c6_oled_render(out);
}
