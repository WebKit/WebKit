//
// Copyright 2020 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//

#ifndef LIBANGLE_RENDERER_METAL_IOSURFACESURFACEMTL_H_
#define LIBANGLE_RENDERER_METAL_IOSURFACESURFACEMTL_H_

#include <IOSurface/IOSurfaceRef.h>
#include <array>
#include "libANGLE/renderer/SurfaceImpl.h"
#include "libANGLE/renderer/metal/DisplayMtl.h"
#include "libANGLE/renderer/metal/SurfaceMtl.h"

namespace metal
{
class AttributeMap;
}  // namespace metal

namespace rx
{

class DisplayMTL;

// Offscreen created from IOSurface
class IOSurfaceSurfaceMtl : public OffscreenSurfaceMtl
{
  public:
    IOSurfaceSurfaceMtl(DisplayMtl *display,
                        const egl::SurfaceState &state,
                        EGLClientBuffer buffer,
                        const egl::AttributeMap &attribs);
    ~IOSurfaceSurfaceMtl() override;

    egl::Error bindTexImage(const gl::Context *context,
                            gl::Texture *texture,
                            EGLint buffer) override;
    egl::Error releaseTexImage(const gl::Context *context, EGLint buffer) override;

    angle::Result getAttachmentRenderTarget(const gl::Context *context,
                                            GLenum binding,
                                            const gl::ImageIndex &imageIndex,
                                            GLsizei samples,
                                            FramebufferAttachmentRenderTarget **rtOut) override;

    static bool ValidateAttributes(EGLClientBuffer buffer, const egl::AttributeMap &attribs);

    // True if the IOSurface has an 8-bit luma plane and an 8-bit CbCr plane of half the size,
    // rounded up, such as a '420v' or '420f' IOSurface or one of their compressed variants. Both
    // YUV pbuffers and YUV EGLImages of Metal textures (TextureImageSiblingMtl) require it.
    static bool IsNV12IOSurface(IOSurfaceRef ioSurface);
    // Builds a row-major YCbCr->RGB matrix such that, for normalized samples,
    // rgb[i] = dot(matrix.row(i), float4(y, cb, cr, 1)), for the EGL_YUV_COLOR_SPACE_HINT_EXT and
    // EGL_SAMPLE_RANGE_HINT_EXT values.
    static std::array<float, 12> ComputeYCbCrToRGBMatrix(EGLint colorSpaceHint, EGLint rangeHint);

    // Multiplanar YUV (NV12) support for GL_CHROMIUM_copy_texture.  When true, getColorTexture()
    // returns the luma (R8) plane and getChromaTexture() the chroma (RG8) plane.
    bool isYUV() const override { return mIsYUV; }
    const mtl::TextureRef &getChromaTexture() const { return mChromaTexture; }
    // Row-major YCbCr->RGB matrix: rgb[i] = dot(matrix[i], float4(y, cb, cr, 1)).
    const std::array<float, 12> &getYUVToRGBMatrix() const { return mYUVToRGBMatrix; }
    // EGL_IOSURFACE_ORIENTATION_ANGLE bits describing how the YUV planes map to the pbuffer.
    EGLint getYUVOrientation() const { return mYUVOrientation; }

  protected:
    angle::Result ensureTexturesSizeCorrect(const gl::Context *context) override;

  private:
    angle::Result ensureColorTextureCreated(const gl::Context *context);

    IOSurfaceRef mIOSurface;
    NSUInteger mIOSurfacePlane;
    int mIOSurfaceFormatIdx;

    bool mIsYUV = false;
    mtl::Format mChromaFormat;
    mtl::TextureRef mChromaTexture;
    std::array<float, 12> mYUVToRGBMatrix{};
    EGLint mYUVOrientation = 0;
};

}  // namespace rx

#endif  // LIBANGLE_RENDERER_METAL_IOSURFACESURFACEMTL_H_
