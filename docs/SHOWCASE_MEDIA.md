# Showcase media

## Qt editor gallery

The [README gallery](../README.md#editor-preview) shows seven unmodified captures of
the Phlosion Qt editor on Windows with Direct3D 12, taken on 14 December 2026.
Each image links to the original window capture at full resolution. The scenes
and their assets come from the game projects. The [public sample](SAMPLE_WALKTHROUGH.md)
uses its own content.

| Capture | Project and setup |
| --- | --- |
| [Scene editing](assets/readme/qt-outskirt-stand.png) | Pokémon Cyberpunk at dusk. The Outliner selects Stand Front Door and the Content Browser shows the door mesh. |
| [Play in the editor](assets/readme/qt-autochess-board.png) | Pokémon Autochess, Route 1, Flat Dirt Experiment. A six-on-six Crowded Battle is paused. The game camera was raised for this view in an isolated copy. The default camera is unchanged. |
| [Foliage tools](assets/readme/qt-foliage.png) | Pokémon Cyberpunk, Outskirt Stand. The brush is ready to paint Desert Scrub and Desert Stone. The existing scene vegetation is separate from the brush counts. |
| [Battle effects](assets/readme/qt-bite-vfx.png) | Pokémon Cyberpunk, Battle VFX library. The Bite damage preview is set to 0.53 seconds. |
| [Character animation](assets/readme/qt-character-preview.png) | Pokémon Cyberpunk previews a Charizard character from the shared Autochess library. |
| [Interior lighting](assets/readme/qt-interior-lighting.png) | Pokémon Cyberpunk, Outskirt Stand bar. The Inspector shows editable spotlight properties for Bar pendant light 3. |
| [Outdoor lighting](assets/readme/qt-fuel-station-lighting.png) | Pokémon Cyberpunk, fuel station in light rain. The Inspector reads the Canopy Blue Front area light from the station profile. |

The screenshots document editor workflows. Recreating these views requires
the corresponding game projects, plugins and content. For timing comparisons,
use the [performance guide](EDITOR_PERFORMANCE.md) and [verification procedure](VERIFICATION.md).

## Current illustrations and captures

The [placement diagram](assets/readme/placement-review.svg) is an original
schematic of the mesh query. Its bars use linear lengths for the three
[median CPU measurements](engineering/placement.md#measure-the-computation-and-the-interaction-separately).
It illustrates the problem without embedding the game mesh.

The [public sample image](assets/readme/public-fixture-qt.png) is an unchanged
1256 × 789 Qt editor capture from 2 December 2026. It shows the Windows D3D12
Public Asset Fixture in Marker Playback with the Performance dock visible.
The original file is `build/qt-ci-evidence/two-worker-performance-dock-d3d12.png`,
SHA-256 `408c140ad392424397103deb088d5364a0575a09c00e5ac537e715e868450e89`.
Use the [walkthrough](SAMPLE_WALKTHROUGH.md) to open the same public project.
Its counters illustrate the dock for this small test scene.

## Brand assets

The README uses the existing [Phlosion](https://phlosion.com/) identity.
`docs/assets/readme/phlosion-lockup-blue.png` and `phlosion-lockup-cream.png`
are unchanged copies of the website's light/dark horizontal lockups:

- [Blue lockup](https://phlosion.com/brand/phlosion-lockup-horizontal-blue.png)
- [Cream lockup](https://phlosion.com/brand/phlosion-lockup-horizontal-cream.png)

Keep their colors, transparency and aspect ratio. The README `<picture>` selects
the cream wordmark for dark mode and blue for light mode. The README
typesets the engine name separately from the shared brand.

The Windows project picker uses an unchanged copy of the site's
`public/brand/phlosion-lockup-horizontal-cream.png` under `tools/branding/`.
Its `phlosion-mark.ico` window and shortcut icon is a 256-pixel format conversion
of the site's `public/brand/phlosion-mark.png`. The picker follows the site's
dark palette (`#050b13`, `#0b1826`, cream `#f7efd9`, orange `#ff5a00`). These
brand assets have the same ownership exception as the README lockups.

The legacy Dear ImGui editor uses resized copies of the same website assets in
`src/engine/editor/branding/`: the cream horizontal lockup is 300 x 115 for the
project browser and menu-bar mark, and the mark is 64 x 64 for the SDL window
icon. The Windows executable embeds `tools/branding/phlosion-mark.ico` for
Explorer and taskbar display. CMake copies the PNGs beside the editor executable
at build time. Its shared skin uses the site's navy, cream, and orange
palette; the project browser's Open Project action uses `#ff5a00`.

## Historical editor captures

The 2026-09-23 native editor branding check covered the project browser and the
PokemonCyberpunk Outskirt battle workspace at matching frames on all three
renderers:

| Case | OpenGL | Vulkan | Direct3D 12 | Expected content |
| --- | --- | --- | --- | --- |
| Project browser | Pass | Pass | Pass | Site lockup, navy surfaces, orange Open Project button, native backend |
| Outskirt workspace | Pass | Pass | Pass | Menu-bar mark, navy docked UI, battle HUD and VFX adapter |

Local captures and the expected-content/image check are under
`artifacts/editor-brand/`; the game workspace captures and handshakes are under
PokemonCyberpunk's `artifacts/editor-setup/`. Excluding the renderer-name text
and game viewport, the shared UI pixels matched exactly across the three APIs.
The game viewport's OpenGL/Vulkan and OpenGL/D3D12 mean absolute errors were
0.7080 and 0.8449, respectively, unchanged from the pre-branding captures.
UI focus/text and engine contract tests passed. These local captures do not
replace interaction checks in a visible editor window.

[The previous README image](assets/readme/editor-project-preview.png) is an unchanged 1440 x 900 Direct3D 12 editor
capture from 2026-09-19. It shows the engine hosting Pokemon Autochess's
Flat Dirt Experiment and `Crowded Battle` setup while stopped in Game view.
Character inking and the game's performance diagnostics are disabled.

The source is the game-owned `flat-unit-setup` editor qualification case:
`debug/reviewer-cleanup/editor-hud/flat-unit-setup/d3d12/capture.png`.
Its matrix passed expected-content and image checks on OpenGL, Vulkan and
Direct3D 12. The local game/engine pair used engine revision `4e555f2` and the
game HUD change subsequently published in `665a923d`.

To reproduce with the private game content restored and a compatible Release
editor/plugin pair, run from the PokemonAutochess checkout:

```powershell
$env:PAC_SHOW_PERF_OVERLAY = '0'
$env:PAC_VIDEO_CHARACTER_INKING = '0'
.\tools\housekeeping\check_editor_workflow.ps1 -Configuration Release -Cases flat-unit-setup -OutputDirectory debug/engine-showcase
```

Review the output before promoting the selected native capture. Do not paint
over UI, invent engine features in a mockup or include private asset payloads.
Pokémon Autochess supplied the artwork, gameplay and project adapters for this historical capture.

## Scope

The README badges point to the engine’s CI workflow and the
[Apache License 2.0](../LICENSE). They do not imply a stable release or
hosted GPU qualification.

The code licence excludes brand images, diagrams and editor captures. See
[NOTICE.md](../NOTICE.md). Phlosion branding and third-party artwork/trademarks retain their
respective owners’ rights. The captures grant no rights to the depicted Pokémon
assets. See [the licence scope](../README.md#licence).
