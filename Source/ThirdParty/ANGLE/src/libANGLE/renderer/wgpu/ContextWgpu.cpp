//
// Copyright 2024 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// ContextWgpu.cpp:
//    Implements the class methods for ContextWgpu.
//

#include "libANGLE/renderer/wgpu/ContextWgpu.h"
#include "common/unsafe_buffers.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "common/PackedEnums.h"
#include "common/debug.h"
#include "common/mathutil.h"

#include "compiler/translator/wgsl/OutputUniformBlocks.h"
#include "libANGLE/Context.h"
#include "libANGLE/Error.h"
#include "libANGLE/Query.h"
#include "libANGLE/renderer/renderer_utils.h"
#include "libANGLE/renderer/wgpu/BufferWgpu.h"
#include "libANGLE/renderer/wgpu/CompilerWgpu.h"
#include "libANGLE/renderer/wgpu/DisplayWgpu.h"
#include "libANGLE/renderer/wgpu/FenceNVWgpu.h"
#include "libANGLE/renderer/wgpu/FramebufferWgpu.h"
#include "libANGLE/renderer/wgpu/ImageWgpu.h"
#include "libANGLE/renderer/wgpu/ProgramExecutableWgpu.h"
#include "libANGLE/renderer/wgpu/ProgramPipelineWgpu.h"
#include "libANGLE/renderer/wgpu/ProgramWgpu.h"
#include "libANGLE/renderer/wgpu/QueryWgpu.h"
#include "libANGLE/renderer/wgpu/RenderbufferWgpu.h"
#include "libANGLE/renderer/wgpu/SamplerWgpu.h"
#include "libANGLE/renderer/wgpu/ShaderWgpu.h"
#include "libANGLE/renderer/wgpu/SyncWgpu.h"
#include "libANGLE/renderer/wgpu/TextureWgpu.h"
#include "libANGLE/renderer/wgpu/TransformFeedbackWgpu.h"
#include "libANGLE/renderer/wgpu/VertexArrayWgpu.h"
#include "libANGLE/renderer/wgpu/wgpu_pipeline_state.h"
#include "libANGLE/renderer/wgpu/wgpu_utils.h"

#include <atomic>

namespace rx
{

namespace
{

constexpr angle::PackedEnumMap<webgpu::RenderPassClosureReason, const char *>
    kRenderPassClosureReason = {{
        {webgpu::RenderPassClosureReason::NewRenderPass,
         "Render pass closed due to starting a new render pass"},
        {webgpu::RenderPassClosureReason::FramebufferBindingChange,
         "Render pass closed due to framebuffer binding change"},
        {webgpu::RenderPassClosureReason::FramebufferInternalChange,
         "Render pass closed due to framebuffer internal change"},
        {webgpu::RenderPassClosureReason::GLFlush, "Render pass closed due to glFlush"},
        {webgpu::RenderPassClosureReason::GLFinish, "Render pass closed due to glFinish"},
        {webgpu::RenderPassClosureReason::EGLSwapBuffers,
         "Render pass closed due to eglSwapBuffers"},
        {webgpu::RenderPassClosureReason::GLReadPixels, "Render pass closed due to glReadPixels"},
        {webgpu::RenderPassClosureReason::IndexRangeReadback,
         "Render pass closed due to index buffer read back for streamed client data"},
        {webgpu::RenderPassClosureReason::VertexArrayStreaming,
         "Render pass closed for uploading streamed client data"},
        {webgpu::RenderPassClosureReason::VertexArrayLineLoop,
         "Render pass closed for line loop emulation"},
        {webgpu::RenderPassClosureReason::CopyBufferToTexture,
         "Render pass closed to update texture"},
        {webgpu::RenderPassClosureReason::CopyTextureToTexture,
         "Render pass closed to copy texture"},
        {webgpu::RenderPassClosureReason::CopyImage, "Render pass closed to copy image"},
        {webgpu::RenderPassClosureReason::ClearWithDraw,
         "Render pass closed to clear with a draw call (e.g. for scissored or masked clears)"},
        {webgpu::RenderPassClosureReason::OcclusionQueryBegin,
         "Render pass closed to begin an occlusion query in a render pass that cannot have it"},
        {webgpu::RenderPassClosureReason::OcclusionQueryResult,
         "Render pass closed to read the result of an occlusion query"},
        {webgpu::RenderPassClosureReason::BufferUpdate,
         "Render pass closed to update a buffer that earlier commands use"},
        {webgpu::RenderPassClosureReason::BufferCopy,
         "Render pass closed to copy a buffer that earlier commands use"},
        {webgpu::RenderPassClosureReason::BufferReadback,
         "Render pass closed to read a buffer back on the CPU"},
        {webgpu::RenderPassClosureReason::StagedClear,
         "Render pass closed to clear an image (e.g. for robust resource initialization)"},
    }};

// The size of the buffers of the default uniforms. The default uniforms of each shader stage of
// each draw take minUniformBufferOffsetAlignment bytes or more, 256 bytes on most devices.
constexpr size_t kDefaultUniformBufferPoolBlockSize = 256 * 1024;
// The size of the buffers that the uploads to images are copied from. The larger uploads have a
// buffer of their own.
constexpr size_t kUploadBufferPoolBlockSize = 1024 * 1024;

// The number of occlusion queries that a render pass can have. A render pass has one for each GL
// occlusion query that is active during its draw calls. The render pass ends when it needs more.
constexpr uint32_t kOcclusionQueryCount = 256;

// Returns a serial that identifies the commands of a context until they are submitted. The serials
// increase across all contexts, so that a buffer can keep the largest serial of the commands that
// use it: a use by another context does not hide an unsubmitted use by this one.
uint64_t AllocateUnsubmittedCommandsSerial()
{
    static std::atomic<uint64_t> sNextSerial{1};
    return sNextSerial++;
}

// Returns a serial that identifies a render pass. The serials increase across all contexts, so that
// an image can keep the largest serial of the render passes that use it, as a buffer keeps the
// serial of the unsubmitted commands that use it.
uint64_t AllocateRenderPassSerial()
{
    static std::atomic<uint64_t> sNextSerial{1};
    return sNextSerial++;
}

// Returns the GL viewport in WebGPU framebuffer coordinates, within the bounds that WebGPU allows.
// The viewport is not clipped to the framebuffer: that would change how clip space maps to window
// coordinates. WebGPU allows viewports past the edges of the render target, with x and y at least
// -2 * maxTextureDimension2D and x + width, y + height at most 2 * maxTextureDimension2D - 1.
// Viewports that intersect the framebuffer are within these bounds. For the others, x and y are
// clamped to leave room for a width and height of at least 1, and the width and height are then
// shrunk to the upper bound, so these viewports stay outside the framebuffer.
gl::Rectangle GetWgpuViewport(const gl::Rectangle &viewport,
                              int framebufferHeight,
                              bool flipY,
                              int maxTextureDimension2D)
{
    // The front end clamps the size to the maximum viewport size, maxTextureDimension2D.
    ASSERT(viewport.width >= 0 && viewport.width <= maxTextureDimension2D);
    ASSERT(viewport.height >= 0 && viewport.height <= maxTextureDimension2D);

    const int64_t boundsLow  = -2 * static_cast<int64_t>(maxTextureDimension2D);
    const int64_t boundsHigh = 2 * static_cast<int64_t>(maxTextureDimension2D) - 1;

    int64_t x = viewport.x;
    int64_t y = viewport.y;
    if (flipY)
    {
        y = static_cast<int64_t>(framebufferHeight) - y - viewport.height;
    }
    x = std::clamp(x, boundsLow, boundsHigh - 1);
    y = std::clamp(y, boundsLow, boundsHigh - 1);
    const int64_t width  = std::min<int64_t>(viewport.width, boundsHigh - x);
    const int64_t height = std::min<int64_t>(viewport.height, boundsHigh - y);

    return gl::Rectangle(static_cast<int>(x), static_cast<int>(y), static_cast<int>(width),
                         static_cast<int>(height));
}

}  // namespace

ContextWgpu::ContextWgpu(const gl::State &state, gl::ErrorSet *errorSet, DisplayWgpu *display)
    : ContextImpl(state, errorSet),
      mDisplay(display),
      mUnsubmittedCommandsSerial(AllocateUnsubmittedCommandsSerial()),
      mDefaultUniformBufferPool(WGPUBufferUsage_Uniform,
                                kDefaultUniformBufferPoolBlockSize,
                                webgpu::BufferPool::WriteMode::OnFlush),
      mUploadBufferPool(WGPUBufferUsage_CopySrc,
                        kUploadBufferPoolBlockSize,
                        webgpu::BufferPool::WriteMode::Immediate)
{
    mNewRenderPassDirtyBits = DirtyBits{
        DIRTY_BIT_RENDER_PIPELINE_BINDING,  // The pipeline needs to be bound for each renderpass
        DIRTY_BIT_VIEWPORT,
        DIRTY_BIT_SCISSOR,
        DIRTY_BIT_STENCIL_REF,
        DIRTY_BIT_BLEND_CONSTANT,
        DIRTY_BIT_VERTEX_BUFFERS,
        DIRTY_BIT_INDEX_BUFFER,
        DIRTY_BIT_DRIVER_UNIFORMS,
        DIRTY_BIT_BIND_GROUPS,
    };

    angle::PerfMonitorCounterGroupInfo webgpuGroupInfo;
    angle::PerfMonitorCounterGroup webgpuGroup;
    webgpuGroupInfo.name = "webgpu";
#define ANGLE_ADD_WGPU_PERF_MONITOR_COUNTER(COUNTER) \
    webgpuGroupInfo.counters.emplace_back(#COUNTER); \
    webgpuGroup.counters.emplace_back(0);
    ANGLE_WGPU_PERF_COUNTERS_X(ANGLE_ADD_WGPU_PERF_MONITOR_COUNTER)
#undef ANGLE_ADD_WGPU_PERF_MONITOR_COUNTER
    mPerfMonitorCountersInfo.emplace_back(std::move(webgpuGroupInfo));
    mPerfMonitorCounters.emplace_back(std::move(webgpuGroup));
}

ContextWgpu::~ContextWgpu() {}

void ContextWgpu::onDestroy(const gl::Context *context)
{
    mIncompleteTextures.onDestroy(context);
    mActiveTextures.fill(nullptr);
    mSamplerCache.clear();
    mDefaultUniformBufferPool.destroy();
    mUploadBufferPool.destroy();
    mImageLoadContext = {};
}

angle::Result ContextWgpu::getIncompleteTexture(const gl::Context *context,
                                                gl::TextureType type,
                                                gl::SamplerFormat format,
                                                gl::Texture **textureOut)
{
    return mIncompleteTextures.getIncompleteTexture(context, type, format, nullptr, textureOut);
}

angle::Result ContextWgpu::initialize(const angle::ImageLoadContext &imageLoadContext)
{
    const DawnProcTable *wgpu = webgpu::GetProcs(this);

    mImageLoadContext = imageLoadContext;

    // Create the driver uniform bind group layout, which won't ever change.
    WGPUBindGroupLayoutEntry driverUniformBindGroupEntry = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
    driverUniformBindGroupEntry.visibility = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment;
    driverUniformBindGroupEntry.binding               = sh::kDriverUniformBlockBinding;
    driverUniformBindGroupEntry.buffer.type           = WGPUBufferBindingType_Uniform;
    driverUniformBindGroupEntry.buffer.minBindingSize = kDriverUniformSize;
    driverUniformBindGroupEntry.texture.sampleType    = WGPUTextureSampleType_BindingNotUsed;
    driverUniformBindGroupEntry.sampler.type          = WGPUSamplerBindingType_BindingNotUsed;
    driverUniformBindGroupEntry.storageTexture.access = WGPUStorageTextureAccess_BindingNotUsed;
    // Create a bind group layout with these entries.
    WGPUBindGroupLayoutDescriptor driverUniformsBindGroupLayoutDesc =
        WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
    driverUniformsBindGroupLayoutDesc.entryCount = 1;
    driverUniformsBindGroupLayoutDesc.entries    = &driverUniformBindGroupEntry;
    mDriverUniformsBindGroupLayout               = webgpu::BindGroupLayoutHandle::Acquire(
        wgpu,
        wgpu->deviceCreateBindGroupLayout(getDevice().get(), &driverUniformsBindGroupLayoutDesc));

    // Driver uniforms should be set to 0 for later memcmp.
    ANGLE_UNSAFE_TODO(memset(&mDriverUniforms, 0, sizeof(mDriverUniforms)));

    return angle::Result::Continue;
}

angle::Result ContextWgpu::onFramebufferChange(FramebufferWgpu *framebufferWgpu,
                                               gl::Command command)
{
    // The framebuffer can be bound for both read and draw, and a read can sync the changes of its
    // attachments, so update the pipeline whenever the framebuffer is the draw framebuffer,
    // whatever the binding that syncs it.
    if (framebufferWgpu == webgpu::GetImpl(mState.getDrawFramebuffer()))
    {
        setColorAttachmentFormats(framebufferWgpu->getCurrentColorAttachmentFormats());
        setDepthStencilFormat(framebufferWgpu->getCurrentDepthStencilAttachmentFormat());
        setSampleCount(framebufferWgpu->getCurrentSampleCount());
    }

    // May modify framebuffer size, so invalidate driver uniforms which contain the framebuffer
    // size.
    invalidateDriverUniforms();

    // If internal framebuffer state changes, always end the render pass
    ANGLE_TRY(endRenderPass(webgpu::RenderPassClosureReason::FramebufferInternalChange));

    return angle::Result::Continue;
}

void ContextWgpu::onDrawFramebufferFlipYChange()
{
    // The viewport and the scissor are flipped to the framebuffer coordinates of WebGPU, the driver
    // uniforms negate gl_Position.y and flip gl_FragCoord, and the front face is inverted with
    // gl_Position.y.
    updateFrontFace(mState);
    mDirtyBits.set(DIRTY_BIT_VIEWPORT);
    mDirtyBits.set(DIRTY_BIT_SCISSOR);
    invalidateDriverUniforms();
}

angle::Result ContextWgpu::flush(const gl::Context *context)
{
    return flush(webgpu::RenderPassClosureReason::GLFlush);
}

angle::Result ContextWgpu::flush(webgpu::RenderPassClosureReason closureReason)
{
    ANGLE_TRY(endRenderPass(closureReason));

    if (mCurrentCommandEncoder)
    {
        const DawnProcTable *wgpu                 = webgpu::GetProcs(this);
        webgpu::CommandBufferHandle commandBuffer = webgpu::CommandBufferHandle::Acquire(
            wgpu, wgpu->commandEncoderFinish(mCurrentCommandEncoder.get(), nullptr));
        mCurrentCommandEncoder            = nullptr;

        // The commands read the default uniforms and the uploads that were allocated since the last
        // submission.
        mDefaultUniformBufferPool.flush(wgpu, getQueue());
        mUploadBufferPool.flush(wgpu, getQueue());

        webgpu::GetPerfCounters().submits++;
        wgpu->queueSubmit(getQueue().get(), 1, &commandBuffer.get());
        mSubmitSerial++;
        mUnsubmittedCommandsSerial = AllocateUnsubmittedCommandsSerial();

        ANGLE_TRY(checkDeviceLost());
    }

    return angle::Result::Continue;
}

void ContextWgpu::setColorAttachmentFormat(size_t colorIndex, WGPUTextureFormat format)
{
    if (mRenderPipelineDesc.setColorAttachmentFormat(colorIndex, format))
    {
        invalidateCurrentRenderPipeline();
    }
}

void ContextWgpu::setColorAttachmentFormats(const gl::DrawBuffersArray<WGPUTextureFormat> &formats)
{
    for (size_t i = 0; i < formats.size(); i++)
    {
        setColorAttachmentFormat(i, formats[i]);
    }
}

void ContextWgpu::setDepthStencilFormat(WGPUTextureFormat format)
{
    if (mRenderPipelineDesc.setDepthStencilAttachmentFormat(format))
    {
        invalidateCurrentRenderPipeline();
    }
}

void ContextWgpu::setSampleCount(uint32_t sampleCount)
{
    if (mRenderPipelineDesc.setSampleCount(sampleCount))
    {
        invalidateCurrentRenderPipeline();
        updatePipelineMultisampleCoverage();
    }
}

void ContextWgpu::updatePipelineMultisampleCoverage()
{
    // The OpenGL ES 3.0 specification, section 4.1.3: alpha to coverage and sample coverage change
    // the coverage only if the framebuffer is multisampled.
    const uint32_t sampleCount  = mRenderPipelineDesc.getSampleCount();
    const uint8_t allSamples    = std::numeric_limits<uint8_t>::max();
    bool alphaToCoverageEnabled = false;
    uint8_t coverageMask        = allSamples;
    if (sampleCount > 1)
    {
        alphaToCoverageEnabled = mState.isSampleAlphaToCoverageEnabled();
        if (mState.isSampleCoverageEnabled())
        {
            // The first samples are covered, as in the Metal backend.
            const uint32_t coveredSampleCount =
                static_cast<uint32_t>(std::round(mState.getSampleCoverageValue() * sampleCount));
            coverageMask = static_cast<uint8_t>((1u << coveredSampleCount) - 1u);
            if (mState.getSampleCoverageInvert())
            {
                coverageMask = static_cast<uint8_t>(~coverageMask);
            }
        }
    }
    if (mRenderPipelineDesc.setMultisampleCoverage(alphaToCoverageEnabled, coverageMask))
    {
        invalidateCurrentRenderPipeline();
        // Driver uniforms include the coverage mask, for gl_SampleMaskIn, and alpha to coverage,
        // for gl_SampleMask.
        invalidateDriverUniforms();
    }
}

void ContextWgpu::invalidateVertexBuffer(size_t slot)
{
    if (mUsedVertexBufferSlots[slot])
    {
        mDirtyBits.set(DIRTY_BIT_VERTEX_BUFFERS);
        mDirtyVertexBuffers.set(slot);
    }
}

void ContextWgpu::invalidateVertexBuffers()
{
    mDirtyBits.set(DIRTY_BIT_VERTEX_BUFFERS);
    mDirtyVertexBuffers = mUsedVertexBufferSlots;
}

void ContextWgpu::invalidateIndexBuffer()
{
    mDirtyBits.set(DIRTY_BIT_INDEX_BUFFER);
}

void ContextWgpu::invalidateCurrentTextures()
{
    mDirtyBits.set(DIRTY_BIT_TEXTURES);
}

webgpu::SamplerHandle ContextWgpu::getSampler(const gl::SamplerState &samplerState)
{
    return getSampler(gl_wgpu::GetWgpuSamplerDesc(&samplerState));
}

webgpu::SamplerHandle ContextWgpu::getSampler(const WGPUSamplerDescriptor &desc)
{
    return mSamplerCache.getSampler(webgpu::GetProcs(this), getDevice(), desc);
}

void ContextWgpu::invalidateDriverUniforms()
{
    mDirtyBits.set(DIRTY_BIT_DRIVER_UNIFORMS);
}

void ContextWgpu::ensureCommandEncoderCreated()
{
    if (!mCurrentCommandEncoder)
    {
        const DawnProcTable *wgpu = webgpu::GetProcs(this);
        mCurrentCommandEncoder    = webgpu::CommandEncoderHandle::Acquire(
            wgpu, wgpu->deviceCreateCommandEncoder(getDevice().get(), nullptr));
    }
}

angle::Result ContextWgpu::resizeMemoryBuffer(angle::MemoryBuffer *buffer, size_t size)
{
    // FIXME: this will add attribution later.
    if (buffer->size() == size)
    {
        return angle::Result::Continue;
    }
    ANGLE_CHECK_GL_ALLOC(this, buffer->resize(size));
    return angle::Result::Continue;
}

angle::Result ContextWgpu::getCurrentCommandEncoder(webgpu::RenderPassClosureReason closureReason,
                                                    webgpu::CommandEncoderHandle *outHandle)
{
    if (hasActiveRenderPass())
    {
        ANGLE_TRY(endRenderPass(closureReason));
    }
    ensureCommandEncoderCreated();
    *outHandle = mCurrentCommandEncoder;
    return angle::Result::Continue;
}

void ContextWgpu::onImageUsedByRenderPass(webgpu::ImageHelper *image)
{
    ASSERT(hasActiveRenderPass());
    image->markUsedByRenderPass(this);
}

angle::Result ContextWgpu::getCommandEncoderForImageUpdate(
    const webgpu::ImageHelper *image,
    webgpu::RenderPassClosureReason closureReason,
    webgpu::CommandEncoderHandle *outHandle)
{
    if (image->isUsedByRenderPass(this))
    {
        ANGLE_TRY(endRenderPass(closureReason));
    }
    ensureCommandEncoderCreated();
    *outHandle = mCurrentCommandEncoder;
    return angle::Result::Continue;
}

angle::Result ContextWgpu::finish(const gl::Context *context)
{
    const DawnProcTable *wgpu = webgpu::GetProcs(this);

    ANGLE_TRY(flush(webgpu::RenderPassClosureReason::GLFinish));

    WGPUQueueWorkDoneCallbackInfo callback = WGPU_QUEUE_WORK_DONE_CALLBACK_INFO_INIT;
    callback.mode                          = WGPUCallbackMode_WaitAnyOnly;
    callback.callback                      = [](WGPUQueueWorkDoneStatus status,
                           WGPUStringView message,
                           void *userdata1, void *userdata2) {
        ASSERT(userdata1 == nullptr);
        ASSERT(userdata2 == nullptr);
    };

    WGPUFutureWaitInfo onWorkSubmittedFuture = WGPU_FUTURE_WAIT_INFO_INIT;
    onWorkSubmittedFuture.future = wgpu->queueOnSubmittedWorkDone(getQueue().get(), callback);

    ANGLE_WGPU_TRY(this, wgpu->instanceWaitAny(getInstance().get(), 1, &onWorkSubmittedFuture, -1));

    // The device may be lost while the GPU runs the work.
    return checkDeviceLost();
}

bool ContextWgpu::cullsAllPrimitives(gl::PrimitiveMode mode) const
{
    // The OpenGL ES 3.0 specification, section 3.6.1: culling FRONT_AND_BACK discards all the
    // polygons, while points and lines are drawn. WebGPU has no such cull mode, so the draws of
    // polygons are skipped.
    const gl::RasterizerState &rasterState = mState.getRasterizerState();
    return rasterState.cullFace && rasterState.cullMode == gl::CullFaceMode::FrontAndBack &&
           gl::IsPolygonMode(mode);
}

angle::Result ContextWgpu::drawArrays(const gl::Context *context,
                                      gl::PrimitiveMode mode,
                                      GLint first,
                                      GLsizei count)
{
    if (cullsAllPrimitives(mode))
    {
        return angle::Result::Continue;
    }

    uint32_t firstIndex = 0;
    uint32_t indexCount = static_cast<uint32_t>(count);
    ANGLE_TRY(setupDraw(context, mode, first, count, 1, gl::DrawElementsType::InvalidEnum, nullptr,
                        0, &firstIndex, &indexCount));
    if (mode == gl::PrimitiveMode::LineLoop)
    {
        mCommandBuffer.drawIndexed(indexCount, 1, firstIndex, 0, 0);
    }
    else if (mode == gl::PrimitiveMode::TriangleFan)
    {
        // The indices that emulate the fan are relative to the first vertex.
        mCommandBuffer.drawIndexed(indexCount, 1, firstIndex, first, 0);
    }
    else
    {
        mCommandBuffer.draw(static_cast<uint32_t>(count), 1, static_cast<uint32_t>(first), 0);
    }
    return angle::Result::Continue;
}

angle::Result ContextWgpu::drawArraysInstanced(const gl::Context *context,
                                               gl::PrimitiveMode mode,
                                               GLint first,
                                               GLsizei count,
                                               GLsizei instanceCount)
{
    if (cullsAllPrimitives(mode))
    {
        return angle::Result::Continue;
    }

    uint32_t firstIndex = 0;
    uint32_t indexCount = static_cast<uint32_t>(count);
    ANGLE_TRY(setupDraw(context, mode, first, count, instanceCount,
                        gl::DrawElementsType::InvalidEnum, nullptr, 0, &firstIndex, &indexCount));
    if (mode == gl::PrimitiveMode::LineLoop)
    {
        mCommandBuffer.drawIndexed(indexCount, static_cast<uint32_t>(instanceCount), firstIndex, 0,
                                   0);
    }
    else if (mode == gl::PrimitiveMode::TriangleFan)
    {
        // The indices that emulate the fan are relative to the first vertex.
        mCommandBuffer.drawIndexed(indexCount, static_cast<uint32_t>(instanceCount), firstIndex,
                                   first, 0);
    }
    else
    {
        mCommandBuffer.draw(indexCount, static_cast<uint32_t>(instanceCount),
                            static_cast<uint32_t>(first), 0);
    }
    return angle::Result::Continue;
}

angle::Result ContextWgpu::drawArraysInstancedBaseInstance(const gl::Context *context,
                                                           gl::PrimitiveMode mode,
                                                           GLint first,
                                                           GLsizei count,
                                                           GLsizei instanceCount,
                                                           GLuint baseInstance)
{
    if (cullsAllPrimitives(mode))
    {
        return angle::Result::Continue;
    }

    uint32_t firstIndex = 0;
    uint32_t indexCount = static_cast<uint32_t>(count);
    ANGLE_TRY(setupDraw(context, mode, first, count, instanceCount,
                        gl::DrawElementsType::InvalidEnum, nullptr, 0, &firstIndex, &indexCount));
    if (mode == gl::PrimitiveMode::LineLoop)
    {
        mCommandBuffer.drawIndexed(indexCount, static_cast<uint32_t>(instanceCount), firstIndex, 0,
                                   baseInstance);
    }
    else if (mode == gl::PrimitiveMode::TriangleFan)
    {
        // The indices that emulate the fan are relative to the first vertex.
        mCommandBuffer.drawIndexed(indexCount, static_cast<uint32_t>(instanceCount), firstIndex,
                                   first, baseInstance);
    }
    else
    {
        mCommandBuffer.draw(static_cast<uint32_t>(count), static_cast<uint32_t>(instanceCount),
                            static_cast<uint32_t>(first), baseInstance);
    }
    return angle::Result::Continue;
}

angle::Result ContextWgpu::drawElements(const gl::Context *context,
                                        gl::PrimitiveMode mode,
                                        GLsizei count,
                                        gl::DrawElementsType type,
                                        const void *indices)
{
    if (cullsAllPrimitives(mode))
    {
        return angle::Result::Continue;
    }
    uint32_t firstVertex = 0;
    uint32_t indexCount  = static_cast<uint32_t>(count);
    ANGLE_TRY(setupDraw(context, mode, 0, count, 1, type, indices, 0, &firstVertex, &indexCount));
    if (indexCount == 0)
    {
        // The emulated primitives have no indices.
        return angle::Result::Continue;
    }
    mCommandBuffer.drawIndexed(indexCount, 1, firstVertex, 0, 0);
    return angle::Result::Continue;
}

angle::Result ContextWgpu::drawElementsBaseVertex(const gl::Context *context,
                                                  gl::PrimitiveMode mode,
                                                  GLsizei count,
                                                  gl::DrawElementsType type,
                                                  const void *indices,
                                                  GLint baseVertex)
{
    if (cullsAllPrimitives(mode))
    {
        return angle::Result::Continue;
    }
    uint32_t firstVertex = 0;
    uint32_t indexCount  = static_cast<uint32_t>(count);
    ANGLE_TRY(setupDraw(context, mode, 0, count, 1, type, indices, baseVertex, &firstVertex,
                        &indexCount));
    if (indexCount == 0)
    {
        // The emulated primitives have no indices.
        return angle::Result::Continue;
    }
    mCommandBuffer.drawIndexed(indexCount, 1, firstVertex, static_cast<uint32_t>(baseVertex), 0);
    return angle::Result::Continue;
}

angle::Result ContextWgpu::drawElementsInstanced(const gl::Context *context,
                                                 gl::PrimitiveMode mode,
                                                 GLsizei count,
                                                 gl::DrawElementsType type,
                                                 const void *indices,
                                                 GLsizei instances)
{
    if (cullsAllPrimitives(mode))
    {
        return angle::Result::Continue;
    }
    uint32_t firstVertex = 0;
    uint32_t indexCount  = static_cast<uint32_t>(count);
    ANGLE_TRY(
        setupDraw(context, mode, 0, count, instances, type, indices, 0, &firstVertex, &indexCount));
    if (indexCount == 0)
    {
        // The emulated primitives have no indices.
        return angle::Result::Continue;
    }
    mCommandBuffer.drawIndexed(indexCount, static_cast<uint32_t>(instances), firstVertex, 0, 0);
    return angle::Result::Continue;
}

angle::Result ContextWgpu::drawElementsInstancedBaseVertex(const gl::Context *context,
                                                           gl::PrimitiveMode mode,
                                                           GLsizei count,
                                                           gl::DrawElementsType type,
                                                           const void *indices,
                                                           GLsizei instances,
                                                           GLint baseVertex)
{
    if (cullsAllPrimitives(mode))
    {
        return angle::Result::Continue;
    }
    uint32_t firstVertex = 0;
    uint32_t indexCount  = static_cast<uint32_t>(count);
    ANGLE_TRY(setupDraw(context, mode, 0, count, instances, type, indices, baseVertex, &firstVertex,
                        &indexCount));
    if (indexCount == 0)
    {
        // The emulated primitives have no indices.
        return angle::Result::Continue;
    }
    mCommandBuffer.drawIndexed(indexCount, static_cast<uint32_t>(instances), firstVertex,
                               static_cast<uint32_t>(baseVertex), 0);
    return angle::Result::Continue;
}

angle::Result ContextWgpu::drawElementsInstancedBaseVertexBaseInstance(const gl::Context *context,
                                                                       gl::PrimitiveMode mode,
                                                                       GLsizei count,
                                                                       gl::DrawElementsType type,
                                                                       const void *indices,
                                                                       GLsizei instances,
                                                                       GLint baseVertex,
                                                                       GLuint baseInstance)
{
    if (cullsAllPrimitives(mode))
    {
        return angle::Result::Continue;
    }
    uint32_t firstVertex = 0;
    uint32_t indexCount  = static_cast<uint32_t>(count);
    ANGLE_TRY(setupDraw(context, mode, 0, count, instances, type, indices, baseVertex, &firstVertex,
                        &indexCount));
    if (indexCount == 0)
    {
        // The emulated primitives have no indices.
        return angle::Result::Continue;
    }
    mCommandBuffer.drawIndexed(indexCount, static_cast<uint32_t>(instances), firstVertex,
                               static_cast<uint32_t>(baseVertex),
                               static_cast<uint32_t>(baseInstance));
    return angle::Result::Continue;
}

angle::Result ContextWgpu::drawRangeElements(const gl::Context *context,
                                             gl::PrimitiveMode mode,
                                             GLuint start,
                                             GLuint end,
                                             GLsizei count,
                                             gl::DrawElementsType type,
                                             const void *indices)
{
    return drawElements(context, mode, count, type, indices);
}

angle::Result ContextWgpu::drawRangeElementsBaseVertex(const gl::Context *context,
                                                       gl::PrimitiveMode mode,
                                                       GLuint start,
                                                       GLuint end,
                                                       GLsizei count,
                                                       gl::DrawElementsType type,
                                                       const void *indices,
                                                       GLint baseVertex)
{
    return drawElementsBaseVertex(context, mode, count, type, indices, baseVertex);
}

angle::Result ContextWgpu::drawArraysIndirect(const gl::Context *context,
                                              gl::PrimitiveMode mode,
                                              const void *indirect)
{
    UNIMPLEMENTED();
    return angle::Result::Continue;
}

angle::Result ContextWgpu::drawElementsIndirect(const gl::Context *context,
                                                gl::PrimitiveMode mode,
                                                gl::DrawElementsType type,
                                                const void *indirect)
{
    UNIMPLEMENTED();
    return angle::Result::Continue;
}

angle::Result ContextWgpu::multiDrawArrays(const gl::Context *context,
                                           gl::PrimitiveMode mode,
                                           const GLint *firsts,
                                           const GLsizei *counts,
                                           GLsizei drawcount)
{
    UNIMPLEMENTED();
    return angle::Result::Continue;
}

angle::Result ContextWgpu::multiDrawArraysInstanced(const gl::Context *context,
                                                    gl::PrimitiveMode mode,
                                                    const GLint *firsts,
                                                    const GLsizei *counts,
                                                    const GLsizei *instanceCounts,
                                                    GLsizei drawcount)
{
    UNIMPLEMENTED();
    return angle::Result::Continue;
}

angle::Result ContextWgpu::multiDrawArraysIndirect(const gl::Context *context,
                                                   gl::PrimitiveMode mode,
                                                   const void *indirect,
                                                   GLsizei drawcount,
                                                   GLsizei stride)
{
    UNIMPLEMENTED();
    return angle::Result::Continue;
}

angle::Result ContextWgpu::multiDrawElements(const gl::Context *context,
                                             gl::PrimitiveMode mode,
                                             const GLsizei *counts,
                                             gl::DrawElementsType type,
                                             const GLvoid *const *indices,
                                             GLsizei drawcount)
{
    UNIMPLEMENTED();
    return angle::Result::Continue;
}

angle::Result ContextWgpu::multiDrawElementsInstanced(const gl::Context *context,
                                                      gl::PrimitiveMode mode,
                                                      const GLsizei *counts,
                                                      gl::DrawElementsType type,
                                                      const GLvoid *const *indices,
                                                      const GLsizei *instanceCounts,
                                                      GLsizei drawcount)
{
    UNIMPLEMENTED();
    return angle::Result::Continue;
}

angle::Result ContextWgpu::multiDrawElementsIndirect(const gl::Context *context,
                                                     gl::PrimitiveMode mode,
                                                     gl::DrawElementsType type,
                                                     const void *indirect,
                                                     GLsizei drawcount,
                                                     GLsizei stride)
{
    UNIMPLEMENTED();
    return angle::Result::Continue;
}

angle::Result ContextWgpu::multiDrawArraysInstancedBaseInstance(const gl::Context *context,
                                                                gl::PrimitiveMode mode,
                                                                const GLint *firsts,
                                                                const GLsizei *counts,
                                                                const GLsizei *instanceCounts,
                                                                const GLuint *baseInstances,
                                                                GLsizei drawcount)
{
    UNIMPLEMENTED();
    return angle::Result::Continue;
}

angle::Result ContextWgpu::multiDrawElementsInstancedBaseVertexBaseInstance(
    const gl::Context *context,
    gl::PrimitiveMode mode,
    const GLsizei *counts,
    gl::DrawElementsType type,
    const GLvoid *const *indices,
    const GLsizei *instanceCounts,
    const GLint *baseVertices,
    const GLuint *baseInstances,
    GLsizei drawcount)
{
    UNIMPLEMENTED();
    return angle::Result::Continue;
}

gl::GraphicsResetStatus ContextWgpu::getResetStatus()
{
    // WebGPU does not say which context caused the loss of the device.
    return mDisplay->isDeviceLostDetected() ? gl::GraphicsResetStatus::UnknownContextReset
                                            : gl::GraphicsResetStatus::NoError;
}

angle::Result ContextWgpu::insertEventMarker(GLsizei length, const char *marker)
{
    return angle::Result::Continue;
}

angle::Result ContextWgpu::pushGroupMarker(GLsizei length, const char *marker)
{
    return angle::Result::Continue;
}

angle::Result ContextWgpu::popGroupMarker()
{
    return angle::Result::Continue;
}

angle::Result ContextWgpu::pushDebugGroup(const gl::Context *context,
                                          GLenum source,
                                          GLuint id,
                                          const std::string &message)
{
    return angle::Result::Continue;
}

angle::Result ContextWgpu::popDebugGroup(const gl::Context *context)
{
    return angle::Result::Continue;
}

angle::Result ContextWgpu::syncState(const gl::Context *context,
                                     const gl::state::DirtyBits dirtyBits,
                                     const gl::state::DirtyBits bitMask,
                                     const gl::state::ExtendedDirtyBits extendedDirtyBits,
                                     const gl::state::ExtendedDirtyBits extendedBitMask,
                                     gl::Command command)
{
    const gl::State &glState = context->getState();

    for (auto iter = dirtyBits.begin(), endIter = dirtyBits.end(); iter != endIter; ++iter)
    {
        size_t dirtyBit = *iter;
        switch (dirtyBit)
        {
            case gl::state::DIRTY_BIT_DRAW_FRAMEBUFFER_BINDING:
            {
                const FramebufferWgpu *framebufferWgpu =
                    webgpu::GetImpl(context->getState().getDrawFramebuffer());
                setColorAttachmentFormats(framebufferWgpu->getCurrentColorAttachmentFormats());
                setDepthStencilFormat(framebufferWgpu->getCurrentDepthStencilAttachmentFormat());
                setSampleCount(framebufferWgpu->getCurrentSampleCount());

                // May modify framebuffer size, so invalidate driver uniforms which contain the
                // framebuffer size.
                invalidateDriverUniforms();
                updatePipelineColorMasks();
                updateFrontFace(glState);
                ANGLE_TRY(endRenderPass(webgpu::RenderPassClosureReason::FramebufferBindingChange));
            }
            break;
            case gl::state::DIRTY_BIT_READ_FRAMEBUFFER_BINDING:
                break;
            case gl::state::DIRTY_BIT_SCISSOR_TEST_ENABLED:
                mDirtyBits.set(DIRTY_BIT_SCISSOR);
                break;
            case gl::state::DIRTY_BIT_SCISSOR:
                mDirtyBits.set(DIRTY_BIT_SCISSOR);
                break;
            case gl::state::DIRTY_BIT_VIEWPORT:
                mDirtyBits.set(DIRTY_BIT_VIEWPORT);
                break;
            case gl::state::DIRTY_BIT_DEPTH_RANGE:
                mDirtyBits.set(DIRTY_BIT_VIEWPORT);
                // Driver uniforms include the depth range, which has now changed.
                invalidateDriverUniforms();
                break;
            case gl::state::DIRTY_BIT_BLEND_ENABLED:
            {
                const gl::BlendStateExt &blendStateExt = mState.getBlendStateExt();
                gl::DrawBufferMask enabledMask         = blendStateExt.getEnabledMask();
                for (size_t i = 0; i < blendStateExt.getDrawBufferCount(); i++)
                {
                    if (mRenderPipelineDesc.setBlendEnabled(i, enabledMask.test(i)))
                    {
                        invalidateCurrentRenderPipeline();
                    }
                }
            }
                break;
            case gl::state::DIRTY_BIT_BLEND_COLOR:
                mDirtyBits.set(DIRTY_BIT_BLEND_CONSTANT);
                break;
            case gl::state::DIRTY_BIT_BLEND_FUNCS:
            {
                const gl::BlendStateExt &blendState = mState.getBlendStateExt();
                for (size_t i = 0; i < blendState.getDrawBufferCount(); i++)
                {
                    if (mRenderPipelineDesc.setBlendFuncs(
                            i, gl_wgpu::GetBlendFactor(blendState.getSrcColorIndexed(i)),
                            gl_wgpu::GetBlendFactor(blendState.getDstColorIndexed(i)),
                            gl_wgpu::GetBlendFactor(blendState.getSrcAlphaIndexed(i)),
                            gl_wgpu::GetBlendFactor(blendState.getDstAlphaIndexed(i))))
                    {
                        invalidateCurrentRenderPipeline();
                    }
                }
            }
                break;
            case gl::state::DIRTY_BIT_BLEND_EQUATIONS:
            {
                const gl::BlendStateExt &blendState = mState.getBlendStateExt();
                for (size_t i = 0; i < blendState.getDrawBufferCount(); i++)
                {
                    if (mRenderPipelineDesc.setBlendEquations(
                            i, gl_wgpu::GetBlendEquation(blendState.getEquationColorIndexed(i)),
                            gl_wgpu::GetBlendEquation(blendState.getEquationAlphaIndexed(i))))
                    {
                        invalidateCurrentRenderPipeline();
                    }
                }
            }
                break;
            case gl::state::DIRTY_BIT_COLOR_MASK:
            {
                updatePipelineColorMasks();
            }
            break;
            case gl::state::DIRTY_BIT_SAMPLE_ALPHA_TO_COVERAGE_ENABLED:
                // Driver uniforms include the sample alpha to coverage state.
                invalidateDriverUniforms();
                updatePipelineMultisampleCoverage();
                break;
            case gl::state::DIRTY_BIT_SAMPLE_COVERAGE_ENABLED:
            case gl::state::DIRTY_BIT_SAMPLE_COVERAGE:
                updatePipelineMultisampleCoverage();
                break;
            case gl::state::DIRTY_BIT_SAMPLE_MASK_ENABLED:
                break;
            case gl::state::DIRTY_BIT_SAMPLE_MASK:
                break;
            case gl::state::DIRTY_BIT_DEPTH_TEST_ENABLED:
                // Enabled and func get combined into one state in WebGPU. Only sync it once.
                iter.setLaterBit(gl::state::DIRTY_BIT_DEPTH_FUNC);
                iter.setLaterBit(gl::state::DIRTY_BIT_DEPTH_MASK);
                break;
            case gl::state::DIRTY_BIT_DEPTH_FUNC:
                if (mRenderPipelineDesc.setDepthFunc(
                        gl_wgpu::GetCompareFunc(glState.getDepthStencilState().depthFunc,
                                                glState.getDepthStencilState().depthTest)))
                {
                    invalidateCurrentRenderPipeline();
                }
                break;
            case gl::state::DIRTY_BIT_DEPTH_MASK:
                if (mRenderPipelineDesc.setDepthWriteEnabled(
                        glState.getDepthStencilState().depthTest &&
                        glState.getDepthStencilState().depthMask))
                {
                    invalidateCurrentRenderPipeline();
                }
                break;
            case gl::state::DIRTY_BIT_STENCIL_TEST_ENABLED:
                // Changing the state of stencil test affects both the front and back funcs, which
                // also dirties the stencil reference value (whcih won't be recorded in the render
                // pass while stencil testing is disabled).
                iter.setLaterBit(gl::state::DIRTY_BIT_STENCIL_FUNCS_FRONT);
                iter.setLaterBit(gl::state::DIRTY_BIT_STENCIL_FUNCS_BACK);
                // Disabling the stencil test is partially done by setting the writemask to 0, so it
                // must be marked as dirty as well.
                iter.setLaterBit(gl::state::DIRTY_BIT_STENCIL_WRITEMASK_FRONT);
                break;
            case gl::state::DIRTY_BIT_STENCIL_FUNCS_FRONT:
                if (mRenderPipelineDesc.setStencilFrontFunc(
                        gl_wgpu::GetCompareFunc(glState.getDepthStencilState().stencilFunc,
                                                glState.getDepthStencilState().stencilTest)))
                {
                    invalidateCurrentRenderPipeline();
                }

                if (mRenderPipelineDesc.setStencilReadMask(
                        glState.getDepthStencilState().stencilTest
                            ? glState.getDepthStencilState().stencilMask
                            : 0))
                {
                    invalidateCurrentRenderPipeline();
                }

                mDirtyBits.set(DIRTY_BIT_STENCIL_REF);
                break;
            case gl::state::DIRTY_BIT_STENCIL_FUNCS_BACK:
                if (mRenderPipelineDesc.setStencilBackFunc(
                        gl_wgpu::GetCompareFunc(glState.getDepthStencilState().stencilBackFunc,
                                                glState.getDepthStencilState().stencilTest)))
                {
                    invalidateCurrentRenderPipeline();
                }

                // Stencil back read mask and ref value are ignored here. WebGL and WebGPU do not
                // support separate stencil read masks/write masks/ref values and so this backend
                // sets `noSeparateStencilRefsAndMasks`, which will cause a validation error on draw
                // if the stencil read masks/write masks/ref values differ between the front and the
                // back. See https://registry.khronos.org/webgl/specs/latest/1.0/#6.12 and
                // https://www.w3.org/TR/webgpu/#depth-stencil-state.
                break;
            case gl::state::DIRTY_BIT_STENCIL_OPS_FRONT:
            {
                WGPUStencilOperation failOp =
                    gl_wgpu::GetStencilOp(glState.getDepthStencilState().stencilFail);
                WGPUStencilOperation depthFailOp =
                    gl_wgpu::GetStencilOp(glState.getDepthStencilState().stencilPassDepthFail);
                WGPUStencilOperation passOp =
                    gl_wgpu::GetStencilOp(glState.getDepthStencilState().stencilPassDepthPass);
                if (mRenderPipelineDesc.setStencilFrontOps(failOp, depthFailOp, passOp))
                {
                    invalidateCurrentRenderPipeline();
                }
            }
            break;
            case gl::state::DIRTY_BIT_STENCIL_OPS_BACK:
            {
                WGPUStencilOperation failOp =
                    gl_wgpu::GetStencilOp(glState.getDepthStencilState().stencilBackFail);
                WGPUStencilOperation depthFailOp =
                    gl_wgpu::GetStencilOp(glState.getDepthStencilState().stencilBackPassDepthFail);
                WGPUStencilOperation passOp =
                    gl_wgpu::GetStencilOp(glState.getDepthStencilState().stencilBackPassDepthPass);
                if (mRenderPipelineDesc.setStencilBackOps(failOp, depthFailOp, passOp))
                {
                    invalidateCurrentRenderPipeline();
                }
            }
            break;
            case gl::state::DIRTY_BIT_STENCIL_WRITEMASK_FRONT:
                if (mRenderPipelineDesc.setStencilWriteMask(
                        glState.getDepthStencilState().stencilTest
                            ? glState.getDepthStencilState().stencilWritemask
                            : 0))
                {
                    invalidateCurrentRenderPipeline();
                }
                break;
            case gl::state::DIRTY_BIT_STENCIL_WRITEMASK_BACK:
                // Stencil back write mask is ignored here. WebGL and WebGPU do not support
                // separate stencil read masks/write masks/ref values and so this backend sets
                // `noSeparateStencilRefsAndMasks`, which will cause a validation error on draw if
                // the stencil read masks/write masks/ref values differ between the front and the
                // back. See https://registry.khronos.org/webgl/specs/latest/1.0/#6.12 and
                // https://www.w3.org/TR/webgpu/#depth-stencil-state.
                break;
            case gl::state::DIRTY_BIT_CULL_FACE_ENABLED:
            case gl::state::DIRTY_BIT_CULL_FACE:
                mRenderPipelineDesc.setCullMode(glState.getRasterizerState().cullMode,
                                                glState.getRasterizerState().cullFace);
                invalidateCurrentRenderPipeline();
                break;
            case gl::state::DIRTY_BIT_FRONT_FACE:
                updateFrontFace(glState);
                break;
            case gl::state::DIRTY_BIT_POLYGON_OFFSET_FILL_ENABLED:
            case gl::state::DIRTY_BIT_POLYGON_OFFSET:
                updatePipelineDepthBias();
                break;
            case gl::state::DIRTY_BIT_RASTERIZER_DISCARD_ENABLED:
                break;
            case gl::state::DIRTY_BIT_LINE_WIDTH:
                break;
            case gl::state::DIRTY_BIT_PRIMITIVE_RESTART_ENABLED:
                break;
            case gl::state::DIRTY_BIT_CLEAR_COLOR:
                break;
            case gl::state::DIRTY_BIT_CLEAR_DEPTH:
                break;
            case gl::state::DIRTY_BIT_CLEAR_STENCIL:
                break;
            case gl::state::DIRTY_BIT_UNPACK_STATE:
                break;
            case gl::state::DIRTY_BIT_UNPACK_BUFFER_BINDING:
                break;
            case gl::state::DIRTY_BIT_PACK_STATE:
                break;
            case gl::state::DIRTY_BIT_PACK_BUFFER_BINDING:
                break;
            case gl::state::DIRTY_BIT_DITHER_ENABLED:
                break;
            case gl::state::DIRTY_BIT_RENDERBUFFER_BINDING:
                break;
            case gl::state::DIRTY_BIT_VERTEX_ARRAY_BINDING:
                invalidateVertexInputs();
                invalidateVertexBuffers();
                invalidateIndexBuffer();
                break;
            case gl::state::DIRTY_BIT_DRAW_INDIRECT_BUFFER_BINDING:
                break;
            case gl::state::DIRTY_BIT_DISPATCH_INDIRECT_BUFFER_BINDING:
                break;
            case gl::state::DIRTY_BIT_PROGRAM_BINDING:
            case gl::state::DIRTY_BIT_PROGRAM_EXECUTABLE:
                updatePipelineColorMasks();
                invalidateCurrentRenderPipeline();
                invalidateVertexInputs();
                iter.setLaterBit(gl::state::DIRTY_BIT_TEXTURE_BINDINGS);
                break;
            case gl::state::DIRTY_BIT_SAMPLER_BINDINGS:
                invalidateCurrentTextures();
                break;
            case gl::state::DIRTY_BIT_TEXTURE_BINDINGS:
                invalidateCurrentTextures();
                break;
            case gl::state::DIRTY_BIT_IMAGE_BINDINGS:
                invalidateCurrentTextures();
                break;
            case gl::state::DIRTY_BIT_TRANSFORM_FEEDBACK_BINDING:
                break;
            case gl::state::DIRTY_BIT_UNIFORM_BUFFER_BINDINGS:
                // A uniform buffer binding, a uniform block binding, or the storage of a bound
                // buffer changed.
                mDirtyBits.set(DIRTY_BIT_BIND_GROUPS);
                break;
            case gl::state::DIRTY_BIT_SHADER_STORAGE_BUFFER_BINDING:
                break;
            case gl::state::DIRTY_BIT_ATOMIC_COUNTER_BUFFER_BINDING:
                break;
            case gl::state::DIRTY_BIT_MULTISAMPLING:
                break;
            case gl::state::DIRTY_BIT_SAMPLE_ALPHA_TO_ONE:
                break;
            case gl::state::DIRTY_BIT_FRAMEBUFFER_SRGB_WRITE_CONTROL_MODE:
                break;
            case gl::state::DIRTY_BIT_CURRENT_VALUES:
            {
                const gl::AttributesMask changedValues = glState.getAndResetDirtyCurrentValues();
                mDirtyDefaultAttribValues |= changedValues;
                if ((changedValues & mDefaultAttribs).any())
                {
                    invalidateVertexInputs();
                }
                break;
            }
            case gl::state::DIRTY_BIT_PROVOKING_VERTEX:
                break;
            case gl::state::DIRTY_BIT_SAMPLE_SHADING:
                break;
            case gl::state::DIRTY_BIT_PATCH_VERTICES:
                break;
            case gl::state::DIRTY_BIT_CLIP_CONTROL:
                // Driver uniforms are calculated using the clip control state.
                invalidateDriverUniforms();
                updateFrontFace(glState);
                break;
            case gl::state::DIRTY_BIT_EXTENDED:
            {
                for (size_t extendedDirtyBit : extendedDirtyBits)
                {
                    switch (extendedDirtyBit)
                    {
                        case gl::state::EXTENDED_DIRTY_BIT_CLIP_DISTANCES:
                            // Driver uniforms include the clip distances.
                            invalidateDriverUniforms();
                            break;
                        case gl::state::EXTENDED_DIRTY_BIT_DEPTH_CLAMP_ENABLED:
                            break;
                        case gl::state::EXTENDED_DIRTY_BIT_MIPMAP_GENERATION_HINT:
                            break;
                        case gl::state::EXTENDED_DIRTY_BIT_POLYGON_MODE:
                            break;
                        case gl::state::EXTENDED_DIRTY_BIT_POLYGON_OFFSET_POINT_ENABLED:
                            break;
                        case gl::state::EXTENDED_DIRTY_BIT_POLYGON_OFFSET_LINE_ENABLED:
                            break;
                        case gl::state::EXTENDED_DIRTY_BIT_SHADER_DERIVATIVE_HINT:
                            break;
                        case gl::state::EXTENDED_DIRTY_BIT_SHADING_RATE_QCOM:
                            break;
                        case gl::state::EXTENDED_DIRTY_BIT_SHADING_RATE_EXT:
                            break;
                        case gl::state::EXTENDED_DIRTY_BIT_LOGIC_OP_ENABLED:
                            break;
                        case gl::state::EXTENDED_DIRTY_BIT_LOGIC_OP:
                            break;
                        case gl::state::EXTENDED_DIRTY_BIT_BLEND_ADVANCED_COHERENT:
                            break;
                        case gl::state::EXTENDED_DIRTY_BIT_FETCH_PER_SAMPLE_ENABLED:
                            break;
                        case gl::state::EXTENDED_DIRTY_BIT_VARIABLE_RASTERIZATION_RATE:
                            // ANGLE_variable_rasterization_rate_metal is only supported by the
                            // Metal backend.
                            break;
                        default:
                            UNREACHABLE();
                    }
                }
            }
            break;

            default:
                UNREACHABLE();
                break;
        }
    }

    return angle::Result::Continue;
}

void ContextWgpu::updatePipelineColorMasks()
{
    FramebufferWgpu *framebufferWgpu      = webgpu::GetImpl(mState.getDrawFramebuffer());
    gl::DrawBufferMask enabledDrawBuffers = framebufferWgpu->getState().getEnabledDrawBuffers();

    const gl::ProgramExecutable *executable = mState.getProgramExecutable();
    if (executable)
    {
        enabledDrawBuffers &= executable->getActiveOutputVariablesMask();
    }

    // Draws don't write the alpha of the color buffers without alpha that are stored in formats
    // with alpha, which is 1 (OpenGL ES 3.0 section 4.1), as clears and robust resource
    // initialization set it. So blends read a destination alpha of 1.
    const gl::DrawBufferMask emulatedAlphaAttachments =
        framebufferWgpu->getEmulatedAlphaAttachmentMask();

    bool changed = false;

    const gl::BlendStateExt &blendStateExt = mState.getBlendStateExt();
    for (size_t i = 0; i < blendStateExt.getDrawBufferCount(); i++)
    {
        // Disabled/inactive draw buffers have their color mask set to 0.
        bool r = 0, g = 0, b = 0, a = 0;
        if (enabledDrawBuffers.test(i))
        {
            blendStateExt.getColorMaskIndexed(i, &r, &g, &b, &a);
            a = a && !emulatedAlphaAttachments.test(i);
        }
        changed = mRenderPipelineDesc.setColorWriteMask(i, r, g, b, a) || changed;
    }

    if (changed)
    {
        invalidateCurrentRenderPipeline();
    }
}

void ContextWgpu::updatePipelineDepthBias()
{
    // The OpenGL ES 3.0 specification, section 3.6.2: with POLYGON_OFFSET_FILL enabled, the depth
    // of the fragments of a polygon is offset by factor * m + units * r, where m is the maximum
    // depth slope of the polygon and r is the minimum resolvable difference of the depth buffer.
    // WebGPU applies depthBiasSlopeScale * m + depthBias * r, with r of the format of the depth
    // attachment, to the triangles only, like OpenGL ES, which has no polygon offset of points and
    // lines. depthBias is an integer, so units is rounded to the nearest integer.
    const gl::RasterizerState &rasterState = mState.getRasterizerState();
    int32_t depthBias                      = 0;
    float depthBiasSlopeScale              = 0.0f;
    float depthBiasClamp                   = 0.0f;
    if (rasterState.polygonOffsetFill)
    {
        // WebGPU requires finite values. Infinities become the largest finite values.
        auto finite = [](float value) {
            return std::isnan(value) ? 0.0f
                                     : std::clamp(value, std::numeric_limits<float>::lowest(),
                                                  std::numeric_limits<float>::max());
        };
        depthBias           = static_cast<int32_t>(std::clamp<double>(
            std::round(finite(rasterState.polygonOffsetUnits)), std::numeric_limits<int32_t>::min(),
            std::numeric_limits<int32_t>::max()));
        depthBiasSlopeScale = finite(rasterState.polygonOffsetFactor);
        // EXT_polygon_offset_clamp. 0 is no clamp in both APIs.
        depthBiasClamp = finite(rasterState.polygonOffsetClamp);
    }
    if (mRenderPipelineDesc.setDepthBias(depthBias, depthBiasSlopeScale, depthBiasClamp))
    {
        invalidateCurrentRenderPipeline();
    }
}

void ContextWgpu::updateFrontFace(const gl::State &glState)
{
    // Inverts when the vertex shader negates gl_Position.y, which reverses the triangle winding.
    FramebufferWgpu *framebufferWgpu = webgpu::GetImpl(glState.getDrawFramebuffer());
    const bool upperLeftOrigin       = glState.getClipOrigin() == gl::ClipOrigin::UpperLeft;
    const bool invert                = framebufferWgpu->getFlipY() == upperLeftOrigin;
    GLenum frontFace                 = glState.getRasterizerState().frontFace;
    if (invert)
    {
        frontFace = frontFace == GL_CCW ? GL_CW : GL_CCW;
    }
    mRenderPipelineDesc.setFrontFace(frontFace);
    invalidateCurrentRenderPipeline();
}

GLint ContextWgpu::getGPUDisjoint()
{
    return 0;
}

GLint64 ContextWgpu::getTimestamp()
{
    return 0;
}

angle::Result ContextWgpu::onUnMakeCurrent(const gl::Context *context)
{
    // EGL flushes the context that stops being current, so that its work is ordered before the
    // work of the next context on the shared surfaces and objects.
    angle::Result result = flush(webgpu::RenderPassClosureReason::GLFlush);
    // A lost context is still released, so that it can be destroyed. It reports the loss through
    // GL_CONTEXT_LOST and its reset status.
    return context->isContextLost() ? angle::Result::Continue : result;
}

angle::Result ContextWgpu::onMakeCurrent(const gl::Context *context)
{
    return angle::Result::Continue;
}

gl::Caps ContextWgpu::getNativeCaps() const
{
    return mDisplay->getGLCaps();
}

const gl::TextureCapsMap &ContextWgpu::getNativeTextureCaps() const
{
    return mDisplay->getGLTextureCaps();
}

const gl::Extensions &ContextWgpu::getNativeExtensions() const
{
    return mDisplay->getGLExtensions();
}

const gl::Limitations &ContextWgpu::getNativeLimitations() const
{
    return mDisplay->getGLLimitations();
}

const ShPixelLocalStorageOptions &ContextWgpu::getNativePixelLocalStorageOptions() const
{
    return mDisplay->getPLSOptions();
}

const angle::PerfMonitorCounterGroupsInfo &ContextWgpu::getPerfMonitorCountersInfo() const
{
    return mPerfMonitorCountersInfo;
}

const angle::PerfMonitorCounterGroups &ContextWgpu::getPerfMonitorCounters()
{
    const webgpu::PerfCounters &perfCounters = webgpu::GetPerfCounters();
    angle::PerfMonitorCounters &counters     = mPerfMonitorCounters[0].counters;
    size_t counterIndex                      = 0;
#define ANGLE_UPDATE_WGPU_PERF_MONITOR_COUNTER(COUNTER)                          \
    ASSERT(mPerfMonitorCountersInfo[0].counters[counterIndex].name == #COUNTER); \
    counters[counterIndex++].value = perfCounters.COUNTER.load();
    ANGLE_WGPU_PERF_COUNTERS_X(ANGLE_UPDATE_WGPU_PERF_MONITOR_COUNTER)
#undef ANGLE_UPDATE_WGPU_PERF_MONITOR_COUNTER
    return mPerfMonitorCounters;
}

CompilerImpl *ContextWgpu::createCompiler()
{
    return new CompilerWgpu();
}

ShaderImpl *ContextWgpu::createShader(const gl::ShaderState &data)
{
    return new ShaderWgpu(data);
}

ProgramImpl *ContextWgpu::createProgram(const gl::ProgramState &data)
{
    return new ProgramWgpu(data);
}

ProgramExecutableImpl *ContextWgpu::createProgramExecutable(const gl::ProgramExecutable *executable)
{
    return new ProgramExecutableWgpu(executable);
}

FramebufferImpl *ContextWgpu::createFramebuffer(const gl::FramebufferState &data)
{
    return new FramebufferWgpu(data);
}

TextureImpl *ContextWgpu::createTexture(const gl::TextureState &state)
{
    return new TextureWgpu(state);
}

RenderbufferImpl *ContextWgpu::createRenderbuffer(const gl::RenderbufferState &state)
{
    return new RenderbufferWgpu(state);
}

BufferImpl *ContextWgpu::createBuffer(const gl::BufferState &state)
{
    return new BufferWgpu(state);
}

VertexArrayImpl *ContextWgpu::createVertexArray(const gl::VertexArrayState &data,
                                                const gl::VertexArrayBuffers &vertexArrayBuffers)
{
    return new VertexArrayWgpu(data, vertexArrayBuffers);
}

QueryImpl *ContextWgpu::createQuery(gl::QueryType type)
{
    return new QueryWgpu(type);
}

FenceNVImpl *ContextWgpu::createFenceNV()
{
    return new FenceNVWgpu();
}

SyncImpl *ContextWgpu::createSync()
{
    return new SyncWgpu();
}

TransformFeedbackImpl *ContextWgpu::createTransformFeedback(const gl::TransformFeedbackState &state)
{
    return new TransformFeedbackWgpu(state);
}

SamplerImpl *ContextWgpu::createSampler(const gl::SamplerState &state)
{
    return new SamplerWgpu(state);
}

ProgramPipelineImpl *ContextWgpu::createProgramPipeline(const gl::ProgramPipelineState &state)
{
    return new ProgramPipelineWgpu(state);
}

MemoryObjectImpl *ContextWgpu::createMemoryObject()
{
    UNREACHABLE();
    return nullptr;
}

SemaphoreImpl *ContextWgpu::createSemaphore()
{
    UNREACHABLE();
    return nullptr;
}

angle::Result ContextWgpu::dispatchCompute(const gl::Context *context,
                                           GLuint numGroupsX,
                                           GLuint numGroupsY,
                                           GLuint numGroupsZ)
{
    return angle::Result::Continue;
}

angle::Result ContextWgpu::dispatchComputeIndirect(const gl::Context *context, GLintptr indirect)
{
    return angle::Result::Continue;
}

angle::Result ContextWgpu::memoryBarrier(const gl::Context *context, GLbitfield barriers)
{
    return angle::Result::Continue;
}

angle::Result ContextWgpu::memoryBarrierByRegion(const gl::Context *context, GLbitfield barriers)
{
    return angle::Result::Continue;
}

void ContextWgpu::handleError(GLenum errorCode,
                              const char *message,
                              const char *file,
                              const char *function,
                              unsigned int line)
{
    std::stringstream errorStream;
    errorStream << "Internal Wgpu back-end error: " << message << ".";
    mErrors->handleError(errorCode, errorStream.str().c_str(), file, function, line);
}

void ContextWgpu::handleWgpuError()
{
    if (mDisplay->checkDeviceLost())
    {
        handleDeviceLost();
        return;
    }
    handleError(GL_INVALID_OPERATION, "Internal WebGPU error", "", "", 0);
}

angle::Result ContextWgpu::checkDeviceLost()
{
    if (!mDisplay->checkDeviceLost())
    {
        return angle::Result::Continue;
    }
    handleDeviceLost();
    return angle::Result::Stop;
}

void ContextWgpu::handleDeviceLost()
{
    // The context that sees the loss is lost at once. The other contexts of the display are lost
    // when they ask for the reset status, or see the loss themselves.
    mErrors->markContextLost(gl::GraphicsResetStatus::UnknownContextReset);
    handleError(GL_CONTEXT_LOST, "The WebGPU device is lost", "", "", 0);
}

angle::Result ContextWgpu::startRenderPass(const webgpu::PackedRenderPassDescriptor &desc)
{
    ASSERT(!hasActiveRenderPass());
    ASSERT(!mCommandBuffer.hasCommands());

    // The render pass begins in the command encoder when it ends (endRenderPass()).
    mRenderPassDesc                 = desc;
    mRenderPassSerial               = AllocateRenderPassSerial();
    mRenderPassHasOcclusionQuerySet = mOcclusionQuerySet != nullptr;
    mDirtyBits |= mNewRenderPassDirtyBits;

    return angle::Result::Continue;
}

angle::Result ContextWgpu::endRenderPass(webgpu::RenderPassClosureReason closureReason)
{
    if (hasActiveRenderPass())
    {
        const DawnProcTable *wgpu = webgpu::GetProcs(this);

        const char *reasonText = kRenderPassClosureReason[closureReason];
        ASSERT(reasonText);

        if (mOcclusionQueryActiveInRenderPass)
        {
            mCommandBuffer.endOcclusionQuery();
            mOcclusionQueryActiveInRenderPass = false;
        }

        // A render pass with no command that loads and stores all its attachments does nothing.
        if (mCommandBuffer.hasCommands() || !webgpu::IsLoadStoreOnlyRenderPass(*mRenderPassDesc))
        {
            ensureCommandEncoderCreated();
            webgpu::RenderPassEncoderHandle renderPass = webgpu::CreateRenderPass(
                wgpu, mCurrentCommandEncoder, *mRenderPassDesc,
                mRenderPassHasOcclusionQuerySet ? mOcclusionQuerySet : webgpu::QuerySetHandle());

            if (mCommandBuffer.hasCommands())
            {
                ANGLE_WGPU_SCOPED_DEBUG_TRY(this, mCommandBuffer.recordCommands(wgpu, renderPass));
                mCommandBuffer.clear();
            }

            wgpu->renderPassEncoderEnd(renderPass.get());
        }
        mRenderPassDesc.reset();

        resolveRenderPassOcclusionQueries();
    }

    mDirtyBits.set(DIRTY_BIT_RENDER_PASS);
    mDrawsContinueRenderPass = false;

    return angle::Result::Continue;
}

angle::Result ContextWgpu::setupDraw(const gl::Context *context,
                                     gl::PrimitiveMode mode,
                                     GLint firstVertexOrInvalid,
                                     GLsizei vertexOrIndexCount,
                                     GLsizei instanceCount,
                                     gl::DrawElementsType indexTypeOrInvalid,
                                     const void *indices,
                                     GLint baseVertex,
                                     uint32_t *outFirstIndex,
                                     uint32_t *indexCountOut)
{
    gl::DrawElementsType dstIndexTypeOrInvalid = indexTypeOrInvalid;
    if ((mode == gl::PrimitiveMode::LineLoop || mode == gl::PrimitiveMode::TriangleFan) &&
        dstIndexTypeOrInvalid == gl::DrawElementsType::InvalidEnum)
    {
        if (vertexOrIndexCount >= std::numeric_limits<unsigned short>::max())
        {
            dstIndexTypeOrInvalid = gl::DrawElementsType::UnsignedInt;
        }
        else
        {
            dstIndexTypeOrInvalid = gl::DrawElementsType::UnsignedShort;
        }
    }

    if (mRenderPipelineDesc.setPrimitiveMode(mode, dstIndexTypeOrInvalid))
    {
        invalidateCurrentRenderPipeline();
    }

    ProgramExecutableWgpu *executableWgpu = webgpu::GetImpl(mState.getProgramExecutable());
    if (mDirtyBits.test(DIRTY_BIT_TEXTURES))
    {
        ANGLE_TRY(updateActiveTextures(context));
    }
    if (executableWgpu->checkDirtyUniforms())
    {
        mDirtyBits.set(DIRTY_BIT_BIND_GROUPS);
    }

    if (mVertexInputsDirty)
    {
        ANGLE_TRY(updateVertexInputs());
    }

    const void *adjustedIndicesPtr = indices;
    // Streaming is also needed when client arrays are disabled, for indices and attributes that
    // WebGPU cannot read from their buffers. Pass in original indexTypeOrInvalid into
    // syncClientArrays because the method will need to determine if the original draw call was a
    // DrawElements or DrawArrays call. Primitive restart applies only to DrawElements calls.
    VertexArrayWgpu *vertexArrayWgpu   = GetImplAs<VertexArrayWgpu>(mState.getVertexArray());
    const bool primitiveRestartEnabled = mState.isPrimitiveRestartEnabled() &&
                                         indexTypeOrInvalid != gl::DrawElementsType::InvalidEnum;
    ANGLE_TRY(vertexArrayWgpu->syncClientArrays(
        context, mode, firstVertexOrInvalid, vertexOrIndexCount, instanceCount, indexTypeOrInvalid,
        indices, baseVertex, primitiveRestartEnabled, &adjustedIndicesPtr, indexCountOut));
    if (*indexCountOut == 0)
    {
        // The emulated primitives have no indices, so the draw is a no-op, and the index buffer
        // may not exist. Leave the state dirty for the next draw.
        return angle::Result::Continue;
    }

    bool reAddDirtyIndexBufferBit = false;
    if (dstIndexTypeOrInvalid != gl::DrawElementsType::InvalidEnum)
    {
        *outFirstIndex =
            gl_wgpu::GetFirstIndexForDrawCall(dstIndexTypeOrInvalid, adjustedIndicesPtr);
        if (mCurrentIndexBufferType != dstIndexTypeOrInvalid)
        {
            invalidateIndexBuffer();
        }
    }

    if (mOcclusionQueryActive && !mOcclusionQueryActiveInRenderPass && hasActiveRenderPass() &&
        !canBeginOcclusionQueryInRenderPass())
    {
        // The render pass began before the occlusion query set was created, or it has no occlusion
        // query left. The next one is begun below.
        ANGLE_TRY(endRenderPass(webgpu::RenderPassClosureReason::OcclusionQueryBegin));
    }

    if (mDirtyBits.any())
    {
        for (DirtyBits::Iterator dirtyBitIter = mDirtyBits.begin();
             dirtyBitIter != mDirtyBits.end(); ++dirtyBitIter)
        {
            size_t dirtyBit = *dirtyBitIter;
            switch (dirtyBit)
            {
                case DIRTY_BIT_RENDER_PIPELINE_DESC:
                    ANGLE_TRY(handleDirtyRenderPipelineDesc(&dirtyBitIter));
                    break;

                case DIRTY_BIT_RENDER_PASS:
                    ANGLE_TRY(handleDirtyRenderPass(&dirtyBitIter));
                    break;

                case DIRTY_BIT_RENDER_PIPELINE_BINDING:
                    ANGLE_TRY(handleDirtyRenderPipelineBinding(&dirtyBitIter));
                    break;

                case DIRTY_BIT_VIEWPORT:
                    ANGLE_TRY(handleDirtyViewport(&dirtyBitIter));
                    break;

                case DIRTY_BIT_SCISSOR:
                    ANGLE_TRY(handleDirtyScissor(&dirtyBitIter));
                    break;

                case DIRTY_BIT_STENCIL_REF:
                    ANGLE_TRY(handleDirtyStencilRef(&dirtyBitIter));
                    break;

                case DIRTY_BIT_BLEND_CONSTANT:
                    ANGLE_TRY(handleDirtyBlendConstant(&dirtyBitIter));
                    break;

                case DIRTY_BIT_VERTEX_BUFFERS:
                    ANGLE_TRY(handleDirtyVertexBuffers(mDirtyVertexBuffers, &dirtyBitIter));
                    mDirtyVertexBuffers.reset();
                    break;

                case DIRTY_BIT_INDEX_BUFFER:
                    if (dstIndexTypeOrInvalid != gl::DrawElementsType::InvalidEnum)
                    {
                        ANGLE_TRY(handleDirtyIndexBuffer(dstIndexTypeOrInvalid, &dirtyBitIter));
                    }
                    else
                    {
                        // If this is not an indexed draw call, don't sync the index buffer. Save it
                        // for a future indexed draw call when we know what index type to use
                        reAddDirtyIndexBufferBit = true;
                    }
                    break;
                case DIRTY_BIT_TEXTURES:
                    ANGLE_TRY(handleDirtyTextures(&dirtyBitIter));
                    break;
                case DIRTY_BIT_DRIVER_UNIFORMS:
                    ANGLE_TRY(handleDirtyDriverUniforms(&dirtyBitIter));
                    break;
                case DIRTY_BIT_BIND_GROUPS:
                    ANGLE_TRY(handleDirtyBindGroups(&dirtyBitIter));
                    break;
                default:
                    UNREACHABLE();
                    break;
            }
        }

        mDirtyBits.reset();
        if (reAddDirtyIndexBufferBit)
        {
            // Re-add the index buffer dirty bit for a future indexed draw call.
            mDirtyBits.set(DIRTY_BIT_INDEX_BUFFER);
        }
    }

    // Clears and the draw calls of the back end do not go through here, so they are not counted.
    if (mOcclusionQueryActive && !mOcclusionQueryActiveInRenderPass)
    {
        ANGLE_TRY(beginOcclusionQueryInRenderPass());
    }

    return angle::Result::Continue;
}

angle::Result ContextWgpu::onOcclusionQueryBegin()
{
    ASSERT(!mOcclusionQueryActive);
    ASSERT(!mOcclusionQueryActiveInRenderPass);

    if (!mOcclusionQuerySet)
    {
        const DawnProcTable *wgpu = webgpu::GetProcs(this);

        WGPUQuerySetDescriptor querySetDesc = WGPU_QUERY_SET_DESCRIPTOR_INIT;
        querySetDesc.type                   = WGPUQueryType_Occlusion;
        querySetDesc.count                  = kOcclusionQueryCount;
        mOcclusionQuerySet                  = webgpu::QuerySetHandle::Acquire(
            wgpu, wgpu->deviceCreateQuerySet(getDevice().get(), &querySetDesc));

        WGPUBufferDescriptor resolveBufferDesc = WGPU_BUFFER_DESCRIPTOR_INIT;
        resolveBufferDesc.size                 = kOcclusionQueryCount * sizeof(uint64_t);
        resolveBufferDesc.usage      = WGPUBufferUsage_QueryResolve | WGPUBufferUsage_CopySrc;
        webgpu::GetPerfCounters().buffers++;
        mOcclusionQueryResolveBuffer = webgpu::BufferHandle::Acquire(
            wgpu, wgpu->deviceCreateBuffer(getDevice().get(), &resolveBufferDesc));
    }

    // The query is begun in a render pass at the first draw call that it counts.
    mOcclusionQueryActive = true;
    return angle::Result::Continue;
}

void ContextWgpu::onOcclusionQueryEnd()
{
    ASSERT(mOcclusionQueryActive);

    // The results of the render pass are resolved when it ends.
    if (mOcclusionQueryActiveInRenderPass)
    {
        mCommandBuffer.endOcclusionQuery();
        mOcclusionQueryActiveInRenderPass = false;
    }
    mOcclusionQueryActive = false;
}

bool ContextWgpu::canBeginOcclusionQueryInRenderPass() const
{
    return hasActiveRenderPass() && mRenderPassHasOcclusionQuerySet &&
           mRenderPassOcclusionQueryCount < kOcclusionQueryCount;
}

angle::Result ContextWgpu::beginOcclusionQueryInRenderPass()
{
    ASSERT(canBeginOcclusionQueryInRenderPass());

    gl::Query *query = mState.getActiveQuery(gl::QueryType::AnySamples);
    if (query == nullptr)
    {
        query = mState.getActiveQuery(gl::QueryType::AnySamplesConservative);
    }
    ASSERT(query);

    if (!mRenderPassOcclusionQueryResults)
    {
        mRenderPassOcclusionQueryResults = std::make_shared<webgpu::OcclusionQueryResults>();
    }
    const uint32_t queryIndex = mRenderPassOcclusionQueryCount++;
    webgpu::GetImpl(query)->addRenderPassResult(this, mRenderPassOcclusionQueryResults, queryIndex);
    mCommandBuffer.beginOcclusionQuery(queryIndex);
    mOcclusionQueryActiveInRenderPass = true;

    return angle::Result::Continue;
}

void ContextWgpu::resolveRenderPassOcclusionQueries()
{
    ASSERT(!hasActiveRenderPass());
    if (mRenderPassOcclusionQueryCount == 0)
    {
        return;
    }

    const DawnProcTable *wgpu = webgpu::GetProcs(this);
    wgpu->commandEncoderResolveQuerySet(mCurrentCommandEncoder.get(), mOcclusionQuerySet.get(), 0,
                                        mRenderPassOcclusionQueryCount,
                                        mOcclusionQueryResolveBuffer.get(), 0);
    mRenderPassOcclusionQueryResults->recordCopy(
        this, mCurrentCommandEncoder, mOcclusionQueryResolveBuffer, mRenderPassOcclusionQueryCount);

    mRenderPassOcclusionQueryCount = 0;
    mRenderPassOcclusionQueryResults.reset();
}

angle::Result ContextWgpu::updateVertexInputs()
{
    const gl::ProgramExecutable *executable = mState.getProgramExecutable();
    ASSERT(executable);
    const gl::AttributesMask activeAttribs  = executable->getActiveAttribLocationsMask();
    const gl::ComponentTypeMask attribTypes = executable->getAttributesTypeMask();
    VertexArrayWgpu *vertexArrayWgpu        = GetImplAs<VertexArrayWgpu>(mState.getVertexArray());

    // An active attribute reads its vertex attribute array if that is enabled, and else its
    // current value. The pipeline has no attribute for an inactive one, even if its array is
    // enabled, so that the draw calls do not need a vertex buffer for it. The vertex array's
    // attributes are in the slots 0 to slotCount - 1, and the current values in one slot after
    // them.
    const gl::AttributesMask defaultAttribs =
        activeAttribs & ~mState.getVertexArray()->getEnabledAttributesMask();
    size_t slotCount = 0;
    ANGLE_TRY(vertexArrayWgpu->updateVertexBufferSlots(this, activeAttribs,
                                                       defaultAttribs.any() ? 1 : 0, &slotCount));

    if (defaultAttribs.any())
    {
        mDefaultAttribSlot = slotCount++;
        if ((defaultAttribs & mDirtyDefaultAttribValues).any() || mDefaultAttribBuffer.empty())
        {
            const std::vector<gl::VertexAttribCurrentValueData> &currentValues =
                mState.getVertexAttribCurrentValues();
            constexpr size_t kBufferSize = kDefaultAttribValueSize * gl::MAX_VERTEX_ATTRIBS;
            static_assert(sizeof(gl::VertexAttribCurrentValueData::Values) ==
                          kDefaultAttribValueSize);
            webgpu::BufferHelper buffer;
            ANGLE_TRY(buffer.initBuffer(getProcs(), getDevice(), kBufferSize,
                                        WGPUBufferUsage_Vertex, webgpu::MapAtCreation::Yes));
            angle::Span<uint8_t> data = buffer.getMapWritePointer(0, kBufferSize);
            for (size_t attribIndex = 0; attribIndex < currentValues.size(); ++attribIndex)
            {
                data.subspan(attribIndex * kDefaultAttribValueSize, kDefaultAttribValueSize)
                    .copy_from(angle::byte_span_from_ref(currentValues[attribIndex].Values));
            }
            ANGLE_TRY(buffer.unmap());
            mDefaultAttribBuffer = buffer.slice();
            mDirtyDefaultAttribValues.reset();
        }
    }

    for (size_t attribIndex = 0; attribIndex < gl::MAX_VERTEX_ATTRIBS; ++attribIndex)
    {
        webgpu::PackedVertexAttribute attrib = vertexArrayWgpu->getVertexAttribute(attribIndex);
        if (defaultAttribs[attribIndex])
        {
            // The format only needs to have the component type of the shader input. Array
            // stride 0 makes all the vertices read the same value.
            WGPUVertexFormat format = WGPUVertexFormat_Float32x4;
            switch (gl::GetComponentTypeMask(attribTypes, attribIndex))
            {
                case gl::ComponentType::Int:
                    format = WGPUVertexFormat_Sint32x4;
                    break;
                case gl::ComponentType::UnsignedInt:
                    format = WGPUVertexFormat_Uint32x4;
                    break;
                default:
                    break;
            }
            attrib = {};
            SetBitField(attrib.enabled, true);
            SetBitField(attrib.format, format);
            SetBitField(attrib.shaderLocation, attribIndex);
            SetBitField(attrib.bufferSlot, mDefaultAttribSlot);
            SetBitField(attrib.offset, attribIndex * kDefaultAttribValueSize);
            SetBitField(attrib.stride, 0);
        }
        if (mRenderPipelineDesc.setVertexAttribute(attribIndex, attrib))
        {
            invalidateCurrentRenderPipeline();
        }
    }

    mDefaultAttribs = defaultAttribs;
    mUsedVertexBufferSlots.reset();
    for (size_t slot = 0; slot < slotCount; ++slot)
    {
        mUsedVertexBufferSlots.set(slot);
    }
    // The slots may hold other buffers than before, so bind them all again.
    invalidateVertexBuffers();
    mVertexInputsDirty = false;
    return angle::Result::Continue;
}

angle::Result ContextWgpu::handleDirtyRenderPipelineDesc(DirtyBits::Iterator *dirtyBitsIterator)
{
    ASSERT(mState.getProgramExecutable() != nullptr);
    ProgramExecutableWgpu *executable = webgpu::GetImpl(mState.getProgramExecutable());
    ASSERT(executable);

    webgpu::RenderPipelineHandle previousPipeline = std::move(mCurrentGraphicsPipeline);
    ANGLE_TRY(executable->getRenderPipeline(this, mRenderPipelineDesc, &mCurrentGraphicsPipeline));
    if (mCurrentGraphicsPipeline != previousPipeline)
    {
        dirtyBitsIterator->setLaterBit(DIRTY_BIT_RENDER_PIPELINE_BINDING);
    }

    return angle::Result::Continue;
}

angle::Result ContextWgpu::handleDirtyRenderPipelineBinding(DirtyBits::Iterator *dirtyBitsIterator)
{
    ASSERT(mCurrentGraphicsPipeline);
    mCommandBuffer.setPipeline(mCurrentGraphicsPipeline);
    return angle::Result::Continue;
}

angle::Result ContextWgpu::handleDirtyViewport(DirtyBits::Iterator *dirtyBitsIterator)
{
    const gl::Framebuffer *framebuffer = mState.getDrawFramebuffer();
    const gl::Extents &framebufferSize = framebuffer->getExtents();
    const gl::Rectangle framebufferRect(0, 0, framebufferSize.width, framebufferSize.height);

    FramebufferWgpu *drawFramebufferWgpu = webgpu::GetImpl(framebuffer);
    const gl::Rectangle viewport         = GetWgpuViewport(
        mState.getViewport(), framebufferSize.height, drawFramebufferWgpu->getFlipY(),
        LimitToInt(getDisplay()->getLimitsWgpu().maxTextureDimension2D));

    float depthMin = mState.getNearPlane();
    float depthMax = mState.getFarPlane();

    // This clamping should be done by the front end. WebGPU requires values in this range.
    ASSERT(depthMin >= 0 && depthMin <= 1);
    ASSERT(depthMax >= 0 && depthMax <= 1);

    // WebGPU requires that the maxDepth is at least minDepth. WebGL requires the same but core GL
    // ES does not. Swap an inverted depth range here; the vertex shader compensates by flipping
    // gl_Position.z when the driver uniform depth range has near > far.
    if (depthMin > depthMax)
    {
        std::swap(depthMin, depthMax);
    }

    bool isDefaultViewport = (viewport == framebufferRect) && depthMin == 0 && depthMax == 1;
    if (isDefaultViewport && !mCommandBuffer.hasSetViewportCommand())
    {
        // Each render pass has a default viewport set equal to the size of the render targets. We
        // can skip setting the viewport.
        return angle::Result::Continue;
    }

    ASSERT(mCurrentGraphicsPipeline);
    mCommandBuffer.setViewport(viewport.x, viewport.y, viewport.width, viewport.height, depthMin,
                               depthMax);

    return angle::Result::Continue;
}

angle::Result ContextWgpu::handleDirtyScissor(DirtyBits::Iterator *dirtyBitsIterator)
{
    const gl::Framebuffer *framebuffer = mState.getDrawFramebuffer();
    const gl::Extents &framebufferSize = framebuffer->getExtents();
    const gl::Rectangle framebufferRect(0, 0, framebufferSize.width, framebufferSize.height);

    gl::Rectangle clampedScissor = ClipRectToScissor(mState, framebufferRect, false);

    bool isDefaultScissor = clampedScissor == framebufferRect;
    if (isDefaultScissor && !mCommandBuffer.hasSetScissorCommand())
    {
        // Each render pass has a default scissor set equal to the size of the render targets. We
        // can skip setting the scissor.
        return angle::Result::Continue;
    }

    FramebufferWgpu *framebufferWgpu = webgpu::GetImpl(framebuffer);
    if (framebufferWgpu->getFlipY())
    {
        clampedScissor.y = framebufferWgpu->getState().getDimensions().height - clampedScissor.y -
                           clampedScissor.height;
    }

    ASSERT(mCurrentGraphicsPipeline);
    mCommandBuffer.setScissorRect(clampedScissor.x, clampedScissor.y, clampedScissor.width,
                                  clampedScissor.height);
    return angle::Result::Continue;
}

angle::Result ContextWgpu::handleDirtyStencilRef(DirtyBits::Iterator *dirtyBitsIterator)
{
    if (!mState.getDepthStencilState().stencilTest)
    {
        // The stencil ref doesn't matter when stencil testing is disabled.
        return angle::Result::Continue;
    }

    const int refVal = mState.getStencilRef();

    // This backend sets `noSeparateStencilRefsAndMasks`, and WebGPU does not
    // support different ref values for front and back.
    ASSERT(refVal == mState.getStencilBackRef());

    const bool isDefaultStencilValue = refVal == 0;
    if (!mCommandBuffer.hasSetStencilRefCommand() && isDefaultStencilValue)
    {
        // Each render pass has a default stencil reference set to zero. We can skip setting it.
        return angle::Result::Continue;
    }

    mCommandBuffer.setStencilReference(mState.getStencilRef());
    return angle::Result::Continue;
}

angle::Result ContextWgpu::handleDirtyBlendConstant(DirtyBits::Iterator *dirtyBitsIterator)
{
    const gl::ColorF &blendColor = mState.getBlendColor();

    bool isDefaultBlendConstant = blendColor.red == 0 && blendColor.green == 0 &&
                                  blendColor.blue == 0 && blendColor.alpha == 0;
    if (isDefaultBlendConstant && !mCommandBuffer.hasSetBlendConstantCommand())
    {
        // Each render pass has a default blend constant set to all zeroes. We can skip setting it.
        return angle::Result::Continue;
    }

    ASSERT(mCurrentGraphicsPipeline);
    mCommandBuffer.setBlendConstant(blendColor.red, blendColor.green, blendColor.blue,
                                    blendColor.alpha);
    return angle::Result::Continue;
}

angle::Result ContextWgpu::handleDirtyRenderPass(DirtyBits::Iterator *dirtyBitsIterator)
{
    // A clear may have started the render pass of the draw framebuffer, for the draws to continue.
    if (mDrawsContinueRenderPass)
    {
        ASSERT(hasActiveRenderPass());
        mDrawsContinueRenderPass = false;
    }
    else
    {
        FramebufferWgpu *drawFramebufferWgpu = webgpu::GetImpl(mState.getDrawFramebuffer());
        ANGLE_TRY(drawFramebufferWgpu->startNewRenderPass(this));
    }
    dirtyBitsIterator->setLaterBits(mNewRenderPassDirtyBits);
    mDirtyVertexBuffers = mUsedVertexBufferSlots;
    return angle::Result::Continue;
}

angle::Result ContextWgpu::handleDirtyVertexBuffers(const gl::AttributesMask &slots,
                                                    DirtyBits::Iterator *dirtyBitsIterator)
{
    VertexArrayWgpu *vertexArrayWgpu = GetImplAs<VertexArrayWgpu>(mState.getVertexArray());
    for (size_t slot : slots)
    {
        if (mDefaultAttribs.any() && slot == mDefaultAttribSlot)
        {
            ASSERT(!mDefaultAttribBuffer.empty());
            mCommandBuffer.setVertexBuffer(static_cast<uint32_t>(slot), mDefaultAttribBuffer);
            continue;
        }
        const VertexBufferWithOffset &buffer = vertexArrayWgpu->getVertexBuffer(slot);
        ASSERT(buffer.buffer);
        if (buffer.buffer->getMappedState())
        {
            ANGLE_TRY(buffer.buffer->unmap());
        }
        buffer.buffer->markUsedByUnsubmittedCommands(this);
        // The attribute offset is not validated against the buffer size in non-robust contexts.
        // Clamp to bind an empty range instead.
        webgpu::BufferSlice bufferSlice = buffer.buffer->slice();
        mCommandBuffer.setVertexBuffer(
            static_cast<uint32_t>(slot),
            bufferSlice.subslice(std::min<uint64_t>(buffer.offset, bufferSlice.size())));
    }
    return angle::Result::Continue;
}

angle::Result ContextWgpu::handleDirtyIndexBuffer(gl::DrawElementsType indexType,
                                                  DirtyBits::Iterator *dirtyBitsIterator)
{
    VertexArrayWgpu *vertexArrayWgpu = GetImplAs<VertexArrayWgpu>(mState.getVertexArray());
    webgpu::BufferHelper *buffer     = vertexArrayWgpu->getIndexBuffer();
    ASSERT(buffer);
    if (buffer->getMappedState())
    {
        ANGLE_TRY(buffer->unmap());
    }
    buffer->markUsedByUnsubmittedCommands(this);
    mCommandBuffer.setIndexBuffer(buffer->slice(),
                                  static_cast<WGPUIndexFormat>(gl_wgpu::GetIndexFormat(indexType)));
    mCurrentIndexBufferType = indexType;
    return angle::Result::Continue;
}

angle::Result ContextWgpu::updateActiveTextures(const gl::Context *context)
{
    const gl::ProgramExecutable *executable        = mState.getProgramExecutable();
    const gl::ActiveTexturesCache &textures        = mState.getActiveTexturesCache();
    const gl::ActiveTextureTypeArray &textureTypes = executable->getActiveSamplerTypes();

    mActiveTextures.fill(nullptr);
    for (size_t textureUnit : executable->getActiveSamplersMask())
    {
        gl::Texture *texture = textures[textureUnit];
        if (!texture)
        {
            // The texture is incomplete. OpenGL ES 3.0 sections 2.12.9.4 and 3.9.2.1: texture
            // lookups of an incomplete texture return (0, 0, 0, 1) for a non-shadow sampler.
            // Shadow samplers and multisampled textures aren't supported, so their incomplete
            // textures aren't created.
            const gl::TextureType textureType = textureTypes[textureUnit];
            const gl::SamplerFormat samplerFormat =
                executable->getSamplerFormatForTextureUnitIndex(textureUnit);
            if (samplerFormat == gl::SamplerFormat::Shadow ||
                textureType == gl::TextureType::_2DMultisample ||
                textureType == gl::TextureType::_2DMultisampleArray)
            {
                continue;
            }
            ANGLE_TRY(getIncompleteTexture(context, textureType, samplerFormat, &texture));
        }
        mActiveTextures[textureUnit] = webgpu::GetImpl(texture);
    }
    return angle::Result::Continue;
}

angle::Result ContextWgpu::handleDirtyBindGroups(DirtyBits::Iterator *dirtyBitsIterator)
{
    ProgramExecutableWgpu *executableWgpu = webgpu::GetImpl(mState.getProgramExecutable());
    webgpu::BindGroupHandle defaultUniformBindGroup;
    webgpu::BindGroupDynamicOffsets defaultUniformDynamicOffsets;
    ANGLE_TRY(executableWgpu->updateUniformsAndGetBindGroup(this, &defaultUniformBindGroup,
                                                            &defaultUniformDynamicOffsets));
    mCommandBuffer.setBindGroup(sh::kDefaultUniformBlockBindGroup, defaultUniformBindGroup,
                                defaultUniformDynamicOffsets);

    // The texture bind group is looked up by handleDirtyTextures(). The uploads to its textures
    // after this end the render pass.
    ASSERT(mSamplerAndTextureBindGroup);
    mCommandBuffer.setBindGroup(sh::kTextureAndSamplerBindGroup, mSamplerAndTextureBindGroup);
    executableWgpu->onTexturesUsedByRenderPass(this);

    // Creating the driver uniform bind group is handled by handleDirtyDriverUniforms().
    mCommandBuffer.setBindGroup(sh::kDriverUniformBindGroup, mDriverUniformsBindGroup);

    webgpu::BindGroupHandle uniformBlockBindGroup;
    ANGLE_TRY(executableWgpu->getUniformBlockBindGroup(this, &uniformBlockBindGroup));
    mCommandBuffer.setBindGroup(sh::kUniformBlockBindGroup, uniformBlockBindGroup);

    return angle::Result::Continue;
}

angle::Result ContextWgpu::handleDirtyTextures(DirtyBits::Iterator *dirtyBitsIterator)
{
    // The bind group of the context is looked up again whenever the textures of its texture units
    // or the texture units of the samplers change, as the program, which keeps the bind groups, can
    // be used by other contexts with their own textures in between.
    ProgramExecutableWgpu *executableWgpu = webgpu::GetImpl(mState.getProgramExecutable());
    webgpu::BindGroupHandle bindGroup;
    ANGLE_TRY(executableWgpu->getSamplerAndTextureBindGroup(this, &bindGroup));
    if (bindGroup != mSamplerAndTextureBindGroup)
    {
        mSamplerAndTextureBindGroup = std::move(bindGroup);
        dirtyBitsIterator->setLaterBit(DIRTY_BIT_BIND_GROUPS);
    }
    return angle::Result::Continue;
}

angle::Result ContextWgpu::handleDirtyDriverUniforms(DirtyBits::Iterator *dirtyBitsIterator)
{
    const DawnProcTable *wgpu = webgpu::GetProcs(this);

    DriverUniforms newDriverUniforms;
    memset(&newDriverUniforms, 0, sizeof(newDriverUniforms));

    newDriverUniforms.depthRange[0] = mState.getNearPlane();
    newDriverUniforms.depthRange[1] = mState.getFarPlane();

    FramebufferWgpu *drawFramebufferWgpu = webgpu::GetImpl(mState.getDrawFramebuffer());

    newDriverUniforms.renderArea = drawFramebufferWgpu->getState().getDimensions().height << 16 |
                                   drawFramebufferWgpu->getState().getDimensions().width;

    const float flipX        = 1.0f;
    const float flipY        = drawFramebufferWgpu->getFlipY() ? -1.0f : 1.0f;
    newDriverUniforms.flipXY = gl::PackSnorm4x8(
        flipX, flipY, flipX, mState.getClipOrigin() == gl::ClipOrigin::LowerLeft ? -flipY : flipY);

    // gl_ClipDistance
    const uint32_t enabledClipDistances = mState.getEnabledClipDistances().bits();
    ASSERT((enabledClipDistances & ~sh::vk::kDriverUniformsMiscEnabledClipPlanesMask) == 0);

    // GL_CLIP_DEPTH_MODE_EXT
    const uint32_t transformDepth = !mState.isClipDepthModeZeroToOne();
    ASSERT((transformDepth & ~sh::vk::kDriverUniformsMiscTransformDepthMask) == 0);

    // GL_SAMPLE_ALPHA_TO_COVERAGE, which changes the coverage only if the framebuffer is
    // multisampled. The fragment shaders that write gl_SampleMask emulate it, as WebGPU doesn't let
    // their pipelines enable it.
    const uint32_t alphaToCoverage = mRenderPipelineDesc.getAlphaToCoverageEnabled();
    ASSERT((alphaToCoverage & ~sh::vk::kDriverUniformsMiscAlphaToCoverageMask) == 0);

    // gl_NumSamples, which is 1 for single-sampled framebuffers.
    const uint32_t sampleCount = mRenderPipelineDesc.getSampleCount();
    ASSERT(sampleCount >= 1 && (sampleCount & ~sh::vk::kDriverUniformsMiscSampleCountMask) == 0);

    // The samples that GL_SAMPLE_COVERAGE leaves covered, which gl_SampleMaskIn excludes. They are
    // all of the samples for single-sampled framebuffers.
    const uint32_t sampleCoverageMask =
        mRenderPipelineDesc.getCoverageMask() & sh::vk::kDriverUniformsMiscSampleCoverageMaskMask;

    newDriverUniforms.misc =
        (sampleCount << sh::vk::kDriverUniformsMiscSampleCountOffset) |
        (enabledClipDistances << sh::vk::kDriverUniformsMiscEnabledClipPlanesOffset) |
        (transformDepth << sh::vk::kDriverUniformsMiscTransformDepthOffset) |
        (alphaToCoverage << sh::vk::kDriverUniformsMiscAlphaToCoverageOffset) |
        (sampleCoverageMask << sh::vk::kDriverUniformsMiscSampleCoverageMaskOffset);

    // If no change to driver uniforms, return early.
    if (ANGLE_UNSAFE_TODO(memcmp(&newDriverUniforms, &mDriverUniforms, sizeof(DriverUniforms))) ==
        0)
    {
        return angle::Result::Continue;
    }

    // Cache the uniforms so we can check for changes later.
    ANGLE_UNSAFE_TODO(memcpy(&mDriverUniforms, &newDriverUniforms, sizeof(DriverUniforms)));

    // Upload the new driver uniforms to a new GPU buffer.
    webgpu::BufferHelper driverUniformBuffer;

    ANGLE_TRY(driverUniformBuffer.initBuffer(wgpu, getDevice(), sizeof(DriverUniforms),
                                             WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst,
                                             webgpu::MapAtCreation::Yes));

    ASSERT(driverUniformBuffer.valid());

    driverUniformBuffer.getMapWritePointer(0, sizeof(DriverUniforms))
        .copy_from(angle::byte_span_from_ref(mDriverUniforms));

    ANGLE_TRY(driverUniformBuffer.unmap());

    // Now create the bind group containing the driver uniform buffer.
    WGPUBindGroupEntry bindGroupEntry = WGPU_BIND_GROUP_ENTRY_INIT;
    bindGroupEntry.binding = sh::kDriverUniformBlockBinding;
    webgpu::BufferSlice driverUniformSlice =
        driverUniformBuffer.slice().subslice(0, sizeof(DriverUniforms));
    bindGroupEntry.buffer = driverUniformSlice.buffer().get();
    bindGroupEntry.offset = driverUniformSlice.offset();
    bindGroupEntry.size   = driverUniformSlice.size();

    WGPUBindGroupDescriptor bindGroupDesc = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    bindGroupDesc.layout                  = mDriverUniformsBindGroupLayout.get();
    bindGroupDesc.entryCount = 1;
    bindGroupDesc.entries    = &bindGroupEntry;
    webgpu::GetPerfCounters().bindGroups++;
    mDriverUniformsBindGroup              = webgpu::BindGroupHandle::Acquire(
        wgpu, wgpu->deviceCreateBindGroup(getDevice().get(), &bindGroupDesc));

    // This bind group needs to be updated on the same draw call as the driver uniforms are updated.
    dirtyBitsIterator->setLaterBit(DIRTY_BIT_BIND_GROUPS);

    return angle::Result::Continue;
}

}  // namespace rx
