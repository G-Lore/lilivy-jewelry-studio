# Rendering

How to make a picture of a design, and then, for whoever works on the code or
doubts a colour, what the renderer is told and where each value comes from.

## Making a picture

Pictures are made by [Blender](https://www.blender.org/download/), a free
program that Lilivy runs but does not include: install version 5.3 or newer.
Lilivy looks for it by itself. To see which one it found, press **Test** in the
Render dock; to choose one, press **Locate...**, and that one is used from then
on, and no other.

Press **Render** on the ribbon's Render tab, or type `render`. The Render dock
opens at the right, says what is in the picture, and shows it as it clears.
Go on with the design meanwhile: the picture is of the design as it was when
the render began. **Stop** ends it and keeps the picture so far.

What is rendered is every object that has a surface, on every visible layer,
in its own metal or stone. Hide a layer to leave it out. An object with no
metal of its own is shown in the alloy the design uses most, or the one chosen
in the dock, and the dock says how many there are; curves are left out, and
counted too.

| In the dock | Words for `render` |
|---|---|
| View: whose camera takes the picture | `perspective`, `top`, `front`, `right` |
| Size, in pixels | `1600x1200`, or any other from 4 to 8192 a side |
| Quality: Draft to place things, Good, Final to publish | `draft`, `good`, `final` |
| Lighting | `white-studio`, `dark-studio`, `soft-daylight` |
| Backdrop | `floor`, `transparent` |
| Finish, of every metal in the picture | `polished`, `satin` |
| Plain solids: the metal of objects with none | `auto`, or an alloy as for `metal`: `18k-white` |

The words go in any order, and hold for that picture alone; what is not said is
as the dock is set. A name that ends in `.png` is where the finished picture is
written, if no file has that name yet; without a folder it goes to the one
Lilivy was started in, so give the whole path to be sure:

```
render final 3000x3000 dark-studio "ring front.png"
```

A picture frames what a view of its shape would show, so one much wider or
narrower than the view shows more or less at the sides.

**Save As...** writes the last picture as `.png`; or, with a name in `.blend`,
the whole scene, to go on with in Blender: its meshes, materials, lights and
camera. Its objects are numbered, without the names of the design's, and nothing
done in Blender comes back.

## Making many pictures

**Batch**, at the foot of the Render dock or on the ribbon, makes many pictures
one after the other, and writes them to a folder with nobody there:

- **Views and metals:** every view ticked, in every metal ticked. A metal takes
  the place of every metal in the picture, and of no stone; *The design's own*
  is the design as it is. The design itself does not change.
- **Turntable:** from 2 to 360 pictures all the way round the design, each a
  step further round from the view chosen above. It is the camera that goes
  round, under lights that stay where they are.

Everything else about each picture is as the rest of the dock is set. The dock
shows the names of the files before anything is made:
`ring-top-18k-white.png`, `ring-turntable-001.png`, for a design saved as
`ring.lilivy`.

Each picture is in the folder as soon as it is finished. One that fails is
told of, and the rest are still made. One that cannot be written, because
another program has its file open, say, is tried again at the end. **Stop** keeps those that are finished,
and so does closing the window. A file that is there already is written over
only if you say so when asked; one that comes to be there while the batch runs
is kept, and its picture is not written. If Blender itself crashes the batch
ends there, with what it had made. The computer must stay awake: Lilivy does
not keep it from sleeping.

| Typed | What it makes |
|---|---|
| `batch` | as the dock is set |
| `batch top front auto 18k-white "C:/pictures"` | two views, each in the design's own metal and in 18k white |
| `turntable 36 draft front "C:/pictures"` | 36 quick pictures round the design |
| `turntable replace` | as the dock is set, over the files that are there |

The words are those of `render`, but for its file, in any order. A folder is
known by a slash in it, and must exist. For `batch`, views and metals typed
replace the ones ticked; for `turntable`, a metal is that of plain solids, as
for `render`. Without `replace`, a batch that would write over a file is
refused.

The rest of this page is what `lilivy_render` tells the renderer.

It is the metals and gems
(`src/render/include/lilivy/render/optics.hpp`), with where each value comes
from, and the scene around them (`scene.hpp`). A value with no published
source is marked **the project's choice**: it was picked by eye and is there
to be corrected. Why the renderer is Blender, and how it is run, is in
[ADR028](architecture-decisions/adr028-blender-as-a-separate-program.md).

Colours are linear light in the sRGB primaries (Rec. 709, D65), not the
encoded values a colour picker shows.

## The studio

A design is lit and framed by its own size: lengths below are in radii, the
radius being that of the sphere around the design's bounding box, and every
light points at the centre of that box. So a ring and a bracelet come out
alike. +X is to the right, −Y toward the front and +Z up, as in the Front
view. Every number is **the project's choice** (`src/render/src/studio.cpp`).

| Rig | Lights (place from the centre; width × height; radiance) | Light from everywhere | Background | Floor |
|---|---|---|---|---|
| White studio | (−2.8, −2.2, 3.6); 2.5 × 2.5; 6<br>(3.4, 1.5, 2.7); 1.55 × 3.7; 5 | 0.25 | 0.90 | 0.80, roughness 0.35 |
| Dark studio | (−3.0, −1.2, 2.4); 1.0 × 4.0; 13<br>(3.0, −0.4, 2.2); 1.0 × 4.0; 9<br>(0, 1.6, 4.2); 3.0 × 1.2; 8 | 0.07 | 0.015 | 0.02, roughness 0.25 |
| Soft daylight | (−4.2, −1.8, 2.4); 3.4 × 3.4; 7, coloured 1.0, 0.90, 0.76 | 0.32, 0.38, 0.47 | 0.72, 0.78, 0.86 | 0.80, 0.79, 0.77, roughness 0.6 |

- The white studio's two softboxes are those of the pictures ADR028 was
  accepted with, put in radii of the ring they showed.
- The lights show in the metal and in the stones, and are hidden from the
  camera. The light from everywhere is what the design sees where there is
  nothing; the camera sees the background there instead.
- **Seamless floor:** a level floor 0.002 radii under the design, whole out to
  1.5 radii and fading into the background by 8. It has no underside: a view
  from below looks through it, and a level one meets no edge.
- **Transparent:** no floor, and the picture is see-through around the
  design.

## The picture

- **Finish**, one for every metal of a picture: polished is a roughness of
  0.05, satin 0.32 (the project's choice).
- **Quality:** Draft is 32 samples a pixel, Good 256 and Final 1024, in
  batches of 32, denoised.
- **Framing:** a picture shows what a viewport of its shape shows. The field
  of view is the vertical one whatever the shape, so Blender's sensor fit is
  set to vertical.
- **Shading:** a mesh with normals is smooth, with those normals; one without
  is flat, triangle by triangle, as a stone's facets are.
- **Colours on the screen** go through Blender's `Khronos PBR Neutral`, not
  its default, AgX: it keeps a metal's colour close to the one in the table
  below. The pictures ADR028 was accepted with used it.
- The other settings (bounces, clamps, no glossy blur) are ADR028's.

## The files

`write_scene` fills a folder, and
[`render_scene.py`](../src/render/scripts/render_scene.py), put beside the
files, renders it inside Blender. Lengths are in millimetres, one to a Blender
unit, and every place is taken from the centre of the design's bounding box:
the files and Blender keep them in single precision, which far from the origin
is too coarse for a ring.

- **`scene.json`**, written last:
  - `format`: 1. The script refuses any other.
  - `samples`, `batch`: samples a pixel, and how many at a time.
  - `transparent`, `surroundings`, `background`, `floor` (or `null`), `lights`:
    the studio above.
  - `metal_roughness`.
  - `objects`: for each, how many `positions` and `triangles` its file holds,
    whether it holds `normals`, and either `metal`, a colour, or `gem`: its
    `ior`, its `abbe` number, and the `colour` and `density` of Blender's
    Volume Absorption, by which a channel falls by exp(−density × (1 − colour))
    a millimetre.
  - `shots`: for each, `width` and `height` in pixels, a `metal` colour for
    every metal object in place of its own (or `null`), and its `camera`: the
    `eye`, the directions `sight` and `up`, the clip distances `near` and
    `far`, and either `fov`, the vertical field of view in radians, or
    `height`, what an orthographic camera shows from top to bottom.
- **`obj<n>.bin`**, for the object at place `n`, counted from 0: its positions
  (three 32-bit floats each), its normals (likewise) if it has any, and its
  triangles (three 32-bit indices each), lowest byte first.

They hold no text of the design's: no name, layer or path.

The script makes `shot<n>.png` for shot `n`, and rewrites it, always whole,
with the picture so far as the batches come in, spending on that about a tenth
of the time. On Windows a file that another program holds open cannot be
replaced: a picture so far is then skipped, and a finished one waits as
`finished<n>.png` until every shot is made, and is read there meanwhile. If the
file is still held half a minute later, the script says that the shot has
failed, and leaves its picture there. A shot that fails, for that or anything
else, stops none of the others: the script says which and why, makes the rest,
and ends with an error. The lines it prints are described at its top. With
`-- --blend <n>` it saves `scene.blend` instead, showing shot `n`, and renders
nothing.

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
