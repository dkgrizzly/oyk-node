/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 KR4OYK - David Kuder */

#ifndef OYK_META_H
#define OYK_META_H

/*
 * Shared Strict ANSI C89 Branding, Protocol Disclosures, Canonical Fixtures,
 * Feature Flags, and Status-Bar Constants across all OYK NODE ports.
 */

#ifndef OYK_ENABLE_PRINTER
#define OYK_ENABLE_PRINTER 1
#endif

#ifndef OYK_HAS_PICOCALC_HW
#define OYK_HAS_PICOCALC_HW 0
#endif

#ifndef OYK_HAS_FLASH_LOGGING
#define OYK_HAS_FLASH_LOGGING 0
#endif

#ifndef OYK_HAS_AMIGA_PRIVATE_SCREEN
#define OYK_HAS_AMIGA_PRIVATE_SCREEN 0
#endif

/* Canonical project naming */
#define OYK_PRODUCT_NAME        "OYK NODE"
#define OYK_ABOUT_TITLE         "About OYK NODE"
#define OYK_TERMINAL_TITLE      "OYK NODE Local Terminal"

/* Standardized About lines */
#define OYK_ABOUT_LINE1         "OYK NODE, An Amateur Radio Packet Node by KR4OYK"
#define OYK_ABOUT_STD_CPP20     "Implemented in modular C++20."
#define OYK_ABOUT_STD_CPP98     "Implemented in modular C++98."
#define OYK_ABOUT_STD_C89       "Implemented in modular ANSI C89."
#define OYK_ABOUT_STD_C99       "Implemented in modular C99."
#define OYK_ABOUT_STD_ANDROID   "Implemented in modular Kotlin & C++20."

#define OYK_ABOUT_MODULES       "Modules: Node, BBS, CHAT, Terminal"
#define OYK_ABOUT_RADIO_STD     "Radio Protocols: AX.25, KISS, AXUDP, AXIP, Telnet"
#define OYK_ABOUT_RADIO_LORA    "Radio Protocols: AX.25, KISS, LoRa, AXUDP, AXIP, Telnet"
#define OYK_ABOUT_DATA_PROTO    "Data Protocols: YAPP"
#define OYK_ABOUT_GW_ALL        "Gateway Protocols: PPP, USB-NCM"
#define OYK_ABOUT_GW_PPP        "Gateway Protocols: PPP"
#define OYK_ABOUT_GW_NONE       ""

#define OYK_ABOUT_COPYRIGHT     "Copyright (C) 2026 KR4OYK - David Kuder"
#define OYK_ABOUT_LICENSE       "Licensed for redistribution under GPL-3.0 or later."

/* Per-port static third-party library & bundled font notices */
#define OYK_NOTICE_NONE         ""
#define OYK_NOTICE_VT100 \
    "Contains portions under copyright from Martin K. Schroder and Skip Hansen (oyk-vt100, GPL-3.0-or-later) " \
    "and X11 misc-fixed 6x10 font contributors (Public Domain)."
#define OYK_NOTICE_MTCP \
    "Contains portions under copyright from Michael B. Brutman (mTCP TCP/IP stack, GPL-3.0)."
#define OYK_NOTICE_DOS_GFX \
    "Contains built-in CP437 8x16 and 8x14 VGA/EGA bitmap font fallback tables."
#define OYK_NOTICE_TINYTMUX \
    "Contains portions under copyright from PJRC (Teensyduino & USBHost_t36, MIT), " \
    "Shawn Silverman (QNEthernet, MIT), Swedish Institute of Computer Science (lwIP, BSD-3-Clause), " \
    "Bill Greiman (SdFat, MIT), and ARM Limited (LittleFS, BSD-3-Clause)."
#define OYK_NOTICE_PICO \
    "Contains portions under copyright from Raspberry Pi Ltd (Pico SDK, BSD-3-Clause), " \
    "Swedish Institute of Computer Science (lwIP, BSD-3-Clause), and ARM Limited (LittleFS, BSD-3-Clause)."
#define OYK_NOTICE_PICOTERM \
    "Contains portions under copyright from Raspberry Pi Ltd (Pico SDK, BSD-3-Clause), " \
    "Martin K. Schroder and Skip Hansen (oyk-vt100, GPL-3.0-or-later), " \
    "Swedish Institute of Computer Science (lwIP, BSD-3-Clause), ARM Limited (LittleFS, BSD-3-Clause), " \
    "and sekigon-gonnoc (Pico-PIO-USB, MIT)."
#define OYK_NOTICE_LYRA \
    "Contains portions under copyright from RT-Thread Development Team & Rockchip Electronics " \
    "(RT-Thread / rk-hal, Apache-2.0), ChaN (FatFS, BSD), Swedish Institute of Computer Science " \
    "(lwIP, BSD-3-Clause), and ARM Limited (LittleFS, BSD-3-Clause)."
#define OYK_NOTICE_ESP32C6 \
    "Contains portions under copyright from Espressif Systems (ESP-IDF, Apache-2.0), " \
    "Swedish Institute of Computer Science (lwIP, BSD-3-Clause), and ARM Limited (LittleFS, BSD-3-Clause)."
#define OYK_NOTICE_ANDROID \
    "Contains portions under copyright from The Android Open Source Project and JetBrains " \
    "(Jetpack Compose, Material 3, AndroidX, Kotlin runtime, Apache-2.0)."
#define OYK_NOTICE_MACCLASSIC \
    "Linked statically against Retro68 Macintosh runtime libraries (Retro68 contributors, GPL-2.0+ runtime)."
#define OYK_NOTICE_GSOS \
    "Linked statically against vbcc 65C816 C runtime (Volker Barthelmann & Frank Wille)."
#define OYK_NOTICE_AMIGA \
    "Linked statically against libnix / m68k-amigaos C++98 runtime libraries."
#define OYK_NOTICE_ATARIST \
    "Linked statically against MiNTLib and GEMlib (GNU LGPL-2.1)."

/* Canonical unit test and UI gallery fixtures */
#define OYK_FIXTURE_LOCAL_BASE      "N0CALL"
#define OYK_FIXTURE_LOCAL_NODE      "N0CALL-7"
#define OYK_FIXTURE_LOCAL_ALIAS     "OYKNOD"
#define OYK_FIXTURE_LOCAL_BBS       "N0CALL-11"
#define OYK_FIXTURE_LOCAL_BBS_AL    "OYKBBS"
#define OYK_FIXTURE_LOCAL_CHAT      "N0CALL-12"
#define OYK_FIXTURE_LOCAL_CHAT_AL   "OYKCHT"
#define OYK_FIXTURE_LOCAL_TERM      "N0CALL-1"

#define OYK_FIXTURE_REMOTE_BASE     "R3MOTE"
#define OYK_FIXTURE_REMOTE_NODE     "R3MOTE-7"
#define OYK_FIXTURE_REMOTE_BBS      "R3MOTE-11"
#define OYK_FIXTURE_REMOTE_CHAT     "R3MOTE-12"
#define OYK_FIXTURE_REMOTE_TERM     "R3MOTE-1"

#define OYK_FIXTURE_LOG_DIR         "logs"
#define OYK_FIXTURE_MAIL_DIR        "mail"
#define OYK_FIXTURE_FILES_DIR       "files"
#define OYK_FIXTURE_INCOMING_DIR    "incoming"
#define OYK_FIXTURE_INC_SUBDIR      "R3MOTE-1"
#define OYK_FIXTURE_INC_FILE        "fieldday.txt"
#define OYK_FIXTURE_FILES_SUBDIR    "bulletins"
#define OYK_FIXTURE_FILES_WELCOME   "welcome.txt"
#define OYK_FIXTURE_FILES_README    "readme.txt"

#define OYK_FIXTURE_YAPP_UP_PATH    "files/bulletins/welcome.txt"
#define OYK_FIXTURE_YAPP_DN_FILE    "fieldday_log.txt"
#define OYK_FIXTURE_YAPP_DN_BYTES   16384UL
#define OYK_FIXTURE_YAPP_DN_TOTAL   25600UL
#define OYK_FIXTURE_YAPP_DN_PCT     64

/* Bottom status bar severity levels */
#define OYK_STATUS_READY            0
#define OYK_STATUS_WARN             1
#define OYK_STATUS_ERROR            2
#define OYK_STATUS_RECENT_SEC       300L

#define OYK_STATUS_TEXT_READY       "Ready."
#define OYK_STATUS_TEXT_WARN        "Warning!"
#define OYK_STATUS_TEXT_ERROR       "Error!"

#define OYK_DEFAULT_TERM_SSID       1
#define OYK_DEFAULT_NODE_SSID_VAL   7
#define OYK_DEFAULT_BBS_SSID_VAL    11
#define OYK_DEFAULT_CHAT_SSID_VAL   12

#endif /* OYK_META_H */
