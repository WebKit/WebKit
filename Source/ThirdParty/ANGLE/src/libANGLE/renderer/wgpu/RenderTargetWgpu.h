//
// Copyright 2024 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// RenderTargetWgpu.h:
//    Defines the class interface for RenderTargetWgpu.
//

#ifndef LIBANGLE_RENDERER_WGPU_RENDERTARGETWGPU_H_
#define LIBANGLE_RENDERER_WGPU_RENDERTARGETWGPU_H_

#include <stdint.h>
#include <webgpu/webgpu.h>

#include "libANGLE/FramebufferAttachment.h"
#include "libANGLE/angletypes.h"
#include "libANGLE/renderer/wgpu/wgpu_helpers.h"
#include "libANGLE/renderer/wgpu/wgpu_utils.h"

namespace rx
{
class RenderTargetWgpu final : public FramebufferAttachmentRenderTarget
{
  public:
    RenderTargetWgpu();
    ~RenderTargetWgpu() override;

    // Used in std::vector initialization.
    RenderTargetWgpu(RenderTargetWgpu &&other);

    void set(webgpu::ImageHelper *image,
             const webgpu::TextureViewHandle &texture,
             const webgpu::LevelIndex level,
             uint32_t layer,
             WGPUTextureFormat format);
    void reset();

    angle::Result flushImageStagedUpdates(ContextWgpu *contextWgpu);
    // Records the updates staged for the render target before a render pass that draws into it,
    // except that clears of the render target that the render pass can do with its load operations
    // are removed and the last one is returned in `loadOpClearOut`.
    angle::Result flushImageStagedUpdatesForRenderPass(
        ContextWgpu *contextWgpu,
        bool renderPassHasDepth,
        bool renderPassHasStencil,
        std::optional<webgpu::ClearUpdate> *loadOpClearOut);
    // Removes the updates staged for the render target that a clear of all of it overwrites. Of a
    // depth/stencil image, the clear is of the aspects in `clearDepth` and `clearStencil`.
    void removeImageStagedUpdatesSupersededByClear(bool clearDepth, bool clearStencil);
    // Whether updates are staged for the level of the render target.
    bool hasImageStagedUpdates() const;

    // The single-sampled render target that the multisampled color buffer of a default framebuffer
    // is resolved into, to be presented or read. Null for other render targets.
    void setResolveTarget(RenderTargetWgpu *resolveTarget) { mResolveTarget = resolveTarget; }
    RenderTargetWgpu *getResolveTarget() const { return mResolveTarget; }
    // Records the updates staged for the render target, and resolves it into its resolve target,
    // whose staged updates the resolve overwrites.
    angle::Result resolve(ContextWgpu *contextWgpu);

    webgpu::TextureViewHandle getTextureView() { return mTextureView; }
    webgpu::ImageHelper *getImage() { return mImage; }
    webgpu::LevelIndex getLevelIndex() const { return mLevelIndex; }
    uint32_t getLayer() const { return mLayerIndex; }
    gl::LevelIndex getGlLevel() const { return mImage->toGlLevel(mLevelIndex); }

  private:
    webgpu::ImageHelper *mImage = nullptr;
    // TODO(liza): move TextureView into ImageHelper.
    webgpu::TextureViewHandle mTextureView;
    webgpu::LevelIndex mLevelIndex{0};
    uint32_t mLayerIndex             = 0;
    WGPUTextureFormat mFormat        = WGPUTextureFormat_Undefined;
    RenderTargetWgpu *mResolveTarget = nullptr;
};
}  // namespace rx

#endif  // LIBANGLE_RENDERER_WGPU_RENDERTARGETWGPU_H_
