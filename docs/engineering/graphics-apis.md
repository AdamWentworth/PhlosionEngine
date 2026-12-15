# One Engine, Two Graphics APIs

[Phlosion Engine](../../README.md#engineering-case-studies) · [Test results](../agent-work/lighting-foundation/2026-12-14-frame-pacing.md#change-and-reproduction)

**Which renderer is faster?** In one room, Direct3D 12 finished the typical frame 1.30 milliseconds faster than Vulkan. Yet over the same test, the engine recorded 342 gaps longer than 30 milliseconds with Direct3D 12 and none with Vulkan.

The first measurement tells us how busy the graphics card was. The second tells us how regularly the engine finished frames. A player can notice uneven motion even when individual frames are cheap to draw.

## Where to split the work

A graphics API is how a program tells the graphics card what to draw. Phlosion supports Direct3D 12 on Windows and Vulkan on Windows and Linux. Supporting two APIs gives projects a choice on Windows and a path to Linux. It also means a change as simple as adding a light has two ways to go wrong.

Maintaining two independent renderers would mean solving many of the same problems twice. Forcing both to manage the hardware identically would make it harder to fix a problem on just one. Phlosion splits the work at the point where a description of the scene becomes commands for the graphics card.

<table>
  <tr><td colspan="2" align="center"><strong>One scene</strong><br>Camera, objects, materials and lights</td></tr>
  <tr><td colspan="2" align="center"><strong>Shared engine work</strong><br>Choose visible objects, prepare textures and describe the draws</td></tr>
  <tr>
    <td width="50%" align="center"><strong>Direct3D 12</strong><br>Windows commands and memory management</td>
    <td width="50%" align="center"><strong>Vulkan</strong><br>Windows and Linux commands and memory management</td>
  </tr>
  <tr><td colspan="2" align="center"><strong>Common checks</strong><br>Compare the scene, the image and the timing of successive frames</td></tr>
</table>

Each project [chooses its preferred renderer](../RENDERER_POLICY.md). The two games built with Phlosion make opposite choices on Windows. In automatic mode the engine can try the second choice if the first fails to start. When a tester requests a specific API, the engine reports a failure if it cannot use it. A silent switch could leave someone benchmarking the same renderer twice.

## Make the same change on both

Consider a room full of furniture. Drawing a wall first means spending time coloring pixels that a cabinet will cover a moment later. A test changed the drawing order so the character and furniture came first. The graphics card could then skip work on hidden parts of the room. The scene kept the same objects, materials and animations.

The test replayed the same view on a Windows PC with an RTX 2060 SUPER at 1080p, Medium settings. Each version contributed 1,560 measurements per API after warm-up. Runs alternated which version started first.

| What changed in that view | Direct3D 12 | Vulkan |
| --- | ---: | ---: |
| Median GPU time per frame | 19.69 → **18.74 ms** | 20.85 → **20.04 ms** |
| Gaps over 30 ms between frames completed by the CPU | 411 → **342** | 1 → **0** |

The first row measures work on the graphics card. The second includes time the program spends waiting between frames. Neither measures exactly when an image reaches the monitor.

The choice of cutoff matters. Lower it to 25 ms and Vulkan’s count **rose from 2 to 23**. Those delays came early in the run. Discarding more startup frames would have hidden them.

## Check what the player sees

Applying the same drawing order outdoors changed the trim around a doorway in rain. Keeping the change indoors fixed that discrepancy. Across [seven views on each API](../agent-work/lighting-foundation/2026-12-14-frame-pacing.md#image-and-scene-checks), **11 of 14** before-and-after images matched exactly. In the other three, the largest change was one step on a 0–255 color scale.

The second renderer also serves as an independent check. In a [separate investigation](pipeline-cache.md), two Direct3D 12 builds agreed with each other while both drew the ground black. Comparing the editor with Vulkan and the standalone game exposed the fault. The fix restricted what Direct3D 12 could reuse between launches.

## What stays open

The new drawing order saved GPU time on both APIs. The cause of the longer gaps remains open. The [follow-up tests](../agent-work/lighting-foundation/2026-12-14-frame-pacing.md#long-intervals-with-the-integrated-runtime) found that some delays varied between runs even with the same camera. The next measurement needs to separate time spent preparing work, waiting for the GPU and handing the finished frame to Windows.

**Explore the implementation** · [Shared rendering interface](../../src/engine/render/IRenderBackend.h) · [Direct3D 12](../../src/engine/render/D3D12RenderBackend.h) · [Vulkan](../../src/engine/render/VulkanRenderBackend.h) · [Renderer selection tests](../../tests/TestRendererPolicy.cpp)
