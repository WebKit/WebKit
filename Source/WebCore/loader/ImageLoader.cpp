/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 * Copyright (C) 2004-2026 Apple Inc. All rights reserved.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 */

#include "config.h"
#include "ImageLoader.h"

#include "ArchiveResource.h"
#include "BitmapImage.h"
#include "CachedImage.h"
#include "CachedResourceLoader.h"
#include "CachedResourceRequest.h"
#include "Chrome.h"
#include "ChromeClient.h"
#include "ContainerNodeInlines.h"
#include "CookieJar.h"
#include "CrossOriginAccessControl.h"
#include "DocumentLoader.h"
#include "DocumentPage.h"
#include "DocumentResourceLoader.h"
#include "DocumentSecurityOrigin.h"
#include "DocumentView.h"
#include "ElementInlines.h"
#include "Event.h"
#include "EventNames.h"
#include "EventSender.h"
#include "FrameDestructionObserverInlines.h"
#include "FrameLoader.h"
#include "HTMLImageElement.h"
#include "HTMLNames.h"
#include "HTMLObjectElement.h"
#include "HTMLPlugInElement.h"
#include "HTMLSrcsetParser.h"
#include "ImageRequestState.h"
#include "InspectorInstrumentation.h"
#include "JSDOMPromiseDeferred.h"
#include "LazyLoadElementObserver.h"
#include "LazyLoading.h"
#include "LegacyRenderSVGImage.h"
#include "LocalFrame.h"
#include "Logging.h"
#include "MemoryCache.h"
#include "Page.h"
#include "RenderImage.h"
#include "RenderSVGImage.h"
#include "SVGElementTypeHelpers.h"
#include "SVGImageElement.h"
#include "StyleCachedImage.h"
#include <JavaScriptCore/HeapCellInlines.h>
#include <wtf/Borrow.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/Scope.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/TextStream.h>

#if ENABLE(SPATIAL_IMAGE_CONTROLS)
#include "SpatialImageControls.h"
#endif

#if ASSERT_ENABLED
// ImageLoader objects are allocated as members of other objects, so generic pointer check would always fail.
namespace WTF {

template<> struct ValueCheck<WebCore::ImageLoader*> {
    typedef WebCore::ImageLoader* TraitType;
    static void checkConsistency(const WebCore::ImageLoader* p)
    {
        if (!p)
            return;
        ValueCheck<WebCore::Element*>::checkConsistency(&p->element());
    }
};

} // namespace WTF
#endif // ASSERT_ENABLED

namespace WebCore {

#if !LOG_DISABLED
static TextStream& operator<<(TextStream& ts, LazyImageLoadState state)
{
    switch (state) {
    case LazyImageLoadState::None: ts << "None"_s; break;
    case LazyImageLoadState::Deferred: ts << "Deferred"_s; break;
    case LazyImageLoadState::LoadImmediately: ts << "LoadImmediately"_s; break;
    case LazyImageLoadState::FullImage: ts << "FullImage"_s; break;
    }

    return ts;
}

static TextStream& operator<<(TextStream& ts, ImageLoading loading)
{
    switch (loading) {
    case ImageLoading::Immediate: ts << "Immediate"_s; break;
    case ImageLoading::DeferredUntilVisible: ts << "DeferredUntilVisible"_s; break;
    }

    return ts;
}
#endif // !LOG_DISABLED

static ImageEventSender& loadEventSenderSingleton()
{
    static NeverDestroyed<ImageEventSender> sender;
    return sender;
}

NODELETE static inline bool pageIsBeingDismissed(Document& document)
{
    auto* frame = document.frame();
    return frame && frame->loader().pageDismissalEventBeingDispatched() != FrameLoader::PageDismissalType::None;
}

// https://html.spec.whatwg.org/multipage/images.html#updating-the-image-data:list-of-available-images
static bool canReuseFromListOfAvailableImages(const CachedResourceRequest& request, Document& document)
{
    RefPtr resource = MemoryCache::singleton().resourceForRequest(request.resourceRequest(), document.page()->sessionID());
    if (!resource || resource->isLoading() || resource->stillNeedsLoad() || resource->isPreloaded())
        return false;

    if (resource->options().mode == FetchOptions::Mode::Cors && !protect(document.securityOrigin())->isSameOriginAs(*protect(resource->origin())))
        return false;

    if (resource->options().mode != request.options().mode || resource->options().credentials != request.options().credentials)
        return false;

    return true;
}

ImageLoader::ImageLoader(Element& element)
    : m_element(element)
    , m_derefElementTimer(*this, &ImageLoader::timerFired)
    , m_hasPendingBeforeLoadEvent(false)
    , m_hasPendingLoadEvent(false)
    , m_hasPendingErrorEvent(false)
    , m_imageComplete(true)
    , m_loadManually(false)
    , m_elementIsProtected(false)
{
}

ImageLoader::~ImageLoader()
{
    if (RefPtr image = m_image)
        image->removeClient(*this);

    ASSERT(m_hasPendingLoadEvent || m_hasPendingErrorEvent || !loadEventSenderSingleton().hasPendingEvents(*this));
    if (m_hasPendingLoadEvent || m_hasPendingErrorEvent)
        loadEventSenderSingleton().cancelEvent(*this);
}

void ImageLoader::ref() const
{
    m_element->ref();
}

void ImageLoader::deref() const
{
    m_element->deref();
}

void ImageLoader::clearImage()
{
    clearImageWithoutConsideringPendingLoadEvent();

    // Only consider updating the protection ref-count of the Element immediately before returning
    // from this function as doing so might result in the destruction of this ImageLoader.
    updatedHasPendingEvent();
}

void ImageLoader::clearImageWithoutConsideringPendingLoadEvent()
{
    LOG_WITH_STREAM(LazyLoading, stream << "ImageLoader " << this << " clearImageWithoutConsideringPendingLoadEvent");

    ASSERT(m_failedLoadURL.isEmpty());
    if (RefPtr oldImage = std::exchange(m_image, nullptr)) {
        m_hasPendingBeforeLoadEvent = false;
        if (m_hasPendingLoadEvent || m_hasPendingErrorEvent) {
            loadEventSenderSingleton().cancelEvent(*this);
            m_hasPendingLoadEvent = m_hasPendingErrorEvent = false;
        }
        m_imageComplete = true;
        oldImage->removeClient(*this);
        if (RefPtr imageElement = dynamicDowncast<HTMLImageElement>(element()))
            imageElement->clearImageAnimationTimeline();
    }

    withImageRenderer([](auto& renderer) {
        renderer.resetImageAnimation();
    });
}

void ImageLoader::updateFromElement(RelevantMutation relevantMutation)
{
    // This is implementing https://html.spec.whatwg.org/#update-the-image-data
    //
    // If we're not making renderers for the page, then don't load images. We don't want to slow
    // down the raw HTML parsing case by loading images we don't intend to display.
    Ref element = this->element();
    Ref document = element->document();
    if (!document->canEverRender())
        return;

    auto attr = element->imageSourceURL();

    LOG_WITH_STREAM(LazyLoading, stream << "ImageLoader " << this << " updateFromElement, current URL is " << attr);

    // Avoid loading a URL we already failed to load.
    if (!m_failedLoadURL.isEmpty() && attr == m_failedLoadURL)
        return;

    RefPtr<CachedImage> newImage;

    // Do not load any image if the 'src' attribute is missing.
    if (attr.isNull()) {
        didUpdateCachedImage(relevantMutation, WTF::move(newImage));
        return;
    }

    // Fire an error event if the URL contains only whitespace. However, if this is a lazily-loaded
    // image that is not yet connected, defer the error until the element is inserted into a document
    // (which re-runs this algorithm), matching the deferral of a lazily-loaded network request.
    if (StringView(attr).containsOnly<isASCIIWhitespace<char16_t>>()) {
        m_failedLoadURL = attr;
        if (LazyLoading::isLazyLoadable(element) && !element->isConnected()) {
            loadEventSenderSingleton().cancelEvent(*this, eventNames().errorEvent);
            m_hasPendingErrorEvent = false;
            m_imageComplete = true;
        } else {
            m_hasPendingErrorEvent = true;
            loadEventSenderSingleton().dispatchEventSoon(*this, eventNames().errorEvent);
        }
        didUpdateCachedImage(relevantMutation, WTF::move(newImage));
        return;
    }

    // Set up resource loading options.
    ResourceLoaderOptions options = CachedResourceLoader::defaultCachedResourceOptions();
    auto loadingForElementInShadowTree = element->isInUserAgentShadowTree() || m_elementIsUserAgentShadowRootResource;
    options.contentSecurityPolicyImposition = loadingForElementInShadowTree ? ContentSecurityPolicyImposition::SkipPolicyCheck : ContentSecurityPolicyImposition::DoPolicyCheck;
    options.shouldEnableContentExtensionsCheck = loadingForElementInShadowTree ? ShouldEnableContentExtensionsCheck::No : ShouldEnableContentExtensionsCheck::Yes;
    options.loadedFromPluginElement = is<HTMLPlugInElement>(element) ? LoadedFromPluginElement::Yes : LoadedFromPluginElement::No;
    options.sameOriginDataURLFlag = SameOriginDataURLFlag::Set;
    options.serviceWorkersMode = is<HTMLPlugInElement>(element) ? ServiceWorkersMode::None : ServiceWorkersMode::All;
    RefPtr imageElement = dynamicDowncast<HTMLImageElement>(element);
    if (imageElement) {
        options.referrerPolicy = imageElement->referrerPolicy();
        options.priority = imageElement->fetchPriority();
        if (imageElement->usesSrcsetOrPicture())
            options.initiator = Initiator::Imageset;
    } else if (RefPtr svgImageElement = dynamicDowncast<SVGImageElement>(element))
        options.referrerPolicy = svgImageElement->referrerPolicy();

    auto crossOriginAttribute = element->attributeWithoutSynchronization(HTMLNames::crossoriginAttr);

    // Use URL from original request for same URL loads in order to preserve the original base URL.
    URL imageURL;
    if (RefPtr image = m_image; image && attr == m_pendingURL)
        imageURL = image->url();
    else {
        if (imageElement) {
            // It is possible that attributes are bulk-set via Element::parserSetAttributes. In that case, it is possible that attribute vectors are already configured,
            // but corresponding attributeChanged is not called yet. This causes inconsistency in HTMLImageElement. Eventually, we will get the consistent state, but
            // if "src" attributeChanged is not called yet, imageURL can be invalid and it does not work well for ResourceRequest.
            // In this case, we should behave same as attr.isNull().
            imageURL = imageElement->currentURL();
            if (imageURL.isNull()) {
                didUpdateCachedImage(relevantMutation, WTF::move(newImage));
                return;
            }
        } else
            imageURL = document->encodingParseURL(attr);
        m_pendingURL = attr;

        // If only the fragment changed, the CachedImage can stay the same. Don't reuse m_styleImage for it, since it has the old URL.
        if (m_styleImage && protect(m_styleImage)->url().resolved != imageURL)
            m_styleImage = nullptr;
    }
    ResourceRequest resourceRequest(WTF::move(imageURL));
    resourceRequest.setInspectorInitiatorNodeIdentifier(InspectorInstrumentation::identifierForNode(element));
    resourceRequest.setShouldBlockThirdPartyStorage(document->shouldBlockThirdPartyStorage());
    resourceRequest.setFirstPartyForCookies(document->firstPartyForCookies());

    auto request = createPotentialAccessControlRequest(WTF::move(resourceRequest), WTF::move(options), document, crossOriginAttribute);
    request.setInitiator(element);

    if (m_loadManually) {
        Ref cachedResourceLoader = document->cachedResourceLoader();
        bool autoLoadOtherImages = cachedResourceLoader->autoLoadImages();
        cachedResourceLoader->setAutoLoadImages(false);
        RefPtr page = m_element->document().page();
        // FIXME: We shouldn't do an explicit `new` here.
        newImage = adoptRef(*new CachedImage(WTF::move(request), page->sessionID(), &page->cookieJar()));
        newImage->setStatus(CachedResource::Pending);
        newImage->setLoading(true);
        cachedResourceLoader->m_documentResources.set(newImage->url().string(), *newImage);
        cachedResourceLoader->setAutoLoadImages(autoLoadOtherImages);
    } else {
#if !LOG_DISABLED
        auto oldState = m_lazyImageLoadState;
#endif
        if (m_lazyImageLoadState == LazyImageLoadState::None && LazyLoading::isLazyLoadable(element) && !canReuseFromListOfAvailableImages(request, document)) {
            m_lazyImageLoadState = LazyImageLoadState::Deferred;
            request.setIgnoreForRequestCount(true);
        }
        auto imageLoading = (m_lazyImageLoadState == LazyImageLoadState::Deferred) ? ImageLoading::DeferredUntilVisible : ImageLoading::Immediate;
        newImage = protect(document->cachedResourceLoader())->requestImage(WTF::move(request), imageLoading).value_or(nullptr);
        LOG_WITH_STREAM(LazyLoading, stream << "ImageLoader " << this << " updateFromElement " << element.get() << " - state changed from " << oldState << " to " << m_lazyImageLoadState << ", loading is " << imageLoading << " new image " << newImage.get());
    }

#if ENABLE(MULTI_REPRESENTATION_HEIC)
    // Adaptive image glyphs need to load both the high fidelity HEIC and the
    // fallback PNG resource, as both resources are treated as an atomic unit.
    if (imageElement && imageElement->isMultiRepresentationHEIC()) {
        auto fallbackURL = imageElement->getURLAttribute(HTMLNames::srcAttr);
        if (!fallbackURL.isNull()) {
            ResourceLoaderOptions fallbackOptions = CachedResourceLoader::defaultCachedResourceOptions();
            fallbackOptions.contentSecurityPolicyImposition = loadingForElementInShadowTree ? ContentSecurityPolicyImposition::SkipPolicyCheck : ContentSecurityPolicyImposition::DoPolicyCheck;
            fallbackOptions.sameOriginDataURLFlag = SameOriginDataURLFlag::Set;

            ResourceRequest fallbackResourceRequest(WTF::move(fallbackURL));
            fallbackResourceRequest.setInspectorInitiatorNodeIdentifier(InspectorInstrumentation::identifierForNode(*imageElement));

            auto fallbackRequest = createPotentialAccessControlRequest(WTF::move(fallbackResourceRequest), WTF::move(fallbackOptions), document, crossOriginAttribute);
            fallbackRequest.setInitiator(*imageElement);

            protect(document->cachedResourceLoader())->requestImage(WTF::move(fallbackRequest));
        }
    }
#endif

    // If we do not have an image here, it means that a cross-site
    // violation occurred, or that the image was blocked via Content
    // Security Policy, or the page is being dismissed. Trigger an
    // error event if the page is not being dismissed.
    bool requestFailed = !newImage && !pageIsBeingDismissed(document);
    if (requestFailed) {
        m_failedLoadURL = attr;
        m_hasPendingErrorEvent = true;
        loadEventSenderSingleton().dispatchEventSoon(*this, eventNames().errorEvent);
    } else
        clearFailedLoadURL();

    didUpdateCachedImage(relevantMutation, WTF::move(newImage));

    if (requestFailed)
        m_imageComplete = false;
}

void ImageLoader::didUpdateCachedImage(RelevantMutation relevantMutation, RefPtr<CachedImage>&& newImage)
{
    LOG_WITH_STREAM(LazyLoading, stream << "ImageLoader " << this << " didUpdateCachedImage " << newImage.get());

    Ref document = element().document();

    RefPtr imageElement = dynamicDowncast<HTMLImageElement>(element());
    auto pixelDensity = imageElement ? imageElement->currentPixelDensity() : 1;
    bool pixelDensityChanged = std::exchange(m_pixelDensity, pixelDensity) != pixelDensity;
    if (pixelDensityChanged)
        m_styleImage = nullptr;

    RefPtr oldImage = m_image;
    if (newImage != oldImage || relevantMutation == RelevantMutation::Yes) {
        LOG_WITH_STREAM(LazyLoading, stream << " switching from old image " << oldImage.get() << " to image " << newImage.get() << " " << (newImage ? newImage->url() : URL()));

        if (newImage != oldImage && hasPendingDecodePromises())
            rejectDecodePromises("Aborted by source change."_s);

        m_hasPendingBeforeLoadEvent = false;
        if (m_hasPendingLoadEvent) {
            loadEventSenderSingleton().cancelEvent(*this, eventNames().loadEvent);
            m_hasPendingLoadEvent = false;
        }

        // Cancel error events that belong to the previous load, which is now cancelled by changing the src attribute.
        // If newImage is null and m_hasPendingErrorEvent is true, we know the error event has been just posted by
        // this load and we should not cancel the event.
        // FIXME: If both previous load and this one got blocked with an error, we can receive one error event instead of two.
        if (m_hasPendingErrorEvent && newImage) {
            loadEventSenderSingleton().cancelEvent(*this, eventNames().errorEvent);
            m_hasPendingErrorEvent = false;
        }

        m_image = newImage;
        if (newImage != oldImage) {
            if (imageElement)
                imageElement->clearImageAnimationTimeline();
        }
        m_hasPendingBeforeLoadEvent = !document->isImageDocument() && newImage;
        m_hasPendingLoadEvent = newImage;
        m_imageComplete = !newImage;

        if (newImage) {
            if (!document->isImageDocument())
                dispatchPendingBeforeLoadEvent();
            else
                updateRenderer();

            if (m_lazyImageLoadState == LazyImageLoadState::Deferred)
                LazyLoadElementObserver::observe(protect(element()));

            // If newImage is cached, addClient() will result in the load event
            // being queued to fire.
            newImage->addClient(*this);
        } else
            resetLazyImageLoading(protect(element().document()));

        if (oldImage) {
            oldImage->removeClient(*this);
            updateRenderer();
        }
    } else
        updateRenderer();

    withImageRenderer([](auto& renderer) {
        renderer.resetImageAnimation();
    });

    // Only consider updating the protection ref-count of the Element immediately before returning
    // from this function as doing so might result in the destruction of this ImageLoader.
    updatedHasPendingEvent();
}

void ImageLoader::updateFromElementIgnoringPreviousError(RelevantMutation relevantMutation)
{
    clearFailedLoadURL();
    updateFromElement(relevantMutation);
}

void ImageLoader::updateFromElementIgnoringPreviousErrorToSameValue()
{
    if (!m_image || !m_image->allowsCaching() || !m_failedLoadURL.isEmpty() || element().document().activeServiceWorker()) {
        updateFromElementIgnoringPreviousError(RelevantMutation::Yes);
        return;
    }
    if (m_hasPendingLoadEvent || !m_pendingURL.isEmpty())
        return;
    ASSERT(m_image);
    m_hasPendingLoadEvent = true;
    notifyFinished(*protect(image()), NetworkLoadMetrics { });
}

static inline void resolvePromises(Vector<Ref<DeferredPromise>>& promises)
{
    ASSERT(!promises.isEmpty());
    auto promisesToBeResolved = std::exchange(promises, { });
    for (auto& promise : borrow(promisesToBeResolved))
        promise->resolve();
}

static inline void rejectPromises(Vector<Ref<DeferredPromise>>& promises, ASCIILiteral message)
{
    ASSERT(!promises.isEmpty());
    auto promisesToBeRejected = std::exchange(promises, { });
    for (auto& promise : borrow(promisesToBeRejected))
        promise->reject(Exception { ExceptionCode::EncodingError, message });
}

inline void ImageLoader::resolveDecodePromises()
{
    resolvePromises(m_decodingPromises);
}

inline void ImageLoader::rejectDecodePromises(ASCIILiteral message)
{
    rejectPromises(m_decodingPromises, message);
}

void ImageLoader::notifyFinished(CachedResource& resource, const NetworkLoadMetrics&, LoadWillContinueInAnotherProcess)
{
    LOG_WITH_STREAM(LazyLoading, stream << "ImageLoader " << this << " notifyFinished - hasPendingLoadEvent " << m_hasPendingLoadEvent);

    ASSERT(m_failedLoadURL.isEmpty());
    ASSERT_UNUSED(resource, &resource == m_image.get());

    if (isAwaitingLazyLoad())
        return;

    m_pendingURL = { };

    if (isDeferred()) {
        LazyLoadElementObserver::unobserveIfLazyLoadOnly(protect(element()), protect(document()));
        m_lazyImageLoadState = LazyImageLoadState::FullImage;
        LOG_WITH_STREAM(LazyLoading, stream << "ImageLoader " << this << " notifyFinished() for element " << element() << " setting lazy load state to " << m_lazyImageLoadState);
    }

    if (!m_hasPendingLoadEvent) {
        setImageCompleteAndMaybeUpdateRenderer();
        return;
    }

    RefPtr image = m_image;
    if (image->resourceError().isAccessControl()) {
        setImageCompleteAndMaybeUpdateRenderer();

        auto imageURL = image->url();
        clearImageWithoutConsideringPendingLoadEvent();

        m_hasPendingErrorEvent = true;
        loadEventSenderSingleton().dispatchEventSoon(*this, eventNames().errorEvent);

        auto message = makeString("Cannot load image "_s, protect(imageURL.string()), " due to access control checks."_s);
        protect(document())->addConsoleMessage(MessageSource::Security, MessageLevel::Error, message);

        if (hasPendingDecodePromises())
            rejectDecodePromises("Access control error."_s);

        ASSERT(!m_hasPendingLoadEvent);

        // Only consider updating the protection ref-count of the Element immediately before returning
        // from this function as doing so might result in the destruction of this ImageLoader.
        updatedHasPendingEvent();
        return;
    }

    if (image->wasCanceled()) {
        setImageCompleteAndMaybeUpdateRenderer();

        if (hasPendingDecodePromises())
            rejectDecodePromises("Loading was canceled."_s);
        m_hasPendingLoadEvent = false;
        // Only consider updating the protection ref-count of the Element immediately before returning
        // from this function as doing so might result in the destruction of this ImageLoader.
        updatedHasPendingEvent();
        return;
    }

    protect(image->image())->subresourcesAreFinished(protect(document()).ptr(), [this, protectedThis = Ref { *this }]() mutable {
        // It is technically possible state changed underneath us.
        if (!m_hasPendingLoadEvent)
            return;

        setImageCompleteAndMaybeUpdateRenderer();

        decode();
        loadEventSenderSingleton().dispatchEventSoon(*this, eventNames().loadEvent);

#if ENABLE(QUICKLOOK_FULLSCREEN)
        if (RefPtr page = element().document().page())
            page->chrome().client().updateImageSource(protect(element()).get());
#endif

#if ENABLE(SPATIAL_IMAGE_CONTROLS)
        if (RefPtr imageElement = dynamicDowncast<HTMLImageElement>(element()))
            SpatialImageControls::updateSpatialImageControls(*imageElement);
#endif
    });
}

RefPtr<Style::Image> ImageLoader::styleImage()
{
    RefPtr image = m_image;
    if (!image) {
        m_styleImage = nullptr;
        return nullptr;
    }
    if (!m_styleImage || m_styleImage->cachedImage() != image) {
        auto authoredURL = protect(element().document())->encodingParseURL(protect(element())->imageSourceURL());
        m_styleImage = Style::CachedImage::create(*image, WTF::move(authoredURL), { Style::SVGReferencingMode::AnimatedImageDocument }, m_pixelDensity);
    }
    return m_styleImage;
}

template<typename Function> void ImageLoader::withImageRenderer(NOESCAPE Function&& function)
{
    CheckedPtr renderer = element().renderer();
    if (!renderer)
        return;

    if (CheckedPtr renderImage = dynamicDowncast<RenderImage>(*renderer)) {
        // We don't pass a style generated image because it doesn't belong to the ImageLoader.
        // See <https://bugs.webkit.org/show_bug.cgi?id=42840>
        if (!renderImage->isGeneratedContent())
            function(*renderImage);
    } else if (CheckedPtr svgImage = dynamicDowncast<LegacyRenderSVGImage>(*renderer))
        function(*svgImage);
    else if (CheckedPtr svgImage = dynamicDowncast<RenderSVGImage>(*renderer))
        function(*svgImage);
}

ImageRequestState ImageLoader::currentRequestState() const
{
    RefPtr image = m_image;
    if (!image)
        return ImageRequestState::Unavailable;

    if (image->errorOccurred())
        return ImageRequestState::Broken;

    if (!image->hasImage())
        return ImageRequestState::Unavailable;

    return m_imageComplete ? ImageRequestState::CompletelyAvailable : ImageRequestState::PartiallyAvailable;
}

void ImageLoader::updateRenderer()
{
    withImageRenderer([&](auto& renderer) {
        // Only update the renderer if it doesn't have an image or if what we have
        // is a complete image. This prevents flickering in the case where a dynamic
        // change is happening between two images.
        RefPtr shownImage = renderer.styleImage();
        if (RefPtr image = styleImage(); image != shownImage && (m_imageComplete || !shownImage))
            renderer.setImage(WTF::move(image));
    });
}

void ImageLoader::setImageCompleteAndMaybeUpdateRenderer()
{
    m_imageComplete = true;
    if (!hasPendingBeforeLoadEvent())
        updateRenderer();
}

void ImageLoader::updatedHasPendingEvent()
{
    // If an Element that does image loading is removed from the DOM the load/error event for the image is still observable.
    // As long as the ImageLoader is actively loading, the Element itself needs to be ref'ed to keep it from being
    // destroyed by DOM manipulation or garbage collection.
    // If such an Element wishes for the load to stop when removed from the DOM it needs to stop the ImageLoader explicitly.
    bool wasProtected = m_elementIsProtected;
    m_elementIsProtected = hasPendingActivity();
    if (wasProtected == m_elementIsProtected)
        return;

    if (m_elementIsProtected) {
        if (m_derefElementTimer.isActive())
            m_derefElementTimer.stop();
        else
            m_protectedElement = element();
    } else {
        ASSERT(!m_derefElementTimer.isActive());
        m_derefElementTimer.startOneShot(0_s);
    }
}

void ImageLoader::decode(Ref<DeferredPromise>&& promise)
{
    m_decodingPromises.append(WTF::move(promise));

    if (!protect(element().document())->isFullyActive()) {
        rejectDecodePromises("Inactive document."_s);
        return;
    }

    auto attr = protect(element())->imageSourceURL();
    if (StringView(attr).containsOnly<isASCIIWhitespace<char16_t>>()) {
        rejectDecodePromises("Missing source URL."_s);
        return;
    }

    if (m_imageComplete || !m_image) {
        Ref document = element().document();
        document->queueMicrotask([weakThis = WeakPtr { *this }] mutable {
            RefPtr protectedThis = weakThis;
            if (!protectedThis || (!protectedThis->m_imageComplete && protectedThis->m_image))
                return;
            protectedThis->decode();
        });
    }
}

void ImageLoader::decode()
{
    if (!hasPendingDecodePromises())
        return;

    if (!protect(element().document())->isFullyActive()) {
        rejectDecodePromises("Inactive document."_s);
        return;
    }

    RefPtr image = m_image;
    if (!image || !image->image() || image->errorOccurred()) {
        rejectDecodePromises("Loading error."_s);
        return;
    }

    RefPtr bitmapImage = dynamicDowncast<BitmapImage>(image->image());
    if (!bitmapImage) {
        resolveDecodePromises();
        return;
    }

    bitmapImage->decode([promises = WTF::move(m_decodingPromises)](DecodingStatus decodingStatus) mutable {
        ASSERT(decodingStatus != DecodingStatus::Decoding);
        if (decodingStatus == DecodingStatus::Invalid)
            rejectPromises(promises, "Decoding error."_s);
        else
            resolvePromises(promises);
    });
}

void ImageLoader::timerFired()
{
    m_protectedElement = nullptr;
}

bool ImageLoader::hasPendingActivity() const
{
    // Because of lazy image loading, an image's load may be deferred indefinitely. To avoid leaking the element, we only
    // protect it once the load has actually started.
    // We are using SUPPRESS_UNCOUNTED_ARG and not ref'ing m_image here because this function
    // may get called on the GC thread, and it would trip threading assertion in RefCounted.
    SUPPRESS_UNCOUNTED_ARG bool imageWillBeLoadedLater = m_image && !m_image->isLoading() && m_image->stillNeedsLoad();
    return (m_hasPendingLoadEvent && !imageWillBeLoadedLater) || m_hasPendingErrorEvent;
}

void ImageLoader::dispatchPendingEvent(ImageEventSender* eventSender, const AtomString& eventType)
{
    ASSERT_UNUSED(eventSender, eventSender == &loadEventSenderSingleton());
    if (eventType == eventNames().loadEvent)
        dispatchPendingLoadEvent();
    if (eventType == eventNames().errorEvent)
        dispatchPendingErrorEvent();
}

void ImageLoader::dispatchPendingBeforeLoadEvent()
{
    if (!m_hasPendingBeforeLoadEvent)
        return;
    if (!m_image)
        return;
    Ref document = element().document();
    if (!document->canEverRender())
        return;
    m_hasPendingBeforeLoadEvent = false;
    if (!element().isConnected())
        return;
    updateRenderer();
}

void ImageLoader::dispatchPendingLoadEvent()
{
    if (!m_hasPendingLoadEvent)
        return;
    if (!m_image)
        return;
    m_hasPendingLoadEvent = false;
    Ref protectedElement = element();
    Ref document = protectedElement->document();
    if (document->canEverRender())
        dispatchLoadEvent();

    // Only consider updating the protection ref-count of the Element immediately before returning
    // from this function as doing so might result in the destruction of this ImageLoader.
    updatedHasPendingEvent();
}

void ImageLoader::dispatchPendingErrorEvent()
{
    if (!m_hasPendingErrorEvent)
        return;
    m_hasPendingErrorEvent = false;
    m_imageComplete = true;
    loadEventSenderSingleton().cancelEvent(*this, eventNames().errorEvent);
    Ref protectedElement = element();
    Ref document = protectedElement->document();
    if (document->canEverRender())
        protectedElement->dispatchEvent(Event::create(eventNames().errorEvent, Event::CanBubble::No, Event::IsCancelable::No));

    // Only consider updating the protection ref-count of the Element immediately before returning
    // from this function as doing so might result in the destruction of this ImageLoader.
    updatedHasPendingEvent();
}

void ImageLoader::dispatchPendingLoadEvents(Page* page)
{
    loadEventSenderSingleton().dispatchPendingEvents(page);
}

void ImageLoader::elementDidMoveToNewDocument(Document& oldDocument)
{
    if (hasPendingDecodePromises())
        rejectDecodePromises("Inactive document."_s);
    clearFailedLoadURL();
    clearImage();
    resetLazyImageLoading(oldDocument);
}

inline void ImageLoader::clearFailedLoadURL()
{
    m_failedLoadURL = { };
}

void ImageLoader::loadDeferredImage()
{
    LOG_WITH_STREAM(LazyLoading, stream << "ImageLoader " << this << " loadDeferredImage - state is " << m_lazyImageLoadState);

    if (!isAwaitingLazyLoad())
        return;
    m_lazyImageLoadState = LazyImageLoadState::LoadImmediately;
    updateFromElement(RelevantMutation::No);

    if (RefPtr image = m_image; image && m_lazyImageLoadState == LazyImageLoadState::LoadImmediately && !image->isLoading() && !image->stillNeedsLoad() && !m_imageComplete)
        notifyFinished(*image, NetworkLoadMetrics::emptyMetrics());
}

void ImageLoader::resetLazyImageLoading(Document& document)
{
    LOG_WITH_STREAM(LazyLoading, stream << "ImageLoader " << this << " resetLazyImageLoading - state is " << m_lazyImageLoadState);

    if (isDeferred())
        LazyLoadElementObserver::unobserveIfLazyLoadOnly(protect(element()), document);
    m_lazyImageLoadState = LazyImageLoadState::None;
}

void ImageLoader::scheduleRenderingUpdateForImage(CachedImage& cachedImage)
{
    protect(protect(element().document())->cachedResourceLoader())->scheduleRenderingUpdateForImage(cachedImage);
}

VisibleInViewportState ImageLoader::imageVisibleInViewport(const Document& document) const
{
    if (&element().document() != &document)
        return VisibleInViewportState::No;

    CheckedPtr renderReplaced = dynamicDowncast<RenderReplaced>(element().renderer());
    return renderReplaced && renderReplaced->isContentLikelyVisibleInViewport() ? VisibleInViewportState::Yes : VisibleInViewportState::No;
}

bool ImageLoader::shouldIgnoreCandidateWhenLoadingFromArchive(const ImageCandidate& candidate) const
{
#if ENABLE(WEB_ARCHIVE) || ENABLE(MHTML)
    if (candidate.originAttribute == ImageCandidate::SrcOrigin)
        return false;

    Ref document = element().document();
    RefPtr loader = document->loader();
    if (!loader || !loader->hasArchiveResourceCollection())
        return false;

    auto candidateURL = URL { protect(element())->resolveURLStringIfNeeded(candidate.string.toString()).releaseImpl() };
    if (loader->archiveResourceForURL(candidateURL))
        return false;

    RefPtr page = document->page();
    return !page || !page->allowsLoadFromURL(candidateURL, MainFrameMainResource::No);
#else
    UNUSED_PARAM(candidate);
    return false;
#endif
}

} // namespace WebCore
