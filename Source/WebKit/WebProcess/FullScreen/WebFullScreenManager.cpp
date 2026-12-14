/*
 * Copyright (C) 2011-2026 Apple Inc. All rights reserved.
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
#include "WebFullScreenManager.h"

#if ENABLE(FULLSCREEN_API)

#include "Connection.h"
#include "FullScreenMediaDetails.h"
#include "Logging.h"
#include "MessageSenderInlines.h"
#include "WebFrame.h"
#include "WebFullScreenManagerProxyMessages.h"
#include "WebPage.h"
#include <WebCore/AbortSignal.h>
#include <WebCore/BitmapImage.h>
#include <WebCore/Color.h>
#include <WebCore/ContainerNodeInlines.h>
#include <WebCore/DocumentFullscreen.h>
#include <WebCore/DocumentPage.h>
#include <WebCore/DocumentQuirks.h>
#include <WebCore/DocumentView.h>
#include <WebCore/EventNames.h>
#include <WebCore/FrameInlines.h>
#include <WebCore/HTMLImageElement.h>
#include <WebCore/HTMLVideoElement.h>
#include <WebCore/JSDOMPromiseDeferred.h>
#include <WebCore/LocalFrame.h>
#include <WebCore/LocalFrameInlines.h>
#include <WebCore/LocalFrameView.h>
#include <WebCore/LocalFrameViewInlines.h>
#include <WebCore/MIMETypeRegistry.h>
#include <WebCore/NodeDocument.h>
#include <WebCore/RemoteFrame.h>
#include <WebCore/RenderImage.h>
#include <WebCore/RenderLayerBacking.h>
#include <WebCore/RenderView.h>
#include <WebCore/Settings.h>
#include <WebCore/TreeScope.h>
#include <WebCore/TypedElementDescendantIteratorInlines.h>
#include <WebCore/UserGestureIndicator.h>
#include <ranges>
#include <wtf/LoggerHelper.h>

#if PLATFORM(IOS_FAMILY)
#include <pal/system/ios/UserInterfaceIdiom.h>
#endif

#if PLATFORM(IOS_FAMILY) || (PLATFORM(MAC) && ENABLE(VIDEO_PRESENTATION_MODE))
#include "PlaybackSessionManager.h"
#include "VideoPresentationManager.h"
#endif

#if ENABLE(QUICKLOOK_FULLSCREEN)
#include <WebCore/ImageTypes.h>
#include <WebCore/ShareableBitmap.h>
#include <WebCore/ShareableSpatialImage.h>
#endif

namespace WebKit {
using namespace WebCore;

using WebCore::FloatSize;

static WebCore::IntRect mainFrameRectOfContents(WebCore::Element& element)
{
    CheckedPtr renderer = element.renderer();
    if (!renderer)
        return { };

    IntRect contentsRect = renderer->absoluteBoundingBoxRect();
    if (contentsRect.height() <= 1 || contentsRect.width() <= 1) {
        LayoutRect topLevelRect;
        contentsRect = snappedIntRect(renderer->subtreePaintRootRect(topLevelRect));
    }

    if (contentsRect.isEmpty())
        return { };

    Ref frameView = renderer->view().frameView();

    // The element may have contents which are far outside the viewport of the page.
    // Clip the contents rect by the current viewport.
    auto viewportRect = snappedIntRect(frameView->layoutViewportRect());
    contentsRect.intersect(viewportRect);

    return frameView->contentsToMainFrameView(contentsRect);
}

Ref<WebFullScreenManager> WebFullScreenManager::create(WebPage& page)
{
    return adoptRef(*new WebFullScreenManager(page));
}

WebFullScreenManager::WebFullScreenManager(WebPage& page)
    : WebCore::EventListener(WebCore::EventListener::CPPEventListenerType)
    , m_page(page)
#if ENABLE(VIDEO) && ENABLE(IMAGE_ANALYSIS)
    , m_mainVideoElementTextRecognitionTimer(RunLoop::mainSingleton(), "WebFullScreenManager::MainVideoElementTextRecognitionTimer"_s, this, &WebFullScreenManager::mainVideoElementTextRecognitionTimerFired)
#endif
#if ENABLE(QUICKLOOK_FULLSCREEN)
    , m_waitForLargerImageLoadTimer(RunLoop::mainSingleton(), "WebFullScreenManager::WaitForImageLoadTimer"_s, this, &WebFullScreenManager::waitForLargerImageLoadTimerFired)
#endif
#if !RELEASE_LOG_DISABLED
    , m_logger(page.logger())
    , m_logIdentifier(page.logIdentifier())
#endif
{
}
    
WebFullScreenManager::~WebFullScreenManager()
{
    invalidate();
}

void WebFullScreenManager::invalidate()
{
    ALWAYS_LOG(LOGIDENTIFIER);
    clearElement();
#if ENABLE(VIDEO)
    setMainVideoElement(nullptr);
#if ENABLE(IMAGE_ANALYSIS)
    m_mainVideoElementTextRecognitionTimer.stop();
#endif
#endif
    m_pendingWillEnterCallback = nullptr;
    m_pendingDidEnterCallback = nullptr;
#if ENABLE(QUICKLOOK_FULLSCREEN)
    m_waitForLargerImageLoadTimer.stop();
    m_waitingForLargerImageLoad = LargerImageLoadState::NotWaiting;
    m_pendingImageMediaDetails = std::nullopt;
#endif
}

WebCore::Element* WebFullScreenManager::element()
{ 
    return m_element.get(); 
}

void WebFullScreenManager::videoControlsManagerDidChange()
{
#if PLATFORM(IOS_FAMILY) || (PLATFORM(MAC) && ENABLE(VIDEO_PRESENTATION_MODE))
    ALWAYS_LOG(LOGIDENTIFIER);

    if (!m_element) {
        setPIPStandbyElement(nullptr);
        return;
    }

    RefPtr currentPlaybackControlsElement = dynamicDowncast<WebCore::HTMLVideoElement>(m_page->playbackSessionManager().currentPlaybackControlsElement());
    if (!currentPlaybackControlsElement) {
        setPIPStandbyElement(nullptr);
        return;
    }

    setPIPStandbyElement(currentPlaybackControlsElement.get());
#endif
}

void WebFullScreenManager::setPIPStandbyElement(WebCore::HTMLVideoElement* pipStandbyElement)
{
#if ENABLE(VIDEO)
    if (pipStandbyElement == m_pipStandbyElement)
        return;

#if !RELEASE_LOG_DISABLED
    auto logIdentifierForElement = [] (auto* element) { return element ? element->logIdentifier() : 0; };
#endif
    RefPtr previousPIPStandbyElement = m_pipStandbyElement;
    ALWAYS_LOG(LOGIDENTIFIER, "old element ", logIdentifierForElement(previousPIPStandbyElement.get()), ", new element ", logIdentifierForElement(pipStandbyElement));

    if (previousPIPStandbyElement)
        previousPIPStandbyElement->setVideoFullscreenStandby(false);

    m_pipStandbyElement = pipStandbyElement;

    if (pipStandbyElement)
        pipStandbyElement->setVideoFullscreenStandby(true);
#endif
}

bool WebFullScreenManager::supportsFullScreenForElement(const WebCore::Element& element, bool withKeyboard)
{
    if (!m_page->corePage()->isDocumentFullscreenEnabled())
        return false;

    if (m_inWindowFullScreenMode && &element != m_element)
        return false;

#if PLATFORM(IOS_FAMILY)
    return PAL::currentUserInterfaceIdiomIsDesktop() || !withKeyboard;
#else
    return true;
#endif
}

void WebFullScreenManager::beginRequestFullscreen()
{
#if PLATFORM(IOS_FAMILY)
    m_page->send(Messages::WebFullScreenManagerProxy::BeginRequestFullscreen());
#endif
}

void WebFullScreenManager::endRequestFullscreen()
{
#if PLATFORM(IOS_FAMILY)
    m_page->send(Messages::WebFullScreenManagerProxy::EndRequestFullscreen());
#endif
}

static auto& eventsToObserve()
{
    static NeverDestroyed eventsToObserve = std::array {
        WebCore::eventNames().playEvent,
        WebCore::eventNames().pauseEvent,
        WebCore::eventNames().loadedmetadataEvent,
    };
    return eventsToObserve.get();
}

void WebFullScreenManager::setElement(WebCore::Element& element)
{
    if (m_element == &element)
        return;

    clearElement();

    m_element = element;
    m_elementToRestore = element;
    m_elementFrameIdentifier = element.document().frame()->frameID();

    for (auto& eventName : eventsToObserve())
        element.addEventListener(eventName, *this, { { true }, std::nullopt, false, nullptr, false });
}

void WebFullScreenManager::clearElement()
{
    RefPtr element = m_element;
    if (!element)
        return;

    for (auto& eventName : eventsToObserve())
        element->removeEventListener(eventName, *this, { true });

    m_element = nullptr;
    m_elementFrameIdentifier = std::nullopt;
}

#if ENABLE(QUICKLOOK_FULLSCREEN)
FullScreenMediaDetails WebFullScreenManager::getImageMediaDetails(CheckedPtr<RenderImage> renderImage, IsUpdating updating)
{
    if (!renderImage)
        return { };

    auto* cachedImage = renderImage->cachedImage();
    if (!cachedImage || cachedImage->errorOccurred())
        return { };

    RefPtr image = cachedImage->image();
    if (!image)
        return { };
    if (!(image->isMaybePanoramic() || image->isSpatial() || updating == IsUpdating::Yes))
        return { };

    FullScreenMediaDetails mediaDetails;
    mediaDetails.type = FullScreenMediaDetails::Type::Image;

    if (image->isSpatial()) {
        RefPtr bitmapImage = dynamicDowncast<BitmapImage>(cachedImage->image());
        if (bitmapImage) {
            if (auto spatialImage = bitmapImage->createShareableSpatialImage()) {
                mediaDetails.mediaDimensions = bitmapImage->size();
                mediaDetails.imageData = WTF::move(*spatialImage);
                m_willUseQuickLookForFullscreen = true;
                return mediaDetails;
            }
        }
    }

    RefPtr shareableBitmap = renderImage->createShareableBitmapForFullScreen();
    if (!shareableBitmap)
        return { };

    auto bitmapHandle = shareableBitmap->createReadOnlyHandle();
    if (!bitmapHandle)
        return { };

    mediaDetails.mediaDimensions = shareableBitmap->size();
    mediaDetails.imageData = WTF::move(*bitmapHandle);
    m_willUseQuickLookForFullscreen = true;

    return mediaDetails;
}
#endif // ENABLE(QUICKLOOK_FULLSCREEN)

void WebFullScreenManager::enterFullScreenForElement(Element& element, HTMLMediaElementEnums::VideoFullscreenMode mode, CompletionHandler<void(ExceptionOr<void>)>&& willEnterFullScreenCallback, CompletionHandler<bool(bool)>&& didEnterFullScreenCallback)
{
    ALWAYS_LOG(LOGIDENTIFIER, "<", element.tagName(), " id=\"", element.getIdAttribute(), "\">");

    setElement(element);

#if PLATFORM(IOS_FAMILY) || (PLATFORM(MAC) && ENABLE(VIDEO_PRESENTATION_MODE))
    if (m_page->videoPresentationManager().videoElementInPictureInPicture() && protect(m_element->document())->quirks().blocksEnteringStandardFullscreenFromPictureInPictureQuirk()) {
        willEnterFullScreenCallback(Exception { ExceptionCode::NotAllowedError });
        didEnterFullScreenCallback(false);
        return;
    }

    if (RefPtr currentPlaybackControlsElement = m_page->playbackSessionManager().currentPlaybackControlsElement())
        currentPlaybackControlsElement->prepareForVideoFullscreenStandby();
#endif

    m_pendingWillEnterCallback = WTF::move(willEnterFullScreenCallback);
    m_pendingDidEnterCallback = WTF::move(didEnterFullScreenCallback);
    m_pendingMode = mode;
#if ENABLE(QUICKLOOK_FULLSCREEN)
    m_pendingImageMediaDetails = std::nullopt;
#endif

#if ENABLE(QUICKLOOK_FULLSCREEN)
    if (CheckedPtr renderImage = dynamicDowncast<RenderImage>(element.renderer())) {
        auto* cachedImage = renderImage->cachedImage();
        RefPtr image = cachedImage ? cachedImage->image() : nullptr;

        if (image && image->isSpatial()) {
            m_page->freezeLayerTree(WebPage::LayerTreeFreezeReason::OutOfProcessFullscreen);
            m_pendingImageMediaDetails = getImageMediaDetails(renderImage, IsUpdating::No);
            m_pendingImageMediaDetails->launchInImmersive = false;
            m_willUseQuickLookForFullscreen = true;
            performEnterFullScreen();
            return;
        }
        if (image && image->isMaybePanoramic()) {
            // Check if responsive image might provide a larger source
            RefPtr imageElement = dynamicDowncast<HTMLImageElement>(&element);
            if (imageElement)
                m_imageSourceBeforeViewportChange = imageElement->currentURL();

            m_waitingForLargerImageLoad = LargerImageLoadState::WaitingForLoad;

            m_page->freezeLayerTree(WebPage::LayerTreeFreezeReason::OutOfProcessFullscreen);
            static constexpr auto maxViewportSize = FloatSize { 10000, 10000 };
            m_oldSize = m_page->viewportConfiguration().viewLayoutSize();
            m_scaleFactor = m_page->viewportConfiguration().layoutSizeScaleFactor();
            m_minEffectiveWidth = m_page->viewportConfiguration().minimumEffectiveDeviceWidth();
            m_page->setViewportConfigurationViewLayoutSize(maxViewportSize, m_scaleFactor, m_minEffectiveWidth);
            protect(element.document())->updateLayoutIgnorePendingStylesheets();

            URL newURL;
            if (imageElement)
                newURL = imageElement->currentURL();
            bool sourceChanged = !m_imageSourceBeforeViewportChange.isEmpty()
                && m_imageSourceBeforeViewportChange != newURL;

            if (sourceChanged) {
                // Wait for new image to load (up to 1 second)
                // performEnterFullScreen will be called by updateImageSource or timer (if timed out)
                m_waitForLargerImageLoadTimer.startOneShot(1_s);
                return;
            }

            // Source did NOT change, no need to wait anymore
            m_waitingForLargerImageLoad = LargerImageLoadState::NotWaiting;

            cachedImage = renderImage->cachedImage();
            image = cachedImage ? cachedImage->image() : nullptr;

            bool isPanorama = image && image->isPanorama();
            if (isPanorama) {
                m_pendingImageMediaDetails = getImageMediaDetails(renderImage, IsUpdating::No);
                m_pendingImageMediaDetails->launchInImmersive = true;
                m_willUseQuickLookForFullscreen = true;
            } else {
                m_page->setViewportConfigurationViewLayoutSize(m_oldSize, m_scaleFactor, m_minEffectiveWidth);
                m_page->unfreezeLayerTree(WebPage::LayerTreeFreezeReason::OutOfProcessFullscreen);
                m_willUseQuickLookForFullscreen = false;
            }
            performEnterFullScreen();
            return;
        }
    }
#endif

    performEnterFullScreen();
}

void WebFullScreenManager::performEnterFullScreen()
{
    RefPtr element = m_element;
    if (!element) {
        if (m_pendingWillEnterCallback)
            m_pendingWillEnterCallback(Exception { ExceptionCode::InvalidStateError });
        if (m_pendingDidEnterCallback)
            m_pendingDidEnterCallback(false);
        m_pendingWillEnterCallback = nullptr;
        m_pendingDidEnterCallback = nullptr;
        return;
    }

#if ENABLE(QUICKLOOK_FULLSCREEN)
    // If we were waiting for larger image load (async path), re-evaluate and decide what to do
    if (m_waitingForLargerImageLoad != LargerImageLoadState::NotWaiting) {
        bool timedOut = m_waitingForLargerImageLoad == LargerImageLoadState::TimedOut;
        m_waitingForLargerImageLoad = LargerImageLoadState::NotWaiting;

        CheckedPtr renderImage = dynamicDowncast<RenderImage>(element->renderer());
        if (!renderImage) {
            m_page->setViewportConfigurationViewLayoutSize(m_oldSize, m_scaleFactor, m_minEffectiveWidth);
            m_page->unfreezeLayerTree(WebPage::LayerTreeFreezeReason::OutOfProcessFullscreen);
            m_willUseQuickLookForFullscreen = false;
        } else {
            auto* cachedImage = renderImage->cachedImage();
            RefPtr image = cachedImage ? cachedImage->image() : nullptr;
            bool isPanorama = image && image->isPanorama();

            if (!timedOut && !isPanorama) {
                // Loaded in time but doesn't qualify. Restore viewport and use regular fullscreen
                m_page->setViewportConfigurationViewLayoutSize(m_oldSize, m_scaleFactor, m_minEffectiveWidth);
                m_page->unfreezeLayerTree(WebPage::LayerTreeFreezeReason::OutOfProcessFullscreen);
                m_willUseQuickLookForFullscreen = false;
            } else {
                // Either timed out OR loaded a panoramic image in time
                m_pendingImageMediaDetails = getImageMediaDetails(renderImage, IsUpdating::No);
                m_pendingImageMediaDetails->launchInImmersive = isPanorama;
                m_willUseQuickLookForFullscreen = true;
            }
        }
    }
#endif // ENABLE(QUICKLOOK_FULLSCREEN)

#if ENABLE(VIDEO)
    FullScreenMediaDetails mediaDetails;
#endif
#if ENABLE(QUICKLOOK_FULLSCREEN)
    if (m_pendingImageMediaDetails) {
        mediaDetails = WTF::move(*m_pendingImageMediaDetails);
        m_pendingImageMediaDetails = std::nullopt;
    }
#endif

    m_initialFrameInMainFrameCoordinates = mainFrameRectOfContents(*element);

#if ENABLE(VIDEO)
    updateMainVideoElement();

#if ENABLE(VIDEO_USES_ELEMENT_FULLSCREEN)
    if (RefPtr mainVideoElement = m_mainVideoElement.get()) {
        bool fullscreenElementIsVideoElement = is<HTMLVideoElement>(*element);

        auto mainVideoElementSize = [&]() -> FloatSize {
#if PLATFORM(VISION)
            if (!fullscreenElementIsVideoElement && protect(element->document())->quirks().shouldDisableFullscreenVideoAspectRatioAdaptiveSizing())
                return { };
#endif
            return FloatSize(mainVideoElement->videoWidth(), mainVideoElement->videoHeight());
        }();

        mediaDetails = {
            fullscreenElementIsVideoElement ? FullScreenMediaDetails::Type::Video : FullScreenMediaDetails::Type::ElementWithVideo,
            mainVideoElementSize
        };
    }
#endif // ENABLE(VIDEO_USES_ELEMENT_FULLSCREEN)

    if (RefPtr mainVideoElement = m_mainVideoElement)
        mediaDetails.isProjectedVideo = mainVideoElement->isSpatialVideoRendererActive();

    m_page->prepareToEnterElementFullScreen();

    if (RefPtr page = m_page->corePage()) {
        if (RefPtr view = protect(page->mainFrame())->virtualView())
            m_scrollPosition = view->scrollPosition();
    }

    if (m_pendingMode == HTMLMediaElementEnums::VideoFullscreenModeInWindow) {
        ASSERT(m_elementFrameIdentifier);
        m_page->sendWithAsyncReply(Messages::WebFullScreenManagerProxy::EnterInWindowFullScreen(*m_elementFrameIdentifier), [
            this,
            protectedThis = Ref { *this },
            element = Ref { *element },
            mode = m_pendingMode,
            willEnterFullScreenCallback = WTF::move(m_pendingWillEnterCallback),
            didEnterFullScreenCallback = WTF::move(m_pendingDidEnterCallback)
        ] mutable {
            willEnterFullScreen(element, WTF::move(willEnterFullScreenCallback), WTF::move(didEnterFullScreenCallback), mode);
            m_inWindowFullScreenMode = true;
        });
    } else {
        ASSERT(m_elementFrameIdentifier);
        m_page->sendWithAsyncReply(Messages::WebFullScreenManagerProxy::EnterFullScreen(*m_elementFrameIdentifier, protect(m_element->document())->quirks().blocksReturnToFullscreenFromPictureInPictureQuirk(), WTF::move(mediaDetails)), [
            this,
            protectedThis = Ref { *this },
            element = Ref { *element },
            willEnterFullScreenCallback = WTF::move(m_pendingWillEnterCallback),
            didEnterFullScreenCallback = WTF::move(m_pendingDidEnterCallback)
        ] (bool success) mutable {
            if (success) {
                willEnterFullScreen(element, WTF::move(willEnterFullScreenCallback), WTF::move(didEnterFullScreenCallback));
                return;
            }
            m_page->prepareToExitElementFullScreen();
            invalidate();
            willEnterFullScreenCallback(Exception { ExceptionCode::InvalidStateError });
            didEnterFullScreenCallback(false);
        });
    }
#endif
}

#if ENABLE(QUICKLOOK_FULLSCREEN)
void WebFullScreenManager::updateImageSource(WebCore::Element& element)
{
    if (&element != m_element)
        return;

    if (m_waitingForLargerImageLoad == LargerImageLoadState::WaitingForLoad) {
        m_waitForLargerImageLoadTimer.stop();
        performEnterFullScreen();
    } else {
        // We're already in QuickLook Fullscreen, update the displayed image
        FullScreenMediaDetails mediaDetails;
        CheckedPtr renderImage = dynamicDowncast<RenderImage>(element.renderer());
        if (renderImage && m_willUseQuickLookForFullscreen) {
            mediaDetails = getImageMediaDetails(renderImage, IsUpdating::Yes);
            m_page->send(Messages::WebFullScreenManagerProxy::UpdateImageSource(WTF::move(mediaDetails)));
        }
    }
}

void WebFullScreenManager::waitForLargerImageLoadTimerFired()
{
    if (m_waitingForLargerImageLoad == LargerImageLoadState::NotWaiting)
        return;

    m_waitingForLargerImageLoad = LargerImageLoadState::TimedOut;
    performEnterFullScreen();
}
#endif // ENABLE(QUICKLOOK_FULLSCREEN)

void WebFullScreenManager::exitFullScreenForElement(WebCore::Element* element, CompletionHandler<void()>&& completionHandler)
{
    if (element)
        ALWAYS_LOG(LOGIDENTIFIER, "<", element->tagName(), " id=\"", element->getIdAttribute(), "\">");
    else
        ALWAYS_LOG(LOGIDENTIFIER, "null");

    m_page->prepareToExitElementFullScreen();

    if (m_inWindowFullScreenMode) {
        willExitFullScreen([this, protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler)] mutable {
            didExitFullScreen(WTF::move(completionHandler));
            m_inWindowFullScreenMode = false;
        });
    } else {
        m_page->sendWithAsyncReply(Messages::WebFullScreenManagerProxy::ExitFullScreen(), [this, protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler)] mutable {
            willExitFullScreen(WTF::move(completionHandler));
        });
    }
#if ENABLE(VIDEO)
    setMainVideoElement(nullptr);
#endif
#if ENABLE(IMAGE_ANALYSIS)
    protect(m_page->playbackSessionManager())->cancelTextRecognition();
#endif
}

void WebFullScreenManager::willEnterFullScreen(Element& element, CompletionHandler<void(ExceptionOr<void>)>&& willEnterFullscreenCallback, CompletionHandler<bool(bool)>&& didEnterFullscreenCallback, WebCore::HTMLMediaElementEnums::VideoFullscreenMode mode)
{
    ALWAYS_LOG(LOGIDENTIFIER, "<", element.tagName(), " id=\"", element.getIdAttribute(), "\">");

    m_page->isInFullscreenChanged(WebPage::IsInFullscreenMode::Yes);

    auto result = protect(protect(element.document())->fullscreen())->willEnterFullscreen(element, mode);
    if (result.hasException()) {
        close();
        willEnterFullscreenCallback(result);
        didEnterFullscreenCallback(false);
        return;
    }
    willEnterFullscreenCallback(result);

#if !PLATFORM(IOS_FAMILY)
    m_page->hidePageBanners();
#endif
    protect(element.document())->updateLayout();
    m_finalFrameInMainFrameCoordinates = mainFrameRectOfContents(element);

    RefPtr frame = element.document().frame();
    if (!frame) {
        close();
        didEnterFullscreenCallback(false);
        return;
    }

    m_page->sendWithAsyncReply(Messages::WebFullScreenManagerProxy::BeganEnterFullScreen(frame->frameID(), m_initialFrameInMainFrameCoordinates, m_finalFrameInMainFrameCoordinates), [
        this,
        protectedThis = Ref { *this },
        element = Ref { element },
        mode,
        completionHandler = WTF::move(didEnterFullscreenCallback)
    ] (bool success) mutable {
        // A later request may have replaced the element while this one was in flight.
        if (m_element != element.ptr()) {
            completionHandler(false);
            return;
        }
        if (!success && mode != WebCore::HTMLMediaElementEnums::VideoFullscreenModeInWindow) {
            completionHandler(false);
            return;
        }
        didEnterFullScreen(WTF::move(completionHandler));
    });
}

void WebFullScreenManager::didEnterFullScreen(CompletionHandler<bool(bool)>&& completionHandler)
{
    RefPtr element = m_element;
    if (!element) {
        completionHandler(false);
        return;
    }

    ALWAYS_LOG(LOGIDENTIFIER, "<", element->tagName(), " id=\"", element->getIdAttribute(), "\">");

    if (!completionHandler(true)) {
        close();
        return;
    }

#if PLATFORM(IOS_FAMILY) || (PLATFORM(MAC) && ENABLE(VIDEO_PRESENTATION_MODE))
    RefPtr currentPlaybackControlsElement = m_page->playbackSessionManager().currentPlaybackControlsElement();
    setPIPStandbyElement(dynamicDowncast<WebCore::HTMLVideoElement>(currentPlaybackControlsElement.get()));
#endif

#if ENABLE(VIDEO)
    updateMainVideoElement();
#endif
}

#if ENABLE(VIDEO)

void WebFullScreenManager::updateMainVideoElement()
{
    setMainVideoElement([&]() -> RefPtr<WebCore::HTMLVideoElement> {
        if (!m_element)
            return nullptr;

        if (auto video = dynamicDowncast<WebCore::HTMLVideoElement>(*m_element))
            return video;

        RefPtr<WebCore::HTMLVideoElement> mainVideo;
        WebCore::FloatRect mainVideoBounds;
        for (Ref video : WebCore::descendantsOfType<WebCore::HTMLVideoElement>(*m_element)) {
            auto rendererAndBounds = video->boundingAbsoluteRectWithoutLayout();
            if (!rendererAndBounds)
                continue;

            auto& [renderer, bounds] = *rendererAndBounds;
            if (!renderer || bounds.isEmpty())
                continue;

            if (bounds.area() <= mainVideoBounds.area())
                continue;

            mainVideoBounds = bounds;
            mainVideo = WTF::move(video);
        }
        return mainVideo;
    }());
}

#endif // ENABLE(VIDEO)

void WebFullScreenManager::willExitFullScreen(CompletionHandler<void()>&& completionHandler)
{
    RefPtr element = m_element;
    if (!element || !m_elementFrameIdentifier)
        return completionHandler();
    ALWAYS_LOG(LOGIDENTIFIER, "<", element->tagName(), " id=\"", element->getIdAttribute(), "\">");

#if ENABLE(VIDEO)
    setPIPStandbyElement(nullptr);
#endif

    m_finalFrameInMainFrameCoordinates = mainFrameRectOfContents(*element);
    if (!protect(protect(element->document())->fullscreen())->willExitFullscreen()) {
        close();
        return completionHandler();
    }
#if !PLATFORM(IOS_FAMILY)
    m_page->showPageBanners();
#endif
    // FIXME: The order of these frames is switched, but that is kept for historical reasons.
    // It should probably be fixed to be consistent at some point.
    m_page->sendWithAsyncReply(Messages::WebFullScreenManagerProxy::BeganExitFullScreen(m_finalFrameInMainFrameCoordinates, m_initialFrameInMainFrameCoordinates), [this, protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler)] mutable {
        didExitFullScreen(WTF::move(completionHandler));
    });
}

static Vector<Ref<Element>> collectFullscreenElementsFromElement(Element* rawElement)
{
    if (!rawElement)
        return { };

    RefPtr document = rawElement->document();

    if (rawElement != protect(document->fullscreen())->fullscreenElement())
        return { };

    RefPtr element = rawElement;

    Vector<Ref<Element>> fullscreenElements;

    while (true) {
        fullscreenElements.append(element.releaseNonNull());

        document = document->parentDocument();
        if (!document)
            break;

        element = protect(document->fullscreen())->fullscreenElement();
        if (!element)
            break;
    }

    return fullscreenElements;
}

void WebFullScreenManager::didExitFullScreen(CompletionHandler<void()>&& completionHandler)
{
#if PLATFORM(VISION) && ENABLE(QUICKLOOK_FULLSCREEN)
    if (std::exchange(m_willUseQuickLookForFullscreen, false)) {
        m_page->setViewportConfigurationViewLayoutSize(m_oldSize, m_scaleFactor, m_minEffectiveWidth);
        m_page->unfreezeLayerTree(WebPage::LayerTreeFreezeReason::OutOfProcessFullscreen);
    }
#endif

    m_page->isInFullscreenChanged(WebPage::IsInFullscreenMode::No);

    RefPtr element = m_element;
    if (!element)
        return completionHandler();

    ALWAYS_LOG(LOGIDENTIFIER, "<", element->tagName(), " id=\"", element->getIdAttribute(), "\">");

    setFullscreenInsets(WebCore::FloatBoxExtent());
    setFullscreenAutoHideDuration(0_s);

    auto fullscreenElements = collectFullscreenElementsFromElement(element.get());

    completionHandler();

    // Ensure the element (and all its parent fullscreen elements) that just exited fullscreen are still in view:
    while (!fullscreenElements.isEmpty()) {
        auto fullscreenElement = fullscreenElements.takeLast();
        fullscreenElement->scrollIntoViewIfNotVisible(true, AllowScrollingOverflowHidden::No);
    }

    clearElement();

    if (RefPtr localMainFrame = m_page->corePage()->localMainFrame()) {
        // Make sure overflow: hidden is unapplied from the root element before restoring.
        RefPtr view = localMainFrame->view();
        view->forceLayout();
        view->setScrollPosition(m_scrollPosition);
    }
}

void WebFullScreenManager::setAnimatingFullScreen(bool animating)
{
    if (!m_element)
        return;
    protect(protect(m_element->document())->fullscreen())->setAnimatingFullscreen(animating);
}

void WebFullScreenManager::requestRestoreFullScreen(CompletionHandler<void(bool)>&& completionHandler)
{
    ASSERT(!m_element);
    if (m_element)
        return completionHandler(false);

    auto element = RefPtr { m_elementToRestore.get() };
    if (!element) {
        ALWAYS_LOG(LOGIDENTIFIER, "no element to restore");
        return completionHandler(false);
    }

    ALWAYS_LOG(LOGIDENTIFIER, "<", element->tagName(), " id=\"", element->getIdAttribute(), "\">");
    WebCore::UserGestureIndicator gestureIndicator(WebCore::IsProcessingUserGesture::Yes, protect(element->document()).ptr());
    protect(protect(element->document())->fullscreen())->requestFullscreen(*element, WebCore::DocumentFullscreen::FullscreenCheckType::ExemptIFrameAllowFullscreenRequirement, [completionHandler = WTF::move(completionHandler)](auto result) mutable {
        completionHandler(!result.hasException());
    });
}

void WebFullScreenManager::requestExitFullScreen()
{
    if (!m_element) {
        ALWAYS_LOG(LOGIDENTIFIER, "no element, closing");
        close();
        return;
    }

    if (!protect(m_element->document())->frame()) {
        ALWAYS_LOG(LOGIDENTIFIER, "fullscreen element's document has no frame, closing");
        close();
        return;
    }

    RefPtr localMainFrame = m_page->localMainFrame();
    RefPtr topDocument = localMainFrame ? localMainFrame->document() : nullptr;
    if (topDocument && !protect(topDocument->fullscreen())->fullscreenElement()) {
        ALWAYS_LOG(LOGIDENTIFIER, "top document not in fullscreen, closing");
        close();
        return;
    }

    ALWAYS_LOG(LOGIDENTIFIER);
    protect(protect(m_element->document())->fullscreen())->fullyExitFullscreen();
}

void WebFullScreenManager::close()
{
    if (m_closing)
        return;
    m_closing = true;
    ALWAYS_LOG(LOGIDENTIFIER);
    m_page->isInFullscreenChanged(WebPage::IsInFullscreenMode::No);
    m_page->closeFullScreen();
    invalidate();
    m_closing = false;
}

void WebFullScreenManager::setFullscreenInsets(const WebCore::FloatBoxExtent& insets)
{
    protect(m_page->corePage())->setFullscreenInsets(insets);
}

void WebFullScreenManager::setFullscreenAutoHideDuration(Seconds duration)
{
    protect(m_page->corePage())->setFullscreenAutoHideDuration(duration);
}

void WebFullScreenManager::handleEvent(WebCore::ScriptExecutionContext& context, WebCore::Event& event)
{
#if ENABLE(VIDEO)
    RefPtr targetElement = dynamicDowncast<WebCore::Element>(event.currentTarget());
    if (!m_element || !targetElement)
        return;

    Ref document = m_element->document();
    if (&context != document.ptr() || !protect(document->fullscreen())->isFullscreen())
        return;

    if (targetElement == m_element)
        updateMainVideoElement();

#if ENABLE(IMAGE_ANALYSIS)
    if (targetElement == m_mainVideoElement.get()) {
        auto& targetVideoElement = downcast<WebCore::HTMLVideoElement>(*targetElement);
        if (targetVideoElement.paused() && !targetVideoElement.seeking())
            scheduleTextRecognitionForMainVideo();
        else
            endTextRecognitionForMainVideoIfNeeded();
    }
#endif
#else
    UNUSED_PARAM(event);
    UNUSED_PARAM(context);
#endif
}

#if ENABLE(VIDEO)

#if ENABLE(IMAGE_ANALYSIS)
void WebFullScreenManager::mainVideoElementTextRecognitionTimerFired()
{
    if (!m_element || !protect(protect(m_element->document())->fullscreen())->isFullscreen())
        return;

    updateMainVideoElement();

    RefPtr mainVideoElement = m_mainVideoElement.get();
    if (!mainVideoElement || !mainVideoElement->paused() || mainVideoElement->seeking()) {
        endTextRecognitionForMainVideoIfNeeded();
        return;
    }

    if (m_isPerformingTextRecognitionInMainVideo)
        m_page->cancelTextRecognitionForVideoInElementFullScreen();

    m_isPerformingTextRecognitionInMainVideo = true;
    m_page->beginTextRecognitionForVideoInElementFullScreen(*mainVideoElement);
}

void WebFullScreenManager::scheduleTextRecognitionForMainVideo()
{
    m_mainVideoElementTextRecognitionTimer.startOneShot(250_ms);
}

void WebFullScreenManager::endTextRecognitionForMainVideoIfNeeded()
{
    m_mainVideoElementTextRecognitionTimer.stop();

    if (m_isPerformingTextRecognitionInMainVideo) {
        m_page->cancelTextRecognitionForVideoInElementFullScreen();
        m_isPerformingTextRecognitionInMainVideo = false;
    }
}
#endif // ENABLE(IMAGE_ANALYSIS)

void WebFullScreenManager::setMainVideoElement(RefPtr<WebCore::HTMLVideoElement>&& elementMoveIn)
{
    const RefPtr element = WTF::move(elementMoveIn);
    if (element == m_mainVideoElement.get())
        return;

    static NeverDestroyed eventsToObserve = std::array {
        WebCore::eventNames().seekingEvent,
        WebCore::eventNames().seekedEvent,
        WebCore::eventNames().playingEvent,
        WebCore::eventNames().pauseEvent,
    };

    if (RefPtr mainVideoElement = m_mainVideoElement.get()) {
        for (auto& eventName : eventsToObserve.get())
            mainVideoElement->removeEventListener(eventName, *this, { });

#if ENABLE(IMAGE_ANALYSIS)
        endTextRecognitionForMainVideoIfNeeded();
#endif
    }

    m_mainVideoElement = element;

    if (element) {
        for (auto& eventName : eventsToObserve.get())
            element->addEventListener(eventName, *this);

#if ENABLE(IMAGE_ANALYSIS)
        if (element->paused())
            scheduleTextRecognitionForMainVideo();
#endif
    }
}

#endif // ENABLE(VIDEO)

#if !RELEASE_LOG_DISABLED
WTFLogChannel& WebFullScreenManager::logChannel() const
{
    return WebKit2LogFullscreen;
}
#endif

void WebFullScreenManager::enterFullScreenForOwnerElements(WebCore::FrameIdentifier frameID, CompletionHandler<void()>&& completionHandler)
{
    RefPtr webFrame = WebFrame::webFrame(frameID);
    if (!webFrame)
        return completionHandler();
    RefPtr coreFrame = webFrame->coreFrame();
    if (!coreFrame)
        return completionHandler();

    if (RefPtr remoteFrame = dynamicDowncast<RemoteFrame>(coreFrame))
        remoteFrame->setHasFullscreenElement(true);

    Vector<Ref<Element>> elements;
    for (Ref frame : inclusiveAncestorFrames(*coreFrame)) {
        if (RefPtr element = frame->ownerElement())
            elements.append(element.releaseNonNull());
    }
    for (auto element : elements | std::views::reverse)
        DocumentFullscreen::elementEnterFullscreen(element);

    if (!elements.isEmpty())
        protect(elements.last()->document())->updateLayout();

    completionHandler();
}

void WebFullScreenManager::saveScrollPositionInMainFrame()
{
    m_mainFrameScrollPositionToRestore = std::nullopt;
    RefPtr localMainFrame = m_page->localMainFrame();
    if (!localMainFrame)
        return;
    if (RefPtr view = localMainFrame->view())
        m_mainFrameScrollPositionToRestore = view->scrollPosition();
}

void WebFullScreenManager::exitFullScreenInMainFrame(CompletionHandler<void()>&& completionHandler)
{
    RefPtr mainFrame = m_page->mainFrame();
    if (!mainFrame)
        return completionHandler();

    DocumentFullscreen::finishExitFullscreen(*mainFrame, DocumentFullscreen::ExitMode::Resize);
    if (RefPtr localMainFrame = m_page->localMainFrame()) {
        if (RefPtr document = localMainFrame->document())
            document->updateLayout();
        if (auto scrollPosition = std::exchange(m_mainFrameScrollPositionToRestore, std::nullopt)) {
            if (RefPtr view = localMainFrame->view())
                view->setScrollPosition(*scrollPosition);
        }
    }
    completionHandler();
}

} // namespace WebKit

#endif // ENABLE(FULLSCREEN_API)
