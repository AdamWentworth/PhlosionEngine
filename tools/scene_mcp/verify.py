"""Verify the MCP bridge with the real PhlosionSceneEdit executable and a disposable scene."""

import argparse
import asyncio
import base64
import copy
import json
import os
import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory
from typing import Any

from mcp import Client, StdioServerParameters


async def call(client: Client, name: str, arguments: dict[str, Any] | None = None) -> dict[str, Any]:
    result = await client.call_tool(name, arguments)
    if result.is_error or result.structured_content is None:
        raise AssertionError(result.content)
    return result.structured_content


async def rejects(client: Client, name: str, arguments: dict[str, Any], message: str) -> None:
    result = await client.call_tool(name, arguments)
    assert result.is_error and any(message in getattr(item, "text", "") for item in result.content), result.content


async def capture(client: Client, tool: str, arguments: dict[str, Any]) -> tuple[bytes, dict[str, Any]]:
    result = await client.call_tool(tool, arguments)
    assert not result.is_error, result.content
    status, image = result.content
    assert status.type == "text" and image.type == "image"
    details = json.loads(status.text)
    assert details["renderer"] == arguments["renderer"]
    assert details["project_id"] == "phlosion-public-asset-fixture"
    assert details["scene_id"] == "fixture/scene"
    assert (details["width"], details["height"]) == (640, 360)
    assert image.mime_type == "image/png"
    return base64.b64decode(image.data, validate=True), details


async def viewport(client: Client, renderer: str, asset_id: str | None = None) -> bytes:
    image, details = await capture(client, "capture_viewport", {"renderer": renderer, "asset_id": asset_id})
    assert details["asset_id"] == asset_id
    return image


async def cooked_scene(client: Client, renderer: str) -> tuple[bytes, dict[str, Any], dict[str, Any]]:
    image, details = await capture(client, "capture_cooked_scene", {"renderer": renderer})
    report = details["runtime_report"]
    assert report["host"] == "runtime" and report["actual_backend"] == renderer
    assert report["active"]["root"] == "fixture/scene-a"
    manifest = details["cook_manifest"]
    files = manifest["files"]
    paths = [file["path"] for file in files]
    assert manifest["scene_id"] == details["scene_id"]
    assert paths == sorted(set(paths))
    assert any(path.endswith(".phscene") for path in paths) and any(path.endswith(".phmesh") for path in paths)
    assert all(file["kind"] == "file" and file["bytes"] > 0 and re.fullmatch(r"[a-f0-9]{64}", file["sha256"])
               for file in files)
    return image, report["objects"], manifest


async def preview(client: Client, renderer: str, plan: dict[str, Any]) -> bytes:
    image, details = await capture(client, "preview_transforms", {"renderer": renderer, "plan": plan})
    expected = {edit["object_id"]: edit["expected"] | {field: value for field, value in edit["update"].items()
                                                        if value is not None} for edit in plan["edits"]}
    assert details["objects"] == expected, (details["objects"], expected)
    return image


async def verify(binary: Path, root: Path, qt_editor: Path | None, forge: Path | None) -> None:
    executable_suffix = ".exe" if sys.platform == "win32" else ""
    if sys.platform == "win32":
        plugin = binary / "PublicAssetFixtureEditorPlugin.dll"
    else:
        plugin_suffix = ".dylib" if sys.platform == "darwin" else ".so"
        plugin = binary / f"libPublicAssetFixtureEditorPlugin{plugin_suffix}"
    subprocess.run([binary / f"PhlosionEditorSceneTransformTests{executable_suffix}", plugin, root / "seed"],
                   check=True, timeout=30)
    descriptor = root / "phlosion.project.json"
    shutil.copyfile(binary / "PublicAssetFixture.phlosion.project.json", descriptor)
    shutil.copy(plugin, root)
    authored = root / "scenes" / "fixture.scene.json"
    authored.parent.mkdir()
    seed, = (root / "seed").glob("scene edit */fixture.scene.json")
    shutil.copyfile(seed, authored)
    original = authored.read_bytes()
    nodes = json.loads(original)["nodes"]
    ids = [node["id"] for node in nodes]
    assert len(ids) == 2
    requested = [{"object_id": object_id, "update": {"translation": [x, 0.25, 0], "suppressed": False}}
                 for object_id, x in zip(ids, (1.625, 2.5), strict=True)]
    tool = binary / f"PhlosionSceneEdit{executable_suffix}"
    project_environment = root / "scene environment.json"
    project_environment.write_text(json.dumps({"PHLOSION_FIXTURE_CASE": "a-frame0", "PHLOSION_FIXTURE_LOGICAL_FRAME": None}),
                                   encoding="utf-8")
    arguments = ["-B", str(Path(__file__).with_name("server.py")), "--tool", str(tool),
                 "--project", str(descriptor), "--scene", "fixture/scene", "--environment-file", str(project_environment)]
    read_tools = {"inspect_scene", "inspect_actor_details", "list_assets", "inspect_asset", "validate_cooked_assets",
                  "list_game_previews", "list_project_commands", "prepare_transforms", "prepare_arrangement",
                  "prepare_asset_placement", "prepare_actor_field_edit"}
    environment = {"PHLOSION_FIXTURE_CASE": "not-an-authored-case", "PHLOSION_FIXTURE_LOGICAL_FRAME": "invalid"}
    if forge is not None:
        workspace = root / "Candidate Workspace"
        models = workspace / "props"
        models.mkdir(parents=True)
        settings = json.loads(descriptor.read_bytes())
        settings["asset_browser_workspace"] = workspace.name
        descriptor.write_text(json.dumps(settings), encoding="utf-8")
        triangle = struct.pack("<9f", 0, 0, 0, 1, 0, 0, 0, 1, 0)
        (models / "triangle.bin").write_bytes(triangle)
        source = models / "Scope Check.gltf"
        source.write_text(json.dumps({
            "asset": {"version": "2.0"}, "scenes": [{"nodes": [0]}], "scene": 0,
            "nodes": [{"mesh": 0}], "meshes": [{"primitives": [{"attributes": {"POSITION": 0}}]}],
            "accessors": [{"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3",
                           "min": [0, 0, 0], "max": [1, 1, 0]}],
            "bufferViews": [{"buffer": 0, "byteLength": len(triangle)}],
            "buffers": [{"byteLength": len(triangle), "uri": "triangle.bin"}],
        }), encoding="utf-8")
        outside = root / "outside.gltf"
        shutil.copyfile(source, outside)
        arguments += ["--forge", str(forge.resolve(strict=True))]
        read_tools.add("inspect_static_model_candidate")
    if qt_editor is not None:
        for name in ("PublicAssetFixtureCook", "PublicAssetFixtureRuntime"):
            shutil.copy2(binary / f"{name}{executable_suffix}", root)
        arguments += ["--qt-editor", str(qt_editor.resolve(strict=True))]
        read_tools.update({"capture_viewport", "capture_cooked_scene", "capture_game_preview", "preview_transforms",
                           "record_viewport_performance"})
        if sys.platform == "win32":
            for name in ("dxcompiler.dll", "dxil.dll"):
                shutil.copy2(binary / name, root)
            environment["PATH"] = os.pathsep.join((str(binary), os.environ.get("PATH", "")))
        elif sys.platform == "linux":
            names = ("DISPLAY", "XAUTHORITY", "XDG_RUNTIME_DIR", "QT_QPA_PLATFORM", "SDL_VIDEODRIVER",
                     "LD_LIBRARY_PATH", "VK_DRIVER_FILES", "VK_ICD_FILENAMES", "LP_NUM_THREADS")
            environment.update({name: os.environ[name] for name in names if name in os.environ})
    read_only = StdioServerParameters(command=sys.executable, args=arguments, env=environment)
    baseline = {}
    cooked_baseline = {}
    game_baseline = {}
    previews = {}
    alternate_views = {}
    camera = {"position": [-4, 3, 4], "target": [0, 0.5, 0]}
    async with Client(read_only, read_timeout_seconds=245) as client:
        assert client.protocol_version == "2026-07-28"
        tools = (await client.list_tools()).tools
        assert {tool.name for tool in tools} == read_tools
        assert all(tool.annotations.read_only_hint for tool in tools)
        if forge is not None:
            candidate = await call(client, "inspect_static_model_candidate", {"path": "props/Scope Check.gltf"})
            assert candidate["suggested_asset_id"] == "scope-check" and candidate["triangles"] == 1
            assert candidate["workspace_path"] == "props/Scope Check.gltf"
            assert [entry["path"] for entry in candidate["sources"]] == ["Scope Check.gltf", "triangle.bin"]
            assert re.fullmatch(r"[0-9a-f]{16}", candidate["source_hash"])
            assert not (root / "content").exists()
            for path in ("../outside.gltf", str(outside)):
                await rejects(client, "inspect_static_model_candidate", {"path": path}, "relative path")
        games = await call(client, "list_game_previews")
        assert games["scene_id"] == "fixture/scene"
        scenario, = games["scenarios"]
        assert scenario["id"] == "fixture/marker-playback" and scenario["scene_id"] == "fixture/scene"
        commands = await call(client, "list_project_commands")
        assert commands["scene_id"] == "fixture/scene"
        command, = commands["commands"]
        assert command["id"] == "fixture-status" and command["fields"] == [] and not command["confirmation_required"]
        report = await call(client, "inspect_scene", {"object_ids": ids})
        assert [item["id"] for item in report["layout_objects"]] == ids
        assert all(item["coordinate_system"] and item["editable"]["translation"] for item in report["layout_objects"])
        marker = await call(client, "inspect_actor_details", {"object_id": "marker"})
        assert marker["object_id"] == "marker" and marker["editable"]
        fields = {field["id"]: field for field in marker["fields"]}
        layout_marker = next(item for item in report["layout_objects"] if item["id"] == "marker")
        assert fields["marker-enabled"]["type"] == "boolean"
        assert fields["marker-enabled"]["value"] is (not layout_marker["suppressed"])
        assert fields["marker-scale-x"]["type"] == "number"
        assert fields["marker-scale-x"]["value"] == layout_marker["scale"][0]
        await rejects(client, "inspect_actor_details", {"object_id": "fixture/missing"}, "Unknown scene object")

        enabled = fields["marker-enabled"]["value"]
        old_scale = fields["marker-scale-x"]["value"]
        visibility = await call(client, "prepare_actor_field_edit", {
            "object_id": "marker", "field_id": "marker-enabled", "value": not enabled})
        scale = await call(client, "prepare_actor_field_edit", {
            "object_id": "marker", "field_id": "marker-scale-x", "value": old_scale + 0.5})
        assert visibility["expected"] is enabled and visibility["value"] is (not enabled)
        assert scale["expected"] == old_scale and scale["value"] == old_scale + 0.5
        await rejects(client, "prepare_actor_field_edit", {"object_id": "marker", "field_id": "marker-scale-x",
                      "value": False}, "must match")
        await rejects(client, "prepare_actor_field_edit", {"object_id": "marker", "field_id": "marker-scale-x",
                      "value": -1}, "outside the Inspector field range")
        assert authored.read_bytes() == original
        valid = await call(client, "validate_cooked_assets")
        assert valid["valid"] and valid["total_issues"] == 0
        content = root / "content"
        content.mkdir(exist_ok=True)
        bad_assets = [content / "broken-a.phlo", content / "broken-b.phlo"]
        try:
            for bad in bad_assets:
                bad.write_text("invalid package", encoding="utf-8")
            for offset, bad in enumerate(bad_assets):
                invalid = await call(client, "validate_cooked_assets", {"limit": 1, "offset": offset})
                assert not invalid["valid"] and invalid["total_issues"] == 2 and invalid["offset"] == offset
                issue, = invalid["issues"]
                assert issue["path"] == f"content/{bad.name}" and issue["diagnostic"]
            beyond = await call(client, "validate_cooked_assets", {"offset": 2})
            assert not beyond["valid"] and beyond["issues"] == [] and beyond["total_issues"] == 2
        finally:
            for bad in bad_assets:
                bad.unlink(missing_ok=True)

        page = await call(client, "list_assets", {"limit": 1})
        assert page["total"] > 0 and len(page["assets"]) == 1
        asset_id = page["assets"][0]["id"]
        assert (await call(client, "inspect_asset", {"asset_id": asset_id}))["id"] == asset_id
        await rejects(client, "inspect_asset", {"asset_id": "fixture/missing"}, "No asset with ID or path")
        catalog = await call(client, "list_assets", {"limit": 200})
        assets = catalog["assets"]
        previewable = [item for item in assets if item["project_runtime"] and item["previewable"]]
        assert len(previewable) >= 2
        filters = {"source": "project", "use": "previewable", "limit": 1}
        for offset, asset in enumerate(previewable):
            filtered = await call(client, "list_assets", {**filters, "offset": offset})
            assert filtered == {"offset": offset, "total": len(previewable), "assets": [asset]}
        assert (await call(client, "list_assets", {**filters, "offset": len(previewable)}))["assets"] == []
        selected = previewable[0]
        matches = await call(client, "list_assets", {"query": f" {selected['id'].upper()} ",
                                                    "category": selected["category"].split("/")[0]})
        assert any(item["id"] == selected["id"] for item in matches["assets"])
        assert (await call(client, "list_assets", {"category": "fixture/no-such-category"}))["total"] == 0
        search = await call(client, "list_assets", {"query": f"{selected['id']} \"{selected['type']}\"",
                                                     "origin": "project", "source": "project"})
        assert any(item["id"] == selected["id"] for item in search["assets"])
        for origin in ("library", "workspace"):
            assert (await call(client, "list_assets", {"origin": origin, "source": "project"}))["total"] == 0
        placeable = next(item for item in assets if item["scene_instantiable"])
        placement = await call(client, "prepare_asset_placement", {"asset_id": placeable["id"]})
        saved_scene = await call(client, "inspect_scene")
        assert placement["expected_object_ids"] == sorted(item["id"] for item in saved_scene["layout_objects"])
        assert placement["expected_layout_revision"].startswith("v1-")
        await rejects(client, "prepare_asset_placement", {"asset_id": "fixture/missing"}, "unavailable for scene placement")
        placement_path = root / "prepared placement.json"
        placement_path.write_text(json.dumps(placement), encoding="utf-8")
        placement_command = [tool, f"--project={descriptor}", "--scene=fixture/scene",
                             f"--placement-plan={placement_path}"]
        examined = subprocess.run(placement_command, check=True, capture_output=True, text=True, timeout=30)
        prefix = "[PhlosionSceneEdit] "
        report_line, = (line[len(prefix):] for line in examined.stdout.splitlines() if line.startswith(prefix))
        assert json.loads(report_line)["scene_asset_placement"] == placeable
        for change, diagnostic in (
            ({"expected_object_ids": ids[:1]}, "object list changed"),
            ({"expected_layout_revision": "v1-0000000000000000"}, "layout changed after review"),
            ({"asset_path": "fixture/changed-reference"}, "planned asset changed"),
            ({"scene_id": "fixture/alternate"}, "different project or scene"),
        ):
            placement_path.write_text(json.dumps(placement | change), encoding="utf-8")
            rejected = subprocess.run(placement_command, capture_output=True, text=True, timeout=30)
            assert rejected.returncode == 1 and diagnostic in rejected.stderr, rejected.stderr
        assert authored.read_bytes() == original
        arrange = {"object_ids": ids, "axis": "x", "mode": "midpoint"}
        arrangement = await call(client, "prepare_arrangement", arrange)
        assert arrangement["arrangement"] == {"coordinate_system": "Fixture world units", "axis": "x", "mode": "midpoint"}
        assert [edit["object_id"] for edit in arrangement["edits"]] == ids
        await rejects(client, "prepare_arrangement", arrange | {"object_ids": [ids[0], ids[0]]}, "distinct object IDs")
        await rejects(client, "prepare_arrangement", arrange | {"mode": "distribute"}, "enough objects")
        assert arrangement["expected_dependents"] == {}
        assert all("expected_bounds" not in edit for edit in arrangement["edits"])
        measurements = {"object_ids": ids, "measure_meshes": True}
        await rejects(client, "inspect_scene", {"measure_meshes": True}, "Supply object IDs")
        await rejects(client, "prepare_arrangement", arrange | {"gap": 0}, "fixed_gap only")
        await rejects(client, "prepare_arrangement", arrange | {"mode": "fixed_gap"}, "fixed_gap only")
        await rejects(client, "prepare_arrangement", arrange | {"mode": "equal_gaps"}, "enough objects")
        boxes = [entry["mesh_bounds"] for entry in (await call(client, "inspect_scene", measurements))["layout_objects"]]
        for mode in ("low_edge", "bounds_center", "high_edge"):
            edges = await call(client, "prepare_arrangement", arrange | {"mode": mode})
            assert [item["expected_bounds"] for item in edges["edits"]] == boxes
        assert authored.read_bytes() == original
        plan = await call(client, "prepare_transforms", {"edits": requested})
        assert plan["expected_dependents"] == {}
        plan_path = root / "prepared plan.json"
        plan_path.write_text(json.dumps(plan), encoding="utf-8")
        review_command = [tool, f"--project={descriptor}", "--scene=fixture/scene", f"--plan={plan_path}"]
        examined = subprocess.run(review_command, check=True, capture_output=True, text=True, timeout=30)
        report_line, = (line[len(prefix):] for line in examined.stdout.splitlines() if line.startswith(prefix))
        proposal = json.loads(report_line)["scene_transform_plan"]
        assert [entry["before"]["id"] for entry in proposal] == ids
        assert [entry["after"]["translation"] for entry in proposal] == [edit["update"]["translation"] for edit in requested]
        invalid_review = copy.deepcopy(plan)
        invalid_review["edits"][1]["expected"].pop("scale")
        plan_path.write_text(json.dumps(invalid_review), encoding="utf-8")
        rejected = subprocess.run(review_command, capture_output=True, text=True, timeout=30)
        assert rejected.returncode == 1 and "full expected transform" in rejected.stderr, rejected.stderr
        assert authored.read_bytes() == original
        if qt_editor is not None:
            renderers = ("d3d12", "vulkan") if sys.platform == "win32" else ("vulkan",)
            await rejects(client, "record_viewport_performance", {"preview_id": "fixture/missing"}, "No unique Game scenario")
            await rejects(client, "capture_viewport",
                          {"renderer": "vulkan", "camera": {"position": [1, 2, 3], "target": [1, 2, 3]}},
                          "distinct position and target")
            single = await call(client, "prepare_transforms", {"edits": requested[:1]})
            for renderer in renderers:
                for view, params in (("Scene", {"camera": camera}), ("Game", {"preview_id": scenario["id"]})):
                    perf = await call(client, "record_viewport_performance",
                                      {"renderer": renderer, "seconds": 1, **params})
                    assert perf["schema"] == "phlosion-performance-summary-v1" and "frames" not in perf
                    assert perf["context"]["view"] == view and perf["context"]["backend"] == renderer
                    assert perf["warmup_seconds"] == 2 and perf["recorded_seconds"] >= 1 - 1e-6
                    startup = perf["startup"]
                    assert startup["first_present"]["scene"] == "fixture/scene" and startup["first_present"]["elapsed_ms"] > 0
                    assert startup["content_catalog"]["total_assets"] > 0 and not startup["content_catalog"]["background"]
                    shaders = startup.get("d3d12_shaders")
                    if renderer == "d3d12":
                        assert isinstance(shaders, dict) and shaders.keys() == {
                            "prepared_hits", "writable_hits", "source_compile_attempts"
                        }, shaders
                        assert all(type(count) is int and count >= 0 for count in shaders.values())
                        assert sum(shaders.values()) > 0
                    else:
                        assert shaders is None
                    if view == "Scene":
                        assert perf["starting_setup"]["camera_position"] == camera["position"]
                        assert perf["starting_setup"]["camera_target"] == camera["target"]
                        assert "last_game_preparation" not in perf
                    else:
                        prepared = perf["last_game_preparation"]
                        assert prepared["scene"] == perf["context"]["scene"]
                        assert prepared["scenario"] == scenario["id"]
                        assert startup["game_preview_start_ms"] >= prepared["prepare_ms"] >= prepared["initialize_ms"] >= 0
                        assert prepared["select_ms"] >= 0
                        if renderer == "d3d12":
                            assert prepared["d3d12_shaders"].keys() == shaders.keys()
                            assert all(0 <= count <= shaders[key] for key, count in prepared["d3d12_shaders"].items())
                        else:
                            assert "d3d12_shaders" not in prepared
                    frame = perf["frame"]
                    assert frame["samples"] > 0 and 0 < frame["p50_ms"] <= frame["p95_ms"] <= frame["p99_ms"] <= frame["max_ms"]
                    slowest = perf["slowest_frames"]
                    assert len(slowest) == min(5, frame["samples"]) and slowest[0]["frame_ms"] == frame["max_ms"]
                    assert all(0 <= item["sample_index"] < frame["samples"] and item["recording_elapsed_ms"] >= 0
                               for item in slowest)
                    assert [(-item["frame_ms"], item["sample_index"]) for item in slowest] == sorted(
                        (-item["frame_ms"], item["sample_index"]) for item in slowest)
                baseline[renderer] = await viewport(client, renderer)
                alternate, seen = await capture(client, "capture_viewport", {"renderer": renderer, "camera": camera})
                assert seen["camera"] == camera and alternate != baseline[renderer]
                proposed, seen = await capture(client, "preview_transforms",
                                               {"renderer": renderer, "camera": camera, "plan": plan, "compare_saved": True})
                assert seen["camera"] == camera and proposed != alternate
                comparison = seen["saved_comparison"]
                assert comparison["schema"] == "phlosion-viewport-image-comparison-v1"
                assert (comparison["width"], comparison["height"]) == (640, 360) and comparison["identical"] is False
                assert 0 < comparison["changed_pixels"] <= 640 * 360
                assert 0 < comparison["mean_channel_error"] <= comparison["maximum_channel_error"] <= 255
                alternate_views[renderer] = (alternate, proposed)
                game, playback = await capture(client, "capture_game_preview", {"preview_id": scenario["id"], "renderer": renderer})
                assert playback["game_preview"] == scenario["id"] and playback["render_frame"] == 8
                assert playback["game_ticks"] > 0, playback
                game_baseline[renderer] = game
                cooked_baseline[renderer] = await cooked_scene(client, renderer)
                one_object = await preview(client, renderer, single)
                previews[renderer] = await preview(client, renderer, plan)
                assert len({baseline[renderer], one_object, previews[renderer]}) == 3
                assert authored.read_bytes() == original
            different_scene = copy.deepcopy(plan)
            different_scene["scene_id"] = "fixture/alternate"
            await rejects(client, "preview_transforms", {"plan": different_scene}, "different project or scene")
            stale_preview = copy.deepcopy(plan)
            stale_preview["edits"][1]["expected"]["translation"][0] += 0.5
            await rejects(client, "preview_transforms", {"renderer": "vulkan", "plan": stale_preview}, "transform changed")
            invalid_preview = copy.deepcopy(plan)
            invalid_preview["edits"][1]["update"]["scale"] = [1, -1, 1]
            await rejects(client, "preview_transforms", {"renderer": "vulkan", "plan": invalid_preview}, "positive scale")
            assert (await viewport(client, "vulkan")) == baseline["vulkan"]
            marker = next(item["id"] for item in assets if item["id"].startswith("fixture/mesh/marker-"))
            assert (await viewport(client, "vulkan", marker)) != baseline["vulkan"]
            game_args = {"preview_id": scenario["id"], "renderer": "vulkan"}
            _, later = await capture(client, "capture_game_preview", {**game_args, "render_frame": 16})
            assert later["render_frame"] == 16 and later["game_ticks"] > playback["game_ticks"]
            await rejects(client, "capture_game_preview", {**game_args, "preview_id": "fixture/missing"}, "No unique Game scenario")
            events = [{"frame": 30, "key": "Right", "down": True}]
            await rejects(client, "capture_game_preview", {**game_args, "key_events": events}, "fit inside the capture")
            events[0]["frame"] = 5
            await rejects(client, "capture_game_preview", {**game_args, "key_events": events}, "SDL Game input extension")
        assert authored.read_bytes() == original

    writer = StdioServerParameters(command=sys.executable, args=[*arguments, "--allow-write"], env=environment)
    async with Client(writer, read_timeout_seconds=125, mode="legacy") as client:
        assert client.protocol_version.startswith("2025-")
        tools = (await client.list_tools()).tools
        writer_tools = {"apply_transforms", "apply_actor_field_edit"}
        if qt_editor is not None:
            writer_tools.add("save_viewport_performance")
        assert {tool.name for tool in tools} == read_tools | writer_tools
        if qt_editor is not None:
            folder = root / ".phlosion" / "performance"
            assert not folder.exists()
            summary = await call(client, "save_viewport_performance", {"renderer": "vulkan", "seconds": 1, "camera": camera})
            saved_recording = Path(summary["recording_path"])
            assert saved_recording.parent == folder and saved_recording.suffix == ".json"
            assert list(folder.iterdir()) == [saved_recording]
            assert summary["schema"] == "phlosion-performance-summary-v1" and "frames" not in summary
            report = json.loads(saved_recording.read_bytes())
            assert report["schema"] == "phlosion-performance-recording-v1" and report["context"] == summary["context"]
            assert report["startup"] == summary["startup"]
            assert len(report["frames"]) == summary["frame"]["samples"] > 0
            assert report["frames"][summary["slowest_frames"][0]["sample_index"]]["frame_ms"] == summary["frame"]["max_ms"]
            assert report["starting_setup"]["camera_position"] == camera["position"]
            assert authored.read_bytes() == original
        for field_plan in (visibility, scale):
            await rejects(client, "apply_actor_field_edit", {"plan": field_plan | {"project_id": "different"}},
                          "different project or scene")
            updated = await call(client, "apply_actor_field_edit", {"plan": field_plan})
            assert updated["edit"]["saved"] and updated["edit"]["before"] == field_plan["expected"]
            assert updated["edit"]["after"] == field_plan["value"] and updated["reverse"] is not None
            modified = authored.read_bytes()
            assert modified != original
            if field_plan["field_id"] == "marker-enabled":
                for renderer, image in baseline.items():
                    assert await viewport(client, renderer) != image
            await rejects(client, "apply_actor_field_edit", {"plan": field_plan}, "Inspector field changed")
            assert authored.read_bytes() == modified
            await call(client, "apply_actor_field_edit", {"plan": updated["reverse"]})
            assert authored.read_bytes() == original
        wrong_scene = copy.deepcopy(plan)
        wrong_scene["scene_id"] = "fixture/alternate"
        await rejects(client, "apply_transforms", {"plan": wrong_scene}, "different project or scene")
        stale = copy.deepcopy(plan)
        stale["edits"][1]["expected"]["translation"][0] += 0.5
        await rejects(client, "apply_transforms", {"plan": stale}, "transform changed")
        repeated = [requested[0], requested[0]]
        await rejects(client, "prepare_transforms", {"edits": repeated}, "distinct object IDs")
        assert authored.read_bytes() == original

        wrong_group = plan | {"expected_dependents": {"missing-child": plan["edits"][0]["expected"]}}
        await rejects(client, "apply_transforms", {"plan": wrong_group}, "dependent objects")
        assert authored.read_bytes() == original
        applied = await call(client, "apply_transforms", {"plan": plan})
        assert applied["reverse"]["expected_dependents"] == {}
        for edit in requested:
            state = applied["objects"][edit["object_id"]]
            assert state["translation"] == edit["update"]["translation"] and not state["suppressed"]
        saved = authored.read_bytes()
        assert saved != original
        for renderer, before in baseline.items():
            assert (await viewport(client, renderer)) == previews[renderer] != before
            image, pose = await capture(client, "capture_viewport", {"renderer": renderer, "camera": camera})
            assert pose["camera"] == camera and image == alternate_views[renderer][1]
            game, _ = await capture(client, "capture_game_preview", {"preview_id": scenario["id"], "renderer": renderer})
            assert game != game_baseline[renderer]
            image, objects, inventory = await cooked_scene(client, renderer)
            previous_image, previous_objects, previous_inventory = cooked_baseline[renderer]
            assert image != previous_image and inventory != previous_inventory
            assert all(object_id in objects and objects[object_id] != previous_objects.get(object_id)
                       for object_id in ids)
        await rejects(client, "apply_transforms", {"plan": plan}, "transform changed")
        await rejects(client, "apply_transforms", {"plan": arrangement}, "transform changed")
        assert authored.read_bytes() == saved

        spaced = await call(client, "prepare_arrangement", arrange | {"mode": "fixed_gap", "gap": 0.125})
        stale = copy.deepcopy(spaced)
        stale["edits"][1]["expected_bounds"]["maximum"][2] += 1
        await rejects(client, "apply_transforms", {"plan": stale}, "Mesh bounds changed")
        assert authored.read_bytes() == saved
        separated = await call(client, "apply_transforms", {"plan": spaced})
        layout = (await call(client, "inspect_scene", measurements))["layout_objects"]
        left, right = sorted((item["mesh_bounds"] for item in layout), key=lambda box: box["minimum"][0])
        assert abs(right["minimum"][0] - left["maximum"][0] - 0.125) < 1.e-5
        await call(client, "apply_transforms", {"plan": separated["reverse"]})
        assert authored.read_bytes() == saved

        visible_arrangement = await call(client, "prepare_arrangement", arrange)
        midpoint = sum(edit["update"]["translation"][0] for edit in requested) / 2
        if qt_editor is not None:
            arranged_view, arranged_report = await capture(client, "preview_transforms",
                                                           {"renderer": "vulkan", "plan": visible_arrangement})
            assert arranged_view != previews["vulkan"]
            assert all(item["translation"][0] == midpoint for item in arranged_report["objects"].values())
            wrong_coordinates = copy.deepcopy(visible_arrangement)
            wrong_coordinates["arrangement"]["coordinate_system"] = "Other world units"
            await rejects(client, "preview_transforms", {"renderer": "vulkan", "plan": wrong_coordinates},
                          "expected coordinate system")
        assert authored.read_bytes() == saved
        arranged = await call(client, "apply_transforms", {"plan": visible_arrangement})
        assert all(item["translation"][0] == midpoint for item in arranged["objects"].values())
        arranged_bytes = authored.read_bytes()
        assert arranged_bytes != saved
        await rejects(client, "apply_transforms", {"plan": visible_arrangement}, "transform changed")
        assert authored.read_bytes() == arranged_bytes
        if qt_editor is not None:
            assert await viewport(client, "vulkan") == arranged_view
        await call(client, "apply_transforms", {"plan": arranged["reverse"]})
        assert authored.read_bytes() == saved
        await call(client, "apply_transforms", {"plan": applied["reverse"]})
        assert authored.read_bytes() == original
        for renderer, before in baseline.items():
            assert (await viewport(client, renderer)) == before
            image, pose = await capture(client, "capture_viewport", {"renderer": renderer, "camera": camera})
            assert pose["camera"] == camera and image == alternate_views[renderer][0]
            assert (await cooked_scene(client, renderer)) == cooked_baseline[renderer]
            game, _ = await capture(client, "capture_game_preview", {"preview_id": scenario["id"], "renderer": renderer})
            assert game == game_baseline[renderer]

    if qt_editor is not None:
        startup_only = root / "startup-only.project.json"
        settings = json.loads(descriptor.read_bytes())
        settings["cook_and_play"]["supports_scene_selection"] = False
        startup_only.write_text(json.dumps(settings), encoding="utf-8")
        alternate = [str(startup_only) if arg == str(descriptor) else
                     "fixture/alternate" if arg == "fixture/scene" else arg for arg in arguments]
        unsupported = StdioServerParameters(command=sys.executable, args=alternate, env=environment)
        async with Client(unsupported, read_timeout_seconds=30) as client:
            tools = (await client.list_tools()).tools
            assert {tool.name for tool in tools} == read_tools - {"capture_cooked_scene"}

    print("Verified stdio discovery, scene and actor inspection, and cooked asset validation.")
    print("Verified guarded transform and Inspector edits, stale rejection, and reverse saves.")
    if qt_editor:
        print(f"Verified guarded unsaved Qt previews match the saved scene on {', '.join(baseline)}.")
        print("Verified bounded Game scenario captures and fixed tick counts through the save and reverse workflow.")
        print("Verified Scene and Game performance summaries, saved recordings, and repeatable Scene camera poses.")
        print("Verified cooked standalone images, object poses and file inventories before save, after save and after reversing it.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bin_directory", type=Path, help="Directory with the built scene tool and public fixture.")
    parser.add_argument("--qt-editor", type=Path, help="Also verify hidden Qt captures.")
    parser.add_argument("--forge", type=Path, help="Also verify read-only Forge candidate inspection.")
    args = parser.parse_args()
    with TemporaryDirectory(prefix="phlosion mcp fixture ") as directory:
        asyncio.run(verify(args.bin_directory.resolve(strict=True), Path(directory), args.qt_editor, args.forge))
