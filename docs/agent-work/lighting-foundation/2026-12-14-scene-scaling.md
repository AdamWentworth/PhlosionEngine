# Scaling a furnished scene, 14 December 2026

This note separates CPU work for repeated props, animated residents
and one high-detail character. For GPU timing and frame intervals see
[Frame pacing in the furnished room](2026-12-14-frame-pacing.md).

## Method

The test project added 12, 24 or 48 instances of the same chair, or
4, 12 or 24 extra residents copied from a fixed cast. Each run used
the same doorway input on ADAM-GPU, RTX 2060 SUPER, Windows,
1920 × 1080, Medium. The comparisons below use private instrumented
builds. For CPU planning medians, exclude the first 30 frames and the
final capture frame from each 181-frame run. Check camera position,
population, asset failures, final pixels and renderer reports. Loading
times and scheduling can vary between runs.

### Match requests by instance and material

Previously the collector searched earlier requests for each compatible
selection or material. Indexing first by instance or prepared material
kept the final comparison intact. With 24 extra residents on D3D12,
typical per-frame selection comparisons fell from about 96,141 to 625,
and material comparisons from 59,664 to 3,922. Median CPU time for view
planning fell from 3.53 to 2.90 ms. The Vulkan result was 3.82 to
3.13 ms. All fourteen image pairs matched. See `746fe69`.

### Share view materials across animated placements

A second experiment used the index in both builds. When visible
primitive lists, material inputs and cameras agree, keep the texture
values once. Each object still supplies its own transform, orientation,
skin and motion. Two independent checks covered this change.

- The recording backend compared 192 placements to serial draws,
  with separate tint and camera variants. Before `7eb3a88`, the count
  of preparations failed the new test.
- All fourteen paired captures matched exactly. At 24 extra residents,
  the median number of D3D12 material jobs fell from 327 to 95.

| Added objects | D3D12 view planning, ms | Vulkan view planning, ms |
| --- | ---: | ---: |
| None | 2.02 → 1.79 | 2.12 → 1.92 |
| 12 chairs | 2.08 → 1.88 | 2.20 → 2.05 |
| 24 chairs | 2.26 → 2.02 | 2.39 → 2.18 |
| 48 chairs | 2.49 → 2.25 | 2.77 → 2.46 |
| 4 residents | 2.12 → 1.85 | 2.23 → 2.01 |
| 12 residents | 2.39 → 2.01 | 2.61 → 2.15 |
| 24 residents | 2.93 → 2.29 | 3.02 → 2.38 |

GPU time at 24 residents stayed near 15.3 ms on D3D12 and 16.5 ms
on Vulkan. Short-run mean frame intervals on Vulkan got worse in two
smaller populations. The timings above isolate a part of the CPU frame.
Do not add improvements from different experiments or infer a frame
rate from these numbers.

### Sample synchronized motion once

The game compared separate sampling, sharing exact asset/clip/time
matches, and adding camera culling with retained motion (`95629cd`).
At 24 extra residents the final frame used six pose samples instead
of thirty. For the freezer view, the last frame had 1,346 recording
packets instead of 1,544 on D3D12, and 1,374 instead of 1,572 on Vulkan.
The hidden-skinned-object test changes its pose outside the frustum and
checks the history on return. The shadow views keep their own visibility.

Across 28 comparisons the saved frames matched. Vulkan mean CPU interval
for the longer crowded walk rose from 25.84 to 26.97 ms in the combined
variant. The walk, doorway and freezer exercise different visibility.
A town with independently timed animation, logic and collision will need
its own measurements. These repeated residents are a rendering test.

## Detail levels after cloth and hair simulation

The character probe ran 481 states spanning four clips, variable time
steps, wind and indoor transitions. Each state compared four methods
with rotating execution order. All methods agreed on model matrices, palette bytes
and the resulting bounds for each primitive. The figures below pool
three runs after dropping the first state in each. They measure CPU
instance preparation after simulation.

| Method | Median ms | p95 ms |
| --- | ---: | ---: |
| Compare to the first mesh on a skin | 1.481 | 1.629 |
| Also check the matching detail level | 1.245 | 1.379 |
| Also compute bound extrema in vectors | 1.207 | 1.326 |
| Also transform identical paired joints once | 1.124 | 1.235 |

The fixture has 213 meshes and 21,038 joint bounds. In 478 of the
481 states it needed 117 distinct deformation records instead of 201.
The estimate for one prepared instance fell from 1,581,620 to 909,620
bytes. At the three transitions into the room more matrices already
matched. The savings were smaller or zero. The estimate covers the prepared record only.

The first optimization (`3e650f0`) requires byte-identical palettes.
The world-space optimization also requires matching model transforms.
Each level retains its own bounds. Assets with independent poses or
different placements take the independent path. A new rig should use
these paths without a model-specific name, triangle count or version.
Retest a changed export. The amount of reuse depends on its actual
skin data and authored detail groups.

## Turning back toward animated people

On a disposable copy with 24 synchronized extras, walk through the door
from frame 7 to 181. Hold the camera button, send 35 horizontal movements
of 15 units from frame 185 and reverse them from frame 230. Release at
266. Compare each renderer with its own earlier build on the same path.

Both builds agreed on player state, camera and animation samples for
all 28 residents. The number of pose evaluations across the view fell
from 30 to 6. At frame 225, facing away, four D3D12 pixels and seven
Vulkan pixels differed by one 8-bit step. At frame 267, looking back,
both matched exactly. The separate control without the turn also matched
its earlier build. Turning back produced the same yaw as that control,
but the camera was still 0.554 m from its position on the straight route.
Those two views need separate references.

## Synchronized and staggered idles

A later run used the uninstrumented project executable with detailed
frame profiling. The [density tool](../../../../../Games/PokemonCyberpunk/tools/review_station_density.py)
held the actor IDs and placements constant within each crowd size.
One walk used the four original idle clips at matching times. The other
gave the added residents offsets of 1/16 s, 2/16 s and so on. The
original four did not change. All 20 runs on the two APIs passed the
player, doorway, actor count and pose checks. At frame 180 we checked
each resident's sample time.

Medians in ms for the **D3D12 / Vulkan** pair. Each run rendered 181
frames. Exclude the first 30 and keep all 151 remaining samples. These
runs had no image readback. Pose samples count the whole view.

| Added actors | Poses | Actor preparation | CPU interval | GPU time |
| --- | ---: | ---: | ---: | ---: |
| Original | 6 | 2.95 / 3.15 | 17.05 / 18.25 | 15.36 / 16.38 |
| 24 chairs | 6 | 2.98 / 3.10 | 17.39 / 18.64 | 15.44 / 16.49 |
| 48 chairs | 6 | 2.95 / 3.14 | 17.78 / 19.05 | 15.45 / 16.62 |
| 4 in sync | 6 | 2.97 / 3.20 | 17.78 / 18.49 | 15.19 / 16.43 |
| 4 staggered | 10 | 3.08 / 3.23 | 18.17 / 18.65 | 15.22 / 16.50 |
| 12 in sync | 6 | 2.98 / 3.22 | 18.68 / 19.59 | 15.42 / 16.43 |
| 12 staggered | 18 | 3.15 / 3.42 | 18.94 / 19.66 | 15.42 / 16.53 |
| 24 in sync | 6 | 3.05 / 3.22 | 20.75 / 21.06 | 15.37 / 16.47 |
| 24 staggered | 30 | 3.35 / 3.57 | 21.36 / 21.44 | 15.17 / 16.56 |

At 24 extras, staggering the clips added roughly 0.3 ms of median
actor preparation. Each copy still needs a placement, its own bounds
and draws even at the same animation time. Compare the 24 chairs
with 24 residents to see why the object count alone is insufficient.
The two workloads had 187 collected objects each.

Each cell represents one walk per API. Software thermal limiting
was active in 2 of 280 samples on the rendering GPU. No hardware
thermal slowdown was sampled. Treat small differences as indicative.
The next useful test would vary the rigs, animation controllers or
behavior, keeping this population as a control.

## Compare full Play and standalone

The 720p trial used Medium on both hosts. Replay the doorway walk and
turn from the [earlier test](#turning-back-toward-animated-people).
Keep the focus event at frame 1. Offset the remaining input events by
three frames in full Play to account for startup. Check the session at
tick 333, frame 336 in Qt and frame 333 in the runtime.

Each cell shows **Qt / standalone** in ms. Compare 300 samples at
simulation ticks 31 through 330. The capture follows the timed window.
There was one process per case, with no thermal slowdown sampled.
These are observations of the two launch paths. The launches did
different amounts of rendering during startup.

| API | Added residents | Median CPU interval | p95 CPU interval | Median GPU time |
| --- | --- | ---: | ---: | ---: |
| D3D12 | Original | 16.69 / 16.45 | 18.15 / 18.09 | 9.44 / 9.41 |
| D3D12 | 24 synchronized | 20.31 / 19.86 | 22.71 / 22.22 | 9.53 / 9.57 |
| D3D12 | 24 staggered | 20.84 / 20.46 | 23.06 / 22.38 | 9.56 / 9.57 |
| Vulkan | Original | 16.85 / 16.63 | 18.37 / 18.30 | 10.12 / 10.17 |
| Vulkan | 24 synchronized | 20.04 / 19.48 | 21.43 / 21.31 | 10.24 / 10.29 |
| Vulkan | 24 staggered | 21.04 / 19.95 | 22.93 / 21.64 | 10.31 / 10.30 |

All six pairs matched player, camera, resident samples, story actors
and base animation at tick 333. Input frame and reset counts differed.
Qt had drawn 334 world views and standalone had drawn 331. At capture
the probe update stages differed. In D3D12 the editor reported two
fewer posed draws. The cloth reported two contacts in the editor and
one in standalone. Peak offsets were 27.70 and 21.44 mm. The largest
hair guide point difference was below 0.003 mm.
Mean absolute RGB differences ranged from 0.375 to 0.394 on the
0 to 255 scale. The largest single channel difference was 140.
Treat this as a route and cost comparison. A matched gameplay tick
alone is insufficient for a pixel comparison.

### Match the first world view

Repeat all six Qt launches with the same replay. In automation only,
set `PHLOSION_EXPLORATION_CAPTURE_DRAW_FROM=4` for the Qt process.
This skips three draws before encounter preparation. The two hosts
then reported 331 world views at tick 333.

The hair guides, cloth state, resident samples and motion history
matched in every pair. The only remaining difference in the animation
report was the reset counter. The cloth now reported one contact
and a peak offset of 21.44 mm on both hosts. Probe scheduling and
the number of posed draws matched as well. Only the wind generation
counter differed within the environment report.

The images still differed. Mean absolute RGB differences ranged
from 0.352 to 0.368 and the largest single channel difference was
109. The first view matters for reproducing simulation history. It
does not explain the remaining pixel differences. The next comparison
should isolate the world surface before viewport composition. Keep
startup as shipped for performance testing. The extra run is a
diagnostic, and normal Play still draws its original frames.
