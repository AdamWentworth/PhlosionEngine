<p align="center">
  <a href="https://phlosion.com/">
    <picture>
      <source media="(prefers-color-scheme: dark)" srcset="docs/assets/readme/phlosion-lockup-cream.png">
      <img src="docs/assets/readme/phlosion-lockup-blue.png" alt="Phlosion" width="256">
    </picture>
  </a>
</p>

# Phlosion Engine

**A C++20 game engine and Qt 6 scene editor.** Edit a scene, play it inside the editor, then cook the same scene for a standalone runtime. The editor and runtime share rendering and asset code. A project plugin supplies the game.

[![Engine CI](https://github.com/AdamWentworth/PhlosionEngine/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/AdamWentworth/PhlosionEngine/actions/workflows/ci.yml)
[![Code license](https://img.shields.io/badge/Code-Apache_2.0-176271)](LICENSE)

[Run the public sample](#run-the-public-sample) · [Games](#games-built-with-phlosion) · [Engineering case studies](#engineering-case-studies) · [Source tour](#source-tour) · [Documentation](docs/README.md) · [Roadmap](docs/ROADMAP.md)

[![Illustrated placement check. Median CPU time fell from 3,264.30 to 11.11 milliseconds in a Direct3D 12 editor trial with one cabinet and 132 attachments.](docs/assets/readme/placement-review.svg)](docs/engineering/placement.md)

## Games built with Phlosion

**[Pokémon Autochess](https://github.com/AdamWentworth/PokemonAutochess)** was the first game built with Phlosion. The engine grew out of its board, battles and 3D arenas. Autochess continues to use the shared runtime, renderer and editor for a game with Lua combat rules, shops and round progression.

**Pokémon Cyberpunk** is a private project and the current focus for editor and performance work. One furnished location brings together exploration, dialogue and double battles. It also supplies the dense scenes behind the two engineering studies below.

Both games remain supported. Each owns its rules, art and project plugin. [Checking both games](docs/VERIFICATION.md#checking-both-games) is part of qualifying a shared engine update. The public sample runs independently of either game's assets.

## Engineering case studies

**[Can a stocked cabinet fit beside a swinging door?](docs/engineering/placement.md)** A placement check used to rebuild the same triangles for every obstacle. A reusable spatial index and a second filter for small parts brought the median query down to 11.11 ms on D3D12 and 11.79 ms on Vulkan. All 22 warning lists matched. The study separates the calculation from the time to interact with the results.

**[Why two matching renders were both wrong](docs/engineering/pipeline-cache.md)** A warm D3D12 pipeline cache left a stretch of ground black. Comparing two builds missed it. A second renderer, the standalone runtime and a controlled change to sampler creation order exposed the fault.

**[From an editor command to a playable scene](docs/SAMPLE_WALKTHROUGH.md)** Move a marker, undo and redo, then try to apply the same edit against stale state. Inspect the result and cook a runtime scene. Everything needed for this example is in the public source tree.

## Run the public sample

The **Public Asset Fixture** uses simple colored shapes so changes to transforms, visibility and draw order are easy to check. It needs no game checkout, private assets or account. The case studies describe larger workloads from a separate game.

For Windows x64, install the Visual Studio 2026 C++ desktop tools and Windows SDK, CMake 4.2+, Git, vcpkg and a shared Qt 6.8+ MSVC x64 kit. Set `VCPKG_ROOT` to the vcpkg checkout and adjust the Qt path below. Run these commands in PowerShell.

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

Choose **Play Game** and use Left and Right to move the marker. The [walkthrough](docs/SAMPLE_WALKTHROUGH.md) includes a terminal-only edit, expected output and packaging instructions. For a normal development build, Visual Studio 2022, Ninja or Linux, see the [build guide](docs/DEVELOPMENT.md).

## Source tour

| Question | Start in the implementation | Check the behavior |
| --- | --- | --- |
| Who can change a saved scene? | [Transform commands](src/engine/editor/EditorSceneTransforms.cpp) and [script runner](src/engine/editor/EditorSceneTransformScript.cpp) | [Scene CLI checks](tests/CheckSceneEdit.cmake) |
| How does a game plug into Qt? | [Sample plugin](examples/public_asset_fixture/FixtureEditorPlugin.cpp) and [editor interfaces](docs/EDITOR_PROJECT_EXTENSIONS.md) | [Install and relocate both components](tests/CheckQtEditorInstall.cmake) |
| How does the runtime open a package? | [Fixture session](examples/public_asset_fixture/FixtureSession.cpp) and [runtime host](examples/public_asset_fixture/FixtureRuntimeMain.cpp) | [Packaged runtime check](tests/CheckFixtureRuntimePackage.cmake) |
| How does the editor narrow a mesh query? | [Surface index](src/engine/render/gltf/GltfSurfacePaint.cpp) | [Transformed mesh tests](tests/TestStaticModelImport.cpp) |
| When can the renderer reuse GPU work? | [D3D12 pipeline preparation](src/engine/render/d3d12/D3D12PipelinePreparation.cpp) | [Shader and pipeline tests](tests/TestShaderPreparation.cpp) |

Games own their rules, content, materials and editor adapters. The engine provides reusable [input](docs/INPUT_ACTIONS.md), [collision](docs/COLLISION_WORLD.md), [character movement](docs/CHARACTER_CONTROLLER.md), [animation](docs/ANIMATION_STATE_MACHINE.md), [audio](docs/AUDIO_MIXER.md) and [effects](docs/VFX.md). See [module boundaries](docs/ENGINE_BOUNDARIES.md) and [CMake integration](docs/DEVELOPMENT.md#consume-the-engine).

## Support and verification

[Adam Wentworth](https://github.com/AdamWentworth) leads development with Codex assistance for implementation, investigation, testing and documentation.

Phlosion is in active development. Windows is the primary development platform. The active graphics backends are Direct3D 12 on Windows and Vulkan on Windows and Linux. OpenGL and the Dear ImGui editor are legacy options. See the [renderer policy](docs/RENDERER_POLICY.md).

The [CI workflow](.github/workflows/ci.yml) covers Windows and Ubuntu. Selected Linux checks use software Vulkan. Native GPU comparisons and performance measurements have [separate verification requirements](docs/VERIFICATION.md). The [documentation index](docs/README.md) distinguishes current instructions, architecture, proposals and historical results.

## Licence

Original engine code, engine-owned shaders, tests, build files and text documentation are available under the [Apache License 2.0](LICENSE). [NOTICE.md](NOTICE.md) describes the scope. Phlosion branding, showcase media and third-party assets have separate terms. See [media provenance](docs/SHOWCASE_MEDIA.md) and retain the applicable dependency notices when distributing a build.
