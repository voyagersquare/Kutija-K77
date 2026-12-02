"""
Blender 4.0 procedural 3D hardware builder & studio renderer for Kutija K-77
(faithful Zoom SampleTrak ST-224 hardware emulation without original branding).

Run with:
    blender --background --python blender/build_kutija_k77.py
"""
import os
import sys
import math
import json
import bpy
import bmesh
from mathutils import Vector, Matrix

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
if SCRIPT_DIR not in sys.path:
    sys.path.insert(0, SCRIPT_DIR)

from layout_spec import (
    FRAME_W, FRAME_H,
    uv_to_xy, du_to_dx, dv_to_dy,
    KNOBS, EDIT1_WHEEL, CENTER_BAY, LED_WINDOW,
    BUTTONS, PADS, LEDS, EFFECT_POSITIONS,
)

TEX_DIR = os.path.join(SCRIPT_DIR, "textures")
RENDER_DIR = os.path.join(SCRIPT_DIR, "renders")
os.makedirs(RENDER_DIR, exist_ok=True)


# ---------------------------------------------------------------------------
# Scene Reset & Utility Helpers
# ---------------------------------------------------------------------------
def clear_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)


def set_smooth_with_bevel(obj):
    if obj.type != "MESH":
        return
    for poly in obj.data.polygons:
        poly.use_smooth = True


def make_rounded_rect_pts(cx, cy, w, h, r, segs=8):
    """Return 2D CCW points for a rounded rectangle centered at (cx, cy)."""
    r = min(r, w * 0.49, h * 0.49)
    hw = w * 0.5 - r
    hh = h * 0.5 - r
    corners = [
        (cx + hw, cy + hh, 0.0, math.pi * 0.5),
        (cx - hw, cy + hh, math.pi * 0.5, math.pi),
        (cx - hw, cy - hh, math.pi, math.pi * 1.5),
        (cx + hw, cy - hh, math.pi * 1.5, math.pi * 2.0),
    ]
    pts = []
    for (kx, ky, a0, a1) in corners:
        for i in range(segs + 1):
            a = a0 + (a1 - a0) * (i / segs)
            pts.append((kx + math.cos(a) * r, ky + math.sin(a) * r))
    return pts


def create_extruded_plate(name, pts_2d, z_bot, z_top, bevel_w=0.0012, bevel_segs=3, collection=None):
    """Create a 3D prism mesh from 2D CCW points with clean top/side bevels."""
    mesh = bpy.data.meshes.new(name + "_mesh")
    obj = bpy.data.objects.new(name, mesh)
    (collection or bpy.context.scene.collection).objects.link(obj)

    bm = bmesh.new()
    bot_verts = [bm.verts.new((x, y, z_bot)) for (x, y) in pts_2d]
    top_verts = [bm.verts.new((x, y, z_top)) for (x, y) in pts_2d]

    n = len(pts_2d)
    bm.faces.new(list(reversed(bot_verts)))
    bm.faces.new(top_verts)
    for i in range(n):
        j = (i + 1) % n
        bm.faces.new([bot_verts[i], bot_verts[j], top_verts[j], top_verts[i]])

    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(mesh)
    bm.free()

    if bevel_w > 0:
        mod = obj.modifiers.new("Bevel", "BEVEL")
        mod.width = bevel_w
        mod.segments = bevel_segs
        mod.limit_method = "ANGLE"
        mod.angle_limit = math.radians(35)
        mod.harden_normals = False

    set_smooth_with_bevel(obj)
    return obj


def surface_z_at(u: float, v: float) -> float:
    """
    Subtle ergonomic contour height of the top deck:
    - Upper deck (v < 60): flat at Z = 0.024 m
    - Gently slopes down slightly toward front lip below the sweeping pad arch
      (authentic ST-224 wedge feel, very subtle so orthographic view stays crisp).
    """
    arch_v = 59.0 + 0.0038 * ((u - 50.0) ** 2)
    if v <= arch_v:
        return 0.0240
    t = min(1.0, (v - arch_v) / 38.0)
    return 0.0240 - 0.0032 * t


# ---------------------------------------------------------------------------
# Physically-Based Materials (Blender 4.0 Principled BSDF)
# ---------------------------------------------------------------------------
def build_materials():
    mats = {}

    silkscreen_img = bpy.data.images.load(
        os.path.join(TEX_DIR, "chassis_silkscreen.png"), check_existing=True
    )
    silkscreen_img.colorspace_settings.name = "sRGB"

    def make_textured_plastic(name, base_rgb, roughness, bump_scale, bump_strength,
                              with_silkscreen=True, coat=0.0, coat_rough=0.15):
        mat = bpy.data.materials.new(name)
        mat.use_nodes = True
        nt = mat.node_tree
        nt.nodes.clear()

        out = nt.nodes.new("ShaderNodeOutputMaterial")
        bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
        nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])

        bsdf.inputs["Metallic"].default_value = 0.03
        bsdf.inputs["Specular IOR Level"].default_value = 0.45
        bsdf.inputs["Coat Weight"].default_value = coat
        bsdf.inputs["Coat Roughness"].default_value = coat_rough

        # Micro-grain molded ABS plastic bump
        tex_coord = nt.nodes.new("ShaderNodeTexCoord")
        noise = nt.nodes.new("ShaderNodeTexNoise")
        noise.inputs["Scale"].default_value = bump_scale
        noise.inputs["Detail"].default_value = 8.0
        noise.inputs["Roughness"].default_value = 0.65
        nt.links.new(tex_coord.outputs["Object"], noise.inputs["Vector"])

        bump = nt.nodes.new("ShaderNodeBump")
        bump.inputs["Strength"].default_value = bump_strength
        bump.inputs["Distance"].default_value = 0.0004
        nt.links.new(noise.outputs["Fac"], bump.inputs["Height"])
        nt.links.new(bump.outputs["Normal"], bsdf.inputs["Normal"])

        if with_silkscreen:
            mapping = nt.nodes.new("ShaderNodeMapping")
            mapping.vector_type = "POINT"
            mapping.inputs["Location"].default_value = (0.5, 0.5, 0.0)
            mapping.inputs["Scale"].default_value = (1.0 / FRAME_W, 1.0 / FRAME_H, 1.0)
            nt.links.new(tex_coord.outputs["Object"], mapping.inputs["Vector"])

            tex = nt.nodes.new("ShaderNodeTexImage")
            tex.image = silkscreen_img
            tex.extension = "CLIP"
            nt.links.new(mapping.outputs["Vector"], tex.inputs["Vector"])

            # Only apply silkscreen to upward-facing surfaces (Normal.Z > 0.7)
            geom = nt.nodes.new("ShaderNodeNewGeometry")
            sep = nt.nodes.new("ShaderNodeSeparateXYZ")
            nt.links.new(geom.outputs["Normal"], sep.inputs["Vector"])
            gt = nt.nodes.new("ShaderNodeMath")
            gt.operation = "GREATER_THAN"
            gt.inputs[1].default_value = 0.70
            nt.links.new(sep.outputs["Z"], gt.inputs[0])

            alpha_mul = nt.nodes.new("ShaderNodeMath")
            alpha_mul.operation = "MULTIPLY"
            nt.links.new(tex.outputs["Alpha"], alpha_mul.inputs[0])
            nt.links.new(gt.outputs["Value"], alpha_mul.inputs[1])

            mix_col = nt.nodes.new("ShaderNodeMix")
            mix_col.data_type = "RGBA"
            mix_col.inputs["A"].default_value = (*base_rgb, 1.0)
            nt.links.new(alpha_mul.outputs["Value"], mix_col.inputs["Factor"])
            nt.links.new(tex.outputs["Color"], mix_col.inputs["B"])
            nt.links.new(mix_col.outputs["Result"], bsdf.inputs["Base Color"])

            # Silkscreen ink is slightly smoother than textured ABS
            mix_rough = nt.nodes.new("ShaderNodeMix")
            mix_rough.data_type = "FLOAT"
            mix_rough.inputs["A"].default_value = roughness
            mix_rough.inputs["B"].default_value = 0.28
            nt.links.new(alpha_mul.outputs["Value"], mix_rough.inputs["Factor"])
            nt.links.new(mix_rough.outputs["Result"], bsdf.inputs["Roughness"])
        else:
            bsdf.inputs["Base Color"].default_value = (*base_rgb, 1.0)
            bsdf.inputs["Roughness"].default_value = roughness

        return mat

    # Main matte charcoal-gray ABS chassis (warm dark graphite like ST-224)
    # Main matte charcoal-gray ABS chassis (authentic deep warm graphite of ST-224)
    mats["chassis"] = make_textured_plastic(
        "Chassis_ABS", base_rgb=(0.028, 0.029, 0.031),
        roughness=0.56, bump_scale=460.0, bump_strength=0.05, with_silkscreen=True
    )

    # Embossed logo plastic (matches chassis color with slightly smoother satin bevels to catch rim light)
    mats["logo_emboss"] = make_textured_plastic(
        "Logo_Emboss", base_rgb=(0.025, 0.026, 0.028),
        roughness=0.38, bump_scale=520.0, bump_strength=0.02, with_silkscreen=False,
        coat=0.12, coat_rough=0.25
    )

    # Recessed central smoked dark gray acrylic bay
    mats["center_bay"] = make_textured_plastic(
        "CenterBay_Acrylic", base_rgb=(0.011, 0.012, 0.014),
        roughness=0.30, bump_scale=800.0, bump_strength=0.01, with_silkscreen=True,
        coat=0.28, coat_rough=0.14
    )

    # Recessed dark bezel / knob wells
    mats["well_dark"] = make_textured_plastic(
        "Well_Dark", base_rgb=(0.008, 0.008, 0.010),
        roughness=0.45, bump_scale=600.0, bump_strength=0.025, with_silkscreen=False
    )

    # Rotary knob matte black rubberized plastic
    mats["knob_body"] = make_textured_plastic(
        "Knob_Body", base_rgb=(0.010, 0.010, 0.012),
        roughness=0.32, bump_scale=550.0, bump_strength=0.018, with_silkscreen=False,
        coat=0.14, coat_rough=0.26
    )

    # White/silver pointer indicator line on knobs
    mat_ptr = bpy.data.materials.new("Knob_Pointer")
    mat_ptr.use_nodes = True
    bsdf_p = mat_ptr.node_tree.nodes["Principled BSDF"]
    bsdf_p.inputs["Base Color"].default_value = (0.78, 0.80, 0.82, 1.0)
    bsdf_p.inputs["Roughness"].default_value = 0.25
    mats["knob_ptr"] = mat_ptr

    # Rubber buttons (soft dark charcoal silicone rubber)
    mats["rubber_btn"] = make_textured_plastic(
        "Rubber_Button", base_rgb=(0.018, 0.019, 0.021),
        roughness=0.58, bump_scale=700.0, bump_strength=0.03, with_silkscreen=False
    )

    # Darker rubber for bays & pads
    mats["rubber_pad"] = make_textured_plastic(
        "Rubber_Pad", base_rgb=(0.012, 0.013, 0.015),
        roughness=0.54, bump_scale=650.0, bump_strength=0.028, with_silkscreen=False
    )

    # Knurled thumbwheel glossy-satin black ABS
    mats["wheel_abs"] = make_textured_plastic(
        "Wheel_ABS", base_rgb=(0.007, 0.007, 0.009),
        roughness=0.24, bump_scale=900.0, bump_strength=0.01, with_silkscreen=False,
        coat=0.28, coat_rough=0.16
    )

    # 7-segment LED display emissive screen (glossy smoked clearcoat directly on LED face, zero noise!)
    led_img = bpy.data.images.load(
        os.path.join(TEX_DIR, "led_display_preview.png"), check_existing=True
    )
    led_img.colorspace_settings.name = "sRGB"
    mat_led_scr = bpy.data.materials.new("LED_Screen")
    mat_led_scr.use_nodes = True
    nt = mat_led_scr.node_tree
    nt.nodes.clear()
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    bsdf_l = nt.nodes.new("ShaderNodeBsdfPrincipled")
    tex_l = nt.nodes.new("ShaderNodeTexImage")
    tex_l.image = led_img
    bsdf_l.inputs["Base Color"].default_value = (0.004, 0.001, 0.002, 1.0)
    bsdf_l.inputs["Roughness"].default_value = 0.14
    bsdf_l.inputs["Coat Weight"].default_value = 0.45
    bsdf_l.inputs["Coat Roughness"].default_value = 0.06
    bsdf_l.inputs["Emission Strength"].default_value = 5.5
    nt.links.new(tex_l.outputs["Color"], bsdf_l.inputs["Emission Color"])
    nt.links.new(bsdf_l.outputs["BSDF"], out.inputs["Surface"])
    mats["led_screen"] = mat_led_scr

    # Indicator LED materials (lit & unlit)
    led_colors = {
        "red":   ((1.0, 0.03, 0.09), (0.08, 0.01, 0.015)),
        "green": ((0.18, 1.0, 0.14), (0.015, 0.07, 0.015)),
        "amber": ((1.0, 0.42, 0.03), (0.08, 0.035, 0.008)),
    }
    for cname, (lit_rgb, off_rgb) in led_colors.items():
        # Lit
        m_on = bpy.data.materials.new(f"LED_{cname}_ON")
        m_on.use_nodes = True
        b = m_on.node_tree.nodes["Principled BSDF"]
        b.inputs["Base Color"].default_value = (*lit_rgb, 1.0)
        b.inputs["Roughness"].default_value = 0.15
        b.inputs["Emission Color"].default_value = (*lit_rgb, 1.0)
        b.inputs["Emission Strength"].default_value = 14.0
        mats[f"led_{cname}_on"] = m_on

        # Off
        m_off = bpy.data.materials.new(f"LED_{cname}_OFF")
        m_off.use_nodes = True
        b = m_off.node_tree.nodes["Principled BSDF"]
        b.inputs["Base Color"].default_value = (*off_rgb, 1.0)
        b.inputs["Roughness"].default_value = 0.18
        b.inputs["Coat Weight"].default_value = 0.5
        mats[f"led_{cname}_off"] = m_off

    return mats


def make_cap_material(name, tex_filename, base_rgb=(0.020, 0.021, 0.023), roughness=0.52):
    """Create a rubber material with a crisp printed cap texture UV-mapped on top."""
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    nt = mat.node_tree
    nt.nodes.clear()

    out = nt.nodes.new("ShaderNodeOutputMaterial")
    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])
    bsdf.inputs["Specular IOR Level"].default_value = 0.40

    img = bpy.data.images.load(os.path.join(TEX_DIR, tex_filename), check_existing=True)
    img.colorspace_settings.name = "sRGB"

    tc = nt.nodes.new("ShaderNodeTexCoord")
    tex = nt.nodes.new("ShaderNodeTexImage")
    tex.image = img
    tex.extension = "CLIP"
    nt.links.new(tc.outputs["UV"], tex.inputs["Vector"])

    # Only on top faces
    geom = nt.nodes.new("ShaderNodeNewGeometry")
    sep = nt.nodes.new("ShaderNodeSeparateXYZ")
    nt.links.new(geom.outputs["Normal"], sep.inputs["Vector"])
    gt = nt.nodes.new("ShaderNodeMath")
    gt.operation = "GREATER_THAN"
    gt.inputs[1].default_value = 0.82
    nt.links.new(sep.outputs["Z"], gt.inputs[0])

    amul = nt.nodes.new("ShaderNodeMath")
    amul.operation = "MULTIPLY"
    nt.links.new(tex.outputs["Alpha"], amul.inputs[0])
    nt.links.new(gt.outputs["Value"], amul.inputs[1])

    mix_c = nt.nodes.new("ShaderNodeMix")
    mix_c.data_type = "RGBA"
    mix_c.inputs["A"].default_value = (*base_rgb, 1.0)
    nt.links.new(amul.outputs["Value"], mix_c.inputs["Factor"])
    nt.links.new(tex.outputs["Color"], mix_c.inputs["B"])
    nt.links.new(mix_c.outputs["Result"], bsdf.inputs["Base Color"])

    mix_r = nt.nodes.new("ShaderNodeMix")
    mix_r.data_type = "FLOAT"
    mix_r.inputs["A"].default_value = roughness
    mix_r.inputs["B"].default_value = 0.30
    nt.links.new(amul.outputs["Value"], mix_r.inputs["Factor"])
    nt.links.new(mix_r.outputs["Result"], bsdf.inputs["Roughness"])

    # Subtle silicone rubber micro-grain
    noise = nt.nodes.new("ShaderNodeTexNoise")
    noise.inputs["Scale"].default_value = 650.0
    noise.inputs["Detail"].default_value = 6.0
    nt.links.new(tc.outputs["Object"], noise.inputs["Vector"])
    bump = nt.nodes.new("ShaderNodeBump")
    bump.inputs["Strength"].default_value = 0.03
    bump.inputs["Distance"].default_value = 0.0003
    nt.links.new(noise.outputs["Fac"], bump.inputs["Height"])
    nt.links.new(bump.outputs["Normal"], bsdf.inputs["Normal"])

    return mat


def assign_top_planar_uv(obj, w, h):
    """Map object-local X in [-w/2, w/2], Y in [-h/2, h/2] cleanly to UV [0, 1]x[0, 1]."""
    me = obj.data
    uv_layer = me.uv_layers.new(name="UVMap")
    for poly in me.polygons:
        for loop_idx in poly.loop_indices:
            v = me.vertices[me.loops[loop_idx].vertex_index].co
            u_coord = v.x / w + 0.5
            v_coord = v.y / h + 0.5
            uv_layer.data[loop_idx].uv = (u_coord, v_coord)


# ---------------------------------------------------------------------------
# 3D Geometry Builders
# ---------------------------------------------------------------------------
def build_chassis(mats, col):
    """
    Build the Kutija K-77 chassis with crisp 90-degree straight vertical sides
    and horizontal top/bottom edges with subtle rounded corners, plus sculpted
    rear contour lip, sweeping pad arch ridge, and EDIT 1 wheel collar.
    """
    # Exact 90-degree rectangular silhouette in Blender XY (u in [1.2, 98.4], v in [4.5, 97.0])
    cx_u = (1.2 + 98.4) * 0.5
    cy_v = (4.5 + 97.0) * 0.5
    ch_w = du_to_dx(98.4 - 1.2)
    ch_h = dv_to_dy(97.0 - 4.5)
    cx_m, cy_m = uv_to_xy(cx_u, cy_v)

    pts_xy = make_rounded_rect_pts(cx_m, cy_m, ch_w, ch_h, 0.0085, segs=12)
    chassis = create_extruded_plate(
        "Kutija_Chassis", pts_xy, z_bot=0.0, z_top=0.0240,
        bevel_w=0.0028, bevel_segs=5, collection=col
    )
    chassis.data.materials.append(mats["chassis"])

    # Sweeping curved ridge/seam line arching across the pad deck (subtle sculpted step)
    arch_pts = []
    n_arc = 36
    for i in range(n_arc + 1):
        u = 2.0 + (97.6 - 2.0) * (i / n_arc)
        v = 59.0 + 0.0036 * ((u - 50.0) ** 2)
        arch_pts.append(uv_to_xy(u, v))
    for i in range(n_arc, -1, -1):
        u = 2.0 + (97.6 - 2.0) * (i / n_arc)
        v = 59.0 + 0.0036 * ((u - 50.0) ** 2) + 0.85
        arch_pts.append(uv_to_xy(u, v))

    seam = create_extruded_plate(
        "Deck_Contour_Ridge", list(reversed(arch_pts)),
        z_bot=0.0225, z_top=0.02445, bevel_w=0.0006, bevel_segs=3, collection=col
    )
    seam.data.materials.append(mats["chassis"])

    # Subtle rear top molded contour lip (aligned to straight 90-degree top edge)
    rear_pts = make_rounded_rect_pts(*uv_to_xy(49.8, 6.8), du_to_dx(93.6), dv_to_dy(3.8), 0.004, segs=6)
    rear_lip = create_extruded_plate(
        "Rear_Jack_Lip", rear_pts,
        z_bot=0.0228, z_top=0.02455, bevel_w=0.0009, bevel_segs=3, collection=col
    )
    rear_lip.data.materials.append(mats["chassis"])

    # Subtle sculpted bevel housing collar around EDIT 1 thumbwheel (no harsh sphere seam)
    wx, wy = uv_to_xy(EDIT1_WHEEL["u"], EDIT1_WHEEL["v"])
    collar_pts = make_rounded_rect_pts(
        wx, wy,
        du_to_dx(EDIT1_WHEEL["w_u"]) + 0.008,
        dv_to_dy(EDIT1_WHEEL["h_v"]) + 0.008,
        0.0085, segs=10
    )
    collar = create_extruded_plate(
        "Edit1_Collar", collar_pts,
        z_bot=0.0225, z_top=0.0252, bevel_w=0.0022, bevel_segs=5, collection=col
    )
    collar.data.materials.append(mats["chassis"])

    return chassis


def build_embossed_logo(mats, col):
    """
    Create the 3D embossed/molded 'KUTIJA K-77' logo directly on the top-center plastic,
    matching the exact tactile molded branding style of the hardware without original name.
    """
    lx, ly = uv_to_xy(45.5, 13.8)
    bpy.ops.object.text_add(location=(lx, ly, 0.0240))
    txt = bpy.context.active_object
    txt.name = "Logo_Kutija_K77"
    txt.data.body = "KUTIJA K-77"
    txt.data.align_x = "CENTER"
    txt.data.align_y = "CENTER"
    txt.data.size = 0.0128
    txt.data.space_character = 1.06
    txt.data.extrude = 0.00085
    txt.data.bevel_depth = 0.00038
    txt.data.bevel_resolution = 3

    fnt = bpy.data.fonts.load("/usr/share/fonts/truetype/dejavu/DejaVuSans-BoldOblique.ttf")
    txt.data.font = fnt
    txt.data.materials.append(mats["logo_emboss"])

    # Convert to mesh for clean shading & export
    bpy.context.view_layer.objects.active = txt
    bpy.ops.object.convert(target="MESH")
    set_smooth_with_bevel(txt)
    return txt


def build_center_bay_and_display(mats, col):
    """Build the recessed dark smoked acrylic center island & glowing 6-digit 7-segment display."""
    cx = (CENTER_BAY["u0"] + CENTER_BAY["u1"]) * 0.5
    cy = (CENTER_BAY["v0"] + CENTER_BAY["v1"]) * 0.5
    w = du_to_dx(CENTER_BAY["u1"] - CENTER_BAY["u0"])
    h = dv_to_dy(CENTER_BAY["v1"] - CENTER_BAY["v0"])
    bx, by = uv_to_xy(cx, cy)

    # Outer dark sculpted bezel rim
    rim_pts = make_rounded_rect_pts(bx, by, w + 0.0036, h + 0.0036, CENTER_BAY["radius_m"] + 0.0015, segs=8)
    rim = create_extruded_plate(
        "CenterBay_Rim", rim_pts,
        z_bot=0.0215, z_top=0.0248, bevel_w=0.0010, bevel_segs=4, collection=col
    )
    rim.data.materials.append(mats["well_dark"])

    # Inner glossy smoked acrylic bay plate (receives white silkscreen seamlessly!)
    bay_pts = make_rounded_rect_pts(bx, by, w, h, CENTER_BAY["radius_m"], segs=8)
    bay = create_extruded_plate(
        "CenterBay_Plate", bay_pts,
        z_bot=0.0220, z_top=0.0251, bevel_w=0.0005, bevel_segs=3, collection=col
    )
    bay.data.materials.append(mats["center_bay"])

    # 6-Digit LED Display Window
    dx = (LED_WINDOW["u0"] + LED_WINDOW["u1"]) * 0.5
    dy = (LED_WINDOW["v0"] + LED_WINDOW["v1"]) * 0.5
    dw = du_to_dx(LED_WINDOW["u1"] - LED_WINDOW["u0"])
    dh = dv_to_dy(LED_WINDOW["v1"] - LED_WINDOW["v0"])
    lx, ly = uv_to_xy(dx, dy)

    # Dark display housing frame
    dframe_pts = make_rounded_rect_pts(lx, ly, dw + 0.0024, dh + 0.0024, LED_WINDOW["radius_m"] + 0.0008, segs=6)
    dframe = create_extruded_plate(
        "LED_Frame", dframe_pts,
        z_bot=0.0235, z_top=0.02555, bevel_w=0.0005, bevel_segs=3, collection=col
    )
    dframe.data.materials.append(mats["well_dark"])

    # Emissive glossy 7-segment display window seated cleanly atop the display bezel!
    bpy.ops.mesh.primitive_plane_add(size=1.0, location=(lx, ly, 0.02575))
    scr = bpy.context.active_object
    scr.name = "LED_Display_Screen"
    scr.scale = (dw, dh, 1.0)
    bpy.ops.object.transform_apply(scale=True)
    scr.data.materials.append(mats["led_screen"])


def build_knobs(mats, col):
    """Build the 4 authentic recessed rotary knobs (EFFECT, EDIT 2, OUTPUT, INPUT)."""
    for k in KNOBS:
        kx, ky = uv_to_xy(k["u"], k["v"])
        z_base = 0.0240
        wr = k["well_r"]
        cr = k["cap_r"]
        kh = k["height"]
        ang = math.radians(k["default_angle_deg"])

        # Recessed circular collar/well ring
        bpy.ops.mesh.primitive_cylinder_add(
            vertices=64, radius=wr, depth=0.0024,
            location=(kx, ky, z_base + 0.0003)
        )
        well = bpy.context.active_object
        well.name = f"Well_{k['id']}"
        mod = well.modifiers.new("Bevel", "BEVEL")
        mod.width = 0.0009
        mod.segments = 4
        set_smooth_with_bevel(well)
        well.data.materials.append(mats["well_dark"])

        # Subtle bright anodized/matte inner dish ring
        bpy.ops.mesh.primitive_torus_add(
            major_radius=wr * 0.90, minor_radius=0.00065,
            major_segments=64, minor_segments=16,
            location=(kx, ky, z_base + 0.00145)
        )
        ring = bpy.context.active_object
        ring.name = f"WellRing_{k['id']}"
        set_smooth_with_bevel(ring)
        ring.data.materials.append(mats["knob_body"])

        # Knob lower tapered skirt
        bpy.ops.mesh.primitive_cone_add(
            vertices=64, radius1=cr * 1.12, radius2=cr * 0.92, depth=kh,
            location=(kx, ky, z_base + 0.0012 + kh * 0.5)
        )
        knob = bpy.context.active_object
        knob.name = f"Knob_{k['id']}"
        mod_b = knob.modifiers.new("Bevel", "BEVEL")
        mod_b.width = 0.0010
        mod_b.segments = 4
        set_smooth_with_bevel(knob)
        knob.data.materials.append(mats["knob_body"])

        # Top subtle concave cap dome / ridge
        if k["style"] == "selector":
            # Iconic ST-224 EFFECT sculpted tapered pointer fin across the top!
            fin_len = cr * 1.65
            fin_w = cr * 0.34
            bpy.ops.mesh.primitive_cube_add(
                size=1.0,
                location=(
                    kx + math.cos(ang) * (cr * 0.10),
                    ky + math.sin(ang) * (cr * 0.10),
                    z_base + 0.0012 + kh + 0.0016
                )
            )
            fin = bpy.context.active_object
            fin.name = f"KnobFin_{k['id']}"
            fin.scale = (fin_len, fin_w, 0.0036)
            fin.rotation_euler = (0.0, 0.0, ang)
            bpy.ops.object.transform_apply(scale=True)
            mb = fin.modifiers.new("Bevel", "BEVEL")
            mb.width = 0.0008
            mb.segments = 3
            set_smooth_with_bevel(fin)
            fin.data.materials.append(mats["knob_body"])

            # Crisp white indicator tick at the pointer tip
            bpy.ops.mesh.primitive_cube_add(
                size=1.0,
                location=(
                    kx + math.cos(ang) * (cr * 0.72),
                    ky + math.sin(ang) * (cr * 0.72),
                    z_base + 0.0012 + kh + 0.0034
                )
            )
            ptr = bpy.context.active_object
            ptr.name = f"KnobPtr_{k['id']}"
            ptr.scale = (cr * 0.45, 0.0011, 0.0006)
            ptr.rotation_euler = (0.0, 0.0, ang)
            bpy.ops.object.transform_apply(scale=True)
            ptr.data.materials.append(mats["knob_ptr"])
        else:
            # Concave top dish + crisp white radial indicator line
            bpy.ops.mesh.primitive_cylinder_add(
                vertices=48, radius=cr * 0.72, depth=0.0010,
                location=(kx, ky, z_base + 0.0012 + kh + 0.0003)
            )
            cap = bpy.context.active_object
            cap.name = f"KnobCap_{k['id']}"
            set_smooth_with_bevel(cap)
            cap.data.materials.append(mats["well_dark"])

            bpy.ops.mesh.primitive_cube_add(
                size=1.0,
                location=(
                    kx + math.cos(ang) * (cr * 0.48),
                    ky + math.sin(ang) * (cr * 0.48),
                    z_base + 0.0012 + kh + 0.00095
                )
            )
            ptr = bpy.context.active_object
            ptr.name = f"KnobPtr_{k['id']}"
            ptr.scale = (cr * 0.56, 0.0011, 0.0005)
            ptr.rotation_euler = (0.0, 0.0, ang)
            bpy.ops.object.transform_apply(scale=True)
            ptr.data.materials.append(mats["knob_ptr"])


def build_edit1_thumbwheel(mats, col):
    """Build the iconic vertical knurled EDIT 1 thumbwheel in its recessed oval slot."""
    wx, wy = uv_to_xy(EDIT1_WHEEL["u"], EDIT1_WHEEL["v"])
    slot_w = du_to_dx(EDIT1_WHEEL["w_u"])
    slot_h = dv_to_dy(EDIT1_WHEEL["h_v"])
    z_top = 0.0252

    # Dark recessed oval slot frame
    slot_pts = make_rounded_rect_pts(wx, wy, slot_w + 0.0022, slot_h + 0.0022, slot_w * 0.48, segs=8)
    slot = create_extruded_plate(
        "Edit1_Slot", slot_pts,
        z_bot=0.0210, z_top=z_top + 0.0008, bevel_w=0.0007, bevel_segs=3, collection=col
    )
    slot.data.materials.append(mats["well_dark"])

    # Horizontal ridged wheel drum protruding through the vertical slot
    wheel_r = slot_h * 0.56
    wheel_w = slot_w * 0.78
    bpy.ops.mesh.primitive_cylinder_add(
        vertices=64, radius=wheel_r, depth=wheel_w,
        location=(wx, wy, z_top - wheel_r * 0.58),
        rotation=(0.0, math.pi * 0.5, 0.0)
    )
    wheel = bpy.context.active_object
    wheel.name = "Edit1_Thumbwheel"
    set_smooth_with_bevel(wheel)
    wheel.data.materials.append(mats["wheel_abs"])

    # Knurled tactile grip ribs across the visible arc of the wheel!
    n_ribs = 15
    for i in range(n_ribs):
        a = math.radians(-58 + i * (116.0 / (n_ribs - 1)))
        ry = wy + math.sin(a) * (wheel_r + 0.0003)
        rz = (z_top - wheel_r * 0.58) + math.cos(a) * (wheel_r + 0.0003)
        bpy.ops.mesh.primitive_cube_add(size=1.0, location=(wx, ry, rz))
        rib = bpy.context.active_object
        rib.name = f"Edit1_Rib_{i:02d}"
        rib.scale = (wheel_w * 0.94, 0.0011, 0.0011)
        rib.rotation_euler = (-a, 0.0, 0.0)
        bpy.ops.object.transform_apply(scale=True)
        mb = rib.modifiers.new("Bevel", "BEVEL")
        mb.width = 0.00025
        mb.segments = 2
        set_smooth_with_bevel(rib)
        rib.data.materials.append(mats["wheel_abs"])


def build_buttons(mats, col):
    """Build all 32 rubber buttons with authentic bezels, shapes, and printed cap details."""
    for b in BUTTONS:
        bx, by = uv_to_xy(b["u"], b["v"])
        bw = du_to_dx(b["w"])
        bh = dv_to_dy(b["h"])
        z_deck = 0.0251 if b["bay"] else 0.0240

        if b["shape"] == "small":
            r = min(bw, bh) * 0.44
            btn_h = 0.0028
        elif b["shape"] == "square":
            r = min(bw, bh) * 0.28
            btn_h = 0.0034
        elif b["shape"] == "large_pill":
            r = bh * 0.44
            btn_h = 0.0036
        elif b["shape"] == "bank":
            r = bh * 0.30
            btn_h = 0.0036
        else:  # pill
            r = bh * 0.46
            btn_h = 0.0028

        # Subtle dark bezel socket around each button
        sock_pts = make_rounded_rect_pts(bx, by, bw + 0.0014, bh + 0.0014, r + 0.0006, segs=6)
        sock = create_extruded_plate(
            f"Sock_{b['id']}", sock_pts,
            z_bot=z_deck - 0.0005, z_top=z_deck + 0.00045,
            bevel_w=0.00025, bevel_segs=2, collection=col
        )
        sock.data.materials.append(mats["well_dark"])

        # Button rubber cap (centered at local origin for clean UV mapping!)
        cap_pts = make_rounded_rect_pts(0.0, 0.0, bw, bh, r, segs=8)
        btn = create_extruded_plate(
            f"Btn_{b['id']}", cap_pts,
            z_bot=0.0, z_top=btn_h,
            bevel_w=0.0009, bevel_segs=3, collection=col
        )
        btn.location = (bx, by, z_deck + 0.0002)

        cap_tex = None
        if b["id"] in ("bank_1", "bank_2", "bank_3", "record", "song_rec", "sample_play"):
            cap_tex = f"cap_{b['id']}.png"

        if cap_tex:
            assign_top_planar_uv(btn, bw, bh)
            base_c = (0.019, 0.020, 0.022) if b["shape"] in ("bank", "large_pill") else (0.028, 0.029, 0.031)
            mat = make_cap_material(f"Mat_{b['id']}", cap_tex, base_rgb=base_c, roughness=0.52)
            btn.data.materials.append(mat)
        else:
            btn.data.materials.append(mats["rubber_btn"])


def build_pads(mats, col):
    """Build the 10 curved-arc velocity-sensitive rubber pads (1-8, SOURCE, LOOP/MARK)."""
    for p in PADS:
        px_m, py_m = uv_to_xy(p["u"], p["v"])
        pw = du_to_dx(p["w"])
        ph = dv_to_dy(p["h"])
        ang = math.radians(p["angle"])
        z_deck = 0.0240
        r = 0.0038 if p["id"] != "loop_mark" else ph * 0.46
        pad_h = 0.0044

        # Recessed dark rubber socket frame around pad
        sock_pts = make_rounded_rect_pts(0.0, 0.0, pw + 0.0022, ph + 0.0022, r + 0.0008, segs=8)
        sock = create_extruded_plate(
            f"PadSock_{p['id']}", sock_pts,
            z_bot=-0.0005, z_top=0.0006,
            bevel_w=0.0003, bevel_segs=2, collection=col
        )
        sock.location = (px_m, py_m, z_deck)
        sock.rotation_euler = (0.0, 0.0, ang)
        sock.data.materials.append(mats["well_dark"])

        # Sculpted tactile rubber pad
        pad_pts = make_rounded_rect_pts(0.0, 0.0, pw, ph, r, segs=10)
        pad = create_extruded_plate(
            f"Pad_{p['id']}", pad_pts,
            z_bot=0.0, z_top=pad_h,
            bevel_w=0.0014, bevel_segs=4, collection=col
        )
        pad.location = (px_m, py_m, z_deck + 0.0002)
        pad.rotation_euler = (0.0, 0.0, ang)

        assign_top_planar_uv(pad, pw, ph)
        mat = make_cap_material(
            f"Mat_{p['id']}", f"cap_{p['id']}.png",
            base_rgb=(0.019, 0.020, 0.022), roughness=0.52
        )
        pad.data.materials.append(mat)


def build_leds(mats, col):
    """Build all 12 indicator LEDs (with recessed dark bezels & glowing translucent domes)."""
    for led in LEDS:
        lx, ly = uv_to_xy(led["u"], led["v"])
        in_bay = (CENTER_BAY["u0"] <= led["u"] <= CENTER_BAY["u1"]
                  and CENTER_BAY["v0"] <= led["v"] <= CENTER_BAY["v1"])
        z_deck = 0.0251 if in_bay else 0.0240
        r = led["r"]

        # Tiny bezel socket
        bpy.ops.mesh.primitive_cylinder_add(
            vertices=24, radius=r * 1.38, depth=0.0010,
            location=(lx, ly, z_deck + 0.0002)
        )
        bez = bpy.context.active_object
        bez.name = f"LEDBez_{led['id']}"
        bez.data.materials.append(mats["well_dark"])

        # LED dome lens
        bpy.ops.mesh.primitive_uv_sphere_add(
            segments=24, ring_count=12, radius=r,
            location=(lx, ly, z_deck + 0.00065)
        )
        dome = bpy.context.active_object
        dome.name = f"LED_{led['id']}"
        dome.scale = (1.0, 1.0, 0.65)
        bpy.ops.object.transform_apply(scale=True)
        set_smooth_with_bevel(dome)

        state = "on" if led["lit"] else "off"
        dome.data.materials.append(mats[f"led_{led['color']}_{state}"])


# ---------------------------------------------------------------------------
# Studio Lighting, Compositor Bloom, and Cameras
# ---------------------------------------------------------------------------
def setup_studio_and_compositor():
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.device = "CPU"
    scene.cycles.samples = 28
    scene.cycles.use_adaptive_sampling = True
    scene.cycles.adaptive_threshold = 0.03
    scene.cycles.use_denoising = False
    scene.cycles.max_bounces = 3
    scene.cycles.diffuse_bounces = 1
    scene.cycles.glossy_bounces = 2
    scene.cycles.transmission_bounces = 1
    scene.cycles.transparent_max_bounces = 2
    scene.cycles.volume_bounces = 0
    scene.cycles.caustics_reflective = False
    scene.cycles.caustics_refractive = False
    scene.cycles.sample_clamp_indirect = 3.0

    scene.view_settings.view_transform = "AgX"
    try:
        scene.view_settings.look = "AgX - High Contrast"
    except Exception:
        scene.view_settings.look = "None"
    scene.view_settings.exposure = -0.15

    # Neutral dark studio world (low ambient so blacks stay deep charcoal!)
    world = bpy.data.worlds.new("StudioWorld")
    scene.world = world
    world.use_nodes = True
    bg = world.node_tree.nodes["Background"]
    bg.inputs["Color"].default_value = (0.04, 0.042, 0.046, 1.0)
    bg.inputs["Strength"].default_value = 0.14

    # Subtle dark matte desk surface beneath the unit (for 3/4 perspective shot)
    bpy.ops.mesh.primitive_plane_add(size=1.8, location=(0.0, 0.0, -0.0002))
    desk = bpy.context.active_object
    desk.name = "Studio_Desk"
    m_desk = bpy.data.materials.new("Desk_Mat")
    m_desk.use_nodes = True
    b = m_desk.node_tree.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (0.010, 0.011, 0.013, 1.0)
    b.inputs["Roughness"].default_value = 0.72
    desk.data.materials.append(m_desk)

    # Calibrated close-range studio softboxes (~0.35m distance -> ~2-3W is studio key!)
    def add_area_light(name, loc, target, energy, size_x, size_y, color=(1.0, 1.0, 1.0)):
        ldata = bpy.data.lights.new(name=name, type="AREA")
        ldata.energy = energy
        ldata.shape = "RECTANGLE"
        ldata.size = size_x
        ldata.size_y = size_y
        ldata.color = color
        lobj = bpy.data.objects.new(name=name, object_data=ldata)
        scene.collection.objects.link(lobj)
        lobj.location = loc
        direction = Vector(target) - Vector(loc)
        lobj.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()
        return lobj

    # Top-left warm-neutral key light (positioned off-axis so no direct glare on LED screen!)
    add_area_light("Key_Softbox", (-0.22, 0.22, 0.36), (0.0, 0.0, 0.02), 2.3, 0.36, 0.26, (1.0, 0.97, 0.93))
    # Right-side cool studio fill light
    add_area_light("Fill_Softbox", (0.28, 0.10, 0.32), (0.0, -0.02, 0.02), 1.1, 0.38, 0.28, (0.92, 0.96, 1.0))
    # Front-low rim light to catch pad chamfers, knurled wheel & embossed KUTIJA K-77 lettering!
    add_area_light("Rim_Light", (0.0, -0.28, 0.15), (0.0, 0.04, 0.024), 0.9, 0.42, 0.14, (1.0, 0.95, 0.90))

    # Compositor subtle Fog Glow for LEDs & 7-segment display crimson bloom
    scene.use_nodes = True
    nt = scene.node_tree
    nt.nodes.clear()
    rl = nt.nodes.new("CompositorNodeRLayers")
    glare = nt.nodes.new("CompositorNodeGlare")
    glare.glare_type = "FOG_GLOW"
    glare.quality = "HIGH"
    glare.threshold = 1.4
    glare.size = 7
    glare.mix = -0.25
    comp = nt.nodes.new("CompositorNodeComposite")
    nt.links.new(rl.outputs["Image"], glare.inputs["Image"])
    nt.links.new(glare.outputs["Image"], comp.inputs["Image"])


ASSETS_UI_DIR = os.path.join(os.path.dirname(SCRIPT_DIR), "assets", "ui")
os.makedirs(ASSETS_UI_DIR, exist_ok=True)


def render_views(mats):
    scene = bpy.context.scene
    scene.render.image_settings.file_format = "PNG"
    scene.render.image_settings.color_mode = "RGBA"

    # Orthographic Top-Down UI Camera (exact 1:1 with FRAME_W x FRAME_H)
    cam_data = bpy.data.cameras.new("Cam_Ortho_UI")
    cam_data.type = "ORTHO"
    cam_data.ortho_scale = FRAME_W
    cam_obj = bpy.data.objects.new("Cam_Ortho_UI", cam_data)
    scene.collection.objects.link(cam_obj)
    cam_obj.location = (0.0, 0.0, 0.45)
    cam_obj.rotation_euler = (0.0, 0.0, 0.0)

    scene.camera = cam_obj
    scene.render.resolution_x = 1400
    scene.render.resolution_y = 966
    scene.render.resolution_percentage = 100
    scene.render.film_transparent = True
    bpy.data.objects["Studio_Desk"].hide_render = True

    # 1. Full 90-degree Front Preview (with knobs, glowing LEDs & 7-seg preview)
    scene.cycles.samples = 24
    ortho_path = os.path.join(RENDER_DIR, "kutija_k77_ui_front.png")
    scene.render.filepath = ortho_path
    bpy.ops.render.render(write_still=True)
    print("Rendered 90-deg UI front preview:", ortho_path)

    # 2. Clean JUCE Base Faceplate (knobs hidden, LEDs unlit, dark blank LED display)
    knob_part_prefixes = ("Knob_", "KnobFin_", "KnobCap_", "KnobPtr_")
    hidden_objs = []
    for obj in bpy.data.objects:
        if obj.name.startswith(knob_part_prefixes):
            obj.hide_render = True
            hidden_objs.append(obj)

    # Set all LEDs to unlit state for clean base plate
    saved_led_mats = {}
    for led in LEDS:
        lobj = bpy.data.objects.get(f"LED_{led['id']}")
        if lobj and lobj.data.materials:
            saved_led_mats[lobj.name] = lobj.data.materials[0]
            lobj.data.materials[0] = mats[f"led_{led['color']}_off"]

    # Set LED screen to dark glossy smoked glass (JUCE draws live 7-segment digits!)
    scr = bpy.data.objects.get("LED_Display_Screen")
    saved_scr_mat = None
    if scr and scr.data.materials:
        saved_scr_mat = scr.data.materials[0]
        mat_blank = bpy.data.materials.new("LED_Blank_Glass")
        mat_blank.use_nodes = True
        b = mat_blank.node_tree.nodes["Principled BSDF"]
        b.inputs["Base Color"].default_value = (0.004, 0.001, 0.002, 1.0)
        b.inputs["Roughness"].default_value = 0.12
        b.inputs["Coat Weight"].default_value = 0.45
        b.inputs["Coat Roughness"].default_value = 0.05
        scr.data.materials[0] = mat_blank

    # Disable compositor glare for clean crisp base plate
    scene.use_nodes = False
    scene.cycles.samples = 28
    base_path = os.path.join(ASSETS_UI_DIR, "faceplate_base.png")
    scene.render.filepath = base_path
    bpy.ops.render.render(write_still=True)
    print("Exported JUCE base faceplate:", base_path)

    # 3. Render isolated 3D Knob Sprites (pointing straight UP = 90 deg, transparent RGBA)
    # Hide everything first, then unhide only each standalone knob at origin!
    all_objs = [o for o in bpy.data.objects if o.type == "MESH"]
    for o in all_objs:
        o.hide_render = True

    def render_isolated_knob(style_name, filename, cap_r, kh, is_selector):
        temp_objs = []
        # Tapered matte skirt
        bpy.ops.mesh.primitive_cone_add(
            vertices=64, radius1=cap_r * 1.12, radius2=cap_r * 0.92, depth=kh,
            location=(0.0, 0.0, kh * 0.5)
        )
        k_body = bpy.context.active_object
        mod_b = k_body.modifiers.new("Bevel", "BEVEL")
        mod_b.width = 0.0010
        mod_b.segments = 4
        set_smooth_with_bevel(k_body)
        k_body.data.materials.append(mats["knob_body"])
        temp_objs.append(k_body)

        ang = math.radians(90.0)  # pointing straight UP (12 o'clock)
        if is_selector:
            bpy.ops.mesh.primitive_cube_add(
                size=1.0,
                location=(0.0, cap_r * 0.10, kh + 0.0016)
            )
            fin = bpy.context.active_object
            fin.scale = (cap_r * 1.65, cap_r * 0.34, 0.0036)
            fin.rotation_euler = (0.0, 0.0, ang)
            bpy.ops.object.transform_apply(scale=True)
            mb = fin.modifiers.new("Bevel", "BEVEL")
            mb.width = 0.0008
            mb.segments = 3
            set_smooth_with_bevel(fin)
            fin.data.materials.append(mats["knob_body"])
            temp_objs.append(fin)

            bpy.ops.mesh.primitive_cube_add(
                size=1.0,
                location=(0.0, cap_r * 0.72, kh + 0.0034)
            )
            ptr = bpy.context.active_object
            ptr.scale = (cap_r * 0.45, 0.0011, 0.0006)
            ptr.rotation_euler = (0.0, 0.0, ang)
            bpy.ops.object.transform_apply(scale=True)
            ptr.data.materials.append(mats["knob_ptr"])
            temp_objs.append(ptr)
        else:
            bpy.ops.mesh.primitive_cylinder_add(
                vertices=48, radius=cap_r * 0.72, depth=0.0010,
                location=(0.0, 0.0, kh + 0.0003)
            )
            cap = bpy.context.active_object
            set_smooth_with_bevel(cap)
            cap.data.materials.append(mats["well_dark"])
            temp_objs.append(cap)

            bpy.ops.mesh.primitive_cube_add(
                size=1.0,
                location=(0.0, cap_r * 0.48, kh + 0.00095)
            )
            ptr = bpy.context.active_object
            ptr.scale = (cap_r * 0.56, 0.0011, 0.0005)
            ptr.rotation_euler = (0.0, 0.0, ang)
            bpy.ops.object.transform_apply(scale=True)
            ptr.data.materials.append(mats["knob_ptr"])
            temp_objs.append(ptr)

        # Dedicated square ortho camera tightly framing knob diameter * 2.5
        kcam_d = bpy.data.cameras.new(f"Cam_{style_name}")
        kcam_d.type = "ORTHO"
        kcam_d.ortho_scale = cap_r * 2.55
        kcam_o = bpy.data.objects.new(f"Cam_{style_name}", kcam_d)
        scene.collection.objects.link(kcam_o)
        kcam_o.location = (0.0, 0.0, 0.30)
        kcam_o.rotation_euler = (0.0, 0.0, 0.0)

        scene.camera = kcam_o
        scene.render.resolution_x = 256
        scene.render.resolution_y = 256
        scene.cycles.samples = 32
        out_p = os.path.join(ASSETS_UI_DIR, filename)
        scene.render.filepath = out_p
        bpy.ops.render.render(write_still=True)
        print("Exported knob sprite:", out_p)

        for to in temp_objs:
            bpy.data.objects.remove(to, do_unlink=True)
        bpy.data.objects.remove(kcam_o, do_unlink=True)

    render_isolated_knob("selector", "knob_selector.png", 0.0102, 0.0125, True)
    render_isolated_knob("pot",      "knob_pot.png",      0.0096, 0.0120, False)

    # Restore scene state
    for o in all_objs:
        o.hide_render = False
    for name, mat in saved_led_mats.items():
        bpy.data.objects[name].data.materials[0] = mat
    if scr and saved_scr_mat:
        scr.data.materials[0] = saved_scr_mat
    scene.use_nodes = True


def export_layout_json():
    """Export exact normalized [0..1] UI hitboxes for JUCE integration."""
    data = {
        "aspect": FRAME_W / FRAME_H,
        "led_window": {
            "x": LED_WINDOW["u0"] / 100.0,
            "y": LED_WINDOW["v0"] / 100.0,
            "w": (LED_WINDOW["u1"] - LED_WINDOW["u0"]) / 100.0,
            "h": (LED_WINDOW["v1"] - LED_WINDOW["v0"]) / 100.0,
        },
        "knobs": [
            {
                "id": k["id"],
                "cx": k["u"] / 100.0,
                "cy": k["v"] / 100.0,
                "r_x": k["well_r"] / FRAME_W,
                "r_y": k["well_r"] / FRAME_H,
                "cap_r_x": k["cap_r"] / FRAME_W,
                "cap_r_y": k["cap_r"] / FRAME_H,
                "style": k["style"],
            }
            for k in KNOBS
        ],
        "edit1_wheel": {
            "id": EDIT1_WHEEL["id"],
            "cx": EDIT1_WHEEL["u"] / 100.0,
            "cy": EDIT1_WHEEL["v"] / 100.0,
            "w": EDIT1_WHEEL["w_u"] / 100.0,
            "h": EDIT1_WHEEL["h_v"] / 100.0,
        },
        "buttons": [
            {
                "id": b["id"],
                "cx": b["u"] / 100.0,
                "cy": b["v"] / 100.0,
                "w": b["w"] / 100.0,
                "h": b["h"] / 100.0,
            }
            for b in BUTTONS
        ],
        "pads": [
            {
                "id": p["id"],
                "cx": p["u"] / 100.0,
                "cy": p["v"] / 100.0,
                "w": p["w"] / 100.0,
                "h": p["h"] / 100.0,
                "angle_deg": p["angle"],
            }
            for p in PADS
        ],
        "leds": [
            {
                "id": l["id"],
                "cx": l["u"] / 100.0,
                "cy": l["v"] / 100.0,
                "color": l["color"],
            }
            for l in LEDS
        ],
        "effects": [
            {"index": idx, "angle_deg": ang, "bank_a": ba, "bank_b": bb}
            for (idx, ang, ba, bb, _, _, _) in EFFECT_POSITIONS
        ],
    }
    for out_path in (
        os.path.join(RENDER_DIR, "layout.json"),
        os.path.join(ASSETS_UI_DIR, "layout.json"),
    ):
        with open(out_path, "w", encoding="utf-8") as f:
            json.dump(data, f, indent=2)
        print("Exported layout metadata:", out_path)


def main():
    clear_scene()
    col = bpy.context.scene.collection
    mats = build_materials()

    build_chassis(mats, col)
    build_embossed_logo(mats, col)
    build_center_bay_and_display(mats, col)
    build_knobs(mats, col)
    build_edit1_thumbwheel(mats, col)
    build_buttons(mats, col)
    build_pads(mats, col)
    build_leds(mats, col)

    setup_studio_and_compositor()

    blend_path = os.path.join(SCRIPT_DIR, "kutija_k77.blend")
    bpy.ops.wm.save_as_mainfile(filepath=blend_path)
    print("Saved Blender scene:", blend_path)

    render_views(mats)
    export_layout_json()


if __name__ == "__main__":
    main()
