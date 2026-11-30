/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

/*
 * Native 68k Classic Macintosh Unit Test Runner (OYKTEST)
 *
 * Boots directly under Mini vMac System Software 6.0.8, exercises the shared
 * C++98 OYK Node core, GUI middleware (oyk_gui), Terminal engine (oyk_term),
 * Rig, Printer, YAPP, and Macintosh hardware detection (mac_net), writes
 * TESTLOG.TXT on the HFS volume, and powers off cleanly via ShutDwnPower().
 */

#include "oyk_portable.hpp"
#include "oyk_gui.hpp"
#include "oyk_term.hpp"
#include "oyk_rig.hpp"
#include "oyk_printer.hpp"
#include "oyk_yapp.hpp"
#include "oyk_port_parity_tests.hpp"
#include "mac_net.hpp"
#include "mac_fs.hpp"
#include "mac_ui.hpp"
#include "mac_capture.hpp"

#include <stdio.h>
#include <string.h>

#include <MacTypes.h>
#include <Quickdraw.h>
#include <Fonts.h>
#include <Windows.h>
#include <Menus.h>
#include <TextEdit.h>
#include <Dialogs.h>
#include <Files.h>
#include <Memory.h>

static int g_failures = 0;

#define MC_CHECK(cond, label) \
    do { \
        if (!(cond)) { \
            ++g_failures; \
            if (logf) fprintf(logf, "FAIL: %s (line %d)\n", (label), __LINE__); \
        } else { \
            if (logf) fprintf(logf, "PASS: %s\n", (label)); \
        } \
    } while (0)

int main() {
    SetApplLimit(reinterpret_cast<Ptr>(reinterpret_cast<char*>(LMGetApplLimit()) - 32768L));
    MaxApplZone();
    MoreMasters();
    MoreMasters();
    InitGraf(&qd.thePort);
    InitFonts();
    FlushEvents(everyEvent, 0);
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(NULL);
    InitCursor();
    oyk_mac_mount_all_drives(480UL);

    FILE* logf = fopen("OYKOUT:TESTLOG.TXT", "w");
    if (!logf) logf = fopen("TESTLOG.TXT", "w");

    /* 1. Verify Gestalt / Serial / MacTCP / QuickDraw runtime detection */
    OykMacNetCaps* caps = new OykMacNetCaps();
    MC_CHECK(caps != NULL, "alloc_caps");
    if (caps) {
        oyk_mac_detect_caps(caps);
        MC_CHECK(caps->has_serial == 1, "mac_serial_present");
        MC_CHECK(caps->sys_version_bcd >= 0x0600, "mac_sys_version_bcd");
        if (logf) {
            fprintf(logf, "INFO: System=0x%04X ColorQD=%d MacTCP=%d OT=%d Backend=%s\n",
                    caps->sys_version_bcd, caps->has_color_qd,
                    caps->has_mactcp, caps->has_open_transport,
                    caps->backend_summary);
        }
        delete caps;
    }

    /* 2. Verify OykPortableNode lifecycle + AX.25 callsign + config defaults */
    OykPortableNode* node = new OykPortableNode();
    OykConfig* cfg = new OykConfig();
    MC_CHECK(node != NULL && cfg != NULL, "alloc_portable_node");
    if (node && cfg) {
        oyk_config_init_default(cfg);
        char err[96];
        err[0] = '\0';
        MC_CHECK(node->init(cfg, NULL, NULL, err, sizeof(err)) == 1, "node_init");
        MC_CHECK(node->config().accept_incoming == 1, "default_accept_incoming");
        OykCallsign cs;
        MC_CHECK(oyk_parse_callsign("KR4OYK-7", &cs) == 1, "parse_callsign");

        /* 2b. Verify OS-sourced Classic Mac native theme & full-screen live preview */
        OykThemeConfig bw_pal;
        oyk_mac_query_os_native_theme(NULL, 0, &bw_pal);
        MC_CHECK(strcmp(bw_pal.name, "native") == 0, "mac_bw_native_name");
        MC_CHECK(bw_pal.is_dark_base == 0, "mac_bw_native_light_base");
        MC_CHECK(bw_pal.colors[OYK_TR_BG] == 0xFFFFFFUL && bw_pal.colors[OYK_TR_FG] == 0x000000UL,
                 "mac_bw_native_1bit_colors");

        OykThemeConfig clr_pal;
        oyk_mac_query_os_native_theme(NULL, 1, &clr_pal);
        MC_CHECK(strcmp(clr_pal.name, "native") == 0, "mac_color_native_name");
        MC_CHECK(clr_pal.is_dark_base == 0, "mac_color_native_light_base");

        OykMacNetState mnet;
        memset(&mnet, 0, sizeof(mnet));
        oyk_mac_detect_caps(&mnet.caps);
        int bg_changes = 0;
        int fg_changes = 0;
        int prev_ok = oyk_mac_ui_run_theme_preview_self_test(node, &mnet, &bg_changes, &fg_changes);
        MC_CHECK(prev_ok == 1, "mac_theme_full_screen_preview");
        if (logf) {
            fprintf(logf, "INFO: ThemePreview bg_changes=%d fg_changes=%d\n", bg_changes, fg_changes);
        }

        int mw_ok = oyk_mac_ui_run_multiwindow_self_test(node, &mnet);
        MC_CHECK(mw_ok == 1, "mac_multiwindow_zero_flicker");
        int int_ok = oyk_mac_ui_run_interactive_self_test(node, &mnet);
        MC_CHECK(int_ok == 1, "mac_interactive_controls_and_help");

        oyk_run_shared_port_parity_tests(node, logf, &g_failures);
        node->shutdown();
    }

    /* 2c. Verify native HFS path delimiters, folder creation & directory listing */
    {
        char jbuf[128];
        oyk_mac_join_hfs_path("logs", "node.log", jbuf, sizeof(jbuf));
        MC_CHECK(strcmp(jbuf, ":logs:node.log") == 0, "mac_hfs_join_colon");
        MC_CHECK(oyk_mac_mkdir("OYKOUT:logs") == 0, "mac_hfs_mkdir_logs");
        MC_CHECK(oyk_mac_is_directory("OYKOUT:logs") == 1, "mac_hfs_isdir_logs");

        OykPortableNode* lnode = new OykPortableNode();
        OykConfig* lcfg = new OykConfig();
        if (lnode && lcfg) {
            oyk_config_init_default(lcfg);
            strcpy(lcfg->log_path, "OYKOUT:logs");
            MC_CHECK(oyk_config_save(lcfg, "OYKOUT:NODE.CFG") == 1, "mac_hfs_cfg_save");
            char lerr[64];
            lerr[0] = '\0';
            MC_CHECK(lnode->init(lcfg, NULL, NULL, lerr, sizeof(lerr)) == 1, "mac_hfs_lognode_init");
            lnode->log_message(OYK_LOG_INFO, "HFS log folder verification line");
            lnode->shutdown();
        }
        if (lcfg) delete lcfg;
        if (lnode) delete lnode;

        /* Verify default CR (\r) line endings and TeachText/SimpleText ('TEXT'/'ttxt') Finder info */
        {
            const char* tpaths[2] = { "OYKOUT:NODE.CFG", "OYKOUT:logs:node.log" };
            int eol_ok = 1;
            int finder_ok = 1;
            for (int ti = 0; ti < 2; ++ti) {
                FILE* tfp = fopen(tpaths[ti], "rb");
                if (!tfp) {
                    eol_ok = 0;
                } else {
                    int saw_cr = 0, saw_lf = 0, c = 0;
                    while ((c = fgetc(tfp)) != EOF) {
                        if (c == '\r') saw_cr = 1;
                        if (c == '\n') saw_lf = 1;
                    }
                    fclose(tfp);
                    if (!saw_cr || saw_lf) eol_ok = 0;
                }
                Str255 pname;
                size_t pl = strlen(tpaths[ti]);
                pname[0] = static_cast<unsigned char>(pl);
                memcpy(pname + 1, tpaths[ti], pl);
                HParamBlockRec fpb;
                memset(&fpb, 0, sizeof(fpb));
                fpb.fileParam.ioNamePtr = pname;
                if (PBHGetFInfoSync(&fpb) != noErr ||
                    fpb.fileParam.ioFlFndrInfo.fdType != 0x54455854UL ||
                    fpb.fileParam.ioFlFndrInfo.fdCreator != 0x74747874UL) {
                    finder_ok = 0;
                }
            }
            MC_CHECK(eol_ok == 1, "mac_hfs_cr_eol_cfg_log");
            MC_CHECK(finder_ok == 1, "mac_hfs_ttxt_finder_info");
            remove("OYKOUT:NODE.CFG");
        }

        MC_CHECK(oyk_mac_is_regular_file("OYKOUT:logs:node.log") == 1, "mac_hfs_nodelog_exists");
        {
            FILE* slash_fp = fopen("OYKOUT:logs/node.log", "rb");
            MC_CHECK(slash_fp == NULL, "mac_hfs_no_literal_slash_file");
            if (slash_fp) fclose(slash_fp);
        }

        void* dh = oyk_mac_opendir("OYKOUT:logs");
        MC_CHECK(dh != NULL, "mac_hfs_opendir_logs");
        int found_nlog = 0;
        if (dh) {
            char ename[64];
            int is_dir = 0;
            oyk_u32 esz = 0;
            while (oyk_mac_readdir(dh, ename, sizeof(ename), &is_dir, &esz)) {
                if (strcmp(ename, "node.log") == 0 && !is_dir && esz > 0UL) {
                    found_nlog = 1;
                }
            }
            oyk_mac_closedir(dh);
        }
        MC_CHECK(found_nlog == 1, "mac_hfs_readdir_nodelog");

        char fm_err[96];
        fm_err[0] = '\0';
        MC_CHECK(oyk_bbs_mkdir_safe("OYKOUT:logs", "", "sub", fm_err, sizeof(fm_err)) == 1 &&
                 oyk_mac_is_directory("OYKOUT:logs:sub") == 1,
                 "mac_hfs_bbs_mkdir_safe");
        MC_CHECK(oyk_bbs_resolve_safe_path("OYKOUT:logs", "", "a:b", 0, NULL, 0, NULL, 0,
                                           fm_err, sizeof(fm_err)) == 0 &&
                 oyk_bbs_resolve_safe_path("OYKOUT:logs", "", "../esc", 0, NULL, 0, NULL, 0,
                                           fm_err, sizeof(fm_err)) == 0,
                 "mac_hfs_jail_blocks_escape");

        oyk_mac_rmdir("OYKOUT:logs:sub");
        remove("OYKOUT:logs:node.log");
        remove("OYKOUT:logs:appeals.log");
        oyk_mac_rmdir("OYKOUT:logs");
    }
    if (cfg) delete cfg;
    if (node) delete node;

    /* 3. Verify shared oyk_gui schemas, wizard, theme controller, modal preemption, Esc revert */
    MC_CHECK(oyk_gui_settings_tab_count() == 8, "gui_tabs_8");
    MC_CHECK(oyk_gui_node_menu_count() == 11, "gui_menu_11");
    MC_CHECK(oyk_gui_is_modal_screen(OYK_SCR_SETTINGS) == 0 &&
             oyk_gui_is_modeless_tool_screen(OYK_SCR_SETTINGS) == 1 &&
             oyk_gui_is_modal_screen(OYK_SCR_KICK) == 1 &&
             oyk_gui_menu_bar_allowed(OYK_SCR_SETTINGS) == 1 &&
             oyk_gui_global_hotkey_allowed(OYK_SCR_SETTINGS, 0) == 0 &&
             oyk_gui_global_hotkey_allowed(OYK_SCR_MAIN, 0) == 1, "mac_modeless_and_live_menu");
    for (int mi = 0; mi < oyk_gui_node_menu_count(); ++mi) {
        const OykGuiMenuItem* mitem = oyk_gui_node_menu_item(mi);
        MC_CHECK(!mitem || (mitem->action != OYK_ACT_PEERS && mitem->action != OYK_ACT_THEME),
                 "mac_menu_no_dup_peers_theme");
    }
    MC_CHECK(strcmp(oyk_gui_table_column(OYK_TBL_KICK_BAN_USERS, 0), "Callsign") == 0 &&
             strcmp(oyk_gui_table_column(OYK_TBL_KICK_BAN_USERS, 1), "Since") == 0,
             "gui_kick_ban_cols");

    OykGuiAddIfaceWizard* wiz = new OykGuiAddIfaceWizard();
    MC_CHECK(wiz != NULL, "alloc_wizard");
    if (wiz) {
        oyk_gui_wiz_init(wiz, NULL, OYK_DRV_ALL);
        MC_CHECK(oyk_gui_wiz_driver_count(wiz->driver_mask) == 5, "gui_wiz_5_drivers");
        oyk_gui_wiz_select_driver(wiz, NULL, 2);
        MC_CHECK(strcmp(wiz->draft.type, "kiss-serial") == 0, "gui_wiz_kiss_serial");
        delete wiz;
    }

    /* 4. Verify oyk_term Ctrl+A hotkeys & word-wrap */
    MC_CHECK(oyk_term_decode_ctrl_a_cmd('?') == OYK_TCMD_HELP, "term_ctrl_a_help");
    OykTermWrapSpan spans[4];
    int sc = oyk_term_wrap_line("HELLO CLASSIC MACINTOSH WORLD", 29, 15, spans, 4);
    MC_CHECK(sc >= 2, "term_word_wrap");

    /* 5. Verify oyk_rig & oyk_printer */
    char rbuf[32];
    MC_CHECK(oyk_rigctl_build_set_freq(145050000UL, rbuf, sizeof(rbuf)) > 0, "rig_set_freq");
    unsigned char pbuf[64];
    MC_CHECK(oyk_printer_format_line(OYK_PRN_GENERIC, 0x04UL, "MAC TEST", pbuf, sizeof(pbuf)) > 0,
             "printer_format_line");

    if (logf) {
        fprintf(logf, "%s\n", (g_failures == 0) ? "ALL_TESTS_PASSED" : "TESTS_FAILED");
        fclose(logf);
    }

    oyk_mac_finish_test_and_shutdown(0);
    return (g_failures == 0) ? 0 : 1;
}
