// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

#include "lilivy/core/colour.hpp"
#include "lilivy/ui/theme.hpp"

/// The five themes' colours (ADR029), as `docs/brand/README.md` lists them.
/// Dark, Light and Blue start from Visual Studio Code's Dark Modern, Light
/// Modern and Tomorrow Night Blue themes (MIT), changed for our roles.
namespace lilivy::ui::detail {

/// `rrggbb` as a colour.
constexpr core::Rgb tone(std::uint32_t rrggbb) noexcept {
    constexpr std::uint32_t kByte = 0xFF;
    constexpr unsigned kRedShift = 16;
    constexpr unsigned kGreenShift = 8;
    return {.red = static_cast<std::uint8_t>((rrggbb >> kRedShift) & kByte),
            .green = static_cast<std::uint8_t>((rrggbb >> kGreenShift) & kByte),
            .blue = static_cast<std::uint8_t>(rrggbb & kByte)};
}

struct TokenColour {
    Token token;
    core::Rgb rgb;
};

/// A theme's colours, in the order `Token` declares them (checked below).
using ThemeColours = std::array<TokenColour, kTokens.size()>;

inline constexpr ThemeColours kGreenColours{{
    {.token = Token::BgWindow, .rgb = tone(0x14180F)},
    {.token = Token::BgPanel, .rgb = tone(0x1E2416)},
    {.token = Token::BgRaised, .rgb = tone(0x262D1C)},
    {.token = Token::BgInput, .rgb = tone(0x171C11)},
    {.token = Token::BgHover, .rgb = tone(0x323B25)},
    {.token = Token::BgPressed, .rgb = tone(0x3D482D)},
    {.token = Token::BgSelected, .rgb = tone(0x4E5E2E)},
    {.token = Token::BorderSubtle, .rgb = tone(0x39432B)},
    {.token = Token::BorderControl, .rgb = tone(0x707E55)},
    {.token = Token::TextPrimary, .rgb = tone(0xF2ECD0)},
    {.token = Token::TextSecondary, .rgb = tone(0xBDB99C)},
    {.token = Token::TextTertiary, .rgb = tone(0x9A9C80)},
    {.token = Token::TextDisabled, .rgb = tone(0x6B6F58)},
    {.token = Token::Accent, .rgb = tone(0x9AAA65)},
    {.token = Token::AccentStrong, .rgb = tone(0xA6B370)},
    {.token = Token::AccentDim, .rgb = tone(0x7D914D)},
    {.token = Token::Danger, .rgb = tone(0xE5786A)},
    {.token = Token::Warning, .rgb = tone(0xD4AF37)},
    {.token = Token::ViewBackground, .rgb = tone(0x2A2E28)},
    {.token = Token::ViewEdge, .rgb = tone(0x0F0F12)},
    {.token = Token::ViewOutline, .rgb = tone(0xE0E0E0)},
    {.token = Token::ViewHighlight, .rgb = tone(0xFFD600)},
    {.token = Token::ViewPicked, .rgb = tone(0xFF4500)},
    {.token = Token::ViewSnap, .rgb = tone(0xFFD000)},
    {.token = Token::ViewGridMinor, .rgb = tone(0x353A32)},
    {.token = Token::ViewGridMajor, .rgb = tone(0x4C5348)},
    {.token = Token::ViewAxisX, .rgb = tone(0xA8443F)},
    {.token = Token::ViewAxisY, .rgb = tone(0x4C8A4C)},
    {.token = Token::ViewHandleX, .rgb = tone(0xE63838)},
    {.token = Token::ViewHandleY, .rgb = tone(0x4DCC4D)},
    {.token = Token::ViewHandleZ, .rgb = tone(0x4D80FF)},
}};

inline constexpr ThemeColours kDarkColours{{
    {.token = Token::BgWindow, .rgb = tone(0x141414)},
    {.token = Token::BgPanel, .rgb = tone(0x1F1F1F)},
    {.token = Token::BgRaised, .rgb = tone(0x181818)},
    {.token = Token::BgInput, .rgb = tone(0x2A2A2A)},
    {.token = Token::BgHover, .rgb = tone(0x2F2F2F)},
    {.token = Token::BgPressed, .rgb = tone(0x3C3C3C)},
    {.token = Token::BgSelected, .rgb = tone(0x04395E)},
    {.token = Token::BorderSubtle, .rgb = tone(0x3A3A3A)},
    {.token = Token::BorderControl, .rgb = tone(0x808080)},
    {.token = Token::TextPrimary, .rgb = tone(0xE0E0E0)},
    {.token = Token::TextSecondary, .rgb = tone(0xB8B8B8)},
    {.token = Token::TextTertiary, .rgb = tone(0x989898)},
    {.token = Token::TextDisabled, .rgb = tone(0x6E6E6E)},
    {.token = Token::Accent, .rgb = tone(0x4DAAFC)},
    {.token = Token::AccentStrong, .rgb = tone(0x7CC1FF)},
    {.token = Token::AccentDim, .rgb = tone(0x2B7CC4)},
    {.token = Token::Danger, .rgb = tone(0xF48771)},
    {.token = Token::Warning, .rgb = tone(0xD4AF37)},
    {.token = Token::ViewBackground, .rgb = tone(0x2B2D2F)},
    {.token = Token::ViewEdge, .rgb = tone(0x0F0F12)},
    {.token = Token::ViewOutline, .rgb = tone(0xE0E0E0)},
    {.token = Token::ViewHighlight, .rgb = tone(0xFFD600)},
    {.token = Token::ViewPicked, .rgb = tone(0xFF6A33)},
    {.token = Token::ViewSnap, .rgb = tone(0xFFD000)},
    {.token = Token::ViewGridMinor, .rgb = tone(0x373A3C)},
    {.token = Token::ViewGridMajor, .rgb = tone(0x4F5356)},
    {.token = Token::ViewAxisX, .rgb = tone(0xB04A45)},
    {.token = Token::ViewAxisY, .rgb = tone(0x4F914F)},
    {.token = Token::ViewHandleX, .rgb = tone(0xE63838)},
    {.token = Token::ViewHandleY, .rgb = tone(0x4DCC4D)},
    {.token = Token::ViewHandleZ, .rgb = tone(0x4D80FF)},
}};

inline constexpr ThemeColours kLightColours{{
    {.token = Token::BgWindow, .rgb = tone(0xE5E5E5)},
    {.token = Token::BgPanel, .rgb = tone(0xF8F8F8)},
    {.token = Token::BgRaised, .rgb = tone(0xEFEFEF)},
    {.token = Token::BgInput, .rgb = tone(0xFFFFFF)},
    {.token = Token::BgHover, .rgb = tone(0xE4E4E4)},
    {.token = Token::BgPressed, .rgb = tone(0xD6D6D6)},
    {.token = Token::BgSelected, .rgb = tone(0xC5DDF3)},
    {.token = Token::BorderSubtle, .rgb = tone(0xD0D0D0)},
    {.token = Token::BorderControl, .rgb = tone(0x808080)},
    {.token = Token::TextPrimary, .rgb = tone(0x1E1E1E)},
    {.token = Token::TextSecondary, .rgb = tone(0x4A4A4A)},
    {.token = Token::TextTertiary, .rgb = tone(0x666666)},
    {.token = Token::TextDisabled, .rgb = tone(0x929292)},
    {.token = Token::Accent, .rgb = tone(0x005FB8)},
    {.token = Token::AccentStrong, .rgb = tone(0x004A91)},
    {.token = Token::AccentDim, .rgb = tone(0x3B82C4)},
    {.token = Token::Danger, .rgb = tone(0xAD0707)},
    {.token = Token::Warning, .rgb = tone(0x7A5C00)},
    {.token = Token::ViewBackground, .rgb = tone(0xD5D9DD)},
    {.token = Token::ViewEdge, .rgb = tone(0x2A2A2E)},
    {.token = Token::ViewOutline, .rgb = tone(0x2A2A2E)},
    {.token = Token::ViewHighlight, .rgb = tone(0x8A3B00)},
    {.token = Token::ViewPicked, .rgb = tone(0xB00020)},
    {.token = Token::ViewSnap, .rgb = tone(0x7A4A00)},
    {.token = Token::ViewGridMinor, .rgb = tone(0xC2C7CC)},
    {.token = Token::ViewGridMajor, .rgb = tone(0xA2A8AE)},
    {.token = Token::ViewAxisX, .rgb = tone(0xB8443F)},
    {.token = Token::ViewAxisY, .rgb = tone(0x3F8A3F)},
    {.token = Token::ViewHandleX, .rgb = tone(0xD93030)},
    {.token = Token::ViewHandleY, .rgb = tone(0x278427)},
    {.token = Token::ViewHandleZ, .rgb = tone(0x2F6BE0)},
}};

inline constexpr ThemeColours kGrayColours{{
    {.token = Token::BgWindow, .rgb = tone(0x3A3A3A)},
    {.token = Token::BgPanel, .rgb = tone(0x535353)},
    {.token = Token::BgRaised, .rgb = tone(0x484848)},
    {.token = Token::BgInput, .rgb = tone(0x3F3F3F)},
    {.token = Token::BgHover, .rgb = tone(0x5E5E5E)},
    {.token = Token::BgPressed, .rgb = tone(0x6C6C6C)},
    {.token = Token::BgSelected, .rgb = tone(0x2F5F8F)},
    {.token = Token::BorderSubtle, .rgb = tone(0x6B6B6B)},
    {.token = Token::BorderControl, .rgb = tone(0xA8A8A8)},
    {.token = Token::TextPrimary, .rgb = tone(0xF5F5F5)},
    {.token = Token::TextSecondary, .rgb = tone(0xDADADA)},
    {.token = Token::TextTertiary, .rgb = tone(0xD0D0D0)},
    {.token = Token::TextDisabled, .rgb = tone(0x9E9E9E)},
    {.token = Token::Accent, .rgb = tone(0x9CCBFF)},
    {.token = Token::AccentStrong, .rgb = tone(0xB8DAFF)},
    {.token = Token::AccentDim, .rgb = tone(0x7FB0E6)},
    {.token = Token::Danger, .rgb = tone(0xFFCAC2)},
    {.token = Token::Warning, .rgb = tone(0xF2D16B)},
    {.token = Token::ViewBackground, .rgb = tone(0x5C5C5C)},
    {.token = Token::ViewEdge, .rgb = tone(0x1A1A1C)},
    {.token = Token::ViewOutline, .rgb = tone(0xF5F5F5)},
    {.token = Token::ViewHighlight, .rgb = tone(0xFFE34D)},
    {.token = Token::ViewPicked, .rgb = tone(0xFFC2A8)},
    {.token = Token::ViewSnap, .rgb = tone(0xFFE100)},
    {.token = Token::ViewGridMinor, .rgb = tone(0x696969)},
    {.token = Token::ViewGridMajor, .rgb = tone(0x838383)},
    {.token = Token::ViewAxisX, .rgb = tone(0xE89A95)},
    {.token = Token::ViewAxisY, .rgb = tone(0x92D092)},
    {.token = Token::ViewHandleX, .rgb = tone(0xFF918A)},
    {.token = Token::ViewHandleY, .rgb = tone(0x5AD15A)},
    {.token = Token::ViewHandleZ, .rgb = tone(0x8AB4FF)},
}};

inline constexpr ThemeColours kBlueColours{{
    {.token = Token::BgWindow, .rgb = tone(0x001126)},
    {.token = Token::BgPanel, .rgb = tone(0x001C40)},
    {.token = Token::BgRaised, .rgb = tone(0x001733)},
    {.token = Token::BgInput, .rgb = tone(0x002451)},
    {.token = Token::BgHover, .rgb = tone(0x0B3A73)},
    {.token = Token::BgPressed, .rgb = tone(0x154A8A)},
    {.token = Token::BgSelected, .rgb = tone(0x1F5596)},
    {.token = Token::BorderSubtle, .rgb = tone(0x173A66)},
    {.token = Token::BorderControl, .rgb = tone(0x6F93BF)},
    {.token = Token::TextPrimary, .rgb = tone(0xFFFFFF)},
    {.token = Token::TextSecondary, .rgb = tone(0xBBDAFF)},
    {.token = Token::TextTertiary, .rgb = tone(0x8FB4DE)},
    {.token = Token::TextDisabled, .rgb = tone(0x5C7BA3)},
    {.token = Token::Accent, .rgb = tone(0xBBDAFF)},
    {.token = Token::AccentStrong, .rgb = tone(0x99FFFF)},
    {.token = Token::AccentDim, .rgb = tone(0x8FB4DE)},
    {.token = Token::Danger, .rgb = tone(0xFF9DA4)},
    {.token = Token::Warning, .rgb = tone(0xFFEEAD)},
    {.token = Token::ViewBackground, .rgb = tone(0x1C2A3D)},
    {.token = Token::ViewEdge, .rgb = tone(0x0A0F16)},
    {.token = Token::ViewOutline, .rgb = tone(0xE0E0E0)},
    {.token = Token::ViewHighlight, .rgb = tone(0xFFD600)},
    {.token = Token::ViewPicked, .rgb = tone(0xFF7F50)},
    {.token = Token::ViewSnap, .rgb = tone(0xFFD000)},
    {.token = Token::ViewGridMinor, .rgb = tone(0x26364C)},
    {.token = Token::ViewGridMajor, .rgb = tone(0x3B506C)},
    {.token = Token::ViewAxisX, .rgb = tone(0xC25550)},
    {.token = Token::ViewAxisY, .rgb = tone(0x55995A)},
    {.token = Token::ViewHandleX, .rgb = tone(0xE63838)},
    {.token = Token::ViewHandleY, .rgb = tone(0x4DCC4D)},
    {.token = Token::ViewHandleZ, .rgb = tone(0x4D80FF)},
}};

struct ThemeRow {
    Theme theme;
    ThemeColours colours;
};

/// Each theme's colours, in the order `Theme` declares them.
inline constexpr std::array kThemeRows{
    ThemeRow{.theme = Theme::Green, .colours = kGreenColours},
    ThemeRow{.theme = Theme::Dark, .colours = kDarkColours},
    ThemeRow{.theme = Theme::Light, .colours = kLightColours},
    ThemeRow{.theme = Theme::Gray, .colours = kGrayColours},
    ThemeRow{.theme = Theme::Blue, .colours = kBlueColours},
};

constexpr bool in_order(const ThemeColours& colours) noexcept {
    return std::ranges::equal(colours, kTokens, {}, &TokenColour::token);
}

static_assert(std::ranges::equal(kThemeRows, kThemes, {}, &ThemeRow::theme),
              "kThemeRows lists the themes in declaration order");
static_assert(std::ranges::all_of(kThemeRows, in_order, &ThemeRow::colours),
              "each theme lists the tokens in declaration order");

}  // namespace lilivy::ui::detail
