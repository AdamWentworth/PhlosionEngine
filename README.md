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
  A reusable C++20 game engine and native editor.<br>
  Three graphics APIs, shared runtime services, and explicit project extension boundaries.
</p>

<p align="center">
  <a href="https://isocpp.org/"><img src="https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus&amp;logoColor=white" alt="C++20"></a>
  <a href="https://wiki.libsdl.org/SDL2/FrontPage"><img src="https://img.shields.io/badge/SDL-2-1E62AD" alt="SDL2"></a>
  <a href="https://doc.qt.io/qt-6/qtwidgets-index.html"><img src="https://img.shields.io/badge/Qt_6-Widgets-238636" alt="Qt 6 Widgets"></a>
  <a href="https://www.lua.org/manual/5.4/"><img src="https://img.shields.io/badge/Lua-5.4-2C2D72?logo=lua&amp;logoColor=white" alt="Lua 5.4"></a>
  <a href="https://cmake.org/"><img src="https://img.shields.io/badge/CMake-Build-064F8C?logo=cmake&amp;logoColor=white" alt="CMake build"></a>
  <a href="https://vcpkg.io/"><img src="https://img.shields.io/badge/vcpkg-Dependencies-5C2D91" alt="vcpkg dependencies"></a>
  <br>
  <a href="https://www.opengl.org/"><img src="https://img.shields.io/badge/OpenGL-Legacy-5586A4?logo=opengl&amp;logoColor=white" alt="Legacy OpenGL"></a>
  <a href="https://www.vulkan.org/"><img src="https://img.shields.io/badge/Vulkan-Native-AC162C?logo=vulkan&amp;logoColor=white" alt="Native Vulkan"></a>
  <a href="https://learn.microsoft.com/en-us/windows/win32/direct3d12/direct3d-12-graphics"><img src="https://img.shields.io/badge/Direct3D-12-107C10" alt="Native Direct3D 12"></a>
</p>

<p align="center">
  <a href="https://github.com/AdamWentworth/PhlosionEngine/actions/workflows/ci.yml"><img src="https://github.com/AdamWentworth/PhlosionEngine/actions/workflows/ci.yml/badge.svg?branch=main" alt="Engine CI"></a>
  <img src="https://img.shields.io/badge/Status-In_Development-C49A47" alt="In development">
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-Apache--2.0-3DA639" alt="Apache 2.0 licence for engine code"></a>
</p>

<p align="center">
  <a href="https://phlosion.com/">Phlosion</a> &middot;
  <a href="docs/DEVELOPMENT.md">Build and Run</a> &middot;
  <a href="docs/ENGINE_BOUNDARIES.md">Engine Boundaries</a> &middot;
  <a href="docs/VERIFICATION.md">Verification</a> &middot;
  <a href="docs/README.md">Documentation</a> &middot;
  <a href="docs/ROADMAP.md">Roadmap</a>
</p>

Phlosion Engine is a game-engine and systems portfolio project by
[Adam Wentworth](https://github.com/AdamWentworth). It provides the reusable
platform, rendering, resource, runtime and editor infrastructure used by
[Pokemon Autochess](https://github.com/AdamWentworth/PokemonAutochess).

**This repository owns the engine.** Games supply their rules, content,
material programs and editor adapters through explicit interfaces. The engine
build and contract tests require no game checkout, private asset depot or
optional package repository.

## Editor Preview

[![Phlosion Editor hosting Pokemon Autochess, with scene and scenario catalogs, an embedded game viewport and the Inspector](docs/assets/readme/editor-project-preview.png)](docs/assets/readme/editor-project-preview.png)

*The native editor hosting Pokemon Autochess on Direct3D 12. The engine owns the
window, panels and render surfaces; the game supplies the scene catalog,
gameplay, inspectors and artwork. This is an example consumer, not bundled
engine content. [Capture provenance](docs/SHOWCASE_MEDIA.md).*

## What the Engine Provides

- **Active native renderers:** Vulkan and Direct3D 12 (plus opt-in legacy OpenGL), with shared
  presentation contracts, standard PBR, model animation, textures and particles.
- **A native editor:** Qt Widgets docking, project browsing, hierarchy and
  Inspector panels, asset previews, transform tools and embedded Scene/Game views.
- **Project extensions:** a versioned editor-plugin ABI, persistent game
  previews, gameplay reload and optional package extension points.
- **Project-owned materials:** versioned vertex/fragment profiles and validated
  parameter packing; an empty profile selects engine defaults.
- **Runtime foundations:** application lifecycle, ECS, events, SDL window/input,
  logging, camera and common text/sprite/UI primitives.
- **Input actions:** named buttons and axes, rebinding, controller deadzones and
  focus recovery, with an opt-in SDL controller adapter.
- **Exploration camera:** opt-in follow/orbit framing, camera-relative movement
  and collision-aware distance, with separate authored settings and runtime state.
- **Cooked resources:** PHRC containers and `.phlo` / `.phscene` runtime APIs,
  authored scenes and environment patches, with integrity and round-trip tests.
- **Model support:** engine-owned cooking, instances, skeletal/material/visibility
  animation, skinning, attachments and ordinary preview. Source adapters are
  optional; see [model ownership and APIs](docs/MODELS.md).

The engine API is still evolving. Windows is the primary desktop target.
Ubuntu CI covers CPU contracts and selected workflows with software Vulkan.
See [verification](docs/VERIFICATION.md#native-rendering-and-editor-changes)
for the limits of that coverage. Consumers build from a source checkout.
An installed `find_package` SDK, a prebuilt game distribution and an API
freeze remain outside the current release.

## Architecture and Ownership

| Layer | Responsibility |
| --- | --- |
| **PhlosionEngine** | Generic runtime, rendering, resources, UI, editor host and extension contracts |
| A game project | Simulation, game UI semantics, content, source-specific import/cook policy, materials and editor adapters |
| [Engine VFX](docs/VFX.md) | Engine-owned effect lifetime, batches, preview and optional VFXLibrary bridge |
| Optional editor packages | Specialized reusable tooling loaded only when a project declares it; not required to build the engine |

Board rendering, health-bar semantics, battle feeds, move-specific diagnostics
and recovered game-material evaluators belong to the game. The engine retains
generic rendering primitives and interfaces. A source-level semantic check helps
enforce that split. See [engine boundaries](docs/ENGINE_BOUNDARIES.md),
[material profiles](docs/MATERIAL_PROFILES.md) and
[extraction status](docs/EXTRACTION_STATUS.md).

## Technology Stack

| Layer | Technology | Role |
| --- | --- | --- |
| Core and runtime | C++20, GLM | Systems, math, application and rendering interfaces |
| Platform | SDL2, SDL2_ttf | Window, input and font integration |
| Graphics | OpenGL, Vulkan, Direct3D 12, GLSL, HLSL, glslang | Native backends and shader compilation |
| Editor | Qt Widgets, optional Dear ImGui legacy host | Native panels and render-surface presentation |
| Scripting integration | Lua 5.4, sol2 | Runtime bindings; gameplay scripts stay with projects |
| Resources | PHRC, fastgltf, stb, nlohmann-json | Cooked containers, model/image loading and structured data |
| Collision | Jolt Physics | Opt-in static queries, kinematic character movement and sensor trigger sampling |
| Build and verification | CMake, vcpkg, CTest, GitHub Actions | Pinned dependencies, builds and engine contracts |

Dependencies and configuration are defined by [CMake](CMakeLists.txt),
[the presets](CMakePresets.json) and [the vcpkg manifest](vcpkg.json).

## Quick Start (Windows)

Install Visual Studio 2026 Build Tools with C++ support, CMake 4.2 or newer,
and vcpkg. Set `VCPKG_ROOT` to the vcpkg checkout and install a shared Qt 6
MSVC x64 kit. The manifest supplies Vulkan
headers/loader and glslang. Running the editor also needs a working graphics driver.
Visual Studio 2022 and MSVC/Ninja alternatives are in the
[development guide](docs/DEVELOPMENT.md).

```powershell
git clone https://github.com/AdamWentworth/PhlosionEngine.git
cd PhlosionEngine
cmake --preset vs2026-qt -DQt6_ROOT=C:/Qt/6.8.3/msvc2022_64
cmake --build --preset editor
.\build\RelWithDebInfo\qt-editor\PhlosionQtEditor.exe
```

Launching without a project opens the project browser. Open a game's
`phlosion.project.json` to load its content and matching editor plugin.
The **Development** editor uses `RelWithDebInfo`: optimized code, symbols and
assertions. Project plugins must match the editor's configuration and ABI.

On the maintained Windows workstation, run `tools/Install-EditorPicker.ps1` once
to create **Phlosion Editor** shortcuts on the Desktop and Start menu. The
Qt picker discovers game projects under the sibling `Games` folder, lets
you browse for another project, and uses a game's launch script when present to
prepare its editor. Daily use needs no terminal. The game launchers remain
available for builds, diagnostics, and renderer-specific probes.

Use `tools/Install-EditorPicker.ps1 -LegacyPicker` for a separate shortcut to
the original picker. [Qt editor setup](docs/DEVELOPMENT.md#qt-widgets-editor)

## Use from a Game

With `PHLOSION_ENGINE_SOURCE_DIR` set to an engine checkout, a consumer can use:

```cmake
add_subdirectory("${PHLOSION_ENGINE_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/phlosion-engine")
target_link_libraries(MyGame PRIVATE Phlosion::Engine)
```

Link `Phlosion::Runtime` when using the engine's application host. Finer-grained
targets and project-plugin setup are described in
[development](docs/DEVELOPMENT.md#consume-the-engine) and
[editor extensions](docs/EDITOR_PROJECT_EXTENSIONS.md).

Link `Phlosion::Collision` explicitly for [static collision queries](docs/COLLISION_WORLD.md)
and [kinematic characters](docs/CHARACTER_CONTROLLER.md), including explicit
[sensor trigger sampling](docs/CHARACTER_TRIGGERS.md). It is independent of
rendering and the Engine aggregate. The opt-in [public exploration course](docs/EXPLORATION_FIXTURE.md)
shows runtime and editor Game-preview integration with public placeholder geometry.

Use [named input actions](docs/INPUT_ACTIONS.md) through `Phlosion::Input`;
`Phlosion::Platform` supplies the optional SDL adapter. Games define their own
bindings, controller selection and action-frame scheduling. Existing hosts keep
their legacy event paths until explicitly integrated.

Use [exploration camera rigs](docs/EXPLORATION_CAMERA.md) through
`Phlosion::Camera`, which depends on the CPU collision module. Projects supply
targets, camera controls and timing; the resulting pose and lens values can feed
the existing render-side `Camera3D`.

PokemonCyberpunk's [exploration preview](docs/EXPLORATION_FIXTURE.md) combines
these interfaces into a playable sample. Its runtime, editor plugin, content,
and capture tools build from the game repository.

## Verification

```powershell
cmake --build --preset debug
ctest --preset debug
```

[CI](.github/workflows/ci.yml) builds and tests on Windows and Ubuntu.
Ubuntu also exercises selected Qt paths with software Vulkan. Warning-policy coverage and its
legacy test-target exception are documented in [verification](docs/VERIFICATION.md). Tests
cover resources/scenes, material profiles, editor descriptors and ABI, preview
routing, reload, camera behavior and semantic boundaries.

Hosted CI does not establish GPU visual parity. Rendering changes still require
matching captures on the project-enrolled native APIs, meaningful content
checks, and affected editor previews on the local GPU workstation. See
[verification scope and evidence](docs/VERIFICATION.md).

## Repository Map

```text
src/engine/     Core, platform, renderers, runtime, editor, UI and resources
assets/shaders/ Engine-owned shader programs and templates
tests/         Engine contracts and source-boundary checks
docs/          Architecture, development and selected showcase media
.github/       Independent engine CI
```

Start a code review with [engine boundaries](docs/ENGINE_BOUNDARIES.md),
[the material interface](src/engine/render/WorldMaterialProfile.h),
[editor extensions](docs/EDITOR_PROJECT_EXTENSIONS.md) and
[the test entry point](tests/TestMain.cpp).
The [documentation index](docs/README.md) separates [current guidance](docs/README.md#current-guidance),
[architecture](docs/README.md#architecture), [future plans](docs/ROADMAP.md)
and [historical evidence](docs/README.md#historical-evidence).

## Licence

Original engine source, engine-owned shaders, tests, build scripts and text
documentation are licensed under the [Apache License 2.0](LICENSE).

Third-party dependencies retain their own licences and notices. The Apache 2.0
grant does not cover Phlosion branding or showcase images, including the
Pokemon artwork shown in the editor screenshot, and does not grant trademark rights.
See [showcase media](docs/SHOWCASE_MEDIA.md) for image provenance. Dependency
licence notices are supplied with their vcpkg packages under `share/<port>/copyright`;
retain the applicable notices when distributing those dependencies.
