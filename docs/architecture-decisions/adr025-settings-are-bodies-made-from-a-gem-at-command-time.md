# ADR025: Settings are bodies made from a gem at command time

- Status: Accepted
- Date: 2026-12-15

## Context

Track B of ROADMAP rung M3 adds the metal that holds stones: prong heads
first, then halos and pavé. Each is made from a gem's numbers: its cut,
size, girdle outline and frame (ADR022). The application models by direct
editing, with no feature history (ADR013): an object is a shape and a
role, and a command makes new shapes from old ones.

What a setting is once made decides much else: whether the document
format changes, whether moving a gem moves its prongs, and what a union
with the shank does to it. The options considered:

- **A `Head` (or `Setting`) role that keeps its gem and its numbers**, so
  that the head could be edited or made again when its gem moves. Every
  edit that touches a gem or a head would have to keep the two in step,
  as ADR022 does for a gem and its own solid, across moves, booleans,
  undo and files; the `.lilivy` format would need a version 4 for the
  role; and a head united into a shank would have to give up the role,
  or the union refuse it.
- **A plain body, made once from the gem when the command runs**, with
  no role and no link: an ordinary solid for every other command.

## Decision

We will make a setting a plain solid (`core::Plain` body role), made from
its gem when the command runs, with no link back to the gem:

- **`head`** makes, for each selected gem, its prongs and gallery rail
  fused into one solid (`geometry::make_head`), from the gem's standard
  numbers or those typed (`core::ProngSpec`, `docs/settings.md`), named
  "Head — <the gem's name>".
- **Every setting goes on the Settings layer** (`ui::kSettingsLayer`),
  made in the same undo step as the first setting on it when the
  document has none, as gems go on the Gems layer and cutters on the
  Cutters layer.
- **A setting becomes metal as any body does:** united with a metal shank
  (the union takes the metal's name, layer and role, `core::united_role`)
  or given an alloy with `metal`.
- **A moved gem leaves its setting where it was**, as it leaves its
  cutter (ADR013). The jeweller moves both, or makes the setting again.

We reject the editable `Head` role: it would make every gem edit a
setting edit too, bump the file format, and conflict with uniting a head
into its shank, the step every head ends in, for an editing feature no
milestone of the track asks for. The CONTRACT of track `m3b-settings`
lists it under "never produced", with any link from a setting to its gem.

## Consequences

- No format change: a document with heads is a document of plain solids,
  read by every version that reads format 3.
- Booleans, transforms, export and print treat settings like any solid;
  nothing in those paths knows what a head is.
- A setting cannot be edited after it is made: a different count or wire
  means undo, or delete, and make it again. That is the price of the
  rejected role, and the one a feature-history design would avoid.
- Halos and pavé (later milestones of the track) follow the same rule:
  bodies on the Settings layer, made from gems at command time.
