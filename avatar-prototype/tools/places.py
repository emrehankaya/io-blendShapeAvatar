"""The five places the avatar can stand in (README, "Mekanlar"): their rooms, furniture and lamps, put together from Poly Haven's
CC0 models, textures and skies (assets/polyhaven/; tools/fetch_polyhaven.py) and baked for the renderer.

    /Applications/Blender.app/Contents/MacOS/Blender -b --factory-startup --disable-autoexec -P tools/places.py -- <place> <out folder> [quality] [layout|share]

place: loft, kafe, sokak, iskele, galeri. quality: 1 (default); less for a quick look. layout: only how the pictures would be filled;
share: only the key light's share of a floor baked before. tools/make_places.py runs it for all and packs what it writes.
Axes here: x as the avatar's, y = -z of the avatar's (away from the camera), z up from the floor. He walks within 1.4 m of the
middle to the sides and from 0.15 to 2.4 m along y; nothing stands there."""
import bpy, sys, json, math, random
import numpy as np
from pathlib import Path
from mathutils import Vector, Matrix
A = sys.argv[sys.argv.index('--') + 1:]
PLACE, OUT, QUALITY = A[0], Path(A[1]), float(A[2]) if len(A) > 2 else 1.0
PH = Path(__file__).resolve().parent.parent / 'assets/polyhaven'
MODE, SPP = 'pano', 64
random.seed(3)
bpy.ops.wm.read_factory_settings(use_empty=True)
S = bpy.context.scene; C = S.collection; D = bpy.data
KEY = {}
QUADS = set()                      # the plain boxes and floors: each of their faces is a rectangle of its own in the baked picture

def srgb(c): return tuple(x / 12.92 if x <= .04045 else ((x + .055) / 1.055) ** 2.4 for x in c)
def link(o): C.objects.link(o); return o
def image(p, data=False):
    im = D.images.load(str(p), check_existing=True)
    if data: im.colorspace_settings.name = 'Non-Color'
    return im

def plain(name, color, rough=.6, metal=0, emit=None, power=0, spec=.5, coat=0):
    m = D.materials.new(name); m.use_nodes = True; b = m.node_tree.nodes['Principled BSDF']
    b.inputs['Base Color'].default_value = (*srgb(color), 1); b.inputs['Roughness'].default_value = rough; b.inputs['Metallic'].default_value = metal
    b.inputs['Specular IOR Level'].default_value = spec; b.inputs['Coat Weight'].default_value = coat
    if emit: b.inputs['Emission Color'].default_value = (*srgb(emit), 1); b.inputs['Emission Strength'].default_value = power
    return m

def textured(name, size, tint=(1, 1, 1), rough=(0, 1), bump=1.0, box=False, gain=1.0, wet=0, sat=1.0, paint=None):
    """A Poly Haven texture laid out in metres: `size` metres a tile. rough: what the picture's 0..1 is taken to."""
    m = D.materials.new(name); m.use_nodes = True; t = m.node_tree; n = t.nodes; b = n['Principled BSDF']; L = t.links.new
    co = n.new('ShaderNodeTexCoord'); mp = n.new('ShaderNodeMapping'); mp.inputs['Scale'].default_value = (1 / size,) * 3; L(co.outputs['Object'], mp.inputs['Vector'])
    def tex(f, data):
        i = n.new('ShaderNodeTexImage'); i.image = image(PH / name / f, data); i.projection = 'BOX' if box else 'FLAT'; i.projection_blend = .1; L(mp.outputs['Vector'], i.inputs['Vector']); return i
    d, r = tex('diff.jpg', False), tex('rough.jpg', True)
    hs = n.new('ShaderNodeHueSaturation'); hs.inputs['Saturation'].default_value = sat; hs.inputs['Value'].default_value = gain; L(d.outputs['Color'], hs.inputs['Color'])
    mx = n.new('ShaderNodeMix'); mx.data_type = 'RGBA'; mx.blend_type = 'MULTIPLY'; mx.inputs['Factor'].default_value = 1
    L(hs.outputs['Color'], mx.inputs['A']); mx.inputs['B'].default_value = (*srgb(tint), 1); col = mx.outputs['Result']
    if paint:                                      # painted over: the colour, and how much it covers
        pt = n.new('ShaderNodeMix'); pt.data_type = 'RGBA'; pt.inputs['Factor'].default_value = paint[1]; L(col, pt.inputs['A']); pt.inputs['B'].default_value = (*srgb(paint[0]), 1); col = pt.outputs['Result']
    rr = n.new('ShaderNodeMapRange'); L(r.outputs['Color'], rr.inputs['Value']); rr.inputs['To Min'].default_value, rr.inputs['To Max'].default_value = rough; ro = rr.outputs['Result']
    if box:
        bp = n.new('ShaderNodeBump'); bp.inputs['Strength'].default_value = .5 * bump; bp.inputs['Distance'].default_value = .01; L(d.outputs['Color'], bp.inputs['Height']); no = bp.outputs['Normal']
    else:
        nt = tex('nor.jpg', True); nm = n.new('ShaderNodeNormalMap'); nm.inputs['Strength'].default_value = bump; L(nt.outputs['Color'], nm.inputs['Color']); no = nm.outputs['Normal']
    if wet:                                        # puddles: smooth and dark where a slow noise is low
        ns = n.new('ShaderNodeTexNoise'); ns.inputs['Scale'].default_value = .55; ns.inputs['Detail'].default_value = 5; L(co.outputs['Object'], ns.inputs['Vector'])
        rp = n.new('ShaderNodeMapRange'); L(ns.outputs['Fac'], rp.inputs['Value']); rp.inputs['From Min'].default_value = .47; rp.inputs['From Max'].default_value = .60
        a = n.new('ShaderNodeMix'); L(rp.outputs['Result'], a.inputs['Factor']); a.inputs['A'].default_value = .035; L(ro, a.inputs['B']); ro = a.outputs['Result']
        dk = n.new('ShaderNodeMix'); dk.data_type = 'RGBA'; dk.blend_type = 'MULTIPLY'; dk.inputs['Factor'].default_value = 1; L(col, dk.inputs['A'])
        g = n.new('ShaderNodeMapRange'); L(rp.outputs['Result'], g.inputs['Value']); g.inputs['To Min'].default_value = .45; L(g.outputs['Result'], dk.inputs['B']); col = dk.outputs['Result']
        vm = n.new('ShaderNodeMix'); vm.data_type = 'VECTOR'; L(rp.outputs['Result'], vm.inputs['Factor']); ge = n.new('ShaderNodeNewGeometry'); L(ge.outputs['Normal'], vm.inputs[4]); L(no, vm.inputs[5]); no = vm.outputs[1]
    L(col, b.inputs['Base Color']); L(ro, b.inputs['Roughness']); L(no, b.inputs['Normal'])
    return m

def behind(name, color, power):
    """A lit room behind a window: brighter up where its lamp is, curtains at the sides."""
    m = plain(name, (.03, .03, .03), .08, emit=color, power=power); t = m.node_tree; n = t.nodes; L = t.links.new; co = n.new('ShaderNodeTexCoord'); sp = n.new('ShaderNodeSeparateXYZ'); L(co.outputs['Generated'], sp.inputs['Vector'])
    def math_(op, a, b): q = n.new('ShaderNodeMath'); q.operation = op; [L(v, q.inputs[i]) if hasattr(v, 'is_linked') else setattr(q.inputs[i], 'default_value', v) for i, v in enumerate((a, b))]; return q.outputs['Value']
    ns = n.new('ShaderNodeTexNoise'); ns.inputs['Scale'].default_value = 2.2; L(co.outputs['Object'], ns.inputs['Vector'])
    side = math_('ABSOLUTE', math_('SUBTRACT', sp.outputs['X'], .5), 0); cur = n.new('ShaderNodeMapRange'); L(side, cur.inputs['Value']); cur.inputs['From Min'].default_value = .30; cur.inputs['From Max'].default_value = .36; cur.inputs['To Min'].default_value = 1; cur.inputs['To Max'].default_value = .38
    fold = math_('ADD', math_('MULTIPLY', math_('SINE', math_('MULTIPLY', sp.outputs['X'], 160), 0), .10), .9)
    up = math_('ADD', math_('MULTIPLY', math_('POWER', sp.outputs['Z'], 1.6), .85), .22); mott = math_('ADD', math_('MULTIPLY', ns.outputs['Fac'], .9), .5)
    L(math_('MULTIPLY', math_('MULTIPLY', math_('MULTIPLY', up, mott), math_('MULTIPLY', cur.outputs['Result'], fold)), power), n['Principled BSDF'].inputs['Emission Strength']); return m

def box(name, lo, hi, mat, bevel=0):
    lo, hi = Vector(lo), Vector(hi); me = D.meshes.new(name)
    v = [(x, y, z) for x in (lo.x, hi.x) for y in (lo.y, hi.y) for z in (lo.z, hi.z)]
    me.from_pydata(v, [], [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)]); me.materials.append(mat)
    o = link(D.objects.new(name, me))
    if not bevel: QUADS.add(o.name)
    if bevel: q = o.modifiers.new('b', 'BEVEL'); q.width = bevel; q.segments = 3
    return o

def floor(lo, hi, z, mat, turn=0):
    me = D.meshes.new('floor'); c = Vector(((lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2)); R = Matrix.Rotation(-turn, 2)
    me.from_pydata([(*(R @ (Vector(p) - c)), 0) for p in ((lo[0], lo[1]), (hi[0], lo[1]), (hi[0], hi[1]), (lo[0], hi[1]))], [], [(0, 1, 2, 3)]); me.materials.append(mat)
    uv = me.uv_layers.new(); [setattr(uv.data[i], 'uv', me.vertices[me.loops[i].vertex_index].co.xy) for i in range(4)]; o = link(D.objects.new('floor', me)); o.location = (*c, z); o.rotation_euler.z = turn; return o

CACHE = {}
def put(name, at, turn=0, size=1, only=None, without=None, center=True, tip=None, mats=None):
    """A model with its middle at `at` (its foot on at.z), turned about the vertical by `turn` degrees."""
    if name not in CACHE:
        before = set(D.objects); bpy.ops.import_scene.gltf(filepath=str(PH / name / (name + '.gltf'))); got = [o for o in D.objects if o not in before]
        bpy.context.view_layer.update(); CACHE[name] = [(o.name.split('.')[0], o.data, o.matrix_world.copy()) for o in got if o.type == 'MESH']
        for o in got: D.objects.remove(o)
    parts = [p for p in CACHE[name] if (not only or any(p[0].endswith(k) for k in only)) and not (without and any(k in p[0] for k in without))]
    pts = [m @ v.co for _, d, m in parts for v in d.vertices]
    c = Vector([(min(p[i] for p in pts) + max(p[i] for p in pts)) / 2 for i in range(3)]) if center else Vector()
    c.z = min(p.z for p in pts) if center else 0
    M = Matrix.Translation(at) @ Matrix.Rotation(math.radians(turn), 4, 'Z') @ (tip or Matrix()) @ Matrix.Scale(size, 4) @ Matrix.Translation(-c)
    out = []
    for n, d, m in parts:
        o = link(D.objects.new(n, d)); o.matrix_world = M @ m; out.append(o)
        if mats:
            for k, s in enumerate(o.material_slots):
                for word, mat in mats.items():
                    if s.material and word in s.material.name: s.link = 'OBJECT'; s.material = mat
    return out

def lamp(kind, at, to, color, power, size=.3, sy=None, spot=None, seen=False, key=False, blend=.5):
    l = D.lights.new('l', kind); l.color = srgb(color); l.energy = power
    if kind == 'AREA': l.size = size; l.shape = 'RECTANGLE' if sy else 'DISK'; l.size_y = sy or size
    elif kind == 'SUN': l.angle = size
    else: l.shadow_soft_size = size
    if spot: l.spot_size = math.radians(spot); l.spot_blend = blend
    o = link(D.objects.new('l', l)); o.location = at; d = (Vector(to) - Vector(at)).normalized(); o.rotation_euler = d.to_track_quat('-Z', 'Y').to_euler()
    o.visible_camera = seen or (MODE == 'pano' and kind == 'AREA' and not key)      # the panorama is the light on him: the fills belong to it
    if key: o['key'] = True
    if key:                                         # told to the avatar's renderer as its one direct light, so not in the panorama
        far = (Vector((0, 0, 1.3)) - Vector(at))
        e = power if kind == 'SUN' else power / (math.pi * far.length_squared) * max(far.normalized().dot(d), 0) if kind == 'AREA' else power / (4 * math.pi ** 2 * far.length_squared) * math.pi
        v = d if kind == 'SUN' else far.normalized(); KEY.update(dir=[v.x, v.z, -v.y], color=list(color), e=e)
    return o

def world(hdr, strength, sun_u=None, azimuth=0, flat=None, clamp=None):
    w = D.worlds.new('w'); S.world = w; w.use_nodes = True; t = w.node_tree; b = t.nodes['Background']; b.inputs['Strength'].default_value = strength
    if flat: b.inputs['Color'].default_value = (*srgb(flat), 1); return
    e = t.nodes.new('ShaderNodeTexEnvironment'); e.image = image(PH / hdr / (hdr + '.hdr')); m = t.nodes.new('ShaderNodeMapping'); c = t.nodes.new('ShaderNodeTexCoord')
    m.inputs['Rotation'].default_value[2] = (.5 - sun_u) * 2 * math.pi - math.radians(azimuth)
    t.links.new(c.outputs['Generated'], m.inputs['Vector']); t.links.new(m.outputs['Vector'], e.inputs['Vector']); out = e.outputs['Color']
    if clamp:
        k = t.nodes.new('ShaderNodeMix'); k.data_type = 'RGBA'; k.blend_type = 'DARKEN'; k.inputs['Factor'].default_value = 1; k.inputs['B'].default_value = (clamp,) * 3 + (1,); t.links.new(out, k.inputs['A']); out = k.outputs['Result']
    t.links.new(out, b.inputs['Color'])

def painting(kind, w, h, at, turn, frame):
    """An abstract picture of our own in a plain frame."""
    r = np.random.default_rng(kind); n = 256; y, x = np.mgrid[0:n, 0:n] / n; pal = [[(.93, .90, .84), (.78, .30, .18), (.12, .20, .30), (.88, .65, .25)], [(.90, .89, .86), (.16, .33, .42), (.55, .68, .68), (.85, .50, .35)], [(.12, .13, .16), (.75, .72, .66), (.60, .20, .16), (.30, .36, .42)]][kind % 3]
    im = np.ones((n, n, 3)) * pal[0]
    for k in range(9):
        c = np.array(pal[1 + r.integers(3)]); cx, cy = r.random(2); a = r.random() * 3.14; u = (x - cx) * np.cos(a) + (y - cy) * np.sin(a); v = -(x - cx) * np.sin(a) + (y - cy) * np.cos(a)
        wob = .03 * np.sin(9 * v + 6 * r.random()) + .012 * np.sin(31 * v); s = (np.abs(u + wob) < r.uniform(.04, .16)) & (np.abs(v) < r.uniform(.2, .6)) if k % 2 else (u * u + v * v < r.uniform(.08, .24) ** 2)
        im[s] = im[s] * .12 + c * .88
    im *= 1 + .05 * r.standard_normal((n, n, 1)); im = np.clip(im, 0, 1)
    p = D.images.new(f'p{kind}', n, n); p.pixels.foreach_set(np.dstack([im, np.ones((n, n))]).astype(np.float32).ravel()); p.pack()
    m = plain(f'paint{kind}', (1, 1, 1), .7); i = m.node_tree.nodes.new('ShaderNodeTexImage'); i.image = p; m.node_tree.links.new(i.outputs['Color'], m.node_tree.nodes['Principled BSDF'].inputs['Base Color'])
    me = D.meshes.new('pic'); me.from_pydata([(-w / 2, -.02, -h / 2), (w / 2, -.02, -h / 2), (w / 2, -.02, h / 2), (-w / 2, -.02, h / 2)], [], [(0, 1, 2, 3)]); me.materials.append(m); uv = me.uv_layers.new()
    for q, c in enumerate(((0, 0), (1, 0), (1, 1), (0, 1))): uv.data[q].uv = c
    M = Matrix.Translation(at) @ Matrix.Rotation(math.radians(turn), 4, 'Z'); link(D.objects.new('pic', me)).matrix_world = M; f = .035
    for lo, hi in (((-w / 2 - f, -.045, -h / 2 - f), (w / 2 + f, 0, -h / 2)), ((-w / 2 - f, -.045, h / 2), (w / 2 + f, 0, h / 2 + f)), ((-w / 2 - f, -.045, -h / 2), (-w / 2, 0, h / 2)), ((w / 2, -.045, -h / 2), (w / 2 + f, 0, h / 2))):
        box('fr', lo, hi, frame).matrix_world = M

def window_wall(x, y0, y1, z0, z1, frame, columns, rows, t=.05):
    """A steel window in the wall x = x, from y0 to y1."""
    for k in range(columns + 1): y = y0 + (y1 - y0) * k / columns; w = t if k in (0, columns) else t * .6; box('m', (x - .03, y - w / 2, z0), (x + .03, y + w / 2, z1), frame)
    for k in range(rows + 1): z = z0 + (z1 - z0) * k / rows; w = t if k in (0, rows) else t * .5; box('m', (x - .03, y0, z - w / 2), (x + .03, y1, z + w / 2), frame)

def sign(text, at, turn, size, color, power):
    c = D.curves.new('t', 'FONT'); c.body = text; c.size = size; c.align_x = 'CENTER'; c.fill_mode = 'NONE'; c.bevel_depth = size * .022; c.bevel_resolution = 3
    c.materials.append(plain('neon', (.02, .02, .02), .4, emit=color, power=power)); o = link(D.objects.new('t', c)); o.location = at; o.rotation_euler = (math.pi / 2, 0, math.radians(turn)); return o

# ---------------------------------------------------------------------------------------------------------------- places
def loft():
    fl = textured('herringbone_parquet', 2.2, rough=(.15, .7), tint=(1, .95, .88), gain=1.15); wh = textured('red_brick_03', 2.2, box=True, rough=(.7, 1), bump=2.2, paint=((.90, .885, .86), .86)); pl = plain('plaster', (.90, .885, .86), .9); st = plain('steel', (.06, .065, .07), .45, .6)
    wood = textured('wood_floor', 2.5, box=True, tint=(.75, .6, .45)); T = 5.0; oak = plain('oak', (.55, .40, .26), .5)
    floor((-4.2, -6), (4.6, 5), 0, fl)
    box('back', (-4.2, 5, 0), (4.6, 5.2, T), wh); box('right', (4.6, -6, 0), (4.8, 5.2, T), pl); box('front', (-4.2, -6.2, 0), (4.6, -6, T), pl); box('ceil', (-4.4, -6.2, T), (4.8, 5.2, T + .2), pl)
    box('sk', (-4.2, 4.975, 0), (4.6, 5, .12), pl); box('sk', (4.575, -6, 0), (4.6, 5, .12), pl)
    for y in (-4.4, -2, .4, 2.8): box('beam', (-4.2, y - .12, T - .3), (4.6, y + .12, T), wood)
    ys = [(-5.4, -3.2), (-2.6, -.4), (.2, 2.4), (3.0, 4.6)]                 # the window side
    box('sill', (-4.4, -6, 0), (-4.2, 5, .55), wh); box('lint', (-4.4, -6, 4.5), (-4.2, 5, T), wh); e = -6
    for a, b in ys: box('pier', (-4.4, e, .55), (-4.2, a, 4.5), wh); window_wall(-4.3, a, b, .55, 4.5, st, 3, 5); e = b
    box('pier', (-4.4, e, .55), (-4.2, 5, 4.5), wh)
    rug = plain('rug', (.72, .69, .64), 1); n = rug.node_tree; t = n.nodes.new('ShaderNodeTexNoise'); t.inputs['Scale'].default_value = 260; bp = n.nodes.new('ShaderNodeBump'); bp.inputs['Strength'].default_value = .8; bp.inputs['Distance'].default_value = .01
    n.links.new(t.outputs['Fac'], bp.inputs['Height']); n.links.new(bp.outputs['Normal'], n.nodes['Principled BSDF'].inputs['Normal']); box('rug', (-.2, 2.75, 0), (3.6, 4.7, .014), rug, .006)
    put('sofa_02', (1.95, 4.4, .012), 0, 1.12); put('modern_coffee_table_01', (1.95, 3.3, .012), 90); put('mid_century_lounge_chair', (3.85, 3.1, 0), -62); put('ceramic_vase_01', (2.2, 3.3, .40), 0, .6)
    put('book_encyclopedia_set_01', (1.7, 3.3, .40), 0, .9, only=['book01'], tip=Matrix.Rotation(math.pi / 2, 4, 'Y'))
    put('wooden_bookshelf_worn', (-1.75, 4.66, 0), 0)
    for z, x, w in ((.42, -2.05, ['book0%d' % k for k in range(1, 9)]), (.82, -1.5, ['book%d' % k for k in range(10, 15)]), (1.24, -1.95, ['book%d' % k for k in range(12, 19)])): put('book_encyclopedia_set_01', (x, 4.62, z), 0, .9, only=w)
    put('ceramic_vase_01', (-1.35, 4.62, 1.24), 0, .6); put('potted_plant_04', (-2.0, 4.62, 1.64), 0, 1.3); put('horse_statue_01', (-1.45, 4.62, 1.64), 60, 1.2); put('ceramic_vase_01', (-2.05, 4.62, .83), 0, .7)
    put('pachira_aquatica_01', (-3.45, 4.2, 0), 30, 1.15, only=['_d']); put('potted_plant_01', (4.05, 4.5, 0), 0, 1.15); put('potted_plant_02', (-3.75, 2.6, 0), 40, 1); put('side_table_tall_01', (.45, 4.6, 0), 0); put('potted_plant_04', (.45, 4.6, .76), 0, 1.3)
    painting(1, 1.35, .95, (1.95, 4.98, 1.95), 0, oak); painting(4, .9, 1.25, (4.58, 1.2, 1.7), -90, oak)
    put('modern_ceiling_lamp_01', (1.95, 3.4, 2.75), 0, 1.4); box('cord', (1.945, 3.395, 4.0), (1.955, 3.405, T), st)
    world('urban_street_04', 1.6, .6, 150, clamp=12); lamp('SUN', (-4, -2.4, 2.55), (0, 0, 0), (1, .945, .87), 10.5, .012, key=True)
    for a, b in ys: lamp('AREA', (-4.15, (a + b) / 2, 2.5), (0, (a + b) / 2, 1.9), (.88, .94, 1), 130, 3.6, b - a)
    return -.15

def kafe():
    fl = textured('wood_floor', 2.4, rough=(.12, .6), tint=(.62, .56, .50), sat=.7); br = textured('red_brick_03', 2.2, box=True, bump=1.5, rough=(.6, 1), gain=1.0); dk = plain('dark', (.085, .09, .095), .7); wood = textured('wood_floor', 1.8, box=True, tint=(.72, .52, .36), rough=(.2, .6)); st = plain('steel', (.05, .05, .05), .4, .7); brass = plain('brass', (.75, .55, .28), .3, 1)
    floor((-4, -6), (4.4, 4.8), 0, fl); box('back', (-4, 4.8, 0), (4.4, 5, 3.5), br); box('right', (4.4, -6, 0), (4.6, 5, 3.5), br); box('front', (-4, -6.2, 0), (4.4, -6, 3.5), dk); box('ceil', (-4.2, -6.2, 3.5), (4.6, 5, 3.7), dk)
    box('l0', (-4.2, -6, 0), (-4, 5, .5), dk); box('l1', (-4.2, -6, 3.0), (-4, 5, 3.5), dk); e = -6
    for a, b in ((-5.2, -2.2), (-1.2, 1.6), (2.2, 4.4)): box('p', (-4.2, e, .5), (-4, a, 3), br); window_wall(-4.1, a, b, .5, 3, st, 2, 2); e = b
    box('p', (-4.2, e, .5), (-4, 5, 3), br)
    # the bar, at the back
    box('bar', (-.3, 3.1, 0), (4.4, 3.55, 1.04), wood); box('top', (-.4, 3.0, 1.04), (4.4, 3.68, 1.10), plain('stone', (.16, .15, .145), .22), .008); box('kick', (-.25, 3.08, 0), (4.4, 3.11, .12), dk); box('rail', (-.3, 3.06, .98), (4.4, 3.10, 1.0), brass)
    for z in (1.55, 2.0, 2.45):
        box('shelf', (.2, 4.5, z), (4.0, 4.8, z + .04), wood)
        for k in range(26):
            x = .35 + k * .138 + random.uniform(-.02, .02); w = random.choice(['alsace', 'bordeaux', 'burgundy', 'champagne'])
            if random.random() < .8: put('wine_bottles_01', (x, 4.64, z + .04), random.uniform(0, 360), only=[w])
        lamp('AREA', (2.1, 4.52, z + .40), (2.1, 4.8, z), (1, .88, .72), 11, 3.7, .03)
    box('low', (.2, 4.35, 0), (4.0, 4.8, .95), wood); put('CashRegister_01', (3.4, 3.35, 1.10), 180, .75); put('tea_set_01', (.6, 3.35, 1.10), 20, 1); put('croissant', (1.35, 3.3, 1.115), 30); put('croissant', (1.5, 3.42, 1.115), 80); box('board', (1.2, 3.2, 1.10), (1.68, 3.52, 1.115), wood); put('potted_plant_04', (2.15, 3.36, 1.10), 0, 1.2)
    for x in (.45, 1.45, 2.45, 3.45): put('bar_chair_round_01', (x, 2.85, 0), 0)
    glow = plain('bulb', (1, 1, 1), emit=(1, .82, .58), power=40)
    def pendant(x, y, z, p):
        put('hanging_industrial_lamp', (x, y, z), 0, 1); s = D.meshes.new('b'); import bmesh; q = bmesh.new(); bmesh.ops.create_uvsphere(q, u_segments=16, v_segments=10, radius=.045); q.to_mesh(s); q.free(); s.materials.append(glow); o = link(D.objects.new('b', s)); o.location = (x, y, z + .06)
        lamp('SPOT', (x, y, z + .02), (x, y, 0), (1, .90, .77), p * 1.5, .05, spot=135, blend=.6)
    for x in (.5, 1.75, 3.0): pendant(x, 3.25, 2.12, 160)
    pendant(-2.7, 3.3, 2.05, 160); pendant(-2.6, -.6, 2.05, 130); pendant(3.2, -.2, 2.1, 130)
    for x, y, r in ((-2.7, 3.3, 0), (3.2, -.2, 40), (-2.75, -.7, 10)):
        put('round_wooden_table_01', (x, y, 0), r, .78); put('dining_chair_02', (x + .15, y + .82, 0), 0 + r * .3); put('dining_chair_02', (x - .85 if x > 0 else x + .8, y - .1, 0), 90 if x > 0 else -90); put('potted_plant_04', (x + .1, y, .78), 0)
    put('standing_chalkboard_01', (-1.35, 4.1, 0), 10); put('industrial_wall_sconce', (-1.0, 4.66, 1.95), 0); put('industrial_wall_sconce', (-3.6, 4.66, 1.95), 0)
    for x in (-1.0, -3.6): lamp('POINT', (x, 4.5, 2.1), (0, 0, 0), (1, .80, .56), 18, .04)
    painting(2, .7, .9, (-2.3, 4.78, 1.95), 0, dk); painting(3, .8, 1.1, (4.38, 1.6, 1.8), -90, dk)
    for k in range(17):                                                                   # a string of bulbs
        u = k / 16; y = -3.2 + 6.4 * u; z = 3.25 - .5 * math.sin(math.pi * ((u * 2) % 1)); s = box('sb', (-1.52, y - .022, z - .03), (-1.48, y + .022, z + .03), glow, .015)
    world('blaubeuren_night', .5, .1, 180, clamp=20); lamp('AREA', (-1.7, -2.6, 2.9), (0, 0, 1.2), (1, .93, .83), 230, .6, key=True); lamp('AREA', (-4.05, -.2, 1.8), (0, 0, 1.4), (.45, .60, 1), 110, 2.6, 2.4); lamp('AREA', (0, 0, 3.4), (0, 0, 0), (1, .92, .82), 150, 5)
    return .55

def sokak():
    asp = textured('asphalt_02', 3.0, wet=1, gain=.8, rough=(.35, .9)); pav = textured('concrete_pavers', 2.2, rough=(.25, .8), gain=.75); curb = textured('brushed_concrete', 1.5, box=True, gain=.6)
    floor((-16, -12), (16, 3.2), 0, asp); floor((-16, 3.4), (16, 6.4), .14, pav); box('curb', (-16, 3.2, -.1), (16, 3.42, .15), curb)
    warm, cool, off = behind('w1', (1, .78, .50), 3.4), behind('w2', (.66, .80, 1), 1.5), plain('w0', (.02, .022, .03), .06)
    F = 'modular_urban_apartments_facade'
    def piece(name, x, y, z, turn=0, glass=None, tint=None):
        P = [p for p in CACHE_F if p[0] == name]
        for n, d, m in P:
            v0 = CELL[name]; o = link(D.objects.new(n, d)); o.matrix_world = Matrix.Translation((x, y, z)) @ Matrix.Rotation(math.radians(turn), 4, 'Z') @ Matrix.Translation(-Vector(v0)) @ m
            for s in o.material_slots:
                if s.material and 'glass' in s.material.name and glass: s.link = 'OBJECT'; s.material = glass
                if s.material and 'plaster' in s.material.name and tint: s.link = 'OBJECT'; s.material = tint
    for o in put(F, (0, 0, 0), center=False): D.objects.remove(o)
    CACHE_F = CACHE[F]; CELL = {}
    for p in CACHE_F:                                       # each piece's own cell: its left end, its foot
        n = p[0]; big = {'window_centered_double_01': (16, 0, 4), 'window_centered_large_01': (8, 0, 4), 'window_centered_double_02': (16, 0, 8), 'window_centered_large_02': (8, 0, 8), 'window_centered_small_02': (12, 0, 8), 'wall_window_centered_double_01': (16, 0, 4), 'wall_window_centered_large_01': (8, 0, 4), 'wall_window_centered_double_02': (16, 0, 8), 'wall_window_centered_large_02': (8, 0, 8), 'wall_window_centered_small_02': (12, 0, 8), 'door_centered_large_01': (8, 0, 0), 'wall_door_centered_large_01': (8, 0, 0), 'door_centered_small_01': (12, 0, 0), 'wall_door_centered_small_01': (12, 0, 0), 'cornice_standard_standard_01': (-3, 0, 3.4), 'crown_standard_standard_01': (-3, 0, 4), 'dado_standard_standard_01': (-3, 0, -1), 'dado_door_centered_large_01': (8, 0, -1), 'dado_door_centered_small_01': (12, 0, -1), 'wall_pier_standard_01': (-22, 0, 0), 'base_standard_01': (-3, 0, -2)}
        if n in big: CELL[n] = big[n]
    plaster = next(m for m in D.materials if m.name.startswith(F) and 'plaster' in m.name); tints = []
    for c in ((.80, .93, 1), (.62, .80, .92), (.92, 1, .98)):
        m = plaster.copy(); b = m.node_tree.nodes['Principled BSDF']; l = b.inputs['Base Color'].links[0]; src = l.from_socket; x = m.node_tree.nodes.new('ShaderNodeMix'); x.data_type = 'RGBA'; x.blend_type = 'MULTIPLY'; x.inputs['Factor'].default_value = 1; x.inputs['B'].default_value = (*srgb(c), 1); m.node_tree.links.new(src, x.inputs['A']); m.node_tree.links.new(x.outputs['Result'], b.inputs['Base Color']); tints.append(m)
    ground = ['window_centered_large_01', 'door_centered_small_01', 'window_centered_double_01', 'door_centered_large_01', 'window_centered_large_01', 'window_centered_double_01', 'door_centered_small_01', 'window_centered_large_01', 'window_centered_double_01', 'door_centered_large_01']
    Y = 6.4
    for k, g in enumerate(ground):
        x = -15 + 3 * k; t = tints[(k // 3) % 3]; lit = random.choice([warm, warm, cool, off]) if k not in (3, 4, 5) else warm
        piece('wall_' + g, x, Y, .14, glass=None, tint=t); piece(g, x, Y, .14, glass=lit)
        piece('cornice_standard_standard_01', x, Y, 3.14)
        for z in (3.34, 6.34):
            u = random.choice(['window_centered_double_02', 'window_centered_large_02', 'window_centered_small_02']); piece('wall_' + u, x, Y, z, tint=t); piece(u, x, Y, z, glass=random.choice([off, off, warm, cool]))
        piece('crown_standard_standard_01', x, Y, 9.34); box('in', (x, Y + .3, 0), (x + 3, Y + .5, 9.3), off)
        if k % 3 == 2: piece('wall_pier_standard_01', x + 3, Y, .14, tint=t); piece('wall_pier_standard_01', x + 3, Y, 3.14, tint=t); piece('wall_pier_standard_01', x + 3, Y, 6.14, tint=t)
    red, blue = (1, .16, .30), (.16, .72, 1)
    box('aw', (-1.5, 5.5, 2.72), (1.6, 6.4, 2.78), plain('aw', (.10, .20, .20), .8)); sign('CAFE', (.05, 5.46, 2.86), 0, .62, red, 26); lamp('AREA', (.05, 5.2, 3.1), (.05, 3, 0), red, 45, 1.6, .4)
    sign('OTEL', (4.7, 6.2, 3.5), 0, .55, blue, 22); lamp('AREA', (4.7, 6.0, 3.6), (4, 2, 0), blue, 40, 1.4, .4)
    for x in (-6.2, -2.55, 6.6): put('street_lamp_01', (x, 3.85, .14), 0); lamp('POINT', (x, 3.85, 3.62), (0, 0, 0), (1, .76, .50), 420, .12); b = box('lb', (x - .05, 3.80, 3.42), (x + .05, 3.90, 3.62), plain('lb', (1, 1, 1), emit=(1, .80, .54), power=30), .03); b.visible_shadow = False
    put('covered_car', (4.35, 2.15, 0), 90); put('fire_hydrant', (2.15, 3.75, .14), 0, only=['fire_hydrant', 'cap_01', 'cap_02', 'cap_03', 'chain']); put('metal_trash_can', (-1.45, 5.9, .14), 0, only=['metal_trash_can', 'can_handle_left', 'can_handle_right']); put('trashbag', (-1.95, 5.8, .14), 40); put('cardboard_box_01', (-2.35, 5.95, .14), 20); put('water_manhole_cover', (1.9, 1.7, -.052), 0); put('modular_street_seating', (-4.4, 5.6, .14), 0, only=['arm_rest_01', 'back_support_r', 'back_support_l', 'crossbar', 'legs_double', 'legs_single', 'seat', 'seat_back'])
    world('blaubeuren_night', 1, flat=(.10, .13, .22)); S.world.node_tree.nodes['Background'].inputs['Strength'].default_value = 1.0
    lamp('AREA', (-2.4, -2.4, 3.6), (0, 0, 1.2), (1, .86, .70), 240, .5, key=True); lamp('AREA', (3.6, -2.2, 2.2), (0, .5, 1.2), (.22, .60, 1), 70, 1.6, .8); lamp('AREA', (-3.5, 1.5, 2.4), (0, .5, 1.2), red, 35, 1.2, .6)
    return .75

def iskele():
    dk = textured('dark_wooden_planks', 2.2, rough=(.3, .9), gain=2.0, bump=1.4); beam = textured('dark_wooden_planks', 1.6, box=True, gain=1.3); P = 'modular_wooden_pier'
    floor((-3.1, -9), (3.1, 9), 0, dk)
    for x in (-3.1, 3.1): box('edge', (x - .11, -9, -.28), (x + .11, 9, .07), beam)
    box('end', (-3.1, 8.9, -.28), (3.1, 9.1, .07), beam)
    for y in range(-8, 10, 3):
        for x in (-3.0, 3.0):
            c = D.meshes.new('pole'); import bmesh; q = bmesh.new(); bmesh.ops.create_cone(q, cap_ends=True, segments=20, radius1=.13, radius2=.115, depth=4); q.to_mesh(c); q.free(); c.materials.append(beam)
            o = link(D.objects.new('pole', c)); o.location = (x * 1.045, y, -.85 + random.uniform(-.05, .05))
    rope = plain('rope', (.55, .45, .32), .95)
    for x in (-3.13, 3.13):
        c = D.curves.new('rope', 'CURVE'); c.dimensions = '3D'; c.bevel_depth = .02; sp = c.splines.new('POLY'); pts = []
        for y in range(-8, 8, 3): pts += [(x, y + 3 * u / 10, .98 - .28 * 4 * (u / 10) * (1 - u / 10), 1) for u in range(10)]
        sp.points.add(len(pts) - 1); [setattr(sp.points[i], 'co', p) for i, p in enumerate(pts)]; c.materials.append(rope); link(D.objects.new('rope', c))
    sea = plain('sea', (.035, .075, .095), .06, spec=.6); n = sea.node_tree; co = n.nodes.new('ShaderNodeTexCoord'); hs = None
    mp = n.nodes.new('ShaderNodeMapping'); mp.inputs['Scale'].default_value = (.55, 1.3, 1); n.links.new(co.outputs['Object'], mp.inputs['Vector'])
    prev = None
    for sc, di in ((.35, .30), (1.6, .07), (7, .014)):
        t = n.nodes.new('ShaderNodeTexNoise'); t.inputs['Scale'].default_value = sc; t.inputs['Detail'].default_value = 4; n.links.new(mp.outputs['Vector'], t.inputs['Vector']); b = n.nodes.new('ShaderNodeBump'); b.inputs['Strength'].default_value = .8; b.inputs['Distance'].default_value = di; n.links.new(t.outputs['Fac'], b.inputs['Height'])
        if prev: n.links.new(prev.outputs['Normal'], b.inputs['Normal'])
        prev = b
    n.links.new(prev.outputs['Normal'], n.nodes['Principled BSDF'].inputs['Normal']); floor((-900, -900), (900, 900), -1.5, sea)
    put('wooden_barrels_01', (-2.45, 5.1, 0), 0, only=['barrel01']); put('wooden_barrels_01', (-2.3, 6.0, 0), 40, only=['barrel02']); put('wooden_crate_02', (-2.4, 3.5, 0), 8); put('wooden_crate_01', (-2.4, 3.4, .45), 75, .9); put('Lantern_01', (-2.45, 5.1, .92), 0, 1.3); put('wooden_crate_02', (2.45, 7.6, 0), 95); put('lifebuoy', (3.0, 1.0, .42), 92, 1); put('ocean_buoy', (-9, 22, -1.4), 0, 1.5)
    lamp('POINT', (-2.45, 5.1, 1.08), (0, 0, 0), (1, .62, .26), 14, .03)
    put('dutch_ship_medium', (17, 74, -2.8), 25, 1)
    for x, y, r, s in ((-34, 60, 20, 5), (-42, 66, 80, 6), (-27, 63, 140, 3)): put('namaqualand_boulder_02', (x, y, -2.6), r, s)
    a = 60; world('the_sky_is_on_fire', .62, .666, a); d = Vector((math.cos(math.radians(a)), math.sin(math.radians(a)), .25)) * 10
    lamp('SUN', d, (0, 0, 0), (1, .68, .40), 4.2, .02, key=True); lamp('AREA', (-3.4, -4.6, 3.2), (0, 0, 1.2), (1, .90, .84), 170, 3)
    return .45

def galeri():
    fl = textured('brushed_concrete', 3.4, rough=(.06, .40), bump=.3, gain=1.45, sat=.35); wall = plain('wall', (.93, .93, .925), .92); dark = plain('blk', (.05, .05, .055), .5); plinth = plain('plinth', (.90, .90, .895), .6); oak = textured('wood_floor', 1.6, box=True, tint=(.95, .8, .62), rough=(.3, .6)); wine = plain('accent', (.17, .25, .27), .9)
    floor((-5, -7), (5, 12), 0, fl); T = 4.6
    for lo, hi, m in (((-5, 5, 0), (-2.9, 5.35, T), wall), ((-.9, 5, 0), (5, 5.35, T), wall), ((-2.9, 5, 3.1), (-.9, 5.35, T), wall), ((-5.3, -7, 0), (-5, 12, T), wall), ((5, -7, 0), (5.3, 12, T), wall), ((-5, -7.2, 0), (5, -7, T), wall), ((-5, 11.8, 0), (5, 12, T), wine)): box('w', lo, hi, m)
    for x in (-4.97, 4.95): box('sk', (x, -7, 0), (x + .02, 12, .1), dark)
    # the ceiling: a grid of daylight panels
    xs = [-5, -3.4, -1.2, 1.2, 3.4, 5]; sky = plain('sky', (1, 1, 1), emit=(.93, .97, 1), power=3.4)
    for x in (-3.5, 0, 3.5): box('rib', (x - .16, -7, T - .25), (x + .16, 12, T + .2), wall)
    for y in (-7, -4.6, -2.2, .2, 2.6, 5, 7.4, 9.8, 12): box('rib', (-5, y - .16, T - .25), (5, y + .16, T + .2), wall)
    box('edge', (-5, -7, T - .02), (-4.2, 12, T + .1), wall); box('edge', (4.2, -7, T - .02), (5, 12, T + .1), wall); box('panel', (-5, -7, T + .1), (5, 12, T + .14), sky)
    def spot(at, to, p=55, a=48):
        d = (Vector(to) - Vector(at)).normalized(); c = box('can', (-.045, -.045, -.09), (.045, .045, .09), dark, .01); c.location = at; c.rotation_euler = d.to_track_quat('-Z', 'Y').to_euler(); lamp('SPOT', Vector(at) + d * .1, to, (1, .93, .83), p, .04, spot=a, blend=.7)
    box('track', (-.8, 3.28, 4.1), (4.9, 3.32, 4.13), dark)
    painting(0, 1.9, 1.35, (.85, 4.98, 1.75), 0, dark); painting(7, 1.2, 1.6, (3.35, 4.98, 1.75), 0, dark); spot((.85, 3.3, 4.0), (.85, 5, 1.7), 90); spot((3.35, 3.3, 4.0), (3.35, 5, 1.7), 80)
    painting(5, 1.6, 2.1, (-1.9, 11.78, 1.9), 0, plain('g', (.7, .55, .3), .35, .8)); spot((-1.9, 9.6, 4.1), (-1.9, 11.8, 1.8), 130); painting(2, 1.5, 1.1, (-4.98, 1.6, 1.75), 90, dark); painting(8, 1.5, 1.5, (4.98, 1.2, 1.75), -90, dark); spot((-3.0, 1.6, 4.1), (-5, 1.6, 1.7), 70); spot((3.0, 1.2, 4.1), (5, 1.2, 1.7), 70)
    box('pl', (3.1, 2.4, 0), (3.85, 3.15, 1.02), plinth, .006); put('marble_bust_01', (3.48, 2.78, 1.02), 12, 1.15); spot((2.2, .9, 4.1), (3.48, 2.78, 1.3), 60, 30)
    box('pl', (-4.3, 3.2, 0), (-3.3, 4.2, .32), plinth, .006); put('gothic_statue', (-3.8, 3.75, .32), 25, .95); spot((-2.4, 1.4, 4.1), (-3.8, 3.7, 1.2), 90, 34)
    box('b1', (1.0, 2.85, .38), (2.5, 3.3, .45), oak, .008); [box('leg', (x, 2.9, 0), (x + .05, 3.25, .38), dark) for x in (1.15, 2.3)]
    lamp('AREA', (-1.6, -2.4, 4.3), (0, 0, 1.2), (1, .985, .96), 210, 1.6, key=True); world('', 1, flat=(.5, .5, .5))
    return -.6

EXPOSURE = {'loft': loft, 'kafe': kafe, 'sokak': sokak, 'iskele': iskele, 'galeri': galeri}[PLACE]()

# ---------------------------------------------------------------------------------------------------------------- render
S.render.engine = 'CYCLES'; p = bpy.context.preferences.addons['cycles'].preferences; p.compute_device_type = 'METAL'; p.get_devices()
for d in p.devices: d.use = d.type == 'METAL'
S.cycles.device = 'GPU'; S.cycles.samples = SPP; S.cycles.use_adaptive_sampling = True; S.cycles.use_denoising = True; S.cycles.denoiser = 'OPENIMAGEDENOISE'; S.cycles.sample_clamp_indirect = 8; S.cycles.max_bounces = 8; S.cycles.transparent_max_bounces = 24
KEY['exposure'] = EXPOSURE
FAR = 13                                                # metres: what is further off is seen on the dome round the place
EYE = Vector((0, -3.4, 1.35))                           # where the camera usually stands: the shine on things is as seen from there
cam = D.cameras.new('cam'); co = link(D.objects.new('cam', cam)); S.camera = co

def panorama(at, w, out, samples):
    cam.type = 'PANO'; cam.panorama_type = 'EQUIRECTANGULAR'; co.location = at; co.rotation_euler = (math.pi / 2, 0, 0); cam.clip_end = 5000
    S.render.resolution_x, S.render.resolution_y = w, w // 2; S.cycles.samples = samples
    S.render.image_settings.file_format = 'HDR'; S.view_settings.view_transform = 'Raw'; S.render.filepath = out; bpy.ops.render.render(write_still=True)

exec(compile(open(Path(__file__).with_name('bake_places.py')).read(), 'bake_places.py', 'exec'))
