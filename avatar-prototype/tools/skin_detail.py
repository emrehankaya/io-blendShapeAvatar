"""Skin where no picture reached it (the neck, the throat, the shoulders, the back of the head): the person's own skin
grain over the flat tone (README, "Boyun ve omuz derisi").

    skin_detail.py <avatar folder> [...] [--strength 1.5] [--seed 0]

The face's pictures reach the face; past their edge the avatar's skin is one smooth tone by place
(tools/avatar_from_video.py, tone_by_place), and a neck and shoulders without a single pore look like plastic. This
takes the grain of the person's own plain skin where the pictures reached it in full (forehead, cheeks, nose: no
beard, brow, eye or lip; of those only the forehead, as the cheeks carry the beard's shadow), and lays it over the
tone, at its true size in mm.

- Where from: the middle of the forehead, 8 mm inside its plain skin (INSIDE_MM), and of its patches the calmer 60 %:
  taken from the cheeks the grain laid stubble on the neck, and from the whole forehead the brows' and hairline's hairs
  (the user saw them as stains, 14 Dec 2026). The blotches, coarser than a hair, still come from all of the forehead.
- The grain: the skin's colour less its own blur (in log, so that it is a ratio: a pore darkens a pale and a tanned
  tone alike), what is finer than GRAIN_MM. Lighting and the face's shape are coarser and stay out of it.
- Laid down in patches of PATCH_MM, taken at random from the plain skin, each scaled to the size its place has on the
  texture (a texel of the shoulders covers more skin than one of the cheek), flipped at random, and blended so that
  the sum keeps the grain's strength (each patch's share squared sums to one: Heitz and Neyret's blending).
- Where it goes: as far as the pictures did not reach (M_Face_reached.u8), never on the painted hair
  (*_scalp_hair.u8); on the face's part and the back of the head's.

The job's textures become <part>_skin.rgba beside the avatar; skin.json keeps which textures they were made from, so
that running again starts from those and not from its own output.
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

import cv2
import numpy as np
from scipy.ndimage import binary_erosion

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
from avatarproto.render import DrawItem, render  # noqa: E402

STATIC = ROOT / "assets/core/render_ict"
GRAIN_MM = 3.0       # what is finer than this is grain
PATCH_MM = 9.0       # the patches' side
MOTTLE_MM = 14.0     # the blotches: between GRAIN_MM and this
MOTTLE_PATCH_MM = 30.0
MOTTLE_GAIN = 0.15   # of the forehead's blotches: they also hold its light and its lines; at full strength the neck
                     # came out spotted, and at 0.3 the user still saw stains
MOST_GRAIN = 0.020   # (log) no plain skin's grain is stronger (0.011 to 0.020 on ten people). Under a fringe the forehead carries the locks'
                     # shadows, twice as strong, and the neck came out mottled
INSIDE_MM = 8.0      # how far inside the plain forehead the grain is taken: away from the brows and the hairline


def part_ranges() -> dict[str, tuple[int, int]]:
    return {l.split()[0]: (int(l.split()[2]), int(l.split()[3])) for l in (STATIC / "parts.txt").read_text().splitlines() if l.strip()}


def texel_places(name: str, size: int, positions: np.ndarray):
    """Where each texel of a part's picture lies on the avatar (m), and which texels the part covers."""
    uv = np.fromfile(STATIC / "uvs.f32", "<f4").reshape(-1, 2).astype(np.float64)
    uv[:, 1] = 1 - uv[:, 1]
    index = np.fromfile(STATIC / "indices.u32", "<u4")
    first, count = part_ranges()[name]
    t = index[first:first + count].reshape(-1, 3)
    r = render([DrawItem(positions=positions[t], normals=np.zeros((len(t), 3, 3)), uvs=uv[t], tri_ids=np.arange(len(t), dtype=np.float32))],
               None, size=(size, size), uv_space=True)
    return r.position.astype(np.float64), r.mask


def eye_height(positions: np.ndarray) -> float:
    index = np.fromfile(STATIC / "indices.u32", "<u4")
    parts = part_ranges()
    return float(np.mean([positions[np.unique(index[parts[k][0]:parts[k][0] + parts[k][1]])][:, 1].mean()
                          for k in parts if k.endswith(":sclera")]))


def mm_per_texel(place: np.ndarray, mask: np.ndarray, size_px: int = 9):
    """How much skin a texel covers, along the picture's rows and columns (mm), smoothed; where unknown, the median."""
    out = []
    for axis in (1, 0):
        d = np.linalg.norm(np.diff(place, axis=axis), axis=2) * 1000
        ok = mask[:, 1:] & mask[:, :-1] if axis == 1 else mask[1:] & mask[:-1]
        d = np.where(ok, d, np.nan)
        d = np.pad(d, ((0, 0), (0, 1)) if axis == 1 else ((0, 1), (0, 0)), constant_values=np.nan)
        d[d > 5 * np.nanmedian(d)] = np.nan                                         # seams of the picture
        valid = np.isfinite(d)
        num = cv2.blur(np.where(valid, d, 0).astype(np.float32), (size_px, size_px))
        den = cv2.blur(valid.astype(np.float32), (size_px, size_px))
        out.append(np.where(den > 0.05, num / np.maximum(den, 1e-6), np.nanmedian(d)))
    return out[0], out[1]                                                           # along a row (x), along a column (y)


def grain_of(colour: np.ndarray, sigma_px: float) -> np.ndarray:
    log = np.log(colour.astype(np.float32) + 8.0)
    return log - cv2.GaussianBlur(log, (0, 0), sigma_px)


def plain_skin(colour: np.ndarray, reached: np.ndarray, mask: np.ndarray, hair: np.ndarray, px: int) -> np.ndarray:
    """Skin the pictures reached in full with nothing on it: as bright as the skin around (no beard, brow, lash,
    nostril), not red (no lip), not hair; well inside such skin."""
    lum = colour.astype(np.float32) @ np.array([0.2126, 0.7152, 0.0722], np.float32)
    around = cv2.GaussianBlur(lum, (0, 0), 6 * px)
    r, g, b = [colour[..., k].astype(np.float32) for k in range(3)]
    tone = np.median(colour[(reached > 0.98) & mask].reshape(-1, 3), axis=0).astype(np.float32)
    redder = (r / np.maximum(g, 1)) > 1.25 * tone[0] / max(tone[1], 1)
    keep = (reached > 0.99) & mask & (hair < 0.05) & (lum > 0.88 * around) & ~redder & (lum > 0.75 * (tone @ np.array([0.2126, 0.7152, 0.0722])))
    keep = binary_erosion(keep, iterations=max(2, px // 2))
    return keep


def lay_grain(target: np.ndarray, mmx: np.ndarray, mmy: np.ndarray, samples: list[np.ndarray], patch_mm: float, rng) -> np.ndarray:
    """Grain over the texels in `target`, from the sample patches (each patch_mm square)."""
    h, w = target.shape
    out = np.zeros((h, w, 3), np.float32)
    weight2 = np.zeros((h, w), np.float32)
    ys, xs = np.nonzero(target)
    if len(ys) == 0:
        return out
    # Patch centres: a grid in texels whose step follows the local texel size (half a patch), jittered.
    step = max(4, int(0.5 * patch_mm / float(np.median(np.maximum(mmx[target], 1e-3)))))
    cells = {}
    for y, x in zip(ys[::7], xs[::7]):
        cells.setdefault((y // step, x // step), (y, x))
    centres = list(cells.values())
    # Finer grid where the texels are small (the patches there are bigger in texels and need no more of them, but where
    # they are large the grid must be finer): walk each cell's own step.
    extra = []
    for (y, x) in centres:
        local = 0.5 * patch_mm / max(min(mmx[y, x], mmy[y, x]), 1e-3)
        if local < step * 0.75:
            k = int(np.ceil(step / local))
            for i in range(k):
                for j in range(k):
                    yy, xx = y + int((i - k / 2) * local), x + int((j - k / 2) * local)
                    if 0 <= yy < h and 0 <= xx < w and target[yy, xx]:
                        extra.append((yy, xx))
    centres += extra
    for (y, x) in centres:
        y = int(np.clip(y + rng.integers(-step // 3, step // 3 + 1), 0, h - 1))
        x = int(np.clip(x + rng.integers(-step // 3, step // 3 + 1), 0, w - 1))
        pw = max(4, int(round(patch_mm / max(mmx[y, x], 1e-3))))
        ph = max(4, int(round(patch_mm / max(mmy[y, x], 1e-3))))
        patch = samples[rng.integers(len(samples))]
        if rng.random() < 0.5:
            patch = patch[:, ::-1]
        if rng.random() < 0.5:
            patch = patch[::-1]
        patch = cv2.resize(np.ascontiguousarray(patch), (pw, ph), interpolation=cv2.INTER_AREA if pw < patch.shape[1] else cv2.INTER_CUBIC)
        win = np.outer(np.hanning(ph + 2)[1:-1], np.hanning(pw + 2)[1:-1]).astype(np.float32)
        y0, x0 = y - ph // 2, x - pw // 2
        ya, yb, xa, xb = max(y0, 0), min(y0 + ph, h), max(x0, 0), min(x0 + pw, w)
        if ya >= yb or xa >= xb:
            continue
        sl = (slice(ya - y0, yb - y0), slice(xa - x0, xb - x0))
        out[ya:yb, xa:xb] += win[sl][..., None] * patch[sl]
        weight2[ya:yb, xa:xb] += win[sl] ** 2
    # Where a single patch's edge is all there is, dividing by its small weight would make its edge a line.
    return out / np.sqrt(np.maximum(weight2, 0.3))[..., None]


def grain_tile(patches: list[np.ndarray], size: int, rng) -> np.ndarray:
    """A tile of grain with the patches' statistics and none of their shapes: random phases under the patches' mean
    spectrum, made the same in every direction, then given the patches' distribution of values (pores darken more than
    anything brightens) and their colour (each channel's share of the brightness)."""
    w = np.array([0.2126, 0.7152, 0.0722], np.float32)
    p = patches[0].shape[0]
    win = np.outer(np.hanning(p), np.hanning(p)).astype(np.float32)
    power = np.zeros((p, p), np.float64)
    for g in patches:
        l = g @ w
        power += np.abs(np.fft.fft2((l - l.mean()) * win)) ** 2
    power /= len(patches) * (win ** 2).sum()
    # Made the same in every direction: by distance from the centre of the spectrum, on the tile's own frequencies.
    fy, fx = np.meshgrid(np.fft.fftfreq(p), np.fft.fftfreq(p), indexing="ij")
    r = np.hypot(fy, fx).ravel()
    bins = np.linspace(0, 0.75, 60)
    which = np.digitize(r, bins)
    mean = np.array([power.ravel()[which == k].mean() if (which == k).any() else 0 for k in range(len(bins) + 1)])
    Fy, Fx = np.meshgrid(np.fft.fftfreq(size), np.fft.fftfreq(size), indexing="ij")
    amp = np.sqrt(np.interp(np.hypot(Fy, Fx), bins, mean[1:]))
    noise = np.real(np.fft.ifft2(np.fft.fft2(rng.standard_normal((size, size))) * amp)).astype(np.float32)
    # The patches' distribution of values, rank for rank.
    values = np.sort(np.concatenate([(g @ w).ravel() - (g @ w).mean() for g in patches]))
    values = np.clip(values, -2.2 * values.std(), 2.2 * values.std())       # no lone dark or bright speck
    order = np.argsort(noise.ravel())
    lum = np.empty(size * size, np.float32)
    lum[order] = values[np.linspace(0, len(values) - 1, size * size).astype(int)]
    lum = lum.reshape(size, size)
    # The colour: each channel against the brightness, a straight line through the patches' values.
    flat = np.concatenate([g.reshape(-1, 3) - g.reshape(-1, 3).mean(0) for g in patches])
    l = flat @ w
    share = (flat * l[:, None]).sum(0) / max(float((l * l).sum()), 1e-12)
    return lum[..., None] * share[None, None, :].astype(np.float32)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("avatars", type=Path, nargs="+")
    # The forehead's calm middle has fainter grain than the face's skin overall (0.011 against 0.016 in log on U2):
    # one and a half brings the neck to the face's.
    ap.add_argument("--strength", type=float, default=1.5)
    ap.add_argument("--seed", type=int, default=0)
    args = ap.parse_args()
    for avatar in args.avatars:
        avatar = avatar.resolve()
        job_path = avatar / "avatar.job"
        job = job_path.read_text().splitlines()
        record = avatar / "skin.json"
        made_from = json.loads(record.read_text()) if record.exists() else {}
        n = len(np.fromfile(STATIC / "uvs.f32", "<f4")) // 2
        positions = np.fromfile(avatar / "positions.f32", "<f4").reshape(n, 3).astype(np.float64)
        rng = np.random.default_rng(args.seed)
        lines = {}
        for k, line in enumerate(job):
            f = line.split()
            if f[:1] == ["part"] and f[1] in ("M_Face", "M_BackHead") and f[9] != "-":
                lines[f[1]] = (k, f)
        if "M_Face" not in lines:
            print(f"{avatar}: the face has no picture; nothing to do")
            continue

        def source_of(name):
            k, f = lines[name]
            return Path(made_from.get(name, f[9])), int(f[10])

        # The grain, from the face's plain skin.
        face_src, side = source_of("M_Face")
        face = np.fromfile(face_src, np.uint8).reshape(side, side, 4)
        place, mask = texel_places("M_Face", side, positions)
        mmx, mmy = mm_per_texel(place, mask)
        reached_file = avatar / "M_Face_reached.u8"
        reached = np.fromfile(reached_file, np.uint8).reshape(side, side) / 255.0 if reached_file.exists() else np.zeros((side, side))
        hair_file = face_src.with_name("M_Face_scalp_hair.u8")
        hair = np.fromfile(hair_file, np.uint8).reshape(side, side) / 255.0 if hair_file.exists() else np.zeros((side, side))
        plain = plain_skin(face[..., :3], reached, mask, hair, max(1, int(round(1.0 / float(np.median(mmx[mask]))))))
        # Only the forehead, from 15 mm over the eyes up: the cheeks and the lip's top carry the beard's shadow even
        # where shaven, and their grain laid on a neck and shoulders reads as stubble.
        eyes = eye_height(positions)
        plain &= place[..., 1] > eyes + 0.015
        # Only its middle: at its edges lie the brows' and the hairline's hairs, which laid on a neck read as stubble
        # (the user, 14 Dec 2026).
        forehead = plain.copy()                  # the blotches, coarser than a hair, come from all of it
        inner = binary_erosion(plain, iterations=int(round(INSIDE_MM / float(np.median(np.sqrt(mmx[plain] * mmy[plain]))))))
        if inner.sum() > 0.1 * plain.sum():
            plain = inner
        src_mm = float(np.median(np.sqrt(mmx[plain] * mmy[plain])))
        grain = grain_of(face[..., :3], GRAIN_MM / src_mm)
        p = int(round(PATCH_MM / src_mm))
        ys, xs = np.nonzero(plain)
        lum_grain = grain @ np.array([0.2126, 0.7152, 0.0722], np.float32)
        spread = float(lum_grain[plain].std())
        samples, odd = [], []
        for i in rng.permutation(len(ys)):
            y, x = ys[i] - p // 2, xs[i] - p // 2
            if y < 0 or x < 0 or y + p > side or x + p > side or not plain[y:y + p, x:x + p].all():
                continue
            g = lum_grain[y:y + p, x:x + p]
            # Patches with a highlight's spot (bright), a stray hair or a scar's line (a long dark stroke) carry
            # something a neck has not: left out. Pores are dark too, but small and many.
            if g.max() > 3.5 * spread or (g < -2.5 * spread).mean() > 0.04 or g.std() > 1.4 * spread:
                odd.append(i)
                continue
            samples.append(np.clip(grain[y:y + p, x:x + p], -3.0 * spread, 2.0 * spread).copy())
            if len(samples) >= 400:
                break
        if len(samples) < 20:
            print(f"{avatar}: too little plain skin for the grain ({len(samples)} patches); nothing written")
            continue
        # Of those, the calmer 60 %: a patch with a stray hair, a scar or a wrinkle varies more than one of pores alone.
        calm = np.argsort([float((g @ np.array([0.2126, 0.7152, 0.0722], np.float32)).std()) for g in samples])
        samples = [samples[i] for i in calm[:max(20, int(0.6 * len(samples)))]]
        strength = float(np.mean([s.std() for s in samples]))
        if strength > MOST_GRAIN:
            samples = [s * (MOST_GRAIN / strength) for s in samples]
            strength = MOST_GRAIN
        tile = grain_tile(samples, 1024, rng)
        samples = [tile[y:y + p, x:x + p] for y, x in rng.integers(0, 1024 - p, size=(400, 2))]
        # The blotches: the same, a band coarser, on a picture four times smaller.
        log = np.log(face[..., :3].astype(np.float32) + 8.0)
        band = cv2.GaussianBlur(log, (0, 0), GRAIN_MM / src_mm) - cv2.GaussianBlur(log, (0, 0), MOTTLE_MM / src_mm)
        small = cv2.resize(band, (side // 4, side // 4), interpolation=cv2.INTER_AREA)
        small_plain = cv2.resize(forehead.astype(np.uint8), (side // 4, side // 4), interpolation=cv2.INTER_NEAREST).astype(bool)
        q = int(round(MOTTLE_PATCH_MM / (4 * src_mm)))
        sy, sx = np.nonzero(small_plain)
        blotches = []
        for i in rng.permutation(len(sy)):
            y, x = sy[i] - q // 2, sx[i] - q // 2
            if 0 <= y and 0 <= x and y + q <= side // 4 and x + q <= side // 4 and small_plain[y:y + q, x:x + q].mean() > 0.9:
                blotches.append(small[y:y + q, x:x + q].copy())
            if len(blotches) >= 200:
                break
        mottle = []
        if len(blotches) >= 10:
            mtile = grain_tile(blotches, 512, rng)
            mottle = [mtile[y:y + q, x:x + q] for y, x in rng.integers(0, 512 - q, size=(200, 2))]
        print(f"{avatar.parent.name if avatar.name == 'avatar' else avatar.name}: grain from {plain.sum()} texels of plain skin ({src_mm:.3f} mm a texel), {len(samples)} patches "
              f"({len(odd)} left out), strength {strength:.3f} (log); blotches from {len(blotches)} patches of {MOTTLE_PATCH_MM:.0f} mm, "
              f"strength {float(np.mean([b.std() for b in blotches])) if blotches else 0:.3f}")

        for name in ("M_Face", "M_BackHead"):
            if name not in lines:
                continue
            src, size = source_of(name)
            pic = np.fromfile(src, np.uint8).reshape(size, size, 4)
            if name == "M_Face":
                pl, mk, mx, my, rch = place, mask, mmx, mmy, reached
            else:
                pl, mk = texel_places(name, size, positions)
                mx, my = mm_per_texel(pl, mk)
                rch = np.zeros((size, size))
            hf = src.with_name(f"{name}_scalp_hair.u8")
            hr = np.fromfile(hf, np.uint8).reshape(size, size) / 255.0 if hf.exists() else np.zeros((size, size))
            share = np.clip(1.0 - rch, 0, 1) * np.clip(1.0 - 2.0 * hr, 0, 1) * mk
            share = cv2.GaussianBlur(share.astype(np.float32), (0, 0), 2.0)
            target = share > 0.01
            wider = target | cv2.dilate(target.astype(np.uint8), np.ones((5, 5), np.uint8)).astype(bool)
            laid = lay_grain(wider, mx, my, samples, PATCH_MM, rng)
            if mottle:
                laid += MOTTLE_GAIN * lay_grain(wider, mx, my, mottle, MOTTLE_PATCH_MM, rng)
            log = np.log(pic[..., :3].astype(np.float32) + 8.0) + args.strength * share[..., None] * laid
            out = pic.copy()
            out[..., :3] = np.clip(np.exp(log) - 8.0, 0, 255).astype(np.uint8)
            dest = avatar / f"{name}_skin.rgba"
            dest.write_bytes(out.tobytes())
            made_from[name] = str(src)
            k, f = lines[name]
            f[9] = str(dest)
            job[k] = " ".join(f)
            print(f"  {name}: grain over {int(target.sum())} texels -> {dest.name}")
        record.write_text(json.dumps(made_from, indent=1))
        job_path.write_text("\n".join(job) + "\n")


if __name__ == "__main__":
    sys.exit(main())
