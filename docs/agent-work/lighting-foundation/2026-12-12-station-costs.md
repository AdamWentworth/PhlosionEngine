# Station visibility and lighting costs on 12 December 2026

The field spends more time shading scenery than drawing hair. Keep the
published V004 mesh, distance rule, index order and hair settings. Two
changes reduced GPU time without reducing shadow resolution, light
counts or material quality. All measured views still exceed 16.67 ms.

## What changed

- Engine `865b755` lets an off-screen rigid glTF part keep its image
  identity and previous transform while skipping submission. Game
  `63fa376` enables frustum culling with the current jittered primary
  matrix for the exterior and battle background. It leaves characters,
  prewarming and secondary views on their own selection paths.
- Engine `4ba4fed` adds `opaque_shadow_depth_only` for a material mode
  whose opaque shadow shader has no additional discard or depth rules.
  Game `d32ff1c` declares that contract for standard PBR mode 2. D3D12
  and Vulkan keep the existing shadow vertex shader and select two-sided,
  back-face or mirrored front-face culling. Masks, blends, alpha windows
  and unenrolled materials keep the original pass. Changing the material
  shader requires rechecking the contract.

## Matched moving windows

Windows, ADAM-PC, GTX 1070, RelWithDebInfo, 1920 × 1080. We compared
the prior [surface reuse build](../character-rendering/2026-12-12-frame-time.md)
(engine `0a290d4`, game `abb7faa`) with the two changes above, in the
same loose review content. The field used the game's hair contact replay
at noon, frames 61–330. The regular battle opening used sunset, frames
961–1160 after fast-forward through the approach. Both used 12 m/s wind.
The field rain case used overcast, heavy rain and full intensity.

For each row we alternated launch order and took the median of each run's
frame median and p95 in milliseconds. Four pairs per clear High view,
two per Medium or rain view, plus eight High field controls with culling
and ordinary material shadows. All 56 measured windows are complete.
Startup and frames outside the windows had some dropped profiling spans.
No measured window lost frames or spans. No thermal slowdown was reported.

| API and view | GPU median before → after | GPU p95 before → after | CPU frame p95 before → after |
| --- | ---: | ---: | ---: |
| D3D12 field High | 33.92 → 31.19 | 35.82 → 32.93 | 48.66 → 46.78 |
| Vulkan field High | 39.99 → 38.43 | 41.93 → 40.81 | 42.91 → 41.97 |
| D3D12 field Medium | 29.80 → 26.86 | 31.33 → 28.85 | 43.55 → 37.62 |
| Vulkan field Medium | 34.34 → 32.81 | 35.73 → 34.26 | 36.79 → 35.25 |
| D3D12 field High rain | 40.93 → 37.70 | 43.40 → 39.93 | 56.28 → 53.31 |
| Vulkan field High rain | 47.62 → 45.95 | 50.30 → 49.57 | 51.31 → 50.74 |
| D3D12 opening High | 28.29 → 26.97 | 30.90 → 29.51 | 34.66 → 35.72 |
| Vulkan opening High | 35.04 → 33.96 | 38.37 → 37.55 | 39.48 → 38.74 |

GPU p95 improved in all 24 pairs. The smallest reduction in Vulkan
rain was 0.12 ms. CPU frame time includes waits. The D3D12 opening
showed variable composition cost and a worse CPU p95. Repeat with a
CPU trace across the handoff before attributing that tail to a pass.

## Which work disappeared

At held field frame 109 the static primary selection dropped from 302
draws and 403,696 triangles to 87 draws and 212,381 triangles. The shadow
selection stayed at 1,025 draws and 1,485,676 triangles. The savings in
the moving field's primary geometry pass were small, about 0.2 ms.
A separate diagnostic moved the sand backdrop behind the other opaque
draws and saved about 1 ms at held views. Reordering can change equal-depth
coverage and motion identity assignment. The production path preserves
authored order.

For the moving High clear field the following GPU medians compare the
**same executable** with the profile declaration off and on. Passes are
nested. Do not add these numbers to the frame totals.

| Pass | D3D12 off → on | Vulkan off → on |
| --- | ---: | ---: |
| Sun shadows | 6.36 → 3.67 | 6.46 → 4.83 |
| Local shadows | 1.42 → 1.40 | 2.70 → 2.69 |
| Primary geometry | 8.73 → 8.71 | 9.99 → 10.02 |
| Clustered lighting | 4.79 → 4.81 | 6.27 → 6.18 |
| Surface composition | 5.14 → 5.14 | 5.56 → 5.55 |

Measure wet materials and backdrop overdraw next. Primary geometry in
heavy rain still costs 12.14 ms on D3D12 and 14.17 ms on Vulkan.
Keep the Hybrid splash and puddle behavior. Check clustered shading,
GI receiver preparation and composition separately at the same cameras.

## Correctness evidence

Separate readback builds sampled 43 frames per view for field and regular
opening in clear and rain on both APIs. Each change had 344 matched
comparisons. Identity, metadata, velocity, albedo, normal and material
buffers and motion statistics matched. Color varied. Culling changed five
pixel samples by at least 8 levels on the 8-bit scale, with a peak of 16.
A clear D3D12 field control comparison peaked at 16 as well. Adding the
shadow policy after culling peaked at 6 across the eight views. These
comparisons do not establish bitwise equality of the shadow maps.

`PhlosionEngineContracts` checks off-screen exit and re-entry with and
without history retention, face winding, default behavior, special material
fallbacks and invalid profile input. The private runs, frame windows,
raw readbacks, executable hashes and per-run summaries are under the
game's ignored `.phlosion/agent-work/station-performance-20261212`.
