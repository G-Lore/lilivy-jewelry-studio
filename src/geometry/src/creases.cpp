// SPDX-License-Identifier: GPL-3.0-or-later
#include "creases.hpp"

#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <Geom_Surface.hxx>
#include <NCollection_DataMap.hxx>
#include <Poly_Triangle.hxx>
#include <Poly_Triangulation.hxx>
#include <Standard_Handle.hxx>
#include <TopAbs_Orientation.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopTools_ShapeMapHasher.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <gp_Pnt.hxx>
#include <gp_Pnt2d.hxx>
#include <gp_Trsf.hxx>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <numeric>
#include <optional>
#include <set>
#include <tuple>
#include <utility>
#include <vector>

#include "lilivy/geometry/interrupt.hpp"
#include "make_handle.hpp"
#include "surface_folds.hpp"

namespace lilivy::geometry::detail {

namespace {

/// A corner of a triangle.
struct Corner {
    std::size_t place = 0;  ///< Its point, which the triangles beside it share.
    gp_Pnt2d at;            ///< Its parameters, by which it is on a fold or not.
    gp_Pnt2d lit;           ///< Where its normal is asked for: `at`, or a hair beside it.
};

using Triangle = std::array<Corner, 3>;

/// A face's triangulation, taken apart.
struct Parts {
    std::vector<gp_Pnt> places;
    std::vector<Triangle> triangles;
};

/// A side of a triangle, by its two places, the lower one first: the same for
/// the triangle across it.
using Side = std::array<std::size_t, 2>;

Side side_of(const Corner& one, const Corner& other) {
    return {std::min(one.place, other.place), std::max(one.place, other.place)};
}

/// A fold: the value of one parameter of the surface along it, and the
/// range of that parameter over the face.
struct Fold {
    Across across;
    double at;
    double width;
};

/// The corner after `corner`, round a triangle.
constexpr std::size_t next(std::size_t corner) { return (corner + 1) % 3; }

/// Parts a triangulation along one fold.
class Parting {
public:
    /// `place` gives the point of the surface at a pair of parameters, in the
    /// frame of the nodes.
    Parting(Parts& parts, const Fold& fold, const std::function<gp_Pnt(const gp_Pnt2d&)>& place)
        : parts_{parts}, fold_{fold}, place_{place} {
        std::set<std::size_t> nearly;
        // First the places all but on the fold, which the kernel's numbers
        // leave beside it: parting a side there would leave a sliver.
        for_each_crossing([this, &nearly](const Corner& from, const Corner& to) {
            constexpr double kAllBut = 0.001;
            const double part = past(from) / (past(from) - past(to));
            if (part < kAllBut) {
                nearly.insert(from.place);
            } else if (part > 1.0 - kAllBut) {
                nearly.insert(to.place);
            }
        });
        on_ = std::move(nearly);
        for_each_crossing(
            [this](const Corner& from, const Corner& to) { ++crossed_[side_of(from, to)].uses; });
    }

    void run() {
        std::vector<Triangle> parted;
        parted.reserve(parts_.get().triangles.size());
        for (const Triangle& triangle : parts_.get().triangles) {
            add_parts(triangle, parted);
        }
        parts_.get().triangles = std::move(parted);
    }

    /// Lights every corner on the fold from the side its triangle is on. Once
    /// the last fold is parted: a fold that crosses this one puts corners on
    /// it too.
    void light() const {
        for (Triangle& triangle : parts_.get().triangles) {
            light(triangle);
        }
    }

private:
    /// A side that crosses the fold: how many triangles have it, and the
    /// corner put where it crosses.
    struct Crossed {
        int uses = 0;
        std::optional<Corner> by;
    };

    /// Calls `found` with the ends of each side that crosses the fold, once
    /// for every triangle that has it.
    void for_each_crossing(const std::function<void(const Corner&, const Corner&)>& found) const {
        for (const Triangle& triangle : parts_.get().triangles) {
            for (std::size_t corner = 0; corner < triangle.size(); ++corner) {
                const Corner& from = triangle.at(corner);
                const Corner& to = triangle.at(next(corner));
                if (past(from) * past(to) < 0.0) {
                    found(from, to);
                }
            }
        }
    }

    /// How far `corner` is past the fold; 0 on it.
    [[nodiscard]] double past(const Corner& corner) const {
        constexpr double kOn = 1e-7;
        if (on_.contains(corner.place)) {
            return 0.0;
        }
        const double away = (fold_.across == Across::U ? corner.at.X() : corner.at.Y()) - fold_.at;
        return std::abs(away) <= kOn * fold_.width ? 0.0 : away;
    }

    /// Adds to `parted` what the fold makes of `triangle`: three triangles
    /// where two of its sides are parted, two where one is, or itself.
    void add_parts(const Triangle& triangle, std::vector<Triangle>& parted) {
        std::array<std::optional<Corner>, 3> cuts;
        for (std::size_t corner = 0; corner < triangle.size(); ++corner) {
            cuts.at(corner) = crossing(triangle.at(corner), triangle.at(next(corner)));
        }
        for (std::size_t corner = 0; corner < triangle.size(); ++corner) {
            const std::size_t after = next(corner);
            const std::size_t last = next(after);
            // The corner between two parted sides is alone on its side.
            const std::optional<Corner>& before = cuts.at(last);
            const std::optional<Corner>& behind = cuts.at(corner);
            if (before.has_value() && behind.has_value()) {
                parted.push_back({triangle.at(corner), *behind, *before});
                parted.push_back({*behind, triangle.at(after), triangle.at(last)});
                parted.push_back({*behind, triangle.at(last), *before});
                return;
            }
        }
        for (std::size_t corner = 0; corner < triangle.size(); ++corner) {
            const std::size_t after = next(corner);
            const std::size_t last = next(after);
            if (const std::optional<Corner>& cut = cuts.at(corner); cut.has_value()) {
                parted.push_back({triangle.at(corner), *cut, triangle.at(last)});
                parted.push_back({*cut, triangle.at(after), triangle.at(last)});
                return;
            }
        }
        parted.push_back(triangle);
    }

    /// Where the side from `from` to `to` crosses the fold, the same corner
    /// for the triangle across; none where it does not cross. None either for
    /// a side that one triangle has: it is on the face's border, where the
    /// next face has its two ends and nothing between them.
    std::optional<Corner> crossing(const Corner& from, const Corner& to) {
        const auto found = crossed_.find(side_of(from, to));
        if (found == crossed_.end() || found->second.uses < 2) {
            return std::nullopt;
        }
        std::optional<Corner>& by = found->second.by;
        if (!by.has_value()) {
            const double part = past(from) / (past(from) - past(to));
            gp_Pnt2d at{from.at.XY() + ((to.at.XY() - from.at.XY()) * part)};
            // On the fold, and not nearly so.
            (fold_.across == Across::U) ? at.SetX(fold_.at) : at.SetY(fold_.at);
            by = Corner{.place = parts_.get().places.size(), .at = at, .lit = at};
            parts_.get().places.push_back(place_(at));
        }
        return by;
    }

    /// Lights the corners of `triangle` that are on the fold from the side
    /// the triangle is on.
    void light(Triangle& triangle) const {
        const double side = std::accumulate(
            triangle.begin(), triangle.end(), 0.0,
            [this](double sum, const Corner& corner) { return sum + past(corner); });
        if (side == 0.0) {
            return;
        }
        const double to = fold_.at + std::copysign(kBeside * fold_.width, side);
        for (Corner& corner : triangle) {
            if (past(corner) == 0.0) {
                (fold_.across == Across::U) ? corner.lit.SetX(to) : corner.lit.SetY(to);
            }
        }
    }

    std::reference_wrapper<Parts> parts_;
    Fold fold_;
    std::function<gp_Pnt(const gp_Pnt2d&)> place_;
    std::set<std::size_t> on_;  ///< The places taken for on the fold.
    std::map<Side, Crossed> crossed_;
};

Parts parts_of(const Poly_Triangulation& triangulation) {
    Parts parts;
    for (int node = 1; node <= triangulation.NbNodes(); ++node) {
        parts.places.push_back(triangulation.Node(node));
    }
    // The kernel numbers nodes from 1.
    const auto corner_of = [&triangulation](int node) {
        const gp_Pnt2d at = triangulation.UVNode(node);
        return Corner{.place = static_cast<std::size_t>(node - 1), .at = at, .lit = at};
    };
    for (int index = 1; index <= triangulation.NbTriangles(); ++index) {
        int a = 0;
        int b = 0;
        int c = 0;
        triangulation.Triangle(index).Get(a, b, c);
        parts.triangles.push_back({corner_of(a), corner_of(b), corner_of(c)});
    }
    return parts;
}

/// Puts `parts` on `face` as its triangulation: a node for each place, and
/// one more for each other way it is lit.
void keep(const Parts& parts, const TopoDS_Face& face) {
    std::vector<std::pair<std::size_t, gp_Pnt2d>> nodes;
    std::map<std::tuple<std::size_t, double, double>, int> numbers;
    std::vector<Poly_Triangle> triangles;
    triangles.reserve(parts.triangles.size());
    for (const Triangle& triangle : parts.triangles) {
        std::array<int, 3> corners{};
        std::ranges::transform(triangle, corners.begin(), [&](const Corner& corner) {
            const auto [found, added] = numbers.try_emplace(
                {corner.place, corner.lit.X(), corner.lit.Y()}, static_cast<int>(nodes.size() + 1));
            if (added) {
                nodes.emplace_back(corner.place, corner.lit);
            }
            return found->second;
        });
        triangles.emplace_back(corners[0], corners[1], corners[2]);
    }
    constexpr bool kWithParameters = true;
    const auto made = make_handle<Poly_Triangulation>(
        static_cast<int>(nodes.size()), static_cast<int>(triangles.size()), kWithParameters);
    int number = 0;
    for (const auto& [place, lit] : nodes) {
        ++number;
        made->SetNode(number, parts.places[place]);
        made->SetUVNode(number, lit);
    }
    number = 0;
    for (const Poly_Triangle& triangle : triangles) {
        made->SetTriangle(++number, triangle);
    }
    const BRep_Builder builder;
    builder.UpdateFace(face, made);
}

/// The part of its surface that the triangles of a face cover.
Patch patch_of(const Parts& parts) {
    constexpr double kFar = std::numeric_limits<double>::infinity();
    Patch patch{.u_first = kFar, .u_last = -kFar, .v_first = kFar, .v_last = -kFar};
    for (const Triangle& triangle : parts.triangles) {
        for (const Corner& corner : triangle) {
            patch.u_first = std::min(patch.u_first, corner.at.X());
            patch.u_last = std::max(patch.u_last, corner.at.X());
            patch.v_first = std::min(patch.v_first, corner.at.Y());
            patch.v_last = std::max(patch.v_last, corner.at.Y());
        }
    }
    return patch;
}

/// Parts the triangulation of `face` along the folds of its surface, unless
/// that would take it past `most` triangles.
void part_face(const TopoDS_Face& face, std::size_t most, const Interrupt& interrupt) {
    TopLoc_Location of_nodes;
    TopLoc_Location of_surface;
    const auto& triangulation = BRep_Tool::Triangulation(face, of_nodes);
    const opencascade::handle<Geom_Surface>& surface = BRep_Tool::Surface(face, of_surface);
    if (triangulation.IsNull() || surface.IsNull() || !triangulation->HasUVNodes() ||
        triangulation->NbTriangles() == 0 || (surface->IsCNu(1) && surface->IsCNv(1))) {
        return;
    }
    Parts parts = parts_of(*triangulation);
    const Patch patch = patch_of(parts);
    std::vector<Fold> folds;
    const auto add_folds = [&](Across across, double width) {
        std::ranges::transform(folds_of(surface, patch, across), std::back_inserter(folds),
                               [across, width](double at) {
                                   return Fold{.across = across, .at = at, .width = width};
                               });
    };
    add_folds(Across::U, patch.u_last - patch.u_first);
    add_folds(Across::V, patch.v_last - patch.v_first);
    if (folds.empty()) {
        return;
    }
    const gp_Trsf to_nodes = (of_nodes.Inverted() * of_surface).Transformation();
    const auto place = [&surface, &to_nodes](const gp_Pnt2d& at) {
        return surface->Value(at.X(), at.Y()).Transformed(to_nodes);
    };
    std::vector<Parting> partings;
    partings.reserve(folds.size());
    for (const Fold& fold : folds) {
        if (interrupt.stopped()) {
            return;
        }
        partings.emplace_back(parts, fold, place).run();
        if (parts.triangles.size() > most) {
            return;
        }
    }
    std::ranges::for_each(partings, [](const Parting& parting) { parting.light(); });
    keep(parts, face);
}

}  // namespace

void part_at_creases(const TopoDS_Shape& shape, std::size_t cap, const Interrupt& interrupt) {
    const auto size_of = [](const TopoDS_Shape& face) {
        TopLoc_Location unused;
        const auto& kept = BRep_Tool::Triangulation(TopoDS::Face(face), unused);
        return kept.IsNull() ? std::size_t{0} : static_cast<std::size_t>(kept->NbTriangles());
    };
    // A face that a shape names many times is one, with one triangulation,
    // and its triangles are as many times in the mesh.
    std::size_t all = 0;
    NCollection_DataMap<TopoDS_Shape, std::size_t, TopTools_ShapeMapHasher> uses;
    for (TopExp_Explorer faces{shape, TopAbs_FACE}; faces.More(); faces.Next()) {
        all += size_of(faces.Current());
        ++uses.TryBound(faces.Current().Located(TopLoc_Location{}), 0);
    }
    if (all >= cap) {
        return;
    }
    std::size_t spare = cap - all;
    for (TopExp_Explorer faces{shape, TopAbs_FACE}; faces.More(); faces.Next()) {
        const TopoDS_Shape face = faces.Current().Located(TopLoc_Location{});
        if (!uses.IsBound(face)) {
            continue;  // It was parted the first time.
        }
        const std::size_t times = uses.Find(face);
        uses.UnBind(face);
        const std::size_t before = size_of(face);
        part_face(TopoDS::Face(faces.Current()), before + (spare / times), interrupt);
        spare -= (size_of(face) - before) * times;
    }
}

}  // namespace lilivy::geometry::detail
