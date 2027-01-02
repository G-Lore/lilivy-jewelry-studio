// SPDX-License-Identifier: GPL-3.0-or-later
#include "surface_folds.hpp"

#include <GeomAbs_Shape.hxx>
#include <GeomAdaptor_Surface.hxx>
#include <Geom_Surface.hxx>
#include <NCollection_Array1.hxx>
#include <Standard_Handle.hxx>
#include <gp.hxx>
#include <gp_Pnt.hxx>
#include <gp_Vec.hxx>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

namespace lilivy::geometry::detail {

namespace {

/// Whether the normal of `surface` turns by more than a degree at once as
/// `across` passes `at`, somewhere along the line there over `patch`.
bool folds(const Geom_Surface& surface, const Patch& patch, Across across, double at) {
    constexpr double kDegree = std::numbers::pi / 180.0;
    constexpr int kPlaces = 12;
    constexpr double kMiddle = 0.5;
    const bool along_u = across == Across::U;
    const double step = kBeside * (along_u ? patch.u_last - patch.u_first  //
                                           : patch.v_last - patch.v_first);
    const double from = along_u ? patch.v_first : patch.u_first;
    const double width = (along_u ? patch.v_last : patch.u_last) - from;
    const auto normal = [&](double beside, double place) {
        gp_Pnt point;
        gp_Vec first;
        gp_Vec second;
        surface.D1(along_u ? beside : place, along_u ? place : beside, point, first, second);
        return first.Crossed(second);
    };
    for (int index = 0; index < kPlaces; ++index) {
        const double place = from + ((index + kMiddle) * width / kPlaces);
        const gp_Vec before = normal(at - step, place);
        const gp_Vec after = normal(at + step, place);
        if (before.Magnitude() > gp::Resolution() && after.Magnitude() > gp::Resolution() &&
            before.Angle(after) > kDegree) {
            return true;
        }
    }
    return false;
}

/// The values of a parameter of `whole`, a surface, at which a derivative
/// may jump, its first and last included.
std::vector<double> joins_of(const GeomAdaptor_Surface& whole, Across across) {
    const bool along_u = across == Across::U;
    const int parts = along_u ? whole.NbUIntervals(GeomAbs_C1) : whole.NbVIntervals(GeomAbs_C1);
    NCollection_Array1<double> ends(1, parts + 1);
    if (along_u) {
        whole.UIntervals(ends, GeomAbs_C1);
    } else {
        whole.VIntervals(ends, GeomAbs_C1);
    }
    return {ends.begin(), ends.end()};
}

}  // namespace

std::vector<double> folds_of(const opencascade::handle<Geom_Surface>& surface, const Patch& patch,
                             Across across) {
    const bool along_u = across == Across::U;
    const double first = along_u ? patch.u_first : patch.v_first;
    const double last = along_u ? patch.u_last : patch.v_last;
    const double margin = 2.0 * kBeside * (last - first);
    const bool periodic = along_u ? surface->IsUPeriodic() : surface->IsVPeriodic();
    std::vector<double> found;
    const auto look_at = [&](double at) {
        if (at > first + margin && at < last - margin && folds(*surface, patch, across, at)) {
            found.push_back(at);
        }
    };
    const GeomAdaptor_Surface whole{surface};
    for (const double join : joins_of(whole, across)) {
        if (!periodic) {
            look_at(join);
            continue;
        }
        // A face may lie in any period, and across the end of one.
        const double period = along_u ? surface->UPeriod() : surface->VPeriod();
        const auto turns = static_cast<int>(std::ceil((last - first) / period));
        const double from = join + (std::ceil((first - join) / period) * period);
        for (int turn = 0; turn <= turns; ++turn) {
            look_at(from + (turn * period));
        }
    }
    // The two ends of a period are one place.
    std::ranges::sort(found);
    const auto same = std::ranges::unique(
        found, [margin](double one, double other) { return other - one <= margin; });
    found.erase(same.begin(), same.end());
    return found;
}

}  // namespace lilivy::geometry::detail
