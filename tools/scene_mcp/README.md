# Phlosion scene MCP bridge

The bridge exposes a single saved project scene over stdio. It uses
`PhlosionSceneEdit` for scene inspection, cooked asset metadata, and compatible
project plugin commands. It runs separately from Qt and from shipping games.
[MCP Python SDK](https://py.sdk.modelcontextprotocol.io/)

## Start the bridge

Build the scene tool and the chosen project's editor plugin. The public asset
fixture is one way to try the bridge on Windows. From the repository root,
create a Python 3.11 or newer virtual environment and install the dependencies.

```powershell
py -3.13 -m venv build/scene-mcp-venv
.\build\scene-mcp-venv\Scripts\python.exe -m pip install -r tools/scene_mcp/requirements.txt
```

Configure your stdio client to run the virtual environment's Python executable
with the following arguments. Use absolute paths when the client starts outside
the engine checkout.

```text
tools/scene_mcp/server.py
--tool
build/RelWithDebInfo/PhlosionSceneEdit.exe
--project
build/RelWithDebInfo/PublicAssetFixture.phlosion.project.json
--scene
fixture/scene
```

The bridge uses the project directory as the scene tool's working directory.
Set `--working-directory` if the project uses a separate content working
directory. Use `--environment-file` to give the terminal tool and Qt the same
prepared project paths or renderer settings. The JSON file maps environment
variable names to strings. Use `null` to clear an inherited value. Use a
project, plugin, and environment file you trust to run locally.

## Inspect and edit

- `inspect_scene` lists stable object IDs, transform values, coordinate systems,
  and editable fields. Pass `object_ids` to focus on particular objects.
  Add `measure_meshes: true` to request each selected mesh's `mesh_bounds`
  in its translation coordinates. All requested IDs must support measurements.
- `inspect_actor_details` returns the saved Inspector fields for one actor.
  Projects can supply typed values and a camera pose through the same plugin
  contract used by Qt. An actor without custom settings has an empty field list.
- `prepare_actor_field_edit` reads the saved value of one Inspector field and
  validates a proposed boolean or number. It returns the project and scene IDs
  and the expected and proposed values. Review those values before saving.
- `list_assets` pages through the scene's catalog. Combine `query`, `category`,
  `origin`, `source`, and `use` to narrow the results before paging. Search terms
  can match across names, types and paths. Wrap a phrase in double quotes to
  search for it as a unit. `origin` accepts `project`, `library`, or `workspace`.
  `source` accepts
  `cooked` or `project`. `use` accepts `previewable` or `placeable`. `total`
  counts matches across all pages. `inspect_asset` reads one entry and checks
  its cooked dependencies where supported. A cooked model's material references
  include a hash-check status, with the project path and size on success or a
  file diagnostic on failure.
- `validate_cooked_assets` reads mounted cooked assets and reports broken
  packages and dependencies. `checked_assets` and `external_archive_dependencies`
  describe the scan. `valid` and `total_issues` cover the whole project, and
  `offset` and `limit` page through the issue list.
- `prepare_transforms` reads current values and returns a plan with the
  destination values and the expected transform of each object. Each edit
  contains an `object_id` and an `update` with any of `translation`,
  `rotation_degrees`, `scale`, or `suppressed`.
- `prepare_arrangement` takes `object_ids`, an `axis` of `x`, `y`, or `z`, and
  a `mode`. For pivots use `minimum`, `midpoint`, `maximum`, or `distribute`.
  For mesh bounds use `low_edge`, `bounds_center`, `high_edge`, `equal_gaps`,
  or `fixed_gap`. Only `fixed_gap` takes a `gap` of zero or more in translation
  units. It keeps the low edge fixed. Both `distribute` and `equal_gaps` need
  at least three objects. All selected objects must share a continuous
  position coordinate system and allow editing along the axis. The engine
  checks every expected transform and any captured bounds before saving.
- `prepare_asset_placement` returns a plan for a placeable asset ID. It
  records the scene's existing object IDs and the asset reference.
- `list_game_previews` returns the Game scenarios available in the selected
  scene, including their IDs and descriptions.
- `list_project_commands` reads the active project's command IDs, options,
  defaults, and confirmation requirements. Use **View > Project Commands**
  in Qt to open a command form or run a command without options.

Save the structured result from `prepare_transforms` or `prepare_arrangement`
as a JSON file and open it from **Edit > Review Transform Plan…** in Qt. The
editor checks its guards and shows which values would change. You can preview
and save a plan from a read-only bridge through this explicit review. Cancel
keeps the saved scene.

Save the structured result from `prepare_asset_placement` as JSON and open
it from **Edit > Review Asset Placement…**. Qt checks the plan, shows the
asset preview when supported, and asks whether to add it to Scene. The
project chooses the default placement and records its usual undo edit.

Start the bridge with `--allow-write` to add `apply_transforms`. Pass the
prepared plan as `plan`. The engine checks the project, scene, and full
expected transforms before calling the project's batch save. A stale plan
returns the relevant rejection and leaves the file as it was. Use Qt's
**File > Reload Scene** to see edits saved from another process.

On projects with batch preview, both preparation tools stage the edit in
memory and cancel it before returning. `expected_dependents` maps each other
object moved by the edit to its saved transform. An empty map means nothing
else should move. A changed set or saved transform invalidates the plan.
Qt also lists the additional objects and their proposed values. The
terminal's `--plan` report includes the same pairs in
`scene_transform_dependents`. A project without batch preview cannot supply
this check. Plans prepared without the map still work.

A successful save returns the actual transforms and a `reverse` plan. Keep
the plan to reverse the change after the server closes. Apply it through
the same tool while the saved transforms are still current. The project
recomputes indirect movement when a parent rotates back. Rounding and
equivalent angles such as 180° and −180° can change the stored values.
Inspect again before reusing an older plan. Use the project's undo
history or a saved copy when exact file restoration matters.

`--allow-write` also enables `apply_actor_field_edit` for projects that supply
an Inspector setter. Pass the plan returned by `prepare_actor_field_edit`.
The engine rejects stale values and checks the field type and range before
calling the project's save. A successful save returns the observed value and
a guarded reverse plan when that field is still available. Qt can reload the
saved scene to show the new Inspector value.

For headless review, add `"schema": "phlosion-actor-field-edit-v1"` to the
plan JSON. Run `PhlosionSceneEdit --project=<descriptor> --scene=<id>
--actor-field-plan=<json>` to validate it. Add `--write` to apply the change.

## Review a model candidate

Pass `--forge <path-to-PhlosionForge>` and set `asset_browser_workspace` in
the project descriptor to enable `inspect_static_model_candidate`. Give it a
glTF or GLB path relative to the workspace. Forge returns the proposed mesh
counts, bounds, material slots, and source file hashes without making a
cooked asset. Review the source in Qt or pass the `source_hash` to Forge with
`--expected-source-hash` when accepting that candidate.

## Review a viewport

Pass `--qt-editor <path-to-PhlosionQtEditor>` to expose `capture_viewport`.
It returns a 640×360 PNG of the saved scene in a hidden Qt viewport. Choose
`renderer` for Direct3D 12 or Vulkan on Windows, or Vulkan on Linux. `auto`
uses the editor's project default. Pass `asset_id` to capture a catalog entry
with a 3D preview. The render uses a temporary workspace profile.

For a Scene capture, pass `camera` with three `position` and three `target`
coordinates. Copy this JSON from **View > Scene Camera > Copy Pose** in Qt.
Scene captures return the actual camera with the PNG. Reuse the pose with
`preview_transforms` and `record_viewport_performance` to review and time
the same view.

Use `capture_game_preview` with a scenario ID from `list_game_previews` to
capture the hidden Qt Game viewport. `render_frame` uses zero-based render
frames and defaults to 8. The result includes the number of actual 60 Hz Game
ticks processed since the scenario started. Projects with SDL Game input can
also accept `key_events`, each with a one-based `frame`, SDL key name in `key`,
and `down` state. Events at the same frame run in the order supplied.

Use `record_viewport_performance` to measure a hidden 1280×720 viewport after
two seconds of warmup. Pass a Game `preview_id` to measure that scenario.
`seconds` accepts 1 through 30 and defaults to 5. The result includes the
actual backend, build configuration, GPU name, starting camera, and p50,
p95, and p99 timings. `slowest_frames` includes up to five samples with their
CPU and GPU timings, zero-based sample indices, and elapsed recording time in
milliseconds. It uses the same recorder as the Performance dock. The
`startup` object gives the time to the first viewport frame and completed
Content Browser scan. `last_game_preparation` identifies the scene and Game
scenario and reports initialization and scenario selection. D3D12 reports
also include `d3d12_shaders` counts for prepared package hits, writable cache
hits, and source compile attempts. `last_scene_open` reports the most recent scene
transition when the editor made one during this launch.
Use the same scene, camera, renderer, and hardware when comparing runs.

With `--allow-write`, use `save_viewport_performance` to keep the complete
recording in the project's `.phlosion/performance` folder. The summary includes
its `recording_path`. Open that file through **Compare Performance Recordings**
in Qt to inspect frame samples and compare the available startup timings.

`preview_transforms` accepts a prepared plan and uses the same hidden Scene
viewport to render it before saving. It checks the full expected transforms,
returns the observed transforms with the PNG, and discards the preview.
Pass `compare_saved: true` to add a `saved_comparison` report with the decoded
RGBA differences. This captures the saved scene using the draft's actual camera
and renderer. Allow time for two native captures in the client's request budget.
The plugin must support batch previews when a plan changes multiple objects.
Use the same plan with `apply_transforms` to save it when writing is enabled.

On Linux, the editor uses an X11 display. Pass `DISPLAY` and, when needed,
`XAUTHORITY` through the stdio client's server environment. Set
`QT_QPA_PLATFORM=xcb` and `SDL_VIDEODRIVER=x11`. Qt kits that require an
external library search path also need `LD_LIBRARY_PATH` in that environment.

For a project that supports Cook & Play capture in the selected scene,
`capture_cooked_scene` runs the configured cooker and standalone runtime.
It returns a 640×360 PNG, the runtime's JSON report, and a `cook_manifest` with
the staged file paths, sizes and SHA-256 hashes. The cook and capture
use temporary storage, so this tool is available with scene editing disabled.
The active renderer is selected the same way as for `capture_viewport`.
Use the current Qt editor build. The bridge passes `--timeout` to the editor
as a deadline and allows two additional seconds for process cleanup.
[Cook & Play contract](../../docs/DEVELOPMENT.md#cook-and-run-the-fixture)

## Verify

Build `PhlosionSceneEdit`, `PhlosionEditorSceneTransformTests`,
and `PublicAssetFixtureEditorPlugin`. Run the SDK's stdio client against a
disposable copy of the fixture.

```powershell
.\build\scene-mcp-venv\Scripts\python.exe tools/scene_mcp/verify.py build/RelWithDebInfo
```

Pass `--qt-editor build/RelWithDebInfo/qt-editor/PhlosionQtEditor.exe` to check
that an unsaved preview matches the saved editor capture on Direct3D 12 and
Vulkan. The verifier also compares cooked runtime images, object positions,
and file inventories before the save, after the save, and after applying the
reverse plan.

On Linux, use the build directory and Qt editor path for your shared Qt kit.
Run from an X11 session or inside Xvfb. The script checks the same save and
reverse sequence on Vulkan and forwards the display and library settings.
