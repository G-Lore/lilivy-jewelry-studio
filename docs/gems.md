# Gems: cuts, proportions and materials

What `core` knows about a gem, and where each number comes from. The code
is in `src/core/include/lilivy/core/` (`gem.hpp`, `gem_material.hpp`,
`facets.hpp`); each table there cites its sources in a comment as well,
and the tests copy the cited values, so a slip in a table fails a test.
Status is in [PROGRESS.md](PROGRESS.md).

## Cuts

The library declares twelve cuts: round brilliant, oval, pear, marquise,
cushion, heart, emerald, asscher, baguette, princess, round cabochon and
oval cabochon. The **round brilliant** and the five **fancy brilliants**
(oval, pear, marquise, cushion, heart) can be made so far: `Gem::make`
refuses the step cuts and the cabochons with `GemError::NotYetSupported`,
and `standard_proportions` has no proportions for them.

A gem's size is one diameter (`6.5`) or a length by a width (`7x5`), each
from 0.5 to 30 mm, the length no shorter than the width. A round
brilliant takes one diameter. A fancy brilliant takes a length and a
width, no longer than its maximum ratio below (`GemError::Ratio`); given
one size, it takes it as its length and its standard ratio gives the
width (`GemError::SizeOutOfRange` if that width is under 0.5 mm). The
length runs along the gem frame's `x`.

## The round brilliant

### Standard proportions

| Proportion | Value | Source |
|---|---|---|
| Crown angle | 34.5° | M. Tolkowsky, *Diamond Design*, 1919 (34°30′); [web edition](https://www.folds.net/diamond_design/) |
| Pavilion angle | 40.75° | Tolkowsky, *Diamond Design*, 1919 (40°45′) |
| Table | 56 % | Tolkowsky's 53 % assumed a knife-edge girdle; a girdle of some thickness raises the table that suits his angles ([PriceScope](https://www.pricescope.com/wiki/diamonds/tolkowsky-ideal-cut-diamond): 57 % for a thin to medium girdle). 56 % is the modern table chosen for the project |
| Girdle | 3.0 % | A medium girdle, measured as GIA measures it, at the eight places the bezels and the mains meet it ([GIA Facetware Help](https://www.gia.edu/facetware-help)); just above the 2.5 % from which Facetware estimates a cut grade |
| Star length | 50 % | GIA's measure, reported to the nearest 5 % (GIA Facetware Help); the commonest value on graded stones ([PriceScope](https://www.pricescope.com/community/threads/what-does-star-length-and-lower-half-mean.46173)) |
| Lower-half length | 80 % | GIA's measure (GIA Facetware Help); the commonest value on graded stones (PriceScope, above), inside the 75-80 % [Whiteflash](https://whiteflash.com/diamond-education/facets-the-lower-halves) recommends |
| Culet | none | A modern brilliant is cut to a point |

With these, the stone's total depth is 61.2 % of its diameter, and a
6.5 mm round diamond estimates 1.0 carat, the trade's reference point.

The fractions are of the diameter, except the star length (of the
distance from the table's edge to the girdle) and the lower-half length
(of the distance from the girdle to the axis). The table is measured
across its corners.

Other proportions can be given in place of the standard ones, within the
ranges the facet layout is tested to hold at every corner: table 50-66 %,
crown angle 25-40°, pavilion angle 38-43°, girdle 2.5-8 %, star 40-65 %,
lower half 65-90 %, culet 0-5 %. No girdle is thinner than 0.02 mm,
whatever its fraction, so a 0.5 mm round keeps its girdle facets.

### Facets

`facets` builds the stone as a convex polyhedron by **clipping a box with
the facets' planes**: the 64 vertical girdle planes, tangent to the circle
of the diameter, then the crown (table, 8 bezels, 8 stars, 16 upper
halves) and the pavilion (8 mains, 16 lower halves, and a culet when its
proportion is above 0). Every face is therefore planar and convex by
construction; points within `kCoincidence` (10⁻⁶ mm) are merged into one
vertex.

That gives 57 facets and 64 girdle facets, 121 faces in all (122 with a
culet). The girdle's thickness is the proportion's where the bezels and
mains meet it, and where the upper and lower halves meet it between them;
in between, the halves' scallops thin it by 1.7 % of the diameter at the
standard proportions, as a real girdle's scallops do.

The local origin is the centre of the girdle, half way through its
thickness; the table faces the gem frame's `z`, and a bezel and a main
face along its `x`.

### Carat estimate

`estimate_carat` is the polyhedron's volume (divergence theorem), in mm³,
× the material's specific gravity / 1000, which gives grams, × 5 carats
per gram.

## The fancy brilliants

### Ratios

| Cut | Standard ratio | GIA range | Brilliant Earth range | Maximum ratio |
|---|---|---|---|---|
| Oval | 1.45 | 1.33-1.66 | 1.30-1.50 | 3.5 |
| Pear | 1.60 | 1.50-1.75 | 1.45-1.75 | 1.8 |
| Marquise | 2.00 | 1.75-2.25 | 1.75-2.25 | 2.5 |
| Cushion | 1.00 | none given | 1.00-1.10 | 4.0 |
| Heart | 1.00 | about 1.00 | 0.90-1.10 | 1.6 |

The standard ratio (`standard_ratio`), length over width, lies inside
every range cited for it: GIA 4Cs, ["Holiday Buying Guide Part 5: Tips
for Purchasing Fancy Cut Diamonds"](https://4cs.gia.edu/en-us/blog/purchasing-fancy-shaped-diamonds-holiday-buying-guide),
2013; Brilliant Earth, ["Ideal Diamond Proportions & Diamond Ratio Guide"](https://www.brilliantearth.com/guides/diamond-ratio/),
updated 2026-08-11. A heart wider than long (Brilliant Earth's 0.90) is
not made: a gem's length is never below its width.

The maximum ratio (`maximum_ratio`) is the project's: the longest stone
whose facets stay closed, planar and the size asked at all 128 corners of
the proportion ranges, found by stepping the ratio from 1 to 4 by 0.05. A
pear first failed at 1.85, a heart at 1.65 and a marquise at 2.65;
cushions held to 4, where the search stopped. Ovals held to 4 but for
one ratio, 3.9, where four facet planes nearly meet in one point and
leave faces off their planes ([#101](https://github.com/G-Lore/lilivy-jewelry-studio/issues/101)),
so they stop at 3.5.

### Proportions

GIA grades the cut of round brilliants only, and does not grade fancy
shapes' proportions (GIA 4Cs, above), so no source gives a standard set
for them. A fancy brilliant takes the **round's standard proportions and
ranges**, as fractions of its **width**: the crown and pavilion angles
measured square to the girdle, the table, girdle and culet as shares of
the width. Oval, pear, marquise and cushion are then 61.2 % of their
width deep, as the round is of its diameter. A heart is shallower (50.5 %
at the standard ratio): its girdle comes nearer its middle at the cleft,
and its mains slope from there at the round's angle.

### Outline

`girdle_outline` gives the girdle's outline, `length` along x by `width`
along y:

- **Oval**: an ellipse.
- **Cushion**: a superellipse of exponent 4, a square with rounded corners
  and gently bowed sides (the project's choice; no source fixes it).
- **Marquise**: two circular arcs meeting at a point at each end.
- **Pear**: a half circle of the width at −x, and two arcs tangent to it
  meeting at the point at +x.
- **Heart**: a pear's two arcs from the point at +x, each ending on a
  lobe, a circle of 0.3 widths (the project's choice) at −x; the lobes
  meet in the cleft on the x axis. The one outline that is not convex.

The girdle is flat facets tangent to these curves: where a bezel, a main,
or a hill between them touches it; where the outline is longest and
widest, so it is exactly the gem's length and width; on both sides of
every point and of the cleft, which stay sharp; and wherever the curve's
normal has turned by another 5.625° (a round's 64 facets), unless one of
those others is within half that, which would leave a sliver of a facet.

### Facets

The round's facets are laid round the outline. The bezels and mains touch
the girdle along rays from a centre (the middle; for the pear and the
heart, the centre of the round end), one every 45° once the outline is
stretched to a circle, starting at the length; a main on a point faces
along x, and one in the heart's cleft faces as the lobe does there. The
table is as high as a round's of the width. A star's tip is on the
bezels' ridge, nearest the star share of the way from the table's edge to
the girdle, but lower where needed so that no star is steeper than the
bezels. A lower half's tip is on the mains' ridge as far in as on a round
as wide, but deeper where needed so that no lower half is shallower than
the mains. Either tip stays inside the girdle and on its own side of the
keel, which comes first: by a pear's or a marquise's point, even at the
standard ratio, and by a long heart's, the girdle stops a star's tip
before it is low enough, and that star is steeper than the bezels beside
it.

The convex cuts are clipped from a box as the round is. The heart is two
convex halves: the half at +y is clipped from a box by its planes and by
the plane y = 0, mirrored, and the two are joined on that plane; a face
of one half lying in the same plane as its mirror (the table, the bezel
and the main on the point, a culet) becomes one face across the join; the
table, notched at the cleft, is then not convex, and the cleft stays a
crease between the lobes' facets. No face is split into
triangles.

Where the outline bulges far past the line from a main to a hill (a
cushion's corners, a heart's lobes, the arcs by a point), the upper and
lower halves cut the girdle through, which a round's halves only thin:
at the standard proportions an 8 mm cushion keeps 32 of its 48 girdle
facets whole, an 8 mm heart 58 of 66
([#105](https://github.com/G-Lore/lilivy-jewelry-studio/issues/105)).

### Carat estimate

The same volume-times-gravity estimate as a round's, checked against
published sizes within 10 %:

| Stone | Published | Estimated | Source |
|---|---|---|---|
| Oval 7.96 × 5.6 mm | 1.01 ct | 1.022 ct | International Gem Society, ["Diamond Measurements"](https://www.gemsociety.org/article/diamond-measurements/), updated 2023-05-16 |
| Marquise 9.83 × 5.05 mm | 1.01 ct | 0.934 ct | the same |
| Oval 8 × 5.5 mm | 1 ct | 0.996 ct | Brilliant Earth, ["MM to Carat Weight Conversion Charts"](https://www.brilliantearth.com/guides/mm-to-carat-conversion/), updated 2026-12-11 |

No published size for a cushion, a pear or a heart could be checked
against its source, so those three have no carat reference yet.

## Materials

The value used for a specific gravity is the commonly quoted one, inside
the range the source prints; a refractive index is the low end of the
source's range. The refractive index and the dispersion are kept for
rendering (ROADMAP M5).

| Material | SG | Source range | RI | Dispersion |
|---|---|---|---|---|
| Diamond | 3.52 | 3.50-3.53 | 2.417 | 0.044 |
| Moissanite | 3.22 | 3.10-3.22 | 2.648 | 0.104 |
| Cubic zirconia | 5.80 | 5.50-6.00 | 2.150 | 0.060 |
| Ruby | 4.00 | 3.97-4.05 | 1.762 | 0.018 |
| Sapphire | 4.00 | 3.95-4.03 | 1.762 | 0.018 |
| Emerald | 2.72 | 2.67-2.78 | 1.565 | 0.014 |
| Aquamarine | 2.70 | 2.68-2.74 | 1.564 | 0.014 |
| Spinel | 3.60 | 3.54-3.63 | 1.712 | 0.020 |
| Topaz | 3.53 | 3.49-3.57 | 1.609 | 0.014 |
| Quartz | 2.65 | 2.65 | 1.544 | 0.013 |
| Garnet (almandine) | 4.05 | 3.93-4.30 | 1.770 | 0.027 |
| Tourmaline | 3.06 | 2.82-3.90 | 1.614 | 0.017 |
| Peridot | 3.34 | 3.28-4.39 | 1.650 | 0.020 |
| Tanzanite | 3.35 | 3.35 | 1.691 | 0.012 |

Sources:

- Specific gravity: International Gem Society, ["Specific Gravity Values
  of Selected Gems"](https://gemsociety.org/article/select-gems-ordered-density),
  updated 2025-04-27.
- Refractive index: International Gem Society, ["Refractive Indices and
  Double Refraction of Selected Gems"](https://gemsociety.org/article/table-refractive-index-double-refraction-gems),
  updated 2025-04-03. Moissanite, which that table leaves out: K. Nassau,
  S. F. McClure, S. Elen and J. E. Shigley, "Synthetic Moissanite: A New
  Diamond Substitute", *Gems & Gemology* 33(4), 1997.
- Dispersion: LibreTexts Gemology (from the Gemology Project),
  ["7.16: Dispersion"](https://geo.libretexts.org/Bookshelves/Geology/Gemology/07%3A_Optical_Properties_of_Gemstones/7.16%3A_Dispersion);
  ruby and sapphire take its corundum row, emerald and aquamarine its
  beryl row, garnet its almandite row. Cubic zirconia and tanzanite, which
  that table leaves out: the same book's "14.07: Synthetic Cubic
  Zirconia" and "16.7.01: Tanzanite".

"Garnet" is almandine, the commonest garnet in jewellery; the group's
other species are lighter (pyrope 3.62-3.87).
