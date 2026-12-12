# Character rendering roadmap

Wes V004 is the first production character used to qualify this work. The engine owns import, deformation, material evaluation, texture residency, cloth, and capture. Pokémon Cyberpunk owns Wes's mesh revisions, maps, slot assignments, fit data, and clip bindings. The existing V004 Phlosion trial is the performance and regression baseline. The current Unreal V004 is the initial visual reference.

A face or outfit revision can proceed during engine work. Track each source revision by hash and keep slot roles and the rig stable where the art permits. Face shape changes call for a new eye, lash, hairline, and neck fit review. New garment geometry calls for a fresh coverage, pin, and collision pass. A new skeleton changes the animation qualification, and a switch from cards to strands changes the hair renderer milestone.

## Current scope on 12 December 2026

Pokémon Cyberpunk uses the V004 send-out model for both the player
and the ally trainer in the authored station. The Colosseum reference
keeps its recovered characters. See the game’s [active bindings](../../../Games/PokemonCyberpunk/docs/EDITOR_SCENE_MODEL.md#character-review)
for the private package and override rules. The results below span several
earlier revisions. The field-only clip indices, eight-section comparisons
and 85-group guide tests describe their respective inputs.

The [frame time study](agent-work/character-rendering/2026-12-12-frame-time.md)
measures the regular opening, a close-up of Anim22 and the field replay.
Reusing the primary opaque surface saved the most time in the close-up.
Keep the published mesh and draw order. The [motion review](#full-hair-silhouette-in-motion)
and [earlier GPU measurements](#field-and-send-out-gpu-time) isolate the
impact of the temporal filter. Earlier backlit tests used 1080p and
1440p. The sharp recoil clip and its camera were private tests.
Both remain outside the regular game. Use existing clips for
further checks and keep new content separate from renderer qualification.

The [station follow-up](agent-work/lighting-foundation/2026-12-12-station-costs.md)
cut sun shadow cost while preserving the hair coverage path. The regular
opening and field still miss the 16.67 ms frame budget on ADAM-PC.

Production sign-off still requires a repeatable skeletal publish and
reimport workflow, matched field and battle budgets and final costume
fit. Test each new default revision in a relocated game package.
The standard renderer retains the [deterministic hair mask](#hair-edge-reconstruction).

See the [remaining work](ROADMAP.md#character-review) for the next visual
check. The [capture protocol](#pass-1-capture-protocol) uses prepared project
inputs. The sections following the milestones record individual experiments
and the limitations of each pass.

## Milestones

| Pass | Engine work | Acceptance |
| --- | --- | --- |
| 1. Repeatable baseline | Record the loaded asset and resolved camera, capture controlled pose and motion views, and pin the paired Unreal reference. Use the same source revision, animation sample, framing, and render conditions for a comparison. Record the native viewport, upload and residency costs, and frame times for the normal game separately. | Front, side, rear, portrait, and locomotion views can be reproduced. The report identifies which pairs share geometry, pose and lighting and which are production-version reference images. |
| 2. Skeletal import and publishing | Extend the existing glTF scene, Forge, and preview paths for the required skeletal payload. Preserve slot identity, weighted normals and tangents, UVs, skinning, and named clips. Use validated joint palettes and geometry LODs to meet the measured budget. | A single reviewed asset revision can be previewed, cooked, reimported, and used in field and battle. Close-up hands, wrists, shoulders and face render correctly across bind pose, walk, run, and a battle gesture. |
| 3. Character materials | Start with two-sided masked cards, back-face normal handling, and consistent coverage across color, depth, motion and shadows. Qualify coverage-aware mips and character texture residency with the full-resolution hair sources. Add the material inputs needed for the actual Wes skin, eyes, fabric and metal. | The hair silhouette is stable at gameplay distance and in motion. The close-up retains the correct fringe, lashes, gold iris, cloth detail, and hardware highlights at a measured memory and frame-time cost. |
| 4. Garments in motion | Support lined and masked garment surfaces. Add pinned cloth sections with authored travel limits and body collision. Feed simulated positions into the existing color, shadow and motion-vector paths. | The current two coat tails clear the body, swing on turns and runs, and settle after stopping. The final outfit goes through the same checks with its own pins and colliders. |
| 5. Default player rollout | Bind the approved revision in the regular game project and make the editor, field and battle use reviewed assets from the same revision. Qualify the relocated Windows package and compare against the current game baseline. | D3D12 and Vulkan pass the matched views, playable motion, and resource checks. The regular launcher and editor both resolve the recorded model revision. |

Two-sided masking and large texture payloads are independent engine changes with separate acceptance checks. Wes's near-million-vertex Unreal source and the optimized Phlosion trial are both useful reference points. Qualify the visible result and measured render cost before choosing the cooked mesh and texture budgets.

## Wes V004 materials and residency

The native scene importer preserves the glTF two-sided setting. Masked materials use coverage-preserving mips and retain expressly single-level samplers. A texture dimension limit selects a smaller mip from the same source asset before memory admission. For masked base colors, the reduced base level preserves the source coverage at the authored cutoff. The mip filter also weights linear RGB by texel opacity. Transparent texels can no longer bleed their color into visible strands during this filter. The Wes review checked 86 filtered mip levels across nine masked surfaces. Alpha bytes and retained texture storage matched the previous build. The original asset remains the input for full-resolution review. Use `GltfSceneLoadOptions::maxTextureDimension` to select the longest retained side and `maxTextureBytes` to bound decoded base-image storage. Layered material packages use their own admission path.

The six Unreal hair materials use a smooth opacity ramp from 0.15 to 0.62 followed by DitherTemporalAA. The lash materials use a 0.33 mask cutoff. Phlosion's current review uses a hard mask with coverage-preserving mips. A temporal coverage path with camera and deformation history is still needed to qualify hair edges against the Unreal render in motion.

The native metallic-roughness path supports dielectric reflectance from the glTF index of refraction. It plugs into the existing standard surface, forward and reflected lighting. For this model, the reference graphs give normal-incidence reflectance of approximately 0.0132 for the hair and 0.0256 for the head and torso. Project-specific shader implementations must read the native draw input and be rebuilt with the corresponding editor. [Khronos IOR extension](https://raw.githubusercontent.com/KhronosGroup/glTF/main/extensions/2.0/Khronos/KHR_materials_ior/README.md)

The same 720p, 120-frame orbit was captured with the original 4K hair sources and at 1024 and 2048 import caps. The 1024 crop averaged less than one 8-bit color step of absolute difference from the full-resolution crop. On ADAM-PC, 1024 retained about 102 MiB of decoded model textures including authored coverage mips. Full resolution retained about 582 MiB, exceeded the regular game's shared asset bank, and was qualified with a separate preview bank. D3D12 retained approximately 441 MiB and 921 MiB of world data across the two viewport runs. Those viewport metrics measure all retained world resources. A shipping game budget calls for separate field and battle measurements.

## Wes V004 motion checks

The field controller resolves exact Idle, Walk, and Run clip names when the model provides them. For Wes V004 they resolve to indices 1, 3, and 2. The recovered Colosseum model still uses its original indexed clips. Hidden input replays on ADAM-PC reached each named clip with D3D12 and Vulkan in the playable Colosseum reference scene and the approved Outskirt Stand layout. The station replay uses the existing battle cast and starts directly in the field. Its shared asset bank retained about 667 MiB with V004 and 505 MiB with the recovered character. V004 carried about 123 MiB of geometry. Its six hair materials account for 921,337 of 1,307,052 triangles. Skinned LOD groups now select the level once from the primary camera for color, surface data, motion and auxiliary views. The Wes review uses the same animated head anchor for all eight hair sections. Production rollout also calls for a reviewed battle gesture and cast binding.

A hidden field replay in Outskirt Stand recorded 150 frames at 960×540 with the High preset after 30 warmup frames. With the recovered character and V004 respectively, ADAM-PC host frame p95 was 20.8 and 26.8 ms in D3D12, and 17.5 and 27.9–28.1 ms across two Vulkan comparisons. The field measurements include the approved environment and frame submission. They use the same existing battle cast and omit screenshot readback.

Cache the bind-space bounds of each primitive for the joints that influence it, then transform those bounds per pose. In two matched D3D12 Wes orbits on ADAM-PC, the viewport CPU p95 went from 13.2–13.3 ms to 1.4–3.1 ms. These figures apply to the hidden asset preview. The field and battle retain their own performance checks.

Set `PHLOSION_ASSET_PREVIEW_TEMPORAL=1` when reviewing native skinned assets in the Pokémon Cyberpunk editor. The preview reuses the renderer's camera jitter, surface capture, motion vectors, and temporal reconstruction. It resets history on clip changes, seeks, loops, and camera cuts. In a 960×960 close-up, both native renderers accumulated valid history from animated meshes. In two D3D12 runs on ADAM-PC, the 960×960 viewport GPU p95 went from 9.0–9.7 ms with the hard mask to 14.1–14.7 ms with temporal reconstruction. Those runs omitted readback and PNG encoding. The feature is opt-in for capture and review.

The same 48-frame close-up was also captured with an adjusted deterministic mask. The three lash materials used their authored 0.33 cutoff. The six hair materials used 0.385, the midpoint of the authored smooth opacity ramp. This comparison isolates silhouette changes from texture and camera changes. The Unreal material's per-frame coverage, cross-pass depth consistency, and motion stability still need their own qualification. A D3D12 Movie Render Pipeline close-up used the converted Phlosion camera and the corresponding Idle sample at 0.80 seconds. It establishes a useful appearance reference under each studio setup. Use shared lighting and exposure for comparisons of skin, eye, and shoulder hardware response.

## Skinned detail for Wes V004

The full source has 1,307,052 triangles. The compact hair variant brings the same model to 524,522 triangles, with 138,807 triangles across the eight hair sections. The skeletal bind data, four animation clips, 53 image payloads and every non-hair draw were checked against the source. Every vertex retained by the reducer uses the original vertex attributes. Portraits retain the full mesh. The eight hair groups share the animated `WesHead` anchor. An 8% distance band prevents repeated switches as the camera hovers near a threshold. The field and review cameras own independent histories.

On ADAM-PC, D3D12 and Vulkan selected the expected geometry in both directions during continuous, fixed-step Qt camera moves with temporal reconstruction. Hidden replays in the approved Outskirt Stand ran with 524,522 player surface triangles on both APIs. The combined asset holds both levels in memory and adds about 18.2 MiB of geometry to the full source. The separately measured compact-only asset saved about 69.6 MiB of geometry. Host frame timings varied across three repeated runs per renderer. Measure runtime submissions, asset residency and GPU frame time separately before choosing the production profile. Three matched Ubuntu Vulkan runs at 960×540 in Outskirt Stand compared full and balanced detail. Balanced submitted 35% fewer player triangles and reduced host frame p95 from 14.87–14.93 ms to 13.26–13.68 ms. Its combined source retained another 58.1 MiB.

A held-pose dolly compared full, compact and border-preserving geometry through the same Neutral Studio rig on both renderers. Moving the nominal compact switch from 2.5 m to 3.25 m reduced mean RGB error in the visible head crop from about 9 to 7.6 channel steps. The 3.25 m compact profile still reached 524,522 triangles in the approved field scene. The balanced profile reached 849,732 triangles in the approved field scene and added about 58.1 MiB to the full asset bank. Its head crop was about 2 channel steps from full detail with temporal history already accumulated. On the first frame after the 2.5 m switch, the error was 6.6–6.8 channel steps. It returned to about 2 channel steps after 12 frames.

A private experiment carried the previous pose across compatible mesh levels that use the same skin and material. At the first outward switch in the held-pose review, balanced detail dropped from 6.6–6.8 to 1.2 channel steps of error. Compact detail dropped from about 9 to 3.1 channel steps. Both results held on D3D12 and Vulkan. On the Run clip, one paired dolly per API reduced the balanced transition from about 7.5 to 1.4 channel steps moving outward and from 6.6–6.8 to 2.4–2.5 moving inward. Both inward runs matched the full reference by the third frame after the switch. A second outward Run capture started behind Wes and turned in the opposite direction. The final review asset reduced the first visible head-region error from 5.22–5.25 to 0.89–0.91 channel steps across D3D12 and Vulkan. The reviewed profile now enables this behavior with `preserve_motion_history` on each group. The importer requires one opaque or masked skinned primitive per level, the same skin and material, and matching mesh placement without independent mesh-node animation. Asset Parts reports the group setting. Tests exercised separate actor histories and camera resets. The native Run capture and Outskirt Stand replay verified the supported path on D3D12 and Vulkan on ADAM-PC. The native Vulkan field replay also passed on ADAM-GPU.

The initial trials paired `PHLOSION_OUTSKIRT_WES_GLB` and `PHLOSION_OUTSKIRT_WES_LOD_JSON` to choose a private GLB and profile. Today the station loads its published pair by default. For experiments, follow the [current override rules](../../../Games/PokemonCyberpunk/docs/EDITOR_SCENE_MODEL.md#character-review). The [projected size trial](agent-work/character-rendering/2026-12-12-frame-time.md#camera-and-detail) is optional. Field startup requests the same import variant it draws. Three paired Ubuntu runs with the balanced source each avoided a rejected default-profile load and 165,187,784 bytes of duplicate input reads. All six runs used 849,732 player triangles and the same measured resident asset budget.

## Native preview lighting and material inspection

The native glTF preview responds to Source Bridge, Neutral Studio, Albedo-biased, Grazing Check and Authored Stage. The studio, grazing and authored-stage rigs use directional self-shadows when the renderer has its shadow resources ready. Source Bridge provides the earlier camera-relative preview. Authored Stage uses the game's noon lighting. Capture lighting and material views separately to identify what changes a reflection or surface color. The visible Material view uses the active renderer's diagnostic outputs. `--pose-time`, `--lighting` and `--material-view` give the motion capture runner repeatable inputs.

Asset Parts exposes the imported shading, opacity and face modes, alpha cutoff, roughness, metallic factor, dielectric reflectance and texture roles. `--parts` includes the same data in a hidden capture receipt. For this review it identifies nine masked materials, including six two-sided hair surfaces and three lash materials. The reviewed coat tails are opaque and two-sided. The LOD Group rows show each anchor, switch distance and level. The `--parts` receipt also records the triangle count for each level.

The glTF importer accepts neutral constant `KHR_materials_specular` color on lit materials at default specular strength. Color scales dielectric F0 from the default or authored IOR and preserves grazing response. The remaining specular extension inputs require renderer storage for independent grazing strength, color or textures. The authored Wes reflectance can therefore be transferred as a neutral Specular Color with default IOR. The 46-slot transfer stayed within one 8-bit channel step in matched Phlosion D3D12 and Vulkan portraits. [Khronos glTF Specular](https://raw.githubusercontent.com/KhronosGroup/glTF/main/extensions/2.0/Khronos/KHR_materials_specular/README.md)

## Wes V004 face and eye surfaces

The native authoring material supplies a 2K head normal at strength 0.60.
The V004 face review carries that normal at 1024 pixels with the original
strength. Head and torso roughness use the authored 0.56. The review uses
256-pixel source normals at strength 0.38 on the two iris materials and
roughness of 0.37 on the irises and 0.14 on the corneas. The authored
complexion and gold iris base colors, geometry, rig, animation, hair, and
coat weights are preserved. Rebind the cloth profile to the exact new GLB
hash after checking the geometry and rig for identity.

The three normal maps add 4.5 MiB of decoded base-image data and use the
existing normal and roughness shader path. The 1K head and two 512-pixel
eye maps exceeded the preview's 128 MiB decoded-image limit. A 384-pixel
eye map gave the same fixed frontal portrait as the 256-pixel variant.
Use the capture runner to compare the same rig, pose, exposure and camera
in studio and albedo views. Run clear noon in Outskirt Stand and use a
dedicated close-up in the live battle renderer to check lighting on the
same revision. The battle review has an adapted trainer attachment and
preview camera. The regular battle cast retains its existing assets.

The review qualifies the authored texture transfer and the basic lit
surfaces. The source skin scattering and layered cornea, and a match
against the fully shaded source under identical lights, are open.

## Hair edge reconstruction

A shader experiment applied the authored smooth ramp to the six hair materials and matched all 6,272 sampled color, surface and motion coverage decisions on D3D12 and Vulkan. In a held-pose check, changing the mask phase roughly doubled the variation in the affected pixels. The two-pass blend with an opaque core also increased variation with the current temporal resolver. The normal renderer keeps its deterministic mask. A production soft edge needs coverage-aware history that can distinguish a temporarily missing strand sample from newly uncovered background. A static comparison and a 16-frame Run orbit compared the midpoint hard mask, a texture-authored ramp, and texture-space dithering. The midpoint had the lowest mean moving edge error on both APIs against a matched 2× spatial capture of the same source. The two texture variants remain private experiments.

## Coat-tail collision input

A 30 Hz sample of the reviewed source through the engine pose sampler found no lower-tail crossings in bind pose. The left tail crossed the trousers in 29 of 30 Idle samples. Both sides crossed the trousers in Walk and Run, and the tails crossed each other in two Run samples. These are strict triangle crossings in the reviewed GLB below the upper 60 mm of the attachment, measured at the sampled times. They establish clip and fit checks for the cloth pass. Fixed clearance offsets and unconstrained per-vertex push-out moved intersections or stretched the mesh. The pinned proxy experiment also left most crossings in place and stretched edges. Use the clip and location data to qualify collision and deformation before mapping simulated positions to the authored jacket.

Build `PhlosionSampleMeshClearance` from a configuration with engine tests enabled. The [mesh clearance runner](../tools/character_fidelity/check_mesh_clearance.py) uses the engine's actual sampled positions and orientation-independent triangle bounds. Run it with NumPy or pass Blender's executable to use its bundled Python in the background. It reports strict crossings, sampled clip times and the bounds of the affected faces in `clearance.json`. Input hashes and sampled data are kept alongside it. A profile lists exact scene node and animation names. `exclude_top_m` omits triangles intersecting the top of the subject at bind pose. Add `blends` to sample two named clips at matching normalized phases and explicit blend weights. The report records both clip times, the weight and the peak crossing pose. To replay exact field poses, launch the Outskirt runtime with `--pose-trace=<path>` alongside an input replay. Copy its JSON Lines rows into `sequences[0].poses` and give the sequence a unique `name`. Rows contain the rendered frame, base clip and time, plus the target clip, time and weight when a crossfade is active. The audit reports the frame number at peak contact. The trace supports field locomotion without animation override layers.

```json
{
  "schema": "phlosion-mesh-clearance-v1",
  "samples_per_second": 30,
  "clips": ["Idle", "Walk", "Run"],
  "blends": [
    {"name": "Idle to Walk", "base": "Idle", "target": "Walk", "phase_samples": 24, "weights": [0.25, 0.5, 0.75]}
  ],
  "pairs": [
    {"subject": "Wes draw 49", "against": "Wes draw 8", "exclude_top_m": 0.06},
    {"subject": "Wes draw 50", "against": "Wes draw 8", "exclude_top_m": 0.06}
  ]
}
```

```powershell
python tools/character_fidelity/check_mesh_clearance.py `
  --sampler $PhlosionSampleMeshClearance --blender $BlenderExe `
  --source $WesV004Glb --profile $CoatClearanceProfile --output $ClearanceDirectory
```

### Authored coat fit review

The V004 review asset contains two named coat fit controls and three editable correction tracks for Idle, Walk and Run. The tracks affect the coat-only joints below the attachment. The pants, exposed body and attachment vertices matched the original sampled positions. The original `Anim22` cinematic also matched. The fit handles the reviewed locomotion with authored curves. Dynamic cloth response and the cinematic remain separate work.

| Native audit | Poses | Poses with crossings before | Poses with crossings after |
| --- | ---: | ---: | ---: |
| Idle | 60 | 59 | 1 |
| Walk | 60 | 29 | 13 |
| Run | 34 | 24 | 7 |
| Idle to Walk | 240 | 122 | 23 |
| Walk to Run | 240 | 78 | 31 |

The crossfade audit used different phase and weight samples from the fitting pass. It counts any strict triangle crossing among the reviewed coat panels, trousers and exposed body below the upper attachment exclusion. In 106 poses recorded by the actual keyboard replay, 87 affected frames became 22. An analog replay with a turn and gradual stop went from 67 to 14 affected frames, including one newly detected coat-to-coat triangle pair in the fitted version. The reviewer should assess remaining contacts and garment shape in the visible motion before selecting the default asset.

A separate four-control cinematic test reduced the number of affected `Anim22` poses from 265 to 125 out of 291 and reduced total strict triangle pairs from 154,160 to 51,132. The study allows local edge stretch and still has substantial contact. The gameplay review uses the original cinematic track.

### Publishing hand-edited coat curves

The two fit controls import into Blender as animated bones. The reviewed Blender export combined Wes's joint palettes into a single 607-joint skin and dropped standalone IOR metadata. Phlosion currently admits up to 128 joints per skin. The ordinary full Blender export therefore needs a separate skinned asset publishing pass.

For a change to one linear translation track, use [Transfer GLB Translation Track](../tools/character_fidelity/transfer_glb_translation_track.py) with the original Phlosion GLB and the Blender-edited GLB. Keep the control's name, bind transforms and key times. In Blender’s glTF export, enable animations, set Animation Mode to Actions, turn off Always Sample Animations, and keep +Y Up enabled. Use the original interpolation and export key times. The tool creates a new GLB that keeps the original mesh, skin palettes and material data.

```powershell
python tools/character_fidelity/transfer_glb_translation_track.py `
  --base $OriginalGlb --edited $BlenderExport --output $ReviewGlb `
  --clip Run --node "Coat Tail Fit Left"
```

The native sampler verified a Blender key edit propagated through the left tail while the right tail, body, trousers and the other clips retained their original sampled positions. All 46 native material records matched. New timing, rotation keys and altered skin weights need their own publishing work.

## Live coat cloth in Outskirt Stand

The V004 field review uses live simulation for both coat tails. The existing Idle,
Walk, and Run fit curves supply the moving rest shape. A world-space
`ClothPatch` advances at the fixed gameplay step with interpolated targets when
rendering skips a tick. The 385-particle patch keeps 100 points at the waist
attached to the animated coat. It uses 2,057 authored links and 24 animated
capsules from the reference garment. The tails keep some momentum during quick
turns, settle after stopping, and respond to the local outdoor wind.

Pokémon Cyberpunk maps simulation offsets to 55 weights in the two coat skin
palettes. The field renderer uses the deformed pose for the visible surface and
its auxiliary views, including depth, shadows and velocity. The rest of Wes uses
the regular skeletal pose. The coat profile also pairs skin weights from the two
rear slit edges. A small lateral clearance lets the two tails move together and
reduces contact between them during sharp turns. The selected profile checks
that correction against the leg capsules and shortens it when clearance is
limited. The field review pairs the versioned cloth profile with the exact V004
GLB. Set `PHLOSION_OUTSKIRT_WES_CLOTH_JSON` to the prepared
profile for test runs. The export helper verifies the model hash and stages both
files together. A new garment or a reweighted coat needs a fresh profile.

The `PhlosionClothPatch` contract checks pins, inertia, travel limits, body
contact, resets, determinism and fixed-step catch-up. For a visible clearance
check, record the game's `--pose-trace` with cloth enabled and reuse each
frame's `skin_offsets` in a `phlosion-mesh-clearance-v1` sequence. Compare to
the same animation samples without those offsets. Check the two tails against
the trousers and against one another. The Unreal reference still supplies the
garment-authoring comparison. General self-collision, an editor for assigning
cloth weights and capsules, and a battle cloth profile are still open.

## Wind on Wes in Outskirt Stand

The field player samples the same wind direction, gust velocity and building
shelter used by the outdoor scene. The coat patch turns this sample into force
and preserves its waist pins and travel limits. Entering an interior clears
outside wind and resets character secondary motion.

The Wes V004 wind review adds three named hair controls under the existing
head joint. The scalp holds full head weight and the tips blend into those
controls on both hair detail levels. Only the hair uses the added skin. The
game applies a fixed-step damped response to the bound joints before drawing
the character. The existing skinning path shares that pose across color,
depth, shadows and motion. This field implementation uses no extra render
pass and does not require a GPU wind readback.

Set `PHLOSION_OUTSKIRT_WES_HAIR_WIND_JSON` to the authored field hair profile.
The matching model hash travels with the model when exporting a review.
The profile sets each joint's displacement at 20 m/s, response and flutter.
Use `PHLOSION_WORLD_WIND_SPEED=0` and `20` to check wind without changing
weather or lighting. Capture the same pose and camera and compare scalp and
tips, then check bare and sheltered positions and the coat pins.

### Independent feather motion

The V543 source groom contains named feather meshes and its playable export
preserves separate geometric ribbons. The reviewed V004 asset weights 6,308
exposed ribbons independently. The bake uses the scalp side of each ribbon
to identify its root. Each flexes around that root with its own direction,
stiffness and flutter phase. The hairline and underlying scalp fill stay
attached. Fine lines represented inside the ribbon material follow the
surface of their ribbon.

The v2 character hair profile records draw pairs and each feather's bind
root, unit tangent and response settings. The paired geometry levels share
the same ribbon weights and the same animated palette. Each batch uses at
most 125 joints with the existing renderer and temporal skinning. The bake
preserves triangle and vertex counts, UVs, material assignments and the
face and coat data. The field game and Qt play surface run this profile.

### Head motion and gusts

The v2 driver samples movement at the scalp in fixed simulation time.
Translation and head turns create local airflow even in calm weather, with
bounded forces from acceleration and from rotation around each feather's
root. Adjacent feathers see a moving gust phase and retain individual
flutter. A damped spring gives the feather tips follow-through as the head
stops. Teleporting, resetting, or crossing the indoor boundary discards
history from the previous location. The existing v2 asset and both detail
levels share this update.

Use the runtime pose trace to measure turns, stops and idle recovery under
the same input replay. It reports wind, head motion and the maximum feather
bend alongside cloth state. Compare the same wind, camera and replay using
the same asset before judging camera motion or skin changes.

### Gusty outdoor weather

The Outskirt Stand wind starts at 12 m/s and uses an 11-second gust interval.
The default seed produces its first strong gust within three seconds. F9
reports the current speed and lets the player change prevailing wind during
play. Calmer and gustier weather share the field's existing shelter,
foliage, cloth and precipitation inputs. The feather response increases
with wind strength and uses each feather's existing flexion to bound the
bend. The layered scalp weights keep the hairline attached.

The local Cyberpunk 2077 reference contains hair entities bound to
dangle skeletons. Its animation code exposes spring, pendulum, and
multi-particle constraints with damping, external forces and rounded
collision shapes. The inspected player hairstyle links an input derived
from smoothed character acceleration. Its hair renderer separately
accumulates color, coverage and depth. Ambient-wind input for individual
hairstyles remains an asset-level question.

### Fringe and temple guides

The V004 v3 package adds four authored guide chains to the fringe and
temples. The 1,897 bound ribbons get distinct middle and tip skinning
transforms in both geometry levels. Their roots stay attached and their tips
retain individual flutter. Other ribbons retain the existing v2 response.
The solver advances in 120 Hz substeps and uses damped forces, segment
length and bend constraints, and rounded head contact proxies. Wind,
character motion and resets use the connected Outskirt field inputs.

The game owns `config/characters/wes_hair_guides.json`. Change the head-space
guide points, bind radius, stiffness, damping, wind influence or proxy
geometry there. Run `tools/cook_wes_hair_guides.py --help` for the prepared
GLB and LOD inputs, cloth profile and output paths. Cooking uses Python with NumPy. The generated model,
LOD, cloth and hair profiles must travel together. The portable review
exporter checks the model hash before staging the v3 hair profile.

The runtime pose trace reports each guide's root, mid and tip positions,
offsets, and named contacts. These values describe the guide points against
the head proxies. Per-ribbon clearance, an in-editor guide authoring view,
and scaled simulation for crowds remain open.

### Cutout edges and temple contact

The character temporal resolve uses the surface buffer's existing material
class and depth to reconstruct a small portion of the adjacent color at a
cutout boundary. Both sides contribute when the cutout is in front. Core
color, the material cutoff, shadow coverage, and the depth and motion
producers keep their existing inputs. This is a screen-space edge treatment
for visible character cutouts on D3D12 and Vulkan.

The matched 1280 Ã— 720 turn replay uses the same V004 model and input on
both sides. The first one-sided reconstruction increased error against a
2Ã— spatial reference. The bidirectional version reduced the sampled
sky-to-hair edge error from 29.85 to 29.32 on that frame. The improvement is
small. The full-resolution replay is the visual check for other angles.

Seven exact runtime poses were also checked for strict hair-card-to-skin
crossings at the temples and hairline. The audit sampled the base-color
texture alpha at each crossing and separately counted triangles whose
vertices have more than 20% weight on moving joints. Outside the root
attachment area, the available poses had up to 179 texture-covered crossing
triangles at the left temple and 46 at the right temple. The same body poses
with hair motion disabled had zero in those samples. Base-mip alpha measures
material coverage at the crossing. Final visibility also depends on occlusion
by the surrounding hair and the active texture level.

### Whole-hairstyle motion and temple fit

The V004 motion profile now binds 3,529 ribbons to eight guides. The crown
and nape receive their own curve, stiffness and damping. A gust travels
through the guide roots in the local wind direction. Light wind applies
less force and does not change the acceleration response from head turns.
Outskirt gust strength scales down for low prevailing wind. The original
strong wind envelope remains in use at 12 m/s and above.

The Wes cooker samples the bind head around the temples and records
contact points for 793 ribbons. Each point carries its two skinning weights
and an authored-rest clearance. The runtime checks the proposed movement of
each sampled point and limits only a motion that would exhaust that
clearance. Both joints use the same limit. The release uses a 65 ms
recovery time constant and both detail levels share their pose.

The matched 7-pose audit counted 344 to 13 texture-covered
left-temple triangle crossings and 152 to 0 right-temple
crossings, summed across the replay above the pinned roots. The audit uses
exact sampled skin palettes and the base mip's opacity cutoff. The fit
planes are derived from the bind head and checked on this replay. Contact
between separate hair locks and coverage across more head poses remain open.

During frames 36–88, before the replay starts walking, maximum guide tip
offsets were 1.2 mm in still air, 15.1 mm with the 4 m/s
prevailing breeze and 63.2 mm with the strong Outskirt wind. The
breeze peaked at 4.82 m/s and the strong gust still reached 19.40 m/s.

### Temple fit, neighboring locks and the battle trainer

Two left-temple ribbons now have their own inward clearance limit. Their
root, weights and outward motion are preserved. Two pairs of neighboring
locks use a soft separation force at the guide level. Closing motion is
damped so the contacts do not add a sharp rebound.

The matched seven-pose replay went from 13 to zero texture-covered
left-temple triangle crossings above the attached roots. The wider replay
tested all four head-relative wind directions. Minimum separation between
the two fitted guide pairs increased from 75.6 to 81.0 mm and from 78.6 to
87.1 mm. After a sprint stop in still air, the tips settled to about 1 mm
from rest. One pose in the wider replay still shows a right-temple overlap
present before this pass. It is the next fit target.

An authored battle cast can assign the ally trainer the same hair and
paired LOD profiles used in exploration. The battle renderer applies hair
motion to the posed trainer before collecting it for color, shadow and
motion passes. The V004 comparison cast exercises this path during Wes's
send-out throw. Existing casts select these profiles explicitly.

### Right temple and garment contact

A small root region at each temple can tighten inward travel for a cluster
of protected ribbons. The cooker validates the fitted region against the
ribbons with probes. The right temple went from 755 to 0
texture-covered crossings across 21 sampled field poses, with extra samples
around the hard turn. The left temple went from 16 to 0 on that same replay.

The lowest flyaway tips use four bounded contact spheres placed against
the jacket collar and shoulder hardware. Each follows the skin weights
of a nearby vertex on its garment draw. The runtime samples moving ribbon
vertices, lifts the affected tip joint and eases the correction back as
contact releases. The attachment retains its original weights. Both detail
levels receive the same corrected palette.

| Replay | Poses | Close hair crossings | Gameplay hair crossings |
| --- | ---: | ---: | ---: |
| Wind sweep | 21 | 61 to 0 | 47 to 0 |
| Still-air sprint and stop | 21 | 1100 to 0 | 715 to 0 |
| Battle send-out | 5 | 58 to 6 | 38 to 3 |

The crossings are counted from the posed hair and garment triangles at each
sample with the authored cutout threshold. These are sampled fit checks on
Wes V004. The collar and shoulder shapes remain authored for this costume.

### Continuous send-out collar check

Two small contact spheres follow the center of the posed jacket's inner
collar lip. The previous sphere fit left a gap in this part of the collar
as Wes turned into the throw and came back to idle. The correction stays
local to moving hair tips and uses the same corrected joint transforms for
the close and gameplay hair palettes.

The previous fit produced 230 texture-covered garment triangle crossings
at close detail and 157 at gameplay detail over 100 consecutive
60 Hz frames (991–1090) from before the throw through recovery. The new
fit produced zero at both levels on those same frames. The 21-pose wind
sweep and 21-pose still-air sprint and stop also measured zero crossings
at both tested temples and against the upper jacket.

These are bounds-limited checks for the prepared Wes V004 cast, with the
authored base-mip alpha cutoff. Covering more battle clips, close-up hair
silhouette and lighting stability are separate qualification work.

### Sharp battle recoil under crosswind

Battle now resolves trainer hair detail once per camera and carries the
same 8% distance band used in exploration. The color, shadow and motion
submissions get the primary camera's authored levels for that frame.
The view owns the selection history, including when it has no motion
capture. Restarting the battle clears it.

The private reaction review adds a quick head turn, shoulder recoil and
a return to the idle phase. The camera moves from 1.20 m to 5.26 m.
All 85 hair groups switch together once at 2.72 m while the posed
head continues turning. The head turn peaks at
6.65 rad/s. The head-relative lateral wind component
is 11.5–16.0 m/s during the 85-frame reaction.

The sharper pose exposed left-temple crossings on six moving ribbons.
The authored file applies a tighter inward clearance to those roots.
Visible left-temple triangle crossings on the full-detail hair went
from 61 to 0 in the matched geometry audit. The jacket measured
zero crossings at both detail levels. The 42 sampled exploration poses
also remained clear. The reaction is an authored review clip on Wes V004.

### Backlit return to close detail

Wes's existing Anim22 send-out runs under the Outskirt sunset at 17:00
while the review camera moves from 5.02 m to 1.24 m.
All 85 hair groups return to close detail together once, at
2.266 m on frame 1024, during the throw.
The switch retained prior-frame history for 696 scene objects.

A paired native 2560 × 1440 replay keeps the close hair meshes active
for the entire shot. In the head region, the mean absolute RGB
difference from that reference is 0.28 channel steps in the eight
frames before the switch (median), 0.21 at the switch, and
0.05 on the eighth frame afterward. The largest
fraction of head-region pixels differing by more than 12 channel
steps in the first eight close frames is 0.21%.
This comparison includes the rendering changes due to mesh selection
and frame history. It samples one backlit animation and camera path.

### Native 1080p backlit return

The same Anim22 send-out, 17:00 sunset and camera move were repeated at
1920 × 1080. The 85 hair groups again returned to close detail
together on frame 1024 at 2.266 m.
Guide tip displacements match the 1440p replay at every captured frame.

Against the all-close-detail 1080p replay, the head-region mean absolute
RGB difference is 0.28 channel steps in the eight frames before
the switch (median), 0.20 at the switch and 0.04
on the eighth frame afterward. The largest fraction of head-region
pixels differing by more than 12 channel steps in the first eight
close frames is 0.17%.

### Direction-changing gust during the existing send-out

On 11 December, a local diagnostic replayed the same 1080p Anim22 shot on
ADAM-PC with D3D12 and Vulkan. For each sampled pose it advanced a second
copy of the hair solver. The reference kept the normal 12 m/s wind. The
second input turned 90 degrees and rose to 16 m/s from tick 1009 to 1024,
held through 1034, then returned by 1050. Both ramps used smoothstep at
60 Hz. This first run drew only the reference pose.

All 166 paired samples (ticks 965–1130) matched between APIs. The reference
also reproduced all 146 overlapping hair states from the original shot.
The largest tip displacement relative to the reference was 106.44 mm
at the left crown on tick 1039. By tick 1091 all eight tips were within
1 mm of the moving reference and stayed there through the end of the run.
Minimum guide clearance from the authored capsules fell from 2.33 mm to
0.27 mm. The closest left nape and temple approaches occurred at ticks
1025 and 1028, respectively. A surface check sampled nine poses,
including both approaches. No strict crossings survived the hair texture’s
alpha cutoff in the sampled temple and nape regions. The check excludes
tangency, coplanar overlap and contact between snapshots.

### Rendered gust and recovery

A second diagnostic submitted each pose in a separate replay of the same
1080p shot. It compared the same head region in each pair of frames from
ticks 1006 through 1110 on ADAM-PC. A third replay repeated the reference
wind. All six runs reproduced the paired solver trace. The table reports
mean absolute differences in 8-bit RGB channel values. The final column
compares the two steady-wind runs over the same last 20 frames.

| API | Peak at tick 1041 | Median over ticks 1091–1110 | Repeated reference median |
| --- | ---: | ---: | ---: |
| D3D12 | 5.98 | 0.24 | 0.003 |
| Vulkan | 5.81 | 0.24 | 0.000 |

The largest image difference occurred two ticks after the largest tip
displacement. At tick 1110, about 0.47% of head-region pixels on D3D12
and 0.46% on Vulkan still differed by more than 12 steps in at least one
channel. The region includes shading and temporal history. The measurement
cannot isolate hair motion or establish whether a viewer notices a change
in the silhouette.

### Moving silhouette and collar clearance

On 12 December the 1080p sunset review followed the hair at 60 Hz from
tick 1006 through 1110. The scripted camera lets us see the return from
gameplay to close detail. In the normal battle view the hair stayed at
gameplay detail and the camera cut to the ball at tick 1043.

A diagnostic matched the visible object IDs in the motion pass to the
85 hair groups. For each mask pair we measured the fraction of their union
where a hair pixel had no hair within one pixel horizontally, vertically
or diagonally in the other image. This isolates the rendered outline and
internal gaps from lighting changes.

* **Detail switch.** With the original profile, the gust and its forced
  close-detail replay differed by at most 0.44% on D3D12 and 0.43% on
  Vulkan before tick 1024. Their masks matched exactly from 1024 onward.
* **Gust and recovery.** The crown and front lock bend as the wind turns.
  With the revised collar, the largest difference from steady wind occurred
  at tick 1041 on both APIs (20.58% and 20.48%, respectively). By tick 1110
  it had fallen to 0.12% and 0.10%. The switch and settling look continuous
  in this shot. Keep the current distance band and damping.
* **Contact.** Sampling every pose caught 11 frames of nape ribbons
  crossing the collar during recovery. All fell between the earlier nine
  samples. Two additional garment contacts cleared the tested crossings at
  both detail levels. The eight guide trajectories stayed unchanged. See
  the [game's fit results](../../../Games/PokemonCyberpunk/docs/VERTICAL_SLICE_RENDERING_ROADMAP.md#hair-contact-in-motion)
  for the coverage and field tests.

### Crown strand during recovery

At 1080p on ADAM-PC a thin strand flickered against the sky. On D3D12 it
appeared at x = 817, y = 68–79 on 21 of 67 ticks (1084–1150), including
11 of the 12 pixels on tick 1110. Both adjacent frames showed sky. This
survived the final display pass. Vulkan and the D3D12 capture at twice
the resolution showed sky at the same location on tick 1110. Passing
unwrapped UVs to the D3D12 sampler left the captured mask unchanged.

The shared temporal resolve now checks a one-pixel-wide character cutout
with sky on opposite sides. It follows that pixel's motion back to the
previous half-resolution surface IDs. If the entire 3 × 3 neighborhood
was sky, it averages the filtered pixel with the current neighboring sky
color. The test requires valid history and motion and skips reactive
pixels. A previous surface in the neighborhood preserves the ordinary
edge filter. No old sky color is carried forward. The before and after
runs had identical motion vectors, surface IDs and hair simulation.

| Measurement | D3D12 before → after | Vulkan before → after |
| --- | ---: | ---: |
| Largest change in the strip's mean RGB between frames | 43.61 → 16.72 | 0.19 → 0.19 |
| Mean absolute RGB error at edges in the crown crop | 35.46 → 35.39 | 40.59 → 40.56 |

Values are on a 0–255 scale. The first row covers all 67 frames. For the
second, each API used its own 3840 × 2160 reference over ticks 1084–1134,
averaged over 2 × 2 pixels. The 440 × 246 crop starts at (680, 0).
The edge sample includes both sides of a character-to-background change
along either axis. The improvement is concentrated at isolated pixels.
The strand still varies, and the reason for the original difference in
raster coverage between APIs remains open.

[Native policy tests](../tests/TestWorldTemporalPolicyNative.cpp) cover
an isolated cutout, a persistent strand, a wider edge, a reset, missing
motion and ordinary geometry.

### Full hair silhouette in motion

On 12 December 2026 the 1080p High replay compared engine revisions
`28d08bf` and `12abfcd` before and after the [crown fix](#crown-strand-during-recovery).
We matched visible hair by draw identity across 85 groups on each API.
The [game replay](../../../Games/PokemonCyberpunk/docs/TEST_PLAN.md#hair-silhouette-and-frame-time)
covers 145 send-out frames and 208 field frames. Before and after masks
matched for every frame. The same groups returned to close detail at
tick 1024 and stayed at gameplay detail in the field.

The earlier 62% improvement measured the **peak change in one D3D12
strip**. For the whole outline, we counted single-frame dark pixels
against bright backgrounds. These counts include genuine strand motion.
A single moving lock can account for many pixels in this count.

| Send-out measurement | D3D12 | Vulkan |
| --- | ---: | ---: |
| Hair boundary samples with a bright background on both adjacent frames | 42,108 | 41,162 |
| Samples at least 32 RGB steps darker, before → after | 18,812 → 18,092 | 19,397 → 18,952 |
| Reduction in those samples | 3.8% | 2.3% |
| Remaining dark samples with visible hair in the 4K crown reference | 2,463 / 2,814 | 2,693 / 2,956 |

We tested both sides of each horizontal or vertical hair boundary.
A candidate had hair at the current pixel and none there on the adjacent
frames. Both adjacent mean RGB values in the original run had to reach
160 out of 255 and differ by at most 8. We compared each run with the
average of its own two neighbors. We excluded triples spanning the
camera cut at tick 1072.

In the field, all 153,883 boundary samples on D3D12 and 152,824 on
Vulkan had identical RGB values before and after. These samples cover
the two sprints, the walk and all three stops.

The last row covers only the [earlier crop and ticks](#crown-strand-during-recovery).
We counted coverage if any of the four 4K pixels had a hair ID. The
reference also shows a tradeoff. Among bright-background candidates in
that crop whose color changed by at least 8 in any channel, mean absolute
RGB error fell from 28.94 to 14.03 on D3D12 and 24.41 to 16.20 on Vulkan.
Error rose by at least 8 at 56 of 817 such samples on D3D12 and 91 of
509 on Vulkan. Keep the current filter narrow. Follow moving side locks
in a higher-resolution reference before treating their motion as flicker.

### Field and send-out GPU time

ADAM-PC, GeForce GTX 1070, Windows, 1920 × 1080 High. The normal
runtime recorded GPU timestamps without image readback. The field used
frames 61–330. The sunset review camera used frames 961–1160 after
rendering resumed at 925, with steady 12 m/s wind. The close-up is a
diagnostic shot. The regular battle cuts away earlier. Every measured
frame had complete timing spans.

| API and view | Median frame before → after (ms) | Current p95 (ms) | Current geometry (ms) | Current contact-depth (ms) | Current pass including display (ms) |
| --- | ---: | ---: | ---: | ---: | ---: |
| D3D12 field | 40.30 → 37.65 | 39.80 | 2.93 | 15.16 | 1.20 |
| D3D12 send-out | 75.46 → 72.62 | 84.22 | 48.55 | 13.98 | 1.15 |
| Vulkan field | 45.10 → 48.36 | 53.48 | 4.22 | 19.53 | 1.67 |
| Vulkan send-out | 101.05 → 127.81 | 170.25 | 88.34 | 23.50 | 1.85 |

Pass times are inclusive medians. D3D12 reports `temporal-scene`.
Vulkan resolves the scene inside `post-compose`, which also includes
composition. Compare like scopes within one API. The independent runs
varied substantially in work outside the resolve. Their difference
cannot isolate shader cost.

A diagnostic timed the stage 3 color resolve twice per shader on the
same inputs for every frame above. It alternated the order between
old–new–new–old and new–old–old–new on successive frames. The regular
resolve then supplied history. Each column below reports a median over
frames. The last column uses the difference between the two per-frame
averages. This measures repeated GPU dispatches with warm caches.
It excludes other stages and changes to frame scheduling.

| API and view | Previous resolve (ms) | Current resolve (ms) | Added time per resolve (ms) |
| --- | ---: | ---: | ---: |
| D3D12 field | 0.405 | 0.453 | +0.048 |
| D3D12 send-out | 0.403 | 0.454 | +0.050 |
| Vulkan field | 0.496 | 0.632 | +0.135 |
| Vulkan send-out | 0.489 | 0.633 | +0.143 |

Both scenes exceeded the 16.67 ms target. Geometry dominated the
close-up. The most expensive field phase was `contact-depth`. Its
surface draws took a median 8.45 ms on D3D12 and 10.93 ms on Vulkan.
Clustered lighting took 5.11 ms and 6.81 ms respectively. Measure
which surfaces account for the drawing time before changing hair detail.

The shared asset bank peaked at 734,440,691 bytes
in all eight normal runs. Per-character texture residency and total GPU
memory remain unmeasured here.

## Pass 1 capture protocol

Use the [character capture runner](../tools/character_fidelity/run_capture_matrix.py) with a prepared project environment and the normal Qt preview plugin. It checks the exact loaded GLB path, hashes the GLB and executable, and records the actual pose, camera, renderer and image for each shot.

```powershell
python tools/character_fidelity/run_capture_matrix.py `
  --editor $EditorExe --project $ProjectDescriptor `
  --asset-id outskirt/wes-model --source $WesV004Glb `
  --idle Idle --walk Walk --run Run --output $CaptureDirectory
```

For the recovered model, pass the indexed Idle, Walk, and Run clips with `--idle 1 --walk 2 --run 3`.

For the Unreal side, make two sets with clear provenance. Use the same interchange data and fixed pose with an unlit base-color view for silhouette, UVs, and surface placement. Then compare the fully shaded authored Unreal V004 with the corresponding Phlosion revision using a neutral lighting setup, fixed exposure, the same camera transform and projection, and the same pose. Record camera units and axis conversion and use a neutral reference object to verify framing before judging surface shading. Preserve the raw shots and settings for each revision.

To compare the import and base-color paths independently of animation and lighting, freeze one sampled pose as a static GLB while preserving the indices, UVs, vertex colors, textures and material slots. Feed that exact file to both importers. Use Forge's reviewed static import in Phlosion and pass the resulting cooked asset path to `--source`. For this capture use `--bind-pose --base-color --shared-input <source.glb>` in place of the three clip indices. The runner records the cooked asset and shared GLB hashes and emits the resolved cameras. The cooked preview renders these views at 36 degrees in a square viewport.

Import the shared GLB into a scratch Unreal project. Its glTF axis conversion maps X, Y, Z meters to X, Z, Y centimeters. Use the Phlosion camera positions and target after conversion, the same projection, and Unreal's base-color buffer. Check the rendered triangle count against the source, wait for imported material shaders to finish, and verify the capture contains the actual material colors. Record fallback geometry and shader results separately. Different clear colors are allowed when comparing coverage. A fixed-pose base-color match qualifies the input, framing, and visible color path. The fully shaded production character requires its own comparison.

Use the [motion runner](../tools/character_fidelity/run_motion_capture.py) for a continuous fixed-step orbit. `--clip` takes an exact animation name or index and `--orbit-rate` sets the degrees turned per second. The manifest records the actual camera and pose on every captured frame. Run again with `--metrics-only` to measure playback without PNG encoding or synchronized GPU readback. Qt metrics report world resource payload and API allocation estimates separately.

Use separate in-game cases for walk and run sequences, camera motion, coat settling, and battle. Record renderer, resolution, quality preset, warmup duration, frame-time median and p95, and character texture residency. Editor preview captures establish appearance and identity. In-game traces establish the runtime performance budget.

Engine changes use the established [animation](ANIMATION_VERIFICATION.md), [glTF import](GLTF_IMPORT_VERIFICATION.md), [texture](GLTF_TEXTURE_VERIFICATION.md), and [material](MATERIAL_VERIFICATION.md) contract suites alongside the private character acceptance evidence.
