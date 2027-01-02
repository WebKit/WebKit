/*
 * Copyright (C) 2009-2021 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#import "config.h"

#if ENABLE(WEBGL)
#import "GraphicsContextGLCocoa.h"

#import "ANGLEHeaders.h"
#import "ANGLEUtilities.h"
#import "ANGLEUtilitiesCocoa.h"
#import "CMUtilities.h"
#import "CVUtilities.h"
#import "GraphicsLayerContentsDisplayDelegate.h"
#import "IOSurfacePool.h"
#import "Logging.h"
#import "PixelBuffer.h"
#import "ProcessIdentity.h"
#import <CoreGraphics/CGBitmapContext.h>
#import <Metal/Metal.h>
#import <pal/spi/cg/CoreGraphicsSPI.h>
#import <pal/spi/cocoa/MetalSPI.h>
#import <wtf/BlockObjCExceptions.h>
#import <wtf/HashCountedSet.h>
#import <wtf/HashSet.h>
#import <wtf/Lock.h>
#import <wtf/MemoryPressureHandler.h>
#import <wtf/NeverDestroyed.h>
#import <wtf/RuntimeApplicationChecks.h>
#import <wtf/Scope.h>
#import <wtf/StdLibExtras.h>
#import <wtf/darwin/WeakLinking.h>
#import <wtf/text/CString.h>

#if PLATFORM(IOS_FAMILY)
#import "WebCoreThread.h"
#endif

#if ENABLE(VIDEO)
#import "MediaPlayerPrivate.h"
#import "PixelBufferConformerCV.h"
#import "VideoFrameCV.h"
#import <pal/spi/cf/CoreVideoSPI.h>
#import <wtf/cf/TypeCastsCF.h>
#endif

#import "CoreVideoSoftLink.h"

// FIXME: Checking for EGL_Initialize does not seem to be robust in recovery OS.
WTF_WEAK_LINK_FORCE_IMPORT(EGL_GetPlatformDisplayEXT);

namespace WebCore {

using GL = GraphicsContextGL;

WTF_MAKE_TZONE_ALLOCATED_IMPL(GraphicsContextGLCocoa);

// This variable is accessed in single-threaded manner.
// For WK1, this variable is accessed from multiple threads but always sequentially.
static GraphicsContextGLANGLE* currentContext;

// ANGLE shares one EGLDisplay between all the contexts that are created with the same display attributes.
// After a GPU reset, the display stays lost and contexts cannot be created on it. The reset increments the
// key, so that the contexts created after the reset use a new display. A display of an older key is
// terminated when its last context is destroyed.
static Lock displaysLock;
static EGLAttrib currentDisplayKey WTF_GUARDED_BY_LOCK(displaysLock);

static HashCountedSet<EGLDisplay>& displayContextCounts() WTF_REQUIRES_LOCK(displaysLock)
{
    static NeverDestroyed<HashCountedSet<EGLDisplay>> counts;
    return counts;
}

static HashSet<EGLDisplay>& idleDisplays() WTF_REQUIRES_LOCK(displaysLock)
{
    static NeverDestroyed<HashSet<EGLDisplay>> displays;
    return displays;
}

// The other contexts of the display may notice the reset later, so the key is incremented only once.
static void didLoseDisplay(EGLAttrib displayKey)
{
    Locker locker { displaysLock };
    if (displayKey == currentDisplayKey)
        ++currentDisplayKey;
}

static void releaseDisplay(EGLDisplay display, EGLAttrib displayKey)
{
    {
        Locker locker { displaysLock };
        RELEASE_ASSERT(displayContextCounts().contains(display));
        if (!displayContextCounts().remove(display))
            return;
        if (displayKey >= currentDisplayKey) {
            idleDisplays().add(display);
            return;
        }
        ASSERT(!idleDisplays().contains(display));
    }
    // A display of an older key is not handed out again, so it is terminated without the lock.
    EGL_Terminate(display);
}

static const char* const enabledANGLEMetalFeatures[] = {
    "ensureLoopForwardProgress",
    nullptr
};

static const char* const disabledANGLEMetalFeatures[] = {
    "enableInMemoryMtlLibraryCache", // This would leak all program binary objects.
    "alwaysPreferStagedTextureUploads", // This would timeout tests due to excess staging buffer allocations and fail tests on MacPro.
    "injectAsmStatementIntoLoopBodies", // Replaced by ensureLoopForwardProgress.
    nullptr
};

static bool platformSupportsMetal()
{
    auto device = adoptNS(MTLCreateSystemDefaultDevice());
    if (!device)
        return false;
#if PLATFORM(MAC) || PLATFORM(MACCATALYST)
    // Old Macs, such as MacBookPro11,4 cannot use WebGL via Metal.
    // This check can be removed once they are no longer supported.
    ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    if (![device supportsFamily:MTLGPUFamilyMac2])
        return false;
    ALLOW_DEPRECATED_DECLARATIONS_END
#endif
    return true;
}

static EGLDisplay initializeEGLDisplay(const GraphicsContextGLAttributes& attrs, EGLAttrib displayKey)
{
    if (!platformIsANGLEAvailable()) {
        WTFLogAlways("Failed to load ANGLE shared library.");
        return EGL_NO_DISPLAY;
    }
    // FIXME(http://webkit.org/b/238448): Why is checking EGL_Initialize not robust in recovery OS?
    if (EGL_GetPlatformDisplayEXT == NULL) { // NOLINT
        WTFLogAlways("Inconsistent weak linking for ANGLE shared library.");
        return EGL_NO_DISPLAY;
    }

#if ASSERT_ENABLED
    auto clientExtensions = unsafeSpan(EGL_QueryString(EGL_NO_DISPLAY, EGL_EXTENSIONS));
    ASSERT(clientExtensions.data());
#endif

    Vector<EGLAttrib> displayAttributes;
    displayAttributes.append(EGL_PLATFORM_ANGLE_TYPE_ANGLE);
    displayAttributes.append(EGL_PLATFORM_ANGLE_TYPE_METAL_ANGLE);
    // These properties are defined for EGL_ANGLE_power_preference as EGLContext attributes,
    // but Metal backend uses EGLDisplay attributes.
    auto powerPreference = attrs.powerPreference;
    if (powerPreference == GraphicsContextGLPowerPreference::HighPerformance) {
        displayAttributes.append(EGL_POWER_PREFERENCE_ANGLE);
        displayAttributes.append(EGL_HIGH_POWER_ANGLE);
    } else if (powerPreference == GraphicsContextGLPowerPreference::LowPower) {
        displayAttributes.append(EGL_POWER_PREFERENCE_ANGLE);
        displayAttributes.append(EGL_LOW_POWER_ANGLE);
    }
#if PLATFORM(MAC)
    else if (attrs.windowGPUID) {
        ASSERT(WTF::contains(clientExtensions, "EGL_ANGLE_platform_angle_device_id"_span));
        // If the power preference is default, use the GPU the context window is on.
        // If the power preference is low power, and we know which GPU the context window is on,
        // most likely the lowest power is the GPU that drives the context window, as that GPU
        // is anyway already powered on.
        // EGL_PLATFORM_ANGLE_DEVICE_ID_*_ANGLE is the IOKit registry id on EGL_PLATFORM_ANGLE_TYPE_METAL_ANGLE.
        displayAttributes.append(EGL_PLATFORM_ANGLE_DEVICE_ID_HIGH_ANGLE);
        displayAttributes.append(static_cast<EGLAttrib>(attrs.windowGPUID >> 32));
        displayAttributes.append(EGL_PLATFORM_ANGLE_DEVICE_ID_LOW_ANGLE);
        displayAttributes.append(static_cast<EGLAttrib>(attrs.windowGPUID));
    }
#endif
    ASSERT(WTF::contains(clientExtensions, "EGL_ANGLE_feature_control"_span));
    displayAttributes.append(EGL_FEATURE_OVERRIDES_DISABLED_ANGLE);
    displayAttributes.append(reinterpret_cast<EGLAttrib>(disabledANGLEMetalFeatures));
    displayAttributes.append(EGL_FEATURE_OVERRIDES_ENABLED_ANGLE);
    displayAttributes.append(reinterpret_cast<EGLAttrib>(enabledANGLEMetalFeatures));
    displayAttributes.append(EGL_PLATFORM_ANGLE_DISPLAY_KEY_ANGLE);
    displayAttributes.append(displayKey);
    displayAttributes.append(EGL_NONE);

    EGLDisplay display = EGL_GetPlatformDisplay(EGL_PLATFORM_ANGLE_ANGLE, reinterpret_cast<void*>(EGL_DEFAULT_DISPLAY), displayAttributes.span().data());
    EGLint majorVersion = 0;
    EGLint minorVersion = 0;
    if (EGL_Initialize(display, &majorVersion, &minorVersion) == EGL_FALSE) {
        LOG(WebGL, "EGLDisplay Initialization failed.");
        return EGL_NO_DISPLAY;
    }
    LOG(WebGL, "ANGLE initialised Major: %d Minor: %d", majorVersion, minorVersion);

#if ASSERT_ENABLED
    auto displayExtensions = unsafeSpan(EGL_QueryString(display, EGL_EXTENSIONS));
    // A display lost in a GPU reset that no context noticed rejects the query. The context creation
    // then fails with EGL_CONTEXT_LOST, and the context is created on a new display.
    ASSERT(WTF::contains(displayExtensions, "EGL_ANGLE_metal_shared_event_sync"_span) || EGL_GetError() == EGL_CONTEXT_LOST);
#endif

    return display;
}

RefPtr<GraphicsContextGLCocoa> GraphicsContextGLCocoa::create(GraphicsContextGLAttributes&& attributes, ProcessIdentity&& resourceOwner)
{
    auto context = adoptRef(*new GraphicsContextGLCocoa(WTF::move(attributes), WTF::move(resourceOwner)));
    if (!context->initialize())
        return nullptr;
    return context;
}

void GraphicsContextGLCocoa::releaseMemory(Critical critical)
{
    if (critical == Critical::No)
        return;

    // Hold displaysLock across EGL_Terminate so the display is not re-initialized concurrently.
    Locker locker { displaysLock };
    auto displaysToTerminate = std::exchange(idleDisplays(), { });
    for (auto display : displaysToTerminate) {
        ASSERT(!displayContextCounts().contains(display));
        EGL_Terminate(display);
    }
}

GraphicsContextGLCocoa::GraphicsContextGLCocoa(GraphicsContextGLAttributes&& creationAttributes, ProcessIdentity&& resourceOwner)
    : GraphicsContextGLANGLE(WTF::move(creationAttributes))
    , m_resourceOwner(WTF::move(resourceOwner))
{
}

GraphicsContextGLCocoa::~GraphicsContextGLCocoa()
{
    if (makeContextCurrent())
        freeDrawingBuffers();
    destroyContext();
    if (m_displayObj)
        releaseDisplay(std::exchange(m_displayObj, nullptr), m_displayKey);
}

IOSurface* GraphicsContextGLCocoa::displayBufferSurface()
{
    return displayBuffer().surface();
}

void GraphicsContextGLCocoa::platformDidLoseDisplay()
{
    didLoseDisplay(m_displayKey);
}

bool GraphicsContextGLCocoa::platformInitializeContext()
{
    GraphicsContextGLAttributes attributes = contextAttributes();
    if (!platformSupportsMetal())
        return false;

    // Returns the error of the context creation.
    auto createDisplayAndContext = [&] -> EGLint {
        {
            // The display is initialized and counted under the lock, so that it is not terminated in between.
            Locker locker { displaysLock };
            m_displayKey = currentDisplayKey;
            m_displayObj = initializeEGLDisplay(attributes, m_displayKey);
            if (!m_displayObj)
                return EGL_NOT_INITIALIZED;
            idleDisplays().remove(m_displayObj);
            displayContextCounts().add(m_displayObj);
        }

        Vector<EGLint> platformContextAttributes;
#if HAVE(TASK_IDENTITY_TOKEN)
        auto displayExtensions = unsafeSpan(EGL_QueryString(m_displayObj, EGL_EXTENSIONS));
        bool supportsOwnershipIdentity = WTF::contains(displayExtensions, "EGL_ANGLE_metal_create_context_ownership_identity"_span);
        if (m_resourceOwner && supportsOwnershipIdentity) {
            platformContextAttributes.append(EGL_CONTEXT_METAL_OWNERSHIP_IDENTITY_ANGLE);
            platformContextAttributes.append(m_resourceOwner.taskIdToken());
        }
#endif
        return initializeConfigAndContext(platformContextAttributes.span());
    };

    EGLint error = createDisplayAndContext();
    if (error == EGL_CONTEXT_LOST || error == EGL_BAD_DISPLAY) {
        // The display was lost in a GPU reset that no context noticed. Create the context on a new display.
        didLoseDisplay(m_displayKey);
        releaseDisplay(std::exchange(m_displayObj, nullptr), m_displayKey);
        // The config belongs to the released display.
        m_configObj = nullptr;
        error = createDisplayAndContext();
    }
    if (error != EGL_SUCCESS || !makeCurrent(m_displayObj, m_contextObj)) {
        LOG(WebGL, "EGLContext Initialization failed.");
        return false;
    }
    lazyInitialize(m_finishedMetalSharedEventListener, adoptNS([[MTLSharedEventListener alloc] init]));
    if (!m_finishedMetalSharedEventListener) {
        ASSERT_NOT_REACHED();
        return false;
    }
    lazyInitialize(m_finishedMetalSharedEvent, newSharedEvent(m_displayObj));
    if (!m_finishedMetalSharedEvent) {
        ASSERT_NOT_REACHED();
        return false;
    }
    return true;
}

bool GraphicsContextGLCocoa::platformInitializeExtensions()
{
#if PLATFORM(MAC)
    // For creating the EGL surface from an IOSurface.
    if (!enableExtensionsImpl({ "GL_EXT_texture_format_BGRA8888"_s }))
        return false;
#endif
    // For flip blit.
    if (!m_isForWebGL2 && !enableExtensionsImpl({ "GL_NV_framebuffer_blit"_s }))
        return false;
#if ENABLE(WEBXR)
    auto attributes = contextAttributes();
    if (attributes.xrCompatible && !enableRequiredWebXRExtensionsImpl())
        return false;
#endif
    return true;
}

bool GraphicsContextGLCocoa::platformInitialize()
{
    // Compute platform-specific max internal framebuffer size.
    m_maxInternalFramebufferSize.clampToMaximumSize(IOSurface::maximumSize());
    return true;
}

void GraphicsContextGLANGLE::destroyContext()
{
    if (makeContextCurrent()) {
        // A context that is destroyed before it noticed a GPU reset must not leave the lost display to the new contexts.
        if (GL_GetGraphicsResetStatusEXT() != GL_NO_ERROR)
            platformDidLoseDisplay();
        GL_Disable(DEBUG_OUTPUT);
        if (m_texture)
            GL_DeleteTextures(1, &m_texture);
        if (m_fbo)
            GL_DeleteFramebuffers(1, &m_fbo);
    }
    m_texture = 0;
    m_fbo = 0;
    if (m_contextObj) {
        for (auto* image : m_eglImages.values()) {
            bool result = EGL_DestroyImageKHR(m_displayObj, image);
            ASSERT_UNUSED(result, !!result);
        }
        for (auto* sync : m_eglSyncs.values()) {
            bool result = EGL_DestroySync(m_displayObj, sync);
            ASSERT_UNUSED(result, !!result);
        }
        makeCurrent(m_displayObj, EGL_NO_CONTEXT);
        EGL_DestroyContext(m_displayObj, std::exchange(m_contextObj, nullptr));
    }
    m_eglImages.clear();
    m_eglSyncs.clear();
    ASSERT(currentContext != this);
}

bool GraphicsContextGLCocoa::isDisplayInitializedForTesting(GCGLDisplay display)
{
    if (EGL_QueryString(display, EGL_VENDOR))
        return true;
    // EGL rejects the queries of a display that was lost in a GPU reset, but the display stays
    // initialized until it is terminated.
    return EGL_GetError() == EGL_CONTEXT_LOST;
}

bool GraphicsContextGLANGLE::makeContextCurrent()
{
    if (!m_contextObj)
        return false;
    if (currentContext == this)
        return true;
    if (!EGL_MakeCurrent(m_displayObj, EGL_NO_SURFACE, EGL_NO_SURFACE, m_contextObj)) {
        // EGL rejects the contexts of a display that another context saw lost in a GPU reset, so this
        // context cannot check its reset status. Lose it here, as checkGPUStatus() would.
        if (EGL_GetError() == EGL_CONTEXT_LOST && !isContextLost()) {
            RELEASE_LOG(WebGL, "GPU has reset (%p). Lose the context.", this);
            platformDidLoseDisplay();
            forceContextLost();
        }
        return false;
    }
    currentContext = this;
    return true;
}

void GraphicsContextGLANGLE::checkGPUStatus()
{
    if (isContextLost())
        return;
    if (GL_GetGraphicsResetStatusEXT() == GL_NO_ERROR)
        return;
    RELEASE_LOG(WebGL, "GPU has reset (%p). Lose the context.", this);
    platformDidLoseDisplay();
    forceContextLost();
    makeCurrent(m_displayObj, EGL_NO_CONTEXT);
}

bool GraphicsContextGLCocoa::reshapeDrawingBuffer()
{
    ASSERT(!getInternalFramebufferSize().isEmpty());
    freeDrawingBuffers();
    return bindNextDrawingBuffer();
}

RetainPtr<IOSurfaceRef> GraphicsContextGLCocoa::copySurfaceBuffer(SurfaceBuffer bufferType)
{
    checkGPUStatus();
    if (isContextLost())
        return nullptr;
    auto size = getInternalFramebufferSize();
    auto& source = surfaceBuffer(bufferType);
    if (!source || source.size() != size)
        return nullptr;

    auto& destination = copyBuffer();
    updateSpareDrawingBuffers();
    if (destination.isInUse())
        retireDrawingBuffer(destination);
    if (!destination) {
        destination = createDrawingBuffer();
        if (!destination)
            return nullptr;
    }
    ScopedRestoreTextureBinding restoreTextureBinding(TEXTURE_BINDING_2D, TEXTURE_2D);

    ScopedTexture destinationTexture;
    GL_BindTexture(TEXTURE_2D, destinationTexture);

    if (!EGL_BindTexImage(m_displayObj, destination.pbuffer(), EGL_BACK_BUFFER))
        return nullptr;
    auto destinationTexImageCleanup = makeScopeExit([&] {
        EGL_ReleaseTexImage(m_displayObj, destination.pbuffer(), EGL_BACK_BUFFER);
    });
    // Restores the bindings after the scoped framebuffers below are deleted, as deleting a bound
    // framebuffer resets the binding to 0.
    auto framebufferBindingCleanup = makeScopeExit([&] {
        if (m_isForWebGL2) {
            GL_BindFramebuffer(GL_DRAW_FRAMEBUFFER, m_state.boundDrawFBO);
            GL_BindFramebuffer(GL_READ_FRAMEBUFFER, m_state.boundReadFBO);
        } else
            GL_BindFramebuffer(GL_FRAMEBUFFER, m_state.boundDrawFBO);
    });
    ScopedFramebuffer flipFBO;
    GL_BindFramebuffer(GL_DRAW_FRAMEBUFFER_ANGLE, flipFBO);
    GL_FramebufferTexture2D(GL_DRAW_FRAMEBUFFER_ANGLE, GL_COLOR_ATTACHMENT0, TEXTURE_2D, destinationTexture, 0);

    std::optional<ScopedTexture> sourceTexture;
    // NOTE: Custom FBO since client might have modified default framebuffer state.

    ScopedFramebuffer sourceFBO;
    auto sourceTexImageCleanup = makeScopeExit([&] {
        if (sourceTexture)
            EGL_ReleaseTexImage(m_displayObj, source.pbuffer(), EGL_BACK_BUFFER);
    });
    GCGLuint sourceTextureName = m_texture;
    if (bufferType == SurfaceBuffer::DisplayBuffer) {
        sourceTexture.emplace();
        GL_BindTexture(TEXTURE_2D, *sourceTexture);
        if (!EGL_BindTexImage(m_displayObj, source.pbuffer(), EGL_BACK_BUFFER)) {
            sourceTexture.reset();
            return nullptr;
        }
        sourceTextureName = *sourceTexture;
    }

    GL_BindFramebuffer(GL_READ_FRAMEBUFFER_ANGLE, sourceFBO);
    GL_FramebufferTexture2D(GL_READ_FRAMEBUFFER_ANGLE, GL_COLOR_ATTACHMENT0, TEXTURE_2D, sourceTextureName, 0);

    if (GL_CheckFramebufferStatus(GL_DRAW_FRAMEBUFFER_ANGLE) != GL_FRAMEBUFFER_COMPLETE || GL_CheckFramebufferStatus(GL_READ_FRAMEBUFFER_ANGLE) != GL_FRAMEBUFFER_COMPLETE)
        return nullptr;
    {
        ScopedGLCapability scopedScissor(GL_SCISSOR_TEST, GL_FALSE);
        ScopedGLCapability scopedDither(GL_DITHER, GL_FALSE);
        // The destination rows run the other way, which is the flip.
        blitFramebuffer(0, 0, size.width(), size.height(), 0, size.height(), size.width(), 0, COLOR_BUFFER_BIT, NEAREST);
    }

    return destination.surface()->surface();
}

void GraphicsContextGLCocoa::setDrawingBufferColorSpace(const ColorSpace& colorSpace)
{
    if (!makeContextCurrent())
        return;
    if (m_drawingBufferColorSpace == colorSpace)
        return;
    m_drawingBufferColorSpace = colorSpace;
    if (getInternalFramebufferSize().isEmpty())
        return;
    if (!reshapeDrawingBuffer())
        forceContextLost();
}

IOSurfacePbuffer& GraphicsContextGLCocoa::drawingBuffer()
{
    return m_drawingBuffers[m_currentDrawingBufferIndex % maxReusedDrawingBuffers];
}

IOSurfacePbuffer& GraphicsContextGLCocoa::displayBuffer()
{
    return m_drawingBuffers[(m_currentDrawingBufferIndex + maxReusedDrawingBuffers - 1u) % maxReusedDrawingBuffers];
}

IOSurfacePbuffer& GraphicsContextGLCocoa::copyBuffer()
{
    return m_drawingBuffers[(m_currentDrawingBufferIndex + 1) % maxReusedDrawingBuffers];
}

IOSurfacePbuffer& GraphicsContextGLCocoa::surfaceBuffer(SurfaceBuffer buffer)
{
    if (buffer == SurfaceBuffer::DisplayBuffer)
        return displayBuffer();
    return drawingBuffer();
}

IOSurfacePbuffer GraphicsContextGLCocoa::createDrawingBuffer()
{
    if (auto spare = takeSpareDrawingBuffer())
        return createPbuffer(WTF::move(spare));

    const auto size = getInternalFramebufferSize();
    IOSurface::IOSurfaceOptions options;
#if HAVE(IOSURFACE_ALPHA_CHANNEL_MODE)
    if (contextAttributes().alpha)
        options.alphaPremultiplication = contextAttributes().premultipliedAlpha ? AlphaPremultiplication::Premultiplied : AlphaPremultiplication::Unpremultiplied;
#endif
    auto surface = IOSurface::create(nullptr, size, m_drawingBufferColorSpace, IOSurface::Name::GraphicsContextGL, IOSurface::Format::BGRA, UseLosslessCompression::No, options);
    if (!surface)
        return { };
    if (m_resourceOwner)
        surface->setOwnershipIdentity(m_resourceOwner);

    return createPbuffer(WTF::move(surface));
}

IOSurfacePbuffer GraphicsContextGLCocoa::createPbuffer(std::unique_ptr<IOSurface>&& surface)
{
    const auto size = getInternalFramebufferSize();
    const bool usingAlpha = contextAttributes().alpha;
    const EGLint surfaceAttributes[] = {
        EGL_WIDTH, size.width(),
        EGL_HEIGHT, size.height(),
        EGL_IOSURFACE_PLANE_ANGLE, 0,
        EGL_TEXTURE_TARGET, EGL_TEXTURE_2D,
        EGL_TEXTURE_INTERNAL_FORMAT_ANGLE, usingAlpha ? GL_BGRA_EXT : GL_RGB,
        EGL_TEXTURE_FORMAT, EGL_TEXTURE_RGBA,
        EGL_TEXTURE_TYPE_ANGLE, GL_UNSIGNED_BYTE,
        // Only has an effect on the iOS Simulator.
        EGL_IOSURFACE_USAGE_HINT_ANGLE, EGL_IOSURFACE_WRITE_HINT_ANGLE,
        EGL_NONE, EGL_NONE
    };
    EGLSurface pbuffer = EGL_CreatePbufferFromClientBuffer(m_displayObj, EGL_IOSURFACE_ANGLE, surface->surface(), m_configObj, surfaceAttributes);
    if (!pbuffer)
        return { };
    return IOSurfacePbuffer { WTF::move(surface), pbuffer };
}

void GraphicsContextGLCocoa::releaseDrawingBuffer()
{
    if (auto& buffer = drawingBuffer())
        EGL_ReleaseTexImage(m_displayObj, buffer.pbuffer(), EGL_BACK_BUFFER);
}

// The caller releases the drawing buffer first.
bool GraphicsContextGLCocoa::bindNextDrawingBuffer()
{
    ASSERT(!getInternalFramebufferSize().isEmpty());
    updateSpareDrawingBuffers();
    m_currentDrawingBufferIndex++;
    auto& buffer = drawingBuffer();

    if (buffer.isInUse())
        retireDrawingBuffer(buffer);
    else if (buffer && m_failNextDrawingBufferAllocation) {
        EGL_DestroySurface(m_displayObj, buffer.pbuffer());
        buffer = { };
    }
    if (std::exchange(m_failNextDrawingBufferAllocation, false))
        return false;
    if (!buffer) {
        buffer = createDrawingBuffer();
        if (!buffer)
            return false;
    }

    ScopedRestoreTextureBinding restoreBinding(TEXTURE_BINDING_2D, TEXTURE_2D);
    GL_BindTexture(TEXTURE_2D, m_texture);
    if (!EGL_BindTexImage(m_displayObj, buffer.pbuffer(), EGL_BACK_BUFFER)) {
        EGL_DestroySurface(m_displayObj, buffer.pbuffer());
        buffer = { };
        return false;
    }
    return true;
}

void GraphicsContextGLCocoa::freeDrawingBuffers()
{
    // Note: due to a ANGLE bug in ReleaseTexImage, the current context should be the context owning the pbuffer and the texture.
    releaseDrawingBuffer();
    for (auto& buffer : m_drawingBuffers) {
        if (buffer) {
            EGL_DestroySurface(m_displayObj, buffer.pbuffer());
            buffer = { };
        }
    }
    m_spareDrawingBuffers.clear();
}

void GraphicsContextGLCocoa::retireDrawingBuffer(IOSurfacePbuffer& buffer)
{
    EGL_DestroySurface(m_displayObj, buffer.pbuffer());
    auto surface = buffer.takeSurface();
    buffer = { };
    if (!surface)
        return;
    m_spareDrawingBuffers.append({ WTF::move(surface) });
    if (m_spareDrawingBuffers.size() > maxSpareDrawingBuffers)
        m_spareDrawingBuffers.removeAt(0);
}

std::unique_ptr<IOSurface> GraphicsContextGLCocoa::takeSpareDrawingBuffer()
{
    auto index = m_spareDrawingBuffers.findIf([](auto& spare) {
        return spare.isAvailable;
    });
    if (index == notFound)
        return nullptr;
    auto surface = WTF::move(m_spareDrawingBuffers[index].surface);
    m_spareDrawingBuffers.removeAt(index);
    ASSERT(surface->size() == getInternalFramebufferSize());
    // The contents do not matter, so neither does whether they were purged.
    surface->setVolatile(false);
    return surface;
}

void GraphicsContextGLCocoa::updateSpareDrawingBuffers()
{
    for (auto& spare : m_spareDrawingBuffers) {
        if (spare.isAvailable || spare.surface->isInUse())
            continue;
        spare.isAvailable = true;
        spare.surface->setVolatile(true);
    }
}

bool GraphicsContextGLCocoa::hasSpareDrawingBuffersInUse() const
{
    return m_spareDrawingBuffers.containsIf([](auto& spare) {
        return !spare.isAvailable;
    });
}

void GraphicsContextGLCocoa::releaseIdleSpareDrawingBuffers()
{
    updateSpareDrawingBuffers();
    m_spareDrawingBuffers.removeAllMatching([](auto& spare) {
        return !spare.isAvailable;
    });
}

bool GraphicsContextGLANGLE::makeCurrent(GCGLDisplay display, GCGLContext context)
{
    currentContext = nullptr;
    return EGL_MakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context);
}

void* GraphicsContextGLCocoa::createPbufferAndAttachIOSurface(GCGLenum target, PbufferAttachmentUsage usage, GCGLenum internalFormat, GCGLsizei width, GCGLsizei height, GCGLenum type, IOSurfaceRef surface, GCGLuint plane)
{
    if (target != GraphicsContextGL::TEXTURE_2D) {
        LOG(WebGL, "Unknown texture target %d.", static_cast<int>(target));
        return nullptr;
    }

    auto usageHint = [&] () -> EGLint {
        if (usage == PbufferAttachmentUsage::Read)
            return EGL_IOSURFACE_READ_HINT_ANGLE;
        if (usage == PbufferAttachmentUsage::Write)
            return EGL_IOSURFACE_WRITE_HINT_ANGLE;
        return EGL_IOSURFACE_READ_HINT_ANGLE | EGL_IOSURFACE_WRITE_HINT_ANGLE;
    }();

    return WebCore::createPbufferAndAttachIOSurface(m_displayObj, m_configObj, target, usageHint, internalFormat, width, height, type, surface, plane);
}

void GraphicsContextGLCocoa::destroyPbufferAndDetachIOSurface(void* handle)
{
    WebCore::destroyPbufferAndDetachIOSurface(m_displayObj, handle);
}

#if ENABLE(WEBXR)
GCGLExternalImage GraphicsContextGLCocoa::createExternalImage(ExternalImageSource&& source, GCGLenum internalFormat, GCGLint layer)
{
    EGLDeviceEXT eglDevice = EGL_NO_DEVICE_EXT;
    if (!EGL_QueryDisplayAttribEXT(platformDisplay(), EGL_DEVICE_EXT, reinterpret_cast<EGLAttrib*>(&eglDevice))) {
        addError(GCGLErrorCode::InvalidOperation);
        return { };
    }

    id<MTLDevice> rawMtlDevice = nil;
    if (!EGL_QueryDeviceAttribEXT(eglDevice, EGL_METAL_DEVICE_ANGLE, reinterpret_cast<EGLAttrib*>(&rawMtlDevice))) {
        addError(GCGLErrorCode::InvalidOperation);
        return { };
    }
    RetainPtr<id<MTLDevice>> mtlDevice = rawMtlDevice;

    RetainPtr<id<MTLTexture>> texture = WTF::switchOn(WTF::move(source),
    [&](EGLImageSourceIOSurfaceHandle&& ioSurface) -> RetainPtr<id> {
        auto surface = IOSurface::createFromSendRight(WTF::move(ioSurface.handle));
        if (!surface)
            return nullptr;

        auto size = surface->size();
        MTLTextureDescriptor *desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm_sRGB width:size.width() height:size.height() mipmapped:NO];
        [desc setUsage:MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget];

        RetainPtr tex = adoptNS([mtlDevice newTextureWithDescriptor:desc iosurface:retainPtr(surface->surface()).get() plane:0]);
        return tex;
    },
    [&](EGLImageSourceMTLSharedTextureHandle&& sharedTexture) -> RetainPtr<id> {
        auto handle = adoptNS([[MTLSharedTextureHandle alloc] initWithMachPort:sharedTexture.handle.sendRight()]);
        if (!handle)
            return nullptr;

        if (mtlDevice != [handle device]) {
            LOG(WebGL, "MTLSharedTextureHandle does not have the same Metal device as platformDisplay.");
            return nullptr;
        }

        // Create a MTLTexture out of the MTLSharedTextureHandle.
        RetainPtr<id> texture = adoptNS([mtlDevice newSharedTextureWithHandle:handle.get()]);
        return texture;
        // FIXME: Does the texture have the correct usage mode?
    });

    if (!texture) {
        addError(GCGLErrorCode::InvalidOperation);
        return { };
    }

    // Create an EGLImage out of the MTLTexture
    Vector<EGLint, 6> attributes;
    attributes.appendList({ EGL_METAL_TEXTURE_ARRAY_SLICE_ANGLE, layer });
    if (internalFormat)
        attributes.appendList({ EGL_TEXTURE_INTERNAL_FORMAT_ANGLE, static_cast<EGLint>(internalFormat) });
    attributes.appendList({ EGL_NONE, EGL_NONE });
    auto eglImage = EGL_CreateImageKHR(platformDisplay(), EGL_NO_CONTEXT, EGL_METAL_TEXTURE_ANGLE, reinterpret_cast<EGLClientBuffer>(texture.get()), attributes.span().data());
    if (!eglImage) {
        addError(GCGLErrorCode::InvalidOperation);
        return { };
    }
    auto newName = ++m_nextExternalImageName;
    m_eglImages.add(newName, eglImage);
    return newName;
}

void GraphicsContextGLCocoa::bindExternalImage(GCGLenum target, GCGLExternalImage image)
{
    if (!makeContextCurrent())
        return;
    EGLImage eglImage = EGL_NO_IMAGE_KHR;
    if (image) {
        eglImage = m_eglImages.get(image);
        if (!eglImage) {
            addError(GCGLErrorCode::InvalidOperation);
            return;
        }
    }
    if (target == RENDERBUFFER)
        GL_EGLImageTargetRenderbufferStorageOES(RENDERBUFFER, eglImage);
    else {
        GL_EGLImageTargetTexture2DOES(target, eglImage);
        invalidateKnownTextureContentForTarget(target);
    }
}

bool GraphicsContextGLCocoa::addFoveation(IntSize physicalSizeLeft, IntSize physicalSizeRight, IntSize screenSize, std::span<const GCGLfloat> horizontalSamplesLeft, std::span<const GCGLfloat> verticalSamplesLeft, std::span<const GCGLfloat> horizontalSamplesRight)
{
    m_rasterizationRateMap[PlatformXR::Layout::Shared] = newRasterizationRateMap(m_displayObj, physicalSizeLeft, physicalSizeRight, screenSize, horizontalSamplesLeft, verticalSamplesLeft, horizontalSamplesRight);
    return !!m_rasterizationRateMap[PlatformXR::Layout::Shared];
}

void GraphicsContextGLCocoa::enableFoveation(PlatformGLObject rbo)
{
#if !PLATFORM(IOS_FAMILY_SIMULATOR)
    if (!makeContextCurrent())
        return;
    GL_BindMetalRasterizationRateMapANGLE(rbo, m_rasterizationRateMap[PlatformXR::Layout::Shared].get());
    GL_Enable(GL::VARIABLE_RASTERIZATION_RATE_ANGLE);
#else
    UNUSED_PARAM(rbo);
#endif
}

void GraphicsContextGLCocoa::disableFoveation()
{
#if !PLATFORM(IOS_FAMILY_SIMULATOR)
    if (!makeContextCurrent())
        return;
    GL_Disable(GL::VARIABLE_RASTERIZATION_RATE_ANGLE);
    GL_BindMetalRasterizationRateMapANGLE(0, nullptr);
#endif
}

#if ENABLE(WEBXR)
void GraphicsContextGLCocoa::framebufferResolveRenderbuffer(GCGLenum target, GCGLenum attachment, GCGLenum renderbuffertarget, PlatformGLObject renderbuffer)
{
    if (!makeContextCurrent())
        return;
    if (isDrawingBufferAttachment(target, attachment)) {
        addError(GCGLErrorCode::InvalidOperation);
        return;
    }
    GL_FramebufferResolveRenderbufferWEBKIT(target, attachment, renderbuffertarget, renderbuffer);
}
#endif

RetainPtr<id> GraphicsContextGLCocoa::newSharedEventWithMachPort(mach_port_t sharedEventSendRight)
{
    return WebCore::newSharedEventWithMachPort(m_displayObj, sharedEventSendRight);
}

GCGLExternalSync GraphicsContextGLCocoa::createExternalSync(ExternalSyncSource&& syncEvent)
{
    auto [syncEventHandle, signalValue] = WTF::move(syncEvent);
    auto sharedEvent = newSharedEventWithMachPort(syncEventHandle.sendRight());
    if (!sharedEvent) {
        LOG(WebGL, "Unable to create a MTLSharedEvent from the syncEvent.");
        addError(GCGLErrorCode::InvalidOperation);
        return { };
    }
    auto* eglSync = createMetalSharedEventEGLSync(sharedEvent.get(), signalValue);
    if (!eglSync) {
        addError(GCGLErrorCode::InvalidOperation);
        return { };
    }
    auto newName = ++m_nextExternalSyncName;
    m_eglSyncs.add(newName, eglSync);
    return newName;

}

bool GraphicsContextGLCocoa::enableRequiredWebXRExtensions()
{
    if (!makeContextCurrent())
        return false;
    if (enableRequiredWebXRExtensionsImpl())
        return true;
    return false;
}

bool GraphicsContextGLCocoa::enableRequiredWebXRExtensionsImpl()
{
    if (!m_isForWebGL2 && !enableExtensionsImpl({ "GL_EXT_sRGB"_s }))
        return false;
    return enableExtensionsImpl({
        "GL_ANGLE_framebuffer_multisample"_s,
        "GL_ANGLE_framebuffer_blit"_s,
        "GL_EXT_discard_framebuffer"_s,
        "GL_OES_EGL_image"_s,
        "GL_OES_rgb8_rgba8"_s,
#if !PLATFORM(IOS_FAMILY_SIMULATOR)
        "GL_ANGLE_variable_rasterization_rate_metal"_s,
#endif
#if PLATFORM(VISION) || PLATFORM(MAC)
        "GL_WEBKIT_explicit_resolve_target"_s,
#endif
        "GL_NV_framebuffer_blit"_s,
    });
}
#endif

void* GraphicsContextGLCocoa::createMetalSharedEventEGLSync(id sharedEvent, uint64_t signalValue)
{
    static_assert(sizeof(EGLAttrib) == sizeof(void*), "EGLAttrib not pointer-sized!");
    auto signalValueLo = static_cast<EGLAttrib>(signalValue);
    auto signalValueHi = static_cast<EGLAttrib>(signalValue >> 32);

    // FIXME: How do we check for available extensions?
    auto display = platformDisplay();
    const EGLAttrib syncAttributes[] = {
        EGL_SYNC_METAL_SHARED_EVENT_OBJECT_ANGLE, reinterpret_cast<EGLAttrib>(sharedEvent),
        EGL_SYNC_METAL_SHARED_EVENT_SIGNAL_VALUE_LO_ANGLE, signalValueLo,
        EGL_SYNC_METAL_SHARED_EVENT_SIGNAL_VALUE_HI_ANGLE, signalValueHi,
        EGL_NONE
    };
    return EGL_CreateSync(display, EGL_SYNC_METAL_SHARED_EVENT_ANGLE, syncAttributes);
}

void GraphicsContextGLCocoa::waitUntilWorkScheduled()
{
    EGL_WaitUntilWorkScheduledANGLE(platformDisplay());
}

void GraphicsContextGLCocoa::prepareForDisplay()
{
    prepareForDisplayWithFinishedSignal([] { });
}

void GraphicsContextGLCocoa::prepareForDisplayWithFinishedSignal(Function<void()> finishedSignal)
{
    if (!makeContextCurrent()) {
        finishedSignal();
        return;
    }
    // The next drawing buffer cannot be created on a display lost in a GPU reset.
    checkGPUStatus();
    if (isContextLost()) {
        finishedSignal();
        return;
    }
    if (!drawingBuffer()) {
        finishedSignal();
        return;
    }
    prepareTexture();
    // The release records the work that completes the contents of the drawing buffer, such as the
    // robust resource initialization of contents invalidated after the last draw. The reader waits
    // for the fence, so the release comes before it.
    releaseDrawingBuffer();
    insertFinishedSignalOrInvoke(WTF::move(finishedSignal));
    bool success = bindNextDrawingBuffer();
    // Schedules the drawing, the release and the fence.
    waitUntilWorkScheduled();
    if (!success)
        forceContextLost();
}


RefPtr<PixelBuffer> GraphicsContextGLCocoa::readCompositedResults()
{
    auto& buffer = displayBuffer();
    if (!buffer || buffer.size() != getInternalFramebufferSize())
        return nullptr;
    // Note: We are using GL to read the IOSurface. At the time of writing, there are no convinient
    // functions to convert the IOSurface pixel data to ImageData. The image data ends up being
    // drawn to a ImageBuffer, but at the time there's no functions to construct a NativeImage
    // out of an IOSurface in such a way that drawing the NativeImage would be guaranteed leave
    // the IOSurface be unrefenced after the draw call finishes.
    ScopedTexture texture;
    ScopedRestoreTextureBinding restoreBinding(TEXTURE_BINDING_2D, TEXTURE_2D);
    GL_BindTexture(TEXTURE_2D, texture);
    if (!EGL_BindTexImage(m_displayObj, buffer.pbuffer(), EGL_BACK_BUFFER))
        return nullptr;
    GL_TexParameteri(TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    ScopedFramebuffer fbo;
    ScopedRestoreReadFramebufferBinding fboBinding(m_isForWebGL2, m_state.boundReadFBO, fbo);
    GL_FramebufferTexture2D(fboBinding.framebufferTarget(), GL_COLOR_ATTACHMENT0, TEXTURE_2D, texture, 0);
    ASSERT(GL_CheckFramebufferStatus(fboBinding.framebufferTarget()) == GL_FRAMEBUFFER_COMPLETE);

    auto result = readPixelsForPaintResults();

    EGLBoolean releaseOk = EGL_ReleaseTexImage(m_displayObj, buffer.pbuffer(), EGL_BACK_BUFFER);
    ASSERT_UNUSED(releaseOk, releaseOk);
    return result;
}

#if ENABLE(MEDIA_STREAM) || ENABLE(WEB_CODECS)

RefPtr<VideoFrame> GraphicsContextGLCocoa::surfaceBufferToVideoFrame(SurfaceBuffer buffer)
{
    if (!makeContextCurrent())
        return nullptr;
    if (buffer == SurfaceBuffer::DrawingBuffer)
        prepareTexture();
    RetainPtr copy = copySurfaceBuffer(buffer);
    if (!copy)
        return nullptr;
    // The flip is this context's own work, so the encoder reading the copy needs it scheduled.
    waitUntilWorkScheduled();
    auto mediaSamplePixelBuffer = createCVPixelBuffer(copy.get());
    if (!mediaSamplePixelBuffer)
        return nullptr;
    // The readers of the frame take its color space from the frame and the attachments.
    if (auto videoColorSpace = videoColorSpaceForRGBContents(m_drawingBufferColorSpace)) {
        attachColorSpaceToPixelBuffer(*videoColorSpace, mediaSamplePixelBuffer->get());
        return VideoFrameCV::create({ }, false, VideoFrame::Rotation::None, WTF::move(*mediaSamplePixelBuffer), WTF::move(*videoColorSpace), VideoFrameCV::ShouldIgnoreAlpha::No);
    }
    // The surface describes the color space, but a pixel buffer consumer looks for the attachment.
    RetainPtr colorSpace = m_drawingBufferColorSpace.platformColorSpace();
    CVBufferSetAttachment(mediaSamplePixelBuffer->get(), kCVImageBufferCGColorSpaceKey, colorSpace.get(), kCVAttachmentMode_ShouldPropagate);
    return VideoFrameCV::create({ }, false, VideoFrame::Rotation::None, WTF::move(*mediaSamplePixelBuffer));
}
#endif

void GraphicsContextGLANGLE::platformReleaseThreadResources()
{
    currentContext = nullptr;
}

RefPtr<GraphicsLayerContentsDisplayDelegate> GraphicsContextGLCocoa::layerContentsDisplayDelegate()
{
    return nullptr;
}

void GraphicsContextGLCocoa::invalidateKnownTextureContent(GCGLuint texture)
{
#if ENABLE(VIDEO)
    m_knownVideoTextureContent.remove(texture);
#else
    UNUSED_PARAM(texture);
#endif
}

void GraphicsContextGLCocoa::invalidateKnownTextureContentForTarget(GCGLenum target)
{
#if ENABLE(VIDEO)
    if (m_knownVideoTextureContent.isEmpty())
        return;
    GLenum binding = 0;
    switch (target) {
    case GL_TEXTURE_2D:
        binding = GL_TEXTURE_BINDING_2D;
        break;
    case GL_TEXTURE_CUBE_MAP:
    case GL_TEXTURE_CUBE_MAP_POSITIVE_X:
    case GL_TEXTURE_CUBE_MAP_NEGATIVE_X:
    case GL_TEXTURE_CUBE_MAP_POSITIVE_Y:
    case GL_TEXTURE_CUBE_MAP_NEGATIVE_Y:
    case GL_TEXTURE_CUBE_MAP_POSITIVE_Z:
    case GL_TEXTURE_CUBE_MAP_NEGATIVE_Z:
        binding = GL_TEXTURE_BINDING_CUBE_MAP;
        break;
    case GL_TEXTURE_3D:
        binding = GL_TEXTURE_BINDING_3D;
        break;
    case GL_TEXTURE_2D_ARRAY:
        binding = GL_TEXTURE_BINDING_2D_ARRAY;
        break;
    default:
        // Unknown binding point, forget everything.
        m_knownVideoTextureContent.clear();
        return;
    }
    GLint texture = 0;
    GL_GetIntegerv(binding, &texture);
    m_knownVideoTextureContent.remove(static_cast<GCGLuint>(texture));
#else
    UNUSED_PARAM(target);
#endif
}

// Says how the alpha of the contents of the surface buffers is to be interpreted.
NODELETE static CGImageAlphaInfo alphaInfoForSurfaceBufferContents(const GraphicsContextGLAttributes& attributes)
{
    if (!attributes.alpha)
        return kCGImageAlphaNoneSkipFirst;
    if (attributes.premultipliedAlpha)
        return kCGImageAlphaPremultipliedFirst;
    return kCGImageAlphaFirst;
}

RefPtr<NativeImage> GraphicsContextGLCocoa::copyNativeImage(SurfaceBuffer buffer)
{
    if (!makeContextCurrent())
        return nullptr;
    checkGPUStatus();
    if (isContextLost())
        return nullptr;
    if (buffer == SurfaceBuffer::DrawingBuffer)
        prepareTexture();
    RetainPtr copy = copySurfaceBuffer(buffer);
    if (!copy)
        return nullptr;
    // The flip is this context's own work, so the image reading the copy needs it scheduled.
    waitUntilWorkScheduled();
    auto copyPixelBuffer = createCVPixelBuffer(copy.get());
    if (!copyPixelBuffer)
        return nullptr;
    RefPtr image = NativeImage::create(WTF::move(*copyPixelBuffer), alphaInfoForSurfaceBufferContents(contextAttributes()), m_drawingBufferColorSpace.platformColorSpace());
    if (!image)
        return nullptr;
    CGImageSetCachingFlags(image->platformImage().get(), kCGImageCachingTransient);
    return image;
}

void GraphicsContextGLCocoa::insertFinishedSignalOrInvoke(Function<void()> signal)
{
    static std::atomic<uint64_t> nextSignalValue;
    uint64_t signalValue = ++nextSignalValue;
    RetainPtr<id<MTLSharedEvent>> event = m_finishedMetalSharedEvent.get();
    // The block below has to be a real compiler generated block instead of BlockPtr due to a Metal bug. rdar://108035473
    __block Function<void()> blockSignal = WTF::move(signal);
    [event notifyListener:m_finishedMetalSharedEventListener.get() atValue:signalValue block:^(id<MTLSharedEvent>, uint64_t) {
        blockSignal();
    }];
    auto* eglSync = createMetalSharedEventEGLSync(event.get(), signalValue);
    if (!eglSync) [[unlikely]] {
        event.get().signaledValue = signalValue;
        ASSERT_NOT_REACHED();
        return;
    }
    bool result = EGL_DestroySync(platformDisplay(), eglSync);
    ASSERT_UNUSED(result, result);
}

#if ENABLE(VIDEO)
static std::optional<EGLint> yuvSampleRangeHint(OSType pixelFormat)
{
    switch (pixelFormat) {
    case kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange:
#if HAVE(COREVIDEO_COMPRESSED_PIXEL_FORMAT_TYPES)
    case kCVPixelFormatType_AGX_420YpCbCr8BiPlanarVideoRange:
#endif
        return EGL_YUV_NARROW_RANGE_EXT;
    case kCVPixelFormatType_420YpCbCr8BiPlanarFullRange:
#if HAVE(COREVIDEO_COMPRESSED_PIXEL_FORMAT_TYPES)
    case kCVPixelFormatType_AGX_420YpCbCr8BiPlanarFullRange:
#endif
        return EGL_YUV_FULL_RANGE_EXT;
    default:
        return std::nullopt;
    }
}

static EGLint yuvColorSpaceHint(CFStringRef matrix)
{
    if (matrix && CFEqual(matrix, kCVImageBufferYCbCrMatrix_ITU_R_709_2))
        return EGL_ITU_REC709_EXT;
    if (matrix && CFEqual(matrix, kCVImageBufferYCbCrMatrix_ITU_R_2020))
        return EGL_ITU_REC2020_EXT;
    if (matrix && CFEqual(matrix, kCVImageBufferYCbCrMatrix_SMPTE_240M_1995))
        return EGL_SMPTE_240M_ANGLE;
    // Assume unknown matrices are ITU R.601.
    return EGL_ITU_REC601_EXT;
}

// Returns the EGL_IOSURFACE_ORIENTATION_ANGLE bits that undo the `orientation`, e.g. that move
// the origin to top left.
static EGLint iosurfaceOrientation(ImageOrientation::Orientation orientation)
{
    // The pbuffer texture image is the surface transformed by: invert y, invert x, swap x and y.
    // `InvertX` switches between Left and Right. `InvertY` switches between Top and Bottom.
    // `SwapXY` switches LeftTop to TopLeft. Even number of operations means a rotation, odd
    // number of operations means a rotation and a flip.
    constexpr EGLint invertX = EGL_IOSURFACE_ORIENTATION_INVERT_X_ANGLE;
    constexpr EGLint invertY = EGL_IOSURFACE_ORIENTATION_INVERT_Y_ANGLE;
    constexpr EGLint swapXY = EGL_IOSURFACE_ORIENTATION_SWAP_XY_ANGLE;
    switch (orientation) {
    case ImageOrientation::Orientation::FromImage:
    case ImageOrientation::Orientation::OriginTopLeft:
        return 0;
    case ImageOrientation::Orientation::OriginTopRight:
        return invertX;
    case ImageOrientation::Orientation::OriginBottomRight:
        // Rotated 180 degrees.
        return invertY | invertX;
    case ImageOrientation::Orientation::OriginBottomLeft:
        // Mirrored along the x-axis.
        return invertY;
    case ImageOrientation::Orientation::OriginLeftTop:
        // Mirrored along x-axis and rotated 270 degrees clock-wise.
        return swapXY;
    case ImageOrientation::Orientation::OriginRightTop:
        // Rotated 90 degrees clock-wise.
        return invertX | swapXY;
    case ImageOrientation::Orientation::OriginRightBottom:
        // Mirror along x-axis and rotated 90 degrees clockwise.
        return invertY | invertX | swapXY;
    case ImageOrientation::Orientation::OriginLeftBottom:
        // Rotated 270 degrees clock-wise.
        return invertY | swapXY;
    }
    ASSERT_NOT_REACHED();
    return 0;
}

namespace {

// A video frame prepared to be bound as a GL_G8_B8R8_2PLANE_420_UNORM_ANGLE pbuffer.
struct YUVVideoFrameSource {
    RetainPtr<IOSurfaceRef> surface;
    EGLint orientation { 0 };
    EGLint colorSpaceHint { EGL_ITU_REC601_EXT };
    EGLint sampleRangeHint { EGL_YUV_NARROW_RANGE_EXT };
    bool isConverted { false }; // The frame was converted to a pixel format the copy supports.
};

}

static std::expected<YUVVideoFrameSource, GraphicsContextGLVideoUploadOutcome> yuvVideoFrameSource(VideoFrameCV& videoFrameCV)
{
    RetainPtr pixelBuffer = videoFrameCV.pixelBuffer();
    bool isConverted = false;
    auto sampleRangeHint = yuvSampleRangeHint(CVPixelBufferGetPixelFormatType(pixelBuffer.get()));
    if (!sampleRangeHint) {
        // FIXME: Support more pixel formats without conversion.
        auto conformer = makeUnique<PixelBufferConformerCV>((__bridge CFDictionaryRef)@{ (__bridge NSString *)kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_420YpCbCr8BiPlanarFullRange) });
        pixelBuffer = conformer->convert(pixelBuffer.get());
        if (!pixelBuffer)
            return makeUnexpected(GraphicsContextGLVideoUploadOutcome::ConversionFailed);
        ASSERT(CVPixelBufferGetPixelFormatType(pixelBuffer.get()) == kCVPixelFormatType_420YpCbCr8BiPlanarFullRange);
        sampleRangeHint = EGL_YUV_FULL_RANGE_EXT;
        isConverted = true;
    }
    RetainPtr surface = CVPixelBufferGetIOSurface(pixelBuffer.get());
    if (!surface)
        return makeUnexpected(GraphicsContextGLVideoUploadOutcome::NoIOSurface);
    return YUVVideoFrameSource {
        WTF::move(surface),
        iosurfaceOrientation(videoFrameCV.orientation().orientation()),
        yuvColorSpaceHint(protect(dynamic_cf_cast<CFStringRef>(CVBufferGetAttachment(pixelBuffer.get(), kCVImageBufferYCbCrMatrixKey, nil))).get()),
        *sampleRangeHint,
        isConverted
    };
}

// Binds `source` as an oriented YUV pbuffer to a temporary TEXTURE_2D texture and calls `copy` with the texture.
// The GL errors of the copy are not WebGL errors, rather they cause the function to return CopyFailed. The caller
// must have moved the pending errors aside.
template<typename CopyFunction>
static std::expected<void, GraphicsContextGLVideoUploadOutcome> copyFromYUVVideoFrameSource(EGLDisplay display, EGLConfig config, const YUVVideoFrameSource& source, CopyFunction&& copy)
{
    ScopedTexture sourceTexture;
    ScopedRestoreTextureBinding restoreBinding(GL::TEXTURE_BINDING_2D, GL::TEXTURE_2D);
    GL_BindTexture(GL::TEXTURE_2D, sourceTexture);

    // The pbuffer has the size of the oriented image.
    auto width = static_cast<EGLint>(IOSurfaceGetWidth(source.surface.get()));
    auto height = static_cast<EGLint>(IOSurfaceGetHeight(source.surface.get()));
    if (source.orientation & EGL_IOSURFACE_ORIENTATION_SWAP_XY_ANGLE)
        std::swap(width, height);
    const EGLint surfaceAttributes[] = {
        EGL_WIDTH, width,
        EGL_HEIGHT, height,
        EGL_IOSURFACE_PLANE_ANGLE, 0,
        EGL_TEXTURE_TARGET, EGL_TEXTURE_2D,
        EGL_TEXTURE_INTERNAL_FORMAT_ANGLE, GL_G8_B8R8_2PLANE_420_UNORM_ANGLE,
        EGL_TEXTURE_FORMAT, EGL_TEXTURE_RGBA,
        EGL_TEXTURE_TYPE_ANGLE, GL_UNSIGNED_BYTE,
        EGL_YUV_COLOR_SPACE_HINT_EXT, source.colorSpaceHint,
        EGL_SAMPLE_RANGE_HINT_EXT, source.sampleRangeHint,
        EGL_IOSURFACE_ORIENTATION_ANGLE, source.orientation,
        // Only has an effect on the iOS Simulator.
        EGL_IOSURFACE_USAGE_HINT_ANGLE, EGL_IOSURFACE_READ_HINT_ANGLE,
        EGL_NONE, EGL_NONE
    };
    EGLSurface pbuffer = EGL_CreatePbufferFromClientBuffer(display, EGL_IOSURFACE_ANGLE, source.surface.get(), config, surfaceAttributes);
    if (!pbuffer)
        return makeUnexpected(GraphicsContextGLVideoUploadOutcome::PbufferFailed);
    auto pbufferCleanup = makeScopeExit([display, pbuffer] {
        EGL_DestroySurface(display, pbuffer);
    });
    if (!EGL_BindTexImage(display, pbuffer, EGL_BACK_BUFFER))
        return makeUnexpected(GraphicsContextGLVideoUploadOutcome::PbufferFailed);

    copy(static_cast<GCGLuint>(sourceTexture));

    EGL_ReleaseTexImage(display, pbuffer, EGL_BACK_BUFFER);
    // Submit the copy, so that the GPU stops using the video frame's surface soon. Releasing the
    // pbuffer doesn't submit the work, and the next submission may be much later.
    GL_Flush();
    if (GL_GetError() != GL_NO_ERROR) {
        // Drain the rest of the errors, with an arbitrary limit in case of a driver bug.
        for (unsigned i = 0; i < 100 && GL_GetError() != GL_NO_ERROR; ++i) { }
        return makeUnexpected(GraphicsContextGLVideoUploadOutcome::CopyFailed);
    }
    return { };
}

bool GraphicsContextGLCocoa::copyTextureFromVideoFrame(VideoFrame& videoFrame, PlatformGLObject texture, GCGLenum target, GCGLint level, GCGLenum internalFormat, GCGLenum type, bool unpackFlipY, bool unpackPremultiplyAlpha)
{
    RefPtr videoFrameCV = videoFrame.asVideoFrameCV();
    if (!videoFrameCV) {
        ASSERT_NOT_REACHED(); // Programming error.
        recordVideoUploadForTesting(VideoUploadOutcome::Unsupported, 0);
        return false;
    }
    auto pixelFormat = videoFrameCV->pixelFormat();
    auto source = yuvVideoFrameSource(*videoFrameCV);
    if (!source) {
        recordVideoUploadForTesting(source.error(), pixelFormat);
        return false;
    }

    VideoTextureContent content { source->surface, IOSurfaceGetID(source->surface.get()), IOSurfaceGetSeed(source->surface.get()), target, level, internalFormat, type, source->orientation, unpackFlipY, unpackPremultiplyAlpha };
    auto it = m_knownVideoTextureContent.find(texture);
    if (it != m_knownVideoTextureContent.end() && it->value == content) {
        // If the texture hasn't been modified since the last time we copied to it, and the
        // image hasn't been modified since the last time it was copied, this is a no-op.
        recordVideoUploadForTesting(VideoUploadOutcome::Cached, pixelFormat);
        return true;
    }
    // A failed copy may have modified the texture.
    m_knownVideoTextureContent.remove(texture);

    if (!makeContextCurrent()) {
        recordVideoUploadForTesting(VideoUploadOutcome::ContextLost, pixelFormat);
        return false;
    }
    if (!isExtensionEnabledImpl("GL_CHROMIUM_copy_texture"_s)) {
        recordVideoUploadForTesting(VideoUploadOutcome::Unsupported, pixelFormat);
        return false;
    }
    // Move the pending errors aside so that the copy errors can be identified.
    updateErrors();
    auto result = copyFromYUVVideoFrameSource(platformDisplay(), platformConfig(), *source, [&](GCGLuint sourceTexture) {
        GL_CopyTextureCHROMIUM(sourceTexture, 0, target, texture, level, internalFormat, type, unpackFlipY, unpackPremultiplyAlpha, GL_FALSE);
    });
    if (!result) {
        recordVideoUploadForTesting(result.error(), pixelFormat);
        return false;
    }
    m_knownVideoTextureContent.set(texture, WTF::move(content));
    recordVideoUploadForTesting(source->isConverted ? VideoUploadOutcome::Converted : VideoUploadOutcome::Direct, pixelFormat);
    return true;
}
#endif

}

#endif // ENABLE(WEBGL)
