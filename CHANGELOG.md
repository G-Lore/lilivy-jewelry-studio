# Changelog

All notable, user-visible changes to Lilivy Jewelry Studio are documented here.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).

Section headings will be named for released versions, numbered with
[Semantic Versioning](https://semver.org/); nothing has been released yet.

Headings within a section, in this order, omitting any that are empty:
`Added`, `Changed`, `Deprecated`, `Removed`, `Fixed`, `Security`.

## [Unreleased]

### Added

- **Lilivy opens a main window.** The `lilivy` program shows the design in a
  central area surrounded by dockable panels: Quick Commands, Recent, Layers,
  Properties, Command and, once opened, Render. **View** closes a panel, and
  reopens a closed one where it was.
- **Four viewports.** The central area shows the model from the Top, Front,
  Right and in Perspective, shaded with the edges of its shapes drawn. Lilivy
  starts with an empty document. Drag with the middle mouse button
  to orbit the Perspective view, or with Shift held to pan it; in the other
  views the middle button pans. The wheel zooms. Double-click a view to fill
  the area with it, and again to bring the four back. The viewports need a
  GPU with OpenGL 4.5.
- **Layers, and undo.** The Layers panel lists the layers: add one, remove the
  selected one, rename it (double-click its name), pick its colour
  (double-click its swatch), hide or lock it (click its eye or its padlock,
  or press Space on it), and make it the current layer, where new objects go
  (the tick button above the list, or a double-click on its tick cell). Objects,
  curves included, are drawn in their layer's colour, and a hidden layer's
  objects are not drawn. Every change can be undone with **Edit > Undo**
  (Ctrl+Z) and redone with **Edit > Redo**
  (Ctrl+Y or Ctrl+Shift+Z). A change that cannot be made, such as removing a
  layer with objects on it, says why in the status bar.
- **The command line.** Type commands in the Command panel and press Enter:
  `box <x> <y> <z>` adds a box to the current layer, `undo` and `redo` step
  through the history, `layer new <name>` and `layer current <name>` add a
  layer and make one current, and `zoom extents` fits the viewports to the
  model. Lengths are in millimetres, with or without `mm`. Put a name with
  spaces in double quotes (`layer new "Side stones"`). The start of each word
  is enough when no other command shares it (`z e` is `zoom extents`), and
  case does not matter. Tab completes a command's name, and Up and Down
  recall earlier commands. A mistake is marked with a caret under the place
  where it was found. Every change a command makes can be undone like any
  other, with `undo` or Ctrl+Z.
- **Selecting and deleting objects.** Click an object in any viewport to
  select it, or near one of its edges; Shift-click adds an object to the
  selection, Ctrl-click takes one out, and a click on empty space or Esc
  clears it. **Edit > Select All** (Ctrl+A) selects every object you can
  see on an unlocked layer. Selected objects are drawn highlighted in every
  view. Objects on hidden or locked layers cannot be selected. The `delete`
  command removes the selected objects, all in one step that Ctrl+Z undoes;
  `select all` and `select none` do what the menu does.
- **Curves and curved solids from the command line.** Points are typed as
  `x,y,z`, or `x,y` on the ground plane, each coordinate a length with or
  without `mm` and no spaces between them. `line <from> <to>`, `arc <start>
  <through> <end>` and `rectangle <corner> <opposite>` draw what they say;
  `circle <centre> <radius>` and the rectangle lie flat, in the plane the Top
  view looks at. `polyline` and `curve` take any number of points (a curve
  passes smoothly through each); end on the first point again to close
  either one. `sphere <centre> <radius>`, `cylinder <base> <axis> <radius>
  <height>`, `cone <base> <axis> <base radius> <top radius> <height>` (one
  radius may be 0, for a point) and `torus <centre> <axis> <major> <minor>`
  make solids; the axis is typed as a point, the direction it points in.
  Sizes run from one micrometre to a metre, and no coordinate may be more
  than a metre from 0; anything outside, or two points in the same place,
  is refused with the reason. With the new commands, `l`, `re` and `s` no
  longer name `layer`, `redo` and `select` on their own: type `la`, `red`
  and `se`.
- **Sweeps.** Select curves, in order, and turn them into surfaces, or
  into solids where they are closed and flat: `extrude <vector>` moves each
  selected curve along the vector (`extrude 0,0,4`), and `revolve <axis
  point> <axis> <degrees>` turns each about an axis, by a whole number of
  degrees up to 360. `sweep one` carries profiles along a rail: select the
  rail first, then the profiles. `sweep two` carries one profile along two
  rails, turning and scaling it so that it keeps touching both: select the
  two rails, then the profile, which must be closed and flat. `loft`
  stretches a smooth surface through two sections or more, all closed or
  all open, in the order you picked them. The curves you selected stay,
  and the result goes on the current layer. A command given the wrong
  number of curves says what it wants.
- **Booleans.** Select solids and combine them into one: `union` joins two
  or more; `difference` takes from the first one you picked every one you
  picked after it; `intersection` keeps what two solids share. The solids
  you picked are replaced by the result, which takes the name and the layer
  of the first of them, and Ctrl+Z brings them all back in one step. Faces
  closer than a micrometre count as touching, and faces left lying on one
  surface are joined, so two boxes side by side become one box. A curve is
  refused, and so is a result with nothing in it, such as the intersection
  of solids that do not overlap. With the new commands, `u` and `d` no
  longer name `undo` and `delete` on their own: type `und` and `de`.
- **Fillets and chamfers.** Select one solid and type `fillet <radius>` to
  round its edges, or `chamfer <distance>` to bevel them. The command then
  waits for edges: click near an edge in any viewport to pick it, drawn in
  orange, and click it again to let it go. Press Enter to round or bevel
  the picked edges, in one step that Ctrl+Z undoes; the solid keeps its
  name, its layer and its place in the selection. Esc cancels, and so does
  changing the selection or the model meanwhile. A size outside one
  micrometre to a metre is refused before you pick anything; one the faces
  beside an edge cannot take is refused when you press Enter, and the
  edges stay picked, so you can let one go and try again. Of two edges
  that line up on the screen, a click picks the one nearer you, and never
  one hidden behind a face.
- **Points from clicks, snapped to the model.** Type a command without its
  arguments (`circle`, `line`, `polyline`, `cylinder`, …) and it asks for
  each in turn by name: "Centre point:", "Radius:". Type the answer, or
  for a point click in a viewport: the point snaps to the model when the
  cursor is near an end of an edge, its middle, a circle's centre or
  quadrant, a lone point, or anywhere along an edge (End, Mid, Centre,
  Quad, Point, Near), and otherwise lands on the plane the view looks at,
  the ground for Top and Perspective. Before you click, a small square
  shows where the point will go, named for what it snaps to. A polyline
  or a curve takes points until you press Enter. A direction, such as a
  cylinder's axis, is typed. A double-click, which fills the area with a
  view, adds no point. Esc cancels, and nothing is
  added until every argument is in. Commands typed in full work as
  before.
  The **Osnap** buttons above the command line turn each kind of snap on
  or off, and Lilivy remembers your choice.
- **STEP and STL files.** **File > Import** reads a STEP file (`.step`,
  `.stp`) or an STL file (`.stl`) into the document, in one step that
  Ctrl+Z undoes. A STEP file's objects keep their names and go on the
  layers the file names; a layer the document lacks is added, in the colour
  of its first object. An STL file becomes one object on the current layer,
  a solid when its triangles close (one per closed part); files of more
  than 50,000 triangles are refused. **File > Export Selected** and **File > Export All** write STEP,
  with each object's name, layer and layer colour, or binary STL. A file
  that cannot be read or written says why in the status bar.
- **Saving and opening designs.** **File > Save** (Ctrl+S) and **Save As**
  (Shift+Ctrl+S) keep a design in a `.lilivy` file, Lilivy's own, with its
  layers (their colours, visibility and locks), the current layer and every
  object; **File > Open** (Ctrl+O) reads one back, and **File > New**
  (Ctrl+N) starts an empty design. The undo history is not kept. The
  window's title names the file, with a `*` while there are changes not
  saved, and New, Open and closing the window ask whether to save them
  first. Open only files from sources you trust.
- **Metals and casting weight.** Select objects and type `metal <alloy>` to
  cast them in one of twelve alloys: `24k`, `22k-yellow`, `18k-yellow`,
  `18k-white`, `18k-rose`, `14k-yellow`, `14k-white`, `14k-rose`,
  `10k-yellow`, `sterling-925`, `platinum-950` or `palladium-950`;
  `metal none` makes them plain again. The Properties panel shows the alloy
  and what the selected metal solids weigh cast, in grams (the model's
  volume times the alloy's density, with nothing added for sprues). A
  `difference` keeps its target's metal; a `union` or an `intersection`
  keeps the metal whichever object was picked first, and takes the name
  and layer of the metal one, so a part united into a shank is still the
  shank. Uniting two alloys is refused, naming both. Moving, filleting or
  saving keeps the metal.
- **Gems.** `gem <cut> <size> [material] [depth] [angle]` sets round
  brilliants (`gem round 6.5`), the oval, pear, marquise, cushion and
  heart brilliants (`gem oval 7x5`), the emerald, asscher, baguette and
  princess step cuts, and round and oval cabochons
  (`gem round-cabochon 8 quartz`) of 0.5 to 30 mm on the surfaces you
  click, one per click, until Enter or Esc: each sits on the exact
  surface, its table facing out along the surface's normal (marked by a
  short line under the cursor), sunk by `depth` and turned by `angle`
  about that normal. A typed point sets one table up instead. Each stone
  is its own undo step. Gems go on a Gems layer that it makes if the
  document has none, named for its cut, size and material
  (`Round 6.50 mm Diamond`, `Oval 7.00 x 5.00 mm Diamond`); the material
  is `diamond` unless named, one of fourteen such as `ruby`, `sapphire`
  or `moissanite`. A round brilliant or round cabochon takes one
  diameter; any other cut a length and a width, or one size as its
  length, its width from the cut's usual ratio (an oval is 1.45 times as
  long as wide, an emerald 1.4); `gem` says how long a cut may be when a
  stone is longer. The command line gives its estimated weight in carats, and the
  Properties panel shows a selected gem's cut, size, material,
  proportions (a cabochon's dome) and carat weight. The button is on a new Gems tab of the
  ribbon. A gem can be moved, rotated and scaled, but union, difference,
  intersection, fillet, chamfer and `metal` refuse a selection that holds
  one: a stone keeps the shape of its cut and is never metal. Files saved
  now are format version 4, which keeps each gem; older files still open, and
  a gem in one takes the facets its cut is given now.
- **Cutters.** Select gems and type `cutter` (or press Cutter on the Gems
  tab) for a cutting solid round each: the whole stone with at least 0.05 mm to
  spare round its girdle and under its pavilion, a straight wall rising 2
  mm above it, and a hole below, half the stone's width across. The
  cutters, named for their gems (`Cutter — Round 6.50 mm Diamond`), go
  on a Cutters layer that it makes if the document has none, all in one
  undo step. Then select the metal and the cutters, in that order, and
  type `difference` to cut the seats; or, with no cutters, select the
  metal and the gems and use Cut Gems. A cutter is a plain solid: moving
  its gem later leaves it where it was. A selection with anything but
  gems in it is refused.
- **Cut Gems.** Select the metal, then the gems to seat in it, and type
  `cut gems` (or press Cut Gems on the Gems tab): each gem's cutter is
  made and taken out of the metal in one step, which one Undo takes back.
  The metal keeps its name, layer and alloy; the gems stay where they
  are, and no cutter is left behind. A gem picked first, or anything but
  gems after the metal, is refused by name; if no gem touches the metal,
  nothing is cut and the command is refused. Typed `cut` is now this
  command's first word: type at least `cutt` for `cutter`. Where the seats
  leave metal thinner than 0.025 mm, too thin to make, between two of them or
  at a side, the log says so and how much further apart the stones need to
  be at least; `pave` does too.
- **Prong heads.** Select gems and type `head` (or press Head on the new
  Settings tab): each gem gets a prong head, its prongs standing round the
  girdle and touching it, a gallery rail below joining them, all one solid
  named for its gem (`Head — Round 6.50 mm Diamond`) on a Settings layer
  it makes if the document has none, in one undo step. A stone takes 4
  prongs under 6 mm wide and 6 from 6 mm if round or oval, 6 if a pear,
  marquise or heart (one on each point), 4 if a cushion or a step cut (one
  on each corner), of a 0.6 to 1.0 mm wire by its width; `head 6 0.8`
  asks for six prongs of 0.8 mm wire instead, their tips and feet
  following the wire. The head is plain until
  united with a metal shank or given an alloy with `metal`, and keeps no
  link to its gem. The numbers and their sources are in
  [docs/settings.md](docs/settings.md).
- **Gems along a curve.** Select the object to set stones on, then a
  curve lying on it or near it, and type `gems along round 1.5 0.2` (or
  press Gems Along on the Gems tab): a row of 1.5 mm round diamonds is
  set along the curve, 0.2 mm apart at their girdles, each on the
  object's surface nearest the curve with its table facing out and its
  length along the curve, in one undo step. An open curve takes as many
  as fit from its start; a closed one the most that fit, the gaps evened
  out round it. A material and a depth may follow, as for `gem`
  (`gems along round 2 0.3 ruby 0.1`). The log says how many were set
  and how near the nearest two neighbours' girdles come. On a surface that is not a
  solid, the whole row faces the side the curve is on. Where setting the
  stones on a curved surface or sinking them would bring them nearer
  than the gap, the row is spaced wider (round a closed curve, a stone
  fewer) so that neighbours keep it. Stones that are not neighbours, on
  a curve that doubles back on itself, are not checked.
- **Halos.** Select one gem and type `halo 0.8` (or press Halo on the
  Settings tab): a ring of 0.8 mm round stones of the gem's material is
  set about it, their girdles 0.15 mm from the gem's and from each
  other's, as many as fit with the gaps evened out, and the frame that
  holds them, a prong between each two neighbours and a rail below the
  stones, as one plain solid named `Halo — <the gem's name>` on the
  Settings layer, all in one undo step. `halo 0.8 0.2` asks for 0.2 mm
  gaps. Any of the library's cuts can be the centre: the ring follows
  its outline, round a pear's point and over a heart's cleft. The
  numbers and their sources are in [docs/settings.md](docs/settings.md).
- **Pavé.** Draw a closed flat curve beside a piece, over the part to
  cover: seen square to the curve, what it encloses is the region. Select
  the piece, then the curve, and type `pave round 1.0 0.15` (or press Pavé on
  the Settings tab): 1 mm round diamonds are packed over the region,
  their girdles 0.15 mm apart and from the curve, each sunk flush in a
  seat cut for it, with beads of metal raised between them to hold them.
  The piece keeps its name, layer and metal, the stones go on the Gems
  layer, and Ctrl+Z takes it all back in one step. On a curved surface
  the stones are spread a little wider so that they keep the gap. The log
  says how many stones were set, how many of those laid out were
  dropped, and how near the nearest two come. The numbers and their
  sources are in [docs/settings.md](docs/settings.md).
- **Long operations run in the background.** `union`, `difference`,
  `intersection`, `cutter`, `cut gems`, `head`, `gems along`, `halo` and `pave` now compute while the window
  stays live: the status bar shows what runs, a progress bar and a Cancel
  button, and Esc cancels it too, adding nothing. Meanwhile the views, the camera,
  the selection and Properties still work, but nothing that would change
  the design does: a command that would is refused with "Busy: … — Esc
  cancels", Undo and Redo are off, the gumball is hidden, and New, Open
  and Import say the same before asking anything. Closing the window
  cancels the operation first, then closes.
- **Ring shanks.** On the new Rings tab, `ring shank us 7 comfort 3 1.8`
  makes the band of a ring: its size in US (`us 7.25`), UK (`uk N1/2`),
  ISO 8653 (`iso 54`, the inside circumference in mm) or Japanese
  (`jp 14`) sizes, one of six profiles (`half-round`, `comfort`, `flat`,
  `flat-comfort`, `knife-edge`, `court`), and its width and thickness in
  mm. Give a top width and thickness as well (`... 3 1.8 5 2.2`) and the
  band widens from the bottom to the top. The finger runs front to back,
  so the Front view looks through the ring. `ring rail` and
  `ring profile` give the circle inside a ring and a profile's curve, for
  sweeps of your own.
- **STL for printing.** **File > Export for Printing…** writes the
  selection, or every solid when nothing is selected, as an STL file a
  printer or a casting house can use. It asks for the deflection (5 µm by
  default) and a shrinkage allowance in per cent: the file is scaled up
  so that, shrunk by that much, the cast piece is the size designed (by
  1/0.98 for 2 %). Gems
  are left out: they are set, not cast. The file is written only when
  every object selected is a closed solid and no solid overlaps another
  (union them, or leave one out); otherwise the status bar says why.
  Tick **Unite overlapping parts** in its dialog (off by default) and
  solids that overlap are written instead as one closed part each, their
  union, while the design stays as it is; solids that only touch stay
  apart. A message then gives the triangles, how many overlapping parts
  were united, the volume, the size and what the metal weighs cast: once
  parts are united, the union's weight when they are all one alloy, and
  otherwise about what the metal parts weigh one by one.
  The file is written in the background while Lilivy stays free; Esc
  cancels it.
- **Moving, rotating and scaling.** Select objects and type `move <x,y,z>`
  to move them by that vector, `scale <factor>` to scale them about their
  centre, or `rotate <angle>` to turn them about their centre, in degrees
  counter-clockwise (`90deg` works too), square to the view you last
  pointed at; `rotate <angle> <point> <direction>` turns them about an
  axis of your own. Each is one step that Ctrl+Z undoes.
  While objects are selected, every view shows a gumball at their centre:
  drag one of its arrows to move them along that axis, a ring to turn
  them, a square to scale them. They follow the cursor, snapping to the
  other objects; Esc cancels, and letting go of the button makes it one
  step that Ctrl+Z undoes.
- **A look and icons of its own.** The whole window is in Lilivy's colours,
  the same on Linux and Windows, with the viewports close to a
  neutral grey so that gold, white metal and gem colours read true. The
  Layers panel and the panels' title bars use Lilivy's own icons, and the
  Osnap buttons are toggles that show when they are on.
- **Five colour themes.** **View > Theme** changes the whole window at once,
  views and icons included, to Green (Lilivy's own, and the first start's),
  Dark, Light, Gray or Blue, and the choice is remembered.
- **Lilivy in five languages:** English, Spanish, French, and the Portuguese
  of Brazil and of Portugal. Menus, buttons, tooltips, messages and the
  questions in dialogs are in the system's language when it is one of them,
  and in English when it is not. **View > Language** changes it: Lilivy
  keeps the choice, and offers to restart at once and open the design again.
  The commands typed in the Command panel stay in English in every language,
  so an instruction written for one works in all. New objects and layers are named in the
  language in use, and a design begun in one language goes on in another: a
  gem lands on the "Gems" layer that is there. The reasons a command, an
  import or an export gives for a failure are translated too; only the
  details of what is wrong inside a file being opened or imported, and what
  another program or library reports (the modeling kernel, Rhino's library,
  Blender), stay as they are given, mostly in English.
- **A design named on the command line is opened:** `lilivy ring.lilivy`.
- **One bar at the top of the window, on Windows.** The menus, the design's
  name and the window's buttons share one bar in the theme's colours, in
  place of the system's title bar over a menu bar. Moving, resizing and
  snapping the window, Windows 11's snap layouts included, are still left to
  Windows. To have the system's title bar back, set the text value
  `frame` to `system` under
  `HKEY_CURRENT_USER\Software\Lilivy\Lilivy Jewelry Studio\window` in the
  registry, and start Lilivy again. The dialogs' title bars take the theme's
  colours on Windows 11.
- **The same title bar on Linux.** Drag the bar to move the window,
  double-click it to maximise or restore, and drag an edge or a corner to
  resize. On a desktop that does not let a window without a frame of the
  system's be moved, Lilivy goes back to the system's frame at the first try.
  To have that frame always, add a section `[window]` with the line
  `frame=system` to `~/.config/Lilivy/Lilivy Jewelry Studio.conf`, and start
  Lilivy again.
- **Lilivy has its icon**, on its windows and on `lilivy.exe`.
- **A ribbon and Quick Commands.** Every modeling command is also a button,
  with an icon of its own. The ribbon at the top groups them under Curve,
  Surface, Solid, Transform, Gems, Rings, Settings, Render and View tabs,
  and remembers the tab last shown;
  in a narrow window the buttons that do not fit are listed under a chevron
  (»). The Quick Commands panel, on the left, holds 25 of the most used,
  undo, redo and the selection ones included. A button runs its command
  just as typing its name in the command line does (the gem, ring and setting
  buttons open a form, below): the command asks for
  what it needs there, the panel reopens if it was closed, and the tooltip
  shows the name to type. The panels are laid out anew: Quick Commands on
  the left, Layers over Properties on the right, and the Command panel
  under the viewports. **Edit > Delete** (Del) deletes the selection; in
  the command line Del deletes the selection only when nothing is typed,
  and while a command waits for its input Del deletes nothing.
- **Forms for the ring buttons.** **Shank**, **Ring Rail** and **Ring
  Profile** on the Rings tab open a form in the Properties panel: choose the
  scale, the size and the profile from lists, set the width and the
  thickness, and press **Create** (or Enter). Tick **Different at the top**
  for a band that tapers. Changing the scale keeps the ring: US 7 becomes
  ISO 54. If the ring cannot be made, the form stays open and says why; once
  it is made, the next one starts from the same values. **Close** or Esc
  leaves the form. The command it ran is in the Command panel's log, and can
  still be typed.
- **Forms for the gem and setting buttons.** **Gem**, **Gems Along**,
  **Cutter**, **Cut Gems**, **Head**, **Halo** and **Pavé** open a form too,
  with nothing selected first: it lists what it needs, such as the metal and
  the gems, and names each as you click it, in any order. While it is open a
  plain click adds what was clicked, with no Shift, or says why that does not
  go there; Ctrl+click lets one go. What was selected already is taken if it
  suits. A stone's size is its diameter, or its length and width for a cut
  that has both, the width following the length in the cut's usual ratio, or
  in yours once you set it. In **Gem**,
  press **Place**, click a surface for each stone, and **Done**: the panel
  counts them. A head's prongs and wire are the stone's own unless you tick to
  choose them. While a long one is made, **Stop** ends it and leaves the
  design as it was. The gumball is out of the way while any form is open.
- **Choosing the views.** Tabs under the viewports, Four Views, Perspective,
  Top, Front and Right, fill the area with one view or bring the four back,
  and follow a double-click; so do the `view four`, `view perspective`,
  `view top`, `view front` and `view right` commands, on the ribbon's View
  tab and in the **View** menu. Each view's name, in its corner, opens a
  menu: Maximise, Zoom Extents for that view alone, and Reset Camera, which
  puts an orbited or panned view back where it started. A view that cannot
  draw says so there in red.
- **The Properties panel.** It shows what is selected: the object's name,
  whether it is a solid, a closed curve, a curve or a surface, its layer,
  its size, a solid's volume in mm³, and how many triangles and edges draw
  it; for several objects, their count and totals. With nothing selected it
  sums up the document. Choose another layer in it to move the selection
  there, in one undo step.
- **Recent commands.** A Recent panel under Quick Commands lists the last
  twelve commands run, newest first; click one, or press Enter on it, to
  run it again.
- **A construction grid, and modeling aids in the status bar.** Each view
  draws a 200 mm grid on its construction plane, a line every millimetre
  (left out when zoomed far out) and every ten, with the plane's two axes
  through the origin, red across the view and green up it; **View > Show
  Grid**, also in each view's menu, hides it. The status bar's switches:
  **Osnap** turns every object snap off or back on, keeping the kinds you
  chose; **Gumball** hides the gumball; **Grid Snap** rounds a point
  clicked on the plane to 0.1, 0.25, 0.5 or 1 mm; **Ortho** keeps a
  clicked point in line with the command's last point, along one of the
  view's two axes. A snap to an object always wins over Grid Snap and
  Ortho. Beside them, the status bar shows where a click under the cursor
  would put a point, and the current layer. Lilivy remembers each switch.
- **Rhino files.** **File > Import** also reads Rhino `.3dm` files, from
  Rhino 2 to 8, in millimetres whatever the file's unit. Polysurfaces,
  surfaces, extrusions and SubD objects come in as solids where they
  close, meshes as an STL file's do, and curves as curves; blocks are
  taken apart, each object placed where its block puts it. Objects keep
  their names, and go on the layers the file names, by their
  full path (`Metal::Shank`); a layer the document lacks is added in the
  colour of its first object. What is never imported (points,
  annotations, hatches and the like) and an object that cannot be read
  are left out, and the status bar says what was. A block linked to
  another file is left out too: that file is never read. A file larger
  than 512 MiB is refused.
- **Rhino export.** **File > Export Selected** and **Export All** also
  write Rhino `.3dm` files, which Rhino 7 and later open, in millimetres.
  Solids and surfaces go out as surfaces and polysurfaces, curves as
  curves, each object with its name and colour and on its layer, nested
  as its path says (`Metal::Shank`). The file is written while the window
  stays live, with progress in the status bar, and Esc cancels it. An
  object Rhino
  would find invalid is named in the status bar and nothing is written; a
  file already there is replaced only once the new one is whole.
- **Rendering.** The `render` command, on a **Render** tab of the ribbon,
  makes a picture of the design with Blender, a free program you install
  yourself (5.3 or newer): polished or satin metal in each object's alloy,
  and stones that refract and disperse light. A new **Render** dock shows the
  picture as it clears, and sets its size, quality, lighting (a white studio,
  a dark one or soft daylight), backdrop (a floor or none), finish and view,
  which it remembers. You can go on with the design while the picture is
  made, and **Stop** keeps the picture so far. **Save As...** writes it as
  PNG, or the whole scene as a `.blend` file to go on with in Blender. Hidden
  layers are left out, and objects with no metal of their own are shown in
  the design's. Typed, `render` takes any of the settings, and a file to
  write: `render final dark-studio "ring.png"`. **Batch** makes many pictures
  into a folder, unattended: every view you choose in every metal you choose,
  leaving the design as it is, or a turntable of numbered pictures all the way
  round it. The names are shown first, a file already there is written over
  only if you say so, a picture that fails does not stop the others, and
  **Stop** keeps those that are done. Typed, they are `batch top front
  18k-white "C:/pictures"` and `turntable 36 "C:/pictures"`. The dock says
  where to get Blender, and **Locate...** chooses one. See
  [docs/rendering.md](docs/rendering.md).

### Changed

- **Numbers have a decimal point everywhere**, with no separator between
  thousands. In a system set to a language with a decimal comma, some were
  shown with a comma, which the command line does not take.
- **STL import is faster, and joins overlapping parts.** A closed STL file
  is no longer sewn triangle by triangle: its faces are joined as they are
  built, about three and a half times faster than before. Closed parts of
  one file that overlap come in as one solid, while parts that only touch
  stay apart, and a part inside another wound inward, as a hollow
  casting's inside is, becomes a cavity of it.
  A closed part with a triangle turned the wrong way is now refused, and
  the message says which part. A file whose triangles do not close is
  sewn, as before. The limit of 50,000 triangles is unchanged.
- **STEP import is safer with files from others.** A STEP file larger than
  256 MiB is refused before it is read. The names a STEP file gives its
  objects and layers are cleaned: what is not valid text shows as �,
  control characters and right-to-left overrides are dropped, so that no
  name in a list reads as another, and a name is cut at 1,024 bytes.
- **Import runs in the background.** **File > Import** reads a STEP, STL
  or Rhino file while the window stays live: the status bar shows the
  import with a Cancel button, and Esc cancels it too, adding nothing.
  Meanwhile **File > Export Selected** and **Export All** are refused, as
  New, Open and Import already were while something runs, and so is a
  second import until the first ends.

### Fixed

- **A Rhino export no longer refuses a face that crosses its surface's seam.** A
  face of a closed surface, such as part of a tube or a ring from another
  program, that started before the surface's seam and ended after it refused
  the whole export.
- **A render keeps a crease inside a face sharp.** A file from another program
  can hold an L-shaped wall as a single folded face, which a render shaded as
  if it were rounded. It was never so in the views.
- **An STL file with a few triangles turned the wrong way imports.** They are
  turned to face as the rest do, and the status bar says how many. Such a file
  was refused. Meshes in a Rhino file, too.
- **An STL file can no longer freeze Lilivy with many edges on one line.** A
  mesh with a hole in it whose triangles overlap along a line could keep the
  import busy for hours, and Esc did not stop it. It is refused, and the status
  bar says why.
- **A mesh of many stones on a ring imports sooner**: with a thousand, in about
  three quarters of the time.
- **A hole near the edge of a ring leaves the ring's faces whole.** Some came
  out cut in slices, which a click or a fillet then met one by one.
- **`halo` says when its stones run into a head.** A head and a halo on one
  stone overlap at the usual gap, and nothing told of it.
- **A print of united parts says what it weighs.** With a plain prong head
  united into a gold shank, the metal's weight left the head out. It is now
  the weight of the united piece, and is only "about" where parts of
  different alloys overlap.
- **`cut gems` says which gems have no seat.** Gems that did not touch the
  metal were counted as seated.
- **A pavé cannot leave a loose bead.** Where the seats cut the metal apart,
  a bead that missed it could go unnoticed.
- **A row of gems faces one way over a sharp fold.** `gems along` on a sheet
  folded tighter than a right angle set the stones past the fold facing into
  it, and on an imported solid with a loose line beside it could turn a row
  into the metal. Esc also stops it while it works out the spacing.
- **Opening a design no longer freezes the window.** It is read in the
  background, with its progress in the status bar, and Esc or Cancel stops
  it. The design you had open stays until the new one is ready. Cancel stops
  a STEP import sooner, too.
- **A STEP file cannot freeze Lilivy by placing a part a billion times.** A
  small file can name a part twice in an assembly named twice, and so on. A
  file that places more than 10,000 parts, or nests its assemblies more than
  64 deep, is refused, and the status bar says why. So is a design or a part
  whose shape is built that way.
- **A short drag onto a nearby point moves the object.** Dragged by the
  gumball onto a point a few pixels away, an object showed itself there and
  jumped back on release.
- **Export for Printing ends a command that waits.** The command could finish
  nothing while the file was written, and took the first Esc, which should
  have stopped the export.
- **`polyline` and `curve` wait for a second point.** Enter after the first
  one ran the command with a single point, which failed and lost it.
- **A Rhino export says when Rhino renames a layer.** Rhino takes "gold" and
  "Gold" for one name, so the second of two such layers is written as
  "gold 02". Lilivy now tells you, in the status bar and the Command log.
- **What a Rhino import leaves out is told in words that agree**: "1 point,
  which is never imported", not "1 point, which are".
- **A layer's name can no longer keep a design from being saved.** A name
  pasted with a tab or a line break in it was taken, and every Save after it
  was refused. Such a name is now refused where you type it.
- **A file name that hides what it is no longer gets by.** A name can hold
  characters that show it in another order, so that a program reads as a
  picture. Lilivy leaves them out wherever it tells you a file's name, and
  out of the name an imported STL file gives its object; that name used to
  stop every later Save.
- **Designs and exports deep inside folders work on Windows.** A file whose
  full path came near 260 characters could not be saved or exported.
- **A crash or a power cut while you save cannot take your design.** Save and
  every export put the new file on the disk before it takes the old one's
  place, so what is there afterwards is the old file or the new one, whole.
  A shortcut (a symbolic link) you save through stays one, and a file of your
  own named like the design with `.tmp` after it is left alone; it used to be
  lost.
- **A pavé on a ring holds every stone.** On many ordinary rings `pave` and
  the Pavé form failed with "the union came out as an invalid shape", or set
  the stones with a seat not cut or a bead missing, and said nothing. The
  seats and the beads now all come out, on wide and thick shanks and with
  cabochons and step cuts too, and Lilivy looks at each before it sets them.
  Where stones less than 0.1 mm apart defeat it, it says so and asks for a
  wider gap.
- **Cutting seats for stones close together cuts every one.** `cut gems`
  could leave out the seat of a stone that all but touches its neighbour.
  It checks each now, and says when the stones stand too close.
- **`union`, `difference` and `intersection` are right for small parts on a
  ring.** A ball half sunk in a shank could take metal away instead of
  adding it.
- **Small cushions and hearts work.** Most cushions under 2.4 mm could not
  be added at all, and a heart under 2.5 mm could not be seated.
- **The chosen grid step can be read while Grid Snap is off.** It tells which
  step comes back when you turn Grid Snap on.
- **A curve on a pale or dark layer shows in every theme.** Where the layer's
  colour is lost on the view, as gold is in Light and ruby in Gray, the curve
  has a thin outline. The layer keeps its colour.
- **A hand resting on a touch screen no longer changes the window's frame**, on
  Linux, when you drag the title bar with the mouse.
- **Changing the language says so if Lilivy cannot start again.** The window
  went away with no word if the program's file had moved.
- **The window opens at the size it is meant to on Windows.** It could open a
  title bar higher.
- **A second click on the window's icon closes the system menu**, on Windows,
  as in any other window. It used to open it again.
- **An import can no longer give a design more than it can save.** An
  import that would give the design more than 1,000 layers or 100,000
  objects, more than a design file holds, is refused, and the status bar
  says why; before, it was added, and every Save after it was refused.
