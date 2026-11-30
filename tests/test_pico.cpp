/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

#include "board_pico.hpp"
#include "pico_psram.hpp"
#include "pico_fs.hpp"
#include "pico_radio.hpp"
#include "pico_net_bridge.hpp"
#include "pico_console.hpp"
#include "pico_picocalc_console.hpp"
#include "pico_picoterm_console.hpp"
#include "pico_picoterm_font_8x19.hpp"
#include "pico_usb_host.hpp"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

struct PicoCapture {
    char buf[65536];
    size_t len;
};

static size_t pico_cap_tx(const char* data, size_t len, void* ctx) {
    PicoCapture* c = static_cast<PicoCapture*>(ctx);
    if (!c || !data || len == 0) return 0;
    size_t room = sizeof(c->buf) - 1 - c->len;
    size_t n = (len < room) ? len : room;
    if (n > 0) {
        memcpy(c->buf + c->len, data, n);
        c->len += n;
        c->buf[c->len] = '\0';
    }
    return len;
}

static size_t s_uart_tx_bytes[2] = {0, 0};
static void sim_uart_tx(int port, const oyk_u8* /*data*/, size_t len, void* /*ctx*/) {
    if (port >= 0 && port < 2) s_uart_tx_bytes[port] += len;
}

static void test_all_board_profiles_and_mac() {
    const PicoBoardProfile* pw = pico_board_profile_by_id("pico_w");
    const PicoBoardProfile* p2w = pico_board_profile_by_id("pico2_w");
    const PicoBoardProfile* ws = pico_board_profile_by_id("waveshare_core2350b");
    const PicoBoardProfile* pga = pico_board_profile_by_id("pimoroni_pga2350");

    const PicoBoardProfile* pcalc2w = pico_board_profile_by_id("picocalc_pico2_w");
    const PicoBoardProfile* pcalcw = pico_board_profile_by_id("picocalc_pico_w");
    const PicoBoardProfile* pcalc2 = pico_board_profile_by_id("picocalc_pico2");
    const PicoBoardProfile* pcalc = pico_board_profile_by_id("picocalc_pico");

    assert(pw && pw->mcu == PICO_MCU_RP2040 && pw->radio_mode == PICO_RADIO_ONBOARD_CYW43);
    assert(p2w && p2w->mcu == PICO_MCU_RP2350A && p2w->radio_mode == PICO_RADIO_ONBOARD_CYW43);
    assert(ws && ws->mcu == PICO_MCU_RP2350B && ws->radio_mode == PICO_RADIO_OPTIONAL_RM2 && ws->psram_cs_pin == 47);
    assert(pga && pga->mcu == PICO_MCU_RP2350B && pga->radio_mode == PICO_RADIO_OPTIONAL_RM2 && pga->psram_cs_pin == 47);
    assert(pcalc2w && pcalc2w->has_picocalc_hw == 1 && pcalc2w->uart_count == 1 && pcalc2w->psram_cs_pin == 20);
    assert(pcalcw && pcalcw->mcu == PICO_MCU_RP2040 && pcalcw->has_picocalc_hw == 1 && pcalcw->uart_count == 1);
    assert(pcalc2 && pcalc2->radio_mode == PICO_RADIO_NONE && pcalc2->uart_count == 1);
    assert(pcalc && pcalc->mcu == PICO_MCU_RP2040 && pcalc->radio_mode == PICO_RADIO_NONE && pcalc->uart_count == 1);

    const PicoBoardProfile* pt2w = pico_board_profile_by_id("picoterm_pico2_w");
    const PicoBoardProfile* ptw  = pico_board_profile_by_id("picoterm_pico_w");
    const PicoBoardProfile* pt2  = pico_board_profile_by_id("picoterm_pico2");
    const PicoBoardProfile* pt   = pico_board_profile_by_id("picoterm_pico");
    assert(PICO_TOTAL_BOARD_PROFILES == 12);
    assert(pt2w && pt2w->mcu == PICO_MCU_RP2350A && pt2w->has_picoterm_hw == 1 &&
           pt2w->radio_mode == PICO_RADIO_ONBOARD_CYW43 && pt2w->uart_count == 2);
    assert(ptw && ptw->mcu == PICO_MCU_RP2040 && ptw->has_picoterm_hw == 1 &&
           ptw->radio_mode == PICO_RADIO_ONBOARD_CYW43 && ptw->uart_count == 2);
    assert(pt2 && pt2->mcu == PICO_MCU_RP2350A && pt2->has_picoterm_hw == 1 &&
           pt2->radio_mode == PICO_RADIO_NONE && pt2->uart_count == 2);
    assert(pt && pt->mcu == PICO_MCU_RP2040 && pt->has_picoterm_hw == 1 &&
           pt->radio_mode == PICO_RADIO_NONE && pt->uart_count == 2);
    assert(pt2w->sd_sck_pin == 2U && pt2w->sd_tx_pin == 3U &&
           pt2w->sd_rx_pin == 4U && pt2w->sd_cs_pin == 5U);

    pico_board_set_sim_profile("picoterm_pico2_w");
    assert(pico_uart_info(0)->pin_tx == 0U && pico_uart_info(0)->pin_rx == 1U &&
           pico_uart_info(0)->pin_cts == 255U && pico_uart_info(0)->pin_rts == 255U);
    assert(pico_uart_info(1)->pin_tx == 8U && pico_uart_info(1)->pin_rx == 9U &&
           pico_uart_info(1)->pin_cts == 255U && pico_uart_info(1)->pin_rts == 255U);
    pico_board_set_sim_profile("pico2_w");

    assert(OYK_PICO_UART_COUNT == 2);
    assert(strcmp(pico_uart_info(0)->name, "ser0") == 0);
    assert(strcmp(pico_uart_info(1)->name, "ser1") == 0);
    assert(pico_uart_info(2) == NULL);

    oyk_u8 mac[6];
    pico_board_read_mac(mac);
    assert((mac[0] & 0x02U) != 0);
    printf("[PASS] test_all_board_profiles_and_mac\n");
}

static void test_psram_detection_and_sram_fallback() {
    pico_board_set_sim_profile("waveshare_core2350b");
    pico_psram_set_sim_available(1, 8UL * 1024UL * 1024UL, "Sim QMI PSRAM (8 MB)");
    assert(pico_psram_init_and_test() == 1);
    assert(pico_psram_info()->status == PICO_PSRAM_READY);
    void* p = pico_psram_alloc(1024);
    assert(p != NULL);
    assert(pico_psram_info()->pool_used_bytes >= 1024);
    pico_psram_free(p, 1024);

    char short_s[8];
    pico_psram_format_short(pico_psram_info(), short_s, sizeof(short_s));
    assert(strcmp(short_s, "8M") == 0);

    pico_board_set_sim_profile("pico_w");
    pico_psram_set_sim_available(0, 0UL, NULL);
    assert(pico_psram_init_and_test() == 0);
    assert(pico_psram_info()->status == PICO_PSRAM_ABSENT);
    void* s = pico_psram_alloc(256);
    assert(s != NULL);
    assert(pico_psram_info()->sram_fallback_used_bytes == 256);
    pico_psram_free(s, 256);
    printf("[PASS] test_psram_detection_and_sram_fallback\n");
}

static void test_storage_sd_flash_fallback_and_format_guard() {
    pico_board_set_sim_profile("pimoroni_pga2350");
    assert(pico_fs_init(1, 0) == 1);
    assert(pico_fs_status()->active_medium == PICO_FS_FLASH_KV);

    assert(pico_fs_init(1, 1) == 1);
    assert(pico_fs_status()->active_medium == PICO_FS_SD_SPI);

    assert(pico_fs_write_text_file("node.cfg", "[node]\ncallsign = KR4OYK-7\n") == 1);
    char buf[128];
    assert(pico_fs_read_text_file("node.cfg", buf, sizeof(buf)) == 1);
    assert(strstr(buf, "KR4OYK-7") != NULL);

    assert(pico_fs_format_storage("YES") == 0);
    assert(pico_fs_exists("node.cfg") == 1);
    assert(pico_fs_format_storage("FORMAT") == 1);
    assert(pico_fs_exists("node.cfg") == 0);
    printf("[PASS] test_storage_sd_flash_fallback_and_format_guard\n");
}

static void test_rm2_missing_non_fatal_and_2uart_operation() {
    pico_fs_init(1, 0);

    OykConfig* cfg = new OykConfig();
    oyk_config_init_default(cfg);
    oyk_parse_callsign("KR4OYK-7", &cfg->callsign);
    cfg->iface_count = 4;
    strcpy(cfg->ifaces[0].id, "wifi0"); strcpy(cfg->ifaces[0].type, "axudp"); cfg->ifaces[0].port = 10093;
    strcpy(cfg->ifaces[1].id, "ppp0"); strcpy(cfg->ifaces[1].type, "ppp"); strcpy(cfg->ifaces[1].device, "ser0");
    strcpy(cfg->ifaces[1].host, "10.44.0.1"); cfg->ifaces[1].baud = 115200UL;
    strcpy(cfg->ifaces[2].id, "kiss0"); strcpy(cfg->ifaces[2].type, "kiss-serial"); strcpy(cfg->ifaces[2].device, "ser1");
    cfg->ifaces[2].baud = 9600UL;
    strcpy(cfg->ifaces[3].id, "bt0"); strcpy(cfg->ifaces[3].type, "kiss-bt");

    OykPortableNode* node = new OykPortableNode();
    PicoNetBridge* net = new PicoNetBridge();
    char err[96];
    assert(node->init(cfg, PicoNetBridge::tx_callback_trampoline, net, err, sizeof(err)) == 1);

    /* Waveshare Core2350B WITHOUT RM2 module attached MUST NOT hard fail! */
    pico_board_set_sim_profile("waveshare_core2350b");
    pico_radio_sim_set_present(0);
    PicoRadioConfig rcfg;
    pico_radio_default_config(&rcfg);
    s_uart_tx_bytes[0] = s_uart_tx_bytes[1] = 0;
    pico_uart_set_sim_tx_hook(sim_uart_tx, NULL);

    net->init(node, &rcfg, 0);

    assert(net->radio_state()->module_present == 0);
    assert(strstr(net->radio_state()->status_text, "non-fatal") != NULL);
    assert(net->active_uart_count() == 2);
    assert(s_uart_tx_bytes[0] > 0);
    assert(strcmp(node->iface(0).status, "NO RM2/WiFi (USB/UART OK)") == 0);

    /* Now test with RM2 PRESENT */
    pico_radio_sim_set_present(1);
    strcpy(rcfg.wifi_ssid, "AmateurRadioNet");
    net->init(node, &rcfg, 1);
    assert(net->radio_state()->module_present == 1);
    assert(net->radio_state()->wifi_enabled == 1);
    assert(net->radio_state()->bt_enabled == 1);

    delete net;
    delete node;
    delete cfg;
    printf("[PASS] test_rm2_missing_non_fatal_and_2uart_operation\n");
}

static void test_pico_console_inquiry_storage_format_and_bootsel() {
    pico_board_set_sim_profile("pico2_w");
    pico_psram_set_sim_available(0, 0, NULL);
    pico_psram_init_and_test();
    pico_fs_init(0, 0);

    OykConfig* cfg = new OykConfig();
    oyk_config_init_default(cfg);
    oyk_parse_callsign("KR4OYK-7", &cfg->callsign);
    cfg->iface_count = 1;
    strcpy(cfg->ifaces[0].id, "ppp0"); strcpy(cfg->ifaces[0].type, "ppp"); strcpy(cfg->ifaces[0].device, "ser0");

    OykPortableNode* node = new OykPortableNode();
    PicoNetBridge* net = new PicoNetBridge();
    char err[96];
    assert(node->init(cfg, PicoNetBridge::tx_callback_trampoline, net, err, sizeof(err)) == 1);
    net->init(node, NULL, 1);

    PicoCapture* cap = new PicoCapture();
    cap->len = 0; cap->buf[0] = '\0';
    PicoConsole* con = new PicoConsole();
    con->init(node, net, pico_cap_tx, cap);

    con->on_usb_connect();
    assert(strstr(cap->buf, "\033[c\033[>c") != NULL);
    const char* da_x256 = "\033[>41;354;0c";
    con->feed_input(reinterpret_cast<const oyk_u8*>(da_x256), strlen(da_x256));
    assert(con->term_type() == PICO_TERM_XTERM256);

    /* Closed-menu single-letter hotkeys must be ignored; Ctrl-N opens Node Menu;
     * Settings Tab 8 provides live Theme preview & Esc revert. */
    con->feed_input(reinterpret_cast<const oyk_u8*>("sbfht?u"), 7);
    assert(con->view_mode() == PICO_VIEW_CONSOLE);
    assert(con->prompt_kind() == PICO_PROMPT_NONE);

    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x0e"), 1);
    assert(con->view_mode() == PICO_VIEW_MENU);
    assert(strstr(cap->buf, " Node ") != NULL);
    assert(strstr(cap->buf, "Node Menu") != NULL);
    assert(strstr(cap->buf, "\033[0;90;40m") != NULL);
    assert(strstr(cap->buf, "Peers...") == NULL);
    assert(strstr(cap->buf, "Theme...") == NULL);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x0e"), 1);
    assert(con->view_mode() == PICO_VIEW_CONSOLE);

    con->feed_input(reinterpret_cast<const oyk_u8*>("\x0e" "s8"), 3);
    assert(con->view_mode() == PICO_VIEW_SETTINGS && con->settings_tab() == 7);
    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("\033[C"), 3); /* Right -> live preview light */
    assert(strstr(cap->buf, "light") != NULL);
    assert(strstr(cap->buf, "48;5;231m") != NULL || strstr(cap->buf, "38;5;") != NULL);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x1b"), 1); /* Esc reverts */
    con->tick(300UL);
    assert(con->view_mode() == PICO_VIEW_CONSOLE);
    assert(strcmp(node->config().theme_name, "light") != 0);

    con->feed_input(reinterpret_cast<const oyk_u8*>("\x0e" "g"), 2);
    assert(con->view_mode() == PICO_VIEW_STORAGE);
    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("f"), 1);
    assert(con->prompt_kind() == PICO_PROMPT_CONFIRM_FORMAT);
    assert(strstr(cap->buf, "Type FORMAT") != NULL);
    con->feed_input(reinterpret_cast<const oyk_u8*>("FORMAT"), 6);
    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("\r"), 1);
    assert(con->prompt_kind() == PICO_PROMPT_NONE);
    assert(strstr(cap->buf, "Storage formatted.") != NULL);

    con->feed_input(reinterpret_cast<const oyk_u8*>("\x1b"), 1);
    con->tick(600UL);
    const int base_bl = pico_board_sim_bootloader_count();
    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x0e" "uy"), 3);
    assert(strstr(cap->buf, "73 de KR4OYK-7") != NULL);
    con->tick(1300UL);
    assert(pico_board_sim_bootloader_count() == base_bl + 1);

    delete cap;
    delete con;
    delete net;
    delete node;
    delete cfg;
    printf("[PASS] test_pico_console_inquiry_storage_format_and_bootsel\n");
}

static void pico_save_capture(const char* name, PicoConsole* con, PicoCapture* cap) {
    const char* dir = getenv("OYK_UI_CAPTURE_DIR");
    if (!dir || !dir[0]) return;
    cap->len = 0;
    cap->buf[0] = '\0';
    con->render();
    char path[512];
    sprintf(path, "%s/pico_%s.ansi", dir, name);
    FILE* f = fopen(path, "wb");
    if (f) {
        fwrite(cap->buf, 1, cap->len, f);
        fclose(f);
    }
}

static void pico_ui_local_cb(oyk_u32 sid, int ev, const oyk_u8* data, size_t len, const char* r, void* ctx) {
    PicoConsole* con = static_cast<PicoConsole*>(ctx);
    if (con) con->on_local_term_event(sid, ev, data, len, r);
}

static void test_pico_ui_flows_and_captures() {
    pico_board_set_sim_profile("pico2_w");
    pico_psram_set_sim_available(0, 0, NULL);
    pico_psram_init_and_test();
    pico_fs_init(1, 0);

    OykConfig* cfg = new OykConfig();
    oyk_config_init_default(cfg);
    oyk_parse_callsign(OYK_FIXTURE_LOCAL_NODE, &cfg->callsign);
    strcpy(cfg->source_path, "node.cfg");
    strcpy(cfg->bbs_files_path, OYK_FIXTURE_FILES_DIR);
    cfg->peer_count = 1;
    strcpy(cfg->peers[0].id, "remote0");
    strcpy(cfg->peers[0].callsign, OYK_FIXTURE_REMOTE_NODE);
    strcpy(cfg->peers[0].description, "Remote Packet Node");
    strcpy(cfg->peers[0].interface_id, "axudp0");
    strcpy(cfg->peers[0].host, "12.34.56.78");
    cfg->peers[0].port = 10093;
    cfg->peers[0].allow_inbound = 1;
    cfg->peers[0].allow_outbound = 1;

    OykPortableNode* node = new OykPortableNode();
    PicoNetBridge* net = new PicoNetBridge();
    char err[96];
    assert(node->init(cfg, PicoNetBridge::tx_callback_trampoline, net, err, sizeof(err)) == 1);
    net->init(node, NULL, 1);

    PicoCapture* cap = new PicoCapture();
    cap->len = 0; cap->buf[0] = '\0';
    PicoConsole* con = new PicoConsole();
    con->init(node, net, pico_cap_tx, cap);
    node->set_local_event_callback(pico_ui_local_cb, con);
    con->tick(500UL);
    con->on_usb_connect();
    const char* da_x256 = "\033[>41;354;0c";
    con->feed_input(reinterpret_cast<const oyk_u8*>(da_x256), strlen(da_x256));

    /* Connect an inbound AXUDP peer to populate Active Connections, Heard, and Auto-Learned */
    OykFrame sabm;
    memset(&sabm, 0, sizeof(sabm));
    sabm.dst = cfg->callsign;
    assert(oyk_parse_callsign(OYK_FIXTURE_REMOTE_TERM, &sabm.src) == 1);
    sabm.is_command = 1;
    sabm.control = 0x3FU;
    node->on_rx_frame(0, &sabm, 0x0A000005UL, 10093U, 0);
    assert(node->total_active_connections() == 1);
    assert(node->auto_learned_peer_count() == 1);

    /* 1. Main Console */
    cap->len = 0; cap->buf[0] = '\0';
    con->render();
    assert(strstr(cap->buf, OYK_FIXTURE_REMOTE_TERM) != NULL);
    assert(strstr(cap->buf, "Node Activity Log") != NULL);
    pico_save_capture("main", con, cap);

    /* 1b. Drop-down Node Menu (Ctrl-N / Esc) */
    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x0e"), 1);
    assert(con->view_mode() == PICO_VIEW_MENU);
    pico_save_capture("menu", con, cap);
    con->feed_input(reinterpret_cast<const oyk_u8*>("x"), 1);
    assert(con->view_mode() == PICO_VIEW_CONSOLE);

    /* 2. Consolidated Kick / Ban Users: Existing Bans -> Kick -> Ban + modal preemption */
    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x0e" "b"), 2);
    assert(con->prompt_kind() == PICO_PROMPT_BANS);
    assert(strstr(cap->buf, "Existing Bans") != NULL);
    pico_save_capture("bans", con, cap);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x0e\t"), 2);
    assert(con->prompt_kind() == PICO_PROMPT_BANS);

    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("k"), 1);
    assert(con->prompt_kind() == PICO_PROMPT_KICK);
    assert(strstr(cap->buf, "Kick Connected User") != NULL);
    assert(strstr(cap->buf, OYK_FIXTURE_REMOTE_TERM) != NULL);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\033[B"), 3); /* Down copies R3MOTE (no SSID) */
    assert(strstr(cap->buf, OYK_FIXTURE_REMOTE_BASE) != NULL);
    pico_save_capture("kick", con, cap);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\r"), 1);
    assert(node->total_active_connections() == 0);
    assert(con->prompt_kind() == PICO_PROMPT_BANS);

    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("b"), 1);
    assert(con->prompt_kind() == PICO_PROMPT_BAN_CALL);
    assert(strstr(cap->buf, "Ban Callsign") != NULL);
    pico_save_capture("ban", con, cap);
    con->feed_input(reinterpret_cast<const oyk_u8*>("R3MOTE-9\r"), 9);
    assert(node->ban_count() >= 1);
    assert(con->prompt_kind() == PICO_PROMPT_BANS);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x1b"), 1);
    con->tick(700UL);
    assert(con->prompt_kind() == PICO_PROMPT_NONE);

    /* 4. Settings (All 8 Canonical Tabs) + modal preemption */
    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x0e" "s"), 2);
    assert(con->view_mode() == PICO_VIEW_SETTINGS && con->settings_tab() == 0);
    assert(strstr(cap->buf, "Node Settings") != NULL);
    assert(strstr(cap->buf, " Node ") != NULL);
    assert(strstr(cap->buf, "8:Thm") != NULL);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x0e\033[21~\033[20~"), 11);
    assert(con->view_mode() == PICO_VIEW_SETTINGS);
    pico_save_capture("settings", con, cap);

    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("2"), 1);
    assert(con->settings_tab() == 1);
    pico_save_capture("settings_bbs", con, cap);

    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("3"), 1);
    assert(con->settings_tab() == 2);
    pico_save_capture("settings_chat", con, cap);

    /* 5. Settings Ifaces & Add Interface Wizard (Steps 1..4) */
    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("4"), 1);
    assert(con->settings_tab() == 3);
    pico_save_capture("settings_ifaces", con, cap);

    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("n"), 1);
    assert(strstr(cap->buf, "Add Interface") != NULL);
    pico_save_capture("add_iface_1", con, cap);

    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("1\r"), 2);
    assert(strstr(cap->buf, "Add Interface") != NULL);
    pico_save_capture("add_iface_2", con, cap);

    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("\r"), 1);
    assert(strstr(cap->buf, "Add Interface") != NULL);
    assert(strstr(cap->buf, "Same-Iface Fwd") != NULL);
    pico_save_capture("add_iface_3", con, cap);

    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("\r"), 1);
    assert(strstr(cap->buf, "Add Interface") != NULL);
    pico_save_capture("add_iface_4", con, cap);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x1b"), 1);
    con->tick(900UL);

    /* 6. Edit Interface modal */
    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("e"), 1);
    assert(strstr(cap->buf, "Edit Interface") != NULL);
    assert(strstr(cap->buf, "Same-Iface Fwd") != NULL);
    pico_save_capture("edit_iface", con, cap);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x1b"), 1);
    con->tick(1100UL);

    /* 7. Peers Tab */
    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("5"), 1);
    assert(con->settings_tab() == 4);
    assert(strstr(cap->buf, OYK_FIXTURE_REMOTE_NODE) != NULL);
    pico_save_capture("peers", con, cap);

    /* 8. Edit Peer Modal */
    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("e"), 1);
    assert(strstr(cap->buf, "Edit Peer") != NULL);
    assert(strstr(cap->buf, "Allow Inbound") != NULL);
    assert(strstr(cap->buf, "Allow Outbound") != NULL);
    pico_save_capture("edit_peer", con, cap);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x1b"), 1);
    con->tick(1300UL);

    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("6"), 1);
    assert(con->settings_tab() == 5);
    pico_save_capture("settings_rig", con, cap);

    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("7"), 1);
    assert(con->settings_tab() == 6);
    pico_save_capture("settings_printer", con, cap);

    /* 8b. Settings Tab 8 Theme & whole-screen live preview (dark -> light -> Esc revert) */
    OykThemeConfig dt_pal, lt_pal;
    oyk_theme_init_builtin(&dt_pal, 0);
    oyk_theme_init_builtin(&lt_pal, 1);
    char dark_menu_sgr[32], light_menu_sgr[32], dark_bdr_sgr[32], light_bdr_sgr[32];
    sprintf(dark_menu_sgr, "\033[38;5;%d;48;5;%dm",
            oyk_rgb_to_xterm256(dt_pal.colors[OYK_TR_BUTTON_FG]),
            oyk_rgb_to_xterm256(dt_pal.colors[OYK_TR_BUTTON_BG]));
    sprintf(light_menu_sgr, "\033[38;5;%d;48;5;%dm",
            oyk_rgb_to_xterm256(lt_pal.colors[OYK_TR_BUTTON_FG]),
            oyk_rgb_to_xterm256(lt_pal.colors[OYK_TR_BUTTON_BG]));
    sprintf(dark_bdr_sgr, "\033[38;5;%dm", oyk_rgb_to_xterm256(dt_pal.colors[OYK_TR_BORDER]));
    sprintf(light_bdr_sgr, "\033[38;5;%dm", oyk_rgb_to_xterm256(lt_pal.colors[OYK_TR_BORDER]));

    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("8"), 1);
    assert(con->settings_tab() == 7);
    assert(strstr(cap->buf, "Theme  :") != NULL);
    assert(strstr(cap->buf, dark_menu_sgr) != NULL);
    assert(strstr(cap->buf, dark_bdr_sgr) != NULL);
    pico_save_capture("settings_theme", con, cap);

    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x1b[C"), 3); /* dark -> light */
    assert(strstr(cap->buf, "Previewing 'light'") != NULL);
    assert(strstr(cap->buf, light_menu_sgr) != NULL);
    assert(strstr(cap->buf, light_bdr_sgr) != NULL);
    assert(strstr(cap->buf, dark_menu_sgr) == NULL);

    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x1b"), 1);
    con->tick(1700UL);
    assert(con->view_mode() == PICO_VIEW_CONSOLE);
    assert(strstr(cap->buf, dark_menu_sgr) != NULL); /* reverted cleanly to dark */
    assert(strstr(cap->buf, dark_bdr_sgr) != NULL);

    /* 8b2. Local Terminal: Ctrl+A B BBS, Help overlay, EOL cycle, and CHAT / passthrough */
    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("\t\x01" "b"), 3);
    assert(con->view_mode() == PICO_VIEW_LOCAL_TERM);
    assert(strstr(cap->buf, "F9:Console") != NULL);
    assert(strstr(cap->buf, "Echo:ON | CR") != NULL);
    assert(strstr(cap->buf, "Ctrl-A Z:Help") != NULL);
    assert(strstr(cap->buf, "Packet BBS") != NULL);
    assert(strstr(cap->buf, "de " OYK_FIXTURE_LOCAL_BBS) != NULL);
    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("?\r"), 2);
    pico_save_capture("terminal", con, cap);
    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x01" "z"), 2);
    assert(strstr(cap->buf, "Terminal Hotkey Help") != NULL);
    pico_save_capture("terminal_help", con, cap);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x0e\t\033[20~"), 7); /* Preempted by Help overlay */
    assert(con->view_mode() == PICO_VIEW_LOCAL_TERM);
    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("e"), 1);
    assert(strstr(cap->buf, "| CR*") != NULL);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x01" "e"), 2);
    assert(strstr(cap->buf, "| LF*") != NULL);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x01" "e"), 2);
    assert(strstr(cap->buf, "| CRLF*") != NULL);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x01" "e"), 2);
    assert(strstr(cap->buf, "| CR") != NULL);
    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x01" "t"), 2);
    assert(strstr(cap->buf, "Chat") != NULL);
    con->feed_input(reinterpret_cast<const oyk_u8*>("/h\r"), 3);
    assert(strstr(cap->buf, "Chat Commands:") != NULL);
    con->feed_input(reinterpret_cast<const oyk_u8*>("/u\r"), 3);
    assert(strstr(cap->buf, "Chat Users:") != NULL);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x1b"), 1);
    con->tick(1900UL);
    assert(con->view_mode() == PICO_VIEW_CONSOLE);

    /* 8b3. Files Area Manager & YAPP Upload / Download captures */
    {
        char orig_cwd[256];
        orig_cwd[0] = '\0';
        const char* cap_dir = getenv("OYK_UI_CAPTURE_DIR");
        char abs_cap[512];
        abs_cap[0] = '\0';
#ifndef _WIN32
        if (getcwd(orig_cwd, sizeof(orig_cwd)) == NULL) orig_cwd[0] = '\0';
        if (cap_dir && cap_dir[0] && cap_dir[0] != '/' && orig_cwd[0]) {
            snprintf(abs_cap, sizeof(abs_cap), "%s/%s", orig_cwd, cap_dir);
            setenv("OYK_UI_CAPTURE_DIR", abs_cap, 1);
        }
        mkdir("/tmp/oyk_pico_fm", 0755);
        mkdir("/tmp/oyk_pico_fm/incoming", 0755);
        mkdir("/tmp/oyk_pico_fm/incoming/" OYK_FIXTURE_INC_SUBDIR, 0755);
        mkdir("/tmp/oyk_pico_fm/files", 0755);
        mkdir("/tmp/oyk_pico_fm/files/bulletins", 0755);
        if (FILE* sf = fopen("/tmp/oyk_pico_fm/incoming/" OYK_FIXTURE_INC_SUBDIR "/fieldday.txt", "wb")) {
            fputs("Field Day Log 2026\n", sf); fclose(sf);
        }
        if (FILE* sf = fopen("/tmp/oyk_pico_fm/files/bulletins/welcome.txt", "wb")) {
            fputs("Welcome to OYK NODE BBS\n", sf); fclose(sf);
        }
        assert(chdir("/tmp/oyk_pico_fm") == 0);
#endif
        cap->len = 0; cap->buf[0] = '\0';
        con->feed_input(reinterpret_cast<const oyk_u8*>("\x0e" "f"), 2);
        assert(con->view_mode() == PICO_VIEW_FILES);
        assert(strstr(cap->buf, OYK_FIXTURE_INC_SUBDIR) != NULL);
        assert(strstr(cap->buf, "bulletins") != NULL);
        assert(strstr(cap->buf, "<UP>") == NULL);
        pico_save_capture("files", con, cap);
        cap->len = 0; cap->buf[0] = '\0';
        con->feed_input(reinterpret_cast<const oyk_u8*>("\r"), 1);
        assert(strstr(cap->buf, "<UP>") != NULL);
        assert(strstr(cap->buf, "fieldday.txt") != NULL);
        con->feed_input(reinterpret_cast<const oyk_u8*>("\x7f"), 1);
        con->feed_input(reinterpret_cast<const oyk_u8*>("\x1b"), 1);
        con->tick(2100UL);
        assert(con->view_mode() == PICO_VIEW_CONSOLE);

        /* YAPP Upload -> Download progress captures via Local Terminal */
        con->feed_input(reinterpret_cast<const oyk_u8*>("\t"), 1);
        cap->len = 0; cap->buf[0] = '\0';
        con->feed_input(reinterpret_cast<const oyk_u8*>("\x01" "s"), 2);
        assert(strstr(cap->buf, "YAPP Upload") != NULL);
        pico_save_capture("yapp_upload", con, cap);
        cap->len = 0; cap->buf[0] = '\0';
        con->feed_input(reinterpret_cast<const oyk_u8*>("\r\033[B\r"), 5);
        assert(strstr(cap->buf, "YAPP Download") != NULL);
        pico_save_capture("yapp_download", con, cap);
        con->feed_input(reinterpret_cast<const oyk_u8*>("\x1b\x1b"), 2);
        con->tick(2300UL);
        assert(con->view_mode() == PICO_VIEW_CONSOLE);
#ifndef _WIN32
        if (orig_cwd[0]) assert(chdir(orig_cwd) == 0);
        if (abs_cap[0]) setenv("OYK_UI_CAPTURE_DIR", cap_dir, 1);
#endif
    }

    /* 8b2. Help menu switching & Terminal Hotkey Help / About OYK-Node modals */
    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x0e\033[C"), 4);
    assert(con->view_mode() == PICO_VIEW_MENU);
    assert(strstr(cap->buf, "Terminal Hotkey Help") != NULL);
    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("\033[D"), 3);
    assert(con->view_mode() == PICO_VIEW_MENU);
    assert(strstr(cap->buf, "Allow Incoming Connections") != NULL);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x1b\x1b"), 2);
    assert(con->view_mode() == PICO_VIEW_CONSOLE);

    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x1bhh"), 3);
    assert(strstr(cap->buf, "Terminal Hotkey Help") != NULL);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x1b\x1b"), 2);
    assert(con->view_mode() == PICO_VIEW_CONSOLE);

    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x1bh?"), 3);
    assert(con->view_mode() == PICO_VIEW_ABOUT);
    pico_save_capture("about", con, cap);
    con->feed_input(reinterpret_cast<const oyk_u8*>("q"), 1);
    assert(con->view_mode() == PICO_VIEW_CONSOLE);

    /* 8c. Mouse & dynamic CPR size verification: VT100 must NOT enable mouse, emits \033[6n probe,
     * SGR left click + wheel + X10 right-click navigate menus, [X] closes Settings, CPR resizes display. */
    {
        PicoConsole* vt_con = new PicoConsole;
        PicoCapture* vt_cap = new PicoCapture;
        vt_con->init(node, net, pico_cap_tx, vt_cap);
        vt_con->on_usb_connect();
        assert(strstr(vt_cap->buf, "\033[?1000h") == NULL);
        assert(strstr(vt_cap->buf, "\033[6n") != NULL);
        delete vt_cap;
        delete vt_con;
    }
    con->feed_input(reinterpret_cast<const oyk_u8*>("\033[<0;4;1M"), 9); /* Click ' Node ' */
    assert(con->view_mode() == PICO_VIEW_MENU);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\033[<65;8;5M"), 10); /* Wheel down */
    assert(con->view_mode() == PICO_VIEW_MENU);
    const unsigned char x10_rclick[6] = { 0x1B, '[', 'M', 32 + 2, 32 + 8, 32 + 5 };
    con->feed_input(x10_rclick, 6);
    assert(con->view_mode() == PICO_VIEW_CONSOLE);

    /* Open Settings, verify X close button rendered, and close via SGR click on close button (row 3, col 74 1-based) */
    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x0e" "s"), 2);
    assert(con->view_mode() == PICO_VIEW_SETTINGS);
    assert(strstr(cap->buf, " X ") != NULL);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\033[<0;74;3M"), 10);
    assert(con->view_mode() == PICO_VIEW_CONSOLE);

    /* Verify dynamic CPR terminal size probe response scales to 120x36 and back to 80x25 */
    con->feed_input(reinterpret_cast<const oyk_u8*>("\033[36;120R"), 9);
    assert(con->term_rows() == 36 && con->term_cols() == 120);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\033[25;80R"), 8);
    assert(con->term_rows() == 25 && con->term_cols() == 80);

    /* 9. Auto-Learned Peers BOOTSEL modal */
    cap->len = 0; cap->buf[0] = '\0';
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x0e" "u"), 2);
    assert(con->view_mode() == PICO_VIEW_BOOTLOADER);
    assert(strstr(cap->buf, "Auto-Learned Peers") != NULL);
    pico_save_capture("exit", con, cap);
    con->feed_input(reinterpret_cast<const oyk_u8*>("d"), 1);
    assert(strstr(cap->buf, "\033[?1006l\033[?1000l") != NULL);
    con->tick(2300UL);

    delete cap;
    delete con;
    delete net;
    delete node;
    delete cfg;
    printf("[PASS] test_pico_ui_flows_and_captures\n");
}

static void picocalc_save_capture(const char* name, PicoConsole* con, PicoCalcConsole* pcalc) {
    con->render();
    pcalc->flush();
    const char* dir = getenv("OYK_UI_CAPTURE_DIR");
    if (!dir || !dir[0]) return;
    char path[512];
    sprintf(path, "%s/picocalc_%s.bmp", dir, name);
    assert(pcalc->lcd()->save_bmp(path) == 1);
}

static void test_picocalc_profiles_kbd_battery_audio_and_fonts() {
    pico_board_set_sim_profile("picocalc_pico");
    assert(pico_current_board_profile()->has_picocalc_hw == 1);
    assert(pico_uart_info(0) != NULL);
    assert(pico_uart_info(1) == NULL); /* GP4..GP7 reserved for PSRAM + I2C1 */

    pico_radio_init(NULL, 0);
    assert(pico_radio_state()->supported == 0 && pico_radio_state()->module_present == 0);

    pico_board_set_sim_profile("picocalc_pico2_w");
    pico_psram_set_sim_available(1, 8UL * 1024UL * 1024UL, "Carrier SPI PSRAM (8 MB GP20)");
    assert(pico_psram_init_and_test() == 1);

    PicoCalcKbd kbd;
    kbd.init();
    kbd.sim_set_battery(77);
    assert(kbd.battery_percent() == 77);

    /* Alt+Up increases LCD backlight, Alt+Left decreases keyboard backlight */
    const oyk_u8 init_bkl = kbd.lcd_backlight();
    kbd.sim_push_event(PICOCALC_KEY_PRESSED, PICOCALC_MOD_ALT);
    kbd.sim_push_event(PICOCALC_KEY_PRESSED, PICOCALC_KEY_UP);
    kbd.sim_push_event(PICOCALC_KEY_RELEASED, PICOCALC_MOD_ALT);
    oyk_u8 vt_out[32];
    int act = PICOCALC_ACT_NONE;
    assert(kbd.poll_vt100(100UL, vt_out, sizeof(vt_out), &act) == 0);
    assert(kbd.lcd_backlight() > init_bkl);

    /* Up arrow + F10 + Ctrl+A translation */
    kbd.sim_push_event(PICOCALC_KEY_PRESSED, PICOCALC_KEY_UP);
    kbd.sim_push_event(PICOCALC_KEY_PRESSED, PICOCALC_KEY_F10);
    kbd.sim_push_event(PICOCALC_KEY_PRESSED, PICOCALC_MOD_CTRL);
    kbd.sim_push_event(PICOCALC_KEY_PRESSED, 'a');
    kbd.sim_push_event(PICOCALC_KEY_RELEASED, PICOCALC_MOD_CTRL);
    size_t n = kbd.poll_vt100(200UL, vt_out, sizeof(vt_out), &act);
    assert(n == 9 && memcmp(vt_out, "\033[A\033[21~\x01", 9) == 0);

    /* Standalone PicoCalcConsole: 4x8 (80x40) <-> 6x10 (53x32 zoomed + pan) + BEL PWM audio */
    PicoCalcConsole* pc = new PicoCalcConsole();
    pc->init(NULL);
    assert(pc->vt()->cols == 80 && pc->vt()->rows == 40);
    assert(pc->vt()->font->width == 4 && pc->vt()->font->height == 8);
    assert(pc->audio()->bel_count() == 0);
    oyk_vt100_write(pc->vt(), "\007", 1);
    assert(pc->audio()->bel_count() == 1);
    assert(pc->audio()->bel_active() == 1);
    pc->poll_tick(500UL);
    assert(pc->audio()->bel_active() == 0);

    /* Toggle to 6x10 zoomed mode (53x32 viewport over 80x32 virtual screen) + pan */
    pc->toggle_font();
    assert(pc->zoomed_6x10() == 1);
    assert(pc->vt()->font->width == 6 && pc->vt()->font->height == 10);
    assert(pc->vt()->view_cols == 53 && pc->vt()->view_rows == 32 && pc->pan_col() == 0);
    pc->pan_horizontal(10);
    assert(pc->pan_col() == 10 && pc->vt()->pan_col == 10);
    pc->toggle_font();
    assert(pc->zoomed_6x10() == 0 && pc->vt()->cols == 80 && pc->vt()->rows == 40);

    delete pc;
    pico_board_set_sim_profile("pico2_w");
    printf("[PASS] test_picocalc_profiles_kbd_battery_audio_and_fonts\n");
}

static void test_picocalc_ui_flows_and_captures() {
    pico_board_set_sim_profile("picocalc_pico2_w");
    pico_psram_set_sim_available(1, 8UL * 1024UL * 1024UL, "Carrier SPI PSRAM (8 MB GP20)");
    pico_psram_init_and_test();
    pico_fs_init(1, 0);

    OykConfig* cfg = new OykConfig();
    oyk_config_init_default(cfg);
    oyk_parse_callsign(OYK_FIXTURE_LOCAL_NODE, &cfg->callsign);
    strcpy(cfg->source_path, "node.cfg");
    strcpy(cfg->bbs_files_path, OYK_FIXTURE_FILES_DIR);
    cfg->iface_count = 3;
    memset(&cfg->ifaces[0], 0, sizeof(cfg->ifaces[0]));
    strcpy(cfg->ifaces[0].id, "axudp0"); strcpy(cfg->ifaces[0].type, "axudp");
    strcpy(cfg->ifaces[0].host, "0.0.0.0"); cfg->ifaces[0].port = 10093;
    memset(&cfg->ifaces[1], 0, sizeof(cfg->ifaces[1]));
    strcpy(cfg->ifaces[1].id, "ppp0"); strcpy(cfg->ifaces[1].type, "ppp");
    strcpy(cfg->ifaces[1].device, "ser0"); strcpy(cfg->ifaces[1].host, "10.44.0.1");
    cfg->ifaces[1].port = 10093; cfg->ifaces[1].baud = 115200UL;
    memset(&cfg->ifaces[2], 0, sizeof(cfg->ifaces[2]));
    strcpy(cfg->ifaces[2].id, "bt0"); strcpy(cfg->ifaces[2].type, "kiss-bt");

    cfg->peer_count = 1;
    strcpy(cfg->peers[0].id, "remote0");
    strcpy(cfg->peers[0].callsign, OYK_FIXTURE_REMOTE_NODE);
    strcpy(cfg->peers[0].description, "Remote Packet Node");
    strcpy(cfg->peers[0].interface_id, "axudp0");
    strcpy(cfg->peers[0].host, "12.34.56.78");
    cfg->peers[0].port = 10093;
    cfg->peers[0].allow_inbound = 1;
    cfg->peers[0].allow_outbound = 1;

    OykPortableNode* node = new OykPortableNode();
    PicoNetBridge* net = new PicoNetBridge();
    char err[96];
    assert(node->init(cfg, PicoNetBridge::tx_callback_trampoline, net, err, sizeof(err)) == 1);
    net->init(node, NULL, 1);

    PicoConsole* con = new PicoConsole();
    PicoCalcConsole* pc = new PicoCalcConsole();
    con->init(node, net, PicoCalcConsole::tx_trampoline, pc);
    pc->init(con);
    pc->kbd()->sim_set_battery(88);
    con->set_battery_percent(88);
    node->set_local_event_callback(pico_ui_local_cb, con);
    con->tick(500UL);
    pc->connect_and_probe();
    assert(con->term_rows() == 40 && con->term_cols() == 80);

    OykFrame sabm;
    memset(&sabm, 0, sizeof(sabm));
    sabm.dst = cfg->callsign;
    assert(oyk_parse_callsign(OYK_FIXTURE_REMOTE_TERM, &sabm.src) == 1);
    sabm.is_command = 1;
    sabm.control = 0x3FU;
    node->on_rx_frame(0, &sabm, 0x0A000005UL, 10093U, 0);

    /* 1. Main Console + BAT:88% verification */
    picocalc_save_capture("main", con, pc);
    char banner_row[81];
    for (int c = 0; c < 80; ++c) banner_row[c] = static_cast<char>(oyk_vt100_cell_at(pc->vt(), 1, c)->glyph);
    banner_row[80] = '\0';
    assert(strstr(banner_row, "BAT:88%") != NULL);
    /* Framebuffer pixels must be populated across 320x320 screen */
    assert(pc->lcd()->sample_pixel(10U, 10U) != 0U || pc->lcd()->sample_pixel(2U, 2U) != 0U);

    /* Drive all canonical PicoCalc screens (7 Settings tabs without Printer).
     * Mouseless PicoCalc hardware MUST omit [X] close boxes on all popup modals. */
    con->feed_input(reinterpret_cast<const oyk_u8*>("sbfht?u"), 7);
    assert(con->view_mode() == PICO_VIEW_CONSOLE);

    con->feed_input(reinterpret_cast<const oyk_u8*>("\x0e"), 1);
    picocalc_save_capture("menu", con, pc);
    con->feed_input(reinterpret_cast<const oyk_u8*>("x"), 1);

    con->feed_input(reinterpret_cast<const oyk_u8*>("\x0e" "b"), 2);
    picocalc_save_capture("bans", con, pc);
    con->feed_input(reinterpret_cast<const oyk_u8*>("k\033[B"), 4);
    picocalc_save_capture("kick", con, pc);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\r"), 1);

    con->feed_input(reinterpret_cast<const oyk_u8*>("b"), 1);
    picocalc_save_capture("ban", con, pc);
    con->feed_input(reinterpret_cast<const oyk_u8*>("R3MOTE-9\r\x1b"), 10);
    con->tick(700UL);

    con->feed_input(reinterpret_cast<const oyk_u8*>("\x0e" "s"), 2);
    picocalc_save_capture("settings", con, pc);
    for (int r = 0; r < 25; ++r) {
        char vrow[81];
        for (int c = 0; c < 80; ++c) vrow[c] = static_cast<char>(oyk_vt100_cell_at(pc->vt(), r, c)->glyph);
        vrow[80] = '\0';
        assert(strstr(vrow, "[X]") == NULL);
    }
    con->feed_input(reinterpret_cast<const oyk_u8*>("2"), 1);
    picocalc_save_capture("settings_bbs", con, pc);
    con->feed_input(reinterpret_cast<const oyk_u8*>("3"), 1);
    picocalc_save_capture("settings_chat", con, pc);
    con->feed_input(reinterpret_cast<const oyk_u8*>("4"), 1);
    picocalc_save_capture("settings_ifaces", con, pc);

    con->feed_input(reinterpret_cast<const oyk_u8*>("n"), 1);
    picocalc_save_capture("add_iface_1", con, pc);
    con->feed_input(reinterpret_cast<const oyk_u8*>("1\r"), 2);
    picocalc_save_capture("add_iface_2", con, pc);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\r"), 1);
    picocalc_save_capture("add_iface_3", con, pc);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\r"), 1);
    picocalc_save_capture("add_iface_4", con, pc);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x1b"), 1);
    con->tick(900UL);

    con->feed_input(reinterpret_cast<const oyk_u8*>("e"), 1);
    picocalc_save_capture("edit_iface", con, pc);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x1b"), 1);
    con->tick(1100UL);

    con->feed_input(reinterpret_cast<const oyk_u8*>("5"), 1);
    picocalc_save_capture("peers", con, pc);
    con->feed_input(reinterpret_cast<const oyk_u8*>("e"), 1);
    picocalc_save_capture("edit_peer", con, pc);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x1b"), 1);
    con->tick(1300UL);

    con->feed_input(reinterpret_cast<const oyk_u8*>("6"), 1);
    picocalc_save_capture("settings_rig", con, pc);
    /* PicoCalc omits Printer tab (7 tabs -> Tab 7 key selects index 6 Theme) */
    assert(oyk_gui_settings_tab_count_ex(0) == 7);
    con->feed_input(reinterpret_cast<const oyk_u8*>("7"), 1);
    assert(con->settings_tab() == 6);
    picocalc_save_capture("settings_theme", con, pc);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x1b"), 1);
    con->tick(1500UL);

    con->feed_input(reinterpret_cast<const oyk_u8*>("\t\x01" "b"), 3);
    con->feed_input(reinterpret_cast<const oyk_u8*>("?\r"), 2);
    picocalc_save_capture("terminal", con, pc);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x01" "z"), 2);
    picocalc_save_capture("terminal_help", con, pc);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x1b\x1b"), 2);
    con->tick(1900UL);

    {
        char orig_cwd[256];
        orig_cwd[0] = '\0';
        const char* cap_dir = getenv("OYK_UI_CAPTURE_DIR");
        char abs_cap[512];
        abs_cap[0] = '\0';
#ifndef _WIN32
        if (getcwd(orig_cwd, sizeof(orig_cwd)) == NULL) orig_cwd[0] = '\0';
        if (cap_dir && cap_dir[0] && cap_dir[0] != '/' && orig_cwd[0]) {
            snprintf(abs_cap, sizeof(abs_cap), "%s/%s", orig_cwd, cap_dir);
            setenv("OYK_UI_CAPTURE_DIR", abs_cap, 1);
        }
        mkdir("/tmp/oyk_pico_fm", 0755);
        mkdir("/tmp/oyk_pico_fm/incoming", 0755);
        mkdir("/tmp/oyk_pico_fm/incoming/" OYK_FIXTURE_INC_SUBDIR, 0755);
        mkdir("/tmp/oyk_pico_fm/files", 0755);
        mkdir("/tmp/oyk_pico_fm/files/bulletins", 0755);
        if (FILE* sf = fopen("/tmp/oyk_pico_fm/incoming/" OYK_FIXTURE_INC_SUBDIR "/fieldday.txt", "wb")) {
            fputs("Field Day Log 2026\n", sf); fclose(sf);
        }
        if (FILE* sf = fopen("/tmp/oyk_pico_fm/files/bulletins/welcome.txt", "wb")) {
            fputs("Welcome to OYK NODE BBS\n", sf); fclose(sf);
        }
        assert(chdir("/tmp/oyk_pico_fm") == 0);
#endif
        con->feed_input(reinterpret_cast<const oyk_u8*>("\x0e" "f"), 2);
        picocalc_save_capture("files", con, pc);
        con->feed_input(reinterpret_cast<const oyk_u8*>("\x1b"), 1);
        con->tick(2100UL);

        con->feed_input(reinterpret_cast<const oyk_u8*>("\t\x01" "s"), 3);
        picocalc_save_capture("yapp_upload", con, pc);
        con->feed_input(reinterpret_cast<const oyk_u8*>("\r\033[B\r"), 5);
        picocalc_save_capture("yapp_download", con, pc);
        con->feed_input(reinterpret_cast<const oyk_u8*>("\x1b\x1b"), 2);
        con->tick(2300UL);
#ifndef _WIN32
        if (orig_cwd[0]) assert(chdir(orig_cwd) == 0);
        if (abs_cap[0]) setenv("OYK_UI_CAPTURE_DIR", cap_dir, 1);
#endif
    }

    con->feed_input(reinterpret_cast<const oyk_u8*>("\x1bh?"), 3);
    picocalc_save_capture("about", con, pc);
    con->feed_input(reinterpret_cast<const oyk_u8*>("q"), 1);

    con->feed_input(reinterpret_cast<const oyk_u8*>("\x0e" "u"), 2);
    picocalc_save_capture("exit", con, pc);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x1b"), 1);

    delete pc;
    delete con;
    delete net;
    delete node;
    delete cfg;
    pico_board_set_sim_profile("pico2_w");
    printf("[PASS] test_picocalc_ui_flows_and_captures\n");
}

static oyk_u8 s_cap_tx_bytes[1024];
static size_t s_cap_tx_len = 0U;
static void test_uart_capture_hook(int port, const oyk_u8* data, size_t len, void* /*ctx*/) {
    if (port != 0 || !data || len == 0) return;
    size_t room = sizeof(s_cap_tx_bytes) - s_cap_tx_len;
    size_t cp = (len < room) ? len : room;
    if (cp > 0U) {
        memcpy(s_cap_tx_bytes + s_cap_tx_len, data, cp);
        s_cap_tx_len += cp;
    }
}

static size_t s_ppp_cap_len = 0U;
static oyk_u8 s_ppp_cap_buf[256];
static size_t test_ppp_cap_tx(const oyk_u8* data, size_t len, void* /*ctx*/) {
    size_t room = sizeof(s_ppp_cap_buf) - s_ppp_cap_len;
    size_t cp = (len < room) ? len : room;
    if (cp > 0U) {
        memcpy(s_ppp_cap_buf + s_ppp_cap_len, data, cp);
        s_ppp_cap_len += cp;
    }
    return len;
}

static void test_picoterm_serial_xonxoff_and_ppp_accm() {
    pico_board_set_sim_profile("picoterm_pico2_w");
    PicoUartConfig ucfg;
    ucfg.baudrate = 115200UL;
    ucfg.flow_control = static_cast<oyk_u8>(OYK_FLOW_XONXOFF);
    ucfg.role = PICO_ROLE_KISS_TNC;
    assert(pico_uart_init(0, &ucfg) == 1);

    pico_uart_set_sim_tx_hook(test_uart_capture_hook, NULL);
    s_cap_tx_len = 0U;

    /* Inject >= 384 bytes (75% of 512) -> must emit XOFF (0x13) */
    oyk_u8 fill[400];
    memset(fill, 'A', sizeof(fill));
    pico_uart_sim_inject_rx(0, fill, sizeof(fill));
    assert(s_cap_tx_len >= 1U && memchr(s_cap_tx_bytes, 0x13, s_cap_tx_len) != NULL);

    /* Drain below 128 bytes (25% of 512) -> must emit XON (0x11) */
    s_cap_tx_len = 0U;
    oyk_u8 drain[320];
    assert(pico_uart_read(0, drain, sizeof(drain)) == sizeof(drain));
    assert(s_cap_tx_len >= 1U && memchr(s_cap_tx_bytes, 0x11, s_cap_tx_len) != NULL);

    /* Peer sends XOFF (0x13) -> pauses TX until XON (0x11) or 5s timeout */
    const oyk_u8 xoff = 0x13U;
    const oyk_u8 xon = 0x11U;
    pico_uart_sim_inject_rx(0, &xoff, 1U);
    assert(pico_uart_sim_tx_paused(0) == 1);
    s_cap_tx_len = 0U;
    const oyk_u8 msg[3] = {'O', 'Y', 'K'};
    assert(pico_uart_write(0, msg, 3U) == 0U);
    assert(s_cap_tx_len == 0U);
    pico_uart_sim_inject_rx(0, &xon, 1U);
    assert(pico_uart_sim_tx_paused(0) == 0);
    assert(pico_uart_write(0, msg, 3U) == 3U && s_cap_tx_len == 3U);

    /* 5s safety auto-resume if peer XON lost */
    pico_uart_sim_inject_rx(0, &xoff, 1U);
    assert(pico_uart_sim_tx_paused(0) == 1);
    pico_uart_sim_advance_ms(5001UL);
    assert(pico_uart_sim_tx_paused(0) == 0);

    pico_uart_set_sim_tx_hook(NULL, NULL);

    /* OykPppLink LCP ACCM 0x000A0000 for software XON/XOFF */
    OykPppLink ppp;
    oyk_u32 lip = 0;
    assert(oyk_parse_ipv4("10.44.0.1", &lip) == 1);
    s_ppp_cap_len = 0U;
    ppp.init(lip, 0UL, 10093U, 0x12345678UL, test_ppp_cap_tx, NULL);
    ppp.set_xonxoff_accm(1);
    assert(ppp.xonxoff_accm() == 1);
    ppp.open(100UL);
    assert(s_ppp_cap_len > 12U);
    /* Unescape RFC 1662 async HDLC frame (LCP sends under default 0xFFFFFFFF ACCM) */
    oyk_u8 raw_lcp[256];
    size_t raw_lcp_len = 0U;
    int esc = 0;
    for (size_t i = 0; i < s_ppp_cap_len && raw_lcp_len < sizeof(raw_lcp); ++i) {
        oyk_u8 b = s_ppp_cap_buf[i];
        if (b == 0x7EU) {
            esc = 0;
            continue;
        }
        if (b == 0x7DU) {
            esc = 1;
            continue;
        }
        if (esc) {
            b ^= 0x20U;
            esc = 0;
        }
        raw_lcp[raw_lcp_len++] = b;
    }
    /* LCP ConfReq embeds Option 2 Len 6 Data 00 0A 00 00 */
    int found_accm = 0;
    for (size_t i = 0; i + 6 <= raw_lcp_len; ++i) {
        if (raw_lcp[i] == 0x02U && raw_lcp[i + 1] == 0x06U &&
            raw_lcp[i + 2] == 0x00U && raw_lcp[i + 3] == 0x0AU &&
            raw_lcp[i + 4] == 0x00U && raw_lcp[i + 5] == 0x00U) {
            found_accm = 1;
            break;
        }
    }
    assert(found_accm == 1);
    printf("[PASS] test_picoterm_serial_xonxoff_and_ppp_accm\n");
}

static char s_input_notice[64];
static void test_input_notice_cb(const char* notice, void* /*ctx*/) {
    if (notice) {
        strncpy(s_input_notice, notice, sizeof(s_input_notice) - 1U);
        s_input_notice[sizeof(s_input_notice) - 1U] = '\0';
    }
}

static void test_picoterm_vga_and_input_subsystems() {
    pico_board_set_sim_profile("picoterm_pico_w");
    OykVt100* vt = new OykVt100();
    oyk_vt100_init(vt, oyk_vt_font_4x8(), 80, 25, NULL, NULL);
    oyk_vt100_write(vt, "OYK picoTerm VGA", 16U);

    PicoTermVga vga;
    vga.init(vt);
    assert(pico_picoterm_font_8x19_row('A', 8) != 0U);
    assert(vga.sys_clk_hz() == 125000000UL && vga.pixel_clk_hz() == 25000000UL);
    vga.set_clock_mode(1); /* USB-A on RP2040 -> 120 MHz */
    assert(vga.sys_clk_hz() == 120000000UL && vga.pixel_clk_hz() == 24996000UL);

    pico_board_set_sim_profile("picoterm_pico2_w");
    vga.set_clock_mode(1); /* USB-A on RP2350 -> 240 MHz */
    assert(vga.sys_clk_hz() == 240000000UL && vga.pixel_clk_hz() == 24996000UL);
    vga.set_clock_mode(0);
    assert(vga.sys_clk_hz() == 125000000UL);

    oyk_u8 row_a[80], row_b[80];
    vga.render_scanline(12, row_a);
    int non_zero = 0;
    for (int i = 0; i < 80; ++i) if (row_a[i] != 0U) ++non_zero;
    assert(non_zero > 0);
    vga.set_mouse_pos(300, 8, 1);
    vga.render_scanline(12, row_b);
    assert(memcmp(row_a, row_b, sizeof(row_a)) != 0);
    assert(vga.save_bmp("/tmp/oyk_test_pt_vga.bmp") == 1);
    {
        FILE* bf = fopen("/tmp/oyk_test_pt_vga.bmp", "rb");
        assert(bf != NULL);
        oyk_u8 hdr[26];
        assert(fread(hdr, 1, sizeof(hdr), bf) == sizeof(hdr));
        fclose(bf);
        assert(hdr[0] == 'B' && hdr[1] == 'M');
        oyk_u32 w = static_cast<oyk_u32>(hdr[18]) | (static_cast<oyk_u32>(hdr[19]) << 8);
        oyk_u32 h = static_cast<oyk_u32>(hdr[22]) | (static_cast<oyk_u32>(hdr[23]) << 8);
        assert(w == 640UL && h == 480UL);
    }
    remove("/tmp/oyk_test_pt_vga.bmp");

    /* Mutually exclusive Input auto-detection: PS/2 -> ADB -> USB-A -> USB-A standby */
    PicoTermInput inp;
    s_input_notice[0] = '\0';
    inp.init(&vga, test_input_notice_cb, NULL);

    /* All 3 present -> PS/2 wins cleanly and rejects ADB input */
    inp.sim_set_probe_presence(1, 1, 1);
    assert(inp.probe_and_select() == PICOTERM_INPUT_PS2);
    assert(inp.ps2_active() == 1 && inp.adb_active() == 0 && inp.usba_active() == 0);
    inp.sim_inject_adb_kbd(0x00U, 0xFFU); /* ADB 'a' ignored while PS/2 active */
    oyk_u8 kbuf[16];
    assert(inp.read_vt100(kbuf, sizeof(kbuf)) == 0U);
    inp.sim_inject_ps2_scancode(0x1CU); /* PS/2 Make 'a' */
    assert(inp.read_vt100(kbuf, sizeof(kbuf)) == 1U && kbuf[0] == 'a');

    /* ADB present (no PS/2) -> ADB active + clock 125 MHz */
    inp.sim_set_probe_presence(0, 1, 1);
    assert(inp.probe_and_select() == PICOTERM_INPUT_ADB);
    assert(inp.adb_active() == 1 && vga.usb_a_clock_mode() == 0);
    inp.sim_inject_adb_kbd(0x00U, 0xFFU);
    assert(inp.read_vt100(kbuf, sizeof(kbuf)) == 1U && kbuf[0] == 'a');

    /* None present -> USB-A standby */
    inp.sim_set_probe_presence(0, 0, 0);
    assert(inp.probe_and_select() == PICOTERM_INPUT_USBA);
    assert(inp.usba_active() == 1 && inp.usba_standby() == 1 && vga.usb_a_clock_mode() == 1);

    /* USB HID keyboard + mouse reports while USB-A active */
    const oyk_u8 hid_k[8] = {0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00}; /* HID 'b' */
    inp.on_usb_hid_kbd_report(hid_k);
    assert(inp.read_vt100(kbuf, sizeof(kbuf)) == 1U && kbuf[0] == 'b');
    inp.on_usb_hid_mouse_report(0x01U, 10, 12);

    /* SW1 physical debounce (<40ms) & mode cycle: Auto -> PS/2 -> USB-A -> ADB -> Auto */
    inp.sim_press_sw1(1000UL); /* PS/2 */
    assert(inp.active_mode() == PICOTERM_INPUT_PS2 && inp.auto_mode() == 0);
    inp.sim_press_sw1(1020UL); /* Bounced (<40ms): ignored */
    assert(inp.active_mode() == PICOTERM_INPUT_PS2);
    inp.sim_press_sw1(1060UL); /* USB-A */
    assert(inp.active_mode() == PICOTERM_INPUT_USBA);
    inp.sim_press_sw1(1120UL); /* ADB */
    assert(inp.active_mode() == PICOTERM_INPUT_ADB);
    inp.sim_press_sw1(1180UL); /* Back to Auto */
    assert(inp.auto_mode() == 1);
    assert(s_input_notice[0] != '\0');

    delete vt;
    pico_board_set_sim_profile("pico2_w");
    printf("[PASS] test_picoterm_vga_and_input_subsystems\n");
}

static int s_pt_resume_called = 0;
static void test_pt_resume_cb(void* /*ctx*/) {
    s_pt_resume_called++;
}

static void test_picoterm_dual_host_usb_and_passthru() {
    pico_board_set_sim_profile("picoterm_pico2_w");
    pico_usb_host_sim_reset();
    pico_usb_host_init();

    /* NCM16 wrap/unwrap round-trip */
    oyk_u8 eth_sample[60];
    memset(eth_sample, 0x5AU, sizeof(eth_sample));
    oyk_u8 ntb[128], unwrapped[128];
    size_t nlen = pico_usb_ncm16_wrap(eth_sample, sizeof(eth_sample), 7U, ntb, sizeof(ntb));
    assert(nlen == 28U + sizeof(eth_sample));
    size_t ulen = pico_usb_ncm16_unwrap(ntb, nlen, unwrapped, sizeof(unwrapped));
    assert(ulen == sizeof(eth_sample) && memcmp(eth_sample, unwrapped, sizeof(eth_sample)) == 0);

    /* Simultaneous MicroUSB CDC-Serial (usb0 PPP, usb1 KISS no flow warning) + CDC-NCM + USB-A HID */
    OykConfig* cfg = new OykConfig();
    oyk_config_init_default(cfg);
    oyk_parse_callsign("N0CALL-7", &cfg->callsign);
    cfg->iface_count = 3;
    memset(&cfg->ifaces[0], 0, sizeof(cfg->ifaces[0]));
    strcpy(cfg->ifaces[0].id, "usb0"); strcpy(cfg->ifaces[0].type, "usb-cdc-serial");
    strcpy(cfg->ifaces[0].device, "usb0"); strcpy(cfg->ifaces[0].host, "10.44.0.1");
    cfg->ifaces[0].port = 10093; cfg->ifaces[0].flow_control = static_cast<oyk_u8>(OYK_FLOW_XONXOFF);

    memset(&cfg->ifaces[1], 0, sizeof(cfg->ifaces[1]));
    strcpy(cfg->ifaces[1].id, "usb1"); strcpy(cfg->ifaces[1].type, "usb-cdc-serial");
    strcpy(cfg->ifaces[1].device, "usb1");
    cfg->ifaces[1].flow_control = static_cast<oyk_u8>(OYK_FLOW_XONXOFF);

    memset(&cfg->ifaces[2], 0, sizeof(cfg->ifaces[2]));
    strcpy(cfg->ifaces[2].id, "ucdc0"); strcpy(cfg->ifaces[2].type, "usb-cdc-net");
    strcpy(cfg->ifaces[2].host, "10.44.0.2"); cfg->ifaces[2].port = 10093;

    cfg->passthru.present = 1;
    cfg->passthru.autostart = 1;
    cfg->passthru.standalone = 1;
    cfg->passthru.flow = static_cast<oyk_u8>(OYK_FLOW_XONXOFF);

    pico_usb_host_set_usba_enabled(1);
    pico_usb_host_sim_set_usba_devices(1);
    pico_usb_host_sim_attach_cdc_serial(0, 1);
    pico_usb_host_sim_attach_cdc_serial(1, 1);
    pico_usb_host_sim_attach_cdc_net(1, 1);
    assert(pico_usb_host_usba_device_count() == 1);

    OykPortableNode* node = new OykPortableNode();
    PicoNetBridge* net = new PicoNetBridge();
    char err[96];
    assert(node->init(cfg, PicoNetBridge::tx_callback_trampoline, net, err, sizeof(err)) == 1);
    net->init(node, NULL, 0);
    assert(net->slot(2)->is_usb_cdc_net == 1 && net->slot(2)->active == 1);

    /* PPP LCP ConfReq sent on usb0 */
    oyk_u8 cdc_tx[128];
    assert(pico_usb_host_sim_pop_cdc_tx(0, cdc_tx, sizeof(cdc_tx)) > 0U);

    /* ARP request over NCM -> bridge replies over CDC-NCM */
    oyk_u8 arp_req[42];
    memset(arp_req, 0xFF, 6);
    arp_req[6]=0x10; arp_req[7]=0x20; arp_req[8]=0x30; arp_req[9]=0x40; arp_req[10]=0x50; arp_req[11]=0x60;
    arp_req[12]=0x08; arp_req[13]=0x06;
    arp_req[14]=0x00; arp_req[15]=0x01; arp_req[16]=0x08; arp_req[17]=0x00;
    arp_req[18]=6; arp_req[19]=4; arp_req[20]=0x00; arp_req[21]=0x01;
    memcpy(arp_req + 22, arp_req + 6, 6);
    arp_req[28]=10; arp_req[29]=44; arp_req[30]=0; arp_req[31]=1;
    memset(arp_req + 32, 0, 6);
    arp_req[38]=10; arp_req[39]=44; arp_req[40]=0; arp_req[41]=2;
    size_t ntb_req_len = pico_usb_ncm16_wrap(arp_req, sizeof(arp_req), 1U, ntb, sizeof(ntb));
    pico_usb_host_sim_feed_net_rx(ntb, ntb_req_len);
    net->poll(200UL);
    oyk_u8 ntb_rep[128], eth_rep[64];
    size_t ntb_rep_len = pico_usb_host_sim_pop_net_tx(ntb_rep, sizeof(ntb_rep));
    assert(ntb_rep_len > 28U);
    assert(pico_usb_ncm16_unwrap(ntb_rep, ntb_rep_len, eth_rep, sizeof(eth_rep)) == 42U);
    assert(eth_rep[20] == 0x00 && eth_rep[21] == 0x02); /* ARP Reply */

    /* VT100 Pass-Thru on picoTerm defaults to monochrome & deferred net resume */
    PicoConsole* con = new PicoConsole();
    PicoCapture* cap = new PicoCapture();
    cap->len = 0; cap->buf[0] = '\0';
    s_pt_resume_called = 0;
    con->set_standalone_resume_cb(test_pt_resume_cb, NULL, 1);
    con->init(node, net, pico_cap_tx, cap);
    con->maybe_autostart_passthru();
    assert(con->passthru_active() == 1);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x01" "s"), 2);
    assert(con->passthru().overlay() == OYK_PT_OVL_SETTINGS);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x1b\x01" "x"), 3);
    assert(con->passthru_active() == 0 && s_pt_resume_called == 1);

    delete cap;
    delete con;
    delete net;
    delete node;
    delete cfg;
    pico_usb_host_sim_reset();
    pico_board_set_sim_profile("pico2_w");
    printf("[PASS] test_picoterm_dual_host_usb_and_passthru\n");
}

static void write_json_utf8_char(FILE* f, unsigned int cp) {
    if (cp < 0x20U || cp == 0x7FU) cp = ' ';
    if (cp == '"') fputs("\\\"", f);
    else if (cp == '\\') fputs("\\\\", f);
    else if (cp < 0x80U) fputc(static_cast<int>(cp), f);
    else if (cp < 0x800U) {
        fputc(static_cast<int>(0xC0U | (cp >> 6)), f);
        fputc(static_cast<int>(0x80U | (cp & 0x3FU)), f);
    } else {
        fputc(static_cast<int>(0xE0U | (cp >> 12)), f);
        fputc(static_cast<int>(0x80U | ((cp >> 6) & 0x3FU)), f);
        fputc(static_cast<int>(0x80U | (cp & 0x3FU)), f);
    }
}

static void picoterm_save_capture(const char* name, PicoConsole* con, PicoTermConsole* pt) {
    con->render();
    pt->flush();
    const char* dir = getenv("OYK_UI_CAPTURE_DIR");
    if (!dir || !dir[0]) return;
    char path[512];
    sprintf(path, "%s/picoterm_%s.bmp", dir, name);
    assert(pt->vga()->save_bmp(path) == 1);

    sprintf(path, "%s/picoterm_%s.meta.json", dir, name);
    FILE* f = fopen(path, "wb");
    assert(f != NULL);
    fputs("{\"lines\":[\n", f);
    for (int r = 0; r < 25; ++r) {
        fputs("  \"", f);
        for (int c = 0; c < 80; ++c) {
            write_json_utf8_char(f, oyk_vt100_cell_at(pt->vt(), r, c)->glyph);
        }
        fputs(r + 1 < 25 ? "\",\n" : "\"\n", f);
    }
    fputs("]}\n", f);
    fclose(f);
}

static void test_picoterm_ui_flows_and_captures() {
    pico_board_set_sim_profile("picoterm_pico2_w");
    pico_psram_set_sim_available(0, 0UL, NULL);
    pico_fs_init(1, 0);

    OykConfig* cfg = new OykConfig();
    oyk_config_init_default(cfg);
    oyk_parse_callsign(OYK_FIXTURE_LOCAL_NODE, &cfg->callsign);
    strcpy(cfg->source_path, "node.cfg");
    strcpy(cfg->bbs_files_path, OYK_FIXTURE_FILES_DIR);
    cfg->iface_count = 3;
    memset(&cfg->ifaces[0], 0, sizeof(cfg->ifaces[0]));
    strcpy(cfg->ifaces[0].id, "axudp0"); strcpy(cfg->ifaces[0].type, "axudp");
    strcpy(cfg->ifaces[0].host, "0.0.0.0"); cfg->ifaces[0].port = 10093;
    memset(&cfg->ifaces[1], 0, sizeof(cfg->ifaces[1]));
    strcpy(cfg->ifaces[1].id, "ppp0"); strcpy(cfg->ifaces[1].type, "ppp");
    strcpy(cfg->ifaces[1].device, "ser0"); strcpy(cfg->ifaces[1].host, "10.44.0.1");
    cfg->ifaces[1].port = 10093; cfg->ifaces[1].baud = 115200UL;
    cfg->ifaces[1].flow_control = static_cast<oyk_u8>(OYK_FLOW_XONXOFF);
    memset(&cfg->ifaces[2], 0, sizeof(cfg->ifaces[2]));
    strcpy(cfg->ifaces[2].id, "bt0"); strcpy(cfg->ifaces[2].type, "kiss-bt");

    cfg->peer_count = 1;
    strcpy(cfg->peers[0].id, "remote0");
    strcpy(cfg->peers[0].callsign, OYK_FIXTURE_REMOTE_NODE);
    strcpy(cfg->peers[0].description, "Remote Packet Node");
    strcpy(cfg->peers[0].interface_id, "axudp0");
    strcpy(cfg->peers[0].host, "12.34.56.78");
    cfg->peers[0].port = 10093;
    cfg->peers[0].allow_inbound = 1;
    cfg->peers[0].allow_outbound = 1;

    OykPortableNode* node = new OykPortableNode();
    PicoNetBridge* net = new PicoNetBridge();
    char err[96];
    assert(node->init(cfg, PicoNetBridge::tx_callback_trampoline, net, err, sizeof(err)) == 1);
    net->init(node, NULL, 1);

    PicoConsole* con = new PicoConsole();
    PicoTermConsole* pt = new PicoTermConsole();
    con->init(node, net, PicoTermConsole::tx_trampoline, pt);
    pt->input()->sim_set_probe_presence(1, 0, 0);
    pt->init(con);
    node->set_local_event_callback(pico_ui_local_cb, con);
    con->tick(500UL);
    pt->connect_and_probe();
    assert(con->term_rows() == 25 && con->term_cols() == 80);

    OykFrame sabm;
    memset(&sabm, 0, sizeof(sabm));
    sabm.dst = cfg->callsign;
    assert(oyk_parse_callsign(OYK_FIXTURE_REMOTE_TERM, &sabm.src) == 1);
    sabm.is_command = 1;
    sabm.control = 0x3FU;
    node->on_rx_frame(0, &sabm, 0x0A000005UL, 10093U, 0);

    /* 1. Main Console */
    picoterm_save_capture("main", con, pt);
    con->feed_input(reinterpret_cast<const oyk_u8*>("sbfht?u"), 7);
    assert(con->view_mode() == PICO_VIEW_CONSOLE);

    /* 2. Menu */
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x0e"), 1);
    picoterm_save_capture("menu", con, pt);
    con->feed_input(reinterpret_cast<const oyk_u8*>("x"), 1);

    /* 3-5. Bans / Kick / Ban */
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x0e" "b"), 2);
    picoterm_save_capture("bans", con, pt);
    con->feed_input(reinterpret_cast<const oyk_u8*>("k\033[B"), 4);
    picoterm_save_capture("kick", con, pt);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\r"), 1);
    con->feed_input(reinterpret_cast<const oyk_u8*>("b"), 1);
    picoterm_save_capture("ban", con, pt);
    con->feed_input(reinterpret_cast<const oyk_u8*>("R3MOTE-9\r\x1b"), 10);
    con->tick(700UL);

    /* 6-17. Settings (7 tabs without Printer), Add Interface 1..4, Edit Iface, Peers, Edit Peer */
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x0e" "s"), 2);
    /* Verify monochrome [X] close box on modal and modal preemption of Ctrl+N */
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x0e"), 1);
    assert(con->view_mode() == PICO_VIEW_SETTINGS && con->settings_tab() == 0);
    picoterm_save_capture("settings", con, pt);
    int found_mono_x = 0;
    for (int r = 0; r < 25; ++r) {
        char vrow[81];
        for (int c = 0; c < 80; ++c) {
            oyk_u16 g = oyk_vt100_cell_at(pt->vt(), r, c)->glyph;
            vrow[c] = (g >= 0x20U && g < 0x80U) ? static_cast<char>(g) : ' ';
        }
        vrow[80] = '\0';
        if (strstr(vrow, "[X]") != NULL) found_mono_x = 1;
    }
    assert(found_mono_x == 1);

    con->feed_input(reinterpret_cast<const oyk_u8*>("2"), 1);
    picoterm_save_capture("settings_bbs", con, pt);
    con->feed_input(reinterpret_cast<const oyk_u8*>("3"), 1);
    picoterm_save_capture("settings_chat", con, pt);
    con->feed_input(reinterpret_cast<const oyk_u8*>("4"), 1);
    picoterm_save_capture("settings_ifaces", con, pt);

    con->feed_input(reinterpret_cast<const oyk_u8*>("n"), 1);
    picoterm_save_capture("add_iface_1", con, pt);
    con->feed_input(reinterpret_cast<const oyk_u8*>("1\r"), 2);
    picoterm_save_capture("add_iface_2", con, pt);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\r"), 1);
    picoterm_save_capture("add_iface_3", con, pt);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\r"), 1);
    picoterm_save_capture("add_iface_4", con, pt);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x1b"), 1);
    con->tick(900UL);

    con->feed_input(reinterpret_cast<const oyk_u8*>("e"), 1);
    picoterm_save_capture("edit_iface", con, pt);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x1b"), 1);
    con->tick(1100UL);

    con->feed_input(reinterpret_cast<const oyk_u8*>("5"), 1);
    picoterm_save_capture("peers", con, pt);
    con->feed_input(reinterpret_cast<const oyk_u8*>("e"), 1);
    picoterm_save_capture("edit_peer", con, pt);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x1b"), 1);
    con->tick(1300UL);

    con->feed_input(reinterpret_cast<const oyk_u8*>("6"), 1);
    picoterm_save_capture("settings_rig", con, pt);
    con->feed_input(reinterpret_cast<const oyk_u8*>("7"), 1);
    assert(con->settings_tab() == 6);
    picoterm_save_capture("settings_theme", con, pt);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x1b"), 1);
    con->tick(1500UL);

    /* 18-19. Local Terminal + Hotkey Help */
    con->feed_input(reinterpret_cast<const oyk_u8*>("\t\x01" "b"), 3);
    con->feed_input(reinterpret_cast<const oyk_u8*>("?\r"), 2);
    picoterm_save_capture("terminal", con, pt);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x01" "z"), 2);
    picoterm_save_capture("terminal_help", con, pt);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x1b\x1b"), 2);
    con->tick(1900UL);

    /* 20-22. Dual-pane File Manager + YAPP Upload/Download */
    {
        char orig_cwd[256];
        orig_cwd[0] = '\0';
        const char* cap_dir = getenv("OYK_UI_CAPTURE_DIR");
        char abs_cap[512];
        abs_cap[0] = '\0';
#ifndef _WIN32
        if (getcwd(orig_cwd, sizeof(orig_cwd)) == NULL) orig_cwd[0] = '\0';
        if (cap_dir && cap_dir[0] && cap_dir[0] != '/' && orig_cwd[0]) {
            snprintf(abs_cap, sizeof(abs_cap), "%s/%s", orig_cwd, cap_dir);
            setenv("OYK_UI_CAPTURE_DIR", abs_cap, 1);
        }
        mkdir("/tmp/oyk_pico_fm", 0755);
        mkdir("/tmp/oyk_pico_fm/incoming", 0755);
        mkdir("/tmp/oyk_pico_fm/incoming/" OYK_FIXTURE_INC_SUBDIR, 0755);
        mkdir("/tmp/oyk_pico_fm/files", 0755);
        mkdir("/tmp/oyk_pico_fm/files/bulletins", 0755);
        assert(chdir("/tmp/oyk_pico_fm") == 0);
#endif
        con->feed_input(reinterpret_cast<const oyk_u8*>("\x0e" "f"), 2);
        picoterm_save_capture("files", con, pt);
        con->feed_input(reinterpret_cast<const oyk_u8*>("\x1b"), 1);
        con->tick(2100UL);

        con->feed_input(reinterpret_cast<const oyk_u8*>("\t\x01" "s"), 3);
        picoterm_save_capture("yapp_upload", con, pt);
        con->feed_input(reinterpret_cast<const oyk_u8*>("\r\033[B\r"), 5);
        picoterm_save_capture("yapp_download", con, pt);
        con->feed_input(reinterpret_cast<const oyk_u8*>("\x1b\x1b"), 2);
        con->tick(2300UL);
#ifndef _WIN32
        if (orig_cwd[0]) assert(chdir(orig_cwd) == 0);
        if (abs_cap[0]) setenv("OYK_UI_CAPTURE_DIR", cap_dir, 1);
#endif
    }

    /* 23-25. About + Exit */
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x1bh?"), 3);
    picoterm_save_capture("about", con, pt);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x1b"), 1);

    con->feed_input(reinterpret_cast<const oyk_u8*>("\x0e" "u"), 2);
    picoterm_save_capture("exit", con, pt);
    con->feed_input(reinterpret_cast<const oyk_u8*>("\x1b"), 1);

    delete pt;
    delete con;
    delete net;
    delete node;
    delete cfg;
    pico_board_set_sim_profile("pico2_w");
    printf("[PASS] test_picoterm_ui_flows_and_captures\n");
}

int main() {
    test_all_board_profiles_and_mac();
    test_psram_detection_and_sram_fallback();
    test_storage_sd_flash_fallback_and_format_guard();
    test_rm2_missing_non_fatal_and_2uart_operation();
    test_pico_console_inquiry_storage_format_and_bootsel();
    test_pico_ui_flows_and_captures();
    test_picocalc_profiles_kbd_battery_audio_and_fonts();
    test_picocalc_ui_flows_and_captures();
    test_picoterm_serial_xonxoff_and_ppp_accm();
    test_picoterm_vga_and_input_subsystems();
    test_picoterm_dual_host_usb_and_passthru();
    test_picoterm_ui_flows_and_captures();
    printf("All Pico (RP2040 / RP2350) host tests passed!\n");
    return 0;
}
