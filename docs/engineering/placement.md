# Checking a stocked cabinet beside a swinging door

[Phlosion Engine](../../README.md) · [Surface index](../../src/engine/render/gltf/GltfSurfacePaint.cpp) · [Regression tests](../../tests/TestStaticModelImport.cpp)

A scripted editor trial moved a display cabinet next to a door. The cabinet had **132 attached objects**. Some, like the drinks, sat inside the cabinet's bounding box without touching its walls. A useful placement check needed to tell an actual obstruction from a perfectly reasonable row of bottles.

The original check took over three seconds. A faster answer would only help if the editor still identified the same conflicting objects.

![A schematic cabinet with a single small part highlighted. The chart compares median CPU time for three versions of the placement check.](../assets/readme/placement-review.svg)

## Why the first optimization stopped at half a second

The editor compared the selected surface with nearby objects. The selected mesh stayed fixed throughout a query, yet the original path rebuilt its candidate faces for each obstacle. Moving that work outside the loop cut most of the cost.

[MeshSurfaceIndex](../../src/engine/render/gltf/GltfSurfacePaint.h) owns a snapshot of the transformed triangles. It splits the longest axis of the bounds at the median face center. Leaves hold at most eight faces. The nodes sit in traversal order, so a query that misses a box can jump past the entire subtree.

This still left every triangle of every little bottle asking the tree essentially the same question. For a stocked cabinet, a lot of those queries describe empty space.

## Test a part before its triangles

The second change starts with the bounds of an obstacle's **mesh primitive**. The number of nearby faces determines what to do next.

| Candidate faces | Action | Reason |
| --- | --- | --- |
| None | Skip the part. | Its bounds cannot reach the indexed surface. |
| One to eight | Reuse a small local list for the part's triangles. | Each triangle only needs bounds and crossing tests against that list. |
| More than eight | Query the full hierarchy for each triangle. | A ninth face can be the one that crosses. Truncating the list would hide it. |

Both paths use the same triangle crossing predicate. The small list is a performance choice, independent of the tree's leaf size. A [regression case](../../tests/TestStaticModelImport.cpp) removes primitive bounds and puts the actual crossing on the far side of the tree. Other cases cover transparent surfaces, separation, coplanar faces, transforms and the lifetime of the source mesh.

[First change, index the mesh](https://github.com/AdamWentworth/PhlosionEngine/commit/f622f26) · [Second change, narrow each part](https://github.com/AdamWentworth/PhlosionEngine/commit/90d4ed1)

## Measure the computation and the interaction separately

The workload was a disposable copy of a furnished game interior. The instrumented Windows Qt editor ran at 1280 × 720 on a machine with an RTX 2060 SUPER. Each renderer contributed 11 checks across original, previewed, saved and reopened placements. These are **median CPU command times** from 14 December 2026. The renderer column identifies the host configuration. The geometry work runs on the CPU.

| Work measured | Direct3D 12 | Vulkan |
| --- | ---: | ---: |
| Rebuild candidate faces for each obstacle | 3,264.30 ms | 3,370.91 ms |
| Index the selected surface once | 540.16 ms | 558.79 ms |
| Also filter each obstacle by part | **11.11 ms** | **11.79 ms** |
| Full review, including opening the dialog, selecting a conflict when available and closing | 65.62 ms | 123.71 ms |

**All 22 warning lists matched** the original algorithm. The last row measures a larger operation. None of the timings include the next redraw. These numbers describe one selected assembly among many small objects. They do not predict frame rate or the cost of an arbitrary multi-selection.

## What a warning means in play

For a second check, the player walked forward with the same input and camera after each move. At frame 156 the obstructed layout finished **70.6 cm** from the original endpoint. A narrow corner reduced the difference to **19.2 cm**. A third placement cleared the door and restored the original endpoint on both renderers.

The last placement still intersected a sign. An intentional surface detail on the handle also triggered a warning in every layout. For that reason the editor identifies the pair and lets the designer inspect it in a cutaway. A triangle crossing alone cannot decide design intent or detect every case of complete enclosure.

## Run the public geometry checks

The private room supplied the workload. The public tests construct their own geometry to check the algorithm. After [configuring the Windows build](../../README.md#run-the-public-sample), run these commands from the repository root.

```powershell
cmake --build build-qt-contracts --config RelWithDebInfo --parallel 3
ctest --test-dir build-qt-contracts -C RelWithDebInfo -R "^PhlosionStaticModelImportContracts$" --output-on-failure --no-tests=error
```

To follow the data through another part of the editor, [run the public scene edit](../SAMPLE_WALKTHROUGH.md).
