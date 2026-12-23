# The light on the avatar wherever he stands in a place (run from tools/bake_places.py for `probes`, sharing its names).
#
# The place's pictures hold the light on its walls and things; he moves, so the light on him is kept for points in the air:
#   light   [points][9][3]   the light from all round at a point, as nine spherical harmonics (raw sums of radiance times the
#                            polynomials below, in the avatar's axes), without the key light: a small panorama from each point,
#                            and the lamps no panorama shows (points and spots) added by their distance, if the point sees them
#   seen    [z][y][x]        how much of the key light a point sees: the sun falls through the windows, a corner is behind a wall
# tools/make_places.py packs them (`--probes`), filament_renderer/avatar_renderer.cpp (`probes`) lights him by them.
REACH = 2.9                                              # metres to every side of the middle, as far as he goes (ground.h)
dg = bpy.context.evaluated_depsgraph_get()
def free(a, b):
    """How much light passes from a to b: 1, 0 where something stands between, something in between through leaves."""
    d = b - a; left = d.length; d.normalize(); at = a.copy(); through = 1.0
    for _ in range(24):
        hit, p, n, f, o, m = S.ray_cast(dg, at, d, distance=left)
        if not hit: return through
        mat = o.evaluated_get(dg).material_slots[o.data.polygons[f].material_index].material if o.type == 'MESH' and o.material_slots else None
        if o.visible_shadow and not dropped(mat):
            if not clipped(mat): return 0.0
            through *= .55
            if through < .05: return 0.0
        step = (p - at).length + .002; at = at + d * step; left -= step
        if left <= 0: return through
    return through
def buried(p):                                           # inside a thing: most of what it sees there are backs
    backs = 0
    for q in DIRS:
        hit, _, n, *_ = S.ray_cast(dg, p, q, distance=3)
        backs += hit and n.dot(q) > 0
    return backs > len(DIRS) * .4
DIRS = [Vector((math.sqrt(1 - z * z) * math.cos(k * 2.39996), math.sqrt(1 - z * z) * math.sin(k * 2.39996), z)) for k, z in ((k, 1 - (2 * k + 1) / 24) for k in range(24))]
def polynomials(x, y, z): return np.stack([np.ones_like(x), y, z, x, x * y, y * z, 3 * z * z - 1, z * x, x * x - y * y], -1)

# ---- the key light: a grid every 10 cm, 8 heights
kd, kt = key.data, key.matrix_world; toward = -(kt.to_3x3() @ Vector((0, 0, -1))).normalized(); sun = kd.type == 'SUN'
side = np.linspace(-REACH, REACH, 59); high = np.linspace(.15, 1.75, 9); seen = np.zeros((59, 9, 59), np.float32)
if sun: spread_ = [Vector((0, 0, 0))]
else: spread_ = [kt.to_3x3() @ Vector((r * math.cos(a), r * math.sin(a), 0)) for r, a in [(0, 0)] + [(kd.size * .36, k * math.pi / 3) for k in range(6)]]
for i, z in enumerate(side):
    for j, y in enumerate(high):
        for k, x in enumerate(side):
            p = Vector((x, -z, y)); seen[i, j, k] = free(p, p + toward * 300) if sun else sum(free(p, key.location + s) for s in spread_) / len(spread_)
say('key light', 'seen by', seen.mean().round(3))

# ---- the light from all round
W, H = 64, 32; grid = np.linspace(-REACH, REACH, int(A[A.index('probes') + 1]) if len(A) > A.index('probes') + 1 else 11); heights = [.55, 1.5]
S.cycles.use_denoising = False; S.cycles.use_adaptive_sampling = False; S.render.use_persistent_data = True
v, u = np.mgrid[0:H, 0:W]; e = (.5 - (v + .5) / H) * math.pi; a = ((u + .5) / W - .5) * 2 * math.pi       # rows from the top; the middle looks along +y (the avatar's -z)
look = polynomials(np.sin(a) * np.cos(e), np.sin(e), -np.cos(a) * np.cos(e)); solid = (2 * math.pi / W) * (np.sin(e + math.pi / H / 2) - np.sin(e - math.pi / H / 2))
lamps = [o for o in lights if o is not key and o.data.type in ('POINT', 'SPOT')]
def around(p):
    panorama(p, W, str(OUT / 'probe.hdr'), 384); im = D.images.load(str(OUT / 'probe.hdr'), check_existing=False); im.colorspace_settings.name = 'Non-Color'
    c = np.zeros(W * H * 4, np.float32); im.pixels.foreach_get(c); D.images.remove(im); c = c.reshape(H, W, 4)[::-1, :, :3]
    sh = np.einsum('hwk,hwc,hw->kc', look, c, solid); middle = sh.copy()
    for o in lamps:
        # (+ .5 squared: the light on him is over half a metre of body, not at one point under a lamp that hangs beside his head)
        d = o.matrix_world.translation - p; r = d.length; d.normalize(); power = o.data.energy / (4 * math.pi * (r * r + .25))
        if o.data.type == 'SPOT':
            c0 = (o.matrix_world.to_3x3() @ Vector((0, 0, -1))).normalized().dot(-d); edge = math.cos(o.data.spot_size / 2); t = min(max((c0 - edge) / max((1 - edge) * o.data.spot_blend, 1e-3), 0), 1); power *= t * t * (3 - 2 * t)
        # (seen from a hand's breadth to every side: a lamp post's shadow is thinner than the grid, and he is wider than it)
        if power > 1e-4: sh += power * sum(free(p + q * .22, o.matrix_world.translation - d * .15) for q in DIRS) / len(DIRS) * np.outer(polynomials(*(np.float64(q) for q in (d.x, d.z, -d.y))), np.array(o.data.color))
    return sh, middle
light = np.zeros((len(grid), len(heights), len(grid), 9, 3), np.float32); good = np.zeros(light.shape[:3], bool)
centre = np.stack(around(Vector((0, 0, 1.35))))          # where light.hdr was taken: must give the same
for i, z in enumerate(grid):
    for j, y in enumerate(heights):
        for k, x in enumerate(grid):
            p = Vector((x, -z, y)); good[i, j, k] = not buried(p)
            if good[i, j, k]: light[i, j, k] = around(p)[0]
    say('row', i + 1, 'of', len(grid), 'buried', int((~good[:i + 1]).sum()))
(OUT / 'probe.hdr').unlink()
np.savez(OUT / 'probes.npz', light=light, good=good, seen=seen, grid=grid, heights=np.array(heights), side=side, high=high, centre=centre, sun=sun,
         key=np.array([key.location.x, key.location.z, -key.location.y]), facing=np.array([-toward.x, -toward.z, toward.y])); say('DONE probes')
