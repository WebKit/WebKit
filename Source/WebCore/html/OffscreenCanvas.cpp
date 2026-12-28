/*
 * Copyright (C) 2017-2025 Apple Inc. All rights reserved.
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
#include "OffscreenCanvas.h"

#if ENABLE(OFFSCREEN_CANVAS)

#include "CSSValuePool.h"
#include "CanvasElementGeometryUpdateEvent.h"
#include "CanvasRenderingContext.h"
#include "ContextDestructionObserverInlines.h"
#include "Chrome.h"
#include "DOMMatrix.h"
#include "Document.h"
#include "EventDispatcher.h"
#include "EventNames.h"
#include "GPU.h"
#include "GPUCanvasContext.h"
#include "GraphicsLayerContentsDisplayDelegate.h"
#include "HTMLCanvasElement.h"
#include "ImageBitmap.h"
#include "ImageBitmapRenderingContext.h"
#include "ImageData.h"
#include "ImageUtilities.h"
#include "JSBlob.h"
#include "JSDOMConvertDictionary.h"
#include "JSDOMConvertInterface.h"
#include "JSDOMPromiseDeferred.h"
#include "MIMETypeRegistry.h"
#include "OffscreenCanvasRenderingContext2D.h"
#include "Page.h"
#include "PixelBuffer.h"
#include "PlaceholderRenderingContext.h"
#include "ScriptTrackingPrivacyCategory.h"
#include "UpdateElementGeometryOptions.h"
#include "VideoFrame.h"
#include "WorkerClient.h"
#include "WorkerGlobalScope.h"
#include "WorkerNavigator.h"
#include <JavaScriptCore/HeapCellInlines.h>
#include <JavaScriptCore/JSCJSValueInlines.h>
#include <wtf/TZoneMallocInlines.h>

#if ENABLE(WEBGL)
#include "Settings.h"
#include "WebGLRenderingContext.h"
#include "WebGL2RenderingContext.h"
#endif // ENABLE(WEBGL)

#if HAVE(WEBGPU_IMPLEMENTATION)
#include "LocalDOMWindow.h"
#include "Navigator.h"
#endif

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(DetachedOffscreenCanvas);
WTF_MAKE_TZONE_ALLOCATED_IMPL(OffscreenCanvas);

DetachedOffscreenCanvas::DetachedOffscreenCanvas(const IntSize& size, bool originClean, RefPtr<PlaceholderRenderingContextSource>&& placeholderSource, String&& inheritedLanguage, TextDirection inheritedDirection)
    : m_placeholderSource(WTF::move(placeholderSource))
    , m_size(size)
    , m_originClean(originClean)
    , m_inheritedLanguage(WTF::move(inheritedLanguage))
    , m_inheritedDirection(inheritedDirection)
{
}

DetachedOffscreenCanvas::~DetachedOffscreenCanvas() = default;

std::unique_ptr<DetachedOffscreenCanvas> DetachedOffscreenCanvas::clone() const
{
    return makeUnique<DetachedOffscreenCanvas>(m_size, m_originClean, RefPtr { m_placeholderSource }, String { m_inheritedLanguage }, m_inheritedDirection);
}

RefPtr<PlaceholderRenderingContextSource> DetachedOffscreenCanvas::takePlaceholderSource()
{
    return WTF::move(m_placeholderSource);
}

bool OffscreenCanvas::enabledForContext(ScriptExecutionContext& context)
{
    UNUSED_PARAM(context);

#if ENABLE(OFFSCREEN_CANVAS_IN_WORKERS)
    if (context.isWorkerGlobalScope())
        return context.settingsValues().offscreenCanvasInWorkersEnabled;
#endif

    ASSERT(context.isDocument());
    return true;
}

Ref<OffscreenCanvas> OffscreenCanvas::create(ScriptExecutionContext& scriptExecutionContext, unsigned width, unsigned height)
{
    auto canvas = adoptRef(*new OffscreenCanvas(scriptExecutionContext, { static_cast<int>(width), static_cast<int>(height) }, nullptr));
    if (RefPtr document = dynamicDowncast<Document>(scriptExecutionContext)) {
        if (RefPtr documentElement = document->documentElement()) {
            canvas->m_inheritedLanguage = documentElement->effectiveLang();
            canvas->m_inheritedDirection = documentElement->effectiveTextDirection();
        }
    }
    canvas->suspendIfNeeded();
    return canvas;
}

Ref<OffscreenCanvas> OffscreenCanvas::create(ScriptExecutionContext& scriptExecutionContext, std::unique_ptr<DetachedOffscreenCanvas>&& detachedCanvas)
{
    Ref<OffscreenCanvas> clone = adoptRef(*new OffscreenCanvas(scriptExecutionContext, detachedCanvas->size(), detachedCanvas->takePlaceholderSource()));
    if (!detachedCanvas->originClean())
        clone->setOriginTainted();
    clone->m_inheritedLanguage = AtomString { detachedCanvas->inheritedLanguage() };
    clone->m_inheritedDirection = detachedCanvas->inheritedDirection();
    clone->suspendIfNeeded();
    return clone;
}

Ref<OffscreenCanvas> OffscreenCanvas::create(ScriptExecutionContext& scriptExecutionContext, PlaceholderRenderingContext& placeholder)
{
    Ref offscreen = adoptRef(*new OffscreenCanvas(scriptExecutionContext, placeholder.size(), PlaceholderRenderingContextSource::create(placeholder)));
    Ref canvas = placeholder.canvas();
    offscreen->m_placeholderCanvasIdentifier = canvas->nodeIdentifier();
    offscreen->m_inheritedLanguage = canvas->effectiveLang();
    offscreen->m_inheritedDirection = canvas->effectiveTextDirection();
    offscreen->suspendIfNeeded();
    return offscreen;
}

OffscreenCanvas::OffscreenCanvas(ScriptExecutionContext& scriptExecutionContext, IntSize size, RefPtr<PlaceholderRenderingContextSource>&& placeholderSource)
    : ActiveDOMObject(&scriptExecutionContext)
    , CanvasBase(WTF::move(size), scriptExecutionContext)
    , m_placeholderSource(WTF::move(placeholderSource))
{
    if (RefPtr source = m_placeholderSource) {
        source->setRecommitHandler([weakThis = WeakPtr { *this }, contextIdentifier = scriptExecutionContext.identifier()] {
            ScriptExecutionContext::postTaskTo(contextIdentifier, [weakThis](ScriptExecutionContext&) {
                if (RefPtr canvas = weakThis.get())
                    canvas->scheduleCommitToPlaceholderCanvas();
            });
        });
    }
}

OffscreenCanvas::~OffscreenCanvas()
{
    notifyObserversCanvasDestroyed();
    removeCanvasNeedingPreparationForDisplayOrFlush();
}

void OffscreenCanvas::setWidth(unsigned newWidth)
{
    if (m_detached)
        return;
    IntSize newSize(newWidth, height());
    bool sizeChanged = newSize != size();
    if (sizeChanged)
        setSize(newSize);
    didUpdateSizeProperties(sizeChanged);
}

void OffscreenCanvas::setHeight(unsigned newHeight)
{
    if (m_detached)
        return;
    IntSize newSize(width(), newHeight);
    bool sizeChanged = newSize != size();
    if (sizeChanged)
        setSize(newSize);
    didUpdateSizeProperties(sizeChanged);
}

void OffscreenCanvas::setSizeForControllingContext(IntSize newSize)
{
    // Controlling context size change semantics are different to width, height assignment.
    if (size() == newSize)
        return;
    setSize(newSize);
    didUpdateSizeProperties(true);
}

void OffscreenCanvas::didUpdateSizeProperties(bool sizeChanged)
{
#if USE(COORDINATED_GRAPHICS)
    m_dirtyRectSinceCommit = std::nullopt;
#endif
    if (m_context)
        protect(m_context.get())->didUpdateCanvasSizeProperties(sizeChanged);
    notifyObserversCanvasResized();
    scheduleCommitToPlaceholderCanvas();
}

ExceptionOr<CanvasElementSnapshot> OffscreenCanvas::drawableSourceSnapshot(const CanvasElementImageSource& source) const
{
    return WTF::switchOn(source,
        [&](const Ref<Element>&) -> ExceptionOr<CanvasElementSnapshot> {
            return Exception { ExceptionCode::InvalidStateError, "Element cannot be drawn into an OffscreenCanvas."_s };
        },
        [&](const Ref<CanvasElementImage>& elementImage) -> ExceptionOr<CanvasElementSnapshot> {
            auto canavsElementIdentifier = elementImage->canavsElementIdentifier();
            if (!canavsElementIdentifier)
                return Exception { ExceptionCode::InvalidStateError, "ElementImage has been closed."_s };
            if (canavsElementIdentifier != m_placeholderCanvasIdentifier)
                return Exception { ExceptionCode::InvalidStateError, "ElementImage was captured from a different canvas."_s };
            if (auto snapshot = elementImage->snapshot())
                return WTF::move(*snapshot);
            return Exception { ExceptionCode::InvalidStateError, "ElementImage has been closed."_s };
        }
    );
}

void OffscreenCanvas::appendPendingUpdateElementGeometry(NodeIdentifier elementIdentifier, std::optional<PendingUpdateElementGeometryOptions>&& options)
{
    m_pendingUpdateElementGeometryList.append({ elementIdentifier, WTF::move(options) });
    if (m_pendingUpdateElementGeometryList.size() > 1)
        return;

    queueTaskKeepingObjectAlive(TaskSource::DOMManipulation, [](CanvasBase& canvasBase) {
        RefPtr offscreenCanvas = dynamicDowncast<OffscreenCanvas>(canvasBase);
        if (!offscreenCanvas)
            return;

        const auto pendingUpdateElementGeometryList = std::exchange(offscreenCanvas->m_pendingUpdateElementGeometryList, { });

        if (!offscreenCanvas->m_placeholderCanvasIdentifier)
            return;

        RefPtr canvasElement = dynamicDowncast<HTMLCanvasElement>(Node::fromIdentifier(*offscreenCanvas->m_placeholderCanvasIdentifier));
        if (!canvasElement)
            return;

        auto performPendingUpdateElementGeometry = [&](Ref<Element>&& element, const std::optional<PendingUpdateElementGeometryOptions>& options) -> ExceptionOr<void> {
            if (!element->isCanvasDrawableIntoCanvas(*canvasElement))
                return Exception { ExceptionCode::InvalidStateError };
            if (options)
                return canvasElement->updateElementGeometry(WTF::move(element), options->canvasTransform, options->preserveHitTestOrder);
            return canvasElement->clearElementGeometry(WTF::move(element));
        };

        auto dispatchElementGeometryUpdateEvent = [&](Vector<Ref<Element>>&& updatedElements) {
            if (updatedElements.isEmpty())
                return;
            CanvasElementGeometryUpdateEvent::Init init;
            init.elements = WTF::move(updatedElements);
            canvasElement->dispatchEvent(CanvasElementGeometryUpdateEvent::create(eventNames().elementgeometryupdateEvent, WTF::move(init), Event::IsTrusted::Yes));
        };

        Vector<Ref<Element>> updatedElements;

        for (auto& [identifier, options] : pendingUpdateElementGeometryList) {
            RefPtr element = dynamicDowncast<Element>(Node::fromIdentifier(identifier));
            if (!element)
                continue;

            auto result = performPendingUpdateElementGeometry(Ref { *element }, options);
            if (result.hasException())
                continue;

            updatedElements.appendIfNotContains(element.releaseNonNull());
        }

        dispatchElementGeometryUpdateEvent(WTF::move(updatedElements));
    });
}

ExceptionOr<void> OffscreenCanvas::appendPendingUpdateElementGeometry(const CanvasElementImageSource& source, std::optional<PendingUpdateElementGeometryOptions>&& options)
{
    if (!m_placeholderCanvasIdentifier)
        return Exception { ExceptionCode::InvalidStateError, "OffscreenCanvas has no placeholder canvas element."_s };

    return WTF::switchOn(source,
        [&](const Ref<Element>& element) -> ExceptionOr<void> {
            RefPtr canvasElement = dynamicDowncast<HTMLCanvasElement>(Node::fromIdentifier(*m_placeholderCanvasIdentifier));
            if (!canvasElement)
                return Exception { ExceptionCode::InvalidStateError, "Canvas is disconnected."_s };
            if (!element->isCanvasDrawableIntoCanvas(*canvasElement))
                return Exception { ExceptionCode::InvalidStateError, "Element is not canvas drawable."_s };
            appendPendingUpdateElementGeometry(element->nodeIdentifier(), WTF::move(options));
            return { };
        },
        [&](const Ref<CanvasElementImage>& elementImage) -> ExceptionOr<void> {
            auto elementIdentifier = elementImage->elementIdentifier();
            if (!elementIdentifier)
                return Exception { ExceptionCode::InvalidStateError, "ElementImage has been closed."_s };
            auto canavsElementIdentifier = elementImage->canavsElementIdentifier();
            if (!canavsElementIdentifier)
                return Exception { ExceptionCode::InvalidStateError, "ElementImage has been closed."_s };
            if (canavsElementIdentifier != m_placeholderCanvasIdentifier)
                return Exception { ExceptionCode::InvalidStateError, "ElementImage was captured from a different canvas."_s };
            appendPendingUpdateElementGeometry(*elementIdentifier, WTF::move(options));
            return { };
        }
    );
}

ExceptionOr<void> OffscreenCanvas::updateDrawableSourceGeometry(CanvasElementImageSource&& source, const std::optional<TransformationMatrix>& canvasTransform, bool preserveHitTestOrder)
{
    return appendPendingUpdateElementGeometry(source, PendingUpdateElementGeometryOptions {
        .canvasTransform = canvasTransform,
        .preserveHitTestOrder = preserveHitTestOrder
    });
}

ExceptionOr<void> OffscreenCanvas::updateElementGeometry(const CanvasElementImageSource& source, const UpdateElementGeometryOptions& options)
{
    auto canvasTransform = options.canvasTransformationMatrix();
    if (canvasTransform.hasException())
        return canvasTransform.releaseException();

    return appendPendingUpdateElementGeometry(source, PendingUpdateElementGeometryOptions {
        .canvasTransform = canvasTransform.releaseReturnValue(),
        .preserveHitTestOrder = options.preserveHitTestOrder
    });
}

ExceptionOr<void> OffscreenCanvas::clearElementGeometry(const CanvasElementImageSource& source)
{
    return appendPendingUpdateElementGeometry(source, std::nullopt);
}

ExceptionOr<std::optional<OffscreenRenderingContext>> OffscreenCanvas::getContext(JSC::JSGlobalObject& state, RenderingContextType contextType, JSC::JSValue options)
{
    if (!options.isObject())
        options = JSC::jsNull();

    switch (contextType) {
    case RenderingContextType::_2d: {
        auto scope = DECLARE_THROW_SCOPE(state.vm());

        auto settings = convert<IDLDictionary<CanvasRenderingContext2DSettings>>(state, options);
        if (settings.hasException(scope)) [[unlikely]]
            return Exception { ExceptionCode::ExistingExceptionError };
        if (RefPtr context = scriptExecutionContext(); context && !isPredefinedColorSpaceEnabled(settings.returnValue().colorSpace, *context))
            return unsupportedPredefinedColorSpaceException();

        if (m_detached)
            return Exception { ExceptionCode::InvalidStateError };
        if (!m_context)
            m_context = OffscreenCanvasRenderingContext2D::create(*this, settings.releaseReturnValue());
        if (RefPtr context = dynamicDowncast<OffscreenCanvasRenderingContext2D>(m_context.get()))
            return { { context.releaseNonNull() } };
        return { { std::nullopt } };
    }
    case RenderingContextType::Bitmaprenderer: {
        auto scope = DECLARE_THROW_SCOPE(state.vm());

        auto settings = convert<IDLDictionary<ImageBitmapRenderingContextSettings>>(state, options);
        if (settings.hasException(scope)) [[unlikely]]
            return Exception { ExceptionCode::ExistingExceptionError };

        if (m_detached)
            return Exception { ExceptionCode::InvalidStateError };
        if (!m_context) {
            m_context = ImageBitmapRenderingContext::create(*this, settings.releaseReturnValue());
            protect(downcast<ImageBitmapRenderingContext>(m_context))->transferFromImageBitmap(nullptr);
        }
        if (RefPtr context = dynamicDowncast<ImageBitmapRenderingContext>(m_context.get()))
            return { { context.releaseNonNull() } };
        return { { std::nullopt } };
    }
    case RenderingContextType::Webgpu: {
        if (m_detached)
            return Exception { ExceptionCode::InvalidStateError };
#if HAVE(WEBGPU_IMPLEMENTATION)
        if (!m_context) {
            auto scope = DECLARE_THROW_SCOPE(state.vm());
            RETURN_IF_EXCEPTION(scope, Exception { ExceptionCode::ExistingExceptionError });
            Ref scriptExecutionContext = *this->scriptExecutionContext();
            if (RefPtr globalScope = dynamicDowncast<WorkerGlobalScope>(scriptExecutionContext)) {
                if (RefPtr gpu = protect(globalScope->navigator())->gpu())
                    m_context = GPUCanvasContext::create(*this, *gpu, nullptr);
            } else if (RefPtr document = dynamicDowncast<Document>(scriptExecutionContext)) {
                if (RefPtr window = document->window()) {
                    if (RefPtr gpu = protect(window->navigator())->gpu())
                        m_context = GPUCanvasContext::create(*this, *gpu, document.get());
                }
            }
        }
        if (RefPtr context = dynamicDowncast<GPUCanvasContext>(m_context.get()))
            return { { context.releaseNonNull() } };
#endif
        return { { std::nullopt } };
    }
    case RenderingContextType::Webgl:
    case RenderingContextType::Webgl2: {
#if ENABLE(WEBGL)
        auto webGLVersion = contextType == RenderingContextType::Webgl ? WebGLVersion::WebGL1 : WebGLVersion::WebGL2;
        auto scope = DECLARE_THROW_SCOPE(state.vm());

        auto attributes = convert<IDLDictionary<WebGLContextAttributes>>(state, options);
        if (attributes.hasException(scope)) [[unlikely]]
            return Exception { ExceptionCode::ExistingExceptionError };

        if (m_detached)
            return Exception { ExceptionCode::InvalidStateError };
        RefPtr scriptExecutionContext = this->scriptExecutionContext();
        if (scriptExecutionContext) {
            auto& settings = scriptExecutionContext->settingsValues();
            if (!m_context && settings.webGLEnabled && (!is<WorkerGlobalScope>(scriptExecutionContext) || settings.allowWebGLInWorkers))
                m_context = WebGLRenderingContextBase::create(*this, attributes.releaseReturnValue(), webGLVersion);
        }
        if (webGLVersion == WebGLVersion::WebGL1) {
            if (RefPtr context = dynamicDowncast<WebGLRenderingContext>(m_context.get()))
                return { { context.releaseNonNull() } };
        } else {
            if (RefPtr context = dynamicDowncast<WebGL2RenderingContext>(m_context.get()))
                return { { context.releaseNonNull() } };
        }
        return { { std::nullopt } };
#else
        return Exception { ExceptionCode::TypeError };
#endif
    }
    }

    RELEASE_ASSERT_NOT_REACHED();
}

#if ENABLE(MEDIA_STREAM) || ENABLE(WEB_CODECS)
RefPtr<VideoFrame> OffscreenCanvas::toVideoFrame()
{
#if PLATFORM(COCOA) || USE(GSTREAMER)
    if (!shouldInjectNoiseBeforeReadback()) {
#if ENABLE(WEBGL)
        if (RefPtr context = dynamicDowncast<WebGLRenderingContextBase>(m_context); context && isMainRunLoop())
            return context->surfaceBufferToVideoFrame(CanvasRenderingContext::SurfaceBuffer::DrawingBuffer);
#endif

#if ENABLE(WEBGPU)
        if (RefPtr context = dynamicDowncast<GPUCanvasContext>(m_context)) {
            if (RefPtr videoFrame = context->surfaceBufferToVideoFrame(CanvasRenderingContext::SurfaceBuffer::DrawingBuffer))
                return videoFrame;
        }
#endif

    }

    RefPtr imageBuffer = makeRenderingResultsAvailable();
    if (!imageBuffer)
        return nullptr;
    auto pixelBuffer = imageBuffer->getPixelBuffer({ AlphaPremultiplication::Unpremultiplied, PixelFormat::BGRA8, ColorSpace::SRGB() }, { { }, imageBuffer->truncatedLogicalSize() });
    if (!pixelBuffer)
        return nullptr;
    return VideoFrame::createFromPixelBuffer(pixelBuffer.releaseNonNull(), {
        .presentationTime = { },
        .colorSpace = {
            .primaries = PlatformVideoColorPrimaries::Bt709,
            .transfer = PlatformVideoTransferCharacteristics::Iec6196621,
            .matrix = PlatformVideoMatrixCoefficients::Rgb,
            .fullRange = true
        }
    });
#else
    return nullptr;
#endif
}
#endif

ExceptionOr<Ref<ImageBitmap>> OffscreenCanvas::transferToImageBitmap()
{
    if (m_detached || !m_context)
        return Exception { ExceptionCode::InvalidStateError };
    // An ImageBitmap cannot have a zero dimension, so there is nothing to hand back. This matches
    // createImageBitmap() on a zero-sized canvas. https://html.spec.whatwg.org/#dom-offscreencanvas-transfertoimagebitmap
    if (size().isEmpty())
        return Exception { ExceptionCode::InvalidStateError };
    bool bitmapOriginClean = originClean();
    RefPtr buffer = protect(m_context.get())->transferToImageBuffer();
    if (!buffer)
        return Exception { ExceptionCode::UnknownError }; // UnknownError is used for DOM out-of-memory.
    return ImageBitmap::create(buffer.releaseNonNull(), bitmapOriginClean);
}

NODELETE static std::optional<double> qualityFromDouble(double qualityNumber)
{
    if (!(qualityNumber >= 0 && qualityNumber <= 1))
        return std::nullopt;

    return qualityNumber;
}

void OffscreenCanvas::convertToBlob(ImageEncodeOptions&& options, Ref<DeferredPromise>&& promiseMoveIn)
{
    const Ref promise = WTF::move(promiseMoveIn);
    if (!originClean()) {
        promise->reject(ExceptionCode::SecurityError);
        return;
    }
    if (m_detached) {
        promise->reject(ExceptionCode::InvalidStateError);
        return;
    }
    if (size().isEmpty()) {
        promise->reject(ExceptionCode::IndexSizeError);
        return;
    }

    auto encodingMIMEType = MIMETypeRegistry::imageMIMETypeForEncoding(options.type);
    auto quality = qualityFromDouble(options.quality);

    RefPtr context = canvasBaseScriptExecutionContext();
    Vector<uint8_t> blobData;
    if (context && context->requiresScriptTrackingPrivacyProtection(ScriptTrackingPrivacyCategory::Canvas))
        blobData = encodeData(createImageForNoiseInjection(), encodingMIMEType, quality);
    else
        blobData = encodeData(makeRenderingResultsAvailable(), encodingMIMEType, quality);

    if (blobData.isEmpty()) {
        promise->reject(ExceptionCode::EncodingError);
        return;
    }
    Ref<Blob> blob = Blob::create(context.get(), WTF::move(blobData), encodingMIMEType);
    promise->resolveWithNewlyCreated<IDLInterface<Blob>>(WTF::move(blob));
}

void OffscreenCanvas::willUpdateContents(const std::optional<FloatRect>& rect, ShouldApplyPostProcessingToDirtyRect shouldApplyPostProcessingToDirtyRect)
{
#if USE(COORDINATED_GRAPHICS)
    if (!rect)
        m_dirtyRectSinceCommit = std::nullopt;
    else if (m_dirtyRectSinceCommit)
        m_dirtyRectSinceCommit->unite(intersection(enclosingIntRect(*rect), IntRect { { }, size() }));
#endif
    scheduleCommitToPlaceholderCanvas();
    CanvasBase::willUpdateContents(rect, shouldApplyPostProcessingToDirtyRect);
}

SecurityOrigin* OffscreenCanvas::securityOrigin() const
{
    Ref scriptExecutionContext = *canvasBaseScriptExecutionContext();
    if (is<WorkerGlobalScope>(scriptExecutionContext))
        return &scriptExecutionContext->topOrigin();

    return &downcast<Document>(scriptExecutionContext).securityOrigin();
}

bool OffscreenCanvas::canDetach() const
{
    return !m_detached && !m_context;
}

std::unique_ptr<DetachedOffscreenCanvas> OffscreenCanvas::detach()
{
    if (!canDetach())
        return nullptr;

    removeCanvasNeedingPreparationForDisplayOrFlush();

    m_detached = true;

    auto detached = makeUnique<DetachedOffscreenCanvas>(size(), originClean(), WTF::move(m_placeholderSource), String { m_inheritedLanguage.string() }, m_inheritedDirection);
    setSize(IntSize(0, 0));
    return detached;
}

void OffscreenCanvas::commitToPlaceholderCanvas()
{
    if (!m_placeholderSource)
        return;
    RefPtr context = m_context.get();
    if (!context)
        return;
    if (!context->hasFrameForPlaceholder())
        return;
#if USE(COORDINATED_GRAPHICS) && !USE(TEXTURE_MAPPER)
    // Let the context make its display buffers with the GrContext of the placeholder layer, so they can go to the compositor as-is.
    if (context->hasDisplayBuffersForPlaceholder() && protect(m_placeholderSource)->acceptsDisplayBuffer()) {
        if (RefPtr delegate = context->layerContentsDisplayDelegate())
            protect(m_placeholderSource)->prepareContentsDisplayDelegate(*delegate);
    }
#endif
    if (context->compositingResultsNeedUpdating())
        context->prepareForDisplay();
#if USE(COORDINATED_GRAPHICS)
    auto dirtyRect = std::exchange(m_dirtyRectSinceCommit, IntRect { });
#else
    std::optional<IntRect> dirtyRect;
#endif
    if (context->commitToPlaceholder(*protect(m_placeholderSource), dirtyRect))
        return;
    RefPtr imageBuffer = context->surfaceBufferToImageBuffer(CanvasRenderingContext::SurfaceBuffer::DisplayBuffer);
    if (!imageBuffer) {
#if USE(COORDINATED_GRAPHICS)
        m_dirtyRectSinceCommit = std::nullopt;
#endif
        return;
    }
#if USE(COORDINATED_GRAPHICS)
    // Canvas pixels match buffer pixels only at scale 1.
    if (imageBuffer->resolutionScale() != 1)
        dirtyRect = std::nullopt;
#endif
    protect(m_placeholderSource)->setPlaceholderBuffer(*imageBuffer, protect(context->canvasBase())->originClean(), context->isOpaque(), dirtyRect);
}

void OffscreenCanvas::scheduleCommitToPlaceholderCanvas()
{
    RefPtr scriptContext = scriptExecutionContext();
    if (scriptContext && !m_hasScheduledCommit && m_placeholderSource) {
        m_hasScheduledCommit = true;
        scriptContext->postTask([protectedThis = Ref { *this }, this] (ScriptExecutionContext&) {
            m_hasScheduledCommit = false;
            commitToPlaceholderCanvas();
        });
    }
}

void OffscreenCanvas::queueTaskKeepingObjectAlive(TaskSource source, Function<void(CanvasBase&)>&& task)
{
    ActiveDOMObject::queueTaskKeepingObjectAlive(*this, source, [task = WTF::move(task)](auto& canvas) mutable {
        task(canvas);
    });
}

void OffscreenCanvas::dispatchEvent(Event& event)
{
    EventDispatcher::dispatchEvent(*this, event);
}

std::unique_ptr<CSSParserContext> OffscreenCanvas::createCSSParserContext() const
{
    // FIXME: Rather than using a default CSSParserContext, there should be one exposed via ScriptExecutionContext.
    return makeUnique<CSSParserContext>(HTMLStandardMode);
}

ScriptExecutionContext* OffscreenCanvas::scriptExecutionContext() const
{
    return ContextDestructionObserver::scriptExecutionContext();
}

ScriptExecutionContext* OffscreenCanvas::canvasBaseScriptExecutionContext() const
{
    return ContextDestructionObserver::scriptExecutionContext();
}

bool OffscreenCanvas::virtualHasPendingActivity() const
{
#if ENABLE(WEBGL)
    if (m_hasRelevantWebGLEventListener) {
        // This runs on a GC thread.
        SUPPRESS_UNCOUNTED_LOCAL auto* context = dynamicDowncast<WebGLRenderingContextBase>(m_context.get());
        // WebGL rendering context may fire contextlost / contextrestored events at any point.
        return context && !context->isContextUnrecoverablyLost();
    }
#endif

    return false;
}

void OffscreenCanvas::eventListenersDidChange()
{
#if ENABLE(WEBGL)
    auto& eventNames = WebCore::eventNames();
    m_hasRelevantWebGLEventListener = hasEventListeners(eventNames.webglcontextlostEvent)
        || hasEventListeners(eventNames.webglcontextrestoredEvent);
#endif
}

}

#endif
