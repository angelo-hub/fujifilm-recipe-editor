"""Parametric enclosure for the Fujifilm recipe remote.

Run headless (from the repo root), once per variant:
    B=/Applications/Blender.app/Contents/MacOS/Blender
    $B -b --python enclosure/generate.py -- soldered
    $B -b --python enclosure/generate.py -- adapter

Writes enclosure/enclosure_<variant>.blend and enclosure/stl/<variant>/*.stl.
All units are millimetres (1 Blender unit = 1 mm).

Variants (the camera needs the ESP32 to be USB host)
  soldered  A USB-C breakout in the +X wall, wired to GPIO19/20, 5V and GND,
            with 56k pull-ups on CC1/CC2, so a plain C-to-C cable goes to the camera.
  adapter   No USB soldering: a USB-C -> USB-A OTG adapter plugs into the
            board's USB port inside the case, and its USB-A socket sits in the
            -X wall. The camera's A-to-C cable plugs in there.

Parts
  shell   bottom tray: ESP32-S3 DevKitC-1 cradle, USB-C slot, 4 screw bosses
  lid     top plate: OLED window, 5 button holes, OLED heat-stake pegs, plate posts
  plate   switch plate: holds five 6x6 mm tactile switches under the lid
  cap_*   button caps (up, down, back, forward, home)

Buttons are separate 6x6 mm through-hole tactile switches (5 mm total
height), not the 8-key breadboard module.
"""

import math
import os
import sys

import bmesh
import bpy
from mathutils import Vector

HERE = os.path.dirname(os.path.abspath(__file__))
_argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
VARIANT = _argv[0] if _argv else "soldered"
assert VARIANT in ("soldered", "adapter"), VARIANT

# ---------------------------------------------------------------- parameters
OUT_L = 82.0 if VARIANT == "soldered" else 94.0  # outer length (X)
OUT_W = 42.0                     # outer width (Y)
WALL, FLOOR = 1.6, 1.6
CORNER_R = 5.0
H_TOTAL = 24.0                   # shell + lid, not counting the caps
LID_T = 2.0
H_SHELL = H_TOTAL - LID_T
LID_Z = H_SHELL                  # underside of the lid

IN_L, IN_W = OUT_L - 2 * WALL, OUT_W - 2 * WALL

# ESP32-S3 DevKitC-1 (69 x 25.4 mm). Headers point down and are trimmed to
# ~1.5 mm below the black spacer, with wires soldered to the stubs.
ESP_L, ESP_W, ESP_T = 69.0, 25.4, 1.6
# OTG adapter (adapter variant): USB-C plug -> USB-A socket. Body size without
# the plug. Measure yours.
ADP_L, ADP_W, ADP_H = 19.0, 16.0, 7.5
# Board port positions across the USB end (Y). Check which port is which on
# your board: USB (GPIO19/20, camera) vs COM (UART, power).
USB_PORT_Y, COM_PORT_Y = 7.0, -7.0
# (adapter) the power plug has to reach 19 mm in to the COM port, so this
# hole fits the cable's overmold, not just the receptacle
COM_HOLE = (12.5, 7.0)
# USB end flush with the outer wall, or set back by the adapter body
# Receptacles sit in tight holes, their faces SKIN behind the outer wall face.
# The PCB edge goes into a blind slot in the wall.
SKIN = 0.6
ESP_X0 = -OUT_L / 2 + SKIN if VARIANT == "soldered" else -OUT_L / 2 + ADP_L
ESP_X1 = ESP_X0 + ESP_L
ESP_Y = 0.0
CRADLE_H = 4.5                   # PCB bottom above the inner floor
PCB_Z = FLOOR + CRADLE_H         # PCB bottom
SPINE_Y = 8.5                    # support walls between the header rows
SPINE_T = 1.4

# USB-C slot for both ports (COM + USB); measure your board and adjust
USB_HOLE = (9.4, 3.7)             # USB-C receptacle shell 8.94 x 3.26 + clearance
USB_RECEPT_DZ = 1.6               # receptacle centre above the PCB top (top-mount)
USB_SLOT_Z = PCB_Z + ESP_T + USB_RECEPT_DZ

# USB-C breakout (soldered variant), receptacle facing out of the +X wall.
# PCB size and receptacle height vary: measure yours.
BO_W, BO_L, BO_T = 13.0, 10.5, 1.6
BO_RECEPT_DZ = 1.6               # receptacle centre above the breakout PCB top

BO_Z = PCB_Z + ESP_T + 3.1 + 0.6  # PCB bottom, clears the ESP32 module can

# Screw bosses (M2 x 8 self-tapping, from the top)
BOSS_D, BOSS_PILOT = 5.0, 1.7
BOSS_XY = (IN_L / 2 - 2.5, IN_W / 2 - 2.5)
LID_SCREW_D, LID_CSK_D = 2.4, 4.4

# 0.96" SSD1306 module (PCB 27.3 x 27.8, pins on the +Y edge, wires soldered
# straight to the pads, no header)
OLED_PCB = (27.3, 27.8)
OLED_GLASS = (27.2, 19.8, 1.2)   # pocket depth in the lid underside
OLED_GLASS_T = 1.5               # glass thickness (sticks out of the pocket)
OLED_GLASS_DY = -1.5             # glass centre relative to PCB centre
OLED_WIN = (24.0, 13.0)          # window through the lid
OLED_HOLES = (23.3, 23.8)        # mounting hole spacing (2 mm holes)
OLED_PEG_D, OLED_PEG_L = 1.8, 3.2

# Buttons: 6 x 6 mm through-hole tactile switches, 5 mm tall
CAP_D, CAP_HOLE_D = 8.0, 8.6
CAP_PROUD = 1.5
FLANGE_D, FLANGE_T = 10.0, 1.0
SW_BODY, SW_H = 6.0, 5.0         # tactile switch footprint and total height
SW_LEGS = (6.5, 4.5)             # leg spacing (x across the body, y)
SW_POCKET, SW_POCKET_D = 6.4, 1.0
PLATE_T = 2.0
PITCH = 10.5
PLATE_HALF = PITCH + SW_POCKET / 2 + 1.6
# OLED + gap + switch plate, left-justified (soldered: keeps clear of the
# breakout at +X) or centred (adapter)
UI_W = OLED_PCB[0] + 2.0 + 2 * PLATE_HALF
UI_X0 = -IN_L / 2 + 0.5 if VARIANT == "soldered" else -UI_W / 2
OLED_C = (UI_X0 + OLED_PCB[0] / 2, 0.0)
DPAD_C = (UI_X0 + OLED_PCB[0] + 2.0 + PLATE_HALF, 0.0)
BUTTONS = {
    "up":      (DPAD_C[0], DPAD_C[1] + PITCH),
    "down":    (DPAD_C[0], DPAD_C[1] - PITCH),
    "back":    (DPAD_C[0] - PITCH, DPAD_C[1]),
    "forward": (DPAD_C[0] + PITCH, DPAD_C[1]),
    "home":    (DPAD_C[0] + PITCH, DPAD_C[1] - PITCH),
}
GLYPH_ANGLE = {"up": 90, "down": -90, "back": 180, "forward": 0}

# z stack under the lid
FLANGE_Z0 = LID_Z - FLANGE_T
STEM_L = 0.5
SW_TOP = FLANGE_Z0 - STEM_L       # switch actuator top at rest
SW_BASE = SW_TOP - SW_H
PLATE_TOP = SW_BASE + SW_POCKET_D
PLATE_BOT = PLATE_TOP - PLATE_T
PLATE_POSTS = [DPAD_C, (DPAD_C[0] + PITCH, DPAD_C[1] + PITCH)]
POST_D, POST_PILOT = 5.0, 1.7    # M2 x 5 self-tapping from below the plate

SEG = 64

# ------------------------------------------------------------------ helpers


def circle(cx, cy, r, z, n=SEG):
    return [Vector((cx + r * math.cos(2 * math.pi * i / n),
                    cy + r * math.sin(2 * math.pi * i / n), z)) for i in range(n)]


def hull(name, pts):
    bm = bmesh.new()
    for p in pts:
        bm.verts.new(p)
    res = bmesh.ops.convex_hull(bm, input=bm.verts[:])
    bmesh.ops.delete(bm, geom=list({*res["geom_interior"], *res["geom_unused"]}), context="VERTS")
    bmesh.ops.dissolve_limit(bm, angle_limit=0.0001, verts=bm.verts[:], edges=bm.edges[:])
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    ob = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(ob)
    return ob


def rrect(name, w, d, z0, z1, r, cx=0.0, cy=0.0, n=16):
    pts = []
    for sx in (-1, 1):
        for sy in (-1, 1):
            ccx, ccy = cx + sx * (w / 2 - r), cy + sy * (d / 2 - r)
            for z in (z0, z1):
                pts += circle(ccx, ccy, r, z, n)
    return hull(name, pts)


def box(name, x0, x1, y0, y1, z0, z1):
    return hull(name, [Vector((x, y, z)) for x in (x0, x1) for y in (y0, y1) for z in (z0, z1)])


def cyl(name, cx, cy, r, z0, z1, r_top=None, n=SEG):
    return hull(name, circle(cx, cy, r, z0, n) + circle(cx, cy, r if r_top is None else r_top, z1, n))


def poly_prism(name, pts2d, z0, z1):
    return hull(name, [Vector((x, y, z)) for x, y in pts2d for z in (z0, z1)])


def boolean(target, others, op):
    for o in others if isinstance(others, (list, tuple)) else [others]:
        m = target.modifiers.new("b", "BOOLEAN")
        m.operation = op
        m.object = o
        try:
            m.solver = "MANIFOLD"
        except TypeError:
            m.solver = "EXACT"
        bpy.context.view_layer.objects.active = target
        bpy.ops.object.modifier_apply(modifier=m.name)
        bpy.data.objects.remove(o, do_unlink=True)
    return target


def union(t, o):
    return boolean(t, o, "UNION")


def cut(t, o):
    return boolean(t, o, "DIFFERENCE")


# -------------------------------------------------------------------- scene
bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.unit_settings.system = "METRIC"
scene.unit_settings.scale_length = 0.001
scene.unit_settings.length_unit = "MILLIMETERS"

# -------------------------------------------------------------------- shell
shell = rrect("shell", OUT_L, OUT_W, 0, H_SHELL, CORNER_R)
cut(shell, rrect("cav", IN_L, IN_W, FLOOR, H_SHELL + 1, CORNER_R - WALL))

bx, by = BOSS_XY
for sx in (-1, 1):
    for sy in (-1, 1):
        union(shell, cyl("boss", sx * bx, sy * by, BOSS_D / 2, FLOOR - 0.1, H_SHELL))
        # web to the corner so the boss is not a free-standing column
        xa, xb = sorted((sx * bx, sx * (IN_L / 2 + 0.1)))
        ya, yb = sorted((sy * by, sy * (IN_W / 2 + 0.1)))
        union(shell, box("web", xa, xb, ya, yb, FLOOR - 0.1, H_SHELL))
        cut(shell, cyl("pilot", sx * bx, sy * by, BOSS_PILOT / 2, H_SHELL - 9, H_SHELL + 1, n=24))

# cradle: two spine walls under the PCB, between the header rows
for sy in (-1, 1):
    y = ESP_Y + sy * SPINE_Y
    union(shell, box("spine", ESP_X0 + WALL + 1, ESP_X1 - 2,
                     y - SPINE_T / 2, y + SPINE_T / 2, FLOOR - 0.1, PCB_Z))
# antenna-end stop with a 1 mm hook over the PCB
stop_x = ESP_X1 + 0.3
union(shell, box("stop", stop_x, stop_x + 2.5, ESP_Y - 8, ESP_Y + 8, FLOOR - 0.1, PCB_Z + ESP_T + 1.4))
union(shell, box("hook", stop_x - 1.0, stop_x + 0.1, ESP_Y - 8, ESP_Y + 8,
                 PCB_Z + ESP_T + 0.25, PCB_Z + ESP_T + 1.4))

def stadium_x(name, cy, cz, w, h, x0, x1):
    """Rounded slot through a wall normal to X."""
    r = h / 2
    pts = []
    for sy in (-1, 1):
        c = cy + sy * (w / 2 - r)
        for x in (x0, x1):
            pts += [Vector((x, c + r * math.cos(a), cz + r * math.sin(a)))
                    for a in (2 * math.pi * i / 32 for i in range(32))]
    return hull(name, pts)


wall_x0, wall_x1 = -OUT_L / 2 - 1, -OUT_L / 2 + WALL + 0.5
if VARIANT == "soldered":
    # one tight hole per board port in the -X wall (COM: power/flashing)
    for py in (USB_PORT_Y, COM_PORT_Y):
        cut(shell, stadium_x("usb", ESP_Y + py, USB_SLOT_Z, *USB_HOLE, wall_x0, wall_x1))
    # blind slot: the PCB edge sits in the wall
    cut(shell, box("pcbslot", ESP_X0 - 0.2, wall_x1,
                   ESP_Y - ESP_W / 2 - 0.3, ESP_Y + ESP_W / 2 + 0.3, PCB_Z - 0.2, PCB_Z + ESP_T + 0.2))

    # USB-C breakout: cable opening in the +X wall
    bo_cz = BO_Z + BO_T + BO_RECEPT_DZ
    cut(shell, stadium_x("bohole", ESP_Y, bo_cz, *USB_HOLE, IN_L / 2 - 0.5, OUT_L / 2 + 1))
    # blind slot: the breakout PCB edge sits in the wall
    cut(shell, box("boslot", IN_L / 2 - 0.5, OUT_L / 2 - SKIN + 0.2,
                   ESP_Y - BO_W / 2 - 0.3, ESP_Y + BO_W / 2 + 0.3, BO_Z - 0.1, BO_Z + BO_T + 0.2))
    # two grooved rails; the breakout PCB slides in towards the wall
    rail_x0 = ESP_X1 + 3.0
    for sy in (-1, 1):
        y_in, y_out = ESP_Y + sy * (BO_W / 2 - 1.0), ESP_Y + sy * (BO_W / 2 + 2.2)
        union(shell, box("rail", rail_x0, IN_L / 2 + 0.1, min(y_in, y_out), max(y_in, y_out),
                         FLOOR - 0.1, BO_Z + BO_T + 1.2))
        g_in, g_out = ESP_Y + sy * (BO_W / 2 - 1.1), ESP_Y + sy * (BO_W / 2 + 0.3)
        cut(shell, box("groove", rail_x0 - 1, IN_L / 2 + 0.2, min(g_in, g_out), max(g_in, g_out),
                       BO_Z - 0.1, BO_Z + BO_T + 0.2))
else:
    # USB-A socket of the OTG adapter, flush with the outer wall
    aw, ah = ADP_W + 0.4, ADP_H + 0.4
    cut(shell, rrect("adapter", wall_x1 - wall_x0 + 0.5, aw, USB_SLOT_Z - ah / 2, USB_SLOT_Z + ah / 2, 1.0,
                     cx=(wall_x0 + wall_x1) / 2, cy=ESP_Y + USB_PORT_Y))
    # power cable reaches in to the COM port
    cut(shell, stadium_x("com", ESP_Y + COM_PORT_Y, USB_SLOT_Z, *COM_HOLE, wall_x0, wall_x1))

# ---------------------------------------------------------------------- lid
lid = rrect("lid", OUT_L, OUT_W, LID_Z, H_TOTAL, CORNER_R)
for sx in (-1, 1):
    for sy in (-1, 1):
        cut(lid, cyl("hole", sx * bx, sy * by, LID_SCREW_D / 2, LID_Z - 1, H_TOTAL + 1))
        cut(lid, cyl("csk", sx * bx, sy * by, LID_SCREW_D / 2, H_TOTAL - 1.6, H_TOTAL + 0.01,
                     r_top=LID_CSK_D / 2))

ox, oy = OLED_C
gw, gd, gt = OLED_GLASS
GLASS_OUT = OLED_GLASS_T - gt     # glass below the lid underside
cut(lid, box("glass", ox - gw / 2, ox + gw / 2, oy + OLED_GLASS_DY - gd / 2, oy + OLED_GLASS_DY + gd / 2,
             LID_Z - 1, LID_Z + gt))
ww, wd = OLED_WIN
ch = H_TOTAL - (LID_Z + gt)      # chamfer the window walls 45 degrees
win_pts = []
for z, grow in ((LID_Z + gt - 0.01, 0.0), (H_TOTAL + 0.01, ch + 0.01)):
    for sx in (-1, 1):
        for sy in (-1, 1):
            win_pts.append(Vector((ox + sx * (ww / 2 + grow), oy + OLED_GLASS_DY + sy * (wd / 2 + grow), z)))
cut(lid, hull("win", win_pts))
hx, hy = OLED_HOLES
for sx in (-1, 1):
    for sy in (-1, 1):
        union(lid, cyl("peg", ox + sx * hx / 2, oy + sy * hy / 2, OLED_PEG_D / 2,
                       LID_Z - GLASS_OUT - OLED_PEG_L, LID_Z + 0.1, n=24))
        union(lid, cyl("shoulder", ox + sx * hx / 2, oy + sy * hy / 2, 1.6,
                       LID_Z - GLASS_OUT, LID_Z + 0.1, n=24))

for name, (x, y) in BUTTONS.items():
    cut(lid, cyl("bhole", x, y, CAP_HOLE_D / 2, LID_Z - 1, H_TOTAL + 1))
for (x, y) in PLATE_POSTS:
    union(lid, cyl("post", x, y, POST_D / 2, PLATE_TOP, LID_Z + 0.1))
    cut(lid, cyl("ppilot", x, y, POST_PILOT / 2, PLATE_TOP - 1, LID_Z - 0.6, n=24))

# -------------------------------------------------------------------- plate
dx, dy = DPAD_C
plate = rrect("plate", 2 * PLATE_HALF, 2 * PLATE_HALF, PLATE_BOT, PLATE_TOP, 2.0, cx=dx, cy=dy)
lx, ly = SW_LEGS
for (x, y) in BUTTONS.values():
    cut(plate, box("pocket", x - SW_POCKET / 2, x + SW_POCKET / 2, y - SW_POCKET / 2, y + SW_POCKET / 2,
                   PLATE_TOP - SW_POCKET_D, PLATE_TOP + 1))
    for sx in (-1, 1):           # leg slots
        cut(plate, box("legs", x + sx * lx / 2 - 0.7, x + sx * lx / 2 + 0.7, y - ly / 2 - 0.8, y + ly / 2 + 0.8,
                       PLATE_BOT - 1, PLATE_TOP))
for (x, y) in PLATE_POSTS:
    cut(plate, cyl("screw", x, y, 1.1, PLATE_BOT - 1, PLATE_TOP + 1, n=24))

# --------------------------------------------------------------------- caps
caps = []
for name, (x, y) in BUTTONS.items():
    top = H_TOTAL + CAP_PROUD
    cap = cyl(f"cap_{name}", x, y, CAP_D / 2, FLANGE_Z0 + FLANGE_T - 0.1, top)
    union(cap, cyl("flange", x, y, FLANGE_D / 2, FLANGE_Z0, FLANGE_Z0 + FLANGE_T))
    union(cap, cyl("stem", x, y, 1.6, SW_TOP, FLANGE_Z0 + 0.1, n=32))
    if name in GLYPH_ANGLE:      # recessed arrow
        a = math.radians(GLYPH_ANGLE[name])
        tri = [(x + 2.0 * math.cos(a + k * 2 * math.pi / 3), y + 2.0 * math.sin(a + k * 2 * math.pi / 3))
               for k in range(3)]
        cut(cap, poly_prism("glyph", tri, top - 0.5, top + 0.1))
    else:                        # recessed house
        cut(cap, poly_prism("roof", [(x - 2.4, y + 0.2), (x + 2.4, y + 0.2), (x, y + 2.4)], top - 0.5, top + 0.1))
        cut(cap, box("walls", x - 1.6, x + 1.6, y - 2.1, y + 0.3, top - 0.5, top + 0.1))
    caps.append(cap)

# ---------------------------------------------------------------- materials
def mat(name, rgba):
    mt = bpy.data.materials.new(name)
    mt.diffuse_color = rgba
    return mt

colors = {
    "shell": mat("shell", (0.12, 0.12, 0.13, 1)),
    "lid": mat("lid", (0.78, 0.76, 0.72, 1)),
    "plate": mat("plate", (0.2, 0.45, 0.8, 1)),
    "cap": mat("cap", (0.85, 0.32, 0.18, 1)),
    "cap_home": mat("cap_home", (0.2, 0.2, 0.2, 1)),
}
for o in [shell, lid, plate] + caps:
    o.data.materials.clear()
shell.data.materials.append(colors["shell"])
lid.data.materials.append(colors["lid"])
plate.data.materials.append(colors["plate"])
for c in caps:
    c.data.materials.append(colors["cap_home" if c.name.endswith("home") else "cap"])

# reference parts (not exported)
ref = bpy.data.collections.new("reference")
scene.collection.children.link(ref)

def refbox(name, *a, col=(0.1, 0.4, 0.15, 1)):
    o = box(name, *a)
    scene.collection.objects.unlink(o)
    ref.objects.link(o)
    o.data.materials.append(mat(name, col))
    return o

refbox("ref_esp32", ESP_X0, ESP_X1, ESP_Y - ESP_W / 2, ESP_Y + ESP_W / 2, PCB_Z, PCB_Z + ESP_T)
for py in (USB_PORT_Y, COM_PORT_Y):
    refbox("ref_esp32_usbc", ESP_X0, ESP_X0 + 7.3, ESP_Y + py - 4.47, ESP_Y + py + 4.47,
           USB_SLOT_Z - 1.63, USB_SLOT_Z + 1.63, col=(0.7, 0.7, 0.7, 1))
refbox("ref_esp32_module", ESP_X1 - 25.5, ESP_X1, ESP_Y - 9, ESP_Y + 9, PCB_Z + ESP_T, PCB_Z + ESP_T + 3.1,
       col=(0.6, 0.6, 0.6, 1))
refbox("ref_oled", ox - 13.65, ox + 13.65, oy - 13.9, oy + 13.9, LID_Z - GLASS_OUT - 1.6, LID_Z - GLASS_OUT, col=(0.05, 0.2, 0.5, 1))
refbox("ref_oled_glass", ox - 13.35, ox + 13.35, oy + OLED_GLASS_DY - 9.6, oy + OLED_GLASS_DY + 9.6,
       LID_Z - GLASS_OUT, LID_Z + gt, col=(0.02, 0.02, 0.02, 1))
if VARIANT == "soldered":
    bo_x1 = OUT_L / 2 - SKIN
    refbox("ref_usbc_breakout", bo_x1 - BO_L, bo_x1, ESP_Y - BO_W / 2, ESP_Y + BO_W / 2, BO_Z, BO_Z + BO_T,
           col=(0.1, 0.1, 0.5, 1))
    refbox("ref_usbc_receptacle", bo_x1 - 7.3, bo_x1, ESP_Y - 4.5, ESP_Y + 4.5,
           BO_Z + BO_T, BO_Z + BO_T + 3.2, col=(0.7, 0.7, 0.7, 1))
else:
    refbox("ref_otg_adapter", -OUT_L / 2, ESP_X0, ESP_Y + USB_PORT_Y - ADP_W / 2, ESP_Y + USB_PORT_Y + ADP_W / 2,
           USB_SLOT_Z - ADP_H / 2, USB_SLOT_Z + ADP_H / 2, col=(0.7, 0.7, 0.75, 1))
for name, (x, y) in BUTTONS.items():
    refbox(f"ref_sw_{name}", x - 3, x + 3, y - 3, y + 3, SW_BASE, SW_BASE + 3.5, col=(0.15, 0.15, 0.15, 1))

# -------------------------------------------------------------------- export
stl_dir = os.path.join(HERE, "stl", VARIANT)
os.makedirs(stl_dir, exist_ok=True)
printables = [shell, lid, plate] + caps
for o in printables:
    bpy.ops.object.select_all(action="DESELECT")
    o.select_set(True)
    bpy.context.view_layer.objects.active = o
    bpy.ops.wm.stl_export(filepath=os.path.join(stl_dir, f"{o.name}.stl"),
                          export_selected_objects=True, global_scale=1.0, apply_modifiers=True)

report = {"variant": VARIANT, "outer": [OUT_L, OUT_W, H_TOTAL]}
for o in printables:
    bm = bmesh.new()
    bm.from_mesh(o.data)
    bb = [o.matrix_world @ Vector(c) for c in o.bound_box]
    report[o.name] = {
        "manifold": all(e.is_manifold for e in bm.edges),
        "size": [round(max(v[i] for v in bb) - min(v[i] for v in bb), 2) for i in range(3)],
    }
    bm.free()
report["clearance_switch_legs_over_esp_module"] = round((SW_BASE - 3.5) - (PCB_Z + ESP_T + 3.1), 2)
report["clearance_oled_back_over_usb_c"] = round((LID_Z - GLASS_OUT - 1.6 - 1.5) - (PCB_Z + ESP_T + 3.2), 2)
report["pin_stub_room_below_pcb"] = CRADLE_H
if VARIANT == "soldered":
    report["clearance_breakout_over_esp_module"] = round(BO_Z - (PCB_Z + ESP_T + 3.1), 2)
    report["breakout_overlaps_switch_plate_x"] = DPAD_C[0] + PLATE_HALF > IN_L / 2 - BO_L
print("REPORT", report)

bpy.ops.wm.save_as_mainfile(filepath=os.path.join(HERE, f"enclosure_{VARIANT}.blend"))
