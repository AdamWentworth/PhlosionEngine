# Outskirt Stand interior costs on 13 December 2026

GPU times fell in both views on both renderers. The D3D12 freezer view
also produced recurring slow CPU frames. At 1080p none of the four
combinations reached the 16.67 ms median budget. Preserve the visual
workload and diagnose frame pacing before claiming smoother play.

## What changed

- `ebefc22` computes the shared center and two neighboring receivers for
  the shadow gradients once. The 16 × 16 light list still covers the same
  pixels. Four 8 × 8 groups shade each active tile. Unchanged CPU light
  lists skip repacking. Other inputs retain the packed comparison.
- `1fdbf8c` reuses a skin palette within a single pose for exactly matching
  skins and transforms. Draws share immutable data. `d62d759` reuses joint
  loads across position, normal and tangent. The previous pose still
  supplies motion.
- `e23079d` computes capsule motion once per cloth substep and rejects
  distant contacts before projection. The test kept the same collision
  bodies, solver settings, mesh detail and simulation cadence.

## Reproduce the comparison

Use the main Outskirt Stand field in a private export on Windows. Baseline
is engine `4ad08ba` and game `ac198aa`. The timed build used engine
`e23079d` and game `ef07cc7`. Runtime SHA-256 prefixes were
`bcb3f50c86ae` and `b79b79b07830`. Subsequent assignment guards, snap
tools and the live Qt graph are outside this timing comparison. Rebuild
the matching Vulkan shaders for each version. The old launcher folder
contained seven different shader files and was checked separately.

Use RelWithDebInfo, 1920 × 1080, medium, clear at 21:00 with the normal
indoor lighting and V004 character. Set camera yaw to −π/2 and pitch to
0.18 radians. Set the player marker to (12.47, 1.104, 1.90) at the shelf
or (14.95, 1.104, −2.68) by the freezer, facing zero. Run the hidden
`outskirt-encounter` case with fixed input, automation enabled and audio
output disabled. The worker was ADAM-GPU, RTX 2060 SUPER, driver 610.88,
Core i7-8700. Compare only within this machine and setup.

Set `PHLOSION_RENDER_PROFILE_PATH` and
`PHLOSION_RENDER_PROFILE_TOTALS_ONLY=1`. Alternate baseline and candidate
in three pairs (AB, BA, AB), 330 frames each. Exclude 30 warmup frames
per run. Each cell is the median of three per-run statistics in ms.
CPU frame includes waits. CPU and GPU overlap, so adding the columns
would overstate elapsed time.

| View | CPU p50 | CPU p95 | CPU p99 | GPU p50 | GPU p95 |
| --- | ---: | ---: | ---: | ---: | ---: |
| D3D12 shelf | 20.69 → 17.55 | 21.65 → 19.95 | 22.30 → 32.73 | 17.75 → 17.12 | 18.74 → 18.06 |
| D3D12 freezer | 20.89 → 19.01 | 21.92 → 32.80 | 25.02 → 33.57 | 19.77 → 18.97 | 20.55 → 19.89 |
| Vulkan shelf | 21.39 → 19.26 | 22.68 → 20.39 | 24.47 → 22.27 | 19.05 → 17.84 | 20.04 → 18.77 |
| Vulkan freezer | 22.48 → 21.12 | 23.35 → 21.88 | 26.15 → 22.39 | 21.01 → 19.69 | 21.70 → 20.38 |

A second series used full markers, three more pairs per view, 180 measured
frames after 30 warmup. In the freezer view the following stages changed.
The measurements overlap with enclosing passes.

| Renderer | Actor preparation CPU | Contact depth geometry GPU | Cluster shading GPU |
| --- | ---: | ---: | ---: |
| D3D12 | 3.97 → 2.67 | 5.46 → 5.15 | 2.78 → 2.29 |
| Vulkan | 4.13 → 2.81 | 4.29 → 4.05 | 2.96 → 2.03 |

## Slow frames

D3D12 freezer CPU p95 reached 30.9, 33.1 and 32.8 ms in the candidate
totals runs. Detailed profiling reproduced it at 33.16 ms. In two separate
diagnostic runs, 55 and 69 of 328 measured samples exceeded 26 ms. The
median GPU time in those slow frames stayed near 19.3 ms. The frame
start wait rose to 2.1–2.5 ms. That only explains part of the delay.

A fixed arithmetic probe just after that wait took 37.5 µs on the slow
frames and 10.4 µs on the others. By the end of the slow frames the
probe took 12.5 µs. This also happened without a core migration.
GPU telemetry showed no hardware slowdown. An isolated software flag
near the end of each series coincided with falling utilization. The
observations do not establish a clock or scheduling cause. Thread hints
and a different fence wait did not consistently improve the tail.
No scheduling or power policy change shipped.

Next, capture CPU scheduling and effective clocks around the frame
fence alongside queue depth and present intervals. Compare a standing
view with a doorway walk in Qt and standalone before changing buffering.
Reject any improvement that depends on spinning, hides latency in an
extra queued frame or reduces visual quality.

## Correctness checks

The worker ran 28 clustered lighting cases and 14 live shadow cases.
Fixed captures at the shelf, freezer, doorway and rainy exit retained
scene, motion and packet counts. With matching baseline shaders the
Vulkan freezer, doorway and rain images were exact. The shelf differed
by one channel step at one pixel. The D3D12 shelf, doorway and rain
differences were at most one step. The first freezer comparison had a
mean absolute channel difference of 0.022 on a 0–255 scale with a maximum
of six steps. Use a tolerance when comparing these captures.

The private CPU checks compared the light packing fast path against
100,000 inputs, repeated pose preparation against fresh matrices and
the revised solver against the original trajectory. The 385-particle,
24-capsule cloth replay took 0.43 ms per tick versus 0.93 ms previously.
This isolates solver work. It cannot predict the frame time of a new
character or a crowded scene.
