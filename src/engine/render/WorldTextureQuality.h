#pragma once
#include "engine/render/IRenderBackend.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>
#include <stdexcept>
namespace engine::render::texture_quality {
struct CpuMipLevel {
    int width = 0;
    int height = 0;
    std::vector<unsigned char> rgba;
};

inline float srgbByteToLinear(unsigned char value) {
    static const auto table = [] {
        std::array<float, 256> linear{};
        for (std::size_t i = 0; i < linear.size(); ++i) {
            const float c = static_cast<float>(i) / 255.0f;
            linear[i] = c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
        }
        return linear;
    }();
    return table[value];
}

inline unsigned char linearToSrgbByte(float linear) {
    const float c = std::clamp(linear, 0.0f, 1.0f);
    const float srgb = c <= 0.0031308f
        ? c * 12.92f
        : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f;
    return static_cast<unsigned char>(std::clamp(
        static_cast<int>(std::lround(srgb * 255.0f)),
        0,
        255));
}

inline int wrapTexelIndex(int index, int size, int wrapMode) {
    if (size <= 1) return 0;
    if (wrapMode == 33071) {
        return std::clamp(index, 0, size - 1);
    }
    if (wrapMode == 33648) {
        const int period = size * 2;
        int wrapped = index % period;
        if (wrapped < 0) wrapped += period;
        return wrapped >= size ? period - 1 - wrapped : wrapped;
    }
    int wrapped = index % size;
    if (wrapped < 0) wrapped += size;
    return wrapped;
}

template<bool WeightColorByAlpha = false>
inline CpuMipLevel downsampleRgbaMip(const unsigned char* pixels, int width, int height,
                                     int wrapS, int wrapT, bool srgb) {
    CpuMipLevel next;
    next.width = std::max(width / 2, 1);
    next.height = std::max(height / 2, 1);
    next.rgba.resize(
        static_cast<std::size_t>(next.width) *
        static_cast<std::size_t>(next.height) * 4u);
    for (int y = 0; y < next.height; ++y) {
        for (int x = 0; x < next.width; ++x) {
            float sums[4]{};
            float weightedColor[3]{};
            for (int oy = 0; oy < 2; ++oy) {
                const int sourceY = wrapTexelIndex(
                    y * 2 + oy,
                    height,
                    wrapT);
                for (int ox = 0; ox < 2; ++ox) {
                    const int sourceX = wrapTexelIndex(
                        x * 2 + ox,
                        width,
                        wrapS);
                    const std::size_t sourceOffset =
                        (static_cast<std::size_t>(sourceY) *
                             static_cast<std::size_t>(width) +
                         static_cast<std::size_t>(sourceX)) * 4u;
                    const float alpha = static_cast<float>(pixels[sourceOffset + 3u]) / 255.0f;
                    for (int channel = 0; channel < 3; ++channel) {
                        const float color = srgb
                            ? srgbByteToLinear(pixels[sourceOffset + channel])
                            : static_cast<float>(pixels[sourceOffset + channel]) / 255.0f;
                        sums[channel] += color;
                        if constexpr (WeightColorByAlpha) weightedColor[channel] += color * alpha;
                    }
                    sums[3] += alpha;
                }
            }
            const std::size_t targetOffset =
                (static_cast<std::size_t>(y) *
                     static_cast<std::size_t>(next.width) +
                 static_cast<std::size_t>(x)) * 4u;
            for (int channel = 0; channel < 3; ++channel) {
                // Keep the original padding color when nobody in the footprint contributes opacity.
                const float average = WeightColorByAlpha && sums[3] > 0.0f
                    ? weightedColor[channel] / sums[3]
                    : sums[channel] * 0.25f;
                next.rgba[targetOffset + channel] = srgb
                    ? linearToSrgbByte(average)
                    : static_cast<unsigned char>(std::clamp(
                          static_cast<int>(
                              std::lround(average * 255.0f)),
                          0,
                          255));
            }
            next.rgba[targetOffset + 3u] =
                static_cast<unsigned char>(std::clamp(
                    static_cast<int>(
                        std::lround(sums[3] * 0.25f * 255.0f)),
                    0,
                    255));
        }
    }
    return next;
}

template<bool WeightColorByAlpha = false>
inline void appendRgbaMipLevels(std::vector<CpuMipLevel>& chain, const unsigned char* pixels,
                               int width, int height, int wrapS, int wrapT, bool srgb) {
    while (width > 1 || height > 1) {
        const auto& mip = chain.emplace_back(downsampleRgbaMip<WeightColorByAlpha>(pixels, width, height, wrapS, wrapT, srgb));
        pixels = mip.rgba.data();
        width = mip.width;
        height = mip.height;
    }
}

inline std::vector<CpuMipLevel> buildRgbaMipChain(
    const unsigned char* pixels, int width, int height, int wrapS, int wrapT, bool srgb) {
    if (!pixels || width <= 0 || height <= 0) return {};
    const auto bytes = static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u;
    std::vector<CpuMipLevel> chain;
    chain.push_back({width, height, std::vector<unsigned char>(pixels, pixels + bytes)});
    appendRgbaMipLevels(chain, pixels, width, height, wrapS, wrapT, srgb);
    return chain;
}

// Generate levels below the base image with alpha-test coverage as close to
// the source as each level's texel count and 8-bit histogram allow. Filter
// color by opacity in linear space so hidden texels do not tint visible edges.
// Build from the unadjusted chain so alpha corrections do not accumulate.
inline std::vector<CpuMipLevel> buildAlphaCoverageMips(
    const unsigned char* pixels, int width, int height,
    int wrapS, int wrapT, bool srgb, float cutoff) {
    if (!pixels || width <= 0 || height <= 0 || !std::isfinite(cutoff) ||
        cutoff <= 0.0f || cutoff > 1.0f) return {};
    const int test = std::max(1, static_cast<int>(std::ceil(cutoff * 255.0f)));
    const auto count = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    std::size_t visible = 0;
    for (std::size_t i = 0; i < count; ++i) visible += pixels[4u * i + 3u] >= test;
    if (visible == 0 || visible == count) return {};
    const double coverage = static_cast<double>(visible) / static_cast<double>(count);

    std::vector<CpuMipLevel> chain;
    appendRgbaMipLevels<true>(chain, pixels, width, height, wrapS, wrapT, srgb);
    for (auto& level : chain) {
        std::array<std::size_t, 256> histogram{};
        for (std::size_t i = 3; i < level.rgba.size(); i += 4) ++histogram[level.rgba[i]];
        const double target = coverage * static_cast<double>(level.rgba.size() / 4u);
        double bestError = std::abs(target);
        int beforeTest = 256; // A threshold beyond all texel values retains zero coverage.
        std::size_t above = 0;
        for (int alpha = 255; alpha >= 1; --alpha) {
            above += histogram[static_cast<std::size_t>(alpha)];
            const double error = std::abs(static_cast<double>(above) - target);
            if (error < bestError ||
                (error == bestError && std::abs(alpha - test) < std::abs(beforeTest - test))) {
                bestError = error;
                beforeTest = alpha;
            }
        }
        if (beforeTest == test) continue;
        for (std::size_t i = 3; i < level.rgba.size(); i += 4) {
            const int alpha = level.rgba[i];
            const int scaled = (alpha * test + beforeTest / 2) / beforeTest;
            const int bounded = alpha < beforeTest ? std::min(scaled, test - 1)
                                                   : std::max(scaled, test);
            level.rgba[i] = static_cast<unsigned char>(std::min(bounded, 255));
        }
    }
    return chain;
}

// Keep the owned generated chain alive until upload completes. Explicitly
// called only for material images; shader lookup/mask layouts keep every texel.
struct Selection {
    std::vector<CpuMipLevel> generated;
    std::vector<IRenderBackend::WorldTextureMipLevel> views;
    void reduce(unsigned drop,const unsigned char*& pixels,int& width,int& height,
                int wrapS,int wrapT,bool srgb,
                const IRenderBackend::WorldTextureMipLevel*& levels,std::uint32_t& count) {
        if(drop>2)throw std::invalid_argument("Texture mip drop must be 0, 1 or 2");
        if(!drop)return;
        if(!pixels||width<=0||height<=0)throw std::invalid_argument("Invalid material texture");
        if(levels&&count) {
            if(count>32)throw std::invalid_argument("Invalid material mip count");
            int w=width,h=height;
            for(unsigned i=0;i<count;++i) {
                if(!levels[i].rgba||levels[i].width!=w||levels[i].height!=h)
                    throw std::invalid_argument("Invalid authored material mip chain");
                w=std::max(w/2,1);h=std::max(h/2,1);
            }
        } else {
            generated=buildRgbaMipChain(pixels,width,height,wrapS,wrapT,srgb);
            for(const auto& mip:generated)views.push_back({mip.rgba.data(),mip.width,mip.height});
            levels=views.data();count=static_cast<std::uint32_t>(views.size());
        }
        const auto skip=std::min(drop,count-1);
        levels+=skip;count-=skip;
        pixels=levels[0].rgba;width=levels[0].width;height=levels[0].height;
    }
};
}
