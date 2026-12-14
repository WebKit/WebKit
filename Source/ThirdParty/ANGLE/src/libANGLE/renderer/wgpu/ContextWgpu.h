//
// Copyright 2024 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// ContextWgpu.h:
//    Defines the class interface for ContextWgpu, implementing ContextImpl.
//

#ifndef LIBANGLE_RENDERER_WGPU_CONTEXTWGPU_H_
#define LIBANGLE_RENDERER_WGPU_CONTEXTWGPU_H_

#include <webgpu/webgpu.h>
#include <optional>

#include "common/MemoryBuffer.h"
#include "image_util/loadimage.h"
#include "libANGLE/renderer/ContextImpl.h"
#include "libANGLE/renderer/renderer_utils.h"
#include "libANGLE/renderer/wgpu/DisplayWgpu.h"
#include "libANGLE/renderer/wgpu/QueryWgpu.h"
#include "libANGLE/renderer/wgpu/UtilsWgpu.h"
#include "libANGLE/renderer/wgpu/wgpu_command_buffer.h"
#include "libANGLE/renderer/wgpu/wgpu_format_utils.h"
#include "libANGLE/renderer/wgpu/wgpu_helpers.h"
#include "libANGLE/renderer/wgpu/wgpu_pipeline_state.h"
#include "libANGLE/renderer/wgpu/wgpu_utils.h"

namespace rx
{

namespace webgpu
{
class ImageHelper;
}  // namespace webgpu

class ContextWgpu : public ContextImpl
{
  private:
    // Must keep this in sync with DriverUniform::createUniformFields in:
    // src/compiler/translator/tree_util/DriverUniform.cpp
    // For shader uniforms such as gl_DepthRange and the viewport size.
    //
    // Note: this struct was originally for Vulkan, but may be able to be pared down for WGSL.
    struct DriverUniforms
    {
        // .x is near, .y is far
        std::array<float, 2> depthRange;

        // Used to flip gl_FragCoord.  Packed uvec2
        uint32_t renderArea;

        // Packed vec4 of snorm8
        uint32_t flipXY;

        // Various bits of state:
        // - Surface rotation
        // - Advanced blend equation
        // - Sample count
        // - Enabled clip planes
        // - Depth transformation
        // - layered FBO
        uint32_t misc;

        uint32_t padding;

        std::array<uint32_t, 2> acbBufferOffsets;
    };
    static_assert(sizeof(DriverUniforms) % (sizeof(uint32_t) * 4) == 0,
                  "DriverUniforms should be 16 bytes aligned");

  public:
    static constexpr size_t kDriverUniformSize = sizeof(DriverUniforms);
    ContextWgpu(const gl::State &state, gl::ErrorSet *errorSet, DisplayWgpu *display);
    ~ContextWgpu() override;

    angle::Result initialize(const angle::ImageLoadContext &imageLoadContext) override;

    void onDestroy(const gl::Context *context) override;

    // Flush and finish.
    angle::Result flush(const gl::Context *context) override;
    angle::Result finish(const gl::Context *context) override;

    // Drawing methods.
    angle::Result drawArrays(const gl::Context *context,
                             gl::PrimitiveMode mode,
                             GLint first,
                             GLsizei count) override;
    angle::Result drawArraysInstanced(const gl::Context *context,
                                      gl::PrimitiveMode mode,
                                      GLint first,
                                      GLsizei count,
                                      GLsizei instanceCount) override;
    angle::Result drawArraysInstancedBaseInstance(const gl::Context *context,
                                                  gl::PrimitiveMode mode,
                                                  GLint first,
                                                  GLsizei count,
                                                  GLsizei instanceCount,
                                                  GLuint baseInstance) override;

    angle::Result drawElements(const gl::Context *context,
                               gl::PrimitiveMode mode,
                               GLsizei count,
                               gl::DrawElementsType type,
                               const void *indices) override;
    angle::Result drawElementsBaseVertex(const gl::Context *context,
                                         gl::PrimitiveMode mode,
                                         GLsizei count,
                                         gl::DrawElementsType type,
                                         const void *indices,
                                         GLint baseVertex) override;
    angle::Result drawElementsInstanced(const gl::Context *context,
                                        gl::PrimitiveMode mode,
                                        GLsizei count,
                                        gl::DrawElementsType type,
                                        const void *indices,
                                        GLsizei instances) override;
    angle::Result drawElementsInstancedBaseVertex(const gl::Context *context,
                                                  gl::PrimitiveMode mode,
                                                  GLsizei count,
                                                  gl::DrawElementsType type,
                                                  const void *indices,
                                                  GLsizei instances,
                                                  GLint baseVertex) override;
    angle::Result drawElementsInstancedBaseVertexBaseInstance(const gl::Context *context,
                                                              gl::PrimitiveMode mode,
                                                              GLsizei count,
                                                              gl::DrawElementsType type,
                                                              const void *indices,
                                                              GLsizei instances,
                                                              GLint baseVertex,
                                                              GLuint baseInstance) override;
    angle::Result drawRangeElements(const gl::Context *context,
                                    gl::PrimitiveMode mode,
                                    GLuint start,
                                    GLuint end,
                                    GLsizei count,
                                    gl::DrawElementsType type,
                                    const void *indices) override;
    angle::Result drawRangeElementsBaseVertex(const gl::Context *context,
                                              gl::PrimitiveMode mode,
                                              GLuint start,
                                              GLuint end,
                                              GLsizei count,
                                              gl::DrawElementsType type,
                                              const void *indices,
                                              GLint baseVertex) override;
    angle::Result drawArraysIndirect(const gl::Context *context,
                                     gl::PrimitiveMode mode,
                                     const void *indirect) override;
    angle::Result drawElementsIndirect(const gl::Context *context,
                                       gl::PrimitiveMode mode,
                                       gl::DrawElementsType type,
                                       const void *indirect) override;

    angle::Result multiDrawArrays(const gl::Context *context,
                                  gl::PrimitiveMode mode,
                                  const GLint *firsts,
                                  const GLsizei *counts,
                                  GLsizei drawcount) override;
    angle::Result multiDrawArraysInstanced(const gl::Context *context,
                                           gl::PrimitiveMode mode,
                                           const GLint *firsts,
                                           const GLsizei *counts,
                                           const GLsizei *instanceCounts,
                                           GLsizei drawcount) override;
    angle::Result multiDrawArraysIndirect(const gl::Context *context,
                                          gl::PrimitiveMode mode,
                                          const void *indirect,
                                          GLsizei drawcount,
                                          GLsizei stride) override;
    angle::Result multiDrawElements(const gl::Context *context,
                                    gl::PrimitiveMode mode,
                                    const GLsizei *counts,
                                    gl::DrawElementsType type,
                                    const GLvoid *const *indices,
                                    GLsizei drawcount) override;
    angle::Result multiDrawElementsInstanced(const gl::Context *context,
                                             gl::PrimitiveMode mode,
                                             const GLsizei *counts,
                                             gl::DrawElementsType type,
                                             const GLvoid *const *indices,
                                             const GLsizei *instanceCounts,
                                             GLsizei drawcount) override;
    angle::Result multiDrawElementsIndirect(const gl::Context *context,
                                            gl::PrimitiveMode mode,
                                            gl::DrawElementsType type,
                                            const void *indirect,
                                            GLsizei drawcount,
                                            GLsizei stride) override;
    angle::Result multiDrawArraysInstancedBaseInstance(const gl::Context *context,
                                                       gl::PrimitiveMode mode,
                                                       const GLint *firsts,
                                                       const GLsizei *counts,
                                                       const GLsizei *instanceCounts,
                                                       const GLuint *baseInstances,
                                                       GLsizei drawcount) override;
    angle::Result multiDrawElementsInstancedBaseVertexBaseInstance(const gl::Context *context,
                                                                   gl::PrimitiveMode mode,
                                                                   const GLsizei *counts,
                                                                   gl::DrawElementsType type,
                                                                   const GLvoid *const *indices,
                                                                   const GLsizei *instanceCounts,
                                                                   const GLint *baseVertices,
                                                                   const GLuint *baseInstances,
                                                                   GLsizei drawcount) override;

    // Device loss
    gl::GraphicsResetStatus getResetStatus() override;

    // EXT_debug_marker
    angle::Result insertEventMarker(GLsizei length, const char *marker) override;
    angle::Result pushGroupMarker(GLsizei length, const char *marker) override;
    angle::Result popGroupMarker() override;

    // KHR_debug
    angle::Result pushDebugGroup(const gl::Context *context,
                                 GLenum source,
                                 GLuint id,
                                 const std::string &message) override;
    angle::Result popDebugGroup(const gl::Context *context) override;

    // State sync with dirty bits.
    angle::Result syncState(const gl::Context *context,
                            const gl::state::DirtyBits dirtyBits,
                            const gl::state::DirtyBits bitMask,
                            const gl::state::ExtendedDirtyBits extendedDirtyBits,
                            const gl::state::ExtendedDirtyBits extendedBitMask,
                            gl::Command command) override;

    // Disjoint timer queries
    GLint getGPUDisjoint() override;
    GLint64 getTimestamp() override;

    // Context switching
    angle::Result onMakeCurrent(const gl::Context *context) override;
    angle::Result onUnMakeCurrent(const gl::Context *context) override;

    // Returns the incomplete texture for `type` and `format`, creating it on first use.
    angle::Result getIncompleteTexture(const gl::Context *context,
                                       gl::TextureType type,
                                       gl::SamplerFormat format,
                                       gl::Texture **textureOut);

    // Native capabilities, unmodified by gl::Context.
    gl::Caps getNativeCaps() const override;
    const gl::TextureCapsMap &getNativeTextureCaps() const override;
    const gl::Extensions &getNativeExtensions() const override;
    const gl::Limitations &getNativeLimitations() const override;
    const ShPixelLocalStorageOptions &getNativePixelLocalStorageOptions() const override;

    // GL_AMD_performance_monitor: the counter group "webgpu" of webgpu::PerfCounters.
    const angle::PerfMonitorCounterGroupsInfo &getPerfMonitorCountersInfo() const override;
    const angle::PerfMonitorCounterGroups &getPerfMonitorCounters() override;

    // Shader creation
    CompilerImpl *createCompiler() override;
    ShaderImpl *createShader(const gl::ShaderState &data) override;
    ProgramImpl *createProgram(const gl::ProgramState &data) override;
    ProgramExecutableImpl *createProgramExecutable(
        const gl::ProgramExecutable *executable) override;

    // Framebuffer creation
    FramebufferImpl *createFramebuffer(const gl::FramebufferState &data) override;

    // Texture creation
    TextureImpl *createTexture(const gl::TextureState &state) override;

    // Renderbuffer creation
    RenderbufferImpl *createRenderbuffer(const gl::RenderbufferState &state) override;

    // Buffer creation
    BufferImpl *createBuffer(const gl::BufferState &state) override;

    // Vertex Array creation
    VertexArrayImpl *createVertexArray(const gl::VertexArrayState &data,
                                       const gl::VertexArrayBuffers &vertexArrayBuffers) override;

    // Query and Fence creation
    QueryImpl *createQuery(gl::QueryType type) override;
    FenceNVImpl *createFenceNV() override;
    SyncImpl *createSync() override;

    // Transform Feedback creation
    TransformFeedbackImpl *createTransformFeedback(
        const gl::TransformFeedbackState &state) override;

    // Sampler object creation
    SamplerImpl *createSampler(const gl::SamplerState &state) override;

    // Program Pipeline object creation
    ProgramPipelineImpl *createProgramPipeline(const gl::ProgramPipelineState &data) override;

    // Memory object creation.
    MemoryObjectImpl *createMemoryObject() override;

    // Semaphore creation.
    SemaphoreImpl *createSemaphore() override;

    angle::Result dispatchCompute(const gl::Context *context,
                                  GLuint numGroupsX,
                                  GLuint numGroupsY,
                                  GLuint numGroupsZ) override;
    angle::Result dispatchComputeIndirect(const gl::Context *context, GLintptr indirect) override;

    angle::Result memoryBarrier(const gl::Context *context, GLbitfield barriers) override;
    angle::Result memoryBarrierByRegion(const gl::Context *context, GLbitfield barriers) override;

    void handleError(GLenum errorCode,
                     const char *message,
                     const char *file,
                     const char *function,
                     unsigned int line);
    // Records the failure of a WebGPU operation: GL_CONTEXT_LOST when the device is lost, and
    // GL_INVALID_OPERATION otherwise.
    void handleWgpuError();
    // Polls the loss of the device. Stops with GL_CONTEXT_LOST when the device is lost.
    angle::Result checkDeviceLost();
    // Loses this context, and records GL_CONTEXT_LOST.
    void handleDeviceLost();

    const angle::ImageLoadContext &getImageLoadContext() const { return mImageLoadContext; }

    DisplayWgpu *getDisplay() const { return mDisplay; }
    const angle::FeaturesWgpu &getFeatures() const { return mDisplay->getFeatures(); }
    const DawnProcTable *getProcs() const { return mDisplay->getProcs(); }
    webgpu::DeviceHandle getDevice() const { return mDisplay->getDevice(); }
    webgpu::QueueHandle getQueue() const { return mDisplay->getQueue(); }
    webgpu::InstanceHandle getInstance() const { return mDisplay->getInstance(); }
    angle::ImageLoadContext &getImageLoadContext() { return mImageLoadContext; }
    const webgpu::Format &getFormat(GLenum internalFormat) const
    {
        return mDisplay->getFormat(internalFormat);
    }
    // The render pass begins in the command encoder when it ends. Until then, its commands are kept
    // in the command buffer, and its descriptor may still change. Everything that records into the
    // command encoder ends the render pass first (getCurrentCommandEncoder()), so that it comes
    // after the render pass, except the updates of the images that the render pass doesn't use
    // (getCommandEncoderForImageUpdate()).
    angle::Result startRenderPass(const webgpu::PackedRenderPassDescriptor &desc);
    angle::Result endRenderPass(webgpu::RenderPassClosureReason closureReason);
    // Identifies the current render pass. Changes at each render pass to a value larger than the
    // serials of the render passes of all contexts so far.
    uint64_t getRenderPassSerial() const { return mRenderPassSerial; }
    // Records that the current render pass uses |image|, as an attachment or as a texture that its
    // draws sample.
    void onImageUsedByRenderPass(webgpu::ImageHelper *image);
    // The command encoder for a copy into |image|, or a clear of it, that comes before the commands
    // of the current render pass when the render pass doesn't use the image, as the render pass
    // begins in the command encoder when it ends. The commands of the render pass are issued before
    // the update, and don't use the image, so they don't see it either way. Ends the render pass
    // when it uses the image, as its commands must not see the update.
    angle::Result getCommandEncoderForImageUpdate(const webgpu::ImageHelper *image,
                                                  webgpu::RenderPassClosureReason closureReason,
                                                  webgpu::CommandEncoderHandle *outHandle);

    bool hasActiveRenderPass() const { return mRenderPassDesc.has_value(); }
    // The current render pass is the one of the draw framebuffer, which a clear started, and the
    // next draw continues it instead of starting a new one. Ending the render pass resets this.
    void setDrawsContinueRenderPass()
    {
        ASSERT(hasActiveRenderPass());
        mDrawsContinueRenderPass = true;
    }
    // The descriptor of the current render pass, if a clear started it and it has no command yet,
    // so that another clear may change its load operations instead of starting a new render pass.
    // nullptr otherwise.
    webgpu::PackedRenderPassDescriptor *getRenderPassDescForLoadOpClear()
    {
        return mDrawsContinueRenderPass && !mCommandBuffer.hasCommands() ? &mRenderPassDesc.value()
                                                                         : nullptr;
    }

    angle::Result onFramebufferChange(FramebufferWgpu *framebufferWgpu, gl::Command command);
    // Updates the state that depends on the flip of the draw framebuffer
    // (FramebufferWgpu::getFlipY()), after GL_FRAMEBUFFER_FLIP_Y_MESA changes.
    void onDrawFramebufferFlipYChange();

    angle::Result flush(webgpu::RenderPassClosureReason);

    void setColorAttachmentFormat(size_t colorIndex, WGPUTextureFormat format);
    void setColorAttachmentFormats(const gl::DrawBuffersArray<WGPUTextureFormat> &formats);
    void setDepthStencilFormat(WGPUTextureFormat format);
    void setSampleCount(uint32_t sampleCount);
    void updatePipelineMultisampleCoverage();
    // The vertex attributes of the pipeline and their vertex buffer slots depend on the vertex
    // array, the active attributes of the program and the current vertex attribute values. They
    // are updated at the next draw call.
    void invalidateVertexInputs() { mVertexInputsDirty = true; }

    void invalidateVertexBuffer(size_t slot);
    void invalidateVertexBuffers();
    void invalidateIndexBuffer();
    void invalidateCurrentTextures();
    void invalidateDriverUniforms();

    void updatePipelineColorMasks();
    void updatePipelineDepthBias();
    void updateFrontFace(const gl::State &glState);

    void ensureCommandEncoderCreated();
    angle::Result getCurrentCommandEncoder(webgpu::RenderPassClosureReason closureReason,
                                           webgpu::CommandEncoderHandle *outHandle);

    // Resizes |buffer| to |size| bytes, or generates GL_OUT_OF_MEMORY. Does nothing when |buffer|
    // has the size. The contents of the bytes that the resize adds are undefined.
    angle::Result resizeMemoryBuffer(angle::MemoryBuffer *buffer, size_t size);

    // The TextureWgpu of the textures of the active texture units of the program executable, which
    // setupDraw() updates before the bind groups when the sampler bindings are dirty. The
    // incomplete textures (OpenGL ES 3.0 section 3.8.13) are replaced by textures that sample as
    // (0, 0, 0, 1).
    const gl::ActiveTextureArray<TextureWgpu *> &getActiveTextures() const
    {
        return mActiveTextures;
    }

    // The sampler of |samplerState|. The draws of the same sampler state share one.
    webgpu::SamplerHandle getSampler(const gl::SamplerState &samplerState);
    // The sampler of |desc|, whose chained structs and label are not used.
    webgpu::SamplerHandle getSampler(const WGPUSamplerDescriptor &desc);

    // The buffers of the default uniforms of the draws (see webgpu::BufferPool).
    webgpu::BufferPool &getDefaultUniformBufferPool() { return mDefaultUniformBufferPool; }
    // The buffers that the uploads to the images are copied from (see webgpu::BufferPool).
    webgpu::BufferPool &getUploadBufferPool() { return mUploadBufferPool; }

    // Driver uniforms are managed by ContextWgpu.
    webgpu::BindGroupLayoutHandle getDriverUniformBindGroupLayout()
    {
        ASSERT(mDriverUniformsBindGroupLayout);
        return mDriverUniformsBindGroupLayout;
    }

    // Identifies the commands recorded since the last submission. Changes on each submission to a
    // value larger than the serials of all contexts so far.
    uint64_t getUnsubmittedCommandsSerial() const { return mUnsubmittedCommandsSerial; }

    webgpu::UtilsWgpu *getUtils() { return &mUtils; }
    webgpu::CommandBuffer &getCommandBuffer() { return mCommandBuffer; }

    // The number of command buffers that have been submitted to the queue. The commands that are
    // recorded now are submitted with the next one, getSubmitSerial() + 1.
    uint64_t getSubmitSerial() const { return mSubmitSerial; }

    // Occlusion queries. The GL occlusion query that is active counts the samples of the draw calls
    // of the context. It is begun in each render pass that has such a draw call, and ended at the
    // end of the render pass, so a GL query may have one WebGPU occlusion query per render pass.
    angle::Result onOcclusionQueryBegin();
    void onOcclusionQueryEnd();

  private:
    // Dirty bits.
    enum DirtyBitType : size_t
    {
        // The pipeline has changed and needs to be recreated.
        DIRTY_BIT_RENDER_PIPELINE_DESC,

        DIRTY_BIT_RENDER_PASS,

        DIRTY_BIT_RENDER_PIPELINE_BINDING,
        DIRTY_BIT_VIEWPORT,
        DIRTY_BIT_SCISSOR,
        DIRTY_BIT_STENCIL_REF,
        DIRTY_BIT_BLEND_CONSTANT,

        DIRTY_BIT_VERTEX_BUFFERS,
        DIRTY_BIT_INDEX_BUFFER,

        // The texture or the sampler of a texture unit, or the texture units of the samplers of
        // the program, changed.
        DIRTY_BIT_TEXTURES,
        DIRTY_BIT_DRIVER_UNIFORMS,
        DIRTY_BIT_BIND_GROUPS,

        DIRTY_BIT_MAX,
    };

    static_assert(DIRTY_BIT_RENDER_PIPELINE_BINDING > DIRTY_BIT_RENDER_PIPELINE_DESC,
                  "Pipeline binding must be handled after the pipeline desc dirty bit");

    // Dirty bit handlers that record commands or otherwise expect to manipulate the render pass
    // that will be used for the draw call must be specified after DIRTY_BIT_RENDER_PASS.
    static_assert(DIRTY_BIT_RENDER_PIPELINE_BINDING > DIRTY_BIT_RENDER_PASS,
                  "Render pass using dirty bit must be handled after the render pass dirty bit");

    static_assert(DIRTY_BIT_BIND_GROUPS > DIRTY_BIT_DRIVER_UNIFORMS,
                  "Bind group creation must be handled after editing driver uniforms");
    static_assert(DIRTY_BIT_BIND_GROUPS > DIRTY_BIT_TEXTURES,
                  "Bind groups must be set after the texture bind group is looked up");

    using DirtyBits = angle::BitSet<DIRTY_BIT_MAX>;

    DirtyBits mDirtyBits;
    gl::AttributesMask mDirtyVertexBuffers;

    DirtyBits mNewRenderPassDirtyBits;

    ANGLE_INLINE void invalidateCurrentRenderPipeline()
    {
        mDirtyBits.set(DIRTY_BIT_RENDER_PIPELINE_DESC);
    }

    // Whether the draw of |mode| draws nothing, as the state culls all its primitives.
    bool cullsAllPrimitives(gl::PrimitiveMode mode) const;

    angle::Result setupDraw(const gl::Context *context,
                            gl::PrimitiveMode mode,
                            GLint firstVertexOrInvalid,
                            GLsizei vertexOrIndexCount,
                            GLsizei instanceCount,
                            gl::DrawElementsType indexTypeOrInvalid,
                            const void *indices,
                            GLint baseVertex,
                            uint32_t *outFirstIndex,
                            uint32_t *indexCountOut);

    angle::Result updateVertexInputs();

    angle::Result handleDirtyRenderPipelineDesc(DirtyBits::Iterator *dirtyBitsIterator);
    angle::Result handleDirtyRenderPipelineBinding(DirtyBits::Iterator *dirtyBitsIterator);
    angle::Result handleDirtyViewport(DirtyBits::Iterator *dirtyBitsIterator);
    angle::Result handleDirtyScissor(DirtyBits::Iterator *dirtyBitsIterator);
    angle::Result handleDirtyStencilRef(DirtyBits::Iterator *dirtyBitsIterator);
    angle::Result handleDirtyBlendConstant(DirtyBits::Iterator *dirtyBitsIterator);
    angle::Result handleDirtyVertexBuffers(const gl::AttributesMask &slots,
                                           DirtyBits::Iterator *dirtyBitsIterator);
    angle::Result handleDirtyIndexBuffer(gl::DrawElementsType indexType,
                                         DirtyBits::Iterator *dirtyBitsIterator);
    angle::Result handleDirtyBindGroups(DirtyBits::Iterator *dirtyBitsIterator);
    angle::Result handleDirtyTextures(DirtyBits::Iterator *dirtyBitsIterator);
    angle::Result handleDirtyDriverUniforms(DirtyBits::Iterator *dirtyBitsIterator);

    angle::Result handleDirtyRenderPass(DirtyBits::Iterator *dirtyBitsIterator);

    // Updates mActiveTextures. Creating an incomplete texture uploads its contents, which ends the
    // render pass, so this is called before the dirty bits that start a render pass are handled.
    angle::Result updateActiveTextures(const gl::Context *context);

    // Whether the active GL occlusion query can be begun in the current render pass.
    bool canBeginOcclusionQueryInRenderPass() const;
    // Begins the active GL occlusion query in the current render pass.
    angle::Result beginOcclusionQueryInRenderPass();
    // Resolves the occlusion queries of the render pass that just ended, and copies their results
    // for the GL queries.
    void resolveRenderPassOcclusionQueries();

    angle::ImageLoadContext mImageLoadContext;

    DisplayWgpu *mDisplay;

    webgpu::CommandEncoderHandle mCurrentCommandEncoder;
    // The descriptor of the current render pass, which begins in mCurrentCommandEncoder when it
    // ends (endRenderPass()).
    std::optional<webgpu::PackedRenderPassDescriptor> mRenderPassDesc;
    bool mDrawsContinueRenderPass = false;
    uint64_t mRenderPassSerial    = 0;
    uint64_t mUnsubmittedCommandsSerial;

    webgpu::CommandBuffer mCommandBuffer;

    webgpu::RenderPipelineDesc mRenderPipelineDesc;
    webgpu::RenderPipelineHandle mCurrentGraphicsPipeline;
    // The vertex buffer slots that the vertex attributes of mRenderPipelineDesc read: the slots
    // that VertexArrayWgpu::updateVertexBufferSlots() assigned to the vertex array's attributes,
    // and mDefaultAttribSlot.
    gl::AttributesMask mUsedVertexBufferSlots;

    // Whether mRenderPipelineDesc needs updateVertexInputs().
    bool mVertexInputsDirty = true;
    // The active attributes whose vertex attribute array is disabled. They read the current vertex
    // attribute value (OpenGL ES 3.0 section 2.9.3) from mDefaultAttribBuffer, which is bound to
    // mDefaultAttribSlot, after the slots of the vertex array.
    gl::AttributesMask mDefaultAttribs;
    size_t mDefaultAttribSlot = 0;
    // The current vertex attribute values that changed after mDefaultAttribBuffer was created.
    gl::AttributesMask mDirtyDefaultAttribValues = gl::AttributesMask().set();
    // The current vertex attribute values of all the attributes, the value of the attribute N at
    // offset N * kDefaultAttribValueSize, read with array stride 0. A changed value gets a new
    // buffer, so that the draw calls recorded before keep reading the earlier value.
    static constexpr size_t kDefaultAttribValueSize = 16;
    webgpu::BufferSlice mDefaultAttribBuffer;

    gl::DrawElementsType mCurrentIndexBufferType = gl::DrawElementsType::InvalidEnum;

    // Actual struct of driver uniforms that is copied to the GPU. Only stored to check if the next
    // set of driver uniforms has changed.
    DriverUniforms mDriverUniforms;
    // Holds the binding group layout for the driver uniforms.
    webgpu::BindGroupLayoutHandle mDriverUniformsBindGroupLayout;
    // Holds the most recent driver uniforms BindGroup. Note there may be others in the
    // command buffer.
    webgpu::BindGroupHandle mDriverUniformsBindGroup;
    // The bind group of the samplers and the textures of the texture units of the context, for the
    // current program.
    webgpu::BindGroupHandle mSamplerAndTextureBindGroup;

    webgpu::UtilsWgpu mUtils;

    IncompleteTextureSet mIncompleteTextures;
    gl::ActiveTextureArray<TextureWgpu *> mActiveTextures = {};
    webgpu::SamplerCache mSamplerCache;
    webgpu::BufferPool mDefaultUniformBufferPool;
    webgpu::BufferPool mUploadBufferPool;

    uint64_t mSubmitSerial = 0;

    // The occlusion query set of the render passes, created at the first GL occlusion query. The
    // render passes that begin after that have it, so that a GL occlusion query can begin in a
    // render pass without ending it. The GPU runs the commands in order, so each render pass reuses
    // the slots after the previous render pass resolves them into mOcclusionQueryResolveBuffer.
    webgpu::QuerySetHandle mOcclusionQuerySet;
    webgpu::BufferHandle mOcclusionQueryResolveBuffer;
    bool mRenderPassHasOcclusionQuerySet = false;
    // Whether a GL occlusion query is active, and whether it is begun in the current render pass.
    bool mOcclusionQueryActive             = false;
    bool mOcclusionQueryActiveInRenderPass = false;
    // The occlusion queries of the current render pass.
    uint32_t mRenderPassOcclusionQueryCount = 0;
    std::shared_ptr<webgpu::OcclusionQueryResults> mRenderPassOcclusionQueryResults;

    angle::PerfMonitorCounterGroupsInfo mPerfMonitorCountersInfo;
    angle::PerfMonitorCounterGroups mPerfMonitorCounters;
};

}  // namespace rx

#endif  // LIBANGLE_RENDERER_WGPU_CONTEXTWGPU_H_
