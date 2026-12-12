# Phlosion Editor Architecture

This guide describes the implemented host and its project interfaces.
See [using the editor](DEVELOPMENT.md#qt-widgets-editor) for instructions,
[future plans](ROADMAP.md#editor-and-authoring) for proposed work and
[the original editor](VERIFICATION_HISTORY.md#legacy-editor-host) for legacy details.

## Decision

The Qt editor uses native D3D12 or Vulkan surfaces on Windows and Vulkan
on Linux. The [project renderer policy](RENDERER_POLICY.md) controls
selection. The engine owns the document model, commands, transactions,
undo/redo, schemas, inspectors, viewports and common widgets. The project
supplies its own commands, labels, snapping rules, terrain catalog and
runtime previews.

EditorCore and game runtime targets expose toolkit-independent contracts. The
`vs2026-qt` preset enables the Qt shell. The original Dear ImGui shell remains
available with `PHLOSION_BUILD_EDITOR=ON`, with its own presentation code and
dependency. [Development setup](DEVELOPMENT.md#build-configurations)

## Ownership

- `PhlosionEngine` owns `Phlosion::EditorCore`, `Phlosion::Editor`, project
  loading, the `PhlosionQtEditor` executable and project browser, common panels,
  editor transactions and viewport integration. The optional legacy executable
  is `PhlosionEditor`.
- `PhlosionEngine` owns reusable VFX preview/authoring services and its optional VFXLibrary bridge. Games own move presets and specialized panels; the independent VFXLibrary owns its portable schemas.
- `PhlosionPackages` owns optional reusable editor/runtime features. Its
  packages are independently manifested and tested within one monorepo; they
  are loaded only when declared by the opened project.
- A game owns its `phlosion.project.json`, game-specific inspectors, startup
  scene choice, project-owned scene or prefab overrides, and an optional
  generated editor-project plugin.
- Source assets, model weights, generated candidates, and private evidence
  remain outside public code repositories.

## Project Contract

`phlosion.project.json` is a portable, tracked project descriptor. It names:

- the project and stable project id;
- relative cooked-content mounts;
- the startup game scene id;
- a catalog of reusable environment backdrops, including their cooked,
  runtime-generated, or placeholder representation;
- a catalog of game scenes that reference those backdrops and optionally name
  a runtime script and implementation status;
- an optional portable editor-plugin library name and configuration-relative
  generated output directory;
- optional versioned `editor_packages`, each with a stable package id and a
  configuration-relative generated module directory;
- optional named play configurations with a project-relative executable,
  working directory, arguments, and environment overrides;
- the optional environment variable that locates a private asset depot.

Machine-specific absolute paths do not belong in the descriptor. Asset
payloads remain ignored and are restored through the project's existing asset
workflow.

The editor runs from the engine build or installation. Opening a
project loads its optional editor-project plugin in-process through the
versioned `IEditorProjectRuntime` contract. The plugin is the permanent
extension boundary for game-specific scene loading, runtime previews, asset
previews, layout policy, terrain catalogs, and project commands. The Engine
owns the process, window, camera, render loop, generic selection and transform
machinery. Projects with [Dear ImGui presentation packages](EDITOR_PACKAGES.md)
use the legacy shell. Qt reports the package requirements. See
[project extensions](EDITOR_PROJECT_EXTENSIONS.md) for the runtime ABI.

Editor preferences and window placement are local to the workstation.
The project owns persistent scene edits. Keep the two separate when
reproducing a launch or comparing layouts.

## Scenes, Hierarchy, and Game Preview

These editor concepts are deliberately separate:

- **Scenes** is the catalog of game location/state containers. A scene
  references a reusable environment backdrop and may identify a runtime
  script. Opening one changes the active Scene view, hierarchy, Inspector
  context, runtime scene adapter, and associated Game previews. Unfinished
  scenes stay in the catalog with explicit status rather than disappearing.
- **Scene Hierarchy** is the object/component tree inside the open game scene.
  Project adapters expose source-backed groups, stable object IDs and
  supported changes. A read-only group can appear alongside editable
  placements and generated previews.
- **Inspector** displays the properties of the selected hierarchy object,
  scene, or asset. Editable project objects declare their supported actions;
  unsupported controls are absent or disabled rather than inferred from a
  game-specific object type.
- **Assets** enumerates cooked resources from the project's content mounts.
  `.phscene` worlds and `.phlo` prefabs are the top-level entries. Meshes,
  materials, animations, skeletons, and textures owned by a prefab are
  dependencies of that prefab, not unrelated peer assets.
- **Scene view** renders the active scene's inspectable environment backdrop
  with editor camera and simulation controls. Multiple game scenes may share
  one environment asset without becoming duplicate scenes.
- **Game view** renders the project's real runtime state over its loaded
  assets.

In Edit mode the camera can navigate the scene while game simulation is
stopped. Play starts the simulation, Pause holds it, Step advances a fixed
frame, and Stop returns to the starting state. A project launcher can
request Game preview directly. Project adapters decide which scene state
to restore when the user changes locations.

A game scene can use other sources besides `.phscene` files. `.phscene` is one
cooked representation of an environment dependency, not the identity of the
game scene that uses it. A project plugin exposes named previews such as a
frontend screen, route script, or world snapshot. A preview may name the game
scene that owns it; the Game Preview panel presents those under the active
scene and keeps application-level previews separate. The editor
hosts the game preview on an engine-owned surface. Projects can reuse a
loaded runtime across previews. Changing a location can still load assets
and rebuild scene state. A separately launched game has its own process
and lifetime.

## Cooked Prefab Inspection

Selecting a previewable `.phlo` replaces generic metadata in the Inspector with
an embedded, read-only 3D viewer. The project plugin decodes the selected
cooked prefab directly; the editor does not silently substitute its source
model.

Inspection controls depend on the project and host. Common controls include

- right-mouse orbit, middle-mouse pan, wheel zoom, and reset view;
- animation selection, pause/play, restart, playback speed, and timeline
  scrubbing;
- mesh, material, texture, wireframe, and skeleton inspection modes;
- cooked vertex, triangle, material, texture, bone, and clip counts.

The engine owns preview rendering. The project supplies content, animation
state and supported inspection controls. The [asset import workflow](DEVELOPMENT.md#import-a-static-model)
covers preparing a replacement static source.

## Scene transactions

Qt's transform gizmo and Inspector share `EditorSceneTransforms` in EditorCore.
The caller inspects an object by stable ID and proposes a transform against that
snapshot. The service checks that the snapshot belongs to the current scene,
the values are finite, and the project allows each requested change. The
project adapter validates its own constraints as it previews or applies the
edit. A preview changes the live scene until it is cancelled or committed.
Commit writes one edit to the project's undo history. Inspector changes can
also apply in one step through the same validation path.

The terminal `PhlosionSceneEdit` tool loads the same project plugin and exposes
the Scene object inventory and transform script without a Qt or graphics
context. Scripts can check the open project and scene IDs and verify an object's
current transform before saving changes. The project adapter owns persistence
and undo history in both hosts.

## Landscape plans and palettes

For projects that expose Landscape plans, `--landscape` reports the active
patch's bounds, sample grid, origin and revision. `--landscape-plan=<file>`
validates a `phlosion-landscape-plan-v1` JSON plan by default. Add `--write`
to save the whole plan as one edit through the project adapter. The project,
scene and expected terrain revision must match. Use the reported revision
for a subsequent edit.

A plan has `schema`, `project_id`, `scene_id`, `expected_revision` and
`strokes`. An optional `create` object specifies `columns`, `rows`,
`origin` (X, Y, Z in metres) and `spacing`. It creates a flat grid in a
scene without a patch. New terrain uses a neutral preview. Projects exposing
Landscape recipe plans can assign a `material_recipe` in the same transaction.
Each stroke specifies `tool`, `radius`, `strength` and an array of world X/Z
`points`. In addition to sculpting and legacy paint tools, project materials
support `paint-base` and numbered `paint-layer-N`, `erase-layer-N`, and
`smooth-layer-N` brushes. The scene revision guards the target order. Flatten samples the first point's height, just as the
viewport does. A failed stroke rejects the entire plan. The resulting
height and paint samples open in the usual Sculpt and Paint tools.

### Reusing Landscape palettes

1. Choose **Custom layered material**. Use **Import Surface** to bring in an
   albedo image and optional normal, roughness and microblend maps.
2. Assign a base and any additional targets. Set their order, tint, scale
   and blend. **Save as Landscape Material** creates a project recipe.
3. Use **Export Palette** to package assigned maps and mip levels in a
   `.phlandscape` file. Only share maps you have permission to distribute.
4. **Import Palette** installs the recipe in the destination library. Select
   it to apply it. Each level keeps its geometry and painted coverage.

The Qt editor and `PhlosionSceneEdit` use the project's
`phlosionEditorLandscapePaintToolsV2` extension. The terminal tool accepts
`--import-landscape-palette=<path> --write` and
`--export-landscape-palette=<path> --write`. Reference the installed
content ID as `material_recipe` in a Landscape plan.

## Viewport navigation

In Perspective, hold the right mouse button to look around and use W, A, S,
D to fly, with Q and E for world height. Scroll while holding the right button
to change flight speed. Scroll without it to move along the view. F frames
the selection. Alt with the left, middle or right button orbits, pans or
dollies. Where a project supplies a Plan view, choose it from the viewport
toolbar to pan along the ground and zoom. Asset inspection retains its orbit
camera. Game preview owns its own input.

## Concurrent saves

The public fixture compares its saved scene bytes under a file lock before
replacing the document. Editor instances opening the same file share a lock
under the adjacent `.phlosion/write-locks` directory. A completed save
invalidates older snapshots, and an overlapping save returns a retry message.

## First Vertical Slice

The [initial viewer acceptance record](VERIFICATION_HISTORY.md#legacy-editor-host)
describes the original read-only host. The current editing boundary is
[scene transactions](#scene-transactions). See the [editor roadmap](ROADMAP.md#editor-and-authoring)
for unresolved milestones.
