// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 KR4OYK - David Kuder

#include "oyk/ui/ncurses_ui.hpp"
#include "oyk/ui/theme.hpp"
#include "oyk/protocol/yapp.hpp"
#include "../../ports/compat/oyk_tui.hpp"
#include "../../ports/compat/oyk_term.hpp"
#include "../../ports/compat/oyk_gui.hpp"
#include "../../ports/compat/oyk_meta.h"

#include <ncurses.h>
#include <arpa/inet.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstring>
#include <ctime>
#include <deque>
#include <filesystem>
#include <iomanip>
#include <mutex>
#include <sstream>
#include <vector>

namespace oyk::ui {

namespace {

constexpr int CP_HEADER   = 1;
constexpr int CP_OK       = 2;
constexpr int CP_WARN     = 3;
constexpr int CP_DANGER   = 4;
constexpr int CP_MENU     = 5;
constexpr int CP_MENU_SEL = 6;
constexpr int CP_BORDER   = 7;
constexpr int CP_NC_PANEL = 8;
constexpr int CP_NC_DIR   = 9;
constexpr int CP_NC_SEL   = 10;
constexpr int CP_BASE     = 11;
constexpr int CP_SHADOW   = 12;
constexpr int CP_PREVIEW_BASE = 13; // 13..31 for up to kThemeRoleCount swatches

// Draw a floating modal box with title and standard top-right [X] close button.
static void draw_modal_frame(WINDOW* win, int h, int w, const std::string& title,
                             bool has_colors, int border_pair = CP_BORDER,
                             bool bold_title = true) {
    OykTuiRect r{0, 0, h, w};
    if (has_colors && border_pair > 0) wattron(win, COLOR_PAIR(border_pair));
    box(win, 0, 0);
    if (has_colors && border_pair > 0) wattroff(win, COLOR_PAIR(border_pair));

    const int close_c = oyk_tui_close_btn_col(&r);
    const int max_t = (close_c >= 0) ? std::max(0, close_c - 3) : std::max(0, w - 4);
    if (!title.empty() && max_t > 2) {
        std::string t = " " + title.substr(0, static_cast<std::size_t>(max_t - 2)) + " ";
        if (bold_title) wattron(win, A_BOLD);
        mvwaddnstr(win, 0, 2, t.c_str(), max_t);
        if (bold_title) wattroff(win, A_BOLD);
    }
    if (close_c >= 0) {
        if (has_colors) wattron(win, COLOR_PAIR(CP_DANGER) | A_BOLD);
        else wattron(win, A_REVERSE | A_BOLD);
        mvwaddnstr(win, 0, close_c, has_colors ? " X " : "[X]", 3);
        if (has_colors) wattroff(win, COLOR_PAIR(CP_DANGER) | A_BOLD);
        else wattroff(win, A_REVERSE | A_BOLD);
    }
}

static bool hit_modal_close_btn(WINDOW* win, const MEVENT& mev) {
    int wy = 0, wx = 0, wh = 0, ww = 0;
    getbegyx(win, wy, wx);
    getmaxyx(win, wh, ww);
    OykTuiRect r{wy, wx, wh, ww};
    return oyk_tui_hit_close_btn(&r, mev.y, mev.x) != 0;
}

struct NcursesTuiCtx {
    WINDOW* win = nullptr;
    bool    has_colors = false;
};

static int ncurses_tui_attr_for_style(int style, bool has_colors) {
    if (!has_colors) {
        if (style == OYK_TUI_STYLE_DLG_SEL || style == OYK_TUI_STYLE_DLG_BAR ||
            style == OYK_TUI_STYLE_CLOSE_BTN || style == OYK_TUI_STYLE_MENU_SEL) {
            return A_REVERSE | A_BOLD;
        }
        return 0;
    }
    switch (style) {
        case OYK_TUI_STYLE_DLG_BAR:
        case OYK_TUI_STYLE_MENU_BAR:
            return COLOR_PAIR(CP_MENU);
        case OYK_TUI_STYLE_DLG_SEL:
        case OYK_TUI_STYLE_MENU_SEL:
            return COLOR_PAIR(CP_MENU_SEL) | A_BOLD;
        case OYK_TUI_STYLE_CLOSE_BTN:
        case OYK_TUI_STYLE_ERROR:
            return COLOR_PAIR(CP_DANGER) | A_BOLD;
        case OYK_TUI_STYLE_WARN:
            return COLOR_PAIR(CP_WARN);
        case OYK_TUI_STYLE_TITLE:
            return A_BOLD;
        case OYK_TUI_STYLE_DLG_BORDER:
            return COLOR_PAIR(CP_BORDER);
        default:
            return 0;
    }
}

static void ncurses_tui_put_text(void* ctx, int row, int col, int max_w, int style, const char* text) {
    auto* nc = static_cast<NcursesTuiCtx*>(ctx);
    if (!nc || !nc->win || row < 0 || col < 0 || max_w <= 0) return;
    int attr = ncurses_tui_attr_for_style(style, nc->has_colors);
    if (attr != 0) wattron(nc->win, attr);
    std::string padded(static_cast<std::size_t>(max_w), ' ');
    if (text) {
        std::size_t n = std::min<std::size_t>(static_cast<std::size_t>(max_w), std::strlen(text));
        padded.replace(0, n, text, n);
    }
    mvwaddnstr(nc->win, row, col, padded.c_str(), max_w);
    if (attr != 0) wattroff(nc->win, attr);
}

static OykTuiBackend make_ncurses_tui_backend(NcursesTuiCtx* ctx) {
    OykTuiBackend b{};
    b.ctx = ctx;
    b.put_text = ncurses_tui_put_text;
    b.is_monochrome = (ctx && !ctx->has_colors) ? 1 : 0;
    return b;
}

// Classic 2-col right, 1-row bottom translucent drop shadow for menus and modals.
struct NcursesShadow {
    WINDOW* right_win = nullptr;
    WINDOW* bot_win = nullptr;
    int y_ = 0;
    int x_ = 0;
    int h_ = 0;
    int w_ = 0;
    bool has_colors_ = false;

    NcursesShadow(int y, int x, int h, int w, bool has_colors)
        : y_(y), x_(x), h_(h), w_(w), has_colors_(has_colors) {
        capture();
    }
    ~NcursesShadow() { destroy(); }

    void destroy() {
        if (right_win) { delwin(right_win); right_win = nullptr; }
        if (bot_win) { delwin(bot_win); bot_win = nullptr; }
    }

    void capture() {
        destroy();
        int rows = 0, cols = 0;
        getmaxyx(stdscr, rows, cols);
        const chtype sattr = has_colors_
            ? (static_cast<chtype>(COLOR_PAIR(CP_SHADOW)) | (COLORS < 256 ? A_BOLD : 0))
            : A_DIM;
        auto sample_cell = [&](int sy, int sx) -> chtype {
            chtype raw = mvwinch(curscr, sy, sx);
            chtype ch = raw & (A_CHARTEXT | A_ALTCHARSET);
            if ((ch & A_CHARTEXT) == 0) ch = ' ';
            return ch | sattr;
        };

        const int rx = x_ + w_;
        const int ry = y_ + 1;
        const int rw = std::min(2, cols - rx);
        const int rh = std::min(h_, rows - ry);
        if (rw > 0 && rh > 0 && ry >= 0 && rx >= 0) {
            right_win = newwin(rh, rw, ry, rx);
            if (right_win) {
                for (int r = 0; r < rh; ++r) {
                    for (int c = 0; c < rw; ++c) {
                        mvwaddch(right_win, r, c, sample_cell(ry + r, rx + c));
                    }
                }
            }
        }

        const int by = y_ + h_;
        const int bx = x_ + 2;
        const int bw = std::min(w_ - 2, cols - bx);
        if (by >= 0 && by < rows && bx >= 0 && bw > 0) {
            bot_win = newwin(1, bw, by, bx);
            if (bot_win) {
                for (int c = 0; c < bw; ++c) {
                    mvwaddch(bot_win, 0, c, sample_cell(by, bx + c));
                }
            }
        }
    }

    void noutrefresh() {
        if (right_win) { touchwin(right_win); wnoutrefresh(right_win); }
        if (bot_win) { touchwin(bot_win); wnoutrefresh(bot_win); }
    }
};

struct CursesGuard {
    CursesGuard() {
        initscr();
        cbreak();
        noecho();
        keypad(stdscr, TRUE);
        curs_set(0);
        set_escdelay(25);
        timeout(200);
        mousemask(ALL_MOUSE_EVENTS | REPORT_MOUSE_POSITION, nullptr);
        mouseinterval(0);
    }
    ~CursesGuard() {
        mousemask(0, nullptr);
        curs_set(1);
        endwin();
    }
};

std::string format_hms(std::chrono::system_clock::time_point tp) {
    std::time_t tt = std::chrono::system_clock::to_time_t(tp);
    std::tm tm_buf{};
    localtime_r(&tt, &tm_buf);
    std::ostringstream oss;
    oss << std::put_time(&tm_buf, "%H:%M:%S");
    return oss.str();
}

std::string format_duration(uint64_t secs) {
    uint64_t h = secs / 3600;
    uint64_t m = (secs % 3600) / 60;
    uint64_t s = secs % 60;
    std::ostringstream oss;
    oss << std::setw(2) << std::setfill('0') << h << ":"
        << std::setw(2) << std::setfill('0') << m << ":"
        << std::setw(2) << std::setfill('0') << s;
    return oss.str();
}

std::string clip(const std::string& s, int max_len) {
    if (max_len <= 0) return {};
    if (static_cast<int>(s.size()) <= max_len) return s;
    if (max_len <= 2) return s.substr(0, static_cast<std::size_t>(max_len));
    return s.substr(0, static_cast<std::size_t>(max_len - 1)) + "~";
}

void print_clipped(int y, int x, int max_w, const std::string& text) {
    if (max_w <= 0) return;
    mvaddnstr(y, x, clip(text, max_w).c_str(), max_w);
}

} // namespace

struct NcursesUI::TermState {
    std::mutex mtx;
    uint64_t sid = 0;
    bool connecting = false;
    bool connected = false;
    bool is_local = false;
    bool opening_local = false;
    std::string port_id;
    ax25::Callsign remote_call{"UNKNOWN", 0};
    OykTermEolParser eol{};
    std::deque<std::string> lines;
    std::string cur_line;
    int scroll_offset = 0;
    std::string input;
    protocol::YappSession yapp{"incoming"};
    std::string last_yapp_status;

    TermState() {
        oyk_term_eol_init(&eol, OYK_TERM_EOL_CR, 1);
    }

    void append_line(const std::string& s) {
        lines.push_back(s);
        while (lines.size() > 400) lines.pop_front();
        scroll_offset = 0;
    }

    void append_bytes(const std::vector<uint8_t>& raw) {
        for (uint8_t b : raw) {
            int act = oyk_term_eol_feed_byte(&eol, b);
            if (act == OYK_TERM_ACT_NEWLINE) {
                append_line(cur_line);
                cur_line.clear();
            } else if (act == OYK_TERM_ACT_BS) {
                if (!cur_line.empty()) cur_line.pop_back();
            } else if (act == OYK_TERM_ACT_CHAR) {
                if (cur_line.size() < 1024) {
                    cur_line.push_back((b == '\t') ? ' ' : static_cast<char>(b));
                }
            }
        }
        if (!raw.empty()) scroll_offset = 0;
    }
};

NcursesUI::NcursesUI(node::NodeEngine& engine, std::atomic<bool>* external_stop_flag)
    : engine_(engine),
      external_stop_flag_(external_stop_flag),
      status_message_(OYK_STATUS_TEXT_READY) {}

NcursesUI::~NcursesUI() {
    close_terminal_session();
}

bool NcursesUI::has_active_terminal() const {
    if (!term_state_) return false;
    std::lock_guard<std::mutex> lk(term_state_->mtx);
    return term_state_->connected || term_state_->connecting;
}

void NcursesUI::close_terminal_session() {
    if (!term_state_) return;
    uint64_t sid = 0;
    {
        std::lock_guard<std::mutex> lk(term_state_->mtx);
        sid = term_state_->sid;
        term_state_->sid = 0;
        term_state_->connected = false;
        term_state_->connecting = false;
        term_state_->is_local = false;
        term_state_->yapp.reset();
    }
    if (sid != 0) {
        engine_.close_local_terminal(sid);
    }
}

void NcursesUI::set_status(const std::string& msg) {
    status_message_ = msg;
}

void NcursesUI::run() {
    CursesGuard guard;

    if (has_colors()) {
        start_color();
        use_default_colors();
        has_colors_ = true;
        apply_theme_colors();
    }

    bool should_exit = false;
    while (!should_exit) {
        if (external_stop_flag_ && external_stop_flag_->load()) {
            break;
        }

        if (term_state_) {
            std::lock_guard<std::mutex> lk(term_state_->mtx);
            if (!term_state_->is_local && term_state_->yapp.awaiting_overwrite()) {
                status_message_ = "Background terminal: YAPP overwrite confirmation needed (press Tab)";
            }
        }

        node::NodeSnapshot snap = engine_.snapshot();
        draw_screen(snap);

        int ch = getch();
        if (ch == ERR || ch == KEY_RESIZE) {
            continue;
        }
        if (ch == KEY_MOUSE) {
            MEVENT mev{};
            if (getmouse(&mev) == OK) {
                int r = 0, c = 0;
                getmaxyx(stdscr, r, c);
                (void)r;
                if (mev.bstate & (BUTTON3_CLICKED | BUTTON3_PRESSED)) {
                    open_node_menu(should_exit, 0);
                } else if (mev.bstate & (BUTTON1_CLICKED | BUTTON1_PRESSED)) {
                    if (mev.y == 0 && mev.x >= 1 && mev.x <= 6) {
                        open_node_menu(should_exit, 0);
                    } else if (mev.y == 0 && mev.x >= 8 && mev.x <= 13) {
                        open_node_menu(should_exit, 1);
                    } else if (mev.y == 0 && c > 28 && mev.x >= c - 13) {
                        open_node_menu(should_exit, 0);
                    } else if (mev.y == 0 && c > 28 && mev.x >= c - 36) {
                        modal_local_terminal();
                    } else if (mev.y == r - 1 && mev.x >= std::max(0, c - 19)) {
                        engine_.set_accept_incoming(!snap.accept_incoming);
                        set_status(!snap.accept_incoming ? "New incoming connections are now ALLOWED."
                                                         : "New incoming connections are now DENIED.");
                    }
                }
            }
            continue;
        }

        if (ch == 27) {
            timeout(0);
            int nx = getch();
            timeout(200);
            if (nx == 'n' || nx == 'N') {
                open_node_menu(should_exit, 0);
            } else if (nx == 'h' || nx == 'H') {
                open_node_menu(should_exit, 1);
            } else if (nx != ERR) {
                ungetch(nx);
            }
            continue;
        }

        switch (ch) {
            case '\t':
            case KEY_F(9):
                modal_local_terminal();
                break;
            case 14: /* Ctrl-N */
            case KEY_F(10):
                open_node_menu(should_exit, 0);
                break;
            case KEY_F(1):
                modal_about();
                break;
            default:
                break;
        }
    }
    close_terminal_session();
}

void NcursesUI::draw_box(int y, int x, int h, int w, const std::string& title) {
    if (h < 2 || w < 4) return;
    if (has_colors_) attron(COLOR_PAIR(CP_BORDER));

    mvaddch(y, x, ACS_ULCORNER);
    mvhline(y, x + 1, ACS_HLINE, w - 2);
    mvaddch(y, x + w - 1, ACS_URCORNER);

    for (int row = y + 1; row < y + h - 1; ++row) {
        mvaddch(row, x, ACS_VLINE);
        mvaddch(row, x + w - 1, ACS_VLINE);
    }

    mvaddch(y + h - 1, x, ACS_LLCORNER);
    mvhline(y + h - 1, x + 1, ACS_HLINE, w - 2);
    mvaddch(y + h - 1, x + w - 1, ACS_LRCORNER);

    if (!title.empty() && w > 6) {
        std::string label = " " + clip(title, w - 6) + " ";
        attron(A_BOLD);
        mvaddstr(y, x + 2, label.c_str());
        attroff(A_BOLD);
    }
    if (has_colors_) attroff(COLOR_PAIR(CP_BORDER));
}

void NcursesUI::draw_screen(const node::NodeSnapshot& snap) {
    erase();
    int rows = 0;
    int cols = 0;
    getmaxyx(stdscr, rows, cols);

    OykTuiConsoleLayout lay{};
    oyk_tui_compute_console_layout(rows, cols, &lay);

    if (lay.too_small) {
        mvprintw(0, 0, "Terminal too small (%dx%d). Minimum recommended: 80x24.", cols, rows);
        mvprintw(2, 0, "Node: %s | Conn: %zu | Incoming: %s",
                 snap.node_callsign.c_str(),
                 snap.total_active_connections,
                 snap.accept_incoming ? "ALLOWED" : "DENIED");
        mvprintw(4, 0, "Press Ctrl-N or F10 for Node menu.");
        refresh();
        return;
    }

    draw_menu_bar(cols);
    draw_header(snap, lay.banner_row, cols);

    draw_interfaces_pane(snap, lay.iface_box.top, lay.iface_box.left, lay.iface_box.h, lay.iface_box.w);
    draw_new_callsigns_pane(snap, lay.heard_box.top, lay.heard_box.left, lay.heard_box.h, lay.heard_box.w);
    if (has_colors_) attron(COLOR_PAIR(CP_BORDER));
    mvaddch(lay.heard_box.top, lay.heard_box.left, ACS_TTEE);
    mvaddch(lay.heard_box.top + lay.heard_box.h - 1, lay.heard_box.left, ACS_BTEE);
    if (has_colors_) attroff(COLOR_PAIR(CP_BORDER));
    draw_sessions_pane(snap, lay.conn_box.top, lay.conn_box.left, lay.conn_box.h, lay.conn_box.w);
    draw_log_pane(snap, lay.log_box.top, lay.log_box.left, lay.log_box.h, lay.log_box.w);

    // Bottom status bar: status severity/message left, INCOMING: ALLOW/DENY right
    const std::string badge = has_colors_
        ? (snap.accept_incoming ? " INCOMING: ALLOW " : " INCOMING: DENY  ")
        : (snap.accept_incoming ? "| INCOMING: ALLOW " : "| INCOMING: DENY  ");
    const int bx = std::max(0, cols - static_cast<int>(badge.size()));
    const int st_lvl = snap.status_level;
    const std::string left_msg = (st_lvl > 0)
        ? oyk_gui_status_text(st_lvl)
        : (status_message_.empty() ? std::string(OYK_STATUS_TEXT_READY) : status_message_);
    int st_cp = CP_BASE;
    if (st_lvl >= OYK_STATUS_ERROR) st_cp = CP_DANGER;
    else if (st_lvl == OYK_STATUS_WARN) st_cp = CP_WARN;
    if (has_colors_) attron(COLOR_PAIR(st_cp) | (st_lvl > 0 ? A_BOLD : 0));
    print_clipped(lay.status_row, 1, std::max(1, bx - 2), left_msg);
    if (has_colors_) attroff(COLOR_PAIR(st_cp) | (st_lvl > 0 ? A_BOLD : 0));

    if (has_colors_) {
        attron(COLOR_PAIR(snap.accept_incoming ? CP_OK : CP_DANGER) | A_BOLD | A_REVERSE);
    } else {
        attron(A_REVERSE | A_BOLD);
    }
    mvaddnstr(lay.status_row, bx, badge.c_str(), cols - bx);
    if (has_colors_) {
        attroff(COLOR_PAIR(snap.accept_incoming ? CP_OK : CP_DANGER) | A_BOLD | A_REVERSE);
    } else {
        attroff(A_REVERSE | A_BOLD);
    }

    refresh();
}

void NcursesUI::draw_menu_bar(int cols, int menu_open, bool in_terminal) {
    if (has_colors_) attron(COLOR_PAIR(CP_MENU));
    else attron(A_REVERSE);

    mvhline(0, 0, ' ', cols);

    if (menu_open == 1) {
        if (has_colors_) attron(COLOR_PAIR(CP_MENU_SEL) | A_BOLD);
        else attron(A_BOLD);
    }
    mvaddnstr(0, 1, " Node ", std::max(0, cols - 1));
    if (menu_open == 1) {
        if (has_colors_) attroff(COLOR_PAIR(CP_MENU_SEL) | A_BOLD);
        else attroff(A_BOLD);
    }

    if (has_colors_) attron(COLOR_PAIR(CP_MENU));
    else attron(A_REVERSE);

    if (cols > 15) {
        if (menu_open == 2) {
            if (has_colors_) attron(COLOR_PAIR(CP_MENU_SEL) | A_BOLD);
            else attron(A_BOLD);
        }
        mvaddnstr(0, 8, " Help ", std::max(0, cols - 8));
        if (menu_open == 2) {
            if (has_colors_) attroff(COLOR_PAIR(CP_MENU_SEL) | A_BOLD);
            else attroff(A_BOLD);
        }
    }

    if (has_colors_) attron(COLOR_PAIR(CP_MENU));
    else attron(A_REVERSE);
    const std::string hint = in_terminal ? "F9:Console   F10:Menu " : "F9:Terminal  F10:Menu ";
    if (cols > static_cast<int>(hint.size()) + 16) {
        mvaddnstr(0, cols - static_cast<int>(hint.size()), hint.c_str(),
                  static_cast<int>(hint.size()));
    }

    if (has_colors_) attroff(COLOR_PAIR(CP_MENU));
    else attroff(A_REVERSE);
}

void NcursesUI::draw_header(const node::NodeSnapshot& snap, int y, int cols) {
    if (has_colors_) attron(COLOR_PAIR(CP_HEADER) | A_BOLD);
    else attron(A_REVERSE | A_BOLD);

    mvhline(y, 0, ' ', cols);

    std::ostringstream left;
    left << " " << OYK_PRODUCT_NAME << ": " << snap.node_callsign;
    if (!snap.node_alias.empty()) {
        left << " (" << snap.node_alias << ")";
    }
    left << "  |  Up: " << format_duration(snap.uptime_seconds)
         << "  |  Active: " << snap.total_active_connections;
    print_clipped(y, 0, cols - 1, left.str());

    if (has_colors_) attroff(COLOR_PAIR(CP_HEADER) | A_BOLD);
    else attroff(A_REVERSE | A_BOLD);
}

void NcursesUI::draw_interfaces_pane(const node::NodeSnapshot& snap, int y, int x, int h, int w) {
    draw_box(y, x, h, w, "Radio Interfaces (Active Connections)");
    int inner_w = w - 4;
    if (inner_w <= 0 || h < 4) return;

    attron(A_BOLD | A_UNDERLINE);
    std::ostringstream hdr;
    hdr << std::left
        << std::setw(9) << "Port"
        << std::setw(7) << "Type"
        << std::setw(6) << "Conn"
        << std::setw(18) << "Status"
        << "RX/TX";
    print_clipped(y + 1, x + 2, inner_w, hdr.str());
    attroff(A_BOLD | A_UNDERLINE);

    int max_rows = h - 3;
    if (snap.interfaces.empty()) {
        print_clipped(y + 2, x + 2, inner_w, "(no radio interfaces configured)");
        return;
    }

    for (int i = 0; i < max_rows && i < static_cast<int>(snap.interfaces.size()); ++i) {
        const auto& iface = snap.interfaces[static_cast<std::size_t>(i)];
        std::ostringstream line;
        line << std::left
             << std::setw(9) << clip(iface.id, 8)
             << std::setw(7) << clip(iface.type, 6)
             << std::setw(6) << iface.active_connections
             << std::setw(18) << clip(iface.status, 17)
             << iface.rx_frames << "/" << iface.tx_frames;
        if (has_colors_) {
            attron(COLOR_PAIR(iface.running ? CP_OK : CP_DANGER));
        }
        print_clipped(y + 2 + i, x + 2, inner_w, line.str());
        if (has_colors_) {
            attroff(COLOR_PAIR(iface.running ? CP_OK : CP_DANGER));
        }
    }
}

void NcursesUI::draw_new_callsigns_pane(const node::NodeSnapshot& snap, int y, int x, int h, int w) {
    draw_box(y, x, h, w, "Last 5 New Callsigns Heard");
    int inner_w = w - 4;
    if (inner_w <= 0 || h < 4) return;

    attron(A_BOLD | A_UNDERLINE);
    std::ostringstream hdr;
    hdr << std::left
        << std::setw(4) << "#"
        << std::setw(11) << "Callsign"
        << std::setw(9) << "Port"
        << "Heard";
    print_clipped(y + 1, x + 2, inner_w, hdr.str());
    attroff(A_BOLD | A_UNDERLINE);

    int max_rows = std::min(5, h - 3);
    if (snap.last_new_callsigns.empty()) {
        print_clipped(y + 2, x + 2, inner_w, "(no callsigns heard yet)");
        return;
    }

    for (int i = 0; i < max_rows && i < static_cast<int>(snap.last_new_callsigns.size()); ++i) {
        const auto& rec = snap.last_new_callsigns[static_cast<std::size_t>(i)];
        std::ostringstream line;
        line << std::left
             << std::setw(4) << (std::to_string(i + 1) + ".")
             << std::setw(11) << clip(rec.callsign, 10)
             << std::setw(9) << clip(rec.interface_id, 8)
             << format_hms(rec.first_heard);
        print_clipped(y + 2 + i, x + 2, inner_w, line.str());
    }
}

void NcursesUI::draw_sessions_pane(const node::NodeSnapshot& snap, int y, int x, int h, int w) {
    std::ostringstream title;
    title << "Active Connections (" << snap.active_sessions.size()
          << ")  |  Banned Callsigns: " << snap.banned_callsigns.size();
    draw_box(y, x, h, w, title.str());

    int inner_w = w - 4;
    if (inner_w <= 0 || h < 4) return;

    attron(A_BOLD | A_UNDERLINE);
    std::ostringstream hdr;
    hdr << std::left
        << std::setw(6) << "ID"
        << std::setw(12) << "Callsign"
        << std::setw(10) << "Port"
        << std::setw(10) << "Dir"
        << std::setw(13) << "State"
        << std::setw(10) << "Since"
        << "Bridge";
    print_clipped(y + 1, x + 2, inner_w, hdr.str());
    attroff(A_BOLD | A_UNDERLINE);

    int max_rows = h - 3;
    if (snap.active_sessions.empty()) {
        print_clipped(y + 2, x + 2, inner_w, "(no active connections)");
        return;
    }

    for (int i = 0; i < max_rows && i < static_cast<int>(snap.active_sessions.size()); ++i) {
        const auto& s = snap.active_sessions[static_cast<std::size_t>(i)];
        std::ostringstream line;
        std::string role = (s.mode == node::SessionMode::RestrictedBan)
                               ? "BAN NOTICE"
                               : (s.mode == node::SessionMode::LocalTerminal)
                                     ? "LOCAL TERM"
                                     : (s.mode == node::SessionMode::Chat)
                                           ? "CHAT"
                                           : (s.mode == node::SessionMode::Bbs)
                                                 ? "BBS"
                                                 : (s.bridged_session_id ? ("<-> #" + std::to_string(s.bridged_session_id))
                                                                         : "NODE SHELL");
        line << std::left
             << std::setw(6) << ("#" + std::to_string(s.id))
             << std::setw(12) << clip(s.remote_call, 11)
             << std::setw(10) << clip(s.interface_id, 9)
             << std::setw(10) << (s.direction == node::SessionDirection::Inbound ? "INBOUND" : "OUTBOUND")
             << std::setw(13) << node::Session::state_name(s.state)
             << std::setw(10) << format_hms(s.connected_at)
             << role;
        print_clipped(y + 2 + i, x + 2, inner_w, line.str());
    }
}

void NcursesUI::draw_log_pane(const node::NodeSnapshot& snap, int y, int x, int h, int w) {
    draw_box(y, x, h, w, "Node Activity Log");
    int inner_w = w - 4;
    int max_rows = h - 2;
    if (inner_w <= 0 || max_rows <= 0) return;

    const int total = static_cast<int>(snap.recent_logs.size());
    const int start = std::max(0, total - max_rows);
    for (int i = start; i < total; ++i) {
        print_clipped(y + 1 + (i - start), x + 2, inner_w,
                      snap.recent_logs[static_cast<std::size_t>(i)]);
    }
}

void NcursesUI::open_node_menu(bool& should_exit, int initial_menu) {
    static const char* NODE_ITEMS[8] = {
        " [A] Allow Incoming Connections ",
        " [D] Deny Incoming Connections  ",
        " [L] Local Terminal...          ",
        " [F] Manage Files Area...       ",
        " [R] Radio Control...           ",
        " [S] Settings...                ",
        " [B] Kick / Ban Users...        ",
        " [X] Exit                       "
    };
    static const int NODE_ROWS[8] = { 1, 2, 4, 5, 6, 7, 8, 10 };
    static const char* HELP_ITEMS[2] = {
        " [H] Terminal Hotkey Help...    ",
        " [?] About OYK Node...          "
    };
    static const int HELP_ROWS[2] = { 1, 3 };

    int active_menu = (initial_menu == 1) ? 1 : 0;
    int chosen = -1;
    int rows = 0, cols = 0;
    getmaxyx(stdscr, rows, cols);
    if (rows < 14 || cols < 34) return;

    while (chosen < 0) {
        if (external_stop_flag_ && external_stop_flag_->load()) break;
        getmaxyx(stdscr, rows, cols);
        const int x = (active_menu == 0) ? 1 : 8;
        const int h = (active_menu == 0) ? 12 : 5;
        const int w = (active_menu == 0)
            ? std::min(36, cols - 2)
            : std::min(34, std::max(24, cols - 9));
        const int count = (active_menu == 0) ? 8 : 2;
        if (rows < h + 2 || w < 24) break;

        draw_screen(engine_.snapshot());
        draw_menu_bar(cols, active_menu + 1, false);
        refresh();

        WINDOW* win = newwin(h, w, 1, x);
        if (!win) break;
        int switch_to = -1;
        {
            NcursesShadow shadow(1, x, h, w, has_colors_);
            keypad(win, TRUE);
            wtimeout(win, 200);

            int sel = 0;
            while (chosen < 0 && switch_to < 0) {
                if (external_stop_flag_ && external_stop_flag_->load()) break;

                werase(win);
                box(win, 0, 0);
                if (active_menu == 0) {
                    mvwhline(win, 3, 1, ACS_HLINE, w - 2);
                    mvwhline(win, 9, 1, ACS_HLINE, w - 2);
                } else {
                    mvwhline(win, 2, 1, ACS_HLINE, w - 2);
                }

                const char* const* items = (active_menu == 0) ? NODE_ITEMS : HELP_ITEMS;
                const int* item_rows = (active_menu == 0) ? NODE_ROWS : HELP_ROWS;
                for (int i = 0; i < count; ++i) {
                    if (i == sel) wattron(win, A_REVERSE | A_BOLD);
                    mvwaddnstr(win, item_rows[i], 1, clip(items[i], w - 2).c_str(), w - 2);
                    if (i == sel) wattroff(win, A_REVERSE | A_BOLD);
                }
                shadow.noutrefresh();
                wnoutrefresh(win);
                doupdate();

                int ch = wgetch(win);
                if (ch == ERR) continue;
                if (ch == KEY_MOUSE) {
                    MEVENT mev{};
                    if (getmouse(&mev) == OK) {
                        int wy = 0, wx = 0;
                        getbegyx(win, wy, wx);
                        int ly = mev.y - wy;
                        int lx = mev.x - wx;
                        if (mev.bstate & BUTTON4_PRESSED) {
                            sel = (sel + count - 1) % count;
                        } else {
#ifdef BUTTON5_PRESSED
                            if (mev.bstate & BUTTON5_PRESSED) { sel = (sel + 1) % count; continue; }
#endif
                            if (mev.bstate & (BUTTON3_CLICKED | BUTTON3_PRESSED)) {
                                switch_to = -2;
                                break;
                            }
                            if (mev.bstate & (BUTTON1_CLICKED | BUTTON1_PRESSED)) {
                                if (mev.y == 0 && mev.x >= 1 && mev.x <= 6) {
                                    switch_to = (active_menu == 0) ? -2 : 0;
                                    break;
                                }
                                if (mev.y == 0 && mev.x >= 8 && mev.x <= 13) {
                                    switch_to = (active_menu == 1) ? -2 : 1;
                                    break;
                                }
                                if (ly < 0 || ly >= h || lx < 0 || lx >= w) {
                                    switch_to = -2;
                                    break;
                                }
                                for (int i = 0; i < count; ++i) {
                                    if (ly == item_rows[i]) {
                                        chosen = (active_menu == 0) ? i : (10 + i);
                                        break;
                                    }
                                }
                            }
                        }
                    }
                    continue;
                }
                if (ch == 27) {
                    wtimeout(win, 0);
                    int nx = wgetch(win);
                    wtimeout(win, 200);
                    if (nx == 'n' || nx == 'N') {
                        switch_to = (active_menu == 0) ? -2 : 0;
                    } else if (nx == 'h' || nx == 'H') {
                        switch_to = (active_menu == 1) ? -2 : 1;
                    } else {
                        if (nx != ERR) ungetch(nx);
                        switch_to = -2;
                    }
                    break;
                }
                if (ch == KEY_F(10) || ch == 14) {
                    switch_to = -2;
                    break;
                }
                if (ch == KEY_LEFT || ch == KEY_RIGHT) {
                    switch_to = 1 - active_menu;
                    break;
                }
                if (ch == KEY_UP) {
                    sel = (sel + count - 1) % count;
                } else if (ch == KEY_DOWN) {
                    sel = (sel + 1) % count;
                } else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) {
                    chosen = (active_menu == 0) ? sel : (10 + sel);
                } else if (active_menu == 0) {
                    if (ch == 'a' || ch == 'A') chosen = 0;
                    else if (ch == 'd' || ch == 'D') chosen = 1;
                    else if (ch == 'l' || ch == 'L') chosen = 2;
                    else if (ch == 'f' || ch == 'F') chosen = 3;
                    else if (ch == 'r' || ch == 'R') chosen = 4;
                    else if (ch == 's' || ch == 'S') chosen = 5;
                    else if (ch == 'b' || ch == 'B') chosen = 6;
                    else if (ch == 'x' || ch == 'X' || ch == 'q' || ch == 'Q') chosen = 7;
                } else {
                    if (ch == 'h' || ch == 'H') chosen = 10;
                    else if (ch == '?') chosen = 11;
                }
            }
        }
        delwin(win);
        if (switch_to == -2 || chosen >= 0) break;
        if (switch_to >= 0) active_menu = switch_to;
        else break;
    }
    draw_screen(engine_.snapshot());

    switch (chosen) {
        case 0:
            engine_.set_accept_incoming(true);
            set_status("New incoming connections are now ALLOWED.");
            break;
        case 1:
            engine_.set_accept_incoming(false);
            set_status("New incoming connections are now DENIED.");
            break;
        case 2:
            modal_local_terminal();
            break;
        case 3:
            modal_approve_incoming_files();
            break;
        case 4:
            modal_rig_control();
            break;
        case 5:
            modal_settings(0);
            break;
        case 6:
            modal_bans();
            break;
        case 7:
            if (modal_confirm_exit()) {
                should_exit = true;
            }
            break;
        case 10:
            modal_term_help();
            break;
        case 11:
            modal_about();
            break;
        default:
            break;
    }
}

void NcursesUI::apply_theme_palette(const ThemeConfig& t) {
    if (!has_colors_) return;
    auto pick = [&](ThemeRole r) -> int {
        const uint32_t rgb = t.colors[static_cast<std::size_t>(r)];
        if (COLORS >= 256) return rgb_to_xterm256(rgb);
        return rgb_to_ansi16(rgb) & 0x07;
    };
    const int c_bg = pick(ThemeRole::Bg);
    const int c_fg = pick(ThemeRole::Fg);
    init_pair(CP_BASE, static_cast<short>(c_fg), static_cast<short>(c_bg));
    init_pair(CP_HEADER, static_cast<short>(pick(ThemeRole::HeaderFg)), static_cast<short>(pick(ThemeRole::HeaderBg)));
    init_pair(CP_OK, static_cast<short>(pick(ThemeRole::Ok)), static_cast<short>(c_bg));
    init_pair(CP_WARN, static_cast<short>(pick(ThemeRole::Warn)), static_cast<short>(c_bg));
    init_pair(CP_DANGER, static_cast<short>(pick(ThemeRole::Error)), static_cast<short>(c_bg));
    init_pair(CP_MENU, static_cast<short>(pick(ThemeRole::ButtonFg)), static_cast<short>(pick(ThemeRole::ButtonBg)));
    init_pair(CP_MENU_SEL, static_cast<short>(pick(ThemeRole::SelectionFg)), static_cast<short>(pick(ThemeRole::SelectionBg)));
    init_pair(CP_BORDER, static_cast<short>(pick(ThemeRole::Border)), static_cast<short>(c_bg));
    init_pair(CP_NC_PANEL, static_cast<short>(pick(ThemeRole::PanelFg)), static_cast<short>(pick(ThemeRole::PanelBg)));
    init_pair(CP_NC_DIR, static_cast<short>(pick(ThemeRole::Accent)), static_cast<short>(pick(ThemeRole::PanelBg)));
    init_pair(CP_NC_SEL, static_cast<short>(pick(ThemeRole::SelectionFg)), static_cast<short>(pick(ThemeRole::SelectionBg)));
    if (COLORS >= 256) {
        init_pair(CP_SHADOW, 240, COLOR_BLACK);
    } else {
        init_pair(CP_SHADOW, COLOR_BLACK, COLOR_BLACK);
    }
    bkgd(COLOR_PAIR(CP_BASE));
}

void NcursesUI::apply_theme_colors() {
    if (!has_colors_) return;
    const node::NodeConfig cfg = engine_.config();
    const ThemeConfig t = resolve_effective_theme(cfg.theme_name, cfg.themes, false, true);
    apply_theme_palette(t);
}

bool NcursesUI::modal_file_selector(const std::string& title, std::string& selected_path_out) {
    struct Entry {
        std::string name;
        bool is_dir = false;
        uint64_t size = 0;
    };

    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path cur_dir = fs::current_path(ec);
    if (ec || cur_dir.empty()) cur_dir = ".";
    const fs::path base_dir = cur_dir;

    auto load_entries = [](const fs::path& dir) -> std::vector<Entry> {
        std::vector<Entry> dirs, files;
        if (dir.has_parent_path() && dir.parent_path() != dir) {
            dirs.push_back(Entry{"..", true, 0});
        }
        std::error_code lec;
        for (const auto& de : fs::directory_iterator(dir, lec)) {
            std::error_code sec;
            bool is_d = de.is_directory(sec);
            Entry e;
            e.name = de.path().filename().string();
            e.is_dir = is_d;
            if (!is_d) {
                e.size = de.file_size(sec);
                if (sec) e.size = 0;
                files.push_back(std::move(e));
            } else {
                dirs.push_back(std::move(e));
            }
        }
        auto cmp = [](const Entry& a, const Entry& b) {
            if (a.name == "..") return true;
            if (b.name == "..") return false;
            return a.name < b.name;
        };
        std::sort(dirs.begin(), dirs.end(), cmp);
        std::sort(files.begin(), files.end(), cmp);
        dirs.insert(dirs.end(), files.begin(), files.end());
        return dirs;
    };

    auto fmt_size = [](uint64_t sz) -> std::string {
        std::ostringstream oss;
        if (sz >= 1024ULL * 1024ULL) {
            oss << std::fixed << std::setprecision(1) << (static_cast<double>(sz) / (1024.0 * 1024.0)) << "M";
        } else if (sz >= 1024ULL) {
            oss << std::fixed << std::setprecision(1) << (static_cast<double>(sz) / 1024.0) << "K";
        } else {
            oss << sz << "B";
        }
        return oss.str();
    };

    int rows = 0, cols = 0;
    getmaxyx(stdscr, rows, cols);
    int w = std::min(76, std::max(44, cols - 4));
    int h = std::min(22, std::max(12, rows - 4));
    int y = std::max(1, (rows - h) / 2);
    int x = std::max(1, (cols - w) / 2);

    WINDOW* win = newwin(h, w, y, x);
    if (!win) return false;
    NcursesShadow shadow(y, x, h, w, has_colors_);
    keypad(win, TRUE);
    wtimeout(win, 200);
    if (has_colors_) wbkgd(win, COLOR_PAIR(CP_NC_PANEL));

    std::vector<Entry> entries = load_entries(cur_dir);
    int sel = 0;
    int top = 0;
    bool picked = false;

    while (true) {
        if (external_stop_flag_ && external_stop_flag_->load()) break;
        int list_h = std::max(1, h - 6);
        if (sel >= static_cast<int>(entries.size())) sel = std::max(0, static_cast<int>(entries.size()) - 1);
        if (sel < top) top = sel;
        if (sel >= top + list_h) top = sel - list_h + 1;

        werase(win);
        draw_modal_frame(win, h, w, title, has_colors_, CP_NC_PANEL, true);
        std::error_code rel_ec;
        fs::path rel_p = fs::relative(cur_dir, base_dir, rel_ec);
        std::string shown_dir = (!rel_ec && !rel_p.empty()) ? rel_p.string() : cur_dir.filename().string();
        if (shown_dir.empty()) shown_dir = ".";
        wattron(win, A_BOLD);
        mvwaddnstr(win, 1, 2, clip("Folder: " + shown_dir, w - 4).c_str(), w - 4);
        wattroff(win, A_BOLD);
        mvwhline(win, 2, 1, ACS_HLINE, w - 2);

        for (int i = 0; i < list_h && (top + i) < static_cast<int>(entries.size()); ++i) {
            const Entry& e = entries[static_cast<std::size_t>(top + i)];
            int inner_w = w - 4;
            int size_w = 10;
            int name_w = std::max(8, inner_w - size_w - 1);
            std::string right = e.is_dir ? "[DIR]" : fmt_size(e.size);
            std::ostringstream row;
            row << std::left << std::setw(name_w) << clip(e.name, name_w)
                << " " << std::right << std::setw(size_w - 1) << right;
            bool is_sel = (top + i == sel);
            if (is_sel) {
                if (has_colors_) wattron(win, COLOR_PAIR(CP_NC_SEL) | A_BOLD);
                else wattron(win, A_REVERSE | A_BOLD);
            } else if (e.is_dir && has_colors_) {
                wattron(win, COLOR_PAIR(CP_NC_DIR) | A_BOLD);
            }
            mvwaddnstr(win, 3 + i, 2, clip(row.str(), inner_w).c_str(), inner_w);
            if (is_sel) {
                if (has_colors_) wattroff(win, COLOR_PAIR(CP_NC_SEL) | A_BOLD);
                else wattroff(win, A_REVERSE | A_BOLD);
            } else if (e.is_dir && has_colors_) {
                wattroff(win, COLOR_PAIR(CP_NC_DIR) | A_BOLD);
            }
        }

        mvwhline(win, h - 3, 1, ACS_HLINE, w - 2);
        NcursesTuiCtx cctx{win, has_colors_};
        OykTuiBackend cb = make_ncurses_tui_backend(&cctx);
        const OykTuiButton fbtns[2] = { { "Upload", 1 }, { "Cancel", 1 } };
        oyk_tui_draw_button_row(&cb, h - 2, 2, w - 4, fbtns, 2, 0, "Up/Dn:Move  Bksp:Up");
        shadow.noutrefresh();
        wnoutrefresh(win);
        doupdate();

        int ch = wgetch(win);
        if (ch == ERR) continue;
        if (ch == KEY_MOUSE) {
            MEVENT mev{};
            if (getmouse(&mev) == OK) {
                int wy = 0, wx = 0;
                getbegyx(win, wy, wx);
                int ly = mev.y - wy;
                if (mev.bstate & BUTTON4_PRESSED) { if (sel > 0) --sel; continue; }
#ifdef BUTTON5_PRESSED
                if (mev.bstate & BUTTON5_PRESSED) { if (sel + 1 < static_cast<int>(entries.size())) ++sel; continue; }
#endif
                if (mev.bstate & (BUTTON3_CLICKED | BUTTON3_PRESSED)) break;
                if ((mev.bstate & (BUTTON1_CLICKED | BUTTON1_PRESSED | BUTTON1_DOUBLE_CLICKED)) &&
                    hit_modal_close_btn(win, mev)) break;
                if ((mev.bstate & (BUTTON1_CLICKED | BUTTON1_PRESSED | BUTTON1_DOUBLE_CLICKED)) &&
                    ly >= 3 && ly < 3 + list_h && (top + ly - 3) < static_cast<int>(entries.size())) {
                    int idx = top + (ly - 3);
                    if ((mev.bstate & BUTTON1_DOUBLE_CLICKED) || idx == sel) {
                        sel = idx;
                        ch = '\r';
                    } else {
                        sel = idx;
                        continue;
                    }
                } else {
                    continue;
                }
            } else {
                continue;
            }
        }
        if (ch == 27) break;
        if (ch == KEY_UP && sel > 0) {
            --sel;
        } else if (ch == KEY_DOWN && sel + 1 < static_cast<int>(entries.size())) {
            ++sel;
        } else if (ch == KEY_PPAGE) {
            sel = std::max(0, sel - list_h);
        } else if (ch == KEY_NPAGE) {
            sel = std::min(std::max(0, static_cast<int>(entries.size()) - 1), sel + list_h);
        } else if (ch == KEY_HOME) {
            sel = 0;
        } else if (ch == KEY_END && !entries.empty()) {
            sel = static_cast<int>(entries.size()) - 1;
        } else if (ch == KEY_BACKSPACE || ch == 127 || ch == '\b') {
            if (cur_dir.has_parent_path() && cur_dir.parent_path() != cur_dir) {
                cur_dir = cur_dir.parent_path();
                entries = load_entries(cur_dir);
                sel = 0;
                top = 0;
            }
        } else if ((ch == '\n' || ch == '\r' || ch == KEY_ENTER) && !entries.empty()) {
            const Entry& e = entries[static_cast<std::size_t>(sel)];
            if (e.is_dir) {
                if (e.name == "..") {
                    cur_dir = cur_dir.parent_path();
                } else {
                    cur_dir = cur_dir / e.name;
                }
                entries = load_entries(cur_dir);
                sel = 0;
                top = 0;
            } else {
                selected_path_out = (cur_dir / e.name).string();
                picked = true;
                break;
            }
        }
    }

    delwin(win);
    return picked;
}

void NcursesUI::modal_local_terminal() {
    if (!term_state_) {
        term_state_ = std::make_shared<TermState>();
        auto ts_init = term_state_;
        std::weak_ptr<TermState> wp(ts_init);
        ts_init->yapp.set_send_callback([this, wp](const std::vector<uint8_t>& pkt) {
            if (auto ts_locked = wp.lock()) {
                if (ts_locked->sid != 0) {
                    engine_.send_local_terminal_bytes(ts_locked->sid, pkt);
                }
            }
        });
        std::lock_guard<std::mutex> lk(ts_init->mtx);
        ts_init->append_line("*** Local Packet Terminal (YAPP / YAPP-C enabled for remote links)");
        ts_init->append_line("*** Downloads save to incoming/<CALLSIGN-SSID>/<file>");
        ts_init->append_line("*** Ctrl-A Z:Help  Ctrl-A B:BBS  Ctrl-A T:CHAT  F2:Connect  F9/Esc:Console");
        ts_init->append_line("*** All typed / commands pass through to remote CHAT/BBS.");
    }
    auto ts = term_state_;

    auto start_connect = [&](const std::string& port, const std::string& target) {
        uint64_t old_sid = 0;
        {
            std::lock_guard<std::mutex> lk(ts->mtx);
            old_sid = ts->sid;
            ts->sid = 0;
            ts->connected = false;
            ts->connecting = false;
            ts->opening_local = true;
            ts->cur_line.clear();
            ts->scroll_offset = 0;
            oyk_term_eol_init(&ts->eol, OYK_TERM_EOL_CR, 1);
            ts->yapp.reset();
        }
        if (old_sid != 0) engine_.close_local_terminal(old_sid);

        node::NodeEngine::LocalTerminalCallbacks cbs;
        cbs.on_connected = [ts](uint64_t sid) {
            std::lock_guard<std::mutex> lk(ts->mtx);
            if (ts->sid != sid) {
                if (ts->opening_local && ts->sid == 0 && sid != 0) {
                    ts->sid = sid;
                } else {
                    return;
                }
            }
            ts->connecting = false;
            ts->connected = true;
            if (!ts->opening_local) {
                ts->append_line("*** Connected to " + ts->remote_call.str() + " via " + ts->port_id);
            }
        };
        cbs.on_rx_bytes = [ts](uint64_t sid, const std::vector<uint8_t>& bytes) {
            std::lock_guard<std::mutex> lk(ts->mtx);
            if (ts->sid != sid) {
                if (ts->opening_local && ts->sid == 0 && sid != 0) {
                    ts->sid = sid;
                } else {
                    return;
                }
            }
            if (ts->is_local || ts->opening_local) {
                ts->append_bytes(bytes);
                return;
            }
            std::vector<uint8_t> plain;
            ts->yapp.feed_bytes(bytes.data(), bytes.size(), plain);
            if (!plain.empty()) {
                ts->append_bytes(plain);
            }
            auto yp = ts->yapp.progress();
            if (!yp.status_message.empty() && yp.status_message != ts->last_yapp_status) {
                ts->last_yapp_status = yp.status_message;
                ts->append_line("*** " + yp.status_message);
            }
        };
        cbs.on_closed = [ts](uint64_t sid, const std::string& reason) {
            std::lock_guard<std::mutex> lk(ts->mtx);
            if (ts->sid != sid) return;
            if (!ts->cur_line.empty()) {
                ts->append_line(ts->cur_line);
                ts->cur_line.clear();
            }
            ts->sid = 0;
            ts->connecting = false;
            ts->connected = false;
            ts->is_local = false;
            ts->opening_local = false;
            ts->yapp.reset();
            ts->append_line("*** Disconnected (" + reason + ")");
        };

        uint64_t new_sid = 0;
        ax25::Callsign resolved;
        bool is_local = false;
        std::string err;
        bool ok = engine_.open_local_terminal(port, target, std::move(cbs), new_sid, &resolved, err, &is_local);
        if (ok) {
            std::lock_guard<std::mutex> lk(ts->mtx);
            ts->opening_local = false;
            ts->sid = new_sid;
            ts->is_local = is_local;
            ts->connecting = !is_local;
            ts->connected = is_local;
            ts->port_id = is_local ? "local" : port;
            ts->remote_call = resolved;
            ts->yapp.set_remote_callsign(resolved);
            if (!is_local) {
                ts->append_line("*** Connecting to " + resolved.str() + " on " + port + "...");
            }
        } else {
            std::lock_guard<std::mutex> lk(ts->mtx);
            ts->opening_local = false;
            ts->append_line("*** Connect error: " + err);
        }
    };

    auto prompt_connect = [&]() {
        auto snap = engine_.snapshot();
        std::string def_port = snap.interfaces.empty() ? "axudp0" : snap.interfaces[0].id;
        for (const auto& iface : snap.interfaces) {
            if (iface.type != "telnet") {
                def_port = iface.id;
                break;
            }
        }

        int rows = 0, cols = 0;
        getmaxyx(stdscr, rows, cols);
        int w = std::min(62, cols - 4);
        int h = 9;
        int cy = std::max(1, (rows - h) / 2);
        int cx = std::max(1, (cols - w) / 2);
        WINDOW* cw = newwin(h, w, cy, cx);
        if (!cw) return;
        NcursesShadow cshadow(cy, cx, h, w, has_colors_);
        keypad(cw, TRUE);
        wtimeout(cw, 200);

        std::string port_in = def_port;
        std::string call_in;
        int focus = 1; // start in Callsign box
        while (true) {
            if (external_stop_flag_ && external_stop_flag_->load()) break;
            curs_set(1);
            werase(cw);
            draw_modal_frame(cw, h, w, "Connect to Remote Packet Node", has_colors_, CP_BORDER);
            mvwaddnstr(cw, 2, 2, "Port    : ", w - 4);
            if (focus == 0) wattron(cw, A_UNDERLINE | A_BOLD);
            mvwaddnstr(cw, 2, 12, clip(port_in, w - 14).c_str(), w - 14);
            if (focus == 0) wattroff(cw, A_UNDERLINE | A_BOLD);

            mvwaddnstr(cw, 4, 2, "Target  : ", w - 4);
            if (focus == 1) wattron(cw, A_UNDERLINE | A_BOLD);
            mvwaddnstr(cw, 4, 12, clip(call_in, w - 14).c_str(), w - 14);
            if (focus == 1) wattroff(cw, A_UNDERLINE | A_BOLD);

            mvwaddnstr(cw, 6, 2, clip("LOCAL, CHAT, CALL, or CALL@ip:port | Tab:Field Enter:Go Esc:Cancel", w - 4).c_str(), w - 4);
            wmove(cw, focus == 0 ? 2 : 4, 12 + static_cast<int>((focus == 0 ? port_in : call_in).size()));
            cshadow.noutrefresh();
            wnoutrefresh(cw);
            doupdate();

            int ch = wgetch(cw);
            if (ch == ERR) continue;
            if (ch == KEY_MOUSE) {
                MEVENT mev{};
                if (getmouse(&mev) == OK) {
                    if (mev.bstate & (BUTTON3_CLICKED | BUTTON3_PRESSED)) break;
                    if ((mev.bstate & (BUTTON1_CLICKED | BUTTON1_PRESSED)) && hit_modal_close_btn(cw, mev)) break;
                }
                continue;
            }
            if (ch == 27) break;
            if (ch == '\t') {
                focus = 1 - focus;
            } else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) {
                if (!port_in.empty()) {
                    curs_set(0);
                    cshadow.destroy();
                    delwin(cw);
                    start_connect(port_in, call_in);
                    return;
                }
            } else if (ch == KEY_BACKSPACE || ch == 127 || ch == '\b') {
                std::string& fld = (focus == 0) ? port_in : call_in;
                if (!fld.empty()) fld.pop_back();
            } else if (ch >= 32 && ch < 127) {
                std::string& fld = (focus == 0) ? port_in : call_in;
                if (fld.size() < 48) fld.push_back(static_cast<char>(ch));
            }
        }
        curs_set(0);
        cshadow.destroy();
        delwin(cw);
    };

    auto prompt_overwrite = [&](const std::string& path_str) -> bool {
        int rows = 0, cols = 0;
        getmaxyx(stdscr, rows, cols);
        int w = std::min(68, cols - 4);
        int h = 7;
        int oy = std::max(1, (rows - h) / 2);
        int ox = std::max(1, (cols - w) / 2);
        WINDOW* ow = newwin(h, w, oy, ox);
        if (!ow) return false;
        NcursesShadow oshadow(oy, ox, h, w, has_colors_);
        keypad(ow, TRUE);
        wtimeout(ow, 200);
        bool allow = false;
        while (true) {
            if (external_stop_flag_ && external_stop_flag_->load()) break;
            werase(ow);
            draw_modal_frame(ow, h, w, "YAPP File Already Exists", has_colors_, CP_BORDER);
            mvwaddnstr(ow, 2, 2, clip("File: " + path_str, w - 4).c_str(), w - 4);
            mvwaddnstr(ow, 4, 2, "Overwrite existing file?  [Y] Yes   [N] No", w - 4);
            oshadow.noutrefresh();
            wnoutrefresh(ow);
            doupdate();
            int ch = wgetch(ow);
            if (ch == ERR) continue;
            if (ch == KEY_MOUSE) {
                MEVENT mev{};
                if (getmouse(&mev) == OK) {
                    if (mev.bstate & (BUTTON3_CLICKED | BUTTON3_PRESSED)) { allow = false; break; }
                    if ((mev.bstate & (BUTTON1_CLICKED | BUTTON1_PRESSED)) && hit_modal_close_btn(ow, mev)) {
                        allow = false;
                        break;
                    }
                }
                continue;
            }
            if (ch == 'y' || ch == 'Y') { allow = true; break; }
            if (ch == 'n' || ch == 'N' || ch == 27) { allow = false; break; }
        }
        oshadow.destroy();
        delwin(ow);
        return allow;
    };

    auto start_yapp_upload = [&]() {
        bool is_conn = false;
        bool is_loc = false;
        {
            std::lock_guard<std::mutex> lk(ts->mtx);
            is_conn = ts->connected;
            is_loc = ts->is_local;
        }
        if (!is_conn) {
            if (const char* yd = std::getenv("OYK_UI_YAPP_DEMO"); yd && yd[0] == '1') {
                curs_set(0);
                std::string chosen_file;
                (void)modal_file_selector("YAPP Upload - Select File", chosen_file);
                curs_set(1);
                return;
            }
            std::lock_guard<std::mutex> lk(ts->mtx);
            ts->append_line("*** Connect to a remote node first before YAPP upload (F2).");
        } else if (is_loc) {
            if (const char* yd = std::getenv("OYK_UI_YAPP_DEMO"); yd && yd[0] == '1') {
                curs_set(0);
                std::string chosen_file;
                (void)modal_file_selector("YAPP Upload - Select File", chosen_file);
                curs_set(1);
                return;
            }
            std::lock_guard<std::mutex> lk(ts->mtx);
            ts->append_line("*** YAPP file transfer is disallowed when both sides are local.");
        } else {
            curs_set(0);
            std::string chosen_file;
            bool ok = modal_file_selector("YAPP Upload - Select File", chosen_file);
            curs_set(1);
            if (ok) {
                std::lock_guard<std::mutex> lk(ts->mtx);
                std::string err;
                if (!ts->yapp.start_send(chosen_file, err)) {
                    ts->append_line("*** YAPP upload error: " + err);
                } else {
                    ts->last_yapp_status = ts->yapp.progress().status_message;
                    ts->append_line("*** " + ts->last_yapp_status);
                }
            }
        }
    };

    auto show_terminal_help = [&]() -> int {
        return modal_term_help();
    };

    auto execute_term_cmd = [&](int cmd) -> bool {
        switch (cmd) {
            case OYK_TCMD_CONNECT:
                prompt_connect();
                return false;
            case OYK_TCMD_LOCAL:
                start_connect("local", "LOCAL");
                return false;
            case OYK_TCMD_BBS:
                start_connect("local", "BBS");
                return false;
            case OYK_TCMD_CHAT:
                start_connect("local", "CHAT");
                return false;
            case OYK_TCMD_DISCONNECT: {
                uint64_t sid = 0;
                {
                    std::lock_guard<std::mutex> lk(ts->mtx);
                    sid = ts->sid;
                    ts->yapp.cancel("Disconnected");
                }
                if (sid != 0) engine_.close_local_terminal(sid);
                return false;
            }
            case OYK_TCMD_YAPP_SEND:
                start_yapp_upload();
                return false;
            case OYK_TCMD_YAPP_ABORT: {
                std::lock_guard<std::mutex> lk(ts->mtx);
                ts->yapp.cancel("Cancelled by user");
                ts->append_line("*** YAPP transfer aborted.");
                return false;
            }
            case OYK_TCMD_CYCLE_EOL: {
                std::lock_guard<std::mutex> lk(ts->mtx);
                oyk_term_eol_cycle_mode(&ts->eol);
                ts->append_line(std::string("*** Terminal EOL set to ") +
                                oyk_term_eol_label(&ts->eol) + ".");
                return false;
            }
            case OYK_TCMD_PORTS: {
                auto snap = engine_.snapshot();
                std::lock_guard<std::mutex> lk(ts->mtx);
                ts->append_line("*** Configured Interfaces:");
                for (const auto& iface : snap.interfaces) {
                    ts->append_line("  " + iface.id + " [" + iface.type + "] " + iface.status);
                }
                return false;
            }
            case OYK_TCMD_CLEAR: {
                std::lock_guard<std::mutex> lk(ts->mtx);
                ts->lines.clear();
                ts->cur_line.clear();
                ts->scroll_offset = 0;
                return false;
            }
            case OYK_TCMD_REDRAW:
                clearok(stdscr, TRUE);
                return false;
            case OYK_TCMD_CONSOLE:
                return true;
            case OYK_TCMD_SEND_CTRL_A: {
                uint64_t sid = 0;
                bool is_conn = false;
                {
                    std::lock_guard<std::mutex> lk(ts->mtx);
                    sid = ts->sid;
                    is_conn = ts->connected;
                }
                if (is_conn && sid != 0) {
                    std::vector<uint8_t> bytes(1, 0x01);
                    engine_.send_local_terminal_bytes(sid, bytes);
                } else {
                    std::lock_guard<std::mutex> lk(ts->mtx);
                    ts->append_line("*** Not connected. Press Ctrl-A Z for help or Ctrl-A B / F2.");
                }
                return false;
            }
            default:
                return false;
        }
    };

    std::string& input = ts->input;
    bool ctrl_a_pending = false;
    curs_set(1);

    while (true) {
        if (external_stop_flag_ && external_stop_flag_->load()) break;

        // Check if incoming YAPP transfer is waiting for overwrite confirmation
        std::string pending_overwrite_path;
        {
            std::lock_guard<std::mutex> lk(ts->mtx);
            if (!ts->is_local && ts->yapp.awaiting_overwrite()) {
                pending_overwrite_path = ts->yapp.progress().target_path;
            }
        }
        if (!pending_overwrite_path.empty()) {
            curs_set(0);
            bool allow = prompt_overwrite(pending_overwrite_path);
            curs_set(1);
            std::lock_guard<std::mutex> lk(ts->mtx);
            ts->yapp.resolve_overwrite(allow);
            auto yp = ts->yapp.progress();
            if (!yp.status_message.empty() && yp.status_message != ts->last_yapp_status) {
                ts->last_yapp_status = yp.status_message;
                ts->append_line("*** " + yp.status_message);
            }
        }

        int rows = 0, cols = 0;
        getmaxyx(stdscr, rows, cols);
        OykTuiTermLayout tlay{};
        oyk_tui_compute_term_layout(rows, cols, &tlay);
        erase();

        // Top menu bar on Terminal
        std::string term_call;
        bool term_conn = false;
        std::string term_eol = "CRLF";
        protocol::YappProgress yp;
        std::vector<std::string> wrapped_rows;
        const int wrap_w = std::max(1, cols - 2);
        const int body_h = tlay.body_rows;
        {
            std::lock_guard<std::mutex> lk(ts->mtx);
            yp = ts->yapp.progress();
            term_conn = ts->connected;
            term_call = ts->remote_call.str();
            term_eol = oyk_term_eol_label(&ts->eol);

            auto append_wrapped = [&](const std::string& s) {
                std::vector<OykTermWrapSpan> spans(std::max<std::size_t>(16, s.size() / static_cast<std::size_t>(wrap_w) + 4));
                int sc = oyk_term_wrap_line(s.c_str(), s.size(), wrap_w,
                                            spans.data(), static_cast<int>(spans.size()));
                for (int si = 0; si < sc; ++si) {
                    wrapped_rows.push_back(s.substr(spans[si].start, spans[si].len));
                }
            };
            for (const auto& l : ts->lines) {
                append_wrapped(l);
            }
            if (!ts->cur_line.empty()) {
                append_wrapped(ts->cur_line);
            }

            const int total_wrapped = static_cast<int>(wrapped_rows.size());
            const int max_scroll = std::max(0, total_wrapped - body_h);
            ts->scroll_offset = std::clamp(ts->scroll_offset, 0, max_scroll);

            const int start = std::max(0, max_scroll - ts->scroll_offset);
            const int end = std::min(total_wrapped, start + body_h);
            if (start > 0 || end < total_wrapped) {
                wrapped_rows.assign(wrapped_rows.begin() + start, wrapped_rows.begin() + end);
            }
        }

        draw_menu_bar(cols, 0, true);

        int row = tlay.body_top;
        for (const auto& l : wrapped_rows) {
            if (row >= tlay.body_top + body_h) break;
            mvaddnstr(row++, 1, l.c_str(), wrap_w);
        }

        // Terminal status bar
        std::string yapp_ov;
        if (!ctrl_a_pending && yp.state != protocol::YappState::Idle && !yp.status_message.empty()) {
            yapp_ov = yp.status_message + " (" + std::to_string(yp.bytes_transferred) +
                      (yp.total_bytes > 0 ? ("/" + std::to_string(yp.total_bytes)) : "") + " B)";
        }
        NcursesTuiCtx tctx{stdscr, has_colors_};
        OykTuiBackend tb = make_ncurses_tui_backend(&tctx);
        oyk_tui_draw_term_status_bar(&tb, tlay.hotkey_row, cols,
                                     term_conn ? 1 : 0, term_call.c_str(),
                                     1, term_eol.c_str(),
                                     ctrl_a_pending ? 1 : 0, yapp_ov.c_str());

        // Command input row (horizontal scroll)
        const int in_avail = std::max(1, cols - 3);
        std::size_t in_start = 0;
        int cur_col = 0;
        oyk_term_input_slice(input.size(), in_avail, &in_start, &cur_col);
        mvaddstr(tlay.input_row, 0, "> ");
        mvaddnstr(tlay.input_row, 2, input.c_str() + in_start, in_avail);
        move(tlay.input_row, std::min(cols - 1, 2 + cur_col));
        refresh();

        int ch = getch();
        if (ch == ERR || ch == KEY_RESIZE) continue;
        if (ch == KEY_MOUSE) {
            MEVENT mev{};
            if (getmouse(&mev) == OK) {
                if (mev.bstate & (BUTTON3_CLICKED | BUTTON3_PRESSED)) break;
                if (mev.bstate & BUTTON4_PRESSED) {
                    std::lock_guard<std::mutex> lk(ts->mtx);
                    ts->scroll_offset += 3;
                }
#ifdef BUTTON5_PRESSED
                else if (mev.bstate & BUTTON5_PRESSED) {
                    std::lock_guard<std::mutex> lk(ts->mtx);
                    ts->scroll_offset = std::max(0, ts->scroll_offset - 3);
                }
#endif
                else if ((mev.bstate & (BUTTON1_CLICKED | BUTTON1_PRESSED)) && mev.y == tlay.hotkey_row) {
                    if (mev.x >= 1 && mev.x <= 14) {
                        int hcmd = show_terminal_help();
                        if (hcmd != OYK_TCMD_NONE && execute_term_cmd(hcmd)) break;
                    } else if (mev.x >= 15 && mev.x <= 26) {
                        execute_term_cmd(OYK_TCMD_CONNECT);
                    }
                }
            }
            continue;
        }
        if (ctrl_a_pending) {
            ctrl_a_pending = false;
            int cmd = oyk_term_decode_ctrl_a_cmd(ch);
            if (cmd == OYK_TCMD_CANCEL) continue;
            if (cmd == OYK_TCMD_HELP) cmd = show_terminal_help();
            if (cmd != OYK_TCMD_NONE && execute_term_cmd(cmd)) break;
            continue;
        }
        if (ch == 0x01) {
            ctrl_a_pending = true;
            continue;
        }
        if (ch == 0x0C) {
            clearok(stdscr, TRUE);
            continue;
        }
        if (ch == 27 || ch == KEY_F(9) || ch == '\t') break;
        if (ch == KEY_PPAGE) {
            std::lock_guard<std::mutex> lk(ts->mtx);
            ts->scroll_offset += std::max(1, body_h / 2);
            continue;
        } else if (ch == KEY_NPAGE) {
            std::lock_guard<std::mutex> lk(ts->mtx);
            ts->scroll_offset = std::max(0, ts->scroll_offset - std::max(1, body_h / 2));
            continue;
        } else if (ch == KEY_HOME) {
            std::lock_guard<std::mutex> lk(ts->mtx);
            ts->scroll_offset = 100000;
            continue;
        } else if (ch == KEY_END) {
            std::lock_guard<std::mutex> lk(ts->mtx);
            ts->scroll_offset = 0;
            continue;
        }

        if (ch == KEY_F(2)) {
            execute_term_cmd(OYK_TCMD_CONNECT);
        } else if (ch == KEY_F(3)) {
            execute_term_cmd(OYK_TCMD_YAPP_SEND);
        } else if (ch == KEY_F(7)) {
            if (const char* yd = std::getenv("OYK_UI_YAPP_DEMO"); yd && yd[0] == '1') {
                curs_set(0);
                modal_yapp_download_progress(OYK_FIXTURE_YAPP_DN_FILE,
                                             OYK_FIXTURE_YAPP_DN_BYTES,
                                             OYK_FIXTURE_YAPP_DN_TOTAL);
                curs_set(1);
            }
        } else if (ch == KEY_F(4)) {
            execute_term_cmd(OYK_TCMD_DISCONNECT);
        } else if (ch == KEY_F(6)) {
            execute_term_cmd(OYK_TCMD_YAPP_ABORT);
        } else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) {
            std::string line = input;
            input.clear();

            uint64_t sid = 0;
            bool is_conn = false;
            std::string wire = line;
            {
                std::lock_guard<std::mutex> lk(ts->mtx);
                sid = ts->sid;
                is_conn = ts->connected;
                ts->append_line("> " + line);
                std::size_t eol_len = 0;
                const char* eol_s = oyk_term_eol_tx_bytes(&ts->eol, &eol_len);
                wire.append(eol_s, eol_len);
            }
            if (is_conn && sid != 0) {
                std::vector<uint8_t> bytes(wire.begin(), wire.end());
                engine_.send_local_terminal_bytes(sid, bytes);
            } else {
                std::lock_guard<std::mutex> lk(ts->mtx);
                ts->append_line("*** Not connected. Press Ctrl-A Z for help or Ctrl-A B / F2.");
            }
        } else if (ch == KEY_BACKSPACE || ch == 127 || ch == '\b') {
            if (!input.empty()) input.pop_back();
        } else if (ch >= 32 && ch < 127 && input.size() < 220) {
            input.push_back(static_cast<char>(ch));
        }
    }

    curs_set(0);
    set_status(has_active_terminal()
                   ? "Returned to Operator Console (Local Terminal active)."
                   : "Returned to Operator Console.");
}

void NcursesUI::modal_bans() {
    int rows = 0, cols = 0;
    getmaxyx(stdscr, rows, cols);
    const int w = std::min(74, cols - 4);
    const int h = std::min(18, rows - 4);
    const int y = std::max(1, (rows - h) / 2);
    const int x = std::max(1, (cols - w) / 2);
    if (w < 44 || h < 10) return;

    WINDOW* win = newwin(h, w, y, x);
    if (!win) return;
    NcursesShadow shadow(y, x, h, w, has_colors_);
    keypad(win, TRUE);
    wtimeout(win, 200);
    if (has_colors_) wbkgd(win, COLOR_PAIR(CP_BASE));

    int unban_sel = 0;
    int btn_sel = 1; // Default to Kick...
    std::string feedback;

    while (true) {
        if (external_stop_flag_ && external_stop_flag_->load()) break;

        auto snap = engine_.snapshot();
        const int bcnt = static_cast<int>(snap.ban_entries.size());
        if (bcnt == 0) unban_sel = 0;
        else if (unban_sel >= bcnt) unban_sel = bcnt - 1;

        werase(win);
        draw_modal_frame(win, h, w, "Existing Bans", has_colors_, CP_BORDER);
        const int inner_w = w - 4;
        if (has_colors_) wattron(win, COLOR_PAIR(CP_HEADER) | A_BOLD);
        else wattron(win, A_REVERSE | A_BOLD);
        std::ostringstream hdr;
        hdr << std::left << std::setw(11) << "Callsign"
            << std::setw(7) << "Type"
            << std::setw(17) << "Lift At"
            << "Reason";
        std::string hdr_s = hdr.str();
        if (static_cast<int>(hdr_s.size()) < inner_w) {
            hdr_s.append(static_cast<std::size_t>(inner_w) - hdr_s.size(), ' ');
        }
        mvwaddnstr(win, 2, 2, clip(hdr_s, inner_w).c_str(), inner_w);
        if (has_colors_) wattroff(win, COLOR_PAIR(CP_HEADER) | A_BOLD);
        else wattroff(win, A_REVERSE | A_BOLD);

        const int list_h = std::max(1, h - 8);
        if (bcnt == 0) {
            mvwaddnstr(win, 3, 3, "(none)", inner_w - 1);
        } else {
            const int offset = (unban_sel >= list_h) ? (unban_sel - list_h + 1) : 0;
            for (int i = 0; i < list_h && (offset + i) < bcnt; ++i) {
                const auto& e = snap.ban_entries[static_cast<std::size_t>(offset + i)];
                std::ostringstream row;
                row << std::left << std::setw(11) << clip(e.key, 10)
                    << std::setw(7) << (e.hard_ban() ? "HARD" : "SOFT")
                    << std::setw(17) << clip(e.format_lift_at(), 16)
                    << e.reason;
                std::string rs = row.str();
                if (static_cast<int>(rs.size()) < inner_w) {
                    rs.append(static_cast<std::size_t>(inner_w) - rs.size(), ' ');
                }
                const bool is_sel = (offset + i == unban_sel);
                if (is_sel) wattron(win, (has_colors_ ? COLOR_PAIR(CP_MENU_SEL) : A_REVERSE) | A_BOLD);
                mvwaddnstr(win, 3 + i, 2, clip(rs, inner_w).c_str(), inner_w);
                if (is_sel) wattroff(win, (has_colors_ ? COLOR_PAIR(CP_MENU_SEL) : A_REVERSE) | A_BOLD);
            }
        }

        if (!feedback.empty()) {
            mvwaddnstr(win, h - 4, 2, clip(feedback, inner_w).c_str(), inner_w);
        }
        if (has_colors_) wattron(win, COLOR_PAIR(CP_BORDER));
        mvwhline(win, h - 3, 1, ACS_HLINE, w - 2);
        if (has_colors_) wattroff(win, COLOR_PAIR(CP_BORDER));

        NcursesTuiCtx bctx{win, has_colors_};
        OykTuiBackend bb = make_ncurses_tui_backend(&bctx);
        const OykTuiButton btns[4] = {
            { "Unban", bcnt > 0 ? 1 : 0 },
            { "Kick...", 1 },
            { "Ban...", 1 },
            { "Close", 1 }
        };
        oyk_tui_draw_button_row(&bb, h - 2, 2, inner_w, btns, 4, btn_sel, "Esc:Close");
        shadow.noutrefresh();
        wnoutrefresh(win);
        doupdate();

        int ch = wgetch(win);
        if (ch == ERR) continue;
        if (ch == KEY_MOUSE) {
            MEVENT mev{};
            if (getmouse(&mev) == OK) {
                int wy = 0, wx = 0;
                getbegyx(win, wy, wx);
                int ly = mev.y - wy;
                int lx = mev.x - wx;
                if (mev.bstate & (BUTTON3_CLICKED | BUTTON3_PRESSED)) break;
                if ((mev.bstate & (BUTTON1_CLICKED | BUTTON1_PRESSED)) && hit_modal_close_btn(win, mev)) break;
                if (mev.bstate & (BUTTON1_CLICKED | BUTTON1_PRESSED)) {
                    int bhit = oyk_tui_hit_button_row_ex(h - 2, 2, inner_w, btns, 4, ly, lx, has_colors_ ? 0 : 1);
                    if (bhit >= 0) {
                        btn_sel = bhit;
                        ch = '\r';
                    } else if (ly >= 3 && ly < 3 + list_h && bcnt > 0) {
                        const int offset = (unban_sel >= list_h) ? (unban_sel - list_h + 1) : 0;
                        const int idx = offset + (ly - 3);
                        if (idx < bcnt) unban_sel = idx;
                        continue;
                    } else {
                        continue;
                    }
                } else {
                    continue;
                }
            } else {
                continue;
            }
        }
        if (ch == 27) break;
        if (ch == KEY_UP && unban_sel > 0) { --unban_sel; continue; }
        if (ch == KEY_DOWN && unban_sel + 1 < bcnt) { ++unban_sel; continue; }
        if (ch == KEY_LEFT) { btn_sel = (btn_sel + 3) % 4; continue; }
        if (ch == KEY_RIGHT || ch == '\t') { btn_sel = (btn_sel + 1) % 4; continue; }
        if (ch == 'k' || ch == 'K') {
            modal_kick_ban_picker(false);
            touchwin(win);
            continue;
        }
        if (ch == 'b' || ch == 'B') {
            modal_kick_ban_picker(true);
            touchwin(win);
            continue;
        }
        if (ch == 'u' || ch == 'U') btn_sel = 0;
        if (ch == '\n' || ch == '\r' || ch == KEY_ENTER || ch == 'u' || ch == 'U') {
            if (btn_sel == 0 && bcnt > 0) {
                std::string msg;
                engine_.unban_callsign(snap.ban_entries[static_cast<std::size_t>(unban_sel)].key, &msg);
                feedback = msg;
                set_status(msg);
            } else if (btn_sel == 1) {
                modal_kick_ban_picker(false);
                touchwin(win);
            } else if (btn_sel == 2) {
                modal_kick_ban_picker(true);
                touchwin(win);
            } else if (btn_sel == 3) {
                break;
            }
        }
    }

    delwin(win);
}

void NcursesUI::modal_kick_ban_picker(bool is_ban) {
    int rows = 0, cols = 0;
    getmaxyx(stdscr, rows, cols);
    const int w = std::min(72, cols - 4);
    const int h = std::min(is_ban ? 20 : 17, rows - 4);
    const int y = std::max(1, (rows - h) / 2);
    const int x = std::max(1, (cols - w) / 2);
    if (w < 44 || h < 14) return;

    WINDOW* win = newwin(h, w, y, x);
    if (!win) return;
    NcursesShadow shadow(y, x, h, w, has_colors_);
    keypad(win, TRUE);
    wtimeout(win, 200);
    if (has_colors_) wbkgd(win, COLOR_PAIR(CP_BASE));

    OykKickBanPicker kb{};
    oyk_kb_init(&kb, is_ban ? OYK_KB_MODE_BAN : OYK_KB_MODE_KICK, 4);
    std::string feedback;

    auto sync_inbound_users = [&]() {
        auto snap = engine_.snapshot();
        const std::string saved_inp = kb.input;
        const int saved_sel = kb.selected_idx;
        const int saved_scr = kb.scroll_offset;
        const int saved_cur = kb.cursor;
        const int saved_ss = kb.sel_start;
        const int saved_se = kb.sel_end;
        const int saved_sup = kb.autocomplete_suppressed;
        oyk_kb_clear_users(&kb);
        for (const auto& s : snap.active_sessions) {
            const bool is_local = (s.interface_id == "local" || s.mode == node::SessionMode::LocalTerminal);
            const bool is_out = (s.direction == node::SessionDirection::Outbound);
            const std::string since_s = format_hms(s.connected_at);
            oyk_kb_add_user(&kb, s.remote_call.c_str(), since_s.c_str(), is_local ? 1 : 0, is_out ? 1 : 0);
        }
        std::snprintf(kb.input, sizeof(kb.input), "%s", saved_inp.c_str());
        kb.cursor = saved_cur;
        kb.sel_start = saved_ss;
        kb.sel_end = saved_se;
        kb.autocomplete_suppressed = saved_sup;
        kb.selected_idx = (saved_sel < kb.user_count) ? saved_sel : (kb.user_count > 0 ? kb.user_count - 1 : -1);
        kb.scroll_offset = std::max(0, std::min(saved_scr, std::max(0, kb.user_count - kb.visible_rows)));
    };

    while (true) {
        if (external_stop_flag_ && external_stop_flag_->load()) break;
        sync_inbound_users();

        curs_set((kb.focus_zone == OYK_KB_FOCUS_CALLSIGN ||
                  kb.focus_zone == OYK_KB_FOCUS_REASON ||
                  (is_ban && kb.focus_zone == OYK_KB_FOCUS_BAN_DUR)) ? 1 : 0);
        werase(win);
        draw_modal_frame(win, h, w, is_ban ? "Ban Callsign" : "Kick Connected User", has_colors_, CP_BORDER);
        const int inner_w = w - 4;

        if (has_colors_) wattron(win, COLOR_PAIR(CP_HEADER) | A_BOLD);
        else wattron(win, A_REVERSE | A_BOLD);
        std::ostringstream uhdr;
        uhdr << std::left << std::setw(14) << "Callsign" << "Since";
        std::string uh_s = uhdr.str();
        if (static_cast<int>(uh_s.size()) < inner_w) {
            uh_s.append(static_cast<std::size_t>(inner_w) - uh_s.size(), ' ');
        }
        mvwaddnstr(win, 2, 2, clip(uh_s, inner_w).c_str(), inner_w);
        if (has_colors_) wattroff(win, COLOR_PAIR(CP_HEADER) | A_BOLD);
        else wattroff(win, A_REVERSE | A_BOLD);

        if (kb.user_count == 0) {
            mvwaddnstr(win, 3, 2, "(no active inbound non-local users)", inner_w);
        } else {
            for (int r = 0; r < kb.visible_rows && (kb.scroll_offset + r) < kb.user_count; ++r) {
                const int ui = kb.scroll_offset + r;
                std::ostringstream urow;
                urow << std::left << std::setw(14) << kb.users[ui].callsign << kb.users[ui].since_hms;
                std::string rs = urow.str();
                if (static_cast<int>(rs.size()) < inner_w) {
                    rs.append(static_cast<std::size_t>(inner_w) - rs.size(), ' ');
                }
                const bool uhl = (ui == kb.selected_idx);
                if (uhl) wattron(win, (has_colors_ ? COLOR_PAIR(CP_MENU_SEL) : A_REVERSE) | A_BOLD);
                mvwaddnstr(win, 3 + r, 2, clip(rs, inner_w).c_str(), inner_w);
                if (uhl) wattroff(win, (has_colors_ ? COLOR_PAIR(CP_MENU_SEL) : A_REVERSE) | A_BOLD);
            }
        }

        const int input_row = 8;
        mvwaddnstr(win, input_row, 2, "Callsign: ", w - 4);
        if (kb.focus_zone == OYK_KB_FOCUS_CALLSIGN) wattron(win, A_UNDERLINE | A_BOLD);
        mvwaddnstr(win, input_row, 12, std::string(15, ' ').c_str(), std::min(15, w - 14));
        for (int ci = 0; kb.input[ci] && ci < 15 && 12 + ci < w - 2; ++ci) {
            const bool is_sug = (kb.sel_end > kb.sel_start && ci >= kb.sel_start && ci < kb.sel_end);
            if (is_sug) wattron(win, A_REVERSE);
            mvwaddch(win, input_row, 12 + ci, static_cast<unsigned char>(kb.input[ci]));
            if (is_sug) wattroff(win, A_REVERSE);
        }
        if (kb.focus_zone == OYK_KB_FOCUS_CALLSIGN) wattroff(win, A_UNDERLINE | A_BOLD);

        mvwaddnstr(win, input_row + 1, 2, "Reason  : ", w - 4);
        if (kb.focus_zone == OYK_KB_FOCUS_REASON) wattron(win, A_UNDERLINE | A_BOLD);
        mvwaddnstr(win, input_row + 1, 12, clip(kb.reason, w - 14).c_str(), w - 14);
        if (kb.focus_zone == OYK_KB_FOCUS_REASON) wattroff(win, A_UNDERLINE | A_BOLD);

        if (is_ban) {
            std::string opt = std::string("Type    : ") + (kb.ban_hard ? "( ) Soft   (*) Hard" : "(*) Soft   ( ) Hard");
            if (kb.focus_zone == OYK_KB_FOCUS_BAN_TYPE) wattron(win, A_REVERSE | A_BOLD);
            mvwaddnstr(win, input_row + 3, 2, clip(opt, inner_w).c_str(), inner_w);
            if (kb.focus_zone == OYK_KB_FOCUS_BAN_TYPE) wattroff(win, A_REVERSE | A_BOLD);

            mvwaddnstr(win, input_row + 4, 2, "Duration: ", w - 4);
            if (kb.focus_zone == OYK_KB_FOCUS_BAN_DUR) wattron(win, A_UNDERLINE | A_BOLD);
            mvwaddnstr(win, input_row + 4, 12, clip(kb.duration, 24).c_str(), std::min(24, w - 14));
            if (kb.focus_zone == OYK_KB_FOCUS_BAN_DUR) wattroff(win, A_UNDERLINE | A_BOLD);
        }

        if (!feedback.empty()) {
            mvwaddnstr(win, h - 4, 2, clip(feedback, inner_w).c_str(), inner_w);
        }
        if (has_colors_) wattron(win, COLOR_PAIR(CP_BORDER));
        mvwhline(win, h - 3, 1, ACS_HLINE, w - 2);
        if (has_colors_) wattroff(win, COLOR_PAIR(CP_BORDER));

        NcursesTuiCtx bctx{win, has_colors_};
        OykTuiBackend bb = make_ncurses_tui_backend(&bctx);
        const OykTuiButton btns[2] = { { is_ban ? "Ban" : "Kick", 1 }, { "Cancel", 1 } };
        const int fbtn = (kb.focus_zone == OYK_KB_FOCUS_BTN_OK) ? 0
                       : ((kb.focus_zone == OYK_KB_FOCUS_BTN_CXL) ? 1 : -1);
        oyk_tui_draw_button_row(&bb, h - 2, 2, inner_w, btns, 2, fbtn, "Esc:Cancel");

        if (kb.focus_zone == OYK_KB_FOCUS_CALLSIGN) {
            wmove(win, input_row, 12 + std::min(14, kb.cursor));
        } else if (kb.focus_zone == OYK_KB_FOCUS_REASON) {
            wmove(win, input_row + 1, 12 + std::min(inner_w - 11, static_cast<int>(std::strlen(kb.reason))));
        } else if (is_ban && kb.focus_zone == OYK_KB_FOCUS_BAN_DUR) {
            wmove(win, input_row + 4, 12 + std::min(23, static_cast<int>(std::strlen(kb.duration))));
        }

        shadow.noutrefresh();
        wnoutrefresh(win);
        doupdate();

        int ch = wgetch(win);
        if (ch == ERR) continue;
        if (ch == KEY_MOUSE) {
            MEVENT mev{};
            if (getmouse(&mev) == OK) {
                int wy = 0, wx = 0;
                getbegyx(win, wy, wx);
                int ly = mev.y - wy;
                int lx = mev.x - wx;
                if (mev.bstate & (BUTTON3_CLICKED | BUTTON3_PRESSED)) break;
                if ((mev.bstate & (BUTTON1_CLICKED | BUTTON1_PRESSED)) && hit_modal_close_btn(win, mev)) break;
                if (mev.bstate & (BUTTON1_CLICKED | BUTTON1_PRESSED | BUTTON1_DOUBLE_CLICKED)) {
                    int bhit = oyk_tui_hit_button_row_ex(h - 2, 2, inner_w, btns, 2, ly, lx, has_colors_ ? 0 : 1);
                    if (bhit == 1) break;
                    if (bhit == 0) { ch = '\r'; }
                    else if (ly >= 3 && ly < 3 + kb.visible_rows) {
                        const int idx = kb.scroll_offset + (ly - 3);
                        if (idx >= 0 && idx < kb.user_count) oyk_kb_select_index(&kb, idx);
                        continue;
                    } else if (ly == input_row) {
                        oyk_kb_set_focus(&kb, OYK_KB_FOCUS_CALLSIGN);
                        continue;
                    } else if (ly == input_row + 1) {
                        oyk_kb_set_focus(&kb, OYK_KB_FOCUS_REASON);
                        continue;
                    } else if (is_ban && ly == input_row + 3) {
                        oyk_kb_set_focus(&kb, OYK_KB_FOCUS_BAN_TYPE);
                        kb.ban_hard = !kb.ban_hard;
                        continue;
                    } else if (is_ban && ly == input_row + 4) {
                        oyk_kb_set_focus(&kb, OYK_KB_FOCUS_BAN_DUR);
                        continue;
                    } else {
                        continue;
                    }
                } else {
                    continue;
                }
            } else {
                continue;
            }
        }
        if (ch == 27) break;
        if (ch == '\t') {
            int fz = kb.focus_zone;
            if (!is_ban) {
                if (fz == OYK_KB_FOCUS_CALLSIGN) fz = OYK_KB_FOCUS_LIST;
                else if (fz == OYK_KB_FOCUS_LIST) fz = OYK_KB_FOCUS_REASON;
                else if (fz == OYK_KB_FOCUS_REASON) fz = OYK_KB_FOCUS_BTN_OK;
                else if (fz == OYK_KB_FOCUS_BTN_OK) fz = OYK_KB_FOCUS_BTN_CXL;
                else fz = OYK_KB_FOCUS_CALLSIGN;
            } else {
                fz = (fz + 1) % 7;
            }
            oyk_kb_set_focus(&kb, fz);
            continue;
        }
        if (oyk_kb_input_or_list_focused(&kb)) {
            if (ch == KEY_UP) { oyk_kb_on_arrow(&kb, -1); continue; }
            if (ch == KEY_DOWN) { oyk_kb_on_arrow(&kb, 1); continue; }
        }
        if (kb.focus_zone == OYK_KB_FOCUS_CALLSIGN) {
            if (ch == KEY_DC) { oyk_kb_on_delete(&kb, 0); continue; }
            if (ch == KEY_BACKSPACE || ch == 127 || ch == '\b') { oyk_kb_on_delete(&kb, 1); continue; }
            if (ch >= 32 && ch < 127) { oyk_kb_on_char(&kb, static_cast<char>(ch)); continue; }
        }
        if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) {
            if (kb.focus_zone == OYK_KB_FOCUS_BTN_CXL) break;
            if (!kb.input[0]) {
                feedback = "Enter or select a callsign first.";
                continue;
            }
            std::string msg;
            bool ok = false;
            if (is_ban) {
                const uint32_t flags = (kb.ban_hard ? node::BAN_FLAG_HARD_BAN : 0U) |
                                       node::BAN_FLAG_APPEAL_ALLOWED;
                ok = engine_.ban_callsign_with_lift_spec(kb.input, kb.duration, &msg, true, flags, kb.reason);
            } else {
                ok = engine_.kick_callsign(kb.input, kb.reason, &msg);
            }
            if (ok) {
                set_status(msg);
                break;
            }
            feedback = "Error: " + msg;
            continue;
        }
        if (is_ban && kb.focus_zone == OYK_KB_FOCUS_BAN_TYPE && (ch == ' ' || ch == 'h' || ch == 'H')) {
            kb.ban_hard = !kb.ban_hard;
            continue;
        }
        if (kb.focus_zone == OYK_KB_FOCUS_REASON ||
            (is_ban && kb.focus_zone == OYK_KB_FOCUS_BAN_DUR)) {
            char* tgt = (kb.focus_zone == OYK_KB_FOCUS_REASON) ? kb.reason : kb.duration;
            const std::size_t cap = (kb.focus_zone == OYK_KB_FOCUS_REASON) ? sizeof(kb.reason) : sizeof(kb.duration);
            if (ch == KEY_BACKSPACE || ch == 127 || ch == '\b') {
                const std::size_t n = std::strlen(tgt);
                if (n > 0) tgt[n - 1] = '\0';
            } else if (ch >= 32 && ch < 127) {
                const std::size_t n = std::strlen(tgt);
                if (n + 1 < cap) { tgt[n] = static_cast<char>(ch); tgt[n + 1] = '\0'; }
            }
        }
    }

    curs_set(0);
    delwin(win);
}

void NcursesUI::modal_yapp_download_progress(const std::string& filename,
                                             uint64_t bytes_rx,
                                             uint64_t total_bytes) {
    int rows = 0, cols = 0;
    getmaxyx(stdscr, rows, cols);
    OykTuiRect mr{};
    oyk_tui_center_modal(rows, cols, 11, 64, &mr);
    WINDOW* win = newwin(mr.h, mr.w, mr.top, mr.left);
    if (!win) return;
    NcursesShadow shadow(mr.top, mr.left, mr.h, mr.w, has_colors_);
    keypad(win, TRUE);
    wtimeout(win, 200);
    if (has_colors_) wbkgd(win, COLOR_PAIR(CP_BASE));

    const int pct = (total_bytes > 0)
        ? static_cast<int>(std::min<uint64_t>(100, (bytes_rx * 100ULL) / total_bytes))
        : 0;
    const int filled = (pct * 32) / 100;
    std::string pbar = "[";
    pbar.append(static_cast<std::size_t>(filled), '#');
    pbar.append(static_cast<std::size_t>(32 - filled), '.');
    pbar += "] " + std::to_string(pct) + "%";

    while (true) {
        if (external_stop_flag_ && external_stop_flag_->load()) break;
        werase(win);
        draw_modal_frame(win, mr.h, mr.w, "YAPP Download Transfer", has_colors_, CP_BORDER);
        mvwaddnstr(win, 2, 2, clip("Receiving: " + filename + " -> incoming/" + filename, mr.w - 4).c_str(), mr.w - 4);
        if (has_colors_) wattron(win, COLOR_PAIR(CP_OK) | A_BOLD);
        mvwaddnstr(win, 4, 2, pbar.c_str(), mr.w - 4);
        if (has_colors_) wattroff(win, COLOR_PAIR(CP_OK) | A_BOLD);
        mvwprintw(win, 5, 2, "%llu / %llu bytes",
                  static_cast<unsigned long long>(bytes_rx),
                  static_cast<unsigned long long>(total_bytes));
        if (has_colors_) wattron(win, COLOR_PAIR(CP_BORDER));
        mvwhline(win, mr.h - 3, 1, ACS_HLINE, mr.w - 2);
        if (has_colors_) wattroff(win, COLOR_PAIR(CP_BORDER));
        NcursesTuiCtx cctx{win, has_colors_};
        OykTuiBackend cb = make_ncurses_tui_backend(&cctx);
        const OykTuiButton b[1] = { { "Cancel", 1 } };
        oyk_tui_draw_button_row(&cb, mr.h - 2, 2, mr.w - 4, b, 1, 0, "Esc:Close");
        shadow.noutrefresh();
        wrefresh(win);

        int ch = wgetch(win);
        if (ch == ERR) continue;
        if (ch == KEY_MOUSE) {
            MEVENT mev{};
            if (getmouse(&mev) == OK) {
                if (mev.bstate & (BUTTON3_CLICKED | BUTTON3_PRESSED)) break;
                if ((mev.bstate & (BUTTON1_CLICKED | BUTTON1_PRESSED)) && hit_modal_close_btn(win, mev)) break;
            }
            continue;
        }
        if (ch == 27 || ch == '\n' || ch == '\r' || ch == KEY_ENTER) break;
    }
    delwin(win);
}

void NcursesUI::modal_approve_incoming_files() {
    int rows = 0, cols = 0;
    getmaxyx(stdscr, rows, cols);
    OykTuiDualPaneLayout dlay{};
    oyk_tui_compute_dual_pane_layout(rows, cols, &dlay);
    const int y = dlay.modal.top;
    const int x = dlay.modal.left;
    const int h = dlay.modal.h;
    const int w = dlay.modal.w;
    if (rows < 12 || cols < 52 || h < 12 || w < 52) return;

    WINDOW* win = newwin(h, w, y, x);
    if (!win) return;
    NcursesShadow shadow(y, x, h, w, has_colors_);
    keypad(win, TRUE);
    wtimeout(win, 200);

    std::string inc_rel;
    std::string files_rel;
    std::vector<node::BbsDirEntry> inc_entries;
    std::vector<node::BbsDirEntry> files_entries;
    int active_pane = 0; // 0 = Incoming (left), 1 = Files (right)
    int sel[2] = { 0, 0 };
    int top[2] = { 0, 0 };
    std::string feedback = "Tab:Pane  Enter:Dir  U:Upload  A:Approve  M:Ren  N:Mkdir  D:Del  V:View";

    auto reload_panes = [&]() {
        std::string err, norm_inc, norm_files;
        engine_.list_bbs_dir(true, inc_rel, inc_entries, norm_inc, err);
        inc_rel = norm_inc;
        engine_.list_bbs_dir(false, files_rel, files_entries, norm_files, err);
        files_rel = norm_files;
    };
    reload_panes();

    auto prompt_text = [&](const std::string& label, std::string& out) -> bool {
        out.clear();
        curs_set(1);
        while (true) {
            mvwaddnstr(win, h - 4, 2, std::string(w - 4, ' ').c_str(), w - 4);
            std::string shown = label + out;
            if (static_cast<int>(shown.size()) > w - 5) {
                shown = shown.substr(shown.size() - static_cast<std::size_t>(w - 5));
            }
            if (has_colors_) wattron(win, COLOR_PAIR(CP_HEADER) | A_BOLD);
            mvwaddnstr(win, h - 4, 2, shown.c_str(), w - 4);
            if (has_colors_) wattroff(win, COLOR_PAIR(CP_HEADER) | A_BOLD);
            wmove(win, h - 4, std::min(w - 3, 2 + static_cast<int>(shown.size())));
            wrefresh(win);
            int c = wgetch(win);
            if (c == ERR) continue;
            if (c == 27) {
                curs_set(0);
                return false;
            }
            if (c == '\n' || c == '\r' || c == KEY_ENTER) {
                curs_set(0);
                return true;
            }
            if ((c == KEY_BACKSPACE || c == 127 || c == '\b') && !out.empty()) {
                out.pop_back();
            } else if (c >= 0x20 && c < 0x7F && out.size() < 47) {
                out.push_back(static_cast<char>(c));
            }
        }
    };

    auto prompt_yes_no = [&](const std::string& question) -> bool {
        while (true) {
            mvwaddnstr(win, h - 4, 2, std::string(w - 4, ' ').c_str(), w - 4);
            if (has_colors_) wattron(win, COLOR_PAIR(CP_DANGER) | A_BOLD);
            mvwaddnstr(win, h - 4, 2, clip(question + " [Y/N]: ", w - 4).c_str(), w - 4);
            if (has_colors_) wattroff(win, COLOR_PAIR(CP_DANGER) | A_BOLD);
            wrefresh(win);
            int c = wgetch(win);
            if (c == ERR) continue;
            if (c == 'y' || c == 'Y') return true;
            if (c == 'n' || c == 'N' || c == 27) return false;
        }
    };

    auto show_preview_popup = [&](const std::string& title, const std::string& body, bool trunc) {
        const int ph = std::min(16, std::max(8, rows - 4));
        const int pw = std::min(68, std::max(40, cols - 6));
        const int py = std::max(1, (rows - ph) / 2);
        const int px = std::max(1, (cols - pw) / 2);
        WINDOW* pw_win = newwin(ph, pw, py, px);
        if (!pw_win) return;
        NcursesShadow pshadow(py, px, ph, pw, has_colors_);
        keypad(pw_win, TRUE);
        wtimeout(pw_win, 200);
        std::vector<std::string> plines;
        std::istringstream iss(body);
        std::string ln;
        while (std::getline(iss, ln)) {
            if (!ln.empty() && ln.back() == '\r') ln.pop_back();
            plines.push_back(ln);
        }
        if (plines.empty()) plines.push_back("(empty file)");
        if (trunc) plines.push_back("--- (preview truncated at 4 KB) ---");
        int poff = 0;
        const int vis = std::max(1, ph - 4);
        while (true) {
            if (external_stop_flag_ && external_stop_flag_->load()) break;
            werase(pw_win);
            draw_modal_frame(pw_win, ph, pw, "View: " + title, has_colors_, CP_BORDER);
            for (int r = 0; r < vis && (poff + r) < static_cast<int>(plines.size()); ++r) {
                mvwaddnstr(pw_win, 1 + r, 2, clip(plines[static_cast<std::size_t>(poff + r)], pw - 4).c_str(), pw - 4);
            }
            mvwhline(pw_win, ph - 3, 1, ACS_HLINE, pw - 2);
            NcursesTuiCtx pctx{pw_win, has_colors_};
            OykTuiBackend pb = make_ncurses_tui_backend(&pctx);
            const OykTuiButton pbtns[1] = { { "Close", 1 } };
            oyk_tui_draw_button_row(&pb, ph - 2, 2, pw - 4, pbtns, 1, 0, "Up/Dn:Scroll  Esc/Enter:Close");
            pshadow.noutrefresh();
            wnoutrefresh(pw_win);
            doupdate();
            int pc = wgetch(pw_win);
            if (pc == ERR) continue;
            if (pc == KEY_MOUSE) {
                MEVENT mev{};
                if (getmouse(&mev) == OK) {
                    if (mev.bstate & (BUTTON3_CLICKED | BUTTON3_PRESSED)) break;
                    if ((mev.bstate & (BUTTON1_CLICKED | BUTTON1_PRESSED)) && hit_modal_close_btn(pw_win, mev)) break;
                }
                continue;
            }
            if (pc == 27 || pc == '\n' || pc == '\r' || pc == KEY_ENTER || pc == 'q' || pc == 'Q') break;
            if (pc == KEY_UP && poff > 0) --poff;
            else if (pc == KEY_DOWN && poff + vis < static_cast<int>(plines.size())) ++poff;
        }
        delwin(pw_win);
    };

    const int left_w = (w - 3) / 2;
    const int div_x = 1 + left_w;
    const int right_x = div_x + 1;
    const int right_w = w - 2 - left_w - 1;
    NcursesTuiCtx fm_ctx{win, has_colors_};
    OykTuiBackend fm_b = make_ncurses_tui_backend(&fm_ctx);
    const OykTuiButton fbtns[4] = {
        { "Upload",  1 },
        { "Approve", 1 },
        { "View",    1 },
        { "Close",   1 }
    };

    auto perform_approve = [&]() {
        if (inc_entries.empty() || sel[0] < 0 || sel[0] >= static_cast<int>(inc_entries.size())) {
            feedback = "Select an incoming file to approve.";
            return;
        }
        const auto& e = inc_entries[static_cast<std::size_t>(sel[0])];
        if (e.is_dir) {
            feedback = "Open the subfolder first or select a file to approve.";
            return;
        }
        std::string inc_rel_file = inc_rel.empty() ? e.name : (inc_rel + "/" + e.name);
        std::string dest_path, err;
        bool exists = false;
        bool ok = engine_.approve_incoming_rel_file(inc_rel_file, files_rel, false,
                                                   dest_path, exists, err);
        if (!ok && exists) {
            if (prompt_yes_no("File exists in Files:/" + files_rel + ". Overwrite " + e.name + "?")) {
                ok = engine_.approve_incoming_rel_file(inc_rel_file, files_rel, true,
                                                       dest_path, exists, err);
            } else {
                feedback = "Overwrite declined.";
                return;
            }
        }
        if (ok) {
            feedback = "Approved -> /" + (files_rel.empty() ? e.name : (files_rel + "/" + e.name));
            set_status("Approved incoming file: " + inc_rel_file);
            reload_panes();
        } else {
            feedback = "Error: " + err;
        }
    };

    auto perform_upload = [&]() {
        curs_set(0);
        std::string chosen_file;
        bool chosen = modal_file_selector(
            active_pane == 0 ? "Upload Local File -> Incoming" : "Upload Local File -> Files",
            chosen_file);
        if (!chosen) {
            feedback = "Upload cancelled.";
            return;
        }
        const std::string& dst_rel = (active_pane == 0) ? inc_rel : files_rel;
        std::string dest_path, err;
        bool exists = false;
        bool ok = engine_.import_local_file_to_bbs(chosen_file, active_pane == 0, dst_rel,
                                                 false, dest_path, exists, err);
        if (!ok && exists) {
            if (prompt_yes_no("File exists in destination. Overwrite?")) {
                ok = engine_.import_local_file_to_bbs(chosen_file, active_pane == 0, dst_rel,
                                                      true, dest_path, exists, err);
            } else {
                feedback = "Upload overwrite declined.";
                return;
            }
        }
        if (ok) {
            feedback = "Uploaded -> " + std::filesystem::path(dest_path).filename().string();
            reload_panes();
        } else {
            feedback = "Error: " + err;
        }
    };

    while (true) {
        if (external_stop_flag_ && external_stop_flag_->load()) break;
        const int list_h = std::max(1, h - 7);
        for (int p = 0; p < 2; ++p) {
            const int cnt = static_cast<int>(p == 0 ? inc_entries.size() : files_entries.size());
            if (sel[p] >= cnt) sel[p] = std::max(0, cnt - 1);
            if (sel[p] < top[p]) top[p] = sel[p];
            if (sel[p] >= top[p] + list_h) top[p] = sel[p] - list_h + 1;
        }

        werase(win);
        draw_modal_frame(win, h, w, "Manage BBS Files Area", has_colors_, CP_BORDER);

        // Row 1: Jailed pane path headers
        const std::string inc_hdr = "Incoming: /" + inc_rel;
        const std::string fil_hdr = "Files: /" + files_rel;
        for (int p = 0; p < 2; ++p) {
            const int px = (p == 0) ? 2 : (right_x + 1);
            const int pw = (p == 0) ? (left_w - 2) : (right_w - 2);
            const bool act = (active_pane == p);
            if (act) wattron(win, (has_colors_ ? COLOR_PAIR(CP_MENU_SEL) : A_REVERSE) | A_BOLD);
            else wattron(win, A_BOLD);
            mvwaddnstr(win, 1, px, clip(p == 0 ? inc_hdr : fil_hdr, pw).c_str(), pw);
            if (act) wattroff(win, (has_colors_ ? COLOR_PAIR(CP_MENU_SEL) : A_REVERSE) | A_BOLD);
            else wattroff(win, A_BOLD);
        }

        // Row 2: Column headers
        auto draw_col_hdr = [&](int px, int pw) {
            std::ostringstream oss;
            const int nw = std::max(10, pw - 9);
            oss << std::left << std::setw(nw) << "Name" << std::right << std::setw(8) << "Size";
            wattron(win, A_BOLD);
            mvwaddnstr(win, 2, px, clip(oss.str(), pw).c_str(), pw);
            wattroff(win, A_BOLD);
        };
        draw_col_hdr(2, left_w - 2);
        draw_col_hdr(right_x + 1, right_w - 2);

        if (has_colors_) wattron(win, COLOR_PAIR(CP_BORDER));
        mvwvline(win, 1, div_x, ACS_VLINE, h - 5);
        mvwhline(win, h - 5, 1, ACS_HLINE, w - 2);
        mvwaddch(win, h - 5, div_x, ACS_BTEE);
        mvwhline(win, h - 3, 1, ACS_HLINE, w - 2);
        if (has_colors_) wattroff(win, COLOR_PAIR(CP_BORDER));

        for (int p = 0; p < 2; ++p) {
            const auto& ents = (p == 0) ? inc_entries : files_entries;
            const int px = (p == 0) ? 2 : (right_x + 1);
            const int pw = (p == 0) ? (left_w - 2) : (right_w - 2);
            const int nw = std::max(10, pw - 9);
            if (ents.empty()) {
                mvwaddnstr(win, 3, px, "(empty folder)", pw);
            } else {
                for (int r = 0; r < list_h; ++r) {
                    const int idx = top[p] + r;
                    if (idx >= static_cast<int>(ents.size())) break;
                    const auto& e = ents[static_cast<std::size_t>(idx)];
                    std::string sz_str = e.is_parent ? "<UP>"
                                       : (e.is_dir ? "<DIR>" : std::to_string(e.size_bytes));
                    std::string disp = e.is_dir ? (e.is_parent ? ".." : (e.name + "/")) : e.name;
                    std::ostringstream row;
                    row << std::left << std::setw(nw) << clip(disp, nw - 1)
                        << std::right << std::setw(8) << sz_str;
                    const bool is_sel = (idx == sel[p]);
                    const bool is_act_sel = is_sel && (active_pane == p);
                    if (is_act_sel) wattron(win, A_REVERSE | A_BOLD);
                    else if (is_sel) wattron(win, A_BOLD);
                    mvwaddnstr(win, 3 + r, px, clip(row.str(), pw).c_str(), pw);
                    if (is_act_sel) wattroff(win, A_REVERSE | A_BOLD);
                    else if (is_sel) wattroff(win, A_BOLD);
                }
            }
        }

        mvwaddnstr(win, h - 4, 2, clip(feedback, w - 4).c_str(), w - 4);
        oyk_tui_draw_button_row(&fm_b, h - 2, 2, w - 4, fbtns, 4, -1, "M:Ren N:Dir D:Del R:Ref");

        shadow.noutrefresh();
        wnoutrefresh(win);
        doupdate();

        int ch = wgetch(win);
        if (ch == ERR) continue;
        if (ch == KEY_MOUSE) {
            MEVENT mev{};
            if (getmouse(&mev) == OK) {
                int wy = 0, wx = 0;
                getbegyx(win, wy, wx);
                int ly = mev.y - wy;
                int lx = mev.x - wx;
                if (mev.bstate & (BUTTON3_CLICKED | BUTTON3_PRESSED)) break;
                if ((mev.bstate & (BUTTON1_CLICKED | BUTTON1_PRESSED)) && hit_modal_close_btn(win, mev)) break;
                if (mev.bstate & (BUTTON1_CLICKED | BUTTON1_PRESSED)) {
                    int bhit = oyk_tui_hit_button_row_ex(h - 2, 2, w - 4, fbtns, 4, ly, lx, has_colors_ ? 0 : 1);
                    if (bhit == 0) { perform_upload(); continue; }
                    if (bhit == 1) { perform_approve(); continue; }
                    if (bhit == 2) { ch = 'v'; }
                    else if (bhit == 3) break;
                    else if (ly >= 1 && ly < h - 5) {
                        int clicked_pane = (lx >= right_x) ? 1 : 0;
                        active_pane = clicked_pane;
                        if (ly >= 3) {
                            const auto& ents = (clicked_pane == 0) ? inc_entries : files_entries;
                            int idx = top[clicked_pane] + (ly - 3);
                            if (idx >= 0 && idx < static_cast<int>(ents.size())) {
                                sel[clicked_pane] = idx;
                            }
                        }
                    }
                }
            }
            if (ch != 'v') continue;
        }
        auto& cur_entries = (active_pane == 0) ? inc_entries : files_entries;
        std::string& cur_rel = (active_pane == 0) ? inc_rel : files_rel;
        const int cur_cnt = static_cast<int>(cur_entries.size());

        if (ch == 27 || ch == 'q' || ch == 'Q') break;
        if (ch == '\t' || ch == KEY_RIGHT || ch == KEY_LEFT || ch == KEY_BTAB) {
            active_pane = 1 - active_pane;
        } else if (ch == KEY_UP && sel[active_pane] > 0) {
            --sel[active_pane];
        } else if (ch == KEY_DOWN && sel[active_pane] + 1 < cur_cnt) {
            ++sel[active_pane];
        } else if (ch == KEY_PPAGE) {
            sel[active_pane] = std::max(0, sel[active_pane] - list_h);
        } else if (ch == KEY_NPAGE && cur_cnt > 0) {
            sel[active_pane] = std::min(cur_cnt - 1, sel[active_pane] + list_h);
        } else if (ch == 'r' || ch == 'R') {
            reload_panes();
            feedback = "Refreshed both directory panes.";
        } else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) {
            if (sel[active_pane] >= 0 && sel[active_pane] < cur_cnt) {
                const auto& e = cur_entries[static_cast<std::size_t>(sel[active_pane])];
                if (e.is_dir) {
                    std::string next_rel, err;
                    if (engine_.enter_bbs_subdir(active_pane == 0, cur_rel, e.name, next_rel, err)) {
                        cur_rel = next_rel;
                        sel[active_pane] = 0;
                        top[active_pane] = 0;
                        reload_panes();
                        feedback = (active_pane == 0 ? "Incoming: /" : "Files: /") + cur_rel;
                    } else {
                        feedback = "Error: " + err;
                    }
                } else if (active_pane == 0) {
                    perform_approve();
                } else {
                    std::string body, err;
                    bool trunc = false;
                    if (engine_.read_bbs_text_preview(false, cur_rel, e.name, body, trunc, err)) {
                        show_preview_popup(e.name, body, trunc);
                    } else {
                        feedback = "Error: " + err;
                    }
                }
            }
        } else if (ch == KEY_BACKSPACE || ch == 127 || ch == '\b') {
            if (!cur_rel.empty()) {
                std::string next_rel, err;
                if (engine_.enter_bbs_subdir(active_pane == 0, cur_rel, "..", next_rel, err)) {
                    cur_rel = next_rel;
                    sel[active_pane] = 0;
                    top[active_pane] = 0;
                    reload_panes();
                    feedback = (active_pane == 0 ? "Incoming: /" : "Files: /") + cur_rel;
                }
            } else {
                feedback = "Already at assigned folder root.";
            }
        } else if (ch == 'u' || ch == 'U') {
            perform_upload();
        } else if (ch == 'a' || ch == 'A') {
            perform_approve();
        } else if (ch == 'n' || ch == 'N') {
            std::string dname;
            if (prompt_text("New folder name: ", dname) && !dname.empty()) {
                std::string err;
                if (engine_.mkdir_bbs_dir(active_pane == 0, cur_rel, dname, err)) {
                    feedback = "Created folder '" + dname + "'.";
                    reload_panes();
                } else {
                    feedback = "Error: " + err;
                }
            }
        } else if (ch == 'm' || ch == 'M') {
            if (sel[active_pane] >= 0 && sel[active_pane] < cur_cnt &&
                !cur_entries[static_cast<std::size_t>(sel[active_pane])].is_parent) {
                const auto e = cur_entries[static_cast<std::size_t>(sel[active_pane])];
                std::string nname;
                if (prompt_text("Rename '" + e.name + "' to: ", nname) && !nname.empty()) {
                    std::string err;
                    if (engine_.rename_bbs_entry(active_pane == 0, cur_rel, e.name, nname, err)) {
                        feedback = "Renamed '" + e.name + "' -> '" + nname + "'.";
                        reload_panes();
                    } else {
                        feedback = "Error: " + err;
                    }
                }
            } else {
                feedback = "Select a file or folder (not '..') to rename.";
            }
        } else if (ch == 'd' || ch == 'D' || ch == KEY_DC) {
            if (sel[active_pane] >= 0 && sel[active_pane] < cur_cnt &&
                !cur_entries[static_cast<std::size_t>(sel[active_pane])].is_parent) {
                const auto e = cur_entries[static_cast<std::size_t>(sel[active_pane])];
                if (prompt_yes_no("Delete '" + e.name + "'?")) {
                    std::string err;
                    if (engine_.delete_bbs_entry(active_pane == 0, cur_rel, e.name, err)) {
                        feedback = "Deleted '" + e.name + "'.";
                        set_status(feedback);
                        reload_panes();
                    } else {
                        feedback = "Error: " + err;
                    }
                }
            } else {
                feedback = "Select a file or empty folder to delete.";
            }
        } else if (ch == 'v' || ch == 'V') {
            if (sel[active_pane] >= 0 && sel[active_pane] < cur_cnt &&
                !cur_entries[static_cast<std::size_t>(sel[active_pane])].is_dir) {
                const auto e = cur_entries[static_cast<std::size_t>(sel[active_pane])];
                std::string body, err;
                bool trunc = false;
                if (engine_.read_bbs_text_preview(active_pane == 0, cur_rel, e.name, body, trunc, err)) {
                    show_preview_popup(e.name, body, trunc);
                } else {
                    feedback = "Error: " + err;
                }
            } else {
                feedback = "Select a regular file to view.";
            }
        }
    }

    delwin(win);
}

void NcursesUI::modal_rig_control() {
    int rows = 0, cols = 0;
    getmaxyx(stdscr, rows, cols);
    int w = std::min(74, cols - 4);
    int h = std::min(19, rows - 3);
    if (w < 54 || h < 14) {
        set_status("Terminal too small for Radio Control (min 56x16).");
        return;
    }
    int y = std::max(1, (rows - h) / 2);
    int x = std::max(1, (cols - w) / 2);

    WINDOW* win = newwin(h, w, y, x);
    if (!win) return;
    NcursesShadow shadow(y, x, h, w, has_colors_);
    keypad(win, TRUE);
    wtimeout(win, 250);

    auto prompt_val = [&](const std::string& label, std::string& val) -> bool {
        curs_set(1);
        while (true) {
            mvwhline(win, h - 2, 1, ' ', w - 2);
            std::string shown = label + val;
            if (static_cast<int>(shown.size()) > w - 4) {
                shown = shown.substr(shown.size() - static_cast<std::size_t>(w - 4));
            }
            mvwaddnstr(win, h - 2, 2, shown.c_str(), w - 4);
            wrefresh(win);
            int c = wgetch(win);
            if (c == ERR) continue;
            if (c == 27) { curs_set(0); return false; }
            if (c == '\n' || c == '\r' || c == KEY_ENTER) { curs_set(0); return true; }
            if (c == KEY_BACKSPACE || c == 127 || c == 8) {
                if (!val.empty()) val.pop_back();
            } else if (c >= 32 && c < 127 && val.size() < 48) {
                val.push_back(static_cast<char>(c));
            }
        }
    };

    auto& rig = engine_.rig_controller();
    std::string feedback;
    {
        auto rc = rig.config();
        if (!rc.enabled || rc.protocol == radio::RigProtocol::None) {
            feedback = "Rig control disabled. Enable it in Node -> Settings -> 5:Rig.";
        } else {
            std::string err;
            if (rig.refresh(err)) feedback = "Queried radio status.";
            else feedback = err;
        }
    }

    while (true) {
        if (external_stop_flag_ && external_stop_flag_->load()) break;
        auto rc = rig.config();
        auto st = rig.status();

        werase(win);
        draw_modal_frame(win, h, w, "Radio / Rig Control", has_colors_, CP_BORDER);

        std::ostringstream hdr;
        hdr << "Protocol: " << radio::rig_protocol_to_string(rc.protocol)
            << "  |  Endpoint: " << rc.host << ":" << rc.port
            << "  [" << (rc.enabled ? (st.reachable ? "ONLINE" : "NO REPLY") : "DISABLED") << "]";
        wattron(win, A_BOLD);
        mvwaddnstr(win, 2, 2, clip(hdr.str(), w - 4).c_str(), w - 4);
        wattroff(win, A_BOLD);
        mvwhline(win, 3, 1, ACS_HLINE, w - 2);

        if (rc.protocol == radio::RigProtocol::RadioFoundry) {
            mvwaddnstr(win, 4, 2, clip("Zone / Pos   : Zone " + std::to_string(st.zone) +
                                       ", Channel Pos " + std::to_string(st.pos) + " (0-based)", w - 4).c_str(), w - 4);
            mvwaddnstr(win, 5, 2, clip("Channel Name : " + (st.channel_name.empty() ? "(unknown)" : st.channel_name), w - 4).c_str(), w - 4);
            mvwaddnstr(win, 6, 2, clip("Frequency    : " + std::to_string(st.freq_hz) + " Hz", w - 4).c_str(), w - 4);
            if (st.is_dmr) {
                mvwaddnstr(win, 7, 2, clip("DMR Params   : CC " + std::to_string(st.color_code) +
                                           "  TS " + std::to_string(st.timeslot) +
                                           "  TG " + std::to_string(st.talkgroup), w - 4).c_str(), w - 4);
            } else {
                mvwaddnstr(win, 7, 2, "DMR Params   : (analog / not reported)", w - 4);
            }
            mvwaddnstr(win, 8, 2, clip("Notifications: " + std::string(st.notifications_active ? "ACTIVE" : "OFF"), w - 4).c_str(), w - 4);
            mvwaddnstr(win, 9, 2, clip("Raw Status   : " + (st.raw_status.empty() ? "(none)" : st.raw_status), w - 4).c_str(), w - 4);
            wattron(win, A_BOLD);
            mvwaddnstr(win, 11, 2, "Commands (RadioFoundry / takRF UDP 4191):", w - 4);
            wattroff(win, A_BOLD);
            mvwaddnstr(win, 12, 2, clip(" [Q/R] Query (select)   [Z] Select Zone & Pos   [N] Stop Notify", w - 4).c_str(), w - 4);
            mvwaddnstr(win, 13, 2, clip(" [+/-] Step Channel     [[/]] Step Zone         [Esc] Close", w - 4).c_str(), w - 4);
        } else {
            mvwaddnstr(win, 4, 2, clip("Frequency    : " + std::to_string(st.freq_hz) + " Hz", w - 4).c_str(), w - 4);
            mvwaddnstr(win, 5, 2, clip("Mode / PB    : " + (st.mode.empty() ? "(unknown)" : st.mode) +
                                       " (" + std::to_string(st.passband_hz) + " Hz)", w - 4).c_str(), w - 4);
            mvwaddnstr(win, 6, 2, clip("PTT / VFO    : " + std::string(st.ptt > 0 ? "TX" : (st.ptt == 0 ? "RX" : "UNKNOWN")) +
                                       "  |  VFO: " + (st.vfo.empty() ? "(unknown)" : st.vfo), w - 4).c_str(), w - 4);
            wattron(win, A_BOLD);
            mvwaddnstr(win, 11, 2, "Commands (Hamlib rigctld TCP 4532):", w - 4);
            wattroff(win, A_BOLD);
            mvwaddnstr(win, 12, 2, clip(" [Q/R] Query Rig        [F] Set Frequency (Hz)  [M] Set Mode", w - 4).c_str(), w - 4);
            mvwaddnstr(win, 13, 2, clip(" [P]   Toggle PTT       [V] Set VFO             [Esc] Close", w - 4).c_str(), w - 4);
        }

        if (has_colors_) wattron(win, COLOR_PAIR(CP_WARN));
        mvwaddnstr(win, h - 3, 2, clip(feedback, w - 4).c_str(), w - 4);
        if (has_colors_) wattroff(win, COLOR_PAIR(CP_WARN));

        if (has_colors_) wattron(win, COLOR_PAIR(CP_MENU));
        mvwhline(win, h - 1, 1, ' ', w - 2);
        mvwaddnstr(win, h - 1, 2, "Q/R:Refresh  Esc:Close", w - 4);
        if (has_colors_) wattroff(win, COLOR_PAIR(CP_MENU));
        shadow.noutrefresh();
        wnoutrefresh(win);
        doupdate();

        int ch = wgetch(win);
        if (ch == ERR) continue;
        if (ch == KEY_MOUSE) {
            MEVENT mev{};
            if (getmouse(&mev) == OK) {
                if (mev.bstate & (BUTTON3_CLICKED | BUTTON3_PRESSED)) break;
                if ((mev.bstate & (BUTTON1_CLICKED | BUTTON1_PRESSED)) && hit_modal_close_btn(win, mev)) break;
            }
            continue;
        }
        if (ch == 27) break;

        std::string err;
        if (ch == 'q' || ch == 'Q' || ch == 'r' || ch == 'R') {
            if (rig.refresh(err)) feedback = "Radio status refreshed.";
            else feedback = err;
        } else if (rc.protocol == radio::RigProtocol::RadioFoundry) {
            if (ch == '+' || ch == '=') {
                if (rig.step_channel(1, err)) feedback = "Stepped channel +1.";
                else feedback = err;
            } else if (ch == '-') {
                if (rig.step_channel(-1, err)) feedback = "Stepped channel -1.";
                else feedback = err;
            } else if (ch == ']') {
                if (rig.step_zone(1, err)) feedback = "Stepped zone +1.";
                else feedback = err;
            } else if (ch == '[') {
                if (rig.step_zone(-1, err)) feedback = "Stepped zone -1.";
                else feedback = err;
            } else if (ch == 'n' || ch == 'N') {
                if (rig.stop_notifications(err)) feedback = "Notifications stopped (select?notify=0).";
                else feedback = err;
            } else if (ch == 'z' || ch == 'Z') {
                std::string zs = std::to_string(std::max(0, st.zone));
                std::string ps = std::to_string(std::max(0, st.pos));
                if (prompt_val("Zone (0-based): ", zs) && prompt_val("Channel Pos (0-based): ", ps)) {
                    try {
                        int z = std::stoi(zs);
                        int p = std::stoi(ps);
                        if (rig.select_zone_channel(z, p, err)) feedback = "Selected zone " + zs + " pos " + ps + ".";
                        else feedback = err;
                    } catch (...) { feedback = "Invalid zone/pos number."; }
                }
            }
        } else if (rc.protocol == radio::RigProtocol::Rigctl) {
            if (ch == 'f' || ch == 'F') {
                std::string fs = std::to_string(st.freq_hz ? st.freq_hz : 145050000ULL);
                if (prompt_val("Frequency (Hz): ", fs)) {
                    try {
                        uint64_t hz = std::stoull(fs);
                        if (rig.set_frequency(hz, err)) feedback = "Frequency set to " + fs + " Hz.";
                        else feedback = err;
                    } catch (...) { feedback = "Invalid frequency."; }
                }
            } else if (ch == 'm' || ch == 'M') {
                std::string ms = st.mode.empty() ? "FM" : st.mode;
                std::string pbs = std::to_string(st.passband_hz);
                if (prompt_val("Mode (FM/USB/LSB/CW/PKTFM): ", ms) && prompt_val("Passband Hz (0=default): ", pbs)) {
                    try {
                        int pb = std::stoi(pbs);
                        if (rig.set_mode(ms, pb, err)) feedback = "Mode set to " + ms + ".";
                        else feedback = err;
                    } catch (...) { feedback = "Invalid passband."; }
                }
            } else if (ch == 'p' || ch == 'P') {
                bool next_tx = !(st.ptt > 0);
                if (rig.set_ptt(next_tx, err)) feedback = next_tx ? "PTT set to TX." : "PTT set to RX.";
                else feedback = err;
            } else if (ch == 'v' || ch == 'V') {
                std::string vs = st.vfo.empty() ? "VFOA" : st.vfo;
                if (prompt_val("VFO (VFOA/VFOB): ", vs)) {
                    if (rig.set_vfo(vs, err)) feedback = "VFO set to " + vs + ".";
                    else feedback = err;
                }
            }
        }
    }

    delwin(win);
}

int NcursesUI::modal_term_help() {
    int rows = 0, cols = 0;
    getmaxyx(stdscr, rows, cols);
    const int h = std::min(19, std::max(8, rows - 2));
    const int w = std::min(68, std::max(40, cols - 4));
    const int cy = std::max(1, (rows - h) / 2);
    const int cx = std::max(1, (cols - w) / 2);
    WINDOW* hw = newwin(h, w, cy, cx);
    if (!hw) return OYK_TCMD_NONE;
    NcursesShadow hshadow(cy, cx, h, w, has_colors_);
    keypad(hw, TRUE);
    wtimeout(hw, 200);
    curs_set(0);

    int picked = OYK_TCMD_NONE;
    while (true) {
        if (external_stop_flag_ && external_stop_flag_->load()) break;
        werase(hw);
        draw_modal_frame(hw, h, w, "Terminal Hotkey Help", has_colors_, CP_BORDER);
        wattron(hw, A_BOLD);
        mvwaddnstr(hw, 1, 2,
                   clip("Command prefix: Ctrl-A (press Ctrl-A, then hotkey)", w - 4).c_str(),
                   w - 4);
        wattroff(hw, A_BOLD);
        if (has_colors_) wattron(hw, COLOR_PAIR(CP_BORDER));
        mvwhline(hw, 2, 1, ACS_HLINE, w - 2);
        if (h > 6) mvwhline(hw, h - 3, 1, ACS_HLINE, w - 2);
        if (has_colors_) wattroff(hw, COLOR_PAIR(CP_BORDER));

        const int count = oyk_term_help_count();
        for (int i = 0; i < count && (3 + i) < (h - 3); ++i) {
            const OykTermHelpEntry* e = oyk_term_help_entry(i);
            if (!e) continue;
            char row_buf[96];
            std::snprintf(row_buf, sizeof(row_buf), "%-9s %-38s %-14s",
                          e->key_label, e->action, e->alt_key);
            mvwaddnstr(hw, 3 + i, 2, clip(row_buf, w - 4).c_str(), w - 4);
        }
        if (h > 5) {
            const char* help_hint = has_colors_
                ? "Press a hotkey to run it, or Esc / Enter / X to close"
                : "Press a hotkey to run it, or Esc / Enter / [X] to close";
            mvwaddnstr(hw, h - 2, 2,
                       clip(help_hint, w - 4).c_str(),
                       w - 4);
        }
        hshadow.noutrefresh();
        wnoutrefresh(hw);
        doupdate();

        int hc = wgetch(hw);
        if (hc == ERR) continue;
        if (hc == KEY_MOUSE) {
            MEVENT mev{};
            if (getmouse(&mev) == OK) {
                if (mev.bstate & (BUTTON3_CLICKED | BUTTON3_PRESSED)) break;
                if ((mev.bstate & (BUTTON1_CLICKED | BUTTON1_PRESSED)) && hit_modal_close_btn(hw, mev)) break;
            }
            continue;
        }
        if (hc == 27 || hc == '\n' || hc == '\r' || hc == KEY_ENTER || hc == ' ') break;
        int cmd = oyk_term_decode_ctrl_a_cmd(hc);
        if (cmd != OYK_TCMD_NONE && cmd != OYK_TCMD_HELP && cmd != OYK_TCMD_CANCEL) {
            picked = cmd;
            break;
        }
    }
    hshadow.destroy();
    delwin(hw);
    curs_set(1);
    return picked;
}

void NcursesUI::modal_about() {
    int rows = 0, cols = 0;
    getmaxyx(stdscr, rows, cols);
    OykTuiRect mr{};
    oyk_tui_center_modal(rows, cols, 19, 74, &mr);
    if (mr.w < 44 || mr.h < 12) {
        set_status("OYK NODE - GPL-3.0-or-later");
        return;
    }
    const int h = mr.h, w = mr.w, y = mr.top, x = mr.left;

    WINDOW* win = newwin(h, w, y, x);
    if (!win) return;
    NcursesShadow shadow(y, x, h, w, has_colors_);
    keypad(win, TRUE);
    wtimeout(win, 250);

    int scroll = 0;
    while (true) {
        if (external_stop_flag_ && external_stop_flag_->load()) break;
        werase(win);
        draw_modal_frame(win, h, w, OYK_ABOUT_TITLE, has_colors_, CP_BORDER);
        NcursesTuiCtx actx{win, has_colors_};
        OykTuiBackend ab = make_ncurses_tui_backend(&actx);
        const OykTuiRect local_r{0, 0, h, w};
        int overflow = 0;
        oyk_tui_draw_about_body_notices(&ab, &local_r,
                                        OYK_ABOUT_STD_CPP20,
                                        OYK_ABOUT_RADIO_STD,
                                        OYK_ABOUT_GW_ALL,
                                        OYK_NOTICE_NONE,
                                        scroll, &overflow);
        if (has_colors_) wattron(win, COLOR_PAIR(CP_BORDER));
        mvwaddch(win, h - 3, 0, ACS_LTEE);
        mvwhline(win, h - 3, 1, ACS_HLINE, w - 2);
        mvwaddch(win, h - 3, w - 1, ACS_RTEE);
        if (has_colors_) wattroff(win, COLOR_PAIR(CP_BORDER));
        const OykTuiButton abtns[1] = { { "Close", 1 } };
        oyk_tui_draw_button_row(&ab, h - 2, 2, w - 4, abtns, 1, 0,
                                overflow ? "Up/Dn: Scroll | Enter/Esc/Q: Close" : "Enter / Esc / Q: Close");
        shadow.noutrefresh();
        wrefresh(win);

        int ch = wgetch(win);
        if (ch == ERR) continue;
        if (ch == KEY_MOUSE) {
            MEVENT mev{};
            if (getmouse(&mev) == OK) {
                if (mev.bstate & (BUTTON3_CLICKED | BUTTON3_PRESSED)) break;
                if ((mev.bstate & (BUTTON1_CLICKED | BUTTON1_PRESSED)) && hit_modal_close_btn(win, mev)) break;
            }
            continue;
        }
        if (ch == KEY_UP && scroll > 0) { --scroll; continue; }
        if (ch == KEY_DOWN && scroll < 8) { ++scroll; continue; }
        if (ch == 27 || ch == '\n' || ch == '\r' || ch == KEY_ENTER || ch == 'q' || ch == 'Q') {
            break;
        }
    }
    delwin(win);
}

void NcursesUI::modal_settings(int initial_tab) {
    node::NodeConfig draft = engine_.config();

    int rows = 0, cols = 0;
    getmaxyx(stdscr, rows, cols);
    int w = std::min(76, std::max(56, cols - 4));
    int h = std::min(20, rows - 3);
    if (w < 56 || h < 14) {
        set_status("Terminal too small for Settings UI (min 58x16).");
        return;
    }
    int y = std::max(1, (rows - h) / 2);
    int x = std::max(1, (cols - w) / 2);

    WINDOW* win = newwin(h, w, y, x);
    if (!win) return;
    NcursesShadow shadow(y, x, h, w, has_colors_);
    keypad(win, TRUE);
    wtimeout(win, 200);

    auto prompt_edit = [&](const std::string& label, std::string& val, std::size_t max_len = 140) -> bool {
        curs_set(1);
        while (true) {
            mvwhline(win, h - 2, 1, ' ', w - 2);
            std::string shown = label + val;
            if (static_cast<int>(shown.size()) > w - 4) {
                shown = shown.substr(shown.size() - static_cast<std::size_t>(w - 4));
            }
            mvwaddnstr(win, h - 2, 2, shown.c_str(), w - 4);
            wrefresh(win);
            int c = wgetch(win);
            if (c == ERR) continue;
            if (c == 27) { curs_set(0); return false; }
            if (c == '\n' || c == '\r' || c == KEY_ENTER) { curs_set(0); return true; }
            if (c == KEY_BACKSPACE || c == 127 || c == 8) {
                if (!val.empty()) val.pop_back();
            } else if (c >= 32 && c < 127 && val.size() < max_len) {
                val.push_back(static_cast<char>(c));
            }
        }
    };

    auto show_notice = [&](const std::string& title, const std::string& msg) {
        int nw = std::min(72, cols - 4);
        int nh = 8;
        int ny = std::max(1, (rows - nh) / 2);
        int nx = std::max(1, (cols - nw) / 2);
        WINDOW* nwin = newwin(nh, nw, ny, nx);
        if (!nwin) return;
        NcursesShadow nshadow(ny, nx, nh, nw, has_colors_);
        keypad(nwin, TRUE);
        wtimeout(nwin, 200);
        werase(nwin);
        draw_modal_frame(nwin, nh, nw, title, has_colors_, CP_BORDER);
        int lw = nw - 4;
        std::size_t pos = 0;
        for (int line = 2; line <= 4 && pos < msg.size(); ++line) {
            mvwaddnstr(nwin, line, 2, msg.substr(pos, static_cast<std::size_t>(lw)).c_str(), lw);
            pos += static_cast<std::size_t>(lw);
        }
        mvwaddnstr(nwin, nh - 2, 2, "Press any key to continue...", lw);
        nshadow.noutrefresh();
        wnoutrefresh(nwin);
        doupdate();
        while (true) {
            if (external_stop_flag_ && external_stop_flag_->load()) break;
            int c = wgetch(nwin);
            if (c != ERR) break;
        }
        nshadow.destroy();
        delwin(nwin);
    };

    auto iface_summary = [](const radio::RadioInterfaceConfig& ic) -> std::string {
        auto get_p = [&](const char* k) -> std::string {
            auto it = ic.params.find(k);
            return (it != ic.params.end()) ? it->second : "";
        };
        if (ic.type == "axudp" || ic.type == "telnet") {
            std::string bh = get_p("bind_host");
            std::string bp = get_p("bind_port");
            return (bh.empty() ? "0.0.0.0" : bh) + ":" + bp;
        }
        if (ic.type == "axip") {
            std::string bh = get_p("bind_host");
            return (bh.empty() ? "0.0.0.0" : bh) + " (IP proto 93)";
        }
        if (ic.type == "kiss-serial") {
            return get_p("device") + " @" + get_p("baud");
        }
        if (ic.type == "kiss-tcp") {
            return get_p("mode") + " " + get_p("host") + ":" + get_p("port");
        }
        return ic.description;
    };

    static const char* TAB_NAMES[8] = {
        "1:Node", "2:BBS", "3:CHAT", "4:Ifaces", "5:Peers", "6:Rig", "7:Prn", "8:Thm"
    };
    static const char* NODE_LABELS[11] = {
        "Node Callsign",
        "Node Alias",
        "Terminal SSID (0-15)",
        "Welcome Message",
        "Info Message",
        "Allow Incoming (Default)",
        "Learned Peer Policy",
        "New User Welcome",
        "Interfaces File",
        "Peers File",
        "Themes File"
    };
    static const char* BBS_LABELS[9] = {
        "Enable Packet BBS",
        "BBS SSID (0-15)",
        "Callsign Override",
        "BBS Alias",
        "Enable BBS Files Area",
        "Case-Insensitive Files",
        "Files Area Root Path",
        "Mail Storage Path",
        "BBS Welcome Message"
    };
    static const char* CHAT_LABELS[6] = {
        "Enable Multi-User CHAT",
        "CHAT SSID (0-15)",
        "Callsign Override",
        "CHAT Alias",
        "Default Topic",
        "CHAT Welcome Message"
    };
    static const char* RIG_LABELS[6] = {
        "Enable Rig Control",
        "Protocol (rigctl/rf)",
        "Radio Host / IP",
        "Port (4532 / 4191)",
        "Poll Interval (sec)",
        "RadioFoundry Notify"
    };
    static const char* PRN_LABELS[6] = {
        "Enable Line Printer",
        "Device (/dev/parport0,/dev/ttyS0)",
        "Protocol (generic/mx80/escp2)",
        "Serial Baud Rate",
        "Printer Log Mask (0x..)",
        "Condensed 132-Col Mode"
    };

    auto tab_item_count = [&](int t) -> int {
        if (t == 0) return 11;
        if (t == 1) return 9;
        if (t == 2) return 6;
        if (t == 3) return static_cast<int>(draft.interfaces.size());
        if (t == 4) return static_cast<int>(draft.peers.size());
        if (t == 7) return has_colors_ ? static_cast<int>(kThemeRoleCount) : 0;
        return 6;
    };

    auto tab_field_label = [&](int t, int idx) -> const char* {
        if (t == 0) return NODE_LABELS[idx];
        if (t == 1) return BBS_LABELS[idx];
        if (t == 2) return CHAT_LABELS[idx];
        if (t == 5) return RIG_LABELS[idx];
        if (t == 6) return PRN_LABELS[idx];
        return "";
    };

    auto tab_field_value = [&](int t, int idx) -> std::string {
        if (t == 0) {
            switch (idx) {
                case 0: return draft.callsign.str();
                case 1: return draft.alias.valid() ? draft.alias.str() : "(none)";
                case 2: {
                    ax25::Callsign tc(draft.callsign.base(), draft.terminal_ssid);
                    return std::to_string(static_cast<int>(draft.terminal_ssid)) +
                           " (resolves: " + tc.str() + ")";
                }
                case 3: return draft.welcome_text;
                case 4: return draft.info_text;
                case 5: return draft.accept_incoming_default ? "[ON]" : "[OFF]";
                case 6: return node::learned_peer_policy_to_string(draft.learned_peer_policy);
                case 7: return draft.new_user_welcome.empty() ? "(use default)" : draft.new_user_welcome;
                case 8: return draft.interfaces_file;
                case 9: return draft.peers_file;
                case 10: return draft.themes_file;
                default: return "";
            }
        }
        if (t == 1) {
            switch (idx) {
                case 0: return draft.bbs.enabled ? "[ON]" : "[OFF]";
                case 1: return std::to_string(static_cast<int>(draft.bbs.ssid)) +
                               " (resolves: " + draft.resolved_bbs_callsign().str() + ")";
                case 2: return draft.bbs.callsign.valid() ? draft.bbs.callsign.str() : "(auto from base+SSID)";
                case 3: return draft.bbs.alias.valid() ? draft.bbs.alias.str() : "(none)";
                case 4: return draft.bbs.files_enabled ? "[ON]" : "[OFF]";
                case 5: return draft.bbs.files_case_insensitive ? "[ON]" : "[OFF]";
                case 6: return draft.bbs.files_path;
                case 7: return draft.bbs.mail_path;
                case 8: return draft.bbs.welcome;
                default: return "";
            }
        }
        if (t == 2) {
            switch (idx) {
                case 0: return draft.chat.enabled ? "[ON]" : "[OFF]";
                case 1: return std::to_string(static_cast<int>(draft.chat.ssid)) +
                               " (resolves: " + draft.resolved_chat_callsign().str() + ")";
                case 2: return draft.chat.callsign.valid() ? draft.chat.callsign.str() : "(auto from base+SSID)";
                case 3: return draft.chat.alias.valid() ? draft.chat.alias.str() : "(none)";
                case 4: return draft.chat.default_topic;
                case 5: return draft.chat.welcome;
                default: return "";
            }
        }
        if (t == 5) {
            switch (idx) {
                case 0: return draft.rig.enabled ? "[ON]" : "[OFF]";
                case 1: return radio::rig_protocol_to_string(draft.rig.protocol);
                case 2: return draft.rig.host;
                case 3: return std::to_string(draft.rig.port);
                case 4: return std::to_string(draft.rig.poll_interval_sec) + " s";
                case 5: return draft.rig.notify ? "[ON]" : "[OFF]";
                default: return "";
            }
        }
        if (t == 6) {
            switch (idx) {
                case 0: return draft.logging.printer.enabled ? "[ON]" : "[OFF]";
                case 1: return draft.logging.printer.device.empty() ? "(none)" : draft.logging.printer.device;
                case 2: return draft.logging.printer.protocol.empty() ? "generic" : draft.logging.printer.protocol;
                case 3: return std::to_string(draft.logging.printer.baud);
                case 4: {
                    std::ostringstream oss;
                    oss << "0x" << std::hex << draft.logging.printer.level;
                    return oss.str();
                }
                case 5: return draft.logging.printer.condensed ? "[ON]" : "[OFF]";
                default: return "";
            }
        }
        return "";
    };

    int tab = (initial_tab >= 0 && initial_tab < 8) ? initial_tab : 0;
    int sel[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
    int if_scroll = 0;
    int peer_scroll = 0;
    int theme_scroll = 0;
    bool saved = false;
    bool theme_previewed = false;
    std::string active_theme_name = normalized_port_theme_name(draft.theme_name, false);
    const int content_h = std::max(1, h - 8);
    std::string feedback = "Edit settings, then press S or F2 to Save & Apply.";

    auto collect_theme_names = [&]() -> std::vector<std::string> {
        std::vector<std::string> names{"dark", "light"};
        for (const auto& ct : draft.themes) {
            if (!is_builtin_theme_name(ct.name)) names.push_back(ct.name);
        }
        return names;
    };

    auto active_theme_palette = [&]() -> ThemeConfig {
        return resolve_effective_theme(active_theme_name, draft.themes, false, true);
    };

    auto apply_theme_preview = [&]() {
        theme_previewed = true;
        if (!has_colors_) return;
        apply_theme_palette(active_theme_palette());
        draw_screen(engine_.snapshot());
        touchwin(stdscr);
        wnoutrefresh(stdscr);
        shadow.capture();
        wbkgd(win, COLOR_PAIR(CP_BASE));
        touchwin(win);
    };

    if (has_colors_) wbkgd(win, COLOR_PAIR(CP_BASE));

    while (true) {
        if (external_stop_flag_ && external_stop_flag_->load()) break;

        int cnt = tab_item_count(tab);
        if (cnt <= 0) sel[tab] = 0;
        else if (sel[tab] >= cnt) sel[tab] = cnt - 1;
        if (tab == 3) {
            int list_h = std::max(1, content_h - 1);
            if (sel[3] < if_scroll) if_scroll = sel[3];
            if (sel[3] >= if_scroll + list_h) if_scroll = sel[3] - list_h + 1;
        } else if (tab == 4) {
            int list_h = std::max(1, content_h - 1);
            if (sel[4] < peer_scroll) peer_scroll = sel[4];
            if (sel[4] >= peer_scroll + list_h) peer_scroll = sel[4] - list_h + 1;
        } else if (tab == 7) {
            int list_h = std::max(1, content_h - 2);
            if (sel[7] < theme_scroll) theme_scroll = sel[7];
            if (sel[7] >= theme_scroll + list_h) theme_scroll = sel[7] - list_h + 1;
        }

        werase(win);
        draw_modal_frame(win, h, w, "Node Settings", has_colors_, CP_BORDER);

        // Row 1: Tab bar matching GTK/Windows/DOS/TinyTMUX/OS2 tabs
        int tx = 2;
        for (int t = 0; t < 8; ++t) {
            std::string lbl = std::string(" ") + TAB_NAMES[t] + " ";
            if (t == tab) {
                if (has_colors_) wattron(win, COLOR_PAIR(CP_MENU_SEL) | A_BOLD);
                else wattron(win, A_REVERSE | A_BOLD);
            } else if (has_colors_) {
                wattron(win, COLOR_PAIR(CP_MENU));
            }
            mvwaddnstr(win, 1, tx, lbl.c_str(), w - tx - 2);
            if (t == tab) {
                if (has_colors_) wattroff(win, COLOR_PAIR(CP_MENU_SEL) | A_BOLD);
                else wattroff(win, A_REVERSE | A_BOLD);
            } else if (has_colors_) {
                wattroff(win, COLOR_PAIR(CP_MENU));
            }
            tx += static_cast<int>(lbl.size()) + 1;
        }
        mvwhline(win, 2, 1, ACS_HLINE, w - 2);

        if (tab == 7) {
            const ThemeConfig pal = active_theme_palette();
            const int vis_rows = std::max(1, content_h - 2);
            if (!has_colors_) {
                const bool is_inv = (theme_to_lower(active_theme_name) == "light");
                mvwprintw(win, 3, 2, "Theme  : < %-20.20s >",
                          oyk_gui_theme_mono_label(is_inv ? 1 : 0, 1));
                mvwaddnstr(win, 5, 2,
                           "Monochrome / VT100 terminal: press Left/Right for Normal or Inverted.",
                           w - 4);
            } else {
                mvwprintw(win, 3, 2, "Theme  : < %-20.20s >", active_theme_name.c_str());
                wattron(win, A_BOLD);
                mvwaddnstr(win, 4, 2, clip("Role                      Color     Preview", w - 4).c_str(), w - 4);
                wattroff(win, A_BOLD);
                for (int i = 0; i < vis_rows && (theme_scroll + i) < static_cast<int>(kThemeRoleCount); ++i) {
                    const int idx = theme_scroll + i;
                    const bool is_sel = (idx == sel[7]);
                    const std::string hx = format_hex_rgb(pal.colors[static_cast<std::size_t>(idx)]);
                    if (is_sel) wattron(win, COLOR_PAIR(CP_MENU_SEL) | A_BOLD);
                    mvwprintw(win, 5 + i, 2, "%-24.24s  %-8.8s", kThemeRoleLabels[idx], hx.c_str());
                    if (is_sel) wattroff(win, COLOR_PAIR(CP_MENU_SEL) | A_BOLD);
                    const int pair = CP_PREVIEW_BASE + i;
                    if (pair < COLOR_PAIRS) {
                        const uint32_t rgb = pal.colors[static_cast<std::size_t>(idx)];
                        int sc = (COLORS >= 256) ? rgb_to_xterm256(rgb) : (rgb_to_ansi16(rgb) & 0x07);
                        init_pair(static_cast<short>(pair), static_cast<short>(sc), static_cast<short>(sc));
                        wattron(win, COLOR_PAIR(pair));
                        mvwaddstr(win, 5 + i, 45, "    ");
                        wattroff(win, COLOR_PAIR(pair));
                    }
                }
            }
        } else if (tab != 3 && tab != 4) {
            for (int i = 0; i < cnt && i < content_h; ++i) {
                std::string fval = tab_field_value(tab, i);
                bool dim_inline = (tab == 0 && (i == 8 || i == 9) && fval.empty());
                std::ostringstream row;
                row << std::left << std::setw(25) << tab_field_label(tab, i)
                    << ": " << (dim_inline ? std::string() : fval);
                if (i == sel[tab]) wattron(win, A_REVERSE | A_BOLD);
                mvwaddnstr(win, 3 + i, 2, clip(row.str(), w - 4).c_str(), w - 4);
                if (i == sel[tab]) wattroff(win, A_REVERSE | A_BOLD);
                if (dim_inline && 29 < w - 4) {
                    wattron(win, ((i == sel[tab]) ? (A_REVERSE | A_DIM) : A_DIM));
                    mvwaddnstr(win, 3 + i, 29, "<inline>", w - 31);
                    wattroff(win, ((i == sel[tab]) ? (A_REVERSE | A_DIM) : A_DIM));
                }
            }
        } else if (tab == 3) {
            wattron(win, A_BOLD | A_UNDERLINE);
            mvwaddnstr(win, 3, 2,
                       clip("ID           Type         Endpoint / Device             Peers", w - 4).c_str(),
                       w - 4);
            wattroff(win, A_BOLD | A_UNDERLINE);
            int list_h = std::max(1, content_h - 1);
            if (cnt == 0) {
                mvwaddnstr(win, 4, 2, "(no interfaces configured - press A to add)", w - 4);
            } else {
                for (int r = 0; r < list_h && if_scroll + r < cnt; ++r) {
                    int idx = if_scroll + r;
                    const auto& ic = draft.interfaces[static_cast<std::size_t>(idx)];
                    std::size_t pcnt = ic.peers.size();
                    for (const auto& p : draft.peers) {
                        if (p.interface_id == ic.id) ++pcnt;
                    }
                    std::ostringstream row;
                    row << std::left << std::setw(13) << clip(ic.id, 12)
                        << std::setw(13) << clip(ic.type, 12)
                        << std::setw(30) << clip(iface_summary(ic), 29)
                        << pcnt;
                    if (idx == sel[3]) wattron(win, A_REVERSE | A_BOLD);
                    mvwaddnstr(win, 4 + r, 2, clip(row.str(), w - 4).c_str(), w - 4);
                    if (idx == sel[3]) wattroff(win, A_REVERSE | A_BOLD);
                }
            }
        } else {
            wattron(win, A_BOLD | A_UNDERLINE);
            mvwaddnstr(win, 3, 2,
                       clip("ID          Callsign   Iface    Endpoint               ACL    Tag", w - 4).c_str(),
                       w - 4);
            wattroff(win, A_BOLD | A_UNDERLINE);
            int list_h = std::max(1, content_h - 1);
            if (cnt == 0) {
                mvwaddnstr(win, 4, 2, "(no peers configured - press A to add)", w - 4);
            } else {
                for (int r = 0; r < list_h && peer_scroll + r < cnt; ++r) {
                    int idx = peer_scroll + r;
                    const auto& p = draft.peers[static_cast<std::size_t>(idx)];
                    std::string ep = p.host;
                    if (!ep.empty() && p.port > 0) ep += ":" + std::to_string(p.port);
                    if (ep.empty()) ep = "(any)";
                    std::string acl = std::string(p.allow_inbound ? "IN" : "--") + "/" +
                                      std::string(p.allow_outbound ? "OUT" : "---");
                    std::ostringstream row;
                    row << std::left << std::setw(12) << clip(p.id, 11)
                        << std::setw(11) << clip(p.callsign, 10)
                        << std::setw(9) << clip(p.interface_id, 8)
                        << std::setw(23) << clip(ep, 22)
                        << std::setw(7) << acl
                        << (p.auto_learned ? "[AUTO]" : "");
                    if (idx == sel[4]) wattron(win, A_REVERSE | A_BOLD);
                    mvwaddnstr(win, 4 + r, 2, clip(row.str(), w - 4).c_str(), w - 4);
                    if (idx == sel[4]) wattroff(win, A_REVERSE | A_BOLD);
                }
            }
        }

        if (has_colors_) wattron(win, COLOR_PAIR(CP_WARN));
        mvwaddnstr(win, h - 3, 2, clip(feedback, w - 4).c_str(), w - 4);
        if (has_colors_) wattroff(win, COLOR_PAIR(CP_WARN));

        if (has_colors_) wattron(win, COLOR_PAIR(CP_MENU));
        mvwhline(win, h - 1, 1, ' ', w - 2);
        const char* help_bar =
            (tab == 3)
                ? "Tab/1-8:Tabs  A:Add  Enter/E:Edit  D/Del:Remove  S/F2:Save  Esc:Cancel"
                : (tab == 4)
                      ? "1-8:Tabs A:Add E:Edit D:Del I:In O:Out K:KeepAuto S/F2:Save Esc"
                      : (tab == 7)
                            ? "Tab/1-8:Tabs  Lt/Rt:Theme  Enter:Edit  X:Del Custom  S/F2:Save  Esc"
                            : "Tab/Left/Right/1-8:Tabs  Enter/Space:Edit  S/F2:Save & Apply  Esc:Cancel";
        mvwaddnstr(win, h - 1, 2, clip(help_bar, w - 4).c_str(), w - 4);
        if (has_colors_) wattroff(win, COLOR_PAIR(CP_MENU));
        shadow.noutrefresh();
        wnoutrefresh(win);
        doupdate();

        int ch = wgetch(win);
        if (ch == ERR) continue;
        if (ch == KEY_MOUSE) {
            MEVENT mev{};
            if (getmouse(&mev) == OK) {
                int wy = 0, wx = 0;
                getbegyx(win, wy, wx);
                int ly = mev.y - wy;
                int lx = mev.x - wx;
                if (mev.bstate & BUTTON4_PRESSED) { if (sel[tab] > 0) --sel[tab]; continue; }
#ifdef BUTTON5_PRESSED
                if (mev.bstate & BUTTON5_PRESSED) { if (sel[tab] + 1 < cnt) ++sel[tab]; continue; }
#endif
                if (mev.bstate & (BUTTON3_CLICKED | BUTTON3_PRESSED)) break;
                if (mev.bstate & (BUTTON1_CLICKED | BUTTON1_PRESSED | BUTTON1_DOUBLE_CLICKED)) {
                    if (hit_modal_close_btn(win, mev)) break;
                    if (ly == 1) {
                        int tx = 2;
                        for (int t = 0; t < 8; ++t) {
                            int tlen = static_cast<int>(std::string(" ").size() + std::string(TAB_NAMES[t]).size() + 1);
                            if (lx >= tx && lx < tx + tlen) { tab = t; break; }
                            tx += tlen + 1;
                        }
                        continue;
                    }
                    if (tab == 7 && ly == 3 && lx >= 10 && lx <= 36) {
                        ch = (lx < 22) ? KEY_LEFT : KEY_RIGHT;
                    } else {
                        int row_base = (tab == 7) ? 5 : ((tab == 3 || tab == 4) ? 4 : 3);
                        int list_scroll = (tab == 3) ? if_scroll : ((tab == 4) ? peer_scroll : ((tab == 7) ? theme_scroll : 0));
                        int list_h = (tab == 7) ? std::max(1, content_h - 2) : ((tab == 3 || tab == 4) ? std::max(1, content_h - 1) : content_h);
                        if (ly >= row_base && ly < row_base + list_h) {
                            int idx = list_scroll + (ly - row_base);
                            if (idx >= 0 && idx < cnt) {
                                if ((mev.bstate & BUTTON1_DOUBLE_CLICKED) || idx == sel[tab]) {
                                    sel[tab] = idx;
                                    ch = (tab == 3 || tab == 4) ? 'e' : '\r';
                                } else {
                                    sel[tab] = idx;
                                    continue;
                                }
                            } else {
                                continue;
                            }
                        } else {
                            continue;
                        }
                    }
                } else {
                    continue;
                }
            } else {
                continue;
            }
        }
        if (ch == 27) break;

        if (ch == '\t' || (tab != 7 && ch == KEY_RIGHT)) {
            tab = (tab + 1) % 8;
            continue;
        }
        if (ch == KEY_BTAB || (tab != 7 && ch == KEY_LEFT)) {
            tab = (tab + 7) % 8;
            continue;
        }
        if (ch >= '1' && ch <= '8') {
            tab = ch - '1';
            continue;
        }
        if (ch == KEY_UP && sel[tab] > 0) {
            --sel[tab];
            continue;
        }
        if (ch == KEY_DOWN && sel[tab] + 1 < cnt) {
            ++sel[tab];
            continue;
        }

        if (ch == 's' || ch == 'S' || ch == KEY_F(2)) {
            draft.theme_name = active_theme_name;
            auto res = engine_.apply_config(draft, true);
            if (!res.applied) {
                feedback = "Error: " + res.error;
                continue;
            }
            saved = true;
            apply_theme_colors();
            if (!res.saved_to_disk) {
                show_notice("Read-Only Config Notice",
                            res.warning.empty()
                                ? ("Config file '" + res.save_path +
                                   "' is not writable. Changes remain in memory only while running and will be lost on exit.")
                                : res.warning);
                set_status("Settings applied IN MEMORY ONLY (config not writable).");
            } else {
                std::string st = "Settings saved to " + res.save_path + " and applied.";
                if (res.signed_off_sessions > 0) {
                    st += " Signed off " + std::to_string(res.signed_off_sessions) + " session(s).";
                }
                if (!res.warning.empty()) {
                    st += " (" + res.warning + ")";
                }
                set_status(st);
            }
            break;
        }

        if (tab == 3) {
            if (ch == 'a' || ch == 'A') {
                radio::RadioInterfaceConfig ic;
                bool added = modal_add_interface_wizard(draft.interfaces, ic);
                draw_screen(engine_.snapshot());
                shadow.capture();
                touchwin(win);
                shadow.noutrefresh();
                wnoutrefresh(win);
                doupdate();
                if (!added) {
                    feedback = "Add interface cancelled.";
                    continue;
                }
                std::string new_id = ic.id;
                draft.interfaces.push_back(std::move(ic));
                sel[3] = static_cast<int>(draft.interfaces.size()) - 1;
                feedback = "Added interface '" + new_id + "' (press S/F2 to Save & Apply).";
            } else if ((ch == '\n' || ch == '\r' || ch == KEY_ENTER || ch == 'e' || ch == 'E') && cnt > 0) {
                int idx = sel[3];
                radio::RadioInterfaceConfig ic;
                bool updated = modal_edit_interface(draft.interfaces, idx, ic);
                draw_screen(engine_.snapshot());
                shadow.capture();
                touchwin(win);
                shadow.noutrefresh();
                wnoutrefresh(win);
                doupdate();
                if (!updated) {
                    feedback = "Edit interface cancelled.";
                    continue;
                }
                std::string new_id = ic.id;
                draft.interfaces[static_cast<std::size_t>(idx)] = std::move(ic);
                feedback = "Updated interface '" + new_id + "' (press S/F2 to Save & Apply).";
            } else if ((ch == 'd' || ch == 'D' || ch == KEY_DC) && cnt > 0) {
                std::string rem_id = draft.interfaces[static_cast<std::size_t>(sel[3])].id;
                mvwhline(win, h - 2, 1, ' ', w - 2);
                mvwaddnstr(win, h - 2, 2, ("Remove interface '" + rem_id + "'? [Y/N]: ").c_str(), w - 4);
                wrefresh(win);
                int yn = 0;
                while (true) {
                    int c = wgetch(win);
                    if (c == ERR) continue;
                    if (c == 'y' || c == 'Y') { yn = 1; break; }
                    if (c == 'n' || c == 'N' || c == 27) { yn = 0; break; }
                }
                if (yn) {
                    draft.interfaces.erase(draft.interfaces.begin() + sel[3]);
                    feedback = "Removed interface '" + rem_id + "'.";
                } else {
                    feedback = "Remove cancelled.";
                }
            }
            continue;
        }

        if (tab == 4) {
            if (ch == 'a' || ch == 'A') {
                radio::PeerConfig np;
                np.allow_inbound = true;
                np.allow_outbound = true;
                np.auto_learned = false;
                for (const auto& ic : draft.interfaces) {
                    if (ic.type != "telnet" && ic.type != "local") {
                        np.interface_id = ic.id;
                        break;
                    }
                }
                bool added = modal_edit_peer(draft.peers, draft.interfaces, -1, np);
                draw_screen(engine_.snapshot());
                shadow.capture();
                touchwin(win);
                shadow.noutrefresh();
                wnoutrefresh(win);
                doupdate();
                if (!added) {
                    feedback = "Add peer cancelled.";
                    continue;
                }
                std::string new_id = np.id;
                draft.peers.push_back(std::move(np));
                sel[4] = static_cast<int>(draft.peers.size()) - 1;
                feedback = "Added peer '" + new_id + "' (press S/F2 to Save & Apply).";
            } else if ((ch == '\n' || ch == '\r' || ch == KEY_ENTER || ch == 'e' || ch == 'E') && cnt > 0) {
                int idx = sel[4];
                radio::PeerConfig np = draft.peers[static_cast<std::size_t>(idx)];
                bool updated = modal_edit_peer(draft.peers, draft.interfaces, idx, np);
                draw_screen(engine_.snapshot());
                shadow.capture();
                touchwin(win);
                shadow.noutrefresh();
                wnoutrefresh(win);
                doupdate();
                if (!updated) {
                    feedback = "Edit peer cancelled.";
                    continue;
                }
                np.auto_learned = false;
                std::string new_id = np.id;
                draft.peers[static_cast<std::size_t>(idx)] = std::move(np);
                feedback = "Updated peer '" + new_id + "' (press S/F2 to Save & Apply).";
            } else if ((ch == 'd' || ch == 'D' || ch == KEY_DC) && cnt > 0) {
                std::string rem_id = draft.peers[static_cast<std::size_t>(sel[4])].id;
                mvwhline(win, h - 2, 1, ' ', w - 2);
                mvwaddnstr(win, h - 2, 2, ("Remove peer '" + rem_id + "'? [Y/N]: ").c_str(), w - 4);
                wrefresh(win);
                int yn = 0;
                while (true) {
                    int c = wgetch(win);
                    if (c == ERR) continue;
                    if (c == 'y' || c == 'Y') { yn = 1; break; }
                    if (c == 'n' || c == 'N' || c == 27) { yn = 0; break; }
                }
                if (yn) {
                    draft.peers.erase(draft.peers.begin() + sel[4]);
                    feedback = "Removed peer '" + rem_id + "'.";
                } else {
                    feedback = "Remove cancelled.";
                }
            } else if ((ch == 'i' || ch == 'I') && cnt > 0) {
                auto& p = draft.peers[static_cast<std::size_t>(sel[4])];
                p.allow_inbound = !p.allow_inbound;
                p.auto_learned = false;
                feedback = "Peer '" + p.id + "' allow_inbound = " + (p.allow_inbound ? "true" : "false");
            } else if ((ch == 'o' || ch == 'O') && cnt > 0) {
                auto& p = draft.peers[static_cast<std::size_t>(sel[4])];
                p.allow_outbound = !p.allow_outbound;
                p.auto_learned = false;
                feedback = "Peer '" + p.id + "' allow_outbound = " + (p.allow_outbound ? "true" : "false");
            } else if (ch == 'k' || ch == 'K') {
                int kept = 0;
                for (auto& p : draft.peers) {
                    if (p.auto_learned) {
                        p.auto_learned = false;
                        ++kept;
                    }
                }
                feedback = "Marked " + std::to_string(kept) + " auto-learned peer(s) persistent (press S/F2 to Save).";
            }
            continue;
        }

        if (tab == 7) {
            const std::vector<std::string> names = collect_theme_names();
            const ThemeConfig pal = active_theme_palette();
            if (ch == KEY_LEFT || ch == KEY_RIGHT || ch == '<' || ch == '>') {
                int cur_i = 0;
                for (int i = 0; i < static_cast<int>(names.size()); ++i) {
                    if (theme_to_lower(names[static_cast<std::size_t>(i)]) == theme_to_lower(active_theme_name)) {
                        cur_i = i;
                        break;
                    }
                }
                const int n = static_cast<int>(names.size());
                const bool next = (ch == KEY_RIGHT || ch == '>');
                cur_i = next ? ((cur_i + 1) % n) : ((cur_i + n - 1) % n);
                active_theme_name = names[static_cast<std::size_t>(cur_i)];
                apply_theme_preview();
                feedback = "Previewing '" + active_theme_name + "' (press S/F2 to save or Esc to revert).";
            } else if (ch == 'x' || ch == 'X') {
                if (is_builtin_theme_name(active_theme_name)) {
                    feedback = "Built-in themes cannot be deleted.";
                } else {
                    const std::string ln = theme_to_lower(active_theme_name);
                    draft.themes.erase(std::remove_if(draft.themes.begin(), draft.themes.end(),
                                                      [&](const ThemeConfig& tc) {
                                                          return theme_to_lower(tc.name) == ln;
                                                      }),
                                       draft.themes.end());
                    active_theme_name = "dark";
                    apply_theme_preview();
                    feedback = "Deleted custom theme; previewing dark.";
                }
            } else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER || ch == ' ') {
                std::string hx = format_hex_rgb(pal.colors[static_cast<std::size_t>(sel[7])]);
                if (has_colors_ && prompt_edit(std::string(kThemeRoleLabels[sel[7]]) + " (#RRGGBB): ", hx, 16)) {
                    uint32_t new_rgb = 0;
                    if (!parse_hex_rgb(hx, new_rgb)) {
                        feedback = "Invalid hex color (use #RRGGBB).";
                    } else {
                        if (is_builtin_theme_name(active_theme_name)) {
                            ThemeConfig cloned = pal;
                            cloned.is_dark_base = (theme_to_lower(active_theme_name) != "light");
                            cloned.name = make_custom_clone_name(draft.themes, cloned.is_dark_base);
                            draft.themes.push_back(cloned);
                            active_theme_name = cloned.name;
                        }
                        for (auto& ct : draft.themes) {
                            if (theme_to_lower(ct.name) == theme_to_lower(active_theme_name)) {
                                ct.colors[static_cast<std::size_t>(sel[7])] = new_rgb;
                                break;
                            }
                        }
                        apply_theme_preview();
                        feedback = "Updated " + active_theme_name + " (" + kThemeRoleLabels[sel[7]] + ").";
                    }
                }
            }
            continue;
        }

        if (ch == '\n' || ch == '\r' || ch == KEY_ENTER || ch == ' ') {
            int f = sel[tab];
            if (tab == 0 && f == 5) { draft.accept_incoming_default = !draft.accept_incoming_default; continue; }
            if (tab == 0 && f == 6) {
                using LPP = radio::LearnedPeerPolicy;
                if (draft.learned_peer_policy == LPP::None) draft.learned_peer_policy = LPP::Inbound;
                else if (draft.learned_peer_policy == LPP::Inbound) draft.learned_peer_policy = LPP::Outbound;
                else if (draft.learned_peer_policy == LPP::Outbound) draft.learned_peer_policy = LPP::Both;
                else draft.learned_peer_policy = LPP::None;
                continue;
            }
            if (tab == 1 && f == 0) { draft.bbs.enabled = !draft.bbs.enabled; continue; }
            if (tab == 1 && f == 4) { draft.bbs.files_enabled = !draft.bbs.files_enabled; continue; }
            if (tab == 1 && f == 5) { draft.bbs.files_case_insensitive = !draft.bbs.files_case_insensitive; continue; }
            if (tab == 2 && f == 0) { draft.chat.enabled = !draft.chat.enabled; continue; }
            if (tab == 5 && f == 0) { draft.rig.enabled = !draft.rig.enabled; continue; }
            if (tab == 5 && f == 1) {
                if (draft.rig.protocol == radio::RigProtocol::Rigctl) {
                    draft.rig.protocol = radio::RigProtocol::RadioFoundry;
                    if (draft.rig.port == 4532 || draft.rig.port == 0) draft.rig.port = 4191;
                } else {
                    draft.rig.protocol = radio::RigProtocol::Rigctl;
                    if (draft.rig.port == 4191 || draft.rig.port == 0) draft.rig.port = 4532;
                }
                continue;
            }
            if (tab == 5 && f == 5) { draft.rig.notify = !draft.rig.notify; continue; }
            if (tab == 6 && f == 0) { draft.logging.printer.enabled = !draft.logging.printer.enabled; continue; }
            if (tab == 6 && f == 2) {
                if (draft.logging.printer.protocol == "generic") draft.logging.printer.protocol = "mx80";
                else if (draft.logging.printer.protocol == "mx80") draft.logging.printer.protocol = "escp2";
                else draft.logging.printer.protocol = "generic";
                continue;
            }
            if (tab == 6 && f == 5) { draft.logging.printer.condensed = !draft.logging.printer.condensed; continue; }

            std::string val;
            if (tab == 0) {
                if (f == 0) val = draft.callsign.str();
                else if (f == 1) val = draft.alias.valid() ? draft.alias.str() : "";
                else if (f == 2) val = std::to_string(static_cast<int>(draft.terminal_ssid));
                else if (f == 3) val = draft.welcome_text;
                else if (f == 4) val = draft.info_text;
                else if (f == 7) val = draft.new_user_welcome;
                else if (f == 8) val = draft.interfaces_file;
                else if (f == 9) val = draft.peers_file;
                else if (f == 10) val = draft.themes_file;
            } else if (tab == 1) {
                if (f == 1) val = std::to_string(static_cast<int>(draft.bbs.ssid));
                else if (f == 2) val = draft.bbs.callsign.valid() ? draft.bbs.callsign.str() : "";
                else if (f == 3) val = draft.bbs.alias.valid() ? draft.bbs.alias.str() : "";
                else if (f == 6) val = draft.bbs.files_path;
                else if (f == 7) val = draft.bbs.mail_path;
                else if (f == 8) val = draft.bbs.welcome;
            } else if (tab == 2) {
                if (f == 1) val = std::to_string(static_cast<int>(draft.chat.ssid));
                else if (f == 2) val = draft.chat.callsign.valid() ? draft.chat.callsign.str() : "";
                else if (f == 3) val = draft.chat.alias.valid() ? draft.chat.alias.str() : "";
                else if (f == 4) val = draft.chat.default_topic;
                else if (f == 5) val = draft.chat.welcome;
            } else if (tab == 5) {
                if (f == 2) val = draft.rig.host;
                else if (f == 3) val = std::to_string(draft.rig.port);
                else if (f == 4) val = std::to_string(draft.rig.poll_interval_sec);
            } else if (tab == 6) {
                if (f == 1) val = draft.logging.printer.device;
                else if (f == 3) val = std::to_string(draft.logging.printer.baud);
                else if (f == 4) {
                    std::ostringstream oss;
                    oss << "0x" << std::hex << draft.logging.printer.level;
                    val = oss.str();
                }
            }

            if (!prompt_edit(std::string(tab_field_label(tab, f)) + ": ", val)) continue;

            if (tab == 0) {
                if (f == 0) {
                    auto parsed = node::NodeConfig::parse_callsign_with_default_ssid(val);
                    if (!parsed) feedback = "Invalid node callsign '" + val + "'.";
                    else { draft.callsign = *parsed; feedback = "Node callsign updated (press S/F2 to Save & Apply)."; }
                } else if (f == 1) {
                    if (val.empty()) draft.alias = ax25::Callsign{};
                    else if (auto p = ax25::Callsign::parse(val)) draft.alias = *p;
                    else feedback = "Invalid alias '" + val + "'.";
                } else if (f == 2) {
                    oyk_u8 sv = 0;
                    if (!oyk_gui_parse_ssid_str(val.c_str(), &sv)) feedback = "SSID must be integer 0..15.";
                    else draft.terminal_ssid = sv;
                } else if (f == 3) {
                    draft.welcome_text = val;
                } else if (f == 4) {
                    draft.info_text = val;
                } else if (f == 7) {
                    draft.new_user_welcome = val;
                } else if (f == 8) {
                    draft.interfaces_file = val;
                } else if (f == 9) {
                    draft.peers_file = val;
                } else if (f == 10) {
                    draft.themes_file = val;
                }
            } else if (tab == 1) {
                if (f == 1) {
                    oyk_u8 sv = 0;
                    if (!oyk_gui_parse_ssid_str(val.c_str(), &sv)) feedback = "SSID must be integer 0..15.";
                    else draft.bbs.ssid = sv;
                } else if (f == 2) {
                    if (val.empty()) draft.bbs.callsign = ax25::Callsign{};
                    else if (auto p = node::NodeConfig::parse_callsign_with_default_ssid(val, draft.bbs.ssid)) draft.bbs.callsign = *p;
                    else feedback = "Invalid BBS callsign '" + val + "'.";
                } else if (f == 3) {
                    if (val.empty()) draft.bbs.alias = ax25::Callsign{};
                    else if (auto p = ax25::Callsign::parse(val)) draft.bbs.alias = *p;
                    else feedback = "Invalid BBS alias '" + val + "'.";
                } else if (f == 6) {
                    if (!val.empty()) draft.bbs.files_path = val;
                } else if (f == 7) {
                    if (!val.empty()) draft.bbs.mail_path = val;
                } else if (f == 8) {
                    draft.bbs.welcome = val;
                }
            } else if (tab == 2) {
                if (f == 1) {
                    oyk_u8 sv = 0;
                    if (!oyk_gui_parse_ssid_str(val.c_str(), &sv)) feedback = "SSID must be integer 0..15.";
                    else draft.chat.ssid = sv;
                } else if (f == 2) {
                    if (val.empty()) draft.chat.callsign = ax25::Callsign{};
                    else if (auto p = node::NodeConfig::parse_callsign_with_default_ssid(val, draft.chat.ssid)) draft.chat.callsign = *p;
                    else feedback = "Invalid CHAT callsign '" + val + "'.";
                } else if (f == 3) {
                    if (val.empty()) draft.chat.alias = ax25::Callsign{};
                    else if (auto p = ax25::Callsign::parse(val)) draft.chat.alias = *p;
                    else feedback = "Invalid CHAT alias '" + val + "'.";
                } else if (f == 4) {
                    if (!val.empty()) draft.chat.default_topic = val;
                } else if (f == 5) {
                    draft.chat.welcome = val;
                }
            } else if (tab == 5) {
                if (f == 2) {
                    if (!val.empty()) draft.rig.host = val;
                } else if (f == 3) {
                    try {
                        int pv = std::stoi(val);
                        if (pv < 1 || pv > 65535) feedback = "Port must be 1..65535.";
                        else draft.rig.port = static_cast<uint16_t>(pv);
                    } catch (...) { feedback = "Invalid port number."; }
                } else if (f == 4) {
                    try {
                        int iv = std::stoi(val);
                        if (iv < 0 || iv > 3600) feedback = "Interval must be 0..3600.";
                        else draft.rig.poll_interval_sec = static_cast<uint32_t>(iv);
                    } catch (...) { feedback = "Invalid interval."; }
                }
            } else if (tab == 6) {
                if (f == 1) {
                    draft.logging.printer.device = val;
                } else if (f == 3) {
                    try {
                        int bv = std::stoi(val);
                        if (bv < 300) feedback = "Baud rate must be >= 300.";
                        else draft.logging.printer.baud = static_cast<uint32_t>(bv);
                    } catch (...) { feedback = "Invalid baud rate."; }
                } else if (f == 4) {
                    uint32_t mask = 0;
                    if (!node::parse_log_mask(val, mask)) feedback = "Invalid log mask (e.g. 0x77 or ALL).";
                    else draft.logging.printer.level = mask;
                }
            }
        }
    }

    delwin(win);
    if (!saved && theme_previewed) {
        apply_theme_colors();
    }
}

namespace {

struct NcursesDriverOpt {
    const char* type;
    const char* desc;
};

static const NcursesDriverOpt NC_IFACE_DRIVERS[5] = {
    { "axudp",       "AX.25 over UDP (BPQ / AXUDP)" },
    { "axip",        "AX.25 over IP (Protocol 93)" },
    { "kiss-serial", "KISS TNC over Serial Port" },
    { "kiss-tcp",    "KISS TNC over TCP (Direwolf)" },
    { "telnet",      "Plaintext Telnet User Port" }
};

static bool nc_ci_eq(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

static void nc_apply_driver_defaults(int drv,
                                     std::string& f_host,
                                     std::string& f_port,
                                     std::string& f_mode,
                                     std::string& f_kport,
                                     std::string& f_netmask,
                                     std::string& f_peer,
                                     bool& f_in,
                                     bool& f_out,
                                     bool& f_same,
                                     std::string& f_lpol) {
    const std::string t = NC_IFACE_DRIVERS[drv].type;
    f_peer.clear();
    f_netmask.clear();
    f_kport = "0";
    f_mode = "client";
    f_in = true;
    f_out = (t != "telnet");
    f_same = false;
    f_lpol = "inherit";
    if (t == "axudp") {
        f_host = "0.0.0.0";
        f_port = "10093";
    } else if (t == "axip") {
        f_host = "0.0.0.0";
        f_port = "0";
    } else if (t == "kiss-serial") {
        f_host = "/dev/ttyUSB0";
        f_port = "9600";
    } else if (t == "kiss-tcp") {
        f_host = "127.0.0.1";
        f_port = "8001";
    } else {
        f_host = "0.0.0.0";
        f_port = "8010";
    }
}

static std::string nc_cycle_learned_policy(const std::string& cur, int dir) {
    static const char* const POLS[5] = {"inherit", "none", "inbound", "outbound", "both"};
    int idx = 0;
    for (int i = 0; i < 5; ++i) {
        if (cur == POLS[i]) { idx = i; break; }
    }
    return POLS[(idx + dir + 5) % 5];
}

static std::string nc_cycle_flow_control(const std::string& cur, int dir) {
    static const char* const FLOWS[3] = {"hardware", "xonxoff", "none"};
    int idx = 0;
    for (int i = 0; i < 3; ++i) {
        if (cur == FLOWS[i]) { idx = i; break; }
    }
    return FLOWS[(idx + dir + 3) % 3];
}

static bool nc_is_valid_ipv4(const std::string& ip) {
    struct in_addr a{};
    return inet_pton(AF_INET, ip.c_str(), &a) == 1;
}

static void nc_build_iface_config(int drv,
                                  const std::string& f_id,
                                  const std::string& f_desc,
                                  const std::string& f_host,
                                  const std::string& f_port,
                                  const std::string& f_mode,
                                  const std::string& f_kport,
                                  const std::string& f_netmask,
                                  const std::string& f_peer,
                                  bool f_in,
                                  bool f_out,
                                  bool f_same,
                                  const std::string& f_lpol,
                                  const std::string& f_flow,
                                  const radio::RadioInterfaceConfig* prev,
                                  radio::RadioInterfaceConfig& out_iface) {
    out_iface = radio::RadioInterfaceConfig{};
    out_iface.id = f_id;
    out_iface.type = NC_IFACE_DRIVERS[drv].type;
    out_iface.description = f_desc;
    out_iface.allow_inbound = f_in;
    out_iface.allow_outbound = (drv == 4) ? false : f_out;
    out_iface.allow_same_interface = (drv == 4) ? false : f_same;
    if (drv == 0) {
        out_iface.params["bind_host"] = f_host;
        out_iface.params["bind_port"] = f_port;
        if (!f_netmask.empty()) out_iface.params["netmask"] = f_netmask;
        out_iface.params["auto_learn"] = "true";
        if (!f_peer.empty()) out_iface.peers.push_back(f_peer);
    } else if (drv == 1) {
        out_iface.params["bind_host"] = f_host;
        if (!f_netmask.empty()) out_iface.params["netmask"] = f_netmask;
        out_iface.params["auto_learn"] = "true";
        if (!f_peer.empty()) out_iface.peers.push_back(f_peer);
    } else if (drv == 2) {
        out_iface.params["device"] = f_host;
        out_iface.params["baud"] = f_port;
        out_iface.params["flow"] = f_flow.empty() ? "hardware" : f_flow;
        out_iface.params["kiss_port"] = f_kport.empty() ? "0" : f_kport;
    } else if (drv == 3) {
        out_iface.params["mode"] = f_mode;
        out_iface.params["host"] = f_host;
        out_iface.params["port"] = f_port;
        out_iface.params["kiss_port"] = f_kport.empty() ? "0" : f_kport;
    } else {
        out_iface.params["bind_host"] = f_host;
        out_iface.params["bind_port"] = f_port;
    }
    if (drv != 4 && !f_lpol.empty() && f_lpol != "inherit") {
        out_iface.params["learned_peer_policy"] = f_lpol;
    }
    if (prev && (drv == 0 || drv == 1)) {
        for (std::size_t p = 1; p < prev->peers.size(); ++p) {
            out_iface.peers.push_back(prev->peers[p]);
        }
    }
}

} // namespace

bool NcursesUI::modal_add_interface_wizard(const std::vector<radio::RadioInterfaceConfig>& existing,
                                             radio::RadioInterfaceConfig& out_iface) {
    static const char* PROG[4] = {
        "[##......] 1/4", "[####....] 2/4", "[######..] 3/4", "[########] 4/4"
    };

    int rows = 0, cols = 0;
    getmaxyx(stdscr, rows, cols);
    int w = std::min(68, cols - 4);
    int h = std::min(20, std::max(18, rows - 2));
    int y = std::max(1, (rows - h) / 2);
    int x = std::max(1, (cols - w) / 2);

    WINDOW* wiz = newwin(h, w, y, x);
    if (!wiz) return false;
    NcursesShadow shadow(y, x, h, w, has_colors_);
    keypad(wiz, TRUE);
    wtimeout(wiz, 200);

    int step = 0;
    int drv = 0;
    int last_drv = -1;
    int focus = 0;
    int btn = 1; // 0=Back, 1=Next/Finish, 2=Cancel
    std::string f_id, f_desc, f_host, f_port, f_mode = "client", f_kport = "0", f_netmask, f_peer;
    std::string f_lpol = "inherit";
    std::string f_flow = "hardware";
    bool f_in = true, f_out = true, f_same = false;
    std::string err_msg;
    bool committed = false;

    auto apply_driver_defaults = [&]() {
        f_id = node::derive_default_iface_id(existing, NC_IFACE_DRIVERS[drv].type);
        f_desc.clear();
        f_flow = "hardware";
        nc_apply_driver_defaults(drv, f_host, f_port, f_mode, f_kport, f_netmask, f_peer, f_in, f_out, f_same, f_lpol);
        last_drv = drv;
    };

    auto field_count_for_step = [&]() -> int {
        if (step == 1) return 2;
        if (step == 2) {
            if (drv == 0 || drv == 3 || drv == 2) return 8;
            if (drv == 1) return 7;
            return 3; // telnet: Bind Host, TCP Port, Allow Inbound (outbound & same-iface locked)
        }
        return 0;
    };

    auto active_text_field = [&](int fidx) -> std::string* {
        if (step == 1) {
            return (fidx == 0) ? &f_id : &f_desc;
        }
        if (step == 2) {
            if (drv == 0) {
                if (fidx == 0) return &f_host;
                if (fidx == 1) return &f_port;
                if (fidx == 2) return &f_netmask;
                if (fidx == 3) return &f_peer;
                return nullptr;
            }
            if (drv == 1) {
                if (fidx == 0) return &f_host;
                if (fidx == 1) return &f_netmask;
                if (fidx == 2) return &f_peer;
                return nullptr;
            }
            if (drv == 2) {
                if (fidx == 0) return &f_host;
                if (fidx == 1) return &f_port;
                if (fidx == 2) return &f_kport;
                return nullptr;
            }
            if (drv == 3) {
                if (fidx == 1) return &f_host;
                if (fidx == 2) return &f_port;
                if (fidx == 3) return &f_kport;
                return nullptr;
            }
            if (fidx == 0) return &f_host;
            if (fidx == 1) return &f_port;
            return nullptr;
        }
        return nullptr;
    };

    auto is_toggle_field = [&](int fidx) -> bool {
        if (step != 2) return false;
        if (drv == 0 || drv == 3) return fidx >= 4;
        if (drv == 1 || drv == 2) return fidx >= 3;
        return fidx == 2;
    };

    auto validate_and_advance = [&]() {
        err_msg.clear();
        if (step == 0) {
            if (drv != last_drv) apply_driver_defaults();
            step = 1;
            focus = 0;
            btn = 1;
            return;
        }
        if (step == 1) {
            if (f_id.empty()) {
                err_msg = "Interface ID cannot be empty.";
                focus = 0;
                return;
            }
            for (std::size_t i = 0; i < existing.size(); ++i) {
                if (nc_ci_eq(existing[i].id, f_id)) {
                    err_msg = "Duplicate interface ID: " + f_id;
                    focus = 0;
                    return;
                }
            }
            step = 2;
            focus = 0;
            btn = 1;
            return;
        }
        if (step == 2) {
            if (f_host.empty()) {
                err_msg = (drv == 2) ? "Serial device cannot be empty." : "Host cannot be empty.";
                focus = (drv == 3) ? 1 : 0;
                return;
            }
            if (drv != 1 && f_port.empty()) {
                err_msg = (drv == 2) ? "Baud rate cannot be empty." : "Port cannot be empty.";
                focus = (drv == 3) ? 2 : 1;
                return;
            }
            if ((drv == 0 || drv == 1) && radio::is_all_ascii_digits(f_host)) {
                uint32_t did = 0;
                if (!radio::parse_dmr_id(f_host, did)) {
                    err_msg = "Invalid DMR ID (allowed 1..16777214).";
                    focus = 0;
                    return;
                }
            }
            if ((drv == 0 || drv == 1) && !f_netmask.empty() && !nc_is_valid_ipv4(f_netmask)) {
                err_msg = "Invalid IPv4 netmask (e.g. 255.0.0.0).";
                focus = (drv == 0) ? 2 : 1;
                return;
            }
            step = 3;
            focus = 0;
            btn = 1;
            return;
        }
        if (step == 3) {
            nc_build_iface_config(drv, f_id, f_desc, f_host, f_port, f_mode, f_kport,
                                  f_netmask, f_peer, f_in, f_out, f_same, f_lpol, f_flow, nullptr, out_iface);
            committed = true;
        }
    };

    while (!committed) {
        if (external_stop_flag_ && external_stop_flag_->load()) {
            committed = false;
            break;
        }

        werase(wiz);
        draw_modal_frame(wiz, h, w, "Add Interface", has_colors_, CP_BORDER);
        wattron(wiz, A_BOLD);
        std::string prog_str = std::string(" ") + PROG[step] + " ";
        const int wiz_cc = w - 5;
        if (wiz_cc > static_cast<int>(prog_str.size()) + 18) {
            mvwaddnstr(wiz, 0, wiz_cc - static_cast<int>(prog_str.size()) - 1,
                       prog_str.c_str(), static_cast<int>(prog_str.size()));
        }
        wattroff(wiz, A_BOLD);

        std::string step_prompt = "Select the driver for the new interface:";
        if (step == 1) {
            step_prompt = "Enter a unique interface ID and optional description:";
        } else if (step == 2) {
            if (drv == 0) step_prompt = "Configure AXUDP bind host, UDP port, and optional peer:";
            else if (drv == 1) step_prompt = "Configure AXIP bind host and optional static peer:";
            else if (drv == 2) step_prompt = "Configure KISS serial device, baud rate, and KISS port:";
            else if (drv == 3) step_prompt = "Configure KISS-TCP mode, host, TCP port, and KISS port:";
            else step_prompt = "Configure Telnet bind host and TCP port:";
        } else if (step == 3) {
            step_prompt = "Review interface configuration before committing:";
        }
        wattron(wiz, A_BOLD);
        mvwaddnstr(wiz, 1, 2, step_prompt.c_str(), w - 4);
        wattroff(wiz, A_BOLD);

        if (step == 0) {
            if (has_colors_) wattron(wiz, COLOR_PAIR(CP_MENU) | A_BOLD);
            else wattron(wiz, A_REVERSE | A_BOLD);
            mvwhline(wiz, 2, 1, ' ', w - 2);
            mvwaddnstr(wiz, 2, 2, "#  Driver          Description", w - 4);
            if (has_colors_) wattroff(wiz, COLOR_PAIR(CP_MENU) | A_BOLD);
            else wattroff(wiz, A_REVERSE | A_BOLD);
            for (int i = 0; i < 5; ++i) {
                bool hi = (i == drv);
                if (hi) wattron(wiz, (has_colors_ ? COLOR_PAIR(CP_MENU_SEL) : A_REVERSE) | A_BOLD);
                mvwhline(wiz, 3 + i, 1, ' ', w - 2);
                mvwprintw(wiz, 3 + i, 2, "%d. %-14s %-*s",
                          i + 1, NC_IFACE_DRIVERS[i].type,
                          std::max(1, w - 21), clip(NC_IFACE_DRIVERS[i].desc, std::max(1, w - 21)).c_str());
                if (hi) wattroff(wiz, (has_colors_ ? COLOR_PAIR(CP_MENU_SEL) : A_REVERSE) | A_BOLD);
            }
        } else if (step == 1) {
            mvwprintw(wiz, 3, 3, "Driver       : %s", NC_IFACE_DRIVERS[drv].type);
            auto draw_f = [&](int row, int idx, const char* lbl, const std::string& val) {
                bool hi = (focus == idx);
                mvwprintw(wiz, row, 3, "%-13s: ", lbl);
                if (hi) wattron(wiz, (has_colors_ ? COLOR_PAIR(CP_MENU_SEL) : A_REVERSE) | A_BOLD);
                mvwprintw(wiz, row, 18, " %-*s ", std::max(10, w - 23),
                          clip(val, std::max(10, w - 23)).c_str());
                if (hi) wattroff(wiz, (has_colors_ ? COLOR_PAIR(CP_MENU_SEL) : A_REVERSE) | A_BOLD);
            };
            draw_f(5, 0, "Interface ID", f_id);
            draw_f(7, 1, "Description", f_desc);
        } else if (step == 2) {
            mvwprintw(wiz, 2, 3, "Interface    : %s (%s)", f_id.c_str(), NC_IFACE_DRIVERS[drv].type);
            auto draw_f = [&](int row, int idx, const char* lbl, const std::string& val) {
                bool hi = (focus == idx);
                mvwprintw(wiz, row, 3, "%-16s: ", lbl);
                if (hi) wattron(wiz, (has_colors_ ? COLOR_PAIR(CP_MENU_SEL) : A_REVERSE) | A_BOLD);
                mvwprintw(wiz, row, 21, " %-*s ", std::max(10, w - 26),
                          clip(val, std::max(10, w - 26)).c_str());
                if (hi) wattroff(wiz, (has_colors_ ? COLOR_PAIR(CP_MENU_SEL) : A_REVERSE) | A_BOLD);
            };
            if (drv == 0) {
                draw_f(4, 0, "Bind Host / DMR", f_host);
                draw_f(5, 1, "UDP Port", f_port);
                draw_f(6, 2, "Netmask (opt)", f_netmask);
                draw_f(7, 3, "Peer (opt)", f_peer);
                draw_f(8, 4, "Allow Inbound", f_in ? "[ON]" : "[OFF]");
                draw_f(9, 5, "Allow Outbound", f_out ? "[ON]" : "[OFF]");
                draw_f(10, 6, "Same-Iface Fwd", f_same ? "[ON]" : "[OFF]");
                draw_f(11, 7, "Learned Policy", std::string("< ") + f_lpol + " >");
            } else if (drv == 1) {
                draw_f(4, 0, "Bind Host / DMR", f_host);
                draw_f(5, 1, "Netmask (opt)", f_netmask);
                draw_f(6, 2, "Peer (opt)", f_peer);
                draw_f(7, 3, "Allow Inbound", f_in ? "[ON]" : "[OFF]");
                draw_f(8, 4, "Allow Outbound", f_out ? "[ON]" : "[OFF]");
                draw_f(9, 5, "Same-Iface Fwd", f_same ? "[ON]" : "[OFF]");
                draw_f(10, 6, "Learned Policy", std::string("< ") + f_lpol + " >");
            } else if (drv == 2) {
                draw_f(4, 0, "Serial Device", f_host);
                draw_f(5, 1, "Baud Rate", f_port);
                draw_f(6, 2, "KISS Port", f_kport);
                draw_f(7, 3, "Flow Control", std::string("< ") + f_flow + " >");
                draw_f(8, 4, "Allow Inbound", f_in ? "[ON]" : "[OFF]");
                draw_f(9, 5, "Allow Outbound", f_out ? "[ON]" : "[OFF]");
                draw_f(10, 6, "Same-Iface Fwd", f_same ? "[ON]" : "[OFF]");
                draw_f(11, 7, "Learned Policy", std::string("< ") + f_lpol + " >");
            } else if (drv == 3) {
                draw_f(4, 0, "Mode (Space)", f_mode);
                draw_f(5, 1, "Host / IP", f_host);
                draw_f(6, 2, "TCP Port", f_port);
                draw_f(7, 3, "KISS Port", f_kport);
                draw_f(8, 4, "Allow Inbound", f_in ? "[ON]" : "[OFF]");
                draw_f(9, 5, "Allow Outbound", f_out ? "[ON]" : "[OFF]");
                draw_f(10, 6, "Same-Iface Fwd", f_same ? "[ON]" : "[OFF]");
                draw_f(11, 7, "Learned Policy", std::string("< ") + f_lpol + " >");
            } else {
                draw_f(4, 0, "Bind Host/IP", f_host);
                draw_f(5, 1, "TCP Port", f_port);
                draw_f(6, 2, "Allow Inbound", f_in ? "[ON]" : "[OFF]");
                mvwprintw(wiz, 7, 3, "%-16s: [OFF] (disabled for telnet)", "Allow Outbound");
                mvwprintw(wiz, 8, 3, "%-16s: [OFF] (disabled for telnet)", "Same-Iface Fwd");
            }
        } else {
            mvwprintw(wiz, 3, 3, "Driver       : %s", NC_IFACE_DRIVERS[drv].type);
            mvwprintw(wiz, 4, 3, "Interface ID : %s", f_id.c_str());
            mvwprintw(wiz, 5, 3, "Description  : %s", f_desc.empty() ? "(none)" : clip(f_desc, w - 20).c_str());
            if (drv == 2) {
                mvwprintw(wiz, 6, 3, "Serial Device: %s", clip(f_host, w - 20).c_str());
                mvwprintw(wiz, 7, 3, "Baud / Flow  : %s bps / %s (KISS port %s)", f_port.c_str(), f_flow.c_str(), f_kport.c_str());
            } else if (drv == 3) {
                mvwprintw(wiz, 6, 3, "Endpoint     : %s %s:%s", f_mode.c_str(), f_host.c_str(), f_port.c_str());
                mvwprintw(wiz, 7, 3, "KISS Port    : %s", f_kport.c_str());
            } else {
                mvwprintw(wiz, 6, 3, "Bind Host/IP : %s%s", f_host.c_str(),
                          f_netmask.empty() ? "" : (std::string(" / ") + f_netmask).c_str());
                if (drv != 1) mvwprintw(wiz, 7, 3, "Port         : %s", f_port.c_str());
                if (drv == 0 || drv == 1) {
                    mvwprintw(wiz, 8, 3, "Static Peer  : %s", f_peer.empty() ? "(auto-learn)" : clip(f_peer, w - 20).c_str());
                }
            }
            mvwprintw(wiz, 9, 3, "Policy       : In=%s  Out=%s  SameIf=%s  Learn=%s",
                      f_in ? "ON" : "OFF",
                      (drv == 4) ? "OFF(locked)" : (f_out ? "ON" : "OFF"),
                      (drv == 4) ? "OFF" : (f_same ? "ON" : "OFF"),
                      (drv == 4) ? "n/a" : f_lpol.c_str());
            wattron(wiz, A_BOLD);
            mvwaddnstr(wiz, 11, 3, "Select Finish to add this interface to Settings draft.", w - 6);
            wattroff(wiz, A_BOLD);
        }

        if (!err_msg.empty()) {
            if (has_colors_) wattron(wiz, COLOR_PAIR(CP_DANGER) | A_BOLD);
            else wattron(wiz, A_BOLD);
            mvwaddnstr(wiz, h - 4, 2, clip(err_msg, w - 4).c_str(), w - 4);
            if (has_colors_) wattroff(wiz, COLOR_PAIR(CP_DANGER) | A_BOLD);
            else wattroff(wiz, A_BOLD);
        }

        if (has_colors_) wattron(wiz, COLOR_PAIR(CP_BORDER));
        mvwhline(wiz, h - 3, 1, ACS_HLINE, w - 2);
        if (has_colors_) wattroff(wiz, COLOR_PAIR(CP_BORDER));

        int fcnt = field_count_for_step();
        bool on_bar = (step == 0 || step == 3 || focus == fcnt);
        NcursesTuiCtx wctx{wiz, has_colors_};
        OykTuiBackend wb = make_ncurses_tui_backend(&wctx);
        const OykTuiButton wbtns[3] = {
            { "< Back", step > 0 ? 1 : 0 },
            { (step == 3) ? "Finish" : "Next >", 1 },
            { "Cancel", 1 }
        };
        oyk_tui_draw_button_row(&wb, h - 2, 2, w - 4, wbtns, 3,
                                on_bar ? btn : -1, (step > 0) ? "Ctrl+B:Back" : "1-5:Driver");

        curs_set((active_text_field(focus) != nullptr) ? 1 : 0);
        shadow.noutrefresh();
        wnoutrefresh(wiz);
        doupdate();

        int ch = wgetch(wiz);
        if (ch == ERR) continue;
        if (ch == KEY_MOUSE) {
            MEVENT mev{};
            if (getmouse(&mev) == OK) {
                if (mev.bstate & (BUTTON3_CLICKED | BUTTON3_PRESSED)) { committed = false; break; }
                if ((mev.bstate & (BUTTON1_CLICKED | BUTTON1_PRESSED)) && hit_modal_close_btn(wiz, mev)) {
                    committed = false;
                    break;
                }
            }
            continue;
        }
        if (ch == 27) {
            committed = false;
            break;
        }
        if (ch == 2 || ch == KEY_PPAGE || ch == KEY_F(3)) { // Ctrl+B / PgUp / F3 -> Back
            if (step > 0) {
                --step;
                focus = 0;
                btn = 1;
                err_msg.clear();
            }
            continue;
        }

        if (step == 0) {
            if (ch == KEY_UP) drv = (drv + 4) % 5;
            else if (ch == KEY_DOWN) drv = (drv + 1) % 5;
            else if (ch == KEY_HOME) drv = 0;
            else if (ch == KEY_END) drv = 4;
            else if (ch >= '1' && ch <= '5') drv = ch - '1';
            else if (ch == KEY_LEFT || ch == KEY_RIGHT || ch == '\t') btn = (btn == 1) ? 2 : 1;
            else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) {
                if (btn == 2) { committed = false; break; }
                validate_and_advance();
            }
            continue;
        }

        if (step == 3) {
            if (ch == KEY_LEFT || ch == KEY_BTAB) btn = (btn + 2) % 3;
            else if (ch == KEY_RIGHT || ch == '\t') btn = (btn + 1) % 3;
            else if (ch == 'b' || ch == 'B') {
                step = 2;
                focus = 0;
                btn = 1;
                err_msg.clear();
            } else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER || ch == ' ') {
                if (btn == 0) {
                    step = 2;
                    focus = 0;
                    btn = 1;
                    err_msg.clear();
                } else if (btn == 2) {
                    committed = false;
                    break;
                } else {
                    validate_and_advance();
                }
            }
            continue;
        }

        // Steps 1 & 2 (fields + button bar)
        if (ch == KEY_UP || ch == KEY_BTAB) {
            focus = (focus + fcnt) % (fcnt + 1);
            continue;
        }
        if (ch == KEY_DOWN || ch == '\t') {
            focus = (focus + 1) % (fcnt + 1);
            continue;
        }
        if (focus == fcnt) {
            if (ch == KEY_LEFT) btn = (btn + 2) % 3;
            else if (ch == KEY_RIGHT) btn = (btn + 1) % 3;
            else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER || ch == ' ') {
                if (btn == 0) {
                    --step;
                    focus = 0;
                    btn = 1;
                    err_msg.clear();
                } else if (btn == 2) {
                    committed = false;
                    break;
                } else {
                    validate_and_advance();
                }
            }
            continue;
        }

        if (step == 2 && drv == 3 && focus == 0) {
            if (ch == ' ' || ch == KEY_LEFT || ch == KEY_RIGHT) {
                f_mode = (f_mode == "client") ? "server" : "client";
            } else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) {
                validate_and_advance();
            }
            continue;
        }
        if (step == 2 && drv == 2 && focus == 3) {
            if (ch == ' ' || ch == KEY_LEFT || ch == KEY_RIGHT) {
                f_flow = nc_cycle_flow_control(f_flow, (ch == KEY_LEFT) ? -1 : 1);
            } else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) {
                validate_and_advance();
            }
            continue;
        }
        if (is_toggle_field(focus)) {
            if (ch == ' ' || ch == KEY_LEFT || ch == KEY_RIGHT) {
                int rel = focus - ((drv == 0 || drv == 3 || drv == 2) ? 4 : ((drv == 1) ? 3 : 2));
                if (rel == 0) f_in = !f_in;
                else if (rel == 1 && drv != 4) f_out = !f_out;
                else if (rel == 2 && drv != 4) f_same = !f_same;
                else if (rel == 3 && drv != 4) f_lpol = nc_cycle_learned_policy(f_lpol, (ch == KEY_LEFT) ? -1 : 1);
            } else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) {
                validate_and_advance();
            }
            continue;
        }

        std::string* fld = active_text_field(focus);
        if (fld) {
            std::size_t cap = (step == 1 && focus == 0) ? 15 : 48;
            if (ch == KEY_BACKSPACE || ch == 127 || ch == 8) {
                if (!fld->empty()) fld->pop_back();
                err_msg.clear();
            } else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) {
                validate_and_advance();
            } else if (ch >= 32 && ch < 127 && fld->size() < cap) {
                fld->push_back(static_cast<char>(ch));
                err_msg.clear();
            }
        }
    }

    curs_set(0);
    delwin(wiz);
    return committed;
}

bool NcursesUI::modal_edit_interface(const std::vector<radio::RadioInterfaceConfig>& existing,
                                     int edit_idx,
                                     radio::RadioInterfaceConfig& out_iface) {
    if (edit_idx < 0 || static_cast<std::size_t>(edit_idx) >= existing.size()) {
        return false;
    }

    int rows = 0, cols = 0;
    getmaxyx(stdscr, rows, cols);
    int w = std::min(68, cols - 4);
    int h = std::min(20, std::max(18, rows - 2));
    int y = std::max(1, (rows - h) / 2);
    int x = std::max(1, (cols - w) / 2);

    WINDOW* dlg = newwin(h, w, y, x);
    if (!dlg) return false;
    NcursesShadow shadow(y, x, h, w, has_colors_);
    keypad(dlg, TRUE);
    wtimeout(dlg, 200);

    const radio::RadioInterfaceConfig& src = existing[static_cast<std::size_t>(edit_idx)];
    auto get_p = [&](const char* k, const char* fallback) -> std::string {
        auto it = src.params.find(k);
        return (it != src.params.end() && !it->second.empty()) ? it->second : fallback;
    };

    int drv = 0;
    for (int i = 0; i < 5; ++i) {
        if (nc_ci_eq(src.type, NC_IFACE_DRIVERS[i].type)) { drv = i; break; }
    }
    std::string f_id = src.id;
    std::string f_desc = src.description;
    std::string f_mode = "client";
    std::string f_kport = "0";
    std::string f_netmask = get_p("netmask", "");
    std::string f_lpol = get_p("learned_peer_policy", "inherit");
    std::string f_flow = get_p("flow", "hardware");
    bool f_in = src.allow_inbound;
    bool f_out = (drv == 4) ? false : src.allow_outbound;
    bool f_same = (drv == 4) ? false : src.allow_same_interface;
    std::string f_host, f_port, f_peer;
    if (drv == 2) {
        f_host = get_p("device", "/dev/ttyUSB0");
        f_port = get_p("baud", "9600");
        f_kport = get_p("kiss_port", "0");
    } else if (drv == 3) {
        f_mode = get_p("mode", "client");
        f_host = get_p("host", "127.0.0.1");
        f_port = get_p("port", "8001");
        f_kport = get_p("kiss_port", "0");
    } else {
        f_host = get_p("bind_host", "0.0.0.0");
        if (drv == 0) f_port = get_p("bind_port", "10093");
        else if (drv == 4) f_port = get_p("bind_port", "8010");
        else f_port = "0";
        if (!src.peers.empty() && (drv == 0 || drv == 1)) f_peer = src.peers[0];
    }

    int focus = 0;
    int btn = 0; // 0=Save, 1=Cancel
    std::string err_msg;
    bool committed = false;

    auto field_count = [&]() -> int {
        if (drv == 0 || drv == 3 || drv == 2) return 11;
        if (drv == 1) return 10;
        return 6; // telnet: 0..4 + Allow Inbound(5)
    };

    auto active_text_field = [&](int fidx) -> std::string* {
        if (fidx == 0) return nullptr;
        if (fidx == 1) return &f_id;
        if (fidx == 2) return &f_desc;
        if (drv == 0) {
            if (fidx == 3) return &f_host;
            if (fidx == 4) return &f_port;
            if (fidx == 5) return &f_netmask;
            if (fidx == 6) return &f_peer;
            return nullptr;
        }
        if (drv == 1) {
            if (fidx == 3) return &f_host;
            if (fidx == 4) return &f_netmask;
            if (fidx == 5) return &f_peer;
            return nullptr;
        }
        if (drv == 2) {
            if (fidx == 3) return &f_host;
            if (fidx == 4) return &f_port;
            if (fidx == 5) return &f_kport;
            return nullptr;
        }
        if (drv == 3) {
            if (fidx == 4) return &f_host;
            if (fidx == 5) return &f_port;
            if (fidx == 6) return &f_kport;
            return nullptr;
        }
        if (fidx == 3) return &f_host;
        if (fidx == 4) return &f_port;
        return nullptr;
    };

    auto validate_and_save = [&]() {
        err_msg.clear();
        if (f_id.empty()) {
            err_msg = "Interface ID cannot be empty.";
            focus = 1;
            return;
        }
        for (std::size_t i = 0; i < existing.size(); ++i) {
            if (i == static_cast<std::size_t>(edit_idx)) continue;
            if (nc_ci_eq(existing[i].id, f_id)) {
                err_msg = "Duplicate interface ID: " + f_id;
                focus = 1;
                return;
            }
        }
        if (f_host.empty()) {
            err_msg = (drv == 2) ? "Serial device cannot be empty." : "Host cannot be empty.";
            focus = (drv == 3) ? 4 : 3;
            return;
        }
        if (drv != 1 && f_port.empty()) {
            err_msg = (drv == 2) ? "Baud rate cannot be empty." : "Port cannot be empty.";
            focus = (drv == 3) ? 5 : 4;
            return;
        }
        if ((drv == 0 || drv == 1) && radio::is_all_ascii_digits(f_host)) {
            uint32_t did = 0;
            if (!radio::parse_dmr_id(f_host, did)) {
                err_msg = "Invalid DMR ID (allowed 1..16777214).";
                focus = 3;
                return;
            }
        }
        if ((drv == 0 || drv == 1) && !f_netmask.empty() && !nc_is_valid_ipv4(f_netmask)) {
            err_msg = "Invalid IPv4 netmask (e.g. 255.0.0.0).";
            focus = (drv == 0) ? 5 : 4;
            return;
        }
        nc_build_iface_config(drv, f_id, f_desc, f_host, f_port, f_mode, f_kport,
                              f_netmask, f_peer, f_in, f_out, f_same, f_lpol, f_flow, &src, out_iface);
        committed = true;
    };

    while (!committed) {
        if (external_stop_flag_ && external_stop_flag_->load()) {
            committed = false;
            break;
        }

        werase(dlg);
        draw_modal_frame(dlg, h, w, "Edit Interface", has_colors_, CP_BORDER);

        wattron(dlg, A_BOLD);
        mvwaddnstr(dlg, 1, 2, "Edit interface settings and select Save to update draft:", w - 4);
        wattroff(dlg, A_BOLD);

        auto draw_row = [&](int row, int idx, const char* lbl, const std::string& val) {
            bool hi = (focus == idx);
            mvwprintw(dlg, row, 3, "%-16s: ", lbl);
            if (hi) wattron(dlg, (has_colors_ ? COLOR_PAIR(CP_MENU_SEL) : A_REVERSE) | A_BOLD);
            mvwprintw(dlg, row, 21, " %-*s ", std::max(10, w - 26),
                      clip(val, std::max(10, w - 26)).c_str());
            if (hi) wattroff(dlg, (has_colors_ ? COLOR_PAIR(CP_MENU_SEL) : A_REVERSE) | A_BOLD);
        };

        draw_row(3, 0, "Driver (Lt/Rt)", std::string("< ") + NC_IFACE_DRIVERS[drv].type + " >");
        draw_row(4, 1, "Interface ID", f_id);
        draw_row(5, 2, "Description", f_desc);
        if (drv == 0) {
            draw_row(6, 3, "Bind Host / DMR", f_host);
            draw_row(7, 4, "UDP Port", f_port);
            draw_row(8, 5, "Netmask (opt)", f_netmask);
            draw_row(9, 6, "Peer (opt)", f_peer);
            draw_row(10, 7, "Allow Inbound", f_in ? "[ON]" : "[OFF]");
            draw_row(11, 8, "Allow Outbound", f_out ? "[ON]" : "[OFF]");
            draw_row(12, 9, "Same-Iface Fwd", f_same ? "[ON]" : "[OFF]");
            draw_row(13, 10, "Learned Policy", std::string("< ") + f_lpol + " >");
        } else if (drv == 1) {
            draw_row(6, 3, "Bind Host / DMR", f_host);
            draw_row(7, 4, "Netmask (opt)", f_netmask);
            draw_row(8, 5, "Peer (opt)", f_peer);
            draw_row(9, 6, "Allow Inbound", f_in ? "[ON]" : "[OFF]");
            draw_row(10, 7, "Allow Outbound", f_out ? "[ON]" : "[OFF]");
            draw_row(11, 8, "Same-Iface Fwd", f_same ? "[ON]" : "[OFF]");
            draw_row(12, 9, "Learned Policy", std::string("< ") + f_lpol + " >");
        } else if (drv == 2) {
            draw_row(6, 3, "Serial Device", f_host);
            draw_row(7, 4, "Baud Rate", f_port);
            draw_row(8, 5, "KISS Port", f_kport);
            draw_row(9, 6, "Flow Control", std::string("< ") + f_flow + " >");
            draw_row(10, 7, "Allow Inbound", f_in ? "[ON]" : "[OFF]");
            draw_row(11, 8, "Allow Outbound", f_out ? "[ON]" : "[OFF]");
            draw_row(12, 9, "Same-Iface Fwd", f_same ? "[ON]" : "[OFF]");
            draw_row(13, 10, "Learned Policy", std::string("< ") + f_lpol + " >");
        } else if (drv == 3) {
            draw_row(6, 3, "Mode (Lt/Rt/Sp)", std::string("< ") + f_mode + " >");
            draw_row(7, 4, "Host / IP", f_host);
            draw_row(8, 5, "TCP Port", f_port);
            draw_row(9, 6, "KISS Port", f_kport);
            draw_row(10, 7, "Allow Inbound", f_in ? "[ON]" : "[OFF]");
            draw_row(11, 8, "Allow Outbound", f_out ? "[ON]" : "[OFF]");
            draw_row(12, 9, "Same-Iface Fwd", f_same ? "[ON]" : "[OFF]");
            draw_row(13, 10, "Learned Policy", std::string("< ") + f_lpol + " >");
        } else {
            draw_row(6, 3, "Bind Host/IP", f_host);
            draw_row(7, 4, "TCP Port", f_port);
            draw_row(8, 5, "Allow Inbound", f_in ? "[ON]" : "[OFF]");
            mvwprintw(dlg, 9, 3, "%-16s: [OFF] (disabled for telnet)", "Allow Outbound");
            mvwprintw(dlg, 10, 3, "%-16s: [OFF] (disabled for telnet)", "Same-Iface Fwd");
        }

        if (!err_msg.empty()) {
            if (has_colors_) wattron(dlg, COLOR_PAIR(CP_DANGER) | A_BOLD);
            else wattron(dlg, A_BOLD);
            mvwaddnstr(dlg, h - 4, 2, clip(err_msg, w - 4).c_str(), w - 4);
            if (has_colors_) wattroff(dlg, COLOR_PAIR(CP_DANGER) | A_BOLD);
            else wattroff(dlg, A_BOLD);
        }

        if (has_colors_) wattron(dlg, COLOR_PAIR(CP_BORDER));
        mvwhline(dlg, h - 3, 1, ACS_HLINE, w - 2);
        if (has_colors_) wattroff(dlg, COLOR_PAIR(CP_BORDER));

        int fcnt = field_count();
        bool on_bar = (focus == fcnt);
        NcursesTuiCtx ectx{dlg, has_colors_};
        OykTuiBackend eb = make_ncurses_tui_backend(&ectx);
        const OykTuiButton ebtns[2] = { { "Save", 1 }, { "Cancel", 1 } };
        oyk_tui_draw_button_row(&eb, h - 2, 2, w - 4, ebtns, 2,
                                on_bar ? btn : -1, "Up/Dn:Field  Enter:Save  Esc:Cancel");

        curs_set((focus < fcnt && active_text_field(focus) != nullptr) ? 1 : 0);
        shadow.noutrefresh();
        wnoutrefresh(dlg);
        doupdate();

        int ch = wgetch(dlg);
        if (ch == ERR) continue;
        if (ch == KEY_MOUSE) {
            MEVENT mev{};
            if (getmouse(&mev) == OK) {
                if (mev.bstate & (BUTTON3_CLICKED | BUTTON3_PRESSED)) { committed = false; break; }
                if ((mev.bstate & (BUTTON1_CLICKED | BUTTON1_PRESSED)) && hit_modal_close_btn(dlg, mev)) {
                    committed = false;
                    break;
                }
            }
            continue;
        }
        if (ch == 27) {
            committed = false;
            break;
        }
        if (ch == KEY_UP || ch == KEY_BTAB) {
            focus = (focus + fcnt) % (fcnt + 1);
            continue;
        }
        if (ch == KEY_DOWN || ch == '\t') {
            focus = (focus + 1) % (fcnt + 1);
            continue;
        }
        if (focus == fcnt) {
            if (ch == KEY_LEFT || ch == KEY_RIGHT) btn = (btn == 0) ? 1 : 0;
            else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER || ch == ' ') {
                if (btn == 1) {
                    committed = false;
                    break;
                }
                validate_and_save();
            }
            continue;
        }
        if (focus == 0) {
            if (ch == KEY_LEFT) {
                drv = (drv + 4) % 5;
                nc_apply_driver_defaults(drv, f_host, f_port, f_mode, f_kport, f_netmask, f_peer, f_in, f_out, f_same, f_lpol);
                err_msg.clear();
            } else if (ch == KEY_RIGHT || ch == ' ') {
                drv = (drv + 1) % 5;
                nc_apply_driver_defaults(drv, f_host, f_port, f_mode, f_kport, f_netmask, f_peer, f_in, f_out, f_same, f_lpol);
                err_msg.clear();
            } else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) {
                validate_and_save();
            }
            continue;
        }
        if (drv == 3 && focus == 3) {
            if (ch == KEY_LEFT || ch == KEY_RIGHT || ch == ' ') {
                f_mode = (f_mode == "client") ? "server" : "client";
            } else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) {
                validate_and_save();
            }
            continue;
        }
        if (drv == 2 && focus == 6) {
            if (ch == KEY_LEFT || ch == KEY_RIGHT || ch == ' ') {
                f_flow = nc_cycle_flow_control(f_flow, (ch == KEY_LEFT) ? -1 : 1);
            } else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) {
                validate_and_save();
            }
            continue;
        }
        {
            int toggle_base = (drv == 0 || drv == 3 || drv == 2) ? 7 : ((drv == 1) ? 6 : 5);
            if (focus >= toggle_base && focus < fcnt) {
                if (ch == ' ' || ch == KEY_LEFT || ch == KEY_RIGHT) {
                    int rel = focus - toggle_base;
                    if (rel == 0) f_in = !f_in;
                    else if (rel == 1 && drv != 4) f_out = !f_out;
                    else if (rel == 2 && drv != 4) f_same = !f_same;
                    else if (rel == 3 && drv != 4) f_lpol = nc_cycle_learned_policy(f_lpol, (ch == KEY_LEFT) ? -1 : 1);
                } else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) {
                    validate_and_save();
                }
                continue;
            }
        }
        std::string* fld = active_text_field(focus);
        if (fld) {
            std::size_t cap = (focus == 1) ? 15 : 48;
            if (ch == KEY_BACKSPACE || ch == 127 || ch == 8) {
                if (!fld->empty()) fld->pop_back();
                err_msg.clear();
            } else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) {
                validate_and_save();
            } else if (ch >= 32 && ch < 127 && fld->size() < cap) {
                fld->push_back(static_cast<char>(ch));
                err_msg.clear();
            }
        }
    }

    curs_set(0);
    delwin(dlg);
    return committed;
}

bool NcursesUI::modal_edit_peer(const std::vector<radio::PeerConfig>& existing,
                                const std::vector<radio::RadioInterfaceConfig>& ifaces,
                                int edit_idx,
                                radio::PeerConfig& io_peer) {
    int rows = 0, cols = 0;
    getmaxyx(stdscr, rows, cols);
    const int w = std::min(68, cols - 4);
    const int h = 16;
    if (w < 50 || rows < h + 2) return false;
    const int y = std::max(1, (rows - h) / 2);
    const int x = std::max(1, (cols - w) / 2);

    WINDOW* dlg = newwin(h, w, y, x);
    if (!dlg) return false;
    NcursesShadow shadow(y, x, h, w, has_colors_);
    keypad(dlg, TRUE);
    wtimeout(dlg, 200);

    std::vector<std::string> valid_ifaces;
    for (const auto& ic : ifaces) {
        if (ic.type != "telnet" && ic.type != "local") {
            valid_ifaces.push_back(ic.id);
        }
    }

    std::string f_id = io_peer.id;
    std::string f_call = io_peer.callsign;
    std::string f_desc = io_peer.description;
    std::string f_iface = io_peer.interface_id;
    if (f_iface.empty() && !valid_ifaces.empty()) f_iface = valid_ifaces[0];
    std::string f_host = io_peer.host;
    std::string f_port = (io_peer.port > 0) ? std::to_string(io_peer.port) : "";
    bool f_in = io_peer.allow_inbound;
    bool f_out = io_peer.allow_outbound;
    bool id_custom = (edit_idx >= 0) || !f_id.empty();

    int focus = 1; // Callsign first when adding
    if (edit_idx >= 0) focus = 0;
    int btn = 0;
    bool committed = false;
    std::string err_msg;

    auto validate_and_save = [&]() {
        if (f_call.empty()) {
            err_msg = "Callsign cannot be empty.";
            return;
        }
        auto parsed = ax25::Callsign::parse(f_call);
        if (!parsed) {
            err_msg = "Invalid AX.25 callsign '" + f_call + "'.";
            return;
        }
        if (f_id.empty()) {
            f_id = node::derive_default_peer_id(existing, parsed->str());
        }
        for (std::size_t i = 0; i < existing.size(); ++i) {
            if (static_cast<int>(i) == edit_idx) continue;
            if (nc_ci_eq(existing[i].id, f_id)) {
                err_msg = "Peer ID '" + f_id + "' already exists.";
                return;
            }
        }
        uint16_t pnum = 0;
        if (!f_port.empty()) {
            try {
                int pv = std::stoi(f_port);
                if (pv < 0 || pv > 65535) {
                    err_msg = "Port must be 0..65535.";
                    return;
                }
                pnum = static_cast<uint16_t>(pv);
            } catch (...) {
                err_msg = "Invalid port number.";
                return;
            }
        }
        if (!f_host.empty() && radio::is_all_ascii_digits(f_host)) {
            uint32_t did = 0;
            if (!radio::parse_dmr_id(f_host, did)) {
                err_msg = "Invalid DMR ID (allowed 1..16777214).";
                focus = 4;
                return;
            }
        }
        io_peer.id = f_id;
        io_peer.callsign = parsed->str();
        io_peer.description = f_desc;
        io_peer.interface_id = f_iface;
        io_peer.host = f_host;
        io_peer.port = pnum;
        io_peer.allow_inbound = f_in;
        io_peer.allow_outbound = f_out;
        io_peer.auto_learned = false;
        committed = true;
    };

    static const char* LABELS[8] = {
        "Peer ID",
        "Callsign",
        "Description",
        "Interface",
        "Host / DMR ID",
        "Port (0=default)",
        "Allow Inbound",
        "Allow Outbound"
    };

    while (!committed) {
        if (external_stop_flag_ && external_stop_flag_->load()) break;

        werase(dlg);
        draw_modal_frame(dlg, h, w, (edit_idx >= 0) ? "Edit Peer" : "Add Peer", has_colors_, CP_BORDER);

        auto val_for = [&](int r) -> std::string {
            switch (r) {
                case 0: return f_id;
                case 1: return f_call;
                case 2: return f_desc;
                case 3: return f_iface.empty() ? "(any)" : ("< " + f_iface + " >");
                case 4: return f_host;
                case 5: return f_port.empty() ? "(default)" : f_port;
                case 6: return f_in ? "[ON]" : "[OFF]";
                case 7: return f_out ? "[ON]" : "[OFF]";
                default: return "";
            }
        };

        for (int r = 0; r < 8; ++r) {
            std::ostringstream row;
            row << std::left << std::setw(18) << LABELS[r] << ": " << val_for(r);
            if (focus == r) wattron(dlg, A_REVERSE | A_BOLD);
            mvwaddnstr(dlg, 2 + r, 2, clip(row.str(), w - 4).c_str(), w - 4);
            if (focus == r) wattroff(dlg, A_REVERSE | A_BOLD);
        }

        if (has_colors_) wattron(dlg, COLOR_PAIR(CP_WARN));
        mvwaddnstr(dlg, 11, 2, clip(err_msg, w - 4).c_str(), w - 4);
        if (has_colors_) wattroff(dlg, COLOR_PAIR(CP_WARN));

        NcursesTuiCtx pctx{dlg, has_colors_};
        OykTuiBackend pb = make_ncurses_tui_backend(&pctx);
        const OykTuiButton pbtns[2] = { { "Save", 1 }, { "Cancel", 1 } };
        oyk_tui_draw_button_row(&pb, 12, 2, w - 4, pbtns, 2, (focus == 8) ? btn : -1, "");

        if (has_colors_) wattron(dlg, COLOR_PAIR(CP_MENU));
        mvwhline(dlg, h - 1, 1, ' ', w - 2);
        mvwaddnstr(dlg, h - 1, 2, "Up/Down/Tab:Field  Left/Right/Space:Toggle  Enter:Save  Esc:Cancel", w - 4);
        if (has_colors_) wattroff(dlg, COLOR_PAIR(CP_MENU));
        curs_set((focus == 0 || focus == 1 || focus == 2 || focus == 4 || focus == 5) ? 1 : 0);
        shadow.noutrefresh();
        wnoutrefresh(dlg);
        doupdate();

        int ch = wgetch(dlg);
        if (ch == ERR) continue;
        if (ch == KEY_MOUSE) {
            MEVENT mev{};
            if (getmouse(&mev) == OK) {
                if (mev.bstate & (BUTTON3_CLICKED | BUTTON3_PRESSED)) { committed = false; break; }
                if ((mev.bstate & (BUTTON1_CLICKED | BUTTON1_PRESSED)) && hit_modal_close_btn(dlg, mev)) {
                    committed = false;
                    break;
                }
            }
            continue;
        }
        if (ch == 27) { committed = false; break; }
        if (ch == KEY_UP || ch == KEY_BTAB) { focus = (focus + 8) % 9; continue; }
        if (ch == KEY_DOWN || ch == '\t') { focus = (focus + 1) % 9; continue; }

        if (focus == 8) {
            if (ch == KEY_LEFT || ch == KEY_RIGHT) btn = 1 - btn;
            else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER || ch == ' ') {
                if (btn == 1) { committed = false; break; }
                validate_and_save();
            }
            continue;
        }
        if (focus == 3) {
            if (!valid_ifaces.empty() && (ch == KEY_LEFT || ch == KEY_RIGHT || ch == ' ')) {
                int idx = 0;
                for (std::size_t i = 0; i < valid_ifaces.size(); ++i) {
                    if (valid_ifaces[i] == f_iface) { idx = static_cast<int>(i); break; }
                }
                idx = (ch == KEY_LEFT) ? (idx + static_cast<int>(valid_ifaces.size()) - 1) % static_cast<int>(valid_ifaces.size())
                                       : (idx + 1) % static_cast<int>(valid_ifaces.size());
                f_iface = valid_ifaces[static_cast<std::size_t>(idx)];
            } else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) {
                validate_and_save();
            }
            continue;
        }
        if (focus == 6 || focus == 7) {
            if (ch == ' ' || ch == KEY_LEFT || ch == KEY_RIGHT) {
                if (focus == 6) f_in = !f_in;
                else f_out = !f_out;
            } else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) {
                validate_and_save();
            }
            continue;
        }

        std::string* fld = (focus == 0) ? &f_id
                         : (focus == 1) ? &f_call
                         : (focus == 2) ? &f_desc
                         : (focus == 4) ? &f_host
                                        : &f_port;
        std::size_t cap = (focus == 0 || focus == 1) ? 16 : ((focus == 5) ? 5 : 48);
        if (ch == KEY_BACKSPACE || ch == 127 || ch == 8) {
            if (!fld->empty()) fld->pop_back();
            if (focus == 0) id_custom = !f_id.empty();
            if (focus == 1 && !id_custom) {
                f_id = f_call.empty() ? std::string() : node::derive_default_peer_id(existing, f_call);
            }
            err_msg.clear();
        } else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) {
            validate_and_save();
        } else if (ch >= 32 && ch < 127 && fld->size() < cap) {
            fld->push_back(static_cast<char>(ch));
            if (focus == 0) id_custom = true;
            if (focus == 1 && !id_custom) {
                f_id = node::derive_default_peer_id(existing, f_call);
            }
            err_msg.clear();
        }
    }

    curs_set(0);
    delwin(dlg);
    return committed;
}

bool NcursesUI::modal_confirm_exit() {
    const std::size_t auto_cnt = engine_.auto_learned_peer_count();
    if (auto_cnt > 0) {
        int rows = 0, cols = 0;
        getmaxyx(stdscr, rows, cols);
        int w = std::min(72, cols - 4);
        int h = 11;
        int y = std::max(1, (rows - h) / 2);
        int x = std::max(1, (cols - w) / 2);

        WINDOW* win = newwin(h, w, y, x);
        if (!win) return false;
        NcursesShadow shadow(y, x, h, w, has_colors_);
        keypad(win, TRUE);
        wtimeout(win, 200);

        enum class AutoExitAct { Cancel, SaveExit, DiscardExit, Review };
        AutoExitAct act = AutoExitAct::Cancel;
        int focus = 2; // Default [ Review Peers ]
        static const OykTuiButton kExitBtns[4] = {
            { "Save & Exit",  1 },
            { "Discard",      1 },
            { "Review Peers", 1 },
            { "Cancel",       1 }
        };
        NcursesTuiCtx xctx{win, has_colors_};
        OykTuiBackend xb = make_ncurses_tui_backend(&xctx);
        while (true) {
            if (external_stop_flag_ && external_stop_flag_->load()) { act = AutoExitAct::DiscardExit; break; }
            werase(win);
            draw_modal_frame(win, h, w, "Auto-Learned Peers", has_colors_, CP_BORDER);

            std::string l1 = std::to_string(auto_cnt) + " auto-learned peer(s) added this session.";
            mvwaddnstr(win, 2, 3, l1.c_str(), w - 6);
            mvwaddnstr(win, 3, 3, "Save them to config, discard them, or review in Peers?", w - 6);

            oyk_tui_draw_button_row(&xb, 6, 2, w - 4, kExitBtns, 4, focus, "");
            mvwhline(win, 8, 1, ACS_HLINE, w - 2);
            mvwaddnstr(win, 9, 2, "Left/Right/Tab:Select  Enter:Confirm  S/D/R/Esc", w - 4);
            shadow.noutrefresh();
            wnoutrefresh(win);
            doupdate();

            int ch = wgetch(win);
            if (ch == ERR) continue;
            if (ch == KEY_MOUSE) {
                MEVENT mev{};
                if (getmouse(&mev) == OK) {
                    int wy = 0, wx = 0;
                    getbegyx(win, wy, wx);
                    int ly = mev.y - wy;
                    int lx = mev.x - wx;
                    if (mev.bstate & (BUTTON3_CLICKED | BUTTON3_PRESSED)) { act = AutoExitAct::Cancel; break; }
                    if ((mev.bstate & (BUTTON1_CLICKED | BUTTON1_PRESSED)) && hit_modal_close_btn(win, mev)) {
                        act = AutoExitAct::Cancel;
                        break;
                    }
                    if ((mev.bstate & (BUTTON1_CLICKED | BUTTON1_PRESSED))) {
                        int bhit = oyk_tui_hit_button_row_ex(6, 2, w - 4, kExitBtns, 4, ly, lx, has_colors_ ? 0 : 1);
                        if (bhit >= 0) { focus = bhit; ch = '\r'; }
                    }
                }
                if (ch != '\r') continue;
            }
            if (ch == KEY_LEFT || ch == KEY_BTAB) focus = (focus + 3) % 4;
            else if (ch == KEY_RIGHT || ch == '\t') focus = (focus + 1) % 4;
            else if (ch == 27 || ch == 'c' || ch == 'C') { act = AutoExitAct::Cancel; break; }
            else if (ch == 's' || ch == 'S') { act = AutoExitAct::SaveExit; break; }
            else if (ch == 'd' || ch == 'D') { act = AutoExitAct::DiscardExit; break; }
            else if (ch == 'r' || ch == 'R') { act = AutoExitAct::Review; break; }
            else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER || ch == ' ') {
                act = (focus == 0) ? AutoExitAct::SaveExit
                    : (focus == 1) ? AutoExitAct::DiscardExit
                    : (focus == 2) ? AutoExitAct::Review
                                   : AutoExitAct::Cancel;
                break;
            }
        }
        delwin(win);
        if (act == AutoExitAct::Cancel) return false;
        if (act == AutoExitAct::Review) {
            modal_settings(4);
            return false;
        }
        if (act == AutoExitAct::SaveExit) {
            std::string err;
            if (!engine_.persist_auto_learned_peers(&err)) {
                set_status("Save failed: " + err);
            }
            return true;
        }
        engine_.discard_auto_learned_peers();
        return true;
    }

    int rows = 0, cols = 0;
    getmaxyx(stdscr, rows, cols);
    int w = std::min(56, cols - 4);
    int h = 9;
    int y = std::max(1, (rows - h) / 2);
    int x = std::max(1, (cols - w) / 2);

    WINDOW* win = newwin(h, w, y, x);
    if (!win) return false;
    NcursesShadow shadow(y, x, h, w, has_colors_);
    keypad(win, TRUE);
    wtimeout(win, 200);

    bool confirmed = false;
    int focus = 1; // Default to [ No / Cancel ]
    while (true) {
        if (external_stop_flag_ && external_stop_flag_->load()) {
            confirmed = true;
            break;
        }

        auto snap = engine_.snapshot();
        werase(win);
        draw_modal_frame(win, h, w, "Exit OYK Node", has_colors_, CP_BORDER);

        if (snap.total_active_connections > 0) {
            std::string l1 = "Exit OYK Node? (" + std::to_string(snap.total_active_connections) +
                             " active connection" +
                             (snap.total_active_connections == 1 ? ")" : "s)");
            mvwaddnstr(win, 2, 3, l1.c_str(), w - 6);
            mvwaddnstr(win, 3, 3, "Active sessions will be gracefully disconnected.", w - 6);
        } else {
            mvwaddnstr(win, 2, 3, "Are you sure you want to exit OYK Node?", w - 6);
            mvwaddnstr(win, 3, 3, "(No active connections)", w - 6);
        }

        const std::string yes_lbl = has_colors_ ? "  Yes / Exit  " : "[ Yes / Exit ]";
        const std::string no_lbl  = has_colors_ ? "  No / Cancel  " : "[ No / Cancel ]";
        const int btn_total = static_cast<int>(yes_lbl.size() + 4 + no_lbl.size());
        const int bx = std::max(2, (w - btn_total) / 2);

        if (focus == 0) wattron(win, (has_colors_ ? COLOR_PAIR(CP_MENU_SEL) : A_REVERSE) | A_BOLD);
        mvwaddnstr(win, 5, bx, yes_lbl.c_str(), w - bx - 2);
        if (focus == 0) wattroff(win, (has_colors_ ? COLOR_PAIR(CP_MENU_SEL) : A_REVERSE) | A_BOLD);

        if (focus == 1) wattron(win, (has_colors_ ? COLOR_PAIR(CP_MENU_SEL) : A_REVERSE) | A_BOLD);
        mvwaddnstr(win, 5, bx + static_cast<int>(yes_lbl.size()) + 4, no_lbl.c_str(),
                   w - (bx + static_cast<int>(yes_lbl.size()) + 4) - 2);
        if (focus == 1) wattroff(win, (has_colors_ ? COLOR_PAIR(CP_MENU_SEL) : A_REVERSE) | A_BOLD);

        if (has_colors_) wattron(win, COLOR_PAIR(CP_BORDER));
        mvwhline(win, 6, 1, ACS_HLINE, w - 2);
        if (has_colors_) wattroff(win, COLOR_PAIR(CP_BORDER));
        mvwaddnstr(win, 7, 2, "Left/Right/Tab:Select  Enter:OK  Y/N/Esc", w - 4);
        shadow.noutrefresh();
        wnoutrefresh(win);
        doupdate();

        int ch = wgetch(win);
        if (ch == ERR) continue;
        if (ch == KEY_MOUSE) {
            MEVENT mev{};
            if (getmouse(&mev) == OK) {
                int wy = 0, wx = 0;
                getbegyx(win, wy, wx);
                int ly = mev.y - wy;
                int lx = mev.x - wx;
                if (mev.bstate & (BUTTON3_CLICKED | BUTTON3_PRESSED)) { confirmed = false; break; }
                if ((mev.bstate & (BUTTON1_CLICKED | BUTTON1_PRESSED)) && hit_modal_close_btn(win, mev)) {
                    confirmed = false;
                    break;
                }
                if ((mev.bstate & (BUTTON1_CLICKED | BUTTON1_PRESSED)) && ly == 5) {
                    if (lx >= bx && lx < bx + static_cast<int>(yes_lbl.size())) { confirmed = true; break; }
                    if (lx >= bx + static_cast<int>(yes_lbl.size()) + 4) { confirmed = false; break; }
                }
            }
            continue;
        }
        if (ch == KEY_LEFT || ch == KEY_RIGHT || ch == '\t' || ch == KEY_BTAB) {
            focus = 1 - focus;
        } else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER || ch == ' ') {
            confirmed = (focus == 0);
            break;
        } else if (ch == 'y' || ch == 'Y') {
            confirmed = true;
            break;
        } else if (ch == 'n' || ch == 'N' || ch == 27) {
            confirmed = false;
            break;
        }
    }

    delwin(win);
    return confirmed;
}

} // namespace oyk::ui
