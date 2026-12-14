# Editor performance and startup

## Qt editor

Open **View > Performance** or launch with `--stats` to see FPS, frame time,
viewport CPU, Game update CPU, GPU time, present wait, and submission counts.
FPS and frame time use the interval between presents. GPU timing appears when
the renderer returns a valid sample.

The graph runs left to right across the last 120 valid intervals.
The dashed lines mark 16.67 ms (60 fps) and 33.33 ms (30 fps). A higher
point means a slower frame. Orange dots mark intervals above 33.33 ms.
The line stops at 50 ms. Read **Worst** for the actual longest interval
and **p95** for the time that covers 95% of the displayed samples.
Use **Reset** after changing the camera to clear the live averages and
graph. A recording in progress continues uninterrupted.

For a repeatable comparison, record both views and check the slow frames
as well as the median. In the [December 13 station study](agent-work/lighting-foundation/2026-12-13-interior-costs.md),
GPU time fell in every view while some D3D12 frames became slower.
Runtime CPU frame samples and Qt present intervals measure different
parts of the frame.

The Performance dock also shows the time to the first submitted frame after
opening the project. Hover over the summary for project open, workspace setup,
renderer initialization, and Scene prewarm timings.
After a scene switch or reload, the dock shows how long the new scene took to
reach its first viewport present. Hover over that result to see scene load and
prewarm times. Bounded runs with `--metrics-output` include each presented scene
change in `capture.scene_opens`, with its one-based frame number.

After Play starts the Game preview, the Performance dock shows its latest
preparation time. Hover for initialization and scenario selection. Exports
include the scene, scenario, and both timings under `last_game_preparation`.
On D3D12, the startup and Game preparation entries also show prepared shader
hits, writable cache hits, and source compile attempts in `d3d12_shaders`.

**Record 30 Seconds** skips two seconds of warmup, then records presented
frames. Reports contain the project, scene, view, renderer, drawable size,
starting camera and layout, plus timing summaries and individual frames.
Reports save under `.phlosion/performance` in the project. Changing the viewport
context, hiding the viewport, or building gameplay cancels an in-progress
recording.

Use **Compare Performance Recordings** in the Performance dock or View menu to open a baseline and a
second recording. Choose p50, p95, p99, or the maximum to see the timing change.
Select a row to plot that timing on a shared time scale. The comparison calls
out differences in recorded scene, camera, graphics, or viewport setup. It
shows renderer initialization, Scene prewarm, and Game preparation when the
recordings include them. Game preparation labels identify the scene,
scenario, and whether the preview was initialized or reused.

For a scripted run, use `--record-performance-at=<frame>` to begin after the
specified zero-based presented frame. Set `--record-performance-seconds`,
`--record-performance-warmup-seconds`, and `--performance-output` as needed.
A bounded run fails if it reaches `--frames` before completing the recording.
Add `--exit-after-performance-recording` to close as soon as the report is
saved. The frame count then sets an upper limit. Reports include nearest-rank
p50, p95, and p99 for frame, CPU, GPU, and present timings.
Use separate output paths when also requesting `--metrics-output`.

### Cyberpunk Outskirt Stand baseline

On December 2, 2026, the `fixture/scene` Scene view and `exploration` Game
scenario were recorded on ADAM-PC with a GeForce GTX 1070. The RelWithDebInfo
editor used a hidden 1280 × 720 viewport, clear noon lighting and fixed 60 Hz
Game updates.
Audio output was disabled. Each configuration ran twice, with two seconds of
warmup and eight seconds of recording per run.

| Renderer | View | Frame p50 (ms) | Frame p95 (ms) | Frame p99 (ms) | GPU p95 (ms) |
| --- | --- | ---: | ---: | ---: | ---: |
| Direct3D 12 | Scene | 6.41–6.48 | 7.04–10.01 | 10.68–12.17 | 5.98–5.99 |
| Direct3D 12 | Game | 6.65–6.67 | 7.25–7.30 | 10.12–10.54 | 6.00 |
| Vulkan | Scene | 5.69–5.71 | 9.13–9.26 | 9.99–10.24 | 5.29–5.32 |
| Vulkan | Game | 5.79–5.82 | 9.98–10.06 | 10.54–10.58 | 5.33–5.34 |

Two later 30-second Game recordings per renderer used the same starting setup.
Frame p95 was 14.61–24.41 ms on Direct3D 12 and 10.78–12.69 ms on Vulkan.
Frame p99 was 21.53–40.15 ms on Direct3D 12 and 17.67–21.00 ms on Vulkan.
Direct3D 12 viewport CPU p95 was 13.49–18.03 ms in the 30-second recordings.

Use the same project, scene, Game scenario, viewport size, lighting, build
configuration, and recording duration when comparing a change.

Two hidden starts per renderer used the same 1280 × 720 Game settings and
Cyberpunk's local staged project. These times start inside Qt, after launcher
preparation, and end at the first submitted Game frame.

| Renderer | First frame (s) | Project opening (s) | Scene prewarm (s) |
| --- | ---: | ---: | ---: |
| Direct3D 12 | 31.40–39.02 | 22.43–27.39 | 7.31–9.48 |
| Vulkan | 22.55–26.74 | 15.54–18.97 | 6.11–6.64 |

The main project plugin's open call accounted for most of project opening.
Game preview setup itself took 0.10–0.14 ms in these runs.

### Outskirt Stand on ADAM-GPU

The December 4 Windows runs used an RTX 2060 SUPER, a warm shader cache, and
a hidden 1280 × 720 viewport on the isolated station project. The Game preview
used the exploration scenario at spawn with fixed 60 Hz simulation and audio
output disabled. Each case ran twice, with two seconds of warmup and eight
seconds of recorded presents. The Scene view and Game used the same project
layout and renderer settings.

| Renderer | View | Median first present (s) | Frame p95 range (ms) |
| --- | --- | ---: | ---: |
| Direct3D 12 | Scene | 7.44 | 10.96–11.11 |
| Direct3D 12 | Game | 17.69 | 13.66–14.66 |
| Vulkan | Scene | 6.82 | 12.41–12.58 |
| Vulkan | Game | 15.14 | 9.63–9.67 |

A same-scene reload reached its first present in 5.46 seconds on D3D12 and
4.96 seconds on Vulkan in one run each. The project plugin spent about four
seconds opening the scene. Its first-Play traces reported 4.72–4.87 seconds
constructing the encounter. Prewarm took 4.68–7.40 seconds on D3D12 and
4.38–4.49 seconds on Vulkan. Frame timings above cover the stationary starting
area.

A separate recording with the new timing field measured Game initialization
at 9.46 seconds on D3D12 and 9.11 seconds on Vulkan. Scenario selection
took under 0.01 ms in both runs.

A separate D3D12 launch started with an empty engine shader cache and left
the driver cache in place. World pipeline creation alone took 43.87 seconds.
The first Game present was at 62.25 seconds, then 15.49 seconds on
the repeat with that same cache. Each cache state was measured once.

### D3D12 shader package and cold launch

A second Windows qualification used the isolated Outskirt project at 1280 × 720
on the RTX 2060 SUPER. With empty writable application caches and the same
88-program package beside the descriptor, the old Qt editor launched from an
unrelated folder and compiled 88 HLSL programs. Its first Game frame arrived
at 68.38 seconds. The updated editor found the project package, compiled zero
programs under strict preparation, and reached the frame at 15.92 and 16.91
seconds. The driver cache stayed in place. These were one baseline and two
prepared launches.

A separate two-run-per-build comparison used the previous partial project
package from the project folder. The bounded parallel compilation of five
independent world pixel programs reduced median world pipeline time from
46.99 to 38.76 seconds and median first Game frame time from 64.88 to 56.62
seconds. All 38 newly compiled HLSL files and all four frame 30 captures
matched byte for byte or pixel for pixel, respectively. In a separate single
pair, peak editor working set was 2548 MiB before and 2561 MiB after.

The installed Windows `PhlosionShaderCook --verify <recipes> <package>` checks
that the package covers the exact captured shader recipes and reports missing
or invalid cache records. The previous Outskirt publication covered 50 of the
88 programs required for this run. The refreshed test package covered all 88.
The installed cooker reproduced the same bytecode and detected missing,
truncated and mismatched files and altered recipe identities.

Separate Qt input replays reached the trainer battle on D3D12 and Vulkan.
The game plugin spent 4.78–4.79 seconds constructing the encounter and
4.43–4.62 seconds prewarming it. Waiting for move effects took about two
seconds during construction. The opening battle draw took 3.27–3.53 seconds
within prewarm.

The final 490-frame replay reached the trainer opening on both renderers.
It requested one D3D12 program beyond the 88 captured during first Play.
The extended 89-program pack reproduced the D3D12 opening capture pixel
for pixel in strict mode with an empty writable shader cache and zero HLSL
compiles during the replay.

The Low and Ultra startup captures added two Ultra shader recipes. The expanded
91-program pack passed separate strict launches for both presets with zero
source compiles and pixel-identical captures. In two Low launches with empty
writable caches and identical shader bytecode, the first Game frame took
43.26 and 16.12 seconds, while Scene prewarm took
27.74 and 1.40 seconds, respectively. The driver cache stayed in place.

## Legacy live viewport statistics

Enable **Stats** next to Play in the viewport toolbar, or launch with `--stats`.
The top-right overlay works in Scene and Game views, including Edit/Pause.
It labels the editor build configuration and native API. FPS and Frame use
actual elapsed time, independent of `--fixed-delta` and simulation speed.
GPU time covers the complete editor frame; Game/Scene CPU covers the viewport
render callback and its layout refresh, and Sim CPU covers gameplay ticks.
Whole-frame timings also include editor UI, driver waits and presentation.
Missing GPU queries display `n/a`. Use Development (`RelWithDebInfo`) for daily
work: optimized C++, symbols, assertions and release-runtime ABI. Release remains
the shipping baseline; Debug is a diagnostic configuration. Match the editor
and project DLL configuration; the UI calls RelWithDebInfo Development.

`--metrics-output` also records viewport/simulation CPU summaries, actual viewport
dimensions, build configuration and the live stats sample. Set
`--metrics-warmup-samples=120` to discard initial samples (default 10).
Use a separate screenshot run: image readback/writes distort frame timings.
The interactive HUD uses a bounded half-second accumulator; historical frame
arrays are collected only when an automation metrics output is requested.

## Performance recordings and standalone play

**Performance > Record 30 Seconds** (also beside Stats) excludes two seconds of
warmup, records a bounded frame history, then opens a summary. Reports contain
mean, nearest-rank p95 and worst timings, valid GPU sample counts, per-frame
CPU/GPU data, project/scene/scenario/profile/API/resolution metadata, and the
starting camera and layout. Default output is `.phlosion/performance` beneath
the project. Changing the measurement context or building code cancels a run;
partial runs are discarded. Camera movement and simulation changes within a
running scenario remain part of the measured workload.

Automation uses the same recording path:
`--record-performance-at=40 --record-performance-seconds=30
--record-performance-warmup-seconds=2 --performance-output=<file.json>`.

The **Play** menu exposes the project's `play_configurations`. Optional paired
`build_directory` and `build_target` fields run an asynchronous incremental CMake
build using the editor configuration before launch; failure never launches an
old executable. Build and working directories must be portable project-relative
paths. The host serializes these builds with gameplay reload. Environment values
exactly equal to `{renderer}` resolve to the active native API. Projects determine
whether the executable opens a fresh game or a particular scenario.

A successful standalone launch pauses embedded play and minimizes the editor.
Minimized interactive editors suspend rendering and simulation to release GPU
capacity; hidden automation continues rendering normally. Restore the window to
resume editing. `--launch-play=<id> --exit-after-play-launch` exercises the same
build/launch action in automation and reports errors as failure exit codes.

## Startup and automation

Project opening and embedded game startup are separate lifecycle phases.

- `IEditorProjectRuntime::open()` mounts the editable scene.
- `prewarm()` prepares only the active Scene viewport.
- `initializeGamePreview()` is deferred until the user selects Game Preview or
  requests one on the command line.

The editor logs each project-load phase as
`[PhlosionEditor][ProjectLoad]` and the deferred gameplay cost as
`[PhlosionEditor][GamePreviewWarmup]`. Project plugins should add their own
phase logs around expensive source decoding and scene composition.

In a bounded Qt run, `--metrics-output` includes a `startup` section with
wall-clock times for project opening, workspace setup, renderer initialization,
Scene prewarm, and startup Game preview setup. The plugin open times are
included in project opening. The first-present elapsed time starts as the
editor begins opening the project and ends when it submits the first frame.
Its view, scene, and drawable size describe that frame, including when the
rest of the run switches scenes. This measures in-editor startup after any
launcher preparation. The optional Game and asset-preview plugin phases are
`null` when they do not run.

After **Cook to Folder** succeeds, **Play Output** shows the time spent
running the cooker, building the checksum inventory, and publishing the folder.
The same durations appear as JSON on the `[Qt Play] Cook export timing` log
line from `--cook-scene-to`. The total runs from starting the cooker to
publishing the folder. Timing data stays in the diagnostic log.

Engine caches are content- and implementation-keyed rather than merely
filename-keyed. OpenGL program binaries include GPU/driver and shader-source
identity; model, neutral-PMREM, and project caches must likewise invalidate
when their inputs or schema change. Cache writes belong under `cache/` and are
never authoritative project content.

Use this repeatable smoke benchmark from the engine repository:

```powershell
.\build\Debug\PhlosionEditor.exe `
  --project=PROJECTS_ROOT\YourGame\phlosion.project.json `
  --renderer=d3d12 --frames=2
```

Run once without `--game-preview` to measure editing startup, then with
`--game-preview=<id>` to measure the explicitly requested gameplay warmup.
Interactive Game-tab activation selects the first preview associated with the
active scene unless another preview for that scene is already active. Project
hosts may set `GameContext::deferBulkModelPrewarm` for embedded previews so
their UI is not blocked by an application-wide model preload; standalone game
hosts retain the full-prewarm default.
Embedded hosts should also set `GameContext::deferStartupFramePrewarm` so
standalone UI-card and world-layer warmup frames cannot target the editor
backbuffer before the Game viewport render surface is bound. Mouse-wheel camera
navigation remains active over the Game viewport while simulation is frozen in
Edit mode.

For unattended visual/performance qualification, use the automation switches
instead of starting an interactive editor:

```powershell
.\build\Debug\PhlosionEditor.exe `
  --project=PROJECTS_ROOT\YourGame\phlosion.project.json `
  --renderer=vulkan --hidden `
  --state-directory=TEMP_DIR\phlosion-editor-state `
  --asset-preview=Example.phlo `
  --asset-preview-quality=ultra `
  --asset-preview-animation=bind --asset-preview-time=0 `
  --fixed-delta=0.016666667 --frames=90 `
  --metrics-output=TEMP_DIR\phlosion-editor-metrics.json
```

`--hidden` creates the SDL window with `SDL_WINDOW_HIDDEN` and suppresses the
startup raise/focus request, persistent recent-project writes, and persistent
window placement. It also disables vsync so frame metrics measure work rather
than the presentation interval. Pair it with a dedicated `--state-directory`
so ImGui layout state cannot affect or overwrite the interactive editor.

`--asset-preview-quality` accepts `low`, `medium`, `high`, `ultra`, or `0`-`3`.
Scene-view captures can set a deterministic inspection pose with
`--scene-camera-position=x,y,z` and `--scene-camera-target=x,y,z`. Position is
applied before the camera looks at the target, so a fresh state directory does
not need an interactive camera gesture to reproduce a close-up.
Use repeatable `--open-scene-at=FRAME:SCENE_ID` arguments to test scene changes
without restarting the renderer or discarding GPU caches. Frames are zero-based;
requests must be strictly increasing and start after frame zero, for example
`--open-scene-at=40:maps/second --open-scene-at=80:maps/first --frames=120`.
Each request follows the same action as selecting a scene in the editor and
logs `[Phlosion Editor][SceneSwitch] frame=... scene=...` after success. Invalid
scene IDs, load failures and exiting before all requests complete fail the run.
`--fixed-delta` makes animation/simulation input deterministic. The metrics
document records project-load phases, all-frame and post-warmup CPU/present/GPU
summaries, last-frame backend submission statistics, project statistics, and
selected-asset package bytes. The current direct PHLO preview has no decoded
object-cache layer, so those cache hit/miss fields are explicitly `null` rather
than fabricated; backend cached-draw counts remain available.

Screenshot capture is backend-owned through
`PHLOSION_BACKEND_SCREENSHOT_PATH` and
`PHLOSION_BACKEND_SCREENSHOT_FRAME`. Project repositories should wrap these
low-level switches in a checked baseline command that verifies editor/plugin
compatibility, isolates state, and rejects renderer fallback.


## Selecting a Windows GPU

Set the process environment variable PHLOSION_GPU_LUID to a 16-digit hexadecimal
Windows adapter LUID before launching the runtime or editor. D3D12 and Vulkan
log each candidate's name and LUID, then the selected LUID. This distinguishes
two cards with identical names and selects the same physical device across both
APIs. The explicit identity overrides the existing preferred-name/automatic
selection; malformed or unavailable identities fail instead of silently falling
back to another GPU. Unset it to restore normal selection.

LUIDs are Windows boot-local identifiers: read them again after reboot. Do not
treat NVIDIA's index, Vulkan's enumeration order, or a PCIe slot number as that
identifier. This is a Windows diagnostic selector, not a persistent hardware
preference or multi-GPU rendering feature. Linux retains its existing selection.

The worker's two-card comparison and unchanged-visual checks are recorded in
[the GPU selection/performance follow-up](agent-work/lighting-foundation/GPU_SELECTION_PERFORMANCE.md).

## Historical depth reuse measurements

The [screen reflection interface](../src/engine/render/IWorldScreenReflection.h)
allows depth reuse only where geometry, poses and clipping agree across
passes. The consumer removed the `PHLOSION_DISABLE_DEPTH_REUSE` switch
when temporal reflections became the default in October 2026. Its old A/B
commands apply only to that earlier revision. See the
[depth reuse qualification](agent-work/lighting-foundation/DEPTH_REUSE_PERFORMANCE.md)
for worker timings, visual checks and thermal limitations.
