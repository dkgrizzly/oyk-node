/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

#ifndef OYK_PICO_USB_HOST_HPP
#define OYK_PICO_USB_HOST_HPP

#include "oyk_pico_config.h"
#include "oyk_portable.hpp"
#include "pico_picoterm_input.hpp"

/*
 * Simultaneous Dual-Host USB Controller for picoTerm (pT):
 *   - MicroUSB (rhport 0, Native TinyUSB Host): usb-cdc-serial (ACM/FTDI/CP210x/CH34x)
 *     + usb-cdc-net (CDC-NCM / CDC-ECM Ethernet networking)
 *   - USB-A Socket J10 (GP14 D+ / GP15 D-, Standalone Pico-PIO-USB on PIO1):
 *     HID Keyboard + Mouse + USB Hub (strictly active when USB-A mode selected)
 */

#define PICO_USB_CDC_MAX_SLOTS 2

void   pico_usb_host_init();
void   pico_usb_host_poll(PicoTermInput* usba_input);

void   pico_usb_host_set_usba_enabled(int enabled);
int    pico_usb_host_usba_enabled();
int    pico_usb_host_usba_device_count();

/* MicroUSB Host CDC-Serial (usb0, usb1) */
int    pico_usb_host_cdc_attached(int slot);
size_t pico_usb_host_cdc_write(int slot, const oyk_u8* data, size_t len);
size_t pico_usb_host_cdc_read(int slot, oyk_u8* out, size_t cap);

/* MicroUSB Host CDC-NCM / CDC-ECM Network */
int    pico_usb_host_net_attached();
int    pico_usb_host_net_is_ncm();
int    pico_usb_host_net_send_eth(const oyk_u8* eth_frame, size_t eth_len);
size_t pico_usb_host_net_poll_eth(oyk_u8* eth_out, size_t eth_cap);

/* NCM16 helpers (usable across host tests) */
size_t pico_usb_ncm16_wrap(const oyk_u8* eth_frame, size_t eth_len,
                           oyk_u16 seq, oyk_u8* out, size_t out_cap);
size_t pico_usb_ncm16_unwrap(const oyk_u8* ntb, size_t ntb_len,
                             oyk_u8* eth_out, size_t eth_cap);

/* Host unit-test simulation API */
void   pico_usb_host_sim_reset();
void   pico_usb_host_sim_attach_cdc_serial(int slot, int attached);
void   pico_usb_host_sim_feed_cdc_rx(int slot, const oyk_u8* data, size_t len);
size_t pico_usb_host_sim_pop_cdc_tx(int slot, oyk_u8* out, size_t cap);
void   pico_usb_host_sim_attach_cdc_net(int attached, int is_ncm);
void   pico_usb_host_sim_feed_net_rx(const oyk_u8* raw_usb, size_t len);
size_t pico_usb_host_sim_pop_net_tx(oyk_u8* out, size_t cap);
void   pico_usb_host_sim_set_usba_devices(int count);

#endif /* OYK_PICO_USB_HOST_HPP */
