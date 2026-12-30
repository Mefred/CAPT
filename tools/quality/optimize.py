"""Optional CPU cache for the three most expensive transformer graphs."""

import json
from pathlib import Path
from tempfile import TemporaryDirectory

from .models import HASHES, digest, missing

GRAPHS = ("xlsr12_A_fp16", "xlsr12_B_fp16", "dit")
CACHE = "int8-v1"


def optimized(folder):
    cache = folder / CACHE
    index = cache / "index.json"
    if not index.is_file():
        raise ValueError("Run python -m tools.quality optimize before using cpu-int8")
    entries = json.loads(index.read_text())
    paths = {}
    for k in GRAPHS:
        name = k + ".onnx"
        path = cache / name
        if not path.is_file() or entries.get(name) != [HASHES[name], digest(path)]:
            raise ValueError(f"Rebuild the CPU cache for {name} with optimize")
        paths[k] = path
    return paths


def prepare_xlsr(src, out):
    """Promote the pinned FP16 export and fold transposes on constant matrices."""
    import onnx
    from onnx import TensorProto, numpy_helper

    model = onnx.load(src)
    graph = model.graph

    def promote(tensor):
        if tensor.data_type == TensorProto.FLOAT16:
            array = numpy_helper.to_array(tensor).astype("float32")
            tensor.CopyFrom(numpy_helper.from_array(array, name=tensor.name))

    weights = {w.name: w for w in graph.initializer}
    for w in weights.values():
        promote(w)
    for v in [*graph.input, *graph.output, *graph.value_info]:
        t = v.type.tensor_type
        if t.elem_type == TensorProto.FLOAT16:
            t.elem_type = TensorProto.FLOAT
    for node in list(graph.node):
        for attr in node.attribute:
            if attr.type == onnx.AttributeProto.TENSOR:
                promote(attr.t)
            if (
                node.op_type == "Cast"
                and attr.name == "to"
                and attr.i == TensorProto.FLOAT16
            ):
                attr.i = TensorProto.FLOAT
        if node.op_type == "Transpose" and node.input[0] in weights:
            # The two pinned XLS-R graphs store each linear projection transposed.
            # Dynamic quantization only recognizes a constant right operand.
            weight = weights[node.input[0]]
            array = numpy_helper.to_array(weight)
            if array.ndim != 2 or any(
                list(a.ints) != [1, 0] for a in node.attribute if a.name == "perm"
            ):
                raise ValueError("Unexpected XLS-R weight layout")
            weight.CopyFrom(
                numpy_helper.from_array(array.T.copy(), name=node.output[0])
            )
            graph.node.remove(node)
    onnx.save(model, out)


def optimize(folder):
    if missing(folder):
        raise ValueError("Install the verified models first")
    from onnxruntime.quantization import QuantType, quantize_dynamic

    cache = folder / CACHE
    cache.mkdir(exist_ok=True)
    with TemporaryDirectory(dir=cache) as temp:
        stage = Path(temp)
        entries = {}
        for key in GRAPHS:
            name = key + ".onnx"
            source = folder / name
            if key.startswith("xlsr"):
                prepare_xlsr(source, stage / "float.onnx")
                source = stage / "float.onnx"
            print(f"Optimizing {key} for CPU", flush=True)
            quantize_dynamic(
                str(source),
                str(stage / name),
                op_types_to_quantize=["MatMul"],
                weight_type=QuantType.QInt8,
            )
            entries[name] = [HASHES[name], digest(stage / name)]
        (stage / "index.json").write_text(json.dumps(entries, indent=2))
        for name in [*entries, "index.json"]:
            (stage / name).replace(cache / name)
