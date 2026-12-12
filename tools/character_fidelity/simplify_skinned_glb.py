"""Reorder or reduce selected skinned triangles without resampling vertex attributes."""

import argparse
from collections import Counter
import ctypes
import hashlib
import json
from pathlib import Path

import numpy as np

from glb_io import read_glb, unique_named, write_glb


COMPONENTS = {5120: "i1", 5121: "u1", 5122: "<i2", 5123: "<u2", 5125: "<u4", 5126: "<f4"}
WIDTHS = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}
METRIC = {"TEXCOORD_0": (.55, .55), "NORMAL": (.09,) * 3,
          "TANGENT": (.055, .055, .055, .3), "COLOR_0": (.025,) * 4}


def load_optimizer(path):
    # Use an explicit local library, never search the input model's directory.
    lib = ctypes.CDLL(str(path.resolve(strict=True)))
    pointer, size = ctypes.c_void_p, ctypes.c_size_t
    lib.meshopt_simplifyWithAttributes.argtypes = [
        pointer, pointer, size, pointer, size, size, pointer, size, pointer,
        size, pointer, size, ctypes.c_float, ctypes.c_uint, ctypes.POINTER(ctypes.c_float)]
    lib.meshopt_simplifyWithAttributes.restype = size
    lib.meshopt_optimizeVertexCache.argtypes = [pointer, pointer, size, size]
    lib.meshopt_optimizeVertexCache.restype = None
    return lib


def at(items, index):
    if type(index) is not int or not 0 <= index < len(items):
        raise ValueError("Invalid glTF index")
    return items[index]


def array(document, data, index):
    item = at(document["accessors"], index)
    view = at(document["bufferViews"], item["bufferView"])
    if "sparse" in item or "byteStride" in view or view["buffer"] != 0:
        raise ValueError("Requires dense, tightly packed accessors in the embedded buffer")
    width = WIDTHS[item["type"]]
    dtype = np.dtype(COMPONENTS[item["componentType"]])
    offset = item.get("byteOffset", 0)
    count = item["count"]
    start = view.get("byteOffset", 0) + offset
    if (count <= 0 or offset < 0 or start % dtype.itemsize or
            offset + width * count * dtype.itemsize > view["byteLength"]):
        raise ValueError(f"Accessor {index} exceeds its view")
    return np.frombuffer(data, dtype, count * width, start).reshape(count, width)


def components(positions, triangles):
    # The optimizer can collapse across duplicated positions on UV seams.
    _, weld = np.unique(positions, axis=0, return_inverse=True)
    weld = weld.ravel()
    faces = weld[triangles]
    roots = np.arange(weld.max() + 1)
    while True:
        before = roots.copy()
        labels = before[faces]
        lowest = labels.min(axis=1)
        for corners in labels.T:
            np.minimum.at(roots, corners, lowest)
        roots = roots[roots]
        if np.array_equal(roots, before):
            return roots[weld], weld


def skin_metric(position, triangles, joints, weights, limit):
    # Encode weights by joint, independent of which of the four slots holds it.
    # Reuse columns between disconnected pieces. Lock pieces with larger palettes.
    island, weld = components(position, triangles)
    vertex, slot = np.nonzero(weights > 0)
    value = weights[vertex, slot]
    bone = joints[vertex, slot]
    keys, lookup = np.unique((island[vertex].astype("i8") << 32) + bone, return_inverse=True)
    _, start, count = np.unique(keys >> 32, return_index=True, return_counts=True)
    column = (np.arange(len(keys)) - np.repeat(start, count))[lookup]
    fits = np.repeat(count, count)[lookup] <= limit
    locks = np.zeros(len(position), dtype="u1")
    locks[vertex[~fits]] = 1
    channels = np.zeros((len(position), min(limit, count.max())), dtype="f4")
    np.add.at(channels, (vertex[fits], column[fits]), value[fits])

    # One locked vertex can lose its last incident triangle. Protect a whole
    # face for each peak joint influence and the broadest face of each piece.
    _, ids = np.unique(bone, return_inverse=True)
    peak = np.zeros(ids.max() + 1, dtype="f4")
    np.maximum.at(peak, ids, value)
    strongest = np.full(len(peak), len(position))
    np.minimum.at(strongest, ids, np.where(value == peak[ids], vertex, len(position)))
    first = np.full(len(position), triangles.size)
    np.minimum.at(first, triangles.ravel(), np.arange(triangles.size))
    locks[triangles[first[strongest] // 3]] = 1

    a, b, c = position[triangles.T]
    area = np.linalg.norm(np.cross(b - a, c - a), axis=1)
    root = island[triangles[:, 0]]
    largest = np.zeros(len(position), dtype="f4")
    np.maximum.at(largest, root, area)
    chosen = np.full(len(position), len(triangles))
    np.minimum.at(chosen, root, np.where(area == largest[root], np.arange(len(triangles)), len(triangles)))
    locks[triangles[chosen[chosen < len(triangles)]]] = 1
    shared = np.zeros_like(locks)
    np.maximum.at(shared, weld, locks)
    return channels, shared[weld], island


def cache_order(lib, triangles, vertex_count):
    faces = np.ascontiguousarray(triangles, dtype="u4").reshape(-1, 3)
    ordered = np.empty_like(faces)
    lib.meshopt_optimizeVertexCache(ordered.ctypes.data, faces.ctypes.data, faces.size, vertex_count)
    # Compare whole oriented faces, including multiplicity, before narrowing indices.
    if not np.array_equal(np.sort(faces.view("V12").ravel()), np.sort(ordered.view("V12").ravel())):
        raise ValueError("Cache optimization changed the triangle set")
    return ordered.reshape(-1, 1)


def simplify(lib, attrs, triangles, ratio, error):
    position = attrs["POSITION"]
    joints = attrs["JOINTS_0"]
    weights = attrs["WEIGHTS_0"]
    faces = np.ascontiguousarray(triangles, dtype="u4")
    columns, scales = [], []
    for name, factors in METRIC.items():
        if name in attrs:
            for values, factor in zip(attrs[name].T, factors):
                if np.ptp(values) > 0:
                    columns.append(values)
                    scales.append(factor)
    skin, locks, islands = skin_metric(position, faces, joints, weights, 32 - len(scales))
    metric = np.ascontiguousarray(np.column_stack([*columns, skin]), dtype="f4")
    scales = np.array(scales + [.15] * skin.shape[1], dtype="f4")
    out = np.empty(faces.size, dtype="u4")
    achieved = ctypes.c_float()
    regularize = 1 << 4  # meshopt_SimplifyRegularize (meshoptimizer 1.0)
    n = lib.meshopt_simplifyWithAttributes(
        out.ctypes.data, faces.ctypes.data, faces.size, position.ctypes.data, len(position),
        position.strides[0], metric.ctypes.data, metric.strides[0], scales.ctypes.data,
        len(scales), locks.ctypes.data, 3 * max(1, int(len(faces) * ratio)), error,
        regularize, ctypes.byref(achieved))
    if not 0 < n <= out.size or n % 3 or out[:n].max() >= len(position):
        raise ValueError("Invalid result from meshoptimizer")
    if n == faces.size:
        return np.arange(len(position)), triangles, 0.0
    ordered = cache_order(lib, out[:n], len(position))
    keep, remap = np.unique(ordered.ravel(), return_inverse=True)
    if not np.array_equal(np.unique(islands), np.unique(islands[keep])):
        raise ValueError("Reduction removed an entire connected component")

    def peaks(j, w):
        result = np.zeros(int(joints.max()) + 1, dtype="f4")
        np.maximum.at(result, j, w)
        return result

    if not np.array_equal(peaks(joints, weights), peaks(joints[keep], weights[keep])):
        raise ValueError("Reduction lost an animated joint's peak influence")
    return keep, remap.reshape(-1, 1).astype(triangles.dtype), achieved.value


def references(document):
    for mesh in document["meshes"]:
        for primitive in mesh["primitives"]:
            if "targets" in primitive:
                raise ValueError("Morph targets require a separate reduction workflow")
            if "indices" in primitive:
                yield primitive, "indices"
            for key in primitive["attributes"]:
                yield primitive["attributes"], key
    for skin in document.get("skins", ()):
        if "inverseBindMatrices" in skin:
            yield skin, "inverseBindMatrices"
    for animation in document.get("animations", ()):
        for sampler in animation["samplers"]:
            yield sampler, "input"
            yield sampler, "output"


def compact(items, refs):
    used = sorted({container[key] for container, key in refs})
    if used and (used[0] < 0 or used[-1] >= len(items)):
        raise ValueError("Invalid glTF index")
    remap = {old: new for new, old in enumerate(used)}
    for container, key in refs:
        container[key] = remap[container[key]]
    return used, [items[i] for i in used]


def repack(document, data, replacements):
    # Preserve indices of nodes, skins and materials. Exporters can leave
    # obsolete meshes and overlapping slices of the same vertex buffer.
    nodes = [(n, "mesh") for n in document["nodes"] if "mesh" in n]
    _, document["meshes"] = compact(document["meshes"], nodes)
    used, accessors = compact(document["accessors"], list(references(document)))
    views, binary = [], bytearray()

    def add(view, payload):
        binary.extend(b"\0" * (-len(binary) % 4))
        views.append({**view, "byteOffset": len(binary), "byteLength": len(payload)})
        binary.extend(payload)
        return len(views) - 1

    for image in document.get("images", ()):
        view = at(document["bufferViews"], image["bufferView"])
        start = view.get("byteOffset", 0)
        image["bufferView"] = add(view, data[start:start + view["byteLength"]])
    for index, item in zip(used, accessors):
        view = document["bufferViews"][item["bufferView"]]
        if index in replacements:
            values = replacements[index]
            item["count"] = len(values)
            if "min" in item:
                item["min"] = values.min(axis=0).tolist()
            if "max" in item:
                item["max"] = values.max(axis=0).tolist()
        else:
            values = array(document, data, index)
        item["bufferView"] = add(view, values.tobytes())
        item.pop("byteOffset", None)
    document["accessors"], document["bufferViews"] = accessors, views
    document["buffers"][0]["byteLength"] = len(binary)
    return binary


def inputs(document, data, node, primitive):
    if (primitive.get("mode", 4) != 4 or "indices" not in primitive or "skin" not in node or
            "material" in primitive and at(document["materials"], primitive["material"]).get(
                "alphaMode", "OPAQUE") not in ("MASK", "OPAQUE")):
        raise ValueError("Expected a skinned, indexed opaque or masked triangle mesh")
    attributes = primitive["attributes"]
    required = {"POSITION", "JOINTS_0", "WEIGHTS_0"}
    if not required <= attributes.keys() or attributes.keys() - required - METRIC.keys():
        raise ValueError("Requires one skin set and at most one UV and color set")
    raw = {name: array(document, data, i) for name, i in attributes.items()}
    size = len(raw["POSITION"])
    shapes = {"POSITION": (3,), "NORMAL": (3,), "TANGENT": (4,), "TEXCOORD_0": (2,),
              "COLOR_0": (3, 4), "JOINTS_0": (4,), "WEIGHTS_0": (4,)}
    decoded = {}
    for name, values in raw.items():
        normalized = document["accessors"][attributes[name]].get("normalized", False)
        if len(values) != size or values.shape[1] not in shapes[name] or not np.isfinite(values).all():
            raise ValueError(f"Invalid vertex data for {name}")
        if values.dtype == np.float32 and not normalized and name != "JOINTS_0":
            decoded[name] = values
        elif values.dtype in (np.uint8, np.uint16) and name == "JOINTS_0" and not normalized:
            decoded[name] = values
        elif values.dtype in (np.uint8, np.uint16) and normalized and name in ("TEXCOORD_0", "COLOR_0", "WEIGHTS_0"):
            decoded[name] = values.astype("f4") / np.iinfo(values.dtype).max
        else:
            raise ValueError(f"Unsupported vertex encoding for {name}")
    weights = decoded["WEIGHTS_0"]
    if (raw["JOINTS_0"].max() >= len(at(document["skins"], node["skin"])["joints"]) or
            weights.min() < 0 or not np.allclose(weights.sum(axis=1), 1, atol=.001)):
        raise ValueError("Invalid joint palette or weights")
    indices = array(document, data, primitive["indices"])
    if (document["accessors"][primitive["indices"]].get("normalized", False) or
            indices.dtype not in (np.uint8, np.uint16, np.uint32) or indices.shape[1] != 1 or
            len(indices) % 3 or indices.max() >= size or len(np.unique(indices)) != size):
        raise ValueError("Requires valid triangles using every source vertex")
    return raw, decoded, indices.reshape(-1, 3)


def reduce_model(source, output, plan, library):
    payload = source.read_bytes()
    document, start = read_glb(payload)
    data = memoryview(payload)[start:start + document["buffers"][0]["byteLength"]]
    extensions = set(document.get("extensionsUsed", ())) | set(document.get("extensionsRequired", ()))
    if extensions - {"KHR_materials_ior"} or any("uri" in image for image in document.get("images", ())):
        raise ValueError("Requires embedded images and only core glTF or KHR_materials_ior")
    for view in document["bufferViews"]:
        offset = view.get("byteOffset", 0)
        if (view["buffer"] != 0 or offset < 0 or view["byteLength"] <= 0 or
                offset + view["byteLength"] > len(data) or "extensions" in view):
            raise ValueError("Invalid or compressed buffer view")
    if not isinstance(plan, list) or not plan:
        raise ValueError("Expected a nonempty array of reduction groups")
    if output.exists():
        raise FileExistsError(output)
    lib = load_optimizer(library)
    users = Counter(row[k] for row, k in references(document))
    instances = Counter(node["mesh"] for node in document["nodes"] if "mesh" in node)
    replacements, changes = {}, []
    modified = False
    for group in plan:
        if not isinstance(group, dict) or not isinstance(group.get("nodes"), list) or not group["nodes"]:
            raise ValueError("Each group needs a nonempty list of nodes")
        names = group["nodes"]
        reorder = set(group) == {"nodes", "reorder_triangles"} and group["reorder_triangles"] is True
        if not reorder:
            if set(group) != {"nodes", "ratio", "max_error"}:
                raise ValueError("Choose reorder_triangles true or supply ratio and max_error")
            ratio, error = group["ratio"], group["max_error"]
            if not 0 < ratio < 1 or not 0 <= error <= 1 or isinstance(error, bool):
                raise ValueError("Expected 0 < ratio < 1 and 0 <= max_error <= 1")
        for name in names:
            if not isinstance(name, str) or not name:
                raise ValueError("Expected a nonempty node name")
            node = document["nodes"][unique_named(document["nodes"], name, "node")]
            if "mesh" not in node or instances[node["mesh"]] != 1:
                raise ValueError(f"{name}: select a node with its own mesh")
            for primitive in at(document["meshes"], node["mesh"])["primitives"]:
                raw, attrs, faces = inputs(document, data, node, primitive)
                indices = primitive["indices"]
                if any(users[i] != 1 or i in replacements for i in [indices, *primitive["attributes"].values()]):
                    raise ValueError(f"{name}: duplicate selection or shared accessor")
                count = len(raw["POSITION"])
                if reorder:
                    result = cache_order(lib, faces, count).astype(faces.dtype)
                    remaining, achieved = count, 0.0
                else:
                    keep, result, achieved = simplify(lib, attrs, faces, ratio, error)
                    remaining = len(keep)
                    for key, index in primitive["attributes"].items():
                        replacements[index] = raw[key][keep]
                replacements[indices] = result.reshape(-1, 1)
                modified |= not np.array_equal(result.ravel(), faces.ravel())
                changes.append(dict(node=name, triangles_before=len(faces), triangles_after=result.size // 3,
                                    vertices_before=count, vertices_after=remaining, relative_error=achieved,
                                    operation="reorder" if reorder else "simplify"))
    if not modified:
        raise ValueError("The plan made no changes within the requested limits")
    binary = repack(document, data, replacements)
    write_glb(output, document, binary)
    return {"source_sha256": hashlib.sha256(payload).hexdigest(),
            "output_sha256": hashlib.sha256(output.read_bytes()).hexdigest(),
            "meshoptimizer_sha256": hashlib.sha256(library.read_bytes()).hexdigest(), "primitives": changes}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path, help="new GLB, must not exist")
    parser.add_argument("--plan", type=Path, required=True, help="JSON groups with nodes and either reorder_triangles or ratio and max_error")
    parser.add_argument("--meshoptimizer", type=Path, required=True, help="path to the meshoptimizer 1.0 shared library")
    args = parser.parse_args()
    try:
        plan = json.loads(args.plan.read_text(encoding="utf-8-sig"))
        print(json.dumps(reduce_model(args.source, args.output, plan, args.meshoptimizer), indent=2))
    except (OSError, KeyError, TypeError, IndexError, ValueError) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    main()
