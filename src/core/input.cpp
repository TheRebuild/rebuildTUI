#include "core/input.hpp"

#ifdef _WIN32
#include <algorithm>
#include <windows.h>
#else
#include <sys/select.h>
#include <unistd.h>
#endif
#include <cstdio>

namespace tui {

    namespace {

#ifdef _WIN32
        bool is_modifier_vk(WORD vk) {
            return vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU || vk == VK_CAPITAL || vk == VK_NUMLOCK ||
                vk == VK_SCROLL || vk == VK_LSHIFT || vk == VK_RSHIFT || vk == VK_LCONTROL || vk == VK_RCONTROL ||
                vk == VK_LMENU || vk == VK_RMENU;
        }

        std::pair<Key, char> translate_win_key(const KEY_EVENT_RECORD& ev) {
            switch (ev.wVirtualKeyCode) {
            case VK_UP:
                return {Key::ARROW_UP, 0};
            case VK_DOWN:
                return {Key::ARROW_DOWN, 0};
            case VK_LEFT:
                return {Key::ARROW_LEFT, 0};
            case VK_RIGHT:
                return {Key::ARROW_RIGHT, 0};
            case VK_RETURN:
                return {Key::ENTER, 0};
            case VK_ESCAPE:
                return {Key::ESCAPE, 0};
            case VK_SPACE:
                return {Key::SPACE, ' '};
            case VK_BACK:
                return {Key::BACKSPACE, 0};
            case VK_TAB:
                return {Key::TAB, 0};
            case VK_HOME:
                return {Key::HOME, 0};
            case VK_END:
                return {Key::END, 0};
            case VK_PRIOR:
                return {Key::PAGE_UP, 0};
            case VK_NEXT:
                return {Key::PAGE_DOWN, 0};
            case VK_DELETE:
                return {Key::KEY_DELETE, 0};
            case VK_F1:
                return {Key::F1, 0};
            case VK_F2:
                return {Key::F2, 0};
            case VK_F3:
                return {Key::F3, 0};
            case VK_F4:
                return {Key::F4, 0};
            case VK_F5:
                return {Key::F5, 0};
            case VK_F6:
                return {Key::F6, 0};
            case VK_F7:
                return {Key::F7, 0};
            case VK_F8:
                return {Key::F8, 0};
            case VK_F9:
                return {Key::F9, 0};
            case VK_F10:
                return {Key::F10, 0};
            case VK_F11:
                return {Key::F11, 0};
            case VK_F12:
                return {Key::F12, 0};
            default:
                break;
            }

            const unsigned char ch = static_cast<unsigned char>(ev.uChar.AsciiChar);
            if (ch >= 32 && ch <= 126) {
                return {Key::NORMAL, static_cast<char>(ch)};
            }
            return {Key::UNKNOWN, 0};
        }

        bool drain_to_actionable(HANDLE hInput, bool* drained_any = nullptr) {
            if (drained_any) {
                *drained_any = false;
            }
            INPUT_RECORD rec{};
            DWORD count = 0;
            while (PeekConsoleInputA(hInput, &rec, 1, &count) && count > 0) {
                if (rec.EventType == WINDOW_BUFFER_SIZE_EVENT) {
                    return true;
                }
                if (rec.EventType == KEY_EVENT && rec.Event.KeyEvent.bKeyDown &&
                    !is_modifier_vk(rec.Event.KeyEvent.wVirtualKeyCode)) {
                    return true;
                }
                if (!ReadConsoleInputA(hInput, &rec, 1, &count) || count == 0) {
                    break;
                }
                if (drained_any) {
                    *drained_any = true;
                }
            }
            return false;
        }
#else
        Key map_simple_key(int ch) {
            switch (ch) {
            case '\n':
            case '\r':
                return Key::ENTER;
            case ' ':
                return Key::SPACE;
            case '\t':
                return Key::TAB;
            case 8:
            case 127:
                return Key::BACKSPACE;
            default:
                return Key::UNKNOWN;
            }
        }

        Key map_tilde_code(int code) {
            switch (code) {
            case 1:
            case 7:
                return Key::HOME;
            case 3:
                return Key::KEY_DELETE;
            case 4:
            case 8:
                return Key::END;
            case 5:
                return Key::PAGE_UP;
            case 6:
                return Key::PAGE_DOWN;
            case 11:
                return Key::F1;
            case 12:
                return Key::F2;
            case 13:
                return Key::F3;
            case 14:
                return Key::F4;
            case 15:
                return Key::F5;
            case 17:
                return Key::F6;
            case 18:
                return Key::F7;
            case 19:
                return Key::F8;
            case 20:
                return Key::F9;
            case 21:
                return Key::F10;
            case 23:
                return Key::F11;
            case 24:
                return Key::F12;
            default:
                return Key::UNKNOWN;
            }
        }

        std::pair<Key, char> read_ansi_sequence() {
            if (!Input::wait_for_input(10)) {
                return {Key::ESCAPE, 0};
            }

            const int ch1 = Input::get_key();
            if (ch1 == 27) {
                return {Key::ESCAPE, 0};
            }

            if (ch1 == 'O') {
                if (!Input::wait_for_input(10)) {
                    return {Key::UNKNOWN, 0};
                }
                switch (Input::get_key()) {
                case 'P':
                    return {Key::F1, 0};
                case 'Q':
                    return {Key::F2, 0};
                case 'R':
                    return {Key::F3, 0};
                case 'S':
                    return {Key::F4, 0};
                case 'H':
                    return {Key::HOME, 0};
                case 'F':
                    return {Key::END, 0};
                default:
                    return {Key::UNKNOWN, 0};
                }
            }

            if (ch1 == '[') {
                if (!Input::wait_for_input(10)) {
                    return {Key::UNKNOWN, 0};
                }
                const int ch2 = Input::get_key();
                switch (ch2) {
                case 'A':
                    return {Key::ARROW_UP, 0};
                case 'B':
                    return {Key::ARROW_DOWN, 0};
                case 'C':
                    return {Key::ARROW_RIGHT, 0};
                case 'D':
                    return {Key::ARROW_LEFT, 0};
                case 'H':
                    return {Key::HOME, 0};
                case 'F':
                    return {Key::END, 0};
                default:
                    break;
                }

                if (ch2 >= '0' && ch2 <= '9') {
                    int code = ch2 - '0';
                    while (Input::wait_for_input(10)) {
                        const int next = Input::get_key();
                        if (next >= '0' && next <= '9') {
                            code = code * 10 + (next - '0');
                        } else if (next == '~') {
                            return {map_tilde_code(code), 0};
                        } else {
                            break;
                        }
                    }
                }
            }

            return {Key::UNKNOWN, 0};
        }
#endif

    } // namespace

    int Input::get_key() {
#ifdef _WIN32
        HANDLE hInput = GetStdHandle(STD_INPUT_HANDLE);
        if (hInput == INVALID_HANDLE_VALUE) {
            return EOF;
        }
        INPUT_RECORD rec{};
        DWORD count = 0;
        while (ReadConsoleInputA(hInput, &rec, 1, &count) && count > 0) {
            if (rec.EventType == KEY_EVENT && rec.Event.KeyEvent.bKeyDown &&
                rec.Event.KeyEvent.uChar.AsciiChar != 0) {
                return static_cast<unsigned char>(rec.Event.KeyEvent.uChar.AsciiChar);
            }
        }
        return EOF;
#else
        char c = 0;
        if (read(STDIN_FILENO, &c, 1) > 0) {
            return static_cast<unsigned char>(c);
        }
        return EOF;
#endif
    }

    bool Input::key_available() {
#ifdef _WIN32
        HANDLE hInput = GetStdHandle(STD_INPUT_HANDLE);
        if (hInput == INVALID_HANDLE_VALUE) {
            return false;
        }
        return drain_to_actionable(hInput);
#else
        fd_set readfds;
        timeval timeout{};
        FD_ZERO(&readfds);
        FD_SET(STDIN_FILENO, &readfds);
        return select(STDIN_FILENO + 1, &readfds, nullptr, nullptr, &timeout) > 0;
#endif
    }

    bool Input::wait_for_input(int timeout_ms) {
#ifdef _WIN32
        HANDLE hInput = GetStdHandle(STD_INPUT_HANDLE);
        if (hInput == INVALID_HANDLE_VALUE) {
            if (timeout_ms > 0) {
                Sleep(static_cast<DWORD>(timeout_ms));
            }
            return false;
        }
        DWORD mode = 0;
        if (!GetConsoleMode(hInput, &mode)) {
            if (timeout_ms > 0) {
                Sleep(static_cast<DWORD>(timeout_ms));
            }
            return false;
        }
        if (drain_to_actionable(hInput)) {
            return true;
        }
        if (timeout_ms <= 0) {
            return false;
        }

        const DWORD start = GetTickCount();
        const DWORD total = static_cast<DWORD>(timeout_ms);
        for (;;) {
            const DWORD elapsed = GetTickCount() - start;
            if (elapsed >= total) {
                return false;
            }
            const DWORD remaining = total - elapsed;
            const DWORD res = WaitForSingleObject(hInput, remaining);
            if (res != WAIT_OBJECT_0) {
                return false;
            }
            bool drained = false;
            if (drain_to_actionable(hInput, &drained)) {
                return true;
            }
            if (!drained) {
                Sleep(std::min<DWORD>(remaining, 10u));
            }
        }
#else
        fd_set readfds;
        timeval timeout{};
        FD_ZERO(&readfds);
        FD_SET(STDIN_FILENO, &readfds);
        timeout.tv_sec = timeout_ms / 1000;
        timeout.tv_usec = (timeout_ms % 1000) * 1000;
        return select(STDIN_FILENO + 1, &readfds, nullptr, nullptr, &timeout) > 0;
#endif
    }

    std::pair<Key, char> Input::get_input() {
#ifdef _WIN32
        HANDLE hInput = GetStdHandle(STD_INPUT_HANDLE);
        if (hInput == INVALID_HANDLE_VALUE) {
            return {Key::UNKNOWN, 0};
        }
        INPUT_RECORD rec{};
        DWORD count = 0;
        while (ReadConsoleInputA(hInput, &rec, 1, &count) && count > 0) {
            if (rec.EventType == WINDOW_BUFFER_SIZE_EVENT) {
                return {Key::RESIZE, 0};
            }
            if (rec.EventType == KEY_EVENT && rec.Event.KeyEvent.bKeyDown &&
                !is_modifier_vk(rec.Event.KeyEvent.wVirtualKeyCode)) {
                return translate_win_key(rec.Event.KeyEvent);
            }
        }
        return {Key::UNKNOWN, 0};
#else
        const int ch = get_key();
        if (ch == EOF) {
            return {Key::UNKNOWN, 0};
        }
        if (ch == 27) {
            return read_ansi_sequence();
        }
        if (const Key simple = map_simple_key(ch); simple != Key::UNKNOWN) {
            return {simple, (simple == Key::SPACE) ? ' ' : '\0'};
        }
        if (ch >= 32 && ch <= 126) {
            return {Key::NORMAL, static_cast<char>(ch)};
        }
        return {Key::UNKNOWN, 0};
#endif
    }

} // namespace tui
