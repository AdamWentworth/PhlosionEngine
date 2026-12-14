# Frame pacing in the furnished room, 14 December 2026

Drawing the player early and deferring the indoor shell saved about
0.7 to 1.0 ms of median GPU time at the two fixed viewpoints. Long
D3D12 intervals still occur. A faster median does not establish a
steady 60 fps or explain the workstation's scheduling behavior.

## Reading the measurements

Engine `1bd53a8` adds adjacent frame intervals, fence waits and Vulkan
image acquisition to the [frame profile](../../VERIFICATION.md).
CPU interval measures time between host frame completions. GPU interval
measures the spacing of consecutive completed GPU timestamps on that
queue. A missing neighbor gives no interval. These measurements include
gaps that a single frame duration can miss. Neither measures display
scanout or input latency. CPU and GPU work overlap.

The [13 December study](2026-12-13-interior-costs.md) identified recurring
long frames. We instrumented the same freezer view on ADAM-GPU in
private builds. In the D3D12 control runs, the 134 CPU frames above 30 ms had
a median wait of 3.76 ms and a median GPU duration of 18.94 ms. The
637 frames below 22 ms waited 1.63 ms and took 19.03 ms on the GPU.
Most of the extra time appeared in CPU work **after** the wait. A fixed
3,600-step integer loop often took about 15 microseconds immediately
after the wait on a slow frame and about 4 on a typical frame. Reported
processor speed did not explain the difference. This correlation is
specific to the worker.

Moving the wait before presentation reduced host intervals above 30 ms
from 134 to 14 of 776. The p95 submission interval stayed around 32.4 ms
and the p95 GPU completion interval rose from 28.86 to 29.36 ms.
Alternate wake strategies kept the host p95 between 32.34 and 32.69 ms.
A swap-chain latency cap of one raised the mean freezer frame duration
to 35.09 ms. We kept the original synchronization, buffering and power
settings. The probes and experimental wait modes are outside the build.

## Change and reproduction

Game `940fd20` changes submission order in the main opaque pass. Draw
the player separately before the room and keep the prop batches intact.
Inside the furnished room, submit the shell after the props to let early
depth tests reject hidden surfaces. Preserve the outdoor shell order.
Shadow, reflection and transparent draws retain their order. The change
does not reduce the scene, character detail or simulation rate.

Compare two builds of the same private Windows export. Replace only
the order of opaque submissions in `ExplorationPresentation.cpp`.
The measured trial used the pre-change file and the candidate compiled
against the same libraries, with runtime SHA-256 prefixes
`d5f9d6a7525a` and `f7d193c42200`. The export inventory prefix was
`bade67f865c9`, layout `f8f232ec5af3`. The game commit also includes
the editor's new surface picker. The timing pair isolates draw order.

- Use the RTX 2060 SUPER worker, driver 610.88, RelWithDebInfo,
  1920 × 1080, Medium, fixed clear weather at 21:00, no audio output.
  Use the main field and normal character package. These numbers do
  not estimate frame rate on ADAM-PC.
- In a disposable layout add a player marker at X/Z 14.95 / −2.68 for the freezer and 12.47 / 1.90 for
  the island. Set Y to 1.104 m and facing to zero. Use camera yaw −π/2
  and pitch 0.18. Use the hidden standalone
  runtime, totals only and no captures. Alternate baseline and candidate
  order. Compare two pairs per API for the freezer and four for the
  shelf. Discard the first 30 of 810 frames in each process.
- Pool samples within each row. All times are in ms. The last two
  columns count CPU intervals. 33⅓ ms corresponds to 30 frames per
  second. The timing runs and the image comparisons are separate.

| View and API | Frames each | GPU median | GPU interval p95 | CPU interval mean | CPU interval p95 | Over 30 ms | Over 33⅓ ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Freezer D3D12 | 1,560 | 19.69 → 18.74 | 29.65 → 29.15 | 22.31 → 21.23 | 33.88 → 32.66 | 411 → 342 | 140 → 28 |
| Shelf D3D12 | 3,120 | 17.51 → 16.62 | 29.93 → 28.83 | 19.40 → 17.98 | 32.60 → 31.13 | 381 → 202 | 64 → 4 |
| Freezer Vulkan | 1,560 | 20.85 → 20.04 | 23.26 → 22.49 | 22.33 → 21.63 | 23.25 → 22.49 | 1 → 0 | 0 → 0 |
| Shelf Vulkan | 3,120 | 18.54 → 17.85 | 27.98 → 20.69 | 21.03 → 19.48 | 28.28 → 20.68 | 18 → 4 | 5 → 0 |

Vulkan freezer intervals above **25 ms** increased from 2 to 23.
The candidate's spikes were in the first 120 frames. The p99 increased
from 23.71 to 28.41 ms. Keep the early frames in the reported sample.
The Vulkan shelf tail also varied across independent trials. An earlier
version showed a lower median GPU cost but a worse p95. Repeat the
comparison before predicting a percentile gain on other machines.

## Image and scene checks

An early version put the exterior shell last too. It changed doorway
trim during the wet walk by up to 7 channel steps on D3D12 and 15 on
Vulkan. Repeating each unchanged build reproduced the issue. Restricting
the shell change to the interior removed that difference.

For each API compare saved frames at the freezer, shelf, doorway, wet
walk, dry walk, dusty opening, and return from battle. Eleven of fourteen
pairs were pixel identical. D3D12 freezer and shelf and Vulkan shelf
differed by at most one 8-bit step per channel. Reports agreed outside
the asset loading section. These checks cover selected frames and scene
state. They leave other moments and temporal histories untested.
