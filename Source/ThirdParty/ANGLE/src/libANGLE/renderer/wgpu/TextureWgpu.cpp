//
// Copyright 2024 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// TextureWgpu.cpp:
//    Implements the class methods for TextureWgpu.
//

#include "libANGLE/renderer/wgpu/TextureWgpu.h"

#include "common/PackedGLEnums_autogen.h"
#include "common/debug.h"
#include "common/unsafe_buffers.h"
#include "libANGLE/Error.h"
#include "libANGLE/angletypes.h"
#include "libANGLE/renderer/wgpu/BufferWgpu.h"
#include "libANGLE/renderer/wgpu/ContextWgpu.h"
#include "libANGLE/renderer/wgpu/DisplayWgpu.h"
#include "libANGLE/renderer/wgpu/FramebufferWgpu.h"
#include "libANGLE/renderer/wgpu/ImageWgpu.h"
#include "libANGLE/renderer/wgpu/RenderTargetWgpu.h"
#include "libANGLE/renderer/wgpu/UtilsWgpu.h"
#include "libANGLE/renderer/wgpu/wgpu_utils.h"

namespace rx
{

namespace
{

constexpr angle::SubjectIndex kTextureImageSubjectIndex = 0;

void GetRenderTargetLayerCountAndIndex(webgpu::ImageHelper *image,
                                       const gl::ImageIndex &index,
                                       GLuint *layerIndex,
                                       GLuint *layerCount,
                                       GLuint *imageLayerCount)
{
    *layerIndex = index.hasLayer() ? index.getLayerIndex() : 0;
    *layerCount = index.getLayerCount();

    switch (index.getType())
    {
        case gl::TextureType::_2D:
        case gl::TextureType::_2DMultisample:
        case gl::TextureType::External:
            ASSERT(*layerIndex == 0 &&
                   (*layerCount == 1 ||
                    *layerCount == static_cast<GLuint>(gl::ImageIndex::kEntireLevel)));
            *imageLayerCount = 1;
            break;

        case gl::TextureType::CubeMap:
            ASSERT(!index.hasLayer() ||
                   *layerIndex == static_cast<GLuint>(index.cubeMapFaceIndex()));
            *imageLayerCount = gl::kCubeFaceCount;
            break;

        case gl::TextureType::_3D:
        {
            gl::LevelIndex levelGL(index.getLevelIndex());
            *imageLayerCount = image->getTextureDescriptor().size.depthOrArrayLayers;
            break;
        }

        case gl::TextureType::_2DArray:
        case gl::TextureType::_2DMultisampleArray:
        case gl::TextureType::CubeMapArray:
            *imageLayerCount = image->getTextureDescriptor().size.depthOrArrayLayers;
            break;

        default:
            UNREACHABLE();
    }

    if (*layerCount == static_cast<GLuint>(gl::ImageIndex::kEntireLevel))
    {
        ASSERT(*layerIndex == 0);
        *layerCount = *imageLayerCount;
    }
}

bool IsTextureLevelDefinitionCompatibleWithImage(webgpu::ImageHelper *image,
                                                 gl::TextureType type,
                                                 gl::LevelIndex level,
                                                 const gl::Extents &size,
                                                 const webgpu::Format &format)
{
    if (!image->isTextureLevelInAllocatedImage(level))
    {
        return false;
    }
    // Compare with the size of the level, and of one face of a cube map.
    gl::Extents imageExtents = wgpu_gl::GetExtents(image->getLevelSize(image->toWgpuLevel(level)));
    if (type == gl::TextureType::CubeMap)
    {
        imageExtents.depth = 1;
    }
    return size == imageExtents && image->getIntendedFormatID() == format.getIntendedFormatID() &&
           image->getActualFormatID() == format.getActualImageFormatID();
}

bool CanCopyWithTransferForTexImage(const webgpu::ImageHelper &srcImage,
                                    angle::FormatID dstIntendedFormatID,
                                    angle::FormatID dstActualFormatID,
                                    WGPUTextureUsage dstUsage,
                                    bool isViewportFlipY)
{
    // For glTex[Sub]Image, only accept same-format transfers.
    // There are cases that two images' actual format is the same, but intended formats are
    // different due to one is using the fallback format (for example, RGB fallback to RGBA). In
    // these situations CanCopyWithTransfer will say yes. But if we use transfer to do copy, the
    // alpha channel will be also be copied with source data which is wrong.
    bool isFormatCompatible = srcImage.getIntendedFormatID() == dstIntendedFormatID &&
                              srcImage.getActualFormatID() == dstActualFormatID;

    return !isViewportFlipY && isFormatCompatible &&
           (srcImage.getUsage() & WGPUTextureUsage_CopySrc) != 0 &&
           (dstUsage & WGPUTextureUsage_CopyDst) != 0;
}

bool CanCopyWithDraw(const webgpu::ImageHelper &srcImage, WGPUTextureUsage dstUsage)
{
    return (srcImage.getUsage() & WGPUTextureUsage_TextureBinding) != 0 &&
           (dstUsage & WGPUTextureUsage_RenderAttachment) != 0;
}

bool CanCopyWithTransferForCopyTexture(ContextWgpu *contextWgpu,
                                       const webgpu::ImageHelper &srcImage,
                                       angle::FormatID destIntendedFormatID,
                                       angle::FormatID destActualFormatID,
                                       WGPUTextureUsage destUsage,
                                       bool unpackFlipY,
                                       bool unpackPremultiplyAlpha,
                                       bool unpackUnmultiplyAlpha)
{
    if (unpackFlipY || unpackPremultiplyAlpha != unpackUnmultiplyAlpha)
    {
        return false;
    }

    bool isFormatCompatible = srcImage.getIntendedFormatID() == destIntendedFormatID &&
                              srcImage.getActualFormatID() == destActualFormatID;

    return isFormatCompatible && (srcImage.getUsage() & WGPUTextureUsage_CopySrc) != 0 &&
           (destUsage & WGPUTextureUsage_CopyDst) != 0;
}

}  // namespace

TextureWgpu::TextureWgpu(const gl::TextureState &state)
    : TextureImpl(state),
      mCurrentBaseLevel(state.getBaseLevel()),
      mCurrentMaxLevel(state.getMaxLevel()),
      mImageObserverBinding(this, kTextureImageSubjectIndex)
{
    setImageHelper(new webgpu::ImageHelper(), true);
}

TextureWgpu::~TextureWgpu() {}

void TextureWgpu::onDestroy(const gl::Context *context)
{
    setImageHelper(nullptr, true);
}

angle::Result TextureWgpu::setImage(const gl::Context *context,
                                    const gl::ImageIndex &index,
                                    GLenum internalFormat,
                                    const gl::Extents &size,
                                    GLenum format,
                                    GLenum type,
                                    const gl::PixelUnpackState &unpack,
                                    gl::Buffer *unpackBuffer,
                                    const uint8_t *pixels)
{
    return setImageImpl(context, internalFormat, type, index, size, unpack, unpackBuffer, pixels);
}

angle::Result TextureWgpu::setSubImage(const gl::Context *context,
                                       const gl::ImageIndex &index,
                                       const gl::Box &area,
                                       GLenum format,
                                       GLenum type,
                                       const gl::PixelUnpackState &unpack,
                                       gl::Buffer *unpackBuffer,
                                       const uint8_t *pixels)
{
    ContextWgpu *contextWgpu             = GetImplAs<ContextWgpu>(context);
    const gl::InternalFormat &formatInfo = gl::GetInternalFormatInfo(format, type);
    return setSubImageImpl(context, contextWgpu->getFormat(formatInfo.sizedInternalFormat), type,
                           index, area, unpack, unpackBuffer, pixels);
}

angle::Result TextureWgpu::setCompressedImage(const gl::Context *context,
                                              const gl::ImageIndex &index,
                                              GLenum internalFormat,
                                              const gl::Extents &size,
                                              const gl::PixelUnpackState &unpack,
                                              size_t imageSize,
                                              const uint8_t *pixels)
{
    return angle::Result::Continue;
}

angle::Result TextureWgpu::setCompressedSubImage(const gl::Context *context,
                                                 const gl::ImageIndex &index,
                                                 const gl::Box &area,
                                                 GLenum format,
                                                 const gl::PixelUnpackState &unpack,
                                                 size_t imageSize,
                                                 const uint8_t *pixels)
{
    return angle::Result::Continue;
}

angle::Result TextureWgpu::copyImage(const gl::Context *context,
                                     const gl::ImageIndex &index,
                                     const gl::Rectangle &sourceArea,
                                     GLenum internalFormat,
                                     gl::Framebuffer *source)
{
    ContextWgpu *contextWgpu = GetImplAs<ContextWgpu>(context);

    gl::Extents newImageSize(sourceArea.width, sourceArea.height, 1);

    const gl::InternalFormat &internalFormatInfo =
        gl::GetInternalFormatInfo(internalFormat, GL_UNSIGNED_BYTE);

    const webgpu::Format &webgpuFormat =
        contextWgpu->getFormat(internalFormatInfo.sizedInternalFormat);

    // The texture level being redefined might be the same as the one bound to the framebuffer.
    // This _could_ be supported by using a temp image before redefining the level (and potentially
    // discarding the image).  However, this is currently unimplemented.
    FramebufferWgpu *framebufferWgpu = GetImplAs<FramebufferWgpu>(source);
    RenderTargetWgpu *colorReadRT    = framebufferWgpu->getReadPixelsRenderTarget();
    webgpu::ImageHelper *srcImage    = colorReadRT->getImage();
    const bool isCubeMap             = index.getType() == gl::TextureType::CubeMap;
    gl::LevelIndex levelIndex(index.getLevelIndex());
    const uint32_t layerIndex    = index.hasLayer() ? index.getLayerIndex() : 0;

    const uint32_t redefinedFace = isCubeMap ? layerIndex : 0;
    const uint32_t sourceFace    = isCubeMap ? colorReadRT->getLayer() : 0;
    const bool isSelfCopy        = mImage->getTexture().get() == srcImage->getTexture().get() &&
                            levelIndex == colorReadRT->getGlLevel() && redefinedFace == sourceFace;

    // TODO(anglebug.com/438268609): handle copying a texture when it needs to be redefined.
    ANGLE_TRY(redefineLevel(context, webgpuFormat, index, newImageSize));

    // TODO(crbug.com/438268609): Remove this and implement path to initialize the destination image
    // then stage a copy update.
    if (!mImage->isInitialized())
    {
        ANGLE_TRY(initializeImageImpl(contextWgpu, webgpuFormat, index.getLevelIndex() + 1,
                                      gl::LevelIndex(mState.getEffectiveBaseLevel()),
                                      newImageSize));
    }

    if (isSelfCopy)
    {
        UNIMPLEMENTED();
        return angle::Result::Continue;
    }

    return copySubImageImpl(context, index, gl::Offset(0, 0, 0), sourceArea, internalFormatInfo,
                            source);
}

angle::Result TextureWgpu::copySubImage(const gl::Context *context,
                                        const gl::ImageIndex &index,
                                        const gl::Offset &destOffset,
                                        const gl::Rectangle &sourceArea,
                                        gl::Framebuffer *source)
{
    const gl::InternalFormat &internalFormat = *mState.getImageDesc(index).format.info;
    return copySubImageImpl(context, index, destOffset, sourceArea, internalFormat, source);
}

angle::Result TextureWgpu::copySubImageImpl(const gl::Context *context,
                                            const gl::ImageIndex &index,
                                            const gl::Offset &destOffset,
                                            const gl::Rectangle &sourceArea,
                                            const gl::InternalFormat &internalFormat,
                                            gl::Framebuffer *source)
{
    gl::Extents fbSize = source->getReadColorAttachment()->getSize();
    gl::Rectangle clippedSourceArea;
    if (!ClipRectangle(sourceArea, gl::Rectangle(0, 0, fbSize.width, fbSize.height),
                       &clippedSourceArea))
    {
        return angle::Result::Continue;
    }

    ContextWgpu *contextWgpu         = GetImplAs<ContextWgpu>(context);
    FramebufferWgpu *framebufferWgpu = GetImplAs<FramebufferWgpu>(source);

    // If negative offsets are given, clippedSourceArea ensures we don't read from those offsets.
    // However, that changes the sourceOffset->destOffset mapping.  Here, destOffset is shifted by
    // the same amount as clipped to correct the error.
    WGPUTextureDimension imageType = gl_wgpu::GetWgpuTextureDimension(mState.getType());
    int zOffset                    = (imageType == WGPUTextureDimension_3D) ? destOffset.z : 0;
    const gl::Offset modifiedDestOffset(destOffset.x + clippedSourceArea.x - sourceArea.x,
                                        destOffset.y + clippedSourceArea.y - sourceArea.y, zOffset);

    RenderTargetWgpu *colorReadRT = framebufferWgpu->getReadPixelsRenderTarget();
    if (!colorReadRT || !colorReadRT->getImage())
    {
        UNIMPLEMENTED();
        return angle::Result::Continue;
    }

    bool stageCopy = false;
    ANGLE_TRY(prepareImageForCopy(contextWgpu, index, modifiedDestOffset,
                                  gl::Extents(clippedSourceArea.width, clippedSourceArea.height, 1),
                                  colorReadRT->getImage(), &stageCopy));
    // The copy reads the source after the updates staged for it. The sync of the framebuffer may
    // have left them staged, as for a draw or a clear that records nothing.
    ANGLE_TRY(colorReadRT->flushImageStagedUpdates(contextWgpu));
    ANGLE_TRY(framebufferWgpu->getResolvedReadRenderTarget(contextWgpu, &colorReadRT));

    const webgpu::Format &dstFormat = contextWgpu->getFormat(internalFormat.sizedInternalFormat);
    angle::FormatID dstIntendedFormatID = dstFormat.getIntendedFormatID();
    angle::FormatID dstActualFormatID   = dstFormat.getActualImageFormatID();

    bool isViewportFlipY = framebufferWgpu->getFlipY();

    gl::Box clippedSourceBox(clippedSourceArea.x, clippedSourceArea.y, colorReadRT->getLayer(),
                             clippedSourceArea.width, clippedSourceArea.height, 1);

    // If it's possible to perform the copy with a transfer, that's the best option.
    if (!stageCopy &&
        CanCopyWithTransferForTexImage(*colorReadRT->getImage(), dstIntendedFormatID,
                                       dstActualFormatID, mImage->getUsage(), isViewportFlipY))
    {
        return mImage->CopyImage(contextWgpu, colorReadRT->getImage(), index, modifiedDestOffset,
                                 colorReadRT->getGlLevel(), colorReadRT->getLayer(),
                                 clippedSourceBox, WGPUTextureAspect_All);
    }

    // If it's possible to perform the copy with a draw call, do that.
    if (!stageCopy && CanCopyWithDraw(*colorReadRT->getImage(), mImage->getUsage()))
    {
        webgpu::TextureViewHandle dstView;
        ANGLE_TRY(mImage->createTextureViewSingleLevel(
            gl::LevelIndex(index.getLevelIndex()), index.hasLayer() ? index.getLayerIndex() : 0,
            dstView, WGPUTextureAspect_All, WGPUTextureFormat_Undefined));

        // A flipped framebuffer is flipped by the height of the level of the read attachment, as
        // for readPixels() (FramebufferWgpu::getReadArea()).
        WGPUExtent3D srcSize = colorReadRT->getImage()->getLevelSize(colorReadRT->getLevelIndex());
        WGPUExtent3D dstSize = mImage->getTextureDescriptor().size;
        const angle::Format &srcFormat =
            angle::Format::Get(colorReadRT->getImage()->getIntendedFormatID());
        const angle::Format &dstAngleFormat = dstFormat.getIntendedFormat();
        gl::Rectangle finalSourceArea       = clippedSourceArea;

        return contextWgpu->getUtils()->copyImage(
            contextWgpu, colorReadRT->getTextureView(), dstView, finalSourceArea,
            modifiedDestOffset, srcSize, dstSize, false, false, isViewportFlipY, false, srcFormat,
            dstAngleFormat.id, dstActualFormatID, nullptr);
    }

    return getImage()->copyImageCpuReadback(
        context, index, clippedSourceArea, modifiedDestOffset,
        gl::Extents(clippedSourceArea.width, clippedSourceArea.height, 1), internalFormat,
        colorReadRT->getImage(), colorReadRT->getGlLevel(), colorReadRT->getLayer(),
        isViewportFlipY);
}

angle::Result TextureWgpu::prepareImageForCopy(ContextWgpu *contextWgpu,
                                               const gl::ImageIndex &index,
                                               const gl::Offset &dstOffset,
                                               const gl::Extents &extents,
                                               const webgpu::ImageHelper *srcImage,
                                               bool *stageCopyOut)
{
    gl::LevelIndex level(index.getLevelIndex());
    *stageCopyOut = false;

    // The current image is released at the next sync if a level is redefined, and doesn't have the
    // new definition of the level. Recreate the image now, which flushes the updates staged for it
    // into the new image, unless the copy reads from the current image. Then the copy is staged
    // after those updates instead.
    if (hasRedefinedLevels())
    {
        if (srcImage == mImage)
        {
            *stageCopyOut = true;
            return angle::Result::Continue;
        }
        ANGLE_TRY(respecifyImageStorageIfNecessary(contextWgpu, gl::Command::CopyImage));
    }

    // A texture without an image gets one with the definitions of its levels, as for a draw into
    // it. If they don't define one yet, such as those of a cube map whose faces differ, the copy is
    // staged for the image that is created when they do.
    if (!mImage->isInitialized())
    {
        const bool levelsDefineImage =
            (mState.getType() != gl::TextureType::CubeMap || mState.isCubeComplete()) &&
            !mState.getBaseLevelDesc().size.empty();
        if (!levelsDefineImage)
        {
            *stageCopyOut = true;
            return angle::Result::Continue;
        }
        ANGLE_TRY(initializeImage(contextWgpu, ImageMipLevels::EnabledLevels));
    }

    if (!mImage->isTextureLevelInAllocatedImage(level))
    {
        *stageCopyOut = true;
        return angle::Result::Continue;
    }

    // The copies write to the image directly, so the updates staged before them, such as the clear
    // of robust resource initialization or an upload, must be recorded first. Those that the copy
    // overwrites entirely are removed instead.
    return mImage->flushSingleLevelUpdatesBeforeCopy(contextWgpu, index, dstOffset, extents);
}

bool TextureWgpu::hasRedefinedLevels() const
{
    return TextureHasAnyRedefinedLevels(mRedefinedLevels);
}

angle::Result TextureWgpu::copyTexture(const gl::Context *context,
                                       const gl::ImageIndex &index,
                                       GLenum internalFormat,
                                       GLenum type,
                                       gl::LevelIndex sourceLevel,
                                       bool unpackFlipY,
                                       bool unpackPremultiplyAlpha,
                                       bool unpackUnmultiplyAlpha,
                                       const gl::Texture *source)
{
    ContextWgpu *contextWgpu       = webgpu::GetImpl(context);
    TextureWgpu *sourceTextureWgpu = webgpu::GetImpl(source);

    const gl::ImageDesc &srcImageDesc = sourceTextureWgpu->mState.getImageDesc(
        NonCubeTextureTypeToTarget(source->getType()), sourceLevel.get());

    const gl::InternalFormat &internalFormatInfo = gl::GetInternalFormatInfo(internalFormat, type);
    const webgpu::Format &dstWebgpuFormat =
        contextWgpu->getFormat(internalFormatInfo.sizedInternalFormat);
    ANGLE_TRY(redefineLevel(context, dstWebgpuFormat, index, srcImageDesc.size));

    // TODO(crbug.com/438268609): Remove this and implement path to initialize the destination image
    // then stage a copy update.
    if (!mImage->isInitialized())
    {
        ANGLE_TRY(initializeImageImpl(contextWgpu, dstWebgpuFormat, index.getLevelIndex() + 1,
                                      gl::LevelIndex(sourceLevel), srcImageDesc.size));
    }

    return copySubTextureImpl(context, index, gl::kOffsetZero, sourceLevel.get(),
                              gl::Box(gl::kOffsetZero, srcImageDesc.size), unpackFlipY,
                              unpackPremultiplyAlpha, unpackUnmultiplyAlpha, dstWebgpuFormat,
                              internalFormatInfo, sourceTextureWgpu);
}

angle::Result TextureWgpu::copySubTexture(const gl::Context *context,
                                          const gl::ImageIndex &index,
                                          const gl::Offset &destOffset,
                                          gl::LevelIndex sourceLevel,
                                          const gl::Box &sourceBox,
                                          bool unpackFlipY,
                                          bool unpackPremultiplyAlpha,
                                          bool unpackUnmultiplyAlpha,
                                          const gl::Texture *source)
{
    ContextWgpu *contextWgpu       = webgpu::GetImpl(context);
    TextureWgpu *sourceTextureWgpu = webgpu::GetImpl(source);
    gl::TextureTarget target       = index.getTarget();
    gl::LevelIndex dstLevelGL(index.getLevelIndex());
    const gl::InternalFormat &internalFormat =
        *mState.getImageDesc(target, dstLevelGL.get()).format.info;
    const webgpu::Format &dstWebgpuFormat =
        contextWgpu->getFormat(internalFormat.sizedInternalFormat);
    return copySubTextureImpl(context, index, destOffset, sourceLevel.get(), sourceBox, unpackFlipY,
                              unpackPremultiplyAlpha, unpackUnmultiplyAlpha, dstWebgpuFormat,
                              internalFormat, sourceTextureWgpu);
}

angle::Result TextureWgpu::copySubTextureImpl(const gl::Context *context,
                                              const gl::ImageIndex &index,
                                              const gl::Offset &destOffset,
                                              GLint sourceLevel,
                                              const gl::Box &sourceBox,
                                              bool unpackFlipY,
                                              bool unpackPremultiplyAlpha,
                                              bool unpackUnmultiplyAlpha,
                                              const webgpu::Format &dstWebgpuFormat,
                                              const gl::InternalFormat &internalFormat,
                                              TextureWgpu *sourceTextureWgpu)
{
    ContextWgpu *contextWgpu = webgpu::GetImpl(context);
    // We need to ensure both that the source texture is initialized and any updates to it are
    // staged so we are not copying from a blank texture. If a source level is redefined, the
    // updates staged for the source are for the image that replaces the current one.
    if (sourceTextureWgpu->hasRedefinedLevels())
    {
        ANGLE_TRY(sourceTextureWgpu->respecifyImageStorageIfNecessary(contextWgpu,
                                                                      gl::Command::CopyImage));
    }
    ANGLE_TRY(sourceTextureWgpu->ensureImageInitialized(context));
    ANGLE_TRY(sourceTextureWgpu->getImage()->flushStagedUpdates(contextWgpu));
    bool stageCopy = false;
    ANGLE_TRY(prepareImageForCopy(contextWgpu, index, destOffset,
                                  gl::Extents(sourceBox.width, sourceBox.height, sourceBox.depth),
                                  sourceTextureWgpu->getImage(), &stageCopy));
    if (!stageCopy &&
        CanCopyWithTransferForCopyTexture(
            contextWgpu, *sourceTextureWgpu->getImage(), dstWebgpuFormat.getIntendedFormatID(),
            dstWebgpuFormat.getActualImageFormatID(), mImage->getUsage(), unpackFlipY,
            unpackPremultiplyAlpha, unpackUnmultiplyAlpha))
    {
        return mImage->CopyImage(contextWgpu, sourceTextureWgpu->getImage(), index, destOffset,
                                 gl::LevelIndex(sourceLevel), static_cast<uint32_t>(sourceBox.z),
                                 sourceBox, WGPUTextureAspect_All);
    }

    if (!stageCopy && CanCopyWithDraw(*sourceTextureWgpu->getImage(), mImage->getUsage()))
    {
        webgpu::TextureViewHandle srcView;
        ANGLE_TRY(sourceTextureWgpu->getImage()->createTextureViewSingleLevel(
            gl::LevelIndex(sourceLevel), 0, srcView, WGPUTextureAspect_All,
            WGPUTextureFormat_Undefined));
        // The destination is the face of a cube map, or the layer of an array texture, of the
        // index.
        webgpu::TextureViewHandle dstView;
        ANGLE_TRY(mImage->createTextureViewSingleLevel(
            gl::LevelIndex(index.getLevelIndex()), index.hasLayer() ? index.getLayerIndex() : 0,
            dstView, WGPUTextureAspect_All, WGPUTextureFormat_Undefined));

        WGPUExtent3D srcSize = sourceTextureWgpu->getImage()->getTextureDescriptor().size;
        WGPUExtent3D dstSize = mImage->getTextureDescriptor().size;
        const angle::Format &srcFormat =
            sourceTextureWgpu->getBaseLevelFormat(contextWgpu).getIntendedFormat();

        gl::Rectangle sourceRect(sourceBox.x, sourceBox.y, sourceBox.width, sourceBox.height);

        return contextWgpu->getUtils()->copyImage(
            contextWgpu, srcView, dstView, sourceRect, destOffset, srcSize, dstSize,
            unpackPremultiplyAlpha, unpackUnmultiplyAlpha, false, unpackFlipY, srcFormat,
            dstWebgpuFormat.getIntendedFormatID(), dstWebgpuFormat.getActualImageFormatID(),
            nullptr);
    }

    return mImage->copyImageCpuReadback(
        context, index, gl::Rectangle(sourceBox.x, sourceBox.y, sourceBox.width, sourceBox.height),
        destOffset, gl::Extents(sourceBox.width, sourceBox.height, sourceBox.depth), internalFormat,
        sourceTextureWgpu->getImage(), gl::LevelIndex(sourceLevel),
        static_cast<uint32_t>(sourceBox.z), /*srcFlipY=*/false);
}

angle::Result TextureWgpu::copyRenderbufferSubData(const gl::Context *context,
                                                   const gl::Renderbuffer *srcBuffer,
                                                   GLint srcX,
                                                   GLint srcY,
                                                   gl::LevelIndex dstLevel,
                                                   GLint dstX,
                                                   GLint dstY,
                                                   gl::LayerIndex dstZ,
                                                   GLsizei srcWidth,
                                                   GLsizei srcHeight)
{
    return angle::Result::Continue;
}

angle::Result TextureWgpu::copyTextureSubData(const gl::Context *context,
                                              const gl::Texture *srcTexture,
                                              gl::LevelIndex srcLevel,
                                              GLint srcX,
                                              GLint srcY,
                                              gl::LayerIndex srcZ,
                                              gl::LevelIndex dstLevel,
                                              GLint dstX,
                                              GLint dstY,
                                              gl::LayerIndex dstZ,
                                              GLsizei srcWidth,
                                              GLsizei srcHeight,
                                              GLsizei srcDepth)
{
    return angle::Result::Continue;
}

angle::Result TextureWgpu::copyCompressedTexture(const gl::Context *context,
                                                 const gl::Texture *source)
{
    return angle::Result::Continue;
}

angle::Result TextureWgpu::setStorage(const gl::Context *context,
                                      gl::TextureType type,
                                      size_t levels,
                                      GLenum internalFormat,
                                      const gl::Extents &size)
{
    ContextWgpu *contextWgpu = webgpu::GetImpl(context);

    // The storage replaces all the levels. The image is created at the first use, and gets the
    // updates staged for it.
    if (mImage == nullptr || !mOwnsImage)
    {
        setImageHelper(new webgpu::ImageHelper(), true);
    }
    else
    {
        if (mImage->isInitialized())
        {
            resetImageAndReleaseViews();
        }
        for (uint32_t level = 0; level < gl::IMPLEMENTATION_MAX_TEXTURE_LEVELS; ++level)
        {
            mImage->removeStagedUpdates(gl::LevelIndex(level));
        }
    }

    const webgpu::Format &webgpuFormat = contextWgpu->getFormat(internalFormat);
    if (!webgpuFormat.valid())
    {
        UNIMPLEMENTED();
        return angle::Result::Continue;
    }
    for (size_t level = 0; level < levels; ++level)
    {
        const gl::Extents levelSize = ComputeMipSize(size, static_cast<int>(level), type);
        mImage->stageRobustResourceClear(
            gl::ImageIndex::MakeFromType(type, static_cast<GLint>(level)), levelSize,
            webgpuFormat.getIntendedFormat(), webgpuFormat.getActualImageFormat(),
            webgpu::ImageHelper::Storage::New);
    }
    return angle::Result::Continue;
}

angle::Result TextureWgpu::setStorageExternalMemory(const gl::Context *context,
                                                    gl::TextureType type,
                                                    size_t levels,
                                                    GLenum internalFormat,
                                                    const gl::Extents &size,
                                                    gl::MemoryObject *memoryObject,
                                                    GLuint64 offset,
                                                    GLbitfield createFlags,
                                                    GLbitfield usageFlags,
                                                    const void *imageCreateInfoPNext)
{
    return angle::Result::Continue;
}

angle::Result TextureWgpu::setEGLImageTarget(const gl::Context *context,
                                             gl::TextureType type,
                                             egl::Image *image)
{
    ImageWgpu *imageWgpu = webgpu::GetImpl(image);
    setImageHelper(imageWgpu->getImage(), false);
    ASSERT(mImage->isInitialized());

    return angle::Result::Continue;
}

angle::Result TextureWgpu::setImageExternal(const gl::Context *context,
                                            gl::TextureType type,
                                            egl::Stream *stream,
                                            const egl::Stream::GLTextureDescription &desc)
{
    return angle::Result::Continue;
}

angle::Result TextureWgpu::generateMipmap(const gl::Context *context)
{
    ContextWgpu *contextWgpu = webgpu::GetImpl(context);

    gl::LevelIndex baseLevel           = gl::LevelIndex(mState.getEffectiveBaseLevel());
    const gl::ImageDesc &baseLevelDesc = mState.getBaseLevelDesc();
    const webgpu::Format &format =
        contextWgpu->getFormat(baseLevelDesc.format.info->sizedInternalFormat);

    gl::LevelIndex maxLevel = gl::LevelIndex(mState.getMipmapMaxLevel());
    ASSERT(maxLevel.get() != 0);

    for (gl::LevelIndex sourceLevel = baseLevel; sourceLevel < maxLevel; ++sourceLevel)
    {
        webgpu::TextureViewHandle srcView;
        ANGLE_TRY(mImage->createTextureViewSingleLevel(
            sourceLevel, 0, srcView, WGPUTextureAspect_All, WGPUTextureFormat_Undefined));
        gl::Extents sourceSize =
            ComputeMipSize(baseLevelDesc.size, sourceLevel - baseLevel, mState.getType());

        gl::LevelIndex destLevel = sourceLevel + 1;
        webgpu::TextureViewHandle dstView;
        ANGLE_TRY(mImage->createTextureViewSingleLevel(destLevel, 0, dstView, WGPUTextureAspect_All,
                                                       WGPUTextureFormat_Undefined));
        gl::Extents destSize =
            ComputeMipSize(baseLevelDesc.size, destLevel - baseLevel, mState.getType());

        // A GL_LINEAR blit of the whole level, whose source coordinates are computed in floats. The
        // source coordinate of the center of destination texel m is (m + 0.5) * scale.
        webgpu::UtilsWgpu::BlitParams params;
        auto setAxis = [](BlitAxis *axis, int srcSize, int dstSize) {
            axis->dstBegin  = 0;
            axis->dstEnd    = dstSize;
            axis->texScale  = static_cast<double>(srcSize) / dstSize;
            axis->texOffset = 0.5 * axis->texScale;
        };
        setAxis(&params.geometry.x, sourceSize.width, destSize.width);
        setAxis(&params.geometry.y, sourceSize.height, destSize.height);
        params.dstSize = gl_wgpu::GetExtent3D(destSize);
        params.filter  = GL_LINEAR;
        ANGLE_TRY(contextWgpu->getUtils()->blitColor(
            contextWgpu, params, srcView, 1, format.getIntendedFormatID(),
            format.getActualImageFormatID(), dstView, format.getIntendedFormatID(),
            format.getActualImageFormatID()));
    }

    return angle::Result::Continue;
}

angle::Result TextureWgpu::setBaseLevel(const gl::Context *context, GLuint baseLevel)
{
    return angle::Result::Continue;
}

angle::Result TextureWgpu::bindTexImage(const gl::Context *context, egl::Surface *surface)
{
    return angle::Result::Continue;
}

angle::Result TextureWgpu::releaseTexImage(const gl::Context *context)
{
    return angle::Result::Continue;
}

angle::Result TextureWgpu::syncState(const gl::Context *context,
                                     const gl::Texture::DirtyBits &dirtyBits,
                                     gl::Command source)
{
    ContextWgpu *contextWgpu = GetImplAs<ContextWgpu>(context);
    ANGLE_TRY(respecifyImageStorageIfNecessary(contextWgpu, source));
    const bool isGenerateMipmap = source == gl::Command::GenerateMipmap;
    ANGLE_TRY(initializeImage(contextWgpu, isGenerateMipmap
                                               ? ImageMipLevels::FullMipChainForGenerateMipmap
                                               : ImageMipLevels::EnabledLevels));

    ANGLE_TRY(mImage->flushStagedUpdates(contextWgpu));
    return angle::Result::Continue;
}

angle::Result TextureWgpu::setStorageMultisample(const gl::Context *context,
                                                 gl::TextureType type,
                                                 GLsizei samples,
                                                 GLint internalformat,
                                                 const gl::Extents &size,
                                                 bool fixedSampleLocations)
{
    return angle::Result::Continue;
}

angle::Result TextureWgpu::initializeContents(const gl::Context *context,
                                              GLenum binding,
                                              const gl::ImageIndex &imageIndex)
{
    // The clear of robust resource initialization is staged when the storage is allocated or the
    // attachment invalidated, in front of the updates that come after it (redefineLevel(),
    // setStorage(), FramebufferWgpu::invalidate()). Every use of the image records the staged
    // updates first, so there is nothing to do when the front end initializes the image.
    return angle::Result::Continue;
}

angle::Result TextureWgpu::getAttachmentRenderTarget(const gl::Context *context,
                                                     GLenum binding,
                                                     const gl::ImageIndex &imageIndex,
                                                     GLsizei samples,
                                                     FramebufferAttachmentRenderTarget **rtOut)
{
    ContextWgpu *contextWgpu = GetImplAs<ContextWgpu>(context);
    ANGLE_TRY(respecifyImageStorageIfNecessary(contextWgpu, gl::Command::Draw));
    if (!mImage->isInitialized())
    {
        ANGLE_TRY(initializeImage(contextWgpu, ImageMipLevels::EnabledLevels));
    }

    GLuint layerIndex = 0, layerCount = 0, imageLayerCount = 0;
    GetRenderTargetLayerCountAndIndex(mImage, imageIndex, &layerIndex, &layerCount,
                                      &imageLayerCount);

    // NOTE: Multisampling not yet supported
    ASSERT(samples <= 1);
    const gl::RenderToTextureImageIndex renderToTextureIndex =
        gl::RenderToTextureImageIndex::Default;

    if (layerCount == 1)
    {
        ANGLE_TRY(initSingleLayerRenderTargets(contextWgpu, imageLayerCount,
                                               gl::LevelIndex(imageIndex.getLevelIndex()),
                                               renderToTextureIndex));

        RenderTargetLevels &levelRenderTargets = mSingleLayerRenderTargets[renderToTextureIndex];
        ASSERT(imageIndex.getLevelIndex() < static_cast<int32_t>(levelRenderTargets.size()));

        std::deque<RenderTargetWgpu> &layerRenderTargets =
            levelRenderTargets[imageIndex.getLevelIndex()];
        ASSERT(imageIndex.getLayerIndex() < static_cast<int32_t>(layerRenderTargets.size()));

        *rtOut = &layerRenderTargets[layerIndex];
    }
    else
    {
        // Not yet supported.
        UNIMPLEMENTED();
    }

    return angle::Result::Continue;
}

void TextureWgpu::onSubjectStateChange(angle::SubjectIndex index, angle::SubjectMessage message)
{
    ASSERT(index == kTextureImageSubjectIndex && message == angle::SubjectMessage::SubjectChanged);

    // Forward the notification to the parent that the staging buffer changed.
    onStateChange(message);
}

angle::Result TextureWgpu::ensureImageInitialized(const gl::Context *context)
{
    return initializeImage(webgpu::GetImpl(context), ImageMipLevels::EnabledLevels);
}

void TextureWgpu::releaseOwnershipOfImage(const gl::Context *context)
{
    // The texture is the source of an EGLImage and stops using the image, which the EGLImage keeps.
    if (mImage->isInitialized())
    {
        (void)mImage->flushStagedUpdates(webgpu::GetImpl(context));
    }
    // The image now belongs to the EGLImage. The texture gets a new image, which the
    // respecification that orphaned the EGLImage defines.
    mOwnsImage = false;
    setImageHelper(new webgpu::ImageHelper(), true);
}

angle::Result TextureWgpu::setImageImpl(const gl::Context *context,
                                        GLenum internalFormat,
                                        GLenum type,
                                        const gl::ImageIndex &index,
                                        const gl::Extents &size,
                                        const gl::PixelUnpackState &unpack,
                                        gl::Buffer *unpackBuffer,
                                        const uint8_t *pixels)
{
    ContextWgpu *contextWgpu           = GetImplAs<ContextWgpu>(context);
    const gl::InternalFormat &internalFormatInfo = gl::GetInternalFormatInfo(internalFormat, type);
    const webgpu::Format &webgpuFormat =
        contextWgpu->getFormat(internalFormatInfo.sizedInternalFormat);
    ANGLE_TRY(redefineLevel(context, webgpuFormat, index, size));
    return setSubImageImpl(context, webgpuFormat, type, index, gl::Box(gl::kOffsetZero, size),
                           unpack, unpackBuffer, pixels);
}

angle::Result TextureWgpu::setSubImageImpl(const gl::Context *context,
                                           const webgpu::Format &webgpuFormat,
                                           GLenum type,
                                           const gl::ImageIndex &index,
                                           const gl::Box &area,
                                           const gl::PixelUnpackState &unpack,
                                           gl::Buffer *unpackBuffer,
                                           const uint8_t *pixels)
{
    ContextWgpu *contextWgpu = GetImplAs<ContextWgpu>(context);

    if (!webgpuFormat.valid())
    {
        UNIMPLEMENTED();
        return angle::Result::Continue;
    }

    const gl::InternalFormat &inputInternalFormatInfo = webgpuFormat.getInternalFormatInfo(type);
    gl::Extents glExtents                 = gl::Extents(area.width, area.height, area.depth);
    if (glExtents.empty() || (unpackBuffer == nullptr && pixels == nullptr))
    {
        return angle::Result::Continue;
    }

    // The OpenGL ES 3.0 specification, section 3.7.2: the data of the texels starts after the
    // images, rows and pixels that GL_UNPACK_SKIP_IMAGES, GL_UNPACK_SKIP_ROWS and
    // GL_UNPACK_SKIP_PIXELS skip, and its rows and images are GL_UNPACK_ROW_LENGTH and
    // GL_UNPACK_IMAGE_HEIGHT apart, in rows aligned to GL_UNPACK_ALIGNMENT.
    GLuint inputRowPitch = 0;
    GLuint inputDepthPitch = 0;
    GLuint inputSkipBytes  = 0;
    ANGLE_CHECK_GL_MATH(contextWgpu,
                        inputInternalFormatInfo.computeRowDepthSkipBytes(
                            type, glExtents.width, glExtents.height, unpack, index.usesTex3D(),
                            &inputRowPitch, &inputDepthPitch, &inputSkipBytes));

    const angle::Format &actualFormat = webgpuFormat.getActualImageFormat();
    uint32_t outputRowPitch           = roundUp(actualFormat.pixelBytes * glExtents.width,
                                                static_cast<uint32_t>(webgpu::kTextureRowSizeAlignment));
    uint32_t outputDepthPitch         = outputRowPitch * glExtents.height;
    uint32_t allocationSize           = outputDepthPitch * glExtents.depth;
    const gl::Offset destOffset(area.x, area.y, area.z);

    if (unpackBuffer == nullptr)
    {
        // Stage the texture upload on ImageHelper, passing the sub-region offset (area.x, area.y,
        // area.z) so that partial uploads (e.g. glTexSubImage2D) place data at the requested
        // coordinates rather than overwriting the whole subresource from (0, 0).
        ANGLE_TRY(mImage->stageTextureUpload(
            contextWgpu, webgpuFormat, type, glExtents, inputRowPitch, inputDepthPitch,
            outputRowPitch, outputDepthPitch, allocationSize, index,
            ANGLE_UNSAFE_TODO(pixels + inputSkipBytes), destOffset));
        return angle::Result::Continue;
    }

    // The OpenGL ES 3.0 specification, section 3.7.1: with a pixel unpack buffer bound, `pixels`
    // is the offset of the data in the buffer. The data ends with the last pixel of the last row
    // of the last image.
    BufferWgpu *bufferWgpu = GetImplAs<BufferWgpu>(unpackBuffer);
    GLuint endByte         = 0;
    ANGLE_CHECK_GL_MATH(contextWgpu, inputInternalFormatInfo.computePackUnpackEndByte(
                                         type, glExtents, unpack, index.usesTex3D(), &endByte));
    angle::CheckedNumeric<size_t> checkedDataOffset = reinterpret_cast<uintptr_t>(pixels);
    checkedDataOffset += inputSkipBytes;
    size_t dataOffset = 0;
    ANGLE_CHECK_GL_MATH(contextWgpu, checkedDataOffset.AssignIfValid(&dataOffset));
    ASSERT(endByte >= inputSkipBytes);
    const size_t dataSize = endByte - inputSkipBytes;

    // The texels are copied from the buffer when the data needs no conversion and has a layout
    // that WebGPU copies from: rows whose pitch is a multiple of 256 bytes and no less than the
    // size of a row of the upload, images that are no fewer rows apart than the height of the
    // upload, at an offset that is a multiple of the size of a texel. GL_UNPACK_ROW_LENGTH less
    // than the width and GL_UNPACK_IMAGE_HEIGHT less than the height are valid, and make rows or
    // images that overlap, which WebGPU doesn't copy from. The data is first copied to a buffer of
    // its own, so that the upload, which is staged, sees the contents of the buffer as of now,
    // whatever the writes to the buffer after this. Data that the CPU has, such as data that
    // glBufferData or glBufferSubData just wrote, is read rather than copied on the GPU.
    const LoadImageFunctionInfo loadFunctionInfo = webgpuFormat.getTextureLoadFunction(type);
    const size_t copyOffset   = rx::roundDownPow2(dataOffset, webgpu::kBufferCopyToBufferAlignment);
    const size_t layoutOffset = dataOffset - copyOffset;
    const bool hasRows        = glExtents.height > 1 || glExtents.depth > 1;
    const uint64_t rowBytes   = static_cast<uint64_t>(glExtents.width) * actualFormat.pixelBytes;
    const bool canCopy =
        !loadFunctionInfo.requiresConversion && !actualFormat.isBlock &&
        actualFormat.depthBits == 0 && actualFormat.stencilBits == 0 &&
        layoutOffset % actualFormat.pixelBytes == 0 &&
        (!hasRows ||
         (inputRowPitch % webgpu::kTextureRowSizeAlignment == 0 && inputRowPitch >= rowBytes)) &&
        (glExtents.depth == 1 ||
         (inputDepthPitch % inputRowPitch == 0 &&
          inputDepthPitch / inputRowPitch >= static_cast<GLuint>(glExtents.height))) &&
        bufferWgpu->getBuffer().canCopyFrom() &&
        !bufferWgpu->canReadDataWithoutWaiting(dataOffset, dataSize);
    if (canCopy)
    {
        // The copy reads up to the next multiple of 4 bytes, which is within the buffer, as its
        // size is a multiple of 4.
        const size_t copySize =
            rx::roundUpPow2(layoutOffset + dataSize, webgpu::kBufferCopyToBufferAlignment);
        webgpu::BufferHelper dataBuffer;
        ANGLE_TRY(dataBuffer.initBuffer(webgpu::GetProcs(contextWgpu), contextWgpu->getDevice(),
                                        copySize, WGPUBufferUsage_CopySrc | WGPUBufferUsage_CopyDst,
                                        webgpu::MapAtCreation::No));
        // The copy is an update of the image, which comes before the current render pass unless
        // the render pass uses the image.
        webgpu::CommandEncoderHandle commandEncoder;
        ANGLE_TRY(contextWgpu->getCommandEncoderForImageUpdate(
            mImage, webgpu::RenderPassClosureReason::CopyBufferToTexture, &commandEncoder));
        ANGLE_TRY(bufferWgpu->recordCopyToBuffer(contextWgpu, commandEncoder, copyOffset, copySize,
                                                 dataBuffer.slice().subslice(0, copySize)));

        WGPUTexelCopyBufferLayout layout = WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT;
        layout.offset                    = layoutOffset;
        layout.bytesPerRow               = hasRows ? inputRowPitch : WGPU_COPY_STRIDE_UNDEFINED;
        layout.rowsPerImage =
            glExtents.depth > 1 ? inputDepthPitch / inputRowPitch : WGPU_COPY_STRIDE_UNDEFINED;
        mImage->stageTextureUploadFromBuffer(contextWgpu, index, destOffset, glExtents,
                                             dataBuffer.getBuffer(), layout);
        return angle::Result::Continue;
    }

    // Otherwise the data is read from the buffer, after the commands issued so far, and converted
    // on the CPU as data in client memory is.
    angle::MemoryBuffer data;
    ANGLE_TRY(contextWgpu->resizeMemoryBuffer(&data, dataSize));
    ANGLE_TRY(bufferWgpu->readData(contextWgpu, dataOffset, data.span()));
    ANGLE_TRY(mImage->stageTextureUpload(contextWgpu, webgpuFormat, type, glExtents, inputRowPitch,
                                         inputDepthPitch, outputRowPitch, outputDepthPitch,
                                         allocationSize, index, data.data(), destOffset));
    return angle::Result::Continue;
}

angle::Result TextureWgpu::initializeImage(ContextWgpu *contextWgpu, ImageMipLevels mipLevels)
{
    if (mImage->isInitialized())
    {
        return angle::Result::Continue;
    }

    const gl::ImageDesc *firstLevelDesc = &mState.getBaseLevelDesc();
    uint32_t levelCount                 = getMipLevelCount(mipLevels);
    gl::LevelIndex firstLevel           = gl::LevelIndex(mState.getEffectiveBaseLevel());

    const webgpu::Format &webgpuFormat = getBaseLevelFormat(contextWgpu);
    return initializeImageImpl(contextWgpu, webgpuFormat, levelCount, firstLevel,
                               firstLevelDesc->size);
}

angle::Result TextureWgpu::initializeImageImpl(ContextWgpu *contextWgpu,
                                               const webgpu::Format &webgpuFormat,
                                               uint32_t levelCount,
                                               gl::LevelIndex firstLevel,
                                               const gl::Extents &size)
{
    const DawnProcTable *wgpu = webgpu::GetProcs(contextWgpu);

    DisplayWgpu *displayWgpu              = contextWgpu->getDisplay();
    WGPUExtent3D wgpuExtents              = gl_wgpu::GetExtent3D(size);
    WGPUTextureDimension textureDimension = gl_wgpu::GetWgpuTextureDimension(mState.getType());
    WGPUTextureUsage textureUsage         = WGPUTextureUsage_CopySrc | WGPUTextureUsage_CopyDst |
                                    WGPUTextureUsage_RenderAttachment |
                                    WGPUTextureUsage_TextureBinding;

    if (mState.getType() == gl::TextureType::CubeMap)
    {
        ASSERT(wgpuExtents.depthOrArrayLayers == 1);
        ASSERT(wgpuExtents.width == wgpuExtents.height);
        wgpuExtents.depthOrArrayLayers = 6;
    }

    return mImage->initImage(
        wgpu, webgpuFormat.getIntendedFormatID(), webgpuFormat.getActualImageFormatID(),
        displayWgpu->getDevice(), firstLevel,
        mImage->createTextureDescriptor(
            textureUsage, textureDimension, wgpuExtents,
            webgpu::GetWgpuTextureFormatFromFormatID(webgpuFormat.getActualImageFormatID()),
            levelCount, 1));
}

angle::Result TextureWgpu::redefineLevel(const gl::Context *context,
                                         const webgpu::Format &webgpuFormat,
                                         const gl::ImageIndex &index,
                                         const gl::Extents &size)
{

    if (mImage != nullptr && mOwnsImage)
    {
        // If there are any staged changes for this index, we can remove them since we're going
        // to override them with this call.
        const gl::OwnerImageIndex ownerIndex = mState.toOwnerIndex(index);
        const gl::OwnerLevel levelIndexGL    = ownerIndex.getLevelIndex();
        const gl::OwnerLayer layerIndex      = ownerIndex.getLayerIndex();

        if (index.hasLayer())
        {
            mImage->removeSingleSubresourceStagedUpdates(gl::LevelIndex(levelIndexGL.get()),
                                                         layerIndex.get(), index.getLayerCount());
        }
        else
        {
            mImage->removeStagedUpdates(gl::LevelIndex(levelIndexGL.get()));
        }

        if (mImage->isInitialized())
        {
            TextureLevelAllocation levelAllocation =
                mImage->isTextureLevelInAllocatedImage(gl::LevelIndex(levelIndexGL.get()))
                    ? TextureLevelAllocation::WithinAllocatedImage
                    : TextureLevelAllocation::OutsideAllocatedImage;
            TextureLevelDefinition levelDefinition =
                IsTextureLevelDefinitionCompatibleWithImage(
                    mImage, index.getType(), gl::LevelIndex(levelIndexGL.get()), size, webgpuFormat)
                    ? TextureLevelDefinition::Compatible
                    : TextureLevelDefinition::Incompatible;
            // Note: ImageHelper::mFirstAllocatedLevel should eventually track gl::OwnerLevel
            // directly instead of gl::LevelIndex.
            const gl::OwnerLevel firstAllocatedLevel =
                gl::OwnerLevel(mImage->getFirstAllocatedLevel().get());
            if (TextureRedefineLevel(levelAllocation, levelDefinition, mState.getImmutableFormat(),
                                     mImage->getLevelCount(), ownerIndex, firstAllocatedLevel,
                                     &mRedefinedLevels))
            {
                resetImageAndReleaseViews();
            }
        }
    }
    else
    {
        setImageHelper(new webgpu::ImageHelper, true);
    }

    // The new definition of the level has no contents yet. Stage its robust resource
    // initialization. The data of glTexImage* supersedes it. The level is in a texture that is
    // created after this if there is no image, if the image doesn't have the level, or if the
    // image is released at the next sync because the level is redefined incompatibly.
    if (webgpuFormat.valid())
    {
        const gl::OwnerImageIndex ownerIndex = mState.toOwnerIndex(index);
        const gl::OwnerLevel ownerLevel      = ownerIndex.getLevelIndex();
        const uint32_t face =
            index.getType() == gl::TextureType::CubeMap ? ownerIndex.getLayerIndex().get() : 0;
        const gl::LevelIndex level(index.getLevelIndex());
        const bool isNewStorage = !mImage->isTextureLevelInAllocatedImage(level) ||
                                  mRedefinedLevels[face].test(ownerLevel.get());
        mImage->stageRobustResourceClear(index, size, webgpuFormat.getIntendedFormat(),
                                         webgpuFormat.getActualImageFormat(),
                                         isNewStorage ? webgpu::ImageHelper::Storage::New
                                                      : webgpu::ImageHelper::Storage::Reused);
    }

    return angle::Result::Continue;
}

uint32_t TextureWgpu::getMipLevelCount(ImageMipLevels mipLevels) const
{
    switch (mipLevels)
    {
        // Returns level count from base to max that has been specified, i.e, enabled.
        case ImageMipLevels::EnabledLevels:
            return mState.getEnabledLevelCount();
        // Returns all mipmap levels from base to max regardless if an image has been specified or
        // not.
        case ImageMipLevels::FullMipChainForGenerateMipmap:
            return getMaxLevelCount() - mState.getEffectiveBaseLevel();

        default:
            UNREACHABLE();
            return 0;
    }
}

uint32_t TextureWgpu::getMaxLevelCount() const
{
    // getMipmapMaxLevel will be 0 here if mipmaps are not used, so the levelCount is always +1.
    return mState.getMipmapMaxLevel() + 1;
}

angle::Result TextureWgpu::respecifyImageStorageIfNecessary(ContextWgpu *contextWgpu,
                                                            gl::Command source)
{
    ASSERT(mState.getBuffer().get() == nullptr);

    // Before redefining the image for any reason, check to see if it's about to go through mipmap
    // generation.  In that case, drop every staged change for the subsequent mips after base, and
    // make sure the image is created with the complete mip chain.
    const bool isGenerateMipmap = source == gl::Command::GenerateMipmap;
    // The levels after the base level, which glGenerateMipmap replaces, so the image that replaces
    // this one doesn't need their contents.
    gl::TexLevelMask generatedLevels;
    if (isGenerateMipmap)
    {
        prepareForGenerateMipmap(contextWgpu);
        generatedLevels =
            gl::TexLevelMask(angle::BitMask<uint32_t>(mState.getMipmapMaxLevel() + 1) &
                             ~angle::BitMask<uint32_t>(mState.getEffectiveBaseLevel() + 1));
    }

    // Set base and max level before initializing the image
    ANGLE_TRY(maybeUpdateBaseMaxLevels(contextWgpu, generatedLevels));

    // It is possible for the image to have a single level (because it doesn't use mipmapping),
    // then have more levels defined in it and mipmapping enabled.  In that case, the image needs
    // to be recreated.
    bool isMipmapEnabledByMinFilter = false;
    if (!isGenerateMipmap && mImage && mImage->isInitialized())
    {
        isMipmapEnabledByMinFilter =
            mImage->getLevelCount() < getMipLevelCount(ImageMipLevels::EnabledLevels);
    }

    // If generating mipmaps and the image needs to be recreated (not full-mip already, or changed
    // usage flags), make sure it's recreated.
    if (isGenerateMipmap && mImage && mImage->isInitialized() &&
        (!mState.getImmutableFormat() &&
         mImage->getLevelCount() !=
             getMipLevelCount(ImageMipLevels::FullMipChainForGenerateMipmap)))
    {
        stageCopiesOfDefinedLevels(contextWgpu, generatedLevels);
        resetImageAndReleaseViews();
    }

    // Also recreate the image if it's changed in usage, or if any of its levels are redefined and
    // no update to base/max levels were done (otherwise the above call would have already taken
    // care of this).
    //
    // The staged updates are not flushed into the image that is released: those of redefined
    // levels, such as robust resource initialization clears, are for the new definitions, and the
    // others would be lost with the image. They are flushed into the new image, after the copies
    // of the levels that are not redefined, which the new image keeps.
    if (TextureHasAnyRedefinedLevels(mRedefinedLevels) || isMipmapEnabledByMinFilter)
    {
        stageCopiesOfDefinedLevels(contextWgpu, generatedLevels);
        resetImageAndReleaseViews();
    }

    return angle::Result::Continue;
}

void TextureWgpu::prepareForGenerateMipmap(ContextWgpu *contextWgpu)
{
    const gl::OwnerLevel baseLevel =
        mState.toOwnerLevel(gl::LevelIndex(mState.getEffectiveBaseLevel()));
    const gl::OwnerLevel maxLevel = mState.toOwnerLevel(gl::LevelIndex(mState.getMipmapMaxLevel()));

    // Remove staged updates to the range that's being respecified (which is all the mips except
    // baseLevel).
    gl::OwnerLevel firstGeneratedLevel = baseLevel + 1;
    for (gl::OwnerLevel levelToRemove = firstGeneratedLevel; levelToRemove < maxLevel;
         ++levelToRemove)
    {
        mImage->removeStagedUpdates(gl::LevelIndex(levelToRemove.get()));
    }

    TextureRedefineGenerateMipmapLevels(baseLevel, maxLevel, firstGeneratedLevel,
                                        &mRedefinedLevels);

    // If generating mipmap and base level is incompatibly redefined, the image is going to be
    // recreated.  Don't try to preserve the other mips.
    if (IsTextureLevelRedefined(mRedefinedLevels, mState.getType(), baseLevel))
    {
        ASSERT(!mState.getImmutableFormat());
        resetImageAndReleaseViews();
    }
}

angle::Result TextureWgpu::maybeUpdateBaseMaxLevels(ContextWgpu *contextWgpu,
                                                    const gl::TexLevelMask &generatedLevels)
{
    bool baseLevelChanged = mCurrentBaseLevel.get() != static_cast<GLint>(mState.getBaseLevel());
    bool maxLevelChanged  = mCurrentMaxLevel.get() != static_cast<GLint>(mState.getMaxLevel());

    if (!maxLevelChanged && !baseLevelChanged)
    {
        return angle::Result::Continue;
    }

    // The levels that the texture uses, which the image has: the maximum level is not larger than
    // the base level plus the number of the levels of the size of the base level (the OpenGL ES 3.0
    // specification, section 3.8.10.4). The maximum level of a mutable texture is 1000 by default.
    gl::LevelIndex newBaseLevel = gl::LevelIndex(mState.getEffectiveBaseLevel());
    gl::LevelIndex newMaxLevel  = gl::LevelIndex(mState.getMipmapMaxLevel());
    ASSERT(newBaseLevel <= newMaxLevel);

    // The levels are compared with those of the state at the next sync.
    const gl::LevelIndex stateBaseLevel(mState.getBaseLevel());
    const gl::LevelIndex stateMaxLevel(mState.getMaxLevel());

    if (!mImage->isInitialized())
    {
        // The image is created with the current base and max levels. Otherwise the next sync after
        // its creation would see them as changed, and release it with its contents.
        mCurrentBaseLevel = stateBaseLevel;
        mCurrentMaxLevel  = stateMaxLevel;
        return angle::Result::Continue;
    }

    if (mState.getImmutableFormat())
    {
        // For immutable texture, baseLevel/maxLevel should be a subset of the texture's actual
        // number of mip levels. We don't need to respecify an image.
        ASSERT(!baseLevelChanged || newBaseLevel >= mImage->getFirstAllocatedLevel());
        ASSERT(!maxLevelChanged || newMaxLevel < gl::LevelIndex(mImage->getLevelCount()));
    }
    else if ((newBaseLevel >= mImage->getFirstAllocatedLevel()) &&
             (newMaxLevel <= mImage->getLastAllocatedLevel()))
    {
        // With a valid image, check if only changing the maxLevel to a subset of the texture's
        // actual number of mip levels
    }
    else
    {
        stageCopiesOfDefinedLevels(contextWgpu, generatedLevels);
        resetImageAndReleaseViews();
        return angle::Result::Continue;
    }

    mCurrentBaseLevel = stateBaseLevel;
    mCurrentMaxLevel  = stateMaxLevel;

    return angle::Result::Continue;
}

angle::Result TextureWgpu::initSingleLayerRenderTargets(
    ContextWgpu *contextWgpu,
    GLuint layerCount,
    gl::LevelIndex levelIndex,
    gl::RenderToTextureImageIndex renderToTextureIndex)
{
    RenderTargetLevels &allLevelsRenderTargets = mSingleLayerRenderTargets[renderToTextureIndex];

    if (allLevelsRenderTargets.size() <= static_cast<uint32_t>(levelIndex.get()))
    {
        allLevelsRenderTargets.resize(levelIndex.get() + 1);
    }

    std::deque<RenderTargetWgpu> &renderTargets = allLevelsRenderTargets[levelIndex.get()];

    // Lazy init. Check if already initialized.
    if (!renderTargets.empty())
    {
        return angle::Result::Continue;
    }

    // There are |layerCount| render targets, one for each layer
    renderTargets.resize(layerCount);

    for (uint32_t layerIndex = 0; layerIndex < layerCount; ++layerIndex)
    {
        webgpu::TextureViewHandle textureView;
        ANGLE_TRY(mImage->createTextureViewSingleLevel(levelIndex, layerIndex, textureView,
                                                       WGPUTextureAspect_All,
                                                       WGPUTextureFormat_Undefined));

        renderTargets[layerIndex].set(mImage, textureView, mImage->toWgpuLevel(levelIndex),
                                      layerIndex, mImage->toWgpuTextureFormat());
    }

    return angle::Result::Continue;
}

const webgpu::Format &TextureWgpu::getBaseLevelFormat(ContextWgpu *contextWgpu) const
{
    const gl::ImageDesc &baseLevelDesc = mState.getBaseLevelDesc();
    return contextWgpu->getFormat(baseLevelDesc.format.info->sizedInternalFormat);
}

void TextureWgpu::setImageHelper(webgpu::ImageHelper *imageHelper, bool ownsImageHelper)
{
    // The render targets hold views of the current image. That image may stay in use by an
    // EGLImage, or be destroyed, so the render targets are made again for the new image.
    releaseRenderTargets();

    // Stop observing the current image also when the texture does not own it.
    mImageObserverBinding.bind(imageHelper);
    if (mOwnsImage)
    {
        SafeDelete(mImage);
    }

    mImage     = imageHelper;
    mOwnsImage = ownsImageHelper;

    onStateChange(angle::SubjectMessage::SubjectChanged);
}

void TextureWgpu::stageCopiesOfDefinedLevels(ContextWgpu *contextWgpu,
                                             const gl::TexLevelMask &skippedLevels)
{
    // GL keeps the contents of the levels that are not specified again (the OpenGL ES 3.0
    // specification, section 3.8.3), but the image that replaces this one is created for the
    // current definitions of the levels, with more levels, other levels or another size. It gets
    // the copies of the levels that are defined as they are in this image.
    if (!mOwnsImage || mImage == nullptr || !mImage->isInitialized())
    {
        return;
    }
    // WebGPU doesn't copy depth24plus. These levels are not kept.
    const WGPUTextureFormat wgpuFormat = mImage->toWgpuTextureFormat();
    if (wgpuFormat == WGPUTextureFormat_Depth24Plus ||
        wgpuFormat == WGPUTextureFormat_Depth24PlusStencil8)
    {
        return;
    }
    const gl::TextureType type = mState.getType();
    const bool isCubeMap       = type == gl::TextureType::CubeMap;
    const uint32_t faceCount   = isCubeMap ? gl::kCubeFaceCount : 1;
    for (gl::LevelIndex levelGL = mImage->getFirstAllocatedLevel();
         levelGL <= mImage->getLastAllocatedLevel(); ++levelGL)
    {
        const gl::OwnerLevel ownerLevel = mState.toOwnerLevel(levelGL);
        if (skippedLevels.test(levelGL.get()))
        {
            continue;
        }
        for (uint32_t face = 0; face < faceCount; ++face)
        {
            // A level that is redefined has new contents.
            if (mRedefinedLevels[face].test(ownerLevel.get()))
            {
                continue;
            }
            const gl::TextureTarget target = isCubeMap ? gl::CubeFaceIndexToTextureTarget(face)
                                                       : gl::NonCubeTextureTypeToTarget(type);
            const gl::ImageDesc &desc      = mState.getImageDesc(target, levelGL.get());
            if (desc.format.info == nullptr || !desc.format.valid() || desc.size.empty())
            {
                continue;
            }
            const webgpu::Format &format =
                contextWgpu->getFormat(desc.format.info->sizedInternalFormat);
            if (!IsTextureLevelDefinitionCompatibleWithImage(mImage, type, levelGL, desc.size,
                                                             format))
            {
                continue;
            }
            const uint32_t layerCount =
                isCubeMap || type == gl::TextureType::_3D
                    ? 1
                    : mImage->getLevelSize(mImage->toWgpuLevel(levelGL)).depthOrArrayLayers;
            mImage->stageCopyOfLevel(levelGL, isCubeMap ? face : 0, layerCount);
        }
    }
}

void TextureWgpu::resetImageAndReleaseViews()
{
    releaseRenderTargets();
    mImage->resetImage();
    // The image that replaces this one is created with the current level definitions.
    for (gl::TexLevelMask &redefinedLevels : mRedefinedLevels)
    {
        redefinedLevels.reset();
    }
}

void TextureWgpu::releaseRenderTargets()
{
    for (RenderTargetLevels &renderTargets : mSingleLayerRenderTargets)
    {
        for (std::deque<RenderTargetWgpu> &levelRenderTargets : renderTargets)
        {
            levelRenderTargets.clear();
        }
        renderTargets.clear();
    }
}

}  // namespace rx
