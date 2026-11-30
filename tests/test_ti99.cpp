// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 KR4OYK - David Kuder

#include "oyk_port_parity_tests.hpp"
#include "oyk_portable.hpp"
#include "dos_font8x16.hpp"
#include "ti99_core.h"
#include "ti99_rs232.h"
#include "ti99_sams.h"
#include "ti99_tipi.h"
#include "ti99_tui.h"
#include "ti99_vdp.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

static const char *ti99_custom_glyph_utf8(uint8_t ch) {
    switch (ch) {
        case 0x80: return "\xE2\x94\x8C"; /* ┌ */
        case 0x81: return "\xE2\x94\x80"; /* ─ */
        case 0x82: return "\xE2\x94\x90"; /* ┐ */
        case 0x83: return "\xE2\x94\x82"; /* │ */
        case 0x84: return "\xE2\x94\x94"; /* └ */
        case 0x85: return "\xE2\x94\x98"; /* ┘ */
        case 0x86: return "\xE2\x94\x9C"; /* ├ */
        case 0x87: return "\xE2\x94\xA4"; /* ┤ */
        case 0x88: return "\xE2\x94\xAC"; /* ┬ */
        case 0x89: return "\xE2\x94\xB4"; /* ┴ */
        case 0x8A: return "\xE2\x96\xB2"; /* ▲ */
        case 0x8B: return "\xE2\x96\xBC"; /* ▼ */
        case 0x8C: return "\xE2\x96\x88"; /* █ */
        case 0x8D: return "\xE2\x96\x91"; /* ░ */
        default:   return NULL;
    }
}

/* Standard TMS9918A / F18A 16-color BGR palette (colors 0..15) */
static const unsigned char kTi99TmsBgr[16][3] = {
    {0x00, 0x00, 0x00}, /* 0 Transparent -> Black */
    {0x00, 0x00, 0x00}, /* 1 Black */
    {0x42, 0xC8, 0x21}, /* 2 Medium Green */
    {0x78, 0xDC, 0x5E}, /* 3 Light Green */
    {0xED, 0x55, 0x54}, /* 4 Dark Blue */
    {0xFC, 0x76, 0x7D}, /* 5 Light Blue */
    {0x4D, 0x52, 0xD4}, /* 6 Dark Red */
    {0xF5, 0xEB, 0x42}, /* 7 Cyan */
    {0x54, 0x55, 0xFC}, /* 8 Medium Red */
    {0x78, 0x79, 0xFF}, /* 9 Light Red */
    {0x54, 0xC1, 0xD4}, /* 10 Dark Yellow */
    {0x80, 0xCE, 0xE6}, /* 11 Light Yellow */
    {0x3B, 0xB0, 0x21}, /* 12 Dark Green */
    {0xBA, 0x5B, 0xC9}, /* 13 Magenta */
    {0xCC, 0xCC, 0xCC}, /* 14 Gray */
    {0xFF, 0xFF, 0xFF}  /* 15 White */
};

static int ti99_tms_to_ansi_fg(int c) {
    static const int kFg[16] = { 30, 30, 32, 92, 34, 94, 31, 36, 31, 91, 33, 93, 32, 35, 37, 97 };
    return kFg[c & 15];
}

static int ti99_tms_to_ansi_bg(int c) {
    static const int kBg[16] = { 40, 40, 42, 102, 44, 104, 41, 46, 41, 101, 43, 103, 42, 45, 47, 107 };
    return kBg[c & 15];
}

static void ti99_write_f18a_ansi(const Ti99VdpState *vdp, const char *path) {
    FILE *fp = std::fopen(path, "wb");
    if (!fp) return;
    int last_fg = -1;
    int last_bg = -1;
    for (int r = 0; r < (int)vdp->rows; ++r) {
        for (int c = 0; c < (int)vdp->cols; ++c) {
            uint8_t ch = vdp->screen[r][c];
            uint8_t at = vdp->attr[r][c];
            int fg = (at >> 4) & 0x0F;
            int bg = at & 0x0F;
            if (fg != last_fg || bg != last_bg) {
                std::fprintf(fp, "\033[%d;%dm", ti99_tms_to_ansi_fg(fg), ti99_tms_to_ansi_bg(bg));
                last_fg = fg;
                last_bg = bg;
            }
            const char *u = ti99_custom_glyph_utf8(ch);
            if (u) {
                std::fputs(u, fp);
            } else if (ch >= 0x20U && ch <= 0x7EU) {
                std::fputc((int)ch, fp);
            } else {
                std::fputc(' ', fp);
            }
        }
        std::fputs("\033[0m\r\n", fp);
        last_fg = -1;
        last_bg = -1;
    }
    std::fclose(fp);
}

static void ti99_write_f18a_bmp(const Ti99VdpState *vdp, const OykDosFont *font, const char *path) {
    const int cols = (int)vdp->cols;
    const int rows = (int)vdp->rows;
    const int w = cols * 8;
    const int h = rows * 16;
    const size_t row_bytes = (size_t)w * 3U;
    const size_t img_bytes = row_bytes * (size_t)h;
    unsigned char hdr[54];
    std::memset(hdr, 0, sizeof(hdr));
    const uint32_t fsz = 54U + (uint32_t)img_bytes;
    hdr[0] = 'B'; hdr[1] = 'M';
    hdr[2] = (unsigned char)(fsz & 0xFFU);
    hdr[3] = (unsigned char)((fsz >> 8) & 0xFFU);
    hdr[4] = (unsigned char)((fsz >> 16) & 0xFFU);
    hdr[5] = (unsigned char)((fsz >> 24) & 0xFFU);
    hdr[10] = 54U;
    hdr[14] = 40U;
    hdr[18] = (unsigned char)(w & 0xFF);
    hdr[19] = (unsigned char)((w >> 8) & 0xFF);
    hdr[22] = (unsigned char)(h & 0xFF);
    hdr[23] = (unsigned char)((h >> 8) & 0xFF);
    hdr[26] = 1U;
    hdr[28] = 24U;
    FILE *fp = std::fopen(path, "wb");
    if (!fp) return;
    std::fwrite(hdr, 1U, sizeof(hdr), fp);
    unsigned char *scan = new unsigned char[row_bytes];
    for (int py = h - 1; py >= 0; --py) {
        int r = py / 16;
        int gy = py % 16;
        for (int c = 0; c < cols; ++c) {
            uint8_t ch = vdp->screen[r][c];
            uint8_t at = vdp->attr[r][c];
            const uint8_t *gl8 = ti99_vdp_custom_glyph_8x8(ch);
            const oyk_u8 *gl = gl8 ? NULL : oyk_dos_font_glyph_ptr(font, 16, ch);
            uint8_t bits = gl8 ? gl8[gy / 2] : (gl ? gl[gy] : 0U);
            int fg = (at >> 4) & 0x0F;
            int bg = at & 0x0F;
            for (int px = 0; px < 8; ++px) {
                int on = (bits & (0x80U >> px)) ? 1 : 0;
                const unsigned char *rgb = on ? kTi99TmsBgr[fg] : kTi99TmsBgr[bg];
                size_t off = (size_t)(c * 8 + px) * 3U;
                scan[off + 0] = rgb[0];
                scan[off + 1] = rgb[1];
                scan[off + 2] = rgb[2];
            }
        }
        std::fwrite(scan, 1U, row_bytes, fp);
    }
    delete[] scan;
    std::fclose(fp);
}

int main() {
    int failures = 0;

    /* 1. Shared portable cross-port parity suite */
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

    /* 2. TI-99/4A big-endian wire + AX.25/KISS + EOL parity */
    {
        uint8_t b2[2];
        uint8_t b4[4];
        ti99_be16_write(b2, 0x1234U);
        ti99_be32_write(b4, 0xCAFEBABEUL);
        if (ti99_be16_read(b2) != 0x1234U || ti99_be32_read(b4) != 0xCAFEBABEUL) {
            std::printf("FAIL: TI-99 big-endian helpers\n");
            ++failures;
        }

        uint8_t ax[64];
        uint8_t kiss[80];
        uint8_t dec_out[64];
        size_t ax_len = ti99_ax25_encode_ui("KR4OYK-7", "CQ",
                                            reinterpret_cast<const uint8_t *>("TI99"),
                                            4, ax, sizeof(ax));
        size_t k_len = ti99_kiss_encode(ax, ax_len, 0, kiss, sizeof(kiss));
        Ti99KissDecoder dec;
        ti99_kiss_init(&dec);
        size_t got = 0;
        for (size_t i = 0; i < k_len; ++i) {
            got = ti99_kiss_feed(&dec, kiss[i], dec_out, sizeof(dec_out));
        }
        if (got != ax_len || std::memcmp(ax, dec_out, ax_len) != 0) {
            std::printf("FAIL: TI-99 AX.25/KISS roundtrip\n");
            ++failures;
        }

        Ti99Config cfg;
        const char *crlf = "callsign=KR4OYK-9\r\nalias=TI99N\r\n";
        ti99_config_parse(crlf, std::strlen(crlf), &cfg);
        char ser[256];
        size_t ser_len = ti99_config_serialize(&cfg, ser, sizeof(ser));
        if (cfg.eol_mode != TI99_EOL_CRLF || ser_len == 0 || std::strstr(ser, "\r\n") == NULL) {
            std::printf("FAIL: TI-99 config CRLF preservation\n");
            ++failures;
        }
    }

    /* 3. SAMS 1MB, TIPI, RS232, and all 23 screens (F18A 80-col + 9918 40-col + root jail) */
    {
        Ti99SamsState sams;
        if (ti99_sams_probe(&sams) != 0) {
            std::printf("FAIL: TI-99 SAMS probe\n");
            ++failures;
        } else {
            const uint8_t pat[8] = {1, 2, 3, 4, 5, 6, 7, 8};
            uint8_t rd[8] = {0};
            ti99_sams_write_bank(&sams, 200, 16, pat, sizeof(pat));
            ti99_sams_read_bank(&sams, 200, 16, rd, sizeof(rd));
            if (std::memcmp(pat, rd, sizeof(pat)) != 0) {
                std::printf("FAIL: TI-99 SAMS bank read/write\n");
                ++failures;
            }
            ti99_sams_shutdown(&sams);
        }

        Ti99App app;
        Ti99VdpState vdp;
        ti99_app_init(&app, 1);

        Ti99FileEntry root_inc[8];
        uint8_t rn = ti99_app_list_files(&app, 0, root_inc, 8);
        for (uint8_t i = 0; i < rn; ++i) {
            if (std::strcmp(root_inc[i].name, "..") == 0) {
                std::printf("FAIL: TI-99 root jail leaked '..' at root\n");
                ++failures;
            }
        }
        ti99_app_cd(&app, 0, "UPLOADS");
        rn = ti99_app_list_files(&app, 0, root_inc, 8);
        if (rn == 0 || std::strcmp(root_inc[0].name, "..") != 0) {
            std::printf("FAIL: TI-99 subdir missing '..'\n");
            ++failures;
        }
        ti99_app_cd(&app, 0, "..");

        static const char *const kScreens[25] = {
            "main", "menu", "settings", "settings_bbs", "settings_chat",
            "settings_ifaces", "peers", "settings_rig", "settings_printer",
            "add_iface_1", "add_iface_2", "add_iface_3", "add_iface_4",
            "edit_iface", "edit_peer", "bans", "kick", "ban", "exit",
            "settings_theme", "terminal", "terminal_help", "files",
            "yapp_upload", "yapp_download"
        };
        const char *cap_dir = std::getenv("OYK_TI99_CAPTURE_DIR");
        if (!cap_dir || !cap_dir[0]) cap_dir = std::getenv("OYK_UI_CAPTURE_DIR");
        OykDosFont font;
        oyk_dos_font_init(&font);
        for (int f18a = 1; f18a >= 0; --f18a) {
            ti99_vdp_init(&vdp, f18a);
            for (int s = 0; s < 26; ++s) {
                const char *sname = (s < 25) ? kScreens[s] : "about";
                ti99_app_set_screen_by_name(&app, sname);
                ti99_tui_render(&vdp, &app);
                if (f18a && cap_dir && cap_dir[0]) {
                    char path[512];
                    std::snprintf(path, sizeof(path), "%s/ti99_%s.bmp", cap_dir, sname);
                    ti99_write_f18a_bmp(&vdp, &font, path);
                    std::snprintf(path, sizeof(path), "%s/ti99_%s.ansi", cap_dir, sname);
                    ti99_write_f18a_ansi(&vdp, path);
                }
                if (s == 25 && !ti99_vdp_find_text(&vdp, "O Y K")) {
                    std::printf("FAIL: TI-99 about screen missing logo (%s)\n",
                                f18a ? "F18A" : "40col");
                    ++failures;
                }
                if (s == 20 && !ti99_vdp_find_text(&vdp, "Ctrl-A Z:Help")) {
                    std::printf("FAIL: TI-99 terminal missing Ctrl-A Z:Help\n");
                    ++failures;
                }
            }
        }
        oyk_dos_font_shutdown(&font);
    }

    /* Check hotkey discipline: closed-menu single-letter suppression, Ctrl-N, modal preemption, Esc */
    {
        Ti99App app;
        ti99_app_init(&app, 0);
        if (ti99_app_handle_key(&app, 's') == 0 ||
            ti99_app_handle_key(&app, 'm') == 0 ||
            ti99_app_handle_key(&app, 'q') == 0 ||
            app.screen != TI99_SCR_MAIN) {
            std::printf("FAIL: TI-99 closed-menu single-letter hotkey was not ignored\n");
            ++failures;
        }
        if (ti99_app_handle_key(&app, TI99_KEY_CTRL_N) != 0 || app.screen != TI99_SCR_MENU) {
            std::printf("FAIL: TI-99 Ctrl-N did not open menu\n");
            ++failures;
        }
        if (ti99_app_handle_key(&app, TI99_KEY_RIGHT) != 0 || app.screen != TI99_SCR_MENU || !app.active_menu) {
            std::printf("FAIL: TI-99 Right arrow did not switch to Help menu\n");
            ++failures;
        }
        if (ti99_app_handle_key(&app, 'h') != 0 || app.screen != TI99_SCR_TERMINAL_HELP) {
            std::printf("FAIL: TI-99 Help menu 'h' did not open Terminal Hotkey Help\n");
            ++failures;
        }
        if (ti99_app_handle_key(&app, TI99_KEY_ESC) != 0 || app.screen != TI99_SCR_MAIN) {
            std::printf("FAIL: TI-99 Esc did not close Help->Terminal Hotkey Help\n");
            ++failures;
        }
        if (ti99_app_handle_key(&app, TI99_KEY_ALT_H) != 0 || app.screen != TI99_SCR_MENU ||
            ti99_app_handle_key(&app, '?') != 0 || app.screen != TI99_SCR_ABOUT) {
            std::printf("FAIL: TI-99 Alt-H -> ? did not open About\n");
            ++failures;
        }
        ti99_app_handle_key(&app, TI99_KEY_ESC);
        ti99_app_handle_key(&app, TI99_KEY_CTRL_N);
        if (ti99_app_handle_key(&app, 'c') == 0 || app.screen != TI99_SCR_MENU) {
            std::printf("FAIL: TI-99 stale menu shortcut 'c' was not removed\n");
            ++failures;
        }
        if (ti99_app_handle_key(&app, 's') != 0 || app.screen != TI99_SCR_SETTINGS) {
            std::printf("FAIL: TI-99 menu 's' did not open settings\n");
            ++failures;
        }
        if (ti99_app_handle_key(&app, TI99_KEY_CTRL_N) == 0 ||
            ti99_app_handle_key(&app, TI99_KEY_F10) == 0 ||
            ti99_app_handle_key(&app, TI99_KEY_F9) == 0 ||
            app.screen != TI99_SCR_SETTINGS) {
            std::printf("FAIL: TI-99 modal dialog did not preempt global hotkeys\n");
            ++failures;
        }
        if (ti99_app_handle_key(&app, '8') != 0 ||
            app.screen != TI99_SCR_THEME || app.settings_tab != 7) {
            std::printf("FAIL: TI-99 settings tab 8 did not activate Theme tab\n");
            ++failures;
        }
        if (ti99_app_handle_key(&app, TI99_KEY_ESC) != 0 || app.screen != TI99_SCR_MAIN) {
            std::printf("FAIL: TI-99 Esc did not close modal\n");
            ++failures;
        }
    }

    if (failures == 0) {
        std::printf("All TI-99/4A parity tests PASSED.\n");
    }
    return failures == 0 ? 0 : 1;
}
