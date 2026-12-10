//
// Copyright 2024 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// RenderTargetWgpu.cpp:
//    Implements the class methods for RenderTargetWgpu.
//

#include "libANGLE/renderer/wgpu/RenderTargetWgpu.h"

#include "libANGLE/renderer/wgpu/ContextWgpu.h"

namespace rx
{
RenderTargetWgpu::RenderTargetWgpu() {}

RenderTargetWgpu::~RenderTargetWgpu()
{
    reset();
}

RenderTargetWgpu::RenderTargetWgpu(RenderTargetWgpu &&other)
    : mImage(other.mImage),
      mTextureView(std::move(other.mTextureView)),
      mLevelIndex(other.mLevelIndex),
      mLayerIndex(other.mLayerIndex),
      mFormat(other.mFormat),
      mResolveTarget(other.mResolveTarget)
{}

void RenderTargetWgpu::set(webgpu::ImageHelper *image,
                           const webgpu::TextureViewHandle &texture,
                           const webgpu::LevelIndex level,
                           uint32_t layer,
                           WGPUTextureFormat format)
{
    mImage       = image;
    mTextureView = texture;
    mLevelIndex  = level;
    mLayerIndex  = layer;
    mFormat      = format;
}

void RenderTargetWgpu::reset()
{
    mTextureView   = nullptr;
    mLevelIndex    = webgpu::LevelIndex(0);
    mLayerIndex    = 0;
    mFormat        = WGPUTextureFormat_Undefined;
    mResolveTarget = nullptr;
}

angle::Result RenderTargetWgpu::flushImageStagedUpdates(ContextWgpu *contextWgpu)
{
    gl::LevelIndex targetLevel = mImage->toGlLevel(mLevelIndex);
    ANGLE_TRY(mImage->flushSingleLevelUpdates(contextWgpu, targetLevel));
    return angle::Result::Continue;
}

angle::Result RenderTargetWgpu::flushImageStagedUpdatesForRenderPass(
    ContextWgpu *contextWgpu,
    bool renderPassHasDepth,
    bool renderPassHasStencil,
    std::optional<webgpu::ClearUpdate> *loadOpClearOut)
{
    return mImage->flushSingleSubresourceStagedUpdates(contextWgpu, getGlLevel(), mLayerIndex,
                                                       renderPassHasDepth, renderPassHasStencil,
                                                       loadOpClearOut);
}

void RenderTargetWgpu::removeImageStagedUpdatesSupersededByClear(bool clearDepth, bool clearStencil)
{
    mImage->removeStagedUpdatesSupersededByClearOfLayer(getGlLevel(), mLayerIndex, clearDepth,
                                                        clearStencil);
}

bool RenderTargetWgpu::hasImageStagedUpdates() const
{
    return mImage->hasStagedUpdatesInLevel(getGlLevel());
}

angle::Result RenderTargetWgpu::resolve(ContextWgpu *contextWgpu)
{
    ASSERT(mResolveTarget != nullptr);
    ANGLE_TRY(flushImageStagedUpdates(contextWgpu));
    mResolveTarget->removeImageStagedUpdatesSupersededByClear(false, false);
    return contextWgpu->getUtils()->resolveColor(contextWgpu, mTextureView,
                                                 mResolveTarget->getTextureView());
}
}  // namespace rx
