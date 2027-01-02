# Architecture

## The one-paragraph version

Lilivy Jewelry Studio is a desktop CAD application in layers that depend
downward only: **`ui`** (Qt 6 Widgets with KDDockWidgets) drives
**`geometry`** (the only code that calls OpenCASCADE), which builds on
**`core`** (domain logic: units, ring sizes, gems, settings rules). Beside
`geometry`, and knowing nothing of it, **`render`** holds what the renderer
is told, and builds on `core` too. The
structural decision that explains most of the rest is that **the geometry
kernel is quarantined**: OpenCASCADE throws exceptions, hands out its own
reference-counted handles, and is slow to start, so everything outside
`geometry` sees plain value types and `std::expected` results, and `core`
can be tested in milliseconds under Valgrind without a kernel or a display.

All four layers exist. `render` can describe a scene and write it for
Blender, and `ui` runs Blender on it for the `render` command and the Render
dock. `ui` holds the main window, its docks, the Layers
panel and the four viewports, and the `lilivy` executable opens them on an
empty document, which the File menu replaces with a new one or one read
from a `.lilivy` file.

## Layers

### core

- **Holds:** domain values and rules that are true independent of any shape:
  strong unit types (`Millimetres`), ring-size scales, the display mesh
  (welded by position, its closure counted and its volume summed for a
  print file: `weld`, `mesh_closure`, `volume`) and the viewport camera (`Camera`, with its vectors and matrices), the
  arithmetic of picking (`Ray`, `Camera::ray_at`, `pick_mesh`, and
  `pick_mesh_hit` with the point and the interpolated normal of the hit,
  `screen_distance`) and of snapping (`snap.hpp`: each view's
  `ConstructionPlane`, and `find_snap`, which measures on the screen the
  snap candidates the geometry layer found in advance, and the grid's:
  `GridStep`, `snap_to_grid`, `ortho` and the construction grid's
  `grid_lines`), similarity
  transforms (`Transform`: translation, rotation, uniform scale, composed
  in double precision) and the gumball's handles and drag arithmetic
  (`gumball.hpp`: where each handle is drawn, which one the cursor is on,
  and what a drag of it does), a
  document's layers (`LayerTable`), the undo stack (`UndoStack`) and the
  command-line parser (`CommandRegistry`), the text of an error that `ui`
  can translate (`Message`, ADR031: the three lower layers word theirs with
  it), and —
  the casting alloys (`alloy.hpp`: each alloy's fineness and density,
  its source cited, and `casting_weight`), what an object is in the jewel
  (`role.hpp`: `ObjectRole`, plain, metal or a gem, and `BodyRole`, the roles a
  modelling edit may give, which never holds a gem, and `united_role`,
  the role of bodies made one: metal when every metal one agrees, refused
  with `MixedAlloys` when two do not), gems
  (`gem_material.hpp`: each material's specific gravity, refractive index
  and dispersion, cited; `frame.hpp`: the orthonormal `Frame` a gem sits
  in, and `Frame::on_surface`, a gem's frame at a surface point: table
  along the normal, girdle a depth below, turned by an angle; `gem.hpp`: the twelve cuts, a size, cited standard proportions and
  the `Gem` made of them, valid by construction; `facets.hpp`: a faceted
  gem as a `Polyhedron`, built by clipping a box with the facets' planes so
  every face is planar, a cabochon as a `Dome` (a spherical cap, no
  facets), and each one's volume and carat estimate; the numbers and
  their sources are in [gems.md](gems.md); `cutter.hpp`: a gem's cutter,
  the solid that takes its seat out of the metal, from a `CutterSpec`
  valid by construction: a profile to turn for the round brilliant and the
  cabochons, else sections, the girdle's outline scaled about its centre,
  point for point, so that a ruled solid through them never crosses
  itself and is a cone; its slope, at the pavilion's angle across the
  width, set just low enough to hold every pavilion edge by the
  clearance, square to the nearest face of the slope, as if it ran on
  past the hole, so that the stone is always
  inside its cutter), rings (`ring_size.hpp`: `RingSize`, a ring's inner circumference,
  the measure ISO 8653 takes, made from and read as US, UK, ISO and
  Japanese sizes, each scale's table cited; `ring_profile.hpp`: the six
  shank profiles, each a closed outline of lines and arcs whose segments
  are the same at every size, so that two sizes of one kind can be swept
  from one to the other), and settings (`setting.hpp`, ADR025: a prong
  head's numbers, `ProngSpec`, valid by construction, its standard from
  the stone's cut and width, cited in [settings.md](settings.md); where
  each prong goes, a wire's radius off the girdle's outline (a cabochon's
  a chord's bulge more), evenly about a round stone, else one on each
  point and corner and the rest by length; the gallery's line, the outline moved out through the prongs,
  its corners rounded), stones in a row (`spacing.hpp`: `space_along`,
  centres a stone and a gap apart as chords on a polyline, as many as fit
  from an open one's start, or the most that fit round a closed one with
  the gaps evened out; `girdle_gap`, how near two placed gems' girdles
  come), and halos (`setting.hpp`: `HaloSpec`, valid by construction;
  `halo_line`, the girdle outline moved out by a halo stone's reach and
  the gap, an arc round each convex corner, a cleft's crossing cut back;
  `halo_stations`, the stones spaced round it as a closed row, a prong
  between each two neighbours all but touching both, and a rail below the
  stones through the prongs), and pavé (`pave.hpp`: `PaveSpec`, valid by
  construction; `pave_points`, the stones packed hexagonally in a closed
  outline in its own plane, the margin kept from its edge;
  `bead_points`, a bead at the middle of each three neighbours and on the
  open side of each pair at the edge; `least_gap` and `drop_crowded`,
  the girdles of stones set on a surface measured, and the ones that come
  too near dropped; ADR025, docs/settings.md). The camera is
  here rather than in `ui` because it is plain arithmetic, tested without
  a GPU. The undo stack is a template
  over its records: the records of a document hold shapes, so they live in
  `geometry`, and `core` knows none of them. The parser maps a typed line
  to a handler id and its arguments, and runs nothing: what a command does
  needs the document, so the `ui` layer executes it.
- **Depends on:** the C++ standard library only.
- **Must never know about:** Qt or OpenCASCADE, because its tests must run
  fast and memory-clean under Valgrind, and because these rules are the part
  most worth reusing (a command-line tool, a file converter) without dragging
  a kernel and a GUI along.
- **Enforced by:** `src/core/CMakeLists.txt` linking nothing else; convention
  beyond that.

### geometry

- **Holds:** every call into OpenCASCADE (and Manifold, openNURBS): shape
  construction, booleans, sweeps, fillets, tessellation, file import/export.
  Today: `Shape`, its volume, how many solids it holds (`solid_count`),
  which points lie inside them (`points_inside`)
  and its deep copy (`isolated`, sharing no
  face, edge, vertex, surface or curve with its source: what a shape is
  made into before another thread may touch it, ADR024), the solid primitives (a box, and the curved
  sphere, cylinder, cone and torus of `primitives.hpp`), the curves of
  `curves.hpp` (wires with no face: a line, a polyline, a circle, an arc, an
  interpolated curve, a rectangle; `sample_curve`, a curve as points evenly
  spaced by length, and whether it closes; `plane_outline`, a flat closed
  curve as an outline in its own plane, a pavé's region), the sweeps of `sweep.hpp` (extrude,
  revolve, a sweep along one rail or two, and loft: curves into surfaces, or
  capped into solids), the booleans of `boolean.hpp` (union, difference and
  intersection of solids; they run single-threaded, on the calling thread,
  and start no thread of their own; each works on slices of its inputs'
  round faces, cut and joined back inside (`src/slices.hpp`), for the
  kernel misses what is small beside a face that runs all the way round a
  ring, and solids meet within the modeling tolerance or, asked to
  (`Contact::Exact`), exactly: ADR034; each also takes an `Interrupt`, the
  stop token and progress of `interrupt.hpp`, and ends `Cancelled` when a
  stop is requested, which is what lets a worker run them, on isolated
  shapes, ADR024), `transform`
  (a shape placed by a `core::Transform`, its geometry copied so a scale is
  exact), the interchange
  of `interchange.hpp` (STEP read and written through an XCAF document,
  a file read only under a size cap, with each object's name, layer and
  colour, every name read cleaned,
  assemblies flattened into
  their parts, each checked valid and within reach; STL written from
  the faces' triangulation, and read as a polyhedral B-rep, one planar
  face per triangle, under a triangle cap: ADR016), the mesh import of
  `mesh_import.hpp` (`shape_from_mesh`, which STL import goes through:
  a mesh welded within the tolerance, the triangles of its closed
  shells turned to wind one way, the shells checked by Manifold, the one mesh library, linked privately and serial, and
  united where they overlap, a shell wound inward a cavity of the one
  around it, and the topology built directly, each edge shared by its
  two faces; a mesh that does not close is sewn, under a cap of its own:
  ADR027), the Rhino import of `rhino.hpp` (`import_3dm`: a `.3dm` file
  read through openNURBS as untrusted input, only its settings, layers,
  blocks and objects; its block instances counted before any is
  converted, a cycle refused and the nesting, the placements and the
  geometry they place capped, then flattened; each brep built face by
  face on its surfaces' NURBS forms, the placement applied to the control
  points, and sewn within the
  file's tolerance; an extrusion, surface or SubD through its B-rep form,
  a mesh through `shape_from_mesh`, a curve as a wire; every shape checked
  as a STEP part is, and an object that fails left out and named; and its
  Rhino export, `export_3dm`: an archive of version 70 or 80 in
  millimetres, each shape with faces one brep of its NURBS form, a shape
  of edges its curves, each object on its layer path with its name and
  colour, every brep checked by openNURBS and a refusal naming the object,
  written beside the file and renamed over it:
  ADR026), the print
  export of `print.hpp` (`export_print_stl`: an STL file a printer or a
  casting house can use, or a refusal with the reason and nothing
  written. Every input must be solids; solids whose boxes meet and that
  share a volume are refused, "union them, or leave one out", a pair
  whose least distance is past the modelling tolerance, neither inside
  the other, needing no boolean to tell (`PrintReport::overlap_booleans`
  counts the pairs that did), unless `PrintOptions::unite_overlaps` asks
  for them to be united: once meshed, each group of solids joined by
  overlaps becomes one mesh, their union by Manifold (`detail::unite`),
  checked closed (`PrintReport::united` counts them; ADR027, amended);
  each solid,
  turned outward if it is inside out, is meshed on
  a copy at the print deflection (5 µm by default), welded
  (`core::weld`) and checked closed and manifold (`core::mesh_closure`)
  before anything is written, under a triangle cap; a shrinkage allowance
  scales the file by `1 / (1 − s)` about the centre of its box, and the
  header says `units=mm` and the scale), tessellation
  into `core::Mesh` (which leaves out the internal faces a boolean can
  leave inside a solid, and for a print its external ones too), the render's mesh of `render_mesh.hpp`
  (`render_mesh`: made on a copy, finer than the display's and bounded in
  angle inside spline faces too, each normal the surface's own there, so
  that two smooth faces meet with no line between them, and a fold
  inside a face keeps the normals of each side; stoppable, and
  refused past a triangle cap), the native document format of `native.hpp`
  (`save_document` and `load_document`: one `.lilivy` file, a JSON
  manifest of layers and objects read through a SAX handler, and each
  shape in OpenCASCADE's binary B-rep; every length and count checked
  before anything is allocated, every shape checked as a STEP part is:
  ADR021; format version 3 keeps each gem beside its solid, and version 4 marks
  the files whose gems have today's facets), the gem
  solid of `gem.hpp` (`make_gem`: a `core::Gem`'s facets as planar faces
  joined by shared edges into one closed solid, with no sewing; a
  cabochon's dome as the kernel's sphere cut at its base, an oval's
  stretched by the one transform in the layer that is not a similarity,
  `BRepBuilderAPI_GTransform`, kept inside `make_gem`), the cutter of
  `cutter.hpp` (`make_cutter`: `core::cutter_profile` turned about the
  stone's axis, exact cylinders, cones and planes, an oval cabochon's
  the same parts as elliptic prisms, fused; else flat faces through
  `core::cutter_sections`, a wall per side between two sections, each
  one flat face since each section is the one above it scaled, so that
  it is the ruled cutter the sections describe, with no spline face to
  mesh;
  placed at the gem's frame, a plain solid with no link to its gem,
  ADR013, which `boolean_difference` subtracts; `cut_seats`, the seats of
  several stones, looked at once cut and cut another way until every one
  is open, for the kernel can lose one: ADR034; `thin_metal.hpp`, the
  thinnest metal seats leave between them or at a side, seen along lines
  sent out from each stone's axis through its seat's wall), rings
  (`ring.hpp`, the finger along world Y so that the Front view looks
  through the ring: `make_ring_rail`, the circle of a size's inside,
  starting at the bottom; `make_profile`, an outline as a wire in a
  frame; `make_shank`, a profile revolved when the band is even, else a
  one-rail sweep round the rail through the profile at the bottom, the
  sides and the top, whose spline faces, meshed, trip UBSan's alignment
  check in `std::min<unsigned long>`: ADR015's amendment), the
  exact point and normal of a shape near a point (`surface.hpp`:
  `surface_frame`, the nearest face point, the normal outward on a solid
  and toward the eye on an open surface, the face nearer the eye's side
  on an edge), prong heads (`setting.hpp`: `make_prong`, one solid of
  revolution so that no ball is fused onto a cylinder of its own radius;
  `make_rail`, a torus round a round stone's gallery line, else a circle
  piped round a periodic B-spline fitted through 24 points of it or more,
  as many as hug the line within half the rail's radius, fewer
  than the line has where that is enough, so that booleans on its one
  surface stay affordable;
  `make_head`, the prongs and the rail fused, stoppable; a plain solid
  with no link to its gem, ADR025; `make_halo_frame`, a halo's shared
  prongs and its rail fused likewise, the halo stones not part of it;
  `make_bead`, a pavé's bead, a ball centred on the surface, its poles
  turned off the normal so that the kernel's union takes it),
  and
  `display`, which meshes a shape's faces as `tessellate` does and adds its
  B-rep edges as a `core::Wireframe`, one polyline per edge, indexed as the
  kernel's edge map numbers them, and the shape's snap candidates (its
  vertices, edge middles, circle centres and quadrants), found once here so
  that snapping at the cursor needs no kernel call; and the document:
  `Model` (the objects, each a shape on a layer with the mesh, edges and
  snap candidates `display` made when it was added, and a revision that
  changes with them: `Edit::replace_shape` gives
  an object a new shape in place, under a revision the model has never
  handed out, so one id and revision always name one geometry; and its
  role, `core::ObjectRole`, which is not geometry: `Edit::set_metal`
  changes it without a new revision, a new shape keeps it, and
  `Edit::transform_object` places an object's shape and role together, so
  no caller moves a shape and leaves its role behind. A gem is a solid
  whose role is its `core::Gem` (ADR022): it enters through
  `Edit::add_gem`, which makes the solid from the gem, is placed with its
  frame by `transform_object`, which makes its solid again from the
  placed gem, and is refused by `replace_shape` and
  `set_metal`; the booleans, which remove their operands and add the
  result, are refused a gem by their commands alone), `Edit` (the
  edit records, a closed `std::variant`, each applying and reverting itself;
  `Edit::group` makes several one, rejected whole and undone whole) and
  `Document` (the layers, the model and their `core::UndoStack`). The model
  and the layers are read-only from outside the document: every change is an
  `Edit` pushed onto the stack, so every change can be undone. The project's
  tolerances live in `tolerance.hpp`: the modeling tolerance, below which
  two points are one, the floor under every display deflection, and the
  modeling extent, the largest size a factory takes (ADR014).
- **Depends on:** `core`, OpenCASCADE and the other geometry libraries, all
  from vcpkg (ADR011).
- **Must never know about:** Qt, because a geometry operation must be
  runnable on a worker thread and in a test without a display.
- **Boundary rule:** no OpenCASCADE exception and no `Standard_Failure` ever
  crosses out of this layer — each public function runs its kernel calls
  through `detail::guarded`, which catches and returns `std::expected`
  (ADR008). No OpenCASCADE type crosses either: `Shape` hides its kernel
  shape behind a pointer to an implementation, no public header includes an
  OpenCASCADE header, and the kernel is linked `PRIVATE`.
- **Enforced by:** the `PRIVATE` link and the include layout in
  `src/geometry/CMakeLists.txt`, and the boundary tests in
  `tests/geometry/guarded_test.cpp`; convention beyond that.

### render

- **Holds:** what a renderer must know of a metal or a gem beyond what
  `core` keeps (`optics.hpp`): a gem's Abbe number, worked out from the
  dispersion in `core`'s table; the colour an alloy reflects; the colour a
  gem gives the light that crosses it, by depth. And the scene handed to
  Blender (`scene.hpp`, ADR028): `RenderScene`, checked meshes with their
  metal or gem, shots (a `core::Camera`, a size, perhaps another alloy) and
  a look (finish, rig, backdrop, quality), and `write_scene`, which puts it
  in a folder as `scene.json` and a binary file for each mesh.
  `scripts/render_scene.py`, the one Python file of the project, runs inside
  Blender and makes the pictures from them; `progress.hpp` reads the lines
  it prints, and Blender's version. The values, their sources and
  the form of the files are in [rendering.md](rendering.md).
- **Depends on:** `core` and the C++ standard library.
- **Must never know about:** `geometry`, `ui`, Qt or OpenCASCADE, so that
  what is sent to the renderer can be tested in milliseconds, with no
  kernel, no display and no Blender.
- **Enforced by:** `src/render/CMakeLists.txt` linking only `lilivy::core`;
  convention beyond that.

### ui

- **Holds:** windows, docks, the command line, viewports, tool interactions.
  Today: `MainWindow`, a KDDockWidgets main window showing one document,
  with the Quick Commands, Recent, Layers, Properties, Command and Render docks and a
  ribbon, a File menu with New, Open, Save and Save As (`.lilivy` files,
  through `geometry::save_document` and, in a job, `load_document`), Import, Export
  Selected, Export All and Export for Printing, and an Edit menu with Undo,
  Redo, Select All, Select None and Delete; `import_file`, `export_file`,
  `print_order` and `print_shapes` (`interchange.hpp`), what the File menu
  runs once its dialog has a file: Import reads the file in a job on the
  document's worker, given a copy of the layer table, and lands one edit;
  Export Selected and Export All write STEP and STL on the UI thread and
  `.3dm` in a job (`exports_as_job`, `export_objects`, `export_rhino`);
  Export for Printing reads its order
  (gems left out, the metal objects weighed cast) on the UI thread and
  writes the file in a job on the document's worker, which Esc cancels:
  into a folder of its own beside the file, which the landing moves into
  place, so that a cancel, however late, leaves the file that was there;
  and `print_summary`, its report in words;
  `DocumentController`, which holds the `geometry::Document`, takes every
  edit, undo and redo, and signals each change, and holds the `Selection`;
  `replace_document` puts another document in its place and signals
  `document_replaced` before `changed`, on which the views and Properties
  drop what they keep by object id and revision, since a new model's ids
  and revisions start again at 0, and a waiting command or a gumball drag
  ends; `to_path` (`file_path.hpp`), the one conversion of a Qt file name
  for `geometry`'s file calls, which lets Windows take a path of any length;
  `LayersPanel`, the Layers dock's table, whose every edit is a
  `geometry::Edit`; `PropertiesPanel`, the Properties dock: what the
  selection is (kind, layer, size, volume, mesh counts) or a summary of the
  document, read only through `geometry`'s public API (`is_solids`,
  `volume`, `is_flat_closed_curve`, the model) and kept by object id and
  revision, since those kernel calls run on the UI thread; its layer combo
  pushes `Edit::move_to_layer`, several as one group; `CommandPanel`, the Command dock's line and log, which
  runs each parsed command through the same controller; `ViewArea`, the
  central area: `ViewportGrid`, with the Top, Front, Right and Perspective
  views in a 2×2 grid of splitters, over a tab bar (Four Views, Perspective,
  Top, Front, Right) whose current tab is the layout, and which follows the
  grid when a double-click maximises a view or restores the four; and
  `make_child`, the one way to create a Qt object owned by its parent
  (CODING_STANDARD §1).
- **Running Blender:** `find_blender` (`blender.hpp`) finds one new enough
  (the setting `render/blender`, `LILIVY_BLENDER`, `PATH`, then the usual
  folders), asking each program for its version, so off the UI thread.
  `RenderRun` (`render_run.hpp`) puts `render_scene.py`, a Qt resource, in a
  folder `write_scene` filled, runs Blender on it with `QProcess`, and
  signals its progress, each picture so far and each finished one. It ends
  the process on a stop, a cancel, a long silence or its own destruction,
  and says it has ended only once the process is gone.
- **Rendering the document:** `StudioSettings` (`studio_settings.hpp`) is what
  a picture is set to, one word for each choice, the same on the command line
  and in `QSettings`. `render_order` (`render_order.hpp`) reads the document
  on the UI thread: the objects on visible layers that have faces, and the
  metal or gem each is shown as. `RenderStudio` (`render_studio.hpp`) then
  runs the job "Render" on the document's worker (ADR024), on copies of
  those shapes: it finds Blender, meshes them (`geometry::render_mesh`) and
  writes the scene. Its landing starts `RenderRun`, and from there the
  document is free: it takes edits while Blender works, and none of them
  reaches the picture. The studio keeps the last picture and its scene, the
  folder of files included, which is what Save As writes from: the picture as
  `.png`, or the scene as `.blend`, which Blender makes. `RenderPanel`
  (`render_panel.hpp`), the Render dock, shows all of it and holds none, and
  its Render button is the `render` command's own action.
- **A batch of pictures:** `batch_pictures` (`render_batch.hpp`) says which
  pictures a batch is, with their names, for the dock to show and for
  `RenderStudio::render_batch` to make. It is one scene with a shot for each
  picture, whose metal is the shot's and not the objects', so the design is
  meshed and Blender started once. Each picture is written to the user's
  folder as soon as it is finished. A shot that fails says so in a line of its
  own, and `render_scene.py` goes on with the next. `BatchPanel`
  (`batch_panel.hpp`), a part of the Render dock, asks for the `batch` or
  `turntable` command to be run as typed (ADR019); those show no dialog, so it
  is the dock that asks about files already there, and answers `replace`.
- **What a job or a render writes is replaced whole:** a print, a `.3dm`
  export, a picture and a `.blend` scene are written in a folder of their own
  beside the file and moved over it (`staged_file.hpp`), so that a failure or
  a cancel leaves the one that was there.
- **The theme:** `apply_theme` (`theme.hpp`) gives the whole application
  the Fusion style and the theme kept in the settings; `set_theme` changes
  it while the application runs. Each of the five themes (`ui::Theme`,
  ADR029) is one table of colour tokens named by role (`ui::Token`, ADR018),
  from which come the palette, the style sheet and the viewports' colours.
  Whatever draws in a token reads it as it paints, so the repaint that a new
  palette brings is all a change takes. The style sheet
  only says what a palette cannot, and every rule names an object or a
  dynamic property, so a widget asks for a look by name (`chip="true"`,
  `#view_label`). `IconSet` (`icons.hpp`) renders our own SVG icons
  (`src/ui/icons/`, under `:/lilivy/icons/`) with Qt Svg, tinted with
  the tokens per state as they are painted, through an icon engine of our
  own (ADR017, ADR029). The docks' borders and bodies are drawn by our
  subclasses of KDDockWidgets' views (`dock_views.hpp`), made by the view
  factory that `apply_theme` sets.
- **The language:** `install_language` (`language.hpp`) puts the application
  in one of its languages (`ui::Language`, ADR031) before the first widget:
  the one kept in the settings, or the system's (`kept_language`). A
  `TsTranslator` reads the `.ts` files of `src/ui/translations/`, under
  `:/lilivy/translations/`, with no compiled `.qm` between, and what it does
  not have shows in English. View > Language keeps another for the next
  start, and offers to start again at once: the window closes, asking what it
  always asks, and says `restart_asked`, on which `main` starts the program
  anew with the design's file (`start_again`, which says so if it cannot). Numbers have a decimal point and no grouping in
  every language, and what is typed in the command line is never translated.
  An error from a layer below carries a `core::Message`, which `translated`
  puts in the language.
  The layers made without asking (`StandardLayer`, `standard_layers.hpp`)
  take their name from the language and are found again under it in any.
- **The window's frame:** the main window draws its own (ADR030).
  `TitleBar` (`title_bar.hpp`) is one bar with the icon, the menus, the
  title and the window's buttons, set as the main window's menu widget;
  `hit_area` (`window_frame.hpp`) says, on any platform, what a point of the
  window is to the system. `MainWindow::nativeEvent` hands the system's
  questions to `src/ui/src/window_frame_win.cpp`, the only file with Win32,
  which takes over the place of the system's title bar and leaves it the
  borders. On Linux the window is frameless, and `WindowGrip`
  (`window_grip.hpp`) asks the window manager to move and resize it, or gives
  the frame back to one that does not. With the setting `window/frame` at
  `system`, the system draws the frame over a plain menu bar. `SystemFrames`
  (`system_frames.hpp`) gives the frames Windows draws, those of the dialogs,
  the theme's colours.
- **Commands as buttons:** one `constexpr` table (`kCommands`,
  `command_catalogue.hpp`) describes every command the command line
  registers, once: label, tooltip, ribbon tab and group, whether it is on
  Quick Commands, and what enables it (ADR019). `CommandActions` makes one
  `QAction` per row, which the `Ribbon`, the `QuickCommandsPanel`, the
  View menu's layouts and Edit > Delete show, and the
  `RecentCommandsPanel` runs again (it lists the last twelve commands from
  `CommandPanel::command_started`, however they were entered). Triggered, an
  action whose command has a form opens it (below); any other runs its
  command by name through `CommandPanel::run`, so prompts, picks and errors
  are a typed command's.
  The table, the actions and the widgets are `ui`; the parser that names
  the commands stays in `core` (`CommandRegistry`).
- **Forms (ADR033):** `form_of` (`command_form.hpp`) gives the form of a
  command that takes values: a field for each argument, in order, its ranges
  and lists read from `core`, and a slot for each thing it needs selected
  (`FormSlot`). The commands of the Gems, Rings and Settings tabs have one.
  `ToolPanel` shows it in the Properties dock, in the
  place of `PropertiesPanel`, and its Create hands the line `compose_line`
  writes to `CommandPanel::run`: a form makes no edit of its own.
  `CommandPanel::settled` says what came of the line, on which the form closes
  and keeps its values (`tool/…` in the settings), or stays with the reason;
  for a command that starts a job that is when the job lands, and Stop is in
  the place of Create until then. The form of `gem` places instead, and says
  after each click how many are set (`CommandPanel::surface_answered`) until
  Done. While a form with slots is open, the
  selection is what fills them (`fill_slots`, `form_slots.hpp`), in the order
  the command takes. A form closes with its dock, since it would go on taking
  clicks unseen.
- **The viewport:** `Viewport` is a `QOpenGLWidget` on an OpenGL 4.5 core
  context, drawing `SceneItem`s — an object's id and revision, references to
  its `core::Mesh` and `core::Wireframe`, and a colour — with its own shaders
  (ADR012): the triangles flat-shaded under a headlight, then the shape's
  edges as line strips, dark over faces and in the object's colour for a
  curve, which has no faces. Its camera is a `core::Camera`, moved by the mouse
  (orbit, pan, zoom). It keeps its state per object, by id: `set_scene`
  reads the geometry only of an object new to it or of a new revision,
  takes a new colour without reading anything, and lets go of an object no
  longer given. It reads what it needs before `set_scene` returns and keeps
  no reference to the model past it. Each object is kept on the CPU in the
  form the GPU takes, and uploaded into each new context. Its OpenGL objects
  are deleted at the next paint after the object goes (a view hidden behind
  a maximised one keeps them until it is shown again), when the context goes,
  or with the widget. It draws the objects `set_highlighted` names in the
  highlight colour, without reading or uploading anything again. Over
  everything it draws the lines `set_overlay` gives it, in a colour of
  their own: what a running command has picked. Under everything, when
  shown, it draws the construction grid on its view's plane
  (`core::grid_lines`), which writes no depth, so it hides nothing, and is
  no part of the scene a fit takes in. A move with no button held
  emits `hovered`, in the terms of a click, and `set_marker` puts a small
  square and a word on a model point: where a click would put a point, and
  what it would snap to.
- **The gumball:** while something is selected, no command waits and no form
  is open, every view draws a manipulator at the selection's bounds centre (three
  arrows, three rings, three scale squares, a constant size in pixels).
  `ui::Gumball` turns a drag of a handle into a `core::Transform` and
  **previews outside the document**: each view draws the selected objects
  with a per-object model matrix (`Viewport::set_preview`), so a drag reads,
  meshes and uploads nothing, and the document does not change until the
  release, which pushes **one edit**, an `Edit::group` of
  `transform_object` per object (`placement_edit`): one undo step, refused
  whole on a locked layer. Esc cancels a drag and pushes nothing. The
  typed `move`, `rotate` and `scale` take the same path.
- **Picking and the selection:** a left click in a view emits `clicked` with
  a `PickRequest` (the camera's ray through the cursor, and the cursor on the
  screen); the main window hands it to `ui::pick`, which runs `core`'s
  arithmetic over the model's meshes and edges, and the result changes the
  controller's `Selection` (plain click replaces, Shift adds, Ctrl removes),
  unless a form with slots is open: the click is then offered to it
  (`ToolPanel::take_pick`), and adds what a slot takes.
  It picks only what the view shows: the ray starts on the near clip plane,
  an edge counts only beyond it, and a locked object, drawn but not
  selectable, hides what is behind it. A double-click, whose first click Qt
  sends as a click, takes that click's change to the selection back.
  Picking lives in `ui` with its maths in `core`: it needs no kernel call,
  and the view holds the scene only in GPU form. The selection is an ordered
  list of object ids, kept in pick order, and **a command takes its input
  objects from the selection, in pick order**. It is not part of the
  document and is not undone; it holds only objects that can be picked, so
  after every change to the document it lets go of an object that has left
  the model or whose layer is hidden or locked.
- **Commands that wait for picks:** `fillet` and `chamfer` do not finish
  when typed. The `CommandPanel` holds the running command, and while it
  waits the main window hands every click in a view to the panel
  (`take_click`) instead of the selection; the panel picks the edge of the
  command's solid nearest the click on the screen, from the object's
  wireframe, and draws the picked edges as the views' overlay. Enter on an
  empty line runs the command, Esc cancels it, and any change to the
  document or the selection cancels it too: an edge id names an edge of
  one shape value only (ADR013), so picks cannot outlive the shape they
  were made on. The result replaces the solid's shape in place
  (`Edit::replace_shape`), so the object keeps its id and stays selected.
- **The prompt state:** the panel holds at most one waiting command, a
  `std::variant` of the edge wait above, an argument wait and a wait for
  points on surfaces (all three in `command_prompts.cpp`, the commands in
  `command_panel.cpp`). A command
  typed without all its arguments (`CommandRegistry::parse_leading`) asks
  for the rest one at a time, by name; the answer is typed
  (`core::parse_argument`) or, for a point, a click (`PickRequest` names
  the view). **A clicked point takes the aids in a fixed order**
  (`CommandPanel::clicked_point`): an object snap within `kSnapRadius`
  pixels wins outright; else the point where the ray meets the view's
  construction plane, rounded to the grid step if Grid Snap is on
  (`core::snap_to_grid`), then put on the nearer axis line through the
  waiting command's last point if Ortho is on (`core::ortho`). An object
  snap is never rounded or squared: it names a point of the geometry, and
  moving it would lose what it names. Snapping reads the candidates each
  object carries from `display` (`Object::snaps`) and its wireframe for
  Near, and measures them on the screen with `core::find_snap`: no kernel
  call at the cursor. The Command dock's `OsnapBar` says which kinds are
  on, and the status bar's `StatusToggles` switches the snaps as a whole,
  the gumball, Grid Snap and Ortho, each kept with `QSettings`; it also
  shows the point a click under the cursor would give. While a point is asked for, each `hovered` move
  marks where a click would put it. The edge and argument waits share these rules:
  clicks go to the panel, the first click of a double-click is taken
  back (and the command it ran undone), Esc or any change to the document or the selection cancels, and
  nothing is pushed until the command runs.
- **Surface picking:** the wait for points on surfaces (`gem`) answers
  each click on an object's faces, or each typed point (normal +Z), and
  goes on until Enter or Esc, each answer its own undo step: the wait
  stays while its edit is pushed (`answering_`), so the change neither
  cancels it nor brings the gumball back.
  While the cursor moves, only the display mesh is read
  (`core::pick_mesh_hit`, its normals interpolated): the hit is marked
  and its normal drawn as a short overlay line, with no kernel call at
  the cursor. The click asks the kernel once (`geometry::surface_frame`)
  for the exact point and normal, which the mesh, within the display
  deflection, only approximates. The views make a double-click a second
  click while this wait lasts (`ViewportGrid::set_clicks_only`): two quick
  clicks are two gems, and nothing is taken back or maximised.
- **Long geometry on the worker (ADR024):** `GeometryJobs`
  (`geometry_jobs.hpp`), owned by `DocumentController`, runs one job at a
  time on a `std::jthread`; `union`, `difference`, `intersection`,
  `cutter`, `cut gems`, `head`, `gems along`, `halo` and `pave` are jobs, and
  so are File > Import, File > Export for Printing and an export to
  `.3dm`. A command checks its selection on the UI thread, then
  `CommandPanel::run_job` hands the job its inputs, each shape
  `geometry::isolated` and its mesh copied there, so no kernel object is
  reachable from both threads. The job computes, and meshes its result
  for display, on the worker, polling an `Interrupt` it is given; it
  returns a *landing*. Once it ends, its inputs and captures are destroyed
  on the worker, the worker is joined, and the landing runs on the UI
  thread, pushing the job's edit as one undo step; a cancel asked for
  before that drops it. The document is *busy* exactly while a job runs:
  a command that may change it (`Changes::Document` in `kCommands`) is
  refused at dispatch, before it asks for anything, and the controller's
  `push`, `undo`, `redo` and `replace_document` refuse as the backstop;
  New, Open, Import, Export Selected and Export All refuse before any
  dialog, Close cancels the job and
  closes once it has ended, Undo and Redo are disabled and the gumball is
  inert, while views, camera, selection and Properties stay live. The
  status bar shows the job's title, its progress (read every 100 ms) and
  Cancel. Esc cancels, in order, the command that waits and the job
  (`CommandPanel::escape`), then closes the form that is open, and else
  clears the selection.
- **What a boolean's result is:** a difference's takes its target's (the
  first picked) name, layer and role; a union's and an intersection's,
  which are the same whatever the pick order, take the name and layer of
  the first metal object picked, else of the first picked, and the role
  `core::united_role` gives, so a part united into a shank is still the
  shank. Two alloys are refused, both named, before the job starts.
  `cut gems` (`CommandPanel::seat_job`, the seating step every setting
  ends in) takes the metal first, then gems: one job makes a cutter for
  each and takes them all from the metal in one difference, and its edit
  removes the metal alone and adds the result as it, so the gems stay
  and no cutter is kept. A gem whose cutter misses the metal
  (`geometry::which_overlap`) is named as having no seat. Its line in the log, as `pave`'s, tells of metal
  the seats leave too thin to make. It is not `replace_selection_job`, which would
  remove every object selected, gems too (ADR022). Typed, `cut` is that
  command's first word in full, which wins over a prefix
  (`CommandRegistry`), so it no longer reaches `cutter`: that needs
  `cutt` at least.
- **Settings (ADR025):** a setting command reads the selected gems'
  values on the UI thread, checks every number there, and makes the
  settings on the worker, plain solids on the Settings layer
  (`kSettingsLayer`, `layer_colours.hpp`), made in the same undo step
  when missing, as the Gems and Cutters layers are. Its buttons are on
  the Settings tab of the ribbon, after Rings: `head`, `halo`, then `pave`.
- **Gems along a curve:** `gems along` takes the object first, then the
  curve (`geometry::is_curve`), and checks both and every word on the UI
  thread. Its job samples the curve every 0.05 mm at most
  (`geometry::sample_curve`), spaces the stones by chords
  (`core::space_along`), and sets each on the object's surface nearest
  its place on the curve (`geometry::surface_frame`), its length along
  the curve. A solid gives the outward normal; a surface that is no
  solid's has no outside, so the row's normals are turned to agree from
  stone to stone and then, all together, to the side the curve stands
  off to. Set on the surface and sunk by the depth, the centres can draw
  in: the job measures neighbouring girdles (`core::girdle_gap`) and spaces the
  row wider by what the nearest pair fell short (round a loop, at least
  to one stone fewer, its gaps being even), until it keeps the gap
  within 5 µm, or refuses after eight tries. Only then are the gems
  meshed, through `Edit::add_gem` on the Gems layer, one group, one undo
  step. `gems` is a word of no other command, so `gem` still resolves to
  `gem`.
- **Halos:** `halo` takes exactly one gem and lays the halo out on the
  UI thread (`core::halo_stations`, arithmetic, no kernel), so that a
  ring that does not fit is refused before any job starts. The job
  makes the frame (`geometry::make_halo_frame`), meshes the stones
  (`Edit::add_gem` on the Gems layer) and looks for points of them in each
  solid near by, each a stage of the progress bar, then
  groups them with the frame on the Settings layer in one undo step.
  When neither layer exists, the group adds both first, Gems then
  Settings, so their ids are `next_id()` and `next_id() + 1`, known
  before the group is applied.
- **Pavé:** `pave` (`command_pave.cpp`) takes a solid, then a flat
  closed curve (`geometry::is_flat_closed_curve`) that outlines the region
  on it, and checks both and every word on the UI thread. The region rule:
  the stones are laid out in the curve's own plane
  (`geometry::plane_outline`, `core::pave_points`), and each place is cast
  along the plane's normal, turned to the solid's middle, from beyond the
  solid, onto its copied display mesh (`core::pick_mesh_hit`): the first
  face met from the curve's side, whether the curve stands off the
  surface, lies on it or dips into it; the kernel then gives the exact
  point and outward normal (`geometry::surface_frame`). A place that
  misses is dropped. The region is a curve, not a picked face, so one
  pavé can run over several faces. Set on a curved surface and sunk
  flush, the stones come nearer than laid out: the layout is laid out
  wider by what the nearest girdles (`core::least_gap`) fell short, as a
  row along a curve is, and if eight tries do not keep the gap, the one
  that keeps the most once `core::drop_crowded` has dropped the crowded
  stones is taken. The beads (`core::bead_points`) are cast as the stones
  are; the seats are cut in one difference, each bead is looked at to share
  volume with what they leave (`geometry::which_overlap`), refused if one does
  not, and the beads are united in one union, refused if it leaves more pieces
  than the seats did; the seats may cut the metal apart, as `cut gems` may.
  The result replaces the solid with its name, layer and role, the
  stones go on the Gems layer, one group, one undo step.
- **Depends on:** `geometry`, `render`, `core`, and Qt and KDDockWidgets, both
  from vcpkg. Blender is run, never linked (ADR028).
- **Must never know about:** OpenCASCADE types — the viewport draws meshes
  the `geometry` layer tessellated, so the renderer can change without
  touching the kernel and the kernel can change without touching the UI.
- **Builds with:** `QT_NO_KEYWORDS` (`Q_SIGNALS`, `Q_SLOTS`, `Q_EMIT`), under the
  same warnings and clang-tidy profile as the other layers: Qt's macros
  trip none of its checks, so the layer has no `.clang-tidy` of its own.

The application's entry point, `src/app/main.cpp` (the `lilivy`
executable), starts Qt in the user's language and KDDockWidgets, themes the application
and gives it its icon, creates the `DocumentController`, which holds an
empty document, and the `MainWindow` on it, and shows the window, with the
design its first argument names opened in it (`lilivy ring.lilivy`,
`design_argument`); it holds nothing a test would want to reach.

## Components

| Component | Kind | Depends on | Purpose |
|---|---|---|---|
| `lilivy_core` | static library | standard library | Domain values and rules, layers and the undo stack |
| `lilivy_core_tests` | test executable | `lilivy_core`, GoogleTest | Unit tests for `core` |
| `lilivy_geometry` | static library | `lilivy_core`; OpenCASCADE, openNURBS, Manifold and nlohmann-json (private) | Shapes, their properties, their tessellation and their edges for display; STEP and STL files, and imported meshes made B-reps; the native `.lilivy` document file; the document model and its edits |
| `lilivy_geometry_tests` | test executable | `lilivy_geometry`, OpenCASCADE, openNURBS, GoogleTest | Unit tests for `geometry`, its exception boundary included |
| `lilivy_native_reader_fuzz` | fuzz target (asan preset only) | `lilivy_geometry`, libFuzzer | The `.lilivy` reader on any bytes; CTest runs its seed corpus once (ADR021) |
| `lilivy_render` | static library | `lilivy_core` | What the renderer is told: the optics of metals and gems, and the scene, written as files for Blender with the script that renders them |
| `lilivy_render_tests` | test executable | `lilivy_render`, GoogleTest | Unit tests for `render` |
| `lilivy_ui` | static library | `lilivy_geometry`, `lilivy_render`, Qt Widgets, OpenGL Widgets and Svg, KDDockWidgets | The main window, its docks and menus, the ribbon and Quick Commands, the Layers panel, the viewports, file import and export, the run of Blender, the theme and the icons, the languages, and Qt object ownership |
| `lilivy` | executable | `lilivy_ui` | The application: `src/app/main.cpp` |
| `lilivy_ui_tests` | test executable | `lilivy_ui`, QtTest | Tests for `ui`, run headless, each on an Xvfb server it starts |
| `lilivy_fake_blender` | test executable | Qt Gui | A stand-in for Blender, which the tests of `ui` run in its place |

## Key data flow

The intended main path, for orientation: a **command** in `ui` → a
`geometry` operation returning `std::expected<Shape, GeometryError>` → the
document stores the shape → `geometry` tessellates it to a mesh → the `ui`
viewport draws the mesh.

The rendering path: the `render` command → `render_order` picks what the
picture shows → a job meshes copies of those shapes and `render` writes the
scene → `RenderRun` runs Blender on it, as a separate program (ADR028) → the
Render dock shows each picture so far, and the finished one.

The edit path, as built: a widget (the Layers panel, the Edit menu, and
later a command) makes a `geometry::Edit` → `DocumentController::push` →
`Document::push` → `core::UndoStack` applies the record to the layers and
the model, or returns why not → the controller emits `changed` (or
`rejected`, shown in the status bar) → the main window hands the viewports
the model's `visible_items` as `SceneItem`s, which refer to the model's
meshes and edges rather than copy them, and each viewport reads only the
objects that are new or changed; the Layers panel re-reads the table. Undo
and redo take the same path from the stack onward. A command that changes
several objects, `delete` among them, pushes them as one `Edit::group`.

An import takes the same path, from a job (ADR024's amendment): the main
window refuses at once a file of a kind it does not read, or an STL file
bound for a locked current layer (`ui::unimportable`), copies the layer
table, and starts the job "Import". On the worker, `ui::import_file`
reads the file through `geometry::import_step`, `import_stl` or
`import_3dm` (openNURBS, called only there), then builds one
`Edit::group` that adds each layer the file names and the document lacks
(in the colour of its first object, since objects are drawn in their
layer's colour), then each object on its layer, meshed for display there;
the ids the new layers will get are known before the group is applied
(`LayerTable::next_id`), and the document, busy meanwhile, keeps the
table the job was given. The landing pushes the group, so one Ctrl+Z
takes the objects and the layers away, and says in the status bar what
was left out of a Rhino file or done to an STL mesh (`Import::notes`). An
export reads the model and writes the file; it changes nothing. A STEP or
STL export runs on the UI thread; a `.3dm` export (`ui::exports_as_job`)
runs as the job "Export", on isolated copies of the shapes
(`ui::export_objects`), into a folder beside the file that the landing
moves into place, so that a cancel leaves the file that was there.

Reading a `.lilivy` file (`geometry::load_document`, in the job "Open", whose
landing puts the document in the open one's place) takes the edit path
too, on a new `Document`: the reader checks the container and the
manifest, reads and checks every shape, and only then pushes edits, in an
order a locked layer cannot refuse — layer 0 renamed and recoloured, the
other layers added, the objects added (each meshed for display; a gem
only once its solid is the gem's, `is_solid_of`, ADR022), then
visibility, locks and the current layer. The layer table and the records
check what the file says as they check an edit in the editor. The
document then forgets those edits (`Document::clear_history`) and is
marked clean (`mark_clean`, which `is_clean` compares with the undo
stack's position, so an undo back to a saved state is clean again).
Saving writes beside the file, flushes that to the disk and renames it over
the file (`detail::replace_file`, ADR021), as every export does.

The model is edited directly, with no feature history (ADR013): an
operation makes new shapes from the shapes it is given, a sub-shape id is
valid only for the shape value it was read from, and undo is the only way
back.

## Why it is shaped this way

- **Valgrind is a gate** (ADR008). It slows a program twenty- to fiftyfold,
  so the code most worth checking for memory errors — the domain logic — must
  be testable without loading a kernel.
- **OpenCASCADE's error model is not ours.** Containing its exceptions and
  handles in one layer is what lets the rest of the code follow the safe
  subset.
- **Long operations leave the UI thread.** Booleans on a pavé ring take
  seconds; `geometry` not knowing Qt, and a worker handed only isolated
  copies, is what makes it safe to run them on one (ADR024; the booleans
  and cutters run there).

## What this architecture refuses to do

- **Its own geometry kernel — never.** Robust NURBS booleans, offsets and
  fillets are decades of work (ADR007).
- **Plug-ins and scripting — not yet.** They would be a second API surface
  to keep stable and to keep safe; see [ROADMAP.md](ROADMAP.md).
