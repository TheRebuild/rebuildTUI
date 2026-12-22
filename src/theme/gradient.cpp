#include <algorithm>
#include <theme/colors.hpp>
#include <theme/gradient.hpp>

namespace tui::extras {
    GradientPreset GradientPreset::NONE() { return GradientPreset(PresetType::NONE); }
    GradientPreset GradientPreset::WARM_TO_COLD() { return GradientPreset(PresetType::WARM_TO_COLD); }
    GradientPreset GradientPreset::RED_TO_GREEN() { return GradientPreset(PresetType::RED_TO_GREEN); }
    GradientPreset GradientPreset::BLUE_TO_PURPLE() { return GradientPreset(PresetType::BLUE_TO_PURPLE); }
    GradientPreset GradientPreset::SUNSET() { return GradientPreset(PresetType::SUNSET); }
    GradientPreset GradientPreset::OCEAN() { return GradientPreset(PresetType::OCEAN); }
    GradientPreset GradientPreset::FOREST() { return GradientPreset(PresetType::FOREST); }
    GradientPreset GradientPreset::FIRE() { return GradientPreset(PresetType::FIRE); }
    GradientPreset GradientPreset::RAINBOW() { return GradientPreset(PresetType::RAINBOW); }
    GradientPreset GradientPreset::CUSTOM(uint8_t r, uint8_t g, uint8_t b) {
        return GradientPreset(PresetType::CUSTOM, {{r, g, b}});
    }
    GradientPreset GradientPreset::CUSTOM(const v_styles& colors) {
        return GradientPreset(PresetType::CUSTOM, colors);
    }

    GradientPreset::PresetType GradientPreset::type() const { return type_; }
    const v_styles& GradientPreset::custom_colors() const { return custom_colors_; }

    bool GradientPreset::operator==(const GradientPreset& other) const {
        return type_ == other.type_ && custom_colors_ == other.custom_colors_;
    }

    bool GradientPreset::operator!=(const GradientPreset& other) const { return !(*this == other); }

    std::vector<GradientColor> GradientColor::from_preset(const GradientPreset& preset, const int steps) {
        if (steps <= 0) {
            return {};
        }

#ifndef REBUILDTUI_ENABLE_GRADIENTS
        (void)preset;
        return std::vector<GradientColor>(static_cast<size_t>(steps), GradientColor{255, 255, 255});
#else
        std::vector<GradientColor> color_points;
        switch (preset.type()) {
        case GradientPreset::PresetType::WARM_TO_COLD:
            color_points = {GradientColor{255, 10, 0}, GradientColor{255, 255, 200}, GradientColor{100, 200, 255}};
            break;
        case GradientPreset::PresetType::RED_TO_GREEN:
            color_points = {GradientColor{255, 50, 50}, GradientColor{255, 255, 100}, GradientColor{50, 255, 50}};
            break;
        case GradientPreset::PresetType::BLUE_TO_PURPLE:
            color_points = {GradientColor{50, 100, 255}, GradientColor{150, 50, 255}, GradientColor{255, 50, 255}};
            break;
        case GradientPreset::PresetType::SUNSET:
            color_points = {GradientColor{255, 0, 100}, GradientColor{255, 100, 0}, GradientColor{150, 0, 255}};
            break;
        case GradientPreset::PresetType::OCEAN:
            color_points = {GradientColor{0, 50, 150}, GradientColor{0, 150, 255}, GradientColor{0, 255, 255}};
            break;
        case GradientPreset::PresetType::FOREST:
            color_points = {GradientColor{0, 100, 0}, GradientColor{50, 200, 50}, GradientColor{150, 255, 100}};
            break;
        case GradientPreset::PresetType::FIRE:
            color_points = {GradientColor{255, 0, 0}, GradientColor{255, 100, 0}, GradientColor{255, 255, 0}};
            break;
        case GradientPreset::PresetType::RAINBOW:
            color_points = {GradientColor{255, 0, 0},   GradientColor{255, 255, 0}, GradientColor{0, 255, 0},
                            GradientColor{0, 255, 255}, GradientColor{0, 0, 255},   GradientColor{255, 0, 255},
                            GradientColor{255, 0, 0}};
            break;
        case GradientPreset::PresetType::CUSTOM:
            if (preset.custom_colors().empty()) {
                color_points = {GradientColor{255, 255, 255}};
            } else {
                for (const auto& [r, g, b] : preset.custom_colors()) {
                    color_points.emplace_back(r, g, b);
                }
            }
            break;
        case GradientPreset::PresetType::NONE:
        default:
            return std::vector<GradientColor>(static_cast<size_t>(steps), GradientColor{255, 255, 255});
        }

        const int segments = static_cast<int>(color_points.size()) - 1;
        if (segments <= 0) {
            return std::vector<GradientColor>(static_cast<size_t>(steps), color_points.front());
        }

        std::vector<GradientColor> gradient;
        gradient.reserve(static_cast<size_t>(steps));

        for (int i = 0; i < steps; ++i) {
            const int scaled = (steps > 1) ? (i * segments * 256) / (steps - 1) : 0;
            const int seg = std::min(scaled / 256, segments - 1);
            const int t = (seg == segments - 1 && i == steps - 1) ? 256 : (scaled - seg * 256);

            auto [s_r, s_g, s_b] = color_points[static_cast<size_t>(seg)].get_color();
            auto [e_r, e_g, e_b] = color_points[static_cast<size_t>(seg + 1)].get_color();
            const auto lerp = [t](uint8_t a, uint8_t b) -> uint8_t {
                return static_cast<uint8_t>(static_cast<int>(a) + ((static_cast<int>(b) - static_cast<int>(a)) * t) / 256);
            };
            gradient.emplace_back(lerp(s_r, e_r), lerp(s_g, e_g), lerp(s_b, e_b));
        }

        return gradient;
#endif
    }

} // namespace tui::extras
