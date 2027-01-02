# Progress & milestones

> **The single source of truth for "how far along is X".** Updated at every
> milestone, in the same change as the work. No other document may carry
> percentages, test counts, LOC or status dates — they link here instead.
>
> Snapshot: **2026-12-28** — The interface is dressed for a first release:
> five colour themes, a window frame of its own, and five languages, error
> messages among them. Before that came M5, the render studio: pictures of
> the design made with Blender, one at a time or in unattended batches;
> M4, interchange: Rhino `.3dm` files read and written,
> imported meshes checked and united where they overlap, and overlapping
> parts united for printing when asked; M3, the jewelry tools; and M2, the
> modeling core: designs in files, metals, the gem library set on
> surfaces, cutters, ring shanks, STL ready for printing, and settings
> (heads and prongs, gems along a curve, halos, pavé) made on one worker
> thread without freezing the window.
> OpenCASCADE, Qt 6, KDDockWidgets and Manifold (which checks an imported
> mesh's shells and unites those that overlap, so that the mesh is built
> with no sewing) come from vcpkg on Linux and Windows,
> openNURBS (which reads and writes Rhino `.3dm` files) from an
> overlay port of our own,
> and every gate (Valgrind, ASan + UBSan, MSVC ASan, clang-tidy, cppcheck)
> runs over the four layers, the `ui` tests headless. `lilivy` opens a
> main window with Layers, Properties and Command docks around four OpenGL
> viewports, Top, Front, Right and Perspective, which draw each object's
> faces and B-rep edges and read only the objects new to them or changed.
> The document holds objects on layers, which the Layers panel adds,
> renames, colours, hides, locks and removes; every change to it is one
> step of Edit > Undo and Redo. A click in a view selects an object (Shift
> adds, Ctrl removes, Esc clears), and the views highlight the selection.
> The Command dock, with history, Tab completion and errors marked at their
> column, makes curves (`line`, `polyline`, `circle`, `arc`, `curve`,
> `rectangle`) and solids (`box`, `sphere`, `cylinder`, `cone`, `torus`),
> checked against a modeling tolerance of one micrometre; sweeps the
> selected curves (`extrude`, `revolve`, `sweep one`, `sweep two`,
> `loft`); combines the selected solids (`union`, `difference`,
> `intersection`); and fillets or chamfers edges picked in the views. A
> command typed without its arguments asks for them, and a point is typed
> or clicked, snapped to the geometry (End, Mid, Centre, Near, Point, Quad)
> or on the view's construction plane. The selection moves, turns and
> scales by command or on a gumball drawn in every view. The File menu
> imports STEP, with names, layers and colours, STL and Rhino `.3dm`
> files as a job on the worker, and exports STEP, STL and, as a job,
> Rhino `.3dm`; the
> menu also keeps a design in a native `.lilivy` file (ADR021, M3's
> first steps): New, Open, Save and Save As, with a title that marks
> unsaved changes and a question before losing them. The application
> starts with an empty document. An object is plain or metal: `metal`
> casts the selection in one of twelve alloys, and Properties shows the
> alloy and the casting weight. A difference's result takes its target's
> role, a union's or an intersection's the metal of any input whatever
> the order (two alloys refused), and fillets, placement and the file
> keep it.
> `core` knows what a gem is: fourteen materials, the round brilliant's
> cited proportions, its facets as a planar polyhedron and its carat
> estimate (a 6.5 mm diamond is 1.0 ct), the oval, pear, marquise,
> cushion and heart laid out round their girdle outlines at cited
> ratios, the emerald, asscher, baguette and princess in steps along
> their girdles' sides, and round and oval cabochons as domes: the whole
> library of twelve cuts. The `gem` command, on its own
> Gems tab, sets these on the surfaces clicked, one per click,
> the table along the surface's normal, the girdle a depth below it and
> turned by an angle; each is a solid that keeps its gem: placing it moves both, the commands that would reshape it or make
> it metal refuse it, Properties shows its cut and carat, and the file
> keeps it (ADR022).
> `cutter` makes each selected gem's cutting solid, which holds the whole
> stone with a clearance round its girdle and under its pavilion and a
> hole below; `difference` then takes the seats out of the metal, or
> `cut gems` makes the cutters and takes the seats out in one step,
> keeping the gems and no cutter.
> `gems along` sets a row of stones along a curve on an object, a gap
> apart at their girdles, evened out round a closed curve, in one step.
> On a Settings tab, `head` makes a prong head for each selected gem:
> prongs round its girdle and a gallery rail below, one plain solid on a
> Settings layer, to unite with the shank (ADR025). `halo` sets a ring of
> round stones about one gem, a gap from it and from each other, and the
> frame that holds them: a prong shared by each two neighbours and a rail
> below, in one step.
> `pave` packs small stones over the region a flat closed curve outlines
> on a solid, their seats cut and beads of metal raised between them, in
> one step.
> On a Rings tab, `ring shank` makes a ring's band from its size, in
> US, UK, ISO or Japanese sizes, and one of six profiles: turned when the
> band is even, swept round the finger when it widens to the top;
> `ring rail` and `ring profile` give the curves for sweeps of one's own.
> File > Export for Printing writes the ring as an STL a printer or a
> casting house can use, meshed to 5 µm, checked closed, manifold and
> free of overlaps (or with overlapping parts united, when asked), with
> an optional shrinkage allowance, or says why
> not; it leaves the gems out and reports the metal's weight cast, and
> runs in the background like the other long operations.
> The shell has five colour themes, changed at once from the View menu,
> each one table of colour tokens, with icons of its own; the main
> window draws its own frame, the menus and the title in one bar. It is in
> English, Spanish, French and both Portugueses, by the system's language
> or by choice. Every command is also a button, on a ribbon and
> a Quick Commands dock, run through the command line (ADR019). The
> Gems, Rings and Settings buttons open a form in the Properties dock instead
> of asking for each value there, and it says what to select (ADR033). A tab bar
> under the views and five `view` commands choose the layout, each view has
> a title menu, the Properties dock reads the selection and moves it between
> layers, and a Recent dock runs the last commands again. The views draw a
> construction grid, and the status bar switches Osnap, the gumball, Grid
> Snap (0.1 to 1 mm) and Ortho, beside the cursor's coordinates and the
> current layer.
> The `render` command and the Render dock make a picture of the design with
> Blender 5.3 or newer, installed by the user and run as a separate program
> (ADR028), while the design can go on being edited; the picture is saved as
> PNG and its scene as `.blend`. The `batch` and `turntable` commands, and
> the dock's Batch part, write many pictures to a folder unattended: views
> by metals, or all the way round the design.
> Next: M6, a first release (the open bugs, the checks still to be made by
> hand, and packages for Windows and Linux). Among those checks are a real
> `.3dm` file imported in the application, and an exported one opened in
> Rhino (#167); the window's frame on Windows and on a Linux desktop (#203,
> #206); French and both Portugueses, which no native speaker has read
> (#211); and the owner's look at the themes and at the latest Spanish
> (#214).

## How to read this

Each component has a **committed scope** — the capability checklist below,
drawn from decisions that have actually been made (a scaffold is listed but
excluded from the denominator until its first milestone lands). `%` = completed
checklist weight, not a feeling.

Stages: **Scaffold** (compiles, specified, no implementation) · **In build**
(active milestone work) · **Feature-complete** (committed scope implemented) ·
**Hardened** (+ adversarial/fuzz/differential coverage) · **Mature** (hardened,
and stable in real use).

## Dashboard

| Component | Stage | % | Tests | Notes |
|---|---|---|---|---|
| core | In build | 71% | 377 | Ring sizes in four scales, shank profiles, the mesh (welded, its closure counted, for printing) and wireframe types, the viewport camera, picking (with the hit's point and normal) and snapping, grid snapping, ortho and the construction grid's lines, layers, the undo stack and its saved mark, similarity transforms and the gumball's handles, the command-line parser (lengths, points, counts, angles, numbers), metal alloys with their casting weight, and gem materials, the gem frame (also on a surface), and all twelve library cuts' outlines, facets (a cabochon's dome), carat estimates and cutters (a profile to turn, or sections to rule) done; prong heads' numbers and placements, stones spaced in a row along a line, and a halo's stones, shared prongs and rail round any cut, and a pavé's stones and beads laid out in its region's plane, done |
| geometry | In build | 65% | 505 | OpenCASCADE through vcpkg, and openNURBS through an overlay port (ADR026); a box, the curved solids and six curves, checked against the modeling tolerance, a curve sampled evenly by length, and a flat closed curve read as an outline in its plane; extrude, revolve, one- and two-rail sweeps and loft; union, difference and intersection of solids, stoppable through an interrupt that also reports progress, as is the print export; a deep copy sharing nothing, what a worker thread is handed (ADR024); fillets and chamfers of picked edges; volumes, tessellation, and edges and snap points for display; a shape moved, turned or scaled; the document model and its undoable edits, grouped or one by one, and each object's role (plain, metal or a gem); every library cut as a solid that keeps its gem, a cabochon's dome a sphere stretched for an oval (ADR022); a cutter for every cut, turned or of flat faces, a plain solid with no link to its gem; a prong head for every cut, its prongs and gallery rail fused into one plain solid (ADR025), and a halo's frame, its shared prongs and rail, likewise, and a pavé's bead; a ring's rail and shank, turned, or swept round the rail to a taper; the exact point and normal of a shape near a click; STEP and STL import and export, Rhino `.3dm` export (one brep or curve per object, checked by openNURBS: ADR026) and import (blocks flattened under caps, read as untrusted: ADR026), an imported mesh built without sewing, its triangles turned to face one way and its closed shells checked and united with Manifold (ADR027), and STL for printing (solids only, closed, manifold and apart, pairs apart told by their distance, or overlapping ones united on the mesh when asked, with a shrinkage allowance); the native `.lilivy` document file, read as untrusted (ADR021) |
| ui | In build | 85% | 459 | The main window with its docks, its own frame on Windows and Linux, the view tabs and title menus, the Properties and Recent docks, a construction grid and a status bar of modeling aids, five colour themes switched live, one token table each, with our own icons, five languages, every command a button on the ribbon and Quick Commands, Qt object ownership, the four viewports, the Layers panel, undo, the command line and selection; curves and solids from typed commands, and sweeps, booleans, fillets and chamfers of the selected objects; points typed or clicked, snapped to the geometry or on the view's plane, with an Osnap row; the selection moved, rotated and scaled, typed or dragged on a gumball; STEP, STL and Rhino `.3dm` import, STEP, STL and Rhino `.3dm` export, and New, Open, Save and Save As of `.lilivy` designs, from the File menu; the `metal` command, and the alloy and casting weight in Properties; the `gem` command on a Gems tab, setting stones on clicked surfaces, and a gem's cut and carat in Properties; the `cutter` command, a cutting solid for each selected gem on a Cutters layer, and `cut gems`, the seats of the selected gems cut in the metal picked first in one step, and `gems along`, a row of gems along a curve on an object; the `ring rail`, `ring profile` and `ring shank` commands on a Rings tab; a form in the Properties dock from each button of the Gems, Rings and Settings tabs, with what it needs selected picked by clicks; the `head` command on a Settings tab, a prong head for each selected gem on a Settings layer, `halo`, a ring of stones and its frame about one gem, and `pave`, stones, seats and beads over a region of a solid; File > Export for Printing, reporting the metal's weight cast and uniting overlapping parts when asked; booleans, cutters, heads, rows of gems, halos, pavés, imports, Rhino exports and the print export run on one worker thread, the document busy meanwhile, with progress and Cancel in the status bar; Blender found, or located, and run on the design by the `render` command, with a Render dock for its settings, its progress and its picture, and batches of pictures written to a folder by `batch` and `turntable`; the other modeling tools to come |
| render | Feature-complete | 100% | 54 | The optics of metals and gems: each gem's Abbe number from its dispersion, a linear colour for each alloy, absorption by depth, with their sources ([rendering.md](rendering.md)). The scene: checked meshes, shots framed as the viewports are, three lighting rigs that follow the design's size, a floor or none, two finishes and three qualities, written for Blender, and the script that renders them there (ADR028). The fine meshes it takes come from `geometry` (`render_mesh`). The run of Blender (`RenderRun`), the `render`, `batch` and `turntable` commands and the Render dock are in `ui` |

## Capabilities

### core

- [x] Strong length type (`Millimetres`)
- [x] US ring sizes: from number, from inner diameter, diameter and circumference
- [x] Triangle mesh value type (`Mesh`), the form a shape's faces take for
      display, with its bounding box and its face borders; and the wireframe
      (`Wireframe`) its edges take
- [x] Mesh checks for printing: `weld` (positions within a tolerance
      joined, by distance), `mesh_closure` (open and non-manifold edges)
      and the enclosed `volume`
- [x] Viewport camera (`Camera`): the four standard views, orbit, pan, zoom and
      fit, with the vector and matrix arithmetic they need
- [x] Layers (`LayerTable`): add, rename, remove, colour, show/hide, lock and
      the current layer, each rejection its own error
- [x] Undo stack (`UndoStack`), generic over its edit records
- [x] Picking: the ray through a point of a view (`Camera::ray_at`), its
      nearest hit on a mesh (`pick_mesh`; `pick_mesh_hit` with its point,
      triangle and interpolated normal), and the distance on the screen to
      an edge (`screen_distance`)
- [x] Snapping: each view's construction plane (`plane_for`) and where a
      click's ray meets it (`intersect`), and the object snap nearest the
      cursor (`find_snap`: End, Mid, Centre, Near, Point, Quad, ties to the
      kind ranked first)
- [x] Grid and ortho: four grid steps (`GridStep`, 0.1 to 1 mm, never a
      free length), a point rounded to the step in a plane
      (`snap_to_grid`), a point kept on the nearer axis line through a base
      point (`ortho`), and the lines of a 200 mm construction grid, 1 mm
      minor and 10 mm major, with its axes (`grid_lines`)
- [x] Similarity transforms (`Transform`): translation, rotation about an
      axis, uniform scale about a point and their composition, in double
      precision, each factory refusing what is not finite, no axis or a
      factor not above 0
- [x] Gumball arithmetic (`gumball.hpp`): its arrows, rings and scale
      squares at a constant size in pixels, the handle under the cursor,
      and the transform a drag of each makes
- [x] Command-line parser (`CommandRegistry`): tokens with their columns,
      lengths in mm, points (`x,y,z`), counts, angles in degrees and plain
      numbers, optional trailing arguments, a trailing run of points,
      commands matched by unique prefix; a line that stops short of its
      arguments (`parse_leading`), and one argument at a time
      (`parse_argument`), for the prompts that ask for the rest
- [x] Other ring-size scales: `RingSize`, the inner circumference, made
      from and read as US, UK/AU (BS 6820), ISO 8653 and Japanese sizes,
      the nearest size of each, and `parse_ring_size` of a scale and a
      value, every scale's table cited
- [x] Shank profiles (`ProfileKind`): half round, comfort fit, flat, flat
      comfort, knife edge and court, each a closed outline of lines and
      arcs (`profile_outline`), its inside on v = 0, the same segments at
      every size
- [x] Gem cuts with standard proportions and carat-weight estimate:
      all twelve library cuts in three families (`CutFamily`). Fourteen gem materials (`GemMaterial`)
      with specific gravity, refractive index and dispersion, cited; the
      gem's `Frame`, and its frame on a surface (`Frame::on_surface`); the twelve library cuts declared (`Cut`), sizes
      parsed from `6.5` or `7x5`, cited standard proportions; the round
      brilliant's 57 facets and 64 girdle facets as a planar `Polyhedron`,
      built by clipping planes, its volume and carat estimate; the oval,
      pear, marquise, cushion and heart at cited standard ratios, each
      with a maximum, their girdle outlines (`girdle_outline`) and the
      round's facets laid round them, the heart joined from two convex
      halves; the emerald, asscher, baguette and princess at cited ratios
      and proportions, in planar steps parallel to their girdles' sides,
      the princess's inner pavilion steps chevrons; the round and oval
      cabochons as spherical-cap domes (`dome`), their volume the cap's
      ([gems.md](gems.md))
- [x] Metal alloys with density and casting weight: twelve casting alloys
      (`Alloy`: 24k to 10k gold, sterling, platinum and palladium 950),
      each with its fineness and a density whose source the table cites;
      `casting_weight` of a volume, `parse_alloy` of a key; object roles
      (`ObjectRole`, `BodyRole`: plain or metal)
- [x] Prong heads' numbers (`setting.hpp`, ADR025): `ProngSpec`, valid by
      construction (3 to 12 prongs, 0.5 to 2 mm wire, a height and a
      depth), its standard by the stone's cut and width with cited
      sources ([settings.md](settings.md)); where each prong goes, by
      cut (evenly about a round stone, one on each point and corner,
      the rest by length along the girdle), a wire's radius off the
      girdle (a cabochon's a chord's bulge more); a wire typed in place
      of the standard's, the tip and the feet following it; the
      gallery's line round the prongs
- [x] Stones in a row (`spacing.hpp`): `space_along`, centres on a
      polyline a stone and a gap apart as chords, as many as fit from an
      open line's start, or the most that fit round a loop with the gaps
      evened out, each with the line's direction; `girdle_gap`, the least
      distance between two placed gems' girdles
- [x] Halos' numbers (`setting.hpp`): `HaloSpec`, valid by construction
      (stones 0.5 to 5 mm, gaps 0 to 2 mm, a depth), the owner's gap
      as its standard ([settings.md](settings.md)); the line the stones'
      centres follow round any cut, the girdle moved out by a stone's
      reach and the gap, a heart's cleft cut back where its sides cross;
      the stones spaced round it as a closed row, a prong between each
      two neighbours all but touching both, and a rail below them through the
      prongs
- [x] Pavé (`pave.hpp`): `PaveSpec`, valid by construction (a stone's
      circle 0.5 to 5·√2 mm, gaps 0 to 2 mm, a margin, beads 0.2 to 2 mm,
      a depth), its standard from a stone 0.5 to 5 mm long
      ([settings.md](settings.md)); the stones
      packed hexagonally in a closed outline, the margin kept from its
      edge; a bead at the middle of each three neighbours and beside each
      pair at the edge; the girdles of stones set on a surface measured,
      and the crowded ones dropped

### geometry

- [x] Kernel boundary: `Shape` hides the OpenCASCADE shape, and kernel
      exceptions become `GeometryError` values
- [x] Box, and the volume of a shape
- [x] Tessellation into `core::Mesh`, with face placement and orientation applied,
      and display (`display`): the mesh with the shape's B-rep edges, one
      polyline per edge, indexed as the kernel numbers them, and the points
      a click snaps to (ends, middles, circle centres and quadrants)
- [x] Render meshes (`render_mesh.hpp`): each normal that of the true
      surface, turned outward, and a cone's axis at its apex; 5 µm and 10
      degrees by default, 1 degree at least; made on a copy, stoppable,
      under a triangle cap
- [x] Document model: objects with ids, on layers, edited through undo, and
      several edits as one undo step (`Edit::group`), rejected whole, and
      a new shape for an object in place (`Edit::replace_shape`)
- [x] Curves: line, polyline, circle, arc, interpolated curve, rectangle;
      a curve sampled as points evenly spaced by length (`sample_curve`)
- [x] Curved solids: sphere, cylinder, cone, torus; inputs checked against a
      one-micrometre modeling tolerance, which also floors the display
      deflection (ADR014)
- [x] Sweeps: extrude, revolve, a sweep along one rail, a two-rail sweep
      that turns and scales its profile to the second rail, and loft
- [x] Rings (`ring.hpp`): the rail, the circle of a ring size's inside
      about the finger (world Y); a profile outline as a closed wire in a
      frame; and the solid shank, the profile turned when bottom and top
      are the same, else swept round the rail through the bottom, the
      sides and the top (`sweep1`)
- [x] Booleans: union, difference and intersection of solids, single-threaded,
      touching within the modeling tolerance, or meeting exactly when
      asked, with coplanar faces merged; worked on slices of the round
      faces, joined back after (ADR034)
- [x] Stop and progress for long operations (`interrupt.hpp`): the booleans
      and the print export take an `Interrupt` and end `Cancelled` when
      stopped, from inside the kernel's run; `isolated` copies a shape with
      its geometry, sharing nothing, for another thread (ADR024)
- [x] Fillets and chamfers: constant-radius fillets and equal-distance
      chamfers of a solid's edges, named by their index in its display
      edges (ADR013)
- [x] STEP and STL import and export: STEP through an XCAF document, with
      names, layers and colours, every name read cleaned and a file read
      only up to 256 MiB (#44); STL written
      from the display triangulation,
      and read as a polyhedral B-rep, up to 50,000 triangles (ADR016)
- [x] Mesh import (`mesh_import.hpp`, ADR027): welded, each closed shell
      checked by Manifold, overlapping ones united and inward ones made
      cavities, the topology built directly with no sewing (#41); a mesh
      that does not close sewn, up to 50,000 triangles; STL goes through it
- [x] STL for printing (`print.hpp`): solids only, overlapping ones
      refused, two solids whose least distance is past the tolerance
      needing no boolean to tell, each meshed on a copy at the print
      deflection (5 µm), welded and checked closed and manifold before anything is written,
      under a triangle cap; a shrinkage allowance scales the file about its
      centre, and the header says `units=mm` and the scale; on request
      (`unite_overlaps`), overlapping solids are united on the mesh with
      Manifold instead, each union checked closed (ADR027, amended); a stop
      is seen at every place the export looks for one (#122)
- [x] Transforms: a shape moved, turned or scaled by a `core::Transform`,
      its geometry copied, checked valid and within reach
- [x] Native format: a design saved as one `.lilivy` file (layers with
      colour, visibility and lock, the current layer, objects) and read
      back with no history, marked clean; the reader caps sizes and counts,
      reads the manifest through SAX, checks each shape as a STEP part, and
      has a golden file per version and a fuzz target (ADR021); a crafted
      shape blob can still crash it inside the kernel (#86)
- [x] Object roles: each object is plain or metal of an alloy
      (`Object::role`, not geometry, so its revision stays), set by
      `Edit::set_metal` (undoable, refused on a locked layer), taken by an
      addition, kept by a new shape, and placed with the shape by
      `Edit::transform_object`; format version 2 keeps it, and version 1
      files read as plain
- [x] Gems as objects (ADR022): a faceted gem's facets made a closed
      solid with no sewing (`make_gem`), a cabochon the kernel's sphere
      cut at its base and stretched for an oval, added by `Edit::add_gem` with the
      `core::Gem` as its role, placed with its frame by
      `Edit::transform_object`, its solid made again from the placed gem (a
      scale out of 0.5 to 30 mm refused), and
      refused by `Edit::replace_shape` and `Edit::set_metal`; format
      version 3 keeps the gem beside its solid and refuses a file whose
      solid and gem disagree; version 4 makes the gems of older files again
      when their facets have been laid anew since
- [x] Surface points: the nearest point of a shape's faces to a point and
      the normal there (`surface_frame`), outward on a solid, toward the
      eye on an open surface, on an edge the face toward the eye, at a
      seam or a pole the face's own
- [x] Prong heads (`setting.hpp`): a prong as one solid of revolution,
      its tip a half ball or flat; a gallery rail, a torus for a round
      stone, else a tube about a curve fitted round the gallery's line;
      the head, prongs and rail fused into one plain solid, stoppable
- [x] Halo frames (`setting.hpp`): a halo's shared prongs and its rail
      below the stones fused into one plain solid, stoppable; refused
      where no ring of 3 stones fits
- [x] Pavé (`curves.hpp`, `setting.hpp`, `shape.hpp`): a flat closed
      curve read as an outline in its own plane (`plane_outline`); a bead,
      a ball centred on the surface, its poles off the normal so that the
      kernel's union takes it (`make_bead`); how many solids a shape holds
      (`solid_count`), and which points lie inside them (`points_inside`)
- [x] Seats of several stones (`cutter.hpp`): `cut_seats` cuts them, looks
      down the axis of each (`make_seat`), and cuts them another way until all
      are open, or refuses, saying that the stones stand too close (ADR034)
- [x] Metal too thin to make (`thin_metal.hpp`): `thinnest_metal` tells the
      thinnest that seats leave between them or at a side of the metal
- [x] openNURBS (ADR026): the static library through an overlay vcpkg
      port, built against vcpkg's zlib and libuuid, included only through
      `src/rhino_include.hpp`, started once per process; a `.3dm` archive
      written and read back in memory, and a truncated one refused
- [x] Rhino `.3dm` import (`rhino.hpp`, ADR026): breps built face by face
      on their NURBS forms and sewn within the file's tolerance, solid
      where they close; extrusions, surfaces and SubDs through their B-rep
      forms, meshes through `shape_from_mesh`, curves as wires; block
      instances flattened, a cycle refused, the nesting (32), the
      placements (10,000) and the geometry they place (512 MiB) capped
      before anything is converted, and an instance whose map is not an
      invertible affine one left out; names and layer paths cleaned; an
      object that fails left out and named; a fuzz target seeded by a
      corpus openNURBS writes at test time
- [x] Rhino `.3dm` export (`rhino.hpp`, ADR026): an archive of version
      70 (Rhino 7) or 80 in millimetres; each shape with faces one brep on
      its NURBS form, its trims joined where the kernel lets them stop
      within a vertex's tolerance, and checked by openNURBS; a shape of
      edges its curves; layer paths, names and colours kept; a shape
      openNURBS refuses named, and nothing written; written beside the
      file and renamed over it, stoppable between objects

### render

- [x] Optics: the Abbe number of the fourteen gem materials, from the
      dispersion in `core`'s table; a linear colour for the twelve alloys;
      absorption by depth ([rendering.md](rendering.md))
- [x] The scene: camera, lights, meshes and materials written for Blender,
      and the script that reads them, checked by hand with Blender 5.3.1 on
      Linux and Windows ([rendering.md](rendering.md))
- [x] Fine meshes with the surface's own normals (`render_mesh`, in
      `geometry`)
- [x] Running Blender (`find_blender`, `RenderRun`, in `ui`): found, its
      version checked, run on a scene; progress, previews, stop, cancel, and
      each way it can fail told with its reason; tested with a stand-in, and
      by hand with Blender 5.3.1 on Linux and Windows
- [x] The `render` command and the Render dock (`RenderStudio`,
      `RenderPanel`, in `ui`): the design as its view shows it, hidden layers
      left out, plain solids in the design's metal; size, quality, lighting,
      backdrop, finish and view kept between runs; the document free while
      Blender works; saved as `.png` or `.blend`; Blender located and tested
- [x] Batches (`batch_pictures`, `RenderStudio::render_batch`, `BatchPanel`, in
      `ui`): views by metals, the design left alone, and a turntable, in one
      scene and one run of Blender; written as they are finished; a picture
      that fails told of and passed over; files already there asked about

### ui

- [x] Qt 6 and KDDockWidgets through vcpkg, and the `lilivy` executable
- [x] Main window with dockable Quick Commands, Recent, Layers, Properties
      and Command panels, and an action per panel in the View menu that closes it and reopens it in place
- [x] `make_child`: Qt parent ownership through one checked function
- [x] Headless ui tests under Valgrind and the sanitizers (Xvfb)
- [x] Viewports: four OpenGL 4.5 views with a camera, maximise and restore;
      state kept per object, reading only the objects new to a view or
      changed, and the shapes' B-rep edges drawn as lines
- [x] Layers panel, and Undo and Redo in the Edit menu
- [x] Command line: `box`, `undo`, `redo`, `layer new`, `layer current` and
      `zoom extents`, with history, Tab completion and errors at their column
- [x] Curve and solid commands: `line`, `polyline`, `circle`, `arc`, `curve`,
      `rectangle`, `sphere`, `cylinder`, `cone`, `torus`, from typed points
- [x] Selection: click to pick (Shift adds, Ctrl removes), Select All and
      Select None (Ctrl+A, Esc), highlighted in the views; `delete`, `select
      all` and `select none` commands
- [x] Sweep commands on the selected curves, in pick order: `extrude`,
      `revolve`, `sweep one`, `sweep two` and `loft`
- [x] Boolean commands on the selected solids, in pick order: `union`,
      `difference` and `intersection`, replacing them in one undo step
- [x] Long geometry on one worker thread (ADR024): the booleans and
      `cutter` run as jobs on isolated copies; while one runs, every
      command that changes the document is refused, Esc or Cancel stops
      it, and the status bar shows its progress
- [x] Fillet and chamfer commands: `fillet` and `chamfer` wait for edges of
      the selected solid, picked in the views, and round or bevel them in
      place in one undo step
- [x] Point input: a command typed without its arguments asks for each by
      name; a point is typed, or clicked in a view, snapped to the geometry
      (End, Mid, Centre, Near, Point, Quad, marked under the cursor first)
      or on the view's construction plane; the fillet's edge picking is the
      same waiting state; an Osnap row over the command line turns each
      snap kind on or off, remembered between sessions
- [x] File menu: Import (STEP, STL or Rhino `.3dm`), as a job that Esc
      cancels, landing one undo step that adds the layers a STEP or Rhino
      file names and the document lacks, and saying what a Rhino file left
      out; Export Selected and Export All (STEP, or binary STL at the
      display deflection, or Rhino `.3dm` as a job that Esc cancels),
      refused while a job runs;
      Export for Printing, the selection or every solid, gems left out,
      its deflection, shrinkage allowance and whether to unite overlapping
      parts (off by default) asked for each export, the
      file written as a job that Esc cancels, its refusal in the status
      bar, and its report (triangles, volume, size and the metal's weight
      cast) in a message box
- [x] Designs in files: File > New, Open, Save and Save As of `.lilivy`
      files; the title names the file and marks unsaved changes, and New,
      Open and closing the window ask to save them first; an opened design
      replaces the document, the views and Properties reading it whole; the
      application starts with an empty document
- [x] Metal: `metal <alloy>` (or `none`) on the selection, one undo step,
      a button on the Solid tab; a difference's result takes its target's
      role, a union's or an intersection's the metal of its inputs and the
      name and layer of the first metal one, whatever the pick order (two
      alloys refused); fillets, chamfers and placement keep it; Properties shows
      the alloy (or Varies) and the casting weight of the metal solids
- [x] Gems: `gem <cut> <size> [material] [depth] [angle]` sets any of
      the twelve library cuts (one size given to a cut that is not round
      its length) on the surfaces clicked (or at typed points, table up),
      one undo step each, until Enter or Esc: the table along the
      surface's normal, the girdle `depth` below it, turned by `angle`;
      the hovered face marked with its normal, two quick clicks two gems;
      on a Gems layer (made in the same undo step when missing), a button
      on its own Gems tab; the booleans, fillet,
      chamfer and `metal` refuse a selection holding a gem; Properties
      shows one gem's cut, size, material and proportions, and the carat
      weight of the gems selected
- [x] Cutters: `cutter` on the selected gems (refusing anything else,
      by name) adds a cutting solid for each, made to the standard spec, on
      a Cutters layer (made in the same undo step when missing), all one
      undo step, a button on the Gems tab; `difference` cuts the seats
- [x] Cut gems: `cut gems` on the metal, then the gems, picked in that
      order (refusing a gem or anything not solid first, and anything
      but gems after it, by name), cuts every gem's seat in one job and
      one undo step: a standard cutter each, every seat checked, metal left
      too thin to make told in the log, the metal keeping its name, layer
      and role (refused if no gem touches it); the gems stay and no cutter is kept; a button on the Gems tab
- [x] Heads: `head [prongs] [wire]` on the selected gems (refusing
      anything else by name, a count or wire out of range, and fewer
      prongs than a cut's corners) makes a prong head for each in one
      job and one undo step, a plain solid named after its gem on a
      Settings layer (made in the same step when missing; ADR025), a
      button on its own Settings tab
- [x] Gems along a curve: `gems along <cut> <size> <gap> [material]
      [depth]` on an object and a curve, picked in that order (refusing
      a curve or a gem first, no curve second and a negative gap by
      name), sets a row of gems in one job and one undo step on the Gems
      layer, spaced by chords along the curve, each on the surface
      nearest it (on an open surface, facing the curve's side), its
      length along the curve; the log gives the count and the nearest
      neighbours' gap
- [x] Halos: `halo <size> [gap]` on one gem (refusing any other
      selection, a size or gap out of range and a centre no ring of 3
      fits, by name) sets the halo stones on the Gems layer and their
      frame, a plain solid named after the centre, on the Settings layer,
      in one job and one undo step, each layer made in the same step when
      missing; a button on the Settings tab
- [x] Pavé: `pave <cut> <size> <gap> [material]` on a solid and then a
      flat closed curve (refusing a gem, no solid, no such curve, a gap or
      stone out of range, by name) lays the stones out in the curve's
      plane and casts each onto the solid, laid out wider until the
      girdles keep the gap on a curved surface; cuts their seats and
      unites beads between them, the result keeping the solid's name,
      layer and role, the stones on the Gems layer, in one job and one
      undo step; a button on the Settings tab, and an end-to-end suite
      from shank to seats (`settings_end_to_end`)
- [x] Rings: `ring rail`, `ring profile` and `ring shank` (a size as a
      scale and a value, a profile kind, a width and a thickness, and a
      top width and thickness that taper it), each refusal under the word
      at fault, on their own Rings tab
- [x] Move, rotate and scale: `move`, `rotate` and `scale` commands on the
      selection, and a gumball in every view whose arrows, rings and scale
      squares drag it, previewed without touching the document, snapped to
      the geometry, Esc to cancel, one undo step at the release
- [x] Theme: the Fusion style, a palette and a style sheet built from one
      table of colour tokens for each of five themes (green, dark, light,
      gray, blue), chosen in View > Theme and applied at once, every enabled
      text tone at WCAG 4.5:1 (ADR018, ADR029); the docks' borders and the
      viewports' colours from the same table, and curves in
      their layer's colour; our own SVG icons rendered and tinted through
      Qt Svg (ADR017), on the Layers panel (eye, padlock, current tick, icon
      buttons) and the docks' title bars, and the Osnap toggles as chips
- [x] The window's own frame on Windows (ADR030): one bar with the icon, the
      menus, the design's name and the window's buttons, in the theme's
      colours, with the system's resizing borders, shadow and system menu
      kept, and snapping and snap layouts left to it, both still to be
      checked by hand (#203); `window/frame` brings the system's
      frame back; Lilivy's icon on the window and in `lilivy.exe`
- [x] The same frame on Linux, the window moved and resized by the window
      manager when asked, and given the system's frame back where it does
      not; on Windows 11 the dialogs' frames in the theme's colours
- [x] Spanish (ADR031): every text of the `ui` layer and those of Qt that
      reach the user, from `.ts` files read as they are; the system's
      language or the one chosen in View > Language, which offers to restart
      with the design open; numbers with a decimal point in every language;
      the layers made automatically found under their name in any;
      `scripts/check-translations.sh` keeps the files complete
- [x] The errors of `core`, `geometry` and `render` in the user's language,
      each a `core::Message` that `ui` translates, its values with it; the
      detail of what is wrong inside a file that is read, and what the
      kernel and openNURBS say, in English
- [x] Portuguese (Brazil and Portugal) and French, in
      [the glossary](translation-glossary.md)'s words; the ribbon, the bars
      and the docks fit a window 1280 pixels wide in every language, and no
      menu gives a letter twice, both tested; the translations still to be
      read by native speakers
- [x] Ribbon and Quick Commands: one table of the commands (ADR019) gives
      each an action, with its own icon and a tooltip naming the typed
      command, enabled by what it needs; a ribbon of Curve, Surface, Solid,
      Transform and View tabs and a Quick Commands dock show them, and a
      button runs its command through the command line, which it reopens;
      Del on an empty command line is Edit > Delete
- [x] Forms (ADR033): a button whose command takes values opens a form in the
      Properties dock, its lists and ranges read from `core`, which runs the
      line it composes, closes when it is done, says why when it is not, and
      opens with the values last used; it names what the command needs
      selected and takes it from clicks in the views, stops the job it
      started, and counts the gems it places; for the commands of the Gems,
      Rings and Settings tabs so far
- [x] Views and panels: a tab bar under the views (Four Views, Perspective,
      Top, Front, Right) and the `view` commands set the layout, as a
      double-click does; each view's title menu holds Maximise, Zoom Extents
      and Reset Camera; the Properties dock shows the selection's kind, layer,
      size, volume and mesh counts, or the document's summary, and its layer
      combo moves the selection in one undo step; the Recent dock lists the
      last twelve commands and runs one again on a click
- [x] Construction grid and modeling aids: each view draws a grid on its
      construction plane, under everything and left out of a fit, its 1 mm
      lines hidden when zoomed out, shown or hidden by one Show Grid in the
      View menu and the title menus; the status bar's chips switch Osnap
      (keeping the kinds), the gumball, Grid Snap with four steps, and Ortho,
      each remembered, and show the point a click under the cursor would
      give and the current layer; a clicked point takes an object snap, else
      the plane point, rounded to the grid, then squared by ortho

## Milestones

| Milestone | Landed | What it was |
|---|---|---|
| M0 — Toolchain and workflow | 2026-12-05 | Contribution workflow, CMake build, CI gates under Valgrind and sanitizers on Linux and MSVC |
| M1 — Application shell | 2026-12-06 | OpenCASCADE, Qt and KDDockWidgets through vcpkg; the main window with its docks, four OpenGL viewports, layers, undo and redo, and the command line |
| M2 — Modeling core | 2026-12-08 | Selection; curves and curved solids; extrude, revolve, one- and two-rail sweeps and loft; booleans; fillets and chamfers; STEP and STL import and export; object snaps and clicked points; move, rotate and scale, with a gumball |
| M3 — Jewelry tools | 2026-12-19 | The native `.lilivy` file; metal alloys and casting weight; the twelve library cuts as gems set on surfaces, with cutters and seats cut in one step; ring sizes, profiles and shanks; STL ready for printing; long geometry on one worker thread with Cancel; prong heads, gems along a curve, halos and pavé |
| M4 — Interchange | 2026-12-22 | Rhino `.3dm` import and export through openNURBS, from an overlay vcpkg port; imported meshes built without sewing, their closed shells checked and united with Manifold; every import, and the `.3dm` export, as a job with Cancel; overlapping parts united for printing, when asked |
| M5 — Render studio | 2026-12-25 | Blender 5.3 or newer found and run as a separate program; the optics of gems and alloys, with their sources; meshes with the surface's own normals; the `render` command and the Render dock, with progress, a preview and Stop, saving `.png` and `.blend`; three lightings, two finishes and three qualities; batches of views by metals, and turntables, written to a folder |

## Update discipline

- Update in the **same PR** as the work, not in a sweep afterwards.
- A figure that appears in another document is a bug in that document: delete it
  and link here.
- A component added to the repo gets its dashboard row and capability list in
  the PR that adds it, or it will be invisible to every status question after.
