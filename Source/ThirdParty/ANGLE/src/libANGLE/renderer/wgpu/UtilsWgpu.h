// Copyright 2025 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// UtilsWgpu.h:
//   Defines the UtilsWgpu class, a helper class for image copies with a draw.

#ifndef LIBANGLE_RENDERER_WGPU_UTILSWGPU_H_
#define LIBANGLE_RENDERER_WGPU_UTILSWGPU_H_

#include <map>
#include <tuple>

#include "libANGLE/Constants.h"
#include "libANGLE/renderer/Format.h"
#include "libANGLE/renderer/FormatID_autogen.h"
#include "libANGLE/renderer/RenderTargetCache.h"
#include "libANGLE/renderer/wgpu/wgpu_utils.h"

namespace rx
{
class ContextWgpu;
class RenderTargetWgpu;
namespace webgpu
{

class ImageHelper;

enum class WgpuPipelineOp : uint8_t
{
    ImageCopy,
    ColorBlit,
    DepthBlit,
    StencilBlit,
};

struct CopyVertex
{
    float position[2];
    float texCoord[2];
};

// The vertices of a blit carry the mapping from destination pixels to source texels, which the
// fragment shader applies to its position, so that the source coordinate of each pixel center is
// not interpolated. The source coordinate of the center of destination texel dstOrigin + m is
// texOffset + m * texScale. The source texel is computed with the exact integer mapping in
// |nearest| where it has one, see UtilsWgpu::BlitAxis.
struct BlitVertex
{
    float position[2];
    float texScale[2];
    float texOffset[2];
    // (q0.x, q0.y, a.x, a.y), (r0.x, r0.y, b.x, b.y), (d.x, d.y, srcBase.x, srcBase.y),
    // (srcSign.x, srcSign.y, dstOrigin.x, dstOrigin.y), where dstOrigin is dstBegin. r0, b and d
    // are unsigned.
    int32_t nearest[4][4];
};

struct CopyKey
{
    GLenum srcComponentType;
    angle::FormatID dstActualFormatID;
    WgpuPipelineOp op;
    bool dstIntentedFormatHasAlphaBits;
    bool premultiplyAlpha;
    bool unmultiplyAlpha;
    bool srcFlipY;
    bool dstFlipY;

    bool operator<(const CopyKey &other) const
    {
        return std::tie(op, srcComponentType, dstActualFormatID, dstIntentedFormatHasAlphaBits,
                        premultiplyAlpha, unmultiplyAlpha, srcFlipY, dstFlipY) <
               std::tie(other.op, other.srcComponentType, other.dstActualFormatID,
                        other.dstIntentedFormatHasAlphaBits, other.premultiplyAlpha,
                        other.unmultiplyAlpha, other.srcFlipY, other.dstFlipY);
    }
};

struct ClearPipelineKey
{
    std::vector<angle::FormatID> actualColorFormats;
    std::vector<bool> intendedColorFormatHasAlphaBits;
    std::optional<angle::FormatID> depthStencilFormat;
    std::vector<WGPUColorWriteMask> colorMasks;
    bool clearDepth   = false;
    bool clearStencil = false;
    std::optional<uint32_t> stencilWriteMask;
    uint32_t sampleCount = 1;

    bool operator<(const ClearPipelineKey &other) const
    {
        return std::tie(actualColorFormats, intendedColorFormatHasAlphaBits, depthStencilFormat,
                        colorMasks, clearDepth, clearStencil, stencilWriteMask, sampleCount) <
               std::tie(other.actualColorFormats, other.intendedColorFormatHasAlphaBits,
                        other.depthStencilFormat, other.colorMasks, other.clearDepth,
                        other.clearStencil, other.stencilWriteMask, other.sampleCount);
    }
};

struct BlitKey
{
    WgpuPipelineOp op;
    GLenum srcComponentType;
    // Whether the source format can't be sampled with a filtering sampler, so that the shader
    // filters.
    bool srcUnfilterable;
    angle::FormatID dstActualFormatID;
    uint32_t srcSamples;
    bool srcIntendedFormatHasAlphaBits;
    bool dstIntentedFormatHasAlphaBits;
    GLenum filter;
    // For stencil blits, the stencil bit that the pipeline writes, or 0xFF for the pipeline that
    // sets the stencil to 0.
    uint8_t stencilWriteMask;

    bool operator<(const BlitKey &other) const
    {
        return std::tie(op, srcComponentType, srcUnfilterable, dstActualFormatID, srcSamples,
                        srcIntendedFormatHasAlphaBits, dstIntentedFormatHasAlphaBits, filter,
                        stencilWriteMask) <
               std::tie(other.op, other.srcComponentType, other.srcUnfilterable,
                        other.dstActualFormatID, other.srcSamples,
                        other.srcIntendedFormatHasAlphaBits, other.dstIntentedFormatHasAlphaBits,
                        other.filter, other.stencilWriteMask);
    }
};

struct CachedPipeline
{
    webgpu::RenderPipelineHandle pipeline;
    webgpu::BindGroupLayoutHandle bindGroupLayout;
};

using CopyPipelineCache  = std::map<CopyKey, CachedPipeline>;
using BlitPipelineCache  = std::map<BlitKey, CachedPipeline>;
using ClearPipelineCache = std::map<ClearPipelineKey, CachedPipeline>;

class UtilsWgpu : angle::NonCopyable
{
  public:
    struct ClearParams
    {
        // `clearArea` should be already flipped if the `colorTargets` require a flipped y.
        gl::Rectangle clearArea;
        gl::BlendStateExt::ColorMaskStorage::Type colorMasks;
        gl::DrawBufferMask clearColorBuffers;
        std::optional<gl::ColorF> clearColorValue;
        std::optional<float> clearDepthValue;
        std::optional<uint32_t> clearStencilValue;
        std::optional<uint32_t> stencilWriteMask;
        const RenderTargetCache<RenderTargetWgpu>::RenderTargetArray *colorTargets;
        RenderTargetWgpu *depthStencilTarget;
    };

    // One axis of a blit, in texels of the source and destination subresources, with row 0 first.
    struct BlitAxis
    {
        // The destination texels that the blit writes, [dstBegin, dstEnd): those whose sample
        // point is inside the read framebuffer, inside the scissor. It isn't empty.
        int dstBegin = 0;
        int dstEnd   = 0;
        // The source texel of destination texel dstBegin + m. If d isn't 0, it is computed exactly
        // in integers as srcBase + srcSign * (q0 + m * a + floor((r0 + m * b) / d)), with
        // 0 <= r0, b < d and m < 2^16. If d is 0, it is the texel that contains the source
        // coordinate of the center of the destination texel, texOffset + m * texScale, in texels,
        // which GL_LINEAR also samples.
        int32_t srcBase  = 0;
        int32_t srcSign  = 1;
        int32_t q0       = 0;
        int32_t a        = 0;
        uint32_t r0      = 0;
        uint32_t b       = 0;
        uint32_t d       = 0;
        double texOffset = 0;
        double texScale  = 0;
    };

    struct BlitGeometry
    {
        BlitAxis x;
        BlitAxis y;

        // The destination texels that the blit writes.
        gl::Rectangle dstScissor() const
        {
            return gl::Rectangle(x.dstBegin, y.dstBegin, x.dstEnd - x.dstBegin,
                                 y.dstEnd - y.dstBegin);
        }
    };

    struct BlitParams
    {
        BlitGeometry geometry;
        // The size of the destination subresource.
        WGPUExtent3D dstSize = WGPU_EXTENT_3D_INIT;
        GLenum filter        = GL_NEAREST;
    };

    UtilsWgpu();
    ~UtilsWgpu();

    angle::Result copyImage(ContextWgpu *context,
                            webgpu::TextureViewHandle src,
                            webgpu::TextureViewHandle dst,
                            const gl::Rectangle &sourceArea,
                            const gl::Offset &destOffset,
                            const WGPUExtent3D &srcSize,
                            const WGPUExtent3D &dstSize,
                            bool premultiplyAlpha,
                            bool unmultiplyAlpha,
                            bool srcFlipY,
                            bool dstFlipY,
                            const angle::Format &srcFormat,
                            angle::FormatID dstIntendedFormatID,
                            angle::FormatID dstActualFormatID,
                            const gl::Rectangle *scissor);

    // Blits a color image by sampling it in a draw. The draw converts between the formats.
    angle::Result blitColor(ContextWgpu *context,
                            const BlitParams &params,
                            const webgpu::TextureViewHandle &src,
                            uint32_t srcSamples,
                            angle::FormatID srcIntendedFormatID,
                            angle::FormatID srcActualFormatID,
                            const webgpu::TextureViewHandle &dst,
                            angle::FormatID dstIntendedFormatID,
                            angle::FormatID dstActualFormatID);

    // Blits depth, stencil or both by sampling them in draws. A null source view means that the
    // aspect is not blitted. dst is a view of all the aspects of the destination. A multisampled
    // source resolves to its first sample.
    angle::Result blitDepthStencil(ContextWgpu *context,
                                   const BlitParams &params,
                                   const webgpu::TextureViewHandle &srcDepth,
                                   const webgpu::TextureViewHandle &srcStencil,
                                   uint32_t srcSamples,
                                   const webgpu::TextureViewHandle &dst,
                                   angle::FormatID dstActualFormatID);

    // Resolves the multisampled view src into the single-sampled view dst, of the same size and
    // format, at the end of a render pass.
    angle::Result resolveColor(ContextWgpu *context,
                               const webgpu::TextureViewHandle &src,
                               const webgpu::TextureViewHandle &dst);

    angle::Result clear(ContextWgpu *context, ClearParams params);

  private:
    webgpu::ShaderModuleHandle getCopyShaderModule(ContextWgpu *context, const CopyKey &key);
    webgpu::ShaderModuleHandle getBlitShaderModule(ContextWgpu *context, const BlitKey &key);
    webgpu::ShaderModuleHandle getClearShaderModule(ContextWgpu *context,
                                                    const ClearPipelineKey &key);
    webgpu::ShaderModuleHandle getShaderModule(ContextWgpu *context, const std::string &shader);

    angle::Result getCopyPipeline(ContextWgpu *context,
                                  GLenum srcComponentType,
                                  angle::FormatID dstFormatID,
                                  const webgpu::ShaderModuleHandle &shader,
                                  CachedPipeline *cachedPipelineOut);

    angle::Result getBlitPipeline(ContextWgpu *context,
                                  const BlitKey &key,
                                  const CachedPipeline **cachedPipelineOut);

    angle::Result getClearPipeline(ContextWgpu *context,
                                   const ClearPipelineKey &key,
                                   const CachedPipeline **cachedPipelineOut);

    // A dstFormatID of NONE means no color target. The vertices are CopyVertex, or BlitVertex with
    // blitVertexLayout.
    angle::Result createPipeline(ContextWgpu *context,
                                 angle::FormatID dstFormatID,
                                 const WGPUDepthStencilState *depthStencilState,
                                 const webgpu::ShaderModuleHandle &shader,
                                 webgpu::BindGroupLayoutHandle bindGroupLayout,
                                 bool blitVertexLayout,
                                 CachedPipeline *cachedPipelineOut);

    // This method is intended for copying and blitting operations that use a simple quad
    // and potentially take source textures/samplers as input.
    angle::Result drawQuad(ContextWgpu *context,
                           WgpuPipelineOp op,
                           webgpu::TextureViewHandle dst,
                           const WGPUExtent3D &dstSize,
                           const CachedPipeline *cachedPipeline,
                           const webgpu::BindGroupHandle &bindGroup,
                           const gl::Rectangle &destArea,
                           const gl::Rectangle &sourceArea,
                           const WGPUExtent3D &srcSize,
                           bool srcFlipY,
                           bool dstFlipY,
                           bool srcTextureCoordsNormalized,
                           const gl::Rectangle *scissor,
                           uint32_t stencilReference);

    // Starts a render pass with the given attachments and sets the vertex buffer, viewport and
    // scissor for a blit draw of the destination texels that the blit writes.
    angle::Result startBlitRenderPass(ContextWgpu *context,
                                      const BlitParams &params,
                                      const webgpu::PackedRenderPassDescriptor &renderPassDesc);

    CopyPipelineCache mCopyPipelineCache;
    BlitPipelineCache mBlitPipelineCache;
    ClearPipelineCache mClearPipelineCache;
};

}  // namespace webgpu
}  // namespace rx

#endif  // LIBANGLE_RENDERER_WGPU_UTILSWGPU_H_
