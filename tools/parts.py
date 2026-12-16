# SPDX-License-Identifier: GPL-3.0-or-later
"""Offline hardware kit. One Blender unit represents one millimetre."""

import sys
import math as m
from pathlib import Path
import bpy
from mathutils import Vector

args = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else []
draft = "--draft" in args
selected = {arg for arg in args if not arg.startswith("--")}
out = Path(__file__).resolve().parents[1] / "studio" / "art"
out.mkdir(parents=True, exist_ok=True)
bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.render.engine = "CYCLES"
scene.cycles.samples = 6 if draft else 96
scene.cycles.use_denoising = True
scene.cycles.max_bounces = 3
scene.render.film_transparent = True
scene.render.image_settings.file_format = "PNG"
scene.render.image_settings.color_mode = "RGBA"
scene.render.resolution_percentage = 100
scene.world = bpy.data.worlds.new("Bounce")
scene.world.color = (0.32, 0.33, 0.35)
prefs = bpy.context.preferences.addons["cycles"].preferences
for backend in ["OPTIX", "CUDA", "HIP", "METAL", "ONEAPI"]:
    try:
        prefs.compute_device_type = backend
        prefs.refresh_devices()
        if not any(d.type == backend for d in prefs.devices):
            continue
        for d in prefs.devices:
            d.use = d.type == backend
        scene.cycles.device = "GPU"
        break
    except (TypeError, RuntimeError):
        continue


def sun(vec, energy, angle):
    bpy.ops.object.light_add(type="SUN")
    lamp = bpy.context.object
    lamp.data.energy = energy
    lamp.data.angle = m.radians(angle)
    lamp.rotation_euler = Vector(vec).to_track_quat("Z", "Y").to_euler()


sun((-0.52, 0.69, 1.25), 2.72, 27)
sun((0.75, -0.1, 1), 0.65, 54)
sun((-0.22, 1, 0.37), 1.45, 27)
tilt = m.radians(8)
bpy.ops.object.camera_add(
    location=(0, -500 * m.sin(tilt), 500 * m.cos(tilt)), rotation=(tilt, 0, 0)
)
cam = scene.camera = bpy.context.object
cam.data.type = "ORTHO"
cam.data.clip_end = 1000
bpy.ops.mesh.primitive_plane_add(size=420)
bpy.context.object.is_shadow_catcher = True
hardware = []


def finish(hexcolor, rough=0.48, metal=0, glow=0, grain=False):
    mat = bpy.data.materials.new(hexcolor)
    if bpy.app.version < (5, 0, 0):
        mat.use_nodes = True
    nodes = mat.node_tree.nodes
    link = mat.node_tree.links.new
    inputs = nodes.get("Principled BSDF").inputs
    color = [pow(c / 255, 2.2) for c in bytes.fromhex(hexcolor)] + [1]
    inputs["Base Color"].default_value = color
    inputs["Roughness"].default_value = rough
    inputs["Metallic"].default_value = metal
    inputs["Emission Color"].default_value = color
    inputs["Emission Strength"].default_value = glow
    if grain:
        noise = nodes.new("ShaderNodeTexNoise")
        noise.inputs["Scale"].default_value = 115
        bump = nodes.new("ShaderNodeBump")
        bump.inputs["Strength"].default_value = 0.16
        bump.inputs["Distance"].default_value = 0.024
        link(noise.outputs["Fac"], bump.inputs["Height"])
        link(bump.outputs["Normal"], inputs["Normal"])
    return mat


white = finish("f3e4c7")
black = finish("070709", 0.68)
rubber = finish("232428", 0.7)
nickel = finish("bfc0bb", 0.25, 0.82)
iron = finish("515157", 0.31, 0.63)
light = finish("ff7905", 0.35, 0, 1.6)


def part(o, mat, r=0):
    o.data.materials.append(mat)
    if r:
        b = o.modifiers.new("Tool radius", "BEVEL")
        b.width, b.segments, b.harden_normals = r, 5, True
        o.modifiers.new("Weighted", "WEIGHTED_NORMAL")
    hardware.append(o)
    return o


def box(pos, dims, mat, r=0.22):
    bpy.ops.mesh.primitive_cube_add(size=1, location=pos)
    o = bpy.context.object
    for v in o.data.vertices:
        v.co = tuple(a * b for a, b in zip(v.co, dims))
    return part(o, mat, r)


def cylinder(rad, z, h, mat, x=0, y=0, n=80, r=0.12):
    bpy.ops.mesh.primitive_cylinder_add(
        vertices=n, radius=rad, depth=h, location=(x, y, z)
    )
    return part(bpy.context.object, mat, r)


def knob(color, dark):
    mat = finish(color, 0.37, grain=True)
    mat.node_tree.nodes.get("Bump").inputs["Distance"].default_value = 0.135
    mat.node_tree.nodes.get("Bump").inputs["Strength"].default_value = 0.46
    cylinder(7.65, 0.65, 1.24, rubber, r=0.33)
    # A radial profile with twelve finger scallops fading into the crown.
    rings = [
        (1, 7.24, 0.13),
        (1.5, 7.47, 0.2),
        (2.2, 7.5, 0.29),
        (9.6, 7.04, 0.31),
        (10.05, 6.96, 0.29),
        (10.39, 6.78, 0.27),
        (10.63, 6.44, 0.2),
        (10.74, 6.02, 0.11),
        (10.75, 5.7, 0.03),
        (10.68, 4.9, 0),
        (10.62, 2.6, 0),
        (10.62, 0.01, 0),
    ]
    n = 192
    verts = []
    faces = []
    for j, (z, r, groove) in enumerate(rings):
        for k in range(n):
            t = k * m.tau / n
            radius = r + groove * m.cos(12 * t)
            verts.append((radius * m.cos(t), radius * m.sin(t), z))
            a = j * n + k
            b = j * n + (k + 1) % n
            if j:
                faces.append((a - n, b - n, b, a))
    mesh = bpy.data.meshes.new("Scalloped grip")
    mesh.from_pydata(verts, [], faces)
    for f in mesh.polygons:
        f.use_smooth = True
    obj = bpy.data.objects.new("Moulding", mesh)
    scene.collection.objects.link(obj)
    part(obj, mat)
    box((0, 4.68, 10.78), (1.08, 4.58, 0.53), black if dark else white, 0.22)
    original = hardware.copy()
    for i in range(64):
        angle = m.radians((32 - i) * 135 / (32 if i < 32 else 31))
        for src in original:
            o = src.copy()
            scene.collection.objects.link(o)
            o.rotation_euler.z = angle
            x, y, z = src.location
            o.location = (
                (i % 8 - 3.5) * 30 - 1.2 + x * m.cos(angle) - y * m.sin(angle),
                ((3.5 - i // 8) * 30 + 1) / m.cos(tilt)
                + x * m.sin(angle)
                + y * m.cos(angle),
                z,
            )
            hardware.append(o)
    for src in original:
        hardware.remove(src)
        bpy.data.objects.remove(src, do_unlink=True)


def saddle(color):
    mat = finish(color, 0.43, grain=True)
    box((0, 0, 1.4), (9, 17, 2.7), rubber, 0.8)
    box((0, 0, 3.6), (12, 23, 4.8), mat, 0.9)
    for s in [-1, 1]:
        for i in range(6):
            y = s * (1.68 + i * 1.77)
            box(
                (0, y, 5.58 + 0.020 * y * y),
                (11.95, 1.69, 1.04 + 0.027 * y * y),
                mat,
                0.53,
            )
    box((0, 0, 6.11), (12.01, 1.02, 0.42), black if color == "eee0c0" else white, 0.18)


def ring(profile, mat, x=0, y=0):
    verts, faces = [], []
    n = 96
    for j, (r, z) in enumerate(profile):
        for i in range(n):
            angle = m.tau * i / n
            verts.append((x + r * m.cos(angle), y + r * m.sin(angle), z))
            a = j * n + i
            b = j * n + (i + 1) % n
            if j:
                faces.append((a - n, b - n, b, a))
    mesh = bpy.data.meshes.new("Turned bezel")
    mesh.from_pydata(verts, [], faces)
    for poly in mesh.polygons:
        poly.use_smooth = True
    obj = bpy.data.objects.new("Collar", mesh)
    scene.collection.objects.link(obj)
    return part(obj, mat)


def cut(obj, cutter):
    # Cut into the mesh before edge rounding so recesses catch the key light.
    mod = obj.modifiers.new("Recess", "BOOLEAN")
    mod.operation = "DIFFERENCE"
    mod.object = cutter
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.modifier_apply(modifier=mod.name)
    bpy.data.objects.remove(cutter, do_unlink=True)


def jack(kind):
    gun = finish("434247", 0.31, 0.7, grain=True)
    contact = finish("cc9752", 0.22, 0.82)
    dark = finish("080809", 0.86)
    chrome = finish("e8e7e1", 0.19, 0.78)
    if kind == "trs":
        cylinder(9, 0.5, 0.94, iron)
        cylinder(8.5, 1, 1.65, nickel, n=6, r=0.28)
        ring(
            [
                (6.9, 1.82),
                (6.9, 2.26),
                (6.65, 2.48),
                (6.1, 2.48),
                (6.1, 3.1),
                (5.8, 3.42),
                (4.68, 3.42),
                (4.1, 2.8),
                (4, 1.84),
            ],
            chrome,
        )
        cylinder(4.08, 1.86, 0.1, dark, r=0.025)
        return
    # Flush round chassis with an annular gasket and rolled metal lip.
    cylinder(10.12, 0.26, 0.48, black, r=0.22)
    ring([(9.98, 0.4), (9.87, 0.68), (9.6, 0.81), (9.18, 0.82), (9.05, 0.46)], gun)
    ring(
        [
            (9.56, 0.65),
            (9.48, 2.43),
            (9.21, 2.79),
            (8.04, 2.79),
            (7.7, 2.43),
            (7.7, 0.7),
        ],
        gun,
    )
    ring([(9.46, 2.53), (9.25, 2.83), (8.94, 2.83), (8.9, 2.78)], nickel)
    cylinder(7.74, 0.935, 0.1, dark)
    ring([(8.7, 2.78), (8.5, 2.83), (8.37, 2.78)], iron)
    if kind == "xlr":
        # Socket insert with holes cut all the way through the raised face.
        resin = finish("19191c", 0.49, grain=True)
        bump = resin.node_tree.nodes.get("Bump")
        bump.inputs["Strength"].default_value = 0.42
        bump.inputs["Distance"].default_value = 0.12
        insert = cylinder(7.38, 1.59, 1.28, resin, r=0)
        bpy.ops.mesh.primitive_cube_add(size=1, location=(0, -7.3, 1.5))
        notch = bpy.context.object
        notch.dimensions = (2.7, 2.48, 4)
        cut(insert, notch)
        box((0, -7.51, 1.45), (2.24, 1.2, 0.54), iron, 0.18)
        for x, y in [(-3.32, 1.74), (3.32, 1.74), (0, -3.23)]:
            bpy.ops.mesh.primitive_cylinder_add(
                vertices=48, radius=1.62, depth=4, location=(x, y, 1.6)
            )
            cut(insert, bpy.context.object)
            ring(
                [(1.47, 1.05), (1.45, 1.47), (1.34, 1.45), (1.25, 1.18)], contact, x, y
            )
            ring(
                [(2, 2.23), (1.91, 2.42), (1.77, 2.47), (1.6, 2.22), (1.6, 1.6)],
                iron,
                x,
                y,
            )
        edge = insert.modifiers.new("Draft", "BEVEL")
        edge.width = 0.15
        edge.segments = 4
        insert.modifiers.new("Weighted", "WEIGHTED_NORMAL")
        ring([(6.63, 2.23), (6.67, 2.29), (6.77, 2.29), (6.82, 2.23)], resin, 0, 0.58)
        box((0, 9.33, 2.29), (7.5, 5.7, 1.52), black, 0.36)
        box((0, 9.56, 3.45), (6.7, 5.23, 1.52), nickel, 0.49)
        for x in [-2.3, 2.3]:
            box((x, 9.4, 4.23), (0.46, 3.55, 0.21), iron, 0.08)
        for i in [-1, 0, 1]:
            box((0, 9.55 + i * 0.81, 4.25), (3.58, 0.48, 0.46), nickel, 0.165)
    else:
        for x, y in [(-3.24, 1.85), (3.24, 1.85), (0, -3.26)]:
            cylinder(1.53, 1.13, 0.51, gun, x, y)
            cylinder(0.98, 4.45, 6.7, contact, x, y, r=0.42)
            ring([(1.4, 1.43), (1.21, 1.69), (1.02, 1.54)], nickel, x, y)
        box((0, -7.4, 1.5), (2.38, 1.7, 1.56), nickel, 0.24)


def make(name, fn, size=26, cells=1):
    if selected and name not in selected:
        return
    fn()
    if name in ("xlr", "out", "trs"):
        factor = 6.35 / 8 if name == "trs" else 1.22
        for obj in hardware:
            obj.location *= factor
            obj.scale *= factor
    # Compensate for the camera elevation on the plane of the faceplate.
    # All cells share one physical millimetre grid. Shadow offsets stay off centre.
    from mathutils import Matrix

    bpy.context.view_layer.update()
    for obj in hardware:
        if cells == 1:
            obj.matrix_world = (
                Matrix.Diagonal((1, 1 / m.cos(tilt), 1, 1)) @ obj.matrix_world
            )
    cam.data.ortho_scale = size * cells
    scene.render.resolution_x = scene.render.resolution_y = (
        128 if draft else (512 if name in ("out", "xlr", "trs", "walnut", "tape") else 256)
    ) * cells
    # AUX is a reserved device name on Windows.
    stem = "aux-knob" if name == "aux" else name
    path = out / (stem + ".tmp.png")
    scene.render.filepath = str(path)
    bpy.ops.render.render(write_still=True)
    path.replace(out / (stem + ".png"))
    for obj in hardware:
        bpy.data.objects.remove(obj, do_unlink=True)
    hardware.clear()
    for mesh in list(bpy.data.meshes):
        if not mesh.users:
            bpy.data.meshes.remove(mesh)


def key(on, w, h, material=None):
    box((0, 0, 0.58), (w, h, 1.12), black, 0.5)
    box((0, 0, 1.03), (w - 0.68, h - 0.68, 1), rubber, 0.42)
    box(
        (0, 0, 1.1 if on else 2.05),
        (w - 1.48, h - 1.38, 1.46 if on else 3.85),
        material or (light if on else white),
        0.75,
    )


def diode(color, on):
    cylinder(3.8, 0.41, 0.8, black)
    cylinder(3.36, 0.84, 0.4, iron)
    bpy.ops.mesh.primitive_uv_sphere_add(radius=3, location=(0, 0, 0.83))
    o = part(bpy.context.object, finish(color, 0.23, 0.15, 2.1 if on else 0))
    o.scale.z = 0.68
    for p in o.data.polygons:
        p.use_smooth = True


def meter_lens(color, lit):
    # Recessed diffuser and rolled graphite aperture with a bright centre.
    box((0, 0, 0.26), (13.4, 4.32, 0.5), finish("151619", 0.29, 0.38), 0.23)
    box((0, 0, 0.53), (12.9, 3.82, 0.27), black, 0.13)
    lens = finish(color, 0.26, 0.12, 1.4 if lit else 0)
    if lit:
        nodes = lens.node_tree.nodes
        link = lens.node_tree.links.new
        coords = nodes.new("ShaderNodeTexCoord")
        dist = nodes.new("ShaderNodeVectorMath")
        dist.operation = "DISTANCE"
        dist.inputs[1].default_value = (0.5, 0.5, 1)
        link(coords.outputs["Generated"], dist.inputs[0])
        ramp = nodes.new("ShaderNodeMapRange")
        ramp.inputs["From Max"].default_value = 0.61
        ramp.inputs["To Min"].default_value = 6.2
        ramp.inputs["To Max"].default_value = 0.4
        link(dist.outputs["Value"], ramp.inputs["Value"])
        link(ramp.outputs["Result"], nodes["Principled BSDF"].inputs["Emission Strength"])
    box((0, 0, 0.82), (12.18, 3.24, 0.8), lens, 0.39)


def screw():
    cylinder(3.2, 0.4, 0.7, black)
    cylinder(2.82, 1, 1.24, iron, r=0.55)
    for a in [0.24, 1.81]:
        box((0, 0, 1.63), (0.83, 4.15, 0.12), black, 0.055).rotation_euler.z = a


def slider():
    # Slender vertical thumb tab entirely inside a 6.2 mm well.
    box((0, 0, 0.86), (4.2, 9.6, 1.65), black, 0.45)
    box((0, 0, 2.01), (4.0, 9.2, 2.3), iron, 0.5)
    box((0, 0, 3.18), (3.94, 1.16, 0.24), white, 0.1)
    for y in [-3.45, -2.35, -1.3, 1.3, 2.35, 3.45]:
        box((0, y, 3.18), (3.61, 0.61, 0.48), rubber, 0.18)


def walnut():
    # Long fibres on two axes, warped to reveal the growth rings.
    mat = finish("80512e", 0.4)
    nodes = mat.node_tree.nodes
    link = mat.node_tree.links.new
    shader = nodes.get("Principled BSDF")
    tex = nodes.new("ShaderNodeTexCoord")
    stretch = nodes.new("ShaderNodeVectorMath")
    stretch.operation = "MULTIPLY"
    stretch.inputs[1].default_value = (18, 1, 1)
    link(tex.outputs["Generated"], stretch.inputs[0])
    grain = nodes.new("ShaderNodeTexNoise")
    grain.inputs["Scale"].default_value = 6
    grain.inputs["Detail"].default_value = 6
    grain.inputs["Roughness"].default_value = 0.62
    grain.inputs["Distortion"].default_value = 0.38
    link(stretch.outputs[0], grain.inputs[0])
    ramp = nodes.new("ShaderNodeValToRGB")
    for i, (v, rgb) in enumerate(
        [
            (0.24, "3b180b"),
            (0.76, "c6854b"),
            (0.44, "68351d"),
            (0.56, "92512a"),
            (0.59, "74361a"),
        ]
    ):
        e = ramp.color_ramp.elements[i] if i < 2 else ramp.color_ramp.elements.new(v)
        e.position = v
        e.color = [(b / 255) ** 2.2 for b in bytes.fromhex(rgb)] + [1]
    link(grain.outputs["Fac"], ramp.inputs[0])
    link(ramp.outputs[0], shader.inputs["Base Color"])
    bump = nodes.new("ShaderNodeBump")
    bump.inputs["Distance"].default_value = 0.045
    bump.inputs["Strength"].default_value = 0.35
    link(grain.outputs["Fac"], bump.inputs["Height"])
    link(bump.outputs["Normal"], shader.inputs["Normal"])
    box((0, 0, 1), (66, 66, 2), mat, 0.1)


for name, color in [
    ("meterOff", "282c29"),
    ("meterGreen", "34e958"),
    ("meterAmber", "ff9309"),
    ("meterRed", "ff2310"),
]:
    make(name, lambda: meter_lens(color, name != "meterOff"), 17)

make("slider", slider, 15)
make("screw", screw, 10)
# The grip uses a harder grazing highlight on the shoulder and a fine, diffuse crown.
scene.view_settings.view_transform = "AgX"
scene.cycles.use_denoising = False
scene.view_settings.look = "AgX - Medium High Contrast"
for name, color in [
    ("freq", "527992"),
    ("eq", "31516e"),
    ("pan", "e4d9c7"),
    ("gain", "9e252d"),
    ("comp", "227677"),
    ("aux", "56694e"),
    ("forest", "377158"),
    ("fx", "c4551b"),
]:
    make(name, lambda: knob(color, name == "pan"), 30, 8)
scene.view_settings.look = "None"
scene.cycles.use_denoising = True
for name, color in [
    ("ivory", "eee0c0"),
    ("blue", "426a91"),
    ("gold", "ca8b2d"),
    ("orange", "ce632b"),
    ("red", "b9372f"),
]:
    make(name, lambda: saddle(color), 36)
for name in ["xlr", "trs", "out"]:
    make(name, lambda: jack(name), 22 if name == "trs" else 38)
for on in [False, True]:
    for fmt, w, h in [("", 11, 7), ("pre", 8.1, 5.8), ("wide", 15.3, 9.35)]:
        make(fmt + ("lit" if on else "key"), lambda: key(on, w, h), 21)
for name, color in [
    ("off", "4b3321"),
    ("amber", "ff9510"),
    ("green", "4adb55"),
    ("clip", "ff2820"),
]:
    make(name, lambda: diode(color, name != "off"), 11)

for name, w, h in [("muteLit", 15.3, 9.35), ("smallMuteLit", 11, 7)]:
    make(name, lambda: key(True, w, h, finish("ed3827", 0.38, 0, 0.88)), 21)
make("phantomOff", lambda: key(False, 11, 7, finish("9e1a1b", 0.48)), 21)
make("phantomOn", lambda: key(True, 11, 7, finish("fd2d18", 0.34, 0, 1.28)), 21)
make("redLed", lambda: diode("ff1704", True), 11)
cam.rotation_euler.x = 0
cam.location = (0, 0, 500)
make("walnut", walnut, 64)


def tape():
    """One square field with two torn ends and a flat, repeatable paper center."""
    from random import Random
    rng = Random(2442)
    paper = finish("f4ead1", 0.91, grain=True)
    nodes = paper.node_tree.nodes
    link = paper.node_tree.links.new
    noise = nodes.get("Noise Texture")
    # Creped backing has fine transverse folds and longer fibers along the roll.
    coords = nodes.new("ShaderNodeTexCoord")
    def paper_noise(node, stretch, frequency):
        vec = nodes.new("ShaderNodeVectorMath")
        vec.operation = "MULTIPLY"
        vec.inputs[1].default_value = stretch
        link(coords.outputs["Generated"], vec.inputs[0])
        link(vec.outputs["Vector"], node.inputs["Vector"])
        node.inputs["Scale"].default_value = frequency
        node.inputs["Detail"].default_value = 3
        node.inputs["Roughness"].default_value = 0.63
        return node.outputs["Fac"]

    folds = paper_noise(noise, (2.9, 0.73, 1), 41)
    fibers = paper_noise(nodes.new("ShaderNodeTexNoise"), (0.58, 3.6, 1), 58)
    mix = nodes.new("ShaderNodeMixRGB")
    mix.inputs[0].default_value = 0.46
    link(folds, mix.inputs[1])
    link(fibers, mix.inputs[2])
    bump = nodes.get("Bump")
    bump.inputs["Distance"].default_value = 0.115
    bump.inputs["Strength"].default_value = 0.55
    link(mix.outputs["Color"], bump.inputs["Height"])
    grain = nodes.new("ShaderNodeValToRGB")
    dark, light_edge = grain.color_ramp.elements
    dark.position, dark.color = 0.32, (0.39, 0.315, 0.19, 1)
    light_edge.position, light_edge.color = 0.68, (1, 0.96, 0.77, 1)
    link(mix.outputs["Color"], grain.inputs["Fac"])
    link(grain.outputs["Color"], nodes.get("Principled BSDF").inputs["Base Color"])
    verts, faces = [], []
    count = 384
    for i in range(count + 1):
        u = i / count
        y = 21 * (u - 0.5)
        a = -14 + 1.45 * (u - 0.5) + 0.27 * m.sin(16 * u) + 0.12 * m.sin(51 * u)
        b = 14 + 1.15 * (u - 0.5) - 0.39 * m.cos(9 * u) + 0.16 * m.sin(33 * u)
        for edge, side in ((a, -1), (b, 1)):
            x = edge + rng.uniform(-0.12, 0.12) + rng.uniform(-0.33, 0.33) * rng.random() ** 5
            z = 0.26 + 0.08 * m.sin(25 * u + side) + rng.uniform(-0.045, 0.045)
            if side < 0:
                verts.extend([(x, y, z), (edge + 0.55, y, 0.2), (-10, y, 0.16)])
            else:
                verts.extend([(10, y, 0.16), (edge - 0.55, y, 0.2), (x, y, z)])
        if i:
            for k in range(5):
                j = (i - 1) * 6 + k
                faces.append((j, j + 1, j + 7, j + 6))
    mesh = bpy.data.meshes.new("Paper")
    mesh.from_pydata(verts, [], faces)
    mesh.update()
    sheet = bpy.data.objects.new("Masking tape", mesh)
    bpy.context.collection.objects.link(sheet)
    part(sheet, paper).modifiers.new("Paper thickness", "SOLIDIFY").thickness = 0.1


make("tape", tape, 32)
# Continuous enamel grain, tiled in panel coordinates.
if not selected or "enamel" in selected:
    paint = finish("bdbdbd", 0.62, grain=True)
    bpy.ops.mesh.primitive_plane_add(size=67, location=(0, 0, 0.1))
    panel = part(bpy.context.object, paint)
    nodes = paint.node_tree.nodes
    bump = nodes.get("Bump")
    bump.inputs["Strength"].default_value = 0.82
    bump.inputs["Distance"].default_value = 0.18
    nodes.get("Noise Texture").inputs["Scale"].default_value = 245
    scene.cycles.use_denoising = False
    cam.rotation_euler.x = 0
    cam.location = (0, 0, 500)
    cam.data.ortho_scale = 64
    scene.render.resolution_x = scene.render.resolution_y = 512
    scene.render.filepath = str(out / "enamel.tmp.png")
    bpy.ops.render.render(write_still=True)
    (out / "enamel.tmp.png").replace(out / "enamel.png")
