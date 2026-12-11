//
// Copyright 2024 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// ProgramExecutableWgpu.cpp: Implementation of ProgramExecutableWgpu.
//

#include "libANGLE/renderer/wgpu/ProgramExecutableWgpu.h"
#include "common/unsafe_buffers.h"

#include <algorithm>
#include <iterator>

#include "angle_gl.h"
#include "anglebase/numerics/safe_conversions.h"
#include "common/PackedGLEnums_autogen.h"
#include "common/log_utils.h"
#include "common/mathutil.h"
#include "common/utilities.h"
#include "compiler/translator/wgsl/OutputUniformBlocks.h"
#include "libANGLE/Error.h"
#include "libANGLE/Program.h"
#include "libANGLE/ProgramExecutable.h"
#include "libANGLE/renderer/renderer_utils.h"
#include "libANGLE/renderer/wgpu/BufferWgpu.h"
#include "libANGLE/renderer/wgpu/ContextWgpu.h"
#include "libANGLE/renderer/wgpu/TextureWgpu.h"
#include "libANGLE/renderer/wgpu/wgpu_helpers.h"
#include "libANGLE/renderer/wgpu/wgpu_pipeline_state.h"
#include "libANGLE/renderer/wgpu/wgpu_utils.h"

namespace rx
{

ProgramExecutableWgpu::ProgramExecutableWgpu(const gl::ProgramExecutable *executable)
    : ProgramExecutableImpl(executable)
{
    for (std::shared_ptr<BufferAndLayout> &defaultBlock : mDefaultUniformBlocks)
    {
        defaultBlock = std::make_shared<BufferAndLayout>();
    }
}

ProgramExecutableWgpu::~ProgramExecutableWgpu() = default;

void ProgramExecutableWgpu::destroy(const gl::Context *context) {}

angle::Result ProgramExecutableWgpu::updateUniformsAndGetBindGroup(
    ContextWgpu *contextWgpu,
    webgpu::BindGroupHandle *outBindGroup)
{
    if (mDefaultUniformBlocksDirty.any())
    {
        const DawnProcTable *wgpu = webgpu::GetProcs(contextWgpu);

        // TODO(anglebug.com/376553328): this creates an entire new buffer every time a single
        // uniform changes, and the old ones are just garbage collected. This should be optimized.
        webgpu::BufferHelper defaultUniformBuffer;

        gl::ShaderMap<uint64_t> offsets =
            {};  // offset in the GPU-side buffer of each shader stage's uniform data.
        size_t requiredSpace;

        angle::CheckedNumeric<size_t> requiredSpaceChecked =
            calcUniformUpdateRequiredSpace(contextWgpu, &offsets);
        if (!requiredSpaceChecked.AssignIfValid(&requiredSpace))
        {
            return angle::Result::Stop;
        }

        ANGLE_TRY(defaultUniformBuffer.initBuffer(wgpu, contextWgpu->getDevice(), requiredSpace,
                                                  WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst,
                                                  webgpu::MapAtCreation::Yes));

        ASSERT(defaultUniformBuffer.valid());

        // Copy all of the CPU-side data into this buffer which will be visible to the GPU after it
        // is unmapped here on the CPU.
        angle::Span<uint8_t> bufferData = defaultUniformBuffer.getMapWritePointer(0, requiredSpace);
        for (gl::ShaderType shaderType : mExecutable->getLinkedShaderStages())
        {
            const angle::MemoryBuffer &uniformData = mDefaultUniformBlocks[shaderType]->uniformData;
            bufferData.subspan(static_cast<size_t>(offsets[shaderType]), uniformData.size())
                .copy_from(uniformData);
            mDefaultUniformBlocksDirty.reset(shaderType);
        }
        ANGLE_TRY(defaultUniformBuffer.unmap());

        // Create the BindGroupEntries
        std::vector<WGPUBindGroupEntry> bindings;
        auto addBindingToGroupIfNecessary = [&](uint32_t bindingIndex, gl::ShaderType shaderType) {
            if (mDefaultUniformBlocks[shaderType]->uniformData.size() != 0)
            {
                WGPUBindGroupEntry bindGroupEntry = WGPU_BIND_GROUP_ENTRY_INIT;
                bindGroupEntry.binding = bindingIndex;
                webgpu::BufferSlice uniformSlice  = defaultUniformBuffer.slice().subslice(
                    offsets[shaderType], mDefaultUniformBlocks[shaderType]->uniformData.size());
                bindGroupEntry.buffer = uniformSlice.buffer().get();
                bindGroupEntry.offset = uniformSlice.offset();
                bindGroupEntry.size   = uniformSlice.size();
                bindings.push_back(bindGroupEntry);
            }
        };

        // Add the BindGroupEntry for the default blocks of both the vertex and fragment shaders.
        // They will use the same buffer with a different offset.
        addBindingToGroupIfNecessary(sh::kDefaultVertexUniformBlockBinding, gl::ShaderType::Vertex);
        addBindingToGroupIfNecessary(sh::kDefaultFragmentUniformBlockBinding,
                                     gl::ShaderType::Fragment);

        WGPUBindGroupDescriptor bindGroupDesc = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
        bindGroupDesc.layout                  = mDefaultBindGroupLayout.get();
        // There must be as many bindings as declared in the layout!
        bindGroupDesc.entryCount = bindings.size();
        bindGroupDesc.entries    = bindings.data();
        webgpu::GetPerfCounters().bindGroups++;
        mDefaultBindGroup        = webgpu::BindGroupHandle::Acquire(
            wgpu, wgpu->deviceCreateBindGroup(contextWgpu->getDevice().get(), &bindGroupDesc));
    }

    ASSERT(mDefaultBindGroup);
    *outBindGroup = mDefaultBindGroup;

    return angle::Result::Continue;
}

angle::Result ProgramExecutableWgpu::getSamplerAndTextureBindGroup(
    ContextWgpu *contextWgpu,
    webgpu::BindGroupHandle *outBindGroup)
{
    const DawnProcTable *wgpu = webgpu::GetProcs(contextWgpu);

    const gl::ActiveTextureArray<TextureWgpu *> &activeTextures = contextWgpu->getActiveTextures();

    std::vector<WGPUBindGroupEntry> bindings;
    bindings.reserve(mExecutable->getSamplerBindings().size() * 2);

    // The samplers and the texture views of the bindings, which identify the bind group.
    SamplerAndTextureBindGroup bindGroup;

    // Each element of an array of samplers has a sampler and a texture binding of its own
    // (see WgslAssignLocationsAndSamplerBindings()).
    uint32_t samplerSlot = 0;
    for (uint32_t textureIndex = 0; textureIndex < mExecutable->getSamplerBindings().size();
         ++textureIndex)
    {
        const gl::SamplerBinding &samplerBinding = mExecutable->getSamplerBindings()[textureIndex];

        for (uint32_t arrayElement = 0; arrayElement < samplerBinding.textureUnitsCount;
             ++arrayElement, samplerSlot += 2)
        {
            GLuint textureUnit = samplerBinding.getTextureUnit(
                mExecutable->getSamplerBoundTextureUnits(), arrayElement);
            TextureWgpu *textureWgpu = activeTextures[textureUnit];
            gl::Sampler *sampler     = contextWgpu->getState().getSampler(textureUnit);
            uint32_t textureSlot     = samplerSlot + 1;
            if (samplerBinding.format == gl::SamplerFormat::Shadow)
            {
                // TODO(anglebug.com/389145696): no support for shadow samplers yet.
                UNIMPLEMENTED();
                return angle::Result::Stop;
            }
            if (!textureWgpu)
            {
                // TODO(anglebug.com/389145696): no support for incomplete multisampled
                // textures.
                UNIMPLEMENTED();
                return angle::Result::Stop;
            }
            const gl::SamplerState *samplerState =
                sampler ? &sampler->getSamplerState() : &textureWgpu->getState().getSamplerState();

            webgpu::SamplerHandle wgpuSampler = contextWgpu->getSampler(*samplerState);

            WGPUBindGroupEntry samplerBindGroupEntry = WGPU_BIND_GROUP_ENTRY_INIT;
            samplerBindGroupEntry.binding            = samplerSlot;
            samplerBindGroupEntry.sampler            = wgpuSampler.get();
            bindings.push_back(samplerBindGroupEntry);
            bindGroup.samplers.push_back(std::move(wgpuSampler));

            WGPUBindGroupEntry textureBindGroupEntry = WGPU_BIND_GROUP_ENTRY_INIT;
            textureBindGroupEntry.binding            = textureSlot;

            // The view starts at the base level and ends at the maximum level, so that the level 0
            // of the view, which textureDimensions() and the sampling of WGSL count the levels
            // from, is the base level, as in the OpenGL ES 3.0 specification, sections 2.12.9.3
            // and 3.8.10.4. The image can have the levels below the base level when the base level
            // changes after its creation.
            webgpu::ImageHelper *image           = textureWgpu->getImage();
            const gl::TextureState &textureState = textureWgpu->getState();
            const gl::LevelIndex baseLevel(textureState.getEffectiveBaseLevel());
            const gl::LevelIndex maxLevel(
                std::min<GLuint>(textureState.getEffectiveMaxLevel(),
                                 static_cast<GLuint>(image->getLastAllocatedLevel().get())));
            ASSERT(image->isTextureLevelInAllocatedImage(baseLevel) && maxLevel >= baseLevel);
            webgpu::TextureViewHandle textureView;
            ANGLE_TRY(image->getTextureView(
                baseLevel, static_cast<uint32_t>(maxLevel.get() - baseLevel.get() + 1), 0,
                image->getTextureDescriptor().size.depthOrArrayLayers,
                gl_wgpu::GetWgpuTextureViewDimension(samplerBinding.textureType),
                WGPUTextureAspect_All, WGPUTextureFormat_Undefined, &textureView));
            textureBindGroupEntry.textureView = textureView.get();
            bindings.push_back(textureBindGroupEntry);
            bindGroup.textureViews.push_back(std::move(textureView));
            bindGroup.textureLifetimes.push_back(image->getTextureLifetime());
        }  // for array elements
    }  // for sampler bindings

    // The bind groups of the textures that were replaced or released are not used again.
    std::erase_if(mSamplerAndTextureBindGroups, [](const SamplerAndTextureBindGroup &cached) {
        return std::ranges::any_of(cached.textureLifetimes,
                                   [](const std::weak_ptr<const void> &textureLifetime) {
                                       return textureLifetime.expired();
                                   });
    });

    auto cached = std::ranges::find_if(mSamplerAndTextureBindGroups,
                                       [&bindGroup](const SamplerAndTextureBindGroup &cached) {
                                           return cached.samplers == bindGroup.samplers &&
                                                  cached.textureViews == bindGroup.textureViews;
                                       });
    if (cached != mSamplerAndTextureBindGroups.end())
    {
        // Keep the most recently used bind group last.
        std::rotate(cached, cached + 1, mSamplerAndTextureBindGroups.end());
        *outBindGroup = mSamplerAndTextureBindGroups.back().bindGroup;
        return angle::Result::Continue;
    }

    // A bind group contains one or multiple bindings
    WGPUBindGroupDescriptor bindGroupDesc = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    ASSERT(mSamplersAndTexturesBindGroupLayout);
    bindGroupDesc.layout = mSamplersAndTexturesBindGroupLayout.get();
    // There must be as many bindings as declared in the layout!
    bindGroupDesc.entryCount = bindings.size();
    bindGroupDesc.entries    = bindings.data();
    webgpu::GetPerfCounters().bindGroups++;
    bindGroup.bindGroup = webgpu::BindGroupHandle::Acquire(
        wgpu, wgpu->deviceCreateBindGroup(contextWgpu->getDevice().get(), &bindGroupDesc));

    // The least recently used bind group is released when the cache is full.
    constexpr size_t kMaxSamplerAndTextureBindGroups = 32;
    if (mSamplerAndTextureBindGroups.size() >= kMaxSamplerAndTextureBindGroups)
    {
        mSamplerAndTextureBindGroups.erase(mSamplerAndTextureBindGroups.begin());
    }
    *outBindGroup = bindGroup.bindGroup;
    mSamplerAndTextureBindGroups.push_back(std::move(bindGroup));

    return angle::Result::Continue;
}

angle::Result ProgramExecutableWgpu::getUniformBlockBindGroup(ContextWgpu *contextWgpu,
                                                              webgpu::BindGroupHandle *outBindGroup)
{
    // The OpenGL ES 3.0 specification, section 2.12.6: the uniform block N reads the buffer bound
    // to the uniform buffer binding of the block, at the offset of the binding. The results are
    // undefined when the buffer has less than the size of the block from that offset. WebGPU
    // rejects such a binding, which would lose the commands of the command encoder, so the block
    // reads zeros then. The front end validates the alignment of the offset,
    // UNIFORM_BUFFER_OFFSET_ALIGNMENT, which is minUniformBufferOffsetAlignment.
    const DawnProcTable *wgpu                            = webgpu::GetProcs(contextWgpu);
    const gl::State &state                               = contextWgpu->getState();
    const std::vector<gl::InterfaceBlock> &uniformBlocks = mExecutable->getUniformBlocks();
    const uint64_t alignment =
        contextWgpu->getDisplay()->getLimitsWgpu().minUniformBufferOffsetAlignment;

    std::vector<UniformBlockBufferBinding> entries(uniformBlocks.size());
    for (size_t blockIndex = 0; blockIndex < uniformBlocks.size(); ++blockIndex)
    {
        // The WGSL struct of the block has a size that is a multiple of 16, as the uniform
        // buffers of WebGPU do. The buffers of the uniform usage are large enough for that.
        const uint64_t dataSize = uniformBlocks[blockIndex].pod.dataSize;
        const uint64_t bindSize = rx::roundUpPow2<uint64_t>(dataSize, 16);
        const gl::OffsetBindingPointer<gl::Buffer> &binding =
            state.getIndexedUniformBuffer(mExecutable->getUniformBlockBinding(blockIndex));
        gl::Buffer *buffer = binding.get();
        webgpu::BufferHelper *bufferHelper =
            buffer ? &webgpu::GetImpl(buffer)->getBuffer() : nullptr;
        const uint64_t offset = static_cast<uint64_t>(binding.getOffset());
        if (bufferHelper && bufferHelper->valid() &&
            static_cast<uint64_t>(gl::GetBoundBufferAvailableSize(binding)) >= dataSize &&
            offset % alignment == 0 && bufferHelper->actualSize() >= offset + bindSize)
        {
            // The data that glBufferData wrote to the mapping is in the buffer once it is
            // unmapped. A command can't use a mapped buffer.
            ANGLE_TRY(bufferHelper->unmap());
            bufferHelper->markUsedByUnsubmittedCommands(contextWgpu);
            entries[blockIndex] = {bufferHelper->getBuffer().get(), offset, bindSize};
            continue;
        }

        if (!mZeroUniformBuffer.valid() || mZeroUniformBuffer.requestedSize() < bindSize)
        {
            // WebGPU initializes the contents of new buffers to zeros.
            uint64_t zeroBufferSize = 0;
            for (const gl::InterfaceBlock &block : uniformBlocks)
            {
                zeroBufferSize = std::max<uint64_t>(
                    zeroBufferSize, rx::roundUpPow2<uint64_t>(block.pod.dataSize, 16));
            }
            ANGLE_TRY(mZeroUniformBuffer.initBuffer(
                wgpu, contextWgpu->getDevice(), static_cast<size_t>(zeroBufferSize),
                WGPUBufferUsage_Uniform, webgpu::MapAtCreation::No));
            mUniformBlocksBindGroup = nullptr;
        }
        entries[blockIndex] = {mZeroUniformBuffer.getBuffer().get(), 0, bindSize};
    }

    if (!mUniformBlocksBindGroup || entries != mUniformBlocksBindGroupEntries)
    {
        std::vector<WGPUBindGroupEntry> bindings(entries.size());
        for (size_t blockIndex = 0; blockIndex < entries.size(); ++blockIndex)
        {
            WGPUBindGroupEntry &entry = bindings[blockIndex];
            entry                     = WGPU_BIND_GROUP_ENTRY_INIT;
            entry.binding             = static_cast<uint32_t>(blockIndex);
            entry.buffer              = entries[blockIndex].buffer;
            entry.offset              = entries[blockIndex].offset;
            entry.size                = entries[blockIndex].size;
        }
        WGPUBindGroupDescriptor bindGroupDesc = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
        bindGroupDesc.layout                  = mUniformBlocksBindGroupLayout.get();
        bindGroupDesc.entryCount              = bindings.size();
        bindGroupDesc.entries                 = bindings.data();
        mUniformBlocksBindGroup               = webgpu::BindGroupHandle::Acquire(
            wgpu, wgpu->deviceCreateBindGroup(contextWgpu->getDevice().get(), &bindGroupDesc));
        mUniformBlocksBindGroupEntries = std::move(entries);
    }

    *outBindGroup = mUniformBlocksBindGroup;
    return angle::Result::Continue;
}

angle::CheckedNumeric<size_t> ProgramExecutableWgpu::getDefaultUniformAlignedSize(
    ContextWgpu *context,
    gl::ShaderType shaderType) const
{
    size_t alignment = angle::base::checked_cast<size_t>(
        context->getDisplay()->getLimitsWgpu().minUniformBufferOffsetAlignment);
    return CheckedRoundUp(mDefaultUniformBlocks[shaderType]->uniformData.size(), alignment);
}

angle::CheckedNumeric<size_t> ProgramExecutableWgpu::calcUniformUpdateRequiredSpace(
    ContextWgpu *context,
    gl::ShaderMap<uint64_t> *uniformOffsets) const
{
    angle::CheckedNumeric<size_t> requiredSpace = 0;
    for (gl::ShaderType shaderType : mExecutable->getLinkedShaderStages())
    {
        (*uniformOffsets)[shaderType] = requiredSpace.ValueOrDie();
        requiredSpace += getDefaultUniformAlignedSize(context, shaderType);
        if (!requiredSpace.IsValid())
        {
            break;
        }
    }
    return requiredSpace;
}

angle::Result ProgramExecutableWgpu::resizeUniformBlockMemory(
    const gl::ShaderMap<size_t> &requiredBufferSize)
{
    for (gl::ShaderType shaderType : mExecutable->getLinkedShaderStages())
    {
        if (requiredBufferSize[shaderType] > 0)
        {
            if (!mDefaultUniformBlocks[shaderType]->uniformData.resize(
                    requiredBufferSize[shaderType]))
            {
                return angle::Result::Stop;
            }

            // Initialize uniform buffer memory to zero by default.
            mDefaultUniformBlocks[shaderType]->uniformData.fill(0);
            mDefaultUniformBlocksDirty.set(shaderType);
        }
    }

    return angle::Result::Continue;
}

void ProgramExecutableWgpu::markDefaultUniformsDirty()
{
    // Mark all linked stages as having dirty default uniforms
    mDefaultUniformBlocksDirty = getExecutable()->getLinkedShaderStages();
}

void ProgramExecutableWgpu::setUniform1fv(GLint location, GLsizei count, const GLfloat *v)
{
    SetUniform(mExecutable, location, count, v, GL_FLOAT, &mDefaultUniformBlocks,
               &mDefaultUniformBlocksDirty);
}

void ProgramExecutableWgpu::setUniform2fv(GLint location, GLsizei count, const GLfloat *v)
{
    SetUniform(mExecutable, location, count, v, GL_FLOAT_VEC2, &mDefaultUniformBlocks,
               &mDefaultUniformBlocksDirty);
}

void ProgramExecutableWgpu::setUniform3fv(GLint location, GLsizei count, const GLfloat *v)
{
    SetUniform(mExecutable, location, count, v, GL_FLOAT_VEC3, &mDefaultUniformBlocks,
               &mDefaultUniformBlocksDirty);
}

void ProgramExecutableWgpu::setUniform4fv(GLint location, GLsizei count, const GLfloat *v)
{
    SetUniform(mExecutable, location, count, v, GL_FLOAT_VEC4, &mDefaultUniformBlocks,
               &mDefaultUniformBlocksDirty);
}

void ProgramExecutableWgpu::setUniform1iv(GLint location, GLsizei count, const GLint *v)
{
    const gl::VariableLocation &locationInfo = mExecutable->getUniformLocations()[location];
    const gl::LinkedUniform &linkedUniform   = mExecutable->getUniforms()[locationInfo.index];
    if (linkedUniform.isSampler())
    {
        // The samplers are not in the default uniform block. The front end updates the texture
        // units of the samplers, and the texture bindings of the context.
        return;
    }

    SetUniform(mExecutable, location, count, v, GL_INT, &mDefaultUniformBlocks,
               &mDefaultUniformBlocksDirty);
}

void ProgramExecutableWgpu::setUniform2iv(GLint location, GLsizei count, const GLint *v)
{
    SetUniform(mExecutable, location, count, v, GL_INT_VEC2, &mDefaultUniformBlocks,
               &mDefaultUniformBlocksDirty);
}

void ProgramExecutableWgpu::setUniform3iv(GLint location, GLsizei count, const GLint *v)
{
    SetUniform(mExecutable, location, count, v, GL_INT_VEC3, &mDefaultUniformBlocks,
               &mDefaultUniformBlocksDirty);
}

void ProgramExecutableWgpu::setUniform4iv(GLint location, GLsizei count, const GLint *v)
{
    SetUniform(mExecutable, location, count, v, GL_INT_VEC4, &mDefaultUniformBlocks,
               &mDefaultUniformBlocksDirty);
}

void ProgramExecutableWgpu::setUniform1uiv(GLint location, GLsizei count, const GLuint *v)
{
    SetUniform(mExecutable, location, count, v, GL_UNSIGNED_INT, &mDefaultUniformBlocks,
               &mDefaultUniformBlocksDirty);
}

void ProgramExecutableWgpu::setUniform2uiv(GLint location, GLsizei count, const GLuint *v)
{
    SetUniform(mExecutable, location, count, v, GL_UNSIGNED_INT_VEC2, &mDefaultUniformBlocks,
               &mDefaultUniformBlocksDirty);
}

void ProgramExecutableWgpu::setUniform3uiv(GLint location, GLsizei count, const GLuint *v)
{
    SetUniform(mExecutable, location, count, v, GL_UNSIGNED_INT_VEC3, &mDefaultUniformBlocks,
               &mDefaultUniformBlocksDirty);
}

void ProgramExecutableWgpu::setUniform4uiv(GLint location, GLsizei count, const GLuint *v)
{
    SetUniform(mExecutable, location, count, v, GL_UNSIGNED_INT_VEC4, &mDefaultUniformBlocks,
               &mDefaultUniformBlocksDirty);
}

void ProgramExecutableWgpu::setUniformMatrix2fv(GLint location,
                                                GLsizei count,
                                                GLboolean transpose,
                                                const GLfloat *value)
{
    SetUniformMatrixfv<2, 2>(mExecutable, location, count, transpose, value, &mDefaultUniformBlocks,
                             &mDefaultUniformBlocksDirty);
}

void ProgramExecutableWgpu::setUniformMatrix3fv(GLint location,
                                                GLsizei count,
                                                GLboolean transpose,
                                                const GLfloat *value)
{
    SetUniformMatrixfv<3, 3>(mExecutable, location, count, transpose, value, &mDefaultUniformBlocks,
                             &mDefaultUniformBlocksDirty);
}

void ProgramExecutableWgpu::setUniformMatrix4fv(GLint location,
                                                GLsizei count,
                                                GLboolean transpose,
                                                const GLfloat *value)
{
    SetUniformMatrixfv<4, 4>(mExecutable, location, count, transpose, value, &mDefaultUniformBlocks,
                             &mDefaultUniformBlocksDirty);
}

void ProgramExecutableWgpu::setUniformMatrix2x3fv(GLint location,
                                                  GLsizei count,
                                                  GLboolean transpose,
                                                  const GLfloat *value)
{
    SetUniformMatrixfv<2, 3>(mExecutable, location, count, transpose, value, &mDefaultUniformBlocks,
                             &mDefaultUniformBlocksDirty);
}

void ProgramExecutableWgpu::setUniformMatrix3x2fv(GLint location,
                                                  GLsizei count,
                                                  GLboolean transpose,
                                                  const GLfloat *value)
{
    SetUniformMatrixfv<3, 2>(mExecutable, location, count, transpose, value, &mDefaultUniformBlocks,
                             &mDefaultUniformBlocksDirty);
}

void ProgramExecutableWgpu::setUniformMatrix2x4fv(GLint location,
                                                  GLsizei count,
                                                  GLboolean transpose,
                                                  const GLfloat *value)
{
    SetUniformMatrixfv<2, 4>(mExecutable, location, count, transpose, value, &mDefaultUniformBlocks,
                             &mDefaultUniformBlocksDirty);
}

void ProgramExecutableWgpu::setUniformMatrix4x2fv(GLint location,
                                                  GLsizei count,
                                                  GLboolean transpose,
                                                  const GLfloat *value)
{
    SetUniformMatrixfv<4, 2>(mExecutable, location, count, transpose, value, &mDefaultUniformBlocks,
                             &mDefaultUniformBlocksDirty);
}

void ProgramExecutableWgpu::setUniformMatrix3x4fv(GLint location,
                                                  GLsizei count,
                                                  GLboolean transpose,
                                                  const GLfloat *value)
{
    SetUniformMatrixfv<3, 4>(mExecutable, location, count, transpose, value, &mDefaultUniformBlocks,
                             &mDefaultUniformBlocksDirty);
}

void ProgramExecutableWgpu::setUniformMatrix4x3fv(GLint location,
                                                  GLsizei count,
                                                  GLboolean transpose,
                                                  const GLfloat *value)
{
    SetUniformMatrixfv<4, 3>(mExecutable, location, count, transpose, value, &mDefaultUniformBlocks,
                             &mDefaultUniformBlocksDirty);
}

void ProgramExecutableWgpu::getUniformfv(const gl::Context *context,
                                         GLint location,
                                         GLfloat *params) const
{
    GetUniform(mExecutable, location, params, GL_FLOAT, &mDefaultUniformBlocks);
}

void ProgramExecutableWgpu::getUniformiv(const gl::Context *context,
                                         GLint location,
                                         GLint *params) const
{
    GetUniform(mExecutable, location, params, GL_INT, &mDefaultUniformBlocks);
}

void ProgramExecutableWgpu::getUniformuiv(const gl::Context *context,
                                          GLint location,
                                          GLuint *params) const
{
    GetUniform(mExecutable, location, params, GL_UNSIGNED_INT, &mDefaultUniformBlocks);
}

TranslatedWGPUShaderModule &ProgramExecutableWgpu::getShaderModule(gl::ShaderType type)
{
    return mShaderModules[type];
}

angle::Result ProgramExecutableWgpu::getRenderPipeline(ContextWgpu *context,
                                                       const webgpu::RenderPipelineDesc &desc,
                                                       webgpu::RenderPipelineHandle *pipelineOut)
{
    gl::ShaderMap<webgpu::ShaderModuleHandle> shaders;
    for (gl::ShaderType shaderType : gl::AllShaderTypes())
    {
        shaders[shaderType] = mShaderModules[shaderType].module;
    }

    genBindingLayoutIfNecessary(context);

    // The pipeline cache is per program, so whether the fragment shader writes gl_SampleMask isn't
    // part of the key.
    const std::vector<gl::ProgramOutput> &outputs = mExecutable->getOutputVariables();
    const bool fragmentWritesSampleMask =
        std::any_of(outputs.begin(), outputs.end(), [](const gl::ProgramOutput &output) {
            return output.isBuiltIn() && output.name == "gl_SampleMask";
        });

    return mPipelineCache.getRenderPipeline(context, desc, mPipelineLayout, shaders,
                                            fragmentWritesSampleMask, pipelineOut);
}

void ProgramExecutableWgpu::genBindingLayoutIfNecessary(ContextWgpu *context)
{
    if (mPipelineLayout)
    {
        return;
    }

    const DawnProcTable *wgpu = webgpu::GetProcs(context);

    // TODO(anglebug.com/42267100): for now, only create a wgpu::PipelineLayout with the default
    // uniform block, driver uniform block, and textures/samplers. Will need to be extended for
    // UBOs. Also, possibly provide this layout as a compilation hint to createShaderModule().

    std::vector<WGPUBindGroupLayoutEntry> defaultBindGroupLayoutEntries;
    auto addDefaultBindGroupLayoutEntryIfNecessary = [&](uint32_t bindingIndex,
                                                         gl::ShaderType shaderType,
                                                         WGPUShaderStage wgpuVisibility) {
        if (mDefaultUniformBlocks[shaderType]->uniformData.size() != 0)
        {
            WGPUBindGroupLayoutEntry bindGroupLayoutEntry = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
            bindGroupLayoutEntry.visibility               = wgpuVisibility;
            bindGroupLayoutEntry.binding                  = bindingIndex;
            bindGroupLayoutEntry.buffer.type              = WGPUBufferBindingType_Uniform;
            // By setting a `minBindingSize`, some validation is pushed from every draw call to
            // pipeline creation time.
            bindGroupLayoutEntry.buffer.minBindingSize =
                mDefaultUniformBlocks[shaderType]->uniformData.size();
            bindGroupLayoutEntry.texture.sampleType    = WGPUTextureSampleType_BindingNotUsed;
            bindGroupLayoutEntry.sampler.type          = WGPUSamplerBindingType_BindingNotUsed;
            bindGroupLayoutEntry.storageTexture.access = WGPUStorageTextureAccess_BindingNotUsed;
            defaultBindGroupLayoutEntries.push_back(bindGroupLayoutEntry);
        }
    };
    // Default uniform blocks for each of the vertex shader and the fragment shader.
    addDefaultBindGroupLayoutEntryIfNecessary(sh::kDefaultVertexUniformBlockBinding,
                                              gl::ShaderType::Vertex, WGPUShaderStage_Vertex);
    addDefaultBindGroupLayoutEntryIfNecessary(sh::kDefaultFragmentUniformBlockBinding,
                                              gl::ShaderType::Fragment, WGPUShaderStage_Fragment);

    // Create a bind group layout with these entries.
    WGPUBindGroupLayoutDescriptor defaultBindGroupLayoutDesc =
        WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
    defaultBindGroupLayoutDesc.entryCount = defaultBindGroupLayoutEntries.size();
    defaultBindGroupLayoutDesc.entries    = defaultBindGroupLayoutEntries.data();
    mDefaultBindGroupLayout               = webgpu::BindGroupLayoutHandle::Acquire(
        wgpu,
        wgpu->deviceCreateBindGroupLayout(context->getDevice().get(), &defaultBindGroupLayoutDesc));

    // Add the textures/samplers to the second bind group.
    std::vector<WGPUBindGroupLayoutEntry> samplersAndTexturesBindGroupLayoutEntries;

    // For each sampler binding, and each element of the arrays of samplers, the translator should
    // have generated 2 WGSL bindings, a sampler and a texture, with incrementing binding numbers
    // starting from 0.
    uint32_t samplerSlot = 0;
    for (size_t i = 0; i < mExecutable->getSamplerBindings().size(); i++)
    {
        const gl::SamplerBinding &samplerBinding = mExecutable->getSamplerBindings()[i];

        for (uint32_t arrayElement = 0; arrayElement < samplerBinding.textureUnitsCount;
             ++arrayElement, samplerSlot += 2)
        {
            WGPUBindGroupLayoutEntry samplerBindGroupLayoutEntry =
                WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
            samplerBindGroupLayoutEntry.visibility =
                WGPUShaderStage_Vertex | WGPUShaderStage_Fragment;
            samplerBindGroupLayoutEntry.binding            = samplerSlot;
            samplerBindGroupLayoutEntry.buffer.type = WGPUBufferBindingType_BindingNotUsed;
            samplerBindGroupLayoutEntry.texture.sampleType = WGPUTextureSampleType_BindingNotUsed;
            samplerBindGroupLayoutEntry.sampler.type =
                samplerBinding.format == gl::SamplerFormat::Shadow
                    ? WGPUSamplerBindingType_Comparison
                    : WGPUSamplerBindingType_Filtering;
            samplerBindGroupLayoutEntry.storageTexture.access =
                WGPUStorageTextureAccess_BindingNotUsed;
            samplersAndTexturesBindGroupLayoutEntries.push_back(samplerBindGroupLayoutEntry);

            WGPUBindGroupLayoutEntry textureBindGroupLayoutEntry =
                WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
            textureBindGroupLayoutEntry.visibility =
                WGPUShaderStage_Vertex | WGPUShaderStage_Fragment;
            textureBindGroupLayoutEntry.binding     = samplerSlot + 1;
            textureBindGroupLayoutEntry.buffer.type = WGPUBufferBindingType_BindingNotUsed;
            textureBindGroupLayoutEntry.texture.sampleType =
                gl_wgpu::GetTextureSampleType(samplerBinding.format);
            textureBindGroupLayoutEntry.texture.viewDimension =
                gl_wgpu::GetWgpuTextureViewDimension(samplerBinding.textureType);
            textureBindGroupLayoutEntry.sampler.type = WGPUSamplerBindingType_BindingNotUsed;
            textureBindGroupLayoutEntry.storageTexture.access =
                WGPUStorageTextureAccess_BindingNotUsed;
            samplersAndTexturesBindGroupLayoutEntries.push_back(textureBindGroupLayoutEntry);
        }
    }

    // Create a bind group layout with these entries.
    WGPUBindGroupLayoutDescriptor texturesAndSamplersBindGroupLayoutDesc =
        WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
    texturesAndSamplersBindGroupLayoutDesc.entryCount =
        samplersAndTexturesBindGroupLayoutEntries.size();
    texturesAndSamplersBindGroupLayoutDesc.entries =
        samplersAndTexturesBindGroupLayoutEntries.data();
    mSamplersAndTexturesBindGroupLayout = webgpu::BindGroupLayoutHandle::Acquire(
        wgpu, wgpu->deviceCreateBindGroupLayout(context->getDevice().get(),
                                                &texturesAndSamplersBindGroupLayoutDesc));

    // Driver uniforms bind groups are handled by ContextWgpu.

    // The user uniform blocks, in their own bind group. The binding N is the block N of the
    // program, as in the WGSL source (see WgslAssignLocationsAndSamplerBindings()).
    std::vector<WGPUBindGroupLayoutEntry> uniformBlocksBindGroupLayoutEntries;
    const std::vector<gl::InterfaceBlock> &uniformBlocks = mExecutable->getUniformBlocks();
    for (size_t blockIndex = 0; blockIndex < uniformBlocks.size(); ++blockIndex)
    {
        const gl::InterfaceBlock &block = uniformBlocks[blockIndex];
        WGPUBindGroupLayoutEntry entry  = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
        entry.binding                   = static_cast<uint32_t>(blockIndex);
        entry.visibility                = WGPUShaderStage_None;
        if (block.isActive(gl::ShaderType::Vertex))
        {
            entry.visibility |= WGPUShaderStage_Vertex;
        }
        if (block.isActive(gl::ShaderType::Fragment))
        {
            entry.visibility |= WGPUShaderStage_Fragment;
        }
        entry.buffer.type           = WGPUBufferBindingType_Uniform;
        entry.buffer.minBindingSize = rx::roundUpPow2<uint64_t>(block.pod.dataSize, 16);
        entry.texture.sampleType    = WGPUTextureSampleType_BindingNotUsed;
        entry.sampler.type          = WGPUSamplerBindingType_BindingNotUsed;
        entry.storageTexture.access = WGPUStorageTextureAccess_BindingNotUsed;
        uniformBlocksBindGroupLayoutEntries.push_back(entry);
    }
    WGPUBindGroupLayoutDescriptor uniformBlocksBindGroupLayoutDesc =
        WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
    uniformBlocksBindGroupLayoutDesc.entryCount = uniformBlocksBindGroupLayoutEntries.size();
    uniformBlocksBindGroupLayoutDesc.entries    = uniformBlocksBindGroupLayoutEntries.data();
    mUniformBlocksBindGroupLayout               = webgpu::BindGroupLayoutHandle::Acquire(
        wgpu, wgpu->deviceCreateBindGroupLayout(context->getDevice().get(),
                                                &uniformBlocksBindGroupLayoutDesc));

    // Create the pipeline layout. This is a list where each element N corresponds to the
    // @group(N) in the compiled shaders.
    std::array<WGPUBindGroupLayout, sh::kMaxBindGroup + 1> groupLayouts = {};

    groupLayouts[sh::kDefaultUniformBlockBindGroup] = mDefaultBindGroupLayout.get();
    groupLayouts[sh::kTextureAndSamplerBindGroup]   = mSamplersAndTexturesBindGroupLayout.get();
    groupLayouts[sh::kDriverUniformBindGroup] = context->getDriverUniformBindGroupLayout().get();
    groupLayouts[sh::kUniformBlockBindGroup]  = mUniformBlocksBindGroupLayout.get();
    static_assert(sh::kUniformBlockBindGroup == sh::kMaxBindGroup,
                  "More bind groups added without changing the layout");

    WGPUPipelineLayoutDescriptor layoutDesc = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
    layoutDesc.bindGroupLayoutCount = groupLayouts.size();
    layoutDesc.bindGroupLayouts     = groupLayouts.data();
    mPipelineLayout                         = webgpu::PipelineLayoutHandle::Acquire(
        wgpu, wgpu->deviceCreatePipelineLayout(context->getDevice().get(), &layoutDesc));
}

}  // namespace rx
