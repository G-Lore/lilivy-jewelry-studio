// SPDX-License-Identifier: GPL-3.0-or-later
// A gem as an object of a document: the rules of ADR022 on the edit path.
#include <BRep_Tool.hxx>
#include <NCollection_IndexedMap.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp.hxx>
#include <TopTools_ShapeMapHasher.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Shape.hxx>
#include <gp_Pnt.hxx>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "lilivy/core/alloy.hpp"
#include "lilivy/core/facets.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/name.hpp"
#include "lilivy/core/role.hpp"
#include "lilivy/core/transform.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/document.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/gem.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/shape.hpp"
#include "shape_access.hpp"

namespace lilivy::geometry {
namespace {

using core::Cut;
using core::Frame;
using core::Gem;
using core::GemMaterial;
using core::GemSize;
using core::LayerTable;
using core::Millimetres;
using core::Point3;
using core::Transform;
using core::Vector3;

constexpr Millimetres kDeflection{0.05};
constexpr double kRelative = 1e-9;

Gem round(double diameter, const Point3& at = Point3{.x = 0.0, .y = 0.0, .z = 0.0}) {
    const auto frame = Frame::make(at, Vector3{.x = 0.0, .y = 0.0, .z = 1.0},
                                   Vector3{.x = 1.0, .y = 0.0, .z = 0.0});
    const auto size = GemSize::diameter(Millimetres{diameter});
    EXPECT_TRUE(frame.has_value() && size.has_value());
    const auto gem = Gem::make(Cut::RoundBrilliant, size.value(), GemMaterial::Diamond,
                               frame.value_or(Frame::world()));
    EXPECT_TRUE(gem.has_value());
    return gem.value();
}

/// A document holding `gem`, added as the one object.
Document with_gem(const Gem& gem) {
    Document document;
    auto edit = Edit::add_gem("Round 6.50 mm Diamond", LayerTable::kDefaultLayer, gem, kDeflection);
    EXPECT_TRUE(edit.has_value()) << edit.error().message.text();
    if (edit) {
        EXPECT_TRUE(document.push(*std::move(edit)).has_value());
    }
    return document;
}

const Object& only(const Document& document) { return document.model().objects().front(); }

/// The gem `object` holds as its role; it must hold one.
Gem gem_of(const Object& object) {
    const auto* gem = std::get_if<Gem>(&object.role);
    EXPECT_NE(gem, nullptr);
    return gem != nullptr ? *gem : round(1.0);
}

/// That `object`'s shape is the solid of the gem its role holds: the same
/// volume, and every vertex at one of the gem's facets' positions. A frame
/// or a size that had not followed the shape would fail both.
void expect_in_step(const Object& object) {
    const Gem gem = gem_of(object);
    const core::Polyhedron facets = core::facets(gem);
    const auto enclosed = volume(object.shape);
    ASSERT_TRUE(enclosed.has_value());
    const double expected = core::volume(facets);
    EXPECT_NEAR(*enclosed, expected, expected * kRelative);

    NCollection_IndexedMap<TopoDS_Shape, TopTools_ShapeMapHasher> vertices;
    TopExp::MapShapes(detail::ShapeAccess::occt(object.shape), TopAbs_VERTEX, vertices);
    ASSERT_EQ(static_cast<std::size_t>(vertices.Extent()), facets.positions.size());
    // The kernel moves vertices by its own matrix: allow it rounding, far
    // below any facet.
    constexpr double kNear = 1e-9;
    for (int index = 1; index <= vertices.Extent(); ++index) {
        const gp_Pnt point = BRep_Tool::Pnt(TopoDS::Vertex(vertices.FindKey(index)));
        const bool among = std::ranges::any_of(facets.positions, [&point](const Point3& at) {
            return point.Distance(gp_Pnt{at.x, at.y, at.z}) < kNear;
        });
        EXPECT_TRUE(among) << point.X() << ' ' << point.Y() << ' ' << point.Z();
    }
}

Transform made(const std::expected<Transform, core::TransformError>& transform) {
    EXPECT_TRUE(transform.has_value());
    return transform.value_or(Transform::identity());
}

void expect_point(const Point3& actual, const Point3& expected) {
    constexpr double kNear = 1e-12;
    EXPECT_NEAR(actual.x, expected.x, kNear);
    EXPECT_NEAR(actual.y, expected.y, kNear);
    EXPECT_NEAR(actual.z, expected.z, kNear);
}

// A design holding a name no file can hold could never be saved (#87).
TEST(Edit, AddsNoObjectWhoseNameNoFileHolds) {
    const auto box = make_box(Millimetres{1.0}, Millimetres{1.0}, Millimetres{1.0});
    ASSERT_TRUE(box.has_value());
    const std::array<std::pair<std::string, std::string_view>, 3> names{
        {{"Tab\there", "the object's name holds a control character"},
         {"Bad\xC3\x28", "the object's name is not valid UTF-8"},
         {std::string(core::kNameCap + 1, 'a'), "the object's name is longer than 1024 bytes"}}};
    for (const auto& [name, why] : names) {
        const auto object = Edit::add_object(name, LayerTable::kDefaultLayer, *box, kDeflection);
        ASSERT_FALSE(object.has_value());
        EXPECT_EQ(object.error().kind, GeometryErrorKind::InvalidArgument);
        EXPECT_EQ(object.error().message.text(), why);
        const auto gem = Edit::add_gem(name, LayerTable::kDefaultLayer, round(6.5), kDeflection);
        ASSERT_FALSE(gem.has_value());
        EXPECT_EQ(gem.error().message.text(), why);
    }
}

TEST(GemObject, AddGemAddsItsSolidWithTheGemAsItsRole) {
    const Gem gem = round(6.5);
    Document document = with_gem(gem);
    ASSERT_EQ(document.model().objects().size(), 1U);
    EXPECT_EQ(only(document).name, "Round 6.50 mm Diamond");
    EXPECT_EQ(only(document).role, core::ObjectRole{gem});
    EXPECT_TRUE(is_solids(only(document).shape));
    EXPECT_FALSE(only(document).mesh.triangles.empty());
    expect_in_step(only(document));

    ASSERT_TRUE(document.undo());
    EXPECT_TRUE(document.model().objects().empty());
    ASSERT_EQ(document.redo(), true);
    ASSERT_EQ(document.model().objects().size(), 1U);
    EXPECT_EQ(only(document).role, core::ObjectRole{gem});
    expect_in_step(only(document));
}

TEST(GemObject, AddGemIsRejectedOnALockedLayer) {
    Document document;
    ASSERT_TRUE(document.push(Edit::set_layer_locked(LayerTable::kDefaultLayer, true)));
    auto edit = Edit::add_gem("Gem", LayerTable::kDefaultLayer, round(6.5), kDeflection);
    ASSERT_TRUE(edit.has_value());
    EXPECT_EQ(document.push(*std::move(edit)), std::unexpected(EditError{ModelError::LayerLocked}));
    EXPECT_TRUE(document.model().objects().empty());
}

// A gem's shape is its cut's: no other shape replaces it, and the gem and
// its shape are as they were.
TEST(GemObject, ReplaceShapeIsRefusedOnAGem) {
    Document document = with_gem(round(6.5));
    const ObjectId id = only(document).id;
    auto cube = make_box(Millimetres{1.0}, Millimetres{1.0}, Millimetres{1.0});
    ASSERT_TRUE(cube.has_value());
    auto edit = Edit::replace_shape(id, *cube, kDeflection);
    ASSERT_TRUE(edit.has_value());
    EXPECT_EQ(document.push(*std::move(edit)), std::unexpected(EditError{ModelError::GemShape}));
    EXPECT_EQ(only(document).revision, 0U);
    expect_in_step(only(document));
}

// A gem is a stone: never metal, never plain.
TEST(GemObject, SetMetalIsRefusedOnAGem) {
    const Gem gem = round(6.5);
    Document document = with_gem(gem);
    const ObjectId id = only(document).id;
    EXPECT_EQ(document.push(Edit::set_metal(id, core::Alloy::Gold18kYellow)),
              std::unexpected(EditError{ModelError::GemShape}));
    EXPECT_EQ(document.push(Edit::set_metal(id, std::nullopt)),
              std::unexpected(EditError{ModelError::GemShape}));
    EXPECT_EQ(only(document).role, core::ObjectRole{gem});
}

// Whatever moves a gem's shape moves the gem: after a move, a rotation and
// a scale, the frame's origin is where the shape's girdle centre went, and
// the shape is still the solid of the gem its role holds.
TEST(GemObject, MoveRotateAndScaleKeepTheFrameAndTheShapeInStep) {
    const Point3 start{.x = 1.0, .y = 2.0, .z = 3.0};
    const Gem gem = round(6.5, start);
    Document document = with_gem(gem);
    const std::vector<Transform> placements{
        made(Transform::translation(Vector3{.x = 5.0, .y = -3.0, .z = 2.0})),
        made(Transform::rotation(Point3{.x = 0.0, .y = 0.0, .z = 0.0},
                                 Vector3{.x = 1.0, .y = 1.0, .z = 0.0}, core::Degrees{30.0})),
        made(Transform::scale(Point3{.x = 2.0, .y = 0.0, .z = 0.0}, 1.5)),
    };
    Point3 centre = start;
    double diameter = 6.5;
    for (const Transform& placement : placements) {
        auto edit = Edit::transform_object(only(document), placement, kDeflection);
        ASSERT_TRUE(edit.has_value()) << edit.error().message.text();
        ASSERT_TRUE(document.push(*std::move(edit)));
        centre = placement.apply(centre);
        diameter *= placement.scale_factor();
        const Gem placed = gem_of(only(document));
        expect_point(placed.frame().origin(), centre);
        EXPECT_NEAR(placed.size().length().value(), diameter, 1e-12);
        expect_in_step(only(document));
    }
    // The frame turned with the shape: the table faces the rotated +Z.
    const Vector3 up = placements[1].apply(Vector3{.x = 0.0, .y = 0.0, .z = 1.0});
    EXPECT_NEAR(gem_of(only(document)).frame().z().z, up.z, 1e-12);

    // Undo gives back each gem with its shape, to the one first added.
    for (std::size_t step = 0; step < placements.size(); ++step) {
        ASSERT_TRUE(document.undo());
        expect_in_step(only(document));
    }
    EXPECT_EQ(only(document).role, core::ObjectRole{gem});
    ASSERT_EQ(document.redo(), true);
    expect_in_step(only(document));
}

TEST(GemObject, AScaleBeyondTheLargestGemIsRefused) {
    Document document = with_gem(round(20.0));
    const auto edit = Edit::transform_object(
        only(document), made(Transform::scale(Point3{.x = 0.0, .y = 0.0, .z = 0.0}, 2.0)),
        kDeflection);
    ASSERT_FALSE(edit.has_value());
    EXPECT_EQ(edit.error().kind, GeometryErrorKind::InvalidArgument);
    EXPECT_NE(edit.error().message.text().find("0.5 to 30 mm"), std::string::npos)
        << edit.error().message.text();
    EXPECT_NE(edit.error().message.text().find("40.000 mm"), std::string::npos)
        << edit.error().message.text();
}

// A gem's girdle has a floor (`kMinimumGirdle`) that a scale of its solid
// would not keep: scaled across it, either way, a gem keeps the solid of
// its placed self, so a file saved after the scale reads back.
TEST(GemObject, AScaleAcrossTheGirdleFloorKeepsTheSolidOfTheGem) {
    const Point3 origin{.x = 0.0, .y = 0.0, .z = 0.0};
    for (const auto& [diameter, factor] : {std::pair{1.0, 0.6}, std::pair{0.5, 2.0}}) {
        Document document = with_gem(round(diameter));
        auto edit = Edit::transform_object(only(document), made(Transform::scale(origin, factor)),
                                           kDeflection);
        ASSERT_TRUE(edit.has_value()) << edit.error().message.text();
        ASSERT_TRUE(document.push(*std::move(edit)));
        const Gem placed = gem_of(only(document));
        EXPECT_DOUBLE_EQ(placed.size().length().value(), diameter * factor);
        EXPECT_TRUE(is_solid_of(only(document).shape, placed).value_or(false))
            << diameter << " mm scaled by " << factor;
    }
}

// A plain object's move keeps its role: the gem's rule changes nothing for
// a role that holds no place.
TEST(GemObject, AShapeWithNoGemKeepsItsRoleWhenMoved) {
    Document document;
    auto cube = make_box(Millimetres{1.0}, Millimetres{1.0}, Millimetres{1.0});
    ASSERT_TRUE(cube.has_value());
    auto added = Edit::add_object("Shank", LayerTable::kDefaultLayer, *cube, kDeflection,
                                  core::Metal{.alloy = core::Alloy::Sterling925});
    ASSERT_TRUE(added.has_value());
    ASSERT_TRUE(document.push(*std::move(added)));
    auto edit = Edit::transform_object(
        only(document), made(Transform::translation(Vector3{.x = 1.0, .y = 0.0, .z = 0.0})),
        kDeflection);
    ASSERT_TRUE(edit.has_value());
    ASSERT_TRUE(document.push(*std::move(edit)));
    EXPECT_EQ(only(document).role,
              core::ObjectRole{core::Metal{.alloy = core::Alloy::Sterling925}});
}

}  // namespace
}  // namespace lilivy::geometry
