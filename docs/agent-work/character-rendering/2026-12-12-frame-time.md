# Character frame time and coverage on 12 December 2026

Keep the station's published model. The largest cost in the close review
came from shading the same character twice. Smaller gameplay meshes gave
up visible strands for much smaller gains.

## Scope

ADAM-PC, Windows, GeForce GTX 1070, RelWithDebInfo, 1920 × 1080 High.
The [game replay](../../../../../Games/PokemonCyberpunk/docs/TEST_PLAN.md#hair-silhouette-and-frame-time)
loads the same local V004 publication for the player and allied trainer.
The GLB SHA-256 starts with `3fed3e66bcb413cd`. The baseline was engine
`2e6beeb` with game `92bda15`. The comparison included engine changes
through `2fc1463` and the game's opening depth and effect sampling changes.
It predates the separate weather and projected detail checks.

The normal opening and the diagnostic sunset close-up use different cameras.
The normal shot moves off the trainer at frame 1043. The review stays
close through the gesture. Its detail changes at tick 1024. The field
and the trainer in the normal timed window used the gameplay level.
All runs retained 85 groups, 3,529 guided feathers and the same clips.

## What the passes cost

We held the field at frame 109 and the diagnostic close-up at 1041.
After settling, we timed 200 frames per view. We checked one camera
and pose signature and the same triangle count throughout each hold.
The instrumented build split the GPU draws by material and role.
Pass times are inclusive medians in milliseconds. Parent and child
medians need not add up.

| Original pass or draw | D3D12 field | Vulkan field | D3D12 close | Vulkan close |
| --- | ---: | ---: | ---: | ---: |
| Surface draws in `contact-depth` | 7.95 | 9.84 | 10.27 | 10.90 |
| Scenery | 5.78 | 6.36 | 3.83 | 4.34 |
| Foliage | 0.07 | 0.11 | 0.16 | 0.20 |
| Actors | 2.00 | 3.37 | 6.28 | 6.32 |
| Hair within actors | 0.85 | 1.30 | 4.15 | 3.97 |
| Clustered lighting | 4.73 | 6.31 | 2.42 | 3.41 |
| Later `geometry` pass | 2.90 | 3.91 | 56.27 | 71.79 |
| Hair in that pass | 1.15 | 1.65 | 37.90 | 48.56 |
| Clothing and accessories | 1.30 | 1.71 | 15.51 | 19.09 |
| Skin and eyes | 0.11 | 0.16 | 2.90 | 4.23 |
| Whole frame before | 33.94 | 40.83 | 80.31 | 99.64 |
| Whole frame with reuse | 31.61 | 36.73 | 25.31 | 28.41 |

Forcing the gameplay hair into that same close shot reduced the original
frame to 72.59 and 87.30 ms. Reusing the primary surface preserved all
1,307,052 close triangles, including 921,337 in the hair. Field geometry
remained at 849,732 triangles with 464,017 in the hair.

The primary surface now carries neutral reflection response and facing
through clustered lighting. This keeps the forward receiver offset on
two-sided cards when the environment has tuned reflections. A view with
no local lights still needs those values. Mismatched active tuning and
specialized materials retain their existing draw paths. See the
[composition tests](../../../tests/TestSurfaceComposition.cpp).

The game used to clear the arena depth on every opening frame. This
forced another actor draw even before the first particle appeared.
The game now samples the opening effects once. It can skip that clear
when the sample is empty or wholly outside the camera and no move effect
is active. The normal opening retained all 440 effect-bearing frames.
In the diagnostic close-up all 90 such frames in the timing window
had effects outside the camera. A separate comparison enabled and
disabled draw rejection in the normal opening. All 488 full images
around the four throws matched byte for byte on each API.

## Moving views

We ran the ordinary runtime four times per build, API and view, reversing
build order on successive pairs. This gives 48 runs with timing enabled
and no image readback or pose logging. The field used frames 61–330.
Both battle views used 961–1160 after drawing resumed at 925. All 10,720
measured frames passed the [fixed-window checks](../../VERIFICATION.md#replay-frame-times).
The profiler dropped individual
spans during startup outside the windows. Asset bank peak was
734,440,691 bytes. That counter includes shared resources and excludes
driver allocations.

Each entry is the median of the four run statistics in milliseconds.
CPU frame time includes waits and presentation. The improvement in the
review camera does not predict the cost of a regular encounter.

| View | GPU median before → after | GPU p95 before → after | CPU p95 before → after |
| --- | ---: | ---: | ---: |
| D3D12 field | 36.48 → 34.43 | 38.39 → 35.96 | 52.97 → 50.81 |
| Vulkan field | 43.51 → 39.98 | 45.55 → 41.88 | 46.61 → 42.94 |
| D3D12 opening | 30.46 → 29.63 | 40.26 → 31.42 | 45.48 → 36.04 |
| Vulkan opening | 37.95 → 35.07 | 49.61 → 38.49 | 50.88 → 39.51 |
| D3D12 close-up | 71.81 → 26.26 | 82.21 → 27.60 | 84.04 → 33.80 |
| Vulkan close-up | 94.29 → 30.06 | 109.63 → 32.50 | 110.71 → 33.81 |

All six views still exceed the 16.67 ms target. Scenery takes most
of the field's primary surface draw time. Shadows and clustered lighting
remain substantial. Inspect CPU recording separately on D3D12.

## Moving edges

We checked 208 field frames, 145 diagnostic close-ups and 18 frames of
the normal opening per API. The clear-weather comparison found identical
character coverage, hair coverage, draw IDs, animation traces and hashes
of velocity and evaluated material inputs. The hashes exclude the new
composition markers. The largest hair color change in the field was three
8-bit steps on D3D12 and four on Vulkan.

We extended the [crown check](../../CHARACTER_RENDERING_ROADMAP.md#full-hair-silhouette-in-motion)
to all 145 close frames at 3840 × 2160. The reference uses the revised
renderer. It is a second rasterization at a different resolution, with
its own temporal history. We averaged four output pixels for color and
counted coverage if any of the four IDs belonged to hair.

| Close-up result | D3D12 | Vulkan |
| --- | ---: | ---: |
| Visible hair samples at 1080p | 8,925,956 | 8,808,858 |
| Samples changing by at least 8 in any channel | 55 | 42 |
| Mean absolute RGB error against 4K before → after | 8.89 → 8.82 | 9.24 → 9.17 |
| Error increased by at least 8 | 14 | 13 |
| Error decreased by at least 8 | 10 | 5 |
| Strong single-frame dark samples before → after | 18,092 → 18,106 | 18,952 → 18,963 |
| Remaining dark samples covered at 4K | 16,743 / 18,106 | 17,678 / 18,963 |
| Same count at the sides | 9,384 / 9,982 | 9,924 / 10,629 |

The sides track the outer quarter on each side of the current hair
bounds, below the top quarter. This approximates the side locks.
The largest color change on each API occurred at (918, 97) on frame
1090. All four high-resolution pixels showed hair. The earlier color
was closer by 15.8 mean RGB steps on D3D12 and 18.3 on Vulkan.
Keep the narrow edge filter. Broad suppression would risk erasing genuine
motion.

## Geometry trials

The [offline tool](../../../tools/character_fidelity/README.md) reduced
separate copies. Protected geometry included the coat simulation and
the body surfaces used for contact. The retained skin weights, joint
peaks and connected pieces survived the guarded reduction. The first
trial lost whole pieces when only peak vertices were locked. We discarded
it and protected full faces before collecting the following comparisons.

These single runs came from the earlier composition build, before the
final shadow bias correction. We bracketed the four trials with original
runs and compared each API to its own unmodified field replay. The
baseline row uses the mean of the two original medians. Mask difference
counts pixels belonging to hair in only one run, divided by the union.
The last column uses that union and a change of at least eight in any
RGB channel. Percentages list D3D12 then Vulkan.

| Field variant | Hair triangles | D3D12 median ms | Vulkan median ms | Mask difference | Hair color difference |
| --- | ---: | ---: | ---: | ---: | ---: |
| Published | 464,017 | 33.80 | 39.64 | — | — |
| Hair target 55% | 259,695 | 33.79 | 38.41 | 2.86% / 2.83% | 10.13% / 10.10% |
| Hair target 35% | 169,968 | 32.39 | 37.77 | 5.88% / 5.77% | 23.89% / 23.79% |
| Hair and outfit target 35% | 169,968 | 32.35 | 35.23 | 5.88% / 5.77% | 23.89% / 23.80% |
| Hair and outfit target 15% | 124,697 | 31.85 | 34.72 | 8.58% / 8.55% | 34.38% / 34.41% |

The last copy also reduced the unused close level. No reduced variant
was published. Run matched motion, fit and contact checks before considering
a different mesh for the game.

We also tried reordering indices in a separate copy. This preserved
vertex numbers, oriented triangles including repeats, skinning data and
all four clips. We verified 118 reordered primitives. Three runs per
variant, API and view gave the following median GPU times in ms.

| View | D3D12 original → reordered | Vulkan original → reordered |
| --- | ---: | ---: |
| Field | 34.82 → 34.10 | 40.27 → 39.09 |
| Close-up | 26.63 → 25.89 | 30.45 → 29.35 |

Coverage and draw IDs matched. Order can still affect which triangle
wins a depth tie. On both APIs, 142 of 145 close frames had different
velocity hashes and all 145 had different material hashes. In the field
the velocity hashes differed in 19 frames on D3D12 and 17 on Vulkan.
The material hashes differed in 44 frames on each. These are counts of
frames with at least one change. Keep index reordering opt-in.

## Weather and effects

The arena can still clear depth for an active particle draw. If weather
then reads that depth it loses the scenery that would normally hide it.
Rain and dust now request the completed primary depth for the same
camera and surface size. The renderer falls back to capturing live depth
when a matching surface is unavailable. Probe and planar captures cannot
supply the primary snapshot.

We repeated the three moving comparisons in heavy rain. In the normal
opening, changes of eight or more in any channel remained in the
background at frames 1080, 1129 and 1150, during active effects.
Across all 18 sampled frames those pixels accounted for 0.117% on
D3D12 and 0.118% on Vulkan. No sampled character pixel in that view
changed by eight or more. Both APIs retained the same character mask,
motion and material hashes. Keep a weather check during active effects
even if clear-weather images agree.

## Repeatability

As a control, we repeated the 208-frame field comparison with the
same executable, assets and renderer. We ran one repeat on D3D12 and
three on Vulkan for each weather setting. All eight comparisons had
identical character coverage, draw IDs, velocity and material hashes.
D3D12 had no hair pixels differing by eight or more in any channel.
Vulkan had between zero and 192 such samples in clear weather and
between 21 and 226 in heavy rain, out of 361,828 per comparison.
The cause of that color variation is unresolved. Check repeated
controls when evaluating small differences on a turn.

## D3D12 draw preparation

The field prepared a median 2,542 sets of lighting and texture inputs
per frame. Two instrumented runs per build timed the work inside those
calls. Comparing the exact bytes sent to the GPU reduced comparison
time from 6.56 to 1.48 ms. Looking up fallback textures once per draw
cut descriptor setup from 4.09 to 0.46 ms. Reusing the white input
within its resource scope cut wet and cloud table setup from 1.46
to 0.22 ms. The renderer still resolves the table with the current
cloud and sunlight inputs.

We then removed the extra timers and ran four pairs over frames
61–330. This comparison starts after the surface reuse and weather
changes. Values are medians of four run statistics, in milliseconds.

| Measurement | Before | After |
| --- | ---: | ---: |
| CPU field view | 34.00 | 23.53 |
| CPU field view p95 | 47.72 | 37.23 |
| CPU frame setup wait | 0.04 | 9.42 |
| CPU whole frame | 35.69 | 34.23 |
| CPU whole frame p95 | 49.91 | 48.74 |
| GPU whole frame | 34.49 | 34.26 |

A faster CPU can reach the next GPU wait sooner. The extra headroom
did little for the GPU limit. Across the field, opening and close-up
in clear weather and heavy rain, the 742 D3D12 frame comparisons
matched character and hair coverage, IDs, motion and material hashes.
No character pixel changed by eight or more in any channel.

## Camera and detail

A separate profile calibrated all 85 groups to a 1080-pixel-high view
with a 45° vertical field of view. The original switches at 2.5 m with
an 8% band. The [optional selector](../../GLTF_SCENE_ASSETS.md#skinned-detail-selection)
uses projected size at the head and the same band. One early version
forced full detail behind the eye. The corrected version uses distance
there. We compared all 3,492 recorded D3D12 selections against a
separate calculation from the camera, actor and head transforms.
The groups agreed throughout. Only submitted views were sampled during
fast-forward.

| Height | Field | Normal opening, first full tick | Close-up, first full tick |
| --- | --- | ---: | ---: |
| 720 | Gameplay | None | 1029 |
| 1080 | Gameplay | None | 1020 |
| 2160 | Gameplay | 1002 | 998 |

In the 1080p close-up, the published profile switches at tick 1024.
Both APIs showed motion and material differences only in the four
frames using different levels. The geometry selector does not determine
visibility. At 2160p the normal opening retained full detail even
after the head moved beyond the left edge of the screen at tick 1043.
A partially visible character can still need fine detail. Measure
the cost of those draws separately before adopting the profile.
Keep the published distance rule.
