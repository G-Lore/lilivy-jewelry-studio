// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/layer.hpp"

#include <gtest/gtest.h>

#include <expected>
#include <optional>
#include <string>

#include "lilivy/core/colour.hpp"
#include "lilivy/core/name.hpp"

namespace lilivy::core {
namespace {

constexpr Rgb kRed{.red = 255, .green = 0, .blue = 0};
constexpr Rgb kBlue{.red = 0, .green = 0, .blue = 255};

constexpr auto kUnused = [](LayerId) { return false; };

TEST(LayerTable, StartsWithTheDefaultLayerCurrent) {
    const LayerTable table;
    ASSERT_EQ(table.layers().size(), 1U);
    const Layer& only = table.layers().front();
    EXPECT_EQ(only.id, LayerTable::kDefaultLayer);
    EXPECT_EQ(only.name, "Default");
    EXPECT_EQ(only.colour, LayerTable::kDefaultColour);
    EXPECT_TRUE(only.visible);
    EXPECT_FALSE(only.locked);
    EXPECT_EQ(table.current(), LayerTable::kDefaultLayer);
}

TEST(LayerTable, AddGivesNewIdsInOrder) {
    LayerTable table;
    const auto stones = table.add("Stones", kRed);
    const auto metal = table.add("Metal", kBlue);
    ASSERT_TRUE(stones && metal);
    EXPECT_NE(*stones, *metal);
    EXPECT_NE(*stones, LayerTable::kDefaultLayer);
    ASSERT_EQ(table.layers().size(), 3U);
    EXPECT_EQ(table.layers()[1].name, "Stones");
    EXPECT_EQ(table.layers()[2].colour, kBlue);
    EXPECT_EQ(table.position(*metal), 2U);
}

TEST(LayerTable, NextIdIsTheIdTheNextAddGives) {
    LayerTable table;
    const LayerId first = table.next_id();
    EXPECT_NE(first, LayerTable::kDefaultLayer);
    const auto stones = table.add("Stones", kRed);
    ASSERT_TRUE(stones);
    EXPECT_EQ(*stones, first);
    const LayerId second = table.next_id();
    EXPECT_GT(second, first);

    // A rejected add mints nothing, and a removal frees nothing for reuse.
    EXPECT_FALSE(table.add("Stones", kBlue));
    EXPECT_EQ(table.next_id(), second);
    ASSERT_TRUE(table.remove(*stones, kUnused));
    EXPECT_EQ(table.next_id(), second);
    const auto metal = table.add("Metal", kBlue);
    ASSERT_TRUE(metal);
    EXPECT_EQ(*metal, second);
}

TEST(LayerTable, NamesAreNonEmptyAndUnique) {
    LayerTable table;
    EXPECT_EQ(table.add("", kRed), std::unexpected(LayerError::EmptyName));
    EXPECT_EQ(table.add("Default", kRed), std::unexpected(LayerError::DuplicateName));
    const auto stones = table.add("Stones", kRed);
    ASSERT_TRUE(stones);
    EXPECT_EQ(table.rename(*stones, "Default"), std::unexpected(LayerError::DuplicateName));
    EXPECT_EQ(table.rename(*stones, ""), std::unexpected(LayerError::EmptyName));
    // A layer keeps its own name.
    EXPECT_TRUE(table.rename(*stones, "Stones"));
    EXPECT_TRUE(table.rename(*stones, "Gems"));
    EXPECT_EQ(table.layer(*stones)->get().name, "Gems");
    EXPECT_EQ(table.layers().size(), 2U);
}

// What no design file can hold is no name, however it comes: typed, pasted
// or put back.
TEST(LayerTable, RefusesANameNoFileHolds) {
    LayerTable table;
    const auto stones = table.add("Stones", kRed);
    ASSERT_TRUE(stones);
    for (const std::string& name :
         {std::string{"a\tb"}, std::string{"a\nb"}, std::string{"gnir\xE2\x80\xAE"},
          std::string{"a\xFF"}, std::string(kNameCap + 1, 'a')}) {
        SCOPED_TRACE(name);
        EXPECT_EQ(table.add(name, kRed), std::unexpected(LayerError::BadName));
        EXPECT_EQ(table.rename(*stones, name), std::unexpected(LayerError::BadName));
    }
    EXPECT_EQ(table.layer(*stones)->get().name, "Stones");
    EXPECT_EQ(table.layers().size(), 2U);
    EXPECT_TRUE(table.rename(*stones, std::string(kNameCap, 'a')));
}

TEST(LayerTable, IdOfFindsALayerByItsExactName) {
    LayerTable table;
    const auto stones = table.add("Stones", kRed);
    ASSERT_TRUE(stones);
    EXPECT_EQ(table.id_of("Default"), LayerTable::kDefaultLayer);
    EXPECT_EQ(table.id_of("Stones"), *stones);
    EXPECT_EQ(table.id_of("stones"), std::nullopt);
    EXPECT_EQ(table.id_of("Stone"), std::nullopt);
    ASSERT_TRUE(table.rename(*stones, "Gems"));
    EXPECT_EQ(table.id_of("Stones"), std::nullopt);
    EXPECT_EQ(table.id_of("Gems"), *stones);
}

TEST(LayerTable, EditsOfAMissingLayerAreRejected) {
    LayerTable table;
    constexpr LayerId kMissing{42};
    EXPECT_EQ(table.layer(kMissing), std::unexpected(LayerError::NoSuchLayer));
    EXPECT_EQ(table.rename(kMissing, "x"), std::unexpected(LayerError::NoSuchLayer));
    EXPECT_EQ(table.set_colour(kMissing, kRed), std::unexpected(LayerError::NoSuchLayer));
    EXPECT_EQ(table.set_visible(kMissing, false), std::unexpected(LayerError::NoSuchLayer));
    EXPECT_EQ(table.set_locked(kMissing, true), std::unexpected(LayerError::NoSuchLayer));
    EXPECT_EQ(table.set_current(kMissing), std::unexpected(LayerError::NoSuchLayer));
    EXPECT_EQ(table.remove(kMissing, kUnused), std::unexpected(LayerError::NoSuchLayer));
    EXPECT_EQ(table.position(kMissing), std::nullopt);
    EXPECT_FALSE(table.is_visible(kMissing));
    EXPECT_FALSE(table.is_locked(kMissing));
}

TEST(LayerTable, RemovingTheLastLayerIsRejected) {
    LayerTable table;
    EXPECT_EQ(table.remove(LayerTable::kDefaultLayer, kUnused),
              std::unexpected(LayerError::LastLayer));
    EXPECT_EQ(table.layers().size(), 1U);
}

TEST(LayerTable, RemovingTheCurrentLayerIsRejected) {
    LayerTable table;
    const auto stones = table.add("Stones", kRed);
    ASSERT_TRUE(stones);
    ASSERT_TRUE(table.set_current(*stones));
    EXPECT_EQ(table.remove(*stones, kUnused), std::unexpected(LayerError::CurrentLayer));
    EXPECT_EQ(table.layers().size(), 2U);
}

TEST(LayerTable, RemovingALayerInUseIsRejected) {
    LayerTable table;
    const auto stones = table.add("Stones", kRed);
    ASSERT_TRUE(stones);
    std::optional<LayerId> asked;
    const auto in_use = [&](LayerId id) {
        asked = id;
        return true;
    };
    EXPECT_EQ(table.remove(*stones, in_use), std::unexpected(LayerError::InUse));
    EXPECT_EQ(asked, *stones);
    EXPECT_EQ(table.layers().size(), 2U);
}

TEST(LayerTable, RemoveAndRestoreKeepIdAndPlace) {
    LayerTable table;
    const auto stones = table.add("Stones", kRed);
    const auto metal = table.add("Metal", kBlue);
    ASSERT_TRUE(stones && metal);
    ASSERT_TRUE(table.set_locked(*stones, true));

    auto removed = table.remove(*stones, kUnused);
    ASSERT_TRUE(removed);
    EXPECT_EQ(removed->id, *stones);
    EXPECT_FALSE(table.layer(*stones));
    ASSERT_EQ(table.layers().size(), 2U);

    EXPECT_TRUE(table.restore(*removed, 1));
    ASSERT_EQ(table.layers().size(), 3U);
    EXPECT_EQ(table.layers()[1].id, *stones);
    EXPECT_TRUE(table.layers()[1].locked);
    EXPECT_EQ(table.restore(*removed, 1), std::unexpected(LayerError::IdTaken));

    // An id the table never gave out, as from another table, is refused:
    // a later add would mint it a second time.
    core::Layer foreign = *removed;
    foreign.id = LayerId{1000};
    foreign.name = "Foreign";
    EXPECT_EQ(table.restore(foreign, 1), std::unexpected(LayerError::UnknownId));
    EXPECT_EQ(table.layers().size(), 3U);

    // The id of a removed layer is never handed out again.
    ASSERT_TRUE(table.remove(*stones, kUnused));
    const auto gems = table.add("Gems", kRed);
    ASSERT_TRUE(gems);
    EXPECT_NE(*gems, *stones);
    EXPECT_NE(*gems, *metal);
}

TEST(LayerTable, HiddenLayerStaysInTheTable) {
    LayerTable table;
    const auto stones = table.add("Stones", kRed);
    ASSERT_TRUE(stones);
    ASSERT_TRUE(table.set_visible(*stones, false));
    EXPECT_EQ(table.layers().size(), 2U);
    EXPECT_TRUE(table.layer(*stones).has_value());
    EXPECT_FALSE(table.is_visible(*stones));
    EXPECT_TRUE(table.is_visible(LayerTable::kDefaultLayer));
    ASSERT_TRUE(table.set_visible(*stones, true));
    EXPECT_TRUE(table.is_visible(*stones));
}

TEST(LayerTable, ColourLockAndCurrentAreSet) {
    LayerTable table;
    const auto stones = table.add("Stones", kRed);
    ASSERT_TRUE(stones);
    ASSERT_TRUE(table.set_colour(*stones, kBlue));
    ASSERT_TRUE(table.set_locked(*stones, true));
    ASSERT_TRUE(table.set_current(*stones));
    EXPECT_EQ(table.layer(*stones)->get().colour, kBlue);
    EXPECT_TRUE(table.is_locked(*stones));
    EXPECT_EQ(table.current(), *stones);
}

}  // namespace
}  // namespace lilivy::core
