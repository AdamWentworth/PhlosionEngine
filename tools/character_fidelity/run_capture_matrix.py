"""Capture a fixed character review matrix with the normal Qt asset preview."""

import argparse
from dataclasses import asdict, dataclass
import hashlib
import json
import math
import os
from pathlib import Path
import struct
import subprocess


@dataclass(frozen=True)
class Shot:
    name: str
    yaw: int
    clip: int | str
    time: float = 0.0
    zoom: float = 0.0
    offset_y: float = 0.0


def sha256(path):
    with path.open("rb") as source:
        return hashlib.file_digest(source, "sha256").hexdigest()


def clip_selector(value):
    try:
        return int(value)
    except ValueError:
        if not value.strip():
            raise argparse.ArgumentTypeError("Supply a clip name or index.")
        return value


def preview_matches_clip(preview, requested):
    if isinstance(requested, int):
        return preview["animation_index"] == requested
    return preview.get("animation_name") == requested


def capture(editor, project, asset_id, source, folder, api, shot, args):
    folder.mkdir()
    png = folder / "viewport.png"
    metrics_path = folder / "metrics.json"
    lighting = "albedo" if args.base_color else "studio"
    material = "albedo" if args.base_color else "composite"
    fov = 36 if args.bind_pose else 32
    env = os.environ.copy()
    if args.base_color:
        env["PHLOSION_ASSET_PREVIEW_HIDE_GRID"] = "1"
    command = [
        str(editor), f"--project={project}", f"--renderer={api}",
        f"--state-directory={folder / 'editor-state'}", "--hidden", "--frames=6",
        f"--viewport-size={args.size}x{args.size}", f"--asset-preview={asset_id}",
        f"--asset-preview-animation={shot.clip}", f"--asset-preview-time={shot.time}",
        f"--asset-preview-lighting={lighting}", f"--asset-preview-material-view={material}",
        "--asset-preview-quality=ultra",
        f"--asset-preview-yaw={shot.yaw}", "--asset-preview-elevation=0",
        f"--asset-preview-zoom={shot.zoom}", f"--asset-preview-target-offset-y={shot.offset_y}",
        f"--asset-preview-fov={fov}", f"--metrics-output={metrics_path}",
        f"--capture-viewport={png}", "--capture-viewport-frame=4",
    ]
    log = folder / "editor.log"
    with log.open("w", encoding="utf-8") as stream:
        result = subprocess.run(command, cwd=project.parent, stdout=stream,
                                stderr=subprocess.STDOUT, env=env, timeout=args.timeout,
                                creationflags=subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0)
    if result.returncode:
        raise RuntimeError(f"{api}/{shot.name} exited {result.returncode}. See {log}")
    metrics = json.loads(metrics_path.read_text(encoding="utf-8-sig"))
    preview = metrics["asset_preview"]
    time_matches = math.isclose(preview["animation_time_seconds"], shot.time, abs_tol=0.0001)
    if (metrics["renderer"]["backend"] != api or not preview["ready"] or preview["kind"] != "model"
            or preview["id"] != asset_id or (project.parent / preview["path"]).resolve() != source
            or not preview_matches_clip(preview, shot.clip) or not time_matches
            or preview["material_debug_view"] != (2 if args.base_color else 0)
            or preview["triangle_count"] <= 0 or not preview.get("camera")):
        raise RuntimeError(f"{api}/{shot.name} did not present the requested asset and pose. See {metrics_path}")
    with png.open("rb") as image:
        header = image.read(24)
    if (header[:16] != b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR"
            or struct.unpack(">II", header[16:24]) != (args.size, args.size)
            or png.stat().st_size < 1024):
        raise RuntimeError(f"{api}/{shot.name} produced an invalid or incomplete capture.")
    print(f"{api}/{shot.name}: {preview['triangle_count']} triangles, clip {shot.clip}, {shot.time:.3f}s", flush=True)
    return {"shot": asdict(shot), "requested_vertical_fov_degrees": fov,
            "renderer": metrics["renderer"], "preview": preview,
            "png_sha256": sha256(png), "metrics_sha256": sha256(metrics_path)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--editor", type=Path, required=True)
    parser.add_argument("--project", type=Path, required=True)
    parser.add_argument("--asset-id", required=True)
    parser.add_argument("--source", type=Path, required=True, help="Expected model loaded by the editor")
    parser.add_argument("--shared-input", type=Path, help="Record the source GLB when previewing its cooked asset")
    parser.add_argument("--base-color", action="store_true", help="Capture unlit base color without the preview grid")
    parser.add_argument("--output", type=Path, required=True, help="New evidence directory")
    parser.add_argument("--api", action="append", choices=("d3d12", "vulkan"))
    parser.add_argument("--shot", action="append",
                        choices=("idle-front", "idle-side", "idle-rear", "portrait", "walk", "run"))
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--idle", type=clip_selector, help="Exact Idle clip name or index")
    mode.add_argument("--bind-pose", action="store_true", help="Capture four fixed views of a posed or static asset")
    parser.add_argument("--walk", type=clip_selector, help="Exact Walk clip name or index")
    parser.add_argument("--run", type=clip_selector, help="Exact Run clip name or index")
    parser.add_argument("--size", type=int, default=960)
    parser.add_argument("--timeout", type=int, default=180, help="Seconds allowed per editor launch")
    args = parser.parse_args()
    if not 256 <= args.size <= 4096 or args.timeout < 1:
        parser.error("Use a size from 256 to 4096 and a positive timeout.")
    motion_clips = {"walk": args.walk, "run": args.run}
    if args.bind_pose:
        if any(clip is not None for clip in motion_clips.values()):
            parser.error("--walk and --run require animated capture.")
        if set(args.shot or ()) & motion_clips.keys():
            parser.error("Walk and run shots require animated capture.")
    else:
        if any(isinstance(clip, int) and clip < 0 for clip in (args.idle, *motion_clips.values())):
            parser.error("Animation indices must be non-negative.")
        for name, clip in motion_clips.items():
            if clip is None and (not args.shot or name in args.shot):
                parser.error(f"The {name} shot requires --{name}.")
    editor, project, source, output = (p.resolve() for p in (args.editor, args.project, args.source, args.output))
    input_paths = {"editor": editor, "project": project, "source": source}
    if args.shared_input:
        input_paths["shared_input"] = args.shared_input.resolve()
    for path in input_paths.values():
        if not path.is_file():
            parser.error(f"File does not exist: {path}")
    idle = -1 if args.bind_pose else args.idle
    shots = [
        Shot("idle-front", 0, idle),
        Shot("idle-side", 90, idle),
        Shot("idle-rear", 180, idle),
        Shot("portrait", 0, idle, zoom=7.6, offset_y=0.56),
    ]
    if args.walk is not None:
        shots.append(Shot("walk", 90, args.walk, time=0.20))
    if args.run is not None:
        shots.append(Shot("run", 135, args.run, time=0.20))
    output.mkdir(parents=True)
    inputs = {name: {"path": str(path), "sha256": sha256(path)} for name, path in input_paths.items()}
    report = {"schema": "phlosion-character-capture-v1", "inputs": inputs,
              "asset_id": args.asset_id, "viewport": [args.size, args.size],
              "view_mode": "base-color" if args.base_color else "studio", "captures": {}}
    selected = [shot for shot in shots if not args.shot or shot.name in args.shot]
    for api in dict.fromkeys(args.api or ("d3d12", "vulkan")):
        for shot in selected:
            label = f"{api}-{shot.name}"
            report["captures"][label] = capture(editor, project, args.asset_id, source,
                                                 output / label, api, shot, args)
    for entry in inputs.values():
        if sha256(Path(entry["path"])) != entry["sha256"]:
            raise RuntimeError(f"Input changed during capture: {entry['path']}")
    (output / "manifest.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
