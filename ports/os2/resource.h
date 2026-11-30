/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

#ifndef OYK_OS2_RESOURCE_H
#define OYK_OS2_RESOURCE_H

#define IDI_OYK_NODE        102
#define IDR_MAINMENU        101

#define IDM_ALLOW_INCOMING  201
#define IDM_DENY_INCOMING   202
#define IDM_TERMINAL        203
#define IDM_BANS            205
#define IDM_EXIT            206
#define IDM_FILES           207
#define IDM_SETTINGS        208
#define IDM_RIG_CONTROL     209
#define IDM_ABOUT           212
#define IDM_ADD_IFACE       213
#define IDM_TERM_HELP       214
#define IDM_WIN_MAIN        230
#define IDM_WIN_TERM        231

#define IDD_BANS            401
#define IDC_BANS_LIST       402
#define IDC_BANS_UNBAN      403
#define IDC_BANS_KICK       404
#define IDC_BANS_BAN        405

#define IDD_BAN             410
#define IDC_BAN_CALL        411
#define IDC_BAN_REASON      412
#define IDC_BAN_HARD        413
#define IDC_BAN_APPEAL      414
#define IDC_BAN_LIFT        415
#define IDC_KB_USERS        419

#define IDD_TERMINAL        420
#define IDC_LTERM_PORT      421
#define IDC_LTERM_TARGET    422
#define IDC_LTERM_OUTPUT    427
#define IDC_LTERM_STATUS    428
#define IDC_LTERM_INPUT     429
#define IDC_LTERM_SEND      430
#define IDC_LTERM_HELP      433

#define IDD_TERM_HELP       435
#define IDD_APPROVE         440
#define IDC_APP_INC_LIST    445
#define IDC_APP_FIL_LIST    446
#define IDC_APP_APPROVE     448

/* Settings Dialog (8 Tabs, including Peers and Theme) */
#define IDD_SETTINGS        450
#define IDC_SET_CALLSIGN    451
#define IDC_SET_ALIAS       452
#define IDC_SET_INCOMING    453
#define IDC_SET_BBS_EN      454
#define IDC_SET_CHAT_EN     455
#define IDC_SET_RIG_EN      456
#define IDC_SET_PRN_EN      457
#define IDC_SET_TERM_SSID   458
#define IDC_THM_SELECT      471
#define IDC_THM_PREVIEW     472

#define IDD_ADD_IFACE       460
#define IDC_WIZ_DRV_AXUDP   461
#define IDC_WIZ_DRV_KISS    462
#define IDC_WIZ_ALLOW_SAME  463
#define IDC_WIZ_POLICY      464

#define IDD_EXIT_PEERS      480
#define IDD_YAPP_UP         485
#define IDD_YAPP_DL         486
#define IDD_ABOUT           490

#endif /* OYK_OS2_RESOURCE_H */
