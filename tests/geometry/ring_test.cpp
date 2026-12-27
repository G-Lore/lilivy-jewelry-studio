// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/ring.hpp"

#include <gtest/gtest.h>
#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRepGProp.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <GProp_GProps.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Pnt.hxx>

#include <cmath>
#include <expected>
#include <numbers>
#include <optional>
#include <string>

#include "lilivy/core/frame.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/ring_profile.hpp"
#include "lilivy/core/ring_size.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/tessellate.hpp"
#include "shape_access.hpp"

namespace lilivy::geometry {
namespace {

using core::Millimetres;
using core::ProfileKind;
using core::ProfileOutline;
using core::RingSize;

constexpr double kPi = std::numbers::pi;
// Volumes agree with their formulas to this, relative to the volume.
constexpr double kRelative = 1e-6;
// Distances measured on a shape agree to this, in millimetres.
constexpr double kNear = 1e-6;
// A sweep approximates its surface with splines: it keeps to the profiles
// it passes through to this, in millimetres.
constexpr double kSwept = 0.01;

RingSize us(double number) {
    return RingSize::from_us(core::UsRingSize::from_number(number).value());
}

ProfileOutline outline(ProfileKind kind, double width, double thickness) {
    const auto made = core::profile_outline(kind, Millimetres{width}, Millimetres{thickness});
    EXPECT_TRUE(made.has_value());
    return made.value_or(ProfileOutline{});
}

/// `shape`, which the test expects to have been made.
Shape made(const std::expected<Shape, GeometryError>& shape) {
    EXPECT_TRUE(shape.has_value()) << shape.error().message.text();
    return shape.value_or(make_box(Millimetres{1.0}, Millimetres{1.0}, Millimetres{1.0}).value());
}

void expect_rejected(const std::expected<Shape, GeometryError>& result) {
    ASSERT_FALSE(result.has_value()) << "a shape was made";
    EXPECT_EQ(result.error().kind, GeometryErrorKind::InvalidArgument)
        << result.error().message.text();
}

int solids_in(const Shape& shape) {
    int count = 0;
    for (TopExp_Explorer solid{detail::ShapeAccess::occt(shape), TopAbs_SOLID}; solid.More();
         solid.Next()) {
        ++count;
    }
    return count;
}

double volume_of(const Shape& shape) {
    GProp_GProps properties;
    BRepGProp::VolumeProperties(detail::ShapeAccess::occt(shape), properties);
    return properties.Mass();
}

/// How close `shape` comes to the ring's axis, the world Y axis: half the
/// ring's inner diameter.
double inner_radius(const Shape& shape) {
    constexpr double kLong = 100.0;
    const BRepExtrema_DistShapeShape distance{
        BRepBuilderAPI_MakeEdge{gp_Pnt{0.0, -kLong, 0.0}, gp_Pnt{0.0, kLong, 0.0}}.Edge(),
        detail::ShapeAccess::occt(shape)};
    EXPECT_TRUE(distance.IsDone());
    return distance.Value();
}

struct Extent {
    double least_y;
    double most_y;
    double least_z;
    double most_z;
};

Extent extent_of(const Shape& shape) {
    Bnd_Box box;
    BRepBndLib::AddOptimal(detail::ShapeAccess::occt(shape), box, false, false);
    double x_min = 0.0;
    double y_min = 0.0;
    double z_min = 0.0;
    double x_max = 0.0;
    double y_max = 0.0;
    double z_max = 0.0;
    box.Get(x_min, y_min, z_min, x_max, y_max, z_max);
    return {.least_y = y_min, .most_y = y_max, .least_z = z_min, .most_z = z_max};
}

TEST(RingRail, IsTheInnerCircleRoundTheFinger) {
    const RingSize size = us(7.0);
    const Shape rail = made(make_ring_rail(size));
    const TopoDS_Shape& wire = detail::ShapeAccess::occt(rail);
    ASSERT_EQ(wire.ShapeType(), TopAbs_WIRE);
    EXPECT_TRUE(BRep_Tool::IsClosed(TopoDS::Wire(wire)));
    GProp_GProps properties;
    BRepGProp::LinearProperties(wire, properties);
    EXPECT_NEAR(properties.Mass(), size.circumference().value(), kNear);
    EXPECT_NEAR(inner_radius(rail), size.diameter().value() / 2.0, kNear);
    // In the XZ plane, starting at the bottom.
    const Extent extent = extent_of(rail);
    EXPECT_NEAR(extent.least_y, 0.0, kNear);
    EXPECT_NEAR(extent.most_y, 0.0, kNear);
    const TopoDS_Edge edge = TopoDS::Edge(TopExp_Explorer{wire, TopAbs_EDGE}.Current());
    double first = 0.0;
    double last = 0.0;
    const gp_Pnt start = BRep_Tool::Curve(edge, first, last)->Value(first);
    EXPECT_NEAR(start.X(), 0.0, kNear);
    EXPECT_NEAR(start.Z(), -size.diameter().value() / 2.0, kNear);
}

// A flat band is a rectangle turned about the finger: by Pappus, its
// volume is the rectangle's area times the way its centre travels.
TEST(Shank, FlatBandHasPappusVolume) {
    const RingSize size = us(7.0);
    constexpr double kWidth = 3.0;
    constexpr double kThickness = 1.8;
    const ProfileOutline flat = outline(ProfileKind::Flat, kWidth, kThickness);
    const Shape shank = made(make_shank(size, flat, flat));
    EXPECT_EQ(solids_in(shank), 1);
    const double radius = size.diameter().value() / 2.0;
    const double expected = 2.0 * kPi * (radius + (kThickness / 2.0)) * kWidth * kThickness;
    EXPECT_NEAR(volume_of(shank), expected, expected * kRelative);
    EXPECT_NEAR(inner_radius(shank), radius, kNear);
}

// Every kind turns into one valid solid, the size of the ring inside and
// as wide and thick as its profile.
TEST(Shank, EveryKindRevolvesIntoOneSolid) {
    const RingSize size = us(6.5);
    const double radius = size.diameter().value() / 2.0;
    for (const ProfileKind kind : core::kProfileKinds) {
        SCOPED_TRACE(std::string{core::profile_key(kind)});
        const ProfileOutline profile = outline(kind, 4.0, 2.0);
        const Shape shank = made(make_shank(size, profile, profile));
        EXPECT_EQ(solids_in(shank), 1);
        EXPECT_GT(volume_of(shank), 0.0);
        EXPECT_NEAR(inner_radius(shank), radius, kNear);
        const Extent extent = extent_of(shank);
        EXPECT_NEAR(extent.least_y, -2.0, kNear);
        EXPECT_NEAR(extent.most_y, 2.0, kNear);
        EXPECT_NEAR(extent.most_z, radius + 2.0, kNear);
    }
}

// A band wider and thicker at the top is swept round the rail: one valid
// solid, the bottom's size at the bottom and the top's at the top, its
// volume between the two plain bands', and it meshes for display.
TEST(Shank, TaperedBandIsOneClosedSolid) {
    const RingSize size = us(7.0);
    const double radius = size.diameter().value() / 2.0;
    for (const ProfileKind kind : core::kProfileKinds) {
        SCOPED_TRACE(std::string{core::profile_key(kind)});
        const ProfileOutline bottom = outline(kind, 3.0, 1.6);
        const ProfileOutline top = outline(kind, 6.0, 2.4);
        const Shape shank = made(make_shank(size, bottom, top));
        EXPECT_EQ(solids_in(shank), 1);
        EXPECT_TRUE(is_solids(shank));
        const double swept = volume_of(shank);
        EXPECT_GT(swept, volume_of(made(make_shank(size, bottom, bottom))));
        EXPECT_LT(swept, volume_of(made(make_shank(size, top, top))));
        EXPECT_NEAR(inner_radius(shank), radius, kSwept);
        const Extent extent = extent_of(shank);
        EXPECT_NEAR(extent.least_z, -(radius + 1.6), kSwept);
        EXPECT_NEAR(extent.most_z, radius + 2.4, kSwept);
        EXPECT_NEAR(extent.most_y, 3.0, kSwept);
        const auto mesh = tessellate(shank, Millimetres{0.01});
        ASSERT_TRUE(mesh.has_value()) << mesh.error().message.text();
        EXPECT_FALSE(mesh->triangles.empty());
    }
}

TEST(Shank, RefusesProfilesBuiltApart) {
    const RingSize size = us(7.0);
    // Refused for that, and not for anything a sweep of them would hit later.
    const auto expect_unlike = [](const std::expected<Shape, GeometryError>& result) {
        expect_rejected(result);
        if (!result.has_value()) {
            EXPECT_NE(result.error().message.text().find("built alike"), std::string::npos)
                << result.error().message.text();
        }
    };
    // A flat band's four segments against a knife edge's five.
    expect_unlike(make_shank(size, outline(ProfileKind::Flat, 3.0, 1.8),
                             outline(ProfileKind::KnifeEdge, 3.0, 1.8)));
    // Four each, but a half round's outside is an arc where a flat's is a line.
    expect_unlike(make_shank(size, outline(ProfileKind::Flat, 3.0, 1.8),
                             outline(ProfileKind::HalfRound, 3.0, 1.8)));
    // A line where the other has an arc, as many segments each.
    ProfileOutline arced = outline(ProfileKind::Flat, 3.0, 1.8);
    arced.segments.back().through = core::OutlinePoint{.u = -1.6, .v = 0.9};
    expect_unlike(make_shank(size, outline(ProfileKind::Flat, 3.0, 1.8), arced));
}

TEST(Profile, PlacesTheOutlineInTheFrame) {
    // At (0, 0, −10), u along world Y, v straight down.
    const auto frame = core::Frame::make(core::Point3{.x = 0.0, .y = 0.0, .z = -10.0},
                                         core::Vector3{.x = -1.0, .y = 0.0, .z = 0.0},
                                         core::Vector3{.x = 0.0, .y = 1.0, .z = 0.0});
    ASSERT_TRUE(frame.has_value());
    const Shape profile = made(make_profile(outline(ProfileKind::Flat, 3.0, 1.8), *frame));
    const TopoDS_Shape& wire = detail::ShapeAccess::occt(profile);
    ASSERT_EQ(wire.ShapeType(), TopAbs_WIRE);
    EXPECT_TRUE(BRep_Tool::IsClosed(TopoDS::Wire(wire)));
    const Extent extent = extent_of(profile);
    EXPECT_NEAR(extent.least_y, -1.5, kNear);
    EXPECT_NEAR(extent.most_y, 1.5, kNear);
    EXPECT_NEAR(extent.least_z, -11.8, kNear);
    EXPECT_NEAR(extent.most_z, -10.0, kNear);
}

TEST(Profile, RefusesAnOutlineNoWireCanFollow) {
    const core::Frame world = core::Frame::world();
    expect_rejected(make_profile(ProfileOutline{}, world));
    ProfileOutline open = outline(ProfileKind::Flat, 3.0, 1.8);
    open.segments.back().end.v += 0.1;
    expect_rejected(make_profile(open, world));
    ProfileOutline straight_arc = outline(ProfileKind::Flat, 3.0, 1.8);
    straight_arc.segments.front().through = core::OutlinePoint{.u = 0.0, .v = 0.0};
    expect_rejected(make_profile(straight_arc, world));
    ProfileOutline far = outline(ProfileKind::Flat, 3.0, 1.8);
    far.segments.front().end.u = std::nan("");
    expect_rejected(make_profile(far, world));
    ProfileOutline repeated = outline(ProfileKind::Flat, 3.0, 1.8);
    repeated.segments.front().end = repeated.start;
    expect_rejected(make_profile(repeated, world));
}

}  // namespace
}  // namespace lilivy::geometry
