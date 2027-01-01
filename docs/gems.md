# Gems: cuts, proportions and materials

What `core` knows about a gem, and where each number comes from. The code
is in `src/core/include/lilivy/core/` (`gem.hpp`, `gem_material.hpp`,
`facets.hpp`); each table there cites its sources in a comment as well,
and the tests copy the cited values, so a slip in a table fails a test.
Status is in [PROGRESS.md](PROGRESS.md).

## Cuts

The library has twelve cuts, in three families (`CutFamily`), and every
one can be made: the **round brilliant** and the five **fancy
brilliants** (oval, pear, marquise, cushion, heart); the four **step
cuts** (emerald, asscher, baguette, princess); and the two **cabochons**
(round and oval).

A gem's size is one diameter (`6.5`) or a length by a width (`7x5`), each
from 0.5 to 30 mm, the length no shorter than the width. The round
brilliant and the round cabochon take one diameter (`takes_one_diameter`).
Any other cut takes a length and a width, no longer than its maximum
ratio below (`GemError::Ratio`); given one size, it takes it as its
length and its standard ratio gives the width
(`GemError::SizeOutOfRange` if that width is under 0.5 mm). The length
runs along the gem frame's `x`.

A gem's proportions are the same seven numbers for every cut (table,
crown angle, pavilion angle, girdle, star, lower half, culet), which is
what the `.lilivy` file keeps; each family reads them its own way, below,
and a number a family has no use for must be 0. `Gem::make` refuses
proportions made for another family (`GemError::ProportionsOutOfRange`).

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

The maximum ratio (`maximum_ratio`) is the project's, above every range
cited. It was the longest stone that stayed closed, planar and the size
asked with an earlier layout of the facets. With today's, all five cuts
do so up to a ratio of 4 at all 128 corners of the proportion ranges,
stepping the ratio by 0.05; the search stopped there.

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
or a hill between them (below) touches it; where the outline is longest
and widest, so it is exactly the gem's length and width; on both sides of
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
the girdle, which leaves no star steeper than the bezels. A lower half's
tip is on the mains' ridge as far in as on a round as wide, but deeper
where that keeps a lower half from being shallower than the mains; it
cannot at the corners of a long cushion, where some are, by 0.7° at most.
Either tip stays inside the girdle and on its own side of the keel.

On a point, two arcs meet, and the facets beside it are laid as each arc
leaves it. Its own bezel passes through the tips of the two stars beside
it, and its main through the tips of the two lower halves, as every bezel
and main of a round does. Both are therefore shallower than the crown and
the pavilion angle: a standard marquise's point bezel is at 21° where the
others are at 34.5°. A long star would lower that bezel until the stars
met over it, or bring a star down to the girdle: its tip then stays
higher. So a pear and a marquise have the 57 facets of a round at any
proportions.

The convex cuts are clipped from a box as the round is. The heart is two
convex halves: the half at +y is clipped from a box by its planes and by
the plane y = 0, mirrored, and the two are joined on that plane; a face
of one half lying in the same plane as its mirror (the table, the bezel
and the main on the point, a culet) becomes one face across the join; the
table, notched at the cleft, is then not convex, and the cleft stays a
crease between the lobes' facets. No face is split into
triangles.

Any cut's facet planes can nearly, but not quite, meet in one point, which
leaves two corners closer together than the millionth of a millimetre at
which they count as one. Making them one would pull the faces round them
off their planes, so such a stone is cut again, its table, its star, its
lower halves and its culet each some ten-thousandths smaller and the
mains between its ends and its sides turned as little, up to eight times,
until no corner has to move. A culet narrower than 0.02 µm is made as a
point, and a stone less than 0.01 µm longer than wide as long as it is
wide.

The upper and the lower halves thin the girdle between a main and a hill,
where the outline bulges past the straight line from one to the other: a
round's keep 0.43 of its thickness at the standard proportions. A hill is
laid where the bulge on either side of it is the same, so that neither
half cuts deeper than the other. Where the halves would still leave less
than a **quarter** of the girdle's thickness (an oval or a cushion much
longer than wide, a heart's lobes, the arcs by a point), they are raised
over the hill until they leave that much. The girdle is then thicker
there than its proportion says: at the standard proportions about twice as
thick on a heart's lobes and on the longest oval and cushion, and no
thicker on a pear or a marquise. No girdle is cut through, at any
proportions a gem can have.

### Carat estimate

The same volume-times-gravity estimate as a round's, checked against
published sizes within 10 %:

| Stone | Published | Estimated | Source |
|---|---|---|---|
| Oval 7.96 × 5.6 mm | 1.01 ct | 1.023 ct | International Gem Society, ["Diamond Measurements"](https://www.gemsociety.org/article/diamond-measurements/), updated 2023-05-16 |
| Marquise 9.83 × 5.05 mm | 1.01 ct | 0.930 ct | the same |
| Oval 8 × 5.5 mm | 1 ct | 0.996 ct | Brilliant Earth, ["MM to Carat Weight Conversion Charts"](https://www.brilliantearth.com/guides/mm-to-carat-conversion/), updated 2026-12-11 |

For the pear, the heart and the cushion the same chart (read again as
updated on 2026-12-16) gives eleven sizes each from 0.5 to 5 ct, rounded
to half a millimetre but for the cushion's. Rounding alone moves a weight
by more than 10 %, so the whole chart is compared, by the mean of
estimated over published weight. Two rows are left out as misprints, out
of step with those beside them: the 4.5 ct pear (15 × 7 mm) and the 4.5 ct
heart (11.5 × 7.5 mm).

| Cut | Rows | Mean | Lightest | Heaviest |
|---|---|---|---|---|
| Pear | 10 | 1.03 | 1.00 (2 ct) | 1.09 (4 ct) |
| Heart | 10 | 0.91 | 0.86 (1 ct) | 0.98 (2 ct) |
| Cushion | 11 | 0.85 | 0.81 (0.5 ct) | 0.91 (2.5 ct) |

The pear and the heart are within 10 %. A **cushion is estimated 15 % too
light**: the project cuts it to a round's proportions, 61.2 % of its width
deep, where cushions on sale are 61 to 68 % deep (International Gem
Society, above). Depth does not explain it all: with a 43° pavilion, the
steepest in the range, an 8 mm cushion weighs 4 % more
([#231](https://github.com/G-Lore/lilivy-jewelry-studio/issues/231)).

## The step cuts

### Ratios

| Cut | Standard ratio | Source range | Maximum ratio |
|---|---|---|---|
| Emerald | 1.40 | patent 1.35-1.40; Mervis Diamond 1.30-1.50 | 2.0 |
| Asscher | 1.00 | Blue Nile 1.00-1.05 | 1.05 |
| Baguette | 2.00 | Earthshine Jewels' 2 × 1, 3 × 1.5, 4 × 2 mm; Mervis Diamond 1.5-5 | 5.0 |
| Princess | 1.00 | StoneAlgo 1.00-1.05 | 1.05 |

Sources: B. S. Gavin, ["Emerald-cut diamond method"](https://patents.google.com/patent/US11478052),
US patent 11478052 B1, 2022 ("the patent" below); Mervis Diamond,
["Emerald Cut Diamond Proportions Guide"](https://www.mervisdiamond.com/blogs/blog/emerald-cut-diamond-proportions-guide)
and ["Baguette Diamond Buying Guide"](https://www.mervisdiamond.com/blogs/blog/baguette-diamond-complete-guide-2026);
Blue Nile, ["Ideal Diamond Proportions"](https://www.bluenile.com/blog/diamonds-jewelry/ideal-diamond-proportions);
Earthshine Jewels, ["Baguette Diamond Size Chart"](https://earthshinejewels.com/collections/baguette-size-chart);
StoneAlgo, ["Tips for Selecting a Princess Cut Diamond"](https://www.stonealgo.com/blog/tips-selecting-princess-cut-diamond/).
The asscher's and the princess's maximum is the most their sources call
square, and the baguette's Mervis Diamond's most; the emerald's 2 is the
project's. Every step cut is tested at its maximum.

### Proportions

A step cut reads the proportions as: `table` the table's width over the
stone's; `crown_angle` and `pavilion_angle` the angles of the outermost
steps, those that meet the girdle; `girdle` and `culet` shares of the
width, the culet a flat along the keel. It has no star and no lower half.

| Proportion | Emerald, asscher, baguette | Princess | Range |
|---|---|---|---|
| Table | 60 % | 65 % | 55-70 % |
| Crown steps | 35°, 28°, 21° | 35°, 28°, 21° | outermost 28-45° |
| Pavilion steps | 54°, 43°, 35.5° | 54°, 48°, 42° | outermost 43-60° |
| Girdle | 2 % | 2 % | 1-5 % |
| Culet | none | none | 0-5 % |

The emerald's steps are the AGS's common emerald cut as the patent reports
it: "common crown breaks of 7-7 and common pavilion breaks of 11-7.5",
each step 7°, 7°, then 11° and 7.5° shallower than the one outside it.
The patent's example prints the last pavilion step as 36°; 54 − 11 − 7.5
is 35.5, and the breaks are kept. Its table is the top of the patent's
55-60 %, which Blue Nile's asscher range of 60-68 % also holds; its girdle
is inside the patent's "greater than 0 up to about 3 percent". The
princess's table is the commonest StoneAlgo reports (60-69 %), its
pavilion breaks of 6° and 6° the project's, chosen so that, with its
chevrons, the stone is 73.2 % of its width deep, near StoneAlgo's
commonest 72.7 %. The emerald is 63.1 % deep, inside Mervis Diamond's
60-65 %. The ranges run from the
patent's least crown (28°) and pavilion (43°) mains to its steepest crown
(45°) and a pavilion past the AGS's 54°; a step cut's girdle has no
scallops to keep whole, so it may be thinner than a brilliant's.

### Outline

- **Emerald**: a rectangle with its corners cut at 45°, each cut 0.14
  widths along each side. The patent gives a "corner ratio" of 14 %; the
  project reads it as that leg over the width.
- **Asscher**: the same, its corners cut 0.25 widths (the project's choice
  for the asscher's larger corners).
- **Baguette** and **princess**: a rectangle.

The outline is the girdle's sides themselves.

### Facets

Planes parallel to the girdle's sides, ring by ring, clip a box, as the
brilliants' planes do, so every face is planar and the stone convex. The
crown is three steps of equal width from the girdle to the table; the
pavilion three steps of equal width from the girdle to half the width in,
where the long sides meet in a **keel** along x (a point on a square
stone). Where a side ends in a cut corner, the steps run round it: an
emerald's corners close half way down its pavilion, an asscher's near
its point. A culet above 0 flattens the keel to that share of the width;
on a princess, whose last steps are turned chevrons, the flat is an
octagon that share across its corners and 1.18 times it (1 + tan 10°)
across each side's middle.

The **princess**'s crown is the same; its pavilion is one plain step at
the girdle, which keeps the girdle whole, then two rings of **chevrons**:
on either side of each side's middle a facet turned 10° toward that
side's corner (the project's choice), through the ring's corner. The
plain step reaches down past the outer ring on each side's middle, so its
chevrons are small facets by the corners; the inner ring's meet on the
middle down to the point, so that from below they make a chevron pointing
at the girdle. The emerald has 53 facets with its girdle, the asscher
57, the baguette 29 and the princess 37.

## The cabochons

A cabochon is not a polyhedron: `facets` gives none, and `dome` describes
it. It is a spherical cap on a flat base, the base in the girdle plane at
the gem's origin, the round one `width` across; the oval is the round of
its width stretched along x to its length. It has no girdle and no table.

It reads its proportions as: `crown_angle` the dome's angle to its base
where they meet, across the width, which gives its height, tan(angle / 2)
/ 2 widths; every other number 0.

| | Value | Range | Source |
|---|---|---|---|
| Dome angle | 70°, 35.0 % of the width high | 25-90° (11-50 %) | Skyjems' "medium dome", "roughly equal to one-third to one-half the width" (["Cabochon"](https://skyjems.ca/pages/encyclopedia-cabochon)); 90° is a half sphere, the highest a cap on its base can be |
| Oval ratio | 4/3 (8 × 6 mm) | up to 2 (the project's) | 8 × 6 and 10 × 8 mm, which Skyjems names the most produced calibrated cabochons (["Calibrated Cabochon"](https://skyjems.ca/pages/encyclopedia-calibrated-cabochon)) |

Its volume, and so its carat estimate, is the spherical cap's,
π h (3 a² + h²) / 6 for a base a in radius and a dome h high, times
length / width for an oval. The outline is 64 points on the circle or
ellipse of its base.

## Materials

The value used for a specific gravity is the commonly quoted one, inside
the range the source prints; a refractive index is the low end of the
source's range. The refractive index and the dispersion are kept for
rendering; [rendering.md](rendering.md) says what becomes of the dispersion.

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
