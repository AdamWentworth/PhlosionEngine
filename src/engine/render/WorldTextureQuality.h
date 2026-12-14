#pragma once
#include "engine/render/IRenderBackend.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>
#include <stdexcept>
namespace engine::render::texture_quality {
// A one-texel material image with no authored mip levels is fully
// described by its four bytes and interpretation. Keep it separate from
// caller-provided C strings and scope it like any other uploaded image.
inline std::string solidTextureKey(const unsigned char* rgba, int wrapS, int wrapT, bool srgb) {
    const std::uint32_t color = (std::uint32_t(rgba[0]) << 24) | (std::uint32_t(rgba[1]) << 16) |
                                (std::uint32_t(rgba[2]) << 8) | rgba[3];
    return std::string(1, '\0') + "solid/" + std::to_string(color) + "/" + std::to_string(wrapS) +
           "/" + std::to_string(wrapT) + (srgb ? "/srgb" : "/linear");
}

struct CpuMipLevel {
    int width = 0;
    int height = 0;
    std::vector<unsigned char> rgba;
};

inline const std::array<float, 256>& srgbDecodeTable() {
    static const auto table = [] {
        std::array<float, 256> linear{};
        for (std::size_t i = 0; i < linear.size(); ++i) {
            const float c = static_cast<float>(i) / 255.0f;
            linear[i] = c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
        }
        return linear;
    }();
    return table;
}

inline float srgbByteToLinear(unsigned char value) {
    return srgbDecodeTable()[value];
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

namespace detail {
// Most intervals map to a single output byte. At a quantization boundary
// evaluate the original transfer curve to keep the exact rounding.
inline unsigned char encodeMipColor(float linear) {
    constexpr int steps = 16384;
    static const auto encoded = [] {
        std::array<unsigned char, steps + 1> result{};
        for (int i = 0; i <= steps; ++i)
            result[i] = linearToSrgbByte(static_cast<float>(i) / steps);
        return result;
    }();
    const int index = std::clamp(static_cast<int>(linear * steps), 0, steps - 1);
    return encoded[index] == encoded[index + 1] ? encoded[index] : linearToSrgbByte(linear);
}

inline unsigned char encodeLinearByte(float linear) {
    const float scaled = std::clamp(linear, 0.0f, 1.0f) * 255.0f;
    const auto low = static_cast<int>(scaled);
    return static_cast<unsigned char>(low + (scaled - static_cast<float>(low) >= 0.5f));
}
} // namespace detail

template<bool WeightColorByAlpha = false>
inline CpuMipLevel downsampleRgbaMip(const unsigned char* pixels, int width, int height,
                                     int /*wrapS*/, int /*wrapT*/, bool srgb) {
    CpuMipLevel next;
    next.width = std::max(width / 2, 1);
    next.height = std::max(height / 2, 1);
    next.rgba.resize(
        static_cast<std::size_t>(next.width) *
        static_cast<std::size_t>(next.height) * 4u);
    // Floor-halving never samples past the last texel. A one-texel
    // dimension repeats that texel for every addressing mode.
    const auto stride = static_cast<std::size_t>(width) * 4u;
    const int right = width == 1 ? 0 : 4;
    static const auto unit = [] {
        std::array<float, 256> result{};
        for (int i = 0; i < 256; ++i) result[i] = static_cast<float>(i) / 255.0f;
        return result;
    }();
    const auto& colors = srgb ? srgbDecodeTable() : unit;
    auto* out = next.rgba.data();
    for (int y = 0; y < next.height; ++y) {
        const auto* top = pixels + 2u * y * stride;
        const auto* bottom = height == 1 ? top : top + stride;
        for (int x = 0; x < next.width; ++x, out += 4) {
            const auto* a = top + static_cast<std::size_t>(x) * 8u;
            const auto* b = bottom + static_cast<std::size_t>(x) * 8u;
            const float alpha0 = unit[a[3]], alpha1 = unit[a[right + 3]];
            const float alpha2 = unit[b[3]], alpha3 = unit[b[right + 3]];
            const float alpha = alpha0 + alpha1 + alpha2 + alpha3;
            for (int c = 0; c < 3; ++c) {
                const float p = colors[a[c]], q = colors[a[right + c]];
                const float r = colors[b[c]], t = colors[b[right + c]];
                // Keep filtered padding color in a fully transparent footprint.
                const float average = WeightColorByAlpha && alpha > 0.0f
                    ? (p * alpha0 + q * alpha1 + r * alpha2 + t * alpha3) / alpha
                    : (p + q + r + t) * 0.25f;
                out[c] = srgb ? detail::encodeMipColor(average) : detail::encodeLinearByte(average);
            }
            out[3] = detail::encodeLinearByte(alpha * 0.25f);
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
