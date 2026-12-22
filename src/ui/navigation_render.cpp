#include <algorithm>
#include <cctype>
#include <string_view>
#include "core/framebuffer.hpp"
#include "core/terminal.hpp"
#include "rebuildtui.hpp"
#include "theme/colors.hpp"

namespace tui {

    namespace {
        template <typename Fn>
        void for_each_line(std::string_view text, Fn&& fn) {
            size_t pos = 0;
            while (pos <= text.size()) {
                size_t nl = text.find('\n', pos);
                if (nl == std::string_view::npos) {
                    fn(text.substr(pos));
                    break;
                }
                fn(text.substr(pos, nl - pos));
                pos = nl + 1;
            }
        }
    } // namespace

    int NavigationTUI::get_effective_content_width(const int term_width) const {
        int content_width = term_width - 4;
        if (config_.layout.show_borders) {
            content_width -= 2;
        }
        if (config_.layout.auto_resize_content) {
            content_width = std::clamp(content_width, config_.layout.min_content_width, config_.layout.max_content_width);
        } else {
            content_width = config_.layout.max_content_width;
        }
        return std::max(10, std::min(content_width, std::max(10, term_width - 2)));
    }

    int NavigationTUI::get_effective_content_height() const {
        int rows = 0;
        if (current_state_ == NavigationState::MAIN_MENU) {
            rows = config_.layout.paginate_sections ? get_sections_on_current_page()
                                                    : static_cast<int>(sections_.size());
        } else if (current_section_index_ < sections_.size()) {
            auto [first, second] = get_current_page_bounds();
            rows = static_cast<int>(second - first);
        }
        int content_height = 3 + std::max(1, rows) + 2 + 2 * config_.layout.vertical_padding;
        if (config_.layout.show_borders) {
            content_height += 2;
        }
        return content_height;
    }

    void NavigationTUI::draw_border(int top, int left, int width, int height) {
        const CellStyle border_style = FrameBuffer::style_from_color(config_.theme.palette.border, config_.theme.use_colors);
        framebuffer_.draw_box(top - 1, left - 1, width, height, config_.theme.border_style, border_style);
    }

    void NavigationTUI::render() {
        if (!needs_redraw_) {
            return;
        }

        auto [term_height, term_width] = TerminalManager::get_terminal_size();
        framebuffer_.resize(term_width, term_height);
        framebuffer_.clear();

        int content_width = get_effective_content_width(term_width);
        int left_padding = config_.layout.center_horizontally ? std::max(1, (term_width - content_width) / 2 + 1) : 1;

        const int total_height = get_effective_content_height();
        int start_row = config_.layout.center_vertically ? std::max(1, (term_height - total_height) / 2 + 1) : 1;

        if (config_.layout.show_borders) {
            content_width = std::max(10, content_width - 2);
            left_padding = std::max(1, left_padding - 1);
            start_row = std::max(1, start_row - 1);

            const int box_height = std::min(term_height - start_row, total_height);
            draw_border(start_row, left_padding, content_width + 2, std::max(4, box_height));

            left_padding += 1;
            start_row += 1;
        }

        start_row += config_.layout.vertical_padding;

        if (current_state_ == NavigationState::MAIN_MENU) {
            render_section_selection(start_row, left_padding, content_width);
        } else {
            render_item_selection(start_row, left_padding, content_width);
        }

        const SelectableItem* current_item = nullptr;
        if (current_state_ == NavigationState::ITEM_SELECTION && current_section_index_ < sections_.size()) {
            const auto& section = sections_[current_section_index_];
            if (auto [first, second] = get_current_page_bounds(); current_selection_index_ < (second - first)) {
                current_item = section.get_item(first + current_selection_index_);
            }
        }

        render_footer(term_height, left_padding, content_width, current_item);
        framebuffer_.present();
        needs_redraw_ = false;
    }

    void NavigationTUI::render_header(int, const int content_width, const std::string& title) {
        const std::string centered_title = center_string(title, content_width).content;
        const std::string separator = center_string(std::string(title.length(), '='), content_width).content;
        const CellStyle title_style = FrameBuffer::style_from_color(config_.theme.palette.header_text, config_.theme.use_colors);
        const CellStyle sep_style = FrameBuffer::style_from_color(config_.theme.palette.header_border, config_.theme.use_colors);
        framebuffer_.put_text(0, 0, centered_title, title_style);
        framebuffer_.put_text(1, 0, separator, sep_style);
    }

    void NavigationTUI::apply_gradient_text(const std::string& text, const int row, const int col) {
        if (!config_.theme.gradient_enabled || text.empty()) {
            return;
        }

#if !defined(REBUILDTUI_ENABLE_GRADIENTS)
        framebuffer_.put_text(row - 1, col - 1, text);
        return;
#else
        if (!TerminalUtils::is_vt_supported()) {
            framebuffer_.put_text(row - 1, col - 1, text);
            return;
        }

        const std::string clean = TerminalUtils::strip_ansi(text);
        const size_t visible_len = TerminalUtils::get_visible_string_length(clean);
        if (visible_len == 0) {
            framebuffer_.put_text(row - 1, col - 1, text);
            return;
        }

        auto gradient =
            extras::GradientColor::from_preset(config_.theme.gradient_preset, static_cast<int>(visible_len));
        if (config_.theme.gradient_randomize && gradient.size() > 1) {
            static uint32_t rng_state = 0x9E3779B9u;
            for (size_t i = gradient.size() - 1; i > 0; --i) {
                rng_state ^= rng_state << 13;
                rng_state ^= rng_state >> 17;
                rng_state ^= rng_state << 5;
                std::swap(gradient[i], gradient[rng_state % (i + 1)]);
            }
        }

        int x = col - 1;
        size_t grad_idx = 0;
        for (size_t i = 0; i < clean.size();) {
            const unsigned char c = static_cast<unsigned char>(clean[i]);
            uint32_t cp = c;
            size_t len = 1;
            if ((c & 0xE0) == 0xC0) {
                cp = c & 0x1F; len = 2;
            } else if ((c & 0xF0) == 0xE0) {
                cp = c & 0x0F; len = 3;
            } else if ((c & 0xF8) == 0xF0) {
                cp = c & 0x07; len = 4;
            }
            if (i + len > clean.size()) {
                break;
            }
            for (size_t k = 1; k < len; ++k) {
                cp = (cp << 6) | (static_cast<unsigned char>(clean[i + k]) & 0x3F);
            }
            i += len;

            CellStyle st{};
            if (grad_idx < gradient.size()) {
                auto [r, g, b] = gradient[grad_idx++].get_color();
                st.use_rgb = true;
                st.r = r;
                st.g = g;
                st.b = b;
            }
            framebuffer_.put_cp(row - 1, x++, cp, st);
        }
#endif
    }

    void NavigationTUI::render_section_selection(const int start_row, const int left_padding, const int content_width) {
        const CellStyle header_st = FrameBuffer::style_from_color(config_.theme.palette.header_text, config_.theme.use_colors);
        const CellStyle sep_st = FrameBuffer::style_from_color(config_.theme.palette.header_border, config_.theme.use_colors);
        const CellStyle sel_st = FrameBuffer::style_from_color(config_.theme.palette.selected_item, config_.theme.use_colors);
        const CellStyle norm_st = FrameBuffer::style_from_color(config_.theme.palette.section_name, config_.theme.use_colors);

        framebuffer_.put_text(start_row - 1, left_padding - 1,
                              center_string(config_.text.section_selection_title, content_width).content, header_st);
        framebuffer_.put_text(
            start_row, left_padding - 1,
            center_string(std::string(TerminalUtils::get_visible_string_length(config_.text.section_selection_title), '='),
                          content_width)
                .content,
            sep_st);

        const int per_page = config_.layout.paginate_sections ? config_.layout.sections_per_page
                                                              : std::max(1, static_cast<int>(sections_.size()));
        const int start_index = config_.layout.paginate_sections ? (current_section_page_ * per_page) : 0;
        const int end_index = std::min(start_index + per_page, static_cast<int>(sections_.size()));
        const int items_on_page = end_index - start_index;
        const int items_start_row = start_row + 2 + config_.layout.vertical_padding;
        if (items_on_page <= 0) {
            framebuffer_.put_text(items_start_row - 1, left_padding - 1,
                                  center_string(config_.text.empty_section_message, content_width).content, norm_st);
            return;
        }
        const size_t highlight_v_w = TerminalUtils::get_visible_string_length(config_.theme.highlighted_prefix);

        struct SectionRow {
            std::string text;
            bool is_selected;
        };
        std::vector<SectionRow> rows;
        rows.reserve(static_cast<size_t>(std::max(0, items_on_page)));
        size_t max_v_width = 0;

        for (int i = 0; i < items_on_page; ++i) {
            const size_t global_index = static_cast<size_t>(start_index + i);
            const bool is_selected = (i == static_cast<int>(current_selection_index_));
            std::string display_text = std::to_string(global_index + 1) + ". " + sections_[global_index].name;
            if (config_.text.show_counters) {
                const size_t total_count = sections_[global_index].size();
                if (total_count > 0) {
                    display_text += " (" + std::to_string(sections_[global_index].get_selected_count()) + "/" +
                        std::to_string(total_count) + ")";
                }
            }
            const size_t total_v_w = highlight_v_w + TerminalUtils::get_visible_string_length(display_text);
            max_v_width = std::max(max_v_width, total_v_w);
            rows.push_back({std::move(display_text), is_selected});
        }

        const int block_offset = (config_.layout.center_horizontally && content_width > static_cast<int>(max_v_width))
            ? (content_width - static_cast<int>(max_v_width)) / 2
            : 0;
        const bool use_gradient =
            config_.theme.gradient_enabled && config_.theme.gradient_preset != extras::GradientPreset::NONE();

        for (size_t i = 0; i < rows.size(); ++i) {
            const auto& row = rows[i];
            const std::string highlight =
                row.is_selected ? config_.theme.highlighted_prefix : std::string(highlight_v_w, ' ');
            const std::string text_to_render = highlight + row.text;
            const int draw_row = items_start_row + static_cast<int>(i);
            const int draw_col = left_padding + block_offset;

            if (row.is_selected && use_gradient) {
                apply_gradient_text(text_to_render, draw_row, draw_col);
            } else {
                framebuffer_.put_text(draw_row - 1, draw_col - 1, text_to_render, row.is_selected ? sel_st : norm_st);
            }
        }
    }

    void NavigationTUI::render_item_selection(const int start_row, const int left_padding, const int content_width) {
        if (current_section_index_ >= sections_.size()) {
            return;
        }

        const auto& section = sections_[current_section_index_];
        const std::string title = config_.text.item_selection_prefix + section.name;
        const CellStyle header_st = FrameBuffer::style_from_color(config_.theme.palette.header_text, config_.theme.use_colors);
        const CellStyle sep_st = FrameBuffer::style_from_color(config_.theme.palette.header_border, config_.theme.use_colors);
        const CellStyle sel_st = FrameBuffer::style_from_color(config_.theme.palette.selected_item, config_.theme.use_colors);
        const CellStyle unsel_st = FrameBuffer::style_from_color(config_.theme.palette.unselected_item, config_.theme.use_colors);

        framebuffer_.put_text(start_row - 1, left_padding - 1, center_string(title, content_width).content, header_st);
        framebuffer_.put_text(
            start_row, left_padding - 1,
            center_string(std::string(TerminalUtils::get_visible_string_length(title), '='), content_width).content,
            sep_st);

        const int items_start_row = start_row + 2 + config_.layout.vertical_padding;
        if (section.empty()) {
            framebuffer_.put_text(items_start_row - 1, left_padding - 1,
                                  center_string(config_.text.empty_section_message, content_width).content, unsel_st);
            return;
        }

        struct ItemRow {
            std::string display_text;
            bool is_selected;
        };
        std::vector<ItemRow> items;
        size_t max_v_width = 0;

        auto [first, second] = get_current_page_bounds();
        items.reserve(second - first);
        for (size_t i = first; i < second; ++i) {
            const auto* item = section.get_item(i);
            if (!item) {
                continue;
            }
            const bool is_selected = (i - first) == current_selection_index_;
            std::string display_text = format_item_with_theme(*item, is_selected);
            max_v_width = std::max(max_v_width, TerminalUtils::get_visible_string_length(display_text));
            items.push_back({std::move(display_text), is_selected});
        }

        const int block_offset = (config_.layout.center_horizontally && content_width > static_cast<int>(max_v_width))
            ? (content_width - static_cast<int>(max_v_width)) / 2
            : 0;
        const bool use_gradient =
            config_.theme.gradient_enabled && config_.theme.gradient_preset != extras::GradientPreset::NONE();

        for (size_t i = 0; i < items.size(); ++i) {
            const auto& data = items[i];
            const int draw_row = items_start_row + static_cast<int>(i);
            const int draw_col = left_padding + block_offset;
            if (data.is_selected && use_gradient) {
                apply_gradient_text(data.display_text, draw_row, draw_col);
            } else {
                framebuffer_.put_text(draw_row - 1, draw_col - 1, data.display_text,
                                      data.is_selected ? sel_st : unsel_st);
            }
        }
    }

    void NavigationTUI::render_footer(const int term_height, const int left_padding, const int content_width,
                                      const SelectableItem* item) {
        std::string description;
        if (item) {
            description = item->description.empty() ? "No description provided" : item->description;
        } else if (current_state_ == NavigationState::MAIN_MENU) {
            const int per_page = config_.layout.paginate_sections ? config_.layout.sections_per_page
                                                                  : std::max(1, static_cast<int>(sections_.size()));
            const size_t global_index =
                static_cast<size_t>(current_section_page_ * per_page) + current_selection_index_;
            if (global_index < sections_.size()) {
                const auto& section = sections_[global_index];
                description = section.description.empty() ? "No description provided" : section.description;
            } else {
                description = "No section selected";
            }
        } else {
            description = config_.text.empty_section_message;
        }

        const CellStyle footer_st = FrameBuffer::style_from_color(config_.theme.palette.footer, config_.theme.use_colors);

        auto [desc_content, desc_lines] = center_string(description, content_width);
        int desc_row = std::max(1, term_height - 4 - (desc_lines - 1));
        for_each_line(desc_content, [&](std::string_view line) {
            framebuffer_.put_text(desc_row - 1, left_padding - 1, line);
            ++desc_row;
        });

        if (!config_.text.show_help_text) {
            return;
        }

        std::string help_text = (current_state_ == NavigationState::MAIN_MENU) ? config_.text.help_text_sections
                                                                               : config_.text.help_text_items;
        if ((current_state_ == NavigationState::MAIN_MENU && config_.layout.paginate_sections &&
             config_.text.show_page_numbers) ||
            (current_state_ == NavigationState::ITEM_SELECTION && config_.text.show_page_numbers)) {
            help_text += " | " + get_page_info_string();
        }

        auto [help_content, help_lines] = center_string(help_text, content_width);
        int help_row = std::max(1, term_height - 2 - (help_lines - 1));
        for_each_line(help_content, [&](std::string_view line) {
            framebuffer_.put_text(help_row - 1, left_padding - 1, line, footer_st);
            ++help_row;
        });
    }

    std::string NavigationTUI::format_item_with_theme(const SelectableItem& item, const bool is_selected) const {
        const std::string& prefix = item.selected ? config_.theme.selected_prefix : config_.theme.unselected_prefix;
        const std::string highlight = is_selected
            ? config_.theme.highlighted_prefix
            : std::string(TerminalUtils::get_visible_string_length(config_.theme.highlighted_prefix), ' ');
        return highlight + prefix + " " + item.name;
    }

    std::string NavigationTUI::get_page_info_string() const {
        const int total_pages = calculate_total_pages();
        const int current = (current_state_ == NavigationState::MAIN_MENU) ? current_section_page_ + 1 : current_page_ + 1;
        return "Page " + std::to_string(current) + " of " + std::to_string(total_pages);
    }

    NavigationTUI::FormattedText NavigationTUI::center_string(const std::string& text, const int width) const {
        if (text.empty()) {
            return {"", 0};
        }
        if (!config_.layout.center_horizontally) {
            int lines = 1;
            for (char c : text) {
                if (c == '\n') {
                    ++lines;
                }
            }
            return {text, lines};
        }

        std::string out;
        out.reserve(text.size() + 32);
        int total_lines = 0;
        for_each_line(text, [&](std::string_view line) {
            if (total_lines > 0) {
                out.push_back('\n');
            }
            const size_t visible_len = TerminalUtils::get_visible_string_length(line);
            if (width > static_cast<int>(visible_len)) {
                out.append(static_cast<size_t>((width - static_cast<int>(visible_len)) / 2), ' ');
            }
            out.append(line.data(), line.size());
            ++total_lines;
        });
        return {std::move(out), total_lines};
    }

    std::optional<std::string> NavigationTUI::prompt_input(std::string_view prompt, std::string_view initial) {
        std::unique_ptr<TerminalManager> local_guard;
        if (!running_) {
            local_guard = std::make_unique<TerminalManager>();
            local_guard->setup_terminal();
        }

        std::string buffer(initial);
        bool dirty = true;

        for (;;) {
            if (dirty) {
                auto [term_h, term_w] = TerminalManager::get_terminal_size();
                framebuffer_.resize(term_w, term_h);
                framebuffer_.clear();

                const int box_w = std::clamp(std::max(static_cast<int>(prompt.size()) + 12, 52), 24, std::max(24, term_w - 2));
                const int box_h = 6;
                const int left = std::max(0, (term_w - box_w) / 2);
                const int top = std::max(0, (term_h - box_h) / 2);
                const int inner_w = box_w - 4;

                const CellStyle border_st = FrameBuffer::style_from_color(config_.theme.palette.border, config_.theme.use_colors);
                const CellStyle title_st = FrameBuffer::style_from_color(config_.theme.palette.header_text, config_.theme.use_colors);
                const CellStyle footer_st = FrameBuffer::style_from_color(config_.theme.palette.footer, config_.theme.use_colors);

                framebuffer_.draw_box(top, left, box_w, box_h, config_.theme.border_style, border_st);
                framebuffer_.put_text(top + 1, left + 2, prompt.substr(0, static_cast<size_t>(std::max(1, inner_w))), title_st);

                std::string shown = buffer + "_";
                if (static_cast<int>(shown.size()) > inner_w && inner_w > 0) {
                    shown = shown.substr(shown.size() - static_cast<size_t>(inner_w));
                }
                framebuffer_.put_text(top + 3, left + 2, shown);
                framebuffer_.put_text(top + 4, left + 2, "Enter: confirm | Esc: cancel", footer_st);
                framebuffer_.present();
                dirty = false;
            }

            if (!TerminalManager::wait_for_input(100)) {
                continue;
            }
            while (auto ev = TerminalManager::get_key_input()) {
                if (ev->key == Key::RESIZE) {
                    dirty = true;
                } else if (ev->key == Key::ENTER) {
                    needs_redraw_ = true;
                    return buffer;
                } else if (ev->key == Key::ESCAPE) {
                    needs_redraw_ = true;
                    return std::nullopt;
                } else if (ev->key == Key::BACKSPACE) {
                    if (!buffer.empty()) {
                        buffer.pop_back();
                        dirty = true;
                    }
                } else if (ev->key == Key::SPACE) {
                    buffer.push_back(' ');
                    dirty = true;
                } else if (ev->key == Key::NORMAL && ev->character >= 32 && ev->character <= 126) {
                    buffer.push_back(ev->character);
                    dirty = true;
                }
            }
        }
    }

    char NavigationTUI::confirm_dialog(std::string_view title, const std::vector<std::string>& lines,
                                       const std::vector<std::pair<char, std::string>>& choices) {
        std::unique_ptr<TerminalManager> local_guard;
        if (!running_) {
            local_guard = std::make_unique<TerminalManager>();
            local_guard->setup_terminal();
        }

        std::string choice_bar;
        for (size_t i = 0; i < choices.size(); ++i) {
            if (i > 0) {
                choice_bar += "  ";
            }
            choice_bar.push_back('[');
            choice_bar.push_back(choices[i].first);
            choice_bar += "] ";
            choice_bar += choices[i].second;
        }

        bool dirty = true;
        for (;;) {
            if (dirty) {
                auto [term_h, term_w] = TerminalManager::get_terminal_size();
                framebuffer_.resize(term_w, term_h);
                framebuffer_.clear();

                size_t max_w = std::max(TerminalUtils::get_visible_string_length(title),
                                        TerminalUtils::get_visible_string_length(choice_bar));
                for (const auto& line : lines) {
                    max_w = std::max(max_w, TerminalUtils::get_visible_string_length(line));
                }

                const int box_w = std::clamp(static_cast<int>(max_w) + 6, 36, std::max(36, term_w - 2));
                const int max_body = std::max(1, term_h - 8);
                const int shown_lines = std::min(static_cast<int>(lines.size()), max_body);
                const int box_h = std::min(term_h - 1, shown_lines + 6);
                const int left = std::max(0, (term_w - box_w) / 2);
                const int top = std::max(0, (term_h - box_h) / 2);
                const int inner_w = std::max(1, box_w - 4);

                const CellStyle border_st = FrameBuffer::style_from_color(config_.theme.palette.border, config_.theme.use_colors);
                const CellStyle title_st = FrameBuffer::style_from_color(config_.theme.palette.header_text, config_.theme.use_colors);
                const CellStyle choice_st = FrameBuffer::style_from_color(config_.theme.palette.selected_item, config_.theme.use_colors);

                framebuffer_.draw_box(top, left, box_w, box_h, config_.theme.border_style, border_st);
                framebuffer_.put_text(top + 1, left + 2, title.substr(0, static_cast<size_t>(inner_w)), title_st);

                for (int i = 0; i < shown_lines; ++i) {
                    std::string_view ln = lines[static_cast<size_t>(i)];
                    if (static_cast<int>(ln.size()) > inner_w) {
                        ln = ln.substr(0, static_cast<size_t>(inner_w));
                    }
                    framebuffer_.put_text(top + 3 + i, left + 2, ln);
                }

                framebuffer_.put_text(top + box_h - 2, left + 2,
                                      std::string_view(choice_bar).substr(0, static_cast<size_t>(inner_w)), choice_st);
                framebuffer_.present();
                dirty = false;
            }

            if (!TerminalManager::wait_for_input(100)) {
                continue;
            }
            while (auto ev = TerminalManager::get_key_input()) {
                if (ev->key == Key::RESIZE) {
                    dirty = true;
                } else if (ev->key == Key::ESCAPE) {
                    needs_redraw_ = true;
                    return '\0';
                } else if (ev->key == Key::ENTER && !choices.empty()) {
                    needs_redraw_ = true;
                    return choices.front().first;
                } else if (ev->key == Key::NORMAL) {
                    const char pressed = static_cast<char>(std::tolower(static_cast<unsigned char>(ev->character)));
                    for (const auto& [key_ch, label] : choices) {
                        (void)label;
                        if (pressed == static_cast<char>(std::tolower(static_cast<unsigned char>(key_ch)))) {
                            needs_redraw_ = true;
                            return key_ch;
                        }
                    }
                }
            }
        }
    }

} // namespace tui
