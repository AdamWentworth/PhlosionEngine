# Engine verification

## Automated source and CPU checks

[Engine CI](../.github/workflows/ci.yml) runs on pushes to `main`, pull requests
and manual dispatch. Windows builds the Qt contracts and legacy editor Debug
configuration separately with Visual Studio 2026. Ubuntu 24.04 uses GCC,
Ninja, the Qt editor and scene tools. The workflow defines the exact
dependencies and filters. See [local verification](DEVELOPMENT.md#verify-a-change)
for the Qt presets and [Linux setup](DEVELOPMENT.md#ubuntu-cpu-contracts)
for the Ubuntu path.

Targets using the MSVC settings helper enable `/W4 /WX` under the warning
policy. Check actual target flags before reporting coverage. The original
M2 compiler audit found a legacy exception in `PhlosionEngineTests`.

The standalone engine checks use public fixtures. A normal CPU test build
requires no game depot. Set `PHLOSION_BUILD_GPU_TESTS=ON` to register
native graphics checks for the enabled targets. The legacy OpenGL cases
also require `PHLOSION_ENABLE_OPENGL=ON`. See [renderer enrollment](RENDERER_POLICY.md).

The following examples explain selected contracts. The enabled test list
varies with the host and build options.

| CTest entry | Coverage |
| --- | --- |
| `PhlosionCollisionContracts` | Eight standalone C++ groups against real Jolt geometry: analytic ray/capsule contacts, transformed boxes/meshes, exact overlaps, filters/metadata, ID/capacity/geometry ownership, malformed input/output preservation, configuration bounds, thread ownership and repeated authored query sequences |
| `PhlosionCharacterContracts` | Ten standalone C++ groups against real Jolt geometry: fixed-tick analog movement, gravity/landing, walls/corners/thin sweeps, slopes/ceilings, stairs/floor following/ledges, recovery/teleport, filters/support removal, identities/capacity/threads, malformed inputs/transactional bounds and repeated authored sequences |
| `PhlosionTriggerContracts` | Seven standalone real-geometry groups for discrete sensor Enter/Stay/Exit membership, precise overlap geometry, filters/metadata/order, teleport and failure preservation, removed/replaced sensors, character/world/thread ownership, capacity and repeated sequences |
| `PhlosionInputContracts` | Six SDL-free groups for named action mapping, button/axis transitions, rebinding, deadzones, controller identity/selection, focus/enable recovery, bounds and thread ownership |
| `PhlosionUiFocusContracts` | Spatial focus, disabled/dynamic items, keyboard/synthetic-controller action composition, held repeat, modal gating/rearm, activation/cancel precedence, transactional failures and thread ownership |
| `PhlosionUiTextContracts` | Strict UTF-8, transactional string-table replacement, fallback metrics, analytic wrapping/scaling, explicit line breaks, unsupported text and preserved output on failure |
| `PhlosionAudioMixerContracts` | Owned PCM clips, numeric stereo mix, buses/mute, loop/end, sample-time fades, spatial pan/attenuation, cleanup, invalid input and owner-thread rules |
| `PhlosionSdlAudioContracts` | SDL dummy-device startup/retry, null-sink progress, queue cap, exact generated-block consumption, startup/overflow/stop priming, stop/shutdown cleanup, subsystem references and owner-thread rules |
| `PhlosionSdlInputContracts` | Three real SDL virtual-device groups for mapped-controller discovery, all 15 buttons/six axes, normalization, queued taps and event/poll duplicate observations, hotplug/disconnect, window focus filtering and subsystem/handle ownership |
| `PhlosionCameraContracts` | Ten groups for exploration framing, delta/rate controls, follow/recovery damping, real sphere obstruction queries, validation/ownership, relative movement and repeated CPU input/character/camera composition |
| `PhlosionBattleCameraContracts` | CPU battle camera framing at multiple aspects, impossible-shot rejection, cuts/blends/tracking, deterministic shake, reduced motion, reset, transactions and thread ownership |
| `PhlosionSdlExtensionValid` | Plugin probe accepts a source-neutral versioned SDL callback table |
| `PhlosionSdlExtensionMalformed` | Plugin probe rejects a present truncated SDL callback table before reading callbacks |
| `PhlosionSdlExtensionAbsent` | Plugin probe accepts the existing scene plugin through the unchanged legacy contract |
| `PhlosionEngineContracts` | Thirty-four C++ contracts: material profiles, containers, typed static meshes, scenes, environment patches, asynchronous asset loading, the dependency-aware asset graph session, staged scene/prefab archive activation, public archive/render-fixture data and image guards, existing glTF scene/skeleton/clip import, material metadata, real PNG/JPEG texture decoding and role fallbacks, temporary-fixture ownership, shared LINEAR/STEP/CUBICSPLINE pose sampling, M3 crossfades/masked override layers/timed events/parameter-driven state, model-cache sampler codec/version identity, owned CPU glTF scene validation/retention and renderer preflight, archive-backed glTF worker sessions, GPU resource-scope state/accounting, animation/material/integrated-scene content and lifecycle evidence guards, descriptors, renderer preference, camera pan, plugin ABI, preview routing, reload and performance accounting |
| `PhlosionShaderPackage` | Windows PowerShell integration test for the D3D12 [package cooker](agent-work/lighting-foundation/SHADER_STARTUP.md). Checks overlapping and repeated captures, byte preservation and damaged inputs without a graphics device. |
| `PhlosionEngineSemanticBoundary` | Game names, content, and former source paths cannot return to engine source, examples, tests, tools or shaders |
| `PhlosionPackedNormalContract` | Shared packed-normal source contract |
| `PhlosionMaterialDebugViewContract` | Material debug-view source contract |
| `PhlosionReviewLightingProfileContract` | Generic review-lighting source contract |
| `PhlosionPublicAssetFixtureHarness` | CPU-only synthetic image/manifest negative tests, capture provenance and native process handling; enabled when fixture hosts and PowerShell are available |
| `PhlosionAnimationFixtureHarness` | CPU-only skeletal fixture image/provenance/transition rejection checks and process handling; enabled when animation fixture hosts and PowerShell are available |
| `PhlosionMaterialFixtureHarness` | CPU-only five-map content, fallback, evidence, numeric-boundary and run-path rejection checks; enabled when material fixture hosts and PowerShell are available |
| `PhlosionSceneFixtureHarness` | CPU-only integrated scene evidence/content rejection checks, including 29 mutations and pristine recovery; enabled when scene fixture hosts and PowerShell are available |

To exercise the legacy Windows CPU configuration locally, use a separate build directory.

```powershell
cmake --preset vs2026 -B build-legacy-check -DPHLOSION_BUILD_EDITOR=ON -DPHLOSION_BUILD_TESTS=ON -DPHLOSION_WARNINGS_AS_ERRORS=ON -DPHLOSION_BUILD_GPU_TESTS=OFF
cmake --build build-legacy-check --config Debug --parallel 4
ctest --test-dir build-legacy-check -C Debug --output-on-failure --no-tests=error
```

## Interpreting CPU results

The opt-in [collision world](COLLISION_WORLD.md) has its own executable linked
only to `Phlosion::Collision` and a 120 second CTest timeout. It runs
independently of `PhlosionEngineContracts`. Queries use real
Jolt boxes and triangle meshes without a graphics context. They do not qualify
character movement, trigger events, scene integration or visual behavior.

The [character controller](CHARACTER_CONTROLLER.md) executable links
only `Phlosion::Collision` and also has a 120 second timeout. Its ten groups
qualify the bounded static-world movement API, including 4096-character capacity,
support removal, blocked teleport and rollback preservation. They do not qualify
host scheduling, input devices, trigger events or a native walkable scene.

The [trigger sampler](CHARACTER_TRIGGERS.md) executable links only
`Phlosion::Collision` and has a 120 second timeout. It checks discrete endpoint
membership and lifecycle event state. A complete crossing between samples is
explicitly outside that behavior; no continuous sensor detection, game event
dispatch, host scheduling or native walkable-scene qualification is implied.

The [input action layer](INPUT_ACTIONS.md) has separate pure and SDL-backed
executables with 120-second timeouts. SDL tests use owned virtual controllers
without a window or graphics context. They establish the adapter's bounded
behavior, not physical-device coverage, editor capture/focus behavior or a
native walkable scene.

The [exploration camera](EXPLORATION_CAMERA.md) has a standalone CPU executable
linked to Camera and Input, without SDL or rendering. It uses real collision
geometry and kinematic characters. Mathematical 16:9/21:9 framing checks are
separate from native image qualification; final radial sphere clearance is
separate from swept camera motion or whole-frustum clearance. Host integration
still requires the native runtime/editor scene checks below.

The [runtime UI focus module](UI_FOCUS_NAVIGATION.md) has a standalone CPU
executable linked to Input, without SDL or rendering. It checks keyboard and
synthetic-controller action composition, but does not establish font coverage,
native text/layout presentation or automatic gameplay action consumption.

The [runtime UI text module](UI_TEXT_LAYOUT.md) also runs without a graphics
context. Its synthetic metrics prove text-layout and fallback-selection math,
not coverage of a real font, native glyph rasterization or cross-API images.

The [runtime audio mixer](AUDIO_MIXER.md) has a standalone CPU contract. Its
numeric samples prove mixing and lifecycle rules. The SDL adapter's dummy-driver
contract proves queuing and failure cleanup, but not physical device playback
or a game's cue bindings.

The [battle camera](BATTLE_CAMERA.md) has a standalone CPU executable linked to
Camera. It checks analytic perspective framing with independent projection,
cuts, moving-target blends, shake containment, reduced motion and transactional
failures. To verify framing in a game, check the same scene and poses in
its standalone runtime and editor preview.

The [exploration course](EXPLORATION_FIXTURE.md) and its native capture
tools moved to the game. The engine exercises SDL extension loading with
source-neutral plugins. For the original 96 captures, synthetic focus,
virtual controllers and subsequent device checks, see the
[M2 record](VERIFICATION_HISTORY.md#m2-movement-and-exploration).

The asynchronous loading contract and its retained-byte-budget limits are
described in [ASYNC_ASSET_LOADING.md](ASYNC_ASSET_LOADING.md). The loader tests
are CPU only: they coordinate a synthetic provider with condition variables and
never create a graphics context. `PhlosionEngineContracts` carries a 120 second
CTest timeout as a regression backstop so a blocked loader cannot hang the suite
unboundedly.

The dependency-aware graph session, its required-closure and hash rules, and its
accounting limits are described in
[ASSET_DEPENDENCY_LOADING.md](ASSET_DEPENDENCY_LOADING.md). That contract is also
CPU only: it drives a synthetic in-memory provider, gated reads and public PHRC
fixtures, and creates no graphics context.

The staged scene/prefab activation session, its candidate lifecycle and its
snapshot ownership rules are described in
[ARCHIVE_ACTIVATION.md](ARCHIVE_ACTIVATION.md). That contract is CPU only as
well: it composes the graph session with the existing typed archive stores,
drives a synthetic in-memory provider with gated reads, and creates no graphics
context. It makes no game, editor or renderer integration claim.

The [archive-backed glTF session](GLTF_SCENE_SESSIONS.md) builds on that contract:
provider reads and glTF/image decoding run on owned workers, with atomic scene
activation, stale-result suppression, retained snapshots and accepted-output
byte limits. CPU gates establish thread identity and cancellation/destruction
behavior. [World resource scopes](WORLD_RESOURCE_SCOPES.md) have separate CPU
state/accounting tests and native lifecycle qualification. The 20 adversarial
lifecycle evidence mutations reject leaks, wrong identities, stale release
observations and malformed numbers; they do not substitute for native runs.

The [static mesh contract](MESH_ASSETS.md) covers deterministic PHMS encoding,
literal little-endian payload bytes, strict schema/UTF-8/geometry validation,
limits, multi-submesh slot preservation and unchanged outputs on failure.
Its fixture consumer also exercises two-slot activation and preservation of
active A when candidate bindings or mesh semantics fail. These are CPU checks;
the [original fixture run](PUBLIC_ASSET_FIXTURE.md) used a single visual slot.

The [glTF import contracts](GLTF_IMPORT_VERIFICATION.md) exercise the existing
file loader, scene/skeleton/clip importer and CPU material resolver using tiny
authored public fixtures. They verify imported values and fixture ownership;
M1-H also samples imported cubic translation/rotation/scale curves. The separate
[texture contract](GLTF_TEXTURE_VERIFICATION.md) added in M1-I decodes actual
PNG/JPEG data through the existing five CPU helpers, checks sampler metadata,
and feeds real decoded alpha into the material resolver. These CPU checks do
not deform GPU vertices or qualify GPU sampling, UV binding or material
appearance. Native rendering requires separate evidence.

The [material fixture contract](MATERIAL_VERIFICATION.md) verifies five decoded
role inputs, staging ownership, scoped diagnostics and the image/handshake
guards. Its adversarial harness checks missing evidence, altered binary hashes,
path escapes, malformed or overflowing numbers, wrong maps and spatial defects
that preserve average color. These tests use synthetic images without a graphics
context. See the [material results](MATERIAL_VERIFICATION.md) for native evidence.

The [animation contracts](ANIMATION_VERIFICATION.md) exercise the shared CPU
pose evaluator, root-motion/loop policies, hierarchy transforms, scale
compensation, cubic tangent fidelity, malformed cubic channels, the production
cache sampler codec/version gate and the public rig's palette space. Synthetic image and manifest
checks validate the native capture guards without a graphics context. The
[animation verification record](ANIMATION_VERIFICATION.md) describes the native runs.

## Checking both games

The public engine checks run without a game checkout. When advancing the
engine shared by the games, use the same engine and model adapter commits
in both builds. Keep project data and private test inputs in each game.

| Project | Check with source dependencies | Check with prepared content |
| --- | --- | --- |
| [Pokémon Autochess](https://github.com/AdamWentworth/PokemonAutochess) | Match the CMake and CI pins, run the source suite and data validation, then build the editor plugin. | [Game test plan](https://github.com/AdamWentworth/PokemonAutochess/blob/master/docs/TEST_PLAN.md) for arena, combat and editor checks. |
| Pokémon Cyberpunk (private) | Configure the game with its dependency lock enforced and private tests disabled. Build the runtime and editor plugin, then run the portable suite. | Use the game's test plan for the main station, editor, field and battle checks. |

Publish the engine revision before consumers pin it on GitHub. Verify each
workflow at its actual commit. A game can compile against a local sibling
checkout even when its remote pin is stale. Source tests do not qualify
visual parity or the contents of a private depot.

## Native rendering and editor changes

[Project enrollment](RENDERER_POLICY.md) defines supported targets. OpenGL is
shelved by default. Renderer or visual editor work requires all affected surfaces
on every enrolled native API for the qualified host, including
expected-content checks at matching scene/simulation frames. Startup logs and
source contracts alone cannot prove visual correctness.

Use the consuming project's scene and material fixtures when the change affects
its rendering. Keep game content and capture harnesses in that project. The
current Autochess consumer documents its [parity contract](https://github.com/AdamWentworth/PokemonAutochess/blob/master/docs/RENDERER_PARITY_CONTRACT.md)
and [test plan](https://github.com/AdamWentworth/PokemonAutochess/blob/master/docs/TEST_PLAN.md).
Generic engine defaults also need independent coverage when changed.

- Keep resolution, simulation time, camera, content and presentation settings comparable.
- Rebuild compatible editor/project-plugin pairs when public interfaces change.
- Check models, materials, animation, scene visibility and UI, not only pixel similarity.
- Record backend, source revision and coverage limits. Do not loosen thresholds
  or silently fall back to another API to turn a failed check green.

The Ubuntu job uses Xvfb and software Vulkan for selected installed-editor,
standalone play, performance and reload checks. Full native GPU comparisons and
performance measurements still need the applicable host and hardware.

### Replay frame times

Set `PHLOSION_RENDER_PROFILE_PATH` to a fresh JSON path for each run.
Capture images and poses in a separate run. To measure frame serials
61 through 330 with the field visible, use the
[profile summary](../tools/render/summarize_frame_profile.py) from the
engine root.

```powershell
python tools/render/summarize_frame_profile.py profile.json --require-view field-view --warmup 60 --samples 270 --output summary.json --csv phases.csv
```

`--require-view` rejects gaps, missing views and lost spans in the
requested interval. Use `battle-view` for a battle replay. To measure
only active frames without fixing their serials, `--view` filters
before warmup and can return fewer samples. Parent phases include
their children. Keep CPU wall time, setup waits, presentation and
GPU time separate when interpreting differences.

For frame pacing, set `PHLOSION_RENDER_PROFILE_TOTALS_ONLY=1` and omit
the view options. Check the same serials in a detailed capture for costs
by phase. Leave quality, presentation, frame buffering and replay inputs
unchanged. Compare several alternating runs on one machine.

| Measurement in milliseconds | What it covers |
| --- | --- |
| `cpu_frame_ms` | Time inside the renderer between frame entry and CPU finish |
| `cpu_interval_ms` | Time between CPU finishes, including work between renderer calls |
| `gpu_ms` | Work and gaps between the GPU timestamps for one frame |
| `gpu_interval_ms` | Time between consecutive GPU end timestamps, including gaps between frames |
| `begin_setup_wait_ms` | Setup through the start of profiling, including waits. Recorded as `begin_wait_ms` in the capture |
| `fence_wait_ms` | Time in frame or image reuse fence calls during setup, including call overhead |
| `acquire_ms` | Vulkan swapchain image acquisition calls, zero on D3D12 |
| `present_ms` | Recorded time in presentation. Vulkan can present the preceding frame during this one |

Intervals are measured independently on each clock. The first frame and
serial gaps have no interval. A reversed clock also leaves that interval
empty. The summary counts valid samples and omits fields absent from
older captures. A filtered frame retains its interval from the preceding
serial even if that serial fell outside the filter. Neither interval
measures display scanout or input latency. A faster CPU submission can
still leave the GPU finishing frames unevenly.

The [December frame pacing study](agent-work/lighting-foundation/2026-12-14-frame-pacing.md)
compares the host and GPU intervals when moving a wait and when
reordering geometry. It includes the unsuccessful trials.

For editor changes, time the first presentation in Scene, a lightweight
scenario and full Game separately. Compare identical views on the same
hardware and check startup images against the standalone renderer.
See the [startup measurements](agent-work/lighting-foundation/2026-12-14-editor-startup.md)
and [prop and resident tests](agent-work/lighting-foundation/2026-12-14-scene-scaling.md).

## Recorded evidence

See the [milestone results](VERIFICATION_HISTORY.md) and
[experiment archive](agent-work/README.md) for prior runs. For the actual
list of tests in a local configuration use `ctest --test-dir build -C RelWithDebInfo -N`.
