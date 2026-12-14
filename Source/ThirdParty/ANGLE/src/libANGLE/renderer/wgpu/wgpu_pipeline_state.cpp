//
// Copyright 2024 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//

#include "libANGLE/renderer/wgpu/wgpu_pipeline_state.h"
#include "common/unsafe_buffers.h"

#include <limits>

#include "common/aligned_memory.h"
#include "common/hash_utils.h"
#include "common/span.h"
#include "libANGLE/Error.h"
#include "libANGLE/renderer/wgpu/ContextWgpu.h"

namespace rx
{
namespace webgpu
{
// Can pack the index format into 1 bit since it has 2 values and Undefined is not used.
static_assert(static_cast<uint32_t>(WGPUIndexFormat_Uint32) == 2U, "Max WGPUIndexFormat is not 2");
static_assert(static_cast<uint32_t>(WGPUIndexFormat_Undefined) == 0,
              "WGPUIndexFormat::Undefined unexpected value");
constexpr uint32_t PackIndexFormat(WGPUIndexFormat unpackedFormat)
{
    ASSERT(static_cast<uint32_t>(unpackedFormat) > 0);
    return static_cast<uint32_t>(unpackedFormat) - 1;
}

constexpr WGPUIndexFormat UnpackIndexFormat(uint32_t packedIndexFormat)
{
    return static_cast<WGPUIndexFormat>(packedIndexFormat + 1);
}

namespace
{
// GL ignores the blend factors of the GL_MIN and GL_MAX equations, but WebGPU requires them to be
// one for the min and max operations.
WGPUBlendComponent UnpackBlendComponent(uint32_t operation, uint32_t srcFactor, uint32_t dstFactor)
{
    WGPUBlendComponent component = WGPU_BLEND_COMPONENT_INIT;
    component.operation          = static_cast<WGPUBlendOperation>(operation);
    if (component.operation == WGPUBlendOperation_Min ||
        component.operation == WGPUBlendOperation_Max)
    {
        component.srcFactor = WGPUBlendFactor_One;
        component.dstFactor = WGPUBlendFactor_One;
    }
    else
    {
        component.srcFactor = static_cast<WGPUBlendFactor>(srcFactor);
        component.dstFactor = static_cast<WGPUBlendFactor>(dstFactor);
    }
    return component;
}
}  // namespace

// Can pack the front face into 1 bit since it has 2 values and Undefined is not used.
static_assert(static_cast<uint32_t>(WGPUFrontFace_CW) == 2U, "Max WGPUFrontFace is not 2");
static_assert(static_cast<uint32_t>(WGPUFrontFace_Undefined) == 0,
              "WGPUFrontFace_Undefined unexpected value");
constexpr uint32_t PackFrontFace(WGPUFrontFace unpackedFrontFace)
{
    ASSERT(static_cast<uint32_t>(unpackedFrontFace) > 0);
    return static_cast<uint32_t>(unpackedFrontFace) - 1;
}

constexpr WGPUFrontFace UnpackFrontFace(uint32_t packedFrontFace)
{
    return static_cast<WGPUFrontFace>(packedFrontFace + 1);
}

// Whether the format has alpha and is blendable without the optional features, which the backend
// doesn't request. https://gpuweb.github.io/gpuweb/#texture-format-caps
constexpr bool IsBlendableWithAlpha(WGPUTextureFormat format)
{
    switch (format)
    {
        case WGPUTextureFormat_RGBA8Unorm:
        case WGPUTextureFormat_RGBA8UnormSrgb:
        case WGPUTextureFormat_BGRA8Unorm:
        case WGPUTextureFormat_BGRA8UnormSrgb:
        case WGPUTextureFormat_RGB10A2Unorm:
        case WGPUTextureFormat_RGBA16Float:
            return true;
        default:
            return false;
    }
}

PackedVertexAttribute::PackedVertexAttribute()
{
    ANGLE_UNSAFE_TODO(memset(this, 0, sizeof(PackedVertexAttribute)));
}

// GraphicsPipelineDesc implementation.
RenderPipelineDesc::RenderPipelineDesc()
{
    ANGLE_UNSAFE_TODO(memset(this, 0, sizeof(RenderPipelineDesc)));

    mDepthStencilState.stencilReadMask =
        std::numeric_limits<decltype(mDepthStencilState.stencilReadMask)>::max();
    mDepthStencilState.stencilWriteMask =
        std::numeric_limits<decltype(mDepthStencilState.stencilWriteMask)>::max();
    mSampleCount  = 1;
    mCoverageMask = std::numeric_limits<decltype(mCoverageMask)>::max();
}

RenderPipelineDesc::~RenderPipelineDesc() = default;

RenderPipelineDesc::RenderPipelineDesc(const RenderPipelineDesc &other)
{
    *this = other;
}

RenderPipelineDesc &RenderPipelineDesc::operator=(const RenderPipelineDesc &other)
{
    ANGLE_UNSAFE_TODO(memcpy(this, &other, sizeof(*this)));
    return *this;
}

bool RenderPipelineDesc::setPrimitiveMode(gl::PrimitiveMode primitiveMode,
                                          gl::DrawElementsType indexTypeOrInvalid)
{
    bool changed = false;

    WGPUPrimitiveTopology topology = gl_wgpu::GetPrimitiveTopology(primitiveMode);
    if (mPrimitiveState.topology != static_cast<uint8_t>(topology))
    {
        SetBitField(mPrimitiveState.topology, topology);
        changed = true;
    }

    uint32_t indexFormat = webgpu::IsStripPrimitiveTopology(topology) &&
                                   indexTypeOrInvalid != gl::DrawElementsType::InvalidEnum
                               ? PackIndexFormat(gl_wgpu::GetIndexFormat(indexTypeOrInvalid))
                               : 0;
    if (mPrimitiveState.stripIndexFormat != static_cast<uint8_t>(indexFormat))
    {
        SetBitField(mPrimitiveState.stripIndexFormat, indexFormat);
        changed = true;
    }

    return changed;
}

bool RenderPipelineDesc::setBlendEnabled(size_t colorIndex, bool enabled)
{
    PackedColorTargetState &colorTarget = mColorTargetStates[colorIndex];
    if (colorTarget.blendEnabled == enabled)
    {
        return false;
    }

    SetBitField(colorTarget.blendEnabled, enabled);
    return true;
}

bool RenderPipelineDesc::setBlendFuncs(size_t colorIndex,
                                       WGPUBlendFactor srcRGB,
                                       WGPUBlendFactor dstRGB,
                                       WGPUBlendFactor srcAlpha,
                                       WGPUBlendFactor dstAlpha)
{
    bool changed                        = false;
    PackedColorTargetState &colorTarget = mColorTargetStates[colorIndex];

    if (colorTarget.colorBlendSrcFactor != static_cast<uint32_t>(srcRGB))
    {
        SetBitField(colorTarget.colorBlendSrcFactor, srcRGB);
        changed = true;
    }

    if (colorTarget.colorBlendDstFactor != static_cast<uint32_t>(dstRGB))
    {
        SetBitField(colorTarget.colorBlendDstFactor, dstRGB);
        changed = true;
    }

    if (colorTarget.alphaBlendSrcFactor != static_cast<uint32_t>(srcAlpha))
    {
        SetBitField(colorTarget.alphaBlendSrcFactor, srcAlpha);
        changed = true;
    }

    if (colorTarget.alphaBlendDstFactor != static_cast<uint32_t>(dstAlpha))
    {
        SetBitField(colorTarget.alphaBlendDstFactor, dstAlpha);
        changed = true;
    }

    return changed;
}

bool RenderPipelineDesc::setBlendEquations(size_t colorIndex,
                                           WGPUBlendOperation rgb,
                                           WGPUBlendOperation alpha)
{
    bool changed                        = false;
    PackedColorTargetState &colorTarget = mColorTargetStates[colorIndex];

    if (colorTarget.colorBlendOp != static_cast<uint32_t>(rgb))
    {
        SetBitField(colorTarget.colorBlendOp, rgb);
        changed = true;
    }

    if (colorTarget.alphaBlendOp != static_cast<uint32_t>(alpha))
    {
        SetBitField(colorTarget.alphaBlendOp, alpha);
        changed = true;
    }

    return changed;
}

void RenderPipelineDesc::setFrontFace(GLenum frontFace)
{
    SetBitField(mPrimitiveState.frontFace, PackFrontFace(gl_wgpu::GetFrontFace(frontFace)));
}

void RenderPipelineDesc::setCullMode(gl::CullFaceMode cullMode, bool cullFaceEnabled)
{
    SetBitField(mPrimitiveState.cullMode, gl_wgpu::GetCullMode(cullMode, cullFaceEnabled));
}

bool RenderPipelineDesc::setColorWriteMask(size_t colorIndex, bool r, bool g, bool b, bool a)
{
    PackedColorTargetState &colorTarget = mColorTargetStates[colorIndex];
    uint32_t newWriteMask = static_cast<uint32_t>(gl_wgpu::GetColorWriteMask(r, g, b, a));
    if (colorTarget.writeMask == newWriteMask)
    {
        return false;
    }

    SetBitField(colorTarget.writeMask, newWriteMask);
    return true;
}

bool RenderPipelineDesc::setVertexAttribute(size_t attribIndex, PackedVertexAttribute &newAttrib)
{
    PackedVertexAttribute &currentAttrib = mVertexAttributes[attribIndex];
    if (ANGLE_UNSAFE_TODO(memcmp(&currentAttrib, &newAttrib, sizeof(PackedVertexAttribute))) == 0)
    {
        return false;
    }

    ANGLE_UNSAFE_TODO(memcpy(&currentAttrib, &newAttrib, sizeof(PackedVertexAttribute)));
    return true;
}

bool RenderPipelineDesc::setColorAttachmentFormat(size_t colorIndex, WGPUTextureFormat format)
{
    if (mColorTargetStates[colorIndex].format == static_cast<uint8_t>(format))
    {
        return false;
    }

    SetBitField(mColorTargetStates[colorIndex].format, format);
    return true;
}

bool RenderPipelineDesc::setDepthStencilAttachmentFormat(WGPUTextureFormat format)
{
    if (mDepthStencilState.format == static_cast<uint8_t>(format))
    {
        return false;
    }

    SetBitField(mDepthStencilState.format, format);
    return true;
}

bool RenderPipelineDesc::setDepthFunc(WGPUCompareFunction compareFunc)
{
    if (mDepthStencilState.depthCompare == static_cast<uint8_t>(compareFunc))
    {
        return false;
    }
    SetBitField(mDepthStencilState.depthCompare, compareFunc);
    return true;
}

bool RenderPipelineDesc::setDepthWriteEnabled(bool enabled)
{
    uint32_t uintEnabled = enabled ? 1 : 0;
    if (mDepthStencilState.depthWriteEnabled == uintEnabled)
    {
        return false;
    }
    mDepthStencilState.depthWriteEnabled = uintEnabled;
    return true;
}

bool RenderPipelineDesc::setStencilFrontFunc(WGPUCompareFunction compareFunc)
{
    if (mDepthStencilState.stencilFrontCompare == static_cast<uint8_t>(compareFunc))
    {
        return false;
    }
    SetBitField(mDepthStencilState.stencilFrontCompare, compareFunc);
    return true;
}

bool RenderPipelineDesc::setStencilFrontOps(WGPUStencilOperation failOp,
                                            WGPUStencilOperation depthFailOp,
                                            WGPUStencilOperation passOp)
{
    if (mDepthStencilState.stencilFrontFailOp == static_cast<uint8_t>(failOp) &&
        mDepthStencilState.stencilFrontDepthFailOp == static_cast<uint8_t>(depthFailOp) &&
        mDepthStencilState.stencilFrontPassOp == static_cast<uint8_t>(passOp))
    {
        return false;
    }
    SetBitField(mDepthStencilState.stencilFrontFailOp, failOp);
    SetBitField(mDepthStencilState.stencilFrontDepthFailOp, depthFailOp);
    SetBitField(mDepthStencilState.stencilFrontPassOp, passOp);
    return true;
}

bool RenderPipelineDesc::setStencilBackFunc(WGPUCompareFunction compareFunc)
{
    if (mDepthStencilState.stencilBackCompare == static_cast<uint8_t>(compareFunc))
    {
        return false;
    }
    SetBitField(mDepthStencilState.stencilBackCompare, compareFunc);
    return true;
}

bool RenderPipelineDesc::setStencilBackOps(WGPUStencilOperation failOp,
                                           WGPUStencilOperation depthFailOp,
                                           WGPUStencilOperation passOp)
{
    if (mDepthStencilState.stencilBackFailOp == static_cast<uint8_t>(failOp) &&
        mDepthStencilState.stencilBackDepthFailOp == static_cast<uint8_t>(depthFailOp) &&
        mDepthStencilState.stencilBackPassOp == static_cast<uint8_t>(passOp))
    {
        return false;
    }
    SetBitField(mDepthStencilState.stencilBackFailOp, failOp);
    SetBitField(mDepthStencilState.stencilBackDepthFailOp, depthFailOp);
    SetBitField(mDepthStencilState.stencilBackPassOp, passOp);
    return true;
}

bool RenderPipelineDesc::setStencilReadMask(uint8_t readMask)
{
    if (mDepthStencilState.stencilReadMask == readMask)
    {
        return false;
    }
    mDepthStencilState.stencilReadMask = readMask;
    return true;
}

bool RenderPipelineDesc::setStencilWriteMask(uint8_t writeMask)
{
    if (mDepthStencilState.stencilWriteMask == writeMask)
    {
        return false;
    }
    mDepthStencilState.stencilWriteMask = writeMask;
    return true;
}

bool RenderPipelineDesc::setDepthBias(int32_t depthBias, float slopeScale, float clamp)
{
    if (mDepthStencilState.depthBias == depthBias &&
        mDepthStencilState.depthBiasSlopeScalef == slopeScale &&
        mDepthStencilState.depthBiasClamp == clamp)
    {
        return false;
    }
    mDepthStencilState.depthBias            = depthBias;
    mDepthStencilState.depthBiasSlopeScalef = slopeScale;
    mDepthStencilState.depthBiasClamp       = clamp;
    return true;
}

bool RenderPipelineDesc::setSampleCount(uint32_t sampleCount)
{
    ASSERT(sampleCount == 1 || sampleCount == 4);
    if (mSampleCount == sampleCount)
    {
        return false;
    }
    mSampleCount = static_cast<uint8_t>(sampleCount);
    return true;
}

bool RenderPipelineDesc::setMultisampleCoverage(bool alphaToCoverageEnabled, uint8_t coverageMask)
{
    if (mAlphaToCoverageEnabled == alphaToCoverageEnabled && mCoverageMask == coverageMask)
    {
        return false;
    }
    mAlphaToCoverageEnabled = alphaToCoverageEnabled;
    mCoverageMask           = coverageMask;
    return true;
}

size_t RenderPipelineDesc::hash() const
{
    return angle::ComputeGenericHash(angle::byte_span_from_ref(*this));
}

angle::Result RenderPipelineDesc::createPipeline(ContextWgpu *context,
                                                 const PipelineLayoutHandle &pipelineLayout,
                                                 const gl::ShaderMap<ShaderModuleHandle> &shaders,
                                                 bool fragmentWritesSampleMask,
                                                 RenderPipelineHandle *pipelineOut) const
{
    const DawnProcTable *wgpu = webgpu::GetProcs(context);

    constexpr const char *kShaderEntryPoint = "wgslMain";

    WGPURenderPipelineDescriptor pipelineDesc = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
    pipelineDesc.layout                       = pipelineLayout.get();

    pipelineDesc.vertex.module        = shaders[gl::ShaderType::Vertex].get();
    pipelineDesc.vertex.entryPoint    = {kShaderEntryPoint, std::strlen(kShaderEntryPoint)};
    pipelineDesc.vertex.constantCount = 0;
    pipelineDesc.vertex.constants     = nullptr;
    pipelineDesc.vertex.bufferCount   = 0;
    pipelineDesc.vertex.buffers       = nullptr;

    pipelineDesc.primitive.topology = static_cast<WGPUPrimitiveTopology>(mPrimitiveState.topology);
    if (webgpu::IsStripPrimitiveTopology(pipelineDesc.primitive.topology))
    {
        pipelineDesc.primitive.stripIndexFormat =
            UnpackIndexFormat(mPrimitiveState.stripIndexFormat);
    }
    else
    {
        pipelineDesc.primitive.stripIndexFormat = WGPUIndexFormat_Undefined;
    }
    pipelineDesc.primitive.frontFace = UnpackFrontFace(mPrimitiveState.frontFace);
    pipelineDesc.primitive.cullMode  = static_cast<WGPUCullMode>(mPrimitiveState.cullMode);

    pipelineDesc.multisample.count = mSampleCount;
    // The samples past the 8 that the mask keeps are covered, though the pipelines have at most 4.
    pipelineDesc.multisample.mask = 0xFFFFFF00u | mCoverageMask;

    // The used vertex buffer slots are 0 to bufferCount - 1. Each slot's layout lists the
    // attributes that share it.
    size_t bufferCount = 0;
    for (const PackedVertexAttribute &packedAttrib : mVertexAttributes)
    {
        if (packedAttrib.enabled)
        {
            bufferCount = std::max<size_t>(bufferCount, packedAttrib.bufferSlot + 1u);
        }
    }

    size_t attribCount = 0;
    gl::AttribArray<WGPUVertexBufferLayout> vertexBuffers;
    gl::AttribArray<WGPUVertexAttribute> vertexAttribs;

    for (size_t slot = 0; slot < bufferCount; ++slot)
    {
        const size_t firstSlotAttrib = attribCount;
        uint32_t slotStride          = 0;
        bool slotPerInstance         = false;
        for (const PackedVertexAttribute &packedAttrib : mVertexAttributes)
        {
            if (!packedAttrib.enabled || packedAttrib.bufferSlot != slot)
            {
                continue;
            }

            WGPUVertexAttribute &newAttribute = vertexAttribs[attribCount];
            newAttribute                      = WGPU_VERTEX_ATTRIBUTE_INIT;
            newAttribute.format               = static_cast<WGPUVertexFormat>(packedAttrib.format);
            newAttribute.offset               = packedAttrib.offset;
            newAttribute.shaderLocation       = packedAttrib.shaderLocation;
            ASSERT(attribCount == firstSlotAttrib || slotStride == packedAttrib.stride);
            ASSERT(attribCount == firstSlotAttrib || slotPerInstance == packedAttrib.perInstance);
            slotStride      = packedAttrib.stride;
            slotPerInstance = packedAttrib.perInstance;

            attribCount++;
        }
        ASSERT(attribCount > firstSlotAttrib);

        const WGPUVertexStepMode stepMode =
            slotPerInstance ? WGPUVertexStepMode_Instance : WGPUVertexStepMode_Vertex;
        WGPUVertexBufferLayout &newBufferLayout = vertexBuffers[slot];
        newBufferLayout                         = WGPU_VERTEX_BUFFER_LAYOUT_INIT;
        newBufferLayout.arrayStride             = slotStride;
        newBufferLayout.stepMode                = stepMode;
        newBufferLayout.attributeCount          = attribCount - firstSlotAttrib;
        newBufferLayout.attributes              = &vertexAttribs[firstSlotAttrib];
    }

    pipelineDesc.vertex.bufferCount = bufferCount;
    pipelineDesc.vertex.buffers     = vertexBuffers.data();

    WGPUFragmentState fragmentState = WGPU_FRAGMENT_STATE_INIT;
    std::array<WGPUColorTargetState, gl::IMPLEMENTATION_MAX_DRAW_BUFFERS> colorTargets;
    std::array<WGPUBlendState, gl::IMPLEMENTATION_MAX_DRAW_BUFFERS> blendStates;
    if (shaders[gl::ShaderType::Fragment])
    {
        fragmentState.module        = shaders[gl::ShaderType::Fragment].get();
        fragmentState.entryPoint    = {kShaderEntryPoint, std::strlen(kShaderEntryPoint)};
        fragmentState.constantCount = 0;
        fragmentState.constants     = nullptr;

        size_t colorTargetCount = 0;
        for (size_t colorTargetIndex = 0; colorTargetIndex < gl::IMPLEMENTATION_MAX_DRAW_BUFFERS;
             ++colorTargetIndex)
        {
            const webgpu::PackedColorTargetState &packedColorTarget =
                mColorTargetStates[colorTargetIndex];
            WGPUColorTargetState &outputColorTarget = colorTargets[colorTargetIndex];
            outputColorTarget                       = WGPU_COLOR_TARGET_STATE_INIT;

            outputColorTarget.format = static_cast<WGPUTextureFormat>(packedColorTarget.format);
            if (packedColorTarget.blendEnabled)
            {
                blendStates[colorTargetIndex]       = WGPU_BLEND_STATE_INIT;
                blendStates[colorTargetIndex].color = UnpackBlendComponent(
                    packedColorTarget.colorBlendOp, packedColorTarget.colorBlendSrcFactor,
                    packedColorTarget.colorBlendDstFactor);
                blendStates[colorTargetIndex].alpha = UnpackBlendComponent(
                    packedColorTarget.alphaBlendOp, packedColorTarget.alphaBlendSrcFactor,
                    packedColorTarget.alphaBlendDstFactor);

                outputColorTarget.blend = &blendStates[colorTargetIndex];
            }

            outputColorTarget.writeMask =
                static_cast<WGPUColorWriteMask>(packedColorTarget.writeMask);

            if (outputColorTarget.format != WGPUTextureFormat_Undefined)
            {
                colorTargetCount = colorTargetIndex + 1;
            }
        }
        fragmentState.targetCount = colorTargetCount;
        fragmentState.targets     = colorTargets.data();

        pipelineDesc.fragment = &fragmentState;

        // WebGPU allows alpha to coverage only for multisampled pipelines whose first color target
        // has a blendable format with alpha, and whose fragment shader doesn't write sample_mask.
        // The fragment shaders that write gl_SampleMask emulate it, and the other pipelines can't
        // apply it.
        ASSERT(!mAlphaToCoverageEnabled || mSampleCount > 1);
        pipelineDesc.multisample.alphaToCoverageEnabled =
            mAlphaToCoverageEnabled && !fragmentWritesSampleMask && colorTargetCount > 0 &&
            IsBlendableWithAlpha(colorTargets[0].format);
    }

    WGPUDepthStencilState depthStencilState = WGPU_DEPTH_STENCIL_STATE_INIT;
    if (static_cast<WGPUTextureFormat>(mDepthStencilState.format) != WGPUTextureFormat_Undefined)
    {
        const PackedDepthStencilState &packedDepthStencilState = mDepthStencilState;

        depthStencilState.format = static_cast<WGPUTextureFormat>(packedDepthStencilState.format);
        depthStencilState.depthWriteEnabled =
            static_cast<WGPUOptionalBool>(packedDepthStencilState.depthWriteEnabled);
        depthStencilState.depthCompare =
            static_cast<WGPUCompareFunction>(packedDepthStencilState.depthCompare);

        depthStencilState.stencilFront.compare =
            static_cast<WGPUCompareFunction>(packedDepthStencilState.stencilFrontCompare);
        depthStencilState.stencilFront.failOp =
            static_cast<WGPUStencilOperation>(packedDepthStencilState.stencilFrontFailOp);
        depthStencilState.stencilFront.depthFailOp =
            static_cast<WGPUStencilOperation>(packedDepthStencilState.stencilFrontDepthFailOp);
        depthStencilState.stencilFront.passOp =
            static_cast<WGPUStencilOperation>(packedDepthStencilState.stencilFrontPassOp);

        depthStencilState.stencilBack.compare =
            static_cast<WGPUCompareFunction>(packedDepthStencilState.stencilBackCompare);
        depthStencilState.stencilBack.failOp =
            static_cast<WGPUStencilOperation>(packedDepthStencilState.stencilBackFailOp);
        depthStencilState.stencilBack.depthFailOp =
            static_cast<WGPUStencilOperation>(packedDepthStencilState.stencilBackDepthFailOp);
        depthStencilState.stencilBack.passOp =
            static_cast<WGPUStencilOperation>(packedDepthStencilState.stencilBackPassOp);

        depthStencilState.stencilReadMask  = packedDepthStencilState.stencilReadMask;
        depthStencilState.stencilWriteMask = packedDepthStencilState.stencilWriteMask;

        // WebGPU requires no depth bias for the point and line topologies, which OpenGL ES doesn't
        // offset either.
        const bool isTriangleTopology =
            pipelineDesc.primitive.topology == WGPUPrimitiveTopology_TriangleList ||
            pipelineDesc.primitive.topology == WGPUPrimitiveTopology_TriangleStrip;
        if (isTriangleTopology)
        {
            depthStencilState.depthBias           = packedDepthStencilState.depthBias;
            depthStencilState.depthBiasSlopeScale = packedDepthStencilState.depthBiasSlopeScalef;
            depthStencilState.depthBiasClamp      = packedDepthStencilState.depthBiasClamp;
        }

        pipelineDesc.depthStencil = &depthStencilState;
    }

    DeviceHandle device = context->getDevice();
    ANGLE_WGPU_SCOPED_DEBUG_TRY(
        context, *pipelineOut = RenderPipelineHandle::Acquire(
                     wgpu, wgpu->deviceCreateRenderPipeline(device.get(), &pipelineDesc)));

    return angle::Result::Continue;
}

bool operator==(const RenderPipelineDesc &lhs, const RenderPipelineDesc &rhs)
{
    return ANGLE_UNSAFE_TODO(memcmp(&lhs, &rhs, sizeof(RenderPipelineDesc))) == 0;
}

// PipelineCache implementation.
PipelineCache::PipelineCache()  = default;
PipelineCache::~PipelineCache() = default;

angle::Result PipelineCache::getRenderPipeline(ContextWgpu *context,
                                               const RenderPipelineDesc &desc,
                                               const PipelineLayoutHandle &pipelineLayout,
                                               const gl::ShaderMap<ShaderModuleHandle> &shaders,
                                               bool fragmentWritesSampleMask,
                                               RenderPipelineHandle *pipelineOut)
{
    auto iter = mRenderPipelines.find(desc);
    if (iter != mRenderPipelines.end())
    {
        *pipelineOut = iter->second;
        return angle::Result::Continue;
    }

    ANGLE_TRY(desc.createPipeline(context, pipelineLayout, shaders, fragmentWritesSampleMask,
                                  pipelineOut));
    mRenderPipelines.insert(std::make_pair(desc, *pipelineOut));

    return angle::Result::Continue;
}

}  // namespace webgpu

}  // namespace rx
