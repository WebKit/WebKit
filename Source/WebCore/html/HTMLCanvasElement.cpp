/*
 * Copyright (C) 2004-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2007 Alp Toker <alp@atoker.com>
 * Copyright (C) 2010 Torch Mobile (Beijing) Co. Ltd. All rights reserved.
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
#include "HTMLCanvasElement.h"

#include "Blob.h"
#include "BlobCallback.h"
#include "CanvasElementGeometryUpdateEvent.h"
#include "CanvasGradient.h"
#include "CanvasPaintEvent.h"
#include "CanvasPattern.h"
#include "CanvasRenderingContext2D.h"
#include "CanvasRenderingContext2DSettings.h"
#include "ContainerNodeInlines.h"
#include "DOMMatrix.h"
#include "DocumentQuirks.h"
#include "DocumentView.h"
#include "ElementAncestorIteratorInlines.h"
#include "ElementInlines.h"
#include "EventNames.h"
#include "FrameDestructionObserverInlines.h"
#include "GPU.h"
#include "GPUBasedCanvasRenderingContext.h"
#include "GPUCanvasContext.h"
#include "GeometryUtilities.h"
#include "GraphicsContext.h"
#include "HTMLNames.h"
#include "HTMLParserIdioms.h"
#include "HostWindow.h"
#include "ImageBitmapRenderingContext.h"
#include "ImageBitmapRenderingContextSettings.h"
#include "ImageBuffer.h"
#include "ImageData.h"
#include "ImageUtilities.h"
#include "InspectorInstrumentation.h"
#include "JSDOMConvertDictionary.h"
#include "JSNodeCustomInlines.h"
#include "LocalFrame.h"
#include "LocalFrameLoaderClient.h"
#include "Logging.h"
#include "MIMETypeRegistry.h"
#include "Navigator.h"
#include "OffscreenCanvas.h"
#include "PlaceholderRenderingContext.h"
#include "RenderBoxInlines.h"
#include "RenderElement.h"
#include "RenderHTMLCanvas.h"
#include "RenderLayerBacking.h"
#include "ResourceLoadObserver.h"
#include "ScriptController.h"
#include "ScriptTrackingPrivacyCategory.h"
#include "Settings.h"
#include "StringAdaptors.h"
#include "UpdateElementGeometryOptions.h"
#include "WebCoreOpaqueRoot.h"
#include <JavaScriptCore/JSCInlines.h>
#include <math.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/RAMSize.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/StringBuilder.h>

#if ENABLE(MEDIA_STREAM)
#include "CanvasCaptureMediaStreamTrack.h"
#include "MediaStream.h"
#endif

#if ENABLE(WEBGL)
#include "WebGLContextAttributes.h"
#include "WebGLRenderingContext.h"
#include "WebGL2RenderingContext.h"
#endif

#if ENABLE(WEBXR)
#include "LocalDOMWindow.h"
#include "NavigatorWebXR.h"
#include "WebXRSystem.h"
#endif

#if USE(GSTREAMER)
#include "VideoFrameGStreamer.h"
#endif

#if PLATFORM(COCOA)
#include "VideoFrameCV.h"
#include <pal/cf/CoreMediaSoftLink.h>
#endif

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(HTMLCanvasElement);

using namespace HTMLNames;

// These values come from the WhatWG/W3C HTML spec.
constexpr int defaultWidth = 300;
constexpr int defaultHeight = 150;

HTMLCanvasElement::HTMLCanvasElement(const QualifiedName& tagName, Document& document)
    : HTMLElement(tagName, document, TypeFlag::HasDidMoveToNewDocument)
    , ActiveDOMObject(document)
    , CanvasBase(IntSize(defaultWidth, defaultHeight), document)
{
    ASSERT(hasTagName(canvasTag));
}

Ref<HTMLCanvasElement> HTMLCanvasElement::create(Document& document)
{
    auto canvas = adoptRef(*new HTMLCanvasElement(canvasTag, document));
    canvas->suspendIfNeeded();
    return canvas;
}

Ref<HTMLCanvasElement> HTMLCanvasElement::create(const QualifiedName& tagName, Document& document)
{
    auto canvas = adoptRef(*new HTMLCanvasElement(tagName, document));
    canvas->suspendIfNeeded();
    return canvas;
}

HTMLCanvasElement::~HTMLCanvasElement()
{
    // FIXME: This has to be called here because Style::CanvasImage::canvasDestroyed()
    // downcasts the CanvasBase object to HTMLCanvasElement. That invokes virtual methods, which should be
    // avoided in destructors, but works as long as it's done before HTMLCanvasElement destructs completely.
    notifyObserversCanvasDestroyed();
    removeCanvasNeedingPreparationForDisplayOrFlush();
    protect(document())->cancelCanvasPaintEvent(*this);
}

bool HTMLCanvasElement::hasPresentationalHintsForAttribute(const QualifiedName& name) const
{
    if (name == widthAttr || name == heightAttr)
        return true;
    return HTMLElement::hasPresentationalHintsForAttribute(name);
}

void HTMLCanvasElement::collectPresentationalHintsForAttribute(const QualifiedName& name, const AtomString& value, MutableStyleProperties& style)
{
    if (name == widthAttr)
        applyAspectRatioWithoutDimensionalRulesFromWidthAndHeightAttributesToStyle(value, attributeWithoutSynchronization(heightAttr), style);
    else if (name == heightAttr)
        applyAspectRatioWithoutDimensionalRulesFromWidthAndHeightAttributesToStyle(attributeWithoutSynchronization(widthAttr), value, style);
    else
        HTMLElement::collectPresentationalHintsForAttribute(name, value, style);
}

void HTMLCanvasElement::attributeChanged(const QualifiedName& name, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason attributeModificationReason)
{
    if (name == widthAttr || name == heightAttr) {
        if (!isControlledByOffscreen())
            didUpdateSizeProperties();
    }

    if (name == contentAttr && toValidCanvasContent(oldValue) != toValidCanvasContent(newValue))
        invalidateStyleAndRenderersForSubtree();

    HTMLElement::attributeChanged(name, oldValue, newValue, attributeModificationReason);
}

RenderPtr<RenderElement> HTMLCanvasElement::createElementRenderer(UniqueRef<Style::ComputedStyle>&& style, const RenderTreePosition& insertionPosition)
{
    RefPtr frame = document().frame();
    if (frame && protect(frame->script())->canExecuteScripts(ReasonForCallingCanExecuteScripts::NotAboutToExecuteScript))
        return createRenderer<RenderHTMLCanvas>(*this, WTF::move(style));
    return HTMLElement::createElementRenderer(WTF::move(style), insertionPosition);
}

bool HTMLCanvasElement::isReplaced(const Style::ComputedStyle*) const
{
    RefPtr frame = document().frame();
    return frame && protect(frame->script())->canExecuteScripts(ReasonForCallingCanExecuteScripts::NotAboutToExecuteScript);
}

bool HTMLCanvasElement::canContainRangeEndPoint() const
{
    return false;
}

bool HTMLCanvasElement::canStartSelection() const
{
    if (canvasContent() != CanvasContent::Drawable)
        return false;
    return HTMLElement::canStartSelection();
}

ExceptionOr<void> HTMLCanvasElement::setHeight(unsigned value)
{
    if (isControlledByOffscreen())
        return Exception { ExceptionCode::InvalidStateError };
    setAttributeWithoutSynchronization(heightAttr, AtomString::number(limitToOnlyHTMLNonNegative(value, defaultHeight)));
    return { };
}

ExceptionOr<void> HTMLCanvasElement::setWidth(unsigned value)
{
    if (isControlledByOffscreen())
        return Exception { ExceptionCode::InvalidStateError };
    setAttributeWithoutSynchronization(widthAttr, AtomString::number(limitToOnlyHTMLNonNegative(value, defaultWidth)));
    return { };
}

const AtomString& HTMLCanvasElement::canvasContentForBindings() const
{
    static NeverDestroyed<const AtomString> fallbackValue("fallback"_s);
    static NeverDestroyed<const AtomString> drawableValue("drawable"_s);
    switch (canvasContent()) {
    case CanvasContent::Fallback:
        return fallbackValue;
    case CanvasContent::Drawable:
        return drawableValue;
    }
    ASSERT_NOT_REACHED();
    return fallbackValue;
}

CanvasContent HTMLCanvasElement::canvasContent() const
{
    return toValidCanvasContent(attributeWithoutSynchronization(contentAttr));
}

bool HTMLCanvasElement::hasDrawableContent() const
{
    return document().settings().htmlInCanvasEnabled() && canvasContent() == CanvasContent::Drawable;
}

void HTMLCanvasElement::requestPaint()
{
    protect(document())->requestCanvasPaintEvent(*this);
}

void HTMLCanvasElement::dispatchPaintEvent()
{
    Vector<Ref<Element>> changedElements;
    for (Ref element : std::exchange(m_changedDrawableElements, { })) {
        if (element->isDescendantOf(*this) && element->isCanvasDrawable())
            changedElements.append(WTF::move(element));
    }

    CanvasPaintEvent::Init init;
    init.changedElements = WTF::move(changedElements);
    dispatchEvent(CanvasPaintEvent::create(eventNames().paintEvent, WTF::move(init), Event::IsTrusted::Yes));
}

void HTMLCanvasElement::drawableElementDidChange(Element& drawableElement)
{
    m_changedDrawableElements.add(drawableElement);
    protect(document())->requestCanvasPaintEvent(*this);
}

std::optional<CanvasElementSnapshot> HTMLCanvasElement::canvasDrawableSnapshot(Element& element) const
{
    CheckedPtr renderBox = dynamicDowncast<RenderBox>(element.renderer());
    if (!renderBox)
        return std::nullopt;

    CheckedPtr canvasRenderer = dynamicDowncast<RenderHTMLCanvas>(renderer());
    if (!canvasRenderer)
        return std::nullopt;

    return canvasRenderer->canvasDrawableSnapshot(*renderBox);
}

ExceptionOr<Ref<CanvasElementImage>> HTMLCanvasElement::captureElementImage(Element& element) const
{
    if (auto snapshot = canvasDrawableSnapshot(element))
        return CanvasElementImage::create(WTF::move(*snapshot), element);

    return Exception { ExceptionCode::InvalidStateError };
}

ExceptionOr<Ref<Element>> HTMLCanvasElement::canvasDrawableElement(const CanvasElementImageSource& source) const
{
    return WTF::switchOn(source,
        [&](const Ref<Element>& element) -> ExceptionOr<Ref<Element>> {
            if (!element->isCanvasDrawableIntoCanvas(*this))
                return Exception { ExceptionCode::InvalidStateError, "canvasDrawableElement: element is not canvas drawable."_s };
            return Ref { element };
        },
        [&](const Ref<CanvasElementImage>& elementImage) -> ExceptionOr<Ref<Element>> {
            if (!elementImage->snapshot())
                return Exception { ExceptionCode::InvalidStateError, "canvasDrawableElement: elementImage is closed."_s };
            RefPtr element = elementImage->element();
            if (!element)
                return Exception { ExceptionCode::InvalidStateError, "canvasDrawableElement: element of elementImage was deleted."_s };
            if (!element->isCanvasDrawableIntoCanvas(*this))
                return Exception { ExceptionCode::InvalidStateError, "canvasDrawableElement: element is not canvas drawable."_s };
            return element.releaseNonNull();
        }
    );
}

FloatSize HTMLCanvasElement::paintOffset() const
{
    CheckedPtr canvasRenderer = dynamicDowncast<RenderHTMLCanvas>(renderer());
    if (!canvasRenderer)
        return { };

    // It returns the offset of the painted canvas bitmap from the canvas's content
    // box e.g. when it is letterboxed by object-fit or positioned by object-position.
    return toFloatSize(FloatPoint { canvasRenderer->replacedContentPaintRect().location() - canvasRenderer->contentBoxLocation() });
}

FloatSize HTMLCanvasElement::paintScaleFactor() const
{
    CheckedPtr canvasRenderer = dynamicDowncast<RenderHTMLCanvas>(renderer());
    if (!canvasRenderer)
        return { 1, 1 };

    FloatSize paintSize = canvasRenderer->replacedContentPaintRect().size();
    paintSize.scale(1 / canvasRenderer->style().usedZoom());
    FloatSize bufferSize = size();
    if (paintSize.isEmpty() || bufferSize.isEmpty())
        return { 1, 1 };

    return bufferSize / paintSize;
}

ExceptionOr<void> HTMLCanvasElement::updateElementCanvasTransform(Element& element, const std::optional<TransformationMatrix>& canvasTransform)
{
    Ref protectedElement = element;

    if (!canvasTransform) {
        protectedElement->setCanvasTransform(canvasTransform);
        return { };
    }

    // Forced layout can make arbitrary DOM mutations.
    Ref protectedThis { *this };
    Ref document = protectedElement->document();
    document->updateLayout();

    auto effectiveCanvasTransform = [&] -> TransformationMatrix {
        CheckedPtr canvasRenderer = dynamicDowncast<RenderHTMLCanvas>(renderer());
        if (!canvasRenderer)
            return *canvasTransform;

        // Cancel out localToCanvasTransform in canvasTransform, so the element
        // lands exactly where it was drawn.
        if (auto localToCanvasTransform = canvasRenderer->localToCanvasTransform(protectedElement)) {
            if (auto inverse = localToCanvasTransform->inverse())
                return inverse->multiply(*canvasTransform);
        }

        return *canvasTransform;
    }();

    protectedElement->setCanvasTransform(effectiveCanvasTransform);
    return { };
}

ExceptionOr<void> HTMLCanvasElement::updateElementGeometry(Ref<Element>&& element, const std::optional<TransformationMatrix>& canvasTransform, bool preserveHitTestOrder)
{
    if (canvasTransform) {
        auto result = updateElementCanvasTransform(element, canvasTransform);
        if (result.hasException())
            return result.releaseException();
    }

    if (!preserveHitTestOrder || !m_hitTestableDrawableElements.contains(element))
        m_hitTestableDrawableElements.prependOrMoveToFirst(element);

    // FIXME: Update the element's canvasClip also.
    return { };
}

static ExceptionOr<std::optional<TransformationMatrix>> canvasTransformFromOptions(const UpdateElementGeometryOptions& options)
{
    if (!options.canvasTransform)
        return std::optional<TransformationMatrix> { };

    auto matrix = DOMMatrixReadOnly::fromMatrix(DOMMatrixInit { *options.canvasTransform });
    if (matrix.hasException())
        return matrix.releaseException();
    return std::optional<TransformationMatrix> { matrix.returnValue()->transformationMatrix() };
}

ExceptionOr<void> HTMLCanvasElement::updateElementGeometry(const CanvasElementImageSource& source, const UpdateElementGeometryOptions& options)
{
    auto element = canvasDrawableElement(source);
    if (element.hasException())
        return element.releaseException();

    auto canvasTransform = canvasTransformFromOptions(options);
    if (canvasTransform.hasException())
        return canvasTransform.releaseException();

    // FIXME: Update the element's canvasClip also from options.clip if it is not null.
    return updateElementGeometry(element.releaseReturnValue(), canvasTransform.releaseReturnValue(), options.preserveHitTestOrder);
}

ExceptionOr<void> HTMLCanvasElement::clearElementGeometry(Ref<Element>&& element)
{
    // FIXME: Clear the element's canvasClip also.
    auto result = updateElementCanvasTransform(element, std::nullopt);
    if (result.hasException())
        return result.releaseException();

    m_hitTestableDrawableElements.remove(element);
    return { };
}

ExceptionOr<void> HTMLCanvasElement::clearElementGeometry(const CanvasElementImageSource& source)
{
    auto element = canvasDrawableElement(source);
    if (element.hasException())
        return element.releaseException();
    return clearElementGeometry(element.releaseReturnValue());
}

ExceptionOr<void> HTMLCanvasElement::queueElementGeometryUpdate(const CanvasElementImageSource& source, const UpdateElementGeometryOptions& options)
{
    auto element = canvasDrawableElement(source);
    if (element.hasException())
        return element.releaseException();

    auto canvasTransform = canvasTransformFromOptions(options);
    if (canvasTransform.hasException())
        return canvasTransform.releaseException();

    appendPendingUpdateElementGeometry(element.releaseReturnValue(), PendingUpdateElementGeometryOptions {
        .canvasTransform = canvasTransform.releaseReturnValue(),
        .preserveHitTestOrder = options.preserveHitTestOrder
    });

    return { };
}

ExceptionOr<void> HTMLCanvasElement::queueElementGeometryClear(const CanvasElementImageSource& source)
{
    auto element = canvasDrawableElement(source);
    if (element.hasException())
        return element.releaseException();

    appendPendingUpdateElementGeometry(element.releaseReturnValue(), std::nullopt);
    return { };
}

void HTMLCanvasElement::appendPendingUpdateElementGeometry(Ref<Element>&& element, std::optional<PendingUpdateElementGeometryOptions>&& options)
{
    m_pendingUpdateElementGeometryList.append({ WTF::move(element), WTF::move(options) });
    if (m_pendingUpdateElementGeometryList.size() > 1)
        return;

    protect(document())->queueMicrotask([weakThis = WeakPtr<HTMLCanvasElement, WeakPtrImplWithEventTargetData> { *this }] {
        RefPtr canvasElement = weakThis;
        if (!canvasElement)
            return;

        Vector<Ref<Element>> updatedElements;

        for (auto& [element, options] : std::exchange(canvasElement->m_pendingUpdateElementGeometryList, { })) {
            auto result = canvasElement->performPendingUpdateElementGeometry(element.copyRef(), WTF::move(options));
            if (result.hasException())
                continue;
            updatedElements.appendIfNotContains(WTF::move(element));
        }

        canvasElement->dispatchElementGeometryUpdateEvent(WTF::move(updatedElements));
    });
}

ExceptionOr<void> HTMLCanvasElement::performPendingUpdateElementGeometry(Ref<Element>&& element, std::optional<PendingUpdateElementGeometryOptions>&& options)
{
    if (!element->isCanvasDrawableIntoCanvas(*this))
        return Exception { ExceptionCode::InvalidStateError };

    if (options)
        return updateElementGeometry(WTF::move(element), options->canvasTransform, options->preserveHitTestOrder);

    return clearElementGeometry(WTF::move(element));
}

void HTMLCanvasElement::dispatchElementGeometryUpdateEvent(Vector<Ref<Element>>&& updatedElements)
{
    if (updatedElements.isEmpty())
        return;
    CanvasElementGeometryUpdateEvent::Init init;
    init.elements = WTF::move(updatedElements);
    dispatchEvent(CanvasElementGeometryUpdateEvent::create(eventNames().elementgeometryupdateEvent, WTF::move(init), Event::IsTrusted::Yes));
}

ExceptionOr<Ref<DOMMatrix>> HTMLCanvasElement::getElementTransform(const Element& element)
{
    Ref protectedElement = element;

    if (!protectedElement->isDescendantOf(*this) || !protectedElement->isCanvasDrawable())
        return Exception { ExceptionCode::InvalidStateError };

    if (auto canvasTransform = protectedElement->canvasTransform())
        return DOMMatrix::create(WTF::move(*canvasTransform), canvasTransform->isAffine() ? DOMMatrixReadOnly::Is2D::Yes : DOMMatrixReadOnly::Is2D::No);

    return DOMMatrix::create(TransformationMatrix::identity, DOMMatrixReadOnly::Is2D::Yes);
}

void HTMLCanvasElement::setSizeForControllingContext(IntSize newSize)
{
    if (newSize == size())
        return;
    m_ignoreDidUpdateSizeProperties = true;
    setAttributeWithoutSynchronization(widthAttr, AtomString::number(limitToOnlyHTMLNonNegative(newSize.width(), defaultWidth)));
    setAttributeWithoutSynchronization(heightAttr, AtomString::number(limitToOnlyHTMLNonNegative(newSize.height(), defaultHeight)));
    m_ignoreDidUpdateSizeProperties = false;
    didUpdateSizeProperties();
}

ExceptionOr<std::optional<RenderingContext>> HTMLCanvasElement::getContext(JSC::JSGlobalObject& state, const String& contextId, JSC::JSValue options)
{
    if (!options.isObject())
        options = JSC::jsNull();

    auto getExistingContext = [&]() -> ExceptionOr<std::optional<RenderingContext>> {
        ASSERT(m_context);
        if (m_context->isPlaceholder())
            return Exception { ExceptionCode::InvalidStateError };

        if (RefPtr context = dynamicDowncast<CanvasRenderingContext2D>(*m_context)) {
            if (!is2dType(contextId))
                return std::optional<RenderingContext> { std::nullopt };
            return std::optional<RenderingContext> { context.releaseNonNull() };
        }

        if (RefPtr context = dynamicDowncast<ImageBitmapRenderingContext>(*m_context)) {
            if (!isBitmapRendererType(contextId))
                return std::optional<RenderingContext> { std::nullopt };
            return std::optional<RenderingContext> { context.releaseNonNull() };
        }

#if ENABLE(WEBGL)
        if (m_context->isWebGL()) {
            if (!isWebGLType(contextId))
                return std::optional<RenderingContext> { std::nullopt };
            auto version = toWebGLVersion(contextId);
            if ((version == WebGLVersion::WebGL1) != m_context->isWebGL1())
                return std::optional<RenderingContext> { std::nullopt };
            if (RefPtr context = dynamicDowncast<WebGLRenderingContext>(*m_context))
                return std::optional<RenderingContext> { context.releaseNonNull() };
            return std::optional<RenderingContext> { downcast<WebGL2RenderingContext>(*m_context) };
        }
#endif

#if ENABLE(WEBGPU)
        if (RefPtr context = dynamicDowncast<GPUCanvasContext>(m_context)) {
            if (!isWebGPUType(contextId))
                return { std::nullopt };
            return { context.releaseNonNull() };
        }
#endif

        ASSERT_NOT_REACHED();
        return std::optional<RenderingContext> { std::nullopt };
    };

    if (is2dType(contextId)) {
        Ref vm = state.vm();
        auto scope = DECLARE_THROW_SCOPE(vm);

        auto settings = convert<IDLDictionary<CanvasRenderingContext2DSettings>>(state, options);
        if (settings.hasException(scope)) [[unlikely]]
            return Exception { ExceptionCode::ExistingExceptionError };
        if (!isPredefinedColorSpaceEnabled(settings.returnValue().colorSpace, document()))
            return unsupportedPredefinedColorSpaceException();

        if (m_context)
            return getExistingContext();

        RefPtr context = createContext2d(contextId, settings.releaseReturnValue());
        if (!context)
            return std::optional<RenderingContext> { std::nullopt };
        return std::optional<RenderingContext> { context.releaseNonNull() };
    }

    if (isBitmapRendererType(contextId)) {
        Ref vm = state.vm();
        auto scope = DECLARE_THROW_SCOPE(vm);

        auto settings = convert<IDLDictionary<ImageBitmapRenderingContextSettings>>(state, options);
        if (settings.hasException(scope)) [[unlikely]]
            return Exception { ExceptionCode::ExistingExceptionError };

        if (m_context)
            return getExistingContext();

        RefPtr context = createContextBitmapRenderer(contextId, settings.releaseReturnValue());
        if (!context)
            return std::optional<RenderingContext> { std::nullopt };
        return std::optional<RenderingContext> { context.releaseNonNull() };
    }

#if ENABLE(WEBGL)
    if (isWebGLType(contextId)) {
        Ref vm = state.vm();
        auto scope = DECLARE_THROW_SCOPE(vm);

        auto attributes = convert<IDLDictionary<WebGLContextAttributes>>(state, options);
        if (attributes.hasException(scope)) [[unlikely]]
            return Exception { ExceptionCode::ExistingExceptionError };

        if (m_context)
            return getExistingContext();

        RefPtr context = createContextWebGL(toWebGLVersion(contextId), attributes.releaseReturnValue());
        if (!context)
            return std::optional<RenderingContext> { std::nullopt };

        if (RefPtr webGLContext = dynamicDowncast<WebGLRenderingContext>(context))
            return { webGLContext.releaseNonNull() };

        return std::optional<RenderingContext> { downcast<WebGL2RenderingContext>(context.releaseNonNull()) };
    }
#endif

#if ENABLE(WEBGPU)
    if (isWebGPUType(contextId)) {
        if (m_context)
            return getExistingContext();

        RefPtr<GPU> gpu;
        if (RefPtr window = document().window()) {
            // FIXME: Should we be instead getting this through dynamicDowncast<JSDOMWindow>(state)->wrapped().navigator().gpu()?
            gpu = protect(window->navigator())->gpu();
        }
        RefPtr context = createContextWebGPU(contextId, gpu.get());
        if (!context)
            return { std::nullopt };
        return { context.releaseNonNull() };
    }
#endif

    if (m_context)
        return getExistingContext();

    return std::optional<RenderingContext> { std::nullopt };
}

RefPtr<CanvasRenderingContext> HTMLCanvasElement::getContext(const String& type)
{
    if (HTMLCanvasElement::is2dType(type))
        return getContext2d(type, { });

    if (HTMLCanvasElement::isBitmapRendererType(type))
        return getContextBitmapRenderer(type, { });

#if ENABLE(WEBGL)
    if (HTMLCanvasElement::isWebGLType(type))
        return getContextWebGL(HTMLCanvasElement::toWebGLVersion(type));
#endif

#if ENABLE(WEBGPU)
    if (HTMLCanvasElement::isWebGPUType(type)) {
        RefPtr<GPU> gpu;
        if (RefPtr window = document().window())
            gpu = protect(window->navigator())->gpu();
        return getContextWebGPU(type, gpu);
    }
#endif

    return nullptr;
}

bool HTMLCanvasElement::is2dType(const String& type)
{
    return type == "2d"_s;
}

RefPtr<CanvasRenderingContext2D> HTMLCanvasElement::createContext2d(const String& type, CanvasRenderingContext2DSettings&& settings)
{
    ASSERT_UNUSED(HTMLCanvasElement::is2dType(type), type);
    RELEASE_ASSERT(!m_context);

    m_context = CanvasRenderingContext2D::create(*this, WTF::move(settings), document().inQuirksMode());
    if (!m_context)
        return nullptr;

    Ref context = downcast<CanvasRenderingContext2D>(*m_context);

#if ENABLE(PIXEL_FORMAT_RGBA16F)
    // Set the dynamic range limit first, isHDR() depends on it.
    context->setDynamicRangeLimit(m_dynamicRangeLimit);
#if HAVE(SUPPORT_HDR_DISPLAY)
    if (context->isHDR())
        protect(document())->setHasHDRContent();
#endif
#endif // ENABLE(PIXEL_FORMAT_RGBA16F)

    if (hasDrawableContent() && context->ensureBackingStore())
        return context;

#if USE(CA) || USE(SKIA)
    // Need to make sure a RenderLayer and compositing layer get created for the Canvas.
    invalidateStyleAndLayerComposition();
#endif

    return context;
}

RefPtr<CanvasRenderingContext2D> HTMLCanvasElement::getContext2d(const String& type, CanvasRenderingContext2DSettings&& settings)
{
    ASSERT_UNUSED(HTMLCanvasElement::is2dType(type), type);

    if (!m_context)
        return createContext2d(type, WTF::move(settings));
    return dynamicDowncast<CanvasRenderingContext2D>(m_context);
}

#if ENABLE(WEBGL)

bool HTMLCanvasElement::isWebGLType(const String& type)
{
    // Retain support for the legacy "webkit-3d" name.
    return type == "webgl"_s || type == "experimental-webgl"_s
        || type == "webgl2"_s
        || type == "webkit-3d"_s;
}

WebGLVersion HTMLCanvasElement::toWebGLVersion(const String& type)
{
    ASSERT(isWebGLType(type));
    if (type == "webgl2"_s)
        return WebGLVersion::WebGL2;
    return WebGLVersion::WebGL1;
}

WebGLRenderingContextBase* HTMLCanvasElement::createContextWebGL(WebGLVersion type, WebGLContextAttributes&& attrs)
{
    RELEASE_ASSERT(!m_context);
    if (!document().settings().webGLEnabled())
        return nullptr;

#if ENABLE(WEBXR)
    // https://immersive-web.github.io/webxr/#xr-compatible
    if (attrs.xrCompatible) {
        if (RefPtr window = document().window()) {
            // FIXME: how to make this sync without blocking the main thread?
            // For reference: https://immersive-web.github.io/webxr/#ref-for-dom-webglcontextattributes-xrcompatible
            Ref xrSystem = NavigatorWebXR::xr(protect(window->navigator()).get());
            xrSystem->ensureImmersiveXRDeviceIsSelected([] { });
        }
    }
#endif

    // TODO(WEBXR): ensure the context is created in a compatible graphics
    // adapter when there is an active immersive device.
    auto context = WebGLRenderingContextBase::create(*this, attrs, type);
    // Note: due to re-entrancy, m_context may have been assigned in the error case.
    if (!context)
        return nullptr;
    ASSERT(!m_context);
    m_context = WTF::move(context);
    if (m_context) {
        // Need to make sure a RenderLayer and compositing layer get created for the Canvas.
        invalidateStyleAndLayerComposition();
        if (CheckedPtr box = renderBox())
            box->contentChanged(ContentChangeType::Canvas);
#if ENABLE(WEBXR)
        ASSERT(!attrs.xrCompatible || downcast<WebGLRenderingContextBase>(*m_context).isXRCompatible());
#endif
    }

    return downcast<WebGLRenderingContextBase>(m_context);
}

RefPtr<WebGLRenderingContextBase> HTMLCanvasElement::getContextWebGL(WebGLVersion type, WebGLContextAttributes&& attrs)
{
    if (!m_context)
        return createContextWebGL(type, WTF::move(attrs));

    RefPtr glContext = dynamicDowncast<WebGLRenderingContextBase>(*m_context);
    if (!glContext)
        return nullptr;

    if ((type == WebGLVersion::WebGL1) != glContext->isWebGL1())
        return nullptr;

    return glContext;
}

#endif // ENABLE(WEBGL)

bool HTMLCanvasElement::isBitmapRendererType(const String& type)
{
    return type == "bitmaprenderer"_s;
}

ImageBitmapRenderingContext* HTMLCanvasElement::createContextBitmapRenderer(const String& type, ImageBitmapRenderingContextSettings&& settings)
{
    ASSERT_UNUSED(type, HTMLCanvasElement::isBitmapRendererType(type));
    RELEASE_ASSERT(!m_context);

    auto context = ImageBitmapRenderingContext::create(*this, WTF::move(settings));
    WeakPtr weakContext = *context;
    m_context = WTF::move(context);
    protect(weakContext)->transferFromImageBitmap(nullptr);

#if USE(CA) || USE(SKIA)
    // Need to make sure a RenderLayer and compositing layer get created for the Canvas.
    invalidateStyleAndLayerComposition();
#endif

    return weakContext.get();
}

ImageBitmapRenderingContext* HTMLCanvasElement::getContextBitmapRenderer(const String& type, ImageBitmapRenderingContextSettings&& settings)
{
    ASSERT_UNUSED(type, HTMLCanvasElement::isBitmapRendererType(type));

    if (!m_context)
        return createContextBitmapRenderer(type, WTF::move(settings));
    return dynamicDowncast<ImageBitmapRenderingContext>(m_context);
}

#if ENABLE(WEBGPU)
bool HTMLCanvasElement::isWebGPUType(const String& type)
{
    return type == "webgpu"_s;
}

GPUCanvasContext* HTMLCanvasElement::createContextWebGPU(const String& type, GPU* gpu)
{
    ASSERT_UNUSED(type, HTMLCanvasElement::isWebGPUType(type));
    RELEASE_ASSERT(!m_context);

    if (!document().settings().webGPUEnabled() || !gpu)
        return nullptr;

    Ref document = this->document();
    m_context = GPUCanvasContext::create(*this, *gpu, document.ptr());

    if (m_context) {
        // Need to make sure a RenderLayer and compositing layer get created for the Canvas.
        invalidateStyleAndLayerComposition();
#if ENABLE(PIXEL_FORMAT_RGBA16F)
        protect(m_context.get())->setDynamicRangeLimit(m_dynamicRangeLimit);
#endif // ENABLE(PIXEL_FORMAT_RGBA16F)
    }

    return downcast<GPUCanvasContext>(m_context);
}

GPUCanvasContext* HTMLCanvasElement::getContextWebGPU(const String& type, GPU* gpu)
{
    ASSERT_UNUSED(type, HTMLCanvasElement::isWebGPUType(type));

    if (!document().settings().webGPUEnabled())
        return nullptr;

    if (!m_context)
        return createContextWebGPU(type, gpu);

    return dynamicDowncast<GPUCanvasContext>(m_context);
}
#endif // ENABLE(WEBGPU)

#if ENABLE(OFFSCREEN_CANVAS)
void HTMLCanvasElement::didChangeObservers()
{
    if (RefPtr placeholder = dynamicDowncast<PlaceholderRenderingContext>(m_context))
        placeholder->updateNeedsFrameNotifications();
}
#endif

void HTMLCanvasElement::willUpdateContents(const std::optional<FloatRect>& rect, ShouldApplyPostProcessingToDirtyRect shouldApplyPostProcessingToDirtyRect)
{
    m_copiedImage = nullptr;
    if (CheckedPtr renderer = renderBox()) {
        bool usesLayerContents = usesContentsAsLayerContents();
#if USE(COORDINATED_GRAPHICS) && !USE(TEXTURE_MAPPER)
        bool needsDirtyRect = !usesLayerContents || document().settings().propagateDamagingInformation();
#else
        bool needsDirtyRect = !usesLayerContents;
#endif
        std::optional<FloatRect> dirtyRect;
        if (rect && needsDirtyRect) {
            FloatRect destRect;
            if (CheckedPtr renderReplaced = dynamicDowncast<RenderReplaced>(*renderer))
                destRect = renderReplaced->replacedContentRect();
            else
                destRect = renderer->contentBoxRect();

            dirtyRect = mapRect(*rect, FloatRect { { }, size() }, destRect);
            dirtyRect->intersect(destRect);
            if (dirtyRect->isEmpty())
                dirtyRect = std::nullopt;
        }
        if (usesLayerContents)
            renderer->contentChanged(ContentChangeType::CanvasPixels, dirtyRect);
        else if (dirtyRect)
            renderer->repaintRectangle(enclosingIntRect(*dirtyRect));
    }
    CanvasBase::willUpdateContents(rect, shouldApplyPostProcessingToDirtyRect);

    // Repeating a whole-canvas notification is a no-op until the pending update is cleared.
    if (!rect)
        setPendingEntireContentsUpdate(shouldApplyPostProcessingToDirtyRect);
    else
        clearPendingEntireContentsUpdate();
}

void HTMLCanvasElement::didUpdateSizeProperties()
{
    if (m_ignoreDidUpdateSizeProperties)
        return;

    int w = limitToOnlyHTMLNonNegative(attributeWithoutSynchronization(widthAttr), defaultWidth);
    int h = limitToOnlyHTMLNonNegative(attributeWithoutSynchronization(heightAttr), defaultHeight);

    IntSize oldSize = size();
    IntSize newSize(w, h);
    bool sizeChanged = oldSize != newSize;
    CanvasBase::setSize(newSize);
    m_copiedImage = nullptr;
    clearPendingEntireContentsUpdate();
    if (m_context)
        protect(m_context.get())->didUpdateCanvasSizeProperties(sizeChanged);
    if (CheckedPtr canvasRenderer = dynamicDowncast<RenderHTMLCanvas>(renderer())) {
        if (sizeChanged) {
            canvasRenderer->canvasSizeChanged();
            if (canvasRenderer->hasAcceleratedCompositing())
                canvasRenderer->contentChanged(ContentChangeType::Canvas);
        }
        canvasRenderer->repaint();
    }
    notifyObserversCanvasResized();
}

bool HTMLCanvasElement::usesContentsAsLayerContents() const
{
    CheckedPtr renderBox = this->renderBox();
    if (!renderBox)
        return false;
    CheckedPtr layer = renderBox->layer();
    if (!layer)
        return false;
    auto* backing = layer->backing();
    return backing && backing->hasContentsDisplayDelegate();
}

void HTMLCanvasElement::paint(GraphicsContext& context, const LayoutRect& r)
{
    RefPtr renderingContext = m_context.get();
    if (!renderingContext)
        return;
    renderingContext->clearAccumulatedDirtyRect();
    clearPendingEntireContentsUpdate();

    if (!context.paintingDisabled()) {
        bool isPrinting = protect(document())->printing();
        // Keep the bitmap for pixelated and crisp-edges image rendering.
        bool drewRecording = isPrinting && context.imageInterpolationQuality() != InterpolationQuality::DoNotInterpolate && renderingContext->drawRecordingForPrinting(context, snappedIntRect(r));
        if (!drewRecording && (!usesContentsAsLayerContents() || isPrinting || m_isSnapshotting)) {
            if (renderingContext->compositingResultsNeedUpdating())
                renderingContext->prepareForDisplay();
            if (renderingContext->isSurfaceBufferTransparentBlack(CanvasRenderingContext::SurfaceBuffer::DisplayBuffer)) {
                const bool skipTransparentBlackDraw = context.compositeMode() == CompositeMode { CompositeOperator::SourceOver, BlendMode::Normal };
                if (!skipTransparentBlackDraw)
                    context.fillRect(snappedIntRect(r), Color::transparentBlack);
            } else {
                RefPtr buffer = renderingContext->surfaceBufferToImageBuffer(CanvasRenderingContext::SurfaceBuffer::DisplayBuffer);
                if (buffer) {
#if ENABLE(PIXEL_FORMAT_RGBA16F)
                    RasterDrawingOptions options { renderingContext->drawingOptionsForDisplay(), context.compositeOperation() };
#else
                    RasterDrawingOptions options { context.compositeOperation() };
#endif
                    context.drawImageBuffer(*buffer, snappedIntRect(r), options);
                }
            }
        }
    }

    if (renderingContext->hasActiveInspectorCanvasCallTracer()) [[unlikely]]
        InspectorInstrumentation::didFinishRecordingCanvasFrame(*renderingContext);
}

// https://html.spec.whatwg.org/multipage/canvas.html#a-serialisation-of-the-bitmap-as-a-file
NODELETE static std::optional<double> qualityFromJSValue(JSC::JSValue qualityValue)
{
    if (!qualityValue.isNumber())
        return std::nullopt;

    double qualityNumber = qualityValue.asNumber();
    if (qualityNumber < 0 || qualityNumber > 1)
        return std::nullopt;

    return qualityNumber;
}

ExceptionOr<UncachedString> HTMLCanvasElement::toDataURL(const String& mimeType, JSC::JSValue qualityValue)
{
    if (!originClean())
        return Exception { ExceptionCode::SecurityError };

    if (size().isEmpty())
        return UncachedString { "data:,"_s };
    Ref document = this->document();
    if (document->settings().webAPIStatisticsEnabled())
        ResourceLoadObserver::singleton().logCanvasRead(document);

    auto encodingMIMEType = MIMETypeRegistry::imageMIMETypeForEncoding(mimeType);
    auto quality = qualityFromJSValue(qualityValue);

    if (document->requiresScriptTrackingPrivacyProtection(ScriptTrackingPrivacyCategory::Canvas))
        return UncachedString { encodeDataURL(createImageForNoiseInjection(), encodingMIMEType, quality) };

#if USE(CG)
    // Try to get ImageData first, as that may avoid lossy conversions.
    if (auto imageData = getImageData())
        return UncachedString { encodeDataURL(imageData->byteArrayPixelBuffer().get(), encodingMIMEType, quality) };
#endif

    if (auto url = document->quirks().advancedPrivacyProtectionSubstituteDataURLForScriptWithFeatures(lastFillText(), width(), height()); !url.isNull()) {
        RELEASE_LOG_INFO(FingerprintingMitigation, "HTMLCanvasElement::toDataURL: Quirking returned URL for identified fingerprinting script");
        auto consoleMessage = "Detected fingerprinting script. Quirking value returned from HTMLCanvasElement.toDataURL()"_s;
        protect(canvasBaseScriptExecutionContext())->addConsoleMessage(MessageSource::Rendering, MessageLevel::Info, consoleMessage);
        return UncachedString { url };
    }
    return UncachedString { encodeDataURL(makeRenderingResultsAvailable(), encodingMIMEType, quality) };
}

ExceptionOr<UncachedString> HTMLCanvasElement::toDataURL(const String& mimeType)
{
    return toDataURL(mimeType, { });
}

ExceptionOr<void> HTMLCanvasElement::toBlob(Ref<BlobCallback>&& callbackMoveIn, const String& mimeType, JSC::JSValue qualityValue)
{
    const Ref callback = WTF::move(callbackMoveIn);
    if (!originClean())
        return Exception { ExceptionCode::SecurityError };

    Ref document = this->document();
    if (size().isEmpty()) {
        callback->scheduleCallback(document, nullptr);
        return { };
    }
    if (document->settings().webAPIStatisticsEnabled())
        ResourceLoadObserver::singleton().logCanvasRead(document);

    auto encodingMIMEType = MIMETypeRegistry::imageMIMETypeForEncoding(mimeType);
    auto quality = qualityFromJSValue(qualityValue);
    Vector<uint8_t> blobData;
    if (document->requiresScriptTrackingPrivacyProtection(ScriptTrackingPrivacyCategory::Canvas))
        blobData = encodeData(createImageForNoiseInjection(), encodingMIMEType, quality);
#if USE(CG)
    else if (auto imageData = getImageData())
        blobData = encodeData(imageData->byteArrayPixelBuffer().get(), encodingMIMEType, quality);
#endif
    else
        blobData = encodeData(makeRenderingResultsAvailable(), encodingMIMEType, quality);

    RefPtr<Blob> blob;
    if (!blobData.isEmpty())
        blob = Blob::create(document.ptr(), WTF::move(blobData), encodingMIMEType);
    callback->scheduleCallback(document, WTF::move(blob));
    return { };
}

#if ENABLE(OFFSCREEN_CANVAS)
ExceptionOr<Ref<OffscreenCanvas>> HTMLCanvasElement::transferControlToOffscreen()
{
    if (m_context)
        return Exception { ExceptionCode::InvalidStateError };

    std::unique_ptr placeholderContext = PlaceholderRenderingContext::create(*this);
    Ref offscreen = OffscreenCanvas::create(protect(document()).get(), *placeholderContext);
    m_context = WTF::move(placeholderContext);
    if (protect(m_context.get())->delegatesDisplay())
        invalidateStyleAndLayerComposition();
    return offscreen;
}
#endif

RefPtr<ImageData> HTMLCanvasElement::getImageData()
{
#if ENABLE(WEBGL)
    RefPtr context = dynamicDowncast<WebGLRenderingContextBase>(m_context);
    if (!context)
        return nullptr;

    Ref document = this->document();
    if (document->settings().webAPIStatisticsEnabled())
        ResourceLoadObserver::singleton().logCanvasRead(document.get());

    RefPtr pixelBuffer = context->drawingBufferToPixelBuffer();
    if (!pixelBuffer)
        return nullptr;

    postProcessPixelBufferResults(*pixelBuffer);
    return ImageData::create(Ref<ArrayPixelBuffer>(pixelBuffer.releaseNonNull()));
#else
    return nullptr;
#endif
}

#if ENABLE(MEDIA_STREAM) || ENABLE(WEB_CODECS)

RefPtr<VideoFrame> HTMLCanvasElement::toVideoFrame()
{
#if PLATFORM(COCOA) || USE(GSTREAMER)
    Ref document = this->document();

    if (document->settings().webAPIStatisticsEnabled())
        ResourceLoadObserver::singleton().logCanvasRead(document.get());
    if (!shouldInjectNoiseBeforeReadback()) {
#if ENABLE(WEBGL)
        if (RefPtr context = dynamicDowncast<WebGLRenderingContextBase>(m_context))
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

    // FIXME: This can likely be optimized quite a bit, especially in the cases where
    // the ImageBuffer is backed by GPU memory already and/or is in the GPU process by
    // specializing toVideoFrame() in ImageBufferBackend to not use getPixelBuffer().
    auto pixelBuffer = imageBuffer->getPixelBuffer({ AlphaPremultiplication::Unpremultiplied, PixelFormat::BGRA8, ColorSpace::SRGB() }, { { }, imageBuffer->truncatedLogicalSize() });
    if (!pixelBuffer)
        return nullptr;

    // FIXME: Set color space.
    return VideoFrame::createFromPixelBuffer(pixelBuffer.releaseNonNull(), { });
#else
    return nullptr;
#endif
}

#endif // ENABLE(MEDIA_STREAM) || ENABLE(WEB_CODECS)

#if ENABLE(MEDIA_STREAM)

ExceptionOr<Ref<MediaStream>> HTMLCanvasElement::captureStream(std::optional<double>&& frameRequestRate)
{
    if (!originClean())
        return Exception(ExceptionCode::SecurityError, "Canvas is tainted"_s);
    Ref document = this->document();
    if (document->settings().webAPIStatisticsEnabled())
        ResourceLoadObserver::singleton().logCanvasRead(document.get());

    if (frameRequestRate && frameRequestRate.value() < 0)
        return Exception(ExceptionCode::NotSupportedError, "frameRequestRate is negative"_s);

    auto track = CanvasCaptureMediaStreamTrack::create(document.get(), *this, WTF::move(frameRequestRate));
    auto stream = MediaStream::create(document.get());
    stream->addTrack(track);
    return stream;
}
#endif

SecurityOrigin* HTMLCanvasElement::securityOrigin() const
{
    return &protect(document())->securityOrigin();
}

NativeImage* HTMLCanvasElement::copiedImage() const
{
    if (!m_copiedImage) {
        m_copiedImage = copyNativeImage();
        // The next contents update has to drop m_copiedImage again.
        clearPendingEntireContentsUpdate();
    }
    return m_copiedImage.get();
}

bool HTMLCanvasElement::virtualHasPendingActivity() const
{
#if ENABLE(WEBGL)
    if (m_hasRelevantWebGLEventListener) {
        // This runs on a GC thread.
        SUPPRESS_UNCOUNTED_LOCAL auto* context = dynamicDowncast<WebGLRenderingContextBase>(m_context);
        // WebGL rendering context may fire contextlost / contextrestored events at any point.
        return context && !context->isContextUnrecoverablyLost();
    }
#endif

    return false;
}

void HTMLCanvasElement::eventListenersDidChange()
{
#if ENABLE(WEBGL)
    auto& eventNames = WebCore::eventNames();
    m_hasRelevantWebGLEventListener = hasEventListeners(eventNames.webglcontextlostEvent)
        || hasEventListeners(eventNames.webglcontextrestoredEvent);
#endif
}

void HTMLCanvasElement::didMoveToNewDocument(Document& oldDocument, Document& newDocument)
{
    ActiveDOMObject::didMoveToNewDocument(newDocument);
    if (RefPtr context = renderingContext()) {
        context->stopRecordingForPrinting();
        oldDocument.removeCanvasNeedingPreparationForDisplayOrFlush(*context);
        newDocument.addCanvasNeedingPreparationForDisplayOrFlush(*context);
    }
    oldDocument.cancelCanvasPaintEvent(*this);
    HTMLElement::didMoveToNewDocument(oldDocument, newDocument);
}

bool HTMLCanvasElement::needsPreparationForDisplay()
{
    return m_context && protect(m_context.get())->needsPreparationForDisplay();
}

void HTMLCanvasElement::prepareForDisplay()
{
    ASSERT(needsPreparationForDisplay());

    bool shouldPrepare = true;
#if ENABLE(WEBGL)
    // FIXME: Currently the below prepare skip logic is conservative and applies only to
    // WebGL elements.
    if (is<WebGLRenderingContextBase>(m_context)) {
        // If the canvas is not in the document body, then it won't be
        // composited and thus doesn't need preparation. Unfortunately
        // it can't tell at the time it was added to the list, since it
        // could be inserted or removed from the document body afterwards.
        shouldPrepare = isInTreeScope() || hasDisplayBufferObservers();
    }
#endif
    if (!shouldPrepare)
        return;
    if (m_context)
        protect(m_context.get())->prepareForDisplay();
    notifyObserversCanvasDisplayBufferPrepared();
}

void HTMLCanvasElement::dynamicRangeLimitDidChange(PlatformDynamicRangeLimit dynamicRangeLimit)
{
    if (m_dynamicRangeLimit == dynamicRangeLimit)
        return;

    m_dynamicRangeLimit = dynamicRangeLimit;
#if ENABLE(PIXEL_FORMAT_RGBA16F)
    if (m_context)
        protect(m_context.get())->setDynamicRangeLimit(dynamicRangeLimit);
#endif // ENABLE(PIXEL_FORMAT_RGBA16F)
}

std::optional<double> HTMLCanvasElement::getContextEffectiveDynamicRangeLimitValue() const
{
    if (m_context)
        return protect(m_context.get())->getEffectiveDynamicRangeLimitValue();
    return std::nullopt;
}

bool HTMLCanvasElement::isControlledByOffscreen() const
{
    return m_context && m_context->isPlaceholder();
}

void HTMLCanvasElement::queueTaskKeepingObjectAlive(TaskSource source, Function<void(CanvasBase&)>&& task)
{
    ActiveDOMObject::queueTaskKeepingObjectAlive(*this, source, [task = WTF::move(task)](auto& element) mutable {
        task(element);
    });
}

void HTMLCanvasElement::dispatchEvent(Event& event)
{
    Node::dispatchEvent(event);
}

std::unique_ptr<CSSParserContext> HTMLCanvasElement::createCSSParserContext() const
{
    return makeUnique<CSSParserContext>(protect(document()).get());
}

WebCoreOpaqueRoot root(HTMLCanvasElement* canvas)
{
    return root(static_cast<Node*>(canvas));
}

}
