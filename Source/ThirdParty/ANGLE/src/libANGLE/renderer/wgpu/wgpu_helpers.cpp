//
// Copyright 2024 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//

#include "libANGLE/renderer/wgpu/wgpu_helpers.h"
#include "common/unsafe_buffers.h"

#include <algorithm>
#include <cstring>

#include "common/PackedGLEnums_autogen.h"
#include "dawn/dawn_proc_table.h"
#include "libANGLE/formatutils.h"
#include "libANGLE/renderer/wgpu/ContextWgpu.h"
#include "libANGLE/renderer/wgpu/DisplayWgpu.h"
#include "libANGLE/renderer/wgpu/wgpu_utils.h"
#include "webgpu/webgpu.h"

namespace rx
{
namespace webgpu
{
namespace
{
WGPUTextureDescriptor TextureDescriptorFromTexture(const DawnProcTable *wgpu,
                                                   const webgpu::TextureHandle &texture)
{
    WGPUTextureDescriptor descriptor = WGPU_TEXTURE_DESCRIPTOR_INIT;
    descriptor.usage                 = wgpu->textureGetUsage(texture.get());
    descriptor.dimension             = wgpu->textureGetDimension(texture.get());
    descriptor.size = {wgpu->textureGetWidth(texture.get()), wgpu->textureGetHeight(texture.get()),
                       wgpu->textureGetDepthOrArrayLayers(texture.get())};
    descriptor.format          = wgpu->textureGetFormat(texture.get());
    descriptor.mipLevelCount   = wgpu->textureGetMipLevelCount(texture.get());
    descriptor.sampleCount     = wgpu->textureGetSampleCount(texture.get());
    descriptor.viewFormatCount = 0;
    return descriptor;
}

size_t GetSafeBufferMapOffset(size_t offset)
{
    static_assert(gl::isPow2(kBufferMapOffsetAlignment));
    return roundDownPow2(offset, kBufferMapOffsetAlignment);
}

size_t GetSafeBufferMapSize(size_t offset, size_t size)
{
    // The offset is rounded down for alignment and the size is rounded up. The safe size must cover
    // both of these offsets.
    size_t offsetChange = offset % kBufferMapOffsetAlignment;
    static_assert(gl::isPow2(kBufferMapSizeAlignment));
    return roundUpPow2(size + offsetChange, kBufferMapSizeAlignment);
}

// Records the failure to allocate a buffer, or to map one: GL_CONTEXT_LOST when the device is lost,
// and GL_OUT_OF_MEMORY otherwise. The OpenGL ES 3.0 specification, section 2.10.2, generates
// GL_OUT_OF_MEMORY when the GL is unable to create a data store, and section 2.5 when memory is
// exhausted as a side effect of a command.
angle::Result HandleBufferAllocationFailure(ContextWgpu *context, const char *message)
{
    ANGLE_TRY(context->checkDeviceLost());
    context->handleError(GL_OUT_OF_MEMORY, message, __FILE__, ANGLE_FUNCTION, __LINE__);
    return angle::Result::Stop;
}

angle::Result GetCheckedAllocationSizeAndRowPitch(uint32_t rowBytes,
                                                  uint32_t width,
                                                  uint32_t height,
                                                  uint32_t *outputRowPitchOut,
                                                  uint32_t *allocationSizeOut)
{
    angle::CheckedNumeric<uint32_t> checkedOutputRowPitch = rx::CheckedRoundUp(
        static_cast<uint32_t>(angle::base::CheckMul(rowBytes, width).ValueOrDie()),
        static_cast<uint32_t>(webgpu::kTextureRowSizeAlignment));

    angle::CheckedNumeric<uint32_t> checkedAllocationSize = rx::CheckedRoundUpPow2(
        static_cast<uint32_t>(angle::base::CheckMul(checkedOutputRowPitch, height).ValueOrDie()),
        static_cast<uint32_t>(kBufferSizeAlignment));

    if (!checkedAllocationSize.AssignIfValid(allocationSizeOut) ||
        !checkedOutputRowPitch.AssignIfValid(outputRowPitchOut))
    {
        ERR() << "Calculating allocation size and output row pitch for an image copy failed.";
        return angle::Result::Stop;
    }

    return angle::Result::Continue;
}

WGPUTextureFormat GetDepthOnlyFormat(WGPUTextureFormat format)
{
    if (format == WGPUTextureFormat_Depth24PlusStencil8)
    {
        return WGPUTextureFormat_Depth24Plus;
    }
    else if (format == WGPUTextureFormat_Depth32FloatStencil8)
    {
        return WGPUTextureFormat_Depth32Float;
    }

    UNREACHABLE();
    return format;
}

WGPUTextureFormat GetStencilOnlyFormat(WGPUTextureFormat format)
{
    if (format == WGPUTextureFormat_Depth24PlusStencil8 ||
        format == WGPUTextureFormat_Depth32FloatStencil8)
    {
        return WGPUTextureFormat_Stencil8;
    }

    UNREACHABLE();
    return format;
}

struct SubresourceCopyRegion
{
    uint32_t layerIndex;
    uint32_t layerCount;
    gl::Box copyBox;
};

SubresourceCopyRegion GetSubresourceCopyRegion(const gl::ImageIndex &index,
                                               const gl::Offset &destOffset,
                                               const gl::Extents &glExtents)
{
    // In OpenGL, glTex[Sub]Image3D passes the starting layer in destOffset.z and layer count in
    // glExtents.depth for 2D array textures, whereas for 3D textures they represent the 3D texel Z
    // offset and depth. For cube maps, the face index is in index.getLayerIndex().
    const bool is3D = index.getType() == gl::TextureType::_3D;
    uint32_t layerIndex =
        is3D ? 0 : static_cast<uint32_t>(index.hasLayer() ? index.getLayerIndex() : destOffset.z);
    uint32_t layerCount =
        is3D ? 1
             : static_cast<uint32_t>(index.hasLayer() ? index.getLayerCount() : glExtents.depth);
    gl::Box copyBox(destOffset.x, destOffset.y, is3D ? destOffset.z : 0, glExtents.width,
                    glExtents.height, is3D ? glExtents.depth : 1);
    return {layerIndex, layerCount, copyBox};
}

}  // namespace

ImageHelper::ImageHelper() {}

ImageHelper::~ImageHelper() {}

angle::Result ImageHelper::initImage(const DawnProcTable *wgpu,
                                     angle::FormatID intendedFormatID,
                                     angle::FormatID actualFormatID,
                                     DeviceHandle device,
                                     gl::LevelIndex firstAllocatedLevel,
                                     WGPUTextureDescriptor textureDescriptor)
{
    mProcTable           = wgpu;
    mIntendedFormatID    = intendedFormatID;
    mActualFormatID      = actualFormatID;
    mTextureDescriptor   = textureDescriptor;
    mFirstAllocatedLevel = firstAllocatedLevel;
    mTexture =
        TextureHandle::Acquire(wgpu, wgpu->deviceCreateTexture(device.get(), &mTextureDescriptor));
    mInitialized         = true;
    onTextureChanged();

    return angle::Result::Continue;
}

angle::Result ImageHelper::initExternal(const DawnProcTable *wgpu,
                                        angle::FormatID intendedFormatID,
                                        angle::FormatID actualFormatID,
                                        webgpu::TextureHandle externalTexture)
{
    mProcTable           = wgpu;
    mIntendedFormatID    = intendedFormatID;
    mActualFormatID      = actualFormatID;
    mTextureDescriptor   = TextureDescriptorFromTexture(wgpu, externalTexture);
    mFirstAllocatedLevel = gl::LevelIndex(0);
    mTexture             = externalTexture;
    mInitialized         = true;
    onTextureChanged();

    return angle::Result::Continue;
}

angle::Result ImageHelper::flushStagedUpdates(ContextWgpu *contextWgpu)
{
    if (mSubresourceQueue.empty())
    {
        return angle::Result::Continue;
    }
    for (gl::LevelIndex currentMipLevel = mFirstAllocatedLevel;
         currentMipLevel < mFirstAllocatedLevel + getLevelCount(); ++currentMipLevel)
    {
        ANGLE_TRY(flushSingleLevelUpdates(contextWgpu, currentMipLevel));
    }
    return angle::Result::Continue;
}

angle::Result ImageHelper::flushSingleLevelUpdates(ContextWgpu *contextWgpu, gl::LevelIndex levelGL)
{
    std::vector<SubresourceUpdate> *currentLevelQueue = getLevelUpdates(levelGL);
    if (!currentLevelQueue || currentLevelQueue->empty())
    {
        return angle::Result::Continue;
    }

    // The copies come before the current render pass, unless it uses the image.
    std::optional<CommandEncoderHandle> encoder;
    auto ensureEncoder = [&]() -> angle::Result {
        ANGLE_TRY(contextWgpu->getCommandEncoderForImageUpdate(
            this, webgpu::RenderPassClosureReason::CopyBufferToTexture, &encoder.emplace()));
        return angle::Result::Continue;
    };

    WGPUTexelCopyTextureInfo dst = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
    dst.texture                  = mTexture.get();
    size_t flushedCount          = 0;
    for (const SubresourceUpdate &srcUpdate : *currentLevelQueue)
    {
        // An update that doesn't fit the image is for a redefinition of the level that the image
        // doesn't have yet. Keep it and the updates after it staged, in order, for the image that
        // replaces this one.
        if (!isUpdateInImage(srcUpdate))
        {
            break;
        }
        ++flushedCount;
        switch (srcUpdate.updateSource)
        {
            case UpdateSource::Texture:
            {
                LevelIndex wgpuLevel = toWgpuLevel(srcUpdate.targetLevel);
                dst.mipLevel         = wgpuLevel.get();

                const bool is3D = mTextureDescriptor.dimension == WGPUTextureDimension_3D;
                // WebGPU's WGPUOrigin3D.z and WGPUExtent3D.depthOrArrayLayers represent the 3D
                // texel Z offset and depth for 3D textures, and the starting array layer and
                // layer count for 2D array / cube map textures.
                dst.origin = WGPUOrigin3D{
                    static_cast<uint32_t>(srcUpdate.box.x), static_cast<uint32_t>(srcUpdate.box.y),
                    is3D ? static_cast<uint32_t>(srcUpdate.box.z) : srcUpdate.layerIndex};
                WGPUExtent3D copyExtent = WGPUExtent3D{
                    static_cast<uint32_t>(srcUpdate.box.width),
                    static_cast<uint32_t>(srcUpdate.box.height),
                    is3D ? static_cast<uint32_t>(srcUpdate.box.depth) : srcUpdate.layerCount};

                if (!encoder.has_value())
                {
                    ANGLE_TRY(ensureEncoder());
                }

                WGPUTexelCopyBufferInfo copyInfo = WGPU_TEXEL_COPY_BUFFER_INFO_INIT;
                copyInfo.layout                  = srcUpdate.textureDataLayout;
                copyInfo.buffer                  = srcUpdate.textureData.get();
                if (srcUpdate.textureCpuData)
                {
                    // The data is written to a region of a buffer of the uploads of the submission,
                    // which the copy reads. The copies of a submission have regions of their own.
                    const angle::MemoryBuffer &data = *srcUpdate.textureCpuData;
                    BufferPool::Allocation allocation;
                    ANGLE_CHECK_GL_ALLOC(contextWgpu,
                                         contextWgpu->getUploadBufferPool().allocate(
                                             mProcTable, contextWgpu->getDevice(), data.size(),
                                             kCopyBufferAlignment, &allocation));
                    GetPerfCounters().bufferWrites++;
                    mProcTable->queueWriteBuffer(contextWgpu->getQueue().get(),
                                                 allocation.buffer.get(), allocation.offset,
                                                 data.data(), data.size());
                    copyInfo.buffer = allocation.buffer.get();
                    copyInfo.layout.offset += allocation.offset;
                }
                mProcTable->commandEncoderCopyBufferToTexture(encoder.value().get(), &copyInfo,
                                                              &dst, &copyExtent);
            }
            break;

            case UpdateSource::Clear:
                // Recorded in order with the copies, so that a clear staged before an upload (such
                // as robust resource initialization before glTexSubImage) doesn't overwrite it.
                ANGLE_TRY(encodeClear(contextWgpu, srcUpdate));
                break;

            case UpdateSource::Image:
            {
                const bool is3D = mTextureDescriptor.dimension == WGPUTextureDimension_3D;
                dst.mipLevel    = toWgpuLevel(srcUpdate.targetLevel).get();
                dst.origin      = WGPUOrigin3D{0, 0, is3D ? 0 : srcUpdate.layerIndex};
                WGPUTexelCopyTextureInfo src = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
                src.texture                  = srcUpdate.sourceTexture.get();
                src.mipLevel                 = srcUpdate.sourceLevel;
                src.origin                   = dst.origin;
                WGPUExtent3D copyExtent      = WGPUExtent3D{
                    static_cast<uint32_t>(srcUpdate.box.width),
                    static_cast<uint32_t>(srcUpdate.box.height),
                    is3D ? static_cast<uint32_t>(srcUpdate.box.depth) : srcUpdate.layerCount};
                if (!encoder.has_value())
                {
                    ANGLE_TRY(ensureEncoder());
                }
                mProcTable->commandEncoderCopyTextureToTexture(encoder.value().get(), &src, &dst,
                                                               &copyExtent);
            }
            break;
        }
    }
    currentLevelQueue->erase(currentLevelQueue->begin(), currentLevelQueue->begin() + flushedCount);

    return angle::Result::Continue;
}

angle::Result ImageHelper::flushSingleSubresourceStagedUpdates(
    ContextWgpu *contextWgpu,
    gl::LevelIndex levelGL,
    uint32_t layer,
    bool renderPassHasDepth,
    bool renderPassHasStencil,
    std::optional<ClearUpdate> *loadOpClearOut)
{
    *loadOpClearOut =
        getStagedClearForRenderPass(levelGL, layer, renderPassHasDepth, renderPassHasStencil);
    if (loadOpClearOut->has_value())
    {
        // All the updates of the layer are the clears, which the load operations replace.
        removeSingleSubresourceStagedUpdates(levelGL, layer, 1);
        return angle::Result::Continue;
    }
    return flushSingleLevelUpdates(contextWgpu, levelGL);
}

std::optional<ClearUpdate> ImageHelper::getStagedClearForRenderPass(gl::LevelIndex levelGL,
                                                                    uint32_t layer,
                                                                    bool renderPassHasDepth,
                                                                    bool renderPassHasStencil)
{
    // A render pass draws into one slice of a 3D texture, and its clears are recorded on their own.
    std::vector<SubresourceUpdate> *levelUpdates = getLevelUpdates(levelGL);
    if (!levelUpdates || mTextureDescriptor.dimension == WGPUTextureDimension_3D ||
        !isTextureLevelInAllocatedImage(levelGL))
    {
        return std::nullopt;
    }

    const WGPUExtent3D levelSize = getLevelSize(toWgpuLevel(levelGL));
    const gl::Box layerBox(0, 0, 0, static_cast<int>(levelSize.width),
                           static_cast<int>(levelSize.height), 1);
    const SubresourceUpdate *lastClear = nullptr;
    for (const SubresourceUpdate &update : *levelUpdates)
    {
        if (layer < update.layerIndex || layer - update.layerIndex >= update.layerCount)
        {
            continue;
        }
        // Staged clears clear all channels. The load operations can do a clear of exactly this
        // layer, of aspects that the render pass has. The clears must be of the same aspects, as
        // the render pass loads the aspects that the last one doesn't clear.
        const bool isLoadOpClear =
            update.updateSource == UpdateSource::Clear && update.layerIndex == layer &&
            update.layerCount == 1 && update.box == layerBox &&
            (!update.clearData.hasDepth || renderPassHasDepth) &&
            (!update.clearData.hasStencil || renderPassHasStencil) &&
            (!lastClear || (lastClear->clearData.hasDepth == update.clearData.hasDepth &&
                            lastClear->clearData.hasStencil == update.clearData.hasStencil));
        if (!isLoadOpClear)
        {
            // Other updates, such as uploads after the clear, are recorded in order.
            return std::nullopt;
        }
        lastClear = &update;
    }

    if (!lastClear)
    {
        return std::nullopt;
    }
    return lastClear->clearData;
}

bool ImageHelper::isUpdateInImage(const SubresourceUpdate &update) const
{
    if (!isTextureLevelInAllocatedImage(update.targetLevel))
    {
        return false;
    }
    const WGPUExtent3D levelSize = getLevelSize(toWgpuLevel(update.targetLevel));
    if (mTextureDescriptor.dimension != WGPUTextureDimension_3D &&
        static_cast<uint64_t>(update.layerIndex) + update.layerCount > levelSize.depthOrArrayLayers)
    {
        return false;
    }
    const gl::Box &box = update.box;
    if (update.updateSource == UpdateSource::Image)
    {
        // The copy of a level is of the whole level, of the same format.
        return update.sourceFormat == mTextureDescriptor.format &&
               update.sourceIntendedFormatID == mIntendedFormatID &&
               static_cast<uint32_t>(box.width) == levelSize.width &&
               static_cast<uint32_t>(box.height) == levelSize.height &&
               (mTextureDescriptor.dimension != WGPUTextureDimension_3D ||
                static_cast<uint32_t>(box.depth) == levelSize.depthOrArrayLayers);
    }
    return box.x >= 0 && box.y >= 0 && box.z >= 0 &&
           static_cast<uint64_t>(box.x) + box.width <= levelSize.width &&
           static_cast<uint64_t>(box.y) + box.height <= levelSize.height &&
           (mTextureDescriptor.dimension != WGPUTextureDimension_3D ||
            static_cast<uint64_t>(box.z) + box.depth <= levelSize.depthOrArrayLayers);
}

angle::Result ImageHelper::encodeClear(ContextWgpu *contextWgpu, const SubresourceUpdate &update)
{
    if ((mTextureDescriptor.usage & WGPUTextureUsage_RenderAttachment) == 0)
    {
        // All images that the backend creates can be render attachments.
        UNIMPLEMENTED();
        return angle::Result::Continue;
    }

    // The clear comes before the current render pass, unless it uses the image.
    CommandEncoderHandle encoder;
    ANGLE_TRY(contextWgpu->getCommandEncoderForImageUpdate(
        this, webgpu::RenderPassClosureReason::StagedClear, &encoder));

    const ClearUpdate &clearData = update.clearData;
    const bool isDepthStencil    = clearData.hasDepth || clearData.hasStencil;
    const bool is3D              = mTextureDescriptor.dimension == WGPUTextureDimension_3D;
    // Each layer, or slice of a 3D texture, is cleared in a render pass of its own.
    const uint32_t firstLayer = is3D ? static_cast<uint32_t>(update.box.z) : update.layerIndex;
    const uint32_t clearCount = is3D ? static_cast<uint32_t>(update.box.depth) : update.layerCount;
    TextureViewHandle textureView;
    for (uint32_t i = 0; i < clearCount; ++i)
    {
        // A 3D texture is rendered to through a view of the whole level and a depth slice.
        if (!is3D || i == 0)
        {
            ANGLE_TRY(createTextureViewSingleLevel(update.targetLevel, is3D ? 0 : firstLayer + i,
                                                   textureView, WGPUTextureAspect_All,
                                                   WGPUTextureFormat_Undefined));
        }

        PackedRenderPassDescriptor clearRenderPassDesc;
        if (isDepthStencil)
        {
            clearRenderPassDesc.depthStencilAttachment = CreateNewClearDepthStencilAttachment(
                clearData.clearValues.depthValue, clearData.clearValues.stencilValue, textureView,
                clearData.hasDepth, clearData.hasStencil);
        }
        else
        {
            clearRenderPassDesc.colorAttachments.push_back(CreateNewClearColorAttachment(
                clearData.clearValues.clearColor,
                is3D ? firstLayer + i : WGPU_DEPTH_SLICE_UNDEFINED, textureView));
        }

        // The clear is not a draw, so it is not counted by occlusion queries.
        RenderPassEncoderHandle renderPass =
            CreateRenderPass(mProcTable, encoder, clearRenderPassDesc, QuerySetHandle());
        mProcTable->renderPassEncoderEnd(renderPass.get());
    }

    return angle::Result::Continue;
}

WGPUTextureDescriptor ImageHelper::createTextureDescriptor(WGPUTextureUsage usage,
                                                           WGPUTextureDimension dimension,
                                                           WGPUExtent3D size,
                                                           WGPUTextureFormat format,
                                                           std::uint32_t mipLevelCount,
                                                           std::uint32_t sampleCount)
{
    WGPUTextureDescriptor textureDescriptor   = WGPU_TEXTURE_DESCRIPTOR_INIT;
    textureDescriptor.usage                   = usage;
    textureDescriptor.dimension               = dimension;
    textureDescriptor.size                    = size;
    textureDescriptor.format                  = format;
    textureDescriptor.mipLevelCount           = mipLevelCount;
    textureDescriptor.sampleCount             = sampleCount;
    textureDescriptor.viewFormatCount         = 0;
    return textureDescriptor;
}

angle::Result ImageHelper::stageTextureUpload(ContextWgpu *contextWgpu,
                                              const webgpu::Format &webgpuFormat,
                                              GLenum type,
                                              const gl::Extents &glExtents,
                                              GLuint inputRowPitch,
                                              GLuint inputDepthPitch,
                                              uint32_t outputRowPitch,
                                              uint32_t outputDepthPitch,
                                              uint32_t allocationSize,
                                              const gl::ImageIndex &index,
                                              const uint8_t *pixels,
                                              const gl::Offset &destOffset)
{
    if (pixels == nullptr || glExtents.empty())
    {
        return angle::Result::Continue;
    }
    mProcTable = webgpu::GetProcs(contextWgpu);
    gl::LevelIndex levelGL(index.getLevelIndex());
    // The data is converted into memory, and copied to a buffer when the update is recorded, so
    // that the upload needs no buffer of its own (see flushSingleLevelUpdates()).
    auto data = std::make_shared<angle::MemoryBuffer>();
    ANGLE_CHECK_GL_ALLOC(contextWgpu, data->resize(allocationSize));
    LoadImageFunctionInfo loadFunctionInfo = webgpuFormat.getTextureLoadFunction(type);
    loadFunctionInfo.loadFunction(contextWgpu->getImageLoadContext(), glExtents.width,
                                  glExtents.height, glExtents.depth, pixels, inputRowPitch,
                                  inputDepthPitch, data->data(), outputRowPitch, outputDepthPitch);

    WGPUTexelCopyBufferLayout textureDataLayout = WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT;
    textureDataLayout.bytesPerRow               = outputRowPitch;
    textureDataLayout.rowsPerImage              = glExtents.height;

    const SubresourceCopyRegion copyRegion = GetSubresourceCopyRegion(index, destOffset, glExtents);

    appendSubresourceUpdate(
        levelGL, SubresourceUpdate(UpdateSource::Texture, levelGL, copyRegion.layerIndex,
                                   copyRegion.layerCount, copyRegion.copyBox, std::move(data),
                                   textureDataLayout));
    return angle::Result::Continue;
}

void ImageHelper::stageTextureUploadFromBuffer(ContextWgpu *contextWgpu,
                                               const gl::ImageIndex &index,
                                               const gl::Offset &destOffset,
                                               const gl::Extents &glExtents,
                                               BufferHandle buffer,
                                               const WGPUTexelCopyBufferLayout &layout)
{
    if (glExtents.empty())
    {
        return;
    }
    mProcTable = webgpu::GetProcs(contextWgpu);
    gl::LevelIndex levelGL(index.getLevelIndex());
    const SubresourceCopyRegion copyRegion = GetSubresourceCopyRegion(index, destOffset, glExtents);
    appendSubresourceUpdate(
        levelGL,
        SubresourceUpdate(UpdateSource::Texture, levelGL, copyRegion.layerIndex,
                          copyRegion.layerCount, copyRegion.copyBox, std::move(buffer), layout));
}

void ImageHelper::stageClear(gl::LevelIndex targetLevel,
                             uint32_t layerIndex,
                             uint32_t layerCount,
                             const gl::Box &box,
                             const ClearUpdate &clearData)
{
    appendSubresourceUpdate(targetLevel, SubresourceUpdate(UpdateSource::Clear, targetLevel,
                                                           layerIndex, layerCount, box, clearData));
}

namespace
{
// The clear of EGL_ANGLE_robust_resource_initialization of an image of `actualFormat` that
// implements `intendedFormat`, of all its aspects.
ClearUpdate GetRobustResourceClear(const angle::Format &intendedFormat,
                                   const angle::Format &actualFormat)
{
    ClearUpdate clear              = {};
    clear.clearValues.depthValue   = 1.0f;
    clear.clearValues.stencilValue = 0;
    // Formats without alpha read alpha 1 (OpenGL ES 3.0 section 3.9.2.1, table 3.24), so an
    // emulated alpha channel, such as that of RGB8 stored as RGBA8, is initialized to 1. Emulated
    // red, green and blue channels read 0.
    const bool hasEmulatedAlpha  = intendedFormat.alphaBits == 0 && actualFormat.alphaBits > 0;
    clear.clearValues.clearColor = gl::ColorF(0.0f, 0.0f, 0.0f, hasEmulatedAlpha ? 1.0f : 0.0f);

    // Clear all aspects of the image, also those that the intended format doesn't have.
    clear.hasDepth         = actualFormat.depthBits > 0;
    clear.hasStencil       = actualFormat.stencilBits > 0;
    clear.clearsAllAspects = true;
    return clear;
}
}  // namespace

void ImageHelper::stageRobustResourceClear(const gl::ImageIndex &index,
                                           const gl::Extents &glExtents,
                                           const angle::Format &intendedFormat,
                                           const angle::Format &actualFormat,
                                           Storage storage)
{
    const ClearUpdate clear = GetRobustResourceClear(intendedFormat, actualFormat);
    const gl::LevelIndex level(index.getLevelIndex());

    // WebGPU fills new textures with zeros, so a texture that is created after this needs no clear
    // to zero: one of color without an emulated alpha channel, or of stencil only.
    const bool clearsToZero = !clear.hasDepth && clear.clearValues.clearColor.alpha == 0.0f;
    if (storage == Storage::New && clearsToZero)
    {
        return;
    }

    // 3D textures are cleared a whole level at a time.
    if (index.getType() == gl::TextureType::_3D)
    {
        stageClear(level, 0, 1, gl::Box(gl::kOffsetZero, glExtents), clear);
        return;
    }

    // A cube map level without a face clears all faces and a 2D array level without a layer clears
    // all layers. Each layer is cleared separately, so that a render pass into one layer can do the
    // clear of that layer with its load operations.
    uint32_t layerIndex = 0;
    uint32_t layerCount = 1;
    if (index.hasLayer())
    {
        layerIndex = static_cast<uint32_t>(index.getLayerIndex());
        layerCount = static_cast<uint32_t>(index.getLayerCount());
    }
    else if (index.getType() == gl::TextureType::CubeMap)
    {
        layerCount = gl::kCubeFaceCount;
    }
    else if (gl::IsArrayTextureType(index.getType()))
    {
        layerCount = static_cast<uint32_t>(glExtents.depth);
    }

    const gl::Box layerBox(0, 0, 0, glExtents.width, glExtents.height, 1);
    for (uint32_t layer = layerIndex; layer < layerIndex + layerCount; ++layer)
    {
        stageClear(level, layer, 1, layerBox, clear);
    }
}

namespace
{
// Restricts `clear`, of all the aspects of an image, to the aspects in `clearDepth` and
// `clearStencil` of a depth/stencil image. Returns false if it clears no aspect.
bool RestrictClearToAspects(bool clearDepth, bool clearStencil, ClearUpdate *clear)
{
    if (!clear->hasDepth && !clear->hasStencil)
    {
        return true;
    }
    clear->clearsAllAspects =
        (clearDepth || !clear->hasDepth) && (clearStencil || !clear->hasStencil);
    clear->hasDepth   = clear->hasDepth && clearDepth;
    clear->hasStencil = clear->hasStencil && clearStencil;
    return clear->hasDepth || clear->hasStencil;
}
}  // namespace

void ImageHelper::getLayerClearRegion(gl::LevelIndex levelGL,
                                      uint32_t layer,
                                      uint32_t *layerIndexOut,
                                      gl::Box *boxOut) const
{
    ASSERT(isTextureLevelInAllocatedImage(levelGL));
    const WGPUExtent3D levelSize = getLevelSize(toWgpuLevel(levelGL));
    const bool is3D              = mTextureDescriptor.dimension == WGPUTextureDimension_3D;
    *layerIndexOut               = is3D ? 0 : layer;
    *boxOut = gl::Box(0, 0, is3D ? static_cast<int>(layer) : 0, static_cast<int>(levelSize.width),
                      static_cast<int>(levelSize.height), 1);
}

void ImageHelper::stageRobustResourceClearOfLayer(gl::LevelIndex levelGL,
                                                  uint32_t layer,
                                                  bool clearDepth,
                                                  bool clearStencil)
{
    ClearUpdate clear = GetRobustResourceClear(angle::Format::Get(mIntendedFormatID),
                                               angle::Format::Get(mActualFormatID));
    if (!RestrictClearToAspects(clearDepth, clearStencil, &clear))
    {
        return;
    }

    uint32_t layerIndex = 0;
    gl::Box box;
    getLayerClearRegion(levelGL, layer, &layerIndex, &box);
    stageClear(levelGL, layerIndex, 1, box, clear);
}

void ImageHelper::removeStagedUpdatesSupersededByClearOfLayer(gl::LevelIndex levelGL,
                                                              uint32_t layer,
                                                              bool clearDepth,
                                                              bool clearStencil)
{
    if (!hasStagedUpdatesInLevel(levelGL) || !isTextureLevelInAllocatedImage(levelGL))
    {
        return;
    }
    // Only the aspects of the clear matter, not its values.
    ClearUpdate clear = GetRobustResourceClear(angle::Format::Get(mIntendedFormatID),
                                               angle::Format::Get(mActualFormatID));
    if (!RestrictClearToAspects(clearDepth, clearStencil, &clear))
    {
        return;
    }

    uint32_t layerIndex = 0;
    gl::Box box;
    getLayerClearRegion(levelGL, layer, &layerIndex, &box);
    removeStagedUpdatesSupersededBy(
        levelGL, SubresourceUpdate(UpdateSource::Clear, levelGL, layerIndex, 1, box, clear));
}

bool ImageHelper::hasStagedUpdatesInLevel(gl::LevelIndex levelGL) const
{
    return static_cast<size_t>(levelGL.get()) < mSubresourceQueue.size() &&
           !mSubresourceQueue[levelGL.get()].empty();
}

void ImageHelper::removeStagedUpdatesSupersededBy(gl::LevelIndex level,
                                                  const SubresourceUpdate &update)
{
    std::vector<SubresourceUpdate> *levelUpdates = getLevelUpdates(level);
    if (!levelUpdates)
    {
        return;
    }

    // An upload writes all aspects. A clear of some aspects of a depth/stencil image only
    // overwrites clears of those aspects.
    auto overwritesAspectsOf = [&update](const SubresourceUpdate &earlier) {
        if (update.updateSource != UpdateSource::Clear || update.clearData.clearsAllAspects)
        {
            return true;
        }
        return earlier.updateSource == UpdateSource::Clear &&
               (!earlier.clearData.hasDepth || update.clearData.hasDepth) &&
               (!earlier.clearData.hasStencil || update.clearData.hasStencil);
    };
    auto isSuperseded = [&](const SubresourceUpdate &earlier) {
        return earlier.layerIndex >= update.layerIndex &&
               static_cast<uint64_t>(earlier.layerIndex) + earlier.layerCount <=
                   static_cast<uint64_t>(update.layerIndex) + update.layerCount &&
               update.box.contains(earlier.box) && overwritesAspectsOf(earlier);
    };
    levelUpdates->erase(std::remove_if(levelUpdates->begin(), levelUpdates->end(), isSuperseded),
                        levelUpdates->end());
}

void ImageHelper::removeSingleSubresourceStagedUpdates(gl::LevelIndex levelToRemove,
                                                       uint32_t layerIndex,
                                                       uint32_t layerCount)
{
    std::vector<SubresourceUpdate> *updatesToClear = getLevelUpdates(levelToRemove);
    if (!updatesToClear || updatesToClear->size() == 0)
    {
        return;
    }

    for (int64_t i = updatesToClear->size() - 1; i >= 0; i--)
    {
        size_t index = static_cast<size_t>(i);
        // TODO(anglebug.com/420782526): maybe clear partial matches here. Vulkan backend does not.
        if ((*updatesToClear)[index].layerIndex == layerIndex &&
            (*updatesToClear)[index].layerCount == layerCount)
        {
            updatesToClear->erase(updatesToClear->begin() + index);
        }
    }
}

void ImageHelper::removeStagedUpdates(gl::LevelIndex levelToRemove)
{
    std::vector<SubresourceUpdate> *updateToClear = getLevelUpdates(levelToRemove);
    if (updateToClear)
    {
        updateToClear->clear();
    }
}

void ImageHelper::resetImage()
{
    mProcTable           = nullptr;
    mTexture             = nullptr;
    mTextureDescriptor   = WGPU_TEXTURE_DESCRIPTOR_INIT;
    mInitialized         = false;
    mFirstAllocatedLevel = gl::LevelIndex(0);
    onTextureChanged();
}

void ImageHelper::markUsedByRenderPass(const ContextWgpu *context)
{
    mRenderPassSerial = std::max(mRenderPassSerial, context->getRenderPassSerial());
}

bool ImageHelper::isUsedByRenderPass(const ContextWgpu *context) const
{
    return context->hasActiveRenderPass() && mRenderPassSerial >= context->getRenderPassSerial();
}

void ImageHelper::onTextureChanged()
{
    mTextureViews.clear();
    mTextureLifetime = mTexture ? std::make_shared<char>() : nullptr;
}

void ImageHelper::stageCopyOfLevel(gl::LevelIndex levelGL, uint32_t layerIndex, uint32_t layerCount)
{
    ASSERT(mInitialized && isTextureLevelInAllocatedImage(levelGL));
    const LevelIndex wgpuLevel   = toWgpuLevel(levelGL);
    const WGPUExtent3D levelSize = getLevelSize(wgpuLevel);
    const bool is3D              = mTextureDescriptor.dimension == WGPUTextureDimension_3D;
    const gl::Box box(0, 0, 0, static_cast<int>(levelSize.width),
                      static_cast<int>(levelSize.height),
                      is3D ? static_cast<int>(levelSize.depthOrArrayLayers) : 1);
    if (mSubresourceQueue.size() <= static_cast<size_t>(levelGL.get()))
    {
        mSubresourceQueue.resize(levelGL.get() + 1);
    }
    // The updates staged for the level are not in the image yet, so they come after the copy.
    std::vector<SubresourceUpdate> &levelUpdates = mSubresourceQueue[levelGL.get()];
    levelUpdates.insert(
        levelUpdates.begin(),
        SubresourceUpdate(levelGL, layerIndex, layerCount, box, mTexture, wgpuLevel.get(),
                          mTextureDescriptor.format, mIntendedFormatID));
}

angle::Result ImageHelper::flushSingleLevelUpdatesBeforeCopy(ContextWgpu *contextWgpu,
                                                             const gl::ImageIndex &dstIndex,
                                                             const gl::Offset &dstOffset,
                                                             const gl::Extents &extents)
{
    // A copy of a whole layer, of all its aspects, supersedes all the updates staged for the layer.
    // A partial copy supersedes only those inside its region, and the others are recorded first.
    const gl::LevelIndex levelGL(dstIndex.getLevelIndex());
    const SubresourceCopyRegion copyRegion = GetSubresourceCopyRegion(dstIndex, dstOffset, extents);
    removeStagedUpdatesSupersededBy(
        levelGL, SubresourceUpdate(UpdateSource::Texture, levelGL, copyRegion.layerIndex,
                                   copyRegion.layerCount, copyRegion.copyBox, BufferHandle(),
                                   WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT));
    return flushSingleLevelUpdates(contextWgpu, levelGL);
}

angle::Result ImageHelper::CopyImage(ContextWgpu *contextWgpu,
                                     ImageHelper *srcImage,
                                     const gl::ImageIndex &dstIndex,
                                     const gl::Offset &dstOffset,
                                     gl::LevelIndex sourceLevelGL,
                                     uint32_t sourceLayer,
                                     const gl::Box &sourceBox,
                                     WGPUTextureAspect aspect)
{
    gl::LevelIndex dstLevel(dstIndex.getLevelIndex());
    uint32_t dstLayerOrZOffset = dstIndex.hasLayer() ? dstIndex.getLayerIndex() : dstOffset.z;

    WGPUTexelCopyTextureInfo src = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
    src.texture                  = srcImage->getTexture().get();
    src.mipLevel                 = srcImage->toWgpuLevel(sourceLevelGL).get();
    src.origin.x                 = static_cast<uint32_t>(sourceBox.x);
    src.origin.y                 = static_cast<uint32_t>(sourceBox.y);
    src.origin.z                 = sourceLayer;
    src.aspect                   = aspect;

    WGPUTexelCopyTextureInfo dst = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
    dst.texture                  = mTexture.get();
    dst.mipLevel                 = toWgpuLevel(dstLevel).get();
    dst.origin.x                 = static_cast<uint32_t>(dstOffset.x);
    dst.origin.y                 = static_cast<uint32_t>(dstOffset.y);
    dst.origin.z                 = dstLayerOrZOffset;
    dst.aspect                   = aspect;

    WGPUExtent3D copySize = {static_cast<uint32_t>(sourceBox.width),
                             static_cast<uint32_t>(sourceBox.height),
                             static_cast<uint32_t>(sourceBox.depth)};

    webgpu::CommandEncoderHandle encoder;
    ANGLE_TRY(contextWgpu->getCurrentCommandEncoder(
        webgpu::RenderPassClosureReason::CopyTextureToTexture, &encoder));
    mProcTable->commandEncoderCopyTextureToTexture(encoder.get(), &src, &dst, &copySize);

    return angle::Result::Continue;
}

angle::Result ImageHelper::copyImageCpuReadback(const gl::Context *context,
                                                const gl::ImageIndex &index,
                                                const gl::Rectangle &sourceArea,
                                                const gl::Offset &dstOffset,
                                                const gl::Extents &dstExtent,
                                                const gl::InternalFormat &formatInfo,
                                                ImageHelper *srcImage,
                                                gl::LevelIndex srcLevel,
                                                uint32_t srcLayer,
                                                bool srcFlipY)
{
    if (sourceArea.width == 0 || sourceArea.height == 0 || dstExtent.empty())
    {
        return angle::Result::Continue;
    }

    ContextWgpu *contextWgpu = GetImpl(context);
    mProcTable               = webgpu::GetProcs(contextWgpu);

    const webgpu::Format &dstWebgpuFormat = contextWgpu->getFormat(formatInfo.sizedInternalFormat);
    const angle::Format &storageFormat    = dstWebgpuFormat.getActualImageFormat();
    LoadImageFunctionInfo loadFunctionInfo =
        dstWebgpuFormat.getTextureLoadFunction(formatInfo.type);

    uint32_t allocationSize;
    uint32_t outputRowPitch;
    ANGLE_TRY(GetCheckedAllocationSizeAndRowPitch(storageFormat.pixelBytes, sourceArea.width,
                                                  sourceArea.height, &outputRowPitch,
                                                  &allocationSize));

    BufferHelper stagingBuffer;
    ANGLE_TRY(stagingBuffer.initBuffer(contextWgpu, allocationSize,
                                       WGPUBufferUsage_CopySrc | WGPUBufferUsage_CopyDst,
                                       MapAtCreation::Yes));

    angle::Span<uint8_t> stagingData = stagingBuffer.getMapWritePointer(0, allocationSize);
    const angle::Format &copyFormat =
        GetFormatFromFormatType(formatInfo.internalFormat, formatInfo.type);
    PackPixelsParams packPixelsParams(sourceArea, copyFormat, static_cast<GLuint>(outputRowPitch),
                                      false, nullptr, 0);

    // A flipped source has the rows of the GL window coordinates in reverse order, from the last
    // row of its level, as for FramebufferWgpu::readPixels().
    gl::Rectangle readArea = sourceArea;
    if (srcFlipY)
    {
        readArea.y =
            static_cast<int>(srcImage->getLevelSize(srcImage->toWgpuLevel(srcLevel)).height) -
            sourceArea.y - sourceArea.height;
        packPixelsParams.reverseRowOrder = true;
    }

    if (loadFunctionInfo.requiresConversion)
    {
        // When a conversion is required, we need to use the loadFunction to read from a temporary
        // buffer instead so its an even slower path.
        angle::MemoryBuffer memoryBuffer;
        if (!memoryBuffer.resize(allocationSize))
        {
            return angle::Result::Stop;
        }

        // Read into the scratch buffer
        ANGLE_TRY(srcImage->readPixels(contextWgpu, readArea, packPixelsParams,
                                       srcImage->toWgpuLevel(srcLevel), srcLayer,
                                       memoryBuffer.data()));

        // Load from scratch buffer to our pixel buffer
        loadFunctionInfo.loadFunction(contextWgpu->getImageLoadContext(), sourceArea.width,
                                      sourceArea.height, 1, memoryBuffer.data(),
                                      packPixelsParams.outputPitch, 0, stagingData.data(),
                                      outputRowPitch, 0);
    }
    else
    {
        // We read directly from the framebuffer into our pixel buffer.
        ANGLE_TRY(srcImage->readPixels(contextWgpu, readArea, packPixelsParams,
                                       srcImage->toWgpuLevel(srcLevel), srcLayer,
                                       stagingData.data()));
    }

    ANGLE_TRY(stagingBuffer.unmap());

    WGPUTexelCopyBufferLayout textureDataLayout = WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT;
    textureDataLayout.bytesPerRow               = outputRowPitch;
    textureDataLayout.rowsPerImage              = sourceArea.height;

    gl::LevelIndex levelGL(index.getLevelIndex());
    const SubresourceCopyRegion copyRegion = GetSubresourceCopyRegion(index, dstOffset, dstExtent);

    appendSubresourceUpdate(levelGL,
                            SubresourceUpdate(UpdateSource::Texture, levelGL, copyRegion.layerIndex,
                                              copyRegion.layerCount, copyRegion.copyBox,
                                              stagingBuffer.getBuffer(), textureDataLayout));

    return angle::Result::Continue;
}

// static
angle::Result ImageHelper::getReadPixelsParams(rx::ContextWgpu *contextWgpu,
                                               const gl::PixelPackState &packState,
                                               gl::Buffer *packBuffer,
                                               GLenum format,
                                               GLenum type,
                                               const gl::Rectangle &area,
                                               const gl::Rectangle &clippedArea,
                                               rx::PackPixelsParams *paramsOut,
                                               GLuint *skipBytesOut)
{
    const gl::InternalFormat &sizedFormatInfo = gl::GetInternalFormatInfo(format, type);

    GLuint outputPitch = 0;
    ANGLE_CHECK_GL_MATH(contextWgpu, sizedFormatInfo.computeRowSkipBytes(
                                         type, area.width, packState, &outputPitch, skipBytesOut));

    ANGLE_TRY(GetPackPixelsParams(sizedFormatInfo, outputPitch, packState, packBuffer, area,
                                  clippedArea, paramsOut, skipBytesOut));
    return angle::Result::Continue;
}

angle::Result ImageHelper::readPixels(rx::ContextWgpu *contextWgpu,
                                      const gl::Rectangle &area,
                                      const rx::PackPixelsParams &packPixelsParams,
                                      webgpu::LevelIndex level,
                                      uint32_t layer,
                                      void *pixels)
{
    if (mActualFormatID == angle::FormatID::NONE)
    {
        // Unimplemented texture format
        UNIMPLEMENTED();
        return angle::Result::Stop;
    }

    webgpu::CommandEncoderHandle encoder;
    ANGLE_TRY(contextWgpu->getCurrentCommandEncoder(
        webgpu::RenderPassClosureReason::CopyBufferToTexture, &encoder));

    const angle::Format &actualFormat = angle::Format::Get(mActualFormatID);
    uint32_t textureBytesPerRow =
        roundUp(actualFormat.pixelBytes * area.width, kCopyBufferAlignment);
    WGPUTexelCopyBufferLayout textureDataLayout = WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT;
    textureDataLayout.bytesPerRow  = textureBytesPerRow;
    textureDataLayout.rowsPerImage = area.height;

    size_t allocationSize = textureBytesPerRow * area.height;

    BufferHelper bufferHelper;
    ANGLE_TRY(bufferHelper.initBuffer(contextWgpu, allocationSize,
                                      WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst,
                                      MapAtCreation::No));
    WGPUTexelCopyBufferInfo copyBuffer = WGPU_TEXEL_COPY_BUFFER_INFO_INIT;
    copyBuffer.buffer                  = bufferHelper.getBuffer().get();
    copyBuffer.layout = textureDataLayout;

    WGPUTexelCopyTextureInfo copyTexture = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
    copyTexture.origin.x = area.x;
    copyTexture.origin.y = area.y;
    copyTexture.origin.z = layer;
    copyTexture.texture  = mTexture.get();
    copyTexture.mipLevel = level.get();

    WGPUExtent3D copySize = WGPU_EXTENT_3D_INIT;
    copySize.width  = area.width;
    copySize.height = area.height;
    mProcTable->commandEncoderCopyTextureToBuffer(encoder.get(), &copyTexture, &copyBuffer,
                                                  &copySize);

    ANGLE_TRY(contextWgpu->flush(webgpu::RenderPassClosureReason::GLReadPixels));

    ANGLE_TRY(bufferHelper.mapImmediate(contextWgpu, WGPUMapMode_Read, 0, allocationSize));
    angle::Span<const uint8_t> readPixelBuffer = bufferHelper.getMapReadPointer(0, allocationSize);
    PackPixels(packPixelsParams, actualFormat, textureBytesPerRow, readPixelBuffer.data(),
               static_cast<uint8_t *>(pixels));
    return angle::Result::Continue;
}

angle::Result ImageHelper::createTextureViewSingleLevel(gl::LevelIndex targetLevel,
                                                        uint32_t layerIndex,
                                                        TextureViewHandle &textureViewOut,
                                                        WGPUTextureAspect aspect,
                                                        WGPUTextureFormat format)
{
    return createTextureView(targetLevel, /*levelCount=*/1, layerIndex, /*arrayLayerCount=*/1,
                             textureViewOut, WGPUTextureViewDimension_Undefined, aspect, format);
}

angle::Result ImageHelper::createFullTextureView(TextureViewHandle &textureViewOut,
                                                 WGPUTextureViewDimension desiredViewDimension)
{
    return createTextureView(mFirstAllocatedLevel, mTextureDescriptor.mipLevelCount, 0,
                             mTextureDescriptor.size.depthOrArrayLayers, textureViewOut,
                             desiredViewDimension, WGPUTextureAspect_All,
                             WGPUTextureFormat_Undefined);
}

angle::Result ImageHelper::createTextureView(
    gl::LevelIndex targetLevel,
    uint32_t levelCount,
    uint32_t layerIndex,
    uint32_t arrayLayerCount,
    TextureViewHandle &textureViewOut,
    Optional<WGPUTextureViewDimension> desiredViewDimension,
    WGPUTextureAspect aspect,
    WGPUTextureFormat format)
{
    if (!isTextureLevelInAllocatedImage(targetLevel))
    {
        return angle::Result::Stop;
    }
    WGPUTextureViewDescriptor textureViewDesc = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
    textureViewDesc.aspect                    = aspect;
    textureViewDesc.baseArrayLayer =
        (mTextureDescriptor.dimension == WGPUTextureDimension_3D) ? 0 : layerIndex;
    textureViewDesc.arrayLayerCount =
        (mTextureDescriptor.dimension == WGPUTextureDimension_3D) ? 1 : arrayLayerCount;
    textureViewDesc.baseMipLevel  = toWgpuLevel(targetLevel).get();
    textureViewDesc.mipLevelCount = levelCount;
    if (!desiredViewDimension.valid())
    {
        switch (mTextureDescriptor.dimension)
        {
            case WGPUTextureDimension_Undefined:
                textureViewDesc.dimension = WGPUTextureViewDimension_Undefined;
                break;
            case WGPUTextureDimension_1D:
                textureViewDesc.dimension = WGPUTextureViewDimension_1D;
                break;
            case WGPUTextureDimension_2D:
                textureViewDesc.dimension = WGPUTextureViewDimension_2D;
                break;
            case WGPUTextureDimension_3D:
                textureViewDesc.dimension = WGPUTextureViewDimension_3D;
                break;
            default:
                UNIMPLEMENTED();
                return angle::Result::Stop;
        }
    }
    else
    {
        textureViewDesc.dimension = desiredViewDimension.value();
    }

    if (format != WGPUTextureFormat_Undefined)
    {
        textureViewDesc.format = format;
    }
    else
    {
        textureViewDesc.format = mTextureDescriptor.format;
        if (aspect == WGPUTextureAspect_DepthOnly)
        {
            textureViewDesc.format = GetDepthOnlyFormat(mTextureDescriptor.format);
        }
        else if (aspect == WGPUTextureAspect_StencilOnly)
        {
            textureViewDesc.format = GetStencilOnlyFormat(mTextureDescriptor.format);
        }
    }

    GetPerfCounters().textureViews++;
    textureViewOut = TextureViewHandle::Acquire(
        mProcTable, mProcTable->textureCreateView(mTexture.get(), &textureViewDesc));
    return angle::Result::Continue;
}

angle::Result ImageHelper::getTextureView(gl::LevelIndex targetLevel,
                                          uint32_t levelCount,
                                          uint32_t layerIndex,
                                          uint32_t arrayLayerCount,
                                          WGPUTextureViewDimension viewDimension,
                                          WGPUTextureAspect aspect,
                                          WGPUTextureFormat format,
                                          TextureViewHandle *textureViewOut)
{
    for (const CachedTextureView &cachedView : mTextureViews)
    {
        if (cachedView.targetLevel == targetLevel && cachedView.levelCount == levelCount &&
            cachedView.layerIndex == layerIndex && cachedView.arrayLayerCount == arrayLayerCount &&
            cachedView.viewDimension == viewDimension && cachedView.aspect == aspect &&
            cachedView.format == format)
        {
            *textureViewOut = cachedView.view;
            return angle::Result::Continue;
        }
    }

    TextureViewHandle view;
    ANGLE_TRY(createTextureView(targetLevel, levelCount, layerIndex, arrayLayerCount, view,
                                viewDimension, aspect, format));

    // A texture is sampled through a view of its levels from the base level to the maximum level,
    // or of only its base level, and of all its layers, for each of the dimensions of the samplers
    // that sample it, so it has few of them. The oldest view is released when it has more. A bind
    // group keeps its views, so a released view stays valid for the bind groups that use it.
    constexpr size_t kMaxTextureViews = 16;
    if (mTextureViews.size() >= kMaxTextureViews)
    {
        mTextureViews.erase(mTextureViews.begin());
    }
    mTextureViews.push_back({targetLevel, levelCount, layerIndex, arrayLayerCount, viewDimension,
                             aspect, format, view});

    *textureViewOut = std::move(view);
    return angle::Result::Continue;
}

gl::LevelIndex ImageHelper::getLastAllocatedLevel() const
{
    return mFirstAllocatedLevel + mTextureDescriptor.mipLevelCount - 1;
}

LevelIndex ImageHelper::toWgpuLevel(gl::LevelIndex levelIndexGl) const
{
    return gl_wgpu::getLevelIndex(levelIndexGl, mFirstAllocatedLevel);
}

gl::LevelIndex ImageHelper::toGlLevel(LevelIndex levelIndexWgpu) const
{
    return wgpu_gl::GetLevelIndex(levelIndexWgpu, mFirstAllocatedLevel);
}

bool ImageHelper::isTextureLevelInAllocatedImage(gl::LevelIndex textureLevel) const
{
    if (!mInitialized || textureLevel < mFirstAllocatedLevel)
    {
        return false;
    }
    LevelIndex wgpuTextureLevel = toWgpuLevel(textureLevel);
    return wgpuTextureLevel < LevelIndex(mTextureDescriptor.mipLevelCount);
}

WGPUExtent3D ImageHelper::getLevelSize(LevelIndex wgpuLevel) const
{
    WGPUExtent3D copyExtent = mTextureDescriptor.size;
    // https://www.w3.org/TR/webgpu/#abstract-opdef-logical-miplevel-specific-texture-extent
    copyExtent.width  = std::max(1u, copyExtent.width >> wgpuLevel.get());
    copyExtent.height = std::max(1u, copyExtent.height >> wgpuLevel.get());
    if (mTextureDescriptor.dimension == WGPUTextureDimension_3D)
    {
        copyExtent.depthOrArrayLayers =
            std::max(1u, copyExtent.depthOrArrayLayers >> wgpuLevel.get());
    }
    return copyExtent;
}

void ImageHelper::appendSubresourceUpdate(gl::LevelIndex level, SubresourceUpdate &&update)
{
    if (mSubresourceQueue.size() <= static_cast<size_t>(level.get()))
    {
        mSubresourceQueue.resize(level.get() + 1);
    }
    // As on Vulkan (ImageHelper::removeSupersededUpdates), an update doesn't wait behind the ones
    // that it overwrites, such as a robust resource initialization clear before a glTexImage2D
    // upload of the whole level.
    removeStagedUpdatesSupersededBy(level, update);
    mSubresourceQueue[level.get()].emplace_back(std::move(update));
    onStateChange(angle::SubjectMessage::SubjectChanged);
}

std::vector<SubresourceUpdate> *ImageHelper::getLevelUpdates(gl::LevelIndex level)
{
    return static_cast<size_t>(level.get()) < mSubresourceQueue.size()
               ? &mSubresourceQueue[level.get()]
               : nullptr;
}

BufferHelper::BufferHelper() {}

BufferHelper::~BufferHelper() {}

void BufferHelper::reset()
{
    mProcTable = nullptr;
    mBuffer = nullptr;
    mMappedState.reset();
    mUnsubmittedCommandsSerial = 0;
}

angle::Result BufferHelper::initBuffer(ContextWgpu *context,
                                       size_t size,
                                       WGPUBufferUsage usage,
                                       MapAtCreation mappedAtCreation)
{
    const DawnProcTable *wgpu = context->getProcs();

    // On a lost device, WebGPU makes an invalid buffer without an error: the error scope captures
    // nothing, and the mapped range of a buffer of zero bytes may be null also when the buffer is
    // valid. An error scope pushed on a lost device is never popped either. Check for the loss
    // before the creation, which keeps the current buffer.
    ANGLE_TRY(context->checkDeviceLost());

    // The uniform buffers of WGSL have sizes that are multiples of 16 bytes, so a buffer of the
    // uniform usage has the bytes up to the next multiple of 16 for its bindings.
    const size_t sizeAlignment = (usage & WGPUBufferUsage_Uniform)
                                     ? std::max<size_t>(kBufferSizeAlignment, 16)
                                     : kBufferSizeAlignment;
    // WebGPU fails the creation of a buffer larger than the maxBufferSize limit of the device. A
    // size that rounds up past the largest size_t is larger too.
    size_t safeBufferSize = 0;
    if (!rx::CheckedRoundUpPow2(size, sizeAlignment).AssignIfValid(&safeBufferSize) ||
        safeBufferSize > context->getDisplay()->getLimitsWgpu().maxBufferSize)
    {
        return HandleBufferAllocationFailure(context,
                                             "The buffer is larger than the maxBufferSize of the "
                                             "WebGPU device.");
    }

    WGPUBufferDescriptor descriptor = WGPU_BUFFER_DESCRIPTOR_INIT;
    descriptor.size             = safeBufferSize;
    descriptor.usage            = usage;
    descriptor.mappedAtCreation = mappedAtCreation == MapAtCreation::Yes;

    // When WebGPU cannot allocate a buffer, it makes an invalid buffer, or no buffer. An invalid
    // buffer that is mapped at creation has no mapped range. One that is not is only told apart
    // by the out-of-memory error, which an error scope captures. The buffers that are not mapped
    // at creation are made less often than the ones that are, which are made for each draw that
    // streams data, so only their creation waits for the error scope.
    std::optional<ErrorScope> outOfMemoryScope;
    if (mappedAtCreation == MapAtCreation::No && !context->getFeatures().avoidWaitAny.enabled)
    {
        outOfMemoryScope.emplace(wgpu, context->getInstance(), context->getDevice(),
                                 WGPUErrorFilter_OutOfMemory);
    }

    GetPerfCounters().buffers++;
    webgpu::BufferHandle buffer = webgpu::BufferHandle::Acquire(
        wgpu, wgpu->deviceCreateBuffer(context->getDevice().get(), &descriptor));

    if (outOfMemoryScope)
    {
        ANGLE_TRY(outOfMemoryScope->PopScope(context, __FILE__, ANGLE_FUNCTION, __LINE__));
    }
    // The mapped range of a buffer of zero bytes may be null.
    if (!buffer || (mappedAtCreation == MapAtCreation::Yes && safeBufferSize > 0 &&
                    !wgpu->bufferGetMappedRange(buffer.get(), 0, safeBufferSize)))
    {
        return HandleBufferAllocationFailure(context, "Failed to allocate a WebGPU buffer.");
    }

    // A buffer that fails to be created leaves the previous one in place.
    mProcTable = wgpu;
    mBuffer    = std::move(buffer);
    if (mappedAtCreation == MapAtCreation::Yes)
    {
        mMappedState = {WGPUMapMode_Read | WGPUMapMode_Write, 0, safeBufferSize};
    }
    else
    {
        mMappedState.reset();
    }

    mRequestedSize             = size;
    mUnsubmittedCommandsSerial = 0;

    return angle::Result::Continue;
}

angle::Result BufferHelper::mapImmediate(ContextWgpu *context,
                                         WGPUMapMode mode,
                                         size_t offset,
                                         size_t size)
{
    ASSERT(!mMappedState.has_value());

    WGPUMapAsyncStatus mapResult               = WGPUMapAsyncStatus_Error;
    WGPUBufferMapCallbackInfo mapAsyncCallback = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
    mapAsyncCallback.mode                      = WGPUCallbackMode_WaitAnyOnly;
    mapAsyncCallback.callback = [](WGPUMapAsyncStatus status, struct WGPUStringView message,
                                   void *userdata1, void *userdata2) {
        WGPUMapAsyncStatus *pStatus = reinterpret_cast<WGPUMapAsyncStatus *>(userdata1);
        ASSERT(userdata2 == nullptr);

        *pStatus = status;
    };
    mapAsyncCallback.userdata1 = &mapResult;

    size_t safeBufferMapOffset = GetSafeBufferMapOffset(offset);
    size_t safeBufferMapSize   = GetSafeBufferMapSize(offset, size);
    WGPUFutureWaitInfo waitInfo;
    waitInfo.future = mProcTable->bufferMapAsync(mBuffer.get(), mode, safeBufferMapOffset,
                                                 safeBufferMapSize, mapAsyncCallback);

    webgpu::InstanceHandle instance = context->getDisplay()->getInstance();
    ANGLE_WGPU_TRY(context, mProcTable->instanceWaitAny(instance.get(), 1, &waitInfo, -1));
    ANGLE_WGPU_TRY(context, mapResult);

    ASSERT(waitInfo.completed);

    // The mapping of the buffer in the memory of the process may still fail.
    if (safeBufferMapSize > 0 && !mProcTable->bufferGetConstMappedRange(
                                     mBuffer.get(), safeBufferMapOffset, safeBufferMapSize))
    {
        mProcTable->bufferUnmap(mBuffer.get());
        return HandleBufferAllocationFailure(context, "Failed to map a WebGPU buffer.");
    }

    mMappedState = {mode, safeBufferMapOffset, safeBufferMapSize};

    return angle::Result::Continue;
}

angle::Result BufferHelper::unmap()
{
    if (mMappedState.has_value())
    {
        mProcTable->bufferUnmap(mBuffer.get());
        mMappedState.reset();
    }
    return angle::Result::Continue;
}

angle::Span<uint8_t> BufferHelper::getMapWritePointer(size_t offset, size_t size) const
{
    ASSERT(mProcTable->bufferGetMapState(mBuffer.get()) == WGPUBufferMapState_Mapped);
    ASSERT(mMappedState.has_value());
    ASSERT(mMappedState->offset <= offset);
    ASSERT(mMappedState->offset + mMappedState->size >= offset + size);

    size_t safeOffset = GetSafeBufferMapOffset(offset);
    size_t safeSize   = GetSafeBufferMapSize(offset, size);
    void *mapPtr      = mProcTable->bufferGetMappedRange(mBuffer.get(), safeOffset, safeSize);
    ASSERT(mapPtr);

    // SAFETY: wgpuBufferGetMappedRange() returns the range of safeSize bytes at safeOffset.
    angle::Span<uint8_t> mappedRange =
        ANGLE_UNSAFE_BUFFERS(angle::Span<uint8_t>(static_cast<uint8_t *>(mapPtr), safeSize));
    return mappedRange.subspan(offset - safeOffset, size);
}

angle::Span<const uint8_t> BufferHelper::getMapReadPointer(size_t offset, size_t size) const
{
    ASSERT(mProcTable->bufferGetMapState(mBuffer.get()) == WGPUBufferMapState_Mapped);
    ASSERT(mMappedState.has_value());
    ASSERT(mMappedState->offset <= offset);
    ASSERT(mMappedState->offset + mMappedState->size >= offset + size);

    size_t safeOffset = GetSafeBufferMapOffset(offset);
    size_t safeSize   = GetSafeBufferMapSize(offset, size);
    // wgpuBufferGetConstMappedRange is used for reads whereas wgpuBufferGetMappedRange is only used
    // for writes.
    const void *mapPtr = mProcTable->bufferGetConstMappedRange(mBuffer.get(), safeOffset, safeSize);
    ASSERT(mapPtr);

    // SAFETY: wgpuBufferGetConstMappedRange() returns the range of safeSize bytes at safeOffset.
    angle::Span<const uint8_t> mappedRange = ANGLE_UNSAFE_BUFFERS(
        angle::Span<const uint8_t>(static_cast<const uint8_t *>(mapPtr), safeSize));
    return mappedRange.subspan(offset - safeOffset, size);
}

const std::optional<BufferMapState> &BufferHelper::getMappedState() const
{
    return mMappedState;
}

bool BufferHelper::canMapForRead() const
{
    return (mMappedState.has_value() && (mMappedState->mode & WGPUMapMode_Read)) ||
           (mBuffer && (mProcTable->bufferGetUsage(mBuffer.get()) & WGPUBufferUsage_MapRead));
}

bool BufferHelper::canMapForWrite() const
{
    return (mMappedState.has_value() && (mMappedState->mode & WGPUMapMode_Write)) ||
           (mBuffer && (mProcTable->bufferGetUsage(mBuffer.get()) & WGPUBufferUsage_MapWrite));
}

bool BufferHelper::canCopyFrom() const
{
    return mBuffer && (mProcTable->bufferGetUsage(mBuffer.get()) & WGPUBufferUsage_CopySrc);
}

bool BufferHelper::isMappedForRead() const
{
    return mMappedState.has_value() && (mMappedState->mode & WGPUMapMode_Read);
}
bool BufferHelper::isMappedForWrite() const
{
    return mMappedState.has_value() && (mMappedState->mode & WGPUMapMode_Write);
}

webgpu::BufferHandle BufferHelper::getBuffer() const
{
    return mBuffer;
}

BufferSlice BufferHelper::slice() const
{
    return BufferSlice(mProcTable, mBuffer);
}

uint64_t BufferHelper::requestedSize() const
{
    return mRequestedSize;
}

uint64_t BufferHelper::actualSize() const
{
    return mBuffer ? mProcTable->bufferGetSize(mBuffer.get()) : 0;
}

angle::Result BufferHelper::readDataImmediate(ContextWgpu *context,
                                              size_t offset,
                                              size_t size,
                                              webgpu::RenderPassClosureReason reason,
                                              BufferReadback *result)
{
    ASSERT(result);

    // The copy starts at the offset rounded down to the copy alignment.
    size_t safeCopyOffset = rx::roundDownPow2(offset, webgpu::kBufferCopyToBufferAlignment);

    // A buffer object whose data store glBufferData never defined has the size 0 (the OpenGL ES 3.0
    // specification, section 2.10.1), and no WebGPU buffer. A range that is all past the end of the
    // buffer, as all ranges of such a buffer are, reads as zeros, as the part of a range past the
    // end of the buffer does below, without a copy or a wait for the GPU.
    if (!valid() || safeCopyOffset >= slice().size())
    {
        result->zeros.assign(size, 0);
        result->data = result->zeros;
        return angle::Result::Continue;
    }

    if (getMappedState())
    {
        ANGLE_TRY(unmap());
    }

    size_t offsetAdjustment = offset - safeCopyOffset;
    size_t copySize = roundUpPow2(size + offsetAdjustment, webgpu::kBufferCopyToBufferAlignment);

    // Create a staging buffer just big enough for this copy but aligned for both copying and
    // mapping.
    const size_t stagingBufferSize = roundUpPow2(
        copySize,
        std::max(webgpu::kBufferCopyToBufferAlignment, webgpu::kBufferMapOffsetAlignment));

    ANGLE_TRY(result->buffer.initBuffer(context, stagingBufferSize,
                                        WGPUBufferUsage_CopyDst | WGPUBufferUsage_MapRead,
                                        webgpu::MapAtCreation::No));

    // Copy the source buffer to staging and flush the commands
    webgpu::CommandEncoderHandle commandEncoder;
    ANGLE_TRY(context->getCurrentCommandEncoder(reason, &commandEncoder));
    // The range may extend past the end of the buffer, for example when reading back out-of-bounds
    // vertex data in a non-robust context. Copy only the part within the buffer. The rest of the
    // staging buffer reads as zeros.
    BufferSlice source      = slice();
    uint64_t availableSize  = safeCopyOffset < source.size() ? source.size() - safeCopyOffset : 0;
    uint64_t sourceCopySize = std::min<uint64_t>(copySize, availableSize);
    if (sourceCopySize > 0)
    {
        CopyBufferToBuffer(mProcTable, commandEncoder,
                           source.subslice(safeCopyOffset, sourceCopySize),
                           result->buffer.slice().subslice(0, sourceCopySize));
    }

    ANGLE_TRY(context->flush(reason));

    // Read back from the staging buffer and compute the index range
    ANGLE_TRY(result->buffer.mapImmediate(context, WGPUMapMode_Read, offsetAdjustment, size));
    result->data = result->buffer.getMapReadPointer(offsetAdjustment, size);

    return angle::Result::Continue;
}

angle::Result BufferHelper::recordWriteData(ContextWgpu *context,
                                            size_t offset,
                                            angle::Span<const uint8_t> data)
{
    size_t size = data.size();
    ASSERT(!mMappedState.has_value());
    ASSERT(offset % kBufferCopyToBufferAlignment == 0);
    ASSERT(size % kBufferCopyToBufferAlignment == 0);
    ASSERT(size > 0);

    BufferHelper stagingBuffer;
    ANGLE_TRY(stagingBuffer.initBuffer(
        context, size, WGPUBufferUsage_CopySrc | WGPUBufferUsage_MapWrite, MapAtCreation::Yes));
    stagingBuffer.getMapWritePointer(0, size).copy_from(data);
    ANGLE_TRY(stagingBuffer.unmap());

    webgpu::CommandEncoderHandle commandEncoder;
    ANGLE_TRY(
        context->getCurrentCommandEncoder(RenderPassClosureReason::BufferUpdate, &commandEncoder));
    mProcTable->commandEncoderCopyBufferToBuffer(
        commandEncoder.get(), stagingBuffer.getBuffer().get(), 0, mBuffer.get(), offset, size);
    markUsedByUnsubmittedCommands(context);

    return angle::Result::Continue;
}

void BufferHelper::markUsedByUnsubmittedCommands(const ContextWgpu *context)
{
    mUnsubmittedCommandsSerial =
        std::max(mUnsubmittedCommandsSerial, context->getUnsubmittedCommandsSerial());
}

bool BufferHelper::isUsedByUnsubmittedCommands(const ContextWgpu *context) const
{
    // Conservative: also true when only another context, with a larger serial, uses the buffer.
    return mUnsubmittedCommandsSerial >= context->getUnsubmittedCommandsSerial();
}

}  // namespace webgpu
}  // namespace rx
