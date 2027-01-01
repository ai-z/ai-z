#pragma once

#include <aiz/config/config.h>
#include <aiz/i18n.h>

#include <array>
#include <string_view>

namespace aiz {

struct ColorThemeChoice {
  ColorTheme theme;
  std::string_view key;
  i18n::MsgId label;
};

// The picker and config file share one list, in display order.
inline constexpr std::array kColorThemes = {
    ColorThemeChoice{ColorTheme::TokyoNight, "tokyo-night", i18n::MsgId::ThemeTokyoNight},
    ColorThemeChoice{ColorTheme::CatppuccinMocha, "catppuccin-mocha", i18n::MsgId::ThemeCatppuccinMocha},
    ColorThemeChoice{ColorTheme::GruvboxDark, "gruvbox-dark", i18n::MsgId::ThemeGruvboxDark},
    ColorThemeChoice{ColorTheme::Nord, "nord", i18n::MsgId::ThemeNord},
    ColorThemeChoice{ColorTheme::Dracula, "dracula", i18n::MsgId::ThemeDracula},
    ColorThemeChoice{ColorTheme::RosePineDawn, "rose-pine-dawn", i18n::MsgId::ThemeRosePineDawn},
    ColorThemeChoice{ColorTheme::Classic, "classic", i18n::MsgId::ThemeClassic},
    ColorThemeChoice{ColorTheme::Colorful, "colorful", i18n::MsgId::ThemeColorful},
};

inline std::size_t colorThemeIndex(ColorTheme theme) {
  for (std::size_t i = 0; i < kColorThemes.size(); ++i)
    if (kColorThemes[i].theme == theme) return i;
  return 0;
}

}  // namespace aiz
