//
// Copyright 2021 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// ImageMtl.h:
//    Defines the class interface for ImageMtl, implementing ImageImpl.
//

#ifndef LIBANGLE_RENDERER_METAL_IMAGEMTL_H
#define LIBANGLE_RENDERER_METAL_IMAGEMTL_H

#include <array>

#include "libANGLE/renderer/ImageImpl.h"
#include "libANGLE/renderer/metal/mtl_resources.h"

namespace rx
{

class DisplayMtl;

class TextureImageSiblingMtl : public ExternalImageSiblingImpl
{
  public:
    TextureImageSiblingMtl(EGLClientBuffer buffer, const egl::AttributeMap &attribs);
    ~TextureImageSiblingMtl() override;

    static egl::Error ValidateClientBuffer(const DisplayMtl *display,
                                           EGLClientBuffer buffer,
                                           const egl::AttributeMap &attribs);

    egl::Error initialize(const egl::Display *display) override;
    void onDestroy(const egl::ThreadSafeDisplay *display) override;

    // ExternalImageSiblingImpl interface
    gl::Format getFormat() const override;
    bool isRenderable(const gl::Context *context) const override;
    bool isTexturable(const gl::Context *context) const override;
    gl::Extents getSize() const override;
    size_t getSamples() const override;

    // False also for a YUV source (isYUVSource()): ANGLE requires TEXTURE_EXTERNAL_OES targets for
    // images whose isYUV() is true, and the Metal backend has no external textures. A YUV source
    // is a TEXTURE_2D copy source, as the texture image of a YUV pbuffer is.
    bool isYUV() const override;
    bool hasProtectedContent() const override;

    // True for an image of format GL_G8_B8R8_2PLANE_420_UNORM_ANGLE: the luma plane of an NV12
    // IOSurface (getTexture()), with the chroma plane, the YCbCr->RGB matrix and the
    // EGL_IOSURFACE_ORIENTATION_ANGLE bits of the image. Such an image is only the source of
    // glCopyTextureCHROMIUM and glCopySubTextureCHROMIUM, as YUV pbuffers are
    // (IOSurfaceSurfaceMtl).
    bool isYUVSource() const { return mIsYUVSource; }
    const mtl::TextureRef &getChromaTexture() const { return mChromaTexture; }
    const std::array<float, 12> &getYUVToRGBMatrix() const { return mYUVToRGBMatrix; }
    EGLint getYUVOrientation() const { return mYUVOrientation; }

    const mtl::TextureRef &getTexture() const { return mNativeTexture; }
    const mtl::Format &getFormatMtl() const { return mFormat; }
    // The format in which the targets of the image store it (ImageMtl::getFormatMtl()).
    const mtl::Format &getTargetFormatMtl() const { return mTargetFormat; }

    // MayNeedInit while emulatedAlphaNeedsInit(): an EGLImage target bound with robust resource
    // initialization initializes the alpha at its first use (see ImageMtl::onBindAsTarget()).
    gl::InitState getInitState() const override;

    // True while the Metal texture has an alpha channel that the image's format doesn't have, such
    // as an RGB image of an RGBA texture, and the alpha is not initialized to 1 yet. The alpha is
    // part of the image, which all of its targets share, so it is initialized once, at the first
    // use of the image through GL, as eglCreateImage has no context.
    bool emulatedAlphaNeedsInit() const { return mEmulatedAlphaNeedsInit; }
    // Initializes the emulated alpha channel to 1 and keeps the other channels, which are the
    // contents of the Metal texture.
    angle::Result initializeEmulatedAlpha(const gl::Context *context);
    // Called when the emulated alpha channel is initialized by other means, such as a clear of all
    // of a target with the load action, or the initialization of all channels of a target.
    void onEmulatedAlphaInitialized() { mEmulatedAlphaNeedsInit = false; }

  private:
    angle::Result initImpl(DisplayMtl *display);
    angle::Result initYUVSource(DisplayMtl *display);

    EGLClientBuffer mBuffer;
    egl::AttributeMap mAttribs;
    gl::Format mGLFormat;
    mtl::Format mFormat;
    mtl::Format mTargetFormat;

    bool mRenderable             = false;
    bool mTextureable            = false;
    bool mEmulatedAlphaNeedsInit = false;

    mtl::TextureRef mNativeTexture;

    bool mIsYUVSource = false;
    mtl::TextureRef mChromaTexture;
    std::array<float, 12> mYUVToRGBMatrix{};
    EGLint mYUVOrientation = 0;
};

class ImageMtl : public ImageImpl
{
  public:
    ImageMtl(const egl::ImageState &state, const gl::Context *context);
    ~ImageMtl() override;
    void onDestroy(const egl::ThreadSafeDisplay *display) override;

    egl::Error initialize(const egl::Display *display) override;

    angle::Result orphan(const gl::Context *context, egl::ImageSibling *sibling) override;

    // Called when the image is bound to a texture or a renderbuffer. If the image's Metal texture
    // has an emulated alpha channel that is not initialized yet, sets *deferredInitOut to the
    // source of the image with robust resource initialization: the target's init state is then
    // MayNeedInit, and the target initializes the alpha at its first use, which a clear of all of
    // the target does without a pass of its own. Without robust resource initialization nothing
    // initializes the target later, so the alpha is initialized now. Otherwise sets
    // *deferredInitOut to nullptr.
    angle::Result onBindAsTarget(const gl::Context *context,
                                 TextureImageSiblingMtl **deferredInitOut);

    const mtl::TextureRef &getTexture() const { return mNativeTexture; }
    // The format in which the targets store the image. It can differ from the format that the GL
    // format of the image gives, such as B8G8R8X8_UNORM for a GL_RGB8 image of a BGRA texture.
    const mtl::Format &getFormatMtl() const { return mFormat; }
    gl::TextureType getImageTextureType() const { return mImageTextureType; }
    // The source of the image if it is a YUV source (TextureImageSiblingMtl::isYUVSource()),
    // otherwise nullptr.
    const TextureImageSiblingMtl *getYUVSource() const;

  private:
    gl::TextureType mImageTextureType;

    mtl::TextureRef mNativeTexture;
    mtl::Format mFormat;
};
}  // namespace rx

#endif /* LIBANGLE_RENDERER_METAL_IMAGEMTL_H */
