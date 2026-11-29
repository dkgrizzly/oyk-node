/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

#ifndef OYK_PICO_NET_BRIDGE_HPP
#define OYK_PICO_NET_BRIDGE_HPP

#include "oyk_pico_config.h"
#include "oyk_portable.hpp"
#include "board_pico.hpp"
#include "oyk_ppp.hpp"
#include "pico_radio.hpp"
#include "pico_usb_host.hpp"

#define PICO_BRIDGE_MAX_SOCKETS 8

struct PicoBridgeSlot {
    int used;
    int iface_index;
    int is_axudp;
    int is_axip;
    int is_kiss_tcp;
    int is_telnet;
    int is_bt_kiss;
    int is_usb_cdc_serial;
    int is_usb_cdc_net;
    int usb_slot;
    oyk_u16 listen_port;
    int attached_uart;
    int active;
    char status[48];
};

class PicoNetBridge {
public:
    PicoNetBridge();
    ~PicoNetBridge();

    void init(OykPortableNode* node, const PicoRadioConfig* radio_cfg, int sim_rm2_present);
    void reconfig();
    void poll(oyk_u32 now_ms);

    static int tx_callback_trampoline(int iface_idx, const OykFrame* frame,
                                      oyk_u32 peer_ip, oyk_u16 peer_port,
                                      oyk_u16 peer_handle, void* ctx);
    int tx_frame(int iface_index, const OykFrame* frame,
                 oyk_u32 peer_ip, oyk_u16 peer_port, oyk_u16 peer_handle);

    const PicoBridgeSlot* slot(int idx) const;
    int active_uart_count() const;
    const OykPppLink* ppp_link(int uart_idx) const;
    const OykPppLink* usb_ppp_link(int slot) const;
    const PicoRadioState* radio_state() const;
    void format_short_radio_status(char* out, size_t out_sz) const;

    void sim_feed_uart_bytes(int uart_idx, const oyk_u8* data, size_t len, oyk_u32 now_ms);
    void sim_inject_bt_kiss(const oyk_u8* data, size_t len);

private:
    static void ppp_ax25_rx_trampoline0(int is_axip, const OykFrame* frame,
                                        oyk_u32 src_ip_net, oyk_u16 src_port_host, void* ctx);
    static void ppp_ax25_rx_trampoline1(int is_axip, const OykFrame* frame,
                                        oyk_u32 src_ip_net, oyk_u16 src_port_host, void* ctx);
    static size_t ppp_serial_tx0(const oyk_u8* data, size_t len, void* ctx);
    static size_t ppp_serial_tx1(const oyk_u8* data, size_t len, void* ctx);
    static void usb_ppp_rx0(int is_axip, const OykFrame* frame,
                            oyk_u32 src_ip_net, oyk_u16 src_port_host, void* ctx);
    static void usb_ppp_rx1(int is_axip, const OykFrame* frame,
                            oyk_u32 src_ip_net, oyk_u16 src_port_host, void* ctx);
    static size_t usb_ppp_tx0(const oyk_u8* data, size_t len, void* ctx);
    static size_t usb_ppp_tx1(const oyk_u8* data, size_t len, void* ctx);
    static void bt_kiss_rx_trampoline(const oyk_u8* data, size_t len, void* ctx);

    void on_ppp_ax25_rx(int uart_idx, int is_axip, const OykFrame* frame,
                        oyk_u32 src_ip_net, oyk_u16 src_port_host);
    void on_usb_ppp_rx(int slot, int is_axip, const OykFrame* frame,
                       oyk_u32 src_ip_net, oyk_u16 src_port_host);
    void on_kiss_byte(int iface_idx, oyk_u8 b);
    void on_usb_kiss_byte(int slot, oyk_u8 b);
    void on_usb_eth_rx(const oyk_u8* eth, size_t len);
    int  send_usb_net_axudp(const OykFrame* frame, oyk_u32 peer_ip, oyk_u16 peer_port);

    OykPortableNode* node_;
    PicoRadioConfig radio_cfg_;
    PicoBridgeSlot slots_[PICO_BRIDGE_MAX_SOCKETS];
    OykPppLink ppp_[OYK_PICO_UART_COUNT];
    int uart_role_[OYK_PICO_UART_COUNT];
    int uart_iface_[OYK_PICO_UART_COUNT];
    OykKissDecoder uart_kiss_[OYK_PICO_UART_COUNT];
    OykPppLink usb_ppp_[PICO_USB_CDC_MAX_SLOTS];
    int usb_iface_[PICO_USB_CDC_MAX_SLOTS];
    int usb_role_[PICO_USB_CDC_MAX_SLOTS]; /* 0=unused, 1=ppp, 2=kiss */
    OykKissDecoder usb_kiss_[PICO_USB_CDC_MAX_SLOTS];
    int usb_net_iface_;
    oyk_u16 usb_net_port_;
    oyk_u32 usb_net_ip_;
    oyk_u16 usb_net_ip_id_;
    oyk_u8 usb_net_mac_[6];
    oyk_u8 usb_net_peer_mac_[6];
    int usb_net_peer_mac_known_;
    OykKissDecoder bt_kiss_;
    int bt_iface_idx_;
    oyk_u8 eth_buf_[1540];
    oyk_u8 tx_raw_[512];
    oyk_u8 tx_kiss_[1050];
};

#endif /* OYK_PICO_NET_BRIDGE_HPP */
