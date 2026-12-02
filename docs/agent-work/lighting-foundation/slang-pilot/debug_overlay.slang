struct DebugVertexInput {
    [[vk::location(0)]] float2 position : POSITION;
    [[vk::location(1)]] float4 color : COLOR;
};

struct DebugVertexOutput {
    float4 position : SV_Position;
    [[vk::location(0)]] float4 color : COLOR;
};

#ifdef PHLOSION_VULKAN
struct DebugSurface {
    float4 size;
};
[[vk::push_constant]] ConstantBuffer<DebugSurface> surface;
#endif

[shader("vertex")]
DebugVertexOutput debugVertex(DebugVertexInput input) {
    float2 clip = input.position;
#ifdef PHLOSION_VULKAN
    clip = (input.position / max(surface.size.xy, float2(1.0, 1.0))) * 2.0 - 1.0;
#endif
    DebugVertexOutput result;
    result.position = float4(clip, 0.0, 1.0);
    result.color = input.color;
    return result;
}

[shader("fragment")]
float4 debugPixel(DebugVertexOutput input) : SV_Target {
    return input.color;
}
