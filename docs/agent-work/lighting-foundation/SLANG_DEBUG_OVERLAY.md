# Slang debug overlay pilot

On December 2, 2026, the pilot compiled a shared
[Slang source](slang-pilot/debug_overlay.slang) for the Direct3D 12
and Vulkan debug overlay stages. The native D3D12 vertex buffer supplies
clip positions. Vulkan retains its pixel-to-clip conversion with the existing
surface-size push constant. The D3D12 input signature retains `POSITION.xy`
and `COLOR.xyzw`. Both previews used their existing pipeline state and blending.

The pilot used Windows x64 [Slang 2026.23](https://github.com/shader-slang/slang/releases/tag/v2026.23)
with Windows SDK 10.0.26100 DXC. The archive SHA-256 was
`9fce5e31cc458a6e5752843c7b32f2f3c523efffdc65fad2031208fc0495c8b2`.
From the source directory, use the following commands with `slangc` on `PATH`.

```powershell
slangc debug_overlay.slang -entry debugVertex -target spirv -profile spirv_1_3 -DPHLOSION_VULKAN=1 -O2 -o debug.vert.spv
slangc debug_overlay.slang -entry debugPixel -target spirv -profile spirv_1_3 -DPHLOSION_VULKAN=1 -O2 -o debug.frag.spv
slangc debug_overlay.slang -entry debugVertex -target dxil -profile sm_6_0 -O2 -o debug.vert.dxil
slangc debug_overlay.slang -entry debugPixel -target dxil -profile sm_6_0 -O2 -o debug.frag.dxil
```

| Shader stage | Existing Vulkan SPIR-V bytes | Slang SPIR-V bytes | Slang DXIL bytes |
| --- | ---: | ---: | ---: |
| Vertex | 1,488 | 1,000 | 3,140 |
| Pixel | 380 | 376 | 2,976 |

The hidden native fixture drew three quads with fractional positions,
overlap, transparency and edge clipping. At 321×177, all four baseline and
candidate pairs matched pixel for pixel after decoding to RGBA. The fixture
checked red and blue overlay pixels and submitted triangles before comparing
hashes. The two renderers also agreed on each surface.

| Surface | Decoded RGBA SHA-256 for both APIs |
| --- | --- |
| Display | `af68da2b1149f470d3f00026b182e74ab9d348ea817d8363f96979536447c9cf` |
| World scene color resolved to display | `82cbdce978ed567467cb783da6cbd8e2f69a1659a405c123cc6b068a1ae6de00` |

Ten alternating warm process launches per Vulkan stage gave median wall times
of 128.2 ms vertex and 130.9 ms pixel with the current glslang command. Slang
took 270.8 ms and 265.2 ms. These measurements include process startup and
file writes. The experiment leaves the production shader pipeline in place.
A migration decision still needs compilation and runtime measurements on a
larger resource-bound family. The local capture and build evidence is under
`build/qt-ci-evidence/slang-pilot`.
