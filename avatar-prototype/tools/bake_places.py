# The baking half of tools/places.py (run from there, sharing its names).
#
# Everything in reach becomes one mesh with one picture ("props") and the floor he walks on another ("floor"): how bright each
# point is with all of the place's light on it, without its shine, which the renderer works out from the surface maps written here
# too (which way each point faces, how rough it is, how open, how much of the key light it has). Only metal and glass keep in the
# picture the shine they have from the usual camera. A second bake keeps what the key light
# alone gives directly: where he stands in its way that much is taken off (filament_renderer/materials/place.mat).
# What is further off than FAR is one panorama on a dome.
import time
from mathutils.bvhtree import BVHTree
OUT.mkdir(parents=True, exist_ok=True); T0 = time.time()
def say(*a): print('BAKE', PLACE, '%.0f s' % (time.time() - T0), *a, flush=True)
SIDE = int(4096 * min(QUALITY, 1)) // 256 * 256 or 256
bpy.context.view_layer.update()

# ---- which is which
lights = [o for o in C.objects if o.type == 'LIGHT']; key = next(l for l in lights if l.get('key')); far, near = [], []
def dropped(m):                                          # clear glass: nothing to bake
    if not m or not m.use_nodes: return False
    b = m.node_tree.nodes.get('Principled BSDF') or next((n for n in m.node_tree.nodes if n.type == 'BSDF_PRINCIPLED'), None)
    if m.name.startswith('wine_bottles'): return False   # the bottles are little but glass: baked as seen, wine and all
    return b is not None and (b.inputs['Transmission Weight'].default_value > .5 or 'glass' in m.name.lower() and 'ceiling_lamp' not in m.name and not b.inputs['Emission Strength'].default_value and not b.inputs['Emission Strength'].links)
def clipped(m):
    b = next((n for n in m.node_tree.nodes if n.type == 'BSDF_PRINCIPLED'), None) if m and m.use_nodes else None
    return b is not None and bool(b.inputs['Alpha'].links)
for o in list(C.objects):
    if o.type == 'FONT' or o.type == 'CURVE' or (o.type == 'MESH' and o.modifiers):
        dg = bpy.context.evaluated_depsgraph_get(); me = D.meshes.new_from_object(o.evaluated_get(dg)); n = link(D.objects.new(o.name + '_m', me)); n.matrix_world = o.matrix_world; n.visible_shadow = o.visible_shadow; D.objects.remove(o); o = n
    if o.type != 'MESH': continue
    c = [o.matrix_world @ Vector(q) for q in o.bound_box]; size = max((a - b).length for a in c for b in c); mid = sum(c, Vector()) / 8
    (far if size > 200 or (mid - EYE).length > FAR + 4 and PLACE == 'iskele' else near).append(o)
say(len(near), 'near', len(far), 'far')

if 'probes' in A: exec(compile(open(Path(__file__).with_name('bake_probes.py')).read(), 'bake_probes.py', 'exec')); sys.exit(0)   # only the light on him, wherever he stands

# ---- the lamps no panorama shows, for their shine (watts over 4 pi: the light a square metre gets a metre away; in the avatar's axes)
def lamps_told():
    told = []
    for o in lights:
        if o.get('key') or o.data.type not in ('POINT', 'SPOT'): continue
        p = o.matrix_world.translation; d = (o.matrix_world.to_3x3() @ Vector((0, 0, -1))).normalized(); spot = o.data.type == 'SPOT'; edge = math.cos(o.data.spot_size / 2) if spot else -2
        told.append(dict(at=[p.x, p.z, -p.y], size=o.data.shadow_soft_size, light=[c * o.data.energy / (4 * math.pi) for c in o.data.color], way=[d.x, d.z, -d.y], edge=edge, soft=max((1 - edge) * o.data.spot_blend, 1e-3) if spot else 1))
    json.dump(told, open(OUT / 'lamps.json', 'w')); say('lamps', len(told))
if 'lamps' in A: lamps_told(); say('DONE lamps'); sys.exit(0)

# ---- the room as wet or polished things show it, sharp (elsewhere light.hdr is enough: nothing there mirrors that clearly)
def mirror(): panorama((0, 0, 1.35), 4096, str(OUT / 'mirror.hdr'), 128)
if 'mirror' in A: mirror(); say('DONE mirror'); sys.exit(0)

# ---- the light on him, and what is far off
QUICK = 'layout' in A or 'share' in A                    # only how the pictures would be filled; only the floor's share again
if not QUICK: panorama((0, 0, 1.35), 1024, str(OUT / 'light.hdr'), 128); json.dump(KEY, open(OUT / 'key.json', 'w')); say('light')
if not QUICK: lamps_told()
if not QUICK and PLACE == 'sokak': mirror(); say('mirror')
if PLACE != 'galeri' and not QUICK:
    for o in near: o.visible_camera = False
    for l in lights: l.visible_camera = False
    panorama(EYE, {'iskele': 8192, 'loft': 4096, 'kafe': 2048, 'sokak': 512}[PLACE] * SIDE // 4096, str(OUT / 'dome.hdr'), int(96 * QUALITY) or 8); say('dome')
    for o in near: o.visible_camera = True

if not QUICK:                                    # its picture for the apps' list of scenes
    cam.type = 'PERSP'; cam.lens = 30; co.location = EYE; co.rotation_euler = (math.radians(89), 0, 0); S.render.resolution_x, S.render.resolution_y = 640, 360; S.cycles.samples = 96
    S.view_settings.view_transform = 'Khronos PBR Neutral'; S.view_settings.exposure = EXPOSURE; S.render.image_settings.file_format = 'PNG'; S.render.filepath = str(OUT / 'thumb.png'); bpy.ops.render.render(write_still=True); S.view_settings.exposure = 0; S.view_settings.view_transform = 'Raw'

# ---- one mesh of everything near
for m in D.materials:                                    # places in the object's own axes, kept through the joining
    if not m.use_nodes: continue
    t = m.node_tree
    for n in [n for n in t.nodes if n.type == 'TEX_COORD']:
        for out, name in (('Object', 'at_object'), ('Generated', 'at_generated')):
            if n.outputs[out].links:
                a = t.nodes.new('ShaderNodeAttribute'); a.attribute_name = name
                for l in list(n.outputs[out].links): t.links.new(a.outputs['Vector'], l.to_socket)
unique, layouts = {}, {}
HEAVY = {'wine_bottles': 1200, 'dining_chair': 7000, 'bar_chair': 5000, 'round_wooden_table_01': 4000, 'hanging_industrial': 5000, 'book': 700, 'fire_hydrant': 9000, 'gothic_statue': 28000, 'window_centered': 3500, 'door_centered': 3500, 'crown_': 1500, 'cornice_': 400, 'potted_plant_04': 1800, 'horse_statue': 5000, 'concrete': 5000, 'street_lamp': 14000, 'tea_set': 1500}
def lighter(o):
    limit = next((v for k, v in HEAVY.items() if o.name.startswith(k)), 40000); n = len(o.data.polygons)
    if n > limit * 1.2:
        q = o.modifiers.new('d', 'DECIMATE'); q.ratio = limit / n; dg = bpy.context.evaluated_depsgraph_get(); me = D.meshes.new_from_object(o.evaluated_get(dg)); o.modifiers.clear(); return me
    return o.data.copy()

def corner_uv(me, layer): a = np.zeros(len(me.loops) * 2, np.float32); layer.data.foreach_get('uv', a); return a.reshape(-1, 2)
def tidy(me, name, quads):
    """The mesh's own layout if each of its points has a place of its own there, else a fresh one. Gives (uv a corner, share of the square it fills)."""
    me.calc_loop_triangles(); tri = np.zeros(len(me.loop_triangles) * 3, np.int32); me.loop_triangles.foreach_get('loops', tri); tri = tri.reshape(-1, 3)
    if me.uv_layers and not name.startswith(('wall_', 'window_', 'door_', 'crown_', 'cornice_', 'base_', 'dado_')):
        uv = corner_uv(me, me.uv_layers.active); lo, hi = uv.min(0), uv.max(0)
        if (hi - lo).max() <= 1.02 and (hi - lo).min() > 1e-3:
            u = (uv - lo) / max((hi - lo).max(), 1e-6); a, b, c = u[tri[:, 0]], u[tri[:, 1]], u[tri[:, 2]]; e, f = b - a, c - a; det = e[:, 0] * f[:, 1] - e[:, 1] * f[:, 0]; fill = np.abs(det).sum() / 2
            r = np.random.default_rng(1); pick = r.choice(len(tri), 500, p=np.abs(det) / np.abs(det).sum()); w = r.dirichlet((1, 1, 1), 500); q = a[pick] * w[:, :1] + b[pick] * w[:, 1:2] + c[pick] * w[:, 2:]
            good = np.abs(det) > 1e-12; a, e, f, det = a[good], e[good], f[good], det[good]; inside = np.zeros(500, int)
            for i in range(500):
                d = q[i] - a; s = (d[:, 0] * f[:, 1] - d[:, 1] * f[:, 0]) / det; t = (e[:, 0] * d[:, 1] - e[:, 1] * d[:, 0]) / det; inside[i] = ((s > .002) & (t > .002) & (s + t < .998)).sum()
            if (inside > 1).mean() < .04: return u, max(fill, .05), 'own'
    o = link(D.objects.new('unwrap', me)); lay = me.uv_layers.new(name='fresh'); me.uv_layers.active = lay
    bpy.ops.object.select_all(action='DESELECT'); o.select_set(True); bpy.context.view_layer.objects.active = o; bpy.ops.object.mode_set(mode='EDIT'); bpy.ops.mesh.select_all(action='SELECT')
    bpy.ops.uv.smart_project(angle_limit=math.radians(66), island_margin=.004, area_weight=0, correct_aspect=False, scale_to_bounds=False); bpy.ops.object.mode_set(mode='OBJECT')
    lay = me.uv_layers['fresh']; uv = corner_uv(me, lay); D.objects.remove(o); me.uv_layers.remove(lay)
    if me.uv_layers: me.uv_layers.active_index = 0
    lo, hi = uv.min(0), uv.max(0); u = (uv - lo) / max((hi - lo).max(), 1e-6); a, b, c = u[tri[:, 0]], u[tri[:, 1]], u[tri[:, 2]]; e, f = b - a, c - a
    return u, max(np.abs(e[:, 0] * f[:, 1] - e[:, 1] * f[:, 0]).sum() / 2, .05), 'fresh'

eyes = [Vector((x, y, z)) for x in (-2.4, 0, 2.4) for y in (-5, -3, -.5, 2.2) for z in (.5, 1.5, 2.6)]
dg = bpy.context.evaluated_depsgraph_get()
def seen(p, n):
    for e in eyes:
        d = e - p
        if d.dot(n) <= .001: continue
        hit = S.ray_cast(dg, p + n * .004, d.normalized(), distance=d.length)
        if not hit[0]: return True
    return False

INNER = {'loft': (-4.2, -5.5, 4.6, 5), 'kafe': (-4, -5.5, 4.4, 4.8), 'sokak': (-5, -5, 5, 3.2), 'iskele': (-3.1, -5.5, 3.1, 6), 'galeri': (-5, -5, 5, 5)}[PLACE]
pieces, items, floors = [], [], []                      # items: (piece, corners, uv 0..1, width, height in texels at density 1)
def density(p, n=None):
    """Texels a metre, beside others': as large as it looks from the camera; less to the sides and behind it, or turned away from it."""
    d = p - EYE; far_ = max(d.length, 2.0); ahead = d.y / max(d.length, 1e-3); w = 1.0 if ahead > .72 else max(.22, .22 + .78 * (ahead + .1) / .82)
    if n is not None: c = -d.normalized().dot(n); w *= 1.0 if c > .35 else .45 if c > 0 else .25
    return w / far_
for o in near:
    data = o.data; mats = [s.material for s in o.material_slots]; quads = o.name in QUADS; M = o.matrix_world.copy()
    if o.name.startswith('floor') and mats[0] and len(data.polygons) == 1:   # cut into the part he walks on and the rest
        w = [M @ v.co for v in data.vertices]; x0, y0, x1, y1 = min(p.x for p in w), min(p.y for p in w), max(p.x for p in w), max(p.y for p in w); z = w[0].z; I = INNER if z < .05 else (0, 0, 0, 0)
        xs, ys = sorted({x0, x1, *[v for v in (I[0], I[2]) if x0 < v < x1]}), sorted({y0, y1, *[v for v in (I[1], I[3]) if y0 < v < y1]}); mid = M.translation
        for a, b in zip(xs, xs[1:]):
            for c, d in zip(ys, ys[1:]):
                if b - a < 1e-3 or d - c < 1e-3: continue
                me = D.meshes.new('floor'); me.from_pydata([(a, c, z), (b, c, z), (b, d, z), (a, d, z)], [], [(0, 1, 2, 3)]); me.materials.append(mats[0]); l = me.uv_layers.new(name='UVMap')
                loc = np.array([[v[0] - mid.x, v[1] - mid.y, 0] for v in ((a, c), (b, c), (b, d), (a, d))], np.float32); l.data.foreach_set('uv', loc[:, :2].ravel())
                at = me.attributes.new('at_object', 'FLOAT_VECTOR', 'POINT'); at.data.foreach_set('vector', loc.ravel()); n = link(D.objects.new('floor', me))
                inner = z < .05 and a >= I[0] - .01 and b <= I[2] + .01 and c >= I[1] - .01 and d <= I[3] + .01; u = np.array([(0, 0), (1, 0), (1, 1), (0, 1)], np.float32)
                k = max(density(Vector((a + (b - a) * u_, c + (d - c) * v_, z))) for u_ in (0, .5, 1) for v_ in (0, .5, 1)) * .7
                if inner: floors.append(n)
                else: pieces.append(n); items.append((n, np.arange(4), u, (b - a) * k, (d - c) * k))
        D.objects.remove(o); continue
    tag = (data.name, o.name in QUADS)
    if quads: me = data.copy()
    else:
        if tag not in unique: unique[tag] = lighter(o)
        me = unique[tag].copy()
    while len(me.materials) < len(mats): me.materials.append(None)          # one by one: clearing them would give every face the first
    for i, m in enumerate(mats): me.materials[i] = m
    for i, m in enumerate(mats):
        if m is None: me.materials[i] = plain('none', (.5, .5, .5))
    xyz = np.zeros(len(me.vertices) * 3, np.float32); me.vertices.foreach_get('co', xyz); xyz = xyz.reshape(-1, 3); lo, hi = xyz.min(0), xyz.max(0)
    for name, v in (('at_object', xyz), ('at_generated', (xyz - lo) / np.maximum(hi - lo, 1e-6))): me.attributes.new(name, 'FLOAT_VECTOR', 'POINT').data.foreach_set('vector', v.astype(np.float32).ravel())
    n = link(D.objects.new(o.name, me)); n.matrix_world = M; n.visible_shadow = o.visible_shadow; keep = np.ones(len(me.polygons), bool)
    mi = np.zeros(len(me.polygons), np.int32); me.polygons.foreach_get('material_index', mi); bad = [i for i, m in enumerate(me.materials) if dropped(m)]
    if bad: keep &= ~np.isin(mi, bad)
    N3 = M.to_3x3()
    if quads:                                            # large faces in as few cells as give each about the detail it needs
        import bmesh; bm = bmesh.new(); bm.from_mesh(me); [bm.faces.ensure_lookup_table()]
        for axis in range(3):
            a, b = lo[axis], hi[axis]; most = max(1, round((b - a) * N3.col[axis].length / 1.6)); cells = 1
            def uneven(cells):                           # how much more detail one end of a cell asks for than the other
                w = 1
                for k in range(cells):
                    d = [max(density(M @ Vector([(a + (b - a) * (k + t) / cells) if i == axis else lo[i] + (hi[i] - lo[i]) * (u_ if i == (axis + 1) % 3 else v_) for i in range(3)])) for u_ in (0, .5, 1) for v_ in (0, .5, 1)) for t in (0, .33, .67, 1)]; w = max(w, max(d) / min(d))
                return w
            while cells < most and uneven(cells) > 1.9: cells += 1
            for k in range(1, cells):
                at_ = Vector((0, 0, 0)); at_[axis] = float(a + (b - a) * k / cells); nn = Vector((0, 0, 0)); nn[axis] = 1; bmesh.ops.bisect_plane(bm, geom=list(bm.verts) + list(bm.edges) + list(bm.faces), plane_co=at_, plane_no=nn)
        bm.to_mesh(me); bm.free(); xyz = np.zeros(len(me.vertices) * 3, np.float32); me.vertices.foreach_get('co', xyz); xyz = xyz.reshape(-1, 3)
        for name, v in (('at_object', xyz), ('at_generated', (xyz - lo) / np.maximum(hi - lo, 1e-6))): me.attributes[name].data.foreach_set('vector', v.astype(np.float32).ravel())
        keep = np.ones(len(me.polygons), bool)
        if dropped(me.materials[0]): keep[:] = False
        for f in me.polygons:
            q = [M @ me.vertices[v].co for v in f.vertices]; nn = (N3 @ f.normal).normalized()
            if not any(seen(q[0].lerp(q[1], a).lerp(q[3].lerp(q[2], a), b), nn) for a in (.03, .25, .5, .75, .97) for b in (.03, .25, .5, .75, .97)): keep[f.index] = False
    if not keep.all():
        import bmesh; bm = bmesh.new(); bm.from_mesh(me); bm.faces.ensure_lookup_table(); bmesh.ops.delete(bm, geom=[bm.faces[i] for i in np.flatnonzero(~keep)], context='FACES'); bm.to_mesh(me); bm.free()
    D.objects.remove(o)
    if not len(me.polygons): D.objects.remove(n); continue
    pieces.append(n)
    if quads:
        if not me.uv_layers: me.uv_layers.new(name='UVMap')
        for f in me.polygons:
            q = [M @ me.vertices[v].co for v in f.vertices]; a, b = (q[1] - q[0]).length, (q[3] - q[0]).length; mid = sum(q, Vector()) / 4; nn = (N3 @ f.normal).normalized(); near_ = max(density(p, nn) for p in (*q, mid))
            items.append((n, np.array(list(f.loop_indices)), np.array([(0, 0), (1, 0), (1, 1), (0, 1)], np.float32), a * near_, b * near_))
    else:
        lt = (tag, tuple(bad))
        if lt not in layouts: layouts[lt] = tidy(me.copy(), o.name if False else n.name, quads)
        u, fill, how = layouts[lt]; area = sum(f.area for f in me.polygons) * N3.determinant() ** (2 / 3); mid = M @ Vector(((lo + hi) / 2).tolist()); side = math.sqrt(area / fill) * density(mid)
        wh = u.max(0); items.append((n, np.arange(len(u)), u / np.maximum(wh, 1e-6), side * wh[0], side * wh[1]))
say(len(pieces), 'pieces', sum(len(o.data.polygons) for o in pieces), 'faces', sum(1 for v in layouts.values() if v[2] == 'fresh'), 'of', len(layouts), 'layouts made anew')

ONLY = 'layout' in A
def pack(k):
    """Shelves, the highest first; None if it does not fit."""
    pad, x, y, h, out = 6, 0, 0, 0, {}
    for i in sorted(range(len(items)), key=lambda i: -items[i][4]):
        w, t = max(items[i][3] * k, 2) + 2 * pad, max(items[i][4] * k, 2) + 2 * pad
        if w > SIDE: return None
        if x + w > SIDE: x, y, h = 0, y + h, 0
        if y + t > SIDE: return None
        out[i] = (x + pad, y + pad, w - 2 * pad, t - 2 * pad); x += w; h = max(h, t)
    return out
LESS = {'ceil': .4, 'panel': .3, 'rib': .5, 'beam': .6, 'potted_plant_02_dirt': .2, 'potted_plant_01_pebbles': .2, 'covered_car_wheel': .3, 'hanging_industrial': .6, 'round_wooden_table': .6, 'covered_car': .8, 'potted_plant_04': .5, 'wine_bottles': 1.3, 'wall_': 1.2}
items = [(o, c, u, w * f, h * f) for o, c, u, w, h in items for f in [next((v for k, v in LESS.items() if o.name.startswith(k)), 1)]]
lo, hi = 10.0, 60000.0
for _ in range(40):
    m = (lo * hi) ** .5
    if pack(m): lo = m
    else: hi = m
where = pack(lo); say('texels a metre at 3 m: %.0f, %.0f %% of the picture used' % (lo / 3, 100 * sum(v[2] * v[3] for v in where.values()) / SIDE ** 2)); print('LARGEST', sorted(((round(v[2] * v[3] / SIDE ** 2 * 100, 1), items[i][0].name) for i, v in where.items()), reverse=True)[:14])
if ONLY: sys.exit(0)
spot = {}
for i, (o, corners, u, w, h) in enumerate(items):
    x, y, a, b = where[i]
    if o.name not in spot: spot[o.name] = np.zeros((len(o.data.loops), 2), np.float32)
    spot[o.name][corners] = (np.array((x, y)) + u * np.array((a, b))) / SIDE
def join(objects, name, uv):
    for o in objects:
        me = o.data; own = me.uv_layers.active
        if own is None: own = me.uv_layers.new(name='UVMap')
        for l in [l for l in me.uv_layers if l.name != own.name]: me.uv_layers.remove(l)
        me.uv_layers[0].name = 'UVMap'; b = me.uv_layers.new(name='bake'); b.data.foreach_set('uv', uv(o).ravel()); me.uv_layers['UVMap'].active_render = True; me.uv_layers.active = me.uv_layers['bake']
    bpy.ops.object.select_all(action='DESELECT'); [o.select_set(True) for o in objects]; bpy.context.view_layer.objects.active = objects[0]; bpy.ops.object.transform_apply(location=True, rotation=True, scale=True) if len(objects) > 1 else None
    if len(objects) > 1: bpy.ops.object.join()
    o = bpy.context.view_layer.objects.active; o.name = name; o.data.uv_layers['UVMap'].active_render = True; o.data.uv_layers.active = o.data.uv_layers['bake']; return o
hidden = [o for o in pieces if not o.visible_shadow]
for o in hidden: o.visible_shadow = True
props = join(pieces, 'props', lambda o: spot[o.name]); assert len(floors) == 1, len(floors); floor_ = join(floors, 'floorA', lambda o: np.array([(0, 0), (1, 0), (1, 1), (0, 1)], np.float32))

# ---- the bakes
cam.type = 'PERSP'; co.location = EYE; co.rotation_euler = (math.pi / 2, 0, 0); S.render.bake.view_from = 'ACTIVE_CAMERA'; S.render.bake.margin = 8; S.render.bake.margin_type = 'EXTEND'; S.render.bake.use_clear = True
S.cycles.use_adaptive_sampling = False
def bake(o, kind, samples, side, passes=None):
    im = D.images.new(f'{o.name}_{kind}', side, side, alpha=False, float_buffer=True); im.colorspace_settings.name = 'Non-Color'
    for m in {s.material for s in o.material_slots if s.material}:
        n = m.node_tree.nodes.get('bake_to') or m.node_tree.nodes.new('ShaderNodeTexImage'); n.name = 'bake_to'; n.image = im; [setattr(k, 'select', False) for k in m.node_tree.nodes]; n.select = True; m.node_tree.nodes.active = n
    bpy.ops.object.select_all(action='DESELECT'); o.select_set(True); bpy.context.view_layer.objects.active = o; S.cycles.samples = samples
    bpy.ops.object.bake(type=kind, **({'pass_filter': passes} if passes else {})); a = np.zeros(side * side * 4, np.float32); im.pixels.foreach_get(a); D.images.remove(im); say(o.name, kind, passes or ''); return a.reshape(side, side, 4)[..., :3].copy()
def clean(noisy, guide, piece):
    """Blender's denoiser over a baked picture, the surface's own colour as its guide; piece: another 'normal' for each piece of the picture, so that neighbours there, strangers in the room, do not bleed into each other."""
    h, w = noisy.shape[:2]; sc = D.scenes.new('clean'); sc.use_nodes = True; t = sc.node_tree; t.nodes.clear(); sc.render.resolution_x, sc.render.resolution_y = w, h; sc.render.engine = 'BLENDER_WORKBENCH'; sc.view_settings.view_transform = 'Raw'
    def node(a, name): im = D.images.new(name, w, h, float_buffer=True); im.colorspace_settings.name = 'Non-Color'; im.pixels.foreach_set(np.dstack([a, np.ones((h, w), np.float32)]).astype(np.float32).ravel()); im.update(); n = t.nodes.new('CompositorNodeImage'); n.image = im; return n
    d = t.nodes.new('CompositorNodeDenoise'); d.use_hdr = True; t.links.new(node(noisy, 'n').outputs[0], d.inputs['Image']); t.links.new(node(guide, 'g').outputs[0], d.inputs['Albedo']); t.links.new(node(piece, 'p').outputs[0], d.inputs['Normal']); c = t.nodes.new('CompositorNodeComposite'); t.links.new(d.outputs[0], c.inputs[0])
    sc.render.image_settings.file_format = 'OPEN_EXR'; sc.render.image_settings.color_depth = '32'; sc.render.image_settings.color_mode = 'RGB'; sc.render.filepath = str(OUT / 'clean.exr'); cm = D.cameras.new('x'); sc.camera = D.objects.new('x', cm); sc.collection.objects.link(sc.camera); bpy.ops.render.render(write_still=True, scene=sc.name)
    im = D.images.load(str(OUT / 'clean.exr')); im.colorspace_settings.name = 'Non-Color'; a = np.zeros(w * h * 4, np.float32); im.pixels.foreach_get(a); D.images.remove(im); D.scenes.remove(sc); (OUT / 'clean.exr').unlink(); return a.reshape(h, w, 4)[..., :3].copy()
def other(o, value):
    """A bake of what `value` gives for each material (a socket or a number) in place of its look."""
    undo = []
    for m in {s.material for s in o.material_slots if s.material}:
        t = m.node_tree; end = next(n for n in t.nodes if n.type == 'OUTPUT_MATERIAL' and n.is_active_output); was = end.inputs['Surface'].links[0].from_socket if end.inputs['Surface'].links else None
        em = t.nodes.new('ShaderNodeEmission'); v = value(m)
        if hasattr(v, 'is_linked'): t.links.new(v, em.inputs['Color'])
        else: em.inputs['Color'].default_value = (v, v, v, 1)
        t.links.new(em.outputs[0], end.inputs['Surface']); undo.append((t, end, was, em))
    a = bake(o, 'EMIT', 4, SIDE)[..., 0]
    for t, end, was, em in undo:
        if was: t.links.new(was, end.inputs['Surface'])
        t.nodes.remove(em)
    return a
def unmetal(m):                                          # how much of the shine the renderer is to work out: metal and glass stay as baked
    b = next((n for n in m.node_tree.nodes if n.type == 'BSDF_PRINCIPLED'), None)
    if b is None or clipped(m) or m.name.startswith('wine_bottles') or b.inputs['Transmission Weight'].default_value > .5 or 'glass' in m.name.lower(): return 0
    i = b.inputs['Metallic']
    if not i.links: return max(1 - i.default_value, 0)
    k = m.node_tree.nodes.new('ShaderNodeMath'); k.operation = 'SUBTRACT'; k.inputs[0].default_value = 1; m.node_tree.links.new(i.links[0].from_socket, k.inputs[1]); return k.outputs[0]
def spread(a, known):
    """The gaps between the pieces filled from beside them: the denoiser would mix their black into the pieces' edges."""
    levels = [(a * known[..., None], known.astype(np.float32))]
    while levels[-1][0].shape[0] > 1:
        c, k = levels[-1]; h = c.shape[0] // 2; c2 = c.reshape(h, 2, h, 2, -1).sum((1, 3)); k2 = k.reshape(h, 2, h, 2).sum((1, 3)); levels.append((c2 / np.maximum(k2, 1e-6)[..., None], (k2 > 0).astype(np.float32)))
        levels[-1] = (levels[-1][0] * levels[-1][1][..., None], levels[-1][1])
    below = levels[-1][0]
    for c, k in reversed(levels[:-1]): below = np.where(k[..., None] > 0, c, below.repeat(2, 0).repeat(2, 1)); 
    return below.astype(np.float32)
gain = 2.0 ** EXPOSURE; result = {}; AGAIN = 'share' in A                # share: only the key light's share of a floor baked before
for o, n in ((props, 'props'), (floor_, 'floor'))[AGAIN:]:
    side = SIDE; piece = np.zeros((side, side, 3), np.float32); piece[..., 2] = 1
    if n == 'props':
        dice = np.random.default_rng(3).normal(size=(len(items), 3)); dice /= np.linalg.norm(dice, axis=1, keepdims=True)
        for i, (x, y, a, b) in where.items(): piece[max(int(y) - 6, 0):int(y + b) + 6, max(int(x) - 6, 0):int(x + a) + 6] = dice[i]
    guide = bake(o, 'DIFFUSE', 4, side, {'COLOR'}); count = max(int((96 if n == 'props' else 80) * QUALITY), 8); full = np.load(OUT / f'{n}.npy')[::-1, :, :3].astype(np.float32) / gain if AGAIN else bake(o, 'COMBINED', count, side, {'DIRECT', 'INDIRECT', 'DIFFUSE', 'TRANSMISSION', 'EMIT'})
    if not AGAIN:
        S.render.bake.view_from = 'ABOVE_SURFACE'; S.render.bake.normal_space = 'OBJECT'; S.world.light_settings.distance = 1.2
        facing, rough, place_, open_, shines = bake(o, 'NORMAL', 16, side) * 2 - 1, bake(o, 'ROUGHNESS', 16, side)[..., 0], bake(o, 'POSITION', 4, side), bake(o, 'AO', max(int(64 * QUALITY), 16), side)[..., 0], other(o, unmetal)
        S.render.bake.view_from = 'ACTIVE_CAMERA'
        metal = bake(o, 'COMBINED', count, side) if n == 'props' and (shines[guide.max(2) + full.max(2) > 0] < .98).any() else None
    before = [(l, l.hide_render) for l in lights]; [setattr(l, 'hide_render', l is not key) for l in lights]; w = S.world; S.world = None
    direct = bake(o, 'DIFFUSE', max(int(64 * QUALITY), 8), side, {'DIRECT', 'COLOR'})
    S.world = w; [setattr(l, 'hide_render', v) for l, v in before]
    known = (guide.max(2) > 0) | (full.max(2) > 0); full, guide, direct = (spread(a, known) for a in (full, guide, direct)); full = full if AGAIN else clean(full, guide, piece); direct = clean(direct, guide, piece); say('cleaned'); lum = lambda a: a @ np.array((.2126, .7152, .0722), np.float32)
    if not AGAIN:
        # How much of the key light each point has, over what it has in the middle: its matt light with colour and tilt taken out.
        facing, place_, rough, open_, shines = (spread(a if a.ndim == 3 else a[..., None], known) for a in (facing, place_, rough, open_, shines)); facing /= np.maximum(np.linalg.norm(facing, axis=2, keepdims=True), 1e-6)
        at = np.array(key.matrix_world.translation, np.float32); to = np.array(key.matrix_world.to_3x3() @ Vector((0, 0, 1)), np.float32) if key.data.type == 'SUN' else at - place_; to = to / np.maximum(np.linalg.norm(to, axis=-1, keepdims=True), 1e-6)
        steep = np.maximum((facing * to).sum(2), 0); here = lum(direct) / np.maximum(lum(guide), .01) * math.pi / (KEY['e'] * lum(np.array(srgb(KEY['color']), np.float32)) * np.maximum(steep, .06)); here = np.where(steep > .01, np.clip(here, 0, 2), 0)
        if metal is not None: metal = clean(spread(metal, known), guide, piece); full = full + np.maximum(metal - full, 0) * (1 - shines)
        np.save(OUT / f'{n}_surface.npy', np.dstack([facing[..., 0], facing[..., 2], -facing[..., 1], rough[..., 0], here, open_[..., 0], shines[..., 0]]).astype(np.float16)[::-1]); say('surface', [np.percentile(a[known], (5, 50, 95)).round(2).tolist() for a in (rough, here, open_, shines)])
    share = np.clip(lum(direct) / np.maximum(lum(full), 1e-5), 0, 1)
    result[n] = [full * gain, share]
if AGAIN: np.save(OUT / 'floor.npy', np.dstack(result['floor']).astype(np.float16)[::-1]); say('DONE share', np.percentile(share[known], (25, 50, 75, 99)).round(3)); sys.exit(0)
cut = {i for i, s in enumerate(props.material_slots) if clipped(s.material)}
if cut:                                                  # leaves: what of their picture is leaf
    for m in {s.material for s in props.material_slots}:
        t = m.node_tree; out = next(n for n in t.nodes if n.type == 'OUTPUT_MATERIAL' and n.is_active_output); em = t.nodes.new('ShaderNodeEmission'); em.inputs['Color'].default_value = (0, 0, 0, 1); b = next((n for n in t.nodes if n.type == 'BSDF_PRINCIPLED'), None)
        if clipped(m): t.links.new(b.inputs['Alpha'].links[0].from_socket, em.inputs['Color'])
        t.links.new(em.outputs[0], out.inputs['Surface'])
    leaf = bake(props, 'EMIT', 4, SIDE)[..., 0]; mi = np.zeros(len(props.data.polygons), np.int32); props.data.polygons.foreach_get('material_index', mi)
    mask = np.zeros((SIDE, SIDE), bool); uv = corner_uv(props.data, props.data.uv_layers['bake'])
    for f in props.data.polygons:
        if mi[f.index] in cut: q = uv[list(f.loop_indices)] * SIDE; a, b = np.floor(q.min(0)).astype(int) - 3, np.ceil(q.max(0)).astype(int) + 3; mask[max(a[1], 0):b[1], max(a[0], 0):b[0]] = True
    result['props'][1] = np.where(mask, leaf, result['props'][1])
for n, (c, s) in result.items(): np.save(OUT / f'{n}.npy', np.dstack([c, s]).astype(np.float16)[::-1])

# ---- the mesh, in the avatar's axes, the floor at 0
def out(o, wanted=None):
    me = o.data; me.calc_loop_triangles(); n = len(me.loop_triangles); l = np.zeros(n * 3, np.int32); me.loop_triangles.foreach_get('loops', l); m = np.zeros(n, np.int32); me.loop_triangles.foreach_get('material_index', m); l = l.reshape(-1, 3)
    if wanted is not None: l = l[wanted(m)]
    v = np.zeros(len(me.loops), np.int32); me.loops.foreach_get('vertex_index', v); xyz = np.zeros(len(me.vertices) * 3, np.float32); me.vertices.foreach_get('co', xyz); xyz = xyz.reshape(-1, 3); uv = corner_uv(me, me.uv_layers['bake']); l = l.ravel()
    q = np.column_stack([xyz[v[l]], uv[l]]); q = np.column_stack([q[:, 0], q[:, 2], -q[:, 1], q[:, 3], 1 - q[:, 4]]).astype(np.float32); u, i = np.unique(q, axis=0, return_inverse=True); return u, i.reshape(-1).astype(np.uint32)
parts = [('floor', 'floor', out(floor_)), ('props', 'solid', out(props, lambda m: ~np.isin(m, list(cut))))]
if cut: parts.append(('props', 'leaf', out(props, lambda m: np.isin(m, list(cut)))))
with open(OUT / 'mesh.bin', 'wb') as f:
    lines = []
    for picture, kind, (v, i) in parts: f.write(v.tobytes()); f.write(i.tobytes()); lines.append(f'{picture} {kind} {len(v)} {len(i)}')
(OUT / 'parts.txt').write_text('\n'.join(lines) + '\n'); say('DONE', lines)
