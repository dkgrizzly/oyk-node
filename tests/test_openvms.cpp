// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 KR4OYK - David Kuder

#include "oyk_port_parity_tests.hpp"
#include "oyk_portable.hpp"
#include "sysv_core.h"
#include "sysv_tui.h"
#include "vms_compat.h"

#include <cstdio>
#include <cstring>

int main() {
    int failures = 0;

    {
        OykPortableNode *pnode = new OykPortableNode();
        OykConfig *pcfg = new OykConfig();
        oyk_config_init_default(pcfg);
        char perr[64];
        if (pnode->init(pcfg, NULL, NULL, perr, sizeof(perr)) != 1) {
            std::printf("FAIL: OykPortableNode::init (%s)\n", perr);
            ++failures;
        } else {
            oyk_run_shared_port_parity_tests(pnode, stdout, &failures);
            pnode->shutdown();
        }
        delete pcfg;
        delete pnode;
    }

    {
        OykSysvApp app;
        OykSysvCanvas cv;
        oyk_sysv_app_init(&app, OYK_VMS_ARCH_NAME, 1);

        static const char *const kScreens[26] = {
            "main", "menu", "settings", "settings_bbs", "settings_chat",
            "settings_ifaces", "peers", "settings_rig", "settings_printer",
            "add_iface_1", "add_iface_2", "add_iface_3", "add_iface_4",
            "edit_iface", "edit_peer", "bans", "kick", "ban", "exit",
            "theme", "terminal", "terminal_help", "files",
            "yapp_upload", "yapp_download", "about"
        };
        for (int i = 0; i < 26; ++i) {
            if (!oyk_sysv_tui_setup_screen(&app, kScreens[i])) {
                std::printf("FAIL: OpenVMS screen setup %s\n", kScreens[i]);
                ++failures;
            }
            oyk_sysv_tui_render(&cv, &app, 24, 80);
            if (i == 25 && !oyk_sysv_canvas_find_text(&cv, "O Y K")) {
                std::printf("FAIL: OpenVMS about screen missing 15x10 logo\n");
                ++failures;
            }
        }

        oyk_sysv_app_init(&app, OYK_VMS_ARCH_NAME, 0);
        if (oyk_sysv_tui_handle_key(&app, 's') != 0 ||
            oyk_sysv_tui_handle_key(&app, OYK_SYSV_KEY_CTRL_N) != 1 ||
            app.screen != OYK_SYSV_SCR_MENU ||
            oyk_sysv_tui_handle_key(&app, 's') != 1 ||
            app.screen != OYK_SYSV_SCR_SETTINGS ||
            oyk_sysv_tui_handle_key(&app, OYK_SYSV_KEY_CTRL_N) != 0 ||
            oyk_sysv_tui_handle_key(&app, OYK_SYSV_KEY_F10) != 0 ||
            app.screen != OYK_SYSV_SCR_SETTINGS ||
            oyk_sysv_tui_handle_key(&app, OYK_SYSV_KEY_ESC) != 1 ||
            app.screen != OYK_SYSV_SCR_MAIN) {
            std::printf("FAIL: OpenVMS modal preemption / closed-menu hotkey test\n");
            ++failures;
        }
    }

    if (failures == 0) {
        std::printf("All OpenVMS parity tests PASSED.\n");
    }
    return failures == 0 ? 0 : 1;
}
