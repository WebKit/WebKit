/*
 * Copyright (C) 2011 Apple Inc. All rights reserved.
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
#include "WebFullScreenManagerProxy.h"

#if ENABLE(FULLSCREEN_API)

#include "APIFullscreenClient.h"
#include "APIPageConfiguration.h"
#include "MessageSenderInlines.h"
#include "RemotePageFullscreenManagerProxy.h"
#include "WebAutomationSession.h"
#include "WebFrameProxy.h"
#include "WebFullScreenManagerMessages.h"
#include "WebFullScreenManagerProxyMessages.h"
#include "WebPageProxy.h"
#include "WebProcessPool.h"
#include "WebProcessProxy.h"
#include <WebCore/IntRect.h>
#include <WebCore/MIMETypeRegistry.h>
#include <WebCore/ScreenOrientationType.h>
#include <wtf/Borrow.h>
#include <wtf/CallbackAggregator.h>
#include <wtf/CoroutineUtilities.h>
#include <wtf/FileHandle.h>
#include <wtf/LoggerHelper.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/MakeString.h>

#if ENABLE(QUICKLOOK_FULLSCREEN)
#include <ImageIO/ImageIO.h>
#include <WebCore/ShareableBitmap.h>
#include <WebCore/ShareableSpatialImage.h>
#include <wtf/cf/VectorCF.h>
#endif

namespace WebKit {
using namespace WebCore;

#if ENABLE(QUICKLOOK_FULLSCREEN)
static WorkQueue& sharedQuickLookFileQueue()
{
    static NeverDestroyed<Ref<WorkQueue>> queue(WorkQueue::create("com.apple.WebKit.QuickLookFileQueue"_s, WorkQueue::QOS::UserInteractive));
    return queue.get();
}
#endif

WTF_MAKE_TZONE_ALLOCATED_IMPL(WebFullScreenManagerProxy);

Ref<WebFullScreenManagerProxy> WebFullScreenManagerProxy::create(WebPageProxy& page, WebFullScreenManagerProxyClient& client)
{
    return adoptRef(*new WebFullScreenManagerProxy(page, client));
}

WebFullScreenManagerProxy::WebFullScreenManagerProxy(WebPageProxy& page, WebFullScreenManagerProxyClient& client)
    : m_page(page)
    , m_client(client)
#if !RELEASE_LOG_DISABLED
    , m_logger(page.logger())
    , m_logIdentifier(page.logIdentifier())
#endif
{
    protect(page.legacyMainFrameProcess())->addMessageReceiver(Messages::WebFullScreenManagerProxy::messageReceiverName(), page.webPageIDInMainFrameProcess(), *this);
}

WebFullScreenManagerProxy::~WebFullScreenManagerProxy()
{
    if (RefPtr page = m_page.get())
        protect(page->legacyMainFrameProcess())->removeMessageReceiver(Messages::WebFullScreenManagerProxy::messageReceiverName(), page->webPageIDInMainFrameProcess());
    detachFromClient();
    callCloseCompletionHandlers();
}

std::optional<SharedPreferencesForWebProcess> WebFullScreenManagerProxy::sharedPreferencesForWebProcess(const IPC::Connection& connection) const
{
    return dynamicDowncast<WebProcessProxy>(AuxiliaryProcessProxy::fromConnection(connection))->sharedPreferencesForWebProcess();
}

template<typename M> void WebFullScreenManagerProxy::sendToWebProcess(M&& message)
{
    RefPtr page = m_page.get();
    if (!page)
        return;
    RefPtr fullScreenProcess = m_fullScreenProcess.get();
    if (!fullScreenProcess)
        return;
    fullScreenProcess->send(std::forward<M>(message), page->webPageIDInProcess(*fullScreenProcess));
}

void WebFullScreenManagerProxy::didEnterFullScreen(CompletionHandler<void(bool)>&& completionHandler)
{
    ALWAYS_LOG(LOGIDENTIFIER);
    RefPtr page = m_page.get();
    if (!page)
        return completionHandler(false);

    if (!m_fullScreenFrameID) {
        ALWAYS_LOG(LOGIDENTIFIER, "fullscreen was closed while entering; bailing");
        return completionHandler(false);
    }

    m_fullscreenState = FullscreenState::InFullscreen;
    page->fullscreenClient().didEnterFullscreen(page.get());
    completionHandler(true);

    if (page->isControlledByAutomation()) {
        if (RefPtr automationSession = page->configuration().processPool().automationSession())
            automationSession->didEnterFullScreenForPage(*page);
    }
}

void WebFullScreenManagerProxy::callCloseCompletionHandlers()
{
    auto closeMediaCallbacks = WTF::move(m_closeCompletionHandlers);
    for (auto& callback : borrow(closeMediaCallbacks))
        callback();
}

void WebFullScreenManagerProxy::closeWithCallback(CompletionHandler<void()>&& completionHandler)
{
    m_closeCompletionHandlers.append(WTF::move(completionHandler));
    close();
}

void WebFullScreenManagerProxy::setAnimatingFullScreen(bool animating)
{
    sendToWebProcess(Messages::WebFullScreenManager::SetAnimatingFullScreen(animating));
}

void WebFullScreenManagerProxy::requestRestoreFullScreen(CompletionHandler<void(bool)>&& completionHandler)
{
    ALWAYS_LOG(LOGIDENTIFIER);
    RefPtr page = m_page.get();
    if (!page)
        return completionHandler(false);
    RefPtr fullScreenProcess = m_fullScreenProcess.get();
    if (!fullScreenProcess)
        return completionHandler(false);
    fullScreenProcess->sendWithAsyncReply(Messages::WebFullScreenManager::RequestRestoreFullScreen(), WTF::move(completionHandler), page->webPageIDInProcess(*fullScreenProcess));
}

void WebFullScreenManagerProxy::requestExitFullScreen()
{
    ALWAYS_LOG(LOGIDENTIFIER);
    sendToWebProcess(Messages::WebFullScreenManager::RequestExitFullScreen());
}

void WebFullScreenManagerProxy::setFullscreenInsets(const WebCore::FloatBoxExtent& insets)
{
    sendToWebProcess(Messages::WebFullScreenManager::SetFullscreenInsets(insets));
}

void WebFullScreenManagerProxy::setFullscreenAutoHideDuration(Seconds duration)
{
    sendToWebProcess(Messages::WebFullScreenManager::SetFullscreenAutoHideDuration(duration));
}

void WebFullScreenManagerProxy::closeFullScreen(IPC::Connection& connection)
{
    MESSAGE_CHECK_BASE(isFullScreenInSendingProcess(connection), connection);
    close();
}

#if PLATFORM(IOS_FAMILY)
void WebFullScreenManagerProxy::beginRequestFullscreen()
{
    if (CheckedPtr client = m_client)
        client->beginRequestFullscreen();
}

void WebFullScreenManagerProxy::endRequestFullscreen()
{
    if (CheckedPtr client = m_client)
        client->endRequestFullscreen();
}
#endif

void WebFullScreenManagerProxy::close()
{
    if (CheckedPtr client = m_client)
        client->closeFullScreenManager();

    if (m_fullscreenState == FullscreenState::NotInFullscreen)
        return;

    m_fullscreenState = FullscreenState::NotInFullscreen;

    if (auto frameID = std::exchange(m_fullScreenFrameID, { }))
        exitFullScreenInOtherProcesses(*frameID, [] { });

    if (RefPtr page = m_page.get())
        page->fullscreenClient().didExitFullscreen(page.get());
}

void WebFullScreenManagerProxy::detachFromClient()
{
    close();
    m_client = nullptr;
}

// FIXME: This should be detected as NODELETE (rdar://182377452).
SUPPRESS_NODELETE void WebFullScreenManagerProxy::attachToNewClient(WebFullScreenManagerProxyClient& client)
{
    m_client = &client;
}

bool WebFullScreenManagerProxy::isFullScreen()
{
    CheckedPtr client = m_client;
    return client && client->isFullScreen();
}

bool WebFullScreenManagerProxy::blocksReturnToFullscreenFromPictureInPicture() const
{
    return m_blocksReturnToFullscreenFromPictureInPicture;
}

// A missing frame or page is a race, not an invalid message; callers already return early.
bool WebFullScreenManagerProxy::isFrameInSendingProcess(FrameIdentifier frameID, IPC::Connection& connection) const
{
    RefPtr page = m_page.get();
    RefPtr frame = WebFrameProxy::webFrame(frameID);
    if (!page || !frame)
        return true;
    return frame->page() == page.get() && &frame->process() == WebProcessProxy::fromConnection(connection).ptr();
}

bool WebFullScreenManagerProxy::isFullScreenInSendingProcess(IPC::Connection& connection) const
{
    if (m_fullScreenFrameID)
        return isFrameInSendingProcess(*m_fullScreenFrameID, connection);
    RefPtr fullScreenProcess = m_fullScreenProcess.get();
    if (!fullScreenProcess)
        return true;
    return fullScreenProcess.get() == WebProcessProxy::fromConnection(connection).ptr();
}

Awaitable<bool> WebFullScreenManagerProxy::enterFullScreen(IPC::Connection& connection, FrameIdentifier frameID, bool blocksReturnToFullscreenFromPictureInPicture, FullScreenMediaDetails mediaDetails)
{
    MESSAGE_CHECK_BASE_COROUTINE(isFrameInSendingProcess(frameID, connection), connection);

#if ENABLE(DOCUMENT_PIP)
    // https://wicg.github.io/document-picture-in-picture/#fullscreening-the-pip-window
    // As stated in §3.2.4 Fullscreen, document picture-in-picture windows are disallowed from entering fullscreen.
    if (RefPtr page = m_page)
        MESSAGE_CHECK_BASE_COROUTINE(!page->isDocumentPictureInPicture(), connection);
#endif

    m_fullScreenProcess = dynamicDowncast<WebProcessProxy>(AuxiliaryProcessProxy::fromConnection(connection));
    m_blocksReturnToFullscreenFromPictureInPicture = blocksReturnToFullscreenFromPictureInPicture;
#if PLATFORM(IOS_FAMILY)
#if ENABLE(VIDEO_USES_ELEMENT_FULLSCREEN)
    m_isVideoElement = mediaDetails.type == FullScreenMediaDetails::Type::Video;
#endif
    m_isProjectedVideo = mediaDetails.isProjectedVideo;
#if ENABLE(QUICKLOOK_FULLSCREEN)
    m_mediaDetails = WTF::move(mediaDetails);
    m_launchInImmersive = mediaDetails.launchInImmersive;
#endif // ENABLE(QUICKLOOK_FULLSCREEN)
#endif // PLATFORM(IOS_FAMILY)

    RefPtr page = m_page.get();
    if (!page)
        co_return false;

    RefPtr webFrame = WebFrameProxy::webFrame(frameID);
    if (!webFrame)
        co_return false;

    saveScrollPositionInMainFrameProcess(WebProcessProxy::fromConnection(connection));

    {
        CheckedPtr client = m_client;
        if (!client)
            co_return false;
        bool success = co_await AwaitableFromCompletionHandler<bool> { [=] (auto completionHandler) {
            client->enterFullScreen(mediaDetails.mediaDimensions, WTF::move(completionHandler));
        } };
        ALWAYS_LOG(LOGIDENTIFIER);
        if (!success)
            co_return false;
    }

    m_fullscreenState = FullscreenState::EnteringFullscreen;
    m_fullScreenFrameID = frameID;
    page->fullscreenClient().willEnterFullscreen(page.get());

    auto needsPresentationUpdate = co_await AwaitableFromCompletionHandler<NeedsPresentationUpdate> { [this, protectedThis = Ref { *this }, frameID] (auto completionHandler) {
        enterFullScreenForOwnerElementsInOtherProcesses(frameID, WTF::move(completionHandler));
    } };

    if (needsPresentationUpdate == NeedsPresentationUpdate::Yes) {
        ASSERT(protect(page->preferences())->siteIsolationEnabled());
        co_await page->nextPresentationUpdate();
    }

    co_return true;
}

void WebFullScreenManagerProxy::enterFullScreenForOwnerElementsInOtherProcesses(FrameIdentifier frameID, CompletionHandler<void(NeedsPresentationUpdate)>&& completionHandler)
{
    class CallbackAggregator : public RefCounted<CallbackAggregator> {
    public:
        static Ref<CallbackAggregator> create(CompletionHandler<void(NeedsPresentationUpdate)>&& completionHandler) { return adoptRef(*new CallbackAggregator(WTF::move(completionHandler))); }
        void requirePresentationUpdate() { m_result = NeedsPresentationUpdate::Yes; }
        ~CallbackAggregator()
        {
            m_completionHandler(m_result);
        }
    private:
        CallbackAggregator(CompletionHandler<void(NeedsPresentationUpdate)>&& completionHandler)
            : m_completionHandler(WTF::move(completionHandler)) { }
        CompletionHandler<void(NeedsPresentationUpdate)> m_completionHandler;
        NeedsPresentationUpdate m_result { NeedsPresentationUpdate::No };
    };

    Ref aggregator = CallbackAggregator::create(WTF::move(completionHandler));

    RefPtr webFrame = WebFrameProxy::webFrame(frameID);
    if (!webFrame)
        return;
    RefPtr page = m_page.get();
    if (!page)
        return;

    // Traverse from the frame's parent to the main frame and tell each unique process the lowest frame to start fullscreening.
    HashSet<ProcessIdentifier> processes { webFrame->process().coreProcessIdentifier() };
    for (RefPtr currentFrame = webFrame; currentFrame; currentFrame = currentFrame->parentFrame()) {
        RefPtr ancestor = currentFrame->parentFrame();
        if (!ancestor)
            break;
        auto addResult = processes.add(ancestor->process().coreProcessIdentifier());
        if (addResult.isNewEntry) {
            Ref process = ancestor->process();
            aggregator->requirePresentationUpdate();
            process->sendWithAsyncReply(Messages::WebFullScreenManager::EnterFullScreenForOwnerElements(currentFrame->frameID()), [aggregator] { }, page->webPageIDInProcess(process));
        }
    }
}

void WebFullScreenManagerProxy::saveScrollPositionInMainFrameProcess(WebProcessProxy& fullScreenProcess)
{
    // Save before the client starts the transition, which can scroll the main frame.
    RefPtr page = m_page;
    if (!page)
        return;
    RefPtr mainFrame = page->mainFrame();
    if (!mainFrame)
        return;
    Ref mainFrameProcess = mainFrame->process();
    if (mainFrameProcess.ptr() == &fullScreenProcess)
        return;
    mainFrameProcess->send(Messages::WebFullScreenManager::SaveScrollPositionInMainFrame(), page->webPageIDInProcess(mainFrameProcess));
}

#if ENABLE(QUICKLOOK_FULLSCREEN)
void WebFullScreenManagerProxy::updateImageSource(FullScreenMediaDetails&& mediaDetails)
{
    m_mediaDetails = WTF::move(mediaDetails);

    if (CheckedPtr client = m_client)
        client->updateImageSource();
}
#endif // ENABLE(QUICKLOOK_FULLSCREEN)

static bool wasFrameRemovedFromPage(WebPageProxy& page, FrameIdentifier frameID)
{
    RefPtr frame = WebFrameProxy::webFrame(frameID);
    if (!frame)
        return true;
    while (RefPtr parent = frame->parentFrame())
        frame = WTF::move(parent);
    return frame != page.mainFrame();
}

Awaitable<void> WebFullScreenManagerProxy::exitFullScreen(IPC::Connection& connection)
{
    if (m_fullscreenState == FullscreenState::EnteringFullscreen || m_fullscreenState == FullscreenState::InFullscreen) {
        if (RefPtr page = m_page; page && m_fullScreenFrameID && wasFrameRemovedFromPage(*page, *m_fullScreenFrameID)) {
            ALWAYS_LOG(LOGIDENTIFIER, "fullscreen frame was removed, closing");
            close();
            co_return;
        }
        RefPtr fullScreenProcess = m_fullScreenProcess;
        if (fullScreenProcess && fullScreenProcess.get() != WebProcessProxy::fromConnection(connection).ptr()) {
            requestExitFullScreen();
            co_return;
        }
    }

#if ENABLE(QUICKLOOK_FULLSCREEN)
    m_mediaDetails = std::nullopt;
#endif

    {
        CheckedPtr client = m_client;
        if (!client)
            co_return;
        co_await AwaitableFromCompletionHandler<void> { [=] (auto completionHandler) {
            client->exitFullScreen(WTF::move(completionHandler));
        } };
    }

    m_fullscreenState = FullscreenState::ExitingFullscreen;
    if (RefPtr page = m_page.get())
        page->fullscreenClient().willExitFullscreen(page.get());
}

Awaitable<void> WebFullScreenManagerProxy::enterInWindowFullScreen(IPC::Connection& connection, FrameIdentifier frameID)
{
    MESSAGE_CHECK_BASE_COROUTINE_VOID(isFrameInSendingProcess(frameID, connection), connection);
    saveScrollPositionInMainFrameProcess(WebProcessProxy::fromConnection(connection));

    co_await AwaitableFromCompletionHandler<NeedsPresentationUpdate> { [this, protectedThis = Ref { *this }, frameID] (auto completionHandler) {
        enterFullScreenForOwnerElementsInOtherProcesses(frameID, WTF::move(completionHandler));
    } };
}

#if ENABLE(QUICKLOOK_FULLSCREEN)
void WebFullScreenManagerProxy::prepareQuickLookImageURL(CompletionHandler<void(URL&&)>&& completionHandler) const
{
    if (!m_mediaDetails)
        return completionHandler(URL());

    auto mediaDetails = *m_mediaDetails;
    sharedQuickLookFileQueue().dispatch([mediaDetails, completionHandler = WTF::move(completionHandler)]() mutable {
        auto heicData = WTF::switchOn(mediaDetails.imageData,
            [](const ShareableSpatialImage& spatialImage) -> RetainPtr<CFDataRef> {
                return spatialImage.createHEICData();
            },
            [](const WebCore::ShareableBitmap::Handle& bitmapHandle) -> RetainPtr<CFDataRef> {
                RefPtr bitmap = ShareableBitmap::create(ShareableBitmap::Handle(bitmapHandle), WebCore::SharedMemory::Protection::ReadOnly);
                if (!bitmap)
                    return nullptr;

                RetainPtr cgImage = bitmap->createPlatformImage();
                if (!cgImage)
                    return nullptr;

                RetainPtr destinationData = adoptCF(CFDataCreateMutable(nullptr, 0));
                RetainPtr destination = adoptCF(CGImageDestinationCreateWithData(destinationData.get(), CFSTR("public.heic"), 1, nullptr));
                CGImageDestinationAddImage(destination.get(), cgImage.get(), nullptr);

                if (!CGImageDestinationFinalize(destination.get()))
                    return nullptr;

                return destinationData;
            },
            [](const std::monostate&) -> RetainPtr<CFDataRef> {
                return nullptr;
            }
        );

        if (!heicData) {
            RunLoop::mainSingleton().dispatch([completionHandler = WTF::move(completionHandler)]() mutable {
                completionHandler(URL());
            });
            return;
        }

        auto [filePath, fileHandle] = FileSystem::openTemporaryFile("QuickLook"_s, ".heic"_s);
        ASSERT(fileHandle);

        auto span = WTF::span(heicData.get());
        auto byteCount = fileHandle.write(span);
        ASSERT_UNUSED(byteCount, byteCount == span.size());
        fileHandle = { };

        RunLoop::mainSingleton().dispatch([filePath, completionHandler = WTF::move(completionHandler)]() mutable {
            completionHandler(URL::fileURLWithFileSystemPath(filePath.get()));
        });
    });
}
#endif

std::optional<std::pair<IntRect, IntRect>> WebFullScreenManagerProxy::convertFromMainFrameToScreenCoordinates(std::pair<IntRect, IntRect> rectsInMainFrameCoordinates)
{
    RefPtr page = m_page.get();
    if (!page)
        return std::nullopt;

    CheckedPtr client = m_client;
    if (!client)
        return std::nullopt;
    return { {
        client->convertMainFrameCoordinatesInFullscreenPlaceholderViewToScreen(*page, rectsInMainFrameCoordinates.first),
        page->syncRootViewToScreen(rectsInMainFrameCoordinates.second)
    } };
}

Awaitable<bool> WebFullScreenManagerProxy::beganEnterFullScreen(IPC::Connection& connection, FrameIdentifier frameID, IntRect initialFrameInMainFrameCoordinates, IntRect finalFrameInMainFrameCoordinates)
{
    MESSAGE_CHECK_BASE_COROUTINE(isFrameInSendingProcess(frameID, connection), connection);
    m_fullScreenFrameID = frameID;

    RefPtr page = m_page.get();
    if (!page)
        co_return false;

    auto rectsInScreenCoordinates = convertFromMainFrameToScreenCoordinates({ initialFrameInMainFrameCoordinates, finalFrameInMainFrameCoordinates });
    if (!rectsInScreenCoordinates)
        co_return false;
    auto [initialFrameInScreenCoordinates, finalFrameInScreenCoordinates] = *rectsInScreenCoordinates;

    co_await page->nextPresentationUpdate();

    {
        CheckedPtr client = m_client;
        if (!client)
            co_return false;
        bool success = co_await AwaitableFromCompletionHandler<bool> { [=] (auto completionHandler) {
            client->beganEnterFullScreen(initialFrameInScreenCoordinates, finalFrameInScreenCoordinates, WTF::move(completionHandler));
        } };
        if (!success)
            co_return false;
    }

    co_return co_await AwaitableFromCompletionHandler<bool> { [this, protectedThis = Ref { *this }] (auto completionHandler) {
        didEnterFullScreen(WTF::move(completionHandler));
    } };
}

Awaitable<void> WebFullScreenManagerProxy::beganExitFullScreen(IntRect initialFrameInMainFrameCoordinates, IntRect finalFrameInMainFrameCoordinates)
{
    auto rectsInScreenCoordinates = convertFromMainFrameToScreenCoordinates({ finalFrameInMainFrameCoordinates, initialFrameInMainFrameCoordinates });
    if (!rectsInScreenCoordinates)
        co_return;
    auto [finalFrameInScreenCoordinates, initialFrameInScreenCoordinates] = *rectsInScreenCoordinates;

    {
        CheckedPtr client = m_client;
        if (!client)
            co_return;
        co_await AwaitableFromCompletionHandler<void> { [=] (auto completionHandler) {
            client->beganExitFullScreen(initialFrameInScreenCoordinates, finalFrameInScreenCoordinates, WTF::move(completionHandler));
        } };
    }

    m_fullscreenState = FullscreenState::NotInFullscreen;
    RefPtr page = m_page.get();
    if (!page)
        co_return;

    ALWAYS_LOG(LOGIDENTIFIER);
    page->fullscreenClient().didExitFullscreen(page.get());

    co_await AwaitableFromCompletionHandler<void> { [this, protectedThis = Ref { *this }, frameID = std::exchange(m_fullScreenFrameID, { })] (auto completionHandler) {
        // BeganExitFullScreen can arrive without a preceding BeganEnterFullScreen.
        if (!frameID)
            return completionHandler();
        exitFullScreenInOtherProcesses(*frameID, WTF::move(completionHandler));
    } };

    if (page->isControlledByAutomation()) {
        if (RefPtr automationSession = page->configuration().processPool().automationSession())
            automationSession->didExitFullScreenForPage(*page);
    }
    callCloseCompletionHandlers();
}

void WebFullScreenManagerProxy::exitFullScreenInOtherProcesses(FrameIdentifier frameID, CompletionHandler<void()>&& completionHandler)
{
    Ref aggregator = CallbackAggregator::create(WTF::move(completionHandler));

    RefPtr webFrame = WebFrameProxy::webFrame(frameID);
    if (!webFrame)
        return;
    RefPtr page = m_page.get();
    if (!page)
        return;

    // Traverse from the frame's parent to the main frame and tell each unique process start unfullscreening.
    HashSet<ProcessIdentifier> processes { webFrame->process().coreProcessIdentifier() };
    for (RefPtr ancestor = webFrame->parentFrame(); ancestor; ancestor = ancestor->parentFrame()) {
        auto addResult = processes.add(ancestor->process().coreProcessIdentifier());
        if (addResult.isNewEntry) {
            Ref process = ancestor->process();
            process->sendWithAsyncReply(Messages::WebFullScreenManager::ExitFullScreenInMainFrame(), [aggregator] { }, page->webPageIDInProcess(process));
        }
    }
}

bool WebFullScreenManagerProxy::lockFullscreenOrientation(WebCore::ScreenOrientationType orientation)
{
    if (CheckedPtr client = m_client)
        return client->lockFullscreenOrientation(orientation);
    return false;
}

void WebFullScreenManagerProxy::unlockFullscreenOrientation()
{
    if (CheckedPtr client = m_client)
        client->unlockFullscreenOrientation();
}

#if !RELEASE_LOG_DISABLED
WTFLogChannel& WebFullScreenManagerProxy::logChannel() const
{
    return WebKit2LogFullscreen;
}
#endif

WebCore::IntRect WebFullScreenManagerProxyClient::convertMainFrameCoordinatesInFullscreenPlaceholderViewToScreen(WebPageProxy& page, WebCore::IntRect rect) const
{
    return page.syncRootViewToScreen(rect);
}

} // namespace WebKit

#endif // ENABLE(FULLSCREEN_API)
