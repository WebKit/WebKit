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

#include "config.h"
#include "CanvasRenderingContext.h"

#include "CachedImage.h"
#include "CanvasImageSource+OriginClean.h"
#include "CanvasPattern.h"
#include "ColorSpace.h"
#include "GraphicsLayer.h"
#include "GraphicsLayerContentsDisplayDelegate.h"
#include "HTMLCanvasElement.h"
#include "HTMLImageElement.h"
#include "HTMLVideoElement.h"
#include "Image.h"
#include "ImageBitmap.h"
#include "InspectorInstrumentation.h"
#include "OffscreenCanvas.h"
#include <JavaScriptCore/HeapInlines.h>
#include "OriginAccessPatterns.h"
#include "PixelFormat.h"
#include "SVGImageElement.h"
#include "ScriptWrappableInlines.h"
#include "SecurityOrigin.h"
#include <wtf/HashSet.h>
#include <wtf/Lock.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/URL.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(CanvasRenderingContext);

Lock CanvasRenderingContext::s_instancesLock;

HashSet<CanvasRenderingContext*>& CanvasRenderingContext::instances()
{
    SUPPRESS_UNTRACED_GC_MEMBER static NeverDestroyed<HashSet<CanvasRenderingContext*>> instances;
    return instances;
}

Lock& CanvasRenderingContext::instancesLock()
{
    return s_instancesLock;
}

CanvasRenderingContext::CanvasRenderingContext(CanvasBase& canvas, Type type)
    : m_canvas(canvas)
    , m_type(type)
    , m_owningThreadUID(currentThreadID())
{
    Locker locker { instancesLock() };
    instances().add(this);
}

CanvasRenderingContext::~CanvasRenderingContext()
{
    Locker locker { instancesLock() };
    ASSERT(instances().contains(this));
    instances().remove(this);
}

void CanvasRenderingContext::ref() const
{
    m_canvas->ref();
}

void CanvasRenderingContext::deref() const
{
    m_canvas->deref();
}

bool isGCAllocatedCanvasRenderingContext(const CanvasRenderingContext& context)
{
    return is<HTMLCanvasElement>(context.canvasBase());
}

JSC::JSCell* gcCellForCanvasRenderingContext(const CanvasRenderingContext& context)
{
    return gcCell(downcast<HTMLCanvasElement>(context.canvasBase()));
}

void refNonGCCanvasRenderingContext(CanvasRenderingContext& context)
{
    ASSERT(!is<HTMLCanvasElement>(context.canvasBase()));
    context.ref();
}

void derefNonGCCanvasRenderingContext(CanvasRenderingContext& context)
{
    ASSERT(!is<HTMLCanvasElement>(context.canvasBase()));
    context.deref();
}

EventTarget& CanvasRenderingContext::canvasEventTarget() const
{
    if (auto* element = dynamicDowncast<HTMLCanvasElement>(m_canvas))
        return *element;
#if ENABLE(OFFSCREEN_CANVAS)
    if (auto* offscreenCanvas = dynamicDowncast<OffscreenCanvas>(m_canvas))
        return *offscreenCanvas;
#endif
    RELEASE_ASSERT_NOT_REACHED();
}

RefPtr<GraphicsLayerContentsDisplayDelegate> CanvasRenderingContext::layerContentsDisplayDelegate()
{
    return nullptr;
}

void CanvasRenderingContext::setContentsToLayer(GraphicsLayer& layer)
{
    layer.setContentsDisplayDelegate(layerContentsDisplayDelegate(), GraphicsLayer::ContentsLayerPurpose::Canvas);
}

RefPtr<ImageBuffer> CanvasRenderingContext::transferToImageBuffer()
{
    ASSERT_NOT_REACHED(); // Implemented and called only for offscreen capable contexts.
    return nullptr;
}

PixelFormat CanvasRenderingContext::pixelFormat() const
{
    return PixelFormat::BGRA8;
}

bool CanvasRenderingContext::isOpaque() const
{
    return pixelFormatIsOpaque(pixelFormat());
}

ColorSpace CanvasRenderingContext::colorSpace() const
{
    return ColorSpace::SRGB();
}

bool CanvasRenderingContext::willReadFrequently() const
{
    return false;
}

bool CanvasRenderingContext::taintsOrigin(const CanvasPattern* pattern)
{
    return pattern && !pattern->originClean();
}

bool CanvasRenderingContext::taintsOrigin(const Filter* filter)
{
    return filter && filter->renderingTaintsOrigin();
}

bool CanvasRenderingContext::taintsOrigin(const CanvasBase* sourceCanvas)
{
    return sourceCanvas && !isOriginClean(*sourceCanvas, *protect(protect(m_canvas)->securityOrigin()));
}

bool CanvasRenderingContext::taintsOrigin(const HTMLImageElement* element)
{
    return element && !isOriginClean(*element, *protect(protect(m_canvas)->securityOrigin()));
}

bool CanvasRenderingContext::taintsOrigin(const SVGImageElement* element)
{
    return element && !isOriginClean(*element, *protect(protect(m_canvas)->securityOrigin()));
}

bool CanvasRenderingContext::taintsOrigin(const HTMLVideoElement* video)
{
#if ENABLE(VIDEO)
    return video && !isOriginClean(*video, *protect(protect(m_canvas)->securityOrigin()));
#else
    UNUSED_PARAM(video);
    return false;
#endif
}

bool CanvasRenderingContext::taintsOrigin(const ImageBitmap* imageBitmap)
{
    return imageBitmap && !isOriginClean(*imageBitmap, *protect(protect(m_canvas)->securityOrigin()));
}

bool CanvasRenderingContext::taintsOrigin(const URL& url)
{
    return !url.protocolIsData() && !protect(protect(m_canvas)->securityOrigin())->canRequest(url, OriginAccessPatternsForWebProcess::singleton());
}

void CanvasRenderingContext::checkOrigin(const URL& url)
{
    if (m_canvas->originClean() && taintsOrigin(url))
        m_canvas->setOriginTainted();
}

void CanvasRenderingContext::checkOrigin(const CSSStyleImageValue&)
{
    m_canvas->setOriginTainted();
}

void CanvasRenderingContext::updateMemoryCost(size_t newMemoryCost) const
{
    size_t oldMemoryCost = m_memoryCost.load(std::memory_order_relaxed);
    m_memoryCost.store(newMemoryCost, std::memory_order_relaxed);
    if (canvasWasFoundDeadByGC())
        return;
    if (newMemoryCost > oldMemoryCost) {
        if (RefPtr scriptExecutionContext = protect(canvasBase())->scriptExecutionContext()) {
            JSC::JSLockHolder lock(scriptExecutionContext->vm());
            scriptExecutionContext->vm().heap.reportExtraMemoryAllocated(static_cast<JSCell*>(nullptr), newMemoryCost - oldMemoryCost);
        }
    }
    if (oldMemoryCost != newMemoryCost)
        InspectorInstrumentation::didChangeCanvasMemory(*this);
}

size_t CanvasRenderingContext::memoryCost() const
{
    // May be called from GC threads.
    return m_memoryCost.load(std::memory_order_relaxed);
}

#if ENABLE(RESOURCE_USAGE)
size_t CanvasRenderingContext::externalMemoryCost() const
{
    // For the purposes of Web Inspector, external memory means memory reported as 1) being traceable from JS objects, i.e. GC owned memory
    // 2) not allocated from "Page" category, e.g. from bmalloc.
    // Report the same value until we have implementations that differ.
    return memoryCost();
}
#endif

} // namespace WebCore
