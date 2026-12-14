# First frame in the station editor, 14 December 2026

Opening the project, preparing a scenario and drawing its first frame
are separate costs. These measurements cover a fresh editor process
with shader caches available, using the furnished main station on
ADAM-GPU, RTX 2060 SUPER, Windows, Medium at 1280 × 720. They do not
predict first-ever launch or taskbar latency on a different computer.

## Mip generation

Commit `37e89fc` shares the mip filter across D3D12 and Vulkan. It
reuses the sRGB conversion at byte inputs and avoids repeating the
power function for every output channel. It keeps the rounding at
byte boundaries, wrap modes, odd dimensions and alpha coverage checks.

The CPU comparison against the previous implementation covered 108
cases, 2,554 levels and 240,910,840 output bytes. All bytes matched.
In a separate instrumented launch the following times summed the CPU
work inside the image upload path, before recording and waiting for
each transfer. They exclude loading, geometry and the rest of the frame.

| View | Base image uploads | Before, ms | After, ms |
| --- | ---: | ---: | ---: |
| D3D12 Scene | 654 | 4,702 | 680 |
| D3D12 full Game | 813 | 5,931 | 853 |
| Vulkan Scene | 656 | 2,516 | 607 |
| Vulkan full Game | 815 | 3,221 | 798 |

## Time to first presentation

The uninstrumented Qt host recorded `startup.first_present.elapsed_ms`
in two alternating comparisons per view, each running for 64 frames
with fixed input and time. The table shows both samples in seconds.
The selected scenario differed between the last two rows for each API.
Only full Game prepares the encounter on a fresh launch.

| View | Before | After |
| --- | ---: | ---: |
| D3D12 Scene | 13.62, 13.59 | 8.80, 8.94 |
| D3D12 Walkthrough | 15.03, 14.68 | 9.13, 9.12 |
| D3D12 full Game | 18.63, 18.47 | 15.50, 16.36 |
| Vulkan Scene | 9.84, 10.13 | 7.26, 7.24 |
| Vulkan Walkthrough | 10.34, 10.16 | 7.41, 7.65 |
| Vulkan full Game | 15.80, 16.09 | 14.65, 14.78 |

All eight Game comparisons matched pixels and state apart from loading
times. This agreement masked a D3D12 preview defect on both sides.
The exterior could have black ground, so also check the view against
standalone output and Vulkan. One Scene pair on D3D12 differed by up
to 52 channel steps near the distant cans. The second matched. Four
additional alternating pairs differed by at most one step. One Vulkan
Scene pair differed by one step. These few launches establish the size
of the loading cost, not a bound on visual variation.

## Single-pixel inputs

One-texel material images often repeat the same four bytes under many
different asset IDs. Commit `1b9eb48` lets an existing resource scope
share the upload when the interpretation and sampling match. It
preserves the source identities, authored mip chains and lookup images.
A separate instrumented comparison counted the following 1 × 1 uploads.
All larger base image sizes and counts matched the controls.

| View | D3D12 | Vulkan |
| --- | ---: | ---: |
| Scene | 379 → 16 | 376 → 13 |
| Full Game | 438 → 17 | 435 → 14 |

These counts measure physical uploads. A reduction in that count does
not imply an equal reduction in asset entries or frame time.

## Black ground in the D3D12 Game view

The defect appeared in the editor before the mip change. Repeating
textures outside the first tile could go black. Albedo, normal and
roughness already differed before lighting. Standalone and Vulkan views
helped expose an error that a comparison between two D3D12 builds missed.

A cached graphics pipeline could be accepted and produce different
pixels depending on which static samplers were created first. Changing
a separate contact pass's sampler changed the ground. Creating a root
with 14 unused border samplers before loading a warm cache changed it
again. Starting with a new application cache worked until the order
changed. Binding world samplers explicitly repaired the ground but left
other parts of the image dependent on the order.

Commit `a24176c` only persists D3D12 device pipeline blobs for roots
without static samplers. Other roots use the compiled shaders to create
their pipelines. Existing shader caches remain usable. No user needs to
delete cache files. The driver may have additional work on a first use.
The experiments identify the unsafe reuse on this device. They do not
establish how a particular driver implements it.

The check used a controlled station start at 21:00, clear weather, with
frame 61 captured from the Game viewport. Compare every RGB channel to
Vulkan in the same scenario. An error above eight counts toward the last
column. The eight matching Walkthrough trials covered warm reuse,
inserted roots, black and white borders, a new cache namespace, changed
order and a run without persistent device blobs.

| D3D12 view | Mean absolute error out of 255 | Channels over eight |
| --- | ---: | ---: |
| Walkthrough, original warm cache | 30.5760 | 57.6002% |
| Walkthrough, new cache after changing order and border | 5.6746 | 20.3623% |
| Walkthrough with cache guard, eight identical captures | 0.2067 | 0.1567% |
| Full Game with cache guard | 0.1883 | 0.1389% |

The guarded Walkthrough first frames took 9.23–9.70 s with warmed
driver state. A control with new sampler bindings and no device blobs
took 58.19 s on first use. Do not infer cold launch costs from the
warm repeats. Use the normal first view before moving the camera, since
an indoor or single-tile view can miss the defect.

## Immutable mesh buffers

Commits `f3b5579` and `9c9664c` keep separate vertex and index views
of one immutable D3D12 buffer. One staging allocation and copy feed it.
Only the physical buffer count and allocated space change. Logical bytes,
index format, draw order and scope budgets stay the same. These figures
sum the allocation sizes of the cached meshes in the instrumented
trial, excluding textures, transient staging and other renderer memory.

| View | Mesh payload in bytes | Buffers | Allocation in bytes |
| --- | ---: | ---: | ---: |
| Scene | 153,102,988 | 882 → 441 | 194,248,704 → 170,262,528 |
| Full Game | 288,833,236 | 1,488 → 744 | 353,239,040 → 316,604,416 |

The native residency test compared two isolated loads with two consumers
of one asset group. Both APIs preserved the image when sharing. All
geometry buffers, payload and allocation bytes retired after release.
The D3D12 debug layer initially warned that it ignored the requested
copy destination state for buffers. Starting a default buffer in
`COMMON` removed that warning. Both GPU-local and upload paths then
matched the first output exactly with no D3D12 validation messages.

## Check the integrated build

These are separate launches with all the changes together, including the
pipeline cache correction. The Qt host and plugin matched the hashes of
the installed binaries. Same station and Medium preset, 1280 × 720 with
warm shader caches. Each cell gives one time to first presentation.

| View | D3D12 | Vulkan |
| --- | ---: | ---: |
| Scene | 8.60 s | 7.26 s |
| Walkthrough | 8.51 s | 7.62 s |
| Full Play | 15.44 s | 14.16 s |

D3D12 opened Walkthrough, full Play and then Walkthrough again. Both
Walkthrough frames matched the corrected reference exactly. The repeated
Walkthrough launch took 9.08 s. Full Play also matched its own reference. Mean
absolute channel differences from the corresponding Vulkan frames were
0.207 for Walkthrough and 0.188 for full Play on the 0 to 255 scale.
These comparisons use the same view in the same scenario. They do not
establish identical output between APIs. The test used the editor CLI
on the benchmark host and excludes local launcher preparation.
