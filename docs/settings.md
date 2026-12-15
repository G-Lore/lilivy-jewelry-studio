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
none shared volume with it (the 1.5 mm cushion has no solid to check,
#127); the tests keep a 1.5 mm round, a 6 mm pear and a 6 mm baguette,
which Valgrind can afford.
