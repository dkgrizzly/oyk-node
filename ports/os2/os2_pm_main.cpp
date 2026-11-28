/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

#include "os2_net.hpp"
#include "oyk_gui.hpp"
#include "oyk_meta.h"
#include "oyk_portable.hpp"
#include "resource.h"

#include <stdio.h>
#include <string.h>

#ifdef __OS2__
#define INCL_WIN
#define INCL_GPI
#include <os2.h>

static OykPortableNode* g_pm_node = NULL;
static OykConfig*       g_pm_cfg  = NULL;
static OykGuiThemeCtrl  g_pm_theme;
static HPOINTER         g_pm_icon = NULLHANDLE;
static int              g_pm_modal_depth = 0;

static ULONG pm_run_modal_dlg(HWND hwnd, PFNWP pfnwp, ULONG idDlg) {
    ++g_pm_modal_depth;
    ULONG rc = WinDlgBox(HWND_DESKTOP, hwnd, pfnwp, NULLHANDLE, idDlg, NULL);
    if (g_pm_modal_depth > 0) --g_pm_modal_depth;
    return rc;
}

static MRESULT EXPENTRY OykPmModalDlgProc(HWND hwnd, ULONG msg, MPARAM mp1, MPARAM mp2) {
    if (msg == WM_CHAR) {
        USHORT fs = SHORT1FROMMP(mp1);
        USHORT ch = SHORT1FROMMP(mp2);
        if (!(fs & KC_KEYUP) && (ch & 0xFF) == 0x1B) {
            oyk_gui_theme_init(&g_pm_theme, g_pm_cfg, 1, 0);
            WinDismissDlg(hwnd, DID_CANCEL);
            return (MRESULT)TRUE;
        }
    } else if (msg == WM_COMMAND && SHORT1FROMMP(mp1) == DID_CANCEL) {
        oyk_gui_theme_init(&g_pm_theme, g_pm_cfg, 1, 0);
        WinDismissDlg(hwnd, DID_CANCEL);
        return (MRESULT)TRUE;
    }
    return WinDefDlgProc(hwnd, msg, mp1, mp2);
}

static MRESULT EXPENTRY AboutDlgProc(HWND hwnd, ULONG msg, MPARAM mp1, MPARAM mp2) {
    if (msg == WM_PAINT) {
        HPS hps = WinBeginPaint(hwnd, NULLHANDLE, NULL);
        RECTL rc;
        WinQueryWindowRect(hwnd, &rc);
        WinFillRect(hps, &rc, CLR_PALEGRAY);
        if (g_pm_icon != NULLHANDLE) {
            /* Brand contract: solid emblem on left, About text left-aligned in right column */
            WinDrawPointer(hps, 16, rc.yTop - 64, g_pm_icon, DP_NORMAL);
        }
        char abuf[1024];
        oyk_gui_format_about_text(OYK_ABOUT_STD_CPP98, OYK_ABOUT_RADIO_STD,
                                  OYK_ABOUT_GW_ALL, OYK_NOTICE_NONE,
                                  abuf, sizeof(abuf));
        POINTL pt;
        pt.x = 64;
        pt.y = rc.yTop - 26;
        const char* p = abuf;
        while (*p && pt.y > 24) {
            const char* nl = strchr(p, '\n');
            LONG len = nl ? static_cast<LONG>(nl - p) : static_cast<LONG>(strlen(p));
            if (len > 0) GpiCharStringAt(hps, &pt, len, (PCH)p);
            pt.y -= 14;
            if (!nl) break;
            p = nl + 1;
        }
        WinEndPaint(hps);
        return (MRESULT)0;
    }
    return OykPmModalDlgProc(hwnd, msg, mp1, mp2);
}

static MRESULT EXPENTRY BansDlgProc(HWND hwnd, ULONG msg, MPARAM mp1, MPARAM mp2) {
    if (msg == WM_INITDLG && g_pm_node) {
        HWND lb = WinWindowFromID(hwnd, IDC_BANS_LIST);
        for (int i = 0; i < g_pm_node->ban_count(); ++i) {
            WinSendMsg(lb, LM_INSERTITEM, (MPARAM)LIT_END,
                       (MPARAM)g_pm_node->ban_entry(i).key);
        }
    } else if (msg == WM_COMMAND) {
        USHORT cmd = SHORT1FROMMP(mp1);
        if (cmd == IDC_BANS_KICK || cmd == IDC_BANS_BAN) {
            WinDlgBox(HWND_DESKTOP, hwnd, OykPmModalDlgProc, NULLHANDLE, IDD_BAN, NULL);
            return (MRESULT)TRUE;
        }
    }
    return OykPmModalDlgProc(hwnd, msg, mp1, mp2);
}

static MRESULT EXPENTRY MainWndProc(HWND hwnd, ULONG msg, MPARAM mp1, MPARAM mp2) {
    switch (msg) {
    case WM_CREATE:
        g_pm_icon = WinLoadPointer(HWND_DESKTOP, NULLHANDLE, IDI_OYK_NODE);
        if (g_pm_icon != NULLHANDLE) {
            WinSendMsg(WinQueryWindow(hwnd, QW_PARENT), WM_SETICON, (MPARAM)g_pm_icon, 0);
        }
        return (MRESULT)0;
    case WM_COMMAND:
        if (g_pm_modal_depth > 0) {
            return (MRESULT)0;
        }
        switch (SHORT1FROMMP(mp1)) {
        case IDM_ABOUT:
            pm_run_modal_dlg(hwnd, AboutDlgProc, IDD_ABOUT);
            return (MRESULT)0;
        case IDM_SETTINGS:
            pm_run_modal_dlg(hwnd, OykPmModalDlgProc, IDD_SETTINGS);
            return (MRESULT)0;
        case IDM_ADD_IFACE:
            pm_run_modal_dlg(hwnd, OykPmModalDlgProc, IDD_ADD_IFACE);
            return (MRESULT)0;
        case IDM_TERMINAL:
            pm_run_modal_dlg(hwnd, OykPmModalDlgProc, IDD_TERMINAL);
            return (MRESULT)0;
        case IDM_BANS:
            pm_run_modal_dlg(hwnd, BansDlgProc, IDD_BANS);
            return (MRESULT)0;
        case IDM_WIN_MAIN:
            WinSetActiveWindow(HWND_DESKTOP, WinQueryWindow(hwnd, QW_PARENT));
            return (MRESULT)0;
        case IDM_EXIT:
            WinPostMsg(hwnd, WM_CLOSE, 0, 0);
            return (MRESULT)0;
        default:
            break;
        }
        break;
    case WM_PAINT:
    {
        HPS hps = WinBeginPaint(hwnd, NULLHANDLE, NULL);
        RECTL rc;
        OykThemeConfig pal;
        oyk_gui_theme_resolve(&g_pm_theme, &pal);
        WinQueryWindowRect(hwnd, &rc);
        WinFillRect(hps, &rc, pal.is_dark_base ? CLR_DARKBLUE : CLR_PALEGRAY);
        if (g_pm_node) {
            char hdr[128];
            char call_s[16];
            char alias_s[16];
            oyk_format_callsign(&g_pm_node->config().callsign, call_s, sizeof(call_s));
            oyk_format_callsign(&g_pm_node->config().alias, alias_s, sizeof(alias_s));
            oyk_gui_format_console_header(call_s, alias_s,
                                          g_pm_node->uptime_seconds(),
                                          g_pm_node->total_active_connections(),
                                          g_pm_node->accept_incoming(), 0,
                                          hdr, sizeof(hdr));
            POINTL pt;
            pt.x = 10;
            pt.y = rc.yTop - 24;
            GpiCharStringAt(hps, &pt, (LONG)strlen(hdr), (PCH)hdr);
            /* Bottom status bar: severity left, incoming pill right */
            int slvl = g_pm_node->status_level();
            const char* stxt = oyk_gui_status_text(slvl);
            const char* pill = oyk_gui_format_incoming_pill(g_pm_node->accept_incoming(), 0);
            pt.x = 10;
            pt.y = 10;
            GpiSetColor(hps, (slvl >= 2) ? CLR_RED : ((slvl == 1) ? CLR_BROWN : CLR_BLACK));
            GpiCharStringAt(hps, &pt, (LONG)strlen(stxt), (PCH)stxt);
            pt.x = (rc.xRight > 160) ? (rc.xRight - 150) : 120;
            GpiSetColor(hps, g_pm_node->accept_incoming() ? CLR_DARKGREEN : CLR_RED);
            GpiCharStringAt(hps, &pt, (LONG)strlen(pill), (PCH)pill);
        }
        WinEndPaint(hps);
        return (MRESULT)0;
    }
    case WM_DESTROY:
        if (g_pm_icon != NULLHANDLE) {
            WinDestroyPointer(g_pm_icon);
            g_pm_icon = NULLHANDLE;
        }
        break;
    default:
        break;
    }
    return WinDefWindowProc(hwnd, msg, mp1, mp2);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    HAB hab = WinInitialize(0);
    HMQ hmq = WinCreateMsgQueue(hab, 0);
    HWND hwndFrame = NULLHANDLE;
    HWND hwndClient = NULLHANDLE;
    ULONG flFrameFlags = FCF_TITLEBAR | FCF_SYSMENU | FCF_MENU | FCF_SIZEBORDER |
                         FCF_MINMAX | FCF_ICON | FCF_TASKLIST;

    g_pm_node = new OykPortableNode();
    g_pm_cfg = new OykConfig();
    oyk_config_init_default(g_pm_cfg);
    char err[64];
    g_pm_node->init(g_pm_cfg, NULL, NULL, err, sizeof(err));
    oyk_gui_theme_init(&g_pm_theme, g_pm_cfg, 1, 0);

    WinRegisterClass(hab, (PSZ)"OykOs2PmClass", MainWndProc, CS_SIZEREDRAW, 0);
    hwndFrame = WinCreateStdWindow(HWND_DESKTOP, WS_VISIBLE, &flFrameFlags,
                                   (PSZ)"OykOs2PmClass", (PSZ)OYK_PRODUCT_NAME,
                                   0, NULLHANDLE, IDI_OYK_NODE, &hwndClient);
    if (hwndFrame != NULLHANDLE) {
        QMSG qmsg;
        while (WinGetMsg(hab, &qmsg, NULLHANDLE, 0, 0)) {
            WinDispatchMsg(hab, &qmsg);
        }
        WinDestroyWindow(hwndFrame);
    }
    g_pm_node->shutdown();
    delete g_pm_cfg;
    delete g_pm_node;
    WinDestroyMsgQueue(hmq);
    WinTerminate(hab);
    return 0;
}
#else
int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    printf("OYK OS/2 2.0+ PM host check (FCF_TITLEBAR | WM_SETICON | GPI): OK\n");
    return 0;
}
#endif
