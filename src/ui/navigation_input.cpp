#include <cctype>
#include "core/terminal.hpp"
#include "rebuildtui.hpp"

namespace tui {

    namespace {
        char to_lower_ascii(char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); }
        bool is_digit_ascii(char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; }
    } // namespace

    void NavigationTUI::process_events() {
        if (auto [t_height, t_width] = TerminalManager::get_terminal_size();
            t_width != previous_width_ || t_height != previous_height_) {
            previous_width_ = t_width;
            previous_height_ = t_height;
            needs_redraw_ = true;
        }

        while (auto key_event = TerminalManager::get_key_input()) {
            if (key_event->key == Key::RESIZE) {
                auto [t_height, t_width] = TerminalManager::get_terminal_size();
                previous_width_ = t_width;
                previous_height_ = t_height;
                needs_redraw_ = true;
                continue;
            }
            handle_input(key_event->key, key_event->character);
            if (!running_) {
                break;
            }
        }
    }

    void NavigationTUI::handle_input(const Key key, const char character) {
        if (key == Key::NORMAL && to_lower_ascii(character) == to_lower_ascii(config_.keys.quit_key)) {
            exit(RunResult::Cancelled);
            return;
        }

        if (key == Key::F10) {
            exit(RunResult::Confirmed);
            return;
        }

        if (on_custom_command_ && character != '\0' && on_custom_command_(character, current_state_)) {
            needs_redraw_ = true;
            return;
        }

        if (key == Key::NORMAL && config_.keys.confirm_key != '\0' &&
            to_lower_ascii(character) == to_lower_ascii(config_.keys.confirm_key)) {
            exit(RunResult::Confirmed);
            return;
        }

        handle_item_input(key, character);
    }

    void NavigationTUI::handle_item_input(const Key key, const char character) {
        switch (key) {
        case Key::ESCAPE:
            if (current_state_ == NavigationState::MAIN_MENU) {
                exit(RunResult::Cancelled);
            } else {
                return_to_sections();
            }
            break;

        case Key::ARROW_UP:
            move_selection_up();
            break;

        case Key::ARROW_DOWN:
            move_selection_down();
            break;

        case Key::ARROW_LEFT:
            previous_page();
            break;

        case Key::ARROW_RIGHT:
            next_page();
            break;

        case Key::SPACE:
            toggle_current_item();
            break;

        case Key::ENTER:
            if (current_state_ == NavigationState::ITEM_SELECTION) {
                toggle_current_item();
            } else if (current_state_ == NavigationState::MAIN_MENU) {
                select_current_item();
            }
            break;

        case Key::NORMAL: {
            const char low = to_lower_ascii(character);
            if (config_.enable_vim_keys) {
                if (low == 'j') {
                    move_selection_down();
                    return;
                }
                if (low == 'k') {
                    move_selection_up();
                    return;
                }
                if (low == 'h') {
                    previous_page();
                    return;
                }
                if (low == 'l') {
                    next_page();
                    return;
                }
            }

            if (current_state_ == NavigationState::ITEM_SELECTION) {
                if (low == to_lower_ascii(config_.keys.back_key)) {
                    return_to_sections();
                } else if (low == to_lower_ascii(config_.keys.select_all_key)) {
                    if (current_section_index_ < sections_.size()) {
                        sections_[current_section_index_].select_all();
                        needs_redraw_ = true;
                    }
                } else if (low == to_lower_ascii(config_.keys.select_none_key)) {
                    if (current_section_index_ < sections_.size()) {
                        sections_[current_section_index_].clear_selections();
                        needs_redraw_ = true;
                    }
                } else if (config_.enable_quick_select && is_digit_ascii(character)) {
                    handle_number_input(character);
                }
            } else if (current_state_ == NavigationState::MAIN_MENU && config_.enable_quick_select &&
                       is_digit_ascii(character)) {
                handle_number_input(character);
            }
            break;
        }

        default:
            break;
        }
    }

    void NavigationTUI::move_selection_up() {
        if (current_state_ == NavigationState::MAIN_MENU) {
            if (current_selection_index_ > 0) {
                current_selection_index_--;
            } else if (current_section_page_ > 0) {
                go_to_section_page(current_section_page_ - 1);
                const int on_page = get_sections_on_current_page();
                current_selection_index_ = (on_page > 0) ? static_cast<size_t>(on_page - 1) : 0;
            }
        } else {
            if (current_selection_index_ > 0) {
                current_selection_index_--;
            } else if (current_page_ > 0) {
                go_to_page(current_page_ - 1);
                auto [first, second] = get_current_page_bounds();
                current_selection_index_ = (second > first) ? (second - first - 1) : 0;
            }
        }
        needs_redraw_ = true;
    }

    void NavigationTUI::move_selection_down() {
        if (current_state_ == NavigationState::MAIN_MENU) {
            const int items_on_page = get_sections_on_current_page();
            const int total_pages = calculate_total_pages();

            if (items_on_page > 0 && static_cast<int>(current_selection_index_) + 1 < items_on_page) {
                current_selection_index_++;
            } else if (current_section_page_ < total_pages - 1) {
                go_to_section_page(current_section_page_ + 1);
                current_selection_index_ = 0;
            }
        } else {
            auto [first, second] = get_current_page_bounds();
            const size_t items_on_page = second - first;

            if (items_on_page > 0 && current_selection_index_ + 1 < items_on_page) {
                current_selection_index_++;
            } else if (const int total_pages = calculate_total_pages(); current_page_ < total_pages - 1) {
                go_to_page(current_page_ + 1);
                current_selection_index_ = 0;
            }
        }
        needs_redraw_ = true;
    }

    void NavigationTUI::select_current_item() {
        if (current_state_ == NavigationState::MAIN_MENU) {
            const int per_page = config_.layout.paginate_sections ? config_.layout.sections_per_page
                                                                  : std::max(1, static_cast<int>(sections_.size()));
            const size_t global_index =
                static_cast<size_t>(current_section_page_ * per_page) + current_selection_index_;
            if (global_index < sections_.size()) {
                enter_section(global_index);
            }
        } else {
            toggle_current_item();
        }
    }

    void NavigationTUI::toggle_current_item() {
        if (current_state_ == NavigationState::ITEM_SELECTION && current_section_index_ < sections_.size()) {
            auto [start, end] = get_current_page_bounds();
            if (start + current_selection_index_ < end) {
                const size_t global_index = start + current_selection_index_;
                if (sections_[current_section_index_].toggle_item(global_index)) {
                    if (on_item_toggled_) {
                        if (const auto* item = sections_[current_section_index_].get_item(global_index)) {
                            on_item_toggled_(current_section_index_, global_index, item->selected);
                        }
                    }
                    needs_redraw_ = true;
                }
            }
        }
    }

    void NavigationTUI::handle_number_input(const char digit) {
        const int number = digit - '0';
        if (number <= 0) {
            return;
        }

        if (current_state_ == NavigationState::MAIN_MENU) {
            if (number <= static_cast<int>(sections_.size())) {
                const int global_index = number - 1;
                if (config_.layout.paginate_sections && config_.layout.sections_per_page > 0) {
                    current_section_page_ = global_index / config_.layout.sections_per_page;
                    current_selection_index_ = static_cast<size_t>(global_index % config_.layout.sections_per_page);
                } else {
                    current_section_page_ = 0;
                    current_selection_index_ = static_cast<size_t>(global_index);
                }
                enter_section(static_cast<size_t>(global_index));
            } else if (config_.layout.paginate_sections && number <= calculate_total_pages()) {
                go_to_section_page(number - 1);
            }
        } else if (current_state_ == NavigationState::ITEM_SELECTION) {
            go_to_page(number - 1);
        }
    }

} // namespace tui
