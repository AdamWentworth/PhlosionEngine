"""Capture fixed-timestep camera motion in the normal Qt asset preview."""

import argparse
import json
import math
import os
from pathlib import Path
import struct
import subprocess

from run_capture_matrix import clip_selector, preview_matches_clip, sha256


def capture(args):
    editor, project, source, output = (path.resolve() for path in (args.editor, args.project, args.source, args.output))
    paths = {"editor": editor, "project": project, "source": source}
    inputs = {name: {"path": str(path), "sha256": sha256(path)} for name, path in paths.items()}
    output.mkdir()
    step = 1 / args.fps
    first = args.warmup_frames
    last = first + args.frames
    metrics = output / "metrics.json"
    frames = output / "frames"
    command = [
        str(editor), f"--project={project}", f"--renderer={args.api}", "--hidden",
        f"--frames={last}", f"--fixed-delta={step}", f"--viewport-size={args.size}x{args.size}",
        f"--state-directory={output / 'editor-state'}", f"--metrics-output={metrics}",
        f"--metrics-warmup-samples={first}", f"--asset-preview={args.asset_id}",
        f"--asset-preview-animation={args.clip}", "--asset-preview-quality=ultra",
        f"--asset-preview-yaw={args.yaw}", f"--asset-preview-orbit-rate={args.orbit_rate}",
        f"--asset-preview-elevation={args.elevation}", f"--asset-preview-zoom={args.zoom}",
        f"--asset-preview-target-offset-y={args.target_offset_y}", f"--asset-preview-fov={args.fov}",
    ]
    final_zoom = getattr(args, "final_zoom", None)
    if final_zoom is not None:
        command.append(f"--asset-preview-final-zoom={final_zoom}")
    pose_time = getattr(args, "pose_time", None)
    if pose_time is not None:
        command.append(f"--asset-preview-time={pose_time}")
    lighting = getattr(args, "lighting", None) or "studio"
    material_view = getattr(args, "material_view", None) or "composite"
    command.extend((f"--asset-preview-lighting={lighting}", f"--asset-preview-material-view={material_view}"))
    if getattr(args, "parts", False):
        command.append("--asset-preview-parts")
    if not args.metrics_only:
        command.extend((f"--capture-viewport-sequence={frames}", f"--capture-viewport-frame={first}"))
    log = output / "editor.log"
    env = os.environ.copy()
    env["PHLOSION_ASSET_PREVIEW_HIDE_GRID"] = "1"
    with log.open("w", encoding="utf-8") as stream:
        result = subprocess.run(command, cwd=project.parent, stdout=stream, stderr=subprocess.STDOUT,
                                env=env, timeout=args.timeout,
                                creationflags=subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0)
    if result.returncode:
        raise RuntimeError(f"Preview exited {result.returncode}. See {log}")
    measured = json.loads(metrics.read_text(encoding="utf-8-sig"))
    preview = measured["asset_preview"]
    loaded = (project.parent / preview["path"]).resolve()
    if (measured["renderer"]["backend"] != args.api or loaded != source or not preview["ready"]
            or preview["id"] != args.asset_id or not preview_matches_clip(preview, args.clip)
            or preview["triangle_count"] <= 0):
        raise RuntimeError(f"The requested asset and animation did not reach the viewport. See {metrics}")

    if (getattr(args, "lighting", None) is not None and
            preview["lighting_profile"] != ("source", "studio", "albedo", "grazing", "za").index(lighting)):
        raise RuntimeError(f"The requested lighting profile did not reach the viewport. See {metrics}")
    if (getattr(args, "material_view", None) is not None and
            preview["material_debug_view"] != ("composite", "raw", "albedo", "normal", "roughness", "metallic", "ao", "emissive").index(material_view)):
        raise RuntimeError(f"The requested material view did not reach the viewport. See {metrics}")

    records = []
    if not args.metrics_only:
        marker = "[Qt Capture Frame] "
        records = [json.loads(line[len(marker):]) for line in log.read_text(encoding="utf-8", errors="replace").splitlines()
                   if line.startswith(marker)]
        if [record["frame"] for record in records] != list(range(first, last)):
            raise RuntimeError(f"The capture skipped, repeated or reordered frames. See {log}")
        if len(list(frames.glob("*.png"))) != len(records):
            raise RuntimeError(f"Capture files do not match recorded frames. See {log}")
        duration = preview["animation_duration_seconds"]
        for record in records:
            frame = record["frame"]
            expected_name = f"frame-{frame:06d}.png"
            if record["file"] != expected_name or not preview_matches_clip(record, args.clip):
                raise RuntimeError(f"Unexpected capture frame or animation. See {log}")
            offset = [eye - target for eye, target in zip(record["position"], record["target"], strict=True)]
            yaw = math.degrees(math.atan2(offset[0], offset[2]))
            requested = args.yaw + frame * step * args.orbit_rate
            if abs(math.remainder(yaw - requested, 360)) > 0.01:
                raise RuntimeError(f"Camera deviated from the requested orbit at frame {frame}. See {log}")
            if duration > 0:
                expected_time = (frame + 1) * step if pose_time is None else min(pose_time, duration)
                delta = record["animation_seconds"] - expected_time
                if abs(math.remainder(delta, duration) if pose_time is None else delta) > 0.001:
                    raise RuntimeError(f"Animation deviated from the fixed timestep at frame {frame}. See {log}")
            image = frames / expected_name
            with image.open("rb") as png:
                header = png.read(24)
            if (header[:16] != b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR"
                    or struct.unpack(">II", header[16:24]) != (args.size, args.size)):
                raise RuntimeError(f"Invalid viewport PNG: {image}")
            record["sha256"] = sha256(image)
    for name, path in paths.items():
        if sha256(path) != inputs[name]["sha256"]:
            raise RuntimeError(f"The {name} changed during capture: {path}")
    receipt = {"schema": "phlosion-character-motion-v1", "inputs": inputs, "renderer": measured["renderer"],
               "preview": preview, "fps": args.fps, "first_frame": first, "total_frames": last,
               "metrics_only": args.metrics_only, "metrics_sha256": sha256(metrics), "frames": records}
    (output / "manifest.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    print(f"{args.api}/{args.output.name}: {len(records)} captures, {last} presented frames", flush=True)
    return receipt


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("editor", "project", "source", "output"):
        parser.add_argument(f"--{name}", type=Path, required=True)
    parser.add_argument("--asset-id", required=True)
    parser.add_argument("--clip", type=clip_selector, required=True, help="Exact clip name or index")
    parser.add_argument("--api", choices=("d3d12", "vulkan"), required=True)
    parser.add_argument("--frames", type=int, default=60)
    parser.add_argument("--warmup-frames", type=int, default=4)
    parser.add_argument("--fps", type=int, default=30)
    parser.add_argument("--size", type=int, default=720)
    parser.add_argument("--yaw", type=float, default=0)
    parser.add_argument("--orbit-rate", type=float, default=60)
    parser.add_argument("--elevation", type=float, default=0)
    parser.add_argument("--zoom", type=float, default=0)
    parser.add_argument("--final-zoom", type=float, help="End zoom for a continuous fixed-step dolly")
    parser.add_argument("--target-offset-y", type=float, default=0)
    parser.add_argument("--fov", type=float, default=32)
    parser.add_argument("--pose-time", type=float, help="Hold the selected animation at this time in seconds")
    parser.add_argument("--lighting", choices=("source", "studio", "albedo", "grazing", "za"), default="studio")
    parser.add_argument("--material-view", choices=("composite", "raw", "albedo", "normal", "roughness", "metallic", "ao", "emissive"), default="composite")
    parser.add_argument("--timeout", type=int, default=300)
    parser.add_argument("--parts", action="store_true", help="Include the selected model's parts and material parameters")
    parser.add_argument("--metrics-only", action="store_true", help="Measure normal viewport playback without readback or PNG writes")
    args = parser.parse_args()
    if args.pose_time is not None and (not math.isfinite(args.pose_time) or args.pose_time < 0):
        parser.error("The held pose time must be finite and non-negative.")
    lens = (args.yaw, args.orbit_rate, args.elevation, args.zoom, args.target_offset_y, args.fov)
    if args.final_zoom is not None and (not math.isfinite(args.final_zoom) or not 0 <= args.final_zoom <= 20
                                        or args.warmup_frames + args.frames < 2):
        parser.error("A dolly needs at least two presented frames and an end zoom between 0 and 20.")
    if ((isinstance(args.clip, int) and args.clip < -1) or args.frames < 1
            or args.warmup_frames < 0 or not 1 <= args.fps <= 240
            or not 64 <= args.size <= 4096 or args.timeout < 1 or not all(map(math.isfinite, lens))):
        parser.error("Use a valid animation index, frame count, frame rate, viewport size, lens and timeout.")
    capture(args)


if __name__ == "__main__":
    main()
