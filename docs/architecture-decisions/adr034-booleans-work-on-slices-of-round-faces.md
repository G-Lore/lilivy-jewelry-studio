# ADR034: Booleans work on slices of round faces, and seats are checked

- Status: Accepted
- Date: 2026-12-31
- Issue: #221

## Context

A pavé on an ordinary ring failed with a message of the kernel's, or was
set with metal missing or added and nothing said. Counted point by point,
with no kernel, a ring 5 mm by 2 mm with seven 1 mm stones should lose 3.43
mm³ to its seats less its beads; the kernel's result lost 2.94, and called
itself valid.

OpenCASCADE 8.0.1 looks for the curve two faces meet along at steps that
are a share of each face, and starts from the edges that cross it. Three
things of ours made that go wrong:

- **A face that runs all the way round a ring.** Beside it a bead is
  small, and what the two meet along is missed, or found in part. Which
  beads are lost changes with where the ball's own seam lies.
- **Walls with one edge in the whole turn.** Two seats that run into each
  other by a hair meet where neither wall has an edge, and one or both are
  not cut.
- **The modeling tolerance as the kernel's fuzzy value** (ADR014). A
  micrometre joins solids a hair apart, but a bead that meets the rim of a
  seat has edges the kernel then takes for one.

Cut into slices of 10°, 30° or 60°, and its solids meeting exactly, a ring
gave the same volume within 0.0003 mm³ wherever the balls' seams lay.

## Decision

We will give the kernel slices of every face that turns about an axis: a
quarter turn at most, or 30° for a face more than ten times wider than the
smallest solid in the operation. A ball's face not so wide stays whole. The
slices are cut on a copy, inside `geometry` (`slices.hpp`), and joined back
into the faces a person would draw, with the kernel's own joining of faces
after ours. The slices of a face with holes may come out invalid; most
booleans take them all the same, and one that fails on such slices is made
again of the solids as they are.

We will let a caller ask for solids to meet exactly (`Contact::Exact`),
with no fuzzy value, where they are made to run well into each other. The
modeling tolerance stays the default: a person's two boxes a hair apart are
still one box.

We will not take the kernel's word that seats came out. `cut_seats` looks
down the axis of every stone, and cuts the seats again another way, one
after another at the last, until each is open; a pavé looks at its beads.
What never comes out is refused, saying what to change. Seats are cut
exactly first: of 40 pairs of stones on a ring, the exact cut was right in
all, and one within the tolerance failed or was plainly wrong in 11, not
always where looking could tell.

Rejected:

- **Turning or slicing the beads** in place of the ring: the failures moved
  to other beads.
- **Uniting the beads again within the tolerance** when the exact union
  fails: where the exact one failed, so did this, together and one after
  another, and elsewhere it lost a whole ring.
- **Keeping a solid whole when its slices are not valid**: three pavés that
  come out right on such slices then failed.
- **A smaller fuzzy value for every boolean**: 0.00001 mm mends most
  beads, and gives up what ADR014 has the tolerance for.
- **Leaving the slices joined by the kernel alone**
  (`ShapeUpgrade_UnifySameDomain`): of 29 pavés it left one ring in slices,
  and it moves a hole on a torus a turn away from its face, which we put
  back.
- **Joining the pieces of a curve cut into a face**, where a slice ended:
  the kernel can, and then loses a bead that meets it.

## Consequences

- `union`, `difference`, `intersection`, `cut gems`, heads and halos go
  through the same code, and gain the same.
- A hole's rim can be in more pieces than before, an edge for each slice it
  crosses.
- A boolean works on more faces: a pavé of seven stones takes about half as
  long again (15 s for 10 in a debug build). A group of seats that run into
  each other can be cut up to four ways, two of them a boolean for each seat,
  and a boolean that fails on slices that are not sound is made twice.
- Metal thinner than the modeling tolerance between two seats, or between a
  seat and a side, stays where a cut within the tolerance would have taken it.
  `cut gems` and `pave` tell of it, and of any too thin to make
  ([settings.md](../settings.md), #222).
- Stones less than 0.1 mm apart may still be refused: the kernel's answer
  depends on the group. Of 110 groups of two and three on a ring, 8 were,
  four of which came out with a seat half cut when only the middle of each
  stone was looked at.
- A new version of the kernel may need none of this. The tests in
  `slices_test.cpp`, `boolean_test.cpp` and `cutter_test.cpp` say what to
  try without it.
