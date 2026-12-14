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
