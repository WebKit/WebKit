/*
 * Copyright (C) 2017-2023 Apple Inc. All rights reserved.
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

#pragma once

#if ENABLE(OFFSCREEN_CANVAS)

#include <WebCore/ActiveDOMObject.h>
#include <WebCore/AffineTransform.h>
#include <WebCore/CanvasBase.h>
#include <WebCore/CanvasElementImage.h>
#include <WebCore/ContextDestructionObserver.h>
#include <WebCore/EventTarget.h>
#include <WebCore/EventTargetInterfaces.h>
#include <WebCore/IDLTypes.h>
#include <WebCore/ImageBuffer.h>
#include <WebCore/IntSize.h>
#include <WebCore/PlaceholderRenderingContextIdentifier.h>
#include <WebCore/ScriptWrappable.h>
#include <WebCore/WritingMode.h>
#include <wtf/Forward.h>
#include <wtf/Markable.h>
#include <wtf/RefCounted.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/ThreadSafeRefCounted.h>
#include <wtf/WeakPtr.h>
#include <wtf/text/WTFString.h>

#if ENABLE(WEBGL)
#include <WebCore/WebGLContextAttributes.h>
#endif

namespace WebCore {

class CanvasRenderingContext;
class DOMMatrix;
class DeferredPromise;
class GPU;
class GPUCanvasContext;
class HTMLCanvasElement;
class ImageBitmap;
class ImageBitmapRenderingContext;
class ImageData;
class OffscreenCanvasRenderingContext2D;
class VideoFrame;
class WebGL2RenderingContext;
class WebGLRenderingContext;
class WebGLRenderingContextBase;

template<typename> class ExceptionOr;

struct CanvasElementImageDefaultSize;
struct UpdateElementGeometryOptions;

using OffscreenRenderingContext = Variant<
#if ENABLE(WEBGL)
    Ref<WebGLRenderingContext>,
    Ref<WebGL2RenderingContext>,
#endif
#if ENABLE(WEBGPU)
    Ref<GPUCanvasContext>,
#endif

    Ref<ImageBitmapRenderingContext>,
    Ref<OffscreenCanvasRenderingContext2D>
>;

class PlaceholderRenderingContext;
class PlaceholderRenderingContextSource;

class DetachedOffscreenCanvas {
    WTF_MAKE_TZONE_ALLOCATED_EXPORT(DetachedOffscreenCanvas, WEBCORE_EXPORT);
    WTF_MAKE_NONCOPYABLE(DetachedOffscreenCanvas);
    friend class OffscreenCanvas;

public:
    DetachedOffscreenCanvas(const IntSize&, bool originClean, RefPtr<PlaceholderRenderingContextSource>&&, String&& inheritedLanguage, TextDirection inheritedDirection);
    // Decoded after crossing a process boundary, where only the placeholder's identity can travel.
    WEBCORE_EXPORT DetachedOffscreenCanvas(const IntSize&, bool originClean, std::optional<RemotePlaceholderRenderingContextIdentifier>, String&& inheritedLanguage, TextDirection inheritedDirection);
    WEBCORE_EXPORT DetachedOffscreenCanvas(DetachedOffscreenCanvas&&);
    WEBCORE_EXPORT DetachedOffscreenCanvas& operator=(DetachedOffscreenCanvas&&);
    WEBCORE_EXPORT ~DetachedOffscreenCanvas();

    std::unique_ptr<DetachedOffscreenCanvas> clone() const;

    const IntSize& size() const LIFETIME_BOUND { return m_size; }
    bool originClean() const { return m_originClean; }
    WEBCORE_EXPORT std::optional<RemotePlaceholderRenderingContextIdentifier> placeholderIdentifier() const;
    const String& inheritedLanguage() const LIFETIME_BOUND { return m_inheritedLanguage; }
    TextDirection inheritedDirection() const { return m_inheritedDirection; }

private:
    RefPtr<PlaceholderRenderingContextSource> takePlaceholderSource(ScriptExecutionContext&);

    // Null when the canvas has no placeholder.
    Variant<RefPtr<PlaceholderRenderingContextSource>, RemotePlaceholderRenderingContextIdentifier> m_placeholder;
    IntSize m_size;
    bool m_originClean;
    String m_inheritedLanguage;
    TextDirection m_inheritedDirection;
};

class OffscreenCanvas final : public ActiveDOMObject, public CanvasBase, public RefCounted<OffscreenCanvas>, public EventTarget {
    WTF_MAKE_TZONE_ALLOCATED_EXPORT(OffscreenCanvas, WEBCORE_EXPORT);
public:
    struct ImageEncodeOptions {
        String type = "image/png"_s;
        double quality = 1.0;
    };

    enum class RenderingContextType {
        _2d,
        Webgl,
        Webgl2,
        Bitmaprenderer,
        Webgpu
    };

    static bool enabledForContext(ScriptExecutionContext&);

    static Ref<OffscreenCanvas> create(ScriptExecutionContext&, unsigned width, unsigned height);
    static Ref<OffscreenCanvas> create(ScriptExecutionContext&, std::unique_ptr<DetachedOffscreenCanvas>&&);
    static Ref<OffscreenCanvas> create(ScriptExecutionContext&, PlaceholderRenderingContext&);
    WEBCORE_EXPORT virtual ~OffscreenCanvas();

    // ContextDestructionObserver.
    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }
    USING_CAN_MAKE_WEAKPTR(EventTarget);

    void setWidth(unsigned);
    void setHeight(unsigned);
    void setSizeForControllingContext(IntSize) final;

    ExceptionOr<void> updateElementGeometry(const CanvasElementImageSource&, std::optional<UpdateElementGeometryOptions>);
    ExceptionOr<void> clearElementGeometry(const CanvasElementImageSource&);
    ExceptionOr<CanvasElementImageDefaultSize> getElementImageDefaultSize(const CanvasElementImageSource&);

    // The canvas element this OffscreenCanvas was transferred from, whose ElementImages it can draw.
    std::optional<NodeIdentifier> placeholderCanvasIdentifier() const { return m_placeholderCanvasIdentifier; }

    CanvasRenderingContext* renderingContext() const LIFETIME_BOUND final { return m_context.get(); }

    std::unique_ptr<CSSParserContext> createCSSParserContext() const final;

    ExceptionOr<std::optional<OffscreenRenderingContext>> getContext(JSC::JSGlobalObject&, RenderingContextType, JSC::JSValue options);
    ExceptionOr<Ref<ImageBitmap>> transferToImageBitmap();
    void convertToBlob(ImageEncodeOptions&&, Ref<DeferredPromise>&&);
#if ENABLE(MEDIA_STREAM) || ENABLE(WEB_CODECS)
    // Returns the context drawing buffer as a VideoFrame.
    RefPtr<VideoFrame> toVideoFrame();
#endif

    void willUpdateContents(const std::optional<FloatRect>&, ShouldApplyPostProcessingToDirtyRect) final;

    SecurityOrigin* securityOrigin() const final;

    NODELETE bool canDetach() const;
    std::unique_ptr<DetachedOffscreenCanvas> detach();

    void commitToPlaceholderCanvas();

    void queueTaskKeepingObjectAlive(TaskSource, Function<void(CanvasBase&)>&&) final;
    void dispatchEvent(Event&) final;
    bool isDetached() const { return m_detached; };

    // https://html.spec.whatwg.org/multipage/canvas.html#offscreencanvas-inherited-lang
    const AtomString& inheritedLanguage() const LIFETIME_BOUND { return m_inheritedLanguage; }
    // https://html.spec.whatwg.org/multipage/canvas.html#offscreencanvas-inherited-direction
    TextDirection inheritedDirection() const { return m_inheritedDirection; }

private:
    OffscreenCanvas(ScriptExecutionContext&, IntSize, RefPtr<PlaceholderRenderingContextSource>&&);

    // ActiveDOMObject.
    bool virtualHasPendingActivity() const final;

    // EventTarget.
    void eventListenersDidChange() final;

    bool isOffscreenCanvas() const final { return true; }

    ScriptExecutionContext* scriptExecutionContext() const final;
    ScriptExecutionContext* canvasBaseScriptExecutionContext() const final;

    enum EventTargetInterfaceType eventTargetInterface() const final { return EventTargetInterfaceType::OffscreenCanvas; }
    void refEventTarget() final { RefCounted::ref(); }
    void derefEventTarget() final { RefCounted::deref(); }

    void didUpdateSizeProperties(bool sizeChanged);

    void scheduleCommitToPlaceholderCanvas();

    std::unique_ptr<CanvasRenderingContext> m_context;
    RefPtr<PlaceholderRenderingContextSource> m_placeholderSource;
    // FIXME: Carry this through DetachedOffscreenCanvas once ElementImage can be transferred to workers.
    Markable<NodeIdentifier> m_placeholderCanvasIdentifier;
    AtomString m_inheritedLanguage;
    TextDirection m_inheritedDirection { TextDirection::LTR };
    bool m_detached { false };
    bool m_hasScheduledCommit { false };
#if USE(COORDINATED_GRAPHICS)
    std::optional<IntRect> m_dirtyRectSinceCommit;
#endif
#if ENABLE(WEBGL)
    bool m_hasRelevantWebGLEventListener { false };
#endif
};

}

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::OffscreenCanvas)
    static bool isType(const WebCore::CanvasBase& base) { return base.isOffscreenCanvas(); }
    static bool isType(const WebCore::EventTarget& target) { return target.eventTargetInterface() == WebCore::EventTargetInterfaceType::OffscreenCanvas; }
SPECIALIZE_TYPE_TRAITS_END()

#endif
