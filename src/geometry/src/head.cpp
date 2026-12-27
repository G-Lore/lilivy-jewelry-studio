// SPDX-License-Identifier: GPL-3.0-or-later
// `make_head` and `make_halo_frame`, apart from the parts they fuse
// (setting.cpp): called within one file, the static analyzer follows each
// part's kernel builders from here and misreads their reference counts (a
// false clang-analyzer-cplusplus.NewDelete report), which it does not from
// the parts' own entry points.
#include <expected>
#include <utility>
#include <vector>

#include "errors.hpp"
#include "guarded.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/core/setting.hpp"
#include "lilivy/geometry/boolean.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/setting.hpp"
#include "lilivy/geometry/shape.hpp"

namespace lilivy::geometry {

namespace {

std::expected<void, GeometryError> cancelled_if(const Interrupt& interrupt, core::TextFor<0> what) {
    if (interrupt.stopped()) {
        return detail::fail(GeometryErrorKind::Cancelled,
                            core::marked("Message", "%1 was cancelled"), what);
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
                core::marked("Message",
                             "a gallery %1 mm below the girdle of %2 mm wire does not fit prongs "
                             "%3 mm of wire reaching %4 mm below it"),
                gallery.height.value(), gallery.wire.value(), spec.values().wire.value(),
                spec.values().sink.value());
        }
        const std::vector<core::ProngPlacement> placements = core::prong_placements(gem, spec);
        std::vector<Shape> parts;
        parts.reserve(placements.size() + 1);
        for (const core::ProngPlacement& placement : placements) {
            if (auto going = cancelled_if(interrupt, core::phrase("Message", "the head")); !going) {
                return std::unexpected{std::move(going).error()};
            }
            auto prong = make_prong(placement, spec.values().wire, spec.values().tip);
            if (!prong) {
                return std::unexpected{std::move(prong).error()};
            }
            parts.push_back(*std::move(prong));
        }
        if (auto going = cancelled_if(interrupt, core::phrase("Message", "the head")); !going) {
            return std::unexpected{std::move(going).error()};
        }
        const core::Frame& frame = gem.frame();
        const double below = (gem.girdle_thickness().value() / 2.0) + gallery.height.value();
        const auto lowered =
            core::Frame::make(frame.place({.x = 0.0, .y = 0.0, .z = -below}), frame.z(), frame.x());
        if (!lowered) {
            return detail::fail(
                GeometryErrorKind::InvalidArgument,
                core::marked("Message", "the gallery's plane is not one a rail can lie in"));
        }
        auto rail = make_rail(core::gallery_outline(gem, spec), *lowered, gallery.wire);
        if (!rail) {
            return std::unexpected{std::move(rail).error()};
        }
        parts.push_back(*std::move(rail));
        return boolean_union(parts, interrupt);
    });
}

std::expected<Shape, GeometryError> make_halo_frame(const core::Gem& centre,
                                                    const core::HaloSpec& halo,
                                                    const core::ProngSpec& prongs,
                                                    const Interrupt& interrupt) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        const auto layout = core::halo_stations(centre, halo, prongs);
        if (!layout && layout.error() == core::SettingError::GapTooWide) {
            return detail::fail(
                GeometryErrorKind::InvalidArgument,
                core::marked("Message",
                             "stones %1 mm across come further apart than prongs of %2 mm wire "
                             "can hold"),
                halo.values().stone.value(), prongs.values().wire.value());
        }
        if (!layout) {
            return detail::fail(GeometryErrorKind::InvalidArgument,
                                core::marked("Message", "a halo's place is not finite"));
        }
        if (layout->stones.empty()) {
            return detail::fail(
                GeometryErrorKind::InvalidArgument,
                core::marked("Message", "no ring of 3 stones %1 mm across fits about the centre"),
                halo.values().stone.value());
        }
        std::vector<Shape> parts;
        parts.reserve(layout->prongs.size() + 1);
        for (const core::ProngPlacement& placement : layout->prongs) {
            if (auto going = cancelled_if(interrupt, core::phrase("Message", "the halo frame"));
                !going) {
                return std::unexpected{std::move(going).error()};
            }
            auto prong = make_prong(placement, prongs.values().wire, prongs.values().tip);
            if (!prong) {
                return std::unexpected{std::move(prong).error()};
            }
            parts.push_back(*std::move(prong));
        }
        if (auto going = cancelled_if(interrupt, core::phrase("Message", "the halo frame"));
            !going) {
            return std::unexpected{std::move(going).error()};
        }
        auto rail = make_rail(layout->rail, layout->rail_frame, layout->rail_wire);
        if (!rail) {
            return std::unexpected{std::move(rail).error()};
        }
        parts.push_back(*std::move(rail));
        return boolean_union(parts, interrupt);
    });
}

}  // namespace lilivy::geometry
