// SPDX-License-Identifier: GPL-3.0-or-later
#include "slices.hpp"

#include <gtest/gtest.h>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepBuilderAPI_Copy.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepGProp.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <BRep_Builder.hxx>
#include <GProp_GProps.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Shape.hxx>
#include <gp.hxx>
#include <gp_Ax1.hxx>
#include <gp_Ax2.hxx>
#include <gp_Dir.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>
#include <gp_Vec.hxx>

#include <array>
#include <numbers>

#include "lilivy/core/ring_profile.hpp"
#include "lilivy/core/ring_size.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/boolean.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/ring.hpp"
#include "lilivy/geometry/shape.hpp"
#include "shape_access.hpp"

namespace lilivy::geometry::detail {
namespace {

using core::Millimetres;

/// Wider than any face here turns, and narrower.
constexpr double kNoneWide = 1000.0;
constexpr double kAllWide = 0.0;

int faces_of(const TopoDS_Shape& shape) {
    int count = 0;
    for (TopExp_Explorer face{shape, TopAbs_FACE}; face.More(); face.Next()) {
        ++count;
    }
    return count;
}

double volume_of(const TopoDS_Shape& shape) {
    GProp_GProps properties;
    BRepGProp::VolumeProperties(shape, properties, 1e-6);
    return properties.Mass();
}

/// `shape` as `rejoined` takes it: its own, on the surfaces it lies on.
TopoDS_Shape own(const TopoDS_Shape& shape) {
    BRepBuilderAPI_Copy copy{shape, false, false};
    return copy.Shape();
}

/// That `shape` is valid, with `faces` faces, and encloses `volume`.
void expect_whole(const TopoDS_Shape& shape, int faces, double volume) {
    EXPECT_TRUE(BRepCheck_Analyzer{shape}.IsValid());
    EXPECT_EQ(faces_of(shape), faces);
    EXPECT_NEAR(volume_of(shape), volume, volume * 1e-5);
}

/// A comfort-fit ring `width` mm wide and `thickness` mm thick: its outside
/// is a torus whose face runs over the start of the turn about the torus's
/// own circle.
TopoDS_Shape ring(double width, double thickness) {
    const auto profile = core::profile_outline(core::ProfileKind::ComfortFit, Millimetres{width},
                                               Millimetres{thickness})
                             .value();
    return ShapeAccess::occt(
        make_shank(core::RingSize::from_us(core::UsRingSize::from_number(7.0).value()), profile,
                   profile)
            .value());
}

// A ring's inside and outside are cut into twelfths where they are wide and
// quarters where they are not, its flat sides left whole; joined back, they
// are the ring's four faces.
TEST(Slices, ARingIsCutAndJoinedBack) {
    const TopoDS_Shape band = ring(4.0, 2.2);
    const double volume = volume_of(band);
    const SlicedShape twelfths = sliced(band, kAllWide);
    EXPECT_EQ(twelfths.slices.size(), 24U);
    expect_whole(twelfths.shape, 26, volume);
    const SlicedShape quarters = sliced(band, kNoneWide);
    EXPECT_EQ(quarters.slices.size(), 8U);
    expect_whole(quarters.shape, 10, volume);
    expect_whole(rejoined(own(twelfths.shape), twelfths.slices), 4, volume);
    expect_whole(rejoined(own(quarters.shape), quarters.slices), 4, volume);
}

// A ring that carries a placement, as a part of a STEP assembly does, is
// joined back like one that lies where it was made.
TEST(Slices, APlacedRingIsCutAndJoinedBack) {
    gp_Trsf turn;
    turn.SetRotation(gp_Ax1{gp_Pnt{1.0, 2.0, 3.0}, gp_Dir{1.0, 2.0, 0.5}}, 0.7);
    const TopoDS_Shape band = ring(4.0, 2.2).Moved(TopLoc_Location{turn});
    const SlicedShape twelfths = sliced(band, kAllWide);
    EXPECT_EQ(twelfths.slices.size(), 24U);
    expect_whole(rejoined(own(twelfths.shape), twelfths.slices), 4, volume_of(band));
}

// One post set twice, as an assembly repeats a part: both lie on the same
// surfaces, each in its own place, and each has its own slices back.
TEST(Slices, APartSetTwiceIsJoinedBackInBothPlaces) {
    const TopoDS_Shape once = BRepPrimAPI_MakeCylinder{5.0, 4.0}.Shape();
    gp_Trsf aside;
    aside.SetTranslation(gp_Vec{20.0, 0.0, 0.0});
    TopoDS_Compound both;
    const BRep_Builder builder;
    builder.MakeCompound(both);
    builder.Add(both, once);
    builder.Add(both, once.Moved(TopLoc_Location{aside}));
    const SlicedShape quarters = sliced(both, kNoneWide);
    EXPECT_EQ(faces_of(quarters.shape), 2 * (2 + 4));
    expect_whole(rejoined(own(quarters.shape), quarters.slices), 2 * 3,
                 2.0 * 100.0 * std::numbers::pi);
}

// A shape with nothing to cut is handed back as it is: a box, and a ball no
// wider than what meets it.
TEST(Slices, LeavesFlatFacesAndSmallBallsWhole) {
    for (const TopoDS_Shape& shape : {TopoDS_Shape{BRepPrimAPI_MakeBox{1.0, 2.0, 3.0}.Shape()},
                                      TopoDS_Shape{BRepPrimAPI_MakeSphere{1.0}.Shape()}}) {
        const SlicedShape same = sliced(shape, kNoneWide);
        EXPECT_TRUE(same.slices.empty());
        EXPECT_TRUE(same.shape.IsSame(shape));
    }
}

/// A post of radius 5 and height 4 about Z, its wall's seam at +X.
TopoDS_Shape post() { return BRepPrimAPI_MakeCylinder{5.0, 4.0}.Shape(); }

/// What is left of `shape`, in slices, once `tool` is cut from it, with the
/// slices joined back.
TopoDS_Shape cut_in_slices(const TopoDS_Shape& shape, const TopoDS_Shape& tool) {
    const SlicedShape parts = sliced(shape, kNoneWide);
    BRepAlgoAPI_Cut cut{parts.shape, tool};
    return rejoined(own(cut.Shape()), parts.slices);
}

// A hole across the end of a slice, where its two halves are on two
// slices, is one hole in one wall: five faces more, a box's sides and its
// bottom.
TEST(Slices, AHoleAcrossTwoSlicesIsOneHole) {
    const TopoDS_Shape tool =
        BRepPrimAPI_MakeBox{gp_Pnt{-1.0, 4.0, 1.0}, gp_Pnt{1.0, 6.0, 3.0}}.Shape();
    const TopoDS_Shape left = cut_in_slices(post(), tool);
    const double taken = volume_of(post()) - volume_of(BRepAlgoAPI_Cut{post(), tool}.Shape());
    expect_whole(left, 3 + 5, (100.0 * std::numbers::pi) - taken);
}

// A wall cut through at the seam's opposite side only is one face still, on
// either side of the seam: joined where slices end, and closed on neither.
// Cut through on the seam's own side too, it is two.
TEST(Slices, AWallCutThroughIsJoinedUpToTheCut) {
    const TopoDS_Shape far_slot =
        BRepPrimAPI_MakeBox{gp_Pnt{-6.0, -1.0, -1.0}, gp_Pnt{-4.0, 1.0, 5.0}}.Shape();
    const TopoDS_Shape near_slot =
        BRepPrimAPI_MakeBox{gp_Pnt{4.0, -1.0, -1.0}, gp_Pnt{6.0, 1.0, 5.0}}.Shape();
    const TopoDS_Shape open = cut_in_slices(post(), far_slot);
    EXPECT_TRUE(BRepCheck_Analyzer{open}.IsValid());
    // The wall ends at the seam, as the whole one did: a face on each side.
    EXPECT_EQ(faces_of(open), 2 + 2 + 3);
    const TopoDS_Shape parted = cut_in_slices(BRepAlgoAPI_Cut{post(), far_slot}.Shape(), near_slot);
    EXPECT_TRUE(BRepCheck_Analyzer{parted}.IsValid());
    EXPECT_EQ(faces_of(parted), 2 + 2 + 3 + 3);
}

// A wall that runs over the seam, as joining faces leaves one: its slices
// are where the wall is of the turn, not where the turn starts. A post cut
// to half has a round wall from −90° to 90°; a hole through its middle,
// where its two slices meet, stays one hole in one wall.
TEST(Slices, AWallOverTheSeamIsJoinedWhereItLies) {
    const Shape round = ShapeAccess::wrap(post());
    const std::array left_half{ShapeAccess::wrap(
        BRepPrimAPI_MakeBox{gp_Pnt{-6.0, -6.0, -1.0}, gp_Pnt{0.0, 6.0, 5.0}}.Shape())};
    const auto half = boolean_difference(round, left_half);
    ASSERT_TRUE(half.has_value()) << half.error().message.text();
    const TopoDS_Shape& wall = ShapeAccess::occt(*half);
    ASSERT_EQ(faces_of(wall), 4);
    const TopoDS_Shape tool =
        BRepPrimAPI_MakeBox{gp_Pnt{4.0, -1.0, 1.0}, gp_Pnt{6.0, 1.0, 3.0}}.Shape();
    const TopoDS_Shape holed = cut_in_slices(wall, tool);
    EXPECT_TRUE(BRepCheck_Analyzer{holed}.IsValid());
    EXPECT_EQ(faces_of(holed), 4 + 5);
}

// Metal a boolean has left is cut into slices again for the next one, and is
// valid still: here a ring with a hole over its edge. The kernel leaves the
// ends of some slices at two ranges of parameters, one on each side.
TEST(Slices, ARingWithAHoleOverItsEdgeIsCutAgain) {
    const TopoDS_Shape tool =
        BRepPrimAPI_MakeCylinder{gp_Ax2{gp_Pnt{0.6, -0.76, 8.0}, gp_Dir{0.0, -0.7, 1.0}}, 0.55, 6.0}
            .Shape();
    const auto holed =
        boolean_difference(ShapeAccess::wrap(ring(4.0, 1.8)), std::array{ShapeAccess::wrap(tool)},
                           Interrupt::never(), Contact::Exact);
    ASSERT_TRUE(holed.has_value()) << holed.error().message.text();
    EXPECT_TRUE(BRepCheck_Analyzer{sliced(ShapeAccess::occt(*holed), kAllWide).shape}.IsValid());
}

// Slices know their place whatever turn the kernel gives a hole's edges:
// a hole over the start of the torus's own circle stays in the ring.
TEST(Slices, AHoleOverTheStartOfATorusStaysInTheFace) {
    const TopoDS_Shape band = ring(4.0, 2.2);
    const TopoDS_Shape tool =
        BRepPrimAPI_MakeCylinder{gp_Ax2{gp_Pnt{0.3, 0.9, 9.5}, gp::DZ()}, 0.5, 5.0}.Shape();
    const TopoDS_Shape left = cut_in_slices(band, tool);
    EXPECT_TRUE(BRepCheck_Analyzer{left}.IsValid());
    EXPECT_EQ(faces_of(left), 4 + 2);
}

}  // namespace
}  // namespace lilivy::geometry::detail
