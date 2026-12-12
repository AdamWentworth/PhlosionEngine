"""Transfer an edited linear translation track into a compatible GLB rig."""

import argparse
import json
import math
import mmap
from pathlib import Path
import struct

HEADER = struct.Struct("<4sII")
CHUNK = struct.Struct("<I4s")


def read_glb(data):
    magic, version, size = HEADER.unpack_from(data)
    json_size, json_type = CHUNK.unpack_from(data, HEADER.size)
    json_start = HEADER.size + CHUNK.size
    bin_header = json_start + json_size
    bin_size, bin_type = CHUNK.unpack_from(data, bin_header)
    bin_start = bin_header + CHUNK.size
    if (magic, version, size, json_type, bin_type) != (b"glTF", 2, len(data), b"JSON", b"BIN\0"):
        raise ValueError("Expected a GLB 2.0 with one embedded buffer")
    document = json.loads(data[json_start:bin_header])
    buffers = document["buffers"]
    if (len(buffers) != 1 or "uri" in buffers[0] or bin_start + bin_size != len(data) or
            json_size % 4 or bin_size % 4 or not 0 <= bin_size - buffers[0]["byteLength"] <= 3):
        raise ValueError("Mismatched GLB chunk or buffer lengths")
    return document, bin_start


def unique_named(items, name, kind):
    indices = [i for i, item in enumerate(items) if item.get("name") == name]
    if len(indices) != 1:
        raise ValueError(f"Expected a unique {kind} named {name!r}")
    return indices[0]


def basis(document, index):
    nodes = document["nodes"]
    chain = []
    while index is not None:
        node = nodes[index]
        if "matrix" in node or not node.get("name") or any(name == node["name"] for name, _ in chain):
            raise ValueError("The control needs an acyclic ancestry of named TRS nodes")
        transform = (*node.get("translation", (0, 0, 0)),
                     *node.get("rotation", (0, 0, 0, 1)), *node.get("scale", (1, 1, 1)))
        chain.append((node["name"], transform))
        parents = [i for i, n in enumerate(nodes) if index in n.get("children", ())]
        if len(parents) > 1:
            raise ValueError("The control needs a single parent")
        index = parents[0] if parents else None
    return chain


def close(first, second):
    return len(first) == len(second) and all(
        math.isclose(a, b, abs_tol=1e-6) for a, b in zip(first, second))


def get_sampler(document, clip, node):
    animation = document["animations"][unique_named(document["animations"], clip, "clip")]
    channels = animation["channels"]
    matches = [channel for channel in channels if channel["target"] == {"node": node, "path": "translation"}]
    if len(matches) != 1:
        raise ValueError(f"Expected one translation channel in clip {clip!r}")
    index = matches[0]["sampler"]
    sampler = animation["samplers"][index]
    if sampler.get("interpolation", "LINEAR") != "LINEAR" or sum(c["sampler"] == index for c in channels) != 1:
        raise ValueError("The translation channel needs its own linear sampler")
    return sampler


def read_values(data, document, start, index, shape, width):
    accessor = document["accessors"][index]
    view = document["bufferViews"][accessor["bufferView"]]
    offset = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
    length = accessor["count"] * width * 4
    if (accessor["componentType"] != 5126 or accessor["type"] != shape or "sparse" in accessor or
            view["buffer"] != 0 or view.get("byteStride", width * 4) != width * 4 or
            offset % 4 or offset < 0 or offset < view.get("byteOffset", 0) or length <= 0 or
            offset + length > view.get("byteOffset", 0) + view["byteLength"] or
            offset + length > document["buffers"][0]["byteLength"]):
        raise ValueError("Expected contiguous float animation samples in the embedded buffer")
    raw = data[start + offset:start + offset + length]
    values = [value for (value,) in struct.iter_unpack("<f", raw)]
    if not all(map(math.isfinite, values)):
        raise ValueError("Non-finite animation sample")
    return raw, values


def transfer(base_data, edited_data, clip, name, output):
    base, base_start = read_glb(base_data)
    edited, edit_start = read_glb(edited_data)
    node = unique_named(base["nodes"], name, "node")
    edited_node = unique_named(edited["nodes"], name, "node")
    old_basis, new_basis = basis(base, node), basis(edited, edited_node)
    if ([label for label, _ in old_basis] != [label for label, _ in new_basis] or
            not all(close(old, new) for (_, old), (_, new) in zip(old_basis, new_basis))):
        raise ValueError("The node or its ancestry changed its bind transform")
    sampler, edit_sampler = get_sampler(base, clip, node), get_sampler(edited, clip, edited_node)
    _, times = read_values(base_data, base, base_start, sampler["input"], "SCALAR", 1)
    _, edited_times = read_values(edited_data, edited, edit_start, edit_sampler["input"], "SCALAR", 1)
    edited_bytes, values = read_values(edited_data, edited, edit_start, edit_sampler["output"], "VEC3", 3)
    if (not close(times, edited_times) or len(values) != len(times) * 3 or
            any(after <= before for before, after in zip(times, times[1:]))):
        raise ValueError("The edited translation keys need the original timeline")
    prior_count = base["buffers"][0]["byteLength"]
    gap = (-prior_count) % 4
    base["bufferViews"].append({"buffer": 0, "byteOffset": prior_count + gap, "byteLength": len(edited_bytes)})
    base["accessors"].append({"bufferView": len(base["bufferViews"]) - 1,
                              "componentType": 5126, "count": len(times), "type": "VEC3"})
    sampler["output"] = len(base["accessors"]) - 1
    bin_length = prior_count + gap + len(edited_bytes)
    base["buffers"][0]["byteLength"] = bin_length
    packed = json.dumps(base, ensure_ascii=False, separators=(",", ":"), allow_nan=False).encode("utf-8")
    packed += b" " * (-len(packed) % 4)
    header = HEADER.pack(b"glTF", 2, HEADER.size + 2 * CHUNK.size + len(packed) + bin_length)
    stream = output.open("xb")
    try:
        with stream, memoryview(base_data) as payload:
            stream.write(header)
            stream.write(CHUNK.pack(len(packed), b"JSON"))
            stream.write(packed)
            stream.write(CHUNK.pack(bin_length, b"BIN\0"))
            stream.write(payload[base_start:base_start + prior_count])
            stream.write(b"\0" * gap)
            stream.write(edited_bytes)
    except OSError:
        output.unlink()
        raise
    return len(times)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--base", type=Path, required=True, help="Original skinned GLB")
    parser.add_argument("--edited", type=Path, required=True, help="GLB containing the edited track")
    parser.add_argument("--clip", required=True, help="Exact name of the animation in both GLBs")
    parser.add_argument("--node", required=True, help="Exact name of the translation control")
    parser.add_argument("--output", type=Path, required=True, help="New GLB path")
    args = parser.parse_args()
    try:
        with args.base.open("rb") as base, args.edited.open("rb") as edited, \
                mmap.mmap(base.fileno(), 0, access=mmap.ACCESS_READ) as base_data, \
                mmap.mmap(edited.fileno(), 0, access=mmap.ACCESS_READ) as edited_data:
            count = transfer(base_data, edited_data, args.clip, args.node, args.output)
    except (OSError, struct.error, ValueError, KeyError, IndexError, TypeError) as error:
        parser.error(str(error))
    print(f"Transferred {count} keys for {args.node} in {args.clip} to {args.output}")


if __name__ == "__main__":
    main()
