/*
 * Copyright (C) 2024 Apple, Inc. All rights reserved.
 * Copyright (C) 2026 Igalia, S.L. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "XRWebGLBinding.h"

#if ENABLE(WEBXR_LAYERS)

#include "ExceptionOr.h"
#include "WebGL2RenderingContext.h"
#include "WebGLOpaqueTexture.h"
#include "WebGLRenderingContext.h"
#include "WebGLRenderingContextBase.h"
#include "WebXRReferenceSpace.h"
#include "WebXRSession.h"
#include "WebXRView.h"
#include "WebXRViewport.h"
#include "XRCubeLayer.h"
#include "XRCubeLayerInit.h"
#include "XRCylinderLayer.h"
#include "XRCylinderLayerInit.h"
#include "XREquirectLayer.h"
#include "XREquirectLayerInit.h"
#include "XRLayerLayout.h"
#include "XRProjectionLayer.h"
#include "XRProjectionLayerInit.h"
#include "XRQuadLayer.h"
#include "XRQuadLayerInit.h"
#include "XRWebGLCubeLayerBacking.h"
#include "XRWebGLCylinderLayerBacking.h"
#include "XRWebGLEquirectLayerBacking.h"
#include "XRWebGLProjectionLayerBacking.h"
#include "XRWebGLQuadLayerBacking.h"
#include "XRWebGLSubImage.h"
#include <wtf/Assertions.h>
#include <wtf/Ref.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

using GL = GraphicsContextGL;

WTF_MAKE_TZONE_ALLOCATED_IMPL(XRWebGLBinding);

ExceptionOr<Ref<XRWebGLBinding>> XRWebGLBinding::create(Ref<WebXRSession>&& session, WebXRWebGLRenderingContext&& context)
{
    if (session->ended())
        return Exception { ExceptionCode::InvalidStateError, "Cannot create an XRWebGLBinding with an XRSession that has ended."_s };

    return WTF::switchOn(WTF::move(context),
        [&](auto&& context) -> ExceptionOr<Ref<XRWebGLBinding>> {
            if (context->isContextLost())
                return Exception { ExceptionCode::InvalidStateError, "Cannot create an XRWebGLBinding with a lost WebGL context."_s };

            if (!isImmersive(session->mode()))
                return Exception { ExceptionCode::InvalidStateError, "Cannot create an XRWebGLBinding for non immersive sessions."_s };

            if (!context->isXRCompatible())
                return Exception { ExceptionCode::InvalidStateError, "Cannot create an XRWebGLBinding with a non XR compatible WebGL context."_s };

            return adoptRef(*new XRWebGLBinding(WTF::move(session), WTF::move(context)));
        }
    );
}

XRWebGLBinding::XRWebGLBinding(Ref<WebXRSession>&& session, WebXRWebGLRenderingContext&& context)
    : m_session(WTF::move(session))
    , m_context(WTF::switchOn(context,
        [](const Ref<WebGLRenderingContext>& gl) -> Variant<GCPersistent<WebGLRenderingContext>, GCPersistent<WebGL2RenderingContext>> { return GCPersistent { gl.get() }; },
        [](const Ref<WebGL2RenderingContext>& gl2) -> Variant<GCPersistent<WebGLRenderingContext>, GCPersistent<WebGL2RenderingContext>> { return GCPersistent { gl2.get() }; }))
{
}

// https://immersive-web.github.io/layers/#initialize-a-composition-layer
void XRWebGLBinding::initializeCompositionLayer(XRCompositionLayer& layer)
{
    layer.setBlendTextureSourceAlpha(true);
    layer.setOpacity(1.0);
}

// https://immersive-web.github.io/layers/#determine-the-layout-attribute
ExceptionOr<XRLayerLayout> XRWebGLBinding::determineLayout(XRTextureType textureType, XRLayerLayout layout)
{
    if (layout == XRLayerLayout::Mono)
        return layout;

    auto determineLayoutInternal = [&]() {
        if (layout == XRLayerLayout::Default) {
            if (m_session->views().size() == 1)
                return XRLayerLayout::Mono;
            if (textureType == XRTextureType::TextureArray)
                return layout;
        }
        if ((layout == XRLayerLayout::Default || layout == XRLayerLayout::Stereo) && textureType == XRTextureType::Texture)
            return XRLayerLayout::StereoLeftRight;
        return layout;
    };
    return WTF::switchOn(m_context,
        [&](const GCPersistent<WebGL2RenderingContext>&) -> ExceptionOr<XRLayerLayout> {
            return determineLayoutInternal();
        },
        [&](const GCPersistent<WebGLRenderingContext>&) -> ExceptionOr<XRLayerLayout> {
            if (textureType == XRTextureType::TextureArray)
                return Exception { ExceptionCode::TypeError };
            return determineLayoutInternal();
        },
        [](std::monostate) {
            ASSERT_NOT_REACHED();
            return XRLayerLayout::Mono;
        });
}

// https://immersive-web.github.io/layers/#list-of-color-formats-for-projection-layers
bool XRWebGLBinding::colorFormatIsSupportedForProjectionLayer(GCGLenum textureFormat) const
{
    Vector<GCGLenum> supportedFormats = { GL::RGBA, GL::RGB };
    return WTF::switchOn(m_context,
        [&](const GCPersistent<WebGL2RenderingContext>&) -> bool {
            const Vector<GCGLenum> supportedWebGL2Formats = { GL::RGBA8, GL::RGB8, GL::SRGB8, GL::SRGB8_ALPHA8 };
            return supportedFormats.contains(textureFormat) || supportedWebGL2Formats.contains(textureFormat);
        },
        [&](const GCPersistent<WebGLRenderingContext>& context) -> bool {
            const Vector<GCGLenum> additionalWebGLFormats = { GL::SRGB_EXT, GL::SRGB_ALPHA_EXT };
            return supportedFormats.contains(textureFormat) || (additionalWebGLFormats.contains(textureFormat) && context->extensionIsEnabled("EXT_sRGB"_s));
        },
        [](std::monostate) {
            ASSERT_NOT_REACHED();
            return false;
        });
}

// https://immersive-web.github.io/layers/#list-of-depth-formats-for-projection-layers
bool XRWebGLBinding::depthFormatIsSupportedForProjectionLayer(GCGLenum textureFormat) const
{
    Vector<GCGLenum> supportedFormats = { GL::DEPTH_COMPONENT, GL::DEPTH_STENCIL };
    return WTF::switchOn(m_context,
        [&](const GCPersistent<WebGL2RenderingContext>&) -> bool {
            const Vector<GCGLenum> supportedWebGL2Formats = { GL::DEPTH_COMPONENT24, GL::DEPTH24_STENCIL8 };
            return supportedFormats.contains(textureFormat) || supportedWebGL2Formats.contains(textureFormat);
        },
        [&](const GCPersistent<WebGLRenderingContext>& context) -> bool {
            return supportedFormats.contains(textureFormat) && context->extensionIsEnabled("WEBGL_depth_texture"_s);
        },
        [](std::monostate) {
            ASSERT_NOT_REACHED();
            return false;
        });
}

// https://immersive-web.github.io/layers/#list-of-color-formats-for-non-projection-layers
bool XRWebGLBinding::colorFormatIsSupportedForNonProjectionLayer(GCGLenum textureFormat) const
{
    // All the color formats valid for projection layers are also valid for non-projection layers per spec.
    if (colorFormatIsSupportedForProjectionLayer(textureFormat))
        return true;

    return WTF::switchOn(m_context,
        [&](const auto& context) -> bool {
            if (context->extensionIsEnabled("WEBGL_compressed_texture_etc"_s)) {
                const Vector<GCGLenum> etcFormats = { GL::COMPRESSED_RGB8_ETC2, GL::COMPRESSED_RGB8_PUNCHTHROUGH_ALPHA1_ETC2, GL::COMPRESSED_RGBA8_ETC2_EAC, GL::COMPRESSED_SRGB8_ETC2, GL::COMPRESSED_SRGB8_PUNCHTHROUGH_ALPHA1_ETC2, GL::COMPRESSED_SRGB8_ALPHA8_ETC2_EAC };
                if (etcFormats.contains(textureFormat))
                    return true;
            }
            if (context->extensionIsEnabled("WEBGL_compressed_texture_astc"_s)) {
                const Vector<GCGLenum> astcFormats = { GL::COMPRESSED_RGBA_ASTC_4x4_KHR, GL::COMPRESSED_RGBA_ASTC_5x4_KHR, GL::COMPRESSED_RGBA_ASTC_5x5_KHR, GL::COMPRESSED_RGBA_ASTC_6x5_KHR, GL::COMPRESSED_RGBA_ASTC_6x6_KHR, GL::COMPRESSED_RGBA_ASTC_8x5_KHR, GL::COMPRESSED_RGBA_ASTC_8x6_KHR, GL::COMPRESSED_RGBA_ASTC_8x8_KHR, GL::COMPRESSED_RGBA_ASTC_10x5_KHR, GL::COMPRESSED_RGBA_ASTC_10x6_KHR, GL::COMPRESSED_RGBA_ASTC_10x8_KHR, GL::COMPRESSED_RGBA_ASTC_10x10_KHR, GL::COMPRESSED_RGBA_ASTC_12x10_KHR, GL::COMPRESSED_RGBA_ASTC_12x12_KHR };
                const Vector<GCGLenum> astcSRGBFormats = { GL::COMPRESSED_SRGB8_ALPHA8_ASTC_4x4_KHR, GL::COMPRESSED_SRGB8_ALPHA8_ASTC_5x4_KHR, GL::COMPRESSED_SRGB8_ALPHA8_ASTC_5x5_KHR, GL::COMPRESSED_SRGB8_ALPHA8_ASTC_6x5_KHR, GL::COMPRESSED_SRGB8_ALPHA8_ASTC_6x6_KHR, GL::COMPRESSED_SRGB8_ALPHA8_ASTC_8x5_KHR, GL::COMPRESSED_SRGB8_ALPHA8_ASTC_8x6_KHR, GL::COMPRESSED_SRGB8_ALPHA8_ASTC_8x8_KHR, GL::COMPRESSED_SRGB8_ALPHA8_ASTC_10x5_KHR, GL::COMPRESSED_SRGB8_ALPHA8_ASTC_10x6_KHR, GL::COMPRESSED_SRGB8_ALPHA8_ASTC_10x8_KHR, GL::COMPRESSED_SRGB8_ALPHA8_ASTC_10x10_KHR, GL::COMPRESSED_SRGB8_ALPHA8_ASTC_12x10_KHR, GL::COMPRESSED_SRGB8_ALPHA8_ASTC_12x12_KHR };
                if (astcFormats.contains(textureFormat) || astcSRGBFormats.contains(textureFormat))
                    return true;
            }
            return false;
        },
        [](std::monostate) {
            ASSERT_NOT_REACHED();
            return false;
        });
}

// https://immersive-web.github.io/layers/#list-of-depth-formats-for-non-projection-layers
bool XRWebGLBinding::depthFormatIsSupportedForNonProjectionLayer(GCGLenum depthFormat) const
{
    return depthFormatIsSupportedForProjectionLayer(depthFormat);
}

ExceptionOr<Ref<XRProjectionLayer>> XRWebGLBinding::createProjectionLayer(ScriptExecutionContext& scriptExecutionContext, const XRProjectionLayerInit& init)
{
    if (m_session->ended())
        return Exception { ExceptionCode::InvalidStateError, "Cannot create an projection layer with an XRSession that has ended."_s };

    return WTF::switchOn(m_context,
        [&](const auto& baseContext) -> ExceptionOr<Ref<XRProjectionLayer>> {
            if (baseContext->isContextLost())
                return Exception { ExceptionCode::InvalidStateError, "Cannot create a projection layer with a lost WebGL context"_s };

            if (init.textureType == XRTextureType::TextureArray) {
                if (!baseContext->isWebGL2())
                    return Exception { ExceptionCode::InvalidStateError, "Texture array is only supported on WebGL2 contexts."_s };
            }

            // The following two checks are really part of the allocate textures algorithm, but we need to fail early for the projection layer case
            // as the allocation happens lazily when getViewSubImage() is called.
            if (!colorFormatIsSupportedForProjectionLayer(init.colorFormat))
                return Exception { ExceptionCode::NotSupportedError, "Unsupported texture format."_s };

            if (init.depthFormat && !depthFormatIsSupportedForProjectionLayer(init.depthFormat))
                return Exception { ExceptionCode::NotSupportedError, "Unsupported depth texture format."_s };

            auto createBackingResult = XRWebGLProjectionLayerBacking::create(m_session, *baseContext, init);
            if (createBackingResult.hasException())
                return createBackingResult.releaseException();
            Ref backing = createBackingResult.releaseReturnValue();

            Ref layer = XRProjectionLayer::create(scriptExecutionContext, m_session, WTF::move(backing), init);
            initializeCompositionLayer(layer.get());
            layer->setIsStatic(false);
            layer->setIgnoreDepthValues(!init.depthFormat);
            layer->setFixedFoveation(0);

            auto layoutResult = determineLayout(init.textureType, XRLayerLayout::Default);
            if (layoutResult.hasException())
                return layoutResult.releaseException();
            auto layout = layoutResult.releaseReturnValue();
            layer->setLayout(layout);
            layer->setNeedsRedraw(true);

            return layer;
        },
        [](std::monostate) {
            ASSERT_NOT_REACHED();
            return Exception { ExceptionCode::OperationError, "Could not get a WebGL rendering context."_s };
        }
    );
}

ExceptionOr<Vector<RefPtr<WebGLOpaqueTexture>>> XRWebGLBinding::allocateColorTexturesForLayer(XRCompositionLayer& layer)
{
    return WTF::switchOn(m_context,
        [&](const auto& baseContext) -> ExceptionOr<Vector<RefPtr<WebGLOpaqueTexture>>> {
            if (baseContext->isContextLost())
                return Exception { ExceptionCode::InvalidStateError, "Cannot create a layer with a lost WebGL context"_s };

            ASSERT(layer.layout() != XRLayerLayout::Default);

            // Layout / textureType differences (size, array length, texture target) are baked into the swapchain at construction time.
            Vector<RefPtr<WebGLOpaqueTexture>> textures;
            Ref backing = downcast<XRWebGLLayerBacking>(layer.backing());
            uint32_t textureCount = backing->requiresPerViewColorTextures() ? 2 : 1;
            for (uint32_t index = 0; index < textureCount; ++index) {
                RefPtr currentColorTexture = backing->currentColorTexture(index);
                if (!currentColorTexture)
                    return Exception { ExceptionCode::InvalidStateError, "Failed to get the current color texture."_s };
                textures.append(currentColorTexture);
            }
            return textures;
        },
        [](std::monostate) {
            ASSERT_NOT_REACHED();
            return Exception { ExceptionCode::OperationError, "Could not get a WebGL rendering context."_s };
        });
}

// https://immersive-web.github.io/layers/#allocate-depth-textures
ExceptionOr<Vector<RefPtr<WebGLOpaqueTexture>>> XRWebGLBinding::allocateDepthTexturesForLayer(XRCompositionLayer& layer, const XRLayerInit& init)
{
    return WTF::switchOn(m_context,
        [&](const auto& baseContext) -> ExceptionOr<Vector<RefPtr<WebGLOpaqueTexture>>> {
            if (baseContext->isContextLost())
                return Exception { ExceptionCode::InvalidStateError, "Cannot create depth textures with a lost WebGL context"_s };

            Vector<RefPtr<WebGLOpaqueTexture>> textures;
            if (!init.depthFormat || !*init.depthFormat)
                return textures;

            ASSERT(depthFormatIsSupportedForNonProjectionLayer(*init.depthFormat));
            ASSERT(layer.layout() != XRLayerLayout::Default);

            Ref backing = downcast<XRWebGLLayerBacking>(layer.backing());
            uint32_t textureCount = backing->requiresPerViewColorTextures() ? 2 : 1;
            for (uint32_t index = 0; index < textureCount; ++index) {
                RefPtr currentDepthTexture = backing->currentDepthTexture(index);
                if (!currentDepthTexture)
                    return Exception { ExceptionCode::InvalidStateError, "Failed to get the current depth texture."_s };
                textures.append(currentDepthTexture);
            }
            return textures;
        },
        [](std::monostate) {
            ASSERT_NOT_REACHED();
            return Exception { ExceptionCode::OperationError, "Could not get a WebGL rendering context."_s };
        });
}

// https://immersive-web.github.io/layers/#setting-the-space-on-a-layer
static ExceptionOr<void> checkCanSetSpace(const WebXRSpace& space, const WebXRSession& session)
{
    if (space.session() != &session)
        return Exception { ExceptionCode::InvalidAccessError, "The space's session does not match the layer's session."_s };

    return { };
}

ExceptionOr<void> XRWebGLBinding::validateCompositionLayerDimensions(const XRLayerInit& init, XRLayerLayout resolvedLayout) const
{
    if (!init.viewPixelWidth || !init.viewPixelHeight)
        return Exception { ExceptionCode::TypeError, "Layer dimensions must be greater than 0."_s };

    uint64_t maxTextureSize = WTF::switchOn(m_context,
        [](const auto& baseContext) -> uint64_t {
            RefPtr context = baseContext->graphicsContextGL();
            return context ? std::max(context->maxTextureSize(), 0) : 0;
        });
    uint64_t textureWidth = init.viewPixelWidth;
    uint64_t textureHeight = init.viewPixelHeight;
    if (resolvedLayout == XRLayerLayout::StereoLeftRight)
        textureWidth *= 2;
    else if (resolvedLayout == XRLayerLayout::StereoTopBottom)
        textureHeight *= 2;
    if (textureWidth > maxTextureSize || textureHeight > maxTextureSize)
        return Exception { ExceptionCode::TypeError, "Layer dimensions exceed the maximum texture size."_s };

    return { };
}

ExceptionOr<void> XRWebGLBinding::validateCompositionLayerInitParameters(const XRLayerInit& init) const
{
    if (init.layout == XRLayerLayout::Default)
        return Exception { ExceptionCode::TypeError, "Default layout is not supported for non projection layers."_s };

    // The following checks are really part of the allocate textures algorithm, but we prefer to early fail here
    // as the allocation happens lazily when getSubImage() is called.
    if (init.textureType == XRTextureType::TextureArray) {
        bool isWebGL2Context = WTF::switchOn(m_context,
            [](const GCPersistent<WebGL2RenderingContext>&) { return true; },
            [](const GCPersistent<WebGLRenderingContext>&) { return false; },
            [](std::monostate) {
                return false;
            });
        if (!isWebGL2Context)
            return Exception { ExceptionCode::TypeError, "Texture array is only supported on WebGL 2.0 contexts."_s };
    }

    if (init.mipLevels < 1)
        return Exception { ExceptionCode::InvalidStateError, "Mip levels lower than 1 are invalid."_s };
    if (init.mipLevels > 1) {
        auto isPowerOfTwo = [](uint32_t n) {
            return !(n & (n - 1));
        };
        if (!isPowerOfTwo(init.viewPixelWidth) || !isPowerOfTwo(init.viewPixelHeight))
            return Exception { ExceptionCode::InvalidStateError, "Mip levels greater than 1 are not supported for non power of 2 textures."_s };
    }

    if (!colorFormatIsSupportedForNonProjectionLayer(init.colorFormat))
        return Exception { ExceptionCode::NotSupportedError, "Unsupported texture format."_s };

    if (init.depthFormat && *init.depthFormat && !depthFormatIsSupportedForNonProjectionLayer(*init.depthFormat))
        return Exception { ExceptionCode::NotSupportedError, "Unsupported texture depth format."_s };

    return { };
}

ExceptionOr<Ref<XRQuadLayer>> XRWebGLBinding::createQuadLayer(ScriptExecutionContext& scriptExecutionContext, const XRQuadLayerInit& init)
{
    if (!m_session->supportsFeature(PlatformXR::SessionFeature::Layers))
        return Exception { ExceptionCode::NotSupportedError, "Layers are not supported by the session."_s };

    if (m_session->ended())
        return Exception { ExceptionCode::InvalidStateError, "Cannot create a quad layer with an XRSession that has ended."_s };

    return WTF::switchOn(m_context,
        [&](const auto& baseContext) -> ExceptionOr<Ref<XRQuadLayer>> {
            if (baseContext->isContextLost())
                return Exception { ExceptionCode::InvalidStateError, "Cannot create a quad layer with a lost WebGL context"_s };

            if (init.width <= 0 || init.height <= 0)
                return Exception { ExceptionCode::TypeError, "Quad layer width and height must be greater than 0."_s };

            auto validateInitResult = validateCompositionLayerInitParameters(init);
            if (validateInitResult.hasException())
                return validateInitResult.releaseException();

            auto layoutResult = determineLayout(init.textureType, init.layout);
            if (layoutResult.hasException())
                return layoutResult.releaseException();
            auto layout = layoutResult.releaseReturnValue();

            auto validateDimensionsResult = validateCompositionLayerDimensions(init, layout);
            if (validateDimensionsResult.hasException())
                return validateDimensionsResult.releaseException();

            auto createBackingResult = XRWebGLQuadLayerBacking::create(m_session, *baseContext, init);
            if (createBackingResult.hasException())
                return createBackingResult.releaseException();
            Ref backing = createBackingResult.releaseReturnValue();

            auto checkSpaceResult = checkCanSetSpace(protect(init.space), m_session);
            if (checkSpaceResult.hasException())
                return checkSpaceResult.releaseException();

            Ref layer = XRQuadLayer::create(scriptExecutionContext, m_session, WTF::move(backing), init);
            initializeCompositionLayer(layer.get());

            layer->setLayout(layout);
            layer->setNeedsRedraw(true);

            return layer;
        },
        [](std::monostate) {
            ASSERT_NOT_REACHED();
            return Exception { ExceptionCode::OperationError, "Could not get a WebGL rendering context."_s };
        });
}

// https://immersive-web.github.io/layers/#validate-the-state-of-the-xrwebglsubimage-creation-function
bool XRWebGLBinding::validateXRWebGLSubImageCreation(const XRCompositionLayer& layer, const WebXRFrame& frame) const
{
    if (&frame.session() != layer.session())
        return false;

    if (!frame.isActive())
        return false;

    if (!frame.isAnimationFrame())
        return false;

    if (&m_session.get() != layer.session())
        return false;

    if (layer.colorTextures().isEmpty())
        return false;

    if (layer.isStatic() && !layer.needsRedraw())
        return false;

    return true;
}

IntRect XRWebGLBinding::rectForView(const XRProjectionLayer& layer, const XRTextureType textureType, const WebXRView& view) const
{
    // For texture arrays each slice is textureWidth/arrayLength wide; the viewport covers one full slice.
    if (textureType == XRTextureType::TextureArray) {
        int perEyeWidth = static_cast<int>(layer.textureWidth()) / static_cast<int>(layer.textureArrayLength());
        return { 0, 0, static_cast<int>(perEyeWidth * view.requestedViewportScale()), static_cast<int>(layer.textureHeight() * view.requestedViewportScale()) };
    }

    // Otherwise the layer is side-by-side, so the viewports should be distributed across the texture width.
    int viewportWidth = layer.textureWidth() / m_session->views().size();
    int viewportOffset = viewportWidth * (view.eye() == XREye::Left ? 0 : 1);
    return { viewportOffset, 0, static_cast<int>(viewportWidth * view.requestedViewportScale()), static_cast<int>(layer.textureHeight() * view.requestedViewportScale()) };
}

ExceptionOr<Vector<RefPtr<WebGLOpaqueTexture>>> XRWebGLBinding::allocateColorTexturesForProjectionLayer(XRProjectionLayer& layer, XRTextureType textureType, GCGLenum textureFormat, double scaleFactor)
{
    return WTF::switchOn(m_context,
        [&](const auto& baseContext) -> ExceptionOr<Vector<RefPtr<WebGLOpaqueTexture>>> {
            if (baseContext->isContextLost())
                return Exception { ExceptionCode::InvalidStateError, "Cannot create a projection layer with a lost WebGL context"_s };

            Vector<RefPtr<WebGLOpaqueTexture>> textures;
            Ref backing = downcast<XRWebGLLayerBacking>(layer.backing());
            switch (layer.layout()) {
            case XRLayerLayout::Mono:
                return Exception { ExceptionCode::NotSupportedError, "Mono layout not implemented."_s };
            case XRLayerLayout::Default:
            case XRLayerLayout::Stereo:
                for (auto& view : m_session->views()) {
                    if (!view.active)
                        continue;
                    textures.append(backing->currentColorTexture());
                }
                break;
            case XRLayerLayout::StereoLeftRight:
                textures.append(backing->currentColorTexture());
                break;
            case XRLayerLayout::StereoTopBottom:
                return Exception { ExceptionCode::NotSupportedError, "Stereo top bottom not implemented."_s };
            };

            UNUSED_PARAM(textureType);
            UNUSED_PARAM(textureFormat);
            UNUSED_PARAM(scaleFactor);

            if (textures.isEmpty())
                return Exception { ExceptionCode::OperationError };
            return textures;
        },
        [](std::monostate) {
            ASSERT_NOT_REACHED();
            return Exception { ExceptionCode::OperationError, "Could not get a WebGL rendering context."_s };
        }
    );
}

ExceptionOr<Vector<RefPtr<WebGLOpaqueTexture>>> XRWebGLBinding::allocateDepthTexturesForProjectionLayer(XRProjectionLayer& layer, XRTextureType textureType, GCGLenum textureFormat, double scaleFactor)
{
    return WTF::switchOn(m_context,
        [&](const auto& baseContext) -> ExceptionOr<Vector<RefPtr<WebGLOpaqueTexture>>> {
            if (baseContext->isContextLost())
                return Exception { ExceptionCode::InvalidStateError, "Cannot create a projection layer with a lost WebGL context"_s };

            Vector<RefPtr<WebGLOpaqueTexture>> textures;
            if (!textureFormat)
                return textures;

            if (baseContext->isWebGL1() && !baseContext->extensionIsEnabled("WEBGL_depth_texture"_s))
                return textures;

            Ref depthBacking = downcast<XRWebGLLayerBacking>(layer.backing());
            switch (layer.layout()) {
            case XRLayerLayout::Mono:
                return Exception { ExceptionCode::NotSupportedError, "Mono layout not implemented."_s };
            case XRLayerLayout::Default:
            case XRLayerLayout::Stereo:
                for (auto& view : m_session->views()) {
                    if (!view.active)
                        continue;
                    textures.append(depthBacking->currentDepthTexture());
                }
                break;
            case XRLayerLayout::StereoLeftRight:
                textures.append(depthBacking->currentDepthTexture());
                break;
            case XRLayerLayout::StereoTopBottom:
                return Exception { ExceptionCode::NotSupportedError, "Stereo top bottom not implemented."_s };
            };

            UNUSED_PARAM(textureType);
            UNUSED_PARAM(textureFormat);
            UNUSED_PARAM(scaleFactor);

            if (textures.isEmpty())
                return Exception { ExceptionCode::OperationError };
            return textures;
        },
        [](std::monostate) {
            ASSERT_NOT_REACHED();
            return Exception { ExceptionCode::OperationError, "Could not get a WebGL rendering context."_s };
        }
    );
}

ExceptionOr<Ref<XREquirectLayer>> XRWebGLBinding::createEquirectLayer(ScriptExecutionContext& scriptExecutionContext, const XREquirectLayerInit& init)
{
    if (!m_session->supportsFeature(PlatformXR::SessionFeature::Layers))
        return Exception { ExceptionCode::NotSupportedError, "Layers are not supported by the session."_s };

    if (m_session->ended())
        return Exception { ExceptionCode::InvalidStateError, "Cannot create an equirect layer with an XRSession that has ended."_s };

    return WTF::switchOn(m_context,
        [&](const auto& baseContext) -> ExceptionOr<Ref<XREquirectLayer>> {
            if (baseContext->isContextLost())
                return Exception { ExceptionCode::InvalidStateError, "Cannot create an equirect layer with a lost WebGL context"_s };

            if (!protect(init.space)->isReferenceSpace())
                return Exception { ExceptionCode::TypeError, "The space is not a reference space."_s };

            if (downcast<WebXRReferenceSpace>(init.space).type() == XRReferenceSpaceType::Viewer)
                return Exception { ExceptionCode::TypeError, "Viewer space is not allowed for equirect layers."_s };

            auto validateInitResult = validateCompositionLayerInitParameters(init);
            if (validateInitResult.hasException())
                return validateInitResult.releaseException();

            auto layoutResult = determineLayout(init.textureType, init.layout);
            if (layoutResult.hasException())
                return layoutResult.releaseException();
            auto layout = layoutResult.releaseReturnValue();

            auto validateDimensionsResult = validateCompositionLayerDimensions(init, layout);
            if (validateDimensionsResult.hasException())
                return validateDimensionsResult.releaseException();

            auto createBackingResult = XRWebGLEquirectLayerBacking::create(m_session, *baseContext, init);
            if (createBackingResult.hasException())
                return createBackingResult.releaseException();
            Ref backing = createBackingResult.releaseReturnValue();

            auto checkSpaceResult = checkCanSetSpace(protect(init.space).get(), m_session);
            if (checkSpaceResult.hasException())
                return checkSpaceResult.releaseException();

            Ref layer = XREquirectLayer::create(scriptExecutionContext, m_session, WTF::move(backing), init);
            initializeCompositionLayer(layer.get());

            layer->setLayout(layout);
            layer->setNeedsRedraw(true);

            return layer;
        },
        [](std::monostate) {
            ASSERT_NOT_REACHED();
            return Exception { ExceptionCode::OperationError, "Could not get a WebGL rendering context."_s };
        }
    );
}

ExceptionOr<Ref<XRCylinderLayer>> XRWebGLBinding::createCylinderLayer(ScriptExecutionContext& scriptExecutionContext, const XRCylinderLayerInit& init)
{
    if (!m_session->supportsFeature(PlatformXR::SessionFeature::Layers))
        return Exception { ExceptionCode::NotSupportedError, "Layers are not supported by the session."_s };

    if (m_session->ended())
        return Exception { ExceptionCode::InvalidStateError, "Cannot create a cylinder layer with an XRSession that has ended."_s };

    return WTF::switchOn(m_context,
        [&](const auto& baseContext) -> ExceptionOr<Ref<XRCylinderLayer>> {
            if (baseContext->isContextLost())
                return Exception { ExceptionCode::InvalidStateError, "Cannot create a cylinder layer with a lost WebGL context"_s };

            if (!std::isfinite(init.radius) || !std::isfinite(init.aspectRatio) || !std::isfinite(init.centralAngle))
                return Exception { ExceptionCode::TypeError, "Cylinder layer parameters must be finite."_s };

            if (init.radius < 0)
                return Exception { ExceptionCode::TypeError, "Cylinder layer radius must be >= 0."_s };

            if (init.aspectRatio <= 0)
                return Exception { ExceptionCode::TypeError, "Cylinder layer radius must be greater than 0."_s };

            constexpr float twoPiFloat = static_cast<float>(std::numbers::pi * 2);
            if (init.centralAngle < 0 || init.centralAngle > twoPiFloat)
                return Exception { ExceptionCode::TypeError, "Cylinder layer central angle must be 0 < angle < 2*pi."_s };

            if (!protect(init.space)->isReferenceSpace())
                return Exception { ExceptionCode::TypeError, "The space is not a reference space."_s };

            if (downcast<WebXRReferenceSpace>(init.space).type() == XRReferenceSpaceType::Viewer)
                return Exception { ExceptionCode::TypeError, "Viewer space is not allowed for cylinder layers."_s };

            auto validateInitResult = validateCompositionLayerInitParameters(init);
            if (validateInitResult.hasException())
                return validateInitResult.releaseException();

            auto layoutResult = determineLayout(init.textureType, init.layout);
            if (layoutResult.hasException())
                return layoutResult.releaseException();
            auto layout = layoutResult.releaseReturnValue();

            auto validateDimensionsResult = validateCompositionLayerDimensions(init, layout);
            if (validateDimensionsResult.hasException())
                return validateDimensionsResult.releaseException();

            auto createBackingResult = XRWebGLCylinderLayerBacking::create(m_session, *baseContext, init);
            if (createBackingResult.hasException())
                return createBackingResult.releaseException();
            Ref backing = createBackingResult.releaseReturnValue();

            auto checkSpaceResult = checkCanSetSpace(protect(init.space).get(), m_session);
            if (checkSpaceResult.hasException())
                return checkSpaceResult.releaseException();

            Ref layer = XRCylinderLayer::create(scriptExecutionContext, m_session, WTF::move(backing), init);
            initializeCompositionLayer(layer.get());

            layer->setLayout(layout);
            layer->setNeedsRedraw(true);

            return layer;
        },
        [](std::monostate) {
            ASSERT_NOT_REACHED();
            return Exception { ExceptionCode::OperationError, "Could not get a WebGL rendering context."_s };
        }
    );
}

ExceptionOr<Ref<XRCubeLayer>> XRWebGLBinding::createCubeLayer(ScriptExecutionContext& scriptExecutionContext, const XRCubeLayerInit& init)
{
    if (!m_session->supportsFeature(PlatformXR::SessionFeature::Layers))
        return Exception { ExceptionCode::NotSupportedError, "Layers are not supported by the session."_s };

    if (m_session->ended())
        return Exception { ExceptionCode::InvalidStateError, "Cannot create a cube layer with an XRSession that has ended."_s };

    return WTF::switchOn(m_context,
        [&](const GCPersistent<WebGLRenderingContext>&) -> ExceptionOr<Ref<XRCubeLayer>> {
            return Exception { ExceptionCode::InvalidStateError, "Cube layers are only supported on WebGL2 contexts."_s };
        },
        [&](const GCPersistent<WebGL2RenderingContext>& baseContext) -> ExceptionOr<Ref<XRCubeLayer>> {
            if (baseContext->isContextLost())
                return Exception { ExceptionCode::InvalidStateError, "Cannot create a cube layer with a lost WebGL context"_s };

            if (!protect(init.space)->isReferenceSpace())
                return Exception { ExceptionCode::TypeError, "The space is not a reference space."_s };

            if (downcast<WebXRReferenceSpace>(init.space).type() == XRReferenceSpaceType::Viewer)
                return Exception { ExceptionCode::TypeError, "Viewer space is not allowed for cube layers."_s };

            if (init.layout == XRLayerLayout::Default || init.layout == XRLayerLayout::StereoLeftRight || init.layout == XRLayerLayout::StereoTopBottom)
                return Exception { ExceptionCode::TypeError, "Cube layers only support mono or stereo layout."_s };

            if (init.viewPixelWidth != init.viewPixelHeight)
                return Exception { ExceptionCode::TypeError, "Cube layer width and height must be equal."_s };

            auto validateInitResult = validateCompositionLayerInitParameters(init);
            if (validateInitResult.hasException())
                return validateInitResult.releaseException();

            auto layout = init.layout == XRLayerLayout::Stereo ? XRLayerLayout::Stereo : XRLayerLayout::Mono;
            auto validateDimensionsResult = validateCompositionLayerDimensions(init, layout);
            if (validateDimensionsResult.hasException())
                return validateDimensionsResult.releaseException();

            auto createBackingResult = XRWebGLCubeLayerBacking::create(m_session, *baseContext, init);
            if (createBackingResult.hasException())
                return createBackingResult.releaseException();
            Ref backing = createBackingResult.releaseReturnValue();

            auto checkSpaceResult = checkCanSetSpace(protect(init.space).get(), m_session);
            if (checkSpaceResult.hasException())
                return checkSpaceResult.releaseException();

            Ref layer = XRCubeLayer::create(scriptExecutionContext, m_session, WTF::move(backing), init);
            initializeCompositionLayer(layer.get());

            layer->setLayout(layout);
            layer->setNeedsRedraw(true);

            return layer;
        },
        [](std::monostate) {
            ASSERT_NOT_REACHED();
            return Exception { ExceptionCode::OperationError, "Could not get a WebGL rendering context."_s };
        }
    );
}

// https://immersive-web.github.io/layers/#initialize-the-viewport
Ref<WebXRViewport> XRWebGLBinding::initializeViewport(IntSize textureSize, XRLayerLayout layout, XRTextureType textureType, int offset, int num)
{
    int x = 0;
    int y = 0;
    int width = textureSize.width();
    int height = textureSize.height();

    // For texture arrays each array slice is a full per-view texture so the viewport covers it all.
    if (textureType == XRTextureType::Texture) {
        if (layout == XRLayerLayout::StereoLeftRight) {
            x = width * offset / num;
            width /= num;
        } else if (layout == XRLayerLayout::StereoTopBottom) {
            y = height * offset / num;
            height /= num;
        }
    }
    return WebXRViewport::create(IntRect(x, y, width, height));
}

ExceptionOr<Ref<XRWebGLSubImage>> XRWebGLBinding::getSubImage(XRCompositionLayer& layer, const WebXRFrame& frame, XREye eye)
{
    return WTF::switchOn(layer.init(),
        [&](const XRLayerInit& init) -> ExceptionOr<Ref<XRWebGLSubImage>> {
            if (layer.isDestroyed())
                return Exception { ExceptionCode::InvalidStateError, "Cannot get a subimage from a destroyed layer."_s };

            // FIXME: check that the layer is in the session layers list.

            if (layer.isXRProjectionLayer())
                return Exception { ExceptionCode::TypeError, "getSubImage cannot be used with projection layers."_s };

            auto layout = layer.layout();
            int index = 0;
            if (layout == XRLayerLayout::Default)
                return Exception { ExceptionCode::TypeError, "Default layout not valid for non projection layers."_s };
            if (layout == XRLayerLayout::Stereo) {
                if (eye == XREye::None)
                    return Exception { ExceptionCode::TypeError, "Eye must be specified for stereo layers."_s };
                if (eye == XREye::Right)
                    index = layer.isXRCubeLayer() ? 6 : 1;
            }

            auto colorTexturesResult = allocateColorTexturesForLayer(layer);
            if (colorTexturesResult.hasException())
                return colorTexturesResult.releaseException();
            layer.setColorTextures(colorTexturesResult.releaseReturnValue());

            auto depthTexturesResult = allocateDepthTexturesForLayer(layer, init);
            if (depthTexturesResult.hasException())
                return depthTexturesResult.releaseException();
            layer.setDepthStencilTextures(depthTexturesResult.releaseReturnValue());

            if (!validateXRWebGLSubImageCreation(layer, frame))
                return Exception { ExceptionCode::InvalidStateError, "Validation does not PASS."_s };

            layer.markContentUpdated();

            int viewsPerTexture = layout == XRLayerLayout::StereoLeftRight || layout == XRLayerLayout::StereoTopBottom ? 2 : 1;
            Ref viewport = initializeViewport(IntSize(init.viewPixelWidth, init.viewPixelHeight), layout, init.textureType, index, viewsPerTexture);

            // A stereo cube layer exposes one cubemap per eye (two color textures); pick the eye's texture.
            uint32_t colorTextureIndex = layer.isXRCubeLayer() && layout == XRLayerLayout::Stereo && init.textureType != XRTextureType::TextureArray && eye == XREye::Right ? 1 : 0;

            auto createSubImageResult = XRWebGLSubImage::create(WTF::move(viewport), layer, colorTextureIndex);
            if (createSubImageResult.hasException())
                return createSubImageResult.releaseException();
            Ref subImage = createSubImageResult.releaseReturnValue();
            subImage->setImageIndex(init.textureType == XRTextureType::TextureArray ? index : 0);

            Ref backing = layer.backing();
            if (backing->allColorTexturesAreBound()) {
                ActiveDOMObject::queueTaskKeepingObjectAlive(m_session.get(), TaskSource::WebXR, [layerRef = protect(layer)](auto&) {
                    layerRef->setNeedsRedraw(false);
                });
            }

            const auto& vp = subImage->viewport();
            IntRect clearRect(vp.x(), vp.y(), vp.width(), vp.height());
            if (layer.isXRCubeLayer() && init.textureType == XRTextureType::TextureArray) {
                // Each eye occupies 6 consecutive array layers (one per face). index is the base layer for the current eye (0 for left/mono, 6 for right eye).
                for (uint32_t face = 0; face < 6; ++face)
                    backing->clearTexturesIfNeeded(clearRect, static_cast<uint32_t>(index) + face);
            } else {
                // For non texture array cubes the clear slice selects the eye's cubemap texture. For other layer types it is the array layer (imageIndex).
                auto clearSlice = layer.isXRCubeLayer() ? std::optional<uint32_t>(colorTextureIndex) : subImage->imageIndex();
                backing->clearTexturesIfNeeded(clearRect, clearSlice);
            }
            return subImage;
        },
        [](const auto&) -> ExceptionOr<Ref<XRWebGLSubImage>> {
            ASSERT_NOT_REACHED();
            return Exception { ExceptionCode::InvalidStateError, "Invalid layer init type."_s };
        });
}

ExceptionOr<Ref<XRWebGLSubImage>> XRWebGLBinding::getViewSubImage(XRProjectionLayer& layer, const WebXRView& view)
{
    if (layer.isDestroyed())
        return Exception { ExceptionCode::InvalidStateError, "Cannot get a subimage from a destroyed layer."_s };

    XRTextureType textureType;
    GCGLenum colorFormat;
    GCGLenum depthFormat;
    double scaleFactor;
    bool extractedDataFromInit = WTF::switchOn(layer.init(),
        [&](const XRProjectionLayerInit& init) {
            textureType = init.textureType;
            colorFormat = init.colorFormat;
            depthFormat = init.depthFormat;
            scaleFactor = init.scaleFactor;
            return true;
        },
        [](const auto&) {
            ASSERT_NOT_REACHED();
            return false;
        });

    if (!extractedDataFromInit)
        return Exception { ExceptionCode::InvalidStateError, "Invalid layer init type."_s };

    // In the specs this is part of the createProjectionLayer algorithm. However by that time the platform textures are not available yet.
    auto colorTexturesResult = allocateColorTexturesForProjectionLayer(layer, textureType, colorFormat, scaleFactor);
    if (colorTexturesResult.hasException())
        return colorTexturesResult.releaseException();
    layer.setColorTextures(colorTexturesResult.releaseReturnValue());

    auto depthTexturesResult = allocateDepthTexturesForProjectionLayer(layer, textureType, depthFormat, scaleFactor);
    if (depthTexturesResult.hasException())
        return depthTexturesResult.releaseException();
    layer.setDepthStencilTextures(depthTexturesResult.releaseReturnValue());

    auto& frame = view.frame();
    if (!validateXRWebGLSubImageCreation(layer, frame))
        return Exception { ExceptionCode::InvalidStateError, "Cannot get view subimage."_s };

    // FIXME: if getViewSubImage() was called previously with the same binding, layer and view, the UA MAY return the same XRWebGLSubImage object as was returned previously.
    auto viewRect = rectForView(layer, textureType, view);
    layer.setViewport(view.eye() == XREye::Right ? 1 : 0, viewRect);
    Ref viewport = WebXRViewport::create(viewRect);
    auto subImageResult = XRWebGLSubImage::create(WTF::move(viewport), layer);
    if (subImageResult.hasException())
        return subImageResult.releaseException();

    Ref subImage = subImageResult.releaseReturnValue();
    subImage->setImageIndex(textureType == XRTextureType::TextureArray && view.eye() == XREye::Right ? 1 : 0);
    const auto& vp = subImage->viewport();
    Ref backing = layer.backing();
    backing->clearTexturesIfNeeded(IntRect(vp.x(), vp.y(), vp.width(), vp.height()), subImage->imageIndex());
    return subImage;
}

} // namespace WebCore

#endif // ENABLE(WEBXR_LAYERS)
