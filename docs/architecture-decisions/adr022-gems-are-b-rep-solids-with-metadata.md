# ADR022: Gems are B-rep solids carrying their gem as a role, made only from it

- Status: Accepted
- Date: 2026-12-12

## Context

A gem of the library (ROADMAP M3) is two things at once: a solid the
jeweller sees, cuts seats with and exports, and a stone with a cut, a
size, a material, proportions and a place, from which its carat weight
follows and which the settings of Track B (heads, prongs, halos, pavé)
will read. The application models by direct editing, with no feature
history (ADR013): an object is a shape, and every command makes a new
shape from old ones.

Two questions follow. Where does the stone live, and what keeps it true
to the shape? The options considered:

- **A gem object kind of its own**, beside shapes, regenerated from its
  parameters whenever it changes. Every view, pick, snap, export and file
  path would need a second branch for it. (The solid of the chosen design
  is also made again from its gem, but only when the gem is placed, and
  it stays an ordinary shape for every other path.)
- **A plain solid with no metadata**, its gem forgotten once made. The
  carat, the material and the frame a setting needs would be lost, and
  could only be guessed back from the faces.
- **A solid that carries its gem as its role** (`core::ObjectRole`, which
  already says whether a solid is metal and of which alloy). The shape is
  an ordinary object for every path that draws, picks or exports it; the
  role is what makes it a stone.

The third leaves one danger: a shape and its role that disagree. A gem
whose frame stayed behind after a move, or whose solid a boolean had
reshaped, would report a carat and a place it no longer has.

## Decision

We will make a gem a B-rep solid whose role is the `core::Gem` it was
made from, and keep the two in step on the edit path itself, so that no
command can part them:

- **A gem enters a model through `Edit::add_gem`**, which makes the
  solid from the gem (`geometry::make_gem`). `Edit::add_object` takes a
  body role (`core::BodyRole`), which holds no gem, so no caller can pair
  a gem with a shape of its own choosing. The one other way in is the
  document reader, which adds the solid and the gem a file holds after
  checking that they agree (below); it reaches the record through a
  detail class of the geometry library that no other code includes.
- **`Edit::replace_shape` refuses a gem** (`ModelError::GemShape`): a
  gem's shape is its cut's, and no fillet or chamfer result may take its
  place. The commands that reshape or recast a selection (union,
  difference, intersection, fillet, chamfer, metal) refuse one holding a
  gem before they compute anything, naming it. For fillet and chamfer
  the edit-level refusal is a backstop; for the booleans it is not one,
  because a boolean is a group that removes its operands and adds the
  result, and an edit record cannot tell that apart from a user deleting
  a stone and adding a solid. The booleans are guarded by their commands
  alone, and a new command that removes and adds must check for gems
  itself.
- **`Edit::set_metal` refuses a gem**: a gem is a stone, never metal or
  plain.
- **`Edit::transform_object` places the gem and makes its solid again**:
  the frame is moved and turned, and the size scaled, by the transform
  (`core::transformed`), and the solid is made from the placed gem by
  `make_gem`, in the same record and the same undo step. Moving the solid
  instead would part the two under a scale: a girdle has a floor of
  0.02 mm that a scaled solid does not keep. A scale that would take the
  stone out of 0.5 to 30 mm is refused.
- **The solid is only ever made from its gem**, by `add_gem` and by
  `transform_object`; nothing else makes or changes it, so it is always
  the solid `make_gem` makes of the role, which `geometry::is_solid_of`
  checks: its corners are the facets', one for one, and it encloses
  their volume. A document file keeps the solid and the gem both (format
  version 3, ADR021); on reading, the gem is made again by
  `core::Gem::make`, and a solid that is not its solid refuses the file,
  so that an edited file cannot carry a false carat or a gem away from
  its stone. The solid read is the file's, checked, not made again, but
  for one of an earlier layout of the facets in a file older than version 4
  (ADR021).
- **Cutters (A9) are plain solids with no link to their gem**: a link is
  a feature history by another name (ADR013).

## Consequences

- Every path that handles shapes handles gems unchanged: views, picking,
  snaps, the gumball, STEP and STL export, the native file's shape table.
- The carat in Properties is the gem's, worked out from its facets in
  core, with no kernel call.
- Reshaping a stone means deleting it and adding another: there is no
  "edit gem" yet. A later command that changes a gem's size or
  proportions will be a new `add_gem` in a group with the removal, not a
  `replace_shape`.
- A role is now more than a tag: one alternative of it holds a place, and
  any new edit that moves shapes must go through `transform_object` or
  carry the role itself. The edit records enforce it for the ones that
  exist today; a new record must keep the rule by hand, and so must a new
  command built from removals and additions (see the booleans above).
- `core::Gem` compares with an exact `==`, value for value, because an
  object's role does. It says whether two gems are one stone, not whether
  two computed gems are near.
