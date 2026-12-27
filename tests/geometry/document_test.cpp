// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/document.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <numbers>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

#include "lilivy/core/alloy.hpp"
#include "lilivy/core/colour.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/role.hpp"
#include "lilivy/core/snap.hpp"
#include "lilivy/core/transform.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/display.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/primitives.hpp"
#include "lilivy/geometry/shape.hpp"

namespace lilivy::geometry {
namespace {

using core::LayerError;
using core::LayerId;
using core::LayerTable;
using core::Millimetres;

constexpr core::Rgb kRed{.red = 255, .green = 0, .blue = 0};
constexpr core::Rgb kBlue{.red = 0, .green = 0, .blue = 255};
constexpr Millimetres kDeflection{0.1};

Shape box() {
    auto shape = make_box(Millimetres{2.0}, Millimetres{3.0}, Millimetres{4.0});
    EXPECT_TRUE(shape.has_value());
    return *std::move(shape);
}

Edit add_box(std::string name, LayerId layer) {
    auto edit = Edit::add_object(std::move(name), layer, box(), kDeflection);
    EXPECT_TRUE(edit.has_value());
    return *std::move(edit);
}

/// Adds a layer and returns its id: the last in the table.
LayerId add_layer(Document& document, std::string name, core::Rgb colour) {
    EXPECT_TRUE(document.push(Edit::add_layer(std::move(name), colour)));
    return document.layers().layers().back().id;
}

/// Everything an edit can change, in a form that compares whole.
using LayerRow =
    std::tuple<std::uint32_t, std::string, std::uint8_t, std::uint8_t, std::uint8_t, bool, bool>;
using ObjectRow = std::tuple<std::uint32_t, std::string, std::uint32_t, std::size_t, std::size_t,
                             std::uint32_t, core::ObjectRole>;
struct Snapshot {
    std::vector<LayerRow> layers;
    std::uint32_t current;
    std::vector<ObjectRow> objects;

    friend bool operator==(const Snapshot&, const Snapshot&) = default;
};

Snapshot snapshot(const Document& document) {
    Snapshot result{.layers = {}, .current = document.layers().current().value(), .objects = {}};
    for (const core::Layer& layer : document.layers().layers()) {
        result.layers.emplace_back(layer.id.value(), layer.name, layer.colour.red,
                                   layer.colour.green, layer.colour.blue, layer.visible,
                                   layer.locked);
    }
    for (const Object& object : document.model().objects()) {
        result.objects.emplace_back(object.id.value(), object.name, object.layer.value(),
                                    object.mesh.triangles.size(), object.edges.edges.size(),
                                    object.revision, object.role);
    }
    return result;
}

TEST(Document, UndoAddRemovesTheObjectAndItsMesh) {
    Document document;
    const LayerId stones = add_layer(document, "Stones", kRed);
    ASSERT_TRUE(document.push(add_box("Box", stones)));
    ASSERT_EQ(document.model().objects().size(), 1U);
    const Object& added = document.model().objects().front();
    EXPECT_EQ(added.layer, stones);
    EXPECT_EQ(added.name, "Box");
    EXPECT_EQ(added.mesh.triangles.size(), 12U);  // Six faces, two triangles each.
    EXPECT_EQ(added.edges.edges.size(), 12U);
    EXPECT_EQ(added.revision, 0U);
    EXPECT_TRUE(document.model().uses(stones));

    ASSERT_TRUE(document.undo());
    EXPECT_TRUE(document.model().objects().empty());
    EXPECT_FALSE(document.model().uses(stones));
    EXPECT_TRUE(document.model().visible_items(document.layers()).empty());
    // The layer was a separate edit, still done.
    EXPECT_TRUE(document.layers().layer(stones).has_value());
}

TEST(Document, RedoAddRestoresTheSameObject) {
    Document document;
    ASSERT_TRUE(document.push(add_box("Box", LayerTable::kDefaultLayer)));
    const Snapshot added = snapshot(document);
    ASSERT_TRUE(document.undo());
    ASSERT_EQ(document.redo(), true);
    EXPECT_EQ(snapshot(document), added);
}

TEST(Document, VisibleItemsLeaveOutHiddenLayers) {
    Document document;
    const LayerId stones = add_layer(document, "Stones", kRed);
    ASSERT_TRUE(document.push(add_box("Gold", LayerTable::kDefaultLayer)));
    ASSERT_TRUE(document.push(add_box("Ruby", stones)));
    const ObjectId gold = document.model().objects()[0].id;
    const ObjectId ruby = document.model().objects()[1].id;

    auto items = document.model().visible_items(document.layers());
    ASSERT_EQ(items.size(), 2U);
    EXPECT_EQ(items[0].id, gold);
    EXPECT_EQ(items[0].colour, LayerTable::kDefaultColour);
    EXPECT_EQ(items[1].id, ruby);
    EXPECT_EQ(items[1].colour, kRed);
    EXPECT_EQ(&items[1].mesh.get(), &document.model().objects()[1].mesh);
    EXPECT_EQ(&items[1].edges.get(), &document.model().objects()[1].edges);
    EXPECT_EQ(items[1].revision, document.model().objects()[1].revision);

    ASSERT_TRUE(document.push(Edit::set_layer_visible(stones, false)));
    items = document.model().visible_items(document.layers());
    ASSERT_EQ(items.size(), 1U);
    EXPECT_EQ(items[0].id, gold);
    // Hidden, not gone.
    EXPECT_EQ(document.model().objects().size(), 2U);

    ASSERT_TRUE(document.undo());
    EXPECT_EQ(document.model().visible_items(document.layers()).size(), 2U);
}

TEST(Document, LayerInUseCannotBeRemoved) {
    Document document;
    const LayerId stones = add_layer(document, "Stones", kRed);
    ASSERT_TRUE(document.push(add_box("Ruby", stones)));
    const Snapshot before = snapshot(document);

    EXPECT_EQ(document.push(Edit::remove_layer(stones)),
              std::unexpected(EditError{LayerError::InUse}));
    EXPECT_EQ(snapshot(document), before);

    const ObjectId ruby = document.model().objects().front().id;
    ASSERT_TRUE(document.push(Edit::remove_object(ruby)));
    ASSERT_TRUE(document.push(Edit::remove_layer(stones)));
    EXPECT_FALSE(document.layers().layer(stones).has_value());
    ASSERT_TRUE(document.undo());
    ASSERT_TRUE(document.undo());
    EXPECT_EQ(snapshot(document), before);
}

TEST(Document, LockedLayerKeepsItsObjects) {
    Document document;
    const LayerId stones = add_layer(document, "Stones", kRed);
    ASSERT_TRUE(document.push(add_box("Ruby", stones)));
    const ObjectId ruby = document.model().objects().front().id;
    ASSERT_TRUE(document.push(Edit::set_layer_locked(stones, true)));
    const Snapshot locked = snapshot(document);

    const auto rejected = std::unexpected(EditError{ModelError::LayerLocked});
    EXPECT_EQ(document.push(Edit::remove_object(ruby)), rejected);
    EXPECT_EQ(document.push(Edit::move_to_layer(ruby, LayerTable::kDefaultLayer)), rejected);
    EXPECT_EQ(document.push(add_box("Sapphire", stones)), rejected);
    EXPECT_EQ(snapshot(document), locked);
}

TEST(Document, MoveToLayerUndoes) {
    Document document;
    const LayerId stones = add_layer(document, "Stones", kRed);
    ASSERT_TRUE(document.push(add_box("Ruby", LayerTable::kDefaultLayer)));
    const ObjectId ruby = document.model().objects().front().id;
    ASSERT_TRUE(document.push(Edit::move_to_layer(ruby, stones)));
    EXPECT_EQ(document.model().objects().front().layer, stones);
    ASSERT_TRUE(document.undo());
    EXPECT_EQ(document.model().objects().front().layer, LayerTable::kDefaultLayer);

    EXPECT_EQ(document.push(Edit::move_to_layer(ruby, LayerId{99})),
              std::unexpected(EditError{LayerError::NoSuchLayer}));
    EXPECT_EQ(document.push(Edit::move_to_layer(ObjectId{99}, stones)),
              std::unexpected(EditError{ModelError::NoSuchObject}));
}

TEST(Document, RejectedEditLeavesHistoryAlone) {
    Document document;
    const LayerId stones = add_layer(document, "Stones", kRed);
    ASSERT_TRUE(document.undo());
    const Snapshot before = snapshot(document);

    EXPECT_EQ(document.push(Edit::rename_layer(LayerTable::kDefaultLayer, "")),
              std::unexpected(EditError{LayerError::EmptyName}));
    EXPECT_EQ(snapshot(document), before);
    EXPECT_FALSE(document.can_undo());
    ASSERT_TRUE(document.can_redo());
    ASSERT_EQ(document.redo(), true);
    EXPECT_TRUE(document.layers().layer(stones).has_value());
}

// An object's revision counts changes to its geometry. No edit so far
// changes that (replacing a shape will): renaming or recolouring its layer,
// hiding it, making another current or moving the object to another layer
// change how it is drawn, which `DisplayItem` carries, not what. Undo and
// redo of each leave it too.
TEST(Document, RevisionCountsGeometryOnly) {
    Document document;
    const LayerId stones = add_layer(document, "Stones", kRed);
    ASSERT_TRUE(document.push(add_box("Ruby", stones)));
    const ObjectId ruby = document.model().objects().front().id;
    const auto revision = [&document, ruby] {
        const auto object = document.model().object(ruby);
        EXPECT_TRUE(object.has_value());
        return object ? object->get().revision : ~0U;
    };
    ASSERT_EQ(revision(), 0U);

    for (Edit edit : {Edit::rename_layer(stones, "Gems"), Edit::set_layer_colour(stones, kBlue),
                      Edit::set_layer_visible(stones, false), Edit::set_current_layer(stones),
                      Edit::move_to_layer(ruby, LayerTable::kDefaultLayer),
                      Edit::set_metal(ruby, core::Alloy::Platinum950)}) {
        ASSERT_TRUE(document.push(std::move(edit)));
        EXPECT_EQ(revision(), 0U);
        ASSERT_TRUE(document.undo());
        EXPECT_EQ(revision(), 0U);
        ASSERT_EQ(document.redo(), true);
        EXPECT_EQ(revision(), 0U);
    }
}

/// An edit that gives `id` a cylinder of radius 1 and height 2 for a shape.
Edit replace_with_cylinder(ObjectId id) {
    auto edit = make_cylinder(core::Point3{0.0, 0.0, 0.0}, core::Vector3{0.0, 0.0, 1.0},
                              Millimetres{1.0}, Millimetres{2.0})
                    .and_then([id](const Shape& shape) {
                        return Edit::replace_shape(id, shape, kDeflection);
                    });
    EXPECT_TRUE(edit.has_value());
    return *std::move(edit);
}

double volume_of(const Document& document, ObjectId id) {
    const auto object = document.model().object(id);
    EXPECT_TRUE(object.has_value());
    return object ? volume(object->get().shape).value_or(-1.0) : -1.0;
}

std::size_t centres_of(const Object& object) {
    return static_cast<std::size_t>(
        std::ranges::count(object.snaps, core::SnapKind::Centre, &core::SnapCandidate::kind));
}

// An object carries the snap candidates of its shape: those `display` finds
// when it is added, its new shape's when the shape is replaced, and the old
// ones again on undo.
TEST(Document, SnapsFollowTheShape) {
    Document document;
    ASSERT_TRUE(document.push(add_box("Ruby", LayerTable::kDefaultLayer)));
    const ObjectId ruby = document.model().objects().front().id;
    const auto drawn = display(box(), kDeflection);
    ASSERT_TRUE(drawn.has_value());
    EXPECT_EQ(document.model().objects().front().snaps.size(), drawn->snaps.size());
    EXPECT_EQ(document.model().objects().front().snaps.size(), 20U);
    EXPECT_EQ(centres_of(document.model().objects().front()), 0U);

    ASSERT_TRUE(document.push(replace_with_cylinder(ruby)));
    EXPECT_EQ(centres_of(document.model().objects().front()), 2U);
    ASSERT_TRUE(document.undo());
    EXPECT_EQ(document.model().objects().front().snaps.size(), 20U);
    ASSERT_EQ(document.redo(), true);
    EXPECT_EQ(centres_of(document.model().objects().front()), 2U);
    ASSERT_TRUE(document.undo());
    ASSERT_TRUE(document.undo());
    ASSERT_EQ(document.redo(), true);
    EXPECT_EQ(document.model().objects().front().snaps.size(), 20U);
}

// A replaced shape keeps the object: its id, name, layer and place, with the
// new shape's mesh and edges and a new revision. Undo gives back the old
// shape, mesh, edges and revision; redo the new ones, under the revision
// they had. A revision is never handed out twice, so a second replacement
// after an undo takes another.
TEST(Document, ReplaceShapeKeepsTheObject) {
    Document document;
    const LayerId stones = add_layer(document, "Stones", kRed);
    ASSERT_TRUE(document.push(add_box("Ruby", stones)));
    ASSERT_TRUE(document.push(add_box("Gold", LayerTable::kDefaultLayer)));
    const ObjectId ruby = document.model().objects().front().id;
    const Snapshot before = snapshot(document);
    const Object& first = document.model().objects().front();
    const std::size_t box_triangles = first.mesh.triangles.size();

    ASSERT_TRUE(document.push(replace_with_cylinder(ruby)));
    const Object& replaced = document.model().objects().front();
    EXPECT_EQ(replaced.id, ruby);
    EXPECT_EQ(replaced.name, "Ruby");
    EXPECT_EQ(replaced.layer, stones);
    EXPECT_NE(replaced.revision, 0U);
    EXPECT_NE(replaced.mesh.triangles.size(), box_triangles);
    EXPECT_NEAR(volume_of(document, ruby), 2.0 * std::numbers::pi, 1e-9);
    const std::uint32_t revision = replaced.revision;
    const Snapshot after = snapshot(document);

    ASSERT_TRUE(document.undo());
    EXPECT_EQ(snapshot(document), before);
    EXPECT_NEAR(volume_of(document, ruby), 24.0, 1e-9);
    ASSERT_EQ(document.redo(), true);
    EXPECT_EQ(snapshot(document), after);
    EXPECT_EQ(document.model().objects().front().revision, revision);

    ASSERT_TRUE(document.undo());
    ASSERT_TRUE(document.push(replace_with_cylinder(ruby)));
    EXPECT_NE(document.model().objects().front().revision, revision);
    EXPECT_NE(document.model().objects().front().revision, 0U);
}

TEST(Document, ReplaceShapeIsRejectedOnALockedLayerOrNoObject) {
    Document document;
    ASSERT_TRUE(document.push(add_box("Ruby", LayerTable::kDefaultLayer)));
    const ObjectId ruby = document.model().objects().front().id;
    ASSERT_TRUE(document.push(Edit::set_layer_locked(LayerTable::kDefaultLayer, true)));
    const Snapshot locked = snapshot(document);
    EXPECT_EQ(document.push(replace_with_cylinder(ruby)),
              std::unexpected(EditError{ModelError::LayerLocked}));
    EXPECT_EQ(snapshot(document), locked);
    EXPECT_NEAR(volume_of(document, ruby), 24.0, 1e-9);
    EXPECT_EQ(document.push(replace_with_cylinder(ObjectId{99})),
              std::unexpected(EditError{ModelError::NoSuchObject}));
}

constexpr core::ObjectRole kPlain{core::Plain{}};
constexpr core::ObjectRole kRoseGold{core::Metal{.alloy = core::Alloy::Gold18kRose}};

core::ObjectRole role_of(const Document& document, ObjectId id) {
    const auto object = document.model().object(id);
    EXPECT_TRUE(object.has_value());
    return object ? object->get().role : kPlain;
}

// An object is plain unless it is added with a role, which undo takes away
// with it and redo brings back.
TEST(DocumentRole, AnAddedObjectTakesItsRole) {
    Document document;
    ASSERT_TRUE(document.push(add_box("Plain", LayerTable::kDefaultLayer)));
    auto metal = Edit::add_object("Shank", LayerTable::kDefaultLayer, box(), kDeflection,
                                  core::Metal{.alloy = core::Alloy::Gold18kRose});
    ASSERT_TRUE(metal.has_value());
    ASSERT_TRUE(document.push(*std::move(metal)));
    const ObjectId plain = document.model().objects()[0].id;
    const ObjectId shank = document.model().objects()[1].id;
    EXPECT_EQ(role_of(document, plain), kPlain);
    EXPECT_EQ(role_of(document, shank), kRoseGold);

    ASSERT_TRUE(document.undo());
    EXPECT_FALSE(document.model().object(shank).has_value());
    ASSERT_EQ(document.redo(), true);
    EXPECT_EQ(role_of(document, shank), kRoseGold);
}

// A role is not geometry: setting it leaves the revision alone, so a view
// keeps the mesh it holds.
TEST(DocumentRole, SetMetalUndoesAndKeepsTheRevision) {
    Document document;
    ASSERT_TRUE(document.push(add_box("Shank", LayerTable::kDefaultLayer)));
    const ObjectId shank = document.model().objects().front().id;

    ASSERT_TRUE(document.push(Edit::set_metal(shank, core::Alloy::Gold18kRose)));
    EXPECT_EQ(role_of(document, shank), kRoseGold);
    EXPECT_EQ(document.model().objects().front().revision, 0U);
    ASSERT_TRUE(document.push(Edit::set_metal(shank, core::Alloy::Sterling925)));
    EXPECT_EQ(role_of(document, shank),
              core::ObjectRole{core::Metal{.alloy = core::Alloy::Sterling925}});
    ASSERT_TRUE(document.push(Edit::set_metal(shank, std::nullopt)));
    EXPECT_EQ(role_of(document, shank), kPlain);

    ASSERT_TRUE(document.undo());
    EXPECT_EQ(role_of(document, shank),
              core::ObjectRole{core::Metal{.alloy = core::Alloy::Sterling925}});
    ASSERT_TRUE(document.undo());
    EXPECT_EQ(role_of(document, shank), kRoseGold);
    ASSERT_TRUE(document.undo());
    EXPECT_EQ(role_of(document, shank), kPlain);
    ASSERT_EQ(document.redo(), true);
    EXPECT_EQ(role_of(document, shank), kRoseGold);
    EXPECT_EQ(document.model().objects().front().revision, 0U);
}

TEST(DocumentRole, SetMetalIsRejectedOnALockedLayerOrNoObject) {
    Document document;
    ASSERT_TRUE(document.push(add_box("Shank", LayerTable::kDefaultLayer)));
    const ObjectId shank = document.model().objects().front().id;
    ASSERT_TRUE(document.push(Edit::set_layer_locked(LayerTable::kDefaultLayer, true)));
    const Snapshot locked = snapshot(document);
    EXPECT_EQ(document.push(Edit::set_metal(shank, core::Alloy::Gold18kRose)),
              std::unexpected(EditError{ModelError::LayerLocked}));
    EXPECT_EQ(snapshot(document), locked);
    EXPECT_EQ(document.push(Edit::set_metal(ObjectId{99}, core::Alloy::Gold18kRose)),
              std::unexpected(EditError{ModelError::NoSuchObject}));
}

// A new shape is the same object made again: it keeps what it is made of,
// through undo and redo.
TEST(DocumentRole, ReplaceShapeKeepsTheRole) {
    Document document;
    ASSERT_TRUE(document.push(add_box("Shank", LayerTable::kDefaultLayer)));
    const ObjectId shank = document.model().objects().front().id;
    ASSERT_TRUE(document.push(Edit::set_metal(shank, core::Alloy::Gold18kRose)));
    ASSERT_TRUE(document.push(replace_with_cylinder(shank)));
    EXPECT_EQ(role_of(document, shank), kRoseGold);
    ASSERT_TRUE(document.undo());
    EXPECT_EQ(role_of(document, shank), kRoseGold);
    ASSERT_EQ(document.redo(), true);
    EXPECT_EQ(role_of(document, shank), kRoseGold);
}

// The shape moves and the role comes with it; undo puts the shape back.
TEST(DocumentRole, TransformObjectPlacesTheShapeAndKeepsTheRole) {
    Document document;
    ASSERT_TRUE(document.push(add_box("Shank", LayerTable::kDefaultLayer)));
    const ObjectId shank = document.model().objects().front().id;
    ASSERT_TRUE(document.push(Edit::set_metal(shank, core::Alloy::Gold18kRose)));
    const auto placement = core::Transform::scale(core::Point3{0.0, 0.0, 0.0}, 2.0);
    ASSERT_TRUE(placement.has_value());

    auto edit = Edit::transform_object(document.model().objects().front(), *placement, kDeflection);
    ASSERT_TRUE(edit.has_value()) << edit.error().message.text();
    ASSERT_TRUE(document.push(*std::move(edit)));
    EXPECT_NEAR(volume_of(document, shank), 24.0 * 8.0, 1e-6);
    EXPECT_EQ(role_of(document, shank), kRoseGold);
    EXPECT_NE(document.model().objects().front().revision, 0U);
    ASSERT_TRUE(document.undo());
    EXPECT_NEAR(volume_of(document, shank), 24.0, 1e-9);
    EXPECT_EQ(role_of(document, shank), kRoseGold);
}

// Rejected as `replace_shape` is, before the shape changes.
TEST(DocumentRole, TransformObjectIsRejectedOnALockedLayer) {
    Document document;
    ASSERT_TRUE(document.push(add_box("Shank", LayerTable::kDefaultLayer)));
    ASSERT_TRUE(document.push(Edit::set_layer_locked(LayerTable::kDefaultLayer, true)));
    const auto placement = core::Transform::translation(core::Vector3{1.0, 0.0, 0.0});
    ASSERT_TRUE(placement.has_value());
    auto edit = Edit::transform_object(document.model().objects().front(), *placement, kDeflection);
    ASSERT_TRUE(edit.has_value()) << edit.error().message.text();
    const Snapshot locked = snapshot(document);
    EXPECT_EQ(document.push(*std::move(edit)), std::unexpected(EditError{ModelError::LayerLocked}));
    EXPECT_EQ(snapshot(document), locked);
}

// Every kind of edit, then undo to the start and redo to the end: each state
// on the way back matches the one on the way forward, ids included.
TEST(Document, EveryEditRoundTrips) {
    Document document;
    std::vector<Snapshot> states{snapshot(document)};
    const auto push = [&](Edit edit) {
        ASSERT_TRUE(document.push(std::move(edit)));
        states.push_back(snapshot(document));
    };

    push(Edit::add_layer("Stones", kRed));
    const LayerId stones = document.layers().layers().back().id;
    push(Edit::add_layer("Spare", kBlue));
    const LayerId spare = document.layers().layers().back().id;
    push(add_box("Ruby", stones));
    const ObjectId ruby = document.model().objects().back().id;
    push(add_box("Gold", LayerTable::kDefaultLayer));
    push(replace_with_cylinder(ruby));
    push(Edit::rename_layer(stones, "Gems"));
    push(Edit::set_layer_colour(stones, kBlue));
    push(Edit::set_layer_visible(stones, false));
    push(Edit::set_layer_locked(LayerTable::kDefaultLayer, true));
    push(Edit::set_current_layer(stones));
    push(Edit::set_metal(ruby, core::Alloy::Gold18kWhite));
    push(Edit::move_to_layer(ruby, spare));
    push(Edit::set_metal(ruby, std::nullopt));
    push(Edit::remove_object(ruby));
    push(Edit::set_layer_locked(LayerTable::kDefaultLayer, false));
    push(Edit::remove_layer(spare));

    for (auto state = states.rbegin() + 1; state != states.rend(); ++state) {
        ASSERT_TRUE(document.undo());
        ASSERT_EQ(snapshot(document), *state);
    }
    EXPECT_FALSE(document.undo());
    for (auto state = states.begin() + 1; state != states.end(); ++state) {
        ASSERT_EQ(document.redo(), true);
        ASSERT_EQ(snapshot(document), *state);
    }
    EXPECT_EQ(document.redo(), false);
}

std::vector<Edit> edits_of(Edit first, Edit second, Edit third) {
    std::vector<Edit> edits;
    edits.push_back(std::move(first));
    edits.push_back(std::move(second));
    edits.push_back(std::move(third));
    return edits;
}

// A group applies its edits in order, as one step of the history.
TEST(DocumentGroup, AppliesEveryEditAsOneStep) {
    Document document;
    ASSERT_TRUE(document.push(Edit::group(edits_of(Edit::add_layer("Stones", kRed),
                                                   add_box("Gold", LayerTable::kDefaultLayer),
                                                   add_box("Silver", LayerTable::kDefaultLayer)))));
    EXPECT_EQ(document.layers().layers().size(), 2U);
    ASSERT_EQ(document.model().objects().size(), 2U);
    EXPECT_EQ(document.model().objects()[0].name, "Gold");
    EXPECT_EQ(document.model().objects()[1].name, "Silver");

    ASSERT_TRUE(document.undo());
    EXPECT_FALSE(document.can_undo());
}

// A group whose third edit is rejected takes back the two before it: the
// document is as it was, the history too, and the error is the third's.
TEST(DocumentGroup, RejectionLeavesTheStateAsItWas) {
    Document document;
    ASSERT_TRUE(document.push(add_box("Gold", LayerTable::kDefaultLayer)));
    const Snapshot before = snapshot(document);

    EXPECT_EQ(document.push(Edit::group(edits_of(Edit::add_layer("Stones", kRed),
                                                 add_box("Silver", LayerTable::kDefaultLayer),
                                                 Edit::remove_object(ObjectId{99})))),
              std::unexpected(EditError{ModelError::NoSuchObject}));
    EXPECT_EQ(snapshot(document), before);
    ASSERT_TRUE(document.undo());
    EXPECT_TRUE(document.model().objects().empty());
    EXPECT_FALSE(document.can_undo());
}

// Undo reverts a whole group, and redo applies it again under the same ids.
TEST(DocumentGroup, UndoAndRedoTheWholeGroup) {
    Document document;
    const Snapshot empty = snapshot(document);
    ASSERT_TRUE(document.push(Edit::group(
        edits_of(Edit::add_layer("Stones", kRed), add_box("Gold", LayerTable::kDefaultLayer),
                 Edit::set_layer_colour(LayerTable::kDefaultLayer, kBlue)))));
    const Snapshot done = snapshot(document);

    ASSERT_TRUE(document.undo());
    EXPECT_EQ(snapshot(document), empty);
    ASSERT_EQ(document.redo(), true);
    EXPECT_EQ(snapshot(document), done);
}

// Removing several objects as one group, in any order, and undoing it puts
// every object back where it was.
TEST(DocumentGroup, UndoOfRemovalsRestoresTheOrder) {
    Document document;
    for (const char* name : {"A", "B", "C"}) {
        ASSERT_TRUE(document.push(add_box(name, LayerTable::kDefaultLayer)));
    }
    const Snapshot all = snapshot(document);
    const ObjectId a = document.model().objects()[0].id;
    const ObjectId c = document.model().objects()[2].id;
    std::vector<Edit> removals;
    removals.push_back(Edit::remove_object(c));
    removals.push_back(Edit::remove_object(a));
    ASSERT_TRUE(document.push(Edit::group(std::move(removals))));
    ASSERT_EQ(document.model().objects().size(), 1U);
    EXPECT_EQ(document.model().objects()[0].name, "B");

    ASSERT_TRUE(document.undo());
    EXPECT_EQ(snapshot(document), all);
}

// A removal of an object on a locked layer rejects the whole group: the
// other object stays too.
TEST(DocumentGroup, LockedObjectRejectsTheWholeRemoval) {
    Document document;
    const LayerId stones = add_layer(document, "Stones", kRed);
    ASSERT_TRUE(document.push(add_box("Gold", LayerTable::kDefaultLayer)));
    ASSERT_TRUE(document.push(add_box("Ruby", stones)));
    ASSERT_TRUE(document.push(Edit::set_layer_locked(stones, true)));
    const Snapshot before = snapshot(document);
    std::vector<Edit> removals;
    removals.push_back(Edit::remove_object(document.model().objects()[0].id));
    removals.push_back(Edit::remove_object(document.model().objects()[1].id));

    EXPECT_EQ(document.push(Edit::group(std::move(removals))),
              std::unexpected(EditError{ModelError::LayerLocked}));
    EXPECT_EQ(snapshot(document), before);
}

// Groups nest: an inner group is one edit of the outer, applied, rejected
// and reverted whole.
TEST(DocumentGroup, GroupsNest) {
    Document document;
    const Snapshot empty = snapshot(document);
    std::vector<Edit> inner;
    inner.push_back(add_box("Gold", LayerTable::kDefaultLayer));
    inner.push_back(Edit::add_layer("Stones", kRed));
    ASSERT_TRUE(document.push(
        Edit::group(edits_of(Edit::group(std::move(inner)),
                             add_box("Silver", LayerTable::kDefaultLayer), Edit::group({})))));
    EXPECT_EQ(document.model().objects().size(), 2U);
    EXPECT_EQ(document.layers().layers().size(), 2U);
    const Snapshot done = snapshot(document);

    ASSERT_TRUE(document.undo());
    EXPECT_EQ(snapshot(document), empty);
    ASSERT_EQ(document.redo(), true);
    EXPECT_EQ(snapshot(document), done);

    // A rejection after a nested group takes the nested group back too.
    std::vector<Edit> nested;
    nested.push_back(add_box("Copper", LayerTable::kDefaultLayer));
    EXPECT_EQ(document.push(Edit::group(edits_of(Edit::group(std::move(nested)),
                                                 Edit::add_layer("Metals", kBlue),
                                                 Edit::remove_object(ObjectId{99})))),
              std::unexpected(EditError{ModelError::NoSuchObject}));
    EXPECT_EQ(snapshot(document), done);
}

// An empty group is a valid edit that changes nothing.
TEST(DocumentGroup, EmptyGroupDoesNothing) {
    Document document;
    const Snapshot empty = snapshot(document);
    ASSERT_TRUE(document.push(Edit::group({})));
    EXPECT_EQ(snapshot(document), empty);
    ASSERT_TRUE(document.undo());
    EXPECT_EQ(snapshot(document), empty);
}

TEST(DocumentHistory, CleanFollowsTheHistory) {
    Document document;
    EXPECT_FALSE(document.is_clean());
    ASSERT_TRUE(document.push(add_box("Shank", LayerTable::kDefaultLayer)));
    document.mark_clean();
    EXPECT_TRUE(document.is_clean());
    ASSERT_TRUE(document.undo());
    EXPECT_FALSE(document.is_clean());
    ASSERT_EQ(document.redo(), true);
    EXPECT_TRUE(document.is_clean());
}

// What a document read from a file needs: the design stays, with nothing to
// undo or redo and no saved mark until one is set.
TEST(DocumentHistory, ClearHistoryKeepsTheDesign) {
    Document document;
    ASSERT_TRUE(document.push(add_box("Shank", LayerTable::kDefaultLayer)));
    ASSERT_TRUE(document.push(add_box("Head", LayerTable::kDefaultLayer)));
    ASSERT_TRUE(document.undo());
    document.mark_clean();
    const Snapshot before = snapshot(document);

    document.clear_history();
    EXPECT_FALSE(document.can_undo());
    EXPECT_FALSE(document.can_redo());
    EXPECT_FALSE(document.is_clean());
    EXPECT_EQ(snapshot(document), before);
    document.mark_clean();
    EXPECT_TRUE(document.is_clean());
}

}  // namespace
}  // namespace lilivy::geometry
