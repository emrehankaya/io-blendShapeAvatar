"""Converts the DAViD normal model (ONNX) to Core ML for the phone.

    .venv-convert/bin/python tools/convert_david_coreml.py [--precision 16|32]

ONNX -> PyTorch (onnx2torch) -> traced -> Core ML (coremltools). The batch size is fixed to 1
and the input stays what avatarproto/normals.py feeds the ONNX model: 1 x 3 x 512 x 512,
BGR, values 0..1. Writes assets/models/david_normal.mlpackage and checks the result against
reference outputs saved from ONNX Runtime (out/david/ref_*.npy).
"""
from __future__ import annotations

import argparse
import sys
import time
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent


def angle_error(a: np.ndarray, b: np.ndarray):
    """Angle in degrees between two (N,3,H,W) normal maps, per pixel, where both are usable."""
    la, lb = np.linalg.norm(a, axis=1), np.linalg.norm(b, axis=1)
    ok = (la > 0.5) & (lb > 0.5)
    cos = (a * b).sum(1) / np.maximum(la * lb, 1e-9)
    return np.degrees(np.arccos(np.clip(cos[ok], -1, 1)))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--precision", type=int, choices=(16, 32), default=16)
    ap.add_argument("--out", default="assets/models/david_normal.mlpackage")
    args = ap.parse_args()
    import coremltools as ct
    import onnx
    import torch
    from onnx2torch import convert

    src = ROOT / "assets/models/david_normal_vitb16_384.onnx"
    model = onnx.load(str(src))
    for value in list(model.graph.input) + list(model.graph.output):          # fixed batch of one
        value.type.tensor_type.shape.dim[0].ClearField("dim_param")
        value.type.tensor_type.shape.dim[0].dim_value = 1
    print("ops:", sorted({n.op_type for n in model.graph.node}))
    t = time.time()
    net = convert(model).eval()
    print(f"onnx -> torch in {time.time() - t:.1f} s")

    x_ref = np.load(ROOT / "out/david/ref_input.npy")
    y_ref = np.load(ROOT / "out/david/ref_output.npy")
    with torch.no_grad():
        y_torch = net(torch.from_numpy(x_ref[:1])).numpy()
    e = angle_error(y_torch, y_ref[:1])
    print(f"torch vs onnxruntime: mean {e.mean():.4f} deg, max {e.max():.3f} deg")

    with torch.no_grad():
        traced = torch.jit.trace(net, torch.from_numpy(x_ref[:1]), check_trace=False)
    t = time.time()
    ml = ct.convert(traced, inputs=[ct.TensorType(name="image", shape=(1, 3, 512, 512))],
                    outputs=[ct.TensorType(name="normals")], convert_to="mlprogram",
                    compute_precision=ct.precision.FLOAT16 if args.precision == 16 else ct.precision.FLOAT32,
                    minimum_deployment_target=ct.target.iOS17)
    out = ROOT / args.out
    ml.save(str(out))
    size = sum(f.stat().st_size for f in out.rglob("*") if f.is_file()) / 1e6
    print(f"torch -> coreml in {time.time() - t:.1f} s; {out} is {size:.0f} MB")

    for units in (ct.ComputeUnit.CPU_ONLY, ct.ComputeUnit.CPU_AND_GPU, ct.ComputeUnit.ALL):
        try:
            t = time.time()
            m = ct.models.MLModel(str(out), compute_units=units)
            load = time.time() - t
            ys, times = [], []
            for i in range(len(x_ref)):
                t = time.time()
                ys.append(m.predict({"image": x_ref[i:i + 1]})["normals"])
                times.append(time.time() - t)
            e = angle_error(np.concatenate(ys), y_ref)
            print(f"  {units.name:12s} load {load:5.1f} s, run {min(times) * 1000:5.0f} ms; vs onnxruntime: mean {e.mean():.3f} deg, "
                  f"95% {np.percentile(e, 95):.3f} deg, max {e.max():.2f} deg")
        except Exception as err:      # a compute unit that cannot build the model should not hide the others
            print(f"  {units.name:12s} failed: {str(err)[:200]}")


if __name__ == "__main__":
    sys.exit(main())
