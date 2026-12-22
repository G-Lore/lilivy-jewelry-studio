# Rendering: the optical values and their sources

What `lilivy_render` tells the renderer about metals and gems
(`src/render/include/lilivy/render/optics.hpp`), and where each value comes
from. A value with no published source is marked **the project's choice**: it
was picked by eye and is there to be corrected. Why the renderer is Blender,
and how it is run, is in
[ADR028](architecture-decisions/adr028-blender-as-a-separate-program.md).

Colours are linear light in the sRGB primaries (Rec. 709, D65), not the
encoded values a colour picker shows.

## Dispersion

Gemmology quotes a gem's dispersion as the difference of its refractive
index between two of Fraunhofer's lines, B (686.7 nm) and G (430.8 nm):
0.044 for diamond ([gems.md](gems.md) §Materials has the table). Blender
takes an Abbe number, V = (n − 1) / (n_F − n_C), over the lines F (486.1 nm)
and C (656.3 nm). Cauchy's formula, n(λ) = A + B/λ², joins the two:

- B = dispersion / (1/0.4308² − 1/0.6867²), in µm²;
- n_F − n_C = B × (1/0.4861² − 1/0.6563²).

| Material | Abbe number | Published |
|---|---|---|
| Diamond | 55.1 | 55.3 |
| Moissanite | 27.1 | |
| Cubic zirconia | 32.8 | |
| Ruby, sapphire | 72.4 | 72.2 (sapphire) |
| Emerald | 69.0 | |
| Aquamarine | 68.9 | |
| Spinel | 60.9 | |
| Topaz | 74.4 | |
| Quartz | 71.6 | |
| Garnet (almandine) | 48.8 | |
| Tourmaline | 61.8 | |
| Peridot | 55.6 | |
| Tanzanite | 98.5 | |

Diamond's published number is worked out from the formula F. Peter fitted to
his measurements ("Über Brechungsindizes und Absorptionskonstanten des
Diamanten zwischen 644 und 226 mμ", *Zeitschrift für Physik* 15, 1923,
358-368; coefficients at
[refractiveindex.info](https://refractiveindex.info/?shelf=main&book=C&page=Peter)).
It gives a B–G interval of 0.0444 too, which is gemmology's 0.044.
Sapphire's is the one
[physicallybased.info](https://physicallybased.info/) prints.

A dispersion is quoted to 0.001, so an Abbe number is good to about 1 % for
diamond and 4 % for tanzanite, whose dispersion is the smallest here.

## Metals

The colour is what the polished metal reflects seen face on.

| Alloy | Linear colour | Source |
|---|---|---|
| 24k | 1.000, 0.773, 0.307 | Gold (a) |
| 22k yellow | 0.984, 0.757, 0.343 | Project's choice: halfway between 24k and 18k yellow |
| 18k yellow | 0.968, 0.741, 0.378 | Project's choice: L\*a\*b\* 90.0, 1.5, 32.0 |
| 18k white | 0.688, 0.635, 0.555 | Project's choice: L\*a\*b\* 84.0, 0.5, 7.0, unplated (c) |
| 18k rose | 0.948, 0.668, 0.486 | ISO 8654 colour 5N: L\*a\*b\* 87.7, 8.32, 18.58 (b) |
| 14k yellow | 0.916, 0.750, 0.439 | Project's choice: L\*a\*b\* 90.0, 0.0, 26.0 |
| 14k white | 0.673, 0.627, 0.552 | Project's choice: L\*a\*b\* 83.5, 0.3, 6.5, unplated (c) |
| 14k rose | 0.925, 0.634, 0.497 | Project's choice: ISO 8654 colour 6N, the redder one: L\*a\*b\* 86.3, 10.13, 15.57 (b) |
| 10k yellow | 0.849, 0.721, 0.481 | Project's choice: L\*a\*b\* 88.5, 0.0, 20.0 |
| Sterling 925 | 0.991, 0.985, 0.974 | Silver (a) |
| Platinum 950 | 0.765, 0.730, 0.676 | Platinum (a) |
| Palladium 950 | 0.734, 0.704, 0.662 | Palladium (a) |

- (a) The pure metal's, from [physicallybased.info](https://physicallybased.info/)
  (data under CC0), which works them out from measured optical constants.
  Its gold is 1.059 in red, outside the range a screen's primaries hold,
  and is cut to 1 here.
- (b) The nominal values ISO/DIS 8654:2017 gives its colours for a 2°
  observer, as patent
  [EP3645760 B1](https://patents.google.com/patent/EP3645760B1/en), table 2,
  reprints them; the standard itself was not read. 5N is an 18k alloy,
  "red" in the standard, as Stuller's "Red" is the rose gold of our alloy
  table. No source was found for the nominal values of its yellows.
- (c) Rhodium plating, which most white gold is sold with, is whiter. The
  same patent counts an alloy as white when its chroma is at most 8.

L\*a\*b\* values are turned into linear light under D65.

## Gems

A gem's colour is absorption: white light that crosses 4 mm of the stone,
near the depth of a one-carat round, comes out in the colour below, and
Beer and Lambert's law gives the other depths. So a larger stone is darker.

Every row is **the project's choice**, for the colour the stone is best
known in; a natural stone's varies far more than the table can say.

| Material | Out of 4 mm | As |
|---|---|---|
| Diamond, moissanite, cubic zirconia, quartz | 1, 1, 1 | colourless |
| Ruby | 0.80, 0.06, 0.14 | red |
| Sapphire | 0.07, 0.16, 0.75 | blue |
| Emerald | 0.08, 0.65, 0.27 | green |
| Aquamarine | 0.62, 0.88, 0.95 | pale blue |
| Spinel | 0.85, 0.16, 0.27 | pinkish red |
| Topaz | 0.45, 0.80, 0.95 | light blue |
| Garnet (almandine) | 0.55, 0.05, 0.06 | dark red |
| Tourmaline | 0.20, 0.62, 0.38 | green |
| Peridot | 0.58, 0.78, 0.14 | yellow-green |
| Tanzanite | 0.24, 0.20, 0.80 | violet-blue |

## Limits

- **One index per gem.** Doubly refracting stones split a ray in two; a
  render does not. Moissanite, whose facets look doubled in the hand, is the
  one where it shows most.
- **One colour per gem.** No change with direction (tanzanite's), no
  fluorescence (ruby's), no inclusions, no zoning.
- **Alloy colours are representative**, not a refiner's sample.
