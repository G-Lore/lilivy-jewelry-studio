// SPDX-License-Identifier: GPL-3.0-or-later
//
// openNURBS through the overlay port (ADR026), before any converter of ours
// uses it: a .3dm archive written and read back in memory. Its point is less
// the round trip than the build: the inline code of openNURBS's headers is
// compiled here under every gate (GCC -Werror, Clang with ASan and UBSan,
// Valgrind, lint, MSVC /W4 /WX /permissive-).

#include "rhino_include.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <span>
#include <vector>

namespace lilivy::geometry::detail {
namespace {

constexpr int kBoxFaces = 6;

// The archive version our writer will use (ADR026: Rhino 7 and later).
constexpr int kArchiveVersion = 70;

/// A .3dm archive holding a 2 x 3 x 4 box brep, a one-triangle mesh and a
/// cubic NURBS curve, as the bytes openNURBS writes; empty if it would not.
std::vector<unsigned char> written_archive() {
    rhino_session();

    // ON_BrepBox's order: the bottom face counter-clockwise from the
    // origin, then the top face above it.
    const std::array<ON_3dPoint, 8> corners{ON_3dPoint{0.0, 0.0, 0.0}, ON_3dPoint{2.0, 0.0, 0.0},
                                            ON_3dPoint{2.0, 3.0, 0.0}, ON_3dPoint{0.0, 3.0, 0.0},
                                            ON_3dPoint{0.0, 0.0, 4.0}, ON_3dPoint{2.0, 0.0, 4.0},
                                            ON_3dPoint{2.0, 3.0, 4.0}, ON_3dPoint{0.0, 3.0, 4.0}};
    ON_Brep box;
    if (ON_BrepBox(corners.data(), &box) == nullptr) {
        return {};
    }

    ON_Mesh mesh(1, 3, false, false);
    mesh.SetVertex(0, ON_3dPoint{0.0, 0.0, 0.0});
    mesh.SetVertex(1, ON_3dPoint{1.0, 0.0, 0.0});
    mesh.SetVertex(2, ON_3dPoint{0.0, 1.0, 0.0});
    mesh.SetTriangle(0, 0, 1, 2);

    constexpr int kDimension = 3;
    constexpr int kOrder = 4;
    ON_NurbsCurve curve(kDimension, false, kOrder, kOrder);
    curve.SetCV(0, ON_3dPoint{0.0, 0.0, 0.0});
    curve.SetCV(1, ON_3dPoint{1.0, 2.0, 0.0});
    curve.SetCV(2, ON_3dPoint{3.0, 2.0, 0.0});
    curve.SetCV(3, ON_3dPoint{4.0, 0.0, 0.0});
    curve.MakeClampedUniformKnotVector();

    ONX_Model model;
    // Each one copied into the model, which owns the copies.
    for (const ON_Geometry* geometry : std::array<const ON_Geometry*, 3>{&box, &mesh, &curve}) {
        if (model.AddModelGeometryComponent(geometry, nullptr).IsEmpty()) {
            return {};
        }
    }

    ON_Write3dmBufferArchive archive(0, 0, kArchiveVersion, ON::Version());
    if (!model.Write(archive, kArchiveVersion)) {
        return {};
    }
    const std::span bytes{static_cast<const unsigned char*>(archive.Buffer()),
                          archive.SizeOfArchive()};
    return {bytes.begin(), bytes.end()};
}

bool read_archive(std::span<const unsigned char> bytes, ONX_Model& model) {
    rhino_session();
    ON_Read3dmBufferArchive archive(bytes.size(), bytes.data(), false, 0, 0);
    return model.Read(archive);
}

TEST(RhinoArchive, ReadsBackWhatItWrote) {
    const std::vector<unsigned char> bytes = written_archive();
    ASSERT_FALSE(bytes.empty());

    ONX_Model model;
    ASSERT_TRUE(read_archive(bytes, model));
    EXPECT_EQ(model.ActiveComponentCount(ON_ModelComponent::Type::ModelGeometry), 3U);

    std::size_t breps = 0;
    std::size_t meshes = 0;
    std::size_t curves = 0;
    ONX_ModelComponentIterator components(model, ON_ModelComponent::Type::ModelGeometry);
    for (const ON_ModelComponent* component = components.FirstComponent(); component != nullptr;
         component = components.NextComponent()) {
        const ON_ModelGeometryComponent* placed = ON_ModelGeometryComponent::Cast(component);
        ASSERT_NE(placed, nullptr);
        const ON_Geometry* geometry = placed->Geometry(nullptr);
        if (const ON_Brep* brep = ON_Brep::Cast(geometry); brep != nullptr) {
            ++breps;
            EXPECT_TRUE(brep->IsValid());
            EXPECT_EQ(brep->m_F.Count(), kBoxFaces);
        } else if (const ON_Mesh* mesh = ON_Mesh::Cast(geometry); mesh != nullptr) {
            ++meshes;
            EXPECT_EQ(mesh->FaceCount(), 1);
        } else if (const ON_NurbsCurve* curve = ON_NurbsCurve::Cast(geometry); curve != nullptr) {
            ++curves;
            EXPECT_TRUE(curve->IsValid());
        }
    }
    EXPECT_EQ(breps, 1U);
    EXPECT_EQ(meshes, 1U);
    EXPECT_EQ(curves, 1U);
}

TEST(RhinoArchive, RefusesATruncatedArchive) {
    const std::vector<unsigned char> bytes = written_archive();
    ASSERT_FALSE(bytes.empty());

    ONX_Model model;
    EXPECT_FALSE(read_archive(std::span{bytes}.first(bytes.size() / 2), model));
}

TEST(RhinoArchive, StartsTheSessionOnceHoweverOftenCalled) {
    rhino_session();
    rhino_session();
    // ON::Begin sets the library status to 2 when it has run to its end.
    EXPECT_EQ(ON::LibraryStatus(), 2U);
}

}  // namespace
}  // namespace lilivy::geometry::detail
