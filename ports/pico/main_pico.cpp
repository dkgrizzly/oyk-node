/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

#include "oyk_pico_config.h"
#include "oyk_portable.hpp"
#include "board_pico.hpp"
#include "pico_psram.hpp"
#include "pico_fs.hpp"
#include "pico_radio.hpp"
#include "pico_net_bridge.hpp"
#include "pico_console.hpp"
#include "pico/stdlib.h"
#include <stdio.h>
#include <string.h>
#if defined(OYK_PICO_IS_PICOCALC) && OYK_PICO_IS_PICOCALC
#include "pico_picocalc_console.hpp"

static void print_picocalc_status(const PicoCalcConsole& pcalc, const PicoConsole& console, const OykPortableNode& node) {
    printf("[OYK] PicoCalc ready: board=%s stm32=%s bat=%d%% term=%dx%d lcd_px=%lu up=%lus\r\n",
           OYK_PICO_BOARD_ID,
           pcalc.stm32_ready() ? "OK" : "NO_ACK",
           pcalc.battery_percent(),
           console.term_cols(),
           console.term_rows(),
           static_cast<unsigned long>(pcalc.lcd()->pixel_writes()),
           static_cast<unsigned long>(node.uptime_seconds()));
    stdio_flush();
}
#elif defined(OYK_PICO_IS_PICOTERM) && OYK_PICO_IS_PICOTERM
#include "pico_usb_host.hpp"
#include "pico_picoterm_console.hpp"
#endif

static OykPortableNode* g_node = NULL;
static PicoNetBridge* g_net = NULL;
static PicoConsole* g_console = NULL;
static int g_net_deferred = 0;
static bool g_usb_connected = false;
static oyk_u32 g_last_blink_ms = 0;
static int g_blink_state = 1;

static void pico_resume_node_net(void* /*ctx*/) {
    if (g_net && g_node && g_net_deferred) {
        PicoRadioConfig rcfg;
        pico_radio_default_config(&rcfg);
        g_net->init(g_node, &rcfg, 1);
        g_net_deferred = 0;
    }
}

static size_t usb_cdc_console_tx(const char* data, size_t len, void* /*ctx*/) {
    if (!data || len == 0) return 0;
    for (size_t i = 0; i < len; ++i) {
        putchar_raw(data[i]);
    }
    stdio_flush();
    return len;
}

static void local_term_trampoline(oyk_u32 sid, int event_type,
                                  const oyk_u8* data, size_t len,
                                  const char* reason, void* /*ctx*/) {
    if (g_console) {
        g_console->on_local_term_event(sid, event_type, data, len, reason);
    }
}

static void build_default_pico_config(OykConfig* cfg) {
    const PicoBoardProfile* prof = pico_current_board_profile();
    oyk_config_init_default(cfg);
    oyk_parse_callsign("N0CALL-7", &cfg->callsign);
    oyk_parse_callsign("OYKNOD", &cfg->alias);
    sprintf(cfg->info_text, "OYK Packet Node (%s)", prof->board_label);

    cfg->bbs_enabled = 1;
    cfg->bbs_ssid = 11;
    oyk_parse_callsign("OYKBBS", &cfg->bbs_alias);
    strcpy(cfg->bbs_mail_path, "mail/");
    strcpy(cfg->bbs_files_path, "files/");

    cfg->chat_enabled = 1;
    cfg->chat_ssid = 12;
    oyk_parse_callsign("OYKCHT", &cfg->chat_alias);
    strcpy(cfg->chat_topic, "Lobby");

    if (prof->has_picoterm_hw) {
        cfg->passthru.flow = static_cast<oyk_u8>(OYK_FLOW_XONXOFF);
        if (prof->radio_mode == PICO_RADIO_NONE) {
            cfg->iface_count = 2;
            memset(&cfg->ifaces[0], 0, sizeof(cfg->ifaces[0]));
            strcpy(cfg->ifaces[0].id, "ppp0");
            strcpy(cfg->ifaces[0].type, "ppp");
            strcpy(cfg->ifaces[0].description, "RadioFoundry PPP (ser0)");
            strcpy(cfg->ifaces[0].device, "ser0");
            strcpy(cfg->ifaces[0].host, "10.44.0.1");
            cfg->ifaces[0].port = 10093;
            cfg->ifaces[0].baud = 115200UL;
            cfg->ifaces[0].flow_control = static_cast<oyk_u8>(OYK_FLOW_XONXOFF);

            memset(&cfg->ifaces[1], 0, sizeof(cfg->ifaces[1]));
            strcpy(cfg->ifaces[1].id, "kiss0");
            strcpy(cfg->ifaces[1].type, "kiss-serial");
            strcpy(cfg->ifaces[1].description, "VHF KISS TNC (ser1)");
            strcpy(cfg->ifaces[1].device, "ser1");
            cfg->ifaces[1].baud = 9600UL;
            cfg->ifaces[1].flow_control = static_cast<oyk_u8>(OYK_FLOW_XONXOFF);
        } else {
            cfg->iface_count = 4;
            memset(&cfg->ifaces[0], 0, sizeof(cfg->ifaces[0]));
            strcpy(cfg->ifaces[0].id, "wifi0");
            strcpy(cfg->ifaces[0].type, "axudp");
            strcpy(cfg->ifaces[0].description, "CYW43 Wi-Fi AXUDP");
            strcpy(cfg->ifaces[0].host, "0.0.0.0");
            cfg->ifaces[0].port = 10093;

            memset(&cfg->ifaces[1], 0, sizeof(cfg->ifaces[1]));
            strcpy(cfg->ifaces[1].id, "ppp0");
            strcpy(cfg->ifaces[1].type, "ppp");
            strcpy(cfg->ifaces[1].description, "RadioFoundry PPP (ser0)");
            strcpy(cfg->ifaces[1].device, "ser0");
            strcpy(cfg->ifaces[1].host, "10.44.0.1");
            cfg->ifaces[1].port = 10093;
            cfg->ifaces[1].baud = 115200UL;
            cfg->ifaces[1].flow_control = static_cast<oyk_u8>(OYK_FLOW_XONXOFF);

            memset(&cfg->ifaces[2], 0, sizeof(cfg->ifaces[2]));
            strcpy(cfg->ifaces[2].id, "kiss0");
            strcpy(cfg->ifaces[2].type, "kiss-serial");
            strcpy(cfg->ifaces[2].description, "VHF KISS TNC (ser1)");
            strcpy(cfg->ifaces[2].device, "ser1");
            cfg->ifaces[2].baud = 9600UL;
            cfg->ifaces[2].flow_control = static_cast<oyk_u8>(OYK_FLOW_XONXOFF);

            memset(&cfg->ifaces[3], 0, sizeof(cfg->ifaces[3]));
            strcpy(cfg->ifaces[3].id, "bt0");
            strcpy(cfg->ifaces[3].type, "kiss-bt");
            strcpy(cfg->ifaces[3].description, "CYW43 Bluetooth SPP/BLE KISS");
        }
        return;
    }

    if (prof->has_picocalc_hw) {
        if (prof->radio_mode == PICO_RADIO_NONE) {
            cfg->iface_count = 1;
            memset(&cfg->ifaces[0], 0, sizeof(cfg->ifaces[0]));
            strcpy(cfg->ifaces[0].id, "ppp0");
            strcpy(cfg->ifaces[0].type, "ppp");
            strcpy(cfg->ifaces[0].description, "RadioFoundry PPP (ser0)");
            strcpy(cfg->ifaces[0].device, "ser0");
            strcpy(cfg->ifaces[0].host, "10.44.0.1");
            cfg->ifaces[0].port = 10093;
            cfg->ifaces[0].baud = 115200UL;
        } else {
            cfg->iface_count = 3;
            memset(&cfg->ifaces[0], 0, sizeof(cfg->ifaces[0]));
            strcpy(cfg->ifaces[0].id, "wifi0");
            strcpy(cfg->ifaces[0].type, "axudp");
            strcpy(cfg->ifaces[0].description, "CYW43 Wi-Fi AXUDP");
            strcpy(cfg->ifaces[0].host, "0.0.0.0");
            cfg->ifaces[0].port = 10093;

            memset(&cfg->ifaces[1], 0, sizeof(cfg->ifaces[1]));
            strcpy(cfg->ifaces[1].id, "ppp0");
            strcpy(cfg->ifaces[1].type, "ppp");
            strcpy(cfg->ifaces[1].description, "RadioFoundry PPP (ser0)");
            strcpy(cfg->ifaces[1].device, "ser0");
            strcpy(cfg->ifaces[1].host, "10.44.0.1");
            cfg->ifaces[1].port = 10093;
            cfg->ifaces[1].baud = 115200UL;

            memset(&cfg->ifaces[2], 0, sizeof(cfg->ifaces[2]));
            strcpy(cfg->ifaces[2].id, "bt0");
            strcpy(cfg->ifaces[2].type, "kiss-bt");
            strcpy(cfg->ifaces[2].description, "CYW43 Bluetooth SPP/BLE KISS");
        }
        return;
    }

    cfg->iface_count = 4;

    /* 0: CYW43 / RM2 Wi-Fi AXUDP */
    memset(&cfg->ifaces[0], 0, sizeof(cfg->ifaces[0]));
    strcpy(cfg->ifaces[0].id, "wifi0");
    strcpy(cfg->ifaces[0].type, "axudp");
    strcpy(cfg->ifaces[0].description, "CYW43/RM2 Wi-Fi AXUDP");
    strcpy(cfg->ifaces[0].host, "0.0.0.0");
    cfg->ifaces[0].port = 10093;

    /* 1: RadioFoundry PPP on Hardware UART0 (ser0: TX=0 RX=1 CTS=2 RTS=3) */
    memset(&cfg->ifaces[1], 0, sizeof(cfg->ifaces[1]));
    strcpy(cfg->ifaces[1].id, "ppp0");
    strcpy(cfg->ifaces[1].type, "ppp");
    strcpy(cfg->ifaces[1].description, "RadioFoundry PPP (ser0)");
    strcpy(cfg->ifaces[1].device, "ser0");
    strcpy(cfg->ifaces[1].host, "10.44.0.1");
    cfg->ifaces[1].port = 10093;
    cfg->ifaces[1].baud = 115200UL;

    /* 2: KISS TNC on Hardware UART1 (ser1: TX=4 RX=5 CTS=6 RTS=7) */
    memset(&cfg->ifaces[2], 0, sizeof(cfg->ifaces[2]));
    strcpy(cfg->ifaces[2].id, "kiss0");
    strcpy(cfg->ifaces[2].type, "kiss-serial");
    strcpy(cfg->ifaces[2].description, "VHF KISS TNC (ser1)");
    strcpy(cfg->ifaces[2].device, "ser1");
    cfg->ifaces[2].baud = 9600UL;

    /* 3: Bluetooth KISS via CYW43 / RM2 */
    memset(&cfg->ifaces[3], 0, sizeof(cfg->ifaces[3]));
    strcpy(cfg->ifaces[3].id, "bt0");
    strcpy(cfg->ifaces[3].type, "kiss-bt");
    strcpy(cfg->ifaces[3].description, "CYW43/RM2 Bluetooth SPP/BLE KISS");
}

int main() {
    stdio_init_all();
    pico_board_init();
    pico_fs_init(1, 0);
#if defined(OYK_PICO_IS_PICOTERM) && OYK_PICO_IS_PICOTERM
    pico_usb_host_init();
#endif

    static OykConfig s_cfg_storage;
    build_default_pico_config(&s_cfg_storage);
    if (pico_fs_exists("node.cfg")) {
        char cfg_err[96];
        if (!oyk_config_load("node.cfg", &s_cfg_storage, cfg_err, sizeof(cfg_err))) {
            build_default_pico_config(&s_cfg_storage);
        }
    }

    static OykPortableNode s_node_storage;
    static PicoNetBridge s_net_storage;
    static PicoConsole s_console_storage;
    g_node = &s_node_storage;
    g_net = &s_net_storage;
    g_console = &s_console_storage;

    char err[96];
    g_node->init(&s_cfg_storage, PicoNetBridge::tx_callback_trampoline, g_net, err, sizeof(err));
    g_node->set_local_event_callback(local_term_trampoline, NULL);

    const int defer_net = (s_cfg_storage.passthru.autostart &&
                           s_cfg_storage.passthru.standalone) ? 1 : 0;
    g_net_deferred = defer_net;
    if (!g_net_deferred) {
        PicoRadioConfig rcfg;
        pico_radio_default_config(&rcfg);
        g_net->init(g_node, &rcfg, 1);
    }

#if defined(OYK_PICO_IS_PICOCALC) && OYK_PICO_IS_PICOCALC
    static PicoCalcConsole s_pcalc_storage;
    g_console->set_standalone_resume_cb(pico_resume_node_net, NULL, g_net_deferred);
    g_console->init(g_node, g_net, PicoCalcConsole::tx_trampoline, &s_pcalc_storage);
    s_pcalc_storage.init(g_console);
    s_pcalc_storage.connect_and_probe();
    g_console->maybe_autostart_passthru();
    s_pcalc_storage.flush();
    print_picocalc_status(s_pcalc_storage, *g_console, *g_node);

    while (true) {
        const oyk_u32 now = pico_board_millis();
        const bool connected = stdio_usb_connected();
        if (connected && !g_usb_connected) {
            g_usb_connected = true;
            print_picocalc_status(s_pcalc_storage, *g_console, *g_node);
        } else if (!connected && g_usb_connected) {
            g_usb_connected = false;
        }
        bool usb_rx_seen = false;
        while (getchar_timeout_us(0) != PICO_ERROR_TIMEOUT) {
            usb_rx_seen = true;
        }
        if (usb_rx_seen) {
            print_picocalc_status(s_pcalc_storage, *g_console, *g_node);
        }
        if (!g_net_deferred && !g_console->passthru_active()) {
            g_net->poll(now);
            g_node->tick();
        } else if (!g_net_deferred) {
            g_node->tick();
        }
        g_console->tick(now);
        s_pcalc_storage.poll_tick(now);

        if ((now - g_last_blink_ms) >= 1000UL) {
            g_last_blink_ms = now;
            g_blink_state = !g_blink_state;
            pico_board_set_status_led(g_blink_state);
        }
        sleep_ms(2);
    }
#elif defined(OYK_PICO_IS_PICOTERM) && OYK_PICO_IS_PICOTERM
    static PicoTermConsole s_pterm_storage;
    g_console->set_standalone_resume_cb(pico_resume_node_net, NULL, g_net_deferred);
    g_console->init(g_node, g_net, PicoTermConsole::tx_trampoline, &s_pterm_storage);
    s_pterm_storage.init(g_console);
    s_pterm_storage.connect_and_probe();
    g_console->maybe_autostart_passthru();
    s_pterm_storage.flush();

    while (true) {
        const oyk_u32 now = pico_board_millis();
        if (!g_net_deferred && !g_console->passthru_active()) {
            g_net->poll(now);
            g_node->tick();
        } else if (!g_net_deferred) {
            g_node->tick();
        }
        g_console->tick(now);
        s_pterm_storage.poll_tick(now);

        if ((now - g_last_blink_ms) >= 1000UL) {
            g_last_blink_ms = now;
            g_blink_state = !g_blink_state;
            pico_board_set_status_led(g_blink_state);
        }
        sleep_ms(1);
    }
#else
    g_console->init(g_node, g_net, usb_cdc_console_tx, NULL);

    while (true) {
        const oyk_u32 now = pico_board_millis();
        const bool connected = stdio_usb_connected();
        if (connected && !g_usb_connected) {
            g_usb_connected = true;
            g_console->on_usb_connect();
        } else if (!connected && g_usb_connected) {
            g_usb_connected = false;
        }

        int ch;
        oyk_u8 rx_buf[64];
        size_t rx_n = 0;
        while (rx_n < sizeof(rx_buf) && (ch = getchar_timeout_us(0)) != PICO_ERROR_TIMEOUT) {
            rx_buf[rx_n++] = static_cast<oyk_u8>(ch & 0xFF);
        }
        if (rx_n > 0) {
            g_console->feed_input(rx_buf, rx_n);
        }

        g_net->poll(now);
        g_node->tick();
        g_console->tick(now);

        if ((now - g_last_blink_ms) >= 1000UL) {
            g_last_blink_ms = now;
            g_blink_state = !g_blink_state;
            pico_board_set_status_led(g_blink_state);
        }

        sleep_ms(2);
    }
#endif
    return 0;
}
