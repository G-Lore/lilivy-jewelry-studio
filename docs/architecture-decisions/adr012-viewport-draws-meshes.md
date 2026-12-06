# ADR012: The viewport draws meshes with its own OpenGL

- Status: Accepted
- Date: 2026-12-06

## Context

The `ui` layer needs viewports: four views of the model, shaded, with a
camera the mouse moves. There are two ways to get one.

- **OpenCASCADE's own visualisation** (AIS and V3d: `AIS_InteractiveContext`,
  `V3d_View`, drawing through `OpenGl_GraphicDriver`). It displays a
  `TopoDS_Shape` directly, and brings selection, highlighting and its own
  camera with it.
- **A renderer of our own**, drawing the triangle meshes that the `geometry`
  layer already produces (`tessellate` → `core::Mesh`), through Qt's
  `QOpenGLWidget`.

Three facts weigh on the choice:

- The layers depend downward only, and `geometry` is the only code that
  touches the kernel (ARCHITECTURE.md). AIS is a kernel API: a `ui` built on
  it would hold `Handle(AIS_Shape)` objects, include OpenCASCADE headers and
  link its visualisation toolkits, and the kernel's exceptions and handles
  would reach the layer that the boundary keeps them out of (ADR008).
- The renderer and the kernel change for different reasons. Gem-aware
  shading, a material preview or a later move to Vulkan is a renderer
  change; a kernel upgrade is not. With AIS each one drags the other along.
- Valgrind is a gate (ADR008), and it runs every ui test. The kernel's
  visualisation stack (its OpenGL driver layer, its shader manager, its
  presentation objects) would run in every viewport test under Valgrind, on
  top of Qt and Mesa.

The GPU the application asks for sets what it may use. Jewelry CAD runs on
workstations and recent laptops; the oldest hardware worth supporting is the
Vulkan 1.0 class: AMD GCN 1.0, NVIDIA Kepler, Intel Gen9 (Skylake) and later,
all of which run OpenGL 4.5 core. Mesa's llvmpipe, the software renderer on
the CI runners and under `xvfb`, provides OpenGL 4.5 core as well.

## Decision

We will draw `core::Mesh` values with our own OpenGL, in `ui::Viewport`, a
`QOpenGLWidget`. The `geometry` layer tessellates; the viewport receives
meshes and colours (`SceneItem`) and never a shape. No OpenCASCADE type or
header reaches `ui`, and AIS and V3d are not used in any layer.

The viewport asks for an **OpenGL 4.5 core** context, the floor above, and
uses its direct-state-access calls, so that no buffer offset has to pass
through a pointer cast. Its shaders are GLSL 4.50, compiled into the
library as Qt resources. The camera is `core::Camera`, plain arithmetic
tested without a GPU.

We reject AIS/V3d for the three reasons above: it would put the kernel in
`ui`, tie the renderer to the kernel, and make every viewport test carry
the kernel's visualisation stack under Valgrind.

## Consequences

- What AIS would have given is ours to write: selection and picking, highlighting,
  silhouette edges, grids and snapping. Picking needs a mapping from a pixel
  back to an object, which the document model has to carry.
- The viewport can change without the kernel: another shading model, a
  material preview or another graphics API touches `ui` alone.
- A machine below the floor, or one without a GPU driver, gets no picture.
  Where Qt makes some older context, the viewport draws only its background
  and its label names the missing OpenGL 4.5; where Qt makes no context at
  all, the view stays blank under its plain name, and only Qt's log says
  why. GitHub's Windows runners have no GPU, so the tests that need a
  picture skip there with that reason, and run on Linux under llvmpipe.
- Edges are the borders of the tessellated faces (`core::boundary_edges`),
  which for a solid are its face boundaries. Silhouettes of curved faces are
  not drawn until a later change adds them.
- On Linux, the ui tests now run OpenGL under Valgrind through llvmpipe;
  they take longer there, and any finding in Mesa is suppressed by library,
  never by a frame of ours (`tests/valgrind.supp`).
