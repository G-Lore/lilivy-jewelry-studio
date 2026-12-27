// SPDX-License-Identifier: GPL-3.0-or-later
#include "import_check.hpp"

#include <BRepBndLib.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <Bnd_Box.hxx>
#include <TopoDS_Shape.hxx>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

#include "lilivy/core/message.hpp"
#include "lilivy/geometry/interchange.hpp"

namespace lilivy::geometry::detail {

std::optional<core::Message> import_refusal(const TopoDS_Shape& shape) {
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
