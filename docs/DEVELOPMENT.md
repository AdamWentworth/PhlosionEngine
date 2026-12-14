# Building and using Phlosion Engine

[Build](#build-configurations) · [Qt editor](#qt-widgets-editor) ·
[Import](#import-a-static-model) · [Validation](#validate-cooked-assets) ·
[Cook and play](#cook-and-run-the-fixture) · [Engine integration](#consume-the-engine) ·
[Checks](#verify-a-change)

For design decisions see [architecture](README.md#architecture).
For the supported renderer set see [renderer enrollment](RENDERER_POLICY.md).

New to the engine? The [public sample walkthrough](SAMPLE_WALKTHROUGH.md)
covers a guarded edit and two reproducible cooks with the Qt contracts preset.
Its build directory is `build-qt-contracts`. The development preset below
uses `build`.

## Requirements

For Windows x64 development, install the following.

- Visual Studio 2026 or 2022 Build Tools with the C++ desktop workload and Windows SDK
- CMake 4.2 or newer for the checked-in presets
- Git and vcpkg, with `VCPKG_ROOT` pointing to the vcpkg checkout
- Graphics drivers for the native API the editor will use
- A shared Qt 6.8 or newer MSVC x64 kit for the Qt editor

`vcpkg.json` pins the dependency baseline and Lua override. CMake uses the
manifest to restore SDL2, font support, Vulkan headers/loader, glslang and the
other libraries. The `legacy-editor` manifest feature supplies Dear ImGui when
building the legacy editor. Vulkan is a required build dependency in the current
CMake graph, even for a D3D12-only project. A separate Vulkan SDK install
is not required when these manifest dependencies are available.

The standalone engine includes reusable VFX and needs no game, optional tool
package or private content depot. The independent VFXLibrary bridge is opt-in
(see [VFX](VFX.md)). Projects remain responsible for
restoring their own content and building any plugins/packages they declare.

On Windows, keep the checkout, build tree and shader compiler outside
`%TEMP%`. In a Visual Studio 2026 build, MSBuild reran an unchanged shader
rule when the vcpkg copy of `glslangValidator.exe` lived under the user
temporary directory. The same executable outside that directory passed
`PhlosionShaderBuildDependencies`. If you see MSB8029, check those paths
before diagnosing an include change.

## Build configurations

From the repository root:

```powershell
cmake --preset vs2026-qt -DQt6_ROOT=C:/Qt/6.8.3/msvc2022_64
cmake --build --preset editor
```

| Configuration | Use | Build command |
| --- | --- | --- |
| Development (`RelWithDebInfo`) | Daily editor use: optimized code, symbols and assertions | `cmake --build --preset editor` |
| Debug | Diagnostics and contract testing | `cmake --build --preset debug` |
| Release | Performance measurements and release-style qualification | `cmake --build --preset release` |

The `editor` preset builds `PhlosionQtEditor`, `PhlosionSceneEdit` and the
shared `PhlosionEditorPluginProbe`. The `qt-editor` preset runs the same build.
The `development`, `debug` and `release` presets build all enabled targets.
When changing build configurations, rebuild the editor and the project's plugin
together. ABI validation rejects incompatible modules.

Visual Studio 2022 uses its own build directory:

```powershell
cmake --preset vs2022
cmake --build --preset vs2022-debug
ctest --test-dir build-vs2022 -C Debug --output-on-failure
```

For Ninja, start in an x64 MSVC developer shell and use `ninja-msvc`,
`ninja-debug` / `ninja-release`, and `ctest --test-dir build-ninja -C Debug
--output-on-failure`.

`PHLOSION_BUILD_TESTS` defaults to `ON` for a standalone engine checkout and
`OFF` when included by another CMake project. For a fresh engine-only build,
configure with `vs2026`. When reusing a build directory, pass
`-DPHLOSION_BUILD_EDITOR=OFF -DPHLOSION_BUILD_QT_EDITOR_PROTOTYPE=OFF`
to disable the editor hosts. The `vs2026-qt` preset enables the Qt host.
Windows CI builds the Qt editor and the legacy host in separate jobs with
warnings as errors. The Qt job uses the pinned Qt 6.8.3 Windows base SDK.

### Ubuntu CPU contracts

Ubuntu 24.04 x64 CI builds the engine, Qt editor, scene tools, and public
fixtures with GCC and Ninja. The workflow pins the Qt 6.8.3 base and ICU
archives and uses the manifest's vcpkg baseline. On a clean Ubuntu host, run
the **Install build dependencies** step from the
[CI workflow](../.github/workflows/ci.yml) first. The pinned `libxcrypt`
port needs `libltdl-dev` even when `libtool` is already installed.

The commands below run the engine and scene-tool contracts. To include Qt,
enable `PHLOSION_BUILD_QT_EDITOR_PROTOTYPE` and set `Qt6_ROOT` to the
unpacked kit.

```bash
cmake -S . -B build-linux -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" \
  -DVCPKG_TARGET_TRIPLET=x64-linux -DPHLOSION_WARNINGS_AS_ERRORS=OFF \
  -DPHLOSION_BUILD_EDITOR_TOOLS=ON -DPHLOSION_BUILD_TESTS=ON -DPHLOSION_BUILD_GPU_TESTS=OFF
cmake --build build-linux --parallel 3
ctest --test-dir build-linux --output-on-failure
```

The Ubuntu job runs the CPU suite, including the POSIX file-lock test and
the terminal scene edit and batch checks. It uses Xvfb and software Vulkan to
exercise the relocated standalone runtime, then the installed editor and its
Cook & Play workflow. The same Vulkan environment runs the Qt performance
recorder, gameplay reload and rollback, and build-and-launch checks. GCC
warnings remain visible.

## Run the editor

### Qt Widgets editor

The Qt editor opens project descriptors and includes the public asset fixture
as a sample. Its Scene viewport presents directly into a Qt-owned child window
with the selected engine renderer.

The Qt build stages the Qt DLLs and Windows platform plugin beside the editor
executable.

```powershell
.\build\RelWithDebInfo\qt-editor\PhlosionQtEditor.exe
```

On Ubuntu x64, use a shared Qt 6.8 or newer kit with the xcb and offscreen
platform plugins. Configure `build-linux` with the Ubuntu
toolchain above, set `Qt6_ROOT` to the shared kit, then enable the Qt target. Install the X11 and xcb
development libraries and the Qt kit's platform runtime dependencies.

```bash
cmake -S . -B build-linux -DPHLOSION_BUILD_QT_EDITOR_PROTOTYPE=ON -DQt6_ROOT="$Qt6_ROOT"
cmake --build build-linux --target PhlosionQtEditor
QT_QPA_PLATFORM=xcb SDL_VIDEODRIVER=x11 ./build-linux/qt-editor/PhlosionQtEditor
```

The Linux editor uses Vulkan on X11. When you open `phlosion.project.json`
from the project picker, Qt runs the project's executable
`tools/Launch-QtEditor.sh` if it is present. The script runs from the project
directory and receives `--editor-executable <path>`, `--configuration <name>`,
`--state-directory <path>`, and `--projects-directory <path>` when configured.
The script prepares the project, starts the supplied editor with the descriptor
and the supplied directories, and returns. A failed script can print its
diagnostic for Qt to display. Projects without a script open directly with
their Linux editor modules already staged. Windows uses its PowerShell setup
script.

On a native Linux build, install the editor and its public sample together.
The editor component deploys the kit's non-system Qt libraries and platform
plugins, along with the scene CLI and Vulkan shaders. The sample component
installs the descriptor, plugin, cooker, and runtime beside it. The installed
editor uses the host's X11 and Vulkan platform libraries and any Qt libraries
provided by the system.
[Qt CMake deployment](https://doc.qt.io/qt-6.8/cmake-deployment.html)

```bash
cmake --build build-linux-qt --target PhlosionQtEditor PhlosionSceneEdit
cmake --install build-linux-qt --prefix build-linux-qt/editor-install --strip --component QtEditor
cmake --install build-linux-qt --prefix build-linux-qt/editor-install --strip --component QtEditorSample
QT_QPA_PLATFORM=xcb SDL_VIDEODRIVER=x11 ./build-linux-qt/editor-install/bin/PhlosionQtEditor
```

`PhlosionQtEditorInstall` moves both components to a fresh path and checks
the editor's help, scene inspection, and cooking. With native GPU tests
enabled and an X11 display, it also renders the sample and cooks and captures
the alternate scene after a guarded edit.

The project browser shows recently opened and discovered projects. Public Asset
Fixture is the bundled test project for rendering, editor commands, and cooking.
It appears at startup when there are no recent or discovered projects. Use
**Browse** to open any project descriptor. Pass `--projects-directory=<path>`
to list `phlosion.project.json` files in that directory and its immediate
subdirectories. **File > Open Project** uses the same browser.
**File > Close Project** saves the workspace and returns to the browser.
**File > Reload Scene** rereads the active scene and restores its camera and
the selection of any objects that are still present.
When another tool saves the active authored scene file, use **Reload Changed
Scene** in the status bar to see the saved changes.
Use **View > Scene Camera > Save Bookmark** to name the current camera pose,
and **Go to Bookmark** to restore it. Saving with the same name updates the
bookmark. Bookmarks are stored in the project's local workspace by scene.
Use **View > Reset Dock Layout** to restore the original panel placement
and visibility for the current window.

To stage the Development editor in a separate local directory, build the
`editor` preset, then install the editor and optional public sample:

```powershell
cmake --install build --config RelWithDebInfo --component QtEditor --prefix .\out\editor
cmake --install build --config RelWithDebInfo --component QtEditorSample --prefix .\out\editor
.\out\editor\PhlosionQtEditor.exe
```

Keep the staged executable with its DLLs, `platforms` directory, and
`shaders/vulkan` directory. Vulkan uses the adjacent shaders by default.
`PHLOSION_VULKAN_SHADER_DIR` selects an explicit shader directory.

Run `tools/Install-EditorPicker.ps1` to add **Phlosion Editor** shortcuts
on the Desktop and Start menu. The Qt picker discovers projects in the
workstation's sibling `Games` directory. Use `-LegacyPicker` to install a
separate shortcut for the original Windows picker.

When you choose a project's `phlosion.project.json`, Qt runs
`tools/Launch-QtEditor.ps1` if the project provides it. The script receives
`-EditorExecutable`, `-Configuration`, `-StateDirectory`, and
`-ProjectsDirectory` when a discovery directory is configured. It prepares
the project, starts the supplied editor with the project descriptor and
workspace options, and exits after starting the editor. The browser shows the
script's diagnostic output when setup fails. Cyberpunk uses this handoff to
prepare its content and stage its plugins.
Omit `--renderer` from an ordinary Qt handoff so the editor can use the
project's saved preference.

If a project only supplies `tools/Launch-Editor.ps1` or
`tools/launch_editor.ps1`, the picker uses that project's launcher and its
editor choice. Projects without a setup script open directly in Qt. Use
`--project=<path>` for a preconfigured project environment or an automated run.

The status bar reports the drawable size in pixels, Qt's scale factor, and
viewport focus. **View > Focus** moves the keyboard between the viewport
(Ctrl+Shift+F6), Outliner (Ctrl+Shift+F7), Inspector (Ctrl+Shift+F8), and
Content Browser search (Ctrl+Shift+F9). The dock shortcuts also reveal hidden
docks. Use **View > Find Command** or Ctrl+Shift+P to search available menu
commands. Use the arrow keys to move through the matches and Enter to run one.
The default layout places the Outliner above the Inspector on the right.
Drag dock titles to move, tab, or float panels, and drag their dividers to
resize them. **View > Panels** reopens closed panels. **View > Dock Layout**
moves the Outliner to either side without resetting the other docks.
**View > Reset Dock Layout** restores the default workspace. The editor
saves the arrangement with the project workspace.
Use **Edit > Preferences > Rendering** to change the renderer
for the current project. **Auto** uses the project's enrollment order and
tries the remaining enrolled backends if initialization fails. A successful
switch reopens the active scene with its camera, selection, and dock layout,
then saves the preference in the workspace profile. If the switch fails,
Qt restores the previous renderer. An explicit `--renderer` overrides the
saved preference, and bounded runs start from Auto by default.

With the fixture open, select **Marker** in Scene or Hierarchy.
Choose **Move**, **Rotate**, or **Scale** in the Scene toolbar. With the viewport
focused, use **W**, **E**, or **R**. Red, green, and blue handles edit X, Y, and Z.
The center diamond moves in the X/Y plane in Move mode and scales all three axes
proportionally in Scale mode. Rotate by dragging along a colored ring.

Turn on **Snap** or hold **Ctrl** while dragging. Move uses the project's fine
translation step when supplied and defaults to 0.25 source units. Rotate snaps
in 15-degree increments and Scale snaps in 0.1× increments. Project-defined
translation grids also apply during viewport moves.

The Inspector shows live values during a drag. Release to save or press Escape
to cancel. Click empty space in Scene to clear selection. Edit an Inspector
value and press Enter to save, or use **Reset to Source** to restore the marker's
original transform. Rotation and scale use the marker's center as the pivot.

Use the Inspector's **Name** field and press Enter to rename the selected
object. Clear **Enabled in Scene** to hide the fixture marker in Scene, Game
Preview, and Cook & Play. The disabled marker stays in Hierarchy so you can
select it and turn it back on. The name, enabled state, and transform save to
the active scene and share **Edit > Undo Scene Edit** and **Redo Scene Edit**.
Reopening loads it from
`build/RelWithDebInfo/scenes/fixture.scene.json` for the default project.

Choose **Edit > Duplicate Object** with the fixture marker selected to create
and select a copy. Copies have their own names, transforms, and enabled state.
Use **Reset to Creation** to restore a copy's initial transform and **Edit >
Delete Object** to remove it. The imported marker stays available as the
source for copies. Duplication and deletion use the same scene undo history,
and saved copies appear in Game Preview and Cook & Play.

The Outliner shows placed actors with distinct icons for meshes, lights,
cameras, and other object types. Projects can supply both organizational
folders and actor attachments. Expanding an actor reveals its attached children.
Widen the Outliner to show the **Type** column. Search by actor type with
`type:point light` or `type:player start`. Double-click an actor to frame it in
the Scene viewport. Double-click a folder to expand or collapse it. The
Outliner lists folders first and sorts names at every level. Numbers sort by
value, so **Pump 2** comes before **Pump 10**. The **Tree** menu can collapse all
branches below the world so its top-level
folders and actors stay in view. Global scene systems can expose read-only
Inspector details without showing a spatial transform.
Use **Filter scene objects** to find an object by name, stable ID, type, or
folder. Drag an editable marker or instance onto an existing folder or the
scene root to move it there. To create a folder, enter a path such as
`Set Dressing/Lights` in the Inspector's **Folder** field and press Enter.
Clear the field and press Enter to move the object to the scene root.
Folder moves use scene undo and redo and preserve the object's transform.

Ctrl-click objects in Scene or the Outliner to toggle selection. Shift-click
in the Outliner selects a range. Filtering keeps the selection, and the
Inspector shows how many objects are selected. Use **Frame** or **F** in
Scene or the Outliner to frame the group. For an object with a source asset, use
**Browse Source Asset** in the Inspector or Outliner context menu, or press
Ctrl+B, to find its catalog entry. With fixture marker copies selected, choose
**Delete Selected Objects** or press **Delete** in Scene or the Outliner.
One undo restores the whole group.

Projects can provide [surface picking](../src/engine/editor/EditorScenePick.h)
for Scene clicks. Click a mesh to select it. Shift-click to list the layers
under the pointer, including see-through objects. Hover a name to check
its ID. Escape keeps the old selection. Hold Ctrl while clicking to toggle
the result. Active brushes and camera controls keep their existing gestures.

The optional `phlosionPickEditorSceneV1` query receives a physical pixel
and the nearest projected marker. Return one row per hit in depth order,
including a marker if it should be selectable. A plain click skips
pass-through entries when a solid object or marker is available. The
project can decline the query to keep marker selection.

A project with surface picking can export `phlosionSceneGameStartToolsV1`
to offer a one-time start in the Shift-click menu. Query the last Scene
view without changing it. Supply the scenario, position and heading, or
a reason the spot is blocked. Qt starts the chosen scenario only on
request. Recheck placement after reset and before the first tick.
A rejected start returns to Scene. This action keeps the selection
and leaves the authored start untouched.

A project that exports `phlosionInspectSceneCollisionV1` also offers
**View > Show Selected Collision**. Select one or two objects in Scene or the
Outliner. The editor draws solid edges in cyan, triggers in purple and
travel in amber, even through the rendered surface. It queries the draft
and its camera after each Scene render while the switch is on. Return the
project's world edges and its clip matrix (depth from −w to +w), or
decline when the object has no preview. Two selections can alternate
every frame. Reuse both outlines and keep their combined edge count
within the renderer’s debug line budget. Scene guides, asset previews and Play are
independent of this setting.

Right-drag in Scene to orbit, middle-drag or Shift-right-drag to pan, and scroll
to zoom. With Scene focused, the arrow keys orbit and Shift plus an arrow pans.
Select an object and click **Frame** or press **F** to frame it when the project
provides world bounds. **Reset View** or **Home** restores the scene's starting
camera. Qt remembers the last view of each scene in the local project workspace.
Bounded runs use the project's starting camera.

For a bounded run, pass `--frames=10`. The default launch uses the generated
fixture descriptor when
`PHLOSION_BUILD_PUBLIC_ASSET_FIXTURE` is enabled.
Add `--hidden` to run the native viewport without showing the editor window.
The hidden drawable defaults to 1280 × 720 physical pixels. Set
`--viewport-size=640x360` to choose an exact size independent of display scaling.
`--game-aspect` still fits Game into that size. Hidden runs disable VSync and
support the same backend screenshot and metrics outputs as other bounded runs.
The timing JSON also includes the active scene, available scenes and scenarios,
layout object IDs and viewport visibility, asset catalog, and renderer counters.
Use `--scene-camera-position=3,4,6 --scene-camera-target=0,1,-2` to start Scene
from a specific pose. Timing JSON records the active view and rendered camera
position and target.
Use **View > Scene Camera > Copy Pose** to copy the current position and target
as JSON. **Paste Pose** restores that view with the scene's existing lens.
Save the same JSON to a file for `--scene-camera-file=<path>`, or pass it as
the `camera` input to the scene MCP bridge.
Pass `--select-object=marker --frame-selection` to start with a scene object
framed by its project-provided bounds. Repeat `--select-object` for a group.
The timing report includes the selected stable IDs.

The **Content Browser** lists the assets published by the project's editor plugin.
It also indexes cooked scenes, prefabs, and loose textures from the project's
content mounts and applies the descriptor's asset-browser exclusions.
Open a folder from the tree or the tile grid. The toolbar provides breadcrumbs
and Back, Forward, and Up buttons. Alt+Left, Alt+Right, and Alt+Up work while
the browser has focus. Search by name, ID, type, or path within the current
folder and its descendants. **Filters** can narrow the results by asset type,
source, or use.

Use **View** to switch between **Tiles** and **List**, resize thumbnails, or
show the asset details pane. **Browse by** switches between project-defined
collections and project-relative paths for mounted assets. **Include subfolders**
shows all descendants while browsing. The editor remembers these view options
per project.
Textures and supported cooked meshes show previews, and other assets show type
icons. Projects can supply a tile image at `content/thumbnails/<asset-id>.png`.
Thumbnails load as tiles come into view and persist in the local project
workspace across launches. Changing a source file or supplied tile image
invalidates its cached preview.
Select an asset and open **Asset details** to read and copy its metadata.
Choose **Asset Parts** beside the Content Browser search box or right-click
a model and choose **Inspect Asset Parts**. **Inspect Parts** above an open
asset preview opens the same panel. Use it to inspect meshes, rigs, material
slots, texture bindings, and animation entries. Selecting a material or texture shows
its available image and source information. Cooked model parts are read from
the packaged resources. Projects can supply equivalent inspection for their own
imported models, including a subset of a larger environment.
**Preview** or double-click opens a supported asset in the same
native viewport. Use **Back to Scene** to resume editing. **Refresh** scans the
content mounts in the background while you browse the current catalog. The
public fixture publishes its active scene archive and the typed meshes used by
that archive.

When a descriptor names an `asset_preview_plugin`, it provides previews for
mounted prefabs. The main project plugin provides previews for its own catalog.
In Asset Preview, the Inspector shows asset statistics and the controls exposed
by the preview kind. Animated previews can select a clip, pause, scrub, and
change playback speed. Model previews also expose quality, lighting, and
material views.
Use **Favorite** to keep a frequently used asset in the project's local list.
**Favorites only** combines with the other Content Browser filters. Right-click
an asset and choose **Show in Folder** to jump to it from a search, or choose
**Copy Asset ID** to reuse its exact catalog ID in a scene plan or preview command.
**Select Scene Instances** reveals and selects all objects in the open scene
that use that asset.

Right-drag to orbit the asset. Middle-drag or Shift-right-drag pans, and
scrolling zooms. With the viewport focused, the arrow keys orbit and
Shift plus an arrow pans. **Reset View**, Home, or F frames the asset again.

Pass `--asset-preview=<id-or-path>` to open a preview by its exact catalog ID
or path. `--asset-preview-animation=<index>` selects a zero-based clip and
`--asset-preview-animation=bind` opens the bind pose. Use
`--asset-preview-time=<seconds>` to seek and pause on a pose. Model previews
accept `--asset-preview-quality`, `--asset-preview-lighting`, and
`--asset-preview-material-view`. Pair `--frames` with `--metrics-output` to
record the observed pose, asset statistics, and catalog entries alongside
the timing report. Backend screenshots contain the preview's native
drawable.

For fixed capture framing, use `--asset-preview-front` or
`--asset-preview-back` and optionally set `--asset-preview-yaw=<degrees>`,
`--asset-preview-elevation=<degrees>`, `--asset-preview-zoom=<amount>`,
`--asset-preview-target-offset-y=<radii>`, and `--asset-preview-fov=<degrees>`.
The field of view is vertical. The timing report records
the camera position and target used to render the preview.

Select the **Marker** mesh and click **Add to Scene** from Scene or Asset
Preview. The editor saves and selects a new enabled instance using the asset's
default transform and an open placement position. **Undo Scene Edit** removes
the new instance and **Redo Scene Edit** restores it.

Projects can also accept a drag from the Content Browser into the Scene viewport.
The project plugin decides how the drop position maps into its scene and saves
the new instance through the same editing history as **Add to Scene**.

Find commands published by the active project under **View > Project Commands**
or in **Find Command**. A command with options opens the **Project Tools** dock.
Each command supplies any required confirmation. Results appear in the status
bar. Commands can refresh the scene or asset catalog after they run.
The terminal scene editor also lists command options with `--project-commands`.

**Play Game** or F8 starts a project-provided scenario in the native viewport. The
fixture starts from the authored marker placement and advances at 60 Hz. Click
the Game viewport and use Left/Right or A/D to move the marker during playback.
**Pause** freezes the scenario, **Step** advances one tick, and **Resume**
continues from that tick. F8 also pauses and resumes play. **Stop Game**,
Shift+F8, or Escape with the viewport focused
returns to Scene and discards preview movement.

Projects with different setup costs per scenario can export
`phlosionInitializeGameScenarioV1` (see `EditorGameScenario.h`). Qt passes
the scenario ID before selection on first start, when it changes, on scene
reload, or when the preview is no longer ready. A failed preparation can
be retried. Stopping and starting the same ready scenario reuses its setup.
Projects without this export keep the shared `initializeGamePreview` path.

**File > Open Project** or **Ctrl+O** opens a project descriptor in its own
editor window. Each new window uses the project's first supported renderer
unless launched with an explicit `--renderer`. **File > Open Recent** lists
projects that successfully opened. Closing a project window saves its dock
layout and window placement for the next time that project opens. Interactive
launches reopen the scene that most recently finished drawing. An explicit
`--scene` selects a location for the launch. If an implicitly remembered scene
is unavailable or its plugin fails to open it, the editor returns to the
authored startup scene. This state lives in the Qt editor's local application-data
directory. Use
`--state-directory=<path>` for an isolated profile. Bounded `--frames` runs
use the default layout and leave the profile untouched.

Use the scene selector above **Hierarchy** to switch between project scenes.
The viewport, hierarchy, asset catalog, and Game scenarios follow the open
scene. The fixture includes two scenes with separate saved marker placements.

In the **Outliner**, right-click a folder and choose **Select Contents** to
include nested folders, even if they are collapsed. A filter narrows the
command to **Select Matching Contents**. Press Enter in a nonempty filter to
select matches across the scene. For example, `type:Mesh` picks matching
objects without including parents shown only for context.

Right-click a parent and choose **Select Attached Objects** to select its
descendants. A filter limits this to matching attachments. Right-click a
child and choose **Select Parent** to return to the fixture.

In projects with [attachment tools](../src/engine/editor/EditorSceneAttachments.h),
choose **Edit > Edit Attachments** or use the Outliner context menu.
Check the **Edit** and **Keep** rows. Only the highest selected objects
change parents. Search for a parent by name or ID and click **Attach**,
or use **Detach** to remove the existing links. Objects stay in world
space. Later moves follow the new hierarchy. Undo restores all links.

Select two or more objects and choose **Edit Shared Properties** in the
Inspector or the Outliner context menu. Pick a field that every object
exposes for editing. **Set value** replaces mixed values, **Add** applies
an offset and **Scale to (%)** scales each original (80 means 80% of its
saved value). For switches, choose **On** or **Off**. Check the saved and
proposed columns. A value outside any object's range blocks the whole edit.
Click **Preview**, review the additional rows for attached objects, then
**Save** for one undo step. Changing an input or cancelling clears the preview.

Projects opt in through [shared property tools](../src/engine/editor/EditorSharedProperties.h).
Publish stable field IDs and consistent Inspector sections, names and types.
The project must validate the entire selection, including unchanged rows,
check the saved values and report indirect changes before committing.

With [fixture lights](../src/engine/editor/EditorFixtureLights.h), select
a fixture or one of its light actors and open **Edit > Fixture Lights**.
Use the filter or checkboxes to narrow the edit. Only visible, checked rows
contribute to the preview. Compare the adjusted and saved lighting or
switch the checked lights off temporarily. Choose **Adjusted lights** to
save the changes in one undo step. **Select Emitters** discards the preview
and selects the immediate parents of the checked lights.

The optional `phlosionEditorFixtureLightToolsV1` extension supplies each
light's saved values and its owners in order from emitter to root. Validate
those originals at preview and apply. An empty preview restores the saved
lighting without touching the undo history.

For projects that start with placement guides, **View > Show Scene Guides**
or **G** in the Scene viewport hides or restores the project overlay. Selection
and transform tools remain available. Use `--hide-scene-guides` for an
unobstructed capture. This affects the editor view only.

For projects with batch preview and save, the **Move** handle appears over
the visible members of a compatible selection. Drag to move all selected
objects, including those outside the viewport. **Snap** or holding Ctrl
after starting the drag snaps the shared offset, preserving the spacing.
Escape cancels the preview. Release to save one edit. The handle requires
a common coordinate system, matching snap settings and at least one shared
translation axis.

If the project supports **Edit > Repeat Selection…**, select one object or
a group, then enter the number of extra copies and the offset between them.
For example, three copies at X = 0.2 and Y = Z = 0 give four positions in a
row, including the original. Preview the spacing, then cancel or create all
the copies in one undoable edit. The Outliner selects the new objects.
The optional `phlosionEditorSceneRepeatToolsV1` project export determines
eligible selections and copy limits, stages previews and assigns stable IDs.

If the project measures every selected mesh, **Spacing** also offers
directions along the positive and negative axes. **Edge gap** is the
distance from one copy's outside edge to the next. For a group, the
measurement spans all selected meshes. A gap of zero puts the measured
bounds in contact. Check the preview, especially on irregular shapes.

To enter an exact offset, select one or more objects in the Outliner and use **Edit > Translate Selected
Objects** to move them by the same X, Y, and Z offsets. The command is available
when all selected objects support translation in the same coordinate system
and the project supports saving a batch. Projects with batch preview show the
offsets in the Scene viewport before saving. **Cancel** discards the preview.
**Move Objects** saves all offsets together, and one undo restores the selection.
**Edit > Arrange Selected Objects** aligns object origins to the minimum,
midpoint, or maximum along a shared editable axis. With at least three
objects, it can space their origins evenly while keeping both endpoints.
The arrangement uses the same preview, save, and undo workflow as translation.

With batch preview, **Translate**, **Arrange** and **Check Placement**
list other objects that move with the selection under **Also affected**.
For example, moving a shelf can move all the stock attached to it.
The editor repeats the preview before saving. If an attachment moves an
object that the arrangement needs to keep fixed, the operation stops.
Change the selection or detach that object before arranging it.

For measured meshes you can also align their low edges, centers or high
edges. **Equal gaps within span** uses three or more objects, preserves
the outside span and rejects a row with too little room. **Fixed gap from
low edge** anchors the low end and packs two or more meshes toward the
positive axis. These modes use the project's mesh measurements at the
current scale and rotation. Check the arrangement in the viewport.

**Edit > Snap to Surface** lowers the selection in one undoable operation
in supporting projects. **End** triggers it while the Scene viewport has
focus. The project determines which objects and supports are eligible.
A rejected query leaves the entire selection in place.

Use **Edit > Check Placement** to inspect the selection first. In a
project that supplies placement checks, the table lists the center
support, gap, edge samples and possible obstructions for each item.
Hover over a gap to see the saved and proposed positions. Toggle
**Preview Snap to Surface** to check the result in Scene before saving.
**Select Flagged Objects** selects the items with issues in the displayed
state and discards the preview. **Save Snap** rechecks the placement and
stores the group as one undoable edit. The warnings are advisory.

To investigate a crossing, turn off the snap preview, select the row
and choose an obstacle by name and ID. **Frame Pair in Scene** closes
the dialog, selects both objects in the Outliner and moves the camera
to them. It also turns on **Show Selected Collision** when the project
supports it. Framing a pair never saves a transform.

In Perspective, framing a pair also clips foreground geometry up to
the nearest corner of the selection bounds. This helps when the
camera lands behind a wall. Use **View → Clip Foreground to Selection**
to inspect any one or two objects this way. Orbit to change which
surfaces are in front. **Exit Cutaway** restores the view at the same
angle. Changing the selection or resetting the view clears the cutaway.
This temporary lens adjustment leaves the scene and Game cameras intact.

To support these tools, implement the optional
[scene transform queries](../src/engine/editor/EditorSceneTransforms.h).
`phlosionMeasureEditorSceneMeshV1` returns axis-aligned bounds in the
translation coordinate system. `phlosionResolveEditorSurfaceSnapV1`
checks eligibility with a null output. With an output buffer, return
absolute positions in input order without editing the scene. Qt submits
the complete proposal through the same validated batch used for Move.
`phlosionCheckEditorScenePlacementV1` inspects the current state, including
any staged preview. Return one result per ID with a gap of zero for
resting contact, an empty gap for missing support, and the affected
object IDs for conflicts. Keep expensive geometry checks on demand.

When every selected object supports visibility edits, the Inspector's
**Enabled in Scene** checkbox also edits the selection in one save. A mixed
checkbox enables the group on the first click. Undo restores each object's
previous state.

Use **Edit > Selection Sets** to save a named object selection and recall it
later, including after reopening the project. Sets are stored locally for each
project and scene. Recalling a set selects the objects that are still available
and reports how many it found. Removing a set leaves the scene objects in place.

Use **Edit > Review Transform Plan…** to open a JSON plan from the scene MCP
bridge. Qt checks the project, active scene, and every expected transform. The
review shows saved and proposed values. Projects with batch preview
also show the draft in the Scene viewport and list indirect changes
under **Also affected**. **Cancel** discards the
draft. **Save Changes** writes the whole plan as one undoable scene edit.
To align or distribute origins from a plan, add `arrangement` with the objects'
`coordinate_system`, an `axis` of `x`, `y` or `z`, and a `mode` of `minimum`,
`midpoint`, `maximum` or `distribute`. Each edit supplies its `object_id` and
full `expected` transform. The editor computes the positions using the same
rules as **Arrange Selected Objects**. The plan requires a shared continuous
coordinate system and an editable axis on every object. A terminal dry run
with `PhlosionSceneEdit --plan=<file>` reports the same positions. Add `--write`
to save them.

For measured arrangements, choose `low_edge`, `bounds_center`, `high_edge`,
`equal_gaps` or `fixed_gap`. Only `fixed_gap` takes a nonnegative `gap` in
the shared translation units. For example, on a metre grid a `gap` of
`0.035` spaces the mesh bounds 3.5 cm apart. The first low edge stays put.
For each object, copy `mesh_bounds` from a separate read with
`PhlosionSceneEdit --project=<descriptor> --measure-mesh=<id>` into the
edit's `expected_bounds`. Repeat the measurement option for up to 128
distinct meshes. Use the full precision of both `minimum` and `maximum`.
The bridge's `prepare_arrangement` does this automatically. Qt rechecks the
plan when you save, including the measurements of any stationary anchors.
A changed mesh with identical bounds still passes the measurement check.

Use **Edit > Review Asset Placement…** to open a plan from
`prepare_asset_placement`. Qt checks the project, scene, current object IDs,
and asset reference. New plans also check the saved transforms and visibility
of those objects. It shows the asset preview when available. **Add to
Scene** uses the project's usual placement and undo commands.
`PhlosionSceneEdit --placement-plan=<file>` checks the same plan from the
command line and reports the resolved asset. To save a reviewed placement
in an isolated verification scene, use
`PhlosionQtEditor --project=<descriptor> --hidden --frames=4 --apply-asset-placement=<file>`.
The editor applies the plan before rendering or running a transform script.
A stale plan exits with an error before modifying the scene.

Pass `--scene=<id>` to open a scene directly and `--game-preview=<id>` to
preselect a scenario offered by that scene. Add `--play-game-preview` to start
Game on launch. Use `--game-aspect=16:9` or `--game-aspect=21:9` to fit Game
inside the viewport. Scene and asset previews still use the full viewport.

Use **View > Save Viewport Image…** to save a PNG of the Scene, Game, or Asset
Preview at its native drawable size. For a bounded hidden run, pass
`--capture-viewport=<file.png>` to save the first presented frame. Add
`--capture-viewport-frame=<index>` to choose a later zero-based frame within
`--frames`. When requested, the metrics report includes the image's frame index.

Use **View > Compare Viewport Images…** to open a reference and candidate PNG.
For images with matching pixel dimensions, use the wipe or the amplified
difference view to locate changes. The count and channel error values use the
decoded RGBA values before amplification. **100%** shows the captured pixels
at their native scale.

For automation, run `PhlosionQtEditor --compare-viewport-images=reference.png
candidate.png` to print the same decoded pixel measurements as JSON without a
display or renderer. Add `--require-identical` to return code 1 when pixels
differ. Missing, invalid, or differently sized images return code 2.

For a repeatable capture, `--fixed-delta=<seconds>` gives Game simulation
and asset preview playback a fixed time per frame. Use `--frames=<count>` to
exit after that many presented frames without activating the editor window. A bounded run without
`--project` opens the fixture directly. Repeat
`--open-scene-at=<frame>:<id>` in ascending order to exercise scene changes
after specific frames. Each change returns to Scene using the same renderer.
Use `--reload-scene-at=<frame>` to reread the active scene during a bounded run.

```powershell
.\build\RelWithDebInfo\qt-editor\PhlosionQtEditor.exe --scene=fixture/alternate --game-preview=fixture/marker-playback --play-game-preview --game-aspect=16:9 --fixed-delta=0.016666667 --open-scene-at=6:fixture/scene --frames=12
```

Use `--scene-transform-script=<path>` with `--hidden` and `--frames` to inspect
and edit one Scene. Each step runs before its zero-based render frame. Frame
numbers must increase and fit inside the launch. Use the object's stable ID for
`inspect`, `expect`, `preview`, or `apply`. The last three take one or more of
`translation`, `rotation_degrees`, `scale`, and `suppressed`. Optional
`project_id` and `scene_id` fields check which document opened. Use `expect`
before editing to compare the stated fields with the current values.

```json
{
  "schema": "phlosion-scene-transform-script-v1",
  "project_id": "phlosion-public-asset-fixture",
  "scene_id": "fixture/scene",
  "steps": [
    {"frame": 0, "op": "expect", "object": "marker", "translation": [0, 0, 0]},
    {"frame": 1, "op": "preview", "object": "marker", "translation": [0.5, 0.25, 0]},
    {"frame": 2, "op": "inspect", "object": "marker"},
    {"frame": 3, "op": "cancel"}
  ]
}
```

Pass `--metrics-output=<file.json>` to read the observations in
`capture.scene_transform_inspections`. `cancel` reverts a preview and closing
the editor also drops any pending preview. `commit` saves a preview, `apply`
saves an edit immediately, and `undo` and `redo` update the saved project via its
scene history. `apply_batch` takes an `edits` array. Each entry names an `object`
and supplies any of the same transform fields as `apply`. An optional
`expect` object on an entry guards the edit against the specified current
values. The tool checks all guards before saving any object. Projects that export
`phlosionApplyEditorSceneTransformsV1` can save multiple objects in one write
with one undo entry. Use a disposable project copy to test saving commands. A failed
step stops the run. Edits saved by earlier steps are still on disk.

`preview_batch` accepts the same guarded edits and records the observed
transforms in `capture.scene_transform_inspections` at that frame. It uses the
project's optional `phlosionPreviewEditorSceneTransformsV1` export to stage the
entire batch without writing a file or adding history. Use `cancel` to discard
the preview. To save the same edits, cancel and run `apply_batch` so its guards
check the saved transforms again.

`PhlosionSceneEdit` opens the same project plugin from a terminal without
loading Qt or creating a renderer. It prints a JSON record prefixed with
`[PhlosionSceneEdit]` containing the project and scene IDs, layout objects,
their capabilities and transforms, and any scripted observations.

```powershell
.\build\RelWithDebInfo\PhlosionSceneEdit.exe --project=build/RelWithDebInfo/PublicAssetFixture.phlosion.project.json
```

Pass `--scene=<id>` to select the startup scene and `--script=<path>` to run
the same steps as a Qt launch. Frame numbers specify order in the terminal.
Use `--plan=<path>` to check a prepared JSON plan and read each proposed
transform in `scene_transform_plan`. Add `--write` to save the checked plan.
Pass `--game-previews` to list the scenarios the project offers for the open
scene. Hidden Qt metrics for a running Game scenario report `game_ticks`,
which counts the fixed updates processed since that scenario started.
Pass `--assets` to include the Qt Content Browser catalog, including mounted
prefabs and project runtime assets. Prefab dependency counts and content hashes
come from the cooked file header.
Use `--asset-query=<text>` to search names, IDs, types, categories, and paths.
`--asset-category=<path>` includes that category and its descendants.
Combine these with `--asset-source=cooked|project` and
`--asset-use=previewable|placeable` to match the corresponding Qt filters.
Use `--asset=<id-or-path>` to inspect one catalog entry. For a mounted PHLO
model, the tool verifies the prefab and its mesh, material, skeleton, and
animation containers. The report includes geometry counts, clips, and hashes
for its dependencies. Material references include the actual texture file and
size when its content hash matches, or the diagnostic when the check fails.
For a PHSC scene or a PHLO prefab archive, the tool verifies the embedded file
table and reports each file's path, size, and hash. It also reports the hashes
declared for external dependencies.
Repeat `--cooked-asset=<id-or-path>` with `--project` to inspect several mounted
files in one report. This mode reads the descriptor and the cooked files
without loading a project plugin or opening a scene.
In Qt, select a mounted asset and choose **Inspect Cooked File**. **Package
Contents** lists packed files and declared dependencies, with hash check
results for model textures. Select a row to see its path or diagnostic when
available. **Details** includes the complete archive or model report.
Inspection runs in the background. **Refresh** rescans mounted assets and
retains the selected asset when it is still listed.

### Import a static model

Projects with an Asset Workspace show `.gltf` and `.glb` files under
**Content Browser > Sources > Workspace**. Open a **Model Source** or choose
**Review Import** to inspect it and select the destination before publishing.

Use **Import** in the Content Browser to choose a glTF or GLB file, an asset ID,
and a project content mount. Forge cooks the model into that mount's
**Imported** folder and selects the asset when the catalog refreshes. Use
**Preview** to view it in the native viewport and **Inspect Cooked File** to
check its resource and source hashes. The import copies no source documents
into the cooked mount. **Import** creates a new ID. Right-click a Forge static model and choose
**Reimport Model** to publish a revision at the same path. If an editor changed
the cooked asset since the catalog read it, refresh the entry before retrying.

The static importer bakes scene node transforms, preserves vertex colors and
ordinary opaque or alpha-cutout PBR materials, and cooks their texture maps
to KTX2. Use the project's authoring rules to place the imported asset in a
published scene. Skinning, animation, blend materials and extensions outside
the documented glTF subset need a source-specific import path.

The same import is available in the terminal.

    PhlosionForge import-static --project=<descriptor> --mount=<mount-id> --source=<prop.gltf> --asset-id=<id>

The import review reports the proposed geometry, material slots, texture
bindings and source files. Forge checks the reviewed source again before it
publishes. To inspect a Blender glTF or GLB export before staging it, run

    PhlosionForge inspect-static --source=<model.gltf>

Pass the returned `source_hash` as `--expected-source-hash` to either import
command to require that exact set of source files.

For a scripted reimport, get the prefab's cooked content hash from
`PhlosionSceneEdit --cooked-asset` and pass it as the expected version.

    PhlosionForge reimport-static --project=<descriptor> --mount=<mount-id> --source=<updated.gltf> --asset-id=<id> --expected-content-hash=<hex>

Reimport publishes new resource files before changing the prefab. Existing
readers can still use the prior resource files. The model and material slot
IDs stay stable across revisions.

#### Place a cooked static mesh

In a scene that accepts the import, select **Add to Scene** or drag the
**Static Mesh** from the Content Browser. The **Placeable** filter and
`PhlosionSceneEdit --assets --asset-use=placeable` list eligible entries.
Each placed object needs its own ID and transform. Its mesh reference is
the full project-relative `.phlo` path. Keep the source file and the short
Forge asset ID for future imports.

Projects can expose **Material Tint** in the Inspector for a single placed
mesh or a selection of meshes. **Select Same Mesh** selects every placement
of the same asset in this scene, including disabled objects. Check the
count before applying. To limit a change to one shelf, select its stock in
the Outliner instead.

In **Material Tint**, choose **Whole mesh** or a single **Surface** when
the project exposes material slots for the selection. A slot can show a
thumbnail of its original base texture or a swatch of the mesh's vertex
colors. Check the slot number as multiple materials may share an image. Choose a color or enter a six-digit sRGB hex
value. The slot and whole-mesh colors multiply together in linear RGB.
White removes the multiplier at the chosen level. Neither edit replaces
a texture or changes the imported asset.

Use **Create a shared tint** to link the selected surfaces by name, then
**Edit shared tint** on one member to change all of them. Check the number
of linked uses, including those outside the selection. **Change selection
only** sets an independent color. **Unlink and keep colors** preserves each
current color even for a mixed selection. Undo restores colors and links
together.

The optional [mesh tint extension](../src/engine/editor/EditorMeshTint.h)
returns the project’s selection state, named colors and stable object IDs.
Qt converts sRGB to linear RGB and rechecks the selection on Apply. The
project validates the target IDs, saves one transaction and owns undo.
The separate optional `phlosionEditorMeshSlotTintToolsV1` companion
returns the mesh path, revision, target IDs and authored slot ordinals.
Reinspect this snapshot on Apply and reject stale targets before writing.
Keep this inspection off the per-frame path. Projects with only the
whole-mesh extension keep their existing workflow.

#### Assign a different material to a slot

Choose **Assign Material** in the Inspector with compatible placements
selected. **Show affected placements** lists their IDs. Pick the **Target
slot** and check **Current**. The initial list covers the scene. In
projects that support browsing other published meshes, **Source** lets
you inspect one such mesh without placing it. Search within the chosen
source by mesh, slot or material name. **Full
material** uses the source maps and surface properties. **Base color map
only** changes the color texture and filters out sources without one.
Both keep the target's UVs, baked vertex colors and tint multipliers.
Check the result in Play. **Restore Imported** removes the assignment for
this slot. Undo restores the previous selection of materials.

The optional [material tools](../src/engine/editor/EditorMeshMaterial.h)
export `phlosionEditorMeshMaterialToolsV2`. Inspect only on demand.
Recheck the selection, revisions and source compatibility on Apply. A
saved link names a model and an imported slot. Resolve it against the
published asset, even when a placement of that source has its own edits.
Keep donor assets in the export dependencies.

Projects can also export `phlosionInspectPublishedMaterialsV1`. The
editor filters the Content Browser's placeable static imports through
this callback with a null output. Check eligibility without file I/O.
Read only the mesh chosen by the user. On assignment the editor appends
its inspected slots to the expected selection. Re-read that mesh and
compare the complete selection before registering a new dependency.
Cancel, preview and failed inspection must leave the scene unchanged.

For reimport, `CookedStaticScene::slotGeometry` records ordered triangle
positions and UVs per slot. It survives edits to textures and baked colors.
A project can save both fingerprints when assigning a material and mark
the link inactive on mismatch. The picker supports reassignment and
restore for inactive links. Reordering triangles can require review even
when the rendered surface looks identical. Two slots with identical
triangle streams cannot be distinguished by this check.

#### Expose static imports to a project

For project adapters, return a `placeable_static_mounts` array of project
mount IDs from `phlosionDescribeEditorAssetBrowserV1` for the active
scene. Omitting it keeps Forge imports preview-only. Qt and SceneEdit apply
this to recognized static imports in project mounts. The adapter still
validates the path, scene and asset when handling instantiate and drop.

`loadCookedStaticScene` in
[CookedStaticScene.h](../src/engine/render/gltf/CookedStaticScene.h) reads
the published root, mesh, skeleton, animation, materials and referenced
textures. It returns local bounds and a snapshot for the existing glTF
draw path. The import has already baked the node transforms and base color
factor. Share the snapshot across instances and use separate motion IDs.

To refresh an open scene after a successful Qt reimport, export the
optional `phlosionRefreshStaticImportV1` callback declared in
[EditorAssetBrowser.h](../src/engine/editor/EditorAssetBrowser.h).
Reload the shared snapshot on the editor thread. A load failure leaves
the old snapshot intact. Qt reports the error and the publication stays on
disk. External edits require a scene reload unless the project watches them.
For distribution, follow the current root’s dependency graph and include
its referenced textures. Prior revisions may share the same folder.

### Validate cooked assets

Choose **Content Browser > Settings > Validate Cooked Assets** before sharing
a build. Validation checks required content mounts and cataloged project and
library archives and models. It
reports damaged package files and missing or changed model textures. Select a
reported asset and choose **Browse Asset** to jump to its catalog entry.
Workspace drafts are excluded. The report counts the external archive
references that the project still needs to resolve in playback.

Run the same check from a script with
`PhlosionSceneEdit --project=<descriptor> --validate-cooked-assets`. It reads
cooked files without loading the project plugin. The JSON report accompanies
exit code `0` for a clean check and `2` for reported issues. Invocation and
descriptor errors return `1`.

Pending previews are discarded before the final inventory. Saving, undo, and
redo require `--write` and a script that identifies the project and scene.
Use an `expect` step to check the source transform before saving an edit.

On Windows and Linux, projects with a `gameplay_reload` configuration have a
**Gameplay** menu.
Use **Rebuild Gameplay** to build the configured CMake target, or enable
**Auto Reload** to build after source saves settle. **Gameplay Build** shows
the current status and compiler output.

After a successful build, Qt reopens the active scene and restores the camera,
selection, and dock layout. Game returns to Scene and retains the scenario
selection when it is still available. The editor keeps the previous module
available until the replacement renders successfully. Use
`--rebuild-gameplay --frames=<count>` to verify one build and reload in a
bounded launch.

Projects that expose the SDL Game input extension receive keyboard, mouse,
and controller events in Qt. Click Game to give it focus. The game owns
Escape for its menus, while **Shift+Escape** or **Stop Game** returns to Scene.

Use `--input-replay=<path>` to run a `phlosion-sdl-replay-v1` script in Qt.
The project must expose the SDL Game input extension. Set `--frames` to a
count from 1 to 10000. Replay starts Game automatically and uses a 60 Hz
frame cadence by default. Set `--game-preview=<id>` to select a scenario
and `--fixed-delta=<seconds>` to override the cadence. Script frame 1 is
the first presented Game frame. Scripted play and pause control simulation,
while scripted focus and pointer state drive the Game input gate.
Use `--real-time-replay` with `--input-replay` to exercise the live Game
clock, including cold startup, while replay events remain frame-indexed.

In Qt, stop Game, choose the scenario, and open **View > Review Game Input
Replay…**. Choose a replay JSON file and the last frame to show. The editor
reloads the saved scene and uses the same fixed cadence as the terminal
replay. Pause and **Step Frame** advance through the script. When the replay
reaches the chosen frame, the Game viewport holds that image for inspection
or **Save Viewport Image**. **Stop Game** returns to Scene. The next live
preview reopens the saved scene with a fresh input session.

Add `--metrics-output=<file.json>` to a bounded Qt run to record render
callback, viewport, Game update, present wait, and available GPU timings.
The report includes the native backend and the final drawable dimensions.
`--metrics-warmup-samples=<count>` excludes that many initial presented frames
from steady summaries and defaults to 10. Bounded Qt runs use the editor's
normal vsync setting and report present wait separately. The report is written
after the final frame. `startup.content_catalog` measures discovery of cooked
files and the time to publish the results into the browser. It includes the
number of cooked assets and the total after adding project-provided assets.
Interactive launches scan cooked files in the background so the workspace can
open first. Bounded launches complete the catalog before capture. Use a separate
timing run when benchmarking screenshots.

Projects with `play_configurations` have a **Play** menu for their standalone
launch profiles. A profile can build a CMake target first. **Play Output**
shows the compiler output, and **Stop** cancels an in-progress build.
Qt passes the configured arguments, working directory, and environment to the
game, including the current renderer for a `{renderer}` environment value.
Use `linux_executable` to select a different project-relative path on Linux.
`{config}` selects the active editor build configuration in either executable
path.
Launching a standalone game pauses the embedded preview. The standalone game
can keep running after the editor closes.

Use `--launch-play=<id> --exit-after-play-launch` to build and start a
standalone profile from a script. The editor exits with an error if the build
or launch fails.

Projects can register a separate `review_export` for playable builds that use
their own content pipeline. The descriptor names the `program_environment`
variable, a list of initial `arguments`, a suggested `folder_name`, and the
root `entrypoint` a player opens. Set `linux_entrypoint` when Linux builds use
a different launcher name. The project setup supplies the absolute
program path in that environment variable. Qt runs the program from the project
directory and appends `--output` with a new staging path.

**Play > Export Review Build…** exports the saved startup scene to a new
folder. The editor publishes it when the program succeeds and supplies the
entrypoint. **Play Output** shows export progress. **Cancel Review Export**
stops the current export. **Open Review Folder** opens the project's latest
published folder across editor sessions. The next export starts in the same
parent directory and suggests a fresh folder name.

### Cook and run the fixture

In Qt, **Cook & Play** cooks the saved scene into a fresh temporary directory
and opens it in the standalone runtime on the editor's selected renderer.
Click the scene or press Space in the runtime to pause or resume. Press Escape
to close the runtime or use **Stop** in the editor. **View > Play Output** shows
the cook and runtime logs.

**Cook to Folder…** exports the saved scene and its dependencies into a new
folder. Choose a name inside an existing directory. The export includes
`phlosion-cook.json`, which records the cooked paths, sizes, and hashes for
verifying the package or launching it with the project's standalone runtime.
The manifest also records relative links whose targets are inside the package.
A broken or external link fails the export and verification.
Use `--cook-scene-to=<directory>` with `--hidden --frames=<count>` for the same
workflow in an automated run.
Use **Verify Cooked Folder…** in the Play toolbar to check a folder against
its manifest. **Play Output** shows changed, missing, and unexpected paths.
**Stop** cancels a check. The same check is available without a display
through `PhlosionQtEditor --verify-cook=<directory>`, which reports every
path in JSON and exits with an error when the folder differs. When running
a standalone build, use a separate working directory for transient files
and point the runtime at the package using its cooked-root option.

The optional `cook_and_play` entry declares portable project-relative
`cooker` and `runtime` executable paths. The cooker receives the project
descriptor and an output directory. The runtime receives `--cooked-root`,
`--api`, and `--play`. Set `supports_scene_selection` to `true` when both
tools accept `--scene=<id>`. The editor then cooks and launches the open scene.
Tools without that option are available while the startup scene is open.

For a scripted check, use `--cook-and-capture=<output-prefix>` with
`--hidden --frames=<count>`. After its last frame, the editor cooks the
active saved scene and launches a hidden standalone capture on the active
renderer. It writes `<output-prefix>.png` and `<output-prefix>.json` in an
existing directory and exits with an error if the cook or capture fails.
The project must set `cook_and_play.supports_capture` to `true` and its
runtime must accept `--handshake`, `--width`, `--height`, and
`--screenshot-frame` without `--play`. The screenshot path comes from
`PHLOSION_BACKEND_SCREENSHOT_PATH` in the child process.

Pass `--cook-capture-timeout-ms=<ms>` to set a deadline from editor startup.
Qt publishes the PNG and report after the runtime exits successfully and both
files are present. Failed captures discard their temporary files so the same
output prefix can be used again.
Add `--cook-manifest` to also publish `<output-prefix>.cook.json`. The inventory
records the scene ID and sorted cook-relative paths with byte counts and SHA-256
for each regular file. Symlinks are recorded as links. Equal cook output
produces the same manifest across staging directories.
On expiry, Qt ends the active cooker or runtime, removes the staging directory,
and returns an error.

After moving the Marker, cook the saved project and launch it with the standalone
fixture runtime from PowerShell as well.

```powershell
cmake --build build --config RelWithDebInfo --target PublicAssetFixtureCook PublicAssetFixtureRuntime
.\build\RelWithDebInfo\PublicAssetFixtureCook.exe .\build\RelWithDebInfo\PublicAssetFixture.phlosion.project.json .\build\cooked-fixture
.\build\RelWithDebInfo\PublicAssetFixtureRuntime.exe --cooked-root=.\build\cooked-fixture --api=d3d12 --play
```

The output contains `fixture/scene-a.phscene` and the loose resources it
references. To cook and launch the alternate scene, add
`--scene=fixture/alternate` to both commands. The runtime opens the selected
archive from that resource directory. Use
`--api=vulkan` to run the same cook with Vulkan. For a relocated Windows run,
stage the runtime executable and its DLLs, and set `PHLOSION_VULKAN_SHADER_DIR`
to the staged copy of `build/generated/vulkan` when using Vulkan.

On Windows, the `FixtureRuntime` install component stages the standalone
executable, its runtime DLLs, and Vulkan shaders. You can build it without an
editor. It uses the normal Microsoft C++ runtime installed on the machine.

```powershell
cmake --build build --config RelWithDebInfo --target PublicAssetFixtureCook PublicAssetFixtureRuntime
cmake --install build --config RelWithDebInfo --component FixtureRuntime --prefix build/fixture-package
.\build\RelWithDebInfo\PublicAssetFixtureCook.exe .\examples\public_asset_fixture\phlosion.project.json .\build\fixture-package\content
.\build\fixture-package\PublicAssetFixtureRuntime.exe --cooked-root=.\build\fixture-package\content --api=vulkan --play
```

The package check cooks two independent source copies and compares SHA-256
for each output file. The native check runs the relocated package from a
separate working directory with the Windows system PATH on D3D12 and Vulkan.
Pass `--validate-cooked --cooked-root=<directory>` to the standalone executable
to validate the selected scene and its required dependencies without opening
a window. The command prints the resolved scene root and content hash.

On Ubuntu x64, the same component stages the Linux executable and bundled
Vulkan shaders. The target system supplies the Vulkan loader, driver, and C++
runtime. The Ubuntu CI job also runs the relocated package under Xvfb with
Mesa's software Vulkan driver.

```bash
cmake --build build-linux --target PublicAssetFixtureCook PublicAssetFixtureRuntime
cmake --install build-linux --component FixtureRuntime --prefix build-linux/fixture-package --strip
./build-linux/PublicAssetFixtureCook examples/public_asset_fixture/phlosion.project.json build-linux/fixture-package/content
./build-linux/fixture-package/PublicAssetFixtureRuntime --cooked-root=build-linux/fixture-package/content --api=vulkan --play
```

### Legacy Dear ImGui editor

Use the legacy build for existing capture tools and project packages that
depend on the original shell. It uses its own vcpkg installation under
`build-presentation`.

```powershell
cmake --preset vs2026-legacy
cmake --build --preset legacy-editor
.\build-presentation\RelWithDebInfo\PhlosionEditor.exe --project=D:\Projects\YourGame\phlosion.project.json
```

Run without `--project` to open the original project browser. To enable the
legacy host with a custom configure command, pass `-DPHLOSION_BUILD_EDITOR=ON`.
When embedding the engine, the parent project selects the ImGui dependency.
Use `--hidden`, `--frames=<count>`, and `--state-directory=<temporary-directory>`
for isolated legacy automation. [Editor performance](EDITOR_PERFORMANCE.md)

## Exploration integration

The game-owned [exploration preview](EXPLORATION_FIXTURE.md) composes collision,
character movement, sensor events, actions, and camera framing with an editor
Game plugin. Build and qualify it from PokemonCyberpunk. This engine retains the
source-neutral APIs and SDL extension contract tests.

## Consume the engine

The supported integration is a CMake source checkout. There is no installed
`PhlosionConfig.cmake` package yet. After creating a game target, use:

```cmake
add_subdirectory("${PHLOSION_ENGINE_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/phlosion-engine")
target_link_libraries(MyGame PRIVATE Phlosion::Engine)
```

Supply `-DPHLOSION_ENGINE_SOURCE_DIR=<engine-checkout>` when configuring the
game, and make its dependencies available through the same vcpkg/toolchain setup.
Consumers should pin the engine revision they qualify.

| Target | Role |
| --- | --- |
| `Phlosion::Engine` | Core, platform and rendering aggregate |
| `Phlosion::Core` | ECS, events and cooked-resource/scene primitives |
| `Phlosion::Collision` | Opt-in [static queries](COLLISION_WORLD.md), [kinematic characters](CHARACTER_CONTROLLER.md) and [sensor trigger samples](CHARACTER_TRIGGERS.md); independent of Core, rendering and the Engine aggregate |
| `Phlosion::Input` | SDL-free [named actions](INPUT_ACTIONS.md), rebinding, controller snapshots and frame edges |
| `Phlosion::Camera` | Opt-in CPU [exploration rig](EXPLORATION_CAMERA.md), relative movement and collision-aware distance; links Collision, not Render or Platform |
| `Phlosion::Platform` | SDL window/key mapping and the opt-in action/controller adapter |
| `Phlosion::Render` | Native rendering, models, animation, resources and common UI |
| `Phlosion::Runtime` | Application lifecycle; includes the Engine aggregate |
| `Phlosion::EditorCore` | Descriptor, plugin ABI, preview routing and reload contracts |
| `Phlosion::Editor` | Legacy Dear ImGui shell, available with `PHLOSION_BUILD_EDITOR=ON` |
| `Phlosion::VfxPreview` | Generic preview host; effect implementations remain external |

Projects implement the [editor extension boundary](EDITOR_PROJECT_EXTENSIONS.md)
and can select [world material profiles](MATERIAL_PROFILES.md). Rebuild generated
project artifacts when the corresponding ABI or material interface changes.

## Verify a change

To reproduce the Qt CI checks locally, build and run the CPU contracts. These
include starting a relocated Qt install with the staged Windows platform plugin
and cooking its bundled sample. The native checks also start the relocated
standalone runtime with that cooked sample on both renderers.

```powershell
cmake --preset vs2026-qt-contracts -DQt6_ROOT=C:/Qt/6.8.3/msvc2022_64 -DPHLOSION_WARNINGS_AS_ERRORS=ON
cmake --build --preset qt-contracts
ctest --preset qt-contracts
```

On a Windows workstation with D3D12 and Vulkan, use the Qt verification presets
to build and run the editor, its plugin and input contracts, and native
viewport, gameplay reload, standalone launch, and staging tests.

```powershell
cmake --preset vs2026-qt-checks -DQt6_ROOT=C:/Qt/6.8.3/msvc2022_64
cmake --build --preset qt-checks
ctest --preset qt-checks
```

```powershell
cmake --build --preset debug
ctest --preset debug
```

Read [verification](VERIFICATION.md) before claiming renderer or editor parity.
The CPU contracts run without private assets or a GPU context; their result
does not substitute for native visual qualification.
