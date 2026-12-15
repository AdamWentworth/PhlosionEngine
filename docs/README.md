# Phlosion Engine documentation

Use [current guidance](#current-guidance) to run the engine, [architecture](#architecture)
to change it, [future plans](#future-plans) to see what is proposed, and
[historical evidence](#historical-evidence) to check what a particular run proved.
The [project overview](../README.md) covers scope, licensing and the public showcase.

## Engineering case studies

- [One Engine, Two Graphics APIs](engineering/graphics-apis.md) compares the cost and consistency of drawing the same scene on Vulkan and Direct3D 12.
- [Real-Time Lighting on Consumer Hardware](engineering/real-time-lighting.md) follows the light from a fixture to a surface and measures the cost of shadows and indoor lighting.
- [From Game to Game Engine](engineering/game-engine.md) traces the move from one game to a shared runtime and Qt editor.

## Walkthrough and technical investigations

- [Move a marker and cook the result](SAMPLE_WALKTHROUGH.md) using the public editor, CLI and standalone sample.
- [Profile a character close-up](engineering/character-rendering.md) and compare the cost of simplifying a mesh with shading it once.
- [Trace the Play button](engineering/game-preview.md) from a paused Autochess battle to a change of world in Cyberpunk.
- [Inspect a placement query](engineering/placement.md) from the first bounds check through a door obstruction in Play.
- [Diagnose a D3D12 cache defect](engineering/pipeline-cache.md) that survived a same-renderer comparison.

The case studies link to engine source and tests you can run without either game.
Reproducing the recorded game measurements requires the corresponding scenes
and assets. The [exploration guide](EXPLORATION_FIXTURE.md) explains which
checks need a game project.

## Current guidance

| Task | Start here |
| --- | --- |
| Set up a checkout | [Requirements](DEVELOPMENT.md#requirements) · [Presets](DEVELOPMENT.md#build-configurations) · [Ubuntu](DEVELOPMENT.md#ubuntu-cpu-contracts) · [Consume the engine](DEVELOPMENT.md#consume-the-engine) |
| Open and edit a project | [Qt editor](DEVELOPMENT.md#qt-widgets-editor) · [Scene automation](../tools/scene_mcp/README.md) · [Landscape editing](EDITOR_ARCHITECTURE.md#landscape-plans-and-palettes) |
| Import, check and play | [Static models](DEVELOPMENT.md#import-a-static-model) · [Validate assets](DEVELOPMENT.md#validate-cooked-assets) · [Cook and run the public fixture](DEVELOPMENT.md#cook-and-run-the-fixture) |
| Choose a backend | [Renderer enrollment](RENDERER_POLICY.md) defines platform support, project selection and fallback |
| Measure or verify a change | [Performance tools](EDITOR_PERFORMANCE.md) · [Local commands](DEVELOPMENT.md#verify-a-change) · [CI and acceptance criteria](VERIFICATION.md) |
| Work on a game | [Ownership boundaries](ENGINE_BOUNDARIES.md) · [Exploration integration](EXPLORATION_FIXTURE.md) · [Project extensions](EDITOR_PROJECT_EXTENSIONS.md) |

Check the project's `phlosion.project.json` before selecting a renderer.
The active engine backends are Vulkan and Windows D3D12. OpenGL requires a
separate legacy build and project enrollment. For a game launch, use that
game's setup guide for its content, libraries and saved scenes.

## Architecture

These pages explain the responsibilities and limits of implemented interfaces.
Start with the subsystem that owns the change.

| Subsystem | Contracts and reference |
| --- | --- |
| Editor | [Host and transactions](EDITOR_ARCHITECTURE.md) · [Project plugin](EDITOR_PROJECT_EXTENSIONS.md) · [Optional packages](EDITOR_PACKAGES.md) · [Environment authoring](ENVIRONMENT_AUTHORING.md) |
| Assets | [Implemented formats](PHLOSION_ASSET_ARCHITECTURE.md#implemented-subset) · [Async reads](ASYNC_ASSET_LOADING.md) · [Dependencies](ASSET_DEPENDENCY_LOADING.md) · [Archive activation](ARCHIVE_ACTIVATION.md) · [Static meshes](MESH_ASSETS.md) |
| Models and scenes | [Models](MODELS.md) · [glTF data](GLTF_SCENE_ASSETS.md) · [Scene sessions](GLTF_SCENE_SESSIONS.md) · [World resource lifetimes](WORLD_RESOURCE_SCOPES.md) |
| Animation | [Blending](ANIMATION_BLEND.md) · [State machine](ANIMATION_STATE_MACHINE.md) · [Skinned character review](CHARACTER_RENDERING_ROADMAP.md) |
| Movement | [Input actions](INPUT_ACTIONS.md) · [Static collision](COLLISION_WORLD.md) · [Character controller](CHARACTER_CONTROLLER.md) · [Triggers](CHARACTER_TRIGGERS.md) |
| Cameras and presentation | [Exploration](EXPLORATION_CAMERA.md) · [Battle framing](BATTLE_CAMERA.md) · [Screen feedback](SCREEN_FEEDBACK.md) · [Pixel presentation](PIXEL_PRESENTATION.md) |
| Rendering | [Material profiles](MATERIAL_PROFILES.md) · [Fragment provenance](MATERIAL_FRAGMENT_PROVENANCE.md) · [Rectangular lights](RECT_LIGHTS.md) |
| Effects and audio | [VFX ownership](VFX.md) · [Effect host](VFX_EFFECT_HOST.md) · [Audio mixer](AUDIO_MIXER.md) |
| User interface and story | [Focus and navigation](UI_FOCUS_NAVIGATION.md) · [Text layout](UI_TEXT_LAYOUT.md) · [Narrative sequences](NARRATIVE_SEQUENCES.md) |

## Future plans

The [engine roadmap](ROADMAP.md) groups the [work areas](ROADMAP.md#work-areas)
and recommends an [order of work](ROADMAP.md#order-of-work). The
[first task](ROADMAP.md#first-task) follows a prop from import through a
source revision to a playable export. See the [editor milestones](ROADMAP.md#editor-milestones)
to map the earlier M0–M6 plan to these goals.

Use [product direction](PRODUCT_DIRECTION.md) for longer-term options,
the [asset design](PHLOSION_ASSET_ARCHITECTURE.md#decision) for resource and packaging
proposals, and the [character milestones](CHARACTER_RENDERING_ROADMAP.md#milestones)
for the remaining publication and performance checks. A proposal alone does
not establish a supported command, build dependency or release requirement.

## Historical evidence

The [verification history](VERIFICATION_HISTORY.md) groups past results by
milestone. The [experiment archive](agent-work/README.md) points to detailed
reports and their original limitations. Read commands, versions, test counts
and renderers in those reports in the context of the recorded revision.

| Question | Records |
| --- | --- |
| What moved out of the engine? | [Extraction](EXTRACTION_STATUS.md) · [Boundary audit](ENGINE_GAME_BOUNDARY_AUDIT.md) · [Showcase provenance](SHOWCASE_MEDIA.md) |
| What did the original game milestones cover? | [Readiness audit](CYBERPUNK_ENGINE_READINESS.md) · [M2 asset handoff](M2_ASSET_HANDOFF.md) |
| What did the import and rendering tests measure? | [glTF import](GLTF_IMPORT_VERIFICATION.md) · [Texture decoding](GLTF_TEXTURE_VERIFICATION.md) · [Materials](MATERIAL_VERIFICATION.md) · [Animation](ANIMATION_VERIFICATION.md) |
| Which fixtures established the integration? | [Public archive](PUBLIC_ASSET_FIXTURE.md) · [Integrated scene](SCENE_FIXTURE.md) · [Legacy editor](VERIFICATION_HISTORY.md#legacy-editor-host) |

When a feature ships, update its guide and contract, move the corresponding
proposal forward, and keep the dated measurements with their original scope.
