"""Expose the saved Phlosion scene and asset catalog over a local MCP stdio connection."""

import argparse
import base64
from contextlib import suppress
from heapq import nlargest
from itertools import accumulate
import json
import os
import struct
import subprocess
import sys
from dataclasses import dataclass
from datetime import UTC, datetime
from pathlib import Path, PurePosixPath
from tempfile import NamedTemporaryFile, TemporaryDirectory
from typing import Annotated, Any, Literal, Self

from mcp.server import MCPServer
from mcp.server.mcpserver.exceptions import ToolError
from mcp.types import ImageContent, TextContent, ToolAnnotations
from pydantic import BaseModel, ConfigDict, Field, FiniteFloat, StrictBool, model_validator


ObjectId = Annotated[str, Field(min_length=1)]
AssetSearch = Annotated[str, Field(max_length=512)]
CandidatePath = Annotated[str, Field(min_length=1, max_length=512)]
Component = Annotated[FiniteFloat, Field(strict=True, ge=-3.4028234663852886e38, le=3.4028234663852886e38)]
Vector3 = tuple[Component, Component, Component]
ObjectIds = Annotated[list[ObjectId], Field(min_length=1, max_length=128)]
ArrangementObjectIds = Annotated[list[ObjectId], Field(min_length=2, max_length=128)]
PositionAxis = Literal["x", "y", "z"]
ArrangementMode = Literal["minimum", "midpoint", "maximum", "distribute",
                          "low_edge", "bounds_center", "high_edge", "equal_gaps", "fixed_gap"]
Gap = Annotated[FiniteFloat, Field(strict=True, ge=0)]
Renderer = Literal["auto", "d3d12", "vulkan"]
GameRenderFrame = Annotated[int, Field(ge=2, le=9999)]
RecordingSeconds = Annotated[FiniteFloat, Field(ge=1, le=30)]
TRANSFORM_FIELDS = ("translation", "rotation_degrees", "scale", "suppressed")
REPORT_PREFIX = "[PhlosionSceneEdit] "
FORGE_REPORT_PREFIX = "[PhlosionForge] "
QT_REPORT_PREFIX = "[Phlosion Qt Editor] "
QT_SCENE_REPORT_PREFIX = "[Qt Scene] "
QT_PLAY_REPORT_PREFIX = "[Qt Play] "


class CameraPose(BaseModel):
    model_config = ConfigDict(extra="forbid")

    position: Vector3
    target: Vector3


class Transform(BaseModel):
    model_config = ConfigDict(extra="forbid")

    translation: Vector3
    rotation_degrees: Vector3
    scale: Vector3
    suppressed: StrictBool

    @classmethod
    def from_report(cls, item: dict[str, Any]) -> Self:
        return cls.model_validate({field: item[field] for field in TRANSFORM_FIELDS})


class TransformUpdate(BaseModel):
    model_config = ConfigDict(extra="forbid")

    translation: Vector3 | None = None
    rotation_degrees: Vector3 | None = None
    scale: Vector3 | None = None
    suppressed: StrictBool | None = None

    @model_validator(mode="after")
    def require_update(self) -> Self:
        if not self.model_dump(exclude_none=True):
            raise ValueError("Specify at least one transform field.")
        return self


class Edit(BaseModel):
    model_config = ConfigDict(extra="forbid")

    object_id: ObjectId
    update: TransformUpdate


class GuardedEdit(Edit):
    expected: Transform


Edits = Annotated[list[Edit], Field(min_length=1, max_length=128)]


class ReviewedTransformPlan(BaseModel):
    model_config = ConfigDict(extra="forbid")

    project_id: str
    scene_id: str
    expected_dependents: dict[ObjectId, Transform] | None = Field(default=None, exclude_if=lambda value: value is None)

    def preview_script(self) -> dict[str, Any]:
        return {"schema": "phlosion-scene-transform-script-v1", "project_id": self.project_id,
                "scene_id": self.scene_id, "steps": [
                    {"frame": 0, "op": "preview_plan", "plan": self.model_dump(mode="json")},
                    {"frame": 10, "op": "cancel"},
                ]}


class EditPlan(ReviewedTransformPlan):
    edits: Annotated[list[GuardedEdit], Field(min_length=1, max_length=128)]

    @model_validator(mode="after")
    def require_distinct_objects(self) -> Self:
        if len({edit.object_id for edit in self.edits}) != len(self.edits):
            raise ValueError("A scene transform plan requires distinct object IDs.")
        return self

    def preview_script(self) -> dict[str, Any]:
        if self.expected_dependents is not None:
            return super().preview_script()
        if len(self.edits) == 1:
            edit = self.edits[0]
            # The single-object operation also works with older editor plugins.
            target = {"object": edit.object_id}
            steps = [
                {"frame": 0, "op": "expect", **target, **edit.expected.model_dump(mode="json")},
                {"frame": 1, "op": "preview", **target, **edit.update.model_dump(mode="json", exclude_none=True)},
                {"frame": 2, "op": "inspect", **target},
            ]
        else:
            steps = [{
                "frame": 0,
                "op": "preview_batch",
                "edits": [{"object": edit.object_id, "expect": edit.expected.model_dump(mode="json"),
                           **edit.update.model_dump(mode="json", exclude_none=True)}
                          for edit in self.edits],
            }]
        steps.append({"frame": 10, "op": "cancel"})
        return {"schema": "phlosion-scene-transform-script-v1", "project_id": self.project_id,
                "scene_id": self.scene_id, "steps": steps}


ActorFieldValue = StrictBool | Component


class ActorFieldPlan(BaseModel):
    model_config = ConfigDict(extra="forbid")
    project_id: ObjectId
    scene_id: ObjectId
    object_id: ObjectId
    field_id: ObjectId
    expected: ActorFieldValue
    value: ActorFieldValue


class ActorFieldReport(BaseModel):
    object_id: ObjectId
    field_id: ObjectId
    saved: StrictBool
    before: ActorFieldValue
    after: ActorFieldValue | None


class AppliedActorField(BaseModel):
    edit: ActorFieldReport
    reverse: ActorFieldPlan | None


class AppliedTransforms(BaseModel):
    objects: dict[str, Transform]
    reverse: EditPlan


class MeshBounds(BaseModel):
    model_config = ConfigDict(extra="forbid")

    minimum: Vector3
    maximum: Vector3


class ArrangementEdit(BaseModel):
    model_config = ConfigDict(extra="forbid")

    object_id: ObjectId
    expected: Transform
    expected_bounds: MeshBounds | None = Field(default=None, exclude_if=lambda value: value is None)


class Arrangement(BaseModel):
    model_config = ConfigDict(extra="forbid")

    coordinate_system: ObjectId
    axis: PositionAxis
    mode: ArrangementMode
    gap: Gap | None = Field(default=None, exclude_if=lambda value: value is None)


class ArrangementPlan(ReviewedTransformPlan):
    arrangement: Arrangement
    edits: Annotated[list[ArrangementEdit], Field(min_length=2, max_length=128)]


TransformPlan = EditPlan | ArrangementPlan


class GameKey(BaseModel):
    model_config = ConfigDict(extra="forbid")

    frame: Annotated[int, Field(ge=1, le=10000)]
    key: Annotated[str, Field(min_length=1, max_length=32)]
    down: StrictBool


GameKeys = Annotated[list[GameKey], Field(max_length=4096)]


def run_native(command: list[str], cwd: Path, timeout: float, prefixes: tuple[str, ...], label: str,
               environment: dict[str, str] | None = None, *, accepted_statuses: tuple[int, ...] = (0,)) -> str:
    try:
        completed = subprocess.run(command, cwd=cwd, env=environment, capture_output=True,
                                   encoding="utf-8", errors="replace", timeout=timeout, check=False)
    except subprocess.TimeoutExpired as error:
        raise ToolError(f"{label} exceeded {timeout:g} seconds.") from error
    except (OSError, ValueError) as error:
        raise ToolError(f"Could not launch {label}. {error}") from error
    if completed.returncode not in accepted_statuses:
        errors = [line[len(prefix):] for line in completed.stderr.splitlines()
                  for prefix in prefixes if line.startswith(prefix)]
        reason = errors[-1] if errors else f"{label} exited with status {completed.returncode}."
        raise ToolError(reason)
    return completed.stdout


def read_native_report(output: str, prefix: str) -> dict[str, Any]:
    reports = [line[len(prefix):] for line in output.splitlines() if line.startswith(prefix)]
    try:
        report = json.loads(reports[0]) if len(reports) == 1 else None
    except ValueError as error:
        raise ToolError("The native tool produced invalid JSON.") from error
    if not isinstance(report, dict):
        raise ToolError("The native tool returned an unexpected report.")
    return report


def portable_relative_path(value: str) -> PurePosixPath:
    path = PurePosixPath(value)
    if path.is_absolute() or not path.parts or ".." in path.parts or any(ch in value for ch in "\\:\0"):
        raise ValueError("Use a relative path inside the project's asset workspace.")
    return path


def native_environment(source: Path | None) -> dict[str, str]:
    environment = dict(os.environ)
    if source is None:
        return environment
    bindings = json.loads(source.read_text(encoding="utf-8-sig"))
    if not isinstance(bindings, dict):
        raise ValueError("The environment file must contain a JSON object.")
    for key, value in bindings.items():
        if not key or "=" in key or "\0" in key or (
                value is not None and (not isinstance(value, str) or "\0" in value)):
            raise ValueError("The environment file requires valid variable names and string or null values.")
        name = key.upper() if sys.platform == "win32" else key
        if value is None:
            environment.pop(name, None)
        else:
            environment[name] = value
    return environment


def capture_response(report: dict[str, Any], image: bytes) -> list[TextContent | ImageContent]:
    return [TextContent(type="text", text=json.dumps(report)),
            ImageContent(type="image", data=base64.b64encode(image).decode("ascii"), mime_type="image/png")]


@dataclass(frozen=True)
class SceneCommand:
    executable: Path
    project: Path
    project_id: str
    scene_id: str
    working_directory: Path
    timeout: float
    environment: dict[str, str]

    def run(self, *arguments: str) -> dict[str, Any]:
        report = self._report("phlosion-scene-edit-report-v1", f"--scene={self.scene_id}", *arguments)
        if report.get("scene_id") != self.scene_id:
            raise ToolError("The scene command returned a different scene.")
        return report

    def validate_assets(self) -> dict[str, Any]:
        return self._report("phlosion-cooked-asset-validation-v1", "--validate-cooked-assets", accepted_statuses=(0, 2))

    def _report(self, schema: str, *arguments: str, accepted_statuses: tuple[int, ...] = (0,)) -> dict[str, Any]:
        command = [str(self.executable), f"--project={self.project}", *arguments]
        output = run_native(command, self.working_directory, self.timeout, (REPORT_PREFIX,), "Scene command",
                            self.environment, accepted_statuses=accepted_statuses)
        report = read_native_report(output, REPORT_PREFIX)
        if report.get("schema") != schema or report.get("project_id") != self.project_id:
            raise ToolError("The scene command returned an unexpected report for the project.")
        return report

    def check_plan(self, plan: TransformPlan | ActorFieldPlan) -> None:
        if (plan.project_id, plan.scene_id) != (self.project_id, self.scene_id):
            raise ToolError("The plan belongs to a different project or scene.")

    def plan_report(self, plan: TransformPlan, *, write: bool = False) -> dict[str, Any]:
        self.check_plan(plan)
        with TemporaryDirectory(prefix="phlosion-scene-mcp-") as directory:
            source = Path(directory, "edit.json")
            source.write_text(plan.model_dump_json(), encoding="utf-8")
            arguments = [f"--plan={source}"]
            if write:
                arguments.append("--write")
            return self.run(*arguments)

    def actor_field_report(self, plan: ActorFieldPlan, *, write: bool = False) -> ActorFieldReport:
        self.check_plan(plan)
        with TemporaryDirectory(prefix="phlosion-actor-field-") as directory:
            source = Path(directory, "actor-field.json")
            document = plan.model_dump(mode="json") | {"schema": "phlosion-actor-field-edit-v1"}
            source.write_text(json.dumps(document), encoding="utf-8")
            arguments = [f"--actor-field-plan={source}"]
            if write:
                arguments.append("--write")
            report = ActorFieldReport.model_validate(self.run(*arguments)["actor_field_edit"])
            if (report.object_id, report.field_id, report.saved) != (plan.object_id, plan.field_id, write):
                raise ToolError("The Inspector edit returned a different object, field, or save status.")
            return report

    def guard_dependents(self, plan: TransformPlan) -> None:
        report = self.plan_report(plan)
        if "scene_transform_dependents" in report:
            plan.expected_dependents = {
                change["before"]["id"]: Transform.from_report(change["before"])
                for change in report["scene_transform_dependents"]
            }

    def apply(self, plan: TransformPlan) -> AppliedTransforms:
        report = self.plan_report(plan, write=True)
        items = {item["id"]: item for item in report["layout_objects"]}
        updated = {edit.object_id: Transform.from_report(items[edit.object_id]) for edit in plan.edits}
        reverse = EditPlan(project_id=plan.project_id, scene_id=plan.scene_id, edits=[
            GuardedEdit(object_id=edit.object_id, expected=updated[edit.object_id],
                       update=TransformUpdate.model_validate(edit.expected.model_dump()))
            for edit in plan.edits
        ])
        if "scene_transform_dependents" in report:
            reverse.expected_dependents = {
                change["after"]["id"]: Transform.from_report(items[change["after"]["id"]])
                for change in report["scene_transform_dependents"]
            }
            updated.update(reverse.expected_dependents)
        return AppliedTransforms(objects=updated, reverse=reverse)

    def qt_command(self, editor: Path, renderer: Renderer, temp: Path,
                   width: int, height: int, frames: int, camera: CameraPose | None = None) -> list[str]:
        command = [
            str(editor), f"--project={self.project}", f"--scene={self.scene_id}",
            f"--renderer={renderer}", "--hidden", f"--viewport-size={width}x{height}",
            f"--frames={frames}", "--fixed-delta=0.016666667", f"--state-directory={temp / 'state'}",
        ]
        if camera is not None:
            source = temp / "camera.json"
            source.write_text(camera.model_dump_json(), encoding="utf-8")
            command.append(f"--scene-camera-file={source}")
        return command

    def record_performance(self, editor: Path, renderer: Renderer, seconds: float,
                           game_preview: str | None, camera: CameraPose | None,
                           save_recording: bool = False) -> dict[str, Any]:
        width, height = 1280, 720
        with TemporaryDirectory(prefix="phlosion-performance-") as directory:
            temp = Path(directory)
            output = temp / "performance.json"
            command = self.qt_command(editor, renderer, temp, width, height, 100_000, camera)
            command += ["--exit-after-performance-recording", "--record-performance-at=2",
                        "--record-performance-warmup-seconds=2", f"--record-performance-seconds={seconds}",
                        f"--performance-output={output}"]
            if game_preview is not None:
                command += [f"--game-preview={game_preview}", "--game-aspect=16:9", "--play-game-preview"]
            environment = self.environment.copy()
            environment.pop("PHLOSION_BACKEND_SCREENSHOT_PATH", None)
            run_native(command, self.working_directory, self.timeout, (QT_REPORT_PREFIX, QT_SCENE_REPORT_PREFIX),
                       "Qt performance recording", environment)
            try:
                recording = output.read_bytes()
                report = json.loads(recording)
            except (OSError, ValueError) as error:
                raise ToolError("Qt did not produce a valid performance recording.") from error

        context = report.get("context", {})
        backend = context.get("backend")
        if (report.get("schema") != "phlosion-performance-recording-v1" or context.get("host") != "qt" or
                context.get("project") != self.project_id or context.get("scene") != self.scene_id or
                (context.get("viewport_width"), context.get("viewport_height")) != (width, height) or
                context.get("view") != ("Scene" if game_preview is None else "Game") or
                context.get("scenario") != (game_preview or "") or
                context.get("playing") is not (game_preview is not None) or
                backend not in {"d3d12", "vulkan"} or (renderer != "auto" and renderer != backend) or
                report.get("recorded_seconds", 0) < seconds - 1e-6 or
                report.get("frame", {}).get("samples") != len(report.get("frames", []))):
            raise ToolError("Qt returned an incomplete or mismatched performance recording.")
        if save_recording:
            report["recording_path"] = str(self.save_performance_recording(recording))
        frames = report.pop("frames")
        elapsed = list(accumulate((frame["frame_ms"] for frame in frames), initial=0))
        slowest = nlargest(5, enumerate(frames), key=lambda entry: (entry[1]["frame_ms"], -entry[0]))
        report["slowest_frames"] = [
            {**frame, "sample_index": index, "recording_elapsed_ms": elapsed[index]} for index, frame in slowest
        ]
        report["starting_setup"].pop("layout_objects", None)
        report["schema"] = "phlosion-performance-summary-v1"
        return report

    def save_performance_recording(self, recording: bytes) -> Path:
        directory = self.project.parent / ".phlosion" / "performance"
        stamp = datetime.now(UTC).strftime("%Y%m%d-%H%M%S")
        source = None
        try:
            directory.mkdir(parents=True, exist_ok=True)
            with NamedTemporaryFile(dir=directory, prefix=f"recording-{stamp}-mcp-", suffix=".part", delete=False) as stream:
                source = Path(stream.name)
                stream.write(recording)
            destination = source.with_suffix(".json")
            source.replace(destination)
            return destination
        except OSError as error:
            if source is not None:
                with suppress(OSError):
                    source.unlink(missing_ok=True)
            raise ToolError(f"Could not save the project performance recording. {error}") from error

    def capture(self, editor: Path, renderer: Renderer, asset_id: str | None = None,
                *, cooked: bool = False, plan: TransformPlan | None = None, game_preview: str | None = None,
                render_frame: int = 8, key_events: list[GameKey] | None = None,
                camera: CameraPose | None = None) -> tuple[dict[str, Any], bytes]:
        if plan is not None:
            self.check_plan(plan)
        width, height = 640, 360
        frames = render_frame + 1 if game_preview is not None else (3 if cooked else 12)
        with TemporaryDirectory(prefix="phlosion-viewport-") as directory:
            temp = Path(directory)
            snapshot = temp / "viewport.png"
            metrics = temp / "metrics.json"
            command = self.qt_command(editor, renderer, temp, width, height, frames, camera)
            command.append(f"--metrics-output={metrics}")
            timeout = self.timeout
            environment = self.environment.copy()
            environment.pop("PHLOSION_BACKEND_SCREENSHOT_PATH", None)
            if cooked:
                command += [f"--cook-and-capture={snapshot.with_suffix('')}", "--cook-manifest",
                            f"--cook-capture-timeout-ms={max(1, int(timeout * 1000))}"]
                # Give Qt time to reap its native child and remove the staging directory.
                timeout += 2
            else:
                command += [f"--capture-viewport={snapshot}", f"--capture-viewport-frame={render_frame}"]
            if asset_id is not None:
                command += [f"--asset-preview={asset_id}", "--asset-preview-time=0"]
            if plan is not None:
                script = temp / "preview.json"
                script.write_text(json.dumps(plan.preview_script(), allow_nan=False), encoding="utf-8")
                command += [f"--scene-transform-script={script}"]
            if game_preview is not None:
                command += [f"--game-preview={game_preview}", "--game-aspect=16:9", "--play-game-preview"]
                if key_events:
                    replay = temp / "game-replay.json"
                    replay.write_text(json.dumps({"schema": "phlosion-sdl-replay-v1", "events": [
                        {"type": "key", **event.model_dump(mode="json")} for event in key_events
                    ]}), encoding="utf-8")
                    command += [f"--input-replay={replay}"]
            label = "Cooked scene capture" if cooked else "Qt capture"
            run_native(command, self.working_directory, timeout,
                       (QT_REPORT_PREFIX, QT_SCENE_REPORT_PREFIX, QT_PLAY_REPORT_PREFIX), label, environment)
            try:
                image = snapshot.read_bytes()
                report = json.loads(metrics.read_text(encoding="utf-8"))
                runtime_report = json.loads(snapshot.with_suffix(".json").read_text(encoding="utf-8")) if cooked else None
                manifest = json.loads(snapshot.with_suffix(".cook.json").read_text(encoding="utf-8")) if cooked else None
            except (OSError, ValueError) as error:
                raise ToolError(f"{label} did not produce an image and valid metadata.") from error

        capture = report.get("capture", {})
        project = report.get("project", {})
        backend = report.get("renderer", {}).get("backend")
        expected_view = "Game" if game_preview is not None else ("Scene" if asset_id is None else "Asset Preview")
        if (capture.get("host") != "qt" or capture.get("hidden") is not True or
                capture.get("scene") != self.scene_id or project.get("id") != self.project_id or
                capture.get("view") != expected_view or
                capture.get("requested_asset") != (asset_id or "") or
                backend not in {"d3d12", "vulkan"} or (renderer != "auto" and renderer != backend)):
            raise ToolError("Qt returned a different project, scene, renderer, or viewport.")
        if not cooked and capture.get("viewport_capture_frame") != render_frame:
            raise ToolError("Qt returned an image from a different viewport frame.")
        if (not image.startswith(b"\x89PNG\r\n\x1a\n") or len(image) < 24 or
                struct.unpack(">II", image[16:24]) != (width, height)):
            raise ToolError("Qt returned an invalid viewport image.")
        result = {"project_id": self.project_id, "scene_id": self.scene_id, "renderer": backend,
                  "width": width, "height": height}
        if expected_view == "Scene" and not cooked:
            result["camera"] = capture["camera"]
        if cooked:
            if not isinstance(runtime_report, dict):
                raise ToolError("The standalone runtime did not return a JSON object.")
            if (not isinstance(manifest, dict) or manifest.get("schema") != "phlosion-cook-manifest-v1"
                    or manifest.get("scene_id") != self.scene_id or not isinstance(manifest.get("files"), list)):
                raise ToolError("Qt returned a missing or mismatched cook manifest.")
            result["runtime_report"] = runtime_report
            result["cook_manifest"] = manifest
        elif plan is not None:
            observed = capture.get("scene_transform_inspections", [])
            if [item["id"] for item in observed] != [edit.object_id for edit in plan.edits]:
                raise ToolError("Qt returned different scene transform preview objects.")
            result["objects"] = {item["id"]: Transform.from_report(item).model_dump(mode="json") for item in observed}
        elif game_preview is not None:
            ticks = capture.get("game_ticks")
            if (capture.get("game_preview") != game_preview or capture.get("frames") != frames or
                    type(ticks) is not int or ticks < 0):
                raise ToolError("Qt returned a different Game scenario or frame count.")
            result.update(game_preview=game_preview, render_frame=render_frame, game_ticks=ticks)
        else:
            result["asset_id"] = asset_id
        return result, image

    def compare_captures(self, editor: Path, saved: bytes, draft: bytes) -> dict[str, Any]:
        with TemporaryDirectory(prefix="phlosion-viewport-comparison-") as directory:
            reference, candidate = (Path(directory, name) for name in ("saved.png", "draft.png"))
            reference.write_bytes(saved)
            candidate.write_bytes(draft)
            output = run_native([str(editor), f"--compare-viewport-images={reference}", str(candidate)],
                                self.working_directory, self.timeout, (), "Qt viewport comparison", self.environment)
        try:
            report = json.loads(output)
        except ValueError as error:
            raise ToolError("Qt did not produce a valid viewport comparison.") from error
        if (not isinstance(report, dict) or report.get("schema") != "phlosion-viewport-image-comparison-v1" or
                (report.get("width"), report.get("height")) != (640, 360)):
            raise ToolError("Qt returned a mismatched viewport comparison.")
        return report


def create_server(scene: SceneCommand, allow_write: bool, qt_editor: Path | None, supports_cook: bool,
                  forge: Path | None, workspace: Path | None) -> MCPServer:
    server = MCPServer("Phlosion Scene")
    read_only = ToolAnnotations(read_only_hint=True, open_world_hint=False)

    if forge is not None and workspace is not None:
        @server.tool(annotations=read_only)
        def inspect_static_model_candidate(path: CandidatePath) -> dict[str, Any]:
            """Inspect one glTF or GLB source in the project's asset workspace before importing it."""
            try:
                relative = portable_relative_path(path)
                candidate_root = workspace.resolve(strict=True)
                source = candidate_root.joinpath(*relative.parts).resolve(strict=True)
            except (OSError, ValueError) as error:
                raise ToolError(f"Could not open workspace candidate. {error}") from error
            if (candidate_root == scene.project.parent or not candidate_root.is_relative_to(scene.project.parent)
                    or not source.is_relative_to(candidate_root) or not source.is_file()):
                raise ToolError("Choose a model file inside the project's asset workspace.")
            output = run_native([str(forge), "inspect-static", f"--source={source}"], scene.working_directory,
                                scene.timeout, (FORGE_REPORT_PREFIX,), "Forge", scene.environment)
            report = read_native_report(output, FORGE_REPORT_PREFIX)
            if report.get("schema") != "phlosion-static-model-candidate-v1":
                raise ToolError("Forge returned an unexpected model candidate report.")
            return report | {"workspace_path": source.relative_to(candidate_root).as_posix()}

    @server.tool(annotations=read_only)
    def inspect_scene(object_ids: ObjectIds | None = None, measure_meshes: bool = False) -> dict[str, Any]:
        """Read saved objects and capabilities. Request mesh_bounds for specific mesh IDs in translation units."""
        if measure_meshes and not object_ids:
            raise ToolError("Supply object IDs for mesh measurements.")
        arguments = [f"--measure-mesh={item}" for item in object_ids] if measure_meshes and object_ids else []
        report = scene.run(*arguments)
        if object_ids is not None:
            objects = {item["id"]: item for item in report["layout_objects"]}
            for object_id in object_ids:
                if object_id not in objects:
                    raise ToolError(f"Unknown scene object {object_id!r}.")
            report["layout_objects"] = [objects[object_id] for object_id in object_ids]
        return report

    @server.tool(annotations=read_only)
    def inspect_actor_details(object_id: ObjectId) -> dict[str, Any]:
        """Read project-specific Inspector values and the selected actor's camera pose when available."""
        return scene.run(f"--actor-details={object_id}")["actor_details"]

    @server.tool(annotations=read_only)
    def prepare_actor_field_edit(object_id: ObjectId, field_id: ObjectId, value: ActorFieldValue) -> ActorFieldPlan:
        """Read the saved value and validate a proposed Inspector field change without saving the scene."""
        details = inspect_actor_details(object_id)
        field = next((field for field in details["fields"] if field["id"] == field_id), None)
        if field is None:
            raise ToolError(f"Unknown Inspector field {field_id!r} on {object_id!r}.")
        plan = ActorFieldPlan(project_id=scene.project_id, scene_id=scene.scene_id, object_id=object_id,
                              field_id=field_id, expected=field["value"], value=value)
        scene.actor_field_report(plan)
        return plan

    @server.tool(annotations=read_only)
    def list_assets(offset: Annotated[int, Field(ge=0)] = 0,
                    limit: Annotated[int, Field(ge=1, le=200)] = 50,
                    query: AssetSearch = "", category: AssetSearch = "",
                    source: Literal["all", "cooked", "project"] = "all",
                    use: Literal["all", "previewable", "placeable"] = "all",
                    origin: Literal["all", "project", "library", "workspace"] = "all") -> dict[str, Any]:
        """Search available assets by text, category and descendants, source, and supported use. Return a page of matches."""
        arguments = ["--assets"]
        for flag, value in (("asset-query", query.strip()), ("asset-category", category.strip())):
            if value:
                arguments.append(f"--{flag}={value}")
        if source != "all":
            arguments.append(f"--asset-source={source}")
        if origin != "all":
            arguments.append(f"--asset-origin={origin}")
        if use != "all":
            arguments.append(f"--asset-use={use}")
        assets = scene.run(*arguments)["assets"]
        return {"offset": offset, "total": len(assets), "assets": assets[offset:offset + limit]}

    @server.tool(annotations=read_only)
    def inspect_asset(asset_id: ObjectId) -> dict[str, Any]:
        """Verify a catalog asset and read its available cooked metadata."""
        return scene.run(f"--asset={asset_id}")["asset"]

    @server.tool(annotations=read_only)
    def validate_cooked_assets(offset: Annotated[int, Field(ge=0)] = 0,
                               limit: Annotated[int, Field(ge=1, le=200)] = 50) -> dict[str, Any]:
        """Check cooked assets in the project's mounted content and return a page of diagnostics."""
        report = scene.validate_assets()
        issues = report["issues"]
        return report | {"valid": not issues, "offset": offset, "total_issues": len(issues),
                         "issues": issues[offset:offset + limit]}

    @server.tool(annotations=read_only)
    def prepare_asset_placement(asset_id: ObjectId) -> dict[str, Any]:
        """Prepare a guarded placement plan for review in Qt without changing the saved scene."""
        report = scene.run("--assets")
        matches = [asset for asset in report["assets"] if asset["id"] == asset_id]
        if len(matches) != 1 or not matches[0]["scene_instantiable"]:
            raise ToolError(f"Asset {asset_id!r} is unavailable for scene placement.")
        asset = matches[0]
        plan = {
            "schema": "phlosion-asset-placement-plan-v1",
            "project_id": scene.project_id,
            "scene_id": scene.scene_id,
            "asset_id": asset_id,
            "asset_path": asset["path"],
            "asset_type": asset["type"],
            "expected_object_ids": sorted(item["id"] for item in report["layout_objects"]),
        }
        if revision := report.get("layout_revision"):
            plan["expected_layout_revision"] = revision
        return plan

    @server.tool(annotations=read_only)
    def list_game_previews() -> dict[str, Any]:
        """Read the Game scenarios offered in the selected project scene."""
        return {"scene_id": scene.scene_id, "scenarios": scene.run("--game-previews")["game_previews"]}

    @server.tool(annotations=read_only)
    def list_project_commands() -> dict[str, Any]:
        """Read the project's commands and their option fields in the selected scene."""
        return {"scene_id": scene.scene_id, "commands": scene.run("--project-commands")["project_commands"]}

    @server.tool(annotations=read_only)
    def prepare_transforms(edits: Edits) -> EditPlan:
        """Capture current transforms and prepare a guarded plan for the requested changes."""
        if len({edit.object_id for edit in edits}) != len(edits):
            raise ToolError("A scene transform plan requires distinct object IDs.")
        objects = {item["id"]: item for item in scene.run()["layout_objects"]}
        guarded = []
        for edit in edits:
            if edit.object_id not in objects:
                raise ToolError(f"Unknown scene object {edit.object_id!r}.")
            guarded.append(GuardedEdit(object_id=edit.object_id, update=edit.update,
                                       expected=Transform.from_report(objects[edit.object_id])))
        plan = EditPlan(project_id=scene.project_id, scene_id=scene.scene_id, edits=guarded)
        scene.guard_dependents(plan)
        return plan

    @server.tool(annotations=read_only)
    def prepare_arrangement(object_ids: ArrangementObjectIds, axis: PositionAxis,
                            mode: ArrangementMode, gap: Gap | None = None) -> ArrangementPlan:
        """Prepare a guarded pivot or mesh arrangement. Only fixed_gap takes a gap in translation units."""
        if (mode == "fixed_gap") != (gap is not None):
            raise ToolError("Supply gap for fixed_gap only.")
        measured = mode in ("low_edge", "bounds_center", "high_edge", "equal_gaps", "fixed_gap")
        objects = inspect_scene(object_ids, measure_meshes=measured)["layout_objects"]
        coordinate_system = objects[0]["coordinate_system"]
        if not coordinate_system:
            raise ToolError("Selected objects need a shared position coordinate system.")
        plan = ArrangementPlan(project_id=scene.project_id, scene_id=scene.scene_id,
                               arrangement=Arrangement(coordinate_system=coordinate_system, axis=axis, mode=mode, gap=gap),
                               edits=[ArrangementEdit(object_id=item["id"], expected=Transform.from_report(item),
                                                      expected_bounds=item.get("mesh_bounds")) for item in objects])
        scene.guard_dependents(plan)
        return plan

    if qt_editor is not None:
        def require_game_preview(preview_id: str) -> None:
            previews = list_game_previews()["scenarios"]
            if sum(preview["id"] == preview_id for preview in previews) != 1:
                raise ToolError(f"No unique Game scenario {preview_id!r} is available in this scene.")

        def record_viewport(renderer: Renderer, seconds: float, preview_id: str | None,
                            camera: CameraPose | None, save_recording: bool = False) -> dict[str, Any]:
            if preview_id is not None:
                if camera is not None:
                    raise ToolError("A Scene camera cannot be used with a Game scenario.")
                require_game_preview(preview_id)
            return scene.record_performance(qt_editor, renderer, seconds, preview_id, camera, save_recording)

        @server.tool(annotations=read_only)
        def record_viewport_performance(renderer: Renderer = "auto", seconds: RecordingSeconds = 5,
                                        preview_id: ObjectId | None = None,
                                        camera: CameraPose | None = None) -> dict[str, Any]:
            """Measure 1280x720 Qt viewport timings. Supply a Game scenario ID to measure it instead of Scene."""
            return record_viewport(renderer, seconds, preview_id, camera)

        if allow_write:
            @server.tool(annotations=ToolAnnotations(read_only_hint=False, destructive_hint=False,
                                                     idempotent_hint=False, open_world_hint=False))
            def save_viewport_performance(renderer: Renderer = "auto", seconds: RecordingSeconds = 5,
                                          preview_id: ObjectId | None = None,
                                          camera: CameraPose | None = None) -> dict[str, Any]:
                """Record a hidden Qt viewport and save the full report in the project's performance folder."""
                return record_viewport(renderer, seconds, preview_id, camera, save_recording=True)

        @server.tool(annotations=read_only, structured_output=False)
        def capture_viewport(renderer: Renderer = "auto",
                             asset_id: ObjectId | None = None,
                             camera: CameraPose | None = None) -> list[ImageContent | TextContent]:
            """Render the saved scene or a catalog asset in a hidden Qt viewport and return a PNG."""
            if asset_id is not None and camera is not None:
                raise ToolError("A Scene camera cannot be used in Asset Preview.")
            return capture_response(*scene.capture(qt_editor, renderer, asset_id, camera=camera))

        @server.tool(annotations=read_only, structured_output=False)
        def preview_transforms(plan: TransformPlan, renderer: Renderer = "auto",
                               camera: CameraPose | None = None,
                               compare_saved: bool = False) -> list[ImageContent | TextContent]:
            """Render a guarded transform plan in a hidden Qt Scene and return its PNG and preview poses.

            Set compare_saved to measure changed pixels against a second capture using the same camera and renderer.
            Multiple objects require project batch-preview support.
            """
            report, draft = scene.capture(qt_editor, renderer, plan=plan, camera=camera)
            if compare_saved:
                pose = CameraPose.model_validate(report["camera"])
                baseline, saved = scene.capture(qt_editor, report["renderer"], camera=pose)
                if baseline["camera"] != report["camera"]:
                    raise ToolError("The saved viewport did not use the draft's camera.")
                report["saved_comparison"] = scene.compare_captures(qt_editor, saved, draft)
            return capture_response(report, draft)

        @server.tool(annotations=read_only, structured_output=False)
        def capture_game_preview(preview_id: ObjectId, renderer: Renderer = "auto", render_frame: GameRenderFrame = 8,
                                 key_events: GameKeys | None = None) -> list[ImageContent | TextContent]:
            """Run a Game scenario in hidden Qt and return its PNG and fixed game tick count.

            Render frames are zero-based. Optional one-based SDL key events require the project's SDL input adapter.
            """
            require_game_preview(preview_id)
            event_frames = [event.frame for event in key_events or []]
            if event_frames and (event_frames != sorted(event_frames) or event_frames[-1] > render_frame + 1):
                raise ToolError("Game key events must be in frame order and fit inside the capture.")
            return capture_response(*scene.capture(qt_editor, renderer, game_preview=preview_id, render_frame=render_frame,
                                                   key_events=key_events))

        if supports_cook:
            @server.tool(annotations=read_only, structured_output=False)
            def capture_cooked_scene(renderer: Renderer = "auto") -> list[ImageContent | TextContent]:
                """Cook the saved scene and return its standalone PNG, runtime report, and cooked file inventory."""
                return capture_response(*scene.capture(qt_editor, renderer, cooked=True))

    if allow_write:
        @server.tool(annotations=ToolAnnotations(destructive_hint=True, idempotent_hint=False, open_world_hint=False))
        def apply_transforms(plan: TransformPlan) -> AppliedTransforms:
            """Save a prepared plan as one batch and return a guarded reverse plan."""
            return scene.apply(plan)

        @server.tool(annotations=ToolAnnotations(destructive_hint=True, idempotent_hint=False, open_world_hint=False))
        def apply_actor_field_edit(plan: ActorFieldPlan) -> AppliedActorField:
            """Save one guarded Inspector field and return a reverse plan when the saved field remains available."""
            edit = scene.actor_field_report(plan, write=True)
            reverse = None
            if edit.after is not None:
                reverse = plan.model_copy(update={"expected": edit.after, "value": edit.before})
            return AppliedActorField(edit=edit, reverse=reverse)
    return server


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tool", required=True, type=Path, help="Path to PhlosionSceneEdit.")
    parser.add_argument("--project", required=True, type=Path, help="Path to the trusted Phlosion project descriptor.")
    parser.add_argument("--scene", required=True, help="Stable scene ID.")
    parser.add_argument("--qt-editor", type=Path, help="Path to PhlosionQtEditor to enable viewport capture.")
    parser.add_argument("--forge", type=Path, help="Path to PhlosionForge to inspect models in the project workspace.")
    parser.add_argument("--working-directory", type=Path, help="Native scene tool working directory.")
    parser.add_argument("--environment-file", type=Path, help="Project environment overrides for native tools as JSON.")
    parser.add_argument("--timeout", default=120.0, type=float, help="Native scene tool timeout in seconds.")
    parser.add_argument("--allow-write", action="store_true", help="Expose guarded scene save tools.")
    args = parser.parse_args()
    if not 0 < args.timeout <= 900:
        parser.error("--timeout must be between 0 and 900 seconds.")
    if not args.scene:
        parser.error("--scene requires a stable scene ID.")
    try:
        project = args.project.resolve(strict=True)
        executable = args.tool.resolve(strict=True)
        if not executable.is_file() or not project.is_file():
            raise ValueError("The tool and project must be files.")
        descriptor = json.loads(project.read_text(encoding="utf-8-sig"))
        project_id = descriptor["project_id"]
        if not isinstance(project_id, str) or not project_id:
            raise ValueError("The project descriptor requires a project_id.")
        working_dir = args.working_directory.resolve(strict=True) if args.working_directory else project.parent
        if not working_dir.is_dir():
            raise ValueError("The working directory must be a directory.")
        qt_editor = args.qt_editor.resolve(strict=True) if args.qt_editor else None
        if qt_editor is not None and not qt_editor.is_file():
            raise ValueError("The Qt editor must be an executable file.")
        forge = args.forge.resolve(strict=True) if args.forge else None
        workspace = None
        if forge is not None:
            configured = descriptor.get("asset_browser_workspace")
            if not forge.is_file() or not isinstance(configured, str) or not configured:
                raise ValueError("--forge requires a PhlosionForge executable and a project asset_browser_workspace.")
            workspace = project.parent.joinpath(*portable_relative_path(configured).parts)
        environment = native_environment(args.environment_file)
    except (OSError, TypeError, ValueError, KeyError) as error:
        parser.error(str(error))
    scene = SceneCommand(executable, project, project_id, args.scene, working_dir, args.timeout, environment)
    play = descriptor.get("cook_and_play")
    startup = descriptor.get("startup_scene")
    startup_id = startup.get("scene_id") if isinstance(startup, dict) else None
    supports_cook = (isinstance(play, dict) and play.get("supports_capture") is True and
                     (play.get("supports_scene_selection") is True or args.scene == startup_id))
    create_server(scene, args.allow_write, qt_editor, supports_cook, forge, workspace).run(transport="stdio")


if __name__ == "__main__":
    main()
