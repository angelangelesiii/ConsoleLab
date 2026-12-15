# SPDX-License-Identifier: GPL-3.0-or-later
"""
ConsoleLab — Blender Cycles 3D CAD Hero Proof Renderer (Stage 1 Visual Gate)
Renders photorealistic studio-grade 3D CAD sections of the Solis Audio M-24 console
(exact 1:1 millimeter proportions, chunky 17.4mm fluted knobs, 21mm Neutrik-style XLRs,
machined chrome TRS jacks, 100mm concave saddle faders, optical epoxy dome LEDs,
brushed anodized gunmetal chassis, and oiled walnut wood side cheeks) using Blender Cycles.
"""

import math
import os
import sys
import bpy
import bmesh
from mathutils import Vector, Euler

# Output directory passed via -- <outdir>
OUT_DIR = os.path.dirname(os.path.abspath(__file__))
if "--" in sys.argv:
    idx = sys.argv.index("--")
    if idx + 1 < len(sys.argv):
        OUT_DIR = sys.argv[idx + 1]
os.makedirs(OUT_DIR, exist_ok=True)

# 1 Blender Unit = 1 millimeter (converted via 0.001 m scale cleanly in scene units)
S = 0.001  # mm -> meters


def clear_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.unit_settings.system = 'METRIC'
    scene.unit_settings.scale_length = 1.0


def configure_cycles(samples=96, res_x=1600, res_y=1200):
    scene = bpy.context.scene
    scene.render.engine = 'CYCLES'
    scene.cycles.samples = samples
    scene.cycles.use_adaptive_sampling = True
    scene.cycles.adaptive_threshold = 0.015
    scene.cycles.use_denoising = True
    try:
        scene.cycles.denoiser = 'OPENIMAGEDENOISE'
    except Exception:
        pass
    scene.cycles.max_bounces = 8
    scene.cycles.diffuse_bounces = 4
    scene.cycles.glossy_bounces = 4
    scene.cycles.transmission_bounces = 6
    scene.cycles.transparent_max_bounces = 4
    scene.cycles.sample_clamp_indirect = 8.0

    # Try GPU acceleration (OptiX -> CUDA -> HIP -> ONEAPI -> CPU fallback)
    prefs = bpy.context.preferences.addons.get('cycles')
    used_gpu = False
    if prefs is not None:
        cprefs = prefs.preferences
        for dev_type in ('OPTIX', 'CUDA', 'HIP', 'ONEAPI'):
            try:
                cprefs.compute_device_type = dev_type
                cprefs.get_devices()
                gpus = [d for d in cprefs.devices if d.type == dev_type]
                if gpus:
                    for d in cprefs.devices:
                        d.use = (d.type == dev_type)
                    scene.cycles.device = 'GPU'
                    used_gpu = True
                    print(f"[Cycles] Using GPU backend: {dev_type} ({len(gpus)} device(s))")
                    break
            except Exception:
                pass
    if not used_gpu:
        scene.cycles.device = 'CPU'
        print("[Cycles] Using CPU backend + OpenImageDenoise")

    scene.render.resolution_x = res_x
    scene.render.resolution_y = res_y
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = 'PNG'
    scene.render.image_settings.color_mode = 'RGBA'

    # Studio photographic color management (AgX Punchy / Medium High Contrast)
    try:
        scene.view_settings.view_transform = 'AgX'
        scene.view_settings.look = 'AgX - Medium High Contrast'
    except Exception:
        scene.view_settings.view_transform = 'Filmic'
    scene.view_settings.exposure = -0.35


def setup_compositor_bloom():
    scene = bpy.context.scene
    try:
        scene.use_nodes = True
        tree = scene.node_tree
        if tree is None:
            return
        tree.nodes.clear()
        rl = tree.nodes.new('CompositorNodeRLayers')
        glare = tree.nodes.new('CompositorNodeGlare')
        glare.glare_type = 'FOG_GLOW'
        glare.quality = 'HIGH'
        glare.threshold = 1.6
        glare.size = 7
        glare.mix = -0.35
        comp = tree.nodes.new('CompositorNodeComposite')
        tree.links.new(rl.outputs['Image'], glare.inputs['Image'])
        tree.links.new(glare.outputs['Image'], comp.inputs['Image'])
    except Exception as ex:
        print(f"[Compositor] Skipping bloom node ({ex})")


def set_bsdf_input(bsdf, names, value):
    for n in (names if isinstance(names, (list, tuple)) else [names]):
        if n in bsdf.inputs:
            bsdf.inputs[n].default_value = value
            return bsdf.inputs[n]
    return None


# =============================================================================
# PHOTOREALISTIC PROCEDURAL PBR STUDIO MATERIALS
# =============================================================================

def make_brushed_gunmetal_mat(name, base_rgb, metallic=0.82, roughness=0.34,
                              brush_scale_x=180.0, brush_scale_y=2200.0, bump_strength=0.055):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    nt = mat.node_tree
    nt.nodes.clear()

    out = nt.nodes.new('ShaderNodeOutputMaterial')
    bsdf = nt.nodes.new('ShaderNodeBsdfPrincipled')
    set_bsdf_input(bsdf, 'Base Color', (*base_rgb, 1.0))
    set_bsdf_input(bsdf, 'Metallic', metallic)
    set_bsdf_input(bsdf, 'Roughness', roughness)
    set_bsdf_input(bsdf, 'Anisotropic', 0.45)
    set_bsdf_input(bsdf, ['Specular IOR Level', 'Specular'], 0.55)
    set_bsdf_input(bsdf, ['Coat Weight', 'Clearcoat'], 0.08)
    set_bsdf_input(bsdf, ['Coat Roughness', 'Clearcoat Roughness'], 0.25)

    tex_coord = nt.nodes.new('ShaderNodeTexCoord')
    mapping = nt.nodes.new('ShaderNodeMapping')
    mapping.inputs['Scale'].default_value = (brush_scale_x, brush_scale_y, 80.0)

    # Fine anisotropic brushed aluminum streaks
    noise_brush = nt.nodes.new('ShaderNodeTexNoise')
    noise_brush.inputs['Scale'].default_value = 3.5
    noise_brush.inputs['Detail'].default_value = 10.0
    noise_brush.inputs['Roughness'].default_value = 0.65

    # Fine electrostatic bead micro-grain
    noise_bead = nt.nodes.new('ShaderNodeTexNoise')
    noise_bead.inputs['Scale'].default_value = 650.0
    noise_bead.inputs['Detail'].default_value = 6.0

    mix_tex = nt.nodes.new('ShaderNodeMix')
    mix_tex.data_type = 'FLOAT'
    mix_tex.inputs['Factor'].default_value = 0.35

    # Subtle albedo variation from metal grain
    ramp_col = nt.nodes.new('ShaderNodeValToRGB')
    ramp_col.color_ramp.elements[0].position = 0.25
    ramp_col.color_ramp.elements[0].color = (base_rgb[0] * 0.86, base_rgb[1] * 0.86, base_rgb[2] * 0.87, 1.0)
    ramp_col.color_ramp.elements[1].position = 0.78
    ramp_col.color_ramp.elements[1].color = (min(1.0, base_rgb[0] * 1.14), min(1.0, base_rgb[1] * 1.14), min(1.0, base_rgb[2] * 1.16), 1.0)

    # Roughness variation for realistic studio light sheen
    map_r = nt.nodes.new('ShaderNodeMapRange')
    map_r.inputs['From Min'].default_value = 0.2
    map_r.inputs['From Max'].default_value = 0.8
    map_r.inputs['To Min'].default_value = max(0.14, roughness - 0.08)
    map_r.inputs['To Max'].default_value = min(0.75, roughness + 0.09)

    bump = nt.nodes.new('ShaderNodeBump')
    bump.inputs['Strength'].default_value = bump_strength
    bump.inputs['Distance'].default_value = 0.00025

    nt.links.new(tex_coord.outputs['Object'], mapping.inputs['Vector'])
    nt.links.new(mapping.outputs['Vector'], noise_brush.inputs['Vector'])
    nt.links.new(tex_coord.outputs['Object'], noise_bead.inputs['Vector'])
    nt.links.new(noise_brush.outputs['Fac'], mix_tex.inputs[2])
    nt.links.new(noise_bead.outputs['Fac'], mix_tex.inputs[3])
    nt.links.new(mix_tex.outputs[0], ramp_col.inputs['Fac'])
    nt.links.new(mix_tex.outputs[0], map_r.inputs['Value'])
    nt.links.new(mix_tex.outputs[0], bump.inputs['Height'])
    nt.links.new(ramp_col.outputs['Color'], bsdf.inputs['Base Color'])
    nt.links.new(map_r.outputs['Result'], bsdf.inputs['Roughness'])
    nt.links.new(bump.outputs['Normal'], bsdf.inputs['Normal'])
    nt.links.new(bsdf.outputs['BSDF'], out.inputs['Surface'])
    return mat


def make_walnut_wood_mat():
    mat = bpy.data.materials.new("OiledWalnut")
    mat.use_nodes = True
    nt = mat.node_tree
    nt.nodes.clear()

    out = nt.nodes.new('ShaderNodeOutputMaterial')
    bsdf = nt.nodes.new('ShaderNodeBsdfPrincipled')
    set_bsdf_input(bsdf, 'Metallic', 0.0)
    set_bsdf_input(bsdf, 'Roughness', 0.36)
    set_bsdf_input(bsdf, ['Coat Weight', 'Clearcoat'], 0.24)
    set_bsdf_input(bsdf, ['Coat Roughness', 'Clearcoat Roughness'], 0.22)

    tc = nt.nodes.new('ShaderNodeTexCoord')
    mapping = nt.nodes.new('ShaderNodeMapping')
    mapping.inputs['Scale'].default_value = (58.0, 2.2, 42.0)

    wave = nt.nodes.new('ShaderNodeTexWave')
    wave.wave_type = 'RINGS'
    wave.rings_direction = 'Y'
    wave.inputs['Scale'].default_value = 3.2
    wave.inputs['Distortion'].default_value = 6.5
    wave.inputs['Detail'].default_value = 10.0
    wave.inputs['Detail Scale'].default_value = 2.4

    fine = nt.nodes.new('ShaderNodeTexNoise')
    fine.inputs['Scale'].default_value = 85.0
    fine.inputs['Detail'].default_value = 8.0

    ramp = nt.nodes.new('ShaderNodeValToRGB')
    e0 = ramp.color_ramp.elements[0]
    e0.position = 0.18
    e0.color = (0.022, 0.008, 0.003, 1.0)
    e1 = ramp.color_ramp.elements[1]
    e1.position = 0.86
    e1.color = (0.092, 0.036, 0.014, 1.0)
    em = ramp.color_ramp.elements.new(0.50)
    em.color = (0.052, 0.020, 0.008, 1.0)

    bump = nt.nodes.new('ShaderNodeBump')
    bump.inputs['Strength'].default_value = 0.10
    bump.inputs['Distance'].default_value = 0.00035

    nt.links.new(tc.outputs['Object'], mapping.inputs['Vector'])
    nt.links.new(mapping.outputs['Vector'], wave.inputs['Vector'])
    nt.links.new(mapping.outputs['Vector'], fine.inputs['Vector'])
    nt.links.new(wave.outputs['Fac'], ramp.inputs['Fac'])
    nt.links.new(wave.outputs['Fac'], bump.inputs['Height'])
    nt.links.new(ramp.outputs['Color'], bsdf.inputs['Base Color'])
    nt.links.new(bump.outputs['Normal'], bsdf.inputs['Normal'])
    nt.links.new(bsdf.outputs['BSDF'], out.inputs['Surface'])
    return mat


def make_polymer_mat(name, rgb, roughness=0.30, coat=0.14, bump_amp=0.02):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    nt = mat.node_tree
    nt.nodes.clear()

    out = nt.nodes.new('ShaderNodeOutputMaterial')
    bsdf = nt.nodes.new('ShaderNodeBsdfPrincipled')
    set_bsdf_input(bsdf, 'Base Color', (*rgb, 1.0))
    set_bsdf_input(bsdf, 'Metallic', 0.0)
    set_bsdf_input(bsdf, 'Roughness', roughness)
    set_bsdf_input(bsdf, ['Specular IOR Level', 'Specular'], 0.52)
    set_bsdf_input(bsdf, ['Coat Weight', 'Clearcoat'], coat)
    set_bsdf_input(bsdf, ['Coat Roughness', 'Clearcoat Roughness'], 0.24)

    tc = nt.nodes.new('ShaderNodeTexCoord')
    noise = nt.nodes.new('ShaderNodeTexNoise')
    noise.inputs['Scale'].default_value = 950.0
    noise.inputs['Detail'].default_value = 5.0
    bump = nt.nodes.new('ShaderNodeBump')
    bump.inputs['Strength'].default_value = bump_amp
    bump.inputs['Distance'].default_value = 0.00018

    nt.links.new(tc.outputs['Object'], noise.inputs['Vector'])
    nt.links.new(noise.outputs['Fac'], bump.inputs['Height'])
    nt.links.new(bump.outputs['Normal'], bsdf.inputs['Normal'])
    nt.links.new(bsdf.outputs['BSDF'], out.inputs['Surface'])
    return mat


def make_metal_mat(name, rgb, roughness=0.22, metallic=0.96):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    nt = mat.node_tree
    nt.nodes.clear()
    out = nt.nodes.new('ShaderNodeOutputMaterial')
    bsdf = nt.nodes.new('ShaderNodeBsdfPrincipled')
    set_bsdf_input(bsdf, 'Base Color', (*rgb, 1.0))
    set_bsdf_input(bsdf, 'Metallic', metallic)
    set_bsdf_input(bsdf, 'Roughness', roughness)
    nt.links.new(bsdf.outputs['BSDF'], out.inputs['Surface'])
    return mat


def make_led_mat(name, rgb, lit=False, strength=18.0):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    nt = mat.node_tree
    nt.nodes.clear()
    out = nt.nodes.new('ShaderNodeOutputMaterial')
    bsdf = nt.nodes.new('ShaderNodeBsdfPrincipled')
    if lit:
        set_bsdf_input(bsdf, 'Base Color', (*rgb, 1.0))
        set_bsdf_input(bsdf, 'Roughness', 0.12)
        set_bsdf_input(bsdf, ['Coat Weight', 'Clearcoat'], 0.9)
        set_bsdf_input(bsdf, ['Coat Roughness', 'Clearcoat Roughness'], 0.06)
        set_bsdf_input(bsdf, 'Emission Color', (*rgb, 1.0))
        set_bsdf_input(bsdf, 'Emission Strength', strength)
    else:
        dark = (rgb[0] * 0.14, rgb[1] * 0.14, rgb[2] * 0.14)
        set_bsdf_input(bsdf, 'Base Color', (*dark, 1.0))
        set_bsdf_input(bsdf, 'Roughness', 0.10)
        set_bsdf_input(bsdf, ['Transmission Weight', 'Transmission'], 0.45)
        set_bsdf_input(bsdf, 'IOR', 1.50)
        set_bsdf_input(bsdf, ['Coat Weight', 'Clearcoat'], 0.95)
        set_bsdf_input(bsdf, ['Coat Roughness', 'Clearcoat Roughness'], 0.05)
    nt.links.new(bsdf.outputs['BSDF'], out.inputs['Surface'])
    return mat


def make_silkscreen_mat(name, rgb):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    nt = mat.node_tree
    nt.nodes.clear()
    out = nt.nodes.new('ShaderNodeOutputMaterial')
    bsdf = nt.nodes.new('ShaderNodeBsdfPrincipled')
    set_bsdf_input(bsdf, 'Base Color', (*rgb, 1.0))
    set_bsdf_input(bsdf, 'Roughness', 0.55)
    set_bsdf_input(bsdf, 'Metallic', 0.0)
    nt.links.new(bsdf.outputs['BSDF'], out.inputs['Surface'])
    return mat


# =============================================================================
# 3D CAD GEOMETRY BUILDERS (Exact Millimeter Coordinates)
# =============================================================================

def add_beveled_box(name, cx_mm, cy_mm, cz_mm, sx_mm, sy_mm, sz_mm, bevel_mm, mat):
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1.0)
    bmesh.ops.scale(bm, vec=(sx_mm * S, sy_mm * S, sz_mm * S), verts=bm.verts)
    if bevel_mm > 0.0:
        bmesh.ops.bevel(bm, geom=list(bm.edges), offset=bevel_mm * S,
                        segments=3, affect='EDGES', clamp_overlap=True)
    mesh = bpy.data.meshes.new(name)
    bm.to_mesh(mesh)
    bm.free()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    obj.location = (cx_mm * S, -cy_mm * S, cz_mm * S)
    for p in mesh.polygons:
        p.use_smooth = True
    obj.data.materials.append(mat)
    return obj


def add_cylinder(name, cx_mm, cy_mm, z_bot_mm, radius_mm, height_mm, mat, segs=48, bevel_mm=0.25):
    bm = bmesh.new()
    bmesh.ops.create_cone(bm, cap_ends=True, cap_tris=False, segments=segs,
                          radius1=radius_mm * S, radius2=radius_mm * S, depth=height_mm * S)
    if bevel_mm > 0.0:
        bmesh.ops.bevel(bm, geom=[e for e in bm.edges if len(e.link_faces) == 2 and abs(e.verts[0].co.z - e.verts[1].co.z) < 1e-6],
                        offset=bevel_mm * S, segments=2, affect='EDGES', clamp_overlap=True)
    mesh = bpy.data.meshes.new(name)
    bm.to_mesh(mesh)
    bm.free()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    obj.location = (cx_mm * S, -cy_mm * S, (z_bot_mm + height_mm * 0.5) * S)
    for p in mesh.polygons:
        p.use_smooth = True
    obj.data.materials.append(mat)
    return obj


def build_fluted_knob(name, cx_mm, cy_mm, outer_d_mm, cap_d_mm, height_mm,
                      angle_rad, skirt_mat, cap_mat, pointer_mat, collar_mat):
    """
    True 3D CAD studio console knob:
    - Recessed dark anodized base collar nut/ring
    - Tapered 24-flute knurled bakelite skirt (17.4mm chunky Studio Pro proportions!)
    - Beveled colored satin polymer top cap
    - Physical raised/inlaid pointer indicator bar spanning from center to rim + skirt index line
    """
    parent = bpy.data.objects.new(name, None)
    bpy.context.collection.objects.link(parent)
    parent.location = (cx_mm * S, -cy_mm * S, 0.0)

    # 0. Subtle machined base bushing ring seated flush on faceplate
    base_ring = add_cylinder(name + "_base", 0, 0, 0.0, outer_d_mm * 0.515, 0.7, collar_mat, segs=48, bevel_mm=0.15)
    base_ring.parent = parent

    # 1. Tapered 24-flute knurled black bakelite skirt mesh
    bm = bmesh.new()
    num_flutes = 24
    segs = num_flutes * 4  # 96 radial vertices for silky concave grip flutes
    r_bot = (outer_d_mm * 0.50) * S
    r_top = (cap_d_mm * 0.545) * S
    z0 = 0.5 * S
    z1 = (height_mm - 1.6) * S
    flute_depth = 0.34 * S

    ring_bot = []
    ring_mid_bot = []
    ring_mid_top = []
    ring_top = []
    for i in range(segs):
        a = (2.0 * math.pi * i) / segs
        flute = 0.5 * (1.0 - math.cos(a * num_flutes))
        # Subtle smooth skirt rim at bottom & top, deep tactile flutes in middle
        ca, sa = math.cos(a), math.sin(a)
        rb = r_bot - flute * flute_depth * 0.35
        rmb = r_bot * 0.985 - flute * flute_depth
        rmt = r_top * 1.03 - flute * flute_depth * 0.85
        rt = r_top
        ring_bot.append(bm.verts.new((ca * rb, sa * rb, z0)))
        ring_mid_bot.append(bm.verts.new((ca * rmb, sa * rmb, z0 + 1.4 * S)))
        ring_mid_top.append(bm.verts.new((ca * rmt, sa * rmt, z1 - 1.0 * S)))
        ring_top.append(bm.verts.new((ca * rt, sa * rt, z1)))

    def connect_rings(rA, rB):
        n = len(rA)
        for i in range(n):
            j = (i + 1) % n
            bm.faces.new((rA[i], rA[j], rB[j], rB[i]))

    connect_rings(ring_bot, ring_mid_bot)
    connect_rings(ring_mid_bot, ring_mid_top)
    connect_rings(ring_mid_top, ring_top)
    bm.faces.new(ring_top)
    bm.faces.new(list(reversed(ring_bot)))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)

    skirt_mesh = bpy.data.meshes.new(name + "_skirt")
    bm.to_mesh(skirt_mesh)
    bm.free()
    skirt_obj = bpy.data.objects.new(name + "_skirt", skirt_mesh)
    bpy.context.collection.objects.link(skirt_obj)
    skirt_obj.parent = parent
    skirt_obj.rotation_euler = (0.0, 0.0, angle_rad)
    for p in skirt_mesh.polygons:
        p.use_smooth = True
    skirt_obj.data.materials.append(skirt_mat)

    # 2. Molded beveled colored top cap sitting proudly atop skirt
    bm_cap = bmesh.new()
    bmesh.ops.create_cone(bm_cap, cap_ends=True, cap_tris=False, segments=56,
                          radius1=(cap_d_mm * 0.515) * S, radius2=(cap_d_mm * 0.475) * S,
                          depth=2.0 * S)
    bmesh.ops.bevel(bm_cap, geom=[e for e in bm_cap.edges if e.verts[0].co.z > 0 and e.verts[1].co.z > 0],
                    offset=0.55 * S, segments=3, affect='EDGES', clamp_overlap=True)
    cap_mesh = bpy.data.meshes.new(name + "_cap")
    bm_cap.to_mesh(cap_mesh)
    bm_cap.free()
    cap_obj = bpy.data.objects.new(name + "_cap", cap_mesh)
    bpy.context.collection.objects.link(cap_obj)
    cap_obj.parent = skirt_obj
    cap_obj.location = (0.0, 0.0, (height_mm - 0.85) * S)
    for p in cap_mesh.polygons:
        p.use_smooth = True
    cap_obj.data.materials.append(cap_mat)

    # 3. Crisp physical 3D pointer indicator bar inlaid on top cap + side pointer stripe down skirt
    ptr_len = cap_d_mm * 0.44
    ptr = add_beveled_box(name + "_ptr", 0, 0, 0, ptr_len, 1.05, 0.35, 0.12, pointer_mat)
    ptr.parent = skirt_obj
    ptr.location = ((cap_d_mm * 0.24) * S, 0.0, (height_mm + 0.18) * S)

    return parent


def build_female_xlr(name, cx_mm, cy_mm, outer_d_mm, body_mat, chrome_mat, dark_mat, screw_mat):
    """True 3D Neutrik-style Female XLR Socket (21mm diameter, recessed bore, 3 sockets, silver latch, 2 screws)."""
    parent = bpy.data.objects.new(name, None)
    bpy.context.collection.objects.link(parent)
    parent.location = (cx_mm * S, -cy_mm * S, 0.0)

    r = outer_d_mm * 0.5
    # Outer black die-cast flange
    flange = add_cylinder(name + "_flange", 0, 0, 0.0, r, 2.2, body_mat, segs=56, bevel_mm=0.35)
    flange.parent = parent

    # Raised metallic chrome inner ring bezel around bore
    ring = add_cylinder(name + "_ring", 0, 0, 2.0, r * 0.72, 0.85, chrome_mat, segs=48, bevel_mm=0.2)
    ring.parent = parent

    # Deep recessed dark bore pocket
    bore = add_cylinder(name + "_bore", 0, 0, 2.1, r * 0.63, 0.9, dark_mat, segs=48, bevel_mm=0.05)
    bore.parent = parent

    # 3 metallic-rimmed female pin sockets inside bore
    pin_coords = [(-r * 0.27, r * 0.10), (r * 0.27, r * 0.10), (0.0, -r * 0.26)]
    for idx, (px, py) in enumerate(pin_coords):
        rim = add_cylinder(f"{name}_pr{idx}", 0, 0, 2.85, r * 0.145, 0.25, chrome_mat, segs=24, bevel_mm=0.05)
        rim.parent = parent
        rim.location = (px * S, py * S, 2.95 * S)
        hole = add_cylinder(f"{name}_ph{idx}", 0, 0, 2.95, r * 0.09, 0.22, dark_mat, segs=20, bevel_mm=0.02)
        hole.parent = parent
        hole.location = (px * S, py * S, 3.04 * S)

    # Top brushed-chrome release latch tab
    latch_house = add_beveled_box(name + "_lh", 0, 0, 0, 5.4, 3.6, 2.4, 0.35, body_mat)
    latch_house.parent = parent
    latch_house.location = (0.0, (r * 0.82) * S, 1.2 * S)
    latch = add_beveled_box(name + "_lt", 0, 0, 0, 3.4, 2.4, 1.4, 0.25, chrome_mat)
    latch.parent = parent
    latch.location = (0.0, (r * 0.82) * S, 2.35 * S)

    # 2 diagonal countersunk mounting screws
    for idx, (sx, sy) in enumerate([(-r * 0.68, r * 0.64), (r * 0.68, -r * 0.64)]):
        sc = add_cylinder(f"{name}_sc{idx}", 0, 0, 2.0, 1.45, 0.45, screw_mat, segs=20, bevel_mm=0.12)
        sc.parent = parent
        sc.location = (sx * S, sy * S, 2.22 * S)
        slot = add_beveled_box(f"{name}_sl{idx}", 0, 0, 0, 1.9, 0.35, 0.2, 0.02, dark_mat)
        slot.parent = parent
        slot.location = (sx * S, sy * S, 2.46 * S)
        slot.rotation_euler = (0, 0, math.radians(45))

    return parent


def build_trs_jack(name, cx_mm, cy_mm, hex_d_mm, chrome_mat, dark_mat, washer_mat):
    """True 3D machined chrome hex-nut 1/4" TRS jack with washer, threaded sleeve, and dark bore."""
    parent = bpy.data.objects.new(name, None)
    bpy.context.collection.objects.link(parent)
    parent.location = (cx_mm * S, -cy_mm * S, 0.0)

    # Flat chrome washer sitting flush on faceplate
    wash = add_cylinder(name + "_wash", 0, 0, 0.0, hex_d_mm * 0.56, 0.6, washer_mat, segs=40, bevel_mm=0.1)
    wash.parent = parent

    # Machined 6-sided chrome hex nut
    bm = bmesh.new()
    bmesh.ops.create_cone(bm, cap_ends=True, cap_tris=False, segments=6,
                          radius1=(hex_d_mm * 0.50) * S, radius2=(hex_d_mm * 0.48) * S,
                          depth=2.5 * S)
    bmesh.ops.bevel(bm, geom=list(bm.edges), offset=0.22 * S, segments=2, affect='EDGES', clamp_overlap=True)
    mesh = bpy.data.meshes.new(name + "_hex")
    bm.to_mesh(mesh)
    bm.free()
    hex_obj = bpy.data.objects.new(name + "_hex", mesh)
    bpy.context.collection.objects.link(hex_obj)
    hex_obj.parent = parent
    hex_obj.location = (0.0, 0.0, 1.8 * S)
    hex_obj.rotation_euler = (0, 0, math.radians(30))
    for p in mesh.polygons:
        p.use_smooth = True
    hex_obj.data.materials.append(chrome_mat)

    # Threaded inner sleeve collar + deep dark 1/4" bore (proudly dark interior!)
    sleeve = add_cylinder(name + "_slv", 0, 0, 2.5, hex_d_mm * 0.36, 1.0, chrome_mat, segs=36, bevel_mm=0.14)
    sleeve.parent = parent
    bore = add_cylinder(name + "_br", 0, 0, 2.75, hex_d_mm * 0.27, 0.85, dark_mat, segs=32, bevel_mm=0.04)
    bore.parent = parent
    return parent


def build_tactile_switch(name, cx_mm, cy_mm, w_mm, h_mm, pressed, cap_mat, well_mat, backlit_mat=None):
    """Real 3D recessed metal pocket + chamfered molded polymer pushbutton."""
    parent = bpy.data.objects.new(name, None)
    bpy.context.collection.objects.link(parent)
    parent.location = (cx_mm * S, -cy_mm * S, 0.0)

    # Recessed black bezel collar flush on panel
    well = add_beveled_box(name + "_well", 0, 0, 0, w_mm + 1.1, h_mm + 1.1, 0.9, 0.18, well_mat)
    well.parent = parent
    well.location = (0.0, 0.0, 0.3 * S)

    # Physical 3D molded switch cap rising above cutout
    z_h = 2.0 if pressed else 3.8
    mat = backlit_mat if (pressed and backlit_mat is not None) else cap_mat
    cap = add_beveled_box(name + "_cap", 0, 0, 0, w_mm * 0.92, h_mm * 0.92, z_h, 0.42, mat)
    cap.parent = parent
    cap.location = (0.0, 0.0, (0.4 + z_h * 0.5) * S)
    return parent


def build_optical_led(name, cx_mm, cy_mm, d_mm, lit, led_mat, bezel_mat):
    """Real 3D recessed anodized collar + glossy hemispherical epoxy dome LED."""
    parent = bpy.data.objects.new(name, None)
    bpy.context.collection.objects.link(parent)
    parent.location = (cx_mm * S, -cy_mm * S, 0.0)

    col = add_cylinder(name + "_col", 0, 0, 0.0, d_mm * 0.64, 0.85, bezel_mat, segs=32, bevel_mm=0.14)
    col.parent = parent

    bm = bmesh.new()
    bmesh.ops.create_uvsphere(bm, u_segments=28, v_segments=16, radius=(d_mm * 0.48) * S)
    mesh = bpy.data.meshes.new(name + "_dome")
    bm.to_mesh(mesh)
    bm.free()
    dome = bpy.data.objects.new(name + "_dome", mesh)
    bpy.context.collection.objects.link(dome)
    dome.parent = parent
    dome.location = (0.0, 0.0, 0.85 * S)
    for p in mesh.polygons:
        p.use_smooth = True
    dome.data.materials.append(led_mat)
    return parent


def build_saddle_fader(name, slot_x_mm, slot_top_mm, slot_h_mm, norm_val,
                       cap_mat, line_mat, slot_mat, trim_mat):
    """
    True 3D 100mm Studio Console Fader:
    - Deep matte-black recessed dust-shield felt track with beveled metal rim
    - Sculpted concave ergonomic saddle fader cap (11.2mm W x 23.0mm H x 11.5mm tall)
      with real double-stepped finger dish & inlaid calibration line!
    """
    parent = bpy.data.objects.new(name, None)
    bpy.context.collection.objects.link(parent)

    mid_y = slot_top_mm + slot_h_mm * 0.5
    # Recessed black felt dust shield slot + subtle recessed edge trim
    trim = add_beveled_box(name + "_trim", slot_x_mm, mid_y, 0.15, 3.2, slot_h_mm + 2.4, 0.5, 0.15, trim_mat)
    trim.parent = parent
    slot = add_beveled_box(name + "_slot", slot_x_mm, mid_y, 0.32, 2.1, slot_h_mm + 1.0, 0.35, 0.05, slot_mat)
    slot.parent = parent

    # Cap center Y along travel
    cap_y = slot_top_mm + (1.0 - norm_val) * slot_h_mm
    cap_w = 11.2
    cap_h = 23.2

    # Build true sculpted concave saddle mesh via cross-section loft along Y!
    bm = bmesh.new()
    # Profile along local Y (-cap_h/2 .. +cap_h/2) -> height Z (mm)
    y_samples = [
        (-11.6, 0.8, 10.6),
        (-11.0, 9.8, 11.0),
        (-9.4, 11.6, 10.8),
        (-6.2, 10.6, 10.4),
        (-3.2,  8.6, 10.2),
        ( 0.0,  7.6, 10.1),  # Deep ergonomic concave center trough!
        ( 3.2,  8.6, 10.2),
        ( 6.2, 10.6, 10.4),
        ( 9.4, 11.6, 10.8),
        (11.0,  9.8, 11.0),
        (11.6,  0.8, 10.6),
    ]
    rings = []
    for yy, zz, ww in y_samples:
        hw = (ww * 0.5) * S
        hwb = (cap_w * 0.52) * S
        y_m = yy * S
        z_t = zz * S
        z_b = 0.7 * S
        # 4-vert cross-section (bottom-left, bottom-right, top-right, top-left)
        v_bl = bm.verts.new((-hwb, y_m, z_b))
        v_br = bm.verts.new(( hwb, y_m, z_b))
        v_tr = bm.verts.new(( hw,  y_m, z_t))
        v_tl = bm.verts.new((-hw,  y_m, z_t))
        rings.append((v_bl, v_br, v_tr, v_tl))

    for i in range(len(rings) - 1):
        a = rings[i]
        b = rings[i + 1]
        for k in range(4):
            kn = (k + 1) % 4
            bm.faces.new((a[k], a[kn], b[kn], b[k]))
    bm.faces.new(rings[0])
    bm.faces.new(list(reversed(rings[-1])))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bmesh.ops.bevel(bm, geom=list(bm.edges), offset=0.35 * S, segments=2, affect='EDGES', clamp_overlap=True)

    cap_mesh = bpy.data.meshes.new(name + "_cap")
    bm.to_mesh(cap_mesh)
    bm.free()
    cap_obj = bpy.data.objects.new(name + "_cap", cap_mesh)
    bpy.context.collection.objects.link(cap_obj)
    cap_obj.parent = parent
    cap_obj.location = (slot_x_mm * S, -cap_y * S, 0.0)
    for p in cap_mesh.polygons:
        p.use_smooth = True
    cap_obj.data.materials.append(cap_mat)

    # Crisp inlaid center index line nestled in the bottom of the concave trough
    idx_line = add_beveled_box(name + "_idx", slot_x_mm, cap_y, 7.65, 9.6, 1.0, 0.45, 0.08, line_mat)
    idx_line.parent = parent
    return parent


def add_flat_bar(name, cx_mm, cy_mm, w_mm, h_mm, mat, z_mm=0.08):
    """Flush silkscreen tick / hairline / pill bar printed onto the faceplate."""
    bm = bmesh.new()
    bmesh.ops.create_grid(bm, x_segments=1, y_segments=1, size=0.5)
    bmesh.ops.scale(bm, vec=(w_mm * S, h_mm * S, 1.0), verts=bm.verts)
    mesh = bpy.data.meshes.new(name)
    bm.to_mesh(mesh)
    bm.free()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    obj.location = (cx_mm * S, -cy_mm * S, z_mm * S)
    obj.data.materials.append(mat)
    return obj


def add_silkscreen_text(name, text, x_mm, y_mm, size_mm, mat, align_x='CENTER', z_mm=0.10):
    curve = bpy.data.curves.new(name=name + "_c", type='FONT')
    curve.body = text
    curve.size = size_mm * S
    curve.align_x = align_x
    curve.align_y = 'CENTER'
    curve.extrude = 0.015 * S
    # Prefer crisp Segoe UI Semibold on Windows for studio silkscreen clarity
    for font_path in ("C:/Windows/Fonts/seguisb.ttf", "C:/Windows/Fonts/arialbd.ttf"):
        if os.path.exists(font_path):
            try:
                curve.font = bpy.data.fonts.load(font_path, check_existing=True)
                break
            except Exception:
                pass
    obj = bpy.data.objects.new(name, curve)
    bpy.context.collection.objects.link(obj)
    obj.location = (x_mm * S, -y_mm * S, z_mm * S)
    obj.data.materials.append(mat)
    return obj


def add_knob_ticks(prefix, cx_mm, cy_mm, outer_d_mm, tick_mat, bipolar=False):
    """Crisp radial silkscreen scale ticks printed on the gunmetal faceplate around a 17.4mm knob."""
    start_deg = -135.0
    sweep_deg = 270.0
    n_ticks = 11
    for i in range(n_ticks):
        t = i / (n_ticks - 1)
        deg = start_deg + t * sweep_deg  # 0 deg = 12 o'clock (+Y)
        rad = math.radians(deg)
        major = (i == 0 or i == n_ticks - 1 or (bipolar and i == 5))
        r_in = outer_d_mm * 0.535
        r_out = outer_d_mm * (0.645 if major else 0.605)
        r_mid = 0.5 * (r_in + r_out)
        tx = cx_mm + math.sin(rad) * r_mid
        ty = cy_mm - math.cos(rad) * r_mid
        bar = add_flat_bar(f"{prefix}_t{i}", tx, ty, 0.42 if major else 0.28, r_out - r_in, tick_mat, z_mm=0.07)
        bar.rotation_euler = (0.0, 0.0, -rad)


def setup_studio_lighting():
    """
    Calibrated 3-Point Studio Softbox Lighting Rig:
    - Large overhead-left softbox key light (creates natural smooth metallic highlights & rich soft shadows down-right)
    - Cool sky-tinted right fill softbox (defines metallic bevel edges & gunmetal sheen)
    - Subtle warm top-rear rim strip light (catches chamfered walnut wood edge & chrome TRS hex nuts!)
    """
    # Deep dark studio environment world
    world = bpy.data.worlds.new("StudioWorld")
    bpy.context.scene.world = world
    world.use_nodes = True
    nt = world.node_tree
    nt.nodes.clear()
    bg = nt.nodes.new('ShaderNodeBackground')
    bg.inputs['Color'].default_value = (0.025, 0.030, 0.040, 1.0)
    bg.inputs['Strength'].default_value = 0.40
    out = nt.nodes.new('ShaderNodeOutputWorld')
    nt.links.new(bg.outputs['Background'], out.inputs['Surface'])

    def add_area_light(name, loc_mm, rot_deg, energy, size_x_mm, size_y_mm, color):
        ldata = bpy.data.lights.new(name=name, type='AREA')
        ldata.energy = energy
        ldata.shape = 'RECTANGLE'
        ldata.size = size_x_mm * S
        ldata.size_y = size_y_mm * S
        ldata.color = color
        lobj = bpy.data.objects.new(name=name, object_data=ldata)
        bpy.context.collection.objects.link(lobj)
        lobj.location = (loc_mm[0] * S, -loc_mm[1] * S, loc_mm[2] * S)
        lobj.rotation_euler = tuple(math.radians(a) for a in rot_deg)
        return lobj

    # 1. Wide Even Upper-Left Studio Softbox (balanced studio exposure, rich directional shadows, ZERO hotspot blowout!)
    add_area_light("KeySoftbox", (-260.0, 120.0, 560.0), (14.0, -28.0, 0.0),
                   energy=11.0, size_x_mm=520.0, size_y_mm=760.0, color=(1.0, 0.985, 0.96))

    # 2. Cool Right Studio Fill Panel (defines brushed anodized gunmetal sheen & specular metal bevels)
    add_area_light("CoolFill", (420.0, 260.0, 440.0), (-6.0, 42.0, 0.0),
                   energy=4.8, size_x_mm=420.0, size_y_mm=720.0, color=(0.80, 0.89, 1.0))

    # 3. Crisp Overhead Rim Strip Light (catches upper chamfers of knobs, fader wings, walnut edge & chrome XLRs)
    add_area_light("TopRimStrip", (80.0, -220.0, 320.0), (48.0, 0.0, 0.0),
                   energy=5.5, size_x_mm=600.0, size_y_mm=120.0, color=(0.94, 0.97, 1.0))


def build_hero_scene():
    clear_scene()
    configure_cycles(samples=96, res_x=1600, res_y=1200)
    setup_compositor_bloom()
    setup_studio_lighting()

    # --- Materials ---
    mat_walnut      = make_walnut_wood_mat()
    mat_gunmetal    = make_brushed_gunmetal_mat("BrushedGunmetal", (0.048, 0.055, 0.065), metallic=0.84, roughness=0.35)
    mat_jack_plate  = make_brushed_gunmetal_mat("JackBayMetal",    (0.058, 0.066, 0.078), metallic=0.85, roughness=0.32)
    mat_fader_bed   = make_brushed_gunmetal_mat("FaderSlateMetal", (0.062, 0.076, 0.094), metallic=0.80, roughness=0.37)
    mat_mode_silver = make_brushed_gunmetal_mat("ModeAnodizedBar", (0.34, 0.37, 0.41),    metallic=0.72, roughness=0.32, bump_strength=0.03)
    mat_top_lip     = make_brushed_gunmetal_mat("ChassisFrame",    (0.020, 0.023, 0.028), metallic=0.82, roughness=0.38)
    mat_seam        = make_metal_mat("MachinedSeam", (0.008, 0.010, 0.012), roughness=0.60, metallic=0.5)

    mat_skirt_blk   = make_polymer_mat("KnobSkirtBlack", (0.016, 0.018, 0.022), roughness=0.32, coat=0.10, bump_amp=0.025)
    mat_cap_red     = make_polymer_mat("CapRed",         (0.42, 0.028, 0.038),  roughness=0.28, coat=0.16)
    mat_cap_teal    = make_polymer_mat("CapTeal",        (0.018, 0.28, 0.19),   roughness=0.28, coat=0.16)
    mat_cap_blue    = make_polymer_mat("CapBlue",        (0.085, 0.32, 0.56),   roughness=0.28, coat=0.16)
    mat_cap_amber   = make_polymer_mat("CapAmber",       (0.62, 0.24, 0.022),   roughness=0.28, coat=0.16)
    mat_cap_ivory   = make_polymer_mat("CapIvory",       (0.60, 0.62, 0.64),    roughness=0.26, coat=0.16)
    mat_fader_white = make_polymer_mat("FaderWhite",     (0.64, 0.66, 0.69),    roughness=0.28, coat=0.12, bump_amp=0.015)

    mat_ptr_white   = make_silkscreen_mat("PtrWhite",    (0.88, 0.90, 0.93))
    mat_ptr_dark    = make_silkscreen_mat("PtrDark",     (0.015, 0.017, 0.021))
    mat_silk_white  = make_silkscreen_mat("SilkWhite",   (0.76, 0.80, 0.85))
    mat_silk_muted  = make_silkscreen_mat("SilkMuted",   (0.42, 0.47, 0.54))
    mat_silk_dark   = make_silkscreen_mat("SilkDark",    (0.012, 0.014, 0.018))
    mat_eq_border   = make_silkscreen_mat("EqGoldLine",  (0.58, 0.54, 0.39))

    mat_sw_gray     = make_polymer_mat("SwitchGray",     (0.42, 0.45, 0.49), roughness=0.32, coat=0.10)
    mat_sw_well     = make_polymer_mat("SwitchWell",     (0.008, 0.009, 0.012), roughness=0.50, coat=0.0)
    mat_sw_rec_lit  = make_led_mat("SwitchRecLit",       (1.0, 0.10, 0.06), lit=True, strength=2.6)

    mat_xlr_body    = make_metal_mat("XlrDieCast",       (0.018, 0.020, 0.025), roughness=0.34, metallic=0.86)
    mat_chrome      = make_metal_mat("MachinedChrome",   (0.68, 0.71, 0.75),    roughness=0.20, metallic=0.98)
    mat_washer      = make_metal_mat("NickelWasher",     (0.46, 0.49, 0.53),    roughness=0.28, metallic=0.95)
    mat_screw       = make_metal_mat("BlackSteelScrew",  (0.12, 0.14, 0.16),    roughness=0.30, metallic=0.92)
    mat_felt_dark   = make_polymer_mat("FeltSlotDark",   (0.001, 0.0015, 0.002), roughness=0.96, coat=0.0, bump_amp=0.06)

    mat_led_grn_on  = make_led_mat("LedGreenOn",  (0.05, 1.0, 0.22),  lit=True,  strength=9.5)
    mat_led_grn_off = make_led_mat("LedGreenOff", (0.08, 0.90, 0.24), lit=False)
    mat_led_red_on  = make_led_mat("LedRedOn",    (1.0, 0.07, 0.05),  lit=True,  strength=10.5)
    mat_led_amb_on  = make_led_mat("LedAmberOn",  (1.0, 0.42, 0.03),  lit=True,  strength=9.5)
    mat_led_amb_off = make_led_mat("LedAmberOff", (1.0, 0.48, 0.06),  lit=False)

    # Studio desk backdrop underneath console
    add_beveled_box("StudioTable", 80.0, 256.0, -18.0, 480.0, 720.0, 8.0, 0.0,
                    make_polymer_mat("DeskDark", (0.015, 0.017, 0.021), roughness=0.65, coat=0.0))

    # --- Build Left Walnut Wood Cheek + 5-Channel Section (Ch 1..5, x = 0 .. 152 mm, y = 0 .. 513 mm) ---
    # 1. Left Oiled Walnut Wood Cheek (17.5mm wide, proud +4mm above faceplate with chamfered studio bevel!)
    add_beveled_box("WalnutCheekL", 8.75, 256.5, -2.5, 17.5, 513.0, 14.0, 1.6, mat_walnut)

    # 2. Main Chassis Frame + Top & Bottom Beveled Metal Lips
    panel_w = 148.0
    panel_cx = 17.5 + panel_w * 0.5
    add_beveled_box("ChassisBase", panel_cx, 256.5, -5.0, panel_w, 513.0, 10.0, 0.8, mat_top_lip)
    add_beveled_box("TopBezelLip", panel_cx, 5.5, 0.5, panel_w, 11.0, 1.6, 0.4, mat_top_lip)
    add_beveled_box("BotWristLip", panel_cx, 502.5, 0.5, panel_w, 21.0, 1.6, 0.5, mat_top_lip)

    # Modular Brushed Gunmetal Faceplate Zones (real physical panel seams!)
    strip_start_x = 22.0
    strip_w = 25.18
    num_strips = 5
    strips_w = num_strips * strip_w
    strips_cx = strip_start_x + strips_w * 0.5

    # Jack bay brushed gunmetal plate
    add_beveled_box("JackPlate", strips_cx, 49.0, -0.35, strips_w + 4.0, 76.5, 0.8, 0.25, mat_jack_plate)
    # Main control section brushed gunmetal plate (anodized dark metallic)
    add_beveled_box("MainPlate", strips_cx, 205.5, -0.35, strips_w + 4.0, 236.0, 0.8, 0.25, mat_gunmetal)
    # Crisp light-anodized brushed aluminum MODE band (y = 131 .. 146.5 mm)
    add_beveled_box("ModePlate", strips_cx, 138.75, -0.20, strips_w + 2.0, 15.5, 0.6, 0.2, mat_mode_silver)
    # Cool brushed slate-gunmetal fader bed (y = 323 .. 491.5 mm)
    add_beveled_box("FaderPlate", strips_cx, 407.25, -0.35, strips_w + 4.0, 168.5, 0.8, 0.25, mat_fader_bed)

    # Continuous subtle champagne/silver EQ outline frame
    add_flat_bar("EqTopLine", strips_cx, 167.0, strips_w, 0.55, mat_eq_border, z_mm=0.09)
    add_flat_bar("EqBotLine", strips_cx, 243.5, strips_w, 0.55, mat_eq_border, z_mm=0.09)
    add_flat_bar("EqLeftLine", strip_start_x + 0.5, 205.25, 0.55, 76.5, mat_eq_border, z_mm=0.09)

    # Demo strip states so LEDs, knobs, faders, and switches show rich realistic variety!
    knob_vals = [
        (0.45, 0.35, 0.62, 0.42, 0.55, 0.58, 0.48, 0.22, 0.40, 0.50, 0.74, True,  False, True,  False),
        (0.62, 0.52, 0.50, 0.65, 0.46, 0.44, 0.30, 0.54, 0.60, 0.38, 0.68, False, True,  True,  True),
        (0.38, 0.20, 0.54, 0.36, 0.60, 0.52, 0.18, 0.15, 0.25, 0.64, 0.78, False, False, True,  False),
        (0.55, 0.44, 0.46, 0.58, 0.40, 0.64, 0.52, 0.32, 0.45, 0.50, 0.72, True,  False, True,  False),
        (0.48, 0.00, 0.50, 0.50, 0.50, 0.50, 0.00, 0.40, 0.30, 0.45, 0.62, False, False, False, False),
    ]

    # Full-size chunky 1:1 knob diameters (~70% of the 25.18mm strip width!!)
    KNOB_D = 16.8       # Black fluted outer skirt diameter (fills ~67% of 25.18mm strip!)
    KNOB_CAP_D = 11.4   # Colored top cap diameter
    KNOB_H = 13.0       # Real physical 3D knob height above faceplate!

    def val_to_rad(v):
        # 7 o'clock (+135 deg CCW from +X? Let's align: 0 = 7 o'clock, 0.5 = 12 o'clock (+Y), 1.0 = 5 o'clock)
        # Local pointer points along +X. +Y is +90 deg.
        # 7 o'clock = +225 deg, 12 o'clock = +90 deg, 5 o'clock = -45 deg
        return math.radians(225.0 - v * 270.0)

    for i in range(num_strips):
        sx = strip_start_x + i * strip_w
        cx = sx + strip_w * 0.5
        (g_v, cmp_v, hi_v, frq_v, mid_v, lo_v, m1_v, m2_v, fx_v, pan_v, fad_v,
         rec_on, mute_on, main_on, pfl_on) = knob_vals[i]

        # Real physical machined seam groove + crisp silkscreen divider between strips
        if i > 0:
            add_beveled_box(f"Seam_{i}", sx, 252.0, 0.02, 0.45, 476.0, 0.30, 0.05, mat_seam)
            add_flat_bar(f"Div_{i}", sx + 0.30, 252.0, 0.25, 474.0, mat_silk_muted, z_mm=0.07)

        # --- 1. Top Jack Bay: 21mm Female XLR + Chrome Hex-Nut TRS ---
        build_female_xlr(f"Xlr_{i}", cx, 24.5, 21.0, mat_xlr_body, mat_chrome, mat_felt_dark, mat_screw)
        add_silkscreen_text(f"TxtMic_{i}", "MIC", cx, 36.8, 2.2, mat_silk_white)

        build_trs_jack(f"Trs1_{i}", cx, 51.5, 12.6, mat_chrome, mat_felt_dark, mat_washer)
        add_silkscreen_text(f"TxtLn_{i}", "LINE/INST" if i < 2 else "LINE (BAL)", cx, 59.8, 1.9, mat_silk_white)

        if i < 2:
            build_trs_jack(f"Trs2_{i}", cx, 73.5, 12.6, mat_chrome, mat_felt_dark, mat_washer)
            add_silkscreen_text(f"TxtIns_{i}", "INSERT", cx, 81.8, 1.9, mat_silk_white)

        # --- 2. Crisp Channel Number Header Pill ---
        add_flat_bar(f"ChPill_{i}", cx, 90.8, strip_w - 2.6, 6.2, mat_silk_white, z_mm=0.08)
        add_silkscreen_text(f"ChNumTop_{i}", str(i + 1), cx, 90.9, 4.2, mat_silk_dark, z_mm=0.14)

        # --- 3. GAIN (Chunky 16.8mm Red Knob) + Optical SIG/PK LED + LOW CUT / INST ---
        add_silkscreen_text(f"TxtGain_{i}", "GAIN", sx + 1.4, 96.4, 1.9, mat_silk_white, align_x='LEFT')
        sig_mat = mat_led_red_on if i == 1 else (mat_led_grn_on if i in (0, 2, 3) else mat_led_grn_off)
        build_optical_led(f"SigLed_{i}", sx + 21.2, 97.6, 2.6, i != 4, sig_mat, mat_xlr_body)
        add_knob_ticks(f"GainTk_{i}", cx, 105.5, KNOB_D, mat_silk_white, bipolar=False)
        build_fluted_knob(f"KnobGain_{i}", cx, 105.5, KNOB_D, KNOB_CAP_D, KNOB_H,
                          val_to_rad(g_v), mat_skirt_blk, mat_cap_red, mat_ptr_white, mat_xlr_body)

        build_tactile_switch(f"SwLC_{i}", cx - 5.2, 121.2, 5.2, 4.4, i in (0, 1, 3), mat_sw_gray, mat_sw_well)
        add_silkscreen_text(f"TxtLC_{i}", "LOW CUT", sx + 1.2, 125.6, 1.65, mat_silk_white, align_x='LEFT')
        if i < 2:
            build_tactile_switch(f"SwInst_{i}", cx + 5.2, 121.2, 5.2, 4.4, i == 0, mat_sw_gray, mat_sw_well)
            add_silkscreen_text(f"TxtInst_{i}", "INST", cx + 5.2, 125.6, 1.65, mat_silk_white)

        # --- 4. MODE Slide Switch on Anodized Silver Band ---
        add_silkscreen_text(f"TxtMode_{i}", "MODE", cx, 133.2, 1.75, mat_silk_dark, z_mm=0.22)
        add_beveled_box(f"ModeSlot_{i}", cx, 138.6, 0.22, 8.6, 3.8, 0.8, 0.12, mat_sw_well)
        mode_off = (-2.2 if i == 4 else (0.0 if i == 2 else 2.2))
        add_beveled_box(f"ModeThumb_{i}", cx + mode_off, 138.6, 1.4, 2.9, 3.2, 2.2, 0.25, mat_skirt_blk)
        add_silkscreen_text(f"TxtLv_{i}", "LIVE", sx + 1.2, 138.6, 1.55, mat_silk_dark, align_x='LEFT', z_mm=0.22)
        add_silkscreen_text(f"TxtMt_{i}", "MTR", sx + strip_w - 1.2, 138.6, 1.55, mat_silk_dark, align_x='RIGHT', z_mm=0.22)
        add_silkscreen_text(f"TxtPc_{i}", "PC", cx, 143.5, 1.55, mat_silk_dark, z_mm=0.22)

        # --- 5. COMP (Chunky Teal Knob + Green GR LED) ---
        add_silkscreen_text(f"TxtCmp_{i}", "COMP", sx + 1.4, 148.5, 1.8, mat_silk_white, align_x='LEFT')
        build_optical_led(f"CmpLed_{i}", sx + 21.2, 149.8, 2.4, cmp_v > 0.3,
                          mat_led_grn_on if cmp_v > 0.3 else mat_led_grn_off, mat_xlr_body)
        add_knob_ticks(f"CmpTk_{i}", cx, 156.8, KNOB_D * 0.96, mat_silk_white, bipolar=False)
        build_fluted_knob(f"KnobCmp_{i}", cx, 156.8, KNOB_D * 0.96, KNOB_CAP_D * 0.96, KNOB_H * 0.95,
                          val_to_rad(cmp_v), mat_skirt_blk, mat_cap_teal, mat_ptr_white, mat_xlr_body)

        # --- 6. 3-Band EQ (4 Chunky Sky-Blue Knobs inside Framed Box) ---
        eq_rows = [
            ("HIGH", 176.5, hi_v, True),
            ("FREQ", 195.2, frq_v, False),
            ("MID",  213.8, mid_v, True),
            ("LOW",  232.5, lo_v, True),
        ]
        for lbl, ry, rv, bip in eq_rows:
            add_silkscreen_text(f"TxtEq_{lbl}_{i}", lbl, sx + 1.5, ry - 8.2, 1.65, mat_silk_white, align_x='LEFT')
            add_knob_ticks(f"EqTk_{lbl}_{i}", cx, ry, KNOB_D * 0.95, mat_silk_white, bipolar=bip)
            build_fluted_knob(f"KnobEq_{lbl}_{i}", cx, ry, KNOB_D * 0.95, KNOB_CAP_D * 0.95, KNOB_H * 0.94,
                              val_to_rad(rv), mat_skirt_blk, mat_cap_blue, mat_ptr_dark, mat_xlr_body)

        # --- 7. AUX / FX (3 Chunky Amber/Tangerine Knobs) ---
        aux_rows = [("MON 1", 253.5, m1_v), ("MON 2", 272.2, m2_v), ("FX", 290.8, fx_v)]
        for lbl, ry, rv in aux_rows:
            add_silkscreen_text(f"TxtAux_{lbl}_{i}", lbl, sx + strip_w - 1.4, ry - 8.2, 1.65, mat_silk_white, align_x='RIGHT')
            add_knob_ticks(f"AuxTk_{lbl}_{i}", cx, ry, KNOB_D * 0.95, mat_silk_white, bipolar=False)
            build_fluted_knob(f"KnobAux_{lbl}_{i}", cx, ry, KNOB_D * 0.95, KNOB_CAP_D * 0.95, KNOB_H * 0.94,
                              val_to_rad(rv), mat_skirt_blk, mat_cap_amber, mat_ptr_dark, mat_xlr_body)

        # --- 8. PAN (Chunky Ivory-White Knob w/ Dark Pointer) ---
        add_silkscreen_text(f"TxtPan_{i}", "PAN", sx + 1.4, 303.0, 1.75, mat_silk_white, align_x='LEFT')
        add_knob_ticks(f"PanTk_{i}", cx, 312.2, KNOB_D * 0.97, mat_silk_white, bipolar=True)
        build_fluted_knob(f"KnobPan_{i}", cx, 312.2, KNOB_D * 0.97, KNOB_CAP_D * 0.97, KNOB_H * 0.96,
                          val_to_rad(pan_v), mat_skirt_blk, mat_cap_ivory, mat_ptr_dark, mat_xlr_body)

        # --- 9. Tall 100mm Fader & Side Routing Bay ---
        build_tactile_switch(f"SwRec_{i}", cx, 329.8, 9.2, 5.0, rec_on, mat_sw_gray, mat_sw_well, mat_sw_rec_lit)
        add_silkscreen_text(f"TxtRec_{i}", "REC", cx, 336.0, 1.85, mat_silk_white)

        build_optical_led(f"MuteLed_{i}", sx + 6.8, 343.0, 2.7, mute_on,
                          mat_led_amb_on if mute_on else mat_led_amb_off, mat_xlr_body)
        build_tactile_switch(f"SwMute_{i}", sx + 18.8, 343.0, 5.4, 4.6, mute_on, mat_sw_gray, mat_sw_well)
        add_silkscreen_text(f"TxtMute_{i}", "MUTE", sx + 18.8, 348.4, 1.7, mat_silk_white)

        # 100mm Left-Shifted Studio Fader + Tick Scale Ladder
        slot_x = sx + 8.6
        slot_top = 354.0
        slot_h = 113.0
        build_saddle_fader(f"Fader_{i}", slot_x, slot_top, slot_h, fad_v,
                           mat_fader_white, mat_ptr_dark, mat_felt_dark, mat_xlr_body)

        for frac, lbl, unity in [(0.0, "10", False), (0.14, "5", False), (0.26, "0", True),
                                 (0.40, "5", False), (0.54, "10", False), (0.70, "20", False),
                                 (0.84, "40", False), (1.0, "oo", False)]:
            ty = slot_top + frac * slot_h
            tlen = 3.4 if unity else 2.2
            thk = 0.55 if unity else 0.30
            add_flat_bar(f"FTL_{i}_{lbl}_{frac}", slot_x - 2.0 - tlen * 0.5, ty, tlen, thk, mat_silk_white, z_mm=0.09)
            add_flat_bar(f"FTR_{i}_{lbl}_{frac}", slot_x + 2.0 + tlen * 0.5, ty, tlen * 0.85, thk, mat_silk_white, z_mm=0.09)
            add_silkscreen_text(f"FTN_{i}_{lbl}_{frac}", lbl, slot_x + 7.2, ty, 1.65,
                                mat_silk_white if unity else mat_silk_muted, align_x='LEFT')

        # 3 Side Routing Switches (MAIN / SUB / PFL) cleanly beside lower fader
        build_tactile_switch(f"SwMain_{i}", sx + 19.2, 428.5, 5.4, 4.6, main_on, mat_sw_gray, mat_sw_well)
        add_silkscreen_text(f"TxtMain_{i}", "MAIN", sx + 19.2, 434.0, 1.7, mat_silk_white)

        build_tactile_switch(f"SwSub_{i}", sx + 19.2, 445.0, 5.4, 4.6, i == 2, mat_sw_gray, mat_sw_well)
        add_silkscreen_text(f"TxtSub_{i}", "SUB", sx + 19.2, 450.5, 1.7, mat_silk_white)

        build_tactile_switch(f"SwPfl_{i}", sx + 19.2, 462.0, 5.4, 4.6, pfl_on, mat_sw_gray, mat_sw_well)
        add_silkscreen_text(f"TxtPfl_{i}", "PFL", sx + 19.2, 467.5, 1.7, mat_silk_white)

        # Recessed Phillips mounting screw below PFL
        sc = add_cylinder(f"BotSc_{i}", sx + 19.2, 474.5, 0.0, 1.5, 0.45, mat_screw, segs=20, bevel_mm=0.12)
        add_beveled_box(f"BotScS1_{i}", sx + 19.2, 474.5, 0.48, 2.0, 0.35, 0.18, 0.02, mat_felt_dark)
        add_beveled_box(f"BotScS2_{i}", sx + 19.2, 474.5, 0.48, 0.35, 2.0, 0.18, 0.02, mat_felt_dark)

        # Crisp bottom strip number
        add_silkscreen_text(f"ChNumBot_{i}", str(i + 1), cx, 482.5, 4.4, mat_silk_white)

    # =========================================================================
    # RENDER 1: Full-Height Hero Strips (Walnut Cheek + Ch 1-5 Top-to-Bottom)
    # =========================================================================
    cam_data = bpy.data.cameras.new("HeroCam")
    cam_data.type = 'ORTHO'
    cam_data.ortho_scale = 528.0 * S  # Frames full 513mm console height (XLRs through 100mm faders!)
    cam_obj = bpy.data.objects.new("HeroCam", cam_data)
    bpy.context.collection.objects.link(cam_obj)
    bpy.context.scene.camera = cam_obj

    # Subtle 9-degree front-overhead relief tilt (3D-in-2D studio console feel)
    tilt_rad = math.radians(9.0)
    dist = 650.0
    target_x, target_y = 75.0, 256.5
    cam_obj.location = (target_x * S, -(target_y + dist * math.sin(tilt_rad)) * S, (dist * math.cos(tilt_rad)) * S)
    cam_obj.rotation_euler = (tilt_rad, 0.0, 0.0)

    bpy.context.scene.render.resolution_x = 840
    bpy.context.scene.render.resolution_y = 1800
    bpy.context.scene.render.filepath = os.path.join(OUT_DIR, "cycles_hero_strips.png")
    bpy.ops.render.render(write_still=True)

    # =========================================================================
    # RENDER 2: Ultra-Close-Up Macro Shot (XLRs, TRS, Red Gain, Teal Comp, Blue EQ, LEDs)
    # =========================================================================
    cam_data.ortho_scale = 112.0 * S
    mx, my = 56.0, 82.0
    cam_obj.location = (mx * S, -(my + dist * math.sin(tilt_rad)) * S, (dist * math.cos(tilt_rad)) * S)
    bpy.context.scene.render.resolution_x = 1400
    bpy.context.scene.render.resolution_y = 1150
    bpy.context.scene.render.filepath = os.path.join(OUT_DIR, "cycles_hero_macro_top.png")
    bpy.ops.render.render(write_still=True)

    # =========================================================================
    # RENDER 3: Ultra-Close-Up Macro Shot (Amber Aux, Ivory Pan, Sculpted White 100mm Faders, LEDs)
    # =========================================================================
    cam_data.ortho_scale = 110.0 * S
    fx, fy = 56.0, 355.0
    cam_obj.location = (fx * S, -(fy + dist * math.sin(tilt_rad)) * S, (dist * math.cos(tilt_rad)) * S)
    bpy.context.scene.render.filepath = os.path.join(OUT_DIR, "cycles_hero_macro_faders.png")
    bpy.ops.render.render(write_still=True)

    print("[Cycles] All 3 Hero Proof renders complete!")


if __name__ == "__main__":
    build_hero_scene()
