#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
#include "core/terminal.hpp"
#include "theme/colors.hpp"

namespace tui {

    struct CellStyle {
        uint8_t ansi_fg = 0; // 0 = default, 30-37, 90-97
        bool bold = false;
        bool reverse = false;
        bool use_rgb = false;
        uint8_t r = 0;
        uint8_t g = 0;
        uint8_t b = 0;

        bool operator==(const CellStyle& o) const {
            return ansi_fg == o.ansi_fg && bold == o.bold && reverse == o.reverse && use_rgb == o.use_rgb &&
                (!use_rgb || (r == o.r && g == o.g && b == o.b));
        }
        bool operator!=(const CellStyle& o) const { return !(*this == o); }
    };

    struct Cell {
        uint32_t cp = ' ';
        CellStyle style{};
    };

    class FrameBuffer {
    public:
        void resize(int width, int height);
        void clear(CellStyle style = {});

        [[nodiscard]] int width() const { return width_; }
        [[nodiscard]] int height() const { return height_; }

        void put_cp(int row, int col, uint32_t cp, CellStyle style = {});
        void put_text(int row, int col, std::string_view utf8_text, CellStyle base_style = {});
        void draw_box(int top, int left, int width, int height, extras::BorderStyle border_style, CellStyle style = {});

        static CellStyle style_from_color(const extras::Color& color, bool use_colors);
        static uint32_t fallback_codepoint(uint32_t cp, ConsoleType type);

        [[nodiscard]] std::string render_vt() const;
        [[nodiscard]] std::wstring render_unicode_line(int row) const;
        [[nodiscard]] std::string render_oem_line(int row) const;

        void present();

    private:
        int width_ = 0;
        int height_ = 0;
        std::vector<Cell> cells_;
        std::string vt_scratch_;
    };

} // namespace tui
