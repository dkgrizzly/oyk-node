/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

#include "tinytmux_console.hpp"
#include "board_tinytmux.hpp"
#include "tinytmux_fs.hpp"
#include "oyk_rig.hpp"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void tmux_format_progress_bar(oyk_u8 pct, char* out, size_t out_sz) {
    if (!out || out_sz < 14U) return;
    unsigned int filled = (static_cast<unsigned int>(pct) * 10U) / 100U;
    if (filled > 10U) filled = 10U;
    out[0] = '[';
    for (unsigned int i = 0; i < 10U; ++i) {
        out[1U + i] = (i < filled) ? '#' : '.';
    }
    out[11] = ']';
    out[12] = '\0';
}

static void tmux_ops_banner_suffix(void* ctx, int /*picocalc_hw*/, int /*battery_pct*/,
                                   char* out, size_t out_sz) {
    TinyTmuxConsole* self = static_cast<TinyTmuxConsole*>(ctx);
    char psram_tag[8], usbh_tag[8], tmp[48];
    tinytmux_psram_format_short(tinytmux_psram_info(), psram_tag, sizeof(psram_tag));
    if (self && self->bridge() && self->bridge()->usb_host()) {
        self->bridge()->usb_host()->format_short_status(usbh_tag, sizeof(usbh_tag));
    } else {
        strcpy(usbh_tag, "-");
    }
    sprintf(tmp, "PSRAM:%s USBH:%s", psram_tag, usbh_tag);
    strncpy(out, tmp, out_sz - 1U);
    out[out_sz - 1U] = '\0';
}

static void tmux_ops_config_applied(void* ctx) {
    TinyTmuxConsole* self = static_cast<TinyTmuxConsole*>(ctx);
    if (self && self->bridge()) {
        self->bridge()->rebind_interfaces(self->now_ms());
        self->bridge()->sync_rig_config();
    }
}

static void tmux_ops_on_tick(void* ctx, OykVtConsole* con, oyk_u32 now_ms) {
    TinyTmuxConsole* self = static_cast<TinyTmuxConsole*>(ctx);
    if (tinytmux_psram_marchc_status()->state == TMUX_MARCHC_RUNNING) {
        int still_running = tinytmux_psram_marchc_step(now_ms, 16384UL);
        if (con->view_mode() == OYK_VT_VIEW_HW &&
            (!still_running || (now_ms - self->last_marchc_redraw_ms_) >= 120UL)) {
            self->last_marchc_redraw_ms_ = now_ms;
            con->render();
        }
    }
}

static void tmux_ops_render_hw(void* /*ctx*/, OykVtConsole* con) {
    char buf[192], tag[8];
    const TinyTmuxPsramInfo* info = tinytmux_psram_info();
    const TinyTmuxMarchCStatus* mc = tinytmux_psram_marchc_status();
    tinytmux_psram_format_short(info, tag, sizeof(tag));

    OykTuiRect mr;
    oyk_tui_center_modal(con->term_rows(), con->term_cols(), 21, 78, &mr);
    const int top = mr.top + 1, left = mr.left + 1;
    con->draw_box(top, left, mr.h, mr.w, "FlexSPI2 PSRAM Diagnostics & March C-", 1, con->modal_close_btn());
    con->draw_shadow(top, left, mr.h, mr.w);

    sprintf(buf, "\033[%d;%dHStatus      : %-6s  Base: 0x%08lX  Quick test: %lu ms",
            top + 2, left + 2, tag,
            static_cast<unsigned long>(info->base_addr),
            static_cast<unsigned long>(info->test_time_ms));
    con->write_str(buf);
    sprintf(buf, "\033[%d;%dHCapacity    : %lu MB usable / %lu MB detected (%d/%d chips passed)",
            top + 3, left + 2,
            static_cast<unsigned long>(info->usable_bytes / (1024UL * 1024UL)),
            static_cast<unsigned long>(info->detected_bytes / (1024UL * 1024UL)),
            info->usable_chip_count, info->chip_count);
    con->write_str(buf);

    int r = top + 5;
    for (int i = 0; i < TINYTMUX_PSRAM_MAX_CHIPS; ++i) {
        const TinyTmuxPsramChipInfo& c = info->chips[i];
        const char* kind_str = "EMPTY";
        if (c.chip_kind == TMUX_FLEXSPI_PSRAM) kind_str = "PSRAM";
        else if (c.chip_kind == TMUX_FLEXSPI_FLASH_NOR) kind_str = "QSPI NOR";
        else if (c.chip_kind == TMUX_FLEXSPI_FLASH_NAND) kind_str = "QSPI NAND";
        else if (c.detected) kind_str = "DETECTED";
        sprintf(buf, "\033[%d;%dHChip %d (CS%d @ 0x%08lX): %-9s  %s  %lu MB  JEDEC=%02X %02X %02X",
                r++, left + 2, i, i,
                static_cast<unsigned long>(c.base_addr), kind_str,
                (c.chip_kind == TMUX_FLEXSPI_PSRAM) ? (c.passed ? "PASS" : "FAIL")
                                                    : (c.detected ? "FLASH" : "-"),
                static_cast<unsigned long>(c.size_bytes / (1024UL * 1024UL)),
                static_cast<unsigned int>(c.jedec_id[0]),
                static_cast<unsigned int>(c.jedec_id[1]),
                static_cast<unsigned int>(c.jedec_id[2]));
        con->write_str(buf);
        if (c.chip_kind == TMUX_FLEXSPI_PSRAM && mc->state != TMUX_MARCHC_IDLE &&
            mc->chip_result[i] != TMUX_MARCHC_CHIP_NONE) {
            char bar[28];
            tmux_format_progress_bar(mc->chip_percent[i], bar, sizeof(bar));
            const char* res_s = "WAIT";
            if (mc->chip_result[i] == TMUX_MARCHC_CHIP_RUNNING) res_s = mc->pass_label;
            else if (mc->chip_result[i] == TMUX_MARCHC_CHIP_PASS) res_s = "PASS";
            else if (mc->chip_result[i] == TMUX_MARCHC_CHIP_FAIL) res_s = "FAIL";
            sprintf(buf, "\033[%d;%dHMarch C-: %s %3u%%  %-16s",
                    r++, left + 4, bar, static_cast<unsigned int>(mc->chip_percent[i]), res_s);
            con->write_str(buf);
        }
        if (c.detected && c.chip_kind == TMUX_FLEXSPI_PSRAM && !c.passed) {
            sprintf(buf, "\033[%d;%dHFault @ 0x%08lX  Footprint: %s",
                    r++, left + 4, static_cast<unsigned long>(c.fail_addr),
                    tinytmux_psram_footprint_label(i));
            con->write_str(buf);
        }
    }

    if (info->misplaced_flash_cs0) {
        sprintf(buf, "\033[%d;%dH%s WARNING: QSPI FLASH ON WRONG PADS (CS0)! \033[0m",
                r++, left + 2, con->sgr_sel());
        con->write_str(buf);
    }

    if (mc->state == TMUX_MARCHC_RUNNING) {
        sprintf(buf, "\033[%d;%dHMarch C- RUNNING: Chip %d (%s)  Elapsed: %lu ms",
                top + 16, left + 2, mc->active_chip, mc->pass_label,
                static_cast<unsigned long>(mc->elapsed_ms));
    } else if (mc->state == TMUX_MARCHC_PASSED) {
        sprintf(buf, "\033[%d;%dHMarch C- PASSED cleanly on all detected chips in %lu ms.",
                top + 16, left + 2, static_cast<unsigned long>(mc->elapsed_ms));
    } else if (mc->state == TMUX_MARCHC_FAILED) {
        sprintf(buf, "\033[%d;%dH%s MARCH C- FAIL: Chip %d @ 0x%08lX \033[0m",
                top + 16, left + 2, con->sgr_sel(), mc->fail_chip,
                static_cast<unsigned long>(mc->fail_addr));
    } else if (mc->state == TMUX_MARCHC_CANCELLED) {
        sprintf(buf, "\033[%d;%dHMarch C- test cancelled by operator.", top + 16, left + 2);
    } else {
        sprintf(buf, "\033[%d;%dHPress T for quick self-test, M for full March C- test, Esc to return.",
                top + 16, left + 2);
    }
    con->write_str(buf);
    con->draw_hdiv(top + 18, left, mr.w);
    sprintf(buf, "\033[%d;%dH%s %-74.74s \033[0m",
            top + 19, left + 1, con->sgr_menubar(),
            "T:Quick Test  M:Full March C- Test  Esc:Return");
    con->write_str(buf);
}

static void tmux_ops_hw_key(void* ctx, OykVtConsole* con, int key) {
    TinyTmuxConsole* self = static_cast<TinyTmuxConsole*>(ctx);
    if (key == OYK_VTK_ESC) {
        if (tinytmux_psram_marchc_status()->state == TMUX_MARCHC_RUNNING) {
            tinytmux_psram_marchc_cancel();
            con->render();
        } else {
            con->close_modal_view();
            con->render();
        }
    } else if (key == 't' || key == 'T' || key == 'r' || key == 'R') {
        if (tinytmux_psram_marchc_status()->state == TMUX_MARCHC_RUNNING) {
            tinytmux_psram_marchc_cancel();
        }
        tinytmux_psram_retest();
        con->render();
    } else if (key == 'm' || key == 'M') {
        if (tinytmux_psram_marchc_status()->state != TMUX_MARCHC_RUNNING) {
            tinytmux_psram_marchc_start(self->now_ms());
            self->last_marchc_redraw_ms_ = self->now_ms();
            con->render();
        }
    }
}

static void tmux_ops_render_storage(void* /*ctx*/, OykVtConsole* con) {
    char buf[200];
    OykTuiRect mr;
    oyk_tui_center_modal(con->term_rows(), con->term_cols(), 18, 76, &mr);
    const int top = mr.top + 1, left = mr.left + 1;
    con->draw_box(top, left, mr.h, mr.w, "Storage Manager (Config, Files, Mail & Logs)", 1, con->modal_close_btn());
    con->draw_shadow(top, left, mr.h, mr.w);

    sprintf(buf, "\033[%d;%dHSearch order: 1) microSD  2) QSPI Flash  3) Internal 4 MB Flash", top + 2, left + 2);
    con->write_str(buf);
    sprintf(buf, "\033[%d;%dH%s %-2s %-26s %-9s %-14s %-18s\033[0m",
            top + 4, left + 1, con->sgr_list_hdr(), "#", "Storage Device", "Status", "Used / Total", "Log Policy");
    con->write_str(buf);

    int sel = con->storage_sel();
    int active = tinytmux_fs_active_tier();
    for (int t = TMUX_STORAGE_SD; t <= TMUX_STORAGE_INTERNAL; ++t) {
        TinyTmuxStorageTierInfo ti;
        tinytmux_fs_tier_info(t, &ti);
        const char* st = ti.mounted ? "ACTIVE" : (ti.detected ? "DETECTED" : "ABSENT");
        char cap[32];
        if (ti.total_kb >= 1024UL) {
            sprintf(cap, "%lu/%lu MB", static_cast<unsigned long>(ti.used_kb / 1024UL),
                    static_cast<unsigned long>(ti.total_kb / 1024UL));
        } else {
            sprintf(cap, "%lu/%lu KB", static_cast<unsigned long>(ti.used_kb),
                    static_cast<unsigned long>(ti.total_kb));
        }
        const char* logs = (t == TMUX_STORAGE_SD)
                               ? "Logs: ALLOWED"
                               : (con->node()->config().allow_flash_logging ? "Logs: ALLOWED" : "Logs: BLOCKED");
        sprintf(buf, "\033[%d;%dH%s %d. %-26.26s %-9s %-14s %-18s\033[0m",
                top + 4 + t, left + 1, (t - 1 == sel) ? con->sgr_sel() : "",
                t, ti.label, st, cap, logs);
        con->write_str(buf);
    }
    sprintf(buf, "\033[%d;%dHActive tier: %d (%s)", top + 9, left + 2, active, tinytmux_fs_status_label());
    con->write_str(buf);

    const char* fb = con->dialog_fb()[0] ? con->dialog_fb() : "Select a tier and press F to partition/format (ERASES ALL DATA).";
    sprintf(buf, "\033[%d;%dH%s %-72.72s \033[0m", top + 14, left + 1, con->sgr_warn(), fb);
    con->write_str(buf);
    con->draw_hdiv(top + 15, left, mr.w);
    sprintf(buf, "\033[%d;%dH%s %-72.72s \033[0m",
            top + 16, left + 1, con->sgr_menubar(),
            "Up/Dn:Select  F:Partition/Format  R:Rescan  Esc:Back");
    con->write_str(buf);
}

static void tmux_ops_storage_key(void* /*ctx*/, OykVtConsole* con, int key) {
    int sel = con->storage_sel();
    if (key == OYK_VTK_ESC) {
        con->close_modal_view(); con->render();
    } else if (key == OYK_VTK_UP) {
        con->set_storage_sel((sel + 2) % 3); con->render();
    } else if (key == OYK_VTK_DOWN) {
        con->set_storage_sel((sel + 1) % 3); con->render();
    } else if (key == OYK_VTK_HOME) {
        con->set_storage_sel(0); con->render();
    } else if (key == OYK_VTK_END) {
        con->set_storage_sel(2); con->render();
    } else if (key == 'r' || key == 'R') {
        int ok = tinytmux_fs_rescan();
        con->node()->set_storage_is_flash(tinytmux_fs_is_flash_storage());
        char msg[88];
        sprintf(msg, "Rescan complete: %s.", ok ? tinytmux_fs_status_label() : "NO STORAGE");
        con->set_dialog_fb(msg);
        con->render();
    } else if (key == 'f' || key == 'F') {
        con->begin_prompt(OYK_VTP_CONFIRM_FORMAT, "Confirm Format", "");
    }
}

static int tmux_ops_do_format(void* ctx, const char* confirm_text, char* fb_out, size_t fb_sz) {
    TinyTmuxConsole* self = static_cast<TinyTmuxConsole*>(ctx);
    int tier = self ? (self->storage_sel() + 1) : TMUX_STORAGE_INTERNAL;
    if (strcmp(confirm_text, "FORMAT") == 0) {
        char msg[96];
        int ok = tinytmux_fs_format_tier(tier, msg, sizeof(msg));
        sprintf(fb_out, "%s%.70s", ok ? "OK: " : "ERROR: ", msg);
        fb_out[fb_sz - 1U] = '\0';
        return ok;
    }
    strncpy(fb_out, "Format cancelled (type exact FORMAT).", fb_sz - 1U);
    fb_out[fb_sz - 1U] = '\0';
    return 0;
}

static void tmux_ops_render_rig(void* ctx, OykVtConsole* con) {
    TinyTmuxConsole* self = static_cast<TinyTmuxConsole*>(ctx);
    char buf[192];
    OykTuiRect mr;
    oyk_tui_center_modal(con->term_rows(), con->term_cols(), 17, 74, &mr);
    const int top = mr.top + 1, left = mr.left + 1;
    con->draw_box(top, left, mr.h, mr.w, "Radio Control (Hamlib rigctl / RadioFoundry UDP 4191)", 1, con->modal_close_btn());
    con->draw_shadow(top, left, mr.h, mr.w);

    const OykConfig& cfg = con->node()->config();
    if (!cfg.rig_enabled) {
        sprintf(buf, "\033[%d;%dHRig control is DISABLED. Configure in Settings -> Rig.", top + 3, left + 2);
        con->write_str(buf);
    } else {
        OykRigStatus st;
        oyk_rig_status_init(&st, oyk_rig_parse_protocol(cfg.rig_protocol));
        if (self && self->bridge()) st = *self->bridge()->rig_status();

        sprintf(buf, "\033[%d;%dHProtocol : %-14s  Target: %s:%u  Notify: %s",
                top + 3, left + 2, oyk_rig_protocol_name(st.protocol),
                cfg.rig_host[0] ? cfg.rig_host : "(peer)",
                static_cast<unsigned int>(cfg.rig_port ? cfg.rig_port : oyk_rig_default_port(st.protocol)),
                cfg.rig_notify ? "ON" : "OFF");
        con->write_str(buf);
        sprintf(buf, "\033[%d;%dHStatus   : %s", top + 4, left + 2,
                st.reachable ? "REACHABLE" : "NO RESPONSE / IDLE");
        con->write_str(buf);

        char summary[128];
        oyk_rig_format_summary(&st, summary, sizeof(summary));
        sprintf(buf, "\033[%d;%dHRadio    : %.60s", top + 5, left + 2, summary);
        con->write_str(buf);

        if (st.protocol == OYK_RIG_PROTO_RADIOFOUNDRY) {
            sprintf(buf, "\033[%d;%dHCommands (RadioFoundry / takRF UDP 4191):", top + 7, left + 2);
            con->write_str(buf);
            sprintf(buf, "\033[%d;%dH  [J/K] Step Channel -/+1    [H/L] Step Zone -/+1", top + 8, left + 2);
            con->write_str(buf);
            sprintf(buf, "\033[%d;%dH  [S]   Select Zone:Pos      [N]   Stop Notify     [R] Poll Now", top + 9, left + 2);
            con->write_str(buf);
        } else {
            sprintf(buf, "\033[%d;%dHCommands (Hamlib rigctld TCP 4532):", top + 7, left + 2);
            con->write_str(buf);
            sprintf(buf, "\033[%d;%dH  [F] Set Frequency (Hz)     [M] Set Mode          [P] Toggle PTT", top + 8, left + 2);
            con->write_str(buf);
            sprintf(buf, "\033[%d;%dH  [V] Set VFO (VFOA/VFOB)    [R] Poll Status", top + 9, left + 2);
            con->write_str(buf);
        }
    }
    con->draw_hdiv(top + 13, left, mr.w);
    const char* fb = con->dialog_fb()[0] ? con->dialog_fb() : "Esc:Close";
    sprintf(buf, "\033[%d;%dH%s %-70.70s \033[0m", top + 14, left + 1, con->sgr_warn(), fb);
    con->write_str(buf);
    sprintf(buf, "\033[%d;%dH%s %-70.70s \033[0m", top + 15, left + 1, con->sgr_menubar(), "Esc:Close");
    con->write_str(buf);
}

static void tmux_ops_rig_key(void* ctx, OykVtConsole* con, int key) {
    TinyTmuxConsole* self = static_cast<TinyTmuxConsole*>(ctx);
    if (key == OYK_VTK_ESC) { con->close_modal_view(); con->render(); return; }
    TinyTmuxNetBridge* bridge = self ? self->bridge() : NULL;
    if (!bridge || !con->node()->config().rig_enabled) {
        con->set_dialog_fb("Rig control not available.");
        con->render();
        return;
    }
    int proto = oyk_rig_parse_protocol(con->node()->config().rig_protocol);
    if (key == 'r' || key == 'R') {
        con->set_dialog_fb(bridge->rig_poll_now(self->now_ms()) ? "Rig polled." : bridge->rig_status()->last_error);
    } else if (proto == OYK_RIG_PROTO_RADIOFOUNDRY) {
        if (key == 'j' || key == 'J') con->set_dialog_fb(bridge->rig_rf_step_channel(-1) ? "Channel -1 sent." : bridge->rig_status()->last_error);
        else if (key == 'k' || key == 'K') con->set_dialog_fb(bridge->rig_rf_step_channel(1) ? "Channel +1 sent." : bridge->rig_status()->last_error);
        else if (key == 'h' || key == 'H') con->set_dialog_fb(bridge->rig_rf_step_zone(-1) ? "Zone -1 sent." : bridge->rig_status()->last_error);
        else if (key == 'l' || key == 'L') con->set_dialog_fb(bridge->rig_rf_step_zone(1) ? "Zone +1 sent." : bridge->rig_status()->last_error);
        else if (key == 'n' || key == 'N') con->set_dialog_fb(bridge->rig_rf_stop_notify() ? "Stop notify sent." : bridge->rig_status()->last_error);
        else if (key == 's' || key == 'S') {
            con->begin_rig_prompt(4, "Select Zone:Pos (e.g. 0:1):", "0:0");
            return;
        }
    } else {
        if (key == 'f' || key == 'F') {
            con->begin_rig_prompt(1, "Frequency in Hz (e.g. 145050000):", "");
            return;
        } else if (key == 'm' || key == 'M') {
            con->begin_rig_prompt(2, "Mode (e.g. FM, USB, PKTFM):", bridge->rig_status()->mode);
            return;
        } else if (key == 'p' || key == 'P') {
            int next_ptt = (bridge->rig_status()->ptt == 1) ? 0 : 1;
            con->set_dialog_fb(bridge->rig_set_ptt(next_ptt) ? "PTT updated." : bridge->rig_status()->last_error);
        } else if (key == 'v' || key == 'V') {
            con->begin_rig_prompt(3, "VFO (VFOA/VFOB):", bridge->rig_status()->vfo);
            return;
        }
    }
    con->render();
}

static void tmux_ops_commit_rig(void* ctx, OykVtConsole* con, const char* val) {
    TinyTmuxConsole* self = static_cast<TinyTmuxConsole*>(ctx);
    TinyTmuxNetBridge* bridge = self ? self->bridge() : NULL;
    if (!bridge) return;
    int sub = con->rig_prompt_sub();
    if (sub == 1) {
        oyk_u32 hz = static_cast<oyk_u32>(strtoul(val, NULL, 10));
        con->set_dialog_fb(bridge->rig_set_freq(hz) ? "Frequency updated." : bridge->rig_status()->last_error);
    } else if (sub == 2) {
        con->set_dialog_fb(bridge->rig_set_mode(val, 0) ? "Mode updated." : bridge->rig_status()->last_error);
    } else if (sub == 3) {
        con->set_dialog_fb(bridge->rig_set_vfo(val) ? "VFO updated." : bridge->rig_status()->last_error);
    } else if (sub == 4) {
        const char* sep = strchr(val, ':');
        if (!sep) sep = strchr(val, ',');
        int zone = sep ? atoi(val) : ((bridge->rig_status()->zone >= 0) ? bridge->rig_status()->zone : 0);
        int pos = sep ? atoi(sep + 1) : atoi(val);
        con->set_dialog_fb(bridge->rig_rf_select(zone, pos) ? "RadioFoundry select sent." : bridge->rig_status()->last_error);
    }
}

static void tmux_ops_reboot_commit(void* ctx, int /*poweroff_req*/) {
    TinyTmuxConsole* self = static_cast<TinyTmuxConsole*>(ctx);
    (void)self;
    tinytmux_fs_unmount();
    tinytmux_board_enter_bootloader();
}

TinyTmuxConsole::TinyTmuxConsole() : last_marchc_redraw_ms_(0), bridge_(NULL), now_ms_(0) {
    memset(&ops_, 0, sizeof(ops_));
}

void TinyTmuxConsole::init(OykPortableNode* node, TinyTmuxConsoleTxFn tx_fn, void* tx_ctx) {
    memset(&ops_, 0, sizeof(ops_));
    ops_.plat_ctx = this;
    ops_.enable_printer = 1;
    ops_.has_picocalc_hw = 0;
    ops_.has_flash_logging = 1;
    ops_.has_hw_view = 1;
    ops_.has_lora_view = 0;
    ops_.has_storage_view = 1;
    ops_.has_reboot_view = 1;
    ops_.banner_prefix = OYK_PRODUCT_NAME;
    ops_.lterm_init_banner = "*** " OYK_PRODUCT_NAME " Local Terminal (Ctrl+A Z:Help  Ctrl+A B:BBS  Ctrl+A T:Chat)";
    ops_.about_std_line = OYK_ABOUT_STD_CPP98;
    ops_.about_radio_line = OYK_ABOUT_RADIO_STD;
    ops_.about_gw_line = OYK_ABOUT_GW_ALL;
    ops_.about_notice_line = OYK_NOTICE_TINYTMUX;

    ops_.driver_count = 7;
    ops_.driver_names[0] = "axudp";
    ops_.driver_names[1] = "axip";
    ops_.driver_names[2] = "ppp";
    ops_.driver_names[3] = "kiss-serial";
    ops_.driver_names[4] = "usb-cdc-net";
    ops_.driver_names[5] = "usb-cdc-serial";
    ops_.driver_names[6] = "telnet";
    ops_.driver_descs[0] = "AX.25 over UDP (Ethernet/USB)";
    ops_.driver_descs[1] = "AX.25 over IP (Protocol 93)";
    ops_.driver_descs[2] = "PPP over Hardware UART (serN)";
    ops_.driver_descs[3] = "KISS TNC over UART (serN)";
    ops_.driver_descs[4] = "AXUDP over USB Host CDC-ECM";
    ops_.driver_descs[5] = "KISS over USB Host CDC-ACM";
    ops_.driver_descs[6] = "Plaintext Telnet User Port";
    ops_.driver_def_ep[0] = "0.0.0.0";
    ops_.driver_def_ep[1] = "0.0.0.0";
    ops_.driver_def_ep[2] = "ser0";
    ops_.driver_def_ep[3] = "ser0";
    ops_.driver_def_ep[4] = "0.0.0.0";
    ops_.driver_def_ep[5] = "usbh0";
    ops_.driver_def_ep[6] = "0.0.0.0";
    ops_.driver_def_port[0] = "10093";
    ops_.driver_def_port[1] = "";
    ops_.driver_def_port[2] = "115200";
    ops_.driver_def_port[3] = "9600";
    ops_.driver_def_port[4] = "10093";
    ops_.driver_def_port[5] = "9600";
    ops_.driver_def_port[6] = "23";

    ops_.menu_hw_label = " [P] PSRAM Diagnostics...         ";
    ops_.menu_storage_label = " [G] Storage Manager...           ";
    ops_.menu_reboot_label = " [U] Bootloader / FW Upgrade...   ";

    ops_.reboot_modal_title = "HalfKay Bootloader / Upgrade";
    ops_.reboot_btn_label = "Bootloader";
    ops_.reboot_warn_line = "Node halted in HalfKay bootloader until firmware flash/reset.";
    ops_.reboot_idle_line = "Press Y or Enter to enter HalfKay bootloader.";
    ops_.reboot_pending_msg = "Entering HalfKay bootloader...";
    ops_.reboot_drain_ms = 3000UL;

    ops_.format_banner_suffix = tmux_ops_banner_suffix;
    ops_.on_config_applied = tmux_ops_config_applied;
    ops_.on_tick = tmux_ops_on_tick;
    ops_.render_hw_view = tmux_ops_render_hw;
    ops_.handle_hw_key = tmux_ops_hw_key;
    ops_.render_storage_view = tmux_ops_render_storage;
    ops_.handle_storage_key = tmux_ops_storage_key;
    ops_.do_format_storage = tmux_ops_do_format;
    ops_.render_rig_view = tmux_ops_render_rig;
    ops_.handle_rig_key = tmux_ops_rig_key;
    ops_.commit_rig_prompt = tmux_ops_commit_rig;
    ops_.on_reboot_commit = tmux_ops_reboot_commit;

    vt_.set_ops(&ops_);
    vt_.init(node, tx_fn, tx_ctx);
}
