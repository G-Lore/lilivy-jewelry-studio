// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/ring_profile.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <expected>
#include <initializer_list>
#include <limits>
#include <numbers>
#include <string>
#include <string_view>
#include <vector>

#include "lilivy/core/units.hpp"

namespace lilivy::core {
namespace {

constexpr double kTolerance = 1e-9;
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kPi = std::numbers::pi;
// The shortest segment an outline may have, in millimetres: well above the
// modeling tolerance.
constexpr double kLeast = 0.01;

/// The point of an arc from `from` through `through` to `to` a part
/// `fraction` of the way along it (0 at `from`, 1 at `to`).
OutlinePoint along_arc(const OutlinePoint& from, const OutlinePoint& through,
                       const OutlinePoint& to, double fraction) {
    // The circle through the three points.
    const double ax = from.u;
    const double ay = from.v;
    const double bx = through.u;
    const double by = through.v;
    const double cx = to.u;
    const double cy = to.v;
    const double d = 2.0 * ((ax * (by - cy)) + (bx * (cy - ay)) + (cx * (ay - by)));
    const double a2 = (ax * ax) + (ay * ay);
    const double b2 = (bx * bx) + (by * by);
    const double c2 = (cx * cx) + (cy * cy);
    const double ux = ((a2 * (by - cy)) + (b2 * (cy - ay)) + (c2 * (ay - by))) / d;
    const double uy = ((a2 * (cx - bx)) + (b2 * (ax - cx)) + (c2 * (bx - ax))) / d;
    const double radius = std::hypot(ax - ux, ay - uy);
    const auto angle = [&](const OutlinePoint& point) {
        return std::atan2(point.v - uy, point.u - ux);
    };
    // The sweep from `from` to `to` that passes `through`.
    const auto turn = [](double value) {
        while (value < 0.0) {
            value += 2.0 * kPi;
        }
        return value;
    };
    const double start = angle(from);
    double sweep = turn(angle(to) - start);
    if (turn(angle(through) - start) > sweep) {
        sweep -= 2.0 * kPi;  // The other way round.
    }
    const double at = start + (fraction * sweep);
    return {.u = ux + (radius * std::cos(at)), .v = uy + (radius * std::sin(at))};
}

/// The outline sampled densely: every end, and points along every arc.
std::vector<OutlinePoint> sampled(const ProfileOutline& outline) {
    constexpr int kSteps = 64;
    std::vector<OutlinePoint> points{outline.start};
    OutlinePoint from = outline.start;
    for (const OutlineSegment& segment : outline.segments) {
        if (segment.through.has_value()) {
            for (int step = 1; step < kSteps; ++step) {
                points.push_back(
                    along_arc(from, *segment.through, segment.end, step / double{kSteps}));
            }
        }
        points.push_back(segment.end);
        from = segment.end;
    }
    return points;
}

/// Twice the signed area of the closed polygon through `points`.
double twice_area(const std::vector<OutlinePoint>& points) {
    double sum = 0.0;
    for (std::size_t index = 0; index + 1 < points.size(); ++index) {
        sum += (points[index].u * points[index + 1].v) - (points[index + 1].u * points[index].v);
    }
    return sum;
}

ProfileOutline made(const std::expected<ProfileOutline, ProfileError>& outline) {
    EXPECT_TRUE(outline.has_value());
    return outline.value_or(ProfileOutline{});
}

void expect_refused(const std::expected<ProfileOutline, ProfileError>& outline,
                    ProfileError expected_error) {
    ASSERT_FALSE(outline.has_value()) << "an outline was made";
    EXPECT_EQ(outline.error(), expected_error);
}

// Every kind, at sizes thin, square and thick, is closed, runs
// counter-clockwise, and fills exactly its width and thickness: the
// inside touching v = 0, no arc bulging past the box.
TEST(ProfileOutline, EveryKindIsClosedAndFillsItsBox) {
    struct Size {
        double width;
        double thickness;
    };
    for (const ProfileKind kind : kProfileKinds) {
        for (const Size size : {Size{3.0, 1.8}, Size{2.0, 2.0}, Size{1.0, 2.0}, Size{20.0, 0.5}}) {
            SCOPED_TRACE(std::string{profile_key(kind)} + " " + std::to_string(size.width) + " x " +
                         std::to_string(size.thickness));
            const ProfileOutline outline =
                made(profile_outline(kind, Millimetres{size.width}, Millimetres{size.thickness}));
            ASSERT_FALSE(outline.segments.empty());
            EXPECT_NEAR(outline.segments.back().end.u, outline.start.u, kTolerance);
            EXPECT_NEAR(outline.segments.back().end.v, outline.start.v, kTolerance);
            // No segment is a point: a wire could not follow it.
            OutlinePoint from = outline.start;
            for (const OutlineSegment& segment : outline.segments) {
                EXPECT_GT(std::hypot(segment.end.u - from.u, segment.end.v - from.v), kLeast);
                from = segment.end;
            }

            const std::vector<OutlinePoint> points = sampled(outline);
            EXPECT_GT(twice_area(points), 0.0);
            const auto [least_u, most_u] =
                std::ranges::minmax(points, {}, [](const OutlinePoint& point) { return point.u; });
            const auto [least_v, most_v] =
                std::ranges::minmax(points, {}, [](const OutlinePoint& point) { return point.v; });
            EXPECT_NEAR(least_u.u, -size.width / 2.0, kTolerance);
            EXPECT_NEAR(most_u.u, size.width / 2.0, kTolerance);
            EXPECT_NEAR(least_v.v, 0.0, kTolerance);
            EXPECT_NEAR(most_v.v, size.thickness, kTolerance);
        }
    }
}

// The kinds differ where they should: a flat inside lies along v = 0
// from edge to edge; a comfort inside touches it only in the middle.
TEST(ProfileOutline, KindsHaveTheirOwnShape) {
    const auto outline = [](ProfileKind kind) {
        return made(profile_outline(kind, Millimetres{4.0}, Millimetres{2.0}));
    };
    const ProfileOutline flat = outline(ProfileKind::Flat);
    EXPECT_EQ(flat.segments.size(), 4U);
    EXPECT_TRUE(std::ranges::none_of(
        flat.segments, [](const OutlineSegment& segment) { return segment.through.has_value(); }));
    for (const ProfileKind kind : {ProfileKind::HalfRound, ProfileKind::KnifeEdge}) {
        const ProfileOutline shape = outline(kind);
        EXPECT_EQ(shape.start.v, 0.0);
        EXPECT_FALSE(shape.segments.front().through.has_value());
    }
    for (const ProfileKind kind :
         {ProfileKind::ComfortFit, ProfileKind::FlatComfort, ProfileKind::Court}) {
        const ProfileOutline shape = outline(kind);
        EXPECT_NEAR(shape.start.v, 0.5, kTolerance);  // A quarter of 2 mm.
        ASSERT_TRUE(shape.segments.front().through.has_value());
        EXPECT_EQ(shape.segments.front().through->v, 0.0);
    }
    EXPECT_EQ(outline(ProfileKind::KnifeEdge).segments.size(), 5U);
}

// Two sizes of one kind are built alike, segment for segment, a line for
// a line and an arc for an arc, from thin and flat to thick and narrow: a
// tapered shank sweeps from one to the other.
TEST(ProfileOutline, EverySizeOfAKindIsBuiltAlike) {
    const auto shape_of = [](const ProfileOutline& outline) {
        std::vector<bool> arcs;
        for (const OutlineSegment& segment : outline.segments) {
            arcs.push_back(segment.through.has_value());
        }
        return arcs;
    };
    struct Size {
        double width;
        double thickness;
    };
    for (const ProfileKind kind : kProfileKinds) {
        SCOPED_TRACE(std::string{profile_key(kind)});
        const auto thin =
            shape_of(made(profile_outline(kind, Millimetres{20.0}, Millimetres{0.5})));
        for (const Size size : {Size{3.0, 1.6}, Size{6.0, 2.4}, Size{1.0, 2.0}, Size{2.0, 2.0}}) {
            EXPECT_EQ(shape_of(made(profile_outline(kind, Millimetres{size.width},
                                                    Millimetres{size.thickness}))),
                      thin);
        }
    }
}

TEST(ProfileOutline, RefusesWhatNoBandIs) {
    const auto with = [](double width, double thickness) {
        return profile_outline(ProfileKind::Flat, Millimetres{width}, Millimetres{thickness});
    };
    expect_refused(with(kNaN, 1.0), ProfileError::NotFinite);
    expect_refused(with(3.0, kNaN), ProfileError::NotFinite);
    expect_refused(with(0.9, 0.5), ProfileError::WidthOutOfRange);
    expect_refused(with(20.1, 1.0), ProfileError::WidthOutOfRange);
    expect_refused(with(3.0, 0.4), ProfileError::ThicknessOutOfRange);
    expect_refused(with(20.0, 10.1), ProfileError::ThicknessOutOfRange);
    expect_refused(with(2.0, 4.1), ProfileError::ThicknessOutOfRange);  // Over twice the width.
    EXPECT_TRUE(with(1.0, 0.5).has_value());
    EXPECT_TRUE(with(20.0, 10.0).has_value());
    EXPECT_TRUE(with(2.0, 4.0).has_value());
}

TEST(ProfileKind, KeysReadBackInEitherCase) {
    for (const ProfileKind kind : kProfileKinds) {
        EXPECT_EQ(parse_profile_kind(profile_key(kind)), kind);
    }
    EXPECT_EQ(parse_profile_kind("Comfort"), ProfileKind::ComfortFit);
    EXPECT_EQ(parse_profile_kind("KNIFE-EDGE"), ProfileKind::KnifeEdge);
    for (const std::string_view unknown : {"d", "", "comfort-fit", "round"}) {
        const auto parsed = parse_profile_kind(unknown);
        ASSERT_FALSE(parsed.has_value()) << unknown;
        EXPECT_EQ(parsed.error(), ProfileError::UnknownKind);
    }
}

}  // namespace
}  // namespace lilivy::core
