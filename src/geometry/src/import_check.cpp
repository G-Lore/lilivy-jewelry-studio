// SPDX-License-Identifier: GPL-3.0-or-later
#include "import_check.hpp"

#include <BRepBndLib.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <Bnd_Box.hxx>
#include <TopoDS_Iterator.hxx>
#include <TopoDS_Shape.hxx>
#include <TopoDS_TShape.hxx>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <unordered_map>
#include <vector>

#include "expansion.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/geometry/interchange.hpp"

namespace lilivy::geometry::detail {

namespace {

/// How deep a shape may nest: a vertex of a solid in a compound is the
/// eighth level down.
constexpr std::size_t kShapeNestingCap = 64;

/// `shape` and all it is made of, each once, as `expansion_of` takes them.
Parts parts_of(const TopoDS_Shape& shape) {
    Parts parts(1);
    std::unordered_map<const TopoDS_TShape*, std::size_t> known{{shape.TShape().get(), 0}};
    std::vector<TopoDS_Shape> met{shape};
    for (std::size_t at = 0; at < met.size(); ++at) {
        const TopoDS_Shape whole = met[at];
        for (TopoDS_Iterator each{whole, false, false}; each.More(); each.Next()) {
            const auto [found, added] = known.try_emplace(each.Value().TShape().get(), met.size());
            if (added) {
                met.push_back(each.Value());
                parts.emplace_back();
            }
            parts[at].push_back(found->second);
        }
    }
    return parts;
}

}  // namespace

ExpansionBudget::ExpansionBudget(std::uintmax_t bytes) noexcept : left_{std::max(bytes, kFloor)} {}

bool ExpansionBudget::take(const TopoDS_Shape& shape) {
    const auto whole = expansion_of(parts_of(shape), left_ + 1);
    if (!whole || whole->depth > kShapeNestingCap || whole->leaves > left_) {
        return false;
    }
    left_ -= whole->leaves;
    return true;
}

std::optional<core::Message> import_refusal(const TopoDS_Shape& shape) {
    ExpansionBudget budget{0};
    return import_refusal(shape, budget);
}

std::optional<core::Message> import_refusal(const TopoDS_Shape& shape, ExpansionBudget& budget) {
    if (!budget.take(shape)) {
        return core::phrase("Message", "is made of too many parts within parts");
    }
    if (!BRepCheck_Analyzer{shape}.IsValid()) {
        return core::phrase("Message", "is not a valid shape");
    }
    Bnd_Box box;
    BRepBndLib::Add(shape, box);
    if (box.IsVoid()) {
        return std::nullopt;
    }
    double x_min = 0.0;
    double y_min = 0.0;
    double z_min = 0.0;
    double x_max = 0.0;
    double y_max = 0.0;
    double z_max = 0.0;
    box.Get(x_min, y_min, z_min, x_max, y_max, z_max);
    // Each bound on its own, so that a NaN, which every comparison fails,
    // is refused rather than lost in a maximum.
    const auto within = [](double bound) {
        return std::isfinite(bound) && std::abs(bound) <= kImportReach.value();
    };
    if (!std::ranges::all_of(std::array{x_min, y_min, z_min, x_max, y_max, z_max}, within)) {
        return core::Message{core::marked("Message", "reaches further than %1 mm from 0"),
                             kImportReach.value()};
    }
    return std::nullopt;
}

}  // namespace lilivy::geometry::detail
