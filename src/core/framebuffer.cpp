#include "core/framebuffer.hpp"

#include <algorithm>
#include <cstdio>

#ifdef _WIN32
#include <windows.h>
#endif

namespace tui {

    namespace {
        void append_utf8(std::string& out, uint32_t cp) {
            if (cp <= 0x7F) {
                out.push_back(static_cast<char>(cp));
            } else if (cp <= 0x7FF) {
                out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            } else if (cp <= 0xFFFF) {
                out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
                out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            } else if (cp <= 0x10FFFF) {
                out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
                out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            }
        }

        void append_sgr(std::string& out, const CellStyle& st) {
            out += "\033[0";
            if (st.bold) {
                out += ";1";
            }
            if (st.reverse) {
                out += ";7";
            }
            if (st.use_rgb) {
                out += ";38;2;" + std::to_string(st.r) + ";" + std::to_string(st.g) + ";" + std::to_string(st.b);
            } else if (st.ansi_fg != 0) {
                out += ";" + std::to_string(st.ansi_fg);
            }
            out.push_back('m');
        }

        void apply_sgr_codes(CellStyle& cur, const CellStyle& base, std::string_view params) {
            if (params.empty()) {
                cur = base;
                return;
            }
            int nums[8];
            int count = 0;
            int val = 0;
            bool has_digit = false;
            for (char ch : params) {
                if (ch >= '0' && ch <= '9') {
                    val = val * 10 + (ch - '0');
                    has_digit = true;
                } else if (ch == ';') {
                    if (count < 8) {
                        nums[count++] = has_digit ? val : 0;
                    }
                    val = 0;
                    has_digit = false;
                }
            }
            if (count < 8) {
                nums[count++] = has_digit ? val : 0;
            }

            for (int i = 0; i < count; ++i) {
                const int code = nums[i];
                if (code == 0) {
                    cur = base;
                } else if (code == 1) {
                    cur.bold = true;
                } else if (code == 7) {
                    cur.reverse = true;
                } else if ((code >= 30 && code <= 37) || (code >= 90 && code <= 97)) {
                    cur.use_rgb = false;
                    cur.ansi_fg = static_cast<uint8_t>(code);
                } else if (code == 38 && i + 4 < count && nums[i + 1] == 2) {
                    cur.use_rgb = true;
                    cur.r = static_cast<uint8_t>(std::clamp(nums[i + 2], 0, 255));
                    cur.g = static_cast<uint8_t>(std::clamp(nums[i + 3], 0, 255));
                    cur.b = static_cast<uint8_t>(std::clamp(nums[i + 4], 0, 255));
                    i += 4;
                }
            }
        }

#ifdef _WIN32
        WORD style_to_win_attr(const CellStyle& st, WORD default_attr) {
            WORD attr = default_attr;
            if (!st.use_rgb && st.ansi_fg != 0) {
                attr = TerminalUtils::ansi_code_to_win_attr(st.ansi_fg, default_attr);
            }
            if (st.bold && !st.reverse) {
                attr |= FOREGROUND_INTENSITY;
            }
            if (st.reverse) {
                WORD fg = static_cast<WORD>((attr & 0xF0) >> 4);
                WORD bg = static_cast<WORD>((attr & 0x0F) << 4);
                attr = fg | bg;
            }
            return attr;
        }
#endif
    } // namespace

    void FrameBuffer::resize(int width, int height) {
        width_ = std::max(1, width);
        height_ = std::max(1, height);
        cells_.assign(static_cast<size_t>(width_ * height_), Cell{});
    }

    void FrameBuffer::clear(CellStyle style) {
        std::fill(cells_.begin(), cells_.end(), Cell{' ', style});
    }

    void FrameBuffer::put_cp(int row, int col, uint32_t cp, CellStyle style) {
        if (row < 0 || row >= height_ || col < 0 || col >= width_) {
            return;
        }
        cells_[static_cast<size_t>(row * width_ + col)] = Cell{cp, style};
    }

    void FrameBuffer::put_text(int row, int col, std::string_view utf8_text, CellStyle base_style) {
        if (row < 0 || row >= height_) {
            return;
        }
        CellStyle cur = base_style;
        int x = col;

        for (size_t i = 0; i < utf8_text.size() && x < width_;) {
            if (utf8_text[i] == '\033' && i + 1 < utf8_text.size() && utf8_text[i + 1] == '[') {
                size_t j = i + 2;
                while (j < utf8_text.size() && (utf8_text[j] < 0x40 || utf8_text[j] > 0x7E)) {
                    ++j;
                }
                if (j < utf8_text.size()) {
                    if (utf8_text[j] == 'm') {
                        apply_sgr_codes(cur, base_style, utf8_text.substr(i + 2, j - (i + 2)));
                    }
                    i = j + 1;
                    continue;
                }
            }

            const unsigned char c = static_cast<unsigned char>(utf8_text[i]);
            uint32_t cp = 0;
            size_t len = 1;
            if (c <= 0x7F) {
                cp = c;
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
            if (i + len > utf8_text.size()) {
                break;
            }
            for (size_t k = 1; k < len; ++k) {
                cp = (cp << 6) | (static_cast<unsigned char>(utf8_text[i + k]) & 0x3F);
            }
            i += len;

            if (cp >= 0xFE00 && cp <= 0xFE0F) {
                continue;
            }
            if (x >= 0) {
                cells_[static_cast<size_t>(row * width_ + x)] = Cell{cp, cur};
            }
            ++x;
        }
    }

    void FrameBuffer::draw_box(int top, int left, int width, int height, extras::BorderStyle border_style,
                               CellStyle style) {
        if (width < 2 || height < 2) {
            return;
        }
        uint32_t tl = '+', tr = '+', bl = '+', br = '+', hz = '-', vt = '|';
        switch (border_style) {
        case extras::BorderStyle::ROUNDED:
            tl = 0x256D; tr = 0x256E; bl = 0x2570; br = 0x256F; hz = 0x2500; vt = 0x2502;
            break;
        case extras::BorderStyle::DOUBLE:
            tl = 0x2554; tr = 0x2557; bl = 0x255A; br = 0x255D; hz = 0x2550; vt = 0x2551;
            break;
        case extras::BorderStyle::SHARP:
            tl = 0x250C; tr = 0x2510; bl = 0x2514; br = 0x2518; hz = 0x2500; vt = 0x2502;
            break;
        case extras::BorderStyle::ASCII:
        default:
            break;
        }

        put_cp(top, left, tl, style);
        put_cp(top, left + width - 1, tr, style);
        put_cp(top + height - 1, left, bl, style);
        put_cp(top + height - 1, left + width - 1, br, style);

        for (int x = left + 1; x < left + width - 1; ++x) {
            put_cp(top, x, hz, style);
            put_cp(top + height - 1, x, hz, style);
        }
        for (int y = top + 1; y < top + height - 1; ++y) {
            put_cp(y, left, vt, style);
            put_cp(y, left + width - 1, vt, style);
        }
    }

    CellStyle FrameBuffer::style_from_color(const extras::Color& color, bool use_colors) {
        CellStyle st{};
        if (!use_colors) {
            return st;
        }
        if (color.type == extras::Color::Type::ANSI) {
            st.ansi_fg = static_cast<uint8_t>(color.ansi_color);
        } else {
            st.use_rgb = true;
            st.r = color.r;
            st.g = color.g;
            st.b = color.b;
        }
        return st;
    }

    uint32_t FrameBuffer::fallback_codepoint(uint32_t cp, ConsoleType type) {
        if (type == ConsoleType::VT) {
            return cp;
        }
        if (cp == 0x256D) {
            cp = 0x250C;
        } else if (cp == 0x256E) {
            cp = 0x2510;
        } else if (cp == 0x256F) {
            cp = 0x2518;
        } else if (cp == 0x2570) {
            cp = 0x2514;
        }
        if (TerminalUtils::is_unsupported_emoji(cp)) {
            if (cp == 0x2705 || cp == 0x2713) {
                return (type == ConsoleType::LegacyUnicode) ? 0x221Au : static_cast<uint32_t>('v');
            }
            if (cp == 0x274C || cp == 0x2717) {
                return static_cast<uint32_t>('X');
            }
            return (type == ConsoleType::LegacyUnicode) ? 0x25A0u : static_cast<uint32_t>('*');
        }
        return (cp <= 0xFFFF) ? cp : static_cast<uint32_t>('*');
    }

    std::string FrameBuffer::render_vt() const {
        std::string out;
        out.reserve(static_cast<size_t>(width_ * height_ * 2 + height_ * 8));
        out += "\033[H";

        CellStyle active{};
        bool active_is_default = true;

        for (int y = 0; y < height_; ++y) {
            const Cell* row_ptr = cells_.data() + static_cast<size_t>(y * width_);
            for (int x = 0; x < width_; ++x) {
                const Cell& cell = row_ptr[x];
                if (cell.style != active || (active_is_default && cell.style != CellStyle{})) {
                    if (cell.style == CellStyle{}) {
                        out += "\033[0m";
                        active_is_default = true;
                    } else {
                        append_sgr(out, cell.style);
                        active_is_default = false;
                    }
                    active = cell.style;
                }
                append_utf8(out, cell.cp);
            }
            if (!active_is_default) {
                out += "\033[0m";
                active = CellStyle{};
                active_is_default = true;
            }
            if (y + 1 < height_) {
                out += "\033[K\r\n";
            } else {
                out += "\033[K";
            }
        }
        return out;
    }

    std::wstring FrameBuffer::render_unicode_line(int row) const {
        if (row < 0 || row >= height_) {
            return {};
        }
        std::wstring line;
        line.reserve(static_cast<size_t>(width_));
        const Cell* row_ptr = cells_.data() + static_cast<size_t>(row * width_);
        for (int x = 0; x < width_; ++x) {
            line.push_back(static_cast<wchar_t>(fallback_codepoint(row_ptr[x].cp, ConsoleType::LegacyUnicode)));
        }
        return line;
    }

    std::string FrameBuffer::render_oem_line(int row) const {
        if (row < 0 || row >= height_) {
            return {};
        }
        std::wstring wline;
        wline.reserve(static_cast<size_t>(width_));
        const Cell* row_ptr = cells_.data() + static_cast<size_t>(row * width_);
        for (int x = 0; x < width_; ++x) {
            wline.push_back(static_cast<wchar_t>(fallback_codepoint(row_ptr[x].cp, ConsoleType::LegacyRaster)));
        }
        return TerminalUtils::utf16_to_oem(wline);
    }

    void FrameBuffer::present() {
        if (width_ <= 0 || height_ <= 0) {
            return;
        }

#ifdef _WIN32
        const ConsoleType mode = TerminalUtils::get_console_type();
        if (mode != ConsoleType::VT) {
            HANDLE hOut = TerminalUtils::get_output_handle();
            if (hOut == INVALID_HANDLE_VALUE) {
                return;
            }
            CONSOLE_SCREEN_BUFFER_INFO info{};
            if (!GetConsoleScreenBufferInfo(hOut, &info)) {
                return;
            }
            const SHORT win_w = static_cast<SHORT>(info.srWindow.Right - info.srWindow.Left + 1);
            const SHORT win_h = static_cast<SHORT>(info.srWindow.Bottom - info.srWindow.Top + 1);
            const SHORT blit_w = std::min(win_w, static_cast<SHORT>(width_));
            const SHORT blit_h = std::min(win_h, static_cast<SHORT>(height_));
            const WORD def_attr = TerminalUtils::get_default_attributes();

            std::vector<CHAR_INFO> buf(static_cast<size_t>(blit_w * blit_h));
            if (mode == ConsoleType::LegacyUnicode) {
                for (SHORT y = 0; y < blit_h; ++y) {
                    for (SHORT x = 0; x < blit_w; ++x) {
                        const Cell& c = cells_[static_cast<size_t>(y * width_ + x)];
                        CHAR_INFO& dst = buf[static_cast<size_t>(y * blit_w + x)];
                        dst.Char.UnicodeChar = static_cast<WCHAR>(fallback_codepoint(c.cp, ConsoleType::LegacyUnicode));
                        dst.Attributes = style_to_win_attr(c.style, def_attr);
                    }
                }
                COORD buf_size = {blit_w, blit_h};
                COORD buf_coord = {0, 0};
                SMALL_RECT rect = {info.srWindow.Left, info.srWindow.Top,
                                   static_cast<SHORT>(info.srWindow.Left + blit_w - 1),
                                   static_cast<SHORT>(info.srWindow.Top + blit_h - 1)};
                WriteConsoleOutputW(hOut, buf.data(), buf_size, buf_coord, &rect);
            } else {
                std::wstring row_w(static_cast<size_t>(blit_w), L' ');
                for (SHORT y = 0; y < blit_h; ++y) {
                    for (SHORT x = 0; x < blit_w; ++x) {
                        const Cell& c = cells_[static_cast<size_t>(y * width_ + x)];
                        row_w[static_cast<size_t>(x)] =
                            static_cast<wchar_t>(fallback_codepoint(c.cp, ConsoleType::LegacyRaster));
                    }
                    std::string oem = TerminalUtils::utf16_to_oem(row_w);
                    for (SHORT x = 0; x < blit_w; ++x) {
                        const Cell& c = cells_[static_cast<size_t>(y * width_ + x)];
                        CHAR_INFO& dst = buf[static_cast<size_t>(y * blit_w + x)];
                        dst.Char.AsciiChar = (static_cast<size_t>(x) < oem.size()) ? oem[static_cast<size_t>(x)] : ' ';
                        dst.Attributes = style_to_win_attr(c.style, def_attr);
                    }
                }
                COORD buf_size = {blit_w, blit_h};
                COORD buf_coord = {0, 0};
                SMALL_RECT rect = {info.srWindow.Left, info.srWindow.Top,
                                   static_cast<SHORT>(info.srWindow.Left + blit_w - 1),
                                   static_cast<SHORT>(info.srWindow.Top + blit_h - 1)};
                WriteConsoleOutputA(hOut, buf.data(), buf_size, buf_coord, &rect);
            }
            return;
        }
#endif

        vt_scratch_ = render_vt();
        std::fwrite(vt_scratch_.data(), 1, vt_scratch_.size(), stdout);
        std::fflush(stdout);
    }

} // namespace tui
