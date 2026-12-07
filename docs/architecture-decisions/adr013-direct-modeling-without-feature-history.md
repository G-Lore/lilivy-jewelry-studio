# ADR013: Direct modeling without feature history

- Status: Accepted
- Date: 2026-12-06

## Context

The modeling core (ROADMAP M2) adds the operations that change shapes:
sweeps, booleans, fillets and chamfers, transforms. Each takes objects, and
some take parts of a shape (the edges a fillet rounds), from the selection.
How those operations relate to the shapes they made decides most of what
follows: what a document stores, what undo means, and how a command names
an edge.

CAD tools take one of two shapes here:

- **A feature tree** (parametric history): the document stores the
  operations and their parameters, and the shapes are recomputed from them.
  Editing a fillet's radius replays everything after it. Every operation
  must then name its inputs in a way that survives the replay: "this edge"
  has to mean the same edge after an earlier step changed the shape. That is
  the topological naming problem; FreeCAD has worked on it for over a
  decade, and a wrong answer silently moves a fillet to another edge.
- **Direct modeling**: the document stores shapes. An operation reads its
  input shapes and makes a new one; what it was made from is not kept. The
  jewelry CAD this project measures itself against (Rhino, and the plug-ins
  built on it) works this way, and its users expect to.

## Decision

We will model directly, with no feature history:

- **Shapes are edited, not regenerated.** An operation is a function from
  shapes to a shape (`std::expected<Shape, GeometryError>`), and its result
  becomes an object of the document, or replaces one, through an `Edit`.
- **Sub-shape ids are valid only for one shape value.** An edge id
  (`EdgeId`, when fillets land) is the index of the edge in that shape's
  `core::Wireframe`, as the kernel's edge map numbers it. Any change to the
  shape (a new revision of the object) may renumber every edge; nothing
  stores an edge id past the command that picked it.
- **Operations that combine objects consume their inputs.** A boolean
  removes the objects it took and adds its result, all in one `Edit::group`,
  so that one undo brings the inputs back.
- **Undo is the only history.** `core::UndoStack` holds the edits; the way
  back to an earlier shape is to undo to it. The selection is not part of
  that history.

We reject a feature tree: it needs persistent topological naming before the
first fillet can be trusted, it makes every edit a replay of everything
after it, and it is not what the users of jewelry CAD work with. A hybrid
(history on some objects, as Rhino's record history) is not ruled out for
later, but would be its own decision, layered on this one.

## Consequences

- An operation needs no record of how its inputs were made, so the geometry
  layer's operations stay plain functions, testable one by one.
- Changing a fillet's radius after the fact means undoing it, or filleting
  again; parameters are not editable after the operation. This is the
  accepted cost.
- Commands take their input objects from the selection, in pick order
  (ARCHITECTURE.md), and their sub-shapes by index of the shape as it is when
  they run.
- A combining operation is several edits as one (`Edit::group`): a rejected
  part rejects the whole, and undo takes back the whole.
- No milestone may add a stored feature tree or persistent sub-shape naming
  without a new ADR superseding this one.
