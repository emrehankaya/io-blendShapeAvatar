"""A tiny binary container for named arrays, readable without any library from C++, Swift or Kotlin.

File: magic "AVPK", uint32 count, then per array:
    uint16 name length, name (utf-8), uint8 type (0 float32, 1 int32, 2 uint8),
    uint8 number of dimensions, uint32 per dimension, raw little-endian data.
"""
from __future__ import annotations

import struct
from pathlib import Path

import numpy as np

_TYPES = {0: np.dtype("<f4"), 1: np.dtype("<i4"), 2: np.dtype("u1")}


def _code(arr: np.ndarray) -> tuple[int, np.ndarray]:
    if arr.dtype == np.bool_ or arr.dtype == np.uint8:
        return 2, arr.astype(np.uint8)
    if np.issubdtype(arr.dtype, np.integer):
        return 1, arr.astype("<i4")
    return 0, arr.astype("<f4")


def write_pack(path: str | Path, arrays: dict[str, np.ndarray]) -> None:
    with open(path, "wb") as f:
        f.write(b"AVPK" + struct.pack("<I", len(arrays)))
        for name, arr in arrays.items():
            code, data = _code(np.asarray(arr))
            raw = name.encode()
            f.write(struct.pack("<H", len(raw)) + raw + struct.pack("<BB", code, data.ndim))
            f.write(struct.pack(f"<{data.ndim}I", *data.shape))
            f.write(np.ascontiguousarray(data).tobytes())


def read_pack(path: str | Path) -> dict[str, np.ndarray]:
    out = {}
    with open(path, "rb") as f:
        if f.read(4) != b"AVPK":
            raise ValueError(f"{path}: not a pack file")
        for _ in range(struct.unpack("<I", f.read(4))[0]):
            name = f.read(struct.unpack("<H", f.read(2))[0]).decode()
            code, ndim = struct.unpack("<BB", f.read(2))
            shape = struct.unpack(f"<{ndim}I", f.read(4 * ndim))
            dtype = _TYPES[code]
            out[name] = np.frombuffer(f.read(int(np.prod(shape)) * dtype.itemsize), dtype=dtype).reshape(shape).copy()
    return out
