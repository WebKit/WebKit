/*
 * Copyright (C) 2017 Apple Inc. All rights reserved.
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

#pragma once

#include <WebCore/CSSParserContext.h>
#include <WebCore/CanvasElementImage.h>
#include <WebCore/CanvasNoiseInjection.h>
#include <WebCore/FloatRect.h>
#include <WebCore/IntSize.h>
#include <WebCore/PixelBuffer.h>
#include <WebCore/TaskSource.h>
#include <atomic>
#include <wtf/AbstractRefCountedAndCanMakeWeakPtr.h>
#include <wtf/HashSet.h>
#include <wtf/WeakHashSet.h>

namespace WebCore {

class AffineTransform;
class CanvasBase;
class CanvasObserver;
class CanvasRenderingContext;
class Element;
class Event;
class GraphicsContext;
class Image;
class ImageBuffer;
class IntRect;
class NativeImage;
class ScriptExecutionContext;
class SecurityOrigin;
class WebCoreOpaqueRoot;

enum class ShouldApplyPostProcessingToDirtyRect : bool { No, Yes };

class CanvasDisplayBufferObserver : public AbstractRefCountedAndCanMakeWeakPtr<CanvasDisplayBufferObserver> {
public:
    virtual ~CanvasDisplayBufferObserver();

    virtual void canvasDisplayBufferPrepared(CanvasBase&) = 0;
};

class CanvasBase : public AbstractRefCountedAndCanMakeWeakPtr<CanvasBase> {
public:
    virtual ~CanvasBase();

    virtual bool isHTMLCanvasElement() const { return false; }
    virtual bool isOffscreenCanvas() const { return false; }
    virtual bool isCustomPaintCanvas() const { return false; }

    virtual unsigned width() const { return m_size.width(); }
    virtual unsigned height() const { return m_size.height(); }
    const IntSize& size() const LIFETIME_BOUND { return m_size; }
    virtual void setSizeForControllingContext(IntSize) = 0;

    WEBCORE_EXPORT RefPtr<ImageBuffer> makeRenderingResultsAvailable(ShouldApplyPostProcessingToDirtyRect = ShouldApplyPostProcessingToDirtyRect::Yes);
    RefPtr<ImageBuffer> createTransparentBlackImageBuffer() const;

    WEBCORE_EXPORT RefPtr<NativeImage> copyNativeImage() const;

    void setOriginClean() { m_originClean = true; }
    void setOriginTainted() { m_originClean = false; }
    bool originClean() const { return m_originClean; }

    virtual SecurityOrigin* securityOrigin() const { return nullptr; }
    ScriptExecutionContext* scriptExecutionContext() const { return canvasBaseScriptExecutionContext();  }

    virtual CanvasRenderingContext* renderingContext() const = 0;

    const CSSParserContext& cssParserContext() const;

    void addObserver(CanvasObserver&);
    void removeObserver(CanvasObserver&);
    NODELETE bool hasObserver(CanvasObserver&) const;
    void notifyObserversContentsWillChange(const FloatRect&);
    void notifyObserversCanvasResized();
    void notifyObserversCanvasDestroyed(); // Must be called in destruction before clearing m_context.
    void addDisplayBufferObserver(CanvasDisplayBufferObserver&);
    void removeDisplayBufferObserver(CanvasDisplayBufferObserver&);
    void notifyObserversCanvasDisplayBufferPrepared();
    bool hasDisplayBufferObservers() const { return !m_displayBufferObservers.computeIsEmpty(); }
    bool hasObservers() const { return !m_observers.computeIsEmpty(); }

    HashSet<Ref<Element>> cssCanvasClients() const;

    // Called before the canvas contents are updated, so that the observers and the pending
    // readback post-processing are notified of the area that is about to change.
    // !rect means caller knows the full canvas is invalidated previously.
    void willUpdateContents(const std::optional<FloatRect>& rect) { return willUpdateContents(rect, ShouldApplyPostProcessingToDirtyRect::Yes); }
    virtual void willUpdateContents(const std::optional<FloatRect>&, ShouldApplyPostProcessingToDirtyRect);

    // Whether a whole-canvas update with this option was notified and repeating it is a no-op until the canvas is next prepared for display.
    bool hasPendingEntireContentsUpdate(ShouldApplyPostProcessingToDirtyRect option) const { return m_pendingEntireContentsUpdate == option; }
    // Const because HTMLCanvasElement::copiedImage() const invalidates it when it creates the copied image.
    void clearPendingEntireContentsUpdate() const { m_pendingEntireContentsUpdate = std::nullopt; }

    bool hasActiveInspectorCanvasCallTracer() const;

    bool shouldAccelerate() const;

    NODELETE WEBCORE_EXPORT static void setMaxCanvasAreaForTesting(std::optional<size_t>);
    // The largest canvas area, in device pixels, that the platform allows.
    NODELETE WEBCORE_EXPORT static size_t maxCanvasArea();
    [[nodiscard]] bool validateArea() const;

    virtual FloatSize paintScaleFactor() const { return { 1, 1 }; }
    virtual ExceptionOr<CanvasElementSnapshot> drawableSourceSnapshot(const CanvasElementImageSource&) const = 0;
    virtual ExceptionOr<void> updateDrawableSourceGeometry(CanvasElementImageSource&&, const std::optional<TransformationMatrix>& canvasTransform, bool preserveHitTestOrder) = 0;

    virtual void queueTaskKeepingObjectAlive(TaskSource, Function<void(CanvasBase&)>&&) = 0;
    virtual void dispatchEvent(Event&) = 0;

    bool postProcessPixelBufferResults(PixelBuffer&) const;
    void recordLastFillText(const String&);

    void setNoiseInjectionSalt(NoiseInjectionHashSalt salt) { m_canvasNoiseHashSalt = salt; }
    bool havePendingCanvasNoiseInjection() const { return m_canvasNoiseInjection.haveDirtyRects(); }

    RefPtr<ImageBuffer> createImageForNoiseInjection() const;
    NODELETE bool shouldInjectNoiseBeforeReadback() const;

protected:
    explicit CanvasBase(IntSize, ScriptExecutionContext&);

    virtual ScriptExecutionContext* canvasBaseScriptExecutionContext() const = 0;
    virtual std::unique_ptr<CSSParserContext> createCSSParserContext() const = 0;

    void setSize(const IntSize&);

    String lastFillText() const { return m_lastFillText; }
    void addCanvasNeedingPreparationForDisplayOrFlush();
    void removeCanvasNeedingPreparationForDisplayOrFlush();
    void setPendingEntireContentsUpdate(ShouldApplyPostProcessingToDirtyRect);
    virtual void didChangeObservers() { }

private:
    mutable IntSize m_size;
    mutable std::unique_ptr<CSSParserContext> m_cssParserContext;

    String m_lastFillText;

    WeakHashSet<CanvasObserver> m_observers;
    WeakHashSet<CanvasDisplayBufferObserver> m_displayBufferObservers;

    CanvasNoiseInjection m_canvasNoiseInjection;
    Markable<NoiseInjectionHashSalt, IntegralMarkableTraits<NoiseInjectionHashSalt, std::numeric_limits<int64_t>::max()>> m_canvasNoiseHashSalt;

    bool m_originClean { true };
    mutable bool m_hasWarnedExceedsArea { false };
    mutable std::optional<ShouldApplyPostProcessingToDirtyRect> m_pendingEntireContentsUpdate;
#if ASSERT_ENABLED
    bool m_didNotifyObserversCanvasDestroyed { false };
#endif
};

NODELETE WebCoreOpaqueRoot root(CanvasBase*);


inline const CSSParserContext& CanvasBase::cssParserContext() const LIFETIME_BOUND
{
    if (!m_cssParserContext) [[unlikely]]
        m_cssParserContext = createCSSParserContext();
    return *m_cssParserContext;
}

} // namespace WebCore
