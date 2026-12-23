# ADR028: Renders are made by Blender, run as a separate program

- Status: Accepted
- Date: 2026-12-22

## Context

ROADMAP rung M5 is a render studio: a finished picture of a jewel, with the
metal's colour, the gem's colour and visible fire. ADR007 planned
LuxCoreRender for it, "spectral, dispersion-aware". Read in their sources on
2026-12-22:

- **LuxCoreRender 2.11.2** draws a new wavelength at every refraction and
  multiplies RGB weights, so one path can enter a stone red and leave it
  blue (its issues #262, open since 2019, and #589). Usable only with one
  pass per wavelength, combined by us.
- **Mitsuba 3**'s `dielectric` takes one index: no dispersion.
- **pbrt-v4** is spectral, and publishes no binaries.
- **Blender 5.3** (November 2026) gave Cycles dispersion: an Abbe number on
  the Principled BSDF, and one wavelength kept along the whole path. Colours
  are otherwise RGB. The LTS, 5.2, has none of it. It has official
  installers for Windows and Linux.

Nobody here had rendered a gem with it, so it was measured first.

### What was measured

Blender 5.3.1, CPU only (Ryzen 7 5800XT, 16 threads), on geometry Lilivy
made: a 1.02 ct round brilliant (6.5 mm) in a prong head on a gold shank,
330,806 triangles meshed to 2 µm; two softboxes and a grey surround.

| Question | Answer |
|---|---|
| Time, 1000 × 1000, close on the stone | 14 s at 32 samples, 92 s at 256, 5 min 57 s at 1024 |
| Time, 1000 × 1000, the whole ring | 3 min 6 s at 1024 samples |
| Linux (WSL2) against Windows | the same: 19.2 s and 18.8 s for one picture |
| Cost of dispersion | none in time; at equal samples the stone's brightness noise is 1.4 times as high, and there is colour noise |
| Start-up, once files are cached | 0.4 s in WSL2, 1.3 s on Windows |
| Memory | 1.4 GB at most at 1000 × 1000 |
| Tint (a stone in an even white light) | none: channels within 0.1 % of the same render without dispersion |
| Light lost to the bounce limit, same test | 3.9 % at 8, 1.7 % at 16, 0.8 % at 32, 0.3 % at 64 |
| Blender's default clamp of indirect light (10) | takes 18 % of the blue out of the stone; a clamp of 3 darkens it by a quarter |
| Denoiser | keeps the fire: at 32 and more samples, colour within 8 % of a 1536-sample reference |
| Scale: one millimetre as 0.001 to 10 of Blender's units | the same picture |

The project's owner looked at the pictures and accepted them on 2026-12-22.

## Decision

**We will render with Blender 5.3 or newer, run in the background as a
separate program. Nothing of it is linked, shipped or downloaded by us.**
This amends ADR007.

1. **One fixed script of ours, with data beside it.** Lilivy writes meshes
   and a scene file; the script reads them, builds the scene and renders. It
   never changes with the design, and no text of the user's (a name, a
   layer, a path) goes into it or its arguments. This is the only Python in
   the repository.
2. **It is run apart from the user's own Blender:** `--background
   --factory-startup --offline-mode --python-exit-code 1`, arguments as a
   list, never through a shell. Add-ons and preferences cannot change a
   render. Nor can the environment: Blender reads `BLENDER_OCIO`, a colour
   configuration, in spite of those options, so no `BLENDER_` variable is
   handed on (added 2026-12-23).
3. **Meshes are built in the script** from arrays of positions, normals and
   triangles, with `normals_split_custom_set_from_vertices`. PLY import
   keeps the normals just as well (0.004° off on average either way), but
   ties us to an importer's options. A gem's facets are flat, with no
   normals of ours.
4. **A picture is rendered in batches of samples** (`use_sample_subset`,
   `sample_offset`, `sample_subset_length`), which the script merges. Cycles
   does nearly all of a background render's samples in one go, going from
   "Sample 1/256" straight to "Sample 256/256", so its own log says nothing
   useful of progress. Batches give the progress, the preview and a Stop
   that keeps what is done. Eight batches of 32 came out equal to 256 in one
   go (2 parts in a million), for 4 % more time. The script prints a
   progress line of its own after each, and Lilivy reads that, not Blender's
   log.
5. **Merging and denoising:** each batch is a multilayer EXR with the
   denoising passes and with `use_exr_interleave` on; without it Blender 5
   writes a part per pass, and its merge keeps only the first. Merge with
   `bpy.ops.cycles.merge_images`, then the compositor's Denoise node: the
   result equals a picture denoised by the render itself. The merge weighs
   each file by the total sample count it carries, not the batch's, so all
   batches are the same size.
6. **Settings:** no clamp, direct or indirect; no glossy blur (`blur_glossy`
   0); 32 bounces; caustics on; adaptive sampling off. Draft is 32 samples,
   Good 256 and Final 1024, all denoised.
7. **The version is asked for before use** (`--version`, whose first line is
   `Blender 5.3.1`), and one older than 5.3.0 is refused with a message.
8. **What the renderer is told of a material** comes from `src/render`
   (`lilivy_render`), a new layer beside `geometry` that depends on `core`
   and the standard library only. Its values and their sources are in
   [docs/rendering.md](../rendering.md).

**Tested versions:** 5.3.1, on Windows 11 and Ubuntu 24.04.

Rejected:

- **Linking Cycles.** No vcpkg port was found, and its dependencies would
  come under Valgrind, the sanitizers and `/WX`.
- **Downloading Blender for the user.** An installer that fetches a program
  of several hundred megabytes is a trust we need not ask for.
- **Reading Cycles' log for progress.** See 4; its form also changes between
  versions (in 5.3 it is silent without `--log`).
- **LuxCoreRender, Mitsuba 3, pbrt-v4:** above.

## Consequences

- No new dependency: nothing new to build, link or check. A crash in the
  renderer cannot take the design with it.
- The user installs a second, large program, and Lilivy has to find it.
- The script uses Blender's Python interface, which changes between
  versions: a new Blender is tested, then added above.
- CI does not run Blender, so a change to the script or the scene's form is
  checked by a local run before the push.
- Renders on the owner's machine use the CPU: Cycles accepts AMD cards newer
  than its Radeon Pro WX 9100 (#169).
- Dispersion is one index per gem: no double refraction. The limits are in
  docs/rendering.md.
