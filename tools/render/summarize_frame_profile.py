"""Summarize bounded Phlosion GPU/CPU phase captures; all intervals are inclusive."""
import argparse
import csv
import json
import math
import statistics
from pathlib import Path


def distribution(values):
    ordered = sorted(values)
    def percentile(fraction):
        index = (len(ordered) - 1) * fraction
        low = int(index)
        high = min(low + 1, len(ordered) - 1)
        return ordered[low] + (ordered[high] - ordered[low]) * (index - low)
    return dict(median=statistics.median(ordered), mean=statistics.mean(ordered),
                p95=percentile(.95), p99=percentile(.99), maximum=max(ordered))


def summarize(data, view=None, warmup=30, samples=200, *, require_view=None):
    if view and require_view:
        raise ValueError("Choose a filtered view or a fixed frame window")
    if warmup < 0 or samples < 1:
        raise ValueError("Expected a nonnegative warmup and positive sample count")
    if data.get("schema") != "phlosion-render-phases-v1":
        raise ValueError("Unsupported profile schema")
    if data["invalid_frames"] or data["dropped_frames"]:
        raise ValueError("Capture contains invalid or dropped frames")
    frames = sorted(data["frames"], key=lambda frame: frame["frame"])
    if len({frame["frame"] for frame in frames}) != len(frames):
        raise ValueError("Duplicate frame identities")

    def has_view(frame, name):
        return any(span["name"] == name for span in frame["spans"])

    if require_view:
        # Filtered warmup counts only active views. Replay comparisons instead
        # need the same one-based serials, even across fast-forward and cuts.
        frames = [frame for frame in frames if warmup < frame["frame"] <= warmup + samples]
        if len(frames) != samples:
            raise ValueError(f"Incomplete frame window {warmup + 1} to {warmup + samples}")
        for serial, frame in enumerate(frames, start=warmup + 1):
            if frame["frame"] != serial or not has_view(frame, require_view):
                raise ValueError(f"Expected {require_view} at frame {serial}")
    else:
        if view:
            frames = [frame for frame in frames if has_view(frame, view)]
        frames = frames[warmup:warmup + samples]
    if not frames:
        raise ValueError("No samples remain after view selection and warmup")
    buckets = []
    for frame in frames:
        if frame["dropped_spans"]:
            raise ValueError("Phase capacity exceeded")
        entry = {}
        for index, span in enumerate(frame["spans"]):
            parent = span["parent"]
            if parent < -1 or parent >= index:
                raise ValueError("Invalid nesting")
            parent_name = "frame" if parent < 0 else frame["spans"][parent]["name"]
            key = parent_name + "/" + span["name"]
            values = entry.setdefault(key, [0., 0.])
            for i, field in enumerate(("gpu_ms", "cpu_ms")):
                if span[field] < 0:
                    raise ValueError("Negative phase duration")
                values[i] += span[field]
        buckets.append(entry)
    phases = {}
    for key in sorted(set().union(*(bucket.keys() for bucket in buckets))):
        phases[key] = dict(active_frames=sum(key in bucket for bucket in buckets),
                           gpu_ms=distribution([bucket.get(key, [0., 0.])[0] for bucket in buckets]),
                           cpu_ms=distribution([bucket.get(key, [0., 0.])[1] for bucket in buckets]))
    # Intervals are measured against the preceding serial in the original
    # stream, even when it falls outside a filtered view or warmup window.
    timing = {}
    for field in ("fence_wait_ms", "acquire_ms", "cpu_interval_ms", "gpu_interval_ms"):
        if not any(field in frame for frame in frames):
            continue  # Older captures have only the combined setup time.
        values = []
        for frame in frames:
            if field not in frame:
                raise ValueError(f"Missing {field} at frame {frame['frame']}")
            value = frame[field]
            if value is None and field.endswith("_interval_ms"):
                continue
            if type(value) not in (int, float) or not math.isfinite(value) or value < 0:
                raise ValueError(f"Invalid {field} at frame {frame['frame']}")
            values.append(value)
        timing[field] = {"samples": len(values)}
        if values:
            timing[field].update(distribution(values))
    return dict(api=data["api"], view=view or require_view, samples=len(frames), first_frame=frames[0]["frame"],
                last_frame=frames[-1]["frame"], inclusive=True,
                gpu_ms=distribution([frame["gpu_ms"] for frame in frames]),
                cpu_frame_ms=distribution([frame["cpu_frame_ms"] for frame in frames]),
                begin_setup_wait_ms=distribution([frame["begin_wait_ms"] for frame in frames]),
                present_ms=distribution([frame["present_ms"] for frame in frames]), phases=phases, **timing)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    views = parser.add_mutually_exclusive_group()
    views.add_argument("--view", choices=("field-view", "battle-view"),
                       help="Filter to this view before counting warmup frames and samples")
    views.add_argument("--require-view", choices=("field-view", "battle-view"),
                       help="Require this view on every frame from warmup+1 through warmup+samples")
    parser.add_argument("--warmup", type=int, default=30)
    parser.add_argument("--samples", type=int, default=200)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--csv", type=Path)
    args = parser.parse_args()
    if args.warmup < 0 or args.samples < 1:
        parser.error("warmup must be nonnegative and samples positive")
    report = summarize(json.loads(args.capture.read_text(encoding="utf-8-sig")),
                       args.view, args.warmup, args.samples, require_view=args.require_view)
    args.output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    if args.csv:
        with args.csv.open("w", newline="", encoding="utf-8") as stream:
            writer = csv.writer(stream)
            writer.writerow(("phase", "active_frames", "gpu_median_ms", "gpu_p95_ms", "gpu_p99_ms", "cpu_median_ms"))
            for name, phase in report["phases"].items():
                writer.writerow((name, phase["active_frames"], phase["gpu_ms"]["median"],
                                 phase["gpu_ms"]["p95"], phase["gpu_ms"]["p99"], phase["cpu_ms"]["median"]))
    print(f"{report['api']}: {report['samples']} frames, GPU median {report['gpu_ms']['median']:.3f} ms; {args.output}")


if __name__ == "__main__":
    main()
