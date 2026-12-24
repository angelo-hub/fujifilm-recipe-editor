"""Render preview images of enclosure_<variant>.blend.

    /Applications/Blender.app/Contents/MacOS/Blender -b enclosure/enclosure_soldered.blend --python enclosure/render.py
"""

import math
import os

import bpy
from mathutils import Vector

HERE = os.path.dirname(os.path.abspath(bpy.data.filepath))
VARIANT = os.path.splitext(os.path.basename(bpy.data.filepath))[0].removeprefix("enclosure_")
scene = bpy.context.scene
scene.render.engine = "BLENDER_WORKBENCH"
scene.display.shading.light = "STUDIO"
scene.display.shading.color_type = "MATERIAL"
scene.display.shading.show_cavity = True
scene.display.shading.show_shadows = True
scene.display.shading.show_object_outline = True
scene.render.resolution_x, scene.render.resolution_y = 960, 660
scene.render.film_transparent = False
scene.render.image_settings.color_depth = "8"
scene.render.image_settings.compression = 100
scene.world = scene.world or bpy.data.worlds.new("w")

cam_data = bpy.data.cameras.new("cam")
cam_data.clip_end = 5000
cam = bpy.data.objects.new("cam", cam_data)
scene.collection.objects.link(cam)
scene.camera = cam

objs = {o.name: o for o in bpy.data.objects}
home = {n: o.location.copy() for n, o in objs.items()}


def look(loc, target, lens=50):
    cam.location = Vector(loc)
    d = Vector(target) - cam.location
    cam.rotation_euler = d.to_track_quat("-Z", "Y").to_euler()
    cam_data.lens = lens


def shot(name):
    scene.render.filepath = os.path.join(HERE, f"preview_{VARIANT}_{name}.png")
    bpy.ops.render.render(write_still=True)


def offset(prefix, dz):
    for n, o in objs.items():
        if n.startswith(prefix):
            o.location = home[n] + Vector((0, 0, dz))


def reset():
    for n, o in objs.items():
        o.location = home[n]


def hide(prefix, flag):
    for n, o in objs.items():
        if n.startswith(prefix):
            o.hide_render = flag


# assembled
hide("ref_", True)
look((110, -140, 120), (0, 0, 10), lens=60)
shot("assembled")

# exploded
hide("ref_", False)
offset("lid", 40); offset("ref_oled", 40); offset("cap_", 55)
offset("plate", 25); offset("ref_sw", 25)
look((140, -175, 170), (0, 0, 32), lens=55)
shot("exploded")
reset()

# both ends
hide("ref_", False)
look((-170, -90, 70), (-25, 0, 10), lens=60)
shot("minus_x_end")
look((170, -90, 70), (25, 0, 10), lens=60)
shot("plus_x_end")

# top, lid only
hide("ref_", True)
look((0, 0, 190), (0, 0, 0), lens=60)
cam.rotation_euler = (0, 0, 0)
shot("top")
