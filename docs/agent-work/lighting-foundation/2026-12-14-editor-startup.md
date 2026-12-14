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
