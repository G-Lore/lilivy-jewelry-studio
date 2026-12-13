// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/gem.hpp"

#include <BRepGProp.hxx>
#include <BRep_Tool.hxx>
#include <GProp_GProps.hxx>
#include <NCollection_IndexedDataMap.hxx>
#include <NCollection_IndexedMap.hxx>
#include <NCollection_List.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp.hxx>
#include <TopTools_ShapeMapHasher.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Shape.hxx>
#include <gp_Pnt.hxx>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <set>
#include <utility>
#include <vector>

#include "lilivy/core/facets.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/display.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "shape_access.hpp"

namespace lilivy::geometry {
namespace {

using core::Cut;
using core::Frame;
using core::Gem;
using core::GemMaterial;
using core::GemSize;
using core::Millimetres;
using core::Point3;
using core::Vector3;

/// How near, against the gem's own volume, the kernel's must come to
/// core's: both integrate the same planar faces exactly, so only rounding
/// parts them.
constexpr double kRelative = 1e-9;

Gem round(double diameter, const Frame& frame = Frame::world()) {
    const auto size = GemSize::diameter(Millimetres{diameter});
    EXPECT_TRUE(size.has_value());
    const auto gem = Gem::make(Cut::RoundBrilliant, size.value(), GemMaterial::Diamond, frame);
    EXPECT_TRUE(gem.has_value());
    return gem.value();
}

/// `gem` with a culet of `culet` of its diameter, its other proportions
/// standard.
Gem with_culet(const Gem& gem, double culet) {
    core::ProportionValues values = gem.proportions().values();
    values.culet = culet;
    const auto proportions = core::Proportions::make(values);
    EXPECT_TRUE(proportions.has_value());
    const auto made =
        Gem::make(gem.cut(), gem.size(), gem.material(), gem.frame(), proportions.value());
    EXPECT_TRUE(made.has_value());
    return made.value();
}

Frame tilted() {
    const auto frame =
        Frame::make(Point3{.x = 10.0, .y = -20.0, .z = 35.0}, Vector3{.x = 1.0, .y = 2.0, .z = 3.0},
                    Vector3{.x = 0.0, .y = 0.0, .z = 1.0});
    EXPECT_TRUE(frame.has_value());
    return frame.value_or(Frame::world());
}

/// The solid of `gem`, which must be made.
TopoDS_Shape solid_of(const Gem& gem) {
    const auto made = make_gem(gem);
    EXPECT_TRUE(made.has_value()) << made.error().message;
    return made ? detail::ShapeAccess::occt(*made) : TopoDS_Shape{};
}

/// The volume the kernel measures, signed as the shape faces: positive
/// for a solid whose faces face out.
double signed_volume(const TopoDS_Shape& shape) {
    GProp_GProps properties;
    BRepGProp::VolumeProperties(shape, properties);
    return properties.Mass();
}

int count_of(const TopoDS_Shape& shape, TopAbs_ShapeEnum kind) {
    NCollection_IndexedMap<TopoDS_Shape, TopTools_ShapeMapHasher> found;
    TopExp::MapShapes(shape, kind, found);
    return found.Extent();
}

/// How many distinct edges `polyhedron`'s faces have.
std::size_t edges_of(const core::Polyhedron& polyhedron) {
    std::set<std::pair<std::uint32_t, std::uint32_t>> edges;
    for (const auto& face : polyhedron.faces) {
        for (std::size_t at = 0; at < face.size(); ++at) {
            const std::uint32_t from = face[at];
            const std::uint32_t to = face[(at + 1) % face.size()];
            edges.emplace(std::min(from, to), std::max(from, to));
        }
    }
    return edges.size();
}

/// That the solid of `gem` is valid, faces out, encloses what core says
/// its facets enclose, and holds one face, edge and vertex for each of
/// theirs, every edge between two faces.
void expect_solid_of_facets(const Gem& gem) {
    const TopoDS_Shape solid = solid_of(gem);
    ASSERT_FALSE(solid.IsNull());
    const core::Polyhedron polyhedron = core::facets(gem);

    const double expected = core::volume(polyhedron);
    EXPECT_NEAR(signed_volume(solid), expected, expected * kRelative);

    EXPECT_EQ(count_of(solid, TopAbs_SOLID), 1);
    EXPECT_EQ(static_cast<std::size_t>(count_of(solid, TopAbs_FACE)), polyhedron.faces.size());
    EXPECT_EQ(static_cast<std::size_t>(count_of(solid, TopAbs_EDGE)), edges_of(polyhedron));
    EXPECT_EQ(static_cast<std::size_t>(count_of(solid, TopAbs_VERTEX)),
              polyhedron.positions.size());

    NCollection_IndexedDataMap<TopoDS_Shape, NCollection_List<TopoDS_Shape>,
                               TopTools_ShapeMapHasher>
        faces_of_edge;
    TopExp::MapShapesAndAncestors(solid, TopAbs_EDGE, TopAbs_FACE, faces_of_edge);
    for (int index = 1; index <= faces_of_edge.Extent(); ++index) {
        EXPECT_EQ(faces_of_edge.FindFromIndex(index).Extent(), 2);
    }
}

TEST(MakeGem, ARoundBrilliantIsTheSolidOfItsFacets) {
    const Gem gem = round(6.5);
    EXPECT_EQ(core::facets(gem).faces.size(), 121U);
    expect_solid_of_facets(gem);
    const auto made = make_gem(gem);
    ASSERT_TRUE(made.has_value());
    EXPECT_TRUE(is_solids(*made));
}

TEST(MakeGem, ACuletIsOneFaceMore) {
    const Gem gem = with_culet(round(6.5), 0.03);
    EXPECT_EQ(core::facets(gem).faces.size(), 122U);
    expect_solid_of_facets(gem);
}

// At the smallest size the girdle is its 0.02 mm minimum and the halves'
// scallops thin it further: its vertical edges are still far longer than
// the modeling tolerance, and no two are merged.
TEST(MakeGem, TheSmallestAndTheLargestAreSolidsOfTheirFacets) {
    expect_solid_of_facets(round(GemSize::kMinimum));
    expect_solid_of_facets(round(GemSize::kMaximum));
}

TEST(MakeGem, SitsWhereItsFrameSaysWithItsVerticesAtTheFacetsPositions) {
    const Gem gem = round(6.5, tilted());
    expect_solid_of_facets(gem);
    const TopoDS_Shape solid = solid_of(gem);
    const core::Polyhedron polyhedron = core::facets(gem);
    NCollection_IndexedMap<TopoDS_Shape, TopTools_ShapeMapHasher> vertices;
    TopExp::MapShapes(solid, TopAbs_VERTEX, vertices);
    for (int index = 1; index <= vertices.Extent(); ++index) {
        const gp_Pnt point = BRep_Tool::Pnt(TopoDS::Vertex(vertices.FindKey(index)));
        const bool among = std::ranges::any_of(polyhedron.positions, [&point](const Point3& at) {
            return point.Distance(gp_Pnt{at.x, at.y, at.z}) < core::kCoincidence;
        });
        EXPECT_TRUE(among) << point.X() << ' ' << point.Y() << ' ' << point.Z();
    }
}

TEST(MakeGem, IsDrawnWithItsFacetEdges) {
    const Gem gem = round(6.5);
    const auto made = make_gem(gem);
    ASSERT_TRUE(made.has_value());
    const auto drawn = display(*made, Millimetres{0.01});
    ASSERT_TRUE(drawn.has_value()) << drawn.error().message;
    EXPECT_FALSE(drawn->mesh.triangles.empty());
    EXPECT_EQ(drawn->edges.edges.size(), edges_of(core::facets(gem)));
}

// A gem's solid is the solid of that gem alone: not of the same stone
// placed elsewhere, which encloses the same volume, nor of one with
// another culet; and a solid of the gem's volume that is not its solid is
// not taken for it.
TEST(MakeGem, IsTheSolidOfItsGemAlone) {
    const Gem gem = round(6.5, tilted());
    const auto made = make_gem(gem);
    ASSERT_TRUE(made.has_value()) << made.error().message;
    EXPECT_TRUE(is_solid_of(*made, gem).value_or(false));
    EXPECT_FALSE(is_solid_of(*made, round(6.5)).value_or(true));
    EXPECT_FALSE(is_solid_of(*made, with_culet(gem, 0.02)).value_or(true));
    const Millimetres side{std::cbrt(core::volume(core::facets(gem)))};
    const auto cube = make_box(side, side, side);
    ASSERT_TRUE(cube.has_value());
    EXPECT_FALSE(is_solid_of(*cube, gem).value_or(true));
}

constexpr std::array kFancyCuts{Cut::Oval, Cut::Pear, Cut::Marquise, Cut::Cushion, Cut::Heart};

Gem fancy(Cut cut, double length, double width, const Frame& frame = Frame::world()) {
    const auto size = GemSize::length_width(Millimetres{length}, Millimetres{width});
    EXPECT_TRUE(size.has_value());
    const auto gem = Gem::make(cut, size.value(), GemMaterial::Diamond, frame);
    EXPECT_TRUE(gem.has_value());
    return gem.value();
}

// The heart among them: its two halves' join is inside the solid, and the
// faces across it are one face each. Each cut at its standard ratio, and
// the heart, whose join is the one new path, at its maximum and placed
// off the origin and tilted: a solid of OpenCASCADE costs much under
// Valgrind, and core's tests already sweep every ratio's facets.
TEST(MakeGem, EveryFancyCutIsTheSolidOfItsFacets) {
    for (const Cut cut : kFancyCuts) {
        SCOPED_TRACE(core::facts(cut).key);
        const double ratio = core::standard_ratio(cut);
        std::vector<Gem> gems{fancy(cut, 9.0, 9.0 / ratio)};
        if (cut == Cut::Heart) {
            gems.push_back(fancy(cut, 9.0, 9.0 / core::maximum_ratio(cut), tilted()));
        }
        for (const Gem& gem : gems) {
            expect_solid_of_facets(gem);
            const auto made = make_gem(gem);
            ASSERT_TRUE(made.has_value()) << made.error().message;
            EXPECT_TRUE(is_solids(*made));
            EXPECT_TRUE(is_solid_of(*made, gem).value_or(false));
        }
    }
}

TEST(MakeGem, TheSmallestAndTheLargestHeartsAreSolidsOfTheirFacets) {
    const double longest = core::maximum_ratio(Cut::Heart);
    expect_solid_of_facets(fancy(Cut::Heart, GemSize::kMinimum * longest, GemSize::kMinimum));
    expect_solid_of_facets(fancy(Cut::Heart, GemSize::kMaximum, GemSize::kMaximum / longest));
}

TEST(MakeGem, AnOvalIsNotTheSolidOfAPearOfItsSize) {
    const auto made = make_gem(fancy(Cut::Oval, 7.0, 5.0));
    ASSERT_TRUE(made.has_value()) << made.error().message;
    EXPECT_FALSE(is_solid_of(*made, fancy(Cut::Pear, 7.0, 5.0)).value_or(true));
}

// Each step cut at its standard ratio, and the princess, whose chevrons
// are the one path that is not plain steps, also tilted off the origin.
TEST(MakeGem, EveryStepCutIsTheSolidOfItsFacets) {
    for (const Cut cut : {Cut::Emerald, Cut::Asscher, Cut::Baguette, Cut::Princess}) {
        SCOPED_TRACE(core::facts(cut).key);
        std::vector<Gem> gems{fancy(cut, 9.0, 9.0 / core::standard_ratio(cut))};
        if (cut == Cut::Princess) {
            gems.push_back(fancy(cut, 6.0, 6.0, tilted()));
        }
        for (const Gem& gem : gems) {
            expect_solid_of_facets(gem);
            const auto made = make_gem(gem);
            ASSERT_TRUE(made.has_value()) << made.error().message;
            EXPECT_TRUE(is_solid_of(*made, gem).value_or(false));
        }
    }
}

}  // namespace
}  // namespace lilivy::geometry
