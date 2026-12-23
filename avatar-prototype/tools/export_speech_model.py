"""Writes the lip-sync model (Core ML `mel2blendshape.mlpackage`) as a pack the shared C++ core can run.

    .venv-convert/bin/python tools/export_speech_model.py [model.mlpackage | model folder] [blendshape_names.json] [out.pack]

Two kinds of network. The ones until 17 Dec 2026 look at 16 mel frames as at a picture, afresh for every video frame, and are
read from the Core ML file. A causal one (tcb3, 23 Dec 2026; README, "Yeni konuşma modeli: tcb3") comes as a folder with its
weights (tcn_weights.npz, config.json) beside the Core ML file, and is written as steps that each mel frame goes through once.

The Core ML file is the only form of the model there is, and Core ML does not run on Android.
The network is small and plain (convolutions, per-channel scale and shift, dense layers), so
instead of converting it to another runtime's format its weights are copied out and
core/src/speech.cpp runs the same steps itself. The pack holds:

    program   uint8   text, one step per line (see STEPS below); weights are named by step number
    names     uint8   text, the model's output names, one per line
    s{i}_w, s{i}_b    float32 weights of step i

Run with the conversion environment (it has coremltools). `--check` also runs Core ML on random
input and on the steps as written here (numpy), and prints the largest difference.
"""
import json
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from avatarproto.pack import write_pack  # noqa: E402

# STEPS the C++ side understands:
#   conv <stride_h> <stride_w> same|valid     weight [out, in, kh, kw], bias [out]; "same" pads like TensorFlow (extra at the end)
#   relu | sigmoid | flatten
#   scale / shift                              per channel, weight [channels]
#   linear                                     weight [out, in], bias [out]


def load_program(path):
    import coremltools as ct
    from coremltools.converters.mil.frontend.milproto.load import load as load_mil

    model = ct.models.MLModel(str(path), skip_model_load=True)
    spec = model.get_spec()
    if spec.WhichOneof("Type") != "mlProgram":
        raise SystemExit("expected an ML program; this model is a " + spec.WhichOneof("Type"))
    return load_mil(spec, spec.specificationVersion, model.weights_dir), spec


def steps_of(prog):
    """The model as a straight list of steps; stops with an explanation at anything unexpected."""
    fn = prog.functions["main"]
    (input_name, input_var), = fn.inputs.items()
    if tuple(input_var.shape) != (1, 80, 16, 1):
        raise SystemExit(f"expected input [1, 80, 16, 1] (mel, time), got {input_var.shape}")
    steps, arrays = [], {}
    current = input_var          # the value the next step must consume: the model has to be one chain
    layout = "nhwc"              # how `current` is laid out; the C++ side keeps everything channels-first

    def value(op, key):
        v = op.inputs[key].val
        if v is None:
            raise SystemExit(f"{op.op_type}: input '{key}' is not a constant")
        return np.asarray(v)

    for op in fn.operations:
        kind = op.op_type
        if kind == "const":
            continue
        x = op.inputs.get("x")
        if x is not current:
            raise SystemExit(f"{kind} '{op.name}' does not continue the chain; the model is not a simple sequence")
        current = op.outputs[0]
        i = len(steps)
        if kind == "cast":
            continue                                             # fp16 <-> fp32 only
        if kind == "transpose":
            perm = tuple(int(p) for p in value(op, "perm"))
            if perm == (0, 3, 1, 2) and layout == "nhwc":
                layout = "nchw"
            elif perm == (0, 2, 3, 1) and layout == "nchw":
                if tuple(current.shape[1:3]) != (1, 1):
                    raise SystemExit("transpose back to channels-last on an image larger than 1x1 is not supported")
                # 1x1 image: the order of the values does not change, nothing to do
            else:
                raise SystemExit(f"unsupported transpose {perm}")
        elif kind == "conv":
            if int(value(op, "groups")) != 1 or tuple(value(op, "dilations")) != (1, 1):
                raise SystemExit("grouped or dilated convolutions are not supported")
            pad_type = str(value(op, "pad_type"))
            if pad_type not in ("same", "valid"):
                raise SystemExit(f"unsupported padding '{pad_type}'")
            sh, sw = (int(s) for s in value(op, "strides"))
            arrays[f"s{i}_w"] = value(op, "weight").astype(np.float32)
            arrays[f"s{i}_b"] = value(op, "bias").astype(np.float32)
            steps.append(f"conv {sh} {sw} {pad_type}")
        elif kind in ("mul", "add"):
            y = value(op, "y").astype(np.float32).reshape(-1)
            if y.size != current.shape[-1] and y.size != 1:
                raise SystemExit(f"{kind}: constant of {y.size} values against shape {current.shape}")
            arrays[f"s{i}_w"] = y
            steps.append("scale" if kind == "mul" else "shift")
        elif kind == "reshape":
            shape = tuple(int(s) for s in value(op, "shape"))
            if len(shape) != 2 or shape[0] != 1:
                raise SystemExit(f"unsupported reshape to {shape}")
            steps.append("flatten")
        elif kind == "linear":
            arrays[f"s{i}_w"] = value(op, "weight").astype(np.float32)
            arrays[f"s{i}_b"] = value(op, "bias").astype(np.float32)
            steps.append("linear")
        elif kind in ("relu", "sigmoid"):
            steps.append(kind)
        else:
            raise SystemExit(f"unsupported operation '{kind}'")
    if current not in fn.outputs:
        raise SystemExit("the chain does not end at the model's output")
    return input_name, steps, arrays


def run_steps(steps, arrays, chunk):
    """The same steps in numpy (float32). chunk: [80 mel, 16 time]."""
    x = chunk.astype(np.float32)[None]                           # [channels, height (mel), width (time)]
    for i, step in enumerate(steps):
        parts = step.split()
        if parts[0] == "conv":
            w, b = arrays[f"s{i}_w"], arrays[f"s{i}_b"]
            sh, sw = int(parts[1]), int(parts[2])
            kh, kw = w.shape[2:]
            _, h, wd = x.shape
            if parts[3] == "same":
                oh, ow = -(-h // sh), -(-wd // sw)
                ph, pw = max((oh - 1) * sh + kh - h, 0), max((ow - 1) * sw + kw - wd, 0)
                x = np.pad(x, ((0, 0), (ph // 2, ph - ph // 2), (pw // 2, pw - pw // 2)))
            else:
                oh, ow = (h - kh) // sh + 1, (wd - kw) // sw + 1
            out = np.empty((w.shape[0], oh, ow), np.float32)
            for r in range(oh):
                for c in range(ow):
                    out[:, r, c] = np.tensordot(w, x[:, r * sh:r * sh + kh, c * sw:c * sw + kw], 3) + b
            x = out
        elif parts[0] == "relu":
            x = np.maximum(x, 0)
        elif parts[0] == "sigmoid":
            x = 1 / (1 + np.exp(-x))
        elif parts[0] == "flatten":
            x = x.reshape(-1)
        elif parts[0] == "scale":
            x = x * arrays[f"s{i}_w"].reshape((-1,) + (1,) * (x.ndim - 1))
        elif parts[0] == "shift":
            x = x + arrays[f"s{i}_w"].reshape((-1,) + (1,) * (x.ndim - 1))
        elif parts[0] == "linear":
            x = arrays[f"s{i}_w"] @ x + arrays[f"s{i}_b"]
    return x


# The steps of a causal network (core/src/speech.cpp, Causal):
#   conv1d <apart>     weight [out, reach, in], the oldest frame first, bias [out]: a sum over `reach` mel frames `apart` apart
#   gelu | keep | add  keep: remember the values; add: add the remembered ones
#   scale              per channel
#   at_most <a> <b>    value a is at most value b
#   limit              to 0..1
# and `causal` [3]: mel frames it hears back, how many past a video frame's own it is read at, the mel value of silence.


def causal_program(folder, names):
    """The network of the maker's tcn_numpy.py (Model.columns and Model.finish) as steps; its outputs in the order of `names`."""
    about = json.loads((folder / "config.json").read_text())
    weights = np.load(folder / "tcn_weights.npz")
    shapes = about["model_shapes"]
    n = len(shapes)
    steps, arrays = [], {}

    def step(line, w=None, b=None):
        if w is not None:
            arrays[f"s{len(steps)}_w"] = np.ascontiguousarray(w, np.float32)
        if b is not None:
            arrays[f"s{len(steps)}_b"] = np.ascontiguousarray(b, np.float32)
        steps.append(line)

    def conv(name, apart=1, first=None):
        w, b = weights[name + ".w"].transpose(0, 2, 1), weights[name + ".b"]
        step(f"conv1d {apart}", w[:first], b[:first])

    conv("inp")
    for i, apart in enumerate(about["dilations"]):
        step("keep")
        conv(f"b{i}.conv1", apart)
        step("gelu")
        conv(f"b{i}.conv2")
        step("add")
        step("gelu")
    conv("out", first=n)
    step("scale", np.array([about["gain"] * about["shape_gain"].get(s, 1.0) for s in shapes]))
    if about["close_cap"]:
        step(f"at_most {shapes.index('mouthClose')} {shapes.index('jawOpen')}")
    step("limit")
    place = np.zeros((len(names), 1, n))                         # the outputs it does not move stay 0
    for k, s in enumerate(shapes):
        place[names.index(s), 0, k] = 1
    step("conv1d 1", place, np.zeros(len(names)))
    arrays["causal"] = np.array([about["window"], about["read_offset"], about["silence"]], np.float32)
    return steps, arrays


def main_causal(folder, names_path, out_path):
    names = json.loads(names_path.read_text())["blendshape_names"]
    theirs = json.loads((folder / "blendshape_names.json").read_text())["blendshape_names"]
    if [t[0].lower() + t[1:] for t in theirs] != names:
        raise SystemExit(f"{names_path.name} is not in the model's order")
    steps, arrays = causal_program(folder, names)
    pack = dict(arrays, program=np.frombuffer("\n".join(steps).encode(), np.uint8), names=np.frombuffer("\n".join(names).encode(), np.uint8))
    out_path.parent.mkdir(parents=True, exist_ok=True)
    write_pack(out_path, pack)
    print(f"{out_path}: causal, {len(steps)} steps, {sum(a.size for a in arrays.values())} weights, {len(names)} outputs, {out_path.stat().st_size / 1e6:.2f} MB")


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    model_path = Path(args[0]) if len(args) > 0 else ROOT / "ios-capture/Resources/mel2blendshape.mlpackage"
    names_path = Path(args[1]) if len(args) > 1 else ROOT / "ios-capture/Resources/blendshape_names.json"
    out_path = Path(args[2]) if len(args) > 2 else ROOT / "assets/core/speech_model.pack"

    if (model_path / "tcn_weights.npz").exists():
        return main_causal(model_path, names_path, out_path)
    prog, _ = load_program(model_path)
    input_name, steps, arrays = steps_of(prog)
    names = json.loads(names_path.read_text())["blendshape_names"]
    width = run_steps(steps, arrays, np.zeros((80, 16), np.float32)).size
    if len(names) < width:
        raise SystemExit(f"the model gives {width} values but {names_path.name} has {len(names)} names")
    pack = dict(arrays)
    pack["program"] = np.frombuffer("\n".join(steps).encode(), np.uint8)
    pack["names"] = np.frombuffer("\n".join(names[:width]).encode(), np.uint8)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    write_pack(out_path, pack)
    weights = sum(a.size for a in arrays.values())
    print(f"{out_path}: {len(steps)} steps, {weights} weights, {width} outputs, {out_path.stat().st_size / 1e6:.2f} MB")
    for i, s in enumerate(steps):
        shape = arrays.get(f"s{i}_w")
        print(f"  {i:2d} {s}" + (f"  {list(shape.shape)}" if shape is not None else ""))

    if "--check" in sys.argv:
        import coremltools as ct

        model = ct.models.MLModel(str(model_path), compute_units=ct.ComputeUnit.CPU_ONLY)
        rng = np.random.default_rng(0)
        worst = 0.0
        for _ in range(20):
            chunk = rng.uniform(-7.5, 7.5, (80, 16)).astype(np.float32)
            ref = np.asarray(list(model.predict({input_name: chunk[None, :, :, None]}).values())[0]).reshape(-1)
            worst = max(worst, float(np.abs(run_steps(steps, arrays, chunk) - ref).max()))
        print(f"check: 20 random inputs, largest difference from Core ML (CPU) {worst:.5f}")


if __name__ == "__main__":
    main()
