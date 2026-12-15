# Phlosion Engine roadmap

Phlosion aims to give independent developers and small teams a lightweight,
cross-platform C++ engine and a professional, local-first studio. The first
product goal is to **ship an original 3D game and then ship an update**.
The longer-term ambition includes larger worlds and high-end character
and rendering work where games need them.

Designers direct the game, compose scenes and correct assets in Qt and
specialist tools. Optional agents can propose, test and explain changes.
People approve what ships. A player needs only the runtime modules and
content the game uses. The editor, model weights and generation services
stay on the development side.

**Current priorities are the Qt editor and performance.** Use the
[Outskirt Stand interior](#next-task) from the Unreal project to find
what a designer still needs to build and revise a real space in Phlosion.
Measure how responsive the editor feels and how smoothly the game runs
as the scene fills out.

Pokémon Autochess remains a supported game as this work proceeds. The
[shared engine checks](VERIFICATION.md#checking-both-games) cover both games
so a change driven by the station can also be tested against the original
board and battle project.

This proposal reflects the evidence available on 14 December 2026.
See [current guidance](README.md#current-guidance) for supported workflows
and [product direction](PRODUCT_DIRECTION.md) for the original proposals.
The November scores were estimates. Use repeatable results and releases
to judge progress.

[Sequence](#order-of-work) · [First task](#first-task) · [Work areas](#work-areas) ·
[Character review](#character-review) · [Editor milestones](#editor-milestones) ·
[History](#what-the-history-tells-us) · [Completion checks](#how-to-finish-a-change)

## Order of work

The [product direction](PRODUCT_DIRECTION.md#4-human-authoring-workspaces)
puts visual judgment and precise editing in the designer's hands. Work on
the first two priorities together. Use the game to choose concrete tools
and representative workloads.

| When | Focus | Evidence |
| --- | --- | --- |
| Now | **Qt editor and asset workflow** | A designer can place, select, align, group and revise interior parts, adjust materials, collision, lights and cameras, undo mistakes and reopen the work in Play. Record which operations still require hand editing or scripts. |
| In parallel | **Editor and runtime performance** | Compare startup, first Play, edit latency, frame times and memory before and after each change. Check visual quality in motion, including characters and weather. |
| Extend from there | **Character and interaction tools** | Revise a rig and named clips, inspect hair and cloth, and author camera, dialogue, sound and effect timing. Test normal playback, skip and cancel. |
| Product goal | **Ship and update an independent original game** | Use pinned dependencies and a relocated build. Exercise upgrades, old saves and recovery without forking the editor. |
| Later, as needed | **Larger worlds and wider delivery** | Add travel, streaming, additional platforms and networking when a game requires them. Measure load, recovery and long sessions against a representative workload. |

**Use automation to support manual work.** Once a designer can make an
edit, test an assisted proposal through the same commands. Compare the
result, reject a stale proposal and undo an accepted one. A failed or
cancelled job should leave the scene usable.

**Defer large investments until there is a specific need.** A loose build
can ship before Vault. A stable SDK, a full visual programming language,
wholesale shader migration, ray tracing and additional targets such as
macOS, mobile and consoles each need a product case and a cost comparison.

## First task

**Passed for one opaque static prop on Windows, 12 December 2026.** A
disposable copy of Outskirt Rebuild used an original 80-triangle marker.
Two Qt placements shared one model and survived undo, redo and reopen.
A blue-to-orange texture reimport changed both instances in Scene and
Play on D3D12 and Vulkan. The relocated runtime showed the revision with
the same saved layout. Stale source, stale asset, stale placement and
missing source texture checks all preserved the last valid result.

See the [project adapter guide](DEVELOPMENT.md#place-a-cooked-static-mesh)
and the [sample walkthrough](SAMPLE_WALKTHROUGH.md).
The trial used scripted Qt actions, a fixture floor and a player. A
separate Qt contract covered the reimport dialog and refresh callback.
Animated assets and arbitrary project adapters need their own evidence.

### Repeat the prop trial

1. **Establish the baseline.** Use a disposable project copy. In the
   Cyberpunk trial, keep the Colosseum reference for comparison, the main
   station for regression checks and Rebuild for Qt experiments. Preserve
   any saved work and start from the empty grid in the copy. Record the
   initial revisions. Add a walkable surface and a player for the Play check.
2. **Import and place.** Review and publish the prop in Forge. Place it
   twice in Qt at different transforms without adding a source-specific
   entry for this prop. Undo and redo one placement. Save, reopen and
   check both instances in Scene and Game.
3. **Revise the source.** Make one obvious texture change. Reimport under
   the same asset ID. Both instances should update and retain their own
   transforms, material slot identities and references. A stale reimport
   or a missing dependency should leave the last usable revision intact.
4. **Ship the edit.** Cook the same inputs twice and compare the cooked
   payload hashes. Relocate the export and launch without access to the
   source workspace. Verify the revised texture and both transforms at
   matching views. Check that the other two locations are unchanged.

## Next task

**Make the first real aisle edit easier to finish.** A designer should be
able to find one bottle behind glass, rotate a stocked cabinet, diagnose
an obstruction and walk through the result without leaving the editor.
Use the Unreal interior to choose which controls belong on the objects.
Keep batching, collision preparation and GPU allocation internal.

The [prop trial](#first-task) covered static reimport. The
room trial in the private game
checked collision across two layouts. In the furnished station the
[doorway trial](engineering/placement.md#what-a-warning-means-in-play)
moved a cabinet with 132 attachments. It compared the warnings with
actual entry, framed both objects through the wall and reopened the
result. A cabinet that cleared the door still intersected a sign. These
were scripted tests. They leave picking, reach and ease of correction
for someone working with a mouse and keyboard to judge.

1. **Watch one person rearrange the aisle.** Use a disposable copy.
   Pick through glass, adjust one row and the cabinet lights, rotate
   the cabinet and inspect its children. Reverse a mistake, reopen and
   use Walk From Here. Count surprising selections, trips out of the
   viewport and steps that require help. Fix the first repeated obstacle
   before adding a new panel.
2. **Check the whole path.** Enter, approach the display, turn and walk
   out. Try a narrow corner and an obstructed door. Compare the actual
   movement with the solid and swing outlines. Identify which pair
   needs attention. Distinguish designed contacts such as surface decals
   from a blocked walkway. Preserve the ability to accept a deliberate
   placement.
3. **Keep changes reviewable.** Compare the same move through Qt and a
   proposed list of stable IDs and transforms. Check nested attachments
   and try a stale proposal. Include what happens after reversing a
   rotation and preparing the next proposal. This needs no inference.
4. **Measure the full loop.** Use the [performance dock](EDITOR_PERFORMANCE.md)
   to check startup, selection, save and Play. Keep
   [long intervals](agent-work/lighting-foundation/2026-12-14-frame-pacing.md)
   visible beside median GPU time. Repeat the
   [population tests](agent-work/lighting-foundation/2026-12-14-scene-scaling.md)
   when adding a different rig, independent animation or behavior.
   Check the untouched station on both renderers.

## Work areas

These eight areas group the work by the outcome a developer needs. A
single feature usually needs several of them. Use the [order of work](#order-of-work)
to choose what to build.

### Runtime and project boundaries

The [engine](ENGINE_BOUNDARIES.md) supplies platform services, lifecycle,
ECS, events, input, scripting hooks and resource lifetimes. Games supply
simulation, content, bindings and save semantics. Keep a game-free build
and public fixtures. Exercise module reload, cancellation, job scheduling,
memory limits and error recovery against real project transitions.
Use [optional packages](EDITOR_PACKAGES.md) for specialized shared tools.
The existing package UI uses the legacy host. A Qt integration needs its
own consumer and compatibility check.

#### Module boundaries and project creation

Revisit these [design ideas](PRODUCT_DIRECTION.md#repository-organization-and-project-creation)
when a shared module changes or a new game starts. The Qt editing trial
and performance work remain first in the [order of work](#order-of-work).

| When | Proposal | How to check it |
| --- | --- | --- |
| Next module review | Distinguish runtime code, editor code and standalone development tools in the source tree and CMake targets. | Build and launch a packaged sample without Qt or development tools installed. |
| Same review | Separate the headers a module exposes from its private implementation. Try one module first. | Build a small consumer using only its public headers and check [both games](VERIFICATION.md#checking-both-games). |
| Next shared editor tool | Standardize how projects declare, locate and load plugins and optional packages. | Open projects with and without the tool. Check that Qt explains a missing or incompatible version. |
| Next new project | Prototype **New Project** in Qt with a blank template and a playable example. | Create a project in an empty folder, edit a scene, reopen it, play and package it without hand-editing build files. |

### Editor and authoring

[Qt and EditorCore](EDITOR_ARCHITECTURE.md) already support project browsing,
Scene and Game views, inspectors, transforms and guarded edits. Adapters
determine which operations a project can save. Make real scenes
practical to build with prefabs, blockout, terrain, material painting,
foliage, collision, lighting, weather and spawn points. Test docking, keyboard
access, DPI, undo, reopening and recovery during that work. Give artists
direct controls for material parameters, effect timing and UI bindings.
Keep Blender and other specialist tools in the workflow for source editing.

### Assets and distribution

[Forge](DEVELOPMENT.md#import-a-static-model) reviews, cooks and reimports
supported static glTF assets. [PHRC, prefabs and scenes](PHLOSION_ASSET_ARCHITECTURE.md#implemented-subset)
have readers, dependency loading and staged activation. Extend the catalog
into a registry that can answer which scenes use an asset, what changed,
what needs recooking and whether a replacement is safe. Preserve IDs,
provenance and prior usable revisions. Prove deterministic loose builds
before testing Vault mounts against the same content.

### Rendering, worlds and performance

The [renderer records](agent-work/lighting-foundation/COMPLETE_TECHNIQUE.md)
cover materials, lights, shadows, reflections, atmospheric effects,
wet surfaces, vegetation and motion history. Run the same route by day,
at night and in rain. Measure image quality, shader preparation, frame
pacing, memory and residency.
Prioritize measured stalls, culling, detail selection and resource release.
Introduce streaming when a larger location demonstrates the need.
Keep a capable path for older GPUs. Compare new shader tools or optional
rendering paths against the [existing timings](EDITOR_PERFORMANCE.md).

### Characters, animation and cinematics

[Model loading](GLTF_SCENE_ASSETS.md), [animation state](ANIMATION_STATE_MACHINE.md)
and [character trials](CHARACTER_RENDERING_ROADMAP.md#milestones) cover
different parts of the workflow. Publish and revise one rig, its clips,
sockets, materials and detail levels. Check attachment fit, skinning,
cloth and hair under motion. Give artists tools to inspect and correct
the result. Add retargeting, constraints, morphs or compression as characters
require them. Connect poses, cameras and timed events in a scrubbable sequence.

### Playable systems and presentation

Build on [movement](EXPLORATION_FIXTURE.md), [narrative steps](NARRATIVE_SEQUENCES.md),
[cameras](BATTLE_CAMERA.md), [UI focus](UI_FOCUS_NAVIGATION.md),
[text layout](UI_TEXT_LAYOUT.md), [audio](AUDIO_MIXER.md) and [VFX](VFX.md).
A developer should be able to author an interaction with a readable prompt,
a camera cue, sound and an effect, interrupt it, and return to play.
Use that interaction to test controller and keyboard input, localization,
accessibility, audio streaming, debugging and persistence. Expand physics,
navigation and actor AI when a game needs a behavior it cannot express.

### Local agents and media tools

The [scene MCP bridge](../tools/scene_mcp/README.md) exposes inspection,
guarded edits and capture. The [studio proposal](PRODUCT_DIRECTION.md#5-local-first-ai-development-architecture)
extends this to C++ and Lua editing, builds, tests and media generation.
Use the same typed editor commands for manual and assisted work. Show the
diff, validation and capture before acceptance. Support rejection and undo.
Start with a texture candidate, then explore mesh, motion and audio providers.
Schedule local or optional LAN jobs with cancellation and viewport headroom.
Keep providers replaceable and outside the game.

### Platforms, delivery and maintenance

[Windows D3D12 and Vulkan](RENDERER_POLICY.md) are the main native comparison
paths. [Ubuntu CPU and software Vulkan checks](VERIFICATION.md#native-rendering-and-editor-changes)
cover specific workflows. Verify hardware drivers, input, installation and
recovery on Linux and Steam Deck before promising wider support. Maintain
reproducible source pins, plugin compatibility, schema upgrades, diagnostics,
dependency notices and clean-machine startup. A versioned SDK becomes
valuable once separate consumers can demonstrate a reliable upgrade path.

## Character review

The [sunset send-out review](CHARACTER_RENDERING_ROADMAP.md#moving-silhouette-and-collar-clearance)
supports keeping the current detail switch and damping. The game corrected
contact at the left temple, collar and shoulder. Repeat those checks when
the mesh, hair or costume changes.

The [crown review](CHARACTER_RENDERING_ROADMAP.md#crown-strand-during-recovery)
measured a 62% reduction in one D3D12 flash. In the
[full silhouette review](CHARACTER_RENDERING_ROADMAP.md#full-hair-silhouette-in-motion)
the count of strong single-frame dark samples fell by 3.8% on D3D12
and 2.3% on Vulkan. Keep the filter narrow. The 4K reference still
shows hair at most remaining dark samples in the crown crop.

The [frame time study](agent-work/character-rendering/2026-12-12-frame-time.md)
found that shading the character twice cost more than the triangle
count suggested. Reuse the primary opaque surface and leave the
published meshes and index order intact. The diagnostic close-up fell
from 71.81 to 26.26 ms on D3D12 and from 94.29 to 30.06 ms on Vulkan.
The normal opening improved less. Neither met the 16.67 ms target.

The [station study](agent-work/lighting-foundation/2026-12-12-station-costs.md)
isolated backdrop, sun shadow and clustered lighting costs. Visibility
and depth-only opaque shadows improved the moving field and opening.
The [interior study](agent-work/lighting-foundation/2026-12-13-interior-costs.md)
measured faster skinning, lighting and frame preparation. The D3D12
freezer view still misses its frame budget at the 95th percentile.
The wet material experiments in the game
found a median gain that did not improve slow frames. Keep the shipping
shaders. Measure backdrop overdraw and trace the slowest D3D12 CPU frames
as the game enters battle. Repeat the weather and opening checks for any
change. Skeletal reimport and costume fit across the remaining clips are
still open.

## Editor milestones

These editor milestones describe capabilities. The
[historical Cyberpunk audit](CYBERPUNK_ENGINE_READINESS.md#milestones)
used the same numbers for a different plan.

| Editor milestone | What remains |
| --- | --- |
| M0 viewer and M1 editing | Preserve inspection and reversible edits in every new workflow. |
| M2 Forge and registry | Track dependencies, validation, thumbnails, origin, affected scenes, deterministic cooks and safe reload through revisions. |
| M3 Vault | Mount a `.phv` archive and compare IDs, payload hashes and fixed editor and runtime captures with loose resources. Test damaged content. |
| M4 local agent | Run a local model out of process. Submit a typed proposal for human review. Record model, inputs, tool calls, diff, validation and undo. |
| M5 asset studio | Try a Blender or ComfyUI workflow. Retain workflow, model, prompt, seed when available, rights, input and output hashes, and acceptance history. |
| M6 generic engine | Repeat the whole workflow in an independent project using the same editor and runtime formats. Include an upgrade. |

## What the history tells us

| Period | Evidence | Implication for the plan |
| --- | --- | --- |
| July–August | Route 1, reusable prefabs and [environment authoring](ENVIRONMENT_AUTHORING.md) grew alongside work on faithful model and material playback. See `ded3833` and `99ef678`. | Keep imported sources intact. Save the designer's changes separately so a source revision can preserve the scene. |
| September | [Extraction from Autochess](EXTRACTION_STATUS.md), the [Cyberpunk exploration and encounter trials](CYBERPUNK_ENGINE_READINESS.md) and the [move back into the game](ENGINE_GAME_BOUNDARY_AUDIT.md) established the ownership split. See `5e42d01` and `6d2637d`. | Let games expose missing capabilities. Keep the reusable service and a public test in the engine. Keep the actual rules, art and adapters in the game. |
| October–November | [Lighting, weather, temporal rendering and resource lifetime](agent-work/lighting-foundation/COMPLETE_TECHNIQUE.md) expanded substantially. Renderer enrollment changed in `98f80c1`. The [studio vision](PRODUCT_DIRECTION.md#1-product-vision) was recorded in `c22de8f`. | Budget the whole scene and the time it takes to iterate. Treat expensive rendering features as choices a project can make. |
| December | Qt became the main editor. The [original Beacon Relay trial](PRODUCT_DIRECTION.md#windows-import-to-play-verification) ran an edited route in a relocated Windows build at `4900c98`. The next commit, `ad43701`, removed the sample. Shared static import and guarded reimport followed in `c8d7540` and `b63cfe9`. | A complete route has worked once with a sample-specific cooker. The open question is whether a maintained project can use the shared tools, replace content and release again. |

## How to finish a change

- **Start with a user action.** Name the project, what a person should be
  able to do, what happens today and what would count as success. Pick one
  outcome at a time. Reuse an existing tool before building a new subsystem.
- **Prove the boundary.** Keep generic tests runnable without private
  assets. Check the real adapter separately. For a visual change, compare
  expected content at matching frames in each affected editor and runtime
  view on the [enrolled APIs](VERIFICATION.md#native-rendering-and-editor-changes).
- **Measure the cost.** Record the device, resolution, quality and revision.
  Compare cold and warm startup, first Play, edit-to-preview time, cook
  time, package size, memory, VRAM and frame times at p50, p95 and p99 as applicable.
  Set budgets from representative runs before claiming an improvement.
- **Leave a usable result.** Record the tested revisions, recovery path and
  limits. Update the [guide or contract](README.md), keep dated measurements
  with the evidence and move the next unresolved decision here. Publish
  reproducible examples with original assets where possible so the public
  project also demonstrates the engineering behind the result.
