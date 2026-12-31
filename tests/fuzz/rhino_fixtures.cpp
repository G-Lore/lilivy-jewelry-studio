// SPDX-License-Identifier: GPL-3.0-or-later
#include "rhino_fixtures.hpp"

#include <array>
#include <cstddef>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

#include "rhino_include.hpp"

namespace lilivy::geometry::rhino_fixtures {
namespace {

// The archive version our writer will use (ADR026: Rhino 7 and later).
constexpr int kArchiveVersion = 70;

/// How deep the corpus's fan-out and chain go: past the instance cap and
/// the nesting cap.
constexpr int kCorpusFanOut = 14;
constexpr int kCorpusChain = 40;

/// The bytes openNURBS writes for `model`; none if it would not.
Bytes written(ONX_Model& model) {
    // Started once, as the reader starts it (rhino_session): the corpus
    // generator links openNURBS alone, without the geometry layer.
    static const bool started = [] {
        ON::Begin();
        return true;
    }();
    static_cast<void>(started);
    ON_Write3dmBufferArchive archive(0, 0, kArchiveVersion, ON::Version());
    if (!model.Write(archive, kArchiveVersion)) {
        return {};
    }
    const std::span bytes{static_cast<const std::byte*>(archive.Buffer()), archive.SizeOfArchive()};
    return {bytes.begin(), bytes.end()};
}

/// A cube of side `kSide` from `corner`.
void make_cube(ON_Brep& brep, const ON_3dPoint& corner = ON_3dPoint::Origin) {
    // ON_BrepBox's order: the bottom face counter-clockwise from the
    // corner, then the top face above it.
    const std::array<ON_3dPoint, 8> corners{
        corner + ON_3dVector{0.0, 0.0, 0.0},       corner + ON_3dVector{kSide, 0.0, 0.0},
        corner + ON_3dVector{kSide, kSide, 0.0},   corner + ON_3dVector{0.0, kSide, 0.0},
        corner + ON_3dVector{0.0, 0.0, kSide},     corner + ON_3dVector{kSide, 0.0, kSide},
        corner + ON_3dVector{kSide, kSide, kSide}, corner + ON_3dVector{0.0, kSide, kSide}};
    ON_BrepBox(corners.data(), &brep);
}

ON_UUID add(ONX_Model& model, const ON_Object& geometry,
            const ON_3dmObjectAttributes* attributes = nullptr) {
    return model.AddModelGeometryComponent(&geometry, attributes).ModelComponentId();
}

ON_3dmObjectAttributes named(const wchar_t* name) {
    ON_3dmObjectAttributes attributes;
    attributes.m_name = name;
    return attributes;
}

/// The attributes of an object a block holds.
ON_3dmObjectAttributes in_block() {
    ON_3dmObjectAttributes attributes;
    attributes.SetMode(ON::idef_object);
    ON_CreateUuid(attributes.m_uuid);
    return attributes;
}

ON_UUID add_cube_in_block(ONX_Model& model) {
    ON_Brep cube;
    make_cube(cube);
    const ON_3dmObjectAttributes attributes = in_block();
    return add(model, cube, &attributes);
}

ON_UUID add_block(ONX_Model& model, const wchar_t* name, std::span<const ON_UUID> members,
                  const ON_UUID& id = ON_nil_uuid) {
    ON_InstanceDefinition block;
    block.SetName(name);
    if (ON_UuidCompare(&id, &ON_nil_uuid) != 0) {
        block.SetId(id);
    }
    ON_SimpleArray<ON_UUID> ids;
    for (const ON_UUID& member : members) {
        ids.Append(member);
    }
    block.SetInstanceGeometryIdList(ids);
    block.SetInstanceDefinitionType(ON_InstanceDefinition::IDEF_UPDATE_TYPE::Static);
    return model.AddModelComponent(block).ModelComponentId();
}

ON_UUID add_instance(ONX_Model& model, const ON_UUID& block, const ON_Xform& placement,
                     bool inside_block) {
    ON_InstanceRef instance;
    instance.m_instance_definition_uuid = block;
    instance.m_xform = placement;
    const ON_3dmObjectAttributes attributes = inside_block ? in_block() : ON_3dmObjectAttributes{};
    return add(model, instance, &attributes);
}

/// The plate of `plate_with_hole`.
void make_plate(ON_Brep& brep) {
    const std::array<ON_3dPoint, 4> corners{ON_3dPoint{0.0, 0.0, 0.0}, ON_3dPoint{kSide, 0.0, 0.0},
                                            ON_3dPoint{kSide, kSide, 0.0},
                                            ON_3dPoint{0.0, kSide, 0.0}};
    std::array<ON_LineCurve, 4> sides{
        ON_LineCurve{corners[0], corners[1]}, ON_LineCurve{corners[1], corners[2]},
        ON_LineCurve{corners[2], corners[3]}, ON_LineCurve{corners[3], corners[0]}};
    ON_SimpleArray<ON_Curve*> outline;
    for (ON_LineCurve& side : sides) {
        outline.Append(&side);
    }
    ON_BrepTrimmedPlane(ON_Plane::World_xy, outline, true, &brep);
    ON_ArcCurve circle{ON_Circle{
        ON_Plane{ON_3dPoint{kSide / 2.0, kSide / 2.0, 0.0}, ON_3dVector::ZAxis}, kHoleRadius}};
    ON_SimpleArray<ON_Curve*> hole;
    hole.Append(&circle);
    brep.NewPlanarFaceLoop(0, ON_BrepLoop::inner, hole, true);
}

/// The cube of `mesh_cube`.
ON_Mesh cube_mesh() {
    constexpr int kFaces = 6;
    constexpr int kVertices = 8;
    ON_Mesh mesh(kFaces, kVertices, false, false);
    const std::array<ON_3dPoint, kVertices> corners{
        ON_3dPoint{0.0, 0.0, 0.0},       ON_3dPoint{kSide, 0.0, 0.0},
        ON_3dPoint{kSide, kSide, 0.0},   ON_3dPoint{0.0, kSide, 0.0},
        ON_3dPoint{0.0, 0.0, kSide},     ON_3dPoint{kSide, 0.0, kSide},
        ON_3dPoint{kSide, kSide, kSide}, ON_3dPoint{0.0, kSide, kSide}};
    for (int index = 0; index < kVertices; ++index) {
        mesh.SetVertex(index, corners.at(static_cast<std::size_t>(index)));
    }
    // Each quad counter-clockwise seen from outside.
    const std::array<std::array<int, 4>, kFaces> quads{
        std::array{0, 3, 2, 1}, std::array{4, 5, 6, 7}, std::array{0, 1, 5, 4},
        std::array{1, 2, 6, 5}, std::array{2, 3, 7, 6}, std::array{3, 0, 4, 7}};
    for (int index = 0; index < kFaces; ++index) {
        const auto& [a, b, c, d] = quads.at(static_cast<std::size_t>(index));
        mesh.SetQuad(index, a, b, c, d);
    }
    return mesh;
}

/// How many points an edge of `make_patch` passes through in space.
constexpr int kPatchEdgePoints = 256;

/// The patch of `revolved_patch`. Its edges' curves in space are polylines
/// through points of the face: the reader builds its own from the trims,
/// and openNURBS checks the two agree only at their ends.
void make_patch(ON_Brep& brep) {
    auto profile = std::make_unique<ON_LineCurve>(
        ON_3dPoint{kCylinderRadius, 0.0, 0.0}, ON_3dPoint{kCylinderRadius, 0.0, kCylinderHeight});
    profile->SetDomain(0.0, kCylinderHeight);
    auto surface = std::make_unique<ON_RevSurface>();
    // The surface deletes its profile, and the brep its surface and curves.
    surface->m_curve = profile.release();
    surface->m_axis = ON_Line{ON_3dPoint::Origin, ON_3dPoint{0.0, 0.0, 1.0}};
    surface->m_angle = ON_Interval{0.0, 2.0 * ON_PI};
    surface->m_t = surface->m_angle;
    const ON_RevSurface& on = *surface;
    const int surface_index = brep.AddSurface(surface.release());
    // Angle and height: the triangle's corners, counter-clockwise.
    const std::array corners{ON_2dPoint{kPatchFrom, 0.0}, ON_2dPoint{kPatchTo, 0.0},
                             ON_2dPoint{kPatchTo, kCylinderHeight}};
    // By index: each new vertex may move the others.
    std::array<int, 3> vertices{};
    for (std::size_t index = 0; index < corners.size(); ++index) {
        vertices.at(index) =
            brep.NewVertex(on.PointAt(corners.at(index).x, corners.at(index).y), 0.0)
                .m_vertex_index;
    }
    ON_BrepFace& face = brep.NewFace(surface_index);
    ON_BrepLoop& loop = brep.NewLoop(ON_BrepLoop::outer, face);
    for (std::size_t index = 0; index < corners.size(); ++index) {
        const std::size_t next = (index + 1) % corners.size();
        const ON_2dPoint from = corners.at(index);
        const ON_2dPoint to = corners.at(next);
        ON_3dPointArray points;
        for (int step = 0; step <= kPatchEdgePoints; ++step) {
            const double fraction = static_cast<double>(step) / kPatchEdgePoints;
            const ON_2dPoint at = from + (fraction * (to - from));
            points.Append(on.PointAt(at.x, at.y));
        }
        auto in_space = std::make_unique<ON_PolylineCurve>(points);
        const int curve_index = brep.AddEdgeCurve(in_space.release());
        ON_BrepEdge& edge = brep.NewEdge(brep.m_V[vertices.at(index)], brep.m_V[vertices.at(next)],
                                         curve_index, nullptr, 0.0);
        const int trim_curve =
            brep.AddTrimCurve(std::make_unique<ON_LineCurve>(from, to).release());
        ON_BrepTrim& trim = brep.NewTrim(edge, false, loop, trim_curve);
        trim.m_tolerance[0] = 0.0;
        trim.m_tolerance[1] = 0.0;
    }
    // Lazily: openNURBS cannot measure an edge, and would unset its tolerance.
    brep.SetTolerancesBoxesAndFlags(true);
}

/// `levels` blocks above one holding a cube, each holding `fan` instances
/// of the next; one instance of the first at the top.
Bytes nested(int levels, int fan) {
    ONX_Model model;
    const std::array bottom{add_cube_in_block(model)};
    ON_UUID below = add_block(model, L"Level", bottom);
    for (int level = 0; level < levels; ++level) {
        std::vector<ON_UUID> members;
        for (int copy = 0; copy < fan; ++copy) {
            members.push_back(add_instance(
                model, below, ON_Xform::TranslationTransformation(kColumnStep * copy, 0.0, 0.0),
                true));
        }
        below = add_block(model, L"Level", members);
    }
    add_instance(model, below, ON_Xform::IdentityTransformation, false);
    return written(model);
}

}  // namespace

Bytes box(bool inches) {
    ONX_Model model;
    if (inches) {
        model.m_settings.m_ModelUnitsAndTolerances.m_unit_system =
            ON_UnitSystem{ON::LengthUnitSystem::Inches};
    }
    ON_Brep cube;
    make_cube(cube);
    add(model, cube);
    return written(model);
}

Bytes sphere() {
    ONX_Model model;
    ON_Brep brep;
    ON_BrepSphere(ON_Sphere{ON_3dPoint::Origin, kSphereRadius}, &brep);
    add(model, brep);
    return written(model);
}

Bytes cylinder() {
    ONX_Model model;
    ON_Brep brep;
    ON_BrepCylinder(ON_Cylinder{ON_Circle{ON_Plane::World_xy, kCylinderRadius}, kCylinderHeight},
                    true, true, &brep);
    add(model, brep);
    return written(model);
}

Bytes plate_with_hole() {
    ONX_Model model;
    ON_Brep brep;
    make_plate(brep);
    add(model, brep);
    return written(model);
}

Bytes revolved_patch() {
    ONX_Model model;
    ON_Brep brep;
    make_patch(brep);
    add(model, brep);
    return written(model);
}

Bytes mirrored() {
    ONX_Model model;
    ON_Brep plate;
    make_plate(plate);
    const ON_3dmObjectAttributes plate_attributes = in_block();
    const std::array plate_member{add(model, plate, &plate_attributes)};
    const ON_UUID plate_block = add_block(model, L"Plate", plate_member);
    // One quad, counter-clockwise seen from above: a mesh that does not
    // close, which only its winding turns.
    ON_Mesh square(1, 4, false, false);
    square.SetVertex(0, ON_3dPoint{0.0, 0.0, 0.0});
    square.SetVertex(1, ON_3dPoint{kSide, 0.0, 0.0});
    square.SetVertex(2, ON_3dPoint{kSide, kSide, 0.0});
    square.SetVertex(3, ON_3dPoint{0.0, kSide, 0.0});
    square.SetQuad(0, 0, 1, 2, 3);
    const ON_3dmObjectAttributes square_attributes = in_block();
    const std::array square_member{add(model, square, &square_attributes)};
    const ON_UUID square_block = add_block(model, L"Square", square_member);
    const ON_Xform mirror = ON_Xform::DiagonalTransformation(-1.0, 1.0, 1.0);
    add_instance(model, plate_block, mirror, false);
    add_instance(model, square_block,
                 ON_Xform::TranslationTransformation(0.0, kRowStep, 0.0) * mirror, false);
    return written(model);
}

Bytes extrusion() {
    ONX_Model model;
    const std::unique_ptr<ON_Extrusion> solid{ON_Extrusion::Cylinder(
        ON_Cylinder{ON_Circle{ON_Plane::World_xy, kCylinderRadius}, kCylinderHeight}, true, true)};
    if (solid == nullptr) {
        return {};
    }
    add(model, *solid);
    return written(model);
}

Bytes mesh_cube() {
    ONX_Model model;
    const ON_Mesh mesh = cube_mesh();
    add(model, mesh);
    return written(model);
}

Bytes nurbs_curve() {
    ONX_Model model;
    constexpr int kDimension = 3;
    constexpr int kOrder = 4;
    ON_NurbsCurve curve(kDimension, false, kOrder, kOrder);
    curve.SetCV(0, ON_3dPoint{0.0, 0.0, 0.0});
    curve.SetCV(1, ON_3dPoint{1.0, 2.0, 0.0});
    curve.SetCV(2, ON_3dPoint{3.0, 2.0, 0.0});
    curve.SetCV(3, ON_3dPoint{4.0, 0.0, 0.0});
    curve.MakeClampedUniformKnotVector();
    add(model, curve);
    return written(model);
}

Bytes nested_instances() {
    ONX_Model model;
    const std::array cube{add_cube_in_block(model)};
    const ON_UUID cube_block = add_block(model, L"Cube", cube);
    const std::array pair{
        add_instance(model, cube_block, ON_Xform::IdentityTransformation, true),
        add_instance(model, cube_block, ON_Xform::TranslationTransformation(kColumnStep, 0.0, 0.0),
                     true)};
    const ON_UUID pair_block = add_block(model, L"Pair", pair);
    add_instance(model, pair_block, ON_Xform::IdentityTransformation, false);
    add_instance(model, pair_block, ON_Xform::TranslationTransformation(0.0, kRowStep, 0.0), false);
    return written(model);
}

Bytes self_reference() {
    ONX_Model model;
    ON_UUID loop = ON_nil_uuid;
    ON_CreateUuid(loop);
    const std::array member{add_instance(model, loop, ON_Xform::IdentityTransformation, true)};
    add_block(model, L"Loop", member, loop);
    add_instance(model, loop, ON_Xform::IdentityTransformation, false);
    return written(model);
}

Bytes fan_out(int levels) { return nested(levels, 2); }

Bytes chain(int levels) { return nested(levels, 1); }

Bytes layered() {
    ONX_Model model;
    ON_Layer metal;
    metal.SetName(L"Metal");
    metal.SetColor(ON_Color{128, 128, 128});
    const ON_Layer* const parent =
        ON_Layer::FromModelComponentRef(model.AddModelComponent(metal), nullptr);
    if (parent == nullptr) {
        return {};
    }
    ON_Layer shank;
    shank.SetName(L"Shank");
    shank.SetParentLayerId(parent->Id());
    shank.SetColor(ON_Color{255, 0, 0});
    const ON_Layer* const child =
        ON_Layer::FromModelComponentRef(model.AddModelComponent(shank), nullptr);
    if (child == nullptr) {
        return {};
    }
    ON_3dmObjectAttributes attributes;
    attributes.m_layer_index = child->Index();
    attributes.SetColorSource(ON::color_from_layer);
    ON_Brep cube;
    make_cube(cube);
    add(model, cube, &attributes);
    return written(model);
}

Bytes spoofed_name() {
    ONX_Model model;
    ON_Brep cube;
    make_cube(cube);
    const ON_3dmObjectAttributes attributes = named(L"Ring\u202Egpj.exe");
    add(model, cube, &attributes);
    return written(model);
}

Bytes invalid_brep() {
    ONX_Model model;
    ON_Brep broken;
    make_cube(broken);
    broken.m_L[0].m_ti.Remove(0);
    const ON_3dmObjectAttributes broken_name = named(L"Broken");
    add(model, broken, &broken_name);
    ON_Brep good;
    make_cube(good, ON_3dPoint{kColumnStep, 0.0, 0.0});
    const ON_3dmObjectAttributes good_name = named(L"Good");
    add(model, good, &good_name);
    return written(model);
}

Bytes leftovers() {
    ONX_Model model;
    ON_Brep cube;
    make_cube(cube);
    add(model, cube);
    ON_InstanceDefinition linked;
    linked.SetName(L"Setting");
    linked.SetLinkedFileReference(ON_InstanceDefinition::IDEF_UPDATE_TYPE::Linked,
                                  L"/elsewhere/setting.3dm");
    const ON_UUID block = model.AddModelComponent(linked).ModelComponentId();
    add_instance(model, block, ON_Xform::IdentityTransformation, false);
    const ON_Point point{ON_3dPoint{1.0, 2.0, 3.0}};
    add(model, point);
    return written(model);
}

Bytes counted_leftovers(int each) {
    ONX_Model model;
    ON_Brep cube;
    make_cube(cube);
    add(model, cube);
    const ON_3dmObjectAttributes attributes = in_block();
    const std::array member{add(model, cube, &attributes)};
    const ON_UUID block = add_block(model, L"Bead", member);
    ON_InstanceDefinition linked;
    linked.SetName(L"Setting");
    linked.SetLinkedFileReference(ON_InstanceDefinition::IDEF_UPDATE_TYPE::Linked,
                                  L"/elsewhere/setting.3dm");
    const ON_UUID elsewhere = model.AddModelComponent(linked).ModelComponentId();
    ON_UUID unknown = ON_nil_uuid;
    ON_CreateUuid(unknown);
    for (int index = 0; index < each; ++index) {
        const ON_Point point{ON_3dPoint{1.0 * index, 2.0, 3.0}};
        add(model, point);
        add_instance(model, elsewhere, ON_Xform::IdentityTransformation, false);
        add_instance(model, unknown, ON_Xform::IdentityTransformation, false);
        add_instance(model, block, ON_Xform::DiagonalTransformation(0.0), false);
    }
    return written(model);
}

Bytes embedded_link() {
    ONX_Model model;
    const std::array cube{add_cube_in_block(model)};
    ON_InstanceDefinition block;
    block.SetName(L"Setting");
    ON_SimpleArray<ON_UUID> ids;
    ids.Append(cube.front());
    block.SetInstanceGeometryIdList(ids);
    block.SetLinkedFileReference(ON_InstanceDefinition::IDEF_UPDATE_TYPE::LinkedAndEmbedded,
                                 L"/elsewhere/setting.3dm");
    const ON_UUID id = model.AddModelComponent(block).ModelComponentId();
    add_instance(model, id, ON_Xform::IdentityTransformation, false);
    return written(model);
}

Bytes odd_placements() {
    ONX_Model model;
    ON_Brep plate;
    make_plate(plate);
    const ON_3dmObjectAttributes attributes = in_block();
    const std::array member{add(model, plate, &attributes)};
    const ON_UUID block = add_block(model, L"Plate", member);
    add_instance(model, block, ON_Xform::IdentityTransformation, false);
    add_instance(model, block, ON_Xform::DiagonalTransformation(0.0), false);
    constexpr double kPerspective = 0.01;
    ON_Xform perspective = ON_Xform::IdentityTransformation;
    perspective.m_xform[3][0] = kPerspective;
    add_instance(model, block, perspective, false);
    ON_Xform not_a_number = ON_Xform::IdentityTransformation;
    not_a_number.m_xform[0][1] = ON_DBL_QNAN;
    add_instance(model, block, not_a_number, false);
    return written(model);
}

Bytes loose_vertex() {
    ONX_Model model;
    ON_Brep cube;
    make_cube(cube);
    cube.m_V[0].m_tolerance = kLooseVertex;
    add(model, cube);
    return written(model);
}

Bytes nanometre_block() {
    ONX_Model model;
    model.m_settings.m_ModelUnitsAndTolerances.m_unit_system =
        ON_UnitSystem{ON::LengthUnitSystem::Nanometers};
    ON_Brep cube;
    make_cube(cube);
    cube.Transform(ON_Xform::DiagonalTransformation(kNanometreGrowth));
    const ON_3dmObjectAttributes attributes = in_block();
    const std::array member{add(model, cube, &attributes)};
    const ON_UUID block = add_block(model, L"Bead", member);
    add_instance(model, block, ON_Xform::IdentityTransformation, false);
    return written(model);
}

Bytes stretched_loose_vertex() {
    ONX_Model model;
    ON_Brep cube;
    make_cube(cube);
    cube.m_V[0].m_tolerance = kStretchedVertex;
    const ON_3dmObjectAttributes attributes = in_block();
    const std::array member{add(model, cube, &attributes)};
    const ON_UUID block = add_block(model, L"Cube", member);
    add_instance(model, block, ON_Xform::DiagonalTransformation(kVertexStretch), false);
    return written(model);
}

Bytes heavy_instances() {
    ONX_Model model;
    constexpr int kPoints = kHeavyCells + 1;
    ON_Mesh grid(kHeavyCells * kHeavyCells, kPoints * kPoints, false, false);
    const double step = kSide / kHeavyCells;
    for (int row = 0; row < kPoints; ++row) {
        for (int column = 0; column < kPoints; ++column) {
            grid.SetVertex((row * kPoints) + column, ON_3dPoint{column * step, row * step, 0.0});
        }
    }
    for (int row = 0; row < kHeavyCells; ++row) {
        for (int column = 0; column < kHeavyCells; ++column) {
            const int corner = (row * kPoints) + column;
            grid.SetQuad((row * kHeavyCells) + column, corner, corner + 1, corner + kPoints + 1,
                         corner + kPoints);
        }
    }
    const ON_3dmObjectAttributes attributes = in_block();
    const std::array member{add(model, grid, &attributes)};
    const ON_UUID grid_block = add_block(model, L"Grid", member);
    std::vector<ON_UUID> row;
    for (int copy = 0; copy < kHeavyFan; ++copy) {
        row.push_back(
            add_instance(model, grid_block,
                         ON_Xform::TranslationTransformation(kColumnStep * copy, 0.0, 0.0), true));
    }
    const ON_UUID row_block = add_block(model, L"Row", row);
    for (int copy = 0; copy < kHeavyFan; ++copy) {
        add_instance(model, row_block,
                     ON_Xform::TranslationTransformation(0.0, kRowStep * copy, 0.0), false);
    }
    return written(model);
}

std::vector<Named> corpus() {
    std::vector<Named> files;
    files.push_back({"box.3dm", box()});
    files.push_back({"box_inches.3dm", box(true)});
    files.push_back({"sphere.3dm", sphere()});
    files.push_back({"cylinder.3dm", cylinder()});
    files.push_back({"plate_with_hole.3dm", plate_with_hole()});
    files.push_back({"revolved_patch.3dm", revolved_patch()});
    files.push_back({"extrusion.3dm", extrusion()});
    files.push_back({"mesh_cube.3dm", mesh_cube()});
    files.push_back({"nurbs_curve.3dm", nurbs_curve()});
    files.push_back({"nested_instances.3dm", nested_instances()});
    files.push_back({"mirrored.3dm", mirrored()});
    files.push_back({"self_reference.3dm", self_reference()});
    files.push_back({"fan_out.3dm", fan_out(kCorpusFanOut)});
    files.push_back({"chain.3dm", chain(kCorpusChain)});
    files.push_back({"layered.3dm", layered()});
    files.push_back({"spoofed_name.3dm", spoofed_name()});
    files.push_back({"invalid_brep.3dm", invalid_brep()});
    files.push_back({"leftovers.3dm", leftovers()});
    files.push_back({"embedded_link.3dm", embedded_link()});
    files.push_back({"odd_placements.3dm", odd_placements()});
    files.push_back({"heavy_instances.3dm", heavy_instances()});
    files.push_back({"loose_vertex.3dm", loose_vertex()});
    files.push_back({"nanometre_block.3dm", nanometre_block()});
    files.push_back({"stretched_loose_vertex.3dm", stretched_loose_vertex()});
    return files;
}

}  // namespace lilivy::geometry::rhino_fixtures
