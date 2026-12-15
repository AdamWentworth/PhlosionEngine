# Phlosion Engine: Product Direction and Technology Evaluation Roadmap

This page preserves the November 2026 design discussion and subsequent
December checkpoints. Some early proposals, including the Qt prototype,
have since been tried or adopted. Use the [engine roadmap](ROADMAP.md)
for recommended priorities and the [documentation index](README.md) for
supported workflows.

## 1. Product vision

Build a lightweight, high-performance, cross-platform C++ game engine paired with a professional, local-first, AI-native development studio. The intended audience includes independent developers and small teams with local AI-capable machines. The long-term goal spans indie games through selected AAA-scale requirements, without copying every feature of Unreal Engine or Unity.

**AI handles repetitive implementation, testing and content generation; humans retain artistic direction, gameplay design, spatial composition, precise authoring and final quality.** The editor should prioritize visual tools for inspecting, correcting and refining outputs that current AI systems cannot reliably finish.

The engine should consist of modular runtime services and optional authoring tools, not a monolithic mandatory installation. Shipping games must not depend on the editor, local language models, generative-media runtimes, model weights or development infrastructure.

Avoid rebuilding mature GUI frameworks, physics libraries, compression algorithms, DCC tools and AI models. Phlosion's value lies in the integration, performance, usability, reliable ownership contracts and workflows it provides.

## 2. Repository baseline and illustrative maturity assessment

The public repository was reviewed at the discussion date; it was not independently compiled or benchmarked during this review. Source presence and existing tests establish specific capabilities, not universal production readiness.

Documented foundations include:

- Independently buildable C++20 engine with game-owned rules/content, CMake/vcpkg, explicit plugin contracts and optional packages.
- ECS, events, runtime lifecycle, Lua, SDL2 input/windowing and Jolt-backed collision/character primitives.
- Active Vulkan and Direct3D 12 rendering; legacy OpenGL opt-in, not a routine feature-parity requirement.
- PBR, clustered lighting, directional/local shadows, diffuse and reflection probes, screen-space/planar reflections, HDR, bloom, sky, clouds, fog, foliage, wind, rain and wet surfaces.
- Model/glTF import, skeletal animation, materials, attachments, audio, input, text/focus and VFX foundations.
- Native Dear ImGui editor with project selection, hierarchy/inspector, Scene/Game surfaces, transform tools, asset previews, gameplay reload and versioned game/editor extensions.
- PHRC and typed resources, asynchronous asset loading, dependency graphs, staged activation, and planned Forge/Vault pipeline.
- Strong automated CPU contracts, public fixtures and native visual and performance evidence. Windows is the primary desktop target. Ubuntu has CPU checks and software Vulkan evidence for the Qt editor and relocated runtime.

### Indicative maturity (subjective, not a schedule)

The discussion-level overall estimate was **32/100** (rough range 25–40), weighted toward the full AI-native and AAA-scale ambition. It is not an arithmetic mean of the rows below, a count of completed tasks, or an estimate of time remaining. It must not be presented as measured Unreal parity.

| Area | Estimated maturity /100 |
| --- | ---: |
| Core architecture | 78 |
| Modularity and separation of concerns | 75 |
| ECS and runtime systems | 65 |
| Physics and collision | 50 |
| Gameplay scripting | 45 |
| Rendering capabilities | 60 |
| Lighting and materials | 65 |
| Rendering performance and scalability | 40 |
| Animation and character systems | 50 |
| VFX | 45 |
| Audio | 30 |
| Game UI systems | 30 |
| Native editor | 40 |
| Asset pipeline | 40 |
| World building and streaming | 20 |
| Build and distribution tooling | 25 |
| Cross-platform qualification | 30 |
| Automated testing and verification | 75 |
| Multiplayer/networking | 5 |
| Integrated agentic coding | 10 |
| Agent-controlled editor operations | 10 |
| Generative asset production | 5 |
| Integrated AI orchestration | 5 |

Additional discussion estimates: core foundations 73/100, independent game prototype readiness 65/100, general-purpose AAA production readiness 18/100 and integrated AI development environment 8/100. Replace subjective estimates over time with validated milestones, measured budgets and complete game workflows. See [Verification](VERIFICATION.md), [Engine boundaries](ENGINE_BOUNDARIES.md), [Renderer policy](RENDERER_POLICY.md), [Editor architecture](EDITOR_ARCHITECTURE.md) and [Asset architecture](PHLOSION_ASSET_ARCHITECTURE.md).

## 3. Professional editor frontend

The current ImGui editor is a functional foundation, but the desired appearance is a stylized, polished professional creative application comparable in usability and presentation to Unreal or Unity. Create a distinct Phlosion design system: typography, spacing, color, icons, responsive docking, contextual inspectors, hierarchy and asset browser, project navigation and prominent native scene/game viewports.

### Framework research

Unreal Engine uses its own Slate UI framework; Unity uses UI Toolkit and its own IMGUI (not Dear ImGui). CryEngine Sandbox is a relevant example of a professional C++ engine editor built with Qt. Maya, Houdini and Nuke also offer useful references for creative-tool workflows; their existence does not by itself establish a particular Phlosion integration path.

| Candidate | Assessment |
| --- | --- |
| Customized Dear ImGui | Lowest disruption and dependency cost; can be polished substantially, but rich desktop tooling, accessibility and styling need more custom effort |
| Qt 6 Widgets | Preferred prototype: mature docking, menus, trees/tables, inspectors, model/view widgets and desktop application behavior |
| Qt Widgets + selective QML | Optional rich AI/chat and generation panels; more integration and maintenance complexity |
| Qt Quick exclusively | Highly stylable retained-mode UI; docking and native viewport integration require investigation |
| React + Tauri | Rich web tooling and styling; native renderer/window/input integration is a significant risk |
| React + Electron | Rich web tooling but less aligned with a lightweight editor; native renderer integration still required |
| RmlUi | Potential lightweight in-game UI; a full desktop editor framework would require considerable additional tooling |
| Custom Slate-like framework | Maximum control, but disproportionate work for a solo engine project |

**Qt 6 Widgets is the primary desktop editor.** Keep the legacy Dear ImGui host available while its workflows are still in use, and retain Dear ImGui as an optional runtime diagnostics layer. Add QML when a specific panel warrants it.

| Technology | Potential role |
| --- | --- |
| [Qt Widgets](https://doc.qt.io/qt-6/qtwidgets-index.html) | Native main window, docks, menus, hierarchy, inspector and model/view asset browser |
| [Qt Quick](https://doc.qt.io/qt-6/qtquick-index.html) | Optional fluid, rich AI/chat and media panels |
| [Qt Advanced Docking System](https://github.com/githubuser0xFFFF/Qt-Advanced-Docking-System) | Evaluate advanced Unreal-style docking and layout persistence |
| [QtNodes](https://github.com/paceholder/nodeeditor) | Optional node editor for materials or generative workflows |
| [QScintilla](https://www.riverbankcomputing.com/software/qscintilla/intro) or another code editor widget | Syntax highlighting and editing; integrate clangd and review license carefully |
| [QDarkStyleSheet](https://github.com/ColinDuquesnoy/QDarkStyleSheet) | Optional dark theme starting point; build Phlosion's own design identity |

Review Qt module-specific LGPL/GPL/commercial terms, redistribution obligations, linking choices and all third-party licenses for compatibility with the Apache-2.0 project. Avoid a mandatory proprietary or GPL-only dependency unless a deliberate distribution decision permits it.

### UI architecture and migration gate

```mermaid
flowchart TD
    Shell[Qt Widgets editor / legacy ImGui editor] --> Core[EditorCore: typed queries, commands, transactions, undo]
    Shell --> Views[Native Vulkan / D3D12 Scene and Game views]
    Shell --> Tools[Optional studio panels: AI, code, asset tools]
    Tools --> Core
    Core --> Engine[Phlosion Engine]
    Views --> Engine
    Engine --> Runtime[Standalone shipping game without editor dependencies]
```

The editor's document model, commands, stable object IDs, transactions and game/plugin contracts should remain toolkit-independent. The existing [editor architecture](EDITOR_ARCHITECTURE.md) treats ImGui as a replaceable presentation dependency; verify actual implementation boundaries rather than assuming every planned contract exists.

Qualify the representative Qt workspace using the hierarchy, inspector, asset library, Scene and Game viewports, play controls, and guarded editing tools. Compare behavior and timings with the legacy host where both support the workflow.

- Native Vulkan and D3D12 rendering, correct surface ownership, resize, DPI, multiple windows, focus, mouse capture and keyboard/controller input.
- Device/queue/fence synchronization, swapchain lifecycle, graphics correctness and avoidance of unnecessary texture copies or competing devices.
- Existing project plugins, command routing, selection, transaction/undo behavior and saved layouts. No Qt types in engine/game ABI.
- Windows and Linux buildability, startup time, idle memory, viewport frame latency, editor responsiveness, keyboard navigation and accessibility.
- Deployment/package size, runtime dependency footprint and license compliance.

Only select a migration after the viewport and behavioral acceptance gates pass. Do not rewrite a working editor simply to change its appearance.

### Qt editor checkpoint

Qt Widgets is the standard Windows editor build. It uses the engine's native
D3D12 and Vulkan viewports and the toolkit-independent project plugin contracts.
The editor supports Scene and Game workflows, input replay, gameplay reload,
asset inspection, and live performance recording. The desktop build stages
its Qt runtime and Vulkan shaders for local use from a separate directory.

Qt can review a Game replay through a chosen frame and save a viewport PNG.
The editor and headless comparison both measure differences in decoded pixels.
Performance recordings show comparative frame-time percentiles and stalls.
Cyberpunk's Scene-first launch schedules
battle preparation for Play. On the Windows station benchmark, the median
first Scene frame fell from about 18–19 seconds to 8.5–9.4 seconds.
[Editor performance](EDITOR_PERFORMANCE.md)

Windows CI builds the Qt editor with a pinned SDK and checks the relocated
editor and its sample cooker. The workstation verification preset covers both
renderers, project plugins, input, reload, and relocated standalone playback.
The public asset, animation, material, and glTF scene matrices use hidden Qt
viewports at fixed physical sizes. The glTF lifecycle matrix also checks
resource release. The local Windows Development build passed 872 CTest cases.
The Ubuntu 24.04 WSL build passed 81 CPU-side cases and rendered the relocated
Qt sample through standalone Cook & Play on software Vulkan.
[Development guide](DEVELOPMENT.md#verify-a-change)

Qt's gizmo, Inspector, and hidden scene scripts share the EditorCore transform
service. The public fixture verifies preview, cancel, save, undo, redo, reopen,
cook, and standalone rendering. Cyberpunk's station fixture exercises the
editing sequence on disposable layout copies on D3D12 and Vulkan.
The scene MCP check qualified a guarded Outskirt boundary preview, save,
stale-plan rejection, and reverse save on both Windows renderers and local
Ubuntu WSL software Vulkan. In each case, the saved viewport matched its
draft and the reversed viewport matched the original.
[Editor architecture](EDITOR_ARCHITECTURE.md#first-vertical-slice)
[Scene MCP bridge](../tools/scene_mcp/README.md)

The Outskirt Stand workflow now places a station marker from the Qt Asset
Browser, saves its position, and shows the result in Game. The author can
stop, make another marker edit, and play with the same prepared encounter.
The project supplies the placement rules and a standalone export under
**Play > Export Review Build…**. The export includes the saved layout, a
playable launcher, and a SHA-256 inventory. Qt remembers the last review
folder for each project. On ADAM-PC, the relocated Windows runtime rendered
the saved station, the party summary, the trainer battle, and the Bite damage
effect on D3D12 and Vulkan. Restricting native assets to the encounter's cast
and its verified textures reduced the package from 1,160 MiB to 923 MiB.
The same Qt workflow published the Linux review on Ubuntu 24.04 WSL. The
relocated runtime rendered the saved field and entered the trainer battle on
software Vulkan with the source and build folders hidden.

The terminal `PhlosionSceneEdit` tool uses the same transform and asset
catalog contracts as Qt. It can list scene objects, prepare guarded edits, and
inspect a cooked model's geometry, clips, and declared dependencies. Texture
references show their verified hash status and file details. Qt flags saved
scene changes and restores the camera and surviving selections on reload.

The optional stdio MCP bridge exposes scene and asset inspection to a local
client. A client can prepare a guarded transform or asset placement plan for
review in Qt. Transform plans can render a draft before saving and are
undoable as one edit. When the bridge enables editing, it can save a transform
plan and return a guarded reverse plan. The client can capture Scene, Asset
Preview, a registered Game scenario, or a temporary Cook & Play build. Game
captures report fixed simulation ticks and can replay keyboard input when the
project supplies the SDL input adapter. Scene captures and performance records
can share a camera pose copied from Qt.
[Scene MCP bridge](../tools/scene_mcp/README.md)

An installed Qt editor can cook the active saved scene and capture its
standalone playback on either Windows renderer. The Play toolbar can export
the cook to a new folder with a SHA-256 inventory, then verify that inventory
through the workspace or the headless command. The public fixture also has a
runtime-only Windows package. Its verification cooks two separate source
copies, compares every cooked file by SHA-256, and renders the relocated
package on D3D12 and Vulkan. The Linux runtime-only package validates both its
cooked archive and loose dependencies from its relocated install directory.
The Ubuntu workflow uses Xvfb and software Vulkan to render the runtime and
the installed Qt editor. The editor case also saves a guarded scene edit and
captures its result from the separate cooked runtime.
[Cook and run the fixture](DEVELOPMENT.md#cook-and-run-the-fixture)

The Qt host builds on Windows x64 and Linux X11. Local Ubuntu software Vulkan
checks cover hidden Scene and Game viewports, physical sizing at fractional
scale, transform editing, and cooking and capturing the active scene. The
visible Qt fixture checks the Scene size after Game closes and verifies asset
preview. The Linux host builds configured gameplay targets, restores a previous
module if prewarm fails, and builds a standalone target before launch. The
local Linux editor install bundles the configured Qt libraries
and platform plugins, with a separate component for the public sample. Linux
hardware drivers and desktop environments still need qualification. The
legacy editor build remains available for Dear ImGui packages and legacy
OpenGL capture work. Engine-only builds use the same runtime targets
independently of the editor.

## 4. Human authoring workspaces

The editor should provide configurable workspaces within a unified shell, not unrelated applications. Use manual tools for activities requiring visual judgment or precise correction, while agents handle routine implementation and repetitive content generation.

| Workspace | Human tools | Agent-assisted work |
| --- | --- | --- |
| Scene and World | Placement/gizmos, terrain/foliage painting, collision, lighting, weather, spatial composition | Layout proposals, environment population, repetitive scene setup |
| Character | Mesh/skeleton inspection, attachment fitting, skin weight and deformation correction, clipping and LOD previews | Generate meshes/textures, propose rigging or attachments, detect issues |
| Animation and Cinematics | Timelines, curves, poses, retargeting, blends, cameras, events | Generate/retarget motions, build sequence candidates |
| Materials and VFX | Parameter controls, previews, particle/effect inspection | Generate textures, implement shaders, propose effects |
| Code and Agents | Code/diff review, diagnostics, builds, debugging, tests, task history | Implement/refactor gameplay, run tests, explain changes |
| AI Studio | Model/workflow selection, generation inputs, candidate comparison, acceptance | Image, texture, 3D, animation and audio generation |
| Performance | Frame times, memory, GPU/CPU scopes, regressions | Investigate bottlenecks and propose verified optimizations |

Character correction is particularly important: a generated cybernetic shoulder attachment is not usable until fit, skinning, deformation, clipping and animation compatibility are validated. Integrate Blender rather than recreating a full DCC. Do not build a comprehensive Blueprint-like visual programming language unless a real user workflow justifies it; agentic C++/Lua coding is the intended primary implementation path.

## 5. Local-first AI development architecture

Treat agentic coding and generative media as optional development services. Phlosion can share infrastructure with Jarvin/GroundControl-style tools rather than implement another independent model manager and scheduler. The current editor roadmap already describes an out-of-process AI boundary; extend that design.

```mermaid
flowchart TD
    Editor[Phlosion Editor] --> Agent[Optional agent service]
    Editor --> Studio[Optional generative media studio]
    Agent --> Commands[Typed editor commands / MCP adapter]
    Agent --> Code[Git worktree / LSP / build / tests]
    Studio --> Candidates[Generated candidates and provenance]
    Candidates --> Review[Human review and validation]
    Review --> Forge[Phlosion Forge]
    Commands --> Core[EditorCore transactions]
    Core --> Engine[Phlosion Engine]
    Forge --> Vault[Cooked assets / Vault]
    Vault --> Engine
```

### Agentic coding and editor interaction

- EditorCore owns stable IDs, typed queries, commands, transactions, previews, validation, undo/redo and error reporting. Humans and agents use the same operation contracts.
- Expose a narrowly scoped [MCP](https://modelcontextprotocol.io/) adapter for scene inspection, object manipulation, asset search, play controls and build/test/capture operations. MCP is a tool interface, not a complete agent runtime or a security boundary.
- Integrate [clangd](https://clangd.llvm.org/)/LSP for C++ code intelligence, optionally [Tree-sitter](https://tree-sitter.github.io/tree-sitter/) for parsing, and Git for inspectable change history. Use explicitly scoped worktrees for code edits and show diffs before acceptance.
- Build a vertical slice: agent reads the project, proposes one scene or code change, validates it, runs a build/test or visual capture, and presents an inspectable result that can be rejected or undone.
- Use provider-neutral local inference through [llama.cpp](https://github.com/ggml-org/llama.cpp), Ollama or compatible endpoints. Optional external providers may be useful, but no mandatory cloud dependency.
- Require least-privilege access, explicit approval for destructive or privileged actions, audit logs, cancellation, recoverable edits and no silent overwriting of source or assets.

### Generative media studio

Integrate model and workflow providers rather than develop foundational generative models.

| Technology / provider | Role |
| --- | --- |
| [ComfyUI](https://docs.comfy.org/) | Local image/texture and compatible media workflows |
| Blender Python | Mesh processing, rigging, asset correction and export |
| TRELLIS / Hunyuan3D or other suitable providers | Optional 3D generation; evaluate quality, licensing and hardware needs |
| MaterialX | Optional material interchange and authoring |
| ONNX Runtime | Hardware-accelerated inference for compatible models |
| Audio/animation providers | Optional generation and retargeting workflows |

Generated candidates must be distinct from accepted production assets. Retain model identity/version, workflow, prompt, seed where applicable, input/output hashes, licenses and validation results. Review before promotion into Forge. Validate topology, UVs, material channels, rig/weights, clipping, animation, collision, LODs, runtime budgets and visual consistency. Generation alone does not establish game readiness.

### Hardware-aware scheduling

Support one-machine local execution and optional LAN workers. Discover capabilities, model requirements and VRAM, schedule jobs, track progress, support cancellation and prevent model workloads from starving the viewport. Multiple GPUs do not automatically pool VRAM. Consider existing local AI services as shared providers. [Temporal](https://temporal.io/) is an optional durable execution candidate if simpler job queues cannot support long-lived, recoverable tasks; it is not a required engine dependency.

## 6. Graphics, runtime and asset technology candidates

| Technology | Priority for evaluation | Intended role / acceptance condition |
| --- | --- | --- |
| [Slang](https://shader-slang.org/) | High | Shared HLSL-like shader source, reflection, SPIR-V and DXIL. Pilot one shader family; compare parity, incremental compilation, startup and runtime cost |
| [Tracy](https://github.com/wolfpld/tracy) | High | CPU/GPU profiling, memory, jobs, frame pacing and regression analysis |
| [RenderDoc](https://renderdoc.org/) | High | Graphics frame capture and debugging; complement with native tools where necessary |
| [meshoptimizer](https://github.com/zeux/meshoptimizer) | High | Geometry optimization, simplification, LODs and compression; validate visual quality and load costs |
| [Recast & Detour](https://github.com/recastnavigation/recastnavigation) | High when needed | Navmesh generation and pathfinding for exploration/gameplay |
| [SDL3](https://libsdl.org/) | Medium | Evaluate platform/input modernization against SDL2 stability and migration cost |
| [OpenUSD](https://openusd.org/) | Medium | Optional complex source-scene interchange, not a mandatory shipping format |
| [KTX2/Basis Universal](https://www.khronos.org/ktx/) | Medium/high | Texture cooking and target compression; align with existing KTX support |
| [Animation Compression Library](https://github.com/nfrechette/acl) | Medium | Compare clip compression and sampling cost at equivalent motion fidelity |
| [MaterialX](https://materialx.org/) | Medium | Optional material interchange; do not introduce a second material system without a use case |
| [RmlUi](https://github.com/mikke89/RmlUi) | Conditional | Authored in-game interfaces, separate from the editor frontend |
| [SpacetimeDB](https://spacetimedb.com/) | Conditional | Optional online game backend adapter, especially persistent state or auto-battlers; not a core engine dependency |
| FSR / DLSS / XeSS | Conditional | Optional supported platform upscaling tiers; verify licenses, hardware and quality |

### Slang and renderer priorities

Vulkan and D3D12 are the active renderer paths. Legacy OpenGL is opt-in; do not restore a three-API feature parity burden merely for a shader language migration. Slang may reduce duplicate shader source and improve modularity, but does not automatically make shaders faster. Test a representative family for binding/reflection, compiler correctness, visual equivalence, GPU cost, cache invalidation, incremental compilation and portability.

The November 3 [shader-family report](agent-work/lighting-foundation/SHADER_FAMILIES.md) already reports a rain-fragment incremental compilation improvement from 38.522 s to 7.894 s. Preserve existing independent-family benefits. A Slang migration should be justified against that improved baseline, not a superseded monolithic implementation.

The December 2 debug overlay pilot compiled one source to DXIL and SPIR-V
with pixel-identical native captures on both Windows renderers. Its small
Vulkan stages compiled more slowly in the Slang process-launch test.
[Slang debug overlay pilot](agent-work/lighting-foundation/SLANG_DEBUG_OVERLAY.md)

The December 2 Tracy pilot captured the public asset fixture and a Cyberpunk
encounter replay on D3D12 and Vulkan. The instrumented builds reproduced
their ordinary builds' fixed-frame images. The traces distinguish renderer
startup, Game update, draw submission, and backend GPU time.
[Tracy viewport pilot](agent-work/lighting-foundation/TRACY_VIEWPORT.md)

The October 31 [workload report](agent-work/lighting-foundation/WORKLOAD_ORGANIZATION.md) documents selected optimized 1080p Medium GPU means:

| API / scene | Before (ms) | After (ms) |
| --- | ---: | ---: |
| D3D12 wet field | 16.614 | 15.780 |
| D3D12 battle | 17.076 | 16.401 |
| Vulkan wet field | 18.392 | 17.506 |
| Vulkan battle | 18.127 | 17.157 |

These are repository-reported, workload-specific mean GPU measurements, not independent validation or sustained 60 FPS proof. Host timing and tails also matter. Candidate GPU p95 was still 17.44–18.46 ms in that report. A 60 FPS target requires a frame budget of approximately 16.67 ms.

Prioritize profiling, cold/warm shader preparation, CPU/GPU submission, frame pacing, memory lifetimes, LOD, occlusion and world/asset streaming before optional ray tracing or mesh shaders. Maintain efficient non-RT paths for older GPUs. Evaluate a render graph if actual pass/resource complexity justifies it, and expand existing GPU-driven foundations through matched correctness/performance gates.

### Runtime and production foundations still to expand

- Stable SDK/API versioning, module lifecycle, jobs, memory management and broader consumer validation.
- Physics features beyond current collision/kinematic contracts as games require; navigation and AI integration.
- Animation blending, retargeting, IK/constraints, morph targets, events, compression and authoring as actual characters require.
- Audio streaming/mixing, usable game UI, save/load, debugging and packaging.
- Large-world streaming, LOD, occlusion, resource residency and large-scene stress testing.
- Optional networking and multiplayer; distinguish game state services from latency-sensitive prediction/physics and engine transport.

Do not build every listed system in advance of a consumer. Use games to establish the next missing capability.

## 7. Asset workflow: Forge and Vault

Preserve the existing [asset architecture](PHLOSION_ASSET_ARCHITECTURE.md): standard interchange/media formats where suitable, typed engine-owned runtime resources, a consistent dependency/identity model and no game-specific runtime format proliferation.

```mermaid
flowchart TD
    Source[Blender / glTF / textures / audio / generated candidates] --> Import[Importers and canonical asset representation]
    Import --> Forge[Forge: validate, optimize, compress, cook]
    Forge --> Registry[Asset registry: dependencies, versions, thumbnails, provenance]
    Registry --> Vault[Loose development assets / Vault packaging]
    Vault --> Runtime[Optimized Phlosion runtime]
```

Complete a vertical workflow: import a source asset, inspect/edit it, resolve dependencies, deterministically cook for a target, hot reload safely, package, load and reproduce the accepted visual output. Keep source data, model weights, private evidence and generated candidates out of shipping artifacts unless explicitly required and licensed. Validate asset provenance and legal redistribution rights. Use established codecs and formats rather than inventing new ones without a demonstrated need.

## 8. Cross-platform and lightweight policy

Distinguish renderer API availability from actual platform qualification.
Windows is primary. The local Ubuntu 24.04 x64 engine, Qt editor, and headless
scene tools passed 81 CPU checks, including scene and asset contracts. Start
with Windows, Linux and Steam Deck, including CI, physical input, drivers,
editor, runtime and packaging. macOS (Metal or validated portability path), Android/iOS and
consoles follow real product needs. Console SDK access, platform-holder
programs and certification are distinct from PC API compatibility.
[Ubuntu CPU contracts](DEVELOPMENT.md#ubuntu-cpu-contracts)

Use opt-in modules rather than mandatory monolithic tiers:

| Configuration concept | Content |
| --- | --- |
| Core runtime | Basic rendering, ECS, input, audio, physics and scripting appropriate to the game |
| Advanced runtime | Optional advanced lighting, animation, weather, VFX, streaming and other higher-end capabilities |
| Studio | Editor, code tools, AI agents, generation, authoring, profiling and collaboration tools |

These are packaging concepts, not rigid product editions. A game should select the modules it needs rather than inherit every feature. Shipping targets must not link or load Qt, inference workers, model weights or development tools. Enforce feature boundaries through CMake/project manifests and tests.

Measure binary/package size, idle memory, startup, cold/warm build and shader time, VRAM, frame p50/p95/p99, asset-load latency, editor responsiveness and dependency count. Establish budgets from representative games and detect regressions automatically.
[Cyberpunk Outskirt Stand viewport baseline](EDITOR_PERFORMANCE.md#cyberpunk-outskirt-stand-baseline)

## 9. Dependency-aware roadmap

The following stages provide direction, not delivery dates or automatic implementation instructions. Stages may overlap through bounded vertical slices. The immediate target is a polished, lightweight engine capable of producing a complete indie 3D game, not universal AAA parity.

| Stage | Indicative discussion target | Exit criteria |
| --- | ---: | --- |
| 1. Foundation consolidation | ~40/100 | Profile real games, define budgets, evaluate Slang and Qt on bounded prototypes, strengthen module boundaries, add Linux build/CI evidence |
| 2. Complete indie workflow | ~55/100 | Generic scene authoring/undo, asset registry and cooking, Vault packaging, navigation, save/load, gameplay debugging; complete import/edit/cook/package/play loop and ship a small original game without a game-specific engine fork |
| 3. AI-native editor | ~70/100 | Scoped agent/editor vertical slice, code review/build/test, ComfyUI and Blender integration, candidate acceptance/provenance, local scheduling and reliable undo; manual correction remains first-class |
| 4. Large-scale game support | ~85/100 | World streaming, advanced animation, scalable rendering, robust memory/jobs, large-scene benchmarks and optional online networking; expand platforms based on demand |
| 5. Production maturity | Aspirational 100/100 | Stable SDK/package, documentation, stress/recovery tests, accessibility, deployment/platform qualification and real production game evidence |

Percentages are illustrative milestones, not estimates of time or effort. Prioritize a small end-to-end AI-assisted workflow earlier if it directly advances the defining product experience. Avoid implementing an entire agent platform or generative studio before an editor command/asset acceptance contract exists.

### Suggested immediate sequence

1. Refine the Qt workspace design system and verify keyboard navigation, accessibility, and physical viewport sizing.
2. Qualify daily Qt editing and build workflows on real projects and Linux hardware, including project plugins, input, and relocated packages.
3. Expand the existing frame-time baseline to include editor startup, interaction latency, and cooked build times. Use Tracy and native graphics captures to investigate the slow paths.
4. Pilot Slang on one independent shader family without broad migration.
5. Strengthen toolkit-independent editor commands, transactions and undo.
6. Expose a minimal MCP/editor tool interface and integrate one local coding agent.
7. Connect one ComfyUI/Blender asset workflow through candidate review and Forge.
8. Complete a small playable project's import, edit, cook, package and release path.
9. Expand manual authoring and large-scale runtime capabilities in response to real games.

The [character rendering roadmap](CHARACTER_RENDERING_ROADMAP.md) uses Wes V004 to qualify production skeletal import, hair and garment rendering, and playable character fidelity.

### Windows import-to-play verification

The December 4 workflow check ran on ADAM-GPU with D3D12 and Vulkan. It
verified glTF import, an editable Qt scene, cancel and undo/redo, deterministic
cooks, and playback from a relocated Windows package with bundled runtime
libraries. The runtime rejected a damaged archive. Commit `4900c98` records
the tested source. The Windows installation and drivers were already present.

### December 4 engine follow-up

PhlosionForge and the Qt Content Browser now review static glTF and GLB
sources before publishing opaque and alpha-cutout models. Review reports
geometry, material slots, texture bindings, and hashes for the source and its
dependencies. Guarded reimport keeps the prefab and material slot IDs stable
and checks both the reviewed input and the published revision.
[Static model authoring](DEVELOPMENT.md#import-a-static-model)

The local MCP bridge can inspect actors, check mounted cooked assets, and
review model candidates from the project's workspace. Its write opt-in allows
one Inspector field edit with a checked expected value and a guarded reverse
plan. Native checks on D3D12 and Vulkan verified visible edits, stale guards,
reversal, and standalone scene cooking on the public fixture.
[Scene MCP bridge](../tools/scene_mcp/README.md)

In Qt, the Content Browser search accepts multiple words and quoted phrases.
Ctrl+F focuses search from within the browser and Down moves into the results
in either tile or list view.

Interactive Qt startup scans cooked content in the background. In five paired
runs per renderer on ADAM-GPU's RTX 2060 SUPER, a fixture catalog with 4,807
entries reached the first viewport capture in a median 0.94 seconds instead
of 1.59 seconds on D3D12, and 1.48 seconds instead of 2.22 seconds on Vulkan.
Frame p95 stayed near 17 milliseconds in the same runs. The startup recording
and comparison include first present, catalog discovery, and catalog publish
time when those measurements are available.

Vulkan now reads and writes its existing pipeline cache in one payload buffer.
In five paired launches with the same 219 MiB warm cache, median peak editor
working set fell from 1,159 MiB to 940 MiB. The baseline and post-change
reference captures matched pixel for pixel. The editor discarded a damaged
cache, rebuilt it, and accepted the replacement on the next launch. In three
concurrent runs, two editors and the packaged fixture runtime shared the cache.
Each run left a readable cache, and all viewport captures matched their
respective single-process references.

The final Windows regression suite passed all 48 checks. It covered
Content Browser keyboard navigation, Qt workspace recovery, gameplay reload, viewport capture,
installation, standalone runtime packaging, audio, input, and the engine and
asset loading contracts. An invalid authored scene now returns a load
diagnostic and the workspace can recover to its startup scene.

### Outskirt Stand on ADAM-GPU

The December 4 authoring check used an isolated copy of PokémonCyberpunk's
Outskirt Stand on Windows with an RTX 2060 SUPER. It used the existing staged
game modules, prepared scene, and two models from the shared cooked library.
The engine and Qt tools were rebuilt on the worker.

The Content Browser flags unavailable required content folders and lists raw
glTF and GLB candidates in the Asset Workspace for direct review. The station
opened with 49 layout objects. Forge reviewed a fuel-pump model
from the station's prepared GLB, imported it, and reimported it with the same
asset and material IDs. The prior version's guard rejected a repeated save.
The original and revised models rendered on both Windows backends. A separate
Forge check preserved Unicode source and sidecar names in its report.

The Qt editor applied a guarded station marker placement, rejected its stale
plan, and saved a move through undo, redo, and reopening. A relocated copy of
the existing 1,779-file review build passed inventory verification with the
saved layout and entered the trainer battle on both backends. The regular and
shiny library model previews rendered distinctly in Qt. The isolated layout
and imported model were kept outside the game checkout.

The local MCP bridge prepared a placement for the authored station. Qt rejected
it after an existing object moved and accepted a refreshed plan. The guard
compares the saved transforms and visibility as well as the existing IDs.
[Outskirt Stand on ADAM-GPU](EDITOR_PERFORMANCE.md#outskirt-stand-on-adam-gpu)

The Windows worker passed 56 selected regression checks. The relocated Qt
editor and MCP bridge also verified scene and Game capture, guarded edits
and reversal, and cooked review inventory on both Windows renderers.

The follow-up first-Play pass measured shader compilation and Game preparation
separately. Qt loads prepared D3D12 shaders from the selected project when the
working folder is elsewhere. The matching Outskirt package cut the measured
wait for the first Game frame from about 68 seconds to 16–17 seconds. The
installed shader cooker checks package coverage against captured recipes.
Qt Performance reports identify shader sources, and recording comparison
shows renderer startup and Game preparation timings.
[First-Play qualification](EDITOR_PERFORMANCE.md#d3d12-shader-package-and-cold-launch)

The follow-up passed 79 selected Windows checks across the editor, runtime,
packaging, shader build, and renderer contracts. The relocated Scene bridge
also verified that shader and Game preparation timings survive performance
recording on both renderers.

### Repository organization and project creation

**Design discussion, 14 December 2026.** Unreal’s [directory structure](https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-directory-structure)
helps developers see which code ships with a game. Its [module layout](https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-modules)
also shows which interfaces other modules can use. Phlosion groups code by
feature under `src/engine/` and already separates several responsibilities
through [CMake targets](DEVELOPMENT.md#consume-the-engine).

Keep the feature folders easy to find. Where ownership is unclear, try
grouping runtime, editor and standalone tool code by who needs it. Pilot
public and private headers in one module so a game can use its interface
without depending on implementation details. Expand the pattern only if
it makes dependencies easier to understand and enforce.

For someone starting a game, the goal is to choose **New Project** in Qt,
pick a blank or playable template and reach Play without copying another
game’s configuration. Templates could build on the [public sample](SAMPLE_WALKTHROUGH.md).
Give [game plugins](EDITOR_PROJECT_EXTENSIONS.md) and [optional editor packages](EDITOR_PACKAGES.md)
consistent setup and compatibility checks while keeping game rules in the
project and reusable tools separately selectable.

The [working roadmap](ROADMAP.md#module-boundaries-and-project-creation)
lists when to try each proposal and how to judge the result.

## 10. Feasibility and portfolio value

A capable independent engine, polished editor for Phlosion games, cross-platform indie workflow and AI-native authoring are realistic directions with existing technology integrations. AA/AAA-scale production is substantially more ambitious: visual fidelity in a single scene is not equivalent to world scale, asset volume, animation complexity, reliability, memory budgets, team collaboration, platform certification and years of production validation.

A successful solo engine does not need to rival Unreal or Unity across every category. It should excel at its chosen workflows, remain modular and enable finished games. For portfolio purposes, measured improvements in renderer performance, shader iteration, native editor integration, automated verification and reproducible local agent/media workflows are more compelling than accumulating features or listing fashionable dependencies.

## Related repository documents

- [Engine boundaries](ENGINE_BOUNDARIES.md) and [extraction status](EXTRACTION_STATUS.md)
- [Editor architecture](EDITOR_ARCHITECTURE.md), [M0–M6 milestones](ROADMAP.md#editor-milestones), [extensions](EDITOR_PROJECT_EXTENSIONS.md) and [packages](EDITOR_PACKAGES.md)
- [Editor performance](EDITOR_PERFORMANCE.md)
- [Asset architecture](PHLOSION_ASSET_ARCHITECTURE.md) and [environment authoring](ENVIRONMENT_AUTHORING.md)
- [Cyberpunk engine readiness audit](CYBERPUNK_ENGINE_READINESS.md)
- [Renderer policy](RENDERER_POLICY.md) and [verification](VERIFICATION.md)

This is a discussion record. It does not supersede existing implementation plans, create an obligation to adopt any dependency or authorize agents to make implementation changes without an explicit task.
