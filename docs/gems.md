# Gems: cuts, proportions and materials

What `core` knows about a gem, and where each number comes from. The code
is in `src/core/include/lilivy/core/` (`gem.hpp`, `gem_material.hpp`,
`facets.hpp`); each table there cites its sources in a comment as well,
and the tests copy the cited values, so a slip in a table fails a test.
Status is in [PROGRESS.md](PROGRESS.md).

## Cuts

The library declares twelve cuts: round brilliant, oval, pear, marquise,
cushion, heart, emerald, asscher, baguette, princess, round cabochon and
oval cabochon. Only the **round brilliant** can be made so far:
`Gem::make` refuses the others with `GemError::NotYetSupported`, and
`standard_proportions` has no proportions for them.

A gem's size is one diameter (`6.5`) or a length by a width (`7x5`), each
from 0.5 to 30 mm, the length no shorter than the width. A round
brilliant takes one diameter.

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
whatever its fraction, so a 0.5 mm stone keeps its girdle facets.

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
