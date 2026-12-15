# SPDX-License-Identifier: GPL-3.0-or-later
"""
ConsoleLab — Blender Cycles Modular 3D CAD Asset Kit Generator (Stage 2)
Generates a complete, clean-room, studio matte-satin modular hardware kit:
  - 7x 64-frame (8x8 = 2048x2048) 256px rotating cylindrical studio knob atlases
  - 4x ridged 100mm concave saddle fader caps (128x256 RGBA w/ Cycles shadow catcher)
  - Female & Male 21mm Neutrik-style XLRs, satin-chrome hex-nut TRS, RCA jacks
  - Molded UP/DOWN & backlit REC switches, optical epoxy dome LEDs (OFF/ON + bloom)
  - Matte bead-blasted brushed gunmetal, slate, titanium, satin walnut & cobalt aluminum panels
All sprites use ~9 deg front-overhead orthographic relief + Shadow Catcher alpha shadows!
"""

import math
import os
import sys
import bpy
import bmesh

OUT_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "assets", "cycles"))
if "--" in sys.argv:
    idx = sys.argv.index("--")
    if idx + 1 < len(sys.argv):
        OUT_DIR = sys.argv[idx + 1]
os.makedirs(OUT_DIR, exist_ok=True)

S = 0.001  # 1 mm -> 0.001 m
TILT_RAD = math.radians(9.0)


def clear_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.unit_settings.system = 'METRIC'
    scene.unit_settings.scale_length = 1.0


def configure_cycles(samples=48, res_x=256, res_y=256, transparent=True):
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
    scene.cycles.max_bounces = 6
    scene.cycles.diffuse_bounces = 3
    scene.cycles.glossy_bounces = 3
    scene.cycles.transmission_bounces = 4
    scene.cycles.sample_clamp_indirect = 6.0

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
                    break
            except Exception:
                pass
    if not used_gpu:
        scene.cycles.device = 'CPU'

    scene.render.film_transparent = transparent
    scene.render.resolution_x = res_x
    scene.render.resolution_y = res_y
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = 'PNG'
    scene.render.image_settings.color_mode = 'RGBA' if transparent else 'RGB'
    scene.render.image_settings.compression = 85

    try:
        scene.view_settings.view_transform = 'AgX'
        scene.view_settings.look = 'AgX - Medium Contrast'
    except Exception:
        scene.view_settings.view_transform = 'Filmic'
    scene.view_settings.exposure = -0.15


def set_bsdf(bsdf, names, value):
    for n in (names if isinstance(names, (list, tuple)) else [names]):
        if n in bsdf.inputs:
            bsdf.inputs[n].default_value = value
            return


def setup_matte_studio_lighting():
    """
    Broad, evenly diffused studio lighting (infinite parallel SUN + soft ambient sky):
    - ZERO glossy glare hotspot!
    - 100% mathematically identical directional lighting & soft shadow angle across every cell of 8x8 atlases!
    """
    world = bpy.data.worlds.new("StudioWorld")
    bpy.context.scene.world = world
    nt = world.node_tree
    nt.nodes.clear()
    bg = nt.nodes.new('ShaderNodeBackground')
    bg.inputs['Color'].default_value = (0.16, 0.175, 0.20, 1.0)
    bg.inputs['Strength'].default_value = 0.72
    out = nt.nodes.new('ShaderNodeOutputWorld')
    nt.links.new(bg.outputs['Background'], out.inputs['Surface'])

    def add_sun(name, rot_deg, energy, angle_deg, color):
        ld = bpy.data.lights.new(name=name, type='SUN')
        ld.energy = energy
        ld.angle = math.radians(angle_deg)
        ld.color = color
        lo = bpy.data.objects.new(name=name, object_data=ld)
        bpy.context.collection.objects.link(lo)
        lo.rotation_euler = tuple(math.radians(a) for a in rot_deg)
        return lo

    # Primary soft diffused upper-left overhead key light (casts gentle grounded shadows down-right)
    add_sun("KeySun", (26.0, -24.0, 0.0), energy=2.25, angle_deg=18.0, color=(1.0, 0.99, 0.97))
    # Subtle cool right fill light (lifts shadow side so brushed metal & knurling never crush to flat black)
    add_sun("FillSun", (-14.0, 38.0, 0.0), energy=0.68, angle_deg=35.0, color=(0.86, 0.92, 1.0))
    # Gentle top rim edge catchlight (defines top bevels & horizontal fader ridges cleanly!)
    add_sun("RimSun", (46.0, 0.0, 0.0), energy=0.52, angle_deg=26.0, color=(0.96, 0.98, 1.0))


def add_shadow_catcher(size_x_mm, size_y_mm, cx_mm=0.0, cy_mm=0.0):
    bm = bmesh.new()
    bmesh.ops.create_grid(bm, x_segments=1, y_segments=1, size=0.5)
    bmesh.ops.scale(bm, vec=(size_x_mm * S, size_y_mm * S, 1.0), verts=bm.verts)
    mesh = bpy.data.meshes.new("ShadowCatcher")
    bm.to_mesh(mesh)
    bm.free()
    obj = bpy.data.objects.new("ShadowCatcher", mesh)
    bpy.context.collection.objects.link(obj)
    obj.location = (cx_mm * S, -cy_mm * S, 0.0)
    obj.is_shadow_catcher = True
    mat = bpy.data.materials.new("CatcherMat")
    bsdf = mat.node_tree.nodes.get("Principled BSDF")
    set_bsdf(bsdf, 'Base Color', (0.12, 0.13, 0.15, 1.0))
    set_bsdf(bsdf, 'Roughness', 0.85)
    obj.data.materials.append(mat)
    return obj


def setup_ortho_camera(ortho_scale_mm, cx_mm=0.0, cy_mm=0.0, tilt_rad=TILT_RAD):
    cam_data = bpy.data.cameras.new("Cam")
    cam_data.type = 'ORTHO'
    cam_data.ortho_scale = ortho_scale_mm * S
    cam_obj = bpy.data.objects.new("Cam", cam_data)
    bpy.context.collection.objects.link(cam_obj)
    bpy.context.scene.camera = cam_obj
    dist = 500.0
    cam_obj.location = (cx_mm * S, -(cy_mm + dist * math.sin(tilt_rad)) * S, (dist * math.cos(tilt_rad)) * S)
    cam_obj.rotation_euler = (tilt_rad, 0.0, 0.0)
    return cam_obj


# =============================================================================
# MATTE / SATIN STUDIO MATERIALS (Zero Wet Plastic Glare!)
# =============================================================================

def make_satin_polymer(name, rgb, roughness=0.48, bump_amp=0.016):
    mat = bpy.data.materials.new(name)
    nt = mat.node_tree
    nt.nodes.clear()
    out = nt.nodes.new('ShaderNodeOutputMaterial')
    bsdf = nt.nodes.new('ShaderNodeBsdfPrincipled')
    set_bsdf(bsdf, 'Base Color', (*rgb, 1.0))
    set_bsdf(bsdf, 'Metallic', 0.0)
    set_bsdf(bsdf, 'Roughness', roughness)
    set_bsdf(bsdf, ['Specular IOR Level', 'Specular'], 0.36)
    set_bsdf(bsdf, ['Coat Weight', 'Clearcoat'], 0.0)

    tc = nt.nodes.new('ShaderNodeTexCoord')
    noise = nt.nodes.new('ShaderNodeTexNoise')
    noise.inputs['Scale'].default_value = 850.0
    noise.inputs['Detail'].default_value = 5.0
    bump = nt.nodes.new('ShaderNodeBump')
    bump.inputs['Strength'].default_value = bump_amp
    bump.inputs['Distance'].default_value = 0.00015
    nt.links.new(tc.outputs['Object'], noise.inputs['Vector'])
    nt.links.new(noise.outputs['Fac'], bump.inputs['Height'])
    nt.links.new(bump.outputs['Normal'], bsdf.inputs['Normal'])
    nt.links.new(bsdf.outputs['BSDF'], out.inputs['Surface'])
    return mat


def make_satin_metal(name, rgb, roughness=0.32, metallic=0.92):
    mat = bpy.data.materials.new(name)
    nt = mat.node_tree
    nt.nodes.clear()
    out = nt.nodes.new('ShaderNodeOutputMaterial')
    bsdf = nt.nodes.new('ShaderNodeBsdfPrincipled')
    set_bsdf(bsdf, 'Base Color', (*rgb, 1.0))
    set_bsdf(bsdf, 'Metallic', metallic)
    set_bsdf(bsdf, 'Roughness', roughness)
    set_bsdf(bsdf, ['Specular IOR Level', 'Specular'], 0.45)
    nt.links.new(bsdf.outputs['BSDF'], out.inputs['Surface'])
    return mat


def make_matte_panel_mat(name, base_rgb, metallic=0.52, roughness=0.54,
                         scale_x=180.0, scale_y=1800.0, bump_amp=0.032):
    mat = bpy.data.materials.new(name)
    nt = mat.node_tree
    nt.nodes.clear()
    out = nt.nodes.new('ShaderNodeOutputMaterial')
    bsdf = nt.nodes.new('ShaderNodeBsdfPrincipled')
    set_bsdf(bsdf, 'Metallic', metallic)
    set_bsdf(bsdf, 'Anisotropic', 0.0)
    set_bsdf(bsdf, ['Specular IOR Level', 'Specular'], 0.32)
    set_bsdf(bsdf, ['Coat Weight', 'Clearcoat'], 0.0)

    tc = nt.nodes.new('ShaderNodeTexCoord')
    mp = nt.nodes.new('ShaderNodeMapping')
    mp.inputs['Scale'].default_value = (scale_x, scale_y, 80.0)

    brush = nt.nodes.new('ShaderNodeTexNoise')
    brush.inputs['Scale'].default_value = 2.8
    brush.inputs['Detail'].default_value = 10.0
    brush.inputs['Roughness'].default_value = 0.65

    bead = nt.nodes.new('ShaderNodeTexNoise')
    bead.inputs['Scale'].default_value = 520.0
    bead.inputs['Detail'].default_value = 6.0

    mix_n = nt.nodes.new('ShaderNodeMix')
    mix_n.data_type = 'FLOAT'
    mix_n.inputs['Factor'].default_value = 0.45

    ramp = nt.nodes.new('ShaderNodeValToRGB')
    ramp.color_ramp.elements[0].position = 0.22
    ramp.color_ramp.elements[0].color = (base_rgb[0] * 0.90, base_rgb[1] * 0.90, base_rgb[2] * 0.91, 1.0)
    ramp.color_ramp.elements[1].position = 0.80
    ramp.color_ramp.elements[1].color = (min(1.0, base_rgb[0] * 1.10), min(1.0, base_rgb[1] * 1.10), min(1.0, base_rgb[2] * 1.12), 1.0)

    mr = nt.nodes.new('ShaderNodeMapRange')
    mr.inputs['To Min'].default_value = max(0.35, roughness - 0.06)
    mr.inputs['To Max'].default_value = min(0.82, roughness + 0.06)

    bump = nt.nodes.new('ShaderNodeBump')
    bump.inputs['Strength'].default_value = bump_amp
    bump.inputs['Distance'].default_value = 0.0002

    nt.links.new(tc.outputs['Object'], mp.inputs['Vector'])
    nt.links.new(mp.outputs['Vector'], brush.inputs['Vector'])
    nt.links.new(tc.outputs['Object'], bead.inputs['Vector'])
    nt.links.new(brush.outputs['Fac'], mix_n.inputs[2])
    nt.links.new(bead.outputs['Fac'], mix_n.inputs[3])
    nt.links.new(mix_n.outputs[0], ramp.inputs['Fac'])
    nt.links.new(mix_n.outputs[0], mr.inputs['Value'])
    nt.links.new(mix_n.outputs[0], bump.inputs['Height'])
    nt.links.new(ramp.outputs['Color'], bsdf.inputs['Base Color'])
    nt.links.new(mr.outputs['Result'], bsdf.inputs['Roughness'])
    nt.links.new(bump.outputs['Normal'], bsdf.inputs['Normal'])
    nt.links.new(bsdf.outputs['BSDF'], out.inputs['Surface'])
    return mat


def make_matte_walnut_mat():
    mat = bpy.data.materials.new("SatinWalnut")
    nt = mat.node_tree
    nt.nodes.clear()
    out = nt.nodes.new('ShaderNodeOutputMaterial')
    bsdf = nt.nodes.new('ShaderNodeBsdfPrincipled')
    set_bsdf(bsdf, 'Metallic', 0.0)
    set_bsdf(bsdf, 'Roughness', 0.54)
    set_bsdf(bsdf, ['Specular IOR Level', 'Specular'], 0.30)
    set_bsdf(bsdf, ['Coat Weight', 'Clearcoat'], 0.05)
    set_bsdf(bsdf, ['Coat Roughness', 'Clearcoat Roughness'], 0.42)

    tc = nt.nodes.new('ShaderNodeTexCoord')
    mp = nt.nodes.new('ShaderNodeMapping')
    mp.inputs['Scale'].default_value = (44.0, 2.6, 32.0)

    wave = nt.nodes.new('ShaderNodeTexWave')
    wave.wave_type = 'RINGS'
    wave.rings_direction = 'Y'
    wave.inputs['Scale'].default_value = 2.6
    wave.inputs['Distortion'].default_value = 6.2
    wave.inputs['Detail'].default_value = 9.0

    ramp = nt.nodes.new('ShaderNodeValToRGB')
    ramp.color_ramp.elements[0].position = 0.16
    ramp.color_ramp.elements[0].color = (0.032, 0.014, 0.006, 1.0)
    ramp.color_ramp.elements[1].position = 0.85
    ramp.color_ramp.elements[1].color = (0.115, 0.052, 0.022, 1.0)
    m = ramp.color_ramp.elements.new(0.48)
    m.color = (0.068, 0.030, 0.013, 1.0)

    bump = nt.nodes.new('ShaderNodeBump')
    bump.inputs['Strength'].default_value = 0.075
    bump.inputs['Distance'].default_value = 0.0003

    nt.links.new(tc.outputs['Object'], mp.inputs['Vector'])
    nt.links.new(mp.outputs['Vector'], wave.inputs['Vector'])
    nt.links.new(wave.outputs['Fac'], ramp.inputs['Fac'])
    nt.links.new(wave.outputs['Fac'], bump.inputs['Height'])
    nt.links.new(ramp.outputs['Color'], bsdf.inputs['Base Color'])
    nt.links.new(bump.outputs['Normal'], bsdf.inputs['Normal'])
    nt.links.new(bsdf.outputs['BSDF'], out.inputs['Surface'])
    return mat


def make_led_mat(name, rgb, lit=False, strength=7.5):
    mat = bpy.data.materials.new(name)
    nt = mat.node_tree
    nt.nodes.clear()
    out = nt.nodes.new('ShaderNodeOutputMaterial')
    bsdf = nt.nodes.new('ShaderNodeBsdfPrincipled')
    if lit:
        set_bsdf(bsdf, 'Base Color', (*rgb, 1.0))
        set_bsdf(bsdf, 'Roughness', 0.16)
        set_bsdf(bsdf, ['Coat Weight', 'Clearcoat'], 0.75)
        set_bsdf(bsdf, 'Emission Color', (*rgb, 1.0))
        set_bsdf(bsdf, 'Emission Strength', strength)
    else:
        dark = (rgb[0] * 0.16, rgb[1] * 0.16, rgb[2] * 0.16)
        set_bsdf(bsdf, 'Base Color', (*dark, 1.0))
        set_bsdf(bsdf, 'Roughness', 0.14)
        set_bsdf(bsdf, ['Transmission Weight', 'Transmission'], 0.38)
        set_bsdf(bsdf, 'IOR', 1.49)
        set_bsdf(bsdf, ['Coat Weight', 'Clearcoat'], 0.80)
        set_bsdf(bsdf, ['Coat Roughness', 'Clearcoat Roughness'], 0.10)
    nt.links.new(bsdf.outputs['BSDF'], out.inputs['Surface'])
    return mat


# =============================================================================
# SHARED GEOMETRY HELPERS
# =============================================================================

def add_box(name, cx, cy, cz, sx, sy, sz, bev, mat, parent=None):
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1.0)
    bmesh.ops.scale(bm, vec=(sx * S, sy * S, sz * S), verts=bm.verts)
    if bev > 0.0:
        bmesh.ops.bevel(bm, geom=list(bm.edges), offset=bev * S, segments=3, affect='EDGES', clamp_overlap=True)
    mesh = bpy.data.meshes.new(name)
    bm.to_mesh(mesh)
    bm.free()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    obj.location = (cx * S, -cy * S, cz * S)
    for p in mesh.polygons:
        p.use_smooth = True
    obj.data.materials.append(mat)
    if parent:
        obj.parent = parent
    return obj


def add_cyl(name, cx, cy, z_bot, r1, r2, h, mat, segs=48, bev=0.22, parent=None):
    bm = bmesh.new()
    bmesh.ops.create_cone(bm, cap_ends=True, cap_tris=False, segments=segs,
                          radius1=r1 * S, radius2=r2 * S, depth=h * S)
    if bev > 0.0:
        rim_edges = [e for e in bm.edges if len(e.link_faces) == 2 and abs(e.verts[0].co.z - e.verts[1].co.z) < 1e-6]
        bmesh.ops.bevel(bm, geom=rim_edges, offset=bev * S, segments=2, affect='EDGES', clamp_overlap=True)
    mesh = bpy.data.meshes.new(name)
    bm.to_mesh(mesh)
    bm.free()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    obj.location = (cx * S, -cy * S, (z_bot + h * 0.5) * S)
    for p in mesh.polygons:
        p.use_smooth = True
    obj.data.materials.append(mat)
    if parent:
        obj.parent = parent
    return obj


# =============================================================================
# 1. REAL CYLINDRICAL CONSOLE KNOB (64-Frame 8x8 = 2048x2048 Atlas per Color!)
# =============================================================================

def create_real_knob_meshes(skirt_mat, cap_mat, ptr_mat, collar_mat):
    """
    Modeled from classic cylindrical studio console rotary pots (minimal draft taper):
    - Clean stepped matte base flange skirt (16.2 mm dia x 1.8 mm tall)
    - Nearly vertical fine-knurled cylindrical barrel (14.4 mm -> 13.6 mm, ~4 deg draft, 11.2 mm tall)
      with 24 crisp tactile vertical flutes
    - Large clean flat chamfered satin colored top cap (12.0 mm dia)
    - Bold crisp pointer bar spanning from center to rim + continuing cleanly down front chamfer edge!
    """
    # 1. Stepped base flange + cylindrical 24-flute barrel mesh
    bm = bmesh.new()
    num_flutes = 24
    segs = num_flutes * 4
    r_flange = 8.1 * S
    r_bar_b  = 7.30 * S
    r_bar_t  = 6.75 * S
    flute_d  = 0.24 * S

    rings = []
    # (z_mm, radius_base, flute_weight)
    profile = [
        (0.2,  r_flange,        0.0),
        (1.6,  r_flange * 0.99, 0.0),
        (2.0,  r_bar_b,         0.35),
        (2.8,  r_bar_b,         1.0),
        (10.6, r_bar_t * 1.01,  1.0),
        (11.4, r_bar_t,         0.20),
        (11.8, r_bar_t * 0.94,  0.0),
    ]
    for z_mm, rad, fw in profile:
        ring = []
        for i in range(segs):
            a = (2.0 * math.pi * i) / segs
            fl = 0.5 * (1.0 - math.cos(a * num_flutes))
            rr = rad - fl * flute_d * fw
            ring.append(bm.verts.new((math.cos(a) * rr, math.sin(a) * rr, z_mm * S)))
        rings.append(ring)

    for k in range(len(rings) - 1):
        rA, rB = rings[k], rings[k + 1]
        for i in range(segs):
            j = (i + 1) % segs
            bm.faces.new((rA[i], rA[j], rB[j], rB[i]))
    bm.faces.new(rings[-1])
    bm.faces.new(list(reversed(rings[0])))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)

    barrel_mesh = bpy.data.meshes.new("RealKnobBarrel")
    bm.to_mesh(barrel_mesh)
    bm.free()
    for p in barrel_mesh.polygons:
        p.use_smooth = True
    barrel_mesh.materials.append(skirt_mat)

    # 2. Large flat matte-satin colored cap inset cleanly atop barrel
    bm_c = bmesh.new()
    bmesh.ops.create_cone(bm_c, cap_ends=True, cap_tris=False, segments=56,
                          radius1=6.15 * S, radius2=5.85 * S, depth=1.8 * S)
    top_edges = [e for e in bm_c.edges if e.verts[0].co.z > 0 and e.verts[1].co.z > 0]
    bmesh.ops.bevel(bm_c, geom=top_edges, offset=0.45 * S, segments=3, affect='EDGES', clamp_overlap=True)
    cap_mesh = bpy.data.meshes.new("RealKnobCap")
    bm_c.to_mesh(cap_mesh)
    bm_c.free()
    for p in cap_mesh.polygons:
        p.use_smooth = True
    cap_mesh.materials.append(cap_mat)

    # 3. Bold inlaid pointer bar (top radius + tiny front-bevel nose indicator for unmistakable readability!)
    bm_p = bmesh.new()
    bmesh.ops.create_cube(bm_p, size=1.0)
    bmesh.ops.scale(bm_p, vec=(5.4 * S, 1.15 * S, 0.36 * S), verts=bm_p.verts)
    bmesh.ops.translate(bm_p, vec=(3.2 * S, 0.0, 12.95 * S), verts=bm_p.verts)
    # Front chamfer nose stripe continuing down cap rim
    ret = bmesh.ops.create_cube(bm_p, size=1.0)
    v_nose = ret['verts']
    bmesh.ops.scale(bm_p, vec=(0.85 * S, 1.15 * S, 2.2 * S), verts=v_nose)
    bmesh.ops.translate(bm_p, vec=(6.15 * S, 0.0, 11.7 * S), verts=v_nose)
    bmesh.ops.bevel(bm_p, geom=list(bm_p.edges), offset=0.10 * S, segments=2, affect='EDGES', clamp_overlap=True)
    ptr_mesh = bpy.data.meshes.new("RealKnobPtr")
    bm_p.to_mesh(ptr_mesh)
    bm_p.free()
    for p in ptr_mesh.polygons:
        p.use_smooth = True
    ptr_mesh.materials.append(ptr_mat)

    return barrel_mesh, cap_mesh, ptr_mesh


def render_knob_atlas_64(filename, cap_rgb, dark_pointer=False, samples=36):
    """
    Renders ALL 64 rotation frames (7 o'clock -> 5 o'clock, 270 deg sweep) in a SINGLE
    8x8 = 2048x2048 RGBA transparent Cycles render (256x256 per cell) with Shadow Catcher!
    """
    clear_scene()
    configure_cycles(samples=samples, res_x=2048, res_y=2048, transparent=True)
    setup_matte_studio_lighting()

    # Cell pitch = 28.0 mm (ample room for 16.2 mm knob + soft cast shadow with ZERO neighbor bleed!)
    cell_mm = 28.0
    grid_mm = cell_mm * 8.0  # 224.0 mm total

    add_shadow_catcher(grid_mm + 40.0, grid_mm + 40.0, 0.0, 0.0)

    mat_skirt  = make_satin_polymer("SkirtBlk", (0.022, 0.024, 0.029), roughness=0.46, bump_amp=0.020)
    mat_cap    = make_satin_polymer("CapCol",   cap_rgb, roughness=0.44, bump_amp=0.012)
    mat_ptr    = make_satin_polymer("PtrCol",   (0.020, 0.022, 0.026) if dark_pointer else (0.90, 0.92, 0.94), roughness=0.50, bump_amp=0.005)
    mat_collar = make_satin_metal("Collar",     (0.03, 0.035, 0.042), roughness=0.48, metallic=0.7)

    barrel_m, cap_m, ptr_m = create_real_knob_meshes(mat_skirt, mat_cap, mat_ptr, mat_collar)

    # Place all 64 instances in 8x8 ortho grid: row 0 = top (+Y), col 0 = left (-X)
    for idx in range(64):
        row = idx // 8
        col = idx % 8
        cx_mm = (-3.5 + col) * cell_mm
        cy_mm = (-3.5 + row) * cell_mm  # +cy maps to -Y in world space (screen down)
        t = idx / 63.0
        angle_rad = math.radians(225.0 - t * 270.0)

        # Slightly offset local Y upward by 1.2mm to visually center the 9-deg tilted 3D cylinder inside its 256px cell
        loc = (cx_mm * S, -(cy_mm + 1.2) * S, 0.0)
        rot = (0.0, 0.0, angle_rad)

        b_obj = bpy.data.objects.new(f"B_{idx}", barrel_m)
        b_obj.location = loc
        b_obj.rotation_euler = rot
        bpy.context.collection.objects.link(b_obj)

        c_obj = bpy.data.objects.new(f"C_{idx}", cap_m)
        c_obj.location = (loc[0], loc[1], 12.1 * S)
        c_obj.rotation_euler = rot
        bpy.context.collection.objects.link(c_obj)

        p_obj = bpy.data.objects.new(f"P_{idx}", ptr_m)
        p_obj.location = loc
        p_obj.rotation_euler = rot
        bpy.context.collection.objects.link(p_obj)

    setup_ortho_camera(grid_mm, 0.0, 0.0, tilt_rad=TILT_RAD)
    out_path = os.path.join(OUT_DIR, filename)
    bpy.context.scene.render.filepath = out_path
    bpy.ops.render.render(write_still=True)
    print(f"[Kit] Rendered 64-frame atlas: {filename}")


# =============================================================================
# 2. REAL RIDGED 100mm STUDIO CONSOLE FADER CAP (128x256 Transparent RGBA)
# =============================================================================

def render_ridged_fader(filename, cap_rgb, dark_line=True, samples=48):
    clear_scene()
    configure_cycles(samples=samples, res_x=128, res_y=256, transparent=True)
    setup_matte_studio_lighting()

    # Aspect 1:2 -> ortho scale = 38.0 mm tall (19.0 mm wide x 38.0 mm tall)
    add_shadow_catcher(60.0, 80.0, 0.0, 0.0)
    mat_cap  = make_satin_polymer("FaderCap", cap_rgb, roughness=0.46, bump_amp=0.014)
    mat_line = make_satin_polymer("FaderIdx", (0.025, 0.028, 0.034) if dark_line else (0.92, 0.94, 0.96), roughness=0.52, bump_amp=0.005)

    # Sculpted studio concave saddle body (11.2mm W x 23.4mm H x 11.2mm tall)
    bm = bmesh.new()
    # Dense Y cross-sections with REAL MACHINED HORIZONTAL GRIP RIDGES on upper & lower finger slopes!
    y_samples = []
    # Base front/back walls + upper sloped wing (with 5 crisp tactile ridges) + center dish + lower sloped wing (5 ridges)
    def saddle_height(y_mm):
        ay = abs(y_mm)
        if ay >= 11.5:
            return 0.8
        # Smooth ergonomic concave dish curve (higher at outer lips, recessed in center)
        t = ay / 11.5
        base_z = 7.4 + 4.0 * (t * t) * (1.15 - 0.18 * t)
        # Real machined horizontal grip serrations on BOTH sloped wings (ay in 2.6 .. 10.6 mm)!
        if 2.4 <= ay <= 10.6:
            # 5 crisp grip ridges spaced every 1.64 mm along the finger slope
            ridge = 0.5 * (1.0 - math.cos((ay - 2.4) / 1.64 * 2.0 * math.pi))
            base_z += ridge * 0.58
        return base_z

    n_steps = 84
    rings = []
    for k in range(n_steps + 1):
        y_mm = -11.6 + (23.2 * k) / n_steps
        z_t = saddle_height(y_mm)
        # Subtle side taper (slightly narrower at top than bottom like real molded fader caps)
        hw_b = 5.65 * S
        hw_t = (5.25 if abs(y_mm) < 11.2 else 5.55) * S
        y_m = y_mm * S
        z_b = 0.4 * S
        rings.append((
            bm.verts.new((-hw_b, y_m, z_b)),
            bm.verts.new(( hw_b, y_m, z_b)),
            bm.verts.new(( hw_t, y_m, z_t * S)),
            bm.verts.new((-hw_t, y_m, z_t * S)),
        ))

    for i in range(len(rings) - 1):
        a, b = rings[i], rings[i + 1]
        for c in range(4):
            cn = (c + 1) % 4
            bm.faces.new((a[c], a[cn], b[cn], b[c]))
    bm.faces.new(rings[0])
    bm.faces.new(list(reversed(rings[-1])))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)

    mesh = bpy.data.meshes.new("RidgedFader")
    bm.to_mesh(mesh)
    bm.free()
    obj = bpy.data.objects.new("RidgedFader", mesh)
    bpy.context.collection.objects.link(obj)
    obj.location = (0.0, -1.0 * S, 0.0)
    for p in mesh.polygons:
        p.use_smooth = True
    obj.data.materials.append(mat_cap)

    # Crisp inlaid calibration line nestled in the smooth center trough
    add_box("FaderLine", 0.0, 1.0, 7.52, 10.2, 1.15, 0.42, 0.08, mat_line)

    setup_ortho_camera(38.0, 0.0, 0.0, tilt_rad=TILT_RAD)
    bpy.context.scene.render.filepath = os.path.join(OUT_DIR, filename)
    bpy.ops.render.render(write_still=True)
    print(f"[Kit] Rendered ridged fader: {filename}")


# =============================================================================
# 3. HARDWARE JACKS, SWITCHES, LEDs, SCREWS (Transparent RGBA w/ Shadow Catcher)
# =============================================================================

def render_xlr(filename, is_male=False, samples=48):
    clear_scene()
    configure_cycles(samples=samples, res_x=256, res_y=256, transparent=True)
    setup_matte_studio_lighting()
    add_shadow_catcher(50.0, 50.0)

    mat_body   = make_satin_metal("XlrBody",   (0.028, 0.032, 0.038), roughness=0.44, metallic=0.82)
    mat_chrome = make_satin_metal("XlrChrome", (0.64, 0.67, 0.72),    roughness=0.26, metallic=0.96)
    mat_screw  = make_satin_metal("XlrScrew",  (0.24, 0.27, 0.31),    roughness=0.36, metallic=0.90)
    mat_dark   = make_satin_polymer("XlrDark", (0.003, 0.004, 0.006), roughness=0.94, bump_amp=0.01)

    r = 10.5
    add_cyl("Flange", 0, 0, 0.0, r, r, 2.2, mat_body, segs=56, bev=0.35)
    add_cyl("Ring",   0, 0, 2.0, r * 0.72, r * 0.72, 0.85, mat_chrome if is_male else mat_screw, segs=48, bev=0.20)
    add_cyl("Bore",   0, 0, 2.1, r * 0.63, r * 0.63, 0.90, mat_dark, segs=48, bev=0.05)

    pins = [(-r * 0.27, -r * 0.10), (r * 0.27, -r * 0.10), (0.0, r * 0.26)]
    if is_male:
        for idx, (px, py) in enumerate(pins):
            add_cyl(f"MPin_{idx}", px, py, 2.8, 1.15, 1.05, 3.8, mat_chrome, segs=24, bev=0.28)
    else:
        for idx, (px, py) in enumerate(pins):
            add_cyl(f"FRim_{idx}", px, py, 2.85, r * 0.145, r * 0.145, 0.26, mat_chrome, segs=24, bev=0.05)
            add_cyl(f"FHole_{idx}", px, py, 2.95, r * 0.09, r * 0.09, 0.24, mat_dark, segs=20, bev=0.02)
        add_box("LatchH", 0, -r * 0.82, 1.2, 5.4, 3.6, 2.4, 0.35, mat_body)
        add_box("LatchT", 0, -r * 0.82, 2.35, 3.4, 2.3, 1.3, 0.25, mat_chrome)

    for idx, (sx, sy) in enumerate([(-r * 0.68, -r * 0.64), (r * 0.68, r * 0.64)]):
        add_cyl(f"Sc_{idx}", sx, sy, 2.0, 1.45, 1.45, 0.45, mat_screw, segs=20, bev=0.12)
        sl = add_box(f"Sl_{idx}", sx, sy, 2.46, 1.9, 0.36, 0.20, 0.02, mat_dark)
        sl.rotation_euler = (0, 0, math.radians(45))

    setup_ortho_camera(26.0, 0.0, 0.0, tilt_rad=TILT_RAD)
    bpy.context.scene.render.filepath = os.path.join(OUT_DIR, filename)
    bpy.ops.render.render(write_still=True)
    print(f"[Kit] Rendered XLR: {filename}")


def render_trs_jack(filename, samples=48):
    clear_scene()
    configure_cycles(samples=samples, res_x=256, res_y=256, transparent=True)
    setup_matte_studio_lighting()
    add_shadow_catcher(40.0, 40.0)

    mat_chrome = make_satin_metal("TrsChrome", (0.66, 0.69, 0.74),    roughness=0.25, metallic=0.96)
    mat_wash   = make_satin_metal("TrsWash",   (0.46, 0.49, 0.54),    roughness=0.34, metallic=0.92)
    mat_dark   = make_satin_polymer("TrsDark", (0.002, 0.003, 0.004), roughness=0.95, bump_amp=0.01)

    hex_d = 12.6
    add_cyl("Washer", 0, 0, 0.0, hex_d * 0.56, hex_d * 0.56, 0.6, mat_wash, segs=44, bev=0.12)

    bm = bmesh.new()
    bmesh.ops.create_cone(bm, cap_ends=True, cap_tris=False, segments=6,
                          radius1=(hex_d * 0.50) * S, radius2=(hex_d * 0.47) * S, depth=2.5 * S)
    bmesh.ops.bevel(bm, geom=list(bm.edges), offset=0.24 * S, segments=2, affect='EDGES', clamp_overlap=True)
    mesh = bpy.data.meshes.new("HexNut")
    bm.to_mesh(mesh)
    bm.free()
    hx = bpy.data.objects.new("HexNut", mesh)
    bpy.context.collection.objects.link(hx)
    hx.location = (0.0, 0.0, 1.8 * S)
    hx.rotation_euler = (0, 0, math.radians(30))
    for p in mesh.polygons:
        p.use_smooth = True
    hx.data.materials.append(mat_chrome)

    # Crisp tight chrome inner rim around authentic 6.35mm deep black bore!
    add_cyl("Sleeve", 0, 0, 2.55, hex_d * 0.37, hex_d * 0.36, 1.05, mat_chrome, segs=40, bev=0.16)
    add_cyl("Bore",   0, 0, 2.85, hex_d * 0.25, hex_d * 0.25, 0.85, mat_dark, segs=36, bev=0.04)

    setup_ortho_camera(18.5, 0.0, 0.0, tilt_rad=TILT_RAD)
    bpy.context.scene.render.filepath = os.path.join(OUT_DIR, filename)
    bpy.ops.render.render(write_still=True)
    print(f"[Kit] Rendered TRS jack: {filename}")


def render_switch(filename, w_mm, h_mm, pressed, cap_rgb, lit_rgb=None, samples=40):
    clear_scene()
    configure_cycles(samples=samples, res_x=128, res_y=128, transparent=True)
    setup_matte_studio_lighting()
    add_shadow_catcher(30.0, 30.0)

    mat_well = make_satin_polymer("SwWell", (0.012, 0.014, 0.018), roughness=0.58, bump_amp=0.01)
    mat_cap  = make_led_mat("SwLit", lit_rgb, lit=True, strength=2.4) if (pressed and lit_rgb) else make_satin_polymer("SwCap", cap_rgb, roughness=0.46, bump_amp=0.015)

    add_box("Well", 0, 0, 0.35, w_mm + 1.3, h_mm + 1.3, 0.9, 0.20, mat_well)
    zh = 1.8 if pressed else 3.6
    add_box("Cap",  0, 0, 0.4 + zh * 0.5, w_mm * 0.92, h_mm * 0.92, zh, 0.45, mat_cap)

    setup_ortho_camera(max(w_mm, h_mm) * 1.95, 0.0, 0.0, tilt_rad=TILT_RAD)
    bpy.context.scene.render.filepath = os.path.join(OUT_DIR, filename)
    bpy.ops.render.render(write_still=True)
    print(f"[Kit] Rendered switch: {filename}")


def render_led(filename, rgb, lit, samples=40):
    clear_scene()
    configure_cycles(samples=samples, res_x=128, res_y=128, transparent=True)
    setup_matte_studio_lighting()
    add_shadow_catcher(20.0, 20.0)

    mat_bez = make_satin_metal("LedBez", (0.032, 0.036, 0.044), roughness=0.42, metallic=0.85)
    mat_led = make_led_mat("LedDome", rgb, lit=lit, strength=8.0)

    d = 3.2
    add_cyl("Collar", 0, 0, 0.0, d * 0.66, d * 0.62, 0.95, mat_bez, segs=36, bev=0.16)
    bm = bmesh.new()
    bmesh.ops.create_uvsphere(bm, u_segments=32, v_segments=18, radius=(d * 0.48) * S)
    mesh = bpy.data.meshes.new("LedSphere")
    bm.to_mesh(mesh)
    bm.free()
    dome = bpy.data.objects.new("LedSphere", mesh)
    bpy.context.collection.objects.link(dome)
    dome.location = (0.0, 0.0, 0.95 * S)
    for p in mesh.polygons:
        p.use_smooth = True
    dome.data.materials.append(mat_led)

    setup_ortho_camera(d * 2.3, 0.0, 0.0, tilt_rad=TILT_RAD)
    bpy.context.scene.render.filepath = os.path.join(OUT_DIR, filename)
    bpy.ops.render.render(write_still=True)
    print(f"[Kit] Rendered LED: {filename}")


def render_panel_texture(filename, mat_fn, res_x, res_y, w_mm, h_mm, beveled_cheek=False, samples=32):
    clear_scene()
    configure_cycles(samples=samples, res_x=res_x, res_y=res_y, transparent=False)
    setup_matte_studio_lighting()

    mat = mat_fn()
    if beveled_cheek:
        add_box("Cheek", 0, 0, 0, w_mm, h_mm, 14.0, 1.8, mat)
        setup_ortho_camera(h_mm, 0.0, 0.0, tilt_rad=0.0)
    else:
        bm = bmesh.new()
        bmesh.ops.create_grid(bm, x_segments=1, y_segments=1, size=0.5)
        bmesh.ops.scale(bm, vec=(w_mm * S, h_mm * S, 1.0), verts=bm.verts)
        mesh = bpy.data.meshes.new("Panel")
        bm.to_mesh(mesh)
        bm.free()
        obj = bpy.data.objects.new("Panel", mesh)
        bpy.context.collection.objects.link(obj)
        obj.data.materials.append(mat)
        setup_ortho_camera(max(w_mm, h_mm), 0.0, 0.0, tilt_rad=0.0)

    bpy.context.scene.render.filepath = os.path.join(OUT_DIR, filename)
    bpy.ops.render.render(write_still=True)
    print(f"[Kit] Rendered panel: {filename}")


def main():
    print(f"[ConsoleLab Cycles Kit] Outputting modular hardware kit to: {OUT_DIR}")

    # 1. All 7 64-frame (8x8 = 2048x2048) 256px cylindrical studio knob atlases!
    render_knob_atlas_64("knob_red_64.png",    (0.46, 0.036, 0.045), dark_pointer=False, samples=32)
    render_knob_atlas_64("knob_teal_64.png",   (0.025, 0.30, 0.21),  dark_pointer=False, samples=32)
    render_knob_atlas_64("knob_blue_64.png",   (0.10, 0.34, 0.58),   dark_pointer=True,  samples=32)
    render_knob_atlas_64("knob_amber_64.png",  (0.64, 0.28, 0.032),  dark_pointer=True,  samples=32)
    render_knob_atlas_64("knob_orange_64.png", (0.72, 0.20, 0.024),  dark_pointer=False, samples=32)
    render_knob_atlas_64("knob_ivory_64.png",  (0.68, 0.70, 0.72),   dark_pointer=True,  samples=32)
    render_knob_atlas_64("knob_silver_64.png", (0.50, 0.54, 0.59),   dark_pointer=True,  samples=32)

    # 2. All 4 real ridged 100mm concave saddle fader caps!
    render_ridged_fader("fader_white.png",  (0.72, 0.74, 0.77), dark_line=True,  samples=48)
    render_ridged_fader("fader_amber.png",  (0.70, 0.32, 0.036), dark_line=False, samples=48)
    render_ridged_fader("fader_gold.png",   (0.66, 0.44, 0.06),  dark_line=True,  samples=48)
    render_ridged_fader("fader_red.png",    (0.52, 0.045, 0.055), dark_line=False, samples=48)

    # 3. Hardware I/O jacks (Female Mic XLR, Male Main XLR, Satin Chrome Hex TRS)
    render_xlr("xlr_female.png", is_male=False, samples=48)
    render_xlr("xlr_male.png",   is_male=True,  samples=48)
    render_trs_jack("trs_jack.png", samples=48)

    # 4. Molded hardware pushbuttons (UP / DOWN + wide REC UP / backlit LIT)
    render_switch("switch_up.png",      5.4, 4.6, False, (0.46, 0.49, 0.53), None, samples=40)
    render_switch("switch_down.png",    5.4, 4.6, True,  (0.32, 0.36, 0.40), None, samples=40)
    render_switch("switch_rec_up.png",  9.2, 5.0, False, (0.48, 0.51, 0.55), None, samples=40)
    render_switch("switch_rec_lit.png", 9.2, 5.0, True,  (0.55, 0.14, 0.12), (1.0, 0.12, 0.08), samples=40)

    # 5. Optical glass/epoxy dome LEDs (OFF & ON in Green, Red, Amber)
    render_led("led_green_off.png", (0.08, 0.90, 0.24), False, samples=36)
    render_led("led_green_on.png",  (0.06, 1.00, 0.24), True,  samples=36)
    render_led("led_red_off.png",   (0.95, 0.10, 0.08), False, samples=36)
    render_led("led_red_on.png",    (1.00, 0.08, 0.06), True,  samples=36)
    render_led("led_amber_off.png", (0.95, 0.46, 0.05), False, samples=36)
    render_led("led_amber_on.png",  (1.00, 0.46, 0.04), True,  samples=36)

    # 6. Seamless Matte-Satin Panel Surfaces + Satin Oiled Walnut Cheek + Cobalt Reverb
    render_panel_texture("panel_gunmetal.png",
                         lambda: make_matte_panel_mat("Gunmetal", (0.072, 0.080, 0.092), 0.54, 0.54),
                         512, 512, 160.0, 160.0, False, samples=28)
    render_panel_texture("panel_fader_slate.png",
                         lambda: make_matte_panel_mat("Slate", (0.088, 0.104, 0.124), 0.50, 0.56),
                         512, 512, 160.0, 160.0, False, samples=28)
    render_panel_texture("panel_master_plate.png",
                         lambda: make_matte_panel_mat("MasterTit", (0.105, 0.115, 0.130), 0.56, 0.52),
                         512, 512, 160.0, 160.0, False, samples=28)
    render_panel_texture("panel_walnut.png",
                         make_matte_walnut_mat,
                         128, 1024, 18.0, 144.0, True, samples=32)
    render_panel_texture("panel_reverb_cobalt.png",
                         lambda: make_matte_panel_mat("CobaltBlue", (0.032, 0.082, 0.21), 0.65, 0.44, 1400.0, 140.0, 0.038),
                         512, 256, 200.0, 100.0, False, samples=28)

    print("[ConsoleLab Cycles Kit] ALL production modular assets rendered successfully!")


if __name__ == "__main__":
    main()
