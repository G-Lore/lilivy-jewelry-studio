# Settings: the numbers and where they come from

A setting is a body made from a gem when a command runs: a plain solid
with no link back to the gem (ADR025). This page gives the defaults the
commands use, the ranges they accept, and the source of each value. A
value marked *the project's choice* has no trade source behind it; it is
there to be replaced by a better one.

The code is `src/core/include/lilivy/core/setting.hpp` (the numbers and
where each part goes) and `src/geometry/include/lilivy/geometry/setting.hpp`
(the solids).

## Prong heads (`head`)

A head is made as it is cast: prongs straight, reaching above the stone,
and a gallery rail below the girdle holding them together. The setter cuts
each prong's bearing and bends its tip over the crown at the bench, so
the model's prongs touch the girdle and cut nothing out of the stone.

### How many prongs

| Stone | Prongs | Source |
|---|---|---|
| Round and oval, brilliant or cabochon, under 6 mm wide | 4 | Owner decision Q4 (2026-12-14): "4 prongs under 6 mm round, 6 above" |
| Round and oval, 6 mm wide or more | 6 | Owner decision Q4, as above |
| Pear, marquise, heart | 6 | The project's choice: a prong on each point, the rest along the sides |
| Cushion, emerald, asscher, baguette, princess | 4 | The project's choice: one on each corner |

Four and six are the trade's usual counts: "Four and six prong settings
are the most popular, but for diamonds of considerable carat weight, an
eight prong setting may even be practical and add further security"
(Whiteflash, "The Ultimate Guide to Ring Prong Styles and Settings",
https://www.whiteflash.com/jewelry-education/ring-setting-types-prong).
The oval follows the round in the project's choice.

A count may be typed: 3 to 12. A cut with corners or points takes a prong
on each of them whatever the count, so a cushion or a step cut takes 4 at
least (`least_prongs`), and the command refuses fewer.

### Where they go

- Round stones: evenly about the stone's axis, turned half a step from
  its x, so that none stands on the stone's length.
- A pear's and a heart's point, a marquise's two points and the corners
  of the cushion and the step cuts (the middle of an emerald's or an
  asscher's cut corner) take a prong each; the rest go evenly by length
  along the girdle's outline between them, each stretch taking its share.
- An oval: evenly by length along its outline, half a step from +x.

Each prong stands square to the girdle plane, outside the outline by
exactly the wire's radius: it touches the girdle and does not cut into
it. In a heart's cleft it stands back far enough to clear both sides. A
cabochon's outline is 64 points on its curved base, and the curve bulges
past the straight line between two of them, so a cabochon's prongs
stand out by that bulge more (under 0.004 mm on a 6 mm stone).

### The wire

| Stone width | Wire diameter | Source |
|---|---|---|
| Up to 3 mm | 0.6 mm | Owner decision Q4 (2026-12-14): "wire ≈ 0.6–1.0 mm by size" |
| 6.5 mm and more | 1.0 mm | Owner decision Q4; Skyjems, below |
| Between | In proportion | The project's choice |

"A [diamond] solitaire of one carat is conventionally set with prong
wire of approximately 1.0 to 1.3 mm diameter; smaller melee accent stones
may use wire down to 0.5 mm" (Skyjems, "Prong Wire",
https://skyjems.ca/pages/encyclopedia-prong-wire). A one-carat round
brilliant is about 6.5 mm across, where the default reaches 1.0 mm, the
low end of that range. A typed wire may be 0.5 mm (Skyjems' thinnest,
for melee) to 2 mm (the project's choice).

### Height, depth and tip

| Value | Default | Range | Source |
|---|---|---|---|
| Tip above the stone's top | one wire diameter | 0 to 3 mm | The project's choice: metal to bend over and shape |
| Prong below the girdle (`sink`) | to the stone's lowest point, at least one wire diameter | 0.1 to 30 mm | The project's choice |
| Tip | round (a half ball) | round or flat | The project's choice |

A wire given in place of the standard's carries both with it: 1.5 mm
wire on a 1.5 mm stone puts the tips 1.5 mm above it, and the prongs'
feet at least 1.5 mm below the girdle.

### The gallery rail

| Value | Default | Range | Source |
|---|---|---|---|
| Centre below the girdle | half the prongs' depth | 0 to the prongs' depth | The project's choice |
| Wire diameter | 0.7 of the prong wire, at least 0.3 mm | 0.3 mm to the prong wire | The project's choice |

The rail's centre runs along the girdle's outline moved out by the prong
wire's radius, its corners rounded to that radius, so that it passes
through every prong. A round stone's rail is a torus; any other's is a
tube about a smooth curve fitted through points spaced evenly along
that line, 24 of them, or twice as many each time until every point of
the line is within half the rail's radius of them. Fewer points make a
surface the kernel's booleans finish sooner: a 6 mm pear's rail takes
48 of its line's 107 points, and its head test ran in 14 s in the debug
build, against 25 s through 96 at a quarter of the radius. But 24 alone
cut inside a narrow baguette's tight corners and missed a corner
prong. Being thinner than the prongs and below the girdle,
it stays clear of the stone. Every cut's head at 1.5 and 6 mm, and
eight long or narrow stones (a 15 × 3 and a 10 × 2 mm baguette, a
16 × 8 mm emerald and oval cabochon, a 17.5 × 5 mm oval, a 16 × 4 mm
cushion, a 15 × 6 mm marquise and a 14.4 × 8 mm pear), was made as one
solid and checked against its stone when the head was written, and
none shared volume with it (the 1.5 mm cushion, whose solid could not be
made then, was not checked); the tests keep a 1.5 mm round, a 6 mm pear and a 6 mm baguette,
which Valgrind can afford.

## Halos (`halo`)

A halo is a ring of small round stones about a centre stone, set close
to its girdle and to each other, and held by prongs each pair of
neighbours shares. The command makes the stones as gems and the metal
that holds them, the *halo frame*, as one plain solid: its prongs and a
rail below the stones through them. The centre's own head, if it has
one, is made apart, by `head`.

### The stones and the gaps

| Value | Default | Range | Source |
|---|---|---|---|
| Halo stone | round brilliant, the centre's material, its size typed | 0.5 to 5 mm | The project's choice: 0.5 mm is the smallest gem the library makes |
| Gap to the centre's girdle | 0.15 mm | 0 to 2 mm | Owner decision Q4 (2026-12-14): "halo gap 0.1–0.2 mm"; the default its middle |
| Gap between neighbours' girdles | the same as to the centre | 0 to 2 mm, no wider than the prongs can hold (below) | Owner decision Q4, as above |
| Halo girdles below the centre's girdle plane | 0 (level with it) | 0 to 5 mm | The project's choice; the command does not take one yet |

`halo <size> [gap]` types one gap, used for both.

### Where the stones go

The stones' centres lie on a line round the centre stone's girdle
outline, every point of it as far from that outline as a halo stone's
girdle reaches from its centre and the gap together, so that no halo
girdle comes nearer the centre's than the gap. A round brilliant's
girdle is a polygon tangent to its circle, so it reaches a little past
the radius at its corners (0.12 % more); a cabochon centre's outline
only passes through its curved base, so the line stands out by its
chords' bulge more, as its prongs do. Round a convex corner (a pear's
point, a marquise's) the line is an arc about the corner. Where the
outline turns in (a heart's cleft) the two sides' lines, moved out,
cross each other: what of them would come nearer than the distance is
cut away, so the line meets itself in a point over the cleft and never
crosses itself.

The stones are spaced round that line as a closed row is spaced (`gems
along`): their centres a stone's widest reach and the gap apart as
chords, the most that fit, the gaps evened out, the first where the line
crosses the centre stone's length (+x). A ring of fewer than 3 stones is
none, and the command says no ring fits.

### The frame

| Value | Default | Source |
|---|---|---|
| Prongs | one between each two neighbours, on the outer side | The project's choice |
| Prong wire, height and tip | a halo stone's standard prongs (above): 0.6 mm wire for stones up to 3 mm, the tip a wire above the stone, round | As for heads |
| Rail wire | the gallery wire those prongs take: 0.7 of theirs, at least 0.3 mm | As for heads |
| Rail height | wholly below the halo stones' lowest point, the prongs' feet a rail's radius below it | The project's choice |

Each prong stands between two neighbours, out from the middle of the
chord joining their centres until its wire stands 5 µm off both
girdles: it all but touches both and cuts into neither. The 5 µm is
the project's choice, far below what a setter sees, because an exact
touch is one the kernel's booleans misread: with the prongs touching,
two of a 6 mm round's 19 stones came out wholly inside the frame, their
mirror images clear. A prong holds two stones only as far apart as its
wire is thick, so where the gaps, evened out round the ring, are wider,
the halo is refused. The gaps are evened out wider, never narrower, than
the gap asked: with the standard prongs, 0.6 mm wire for stones up to
3 mm and 0.83 mm at 5 mm, a gap wider than the wire is always refused,
and a narrower one where too few stones fit for their gaps to stay
under it; another stone size may then fit. Its feet
reach the halo stones' standard depth below their girdles, or lower,
where the rail would not otherwise pass below the stones with the feet a
rail's radius below it: no prong ends flush with the rail. There are no
prongs on the inner side: between the halo and the centre there is only
the gap, 0.15 mm by default, far narrower than the thinnest wire,
0.5 mm.

The rail's centre runs through every prong's axis, so the frame is one
solid. Made from the prongs' seats, round a round centre it is a
torus.

A head on the same centre puts its prongs a wire's radius off the
centre's girdle, into a halo set at the default gap. The halo frame and the
head are made apart, and may be: a halo's own frame can hold the centre
too. So `halo` looks whether its stones run into a solid that is there and
says into which, and it is for the person to say which one goes.

A 1.5 mm round centre with 0.8 mm stones takes 8; a 6.5 mm round with
1.3 mm stones takes 17. When the frame was written, a halo of 1 mm
stones about a 6 mm centre of every cut (15 to 24 stones) was made as
one solid and checked against the centre and every stone, and shared no
volume with any; that took 15 minutes in the debug build, so the tests
keep only the 1.5 mm round with its eight stones, which Valgrind can
afford, and keep the stones' places, the gaps and the line for every
cut in `core`.

## Pavé (`pave`)

A pavé is a field of small stones packed close over a region of a
surface, each sunk in a seat of its own, and held by beads of metal
raised between them. The stones' places and the beads' are laid out
flat, in the plane of the region's outline (`core/pave.hpp`); the command
casts each one onto the surface.

### The numbers

| Value | Default | Range | Source |
|---|---|---|---|
| Stone | the cut and size typed, spaced as the circle its girdle fits in about its centre | 0.5 to 5 mm long, the size typed (a 5 mm round's circle is a hair over 5 mm) | The project's choice, as a halo's: 0.5 mm is the smallest gem the library makes |
| Gap between neighbours' girdles | typed | 0 to 2 mm | The project's choice, as a halo's range |
| Margin, the outermost girdles from the region's edge | the gap | 0 to 5 mm | The project's choice |
| Depth, each girdle below the surface | the stone's top above its girdle's centre, so its table is level with the surface | 0 to 5 mm | The project's choice: pavé stones are set flush |
| Bead | across, `2 × (pitch / √3 − reach + 0.05 × stone)`, where `pitch` is a stone and a gap and `reach` half a stone | 0.2 to 2 mm | The project's choice: a bead at the middle of three stones reaches a twentieth of a stone over each girdle |

A 1 mm round at a 0.15 mm gap takes 0.43 mm beads.

### Where the stones go

The centres are packed hexagonally, the densest packing of equal
circles: each a pitch (a stone and a gap) from its neighbours, in rows a
pitch × √3/2 apart, every other row moved along by half a pitch. Every
centre lies inside the region, at least the margin and half a stone from
its edge. Of the lattice's positions in the plane, the one that takes
the most stones wins, and of those that take as many, the one whose
stones' middle is nearest the middle of the region; 16 by 16 positions
across a pitch and two rows are tried. The region may be any closed
outline, not only a convex one: a stone never sits over a notch.

### Metal too thin to make

Seats that all but meet leave a fin between them, and so does a seat that
all but reaches a side of the piece. `pave` and `cut gems` cut them, and
say so in the log where the metal is thinner than 0.025 mm
(`geometry::kLeastMetal`, `thinnest_metal`), with how far the stones need to
move at least. Only walls count, whose two sides face each other: not the
edges where two seats run into each other or one opens a side, nor two
points of stones that all but touch.

| Value | Default | Source |
|---|---|---|
| Least metal beside a seat | 0.025 mm | One layer of a castable resin printed at its finest, 25 µm (Formlabs, "Using True Cast Resin", https://formlabs.com/support/Using-True-Cast-Resin/): the project's choice of what cannot be made at all |

It is not what a caster asks for: the same guide recommends walls of 0.5 mm.
Held to that, every pavé at the usual gap of 0.15 mm would be told off.

That gap leaves about 0.05 mm on a flat face. On a narrow or a small ring the
stones lean towards each other and their seats draw nearer the deeper they
go, down to the bottom of their holes: 1 mm rounds at that gap on a
comfort-fit shank 3 mm wide leave less than 0.025 mm. For the same reason
moving them by what the log says can leave them still short, and it says "at
least".

### Where the beads go

Every three stones that are each other's neighbours take a bead at their
centroid, a pitch over √3 from each. At the edge of the stones, a pair of
neighbours with no third stone on one side takes a bead there all the
same, where a third stone's centroid would be: as far from the two as an
inner bead is from its three, so every bead holds its stones alike.

### On the surface

`pave <cut> <size> <gap> [material]` takes the solid first, then the
region's curve, and casts each place along the curve's plane's normal,
from beyond the solid on the curve's side, onto the first face it meets:
each stone sits there on the surface's normal, its table flush; a place
that misses the solid is dropped. Its girdle's length runs along the
plane's x, as `plane_outline` gives it.

Set on a convex surface and sunk, neighbouring stones draw nearer than
they were laid out: on a 10 mm cylinder, 1 mm rounds laid out 0.15 mm
apart come 0.134 mm apart. The layout is then laid out wider by what the
nearest two fell short, up to eight times, until every girdle keeps the
gap within 5 µm (the 1 mm rounds keep it laid out 0.167 mm apart). If no
try keeps it, the try that keeps the most stones once those too near a
stone kept before them are dropped is taken, and the log counts them as
dropped.

Each seat is the standard cutter of `cut gems`, its walls 0.05 mm wider
than the girdle: stones less than 0.1 mm apart have seats that run into
each other. The kernel can lose a seat of such a group and call the metal
left valid, so every seat is looked at once it is cut, down its stone's
axis, and the seats are cut another way until all are open
(`geometry::cut_seats`, ADR034). A few groups of stones this close may be
refused all the same, with the advice to set them further apart. The beads
are united with the metal after the seats are cut, so that each bead
reaches over the girdles it holds, and looked at likewise. A bead's poles
are turned 45° off the surface's
normal: with them on the normal, the curve a ball meets the surface on
runs along its own equator, and twelve such beads on a 10 mm cylinder
came out of the union invalid or in pieces.
