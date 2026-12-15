# Real-Time Lighting on Consumer Hardware

[Phlosion Engine](../../README.md#engineering-case-studies) · [Outdoor measurements](../agent-work/lighting-foundation/2026-12-12-station-costs.md#which-work-disappeared) · [Indoor measurements](../agent-work/lighting-foundation/2026-12-13-interior-costs.md#reproduce-the-comparison)

A row of lights under a canopy should look long and bright in a wet road. Move under cover and the pavement should dry out. Walk indoors and a hanging lamp should cast its light from the bulb, even if the whole fixture moves.

Those are three different jobs for a renderer. It has to describe the light, work out which surfaces it reaches and decide how each surface responds. At 60 frames per second, the graphics card has about **16.7 milliseconds for the entire frame**, including everything else on screen.

## Start with the fixture

*Cyberpunk 2077* inspired the way Phlosion connects light sources, materials and weather. Phlosion implements these effects on its own rendering paths for Direct3D 12 and Vulkan. The performance tests below measure Phlosion on two consumer graphics cards.

<table>
  <tr>
    <td width="50%" valign="top">
      <a href="../assets/readme/qt-fuel-station-lighting.png"><img src="../assets/readme/qt-fuel-station-lighting.png" alt="Blue and pink canopy lights in rain, with one elongated light selected in the Qt editor." width="100%"></a><br>
      <strong>Under the canopy</strong><br>The fixture profile sets the size, direction and brightness of six lights. The editor shows the values for the selected light.
    </td>
    <td width="50%" valign="top">
      <a href="../assets/readme/qt-interior-lighting.png"><img src="../assets/readme/qt-interior-lighting.png" alt="A spotlight attached to a pendant over the bar, with its settings open in the Qt Inspector." width="100%"></a><br>
      <strong>Over the counter</strong><br>A spotlight follows the pendant. A designer can change the beam angle to adjust how much of the counter it covers.
    </td>
  </tr>
</table>

A single point of light is a poor fit for a long illuminated strip. A row of small lights can leave a row of separate highlights. Phlosion can give a source a length and radius, so a glossy surface catches an extended highlight. The [fixture checks](../agent-work/lighting-foundation/DIRECT_LIGHT_COMPLETION.md#connected-implementation) compared all six canopy lights with the actual illuminated faces of the model.

The surface matters just as much. Phlosion [tracks dampness and standing water separately](../agent-work/lighting-foundation/WET_SURFACE_COMPLETION.md#fixed-gates). Rain exposure, shelter and slope help determine where water collects. A wet wall can darken while a shallow puddle on level ground catches the lights.

## Where can the renderer save time?

Reducing the number of lights or lowering shadow resolution would change the picture. Two experiments kept those settings fixed and looked for repeated work.

**Outdoors, a wall and a leaf need different treatment.** A solid wall casts a shadow across its whole outline. For a leaf drawn on a flat rectangle, the renderer has to look up which parts are transparent. Skipping that lookup everywhere would give the leaf a rectangular shadow. Phlosion lets materials opt into the simpler calculation when the shape alone determines the shadow. Other materials keep the full check.

**Indoors, neighboring pixels share information.** To decide where a shadow falls, the renderer compares a point on a surface with its neighbors. Several lights can need the same information. Phlosion calculates it once and reuses it as it works through the lights affecting that part of the screen.

## What changed at 1080p?

| GPU work per frame, before → after | Direct3D 12 | Vulkan |
| --- | ---: | ---: |
| Sun shadows outdoors · GTX 1070 · High | 6.36 → **3.67 ms** | 6.46 → **4.83 ms** |
| Lighting an indoor view · RTX 2060 SUPER · Medium | 2.78 → **2.29 ms** | 2.96 → **2.03 ms** |

The outdoor test replayed the same camera movement with the simpler shadow calculation off and on. Median GPU time for sun shadows fell by **42% on Direct3D 12 and 25% on Vulkan**, with the shadow resolution unchanged.

The indoor test timed the stage that applies nearby lights in a fixed view. Each row measures one part of a frame in a separate experiment. The editor screenshots illustrate the controls. The timing runs used the standalone game.

## How much did the image change?

The [outdoor check](../agent-work/lighting-foundation/2026-12-12-station-costs.md#correctness-evidence) compared 344 pairs of frames in clear weather and rain. The shadow change preserved which objects were visible and how they moved. The largest color change was six steps on a 0–255 scale.

In the [indoor study](../agent-work/lighting-foundation/2026-12-13-interior-costs.md#reproduce-the-comparison), median GPU time for the complete frame still reached **18.97 ms on Direct3D 12 and 19.69 ms on Vulkan** in the measured view. Both missed the 60 fps budget. Some of the [longest delays](../agent-work/lighting-foundation/2026-12-13-interior-costs.md#slow-frames) occurred while GPU time held steady. That led to a [separate investigation into timing between frames](graphics-apis.md).

**Explore the implementation** · [Light definitions](../../src/engine/render/WorldEnvironmentLighting.h) · [Grouping nearby lights](../../src/engine/render/WorldClusteredLighting.h) · [Sun shadow tests](../../tests/TestWorldSunShadows.cpp) · [Local shadow tests](../../tests/TestLocalShadows.cpp)
