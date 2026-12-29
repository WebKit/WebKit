//
// Copyright 2019 The ANGLE Project. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// blit.metal: Implements blitting texture content to current frame buffer.

#include "common.h"

using namespace rx::mtl_shader;

// function_constant(0) is already used by common.h
constant bool kPremultiplyAlpha [[function_constant(1)]];
constant bool kUnmultiplyAlpha [[function_constant(2)]];
constant bool kTransformLinearToSrgb [[function_constant(3)]];
constant int kSourceTextureType [[function_constant(4)]];   // Source color/depth texture type.
constant int kSourceTexture2Type [[function_constant(5)]];  // Source stencil texture type.
constant bool kSourceIsYUV [[function_constant(6)]];        // Source is multiplanar NV12 (luma+chroma).

constant bool kSourceTextureType2D      = kSourceTextureType == kTextureType2D;
constant bool kSourceTextureType2DArray = kSourceTextureType == kTextureType2DArray;
constant bool kSourceTextureType2DMS    = kSourceTextureType == kTextureType2DMultisample;
constant bool kSourceTextureTypeCube    = kSourceTextureType == kTextureTypeCube;
constant bool kSourceTextureType3D      = kSourceTextureType == kTextureType3D;

constant bool kSourceTexture2Type2D      = kSourceTexture2Type == kTextureType2D;
constant bool kSourceTexture2Type2DArray = kSourceTexture2Type == kTextureType2DArray;
constant bool kSourceTexture2Type2DMS    = kSourceTexture2Type == kTextureType2DMultisample;
constant bool kSourceTexture2TypeCube    = kSourceTexture2Type == kTextureTypeCube;

struct BlitParams
{
    // xy: lower left, zw: upper right
    float4 srcTexCoords;
    // When readNearestTexel is set, the GL_NEAREST source texel of destination texel
    // nearestDstOrigin + m, in each axis, is nearestSrcBase + nearestSrcSign * t, with
    // t = nearestQ0 + m * nearestA + (nearestR0 + m * nearestB) / nearestDenominator, computed in
    // integers, and nearestR0 and nearestB in [0, nearestDenominator). In an axis whose
    // nearestDenominator is 0, it is computed from the texture coordinates instead.
    int2 nearestQ0;
    int2 nearestA;
    uint2 nearestR0;
    uint2 nearestB;
    uint2 nearestDenominator;
    int2 nearestSrcBase;
    int2 nearestSrcSign;
    int2 nearestDstOrigin;
    int srcLevel;  // Source texture level.
    int srcLayer;  // Source texture layer.
    bool dstLuminance;  // destination texture is luminance. Unused by depth & stencil blitting.
    bool srcSwapXY;     // swap x and y of the source texture coordinates.
    // Read the GL_NEAREST texel of the nearest* mapping instead of sampling. Unused by depth &
    // stencil blitting.
    bool readNearestTexel;
    // Sample the center of the texel of the nearest* mapping in the axes whose nearestDenominator
    // isn't 0, and the texture coordinates in the others. Unused by depth & stencil blitting.
    bool sampleExactAxes;
    uint8_t padding[4];
    // Row-major YCbCr->RGB matrix used when kSourceIsYUV: rgb[i] = dot(colorMatrix[i], float4(y,cb,cr,1)).
    float4 colorMatrix[3];
    // Scale from the luma texture coordinates to the chroma texture coordinates when kSourceIsYUV.
    float2 chromaTexCoordScale;
    float2 padding2;
};

struct BlitVSOut
{
    float4 position [[position]];
    float2 texCoords [[center_no_perspective, user(locn1)]];
};

vertex BlitVSOut blitVS(unsigned int vid [[vertex_id]], constant BlitParams &options [[buffer(0)]])
{
    BlitVSOut output;
    output.position.xy = select(float2(-1.0f), float2(1.0f), bool2(vid & uint2(2, 1)));
    output.position.zw = float2(0.0, 1.0);
    output.texCoords = select(options.srcTexCoords.xy, options.srcTexCoords.zw, bool2(vid & uint2(2, 1)));
    if (options.srcSwapXY)
    {
        output.texCoords = output.texCoords.yx;
    }

    return output;
}

template <typename SrcTexture2d>
static uint2 getImageCoords(SrcTexture2d srcTexture, float2 texCoords)
{
    uint2 dimens(srcTexture.get_width(), srcTexture.get_height());
    uint2 coords = uint2(texCoords * float2(dimens));

    return coords;
}

// floor((r0 + m * b) / d), computed exactly. r0 + m * b fits in 64 bits, and usually in 32 bits,
// where the division is faster.
static inline uint blitDivide(uint r0, uint m, uint b, uint d)
{
    ulong numerator = ulong(r0) + ulong(m) * ulong(b);
    if (numerator <= ulong(0xFFFFFFFFu))
    {
        return uint(numerator) / d;
    }
    return uint(numerator / ulong(d));
}

// Returns the GL_NEAREST texel of the fragment, in a source level of the given size, clamped to it.
// It is computed exactly in integers from the fragment position, unlike the interpolated texture
// coordinates, which can be on either side of an edge between texels, except in the axes without
// an integer mapping.
static inline uint2 blitTexelCoords(uint2 size,
                                    float4 position,
                                    float2 texCoords,
                                    constant BlitParams &options)
{
    int2 maxCoord    = int2(size) - 1;
    int2 approximate = int2(clamp(floor(texCoords * float2(size)), float2(0.0), float2(maxCoord)));
    // The fragments are in the viewport, which starts at nearestDstOrigin.
    uint2 m = uint2(max(int2(position.xy) - options.nearestDstOrigin, int2(0)));
    uint2 d = options.nearestDenominator;
    uint2 f = uint2(blitDivide(options.nearestR0.x, m.x, options.nearestB.x, max(d.x, 1u)),
                    blitDivide(options.nearestR0.y, m.y, options.nearestB.y, max(d.y, 1u)));
    // q0 + m * a doesn't overflow for the source texels in the read framebuffer, but its terms
    // can, so the sum is computed in unsigned integers, which wrap.
    int2 t     = as_type<int2>(as_type<uint2>(options.nearestQ0) +
                               m * as_type<uint2>(options.nearestA) + f);
    int2 exact = options.nearestSrcBase + options.nearestSrcSign * t;
    return uint2(clamp(select(approximate, exact, d != uint2(0)), int2(0), maxCoord));
}

template <typename SrcTexture>
static inline uint2 blitTexelCoords(SrcTexture srcTexture,
                                    float4 position,
                                    float2 texCoords,
                                    constant BlitParams &options)
{
    uint level = options.srcLevel;
    return blitTexelCoords(uint2(srcTexture.get_width(level), srcTexture.get_height(level)),
                           position, texCoords, options);
}

template <typename T>
static inline uint2 blitTexelCoords(texture2d_ms<T> srcTexture,
                                    float4 position,
                                    float2 texCoords,
                                    constant BlitParams &options)
{
    return blitTexelCoords(uint2(srcTexture.get_width(), srcTexture.get_height()), position,
                           texCoords, options);
}

// The texture coordinates that a GL_LINEAR blit samples. In the axes whose nearestDenominator isn't
// 0, the blit doesn't scale, so no filtering is applied (OpenGL ES 3.0 specification, section
// 4.3.3), and the coordinate is the center of the texel of the exact mapping. In the other axes, it
// is the interpolated texture coordinate.
template <typename SrcTexture>
static inline float2 blitLinearTexCoords(SrcTexture srcTexture,
                                         float4 position,
                                         float2 texCoords,
                                         constant BlitParams &options)
{
    if (!options.sampleExactAxes)
    {
        return texCoords;
    }
    uint level   = options.srcLevel;
    float2 size  = float2(srcTexture.get_width(level), srcTexture.get_height(level));
    float2 exact = (float2(blitTexelCoords(srcTexture, position, texCoords, options)) + 0.5) / size;
    return select(texCoords, exact, options.nearestDenominator != uint2(0));
}

template <typename T>
static inline vec<T, 4> blitSampleTextureMS(texture2d_ms<T> srcTexture,
                                            float4 position,
                                            float2 texCoords,
                                            constant BlitParams &options)
{
    uint2 coords = options.readNearestTexel
                       ? blitTexelCoords(srcTexture, position, texCoords, options)
                       : getImageCoords(srcTexture, texCoords);
    return resolveTextureMS(srcTexture, coords);
}

template <typename T>
static inline vec<T, 4> blitSampleTexture3D(texture3d<T> srcTexture,
                                            sampler textureSampler,
                                            float2 texCoords,
                                            constant BlitParams &options)
{
    uint depth   = srcTexture.get_depth(options.srcLevel);
    float zCoord = (float(options.srcLayer) + 0.5) / float(depth);

    return srcTexture.sample(textureSampler, float3(texCoords, zCoord), level(options.srcLevel));
}

// clang-format off
#define BLIT_COLOR_FS_PARAMS(TYPE)                                                               \
    BlitVSOut input [[stage_in]],                                                                \
    texture2d<TYPE> srcTexture2d [[texture(0), function_constant(kSourceTextureType2D)]],        \
    texture2d_array<TYPE> srcTexture2dArray                                                      \
    [[texture(0), function_constant(kSourceTextureType2DArray)]],                                \
    texture2d_ms<TYPE> srcTexture2dMS [[texture(0), function_constant(kSourceTextureType2DMS)]], \
    texturecube<TYPE> srcTextureCube [[texture(0), function_constant(kSourceTextureTypeCube)]],  \
    texture3d<TYPE> srcTexture3d [[texture(0), function_constant(kSourceTextureType3D)]],        \
    texture2d<float> srcChromaTexture [[texture(2), function_constant(kSourceIsYUV)]],           \
    sampler textureSampler [[sampler(0)]],                                                       \
    constant BlitParams &options [[buffer(0)]]
// clang-format on

#define FORWARD_BLIT_COLOR_FS_PARAMS                                                            \
    input, srcTexture2d, srcTexture2dArray, srcTexture2dMS, srcTextureCube, srcTexture3d,       \
        srcChromaTexture, textureSampler, options

template <typename T>
static inline vec<T, 4> blitReadTexture(BLIT_COLOR_FS_PARAMS(T))
{
    vec<T, 4> output;

    if (kSourceIsYUV)
    {
        // Multiplanar NV12: sample luma (R8) and chroma (RG8) planes, convert to RGB with the
        // colorspace matrix.  Narrow range footroom and headroom convert to values outside
        // [0, 1], so clamp.  The source is opaque and not sRGB, so no alpha / sRGB
        // post-processing is applied.
        float yValue =
            srcTexture2d.sample(textureSampler, input.texCoords, level(options.srcLevel)).r;
        // Luma position p, in texels, maps to chroma position p / 2. The chroma plane has half
        // the luma size, rounded up, so the normalized coordinates need a scale for odd sizes.
        float2 cbcr = srcChromaTexture
                          .sample(textureSampler, input.texCoords * options.chromaTexCoordScale,
                                  level(options.srcLevel))
                          .rg;
        float4 yuv = float4(yValue, cbcr.x, cbcr.y, 1.0);
        float3 rgb = saturate(float3(dot(options.colorMatrix[0], yuv),
                                     dot(options.colorMatrix[1], yuv),
                                     dot(options.colorMatrix[2], yuv)));
        output     = vec<T, 4>(rgb.r, rgb.g, rgb.b, 1.0);
        if (options.dstLuminance)
        {
            output.g = output.b = output.r;
        }
        return output;
    }

    switch (kSourceTextureType)
    {
        case kTextureType2D:
            if (options.readNearestTexel)
            {
                output = srcTexture2d.read(
                    blitTexelCoords(srcTexture2d, input.position, input.texCoords, options),
                    uint(options.srcLevel));
                break;
            }
            output = srcTexture2d.sample(
                textureSampler,
                blitLinearTexCoords(srcTexture2d, input.position, input.texCoords, options),
                level(options.srcLevel));
            break;
        case kTextureType2DArray:
            if (options.readNearestTexel)
            {
                output = srcTexture2dArray.read(
                    blitTexelCoords(srcTexture2dArray, input.position, input.texCoords, options),
                    uint(options.srcLayer), uint(options.srcLevel));
                break;
            }
            output = srcTexture2dArray.sample(
                textureSampler,
                blitLinearTexCoords(srcTexture2dArray, input.position, input.texCoords, options),
                options.srcLayer, level(options.srcLevel));
            break;
        case kTextureType2DMultisample:
            output = blitSampleTextureMS(srcTexture2dMS, input.position, input.texCoords, options);
            break;
        case kTextureTypeCube:
            if (options.readNearestTexel)
            {
                output = srcTextureCube.read(
                    blitTexelCoords(srcTextureCube, input.position, input.texCoords, options),
                    uint(options.srcLayer), uint(options.srcLevel));
                break;
            }
            output = srcTextureCube.sample(
                textureSampler,
                cubeTexcoords(
                    blitLinearTexCoords(srcTextureCube, input.position, input.texCoords, options),
                    options.srcLayer),
                level(options.srcLevel));
            break;
        case kTextureType3D:
            if (options.readNearestTexel)
            {
                output = srcTexture3d.read(
                    uint3(blitTexelCoords(srcTexture3d, input.position, input.texCoords, options),
                          uint(options.srcLayer)),
                    uint(options.srcLevel));
                break;
            }
            output = blitSampleTexture3D(
                srcTexture3d, textureSampler,
                blitLinearTexCoords(srcTexture3d, input.position, input.texCoords, options),
                options);
            break;
    }

    if (kTransformLinearToSrgb) {
        output.x = linearToSRGB(output.x);
        output.y = linearToSRGB(output.y);
        output.z = linearToSRGB(output.z);
    }
    if (kUnmultiplyAlpha)
    {
        if (output.a != 0.0)
        {
            output.xyz /= output.a;
        }
    }
    if (kPremultiplyAlpha)
    {
        output.xyz *= output.a;
    }

    if (options.dstLuminance)
    {
        output.g = output.b = output.r;
    }

    return output;
}

template <typename T>
static inline MultipleColorOutputs<T> blitFS(BLIT_COLOR_FS_PARAMS(T))
{
    vec<T, 4> output = blitReadTexture(FORWARD_BLIT_COLOR_FS_PARAMS);

    return toMultipleColorOutputs(output);
}

fragment MultipleColorOutputs<float> blitFloatFS(BLIT_COLOR_FS_PARAMS(float))
{
    return blitFS(FORWARD_BLIT_COLOR_FS_PARAMS);
}
fragment MultipleColorOutputs<int> blitIntFS(BLIT_COLOR_FS_PARAMS(int))
{
    return blitFS(FORWARD_BLIT_COLOR_FS_PARAMS);
}
fragment MultipleColorOutputs<uint> blitUIntFS(BLIT_COLOR_FS_PARAMS(uint))
{
    return blitFS(FORWARD_BLIT_COLOR_FS_PARAMS);
}

fragment MultipleColorOutputs<uint> copyTextureFloatToUIntFS(BLIT_COLOR_FS_PARAMS(float))
{
    float4 inputColor = blitReadTexture<>(FORWARD_BLIT_COLOR_FS_PARAMS);
    uint4 output = uint4(inputColor * float4(255.0));

    return toMultipleColorOutputs(output);
}

// Depth & stencil blitting.
struct FragmentDepthOut
{
    float depth [[depth(any)]];
};

static inline float sampleDepth(
    texture2d<float> srcTexture2d [[function_constant(kSourceTextureType2D)]],
    texture2d_array<float> srcTexture2dArray [[function_constant(kSourceTextureType2DArray)]],
    texture2d_ms<float> srcTexture2dMS [[function_constant(kSourceTextureType2DMS)]],
    texturecube<float> srcTextureCube [[function_constant(kSourceTextureTypeCube)]],
    float2 texCoords,
    constant BlitParams &options)
{
    float4 output;

    constexpr sampler textureSampler(mag_filter::nearest, min_filter::nearest);

    switch (kSourceTextureType)
    {
        case kTextureType2D:
            output = srcTexture2d.sample(textureSampler, texCoords, level(options.srcLevel));
            break;
        case kTextureType2DArray:
            output = srcTexture2dArray.sample(textureSampler, texCoords, options.srcLayer,
                                              level(options.srcLevel));
            break;
        case kTextureType2DMultisample:
            // Always use sample 0 for depth resolve:
            output = srcTexture2dMS.read(getImageCoords(srcTexture2dMS, texCoords), 0);
            break;
        case kTextureTypeCube:
            output =
                srcTextureCube.sample(textureSampler, cubeTexcoords(texCoords, options.srcLayer),
                                      level(options.srcLevel));
            break;
    }

    return output.r;
}

fragment FragmentDepthOut blitDepthFS(BlitVSOut input [[stage_in]],
                                      texture2d<float> srcTexture2d
                                      [[texture(0), function_constant(kSourceTextureType2D)]],
                                      texture2d_array<float> srcTexture2dArray
                                      [[texture(0), function_constant(kSourceTextureType2DArray)]],
                                      texture2d_ms<float> srcTexture2dMS
                                      [[texture(0), function_constant(kSourceTextureType2DMS)]],
                                      texturecube<float> srcTextureCube
                                      [[texture(0), function_constant(kSourceTextureTypeCube)]],
                                      constant BlitParams &options [[buffer(0)]])
{
    FragmentDepthOut re;

    re.depth = sampleDepth(srcTexture2d, srcTexture2dArray, srcTexture2dMS, srcTextureCube,
                           input.texCoords, options);

    return re;
}

static inline uint32_t sampleStencil(
    texture2d<uint32_t> srcTexture2d [[function_constant(kSourceTexture2Type2D)]],
    texture2d_array<uint32_t> srcTexture2dArray [[function_constant(kSourceTexture2Type2DArray)]],
    texture2d_ms<uint32_t> srcTexture2dMS [[function_constant(kSourceTexture2Type2DMS)]],
    texturecube<uint32_t> srcTextureCube [[function_constant(kSourceTexture2TypeCube)]],
    float2 texCoords,
    int srcLevel,
    int srcLayer)
{
    uint4 output;
    constexpr sampler textureSampler(mag_filter::nearest, min_filter::nearest);

    switch (kSourceTexture2Type)
    {
        case kTextureType2D:
            output = srcTexture2d.sample(textureSampler, texCoords, level(srcLevel));
            break;
        case kTextureType2DArray:
            output = srcTexture2dArray.sample(textureSampler, texCoords, srcLayer, level(srcLevel));
            break;
        case kTextureType2DMultisample:
            // Always use sample 0 for stencil resolve:
            output = srcTexture2dMS.read(getImageCoords(srcTexture2dMS, texCoords), 0);
            break;
        case kTextureTypeCube:
            output = srcTextureCube.sample(textureSampler, cubeTexcoords(texCoords, srcLayer),
                                           level(srcLevel));
            break;
    }

    return output.r;
}

// Write stencil to a buffer
struct BlitStencilToBufferParams
{
    float2 srcStartTexCoords;
    float2 srcTexCoordSteps;
    int srcLevel;
    int srcLayer;

    uint2 dstSize;
    uint dstBufferRowPitch;
    // Is multisample resolve needed?
    bool resolveMS;
};

kernel void blitStencilToBufferCS(ushort2 gIndices [[thread_position_in_grid]],
                                  texture2d<uint32_t> srcTexture2d
                                  [[texture(1), function_constant(kSourceTexture2Type2D)]],
                                  texture2d_array<uint32_t> srcTexture2dArray
                                  [[texture(1), function_constant(kSourceTexture2Type2DArray)]],
                                  texture2d_ms<uint32_t> srcTexture2dMS
                                  [[texture(1), function_constant(kSourceTexture2Type2DMS)]],
                                  texturecube<uint32_t> srcTextureCube
                                  [[texture(1), function_constant(kSourceTexture2TypeCube)]],
                                  constant BlitStencilToBufferParams &options [[buffer(0)]],
                                  device uchar *buffer [[buffer(1)]])
{
    if (gIndices.x >= options.dstSize.x || gIndices.y >= options.dstSize.y)
    {
        return;
    }

    float2 srcTexCoords = options.srcStartTexCoords + float2(gIndices) * options.srcTexCoordSteps;

    if (kSourceTexture2Type == kTextureType2DMultisample && !options.resolveMS)
    {
        uint samples      = srcTexture2dMS.get_num_samples();
        uint2 imageCoords = getImageCoords(srcTexture2dMS, srcTexCoords);
        uint bufferOffset = options.dstBufferRowPitch * gIndices.y + samples * gIndices.x;

        for (uint sample = 0; sample < samples; ++sample)
        {
            uint stencilPerSample         = srcTexture2dMS.read(imageCoords, sample).r;
            buffer[bufferOffset + sample] = static_cast<uchar>(stencilPerSample);
        }
    }
    else
    {
        uint32_t stencil =
            sampleStencil(srcTexture2d, srcTexture2dArray, srcTexture2dMS, srcTextureCube,
                          srcTexCoords, options.srcLevel, options.srcLayer);

        buffer[options.dstBufferRowPitch * gIndices.y + gIndices.x] = static_cast<uchar>(stencil);
    }
}

// Fragment's stencil output is only available since Metal 2.1
@@#if __METAL_VERSION__ >= 210

struct FragmentStencilOut
{
    uint32_t stencil [[stencil]];
};

struct FragmentDepthStencilOut
{
    float depth [[depth(any)]];
    uint32_t stencil [[stencil]];
};

fragment FragmentStencilOut blitStencilFS(
    BlitVSOut input [[stage_in]],
    texture2d<uint32_t> srcTexture2d [[texture(1), function_constant(kSourceTexture2Type2D)]],
    texture2d_array<uint32_t> srcTexture2dArray
    [[texture(1), function_constant(kSourceTexture2Type2DArray)]],
    texture2d_ms<uint32_t> srcTexture2dMS
    [[texture(1), function_constant(kSourceTexture2Type2DMS)]],
    texturecube<uint32_t> srcTextureCube [[texture(1), function_constant(kSourceTexture2TypeCube)]],
    constant BlitParams &options [[buffer(0)]])
{
    FragmentStencilOut re;

    re.stencil = sampleStencil(srcTexture2d, srcTexture2dArray, srcTexture2dMS, srcTextureCube,
                               input.texCoords, options.srcLevel, options.srcLayer);

    return re;
}

fragment FragmentDepthStencilOut blitDepthStencilFS(
    BlitVSOut input [[stage_in]],
    // Source depth texture
    texture2d<float> srcDepthTexture2d [[texture(0), function_constant(kSourceTextureType2D)]],
    texture2d_array<float> srcDepthTexture2dArray
    [[texture(0), function_constant(kSourceTextureType2DArray)]],
    texture2d_ms<float> srcDepthTexture2dMS
    [[texture(0), function_constant(kSourceTextureType2DMS)]],
    texturecube<float> srcDepthTextureCube
    [[texture(0), function_constant(kSourceTextureTypeCube)]],

    // Source stencil texture
    texture2d<uint32_t> srcStencilTexture2d
    [[texture(1), function_constant(kSourceTexture2Type2D)]],
    texture2d_array<uint32_t> srcStencilTexture2dArray
    [[texture(1), function_constant(kSourceTexture2Type2DArray)]],
    texture2d_ms<uint32_t> srcStencilTexture2dMS
    [[texture(1), function_constant(kSourceTexture2Type2DMS)]],
    texturecube<uint32_t> srcStencilTextureCube
    [[texture(1), function_constant(kSourceTexture2TypeCube)]],

    constant BlitParams &options [[buffer(0)]])
{
    FragmentDepthStencilOut re;

    re.depth = sampleDepth(srcDepthTexture2d, srcDepthTexture2dArray, srcDepthTexture2dMS,
                           srcDepthTextureCube, input.texCoords, options);
    re.stencil =
        sampleStencil(srcStencilTexture2d, srcStencilTexture2dArray, srcStencilTexture2dMS,
                      srcStencilTextureCube, input.texCoords, options.srcLevel, options.srcLayer);
    return re;
}
@@#endif  // __METAL_VERSION__ >= 210
