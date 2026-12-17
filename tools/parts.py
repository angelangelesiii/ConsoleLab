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
ground = bpy.context.object
ground.is_shadow_catcher = True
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


def relief(label, x, y, z, height, mat):
    # Moulded pin legends.
    paths = {
        "1": [(.12, .83), (.37, 1), (.37, 0)],
        "2": [(0, .85), (.12, 1), (.52, 1), (.65, .84), (.65, .7), (0, 0), (.65, 0)],
        "3": [(0, 1), (.65, 1), (.65, 0), (0, 0), None, (.1, .5), (.65, .5)],
    }
    for i, char in enumerate(label):
        left = x + (i - (len(label) - 1) / 2 - .325) * height
        for start, end in zip(paths[char], paths[char][1:]):
            if start is None or end is None:
                continue
            a, b = start
            c, d = end
            length = m.hypot(c - a, d - b) * height
            center = (left + (a + c) * height / 2, y + (b + d - 1) * height / 2, z + .052)
            stroke = box(center, (length + .13, .155 * height, .14), mat, .048)
            stroke.rotation_euler.z = m.atan2(d - b, c - a)


def jack(kind):
    dark = finish("080809", 0.86)
    chrome = finish("e8e7e1", 0.19, 0.78)
    if kind in ("sourceTS", "sourceTRS"):
        # Black insulated flange, knurled nut and contact inside a 6.35 mm bore.
        collar = finish("191a1f", 0.31, 0.17, grain=True)
        insulator = finish("d4d0c2" if kind == "sourceTRS" else "222429", 0.44)
        cylinder(11.8, 0.82, 1.58, collar, r=0.52)
        cylinder(10.7, 1.58, 0.52, insulator, r=0.18)
        cylinder(9.6, 1.89, 0.50, iron, r=0.16)
        cylinder(8.7, 2.36, 1.56, nickel, n=6, r=0.32)
        ring([(6.25, 3.1), (6.25, 3.42), (5.7, 3.8), (5.46, 4.38),
              (5.18, 4.62), (4.12, 4.62), (3.175, 3.7), (3.175, 3.14)], chrome)
        cylinder(3.18, 3.15, 0.05, dark, r=0.01)
        return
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
    # Round spring-retained shell. All dimensions are in millimeters.
    shell = finish("0b0c11", 0.175, 0.12, grain=True)
    resin = finish("24252b", 0.51, grain=True)
    resin.node_tree.nodes.get("Bump").inputs["Distance"].default_value = 0.11
    gun = finish("28292b", 0.205, 0.57, grain=True)
    brass = finish("ffe2a6", 0.19, 0.64)
    bore = finish("030305", 0.63, 0.79)
    if kind == "sourceXlr":
        ring([(11.1, 0.05), (16.8, 0.05), (17, 0.21), (16.85, 0.44),
              (16.4, 0.67), (15.85, 0.7), (15.7, 0.4), (11.1, 0.4)], gun)
        ring([(10.7, 0.08), (10.7, 0.47), (15.6, 0.47), (15.85, 0.26)], resin)
    if kind in ("out", "sourceXlr"):
        # A real opening in the shadow catcher lets the cup extend behind the panel.
        ground.hide_render = True
        ring([(10.5, 0), (40, 0)], white).is_shadow_catcher = True
    else:
        cylinder(11, 0.12, 0.22, bore, r=0.06)
        cylinder(10.9, 0.26, 0.14, bore, r=0.06)
    # Screw centres are 19.8 apart on each axis. Use round pan heads with a
    # recessed cross rather than a painted symbol on a flat disc.
    for sign in (-1, 1):
        x, y = sign * 9.9, -sign * 9.9
        cylinder(2.81, 0.15, 0.28, rubber, x, y, r=0.1)
        head = cylinder(2.68, 1.27, 2.06, gun, x, y, r=1.0)
        bpy.context.view_layer.objects.active = head
        for modifier in list(head.modifiers):
            bpy.ops.object.modifier_apply(modifier=modifier.name)
        angle = (0.19 if kind == "xlr" else 0.61) + sign * 0.23
        for a in (angle, angle + m.pi / 2):
            bpy.ops.mesh.primitive_cube_add(size=1, location=(x, y, 1.94))
            bit = bpy.context.object
            bit.dimensions = (0.89, 3.71, 2.53)
            bit.rotation_euler.z = a
            cut(head, bit)
        bevel = head.modifiers.new("Recess radius", "BEVEL")
        bevel.width, bevel.segments = 0.15, 4
        head.modifiers.new("Weighted", "WEIGHTED_NORMAL")

    # Mating centres in mm relative to the axis, viewed from the front.
    positions = [(-4.05, 0), (4.05, 0), (0, -3.95)]
    if kind == "xlr":
        ring([(10.9, 0.18), (10.9, 2.14), (10.7, 2.34), (9.78, 2.34),
              (9.77, 1.34), (9.766, 0.28)], shell)
        # The broad black annulus is open above the insert. The spring sits
        # inside the mouth, flush with the shoulder, with no external lever.
        insert = cylinder(7.735, 1.34, 2, resin, r=1)
        bpy.context.view_layer.objects.active = insert
        for modifier in list(insert.modifiers):
            bpy.ops.object.modifier_apply(modifier=modifier.name)
        for x, y in positions:
            bpy.ops.mesh.primitive_cylinder_add(
                vertices=64, radius=1.25, depth=4, location=(x, y, 1.56)
            )
            cut(insert, bpy.context.object)
            ring([(1.25, 0.79), (1.21, 0.83), (1.16, 0.68), (1.14, 0.32)], gun, x, y)
            ring([(1.75, 2.34), (1.25, 1.84), (1.25, 0.78)], resin, x, y)
        edge = insert.modifiers.new("Mould radius", "BEVEL")
        edge.width, edge.segments = 0.08, 3
        insert.modifiers.new("Weighted", "WEIGHTED_NORMAL")
        for label, x, y in [("2", -4, -2.92), ("1", 4, -2.92), ("3", 0, -1.26)]:
            relief(label, x, y, 2.34, 1.41, resin)
        for side in (-1, 1):
            box((side * 4.21, 8.67, 1.55), (1.6, 0.82, 1.25), shell, 0.19).rotation_euler.z = -side * 0.46
            box((side * 2.06, 7.1, 1.12), (1.9, 0.92, 1.65), resin, 0.16).rotation_euler.z = -side * 0.25
        box((0, 7.37, 1.52), (2.62, 0.46, 0.99), gun, 0.14)
    else:
        # Wide output bezel, narrow spring at twelve o'clock and the
        # diagonal polarising channel visible inside the recessed cup.
        sleeve = finish("131418", 0.31, 0.34, grain=True)
        ring([(10.9, -0.15), (10.9, 2.5), (10.7, 2.7), (8.645, 2.7),
              (8.195, 2.255), (8.184, 1.25), (8.16, -10.7)], sleeve)
        cylinder(8.2, -10.8, 0.2, bore, r=0.06)
        for side in (-1, 1):
            box((side * 4.82, side * 6.47, -3.97), (0.53, 3.36, 13.3), shell, 0.16).rotation_euler.z = -0.69
            box((side * 0.99, 7.68, 2.23), (2.1, 0.45, 0.78), nickel, 0.14).rotation_euler.z = -side * 0.13
        for x, y in positions:
            ring([(1.19, -10.7), (1.19, -0.2142), (1.1, 0.2), (1.083, 0.391),
                  (0.87, 0.73), (0.54, 0.93), (0.17, 1.03), (0, 1.04)], brass, x, y)


def make(name, fn, size=26, cells=1):
    if selected and name not in selected:
        return
    fn()
    if name == "trs":
        factor = 6.35 / 8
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
        128 if draft else (512 if name in ("out", "xlr", "trs", "sourceXlr", "sourceTS", "sourceTRS", "walnut", "tape") else 256)
    ) * cells
    # AUX is a reserved device name on Windows.
    stem = "aux-knob" if name == "aux" else name
    path = out / (stem + ".tmp.png")
    scene.render.filepath = str(path)
    bpy.ops.render.render(write_still=True)
    path.replace(out / (stem + ".png"))
    ground.hide_render = False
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
# Miniatures are independent orthographic illustrations with a shared 48 mm field.
def instrument(name):
    from mathutils import Matrix
    bright = finish("f8f8ef", .24, .25, .19)
    warm = finish("ecad45", .31, .48, .17)
    satin = finish("424653", .39, .32)
    steel = finish("cdd7e0", .29, .51, .17)
    blue = finish("1982ec", .25, .24, .17)
    cherry = finish("ed2620", .21, .18, .22)
    angle = 0

    def block(x, y, w, h, z, d, material, r=.25):
        return box((x, y, z), (w, h, d), material, r)

    def plate(points, z, d, material, r=.24):
        vertices = [(x, y, v) for v in (z, z+d) for x, y in points]
        n = len(points)
        faces = [tuple(reversed(range(n))), tuple(range(n, 2*n))]
        faces += [(i, (i+1)%n, (i+1)%n+n, i+n) for i in range(n)]
        mesh = bpy.data.meshes.new("Plate")
        mesh.from_pydata(vertices, [], faces)
        mesh.update()
        o = bpy.data.objects.new("Plate", mesh)
        scene.collection.objects.link(o)
        return part(o, material, r)

    def disc(x, y, radius, z, material, squash=1, depth=1):
        o = cylinder(radius, z, depth, material, x, y, r=.17)
        o.scale.y = squash
        return o

    if name == "iconDynamic":
        angle = 34
        plate([(-3,-21),(3,-21),(4.7,6),(-4.7,6)], .4, 4, satin, .95)
        block(0, 3, 10.6, 4, 2.6, 5, black, 1)
        block(0, .5, 9, 1.7, 2.8, 4.9, blue)
        block(0, -19, 6.6, 1.5, 2.6, 4.5, steel)
        block(-2.3, -8, .6, 14, 4.36, .14, iron)
        bpy.ops.mesh.primitive_uv_sphere_add(segments=48, ring_count=32, radius=8.4, location=(0,12,6))
        head = part(bpy.context.object, steel)
        for p in head.data.polygons:
            p.use_smooth = True
        # Crossed wires following the grille curvature.
        for axis in range(2):
            for i in range(-8,9):
                v = .96*i
                bpy.ops.mesh.primitive_torus_add(major_radius=m.sqrt(8.43**2-v*v),
                    minor_radius=.115,major_segments=48,minor_segments=6,
                    location=(v if axis else 0,0 if axis else v,0),
                    rotation=(0,m.pi/2,0) if axis else (m.pi/2,0,0))
                obj = part(bpy.context.object, iron)
                obj.matrix_world = Matrix.Translation((0,12,6)) @ Matrix.Rotation(.65,4,'Z') @ obj.matrix_world
        block(0,12,17.7,1.9,13.7,1.4,iron,.5)
        block(0,12.5,17.6,.72,14.4,.35,bright)
    elif name == "iconCondenser":
        angle = 18
        body = finish("d9b679",.34,.52,.14)
        block(0,-18,8,6,3,5,iron,1)
        block(0,-7,15,20,4,7,body,2.2)
        block(0,10,16.4,21,4,7,warm,3)
        block(0,10,14.2,18.8,7,3,black,1.35)
        for i in range(15):
            block(0,2+i*1.13,13.3,.68,8.6,.5,body)
        for i in range(-5,6):
            block(i*1.1,10,.39,17,8.8,.35,bright)
        block(0,10,1.65,19,9,1,warm)
        block(0,.2,16.3,2,7.7,2,iron)
        block(0,-14,15,1.45,7.4,1,bright)
        disc(0,-6,2.6,7.7,black)
        disc(0,-6,1.45,8.3,cherry)
    elif name == "iconRibbon":
        angle = 9
        block(0,-13,3.2,16,2.3,3,steel)
        block(0,-18,11,2,1.5,2,black)
        block(0,-12,21,2.6,2.7,2.4,steel)
        for side in [-1,1]:
            block(side*10, -3, 2.3,20,3,3,steel)
            disc(side*9.7,5,2,6,warm)
        block(0,5,15.7,30,4,7,steel,3.4)
        block(0,5,13,26,7,3,black,1.45)
        for i in range(-5,6):
            block(0,5+i*2.1,12.7,1,8.6,.85,steel)
        block(0,5,2.5,26,9,1,steel)
        block(0,5,4,5,10,.7,cherry)
    elif name in ("iconElectric","iconBass","iconAcoustic"):
        angle = -38 if name != "iconBass" else -49
        acoustic = name == "iconAcoustic"
        bass = name == "iconBass"
        maple = finish("efad56",.35,0,.18)
        rose = finish("683121",.47)
        if acoustic:
            pts = [(0,-22),(5,-21),(9,-18),(10,-14),(9,-11),(6.7,-8),(7.6,-4),
                   (7.2,-1),(5,1),(0,2)]
            pts += [(-x,y) for x,y in reversed(pts[1:-1])]
        else:
            pts = [(-3,-21),(3,-21),(7,-19),(8,-16),(7,-12),(5.8,-9),
                   (6,-6),(8,-4),(8.4,-1),(6.8,-2),(4,-4),(2,-3),
                   (-2,-2),(-4,0),(-5,4 if bass else 2),(-7,1),(-8,-3),
                   (-7,-6),(-6,-9),(-9,-14),(-9,-17),(-7,-20)]
        if bass:
            pts = [(x*.86,(y+22)*.84-22) for x,y in pts]
        plate(pts,1,3,bright if acoustic else rose if bass else cherry,.85)
        if acoustic or bass:
            plate([(x*(.91 if acoustic else .71),(y+10)*(.91 if acoustic else .79)-10) for x,y in pts],4,.6,maple if acoustic else finish("8f3f13",.24,.15,.12))
        if acoustic:
            disc(0,-7,4.2,4.9,rose)
            disc(0,-7,3.55,5.4,bright)
            disc(0,-7,3.15,5.9,black)
        else:
            plate([(-3,-14),(4,-14),(5,-12),(3,-6),(5,-4),(0,-3),(-3,-5)],4.75,.45,
                  black if bass else bright)
            for yy in (-7,-11):
                block(0,yy,6,1.85,5.8,.85,steel if bass else black)
            for yy in (-13,-16):
                disc(5,yy,.95,5.7,warm)
        block(0,5 if bass else 7,3.9,27 if bass else 23,5.1,1.3,maple)
        block(0,6,3.5,21,6,1.1,rose)
        for j in range(12):
            block(0,-3+j*1.56,3.5,.3,6.6,.25,steel)
        if bass:
            block(0,19,3.8,10,5,2,maple,.8)
            for j in range(4):
                disc(-2.9,15.7+j*2.5,1.28,5.4,steel)
            block(0,5,3.2,21,6.66,.36,black)
        else:
            block(0,19,4,7,5,2,maple,.6)
        for j in range(0 if bass else 3):
            for side in (-1,1):
                disc(side*2.4,17+j*2,.79,5.4,steel)
        block(0,-15,7.2,1.9,6,1.5,rose if acoustic else steel)
        for j in range(4):
            block((j-1.5)*.68,1,.14,32,6.97,.15,bright)
    elif name == "iconKeys":
        angle = 21
        block(0,0,42,23,2,4,black,1.3)
        block(0,7,41,8,4,2,satin,.6)
        for i in range(18):
            px = (i-8.5)*2.12
            block(px,-3.4,2,12.5,4,2,bright,.18)
            if i%7 not in (2,6) and i<17:
                block(px+1.06,-1,1.28,7.9,5.8,1.6,black,.18)
        block(0,7,9,4.5,5,1.4,black)
        block(0,7,7.8,3.6,6,.7,finish("2394ff",.32,0,2))
        for i in range(5):
            disc(-17+i*2.55,7,1,6,steel)
            block(7+i*2.55,7,1.75,3.7,6,1,blue if i<4 else cherry)
    else:
        for x,y in [(-14,-5),(14,-5),(-6,6),(6,6)]:
            block(x,y,10.4,10,3,5,blue,1.4)
            for off in [-4,3.7]:
                block(x,y+off,11,1.05,5.8,.9,steel)
            disc(x,y+4,5.7,6,bright,.34)
            for side in [-1,1]:
                block(x+side*3,y,.7,6,5.8,.8,steel)
        disc(0,-7,10.7,6,steel)
        disc(0,-7,9.6,6.8,blue)
        disc(0,-7,8.7,7.5,black)
        disc(3,-10,2,8.1,satin)
        for side in (-1,1):
            x = side*15
            block(x,5,1,18,1,1,steel)
            disc(x,13,7,7,warm,.38)
            disc(x,13.8,2,7.8,bright,.53)
            disc(x,14,.9,8.2,black)
    bpy.context.view_layer.update()
    for obj in hardware:
        obj.matrix_world = Matrix.Rotation(m.radians(angle),4,'Z') @ obj.matrix_world


for name in ("iconDynamic","iconCondenser","iconRibbon","iconElectric","iconBass",
             "iconAcoustic","iconDrums","iconKeys"):
    make(name, lambda: instrument(name), 48)


def plug(large):
    # Top view of the seated shell, strain relief and cable entry.
    body = finish("303137", 0.37, 0.14, grain=True)
    boot = finish("17181b", 0.5, grain=True)
    a = 9.5 if large else 6.3
    cylinder(a, 1.3, 2.5, nickel, r=0.5)
    cylinder(a * .94, 3, 2, black)
    cylinder(a * .91, 4.9, 3.4, body, r=.72)
    for j in range(24):
        angle = j * m.pi / 12
        box((a*.87*m.sin(angle), a*.87*m.cos(angle), 5), (.76, 1.2, 2.9), boot, .26).rotation_euler.z = -angle
    cylinder(a*.78, 6.5, .65, iron)
    cylinder(a*.71, 7.4, 1.6, boot, r=.65)
    for j in range(3):
        cylinder(a*.63-j*.47, 8.2+j*.63, .8, body, r=.24)
    cylinder(3.56, 10, .85, black)
    cylinder(2.85, 10.5, .52, rubber)


def grip():
    for x in (-1.85, 1.85):
        for j in range(6):
            y = (j-2.5)*3.65
            cylinder(1.36, .1, .2, black, x, y)
            cylinder(1.19, .57, 1.1, iron, x, y, r=.52)


make("plugXlr", lambda: plug(True), 32)
make("plugJack", lambda: plug(False), 24)
make("grip", grip, 24)
for name in ["sourceXlr", "sourceTRS", "sourceTS"]:
    make(name, lambda: jack(name), 42 if name == "sourceXlr" else 32)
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
