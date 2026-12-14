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

## Integrated visual check

Repeat the seven standalone cases above on each renderer with the
integrated runtime and the same content. Compare against the control
from before the draw order change. Player, camera, animation, active
graphics settings and encounter state agreed for every pair. Eleven
of fourteen images matched exactly. At the D3D12 freezer and Vulkan
shelf the maximum channel difference was one. At the D3D12 shelf
it was three, with a mean absolute difference of 0.033 on the
0 to 255 scale. Both 1,716-frame replays returned to the field after
one cancelled encounter. The editor's
[starting view](2026-12-14-editor-startup.md#check-the-integrated-build)
was checked separately.

## Long intervals with the integrated runtime

The [station tool](../../../../../Games/PokemonCyberpunk/tools/review_station_pacing.py)
compared an instrumented control from before the draw order change
with the integrated executable. This covers several changes together.
Both used the same scene, character, settings, shaders and fixed input
at 1920 × 1080 Medium on ADAM-GPU. The tool checked the device,
camera, collected objects, visible stock and player geometry. Each
build rendered 810 frames twice per view with the order reversed
on the second round. Discard the first 30 frames from each process.
The tables pool 1,560 samples per cell.

Read earlier → integrated in ms. The last two columns count CPU
completion intervals strictly over the threshold, in ms. CPU p95 is
the 95th percentile of completion intervals. Median GPU measures
work on one frame. GPU interval includes time between frames.

### Back to back

| View | Median GPU | CPU p95 | GPU interval p95 | Over 30 | Over 33⅓ |
| --- | ---: | ---: | ---: | ---: | ---: |
| D3D12 Shelf | 17.31 → 16.43 | 31.47 → 30.36 | 29.16 → 27.89 | 112 → 80 | 7 → 1 |
| D3D12 Freezer | 19.44 → 18.60 | 33.41 → 32.56 | 29.60 → 29.33 | 343 → 356 | 82 → 37 |
| Vulkan Shelf | 18.30 → 17.48 | 21.22 → 20.52 | 21.26 → 20.53 | 2 → 2 | 0 → 0 |
| Vulkan Freezer | 20.66 → 19.54 | 23.37 → 28.17 | 23.38 → 28.30 | 2 → 16 | 0 → 6 |

Telemetry sampled software thermal limiting on the rendering GPU
45 times in 303 two-second readings. Its peak temperature was 84 °C.
The earlier draw order comparison also saw software limiting in 90
of 479 readings. These runs describe sustained use under those
conditions. They confound the rendering changes with changes in clocks.

### One minute of idle time before each launch

Repeat the same comparison with `--cooldown-seconds 60`. The
rendering GPU reached 79 °C. None of the 759 readings reported
software thermal limiting. Neither series recorded hardware thermal
slowdown at a sample point.

| View | Median GPU | CPU p95 | GPU interval p95 | Over 30 | Over 33⅓ |
| --- | ---: | ---: | ---: | ---: | ---: |
| D3D12 Shelf | 17.06 → 16.16 | 30.45 → 22.33 | 28.12 → 21.06 | 80 → 70 | 2 → 1 |
| D3D12 Freezer | 18.96 → 18.06 | 32.51 → 32.35 | 29.22 → 29.46 | 302 → 331 | 34 → 10 |
| Vulkan Shelf | 17.84 → 17.02 | 20.50 → 28.56 | 20.50 → 28.61 | 2 → 6 | 0 → 4 |
| Vulkan Freezer | 19.72 → 18.94 | 22.10 → 21.25 | 22.08 → 21.28 | 0 → 0 | 0 → 0 |

The lower median GPU cost held across both series. The D3D12 freezer
still spent more than 30 ms between CPU completions for 331 of 1,560
intervals in the cooled test, up from 302. Fewer went over 33⅓ ms.
A single cutoff would hide one side of that change.

On the Vulkan shelf, the revised build had 261 intervals over 25 ms
in the first cooled run and one in the second. The first run had a
median GPU duration of 16.93 ms for those long intervals and 16.97 ms
for the others. Median present time was 1.78 and 4.10 ms respectively.
On the Vulkan freezer the unusual run was the second sustained one.
It had 328 intervals over 25 ms, versus one in the first run. Keep
the outliers. The next trace should separate CPU submission, scheduling
and waits on both APIs while reproducing the same camera and input.
Nothing here establishes which of them caused the interruptions.
