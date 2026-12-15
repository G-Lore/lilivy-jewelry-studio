// SPDX-License-Identifier: GPL-3.0-or-later
// `make_head`, apart from the parts it fuses (setting.cpp): called within
// one file, the static analyzer follows each part's kernel builders from
// here and misreads their reference counts (a false
// clang-analyzer-cplusplus.NewDelete report), which it does not from the
// parts' own entry points.
#include <expected>
#include <format>
#include <utility>
#include <vector>

#include "errors.hpp"
#include "guarded.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/setting.hpp"
#include "lilivy/geometry/boolean.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/setting.hpp"
#include "lilivy/geometry/shape.hpp"

namespace lilivy::geometry {

namespace {

std::expected<void, GeometryError> cancelled_if(const Interrupt& interrupt) {
    if (interrupt.stopped()) {
        return detail::fail(GeometryErrorKind::Cancelled, "the head was cancelled");
    }
    return {};
}

}  // namespace

std::expected<Shape, GeometryError> make_head(const core::Gem& gem, const core::ProngSpec& spec,
                                              const core::GalleryValues& gallery,
                                              const Interrupt& interrupt) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        if (!core::check_gallery(spec, gallery)) {
            return detail::fail(
                GeometryErrorKind::InvalidArgument,
                std::format("a gallery {} mm below the girdle of {} mm wire does not fit prongs "
                            "{} mm of wire reaching {} mm below it",
                            gallery.height.value(), gallery.wire.value(),
                            spec.values().wire.value(), spec.values().sink.value()));
        }
        const std::vector<core::ProngPlacement> placements = core::prong_placements(gem, spec);
        std::vector<Shape> parts;
        parts.reserve(placements.size() + 1);
        for (const core::ProngPlacement& placement : placements) {
            if (auto going = cancelled_if(interrupt); !going) {
                return std::unexpected{std::move(going).error()};
            }
            auto prong = make_prong(placement, spec.values().wire, spec.values().tip);
            if (!prong) {
                return std::unexpected{std::move(prong).error()};
            }
            parts.push_back(*std::move(prong));
        }
        if (auto going = cancelled_if(interrupt); !going) {
            return std::unexpected{std::move(going).error()};
        }
        const core::Frame& frame = gem.frame();
        const double below = (gem.girdle_thickness().value() / 2.0) + gallery.height.value();
        const auto lowered =
            core::Frame::make(frame.place({.x = 0.0, .y = 0.0, .z = -below}), frame.z(), frame.x());
        if (!lowered) {
            return detail::fail(GeometryErrorKind::InvalidArgument,
                                "the gallery's plane is not one a rail can lie in");
        }
        auto rail = make_rail(core::gallery_outline(gem, spec), *lowered, gallery.wire);
        if (!rail) {
            return std::unexpected{std::move(rail).error()};
        }
        parts.push_back(*std::move(rail));
        return boolean_union(parts, interrupt);
    });
}

}  // namespace lilivy::geometry
