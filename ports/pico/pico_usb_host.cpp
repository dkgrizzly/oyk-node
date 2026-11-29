/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

#include "pico_usb_host.hpp"

#include <string.h>

static void write_le16(oyk_u8* p, oyk_u16 v) {
    p[0] = static_cast<oyk_u8>(v & 0xFFU);
    p[1] = static_cast<oyk_u8>((v >> 8) & 0xFFU);
}

static void write_le32(oyk_u8* p, oyk_u32 v) {
    p[0] = static_cast<oyk_u8>(v & 0xFFUL);
    p[1] = static_cast<oyk_u8>((v >> 8) & 0xFFUL);
    p[2] = static_cast<oyk_u8>((v >> 16) & 0xFFUL);
    p[3] = static_cast<oyk_u8>((v >> 24) & 0xFFUL);
}

static oyk_u16 read_le16(const oyk_u8* p) {
    return static_cast<oyk_u16>(p[0]) | (static_cast<oyk_u16>(p[1]) << 8);
}

size_t pico_usb_ncm16_wrap(const oyk_u8* eth_frame, size_t eth_len,
                           oyk_u16 seq, oyk_u8* out, size_t out_cap) {
    const size_t hdr_len = 28U;
    if (!eth_frame || !out || eth_len < 14U || hdr_len + eth_len > out_cap) return 0U;
    memset(out, 0, hdr_len);
    write_le32(out + 0, 0x484D434EUL); /* NTH16 "NCMH" */
    write_le16(out + 4, 12U);
    write_le16(out + 6, seq);
    write_le16(out + 8, static_cast<oyk_u16>(hdr_len + eth_len));
    write_le16(out + 10, 12U);

    write_le32(out + 12, 0x304D434EUL); /* NDP16 "NCM0" */
    write_le16(out + 16, 16U);
    write_le16(out + 18, 0U);
    write_le16(out + 20, static_cast<oyk_u16>(hdr_len));
    write_le16(out + 22, static_cast<oyk_u16>(eth_len));
    write_le16(out + 24, 0U);
    write_le16(out + 26, 0U);

    memcpy(out + hdr_len, eth_frame, eth_len);
    return hdr_len + eth_len;
}

size_t pico_usb_ncm16_unwrap(const oyk_u8* ntb, size_t ntb_len,
                             oyk_u8* eth_out, size_t eth_cap) {
    if (!ntb || !eth_out || ntb_len < 28U) return 0U;
    if (ntb[0] != 'N' || ntb[1] != 'C' || ntb[2] != 'M' || ntb[3] != 'H') return 0U;
    oyk_u16 nth_len = read_le16(ntb + 4);
    oyk_u16 blk_len = read_le16(ntb + 8);
    oyk_u16 ndp_idx = read_le16(ntb + 10);
    if (nth_len < 12U || blk_len > ntb_len || static_cast<size_t>(ndp_idx) + 16U > ntb_len) return 0U;
    const oyk_u8* ndp = ntb + ndp_idx;
    if (ndp[0] != 'N' || ndp[1] != 'C' || ndp[2] != 'M' || ndp[3] != '0') return 0U;
    oyk_u16 ndp_len = read_le16(ndp + 4);
    if (ndp_len < 16U || static_cast<size_t>(ndp_idx) + ndp_len > ntb_len) return 0U;
    oyk_u16 dg_idx = read_le16(ndp + 8);
    oyk_u16 dg_len = read_le16(ndp + 10);
    if (dg_idx == 0U || dg_len < 14U) return 0U;
    if (static_cast<size_t>(dg_idx) + dg_len > ntb_len || dg_len > eth_cap) return 0U;
    memcpy(eth_out, ntb + dg_idx, dg_len);
    return dg_len;
}

struct PicoCdcRxQueue {
    oyk_u8 buf[512];
    size_t head;
    size_t tail;
    size_t count;
};

static void q_reset(PicoCdcRxQueue* q) {
    memset(q, 0, sizeof(*q));
}

static void q_push(PicoCdcRxQueue* q, const oyk_u8* d, size_t len) {
    for (size_t i = 0; i < len; ++i) {
        if (q->count >= sizeof(q->buf)) break;
        q->buf[q->head] = d[i];
        q->head = (q->head + 1U) % sizeof(q->buf);
        q->count++;
    }
}

static size_t q_pop(PicoCdcRxQueue* q, oyk_u8* out, size_t cap) {
    size_t n = 0U;
    while (n < cap && q->count > 0U) {
        out[n++] = q->buf[q->tail];
        q->tail = (q->tail + 1U) % sizeof(q->buf);
        q->count--;
    }
    return n;
}

static int s_usba_enabled = 0;
static int s_usba_sim_devs = 0;
static int s_cdc_attached[PICO_USB_CDC_MAX_SLOTS] = {0, 0};
static PicoCdcRxQueue s_cdc_rx_q[PICO_USB_CDC_MAX_SLOTS];
static PicoCdcRxQueue s_cdc_sim_tx_q[PICO_USB_CDC_MAX_SLOTS];

static int s_net_attached = 0;
static int s_net_is_ncm = 1;
static oyk_u16 s_ncm_seq = 0U;
static oyk_u8 s_net_rx_buf[1600];
static size_t s_net_rx_len = 0U;
static oyk_u8 s_net_sim_tx_buf[1600];
static size_t s_net_sim_tx_len = 0U;

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE && defined(OYK_PICO_IS_PICOTERM) && OYK_PICO_IS_PICOTERM

extern "C" {
#include "tusb.h"
#include "host/usbh_pvt.h"
#include "pio_usb.h"
#include "hardware/dma.h"
typedef void (*OykUsbAHidReportFn)(int is_kbd, const uint8_t* report, int len, void* ctx);
void pico_usba_ll_poll(OykUsbAHidReportFn cb, void* ctx);
int  pico_usba_ll_device_count(void);
}

static int s_tuh_inited = 0;
static int s_usba_pio_inited = 0;
static int s_usba_tx_dma = -1;

/* Minimal TinyUSB CDC-NCM / CDC-ECM host class driver for rhport 0 */
static oyk_u8 s_ncm_dev_addr = 0U;
static oyk_u8 s_ncm_data_itf = 0U;
static oyk_u8 s_ncm_ep_in = 0U;
static oyk_u8 s_ncm_ep_out = 0U;
static oyk_u8 s_ncm_rx_pending = 0U;
static oyk_u8 s_ncm_tx_busy = 0U;
static oyk_u8 s_ncm_rx_dma[1600];
static oyk_u8 s_ncm_tx_dma[1600];

static void ncm_arm_rx() {
    if (!s_net_attached || !s_ncm_dev_addr || !s_ncm_ep_in || s_ncm_rx_pending) return;
    if (usbh_edpt_claim(s_ncm_dev_addr, s_ncm_ep_in)) {
        if (usbh_edpt_xfer(s_ncm_dev_addr, s_ncm_ep_in, s_ncm_rx_dma, sizeof(s_ncm_rx_dma))) {
            s_ncm_rx_pending = 1U;
        } else {
            usbh_edpt_release(s_ncm_dev_addr, s_ncm_ep_in);
        }
    }
}

extern "C" {

void tuh_cdc_mount_cb(uint8_t idx) {
    if (idx < PICO_USB_CDC_MAX_SLOTS) {
        s_cdc_attached[idx] = 1;
        q_reset(&s_cdc_rx_q[idx]);
    }
}

void tuh_cdc_umount_cb(uint8_t idx) {
    if (idx < PICO_USB_CDC_MAX_SLOTS) {
        s_cdc_attached[idx] = 0;
    }
}

void tuh_cdc_rx_cb(uint8_t idx) {
    if (idx >= PICO_USB_CDC_MAX_SLOTS) return;
    oyk_u8 tmp[64];
    uint32_t avail = tuh_cdc_read_available(idx);
    while (avail > 0) {
        uint32_t got = tuh_cdc_read(idx, tmp, sizeof(tmp));
        if (got == 0) break;
        q_push(&s_cdc_rx_q[idx], tmp, static_cast<size_t>(got));
        avail = tuh_cdc_read_available(idx);
    }
}

static bool oyk_ncm_drv_init(void) { return true; }
static bool oyk_ncm_drv_deinit(void) {
    s_ncm_dev_addr = 0U;
    s_net_attached = 0;
    return true;
}

static bool oyk_ncm_drv_open(uint8_t /*rhport*/, uint8_t dev_addr,
                             tusb_desc_interface_t const* itf_desc, uint16_t max_len) {
    if (!itf_desc) return false;
    /* Claim CDC Control subclass 0x06 (ECM) or 0x0D (NCM) */
    if (itf_desc->bInterfaceClass != TUSB_CLASS_CDC ||
        (itf_desc->bInterfaceSubClass != 0x0DU && itf_desc->bInterfaceSubClass != 0x06U)) {
        return false;
    }
    if (s_ncm_dev_addr != 0U) return false;

    const uint8_t* p = reinterpret_cast<const uint8_t*>(itf_desc);
    const uint8_t* end = p + max_len;
    oyk_u8 data_itf = 0U;
    oyk_u8 ep_in = 0U;
    oyk_u8 ep_out = 0U;
    int in_data_alt = 0;

    while (p < end && p[0] >= 2U && (p + p[0]) <= end) {
        if (p[1] == TUSB_DESC_INTERFACE) {
            const tusb_desc_interface_t* id = reinterpret_cast<const tusb_desc_interface_t*>(p);
            if (id->bInterfaceClass == TUSB_CLASS_CDC_DATA) {
                data_itf = id->bInterfaceNumber;
                in_data_alt = (id->bNumEndpoints >= 2U) ? 1 : 0;
            } else if (id != itf_desc) {
                in_data_alt = 0;
            }
        } else if (in_data_alt && p[1] == TUSB_DESC_ENDPOINT) {
            const tusb_desc_endpoint_t* ep = reinterpret_cast<const tusb_desc_endpoint_t*>(p);
            if (ep->bmAttributes.xfer == TUSB_XFER_BULK) {
                if (tu_edpt_dir(ep->bEndpointAddress) == TUSB_DIR_IN) {
                    if (tuh_edpt_open(dev_addr, ep)) ep_in = ep->bEndpointAddress;
                } else {
                    if (tuh_edpt_open(dev_addr, ep)) ep_out = ep->bEndpointAddress;
                }
            }
        }
        p = tu_desc_next(p);
    }

    if (!ep_in || !ep_out) return false;
    s_ncm_dev_addr = dev_addr;
    s_ncm_data_itf = data_itf;
    s_ncm_ep_in = ep_in;
    s_ncm_ep_out = ep_out;
    s_ncm_rx_pending = 0U;
    s_ncm_tx_busy = 0U;
    s_net_is_ncm = (itf_desc->bInterfaceSubClass == 0x0DU) ? 1 : 0;
    s_net_attached = 1;
    return true;
}

static bool oyk_ncm_drv_set_config(uint8_t dev_addr, uint8_t itf_num) {
    ncm_arm_rx();
    usbh_driver_set_config_complete(dev_addr, itf_num);
    return true;
}

static bool oyk_ncm_drv_xfer_cb(uint8_t dev_addr, uint8_t ep_addr,
                                xfer_result_t result, uint32_t xferred_bytes) {
    if (dev_addr != s_ncm_dev_addr) return false;
    if (ep_addr == s_ncm_ep_in) {
        s_ncm_rx_pending = 0U;
        if (result == XFER_RESULT_SUCCESS && xferred_bytes > 0U && xferred_bytes <= sizeof(s_net_rx_buf)) {
            if (s_net_rx_len == 0U) {
                memcpy(s_net_rx_buf, s_ncm_rx_dma, xferred_bytes);
                s_net_rx_len = static_cast<size_t>(xferred_bytes);
            }
        }
        ncm_arm_rx();
    } else if (ep_addr == s_ncm_ep_out) {
        s_ncm_tx_busy = 0U;
    }
    return true;
}

static void oyk_ncm_drv_close(uint8_t dev_addr) {
    if (dev_addr == s_ncm_dev_addr) {
        s_ncm_dev_addr = 0U;
        s_ncm_ep_in = 0U;
        s_ncm_ep_out = 0U;
        s_ncm_rx_pending = 0U;
        s_ncm_tx_busy = 0U;
        s_net_attached = 0;
    }
}

static const usbh_class_driver_t k_oyk_ncm_driver = {
    "CDC-NCM/ECM",
    oyk_ncm_drv_init,
    oyk_ncm_drv_deinit,
    oyk_ncm_drv_open,
    oyk_ncm_drv_set_config,
    oyk_ncm_drv_xfer_cb,
    oyk_ncm_drv_close
};

usbh_class_driver_t const* usbh_app_driver_get_cb(uint8_t* driver_count) {
    *driver_count = 1U;
    return &k_oyk_ncm_driver;
}

} /* extern "C" */

static void usba_hid_report_cb(int is_kbd, const uint8_t* report, int len, void* ctx) {
    PicoTermInput* input = static_cast<PicoTermInput*>(ctx);
    if (!input || !report) return;
    if (is_kbd && len >= 8) {
        input->on_usb_hid_kbd_report(report);
    } else if (!is_kbd && len >= 3) {
        int dx = static_cast<int>(static_cast<signed char>(report[1]));
        int dy = static_cast<int>(static_cast<signed char>(report[2]));
        input->on_usb_hid_mouse_report(report[0], dx, dy);
    }
}

static void usba_poll_hid(PicoTermInput* input) {
    if (!s_usba_pio_inited) return;
    pico_usba_ll_poll(input ? usba_hid_report_cb : NULL, input);
}

void pico_usb_host_init() {
    for (int i = 0; i < PICO_USB_CDC_MAX_SLOTS; ++i) {
        s_cdc_attached[i] = 0;
        q_reset(&s_cdc_rx_q[i]);
        q_reset(&s_cdc_sim_tx_q[i]);
    }
    s_net_attached = 0;
    s_net_rx_len = 0U;
    if (!s_tuh_inited) {
        s_tuh_inited = 1;
        tuh_init(0);
    }
}

void pico_usb_host_set_usba_enabled(int enabled) {
    int want = enabled ? 1 : 0;
    if (want == s_usba_enabled) return;
    s_usba_enabled = want;
    if (want) {
        if (!s_usba_pio_inited) {
            if (s_usba_tx_dma < 0) s_usba_tx_dma = dma_claim_unused_channel(true);
            pio_usb_configuration_t cfg = PIO_USB_DEFAULT_CONFIG;
            cfg.pin_dp = OYK_PICOTERM_USB_DP_PIN;
            cfg.pinout = PIO_USB_PINOUT_DPDM;
            cfg.pio_tx_num = 1;
            cfg.sm_tx = 0;
            cfg.tx_ch = static_cast<uint8_t>(s_usba_tx_dma);
            cfg.pio_rx_num = 1;
            cfg.sm_rx = 1;
            cfg.sm_eop = 2;
            pio_usb_host_init(&cfg);
            s_usba_pio_inited = 1;
        } else {
            pio_usb_host_restart();
        }
    } else if (s_usba_pio_inited) {
        pio_usb_host_stop();
    }
}

void pico_usb_host_poll(PicoTermInput* usba_input) {
    if (s_tuh_inited) tuh_task();
    if (s_usba_enabled) usba_poll_hid(usba_input);
}

int pico_usb_host_usba_device_count() {
    if (!s_usba_pio_inited) return 0;
    return pico_usba_ll_device_count();
}

size_t pico_usb_host_cdc_write(int slot, const oyk_u8* data, size_t len) {
    if (slot < 0 || slot >= PICO_USB_CDC_MAX_SLOTS || !data || len == 0) return 0U;
    if (!s_cdc_attached[slot] || !tuh_cdc_mounted(static_cast<uint8_t>(slot))) return 0U;
    uint32_t wrote = tuh_cdc_write(static_cast<uint8_t>(slot), data, static_cast<uint32_t>(len));
    tuh_cdc_write_flush(static_cast<uint8_t>(slot));
    return static_cast<size_t>(wrote);
}

size_t pico_usb_host_cdc_read(int slot, oyk_u8* out, size_t cap) {
    if (slot < 0 || slot >= PICO_USB_CDC_MAX_SLOTS || !out || cap == 0) return 0U;
    return q_pop(&s_cdc_rx_q[slot], out, cap);
}

int pico_usb_host_net_send_eth(const oyk_u8* eth_frame, size_t eth_len) {
    if (!s_net_attached || !s_ncm_dev_addr || !s_ncm_ep_out || s_ncm_tx_busy) return 0;
    if (!eth_frame || eth_len < 14U || eth_len > 1518U) return 0;
    size_t send_len = eth_len;
    if (s_net_is_ncm) {
        send_len = pico_usb_ncm16_wrap(eth_frame, eth_len, s_ncm_seq++,
                                       s_ncm_tx_dma, sizeof(s_ncm_tx_dma));
        if (send_len == 0U) return 0;
    } else {
        memcpy(s_ncm_tx_dma, eth_frame, eth_len);
    }
    if (!usbh_edpt_claim(s_ncm_dev_addr, s_ncm_ep_out)) return 0;
    if (!usbh_edpt_xfer(s_ncm_dev_addr, s_ncm_ep_out, s_ncm_tx_dma, static_cast<uint16_t>(send_len))) {
        usbh_edpt_release(s_ncm_dev_addr, s_ncm_ep_out);
        return 0;
    }
    s_ncm_tx_busy = 1U;
    return 1;
}

size_t pico_usb_host_net_poll_eth(oyk_u8* eth_out, size_t eth_cap) {
    if (!s_net_attached || !eth_out || eth_cap == 0 || s_net_rx_len == 0U) return 0U;
    size_t len = s_net_rx_len;
    s_net_rx_len = 0U;
    if (s_net_is_ncm) {
        return pico_usb_ncm16_unwrap(s_net_rx_buf, len, eth_out, eth_cap);
    }
    size_t cp = (len <= eth_cap) ? len : eth_cap;
    memcpy(eth_out, s_net_rx_buf, cp);
    return cp;
}

#else

/* Host simulation stubs + non-picoTerm Pico fallback */
void pico_usb_host_init() {
    pico_usb_host_sim_reset();
}

void pico_usb_host_set_usba_enabled(int enabled) {
    s_usba_enabled = enabled ? 1 : 0;
}

void pico_usb_host_poll(PicoTermInput* /*usba_input*/) {}

int pico_usb_host_usba_device_count() {
    return s_usba_enabled ? s_usba_sim_devs : 0;
}

size_t pico_usb_host_cdc_write(int slot, const oyk_u8* data, size_t len) {
    if (slot < 0 || slot >= PICO_USB_CDC_MAX_SLOTS || !s_cdc_attached[slot] || !data || len == 0) return 0U;
    q_push(&s_cdc_sim_tx_q[slot], data, len);
    return len;
}

size_t pico_usb_host_cdc_read(int slot, oyk_u8* out, size_t cap) {
    if (slot < 0 || slot >= PICO_USB_CDC_MAX_SLOTS || !out || cap == 0) return 0U;
    return q_pop(&s_cdc_rx_q[slot], out, cap);
}

int pico_usb_host_net_send_eth(const oyk_u8* eth_frame, size_t eth_len) {
    if (!s_net_attached || !eth_frame || eth_len < 14U || eth_len > 1518U) return 0;
    if (s_net_is_ncm) {
        s_net_sim_tx_len = pico_usb_ncm16_wrap(eth_frame, eth_len, s_ncm_seq++,
                                               s_net_sim_tx_buf, sizeof(s_net_sim_tx_buf));
        return (s_net_sim_tx_len > 0U) ? 1 : 0;
    }
    memcpy(s_net_sim_tx_buf, eth_frame, eth_len);
    s_net_sim_tx_len = eth_len;
    return 1;
}

size_t pico_usb_host_net_poll_eth(oyk_u8* eth_out, size_t eth_cap) {
    if (!s_net_attached || !eth_out || eth_cap == 0 || s_net_rx_len == 0U) return 0U;
    size_t len = s_net_rx_len;
    s_net_rx_len = 0U;
    if (s_net_is_ncm) {
        return pico_usb_ncm16_unwrap(s_net_rx_buf, len, eth_out, eth_cap);
    }
    size_t cp = (len <= eth_cap) ? len : eth_cap;
    memcpy(eth_out, s_net_rx_buf, cp);
    return cp;
}

#endif

int pico_usb_host_usba_enabled() {
    return s_usba_enabled;
}

int pico_usb_host_cdc_attached(int slot) {
    if (slot < 0 || slot >= PICO_USB_CDC_MAX_SLOTS) return 0;
    return s_cdc_attached[slot];
}

int pico_usb_host_net_attached() {
    return s_net_attached;
}

int pico_usb_host_net_is_ncm() {
    return s_net_is_ncm;
}

void pico_usb_host_sim_reset() {
    s_usba_enabled = 0;
    s_usba_sim_devs = 0;
    for (int i = 0; i < PICO_USB_CDC_MAX_SLOTS; ++i) {
        s_cdc_attached[i] = 0;
        q_reset(&s_cdc_rx_q[i]);
        q_reset(&s_cdc_sim_tx_q[i]);
    }
    s_net_attached = 0;
    s_net_is_ncm = 1;
    s_ncm_seq = 0U;
    s_net_rx_len = 0U;
    s_net_sim_tx_len = 0U;
}

void pico_usb_host_sim_attach_cdc_serial(int slot, int attached) {
    if (slot >= 0 && slot < PICO_USB_CDC_MAX_SLOTS) s_cdc_attached[slot] = attached ? 1 : 0;
}

void pico_usb_host_sim_feed_cdc_rx(int slot, const oyk_u8* data, size_t len) {
    if (slot >= 0 && slot < PICO_USB_CDC_MAX_SLOTS && data && len > 0U) {
        q_push(&s_cdc_rx_q[slot], data, len);
    }
}

size_t pico_usb_host_sim_pop_cdc_tx(int slot, oyk_u8* out, size_t cap) {
    if (slot < 0 || slot >= PICO_USB_CDC_MAX_SLOTS || !out || cap == 0) return 0U;
    return q_pop(&s_cdc_sim_tx_q[slot], out, cap);
}

void pico_usb_host_sim_attach_cdc_net(int attached, int is_ncm) {
    s_net_attached = attached ? 1 : 0;
    s_net_is_ncm = is_ncm ? 1 : 0;
}

void pico_usb_host_sim_feed_net_rx(const oyk_u8* raw_usb, size_t len) {
    if (!raw_usb || len == 0 || len > sizeof(s_net_rx_buf)) return;
    memcpy(s_net_rx_buf, raw_usb, len);
    s_net_rx_len = len;
}

size_t pico_usb_host_sim_pop_net_tx(oyk_u8* out, size_t cap) {
    if (!out || cap == 0 || s_net_sim_tx_len == 0U) return 0U;
    size_t cp = (s_net_sim_tx_len <= cap) ? s_net_sim_tx_len : cap;
    memcpy(out, s_net_sim_tx_buf, cp);
    s_net_sim_tx_len = 0U;
    return cp;
}

void pico_usb_host_sim_set_usba_devices(int count) {
    s_usba_sim_devs = count;
}
