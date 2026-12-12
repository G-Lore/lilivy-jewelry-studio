// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace lilivy::core {

/// What a gem is made of: a mineral, one of its gem varieties, or a
/// laboratory-grown simulant.
enum class GemMaterial : std::uint8_t {
    Diamond,
    Moissanite,
    CubicZirconia,
    Ruby,
    Sapphire,
    Emerald,
    Aquamarine,
    Spinel,
    Topaz,
    Quartz,
    Garnet,
    Tourmaline,
    Peridot,
    Tanzanite,
};

/// What the table says of one gem material.
struct GemMaterialFacts {
    GemMaterial material;
    /// Its name in a command and in a document file: `cubic-zirconia`.
    std::string_view key;
    /// Specific gravity: grams per cubic centimetre. What a carat estimate
    /// weighs the volume by.
    double specific_gravity;
    /// The lowest refractive index the source prints for the material (the
    /// first reading on a refractometer). Kept for rendering (ROADMAP M5).
    double refractive_index;
    /// Dispersion, the B–G interval (nG − nB) gemmology quotes. Kept for
    /// rendering (ROADMAP M5).
    double dispersion;
};

/// Every gem material, in enum order. A natural stone's density and
/// refractive index vary with its composition, so each source prints a
/// range; a specific gravity here is the value commonly quoted, which lies
/// in that range, and a refractive index is the range's low end. Sources:
/// - Specific gravity: International Gem Society, "Specific Gravity Values
///   of Selected Gems", updated 2025-04-27
///   (https://gemsociety.org/article/select-gems-ordered-density): Diamond
///   3.50-3.53, Moissanite 3.10-3.22 (3.22 is the lab-grown stone's),
///   Cubic zirconia 5.50-6.00, Ruby 3.97-4.05, Sapphire 3.95-4.03,
///   Emerald 2.67-2.78, Aquamarine 2.68-2.74, Spinel 3.54-3.63, Topaz
///   3.49-3.57, Quartz 2.65, Almandine garnet 3.93-4.30, Tourmaline
///   2.82-3.90, Peridot 3.28-4.39, Tanzanite 3.35.
/// - Refractive index: International Gem Society, "Refractive Indices and
///   Double Refraction of Selected Gems", updated 2025-04-03
///   (https://gemsociety.org/article/table-refractive-index-double-refraction-gems):
///   Diamond 2.417-2.419, Cubic zirconia 2.150-2.180, Ruby and Sapphire
///   1.762-1.778, Emerald 1.565-1.602, Aquamarine 1.564-1.596, Spinel
///   1.712-1.762, Topaz 1.609-1.643, Quartz 1.544-1.553, Almandine garnet
///   1.770-1.820, Tourmaline 1.614-1.666, Peridot 1.650-1.703, Tanzanite
///   1.691-1.700. Moissanite, which that table leaves out: K. Nassau,
///   S. F. McClure, S. Elen and J. E. Shigley, "Synthetic Moissanite: A New
///   Diamond Substitute", Gems & Gemology 33(4), 1997, 2.648-2.691.
/// - Dispersion: LibreTexts Gemology (from the Gemology Project), "7.16:
///   Dispersion"
///   (https://geo.libretexts.org/Bookshelves/Geology/Gemology/07%3A_Optical_Properties_of_Gemstones/7.16%3A_Dispersion):
///   Diamond 0.044, Moissanite 0.104, Corundum 0.018 (ruby, sapphire),
///   Beryl 0.014 (emerald, aquamarine), Spinel 0.020, Topaz 0.014, Quartz
///   0.013, Garnet Almandite 0.027, Tourmaline 0.017, Peridot 0.020. The
///   same book's "14.07: Synthetic Cubic Zirconia", 0.060, and "16.7.01:
///   Tanzanite", 0.012, for the two that table leaves out.
/// "Garnet" is almandine, the commonest garnet in jewellery; the group's
/// other species are lighter (pyrope 3.62-3.87).
inline constexpr std::array kGemMaterials{
    GemMaterialFacts{.material = GemMaterial::Diamond,
                     .key = "diamond",
                     .specific_gravity = 3.52,
                     .refractive_index = 2.417,
                     .dispersion = 0.044},
    GemMaterialFacts{.material = GemMaterial::Moissanite,
                     .key = "moissanite",
                     .specific_gravity = 3.22,
                     .refractive_index = 2.648,
                     .dispersion = 0.104},
    GemMaterialFacts{.material = GemMaterial::CubicZirconia,
                     .key = "cubic-zirconia",
                     .specific_gravity = 5.80,
                     .refractive_index = 2.150,
                     .dispersion = 0.060},
    GemMaterialFacts{.material = GemMaterial::Ruby,
                     .key = "ruby",
                     .specific_gravity = 4.00,
                     .refractive_index = 1.762,
                     .dispersion = 0.018},
    GemMaterialFacts{.material = GemMaterial::Sapphire,
                     .key = "sapphire",
                     .specific_gravity = 4.00,
                     .refractive_index = 1.762,
                     .dispersion = 0.018},
    GemMaterialFacts{.material = GemMaterial::Emerald,
                     .key = "emerald",
                     .specific_gravity = 2.72,
                     .refractive_index = 1.565,
                     .dispersion = 0.014},
    GemMaterialFacts{.material = GemMaterial::Aquamarine,
                     .key = "aquamarine",
                     .specific_gravity = 2.70,
                     .refractive_index = 1.564,
                     .dispersion = 0.014},
    GemMaterialFacts{.material = GemMaterial::Spinel,
                     .key = "spinel",
                     .specific_gravity = 3.60,
                     .refractive_index = 1.712,
                     .dispersion = 0.020},
    GemMaterialFacts{.material = GemMaterial::Topaz,
                     .key = "topaz",
                     .specific_gravity = 3.53,
                     .refractive_index = 1.609,
                     .dispersion = 0.014},
    GemMaterialFacts{.material = GemMaterial::Quartz,
                     .key = "quartz",
                     .specific_gravity = 2.65,
                     .refractive_index = 1.544,
                     .dispersion = 0.013},
    GemMaterialFacts{.material = GemMaterial::Garnet,
                     .key = "garnet",
                     .specific_gravity = 4.05,
                     .refractive_index = 1.770,
                     .dispersion = 0.027},
    GemMaterialFacts{.material = GemMaterial::Tourmaline,
                     .key = "tourmaline",
                     .specific_gravity = 3.06,
                     .refractive_index = 1.614,
                     .dispersion = 0.017},
    GemMaterialFacts{.material = GemMaterial::Peridot,
                     .key = "peridot",
                     .specific_gravity = 3.34,
                     .refractive_index = 1.650,
                     .dispersion = 0.020},
    GemMaterialFacts{.material = GemMaterial::Tanzanite,
                     .key = "tanzanite",
                     .specific_gravity = 3.35,
                     .refractive_index = 1.691,
                     .dispersion = 0.012},
};

/// What the table says of `material`.
[[nodiscard]] const GemMaterialFacts& facts(GemMaterial material) noexcept;

/// The material whose key is `key` (`cubic-zirconia`), letters in either
/// case; none if no material has it.
[[nodiscard]] std::optional<GemMaterial> parse_gem_material(std::string_view key) noexcept;

}  // namespace lilivy::core
