<p align="center">
  <a href="https://phlosion.com/">
    <picture>
      <source media="(prefers-color-scheme: dark)" srcset="docs/assets/readme/phlosion-lockup-cream.png">
      <source media="(prefers-color-scheme: light)" srcset="docs/assets/readme/phlosion-lockup-blue.png">
      <img src="docs/assets/readme/phlosion-lockup-blue.png" alt="Phlosion" width="640">
    </picture>
  </a>
</p>

<h1 align="center">Phlosion Engine</h1>

<p align="center">
  A modular C++20 game engine and native Qt 6 editor for 3D games.<br>
  Pokémon Autochess and Pokémon Cyberpunk share a runtime. Each game brings its own plugin to the editor.
</p>

<p align="center">
  <a href="https://isocpp.org/"><img src="https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus&amp;logoColor=white" alt="C++20"></a>
  <a href="https://wiki.libsdl.org/SDL2/FrontPage"><img src="https://img.shields.io/badge/SDL-2-1E62AD" alt="SDL2"></a>
  <a href="https://doc.qt.io/qt-6/qtwidgets-index.html"><img src="https://img.shields.io/badge/Qt_6-Widgets-238636" alt="Qt 6 Widgets"></a>
  <a href="https://www.lua.org/manual/5.4/"><img src="https://img.shields.io/badge/Lua-5.4-2C2D72?logo=lua&amp;logoColor=white" alt="Lua 5.4"></a>
  <a href="https://cmake.org/"><img src="https://img.shields.io/badge/CMake-Build-064F8C?logo=cmake&amp;logoColor=white" alt="CMake build"></a>
  <a href="https://vcpkg.io/"><img src="https://img.shields.io/badge/vcpkg-Dependencies-5C2D91" alt="vcpkg dependencies"></a>
  <br>
  <a href="https://www.vulkan.org/"><img src="https://img.shields.io/badge/Vulkan-Native-AC162C?logo=vulkan&amp;logoColor=white" alt="Native Vulkan"></a>
  <a href="https://learn.microsoft.com/en-us/windows/win32/direct3d12/direct3d-12-graphics"><img src="https://img.shields.io/badge/Direct3D-12-107C10" alt="Native Direct3D 12"></a>
</p>

<p align="center">
  <a href="https://github.com/AdamWentworth/PhlosionEngine/actions/workflows/ci.yml"><img src="https://github.com/AdamWentworth/PhlosionEngine/actions/workflows/ci.yml/badge.svg?branch=main" alt="Engine CI"></a>
  <img src="https://img.shields.io/badge/Status-In_Development-C49A47" alt="In development">
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-Apache--2.0-3DA639" alt="Apache 2.0 licence for engine code"></a>
</p>

<p align="center">
  <a href="#editor-preview">Editor Preview</a> &middot;
  <a href="#what-the-engine-provides">Features</a> &middot;
  <a href="#games-built-with-phlosion">Games</a> &middot;
  <a href="#architecture-and-ownership">Architecture</a> &middot;
  <a href="#engineering-case-studies">Case Studies</a> &middot;
  <a href="#build-and-run">Build and Run</a> &middot;
  <a href="#source-tour">Source Tour</a> &middot;
  <a href="#documentation-and-roadmap">Docs and Roadmap</a>
</p>

## Editor Preview

<a href="docs/assets/readme/qt-outskirt-stand.png"><img src="docs/assets/readme/qt-outskirt-stand.png" alt="Outskirt Stand at dusk in the Phlosion Qt editor, with the front door selected in the Outliner and its mesh in the Content Browser." width="100%"></a>

**Scene editing in Pokémon Cyberpunk.** Select the front door in the Outliner to inspect its properties and find the source mesh in the Content Browser.

<table>
  <tr>
    <td width="50%" valign="top">
      <a href="docs/assets/readme/qt-autochess-board.png"><img src="docs/assets/readme/qt-autochess-board.png" alt="A high view of both Autochess teams on the Route 1 board with Resume, Step and Stop Game controls." width="100%"></a><br>
      <strong>Play in the editor</strong><br>
      Pause a six-on-six Pokémon Autochess battle on Route 1. Use Step to advance one simulation tick at a time.
    </td>
    <td width="50%" valign="top">
      <a href="docs/assets/readme/qt-foliage.png"><img src="docs/assets/readme/qt-foliage.png" alt="Foliage Mode at the roadside with the brush palette on the left and Desert Scrub selected in the Content Browser." width="100%"></a><br>
      <strong>Foliage tools</strong><br>
      Choose Desert Scrub and Desert Stone, then set brush radius, density and scale before painting.
    </td>
  </tr>
  <tr>
    <td width="50%" valign="top">
      <a href="docs/assets/readme/qt-bite-vfx.png"><img src="docs/assets/readme/qt-bite-vfx.png" alt="Purple jaws close in the Bite preview above the Battle VFX library, with playback controls in the Inspector." width="100%"></a><br>
      <strong>Battle effects</strong><br>
      Scrub through Bite to inspect the impact. At 0.53 seconds, the Inspector reports 53 active elements.
    </td>
    <td width="50%" valign="top">
      <a href="docs/assets/readme/qt-character-preview.png"><img src="docs/assets/readme/qt-character-preview.png" alt="Charizard mid-animation in the Qt viewer, with character variants below and animation and lighting controls on the right." width="100%"></a><br>
      <strong>Character animation</strong><br>
      Preview a character from the Content Browser. Scrub the animation and check the mesh and materials under different lighting.
    </td>
  </tr>
  <tr>
    <td width="50%" valign="top">
      <a href="docs/assets/readme/qt-interior-lighting.png"><img src="docs/assets/readme/qt-interior-lighting.png" alt="Outskirt Stand bar with the third pendant spotlight selected in the Outliner and its editable settings in the Inspector." width="100%"></a><br>
      <strong>Interior lighting</strong><br>
      Select the spotlight attached to a bar pendant to adjust its intensity, color and beam angle.
    </td>
    <td width="50%" valign="top">
      <a href="docs/assets/readme/qt-fuel-station-lighting.png"><img src="docs/assets/readme/qt-fuel-station-lighting.png" alt="Pink and blue lights over the fuel pumps at night, with Canopy Blue Front selected and its rectangular emitter details visible." width="100%"></a><br>
      <strong>Outdoor lighting</strong><br>
      Inspect the dimensions, range and radiance of the canopy’s six area lights. The Inspector shows read-only values from the station profile.
    </td>
  </tr>
</table>

Select any screenshot to see the full Qt window. The games supply the artwork and scenes. [Run the public sample](#run-the-public-sample) to try the editor without either game.

## What the Engine Provides

| System | Capabilities |
| --- | --- |
| Rendering | [Direct3D 12 and Vulkan](docs/RENDERER_POLICY.md) render 3D scenes with [material profiles](docs/MATERIAL_PROFILES.md), shadows and [rectangular area lights](docs/RECT_LIGHTS.md). |
| World building | The [Qt editor](docs/EDITOR_ARCHITECTURE.md) connects selection, transforms, undo and redo across the viewport, Outliner and Inspector. Projects can expose terrain and foliage tools. |
| Asset pipeline | [Cooked assets](docs/PHLOSION_ASSET_ARCHITECTURE.md#implemented-subset) package scenes and prefabs. The runtime resolves [dependencies](docs/ASSET_DEPENDENCY_LOADING.md) and loads data asynchronously. |
| Animation and effects | [Animation state machines](docs/ANIMATION_STATE_MACHINE.md) blend poses. The [VFX runtime](docs/VFX.md) plays particle and mesh effects in previews and games. |
| Collision and movement | The optional [Jolt integration](docs/COLLISION_WORLD.md) supports static collision queries and [fixed-step character movement](docs/CHARACTER_CONTROLLER.md) over slopes and stairs. |
| Runtime services | Games can share [input actions](docs/INPUT_ACTIONS.md), [audio mixing](docs/AUDIO_MIXER.md) and [camera controls](docs/EXPLORATION_CAMERA.md). |
| Performance and testing | The [Performance panel](docs/EDITOR_PERFORMANCE.md) records frame times and compares runs. [Automated checks](docs/VERIFICATION.md) cover scene edits, asset loading and packaging. |

## Games Built with Phlosion

**[Pokémon Autochess](https://github.com/AdamWentworth/PokemonAutochess)** was the first game built with Phlosion. Its 3D arenas, board layouts and Lua combat rules helped shape the engine. Designers can load a battle scenario in the editor and step through combat one tick at a time.

**Pokémon Cyberpunk** drives current work on the editor and renderer. At Outskirt Stand, players can explore the station, talk to its occupants and enter a double battle. The same scene tests how the engine handles a furnished interior, a rain-soaked forecourt and close-ups of animated characters.

Both games remain supported. [Shared engine verification](docs/VERIFICATION.md#checking-both-games) covers the board and battle workflows alongside the station.

## Architecture and Ownership

The same Qt editor can inspect an Autochess board or a light over a bar. The engine handles selection, draws the Inspector and routes edits. Each project plugin describes the selected object, exposes its properties and decides which changes are valid.

- **The engine** owns the renderer, runtime services, asset formats, editor panels and [project plugin interfaces](docs/EDITOR_PROJECT_EXTENSIONS.md).
- **Each game** owns its rules, scenes, art, material programs and editor extensions. Its `phlosion.project.json` descriptor tells the host which content and plugin to load.

The [sample plugin](examples/public_asset_fixture/FixtureEditorPlugin.cpp) shows how a project connects to the editor. See [engine boundaries](docs/ENGINE_BOUNDARIES.md) and [CMake integration](docs/DEVELOPMENT.md#consume-the-engine) for the module and build details.

## Engineering Case Studies

### [One Engine, Two Graphics APIs](docs/engineering/graphics-apis.md)

How much work can Vulkan and Direct3D 12 share? In a 1,560-frame comparison, Direct3D 12 drew the typical frame faster, while Vulkan had fewer long gaps between frames. Both findings shaped how Phlosion measures performance.

### [Real-Time Lighting on Consumer Hardware](docs/engineering/real-time-lighting.md)

Lighting in *Cyberpunk 2077* inspired Phlosion’s approach to light fixtures and wet surfaces. In one outdoor test on a GTX 1070, a change to how solid objects cast shadows cut the time spent drawing sun shadows by 42% on Direct3D 12 and 25% on Vulkan.

### [From Game to Game Engine](docs/engineering/game-engine.md)

Phlosion began inside a single game. Today, two games and a public sample use the same Qt editor. See how a project teaches the editor what it can change, and try a scene edit that protects a designer’s work from an outdated command.

## Build and Run

The commands below use Windows x64 and Visual Studio 2026. For Visual Studio 2022, Ninja or Ubuntu, see the [build guide](docs/DEVELOPMENT.md).

### Run the Public Sample

The **Public Asset Fixture** is a small scene of colored shapes and a movable marker. All sample content is included in the repository. The [walkthrough](docs/SAMPLE_WALKTHROUGH.md) follows a scene edit through undo, redo, a rejected stale edit and packaging for the standalone runtime.

Install the C++ desktop workload and Windows SDK, CMake 4.2+, Git, vcpkg and a shared Qt 6.8+ MSVC x64 kit. Set `VCPKG_ROOT` to your vcpkg checkout and adjust the Qt path below. Run these commands in PowerShell.

```powershell
git clone https://github.com/AdamWentworth/PhlosionEngine.git
Set-Location PhlosionEngine
cmake --preset vs2026-qt-contracts -DQt6_ROOT=C:/Qt/6.8.3/msvc2022_64
cmake --build --preset qt-contracts --parallel 3
ctest --preset qt-contracts
```

Inspect the scene without a GPU context, or launch the editor with a compatible graphics driver.

```powershell
$bin = ".\build-qt-contracts\RelWithDebInfo"
$project = "$bin\PublicAssetFixture.phlosion.project.json"
& "$bin\PhlosionSceneEdit.exe" "--project=$project" --game-previews
& "$bin\qt-editor\PhlosionQtEditor.exe" "--project=$project"
```

Choose **Play Game**, click the game view and use the Left and Right arrow keys to move the marker.

## Source Tour

| Question | Start in the implementation | Check the behavior |
| --- | --- | --- |
| How does an edit detect stale scene data? | [Transform commands](src/engine/editor/EditorSceneTransforms.cpp) and [script runner](src/engine/editor/EditorSceneTransformScript.cpp) | [Scene CLI checks](tests/CheckSceneEdit.cmake) |
| How does a game plug into Qt? | [Sample plugin](examples/public_asset_fixture/FixtureEditorPlugin.cpp) and [editor interfaces](docs/EDITOR_PROJECT_EXTENSIONS.md) | [Install and relocate both components](tests/CheckQtEditorInstall.cmake) |
| How does the runtime open a package? | [Fixture session](examples/public_asset_fixture/FixtureSession.cpp) and [runtime host](examples/public_asset_fixture/FixtureRuntimeMain.cpp) | [Packaged runtime check](tests/CheckFixtureRuntimePackage.cmake) |
| How does the editor skip irrelevant triangles? | [Surface index](src/engine/render/gltf/GltfSurfacePaint.cpp) | [Transformed mesh tests](tests/TestStaticModelImport.cpp) |
| When can D3D12 reuse a cached pipeline? | [D3D12 pipeline preparation](src/engine/render/d3d12/D3D12PipelinePreparation.cpp) | [Shader and pipeline tests](tests/TestShaderPreparation.cpp) |

## Documentation and Roadmap

The [documentation index](docs/README.md) separates [current guidance](docs/README.md#current-guidance), [architecture](docs/README.md#architecture), [future plans](docs/README.md#future-plans) and [historical evidence](docs/README.md#historical-evidence).

The [roadmap](docs/ROADMAP.md) prioritizes the Qt editor and performance. The next goal is to make furnished spaces easier to build and revise while keeping the editor responsive as the scene fills up.

## Support, Verification and Licence

Phlosion is in active development. Windows is the primary development platform. Direct3D 12 runs on Windows and Vulkan runs on Windows and Linux. OpenGL and the Dear ImGui editor are [legacy options](docs/RENDERER_POLICY.md).

[Engine CI](.github/workflows/ci.yml) runs on Windows and Ubuntu. Selected Linux checks use software Vulkan. Native GPU comparisons and performance measurements have [separate verification requirements](docs/VERIFICATION.md#native-rendering-and-editor-changes).

### Licence

The [Apache License 2.0](LICENSE) covers original engine code, engine-owned shaders, tests, build files and text documentation. Phlosion branding, screenshots and third-party assets have separate terms. See [NOTICE.md](NOTICE.md) and [showcase media](docs/SHOWCASE_MEDIA.md). Retain the applicable dependency notices when distributing a build.
