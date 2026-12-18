//
// Copyright 2021 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// DisplayVkLinux.h:
//    Defines the class interface for DisplayVkLinux, which is the base of DisplayVkSimple,
//    DisplayVkHeadless, DisplayVkXcb and DisplayVkWayland.  This base class implements the
//    common functionality of handling Linux dma-bufs.
//

#ifndef LIBANGLE_RENDERER_VULKAN_DISPLAY_DISPLAYVKLINUX_H_
#define LIBANGLE_RENDERER_VULKAN_DISPLAY_DISPLAYVKLINUX_H_

#include "common/SimpleMutex.h"
#include "libANGLE/renderer/vulkan/DisplayVk.h"

namespace rx
{
// DRM formats supported by the Vulkan device, lazily queried on first use.  DisplayVkLinux reaches
// this from eglQueryDmaBufFormatsEXT() and eglQueryDmaBufModifiersEXT() on any thread without the
// display lock, so the formats are only accessible through these methods, which lock mMutex.
class DrmFormatCacheVk final : angle::NonCopyable
{
  public:
    DrmFormatCacheVk()  = default;
    ~DrmFormatCacheVk() = default;

    // Returns whether |format| is one of the formats.
    bool contains(const vk::Renderer *renderer, EGLint format);
    // Returns the number of formats in |numFormats|, and copies as many of them as fit to
    // |formats|.
    void query(const vk::Renderer *renderer, angle::Span<EGLint> formats, EGLint *numFormats);
    // Drops the formats, so that they are queried again on next use.
    void reset();

  private:
    // Queries the formats from |renderer|, unless they are already cached.  mMutex must be held.
    void ensureInitialized(const vk::Renderer *renderer);

    angle::SimpleMutex mMutex;
    std::unordered_set<EGLint> mFormats;
    bool mInitialized = false;
};

class DisplayVkLinux : public DisplayVk
{
  public:
    DisplayVkLinux(const egl::DisplayState &state);

    void terminate() override;

    DeviceImpl *createDevice() override;

    ExternalImageSiblingImpl *createExternalImageSibling(const gl::Context *context,
                                                         EGLenum target,
                                                         EGLClientBuffer buffer,
                                                         const egl::AttributeMap &attribs) override;
    bool supportsDmaBufFormat(EGLint format) override;
    egl::Error queryDmaBufFormats(angle::Span<EGLint> formats, EGLint *numFormats) override;
    egl::Error queryDmaBufModifiers(EGLint format,
                                    EGLint maxModifiers,
                                    EGLuint64KHR *modifiers,
                                    EGLBoolean *externalOnly,
                                    EGLint *numModifiers) override;

  protected:
    void generateExtensions(egl::DisplayExtensions *outExtensions) const override;

  private:
    std::vector<VkDrmFormatModifierPropertiesEXT> getDrmModifiers(const DisplayVk *displayVk,
                                                                  VkFormat vkFormat);

    DrmFormatCacheVk mDrmFormats;
};

}  // namespace rx

#endif  // LIBANGLE_RENDERER_VULKAN_DISPLAY_DISPLAYVKLINUX_H_
