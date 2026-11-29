/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

#include "pico_net_bridge.hpp"

#include <stdio.h>
#include <string.h>

static oyk_u16 bridge_rd_be16(const oyk_u8* p) {
    return static_cast<oyk_u16>((static_cast<oyk_u16>(p[0]) << 8) | p[1]);
}

static void bridge_wr_be16(oyk_u8* p, oyk_u16 v) {
    p[0] = static_cast<oyk_u8>((v >> 8) & 0xFFU);
    p[1] = static_cast<oyk_u8>(v & 0xFFU);
}

PicoNetBridge::PicoNetBridge()
    : node_(NULL),
      usb_net_iface_(-1),
      usb_net_port_(10093U),
      usb_net_ip_(0x02002C0AUL),
      usb_net_ip_id_(1U),
      usb_net_peer_mac_known_(0),
      bt_iface_idx_(-1) {
    pico_radio_default_config(&radio_cfg_);
    memset(slots_, 0, sizeof(slots_));
    for (int i = 0; i < OYK_PICO_UART_COUNT; ++i) {
        uart_role_[i] = PICO_ROLE_UNUSED;
        uart_iface_[i] = -1;
        oyk_kiss_decoder_init(&uart_kiss_[i]);
    }
    for (int u = 0; u < PICO_USB_CDC_MAX_SLOTS; ++u) {
        usb_iface_[u] = -1;
        usb_role_[u] = 0;
        oyk_kiss_decoder_init(&usb_kiss_[u]);
    }
    usb_net_mac_[0] = 0x02U;
    usb_net_mac_[1] = 0x4FU;
    usb_net_mac_[2] = 0x59U;
    usb_net_mac_[3] = 0x4BU;
    usb_net_mac_[4] = 0x00U;
    usb_net_mac_[5] = 0x01U;
    memset(usb_net_peer_mac_, 0xFF, sizeof(usb_net_peer_mac_));
    memset(eth_buf_, 0, sizeof(eth_buf_));
    memset(tx_raw_, 0, sizeof(tx_raw_));
    memset(tx_kiss_, 0, sizeof(tx_kiss_));
    oyk_kiss_decoder_init(&bt_kiss_);
}

PicoNetBridge::~PicoNetBridge() {
    pico_radio_deinit();
}

void PicoNetBridge::init(OykPortableNode* node, const PicoRadioConfig* radio_cfg, int sim_rm2_present) {
    node_ = node;
    if (radio_cfg) {
        radio_cfg_ = *radio_cfg;
    } else {
        pico_radio_default_config(&radio_cfg_);
    }
    pico_radio_init(&radio_cfg_, sim_rm2_present);
    pico_radio_set_bt_rx_callback(bt_kiss_rx_trampoline, this);
    reconfig();
}

void PicoNetBridge::reconfig() {
    memset(slots_, 0, sizeof(slots_));
    bt_iface_idx_ = -1;
    usb_net_iface_ = -1;
    usb_net_peer_mac_known_ = 0;
    for (int u = 0; u < OYK_PICO_UART_COUNT; ++u) {
        uart_role_[u] = PICO_ROLE_UNUSED;
        uart_iface_[u] = -1;
        oyk_kiss_decoder_init(&uart_kiss_[u]);
    }
    for (int s = 0; s < PICO_USB_CDC_MAX_SLOTS; ++s) {
        usb_iface_[s] = -1;
        usb_role_[s] = 0;
        oyk_kiss_decoder_init(&usb_kiss_[s]);
    }
    if (!node_) return;

    const PicoRadioState* rs = pico_radio_state();
    int s_idx = 0;
    for (int i = 0; i < node_->iface_count() && s_idx < PICO_BRIDGE_MAX_SOCKETS; ++i) {
        const OykIfaceConfig& ic = node_->iface(i).cfg;
        PicoBridgeSlot& sl = slots_[s_idx++];
        sl.used = 1;
        sl.iface_index = i;
        sl.listen_port = static_cast<oyk_u16>(ic.port ? ic.port : 10093U);
        sl.attached_uart = -1;

        if (strcmp(ic.type, "ppp") == 0 || strcmp(ic.type, "kiss-serial") == 0) {
            int u_idx = (strcmp(ic.device, "ser1") == 0 || strcmp(ic.device, "uart1") == 0) ? 1 : 0;
            const PicoBoardProfile* prof = pico_current_board_profile();
            if (!pico_uart_info(u_idx)) {
                sl.active = 0;
                sprintf(sl.status, "%s UNAVAIL", (u_idx == 0) ? "ser0" : "ser1");
                node_->set_iface_status(i, 0, sl.status);
                continue;
            }
            sl.attached_uart = u_idx;
            uart_iface_[u_idx] = i;
            PicoUartConfig ucfg;
            ucfg.baudrate = ic.baud ? ic.baud : 115200UL;
            ucfg.flow_control = (ic.flow_control <= 2U)
                                    ? ic.flow_control
                                    : ((prof && prof->has_picoterm_hw)
                                           ? static_cast<oyk_u8>(OYK_FLOW_XONXOFF)
                                           : static_cast<oyk_u8>(OYK_FLOW_HARDWARE));
            if (strcmp(ic.type, "ppp") == 0) {
                uart_role_[u_idx] = PICO_ROLE_PPP_RADIO;
                ucfg.role = PICO_ROLE_PPP_RADIO;
                pico_uart_init(u_idx, &ucfg);
                oyk_u32 lip = 0;
                if (!oyk_parse_ipv4(ic.host, &lip)) lip = 0x01002C0AUL;
                ppp_[u_idx].init(lip, 0UL, sl.listen_port,
                                 0x50494330UL + static_cast<oyk_u32>(u_idx),
                                 (u_idx == 0) ? ppp_serial_tx0 : ppp_serial_tx1, this);
                ppp_[u_idx].set_xonxoff_accm((ic.flow_control == OYK_FLOW_XONXOFF) ? 1 : 0);
                ppp_[u_idx].set_ax25_rx_callback(
                    (u_idx == 0) ? ppp_ax25_rx_trampoline0 : ppp_ax25_rx_trampoline1, this);
                ppp_[u_idx].open(pico_board_millis());
                sprintf(sl.status, "PPP:%s READY", (u_idx == 0) ? "ser0" : "ser1");
            } else {
                uart_role_[u_idx] = PICO_ROLE_KISS_TNC;
                ucfg.role = PICO_ROLE_KISS_TNC;
                pico_uart_init(u_idx, &ucfg);
                if (ic.flow_control != OYK_FLOW_HARDWARE) {
                    char wmsg[128];
                    sprintf(wmsg, "kiss-serial interface %s using flow=%s (no hardware flow control)",
                            ic.id, oyk_format_serial_flow(ic.flow_control));
                    node_->log_message(OYK_LOG_WARNING, wmsg);
                }
                sprintf(sl.status, "KISS:%s %lu", (u_idx == 0) ? "ser0" : "ser1",
                        static_cast<unsigned long>(ucfg.baudrate));
            }
            sl.active = 1;
            node_->set_iface_status(i, 1, sl.status);
        } else if (strcmp(ic.type, "kiss-bt") == 0 || strcmp(ic.type, "bluetooth") == 0) {
            sl.is_bt_kiss = 1;
            bt_iface_idx_ = i;
            if (rs->module_present && rs->bt_enabled) {
                sl.active = 1;
                strcpy(sl.status, "BT-KISS READY");
            } else {
                sl.active = 0;
                strcpy(sl.status, rs->module_present ? "BT DISABLED" : "NO RM2/BT MODULE");
            }
            node_->set_iface_status(i, sl.active, sl.status);
        } else if (strcmp(ic.type, "usb-cdc-serial") == 0) {
            int us = (strcmp(ic.device, "usb1") == 0 || strcmp(ic.device, "cdc1") == 0) ? 1 : 0;
            sl.is_usb_cdc_serial = 1;
            sl.usb_slot = us;
            usb_iface_[us] = i;
            if (ic.host[0] != '\0') {
                usb_role_[us] = 1;
                oyk_u32 lip = 0;
                if (!oyk_parse_ipv4(ic.host, &lip)) lip = 0x01002C0AUL;
                usb_ppp_[us].init(lip, 0UL, sl.listen_port,
                                  0x55534230UL + static_cast<oyk_u32>(us),
                                  (us == 0) ? usb_ppp_tx0 : usb_ppp_tx1, this);
                usb_ppp_[us].set_xonxoff_accm(0);
                usb_ppp_[us].set_ax25_rx_callback((us == 0) ? usb_ppp_rx0 : usb_ppp_rx1, this);
                usb_ppp_[us].open(pico_board_millis());
                sprintf(sl.status, "USB%d PPP %s", us,
                        pico_usb_host_cdc_attached(us) ? "UP" : "WAIT");
            } else {
                usb_role_[us] = 2;
                sprintf(sl.status, "USB%d KISS %s", us,
                        pico_usb_host_cdc_attached(us) ? "UP" : "WAIT");
            }
            sl.active = 1;
            node_->set_iface_status(i, sl.active, sl.status);
        } else if (strcmp(ic.type, "usb-cdc-net") == 0) {
            sl.is_usb_cdc_net = 1;
            usb_net_iface_ = i;
            usb_net_port_ = sl.listen_port;
            if (!oyk_parse_ipv4(ic.host, &usb_net_ip_) || usb_net_ip_ == 0UL ||
                strcmp(ic.host, "0.0.0.0") == 0) {
                usb_net_ip_ = 0x02002C0AUL;
            }
            sl.active = pico_usb_host_net_attached() ? 1 : 0;
            sprintf(sl.status, "CDC-%s %s",
                    pico_usb_host_net_is_ncm() ? "NCM" : "ECM",
                    sl.active ? "UP" : "WAIT");
            node_->set_iface_status(i, sl.active, sl.status);
        } else {
            sl.is_axudp = (strcmp(ic.type, "axudp") == 0);
            sl.is_axip = (strcmp(ic.type, "axip") == 0);
            sl.is_kiss_tcp = (strcmp(ic.type, "kiss-tcp") == 0);
            sl.is_telnet = (strcmp(ic.type, "telnet") == 0);
            if (rs->module_present && rs->wifi_enabled) {
                sl.active = 1;
                sprintf(sl.status, "%s WiFi:%u", ic.type, static_cast<unsigned int>(sl.listen_port));
            } else {
                sl.active = 0;
                strcpy(sl.status, rs->module_present ? "WiFi OFF" : "NO RM2/WiFi (USB/UART OK)");
            }
            node_->set_iface_status(i, sl.active, sl.status);
        }
    }
}

void PicoNetBridge::poll(oyk_u32 now_ms) {
    pico_radio_poll();
    for (int u = 0; u < OYK_PICO_UART_COUNT; ++u) {
        if (uart_role_[u] == PICO_ROLE_UNUSED) continue;
        oyk_u8 buf[128];
        size_t got = pico_uart_read(u, buf, sizeof(buf));
        if (got > 0) {
            sim_feed_uart_bytes(u, buf, got, now_ms);
        }
        if (uart_role_[u] == PICO_ROLE_PPP_RADIO) {
            ppp_[u].tick(now_ms);
        }
    }
    for (int s = 0; s < PICO_USB_CDC_MAX_SLOTS; ++s) {
        if (usb_role_[s] == 0) continue;
        oyk_u8 ubuf[128];
        size_t got = pico_usb_host_cdc_read(s, ubuf, sizeof(ubuf));
        if (got > 0) {
            if (usb_role_[s] == 1) {
                usb_ppp_[s].feed_serial_bytes(ubuf, got, now_ms);
            } else if (usb_role_[s] == 2 && usb_iface_[s] >= 0) {
                for (size_t i = 0; i < got; ++i) {
                    on_usb_kiss_byte(s, ubuf[i]);
                }
            }
        }
        if (usb_role_[s] == 1) {
            usb_ppp_[s].tick(now_ms);
        }
    }
    if (usb_net_iface_ >= 0) {
        size_t eth_len = pico_usb_host_net_poll_eth(eth_buf_, sizeof(eth_buf_));
        if (eth_len > 0) {
            on_usb_eth_rx(eth_buf_, eth_len);
        }
    }
}

void PicoNetBridge::sim_feed_uart_bytes(int uart_idx, const oyk_u8* data, size_t len, oyk_u32 now_ms) {
    if (uart_idx < 0 || uart_idx >= OYK_PICO_UART_COUNT || !data || len == 0) return;
    if (uart_role_[uart_idx] == PICO_ROLE_PPP_RADIO) {
        ppp_[uart_idx].feed_serial_bytes(data, len, now_ms);
    } else if (uart_role_[uart_idx] == PICO_ROLE_KISS_TNC && uart_iface_[uart_idx] >= 0) {
        for (size_t i = 0; i < len; ++i) {
            on_kiss_byte(uart_iface_[uart_idx], data[i]);
        }
    }
}

void PicoNetBridge::sim_inject_bt_kiss(const oyk_u8* data, size_t len) {
    pico_radio_sim_inject_bt(data, len);
}

void PicoNetBridge::bt_kiss_rx_trampoline(const oyk_u8* data, size_t len, void* ctx) {
    PicoNetBridge* self = static_cast<PicoNetBridge*>(ctx);
    if (!self || self->bt_iface_idx_ < 0 || !data || !self->node_) return;
    for (size_t i = 0; i < len; ++i) {
        oyk_u8 port = 0, cmd = 0;
        if (oyk_kiss_decoder_feed_byte(&self->bt_kiss_, data[i], &port, &cmd)) {
            if ((cmd & 0x0FU) == 0 && self->bt_kiss_.len >= 14) {
                OykFrame f;
                if (oyk_ax25_decode(self->bt_kiss_.buf, self->bt_kiss_.len, &f)) {
                    self->node_->on_rx_frame(self->bt_iface_idx_, &f, 0UL, 0U, 0U);
                }
            }
        }
    }
}

void PicoNetBridge::on_kiss_byte(int iface_idx, oyk_u8 b) {
    int u = (iface_idx == uart_iface_[1]) ? 1 : 0;
    oyk_u8 port = 0, cmd = 0;
    if (oyk_kiss_decoder_feed_byte(&uart_kiss_[u], b, &port, &cmd)) {
        if ((cmd & 0x0FU) == 0 && uart_kiss_[u].len >= 14 && node_) {
            OykFrame f;
            if (oyk_ax25_decode(uart_kiss_[u].buf, uart_kiss_[u].len, &f)) {
                node_->on_rx_frame(iface_idx, &f, 0UL, 0U, 0U);
            }
        }
    }
}

void PicoNetBridge::ppp_ax25_rx_trampoline0(int is_axip, const OykFrame* frame,
                                            oyk_u32 src_ip_net, oyk_u16 src_port_host, void* ctx) {
    PicoNetBridge* self = static_cast<PicoNetBridge*>(ctx);
    if (self) self->on_ppp_ax25_rx(0, is_axip, frame, src_ip_net, src_port_host);
}

void PicoNetBridge::ppp_ax25_rx_trampoline1(int is_axip, const OykFrame* frame,
                                            oyk_u32 src_ip_net, oyk_u16 src_port_host, void* ctx) {
    PicoNetBridge* self = static_cast<PicoNetBridge*>(ctx);
    if (self) self->on_ppp_ax25_rx(1, is_axip, frame, src_ip_net, src_port_host);
}

void PicoNetBridge::on_ppp_ax25_rx(int uart_idx, int is_axip, const OykFrame* frame,
                                   oyk_u32 src_ip_net, oyk_u16 src_port_host) {
    if (!node_ || !frame) return;
    int iface_idx = uart_iface_[uart_idx];
    if (iface_idx < 0) return;
    (void)is_axip;
    node_->on_rx_frame(iface_idx, frame, src_ip_net, src_port_host, 0U);
}

size_t PicoNetBridge::ppp_serial_tx0(const oyk_u8* data, size_t len, void* /*ctx*/) {
    return pico_uart_write(0, data, len);
}

size_t PicoNetBridge::ppp_serial_tx1(const oyk_u8* data, size_t len, void* /*ctx*/) {
    return pico_uart_write(1, data, len);
}

void PicoNetBridge::usb_ppp_rx0(int is_axip, const OykFrame* frame,
                                oyk_u32 src_ip_net, oyk_u16 src_port_host, void* ctx) {
    PicoNetBridge* self = static_cast<PicoNetBridge*>(ctx);
    if (self) self->on_usb_ppp_rx(0, is_axip, frame, src_ip_net, src_port_host);
}

void PicoNetBridge::usb_ppp_rx1(int is_axip, const OykFrame* frame,
                                oyk_u32 src_ip_net, oyk_u16 src_port_host, void* ctx) {
    PicoNetBridge* self = static_cast<PicoNetBridge*>(ctx);
    if (self) self->on_usb_ppp_rx(1, is_axip, frame, src_ip_net, src_port_host);
}

void PicoNetBridge::on_usb_ppp_rx(int slot, int is_axip, const OykFrame* frame,
                                  oyk_u32 src_ip_net, oyk_u16 src_port_host) {
    if (!node_ || !frame || slot < 0 || slot >= PICO_USB_CDC_MAX_SLOTS) return;
    int iface_idx = usb_iface_[slot];
    if (iface_idx < 0) return;
    (void)is_axip;
    node_->on_rx_frame(iface_idx, frame, src_ip_net, src_port_host, 0U);
}

size_t PicoNetBridge::usb_ppp_tx0(const oyk_u8* data, size_t len, void* /*ctx*/) {
    return pico_usb_host_cdc_write(0, data, len);
}

size_t PicoNetBridge::usb_ppp_tx1(const oyk_u8* data, size_t len, void* /*ctx*/) {
    return pico_usb_host_cdc_write(1, data, len);
}

void PicoNetBridge::on_usb_kiss_byte(int slot, oyk_u8 b) {
    if (slot < 0 || slot >= PICO_USB_CDC_MAX_SLOTS || usb_iface_[slot] < 0) return;
    oyk_u8 port = 0, cmd = 0;
    if (oyk_kiss_decoder_feed_byte(&usb_kiss_[slot], b, &port, &cmd)) {
        if ((cmd & 0x0FU) == 0 && usb_kiss_[slot].len >= 14U && node_) {
            OykFrame f;
            if (oyk_ax25_decode(usb_kiss_[slot].buf, usb_kiss_[slot].len, &f)) {
                node_->on_rx_frame(usb_iface_[slot], &f, 0UL, 0U, 0U);
            }
        }
    }
}

void PicoNetBridge::on_usb_eth_rx(const oyk_u8* eth, size_t len) {
    if (!eth || !node_ || usb_net_iface_ < 0 || len < 34U) return;
    oyk_u16 ethertype = bridge_rd_be16(eth + 12);
    if (ethertype == 0x0806U && len >= 42U) {
        if (bridge_rd_be16(eth + 14) == 1U && bridge_rd_be16(eth + 16) == 0x0800U &&
            eth[18] == 6U && eth[19] == 4U && bridge_rd_be16(eth + 20) == 1U &&
            memcmp(eth + 38, &usb_net_ip_, 4) == 0) {
            memcpy(usb_net_peer_mac_, eth + 6, 6);
            usb_net_peer_mac_known_ = 1;
            oyk_u8 arp_rep[42];
            memcpy(arp_rep, eth + 6, 6);
            memcpy(arp_rep + 6, usb_net_mac_, 6);
            arp_rep[12] = 0x08U;
            arp_rep[13] = 0x06U;
            memcpy(arp_rep + 14, eth + 14, 6);
            bridge_wr_be16(arp_rep + 20, 2U);
            memcpy(arp_rep + 22, usb_net_mac_, 6);
            memcpy(arp_rep + 28, &usb_net_ip_, 4);
            memcpy(arp_rep + 32, eth + 22, 10);
            pico_usb_host_net_send_eth(arp_rep, sizeof(arp_rep));
        }
        return;
    }
    if (ethertype != 0x0800U) return;
    memcpy(usb_net_peer_mac_, eth + 6, 6);
    usb_net_peer_mac_known_ = 1;
    const oyk_u8* ip = eth + 14;
    size_t ip_len = len - 14U;
    if ((ip[0] >> 4) != 4U) return;
    size_t ihl = static_cast<size_t>(ip[0] & 0x0FU) * 4U;
    if (ihl < 20U || ihl + 8U > ip_len || oyk_ipv4_checksum(ip, ihl) != 0U) return;
    if (ip[9] != OYK_IP_PROTO_UDP) return;
    oyk_u32 src_ip = 0;
    memcpy(&src_ip, ip + 12, 4);
    const oyk_u8* udp = ip + ihl;
    oyk_u16 src_port = bridge_rd_be16(udp);
    oyk_u16 dst_port = bridge_rd_be16(udp + 2);
    oyk_u16 udp_len = bridge_rd_be16(udp + 4);
    if (udp_len < 8U || ihl + udp_len > ip_len || dst_port != usb_net_port_) return;
    const oyk_u8* pay = udp + 8;
    size_t pay_len = static_cast<size_t>(udp_len - 8U);
    if (pay_len < 14U) return;
    OykFrame f;
    size_t ax_len = pay_len;
    if (pay_len >= 17U) {
        oyk_u16 fcs = oyk_crc16_fcs(pay, pay_len - 2U);
        oyk_u16 wire_fcs = static_cast<oyk_u16>(pay[pay_len - 2U]) |
                           (static_cast<oyk_u16>(pay[pay_len - 1U]) << 8);
        if (fcs == wire_fcs) ax_len = pay_len - 2U;
    }
    if (oyk_ax25_decode(pay, ax_len, &f)) {
        node_->on_rx_frame(usb_net_iface_, &f, src_ip, src_port, 0U);
    }
}

int PicoNetBridge::send_usb_net_axudp(const OykFrame* frame, oyk_u32 peer_ip, oyk_u16 peer_port) {
    if (!frame || usb_net_iface_ < 0 || peer_ip == 0UL || !pico_usb_host_net_attached()) return 0;
    size_t ax_len = oyk_ax25_encode(frame, eth_buf_ + 42U, sizeof(eth_buf_) - 44U);
    if (ax_len == 0U) return 0;
    oyk_u16 fcs = oyk_crc16_fcs(eth_buf_ + 42U, ax_len);
    eth_buf_[42U + ax_len] = static_cast<oyk_u8>(fcs & 0xFFU);
    eth_buf_[42U + ax_len + 1U] = static_cast<oyk_u8>((fcs >> 8) & 0xFFU);
    size_t pay_len = ax_len + 2U;
    size_t udp_len = 8U + pay_len;
    size_t total_len = 20U + udp_len;

    if (usb_net_peer_mac_known_) memcpy(eth_buf_, usb_net_peer_mac_, 6);
    else memset(eth_buf_, 0xFF, 6);
    memcpy(eth_buf_ + 6, usb_net_mac_, 6);
    eth_buf_[12] = 0x08U;
    eth_buf_[13] = 0x00U;

    oyk_u8* ip = eth_buf_ + 14U;
    memset(ip, 0, 20U);
    ip[0] = 0x45U;
    bridge_wr_be16(ip + 2, static_cast<oyk_u16>(total_len));
    bridge_wr_be16(ip + 4, usb_net_ip_id_++);
    ip[8] = 64U;
    ip[9] = OYK_IP_PROTO_UDP;
    memcpy(ip + 12, &usb_net_ip_, 4);
    memcpy(ip + 16, &peer_ip, 4);
    bridge_wr_be16(ip + 10, oyk_ipv4_checksum(ip, 20U));

    oyk_u8* udp = ip + 20U;
    bridge_wr_be16(udp, usb_net_port_);
    bridge_wr_be16(udp + 2, peer_port ? peer_port : usb_net_port_);
    bridge_wr_be16(udp + 4, static_cast<oyk_u16>(udp_len));
    bridge_wr_be16(udp + 6, 0U);
    return pico_usb_host_net_send_eth(eth_buf_, 42U + pay_len);
}

int PicoNetBridge::tx_callback_trampoline(int iface_idx, const OykFrame* frame,
                                          oyk_u32 peer_ip, oyk_u16 peer_port,
                                          oyk_u16 peer_handle, void* ctx) {
    PicoNetBridge* self = static_cast<PicoNetBridge*>(ctx);
    return self ? self->tx_frame(iface_idx, frame, peer_ip, peer_port, peer_handle) : 0;
}

int PicoNetBridge::tx_frame(int iface_index, const OykFrame* frame,
                            oyk_u32 peer_ip, oyk_u16 peer_port, oyk_u16 /*peer_handle*/) {
    if (!node_ || !frame || iface_index < 0 || iface_index >= node_->iface_count()) return 0;
    const OykIfaceConfig& ic = node_->iface(iface_index).cfg;

    if (strcmp(ic.type, "ppp") == 0) {
        int u = (iface_index == uart_iface_[1]) ? 1 : 0;
        if (peer_ip == 0) return 0;
        return ppp_[u].send_axudp(frame, peer_ip, peer_port ? peer_port : 10093U);
    }

    if (strcmp(ic.type, "usb-cdc-serial") == 0) {
        int us = (iface_index == usb_iface_[1]) ? 1 : 0;
        if (usb_role_[us] == 1) {
            if (peer_ip == 0) return 0;
            return usb_ppp_[us].send_axudp(frame, peer_ip, peer_port ? peer_port : 10093U);
        }
        size_t rlen = oyk_ax25_encode(frame, tx_raw_, sizeof(tx_raw_));
        if (rlen == 0) return 0;
        size_t pos = oyk_kiss_encode(ic.kiss_port, tx_raw_, rlen, tx_kiss_, sizeof(tx_kiss_));
        return (pos > 0 && pico_usb_host_cdc_write(us, tx_kiss_, pos) > 0) ? 1 : 0;
    }

    if (strcmp(ic.type, "usb-cdc-net") == 0) {
        return send_usb_net_axudp(frame, peer_ip, peer_port);
    }

    size_t rlen = oyk_ax25_encode(frame, tx_raw_, sizeof(tx_raw_));
    if (rlen == 0) return 0;

    if (strcmp(ic.type, "kiss-serial") == 0) {
        int u = (iface_index == uart_iface_[1]) ? 1 : 0;
        size_t pos = oyk_kiss_encode(ic.kiss_port, tx_raw_, rlen, tx_kiss_, sizeof(tx_kiss_));
        return (pos > 0 && pico_uart_write(u, tx_kiss_, pos) > 0) ? 1 : 0;
    }

    if (strcmp(ic.type, "kiss-bt") == 0 || strcmp(ic.type, "bluetooth") == 0) {
        size_t pos = oyk_kiss_encode(ic.kiss_port, tx_raw_, rlen, tx_kiss_, sizeof(tx_kiss_));
        return (pos > 0 && pico_radio_bt_send(tx_kiss_, pos) > 0) ? 1 : 0;
    }

    return 0;
}

const PicoBridgeSlot* PicoNetBridge::slot(int idx) const {
    if (idx < 0 || idx >= PICO_BRIDGE_MAX_SOCKETS) return NULL;
    return &slots_[idx];
}

int PicoNetBridge::active_uart_count() const {
    int n = 0;
    for (int u = 0; u < OYK_PICO_UART_COUNT; ++u) {
        if (uart_role_[u] != PICO_ROLE_UNUSED) ++n;
    }
    return n;
}

const OykPppLink* PicoNetBridge::ppp_link(int uart_idx) const {
    if (uart_idx < 0 || uart_idx >= OYK_PICO_UART_COUNT) return NULL;
    return &ppp_[uart_idx];
}

const OykPppLink* PicoNetBridge::usb_ppp_link(int slot) const {
    if (slot < 0 || slot >= PICO_USB_CDC_MAX_SLOTS) return NULL;
    return &usb_ppp_[slot];
}

const PicoRadioState* PicoNetBridge::radio_state() const {
    return pico_radio_state();
}

void PicoNetBridge::format_short_radio_status(char* out, size_t out_sz) const {
    if (!out || out_sz == 0) return;
    const PicoRadioState* rs = pico_radio_state();
    if (!rs->module_present) {
        strncpy(out, "NONE", out_sz - 1);
    } else if (rs->wifi_connected && rs->bt_enabled) {
        strncpy(out, "WF+BT", out_sz - 1);
    } else if (rs->wifi_connected) {
        strncpy(out, "WIFI", out_sz - 1);
    } else if (rs->bt_enabled) {
        strncpy(out, "BT", out_sz - 1);
    } else {
        strncpy(out, "READY", out_sz - 1);
    }
    out[out_sz - 1] = '\0';
}
