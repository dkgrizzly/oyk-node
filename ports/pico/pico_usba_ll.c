/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

#include "pico/stdlib.h"
#include "pio_usb.h"
#include "pio_usb_ll.h"
#include "usb_definitions.h"

#include <string.h>

typedef void (*OykUsbAHidReportFn)(int is_kbd, const uint8_t* report, int len, void* ctx);

#define OYK_USBA_MAX_HID_EPS 8

typedef struct {
    bool active;
    uint8_t dev_addr;
    uint8_t ep_addr;
    uint8_t is_kbd;
} OykUsbAHidEp;

typedef struct {
    bool in_use;
    bool is_hub;
    uint8_t hub_ports;
    uint32_t last_hub_poll_ms;
} OykUsbADevExtra;

static OykUsbADevExtra s_dev_extra[PIO_USB_DEVICE_CNT];
static OykUsbAHidEp s_hid_eps[OYK_USBA_MAX_HID_EPS];
static uint8_t s_ep0_buf[256];
static uint8_t s_next_addr = 1U;

static void close_device_slot(int slot_idx) {
    if (slot_idx < 0 || slot_idx >= PIO_USB_DEVICE_CNT) return;
    usb_device_t* dev = &pio_usb_device[slot_idx];
    uint8_t addr = dev->address;
    if (dev->connected) {
        for (int e = 0; e < OYK_USBA_MAX_HID_EPS; ++e) {
            if (s_hid_eps[e].active && s_hid_eps[e].dev_addr == addr) {
                pio_usb_host_endpoint_close(0, addr, s_hid_eps[e].ep_addr);
                memset(&s_hid_eps[e], 0, sizeof(s_hid_eps[e]));
            }
        }
        pio_usb_host_endpoint_close(0, addr, 0x00U);
        pio_usb_host_endpoint_close(0, 0x00U, 0x00U);
        for (int p = 0; p < PIO_USB_HUB_PORT_CNT; ++p) {
            if (dev->child_devices[p] != 0U) {
                for (int c = 0; c < PIO_USB_DEVICE_CNT; ++c) {
                    if (pio_usb_device[c].connected && pio_usb_device[c].address == dev->child_devices[p]) {
                        close_device_slot(c);
                    }
                }
            }
        }
    }
    memset(dev, 0, sizeof(*dev));
    memset(&s_dev_extra[slot_idx], 0, sizeof(s_dev_extra[slot_idx]));
}

static void reset_all_devices(void) {
    for (int i = 0; i < PIO_USB_DEVICE_CNT; ++i) {
        close_device_slot(i);
    }
    memset(s_hid_eps, 0, sizeof(s_hid_eps));
    s_next_addr = 1U;
}

static bool ctrl_xfer(usb_device_t* dev, const uint8_t req[8], void* rx_buf, uint16_t rx_len) {
    if (!dev) return false;
    uint8_t req_copy[8];
    memcpy(req_copy, req, 8);
    control_pipe_t* pipe = &dev->control_pipe;
    memset(pipe, 0, sizeof(*pipe));
    pipe->stage = STAGE_SETUP;
    pipe->operation = (req_copy[0] & 0x80U) ? CONTROL_IN : CONTROL_OUT;
    pipe->rx_buffer = (uint8_t*)rx_buf;
    pipe->request_length = rx_len;

    if (!pio_usb_host_send_setup(0, dev->address, req_copy)) {
        return false;
    }

    uint32_t waited = 0U;
    while ((pipe->operation == CONTROL_IN || pipe->operation == CONTROL_OUT) && waited < 250U) {
        sleep_ms(1);
        ++waited;
    }
    return pipe->operation == CONTROL_COMPLETE;
}

static bool open_ep0(uint8_t addr, uint8_t mps, bool need_pre) {
    uint8_t ep0_desc[7] = {7U, DESC_TYPE_ENDPOINT, 0x00U, EP_ATTR_CONTROL, mps ? mps : 8U, 0U, 0U};
    return pio_usb_host_endpoint_open(0, addr, ep0_desc, need_pre);
}

static int alloc_device_slot(void) {
    for (int i = 0; i < PIO_USB_DEVICE_CNT; ++i) {
        if (!s_dev_extra[i].in_use) return i;
    }
    return -1;
}

static void register_hid_ep(uint8_t addr, uint8_t epaddr, uint8_t max_pkt, uint8_t is_kbd) {
    for (int e = 0; e < OYK_USBA_MAX_HID_EPS; ++e) {
        if (!s_hid_eps[e].active) {
            s_hid_eps[e].active = true;
            s_hid_eps[e].dev_addr = addr;
            s_hid_eps[e].ep_addr = epaddr;
            s_hid_eps[e].is_kbd = is_kbd;
            for (int p = 0; p < PIO_USB_EP_POOL_CNT; ++p) {
                endpoint_t* ep = PIO_USB_ENDPOINT(p);
                if (ep->root_idx == 0U && ep->dev_addr == addr && ep->ep_num == epaddr) {
                    pio_usb_ll_transfer_start(ep, ep->buffer, (max_pkt > 0U && max_pkt <= PIO_USB_EP_SIZE) ? max_pkt : ep->size);
                    break;
                }
            }
            return;
        }
    }
}

static bool enum_device(bool is_fullspeed, bool need_pre, usb_device_t* parent, uint8_t parent_port) {
    int slot = alloc_device_slot();
    if (slot < 0) return false;
    usb_device_t* dev = &pio_usb_device[slot];
    memset(dev, 0, sizeof(*dev));
    memset(&s_dev_extra[slot], 0, sizeof(s_dev_extra[slot]));
    s_dev_extra[slot].in_use = true;

    dev->connected = true;
    dev->enumerated = false;
    dev->address = 0U;
    dev->is_fullspeed = is_fullspeed;
    dev->is_root = (parent == NULL);
    dev->parent_device = parent;
    dev->parent_port = parent_port;
    dev->root = PIO_USB_ROOT_PORT(0);

    if (!open_ep0(0U, 8U, need_pre)) {
        close_device_slot(slot);
        return false;
    }

    uint8_t get_dev8[8] = GET_DEVICE_DESCRIPTOR_REQ_DEFAULT;
    get_dev8[6] = 8U;
    memset(s_ep0_buf, 0, sizeof(s_ep0_buf));
    if (!ctrl_xfer(dev, get_dev8, s_ep0_buf, 8U)) {
        close_device_slot(slot);
        return false;
    }
    uint8_t mps0 = s_ep0_buf[7] ? s_ep0_buf[7] : 8U;

    uint8_t new_addr = s_next_addr++;
    if (s_next_addr > 120U) s_next_addr = 1U;
    uint8_t set_addr[8] = SET_ADDRESS_REQ_DEFAULT;
    set_addr[2] = new_addr;
    if (!ctrl_xfer(dev, set_addr, NULL, 0U)) {
        close_device_slot(slot);
        return false;
    }
    pio_usb_host_endpoint_close(0, 0U, 0x00U);
    dev->address = new_addr;
    sleep_ms(5);
    if (!open_ep0(new_addr, mps0, need_pre)) {
        close_device_slot(slot);
        return false;
    }

    uint8_t get_dev18[8] = GET_DEVICE_DESCRIPTOR_REQ_DEFAULT;
    if (!ctrl_xfer(dev, get_dev18, s_ep0_buf, sizeof(device_descriptor_t))) {
        close_device_slot(slot);
        return false;
    }
    const device_descriptor_t* dd = (const device_descriptor_t*)s_ep0_buf;
    dev->vid = (uint16_t)dd->vid[0] | ((uint16_t)dd->vid[1] << 8);
    dev->pid = (uint16_t)dd->pid[0] | ((uint16_t)dd->pid[1] << 8);
    dev->device_class = dd->device_class;

    uint8_t get_cfg[8] = GET_CONFIGURATION_DESCRIPTOR_REQ_DEFAULT;
    if (!ctrl_xfer(dev, get_cfg, s_ep0_buf, 9U)) {
        close_device_slot(slot);
        return false;
    }
    const configuration_descriptor_t* cd = (const configuration_descriptor_t*)s_ep0_buf;
    uint16_t total_len = (uint16_t)cd->total_length_lsb | ((uint16_t)cd->total_length_msb << 8);
    if (total_len > sizeof(s_ep0_buf)) total_len = sizeof(s_ep0_buf);
    if (total_len < 9U) total_len = 9U;
    get_cfg[6] = (uint8_t)(total_len & 0xFFU);
    get_cfg[7] = (uint8_t)((total_len >> 8) & 0xFFU);
    if (!ctrl_xfer(dev, get_cfg, s_ep0_buf, total_len)) {
        close_device_slot(slot);
        return false;
    }
    uint8_t cfg_val = cd->configuration_value ? cd->configuration_value : 1U;

    uint8_t set_cfg[8] = SET_CONFIGURATION_REQ_DEFAULT;
    set_cfg[2] = cfg_val;
    if (!ctrl_xfer(dev, set_cfg, NULL, 0U)) {
        close_device_slot(slot);
        return false;
    }

    uint8_t cur_class = 0U;
    uint8_t cur_proto = 0U;
    uint8_t cur_inum = 0U;
    bool iface_is_hub = (dev->device_class == CLASS_HUB);
    size_t pos = 0U;
    while (pos + 2U <= total_len) {
        uint8_t dlen = s_ep0_buf[pos];
        uint8_t dtype = s_ep0_buf[pos + 1U];
        if (dlen < 2U || pos + dlen > total_len) break;
        if (dtype == DESC_TYPE_INTERFACE && dlen >= sizeof(interface_descriptor_t)) {
            const interface_descriptor_t* id = (const interface_descriptor_t*)(s_ep0_buf + pos);
            cur_class = id->iclass;
            cur_proto = id->iprotocol;
            cur_inum = id->inum;
            if (cur_class == CLASS_HUB) iface_is_hub = true;
            if (cur_class == CLASS_HID) {
                uint8_t set_proto[8] = {USB_REQ_DIR_OUT | USB_REQ_TYP_CLASS | USB_REQ_REC_IFACE,
                                        0x0BU, 0U, 0U, cur_inum, 0U, 0U, 0U};
                uint8_t set_idle[8] = SET_HID_IDLE_REQ_DEFAULT;
                set_idle[4] = cur_inum;
                ctrl_xfer(dev, set_proto, NULL, 0U);
                ctrl_xfer(dev, set_idle, NULL, 0U);
            }
        } else if (dtype == DESC_TYPE_ENDPOINT && dlen >= sizeof(endpoint_descriptor_t)) {
            const endpoint_descriptor_t* epd = (const endpoint_descriptor_t*)(s_ep0_buf + pos);
            if ((epd->epaddr & 0x80U) && ((epd->attr & 0x03U) == EP_ATTR_INTERRUPT)) {
                if (cur_class == CLASS_HID && (cur_proto == 1U || cur_proto == 2U || cur_proto == 0U)) {
                    if (pio_usb_host_endpoint_open(0, new_addr, (const uint8_t*)epd, need_pre)) {
                        uint8_t mps = epd->max_size[0] ? epd->max_size[0] : 8U;
                        uint8_t is_kbd = (cur_proto != 2U) ? 1U : 0U;
                        register_hid_ep(new_addr, epd->epaddr, mps, is_kbd);
                    }
                }
            }
        }
        pos += dlen;
    }

    if (iface_is_hub) {
        hub_descriptor_t hdesc;
        memset(&hdesc, 0, sizeof(hdesc));
        uint8_t get_hub[8] = GET_HUB_DESCRPTOR_REQUEST;
        if (ctrl_xfer(dev, get_hub, &hdesc, sizeof(hdesc)) && hdesc.port_num > 0U) {
            uint8_t np = (hdesc.port_num > PIO_USB_HUB_PORT_CNT) ? PIO_USB_HUB_PORT_CNT : hdesc.port_num;
            s_dev_extra[slot].is_hub = true;
            s_dev_extra[slot].hub_ports = np;
            for (uint8_t p = 1U; p <= np; ++p) {
                uint8_t pwr[8] = SET_HUB_FEATURE_REQUEST;
                pwr[2] = HUB_SET_PORT_POWER;
                pwr[4] = p;
                ctrl_xfer(dev, pwr, NULL, 0U);
            }
        }
    }

    if (parent && parent_port >= 1U && parent_port <= PIO_USB_HUB_PORT_CNT) {
        parent->child_devices[parent_port - 1U] = new_addr;
    }
    dev->enumerated = true;
    return true;
}

static void poll_hub_ports(int slot, uint32_t now_ms) {
    usb_device_t* hub = &pio_usb_device[slot];
    OykUsbADevExtra* ex = &s_dev_extra[slot];
    if (!ex->is_hub || !hub->connected || !hub->enumerated) return;
    if ((now_ms - ex->last_hub_poll_ms) < 50UL) return;
    ex->last_hub_poll_ms = now_ms;

    for (uint8_t p = 1U; p <= ex->hub_ports; ++p) {
        hub_port_status_t st;
        memset(&st, 0, sizeof(st));
        uint8_t get_st[8] = GET_HUB_PORT_STATUS_REQUEST;
        get_st[4] = p;
        if (!ctrl_xfer(hub, get_st, &st, sizeof(st))) continue;

        if (st.port_change & HUB_CHANGE_PORT_CONNECTION) {
            uint8_t clr[8] = CLEAR_HUB_FEATURE_REQUEST;
            clr[2] = HUB_CLR_PORT_CONNECTION;
            clr[4] = p;
            ctrl_xfer(hub, clr, NULL, 0U);

            if (st.port_status & HUB_STAT_PORT_CONNECTION) {
                uint8_t rst[8] = SET_HUB_FEATURE_REQUEST;
                rst[2] = HUB_SET_PORT_RESET;
                rst[4] = p;
                ctrl_xfer(hub, rst, NULL, 0U);
                sleep_ms(20);
                uint8_t clr_rst[8] = CLEAR_HUB_FEATURE_REQUEST;
                clr_rst[2] = HUB_CLR_PORT_RESET;
                clr_rst[4] = p;
                ctrl_xfer(hub, clr_rst, NULL, 0U);
                sleep_ms(10);
                ctrl_xfer(hub, get_st, &st, sizeof(st));
                bool is_ls = (st.port_status & HUB_STAT_PORT_LOWSPEED) != 0U;
                enum_device(!is_ls, is_ls, hub, p);
            } else {
                uint8_t caddr = hub->child_devices[p - 1U];
                if (caddr != 0U) {
                    for (int c = 0; c < PIO_USB_DEVICE_CNT; ++c) {
                        if (pio_usb_device[c].connected && pio_usb_device[c].address == caddr) {
                            close_device_slot(c);
                        }
                    }
                    hub->child_devices[p - 1U] = 0U;
                }
            }
        }
    }
}

void pico_usba_ll_poll(OykUsbAHidReportFn cb, void* ctx) {
    root_port_t* root = PIO_USB_ROOT_PORT(0);
    if (!root->initialized) return;

    if (root->event == EVENT_DISCONNECT) {
        root->event = EVENT_NONE;
        reset_all_devices();
        return;
    }

    if (root->event == EVENT_CONNECT) {
        root->event = EVENT_NONE;
        reset_all_devices();
        pio_usb_host_port_reset_start(0U);
        sleep_ms(20);
        pio_usb_host_port_reset_end(0U);
        sleep_ms(15);
        enum_device(root->is_fullspeed, false, NULL, 0U);
    }

    uint32_t now_ms = to_ms_since_boot(get_absolute_time());
    for (int i = 0; i < PIO_USB_DEVICE_CNT; ++i) {
        if (s_dev_extra[i].in_use && s_dev_extra[i].is_hub) {
            poll_hub_ports(i, now_ms);
        }
    }

    if (!cb) return;
    uint8_t rpt[64];
    for (int e = 0; e < OYK_USBA_MAX_HID_EPS; ++e) {
        if (!s_hid_eps[e].active) continue;
        endpoint_t* ep = NULL;
        for (int p = 0; p < PIO_USB_EP_POOL_CNT; ++p) {
            endpoint_t* cand = PIO_USB_ENDPOINT(p);
            if (cand->root_idx == 0U && cand->dev_addr == s_hid_eps[e].dev_addr &&
                cand->ep_num == s_hid_eps[e].ep_addr && cand->size > 0U) {
                ep = cand;
                break;
            }
        }
        if (!ep) continue;
        int got = pio_usb_get_in_data(ep, rpt, sizeof(rpt));
        if (got > 0) {
            cb(s_hid_eps[e].is_kbd ? 1 : 0, rpt, got, ctx);
        }
    }
}

int pico_usba_ll_device_count(void) {
    int n = 0;
    for (int i = 0; i < PIO_USB_DEVICE_CNT; ++i) {
        if (pio_usb_device[i].connected && pio_usb_device[i].enumerated) ++n;
    }
    return n;
}
