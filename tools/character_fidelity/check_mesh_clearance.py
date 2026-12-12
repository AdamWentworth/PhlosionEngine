"""Measure strict mesh crossings in poses sampled by Phlosion."""

import argparse
from hashlib import file_digest
import json
import os
from pathlib import Path
import subprocess
import sys


def strict_edge_hits(edges, faces, np):
    origin = faces[:, 0]
    first = faces[:, 1] - origin
    second = faces[:, 2] - origin
    hit = np.zeros(len(edges), dtype=bool)
    for edge in range(3):
        start = edges[:, edge]
        direction = edges[:, (edge + 1) % 3] - start
        cross = np.cross(direction, second)
        determinant = np.einsum("ij,ij->i", first, cross)
        valid = np.abs(determinant) > 1e-13
        inverse = np.divide(1.0, determinant, where=valid, out=np.zeros_like(determinant))
        relative = start - origin
        u = np.einsum("ij,ij->i", relative, cross) * inverse
        cross = np.cross(relative, first)
        v = np.einsum("ij,ij->i", direction, cross) * inverse
        t = np.einsum("ij,ij->i", second, cross) * inverse
        epsilon = 1e-5
        hit |= valid & (u > epsilon) & (v > epsilon) & (u + v < 1 - epsilon) & (t > epsilon) & (t < 1 - epsilon)
    return hit


def triangle_mesh(points, faces):
    triangles = points[faces]
    return triangles, triangles.min(axis=1), triangles.max(axis=1)


def overlapping_bounds(a_low, a_high, b_low, b_high, np):
    low = np.maximum(a_low.min(axis=0), b_low.min(axis=0))
    high = np.minimum(a_high.max(axis=0), b_high.max(axis=0))
    if (high < low).any():
        return
    axis = int((high - low).argmax())
    bin_count = max(1, int(min(len(a_low), len(b_low)) ** .5))
    width = high[axis] - low[axis]
    if width == 0:
        bin_count = 1

    def bins(coordinates):
        if bin_count == 1:
            return np.zeros(len(coordinates), dtype=int)
        normalized = np.clip((coordinates[:, axis] - low[axis]) / width, 0., 1.)
        return np.minimum((normalized * bin_count).astype(int), bin_count - 1)

    a_start, a_end = bins(a_low), bins(a_high)
    b_start, b_end = bins(b_low), bins(b_high)
    for index in range(bin_count):
        active_a = np.flatnonzero((a_start <= index) & (index <= a_end))
        active_b = np.flatnonzero((b_start <= index) & (index <= b_end))
        for i in range(0, len(active_a), 256):
            a = active_a[i:i + 256]
            for j in range(0, len(active_b), 1024):
                b = active_b[j:j + 1024]
                # A candidate belongs to the first bin covered by both boxes.
                overlap = (a_start[a, None] == index) | (b_start[b] == index)
                for dim in range(3):
                    overlap &= (a_low[a, None, dim] <= b_high[b, dim]) & (b_low[b, dim] <= a_high[a, None, dim])
                rows, columns = np.nonzero(overlap)
                if len(rows):
                    yield a[rows], b[columns]


def crossings(subject, against, np):
    subject_faces, a_low, a_high = subject
    against_faces, b_low, b_high = against
    subject_hit = np.zeros(len(subject_faces), dtype=bool)
    count = 0
    for a, b in overlapping_bounds(a_low, a_high, b_low, b_high, np):
        shell = subject_faces[a].astype(np.float64)
        body = against_faces[b].astype(np.float64)
        hit = strict_edge_hits(shell, body, np) | strict_edge_hits(body, shell, np)
        count += int(hit.sum())
        subject_hit[a[hit]] = True
    result = {"triangle_pairs": count, "subject_faces": int(subject_hit.sum())}
    if count:
        touched = subject_faces[subject_hit].reshape(-1, 3)
        result["subject_face_bounds"] = {"min": touched.min(axis=0).tolist(), "max": touched.max(axis=0).tolist()}
    return result


def analyze(output):
    import numpy as np

    samples = json.loads((output / "samples.json").read_text(encoding="utf-8"))
    metadata = samples["meshes"]
    pairs = samples["profile"]["pairs"]
    geometry = {}
    vertex_offset = triangle_offset = 0
    indices = np.fromfile(output / "indices.u32", dtype="<u4").reshape(-1, 3)
    for mesh in metadata:
        end = vertex_offset + mesh["vertices"]
        next_triangle = triangle_offset + mesh["triangles"]
        geometry[mesh["node"]] = slice(vertex_offset, end), indices[triangle_offset:next_triangle]
        vertex_offset, triangle_offset = end, next_triangle
    position_file = output / "positions.f32"
    extent = (len(samples["frames"]), vertex_offset, 3)
    if len(indices) != triangle_offset or position_file.stat().st_size != extent[0] * extent[1] * extent[2] * 4:
        raise ValueError("Sample data does not match the mesh and frame manifest")
    frames = np.memmap(position_file, mode="r", dtype="<f4", shape=extent)
    pair_geometry = []
    for pair in pairs:
        pair_meshes = []
        for role in ("subject", "against"):
            span, faces = geometry[pair[role]]
            excluded_height = pair.get("exclude_top_m", 0) if role == "subject" else 0
            if excluded_height > 0:
                height = frames[0, span, 1]
                cutoff = height.max() - excluded_height
                faces = faces[height[faces].max(axis=1) < cutoff]
                if not len(faces):
                    raise ValueError(f"The seam exclusion removed every face of {pair[role]}")
            pair_meshes.append(((pair[role], excluded_height), span, faces))
        pair_geometry.append(pair_meshes)

    observations = []
    for frame, pose in zip(frames, samples["frames"], strict=True):
        meshes = {}
        observations_per_pair = []
        for subject, against in pair_geometry:
            for key, span, faces in (subject, against):
                if key not in meshes:
                    meshes[key] = triangle_mesh(frame[span], faces)
            observations_per_pair.append(crossings(meshes[subject[0]], meshes[against[0]], np))
        observations.append({**pose, "pairs": observations_per_pair})

    summary = {}
    for clip in dict.fromkeys(row["clip"] for row in observations):
        clips = [row for row in observations if row["clip"] == clip]
        counts = []
        for index, pair in enumerate(pairs):
            peak = max(clips, key=lambda row: row["pairs"][index]["subject_faces"])
            peak_case = peak["pairs"][index]
            result = {**pair,
                      "samples_with_crossings": sum(row["pairs"][index]["triangle_pairs"] > 0 for row in clips),
                      "peak_subject_faces": peak_case["subject_faces"], "peak_seconds": peak["seconds"]}
            if peak_case["subject_faces"]:
                result["peak_subject_face_bounds"] = peak_case["subject_face_bounds"]
                if "frame" in peak:
                    result["peak_frame"] = peak["frame"]
                if "blend" in peak:
                    result["peak_blend"] = peak["blend"]
            counts.append(result)
        summary[clip] = {"sample_count": len(clips), "pairs": counts}
    report = {"schema": "phlosion-mesh-clearance-report-v1", "input": samples["profile"], "meshes": metadata,
              "method": "Strict edge to triangle crossings. Coplanar overlap and tangencies are excluded.",
              "summary": summary, "frames": observations}
    (output / "clearance.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")


def sha(path):
    with path.open("rb") as stream:
        return file_digest(stream, "sha256").hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    resolve = lambda text: Path(text).resolve()
    for name in ("sampler", "source", "profile", "output"):
        parser.add_argument(f"--{name}", required=True, type=resolve)
    parser.add_argument("--blender", type=resolve, help="Use Blender's bundled Python and NumPy")
    args = parser.parse_args()
    source_id = sha(args.source)
    profile_id = sha(args.profile)
    sampler_id = sha(args.sampler)
    if args.blender is None:
        try:
            import numpy
        except ImportError as error:
            parser.error(f"NumPy is unavailable. Supply --blender to use its bundled Python. {error}")
    subprocess.run([str(args.sampler), str(args.source), str(args.profile), str(args.output)], check=True)
    if args.blender is None:
        analyze(args.output)
    else:
        subprocess.run([str(args.blender), "-b", "--factory-startup", "--python-exit-code", "1", "--python", __file__,
                        "--", str(args.output)], check=True,
                       creationflags=subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0)
    if source_id != sha(args.source) or profile_id != sha(args.profile) or sampler_id != sha(args.sampler):
        raise RuntimeError("The GLB, clearance profile or pose sampler changed during the audit")
    path = args.output / "clearance.json"
    report = json.loads(path.read_text(encoding="utf-8"))
    report["input_hashes"] = {"source_sha256": source_id, "profile_sha256": profile_id, "sampler_sha256": sampler_id}
    path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(path)


if __name__ == "__main__":
    if "--" in sys.argv:
        analyze(Path(sys.argv[sys.argv.index("--") + 1]))
    else:
        main()
