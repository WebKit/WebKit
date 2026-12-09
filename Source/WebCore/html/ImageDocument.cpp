/*
 * Copyright (C) 2006-2025 Apple Inc. All rights reserved.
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
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE. 
 */

#include "config.h"
#include "ImageDocument.h"

#include "CachedImage.h"
#include "Chrome.h"
#include "ChromeClient.h"
#include "ContainerNodeInlines.h"
#include "DocumentLoader.h"
#include "DocumentPage.h"
#include "DocumentView.h"
#include "EventListener.h"
#include "EventNames.h"
#include "FrameDestructionObserverInlines.h"
#include "FrameLoader.h"
#include "GCWeak.h"
#include "HTMLBodyElement.h"
#include "HTMLHeadElement.h"
#include "HTMLHtmlElement.h"
#include "HTMLImageElement.h"
#include "HTMLNames.h"
#include "Image.h"
#include "JSHTMLDocument.h"
#include "JSHTMLImageElement.h"
#include "LayoutSize.h"
#include "LocalDOMWindow.h"
#include "LocalFrame.h"
#include "LocalFrameLoaderClient.h"
#include "LocalFrameView.h"
#include "LocalizedStrings.h"
#include "MIMETypeRegistry.h"
#include "MouseEvent.h"
#include "Page.h"
#include "RawDataDocumentParser.h"
#include "RenderElement.h"
#include "RenderElementInlines.h"
#include "Settings.h"
#include "UserScriptTypes.h"
#include <wtf/MathExtras.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/URLEscapeSequences.h>
#include <wtf/text/MakeString.h>

namespace WebCore {

WEBCORE_MAKE_NODE_ALLOCATED_IMPL_WITH_WRAPPER(ImageDocument, HTMLDocument);

using namespace HTMLNames;

#if !PLATFORM(IOS_FAMILY)
class ImageEventListener final : public EventListener {
public:
    NODELETE static Ref<ImageEventListener> create(ImageDocument& document) { return adoptRef(*new ImageEventListener(document)); }

private:
    explicit ImageEventListener(ImageDocument& document)
        : EventListener(ImageEventListenerType)
        , m_document(document)
    {
    }

    bool operator==(const EventListener&) const override;
    void handleEvent(ScriptExecutionContext&, Event&) override;

    GCWeak<ImageDocument, WeakPtrImplWithEventTargetData> m_document;
};
#endif

class ImageDocumentParser final : public RawDataDocumentParser {
public:
    static Ref<ImageDocumentParser> create(ImageDocument& document)
    {
        return adoptRef(*new ImageDocumentParser(document));
    }

private:
    explicit ImageDocumentParser(ImageDocument& document)
        : RawDataDocumentParser(document)
    {
    }

    ImageDocument& document() const;

    void appendBytes(DocumentWriter&, std::span<const uint8_t>) override;
    void finish() override;
};

class ImageDocumentElement final : public HTMLImageElement {
    WEBCORE_MAKE_NODE_ALLOCATED(ImageDocumentElement);
public:
    static ImageDocumentElement& create(ImageDocument&);

private:
    explicit ImageDocumentElement(ImageDocument& document)
        : HTMLImageElement(imgTag, document)
        , m_imageDocument(document)
    {
    }

    virtual ~ImageDocumentElement();
    void didMoveToNewDocument(Document& oldDocument, Document& newDocument) override;

    GCWeak<ImageDocument, WeakPtrImplWithEventTargetData> m_imageDocument;
};

WEBCORE_MAKE_NODE_ALLOCATED_IMPL_WITH_WRAPPER(ImageDocumentElement, HTMLImageElement);

inline ImageDocumentElement& ImageDocumentElement::create(ImageDocument& document)
{
    auto& image = *new ImageDocumentElement(document);
    image.suspendIfNeeded();
    return image;
}

// --------

HTMLImageElement* ImageDocument::imageElement() const
{
    return m_imageElement.get();
}

LayoutSize ImageDocument::imageSize()
{
    auto* imageElement = m_imageElement.get();
    ASSERT(imageElement);
    updateStyleIfNeeded();
    CheckedPtr renderer = imageElement->renderer();
    if (!renderer)
        return { };
    auto size = renderer->usedZoomedImageSize();
    if (!size)
        return { };
    return LayoutSize(*size);
}

void ImageDocument::updateDuringParsing()
{
    if (!settings().areImagesEnabled())
        return;

    if (!m_imageElement)
        createDocumentStructure();

    if (!frame())
        return;

    if (RefPtr buffer = protect(loader())->mainResourceData()) {
        if (auto* imageElement = m_imageElement.get()) {
            if (RefPtr cachedImage = imageElement->cachedImage())
                cachedImage->updateBuffer(*buffer);
        }
    }

    imageUpdated();
}

void ImageDocument::finishedParsing()
{
    if (parser()->isStopped()) {
        HTMLDocument::finishedParsing();
        return;
    }

    if (auto* imageElement = m_imageElement.get(); imageElement && imageElement->cachedImage()) {
        RefPtr cachedImage = *imageElement->cachedImage();
        Ref loader = *this->loader();
        RefPtr data = loader->mainResourceData();

        // If this is a multipart image, make a copy of the current part, since the resource data
        // will be overwritten by the next part.
        if (data && loader->isLoadingMultipartContent())
            data = data->copy();

        cachedImage->finishLoading(data.get(), { });
        cachedImage->finish();

        updateStyleIfNeeded();
        RefPtr sourceImage = imageElement->sourceImage();
        auto naturalDimensions = sourceImage ? sourceImage->naturalDimensions(imageElement->renditionOptionsForSourceImage()) : NaturalDimensions::none();
        auto size = flooredIntSize(FloatSize { naturalDimensions.width.value_or(0), naturalDimensions.height.value_or(0) });
        if (size.width()) {
            // Compute the title. We use the decoded filename of the resource, falling
            // back on the hostname if there is no path.
            String name = decodeURLEscapeSequences(url().lastPathComponent());
            if (name.isEmpty())
                name = url().host().toString();
            setTitle(imageTitle(name, size));
        }

        imageUpdated();
    }

    HTMLDocument::finishedParsing();
}

NODELETE inline ImageDocument& ImageDocumentParser::document() const
{
    // Only used during parsing, so document is guaranteed to be non-null.
    ASSERT(RawDataDocumentParser::document());
    return downcast<ImageDocument>(*RawDataDocumentParser::document());
}

void ImageDocumentParser::appendBytes(DocumentWriter&, std::span<const uint8_t>)
{
    document().updateDuringParsing();
}

void ImageDocumentParser::finish()
{
    document().finishedParsing();
}

ImageDocument::ImageDocument(LocalFrame& frame, const URL& url)
    : HTMLDocument(&frame, frame.settings(), url, { }, { DocumentClass::Image })
    , m_imageElement(nullptr)
    , m_imageSizeIsKnown(false)
#if !PLATFORM(IOS_FAMILY)
    , m_didShrinkImage(false)
#endif
    , m_shouldShrinkImage(frame.settings().shrinksStandaloneImagesToFit() && frame.isMainFrame())
{
    setCompatibilityMode(DocumentCompatibilityMode::NoQuirksMode);
    lockCompatibilityMode();
}
    
Ref<DocumentParser> ImageDocument::createParser()
{
    return ImageDocumentParser::create(*this);
}

void ImageDocument::createDocumentStructure()
{
    auto& rootElement = HTMLHtmlElement::create(*this);
    rootElement.setAttribute(styleAttr, "color-scheme: light dark; height: 100%"_s);
    appendChild(rootElement);

    if (RefPtr localFrame = frame())
        localFrame->injectUserScripts(UserScriptInjectionTime::DocumentStart);

    // We need a <head> so that the call to setTitle() later on actually has an <head> to append to <title> to.
    auto& head = HTMLHeadElement::create(*this);
    rootElement.appendChild(head);

    RefPtr documentLoader = loader();
    auto& body = HTMLBodyElement::create(*this);
    body.setAttribute(styleAttr, "margin: 0px; height: 100%"_s);
    if (documentLoader && MIMETypeRegistry::isPDFMIMEType(documentLoader->responseMIMEType()))
        body.setInlineStyleProperty(CSSPropertyID::BackgroundColor, "white"_s);
    rootElement.appendChild(body);
    
    auto& imageElement = ImageDocumentElement::create(*this);
    if (m_shouldShrinkImage)
        imageElement.setAttribute(styleAttr, "-webkit-user-select:none; display:block; margin:auto; padding:env(safe-area-inset-top) env(safe-area-inset-right) env(safe-area-inset-bottom) env(safe-area-inset-left);"_s);
    else
        imageElement.setAttribute(styleAttr, "-webkit-user-select:none; display:block; padding:env(safe-area-inset-top) env(safe-area-inset-right) env(safe-area-inset-bottom) env(safe-area-inset-left);"_s);
    imageElement.setLoadManually(true);
    imageElement.setAttributeWithoutSynchronization(srcAttr, AtomString { url().string() });
    if (RefPtr cachedImage = imageElement.cachedImage(); documentLoader && cachedImage)
        cachedImage->setResponse(ResourceResponse { documentLoader->response() });
    body.appendChild(imageElement);
    imageElement.setLoadManually(false);
    
    if (m_shouldShrinkImage) {
#if PLATFORM(IOS_FAMILY)
        // Set the viewport to be in device pixels (rather than the default of 980).
        processViewport("width=device-width,viewport-fit=cover"_s, ViewportArguments::Type::ImageDocument);
#else
        Ref listener = ImageEventListener::create(*this);
        imageElement.addEventListener(eventNames().clickEvent, WTF::move(listener));
#endif
    }

    m_imageElement = imageElement;
}

void ImageDocument::imageUpdated()
{
    ASSERT(m_imageElement);

    if (m_imageSizeIsKnown)
        return;

    LayoutSize imageSize = this->imageSize();
    if (imageSize.isEmpty())
        return;

    m_imageSizeIsKnown = true;

    if (m_shouldShrinkImage) {
#if PLATFORM(IOS_FAMILY)
        FloatSize screenSize = page()->chrome().screenSize();
        if (imageSize.width() > screenSize.width())
            processViewport(makeString("width="_s, imageSize.width().toInt(), ",viewport-fit=cover"_s), ViewportArguments::Type::ImageDocument);

        if (page())
            page()->chrome().client().imageOrMediaDocumentSizeChanged(IntSize(imageSize.width(), imageSize.height()));
#else
        // Call didChangeViewSize for its side effect of sizing the image.
        didChangeViewSize();
#endif
    }
}

#if !PLATFORM(IOS_FAMILY)
float ImageDocument::scale()
{
    if (!m_imageElement)
        return 1;

    RefPtr view = this->view();
    if (!view)
        return 1;

    LayoutSize imageSize = this->imageSize();

    IntSize viewportSize = view->visibleSize();
    float widthScale = viewportSize.width() / imageSize.width().toFloat();
    float heightScale = viewportSize.height() / imageSize.height().toFloat();

    return std::min(widthScale, heightScale);
}

void ImageDocument::resizeImageToFit()
{
    auto* imageElement = m_imageElement.get();
    if (!imageElement)
        return;

    LayoutSize imageSize = this->imageSize();

    float scale = this->scale();
    imageElement->setIntegralAttribute(widthAttr, imageSize.width() * scale);
    imageElement->setIntegralAttribute(heightAttr, imageSize.height() * scale);

    imageElement->setInlineStyleProperty(CSSPropertyID::Cursor, CSSValueID::ZoomIn);
}

void ImageDocument::restoreImageSize()
{
    if (!m_imageSizeIsKnown)
        return;

    auto* imageElement = m_imageElement.get();
    if (!imageElement)
        return;

    LayoutSize imageSize = this->imageSize();
    imageElement->setUnsignedIntegralAttribute(widthAttr, imageSize.width().toUnsigned());
    imageElement->setUnsignedIntegralAttribute(heightAttr, imageSize.height().toUnsigned());

    if (imageFitsInWindow())
        imageElement->removeInlineStyleProperty(CSSPropertyID::Cursor);
    else
        imageElement->setInlineStyleProperty(CSSPropertyID::Cursor, CSSValueID::ZoomOut);

    m_didShrinkImage = false;
}

bool ImageDocument::imageFitsInWindow()
{
    if (!m_imageElement)
        return true;

    RefPtr view = this->view();
    if (!view)
        return true;

    LayoutSize imageSize = this->imageSize();
    IntSize viewportSize = view->visibleSize();
    return imageSize.width() <= viewportSize.width() && imageSize.height() <= viewportSize.height();
}

void ImageDocument::didChangeViewSize()
{
    if (!m_imageSizeIsKnown)
        return;

    auto* imageElement = m_imageElement.get();
    if (!imageElement)
        return;

    bool fitsInWindow = imageFitsInWindow();

    // If the image has been explicitly zoomed in, restore the cursor if the image fits
    // and set it to a zoom out cursor if the image doesn't fit
    if (!m_shouldShrinkImage) {
        if (fitsInWindow)
            imageElement->removeInlineStyleProperty(CSSPropertyID::Cursor);
        else
            imageElement->setInlineStyleProperty(CSSPropertyID::Cursor, CSSValueID::ZoomOut);
        return;
    }

    if (m_didShrinkImage) {
        // If the window has been resized so that the image fits, restore the image size,
        // otherwise update the restored image size.
        if (fitsInWindow)
            restoreImageSize();
        else
            resizeImageToFit();
    } else {
        // If the image isn't resized but needs to be, then resize it.
        if (!fitsInWindow) {
            resizeImageToFit();
            m_didShrinkImage = true;
        }
    }
}

void ImageDocument::imageClicked(int x, int y)
{
    if (!m_imageSizeIsKnown || imageFitsInWindow())
        return;

    m_shouldShrinkImage = !m_shouldShrinkImage;

    if (m_shouldShrinkImage) {
        // Call didChangeViewSize for its side effect of sizing the image.
        didChangeViewSize();
    } else {
        restoreImageSize();

        updateLayout();

        RefPtr view = this->view();
        if (!view)
            return;

        float scale = this->scale();

        auto viewportSize = view->visibleSize();
        int scrollX = truncateFloatToInt32(x / scale - viewportSize.width() / 2.0f);
        int scrollY = truncateFloatToInt32(y / scale - viewportSize.height() / 2.0f);

        view->setScrollPosition(IntPoint(scrollX, scrollY));
    }
}

void ImageEventListener::handleEvent(ScriptExecutionContext&, Event& event)
{
    auto* document = m_document.get();
    if (auto* mouseEvent = dynamicDowncast<MouseEvent>(event); mouseEvent && isAnyClick(event) && document)
        document->imageClicked(mouseEvent->offsetX(), mouseEvent->offsetY());
}

bool ImageEventListener::operator==(const EventListener& other) const
{
    // All ImageEventListener objects compare as equal; OK since there is only one per document.
    return other.type() == ImageEventListenerType;
}
#endif

// --------

ImageDocumentElement::~ImageDocumentElement() = default;

void ImageDocumentElement::didMoveToNewDocument(Document& oldDocument, Document& newDocument)
{
    if (auto* imageDocument = std::exchange(m_imageDocument, nullptr).get())
        imageDocument->disconnectImageElement();
    HTMLImageElement::didMoveToNewDocument(oldDocument, newDocument);
}

}
