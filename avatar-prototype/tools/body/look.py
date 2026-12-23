"""Quick pictures of what the other steps make: look(objects, name, views)."""
from common import *  # noqa: F403


def look(path, views=((0, 0),), centre=(0, 0, -0.75), height=1.9, size=(500, 1000), lens=85, samples=24, light=0.0):
    """Cycles, one picture for all views side by side. views: (degrees round to his left, degrees up)."""
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    prefs = bpy.context.preferences.addons["cycles"].preferences
    prefs.compute_device_type = "METAL"
    prefs.get_devices()
    for d in prefs.devices:
        d.use = d.type == "METAL"
    scene.cycles.device = "GPU"
    scene.cycles.samples, scene.cycles.use_denoising = samples, True
    scene.render.resolution_x, scene.render.resolution_y = size
    scene.view_settings.view_transform = "AgX"
    if not scene.world:
        scene.world = bpy.data.worlds.new("w")
    scene.world.use_nodes = True
    scene.world.node_tree.nodes["Background"].inputs[0].default_value = (0.55, 0.6, 0.68, 1)
    scene.world.node_tree.nodes["Background"].inputs[1].default_value = 0.55
    cam = bpy.data.objects.new("look", bpy.data.cameras.new("look"))
    sun = bpy.data.objects.new("looksun", bpy.data.lights.new("looksun", "AREA"))
    for o in (cam, sun):
        scene.collection.objects.link(o)
    cam.data.lens = lens
    scene.camera = cam
    sun.data.energy, sun.data.size = 120, 1.2
    from mathutils import Vector
    centre = Vector(centre)
    rows = []
    for k, (round_, up) in enumerate(views):
        a, e = np.radians(round_), np.radians(up)
        way = Vector((np.sin(a) * np.cos(e), -np.cos(a) * np.cos(e), np.sin(e)))
        cam.data.sensor_fit = "VERTICAL"
        far = height / 2 / np.tan(cam.data.angle_y / 2) if cam.data.angle_y else 5
        cam.location = centre + way * far
        cam.rotation_euler = (-way).to_track_quat("-Z", "Y").to_euler()
        b = a - np.radians(50)
        sun.location = centre + Vector((np.sin(b) * 2.2, -np.cos(b) * 2.2, 1.9))
        sun.rotation_euler = (centre - sun.location).to_track_quat("-Z", "Y").to_euler()
        scene.render.filepath = f"/tmp/look_{k}.png"
        scene.render.image_settings.file_format = "PNG"
        bpy.ops.render.render(write_still=True)
        im = bpy.data.images.load(scene.render.filepath, check_existing=False)
        px = np.empty(size[0] * size[1] * 4, np.float32)
        im.pixels.foreach_get(px)
        rows.append(px.reshape(size[1], size[0], 4))
        bpy.data.images.remove(im)
    sheet = np.concatenate(rows, 1)
    im = bpy.data.images.new("sheet", sheet.shape[1], sheet.shape[0])
    im.pixels.foreach_set(sheet.ravel())
    im.filepath_raw, im.file_format = str(path), "PNG"
    im.save()
    for o in (cam, sun):
        bpy.data.objects.remove(o)


def paint(ob, colour, rough=0.7):
    m = bpy.data.materials.new(ob.name)
    m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (*colour, 1)
    b.inputs["Roughness"].default_value = rough
    ob.data.materials.clear()
    ob.data.materials.append(m)
    for p in ob.data.polygons:
        p.use_smooth = True
