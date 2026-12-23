#!/usr/bin/env python3
"""Fetches models, textures and skies of polyhaven.com (all CC0) into assets/polyhaven/, where tools/places.py takes them from.

    fetch_polyhaven.py                      everything the five places are made of (PLACES, some 350 MB)
    fetch_polyhaven.py m:sofa_02 t:wood_floor@2k h:urban_street_04@4k ...

m: a model, t: a texture, h: a sky (panorama); @: its resolution (models 1k, textures 2k, skies 4k where not given).
What is already there in full is not fetched again."""
from __future__ import annotations

import concurrent.futures
import json
import sys
import urllib.request
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "assets/polyhaven"
FILES = "https://dl.polyhaven.org/"
MODELS = """CashRegister_01 Lantern_01 bar_chair_round_01 book_encyclopedia_set_01 cardboard_box_01 ceramic_vase_01 covered_car croissant
    dining_chair_02 dutch_ship_medium fire_hydrant gothic_statue hanging_industrial_lamp horse_statue_01 industrial_wall_sconce lifebuoy
    marble_bust_01 metal_trash_can mid_century_lounge_chair modern_ceiling_lamp_01 modern_coffee_table_01 modular_street_seating
    modular_urban_apartments_facade modular_wooden_pier namaqualand_boulder_02 ocean_buoy pachira_aquatica_01 potted_plant_01
    potted_plant_02 potted_plant_04 round_wooden_table_01 side_table_tall_01 sofa_02 standing_chalkboard_01 street_lamp_01 tea_set_01
    trashbag water_manhole_cover wine_bottles_01 wooden_barrels_01 wooden_bookshelf_worn wooden_crate_01 wooden_crate_02"""
TEXTURES = "asphalt_02 brushed_concrete concrete_pavers dark_wooden_planks herringbone_parquet red_brick_03 wood_floor"
SKIES = "blaubeuren_night the_sky_is_on_fire urban_street_04"
PLACES = [f"{kind}:{name}" for kind, names in (("m", MODELS), ("t", TEXTURES), ("h", SKIES)) for name in names.split()]
RESOLUTION = {"m": "1k", "t": "2k", "h": "4k"}


def get(url: str) -> bytes:
    return urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "asset-fetch/1.0"}), timeout=120).read()


def files(asked: str) -> list[tuple[str, Path, int]]:
    """(address, where to, bytes) of every file of `kind:name[@resolution]`."""
    kind, name = asked.split(":")
    name, _, resolution = name.partition("@")
    resolution = resolution or RESOLUTION[kind]
    there = json.loads(get("https://api.polyhaven.com/files/" + name))
    folder = OUT / name
    if kind == "h":
        sky = there["hdri"][resolution]["hdr"]
        return [(sky["url"], folder / f"{name}.hdr", sky["size"])]
    if kind == "t":
        maps = [(there[what][resolution]["jpg"], short) for what, short in (("Diffuse", "diff"), ("nor_gl", "nor"), ("Rough", "rough"))]
        return [(m["url"], folder / f"{short}.jpg", m["size"]) for m, short in maps]
    model = there["gltf"][resolution]["gltf"]
    found = [(model["url"], folder / f"{name}.gltf", model["size"])]
    for path, part in model["include"].items():
        if ".." in path or path.startswith("/"):
            raise ValueError(f"{name}: a file outside its folder: {path}")
        found.append((part["url"], folder / path, part["size"]))
    return found


def fetch(file: tuple[str, Path, int]) -> int:
    url, to, size = file
    if to.exists() and to.stat().st_size == size:
        return 0
    if not url.startswith(FILES):
        raise ValueError(f"not Poly Haven's: {url}")
    data = get(url)
    if len(data) != size:
        raise ValueError(f"{url}: {len(data)} bytes instead of {size}")
    to.parent.mkdir(parents=True, exist_ok=True)
    to.write_bytes(data)
    return size


def main() -> None:
    asked = sys.argv[1:] or PLACES
    if any(a[:2] not in ("m:", "t:", "h:") for a in asked):
        raise SystemExit(__doc__)
    with concurrent.futures.ThreadPoolExecutor(12) as pool:
        wanted = [f for found in pool.map(files, asked) for f in found]
        print(f"{len(wanted)} files, {sum(f[2] for f in wanted) >> 20} MB", flush=True)
        print(f"fetched {sum(pool.map(fetch, wanted)) >> 20} MB")


if __name__ == "__main__":
    main()
