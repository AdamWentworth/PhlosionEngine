# A scene edit you can verify

[Engine overview](../README.md) · [Sample source](../examples/public_asset_fixture/README.md) · [Command reference](DEVELOPMENT.md)

The Public Asset Fixture is a small scene with a movable marker. Its simple shapes exercise depth, blending, visibility and animation. Here you can follow an edit from a Qt project descriptor to a saved transform and a cooked scene, even on a machine without a graphics context.

[![Public Asset Fixture in Phlosion Editor. A green board, colored tiles and a white marker appear between the scene hierarchy and the Performance dock.](assets/readme/public-fixture-qt.png)](assets/readme/public-fixture-qt.png)

*Marker Playback in a Windows D3D12 build. This [earlier Qt capture](SHOWCASE_MEDIA.md) shows the same sample. Panel names and placement have evolved. The timing overlay describes this synthetic scene only.*

## Open the sample

Finish the [Windows build and tests](../README.md#run-the-public-sample). All commands below start in the engine root. The project descriptor lives next to its plugin. Opening it directly skips the project picker.

```powershell
$bin = ".\build-qt-contracts\RelWithDebInfo"
$project = "$bin\PublicAssetFixture.phlosion.project.json"
& "$bin\qt-editor\PhlosionQtEditor.exe" "--project=$project"
```

Choose **Play Game** to start **Marker Playback**. Click the game view and use the Left and Right arrows. Stop playback to return to Scene. To try an authored edit, drag **Marker** from the Content Browser into the viewport. Undo and redo the placement. The copy belongs to the scene, while the player's movement during playback does not.

## Run a guarded edit without opening a window

The remaining steps use a separate installation of the editor and sample. They do not need the interactive step. Use a **new, empty directory** for `$demo`. Reusing an edited installation can trigger the stale-edit check.

```powershell
$demo = ".\out\marker-review"
cmake --install build-qt-contracts --config RelWithDebInfo --component QtEditor --prefix "$demo"
cmake --install build-qt-contracts --config RelWithDebInfo --component QtEditorSample --prefix "$demo"
$project = "$demo\PublicAssetFixture.phlosion.project.json"
$edit = "$demo\PhlosionSceneEdit.exe"
$steps = ".\examples\public_asset_fixture\marker-edit.json"
& $edit "--project=$project" --assets --game-previews
```

Look for `fixture/scene`, the object `marker` at `[0, 0, 0]` and the scenario `fixture/marker-playback`. The [six steps](../examples/public_asset_fixture/marker-edit.json) require this starting position. They apply the translation, undo it, inspect the object, redo the edit and inspect it again.

```powershell
& $edit "--project=$project" "--script=$steps" --write
& $edit "--project=$project"
```

The first command writes a report prefixed by `[PhlosionSceneEdit]`. The second opens the saved scene in a new process.

| Observation | Where to look | Marker translation |
| --- | --- | --- |
| After undo | `scene_transform_inspections` at frame 3 | `[0, 0, 0]` |
| After redo | `scene_transform_inspections` at frame 5 | `[0.5, 0.25, 0]` |
| After reopening | `layout_objects` entry with ID `marker` | `[0.5, 0.25, 0]` |

Frame numbers order the operations in the CLI. No rendering is involved. The script requires `--write` because it changes the saved scene.

### Try the same command again

This command **should fail**. The precondition still requires the marker to be at the origin. The CLI should report a changed transform at frame 0 and leave the scene file intact.

```powershell
$scene = "$demo\scenes\fixture.scene.json"
$before = (Get-FileHash -LiteralPath $scene).Hash
& $edit "--project=$project" "--script=$steps" --write
$LASTEXITCODE
$before -eq (Get-FileHash -LiteralPath $scene).Hash
```

Expect a nonzero exit code and `True`. This is the same failure mode a tool must handle when a designer has edited the scene since the tool inspected it.

## Cook the saved result

Cooking converts the authored scene into a runtime package. Run the cooker twice with the same inputs and compare all eight files by relative path and SHA-256.

```powershell
& "$demo\PublicAssetFixtureCook.exe" "$project" "$demo\first"
& "$demo\PublicAssetFixtureCook.exe" "$project" "$demo\second"

function Get-PhlosionSampleHashes([string]$Directory) {
    $root = (Resolve-Path -LiteralPath $Directory).Path
    Get-ChildItem -LiteralPath $root -File -Recurse | ForEach-Object {
        $_.FullName.Substring($root.Length) + " " + (Get-FileHash -LiteralPath $_.FullName).Hash
    }
}
$first = @(Get-PhlosionSampleHashes "$demo\first")
$second = @(Get-PhlosionSampleHashes "$demo\second")
$first.Count
$second.Count
Compare-Object $first $second
```

Both counts should be eight. An empty comparison means every file matched. Each directory contains `fixture/scene-a.phscene` and seven loose dependencies. Keep the dependencies beside the scene. The [runtime guide](DEVELOPMENT.md#cook-and-run-the-fixture) explains how to launch a cooked package.

## Follow the implementation

1. [PhlosionSceneEditMain.cpp](../src/engine/editor/PhlosionSceneEditMain.cpp) loads the project and emits the report.
2. [EditorSceneTransformScript.cpp](../src/engine/editor/EditorSceneTransformScript.cpp) orders and checks operations. [Scene transactions](EDITOR_ARCHITECTURE.md#scene-transactions) explains the host and plugin responsibilities.
3. [FixtureEditorPlugin.cpp](../examples/public_asset_fixture/FixtureEditorPlugin.cpp) adapts the public scene to the editor. [FixtureCookMain.cpp](../examples/public_asset_fixture/FixtureCookMain.cpp) reads the authored result.
4. [CheckSceneEdit.cmake](../tests/CheckSceneEdit.cmake) exercises rejected edits as well as the successful path. [CheckQtEditorInstall.cmake](../tests/CheckQtEditorInstall.cmake) checks a relocated installation.

The public sample demonstrates the interface. The [stocked cabinet study](engineering/placement.md) examines how a much denser scene changed the performance requirements.
