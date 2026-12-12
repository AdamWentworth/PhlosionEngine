"""Single-buffer GLB helpers shared by the character authoring tools."""

import json
import struct

HEADER = struct.Struct("<4sII")
CHUNK = struct.Struct("<I4s")


def read_glb(data):
    if len(data) < HEADER.size + 2 * CHUNK.size:
        raise ValueError("Truncated GLB header")
    magic, version, size = HEADER.unpack_from(data)
    json_size, json_type = CHUNK.unpack_from(data, HEADER.size)
    json_start = HEADER.size + CHUNK.size
    bin_header = json_start + json_size
    if bin_header + CHUNK.size > len(data):
        raise ValueError("Truncated GLB binary chunk")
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


def write_glb(output, document, *chunks):
    packed = json.dumps(document, ensure_ascii=False, separators=(",", ":"), allow_nan=False).encode("utf-8")
    packed += b" " * (-len(packed) % 4)
    length = sum(len(c) for c in chunks)
    if document["buffers"][0]["byteLength"] != length:
        raise ValueError("Mismatched binary payload length")
    padded = length + (-length) % 4
    total = HEADER.size + 2 * CHUNK.size + len(packed) + padded
    if total > 0xffffffff:
        raise ValueError("Output exceeds the GLB size limit")
    stream = output.open("xb")
    try:
        with stream:
            stream.write(HEADER.pack(b"glTF", 2, total))
            stream.write(CHUNK.pack(len(packed), b"JSON"))
            stream.write(packed)
            stream.write(CHUNK.pack(padded, b"BIN\0"))
            for chunk in chunks:
                stream.write(chunk)
            stream.write(b"\0" * (padded - length))
    except OSError:
        output.unlink()
        raise
