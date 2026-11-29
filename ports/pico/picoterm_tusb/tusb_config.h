/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

#ifndef OYK_PICOTERM_TUSB_CONFIG_H
#define OYK_PICOTERM_TUSB_CONFIG_H

#ifdef __cplusplus
extern "C" {
#endif

#ifndef CFG_TUSB_MCU
#define CFG_TUSB_MCU OPT_MCU_RP2040
#endif

#ifndef CFG_TUSB_OS
#define CFG_TUSB_OS OPT_OS_PICO
#endif

#ifndef CFG_TUSB_DEBUG
#define CFG_TUSB_DEBUG 0
#endif

/* MicroUSB rhport 0 operates strictly in USB Host mode on picoTerm */
#define CFG_TUSB_RHPORT0_MODE      OPT_MODE_HOST
#define BOARD_TUH_RHPORT           0
#define BOARD_TUH_MAX_SPEED        OPT_MODE_FULL_SPEED

#define CFG_TUH_ENABLED            1
#define CFG_TUH_RPI_PIO_USB        0
#define CFG_TUH_MAX3421            0

#define CFG_TUH_ENUMERATION_BUFSIZE 256
#define CFG_TUH_HUB                1
#define CFG_TUH_DEVICE_MAX         4
#define CFG_TUH_ENDPOINT_MAX       8
#define CFG_TUH_INTERFACE_MAX      8
#define CFG_TUH_API_EDPT_XFER      1

#define CFG_TUH_CDC                2
#define CFG_TUH_CDC_FTDI           1
#define CFG_TUH_CDC_CP210X         1
#define CFG_TUH_CDC_CH34X          1
#define CFG_TUH_CDC_RX_BUFSIZE     256
#define CFG_TUH_CDC_TX_BUFSIZE     256

#define CFG_TUH_HID                0
#define CFG_TUH_MSC                0
#define CFG_TUH_VENDOR             0

#ifdef __cplusplus
}
#endif

#endif /* OYK_PICOTERM_TUSB_CONFIG_H */
