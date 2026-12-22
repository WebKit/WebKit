/*
 * Copyright (C) 2023 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "MetalFunctionWriter.h"

#include "API.h"
#include "AST.h"
#include "ASTInterpolateAttribute.h"
#include "ASTStringDumper.h"
#include "ASTVisitor.h"
#include "CallGraph.h"
#include "Constraints.h"
#include "Types.h"
#include "WGSLShaderModule.h"
#include <limits>
#include <numbers>
#include <wtf/Borrow.h>
#include <wtf/HashSet.h>
#include <wtf/OptionSet.h>
#include <wtf/SetForScope.h>
#include <wtf/SortedArrayMap.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringBuilder.h>

namespace WGSL {

namespace Metal {

ASCIILiteral hdrToSDRMetalSource()
{
    return
        "// targetHeadroom is the linear HDR headroom the result is tone mapped to, at least 1, which is SDR,\n"
        "// or 0 for none at all, which keeps all of the frame's headroom.\n"
        "//\n"
        "// Decodes PQ (SMPTE ST 2084) or HLG (ITU-R BT.2100) rgb to linear light in the frame's own primaries,\n"
        "// scaled so that 1.0 is SDR white. Keeping all of the headroom, 1.0 is the 203 nit reference white\n"
        "// of ITU-R BT.2408, as WebKit takes it to be for HDR images too, and what is brighter comes out above\n"
        "// 1.0. Tone mapped to SDR, 1.0 is 440 nits, which is where that matches CoreGraphics. In between,\n"
        "// which nothing specifies yet, it is 203 nits plus 237 divided by the headroom.\n"
        "static float3 __wgslDecodeHDR(float3 encoded, bool isHLG, float targetHeadroom)\n"
        "{\n"
        "    float const referenceWhiteNits = targetHeadroom > 0.0f ? 203.0f + 237.0f / targetHeadroom : 203.0f;\n"
        "    if (!isHLG) {\n"
        "        constexpr float m1 = 0.1593017578125f, m2 = 78.84375f, c1 = 0.8359375f, c2 = 18.8515625f, c3 = 18.6875f;\n"
        "        float3 const p = pow(encoded, 1.0f / m2);\n"
        "        return pow(max(p - c1, 0.0f) / (c2 - c3 * p), 1.0f / m1) * (10000.0f / referenceWhiteNits);\n"
        "    }\n"
        "    constexpr float a = 0.17883277f, b = 0.28466892f, c = 0.55991073f;\n"
        "    float3 const scene = select((exp((encoded - c) / a) + b) / 12.0f, encoded * encoded / 3.0f, encoded <= 0.5f);\n"
        "    // The HLG OOTF for a 1000 nit display: a gamma of 1.2 applied through the luminance.\n"
        "    float const sceneLuminance = dot(scene, float3(0.2627f, 0.6780f, 0.0593f));\n"
        "    return scene * pow(max(sceneLuminance, 1e-6f), 0.2f) * (1000.0f / referenceWhiteNits);\n"
        "}\n"
        "\n"
        "// Leaves everything up to half of the target headroom alone, and rolls what is above it off towards\n"
        "// the headroom with a slope that starts out matching, so what fits is not dimmed. To SDR, that is\n"
        "// half of SDR white rolled off towards 1.0. It scales the color by its luminance, to keep the hue of\n"
        "// what it compresses. A target headroom of 0 leaves everything alone.\n"
        "static float3 __wgslToneMapHDR(float3 linearLight, float targetHeadroom)\n"
        "{\n"
        "    if (targetHeadroom <= 0.0f)\n"
        "        return linearLight;\n"
        "    float const knee = 0.5f * targetHeadroom;\n"
        "    float const luminance = dot(linearLight, float3(0.2627f, 0.6780f, 0.0593f));\n"
        "    if (luminance <= knee)\n"
        "        return linearLight;\n"
        "    float const excess = luminance - knee;\n"
        "    float const mapped = knee + (targetHeadroom - knee) * excess / (excess + (targetHeadroom - knee));\n"
        "    return linearLight * (mapped / luminance);\n"
        "}\n"
        "\n"
        "// Encodes HDR linear light, which was decoded and tone mapped to targetHeadroom, for an sRGB-encoded\n"
        "// color space. Two curves are used:\n"
        "// - With a targetHeadroom of 1, which is SDR, the pure 2.4 gamma of ITU-R BT.1886, the way a video\n"
        "//   signal is encoded, as CoreGraphics does when it brings HDR video down to SDR.\n"
        "// - With a targetHeadroom of 2 or more, or none, the sRGB curve, which is how SDR is encoded, so that\n"
        "//   what is drawn to an extended range surface decodes to the light it was.\n"
        "// Switching from one to the other at exactly 1 would step shadows down just above it, where the headroom\n"
        "// of a display often is, so in between they are blended. (Nothing specifies that blend.)\n"
        "static float3 __wgslEncodeHDR(float3 linearLight, float targetHeadroom)\n"
        "{\n"
        "    float3 const magnitude = abs(linearLight);\n"
        "    float3 const gamma = pow(magnitude, 1.0f / 2.4f);\n"
        "    float3 const srgb = select(1.055f * gamma - 0.055f, magnitude * 12.92f, magnitude <= 0.0031308f);\n"
        "    float const blend = targetHeadroom > 0.0f ? saturate(targetHeadroom - 1.0f) : 1.0f;\n"
        "    return sign(linearLight) * mix(gamma, srgb, blend);\n"
        "}\n"_s;
}

#define DECLARE_OPAQUE_SCOPE "volatile uint32_t __wgslEnsureSwitchClauseScope = 0; if (!__wgslEnsureSwitchClauseScope)"

// Variadic so that helper bodies may contain top-level commas, e.g. in a
// template parameter list
#define STRINGIFY_(...) #__VA_ARGS__##_s
#define STRINGIFY(...) STRINGIFY_(__VA_ARGS__)

// Takes the helper's Metal Shading Language already spelled as text, which keeps the identifiers it
// declares out of the C++ token stream. Those identifiers are prefixed with underscores so that they
// cannot collide with a shader's own names, since WGSL rejects an identifier beginning with two
// underscores, and that same spelling is reserved to the implementation in C++.
#define DEFINE_HELPER_TEXT(__name, __text) \
    void emit##__name() { m_output.append(__text); } \
    bool didEmit##__name { false };

#define DEFINE_HELPER(__name, ...) DEFINE_HELPER_TEXT(__name, STRINGIFY(__VA_ARGS__))

#define DEFINE_BOUND_HELPER_RENAMED(__name, __capitalizedName, __metalFunction, __lowerBound, __upperBound, ...) \
    DEFINE_HELPER(__capitalizedName,  \
    template <typename T> \
    T __wgsl##__capitalizedName(T value) \
    { \
        return __metalFunction(select(value, T(0), value < T(__lowerBound) || value > T(__upperBound))); \
    })

#define DEFINE_BOUND_HELPER(__name, __capitalizedName, __lowerBound, __upperBound, ...) \
    DEFINE_BOUND_HELPER_RENAMED(__name, __capitalizedName, __name, __lowerBound, __upperBound, __VA_ARGS__)

#define DEFINE_VOLATILE_BOUND_HELPER_RENAMED(__name, __capitalizedName, __metalFunction, __lowerBound, __upperBound, ...) \
    DEFINE_HELPER(__capitalizedName,  \
    template <typename T> \
    T __wgsl##__capitalizedName(T value) \
    { \
    if constexpr(__wgslMetalAppleGPUFamily < 9) { \n\
        volatile auto result = __metalFunction(select(value, T(0), value < T(__lowerBound) || value > T(__upperBound))); \
        return result; \
    } else { \n\
        return __metalFunction(select(value, T(0), value < T(__lowerBound) || value > T(__upperBound))); \
    }\n \
    })

#define DEFINE_VOLATILE_BOUND_HELPER(__name, __capitalizedName, __lowerBound, __upperBound, ...) \
    DEFINE_VOLATILE_BOUND_HELPER_RENAMED(__name, __capitalizedName, __name, __lowerBound, __upperBound, __VA_ARGS__)

#define DEFINE_VOLATILE_HELPER_RENAMED(__name, __capitalizedName) \
    DEFINE_HELPER(__capitalizedName, \
    template <typename T>\n \
    auto __wgsl##__capitalizedName(T value)\n \
    {\n \
        if constexpr(__wgslMetalAppleGPUFamily < 9) { \n\
            volatile auto result = __name(value);\n \
            return result;\n \
        } else { \n\
            auto result = __name(value);\n \
            return result;\n \
        }\n \
    }\n)

#define DEFINE_VOLATILE_HELPER(__name, __capitalizedName) \
    DEFINE_VOLATILE_HELPER_RENAMED(__name, __capitalizedName)

struct HelperGenerator {
    StringBuilder& m_output;

    HelperGenerator(StringBuilder& output)
        : m_output(output)
    {
    }

DEFINE_BOUND_HELPER(acos, Acos, -1, 1)
DEFINE_BOUND_HELPER(asin, Asin, -1, 1)
DEFINE_BOUND_HELPER(acosh, Acosh, 1, numeric_limits<T>::max())
DEFINE_BOUND_HELPER(atanh, Atanh, -1, 1)
DEFINE_BOUND_HELPER_RENAMED(inverseSqrt, InverseSqrt, rsqrt, 0, numeric_limits<T>::infinity())
DEFINE_VOLATILE_BOUND_HELPER(log, Log, 0, numeric_limits<T>::infinity())
DEFINE_BOUND_HELPER(log2, Log2, 0, numeric_limits<T>::infinity())
DEFINE_BOUND_HELPER(sqrt, Sqrt, 0, numeric_limits<T>::infinity())
DEFINE_VOLATILE_HELPER(pack_float_to_snorm2x16, PackFloatToSnorm2x16)
DEFINE_VOLATILE_HELPER(pack_float_to_unorm2x16, PackFloatToUnorm2x16)
DEFINE_VOLATILE_HELPER(pack_float_to_snorm4x8, PackFloatToSnorm4x8)
DEFINE_VOLATILE_HELPER(pack_float_to_unorm4x8, PackFloatToUnorm4x8)

// These helpers take their texture by constant reference, as every function the shader declares does;
// see FunctionDefinitionWriter::emitTextureReference() for why a texture is never copied.
DEFINE_HELPER_TEXT(TextureSampleBaseClampToEdge,
    "float4 __wgslTextureSampleBaseClampToEdge(const constant texture2d<float>& __texture, sampler __sampler, float2 __coords)\n"
    "{\n"
    "    float2 const __bounds = (float2(0.5f) / float2(uint2(__texture.get_width(), __texture.get_height())));\n"
    "    return __texture.sample(__sampler, clamp(__coords, __bounds, float2(1.0f) - __bounds));\n"
    "}\n"_s)

// The frame's alpha arrives in the second plane's alpha channel: a single-plane frame's second plane
// is a swizzled view of its own texture, which puts the frame's alpha there, and a decoded frame's
// chroma plane has no alpha channel of its own, so sampling it yields 1. Both kinds of frame
// therefore take this one path. Sampling an external texture produces premultiplied values, and the
// second plane's blue channel says whether plane 0 already holds premultiplied color: a real chroma
// plane samples it as 0, and so does a single-plane frame the import path left with straight alpha, so
// only those get multiplied here. Premultiplying up front matters for a filtering sampler, which has
// to filter color that was already premultiplied rather than premultiply the filtered result.
//
// The coordinate is clamped to half a texel of the frame, which is the first plane's size, since that
// is what textureDimensions() reports. A subsampled second plane needs a wider bound than that, but
// applying the wider one to both planes would move the first plane's edge texels inward by up to a
// whole texel - with a subsampled chroma plane the bound lands exactly on the boundary between the
// first two texels, so the frame's first row and column are lost. Each plane therefore gets clamped
// to its own edge, which leaves the first plane spec-exact and still keeps a repeating address mode
// from wrapping the far edge of the second plane into the near one.
//
// An external texture appears to the shader as one 2D texture of the frame's size, so the caller's
// filter applies to that image and not to the planes it is reconstructed from. A subsampled chroma
// plane therefore has to be interpolated up to the first plane's grid whatever the caller asked for:
// sampling it nearest would give every 2x2 block one flat chroma value, which is what made a nearest
// sampler disagree with copyExternalImageToTexture on the same frame. A second plane that is not
// subsampled belongs to a single-plane frame, where it is a full-resolution swizzled view carrying the
// alpha and the premultiplied flag, and filtering those would defeat a nearest sampler, so that case
// keeps the caller's sampler. Interpolating needs no address mode of its own because the coordinate is
// already clamped inside the plane's outermost texel centers, so no tap can leave the texture.
DEFINE_HELPER_TEXT(TextureExternalSampleBaseClampToEdge,
    "float4 __wgslTextureSampleBaseClampToEdge(texture_external __texture, sampler __sampler, float2 __inputCoords)\n"
    "{\n"
    "    constexpr sampler __reconstructionSampler(coord::normalized, address::clamp_to_edge, filter::linear);\n"
    "    uint2 const __firstPlaneSize = uint2(__texture.FirstPlane.get_width(), __texture.FirstPlane.get_height());\n"
    "    uint2 const __secondPlaneSize = uint2(__texture.SecondPlane.get_width(), __texture.SecondPlane.get_height());\n"
    "    float2 const __lumaBounds = (float2(0.5f) / float2(__firstPlaneSize));\n"
    "    float2 const __chromaBounds = (float2(0.5f) / float2(__secondPlaneSize));\n"
    "    float2 const __coords = clamp((__texture.UVRemapMatrix * float3(__inputCoords, 1)).xy, __lumaBounds, float2(1.0f) - __lumaBounds);\n"
    "    float2 const __secondCoords = clamp(__coords, __chromaBounds, float2(1.0f) - __chromaBounds);\n"
    "    float const __y = __texture.FirstPlane.sample(__sampler, __coords).r;\n"
    "    float4 const __second = all(__secondPlaneSize == __firstPlaneSize)\n"
    "        ? __texture.SecondPlane.sample(__sampler, __secondCoords)\n"
    "        : __texture.SecondPlane.sample(__reconstructionSampler, __secondCoords);\n"
    "    float3 const __rgb = __texture.ColorSpaceConversionMatrix * float4(float3(__y, __second.rg), 1);\n"
    "    return __texture.to_destination_color_space(__rgb, __second.a, __second.b);\n"
    "}\n"_s)

// Apple GPUs drop sample()'s constant offset in the packed mip tail of a non-power-of-two texture, so
// there it is folded into the normalized coordinate instead, which is exact for every address mode.
DEFINE_HELPER_TEXT(TextureSampleBiasWithOffset2d,
    "template<int __x, int __y>\n"
    "float4 __wgslTextureSampleBiasWithOffset(const constant texture2d<float>& __texture, sampler __sampler, float2 __coords, float __bias)\n"
    "{\n"
    "    if constexpr(__wgslMetalAppleGPUFamily <= 9) {\n"
    "        uint2 const __size = uint2(__texture.get_width(), __texture.get_height());\n"
    "        if (!all((__size & (__size - 1u)) == 0u)) {\n"
    "            uint const __levels = __texture.get_num_mip_levels();\n"
    "            float const __lod = clamp(__texture.calculate_clamped_lod(__sampler, __coords * exp2(__bias)), 0.0f, float(__levels - 1));\n"
    "            uint const __low = uint(__lod);\n"
    "            uint const __high = min(__low + 1u, __levels - 1u);\n"
    "            uint2 const __lowSize = uint2(__texture.get_width(__low), __texture.get_height(__low));\n"
    "            uint2 const __highSize = uint2(__texture.get_width(__high), __texture.get_height(__high));\n"
    "            if (!all(min(__lowSize, __highSize) >= 8u)) {\n"
    "                float2 const __offset = float2(__x, __y);\n"
    "                return mix(__texture.sample(__sampler, __coords + __offset / float2(__lowSize), level(float(__low))),\n"
    "                    __texture.sample(__sampler, __coords + __offset / float2(__highSize), level(float(__high))), __lod - float(__low));\n"
    "            }\n"
    "        }\n"
    "    }\n"
    "    return __texture.sample(__sampler, __coords, bias(__bias), int2(__x, __y));\n"
    "}\n"_s)

DEFINE_HELPER_TEXT(TextureSampleBiasWithOffset2dArray,
    "template<int __x, int __y>\n"
    "float4 __wgslTextureSampleBiasWithOffset(const constant texture2d_array<float>& __texture, sampler __sampler, float2 __coords, uint __arrayIndex, float __bias)\n"
    "{\n"
    "    if constexpr(__wgslMetalAppleGPUFamily <= 9) {\n"
    "        uint2 const __size = uint2(__texture.get_width(), __texture.get_height());\n"
    "        if (!all((__size & (__size - 1u)) == 0u)) {\n"
    "            uint const __levels = __texture.get_num_mip_levels();\n"
    "            float const __lod = clamp(__texture.calculate_clamped_lod(__sampler, __coords * exp2(__bias)), 0.0f, float(__levels - 1));\n"
    "            uint const __low = uint(__lod);\n"
    "            uint const __high = min(__low + 1u, __levels - 1u);\n"
    "            uint2 const __lowSize = uint2(__texture.get_width(__low), __texture.get_height(__low));\n"
    "            uint2 const __highSize = uint2(__texture.get_width(__high), __texture.get_height(__high));\n"
    "            if (!all(min(__lowSize, __highSize) >= 8u)) {\n"
    "                float2 const __offset = float2(__x, __y);\n"
    "                return mix(__texture.sample(__sampler, __coords + __offset / float2(__lowSize), __arrayIndex, level(float(__low))),\n"
    "                    __texture.sample(__sampler, __coords + __offset / float2(__highSize), __arrayIndex, level(float(__high))), __lod - float(__low));\n"
    "            }\n"
    "        }\n"
    "    }\n"
    "    return __texture.sample(__sampler, __coords, __arrayIndex, bias(__bias), int2(__x, __y));\n"
    "}\n"_s)

DEFINE_HELPER_TEXT(TextureSampleBiasWithOffset3d,
    "template<int __x, int __y, int __z>\n"
    "float4 __wgslTextureSampleBiasWithOffset(const constant texture3d<float>& __texture, sampler __sampler, float3 __coords, float __bias)\n"
    "{\n"
    "    if constexpr(__wgslMetalAppleGPUFamily <= 9) {\n"
    "        uint3 const __size = uint3(__texture.get_width(), __texture.get_height(), __texture.get_depth());\n"
    "        if (!all((__size & (__size - 1u)) == 0u)) {\n"
    "            uint const __levels = __texture.get_num_mip_levels();\n"
    "            float const __lod = clamp(__texture.calculate_clamped_lod(__sampler, __coords * exp2(__bias)), 0.0f, float(__levels - 1));\n"
    "            uint const __low = uint(__lod);\n"
    "            uint const __high = min(__low + 1u, __levels - 1u);\n"
    "            uint3 const __lowSize = uint3(__texture.get_width(__low), __texture.get_height(__low), __texture.get_depth(__low));\n"
    "            uint3 const __highSize = uint3(__texture.get_width(__high), __texture.get_height(__high), __texture.get_depth(__high));\n"
    "            if (!all(min(__lowSize, __highSize) >= 8u)) {\n"
    "                float3 const __offset = float3(__x, __y, __z);\n"
    "                return mix(__texture.sample(__sampler, __coords + __offset / float3(__lowSize), level(float(__low))),\n"
    "                    __texture.sample(__sampler, __coords + __offset / float3(__highSize), level(float(__high))), __lod - float(__low));\n"
    "            }\n"
    "        }\n"
    "    }\n"
    "    return __texture.sample(__sampler, __coords, bias(__bias), int3(__x, __y, __z));\n"
    "}\n"_s)

DEFINE_HELPER(NegateInt, \
    template<typename T>\n \
    [[clang::always_inline]] static T __wgslNegateInt(T value)\n \
    {\n \
        return as_type<T>(make_unsigned_t<T>(0) - make_unsigned_t<T>(value)); \
    }\n)

DEFINE_HELPER(AddInt, \
    template<typename T, typename U>\n \
    [[clang::always_inline]] static auto __wgslAddInt(T lhs, U rhs)\n \
    {\n \
        using V = decltype(lhs + rhs); \
        return as_type<V>(make_unsigned_t<V>(lhs) + make_unsigned_t<V>(rhs)); \
    }\n)

DEFINE_HELPER(SubInt, \
    template<typename T, typename U>\n \
    [[clang::always_inline]] static auto __wgslSubInt(T lhs, U rhs)\n \
    {\n \
        using V = decltype(lhs - rhs); \
        return as_type<V>(make_unsigned_t<V>(lhs) - make_unsigned_t<V>(rhs)); \
    }\n)

DEFINE_HELPER(MulInt, \
    template<typename T, typename U>\n \
    [[clang::always_inline]] static auto __wgslMulInt(T lhs, U rhs)\n \
    {\n \
        using V = decltype(lhs * rhs); \
        return as_type<V>(make_unsigned_t<V>(lhs) * make_unsigned_t<V>(rhs)); \
    }\n)

};

#undef DEFINE_TRIG_HELPER
#undef DEFINE_HELPER
#undef DEFINE_HELPER_TEXT
#undef STRINGIFY
#undef STRINGIFY_


class FunctionDefinitionWriter : public AST::Visitor {
public:
    FunctionDefinitionWriter(ShaderModule& shaderModule, StringBuilder& stringBuilder, PrepareResult& prepareResult, const HashMap<RefPtr<StringImpl>, ConstantValue>& constantValues, DeviceState&& deviceState)
        : m_helperGenerator(stringBuilder)
        , m_output(stringBuilder)
        , m_shaderModule(shaderModule)
        , m_prepareResult(prepareResult)
        , m_constantValues(constantValues)
        , m_deviceState(WTF::move(deviceState))
    {
    }

    virtual ~FunctionDefinitionWriter() = default;

    using AST::Visitor::visit;

    void write();

    void visit(AST::Attribute&) override;
    void visit(AST::BuiltinAttribute&) override;
    void visit(AST::LocationAttribute&) override;
    void visit(AST::BlendSrcAttribute&) override;
    void visit(AST::StageAttribute&) override;
    void visit(AST::GroupAttribute&) override;
    void visit(AST::BindingAttribute&) override;
    void visit(AST::WorkgroupSizeAttribute&) override;
    void visit(AST::SizeAttribute&) override;
    void visit(AST::AlignAttribute&) override;
    void visit(AST::InterpolateAttribute&) override;
    void visit(AST::InvariantAttribute&) override;

    void visit(AST::Function&) override;
    void visit(AST::Structure&) override;
    void visit(AST::Variable&) override;
    void visit(AST::ConstAssert&) override;

    void visit(const Type*, AST::Expression&);
    void visit(const Type*, AST::CallExpression&);

    void visit(AST::BoolLiteral&) override;
    void visit(AST::AbstractFloatLiteral&) override;
    void visit(AST::AbstractIntegerLiteral&) override;
    void visit(AST::BinaryExpression&) override;
    void visit(AST::Expression&) override;
    void visit(AST::FieldAccessExpression&) override;
    void visit(AST::Float32Literal&) override;
    void visit(AST::Float16Literal&) override;
    void visit(AST::IdentifierExpression&) override;
    void visit(AST::IndexAccessExpression&) override;
    void visit(AST::PointerDereferenceExpression&) override;
    void visit(AST::UnaryExpression&) override;
    void visit(AST::Signed32Literal&) override;
    void visit(AST::Unsigned32Literal&) override;

    void visit(AST::Statement&) override;
    void visit(AST::AssignmentStatement&) override;
    void visit(AST::CallStatement&) override;
    void visit(AST::CompoundAssignmentStatement&) override;
    void visit(AST::CompoundStatement&) override;
    void visit(AST::DecrementIncrementStatement&) override;
    void visit(AST::DiscardStatement&) override;
    void visit(AST::IfStatement&) override;
    void visit(AST::PhonyAssignmentStatement&) override;
    void visit(AST::ReturnStatement&) override;
    void visit(AST::ForStatement&) override;
    void visit(AST::LoopStatement&) override;
    void visit(AST::Continuing&) override;
    void visit(AST::WhileStatement&) override;
    void visit(AST::SwitchStatement&) override;
    void visit(AST::BreakStatement&) override;
    void visit(AST::ContinueStatement&) override;

    void visit(AST::Parameter&) override;
    void visitArgumentBufferParameter(AST::Parameter&);

    void visit(const Type*, bool shouldPack = false);

    NODELETE StringBuilder& stringBuilder() { return m_body; }
    NODELETE Indentation<4>& indent() { return m_indent; }
    NODELETE HelperGenerator& helperGenerator() { return m_helperGenerator; }
    NODELETE unsigned metalAppleGPUFamily() const { return m_deviceState.appleGPUFamily; }
    NODELETE bool shaderValidationEnabled() const { return m_deviceState.shaderValidationEnabled; }

private:
    enum class PackingHelper : bool { Pack, Unpack };
    enum class ArgumentKind : uint8_t { Constant = 1 << 0, Runtime = 1 << 1 };
    struct CallSiteInfo {
        Vector<OptionSet<ArgumentKind>> argumentKinds;
        bool hasMixedArgument { false };
    };

    void emitNecessaryHelpers();
    void serializeVariable(AST::Variable&);
    bool emitTextureReference(const Type*);
    void usePackingHelper(PackingHelper, const Type*);
    void generatePackingHelpers(AST::Structure&);
    bool emitPackedVector(const Types::Vector&, bool shouldPack);
    bool shouldForceInlining(AST::Function&) const;
    bool shouldInjectSampleMaskOutput(AST::Structure&) const;
    void collectCallSiteInfo(AST::Function&);
    void selectForcedInliningCallees();

    bool outlineConstant(const Type*, AST::Expression&);
    void serializeConstant(const Type*, ConstantValue);
    template<typename EmitLhs, typename EmitRhs>
    void serializeBinaryOperation(const Type* lhsType, EmitLhs&&, AST::BinaryOperation, const Type* rhsType, EmitRhs&&);
    void serializeBinaryExpression(AST::Expression&, AST::BinaryOperation, AST::Expression&);
    void visitStatements(AST::Statement::List&);
    void writeLoopForwardProgressDeclarationIfNeeded();
    void writeLoopForwardProgressCheck();
    NODELETE bool shouldPackType() const;

    HelperGenerator m_helperGenerator;
    StringBuilder m_body;
    StringBuilder m_constants;
    StringBuilder& m_output;
    ShaderModule& m_shaderModule;
    Indentation<4> m_indent { 0 };
    uint32_t m_constID { 0 };
    std::optional<AST::StructureRole> m_structRole;
    std::optional<AST::VariableRole> m_variableRole;
    std::optional<AST::ParameterRole> m_parameterRole;
    std::optional<ShaderStage> m_entryPointStage;
    AST::Function* m_currentFunction { nullptr };
    AST::Continuing*m_continuing { nullptr };
    bool m_shouldDeclareForwardProgress { false };
    HashSet<AST::Function*> m_visitedFunctions;
    HashSet<AST::Function*> m_collectedFunctions;
    Vector<AST::Function*> m_functionsCalleesFirst;
    HashMap<AST::Function*, CallSiteInfo> m_callSiteInfo;
    HashSet<AST::Function*> m_forcedInliningCallees;
    HashMap<const AST::Structure*, AST::Structure*> m_packedStructures;
    HashSet<const AST::Structure*> m_usedPackHelpers;
    HashSet<const AST::Structure*> m_usedUnpackHelpers;
    HashMap<const AST::CallExpression*, RefPtr<StringImpl>> m_activeBufferViewBounds;
    unsigned m_bufferViewBindingCounter { 0 };
    PrepareResult& m_prepareResult;
    const HashMap<RefPtr<StringImpl>, ConstantValue>& m_constantValues;
    DeviceState m_deviceState;
    bool m_emittedSampleMaskOutputStruct { false };
};

static ASCIILiteral serializeAddressSpace(AddressSpace addressSpace)
{
    switch (addressSpace) {
    case AddressSpace::Function:
    case AddressSpace::Private:
        return "thread"_s;
    case AddressSpace::Workgroup:
        return "threadgroup"_s;
    case AddressSpace::Immediate:
    case AddressSpace::Uniform:
        return "constant"_s;
    case AddressSpace::Storage:
        return "device"_s;
    case AddressSpace::Handle:
        return { };
    }
}

static bool isBufferViewAddressSpace(AddressSpace addressSpace)
{
    return addressSpace == AddressSpace::Storage || addressSpace == AddressSpace::Uniform || addressSpace == AddressSpace::Workgroup;
}

static bool isSignedIntegerArithmeticType(const Type* type)
{
    if (auto* reference = std::get_if<Types::Reference>(type))
        type = reference->element;
    if (auto* vector = std::get_if<Types::Vector>(type))
        type = vector->element;
    auto* primitive = std::get_if<Types::Primitive>(type);
    return primitive && primitive->kind == Types::Primitive::I32;
}

void FunctionDefinitionWriter::write()
{
    emitNecessaryHelpers();

    for (auto& declaration : m_shaderModule.declarations()) {
        if (auto* structure = dynamicDowncast<AST::Structure>(declaration)) {
            visit(*structure);
            if (structure->role() == AST::StructureRole::PackedResource)
                m_packedStructures.add(structure->original(), structure);
        }
    }

    m_output.append(m_body);
    m_body.clear();

    selectForcedInliningCallees();

    for (auto& entryPoint : m_shaderModule.callGraph().entrypoints()) {
        if (m_prepareResult.entryPoints.contains(entryPoint.originalName))
            visit(entryPoint.function);
    }

    // Only once the functions are generated is it known which packing helpers they call, but the
    // helpers have to be declared ahead of them. Emitting every struct's helpers instead would make
    // each library compile them, including a stage that never touches the struct.
    StringBuilder functions;
    std::swap(m_body, functions);
    for (auto& declaration : m_shaderModule.declarations()) {
        if (auto* structure = dynamicDowncast<AST::Structure>(declaration))
            generatePackingHelpers(*structure);
    }

    m_output.append(m_body);
    m_output.append(m_constants);
    m_output.append(functions);
}

void FunctionDefinitionWriter::emitNecessaryHelpers()
{
    m_output.append("template<typename T>\n"_s,
        "struct __UnpackedTypeImpl;\n\n"_s,
        "template<typename T>\n"_s,
        "struct __PackedTypeImpl;\n\n"_s,
        "template<typename T>\n"_s,
        "using __UnpackedType = typename __UnpackedTypeImpl<T>::Type;\n\n"_s,
        "template<typename T>\n"_s,
        "using __PackedType = typename __PackedTypeImpl<T>::Type;\n\n"_s);

    if (m_shaderModule.usesPackedVec3()) {
        m_output.append(
            m_indent, "template<typename T>\n"_s,
            m_indent, "struct PackedVec3 {\n"_s
        );
        {
            IndentationScope scope(m_indent);
            m_output.append(
                m_indent, "union { T x; T r; };\n"_s,
                m_indent, "union { T y; T g; };\n"_s,
                m_indent, "union { T z; T b; };\n"_s,
                m_indent, "uint8_t __padding[sizeof(T)];\n"_s,
                m_indent, "\n"_s,
                m_indent, "PackedVec3() { }\n"_s,
                m_indent, "\n"_s,
                m_indent, "PackedVec3(packed_vec<T, 3> v) : x(v.x), y(v.y), z(v.z) { }\n"_s,
                m_indent, "\n"_s,
                m_indent, "operator vec<T, 3>() const thread { return vec<T, 3>(x, y, z); }\n"_s,
                m_indent, "operator vec<T, 3>() const device { return vec<T, 3>(x, y, z); }\n"_s,
                m_indent, "operator vec<T, 3>() const constant { return vec<T, 3>(x, y, z); }\n"_s,
                m_indent, "operator vec<T, 3>() const threadgroup { return vec<T, 3>(x, y, z); }\n"_s,
                m_indent, "operator packed_vec<T, 3>() const thread { return packed_vec<T, 3>(x, y, z); }\n"_s,
                m_indent, "operator packed_vec<T, 3>() const device { return packed_vec<T, 3>(x, y, z); }\n"_s,
                m_indent, "operator packed_vec<T, 3>() const constant { return packed_vec<T, 3>(x, y, z); }\n"_s,
                m_indent, "operator packed_vec<T, 3>() const threadgroup { return packed_vec<T, 3>(x, y, z); }\n"_s,
                m_indent, "\n"_s,
                m_indent, "T operator[](int i) const { return i ? i == 2 ? z : y : x; }\n"_s,
                m_indent, "T operator[](int i) const device { return i ? i == 2 ? z : y : x; }\n"_s,
                m_indent, "device T& operator[](int i) device { return i ? i == 2 ? z : y : x; }\n"_s,
                m_indent, "constant T& operator[](int i) constant { return i ? i == 2 ? z : y : x; }\n"_s,
                m_indent, "thread T& operator[](int i) thread { return i ? i == 2 ? z : y : x; }\n"_s,
                m_indent, "threadgroup T& operator[](int i) threadgroup { return i ? i == 2 ? z : y : x; }\n"_s
            );
        }
        m_output.append(m_indent, "};\n\n"_s);

        m_output.append(
            m_indent, "template<typename T, int C>\n"_s,
            m_indent, "struct PackedMatrix {\n"_s
        );
        {
            IndentationScope scope(m_indent);
            m_output.append(
                m_indent, "PackedVec3<T> columns[C];\n"_s
            );
        }
        m_output.append(m_indent, "};\n\n"_s);
    }

    if (m_shaderModule.usesExternalTextures()) {
        m_shaderModule.clearUsesExternalTextures();
        m_output.append(hdrToSDRMetalSource(), "\n"_s);
        m_output.append("struct texture_external {\n"_s);
        {
            IndentationScope scope(m_indent);
            m_output.append(m_indent, "texture2d<float> FirstPlane;\n"_s,
                m_indent, "texture2d<float> SecondPlane;\n"_s,
                m_indent, "float3x2 UVRemapMatrix;\n"_s,
                m_indent, "float4x3 ColorSpaceConversionMatrix;\n"_s,
                m_indent, "float3x4 PrimariesConversionMatrix;\n"_s,
                m_indent, "uint2 VisibleSize;\n"_s,
                // The size the source presents the frame at, which is what textureDimensions() is owed and
                // is not the size of the plane the frame was decoded into: a VideoFrame carries a display
                // size of its own, and a visible rect crops what the planes hold. A source which could not
                // say leaves this zero, and then the luma plane's size is the best answer available.
                m_indent, "uint get_width(uint lod = 0) const { return VisibleSize.x ? VisibleSize.x : FirstPlane.get_width(lod); }\n"_s,
                m_indent, "uint get_height(uint lod = 0) const { return VisibleSize.y ? VisibleSize.y : FirstPlane.get_height(lod); }\n"_s,
                // The color the shader is owed, from what the frame's two planes hold: rgb has come out
                // of the YCbCr matrix and still carries the frame's own primaries, alpha is the frame's,
                // and premultiplied says whether rgb already has that alpha applied. Reaching the color
                // space the import named is a transfer function round trip, so it can only run on a
                // straight color and the premultiply is undone around it. An all-zero 3x3 matrix, which
                // no real conversion can be, means the frame's primaries already are that color space,
                // and when the frame and that color space are both sRGB-encoded too, has to skip the
                // round trip rather than run it to arrive back where it started.
                m_indent, "float4 to_destination_color_space(float3 rgb, float alpha, float premultiplied) const\n"_s,
                m_indent, "{\n"_s,
                // The w of the matrix's first column says how the frame's rgb is encoded: 0 is SDR, which
                // is taken to be sRGB-encoded, 1 is PQ and 2 is HLG. The w of its second column is 1 when
                // the import named a linear color space, and the w of its third is the linear HDR headroom that HDR
                // is tone mapped to, 0 for none.
                m_indent, "    float const transfer = PrimariesConversionMatrix[0][3];\n"_s,
                m_indent, "    bool const isHDR = transfer != 0.0f;\n"_s,
                m_indent, "    bool const isLinearDestination = PrimariesConversionMatrix[1][3] != 0.0f;\n"_s,
                m_indent, "    float const targetHeadroom = PrimariesConversionMatrix[2][3];\n"_s,
                m_indent, "    bool const keepsPrimaries = PrimariesConversionMatrix[0][0] == 0.0f;\n"_s,
                m_indent, "    if (keepsPrimaries && !isHDR && !isLinearDestination)\n"_s,
                m_indent, "        return float4(rgb * mix(alpha, 1.0f, premultiplied), alpha);\n"_s,
                m_indent, "    float3 const straight = (premultiplied != 0.0f && alpha > 0.0f) ? rgb / alpha : rgb;\n"_s,
                m_indent, "    float3 linearLight;\n"_s,
                m_indent, "    if (isHDR)\n"_s,
                m_indent, "        linearLight = __wgslToneMapHDR(__wgslDecodeHDR(clamp(straight, 0.0f, 1.0f), transfer == 2.0f, targetHeadroom), targetHeadroom);\n"_s,
                m_indent, "    else {\n"_s,
                m_indent, "        float3 const magnitude = abs(straight);\n"_s,
                m_indent, "        linearLight = sign(straight) * select(pow((magnitude + 0.055f) / 1.055f, 2.4f), magnitude / 12.92f, magnitude <= 0.04045f);\n"_s,
                m_indent, "    }\n"_s,
                m_indent, "    float3x3 const primaries = keepsPrimaries ? float3x3(1.0f) : float3x3(PrimariesConversionMatrix[0].xyz, PrimariesConversionMatrix[1].xyz, PrimariesConversionMatrix[2].xyz);\n"_s,
                m_indent, "    float3 const converted = primaries * linearLight;\n"_s,
                m_indent, "    if (isLinearDestination)\n"_s,
                m_indent, "        return float4(converted * alpha, alpha);\n"_s,
                m_indent, "    float3 const convertedMagnitude = abs(converted);\n"_s,
                m_indent, "    float3 const encoded = isHDR\n"_s,
                m_indent, "        ? __wgslEncodeHDR(converted, targetHeadroom)\n"_s,
                m_indent, "        : sign(converted) * select(1.055f * pow(convertedMagnitude, 1.0f / 2.4f) - 0.055f, convertedMagnitude * 12.92f, convertedMagnitude <= 0.0031308f);\n"_s,
                m_indent, "    return float4(encoded * alpha, alpha);\n"_s,
                m_indent, "}\n"_s);
        }
        m_output.append("};\n\n"_s);
    }

    if (m_shaderModule.usesPackVector()) {
        m_shaderModule.clearUsesPackVector();
        m_output.append(m_indent, "template<typename T>\n"_s,
            m_indent, "static __attribute__((always_inline)) packed_vec<T, 3> __pack(vec<T, 3> unpacked) { return unpacked; }\n\n"_s);

        if (m_shaderModule.usesPackedVec3()) {
            m_output.append(m_indent, "template<typename T, int C>\n"_s,
                m_indent, "static __attribute__((always_inline)) PackedMatrix<T, C> __pack(matrix<T, C, 3> unpacked)\n"_s,
                m_indent, "{\n"_s);
            {
                IndentationScope scope(m_indent);
                m_output.append(m_indent, "PackedMatrix<T, C> packed;\n"_s,
                    m_indent, "for (int i = 0; i < C; i++)\n"_s);
                {
                    IndentationScope scope(m_indent);
                    m_output.append(m_indent, "packed.columns[i] = PackedVec3<T>(packed_vec<T, 3>(unpacked[i]));\n"_s);
                }
                m_output.append(m_indent, "return packed;\n"_s);
            }
            m_output.append(m_indent, "}\n\n"_s);
        }
    }

    if (m_shaderModule.usesUnpackVector()) {
        m_shaderModule.clearUsesUnpackVector();
        m_output.append(m_indent, "template<typename T>\n"_s,
            m_indent, "static __attribute__((always_inline)) vec<T, 3> __unpack(packed_vec<T, 3> packed) { return packed; }\n\n"_s);

        if (m_shaderModule.usesPackedVec3()) {
            m_output.append(m_indent, "template<typename T>\n"_s,
                m_indent, "static vec<T, 3> __unpack(PackedVec3<T> packed) { return packed; }\n\n"_s);

            m_output.append(m_indent, "template<typename T, int C>\n"_s,
                m_indent, "static __attribute__((always_inline)) matrix<T, C, 3> __unpack(PackedMatrix<T, C> packed)\n"_s,
                m_indent, "{\n"_s);
            {
                IndentationScope scope(m_indent);
                m_output.append(m_indent, "matrix<T, C, 3> unpacked;\n"_s,
                    m_indent, "for (int i = 0; i < C; i++)\n"_s);
                {
                    IndentationScope scope(m_indent);
                    m_output.append(m_indent, "unpacked[i] = vec<T, 3>(packed.columns[i]);\n"_s);
                }
                m_output.append(m_indent, "return unpacked;\n"_s);
            }
            m_output.append(m_indent, "}\n\n"_s);
        }
    }

    if (m_shaderModule.usesPackArray()) {
        m_shaderModule.clearUsesPackArray();

        m_output.append(m_indent, "template<typename T, size_t N>\n"_s,
            m_indent, "struct __PackedTypeImpl<array<T, N>> {\n"_s,
            m_indent, "using Type = array<__PackedType<T>, N>;\n"_s,
            m_indent, "};\n\n"_s);

        if (m_shaderModule.usesPackedVec3()) {
            m_output.append(m_indent, "template<typename T, size_t N>\n"_s,
                m_indent, "struct __PackedTypeImpl<array<vec<T, 3>, N>> {"_s,
                m_indent, "using Type = array<PackedVec3<T>, N>;"_s,
                m_indent, "};\n\n"_s);

            m_output.append(m_indent, "template<typename T, int C>\n"_s,
                m_indent, "struct __PackedTypeImpl<matrix<T, C, 3>> {"_s,
                m_indent, "using Type = PackedMatrix<T, C>;"_s,
                m_indent, "};\n\n"_s);

            m_output.append(m_indent, "template<typename T, size_t N>\n"_s,
                m_indent, "static __attribute__((always_inline)) array<PackedVec3<T>, N> __pack(array<vec<T, 3>, N> unpacked)\n"_s,
                m_indent, "{\n"_s);
            {
                IndentationScope scope(m_indent);
                m_output.append(m_indent, "array<PackedVec3<T>, N> packed;\n"_s,
                    m_indent, "for (size_t i = 0; i < N; ++i)\n"_s);
                {
                    IndentationScope scope(m_indent);
                    m_output.append(m_indent, "packed[i] = PackedVec3<T>(unpacked[i]);\n"_s);
                }
                m_output.append(m_indent, "return packed;\n"_s);
            }
            m_output.append(m_indent, "}\n\n"_s);
        }

        m_output.append(m_indent, "template<typename T, size_t N>\n"_s,
            m_indent, "static __attribute__((always_inline)) array<__PackedType<T>, N> __pack(array<T, N> unpacked)\n"_s,
            m_indent, "{\n"_s);
        {
            IndentationScope scope(m_indent);
            m_output.append(m_indent, "array<__PackedType<T>, N> packed;\n"_s,
                m_indent, "for (size_t i = 0; i < N; ++i)\n"_s);
            {
                IndentationScope scope(m_indent);
                m_output.append(m_indent, "packed[i] = __pack(unpacked[i]);\n"_s);
            }
            m_output.append(m_indent, "return packed;\n"_s);
        }
        m_output.append(m_indent, "}\n\n"_s);

    }

    if (m_shaderModule.usesUnpackArray()) {
        m_shaderModule.clearUsesUnpackArray();

        m_output.append(m_indent, "template<typename T, size_t N>\n"_s,
            m_indent, "struct __UnpackedTypeImpl<array<T, N>> {\n"_s,
            m_indent, "using Type = array<__UnpackedType<T>, N>;\n"_s,
            m_indent, "};\n\n"_s);

        if (m_shaderModule.usesPackedVec3()) {
            m_output.append(m_indent, "template<typename T, size_t N>\n"_s,
                m_indent, "struct __UnpackedTypeImpl<array<PackedVec3<T>, N>> {"_s,
                m_indent, "using Type = array<vec<T, 3>, N>;"_s,
                m_indent, "};\n\n"_s);

            m_output.append(m_indent, "template<typename T, int C>\n"_s,
                m_indent, "struct __UnpackedTypeImpl<PackedMatrix<T, C>> {"_s,
                m_indent, "using Type = matrix<T, C, 3>;"_s,
                m_indent, "};\n\n"_s);

            m_output.append(m_indent, "template<typename T, size_t N>\n"_s,
                m_indent, "static __attribute__((always_inline)) array<vec<T, 3>, N> __unpack(array<PackedVec3<T>, N> packed)\n"_s,
                m_indent, "{\n"_s);
            {
                IndentationScope scope(m_indent);
                m_output.append(m_indent, "array<vec<T, 3>, N> unpacked;\n"_s,
                    m_indent, "for (size_t i = 0; i < N; ++i)\n"_s);
                {
                    IndentationScope scope(m_indent);
                    m_output.append(m_indent, "unpacked[i] = vec<T, 3>(packed[i]);\n"_s);
                }
                m_output.append(m_indent, "return unpacked;\n"_s);
            }
            m_output.append(m_indent, "}\n\n"_s);
        }

        m_output.append(m_indent, "template<typename T, size_t N>\n"_s,
            m_indent, "static __attribute__((always_inline)) array<__UnpackedType<T>, N> __unpack(array<T, N> packed)\n"_s,
            m_indent, "{\n"_s);
        {
            IndentationScope scope(m_indent);
            m_output.append(m_indent, "array<__UnpackedType<T>, N> unpacked;\n"_s,
                m_indent, "for (size_t i = 0; i < N; ++i)\n"_s);
            {
                IndentationScope scope(m_indent);
                m_output.append(m_indent, "unpacked[i] = __unpack(packed[i]);\n"_s);
            }
            m_output.append(m_indent, "return unpacked;\n"_s);
        }
        m_output.append(m_indent, "}\n\n"_s);
    }

    if (m_shaderModule.usesWorkgroupUniformLoad()) {
        m_output.append(m_indent, "template<typename T>\n"_s,
            m_indent, (shaderValidationEnabled() ? "[[clang::optnone]] "_s : ""_s), "static T __workgroup_uniform_load(threadgroup T* const ptr)\n"_s,
            m_indent, "{\n"_s);
        {
            IndentationScope scope(m_indent);
            m_output.append(m_indent, "threadgroup_barrier(mem_flags::mem_threadgroup);\n"_s,
                m_indent, "auto result = *ptr;\n"_s,
                m_indent, "threadgroup_barrier(mem_flags::mem_threadgroup);\n"_s,
                m_indent, "return result;\n"_s);
        }
        m_output.append(m_indent, "}\n\n"_s);
    }

    if (m_shaderModule.usesWorkgroupUniformLoadAtomic()) {
        m_output.append(m_indent, "template<typename T>\n"_s,
            m_indent, (shaderValidationEnabled() ? "[[clang::optnone]] "_s : ""_s), "static T __workgroup_uniform_load(threadgroup atomic<T>* const ptr)\n"_s,
            m_indent, "{\n"_s);
        {
            IndentationScope scope(m_indent);
            m_output.append(m_indent, "threadgroup_barrier(mem_flags::mem_threadgroup);\n"_s,
                m_indent, "auto result = atomic_load_explicit(ptr, memory_order_relaxed);\n"_s,
                m_indent, "threadgroup_barrier(mem_flags::mem_threadgroup);\n"_s,
                m_indent, "return result;\n"_s);
        }
        m_output.append(m_indent, "}\n\n"_s);
    }

    if (m_shaderModule.usesDivision()) {
        m_output.append(m_indent, "template<typename T, typename U, typename V = conditional_t<is_scalar_v<U>, T, U>>\n"_s,
            m_indent, "static V __wgslDiv(T lhs, U rhs)\n"_s,
            m_indent, "{\n"_s);
        {
            IndentationScope scope(m_indent);
            m_output.append(m_indent, "auto predicate = V(rhs) == V(0);\n"_s,
                m_indent, "if constexpr (is_signed_v<U>)\n"_s);
            {
                IndentationScope scope(m_indent);
                m_output.append(m_indent, "predicate = predicate || (V(lhs) == V(numeric_limits<T>::lowest()) && V(rhs) == V(-1));\n"_s);
            }
            m_output.append(m_indent, "return lhs / select(V(rhs), V(1), predicate);\n"_s);
        }
        m_output.append(m_indent, "}\n\n"_s);
    }

    if (m_shaderModule.usesModulo()) {
        m_output.append(m_indent, "template<typename T, typename U, typename V = conditional_t<is_scalar_v<U>, T, U>>\n"_s,
            m_indent, "static V __wgslMod(T lhs, U rhs)\n"_s,
            m_indent, "{\n"_s);
        {
            IndentationScope scope(m_indent);
            m_output.append(m_indent, "auto predicate = V(rhs) == V(0);\n"_s,
                m_indent, "if constexpr (is_signed_v<U>)\n"_s);
            {
                IndentationScope scope(m_indent);
                m_output.append(m_indent, "predicate = predicate || (V(lhs) == V(numeric_limits<T>::lowest()) && V(rhs) == V(-1));\n"_s);
            }
            m_output.append(m_indent, "return select(lhs % V(rhs), V(0), predicate);\n"_s);
        }
        m_output.append(m_indent, "}\n\n"_s);
    }


    if (m_shaderModule.usesFrexp()) {
        m_output.append(m_indent, "template<typename T, typename U>\n"_s,
            m_indent, "struct __frexp_result {\n"_s);
        {
            IndentationScope scope(m_indent);
            m_output.append(m_indent, "T fract;\n"_s,
                m_indent, "U exp;\n"_s);
        }
        m_output.append(m_indent, "};\n\n"_s,
            m_indent, "template<typename T, typename U = conditional_t<is_vector_v<T>, vec<int, vec_elements<T>::value ?: 2>, int>>\n"_s,
            m_indent, "static __frexp_result<T, U> __wgslFrexp(T value)\n"_s,
            m_indent, "{\n"_s);
        {
            IndentationScope scope(m_indent);
            m_output.append(m_indent, "__frexp_result<T, U> result;\n"_s,
                m_indent, "result.fract = frexp(value, result.exp);\n"_s,
                m_indent, "return result;\n"_s);
        }
        m_output.append(m_indent, "}\n\n"_s);
    }

    if (m_shaderModule.usesModf()) {
        m_output.append(m_indent, "template<typename T, typename U>\n"_s,
            m_indent, "struct __modf_result {\n"_s);
        {
            IndentationScope scope(m_indent);
            m_output.append(m_indent, "T fract;\n"_s,
                m_indent, "U whole;\n"_s);
        }
        m_output.append(m_indent, "};\n\n"_s,
            m_indent, "template<typename T>\n"_s,
            m_indent, "static __modf_result<T, T> __wgslModf(T value)\n"_s,
            m_indent, "{\n"_s);
        {
            IndentationScope scope(m_indent);
            m_output.append(m_indent, "__modf_result<T, T> result;\n"_s,
                m_indent, "result.fract = modf(value, result.whole);\n"_s,
                m_indent, "return result;\n"_s);
        }
        m_output.append(m_indent, "}\n\n"_s);
    }

    if (m_shaderModule.usesAtomicCompareExchange()) {
        m_output.append(m_indent, "template<typename T, typename U = bool>\n"_s,
            m_indent, "struct __atomic_compare_exchange_result {\n"_s);
        {
            IndentationScope scope(m_indent);
            m_output.append(m_indent, "T old_value;\n"_s,
                m_indent, "U exchanged;\n"_s);
        }
        m_output.append(m_indent, "};\n\n"_s,
            m_indent, "template<typename T, typename S, typename V> __atomic_compare_exchange_result<S> __wgslAtomicCompareExchangeWeak(T atomic1, S compare, V value) {\n"_s);
        {
            IndentationScope scope(m_indent);
            m_output.append(m_indent, "auto innerCompare = compare;\n"_s,
                m_indent, "bool exchanged = atomic_compare_exchange_weak_explicit(atomic1, &innerCompare, value, memory_order_relaxed, memory_order_relaxed);\n"_s,
                // Use S rather than decltype(compare): the declared type of a parameter carries the
                // thread address space, and a struct field may not be qualified with an address space.
                m_indent, "return __atomic_compare_exchange_result<S> { innerCompare, exchanged };\n"_s);
        }
        m_output.append(m_indent, "}\n"_s);
    }

    if (m_shaderModule.usesDot()) {
        m_output.append(m_indent, "template<typename T, unsigned N>\n"_s,
            m_indent, "static T __wgslDot(vec<T, N> lhs, vec<T, N> rhs)\n"_s,
            m_indent, "{\n"_s);
        {
            IndentationScope scope(m_indent);
            // use built-in dot for floats since its only defined there
            m_output.append(m_indent, "if constexpr (is_floating_point_v<T>)\n"_s,
                m_indent, "    return dot(lhs, rhs);\n"_s);
            // avoid integer UB by promotion to unsigned
            m_output.append(m_indent, "if constexpr (is_integral_v<T>) {\n"_s,
                m_indent, "    using U = make_unsigned_t<T>;\n"_s,
                m_indent, "    vec<U, N> l = vec<U, N>(lhs);\n"_s,
                m_indent, "    vec<U, N> r = vec<U, N>(rhs);\n"_s,
                m_indent, "    U result = l[0] * r[0] + l[1] * r[1];\n"_s,
                m_indent, "    if constexpr (N > 2) result += l[2] * r[2];\n"_s,
                m_indent, "    if constexpr (N > 3) result += l[3] * r[3];\n"_s,
                m_indent, "    return as_type<T>(result);\n"_s,
                m_indent, "}\n"_s,
                m_indent, "auto result = lhs[0] * rhs[0] + lhs[1] * rhs[1];\n"_s,
                m_indent, "if constexpr (N > 2) result += lhs[2] * rhs[2];\n"_s,
                m_indent, "if constexpr (N > 3) result += lhs[3] * rhs[3];\n"_s,
                m_indent, "return result;\n"_s);
        }
        m_output.append(m_indent, "}\n"_s);
    }

    if (m_shaderModule.usesDot4I8Packed()) {
        m_output.append(m_indent, "static int __wgslDot4I8Packed(uint lhs, uint rhs)\n"_s,
            m_indent, "{\n"_s);
        {
            IndentationScope scope(m_indent);
            m_output.append(m_indent, "auto vec1 = as_type<packed_char4>(lhs);"_s,
                m_indent, "auto vec2 = as_type<packed_char4>(rhs);"_s,
                m_indent, "return vec1[0] * vec2[0] + vec1[1] * vec2[1] + vec1[2] * vec2[2] + vec1[3] * vec2[3];"_s);
        }
        m_output.append(m_indent, "}\n"_s);
    }

    if (m_shaderModule.usesDot4U8Packed()) {
        m_output.append(m_indent, "static uint __wgslDot4U8Packed(uint lhs, uint rhs)\n"_s,
            m_indent, "{\n"_s);
        {
            IndentationScope scope(m_indent);
            m_output.append(m_indent, "auto vec1 = as_type<packed_uchar4>(lhs);"_s,
                m_indent, "auto vec2 = as_type<packed_uchar4>(rhs);"_s,
                m_indent, "return vec1[0] * vec2[0] + vec1[1] * vec2[1] + vec1[2] * vec2[2] + vec1[3] * vec2[3];"_s);
        }
        m_output.append(m_indent, "}\n"_s);
    }

    if (m_shaderModule.usesFirstLeadingBit()) {
        m_output.append(m_indent, "template<typename T>\n"_s,
            m_indent, "static T __wgslFirstLeadingBit(T e)\n"_s,
            m_indent, "{\n"_s);
        {
            IndentationScope scope(m_indent);
            m_output.append(m_indent, "if constexpr (is_signed_v<T>)\n"_s,
                m_indent, "    return select(T(31 - select(clz(e), clz(~e), e < T(0))), T(-1), e == T(0) || e == T(-1));\n"_s,
                m_indent, "else\n"_s,
                m_indent, "    return select(T(31 - clz(e)), T(-1), e == T(0));\n"_s);
        }
        m_output.append(m_indent, "}\n"_s);
    }

    if (m_shaderModule.usesFirstTrailingBit()) {
        m_output.append(m_indent, "template<typename T>\n"_s,
            m_indent, "static T __wgslFirstTrailingBit(T e)\n"_s,
            m_indent, "{\n"_s);
        {
            IndentationScope scope(m_indent);
            m_output.append(m_indent, "return select(ctz(e), T(-1), e == T(0));\n"_s);
        }
        m_output.append(m_indent, "}\n"_s);
    }

    if (m_shaderModule.usesSign()) {
        m_output.append(m_indent, "template<typename T>\n"_s,
            m_indent, "static T __wgslSign(T e)\n"_s,
            m_indent, "{\n"_s);
        {
            IndentationScope scope(m_indent);
            m_output.append(m_indent, "return select(select(T(-1), T(1), e > 0), T(0), e == 0);\n"_s);
        }
        m_output.append(m_indent, "}\n"_s);
    }

    if (m_shaderModule.usesExtractBits()) {
        m_output.append(m_indent, "template<typename T>\n"_s,
            m_indent, "static T __wgslExtractBits(T e, uint offset, uint count)\n"_s,
            m_indent, "{\n"_s);
        {
            IndentationScope scope(m_indent);
            m_output.append(m_indent, "auto o = min(offset, 32u);\n"_s,
                m_indent, "auto c = min(count, 32u - o);\n"_s,
                m_indent, "return select((T)0, extract_bits(e, min(o, 31u), c), c);\n"_s);
        }
        m_output.append(m_indent, "}\n"_s);
    }

    if (m_shaderModule.usesMin()) {
        m_output.append(m_indent, "static uint __attribute__((always_inline)) __wgslMin(uint a, uint b)\n"_s,
            m_indent, "{\n"_s);
        {
            IndentationScope scope(m_indent);
            m_output.append("return min(a, b);\n"_s);
        }
        m_output.append(m_indent, "}\n\n"_s);
    }

    if (m_shaderModule.usesFtoi()) {
        m_output.append(m_indent, "template <typename T, typename S>\n"_s,
            m_indent, "static T __wgslFtoi(S value)\n"_s,
            m_indent, "{\n"_s);
        {
            IndentationScope scope(m_indent);
            m_output.append(m_indent, "if constexpr (is_same_v<make_scalar_t<S>, half>)\n"_s);
            m_output.append(m_indent, "return T(select(clamp(value, max(S(numeric_limits<T>::min()), numeric_limits<S>::lowest()), numeric_limits<S>::max()), S(0), isnan(value)));\n"_s);
            m_output.append(m_indent, "else\n"_s);
            m_output.append(m_indent, "return T(select(clamp(value, S(numeric_limits<T>::min()), S(numeric_limits<T>::max() - ((128 << (!is_signed_v<T>)) - 1))), S(0), isnan(value)));\n"_s);
        }
        m_output.append(m_indent, "}\n\n"_s);
    }

    if (m_shaderModule.usesInsertBits()) {
        m_output.append(m_indent, "template <typename T>\n"_s,
            m_indent, "static T __wgslInsertBits(T e, T newBits, unsigned offset, unsigned count)\n"_s,
            m_indent, "{\n"_s);
        {
            IndentationScope scope(m_indent);
            m_output.append(m_indent, "constexpr unsigned w = 8 * static_cast<unsigned>(sizeof(make_scalar_t<T>));\n"_s);
            m_output.append(m_indent, "const unsigned o = min(offset, w);\n"_s);
            m_output.append(m_indent, "const unsigned c = min(count, w - o);\n"_s);
            m_output.append(m_indent, "return insert_bits(e, newBits, min(o, w - 1), c);\n"_s);
        }
        m_output.append(m_indent, "}\n\n"_s);
    }

    if (m_shaderModule.usesZeroWorkgroupVar()) {
        m_output.append(m_indent, "template<typename T>\n"_s,
            m_indent, "static void __wgslZeroWorkgroupVar(threadgroup T& v)\n"_s,
            m_indent, "{\n"_s);
        {
            IndentationScope scope(m_indent);
            m_output.append(m_indent, "threadgroup char* p = (threadgroup char*)(&v);\n"_s);
            m_output.append(m_indent, "for (uint i = 0u; i < sizeof(T); i++)\n"_s);
            {
                IndentationScope scope(m_indent);
                m_output.append(m_indent, "p[i] = 0;\n"_s);
            }
        }
        m_output.append(m_indent, "}\n\n"_s);
    }

    if (m_shaderModule.usesSubSatU32() || m_shaderModule.usesBufferView())
        m_output.append("static __attribute__((always_inline)) unsigned __wgslSubSatU32(unsigned __a, unsigned __b) { return __a > __b ? __a - __b : 0u; }\n\n"_s);

    if (m_shaderModule.usesBufferView()) {
        m_output.append(
            "using __wgsl_buffer_t = uint8_t;\n"
            "template <size_t __N>\n"
            "struct alignas(16) __wgsl_workgroup_buffer {\n"
            "    uint8_t __data[__N];\n"
            "    operator threadgroup uint8_t&() threadgroup { return __data[0]; }\n"
            "    operator const threadgroup uint8_t&() const threadgroup { return __data[0]; }\n"
            "};\n"
            "template <typename __T>\n"
            "struct __wgsl_alias_impl {\n"
            "    typedef __T Type __attribute__((may_alias));\n"
            "};\n"
            "template <typename __T>\n"
            "using __wgsl_may_alias = typename __wgsl_alias_impl<__T>::Type;\n"
            "template <typename __T> static __attribute__((always_inline)) device __wgsl_may_alias<__T>& __wgslAliasRef(device __T& __r) { return reinterpret_cast<device __wgsl_may_alias<__T>&>(__r); }\n"
            "template <typename __T> static __attribute__((always_inline)) const device __wgsl_may_alias<__T>& __wgslAliasRef(const device __T& __r) { return reinterpret_cast<const device __wgsl_may_alias<__T>&>(__r); }\n"
            "template <typename __T> static __attribute__((always_inline)) const constant __wgsl_may_alias<__T>& __wgslAliasRef(const constant __T& __r) { return reinterpret_cast<const constant __wgsl_may_alias<__T>&>(__r); }\n"
            "template <typename __T> static __attribute__((always_inline)) threadgroup __wgsl_may_alias<__T>& __wgslAliasRef(threadgroup __T& __r) { return reinterpret_cast<threadgroup __wgsl_may_alias<__T>&>(__r); }\n"
            "template <typename __T> static __attribute__((always_inline)) const threadgroup __wgsl_may_alias<__T>& __wgslAliasRef(const threadgroup __T& __r) { return reinterpret_cast<const threadgroup __wgsl_may_alias<__T>&>(__r); }\n"
            "struct __wgsl_bv_bounds {\n"
            "    unsigned offset;\n"
            "    unsigned size;\n"
            "};\n"
            "template <typename __OffT>\n"
            "static __attribute__((always_inline)) unsigned __wgslBufferViewOffset(__OffT __off, unsigned __alignMask, unsigned __bufLen, unsigned __minBytes)\n"
            "{\n"
            "    if (__off < 0)\n"
            "        return 0u;\n"
            "    unsigned __aligned = static_cast<unsigned>(__off) & __alignMask;\n"
            "    return (__bufLen >= __minBytes && __aligned <= __bufLen - __minBytes) ? __aligned : 0u;\n"
            "}\n"
            "template <typename __OffT>\n"
            "static __attribute__((always_inline)) unsigned __wgslBufferViewSize(__OffT __off, unsigned __alignMask, unsigned __bufLen, unsigned __minBytes)\n"
            "{\n"
            "    return __bufLen - __wgslBufferViewOffset(__off, __alignMask, __bufLen, __minBytes);\n"
            "}\n"
            "template <typename __OffT>\n"
            "static __attribute__((always_inline)) __wgsl_bv_bounds __wgslBufferViewBounds(__OffT __off, unsigned __alignMask, unsigned __bufLen, unsigned __minBytes)\n"
            "{\n"
            "    unsigned __o = __wgslBufferViewOffset(__off, __alignMask, __bufLen, __minBytes);\n"
            "    return { __o, __bufLen - __o };\n"
            "}\n"
            "template <typename __OffT, typename __SizeT>\n"
            "static __attribute__((always_inline)) unsigned __wgslBufferArrayViewOffset(__OffT __off, __SizeT __sz, unsigned __alignMask, unsigned __bufLen, unsigned __minBytes)\n"
            "{\n"
            "    if (__off < 0 || __sz < 0)\n"
            "        return 0u;\n"
            "    unsigned __aligned = static_cast<unsigned>(__off) & __alignMask;\n"
            "    unsigned __usz = static_cast<unsigned>(__sz);\n"
            "    return (__usz >= __minBytes && __bufLen >= __usz && __aligned <= __bufLen - __usz) ? __aligned : 0u;\n"
            "}\n"
            "template <typename __OffT, typename __SizeT>\n"
            "static __attribute__((always_inline)) unsigned __wgslBufferArrayViewSize(__OffT __off, __SizeT __sz, unsigned __alignMask, unsigned __bufLen, unsigned __minBytes)\n"
            "{\n"
            "    if (__off < 0 || __sz < 0)\n"
            "        return __minBytes;\n"
            "    unsigned __aligned = static_cast<unsigned>(__off) & __alignMask;\n"
            "    unsigned __usz = static_cast<unsigned>(__sz);\n"
            "    return (__usz >= __minBytes && __bufLen >= __usz && __aligned <= __bufLen - __usz) ? __usz : __minBytes;\n"
            "}\n"
            "template <typename __OffT, typename __SizeT>\n"
            "static __attribute__((always_inline)) __wgsl_bv_bounds __wgslBufferArrayViewBounds(__OffT __off, __SizeT __sz, unsigned __alignMask, unsigned __bufLen, unsigned __minBytes)\n"
            "{\n"
            "    if (__off < 0 || __sz < 0)\n"
            "        return { 0u, __minBytes };\n"
            "    unsigned __aligned = static_cast<unsigned>(__off) & __alignMask;\n"
            "    unsigned __usz = static_cast<unsigned>(__sz);\n"
            "    if (__usz >= __minBytes && __bufLen >= __usz && __aligned <= __bufLen - __usz)\n"
            "        return { __aligned, __usz };\n"
            "    return { 0u, __minBytes };\n"
            "}\n\n"_s);
    }

    m_shaderModule.clearUsesPackedVec3();
}

void FunctionDefinitionWriter::collectCallSiteInfo(AST::Function& function)
{
    if (!m_collectedFunctions.add(&function).isNewEntry)
        return;

    for (auto& callee : m_shaderModule.callGraph().callees(function)) {
        auto& callSiteInfo = m_callSiteInfo.add(callee.target, CallSiteInfo { }).iterator->value;
        for (auto& callSite : borrow(callee.callSites)) {
            auto& arguments = std::get<1>(callSite)->arguments();
            if (callSiteInfo.argumentKinds.size() < arguments.size())
                callSiteInfo.argumentKinds.grow(arguments.size());
            for (size_t i = 0; i < arguments.size(); ++i) {
                auto& argumentKinds = callSiteInfo.argumentKinds[i];
                argumentKinds.add(arguments[i].constantValue() ? ArgumentKind::Constant : ArgumentKind::Runtime);
                if (argumentKinds.containsAll({ ArgumentKind::Constant, ArgumentKind::Runtime }))
                    callSiteInfo.hasMixedArgument = true;
            }
        }
        collectCallSiteInfo(*callee.target);
    }
    m_functionsCalleesFirst.append(&function);
}

static bool returnsLargeAggregate(AST::Function& functionDefinition)
{
    if (functionDefinition.stage())
        return false;

    auto* returnType = functionDefinition.maybeReturnType();
    if (!returnType)
        return false;

    auto* type = returnType->inferredType();
    if (!type)
        return false;

    if (!std::holds_alternative<Types::Struct>(*type) && !std::holds_alternative<Types::Array>(*type))
        return false;

    constexpr unsigned minimumInlinedReturnSize = 128;
    auto size = type->maybeSize();
    return size && *size >= minimumInlinedReturnSize;
}

void FunctionDefinitionWriter::selectForcedInliningCallees()
{
    if (metalAppleGPUFamily() < 9)
        return;

    for (auto& entryPoint : m_shaderModule.callGraph().entrypoints()) {
        if (m_prepareResult.entryPoints.contains(entryPoint.originalName))
            collectCallSiteInfo(entryPoint.function);
    }

    constexpr uint64_t maximumInliningGrowthFactor = 4;
    constexpr uint64_t maximumBodyCount = std::numeric_limits<uint32_t>::max();

    uint64_t remainingGrowth = 0;
    for (auto* function : m_functionsCalleesFirst)
        remainingGrowth += function->span().length;
    remainingGrowth *= maximumInliningGrowthFactor;

    HashMap<AST::Function*, uint64_t> bodyCounts;
    for (size_t i = m_functionsCalleesFirst.size(); i--;) {
        auto& function = *copy(m_functionsCalleesFirst[i]);
        uint64_t bodies = std::max<uint64_t>(bodyCounts.get(&function), 1);
        bool forced = returnsLargeAggregate(function);
        auto callSiteInfo = m_callSiteInfo.find(&function);
        if (!forced && callSiteInfo != m_callSiteInfo.end() && callSiteInfo->value.hasMixedArgument) {
            uint64_t growth = (bodies - 1) * function.span().length;
            if (growth <= remainingGrowth) {
                remainingGrowth -= growth;
                forced = true;
            }
        }
        if (forced)
            m_forcedInliningCallees.add(&function);
        uint64_t inlinedBodies = forced ? bodies : 1;
        for (auto& callee : m_shaderModule.callGraph().callees(function)) {
            auto& calleeBodies = bodyCounts.add(callee.target, 0u).iterator->value;
            calleeBodies = std::min(calleeBodies + callee.callSites.size() * inlinedBodies, maximumBodyCount);
        }
    }
}

bool FunctionDefinitionWriter::shouldForceInlining(AST::Function& functionDefinition) const
{
    return !m_entryPointStage && m_forcedInliningCallees.contains(&functionDefinition);
}

static bool hasSampleMaskMember(AST::Structure& structure)
{
    for (auto& member : structure.members()) {
        if (member.builtin() == Builtin::SampleMask)
            return true;
        for (auto& attribute : member.attributes()) {
            if (auto* builtinAttribute = dynamicDowncast<AST::BuiltinAttribute>(attribute); builtinAttribute && builtinAttribute->builtin() == Builtin::SampleMask)
                return true;
        }
    }
    return false;
}

static bool isSampleMaskBuiltin(AST::Parameter& parameter)
{
    if (parameter.builtin() == Builtin::SampleMask)
        return true;
    for (auto& attribute : parameter.attributes()) {
        if (auto* builtinAttribute = dynamicDowncast<AST::BuiltinAttribute>(attribute); builtinAttribute && builtinAttribute->builtin() == Builtin::SampleMask)
            return true;
    }
    return false;
}

bool FunctionDefinitionWriter::shouldInjectSampleMaskOutput(AST::Structure& structDecl) const
{
    if (!m_deviceState.applySampleMask)
        return false;
    if (structDecl.role() != AST::StructureRole::FragmentOutput && structDecl.role() != AST::StructureRole::FragmentOutputWrapper)
        return false;
    return !hasSampleMaskMember(structDecl);
}

void FunctionDefinitionWriter::visit(AST::Function& functionDefinition)
{
    if (!m_visitedFunctions.add(&functionDefinition).isNewEntry)
        return;

    for (auto& callee : m_shaderModule.callGraph().callees(functionDefinition))
        visit(*callee.target);

    bool isFragmentWithSampleMask = m_deviceState.applySampleMask && functionDefinition.stage() == ShaderStage::Fragment;
    bool needsSyntheticSampleMaskReturnStruct = isFragmentWithSampleMask && !functionDefinition.maybeReturnType();
    if (needsSyntheticSampleMaskReturnStruct && !m_emittedSampleMaskOutputStruct) {
        m_emittedSampleMaskOutputStruct = true;
        m_body.append(m_indent, "struct __wgslSampleMaskFragmentOutput {\n"_s);
        {
            IndentationScope scope(m_indent);
            m_body.append(m_indent, "unsigned __wgslSampleMask [[sample_mask]];\n"_s);
        }
        m_body.append(m_indent, "};\n\n"_s);
    }

    for (auto& attribute : functionDefinition.attributes()) {
        checkErrorAndVisit(attribute);
        m_body.append(' ');
    }

    if (shouldForceInlining(functionDefinition))
        m_body.append("__attribute__((always_inline)) "_s);

    if (functionDefinition.maybeReturnType())
        visit(functionDefinition.maybeReturnType()->inferredType());
    else if (needsSyntheticSampleMaskReturnStruct)
        m_body.append("__wgslSampleMaskFragmentOutput"_s);
    else
        m_body.append("void"_s);

    m_body.append(' ', functionDefinition.name(), '(');
    bool first = true;
    bool hasDynamicOffsetsParameter = false;
    String sampleMaskInputParameterName;
    for (auto& parameter : functionDefinition.parameters()) {
        if (parameter.name() == "__DynamicOffsets"_s)
            hasDynamicOffsetsParameter = true;
        if (isFragmentWithSampleMask && isSampleMaskBuiltin(parameter))
            sampleMaskInputParameterName = parameter.name().id();
        if (!first)
            m_body.append(", "_s);
        switch (parameter.role()) {
        case AST::ParameterRole::UserDefined:
        case AST::ParameterRole::PackedResource:
            checkErrorAndVisit(parameter);
            break;
        case AST::ParameterRole::StageIn:
            checkErrorAndVisit(parameter);
            m_body.append(" [[stage_in]]"_s);
            break;
        case AST::ParameterRole::BindGroup:
            visitArgumentBufferParameter(parameter);
            break;
        }
        first = false;
    }

    if (isFragmentWithSampleMask && !hasDynamicOffsetsParameter) {
        if (!first)
            m_body.append(", "_s);
        m_body.append("const constant unsigned* __DynamicOffsets [[buffer("_s, m_shaderModule.configuration().maxBuffersForFragmentStage, ")]]"_s);
    }

    // Clear the flag set while serializing StageAttribute
    m_entryPointStage = std::nullopt;

    m_currentFunction = &functionDefinition;
    m_shouldDeclareForwardProgress = functionDefinition.containsLoop();
    m_body.append(")\n"_s);
    if (isFragmentWithSampleMask && (!sampleMaskInputParameterName.isEmpty() || needsSyntheticSampleMaskReturnStruct)) {
        m_body.append("{\n"_s);
        {
            IndentationScope scope(m_indent);
            writeLoopForwardProgressDeclarationIfNeeded();
            if (!sampleMaskInputParameterName.isEmpty())
                m_body.append(m_indent, sampleMaskInputParameterName, " &= __DynamicOffsets[2];\n"_s);
            visitStatements(functionDefinition.body().statements());
            if (needsSyntheticSampleMaskReturnStruct)
                m_body.append(m_indent, "return __wgslSampleMaskFragmentOutput { __DynamicOffsets[2] };\n"_s);
        }
        m_body.append(m_indent, '}');
    } else
        checkErrorAndVisit(functionDefinition.body());

    m_body.append("\n\n"_s);

    m_shouldDeclareForwardProgress = false;
    m_currentFunction = nullptr;
}

void FunctionDefinitionWriter::visit(AST::Structure& structDecl)
{
    m_structRole = { structDecl.role() };
    bool mayAliasMembers = m_shaderModule.usesBufferView()
        && (structDecl.role() == AST::StructureRole::UserDefinedResource
            || structDecl.role() == AST::StructureRole::PackedResource);
    m_body.append(m_indent, mayAliasMembers ? "struct __attribute__((may_alias)) "_s : "struct "_s, structDecl.name(), " {\n"_s);
    {
        IndentationScope scope(m_indent);
        unsigned paddingID = 0;
        bool shouldPack = structDecl.role() == AST::StructureRole::PackedResource;
        const auto& addPadding = [&](unsigned paddingSize) {
            ASSERT(shouldPack);
            m_body.append(m_indent, "uint8_t __padding"_s, ++paddingID, '[', String::number(paddingSize), "]; \n"_s);
        };

        for (auto& member : structDecl.members()) {
            auto& name = member.name();
            auto* type = member.type().inferredType();
            if (isPrimitive(type, Types::Primitive::TextureExternal) || isPrimitiveReference(type, Types::Primitive::TextureExternal))  {
                decltype(std::declval<ConstantValue>().integerValue()) bindingIndex = 0;
                for (auto& attribute : member.attributes()) {
                    if (auto* bindingAttribute = dynamicDowncast<AST::BindingAttribute>(attribute)) {
                        if (auto bindingIndexValue = bindingAttribute->binding().constantValue()) {
                            bindingIndex = bindingIndexValue->integerValue();
                            break;
                        }
                    }
                }
                m_body.append(m_indent, "texture2d<float> __"_s, name, "_FirstPlane [[id("_s, bindingIndex, ")]];\n"_s,
                    m_indent, "texture2d<float> __"_s, name, "_SecondPlane [[id("_s, (bindingIndex + 1), ")]];\n"_s,
                    m_indent, "float3x2 __"_s, name, "_UVRemapMatrix [[id("_s, (bindingIndex + 2), ")]];\n"_s,
                    m_indent, "float4x3 __"_s, name, "_ColorSpaceConversionMatrix [[id("_s, (bindingIndex + 3), ")]];\n"_s,
                    m_indent, "float3x4 __"_s, name, "_PrimariesConversionMatrix [[id("_s, (bindingIndex + 4), ")]];\n"_s,
                    m_indent, "uint2 __"_s, name, "_VisibleSize [[id("_s, (bindingIndex + 5), ")]];\n"_s);
                continue;
            }

            m_body.append(m_indent);

            // Check if this member has @builtin(clip_distances) attribute
            // Metal requires: float name [[clip_distance]] [N];
            bool isClipDistances = false;
            for (auto& attribute : member.attributes()) {
                if (auto* builtinAttr = dynamicDowncast<AST::BuiltinAttribute>(attribute)) {
                    if (builtinAttr->builtin() == Builtin::ClipDistances) {
                        isClipDistances = true;
                        break;
                    }
                }
            }

            if (isClipDistances) {
                // For clip_distances, generate: float name [[clip_distance]] [N];
                auto* arrayType = std::get_if<Types::Array>(member.type().inferredType());
                ASSERT(arrayType);
                visit(arrayType->element); // Generate float
                m_body.append(' ', name);

                // Generate attributes (e.g., [[clip_distance]])
                for (auto &attribute : member.attributes()) {
                    m_body.append(' ');
                    visit(attribute);
                }

                // Generate array subscript [N]
                m_body.append(" ["_s);
                if (auto* size = std::get_if<unsigned>(&arrayType->size))
                    m_body.append(*size);
                m_body.append(']');
            } else {
                if (mayAliasMembers)
                    m_body.append("__wgsl_may_alias<"_s);
                visit(member.type().inferredType());
                if (mayAliasMembers)
                    m_body.append('>');
                m_body.append(' ', name);

                for (auto &attribute : member.attributes()) {
                    m_body.append(' ');
                    visit(attribute);
                }
            }
            m_body.append(";\n"_s);

            if (shouldPack && member.padding())
                addPadding(member.padding());
        }

        bool injectSampleMask = shouldInjectSampleMaskOutput(structDecl);
        if (injectSampleMask)
            m_body.append(m_indent, "unsigned __wgslSampleMask [[sample_mask]];\n"_s);

        if (structDecl.role() == AST::StructureRole::VertexOutput || structDecl.role() == AST::StructureRole::FragmentOutput) {
            m_body.append('\n', m_indent, "template<typename T>\n"_s,
                m_indent, structDecl.name(), "(const thread T& other)\n"_s);
            {
                IndentationScope scope(m_indent);
                char prefix = ':';

                // First pass: initialize non-clip_distances members in initializer list
                for (auto& member : structDecl.members()) {
                    // Check if this is a clip_distances member
                    bool isClipDistances = false;
                    for (auto& attribute : member.attributes()) {
                        if (auto* builtinAttr = dynamicDowncast<AST::BuiltinAttribute>(attribute)) {
                            if (builtinAttr->builtin() == Builtin::ClipDistances) {
                                isClipDistances = true;
                                break;
                            }
                        }
                    }

                    if (isClipDistances)
                        continue; // Skip C-style arrays in member initializer list

                    auto& name = member.name();
                    m_body.append(m_indent, prefix, ' ', name, "(other."_s, name, ")\n"_s);
                    prefix = ',';
                }

                if (injectSampleMask)
                    m_body.append(m_indent, prefix, " __wgslSampleMask(0xFFFFFFFFu)\n"_s);
            }
            m_body.append(m_indent, "{\n"_s);
            {
                IndentationScope scope(m_indent);

                // Second pass: copy clip_distances arrays in constructor body
                for (auto& member : structDecl.members()) {
                    bool isClipDistances = false;
                    for (auto& attribute : member.attributes()) {
                        if (auto* builtinAttr = dynamicDowncast<AST::BuiltinAttribute>(attribute)) {
                            if (builtinAttr->builtin() == Builtin::ClipDistances) {
                                isClipDistances = true;
                                break;
                            }
                        }
                    }

                    if (isClipDistances) {
                        auto& name = member.name();
                        auto* arrayType = std::get_if<Types::Array>(member.type().inferredType());
                        ASSERT(arrayType);

                        // Generate: for (unsigned i = 0; i < N; ++i) field5[i] = other.field5[i];
                        m_body.append(m_indent, "for (unsigned __i = 0; __i < "_s);
                        if (auto* size = std::get_if<unsigned>(&arrayType->size))
                            m_body.append(*size);
                        m_body.append("; ++__i) "_s, name, "[__i] = other."_s, name, "[__i];\n"_s);
                    }
                }
            }
            m_body.append(m_indent, "}\n"_s);
        } else if (structDecl.role() == AST::StructureRole::FragmentOutputWrapper || structDecl.role() == AST::StructureRole::VertexOutputWrapper) {
            ASSERT(structDecl.members().size() == 1);
            auto& member = structDecl.members()[0];

            m_body.append('\n', m_indent, "template<typename T>\n"_s,
                m_indent, structDecl.name(), "(T value)\n"_s);
            {
                IndentationScope scope(m_indent);
                m_body.append(m_indent, ": "_s, member.name(), "(value)\n"_s);
                if (injectSampleMask)
                    m_body.append(m_indent, ", __wgslSampleMask(0xFFFFFFFFu)\n"_s);
            }
            m_body.append(m_indent, "{ }\n"_s);
        }
    }
    m_body.append(m_indent, "};\n\n"_s);

    if (structDecl.role() == AST::StructureRole::PackedResource) {
        m_body.append(m_indent, "template<> struct __PackedTypeImpl<"_s, structDecl.original()->name(), "> { using Type = "_s, structDecl.name(), "; };\n"_s);
        m_body.append(m_indent, "template<> struct __UnpackedTypeImpl<"_s, structDecl.name(), "> { using Type = "_s, structDecl.original()->name(), "; };\n\n"_s);
    }

    m_structRole = std::nullopt;

    if (structDecl.role() == AST::StructureRole::BindGroup) {
        for (auto& member : structDecl.members()) {
            auto* type = member.type().inferredType();
            if (auto* reference = std::get_if<Types::Reference>(type))
                type = reference->element;
            if (std::holds_alternative<Types::Buffer>(*type))
                continue;
            if (auto maybeSize = type->maybeSize(); maybeSize && *maybeSize < std::numeric_limits<unsigned>::max())
                m_body.append(m_indent, "static_assert(sizeof("_s, structDecl.name(), "::"_s, member.name(), ") == "_s, *maybeSize, ");\n\n"_s);
        }
    }

}

// Records a call to the packing helper for a struct, or for an array of structs, along with the
// helpers of its members that it calls in turn, so that generatePackingHelpers() emits only those.
void FunctionDefinitionWriter::usePackingHelper(PackingHelper helper, const Type* type)
{
    if (!type)
        return;

    if (auto* reference = std::get_if<Types::Reference>(type))
        type = reference->element;

    // The array helpers are templates, which call the helper for the element type on each element.
    if (auto* array = std::get_if<Types::Array>(type)) {
        usePackingHelper(helper, array->element);
        return;
    }

    auto* structType = std::get_if<Types::Struct>(type);
    if (!structType)
        return;

    // A struct's helpers belong to its packed counterpart, but the calls are typed with the original.
    auto* structure = &structType->structure;
    if (structure->role() != AST::StructureRole::PackedResource)
        structure = m_packedStructures.get(structure);
    if (!structure)
        return;

    auto& usedHelpers = helper == PackingHelper::Pack ? m_usedPackHelpers : m_usedUnpackHelpers;
    if (!usedHelpers.add(structure).isNewEntry)
        return;

    for (auto& member : structure->members())
        usePackingHelper(helper, member.type().inferredType());
}

void FunctionDefinitionWriter::generatePackingHelpers(AST::Structure& structure)
{
    if (structure.role() != AST::StructureRole::PackedResource || !structure.inferredType()->isConstructible())
        return;

    auto& packedName = structure.name();
    auto unpackedName = structure.original()->name();

    if (m_usedPackHelpers.contains(&structure)) {
        m_body.append(m_indent, "static __attribute__((always_inline)) "_s, packedName, " __pack("_s, unpackedName, " unpacked)\n"_s,
            m_indent, "{\n"_s);
        {
            IndentationScope scope(m_indent);
            m_body.append(m_indent, packedName, " packed;\n"_s);
            for (auto& member : structure.members()) {
                auto& name = member.name();
                auto* memberType = member.type().inferredType();
                bool needsPack = memberType->packing() & (Packing::PStruct | Packing::PArray);
                if (!needsPack) {
                    if (auto* matrix = std::get_if<Types::Matrix>(memberType))
                        needsPack = matrix->rows == 3;
                }
                if (needsPack)
                    m_body.append(m_indent, "packed."_s, name, " = __pack(unpacked."_s, name, ");\n"_s);
                else
                    m_body.append(m_indent, "packed."_s, name, " = unpacked."_s, name, ";\n"_s);
            }
            m_body.append(m_indent, "return packed;\n"_s);
        }
        m_body.append(m_indent, "}\n\n"_s);
    }

    if (m_usedUnpackHelpers.contains(&structure)) {
        m_body.append(m_indent, "static "_s, unpackedName, " __unpack("_s, packedName, " packed)\n"_s,
            m_indent, "{\n"_s);
        {
            IndentationScope scope(m_indent);
            m_body.append(m_indent, unpackedName, " unpacked;\n"_s);
            for (auto& member : structure.members()) {
                auto& name = member.name();
                auto* memberType = member.type().inferredType();
                bool needsUnpack = memberType->packing() & (Packing::PStruct | Packing::PArray);
                if (!needsUnpack) {
                    if (auto* matrix = std::get_if<Types::Matrix>(memberType))
                        needsUnpack = matrix->rows == 3;
                }
                if (needsUnpack)
                    m_body.append(m_indent, "unpacked."_s, name, " = __unpack(packed."_s, name, ");\n"_s);
                else
                    m_body.append(m_indent, "unpacked."_s, name, " = packed."_s, name, ";\n"_s);
            }
            m_body.append(m_indent, "return unpacked;\n"_s);
        }
        m_body.append(m_indent, "}\n\n"_s);
    }
}

bool FunctionDefinitionWriter::shouldPackType() const
{
    if (m_structRole.has_value() && (*m_structRole == AST::StructureRole::PackedResource || *m_structRole == AST::StructureRole::BindGroup))
        return true;
    if (m_variableRole.has_value() && *m_variableRole == AST::VariableRole::PackedResource)
        return true;
    if (m_parameterRole.has_value() && (*m_parameterRole == AST::ParameterRole::PackedResource))
        return true;
    return false;
}

bool FunctionDefinitionWriter::emitPackedVector(const Types::Vector& vector, bool shouldPack)
{
    if (!shouldPack)
        return false;

    // The only vectors that need to be packed are the vectors with 3 elements,
    // because their size differs between Metal and WGSL (4 * element size vs
    // 3 * element size, respectively)
    if (vector.size != 3)
        return false;

    auto& primitive = std::get<Types::Primitive>(*vector.element);
    switch (primitive.kind) {
    case Types::Primitive::AbstractInt:
    case Types::Primitive::I32:
        m_body.append("packed_int"_s, vector.size);
        break;
    case Types::Primitive::U32:
        m_body.append("packed_uint"_s, vector.size);
        break;
    case Types::Primitive::AbstractFloat:
    case Types::Primitive::F32:
        m_body.append("packed_float"_s, vector.size);
        break;
    case Types::Primitive::F16:
        m_body.append("packed_half"_s, vector.size);
        break;
    case Types::Primitive::Bool:
    case Types::Primitive::Void:
    case Types::Primitive::Sampler:
    case Types::Primitive::SamplerComparison:
    case Types::Primitive::TextureExternal:
    case Types::Primitive::AccessMode:
    case Types::Primitive::TexelFormat:
    case Types::Primitive::AddressSpace:
        RELEASE_ASSERT_NOT_REACHED();
    }
    return true;
}

void FunctionDefinitionWriter::visit(AST::Variable& variable)
{
    serializeVariable(variable);
}

void FunctionDefinitionWriter::visit(AST::ConstAssert&)
{
    // const_assert should not generate any code
}

void FunctionDefinitionWriter::serializeVariable(AST::Variable& variable)
{
    if (variable.flavor() == AST::VariableFlavor::Const)
        return;

    auto variableRoleScope = SetForScope(m_variableRole, std::optional<AST::VariableRole> { variable.role() });

    const Type* type = variable.storeType();
    if (isPrimitiveReference(type, Types::Primitive::TextureExternal)) {
        ASSERT(variable.maybeInitializer());
        m_body.append("texture_external "_s, variable.name(), " { "_s);
        visit(*variable.maybeInitializer());
        m_body.append("_FirstPlane, "_s);
        visit(*variable.maybeInitializer());
        m_body.append("_SecondPlane, "_s);
        visit(*variable.maybeInitializer());
        m_body.append("_UVRemapMatrix, "_s);
        visit(*variable.maybeInitializer());
        m_body.append("_ColorSpaceConversionMatrix, "_s);
        visit(*variable.maybeInitializer());
        m_body.append("_PrimariesConversionMatrix, "_s);
        visit(*variable.maybeInitializer());
        m_body.append("_VisibleSize }"_s);
        return;
    }

    if (auto* qualifier = variable.maybeQualifier(); qualifier && qualifier->addressSpace() == AddressSpace::Workgroup) {
        if (auto* bufType = std::get_if<Types::Buffer>(type)) {
            m_body.append("threadgroup __wgsl_workgroup_buffer<"_s);
            WTF::switchOn(bufType->size,
                [&](unsigned size) {
                    m_body.append(size);
                },
                [&](std::monostate) {
                    m_body.append(1);
                },
                [&](AST::Expression* size) {
                    visit(*size);
                });
            m_body.append("> "_s, variable.name(), " { }"_s);
            return;
        }
    }

    if (auto* qualifier = variable.maybeQualifier()) {
        switch (qualifier->addressSpace()) {
        case AddressSpace::Workgroup:
            m_body.append("threadgroup "_s);
            break;
        case AddressSpace::Function:
        case AddressSpace::Handle:
        case AddressSpace::Immediate:
        case AddressSpace::Private:
        case AddressSpace::Storage:
        case AddressSpace::Uniform:
            break;
        }
    }

    if (!emitTextureReference(type))
        visit(type);
    m_body.append(' ', variable.name());

    if (variable.flavor() == AST::VariableFlavor::Override)
        return;

    if (auto* initializer = variable.maybeInitializer()) {
        m_body.append(" = "_s);
        visit(type, *initializer);
    } else
        m_body.append(" { }"_s);
}

// Every texture is bound through an argument buffer, so any texture a function can name is in the
// constant address space, and is referred to there instead of being copied. A copy would only copy
// the texture's handle, but it is expensive to compile: since MSL 3.2 some of a texture's copy
// constructors take a coherent(device) texture, which is a separate specialization of the texture
// class, and resolving the copy has to instantiate that specialization, which costs about as much
// as the texture class itself. That is paid for each texture type a library copies.
bool FunctionDefinitionWriter::emitTextureReference(const Type* type)
{
    if (auto* reference = std::get_if<Types::Reference>(type)) {
        if (reference->addressSpace != AddressSpace::Handle)
            return false;
        type = reference->element;
    }

    if (!std::holds_alternative<Types::Texture>(*type) && !std::holds_alternative<Types::TextureStorage>(*type) && !std::holds_alternative<Types::TextureDepth>(*type))
        return false;

    m_body.append("const constant "_s);
    visit(type);
    m_body.append('&');
    return true;
}

void FunctionDefinitionWriter::visit(AST::Attribute& attribute)
{
    AST::Visitor::visit(attribute);
}

void FunctionDefinitionWriter::visit(AST::BuiltinAttribute& builtin)
{
    // Built-in attributes are only valid for parameters. If a struct member originally
    // had a built-in attribute it must have already been hoisted into a parameter, but
    // we keep the original struct so we can reconstruct it.
    if (m_structRole.has_value() && *m_structRole != AST::StructureRole::VertexOutput && *m_structRole != AST::StructureRole::VertexOutputWrapper && *m_structRole != AST::StructureRole::FragmentOutput && *m_structRole != AST::StructureRole::FragmentOutputWrapper)
        return;

    switch (builtin.builtin()) {
    case Builtin::ClipDistances:
        m_body.append("[[clip_distance]]"_s);
        break;
    case Builtin::FragDepth:
        switch (builtin.depthMode()) {
        case AST::DepthMode::Any:
            m_body.append("[[depth(any)]]"_s);
            break;
        case AST::DepthMode::Less:
            m_body.append("[[depth(less)]]"_s);
            break;
        case AST::DepthMode::Greater:
            m_body.append("[[depth(greater)]]"_s);
            break;
        }
        break;
    case Builtin::FrontFacing:
        m_body.append("[[front_facing]]"_s);
        break;
    case Builtin::GlobalInvocationId:
        m_body.append("[[thread_position_in_grid]]"_s);
        break;
    case Builtin::GlobalInvocationIndex:
        RELEASE_ASSERT_NOT_REACHED();
        break;
    case Builtin::InstanceIndex:
        m_body.append("[[instance_id]]"_s);
        break;
    case Builtin::LocalInvocationId:
        m_body.append("[[thread_position_in_threadgroup]]"_s);
        break;
    case Builtin::LocalInvocationIndex:
        m_body.append("[[thread_index_in_threadgroup]]"_s);
        break;
    case Builtin::NumWorkgroups:
        m_body.append("[[threadgroups_per_grid]]"_s);
        break;
    case Builtin::Position:
        m_body.append("[[position]]"_s);
        break;
    case Builtin::PrimitiveIndex:
        m_body.append("[[primitive_id]]"_s);
        break;
    case Builtin::SampleIndex:
        m_body.append("[[sample_id]]"_s);
        break;
    case Builtin::SampleMask:
        m_body.append("[[sample_mask]]"_s);
        break;
    case Builtin::SubgroupInvocationId:
        m_body.append("[[thread_index_in_simdgroup]]"_s);
        break;
    case Builtin::SubgroupSize:
        m_body.append("[[threads_per_simdgroup]]"_s);
        break;
    case Builtin::SubgroupId:
        m_body.append("[[simdgroup_index_in_threadgroup]]"_s);
        break;
    case Builtin::NumSubgroups:
        m_body.append("[[simdgroups_per_threadgroup]]"_s);
        break;
    case Builtin::ThreadsPerThreadgroup:
        m_body.append("[[threads_per_threadgroup]]"_s);
        break;
    case Builtin::VertexIndex:
        m_body.append("[[vertex_id]]"_s);
        break;
    case Builtin::WorkgroupId:
        m_body.append("[[threadgroup_position_in_grid]]"_s);
        break;
    case Builtin::WorkgroupIndex:
        RELEASE_ASSERT_NOT_REACHED();
        break;
    }
}

void FunctionDefinitionWriter::visit(AST::StageAttribute& stage)
{
    m_entryPointStage = { stage.stage() };
    switch (stage.stage()) {
    case ShaderStage::Vertex:
        m_body.append("[[vertex]]"_s);
        break;
    case ShaderStage::Fragment:
        m_body.append("[[fragment]]"_s);
        break;
    case ShaderStage::Compute:
        m_body.append("[[kernel]]"_s);
        break;
    }
}

void FunctionDefinitionWriter::visit(AST::GroupAttribute& group)
{
    unsigned bufferIndex = group.group().constantValue()->integerValue();
    if (m_entryPointStage.has_value() && *m_entryPointStage == ShaderStage::Vertex) {
        ASSERT(m_shaderModule.configuration().maxBuffersPlusVertexBuffersForVertexStage > 0);
        auto max = m_shaderModule.configuration().maxBuffersPlusVertexBuffersForVertexStage - 1;
        bufferIndex = vertexBufferIndexForBindGroup(bufferIndex, max);
    }
    m_body.append("[[buffer("_s, bufferIndex, ")]]"_s);
}

void FunctionDefinitionWriter::visit(AST::BindingAttribute& binding)
{
    m_body.append("[[id("_s, binding.binding().constantValue()->integerValue(), ")]]"_s);
}

void FunctionDefinitionWriter::visit(AST::LocationAttribute& location)
{
    if (m_structRole.has_value()) {
        auto role = *m_structRole;
        switch (role) {
        case AST::StructureRole::VertexOutput:
        case AST::StructureRole::FragmentInput:
        case AST::StructureRole::VertexOutputWrapper:
            m_body.append("[[user(loc"_s, location.location().constantValue()->integerValue(), ")]]"_s);
            return;
        case AST::StructureRole::BindGroup:
        case AST::StructureRole::UserDefined:
        case AST::StructureRole::ComputeInput:
        case AST::StructureRole::UserDefinedResource:
        case AST::StructureRole::PackedResource:
            return;
        case AST::StructureRole::FragmentOutputWrapper:
        case AST::StructureRole::FragmentOutput:
            m_body.append("[[color("_s, location.location().constantValue()->integerValue(), ")]]"_s);
            return;
        case AST::StructureRole::VertexInput:
            m_body.append("[[attribute("_s, location.location().constantValue()->integerValue(), ")]]"_s);
            break;
        }
    }
}

void FunctionDefinitionWriter::visit(AST::BlendSrcAttribute& blendSrc)
{
    // @blend_src is only valid on fragment outputs, where it selects the blending unit input
    // for @location(0): [[color(0)]] [[index(0)]] or [[color(0)]] [[index(1)]].
    if (m_structRole.has_value() && *m_structRole == AST::StructureRole::FragmentOutput)
        m_body.append("[[index("_s, blendSrc.blendSrc().constantValue()->integerValue(), ")]]"_s);
}

void FunctionDefinitionWriter::visit(AST::WorkgroupSizeAttribute&)
{
    // This attribute shouldn't generate any code. The workgroup size is passed
    // to the API through the EntryPointInformation.
}

void FunctionDefinitionWriter::visit(AST::SizeAttribute&)
{
    // This attribute shouldn't generate any code. The size is used when serializing
    // structs.
}

void FunctionDefinitionWriter::visit(AST::AlignAttribute&)
{
    // This attribute shouldn't generate any code. The alignment is used when
    // serializing structs.
}

static ASCIILiteral convertToSampleMode(InterpolationType type, InterpolationSampling sampleType)
{
    switch (type) {
    case InterpolationType::Flat:
        return "flat"_s;
    case InterpolationType::Linear:
        switch (sampleType) {
        case InterpolationSampling::First:
        case InterpolationSampling::Either:
            RELEASE_ASSERT_NOT_REACHED();
        case InterpolationSampling::Center:
            return "center_no_perspective"_s;
        case InterpolationSampling::Centroid:
            return "centroid_no_perspective"_s;
        case InterpolationSampling::Sample:
            return "sample_no_perspective"_s;
        }
    case InterpolationType::Perspective:
        switch (sampleType) {
        case InterpolationSampling::First:
        case InterpolationSampling::Either:
            RELEASE_ASSERT_NOT_REACHED();
        case InterpolationSampling::Center:
            return "center_perspective"_s;
        case InterpolationSampling::Centroid:
            return "centroid_perspective"_s;
        case InterpolationSampling::Sample:
            return "sample_perspective"_s;
        }
    }

    ASSERT_NOT_REACHED();
    return "flat"_s;
}

void FunctionDefinitionWriter::visit(AST::InterpolateAttribute& attribute)
{
    m_body.append("[["_s, convertToSampleMode(attribute.type(), attribute.sampling()), "]]"_s);
}

void FunctionDefinitionWriter::visit(AST::InvariantAttribute&)
{
    if (!m_structRole.has_value() || (*m_structRole != AST::StructureRole::VertexOutput && *m_structRole != AST::StructureRole::VertexOutputWrapper))
        return;

    m_body.append("[[invariant]]"_s);
}

// Types
void FunctionDefinitionWriter::visit(const Type* type, bool shouldPack)
{
    using namespace WGSL::Types;

    shouldPack |= shouldPackType();

    WTF::switchOn(*type,
        [&](const Primitive& primitive) {
            switch (primitive.kind) {
            case Types::Primitive::AbstractInt:
            case Types::Primitive::I32:
                m_body.append("int"_s);
                break;
            case Types::Primitive::U32:
                m_body.append("unsigned"_s);
                break;
            case Types::Primitive::AbstractFloat:
            case Types::Primitive::F32:
                m_body.append("float"_s);
                break;
            case Types::Primitive::F16:
                m_body.append("half"_s);
                break;
            case Types::Primitive::Void:
            case Types::Primitive::Bool:
            case Types::Primitive::Sampler:
                m_body.append(*type);
                break;
            case Types::Primitive::SamplerComparison:
                m_body.append("sampler"_s);
                break;
            case Types::Primitive::TextureExternal:
                m_body.append("texture_external"_s);
                break;
            case Types::Primitive::AccessMode:
            case Types::Primitive::TexelFormat:
            case Types::Primitive::AddressSpace:
                RELEASE_ASSERT_NOT_REACHED();
            }
        },
        [&](const Vector& vector) {
            if (emitPackedVector(vector, shouldPack))
                return;
            m_body.append("vec<"_s);
            visit(vector.element, shouldPack);
            m_body.append(", "_s, vector.size, '>');
        },
        [&](const Matrix& matrix) {
            if (shouldPack && matrix.rows == 3) {
                m_body.append("PackedMatrix<"_s);
                visit(matrix.element, shouldPack);
                m_body.append(", "_s, matrix.columns, '>');
            } else {
                m_body.append("matrix<"_s);
                visit(matrix.element, shouldPack);
                m_body.append(", "_s, matrix.columns, ", "_s, matrix.rows, '>');
            }
        },
        [&](const Array& array) {
            m_body.append("array<"_s);
            auto* vector = std::get_if<Types::Vector>(array.element);
            if (vector && vector->size == 3 && shouldPack) {
                m_body.append("PackedVec3<"_s);
                visit(vector->element, shouldPack);
                m_body.append(">"_s);
            } else
                visit(array.element, shouldPack);
            m_body.append(", "_s);
            WTF::switchOn(array.size,
                [&](unsigned size) { m_body.append(size); },
                [&](std::monostate) { m_body.append(1); },
                [&](AST::Expression* size) {
                    visit(*size);
                });
            m_body.append('>');
        },
        [&](const Struct& structure) {
            if (shouldPack && structure.structure.role() == AST::StructureRole::UserDefinedResource)
                m_body.append("__PackedType<"_s, structure.structure.name(), ">"_s);
            else
                m_body.append(structure.structure.name());
        },
        [&](const PrimitiveStruct& structure) {
            m_body.append(structure.name, '<');
            bool first = true;
            for (auto& value : structure.values) {
                if (!first)
                    m_body.append(", "_s);
                first = false;
                visit(value, shouldPack);
            }
            m_body.append('>');
        },
        [&](const Texture& texture) {
            ASCIILiteral type;
            ASCIILiteral access = "sample"_s;
            switch (texture.kind) {
            case Types::Texture::Kind::Texture1d:
                type = "texture1d"_s;
                break;
            case Types::Texture::Kind::Texture2d:
                type = "texture2d"_s;
                break;
            case Types::Texture::Kind::Texture2dArray:
                type = "texture2d_array"_s;
                break;
            case Types::Texture::Kind::Texture3d:
                type = "texture3d"_s;
                break;
            case Types::Texture::Kind::TextureCube:
                type = "texturecube"_s;
                break;
            case Types::Texture::Kind::TextureCubeArray:
                type = "texturecube_array"_s;
                break;
            case Types::Texture::Kind::TextureMultisampled2d:
                type = "texture2d_ms"_s;
                access = "read"_s;
                break;
            }
            m_body.append(type, '<');
            visit(texture.element, shouldPack);
            m_body.append(", access::"_s, access, '>');
        },
        [&](const TextureStorage& texture) {
            ASCIILiteral base;
            ASCIILiteral mode;
            switch (texture.kind) {
            case Types::TextureStorage::Kind::TextureStorage1d:
                base = "texture1d"_s;
                break;
            case Types::TextureStorage::Kind::TextureStorage2d:
                base = "texture2d"_s;
                break;
            case Types::TextureStorage::Kind::TextureStorage2dArray:
                base = "texture2d_array"_s;
                break;
            case Types::TextureStorage::Kind::TextureStorage3d:
                base = "texture3d"_s;
                break;
            }
            switch (texture.access) {
            case AccessMode::Read:
                mode = "read"_s;
                break;
            case AccessMode::Write:
                mode = "write"_s;
                break;
            case AccessMode::ReadWrite:
                mode = "read_write"_s;
                break;
            }
            m_body.append(base, '<');
            visit(shaderTypeForTexelFormat(texture.format, m_shaderModule.types()));
            m_body.append(", access::"_s, mode, '>');
        },
        [&](const TextureDepth& texture) {
            ASCIILiteral base;
            switch (texture.kind) {
            case TextureDepth::Kind::TextureDepth2d:
                base = "depth2d"_s;
                break;
            case TextureDepth::Kind::TextureDepth2dArray:
                base = "depth2d_array"_s;
                break;
            case TextureDepth::Kind::TextureDepthCube:
                base = "depthcube"_s;
                break;
            case TextureDepth::Kind::TextureDepthCubeArray:
                base = "depthcube_array"_s;
                break;
            case TextureDepth::Kind::TextureDepthMultisampled2d:
                base = "depth2d_ms"_s;
                break;
            }
            m_body.append(base, "<float>"_s);
        },
        [&](const Reference& reference) {
            auto addressSpace = serializeAddressSpace(reference.addressSpace);
            if (addressSpace.isNull()) {
                visit(reference.element);
                return;
            }
            if (reference.accessMode == AccessMode::Read)
                m_body.append("const "_s);
            m_body.append(addressSpace, ' ');
            visit(reference.element);
            m_body.append('&');
        },
        [&](const Pointer& pointer) {
            auto addressSpace = serializeAddressSpace(pointer.addressSpace);
            if (pointer.accessMode == AccessMode::Read)
                m_body.append("const "_s);
            if (addressSpace)
                m_body.append(addressSpace, ' ');
            bool shouldPack = pointer.addressSpace == AddressSpace::Storage || pointer.addressSpace == AddressSpace::Uniform || pointer.addressSpace == AddressSpace::Immediate || (pointer.addressSpace == AddressSpace::Workgroup && (pointer.element->containsRuntimeArray() || (m_shaderModule.usesBufferView() && pointer.element->isHostShareable())));
            bool useMayAlias = m_shaderModule.usesBufferView() && isBufferViewAddressSpace(pointer.addressSpace) && !std::holds_alternative<Types::Atomic>(*pointer.element) && !std::holds_alternative<Types::Buffer>(*pointer.element);
            if (useMayAlias)
                m_body.append("__wgsl_may_alias<"_s);
            visit(pointer.element, shouldPack);
            if (useMayAlias)
                m_body.append(">*"_s);
            else
                m_body.append('*');
        },
        [&](const Atomic& atomic) {
            if (atomic.element == m_shaderModule.types().i32Type())
                m_body.append("atomic_int"_s);
            else
                m_body.append("atomic_uint"_s);
        },
        [&](const Types::Buffer&) {
            m_body.append("__wgsl_buffer_t"_s);
        },
        [&](const Function&) {
            RELEASE_ASSERT_NOT_REACHED();
        },
        [&](const TypeConstructor&) {
            RELEASE_ASSERT_NOT_REACHED();
        });
}

void FunctionDefinitionWriter::visit(AST::Parameter& parameter)
{
    auto parameterRoleScope = SetForScope(m_parameterRole, parameter.role());
    auto* type = parameter.typeName().inferredType();
    if (!emitTextureReference(type))
        visit(type);
    m_body.append(' ', parameter.name());
    for (auto& attribute : parameter.attributes()) {
        m_body.append(' ');
        checkErrorAndVisit(attribute);
    }
}

void FunctionDefinitionWriter::visitArgumentBufferParameter(AST::Parameter& parameter)
{
    m_body.append("constant "_s);
    visit(parameter.typeName().inferredType());
    m_body.append("& "_s, parameter.name());
    for (auto& attribute : parameter.attributes()) {
        m_body.append(' ');
        checkErrorAndVisit(attribute);
    }
}

void FunctionDefinitionWriter::visit(AST::Expression& expression)
{
    visit(expression.inferredType(), expression);
}

bool FunctionDefinitionWriter::outlineConstant(const Type* type, AST::Expression& expression)
{
    const auto& constantValue = expression.constantValue();
    if (!constantValue)
        return false;

    auto* maybeArrayValue = std::get_if<ConstantArray>(&*constantValue);
    if (!maybeArrayValue)
        return false;

    auto constantName = makeString("__wgslConst"_s, m_constID++);

    std::swap(m_body, m_constants);

    m_body.append("const constant "_s);
    visit(type);
    m_body.append(' ', constantName, " = "_s);
    serializeConstant(type, *constantValue);
    m_body.append(";\n"_s);

    std::swap(m_body, m_constants);

    m_body.append(constantName);
    return true;
}

void FunctionDefinitionWriter::visit(const Type* type, AST::Expression& expression)
{
    if (outlineConstant(type, expression))
        return;

    if (const auto& constantValue = expression.constantValue()) {
        serializeConstant(type, *constantValue);
        return;
    }

    if (auto* call = dynamicDowncast<AST::CallExpression>(expression))
        visit(type, *call);
    else if (auto* identity = dynamicDowncast<AST::IdentityExpression>(expression))
        visit(type, identity->expression());
    else
        AST::Visitor::visit(expression);
}

static bool isArrayTexture(const Type* type)
{
    if (auto* texture = std::get_if<Types::Texture>(type))
        return texture->kind == Types::Texture::Kind::Texture2dArray || texture->kind == Types::Texture::Kind::TextureCubeArray;
    if (auto* textureStorage = std::get_if<Types::TextureStorage>(type))
        return textureStorage->kind == Types::TextureStorage::Kind::TextureStorage2dArray;
    if (auto* textureDepth = std::get_if<Types::TextureDepth>(type))
        return textureDepth->kind == Types::TextureDepth::Kind::TextureDepth2dArray || textureDepth->kind == Types::TextureDepth::Kind::TextureDepthCubeArray;
    return false;
}

// WGSL requires the array index of a texture builtin to be clamped to [0, textureNumLayers(t) - 1].
// Metal applies the upper bound itself, but its array index parameter is unsigned, so a negative
// signed index would convert to a very large value and select the last layer rather than the first.
// Only the lower bound has to be applied here, and only when the index is signed.
static void visitArrayIndexArgument(FunctionDefinitionWriter* writer, AST::Expression& arrayIndex)
{
    auto* primitive = std::get_if<Types::Primitive>(arrayIndex.inferredType());
    if (primitive && primitive->kind == Types::Primitive::U32) {
        writer->visit(arrayIndex);
        return;
    }

    writer->stringBuilder().append("max("_s);
    writer->visit(arrayIndex);
    writer->stringBuilder().append(", 0)"_s);
}

static constexpr unsigned noArrayIndexArgument = std::numeric_limits<unsigned>::max();

static void visitArguments(FunctionDefinitionWriter* writer, AST::CallExpression& call, unsigned startOffset = 0, unsigned arrayIndexOffset = noArrayIndexArgument)
{
    writer->stringBuilder().append('(');
    for (unsigned i = startOffset; i < call.arguments().size(); ++i) {
        if (i != startOffset)
            writer->stringBuilder().append(", "_s);
        if (i == arrayIndexOffset)
            visitArrayIndexArgument(writer, call.arguments()[i]);
        else
            writer->visit(call.arguments()[i]);
    }
    writer->stringBuilder().append(')');
}

// The array index of a texture builtin, when the texture is arrayed, always immediately follows
// the coordinates.
static unsigned arrayIndexOffsetForTexture(AST::CallExpression& call, unsigned textureOffset, unsigned coordinatesOffset)
{
    if (!isArrayTexture(call.arguments()[textureOffset].inferredType()))
        return noArrayIndexArgument;
    return coordinatesOffset + 1;
}

static void emitTextureDimensions(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    const auto* vector = std::get_if<Types::Vector>(call.inferredType());
    const auto& get = [&](ASCIILiteral property) {
        writer->visit(call.arguments()[0]);
        writer->stringBuilder().append(".get_"_s, property, '(');
        if (vector && call.arguments().size() > 1) {
            writer->stringBuilder().append("min("_s);
            writer->visit(call.arguments()[0]);
            writer->stringBuilder().append(".get_num_mip_levels() - 1, uint("_s);
            writer->visit(call.arguments()[1]);
            writer->stringBuilder().append(')');
            writer->stringBuilder().append(')');
        }
        writer->stringBuilder().append(')');
    };

    if (!vector) {
        get("width"_s);
        return;
    }

    auto size = vector->size;
    ASSERT(size >= 2 && size <= 3);
    writer->stringBuilder().append("uint"_s, makeString(static_cast<int>(size)), '(');
    get("width"_s);
    writer->stringBuilder().append(", "_s);
    get("height"_s);
    if (size > 2) {
        writer->stringBuilder().append(", "_s);
        get("depth"_s);
    }
    writer->stringBuilder().append(')');
}

static void emitTextureGather(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    ASSERT(call.arguments().size() > 1);
    unsigned offset = 0;
    ASCIILiteral component;
    bool hasOffset = true;
    auto& firstArgument = call.arguments()[0];
    if (std::holds_alternative<Types::Primitive>(*firstArgument.inferredType())) {
        offset = 1;
        switch (firstArgument.constantValue()->integerValue()) {
        case 0:
            component = "x"_s;
            break;
        case 1:
            component = "y"_s;
            break;
        case 2:
            component = "z"_s;
            break;
        case 3:
            component = "w"_s;
            break;
        default:
            RELEASE_ASSERT_NOT_REACHED();
        }

        auto& textureType = std::get<Types::Texture>(*call.arguments()[1].inferredType());
        if (textureType.kind == Types::Texture::Kind::Texture2d || textureType.kind == Types::Texture::Kind::Texture2dArray) {
            auto& lastArgument = call.arguments().last();
            auto* vectorType = std::get_if<Types::Vector>(lastArgument.inferredType());
            if (!vectorType || !satisfies(vectorType->element, Constraints::Integer))
                hasOffset = false;
        }
    }
    writer->visit(call.arguments()[offset]);
    writer->stringBuilder().append(".gather("_s);
    auto arrayIndexOffset = arrayIndexOffsetForTexture(call, offset, offset + 2);
    for (unsigned i = offset + 1; i < call.arguments().size(); ++i) {
        if (i != offset + 1)
            writer->stringBuilder().append(", "_s);
        if (i == arrayIndexOffset)
            visitArrayIndexArgument(writer, call.arguments()[i]);
        else
            writer->visit(call.arguments()[i]);
    }
    if (!hasOffset)
        writer->stringBuilder().append(", int2(0)"_s);
    if (!component.isNull())
        writer->stringBuilder().append(", component::"_s, component);
    writer->stringBuilder().append(')');
}

static void emitTextureGatherCompare(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    ASSERT(call.arguments().size() > 1);
    writer->visit(call.arguments()[0]);
    writer->stringBuilder().append(".gather_compare"_s);
    visitArguments(writer, call, 1, arrayIndexOffsetForTexture(call, 0, 2));
}

static void emitTextureLoad(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    auto& texture = call.arguments()[0];
    auto* textureType = texture.inferredType();

    auto* primitive = std::get_if<Types::Primitive>(textureType);
    bool isExternalTexture = primitive && primitive->kind == Types::Primitive::TextureExternal;
    if (!isExternalTexture) {
        writer->visit(call.arguments()[0]);
        writer->stringBuilder().append(".read"_s);
        writer->stringBuilder().append('(');
        bool is1d = true;
        auto cast = "uint"_s;
        if (const auto* vector = std::get_if<Types::Vector>(call.arguments()[1].inferredType())) {
            is1d = false;
            switch (vector->size) {
            case 2:
                cast = "uint2"_s;
                break;
            case 3:
                cast = "uint3"_s;
                break;
            default:
                RELEASE_ASSERT_NOT_REACHED();
            }
        }
        bool first = true;
        auto argumentCount = call.arguments().size();
        for (unsigned i = 1; i < argumentCount; ++i) {
            if (first) {
                writer->stringBuilder().append(cast, '(');
                writer->visit(call.arguments()[i]);
                writer->stringBuilder().append(')');
            } else if (is1d && i == argumentCount - 1) {
                // From the MSL spec for texture1d::read:
                // > Since mipmaps are not supported for 1D textures, lod must be 0.
                continue;
            } else {
                writer->stringBuilder().append(", "_s);
                writer->visit(call.arguments()[i]);
            }
            first = false;
        }
        writer->stringBuilder().append(')');
        return;
    }

    auto& coordinates = call.arguments()[1];
    writer->stringBuilder().append("({\n"_s);
    {
        IndentationScope scope(writer->indent());
        {
            writer->stringBuilder().append(writer->indent(), "auto __coords = uint2(("_s);
            writer->visit(texture);
            writer->stringBuilder().append(".UVRemapMatrix * float3(float2("_s);
            writer->visit(coordinates);
            writer->stringBuilder().append("), 1)).xy);\n"_s);
        }
        {
            writer->stringBuilder().append(writer->indent(), "auto __y = float("_s);
            writer->visit(texture);
            writer->stringBuilder().append(".FirstPlane.read(__coords).r);\n"_s);
        }
        {
            writer->stringBuilder().append(writer->indent(), "auto __xAdjustment = "_s);
            writer->visit(texture);
            writer->stringBuilder().append(writer->indent(), ".SecondPlane.get_width(0) / static_cast<float>("_s);
            writer->visit(texture);
            writer->stringBuilder().append(writer->indent(), ".FirstPlane.get_width(0));"_s);

            writer->stringBuilder().append(writer->indent(), "auto __yAdjustment = "_s);
            writer->visit(texture);
            writer->stringBuilder().append(writer->indent(), ".SecondPlane.get_height(0) / static_cast<float>("_s);
            writer->visit(texture);
            writer->stringBuilder().append(writer->indent(), ".FirstPlane.get_height(0));"_s);

            // The frame's alpha comes from the second plane's alpha channel, and its blue channel says
            // whether plane 0 is premultiplied already, for the reasons given above
            // __wgslTextureSampleBaseClampToEdge.
            writer->stringBuilder().append(writer->indent(), "auto __second = "_s);
            writer->visit(texture);
            writer->stringBuilder().append(".SecondPlane.read(uint2(uint(__coords.x * __xAdjustment), uint(__coords.y * __yAdjustment)));\n"_s);
        }
        writer->stringBuilder().append(writer->indent(), "auto __ycbcr = float3(__y, float2(__second.rg));\n"_s);
        {
            writer->stringBuilder().append(writer->indent(), "float3 const __rgb = "_s);
            writer->visit(texture);
            writer->stringBuilder().append(".ColorSpaceConversionMatrix * float4(__ycbcr, 1);\n"_s);
            writer->stringBuilder().append(writer->indent());
            writer->visit(texture);
            writer->stringBuilder().append(".to_destination_color_space(__rgb, __second.a, __second.b);\n"_s);
        }
    }
    writer->stringBuilder().append(writer->indent(), "})"_s);
}

static void emitTextureSample(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    ASSERT(call.arguments().size() > 1);
    writer->visit(call.arguments()[0]);
    writer->stringBuilder().append(".sample"_s);
    visitArguments(writer, call, 1, arrayIndexOffsetForTexture(call, 0, 2));
}

static void emitTextureSampleCompare(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    ASSERT(call.arguments().size() > 1);
    writer->visit(call.arguments()[0]);
    writer->stringBuilder().append(".sample_compare"_s);
    visitArguments(writer, call, 1, arrayIndexOffsetForTexture(call, 0, 2));
}

// textureSampleCompareLevel always samples mip level 0, whereas textureSampleCompare derives the
// level from screen-space derivatives and is therefore only available in a fragment shader. Metal
// spells that difference as an explicit level(0) lod option, which sits after the depth reference
// and before the optional offset.
static void emitTextureSampleCompareLevel(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    auto& arguments = call.arguments();
    ASSERT(arguments.size() > 1);
    auto arrayIndexOffset = arrayIndexOffsetForTexture(call, 0, 2);
    unsigned depthReferenceOffset = arrayIndexOffset == noArrayIndexArgument ? 3 : 4;
    ASSERT(arguments.size() > depthReferenceOffset);

    writer->visit(arguments[0]);
    writer->stringBuilder().append(".sample_compare("_s);
    for (unsigned i = 1; i <= depthReferenceOffset; ++i) {
        if (i != 1)
            writer->stringBuilder().append(", "_s);
        if (i == arrayIndexOffset)
            visitArrayIndexArgument(writer, arguments[i]);
        else
            writer->visit(arguments[i]);
    }
    writer->stringBuilder().append(", level(0)"_s);
    for (unsigned i = depthReferenceOffset + 1; i < arguments.size(); ++i) {
        writer->stringBuilder().append(", "_s);
        writer->visit(arguments[i]);
    }
    writer->stringBuilder().append(')');
}

static void emitTextureSampleGrad(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{

    ASSERT(call.arguments().size() > 1);
    auto& texture = call.arguments()[0];
    auto& textureType = std::get<Types::Texture>(*texture.inferredType());

    unsigned gradientIndex;
    ASCIILiteral gradientFunction;
    switch (textureType.kind) {
    case Types::Texture::Kind::Texture1d:
    case Types::Texture::Kind::Texture2d:
    case Types::Texture::Kind::TextureMultisampled2d:
        gradientIndex = 3;
        gradientFunction = "gradient2d"_s;
        break;

    case Types::Texture::Kind::Texture3d:
        gradientIndex = 3;
        gradientFunction = "gradient3d"_s;
        break;

    case Types::Texture::Kind::TextureCube:
        gradientIndex = 3;
        gradientFunction = "gradientcube"_s;
        break;

    case Types::Texture::Kind::Texture2dArray:
        gradientIndex = 4;
        gradientFunction = "gradient2d"_s;
        break;

    case Types::Texture::Kind::TextureCubeArray:
        gradientIndex = 4;
        gradientFunction = "gradientcube"_s;
        break;
    }
    writer->visit(texture);
    writer->stringBuilder().append(".sample("_s);
    for (unsigned i = 1; i < gradientIndex; ++i) {
        if (i != 1)
            writer->stringBuilder().append(", "_s);
        if (i == 3)
            visitArrayIndexArgument(writer, call.arguments()[i]);
        else
            writer->visit(call.arguments()[i]);
    }
    writer->stringBuilder().append(", "_s, gradientFunction, '(');
    writer->visit(call.arguments()[gradientIndex]);
    writer->stringBuilder().append(", "_s);
    writer->visit(call.arguments()[gradientIndex + 1]);
    writer->stringBuilder().append(')');
    for (unsigned i = gradientIndex + 2; i < call.arguments().size(); ++i) {
        writer->stringBuilder().append(", "_s);
        writer->visit(call.arguments()[i]);
    }
    writer->stringBuilder().append(')');
}

static void emitTextureSampleLevel(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    bool isArray = false;
    bool is1d = false;
    auto& texture = call.arguments()[0];
    if (auto* textureType = std::get_if<Types::Texture>(texture.inferredType())) {
        switch (textureType->kind) {
        case Types::Texture::Kind::Texture2dArray:
        case Types::Texture::Kind::TextureCubeArray:
            isArray = true;
            break;
        case Types::Texture::Kind::Texture1d:
            is1d = true;
            break;
        case Types::Texture::Kind::Texture2d:
        case Types::Texture::Kind::Texture3d:
        case Types::Texture::Kind::TextureCube:
        case Types::Texture::Kind::TextureMultisampled2d:
            break;
        }
    } else if (auto* textureStorageType = std::get_if<Types::TextureStorage>(texture.inferredType())) {
        switch (textureStorageType->kind) {
        case Types::TextureStorage::Kind::TextureStorage2dArray:
            isArray = true;
            break;
        case Types::TextureStorage::Kind::TextureStorage1d:
            is1d = true;
            break;
        case Types::TextureStorage::Kind::TextureStorage2d:
        case Types::TextureStorage::Kind::TextureStorage3d:
            break;
        }
    } else {
        auto& textureDepthType = std::get<Types::TextureDepth>(*texture.inferredType());
        switch (textureDepthType.kind) {
        case Types::TextureDepth::Kind::TextureDepth2dArray:
        case Types::TextureDepth::Kind::TextureDepthCubeArray:
            isArray = true;
            break;
        case Types::TextureDepth::Kind::TextureDepth2d:
        case Types::TextureDepth::Kind::TextureDepthCube:
        case Types::TextureDepth::Kind::TextureDepthMultisampled2d:
            break;
        }
    }

    unsigned levelIndex = isArray ? 4 : 3;
    writer->visit(texture);
    writer->stringBuilder().append(".sample("_s);
    for (unsigned i = 1; i < levelIndex; ++i) {
        if (i != 1)
            writer->stringBuilder().append(',');
        if (i == 3)
            visitArrayIndexArgument(writer, call.arguments()[i]);
        else
            writer->visit(call.arguments()[i]);
    }
    if (!is1d) {
        writer->stringBuilder().append(", level("_s);
        writer->visit(call.arguments()[levelIndex]);
        writer->stringBuilder().append(')');
    }
    for (unsigned i = levelIndex + 1; i < call.arguments().size(); ++i) {
        writer->stringBuilder().append(',');
        writer->visit(call.arguments()[i]);
    }
    writer->stringBuilder().append(')');
}

// Emits the __wgslTextureSampleBiasWithOffset overload for this texture and returns whether there is
// one; WGSL only allows an offset on the 2d, 2d-array and 3d overloads.
static bool emitTextureSampleBiasWithOffsetHelper(FunctionDefinitionWriter* writer, Types::Texture::Kind kind)
{
    auto& helperGenerator = writer->helperGenerator();
    switch (kind) {
    case Types::Texture::Kind::Texture2d:
        if (!std::exchange(helperGenerator.didEmitTextureSampleBiasWithOffset2d, true))
            helperGenerator.emitTextureSampleBiasWithOffset2d();
        return true;
    case Types::Texture::Kind::Texture2dArray:
        if (!std::exchange(helperGenerator.didEmitTextureSampleBiasWithOffset2dArray, true))
            helperGenerator.emitTextureSampleBiasWithOffset2dArray();
        return true;
    case Types::Texture::Kind::Texture3d:
        if (!std::exchange(helperGenerator.didEmitTextureSampleBiasWithOffset3d, true))
            helperGenerator.emitTextureSampleBiasWithOffset3d();
        return true;
    case Types::Texture::Kind::Texture1d:
    case Types::Texture::Kind::TextureCube:
    case Types::Texture::Kind::TextureCubeArray:
    case Types::Texture::Kind::TextureMultisampled2d:
        return false;
    }
}

static void emitTextureSampleBias(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    auto& texture = call.arguments()[0];
    auto& textureType = std::get<Types::Texture>(*texture.inferredType());
    bool isArray = false;
    switch (textureType.kind) {
    case Types::Texture::Kind::Texture2dArray:
    case Types::Texture::Kind::TextureCubeArray:
        isArray = true;
        break;
    case Types::Texture::Kind::Texture1d:
    case Types::Texture::Kind::Texture2d:
    case Types::Texture::Kind::Texture3d:
    case Types::Texture::Kind::TextureCube:
    case Types::Texture::Kind::TextureMultisampled2d:
        break;
    }

    unsigned biasIndex = isArray ? 4 : 3;

    // Passed as template parameters because sample() needs a compile-time constant offset, which is
    // what keeps a hardware fast path available. WGSL requires the offset to be a const-expression.
    OptionalConstantValue offset;
    if (call.arguments().size() > biasIndex + 1)
        offset = call.arguments()[biasIndex + 1].constantValue();
    bool useHelper = offset && offset->isVector() && emitTextureSampleBiasWithOffsetHelper(writer, textureType.kind);

    if (useHelper) {
        writer->stringBuilder().append("__wgslTextureSampleBiasWithOffset<"_s);
        for (unsigned i = 0; i < offset->upperBound(); ++i) {
            if (i)
                writer->stringBuilder().append(", "_s);
            writer->stringBuilder().append((*offset)[i].integerValue());
        }
        writer->stringBuilder().append(">("_s);
        writer->visit(texture);
        writer->stringBuilder().append(", "_s);
    } else {
        writer->visit(texture);
        writer->stringBuilder().append(".sample("_s);
    }

    // The sampler, the coordinates and the array index are spelled the same either way.
    for (unsigned i = 1; i < biasIndex; ++i) {
        if (i != 1)
            writer->stringBuilder().append(", "_s);
        if (i == 3)
            visitArrayIndexArgument(writer, call.arguments()[i]);
        else
            writer->visit(call.arguments()[i]);
    }

    writer->stringBuilder().append(useHelper ? ", clamp("_s : ", bias(clamp("_s);
    writer->visit(call.arguments()[biasIndex]);
    // https://www.w3.org/TR/WGSL/#texturesamplebias : the bias must be between -16.0 and 15.99.
    // Metal applies the bias as given, so the clamp has to be spelled out here.
    writer->stringBuilder().append(useHelper ? ", -16.0f, 15.99f)"_s : ", -16.0f, 15.99f))"_s);

    // The helper already has the offset as a template parameter.
    if (!useHelper) {
        for (unsigned i = biasIndex + 1; i < call.arguments().size(); ++i) {
            writer->stringBuilder().append(", "_s);
            writer->visit(call.arguments()[i]);
        }
    }
    writer->stringBuilder().append(')');
}

static void emitTextureNumLayers(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    writer->visit(call.arguments()[0]);
    writer->stringBuilder().append(".get_array_size()"_s);
}

static void emitTextureNumLevels(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    writer->visit(call.arguments()[0]);
    writer->stringBuilder().append(".get_num_mip_levels()"_s);
}

static void emitTextureNumSamples(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    writer->visit(call.arguments()[0]);
    writer->stringBuilder().append(".get_num_samples()"_s);
}

static void emitTextureStore(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    auto cast = "uint"_s;
    if (const auto* vector = std::get_if<Types::Vector>(call.arguments()[1].inferredType())) {
        switch (vector->size) {
        case 2:
            cast = "uint2"_s;
            break;
        case 3:
            cast = "uint3"_s;
            break;
        default:
            RELEASE_ASSERT_NOT_REACHED();
        }
    }

    AST::Expression& texture = call.arguments()[0];
    AST::Expression& coords = call.arguments()[1];
    AST::Expression* arrayIndex = nullptr;
    AST::Expression* value = nullptr;
    if (call.arguments().size() == 3)
        value = &call.arguments()[2];
    else {
        arrayIndex = &call.arguments()[2];
        value = &call.arguments()[3];
    }

    writer->visit(texture);
    writer->stringBuilder().append(".write("_s);
    writer->visit(*value);
    writer->stringBuilder().append(", "_s, cast, '(');
    writer->visit(coords);
    writer->stringBuilder().append(')');
    if (arrayIndex) {
        writer->stringBuilder().append(", "_s);
        writer->visit(*arrayIndex);
    }
    writer->stringBuilder().append(')');

    auto& textureType = std::get<Types::TextureStorage>(*texture.inferredType());
    if (textureType.access == AccessMode::ReadWrite) {
        writer->stringBuilder().append(";\n"_s, writer->indent());
        writer->visit(texture);
        writer->stringBuilder().append(".fence()"_s);
    }
}

static void emitStorageBarrier(FunctionDefinitionWriter* writer, AST::CallExpression&)
{
    writer->stringBuilder().append("threadgroup_barrier(mem_flags::mem_device)"_s);
}

static void emitTextureBarrier(FunctionDefinitionWriter* writer, AST::CallExpression&)
{
    writer->stringBuilder().append("threadgroup_barrier(mem_flags::mem_texture)"_s);
}

static void emitWorkgroupBarrier(FunctionDefinitionWriter* writer, AST::CallExpression&)
{
    writer->stringBuilder().append("threadgroup_barrier(mem_flags::mem_threadgroup)"_s);
}

static void emitWorkgroupUniformLoad(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    writer->stringBuilder().append("__workgroup_uniform_load("_s);
    writer->visit(call.arguments()[0]);
    writer->stringBuilder().append(')');
}

static void emitSubgroupBallot(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    // WGSL's subgroupBallot returns a vec4<u32> bitmask (x: lanes 0-31, y: 32-63, ...).
    // Metal's simd_ballot returns a simd_vote; reinterpret its bits into the vec4 layout.
    writer->stringBuilder().append("uint4(as_type<uint2>((uint64_t)(simd_vote::vote_t)simd_ballot("_s);
    writer->visit(call.arguments()[0]);
    writer->stringBuilder().append(")), 0u, 0u)"_s);
}

static void emitQuadSwap(FunctionDefinitionWriter* writer, AST::CallExpression& call, unsigned mask)
{
    // WGSL's quadSwap* map to Metal's quad_shuffle_xor with a fixed mask.
    writer->stringBuilder().append("quad_shuffle_xor("_s);
    writer->visit(call.arguments()[0]);
    writer->stringBuilder().append(", "_s, mask, ')');
}

static void emitQuadSwapDiagonal(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    emitQuadSwap(writer, call, 3);
}

static void emitQuadSwapX(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    emitQuadSwap(writer, call, 1);
}

static void emitQuadSwapY(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    emitQuadSwap(writer, call, 2);
}

static void atomicFunction(ASCIILiteral name, FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    writer->stringBuilder().append(name, '(');
    bool first = true;
    for (auto& argument : call.arguments()) {
        if (!first)
            writer->stringBuilder().append(", "_s);
        first = false;
        writer->visit(argument);
    }
    writer->stringBuilder().append(", memory_order_relaxed)"_s);
}

static void emitAtomicLoad(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    if (writer->metalAppleGPUFamily() >= 9)
        writer->stringBuilder().append("({ volatile auto __wgslAtomicLoadResult = "_s);
    atomicFunction("atomic_load_explicit"_s, writer, call);
    if (writer->metalAppleGPUFamily() >= 9)
        writer->stringBuilder().append("; __wgslAtomicLoadResult; })"_s);
}

static void emitAtomicStore(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    atomicFunction("atomic_store_explicit"_s, writer, call);
}

static void emitAtomicAdd(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    atomicFunction("atomic_fetch_add_explicit"_s, writer, call);
}

static void emitAtomicSub(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    atomicFunction("atomic_fetch_sub_explicit"_s, writer, call);
}

static void emitAtomicMax(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    atomicFunction("atomic_fetch_max_explicit"_s, writer, call);
}

static void emitAtomicMin(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    atomicFunction("atomic_fetch_min_explicit"_s, writer, call);
}

static void emitAtomicAnd(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    atomicFunction("atomic_fetch_and_explicit"_s, writer, call);
}

static void emitAtomicOr(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    atomicFunction("atomic_fetch_or_explicit"_s, writer, call);
}

static void emitAtomicXor(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    atomicFunction("atomic_fetch_xor_explicit"_s, writer, call);
}

static void emitAtomicExchange(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    atomicFunction("atomic_exchange_explicit"_s, writer, call);
}

NODELETE [[noreturn]] static void emitArrayLength(FunctionDefinitionWriter*, AST::CallExpression&)
{
    RELEASE_ASSERT_NOT_REACHED();
}

static void emitDistance(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    auto* argumentType = call.arguments()[0].inferredType();
    if (std::holds_alternative<Types::Primitive>(*argumentType)) {
        writer->stringBuilder().append("abs("_s);
        writer->visit(call.arguments()[0]);
        writer->stringBuilder().append(" - "_s);
        writer->visit(call.arguments()[1]);
        writer->stringBuilder().append(')');
        return;
    }
    writer->visit(call.target());
    visitArguments(writer, call);
}

static void emitLength(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    auto* argumentType = call.arguments()[0].inferredType();
    if (!holds_alternative<Types::Vector>(*argumentType))
        writer->stringBuilder().append("abs"_s);
    else
        writer->stringBuilder().append("length"_s);
    visitArguments(writer, call);
}

static void emitDegrees(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    writer->stringBuilder().append("static_cast<"_s);
    writer->visit(call.inferredType());
    writer->stringBuilder().append(">("_s);
    writer->visit(call.arguments()[0]);
    writer->stringBuilder().append(" * "_s, String::number(180 / std::numbers::pi), ')');
}

static void emitDynamicOffset(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    auto* targetType = call.target().inferredType();
    auto& pointer = std::get<Types::Pointer>(*targetType);
    auto addressSpace = serializeAddressSpace(pointer.addressSpace);

    writer->stringBuilder().append("(*("_s);
    writer->visit(targetType);
    writer->stringBuilder().append(")((("_s, addressSpace, " uint8_t*)&("_s);
    writer->visit(call.arguments()[0]);
    writer->stringBuilder().append(")) + __DynamicOffsets["_s);
    writer->visit(call.arguments()[1]);
    writer->stringBuilder().append("]))"_s);
}

static void emitBitcast(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    writer->stringBuilder().append("as_type<"_s);
    writer->visit(call.target().inferredType());
    writer->stringBuilder().append(">("_s);
    writer->visit(call.arguments()[0]);
    writer->stringBuilder().append(')');
}

static void emitPack2x16Float(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    writer->stringBuilder().append("as_type<uint>(half2("_s);
    writer->visit(call.arguments()[0]);
    writer->stringBuilder().append("))"_s);
}

static void emitUnpack2x16Float(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    writer->stringBuilder().append("float2(as_type<half2>("_s);
    writer->visit(call.arguments()[0]);
    writer->stringBuilder().append("))"_s);
}

static void emitPack4xI8(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    writer->stringBuilder().append("as_type<uint>(char4("_s);
    writer->visit(call.arguments()[0]);
    writer->stringBuilder().append("))"_s);
}

static void emitPack4xI8Clamp(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    writer->stringBuilder().append("as_type<uint>(char4(clamp("_s);
    writer->visit(call.arguments()[0]);
    writer->stringBuilder().append(", -128, 127)))"_s);
}

static void emitUnpack4xI8(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    writer->stringBuilder().append("int4(as_type<char4>("_s);
    writer->visit(call.arguments()[0]);
    writer->stringBuilder().append("))"_s);
}

static void emitPack4xU8(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    writer->stringBuilder().append("as_type<uint>(uchar4("_s);
    writer->visit(call.arguments()[0]);
    writer->stringBuilder().append("))"_s);
}

static void emitPack4xU8Clamp(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    writer->stringBuilder().append("as_type<uint>(uchar4(min("_s);
    writer->visit(call.arguments()[0]);
    writer->stringBuilder().append(", 255)))"_s);
}

static void emitQuantizeToF16(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    auto& argument = call.arguments()[0];
    RefPtr<StringImpl> suffix = ""_si;
    if (auto* vectorType = std::get_if<Types::Vector>(argument.inferredType()))
        suffix = String::number(vectorType->size).releaseImpl();
    writer->stringBuilder().append("float"_s, suffix, "(half"_s, suffix, '(');
    writer->visit(argument);
    writer->stringBuilder().append("))"_s);
}

static void emitRadians(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    writer->stringBuilder().append("static_cast<"_s);
    writer->visit(call.inferredType());
    writer->stringBuilder().append(">("_s);
    writer->visit(call.arguments()[0]);
    writer->stringBuilder().append(" * "_s, String::number(std::numbers::pi / 180), ')');
}

static void emitUnpack4xU8(FunctionDefinitionWriter* writer, AST::CallExpression& call)
{
    writer->stringBuilder().append("uint4(as_type<uchar4>("_s);
    writer->visit(call.arguments()[0]);
    writer->stringBuilder().append("))"_s);
}

void FunctionDefinitionWriter::visit(const Type* type, AST::CallExpression& call)
{
    if (const auto* boundBV = m_shaderModule.bufferViewForBoundsSizeExpr(&call)) {
        if (auto it = m_activeBufferViewBounds.find(boundBV); it != m_activeBufferViewBounds.end()) {
            m_body.append(it->value, ".size"_s);
            return;
        }
    }

    if (auto* target = dynamicDowncast<AST::ElaboratedTypeExpression>(call.target())) {
        if (equal(target->base(), "bitcast"_s)) {
            emitBitcast(this, call);
            return;
        }
        if (call.isBufferViewCall()) {
            const auto& pointer = std::get<Types::Pointer>(*call.inferredType());
            auto addressSpace = serializeAddressSpace(pointer.addressSpace);
            ASCIILiteral constQualifier = pointer.accessMode == AccessMode::Read ? "const "_s : ""_s;
            m_body.append("reinterpret_cast<"_s, constQualifier, addressSpace, " __wgsl_may_alias<"_s);
            visit(pointer.element, true);
            m_body.append(">*>(reinterpret_cast<"_s, constQualifier, addressSpace, " uint8_t*>("_s);
            visit(call.arguments()[0]);
            m_body.append(") + ("_s);
            if (auto it = m_activeBufferViewBounds.find(&call); it != m_activeBufferViewBounds.end())
                m_body.append(it->value, ".offset"_s);
            else
                visit(call.arguments().last());
            m_body.append("))"_s);
            return;
        }
    }

    auto isArray = call.isConstructor() && std::holds_alternative<Types::Array>(*type);
    auto isStruct = call.isConstructor() && !isArray && std::holds_alternative<Types::Struct>(*call.target().inferredType());
    if (isArray || isStruct) {
        visit(type);
        m_body.append('(');
        const Type* arrayElementType = nullptr;
        if (isArray)
            arrayElementType = std::get<Types::Array>(*type).element;

        m_body.append("{\n"_s);
        {
            IndentationScope scope(m_indent);
            for (auto& argument : call.arguments()) {
                m_body.append(m_indent);
                if (isStruct)
                    visit(argument);
                else
                    visit(arrayElementType, argument);
                m_body.append(",\n"_s);
            }
        }
        m_body.append(m_indent, "})"_s);
        return;
    }

    if (auto* target = dynamicDowncast<AST::IdentifierExpression>(call.target())) {
        static constexpr SortedArrayMap builtins { WTF::toArray<std::pair<ComparableASCIILiteral, void(*)(FunctionDefinitionWriter*, AST::CallExpression&)>>({
            { "__dynamicOffset"_s, emitDynamicOffset },
            { "arrayLength"_s, emitArrayLength },
            { "atomicAdd"_s, emitAtomicAdd },
            { "atomicAnd"_s, emitAtomicAnd },
            { "atomicExchange"_s, emitAtomicExchange },
            { "atomicLoad"_s, emitAtomicLoad },
            { "atomicMax"_s, emitAtomicMax },
            { "atomicMin"_s, emitAtomicMin },
            { "atomicOr"_s, emitAtomicOr },
            { "atomicStore"_s, emitAtomicStore },
            { "atomicSub"_s, emitAtomicSub },
            { "atomicXor"_s, emitAtomicXor },
            { "degrees"_s, emitDegrees },
            { "distance"_s, emitDistance },
            { "length"_s, emitLength },
            { "pack2x16float"_s, emitPack2x16Float },
            { "pack4xI8"_s, emitPack4xI8 },
            { "pack4xI8Clamp"_s, emitPack4xI8Clamp },
            { "pack4xU8"_s, emitPack4xU8 },
            { "pack4xU8Clamp"_s, emitPack4xU8Clamp },
            { "quadSwapDiagonal"_s, emitQuadSwapDiagonal },
            { "quadSwapX"_s, emitQuadSwapX },
            { "quadSwapY"_s, emitQuadSwapY },
            { "quantizeToF16"_s, emitQuantizeToF16 },
            { "radians"_s, emitRadians },
            { "storageBarrier"_s, emitStorageBarrier },
            { "subgroupBallot"_s, emitSubgroupBallot },
            { "textureBarrier"_s, emitTextureBarrier },
            { "textureDimensions"_s, emitTextureDimensions },
            { "textureGather"_s, emitTextureGather },
            { "textureGatherCompare"_s, emitTextureGatherCompare },
            { "textureLoad"_s, emitTextureLoad },
            { "textureNumLayers"_s, emitTextureNumLayers },
            { "textureNumLevels"_s, emitTextureNumLevels },
            { "textureNumSamples"_s, emitTextureNumSamples },
            { "textureSample"_s, emitTextureSample },
            { "textureSampleBias"_s, emitTextureSampleBias },
            { "textureSampleCompare"_s, emitTextureSampleCompare },
            { "textureSampleCompareLevel"_s, emitTextureSampleCompareLevel },
            { "textureSampleGrad"_s, emitTextureSampleGrad },
            { "textureSampleLevel"_s, emitTextureSampleLevel },
            { "textureStore"_s, emitTextureStore },
            { "unpack2x16float"_s, emitUnpack2x16Float },
            { "unpack4xI8"_s, emitUnpack4xI8 },
            { "unpack4xU8"_s, emitUnpack4xU8 },
            { "workgroupBarrier"_s, emitWorkgroupBarrier },
            { "workgroupUniformLoad"_s, emitWorkgroupUniformLoad },
        }) };
        const auto& targetName = target->identifier().id();
        if (auto mappedBuiltin = builtins.get(targetName)) {
            mappedBuiltin(this, call);
            return;
        }

#define EMIT_HELPER(name) \
    [](HelperGenerator& helperGenerator, AST::CallExpression&) { \
        if (!std::exchange(helperGenerator.didEmit##name, true)) \
            helperGenerator.emit##name(); \
        return "__wgsl"#name##_s;\
    }

#define NOOP_HELPER(name) \
    [](HelperGenerator&, AST::CallExpression&) { return #name##_s; }

        static constexpr SortedArrayMap mappedNames { WTF::toArray<std::pair<ComparableASCIILiteral, ASCIILiteral(*)(HelperGenerator&, AST::CallExpression&)>>({
            { "acos"_s, EMIT_HELPER(Acos) },
            { "acosh"_s, EMIT_HELPER(Acosh) },
            { "asin"_s, EMIT_HELPER(Asin) },
            { "atanh"_s, EMIT_HELPER(Atanh) },
            { "atomicCompareExchangeWeak"_s, NOOP_HELPER(__wgslAtomicCompareExchangeWeak) },
            { "countLeadingZeros"_s, NOOP_HELPER(clz) },
            { "countOneBits"_s, NOOP_HELPER(popcount) },
            { "countTrailingZeros"_s, NOOP_HELPER(ctz) },
            { "dot"_s, NOOP_HELPER(__wgslDot) },
            { "dot4I8Packed"_s, NOOP_HELPER(__wgslDot4I8Packed) },
            { "dot4U8Packed"_s, NOOP_HELPER(__wgslDot4U8Packed) },
            { "dpdx"_s, NOOP_HELPER(dfdx) },
            { "dpdxCoarse"_s, NOOP_HELPER(dfdx) },
            { "dpdxFine"_s, NOOP_HELPER(dfdx) },
            { "dpdy"_s, NOOP_HELPER(dfdy) },
            { "dpdyCoarse"_s, NOOP_HELPER(dfdy) },
            { "dpdyFine"_s, NOOP_HELPER(dfdy) },
            { "extractBits"_s, NOOP_HELPER(__wgslExtractBits) },
            { "faceForward"_s, NOOP_HELPER(faceforward) },
            { "firstLeadingBit"_s, NOOP_HELPER(__wgslFirstLeadingBit) },
            { "firstTrailingBit"_s, NOOP_HELPER(__wgslFirstTrailingBit) },
            { "frexp"_s, NOOP_HELPER(__wgslFrexp) },
            { "fwidthCoarse"_s, NOOP_HELPER(fwidth) },
            { "fwidthFine"_s, NOOP_HELPER(fwidth) },
            { "insertBits"_s, NOOP_HELPER(__wgslInsertBits) },
            { "inverseSqrt"_s, EMIT_HELPER(InverseSqrt) },
            { "log"_s, EMIT_HELPER(Log) },
            { "log2"_s, EMIT_HELPER(Log2) },
            { "modf"_s, NOOP_HELPER(__wgslModf) },
            { "pack2x16snorm"_s, EMIT_HELPER(PackFloatToSnorm2x16) },
            { "pack2x16unorm"_s, EMIT_HELPER(PackFloatToUnorm2x16) },
            { "pack4x8snorm"_s, EMIT_HELPER(PackFloatToSnorm4x8) },
            { "pack4x8unorm"_s, EMIT_HELPER(PackFloatToUnorm4x8) },
            { "quadBroadcast"_s, NOOP_HELPER(quad_broadcast) },
            { "reverseBits"_s, NOOP_HELPER(reverse_bits) },
            { "round"_s, NOOP_HELPER(rint) },
            { "sign"_s, NOOP_HELPER(__wgslSign) },
            { "sqrt"_s, EMIT_HELPER(Sqrt) },
            { "subgroupAdd"_s, NOOP_HELPER(simd_sum) },
            { "subgroupAll"_s, NOOP_HELPER(simd_all) },
            { "subgroupAnd"_s, NOOP_HELPER(simd_and) },
            { "subgroupAny"_s, NOOP_HELPER(simd_any) },
            { "subgroupBroadcast"_s, NOOP_HELPER(simd_broadcast) },
            { "subgroupBroadcastFirst"_s, NOOP_HELPER(simd_broadcast_first) },
            { "subgroupElect"_s, NOOP_HELPER(simd_is_first) },
            { "subgroupExclusiveAdd"_s, NOOP_HELPER(simd_prefix_exclusive_sum) },
            { "subgroupExclusiveMul"_s, NOOP_HELPER(simd_prefix_exclusive_product) },
            { "subgroupInclusiveAdd"_s, NOOP_HELPER(simd_prefix_inclusive_sum) },
            { "subgroupInclusiveMul"_s, NOOP_HELPER(simd_prefix_inclusive_product) },
            { "subgroupMax"_s, NOOP_HELPER(simd_max) },
            { "subgroupMin"_s, NOOP_HELPER(simd_min) },
            { "subgroupMul"_s, NOOP_HELPER(simd_product) },
            { "subgroupOr"_s, NOOP_HELPER(simd_or) },
            { "subgroupShuffle"_s, NOOP_HELPER(simd_shuffle) },
            { "subgroupShuffleDown"_s, NOOP_HELPER(simd_shuffle_down) },
            { "subgroupShuffleUp"_s, NOOP_HELPER(simd_shuffle_up) },
            { "subgroupShuffleXor"_s, NOOP_HELPER(simd_shuffle_xor) },
            { "subgroupXor"_s, NOOP_HELPER(simd_xor) },
            { "textureSampleBaseClampToEdge"_s, [](HelperGenerator& helperGenerator, AST::CallExpression& call) {
                auto& texture = call.arguments()[0];
                if (std::holds_alternative<Types::Texture>(*texture.inferredType())) {
                    if (!std::exchange(helperGenerator.didEmitTextureSampleBaseClampToEdge, true))
                        helperGenerator.emitTextureSampleBaseClampToEdge();
                } else {
                    if (!std::exchange(helperGenerator.didEmitTextureExternalSampleBaseClampToEdge, true))
                        helperGenerator.emitTextureExternalSampleBaseClampToEdge();
                }
                return "__wgslTextureSampleBaseClampToEdge"_s;
            } },
            { "unpack2x16snorm"_s, NOOP_HELPER(unpack_snorm2x16_to_float) },
            { "unpack2x16unorm"_s, NOOP_HELPER(unpack_unorm2x16_to_float) },
            { "unpack4x8snorm"_s, NOOP_HELPER(unpack_snorm4x8_to_float) },
            { "unpack4x8unorm"_s, NOOP_HELPER(unpack_unorm4x8_to_float) },
        }) };
#undef EMIT_HELPER
#undef NOOP_HELPER

        if (call.isConstructor()) {
            if (call.isFloatToIntConversion()) {
                m_body.append("__wgslFtoi<"_s);
                visit(type);
                m_body.append(">"_s);
            } else
                visit(type);
        } else if (auto mappedName = mappedNames.get(targetName))
            m_body.append(mappedName(m_helperGenerator, call));
        else {
            if (!call.arguments().isEmpty()) {
                if (equal(targetName, "__pack"_s))
                    usePackingHelper(PackingHelper::Pack, call.arguments()[0].inferredType());
                else if (equal(targetName, "__unpack"_s))
                    usePackingHelper(PackingHelper::Unpack, call.arguments()[0].inferredType());
            }
            if (const auto* bindings = m_shaderModule.boundBufferViewsForCall(&call); bindings && !bindings->isEmpty()) {
                unsigned maxArgIndex = 0;
                for (const auto& binding : *bindings)
                    maxArgIndex = std::max(maxArgIndex, binding.argumentIndex);
                Vector<const AST::CallExpression*> newlyBound;
                Vector<RefPtr<StringImpl>> boundArgNames(maxArgIndex + 1);
                m_body.append("({ "_s);
                for (unsigned i = 0; i <= maxArgIndex && i < call.arguments().size(); ++i) {
                    const ShaderModule::BufferViewBoundsBinding* argBinding = nullptr;
                    for (const auto& binding : *bindings) {
                        if (binding.argumentIndex == i) {
                            argBinding = &binding;
                            break;
                        }
                    }
                    if (argBinding) {
                        if (!m_activeBufferViewBounds.contains(argBinding->bufferViewCall)) {
                            RefPtr<StringImpl> bvName = makeString("__wgslBV"_s, m_bufferViewBindingCounter++).releaseImpl();
                            m_body.append("__wgsl_bv_bounds "_s, bvName, " = "_s);
                            visit(*argBinding->boundsExpr);
                            m_body.append("; "_s);
                            m_activeBufferViewBounds.add(argBinding->bufferViewCall, bvName);
                            newlyBound.append(argBinding->bufferViewCall);
                        }
                    } else if (i < maxArgIndex) {
                        RefPtr<StringImpl> argName = makeString("__wgslArg"_s, m_bufferViewBindingCounter++).releaseImpl();
                        m_body.append("auto "_s, argName, " = "_s);
                        visit(call.arguments()[i]);
                        m_body.append("; "_s);
                        borrow(boundArgNames)[i] = WTF::move(argName);
                    }
                }
                m_body.append(targetName, '(');
                for (unsigned i = 0; i < call.arguments().size(); ++i) {
                    if (i)
                        m_body.append(", "_s);
                    if (i < boundArgNames.size() && !isEmpty(boundArgNames[i]))
                        m_body.append(borrow(boundArgNames)[i]);
                    else
                        visit(call.arguments()[i]);
                }
                m_body.append("); })"_s);
                for (const auto* bv : borrow(newlyBound))
                    m_activeBufferViewBounds.remove(bv);
                return;
            }
            m_body.append(targetName);
        }
        visitArguments(this, call);
        return;
    }

    if (call.isFloatToIntConversion()) {
        m_body.append("__wgslFtoi<"_s);
        visit(type);
        m_body.append(">"_s);
    } else
        visit(type);
    visitArguments(this, call);
}

void FunctionDefinitionWriter::visit(AST::UnaryExpression& unary)
{
    // `-x` on a signed integer must wrap rather than be assumed not to overflow.
    if (unary.operation() == AST::UnaryOperation::Negate && isSignedIntegerArithmeticType(unary.inferredType())) {
        if (!std::exchange(m_helperGenerator.didEmitNegateInt, true))
            m_helperGenerator.emitNegateInt();
        m_body.append("__wgslNegateInt("_s);
        visit(unary.expression());
        m_body.append(')');
        return;
    }

    if (unary.operation() == AST::UnaryOperation::AddressOf && m_shaderModule.usesBufferView()) {
        if (auto* ptr = unary.inferredType() ? std::get_if<Types::Pointer>(unary.inferredType()) : nullptr; ptr && isBufferViewAddressSpace(ptr->addressSpace) && !std::holds_alternative<Types::Atomic>(*ptr->element)) {
            m_body.append("reinterpret_cast<"_s);
            visit(unary.inferredType());
            m_body.append(">(&("_s);
            visit(unary.expression());
            m_body.append("))"_s);
            return;
        }
    }

    m_body.append('(');
    switch (unary.operation()) {
    case AST::UnaryOperation::Complement:
        m_body.append('~');
        break;
    case AST::UnaryOperation::Negate:
        m_body.append('-');
        break;
    case AST::UnaryOperation::Not:
        m_body.append('!');
        break;
    case AST::UnaryOperation::AddressOf:
        m_body.append('&');
        break;
    case AST::UnaryOperation::Dereference:
        m_body.append('*');
        break;
    }
    visit(unary.expression());
    m_body.append(')');
}

template<typename EmitLhs, typename EmitRhs>
void FunctionDefinitionWriter::serializeBinaryOperation(const Type* lhsType, EmitLhs&& emitLhs, AST::BinaryOperation operation, const Type* rhsType, EmitRhs&& emitRhs)
{
    bool isDiv = operation == AST::BinaryOperation::Divide;
    bool isMod = !isDiv && operation == AST::BinaryOperation::Modulo;

    if (isDiv || isMod) {
        auto* rightType = rhsType;
        if (auto* reference = std::get_if<Types::Reference>(rightType))
            rightType = reference->element;
        if (auto* vectorType = std::get_if<Types::Vector>(rightType))
            rightType = vectorType->element;

        ASCIILiteral helperFunction;
        if (satisfies(rightType, Constraints::Integer)) {
            if (isDiv)
                helperFunction = "__wgslDiv"_s;
            else
                helperFunction = "__wgslMod"_s;
        } else if (isMod)
            helperFunction = "fmod"_s;

        if (!helperFunction.isNull()) {
            m_body.append(helperFunction, '(');
            emitLhs();
            m_body.append(", "_s);
            emitRhs();
            m_body.append(')');
            return;
        }
    }

    // `+`, `-` and `*` on signed integers must wrap rather than be assumed not
    // to overflow. Both operands are checked because WGSL only declares these
    // operators over matching element types, so a matrix operand (whose element
    // type is always floating point) never reaches the helpers.
    if (isSignedIntegerArithmeticType(lhsType) && isSignedIntegerArithmeticType(rhsType)) {
        ASCIILiteral helperFunction;
        switch (operation) {
        case AST::BinaryOperation::Add:
            if (!std::exchange(m_helperGenerator.didEmitAddInt, true))
                m_helperGenerator.emitAddInt();
            helperFunction = "__wgslAddInt"_s;
            break;
        case AST::BinaryOperation::Subtract:
            if (!std::exchange(m_helperGenerator.didEmitSubInt, true))
                m_helperGenerator.emitSubInt();
            helperFunction = "__wgslSubInt"_s;
            break;
        case AST::BinaryOperation::Multiply:
            if (!std::exchange(m_helperGenerator.didEmitMulInt, true))
                m_helperGenerator.emitMulInt();
            helperFunction = "__wgslMulInt"_s;
            break;
        default:
            break;
        }

        if (!helperFunction.isNull()) {
            m_body.append(helperFunction, '(');
            emitLhs();
            m_body.append(", "_s);
            emitRhs();
            m_body.append(')');
            return;
        }
    }

    m_body.append('(');
    emitLhs();
    switch (operation) {
    case AST::BinaryOperation::Add:
        m_body.append(" + "_s);
        break;
    case AST::BinaryOperation::Subtract:
        m_body.append(" - "_s);
        break;
    case AST::BinaryOperation::Multiply:
        m_body.append(" * "_s);
        break;
    case AST::BinaryOperation::Divide:
        m_body.append(" / "_s);
        break;
    case AST::BinaryOperation::Modulo:
        m_body.append(" % "_s);
        break;
    case AST::BinaryOperation::And:
        m_body.append(" & "_s);
        break;
    case AST::BinaryOperation::Or:
        m_body.append(" | "_s);
        break;
    case AST::BinaryOperation::Xor:
        m_body.append(" ^ "_s);
        break;

    case AST::BinaryOperation::LeftShift:
        m_body.append(" << "_s);
        break;
    case AST::BinaryOperation::RightShift:
        m_body.append(" >> "_s);
        break;

    case AST::BinaryOperation::Equal:
        m_body.append(" == "_s);
        break;
    case AST::BinaryOperation::NotEqual:
        m_body.append(" != "_s);
        break;
    case AST::BinaryOperation::GreaterThan:
        m_body.append(" > "_s);
        break;
    case AST::BinaryOperation::GreaterEqual:
        m_body.append(" >= "_s);
        break;
    case AST::BinaryOperation::LessThan:
        m_body.append(" < "_s);
        break;
    case AST::BinaryOperation::LessEqual:
        m_body.append(" <= "_s);
        break;

    case AST::BinaryOperation::ShortCircuitAnd:
        m_body.append(" && "_s);
        break;
    case AST::BinaryOperation::ShortCircuitOr:
        m_body.append(" || "_s);
        break;
    }
    emitRhs();
    m_body.append(')');
}

void FunctionDefinitionWriter::serializeBinaryExpression(AST::Expression& lhs, AST::BinaryOperation operation, AST::Expression& rhs)
{
    serializeBinaryOperation(
        lhs.inferredType(),
        [&] {
            visit(lhs);
        },
        operation,
        rhs.inferredType(),
        [&] {
            visit(rhs);
        });
}

void FunctionDefinitionWriter::visit(AST::BinaryExpression& binary)
{
    serializeBinaryExpression(binary.leftExpression(), binary.operation(), binary.rightExpression());
}

void FunctionDefinitionWriter::visit(AST::PointerDereferenceExpression& pointerDereference)
{
    m_body.append("(*"_s);
    visit(pointerDereference.target());
    m_body.append(')');
}

static ASCIILiteral swizzleComponentName(unsigned index)
{
    switch (index) {
    case 0:
        return "x"_s;
    case 1:
        return "y"_s;
    case 2:
        return "z"_s;
    case 3:
        return "w"_s;
    default:
        RELEASE_ASSERT_NOT_REACHED();
    }
}

static AST::Expression* unwrapSwizzleBase(AST::Expression& expr, bool unwrapUnpackCall)
{
    AST::Expression* current = &expr;
    while (true) {
        if (auto* identity = dynamicDowncast<AST::IdentityExpression>(*current)) {
            current = &identity->expression();
            continue;
        }
        if (unwrapUnpackCall) {
            if (auto* call = dynamicDowncast<AST::CallExpression>(*current)) {
                if (auto* target = dynamicDowncast<AST::IdentifierExpression>(call->target()); target && target->identifier() == "__unpack"_s) {
                    current = &call->arguments()[0];
                    continue;
                }
            }
        }
        break;
    }
    return current;
}

static AST::Expression* resolveVectorSwizzle(AST::Expression& expr, Vector<unsigned, 4>& outComponents, bool unwrapUnpackCall = false)
{
    AST::Expression* current = unwrapSwizzleBase(expr, unwrapUnpackCall);
    auto* fieldAccess = dynamicDowncast<AST::FieldAccessExpression>(*current);
    if (!fieldAccess)
        return nullptr;

    auto* baseType = fieldAccess->base().inferredType();
    if (!baseType)
        return nullptr;
    if (auto* ref = std::get_if<Types::Reference>(baseType))
        baseType = ref->element;
    else if (auto* ptr = std::get_if<Types::Pointer>(baseType))
        baseType = ptr->element;
    if (!std::holds_alternative<Types::Vector>(*baseType))
        return nullptr;

    Vector<unsigned, 4> currentSwizzle;
    for (unsigned i = 0; i < length(fieldAccess->fieldName().id()); ++i) {
        auto idx = AST::vectorSwizzleComponentIndex(codeUnitAt(fieldAccess->fieldName().id(), i));
        if (!idx)
            return nullptr;
        currentSwizzle.append(*idx);
    }

    Vector<unsigned, 4> parentComponents;
    if (auto* root = resolveVectorSwizzle(fieldAccess->base(), parentComponents, unwrapUnpackCall)) {
        outComponents.clear();
        for (auto idx : currentSwizzle)
            outComponents.append(borrow(parentComponents)[idx]);
        return root;
    }

    outComponents = WTF::move(currentSwizzle);
    return unwrapSwizzleBase(fieldAccess->base(), unwrapUnpackCall);
}

void FunctionDefinitionWriter::visit(AST::IndexAccessExpression& access)
{
    Vector<unsigned, 4> swizzleComponents;
    if (auto* swizzleRoot = resolveVectorSwizzle(access.base(), swizzleComponents, true)) {
        auto* rootType = swizzleRoot->inferredType();
        bool isPointer = rootType && std::holds_alternative<Types::Pointer>(*rootType);
        if (isPointer)
            m_body.append("(*("_s);
        visit(*swizzleRoot);
        if (isPointer)
            m_body.append("))"_s);
        m_body.append("[array<unsigned, "_s, swizzleComponents.size(), ">{ "_s);
        for (size_t i = 0; i < swizzleComponents.size(); ++i) {
            if (i)
                m_body.append(", "_s);
            m_body.append(borrow(swizzleComponents)[i], "u"_s);
        }
        m_body.append(" }["_s);
        visit(access.index());
        m_body.append("]]"_s);
        return;
    }

    auto* baseType = access.base().inferredType();
    bool isPointer = std::holds_alternative<Types::Pointer>(*baseType);

    bool isPackedMatrix = false;
    bool needsAliasRef = false;
    {
        const Type* elementType = nullptr;
        auto isBufferViewExpr = [](AST::Expression& expr) {
            AST::Expression* cur = &expr;
            while (true) {
                if (auto* id = dynamicDowncast<AST::IdentityExpression>(*cur)) {
                    cur = &id->expression();
                    continue;
                }
                if (auto* unary = dynamicDowncast<AST::UnaryExpression>(*cur)) {
                    cur = &unary->expression();
                    continue;
                }
                if (auto* deref = dynamicDowncast<AST::PointerDereferenceExpression>(*cur)) {
                    cur = &deref->target();
                    continue;
                }
                if (auto* field = dynamicDowncast<AST::FieldAccessExpression>(*cur)) {
                    cur = &field->base();
                    continue;
                }
                if (auto* index = dynamicDowncast<AST::IndexAccessExpression>(*cur)) {
                    cur = &index->base();
                    continue;
                }
                break;
            }
            if (auto* call = dynamicDowncast<AST::CallExpression>(*cur))
                return call->isBufferViewCall();
            if (auto* ptr = std::get_if<Types::Pointer>(cur->inferredType()))
                return ptr->addressSpace == AddressSpace::Workgroup && ptr->element->containsRuntimeArray();
            return false;
        };
        bool fromBufferView = m_shaderModule.usesBufferView() && isBufferViewExpr(access.base());
        bool isPackedWorkgroup = m_shaderModule.usesBufferView() || fromBufferView;
        if (auto* ref = std::get_if<Types::Reference>(baseType)) {
            if (ref->addressSpace == AddressSpace::Storage || ref->addressSpace == AddressSpace::Uniform || ref->addressSpace == AddressSpace::Immediate || (ref->addressSpace == AddressSpace::Workgroup && isPackedWorkgroup && ref->element->isHostShareable()))
                elementType = ref->element;
        } else if (auto* ptr = std::get_if<Types::Pointer>(baseType)) {
            if (ptr->addressSpace == AddressSpace::Storage || ptr->addressSpace == AddressSpace::Uniform || ptr->addressSpace == AddressSpace::Immediate || (ptr->addressSpace == AddressSpace::Workgroup && isPackedWorkgroup && ptr->element->isHostShareable()))
                elementType = ptr->element;
        }
        if (elementType) {
            if (auto* matrix = std::get_if<Types::Matrix>(elementType))
                isPackedMatrix = matrix->rows == 3;
        }
        const Type* rawBaseElement = baseType;
        if (auto* ref = std::get_if<Types::Reference>(baseType))
            rawBaseElement = ref->element;
        else if (auto* ptr = std::get_if<Types::Pointer>(baseType))
            rawBaseElement = ptr->element;
        if (m_shaderModule.usesBufferView() && rawBaseElement && std::holds_alternative<Types::Array>(*rawBaseElement)) {
            if (auto* accessRef = access.inferredType() ? std::get_if<Types::Reference>(access.inferredType()) : nullptr) {
                if (isBufferViewAddressSpace(accessRef->addressSpace) && !std::holds_alternative<Types::Atomic>(*accessRef->element))
                    needsAliasRef = true;
            }
        }
    }

    const auto* bvBinding = m_shaderModule.boundBufferViewForIndexAccess(&access);
    bool emitBoundScope = bvBinding && !m_activeBufferViewBounds.contains(bvBinding->bufferViewCall);
    if (emitBoundScope) {
        RefPtr<StringImpl> bvName = makeString("__wgslBV"_s, m_bufferViewBindingCounter++).releaseImpl();
        m_body.append("(*({ __wgsl_bv_bounds "_s, bvName, " = "_s);
        visit(*bvBinding->boundsExpr);
        m_body.append("; &("_s);
        m_activeBufferViewBounds.add(bvBinding->bufferViewCall, bvName);
    }

    if (needsAliasRef)
        m_body.append("__wgslAliasRef("_s);
    if (isPointer)
        m_body.append("(*("_s);
    visit(access.base());
    if (isPointer)
        m_body.append("))"_s);
    if (isPackedMatrix)
        m_body.append(".columns"_s);
    m_body.append('[');
    visit(access.index());
    m_body.append(']');
    if (needsAliasRef)
        m_body.append(')');

    if (emitBoundScope) {
        m_activeBufferViewBounds.remove(bvBinding->bufferViewCall);
        m_body.append("); }))"_s);
    }
}

void FunctionDefinitionWriter::visit(AST::IdentifierExpression& identifier)
{
    auto it = m_constantValues.find(identifier.identifier());
    if (it != m_constantValues.end()) [[unlikely]] {
        m_body.append('(');
        serializeConstant(identifier.inferredType(), it->value);
        m_body.append(')');
        return;
    }
    m_body.append(identifier.identifier());
}

void FunctionDefinitionWriter::visit(AST::FieldAccessExpression& access)
{
    Vector<unsigned, 4> swizzleComponents;
    if (auto* swizzleRoot = resolveVectorSwizzle(access, swizzleComponents, false)) {
        visit(*swizzleRoot);
        auto* baseType = swizzleRoot->inferredType();
        if (baseType && std::holds_alternative<Types::Pointer>(*baseType))
            m_body.append("->"_s);
        else
            m_body.append('.');
        for (auto comp : swizzleComponents)
            m_body.append(swizzleComponentName(comp));
        return;
    }

    visit(access.base());
    auto* baseType = access.base().inferredType();
    if (baseType && std::holds_alternative<Types::Pointer>(*baseType))
        m_body.append("->"_s);
    else
        m_body.append('.');
    m_body.append(access.fieldName());
}

void FunctionDefinitionWriter::visit(AST::BoolLiteral& literal)
{
    m_body.append(literal.value() ? "true"_s : "false"_s);
}

// Writes a signed integer that MSL types as int whenever the value fits in int.
// MSL follows the C++ integer literal rules: a minus sign is a unary operator and
// not part of the literal, and a decimal literal has the first of int, long and
// long long that can represent its value. -2147483648 is therefore the negation
// of the long 2147483648, which is a long. AbstractInt values outside the int
// range, such as large constant array indices, stay long so they keep their value.
static void serializeSignedInteger(StringBuilder& builder, int64_t value)
{
    if (value == std::numeric_limits<int32_t>::min()) {
        builder.append("(-2147483647 - 1)"_s);
        return;
    }
    builder.append(value);
}

void FunctionDefinitionWriter::visit(AST::AbstractIntegerLiteral& literal)
{
    auto& primitiveType = std::get<Types::Primitive>(*literal.inferredType());
    if (primitiveType.kind == Types::Primitive::U32) {
        m_body.append(literal.value(), 'u');
        return;
    }
    serializeSignedInteger(m_body, literal.value());
}

void FunctionDefinitionWriter::visit(AST::Signed32Literal& literal)
{
    serializeSignedInteger(m_body, literal.value());
}

void FunctionDefinitionWriter::visit(AST::Unsigned32Literal& literal)
{
    m_body.append(literal.value(), 'u');
}

void FunctionDefinitionWriter::visit(AST::AbstractFloatLiteral& literal)
{
    NumberToStringBuffer buffer;
    m_body.append(WTF::numberToStringWithTrailingPoint(literal.value(), buffer));
}

void FunctionDefinitionWriter::visit(AST::Float32Literal& literal)
{
    NumberToStringBuffer buffer;
    m_body.append(WTF::numberToStringWithTrailingPoint(literal.value(), buffer));
}

void FunctionDefinitionWriter::visit(AST::Float16Literal& literal)
{
    NumberToStringBuffer buffer;
    m_body.append(WTF::numberToStringWithTrailingPoint(literal.value(), buffer));
}

void FunctionDefinitionWriter::visit(AST::Statement& statement)
{
    AST::Visitor::visit(statement);
}

static bool typeHasPadding(const Type* type)
{
    if (!type)
        return false;
    if (auto* structType = std::get_if<Types::Struct>(type)) {
        auto& structDecl = structType->structure;
        AST::Structure& layoutStruct = structDecl.original() ? *structDecl.original() : structDecl;
        unsigned expectedOffset = 0;
        for (auto& member : layoutStruct.members()) {
            const Type* memberType = member.type().inferredType();
            if (member.offset() != expectedOffset || typeHasPadding(memberType))
                return true;
            expectedOffset = member.offset() + memberType->size();
        }
        return expectedOffset != layoutStruct.size();
    }
    if (auto* arrayType = std::get_if<Types::Array>(type)) {
        if (!arrayType->isCreationFixed())
            return false;
        if (arrayType->stride() != arrayType->element->size())
            return true;
        return typeHasPadding(arrayType->element);
    }
    if (auto* matrixType = std::get_if<Types::Matrix>(type))
        return matrixType->rows == 3;
    return false;
}

static bool isPackedVec3ElementTarget(AST::Expression& lhs, const Type* elementType)
{
    auto* vecType = std::get_if<Types::Vector>(elementType);
    if (!vecType || vecType->size != 3)
        return false;
    AST::Expression* current = &lhs;
    while (auto* id = dynamicDowncast<AST::IdentityExpression>(*current))
        current = &id->expression();
    auto* indexExpr = dynamicDowncast<AST::IndexAccessExpression>(*current);
    if (!indexExpr)
        return false;
    const Type* baseType = indexExpr->base().inferredType();
    if (auto* ref = std::get_if<Types::Reference>(baseType))
        baseType = ref->element;
    else if (auto* ptr = std::get_if<Types::Pointer>(baseType))
        baseType = ptr->element;
    return baseType && (std::holds_alternative<Types::Array>(*baseType) || std::holds_alternative<Types::Matrix>(*baseType));
}

static void emitPaddingSafeAssign(StringBuilder& body, StringImpl* dstPath, StringImpl* srcPath, const Type* type, unsigned depth = 0, bool isPackedVec3Element = false)
{
    if (auto* structType = std::get_if<Types::Struct>(type)) {
        AST::Structure& layoutStruct = structType->structure.original() ? *structType->structure.original() : structType->structure;
        for (auto& member : layoutStruct.members()) {
            RefPtr<StringImpl> memberName = member.name().id();
            emitPaddingSafeAssign(body, makeString(dstPath, '.', memberName).releaseImpl(), makeString(srcPath, '.', memberName).releaseImpl(), member.type().inferredType(), depth + 1, false);
        }
        return;
    }
    if (auto* matrixType = std::get_if<Types::Matrix>(type); matrixType && matrixType->rows == 3) {
        for (unsigned col = 0; col < matrixType->columns; ++col) {
            body.append(dstPath, ".columns["_s, col, "].x = "_s, srcPath, ".columns["_s, col, "].x; "_s);
            body.append(dstPath, ".columns["_s, col, "].y = "_s, srcPath, ".columns["_s, col, "].y; "_s);
            body.append(dstPath, ".columns["_s, col, "].z = "_s, srcPath, ".columns["_s, col, "].z; "_s);
        }
        return;
    }
    if (auto* arrayType = std::get_if<Types::Array>(type); arrayType && arrayType->isCreationFixed() && typeHasPadding(type)) {
        unsigned count = std::get<unsigned>(arrayType->size);
        RefPtr<StringImpl> idxVar = makeString("__padIdx"_s, depth).releaseImpl();
        bool elemIsPackedVec3 = false;
        if (auto* vecType = std::get_if<Types::Vector>(arrayType->element))
            elemIsPackedVec3 = vecType->size == 3;
        body.append("for (unsigned "_s, idxVar, " = 0u; "_s, idxVar, " < "_s, count, "u; ++"_s, idxVar, ") { "_s);
        emitPaddingSafeAssign(body, makeString(dstPath, '[', idxVar, ']').releaseImpl(), makeString(srcPath, '[', idxVar, ']').releaseImpl(), arrayType->element, depth + 1, elemIsPackedVec3);
        body.append(" } "_s);
        return;
    }
    if (isPackedVec3Element) {
        body.append(dstPath, ".x = "_s, srcPath, ".x; "_s);
        body.append(dstPath, ".y = "_s, srcPath, ".y; "_s);
        body.append(dstPath, ".z = "_s, srcPath, ".z; "_s);
        return;
    }
    body.append(dstPath, " = "_s, srcPath, "; "_s);
}

void FunctionDefinitionWriter::visit(AST::AssignmentStatement& assignment)
{
    Vector<unsigned, 4> swizzleComponents;
    if (auto* swizzleRoot = resolveVectorSwizzle(assignment.lhs(), swizzleComponents, true); swizzleRoot && swizzleComponents.size() > 1) {
        const auto* lhsElementType = assignment.lhs().inferredType();
        if (auto* reference = std::get_if<Types::Reference>(lhsElementType))
            lhsElementType = reference->element;
        auto* rootType = swizzleRoot->inferredType();
        bool isPointer = rootType && std::holds_alternative<Types::Pointer>(*rootType);

        m_body.append(isPointer ? "{ auto __wgslSwizzleTarget = ("_s : "{ auto __wgslSwizzleTarget = &("_s);
        visit(*swizzleRoot);
        m_body.append("); "_s);
        visit(lhsElementType);
        m_body.append(" __wgslSwizzleRhs = "_s);
        visit(lhsElementType, assignment.rhs());
        for (size_t i = 0; i < swizzleComponents.size(); ++i)
            m_body.append("; (*__wgslSwizzleTarget)."_s, swizzleComponentName(swizzleComponents[i]), " = __wgslSwizzleRhs["_s, i, "]"_s);
        m_body.append("; }"_s);
        return;
    }

    const auto* assignmentType = assignment.lhs().inferredType();
    if (assignmentType) {
        const auto& reference = std::get<Types::Reference>(*assignmentType);
        bool packedVec3Target = isPackedVec3ElementTarget(assignment.lhs(), reference.element);
        if (m_shaderModule.usesBufferView() && (reference.addressSpace == AddressSpace::Storage || reference.addressSpace == AddressSpace::Workgroup) && (typeHasPadding(reference.element) || packedVec3Target)) {
            m_body.append("{ auto __wgslAssignDst = &("_s);
            visit(assignment.lhs());
            m_body.append("); auto __wgslAssignSrc = ("_s);
            visit(reference.element, assignment.rhs());
            m_body.append("); "_s);
            emitPaddingSafeAssign(m_body, "(*__wgslAssignDst)"_si, "__wgslAssignSrc"_si, reference.element, 0, packedVec3Target);
            m_body.append("}"_s);
            return;
        }
    }

    visit(assignment.lhs());
    m_body.append(" = "_s);
    if (!assignmentType) {
        visit(assignment.rhs());
        return;
    }

    const auto& reference = std::get<Types::Reference>(*assignmentType);
    visit(reference.element, assignment.rhs());
}

void FunctionDefinitionWriter::visit(AST::CallStatement& statement)
{
    visit(statement.call().inferredType(), statement.call());
}

void FunctionDefinitionWriter::visit(AST::CompoundAssignmentStatement& statement)
{
    Vector<unsigned, 4> swizzleComponents;
    AST::Expression* rawLhs = &statement.leftExpression();
    while (auto* id = dynamicDowncast<AST::IdentityExpression>(*rawLhs))
        rawLhs = &id->expression();
    auto* directFieldAccess = dynamicDowncast<AST::FieldAccessExpression>(*rawLhs);
    if (auto* swizzleRoot = resolveVectorSwizzle(statement.leftExpression(), swizzleComponents, true); swizzleRoot && (swizzleComponents.size() > 1 || !directFieldAccess || &directFieldAccess->base() != swizzleRoot)) {
        const auto* leftElementType = statement.leftExpression().inferredType();
        if (auto* reference = std::get_if<Types::Reference>(leftElementType))
            leftElementType = reference->element;
        const auto* rhsType = statement.rightExpression().inferredType();
        if (auto* rhsRef = std::get_if<Types::Reference>(rhsType))
            rhsType = rhsRef->element;
        auto* rootType = swizzleRoot->inferredType();
        bool isPointer = rootType && std::holds_alternative<Types::Pointer>(*rootType);

        m_body.append(isPointer ? "{ auto __wgslSwizzleTarget = ("_s : "{ auto __wgslSwizzleTarget = &("_s);
        visit(*swizzleRoot);
        m_body.append("); "_s);
        visit(leftElementType);
        m_body.append(" __wgslSwizzleLhs = "_s);
        if (swizzleComponents.size() == 1)
            m_body.append("(*__wgslSwizzleTarget)."_s, swizzleComponentName(swizzleComponents[0]));
        else {
            visit(leftElementType);
            m_body.append('(');
            for (size_t i = 0; i < swizzleComponents.size(); ++i) {
                if (i)
                    m_body.append(", "_s);
                m_body.append("(*__wgslSwizzleTarget)."_s, swizzleComponentName(swizzleComponents[i]));
            }
            m_body.append(')');
        }
        m_body.append("; "_s);
        visit(rhsType);
        m_body.append(" __wgslSwizzleRhs = "_s);
        visit(rhsType, statement.rightExpression());
        m_body.append("; "_s);
        visit(leftElementType);
        m_body.append(" __wgslSwizzleRes = "_s);
        serializeBinaryOperation(
            leftElementType,
            [&] {
                m_body.append("__wgslSwizzleLhs"_s);
            },
            statement.operation(),
            rhsType,
            [&] {
                m_body.append("__wgslSwizzleRhs"_s);
            });
        if (swizzleComponents.size() == 1)
            m_body.append("; (*__wgslSwizzleTarget)."_s, swizzleComponentName(swizzleComponents[0]), " = __wgslSwizzleRes"_s);
        else {
            for (size_t i = 0; i < swizzleComponents.size(); ++i)
                m_body.append("; (*__wgslSwizzleTarget)."_s, swizzleComponentName(swizzleComponents[i]), " = __wgslSwizzleRes["_s, i, "]"_s);
        }
        m_body.append("; }"_s);
        return;
    }

    bool serialized = false;
    bool needsPack = false;
    auto* leftExpression = &statement.leftExpression();
    if (auto* identity = dynamicDowncast<AST::IdentityExpression>(*leftExpression))
        leftExpression = &identity->expression();
    if (auto* call = dynamicDowncast<AST::CallExpression>(*leftExpression)) {
        auto& target = call->target();
        if (auto* identifier = dynamicDowncast<AST::IdentifierExpression>(target)) {
            if (equal(identifier->identifier(), "__unpack"_s)) {
                serialized = true;
                auto& rawExpr = call->arguments()[0];
                visit(rawExpr);
                auto* rawType = rawExpr.inferredType();
                if (auto* ref = std::get_if<Types::Reference>(rawType))
                    rawType = ref->element;
                if (auto* matrix = std::get_if<Types::Matrix>(rawType))
                    needsPack = matrix->rows == 3;
            }
        }
    }
    if (!serialized)
        visit(statement.leftExpression());

    m_body.append(" = "_s);
    if (needsPack)
        m_body.append("__pack("_s);
    serializeBinaryExpression(statement.leftExpression(), statement.operation(), statement.rightExpression());
    if (needsPack)
        m_body.append(')');
}

void FunctionDefinitionWriter::visit(AST::CompoundStatement& statement)
{
    m_body.append("{\n"_s);
    {
        IndentationScope scope(m_indent);
        writeLoopForwardProgressDeclarationIfNeeded();
        visitStatements(statement.statements());
    }
    m_body.append(m_indent, '}');
}

void FunctionDefinitionWriter::visitStatements(AST::Statement::List& statements)
{
    for (auto& statement : statements) {
        m_body.append(m_indent);
        checkErrorAndVisit(statement);
        switch (statement.kind()) {
        case AST::NodeKind::AssignmentStatement:
        case AST::NodeKind::BreakStatement:
        case AST::NodeKind::CallStatement:
        case AST::NodeKind::CompoundAssignmentStatement:
        case AST::NodeKind::ContinueStatement:
        case AST::NodeKind::DecrementIncrementStatement:
        case AST::NodeKind::DiscardStatement:
        case AST::NodeKind::PhonyAssignmentStatement:
        case AST::NodeKind::ReturnStatement:
        case AST::NodeKind::VariableStatement:
            m_body.append(';');
            break;
        default:
            break;
        }
        m_body.append('\n');
    }
}

void FunctionDefinitionWriter::visit(AST::DecrementIncrementStatement& statement)
{
    // `x++` / `x--` on a signed integer must wrap, for the same reason `x + 1`
    // and `x - 1` must. Performing the arithmetic in the unsigned domain carries
    // no overflow assumption, and the compound assignment form keeps the
    // reference evaluated exactly once, as WGSL requires.
    bool wraps = isSignedIntegerArithmeticType(statement.expression().inferredType());

    visit(statement.expression());
    switch (statement.operation()) {
    case AST::DecrementIncrementStatement::Operation::Increment:
        m_body.append(wraps ? " += 1u"_s : "++"_s);
        break;
    case AST::DecrementIncrementStatement::Operation::Decrement:
        m_body.append(wraps ? " -= 1u"_s : "--"_s);
        break;
    }
}

void FunctionDefinitionWriter::visit(AST::DiscardStatement&)
{
#if CPU(X86_64)
    m_body.append("__asm volatile(\"\"); discard_fragment()"_s);
#else
    m_body.append("discard_fragment();"_s);
#endif
}

void FunctionDefinitionWriter::visit(AST::IfStatement& statement)
{
    m_body.append("if ("_s);
    visit(statement.test());
    m_body.append(") "_s);
    visit(statement.trueBody());
    if (statement.maybeFalseBody()) {
        m_body.append(" else "_s);
        visit(*statement.maybeFalseBody());
    }
}

void FunctionDefinitionWriter::visit(AST::PhonyAssignmentStatement& statement)
{
    m_body.append("(void)("_s);
    visit(statement.rhs());
    m_body.append(')');
}

static std::optional<std::pair<RefPtr<StringImpl>, RefPtr<StringImpl>>> returnIdentifierForFunction(WGSL::Builtin builtIn, AST::Function* function)
{
    if (!function || function->stage() != ShaderStage::Fragment)
        return std::nullopt;

    if (auto expression = function->maybeReturnType()) {
        if (auto* inferredType = expression->inferredType()) {
            auto& type = *inferredType;
            auto* returnStruct = std::get_if<WGSL::Types::Struct>(&type);
            if (!returnStruct)
                return std::nullopt;

            for (auto& member : returnStruct->structure.members()) {
                if (member.builtin() == builtIn)
                    return std::make_pair(returnStruct->structure.name().id(), member.name().id());
                for (auto& attribute : member.attributes()) {
                    auto* builtinAttribute = dynamicDowncast<AST::BuiltinAttribute>(attribute);
                    if (builtinAttribute && builtinAttribute->builtin() == builtIn)
                        return std::make_pair(returnStruct->structure.name().id(), member.name().id());
                }
            }
        }
    }

    return std::nullopt;
}

void FunctionDefinitionWriter::visit(AST::ReturnStatement& statement)
{
    if (m_deviceState.applySampleMask && m_currentFunction && m_currentFunction->stage() == ShaderStage::Fragment && !m_currentFunction->maybeReturnType()) {
        m_body.append("return __wgslSampleMaskFragmentOutput { __DynamicOffsets[2] }"_s);
        return;
    }

    auto fragDepthIdentifier = returnIdentifierForFunction(WGSL::Builtin::FragDepth, m_currentFunction);
    auto sampleMaskIdentifier = returnIdentifierForFunction(WGSL::Builtin::SampleMask, m_currentFunction);
    std::optional<String> injectedSampleMaskStructName;
    if (!sampleMaskIdentifier && m_deviceState.applySampleMask && m_currentFunction && m_currentFunction->stage() == ShaderStage::Fragment) {
        if (auto* expression = m_currentFunction->maybeReturnType()) {
            if (auto* inferredType = expression->inferredType()) {
                if (auto* returnStruct = std::get_if<WGSL::Types::Struct>(inferredType))
                    injectedSampleMaskStructName = returnStruct->structure.name().id();
            }
        }
    }

    if (fragDepthIdentifier)
        m_body.append(fragDepthIdentifier->first, " __wgslFragmentReturnResult = "_s);
    else if (sampleMaskIdentifier)
        m_body.append(sampleMaskIdentifier->first, " __wgslFragmentReturnResult = "_s);
    else if (injectedSampleMaskStructName)
        m_body.append(*injectedSampleMaskStructName, " __wgslFragmentReturnResult = "_s);
    else
        m_body.append("return"_s);
    if (statement.maybeExpression()) {
        m_body.append(' ');
        visit(*statement.maybeExpression());
    }

    if (fragDepthIdentifier)
        m_body.append(";\n__wgslFragmentReturnResult."_s, fragDepthIdentifier->second, " = clamp(__wgslFragmentReturnResult."_s, fragDepthIdentifier->second, ", as_type<float>(__DynamicOffsets[0]), as_type<float>(__DynamicOffsets[1]));\n"_s);
    if (sampleMaskIdentifier)
        m_body.append(";\n__wgslFragmentReturnResult."_s, sampleMaskIdentifier->second, " = (__wgslFragmentReturnResult."_s, sampleMaskIdentifier->second, " & __DynamicOffsets[2]);\n"_s);
    else if (injectedSampleMaskStructName)
        m_body.append(";\n__wgslFragmentReturnResult.__wgslSampleMask = __DynamicOffsets[2];\n"_s);
    if (fragDepthIdentifier || sampleMaskIdentifier || injectedSampleMaskStructName)
        m_body.append("return __wgslFragmentReturnResult"_s);
}

void FunctionDefinitionWriter::writeLoopForwardProgressDeclarationIfNeeded()
{
    if (!m_shouldDeclareForwardProgress)
        return;
    m_shouldDeclareForwardProgress = false;
    m_body.append(m_indent, "uint32_t __wgslEnsureForwardProgress = 0;\n"_s);
}

void FunctionDefinitionWriter::writeLoopForwardProgressCheck()
{
    // Break out of loops that run too long, which would hang the GPU.
    // Do not emit an empty inline asm statement here: MTLCompilerService crashes on it in
    // MTLHoistStaticAllocasPass when Metal shader validation is enabled (rdar://195535707).
    // Do not emit a volatile local variable here either: volatile allocas inside conditional
    // control flow after discard_fragment() miscompile on Apple Silicon and produce NaN/Inf
    // (rdar://187997601).
    m_body.append("if (++__wgslEnsureForwardProgress >= 1048576u) break;"_s);
}

void FunctionDefinitionWriter::visit(AST::ForStatement& statement)
{
    m_body.append("for ("_s);

    if (auto* initializer = statement.maybeInitializer())
        visit(*initializer);
    m_body.append(';');
    if (auto* test = statement.maybeTest()) {
        m_body.append(' ');
        visit(*test);
    }
    m_body.append(';');
    if (auto* update = statement.maybeUpdate()) {
        m_body.append(' ');
        visit(*update);
    }

    if (statement.isInternallyGenerated())
        m_body.append(')');
    else {
        m_body.append(") { "_s);
        writeLoopForwardProgressCheck();
        m_body.append(' ');
    }
    visit(statement.body());
    if (!statement.isInternallyGenerated())
        m_body.append('}');
}

void FunctionDefinitionWriter::visit(AST::LoopStatement& statement)
{
    m_body.append("while (true) { "_s);
    writeLoopForwardProgressCheck();
    m_body.append(" \n"_s);
    {
        if (statement.containsSwitch())
            m_body.append("bool __continuing = false;\n"_s, m_indent);
        auto& continuing = statement.continuing();
        SetForScope continuingScope(m_continuing, continuing.has_value() ? &*continuing : nullptr);

        IndentationScope scope(m_indent);
        visitStatements(statement.body());

        if (continuing.has_value()) {
            m_body.append(m_indent);
            visit(*continuing);
        }
    }
    m_body.append(m_indent, '}');
}

void FunctionDefinitionWriter::visit(AST::Continuing& continuing)
{
    // Do not emit the same continuing for continue statements within the continuing block
    SetForScope continuingScope(m_continuing, nullptr);

    m_body.append("{\n"_s);
    {
        IndentationScope scope(m_indent);
        visitStatements(continuing.body);

        if (auto* breakIf = continuing.breakIf) {
            m_body.append(m_indent, "if ("_s);
            visit(*breakIf);
            m_body.append(")\n"_s);

            IndentationScope scope(m_indent);
            m_body.append(m_indent, "break;\n"_s);
        }
    }
    m_body.append(m_indent, "}\n"_s);
}

void FunctionDefinitionWriter::visit(AST::WhileStatement& statement)
{
    m_body.append("while ("_s);
    visit(statement.test());
    m_body.append(") { "_s);
    writeLoopForwardProgressCheck();
    m_body.append(' ');
    visit(statement.body());
    m_body.append('}');
}

void FunctionDefinitionWriter::visit(AST::SwitchStatement& statement)
{
    const auto& visitClause = [&](AST::SwitchClause& clause, bool isDefault = false) {
        for (auto& selector : clause.selectors) {
            m_body.append('\n', m_indent, "case "_s);
            visit(selector);
            m_body.append(':');
        }
        if (isDefault)
            m_body.append('\n', m_indent, "default:"_s);
        // rdar://154262212: the opaque-scope workaround is only needed when
        // shader validation is enabled; emit it selectively based on DeviceState.
        if (shaderValidationEnabled())
            m_body.append("\n{ " DECLARE_OPAQUE_SCOPE "\n"_s);
        else
            m_body.append(' ');
        visit(clause.body);

        IndentationScope scope(m_indent);
        if (shaderValidationEnabled())
            m_body.append('\n', m_indent, "\n}\nbreak;"_s);
        else
            m_body.append('\n', m_indent, "break;"_s);
    };

    m_body.append("switch ("_s);
    visit(statement.value());
    m_body.append(") {"_s);
    for (auto& clause : statement.clauses())
        visitClause(clause);
    visitClause(statement.defaultClause(), true);
    m_body.append('\n', m_indent, '}');
    if (statement.isInsideLoop()) {
        m_body.append('\n', m_indent, "if (__continuing) {"_s);
        {
            auto scope = IndentationScope(m_indent);
            visit(*m_continuing);
        }
        m_body.append('\n', m_indent, '}');
    } else if (statement.isNestedInsideLoop()) {
        m_body.append('\n', m_indent, "if (__continuing) {"_s);
        {
            auto scope = IndentationScope(m_indent);
            m_body.append('\n', m_indent, "break;"_s);
        }
        m_body.append('\n', m_indent, '}');
    }
}

void FunctionDefinitionWriter::visit(AST::BreakStatement&)
{
    m_body.append("break"_s);
}

void FunctionDefinitionWriter::visit(AST::ContinueStatement& statement)
{
    if (statement.isFromSwitchToContinuing()) {
        m_body.append("__continuing = true;\n"_s);
        m_body.append(m_indent, "break"_s);
        return;
    }
    if (m_continuing) {
        visit(*m_continuing);
        m_body.append(m_indent);
    }
    m_body.append("continue"_s);
}

void FunctionDefinitionWriter::serializeConstant(const Type* type, ConstantValue value)
{
    using namespace Types;

    WTF::switchOn(*type,
        [&](const Primitive& primitive) {
            switch (primitive.kind) {
            case Primitive::AbstractInt:
                serializeSignedInteger(m_body, std::get<int64_t>(value));
                break;
            case Primitive::I32:
                serializeSignedInteger(m_body, std::get<int32_t>(value));
                break;
            case Primitive::U32:
                m_body.append(std::get<uint32_t>(value), 'u');
                break;
            case Primitive::AbstractFloat: {
                NumberToStringBuffer buffer;
                m_body.append(WTF::numberToStringWithTrailingPoint(std::get<double>(value), buffer));
                break;
            }
            case Primitive::F32: {
                NumberToStringBuffer buffer;
                m_body.append(WTF::numberToStringWithTrailingPoint(std::get<float>(value), buffer));
                break;
            }
            case Primitive::F16: {
                NumberToStringBuffer buffer;
                m_body.append(WTF::numberToStringWithTrailingPoint(std::get<half>(value), buffer), 'h');
                break;
            }
            case Primitive::Bool:
                m_body.append(std::get<bool>(value) ? "true"_s : "false"_s);
                break;
            case Primitive::Void:
            case Primitive::Sampler:
            case Primitive::SamplerComparison:
            case Primitive::TextureExternal:
            case Primitive::AccessMode:
            case Primitive::TexelFormat:
            case Primitive::AddressSpace:
                RELEASE_ASSERT_NOT_REACHED();
            }
        },
        [&](const Reference& reference) {
            return serializeConstant(reference.element, value);
        },
        [&](const Vector& vectorType) {
            auto& vector = std::get<ConstantVector>(value);
            visit(type);
            m_body.append('(');
            bool first = true;
            for (auto& element : vector.elements) {
                if (!first)
                    m_body.append(", "_s);
                first = false;
                serializeConstant(vectorType.element, element);
            }
            m_body.append(')');
        },
        [&](const Array& arrayType) {
            auto& array = std::get<ConstantArray>(value);
            visit(type);
            m_body.append('{');
            bool first = true;
            for (auto& element : array.elements) {
                if (!first)
                    m_body.append(", "_s);
                first = false;
                serializeConstant(arrayType.element, element);
            }
            m_body.append('}');
        },
        [&](const Matrix& matrixType) {
            auto& matrix = std::get<ConstantMatrix>(value);
            m_body.append("matrix<"_s);
            visit(matrixType.element);
            m_body.append(", "_s, matrixType.columns, ", "_s, matrixType.rows, ">("_s);
            bool first = true;
            for (auto& element : matrix.elements) {
                if (!first)
                    m_body.append(", "_s);
                first = false;
                serializeConstant(matrixType.element, element);
            }
            m_body.append(')');
        },
        [&](const Struct& structType) {
            auto& constantStruct = std::get<ConstantStruct>(value);
            m_body.append(structType.structure.name(), " { "_s);
            for (auto& member : structType.structure.members()) {
                m_body.append('.', member.name(), " = "_s);
                serializeConstant(structType.fields.get(member.originalName()), constantStruct.fields.get(member.originalName()));
                m_body.append(", "_s);
            }
            m_body.append(" }"_s);
        },
        [&](const PrimitiveStruct& primitiveStruct) {
            auto& constantStruct = std::get<ConstantStruct>(value);
            const auto& keys = Types::PrimitiveStruct::keys[primitiveStruct.kind];

            m_body.append(primitiveStruct.name, '<');
            bool first = true;
            for (auto& value : primitiveStruct.values) {
                if (!first)
                    m_body.append(", "_s);
                first = false;
                visit(value);
            }
            m_body.append("> {"_s);
            first = true;
            for (auto& entry : constantStruct.fields) {
                if (!first)
                    m_body.append(", "_s);
                first = false;
                m_body.append('.', entry.key, " = "_s);
                auto* key = keys.tryGet(entry.key);
                RELEASE_ASSERT(key);
                auto* type = primitiveStruct.values[*key];
                serializeConstant(type, entry.value);
            }
            m_body.append('}');
        },
        [&](const Pointer&) {
            RELEASE_ASSERT_NOT_REACHED();
        },
        [&](const Function&) {
            RELEASE_ASSERT_NOT_REACHED();
        },
        [&](const Texture&) {
            RELEASE_ASSERT_NOT_REACHED();
        },
        [&](const TextureStorage&) {
            RELEASE_ASSERT_NOT_REACHED();
        },
        [&](const TextureDepth&) {
            RELEASE_ASSERT_NOT_REACHED();
        },
        [&](const Atomic&) {
            RELEASE_ASSERT_NOT_REACHED();
        },
        [&](const Types::Buffer&) {
            RELEASE_ASSERT_NOT_REACHED();
        },
        [&](const TypeConstructor&) {
            RELEASE_ASSERT_NOT_REACHED();
        });
}

void emitMetalFunctions(StringBuilder& stringBuilder, ShaderModule& shaderModule, PrepareResult& prepareResult, const HashMap<RefPtr<StringImpl>, ConstantValue>& constantValues, DeviceState&& deviceState)
{
    FunctionDefinitionWriter functionDefinitionWriter(shaderModule, stringBuilder, prepareResult, constantValues, WTF::move(deviceState));
    functionDefinitionWriter.write();
}

#undef DECLARE_OPAQUE_SCOPE

} // namespace Metal
} // namespace WGSL
