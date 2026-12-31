// SPDX-License-Identifier: GPL-3.0-or-later
#include "rhino_reader.hpp"

#include <TopoDS_Shape.hxx>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <expected>
#include <filesystem>
#include <format>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <ranges>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "errors.hpp"
#include "file_errors.hpp"
#include "guarded.hpp"
#include "import_check.hpp"
#include "lilivy/core/colour.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/core/name.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interchange.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/mesh_import.hpp"
#include "lilivy/geometry/native.hpp"
#include "lilivy/geometry/rhino.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "rhino_brep.hpp"
#include "rhino_include.hpp"
#include "shape_access.hpp"

namespace lilivy::geometry {

namespace {

/// The tables read: settings (the unit and tolerance), layers, blocks and
/// objects. Bitmaps, textures, materials, embedded files, history and
/// plug-ins' tables are never read (ADR026).
constexpr unsigned kTables =
    static_cast<unsigned>(ON_3dmArchiveTableType::settings_table) |
    static_cast<unsigned>(ON_3dmArchiveTableType::layer_table) |
    static_cast<unsigned>(ON_3dmArchiveTableType::instance_definition_table) |
    static_cast<unsigned>(ON_3dmArchiveTableType::object_table);

/// The layer of an object whose file names none, as for STEP.
constexpr std::string_view kDefaultLayerName = "Default";
constexpr std::string_view kLayerSeparator = "::";

constexpr std::uintmax_t kMebibyte = std::uintmax_t{1024} * 1024;

/// The ratio of volumes below which a block instance's map is taken for
/// singular: a scale of 10^-4 in every direction, far past any a jewel
/// is drawn at.
constexpr double kSingular = 1e-12;

/// How many lines of what was left out a refusal of the whole file quotes.
constexpr std::size_t kQuotedLeftOut = 3;

using core::clean_name;

std::unexpected<GeometryError> model_error(std::string_view source, GeometryErrorKind kind,
                                           const core::Message& what) {
    return detail::fail(kind, core::marked("Message", "%1: %2"), source, what);
}

/// As above, `what` being `text` with `values` in its places.
template <typename... Values>
std::unexpected<GeometryError> model_error(std::string_view source, GeometryErrorKind kind,
                                           core::TextFor<sizeof...(Values)> text,
                                           const Values&... values) {
    return model_error(source, kind, core::Message{text, values...});
}

/// Why a file whose blocks nest deeper than `kRhinoNestingCap` is refused.
core::Message nested_too_deep() {
    return core::Message{
        core::marked("Message", "its blocks nest deeper than %1, the most a Rhino import takes"),
        kRhinoNestingCap};
}

std::unexpected<GeometryError> cancelled(std::string_view source) {
    return detail::fail(GeometryErrorKind::Cancelled,
                        core::marked("Message", "the import of %1 was cancelled"), source);
}

std::string utf8_of(const ON_wString& text) {
    const ON_String converted{text};
    const int length = converted.Length();
    if (length <= 0) {
        return {};
    }
    return std::string{converted.Array(), static_cast<std::size_t>(length)};
}

core::Rgb rgb_of(const ON_Color& colour) {
    return core::Rgb{.red = static_cast<std::uint8_t>(colour.Red()),
                     .green = static_cast<std::uint8_t>(colour.Green()),
                     .blue = static_cast<std::uint8_t>(colour.Blue())};
}

struct UuidLess {
    bool operator()(const ON_UUID& left, const ON_UUID& right) const noexcept {
        return ON_UuidCompare(&left, &right) < 0;
    }
};

// --- Layers -----------------------------------------------------------------

struct Layer {
    std::string path;
    core::Rgb colour;
};

/// `name` after `above`, a layer path already clean, as one path, cleaned.
std::string joined(const std::string& above, const std::string& name) {
    return above.empty() ? name : clean_name(above + std::string{kLayerSeparator} + name);
}

/// The model's layers, by index: each by its full path, its parents' names
/// before it, and its colour. Each layer's path is found once, from its
/// parent's, and each name cleaned as it is read, so that neither a long
/// name nor a deep tree costs more than the file holds. openNURBS clears a
/// parent it has not read yet, so no file it reads makes a cycle; a parent
/// met again on the way up is taken for the top all the same, and so is
/// one `kNativeLayerCap` levels up. The layers are walked in the file's
/// order, so the same file gives the same paths.
std::map<int, Layer> layers_of(const ONX_Model& model) {
    std::vector<std::reference_wrapper<const ON_Layer>> in_order;
    std::map<ON_UUID, const ON_Layer*, UuidLess> by_id;
    ONX_ModelComponentIterator each{model, ON_ModelComponent::Type::Layer};
    for (const ON_ModelComponent* component = each.FirstComponent(); component != nullptr;
         component = each.NextComponent()) {
        if (const ON_Layer* const layer = ON_Layer::Cast(component)) {
            in_order.emplace_back(*layer);
            by_id.insert_or_assign(layer->Id(), layer);
        }
    }
    std::map<ON_UUID, std::string, UuidLess> paths;
    std::map<int, Layer> layers;
    for (const ON_Layer& layer : in_order) {
        // Up from the layer to the first whose path is known, or the top.
        std::vector<const ON_Layer*> chain;
        std::set<ON_UUID, UuidLess> on_chain;
        const ON_Layer* at = &layer;
        while (at != nullptr && chain.size() < kNativeLayerCap && !paths.contains(at->Id()) &&
               on_chain.insert(at->Id()).second) {
            chain.push_back(at);
            const auto parent = by_id.find(at->ParentLayerId());
            at = parent == by_id.end() ? nullptr : parent->second;
        }
        const auto known = at == nullptr ? paths.end() : paths.find(at->Id());
        std::string path = known == paths.end() ? std::string{} : known->second;
        for (const ON_Layer* const below : std::views::reverse(chain)) {
            path = joined(path, clean_name(utf8_of(below->Name())));
            paths.insert_or_assign(below->Id(), path);
        }
        const std::string& own = paths.at(layer.Id());
        layers.insert_or_assign(layer.Index(),
                                Layer{.path = own.empty() ? std::string{kDefaultLayerName} : own,
                                      .colour = rgb_of(layer.Color())});
    }
    return layers;
}

// --- Blocks -----------------------------------------------------------------

const ON_InstanceRef* instance_of(const ON_ModelGeometryComponent& component) {
    return ON_InstanceRef::Cast(component.Geometry(nullptr));
}

/// A block (an instance definition) and what one instance of it places.
struct Block {
    const ON_InstanceDefinition* definition = nullptr;
    /// The objects it holds, in its order; none if it is linked.
    std::vector<const ON_ModelGeometryComponent*> members;
    /// Whether its objects live only in another file, which is never read: a
    /// block linked and embedded keeps a copy of them in this one.
    bool linked = false;
    enum class State : std::uint8_t { Unvisited, Visiting, Counted };
    State state = State::Unvisited;
    /// The objects one instance places, at every depth, counted to one
    /// past `kRhinoInstanceCap`; and how deep its blocks nest, itself 1.
    std::size_t placed = 0;
    std::size_t depth = 0;
};

using Blocks = std::map<ON_UUID, Block, UuidLess>;

std::string block_name(const Block& block) {
    const std::string name = clean_name(utf8_of(block.definition->Name()));
    return name.empty() ? std::string{"(unnamed)"} : name;
}

Blocks blocks_of(const ONX_Model& model) {
    Blocks blocks;
    ONX_ModelComponentIterator each{model, ON_ModelComponent::Type::InstanceDefinition};
    for (const ON_ModelComponent* component = each.FirstComponent(); component != nullptr;
         component = each.NextComponent()) {
        const ON_InstanceDefinition* const definition = ON_InstanceDefinition::Cast(component);
        if (definition == nullptr) {
            continue;
        }
        Block block{.definition = definition,
                    .members = {},
                    .linked = definition->InstanceDefinitionType() ==
                              ON_InstanceDefinition::IDEF_UPDATE_TYPE::Linked};
        if (!block.linked) {
            const ON_SimpleArray<ON_UUID>& ids = definition->InstanceGeometryIdList();
            for (int index = 0; index < ids.Count(); ++index) {
                const ON_ModelGeometryComponent& member =
                    model.ModelGeometryComponentFromId(ids[index]);
                if (member.Geometry(nullptr) != nullptr) {
                    block.members.push_back(&member);
                }
            }
        }
        blocks.insert_or_assign(definition->Id(), std::move(block));
    }
    return blocks;
}

/// `total` and `more`, at most one past `kRhinoInstanceCap`: a count past
/// the cap is refused however far past it is, and never overflows.
std::size_t add_capped(std::size_t total, std::size_t more) {
    constexpr std::size_t kPast = kRhinoInstanceCap + 1;
    return std::min(kPast, total + std::min(more, kPast));
}

/// The block an instance places, if the file holds it and it is not linked.
const Block* placed_block(const Blocks& blocks, const ON_InstanceRef& instance) {
    const auto found = blocks.find(instance.m_instance_definition_uuid);
    return found == blocks.end() || found->second.linked ? nullptr : &found->second;
}

/// Sets `block`'s count and depth from its members', every one counted.
std::expected<void, core::Message> finish_count(Block& block, const Blocks& blocks) {
    block.placed = 0;
    block.depth = 1;
    for (const ON_ModelGeometryComponent* member : block.members) {
        const ON_InstanceRef* const instance = instance_of(*member);
        if (instance == nullptr) {
            block.placed = add_capped(block.placed, 1);
        } else if (const Block* const inner = placed_block(blocks, *instance)) {
            block.placed = add_capped(block.placed, inner->placed);
            block.depth = std::max(block.depth, inner->depth + 1);
        }
    }
    if (block.depth > kRhinoNestingCap) {
        return std::unexpected{nested_too_deep()};
    }
    block.state = Block::State::Counted;
    return {};
}

/// Counts what one instance of each block places, before anything is
/// converted: depth first, each block once (memoised), with an explicit
/// stack rather than recursion, since a file decides how deep its blocks
/// nest. Refuses a block that holds an instance of itself at any depth,
/// and nesting deeper than `kRhinoNestingCap`; a count past
/// `kRhinoInstanceCap` stays one past it.
std::expected<void, core::Message> count_blocks(Blocks& blocks) {
    struct Frame {
        Block* block;
        std::size_t next;
    };
    for (auto& [id, root] : blocks) {
        if (root.state != Block::State::Unvisited) {
            continue;
        }
        root.state = Block::State::Visiting;
        std::vector<Frame> stack{Frame{.block = &root, .next = 0}};
        while (!stack.empty()) {
            Frame& top = stack.back();
            if (top.next == top.block->members.size()) {
                Block& done = *top.block;
                stack.pop_back();
                if (auto counted = finish_count(done, blocks); !counted) {
                    return counted;
                }
                continue;
            }
            const ON_InstanceRef* const instance = instance_of(*top.block->members[top.next]);
            ++top.next;
            if (instance == nullptr) {
                continue;
            }
            const auto inner = blocks.find(instance->m_instance_definition_uuid);
            if (inner == blocks.end() || inner->second.linked ||
                inner->second.state == Block::State::Counted) {
                continue;
            }
            if (inner->second.state == Block::State::Visiting) {
                return std::unexpected{core::Message{
                    core::marked("Message", "block \"%1\" holds an instance of itself"),
                    block_name(inner->second)}};
            }
            if (stack.size() >= kRhinoNestingCap) {
                return std::unexpected{nested_too_deep()};
            }
            inner->second.state = Block::State::Visiting;
            stack.push_back(Frame{.block = &inner->second, .next = 0});
        }
    }
    return {};
}

// --- Placing ----------------------------------------------------------------

/// An object of the file where it is to be converted: at the top, or in a
/// block, placed by every instance above it and the file's unit.
struct Placement {
    const ON_ModelGeometryComponent* component = nullptr;
    ON_Xform placement = ON_Xform::IdentityTransformation;
    /// The innermost block it is in, if any.
    const ON_InstanceDefinition* block = nullptr;
    /// The colour of the instance it is in, for an object coloured by its
    /// parent.
    std::optional<core::Rgb> parent_colour;
};

/// The objects at the top of the file, in its order: every object that is
/// in no block.
std::vector<const ON_ModelGeometryComponent*> top_objects(const ONX_Model& model) {
    std::vector<const ON_ModelGeometryComponent*> tops;
    ONX_ModelComponentIterator each{model, ON_ModelComponent::Type::ModelGeometry};
    for (const ON_ModelComponent* component = each.FirstComponent(); component != nullptr;
         component = each.NextComponent()) {
        const ON_ModelGeometryComponent* const placed = ON_ModelGeometryComponent::Cast(component);
        if (placed != nullptr && placed->Geometry(nullptr) != nullptr &&
            !placed->IsInstanceDefinitionGeometry()) {
            tops.push_back(placed);
        }
    }
    return tops;
}

const Layer* layer_of(const std::map<int, Layer>& layers, const ON_ModelGeometryComponent& object) {
    const ON_3dmObjectAttributes* const attributes = object.Attributes(nullptr);
    if (attributes == nullptr) {
        return nullptr;
    }
    const auto found = layers.find(attributes->m_layer_index);
    return found == layers.end() ? nullptr : &found->second;
}

/// The colour of `placed`: its own if the file says so, its instance's if
/// it says that, else its layer's (a material's colour is not read).
core::Rgb colour_of(const Placement& placed, const Layer* layer) {
    const core::Rgb by_layer = layer != nullptr ? layer->colour : kImportedColour;
    const ON_3dmObjectAttributes* const attributes = placed.component->Attributes(nullptr);
    if (attributes == nullptr) {
        return by_layer;
    }
    const ON::object_color_source source = attributes->ColorSource();
    if (source == ON::color_from_object) {
        return rgb_of(attributes->m_color);
    }
    if (source == ON::color_from_parent) {
        return placed.parent_colour.value_or(by_layer);
    }
    return by_layer;
}

/// What instances of blocks the file does not hold or does not read placed.
struct Unplaced {
    std::map<std::string, std::size_t> linked;
    std::size_t missing = 0;
    /// Placed by a map that is not an invertible affine one.
    std::size_t odd = 0;
};

/// Whether `placement`, the instances' maps times the file's unit scale,
/// whose own ratio of volumes is `unit_volume`, is a map the converter
/// takes (rhino_brep.hpp): every coefficient a number, affine (no
/// perspective), and invertible, the instances' part to the `kSingular`
/// ratio of volumes, so that a placed control point is exact and a placed
/// shape has a volume. The unit is left out of the ratio, which a file in
/// nanometres would otherwise put past it with no instance scaled at all.
bool is_placement(const ON_Xform& placement, double unit_volume) {
    if (!placement.IsValid() || !placement.IsAffine()) {
        return false;
    }
    const double ratio = placement.Determinant();
    return std::isfinite(ratio) && std::fabs(ratio) > kSingular * unit_volume;
}

/// Every object the file places, in its order, each instance flattened into
/// its block's objects at every depth. Run once `count_blocks` has bounded
/// how many there are.
std::vector<Placement> placements_of(const ONX_Model& model, const Blocks& blocks,
                                     const std::map<int, Layer>& layers, const ON_Xform& unit,
                                     Unplaced& unplaced) {
    const double unit_volume = std::fabs(unit.Determinant());
    std::vector<Placement> pending;
    const auto tops = top_objects(model);
    std::ranges::transform(std::views::reverse(tops), std::back_inserter(pending),
                           [&unit](const ON_ModelGeometryComponent* top) {
                               return Placement{.component = top,
                                                .placement = unit,
                                                .block = nullptr,
                                                .parent_colour = std::nullopt};
                           });
    std::vector<Placement> placements;
    while (!pending.empty()) {
        const Placement next = pending.back();
        pending.pop_back();
        const ON_InstanceRef* const instance = instance_of(*next.component);
        if (instance == nullptr) {
            placements.push_back(next);
            continue;
        }
        const auto found = blocks.find(instance->m_instance_definition_uuid);
        if (found == blocks.end()) {
            ++unplaced.missing;
            continue;
        }
        if (found->second.linked) {
            ++unplaced.linked[block_name(found->second)];
            continue;
        }
        const ON_Xform placement = next.placement * instance->m_xform;
        if (!is_placement(placement, unit_volume)) {
            ++unplaced.odd;
            continue;
        }
        const core::Rgb colour = colour_of(next, layer_of(layers, *next.component));
        const auto& members = found->second.members;
        const ON_InstanceDefinition* const block = found->second.definition;
        std::ranges::transform(
            std::views::reverse(members), std::back_inserter(pending),
            [&placement, block, &colour](const ON_ModelGeometryComponent* member) {
                return Placement{.component = member,
                                 .placement = placement,
                                 .block = block,
                                 .parent_colour = colour};
            });
    }
    return placements;
}

// --- Converting -------------------------------------------------------------

enum class Kind : std::uint8_t { Brep, Extrusion, Surface, SubD, Mesh, Curve, Other };

Kind kind_of(const ON_Geometry* geometry) {
    if (ON_Brep::Cast(geometry) != nullptr) {
        return Kind::Brep;
    }
    if (ON_Extrusion::Cast(geometry) != nullptr) {
        return Kind::Extrusion;
    }
    if (ON_SubD::Cast(geometry) != nullptr) {
        return Kind::SubD;
    }
    // A clipping plane is a plane surface to openNURBS, and no object.
    if (ON_ClippingPlaneSurface::Cast(geometry) != nullptr) {
        return Kind::Other;
    }
    if (ON_Surface::Cast(geometry) != nullptr) {
        return Kind::Surface;
    }
    if (ON_Mesh::Cast(geometry) != nullptr) {
        return Kind::Mesh;
    }
    if (ON_Curve::Cast(geometry) != nullptr) {
        return Kind::Curve;
    }
    return Kind::Other;
}

core::TextFor<0> kind_name(Kind kind) {
    switch (kind) {
        case Kind::Brep:
            return core::phrase("Message", "B-rep");
        case Kind::Extrusion:
            return core::phrase("Message", "extrusion");
        case Kind::Surface:
            return core::phrase("Message", "surface");
        case Kind::SubD:
            return core::phrase("Message", "SubD");
        case Kind::Mesh:
            return core::phrase("Message", "mesh");
        case Kind::Curve:
            return core::phrase("Message", "curve");
        case Kind::Other:
            break;
    }
    return core::phrase("Message", "object");
}

/// What a kind of object that is never imported is called, one and many.
struct OtherNames {
    core::TextFor<0> one;
    core::TextFor<0> many;
};

OtherNames other_names(const ON_Geometry& geometry) {
    if (ON_ClippingPlaneSurface::Cast(&geometry) != nullptr) {
        return {.one = core::phrase("Message", "clipping plane"),
                .many = core::phrase("Message", "clipping planes")};
    }
    switch (geometry.ObjectType()) {
        case ON::point_object:
            return {.one = core::phrase("Message", "point"),
                    .many = core::phrase("Message", "points")};
        case ON::pointset_object:
            return {.one = core::phrase("Message", "point cloud"),
                    .many = core::phrase("Message", "point clouds")};
        case ON::annotation_object:
            return {.one = core::phrase("Message", "annotation"),
                    .many = core::phrase("Message", "annotations")};
        case ON::text_dot:
            return {.one = core::phrase("Message", "text dot"),
                    .many = core::phrase("Message", "text dots")};
        case ON::hatch_object:
            return {.one = core::phrase("Message", "hatch"),
                    .many = core::phrase("Message", "hatches")};
        case ON::light_object:
            return {.one = core::phrase("Message", "light"),
                    .many = core::phrase("Message", "lights")};
        default:
            break;
    }
    return {.one = core::phrase("Message", "other object"),
            .many = core::phrase("Message", "other objects")};
}

std::size_t& count_of(RhinoImportReport& report, Kind kind) {
    switch (kind) {
        case Kind::Brep:
            return report.breps;
        case Kind::Extrusion:
            return report.extrusions;
        case Kind::Surface:
            return report.surfaces;
        case Kind::SubD:
            return report.subds;
        case Kind::Mesh:
            return report.meshes;
        case Kind::Curve:
        case Kind::Other:
            break;
    }
    return report.curves;
}

/// `brep`, placed, made a shape: refused if openNURBS finds it invalid.
std::expected<Shape, std::string> shape_of_brep(const ON_Brep& brep, const ON_Xform& placement,
                                                double tolerance) {
    if (!brep.IsValid(nullptr)) {
        return std::unexpected{std::string{"is not a valid B-rep"}};
    }
    std::string failure;
    TopoDS_Shape shape = detail::brep_shape(brep, placement, tolerance, failure);
    if (shape.IsNull()) {
        return std::unexpected{std::move(failure)};
    }
    return detail::ShapeAccess::wrap(std::move(shape));
}

/// An extrusion, a surface or a SubD, through its B-rep form.
std::expected<Shape, std::string> shape_of_form(const ON_Geometry& geometry,
                                                const ON_Xform& placement, double tolerance) {
    const std::unique_ptr<ON_Brep> form{geometry.BrepForm(nullptr)};
    if (form == nullptr) {
        return std::unexpected{std::string{"has no B-rep form"}};
    }
    return shape_of_brep(*form, placement, tolerance);
}

std::expected<Shape, std::string> shape_of_curve(const ON_Curve& curve, const ON_Xform& placement) {
    ON_NurbsCurve nurbs;
    if (!curve.IsValid(nullptr) || curve.GetNurbForm(nurbs, 0.0) == 0) {
        return std::unexpected{std::string{"is a curve with no NURBS form"}};
    }
    if (!nurbs.Transform(placement)) {
        return std::unexpected{std::string{"is a curve that cannot be placed"}};
    }
    std::string failure;
    TopoDS_Shape shape = detail::curve_shape(nurbs, failure);
    if (shape.IsNull()) {
        return std::unexpected{std::move(failure)};
    }
    return detail::ShapeAccess::wrap(std::move(shape));
}

/// `mesh`, placed, as a `core::Mesh` (its quads split in two) made a shape
/// by `shape_from_mesh`, named `source`.
std::expected<Shape, GeometryError> shape_of_mesh(const ON_Mesh& mesh, const ON_Xform& placement,
                                                  const core::Message& source,
                                                  const Interrupt& interrupt) {
    const int vertices = mesh.VertexCount();
    const int faces = mesh.FaceCount();
    std::size_t triangles = 0;
    for (int index = 0; index < faces; ++index) {
        triangles += mesh.m_F[index].IsQuad() ? std::size_t{2} : std::size_t{1};
    }
    if (triangles > kStlTriangleCap) {
        return detail::fail(GeometryErrorKind::InvalidArgument,
                            core::marked("Message",
                                         "%1: the mesh has more than %2 triangles, the most a mesh "
                                         "import takes"),
                            source, kStlTriangleCap);
    }
    core::Mesh made;
    made.positions.reserve(static_cast<std::size_t>(std::max(vertices, 0)));
    for (int index = 0; index < vertices; ++index) {
        const ON_3dPoint point = placement * mesh.Vertex(index);
        made.positions.push_back(core::Point3{.x = point.x, .y = point.y, .z = point.z});
    }
    // A map that reverses space turns each triangle inward unless wound back.
    const bool mirrored = placement.Determinant() < 0.0;
    made.triangles.reserve(triangles);
    for (int index = 0; index < faces; ++index) {
        const ON_MeshFace& face = mesh.m_F[index];
        const auto corner = [vertices](int vertex) -> std::optional<std::uint32_t> {
            return vertex >= 0 && vertex < vertices
                       ? std::optional{static_cast<std::uint32_t>(vertex)}
                       : std::nullopt;
        };
        const auto a = corner(face.vi[0]);
        const auto b = corner(face.vi[1]);
        const auto c = corner(face.vi[2]);
        const auto d = corner(face.vi[3]);
        if (!a || !b || !c || !d) {
            return detail::fail(GeometryErrorKind::InvalidArgument,
                                core::marked("Message", "%1: a face of the mesh names no vertex"),
                                source);
        }
        const auto add = [&made, mirrored](std::uint32_t first, std::uint32_t second,
                                           std::uint32_t third) {
            made.triangles.push_back(mirrored ? std::array{first, third, second}
                                              : std::array{first, second, third});
        };
        add(*a, *b, *c);
        if (face.IsQuad()) {
            add(*a, *c, *d);
        }
    }
    auto shape = shape_from_mesh(made, source, MeshImportOptions{}, interrupt);
    if (!shape) {
        return std::unexpected{std::move(shape).error()};
    }
    return std::move(shape->shape);
}

/// The shape of `placed`, of `kind`, named `label`: converted, then checked
/// as every shape read from a file is (`import_refusal`). An error's message
/// is the line the report gives it.
std::expected<Shape, GeometryError> convert_one(const Placement& placed, Kind kind,
                                                const core::Message& label, double tolerance,
                                                const Interrupt& interrupt) {
    const ON_Geometry& geometry = *placed.component->Geometry(nullptr);
    const core::Message described{core::marked("Message", "%1 (%2)"), label, kind_name(kind)};
    const auto refuse = [&described](const core::Message& why) {
        //: %1 is an object of a file, %2 what is wrong with it ("has no face").
        return detail::fail(GeometryErrorKind::InvalidArgument, core::marked("Message", "%1 %2"),
                            described, why);
    };
    if (kind == Kind::Mesh) {
        auto meshed =
            shape_of_mesh(*ON_Mesh::Cast(&geometry), placed.placement, described, interrupt);
        if (!meshed) {
            return meshed;
        }
        if (auto why = detail::import_refusal(detail::ShapeAccess::occt(*meshed))) {
            return refuse(*why);
        }
        return meshed;
    }
    std::expected<Shape, std::string> shape = [&]() -> std::expected<Shape, std::string> {
        switch (kind) {
            case Kind::Brep:
                return shape_of_brep(*ON_Brep::Cast(&geometry), placed.placement, tolerance);
            case Kind::Extrusion:
            case Kind::Surface:
            case Kind::SubD:
                return shape_of_form(geometry, placed.placement, tolerance);
            case Kind::Curve:
                return shape_of_curve(*ON_Curve::Cast(&geometry), placed.placement);
            case Kind::Mesh:
            case Kind::Other:
                break;
        }
        return std::unexpected{std::string{"is not imported"}};
    }();
    if (!shape) {
        // What is wrong with an object of a file that is read stays in
        // English, as in a document (`damaged`, native.cpp).
        return refuse(core::Message::verbatim(shape.error()));
    }
    if (auto why = detail::import_refusal(detail::ShapeAccess::occt(*shape))) {
        return refuse(*why);
    }
    return std::move(shape).value();
}

/// The name `placed` has in the file: its own, else its block's.
std::optional<std::string> name_in_file(const Placement& placed) {
    if (const ON_3dmObjectAttributes* const attributes = placed.component->Attributes(nullptr)) {
        if (std::string own = clean_name(utf8_of(attributes->Name())); !own.empty()) {
            return own;
        }
    }
    if (placed.block != nullptr) {
        if (std::string block = clean_name(utf8_of(placed.block->Name())); !block.empty()) {
            return block;
        }
    }
    return std::nullopt;
}

/// The millimetres in one of the model's units, if the model says.
std::optional<double> unit_scale_of(const ONX_Model& model) {
    const double scale = ON::UnitScale(model.m_settings.m_ModelUnitsAndTolerances.m_unit_system,
                                       ON::LengthUnitSystem::Millimeters);
    if (!std::isfinite(scale) || scale <= 0.0) {
        return std::nullopt;
    }
    return scale;
}

/// The tolerance to sew the model's faces within, in millimetres: its
/// absolute tolerance, at least `kModelingTolerance`, at most
/// `detail::kSewingCeiling`.
double sewing_tolerance(const ONX_Model& model, double unit_scale) {
    const double own = model.m_settings.m_ModelUnitsAndTolerances.m_absolute_tolerance * unit_scale;
    if (!std::isfinite(own)) {
        return kModelingTolerance.value();
    }
    return std::clamp(own, kModelingTolerance.value(), detail::kSewingCeiling);
}

/// An object as it is imported, before an unnamed one is given a name.
struct Found {
    std::optional<std::string> name;
    std::string layer;
    core::Rgb colour;
    Shape shape;
};

/// A kind never imported, and how many of it there are.
struct OtherKind {
    OtherNames names;
    std::size_t count = 0;
};

/// The kinds never imported, by the English name of one.
using Others = std::map<std::string_view, OtherKind>;

/// The lines of the report for the objects never imported and the instances
/// that placed nothing.
void report_unplaced(const Others& others, const Unplaced& unplaced, RhinoImportReport& report) {
    const auto leave_out = [&report]<typename... Values>(core::TextFor<sizeof...(Values)> text,
                                                         const Values&... values) {
        report.left_out.emplace_back(text, values...);
    };
    for (const auto& [name, kind] : others) {
        if (kind.count == 1) {
            leave_out(core::marked("Message", "1 %1, which is never imported"), kind.names.one);
        } else {
            leave_out(core::marked("Message", "%1 %2, which are never imported"), kind.count,
                      kind.names.many);
        }
    }
    for (const auto& [name, count] : unplaced.linked) {
        if (count == 1) {
            leave_out(core::marked("Message",
                                   "block \"%1\" (1 instance), which is linked to another file, "
                                   "which is not read"),
                      name);
        } else {
            leave_out(core::marked("Message",
                                   "block \"%1\" (%2 instances), which is linked to another "
                                   "file, which is not read"),
                      name, count);
        }
    }
    if (unplaced.missing == 1) {
        leave_out(core::marked("Message", "1 instance of a block the file does not hold"));
    } else if (unplaced.missing > 1) {
        leave_out(core::marked("Message", "%1 instances of a block the file does not hold"),
                  unplaced.missing);
    }
    if (unplaced.odd == 1) {
        leave_out(core::marked("Message",
                               "1 instance placed by a map that is not an invertible affine one"));
    } else if (unplaced.odd > 1) {
        leave_out(core::marked("Message",
                               "%1 instances placed by a map that is not an invertible affine one"),
                  unplaced.odd);
    }
}

/// Why the objects block instances place in `placements` would take too
/// much to convert, if they would: their bytes, as openNURBS holds them,
/// each counted once for every placement, past `kRhinoPlacedCap`.
std::optional<core::Message> over_placed_size(const std::vector<Placement>& placements) {
    std::map<const ON_ModelGeometryComponent*, std::uintmax_t> sizes;
    std::uintmax_t total = 0;
    for (const Placement& placed : placements) {
        if (placed.block == nullptr) {
            continue;  // In the file once, and bounded by its size.
        }
        const auto [at, fresh] = sizes.try_emplace(placed.component, 0);
        if (fresh) {
            at->second = placed.component->Geometry(nullptr)->SizeOf();
        }
        total += at->second;
        if (total > kRhinoPlacedCap) {
            return core::Message{
                core::marked("Message",
                             "its block instances place more than %1 MiB of geometry, the most a "
                             "Rhino import takes"),
                kRhinoPlacedCap / kMebibyte};
        }
    }
    return std::nullopt;
}

/// Why a model whose blocks are `blocks`, counted, would place too many
/// objects, if it would.
std::optional<core::Message> over_count(const ONX_Model& model, const Blocks& blocks) {
    // How many objects the instances at the top place, counted before any
    // is placed.
    std::size_t by_instance = 0;
    std::size_t at_top = 0;
    for (const ON_ModelGeometryComponent* top : top_objects(model)) {
        if (const ON_InstanceRef* const instance = instance_of(*top)) {
            if (const Block* const block = placed_block(blocks, *instance)) {
                by_instance = add_capped(by_instance, block->placed);
            }
        } else {
            ++at_top;
        }
    }
    if (by_instance > kRhinoInstanceCap) {
        return core::Message{
            core::marked("Message",
                         "its block instances place more than %1 objects, the most a Rhino import "
                         "takes"),
            kRhinoInstanceCap};
    }
    if (at_top + by_instance > kNativeObjectCap) {
        return core::Message{
            core::marked("Message", "it holds more than %1 objects, the most a document holds"),
            kNativeObjectCap};
    }
    return std::nullopt;
}

/// Each of `placements` converted, sewn within `tolerance`: what imports,
/// with what is left out and what is counted in `report` and `others`.
/// `Cancelled` once `interrupt` is stopped.
std::expected<std::vector<Found>, GeometryError> found_in(const std::vector<Placement>& placements,
                                                          const std::map<int, Layer>& layers,
                                                          double tolerance, std::string_view source,
                                                          const Interrupt& interrupt,
                                                          RhinoImportReport& report,
                                                          Others& others) {
    std::vector<Found> found;
    for (std::size_t index = 0; index < placements.size(); ++index) {
        if (interrupt.stopped()) {
            return cancelled(source);
        }
        interrupt.report(static_cast<double>(index) / static_cast<double>(placements.size()));
        const Placement& placed = placements[index];
        const ON_Geometry& geometry = *placed.component->Geometry(nullptr);
        const Kind kind = kind_of(&geometry);
        if (kind == Kind::Other) {
            const OtherNames names = other_names(geometry);
            ++others.try_emplace(names.one.english(), names).first->second.count;
            continue;
        }
        std::optional<std::string> name = name_in_file(placed);
        const core::Message label =
            name ? core::Message::verbatim(*name)
                 : core::Message{core::marked("Message", "object %1"), index + 1};
        auto shape = detail::guarded([&]() -> std::expected<Shape, GeometryError> {
            return convert_one(placed, kind, label, tolerance, interrupt);
        });
        if (!shape && shape.error().kind == GeometryErrorKind::Cancelled) {
            return cancelled(source);
        }
        if (!shape) {
            report.left_out.push_back(std::move(shape).error().message);
            continue;
        }
        ++count_of(report, kind);
        if (placed.block != nullptr) {
            ++report.instances;
        }
        const Layer* const layer = layer_of(layers, *placed.component);
        found.push_back(
            Found{.name = std::move(name),
                  .layer = layer != nullptr ? layer->path : std::string{kDefaultLayerName},
                  .colour = colour_of(placed, layer),
                  .shape = std::move(shape).value()});
    }
    return found;
}

/// Why a file from which nothing imports is refused, quoting the first of
/// what was left out.
core::Message nothing_imported(const std::vector<core::Message>& left_out) {
    if (left_out.empty()) {
        return core::phrase("Message", "the file holds no object that can be imported");
    }
    core::Message quoted = left_out.front();
    for (std::size_t index = 1; index < std::min(left_out.size(), kQuotedLeftOut); ++index) {
        quoted = core::Message{core::marked("Message", "%1; %2"), quoted, left_out[index]};
    }
    return core::Message{
        core::marked("Message", "the file holds no object that can be imported; left out: %1"),
        quoted};
}

/// Whether `found` are on more layers than a document holds.
bool over_layer_cap(const std::vector<Found>& found) {
    std::set<std::string> layer_names;
    return std::ranges::any_of(found, [&layer_names](const Found& each) {
        layer_names.insert(each.layer);
        return layer_names.size() > kNativeLayerCap;
    });
}

/// `found` as imported objects, an unnamed one named for `stem`, numbered
/// if there are several.
std::vector<ImportedObject> named(std::vector<Found> found, std::string_view stem) {
    std::vector<ImportedObject> objects;
    objects.reserve(found.size());
    for (std::size_t index = 0; index < found.size(); ++index) {
        Found& each = found[index];
        std::string name = std::move(each.name).value_or(
            found.size() == 1 ? std::string{stem} : std::format("{} {}", stem, index + 1));
        objects.push_back(ImportedObject{.name = std::move(name),
                                         .layer = std::move(each.layer),
                                         .colour = each.colour,
                                         .shape = std::move(each.shape)});
    }
    return objects;
}

/// The objects of `model`, read from `source`, whose unnamed objects are
/// named for `stem`.
std::expected<RhinoImport, GeometryError> convert(const ONX_Model& model, std::string_view source,
                                                  std::string_view stem,
                                                  const Interrupt& interrupt) {
    const auto unit_scale = unit_scale_of(model);
    if (!unit_scale) {
        return model_error(source, GeometryErrorKind::InvalidArgument,
                           core::marked("Message", "the file's unit cannot be read"));
    }
    Blocks blocks = blocks_of(model);
    if (auto counted = count_blocks(blocks); !counted) {
        return model_error(source, GeometryErrorKind::InvalidArgument, counted.error());
    }
    if (auto why = over_count(model, blocks)) {
        return model_error(source, GeometryErrorKind::InvalidArgument, *why);
    }
    const std::map<int, Layer> layers = layers_of(model);
    const ON_Xform unit = ON_Xform::DiagonalTransformation(*unit_scale);
    Unplaced unplaced;
    const std::vector<Placement> placements = placements_of(model, blocks, layers, unit, unplaced);
    if (auto why = over_placed_size(placements)) {
        return model_error(source, GeometryErrorKind::InvalidArgument, *why);
    }

    RhinoImport result;
    result.report.unit_scale = *unit_scale;
    Others others;
    auto found = found_in(placements, layers, sewing_tolerance(model, *unit_scale), source,
                          interrupt, result.report, others);
    if (!found) {
        return std::unexpected{std::move(found).error()};
    }
    report_unplaced(others, unplaced, result.report);
    if (found->empty()) {
        return model_error(source, GeometryErrorKind::InvalidArgument,
                           nothing_imported(result.report.left_out));
    }
    if (over_layer_cap(*found)) {
        return model_error(source, GeometryErrorKind::InvalidArgument,
                           core::marked("Message",
                                        "its objects are on more than %1 layers, the most a "
                                        "document holds"),
                           kNativeLayerCap);
    }
    result.objects = named(std::move(found).value(), stem);
    interrupt.report(1.0);
    return result;
}

/// Reads `archive`, the file `source`, as a model of the tables `kTables`
/// names, and converts it.
std::expected<RhinoImport, GeometryError> read_archive(ON_BinaryArchive& archive,
                                                       std::string_view source,
                                                       std::string_view stem,
                                                       const Interrupt& interrupt) {
    interrupt.stage(0, 2);
    // The incremental steps rather than ONX_Model::Read, which in openNURBS 8
    // ignores whether the tables before the objects were read and reads the
    // object table only when its bit is *missing* from the filter.
    const auto damaged = [&] {
        return model_error(source, GeometryErrorKind::InvalidArgument,
                           core::marked("Message", "the file is not a Rhino model, or is damaged"));
    };
    ONX_Model model;
    constexpr bool kManage = true;
    if (!model.IncrementalReadBegin(archive, kManage, kTables, nullptr) ||
        archive.CriticalErrorCount() != 0) {
        return damaged();
    }
    for (;;) {
        if (interrupt.stopped()) {
            return cancelled(source);
        }
        ON_ModelComponentReference read;
        if (!model.IncrementalReadModelGeometry(archive, kManage, kManage, kManage, 0, read)) {
            return damaged();
        }
        if (read.IsEmpty()) {
            break;
        }
    }
    if (!model.IncrementalReadFinish(archive, kManage, kTables, nullptr) ||
        archive.CriticalErrorCount() != 0 || archive.BadCRCCount() != 0) {
        return damaged();
    }
    interrupt.stage(1, 2);
    return convert(model, source, stem, interrupt);
}

std::unexpected<GeometryError> over_cap(std::string_view source) {
    return model_error(
        source, GeometryErrorKind::InvalidArgument,
        core::marked("Message", "the file is larger than %1 MiB, the most a Rhino import reads"),
        kRhinoFileCap / kMebibyte);
}

/// A file name without its extension, as `std::filesystem::path::stem`
/// gives one.
std::string_view stem_of(std::string_view name) {
    const auto dot = name.rfind('.');
    return dot == std::string_view::npos || dot == 0 ? name : name.substr(0, dot);
}

struct FileCloser {
    void operator()(FILE* file) const noexcept { ON_FileStream::Close(file); }
};

/// The file named `name` opened to read, through openNURBS: by its wide
/// name where the platform names files so (Windows), else by its bytes.
template <typename Char>
FILE* open_to_read(const Char* name) {
    if constexpr (std::is_same_v<Char, wchar_t>) {
        return ON_FileStream::Open(name, L"rb");
    } else {
        return ON_FileStream::Open(name, "rb");
    }
}

}  // namespace

namespace detail {

std::expected<RhinoImport, GeometryError> read_3dm(std::span<const std::byte> bytes,
                                                   std::string_view name,
                                                   const Interrupt& interrupt) noexcept {
    return guarded([&]() -> std::expected<RhinoImport, GeometryError> {
        rhino_session();
        if (bytes.empty()) {
            return model_error(name, GeometryErrorKind::InvalidArgument,
                               core::marked("Message", "the file is empty"));
        }
        if (bytes.size() > kRhinoFileCap) {
            return over_cap(name);
        }
        ON_Read3dmBufferArchive archive{bytes.size(), bytes.data(), false, 0, 0};
        return read_archive(archive, name, clean_name(stem_of(name)), interrupt);
    });
}

}  // namespace detail

std::expected<RhinoImport, GeometryError> import_3dm(const std::filesystem::path& path,
                                                     const Interrupt& interrupt) noexcept {
    return detail::guarded([&]() -> std::expected<RhinoImport, GeometryError> {
        detail::rhino_session();
        const auto size = detail::readable_size(path);
        if (!size) {
            return std::unexpected{size.error()};
        }
        const std::string source = detail::shown_name(path);
        if (*size > kRhinoFileCap) {
            return over_cap(source);
        }
        const std::unique_ptr<FILE, FileCloser> file{open_to_read(path.c_str())};
        if (file == nullptr) {
            return model_error(source, GeometryErrorKind::InvalidArgument,
                               core::marked("Message", "the file cannot be opened"));
        }
        ON_BinaryFile archive{ON::archive_mode::read3dm, file.get()};
        return read_archive(archive, source, clean_name(detail::utf8(path.stem())), interrupt);
    });
}

}  // namespace lilivy::geometry
