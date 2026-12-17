//
// Copyright 2021 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// ImageMtl.cpp:
//    Implements the class methods for ImageMtl.
//

#include "libANGLE/renderer/metal/ImageMtl.h"

#include "common/debug.h"
#include "libANGLE/Context.h"
#include "libANGLE/Display.h"
#include "libANGLE/renderer/metal/ContextMtl.h"
#include "libANGLE/renderer/metal/DisplayMtl.h"
#include "libANGLE/renderer/metal/IOSurfaceSurfaceMtl.h"
#include "libANGLE/renderer/metal/RenderBufferMtl.h"
#include "libANGLE/renderer/metal/TextureMtl.h"
#include "libANGLE/renderer/metal/mtl_utils.h"

namespace rx
{

namespace
{
struct MetalTextureImageFormat
{
    // The GL format of the image and of its targets.
    GLenum sizedInternalFormat = GL_NONE;
    // The intended format of the Metal texture.
    angle::FormatID intendedFormatId = angle::FormatID::NONE;
    // Whether the image keeps the B, G, R order of the Metal texture, which no GL format gives.
    bool isBGRX = false;
};

MetalTextureImageFormat GetMetalTextureImageFormat(id<MTLTexture> texture,
                                                   const egl::AttributeMap &attribs)
{
    angle::FormatID angleFormatId = mtl::Format::MetalToAngleFormatID(texture.pixelFormat);
    if (angleFormatId == angle::FormatID::NONE)
    {
        return {};
    }

    const angle::Format *textureAngleFormat = &angle::Format::Get(angleFormatId);
    ASSERT(textureAngleFormat);

    GLenum sizedInternalFormat = textureAngleFormat->glInternalFormat;

    if (attribs.contains(EGL_TEXTURE_INTERNAL_FORMAT_ANGLE))
    {
        const GLenum internalFormat =
            static_cast<GLenum>(attribs.get(EGL_TEXTURE_INTERNAL_FORMAT_ANGLE));
        GLenum type       = gl::GetSizedInternalFormatInfo(sizedInternalFormat).type;
        const auto format = gl::Format(internalFormat, type);
        if (!format.valid())
        {
            return {};
        }

        sizedInternalFormat = format.info->sizedInternalFormat;
    }

    // EGL_ANGLE_metal_texture_client_buffer: the 8-bit RGB internal formats don't define the order
    // of the components in memory, so an image with one of them keeps the B, G, R order of a
    // texture that stores B, G, R, A, and doesn't use the fourth byte. This is the layout of RGB
    // IOSurface pbuffers of 'BGRA' IOSurfaces (EGL_ANGLE_iosurface_client_buffer). The other
    // internal formats reinterpret the texture in the order of their components.
    const bool isBGRATexture = texture.pixelFormat == MTLPixelFormatBGRA8Unorm ||
                               texture.pixelFormat == MTLPixelFormatBGRA8Unorm_sRGB;
    if (isBGRATexture && sizedInternalFormat == GL_RGB8)
    {
        return {sizedInternalFormat, angle::FormatID::B8G8R8X8_UNORM, true};
    }
    if (isBGRATexture && sizedInternalFormat == GL_SRGB8)
    {
        return {sizedInternalFormat, angle::FormatID::B8G8R8X8_UNORM_SRGB, true};
    }

    const angle::FormatID intendedFormatId = angle::Format::InternalFormatToID(sizedInternalFormat);
    return {angle::Format::Get(intendedFormatId).glInternalFormat, intendedFormatId, false};
}

bool IsYUVImage(const egl::AttributeMap &attribs)
{
    return attribs.getAsInt(EGL_TEXTURE_INTERNAL_FORMAT_ANGLE, GL_NONE) ==
           GL_G8_B8R8_2PLANE_420_UNORM_ANGLE;
}

// EGL_ANGLE_metal_texture_client_buffer: <buffer> of a GL_G8_B8R8_2PLANE_420_UNORM_ANGLE image is
// the MTLPixelFormatR8Unorm texture of the luma plane of an NV12 IOSurface, with the layout that
// YUV pbuffers require (EGL_ANGLE_iosurface_client_buffer). The implementation only samples the
// planes, so <buffer> needs MTLTextureUsageShaderRead rather than MTLTextureUsageRenderTarget.
egl::Error ValidateYUVClientBuffer(id<MTLTexture> texture, const egl::AttributeMap &attribs)
{
    if (attribs.getAsInt(EGL_METAL_TEXTURE_ARRAY_SLICE_ANGLE, 0) != 0)
    {
        return egl::Error(EGL_BAD_ATTRIBUTE, "Invalid texture array slice for a YUV image");
    }
    if (texture.textureType != MTLTextureType2D || texture.pixelFormat != MTLPixelFormatR8Unorm ||
        texture.sampleCount != 1)
    {
        return egl::Error(EGL_BAD_PARAMETER,
                          "A YUV image needs a 2D MTLPixelFormatR8Unorm Metal texture");
    }
    if ((texture.usage & MTLTextureUsageShaderRead) == 0)
    {
        return egl::Error(EGL_BAD_PARAMETER, "Metal texture usage lacks MTLTextureUsageShaderRead");
    }
    IOSurfaceRef ioSurface = texture.iosurface;
    if (!ioSurface || texture.iosurfacePlane != 0 ||
        !IOSurfaceSurfaceMtl::IsNV12IOSurface(ioSurface))
    {
        return egl::Error(EGL_BAD_PARAMETER,
                          "A YUV image needs a Metal texture of plane 0 of an NV12 IOSurface");
    }
    if (texture.width != IOSurfaceGetWidthOfPlane(ioSurface, 0) ||
        texture.height != IOSurfaceGetHeightOfPlane(ioSurface, 0))
    {
        return egl::Error(EGL_BAD_PARAMETER,
                          "A YUV image needs a Metal texture of the size of the luma plane");
    }
    return egl::NoError();
}
}  // anonymous namespace

// TextureImageSiblingMtl implementation
TextureImageSiblingMtl::TextureImageSiblingMtl(EGLClientBuffer buffer,
                                               const egl::AttributeMap &attribs)
    : mBuffer(buffer), mAttribs(attribs), mGLFormat(GL_NONE)
{}

TextureImageSiblingMtl::~TextureImageSiblingMtl() {}

// Static
egl::Error TextureImageSiblingMtl::ValidateClientBuffer(const DisplayMtl *display,
                                                        EGLClientBuffer buffer,
                                                        const egl::AttributeMap &attribs)
{
    id<MTLTexture> texture = (__bridge id<MTLTexture>)(buffer);
    if (!texture || texture.device != display->getMetalDevice())
    {
        return egl::Error(EGL_BAD_ATTRIBUTE);
    }

    if (texture.textureType != MTLTextureType2D && texture.textureType != MTLTextureTypeCube &&
        texture.textureType != MTLTextureType2DArray)
    {
        return egl::Error(EGL_BAD_ATTRIBUTE);
    }

    if (IsYUVImage(attribs))
    {
        return ValidateYUVClientBuffer(texture, attribs);
    }

    // The orientation and the YUV conversion hints are only for YUV images, as for pbuffers
    // (EGL_ANGLE_iosurface_client_buffer).
    if (attribs.getAsInt(EGL_IOSURFACE_ORIENTATION_ANGLE, 0) != 0 ||
        attribs.contains(EGL_YUV_COLOR_SPACE_HINT_EXT) ||
        attribs.contains(EGL_SAMPLE_RANGE_HINT_EXT))
    {
        return egl::Error(EGL_BAD_ATTRIBUTE,
                          "The orientation and the YUV hints need a YUV internal format");
    }

    // The implementation renders to the texture, such as to initialize the alpha of an image whose
    // format has no alpha (EGL_ANGLE_metal_texture_client_buffer). The usage is a property of
    // <buffer>, not of an attribute.
    if ((texture.usage & MTLTextureUsageRenderTarget) == 0)
    {
        return egl::Error(EGL_BAD_PARAMETER,
                          "Metal texture usage lacks MTLTextureUsageRenderTarget");
    }

    const MetalTextureImageFormat imageFormat = GetMetalTextureImageFormat(texture, attribs);
    const mtl::Format &format = display->getPixelFormat(imageFormat.intendedFormatId);
    if (!format.valid())
    {
        return egl::Error(EGL_BAD_ATTRIBUTE, "Unrecognized format");
    }

    angle::FormatID srcAngleFormatId = mtl::Format::MetalToAngleFormatID(texture.pixelFormat);
    const mtl::Format &srcFormat     = display->getPixelFormat(srcAngleFormatId);
    if (!format.isViewCompatible(srcFormat))
    {
        return egl::Error(EGL_BAD_ATTRIBUTE, "Incompatible format");
    }

    unsigned textureArraySlice =
        static_cast<unsigned>(attribs.getAsInt(EGL_METAL_TEXTURE_ARRAY_SLICE_ANGLE, 0));
    if (texture.textureType != MTLTextureType2DArray && textureArraySlice > 0)
    {
        return egl::Error(EGL_BAD_ATTRIBUTE,
                          "Invalid texture type for non-zero texture array slice");
    }
    if (textureArraySlice >= texture.arrayLength)
    {
        std::ostringstream err;
        err << "Invalid texture array slice: " << textureArraySlice;
        return egl::Error(EGL_BAD_ATTRIBUTE, err.str());
    }

    return egl::NoError();
}

egl::Error TextureImageSiblingMtl::initialize(const egl::Display *display)
{
    DisplayMtl *displayMtl = mtl::GetImpl(display);
    if (initImpl(displayMtl) != angle::Result::Continue)
    {
        return egl::Error(EGL_BAD_PARAMETER);
    }

    return egl::NoError();
}

angle::Result TextureImageSiblingMtl::initImpl(DisplayMtl *displayMtl)
{
    mNativeTexture = mtl::Texture::MakeFromMetal((__bridge id<MTLTexture>)(mBuffer));

    if (IsYUVImage(mAttribs))
    {
        return initYUVSource(displayMtl);
    }

    const MetalTextureImageFormat imageFormat =
        GetMetalTextureImageFormat(mNativeTexture->get(), mAttribs);
    mFormat = displayMtl->getPixelFormat(imageFormat.intendedFormatId);

    if (mNativeTexture->textureType() == MTLTextureType2DArray ||
        mNativeTexture->pixelFormat() != mFormat.metalFormat)
    {
        mtl::TextureRef baseTexture = std::move(mNativeTexture);
        unsigned textureArraySlice =
            static_cast<unsigned>(mAttribs.getAsInt(EGL_METAL_TEXTURE_ARRAY_SLICE_ANGLE, 0));
        mNativeTexture = baseTexture->createSliceMipViewWithCompatibleFormat(
            textureArraySlice, mtl::kZeroNativeMipLevel, mFormat.metalFormat);
    }
    else if (mNativeTexture->mipmapLevels() > 1)
    {
        // The image is level 0 of the texture. Its targets use a view of only that level, so that
        // glGenerateMipmap on a target, which makes the target stop using the image
        // (EGL_KHR_image_base), generates the levels in storage of its own and doesn't write the
        // other levels of the texture.
        mNativeTexture = mNativeTexture->createMipView(mtl::kZeroNativeMipLevel);
    }

    if (mNativeTexture)
    {
        size_t resourceSize = EstimateTextureSizeInBytes(
            mFormat, mNativeTexture->widthAt0(), mNativeTexture->heightAt0(),
            mNativeTexture->depthAt0(), mNativeTexture->samples(), mNativeTexture->mipmapLevels());
        mNativeTexture->setEstimatedByteSize(resourceSize);
    }

    mGLFormat = gl::Format(imageFormat.sizedInternalFormat);
    // The targets store the image in the format of its GL format, except in the B, G, R, X layout.
    mTargetFormat = imageFormat.isBGRX
                        ? mFormat
                        : displayMtl->getPixelFormat(angle::Format::InternalFormatToID(
                              mGLFormat.info->sizedInternalFormat));

    mRenderable = mFormat.getCaps().depthRenderable || mFormat.getCaps().colorRenderable;

    // Some formats are not filterable but renderable such as integer formats. In this case, treat
    // them as texturable as well.
    mTextureable = mFormat.getCaps().filterable || mRenderable;

    if (mNativeTexture && !mFormat.hasDepthOrStencilBits())
    {
        // Rendering to the image doesn't write the channels that its format doesn't have. The
        // views of the texture share the mask.
        mNativeTexture->setColorWritableMask(mtl::GetEmulatedColorWriteMask(mFormat));

        // OpenGL ES 3.0 sections 3.9.2.1 (table 3.24) and 4.3.2: sampling and reading an image
        // whose format has no alpha return an alpha of 1, so the alpha of the Metal texture is
        // initialized to 1, with a draw or with the load action of a clear. The Metal texture can
        // be rendered to (ValidateClientBuffer()).
        mEmulatedAlphaNeedsInit =
            mtl::HasEmulatedAlpha(mFormat) && mFormat.getCaps().colorRenderable;
    }

    return angle::Result::Continue;
}

angle::Result TextureImageSiblingMtl::initYUVSource(DisplayMtl *displayMtl)
{
    // As IOSurfaceSurfaceMtl does for a YUV pbuffer: the luma plane is sampled as R8, the chroma
    // plane as RG8, and the copy converts them to RGB with the hints and the orientation.
    IOSurfaceRef ioSurface = mNativeTexture->get().iosurface;
    ANGLE_MTL_OBJC_SCOPE
    {
        MTLTextureDescriptor *chromaDesc = [MTLTextureDescriptor
            texture2DDescriptorWithPixelFormat:MTLPixelFormatRG8Unorm
                                         width:IOSurfaceGetWidthOfPlane(ioSurface, 1)
                                        height:IOSurfaceGetHeightOfPlane(ioSurface, 1)
                                     mipmapped:NO];
        chromaDesc.usage                 = MTLTextureUsageShaderRead;
        angle::ObjCPtr<id<MTLTexture>> chroma =
            angle::adoptObjCPtr([displayMtl->getMetalDevice() newTextureWithDescriptor:chromaDesc
                                                                             iosurface:ioSurface
                                                                                 plane:1]);
        if (!chroma)
        {
            return angle::Result::Stop;
        }
        mChromaTexture = mtl::Texture::MakeFromMetal(chroma.get());
    }

    mIsYUVSource    = true;
    mFormat         = displayMtl->getPixelFormat(angle::FormatID::R8_UNORM);
    mTargetFormat   = mFormat;
    mGLFormat       = gl::Format(GL_G8_B8R8_2PLANE_420_UNORM_ANGLE);
    mYUVOrientation = mAttribs.getAsInt(EGL_IOSURFACE_ORIENTATION_ANGLE, 0);
    mYUVToRGBMatrix = IOSurfaceSurfaceMtl::ComputeYCbCrToRGBMatrix(
        mAttribs.getAsInt(EGL_YUV_COLOR_SPACE_HINT_EXT, EGL_ITU_REC601_EXT),
        mAttribs.getAsInt(EGL_SAMPLE_RANGE_HINT_EXT, EGL_YUV_NARROW_RANGE_EXT));

    // The image is never written, so it is not renderable. It is texturable so that it can be the
    // target of glEGLImageTargetTexture2DOES, but the texture is sampler-incomplete
    // (gl::TextureState::computeSamplerCompleteness()) and only a copy source.
    mRenderable  = false;
    mTextureable = true;

    mNativeTexture->setEstimatedByteSize(mNativeTexture->widthAt0() * mNativeTexture->heightAt0() +
                                         2 * mChromaTexture->widthAt0() *
                                             mChromaTexture->heightAt0());
    return angle::Result::Continue;
}

gl::InitState TextureImageSiblingMtl::getInitState() const
{
    return mEmulatedAlphaNeedsInit ? gl::InitState::MayNeedInit : gl::InitState::Initialized;
}

angle::Result TextureImageSiblingMtl::initializeEmulatedAlpha(const gl::Context *context)
{
    ASSERT(mEmulatedAlphaNeedsInit);
    // A cube texture has a level 0 image for each face. Other textures are 2D, an array slice is
    // a 2D view.
    const bool isCube      = mNativeTexture->textureType() == MTLTextureTypeCube;
    const size_t faceCount = isCube ? gl::kCubeFaceCount : 1;
    for (size_t face = 0; face < faceCount; ++face)
    {
        const gl::ImageIndex index =
            isCube ? gl::ImageIndex::MakeCubeMapFace(gl::CubeFaceIndexToTextureTarget(face), 0)
                   : gl::ImageIndex::Make2D(0);
        // Initialize only the alpha channel, with a draw that keeps the other channels.
        ANGLE_TRY(mtl::InitializeTextureContentsGPU(
            context, mNativeTexture, mFormat, mtl::ImageNativeIndex::FromBaseZeroGLIndex(index),
            MTLColorWriteMaskAlpha));
    }
    mEmulatedAlphaNeedsInit = false;
    return angle::Result::Continue;
}

void TextureImageSiblingMtl::onDestroy(const egl::ThreadSafeDisplay *display)
{
    mNativeTexture = nullptr;
    mChromaTexture = nullptr;
}

gl::Format TextureImageSiblingMtl::getFormat() const
{
    return mGLFormat;
}

bool TextureImageSiblingMtl::isRenderable(const gl::Context *context) const
{
    return mRenderable;
}

bool TextureImageSiblingMtl::isTexturable(const gl::Context *context) const
{
    return mTextureable;
}

gl::Extents TextureImageSiblingMtl::getSize() const
{
    if (!mNativeTexture)
    {
        return gl::Extents(0, 0, 0);
    }
    gl::Extents size = mNativeTexture->sizeAt0();
    // The texture image of a YUV source is oriented, as the one of a YUV pbuffer.
    if ((mYUVOrientation & EGL_IOSURFACE_ORIENTATION_SWAP_XY_ANGLE) != 0)
    {
        std::swap(size.width, size.height);
    }
    return size;
}

size_t TextureImageSiblingMtl::getSamples() const
{
    uint32_t samples = mNativeTexture ? mNativeTexture->samples() : 0;
    return samples > 1 ? samples : 0;
}

bool TextureImageSiblingMtl::isYUV() const
{
    return false;
}

bool TextureImageSiblingMtl::hasProtectedContent() const
{
    return false;
}

// ImageMtl implementation
ImageMtl::ImageMtl(const egl::ImageState &state, const gl::Context *context) : ImageImpl(state) {}

ImageMtl::~ImageMtl() {}

void ImageMtl::onDestroy(const egl::ThreadSafeDisplay *display)
{
    mNativeTexture = nullptr;
}

egl::Error ImageMtl::initialize(const egl::Display *display)
{
    if (mState.target == EGL_METAL_TEXTURE_ANGLE)
    {
        const TextureImageSiblingMtl *externalImageSibling =
            GetImplAs<TextureImageSiblingMtl>(GetAs<egl::ExternalImageSibling>(mState.source));

        mNativeTexture = externalImageSibling->getTexture();
        mFormat        = externalImageSibling->getTargetFormatMtl();

        switch (mNativeTexture->textureType())
        {
            case MTLTextureType2D:
            case MTLTextureType2DArray:
                mImageTextureType = gl::TextureType::_2D;
                break;
            case MTLTextureTypeCube:
                mImageTextureType = gl::TextureType::CubeMap;
                break;
            default:
                UNREACHABLE();
        }
    }
    else
    {
        UNREACHABLE();
        return egl::Error(EGL_BAD_ACCESS);
    }

    return egl::NoError();
}

const TextureImageSiblingMtl *ImageMtl::getYUVSource() const
{
    if (mState.target != EGL_METAL_TEXTURE_ANGLE || !mState.source)
    {
        return nullptr;
    }
    const TextureImageSiblingMtl *externalImageSibling =
        GetImplAs<TextureImageSiblingMtl>(GetAs<egl::ExternalImageSibling>(mState.source));
    return externalImageSibling->isYUVSource() ? externalImageSibling : nullptr;
}

angle::Result ImageMtl::orphan(const gl::Context *context, egl::ImageSibling *sibling)
{
    if (sibling == mState.source)
    {
        mNativeTexture = nullptr;
    }
    else if (mState.target == EGL_METAL_TEXTURE_ANGLE && mState.source && context &&
             context->isRobustResourceInitEnabled() && !context->isContextLost())
    {
        // A target that leaves the image has initialized all of it first
        // (ImageSibling::resolveDeferredInitForRelease()), which wrote the emulated alpha: with the
        // initialization of the alpha, of all channels, or with a clear of all of the target with
        // the load action. Later targets don't initialize the alpha again.
        GetImplAs<TextureImageSiblingMtl>(GetAs<egl::ExternalImageSibling>(mState.source))
            ->onEmulatedAlphaInitialized();
    }

    return angle::Result::Continue;
}

angle::Result ImageMtl::onBindAsTarget(const gl::Context *context,
                                       TextureImageSiblingMtl **deferredInitOut)
{
    *deferredInitOut = nullptr;
    // The source of an image of a Metal texture is never orphaned, it lives as long as the image.
    if (mState.target != EGL_METAL_TEXTURE_ANGLE || !mState.source)
    {
        return angle::Result::Continue;
    }
    TextureImageSiblingMtl *externalImageSibling =
        GetImplAs<TextureImageSiblingMtl>(GetAs<egl::ExternalImageSibling>(mState.source));
    if (!externalImageSibling->emulatedAlphaNeedsInit())
    {
        return angle::Result::Continue;
    }
    if (context->isRobustResourceInitEnabled())
    {
        *deferredInitOut = externalImageSibling;
        return angle::Result::Continue;
    }
    return externalImageSibling->initializeEmulatedAlpha(context);
}

}  // namespace rx
