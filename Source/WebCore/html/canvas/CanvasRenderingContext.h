/*
 * Copyright (C) 2009-2023 Apple Inc. All rights reserved.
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

#include "AnimationFrameRate.h"
#include "CanvasBase.h"
#include "GraphicsLayerContentsDisplayDelegate.h"
#include "ImageBuffer.h"
#include "GCObject.h"
#include "ScriptWrappable.h"
#include <wtf/CheckedRef.h>
#include <wtf/CurrentThread.h>
#include <wtf/Forward.h>
#include <wtf/Lock.h>
#include <wtf/Noncopyable.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/text/StringHash.h>

namespace WebCore {

class CSSStyleImageValue;
class CachedImage;
class CanvasPattern;
class ColorSpace;
class EventTarget;
class GraphicsLayer;
class HTMLCanvasElement;
class HTMLImageElement;
class HTMLVideoElement;
class ImageBitmap;
class NativeImage;
class PlaceholderRenderingContextSource;
class SVGImageElement;
class WebGLObject;
enum class PixelFormat : uint8_t;

class CanvasRenderingContext : public ScriptWrappable, public CanMakeWeakPtr<CanvasRenderingContext> {
    WTF_MAKE_NONCOPYABLE(CanvasRenderingContext);
    WTF_MAKE_TZONE_ALLOCATED(CanvasRenderingContext);
public:
    virtual ~CanvasRenderingContext();

    NODELETE static HashSet<CanvasRenderingContext*>& instances() WTF_REQUIRES_LOCK(instancesLock());
    NODELETE static Lock& instancesLock() WTF_RETURNS_LOCK(s_instancesLock);

    // Forward to the canvas. Not used by the JS wrappers ([GCPartOf=canvasEventTarget]), which hold the
    // canvas through a GCMember instead: a Ref to a context is a pin on an HTMLCanvasElement once elements
    // are GC allocated.
    NODELETE WEBCORE_EXPORT void ref() const;
    WEBCORE_EXPORT void deref() const;

    CanvasBase& canvasBase() const { return m_canvas; }

    // GC DOM (INTERFACE-CHANGES P4-XC). An HTMLCanvasElement's context is destroyed when the sweep reaches the canvas,
    // but the canvas's weak pointers, m_canvas among them, are null from the end of the GC that found it dead. Code that
    // reaches a context without going through its canvas (a static registry of contexts, a GPU process callback) must
    // check this first: such a context must not be ref()'d (that forwards to the dead canvas) nor used.
    bool canvasWasFoundDeadByGC() const { return !m_canvas.ptrAllowingHashTableEmptyValue(); }
    // Called by the canvas's GCTypeInfo when the GC finds it dead (HTMLCanvasElement::gcClearWeakPointersOfOwnedObjects()):
    // clears the weak pointers through which registries reach this context (Document::m_canvasContextsToPrepare,
    // Page::m_gpuCanvasesRequestingPacing, WebGL's restore timer task). World stopped, maybe a GC thread: plain stores only
    // (GCObject.h). A subclass with more such factories clears them too, after calling this.
    virtual void gcClearWeakPointersBecauseCanvasDied() const { gcClearWeakPtrFactories<CanMakeWeakPtr<CanvasRenderingContext>>(*this); }
    // The canvas as an EventTarget: an HTMLCanvasElement or an OffscreenCanvas. The owner of the JS wrapper
    // ([GCPartOf]). A CustomPaintCanvas is not an EventTarget, so this must not be called for a
    // PaintRenderingContext2D.
    EventTarget& canvasEventTarget() const;

    bool is2dBase() const { return is2d() || isOffscreen2d() || isPaint(); }
    bool is2d() const { return m_type == Type::CanvasElement2D; }
    bool isWebGL1() const { return m_type == Type::WebGL1; }
    bool isWebGL2() const { return m_type == Type::WebGL2; }
    bool isWebGL() const { return isWebGL1() || isWebGL2(); }
    bool isWebGPU() const { return m_type == Type::WebGPU; }
    bool isGPUBased() const { return isWebGPU() || isWebGL(); }
    bool isBitmapRenderer() const { return m_type == Type::BitmapRenderer; }
    bool isPlaceholder() const { return m_type == Type::Placeholder; }
    bool isOffscreen2d() const { return m_type == Type::Offscreen2D; }
    bool isPaint() const { return m_type == Type::Paint; }

    virtual void clearAccumulatedDirtyRect() { }

    // Called when the canvas size properties are assigned.
    // The canvas will already have the new size.
    virtual void didUpdateCanvasSizeProperties(bool sizeChanged) = 0;

    // Canvas 2DContext drawing buffer is the same as display buffer.
    // WebGL, WebGPU draws to drawing buffer. The draw buffer is then swapped to
    // display buffer during preparation and compositor composites the display buffer.
    // toDataURL and similar functions from JS execution reads the drawing buffer.
    // Web Inspector and similar reads from the engine reads both.
    enum class SurfaceBuffer : uint8_t {
        DrawingBuffer,
        DisplayBuffer,
        DisplayBufferForInspector,
    };

    // Draws the source buffer to the canvasBase().buffer().
    virtual RefPtr<ImageBuffer> surfaceBufferToImageBuffer(SurfaceBuffer) = 0;
    // Returns the contents of the source buffer as an image. The image is immutable, so it stays
    // valid after the context is drawn to again. Returns nullptr only if no image can be produced,
    // for example because the canvas has no contents or an allocation failed.
    virtual RefPtr<NativeImage> surfaceBufferToNativeImage(SurfaceBuffer) = 0;
    virtual bool isSurfaceBufferTransparentBlack(SurfaceBuffer) const = 0;
    virtual bool delegatesDisplay() const { return false; }
    virtual RefPtr<GraphicsLayerContentsDisplayDelegate> layerContentsDisplayDelegate();
    virtual void setContentsToLayer(GraphicsLayer&);
    virtual void clearContentsFromLayer() { }

    // Returns the drawing buffer and runs the compositing steps of transferToImageBitmap.
    virtual RefPtr<ImageBuffer> transferToImageBuffer();

#if ENABLE(OFFSCREEN_CANVAS)
    virtual bool commitToPlaceholder(PlaceholderRenderingContextSource&, const std::optional<IntRect>&) { return false; }
#if USE(COORDINATED_GRAPHICS)
    virtual bool hasDisplayBuffersForPlaceholder() const { return false; }
#endif
#endif

    bool hasActiveInspectorCanvasCallTracer() const { return m_hasActiveInspectorCanvasCallTracer; }
    void setHasActiveInspectorCanvasCallTracer(bool hasActiveInspectorCanvasCallTracer) { m_hasActiveInspectorCanvasCallTracer = hasActiveInspectorCanvasCallTracer; }

    // Returns true if there are pending deferred operations that might consume memory.
    virtual bool hasDeferredOperations() const { return false; }

    // Called periodically if needsFlush() was true when canvas change happened.
    virtual void flushDeferredOperations() { }

    virtual bool compositingResultsNeedUpdating() const { return false; }
    virtual bool hasFrameForPlaceholder() const { return true; }
    virtual bool needsPreparationForDisplay() const { return false; }
    // Swaps the current drawing buffer to display buffer.
    virtual void prepareForDisplay() { }

    virtual std::optional<FramesPerSecond> preferredRenderingUpdateFramesPerSecond() const { return std::nullopt; }

    virtual PixelFormat pixelFormat() const;
    virtual ColorSpace colorSpace() const;
    virtual bool isOpaque() const;
    NODELETE virtual bool willReadFrequently() const;
    virtual std::optional<RenderingMode> renderingModeForTesting() const { return std::nullopt; }

#if ENABLE(PIXEL_FORMAT_RGBA16F)
    virtual bool isHDR() const { return allowExtendedColorSpace(pixelFormat()) == AllowExtendedColorSpace::Yes; }
    virtual void setDynamicRangeLimit(PlatformDynamicRangeLimit) { };
    virtual RasterDrawingOptions drawingOptionsForDisplay() const { return { }; }
#endif
    virtual std::optional<double> getEffectiveDynamicRangeLimitValue() const { return std::nullopt; };

    void setIsInPreparationForDisplayOrFlush(bool flag) { m_isInPreparationForDisplayOrFlush = flag; }
    bool isInPreparationForDisplayOrFlush() const { return m_isInPreparationForDisplayOrFlush; }

    void updateMemoryCost(size_t newMemoryCost) const;
    NODELETE size_t memoryCost() const;
#if ENABLE(RESOURCE_USAGE)
    NODELETE size_t externalMemoryCost() const;
#endif
    uint32_t owningThreadUID() const { return m_owningThreadUID; }
    bool isContextThread() const { return m_owningThreadUID == currentThreadID(); }

protected:
    enum class Type : uint8_t {
        CanvasElement2D,
        Offscreen2D,
        Paint,
        BitmapRenderer,
        Placeholder,
        WebGL1,
        WebGL2,
        WebGPU,
    };

    explicit CanvasRenderingContext(CanvasBase&, Type);
    NODELETE bool taintsOrigin(const CanvasPattern*);
    bool taintsOrigin(const CanvasBase*);
    bool taintsOrigin(const HTMLImageElement*);
    bool taintsOrigin(const SVGImageElement*);
    bool taintsOrigin(const HTMLVideoElement*);
    bool taintsOrigin(const ImageBitmap*);
    bool taintsOrigin(const URL&);

    template<class T> void checkOrigin(const T* arg)
    {
        if (m_canvas->originClean() && taintsOrigin(arg))
            m_canvas->setOriginTainted();
    }
    void checkOrigin(const URL&);
    NODELETE void checkOrigin(const CSSStyleImageValue&);

    mutable std::atomic<size_t> m_memoryCost { 0 };

    bool m_isInPreparationForDisplayOrFlush { false };
    bool m_hasActiveInspectorCanvasCallTracer { false };

private:
    static Lock s_instancesLock;

    WeakRef<CanvasBase> m_canvas;
    const Type m_type;
    const uint32_t m_owningThreadUID;
};

} // namespace WebCore

#define SPECIALIZE_TYPE_TRAITS_CANVASRENDERINGCONTEXT(ToValueTypeName, predicate) \
SPECIALIZE_TYPE_TRAITS_BEGIN(ToValueTypeName) \
    static bool isType(const WebCore::CanvasRenderingContext& context) { return context.predicate; } \
SPECIALIZE_TYPE_TRAITS_END()
