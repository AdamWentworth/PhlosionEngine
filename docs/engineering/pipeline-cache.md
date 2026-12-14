# When two matching renders were both wrong

[Phlosion Engine](../../README.md) · [Pipeline code](../../src/engine/render/d3d12/D3D12PipelinePreparation.cpp) · [Measurements](../agent-work/lighting-foundation/2026-12-14-editor-startup.md)

Eight before-and-after Game comparisons passed during a texture upload optimization. The player, camera and images agreed. On Direct3D 12, **both versions could draw the ground black** beyond the first texture tile.

The optimization was useful. The comparison was answering the wrong question.

## Establish an independent reference

The first experiment compared two implementations of mip generation. The [shared filter](../../src/engine/render/WorldTextureQuality.h) reused color conversions and preserved rounding. A CPU check compared 240,910,840 output bytes across 2,554 mip levels in 108 cases. They matched. In one instrumented D3D12 Scene load, CPU work in the image upload path fell from 4,702 to 680 ms for 654 base images.

That experiment established a narrow result about the uploaded images. To check the displayed scene, the investigation held the camera, time of day and weather fixed and compared the **editor Game viewport, the standalone runtime and Vulkan**. The D3D12 preview already differed in albedo, normals and roughness before lighting. The defect also existed before the mip change.

## Change the order, keep the scene

A root signature tells D3D12 which resources a shader can access. It can include static samplers that specify how a texture is sampled, including what happens outside its first tile. A cached pipeline can be accepted by the API and still produce a bad frame.

| Experiment | Observation |
| --- | --- |
| Change a sampler on a different contact pass. | The ground changed. |
| Create a root with 14 unused border samplers before loading the warm cache. | The image changed again. |
| Start a new application cache and then vary creation order. | A clean cache helped only until the order changed. |
| Bind the world samplers explicitly. | The ground recovered, but other pixels still depended on creation order. |

These tests narrowed the problem to an unsafe reuse condition on the test device. They did not establish the driver's internal cause.

## Restrict what can be reused

[The fix](https://github.com/AdamWentworth/PhlosionEngine/commit/a24176c) keeps compiled shaders available. It gives a root signature a persistent device cache identity only when `canPersistPipelineBlob` can deserialize it and find **zero static samplers**. Roots that fail the check can still be used to create a pipeline from compiled shaders.

This trades some potential first-use work for predictable output. It avoids asking a player to clear a cache and keeps eligible pipelines on the fast path. The [CPU test](../../tests/TestShaderPreparation.cpp) checks the admission rule. A render comparison is still necessary to verify the image.

## Check the displayed frame

Windows, RTX 2060 SUPER, Medium, 1280 × 720. The comparison used frame 61 of the same clear-weather Walkthrough start at 21:00 in the game. Each D3D12 capture was compared to Vulkan. The error unit is one 8-bit channel step.

| D3D12 configuration | Mean absolute channel error | RGB channels differing by more than 8 |
| --- | ---: | ---: |
| Original warm cache | 30.5760 | 57.6002% |
| New cache, changed order and border | 5.6746 | 20.3623% |
| Restricted device blob reuse | **0.2067** | **0.1567%** |

The eight guarded D3D12 captures matched **each other** across cache and creation-order variations. Small differences remained relative to Vulkan. The [measurement record](../agent-work/lighting-foundation/2026-12-14-editor-startup.md#black-ground-in-the-d3d12-game-view) includes the full Game result and first-presentation times.

## Run the public checks

After the [Windows configuration](../../README.md#run-the-public-sample), run the shader contracts from the repository root.

```powershell
cmake --build build-qt-contracts --config RelWithDebInfo --parallel 3
ctest --test-dir build-qt-contracts -C RelWithDebInfo -R "^PhlosionShaderPreparation$" --output-on-failure --no-tests=error
```

The private game scene is outside this repository. To investigate a similar regression, compare an affected view with an independent rendering path, then vary cache warmth and resource creation order separately. Keep both the inputs and the displayed frame in the evidence.
