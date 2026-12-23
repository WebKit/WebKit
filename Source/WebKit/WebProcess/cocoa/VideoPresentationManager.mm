/*
 * Copyright (C) 2014-2023 Apple Inc. All rights reserved.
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

#import "config.h"
#import "VideoPresentationManager.h"

#if ENABLE(VIDEO_PRESENTATION_MODE)

#import "Attachment.h"
#import "LayerHostingContext.h"
#import "Logging.h"
#import "MessageSenderInlines.h"
#import "PlaybackSessionManager.h"
#import "TextRecognitionRequest.h"
#import "TextTrackRepresentationCocoa.h"
#import "VideoPresentationManagerMessages.h"
#import "VideoPresentationManagerProxyMessages.h"
#import "WebPage.h"
#import "WebProcess.h"
#import <QuartzCore/CoreAnimation.h>
#import <WebCore/Chrome.h>
#import <WebCore/Color.h>
#import <WebCore/DocumentFullscreen.h>
#import <WebCore/DocumentPage.h>
#import <WebCore/DocumentQuirks.h>
#import <WebCore/DocumentView.h>
#import <WebCore/Event.h>
#import <WebCore/EventNames.h>
#import <WebCore/FloatQuad.h>
#import <WebCore/HTMLVideoElement.h>
#import <WebCore/HostingContext.h>
#import <WebCore/LocalFrameView.h>
#import <WebCore/Page.h>
#import <WebCore/PictureInPictureSupport.h>
#import <WebCore/PlatformCALayer.h>
#import <WebCore/Quirks.h>
#import <WebCore/RenderLayer.h>
#import <WebCore/RenderLayerBacking.h>
#import <WebCore/RenderVideoInlines.h>
#import <WebCore/RenderView.h>
#import <WebCore/Settings.h>
#import <WebCore/TimeRanges.h>
#import <WebCore/WebActionDisablingCALayerDelegate.h>
#import <mach/mach_port.h>
#import <wtf/LoggerHelper.h>
#import <wtf/MachSendRightAnnotated.h>
#import <wtf/TZoneMallocInlines.h>

namespace WebKit {
using namespace WebCore;

static FloatRect inlineVideoFrame(HTMLVideoElement& element)
{
    auto& document = element.document();
    if (document.renderTreeState() != Document::RenderTreeState::Built || document.activeDOMObjectsAreStopped())
        return { };

    document.updateLayout(LayoutOptions::IgnorePendingStylesheets);
    CheckedPtr renderer = element.renderer();
    if (!renderer)
        return { };

    if (renderer->hasLayer() && renderer->enclosingLayer()->isComposited()) {
        FloatQuad contentsBox { renderer->enclosingLayer()->backing()->inlineVideoContentsBox() };
        contentsBox = renderer->localToContainerQuad(contentsBox, nullptr);
        return protect(document.view())->contentsToMainFrameView(contentsBox.boundingBox());
    }

    return renderer->videoBoxInMainFrameView();
}

#pragma mark - VideoPresentationInterfaceContext

WTF_MAKE_TZONE_ALLOCATED_IMPL(VideoPresentationInterfaceContext);

VideoPresentationInterfaceContext::VideoPresentationInterfaceContext(VideoPresentationManager& manager, WebCore::MediaPlayerClientIdentifier contextId)
    : m_manager(manager)
    , m_contextId(contextId)
{
}

VideoPresentationInterfaceContext::~VideoPresentationInterfaceContext() = default;

void VideoPresentationInterfaceContext::setLayerHostingContext(std::unique_ptr<LayerHostingContext>&& context)
{
    m_layerHostingContext = WTF::move(context);
}

void VideoPresentationInterfaceContext::setRootLayer(RetainPtr<CALayer> layer)
{
    m_rootLayer = layer;
    if (m_layerHostingContext)
        m_layerHostingContext->setRootLayer(layer.get());
}

void VideoPresentationInterfaceContext::hasVideoChanged(bool hasVideo)
{
    if (RefPtr manager = m_manager.get())
        manager->hasVideoChanged(m_contextId, hasVideo);
}

void VideoPresentationInterfaceContext::documentVisibilityChanged(bool isDocumentVisible)
{
    if (RefPtr manager = m_manager.get())
        manager->documentVisibilityChanged(m_contextId, isDocumentVisible);
}

void VideoPresentationInterfaceContext::isChildOfElementFullscreenChanged(bool isChildOfElementFullscreen)
{
    if (RefPtr manager = m_manager.get())
        manager->isChildOfElementFullscreenChanged(m_contextId, isChildOfElementFullscreen);
}

void VideoPresentationInterfaceContext::audioSessionCategoryChanged(WebCore::AudioSessionCategory category, WebCore::AudioSessionMode mode, WebCore::RouteSharingPolicy policy)
{
    if (RefPtr manager = m_manager.get())
        manager->audioSessionCategoryChanged(m_contextId, category, mode, policy);
}

void VideoPresentationInterfaceContext::routingContextUIDChanged(const String& routingContextUID)
{
    if (RefPtr manager = m_manager.get())
        manager->routingContextUIDChanged(m_contextId, routingContextUID);
}

void VideoPresentationInterfaceContext::hasObjectViewBoxChanged(bool hasObjectViewBox)
{
    if (RefPtr manager = m_manager.get())
        manager->hasObjectViewBoxChanged(m_contextId, hasObjectViewBox);
}

void VideoPresentationInterfaceContext::hasBeenInteractedWith()
{
    if (RefPtr manager = m_manager.get())
        manager->hasBeenInteractedWith(m_contextId);
}

void VideoPresentationInterfaceContext::videoDimensionsChanged(const FloatSize& videoDimensions)
{
    if (RefPtr manager = m_manager.get())
        manager->videoDimensionsChanged(m_contextId, videoDimensions);
}

void VideoPresentationInterfaceContext::setPlayerIdentifier(std::optional<MediaPlayerIdentifier> identifier)
{
    if (RefPtr manager = m_manager.get())
        manager->setPlayerIdentifier(m_contextId, identifier);
}

#pragma mark - VideoPresentationManager

Ref<VideoPresentationManager> VideoPresentationManager::create(WebPage& page, PlaybackSessionManager& playbackSessionManager)
{
    return adoptRef(*new VideoPresentationManager(page, playbackSessionManager));
}

VideoPresentationManager::VideoPresentationManager(WebPage& page, PlaybackSessionManager& playbackSessionManager)
    : m_page(&page)
    , m_playbackSessionManager(playbackSessionManager)
{
    ALWAYS_LOG(LOGIDENTIFIER);
    WebProcess::singleton().addMessageReceiver(Messages::VideoPresentationManager::messageReceiverName(), page.identifier(), *this);
}

VideoPresentationManager::~VideoPresentationManager()
{
    ALWAYS_LOG(LOGIDENTIFIER);
    for (auto [model, interface] : m_contextMap.values()) {
        model->setVideoElement(nullptr);
        model->removeClient(interface);
    }

    m_contextMap.clear();
    m_videoElements.clear();
    m_clientCounts.clear();

    if (m_page)
        WebProcess::singleton().removeMessageReceiver(Messages::VideoPresentationManager::messageReceiverName(), m_page->identifier());
}

void VideoPresentationManager::invalidate()
{
    ALWAYS_LOG(LOGIDENTIFIER);
    ASSERT(m_page);
    WebProcess::singleton().removeMessageReceiver(Messages::VideoPresentationManager::messageReceiverName(), m_page->identifier());
    m_page = nullptr;
}

bool VideoPresentationManager::hasVideoPlayingInPictureInPicture() const
{
    return !!m_videoElementInPictureInPicture;
}

VideoPresentationManager::ModelInterfaceTuple VideoPresentationManager::createModelAndInterface(WebCore::MediaPlayerClientIdentifier contextId, bool createlayerHostingContext)
{
    auto model = VideoPresentationModelVideoElement::create();
    auto interface = VideoPresentationInterfaceContext::create(*this, contextId);
    m_playbackSessionManager->addClientForContext(contextId);

    if (createlayerHostingContext)
        interface->setLayerHostingContext(LayerHostingContext::create());

    model->addClient(interface.get());

    return std::make_tuple(WTF::move(model), WTF::move(interface));
}

const VideoPresentationManager::ModelInterfaceTuple& VideoPresentationManager::ensureModelAndInterface(WebCore::MediaPlayerClientIdentifier contextId, bool createlayerHostingContext) LIFETIME_BOUND
{
    return m_contextMap.ensure(contextId, [&] {
        return createModelAndInterface(contextId, createlayerHostingContext);
    }).iterator->value;
}

Ref<WebCore::VideoPresentationModelVideoElement> VideoPresentationManager::ensureModel(WebCore::MediaPlayerClientIdentifier contextId)
{
    return std::get<0>(ensureModelAndInterface(contextId));
}

Ref<VideoPresentationInterfaceContext> VideoPresentationManager::ensureInterface(WebCore::MediaPlayerClientIdentifier contextId)
{
    return std::get<1>(ensureModelAndInterface(contextId));
}

void VideoPresentationManager::removeContext(WebCore::MediaPlayerClientIdentifier contextId)
{
    ASSERT(m_contextMap.contains(contextId));
    m_playbackSessionManager->removeClientForContext(contextId);

    auto it = m_contextMap.find(contextId);
    if (it == m_contextMap.end())
        return;
    auto [model, interface] = it->value;

    model->removeClient(interface);
    m_contextMap.remove(it);

    auto* videoElement = model->videoElement();
    ASSERT(videoElement);
    if (!videoElement)
        return;

    model->setVideoElement(nullptr);
    m_videoElements.remove(*videoElement);
}

WebCore::HTMLVideoElement* VideoPresentationManager::videoElementForContext(WebCore::MediaPlayerClientIdentifier contextId) const
{
    auto it = m_contextMap.find(contextId);
    if (it == m_contextMap.end())
        return nullptr;

    return std::get<0>(it->value)->videoElement();
}

void VideoPresentationManager::addClientForContext(WebCore::MediaPlayerClientIdentifier contextId)
{
    m_clientCounts.add(contextId, 0).iterator->value++;
}

void VideoPresentationManager::removeClientForContext(WebCore::MediaPlayerClientIdentifier contextId)
{
    ASSERT(m_clientCounts.contains(contextId));
    auto it = m_clientCounts.find(contextId);
    if (it == m_clientCounts.end())
        return;

    auto& clientCount = it->value;
    ASSERT(clientCount > 0);
    clientCount--;

    if (clientCount <= 0) {
        m_clientCounts.remove(it);
        removeContext(contextId);
        return;
    }
}

#pragma mark Interface to ChromeClient:

bool VideoPresentationManager::canEnterVideoFullscreen(HTMLVideoElement& videoElement, WebCore::HTMLMediaElementEnums::VideoFullscreenMode mode) const
{
    ASSERT(mode != HTMLMediaElementEnums::VideoFullscreenModeNone);

#if ENABLE(FULLSCREEN_API)
    if (protect(videoElement.document().fullscreen())->isAnimatingFullscreen())
        return false;
#endif

#if PLATFORM(IOS) || PLATFORM(VISION)
    if (m_currentVideoFullscreenMode == mode)
        return videoElement.document().quirks().allowLayeredFullscreenVideos();
#endif
    return true;
}

bool VideoPresentationManager::supportsVideoFullscreen(WebCore::HTMLMediaElementEnums::VideoFullscreenMode mode) const
{
#if PLATFORM(IOS_FAMILY)
    UNUSED_PARAM(mode);
#if HAVE(AVKIT)
#if PLATFORM(VISION)
    return true;
#else
    return true;
#endif
#else
    return false;
#endif
#else
    return mode == HTMLMediaElementEnums::VideoFullscreenModeStandard || mode == HTMLMediaElementEnums::VideoFullscreenModeInWindow || (mode == HTMLMediaElementEnums::VideoFullscreenModePictureInPicture && supportsPictureInPicture());
#endif
}

bool VideoPresentationManager::supportsVideoFullscreenStandby() const
{
#if PLATFORM(IOS_FAMILY) && !PLATFORM(VISION)
    return true;
#else
    return false;
#endif
}

void VideoPresentationManager::setupRemoteLayerHosting(HTMLVideoElement& videoElement)
{
    auto contextId = m_playbackSessionManager->contextIdForMediaElement(videoElement);
    auto addResult = m_videoElements.add(videoElement, contextId);
    if (addResult.isNewEntry)
        m_playbackSessionManager->sendLogIdentifierForMediaElement(videoElement);
    ASSERT(addResult.iterator->value == contextId);

    bool blockMediaLayerRehosting = videoElement.document().settings().blockMediaLayerRehostingInWebContentProcess() && videoElement.document().page() &&  videoElement.document().page()->chrome().client().isUsingUISideCompositing();
    INFO_LOG(LOGIDENTIFIER, "Block Media layer rehosting = ", blockMediaLayerRehosting);
    if (blockMediaLayerRehosting) {
        auto representationFactory = [] (TextTrackRepresentationClient& client, HTMLMediaElement& mediaElement) {
            auto textTrackRepresentation = makeUnique<WebKit::WebTextTrackRepresentationCocoa>(client, mediaElement);
            return textTrackRepresentation;
        };
        WebCore::TextTrackRepresentationCocoa::representationFactory() = WTF::move(representationFactory);
    }

    auto [model, interface] = ensureModelAndInterface(contextId, !blockMediaLayerRehosting);
    model->setVideoElement(&videoElement);

    addClientForContext(contextId);
}

void VideoPresentationManager::willRemoveLayerForID(WebCore::MediaPlayerClientIdentifier contextId)
{
    removeClientForContext(contextId);
}

void VideoPresentationManager::setPlayerIdentifierForVideoElement(HTMLVideoElement& videoElement)
{
    RefPtr player = videoElement.player();
    if (!player)
        return;

    auto identifier = player->identifier();
    if (!identifier)
        return;

    auto contextId = m_playbackSessionManager->contextIdForMediaElement(videoElement);
    setPlayerIdentifier(contextId, identifier);
}

void VideoPresentationManager::videoProjectionLayerChanged(WebCore::HTMLVideoElement& videoElement, std::optional<WebCore::PlatformLayerIdentifier> layerID, bool rendererStopped)
{
    RefPtr page = m_page;
    if (!page)
        return;

    if (videoElement.fullscreenMode() == WebCore::HTMLMediaElementEnums::VideoFullscreenModeNone)
        return;

    page->send(Messages::VideoPresentationManagerProxy::SetProjectionLayerID(videoElement.identifier(), layerID, rendererStopped));
}

void VideoPresentationManager::videoSpatialCameraChanged(WebCore::HTMLVideoElement& videoElement, double yaw, double pitch, double fieldOfView)
{
    RefPtr page = m_page;
    if (!page)
        return;

    if (videoElement.fullscreenMode() == WebCore::HTMLMediaElementEnums::VideoFullscreenModeNone)
        return;

    page->send(Messages::VideoPresentationManagerProxy::SpatialCameraChanged(videoElement.identifier(), yaw, pitch, fieldOfView));
}

void VideoPresentationManager::swapFullscreenModes(WebCore::HTMLVideoElement& firstElement, WebCore::HTMLVideoElement& secondElement)
{
    auto firstContextId = m_playbackSessionManager->contextIdForMediaElement(firstElement);
    auto secondContextId = m_playbackSessionManager->contextIdForMediaElement(secondElement);

    auto firstFullscreenMode = firstElement.fullscreenMode();
    auto secondFullscreenMode = secondElement.fullscreenMode();

    firstElement.setFullscreenMode(secondFullscreenMode);
    secondElement.setFullscreenMode(firstFullscreenMode);

    // Do not allow our client context count to get out of sync; this will cause
    // the interfaces to be torn down prematurely. Also, notify the media elements
    // that they either entered or exited fullscreen mode.
    auto firstIsInFullscreen = firstElement.fullscreenMode() & HTMLMediaElement::VideoFullscreenModeStandard;
    auto firstWasInFullscreen = firstFullscreenMode & HTMLMediaElement::VideoFullscreenModeStandard;

    if (firstIsInFullscreen != firstWasInFullscreen) {
        if (firstIsInFullscreen) {
            firstElement.didEnterFullscreenOrPictureInPicture({ });
            addClientForContext(firstContextId);
        } else {
            firstElement.didExitFullscreenOrPictureInPicture();
            removeClientForContext(firstContextId);
        }
    }

    auto secondIsInFullscreen = secondElement.fullscreenMode() & HTMLMediaElement::VideoFullscreenModeStandard;
    auto secondWasInFullscreen = secondFullscreenMode & HTMLMediaElement::VideoFullscreenModeStandard;

    if (secondIsInFullscreen != secondWasInFullscreen) {
        if (secondIsInFullscreen) {
            secondElement.didEnterFullscreenOrPictureInPicture({ });
            addClientForContext(secondContextId);
        } else {
            secondElement.didExitFullscreenOrPictureInPicture();
            removeClientForContext(secondContextId);
        }
    }
}

void VideoPresentationManager::enterVideoFullscreenForVideoElement(HTMLVideoElement& videoElement, HTMLMediaElementEnums::VideoFullscreenMode mode, bool standby)
{
    ASSERT(m_page);
    ASSERT(standby || mode != HTMLMediaElementEnums::VideoFullscreenModeNone);

#if PLATFORM(IOS) || PLATFORM(VISION)
    if (!canEnterVideoFullscreen(videoElement, mode) && !standby) {
        ERROR_LOG(LOGIDENTIFIER, "already in fullscreen mode %d, aborting", mode);
        ASSERT_NOT_REACHED();
        return;
    }
#endif

    INFO_LOG(LOGIDENTIFIER);

    auto contextId = m_playbackSessionManager->contextIdForMediaElement(videoElement);
    auto addResult = m_videoElements.add(videoElement, contextId);
    if (addResult.isNewEntry)
        m_playbackSessionManager->sendLogIdentifierForMediaElement(videoElement);
    ASSERT(addResult.iterator->value == contextId);

    auto [model, interface] = ensureModelAndInterface(contextId);
    HTMLMediaElementEnums::VideoFullscreenMode oldMode = interface->fullscreenMode();

    if (oldMode == HTMLMediaElementEnums::VideoFullscreenModeNone)
        addClientForContext(contextId);

    auto videoRect = inlineVideoFrame(videoElement);
    FloatRect videoLayerFrame = FloatRect(0, 0, videoRect.width(), videoRect.height());

    FloatSize initialSize = videoElement.videoLayerSize();

    setCurrentVideoFullscreenMode(interface, mode);

    if (mode == HTMLMediaElementEnums::VideoFullscreenModePictureInPicture)
        m_videoElementInPictureInPicture = videoElement;

    interface->setFullscreenMode(mode);
    interface->setFullscreenStandby(standby);
    model->setVideoElement(&videoElement);
    if (oldMode == HTMLMediaElementEnums::VideoFullscreenModeNone && mode != HTMLMediaElementEnums::VideoFullscreenModeNone)
        model->setVideoLayerFrame(videoLayerFrame);

    if (interface->animationState() != VideoPresentationInterfaceContext::AnimationType::None)
        return;
    interface->setAnimationState(VideoPresentationInterfaceContext::AnimationType::IntoFullscreen);

    bool allowsPictureInPicture = videoElement.webkitSupportsPresentationMode(HTMLVideoElement::VideoPresentationMode::PictureInPicture);

    if (!interface->rootLayer()) {
        auto videoLayer = model->createVideoFullscreenLayer();
        [videoLayer setDelegate:[WebActionDisablingCALayerDelegate shared]];
        [videoLayer setName:@"Web Video Fullscreen Layer"];
        [videoLayer setAnchorPoint:CGPointMake(0, 0)];
        [videoLayer setPosition:CGPointMake(0, 0)];
        [videoLayer setBackgroundColor:cachedCGColor(WebCore::Color::transparentBlack).get()];
        interface->setRootLayer(videoLayer.get());
    }

    auto setupFullscreen = [protectedThis = Ref { *this }, page = WeakPtr { m_page }, contextId = contextId, initialSize = initialSize, videoRect = videoRect, weakVideoElement = WebCore::GCWeak { videoElement }, allowsPictureInPicture = allowsPictureInPicture, standby = standby, fullscreenMode = interface->fullscreenMode()](HostingContext hostingContext, const FloatSize& size) {
        auto* videoElement = weakVideoElement.get();
        if (!page || !videoElement)
            return;
        // Re-fetch rather than capturing at call time: this lambda may run after an async
        // requestHostingContext() round-trip, during which the element's object-view-box style
        // (and hence its renderer's hasObjectViewBoxSet()) can change.
        CheckedPtr videoRenderer = videoElement->renderer();
        bool hasObjectViewBox = videoRenderer && videoRenderer->hasObjectViewBoxSet();
        page->send(Messages::VideoPresentationManagerProxy::SetupFullscreenWithID(contextId, hostingContext, videoRect, initialSize, size, page->deviceScaleFactor(), fullscreenMode, allowsPictureInPicture, standby, videoElement->document().quirks().blocksReturnToFullscreenFromPictureInPictureQuirk(), hasObjectViewBox, videoElement->projectionLayerID()));

        // Seeds the camera a gesture in the UI process pans from, since the element only reports a
        // change and the declared view may never produce one.
        if (videoElement->projectionLayerID()) {
            auto& seedElement = *videoElement;
            page->send(Messages::VideoPresentationManagerProxy::SpatialCameraChanged(seedElement.identifier(), seedElement.yaw(), seedElement.pitch(), seedElement.fieldOfView()));
        }

        if (RefPtr player = videoElement->player()) {
            if (auto identifier = player->identifier())
                protectedThis->setPlayerIdentifier(contextId, identifier);
        }
    };

    HostingContext hostingContext;
    bool blockMediaLayerRehosting = videoElement.document().settings().blockMediaLayerRehostingInWebContentProcess() && videoElement.document().page() &&  videoElement.document().page()->chrome().client().isUsingUISideCompositing();
    if (blockMediaLayerRehosting) {
        hostingContext = videoElement.layerHostingContext();
        if (!hostingContext.contextID) {
            videoElement.requestHostingContext()->whenSettled(RunLoop::mainSingleton(), [protectedThis = Ref { *this }, videoElement = WebCore::GCPersistent { videoElement }, setupFullscreenHandler = WTF::move(setupFullscreen)](auto&& result) {
                if (!result)
                    return;
                ASSERT(result->contextID);
                setupFullscreenHandler(*result, FloatSize(videoElement->videoWidth(), videoElement->videoHeight()));
            });
            return;
        }
    } else
        hostingContext.contextID = interface->layerHostingContext()->contextID();

    setupFullscreen(hostingContext, FloatSize(videoElement.videoWidth(), videoElement.videoHeight()));
}

void VideoPresentationManager::exitVideoFullscreenForVideoElement(HTMLVideoElement& videoElement, CompletionHandler<void(bool)>&& completionHandler)
{
    INFO_LOG(LOGIDENTIFIER);
    LOG(Fullscreen, "VideoPresentationManager::exitVideoFullscreenForVideoElement(%p)", this);

    ASSERT(m_page);

    auto contextId = m_videoElements.get(videoElement);
    if (!contextId) {
        completionHandler(false);
        return;
    }

    auto interface = ensureInterface(*contextId);
    if (interface->animationState() != VideoPresentationInterfaceContext::AnimationType::None) {
        completionHandler(false);
        return;
    }

    m_page->sendWithAsyncReply(Messages::VideoPresentationManagerProxy::ExitFullscreen(*contextId, inlineVideoFrame(videoElement)), [protectedThis = Ref { *this }, this, videoElement = WebCore::GCPersistent { videoElement }, interface = WTF::move(interface), completionHandler = WTF::move(completionHandler)](auto success) mutable {
        if (!success) {
            completionHandler(false);
            return;
        }

        if (m_videoElementInPictureInPicture == videoElement.get())
            m_videoElementInPictureInPicture = nullptr;

        protectedThis->setCurrentVideoFullscreenMode(interface, HTMLMediaElementEnums::VideoFullscreenModeNone);
        interface->setAnimationState(VideoPresentationInterfaceContext::AnimationType::FromFullscreen);
        completionHandler(true);
    });
}

void VideoPresentationManager::exitVideoFullscreenToModeWithoutAnimation(HTMLVideoElement& videoElement, WebCore::HTMLMediaElementEnums::VideoFullscreenMode targetMode)
{
    INFO_LOG(LOGIDENTIFIER);

    ASSERT(m_page);

    auto contextId = m_videoElements.get(videoElement);
    if (!contextId)
        return;

    if (m_videoElementInPictureInPicture == &videoElement)
        m_videoElementInPictureInPicture = nullptr;

    setCurrentVideoFullscreenMode(ensureInterface(*contextId), HTMLMediaElementEnums::VideoFullscreenModeNone);

    m_page->send(Messages::VideoPresentationManagerProxy::ExitFullscreenWithoutAnimationToMode(*contextId, targetMode));
}

void VideoPresentationManager::setVideoFullscreenMode(HTMLVideoElement& videoElement, WebCore::HTMLMediaElementEnums::VideoFullscreenMode mode)
{
    INFO_LOG(LOGIDENTIFIER);

    ASSERT(m_page);

    auto contextId = m_videoElements.get(videoElement);
    if (!contextId)
        return;

    if (m_page)
        m_page->send(Messages::VideoPresentationManagerProxy::SetVideoFullscreenMode(*contextId, mode));
}

void VideoPresentationManager::clearVideoFullscreenMode(HTMLVideoElement& videoElement, WebCore::HTMLMediaElementEnums::VideoFullscreenMode mode)
{
    INFO_LOG(LOGIDENTIFIER);

    ASSERT(m_page);

    auto contextId = m_videoElements.get(videoElement);
    if (!contextId)
        return;

    if (m_page)
        m_page->send(Messages::VideoPresentationManagerProxy::ClearVideoFullscreenMode(*contextId, mode));
}

#pragma mark Interface to VideoPresentationInterfaceContext:

void VideoPresentationManager::hasVideoChanged(WebCore::MediaPlayerClientIdentifier contextId, bool hasVideo)
{
    if (m_page)
        m_page->send(Messages::VideoPresentationManagerProxy::SetHasVideo(contextId, hasVideo));
}

void VideoPresentationManager::documentVisibilityChanged(WebCore::MediaPlayerClientIdentifier contextId, bool isDocumentVisibile)
{
    if (RefPtr page = m_page.get())
        page->send(Messages::VideoPresentationManagerProxy::SetDocumentVisibility(contextId, isDocumentVisibile));
}

void VideoPresentationManager::isChildOfElementFullscreenChanged(WebCore::MediaPlayerClientIdentifier contextId, bool isChildOfElementFullscreen)
{
    if (RefPtr page = m_page.get())
        page->send(Messages::VideoPresentationManagerProxy::SetIsChildOfElementFullscreen(contextId, isChildOfElementFullscreen));
}

void VideoPresentationManager::audioSessionCategoryChanged(WebCore::MediaPlayerClientIdentifier contextId, WebCore::AudioSessionCategory category, WebCore::AudioSessionMode mode, WebCore::RouteSharingPolicy policy)
{
    if (RefPtr page = m_page.get())
        page->send(Messages::VideoPresentationManagerProxy::AudioSessionCategoryChanged(contextId, category, mode, policy));
}

void VideoPresentationManager::routingContextUIDChanged(WebCore::MediaPlayerClientIdentifier contextId, const String& routingContextUID)
{
    if (RefPtr page = m_page.get())
        page->send(Messages::VideoPresentationManagerProxy::RoutingContextUIDChanged(contextId, routingContextUID));
}

void VideoPresentationManager::hasObjectViewBoxChanged(WebCore::MediaPlayerClientIdentifier contextId, bool hasObjectViewBox)
{
    if (RefPtr page = m_page.get())
        page->send(Messages::VideoPresentationManagerProxy::SetHasObjectViewBox(contextId, hasObjectViewBox));
}

void VideoPresentationManager::hasBeenInteractedWith(WebCore::MediaPlayerClientIdentifier contextId)
{
    if (RefPtr page = m_page.get())
        page->send(Messages::VideoPresentationManagerProxy::HasBeenInteractedWith(contextId));
}

void VideoPresentationManager::videoDimensionsChanged(WebCore::MediaPlayerClientIdentifier contextId, const FloatSize& videoDimensions)
{
    if (m_page)
        m_page->send(Messages::VideoPresentationManagerProxy::SetVideoDimensions(contextId, videoDimensions));
}

void VideoPresentationManager::setPlayerIdentifier(WebCore::MediaPlayerClientIdentifier contextIdentifier, std::optional<MediaPlayerIdentifier> playerIdentifier)
{
    if (m_page)
        m_page->send(Messages::VideoPresentationManagerProxy::SetPlayerIdentifier(contextIdentifier, playerIdentifier));
}

#pragma mark Messages from VideoPresentationManagerProxy:

void VideoPresentationManager::requestFullscreenMode(WebCore::MediaPlayerClientIdentifier contextId, WebCore::HTMLMediaElementEnums::VideoFullscreenMode mode, bool finishedWithMedia)
{
    ensureModel(contextId)->requestFullscreenMode(mode, finishedWithMedia);
}

void VideoPresentationManager::fullscreenModeChanged(WebCore::MediaPlayerClientIdentifier contextId, WebCore::HTMLMediaElementEnums::VideoFullscreenMode videoFullscreenMode)
{
    auto [model, interface] = ensureModelAndInterface(contextId);
#if PLATFORM(IOS)
    HTMLMediaElementEnums::VideoFullscreenMode oldMode = interface->fullscreenMode();
    if (oldMode == HTMLMediaElementEnums::VideoFullscreenModeNone)
        addClientForContext(contextId);
#endif
    model->fullscreenModeChanged(videoFullscreenMode, VideoPresentationModel::ShouldNotifyMediaElement::Yes);
    interface->setFullscreenMode(videoFullscreenMode);
}

void VideoPresentationManager::requestUpdateInlineRect(WebCore::MediaPlayerClientIdentifier contextId)
{
    if (!m_page)
        return;

    Ref model = ensureModel(contextId);
    auto* videoElement = model->videoElement();
    auto inlineRect = inlineVideoFrame(*videoElement);
    RefPtr { m_page.get() }->send(Messages::VideoPresentationManagerProxy::SetInlineRect(contextId, inlineRect, inlineRect != IntRect(0, 0, 0, 0)));
}

void VideoPresentationManager::requestVideoContentLayer(WebCore::MediaPlayerClientIdentifier contextId)
{
    auto [model, interface] = ensureModelAndInterface(contextId);
    INFO_LOG(LOGIDENTIFIER, model->logIdentifier());

    auto videoLayer = interface->rootLayer();

    model->setVideoFullscreenLayer(videoLayer.get(), [protectedThis = Ref { *this }, contextId] () mutable {
        RunLoop::mainSingleton().dispatch([protectedThis = WTF::move(protectedThis), contextId] {
            if (RefPtr page = protectedThis->m_page.get())
                page->send(Messages::VideoPresentationManagerProxy::SetHasVideoContentLayer(contextId, true));
        });
    });
}

void VideoPresentationManager::returnVideoContentLayer(WebCore::MediaPlayerClientIdentifier contextId)
{
    auto [model, interface] = ensureModelAndInterface(contextId);
    INFO_LOG(LOGIDENTIFIER, model->logIdentifier());

    // FIXME: Capturing structured bindings is a C++20 feature, only supported from clangd >= 16
    model->waitForPreparedForInlineThen([protectedThis = Ref { *this }, contextId, model = model] () mutable { // need this for return video layer
        RunLoop::mainSingleton().dispatch([protectedThis = WTF::move(protectedThis), contextId, model = WTF::move(model)] () mutable {
            model->setVideoFullscreenLayer(nil, [protectedThis = WTF::move(protectedThis), contextId] () mutable {
                RunLoop::mainSingleton().dispatch([protectedThis = WTF::move(protectedThis), contextId] {
                    if (RefPtr page = protectedThis->m_page.get())
                        page->send(Messages::VideoPresentationManagerProxy::SetHasVideoContentLayer(contextId, false));
                });
            });
        });
    });
}

#if !PLATFORM(IOS_FAMILY)
void VideoPresentationManager::didSetupFullscreen(WebCore::MediaPlayerClientIdentifier contextId)
{
    ASSERT(m_page);
    auto [model, interface] = ensureModelAndInterface(contextId);
    INFO_LOG(LOGIDENTIFIER, model->logIdentifier());
    RetainPtr videoLayer = interface->rootLayer().get();

    model->setVideoFullscreenLayer(videoLayer.get(), [protectedThis = Ref { *this }, contextId] () mutable {
        RunLoop::mainSingleton().dispatch([protectedThis = WTF::move(protectedThis), contextId] {
            if (RefPtr page = protectedThis->m_page.get())
                page->send(Messages::VideoPresentationManagerProxy::EnterFullscreen(contextId));
        });
    });
}
#endif

void VideoPresentationManager::willExitFullscreen(WebCore::MediaPlayerClientIdentifier contextId)
{
    auto [model, interface] = ensureModelAndInterface(contextId);
    INFO_LOG(LOGIDENTIFIER, model->logIdentifier());

    auto* videoElement = model->videoElement();
    if (!videoElement)
        return;

    RunLoop::mainSingleton().dispatch([protectedThis = Ref { *this }, videoElement = WebCore::GCPersistent { videoElement }, contextId] {
        videoElement->willExitFullscreen();
        if (RefPtr page = protectedThis->m_page.get())
            page->send(Messages::VideoPresentationManagerProxy::PreparedToExitFullscreen(contextId));
    });
}

void VideoPresentationManager::didEnterFullscreen(WebCore::MediaPlayerClientIdentifier contextId, std::optional<WebCore::FloatSize> size)
{
    auto [model, interface] = ensureModelAndInterface(contextId);
    if (size)
        INFO_LOG(LOGIDENTIFIER, model->logIdentifier(), *size);
    else
        INFO_LOG(LOGIDENTIFIER, model->logIdentifier(), "(empty)");

    interface->setAnimationState(VideoPresentationInterfaceContext::AnimationType::None);
    interface->setIsFullscreen(false);

    auto* videoElement = model->videoElement();
    if (!videoElement)
        return;

    videoElement->didEnterFullscreenOrPictureInPicture(valueOrDefault(size));

    if (interface->targetIsFullscreen() || interface->fullscreenStandby()) {
#if ENABLE(IMAGE_ANALYSIS) && PLATFORM(IOS_FAMILY)
        m_playbackSessionManager->textRecognitionRequest().requestTextRecognitionFor(contextId);
#endif
        return;
    }

    // exit fullscreen now if it was previously requested during an animation.
    RunLoop::mainSingleton().dispatch([protectedThis = Ref { *this }, videoElement = WebCore::GCPersistent { videoElement }] {
        if (protectedThis->m_page)
            protectedThis->exitVideoFullscreenForVideoElement(*videoElement, [](bool) { });
    });
}

#if ENABLE(LINEAR_MEDIA_PLAYER)
void VideoPresentationManager::didEnterExternalPlayback(WebCore::MediaPlayerClientIdentifier contextId)
{
    auto [model, interface] = ensureModelAndInterface(contextId);
    INFO_LOG(LOGIDENTIFIER, model->logIdentifier());

    auto* videoElement = model->videoElement();
    if (!videoElement)
        return;

    videoElement->didEnterExternalPlayback();
}

void VideoPresentationManager::didExitExternalPlayback(WebCore::MediaPlayerClientIdentifier contextId)
{
    auto [model, interface] = ensureModelAndInterface(contextId);
    INFO_LOG(LOGIDENTIFIER, model->logIdentifier());

    auto* videoElement = model->videoElement();
    if (!videoElement)
        return;

    videoElement->didExitExternalPlayback();
}
#endif

void VideoPresentationManager::failedToEnterFullscreen(WebCore::MediaPlayerClientIdentifier contextId)
{
#if PLATFORM(IOS_FAMILY)
    Ref model = ensureModel(contextId);
    INFO_LOG(LOGIDENTIFIER, model->logIdentifier());

    RunLoop::mainSingleton().dispatch([protectedThis = Ref { *this }, contextId] {
        if (RefPtr page = protectedThis->m_page.get())
            page->send(Messages::VideoPresentationManagerProxy::CleanupFullscreen(contextId));
    });
#endif
}

void VideoPresentationManager::didExitFullscreen(WebCore::MediaPlayerClientIdentifier contextId)
{
    INFO_LOG(LOGIDENTIFIER, contextId.toUInt64());

    auto [model, interface] = ensureModelAndInterface(contextId);

#if PLATFORM(IOS_FAMILY)
#if ENABLE(IMAGE_ANALYSIS)
    m_playbackSessionManager->textRecognitionRequest().requestTextRecognitionFor(contextId);
#endif

    RunLoop::mainSingleton().dispatch([protectedThis = Ref { *this }, contextId] {
        if (RefPtr page = protectedThis->m_page.get())
            page->send(Messages::VideoPresentationManagerProxy::CleanupFullscreen(contextId));
    });
#else
    // FIXME: Capturing structured bindings is a C++20 feature, only supported from clangd >= 16
    model->waitForPreparedForInlineThen([protectedThis = Ref { *this }, contextId, interface = WTF::move(interface), model = model]() mutable {
        RunLoop::mainSingleton().dispatch([protectedThis = WTF::move(protectedThis), contextId, interface = WTF::move(interface), model = WTF::move(model)] () mutable {
            model->setVideoFullscreenLayer(nil, [protectedThis = WTF::move(protectedThis), contextId, interface = WTF::move(interface)] () mutable {
                RunLoop::mainSingleton().dispatch([protectedThis = WTF::move(protectedThis), contextId, interface = WTF::move(interface)] {
                    if (interface->rootLayer()) {
                        interface->setRootLayer(nullptr);
                        interface->setLayerHostingContext(nullptr);
                    }
                    if (RefPtr page = protectedThis->m_page.get())
                        page->send(Messages::VideoPresentationManagerProxy::CleanupFullscreen(contextId));
                });
            });
        });
    });
#endif
}

void VideoPresentationManager::didCleanupFullscreen(WebCore::MediaPlayerClientIdentifier contextId)
{
    INFO_LOG(LOGIDENTIFIER, contextId.toUInt64());

    auto [model, interface] = ensureModelAndInterface(contextId);

    if (interface->rootLayer()) {
        interface->setRootLayer(nullptr);
        interface->setLayerHostingContext(nullptr);
    }

    interface->setAnimationState(VideoPresentationInterfaceContext::AnimationType::None);
    interface->setIsFullscreen(false);
    HTMLMediaElementEnums::VideoFullscreenMode mode = interface->fullscreenMode();
    bool standby = interface->fullscreenStandby();
    bool targetIsFullscreen = interface->targetIsFullscreen();

    model->setVideoFullscreenLayer(nil);
    auto* videoElement = model->videoElement();
    if (videoElement)
        videoElement->didExitFullscreenOrPictureInPicture();

    interface->setFullscreenStandby(false);
    if (interface->fullscreenMode() != HTMLMediaElementEnums::VideoFullscreenModeInWindow) {
        interface->setFullscreenMode(HTMLMediaElementEnums::VideoFullscreenModeNone);
        removeClientForContext(contextId);
    }

    if (!videoElement || !targetIsFullscreen || mode == HTMLMediaElementEnums::VideoFullscreenModeNone || mode == HTMLMediaElementEnums::VideoFullscreenModeInWindow) {
        setCurrentVideoFullscreenMode(interface, HTMLMediaElementEnums::VideoFullscreenModeNone);
        return;
    }

    RunLoop::mainSingleton().dispatch([protectedThis = Ref { *this }, videoElement = WebCore::GCPersistent { videoElement }, mode, standby] mutable {
        if (protectedThis->m_page)
            protectedThis->enterVideoFullscreenForVideoElement(*videoElement, WTF::move(mode), standby);
    });
}

void VideoPresentationManager::setVideoLayerGravityEnum(WebCore::MediaPlayerClientIdentifier contextId, unsigned gravity)
{
    Ref model = ensureModel(contextId);
    INFO_LOG(LOGIDENTIFIER, model->logIdentifier(), gravity);

    model->setVideoLayerGravity((MediaPlayerEnums::VideoGravity)gravity);
}

void VideoPresentationManager::fullscreenMayReturnToInline(WebCore::MediaPlayerClientIdentifier contextId, bool isPageVisible)
{
    if (!m_page)
        return;

    Ref model = ensureModel(contextId);
    auto* videoElement = model->videoElement();

    if (!isPageVisible)
        videoElement->scrollIntoViewIfNotVisible(false);
    RefPtr { m_page.get() }->send(Messages::VideoPresentationManagerProxy::PreparedToReturnToInline(contextId, true, inlineVideoFrame(*videoElement)));
}

void VideoPresentationManager::requestRouteSharingPolicyAndContextUID(WebCore::MediaPlayerClientIdentifier contextId, CompletionHandler<void(WebCore::RouteSharingPolicy, String&&)>&& reply)
{
    ensureModel(contextId)->requestRouteSharingPolicyAndContextUID(WTF::move(reply));
}

void VideoPresentationManager::ensureUpdatedVideoDimensions(WebCore::MediaPlayerClientIdentifier contextId, WebCore::FloatSize existingVideoDimensions)
{
    RefPtr page = m_page.get();
    if (!page)
        return;

    auto modelAndInterface = m_contextMap.getOptional(contextId);
    if (!modelAndInterface)
        return;
    Ref model = std::get<0>(*modelAndInterface);

    auto videoDimensions = model->videoDimensions();
    if (videoDimensions == existingVideoDimensions)
        return;

    ALWAYS_LOG(LOGIDENTIFIER, "existingVideoDimensions=", existingVideoDimensions, ", videoDimensions=", videoDimensions);
    page->send(Messages::VideoPresentationManagerProxy::SetVideoDimensions(contextId, videoDimensions));
}

void VideoPresentationManager::setCurrentVideoFullscreenMode(VideoPresentationInterfaceContext& interface, HTMLMediaElementEnums::VideoFullscreenMode mode)
{
    interface.setTargetIsFullscreen(mode != HTMLMediaElementEnums::VideoFullscreenModeNone);
    m_currentVideoFullscreenMode = mode;
}

void VideoPresentationManager::setVideoLayerFrameFenced(WebCore::MediaPlayerClientIdentifier contextId, WebCore::FloatRect bounds, bool captionsLayerIsLaidOutExternally, WTF::MachSendRightAnnotated&& sendRightAnnotated)
{
    RELEASE_LOG_FORWARDABLE(Media, VideoPresentationManagerSetVideoLayerFrameFenced, contextId.toUInt64(), sendRightAnnotated.sendRight.sendRight(), static_cast<uint64_t>(sendRightAnnotated.data.size()));

    auto [model, interface] = ensureModelAndInterface(contextId);

    if (std::isnan(bounds.x()) || std::isnan(bounds.y()) || std::isnan(bounds.width()) || std::isnan(bounds.height())) {
        auto* videoElement = model->videoElement();
        auto videoRect = inlineVideoFrame(*videoElement);
        bounds = FloatRect(0, 0, videoRect.width(), videoRect.height());
    }

    if (interface->layerHostingContext() && interface->layerHostingContext()->rootLayer()) {
        interface->layerHostingContext()->setFencePort(sendRightAnnotated.sendRight.sendRight());
        model->setVideoLayerFrame(bounds);
    } else
        model->setVideoSizeFenced(bounds.size(), WTF::move(sendRightAnnotated));

    if (!captionsLayerIsLaidOutExternally)
        model->setTextTrackRepresentationBounds(enclosingIntRect(bounds));
}

void VideoPresentationManager::setVideoFullscreenFrame(WebCore::MediaPlayerClientIdentifier contextId, WebCore::FloatRect frame)
{
    INFO_LOG(LOGIDENTIFIER, contextId.toUInt64());
    ensureModel(contextId)->setVideoFullscreenFrame(frame);
}

void VideoPresentationManager::setProjectionViewportSize(WebCore::MediaPlayerClientIdentifier contextId, WebCore::FloatSize size)
{
    Ref model = ensureModel(contextId);
    auto* videoElement = model->videoElement();
    if (!videoElement)
        return;

    videoElement->setProjectionViewportSize(size);
}

void VideoPresentationManager::setSpatialCamera(WebCore::MediaPlayerClientIdentifier contextId, double yaw, double pitch, double fieldOfView)
{
    Ref model = ensureModel(contextId);
    auto* videoElement = model->videoElement();
    if (!videoElement)
        return;

    videoElement->setYaw(yaw);
    videoElement->setPitch(pitch);
    videoElement->setFieldOfView(fieldOfView);
}

void VideoPresentationManager::updateTextTrackRepresentationForVideoElement(WebCore::HTMLVideoElement& videoElement, ShareableBitmap::Handle&& textTrack)
{
    if (!m_page)
        return;
    auto contextId = m_videoElements.get(videoElement);
    if (!contextId)
        return;
    m_page->send(Messages::VideoPresentationManagerProxy::TextTrackRepresentationUpdate(*contextId, WTF::move(textTrack)));
}

void VideoPresentationManager::setTextTrackRepresentationContentScaleForVideoElement(WebCore::HTMLVideoElement& videoElement, float scale)
{
    if (!m_page)
        return;
    auto contextId = m_videoElements.get(videoElement);
    if (!contextId)
        return;
    m_page->send(Messages::VideoPresentationManagerProxy::TextTrackRepresentationSetContentsScale(*contextId, scale));

}

void VideoPresentationManager::setTextTrackRepresentationIsHiddenForVideoElement(WebCore::HTMLVideoElement& videoElement, bool hidden)
{
    if (!m_page)
        return;
    auto contextId = m_videoElements.get(videoElement);
    if (!contextId)
        return;
    m_page->send(Messages::VideoPresentationManagerProxy::TextTrackRepresentationSetHidden(*contextId, hidden));

}

void VideoPresentationManager::setRequiresTextTrackRepresentation(WebCore::MediaPlayerClientIdentifier contextId, bool requiresTextTrackRepresentation)
{
    ensureModel(contextId)->setRequiresTextTrackRepresentation(requiresTextTrackRepresentation);
}

void VideoPresentationManager::setTextTrackRepresentationBounds(WebCore::MediaPlayerClientIdentifier contextId, const IntRect& bounds)
{
    ensureModel(contextId)->setTextTrackRepresentationBounds(bounds);
}

#if !RELEASE_LOG_DISABLED
const Logger& VideoPresentationManager::logger() const
{
    return m_playbackSessionManager->logger();
}

uint64_t VideoPresentationManager::logIdentifier() const
{
    return m_playbackSessionManager->logIdentifier();
}

ASCIILiteral VideoPresentationManager::logClassName() const
{
    return m_playbackSessionManager->logClassName();
}

WTFLogChannel& VideoPresentationManager::logChannel() const
{
    return WebKit2LogFullscreen;
}
#endif

} // namespace WebKit

#endif // ENABLE(VIDEO_PRESENTATION_MODE)
