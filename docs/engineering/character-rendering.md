# Why keep 921,337 triangles in one character’s hair?

[Phlosion Engine](../../README.md) · [Renderer change](https://github.com/AdamWentworth/PhlosionEngine/commit/2fc1463) · [Frame times and image checks](../agent-work/character-rendering/2026-12-12-frame-time.md)

Pause Wes halfway through a throw in Pokémon Cyberpunk and hold the camera close. In the [V004 model](../CHARACTER_RENDERING_ROADMAP.md#wes-v004-motion-checks), his hair accounts for **921,337 of the character’s 1,307,052 triangles**. A cheaper mesh already exists for gameplay. What happens if the camera stays close and only the hair changes?

## Try the cheaper mesh

The test held the pose and camera at frame 1041. Each row gives the median GPU time for a complete frame over 200 frames after settling, on a GTX 1070 at 1920 × 1080 High.

| Same close-up | Direct3D 12 | Vulkan |
| --- | ---: | ---: |
| Original renderer, full detail | 80.31 ms | 99.64 ms |
| Original renderer, gameplay hair | 72.59 ms | 87.30 ms |
| Reuse the first surface, full detail | **25.31 ms** | **28.41 ms** |

The cheaper hair saved 7.72 ms on Direct3D 12. Breaking down the original full-detail frame by material revealed a larger opportunity. The first pass spent **4.15 ms** on hair. A later geometry pass spent **37.90 ms** on the same hair. Clothing and accessories cost another 15.51 ms in that later pass.

## What made the second draw necessary?

The first pass already had the visible surface. The renderer could use it for lighting if the material and camera agreed on how to shade it. The station had tuned reflections, while some character materials used a neutral response. The old comparison treated that difference as a reason to draw those surfaces again.

The [new rule](../../src/engine/render/WorldSurfaceComposition.h) allows a neutral material to reuse that surface. The [shader](../../assets/shaders/vulkan/world_lighting.glsl) uses two bits per pixel to mark the neutral response and record which side of a thin hair card faces the camera. That second detail keeps the shadow offset pointing in the right direction. A material with its own active reflection settings still has to match the view. Transparent materials keep their separate path.

The battle also cleared depth in preparation for effects, even when the camera could see none. That could force another actor draw. The game now checks the sampled effects before clearing. A separate check compared **488 frames** around four throws with draw rejection enabled and disabled. The images matched byte for byte on each renderer.

## Let the camera move

The normal battle camera leaves Wes at frame 1043, two frames after the pose above. The diagnostic camera stays with him. Four runs per build and view measured the combined renderer and game changes during playback. Each number below is the median of four run medians.

| Moving camera | Direct3D 12 before → after | Vulkan before → after |
| --- | ---: | ---: |
| Diagnostic close-up | 71.81 → 26.26 ms | 94.29 → 30.06 ms |
| Normal battle opening | 30.46 → 29.63 ms | 37.95 → 35.07 ms |
| Exploring the station | 36.48 → 34.43 ms | 43.51 → 39.98 ms |

Across 145 clear-weather close-up frames on each renderer, the same pixels belonged to hair before and after the change. Some colors shifted. In a separate field trial, reducing gameplay hair from 464,017 to 169,968 triangles saved less than 2 ms on either renderer. About 5.8% of the pixels covered by hair in either version appeared in only one.

**Keep the full close-up mesh.** The gain follows the time the character spends filling the screen. All three views still exceeded the 16.67 ms target on this hardware. In the field, scenery already took more of the first pass than all the actors combined.

## Check the decision in the engine

The [material tests](../../tests/TestWorldMaterialProfile.cpp) exercise a neutral material in a tuned view, conflicting active settings, transparency and a changed camera. With the [sample build](../../README.md#run-the-public-sample) ready, run the CPU checks from the repository root.

```powershell
ctest --test-dir build-qt-contracts -C RelWithDebInfo -R "^PhlosionEngineContracts$" --output-on-failure --no-tests=error
```

These checks cover the reuse rules. The [native composition tests](../../tests/TestSurfaceComposition.cpp) exercise the rendering paths. The [original experiment](../agent-work/character-rendering/2026-12-12-frame-time.md) records the game revisions, replay windows, weather checks and image differences behind the measurements.
