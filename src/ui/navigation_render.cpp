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

        std::string truncate_visible(std::string_view text, int max_width) {
            if (max_width <= 0) {
                return "";
            }
            const size_t vis = TerminalUtils::get_visible_string_length(text);
            if (vis <= static_cast<size_t>(max_width)) {
                return std::string(text);
            }

            const bool add_ellipsis = (max_width > 3);
            const size_t limit = static_cast<size_t>(add_ellipsis ? (max_width - 3) : max_width);
            std::string out;
            out.reserve(text.size());

            size_t count = 0;
            bool in_escape = false;
            for (size_t i = 0; i < text.size();) {
                const unsigned char c = static_cast<unsigned char>(text[i]);
                if (c == '\033') {
                    in_escape = true;
                    out.push_back(text[i++]);
                    continue;
                }
                if (in_escape) {
                    out.push_back(text[i++]);
                    if (c == 'm') {
                        in_escape = false;
                    }
                    continue;
                }

                size_t len = 1;
                if ((c & 0xE0) == 0xC0) len = 2;
                else if ((c & 0xF0) == 0xE0) len = 3;
                else if ((c & 0xF8) == 0xF0) len = 4;
                if (i + len > text.size()) {
                    break;
                }
                if (count >= limit) {
                    break;
                }
                out.append(text.data() + i, len);
                i += len;
                ++count;
            }
            if (add_ellipsis) {
                out += "...";
            }
            return out;
        }

        std::vector<std::string> wrap_text(std::string_view text, int max_width, int max_lines) {
            std::vector<std::string> lines;
            if (text.empty() || max_width <= 0 || max_lines <= 0) {
                return lines;
            }

            bool truncated = false;
            auto push_line = [&](std::string line) {
                if (static_cast<int>(lines.size()) < max_lines) {
                    lines.push_back(std::move(line));
                } else {
                    truncated = true;
                }
            };

            for_each_line(text, [&](std::string_view para) {
                if (truncated) {
                    return;
                }
                if (para.empty()) {
                    push_line("");
                    return;
                }

                std::string current;
                size_t current_vis = 0;
                size_t i = 0;
                while (i < para.size()) {
                    while (i < para.size() && para[i] == ' ') {
                        ++i;
                    }
                    if (i >= para.size()) {
                        break;
                    }
                    size_t start = i;
                    while (i < para.size() && para[i] != ' ') {
                        ++i;
                    }
                    std::string_view word = para.substr(start, i - start);
                    size_t word_vis = TerminalUtils::get_visible_string_length(word);

                    if (current.empty()) {
                        if (static_cast<int>(word_vis) <= max_width) {
                            current.assign(word.data(), word.size());
                            current_vis = word_vis;
                        } else {
                            push_line(truncate_visible(word, max_width));
                            if (truncated) {
                                return;
                            }
                        }
                    } else if (static_cast<int>(current_vis + 1 + word_vis) <= max_width) {
                        current.push_back(' ');
                        current.append(word.data(), word.size());
                        current_vis += 1 + word_vis;
                    } else {
                        push_line(std::move(current));
                        current.clear();
                        current_vis = 0;
                        if (truncated) {
                            return;
                        }
                        if (static_cast<int>(word_vis) <= max_width) {
                            current.assign(word.data(), word.size());
                            current_vis = word_vis;
                        } else {
                            push_line(truncate_visible(word, max_width));
                            if (truncated) {
                                return;
                            }
                        }
                    }
                }
                if (!current.empty()) {
                    push_line(std::move(current));
                }
            });

            if (truncated && !lines.empty()) {
                if (max_width > 3) {
                    std::string base = truncate_visible(lines.back(), max_width - 3);
                    if (base.size() >= 3 && base.compare(base.size() - 3, 3, "...") == 0) {
                        lines.back() = std::move(base);
                    } else {
                        lines.back() = base + "...";
                    }
                } else {
                    lines.back() = truncate_visible(lines.back(), max_width);
                }
            }
            return lines;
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

        const SelectableItem* current_item = nullptr;
        if (current_state_ == NavigationState::ITEM_SELECTION && current_section_index_ < sections_.size()) {
            const auto& section = sections_[current_section_index_];
            if (auto [first, second] = get_current_page_bounds(); current_selection_index_ < (second - first)) {
                current_item = section.get_item(first + current_selection_index_);
            }
        }

        int content_width = get_effective_content_width(term_width);
        int left_padding = config_.layout.center_horizontally ? std::max(1, (term_width - content_width) / 2 + 1) : 1;

        const int footer_width = std::max(10, term_width - 4);
        std::string preview_desc;
        if (current_item) {
            preview_desc = current_item->description.empty() ? "No description provided" : current_item->description;
        } else if (current_state_ == NavigationState::MAIN_MENU) {
            const int per_page = config_.layout.paginate_sections ? config_.layout.sections_per_page
                                                                  : std::max(1, static_cast<int>(sections_.size()));
            const size_t global_index =
                static_cast<size_t>(current_section_page_ * per_page) + current_selection_index_;
            if (global_index < sections_.size()) {
                const auto& section = sections_[global_index];
                preview_desc = section.description.empty() ? "No description provided" : section.description;
            } else {
                preview_desc = "No section selected";
            }
        } else {
            preview_desc = config_.text.empty_section_message;
        }
        const int desc_rows = static_cast<int>(wrap_text(preview_desc, footer_width, 3).size());
        int help_rows = 0;
        if (config_.text.show_help_text) {
            std::string help_text = (current_state_ == NavigationState::MAIN_MENU) ? config_.text.help_text_sections
                                                                                   : config_.text.help_text_items;
            if ((current_state_ == NavigationState::MAIN_MENU && config_.layout.paginate_sections &&
                 config_.text.show_page_numbers) ||
                (current_state_ == NavigationState::ITEM_SELECTION && config_.text.show_page_numbers)) {
                help_text += " | " + get_page_info_string();
            }
            help_rows = static_cast<int>(wrap_text(help_text, footer_width, 2).size());
        }
        const int footer_reserved = desc_rows + (help_rows > 0 ? help_rows + 1 : 0) + 2;
        const int avail_height = std::max(4, term_height - footer_reserved);

        const int total_height = get_effective_content_height();
        const int box_height = std::max(4, std::min(total_height, avail_height));
        int start_row = config_.layout.center_vertically ? std::max(1, (avail_height - box_height) / 2 + 1) : 1;

        int box_bottom_row = start_row + box_height - 1;
        if (config_.layout.show_borders) {
            content_width = std::max(10, content_width - 2);
            left_padding = std::max(1, left_padding - 1);
            draw_border(start_row, left_padding, content_width + 2, box_height);

            left_padding += 2;
            content_width = std::max(6, content_width - 2);
            start_row += 1;
            box_bottom_row -= 1;
        }

        const int vpad = std::min(config_.layout.vertical_padding, std::max(0, (box_bottom_row - start_row - 4) / 2));
        start_row += vpad;
        const int max_item_rows = std::max(1, box_bottom_row - (start_row + 3) + 1);

        if (current_state_ == NavigationState::MAIN_MENU) {
            render_section_selection(start_row, left_padding, content_width, max_item_rows);
        } else {
            render_item_selection(start_row, left_padding, content_width, max_item_rows);
        }

        render_footer(term_height, 3, footer_width, current_item);
        framebuffer_.present();
        needs_redraw_ = false;
    }

    void NavigationTUI::render_header(int, const int content_width, const std::string& title) {
        const std::string fit_title = truncate_visible(title, content_width);
        const std::string centered_title = center_string(fit_title, content_width).content;
        const std::string separator =
            center_string(std::string(TerminalUtils::get_visible_string_length(fit_title), '='), content_width).content;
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

    void NavigationTUI::render_section_selection(const int start_row, const int left_padding, const int content_width,
                                                 const int max_rows) {
        const CellStyle header_st = FrameBuffer::style_from_color(config_.theme.palette.header_text, config_.theme.use_colors);
        const CellStyle sep_st = FrameBuffer::style_from_color(config_.theme.palette.header_border, config_.theme.use_colors);
        const CellStyle sel_st = FrameBuffer::style_from_color(config_.theme.palette.selected_item, config_.theme.use_colors);
        const CellStyle norm_st = FrameBuffer::style_from_color(config_.theme.palette.section_name, config_.theme.use_colors);

        const std::string fit_title = truncate_visible(config_.text.section_selection_title, content_width);
        framebuffer_.put_text(start_row - 1, left_padding - 1, center_string(fit_title, content_width).content, header_st);
        framebuffer_.put_text(
            start_row, left_padding - 1,
            center_string(std::string(TerminalUtils::get_visible_string_length(fit_title), '='), content_width).content,
            sep_st);

        const int per_page = config_.layout.paginate_sections ? config_.layout.sections_per_page
                                                              : std::max(1, static_cast<int>(sections_.size()));
        const int start_index = config_.layout.paginate_sections ? (current_section_page_ * per_page) : 0;
        const int end_index = std::min(start_index + per_page, static_cast<int>(sections_.size()));
        const int items_on_page = end_index - start_index;
        const int items_start_row = start_row + 3;
        if (items_on_page <= 0) {
            framebuffer_.put_text(items_start_row - 1, left_padding - 1,
                                  center_string(truncate_visible(config_.text.empty_section_message, content_width),
                                                content_width)
                                      .content,
                                  norm_st);
            return;
        }
        const size_t highlight_v_w = TerminalUtils::get_visible_string_length(config_.theme.highlighted_prefix);

        struct SectionRow {
            std::string text;
            bool is_selected;
        };
        std::vector<SectionRow> rows;
        const int visible_count = std::min(items_on_page, std::max(1, max_rows));
        rows.reserve(static_cast<size_t>(visible_count));
        size_t max_v_width = 0;

        for (int i = 0; i < visible_count; ++i) {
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
            const std::string highlight =
                is_selected ? config_.theme.highlighted_prefix : std::string(highlight_v_w, ' ');
            std::string fitted = truncate_visible(highlight + display_text, content_width);
            max_v_width = std::max(max_v_width, TerminalUtils::get_visible_string_length(fitted));
            rows.push_back({std::move(fitted), is_selected});
        }

        const int block_offset = (config_.layout.center_horizontally && content_width > static_cast<int>(max_v_width))
            ? (content_width - static_cast<int>(max_v_width)) / 2
            : 0;
        const bool use_gradient =
            config_.theme.gradient_enabled && config_.theme.gradient_preset != extras::GradientPreset::NONE();

        for (size_t i = 0; i < rows.size(); ++i) {
            const auto& row = rows[i];
            const int draw_row = items_start_row + static_cast<int>(i);
            const int draw_col = left_padding + block_offset;

            if (row.is_selected && use_gradient) {
                apply_gradient_text(row.text, draw_row, draw_col);
            } else {
                framebuffer_.put_text(draw_row - 1, draw_col - 1, row.text, row.is_selected ? sel_st : norm_st);
            }
        }
    }

    void NavigationTUI::render_item_selection(const int start_row, const int left_padding, const int content_width,
                                              const int max_rows) {
        if (current_section_index_ >= sections_.size()) {
            return;
        }

        const auto& section = sections_[current_section_index_];
        const std::string fit_title = truncate_visible(config_.text.item_selection_prefix + section.name, content_width);
        const CellStyle header_st = FrameBuffer::style_from_color(config_.theme.palette.header_text, config_.theme.use_colors);
        const CellStyle sep_st = FrameBuffer::style_from_color(config_.theme.palette.header_border, config_.theme.use_colors);
        const CellStyle sel_st = FrameBuffer::style_from_color(config_.theme.palette.selected_item, config_.theme.use_colors);
        const CellStyle unsel_st = FrameBuffer::style_from_color(config_.theme.palette.unselected_item, config_.theme.use_colors);

        framebuffer_.put_text(start_row - 1, left_padding - 1, center_string(fit_title, content_width).content, header_st);
        framebuffer_.put_text(
            start_row, left_padding - 1,
            center_string(std::string(TerminalUtils::get_visible_string_length(fit_title), '='), content_width).content,
            sep_st);

        const int items_start_row = start_row + 3;
        if (section.empty()) {
            framebuffer_.put_text(items_start_row - 1, left_padding - 1,
                                  center_string(truncate_visible(config_.text.empty_section_message, content_width),
                                                content_width)
                                      .content,
                                  unsel_st);
            return;
        }

        struct ItemRow {
            std::string display_text;
            bool is_selected;
        };
        std::vector<ItemRow> items;
        size_t max_v_width = 0;

        auto [first, second] = get_current_page_bounds();
        const size_t visible_count = std::min(second - first, static_cast<size_t>(std::max(1, max_rows)));
        items.reserve(visible_count);
        for (size_t idx = 0; idx < visible_count; ++idx) {
            const auto* item = section.get_item(first + idx);
            if (!item) {
                continue;
            }
            const bool is_selected = idx == current_selection_index_;
            std::string display_text = truncate_visible(format_item_with_theme(*item, is_selected), content_width);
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
        std::vector<std::string> help_lines;
        if (config_.text.show_help_text) {
            std::string help_text = (current_state_ == NavigationState::MAIN_MENU) ? config_.text.help_text_sections
                                                                                   : config_.text.help_text_items;
            if ((current_state_ == NavigationState::MAIN_MENU && config_.layout.paginate_sections &&
                 config_.text.show_page_numbers) ||
                (current_state_ == NavigationState::ITEM_SELECTION && config_.text.show_page_numbers)) {
                help_text += " | " + get_page_info_string();
            }
            help_lines = wrap_text(help_text, content_width, 2);
        }

        const auto desc_lines = wrap_text(description, content_width, 3);

        int help_top_row = term_height;
        if (!help_lines.empty()) {
            help_top_row = std::max(1, term_height - static_cast<int>(help_lines.size()));
            for (size_t i = 0; i < help_lines.size(); ++i) {
                const std::string line = center_string(help_lines[i], content_width).content;
                framebuffer_.put_text(help_top_row - 1 + static_cast<int>(i), left_padding - 1, line, footer_st);
            }
        }

        if (!desc_lines.empty()) {
            const int desc_bottom = help_lines.empty() ? (term_height - 1) : std::max(1, help_top_row - 2);
            int desc_row = std::max(1, desc_bottom - static_cast<int>(desc_lines.size()) + 1);
            for (const auto& raw_line : desc_lines) {
                const std::string line = center_string(raw_line, content_width).content;
                framebuffer_.put_text(desc_row - 1, left_padding - 1, line);
                ++desc_row;
            }
        }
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
