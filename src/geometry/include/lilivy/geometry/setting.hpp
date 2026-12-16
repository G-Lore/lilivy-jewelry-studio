// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <expected>

#include "lilivy/core/facets.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/setting.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/shape.hpp"

namespace lilivy::geometry {

// The solids of a setting (ADR025): plain solids made from a gem's numbers
// when a command runs, with no link back to the gem (ADR013). Where their
// parts go is core's (`core/setting.hpp`); these make them.

/// One prong of `wire` diameter along `placement`'s axis, from its foot to
/// its tip: an upright cylinder ending flat at the tip, or, for a round
/// tip, ending in a half ball whose top is the tip. Made as one solid of
/// revolution, so that no ball is fused onto a cylinder of its own radius.
/// `InvalidArgument` for a point that is not finite or is beyond
/// `kModelingExtent`, an axis or a wire with no length, or a prong whose
/// tip is not a wire's radius above its foot.
[[nodiscard]] std::expected<Shape, GeometryError> make_prong(const core::ProngPlacement& placement,
                                                             core::Millimetres wire,
                                                             core::ProngTip tip) noexcept;

/// A pavé bead of `diameter` at `point` on a surface whose outward normal
/// there is `normal`: a ball centred on the point, sunk into the surface
/// by half, its poles 45° off the normal (in general position to the
/// surface, which the kernel's union needs). United with the metal, its
/// upper half stands above the surface between the stones it holds.
/// `InvalidArgument` for a point that is not finite or is beyond
/// `kModelingExtent`, a normal with no length, or a diameter whose radius
/// is not a length (`kModelingTolerance` to `kModelingExtent`).
[[nodiscard]] std::expected<Shape, GeometryError> make_bead(const core::Point3& point,
                                                            const core::Vector3& normal,
                                                            core::Millimetres diameter) noexcept;

/// A rail of `wire` diameter round `outline`, a closed outline in the
/// plane of `frame`'s x and y and placed by it: a tube about a smooth
/// closed curve (a periodic B-spline) through points spaced evenly along
/// the outline: 24, or twice as many each time until no point of the
/// outline is further than half the wire's radius from them, or
/// else the outline's own points. An
/// outline whose points are all one distance from its centre, within
/// 0.5 %, is a round stone's: its rail is a torus, of that mean distance.
/// `InvalidArgument` for fewer than 3 points or a wire with no length; a
/// `KernelFailure` if the kernel cannot make it or finds it invalid (a
/// tube wider than a bend of its curve).
[[nodiscard]] std::expected<Shape, GeometryError> make_rail(const core::Outline& outline,
                                                            const core::Frame& frame,
                                                            core::Millimetres wire) noexcept;

/// The prong head of `gem` made to `spec`: its prongs (`prong_placements`,
/// `make_prong`) and a gallery rail (`gallery_outline`, `make_rail`)
/// `gallery.height` below the girdle's bottom, fused into one solid (the
/// union of `boolean.hpp`). Plain: no role and no link to the gem.
/// `InvalidArgument` if `gallery` does not fit `spec`
/// (`core::check_gallery`); `Cancelled` once `interrupt` stops, between
/// parts or inside the union; else as the parts and the union fail. It
/// sets no stage of `interrupt`: the union, nearly all of its time,
/// reports into whatever stage the caller set, so that a job of several
/// heads gives each its own.
[[nodiscard]] std::expected<Shape, GeometryError> make_head(const core::Gem& gem,
                                                            const core::ProngSpec& spec,
                                                            const core::GalleryValues& gallery,
                                                            const Interrupt& interrupt) noexcept;

/// The frame of a halo about `centre`: its shared prongs and the rail
/// below the halo stones through them (`core::halo_stations`: `make_prong`
/// with `prongs`' wire and tip, `make_rail`), fused into one solid (the
/// union of `boolean.hpp`). The halo stones themselves are not part of it.
/// Plain: no role and no link to a gem. `InvalidArgument` if no ring of 3
/// stones fits, if neighbours come further apart than a prong spans
/// (`core::SettingError::GapTooWide`), or if a place is not finite; `Cancelled` once `interrupt`
/// stops, between parts or inside the union; else as the parts and the
/// union fail. As `make_head`, it sets no stage of `interrupt`.
[[nodiscard]] std::expected<Shape, GeometryError> make_halo_frame(
    const core::Gem& centre, const core::HaloSpec& halo, const core::ProngSpec& prongs,
    const Interrupt& interrupt) noexcept;

}  // namespace lilivy::geometry
