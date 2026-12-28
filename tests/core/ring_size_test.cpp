// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/ring_size.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <expected>
#include <initializer_list>
#include <limits>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lilivy::core {
namespace {

constexpr double kTolerance = 1e-9;
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kInfinity = std::numeric_limits<double>::infinity();

// Checks that the factory refused, before reading the error: calling
// .error() on an expected that holds a value is undefined behaviour, and
// would let a factory that wrongly accepts its input pass the test.
void expect_rejected(const std::expected<UsRingSize, RingSizeError>& result,
                     RingSizeError expected_error) {
    ASSERT_FALSE(result.has_value()) << "accepted, as size " << result->number();
    EXPECT_EQ(result.error(), expected_error);
}

TEST(UsRingSize, SizeSevenHasKnownDiameter) {
    const auto size = UsRingSize::from_number(7.0);
    ASSERT_TRUE(size.has_value());
    EXPECT_NEAR(size->inner_diameter().value(), 17.3196, kTolerance);
}

TEST(UsRingSize, CircumferenceIsPiTimesDiameter) {
    const auto size = UsRingSize::from_number(6.5);
    ASSERT_TRUE(size.has_value());
    EXPECT_NEAR(size->inner_circumference().value(),
                std::numbers::pi * size->inner_diameter().value(), kTolerance);
}

TEST(UsRingSize, RangeLimitsAreInclusive) {
    EXPECT_TRUE(UsRingSize::from_number(UsRingSize::kMinSize).has_value());
    EXPECT_TRUE(UsRingSize::from_number(UsRingSize::kMaxSize).has_value());
}

TEST(UsRingSize, RejectsOutOfRange) {
    expect_rejected(UsRingSize::from_number(-0.25), RingSizeError::OutOfRange);
    expect_rejected(UsRingSize::from_number(16.25), RingSizeError::OutOfRange);
}

TEST(UsRingSize, RejectsNonFinite) {
    expect_rejected(UsRingSize::from_number(kNaN), RingSizeError::NotFinite);
    expect_rejected(UsRingSize::from_number(kInfinity), RingSizeError::NotFinite);
}

TEST(UsRingSize, RejectsDiameterOutsideTheScale) {
    // Size 0 is 11.63 mm and size 16 is 24.6348 mm.
    expect_rejected(UsRingSize::from_inner_diameter(Millimetres{11.0}), RingSizeError::OutOfRange);
    expect_rejected(UsRingSize::from_inner_diameter(Millimetres{25.0}), RingSizeError::OutOfRange);
}

TEST(UsRingSize, RejectsNonFiniteDiameter) {
    expect_rejected(UsRingSize::from_inner_diameter(Millimetres{kNaN}), RingSizeError::NotFinite);
    expect_rejected(UsRingSize::from_inner_diameter(Millimetres{kInfinity}),
                    RingSizeError::NotFinite);
}

TEST(UsRingSize, DiameterRoundTrip) {
    constexpr int kQuartersInRange = 64;  // sizes 0 to 16 in quarter steps
    for (int quarter = 0; quarter <= kQuartersInRange; ++quarter) {
        const double number = static_cast<double>(quarter) * 0.25;
        const auto size = UsRingSize::from_number(number);
        ASSERT_TRUE(size.has_value());
        const auto back = UsRingSize::from_inner_diameter(size->inner_diameter());
        ASSERT_TRUE(back.has_value()) << "size " << number;
        EXPECT_NEAR(back->number(), number, kTolerance);
    }
}

// Tables checked against: the US scale's own rule (diameter 11.63 mm at
// size 0, 0.8128 mm a size); BS 6820:1987 (C = 40 mm round, 1.25 mm a
// letter); ISO 8653:2016 (the circumference itself); the JCS scale of
// Japanese jewellers' tables (1 = 13.00 mm across, 5 = 14.33, 16 = 18.00).
constexpr double kTableTolerance = 0.01;  // The tables give hundredths, rounded.

void expect_refused(const std::expected<RingSize, RingSizeError>& result,
                    RingSizeError expected_error) {
    ASSERT_FALSE(result.has_value()) << "accepted, as " << result->circumference().value() << " mm";
    EXPECT_EQ(result.error(), expected_error);
}

/// The size the test expects to have been made.
RingSize made(const std::expected<RingSize, RingSizeError>& size) {
    EXPECT_TRUE(size.has_value());
    return size.value_or(RingSize::from_us(*UsRingSize::from_number(0.0)));
}

TEST(RingSize, UsSizesMatchTheTable) {
    struct Row {
        double us;
        double diameter;
    };
    for (const Row row :
         {Row{0.0, 11.63}, Row{4.0, 14.88}, Row{7.0, 17.32}, Row{9.5, 19.35}, Row{16.0, 24.64}}) {
        const RingSize size = RingSize::from_us(*UsRingSize::from_number(row.us));
        EXPECT_NEAR(size.diameter().value(), row.diameter, kTableTolerance) << "US " << row.us;
    }
}

TEST(RingSize, UkSizesMatchBs6820) {
    struct Row {
        const char* letter;
        double circumference;
    };
    for (const Row row : {Row{"A", 37.5}, Row{"C", 40.0}, Row{"N", 53.75}, Row{"N1/2", 54.375},
                          Row{"n1/2", 54.375}, Row{"Z", 68.75}, Row{"Z1/2", 69.375}}) {
        EXPECT_NEAR(made(RingSize::from_uk(row.letter)).circumference().value(), row.circumference,
                    kTolerance)
            << "UK " << row.letter;
    }
}

TEST(RingSize, IsoSizesAreTheirCircumference) {
    // ISO 8653's own table pairs 49, 54 and 72 with diameters 15.6, 17.2 and 22.9.
    struct Row {
        double iso;
        double diameter;
    };
    for (const Row row : {Row{49.0, 15.6}, Row{54.0, 17.2}, Row{72.0, 22.9}}) {
        const RingSize size = made(RingSize::from_iso(row.iso));
        EXPECT_NEAR(size.circumference().value(), row.iso, kTolerance);
        EXPECT_NEAR(size.diameter().value(), row.diameter, 0.05) << "ISO " << row.iso;
    }
}

TEST(RingSize, JapaneseSizesMatchTheTable) {
    struct Row {
        double jp;
        double diameter;
    };
    for (const Row row :
         {Row{1.0, 13.0}, Row{5.0, 14.33}, Row{13.0, 17.0}, Row{16.0, 18.0}, Row{30.0, 22.67}}) {
        EXPECT_NEAR(made(RingSize::from_jp(row.jp)).diameter().value(), row.diameter,
                    kTableTolerance)
            << "JP " << row.jp;
    }
}

TEST(RingSize, EveryScaleReadsBackWhatMadeIt) {
    constexpr int kQuarters = 64;
    for (int quarter = 0; quarter <= kQuarters; ++quarter) {
        const double number = static_cast<double>(quarter) / 4.0;
        const auto us = RingSize::from_us(*UsRingSize::from_number(number)).us();
        ASSERT_TRUE(us.has_value()) << "US " << number;
        EXPECT_DOUBLE_EQ(us->number(), number);
    }
    for (char letter = 'A'; letter <= 'Z'; ++letter) {
        for (const std::string& name : {std::string(1, letter), std::string(1, letter) + "1/2"}) {
            EXPECT_EQ(made(RingSize::from_uk(name)).uk(), std::optional{name});
        }
    }
    for (int iso = 36; iso <= 80; ++iso) {
        EXPECT_EQ(made(RingSize::from_iso(iso)).iso(), iso);
    }
    for (int jp = 1; jp <= 30; ++jp) {
        EXPECT_EQ(made(RingSize::from_jp(jp)).jp(), std::optional{jp});
    }
}

TEST(RingSize, ScalesConvertToTheNearestSize) {
    // US 7 is UK N1/2, ISO 54 and Japan 14, and each of those is US 7.
    const RingSize seven = RingSize::from_us(*UsRingSize::from_number(7.0));
    EXPECT_EQ(seven.uk(), std::optional<std::string>{"N1/2"});
    EXPECT_EQ(seven.iso(), 54);
    EXPECT_EQ(seven.jp(), std::optional{14});
    for (const auto& size : {RingSize::from_uk("N1/2"), RingSize::from_jp(14.0)}) {
        const auto us = made(size).us();
        ASSERT_TRUE(us.has_value());
        EXPECT_DOUBLE_EQ(us->number(), 7.0);
    }
    // ISO 54 is nearest US 6.75 (53.8 mm), not 7 (54.4 mm).
    const auto us = made(RingSize::from_iso(54.0)).us();
    ASSERT_TRUE(us.has_value());
    EXPECT_DOUBLE_EQ(us->number(), 6.75);
}

TEST(RingSize, ReadersHaveNoSizeBeyondTheirScale) {
    const RingSize small = made(RingSize::from_circumference(Millimetres{36.0}));
    EXPECT_FALSE(small.jp().has_value());  // Japan 1 is 40.8 mm.
    EXPECT_FALSE(small.uk().has_value());  // A is 37.5 mm.
    EXPECT_FALSE(small.us().has_value());  // US 0 is 36.5 mm; 36.0 is nearest -0.25.
    const RingSize large = made(RingSize::from_circumference(Millimetres{80.0}));
    EXPECT_FALSE(large.us().has_value());  // US 16 is 77.4 mm.
    EXPECT_FALSE(large.uk().has_value());
    EXPECT_FALSE(large.jp().has_value());
    EXPECT_EQ(large.iso(), 80);
}

TEST(RingSize, RefusesWhatNoScaleWrites) {
    expect_refused(RingSize::from_circumference(Millimetres{35.9}), RingSizeError::OutOfRange);
    expect_refused(RingSize::from_circumference(Millimetres{80.1}), RingSizeError::OutOfRange);
    expect_refused(RingSize::from_circumference(Millimetres{kNaN}), RingSizeError::NotFinite);
    expect_refused(RingSize::from_diameter(Millimetres{kInfinity}), RingSizeError::NotFinite);
    for (const char* letter : {"", "AA", "N1/4", "N 1/2", "1", "-"}) {
        expect_refused(RingSize::from_uk(letter), RingSizeError::Malformed);
    }
    expect_refused(RingSize::from_iso(35.0), RingSizeError::OutOfRange);
    expect_refused(RingSize::from_iso(kNaN), RingSizeError::NotFinite);
    expect_refused(RingSize::from_jp(0.0), RingSizeError::OutOfRange);
    expect_refused(RingSize::from_jp(31.0), RingSizeError::OutOfRange);
    expect_refused(RingSize::from_jp(7.5), RingSizeError::NotOnScale);
    expect_refused(RingSize::from_jp(kNaN), RingSizeError::NotFinite);
}

TEST(ParseRingSize, ReadsEachScaleInEitherCase) {
    EXPECT_NEAR(made(parse_ring_size("US", "7")).diameter().value(), 17.32, kTableTolerance);
    EXPECT_NEAR(made(parse_ring_size("us", "7.25")).diameter().value(), 17.52, kTableTolerance);
    EXPECT_NEAR(made(parse_ring_size("Uk", "n1/2")).circumference().value(), 54.375, kTolerance);
    EXPECT_NEAR(made(parse_ring_size("iso", "54")).circumference().value(), 54.0, kTolerance);
    EXPECT_NEAR(made(parse_ring_size("JP", "14")).diameter().value(), 17.33, kTableTolerance);
}

TEST(ParseRingSize, RefusesWhatItCannotRead) {
    expect_refused(parse_ring_size("eu", "54"), RingSizeError::UnknownScale);
    expect_refused(parse_ring_size("", "54"), RingSizeError::UnknownScale);
    for (const char* value : {"seven", "-1", "1e1", "inf", "", "7mm"}) {
        expect_refused(parse_ring_size("us", value), RingSizeError::Malformed);
    }
    expect_refused(parse_ring_size("us", "16.25"), RingSizeError::OutOfRange);
    expect_refused(parse_ring_size("uk", "7"), RingSizeError::Malformed);
    expect_refused(parse_ring_size("iso", "20"), RingSizeError::OutOfRange);
    expect_refused(parse_ring_size("jp", "13.5"), RingSizeError::NotOnScale);
}

TEST(RingSizes, ListsEverySizeOfEachScaleInOrder) {
    const std::array<std::size_t, kRingScales.size()> counts{65, 52, 45, 30};
    const std::array<std::string, kRingScales.size()> smallest{"0", "A", "36", "1"};
    const std::array<std::string, kRingScales.size()> largest{"16", "Z1/2", "80", "30"};
    for (std::size_t index = 0; index < kRingScales.size(); ++index) {
        const std::string_view key = ring_scale_key(kRingScales.at(index));
        SCOPED_TRACE(key);
        const std::vector<std::string> sizes = ring_sizes(kRingScales.at(index));
        ASSERT_EQ(sizes.size(), counts.at(index));
        EXPECT_EQ(sizes.front(), smallest.at(index));
        EXPECT_EQ(sizes.back(), largest.at(index));
        double before = 0.0;
        for (const std::string& each : sizes) {
            const auto size = parse_ring_size(key, each);
            ASSERT_TRUE(size.has_value()) << each;
            EXPECT_GT(size->circumference().value(), before) << each;
            before = size->circumference().value();
        }
    }
}

TEST(RingSizes, SaysTheSameRingInAnotherScale) {
    const auto converted = [](RingScale from, std::string_view value, RingScale to) {
        return convert_ring_size(from, value, to).value_or("none");
    };
    EXPECT_EQ(converted(RingScale::Us, "7", RingScale::Us), "7");
    EXPECT_EQ(converted(RingScale::Us, "7", RingScale::Uk), "N1/2");
    EXPECT_EQ(converted(RingScale::Us, "7", RingScale::Iso), "54");
    EXPECT_EQ(converted(RingScale::Us, "7", RingScale::Jp), "14");
    // US 6.75 is nearer to 54 mm, but both are ISO 54, and 7 is a whole size.
    EXPECT_EQ(converted(RingScale::Iso, "54", RingScale::Us), "7");
    // One typed between the sizes listed.
    EXPECT_EQ(converted(RingScale::Us, "7.1", RingScale::Iso), "55");
    // A ring beyond a scale's ends has its last size, or its first.
    EXPECT_EQ(converted(RingScale::Iso, "80", RingScale::Us), "16");
    EXPECT_EQ(converted(RingScale::Iso, "80", RingScale::Uk), "Z1/2");
    EXPECT_EQ(converted(RingScale::Iso, "36", RingScale::Uk), "A");
    EXPECT_EQ(converted(RingScale::Iso, "36", RingScale::Jp), "1");
    const auto refused = convert_ring_size(RingScale::Iso, "N", RingScale::Us);
    ASSERT_FALSE(refused.has_value());
    EXPECT_EQ(refused.error(), RingSizeError::Malformed);
}

TEST(RingSizes, GoesToIsoAndBack) {
    // An ISO size holds one or two US sizes, never a whole and a half.
    for (const std::string& size : ring_sizes(RingScale::Us)) {
        if (size.ends_with(".25") || size.ends_with(".75")) {
            continue;  // A quarter, which may give way to its neighbour.
        }
        const auto iso = convert_ring_size(RingScale::Us, size, RingScale::Iso);
        ASSERT_TRUE(iso.has_value()) << size;
        EXPECT_EQ(convert_ring_size(RingScale::Iso, *iso, RingScale::Us).value_or("none"), size);
    }
}
}  // namespace
}  // namespace lilivy::core
