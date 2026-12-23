#include "core/terminal.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <vector>

#ifndef _WIN32
#include <csignal>
#include <sys/ioctl.h>
#include <unistd.h>
#endif

namespace tui {

#ifdef _WIN32
    HANDLE TerminalUtils::hConsole = INVALID_HANDLE_VALUE;
    CONSOLE_SCREEN_BUFFER_INFO TerminalUtils::csbi = {};
    WORD TerminalUtils::originalAttributes = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE;
    DWORD TerminalUtils::originalInMode = 0;
    DWORD TerminalUtils::originalOutMode = 0;
    UINT TerminalUtils::originalOutputCP = 0;
    UINT TerminalUtils::originalInputCP = 0;
    bool TerminalUtils::winStateSaved = false;
    bool TerminalUtils::consoleResized = false;
    bool TerminalUtils::is_wt = false;
    ConsoleType TerminalUtils::s_console_type = ConsoleType::LegacyRaster;

    namespace {
        WORD convert_ansi_attrs(const std::vector<int>& codes, WORD current_attrs, WORD default_attrs) {
            WORD bg_mask = current_attrs & (BACKGROUND_BLUE | BACKGROUND_GREEN | BACKGROUND_RED | BACKGROUND_INTENSITY);
            WORD fg_mask = current_attrs & (FOREGROUND_BLUE | FOREGROUND_GREEN | FOREGROUND_RED | FOREGROUND_INTENSITY);
            bool bold = false;
            bool reverse = false;

            for (int code : codes) {
                if (code == 0) {
                    fg_mask = default_attrs & (FOREGROUND_BLUE | FOREGROUND_GREEN | FOREGROUND_RED | FOREGROUND_INTENSITY);
                    bg_mask = default_attrs & (BACKGROUND_BLUE | BACKGROUND_GREEN | BACKGROUND_RED | BACKGROUND_INTENSITY);
                    bold = false;
                    reverse = false;
                } else if (code == 1) {
                    bold = true;
                } else if (code == 7) {
                    reverse = true;
                } else if ((code >= 30 && code <= 37) || (code >= 90 && code <= 97)) {
                    fg_mask = TerminalUtils::ansi_code_to_win_attr(code, default_attrs) &
                        (FOREGROUND_BLUE | FOREGROUND_GREEN | FOREGROUND_RED | FOREGROUND_INTENSITY);
                }
            }

            if (bold && !reverse) {
                fg_mask |= FOREGROUND_INTENSITY;
            }
            if (reverse) {
                WORD new_fg = (bg_mask >> 4) & 0x0F;
                WORD new_bg = (fg_mask << 4) & 0xF0;
                return new_fg | new_bg;
            }
            return fg_mask | bg_mask;
        }
    } // namespace

    WORD TerminalUtils::ansi_code_to_win_attr(int ansi_code, WORD fallback_attr) {
        if (ansi_code == 0) {
            return fallback_attr;
        }
        WORD attr = 0;
        int c = -1;
        if (ansi_code >= 30 && ansi_code <= 37) {
            c = ansi_code - 30;
        } else if (ansi_code >= 90 && ansi_code <= 97) {
            c = ansi_code - 90;
            attr |= FOREGROUND_INTENSITY;
        } else {
            return fallback_attr;
        }
        if (c & 1) {
            attr |= FOREGROUND_RED;
        }
        if (c & 2) {
            attr |= FOREGROUND_GREEN;
        }
        if (c & 4) {
            attr |= FOREGROUND_BLUE;
        }
        WORD bg = fallback_attr & (BACKGROUND_BLUE | BACKGROUND_GREEN | BACKGROUND_RED | BACKGROUND_INTENSITY);
        return attr | bg;
    }
#else
    termios TerminalUtils::original_termios = {};
    bool TerminalUtils::termios_saved = false;

    namespace {
        struct sigaction prev_sigint{};
        struct sigaction prev_sigterm{};
        volatile sig_atomic_t signals_installed = 0;

        void posix_signal_restore(int sig) {
            if (TerminalUtils::is_vt_supported()) {
                static constexpr char kRestoreSeq[] = "\033[?25h\033[0m\033[?1049l";
                const ssize_t ignored = write(STDOUT_FILENO, kRestoreSeq, sizeof(kRestoreSeq) - 1);
                (void)ignored;
            }
            TerminalUtils::restore_terminal_signal_safe();
            std::signal(sig, SIG_DFL);
            std::raise(sig);
        }
    } // namespace
#endif

    void TerminalUtils::init_terminal() {
        init_platform_terminal();
        if (is_vt_supported()) {
            std::fputs("\033[?1049h", stdout);
            flush();
        }
        clear_screen();
        hide_cursor();
    }

    void TerminalUtils::restore_terminal() {
        show_cursor();
        reset_formatting();
        const bool vt = is_vt_supported();
        if (vt) {
            std::fputs("\033[?1049l", stdout);
            flush();
        }
        restore_platform_terminal();
        if (!vt) {
            clear_screen();
        }
    }

    void TerminalUtils::clear_screen() {
#ifdef _WIN32
        if (s_console_type != ConsoleType::VT) {
            if (hConsole != INVALID_HANDLE_VALUE) {
                CONSOLE_SCREEN_BUFFER_INFO info{};
                if (GetConsoleScreenBufferInfo(hConsole, &info)) {
                    const SHORT width = static_cast<SHORT>(info.srWindow.Right - info.srWindow.Left + 1);
                    const SHORT height = static_cast<SHORT>(info.srWindow.Bottom - info.srWindow.Top + 1);
                    const COORD origin = {info.srWindow.Left, info.srWindow.Top};
                    DWORD written = 0;
                    for (SHORT row = 0; row < height; ++row) {
                        COORD line_pos = {origin.X, static_cast<SHORT>(origin.Y + row)};
                        FillConsoleOutputCharacterA(hConsole, ' ', static_cast<DWORD>(width), line_pos, &written);
                        FillConsoleOutputAttribute(hConsole, originalAttributes, static_cast<DWORD>(width), line_pos,
                                                   &written);
                    }
                    SetConsoleCursorPosition(hConsole, origin);
                }
            }
            return;
        }
#endif
        std::fputs("\033[2J\033[H", stdout);
        flush();
    }

    void TerminalUtils::move_cursor(int row, int col) {
#ifdef _WIN32
        if (s_console_type != ConsoleType::VT) {
            if (hConsole != INVALID_HANDLE_VALUE) {
                CONSOLE_SCREEN_BUFFER_INFO info{};
                SHORT top = 0;
                SHORT left = 0;
                if (GetConsoleScreenBufferInfo(hConsole, &info)) {
                    top = info.srWindow.Top;
                    left = info.srWindow.Left;
                }
                COORD coord = {static_cast<SHORT>(left + std::max(0, col - 1)),
                               static_cast<SHORT>(top + std::max(0, row - 1))};
                SetConsoleCursorPosition(hConsole, coord);
            }
            return;
        }
#endif
        std::printf("\033[%d;%dH", row, col);
        flush();
    }

    void TerminalUtils::hide_cursor() {
#ifdef _WIN32
        if (s_console_type != ConsoleType::VT) {
            if (hConsole != INVALID_HANDLE_VALUE) {
                CONSOLE_CURSOR_INFO cursorInfo{};
                if (GetConsoleCursorInfo(hConsole, &cursorInfo)) {
                    cursorInfo.bVisible = FALSE;
                    SetConsoleCursorInfo(hConsole, &cursorInfo);
                }
            }
            return;
        }
#endif
        std::fputs("\033[?25l", stdout);
        flush();
    }

    void TerminalUtils::show_cursor() {
#ifdef _WIN32
        if (s_console_type != ConsoleType::VT) {
            if (hConsole != INVALID_HANDLE_VALUE) {
                CONSOLE_CURSOR_INFO cursorInfo{};
                if (GetConsoleCursorInfo(hConsole, &cursorInfo)) {
                    cursorInfo.bVisible = TRUE;
                    SetConsoleCursorInfo(hConsole, &cursorInfo);
                }
            }
            return;
        }
#endif
        std::fputs("\033[?25h", stdout);
        flush();
    }

    std::pair<int, int> TerminalUtils::get_terminal_size() {
#ifdef _WIN32
        if (hConsole != INVALID_HANDLE_VALUE) {
            CONSOLE_SCREEN_BUFFER_INFO info{};
            if (GetConsoleScreenBufferInfo(hConsole, &info)) {
                int width = info.srWindow.Right - info.srWindow.Left + 1;
                int height = info.srWindow.Bottom - info.srWindow.Top + 1;
                return {std::max(1, height), std::max(1, width)};
            }
        }
        return {25, 80};
#else
        winsize w{};
        return ioctl(STDOUT_FILENO, TIOCGWINSZ, &w) == 0 && w.ws_row > 0 && w.ws_col > 0
            ? std::make_pair(static_cast<int>(w.ws_row), static_cast<int>(w.ws_col))
            : std::make_pair(25, 80);
#endif
    }

    namespace {
        void apply_ansi_color_code(int code) {
#ifdef _WIN32
            if (TerminalUtils::get_console_type() != ConsoleType::VT) {
                HANDLE h = TerminalUtils::get_output_handle();
                if (h != INVALID_HANDLE_VALUE) {
                    SetConsoleTextAttribute(h, TerminalUtils::ansi_code_to_win_attr(code, TerminalUtils::get_default_attributes()));
                }
                return;
            }
#endif
            std::printf("\033[%dm", code);
            TerminalUtils::flush();
        }
    } // namespace

    void TerminalUtils::set_color(Color color) {
        apply_ansi_color_code((color == Color::RESET) ? 0 : static_cast<int>(color));
    }

    void TerminalUtils::set_color(extras::AccentColor color) {
        apply_ansi_color_code((color == extras::AccentColor::RESET) ? 0 : static_cast<int>(color));
    }

    size_t TerminalUtils::get_visible_string_length(std::string_view str) {
        size_t length = 0;
        bool in_escape = false;

        for (size_t i = 0; i < str.size(); ++i) {
            const unsigned char c = static_cast<unsigned char>(str[i]);
            if (c == '\033') {
                in_escape = true;
                continue;
            }
            if (in_escape) {
                if (c >= 0x40 && c <= 0x7E && i > 0 && str[i - 1] != '[') {
                    in_escape = false;
                } else if (c == 'm') {
                    in_escape = false;
                }
                continue;
            }
            if ((c & 0xC0) != 0x80) {
                ++length;
            }
        }
        return length;
    }

    ConsoleType TerminalUtils::get_console_type() {
#ifdef _WIN32
        return s_console_type;
#else
        return ConsoleType::VT;
#endif
    }

    bool TerminalUtils::is_vt_supported() { return get_console_type() == ConsoleType::VT; }

    void TerminalUtils::set_color_rgb(uint8_t r, uint8_t g, uint8_t b) {
        std::printf("\033[38;2;%d;%d;%dm", static_cast<int>(r), static_cast<int>(g), static_cast<int>(b));
        flush();
    }

    void TerminalUtils::set_color_rgb(const extras::GradientColor color) {
        if (!is_vt_supported()) {
            return;
        }
        auto [r, g, b] = color.get_color();
        set_color_rgb(r, g, b);
    }

    void TerminalUtils::set_style(Style style) {
#ifdef _WIN32
        if (s_console_type != ConsoleType::VT) {
            if (hConsole != INVALID_HANDLE_VALUE) {
                switch (style) {
                case Style::BOLD:
                    SetConsoleTextAttribute(hConsole, originalAttributes | FOREGROUND_INTENSITY);
                    break;
                case Style::REVERSE:
                    SetConsoleTextAttribute(hConsole,
                                            static_cast<WORD>(((originalAttributes & 0xF0) >> 4) |
                                                              ((originalAttributes & 0x0F) << 4)));
                    break;
                case Style::RESET:
                    SetConsoleTextAttribute(hConsole, originalAttributes);
                    break;
                default:
                    break;
                }
            }
            return;
        }
#endif
        std::printf("\033[%dm", static_cast<int>(style));
        flush();
    }

    void TerminalUtils::reset_formatting() {
#ifdef _WIN32
        if (s_console_type != ConsoleType::VT) {
            if (hConsole != INVALID_HANDLE_VALUE) {
                SetConsoleTextAttribute(hConsole, originalAttributes);
            }
            return;
        }
#endif
        std::fputs("\033[0m", stdout);
        flush();
    }

    void TerminalUtils::draw_horizontal_line(const int row, const int start_col, const int length, const char ch) {
        if (length <= 0) {
            return;
        }
        move_cursor(row, start_col);
        print_safe(std::string(static_cast<size_t>(length), ch));
    }

    void TerminalUtils::draw_vertical_line(int start_row, int col, int length, char ch) {
        std::string str(1, ch);
        for (int i = 0; i < length; ++i) {
            move_cursor(start_row + i, col);
            print_safe(str);
        }
        flush();
    }

    void TerminalUtils::draw_box(int top_row, int left_col, int width, int height) {
        if (width < 2 || height < 2) {
            return;
        }
        const std::string horiz(static_cast<size_t>(width - 2), '-');
        move_cursor(top_row, left_col);
        print_safe("+" + horiz + "+");
        for (int i = 1; i < height - 1; ++i) {
            move_cursor(top_row + i, left_col);
            print_safe("|");
            move_cursor(top_row + i, left_col + width - 1);
            print_safe("|");
        }
        move_cursor(top_row + height - 1, left_col);
        print_safe("+" + horiz + "+");
    }

    void TerminalUtils::print_centered(const std::string& text, int width, int row) {
        int padding = std::max(0, (width - static_cast<int>(get_visible_string_length(text))) / 2);
        if (row >= 0) {
            move_cursor(row, 1);
        }
        print_safe(std::string(static_cast<size_t>(padding), ' ') + text);
    }

    void TerminalUtils::print_at(int row, int col, const std::string& text) {
        move_cursor(row, col);
        print_safe(text);
    }

    void TerminalUtils::save_cursor_position() {
#ifdef _WIN32
        if (s_console_type != ConsoleType::VT) {
            if (hConsole != INVALID_HANDLE_VALUE) {
                GetConsoleScreenBufferInfo(hConsole, &csbi);
            }
            return;
        }
#endif
        std::fputs("\033[s", stdout);
        flush();
    }

    void TerminalUtils::restore_cursor_position() {
#ifdef _WIN32
        if (s_console_type != ConsoleType::VT) {
            if (hConsole != INVALID_HANDLE_VALUE) {
                SetConsoleCursorPosition(hConsole, csbi.dwCursorPosition);
            }
            return;
        }
#endif
        std::fputs("\033[u", stdout);
        flush();
    }

    void TerminalUtils::set_echo(bool enable) {
#ifdef _WIN32
        HANDLE hInput = GetStdHandle(STD_INPUT_HANDLE);
        if (hInput != INVALID_HANDLE_VALUE) {
            DWORD mode = 0;
            if (GetConsoleMode(hInput, &mode)) {
                mode = enable ? (mode | ENABLE_ECHO_INPUT) : (mode & ~ENABLE_ECHO_INPUT);
                SetConsoleMode(hInput, mode);
            }
        }
#else
        struct termios cur {};
        if (tcgetattr(STDIN_FILENO, &cur) == 0) {
            cur.c_lflag = enable ? (cur.c_lflag | ECHO) : (cur.c_lflag & ~static_cast<tcflag_t>(ECHO));
            tcsetattr(STDIN_FILENO, TCSANOW, &cur);
        }
#endif
    }

    void TerminalUtils::set_canonical_mode(bool enable) {
#ifdef _WIN32
        HANDLE hInput = GetStdHandle(STD_INPUT_HANDLE);
        if (hInput != INVALID_HANDLE_VALUE) {
            DWORD mode = 0;
            if (GetConsoleMode(hInput, &mode)) {
                mode = enable ? (mode | ENABLE_LINE_INPUT) : (mode & ~ENABLE_LINE_INPUT);
                SetConsoleMode(hInput, mode);
            }
        }
#else
        struct termios cur {};
        if (tcgetattr(STDIN_FILENO, &cur) == 0) {
            cur.c_lflag = enable ? (cur.c_lflag | ICANON) : (cur.c_lflag & ~static_cast<tcflag_t>(ICANON));
            tcsetattr(STDIN_FILENO, TCSANOW, &cur);
        }
#endif
    }

    void TerminalUtils::flush() { std::fflush(stdout); }

    int TerminalUtils::get_centered_col(int content_width) {
        auto [height, width] = get_terminal_size();
        (void)height;
        return std::max(1, (width - content_width) / 2 + 1);
    }

    int TerminalUtils::get_centered_row(int content_height) {
        auto [height, width] = get_terminal_size();
        (void)width;
        return std::max(1, (height - content_height) / 2 + 1);
    }

    std::pair<int, int> TerminalUtils::get_centered_position(int content_width, int content_height) {
        return {get_centered_row(content_height), get_centered_col(content_width)};
    }

    void TerminalUtils::print_centered_at_row(int row, const std::string& text) {
        int col = get_centered_col(static_cast<int>(get_visible_string_length(text)));
        print_at(row, col, text);
    }

    void TerminalUtils::print_centered_screen(const std::string& text) {
        int row = get_centered_row(1);
        int col = get_centered_col(static_cast<int>(get_visible_string_length(text)));
        print_at(row, col, text);
    }

    void TerminalUtils::draw_centered_box(int box_width, int box_height) {
        auto [row, col] = get_centered_position(box_width, box_height);
        draw_box(row, col, box_width, box_height);
    }

    std::pair<int, int> TerminalUtils::get_centering_margins(int content_width, int content_height) {
        auto [height, width] = get_terminal_size();
        return {std::max(0, (width - content_width) / 2), std::max(0, (height - content_height) / 2)};
    }

    void TerminalUtils::init_platform_terminal() {
#ifdef _WIN32
        hConsole = GetStdHandle(STD_OUTPUT_HANDLE);
        HANDLE hInput = GetStdHandle(STD_INPUT_HANDLE);

        if (!winStateSaved) {
            originalOutputCP = GetConsoleOutputCP();
            originalInputCP = GetConsoleCP();
            if (hConsole != INVALID_HANDLE_VALUE) {
                GetConsoleMode(hConsole, &originalOutMode);
                if (GetConsoleScreenBufferInfo(hConsole, &csbi)) {
                    originalAttributes = csbi.wAttributes;
                }
            }
            if (hInput != INVALID_HANDLE_VALUE) {
                GetConsoleMode(hInput, &originalInMode);
            }
            winStateSaved = true;
        }

        if (hConsole == INVALID_HANDLE_VALUE) {
            s_console_type = ConsoleType::LegacyRaster;
            return;
        }

        const DWORD dwVersion = GetVersion();
        const bool is_win9x = (dwVersion & 0x80000000u) != 0;

        if (is_win9x) {
            s_console_type = ConsoleType::LegacyRaster;
        } else {
            DWORD outMode = 0;
            if (!GetConsoleMode(hConsole, &outMode)) {
                s_console_type = ConsoleType::LegacyRaster;
            } else {
#ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
#define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
#endif
                if (SetConsoleMode(hConsole, outMode | ENABLE_VIRTUAL_TERMINAL_PROCESSING)) {
                    SetConsoleOutputCP(CP_UTF8);
                    SetConsoleCP(CP_UTF8);
                    s_console_type = ConsoleType::VT;
                } else {
                    s_console_type = ConsoleType::LegacyRaster;
                    HMODULE hKernel = GetModuleHandleA("kernel32.dll");
                    if (hKernel) {
                        using GetCurrentConsoleFontEx_t = BOOL(WINAPI*)(HANDLE, BOOL, PVOID);
                        auto pGetFontEx = reinterpret_cast<GetCurrentConsoleFontEx_t>(
                            reinterpret_cast<void*>(GetProcAddress(hKernel, "GetCurrentConsoleFontEx")));
                        if (pGetFontEx) {
                            struct MY_CONSOLE_FONT_INFOEX {
                                ULONG cbSize;
                                DWORD nFont;
                                COORD dwFontSize;
                                UINT FontFamily;
                                UINT FontWeight;
                                WCHAR FaceName[32];
                            };
                            MY_CONSOLE_FONT_INFOEX fontInfo{};
                            fontInfo.cbSize = sizeof(fontInfo);
                            if (pGetFontEx(hConsole, FALSE, &fontInfo) && (fontInfo.FontFamily & 0x04u)) {
                                s_console_type = ConsoleType::LegacyUnicode;
                            }
                        }
                    }
                }
            }
        }

        if (hInput != INVALID_HANDLE_VALUE) {
            SetConsoleMode(hInput, ENABLE_PROCESSED_INPUT | ENABLE_WINDOW_INPUT);
        }
        is_wt = (std::getenv("WT_SESSION") != nullptr);

        if (!is_wt && !consoleResized) {
            const COORD largest = GetLargestConsoleWindowSize(hConsole);
            const SHORT cur_w = static_cast<SHORT>(csbi.srWindow.Right - csbi.srWindow.Left + 1);
            const SHORT cur_h = static_cast<SHORT>(csbi.srWindow.Bottom - csbi.srWindow.Top + 1);
            if (largest.X >= 84 && largest.Y >= 26) {
                const SHORT target_w = std::max(cur_w, std::min<SHORT>(100, static_cast<SHORT>(largest.X - 2)));
                const SHORT target_h = std::max(cur_h, std::min<SHORT>(30, static_cast<SHORT>(largest.Y - 2)));
                if (target_w > cur_w || target_h > cur_h) {
                    const COORD new_buf = {std::max(csbi.dwSize.X, target_w), std::max(csbi.dwSize.Y, target_h)};
                    const SMALL_RECT new_win = {0, 0, static_cast<SHORT>(target_w - 1),
                                                static_cast<SHORT>(target_h - 1)};
                    if (SetConsoleScreenBufferSize(hConsole, new_buf) && SetConsoleWindowInfo(hConsole, TRUE, &new_win)) {
                        consoleResized = true;
                    }
                }
            }
        }
#else
        if (!termios_saved && tcgetattr(STDIN_FILENO, &original_termios) == 0) {
            termios_saved = true;
        }
        if (termios_saved) {
            struct termios new_termios = original_termios;
            new_termios.c_lflag &= ~static_cast<tcflag_t>(ICANON | ECHO);
            new_termios.c_cc[VMIN] = 1;
            new_termios.c_cc[VTIME] = 0;
            tcsetattr(STDIN_FILENO, TCSANOW, &new_termios);
            std::setvbuf(stdout, nullptr, _IONBF, 0);

            if (!signals_installed) {
                struct sigaction sa {};
                sa.sa_handler = posix_signal_restore;
                sigemptyset(&sa.sa_mask);
                sa.sa_flags = 0;
                sigaction(SIGINT, &sa, &prev_sigint);
                sigaction(SIGTERM, &sa, &prev_sigterm);
                signals_installed = 1;
            }
        }
#endif
    }

    void TerminalUtils::restore_terminal_signal_safe() {
#ifndef _WIN32
        if (termios_saved) {
            struct termios restored = original_termios;
            if (restored.c_lflag & ICANON) {
                restored.c_iflag |= ICRNL;
            }
            tcsetattr(STDIN_FILENO, TCSANOW, &restored);
        }
#endif
    }

    void TerminalUtils::restore_platform_terminal() {
#ifdef _WIN32
        if (winStateSaved) {
            if (hConsole != INVALID_HANDLE_VALUE) {
                if (consoleResized) {
                    const SMALL_RECT orig_win = {
                        0, 0,
                        static_cast<SHORT>(csbi.srWindow.Right - csbi.srWindow.Left),
                        static_cast<SHORT>(csbi.srWindow.Bottom - csbi.srWindow.Top),
                    };
                    SetConsoleWindowInfo(hConsole, TRUE, &orig_win);
                    SetConsoleScreenBufferSize(hConsole, csbi.dwSize);
                    consoleResized = false;
                }
                SetConsoleTextAttribute(hConsole, originalAttributes);
                SetConsoleMode(hConsole, originalOutMode);
            }
            HANDLE hInput = GetStdHandle(STD_INPUT_HANDLE);
            if (hInput != INVALID_HANDLE_VALUE) {
                SetConsoleMode(hInput, originalInMode);
            }
            if (originalOutputCP != 0) {
                SetConsoleOutputCP(originalOutputCP);
            }
            if (originalInputCP != 0) {
                SetConsoleCP(originalInputCP);
            }
            winStateSaved = false;
        }
#else
        if (signals_installed) {
            sigaction(SIGINT, &prev_sigint, nullptr);
            sigaction(SIGTERM, &prev_sigterm, nullptr);
            signals_installed = 0;
        }
        if (termios_saved) {
            tcflush(STDIN_FILENO, TCIFLUSH);
            struct termios restored = original_termios;
            if (restored.c_lflag & ICANON) {
                restored.c_iflag |= ICRNL;
            }
            tcsetattr(STDIN_FILENO, TCSANOW, &restored);
            std::setvbuf(stdout, nullptr, _IOLBF, BUFSIZ);
            termios_saved = false;
        }
#endif
    }

    bool TerminalUtils::is_unsupported_emoji(unsigned int codepoint) {
        if (codepoint > 0xFFFF) {
            return true;
        }
        if (codepoint >= 0x2700 && codepoint <= 0x27BF) {
            return true;
        }
        if (codepoint >= 0x2600 && codepoint <= 0x26FF) {
            return !(codepoint == 0x263A || codepoint == 0x263B);
        }
        return false;
    }

    std::wstring TerminalUtils::utf8_to_safe_wstring(std::string_view utf8_str, ConsoleType type) {
        std::wstring result;
        result.reserve(utf8_str.size());

        for (size_t i = 0; i < utf8_str.size();) {
            const unsigned char c = static_cast<unsigned char>(utf8_str[i]);
            unsigned int cp = 0;
            size_t len = 0;

            if (c <= 0x7F) {
                cp = c;
                len = 1;
            } else if ((c & 0xE0) == 0xC0) {
                cp = c & 0x1F;
                len = 2;
            } else if ((c & 0xF0) == 0xE0) {
                cp = c & 0x0F;
                len = 3;
            } else if ((c & 0xF8) == 0xF0) {
                cp = c & 0x07;
                len = 4;
            } else {
                ++i;
                continue;
            }

            if (i + len > utf8_str.size()) {
                break;
            }
            for (size_t j = 1; j < len; ++j) {
                cp = (cp << 6) | (static_cast<unsigned char>(utf8_str[i + j]) & 0x3F);
            }
            i += len;

            if (type == ConsoleType::VT) {
                if (cp <= 0xFFFF) {
                    result.push_back(static_cast<wchar_t>(cp));
                } else {
                    cp -= 0x10000;
                    result.push_back(static_cast<wchar_t>((cp >> 10) + 0xD800));
                    result.push_back(static_cast<wchar_t>((cp & 0x3FF) + 0xDC00));
                }
                continue;
            }

            if (cp >= 0xFE00 && cp <= 0xFE0F) {
                continue;
            }

            // CP437/CP866 lack rounded corners
            if (cp == 0x256D) {
                cp = 0x250C;
            } else if (cp == 0x256E) {
                cp = 0x2510;
            } else if (cp == 0x256F) {
                cp = 0x2518;
            } else if (cp == 0x2570) {
                cp = 0x2514;
            }

            if (is_unsupported_emoji(cp)) {
                if (cp == 0x2705 || cp == 0x2713) {
                    result.push_back(type == ConsoleType::LegacyUnicode ? L'\x221A' : L'v');
                } else if (cp == 0x274C || cp == 0x2717) {
                    result.push_back(L'X');
                } else {
                    result.push_back(type == ConsoleType::LegacyUnicode ? L'\x25A0' : L'*');
                }
            } else if (cp <= 0xFFFF) {
                result.push_back(static_cast<wchar_t>(cp));
            }
        }
        return result;
    }

    std::string TerminalUtils::utf16_to_oem(const std::wstring& wstr) {
        if (wstr.empty()) {
            return "";
        }

#ifdef _WIN32
        int size_r = WideCharToMultiByte(CP_OEMCP, 0, wstr.c_str(), static_cast<int>(wstr.size()), nullptr, 0, nullptr,
                                         nullptr);
        if (size_r <= 0) {
            return "";
        }
        std::string out(static_cast<size_t>(size_r), '\0');
        WideCharToMultiByte(CP_OEMCP, 0, wstr.c_str(), static_cast<int>(wstr.size()), out.data(), size_r, nullptr,
                            nullptr);
        return out;
#else
        std::string out;
        out.reserve(wstr.size());
        for (wchar_t wc : wstr) {
            if (wc >= 0 && wc <= 0x7F) {
                out.push_back(static_cast<char>(wc));
            } else {
                switch (wc) {
                case L'\x250C':
                case L'\x2510':
                case L'\x2514':
                case L'\x2518':
                case L'\x2554':
                case L'\x2557':
                case L'\x255A':
                case L'\x255D':
                    out.push_back('+');
                    break;
                case L'\x2500':
                case L'\x2550':
                    out.push_back('-');
                    break;
                case L'\x2502':
                case L'\x2551':
                    out.push_back('|');
                    break;
                case L'\x221A':
                    out.push_back('v');
                    break;
                case L'\x25A0':
                    out.push_back('*');
                    break;
                default:
                    out.push_back('?');
                    break;
                }
            }
        }
        return out;
#endif
    }

    std::string TerminalUtils::strip_ansi(std::string_view str) {
        std::string result;
        result.reserve(str.size());
        bool in_escape = false;
        for (char c : str) {
            if (c == '\033') {
                in_escape = true;
                continue;
            }
            if (in_escape) {
                if (c == 'm') {
                    in_escape = false;
                }
                continue;
            }
            result.push_back(c);
        }
        return result;
    }

    void TerminalUtils::print_safe(const std::string& utf8_str) {
#ifdef _WIN32
        if (s_console_type == ConsoleType::VT) {
            std::fwrite(utf8_str.data(), 1, utf8_str.size(), stdout);
            flush();
            return;
        }

        auto write_chunk = [](std::string_view chunk) {
            if (chunk.empty()) {
                return;
            }
            std::wstring wstr = utf8_to_safe_wstring(chunk, s_console_type);
            if (s_console_type == ConsoleType::LegacyUnicode) {
                DWORD written = 0;
                WriteConsoleW(hConsole, wstr.c_str(), static_cast<DWORD>(wstr.size()), &written, nullptr);
            } else {
                std::string oem_str = utf16_to_oem(wstr);
                std::fwrite(oem_str.data(), 1, oem_str.size(), stdout);
            }
        };

        if (utf8_str.find('\033') == std::string::npos) {
            write_chunk(utf8_str);
            flush();
            return;
        }

        size_t i = 0;
        while (i < utf8_str.size()) {
            if (utf8_str[i] == '\033' && i + 1 < utf8_str.size() && utf8_str[i + 1] == '[') {
                size_t j = i + 2;
                while (j < utf8_str.size() && (utf8_str[j] < 0x40 || utf8_str[j] > 0x7E)) {
                    ++j;
                }
                if (j < utf8_str.size()) {
                    if (utf8_str[j] == 'm' && hConsole != INVALID_HANDLE_VALUE) {
                        std::vector<int> codes;
                        int val = 0;
                        bool has_digits = false;
                        for (size_t k = i + 2; k < j; ++k) {
                            if (utf8_str[k] >= '0' && utf8_str[k] <= '9') {
                                val = val * 10 + (utf8_str[k] - '0');
                                has_digits = true;
                            } else if (utf8_str[k] == ';') {
                                codes.push_back(has_digits ? val : 0);
                                val = 0;
                                has_digits = false;
                            }
                        }
                        if (has_digits || codes.empty()) {
                            codes.push_back(has_digits ? val : 0);
                        }
                        CONSOLE_SCREEN_BUFFER_INFO info{};
                        if (GetConsoleScreenBufferInfo(hConsole, &info)) {
                            SetConsoleTextAttribute(hConsole, convert_ansi_attrs(codes, info.wAttributes, originalAttributes));
                        }
                    }
                    i = j + 1;
                    continue;
                }
            }

            size_t next_esc = utf8_str.find('\033', i);
            if (next_esc == std::string::npos) {
                next_esc = utf8_str.size();
            }
            write_chunk(std::string_view(utf8_str).substr(i, next_esc - i));
            i = next_esc;
        }
#else
        std::fwrite(utf8_str.data(), 1, utf8_str.size(), stdout);
#endif
        flush();
    }

    std::optional<tui::KeyEvent> TerminalManager::get_key_input() {
        if (!Input::key_available()) {
            return std::nullopt;
        }
        auto [key, character] = Input::get_input();
        return tui::KeyEvent(key, character);
    }

    bool TerminalManager::wait_for_input(int timeout_ms) { return Input::wait_for_input(timeout_ms); }

    bool TerminalManager::key_available() { return Input::key_available(); }

} // namespace tui
