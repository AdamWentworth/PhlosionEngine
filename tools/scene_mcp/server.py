"""Expose the saved Phlosion scene and asset catalog over a local MCP stdio connection."""

import argparse
import json
import subprocess
from dataclasses import dataclass
from pathlib import Path
from tempfile import TemporaryDirectory
from typing import Annotated, Any, Self

from mcp.server import MCPServer
from mcp.server.mcpserver.exceptions import ToolError
from mcp.types import ToolAnnotations
from pydantic import BaseModel, ConfigDict, Field, FiniteFloat, StrictBool, model_validator


ObjectId = Annotated[str, Field(min_length=1)]
Component = Annotated[FiniteFloat, Field(strict=True, ge=-3.4028234663852886e38, le=3.4028234663852886e38)]
Vector3 = tuple[Component, Component, Component]
ObjectIds = Annotated[list[ObjectId], Field(min_length=1, max_length=128)]
TRANSFORM_FIELDS = ("translation", "rotation_degrees", "scale", "suppressed")
REPORT_PREFIX = "[PhlosionSceneEdit] "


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


class EditPlan(BaseModel):
    model_config = ConfigDict(extra="forbid")

    project_id: str
    scene_id: str
    edits: Annotated[list[GuardedEdit], Field(min_length=1, max_length=128)]

    @model_validator(mode="after")
    def require_distinct_objects(self) -> Self:
        if len({edit.object_id for edit in self.edits}) != len(self.edits):
            raise ValueError("A scene transform plan requires distinct object IDs.")
        return self

    def scene_script(self) -> dict[str, Any]:
        steps = [
            {"frame": frame, "op": "expect", "object": edit.object_id,
             **edit.expected.model_dump(mode="json")}
            for frame, edit in enumerate(self.edits)
        ]
        steps.append({
            "frame": len(steps),
            "op": "apply_batch",
            "edits": [{"object": edit.object_id, **edit.update.model_dump(mode="json", exclude_none=True)}
                      for edit in self.edits],
        })
        return {"schema": "phlosion-scene-transform-script-v1", "project_id": self.project_id,
                "scene_id": self.scene_id, "steps": steps}


class AppliedTransforms(BaseModel):
    objects: dict[str, Transform]
    reverse: EditPlan


@dataclass(frozen=True)
class SceneCommand:
    executable: Path
    project: Path
    project_id: str
    scene_id: str
    working_directory: Path
    timeout: float

    def run(self, *arguments: str) -> dict[str, Any]:
        command = [str(self.executable), f"--project={self.project}", f"--scene={self.scene_id}", *arguments]
        try:
            completed = subprocess.run(command, cwd=self.working_directory,
                                       stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                       encoding="utf-8", errors="replace", timeout=self.timeout, check=False)
        except subprocess.TimeoutExpired as error:
            raise ToolError(f"Scene command exceeded {self.timeout:g} seconds.") from error
        except (OSError, ValueError) as error:
            raise ToolError(f"Could not launch the scene command. {error}") from error
        if completed.returncode:
            errors = [line[len(REPORT_PREFIX):] for line in completed.stderr.splitlines()
                      if line.startswith(REPORT_PREFIX)]
            reason = errors[-1] if errors else f"Scene command exited with status {completed.returncode}."
            raise ToolError(reason)
        reports = [line[len(REPORT_PREFIX):] for line in completed.stdout.splitlines()
                   if line.startswith(REPORT_PREFIX)]
        if len(reports) != 1:
            raise ToolError("The scene command produced an unexpected report.")
        report = json.loads(reports[0])
        if (report.get("schema") != "phlosion-scene-edit-report-v1"
                or report.get("project_id") != self.project_id or report.get("scene_id") != self.scene_id):
            raise ToolError("The scene command returned a different project or scene.")
        return report

    def apply(self, plan: EditPlan) -> AppliedTransforms:
        if (plan.project_id, plan.scene_id) != (self.project_id, self.scene_id):
            raise ToolError("The plan belongs to a different project or scene.")
        with TemporaryDirectory(prefix="phlosion-scene-mcp-") as directory:
            source = Path(directory, "edit.json")
            source.write_text(json.dumps(plan.scene_script(), allow_nan=False), encoding="utf-8")
            report = self.run(f"--script={source}", "--write")
        items = {item["id"]: item for item in report["layout_objects"]}
        updated = {edit.object_id: Transform.from_report(items[edit.object_id]) for edit in plan.edits}
        reverse = EditPlan(project_id=plan.project_id, scene_id=plan.scene_id, edits=[
            GuardedEdit(object_id=edit.object_id, expected=updated[edit.object_id],
                       update=TransformUpdate.model_validate(edit.expected.model_dump()))
            for edit in plan.edits
        ])
        return AppliedTransforms(objects=updated, reverse=reverse)


def create_server(scene: SceneCommand, allow_write: bool) -> MCPServer:
    server = MCPServer("Phlosion Scene")
    read_only = ToolAnnotations(read_only_hint=True, open_world_hint=False)

    @server.tool(annotations=read_only)
    def inspect_scene(object_ids: ObjectIds | None = None) -> dict[str, Any]:
        """Read the saved scene's objects and their transform capabilities."""
        report = scene.run()
        if object_ids is not None:
            objects = {item["id"]: item for item in report["layout_objects"]}
            for object_id in object_ids:
                if object_id not in objects:
                    raise ToolError(f"Unknown scene object {object_id!r}.")
            report["layout_objects"] = [objects[object_id] for object_id in object_ids]
        return report

    @server.tool(annotations=read_only)
    def list_assets(offset: Annotated[int, Field(ge=0)] = 0,
                    limit: Annotated[int, Field(ge=1, le=200)] = 50) -> dict[str, Any]:
        """Read a page of the cooked and project runtime assets available to this project."""
        assets = scene.run("--assets")["assets"]
        return {"offset": offset, "total": len(assets), "assets": assets[offset:offset + limit]}

    @server.tool(annotations=read_only)
    def inspect_asset(asset_id: ObjectId) -> dict[str, Any]:
        """Verify a catalog asset and read its available cooked metadata."""
        return scene.run(f"--asset={asset_id}")["asset"]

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
        return EditPlan(project_id=scene.project_id, scene_id=scene.scene_id, edits=guarded)

    if allow_write:
        @server.tool(annotations=ToolAnnotations(destructive_hint=True, idempotent_hint=False, open_world_hint=False))
        def apply_transforms(plan: EditPlan) -> AppliedTransforms:
            """Save a prepared plan as one batch and return a guarded reverse plan."""
            return scene.apply(plan)
    return server


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tool", required=True, type=Path, help="Path to PhlosionSceneEdit.")
    parser.add_argument("--project", required=True, type=Path, help="Path to the trusted Phlosion project descriptor.")
    parser.add_argument("--scene", required=True, help="Stable scene ID.")
    parser.add_argument("--working-directory", type=Path, help="Native scene tool working directory.")
    parser.add_argument("--timeout", default=120.0, type=float, help="Native scene tool timeout in seconds.")
    parser.add_argument("--allow-write", action="store_true", help="Expose the guarded scene save tool.")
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
    except (OSError, TypeError, ValueError, KeyError) as error:
        parser.error(str(error))
    scene = SceneCommand(executable, project, project_id, args.scene, working_dir, args.timeout)
    create_server(scene, args.allow_write).run(transport="stdio")


if __name__ == "__main__":
    main()
