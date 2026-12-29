/*
 * Copyright (C) 2022-2025 Apple Inc. All rights reserved.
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
#include "RemotePageProxy.h"

#include "APIWebsitePolicies.h"
#include "DrawingAreaProxy.h"
#include "FormDataReference.h"
#include "FrameInfoData.h"
#include "HandleMessage.h"
#include "NativeWebMouseEvent.h"
#include "NavigationActionData.h"
#include "NotificationManagerMessageHandlerMessages.h"
#include "PageLoadState.h"
#include "PlatformXRSystem.h"
#include "PlatformXRSystemMessages.h"
#include "ProvisionalFrameProxy.h"
#include "RemoteMediaSessionManagerProxy.h"
#include "RemotePageDrawingAreaProxy.h"
#include "RemotePageFullscreenManagerProxy.h"
#include "RemotePageScreenOrientationManagerProxy.h"
#include "RemotePageVisitedLinkStoreRegistration.h"
#include "RemotePageWebAuthenticatorCoordinatorProxy.h"
#include "RemotePageWebDeviceOrientationUpdateProviderProxy.h"
#include "URLSchemeTaskParameters.h"
#include "UserMediaProcessManager.h"
#include "WebAuthenticatorCoordinatorProxy.h"
#include "WebBackForwardList.h"
#include "WebBackForwardListMessages.h"
#include "WebFrameProxy.h"
#include "WebNotificationManagerMessageHandler.h"
#include "WebPageInspectorController.h"
#include "WebPageMessages.h"
#include "WebPageProxy.h"
#include "WebPageProxyMessages.h"
#include "WebProcessMessages.h"
#include "WebProcessProxy.h"
#include "WebScreenOrientationManagerProxy.h"
#include <WebCore/MediaProducer.h>
#include <WebCore/PageIdentifier.h>
#include <WebCore/RemoteUserInputEventData.h>
#include <WebCore/ResourceError.h>
#include <WebCore/ResourceResponse.h>
#include <wtf/TZoneMallocInlines.h>

#if ENABLE(FULLSCREEN_API)
#include "WebFullScreenManagerProxy.h"
#endif

#if ENABLE(VIDEO_PRESENTATION_MODE)
#include "RemotePageVideoPresentationManagerProxy.h"
#include "VideoPresentationManagerProxy.h"
#endif

#if PLATFORM(IOS_FAMILY) || (PLATFORM(MAC) && ENABLE(VIDEO_PRESENTATION_MODE))
#include "PlaybackSessionManagerProxy.h"
#include "RemotePagePlaybackSessionManagerProxy.h"
#endif

#if PLATFORM(IOS_FAMILY) && ENABLE(DEVICE_ORIENTATION)
#include "WebDeviceOrientationUpdateProviderProxy.h"
#endif

#if PLATFORM(IOS_FAMILY) || (PLATFORM(MAC) && ENABLE(VIDEO_PRESENTATION_MODE))
#include "PlaybackSessionManagerProxy.h"
#include "RemotePagePlaybackSessionManagerProxy.h"
#endif

// FIXME: https://bugs.webkit.org/show_bug.cgi?id=306415
#include "WebKit-Swift.h"

namespace WebKit {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RemotePageProxy);

Ref<RemotePageProxy> RemotePageProxy::create(WebPageProxy& page, WebProcessProxy& process, const WebCore::Site& site, WebPageProxyMessageReceiverRegistration* registrationToTransfer, std::optional<WebCore::PageIdentifier> pageIDToTransfer)
{
    Ref remotePageProxy = adoptRef(*new RemotePageProxy(page, process, site, registrationToTransfer, pageIDToTransfer));
    remotePageProxy->initializeAfterAdoption();
    return remotePageProxy;
}

RemotePageProxy::RemotePageProxy(WebPageProxy& page, WebProcessProxy& process, const WebCore::Site& site, WebPageProxyMessageReceiverRegistration* registrationToTransfer, std::optional<WebCore::PageIdentifier> pageIDToTransfer)
    : m_webPageID(pageIDToTransfer.value_or(WebCore::PageIdentifier::generate()))
    , m_process(process)
    , m_page(page)
    , m_site(site)
{
    Ref backForwardListReceiver = protect(page)->backForwardListMessageReceiver();
    if (registrationToTransfer)
        m_messageReceiverRegistration.transferMessageReceivingFrom(*registrationToTransfer, *this, backForwardListReceiver);
    else
        m_messageReceiverRegistration.startReceivingMessages(m_process, m_webPageID, *this, backForwardListReceiver);
    m_process->addMessageReceiver(Messages::NotificationManagerMessageHandler::messageReceiverName(), m_webPageID, protect(page.notificationManagerMessageHandler()));
}

void RemotePageProxy::initializeAfterAdoption()
{
    RefPtr protectedPage = m_page.get();
    if (!protectedPage)
        return;

#if PLATFORM(MAC) && USE(RUNNINGBOARD)
    if (protectedPage->preferences().backgroundWebContentRunningBoardThrottlingEnabled())
        m_process->setRunningBoardThrottlingEnabled();
#endif

#if ENABLE(IPC_TESTING_API)
    if (protectedPage->preferences().ipcTestingAPIEnabled() && protectedPage->preferences().ignoreInvalidMessageWhenIPCTestingAPIEnabled())
        m_process->setIgnoreInvalidMessageForTesting();
#endif

    m_process->addRemotePageProxy(*this);

    protectedPage->didCreateRemotePage(*this);
}

void RemotePageProxy::disconnect(ShouldSendCloseMessage shouldSendCloseMessage)
{
    RefPtr page = m_page;
    if (page)
        page->isNoLongerAssociatedWithRemotePage(*this);
    if (m_drawingArea) {
        // The page's own stop messages would arrive after stopReceivingMessages() below, so stop its tasks here.
        if (page)
            page->stopAllURLSchemeTasks(m_process.ptr(), m_webPageID);
        if (shouldSendCloseMessage == ShouldSendCloseMessage::Yes)
            m_process->sendPageCloseMessage(page ? std::optional { page->identifier() } : std::nullopt, m_webPageID);
    }
    m_process->removeRemotePageProxy(*this);

    m_drawingArea = nullptr;
#if ENABLE(FULLSCREEN_API)
    m_fullscreenManager = nullptr;
#endif
#if ENABLE(VIDEO_PRESENTATION_MODE)
    m_videoPresentationManager = nullptr;
#endif
#if PLATFORM(IOS_FAMILY) && ENABLE(DEVICE_ORIENTATION)
    m_webDeviceOrientationUpdateProvider = nullptr;
#endif
#if PLATFORM(IOS_FAMILY) || (PLATFORM(MAC) && ENABLE(VIDEO_PRESENTATION_MODE))
    m_playbackSessionManager = nullptr;
#endif
    m_visitedLinkStoreRegistration = nullptr;
    m_messageReceiverRegistration.stopReceivingMessages();
    m_process->removeMessageReceiver(Messages::NotificationManagerMessageHandler::messageReceiverName(), m_webPageID);
    m_screenOrientationManager = nullptr;
#if ENABLE(WEB_AUTHN)
    m_webAuthenticatorCoordinator = nullptr;
#endif
#if ENABLE(WEBXR)
    if (m_isReceivingXRMessages) {
        m_process->removeMessageReceiver(Messages::PlatformXRSystem::messageReceiverName(), m_webPageID);
        m_isReceivingXRMessages = false;
    }
#endif
    m_disconnected = true;
}

void RemotePageProxy::injectPageIntoNewProcess()
{
    RefPtr page = m_page.get();
    if (!page) {
        ASSERT_NOT_REACHED();
        return;
    }
    if (!page->mainFrame()) {
        ASSERT_NOT_REACHED();
        return;
    }

    Ref drawingArea = *page->drawingArea();
    m_drawingArea = RemotePageDrawingAreaProxy::create(drawingArea.get(), m_process, m_webPageID);
#if ENABLE(FULLSCREEN_API)
    m_fullscreenManager = RemotePageFullscreenManagerProxy::create(pageID(), protect(page->fullScreenManager()), m_process);
#endif
#if ENABLE(VIDEO_PRESENTATION_MODE)
    m_videoPresentationManager = RemotePageVideoPresentationManagerProxy::create(pageID(), m_process, protect(page->videoPresentationManager()));
#endif
#if PLATFORM(IOS_FAMILY) && ENABLE(DEVICE_ORIENTATION)
    m_webDeviceOrientationUpdateProvider = RemotePageWebDeviceOrientationUpdateProviderProxy::create(pageID(), m_process, page->webDeviceOrientationUpdateProviderProxy());
#endif
#if PLATFORM(IOS_FAMILY) || (PLATFORM(MAC) && ENABLE(VIDEO_PRESENTATION_MODE))
    m_playbackSessionManager = RemotePagePlaybackSessionManagerProxy::create(pageID(), protect(page->playbackSessionManager()), m_process);
#endif

    if (RefPtr screenOrientationManager = page->screenOrientationManager())
        m_screenOrientationManager = RemotePageScreenOrientationManagerProxy::create(m_webPageID, screenOrientationManager.get(), m_process);

#if ENABLE(WEB_AUTHN)
    if (RefPtr authenticatorCoordinator = page->webAuthenticatorCoordinatorProxy())
        m_webAuthenticatorCoordinator = RemotePageWebAuthenticatorCoordinatorProxy::create(m_webPageID, authenticatorCoordinator.get(), m_process);
#endif

#if ENABLE(WEBXR)
    if (page->xrSystem()) {
        m_process->addMessageReceiver(Messages::PlatformXRSystem::messageReceiverName(), m_webPageID, *this);
        m_isReceivingXRMessages = true;
    }
#endif

    RefPtr websitePolicies = page->mainFrameWebsitePolicies();
    m_process->send(
        Messages::WebProcess::CreateWebPage(
            m_webPageID,
            page->creationParametersForRemotePage(m_process, drawingArea.get(), RemotePageParameters {
                page->pageLoadState().url(),
                protect(page->mainFrame())->frameTreeCreationParameters(),
                websitePolicies ? std::make_optional(websitePolicies->dataForRemotePage()) : std::nullopt,
                page->topDocumentSyncData()
            })
        ), 0
    );

    m_visitedLinkStoreRegistration = makeUnique<RemotePageVisitedLinkStoreRegistration>(*page, m_process);

    page->sendPageLevelStorageAccessToProcess(m_process, m_webPageID);
    page->sendCORSDisablingPatternsToNetworkProcessIfNecessary(m_process, m_webPageID);

#if ENABLE(WRITING_TOOLS)
    page->sendWritingToolsAvailabilityToProcess(m_process, m_webPageID);
#endif

    // frameTreeCreationParameters above contains the main frame's current frameViewportInfo.
    m_lastSentMainFrameViewportInfo = protect(page->mainFrame())->frameViewportInfo();

    WebPageInspectorController::pageWasAddedToProcess(protect(page->browsingContextGroup()), m_process, m_webPageID);
}

RemotePageProxy::~RemotePageProxy()
{
    ASSERT(m_disconnected);

    RefPtr page = m_page.get();
    if (!page)
        return;

    page->willDestroyRemotePage(*this);

    if (RefPtr client = page->pageClient())
        client->didStopUsingProcessForSiteIsolation(m_process);
}

void RemotePageProxy::didReceiveMessage(IPC::Connection& connection, IPC::Decoder& decoder)
{
    if (decoder.messageName() == Messages::WebPageProxy::IsPlayingMediaDidChange::name()) {
        IPC::handleMessage<Messages::WebPageProxy::IsPlayingMediaDidChange>(connection, decoder, this, &RemotePageProxy::isPlayingMediaDidChange);
        return;
    }
    if (decoder.messageName() == Messages::WebPageProxy::SetNetworkRequestsInProgress::name()) {
        IPC::handleMessage<Messages::WebPageProxy::SetNetworkRequestsInProgress>(connection, decoder, this, &RemotePageProxy::setNetworkRequestsInProgress);
        return;
    }
    if (decoder.messageName() == Messages::WebPageProxy::SetCanShortCircuitHorizontalWheelEvents::name()) {
        IPC::handleMessage<Messages::WebPageProxy::SetCanShortCircuitHorizontalWheelEvents>(connection, decoder, this, &RemotePageProxy::setCanShortCircuitHorizontalWheelEvents);
        return;
    }
#if ENABLE(MEDIA_STREAM)
    if (decoder.messageName() == Messages::WebPageProxy::SetShouldListenToVoiceActivity::name()) {
        IPC::handleMessage<Messages::WebPageProxy::SetShouldListenToVoiceActivity>(connection, decoder, this, &RemotePageProxy::setShouldListenToVoiceActivity);
        return;
    }
#endif
    if (decoder.messageName() == Messages::WebPageProxy::StartURLSchemeTask::name()) {
        IPC::handleMessage<Messages::WebPageProxy::StartURLSchemeTask>(connection, decoder, this, &RemotePageProxy::startURLSchemeTask);
        return;
    }
#if ENABLE(MODEL_PROCESS)
    if (decoder.messageName() == Messages::WebPageProxy::SetHasModelElement::name()) {
        IPC::handleMessage<Messages::WebPageProxy::SetHasModelElement>(connection, decoder, this, &RemotePageProxy::setHasModelElement);
        return;
    }
#endif
#if HAVE(VISIBILITY_PROPAGATION_VIEW)
    if (decoder.messageName() == Messages::WebPageProxy::DidCreateContextInWebProcessForVisibilityPropagation::name()) {
        IPC::handleMessage<Messages::WebPageProxy::DidCreateContextInWebProcessForVisibilityPropagation>(connection, decoder, this, &RemotePageProxy::didCreateContextInWebProcessForVisibilityPropagation);
        return;
    }
#endif // HAVE(VISIBILITY_PROPAGATION_VIEW)
#if PLATFORM(GTK) || PLATFORM(WPE)
    if (decoder.messageName() == Messages::WebPageProxy::BindAccessibilityTree::name()) {
        IPC::handleMessage<Messages::WebPageProxy::BindAccessibilityTree>(connection, decoder, this, &RemotePageProxy::bindAccessibilityTree);
        return;
    }
#endif

    RefPtr page = m_page.get();
    if (!page)
        return;

    if (decoder.messageReceiverName() == Messages::WebBackForwardList::messageReceiverName()) {
        Ref backForwardListReceiver = page->backForwardListMessageReceiver();
        backForwardListReceiver->didReceiveMessage(connection, decoder);
        return;
    }
#if ENABLE(WEBXR)
    if (decoder.messageReceiverName() == Messages::PlatformXRSystem::messageReceiverName()) {
        if (RefPtr xrSystem = page->xrSystem())
            xrSystem->didReceiveMessage(connection, decoder);
        return;
    }
#endif
    page->didReceiveMessage(connection, decoder);
}

void RemotePageProxy::didReceiveSyncMessage(IPC::Connection& connection, IPC::Decoder& decoder, UniqueRef<IPC::Encoder>& encoder)
{
    if (decoder.messageName() == Messages::WebPageProxy::LoadSynchronousURLSchemeTask::name()) {
        IPC::handleMessageSynchronous<Messages::WebPageProxy::LoadSynchronousURLSchemeTask>(connection, decoder, encoder, this, &RemotePageProxy::loadSynchronousURLSchemeTask);
        return;
    }

    if (RefPtr page = m_page.get()) {
        if (decoder.messageReceiverName() == Messages::WebBackForwardList::messageReceiverName()) {
            Ref backForwardListReceiver = page->backForwardListMessageReceiver();
            backForwardListReceiver->didReceiveSyncMessage(connection, decoder, encoder);
        }
#if ENABLE(WEBXR)
        else if (decoder.messageReceiverName() == Messages::PlatformXRSystem::messageReceiverName()) {
            if (RefPtr xrSystem = page->xrSystem())
                xrSystem->didReceiveSyncMessage(connection, decoder, encoder);
        }
#endif
        else
            page->didReceiveSyncMessage(connection, decoder, encoder);
    }
}

WebPageProxy* RemotePageProxy::page() const
{
    return m_page.get();
}

void RemotePageProxy::startURLSchemeTask(IPC::Connection& connection, URLSchemeTaskParameters&& parameters)
{
    if (RefPtr page = m_page)
        page->startURLSchemeTaskShared(connection, m_process.copyRef(), m_webPageID, WTF::move(parameters));
}

void RemotePageProxy::loadSynchronousURLSchemeTask(IPC::Connection& connection, URLSchemeTaskParameters&& parameters, CompletionHandler<void(const WebCore::ResourceResponse&, const WebCore::ResourceError&, Vector<uint8_t>&&)>&& reply)
{
    if (RefPtr page = m_page)
        page->loadSynchronousURLSchemeTaskShared(connection, m_process.copyRef(), m_webPageID, WTF::move(parameters), WTF::move(reply));
    else
        reply({ }, { }, { });
}

void RemotePageProxy::isPlayingMediaDidChange(WebCore::MediaProducerMediaStateFlags newState)
{
#if ENABLE(MEDIA_STREAM)
    bool didStopAudioCapture = m_mediaState.containsAny(WebCore::MediaProducer::IsCapturingAudioMask) && !newState.containsAny(WebCore::MediaProducer::IsCapturingAudioMask);
    bool didStopVideoCapture = m_mediaState.containsAny(WebCore::MediaProducer::IsCapturingVideoMask) && !newState.containsAny(WebCore::MediaProducer::IsCapturingVideoMask);
#endif

    m_mediaState = newState;

    m_process->updateAudibleMediaAssertions();
    m_process->updateMediaStreamingActivity();

    RefPtr page = m_page.get();
    if (!page || page->isClosed())
        return;

    page->updatePlayingMediaDidChange(WebPageProxy::CanDelayNotification::Yes);

#if ENABLE(MEDIA_STREAM)
    if (didStopAudioCapture || didStopVideoCapture)
        UserMediaProcessManager::singleton().revokeSandboxExtensionsIfNeeded(m_process);
#endif
}

void RemotePageProxy::setNetworkRequestsInProgress(bool hasNetworkRequestsInProgress)
{
    m_hasNetworkRequestsInProgress = hasNetworkRequestsInProgress;

    RefPtr page = m_page.get();
    if (!page || page->isClosed())
        return;

    page->networkRequestsInProgressDidChange();
}

#if ENABLE(MEDIA_STREAM)
void RemotePageProxy::setShouldListenToVoiceActivity(bool shouldListen)
{
    if (m_shouldListenToVoiceActivity == shouldListen)
        return;

    m_shouldListenToVoiceActivity = shouldListen;

    RefPtr page { m_page };
    if (!page || page->isClosed())
        return;

    page->updateShouldListenToVoiceActivity();
}
#endif

void RemotePageProxy::setCanShortCircuitHorizontalWheelEvents(bool canShortCircuitHorizontalWheelEvents)
{
    if (m_canShortCircuitHorizontalWheelEvents == canShortCircuitHorizontalWheelEvents)
        return;

    m_canShortCircuitHorizontalWheelEvents = canShortCircuitHorizontalWheelEvents;

    RefPtr page = m_page.get();
    if (!page || page->isClosed())
        return;

    page->updateCanShortCircuitHorizontalWheelEvents();
}

void RemotePageProxy::setDrawingArea(DrawingAreaProxy* drawingArea)
{
    RefPtr page = m_page.get();
    if (!page)
        return;

    RefPtr mainFrame = page->mainFrame();
    if (!mainFrame)
        return;

    if (!drawingArea) {
        m_drawingArea = nullptr;
        return;
    }

    if (m_drawingArea && m_drawingArea->identifier() == drawingArea->identifier())
        return;

    m_drawingArea = RemotePageDrawingAreaProxy::create(*drawingArea, m_process, m_webPageID);
    RefPtr websitePolicies = page->mainFrameWebsitePolicies();
    m_process->send(
        Messages::WebProcess::CreateWebPage(
            m_webPageID,
            page->creationParametersForRemotePage(m_process, *drawingArea, RemotePageParameters {
                page->pageLoadState().url(),
                mainFrame->frameTreeCreationParameters(),
                websitePolicies ? std::make_optional(websitePolicies->dataForRemotePage()) : std::nullopt,
                page->topDocumentSyncData()
            })
        ), 0
    );

    // frameTreeCreationParameters above contains the main frame's current frameViewportInfo.
    m_lastSentMainFrameViewportInfo = mainFrame->frameViewportInfo();

    WebPageInspectorController::pageWasAddedToProcess(protect(page->browsingContextGroup()), m_process, m_webPageID);
}

void RemotePageProxy::setCurrentOrientation(WebCore::ScreenOrientationType orientation)
{
    RefPtr page = m_page.get();
    if (!page)
        return;

    if (RefPtr manager = page->screenOrientationManager())
        manager->setCurrentOrientation(orientation);
}

#if ENABLE(DEVICE_ORIENTATION)
void RemotePageProxy::clearDeviceOrientationAndMotionPermissions()
{
    m_process->send(Messages::WebPage::ClearDeviceOrientationAndMotionPermissions(), m_webPageID);
}
#endif

#if HAVE(VISIBILITY_PROPAGATION_VIEW)
void RemotePageProxy::didCreateContextInWebProcessForVisibilityPropagation(LayerHostingContextID contextID)
{
    m_contextIDForVisibilityPropagationInWebProcess = contextID;

    RefPtr page = m_page.get();
    if (!page)
        return;

    if (RefPtr client = page->pageClient())
        client->didStartUsingProcessForSiteIsolation(m_process, contextID);

}
#endif

}
