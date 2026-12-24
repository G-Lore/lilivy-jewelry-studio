# SPDX-License-Identifier: GPL-3.0-or-later
"""Renders the scene Lilivy wrote beside this file, inside Blender.

    blender --background --factory-startup --offline-mode \
        --python-exit-code 1 --python render_scene.py [-- --blend <shot>]

Reads scene.json and the obj<n>.bin meshes of its own folder, and makes
shot<n>.png there for every shot. With --blend it renders nothing, and saves
the scene as scene.blend instead, set to show that shot, for going on by hand in
Blender.

It is the only Python of Lilivy, and it never changes with a design: whatever
a design decides is a number in scene.json (ADR028). docs/rendering.md has the
form of the files and says why each setting is what it is.

What it prints for Lilivy to read, each on a line of its own:

    lilivy progress <shot> <samples done> <samples>
    lilivy picture <shot> <samples done> <samples>
    lilivy waiting <shot> <samples> <samples>
    lilivy failed <shot> <reason>

The first after every batch of samples; the second each time shot<n>.png has
been replaced by the picture so far, denoised. A shot is finished when both
numbers of its picture are the same. The file is always a whole picture.

A picture that cannot be put in its place, because on Windows another program
has the last one open, is left out. A finished one waits, whole, as
finished<n>.png, which the third line says, and is tried again when every shot
is made: its picture line then comes after those of later shots.

A shot that fails is told of by the fourth line, and the others are still
made. The script then ends with an error, the first of them.
"""

import contextlib
import json
import math
import os
import sys
import time

import bpy
import numpy as np
from mathutils import Matrix, Vector

FORMAT = 1  # Raised together with kSceneFormat (scene_files.hpp).
OLDEST_BLENDER = (5, 3, 0)
FOLDER = os.path.dirname(os.path.abspath(__file__))
LAYER = "ViewLayer"

VIEW_TRANSFORM = "Khronos PBR Neutral"
BOUNCES = 32
DIFFUSE_BOUNCES = 4

# A picture of what is done so far is made only when rendering has taken this
# many times longer than the last one took to make: previews cost a tenth.
PICTURE_BUDGET = 10

# How long to wait, in seconds, for a file another program holds open: a
# preview is not worth more, and a finished picture, at the end, is.
PREVIEW_PATIENCE = 0.5
PATIENCE = 30


def say(*words):
    print("lilivy", *words, flush=True)


def path_to(name):
    return os.path.join(FOLDER, name)


def render_path(name):
    """The path of a file as a render's output: there Blender reads {...} as
    a template."""
    return path_to(name).replace("{", "{{").replace("}", "}}")


def replace(source, target, patience):
    """Puts a file in the place of another. Windows refuses while any program
    has either open, as one showing the picture may, so it is tried again for
    a while. False if it could not be done."""
    give_up = time.monotonic() + patience
    while True:
        try:
            os.replace(path_to(source), path_to(target))
            return True
        except PermissionError:
            if time.monotonic() >= give_up:
                return False
            time.sleep(0.05)


def tell_failure(index, error):
    """Says that a shot has failed, and returns why, in one line."""
    reason = " ".join(str(error).split()) or type(error).__name__
    say("failed", index, reason)
    return reason


def must_replace(source, target):
    if not replace(source, target, PATIENCE):
        raise RuntimeError(f"{target} is held open by another program")


# The scene ----------------------------------------------------------------


def read_mesh(index, about):
    """The positions, normals (or None) and triangles of obj<index>.bin."""
    data = np.fromfile(path_to(f"obj{index}.bin"), dtype="<u4")
    points = about["positions"] * 3
    normals = points if about["normals"] else 0
    corners = about["triangles"] * 3
    if len(data) != points + normals + corners:
        raise ValueError(f"obj{index}.bin does not have the size scene.json gives")
    split = np.split(data, [points, points + normals])
    return (
        split[0].view("<f4").reshape(-1, 3),
        split[1].view("<f4").reshape(-1, 3) if normals else None,
        split[2].astype(np.int32).reshape(-1, 3),
    )


def add_mesh(scene, name, points, normals, triangles, material):
    """A mesh object: smooth with the normals given, flat without any."""
    mesh = bpy.data.meshes.new(name)
    mesh.vertices.add(len(points))
    mesh.vertices.foreach_set("co", points.astype(np.float32).ravel())
    mesh.loops.add(len(triangles) * 3)
    mesh.loops.foreach_set("vertex_index", triangles.ravel())
    mesh.polygons.add(len(triangles))
    mesh.polygons.foreach_set("loop_start", np.arange(0, len(triangles) * 3, 3, dtype=np.int32))
    mesh.update(calc_edges=True)
    # Takes out a triangle that names a corner twice, which Blender has no
    # place for. It keeps every vertex, so the normals still match.
    mesh.validate()
    mesh.polygons.foreach_set("use_smooth", np.full(len(mesh.polygons), normals is not None))
    if normals is not None:
        mesh.normals_split_custom_set_from_vertices(normals)
    mesh.materials.append(material)
    thing = bpy.data.objects.new(name, mesh)
    scene.collection.objects.link(thing)
    return thing


def new_material(name, **inputs):
    """A material of one Principled BSDF, and that BSDF."""
    material = bpy.data.materials.new(name)
    surface = next(n for n in material.node_tree.nodes if n.type == "BSDF_PRINCIPLED")
    for socket, value in inputs.items():
        surface.inputs[socket.replace("_", " ")].default_value = value
    return material, surface


def output_of(tree):
    return next(n for n in tree.nodes if n.type in {"OUTPUT_MATERIAL", "OUTPUT_WORLD"})


def metal_material(name, colour, roughness):
    return new_material(name, Base_Color=(*colour, 1), Metallic=1.0, Roughness=roughness)


def gem_material(name, gem):
    material, _ = new_material(
        name,
        Base_Color=(1, 1, 1, 1),
        Transmission_Weight=1.0,
        Roughness=0.0,
        IOR=gem["ior"],
        Transmission_Dispersion_Scale=1.0,
        Transmission_Dispersion_Abbe_Number=gem["abbe"],
    )
    if gem["density"] > 0:
        tree = material.node_tree
        medium = tree.nodes.new("ShaderNodeVolumeAbsorption")
        medium.inputs["Color"].default_value = (*gem["colour"], 1)
        medium.inputs["Density"].default_value = gem["density"]
        tree.links.new(medium.outputs[0], output_of(tree).inputs["Volume"])
    return material


def add_objects(scene, spec):
    """Every object of the design; the BSDF and own colour of each metal."""
    metals = []
    for index, about in enumerate(spec["objects"]):
        name = f"obj{index}"
        if "metal" in about:
            material, surface = metal_material(name, about["metal"], spec["metal_roughness"])
            metals.append((surface, about["metal"]))
        else:
            material = gem_material(name, about["gem"])
        add_mesh(scene, name, *read_mesh(index, about), material)
    return metals


def add_floor(scene, floor):
    """A square of floor that fades out in a circle, and is not there seen
    from below."""
    x, y, z = floor["centre"]
    r = floor["outer_radius"]
    points = np.array([[-r, -r, 0], [r, -r, 0], [r, r, 0], [-r, r, 0]], np.float32)
    material, surface = new_material(
        "floor", Base_Color=(*floor["colour"], 1), Roughness=floor["roughness"]
    )
    add_mesh(
        scene, "floor", points, None, np.array([[0, 1, 2], [0, 2, 3]], np.int32), material
    ).location = (x, y, z)

    tree = material.node_tree
    place = tree.nodes.new("ShaderNodeTexCoord")
    away = tree.nodes.new("ShaderNodeVectorMath")
    away.operation = "LENGTH"
    tree.links.new(place.outputs["Object"], away.inputs[0])
    fade = tree.nodes.new("ShaderNodeMapRange")
    fade.interpolation_type = "SMOOTHSTEP"
    fade.inputs["From Min"].default_value = floor["solid_radius"]
    fade.inputs["From Max"].default_value = r
    fade.inputs["To Min"].default_value = 0.0
    fade.inputs["To Max"].default_value = 1.0
    tree.links.new(away.outputs["Value"], fade.inputs["Value"])
    side = tree.nodes.new("ShaderNodeNewGeometry")
    gone = tree.nodes.new("ShaderNodeMath")
    gone.operation = "MAXIMUM"
    tree.links.new(fade.outputs[0], gone.inputs[0])
    tree.links.new(side.outputs["Backfacing"], gone.inputs[1])
    mix = tree.nodes.new("ShaderNodeMixShader")
    clear = tree.nodes.new("ShaderNodeBsdfTransparent")
    tree.links.new(gone.outputs[0], mix.inputs[0])
    tree.links.new(surface.outputs[0], mix.inputs[1])
    tree.links.new(clear.outputs[0], mix.inputs[2])
    tree.links.new(mix.outputs[0], output_of(tree).inputs["Surface"])


def add_lights(scene, lights):
    for index, light in enumerate(lights):
        width, height = light["size"]
        name = f"light{index}"
        lamp = bpy.data.lights.new(name, "AREA")
        lamp.shape = "RECTANGLE"
        lamp.size = width
        lamp.size_y = height
        lamp.color = light["colour"]
        # Blender takes watts: this many give the radiance asked for.
        lamp.energy = light["radiance"] * math.pi * width * height
        thing = bpy.data.objects.new(name, lamp)
        thing.location = light["position"]
        toward = Vector(light["target"]) - Vector(light["position"])
        thing.rotation_euler = toward.to_track_quat("-Z", "Y").to_euler()
        thing.visible_camera = False
        scene.collection.objects.link(thing)


def add_world(scene, surroundings, background):
    """Light from everywhere, in one colour to the design and in another to
    the camera."""
    world = bpy.data.worlds.new("world")
    scene.world = world
    tree = world.node_tree
    tree.nodes.clear()
    around = tree.nodes.new("ShaderNodeBackground")
    around.inputs["Color"].default_value = (*surroundings, 1)
    behind = tree.nodes.new("ShaderNodeBackground")
    behind.inputs["Color"].default_value = (*background, 1)
    ray = tree.nodes.new("ShaderNodeLightPath")
    mix = tree.nodes.new("ShaderNodeMixShader")
    out = tree.nodes.new("ShaderNodeOutputWorld")
    tree.links.new(ray.outputs["Is Camera Ray"], mix.inputs[0])
    tree.links.new(around.outputs[0], mix.inputs[1])
    tree.links.new(behind.outputs[0], mix.inputs[2])
    tree.links.new(mix.outputs[0], out.inputs["Surface"])


def add_camera(scene, name, view):
    data = bpy.data.cameras.new(name)
    # A viewport's field of view is its height's, whatever its shape.
    data.sensor_fit = "VERTICAL"
    if "fov" in view:
        data.type = "PERSP"
        data.angle_y = view["fov"]
    else:
        data.type = "ORTHO"
        data.ortho_scale = view["height"]
    data.clip_start = view["near"]
    data.clip_end = view["far"]
    camera = bpy.data.objects.new(name, data)
    eye = Vector(view["eye"])
    sight = Vector(view["sight"]).normalized()
    right = sight.cross(Vector(view["up"])).normalized()
    up = right.cross(sight)
    turn = Matrix((right, up, -sight)).transposed()
    camera.matrix_world = Matrix.Translation(eye) @ turn.to_4x4()
    scene.collection.objects.link(camera)
    return camera


def set_colours(scene):
    scene.display_settings.display_device = "sRGB"
    scene.view_settings.view_transform = VIEW_TRANSFORM
    scene.view_settings.look = "None"
    scene.view_settings.exposure = 0.0
    scene.view_settings.gamma = 1.0


def set_cycles(scene, spec):
    scene.render.engine = "CYCLES"
    scene.render.resolution_percentage = 100
    scene.render.film_transparent = spec["transparent"]
    cycles = scene.cycles
    cycles.device = "CPU"
    cycles.samples = spec["samples"]
    cycles.use_adaptive_sampling = False
    cycles.seed = 0
    cycles.max_bounces = BOUNCES
    cycles.glossy_bounces = BOUNCES
    cycles.transmission_bounces = BOUNCES
    cycles.transparent_max_bounces = BOUNCES
    cycles.diffuse_bounces = DIFFUSE_BOUNCES
    cycles.sample_clamp_direct = 0.0
    cycles.sample_clamp_indirect = 0.0
    cycles.blur_glossy = 0.0
    cycles.caustics_reflective = True
    cycles.caustics_refractive = True
    set_colours(scene)


def set_shot(scene, shot, camera, metals):
    scene.camera = camera
    scene.render.resolution_x = shot["width"]
    scene.render.resolution_y = shot["height"]
    for surface, own in metals:
        surface.inputs["Base Color"].default_value = (*(shot["metal"] or own), 1)


# The pictures -------------------------------------------------------------


def set_batches(scene, batch):
    """Renders a batch of samples at a time, each to a file that carries what
    the denoiser needs."""
    layer = scene.view_layers[0]
    layer.name = LAYER
    layer.cycles.denoising_store_passes = True
    cycles = scene.cycles
    cycles.use_denoising = False
    cycles.use_sample_subset = True
    cycles.sample_subset_length = batch
    image = scene.render.image_settings
    image.media_type = "MULTI_LAYER_IMAGE"
    image.file_format = "OPEN_EXR_MULTILAYER"
    image.color_depth = "32"
    # Without it every pass is a part of its own, and merging drops all but
    # the first.
    image.use_exr_interleave = True


def render_to(scene, name):
    scene.render.filepath = render_path(name)
    bpy.ops.render.render(write_still=True, scene=scene.name)


def new_finisher(transparent):
    """A scene with nothing in it, whose compositor denoises a file."""
    scene = bpy.data.scenes.new("finish")
    set_colours(scene)
    scene.render.resolution_percentage = 100
    scene.render.use_compositing = True
    image = scene.render.image_settings
    image.media_type = "IMAGE"
    image.file_format = "PNG"
    image.color_mode = "RGBA" if transparent else "RGB"
    image.color_depth = "8"
    return scene


def make_picture(finisher, shot, source, name):
    """Denoises `source` into the file `name`."""
    image = bpy.data.images.load(path_to(source), check_existing=False)
    tree = bpy.data.node_groups.new("finish", "CompositorNodeTree")
    tree.interface.new_socket("Image", in_out="OUTPUT", socket_type="NodeSocketColor")
    read = tree.nodes.new("CompositorNodeImage")
    read.image = image
    read.layer = LAYER
    denoise = tree.nodes.new("CompositorNodeDenoise")
    out = tree.nodes.new("NodeGroupOutput")
    passes = {socket.name: socket for socket in read.outputs}
    tree.links.new(passes["Combined"], denoise.inputs["Image"])
    tree.links.new(passes["Denoising Albedo"], denoise.inputs["Albedo"])
    tree.links.new(passes["Denoising Normal"], denoise.inputs["Normal"])
    tree.links.new(denoise.outputs[0], out.inputs[0])

    finisher.compositing_node_group = tree
    finisher.render.resolution_x = shot["width"]
    finisher.render.resolution_y = shot["height"]
    try:
        render_to(finisher, name)
    finally:  # A shot that fails here leaves nothing to the next.
        finisher.compositing_node_group = None
        bpy.data.node_groups.remove(tree)
        bpy.data.images.remove(image)


def render_shot(scene, finisher, spec, index):
    """Makes shot<index>.png. False if it is finished but another program holds
    the file open: then it waits as finished<index>.png, and says so."""
    shot = spec["shots"][index]
    samples, batch = spec["samples"], spec["batch"]
    one, total, merged = "batch.exr", "total.exr", "merged.exr"
    aside, picture = f"finished{index}.png", f"shot{index}.png"
    placed = False
    rendering, making = 0.0, 0.0
    for done in range(batch, samples + 1, batch):
        start = time.monotonic()
        scene.cycles.sample_offset = done - batch
        render_to(scene, one)
        if done == batch:
            must_replace(one, total)
        else:
            bpy.ops.cycles.merge_images(
                input_filepath1=path_to(total),
                input_filepath2=path_to(one),
                output_filepath=path_to(merged),
            )
            must_replace(merged, total)
        rendering += time.monotonic() - start
        say("progress", index, done, samples)
        if done == samples or rendering >= PICTURE_BUDGET * making:
            start = time.monotonic()
            make_picture(finisher, shot, total, aside)
            rendering, making = 0.0, time.monotonic() - start
            placed = replace(aside, picture, PREVIEW_PATIENCE)
            if placed:
                say("picture", index, done, samples)
    if not placed:
        say("waiting", index, samples, samples)
    return placed


def main(arguments):
    if bpy.app.version < OLDEST_BLENDER:
        raise RuntimeError("Blender 5.3 or newer is needed")
    if arguments and (len(arguments) != 2 or arguments[0] != "--blend"):
        raise ValueError("the only arguments are --blend and a shot")
    with open(path_to("scene.json"), encoding="utf-8") as file:
        spec = json.load(file)
    if spec["format"] != FORMAT:
        raise ValueError(f"scene.json has format {spec['format']}, not {FORMAT}")

    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    metals = add_objects(scene, spec)
    if spec["floor"]:
        add_floor(scene, spec["floor"])
    add_lights(scene, spec["lights"])
    add_world(scene, spec["surroundings"], spec["background"])
    set_cycles(scene, spec)
    cameras = [
        add_camera(scene, f"shot{index}", shot["camera"])
        for index, shot in enumerate(spec["shots"])
    ]

    if arguments:
        shown = int(arguments[1])
        set_shot(scene, spec["shots"][shown], cameras[shown], metals)
        scene.cycles.use_denoising = True
        bpy.ops.wm.save_as_mainfile(filepath=path_to("scene.blend"))
        return

    set_batches(scene, spec["batch"])
    finisher = new_finisher(spec["transparent"])
    waiting, reasons = [], []
    for index, shot in enumerate(spec["shots"]):
        set_shot(scene, shot, cameras[index], metals)
        try:
            if not render_shot(scene, finisher, spec, index):
                waiting.append(index)
        except Exception as error:  # Whatever it is, the next may do.
            reasons.append(tell_failure(index, error))
    for name in ("batch.exr", "total.exr"):
        with contextlib.suppress(OSError):  # The pictures are made: it can stay.
            os.remove(path_to(name))

    # Only now, so that a picture somebody looks at holds up no other.
    for index in waiting:
        aside, picture = f"finished{index}.png", f"shot{index}.png"
        try:
            must_replace(aside, picture)
            say("picture", index, spec["samples"], spec["samples"])
        except (OSError, RuntimeError) as error:
            reasons.append(tell_failure(index, error))
    if reasons:
        raise RuntimeError(reasons[0])


main(sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else [])
