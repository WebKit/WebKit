//
// Copyright 2024 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//

#ifndef LIBANGLE_RENDERER_WGPU_WGPU_HELPERS_H_
#define LIBANGLE_RENDERER_WGPU_WGPU_HELPERS_H_

#include <stdint.h>
#include <webgpu/webgpu.h>
#include <algorithm>
#include <memory>
#include <optional>
#include <vector>

#include "common/MemoryBuffer.h"
#include "common/span.h"
#include "libANGLE/Error.h"
#include "libANGLE/ImageIndex.h"
#include "libANGLE/angletypes.h"
#include "libANGLE/renderer/wgpu/ContextWgpu.h"
#include "libANGLE/renderer/wgpu/wgpu_utils.h"

namespace rx
{

class ContextWgpu;

namespace webgpu
{

// WebGPU requires copy buffers bytesPerRow to be aligned to 256.
// https://www.w3.org/TR/webgpu/#abstract-opdef-validating-gputexelcopybufferinfo
static const GLuint kCopyBufferAlignment = 256;

enum class UpdateSource
{
    Clear,
    Texture,
    // A copy of a level of an image that the texture had before, which the image that replaces it
    // keeps (ImageHelper::stageCopyOfLevel()).
    Image,
};

struct ClearUpdate
{
    ClearValues clearValues;
    bool hasDepth;
    bool hasStencil;
    // Whether the clear writes all the aspects of the image. A clear of a depth/stencil image may
    // clear only one of them.
    bool clearsAllAspects;
};

struct SubresourceUpdate
{
    SubresourceUpdate() {}
    ~SubresourceUpdate() {}

    SubresourceUpdate(UpdateSource targetUpdateSource,
                      gl::LevelIndex newTargetLevel,
                      uint32_t newLayerIndex,
                      uint32_t newLayerCount,
                      const gl::Box &newBox,
                      BufferHandle targetBuffer,
                      const WGPUTexelCopyBufferLayout &targetBufferLayout)
    {
        updateSource      = targetUpdateSource;
        textureData       = targetBuffer;
        textureDataLayout = targetBufferLayout;
        targetLevel       = newTargetLevel;
        layerIndex        = newLayerIndex;
        layerCount        = newLayerCount;
        box               = newBox;
    }

    // An upload of |data|, which is in memory until the update is recorded.
    SubresourceUpdate(UpdateSource targetUpdateSource,
                      gl::LevelIndex newTargetLevel,
                      uint32_t newLayerIndex,
                      uint32_t newLayerCount,
                      const gl::Box &newBox,
                      std::shared_ptr<angle::MemoryBuffer> data,
                      const WGPUTexelCopyBufferLayout &dataLayout)
    {
        updateSource      = targetUpdateSource;
        textureCpuData    = std::move(data);
        textureDataLayout = dataLayout;
        targetLevel       = newTargetLevel;
        layerIndex        = newLayerIndex;
        layerCount        = newLayerCount;
        box               = newBox;
    }

    SubresourceUpdate(UpdateSource targetUpdateSource,
                      gl::LevelIndex newTargetLevel,
                      uint32_t newLayerIndex,
                      uint32_t newLayerCount,
                      const gl::Box &newBox,
                      const ClearUpdate &newClearData)
    {
        updateSource = targetUpdateSource;
        targetLevel  = newTargetLevel;
        layerIndex   = newLayerIndex;
        layerCount   = newLayerCount;
        box          = newBox;
        clearData    = newClearData;
    }

    // A copy of the whole layers of the level `sourceLevel` of `sourceTexture`.
    SubresourceUpdate(gl::LevelIndex newTargetLevel,
                      uint32_t newLayerIndex,
                      uint32_t newLayerCount,
                      const gl::Box &newBox,
                      TextureHandle newSourceTexture,
                      uint32_t newSourceLevel,
                      WGPUTextureFormat newSourceFormat,
                      angle::FormatID newSourceIntendedFormatID)
    {
        updateSource           = UpdateSource::Image;
        targetLevel            = newTargetLevel;
        layerIndex             = newLayerIndex;
        layerCount             = newLayerCount;
        box                    = newBox;
        sourceTexture          = std::move(newSourceTexture);
        sourceLevel            = newSourceLevel;
        sourceFormat           = newSourceFormat;
        sourceIntendedFormatID = newSourceIntendedFormatID;
    }

    UpdateSource updateSource;
    ClearUpdate clearData;
    TextureHandle sourceTexture;
    uint32_t sourceLevel                   = 0;
    WGPUTextureFormat sourceFormat         = WGPUTextureFormat_Undefined;
    angle::FormatID sourceIntendedFormatID = angle::FormatID::NONE;
    // The data of an upload, in a buffer or in memory. The data in memory is copied to a buffer of
    // the uploads of the submission (ContextWgpu::getUploadBufferPool()) when the update is
    // recorded.
    BufferHandle textureData;
    std::shared_ptr<angle::MemoryBuffer> textureCpuData;
    WGPUTexelCopyBufferLayout textureDataLayout;

    gl::LevelIndex targetLevel;
    // The texel region within a layer. `z` and `depth` are only used for 3D textures; 2D array and
    // cube map layers are tracked in `layerIndex` and `layerCount`. Clears cover the whole of each
    // layer, or of each slice of a 3D texture.
    gl::Box box         = gl::Box(0, 0, 0, 0, 0, 1);
    uint32_t layerIndex = 0;
    uint32_t layerCount = 1;
};

WGPUTextureDimension ToWgpuTextureDimension(gl::TextureType glTextureType);

class ImageHelper : public angle::Subject
{
  public:
    ImageHelper();
    ~ImageHelper() override;

    angle::Result initImage(const DawnProcTable *wgpu,
                            angle::FormatID intendedFormatID,
                            angle::FormatID actualFormatID,
                            DeviceHandle device,
                            gl::LevelIndex firstAllocatedLevel,
                            WGPUTextureDescriptor textureDescriptor);
    angle::Result initExternal(const DawnProcTable *wgpu,
                               angle::FormatID intendedFormatID,
                               angle::FormatID actualFormatID,
                               webgpu::TextureHandle externalTexture);

    // Records the staged updates in the order they were staged, uploads as copies and clears as
    // render passes of their own.
    angle::Result flushStagedUpdates(ContextWgpu *contextWgpu);
    angle::Result flushSingleLevelUpdates(ContextWgpu *contextWgpu, gl::LevelIndex levelGL);
    // Records the updates staged for the level `levelGL` before a render pass that draws into its
    // layer `layer`, like flushSingleLevelUpdates(). If all the updates of that layer are clears
    // that the render pass can do with its load operations, removes them instead, and returns the
    // last one in `loadOpClearOut`.
    angle::Result flushSingleSubresourceStagedUpdates(ContextWgpu *contextWgpu,
                                                      gl::LevelIndex levelGL,
                                                      uint32_t layer,
                                                      bool renderPassHasDepth,
                                                      bool renderPassHasStencil,
                                                      std::optional<ClearUpdate> *loadOpClearOut);

    WGPUTextureDescriptor createTextureDescriptor(WGPUTextureUsage usage,
                                                  WGPUTextureDimension dimension,
                                                  WGPUExtent3D size,
                                                  WGPUTextureFormat format,
                                                  std::uint32_t mipLevelCount,
                                                  std::uint32_t sampleCount);

    angle::Result stageTextureUpload(ContextWgpu *contextWgpu,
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
                                     const gl::Offset &destOffset = gl::kOffsetZero);
    // Stages an upload of the texels of `glExtents` at `destOffset` of the subresource `index`,
    // from `buffer`, whose data has the layout `layout` and the actual format of the image. The
    // update keeps the buffer until it is recorded.
    void stageTextureUploadFromBuffer(ContextWgpu *contextWgpu,
                                      const gl::ImageIndex &index,
                                      const gl::Offset &destOffset,
                                      const gl::Extents &glExtents,
                                      BufferHandle buffer,
                                      const WGPUTexelCopyBufferLayout &layout);

    // Stages a clear of the layers `layerIndex` to `layerIndex + layerCount - 1` of the level, or
    // of the slices in `box` of a 3D texture level. `box` covers the whole level.
    void stageClear(gl::LevelIndex targetLevel,
                    uint32_t layerIndex,
                    uint32_t layerCount,
                    const gl::Box &box,
                    const ClearUpdate &clearData);
    // Stages the clear of EGL_ANGLE_robust_resource_initialization for the subresource `index` of
    // an image of `actualFormat` that implements `intendedFormat`, whose level has the size
    // `glExtents`: depth 1, stencil 0, and color 0 except alpha 1 when only `actualFormat` has
    // alpha. Each layer is cleared separately. `storage` tells whether the subresource will be in
    // a texture that is created after this, which WebGPU fills with zeros.
    enum class Storage
    {
        New,
        Reused,
    };
    void stageRobustResourceClear(const gl::ImageIndex &index,
                                  const gl::Extents &glExtents,
                                  const angle::Format &intendedFormat,
                                  const angle::Format &actualFormat,
                                  Storage storage);
    // Stages the clear of EGL_ANGLE_robust_resource_initialization for the layer `layer`, or the
    // slice of a 3D texture, of the level `levelGL` of the image, which must exist. Of the aspects
    // of a depth/stencil image, only those of `clearDepth` and `clearStencil` are cleared.
    void stageRobustResourceClearOfLayer(gl::LevelIndex levelGL,
                                         uint32_t layer,
                                         bool clearDepth,
                                         bool clearStencil);

    // Removes the updates staged for the layer `layer`, or the slice of a 3D texture, of the level
    // `levelGL` that a clear of the whole layer overwrites. Of a depth/stencil image, the clear is
    // of the aspects in `clearDepth` and `clearStencil`.
    void removeStagedUpdatesSupersededByClearOfLayer(gl::LevelIndex levelGL,
                                                     uint32_t layer,
                                                     bool clearDepth,
                                                     bool clearStencil);
    bool hasStagedUpdatesInLevel(gl::LevelIndex levelGL) const;

    void removeStagedUpdates(gl::LevelIndex levelToRemove);
    void removeSingleSubresourceStagedUpdates(gl::LevelIndex levelToRemove,
                                              uint32_t layerIndex,
                                              uint32_t layerCount);

    void resetImage();
    // Stages a copy of the layers [layerIndex, layerIndex + layerCount) of the level `levelGL` of
    // the image, before the updates staged for them, for the image that replaces this one, if it
    // has the level at the same size and format.
    void stageCopyOfLevel(gl::LevelIndex levelGL, uint32_t layerIndex, uint32_t layerCount);

    // Records the updates staged for the level of `dstIndex` before a copy that writes the region
    // of `extents` at `dstOffset` of it into the image directly. The updates that the copy
    // overwrites entirely are removed instead, as a staged upload of the region would remove them
    // (appendSubresourceUpdate()).
    angle::Result flushSingleLevelUpdatesBeforeCopy(ContextWgpu *contextWgpu,
                                                    const gl::ImageIndex &dstIndex,
                                                    const gl::Offset &dstOffset,
                                                    const gl::Extents &extents);

    angle::Result CopyImage(ContextWgpu *contextWgpu,
                            ImageHelper *srcImage,
                            const gl::ImageIndex &dstIndex,
                            const gl::Offset &dstOffset,
                            gl::LevelIndex sourceLevelGL,
                            uint32_t sourceLayer,
                            const gl::Box &sourceBox,
                            WGPUTextureAspect aspect);

    angle::Result copyImageCpuReadback(const gl::Context *context,
                                       const gl::ImageIndex &index,
                                       const gl::Rectangle &sourceArea,
                                       const gl::Offset &dstOffset,
                                       const gl::Extents &dstExtent,
                                       const gl::InternalFormat &formatInfo,
                                       ImageHelper *srcImage,
                                       gl::LevelIndex srcLevel,
                                       uint32_t srcLayer,
                                       bool srcFlipY);

    static angle::Result getReadPixelsParams(rx::ContextWgpu *contextWgpu,
                                             const gl::PixelPackState &packState,
                                             gl::Buffer *packBuffer,
                                             GLenum format,
                                             GLenum type,
                                             const gl::Rectangle &area,
                                             const gl::Rectangle &clippedArea,
                                             rx::PackPixelsParams *paramsOut,
                                             GLuint *skipBytesOut);

    angle::Result readPixels(rx::ContextWgpu *contextWgpu,
                             const gl::Rectangle &area,
                             const rx::PackPixelsParams &packPixelsParams,
                             webgpu::LevelIndex level,
                             uint32_t layer,
                             void *pixels);

    angle::Result createTextureViewSingleLevel(gl::LevelIndex targetLevel,
                                               uint32_t layerIndex,
                                               TextureViewHandle &textureViewOut,
                                               WGPUTextureAspect aspect,
                                               WGPUTextureFormat format);
    angle::Result createFullTextureView(TextureViewHandle &textureViewOut,
                                        WGPUTextureViewDimension desiredViewDimension);
    angle::Result createTextureView(gl::LevelIndex targetLevel,
                                    uint32_t levelCount,
                                    uint32_t layerIndex,
                                    uint32_t arrayLayerCount,
                                    TextureViewHandle &textureViewOut,
                                    Optional<WGPUTextureViewDimension> desiredViewDimension,
                                    WGPUTextureAspect aspect,
                                    WGPUTextureFormat format);
    // A view of the texture, as createTextureView() creates it, that the image keeps until the
    // texture is replaced or released, so that the draws that sample the same levels and layers of
    // the texture share one.
    angle::Result getTextureView(gl::LevelIndex targetLevel,
                                 uint32_t levelCount,
                                 uint32_t layerIndex,
                                 uint32_t arrayLayerCount,
                                 WGPUTextureViewDimension viewDimension,
                                 WGPUTextureAspect aspect,
                                 WGPUTextureFormat format,
                                 TextureViewHandle *textureViewOut);
    // Records that the current render pass of |context| uses the image.
    void markUsedByRenderPass(const ContextWgpu *context);
    // Whether the current render pass of |context| may use the image. Can also be true when only a
    // render pass of another context, which began later, uses it.
    bool isUsedByRenderPass(const ContextWgpu *context) const;

    // Expires when the texture is replaced or released. The caches of the objects that keep views
    // of the texture, such as bind groups, release them then, so that they don't keep the texture.
    std::weak_ptr<const void> getTextureLifetime() const { return mTextureLifetime; }
    LevelIndex toWgpuLevel(gl::LevelIndex levelIndexGl) const;
    gl::LevelIndex toGlLevel(LevelIndex levelIndexWgpu) const;
    bool isTextureLevelInAllocatedImage(gl::LevelIndex textureLevel) const;
    TextureHandle &getTexture() { return mTexture; }
    WGPUTextureFormat toWgpuTextureFormat() const { return mTextureDescriptor.format; }
    angle::FormatID getIntendedFormatID() const { return mIntendedFormatID; }
    angle::FormatID getActualFormatID() const { return mActualFormatID; }
    const WGPUTextureDescriptor &getTextureDescriptor() const { return mTextureDescriptor; }
    gl::LevelIndex getFirstAllocatedLevel() const { return mFirstAllocatedLevel; }
    gl::LevelIndex getLastAllocatedLevel() const;
    uint32_t getLevelCount() const { return mTextureDescriptor.mipLevelCount; }
    WGPUExtent3D getSize() const { return mTextureDescriptor.size; }
    WGPUExtent3D getLevelSize(LevelIndex wgpuLevel) const;
    uint32_t getSamples() const { return mTextureDescriptor.sampleCount; }
    WGPUTextureUsage getUsage() const { return mTextureDescriptor.usage; }
    bool isInitialized() const { return mInitialized; }

  private:
    // Stages `update` after the updates of the level, and removes those that it overwrites
    // entirely.
    void appendSubresourceUpdate(gl::LevelIndex level, SubresourceUpdate &&update);
    void removeStagedUpdatesSupersededBy(gl::LevelIndex level, const SubresourceUpdate &update);
    // The layer index and the region of a clear of the layer `layer`, or the slice of a 3D texture,
    // of the level `levelGL`, which must be in the image.
    void getLayerClearRegion(gl::LevelIndex levelGL,
                             uint32_t layer,
                             uint32_t *layerIndexOut,
                             gl::Box *boxOut) const;
    // Whether the update's level, layers and region are in the image.
    bool isUpdateInImage(const SubresourceUpdate &update) const;
    // If all the updates staged for the layer `layer` of the level `levelGL` are clears that a
    // render pass into the layer can do with its load operations, returns the last one. These are
    // clears of exactly that layer, not of a 3D texture, of the same aspects, and of aspects that
    // the render pass has.
    std::optional<ClearUpdate> getStagedClearForRenderPass(gl::LevelIndex levelGL,
                                                           uint32_t layer,
                                                           bool renderPassHasDepth,
                                                           bool renderPassHasStencil);
    angle::Result encodeClear(ContextWgpu *contextWgpu, const SubresourceUpdate &update);
    std::vector<SubresourceUpdate> *getLevelUpdates(gl::LevelIndex level);
    // Releases the views of getTextureView(), which are of the previous texture, and ends the
    // lifetime of the previous texture, when mTexture is replaced or released.
    void onTextureChanged();

    const DawnProcTable *mProcTable = nullptr;
    TextureHandle mTexture;
    struct CachedTextureView
    {
        gl::LevelIndex targetLevel;
        uint32_t levelCount;
        uint32_t layerIndex;
        uint32_t arrayLayerCount;
        WGPUTextureViewDimension viewDimension;
        WGPUTextureAspect aspect;
        WGPUTextureFormat format;
        TextureViewHandle view;
    };
    // The views of getTextureView(), of mTexture.
    std::vector<CachedTextureView> mTextureViews;
    // See getTextureLifetime(). Null without a texture.
    std::shared_ptr<const void> mTextureLifetime;
    // The largest ContextWgpu::getRenderPassSerial() of the render passes that use the image. A
    // context that is current on another thread can begin a render pass between the render passes
    // of a context, so a later use must not replace the serial of an earlier one.
    uint64_t mRenderPassSerial                 = 0;
    WGPUTextureDescriptor mTextureDescriptor   = {};
    bool mInitialized                          = false;

    gl::LevelIndex mFirstAllocatedLevel = gl::LevelIndex(0);
    angle::FormatID mIntendedFormatID;
    angle::FormatID mActualFormatID;

    std::vector<std::vector<SubresourceUpdate>> mSubresourceQueue;
};
struct BufferMapState
{
    WGPUMapMode mode;
    size_t offset;
    size_t size;
};

enum class MapAtCreation
{
    No,
    Yes,
};

struct BufferReadback;

class BufferHelper : public angle::NonCopyable
{
  public:
    BufferHelper();
    ~BufferHelper();

    bool valid() const { return mBuffer.operator bool(); }
    void reset();

    // Replaces the buffer with a new one. Keeps the current buffer, and stops with GL_CONTEXT_LOST
    // when the device is lost, or with GL_OUT_OF_MEMORY when WebGPU cannot create the new one or
    // its mapping at creation.
    angle::Result initBuffer(ContextWgpu *context,
                             size_t size,
                             WGPUBufferUsage usage,
                             MapAtCreation mappedAtCreation);

    angle::Result mapImmediate(ContextWgpu *context, WGPUMapMode mode, size_t offset, size_t size);
    angle::Result unmap();

    // The mapped range of size bytes at offset.
    angle::Span<uint8_t> getMapWritePointer(size_t offset, size_t size) const;
    angle::Span<const uint8_t> getMapReadPointer(size_t offset, size_t size) const;

    const std::optional<BufferMapState> &getMappedState() const;

    bool canMapForRead() const;
    bool canMapForWrite() const;
    // Whether the buffer has the usage WGPUBufferUsage_CopySrc.
    bool canCopyFrom() const;

    bool isMappedForRead() const;
    bool isMappedForWrite() const;

    webgpu::BufferHandle getBuffer() const;
    // Slice of the whole buffer, including any padding past requestedSize().
    BufferSlice slice() const;
    uint64_t requestedSize() const;
    uint64_t actualSize() const;

    // Helper to copy data to a staging buffer and map it. Staging data is cleaned up by the
    // BufferReadback RAII object. The bytes past the end of the buffer read as zeros, and a buffer
    // that has no WebGPU buffer, as one without a data store, reads as all zeros.
    angle::Result readDataImmediate(ContextWgpu *context,
                                    size_t offset,
                                    size_t size,
                                    webgpu::RenderPassClosureReason reason,
                                    BufferReadback *result);

    // Writes |data| with a copy from a staging buffer that is recorded in the current command
    // encoder, so that the write happens after the commands recorded before it. Ends the current
    // render pass. |offset| and |size| must be aligned to kBufferCopyToBufferAlignment.
    angle::Result recordWriteData(ContextWgpu *context,
                                  size_t offset,
                                  angle::Span<const uint8_t> data);

    // Records that commands of |context| that are not submitted yet use the buffer.
    void markUsedByUnsubmittedCommands(const ContextWgpu *context);
    // Whether commands of |context| that are not submitted yet may use the buffer. A queue write
    // happens before these commands, so it must not be used to update the buffer. Can also be true
    // when only the commands of another context, whose serial is larger, use the buffer.
    bool isUsedByUnsubmittedCommands(const ContextWgpu *context) const;

  private:
    const DawnProcTable *mProcTable = nullptr;
    webgpu::BufferHandle mBuffer;
    size_t mRequestedSize = 0;
    // The largest ContextWgpu::getUnsubmittedCommandsSerial() of the commands that use the buffer.
    // A context that is current on another thread can use the buffer between the commands of a
    // context, so a later use must not replace the serial of an earlier one.
    uint64_t mUnsubmittedCommandsSerial = 0;

    std::optional<BufferMapState> mMappedState;
};

struct BufferReadback
{
    BufferHelper buffer;
    // The zeros that a readback of a range past the end of the buffer reads.
    std::vector<uint8_t> zeros;
    angle::Span<const uint8_t> data;
};

}  // namespace webgpu
}  // namespace rx
#endif  // LIBANGLE_RENDERER_WGPU_WGPU_HELPERS_H_
