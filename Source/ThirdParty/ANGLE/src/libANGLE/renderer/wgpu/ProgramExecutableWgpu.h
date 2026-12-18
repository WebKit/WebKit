//
// Copyright 2024 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//

// ProgramExecutableWgpu.h: Implementation of ProgramExecutableImpl.

#ifndef LIBANGLE_RENDERER_WGPU_PROGRAMEXECUTABLEWGPU_H_
#define LIBANGLE_RENDERER_WGPU_PROGRAMEXECUTABLEWGPU_H_

#include "libANGLE/ProgramExecutable.h"
#include "libANGLE/renderer/ProgramExecutableImpl.h"
#include "libANGLE/renderer/renderer_utils.h"
#include "libANGLE/renderer/wgpu/wgpu_command_buffer.h"
#include "libANGLE/renderer/wgpu/wgpu_helpers.h"
#include "libANGLE/renderer/wgpu/wgpu_pipeline_state.h"

#include <webgpu/webgpu.h>

namespace rx
{
struct TranslatedWGPUShaderModule
{
    webgpu::ShaderModuleHandle module;
};

class ProgramExecutableWgpu : public ProgramExecutableImpl
{
  public:
    ProgramExecutableWgpu(const gl::ProgramExecutable *executable);
    ~ProgramExecutableWgpu() override;

    void destroy(const gl::Context *context) override;

    // The bind group of the default uniforms, and its dynamic offsets, one for each shader stage
    // whose default uniform block has uniforms, in the order of their bindings. Writes the default
    // uniforms to a new region of the buffers of the default uniforms of |context| when they
    // change, and when the region of the previous ones is not for the next submission of
    // |context|.
    angle::Result updateUniformsAndGetBindGroup(ContextWgpu *context,
                                                webgpu::BindGroupHandle *outBindGroup,
                                                webgpu::BindGroupDynamicOffsets *outDynamicOffsets);
    // The bind group of the samplers and the textures of the texture units of the state of
    // |contextWgpu|. Reuses a bind group of the same samplers and texture views.
    angle::Result getSamplerAndTextureBindGroup(ContextWgpu *contextWgpu,
                                                webgpu::BindGroupHandle *outBindGroup);

    // The bind group of the buffers of the user uniform blocks, from the indexed uniform buffer
    // bindings of the state. Reuses the last one while the buffers, offsets and sizes are the same.
    angle::Result getUniformBlockBindGroup(ContextWgpu *contextWgpu,
                                           webgpu::BindGroupHandle *outBindGroup);

    // Records that the current render pass of |contextWgpu| uses the textures of the texture units
    // of the samplers, which the bind group of the samplers and the textures binds.
    void onTexturesUsedByRenderPass(ContextWgpu *contextWgpu);

    angle::Result resizeUniformBlockMemory(const gl::ShaderMap<size_t> &requiredBufferSize);

    std::shared_ptr<BufferAndLayout> &getSharedDefaultUniformBlock(gl::ShaderType shaderType)
    {
        return mDefaultUniformBlocks[shaderType];
    }

    void markDefaultUniformsDirty();
    bool checkDirtyUniforms() { return mDefaultUniformBlocksDirty.any(); }

    void setUniform1fv(GLint location, GLsizei count, const GLfloat *v) override;
    void setUniform2fv(GLint location, GLsizei count, const GLfloat *v) override;
    void setUniform3fv(GLint location, GLsizei count, const GLfloat *v) override;
    void setUniform4fv(GLint location, GLsizei count, const GLfloat *v) override;
    void setUniform1iv(GLint location, GLsizei count, const GLint *v) override;
    void setUniform2iv(GLint location, GLsizei count, const GLint *v) override;
    void setUniform3iv(GLint location, GLsizei count, const GLint *v) override;
    void setUniform4iv(GLint location, GLsizei count, const GLint *v) override;
    void setUniform1uiv(GLint location, GLsizei count, const GLuint *v) override;
    void setUniform2uiv(GLint location, GLsizei count, const GLuint *v) override;
    void setUniform3uiv(GLint location, GLsizei count, const GLuint *v) override;
    void setUniform4uiv(GLint location, GLsizei count, const GLuint *v) override;
    void setUniformMatrix2fv(GLint location,
                             GLsizei count,
                             GLboolean transpose,
                             const GLfloat *value) override;
    void setUniformMatrix3fv(GLint location,
                             GLsizei count,
                             GLboolean transpose,
                             const GLfloat *value) override;
    void setUniformMatrix4fv(GLint location,
                             GLsizei count,
                             GLboolean transpose,
                             const GLfloat *value) override;
    void setUniformMatrix2x3fv(GLint location,
                               GLsizei count,
                               GLboolean transpose,
                               const GLfloat *value) override;
    void setUniformMatrix3x2fv(GLint location,
                               GLsizei count,
                               GLboolean transpose,
                               const GLfloat *value) override;
    void setUniformMatrix2x4fv(GLint location,
                               GLsizei count,
                               GLboolean transpose,
                               const GLfloat *value) override;
    void setUniformMatrix4x2fv(GLint location,
                               GLsizei count,
                               GLboolean transpose,
                               const GLfloat *value) override;
    void setUniformMatrix3x4fv(GLint location,
                               GLsizei count,
                               GLboolean transpose,
                               const GLfloat *value) override;
    void setUniformMatrix4x3fv(GLint location,
                               GLsizei count,
                               GLboolean transpose,
                               const GLfloat *value) override;

    void getUniformfv(const gl::Context *context, GLint location, GLfloat *params) const override;
    void getUniformiv(const gl::Context *context, GLint location, GLint *params) const override;
    void getUniformuiv(const gl::Context *context, GLint location, GLuint *params) const override;

    TranslatedWGPUShaderModule &getShaderModule(gl::ShaderType type);

    angle::Result getRenderPipeline(ContextWgpu *context,
                                    const webgpu::RenderPipelineDesc &desc,
                                    webgpu::RenderPipelineHandle *pipelineOut);

  private:
    angle::CheckedNumeric<size_t> getDefaultUniformAlignedSize(ContextWgpu *context,
                                                               gl::ShaderType shaderType) const;
    angle::CheckedNumeric<size_t> calcUniformUpdateRequiredSpace(
        ContextWgpu *context,
        gl::ShaderMap<uint64_t> *uniformOffsets) const;
    // The bind group of the default uniforms in the buffer of |allocation|, which the dynamic
    // offsets place.
    angle::Result getDefaultUniformBindGroup(ContextWgpu *context,
                                             const webgpu::BufferPool::Allocation &allocation,
                                             webgpu::BindGroupHandle *outBindGroup);
    // The layout of the resource bind groups (numbering for buffers, textures, samplers) can be
    // determined once the program is linked, and should be passed in pipeline creation. Fills in
    // `mPipelineLayout` and `mDefaultBindGroupLayout` if they haven't been already.
    void genBindingLayoutIfNecessary(ContextWgpu *context);

    gl::ShaderMap<TranslatedWGPUShaderModule> mShaderModules;
    webgpu::PipelineCache mPipelineCache;
    // Holds the binding layout of resources (buffers, textures, samplers) required by the linked
    // shaders.
    webgpu::PipelineLayoutHandle mPipelineLayout;
    // Holds the binding group layout for the default bind group.
    webgpu::BindGroupLayoutHandle mDefaultBindGroupLayout;
    // The bind group of the default uniforms of the last update, and its dynamic offsets. The
    // uniforms are in the buffer webgpu::BufferPool::Allocation::bufferSerial of the pool of a
    // context, for its submission webgpu::BufferPool::getSubmissionSerial().
    webgpu::BindGroupHandle mDefaultBindGroup;
    webgpu::BindGroupDynamicOffsets mDefaultUniformDynamicOffsets;
    uint64_t mDefaultUniformsBufferSerial     = 0;
    uint64_t mDefaultUniformsSubmissionSerial = 0;
    // The bind groups of the default uniforms in the buffers of the pools.
    struct DefaultUniformBindGroup
    {
        uint64_t bufferSerial;
        webgpu::BindGroupHandle bindGroup;
    };
    std::vector<DefaultUniformBindGroup> mDefaultUniformBindGroups;

    // Holds layout info for basic GL uniforms, which needs to be laid out in a buffer for WGSL
    // similarly to a UBO.
    DefaultUniformBlockMap mDefaultUniformBlocks;
    gl::ShaderBitSet mDefaultUniformBlocksDirty;

    // Holds the binding group layout for the samplers and textures.
    webgpu::BindGroupLayoutHandle mSamplersAndTexturesBindGroupLayout;
    // A bind group of the samplers and the textures, with the samplers and the texture views of its
    // bindings, in binding order. It keeps them, so that the samplers and views of the other
    // bindings can't be at their addresses while it is in the cache.
    struct SamplerAndTextureBindGroup
    {
        std::vector<webgpu::SamplerHandle> samplers;
        std::vector<webgpu::TextureViewHandle> textureViews;
        // The elements of the uniform array of the state of the integer samplers, which the bind
        // group binds in the buffer, when the program has integer samplers.
        std::vector<uint32_t> integerSamplerParams;
        webgpu::BufferHandle integerSamplerParamsBuffer;
        // The lifetimes of the textures of the views. The cache releases the bind group when one
        // of them ends, so that it doesn't keep a texture that was replaced or released.
        std::vector<std::weak_ptr<const void>> textureLifetimes;
        webgpu::BindGroupHandle bindGroup;
    };
    // The bind groups of the samplers and the textures that the draws use, the most recently used
    // last. A program is drawn with a few sets of textures, such as those of the materials of an
    // application, and the contexts that share it draw with their own textures.
    std::vector<SamplerAndTextureBindGroup> mSamplerAndTextureBindGroups;

    // The layout of the bind group of the user uniform blocks, whose binding N is the block N.
    webgpu::BindGroupLayoutHandle mUniformBlocksBindGroupLayout;
    // The most recent bind group of the user uniform blocks, and the bindings it was made of.
    webgpu::BindGroupHandle mUniformBlocksBindGroup;
    struct UniformBlockBufferBinding
    {
        WGPUBuffer buffer                                             = nullptr;
        uint64_t offset                                               = 0;
        uint64_t size                                                 = 0;
        bool operator==(const UniformBlockBufferBinding &other) const = default;
    };
    std::vector<UniformBlockBufferBinding> mUniformBlocksBindGroupEntries;
    // The zeros that a block reads when its uniform buffer binding has no buffer large enough.
    webgpu::BufferHelper mZeroUniformBuffer;
};

}  // namespace rx

#endif  // LIBANGLE_RENDERER_WGPU_PROGRAMEXECUTABLEWGPU_H_
