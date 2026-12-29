/*
 * Copyright (C) 2016-2025 Apple Inc. All rights reserved.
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
#include "WebAutomationSession.h"

#include "APIArray.h"
#include "APIAutomationSessionClient.h"
#include "APIFrameInfo.h"
#include "APIHTTPCookieStore.h"
#include "APINavigation.h"
#include "APIOpenPanelParameters.h"
#include "APIString.h"
#include "AutomationProtocolObjects.h"
#include "CoordinateSystem.h"
#include "DownloadProxy.h"
#include "ImageOptions.h"
#include "InspectorPassthroughChannel.h"
#include "Logging.h"
#include "NetworkProcessMessages.h"
#include "NetworkProcessProxy.h"
#include "PageLoadState.h"
#include "SameDocumentNavigationType.h"
#include "SandboxExtension.h"
#include "WebAutomationSessionMacros.h"
#include "WebAutomationSessionMessages.h"
#include "WebAutomationSessionProxyMessages.h"
#include "WebBackForwardList.h"
#include "WebDriverBidiFrontendDispatchers.h"
#include "WebFrameProxy.h"
#include "WebFullScreenManagerProxy.h"
#include "WebInspectorUIProxy.h"
#include "WebNavigationState.h"
#include "WebOpenPanelResultListenerProxy.h"
#include "WebPageInspectorController.h"
#include "WebPageMessages.h"
#include "WebPageProxy.h"
#include "WebPreferences.h"
#include "WebProcessPool.h"
#include "WebProcessProxy.h"
#include "WebsiteDataStore.h"
#include <JavaScriptCore/ConsoleTypes.h>
#include <JavaScriptCore/InspectorBackendDispatcher.h>
#include <JavaScriptCore/InspectorFrontendRouter.h>
#include <JavaScriptCore/MathCommon.h>
#include <WebCore/FrameLoaderTypes.h>
#include <WebCore/ImageUtilities.h>
#include <WebCore/InspectorResourceUtilities.h>
#include <WebCore/MIMETypeRegistry.h>
#include <WebCore/NativeImage.h>
#include <WebCore/NetworkInterception.h>
#include <WebCore/NetworkLoadMetrics.h>
#include <WebCore/PointerEventTypeNames.h>
#include <WebCore/ResourceError.h>
#include <WebCore/ResourceResponse.h>
#include <WebCore/ShareableBitmap.h>
#include <algorithm>
#include <cmath>
#include <wtf/Borrow.h>
#include <wtf/Box.h>
#include <wtf/CallbackAggregator.h>
#include <wtf/FileSystem.h>
#include <wtf/HashMap.h>
#include <wtf/MainThread.h>
#include <wtf/URL.h>
#include <wtf/UUID.h>
#include <wtf/text/Base64.h>
#include <wtf/text/MakeString.h>

#if ENABLE(WEBDRIVER_KEYBOARD_GRAPHEME_CLUSTERS)
#include <wtf/text/TextBreakIterator.h>
#endif

#if ENABLE(WEB_AUTHN) && PLATFORM(COCOA)
#include "VirtualAuthenticatorManager.h"
#include <WebCore/AuthenticatorTransport.h>
#endif

#if ENABLE(WEBDRIVER_BIDI)
#include "BidiBrowserAgent.h"
#include "BidiEmulationAgent.h"
#include "BidiEventNames.h"
#include "BidiInputAgent.h"
#include "BidiNetworkAgent.h"
#include "BidiScriptAgent.h"
#include "IdentifierTypes.h"
#include "WebDriverBidiProcessor.h"
#endif

#if ENABLE(WK_WEB_EXTENSIONS_IN_WEBDRIVER)
#include "WebExtensionContext.h"
#endif

// FIXME: https://bugs.webkit.org/show_bug.cgi?id=306415
#include "WebKit-Swift.h"

namespace WebKit {

using namespace Inspector;
using namespace WebCore;

String AutomationCommandError::toProtocolString()
{
    String protocolErrorName = Inspector::Protocol::AutomationHelpers::getEnumConstantValue(type);
    if (!message)
        return protocolErrorName;
    return makeString(protocolErrorName, errorNameAndDetailsSeparator, *message);
}
    
// §8. Sessions
// https://www.w3.org/TR/webdriver/#dfn-session-page-load-timeout
static const Seconds defaultPageLoadTimeout = 300_s;

// JSON can't represent an infinite timeout, so WebDriver sends the maximum safe integer for a null page load timeout.
static Seconds pageLoadTimeoutFromProtocol(std::optional<double> optionalPageLoadTimeout)
{
    if (!optionalPageLoadTimeout)
        return defaultPageLoadTimeout;
    if (*optionalPageLoadTimeout >= JSC::maxSafeInteger())
        return Seconds::infinity();
    return Seconds::fromMilliseconds(*optionalPageLoadTimeout);
}

// How long Close Window waits for the client to close the page before completing anyway.
static constexpr Seconds closeBrowsingContextTimeout = 5_s;
// How long switching to a page waits for its web processes to get its new activity state before completing anyway.
static constexpr Seconds switchToBrowsingContextTimeout = 2_s;
// https://www.w3.org/TR/webdriver/#dfn-page-loading-strategy
static const Inspector::Protocol::Automation::PageLoadStrategy defaultPageLoadStrategy = Inspector::Protocol::Automation::PageLoadStrategy::Normal;

#if ENABLE(REMOTE_INSPECTOR)
auto WebAutomationSession::Debuggable::create(WebAutomationSession& session) -> Ref<Debuggable>
{
    return adoptRef(*new Debuggable(session));
}

WebAutomationSession::Debuggable::Debuggable(WebAutomationSession& session)
    : m_session(&session)
{
}

void WebAutomationSession::Debuggable::sessionDestroyed()
{
    m_session = nullptr;
}

RefPtr<StringImpl> WebAutomationSession::Debuggable::name() const
{
    String name;
    callOnMainRunLoopAndWait([this, protectedThis = Ref { *this }, &name] {
        if (RefPtr session = m_session.get())
            name = session->name();
    });
    return name.releaseImpl();
}

void WebAutomationSession::Debuggable::dispatchMessageFromRemote(RefPtr<StringImpl>&& message)
{
    callOnMainRunLoopAndWait([this, protectedThis = Ref { *this }, message = WTF::move(message)] mutable {
        if (RefPtr session = m_session.get())
            session->dispatchMessageFromRemote(WTF::move(message));
    });
}

void WebAutomationSession::Debuggable::connect(Inspector::FrontendChannel& channel, bool isAutomaticConnection, bool immediatelyPause)
{
    callOnMainRunLoopAndWait([this, protectedThis = Ref { *this }, &channel, isAutomaticConnection, immediatelyPause] {
        if (RefPtr session = m_session.get())
            session->connect(channel, isAutomaticConnection, immediatelyPause);
    });
}

void WebAutomationSession::Debuggable::disconnect(Inspector::FrontendChannel& channel)
{
    callOnMainRunLoopAndWait([this, protectedThis = Ref { *this }, &channel] {
        if (RefPtr session = m_session.get())
            session->disconnect(channel);
    });
}
#endif // ENABLE(REMOTE_INSPECTOR)

WebAutomationSession::WebAutomationSession(bool siteIsolationEnabled)
    : m_client(makeUnique<API::AutomationSessionClient>())
    , m_siteIsolationEnabled(siteIsolationEnabled)
    , m_frontendRouter(FrontendRouter::create())
    , m_backendDispatcher(BackendDispatcher::create(m_frontendRouter.copyRef()))
    , m_domainDispatcher(AutomationBackendDispatcher::create(m_backendDispatcher, this))
    , m_domainNotifier(makeUniqueRef<AutomationFrontendDispatcher>(m_frontendRouter))
#if ENABLE(WEBDRIVER_BIDI)
    , m_bidiProcessor(makeUniqueRef<WebDriverBidiProcessor>(*this))
#endif
    , m_loadTimer(RunLoop::mainSingleton(), "WebAutomationSession::LoadTimer"_s, this, &WebAutomationSession::loadTimerFired)
#if ENABLE(REMOTE_INSPECTOR)
    , m_debuggable(Debuggable::create(*this))
#endif
{
#if ENABLE(WEBDRIVER_MOUSE_INTERACTIONS)
    m_mouseButtonsCurrentlyDown.reserveInitialCapacity(5);
#endif
}

WebAutomationSession::~WebAutomationSession()
{
#if ENABLE(REMOTE_INSPECTOR)
    disconnectAllInspectorPassthroughChannels();
#endif
    ASSERT(!m_client);
    ASSERT(!m_processPool);
#if ENABLE(REMOTE_INSPECTOR)
    m_debuggable->sessionDestroyed();
#endif
}

void WebAutomationSession::setClient(std::unique_ptr<API::AutomationSessionClient>&& client)
{
    m_client = WTF::move(client);
}

void WebAutomationSession::setProcessPool(WebKit::WebProcessPool* processPool)
{
    if (RefPtr pool = m_processPool) {
#if ENABLE(WEBDRIVER_BIDI)
        // The session is ending. Pages can stay open, e.g. for debugging, and the spec resets some state for them.
        m_bidiProcessor->sessionWillEnd();
#endif
        pool->removeMessageReceiver(Messages::WebAutomationSession::messageReceiverName());
    }

    m_processPool = processPool;

    if (RefPtr pool = m_processPool.get())
        pool->addMessageReceiver(Messages::WebAutomationSession::messageReceiverName(), *this);
}

WebProcessPool* WebAutomationSession::processPool() const
{
    return m_processPool.get();
}

// NOTE: this class could be split at some point to support local and remote automation sessions.
// For now, it only works with a remote automation driver over a RemoteInspector connection.

#if ENABLE(REMOTE_INSPECTOR)

void WebAutomationSession::dispatchMessageFromRemote(String&& message)
{
    m_backendDispatcher->dispatch(WTF::move(message));
}

void WebAutomationSession::connect(Inspector::FrontendChannel& channel, bool isAutomaticConnection, bool immediatelyPause)
{
    UNUSED_PARAM(isAutomaticConnection);
    UNUSED_PARAM(immediatelyPause);

    m_remoteChannel = &channel;
    m_frontendRouter->connectFrontend(channel);

    m_debuggable->setIsPaired(true);
}

void WebAutomationSession::disconnect(Inspector::FrontendChannel& channel)
{
    // Nothing to disconnect if the session already terminated, which clears m_remoteChannel.
    if (!m_remoteChannel)
        return;

    ASSERT(&channel == m_remoteChannel);
    terminate();
}

void WebAutomationSession::init()
{
    m_debuggable->init();
}

bool WebAutomationSession::isPaired() const
{
    return m_debuggable->isPaired();
}

bool WebAutomationSession::isPendingTermination() const
{
    return m_debuggable->isPendingTermination();
}

#endif // ENABLE(REMOTE_INSPECTOR)

#if ENABLE(REMOTE_INSPECTOR)
CommandResult<void> WebAutomationSession::sendInspectorMessage(const Inspector::Protocol::Automation::BrowsingContextHandle& browsingContextHandle, const String& message)
{
    assertIsMainRunLoop();

    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!m_client || !m_client->shouldEnableInspectorTesting(*this), NotImplemented);

    RefPtr page = webPageProxyForHandle(browsingContextHandle);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    // The WebPageInspectorController survives provisional page swaps
    // (didCommitProvisionalPage swaps the PageTarget, not the controller),
    // so connect-once-per-controller is stable across cross-site navigation.
    auto& inspectorController = page->inspectorController();
    auto pageID = page->identifier();

    InspectorPassthroughChannel* newChannel = nullptr;
    m_inspectorPassthroughChannels.ensure(pageID, [&] {
        auto channel = makeUnique<InspectorPassthroughChannel>(*this, browsingContextHandle);
        newChannel = channel.get();
        return channel;
    });
    if (newChannel)
        inspectorController.connectFrontend(*newChannel);

    inspectorController.dispatchMessageFromFrontend(message);
    return { };
}

void WebAutomationSession::sendInspectorMessageToClient(const String& browsingContextHandle, const String& message)
{
    m_domainNotifier->receiveInspectorMessage(browsingContextHandle, message);
}
#endif // ENABLE(REMOTE_INSPECTOR)

void WebAutomationSession::terminate()
{
    for (auto& identifier : copyToVector(m_pendingCloseBrowsingContextCallbacksPerPage.keys())) {
        for (auto& callback : m_pendingCloseBrowsingContextCallbacksPerPage.take(identifier))
            callback(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(InternalError)));
    }

    for (auto& identifier : copyToVector(m_pendingInspectorCallbacksPerPage.keys())) {
        auto callback = m_pendingInspectorCallbacksPerPage.take(identifier);
        callback(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(InternalError)));
    }

#if ENABLE(WEBDRIVER_KEYBOARD_INTERACTIONS)
    for (auto& identifier : copyToVector(m_pendingKeyboardEventsFlushedCallbacksPerPage.keys())) {
        auto callback = m_pendingKeyboardEventsFlushedCallbacksPerPage.take(identifier);
        callback(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(InternalError)));
    }
#endif // ENABLE(WEBDRIVER_KEYBOARD_INTERACTIONS)

#if ENABLE(WEBDRIVER_MOUSE_INTERACTIONS)
    for (auto& identifier : copyToVector(m_pendingMouseEventsFlushedCallbacksPerPage.keys())) {
        auto callback = m_pendingMouseEventsFlushedCallbacksPerPage.take(identifier);
        callback(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(InternalError)));
    }
#endif // ENABLE(WEBDRIVER_MOUSE_INTERACTIONS)

#if ENABLE(WEBDRIVER_WHEEL_INTERACTIONS)
    for (auto& identifier : copyToVector(m_pendingWheelEventsFlushedCallbacksPerPage.keys())) {
        auto callback = m_pendingWheelEventsFlushedCallbacksPerPage.take(identifier);
        callback(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(InternalError)));
    }
#endif // ENABLE(WEBDRIVER_WHEEL_INTERACTIONS)

    clearNetworkInterceptionForAllPages();

#if ENABLE(REMOTE_INSPECTOR)
    if (Inspector::FrontendChannel* channel = m_remoteChannel) {
        m_remoteChannel = nullptr;
        m_frontendRouter->disconnectFrontend(*channel);
    }

    m_debuggable->setIsPaired(false);

    disconnectAllInspectorPassthroughChannels();
#endif

    if (m_client)
        m_client->didDisconnectFromRemote(*this);
}

#if ENABLE(REMOTE_INSPECTOR)
void WebAutomationSession::disconnectInspectorPassthroughChannel(WebPageProxyIdentifier pageID)
{
    auto entry = m_inspectorPassthroughChannels.take(pageID);
    if (!entry)
        return;
    if (RefPtr page = WebProcessProxy::webPage(pageID))
        page->inspectorController().disconnectFrontend(*entry);
}

void WebAutomationSession::disconnectAllInspectorPassthroughChannels()
{
    auto channels = std::exchange(m_inspectorPassthroughChannels, { });
    for (auto& [pageID, channel] : borrow(channels)) {
        if (RefPtr page = WebProcessProxy::webPage(pageID))
            page->inspectorController().disconnectFrontend(*channel);
    }
}
#endif // ENABLE(REMOTE_INSPECTOR)

Vector<Ref<WebPageProxy>> WebAutomationSession::pagesControlledByAutomation() const
{
    Vector<Ref<WebPageProxy>> pages;
    RefPtr processPool = m_processPool;
    if (!processPool)
        return pages;

    for (Ref process : borrow(processPool->processes())) {
        for (Ref page : process->mainPages()) {
            if (page->isControlledByAutomation())
                pages.append(WTF::move(page));
        }
    }
    return pages;
}

RefPtr<WebPageProxy> WebAutomationSession::webPageProxyForHandle(const String& handle)
{
    auto pageID = m_handleWebPageMap.getOptional(handle);
    if (!pageID)
        return nullptr;
    return WebProcessProxy::webPage(*pageID);
}

String WebAutomationSession::handleForWebPageProxy(const WebPageProxy& webPageProxy)
{
    if (auto existingHandle = m_webPageHandleMap.getOptional(webPageProxy.identifier()))
        return *existingHandle;

    String handle = makeString("page-"_s, asASCIIUppercase(createVersion4UUIDString().get()));

    RELEASE_ASSERT(m_webPageHandleMap.add(webPageProxy.identifier(), handle).isNewEntry);
    RELEASE_ASSERT(m_handleWebPageMap.add(handle, webPageProxy.identifier()).isNewEntry);

    return handle;
}

void WebAutomationSession::didDestroyFrame(FrameIdentifier frameID)
{
    auto handle = m_webFrameHandleMap.take(frameID);
    if (!handle.isEmpty()) {
#if ENABLE(WEBDRIVER_BIDI)
        m_bidiChannelNamesByContext.remove(handle);
#endif
        m_handleWebFrameMap.remove(handle);
    }

    for (auto& callback : m_pendingNormalNavigationInBrowsingContextCallbacksPerFrame.take(frameID))
        callback(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(FrameNotFound)));
    for (auto& callback : m_pendingEagerNavigationInBrowsingContextCallbacksPerFrame.take(frameID))
        callback(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(FrameNotFound)));

    schedulePageAndFramesLoadCheck();

    // The spec's navigable seen nodes map is weak between a navigable and its set, so
    // the set dies with the navigable. Note this runs after a process swap has already
    // moved the set onto the replacement frame's identifier, so it drops nothing that
    // is still reachable.
    m_knownNodeReferences.remove(frameID);
#if ENABLE(WEBDRIVER_BIDI)
    m_documentNavigationPerFrame.remove(frameID);
    // A main frame's command outlives the frame when a cross-site navigation replaces it.
    auto isForDestroyedFrame = [&](const BidiPendingNavigation& pending) {
        return !pending.pageID && pending.frameID == frameID;
    };
    completeBidiCommitWaits([&](auto& pending) {
        return isForDestroyedFrame(pending);
    }, makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(FrameNotFound)));
    m_bidiPendingNavigations.removeAllMatching([&](auto& pending) {
        return isForDestroyedFrame(pending.get());
    });
#endif
}

std::optional<FrameIdentifier> WebAutomationSession::webFrameIDForHandle(const String& handle, bool& frameNotFound)
{
    if (handle.isEmpty())
        return std::nullopt;

    auto frameID = m_handleWebFrameMap.getOptional(handle);
    if (!frameID) {
        frameNotFound = true;
        return std::nullopt;
    }

    // The child frames of a document in the back/forward cache keep their handles, so that they still have them when
    // the document is restored, but commands cannot reach them once they are out of the frame tree. A handle can also
    // outlive its frame until the next sweep, for example when a back/forward cache entry is discarded.
    RefPtr frame = WebFrameProxy::webFrame(*frameID);
    if (!frame || !isInFrameTreeOfItsPage(*frame)) {
        frameNotFound = true;
        return std::nullopt;
    }

    return frameID;
}

bool WebAutomationSession::isInFrameTreeOfItsPage(const WebFrameProxy& frame)
{
    RefPtr page = frame.page();
    if (!page)
        return false;

    RefPtr ancestor = &frame;
    while (RefPtr parent = ancestor->parentFrame())
        ancestor = WTF::move(parent);
    return ancestor == page->mainFrame();
}

String WebAutomationSession::handleForWebFrameID(std::optional<FrameIdentifier> frameID)
{
    if (!frameID)
        return emptyString();

    if (auto* frame = WebFrameProxy::webFrame(*frameID); frame && frame->isMainFrame())
        return emptyString();

    if (auto existingHandle = m_webFrameHandleMap.getOptional(*frameID))
        return *existingHandle;

    String handle = makeString("frame-"_s, asASCIIUppercase(createVersion4UUIDString().get()));

    RELEASE_ASSERT(m_webFrameHandleMap.add(*frameID, handle).isNewEntry);
    RELEASE_ASSERT(m_handleWebFrameMap.add(handle, *frameID).isNewEntry);

    return handle;
}

String WebAutomationSession::effectiveHandleForWebFrameProxy(const WebFrameProxy& webFrameProxy)
{
    if (webFrameProxy.isMainFrame()) {
        if (RefPtr page = webFrameProxy.page())
            return handleForWebPageProxy(*page);
    }

    return handleForWebFrameID(webFrameProxy.frameID());
}

// WebDriver allows running commands in a browsing context which has not done any loads yet, and
// which is therefore displaying the initial empty document. FrameLoader::init() creates that
// document with an empty URL, so PageLoadState::activeURL() is empty for it. WebDriver clients
// need to see "about:blank" instead, which is also what Document::urlForBindings() reports to
// script for the same state.
static const URL& activeOrInitialURL(WebPageProxy& page)
{
    auto& activeURL = page.pageLoadState().activeURL();
    return activeURL.isEmpty() ? aboutBlankURL() : activeURL;
}

#if ENABLE(WEBDRIVER_BIDI)
// A frame has no URL either until it commits its first load.
static const URL& currentOrInitialURL(const WebFrameProxy& frame)
{
    auto& url = frame.url();
    return url.isEmpty() ? aboutBlankURL() : url;
}
#endif

String WebAutomationSession::clientWindowHandleForPage(const WebPageProxy& page)
{
    return m_webPageClientWindowHandleMap.ensure(page.identifier(), [&] {
        auto handle = makeString("window-"_s, asASCIIUppercase(createVersion4UUIDString().get()));
        m_clientWindowHandleWebPageMap.add(handle, page.identifier());
        return handle;
    }).iterator->value;
}

RefPtr<WebPageProxy> WebAutomationSession::webPageProxyForClientWindowHandle(const String& handle)
{
    auto pageID = m_clientWindowHandleWebPageMap.getOptional(handle);
    if (!pageID)
        return nullptr;
    return WebProcessProxy::webPage(*pageID);
}

WebAutomationSession::ClientWindowState WebAutomationSession::clientWindowStateForPage(WebPageProxy& page)
{
#if ENABLE(FULLSCREEN_API)
    if (RefPtr fullScreenManager = page.fullScreenManager(); fullScreenManager && fullScreenManager->isFullScreen())
        return ClientWindowState::Fullscreen;
#endif
    if (auto platformState = platformClientWindowStateForPage(page))
        return platformState->state;
    return ClientWindowState::Normal;
}

bool WebAutomationSession::isClientWindowActiveForPage(WebPageProxy& page)
{
    if (auto platformState = platformClientWindowStateForPage(page))
        return platformState->isActive;
    return page.isViewVisible() && page.isViewFocused() && page.isViewWindowActive();
}

// FIXME: Read the state of the toplevel on WPE too; it is not intrinsically different from GTK.
#if !PLATFORM(MAC) && !PLATFORM(GTK)
std::optional<WebAutomationSession::PlatformClientWindowState> WebAutomationSession::platformClientWindowStateForPage(WebPageProxy&)
{
    return std::nullopt;
}
#endif

Ref<Inspector::Protocol::Automation::BrowsingContext> WebAutomationSession::buildBrowsingContextForPage(WebPageProxy& page, WebCore::FloatRect windowFrame)
{
    auto originObject = Inspector::Protocol::Automation::Point::create()
        .setX(windowFrame.x())
        .setY(windowFrame.y())
        .release();

    auto sizeObject = Inspector::Protocol::Automation::Size::create()
        .setWidth(windowFrame.width())
        .setHeight(windowFrame.height())
        .release();

    bool isActive = page.isViewVisible() && page.isViewFocused() && page.isViewWindowActive();
    String handle = handleForWebPageProxy(page);

    return Inspector::Protocol::Automation::BrowsingContext::create()
        .setHandle(handle)
        .setActive(isActive)
        .setUrl(activeOrInitialURL(page).string())
        .setWindowOrigin(WTF::move(originObject))
        .setWindowSize(WTF::move(sizeObject))
        .release();
}

std::expected<PageAndFrameHandle, AutomationCommandError> WebAutomationSession::extractBrowsingContextHandles(const String& handle)
{
    if (handle.isEmpty())
        return makeUnexpected(AUTOMATION_COMMAND_ERROR_WITH_NAME_AND_MESSAGE(InvalidParameter, "Browsing context handles cannot be empty"_s));

    if (m_handleWebPageMap.contains(handle))
        return { { handle, emptyString() } };

    bool notFound = false;
    auto frameID = webFrameIDForHandle(handle, notFound);
    if (!notFound && frameID) {
        if (RefPtr frame = WebFrameProxy::webFrame(frameID)) {
            // Main frames are expected to be handled by "page-" handles
            ASSERT(!frame->isMainFrame());
            if (RefPtr page = frame->page()) {
                auto topLevelHandle = handleForWebPageProxy(*page);
                if (!topLevelHandle.isEmpty())
                    return { { topLevelHandle, handle } };
            }
        }
    }

    // WebDriver-BiDi's "get a navigable" algorithm uses just FrameNotFound for both top level and child contexts
    // https://w3c.github.io/webdriver-bidi/#get-a-navigable
    return makeUnexpected(AUTOMATION_COMMAND_ERROR_WITH_NAME(FrameNotFound));
}

#if ENABLE(WEBDRIVER_BIDI)
std::expected<Vector<Ref<WebPageProxy>>, AutomationCommandError> WebAutomationSession::pagesForTopLevelBrowsingContexts(const JSON::Array& contexts)
{
    // https://w3c.github.io/webdriver-bidi/#get-valid-top-level-traversables-by-ids
    if (!contexts.length())
        return makeUnexpected(AUTOMATION_COMMAND_ERROR_WITH_NAME_AND_MESSAGE(InvalidParameter, "The parameter 'contexts' cannot be empty."_s));

    Vector<Ref<WebPageProxy>> pages;
    for (const auto& contextValue : contexts) {
        String context = contextValue->asString();
        if (context.isNull())
            return makeUnexpected(AUTOMATION_COMMAND_ERROR_WITH_NAME_AND_MESSAGE(InvalidParameter, "The parameter 'contexts' must contain strings."_s));

        auto handles = extractBrowsingContextHandles(context);
        if (!handles)
            return makeUnexpected(handles.error());
        auto& [pageHandle, frameHandle] = handles.value();
        if (!frameHandle.isEmpty())
            return makeUnexpected(AUTOMATION_COMMAND_ERROR_WITH_NAME_AND_MESSAGE(InvalidParameter, "The parameter 'contexts' must contain top-level browsing contexts."_s));

        RefPtr page = webPageProxyForHandle(pageHandle);
        if (!page)
            return makeUnexpected(AUTOMATION_COMMAND_ERROR_WITH_NAME(FrameNotFound));
        pages.append(page.releaseNonNull());
    }
    return pages;
}

bool WebAutomationSession::isValidUserContext(const String& userContextID) const
{
    return m_bidiProcessor->browserAgent().isValidUserContext(userContextID);
}

std::expected<String, AutomationCommandError> WebAutomationSession::nodeHandleForSharedReference(const JSON::Object& sharedReference) const
{
    // https://w3c.github.io/webdriver-bidi/#type-script-SharedReference
    RefPtr sharedId = sharedReference.getValue("sharedId"_s);
    if (!sharedId || sharedId->type() != JSON::Value::Type::String)
        return makeUnexpected(AUTOMATION_COMMAND_ERROR_WITH_NAME_AND_MESSAGE(InvalidParameter, "The 'sharedId' parameter must be a string"_s));

    RefPtr handle = sharedReference.getValue("handle"_s);
    if (handle && handle->type() != JSON::Value::Type::String)
        return makeUnexpected(AUTOMATION_COMMAND_ERROR_WITH_NAME_AND_MESSAGE(InvalidParameter, "The 'handle' parameter must be a string"_s));

    return sharedId->asString();
}
#endif

// Platform-independent Commands.

void WebAutomationSession::getNextContext(Vector<Ref<WebPageProxy>>&& pages, Ref<JSON::ArrayOf<Inspector::Protocol::Automation::BrowsingContext>> contexts, CommandCallback<Ref<JSON::ArrayOf<Inspector::Protocol::Automation::BrowsingContext>>>&& callback)
{
    if (pages.isEmpty()) {
        callback(WTF::move(contexts));
        return;
    }
    auto page = pages.takeLast();
    Ref webPageProxy = page.get();
    webPageProxy->getWindowFrameWithCallback([this, protectedThis = Ref { *this }, callback = WTF::move(callback), pages = WTF::move(pages), contexts = WTF::move(contexts), page = WTF::move(page)](WebCore::FloatRect windowFrame) mutable {
        contexts->addItem(protectedThis->buildBrowsingContextForPage(page.get(), windowFrame));
        getNextContext(WTF::move(pages), WTF::move(contexts), WTF::move(callback));
    });
}

void WebAutomationSession::getBrowsingContexts(CommandCallback<Ref<JSON::ArrayOf<Inspector::Protocol::Automation::BrowsingContext>>>&& callback)
{
    getNextContext(pagesControlledByAutomation(), JSON::ArrayOf<Inspector::Protocol::Automation::BrowsingContext>::create(), WTF::move(callback));
}

void WebAutomationSession::getBrowsingContext(const Inspector::Protocol::Automation::BrowsingContextHandle& handle, CommandCallback<Ref<Inspector::Protocol::Automation::BrowsingContext>>&& callback)
{
    auto page = webPageProxyForHandle(handle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    page->getWindowFrameWithCallback([protectedThis = Ref { *this }, page = protect(*page), callback = WTF::move(callback)](WebCore::FloatRect windowFrame) mutable {
        callback(protectedThis->buildBrowsingContextForPage(page.get(), windowFrame));
    });
}

NODELETE static Inspector::Protocol::Automation::BrowsingContextPresentation toProtocol(API::AutomationSessionClient::BrowsingContextPresentation value)
{
    switch (value) {
    case API::AutomationSessionClient::BrowsingContextPresentation::Tab:
        return Inspector::Protocol::Automation::BrowsingContextPresentation::Tab;
    case API::AutomationSessionClient::BrowsingContextPresentation::Window:
        return Inspector::Protocol::Automation::BrowsingContextPresentation::Window;
    }

    RELEASE_ASSERT_NOT_REACHED();
}

void WebAutomationSession::createBrowsingContext(std::optional<Inspector::Protocol::Automation::BrowsingContextPresentation>&& presentationHint, CommandCallbackOf<String, Inspector::Protocol::Automation::BrowsingContextPresentation>&& callback)
{
    ASSERT(m_client);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!m_client, InternalError, "The remote session could not request a new browsing context."_s);

    uint16_t options = 0;

    if (presentationHint == Inspector::Protocol::Automation::BrowsingContextPresentation::Tab)
        options |= API::AutomationSessionBrowsingContextOptionsPreferNewTab;

    m_client->requestNewPageWithOptions(*this, static_cast<API::AutomationSessionBrowsingContextOptions>(options), [protectedThis = Ref { *this }, callback = WTF::move(callback)](WebPageProxy* page) mutable {
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!page, InternalError, "The remote session failed to create a new browsing context."_s);

        RefPtr protectedPage = page;

        if (protectedThis->siteIsolationEnabled()) {
            Ref preferences = protectedPage->preferences();
            preferences->setSiteIsolationEnabled(true);
        }

        // WebDriver allows running commands in a browsing context which has not done any loads yet. Force WebProcess to be created so it can receive messages.
        protectedPage->launchInitialProcessIfNecessary();

#if ENABLE(WEBDRIVER_BIDI)
        Ref process = protectedPage->legacyMainFrameProcess();
        process->send(Messages::WebAutomationSessionProxy::EnsureRealmForInitialEmptyDocument(protectedPage->webPageIDInMainFrameProcess()), 0);
        protectedThis->contextCreatedForPage(*protectedPage);
#endif
        callback({ { protectedThis->handleForWebPageProxy(*protectedPage), toProtocol(protectedThis->m_client->currentPresentationOfPage(protectedThis.get(), *protectedPage)) } });
    });
}

static RefPtr<WebInspectorUIProxy> inspectorForFrontendPage(WebProcessPool* processPool, WebPageProxy& frontendPage)
{
    if (!processPool)
        return nullptr;
    for (Ref process : borrow(processPool->processes()).get()) {
        for (Ref page : process->mainPages()) {
            RefPtr inspector = page->inspector();
            if (inspector && inspector->inspectorPage() == &frontendPage)
                return inspector;
        }
    }
    return nullptr;
}

// The session lists and drives only the pages in its own process pool, so it cannot drive a self-testing
// frontend that the client put in another one.
static bool selfTestingFrontendIsOutsideProcessPool(const WebPageProxy& inspectedPage, const WeakPtr<WebProcessPool>& processPool)
{
    RefPtr inspector = inspectedPage.inspector();
    if (!inspector || !inspector->isSelfTesting())
        return false;
    RefPtr inspectorPage = inspector->inspectorPage();
    return inspectorPage && protect(inspectorPage->legacyMainFrameProcess())->processPoolIfExists() != processPool.get();
}

void WebAutomationSession::closeBrowsingContext(const Inspector::Protocol::Automation::BrowsingContextHandle& handle, CommandCallback<void>&& callback)
{
    auto page = webPageProxyForHandle(handle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    // The client closes the page, and some clients do that later than the next run loop iteration
    // (GTK MiniBrowser destroys the view's window, which GTK disposes of later). The reply to the
    // WebDriver Close Window command lists the remaining windows, so the command completes from
    // willClosePage(), once the page has really gone.
    // A close that is already pending for the page (BiDi can send two, and a Classic and a BiDi close can overlap)
    // gets the same reply; the client is not asked again, since it may be partway through closing the page.
    auto pageID = page->identifier();
    auto addResult = m_pendingCloseBrowsingContextCallbacksPerPage.add(pageID, Vector<Inspector::CommandCallback<void>> { });
    addResult.iterator->value.append(WTF::move(callback));
    if (!addResult.isNewEntry)
        return;

    // A Web Inspector frontend page has no UI client that closes it on request, so close its
    // inspector instead. The frontend's web view outlives the inspector for a while, so also
    // close its page now; otherwise the context stays listed and gets closed again and again.
    RefPtr processPool = m_processPool;
    if (RefPtr inspector = inspectorForFrontendPage(processPool.get(), *page)) {
        // A request to inspect the inspected page waits for this frontend to load, which it now never will.
        if (RefPtr inspectedPage = inspector->inspectedPage()) {
            if (auto pendingCallback = m_pendingInspectorCallbacksPerPage.take(inspectedPage->identifier()))
                pendingCallback(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(WindowNotFound)));
        }
        inspector->close();
        page->close();
    } else
        page->askClientToClose();

    // A client that closes the page synchronously (e.g. MiniBrowser on Mac) has already completed the command.
    if (!m_pendingCloseBrowsingContextCallbacksPerPage.contains(pageID))
        return;

    // Closing is a request to the client, which may hide the view instead or do nothing at all. A command that is
    // still pending after a bounded wait completes as it did before, rather than hanging the session.
    RunLoop::mainSingleton().dispatchAfter(closeBrowsingContextTimeout, [weakThis = WeakPtr { *this }, pageID] {
        RefPtr protectedThis = weakThis;
        if (!protectedThis)
            return;
        auto callbacks = protectedThis->m_pendingCloseBrowsingContextCallbacksPerPage.take(pageID);
        if (callbacks.isEmpty())
            return;
        RELEASE_LOG(Automation, "[s:%s] closeBrowsingContext completed after %.0f s although the client did not close page %" PRIu64, protectedThis->sessionIdentifier(), closeBrowsingContextTimeout.seconds(), pageID.toUInt64());
        for (auto& callback : borrow(callbacks))
            callback({ });
    });
}

CommandResult<void> WebAutomationSession::deleteSession()
{
#if ENABLE(REMOTE_INSPECTOR)
    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!isPaired(), InternalError);
#endif

    terminate();
    return { };
}

void WebAutomationSession::resolveBrowsingContext(const Inspector::Protocol::Automation::BrowsingContextHandle& browsingContextHandle, const Inspector::Protocol::Automation::FrameHandle& frameHandle, CommandCallback<void>&& callback)
{
    auto page = webPageProxyForHandle(browsingContextHandle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    bool frameNotFound = false;
    auto frameID = webFrameIDForHandle(frameHandle, frameNotFound);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(frameNotFound, FrameNotFound);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(frameID && !WebFrameProxy::webFrame(frameID.value()), FrameNotFound);

    callback({ });
}

void WebAutomationSession::switchToBrowsingContext(const Inspector::Protocol::Automation::BrowsingContextHandle& browsingContextHandle, const Inspector::Protocol::Automation::FrameHandle& frameHandle, CommandCallback<void>&& callback)
{
    auto page = webPageProxyForHandle(browsingContextHandle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    bool frameNotFound = false;
    auto frameID = webFrameIDForHandle(frameHandle, frameNotFound);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(frameNotFound, WindowNotFound);

    m_client->requestSwitchToPage(*this, *page, [this, protectedThis = Ref { *this }, frameID, page = protect(*page), callback = WTF::move(callback)]() mutable {
        page->setFocus(true);

        if (!frameID) {
            completeSwitchToPage(page, WTF::move(callback));
            return;
        }

        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!WebFrameProxy::webFrame(frameID.value()), WindowNotFound);

        if (m_client->isShowingJavaScriptDialogOnPage(*this, page)) {
            callback({ });
            return;
        }

        page->sendWithAsyncReplyToProcessContainingFrameWithoutDestinationIdentifier(frameID, Messages::WebAutomationSessionProxy::FocusFrame(page->webPageIDInProcessForFrame(frameID), frameID.value()), WTF::CompletionHandler<void(Inspector::CommandResult<void>&&)> { [callback = WTF::move(callback)] (auto result) mutable {
            callback(WTF::move(result));
        } });
    });
}

static bool isWindowComingToFront(const WebPageProxy& page)
{
#if PLATFORM(MAC)
    // AppKit reports a window that has come to the front as no longer occluded some time after it becomes key,
    // and the page is hidden until then.
    return page.isViewWindowActive() && !page.isViewVisible();
#else
    UNUSED_PARAM(page);
    return false;
#endif
}

static void completeSwitchAfterActivityStateUpdate(WebPageProxyIdentifier pageID, bool waitsForWindowToComeToFront, Box<CommandCallback<void>> callback)
{
    RefPtr page = WebProcessProxy::webPage(pageID);
    if (!page || !page->hasRunningProcess()) {
        if (auto completion = std::exchange(*callback, nullptr))
            completion({ });
        return;
    }

    // This also runs when the page is destroyed, so it looks the page up again.
    page->installActivityStateChangeCompletionHandler([pageID, waitsForWindowToComeToFront, callback] {
        if (!*callback)
            return;
        if (RefPtr updatedPage = WebProcessProxy::webPage(pageID); waitsForWindowToComeToFront && updatedPage && isWindowComingToFront(*updatedPage)) {
            completeSwitchAfterActivityStateUpdate(pageID, waitsForWindowToComeToFront, callback);
            return;
        }
        std::exchange(*callback, nullptr)({ });
    });
}

void WebAutomationSession::completeSwitchToPage(WebPageProxy& page, CommandCallback<void>&& callback)
{
    if (page.isViewVisible())
        m_keyWindowStayedOccluded = false;

    // Don't wait when the web processes already know that the page is visible and focused, or can't take a new
    // activity state because the page shows a JavaScript dialog.
    if ((page.isViewVisible() && page.isViewFocused() && page.isViewWindowActive()) || m_client->isShowingJavaScriptDialogOnPage(*this, page)) {
        callback({ });
        return;
    }

    // Scripts that run after the switch should see the page visible and focused, but WebPageProxy tells the web
    // processes some time after the client has switched. The update or the timeout completes the command.
    auto sharedCallback = Box<CommandCallback<void>>::create(WTF::move(callback));
    // Once a key window stayed occluded until the timeout, don't wait for windows to come to the front until a page is
    // visible again, or every switch would wait out the timeout. That a window was already key and occluded before the
    // switch doesn't show this: embedders make a new window key when they create it, and AppKit makes the window behind
    // key when the front one closes, both before reporting it visible.
    completeSwitchAfterActivityStateUpdate(page.identifier(), !m_keyWindowStayedOccluded, sharedCallback);
    // There's an update to wait for even if the switch changed nothing.
    page.activityStateDidChange({ ActivityState::IsVisible, ActivityState::IsFocused, ActivityState::WindowIsActive });

    // A window stays occluded while the display is asleep, for example.
    RunLoop::mainSingleton().dispatchAfter(switchToBrowsingContextTimeout, [weakThis = WeakPtr { *this }, sessionIdentifier = sessionIdentifier(), pageID = page.identifier(), sharedCallback] {
        auto callback = std::exchange(*sharedCallback, nullptr);
        if (!callback)
            return;
        RELEASE_LOG(Automation, "[s:%s] switchToBrowsingContext completed after %.0f s, before the web processes of page %" PRIu64 " got its new activity state", sessionIdentifier, switchToBrowsingContextTimeout.seconds(), pageID.toUInt64());
        RefPtr protectedThis = weakThis;
        if (RefPtr updatedPage = WebProcessProxy::webPage(pageID); protectedThis && updatedPage && isWindowComingToFront(*updatedPage))
            protectedThis->m_keyWindowStayedOccluded = true;
        callback({ });
    });
}

void WebAutomationSession::setWindowFrameOfBrowsingContext(const Inspector::Protocol::Automation::BrowsingContextHandle& handle, RefPtr<JSON::Object>&& originMoveIn, RefPtr<JSON::Object>&& sizeMoveIn, CommandCallback<void>&& callback)
{
    const RefPtr origin = WTF::move(originMoveIn);
    const RefPtr size = WTF::move(sizeMoveIn);
    std::optional<double> x;
    std::optional<double> y;
    if (origin) {
        x = origin->getDouble("x"_s);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!x, MissingParameter, "The 'x' parameter was not found or invalid."_s);
        y = origin->getDouble("y"_s);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!y, MissingParameter, "The 'y' parameter was not found or invalid."_s);
    }

    std::optional<double> width;
    std::optional<double> height;
    if (size) {
        width = size->getDouble("width"_s);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!width, MissingParameter, "The 'width' parameter was not found or invalid."_s);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(width.value() < 0, InvalidParameter, "The 'width' parameter had an invalid value."_s);
        height = size->getDouble("height"_s);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!height, MissingParameter, "The 'height' parameter was not found or invalid."_s);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(height.value() < 0, InvalidParameter, "The 'height' parameter had an invalid value."_s);
    }

    auto page = webPageProxyForHandle(handle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    exitFullscreenWindowForPage(*page, [this, protectedThis = Ref { *this }, callback = WTF::move(callback), page = protect(page), width, height, x, y]() mutable {
        auto& webPage = *page;
        this->restoreWindowForPage(webPage, [callback = WTF::move(callback), page = protect(page), width, height, x, y]() mutable {
            auto& webPage = *page;
            webPage.getWindowFrameWithCallback([callback = WTF::move(callback), page = protect(page), width, height, x, y](WebCore::FloatRect originalFrame) mutable {
                WebCore::FloatRect newFrame = WebCore::FloatRect(WebCore::FloatPoint(x.value_or(originalFrame.location().x()), y.value_or(originalFrame.location().y())), WebCore::FloatSize(width.value_or(originalFrame.size().width()), height.value_or(originalFrame.size().height())));
                if (newFrame != originalFrame)
                    page->setWindowFrame(newFrame);

                callback({ });
            });
        });
    });
}

void WebAutomationSession::setPageZoomFactorOfBrowsingContext(const Inspector::Protocol::Automation::BrowsingContextHandle& handle, double zoomFactor, CommandCallback<void>&& callback)
{
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!std::isfinite(zoomFactor) || zoomFactor <= 0, InvalidParameter, "The 'zoomFactor' parameter must be a positive number."_s);

    auto page = webPageProxyForHandle(handle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    page->setPageZoomFactor(zoomFactor);
    callback({ });
}

void WebAutomationSession::waitForNavigationToComplete(const Inspector::Protocol::Automation::BrowsingContextHandle& browsingContextHandle, const Inspector::Protocol::Automation::FrameHandle& optionalFrameHandle, std::optional<Inspector::Protocol::Automation::PageLoadStrategy>&& optionalPageLoadStrategy, std::optional<double>&& optionalPageLoadTimeout, CommandCallback<void>&& callback)
{
    auto page = webPageProxyForHandle(browsingContextHandle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    auto pageLoadStrategy = optionalPageLoadStrategy.value_or(defaultPageLoadStrategy);
    auto pageLoadTimeout = pageLoadTimeoutFromProtocol(optionalPageLoadTimeout);

    // If page is loading and there's an active JavaScript dialog is probably because the
    // dialog was started in an onload handler, so in case of normal page load strategy the
    // load will not finish until the dialog is dismissed. Instead of waiting for the timeout,
    // we return without waiting since we know it will timeout for sure. We want to check
    // arguments first, though.
    bool shouldTimeoutDueToUnexpectedAlert = pageLoadStrategy == Inspector::Protocol::Automation::PageLoadStrategy::Normal
        && page->pageLoadState().isLoading() && m_client->isShowingJavaScriptDialogOnPage(*this, *page);

    if (!optionalFrameHandle.isEmpty()) {
        bool frameNotFound = false;
        auto frameID = webFrameIDForHandle(optionalFrameHandle, frameNotFound);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(frameNotFound, WindowNotFound);

        RefPtr frame = WebFrameProxy::webFrame(frameID.value());
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!frame, WindowNotFound);

        if (!shouldTimeoutDueToUnexpectedAlert) {
            waitForNavigationToCompleteOnFrame(*frame, pageLoadStrategy, pageLoadTimeout, WTF::move(callback));
            return;
        }
    } else {
        if (!shouldTimeoutDueToUnexpectedAlert) {
            waitForNavigationToCompleteOnPage(*page, pageLoadStrategy, pageLoadTimeout, WTF::move(callback));
            return;
        }
    }

    // §9 Navigation.
    // 7. If the previous step completed by the session page load timeout being reached and the browser does not
    // have an active user prompt, return error with error code timeout.
    // 8. Return success with data null.
    // https://w3c.github.io/webdriver/webdriver-spec.html#dfn-wait-for-navigation-to-complete
    callback({ });
}

template<typename T, typename CallbackType>
static void addPendingNavigationCallback(HashMap<T, Vector<CallbackType>>& map, const T& identifier, CallbackType&& callback)
{
    auto& vector = map.ensure(identifier, [] {
        return Vector<CallbackType> { };
    }).iterator->value;
    vector.append(WTF::move(callback));
}

void WebAutomationSession::waitForNavigationToCompleteOnPage(WebPageProxy& page, Inspector::Protocol::Automation::PageLoadStrategy loadStrategy, Seconds timeout, Inspector::CommandCallback<void>&& callback, RefPtr<API::Navigation>&& navigation, SameDocumentNavigation sameDocumentNavigation)
{
    Ref pageLoadState = page.pageLoadState();

    if (loadStrategy == Inspector::Protocol::Automation::PageLoadStrategy::None || (!pageLoadState->isLoading() && !pageLoadState->hasUncommittedLoad())) {
        callback({ });
        return;
    }

    startLoadTimer(timeout);
    switch (loadStrategy) {
    case Inspector::Protocol::Automation::PageLoadStrategy::Normal:
        addPendingNavigationCallback(m_pendingNormalNavigationInBrowsingContextCallbacksPerPage, page.identifier(), PendingPageNavigationCallback { WTF::move(navigation), sameDocumentNavigation == SameDocumentNavigation::Yes, false, WTF::move(callback) });
        break;
    case Inspector::Protocol::Automation::PageLoadStrategy::Eager:
        addPendingNavigationCallback(m_pendingEagerNavigationInBrowsingContextCallbacksPerPage, page.identifier(), PendingPageNavigationCallback { WTF::move(navigation), sameDocumentNavigation == SameDocumentNavigation::Yes, false, WTF::move(callback) });
        break;
    case Inspector::Protocol::Automation::PageLoadStrategy::None:
        ASSERT_NOT_REACHED();
    }
}

void WebAutomationSession::waitForNavigationToCompleteOnFrame(WebFrameProxy& frame, Inspector::Protocol::Automation::PageLoadStrategy loadStrategy, Seconds timeout, Inspector::CommandCallback<void>&& callback, LoadStarted loadStarted)
{
    bool isLoading = loadStarted == LoadStarted::Yes || frame.frameLoadState().state() != FrameLoadState::State::Finished;
    if (loadStrategy == Inspector::Protocol::Automation::PageLoadStrategy::None || !isLoading) {
        callback({ });
        return;
    }

    startLoadTimer(timeout);
    switch (loadStrategy) {
    case Inspector::Protocol::Automation::PageLoadStrategy::Normal:
        addPendingNavigationCallback(m_pendingNormalNavigationInBrowsingContextCallbacksPerFrame, frame.frameID(), WTF::move(callback));
        break;
    case Inspector::Protocol::Automation::PageLoadStrategy::Eager:
        addPendingNavigationCallback(m_pendingEagerNavigationInBrowsingContextCallbacksPerFrame, frame.frameID(), WTF::move(callback));
        break;
    case Inspector::Protocol::Automation::PageLoadStrategy::None:
        ASSERT_NOT_REACHED();
    }
}

void WebAutomationSession::respondToPendingPageNavigationCallbacksWithTimeout(HashMap<WebPageProxyIdentifier, Vector<PendingPageNavigationCallback>>& map)
{
    for (auto id : copyToVector(map.keys())) {
        RefPtr page = WebProcessProxy::webPage(id);
        bool shouldIgnoreTimeout = page && m_client->isShowingJavaScriptDialogOnPage(*this, *page);
        for (auto& pending : map.take(id)) {
            if (shouldIgnoreTimeout)
                pending.callback({ });
            else
                pending.callback(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(Timeout)));
        }
    }
}

static WebPageProxy* findPageForFrameID(const WebProcessPool& processPool, FrameIdentifier frameID)
{
    if (RefPtr frame = WebFrameProxy::webFrame(frameID))
        return frame->page();
    return nullptr;
}

void WebAutomationSession::respondToPendingFrameNavigationCallbacksWithTimeout(HashMap<FrameIdentifier, Vector<Inspector::CommandCallback<void>>>& map)
{
    Ref processPool = *m_processPool;
    for (auto id : copyToVector(map.keys())) {
        RefPtr page = findPageForFrameID(processPool, id);

        bool shouldIgnoreTimeout = page && m_client->isShowingJavaScriptDialogOnPage(*this, *page);
        for (auto& callback : map.take(id)) {
            if (shouldIgnoreTimeout)
                callback({ });
            else
                callback(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(Timeout)));
        }
    }
}

void WebAutomationSession::startLoadTimer(Seconds timeout)
{
    // The timer is shared by every pending wait, classic and BiDi, so the latest wait's timeout applies to all of them.
    // An infinite timeout (a null page load timeout) stops the timer, so no pending wait times out.
    // FIXME https://webkit.org/b/323980 Support separate timers, one for each callback
    if (timeout.isInfinity()) {
        m_loadTimer.stop();
        return;
    }
    m_loadTimer.startOneShot(timeout);
}

void WebAutomationSession::loadTimerFired()
{
    respondToPendingFrameNavigationCallbacksWithTimeout(m_pendingNormalNavigationInBrowsingContextCallbacksPerFrame);
    respondToPendingFrameNavigationCallbacksWithTimeout(m_pendingEagerNavigationInBrowsingContextCallbacksPerFrame);
    respondToPendingPageNavigationCallbacksWithTimeout(m_pendingNormalNavigationInBrowsingContextCallbacksPerPage);
    respondToPendingPageNavigationCallbacksWithTimeout(m_pendingEagerNavigationInBrowsingContextCallbacksPerPage);
    respondToPendingPageNavigationCallbacksWithTimeout(m_pendingPageAndFramesLoadCallbacksPerPage);
#if ENABLE(WEBDRIVER_BIDI)
    completeBidiCommitWaits([](auto&) {
        return true;
    }, makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(Timeout)));
#endif
}

void WebAutomationSession::maximizeWindowOfBrowsingContext(const Inspector::Protocol::Automation::BrowsingContextHandle& browsingContextHandle, CommandCallback<void>&& callback)
{
    auto page = webPageProxyForHandle(browsingContextHandle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    exitFullscreenWindowForPage(*page, [this, protectedThis = Ref { *this }, callback = WTF::move(callback), page = protect(page)]() mutable {
        auto& webPage = *page;
        restoreWindowForPage(webPage, [this, protectedThis, callback = WTF::move(callback), page = protect(page)]() mutable {
            maximizeWindowForPage(*page, [callback = WTF::move(callback)]() {
                callback({ });
            });
        });
    });
}

void WebAutomationSession::hideWindowOfBrowsingContext(const Inspector::Protocol::Automation::BrowsingContextHandle& browsingContextHandle, CommandCallback<void>&& callback)
{
    auto page = webPageProxyForHandle(browsingContextHandle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);
    
    exitFullscreenWindowForPage(*page, [protectedThis = Ref { *this }, callback = WTF::move(callback), page = protect(page)]() mutable {
        protectedThis->hideWindowForPage(*page, [callback = WTF::move(callback)]() mutable {
            callback({ });
        });
    });
}

void WebAutomationSession::exitFullscreenWindowForPage(WebPageProxy& page, WTF::CompletionHandler<void()>&& completionHandler)
{
#if ENABLE(FULLSCREEN_API)
    ASSERT(!m_windowStateTransitionCallback);
    RefPtr fullScreenManager = page.fullScreenManager();
    if (!fullScreenManager || !fullScreenManager->isFullScreen()) {
        completionHandler();
        return;
    }
    
    m_windowStateTransitionCallback = WTF::Function<void(WindowTransitionedToState)> { [this, protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler)](WindowTransitionedToState state) mutable {
        // If fullscreen exited and we didn't request that, just ignore it.
        if (state != WindowTransitionedToState::Unfullscreen)
            return;

        // Keep this callback in scope so completionHandler does not get destroyed before we call it.
        auto protectedCallback = WTF::move(m_windowStateTransitionCallback);
        completionHandler();
    } };
    
    fullScreenManager->requestExitFullScreen();
#else
    completionHandler();
#endif
}

void WebAutomationSession::restoreWindowForPage(WebPageProxy& page, WTF::CompletionHandler<void()>&& completionHandler)
{
    m_client->requestRestoreWindowOfPage(*this, page, WTF::move(completionHandler));
}

void WebAutomationSession::maximizeWindowForPage(WebPageProxy& page, WTF::CompletionHandler<void()>&& completionHandler)
{
    m_client->requestMaximizeWindowOfPage(*this, page, WTF::move(completionHandler));
}

void WebAutomationSession::hideWindowForPage(WebPageProxy& page, WTF::CompletionHandler<void()>&& completionHandler)
{
    m_client->requestHideWindowOfPage(*this, page, WTF::move(completionHandler));
}

#if ENABLE(WEBDRIVER_BIDI)
NODELETE static Inspector::Protocol::BidiBrowsingContext::UserPromptType toProtocolUserPromptType(API::AutomationSessionClient::JavaScriptDialogType dialogType)
{
    switch (dialogType) {
    case API::AutomationSessionClient::JavaScriptDialogType::Alert:
        return Inspector::Protocol::BidiBrowsingContext::UserPromptType::Alert;
    case API::AutomationSessionClient::JavaScriptDialogType::Confirm:
        return Inspector::Protocol::BidiBrowsingContext::UserPromptType::Confirm;
    case API::AutomationSessionClient::JavaScriptDialogType::Prompt:
        return Inspector::Protocol::BidiBrowsingContext::UserPromptType::Prompt;
    case API::AutomationSessionClient::JavaScriptDialogType::BeforeUnloadConfirm:
        return Inspector::Protocol::BidiBrowsingContext::UserPromptType::Beforeunload;
    }

    RELEASE_ASSERT_NOT_REACHED();
    return Inspector::Protocol::BidiBrowsingContext::UserPromptType::Alert;
}
#endif

void WebAutomationSession::willShowJavaScriptDialog(WebPageProxy& page, const String& message, std::optional<String>&& defaultText)
{
    // Wait until the next run loop iteration to give time for the client to show the dialog,
    // then check if the dialog is still present. If the page is loading, the dialog will block
    // the load in case of normal strategy, so we want to dispatch all pending navigation callbacks.
    // If the dialog was shown during a script execution, we want to finish the evaluateJavaScriptFunction
    // operation with an unexpected alert open error.
    RunLoop::mainSingleton().dispatch([this, protectedThis = Ref { *this }, page = protect(page), message, defaultText] {
        if (!page->hasRunningProcess() || !m_client || !m_client->isShowingJavaScriptDialogOnPage(*this, page))
            return;

#if ENABLE(WEBDRIVER_BIDI)
        std::optional<API::AutomationSessionClient::JavaScriptDialogType> apiDialogType = m_client->typeOfCurrentJavaScriptDialogOnPage(*this, page);
        auto userPromptType = toProtocolUserPromptType(apiDialogType.value_or(API::AutomationSessionClient::JavaScriptDialogType::Prompt));

        // FIXME: propagate the 'userPromptHandler' from session capabilities. <https://webkit.org/b/291666>
        auto userPromptHandlerType = Inspector::Protocol::BidiSession::UserPromptHandlerType::Accept;
        m_bidiProcessor->emitEventIfEnabled(BidiEventNames::BrowsingContext::UserPromptOpened, { handleForWebPageProxy(page) }, [&] {
            m_bidiProcessor->browsingContextDomainNotifier().userPromptOpened(handleForWebPageProxy(page), userPromptType, userPromptHandlerType, message, m_client->defaultTextOfCurrentJavaScriptDialogOnPage(*this, page).value_or(defaultText.value_or(emptyString())), bidiUserContextForPage(page));
        });
#endif

        if (page->pageLoadState().isLoading()) {
            m_loadTimer.stop();
            respondToPendingFrameNavigationCallbacksWithTimeout(m_pendingNormalNavigationInBrowsingContextCallbacksPerFrame);
            respondToPendingPageNavigationCallbacksWithTimeout(m_pendingNormalNavigationInBrowsingContextCallbacksPerPage);
        }
        // A prompt can keep a frame from finishing its load, as one keeps a page loading.
        respondToPendingPageAndFramesLoadCallbacksWithSuccess(page->identifier());

        if (!m_evaluateJavaScriptFunctionCallbacks.isEmpty()) {
            for (auto key : copyToVector(m_evaluateJavaScriptFunctionCallbacks.keys())) {
                auto callback = m_evaluateJavaScriptFunctionCallbacks.take(key);
                callback(String("null"_s));
            }
        }

#if ENABLE(WEBDRIVER_MOUSE_INTERACTIONS)
        if (!m_pendingMouseEventsFlushedCallbacksPerPage.isEmpty()) {
            for (auto key : copyToVector(m_pendingMouseEventsFlushedCallbacksPerPage.keys())) {
                auto callback = m_pendingMouseEventsFlushedCallbacksPerPage.take(key);
                callback({ });
            }
        }
#endif // ENABLE(WEBDRIVER_MOUSE_INTERACTIONS)

#if ENABLE(WEBDRIVER_KEYBOARD_INTERACTIONS)
        if (!m_pendingKeyboardEventsFlushedCallbacksPerPage.isEmpty()) {
            for (auto key : copyToVector(m_pendingKeyboardEventsFlushedCallbacksPerPage.keys())) {
                auto callback = m_pendingKeyboardEventsFlushedCallbacksPerPage.take(key);
                callback({ });
            }
        }
#endif // ENABLE(WEBDRIVER_KEYBOARD_INTERACTIONS)

#if ENABLE(WEBDRIVER_WHEEL_INTERACTIONS)
        if (!m_pendingWheelEventsFlushedCallbacksPerPage.isEmpty()) {
            for (auto key : copyToVector(m_pendingWheelEventsFlushedCallbacksPerPage.keys())) {
                auto callback = m_pendingWheelEventsFlushedCallbacksPerPage.take(key);
                callback({ });
            }
        }
#endif // ENABLE(WEBDRIVER_WHEEL_INTERACTIONS)
    });
}
    
void WebAutomationSession::didEnterFullScreenForPage(const WebPageProxy&)
{
    if (m_windowStateTransitionCallback)
        m_windowStateTransitionCallback(WindowTransitionedToState::Fullscreen);
}

void WebAutomationSession::didExitFullScreenForPage(const WebPageProxy&)
{
    if (m_windowStateTransitionCallback)
        m_windowStateTransitionCallback(WindowTransitionedToState::Unfullscreen);
}

void WebAutomationSession::navigateBrowsingContext(const Inspector::Protocol::Automation::BrowsingContextHandle& handle, const String& url, std::optional<Inspector::Protocol::Automation::PageLoadStrategy>&& optionalPageLoadStrategy, std::optional<double>&& optionalPageLoadTimeout, CommandCallback<void>&& callback)
{
    auto page = webPageProxyForHandle(handle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    auto pageLoadStrategy = optionalPageLoadStrategy.value_or(defaultPageLoadStrategy);
    auto pageLoadTimeout = pageLoadTimeoutFromProtocol(optionalPageLoadTimeout);

    // A fragment navigation stays in the current document, and WebCore reports it with that document's
    // navigation rather than the new one, so only navigations to another document are awaited. WebCore tells
    // the two apart by the committed document's URL, not by the URL of a load that is still in flight.
    URL targetURL { url.impl() };
    Ref pageLoadState = page->pageLoadState();
    bool isFragmentNavigation = targetURL.hasFragmentIdentifier() && equalIgnoringFragmentIdentifier(targetURL, pageLoadState->url());

    RefPtr navigation = page->loadRequest(WTF::move(targetURL));
#if ENABLE(WEBDRIVER_BIDI)
    if (navigation)
        m_navigationsStartedBySession.add(navigation->navigationID());
#endif
    if (isFragmentNavigation)
        navigation = nullptr;
    waitForNavigationToCompleteOnPage(*page, pageLoadStrategy, pageLoadTimeout, WTF::move(callback), WTF::move(navigation), isFragmentNavigation ? SameDocumentNavigation::Yes : SameDocumentNavigation::No);
}

// A traversal between entries of the same document (fragments, pushState) is reported with that document's
// navigation rather than the new one, like a fragment navigation, so it is awaited as one.
void WebAutomationSession::waitForHistoryTraversalToComplete(WebPageProxy& page, Inspector::Protocol::Automation::PageLoadStrategy loadStrategy, Seconds timeout, Inspector::CommandCallback<void>&& callback, RefPtr<API::Navigation>&& navigationMoveIn)
{
    RefPtr navigation = WTF::move(navigationMoveIn);
    RefPtr fromItem = navigation ? navigation->fromItem() : nullptr;
    RefPtr targetItem = navigation ? navigation->targetItem() : nullptr;
    bool isSameDocumentNavigation = fromItem && targetItem && fromItem->mainFrameState().documentSequenceNumber == targetItem->mainFrameState().documentSequenceNumber;
    if (isSameDocumentNavigation)
        navigation = nullptr;
    waitForNavigationToCompleteOnPage(page, loadStrategy, timeout, WTF::move(callback), WTF::move(navigation), isSameDocumentNavigation ? SameDocumentNavigation::Yes : SameDocumentNavigation::No);
}

static bool pageAndFramesHaveFinishedLoading(WebPageProxy& page)
{
    if (protect(page.pageLoadState())->isLoading())
        return false;
    RefPtr mainFrame = page.mainFrame();
    for (RefPtr frame = mainFrame; frame; frame = frame->traverseNext(mainFrame.get())) {
        if (frame->frameLoadState().state() != FrameLoadState::State::Finished)
            return false;
    }
    return true;
}

void WebAutomationSession::waitForPageAndFramesToFinishLoading(WebPageProxy& page, Inspector::Protocol::Automation::PageLoadStrategy loadStrategy, Seconds timeout, Inspector::CommandCallback<void>&& callback)
{
    // The eager strategy waits for the frames' load events too, since a frame's load state doesn't tell when its document
    // has loaded.
    if (loadStrategy == Inspector::Protocol::Automation::PageLoadStrategy::None) {
        callback({ });
        return;
    }

    startLoadTimer(timeout);
    addPendingNavigationCallback(m_pendingPageAndFramesLoadCallbacksPerPage, page.identifier(), PendingPageNavigationCallback { nullptr, false, false, WTF::move(callback) });
    schedulePageAndFramesLoadCheck();
}

void WebAutomationSession::schedulePageAndFramesLoadCheck()
{
    if (m_pendingPageAndFramesLoadCallbacksPerPage.isEmpty() || m_pageAndFramesLoadCheckIsScheduled)
        return;

    // WebPageProxy updates a frame's load state after it reports the end of the load, so check once it has.
    m_pageAndFramesLoadCheckIsScheduled = true;
    RunLoop::mainSingleton().dispatch([weakThis = WeakPtr { *this }] {
        RefPtr protectedThis = weakThis;
        if (!protectedThis)
            return;
        protectedThis->m_pageAndFramesLoadCheckIsScheduled = false;
        for (auto pageID : copyToVector(protectedThis->m_pendingPageAndFramesLoadCallbacksPerPage.keys())) {
            if (RefPtr page = WebProcessProxy::webPage(pageID); page && pageAndFramesHaveFinishedLoading(*page))
                protectedThis->respondToPendingPageAndFramesLoadCallbacksWithSuccess(pageID);
        }
    });
}

void WebAutomationSession::respondToPendingPageAndFramesLoadCallbacksWithSuccess(WebPageProxyIdentifier pageID)
{
    respondToPendingNavigationCallbacksWithSuccess(WTF::map(m_pendingPageAndFramesLoadCallbacksPerPage.take(pageID), [](auto&& pending) {
        return WTF::move(pending.callback);
    }));
}

void WebAutomationSession::traverseHistoryByDelta(WebPageProxy& page, int delta, Inspector::Protocol::Automation::PageLoadStrategy loadStrategy, Seconds timeout, Inspector::CommandCallback<void>&& callback)
{
    // When the main frame's entry stays, the traversal changes subframes only, and may load documents in them. Back
    // waits for the pageshow event of each document that it loads, which follows the document's load event
    // (https://w3c.github.io/webdriver/#back). Without a running web process, the traversal loads the whole page.
    RefPtr currentItem = page.backForwardListWrapper().currentItem();
    RefPtr targetItem = page.backForwardListWrapper().itemAtDeltaFromCurrentIndex(delta, AllowSkippingBackForwardItems::No);
    bool onlySubframesChange = currentItem && targetItem && page.hasRunningProcess() && currentItem->mainFrameState().itemSequenceNumber == targetItem->mainFrameState().itemSequenceNumber;

    // With Site Isolation, a page's history.go() traverses with this too, from SessionHistoryTraversalQueue, which this
    // bypasses, as the commands always did.
    RefPtr navigation = page.goToBackForwardItemAtIndexForTraversal(delta, [] { });
    if (onlySubframesChange) {
        waitForPageAndFramesToFinishLoading(page, loadStrategy, timeout, WTF::move(callback));
        return;
    }
    waitForHistoryTraversalToComplete(page, loadStrategy, timeout, WTF::move(callback), WTF::move(navigation));
}

void WebAutomationSession::goBackInBrowsingContext(const Inspector::Protocol::Automation::BrowsingContextHandle& handle, std::optional<Inspector::Protocol::Automation::PageLoadStrategy>&& optionalPageLoadStrategy, std::optional<double>&& optionalPageLoadTimeout, CommandCallback<void>&& callback)
{
    auto page = webPageProxyForHandle(handle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    auto pageLoadStrategy = optionalPageLoadStrategy.value_or(defaultPageLoadStrategy);
    auto pageLoadTimeout = pageLoadTimeoutFromProtocol(optionalPageLoadTimeout);

    traverseHistoryByDelta(*page, -1, pageLoadStrategy, pageLoadTimeout, WTF::move(callback));
}

void WebAutomationSession::goForwardInBrowsingContext(const Inspector::Protocol::Automation::BrowsingContextHandle& handle, std::optional<Inspector::Protocol::Automation::PageLoadStrategy>&& optionalPageLoadStrategy, std::optional<double>&& optionalPageLoadTimeout, CommandCallback<void>&& callback)
{
    auto page = webPageProxyForHandle(handle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    auto pageLoadStrategy = optionalPageLoadStrategy.value_or(defaultPageLoadStrategy);
    auto pageLoadTimeout = pageLoadTimeoutFromProtocol(optionalPageLoadTimeout);

    traverseHistoryByDelta(*page, 1, pageLoadStrategy, pageLoadTimeout, WTF::move(callback));
}

// The classic waits fail with WindowNotFound or FrameNotFound when the page or frame goes away before they end.
static bool isNavigableClosedError(const String& error)
{
    return error.startsWith(STRING_FOR_PREDEFINED_ERROR_NAME(WindowNotFound)) || error.startsWith(STRING_FOR_PREDEFINED_ERROR_NAME(FrameNotFound));
}

void WebAutomationSession::traverseHistoryInBrowsingContext(const Inspector::Protocol::Automation::BrowsingContextHandle& handle, int delta, CommandCallback<void>&& callback)
{
    // https://w3c.github.io/webdriver-bidi/#command-browsingContext-traverseHistory
    auto page = webPageProxyForHandle(handle);
    // https://w3c.github.io/webdriver-bidi/#get-a-navigable: a context that names no navigable is "no such frame".
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, FrameNotFound);

    if (!delta) {
        callback({ });
        return;
    }

    // Entries that script added without a user gesture count, as history.go() counts them, so there is no entry only when
    // the delta is out of range.
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page->backForwardListWrapper().itemAtDeltaFromCurrentIndex(delta, AllowSkippingBackForwardItems::No), NoSuchHistoryEntry);

    // The specification returns success as soon as the traversal has started; WebKit also waits for it to finish.
    // If the page or frame goes away during that wait, the traversal has still started, so the command succeeds.
    auto completion = [callback = WTF::move(callback)](Inspector::CommandResult<void>&& result) mutable {
        if (!result && isNavigableClosedError(result.error())) {
            callback({ });
            return;
        }
        callback(WTF::move(result));
    };
    traverseHistoryByDelta(*page, delta, defaultPageLoadStrategy, defaultPageLoadTimeout, WTF::move(completion));
}

void WebAutomationSession::reloadBrowsingContext(const Inspector::Protocol::Automation::BrowsingContextHandle& handle, std::optional<Inspector::Protocol::Automation::PageLoadStrategy>&& optionalPageLoadStrategy, std::optional<double>&& optionalPageLoadTimeout, CommandCallback<void>&& callback)
{
    auto page = webPageProxyForHandle(handle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    auto pageLoadStrategy = optionalPageLoadStrategy.value_or(defaultPageLoadStrategy);
    auto pageLoadTimeout = pageLoadTimeoutFromProtocol(optionalPageLoadTimeout);

    waitForNavigationToCompleteOnPage(*page, pageLoadStrategy, pageLoadTimeout, WTF::move(callback), page->reload({ }));
}

#if ENABLE(WEBDRIVER_BIDI)
static String navigationIDToProtocolString(std::optional<WebCore::NavigationIdentifier>);

bool WebAutomationSession::BidiPendingNavigation::matches(const WebFrameProxy& frame) const
{
    if (pageID) {
        RefPtr page = frame.page();
        return frame.isMainFrame() && page && page->identifier() == *pageID;
    }
    return frame.frameID() == frameID;
}

// A child frame has no API::Navigation, so a command learns its navigation's id from the first navigationStarted or
// fragmentNavigated WebCore reports for the frame. Navigations start in the order they were requested, so the id goes
// to the oldest command on the frame that does not have one yet.
void WebAutomationSession::recordNavigationIDForPendingBidiNavigation(const WebFrameProxy& frame, std::optional<WebCore::NavigationIdentifier> navigationID)
{
    for (Ref pending : borrow(m_bidiPendingNavigations)) {
        if (!pending->navigationID && pending->matches(frame)) {
            pending->navigationID = navigationID;
            return;
        }
    }
}

RefPtr<WebFrameProxy> WebAutomationSession::frameForBidiHandles(const Inspector::Protocol::Automation::BrowsingContextHandle& pageHandle, const Inspector::Protocol::Automation::FrameHandle& frameHandle)
{
    RefPtr page = webPageProxyForHandle(pageHandle);
    if (!page)
        return nullptr;

    if (frameHandle.isEmpty())
        return page->mainFrame();

    bool frameNotFound = false;
    if (auto frameID = webFrameIDForHandle(frameHandle, frameNotFound); frameID && !frameNotFound)
        return WebFrameProxy::webFrame(*frameID);
    return nullptr;
}

void WebAutomationSession::awaitNavigationForBidi(WebPageProxy& page, WebFrameProxy& frame, Ref<BidiPendingNavigation>&& pendingMoveIn, RefPtr<API::Navigation>&& awaitedNavigation, SameDocumentNavigation sameDocumentNavigation, const String& requestedURL, Inspector::Protocol::Automation::PageLoadStrategy pageLoadStrategy, Seconds pageLoadTimeout, Inspector::CommandCallbackOf<String, String>&& callback)
{
    const Ref pending = WTF::move(pendingMoveIn);
    // Each command keeps its own record, so that an earlier command still waiting on this frame reports its own
    // navigation's id and failure rather than those of the navigation that replaced it.
    m_bidiPendingNavigations.append(pending.copyRef());

    auto completion = [this, protectedThis = Ref { *this }, pending = pending.copyRef(), requestedURL, callback = WTF::move(callback)](Inspector::CommandResult<void>&& result) mutable {
        m_bidiPendingNavigations.removeFirstMatching([&](auto& entry) {
            return entry.ptr() == pending.ptr();
        });
        if (!result) {
            // https://w3c.github.io/webdriver-bidi/#await-a-navigation: a navigation that ends because its
            // navigable closed is an unknown error, not a missing context.
            auto& error = result.error();
            if (isNavigableClosedError(error))
                ASYNC_FAIL_WITH_PREDEFINED_ERROR(InternalError);
            callback(makeUnexpected(WTF::move(error)));
            return;
        }

        // The classic command treats a failed load as a completed navigation; the spec makes it an unknown error.
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(pending->failed, InternalError);

        callback({ { requestedURL, navigationIDToProtocolString(pending->navigationID) } });
    };

    // The classic strategy "none" returns at once, but for BiDi it is the wait condition "committed".
    if (pageLoadStrategy == Inspector::Protocol::Automation::PageLoadStrategy::None)
        waitForBidiNavigationToCommit(pending, pageLoadTimeout, WTF::move(completion));
    else if (frame.isMainFrame())
        waitForNavigationToCompleteOnPage(page, pageLoadStrategy, pageLoadTimeout, WTF::move(completion), WTF::move(awaitedNavigation), sameDocumentNavigation);
    else
        waitForNavigationToCompleteOnFrame(frame, pageLoadStrategy, pageLoadTimeout, WTF::move(completion), LoadStarted::Yes);
}

void WebAutomationSession::navigateBrowsingContextForBidi(const Inspector::Protocol::Automation::BrowsingContextHandle& pageHandle, const Inspector::Protocol::Automation::FrameHandle& frameHandle, const String& url, Inspector::Protocol::Automation::PageLoadStrategy pageLoadStrategy, Seconds pageLoadTimeout, Inspector::CommandCallbackOf<String, String>&& callback)
{
    RefPtr frame = frameForBidiHandles(pageHandle, frameHandle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!frame, FrameNotFound);
    RefPtr page = frame->page();
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, FrameNotFound);

    URL targetURL { url.impl() };

    // A main frame's command is tracked by page, because a cross-site navigation can swap the main frame for one
    // with another identifier in a new process, and its failure is reported for that frame.
    Ref pending = BidiPendingNavigation::create(frame->isMainFrame() ? std::optional { page->identifier() } : std::nullopt, frame->frameID());
    RefPtr<API::Navigation> awaitedNavigation;
    // A fragment navigation stays in the current document, and WebCore reports it with that document's navigation
    // rather than the new one, so only navigations to another document are awaited. WebCore tells the two apart by
    // the committed document's URL, not by the URL of a load that is still in flight. A navigation to the URL the
    // document is already at, fragment included, is a fragment navigation too. WebCore reloads the document for
    // such a load unless it is asked not to, which it decides once the load reaches the document. It is reported
    // as a pop, which completes the command (see sameDocumentNavigationOccurredForFrame()).
    URL committedURL = frame->url();
    if (frame->isMainFrame()) {
        Ref pageLoadState = page->pageLoadState();
        committedURL = URL { pageLoadState->url() };
    }
    bool isFragmentNavigation = targetURL.hasFragmentIdentifier() && equalIgnoringFragmentIdentifier(targetURL, committedURL);
    pending->isFragmentNavigation = isFragmentNavigation;
    if (frame->isMainFrame()) {
        if (RefPtr navigation = page->loadRequest(WTF::move(targetURL), WebCore::ShouldOpenExternalURLsPolicy::ShouldAllowExternalSchemesButNotAppLinks, WebCore::NavigationUpgradeToHTTPSBehavior::BasedOnPolicy, nullptr, nullptr, true, WebCore::AllowFragmentNavigationToCurrentURL::Yes)) {
            m_navigationsStartedBySession.add(navigation->navigationID());
            pending->navigationID = navigation->navigationID();
            if (!isFragmentNavigation)
                awaitedNavigation = WTF::move(navigation);
        }
    } else {
        // A child frame has no API::Navigation; its id arrives with WebCore's navigationStarted or fragmentNavigated
        // report.
        frame->loadURL(targetURL, { }, WebCore::AllowFragmentNavigationToCurrentURL::Yes);
    }

    awaitNavigationForBidi(*page, *frame, WTF::move(pending), WTF::move(awaitedNavigation), isFragmentNavigation ? SameDocumentNavigation::Yes : SameDocumentNavigation::No, url, pageLoadStrategy, pageLoadTimeout, WTF::move(callback));
}

void WebAutomationSession::reloadBrowsingContextForBidi(const Inspector::Protocol::Automation::BrowsingContextHandle& pageHandle, const Inspector::Protocol::Automation::FrameHandle& frameHandle, IgnoreCache ignoreCache, Inspector::Protocol::Automation::PageLoadStrategy pageLoadStrategy, Seconds pageLoadTimeout, Inspector::CommandCallbackOf<String, String>&& callback)
{
    RefPtr frame = frameForBidiHandles(pageHandle, frameHandle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!frame, FrameNotFound);
    RefPtr page = frame->page();
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, FrameNotFound);

    // https://w3c.github.io/webdriver-bidi/#command-browsingContext-reload reloads the navigable's active document and
    // reports that document's URL, not the URL of a load that is still in flight. A reload always loads a new document,
    // so its navigation is awaited. FrameLoader::reload() does nothing for a document with an empty URL, which is what
    // the initial empty document has (see activeOrInitialURL()), so that document is replaced by loading about:blank.
    URL committedURL = frame->url();
    bool isInitialEmptyDocument = committedURL.isEmpty();
    String requestedURL = isInitialEmptyDocument ? aboutBlankURL().string() : committedURL.string();

    OptionSet<WebCore::ReloadOption> options;
    if (ignoreCache == IgnoreCache::Yes)
        options.add(WebCore::ReloadOption::FromOrigin);

    // A main frame's command is tracked by page, because a cross-site navigation can swap the main frame for one
    // with another identifier in a new process, and its failure is reported for that frame.
    Ref pending = BidiPendingNavigation::create(frame->isMainFrame() ? std::optional { page->identifier() } : std::nullopt, frame->frameID());
    RefPtr<API::Navigation> awaitedNavigation;
    if (frame->isMainFrame()) {
        RefPtr navigation = isInitialEmptyDocument ? page->loadRequest(URL { aboutBlankURL() }) : page->reload(options);
        if (navigation) {
            m_navigationsStartedBySession.add(navigation->navigationID());
            pending->navigationID = navigation->navigationID();
            awaitedNavigation = WTF::move(navigation);
        }
    } else if (isInitialEmptyDocument)
        frame->loadURL(aboutBlankURL());
    else {
        // The UI process has no per-frame reload, so the process that contains the frame reloads it with
        // FrameLoader::reload(), like WebPage::reload() does for a main frame. Its id arrives with WebCore's
        // navigationStarted report.
        Ref process = page->processContainingFrame(frame->frameID());
        process->send(Messages::WebAutomationSessionProxy::ReloadFrame(frame->frameID(), options), 0);
    }

    awaitNavigationForBidi(*page, *frame, WTF::move(pending), WTF::move(awaitedNavigation), SameDocumentNavigation::No, requestedURL, pageLoadStrategy, pageLoadTimeout, WTF::move(callback));
}

void WebAutomationSession::waitForBidiNavigationToCommit(BidiPendingNavigation& pending, Seconds timeout, Inspector::CommandCallback<void>&& callback)
{
    // A main frame load that did not start a navigation (e.g. the page is closing) has nothing to wait for.
    if (pending.pageID && !pending.navigationID) {
        callback({ });
        return;
    }

    pending.commitCallback = WTF::move(callback);
    startLoadTimer(timeout);
}

void WebAutomationSession::completeBidiCommitWaits(NOESCAPE const Function<bool(const BidiPendingNavigation&)>& shouldComplete, const Inspector::CommandResult<void>& result)
{
    // A callback removes its command's record, so the callbacks are taken before any of them runs. Every record is
    // offered to the predicate in order, so that it can tell which records come before a given one.
    Vector<Inspector::CommandCallback<void>> callbacks;
    for (Ref pending : borrow(m_bidiPendingNavigations)) {
        if (shouldComplete(pending.get()) && pending->commitCallback)
            callbacks.append(std::exchange(pending->commitCallback, nullptr));
    }
    if (callbacks.isEmpty())
        return;

    // FIXME https://webkit.org/b/323980 Support separate timers, one for each callback
    if (!hasPendingNavigationCallbacks())
        m_loadTimer.stop();
    for (auto& callback : borrow(callbacks))
        callback(Inspector::CommandResult<void> { result });
}

bool WebAutomationSession::hasBidiCommitWaits() const
{
    return std::ranges::any_of(m_bidiPendingNavigations, [](auto& pending) {
        return !!pending->commitCallback;
    });
}
#endif

void WebAutomationSession::respondToPendingNavigationCallbacksWithSuccess(Vector<Inspector::CommandCallback<void>>&& callbacks)
{
    if (callbacks.isEmpty())
        return;

    // FIXME https://webkit.org/b/323980 Support separate timers, one for each callback
    if (!hasPendingNavigationCallbacks())
        m_loadTimer.stop();
    for (auto& callback : borrow(callbacks))
        callback({ });
}

bool WebAutomationSession::hasPendingNavigationCallbacks() const
{
#if ENABLE(WEBDRIVER_BIDI)
    if (hasBidiCommitWaits())
        return true;
#endif
    return !m_pendingNormalNavigationInBrowsingContextCallbacksPerPage.isEmpty() || !m_pendingEagerNavigationInBrowsingContextCallbacksPerPage.isEmpty()
        || !m_pendingNormalNavigationInBrowsingContextCallbacksPerFrame.isEmpty() || !m_pendingEagerNavigationInBrowsingContextCallbacksPerFrame.isEmpty()
        || !m_pendingPageAndFramesLoadCallbacksPerPage.isEmpty();
}

Vector<Inspector::CommandCallback<void>> WebAutomationSession::takePendingPageNavigationCallbacks(HashMap<WebPageProxyIdentifier, Vector<PendingPageNavigationCallback>>& map, const WebPageProxy& page, API::Navigation* finishedNavigation, UnboundWaits unboundWaits, NavigationNotification notification)
{
    auto it = map.find(page.identifier());
    if (it == map.end())
        return { };

    // A wait bound to a navigation is completed by that navigation, or by one the UI process learned of after
    // it, which replaced it. Loads started earlier (e.g. the initial about:blank of a new tab) and
    // notifications that carry no navigation (e.g. a script-driven same-document navigation in the old
    // document) must not complete it, unless its navigation was destroyed without reporting its end: an error
    // page that replaced it has no navigation, so the end of a load without one completes the wait then, while a
    // same-document navigation of the old document still does not. The caller passes the finished navigation: a
    // provisional load that failed has already left WebNavigationState when its failure is reported.
    Vector<Inspector::CommandCallback<void>> completedCallbacks;
    it->value.removeAllMatching([&](auto& pending) {
        if (RefPtr awaitedNavigation = pending.navigation) {
            if (!finishedNavigation) {
                if (!pending.navigationWasDestroyed || notification == NavigationNotification::SameDocumentNavigation)
                    return false;
            } else if (finishedNavigation->navigationID() != awaitedNavigation->navigationID() && finishedNavigation->sequenceNumber() <= awaitedNavigation->sequenceNumber())
                return false;
        } else if (!pending.isForSameDocumentNavigation && unboundWaits == UnboundWaits::Keep)
            return false;
        completedCallbacks.append(WTF::move(pending.callback));
        return true;
    });
    if (it->value.isEmpty())
        map.remove(it);
    return completedCallbacks;
}

void WebAutomationSession::forgetFrameHandles(NOESCAPE const Function<bool(const WebFrameProxy*)>& shouldForget)
{
    Vector<FrameIdentifier> framesToForget;
    for (auto frameID : m_webFrameHandleMap.keys()) {
        RefPtr frame = WebFrameProxy::webFrame(frameID);
        if (shouldForget(frame.get()))
            framesToForget.append(frameID);
    }
    for (auto frameID : framesToForget)
        didDestroyFrame(frameID);
}

void WebAutomationSession::forgetDestroyedFrames()
{
    // Some frames go away without being reported destroyed, such as the child frames detached from the previous main
    // frame when a provisional page commits, or those of a back/forward cache entry that is discarded. Frames that
    // still exist keep their handles even when they are out of the frame tree: the child frames of a document in the
    // back/forward cache are the same frames when it is restored. webFrameIDForHandle() keeps commands from reaching
    // them in the meantime.
    forgetFrameHandles([](const WebFrameProxy* frame) {
        return !frame;
    });
}

void WebAutomationSession::navigationOccurredForFrame(const WebFrameProxy& frame, API::Navigation* finishedNavigation, NavigationNotification notification)
{
    if (frame.isMainFrame()) {
        Ref page = *protect(frame.page());

        // Child frames keep their handles across a load or a same-document navigation of the main frame: the frames
        // that the new document created while it loaded, the frames of a document that only navigated within itself,
        // those of a document that stayed after a failed provisional load, and those of a document that went into the
        // back/forward cache all still exist.
        if (notification == NavigationNotification::LoadEnded)
            forgetDestroyedFrames();

        // A wait for the eager strategy normally ends when the document has loaded. The navigation it is bound
        // to may have failed and never get there, and a same-document target has no document load, so those
        // eager waits are completed here as well; the others are left to documentLoadedForFrame().
        respondToPendingNavigationCallbacksWithSuccess(takePendingPageNavigationCallbacks(m_pendingNormalNavigationInBrowsingContextCallbacksPerPage, page, finishedNavigation, UnboundWaits::Complete, notification));
        respondToPendingNavigationCallbacksWithSuccess(takePendingPageNavigationCallbacks(m_pendingEagerNavigationInBrowsingContextCallbacksPerPage, page, finishedNavigation, UnboundWaits::Keep, notification));
        m_domainNotifier->browsingContextCleared(handleForWebPageProxy(page));
    } else {
        respondToPendingNavigationCallbacksWithSuccess(m_pendingEagerNavigationInBrowsingContextCallbacksPerFrame.take(frame.frameID()));
        respondToPendingNavigationCallbacksWithSuccess(m_pendingNormalNavigationInBrowsingContextCallbacksPerFrame.take(frame.frameID()));
    }

    schedulePageAndFramesLoadCheck();
}

void WebAutomationSession::navigationDestroyed(const WebPageProxy& page, const API::Navigation& navigation)
{
#if ENABLE(WEBDRIVER_BIDI)
    m_navigationsStartedBySession.remove(navigation.navigationID());
#endif

    // The navigation ended without reporting it, e.g. its policy check was cancelled by another load. That
    // load may have no navigation of its own (an error page), so the waits bound to the destroyed navigation
    // end with the end of any load that is not an earlier one.
    auto markWaitsForDestroyedNavigation = [&](auto& map) {
        auto it = map.find(page.identifier());
        if (it == map.end())
            return;
        for (auto& pending : it->value) {
            if (pending.navigation && pending.navigation->navigationID() == navigation.navigationID())
                pending.navigationWasDestroyed = true;
        }
    };
    markWaitsForDestroyedNavigation(m_pendingNormalNavigationInBrowsingContextCallbacksPerPage);
    markWaitsForDestroyedNavigation(m_pendingEagerNavigationInBrowsingContextCallbacksPerPage);

    // A traversal whose load in a subframe was cancelled before it started leaves the frames as they were.
    schedulePageAndFramesLoadCheck();

#if ENABLE(WEBDRIVER_BIDI)
    // https://w3c.github.io/webdriver-bidi/#await-a-navigation: a navigation that ends before committing without
    // failing, e.g. because another load replaced it or it became a download, completes a wait for its commit.
    // A fragment navigation's own navigation is not the one WebCore reports, so it does not end the command's wait.
    completeBidiCommitWaits([&](auto& pending) {
        return !pending.isFragmentNavigation && pending.pageID == page.identifier() && pending.navigationID == navigation.navigationID();
    }, { });
#endif
}

#if ENABLE(WEBDRIVER_BIDI)
static String navigationIDToProtocolString(std::optional<WebCore::NavigationIdentifier> navigationID)
{
    if (!navigationID)
        return nullString();

    auto uuid = WTF::UUID::tryCreate(navigationID->processIdentifier().toUInt64(), navigationID->object().toUInt64());
    if (!uuid)
        return nullString();
    return uuid->toString();
}

// Protocol timestamps are integral milliseconds since the epoch (js-uint in the spec).
static double bidiTimestampNow()
{
    return std::trunc(WallTime::now().secondsSinceEpoch().milliseconds());
}
#endif

#if ENABLE(WEBDRIVER_BIDI)
// The browsing context a frame's events belong to, for matching subscriptions made with `contexts`: the frame's
// top-level context, because session.subscribe records the top-level context of each context it is given.
// The handle is only looked up, never created: a context the client has not been given a handle for cannot have been
// subscribed to.
HashSet<String> WebAutomationSession::bidiSubscriptionScopeForFrame(const WebFrameProxy& frame) const
{
    HashSet<String> scope;
    if (RefPtr page = frame.page()) {
        if (auto pageHandle = m_webPageHandleMap.get(page->identifier()); !pageHandle.isEmpty())
            scope.add(pageHandle);
    }
    return scope;
}

// https://w3c.github.io/webdriver-bidi/#command-browsingContext-create: a new top-level traversable shows
// about:blank from the start, without a navigation. In WebKit a new page shows the initial empty document, and
// its client or its opener may then load about:blank into it. That load is part of creating the context, so its
// navigation events are not reported. A load of about:blank that the session started is a navigation like any other.
bool WebAutomationSession::isInitialAboutBlankNavigation(const WebFrameProxy& frame, std::optional<WebCore::NavigationIdentifier> navigationID) const
{
    if (!navigationID || !frame.isMainFrame())
        return false;
    RefPtr page = frame.page();
    if (!page)
        return false;
    return m_initialAboutBlankNavigationPerPage.getOptional(page->identifier()) == *navigationID;
}

bool WebAutomationSession::takeInitialAboutBlankNavigation(const WebFrameProxy& frame, std::optional<WebCore::NavigationIdentifier> navigationID)
{
    if (!isInitialAboutBlankNavigation(frame, navigationID))
        return false;
    m_initialAboutBlankNavigationPerPage.remove(protect(frame.page())->identifier());
    return true;
}

// A page that script opens starts on its initial about:blank document: https://html.spec.whatwg.org/#window-open-steps.
// WebKit starts and commits that document without a navigation ID, and HTML does not treat it as a navigation, so
// don't report navigation events for it.
bool WebAutomationSession::isInitialDocumentOfOpenedPage(const WebFrameProxy& frame, std::optional<WebCore::NavigationIdentifier> navigationID) const
{
    if (navigationID || !frame.isMainFrame() || !frame.isShowingInitialAboutBlank())
        return false;
    RefPtr page = frame.page();
    return page && page->openedByDOM();
}

// The initial document then finishes loading, also without a navigation ID. A load event that follows
// document.open() comes with one, and is reported.
bool WebAutomationSession::isLoadingInitialDocumentOfOpenedPage(const WebFrameProxy& frame, std::optional<WebCore::NavigationIdentifier> navigationID) const
{
    if (navigationID || !frame.isMainFrame())
        return false;
    RefPtr page = frame.page();
    return page && m_pagesLoadingInitialDocument.contains(page->identifier());
}
#endif

void WebAutomationSession::documentLoadedForFrame(const WebFrameProxy& frame, std::optional<WebCore::NavigationIdentifier> navigationID, WallTime timestamp)
{
#if ENABLE(WEBDRIVER_BIDI)
    if (RefPtr page = frame.page(); page && page->isControlledByAutomation() && !isLoadingInitialDocumentOfOpenedPage(frame, navigationID) && !isInitialAboutBlankNavigation(frame, navigationID)) {
        m_bidiProcessor->emitEventIfEnabled(BidiEventNames::BrowsingContext::DomContentLoaded, bidiSubscriptionScopeForFrame(frame), [&] {
            auto documentNavigationID = navigationID ? navigationID : navigationIDForDocumentInFrame(frame);
            m_bidiProcessor->browsingContextDomainNotifier().domContentLoaded(effectiveHandleForWebFrameProxy(frame), navigationIDToProtocolString(documentNavigationID), std::trunc(timestamp.secondsSinceEpoch().milliseconds()), frame.url().string(), bidiUserContextForFrame(frame));
        });
    }
#endif

    if (frame.isMainFrame()) {
        Ref page = *protect(frame.page());
        RefPtr finishedNavigation = navigationID ? protect(page->navigationState())->navigation(*navigationID) : nullptr;
        respondToPendingNavigationCallbacksWithSuccess(takePendingPageNavigationCallbacks(m_pendingEagerNavigationInBrowsingContextCallbacksPerPage, page, finishedNavigation.get(), UnboundWaits::Complete));

#if ENABLE(WEBDRIVER_MOUSE_INTERACTIONS)
        if (page->isControlledByAutomation())
            resetMouseState();
#endif
    } else {
        respondToPendingNavigationCallbacksWithSuccess(m_pendingEagerNavigationInBrowsingContextCallbacksPerFrame.take(frame.frameID()));
    }
}

void WebAutomationSession::loadCompletedForFrame(const WebFrameProxy& frame, std::optional<WebCore::NavigationIdentifier> navigationID, WallTime timestamp)
{
#if ENABLE(WEBDRIVER_BIDI)
    // The load event ends the navigation that brought about:blank into a new context, so it is forgotten here.
    if (takeInitialAboutBlankNavigation(frame, navigationID))
        return;

    if (isLoadingInitialDocumentOfOpenedPage(frame, navigationID)) {
        m_pagesLoadingInitialDocument.remove(protect(frame.page())->identifier());
        return;
    }

    m_bidiProcessor->emitEventIfEnabled(BidiEventNames::BrowsingContext::Load, bidiSubscriptionScopeForFrame(frame), [&] {
        m_bidiProcessor->browsingContextDomainNotifier().load(effectiveHandleForWebFrameProxy(frame), navigationIDToProtocolString(navigationID), std::trunc(timestamp.secondsSinceEpoch().milliseconds()), frame.url().string(), bidiUserContextForFrame(frame));
    });
#endif
}

void WebAutomationSession::inspectorFrontendClosed(const WebPageProxy& page)
{
    // A frontend that closes before it loads never answers a pending request to inspect the page.
    if (auto callback = m_pendingInspectorCallbacksPerPage.take(page.identifier()))
        callback(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(WindowNotFound)));
}

void WebAutomationSession::inspectorFrontendLoaded(const WebPageProxy& page)
{
    // The client could never list or drive this frontend, so the request fails. The frontend is closed too, so a
    // later request does not find it open in self-testing mode. WebInspectorUIProxy::frontendLoaded() goes on to
    // tell the inspector client that this frontend loaded, so the close and the reply wait until it returns.
    if (selfTestingFrontendIsOutsideProcessPool(page, m_processPool)) {
        if (auto callback = m_pendingInspectorCallbacksPerPage.take(page.identifier())) {
            RefPtr inspector = page.inspector();
            RefPtr inspectorPage = inspector->inspectorPage();
            RunLoop::mainSingleton().dispatch([weakThis = WeakPtr { *this }, inspector = WTF::move(inspector), inspectorPageID = inspectorPage->identifier(), pageID = page.identifier(), callback = WTF::move(callback)] {
                // Leave the frontend alone if a later request opened another one in the meantime, or is still waiting
                // for this one: a frontend page kept after a close is reused when the mode matches.
                RefPtr protectedThis = weakThis;
                bool hasPendingRequest = protectedThis && protectedThis->m_pendingInspectorCallbacksPerPage.contains(pageID);
                if (RefPtr currentInspectorPage = inspector->inspectorPage(); currentInspectorPage && currentInspectorPage->identifier() == inspectorPageID && !hasPendingRequest) {
                    inspector->close();
                    inspector->setSelfTesting(false);
                }
                callback(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME_AND_DETAILS(NotImplemented, "The self-testing Web Inspector frontend is not in the session's process pool."_s)));
            });
        }
        return;
    }

    if (auto callback = m_pendingInspectorCallbacksPerPage.take(page.identifier()))
        callback({ });
}

#if PLATFORM(MAC) || PLATFORM(GTK) || PLATFORM(WPE)
void WebAutomationSession::inspectBrowsingContext(const Inspector::Protocol::Automation::BrowsingContextHandle& handle, std::optional<bool>&& enableAutoCapturing, std::optional<bool>&& enableSelfTesting, Inspector::CommandCallback<void>&& callback)
{
    auto page = webPageProxyForHandle(handle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

#if PLATFORM(WPE) && !ENABLE(WPE_PLATFORM)
    // This configuration has no local Web Inspector frontend.
    UNUSED_PARAM(enableAutoCapturing);
    UNUSED_PARAM(enableSelfTesting);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR(NotImplemented);
#else
#if PLATFORM(WPE) && ENABLE(WPE_PLATFORM)
    // The local Web Inspector frontend needs the inspected page's view.
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page->wpeView(), NotImplemented);
#endif
    RefPtr inspector = page->inspector();
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!inspector, NotImplemented);

    // A request that leaves out the mode keeps the mode of a connected frontend.
    bool selfTesting = enableSelfTesting.value_or(inspector->isConnected() && inspector->isSelfTesting());
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(selfTesting && (!m_client || !m_client->shouldEnableInspectorTesting(*this)), NotImplemented);

    if (auto pendingCallback = m_pendingInspectorCallbacksPerPage.take(page->identifier()))
        pendingCallback(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(Timeout)));

    // A loaded frontend in the requested mode will not load again, so answer right away.
    if (inspector->isConnected() && inspector->isSelfTesting() == selfTesting && inspector->isFrontendLoaded()) {
        // The client could never list or drive this frontend, so the request fails, and the frontend is closed so
        // that a later request does not find it open in self-testing mode.
        if (selfTestingFrontendIsOutsideProcessPool(*page, m_processPool)) {
            inspector->close();
            inspector->setSelfTesting(false);
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(NotImplemented, "The self-testing Web Inspector frontend is not in the session's process pool."_s);
        }
        if (enableAutoCapturing && *enableAutoCapturing && !inspector->isProfilingPage())
            inspector->togglePageProfiling();
        callback({ });
        return;
    }

    // An open frontend in the other mode is closed first, so show() makes a new frontend in the
    // requested mode, and its load answers the pending callback. The callback is stored after the
    // close, since closing a frontend answers the request that waits for it.
    if (inspector->isConnected() && inspector->isSelfTesting() != selfTesting)
        inspector->close();

    m_pendingInspectorCallbacksPerPage.set(page->identifier(), WTF::move(callback));

    // Don't bring the inspector to front since this may be done automatically.
    // We just want it loaded so it can pause if a breakpoint is hit during a command.
    inspector->setSelfTesting(selfTesting);
    inspector->show();

    // No frontend was made, for example because developer extras are disabled, so nothing will answer.
    // Clear the requested mode too, so an inspector opened later is not self-testing.
    if (!inspector->isConnected()) {
        inspector->setSelfTesting(false);
        if (auto pendingCallback = m_pendingInspectorCallbacksPerPage.take(page->identifier()))
            pendingCallback(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(NotImplemented)));
        return;
    }

    // Start collecting profile information immediately so the entire session is captured.
    if (enableAutoCapturing && *enableAutoCapturing && !inspector->isProfilingPage())
        inspector->togglePageProfiling();
#endif
}
#endif

void WebAutomationSession::mouseEventsFlushedForPage(const WebPageProxy& page)
{
#if ENABLE(WEBDRIVER_MOUSE_INTERACTIONS)
    if (auto callback = m_pendingMouseEventsFlushedCallbacksPerPage.take(page.identifier()))
        callback({ });
#else
    UNUSED_PARAM(page);
#endif
}

void WebAutomationSession::keyboardEventsFlushedForPage(const WebPageProxy& page)
{
#if ENABLE(WEBDRIVER_KEYBOARD_INTERACTIONS)
    if (auto callback = m_pendingKeyboardEventsFlushedCallbacksPerPage.take(page.identifier()))
        callback({ });
#else
    UNUSED_PARAM(page);
#endif
}

void WebAutomationSession::wheelEventsFlushedForPage(const WebPageProxy& page)
{
#if ENABLE(WEBDRIVER_WHEEL_INTERACTIONS)
    if (auto callback = m_pendingWheelEventsFlushedCallbacksPerPage.take(page.identifier()))
        callback({ });
#else
    UNUSED_PARAM(page);
#endif
}

#if ENABLE(WEBDRIVER_BIDI)
BidiPreloadScripts WebAutomationSession::preloadScriptsForPage(const WebPageProxy& page) const
{
    return m_bidiProcessor->scriptAgent().preloadScriptsForPage(page);
}

void WebAutomationSession::didCreatePage(WebPageProxy& page)
{
    m_bidiProcessor->browserAgent().didCreatePage(page);
    m_bidiProcessor->emulationAgent().didCreatePage(page);
    m_bidiProcessor->networkAgent().didCreatePage(page);
    contextCreatedForPage(page);
}

void WebAutomationSession::navigationStartedForFrame(const WebFrameProxy& frame, std::optional<WebCore::NavigationIdentifier> navigationID)
{
    recordNavigationIDForPendingBidiNavigation(frame, navigationID);

    if (isInitialDocumentOfOpenedPage(frame, navigationID))
        return;

    bool wasStartedBySession = navigationID && m_navigationsStartedBySession.remove(*navigationID);

    // The main frame still shows the initial empty document, whose URL is empty, and the session did not ask for
    // about:blank, so this is taken to be the load that the client or the opener of a new page starts.
    // FIXME: The initial empty document can start such a navigation itself, e.g. by setting location, and that one
    // should be reported.
    if (navigationID && !wasStartedBySession && frame.isMainFrame() && frame.page() && frame.url().isEmpty() && frame.provisionalURL().isAboutBlank()) {
        m_initialAboutBlankNavigationPerPage.set(protect(frame.page())->identifier(), *navigationID);
        return;
    }

    m_bidiProcessor->emitEventIfEnabled(BidiEventNames::BrowsingContext::NavigationStarted, bidiSubscriptionScopeForFrame(frame), [&] {
        m_bidiProcessor->browsingContextDomainNotifier().navigationStarted(effectiveHandleForWebFrameProxy(frame), navigationIDToProtocolString(navigationID), bidiTimestampNow(), frame.provisionalURL().string(), bidiUserContextForFrame(frame));
    });
}

void WebAutomationSession::navigationCommittedForFrame(const WebFrameProxy& frame, std::optional<WebCore::NavigationIdentifier> navigationID)
{
    // A document that was committed without a navigation ID gets one when it is first needed.
    if (navigationID)
        m_documentNavigationPerFrame.set(frame.frameID(), *navigationID);
    else
        m_documentNavigationPerFrame.remove(frame.frameID());

    bool isInitialDocument = isInitialDocumentOfOpenedPage(frame, navigationID);
    if (frame.isMainFrame()) {
        if (RefPtr page = frame.page()) {
            if (isInitialDocument)
                m_pagesLoadingInitialDocument.add(page->identifier());
            else
                m_pagesLoadingInitialDocument.remove(page->identifier());
        }
    }

    auto frameHandle = effectiveHandleForWebFrameProxy(frame);
    if (!isInitialDocument && !isInitialAboutBlankNavigation(frame, navigationID)) {
        // Another navigation committed in the main frame, so the load of about:blank it replaced has ended without
        // reporting it.
        if (frame.isMainFrame()) {
            if (RefPtr page = frame.page())
                m_initialAboutBlankNavigationPerPage.remove(page->identifier());
        }
        m_bidiProcessor->emitEventIfEnabled(BidiEventNames::BrowsingContext::NavigationCommitted, bidiSubscriptionScopeForFrame(frame), [&] {
            m_bidiProcessor->browsingContextDomainNotifier().navigationCommitted(frameHandle, navigationIDToProtocolString(navigationID), bidiTimestampNow(), frame.url().string(), bidiUserContextForFrame(frame));
        });
    }

    // A command waiting on the frame completes when its navigation commits, and so does every command on the frame
    // requested before it, whose navigation it aborted.
    RefPtr<BidiPendingNavigation> committed;
    for (Ref pending : borrow(m_bidiPendingNavigations)) {
        if (navigationID && pending->navigationID == navigationID && pending->matches(frame))
            committed = pending.ptr();
    }
    if (committed) {
        bool isAtOrBeforeCommitted = true;
        completeBidiCommitWaits([&](auto& pending) {
            bool shouldComplete = isAtOrBeforeCommitted && pending.matches(frame);
            if (&pending == committed.get())
                isAtOrBeforeCommitted = false;
            return shouldComplete;
        }, { });
    }
}

std::optional<WebCore::NavigationIdentifier> WebAutomationSession::navigationIDForDocumentInFrame(const WebFrameProxy& frame)
{
    return m_documentNavigationPerFrame.ensure(frame.frameID(), [] {
        return WebCore::NavigationIdentifier::generate();
    }).iterator->value.asOptional();
}

void WebAutomationSession::loadEventDispatchedAfterDocumentOpenForFrame(const WebFrameProxy& frame)
{
    loadCompletedForFrame(frame, navigationIDForDocumentInFrame(frame), WallTime::now());
}

void WebAutomationSession::navigationFailedForFrame(const WebFrameProxy& frame, std::optional<WebCore::NavigationIdentifier> navigationID)
{
    // A failure belongs to the command whose navigation has its id. A child frame command learns its id from
    // navigationStarted, so a failure with an id it does not have yet is another load's, e.g. an earlier one that
    // is still failing. A failure without an id is taken to be the oldest command's on the frame.
    for (Ref pending : borrow(m_bidiPendingNavigations)) {
        if (!pending->matches(frame))
            continue;
        if (!navigationID) {
            pending->failed = true;
            break;
        }
        if (pending->navigationID == navigationID)
            pending->failed = true;
    }

    // A navigation the client never saw start does not fail for it either, e.g. when a command's load replaces it.
    if (!takeInitialAboutBlankNavigation(frame, navigationID)) {
        m_bidiProcessor->emitEventIfEnabled(BidiEventNames::BrowsingContext::NavigationFailed, bidiSubscriptionScopeForFrame(frame), [&] {
            m_bidiProcessor->browsingContextDomainNotifier().navigationFailed(effectiveHandleForWebFrameProxy(frame), navigationIDToProtocolString(navigationID), bidiTimestampNow(), frame.url().string(), bidiUserContextForFrame(frame));
        });
    }

    // The completion turns the failure into an error.
    completeBidiCommitWaits([&](auto& pending) {
        return pending.failed && pending.matches(frame);
    }, { });
}

void WebAutomationSession::navigationAbortedForFrame(const WebFrameProxy& frame, std::optional<WebCore::NavigationIdentifier> navigationID)
{
    m_bidiProcessor->emitEventIfEnabled(BidiEventNames::BrowsingContext::NavigationAborted, bidiSubscriptionScopeForFrame(frame), [&] {
        m_bidiProcessor->browsingContextDomainNotifier().navigationAborted(effectiveHandleForWebFrameProxy(frame), navigationIDToProtocolString(navigationID), bidiTimestampNow(), frame.url().string(), bidiUserContextForFrame(frame));
    });

    if (navigationID) {
        completeBidiCommitWaits([&](auto& pending) {
            return pending.navigationID == navigationID && pending.matches(frame);
        }, { });
    }
}

void WebAutomationSession::fragmentNavigatedForFrame(const WebFrameProxy& frame, std::optional<WebCore::NavigationIdentifier> navigationID)
{
    recordNavigationIDForPendingBidiNavigation(frame, navigationID);

    m_bidiProcessor->emitEventIfEnabled(BidiEventNames::BrowsingContext::FragmentNavigated, bidiSubscriptionScopeForFrame(frame), [&] {
        m_bidiProcessor->browsingContextDomainNotifier().fragmentNavigated(effectiveHandleForWebFrameProxy(frame), navigationIDToProtocolString(navigationID), bidiTimestampNow(), frame.url().string(), bidiUserContextForFrame(frame));
    });

    if (navigationID) {
        completeBidiCommitWaits([&](auto& pending) {
            return pending.navigationID == navigationID && pending.matches(frame);
        }, { });
    }
    // NOTE: fragment navigations don't create a new document, and therefore do not trigger preload scripts.
}

void WebAutomationSession::historyUpdatedForFrame(const WebFrameProxy& frame)
{
    m_bidiProcessor->emitEventIfEnabled(BidiEventNames::BrowsingContext::HistoryUpdated, bidiSubscriptionScopeForFrame(frame), [&] {
        m_bidiProcessor->browsingContextDomainNotifier().historyUpdated(effectiveHandleForWebFrameProxy(frame), bidiTimestampNow(), frame.url().string(), bidiUserContextForFrame(frame));
    });
}

bool WebAutomationSession::sameDocumentNavigationOccurredForFrame(const WebFrameProxy& frame, SameDocumentNavigationType navigationType, std::optional<WebCore::NavigationIdentifier> navigationID, const URL& previousURL, WebCore::IsNavigationToCurrentFragment isNavigationToCurrentFragment)
{
    bool reported = reportSameDocumentNavigationForFrame(frame, navigationType, navigationID, previousURL, isNavigationToCurrentFragment);

    // A main frame navigate to a fragment is reported with the current document's navigation id rather than the
    // command's, and a navigation to the fragment the document is already at, in any frame, as a pop (see below),
    // so the command completes with the first same-document navigation of the frame that is reported, after its
    // event.
    if (reported) {
        completeBidiCommitWaits([&](auto& pending) {
            return pending.isFragmentNavigation && pending.matches(frame);
        }, { });
    }
    return reported;
}

bool WebAutomationSession::reportSameDocumentNavigationForFrame(const WebFrameProxy& frame, SameDocumentNavigationType navigationType, std::optional<WebCore::NavigationIdentifier> navigationID, const URL& previousURL, WebCore::IsNavigationToCurrentFragment isNavigationToCurrentFragment)
{
    auto reportFragmentNavigation = [&] {
        // https://w3c.github.io/webdriver-bidi/#await-a-navigation: the event carries the navigation id of the navigate
        // command that caused it, which WebCore does not know for a main frame command (see above).
        auto reportedNavigationID = navigationID;
        for (Ref pending : borrow(m_bidiPendingNavigations)) {
            if (pending->isFragmentNavigation && pending->navigationID && pending->matches(frame)) {
                reportedNavigationID = pending->navigationID;
                break;
            }
        }
        fragmentNavigatedForFrame(frame, reportedNavigationID);
    };

    switch (navigationType) {
    case SameDocumentNavigationType::AnchorNavigation:
        reportFragmentNavigation();
        return true;
    case SameDocumentNavigationType::SessionStatePush:
    case SameDocumentNavigationType::SessionStateReplace:
        // https://html.spec.whatwg.org/multipage/browsing-the-web.html#url-and-history-update-steps
        historyUpdatedForFrame(frame);
        return true;
    case SameDocumentNavigationType::SessionStatePop: {
        // FrameLoader::loadInSameDocument() pops the state for every same-document load, and then,
        // when the URL changed by its fragment alone, also dispatches an anchor navigation. Only that
        // anchor navigation becomes browsingContext.fragmentNavigated, so a pop that mirrors its
        // hashChange condition is ignored, and the anchor navigation completes pending navigation commands
        // after its event. A new navigation to the fragment the document is already at (location = "#foo"
        // at #foo) has no hashChange in WebCore, so only this pop arrives, with an unchanged URL, and WebCore
        // says that it is one. Any other same-document traversal is a history update, which is what the web
        // platform tests expect for history.back() across pushState entries.
        if (isNavigationToCurrentFragment == WebCore::IsNavigationToCurrentFragment::Yes) {
            // A child frame's pop comes with no navigation.
            if (!navigationID)
                navigationID = WebCore::NavigationIdentifier::generate();
            reportFragmentNavigation();
            return true;
        }
        const URL& url = frame.url();
        bool isFragmentNavigation = equalIgnoringFragmentIdentifier(url, previousURL) && !equalRespectingNullity(url.fragmentIdentifier(), previousURL.fragmentIdentifier());
        if (isFragmentNavigation)
            return false;
        historyUpdatedForFrame(frame);
        return true;
    }
    }

    ASSERT_NOT_REACHED();
    return true;
}

static Inspector::Nullable<String> handleOrNull(const String& handle)
{
    if (handle.isNull())
        return Inspector::NullTag { };
    return handle;
}

void WebAutomationSession::contextCreatedForPage(WebPageProxy& page)
{
    // A page is reported when WebPageProxy is created under automation, or when browsingContext.create answers with
    // a page that the embedder created earlier, such as MiniBrowser's initial view.
    if (m_originalOpenerHandlesOfReportedPages.contains(page.identifier()))
        return;

    // BidiBrowserAgent::didCreatePage() asks the client to close a page created in a user context that is being
    // removed. If the client already has, the page was reported destroyed.
    if (page.isClosed())
        return;

    // The page has no main frame yet when it's created, so there is no frame tree to walk. A new top-level context has
    // no parent and no children, so the event only needs the page's handle, opener and window, and it goes out before
    // browsingContext.create answers, as the spec requires.
    auto contextHandle = handleForWebPageProxy(page);
    String originalOpenerHandle;
    if (RefPtr openerPage = getOpenerPage(page))
        originalOpenerHandle = handleForWebPageProxy(*openerPage);
    m_originalOpenerHandlesOfReportedPages.add(page.identifier(), originalOpenerHandle);
    auto [clientWindow, userContext] = getClientWindowAndUserContext(page);

    m_bidiProcessor->emitEventIfEnabled(BidiEventNames::BrowsingContext::ContextCreated, { contextHandle }, [&] {
        m_bidiProcessor->browsingContextDomainNotifier().contextCreated(contextHandle, activeOrInitialURL(page).string(), handleOrNull(originalOpenerHandle), Inspector::Nullable<String> { Inspector::NullTag { } }, Inspector::NullTag { }, clientWindow, userContext);
    });
}

std::pair<String, String> WebAutomationSession::getClientWindowAndUserContext(const WebPageProxy& page)
{
    return { clientWindowHandleForPage(page), bidiUserContextForPage(page) };
}

String WebAutomationSession::bidiUserContextForPage(const WebPageProxy& page)
{
    return m_bidiProcessor->browserAgent().userContextForPage(page);
}

String WebAutomationSession::bidiUserContextForFrame(const WebFrameProxy& frame)
{
    if (RefPtr page = frame.page())
        return bidiUserContextForPage(*page);
    return "default"_s;
}

static Inspector::Nullable<String> nullableProtocolString(const String& string)
{
    if (string.isNull())
        return Inspector::NullTag { };
    return string;
}

std::optional<WebAutomationSession::BidiDownload> WebAutomationSession::bidiDownloadForProxy(DownloadProxy& downloadProxy, const URL& url)
{
    RefPtr<WebFrameProxy> frame;
    if (auto navigatedFrameID = downloadProxy.navigatedFrameID())
        frame = WebFrameProxy::webFrame(*navigatedFrameID);
    else
        frame = WebFrameProxy::webFrame(downloadProxy.frameInfo().frameInfoData().frameID);
    // Both frame identifiers come from the web process, so a frame is only used when its page is controlled by this session.
    auto isControlledByThisSession = [&](const RefPtr<WebPageProxy>& page) {
        return page && page->activeAutomationSession().get() == this;
    };
    RefPtr page = frame ? frame->page() : nullptr;
    if (!isControlledByThisSession(page)) {
        page = downloadProxy.originatingPage();
        frame = page ? page->mainFrame() : nullptr;
        if (!frame || !isControlledByThisSession(page))
            return std::nullopt;
    }

    return BidiDownload {
        createVersion4UUIDString(),
        effectiveHandleForWebFrameProxy(*frame),
        bidiSubscriptionScopeForFrame(*frame),
        navigationIDToProtocolString(downloadProxy.navigationID()),
        url.string(),
        getClientWindowAndUserContext(*page).second
    };
}

void WebAutomationSession::downloadWillBegin(DownloadProxy& downloadProxy, const URL& responseURL, const String& suggestedFilename)
{
    auto download = bidiDownloadForProxy(downloadProxy, responseURL);
    if (!download)
        return;

    // The download is recorded even when nobody is subscribed to downloadWillBegin: a downloadEnd subscriber, who may
    // subscribe while the download is running, is told the same download id, context and URL.
    m_bidiProcessor->emitEventIfEnabled(BidiEventNames::BrowsingContext::DownloadWillBegin, download->subscriptionScope, [&] {
        m_bidiProcessor->browsingContextDomainNotifier().downloadWillBegin(download->context, nullableProtocolString(download->navigation), bidiTimestampNow(), download->url, download->userContext, download->download, suggestedFilename);
    });

    m_bidiDownloads.set(downloadProxy.downloadID(), WTF::move(*download));
}

void WebAutomationSession::downloadDidEnd(DownloadProxy& downloadProxy, WebAutomationSessionDownloadEndStatus status)
{
    // A download that ended before it had a response was not reported by downloadWillBegin. Its end is still reported,
    // with a new download id and the URL that was requested, so that a client waiting for downloadEnd is not left waiting.
    auto download = m_bidiDownloads.takeOptional(downloadProxy.downloadID());
    if (!download)
        download = bidiDownloadForProxy(downloadProxy, downloadProxy.request().url());
    if (!download)
        return;

    m_bidiProcessor->emitEventIfEnabled(BidiEventNames::BrowsingContext::DownloadEnd, download->subscriptionScope, [&] {
        // Only a finished download has a `filepath`, which is null when the file's path is not known.
        if (status == WebAutomationSessionDownloadEndStatus::Complete) {
            m_bidiProcessor->browsingContextDomainNotifier().downloadEnd(download->context, nullableProtocolString(download->navigation), bidiTimestampNow(), download->url, download->userContext, download->download, Inspector::Protocol::BidiBrowsingContext::DownloadEndStatus::Complete, nullableProtocolString(downloadProxy.destinationFilename()));
            return;
        }
        m_bidiProcessor->browsingContextDomainNotifier().downloadEnd(download->context, nullableProtocolString(download->navigation), bidiTimestampNow(), download->url, download->userContext, download->download, Inspector::Protocol::BidiBrowsingContext::DownloadEndStatus::Canceled, std::nullopt);
    });
}

WebPageProxy* WebAutomationSession::getOpenerPage(const WebPageProxy& page)
{
    if (auto openerFrameID = page.openerFrameIdentifier()) {
        if (RefPtr openerFrame = WebFrameProxy::webFrame(*openerFrameID))
            return openerFrame->page();
    }
    return nullptr;
}

void WebAutomationSession::didCreateFrame(const WebFrameProxy& frame)
{
    effectiveHandleForWebFrameProxy(frame);
#if ENABLE(WEBDRIVER_BIDI)
    contextCreatedForFrame(frame);
#endif
}

void WebAutomationSession::willDestroyFrame(const WebFrameProxy& frame)
{
#if ENABLE(WEBDRIVER_BIDI)
    contextDestroyedForFrame(frame);
#endif
}

void WebAutomationSession::webProcessDidTerminate(WebCore::ProcessIdentifier processIdentifier)
{
    m_bidiProcessor->scriptAgent().notifyRealmsDestroyedForProcess(processIdentifier);
    m_bidiProcessor->networkAgent().webProcessDidTerminate(processIdentifier);
}

void WebAutomationSession::contextCreatedForFrame(const WebFrameProxy& frame)
{
    auto frameHandle = effectiveHandleForWebFrameProxy(frame);
    String url = currentOrInitialURL(frame).string();
    Inspector::Nullable<String> parentHandle = Inspector::NullTag { };
    if (RefPtr parentFrame = frame.parentFrame())
        parentHandle = effectiveHandleForWebFrameProxy(*parentFrame);

    // FIXME: https://bugs.webkit.org/show_bug.cgi?id=281941 - Add support for reporting clientWindow for frames
    String clientWindow = "unknown-window"_s;
    String userContext = "default"_s;

    if (RefPtr page = frame.page()) {
        auto [windowId, contextId] = getClientWindowAndUserContext(*page);
        clientWindow = windowId;
        userContext = contextId;
    }

    m_bidiProcessor->emitEventIfEnabled(BidiEventNames::BrowsingContext::ContextCreated, bidiSubscriptionScopeForFrame(frame), [&] {
        m_bidiProcessor->browsingContextDomainNotifier().contextCreated(frameHandle, url, Inspector::NullTag { }, WTF::move(parentHandle), Inspector::NullTag { }, clientWindow, userContext);
    });
}

void WebAutomationSession::contextDestroyedForPage(const WebPageProxy& page)
{
    auto contextHandle = handleForWebPageProxy(page);
    auto url = page.currentURL();
    if (url.isEmpty())
        url = aboutBlankURL().string();
    // The original opener may have closed already.
    auto originalOpener = handleOrNull(m_originalOpenerHandlesOfReportedPages.take(page.identifier()));
    auto [clientWindow, userContext] = getClientWindowAndUserContext(page);

    // Ensure the active realm is destroyed even if the WebProcess terminates first.
    m_bidiProcessor->scriptAgent().removeDedicatedWorkerRealmsForBrowsingContext(contextHandle);
    if (auto realmID = m_bidiProcessor->scriptAgent().realmIdentifierForBrowsingContext(contextHandle))
        m_bidiProcessor->scriptAgent().notifyRealmDestroyedFromBrowsingContext(*realmID, contextHandle);

    m_bidiProcessor->emitEventIfEnabled(BidiEventNames::BrowsingContext::ContextDestroyed, { handleForWebPageProxy(page) }, [&] {
        m_bidiProcessor->browsingContextDomainNotifier().contextDestroyed(contextHandle, url, WTF::move(originalOpener), Inspector::Nullable<String> { Inspector::NullTag { } }, JSON::ArrayOf<Inspector::Protocol::BidiBrowsingContext::Info>::create(), clientWindow, userContext);
    });

    m_bidiChannelNamesByContext.remove(contextHandle);
    m_handleWebPageMap.remove(contextHandle);
    m_webPageHandleMap.remove(page.identifier());
    m_clientWindowHandleWebPageMap.remove(m_webPageClientWindowHandleMap.take(page.identifier()));
}

void WebAutomationSession::contextDestroyedForFrame(const WebFrameProxy& frame)
{
    auto contextHandle = effectiveHandleForWebFrameProxy(frame);
    String url = currentOrInitialURL(frame).string();
    Inspector::Nullable<String> parentHandle = Inspector::NullTag { };
    if (RefPtr parentFrame = frame.parentFrame())
        parentHandle = effectiveHandleForWebFrameProxy(*parentFrame);

    String clientWindow = "unknown-window"_s;
    String userContext = "default"_s;

    if (RefPtr page = frame.page()) {
        auto [windowId, contextId] = getClientWindowAndUserContext(*page);
        clientWindow = windowId;
        userContext = contextId;
    }

    m_bidiProcessor->emitEventIfEnabled(BidiEventNames::BrowsingContext::ContextDestroyed, bidiSubscriptionScopeForFrame(frame), [&] {
        m_bidiProcessor->browsingContextDomainNotifier().contextDestroyed(contextHandle, url, Inspector::NullTag { }, WTF::move(parentHandle), JSON::ArrayOf<Inspector::Protocol::BidiBrowsingContext::Info>::create(), clientWindow, userContext);
    });

    // Note: Frame handle cleanup is done by didDestroyFrame(), so we don't duplicate that here
}

void WebAutomationSession::setViewportForPage(WebPageProxy& page, std::optional<int> width, std::optional<int> height, std::optional<double> devicePixelRatio, CommandCallback<void>&& callback)
{
    auto setDevicePixelRatioAndComplete = [protectedPage = Ref { page }, devicePixelRatio, callback = WTF::move(callback)]() mutable {
        if (devicePixelRatio) {
            protectedPage->setCustomDeviceScaleFactor(*devicePixelRatio, [callback = WTF::move(callback)]() mutable {
                callback({ });
            });
            return;
        }
        callback({ });
    };

    if (width && height) {
        page.getWindowFrameWithCallback([protectedPage = Ref { page }, width, height, setDevicePixelRatioAndComplete = WTF::move(setDevicePixelRatioAndComplete)](WebCore::FloatRect originalFrame) mutable {
            WebCore::FloatRect newFrame = WebCore::FloatRect(originalFrame.location(), WebCore::FloatSize(*width, *height));
            if (newFrame != originalFrame)
                protectedPage->setWindowFrame(newFrame);
            setDevicePixelRatioAndComplete();
        });
    } else
        setDevicePixelRatioAndComplete();
}

#endif

void WebAutomationSession::clearNetworkInterceptionForAllPages()
{
    // The intercepts of a session end with it. Other consumers, such as Web Inspector, keep theirs.
    RefPtr processPool = m_processPool;
    if (!processPool)
        return;

    for (Ref process : borrow(processPool->processes()).get()) {
        for (Ref page : process->pages()) {
            if (page->isControlledByAutomation())
                page->setNetworkInterceptPatterns(Inspector::NetworkInterceptOwner::Automation, { }, [] { });
        }
    }
}

bool WebAutomationSession::isTrackingWebExtensionPage(const WebPageProxy& page) const
{
#if ENABLE(WK_WEB_EXTENSIONS_IN_WEBDRIVER)
    return m_webExtensionPageIdentifiers.contains(page.identifier());
#else
    UNUSED_PARAM(page);
    return false;
#endif
}

void WebAutomationSession::willClosePage(const WebPageProxy& page)
{
#if ENABLE(REMOTE_INSPECTOR)
    disconnectInspectorPassthroughChannel(page.identifier());
#endif

#if ENABLE(WEBDRIVER_BIDI)
    m_initialAboutBlankNavigationPerPage.remove(page.identifier());
    m_pagesLoadingInitialDocument.remove(page.identifier());
#endif

    String handle = handleForWebPageProxy(page);
    m_domainNotifier->browsingContextCleared(handle);

    for (auto& pending : m_pendingNormalNavigationInBrowsingContextCallbacksPerPage.take(page.identifier()))
        pending.callback(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(WindowNotFound)));
    for (auto& pending : m_pendingEagerNavigationInBrowsingContextCallbacksPerPage.take(page.identifier()))
        pending.callback(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(WindowNotFound)));
    for (auto& pending : m_pendingPageAndFramesLoadCallbacksPerPage.take(page.identifier()))
        pending.callback(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(WindowNotFound)));

    // A frontend that has not loaded yet never will, so a pending request to inspect the page fails here.
    if (auto callback = m_pendingInspectorCallbacksPerPage.take(page.identifier()))
        callback(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(WindowNotFound)));

    // The web process does not report the frames of a closing page destroyed, so the waits on them end here.
    auto failPendingFrameNavigationCallbacks = [&](auto& map) {
        for (auto frameID : copyToVector(map.keys())) {
            RefPtr frame = WebFrameProxy::webFrame(frameID);
            if (frame && frame->page() != &page)
                continue;
            for (auto& callback : map.take(frameID))
                callback(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(WindowNotFound)));
        }
    };
    failPendingFrameNavigationCallbacks(m_pendingNormalNavigationInBrowsingContextCallbacksPerFrame);
    failPendingFrameNavigationCallbacks(m_pendingEagerNavigationInBrowsingContextCallbacksPerFrame);

#if ENABLE(WEBDRIVER_BIDI)
    completeBidiCommitWaits([&](auto& pending) {
        if (pending.pageID)
            return *pending.pageID == page.identifier();
        RefPtr frame = WebFrameProxy::webFrame(pending.frameID);
        return frame && frame->page() == &page;
    }, makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(WindowNotFound)));

    if (page.isControlledByAutomation()) {
        contextDestroyedForPage(page);
        m_bidiProcessor->inputAgent().willClosePage(handle);
    }
#endif

    m_handleWebPageMap.remove(handle);
    m_webPageHandleMap.remove(page.identifier());
#if ENABLE(WK_WEB_EXTENSIONS_IN_WEBDRIVER)
    m_webExtensionPageIdentifiers.remove(page.identifier());
#endif

    // The web process does not report the frames of a closing page destroyed either, so their handles go here.
    forgetFrameHandles([&](const WebFrameProxy* frame) {
        return !frame || frame->page() == &page;
    });

    // After the context is reported destroyed, so that browsingContext.close replies after its contextDestroyed event.
    for (auto& callback : m_pendingCloseBrowsingContextCallbacksPerPage.take(page.identifier()))
        callback({ });

    // Cancel pending interactions on this page. By providing an error, this will cause subsequent
    // actions to be aborted and the SimulatedInputDispatcher::run() call will unwind and fail.
#if ENABLE(WEBDRIVER_MOUSE_INTERACTIONS)
    if (auto callback = m_pendingMouseEventsFlushedCallbacksPerPage.take(page.identifier()))
        callback(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(WindowNotFound)));
#endif
#if ENABLE(WEBDRIVER_KEYBOARD_INTERACTIONS)
    if (auto callback = m_pendingKeyboardEventsFlushedCallbacksPerPage.take(page.identifier()))
        callback(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(WindowNotFound)));
#endif
#if ENABLE(WEBDRIVER_WHEEL_INTERACTIONS)
    if (auto callback = m_pendingWheelEventsFlushedCallbacksPerPage.take(page.identifier()))
        callback(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(WindowNotFound)));
#endif

#if ENABLE(WEBDRIVER_ACTIONS_API)
    // Then tell the input dispatcher to cancel so timers are stopped, and let it go out of scope.
    if (auto inputDispatcher = m_inputDispatchersByPage.take(page.identifier()))
        inputDispatcher->cancel(AUTOMATION_COMMAND_ERROR_WITH_NAME(WindowNotFound));
#endif

#if ENABLE(WEBDRIVER_BIDI)
    if (page.isControlledByAutomation()) {
        m_bidiProcessor->browserAgent().willClosePage(page);
        m_bidiProcessor->networkAgent().willClosePage(page);
    }
#endif
}

static bool fileCanBeAcceptedForUpload(const String& filename, const HashSet<String>& allowedMIMETypes, const HashSet<String>& allowedFileExtensions)
{
    if (!FileSystem::fileExists(filename.impl()))
        return false;

    if (allowedMIMETypes.isEmpty() && allowedFileExtensions.isEmpty())
        return true;

    // We can't infer a MIME type from a file without an extension, just give up.
    auto dotOffset = filename.reverseFind('.');
    if (dotOffset == notFound)
        return false;

    String extension = filename.substring(dotOffset + 1).convertToASCIILowercase();
    if (extension.isEmpty())
        return false;

    if (allowedFileExtensions.contains(extension))
        return true;

    String mappedMIMEType = WebCore::MIMETypeRegistry::mimeTypeForExtension(extension).convertToASCIILowercase();
    if (mappedMIMEType.isEmpty())
        return false;
    
    if (allowedMIMETypes.contains(mappedMIMEType))
        return true;

    // Fall back to checking for a MIME type wildcard if an exact match is not found.
    Vector<String> components = mappedMIMEType.split('/');
    if (components.size() != 2)
        return false;

    auto wildcardedMIMEType = makeString(components[0], "/*"_s);
    if (allowedMIMETypes.contains(wildcardedMIMEType))
        return true;

    return false;
}

void WebAutomationSession::handleRunOpenPanel(const WebPageProxy& page, const WebFrameProxy& frame, const API::OpenPanelParameters& parameters, WebOpenPanelResultListenerProxy& resultListener)
{
    auto filesToSelect = std::exchange(m_filesToSelectForFileUpload, { });

#if ENABLE(WEBDRIVER_BIDI)
    // https://w3c.github.io/webdriver-bidi/#event-input-fileDialogOpened
    // Automation never shows a file chooser: it is cancelled, or answered with files staged by
    // setFilesToSelectForFileUpload, whatever the "file" user prompt handler says.
    // FIXME: <https://webkit.org/b/336090> The request should stay pending when that handler is "ignore" or there is none.
    //
    // The next chooser takes the staged files, whichever command opened it. It opens no dialog then, so there is no event.
    // The frame has to belong to the process that sent the request, so that a process can't report a dialog for a frame of another site.
    auto subscriptionScope = bidiSubscriptionScopeForFrame(frame);
    if (RefPtr process = resultListener.process(); process && process == &frame.process() && filesToSelect.isEmpty() && m_bidiProcessor->eventIsEnabled(BidiEventNames::Input::FileDialogOpened, subscriptionScope)) {
        // Only the web process can make a shared ID for the element. Ask the process that is waiting for the answer
        // to the request, before that answer is sent below, so that it still knows which element is waiting for it.
        // FIXME: <https://webkit.org/b/336091> The event waits for this reply, so it is late when the web process
        // is busy, for example in an alert() that follows the click(). The web process could send the handle with the
        // request instead, if it knew that a session is subscribed to the event.
        process->sendWithAsyncReply(Messages::WebAutomationSessionProxy::NodeHandleForActiveFileChooser { page.webPageIDInProcess(*process), frame.frameID() }, [weakThis = WeakPtr { *this }, subscriptionScope = WTF::move(subscriptionScope), frameID = frame.frameID(), context = effectiveHandleForWebFrameProxy(frame), userContext = m_bidiProcessor->browserAgent().userContextForPage(page), multiple = parameters.allowMultipleFiles()](std::optional<String>&& nodeHandle) {
            // No reply means the message was cancelled, for example because the web process is gone.
            RefPtr protectedThis = weakThis;
            if (!protectedThis || !nodeHandle)
                return;

            // The frame may have been removed while the web process answered, and then the client was already told that its context is gone.
            RefPtr frame = WebFrameProxy::webFrame(frameID);
            if (!frame || !frame->page())
                return;

            protectedThis->m_bidiProcessor->emitEventIfEnabled(BidiEventNames::Input::FileDialogOpened, subscriptionScope, [&] {
                // An empty handle means the web process no longer has an element to report for the request.
                RefPtr<JSON::Object> element;
                if (!nodeHandle->isEmpty()) {
                    element = JSON::Object::create();
                    element->setString("sharedId"_s, nodeHandle->impl());
                }
                protectedThis->m_bidiProcessor->inputDomainNotifier().fileDialogOpened(context, userContext, WTF::move(element), multiple);
            });
        });
    }
#else
    UNUSED_PARAM(frame);
#endif

    String browsingContextHandle = handleForWebPageProxy(page);
    if (filesToSelect.isEmpty()) {
        resultListener.cancel();
        m_domainNotifier->fileChooserDismissed(browsingContextHandle, true, { });
        return;
    }

    if (filesToSelect.size() > 1 && !parameters.allowMultipleFiles()) {
        resultListener.cancel();
        m_domainNotifier->fileChooserDismissed(browsingContextHandle, true, { });
        return;
    }

    HashSet<String> allowedMIMETypes;
    auto acceptMIMETypes = parameters.acceptMIMETypes();
    for (RefPtr type : acceptMIMETypes->elementsOfType<API::String>())
        allowedMIMETypes.add(type->string());

    HashSet<String> allowedFileExtensions;
    auto acceptFileExtensions = parameters.acceptFileExtensions();
    for (RefPtr type : acceptFileExtensions->elementsOfType<API::String>()) {
        // WebCore vends extensions with leading periods. Strip these to simplify matching later.
        String extension = type->string();
        ASSERT(extension.codeUnitAt(0) == '.');
        allowedFileExtensions.add(extension.substring(1));
    }

    // Per §14.3.10.5 in the W3C spec, if at least one file cannot be accepted, the command should fail.
    Borrow borrowedFilesToSelect = filesToSelect;
    for (const String& filename : borrowedFilesToSelect) {
        if (!fileCanBeAcceptedForUpload(filename, allowedMIMETypes, allowedFileExtensions)) {
            resultListener.cancel();
            m_domainNotifier->fileChooserDismissed(browsingContextHandle, true, { });
            return;
        }
    }

    // Copy the file list we used before calling out to the open panel listener.
    Ref<JSON::ArrayOf<String>> selectedFiles = JSON::ArrayOf<String>::create();
    for (const String& filename : borrowedFilesToSelect)
        selectedFiles->addItem(filename.impl());

    resultListener.chooseFiles(borrowedFilesToSelect);

    m_domainNotifier->fileChooserDismissed(browsingContextHandle, false, WTF::move(selectedFiles));
}

void WebAutomationSession::evaluateJavaScriptFunction(const Inspector::Protocol::Automation::BrowsingContextHandle& browsingContextHandle, const Inspector::Protocol::Automation::FrameHandle& frameHandle, const String& function, Ref<JSON::Array>&& argumentsMoveIn, std::optional<bool>&& expectsImplicitCallbackArgument, std::optional<bool>&& forceUserGesture, std::optional<double>&& callbackTimeout, Inspector::CommandCallback<String>&& callback)
{
    const Ref arguments = WTF::move(argumentsMoveIn);
    auto page = webPageProxyForHandle(browsingContextHandle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    bool frameNotFound = false;
    auto frameID = webFrameIDForHandle(frameHandle, frameNotFound);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(frameNotFound, WindowNotFound);

    auto argumentsVector = WTF::map(arguments.get(), [](auto& argument) -> String {
        return argument->asString();
    });

    uint64_t callbackID = m_nextEvaluateJavaScriptCallbackID++;
    m_evaluateJavaScriptFunctionCallbacks.set(callbackID, WTF::move(callback));

    page->sendWithAsyncReplyToProcessContainingFrameWithoutDestinationIdentifier(frameID, Messages::WebAutomationSessionProxy::EvaluateJavaScriptFunction(page->webPageIDInProcessForFrame(frameID), frameID, function, argumentsVector, expectsImplicitCallbackArgument.value_or(false), forceUserGesture.value_or(false), WTF::move(callbackTimeout)), CompletionHandler<void(String&&, String&&)> { [protectedThis = Ref { *this }, callbackID](String&& result, String&& errorType) {
        auto callback = protectedThis->m_evaluateJavaScriptFunctionCallbacks.take(callbackID);
        if (!callback)
            return;

        if (!errorType.isEmpty()) {
            callback(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_MESSAGE_AND_DETAILS(errorType, result)));
            return;
        }

        callback(result);
    } });
}

void WebAutomationSession::resolveChildFrameHandle(const Inspector::Protocol::Automation::BrowsingContextHandle& browsingContextHandle, const Inspector::Protocol::Automation::FrameHandle& frameHandle, std::optional<int>&& optionalOrdinal, const String& optionalName, const Inspector::Protocol::Automation::NodeHandle& optionalNodeHandle, CommandCallback<String>&& callback)
{
    bool hasNoChildFrameSpecifier = !optionalOrdinal && !optionalName && !optionalNodeHandle;
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(hasNoChildFrameSpecifier, MissingParameter, "Command must specify a child frame by ordinal, name, or element handle."_s);

    auto page = webPageProxyForHandle(browsingContextHandle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    bool frameNotFound = false;
    auto frameID = webFrameIDForHandle(frameHandle, frameNotFound);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(frameNotFound, WindowNotFound);

    WTF::CompletionHandler<void(std::optional<String>&&, std::optional<FrameIdentifier>&&)> completionHandler = [this, protectedThis = Ref { *this }, callback = WTF::move(callback)](std::optional<String>&& optionalError, std::optional<FrameIdentifier>&& frameID) mutable {
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF_SET(optionalError);

        callback(handleForWebFrameID(frameID));
    };

    if (!!optionalNodeHandle) {
        page->sendWithAsyncReplyToProcessContainingFrameWithoutDestinationIdentifier(frameID, Messages::WebAutomationSessionProxy::ResolveChildFrameWithNodeHandle(page->webPageIDInProcessForFrame(frameID), frameID, optionalNodeHandle), WTF::move(completionHandler));
        return;
    }

    if (!!optionalName) {
        page->sendWithAsyncReplyToProcessContainingFrameWithoutDestinationIdentifier(frameID, Messages::WebAutomationSessionProxy::ResolveChildFrameWithName(page->webPageIDInProcessForFrame(frameID), frameID, optionalName), WTF::move(completionHandler));
        return;
    }

    if (optionalOrdinal) {
        page->sendWithAsyncReplyToProcessContainingFrameWithoutDestinationIdentifier(frameID, Messages::WebAutomationSessionProxy::ResolveChildFrameWithOrdinal(page->webPageIDInProcessForFrame(frameID), frameID, *optionalOrdinal), WTF::move(completionHandler));
        return;
    }

    ASSERT_NOT_REACHED();
}

void WebAutomationSession::resolveParentFrameHandle(const Inspector::Protocol::Automation::BrowsingContextHandle& browsingContextHandle, const Inspector::Protocol::Automation::FrameHandle& frameHandle, CommandCallback<String>&& callback)
{
    auto page = webPageProxyForHandle(browsingContextHandle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    bool frameNotFound = false;
    auto frameID = webFrameIDForHandle(frameHandle, frameNotFound);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(frameNotFound, WindowNotFound);

    WTF::CompletionHandler<void(std::optional<String>&&, std::optional<FrameIdentifier>&&)> completionHandler = [this, protectedThis = Ref { *this }, callback = WTF::move(callback)](std::optional<String>&& optionalError, std::optional<FrameIdentifier>&& frameID) mutable {
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF_SET(optionalError);

        callback(handleForWebFrameID(frameID));
    };

    page->sendWithAsyncReplyToProcessContainingFrameWithoutDestinationIdentifier(frameID, Messages::WebAutomationSessionProxy::ResolveParentFrame(page->webPageIDInProcessForFrame(frameID), frameID), WTF::move(completionHandler));
}

NODELETE static std::optional<CoordinateSystem> protocolStringToCoordinateSystem(Inspector::Protocol::Automation::CoordinateSystem coordinateSystem)
{
    switch (coordinateSystem) {
    case Inspector::Protocol::Automation::CoordinateSystem::Page:
        return CoordinateSystem::Page;

    case Inspector::Protocol::Automation::CoordinateSystem::Viewport:
    case Inspector::Protocol::Automation::CoordinateSystem::LayoutViewport:
        return CoordinateSystem::LayoutViewport;
    }

    ASSERT_NOT_REACHED();
    return std::nullopt;
}

// For an element in an out-of-process iframe, WebAutomationSessionProxy::computeElementLayout()
// reaches main frame coordinates using ancestor frame geometry that other processes sync to it
// during their rendering updates. A scroll or layout in an ancestor that hasn't been through a
// rendering update yet would be missed, and the reported point would not match what the main
// frame's process hit tests when the click is dispatched. Force a presentation update in every
// process first. Each one broadcasts its geometry before acknowledging the update, so the frame's
// process receives it ahead of ComputeElementLayout.
static void sendComputeElementLayout(WebPageProxy& page, std::optional<WebCore::FrameIdentifier> frameID, const Inspector::Protocol::Automation::NodeHandle& nodeHandle, bool scrollIntoViewIfNeeded, CoordinateSystem coordinateSystem, NodeHandleKind nodeHandleKind, WTF::CompletionHandler<void(std::optional<String>&&, WebCore::FloatRect&&, std::optional<WebCore::IntPoint>&&, bool)>&& completionHandler)
{
    auto send = [page = protect(page), frameID, nodeHandle, scrollIntoViewIfNeeded, coordinateSystem, nodeHandleKind, completionHandler = WTF::move(completionHandler)] mutable {
        page->sendWithAsyncReplyToProcessContainingFrameWithoutDestinationIdentifier(frameID, Messages::WebAutomationSessionProxy::ComputeElementLayout(page->webPageIDInProcessForFrame(frameID), frameID, nodeHandle, scrollIntoViewIfNeeded, coordinateSystem, nodeHandleKind == NodeHandleKind::SharedReference), WTF::move(completionHandler));
    };

    RefPtr frame = WebFrameProxy::webFrame(frameID);
    if (!frame || frame->rootFrame()->isMainFrame())
        return send();

    page.callAfterNextPresentationUpdate(WTF::move(send));
}

void WebAutomationSession::computeElementLayout(const Inspector::Protocol::Automation::BrowsingContextHandle& browsingContextHandle, const Inspector::Protocol::Automation::FrameHandle& frameHandle, const Inspector::Protocol::Automation::NodeHandle& nodeHandle, std::optional<bool>&& optionalScrollIntoViewIfNeeded, Inspector::Protocol::Automation::CoordinateSystem coordinateSystemValue, CommandCallbackOf<Ref<Inspector::Protocol::Automation::Rect>, RefPtr<Inspector::Protocol::Automation::Point>, bool>&& callback)
{
    auto page = webPageProxyForHandle(browsingContextHandle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    bool frameNotFound = false;
    auto frameID = webFrameIDForHandle(frameHandle, frameNotFound);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(frameNotFound, WindowNotFound);

    std::optional<CoordinateSystem> coordinateSystem = protocolStringToCoordinateSystem(coordinateSystemValue);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!coordinateSystem, InvalidParameter, "The parameter 'coordinateSystem' is invalid."_s);

    WTF::CompletionHandler<void(std::optional<String>&&, WebCore::FloatRect&&, std::optional<WebCore::IntPoint>&&, bool)> completionHandler = [callback = WTF::move(callback)](std::optional<String> optionalError, WebCore::FloatRect rect, std::optional<WebCore::IntPoint> inViewCenterPoint, bool isObscured) mutable {
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF_SET(optionalError);

        auto originObject = Inspector::Protocol::Automation::Point::create()
            .setX(rect.x())
            .setY(rect.y())
            .release();

        auto sizeObject = Inspector::Protocol::Automation::Size::create()
            .setWidth(rect.width())
            .setHeight(rect.height())
            .release();

        auto rectObject = Inspector::Protocol::Automation::Rect::create()
            .setOrigin(WTF::move(originObject))
            .setSize(WTF::move(sizeObject))
            .release();

        if (!inViewCenterPoint) {
            callback({ { WTF::move(rectObject), nullptr, isObscured } });
            return;
        }

        auto inViewCenterPointObject = Inspector::Protocol::Automation::Point::create()
            .setX(inViewCenterPoint.value().x())
            .setY(inViewCenterPoint.value().y())
            .release();

        callback({ { WTF::move(rectObject), WTF::move(inViewCenterPointObject), isObscured } });
    };

    bool scrollIntoViewIfNeeded = optionalScrollIntoViewIfNeeded && *optionalScrollIntoViewIfNeeded;
    sendComputeElementLayout(*page, frameID, nodeHandle, scrollIntoViewIfNeeded, *coordinateSystem, NodeHandleKind::WebElementReference, WTF::move(completionHandler));
}

void WebAutomationSession::getComputedRole(const Inspector::Protocol::Automation::BrowsingContextHandle& browsingContextHandle, const Inspector::Protocol::Automation::FrameHandle& frameHandle, const Inspector::Protocol::Automation::NodeHandle& nodeHandle, CommandCallback<String>&& callback)
{
    auto page = webPageProxyForHandle(browsingContextHandle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    bool frameNotFound = false;
    auto frameID = webFrameIDForHandle(frameHandle, frameNotFound);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(frameNotFound, WindowNotFound);

    WTF::CompletionHandler<void(std::optional<String>&&, std::optional<String>&&)> completionHandler = [callback = WTF::move(callback)](std::optional<String>&& optionalError, std::optional<String>&& role) mutable {
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF_SET(optionalError);

        callback(*role);
    };

    page->sendWithAsyncReplyToProcessContainingFrameWithoutDestinationIdentifier(frameID, Messages::WebAutomationSessionProxy::GetComputedRole(page->webPageIDInProcessForFrame(frameID), frameID, nodeHandle), WTF::move(completionHandler));
}

void WebAutomationSession::consumeUserActivation(const Inspector::Protocol::Automation::BrowsingContextHandle& browsingContextHandle, const Inspector::Protocol::Automation::FrameHandle& frameHandle, CommandCallback<bool>&& callback)
{
    auto page = webPageProxyForHandle(browsingContextHandle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    bool frameNotFound = false;
    auto frameID = webFrameIDForHandle(frameHandle, frameNotFound);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(frameNotFound, WindowNotFound);

    WTF::CompletionHandler<void(std::optional<String>&&, bool)> completionHandler = [callback = WTF::move(callback)](std::optional<String>&& optionalError, bool didConsume) mutable {
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF_SET(optionalError);

        callback(didConsume);
    };

    page->sendWithAsyncReplyToProcessContainingFrameWithoutDestinationIdentifier(frameID, Messages::WebAutomationSessionProxy::ConsumeUserActivation { page->webPageIDInProcessForFrame(frameID), frameID }, WTF::move(completionHandler));
}

void WebAutomationSession::getComputedLabel(const Inspector::Protocol::Automation::BrowsingContextHandle& browsingContextHandle, const Inspector::Protocol::Automation::FrameHandle& frameHandle, const Inspector::Protocol::Automation::NodeHandle& nodeHandle, CommandCallback<String>&& callback)
{
    auto page = webPageProxyForHandle(browsingContextHandle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    bool frameNotFound = false;
    auto frameID = webFrameIDForHandle(frameHandle, frameNotFound);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(frameNotFound, WindowNotFound);

    WTF::CompletionHandler<void(std::optional<String>&&, std::optional<String>&&)> completionHandler = [callback = WTF::move(callback)](std::optional<String>&& optionalError, std::optional<String>&& label) mutable {
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF_SET(optionalError);

        callback(*label);
    };

    page->sendWithAsyncReplyToProcessContainingFrameWithoutDestinationIdentifier(frameID, Messages::WebAutomationSessionProxy::GetComputedLabel(page->webPageIDInProcessForFrame(frameID), frameID, nodeHandle), WTF::move(completionHandler));
}

void WebAutomationSession::selectOptionElement(const Inspector::Protocol::Automation::BrowsingContextHandle& browsingContextHandle, const Inspector::Protocol::Automation::FrameHandle& frameHandle, const Inspector::Protocol::Automation::NodeHandle& nodeHandle, CommandCallback<void>&& callback)
{
    auto page = webPageProxyForHandle(browsingContextHandle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    bool frameNotFound = false;
    auto frameID = webFrameIDForHandle(frameHandle, frameNotFound);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(frameNotFound, WindowNotFound);

    WTF::CompletionHandler<void(std::optional<String>&&)> completionHandler = [callback = WTF::move(callback)](std::optional<String>&& optionalError) mutable {
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF_SET(optionalError);

        callback({ });
    };

    page->sendWithAsyncReplyToProcessContainingFrameWithoutDestinationIdentifier(frameID, Messages::WebAutomationSessionProxy::SelectOptionElement(page->webPageIDInProcessForFrame(frameID), frameID, nodeHandle), WTF::move(completionHandler));
}

CommandResult<bool> WebAutomationSession::isShowingJavaScriptDialog(const Inspector::Protocol::Automation::BrowsingContextHandle& browsingContextHandle)
{
    ASSERT(m_client);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!m_client, InternalError);

    auto page = webPageProxyForHandle(browsingContextHandle);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    return m_client->isShowingJavaScriptDialogOnPage(*this, *page);
}

CommandResult<Inspector::Protocol::Automation::JavaScriptDialogType> WebAutomationSession::typeOfCurrentJavaScriptDialog(const Inspector::Protocol::Automation::BrowsingContextHandle& browsingContextHandle)
{
    ASSERT(m_client);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!m_client, InternalError);

    auto page = webPageProxyForHandle(browsingContextHandle);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    bool isShowingJavaScriptDialog = m_client->isShowingJavaScriptDialogOnPage(*this, *page);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!isShowingJavaScriptDialog, NoJavaScriptDialog);

    auto apiDialogType = m_client->typeOfCurrentJavaScriptDialogOnPage(*this, *page);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!apiDialogType, InternalError);

    switch (*apiDialogType) {
    case API::AutomationSessionClient::JavaScriptDialogType::Alert:
        return Inspector::Protocol::Automation::JavaScriptDialogType::Alert;
    case API::AutomationSessionClient::JavaScriptDialogType::Confirm:
        return Inspector::Protocol::Automation::JavaScriptDialogType::Confirm;
    case API::AutomationSessionClient::JavaScriptDialogType::Prompt:
        return Inspector::Protocol::Automation::JavaScriptDialogType::Prompt;
    case API::AutomationSessionClient::JavaScriptDialogType::BeforeUnloadConfirm:
        return Inspector::Protocol::Automation::JavaScriptDialogType::Beforeunload;
    }

    RELEASE_ASSERT_NOT_REACHED();
    return Inspector::Protocol::Automation::JavaScriptDialogType::Alert;
}

CommandResult<void> WebAutomationSession::dismissCurrentJavaScriptDialog(const Inspector::Protocol::Automation::BrowsingContextHandle& browsingContextHandle)
{
    ASSERT(m_client);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!m_client, InternalError);

    auto page = webPageProxyForHandle(browsingContextHandle);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    bool isShowingJavaScriptDialog = m_client->isShowingJavaScriptDialogOnPage(*this, *page);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!isShowingJavaScriptDialog, NoJavaScriptDialog);

#if ENABLE(WEBDRIVER_BIDI)
    auto apiDialogType = m_client->typeOfCurrentJavaScriptDialogOnPage(*this, *page);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!apiDialogType, InternalError);

    m_bidiProcessor->emitEventIfEnabled(BidiEventNames::BrowsingContext::UserPromptClosed, { handleForWebPageProxy(*page) }, [&] {
        m_bidiProcessor->browsingContextDomainNotifier().userPromptClosed(handleForWebPageProxy(*page), toProtocolUserPromptType(apiDialogType.value()), false, m_client->userInputOfCurrentJavaScriptDialogOnPage(*this, *page).value_or(emptyString()), bidiUserContextForPage(*page));
    });
#endif
    m_client->dismissCurrentJavaScriptDialogOnPage(*this, *page);

    return { };
}

CommandResult<void> WebAutomationSession::acceptCurrentJavaScriptDialog(const Inspector::Protocol::Automation::BrowsingContextHandle& browsingContextHandle)
{
    ASSERT(m_client);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!m_client, InternalError);

    auto page = webPageProxyForHandle(browsingContextHandle);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    bool isShowingJavaScriptDialog = m_client->isShowingJavaScriptDialogOnPage(*this, *page);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!isShowingJavaScriptDialog, NoJavaScriptDialog);

#if ENABLE(WEBDRIVER_BIDI)
    auto apiDialogType = m_client->typeOfCurrentJavaScriptDialogOnPage(*this, *page);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!apiDialogType, InternalError);

    m_bidiProcessor->emitEventIfEnabled(BidiEventNames::BrowsingContext::UserPromptClosed, { handleForWebPageProxy(*page) }, [&] {
        m_bidiProcessor->browsingContextDomainNotifier().userPromptClosed(handleForWebPageProxy(*page), toProtocolUserPromptType(apiDialogType.value()), true, m_client->userInputOfCurrentJavaScriptDialogOnPage(*this, *page).value_or(emptyString()), bidiUserContextForPage(*page));
    });
#endif

    m_client->acceptCurrentJavaScriptDialogOnPage(*this, *page);

    return { };
}

CommandResult<String> WebAutomationSession::messageOfCurrentJavaScriptDialog(const Inspector::Protocol::Automation::BrowsingContextHandle& browsingContextHandle)
{
    ASSERT(m_client);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!m_client, InternalError);

    auto page = webPageProxyForHandle(browsingContextHandle);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    bool isShowingJavaScriptDialog = m_client->isShowingJavaScriptDialogOnPage(*this, *page);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!isShowingJavaScriptDialog, NoJavaScriptDialog);

    return m_client->messageOfCurrentJavaScriptDialogOnPage(*this, *page).value_or(emptyString());
}

CommandResult<void> WebAutomationSession::setUserInputForCurrentJavaScriptPrompt(const Inspector::Protocol::Automation::BrowsingContextHandle& browsingContextHandle, const String& promptValue)
{
    ASSERT(m_client);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!m_client, InternalError);

    auto page = webPageProxyForHandle(browsingContextHandle);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    bool isShowingJavaScriptDialog = m_client->isShowingJavaScriptDialogOnPage(*this, *page);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!isShowingJavaScriptDialog, NoJavaScriptDialog);

    // §18.4 Send Alert Text.
    // https://w3c.github.io/webdriver/webdriver-spec.html#send-alert-text
    // 3. Run the substeps of the first matching current user prompt:
    auto scriptDialogType = m_client->typeOfCurrentJavaScriptDialogOnPage(*this, *page);
    ASSERT(scriptDialogType);
    switch (scriptDialogType.value()) {
    case API::AutomationSessionClient::JavaScriptDialogType::Alert:
    case API::AutomationSessionClient::JavaScriptDialogType::Confirm:
        // Return error with error code element not interactable.
        SYNC_FAIL_WITH_PREDEFINED_ERROR(ElementNotInteractable);
    case API::AutomationSessionClient::JavaScriptDialogType::Prompt:
        // Do nothing.
        break;
    case API::AutomationSessionClient::JavaScriptDialogType::BeforeUnloadConfirm:
        // Return error with error code unsupported operation.
        SYNC_FAIL_WITH_PREDEFINED_ERROR(NotImplemented);
    }

    m_client->setUserInputForCurrentJavaScriptPromptOnPage(*this, *page, promptValue);

    return { };
}

CommandResult<void> WebAutomationSession::setFilesToSelectForFileUpload(const Inspector::Protocol::Automation::BrowsingContextHandle& browsingContextHandle, Ref<JSON::Array>&& filenames, RefPtr<JSON::Array>&& fileContents)
{
    Vector<String> newFileList(ReserveCapacityTag { }, filenames->length());

    bool mismatchedFileLengthsDetected = fileContents && fileContents->length() != filenames->length();
    SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(mismatchedFileLengthsDetected, InternalError, "The parameters 'filenames' and 'fileContents' must have equal length."_s);

    for (size_t i = 0; i < filenames->length(); ++i) {
        String filename = filenames->get(i)->asString();
        SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!filename, InternalError, "The parameter 'filenames' contains a non-string value."_s);

        if (!fileContents) {
            newFileList.append(filename);
            continue;
        }

        String fileData = fileContents->get(i)->asString();
        SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!fileData, InternalError, "The parameter 'fileContents' contains a non-string value."_s);

        std::optional<String> localFilePath = platformGenerateLocalFilePathForRemoteFile(filename, fileData);
        SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!localFilePath, InternalError, "The remote file could not be saved to a local temporary directory."_s);

        newFileList.append(localFilePath.value());
    }

    m_filesToSelectForFileUpload.swap(newFileList);

    return { };
}

static void grantFilesToProcess(WebPageProxy& page, WebProcessProxy& process, const Vector<String>& paths, ASCIILiteral logLabel, CompletionHandler<void()>&& completionHandler)
{
    for (auto& path : borrow(paths))
        process.addPreviouslyApprovedFileURL(URL::fileURLWithFileSystemPath(path));
#if ENABLE(SANDBOX_EXTENSIONS)
    auto sandboxExtensionHandles = SandboxExtension::createReadOnlyHandlesForFiles(logLabel, paths);
    process.send(Messages::WebPage::ExtendSandboxForFilesFromOpenPanel(WTF::move(sandboxExtensionHandles)), page.webPageIDInProcess(process));
#else
    UNUSED_PARAM(logLabel);
#endif
    protect(protect(page.websiteDataStore())->networkProcess())->sendWithAsyncReply(Messages::NetworkProcess::AllowFilesAccessFromWebProcess(process.coreProcessIdentifier(), paths), WTF::move(completionHandler));
}

void WebAutomationSession::setFilesForInputFileUpload(const Inspector::Protocol::Automation::BrowsingContextHandle& browsingContextHandle, const Inspector::Protocol::Automation::FrameHandle& frameHandle, const Inspector::Protocol::Automation::NodeHandle& nodeHandle, Ref<JSON::Array>&& filenames, CommandCallback<void>&& callback)
{
    auto page = webPageProxyForHandle(browsingContextHandle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    bool frameNotFound = false;
    auto frameID = webFrameIDForHandle(frameHandle, frameNotFound);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(frameNotFound, WindowNotFound);
    Vector<String> newFileList(ReserveCapacityTag { }, filenames->length());
    for (size_t i = 0; i < filenames->length(); ++i) {
        String filename = filenames->get(i)->asString();
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!filename, InternalError, "The parameter 'filenames' contains a non-string value."_s);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!FileSystem::fileExists(filename.impl()), InvalidParameter, "The parameter 'filenames' contains a file that doesn't exist."_s);

        newFileList.append(FileSystem::realPath(filename.impl()));
    }

    Ref process = page->processContainingFrame(frameID);
    auto pageID = page->webPageIDInProcess(process);
    auto setFiles = [process, pageID, frameID, nodeHandle, fileList = newFileList, callback = WTF::move(callback)] mutable {
        CompletionHandler<void(std::optional<String>&&)> completionHandler = [callback = WTF::move(callback)](std::optional<String>&& optionalError) mutable {
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF_SET(optionalError);

            callback({ });
        };

        process->sendWithAsyncReply(Messages::WebAutomationSessionProxy::SetFilesForInputFileUpload(pageID, frameID, nodeHandle, WTF::move(fileList)), WTF::move(completionHandler));
    };
    grantFilesToProcess(*page, process, newFileList, "WebAutomationSession::setFilesForInputFileUpload"_s, WTF::move(setFiles));
}

#if ENABLE(WEBDRIVER_BIDI)
void WebAutomationSession::setFilesForBidi(const String& pageHandle, const String& frameHandle, const String& nodeHandle, Vector<String>&& paths, AutomationCompletionHandler&& callback)
{
    RefPtr page = webPageProxyForHandle(pageHandle);
    if (!page) {
        callback(AUTOMATION_COMMAND_ERROR_WITH_NAME(FrameNotFound));
        return;
    }

    bool frameNotFound = false;
    auto frameID = webFrameIDForHandle(frameHandle, frameNotFound);
    if (frameNotFound) {
        callback(AUTOMATION_COMMAND_ERROR_WITH_NAME(FrameNotFound));
        return;
    }

    Ref process = page->processContainingFrame(frameID);
    auto pageID = page->webPageIDInProcess(process);
    uint64_t fileCount = paths.size();
    process->sendWithAsyncReply(Messages::WebAutomationSessionProxy::ValidateFileInputForBidi(pageID, frameID, nodeHandle, fileCount), [weakPage = WeakPtr { *page }, process, pageID, frameID, nodeHandle, paths = WTF::move(paths), callback = WTF::move(callback)](std::expected<void, String>&& result) mutable {
        if (!result) {
            callback(AUTOMATION_COMMAND_ERROR_WITH_MESSAGE(result.error()));
            return;
        }

        // https://w3c.github.io/webdriver-bidi/#command-input-setFiles
        Vector<String> resolvedPaths(ReserveCapacityTag { }, paths.size());
        for (auto& path : borrow(paths)) {
            if (!FileSystem::fileExists(path.impl())) {
                callback(AUTOMATION_COMMAND_ERROR_WITH_NAME_AND_MESSAGE(NotImplemented, "'files' contains a file that doesn't exist"_s));
                return;
            }
            resolvedPaths.append(FileSystem::realPath(path.impl()));
        }

        RefPtr page = weakPage;
        if (!page || page->isClosed()) {
            callback(AUTOMATION_COMMAND_ERROR_WITH_NAME(FrameNotFound));
            return;
        }

        auto setFiles = [process, pageID, frameID, nodeHandle, paths = resolvedPaths, callback = WTF::move(callback)] mutable {
            CompletionHandler<void(std::expected<void, String>&&)> completionHandler = [callback = WTF::move(callback)](std::expected<void, String>&& result) mutable {
                if (!result) {
                    callback(AUTOMATION_COMMAND_ERROR_WITH_MESSAGE(result.error()));
                    return;
                }

                callback(std::nullopt);
            };

            process->sendWithAsyncReply(Messages::WebAutomationSessionProxy::SetFilesForBidi(pageID, frameID, nodeHandle, WTF::move(paths)), WTF::move(completionHandler));
        };
        grantFilesToProcess(*page, process, resolvedPaths, "WebAutomationSession::setFilesForBidi"_s, WTF::move(setFiles));
    });
}
#endif

NODELETE static inline Inspector::Protocol::Automation::CookieSameSitePolicy toProtocolSameSitePolicy(WebCore::Cookie::SameSitePolicy policy)
{
    switch (policy) {
    case WebCore::Cookie::SameSitePolicy::None:
        return Inspector::Protocol::Automation::CookieSameSitePolicy::None;
    case WebCore::Cookie::SameSitePolicy::Lax:
        return Inspector::Protocol::Automation::CookieSameSitePolicy::Lax;
    case WebCore::Cookie::SameSitePolicy::Strict:
        return Inspector::Protocol::Automation::CookieSameSitePolicy::Strict;
    }
    RELEASE_ASSERT_NOT_REACHED();
}

NODELETE static inline WebCore::Cookie::SameSitePolicy toWebCoreSameSitePolicy(Inspector::Protocol::Automation::CookieSameSitePolicy policy)
{
    switch (policy) {
    case Inspector::Protocol::Automation::CookieSameSitePolicy::None:
        return WebCore::Cookie::SameSitePolicy::None;
    case Inspector::Protocol::Automation::CookieSameSitePolicy::Lax:
        return WebCore::Cookie::SameSitePolicy::Lax;
    case Inspector::Protocol::Automation::CookieSameSitePolicy::Strict:
        return WebCore::Cookie::SameSitePolicy::Strict;
    }
    RELEASE_ASSERT_NOT_REACHED();
}

static Ref<Inspector::Protocol::Automation::Cookie> buildObjectForCookie(const WebCore::Cookie& cookie)
{
    return Inspector::Protocol::Automation::Cookie::create()
        .setName(cookie.name)
        .setValue(cookie.value)
        .setDomain(cookie.domain)
        .setPath(cookie.path)
        .setExpires(cookie.expires ? *cookie.expires / 1000 : 0)
        .setSize((cookie.name.length() + cookie.value.length()))
        .setHttpOnly(cookie.httpOnly)
        .setSecure(cookie.secure)
        .setSession(cookie.session)
        .setSameSite(toProtocolSameSitePolicy(cookie.sameSite))
        .release();
}

static Ref<JSON::ArrayOf<Inspector::Protocol::Automation::Cookie>> buildArrayForCookies(Vector<WebCore::Cookie>& cookiesList)
{
    auto cookies = JSON::ArrayOf<Inspector::Protocol::Automation::Cookie>::create();

    for (const auto& cookie : borrow(cookiesList))
        cookies->addItem(buildObjectForCookie(cookie));

    return cookies;
}

void WebAutomationSession::getAllCookies(const Inspector::Protocol::Automation::BrowsingContextHandle& browsingContextHandle, CommandCallback<Ref<JSON::ArrayOf<Inspector::Protocol::Automation::Cookie>>>&& callback)
{
    auto page = webPageProxyForHandle(browsingContextHandle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    WTF::CompletionHandler<void(std::optional<String>, Vector<WebCore::Cookie>)> completionHandler = [callback = WTF::move(callback)](std::optional<String> optionalError, Vector<WebCore::Cookie> cookies) mutable {
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF_SET(optionalError);

        callback(buildArrayForCookies(cookies));
    };

    protect(page->legacyMainFrameProcess())->sendWithAsyncReply(Messages::WebAutomationSessionProxy::GetCookiesForFrame(page->webPageIDInMainFrameProcess(), std::nullopt), WTF::move(completionHandler));
}

void WebAutomationSession::deleteSingleCookie(const Inspector::Protocol::Automation::BrowsingContextHandle& browsingContextHandle, const String& cookieName, CommandCallback<void>&& callback)
{
    auto page = webPageProxyForHandle(browsingContextHandle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    WTF::CompletionHandler<void(std::optional<String>)> completionHandler = [callback = WTF::move(callback)](std::optional<String> optionalError) mutable {
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF_SET(optionalError);

        callback({ });
    };

    protect(page->legacyMainFrameProcess())->sendWithAsyncReply(Messages::WebAutomationSessionProxy::DeleteCookie(page->webPageIDInMainFrameProcess(), std::nullopt, cookieName), WTF::move(completionHandler));
}

static String domainByAddingDotPrefixIfNeeded(const String& domain)
{
    if (domain[0] != '.') {
        // RFC 2965: If an explicitly specified value does not start with a dot, the user agent supplies a leading dot.
        // Assume that any host that ends with a digit is trying to be an IP address.
        if (!URL::hostIsIPAddress(domain))
            return makeString('.', domain);
    }
    
    return domain;
}
    
void WebAutomationSession::addSingleCookie(const Inspector::Protocol::Automation::BrowsingContextHandle& browsingContextHandle, Ref<JSON::Object>&& cookieObjectMoveIn, CommandCallback<void>&& callback)
{
    const Ref cookieObject = WTF::move(cookieObjectMoveIn);
    auto page = webPageProxyForHandle(browsingContextHandle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    auto& activeURL = activeOrInitialURL(*page);

    WebCore::Cookie cookie;

    cookie.name = cookieObject->getString("name"_s);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!cookie.name, MissingParameter, "The parameter 'name' was not found."_s);
    cookie.value = cookieObject->getString("value"_s);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!cookie.value, MissingParameter, "The parameter 'value' was not found."_s);

    String domain = cookieObject->getString("domain"_s);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!domain, MissingParameter, "The parameter 'domain' was not found."_s);

    // Inherit the domain/host from the main frame's URL if it is not explicitly set.
    if (domain.isEmpty())
        cookie.domain = activeURL.host().toString();
    else
        cookie.domain = domainByAddingDotPrefixIfNeeded(domain);

    cookie.path = cookieObject->getString("path"_s);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!cookie.path, MissingParameter, "The parameter 'path' was not found."_s);

    auto expires = cookieObject->getDouble("expires"_s);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!expires, MissingParameter, "The parameter 'expires' was not found."_s);
    cookie.expires = *expires * 1000.0;

    auto secure = cookieObject->getBoolean("secure"_s);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!secure, MissingParameter, "The parameter 'secure' was not found."_s);
    cookie.secure = *secure;

    auto session = cookieObject->getBoolean("session"_s);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!session, MissingParameter, "The parameter 'session' was not found."_s);
    cookie.session = *session;

    auto httpOnly = cookieObject->getBoolean("httpOnly"_s);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!httpOnly, MissingParameter, "The parameter 'httpOnly' was not found."_s);

    cookie.httpOnly = *httpOnly;

    String sameSite = cookieObject->getString("sameSite"_s);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!sameSite, MissingParameter, "The parameter 'sameSite' was not found."_s);

    auto parsedSameSite = Inspector::Protocol::AutomationHelpers::parseEnumValueFromString<Inspector::Protocol::Automation::CookieSameSitePolicy>(sameSite);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!parsedSameSite, InvalidParameter, "The parameter 'sameSite' has an unknown value."_s);
    cookie.sameSite = toWebCoreSameSitePolicy(*parsedSameSite);

    Ref cookieStore = protect(page->websiteDataStore())->cookieStore();
    cookieStore->setCookies({ cookie }, [callback = WTF::move(callback)]() {
        callback({ });
    });
}

void WebAutomationSession::deleteAllCookies(const Inspector::Protocol::Automation::BrowsingContextHandle& browsingContextHandle, CommandCallback<void>&& callback)
{
    RefPtr page = webPageProxyForHandle(browsingContextHandle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    auto& activeURL = activeOrInitialURL(*page);

    String host = activeURL.host().toString();
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(host.isNull(), WindowNotFound);

    // Wait for the cookies to actually be deleted before replying. Returning early
    // lets a client proceed while the deletion is still in flight, so cookies can
    // survive into whatever the client does next.
    Ref cookieStore = protect(page->websiteDataStore())->cookieStore();
    cookieStore->deleteCookiesForHostnames({ host, domainByAddingDotPrefixIfNeeded(host) }, [callback = WTF::move(callback)]() {
        callback({ });
    });
}

CommandResult<Ref<JSON::ArrayOf<Inspector::Protocol::Automation::SessionPermissionData>>> WebAutomationSession::getSessionPermissions()
{
    auto permissionsObjectArray = JSON::ArrayOf<Inspector::Protocol::Automation::SessionPermissionData>::create();
    auto getUserMediaPermissionObject = Inspector::Protocol::Automation::SessionPermissionData::create()
        .setPermission(Inspector::Protocol::Automation::SessionPermission::GetUserMedia)
        .setValue(m_permissionForGetUserMedia)
        .release();

    permissionsObjectArray->addItem(WTF::move(getUserMediaPermissionObject));
    return permissionsObjectArray;
}

CommandResult<void> WebAutomationSession::setSessionPermissions(Ref<JSON::Array>&& permissionsMoveIn)
{
    const Ref permissions = WTF::move(permissionsMoveIn);
    for (Ref value : permissions.get()) {
        auto permission = value->asObject();
        SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!permission, InvalidParameter, "The parameter 'permissions' is invalid."_s);

        String permissionName = permission->getString("permission"_s);
        SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!permissionName, InvalidParameter, "The parameter 'permission' is missing or invalid."_s);

        auto parsedPermissionName = Inspector::Protocol::AutomationHelpers::parseEnumValueFromString<Inspector::Protocol::Automation::SessionPermission>(permissionName);
        SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!parsedPermissionName, InvalidParameter, "The parameter 'permission' has an unknown value."_s);

        auto permissionValue = permission->getBoolean("value"_s);
        SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!permissionValue, InvalidParameter, "The parameter 'value' is missing or invalid."_s);

        switch (parsedPermissionName.value()) {
        case Inspector::Protocol::Automation::SessionPermission::GetUserMedia:
            m_permissionForGetUserMedia = *permissionValue;
            break;
        }
    }

    return { };
}

#if ENABLE(WEB_AUTHN) && PLATFORM(COCOA)
NODELETE static WebCore::AuthenticatorTransport toAuthenticatorTransport(Inspector::Protocol::Automation::AuthenticatorTransport transport)
{
    switch (transport) {
    case Inspector::Protocol::Automation::AuthenticatorTransport::Usb:
        return WebCore::AuthenticatorTransport::Usb;
    case Inspector::Protocol::Automation::AuthenticatorTransport::Nfc:
        return WebCore::AuthenticatorTransport::Nfc;
    case Inspector::Protocol::Automation::AuthenticatorTransport::Ble:
        return WebCore::AuthenticatorTransport::Ble;
    case Inspector::Protocol::Automation::AuthenticatorTransport::Internal:
        return WebCore::AuthenticatorTransport::Internal;
    default:
        ASSERT_NOT_REACHED();
        return WebCore::AuthenticatorTransport::Internal;
    }
}
#endif // ENABLE(WEB_AUTHN) && PLATFORM(COCOA)

CommandResult<String /* authenticatorId */> WebAutomationSession::addVirtualAuthenticator(const String& browsingContextHandle, Ref<JSON::Object>&& authenticatorMoveIn)
{
#if ENABLE(WEB_AUTHN) && PLATFORM(COCOA)
    const Ref authenticator = WTF::move(authenticatorMoveIn);
    String protocol = authenticator->getString("protocol"_s);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!protocol, InvalidParameter, "The parameter 'protocol' is missing or invalid."_s);

    String transport = authenticator->getString("transport"_s);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!transport, InvalidParameter, "The parameter 'transport' is missing or invalid."_s);
    auto parsedTransport = Inspector::Protocol::AutomationHelpers::parseEnumValueFromString<Inspector::Protocol::Automation::AuthenticatorTransport>(transport);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!parsedTransport, InvalidParameter, "The parameter 'transport' has an unknown value."_s);

    auto hasResidentKey = authenticator->getBoolean("hasResidentKey"_s);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!hasResidentKey, InvalidParameter, "The parameter 'hasResidentKey' is missing or invalid."_s);

    auto hasUserVerification = authenticator->getBoolean("hasUserVerification"_s);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!hasUserVerification, InvalidParameter, "The parameter 'hasUserVerification' is missing or invalid."_s);

    auto isUserConsenting = authenticator->getBoolean("isUserConsenting"_s);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!isUserConsenting, InvalidParameter, "The parameter 'isUserConsenting' is missing or invalid."_s);

    auto isUserVerified = authenticator->getBoolean("isUserVerified"_s);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!isUserVerified, InvalidParameter, "The parameter 'isUserVerified' is missing or invalid."_s);

    auto page = webPageProxyForHandle(browsingContextHandle);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    return protect(protect(page->websiteDataStore())->virtualAuthenticatorManager())->createAuthenticator({
        .protocol = protocol,
        .transport = toAuthenticatorTransport(parsedTransport.value()),
        .hasResidentKey = *hasResidentKey,
        .hasUserVerification = *hasUserVerification,
        .isUserConsenting = *isUserConsenting,
        .isUserVerified = *isUserVerified,
    });
#else
    SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(NotImplemented, "This method is not yet implemented."_s);
#endif // ENABLE(WEB_AUTHN) && PLATFORM(COCOA)
}

CommandResult<void> WebAutomationSession::removeVirtualAuthenticator(const String& browsingContextHandle, const String& authenticatorId)
{
#if ENABLE(WEB_AUTHN) && PLATFORM(COCOA)
    auto page = webPageProxyForHandle(browsingContextHandle);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    bool success = protect(protect(page->websiteDataStore())->virtualAuthenticatorManager())->removeAuthenticator(authenticatorId);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!success, InvalidParameter, "No such authenticator exists."_s);

    return { };
#else
    SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(NotImplemented, "This method is not yet implemented."_s);
#endif // ENABLE(WEB_AUTHN) && PLATFORM(COCOA)
}

CommandResult<void> WebAutomationSession::addVirtualAuthenticatorCredential(const String& browsingContextHandle, const String& authenticatorId, Ref<JSON::Object>&& credential)
{
    SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(NotImplemented, "This method is not yet implemented."_s);
}

CommandResult<Ref<JSON::ArrayOf<Inspector::Protocol::Automation::VirtualAuthenticatorCredential>> /* credentials */> WebAutomationSession::getVirtualAuthenticatorCredentials(const String& browsingContextHandle, const String& authenticatorId)
{
    SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(NotImplemented, "This method is not yet implemented."_s);
}

CommandResult<void> WebAutomationSession::removeVirtualAuthenticatorCredential(const String& browsingContextHandle, const String& authenticatorId, const String& credentialId)
{
    SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(NotImplemented, "This method is not yet implemented."_s);
}

CommandResult<void> WebAutomationSession::removeAllVirtualAuthenticatorCredentials(const String& browsingContextHandle, const String& authenticatorId)
{
    SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(NotImplemented, "This method is not yet implemented."_s);
}

CommandResult<void> WebAutomationSession::setVirtualAuthenticatorUserVerified(const String& browsingContextHandle, const String& authenticatorId, bool isUserVerified)
{
    SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(NotImplemented, "This method is not yet implemented."_s);
}

#if ENABLE(WK_WEB_EXTENSIONS_IN_WEBDRIVER)
bool WebAutomationSession::canLoadWebExtension() const
{
    return m_client && m_client->canLoadWebExtension();
}

bool WebAutomationSession::canUnloadWebExtension() const
{
    return m_client && m_client->canUnloadWebExtension();
}

void WebAutomationSession::loadWebExtensionWithOptions(API::AutomationSessionWebExtensionResourceOptions options, const String& resource, CompletionHandler<void(const String&)>&& completionHandler)
{
    if (!m_client) {
        completionHandler(nullString());
        return;
    }

    m_client->loadWebExtensionWithOptions(*this, options, resource, WTF::move(completionHandler));
}

void WebAutomationSession::unloadWebExtensionWithIdentifier(const String& identifier, CompletionHandler<void(bool)>&& completionHandler)
{
    if (!m_client) {
        completionHandler(false);
        return;
    }

    m_client->unloadWebExtension(*this, identifier, WTF::move(completionHandler));
}

void WebAutomationSession::loadWebExtension(const Inspector::Protocol::Automation::WebExtensionResourceOptions resourceHint, const String& resource, CommandCallback<String>&& callback)
{
    ASSERT(m_client);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!m_client, InternalError, "The remote session could not load the web extension."_s);

    uint16_t options = 0;
    if (resourceHint == Inspector::Protocol::Automation::WebExtensionResourceOptions::Path)
        options |= API::AutomationSessionWebExtensionResourceOptionsPath;
    else if (resourceHint == Inspector::Protocol::Automation::WebExtensionResourceOptions::ArchivePath)
        options |= API::AutomationSessionWebExtensionResourceOptionsArchivePath;
    else
        options |= API::AutomationSessionWebExtensionResourceOptionsBase64;

    loadWebExtensionWithOptions(static_cast<API::AutomationSessionWebExtensionResourceOptions>(options), resource, [protectedThis = Ref { *this }, callback = WTF::move(callback)](const String& extensionId) {
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!extensionId, UnableToLoadExtension, "Failed to load web extension."_s);

        callback(extensionId);
    });
}

void WebAutomationSession::unloadWebExtension(const String& identifier, CommandCallback<void>&& callback)
{
    ASSERT(m_client);
    if (!m_client)
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(InternalError, "The remote session could not unload the web extension."_s);

    unloadWebExtensionWithIdentifier(identifier, [protectedThis = Ref { *this }, callback = WTF::move(callback)](const bool success) {
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!success, NoSuchExtension, "Failed to unload web extension because it could not be found."_s);

        callback({ });
    });
}

NODELETE static std::optional<Inspector::Protocol::Automation::WebExtensionPageType> webExtensionPageType(WebExtensionContext::WebViewPurpose purpose)
{
    switch (purpose) {
    case WebExtensionContext::WebViewPurpose::Background:
        return Inspector::Protocol::Automation::WebExtensionPageType::Background;
    case WebExtensionContext::WebViewPurpose::Popup:
        return Inspector::Protocol::Automation::WebExtensionPageType::Popup;
    case WebExtensionContext::WebViewPurpose::Sidebar:
        return Inspector::Protocol::Automation::WebExtensionPageType::Sidebar;
    case WebExtensionContext::WebViewPurpose::Tab:
        return Inspector::Protocol::Automation::WebExtensionPageType::Tab;
#if ENABLE(WK_WEB_EXTENSIONS_OFFSCREEN)
    case WebExtensionContext::WebViewPurpose::Offscreen:
        return Inspector::Protocol::Automation::WebExtensionPageType::Offscreen;
#endif
    case WebExtensionContext::WebViewPurpose::Any:
    case WebExtensionContext::WebViewPurpose::Inspector:
        return std::nullopt;
    }

    RELEASE_ASSERT_NOT_REACHED();
}

void WebAutomationSession::getWebExtensionPages(const String& identifier, CommandCallbackOf<String, Ref<JSON::ArrayOf<Inspector::Protocol::Automation::WebExtensionPage>>>&& callback)
{
    ASSERT(m_client);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!m_client, InternalError, "The remote session could not look up the web extension."_s);

    RefPtr extensionContext = m_client->webExtensionContextForIdentifier(*this, identifier);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!extensionContext || !extensionContext->isLoaded(), NoSuchExtension, "No loaded web extension has this identifier."_s);

    bool backgroundIsServiceWorker = protect(extensionContext->extension())->backgroundContentIsServiceWorker();
    auto replyWithPages = [protectedThis = Ref { *this }, extensionContext, backgroundIsServiceWorker, callback = WTF::move(callback)] mutable {
        auto pages = JSON::ArrayOf<Inspector::Protocol::Automation::WebExtensionPage>::create();

        extensionContext->enumerateExtensionPages([&](WebPageProxy& page, bool&) {
            auto purpose = extensionContext->purposeOfExtensionPage(page.identifier());
            if (!purpose || (*purpose == WebExtensionContext::WebViewPurpose::Background && backgroundIsServiceWorker))
                return;

            auto type = webExtensionPageType(*purpose);
            if (!type)
                return;

            protectedThis->m_webExtensionPageIdentifiers.add(page.identifier());

            pages->addItem(Inspector::Protocol::Automation::WebExtensionPage::create()
                .setHandle(protectedThis->handleForWebPageProxy(page))
                .setType(*type)
                .setUrl(activeOrInitialURL(page).string())
                .release());
        });

        callback({ { extensionContext->baseURL().string(), WTF::move(pages) } });
    };

    if (backgroundIsServiceWorker) {
        replyWithPages();
        return;
    }

    extensionContext->wakeUpBackgroundContentIfNecessary(WTF::move(replyWithPages));
}
#endif

CommandResult<void> WebAutomationSession::generateTestReport(const String& browsingContextHandle, const String& message, const String& group)
{
    auto page = webPageProxyForHandle(browsingContextHandle);
    SYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    page->generateTestReport(message, group);

    return { };
}

void WebAutomationSession::setStorageAccessPermissionState(const Inspector::Protocol::Automation::BrowsingContextHandle& browsingContextHandle, const Inspector::Protocol::Automation::FrameHandle& frameHandle, Inspector::Protocol::Automation::PermissionState state, CommandCallback<void>&& callback)
{
    auto page = webPageProxyForHandle(browsingContextHandle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    bool frameNotFound = false;
    auto frameID = webFrameIDForHandle(frameHandle, frameNotFound);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(frameNotFound, WindowNotFound);

    RefPtr frame = frameID ? WebFrameProxy::webFrame(*frameID) : page->mainFrame();
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!frame, WindowNotFound);

    Ref callbackAggregator = CallbackAggregator::create([callback = WTF::move(callback)] {
        callback({ });
    });

    Ref store = page->websiteDataStore();
    bool granted = state == Inspector::Protocol::Automation::PermissionState::Granted;
    if (!granted)
        store->clearResourceLoadStatisticsInWebProcesses([callbackAggregator] { });
    store->setStorageAccessPermissionForTesting(granted, page->identifier(), page->currentURL(), frame->url().string(), [callbackAggregator] { });
}

void WebAutomationSession::setStorageAccessPolicy(const String& browsingContextHandle, bool blocked, CommandCallback<void>&& callback)
{
    auto page = webPageProxyForHandle(browsingContextHandle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    Ref callbackAggregator = CallbackAggregator::create([callback = WTF::move(callback)] {
        callback({ });
    });

    Ref store = page->websiteDataStore();
    if (blocked)
        store->clearStorageAccessForTesting([callbackAggregator] { });
    store->setResourceLoadStatisticsShouldBlockThirdPartyCookiesForTesting(blocked, WebCore::ThirdPartyCookieBlockingMode::All, [callbackAggregator] { });
}

#if ENABLE(WEBDRIVER_BIDI)
CommandResult<void> WebAutomationSession::processBidiMessage(const String& message)
{
    m_bidiProcessor->processBidiMessage(message);

    return { };
}

CommandResult<void> WebAutomationSession::emitActiveBidiScriptRealmCreatedEvents()
{
    m_bidiProcessor->scriptAgent().emitEventsForActiveRealms();
    return { };
}

void WebAutomationSession::sendBidiMessage(const String& message)
{
    m_domainNotifier->bidiMessageSent(message);
}
#endif // ENABLE(WEBDRIVER_BIDI)

void WebAutomationSession::performApplicationCommand(const Inspector::Protocol::Automation::BrowsingContextHandle& browsingContextHandle, const String& commandName, const String& arguments, Inspector::CommandCallback<String>&& callback)
{
    auto page = webPageProxyForHandle(browsingContextHandle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!m_client, InternalError, "The remote session could not perform the application command."_s);

    m_client->performApplicationCommand(*this, *page, commandName, arguments, [protectedThis = Ref { *this }, callback = WTF::move(callback)](const String& result) mutable {
        callback(result);
    });
}

bool WebAutomationSession::shouldAllowGetUserMediaForPage(const WebPageProxy&) const
{
    return m_permissionForGetUserMedia;
}

bool WebAutomationSession::isSimulatingUserInteraction() const
{
#if ENABLE(WEBDRIVER_MOUSE_INTERACTIONS)
    if (!m_pendingMouseEventsFlushedCallbacksPerPage.isEmpty())
        return true;
#endif
#if ENABLE(WEBDRIVER_KEYBOARD_INTERACTIONS)
    if (!m_pendingKeyboardEventsFlushedCallbacksPerPage.isEmpty())
        return true;
#endif
#if ENABLE(WEBDRIVER_WHEEL_INTERACTIONS)
    if (!m_pendingWheelEventsFlushedCallbacksPerPage.isEmpty())
        return true;
#endif
#if ENABLE(WEBDRIVER_TOUCH_INTERACTIONS)
    if (m_simulatingTouchInteraction)
        return true;
#endif
    return false;
}

#if ENABLE(WEBDRIVER_ACTIONS_API)
SimulatedInputDispatcher& WebAutomationSession::inputDispatcherForPage(WebPageProxy& page) LIFETIME_BOUND
{
    return m_inputDispatchersByPage.ensure(page.identifier(), [&] {
        return SimulatedInputDispatcher::create(page, *this);
    }).iterator->value;
}

void WebAutomationSession::runInteractionSequence(WebPageProxy& page, std::optional<FrameIdentifier> frameID, Vector<SimulatedInputKeyFrame>&& keyFrames, const HashMap<String, Ref<SimulatedInputSource>>& inputSources, SimulatedInputRunOptions options, AutomationCompletionHandler&& completionHandler)
{
    Ref inputDispatcher = inputDispatcherForPage(page);
    if (inputDispatcher->isActive()) {
        ASSERT_NOT_REACHED();
        completionHandler(AUTOMATION_COMMAND_ERROR_WITH_NAME_AND_MESSAGE(InternalError, "A previous interaction is still underway."_s));
        return;
    }

    // Delegate the rest of §17.4 Dispatching Actions to the dispatcher.
    inputDispatcher->run(frameID, WTF::move(keyFrames), inputSources, options, WTF::move(completionHandler));
}

#if ENABLE(WEBDRIVER_BIDI)
void WebAutomationSession::runBidiInteractionSequence(WebPageProxy& page, std::optional<FrameIdentifier> frameID, Vector<SimulatedInputKeyFrame>&& keyFrames, const HashMap<String, Ref<SimulatedInputSource>>& inputSources, AutomationCompletionHandler&& completionHandler)
{
    WTF::CompletionHandler<void(std::optional<String>&&, std::optional<WebCore::FloatRect>&&)> didGetFrameViewportHandler = [protectedThis = Ref { *this }, weakPage = WeakPtr { page }, frameID, keyFrames = WTF::move(keyFrames), inputSources = HashMap<String, Ref<SimulatedInputSource>> { inputSources }, completionHandler = WTF::move(completionHandler)](std::optional<String>&& optionalError, std::optional<WebCore::FloatRect>&& viewport) mutable {
        // https://w3c.github.io/webdriver-bidi/#get-a-navigable
        RefPtr page = weakPage;
        if (optionalError || !viewport || !page || page->isClosed()) {
            completionHandler(AUTOMATION_COMMAND_ERROR_WITH_NAME(FrameNotFound));
            return;
        }

        Ref inputDispatcher = protectedThis->inputDispatcherForPage(*page);
        if (inputDispatcher->isActive()) {
            completionHandler(AUTOMATION_COMMAND_ERROR_WITH_NAME_AND_MESSAGE(InternalError, "Another interaction sequence is already running on this page."_s));
            return;
        }

        // FIXME: Refresh the viewport when an earlier action in the sequence scrolls or re-lays out the page. <https://webkit.org/b/329451>
        protectedThis->runInteractionSequence(*page, frameID, WTF::move(keyFrames), inputSources, SimulatedInputRunOptions { .viewport = SimulatedInputViewport { viewport->location(), viewport->size() }, .interpolatePointerMoves = true, .elementOriginHandleKind = NodeHandleKind::SharedReference, .scrollDeltasArePerAction = true, .interpolateScrolls = true }, WTF::move(completionHandler));
    };

    auto send = [page = protect(page), frameID, didGetFrameViewportHandler = WTF::move(didGetFrameViewportHandler)] mutable {
        page->sendWithAsyncReplyToProcessContainingFrameWithoutDestinationIdentifier(frameID, Messages::WebAutomationSessionProxy::FrameViewportInLayoutViewport(page->webPageIDInProcessForFrame(frameID), frameID), WTF::move(didGetFrameViewportHandler));
    };

    RefPtr frame = WebFrameProxy::webFrame(frameID);
    if (!frame || frame->rootFrame()->isMainFrame())
        return send();

    // FIXME: Get the frame's viewport without waiting for a presentation update, which can be postponed. <https://webkit.org/b/329452>
    page.callAfterNextPresentationUpdate(WTF::move(send));
}
#endif // ENABLE(WEBDRIVER_BIDI)

// MARK: SimulatedInputDispatcher::Client API
void WebAutomationSession::viewportInViewCenterPointOfElement(WebPageProxy& page, std::optional<FrameIdentifier> frameID, const Inspector::Protocol::Automation::NodeHandle& nodeHandle, NodeHandleKind nodeHandleKind, Function<void(std::optional<WebCore::IntPoint>, std::optional<AutomationCommandError>)>&& completionHandler)
{
    WTF::CompletionHandler<void(std::optional<String>&&, WebCore::FloatRect&&, std::optional<WebCore::IntPoint>&&, bool)> didComputeElementLayoutHandler = [completionHandler = WTF::move(completionHandler)](std::optional<String>&& optionalError, WebCore::FloatRect&&, std::optional<WebCore::IntPoint>&& inViewCenterPoint, bool) mutable {
        if (optionalError) {
            completionHandler(std::nullopt, AUTOMATION_COMMAND_ERROR_WITH_MESSAGE(*optionalError));
            return;
        }

        if (!inViewCenterPoint) {
            completionHandler(std::nullopt, AUTOMATION_COMMAND_ERROR_WITH_NAME(TargetOutOfBounds));
            return;
        }

        // This is the point synthesized pointer events are dispatched at, so it must be in main
        // frame viewport coordinates. The web process already reports it in that space, even for an
        // element inside an out-of-process iframe.
        completionHandler(inViewCenterPoint, std::nullopt);
    };

    sendComputeElementLayout(page, frameID, nodeHandle, false, CoordinateSystem::LayoutViewport, nodeHandleKind, WTF::move(didComputeElementLayoutHandler));
}

#if ENABLE(WEBDRIVER_MOUSE_INTERACTIONS)
void WebAutomationSession::updateClickCount(MouseButton button, const WebCore::IntPoint& position, Seconds maxTime, int maxDistance)
{
    if (button != MouseButton::Left) {
        m_lastClickPosition.reset();
        m_clickCount = 1;
        return;
    }

    auto now = MonotonicTime::now();
    if (!m_lastClickPosition || m_lastClickPosition->distanceSquaredToPoint(position) > maxDistance || now - m_lastClickTime > maxTime) {
        m_lastClickPosition = position;
        m_lastClickTime = now;
        m_clickCount = 1;
        return;
    }

    m_lastClickTime = now;
    ++m_clickCount;
}

void WebAutomationSession::updateLastPosition(const WebCore::IntPoint& position, int maxDistance)
{
    // Cancel multiple clicks if mouse strays too far:
    if (m_lastClickPosition && m_lastClickPosition->distanceSquaredToPoint(position) > maxDistance)
        m_lastClickPosition.reset();

    m_lastPosition = position;
}

void WebAutomationSession::resetMouseState()
{
    m_clickCount = 1;
    m_lastPosition.reset();
    m_lastClickPosition.reset();
}

void WebAutomationSession::clearDoubleClicks()
{
    m_clickCount = 1;
    m_lastClickPosition.reset();
}

void WebAutomationSession::forgetPressedMouseButton(MouseButton button)
{
    m_mouseButtonsCurrentlyDown.set(button, false);
}

void WebAutomationSession::finishMouseInteractionAfterDragUpdates(WebPageProxy& page)
{
#if ENABLE(DRAG_SUPPORT)
    page.doAfterProcessingAllPendingDragUpdates([protectedThis = Ref { *this }, page = Ref { page }] {
        if (!page->isProcessingMouseEvents())
            protectedThis->mouseEventsFlushedForPage(page);
    });
#else
    mouseEventsFlushedForPage(page);
#endif
}

void WebAutomationSession::simulateMouseInteraction(WebPageProxy& page, MouseInteraction interaction, MouseButton mouseButton, const WebCore::IntPoint& locationInViewport, const String& pointerType, CompletionHandler<void(std::optional<AutomationCommandError>)>&& completionHandler)
{
    page.getWindowFrameWithCallback([this, protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler), page = protect(page), interaction, mouseButton, locationInViewport, pointerType](WebCore::FloatRect windowFrame) mutable {
        auto clippedX = std::min(std::max(0.0f, (float)locationInViewport.x()), windowFrame.size().width());
        auto clippedY = std::min(std::max(0.0f, (float)locationInViewport.y()), windowFrame.size().height());
        if (clippedX != locationInViewport.x() || clippedY != locationInViewport.y()) {
            completionHandler(AUTOMATION_COMMAND_ERROR_WITH_NAME(TargetOutOfBounds));
            return;
        }

        // Bridge the flushed callback to our command's completion handler.
        auto mouseEventsFlushedCallback = [completionHandler = WTF::move(completionHandler)](CommandResult<void> result) mutable {
            if (result) {
                completionHandler(std::nullopt);
                return;
            }

            completionHandler(AutomationCommandError(VALIDATED_ERROR_MESSAGE(result.error())));
        };

        auto& callbackInMap = m_pendingMouseEventsFlushedCallbacksPerPage.add(page->identifier(), nullptr).iterator->value;
        if (callbackInMap)
            callbackInMap(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(Timeout)));
        callbackInMap = WTF::move(mouseEventsFlushedCallback);

        platformSimulateMouseInteraction(page, interaction, mouseButton, locationInViewport, platformWebModifiersFromRaw(page, m_currentModifiers), pointerType);

        // If the event does not hit test anything in the window, then it may not have been delivered.
        if (callbackInMap && !page->isProcessingMouseEvents())
            finishMouseInteractionAfterDragUpdates(page);

        // Otherwise, wait for mouseEventsFlushedCallback to run when all events are handled.
    });
}
#endif // ENABLE(WEBDRIVER_MOUSE_INTERACTIONS)

#if ENABLE(WEBDRIVER_TOUCH_INTERACTIONS)
void WebAutomationSession::simulateTouchInteraction(WebPageProxy& page, TouchInteraction interaction, const WebCore::IntPoint& locationInViewport, std::optional<Seconds> duration, CompletionHandler<void(std::optional<AutomationCommandError>)>&& completionHandler)
{
#if PLATFORM(IOS_FAMILY)
    WebCore::FloatRect visualViewportBounds = WebCore::FloatRect({ }, page.unobscuredContentRect().size());
    if (!visualViewportBounds.contains(locationInViewport)) {
        completionHandler(AUTOMATION_COMMAND_ERROR_WITH_NAME(TargetOutOfBounds));
        return;
    }
#endif

    m_simulatingTouchInteraction = true;
    platformSimulateTouchInteraction(page, interaction, locationInViewport, duration, [this, protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler)](std::optional<AutomationCommandError> error) mutable {
        m_simulatingTouchInteraction = false;
        completionHandler(error);
    });
}
#endif // ENABLE(WEBDRIVER_TOUCH_INTERACTIONS)

#if ENABLE(WEBDRIVER_KEYBOARD_INTERACTIONS)
void WebAutomationSession::simulateKeyboardInteraction(WebPageProxy& page, KeyboardInteraction interaction, Variant<VirtualKey, CharKey>&& key, CompletionHandler<void(std::optional<AutomationCommandError>)>&& completionHandler)
{
    // Bridge the flushed callback to our command's completion handler.
    auto keyboardEventsFlushedCallback = [completionHandler = WTF::move(completionHandler)](CommandResult<void>&& result) mutable {
        if (result) {
            completionHandler(std::nullopt);
            return;
        }

        completionHandler(AutomationCommandError(VALIDATED_ERROR_MESSAGE(result.error())));
    };

    auto& callbackInMap = m_pendingKeyboardEventsFlushedCallbacksPerPage.add(page.identifier(), nullptr).iterator->value;
    if (callbackInMap)
        callbackInMap(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(Timeout)));
    callbackInMap = WTF::move(keyboardEventsFlushedCallback);

    platformSimulateKeyboardInteraction(page, interaction, WTF::move(key));

    // If the interaction does not generate any events, then do not wait for events to be flushed.
    // This happens in some corner cases on macOS, such as releasing a key while Command is pressed.
    if (callbackInMap && !page.isProcessingKeyboardEvents()) {
        auto callbackToCancel = m_pendingKeyboardEventsFlushedCallbacksPerPage.take(page.identifier());
        callbackToCancel({ });
    }

    // Otherwise, wait for keyboardEventsFlushedCallback to run when all events are handled.
}
#endif // ENABLE(WEBDRIVER_KEYBOARD_INTERACTIONS)

#if ENABLE(WEBDRIVER_WHEEL_INTERACTIONS)
void WebAutomationSession::simulateWheelInteraction(WebPageProxy& page, const WebCore::IntPoint& locationInViewport, const WebCore::IntSize& delta, AutomationCompletionHandler&& completionHandler)
{
#if PLATFORM(MAC)
    // The UI process scrolling tree only sends a wheel event to the web process if the event region
    // at its location has a wheel event listener. Event regions arrive with layer tree commits, so a
    // listener added since the last rendering update would miss the event. Wait for a presentation
    // update first, but only when the view is visible, as the update can be postponed otherwise.
    if (page.isViewVisible()) {
        page.callAfterNextPresentationUpdate([this, protectedThis = Ref { *this }, weakPage = WeakPtr { page }, locationInViewport, delta, completionHandler = WTF::move(completionHandler)] mutable {
            RefPtr page = weakPage;
            if (!page || page->isClosed()) {
                completionHandler(AUTOMATION_COMMAND_ERROR_WITH_NAME(WindowNotFound));
                return;
            }
            dispatchWheelInteraction(*page, locationInViewport, delta, WTF::move(completionHandler));
        });
        return;
    }
#endif

    dispatchWheelInteraction(page, locationInViewport, delta, WTF::move(completionHandler));
}

void WebAutomationSession::dispatchWheelInteraction(WebPageProxy& page, const WebCore::IntPoint& locationInViewport, const WebCore::IntSize& delta, AutomationCompletionHandler&& completionHandler)
{
    page.getWindowFrameWithCallback([this, protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler), page = protect(page), locationInViewport, delta](WebCore::FloatRect windowFrame) mutable {
        auto clippedX = std::min(std::max(0.0f, static_cast<float>(locationInViewport.x())), windowFrame.size().width());
        auto clippedY = std::min(std::max(0.0f, static_cast<float>(locationInViewport.y())), windowFrame.size().height());
        if (clippedX != locationInViewport.x() || clippedY != locationInViewport.y()) {
            completionHandler(AUTOMATION_COMMAND_ERROR_WITH_NAME(TargetOutOfBounds));
            return;
        }

        // Bridge the flushed callback to our command's completion handler.
        auto wheelEventsFlushedCallback = [completionHandler = WTF::move(completionHandler)](CommandResult<void>&& result) mutable {
            if (result) {
                completionHandler(std::nullopt);
                return;
            }

            completionHandler(AutomationCommandError(VALIDATED_ERROR_MESSAGE(result.error())));
        };

        auto& callbackInMap = m_pendingWheelEventsFlushedCallbacksPerPage.add(page->identifier(), nullptr).iterator->value;
        if (callbackInMap)
            callbackInMap(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(Timeout)));
        callbackInMap = WTF::move(wheelEventsFlushedCallback);

        platformSimulateWheelInteraction(page, locationInViewport, { std::max(delta.width(), -std::numeric_limits<int>::max()), std::max(delta.height(), -std::numeric_limits<int>::max()) });

        // If the event does not hit test anything in the window, then it may not have been delivered.
        if (callbackInMap && !page->isProcessingWheelEvents()) {
            auto callbackToCancel = m_pendingWheelEventsFlushedCallbacksPerPage.take(page->identifier());
            callbackToCancel({ });
        }

        // Otherwise, wait for wheelEventsFlushedCallback to run when all events are handled.
    });
}
#endif
#endif // ENABLE(WEBDRIVER_ACTIONS_API)

#if ENABLE(WEBDRIVER_MOUSE_INTERACTIONS)
NODELETE static WebEventModifier protocolModifierToWebEventModifier(Inspector::Protocol::Automation::KeyModifier modifier)
{
    switch (modifier) {
    case Inspector::Protocol::Automation::KeyModifier::Alt:
        return WebEventModifier::AltKey;
    case Inspector::Protocol::Automation::KeyModifier::Meta:
        return WebEventModifier::MetaKey;
    case Inspector::Protocol::Automation::KeyModifier::Control:
        return WebEventModifier::ControlKey;
    case Inspector::Protocol::Automation::KeyModifier::Shift:
        return WebEventModifier::ShiftKey;
    case Inspector::Protocol::Automation::KeyModifier::CapsLock:
        return WebEventModifier::CapsLockKey;
    }

    RELEASE_ASSERT_NOT_REACHED();
}
#endif // ENABLE(WEBDRIVER_MOUSE_INTERACTIONS)

static String normalizedBidiScriptEvaluationError(const String& errorType, const String& errorDetails)
{
    using ErrorMessage = Inspector::Protocol::Automation::ErrorMessage;

    auto parsedError = Inspector::Protocol::AutomationHelpers::parseEnumValueFromString<ErrorMessage>(errorType);
    bool isMissingBrowsingContext = parsedError && (*parsedError == ErrorMessage::WindowNotFound || *parsedError == ErrorMessage::FrameNotFound);

    String details = errorDetails;
    if (details.isEmpty())
        details = isMissingBrowsingContext ? "The browsing context is no longer available."_s : "Script evaluation failed."_s;

    if (isMissingBrowsingContext)
        return STRING_FOR_PREDEFINED_ERROR_NAME_AND_DETAILS(FrameNotFound, details);
    return STRING_FOR_PREDEFINED_ERROR_NAME_AND_DETAILS(InternalError, details);
}

#if ENABLE(WEBDRIVER_BIDI)
void WebAutomationSession::evaluateBidiScript(const Inspector::Protocol::Automation::BrowsingContextHandle& browsingContextHandle, const Inspector::Protocol::Automation::FrameHandle& frameHandle, const String& expression, bool awaitPromise, std::optional<double> maxObjectDepth, std::optional<double> maxDomDepth, const String& includeShadowTree, BidiScriptResultOwnership resultOwnership, bool userActivation, std::optional<double>&& callbackTimeout, CommandCallbackOf<String, RealmIdentifier>&& callback)
{
    auto page = webPageProxyForHandle(browsingContextHandle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!page, FrameNotFound, "The browsing context is no longer available."_s);
    bool frameNotFound = false;
    auto frameID = webFrameIDForHandle(frameHandle, frameNotFound);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(frameNotFound, FrameNotFound, "The browsing context is no longer available."_s);

    uint64_t callbackID = m_nextEvaluateJavaScriptCallbackID++;
    m_bidiScriptResultCallbacks.set(callbackID, WTF::move(callback));

    page->sendWithAsyncReplyToProcessContainingFrameWithoutDestinationIdentifier(frameID, Messages::WebAutomationSessionProxy::EvaluateBidiScript(page->webPageIDInProcessForFrame(frameID), frameID, expression, awaitPromise, maxObjectDepth, maxDomDepth, includeShadowTree, resultOwnership, userActivation, WTF::move(callbackTimeout)), CompletionHandler<void(String&&, std::optional<RealmIdentifier>&&, String&&)> { [protectedThis = Ref { *this }, callbackID](String&& result, std::optional<RealmIdentifier>&& realmIdentifier, String&& errorType) {
        auto callback = protectedThis->m_bidiScriptResultCallbacks.take(callbackID);
        if (!callback)
            return;

        if (!errorType.isEmpty()) {
            callback(makeUnexpected(normalizedBidiScriptEvaluationError(errorType, result)));
            return;
        }

        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!realmIdentifier, InternalError);
        callback({ { WTF::move(result), WTF::move(*realmIdentifier) } });
    } });
}

void WebAutomationSession::releaseBidiHandles(const Inspector::Protocol::Automation::BrowsingContextHandle& browsingContextHandle, const Inspector::Protocol::Automation::FrameHandle& frameHandle, std::optional<RealmIdentifier> expectedRealmIdentifier, Vector<String>&& handles, CommandCallback<void>&& callback)
{
    RefPtr page = webPageProxyForHandle(browsingContextHandle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);
    bool frameNotFound = false;
    auto frameID = webFrameIDForHandle(frameHandle, frameNotFound);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(frameNotFound, FrameNotFound);

    page->sendWithAsyncReplyToProcessContainingFrameWithoutDestinationIdentifier(frameID, Messages::WebAutomationSessionProxy::ReleaseBidiHandles(page->webPageIDInProcessForFrame(frameID), frameID, expectedRealmIdentifier, WTF::move(handles)), CompletionHandler<void(std::expected<void, String>&&)> { [callback = WTF::move(callback)](std::expected<void, String>&& result) mutable {
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!result && result.error().isEmpty(), FrameNotFound);
        callback(WTF::move(result));
    } });
}
#endif

void WebAutomationSession::locateNodesForBidi(const Inspector::Protocol::Automation::BrowsingContextHandle& browsingContextHandle, const Inspector::Protocol::Automation::FrameHandle& frameHandle, const String& locator, std::optional<Vector<String>>&& startNodeIdentifiers, std::optional<uint64_t> maxNodeCount, std::optional<double> maxObjectDepth, std::optional<double> maxDomDepth, const String& includeShadowTree, std::optional<WebCore::FrameIdentifier> containerFrameID, CommandCallback<String>&& callback)
{
    RefPtr page = webPageProxyForHandle(browsingContextHandle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!page, FrameNotFound, "The browsing context is no longer available."_s);
    bool frameNotFound = false;
    auto frameID = webFrameIDForHandle(frameHandle, frameNotFound);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(frameNotFound, FrameNotFound, "The browsing context is no longer available."_s);

    page->sendWithAsyncReplyToProcessContainingFrameWithoutDestinationIdentifier(frameID, Messages::WebAutomationSessionProxy::LocateNodesForBidi(page->webPageIDInProcessForFrame(frameID), frameID, locator, WTF::move(startNodeIdentifiers), maxNodeCount, maxObjectDepth, maxDomDepth, includeShadowTree, containerFrameID), CompletionHandler<void(String&&, String&&)> { [callback = WTF::move(callback)](String&& result, String&& errorType) mutable {
        if (!errorType.isEmpty()) {
            callback(makeUnexpected(normalizedBidiScriptEvaluationError(errorType, result)));
            return;
        }

        callback(WTF::move(result));
    } });
}

#if ENABLE(WEBDRIVER_BIDI)
void WebAutomationSession::getBidiRealmInfo(const Inspector::Protocol::Automation::BrowsingContextHandle& browsingContextHandle, const Inspector::Protocol::Automation::FrameHandle& frameHandle, CompletionHandler<void(std::optional<RealmIdentifier>&&)>&& completionHandler)
{
    RefPtr page = webPageProxyForHandle(browsingContextHandle);
    if (!page)
        return completionHandler(std::nullopt);

    bool frameNotFound = false;
    auto frameID = webFrameIDForHandle(frameHandle, frameNotFound);
    if (frameNotFound)
        return completionHandler(std::nullopt);

    page->sendWithAsyncReplyToProcessContainingFrameWithoutDestinationIdentifier(frameID, Messages::WebAutomationSessionProxy::GetBidiRealmInfo(page->webPageIDInProcessForFrame(frameID), frameID), WTF::move(completionHandler));
}
#endif

#if ENABLE(WEBDRIVER_BIDI)
void WebAutomationSession::evaluateBidiCallFunction(const Inspector::Protocol::Automation::BrowsingContextHandle& browsingContextHandle, const Inspector::Protocol::Automation::FrameHandle& frameHandle, std::optional<RealmIdentifier> expectedRealmIdentifier, const String& functionDeclaration, Ref<JSON::Array>&& argumentsMoveIn, RefPtr<JSON::Object>&& thisValueMoveIn, HashSet<String>&& channelNames, bool awaitPromise, std::optional<double> maxObjectDepth, std::optional<double> maxDomDepth, const String& includeShadowTree, bool userActivation, std::optional<double>&& callbackTimeout, CommandCallbackOf<String, RealmIdentifier>&& callback)
{
    const Ref arguments = WTF::move(argumentsMoveIn);
    const RefPtr thisValue = WTF::move(thisValueMoveIn);
    auto page = webPageProxyForHandle(browsingContextHandle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);
    bool frameNotFound = false;
    auto frameID = webFrameIDForHandle(frameHandle, frameNotFound);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(frameNotFound, FrameNotFound);

    auto argumentsVector = WTF::map(arguments.get(), [](auto& argument) {
        return argument->toJSONString();
    });
    auto thisString = thisValue ? std::optional { thisValue->toJSONString() } : std::nullopt;

    // A channel can send before the command replies. The browsing context also
    // stays the target if a context-targeted call runs in a replacement realm.
    if (!channelNames.isEmpty()) {
        auto& names = m_bidiChannelNamesByContext.ensure(frameHandle.isEmpty() ? browsingContextHandle : frameHandle, [] {
            return HashSet<String> { };
        }).iterator->value;
        names.addAll(channelNames);
    }

    uint64_t callbackID = m_nextEvaluateJavaScriptCallbackID++;
    m_bidiScriptResultCallbacks.set(callbackID, WTF::move(callback));

    page->sendWithAsyncReplyToProcessContainingFrameWithoutDestinationIdentifier(frameID, Messages::WebAutomationSessionProxy::EvaluateBidiCallFunction(page->webPageIDInProcessForFrame(frameID), frameID, expectedRealmIdentifier, functionDeclaration, argumentsVector, thisString, awaitPromise, maxObjectDepth, maxDomDepth, includeShadowTree, userActivation, WTF::move(callbackTimeout)), CompletionHandler<void(String&&, std::optional<RealmIdentifier>&&, String&&)> { [protectedThis = Ref { *this }, callbackID](String&& result, std::optional<RealmIdentifier>&& realmIdentifier, String&& errorType) {
        auto callback = protectedThis->m_bidiScriptResultCallbacks.take(callbackID);
        if (!callback)
            return;

        if (!errorType.isEmpty()) {
            if ((errorType == "NoSuchHandle"_s || errorType == "NodeNotFound"_s) && !result.isEmpty())
                return callback(makeUnexpected(makeString(errorType, ';', result)));
            callback(makeUnexpected(WTF::move(errorType)));
            return;
        }

        if (!realmIdentifier) {
            callback(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(InternalError)));
            return;
        }

        callback({ { WTF::move(result), WTF::move(*realmIdentifier) } });
    } });
}
#endif

void WebAutomationSession::performMouseInteraction(const Inspector::Protocol::Automation::BrowsingContextHandle& handle, Ref<JSON::Object>&& requestedPositionMoveIn, Inspector::Protocol::Automation::MouseButton mouseButton, Inspector::Protocol::Automation::MouseInteraction mouseInteraction, Ref<JSON::Array>&& keyModifierStringsMoveIn, CommandCallback<Ref<Inspector::Protocol::Automation::Point>>&& callback)
{
#if !ENABLE(WEBDRIVER_MOUSE_INTERACTIONS)
    ASYNC_FAIL_WITH_PREDEFINED_ERROR(NotImplemented);
#else
    const Ref requestedPosition = WTF::move(requestedPositionMoveIn);
    const Ref keyModifierStrings = WTF::move(keyModifierStringsMoveIn);
    auto page = webPageProxyForHandle(handle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    auto x = requestedPosition->getDouble("x"_s);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!x, MissingParameter, "The parameter 'x' was not found."_s);
    auto floatX = static_cast<float>(*x);

    auto y = requestedPosition->getDouble("y"_s);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!y, MissingParameter, "The parameter 'y' was not found."_s);
    auto floatY = static_cast<float>(*y);

    OptionSet<WebEventModifier> keyModifiers;
    for (auto& value : keyModifierStrings.get()) {
        String modifierString = value->asString();
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!modifierString, InvalidParameter, "The parameter 'modifiers' is invalid."_s);

        auto parsedModifier = Inspector::Protocol::AutomationHelpers::parseEnumValueFromString<Inspector::Protocol::Automation::KeyModifier>(modifierString);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!parsedModifier, InvalidParameter, "A modifier in the 'modifiers' array is invalid."_s);

        keyModifiers.add(protocolModifierToWebEventModifier(parsedModifier.value()));
    }

    page->getWindowFrameWithCallback([this, protectedThis = Ref { *this }, callback = WTF::move(callback), page = protect(*page), floatX, floatY, mouseInteraction, mouseButton, keyModifiers](WebCore::FloatRect windowFrame) mutable {
        floatX = std::min(std::max(0.0f, floatX), windowFrame.size().width());
        floatY = std::min(std::max(0.0f, floatY), windowFrame.size().height());

        WebCore::IntPoint locationInViewport = WebCore::IntPoint(static_cast<int>(floatX), static_cast<int>(floatY));

        auto mouseEventsFlushedCallback = [protectedThis = WTF::move(protectedThis), callback = WTF::move(callback), page, floatX, floatY](CommandResult<void> result) {
            if (!result) {
                callback(makeUnexpected(result.error()));
                return;
            }
            auto obscuredContentInsets = page->obscuredContentInsets();
            callback(Inspector::Protocol::Automation::Point::create()
                .setX(floatX - obscuredContentInsets.left())
                .setY(floatY - obscuredContentInsets.top())
                .release());
        };

        auto& callbackInMap = m_pendingMouseEventsFlushedCallbacksPerPage.add(page->identifier(), nullptr).iterator->value;
        if (callbackInMap)
            callbackInMap(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(Timeout)));
        callbackInMap = WTF::move(mouseEventsFlushedCallback);

        platformSimulateMouseInteraction(page, mouseInteraction, mouseButton, locationInViewport, keyModifiers, WebCore::mousePointerEventType());

        // If the event location was previously clipped and does not hit test anything in the window, then it will not be processed.
        // For compatibility with pre-W3C driver implementations, don't make this a hard error; just do nothing silently.
        // In W3C-only code paths, we can reject any pointer actions whose coordinates are outside the viewport rect.
        if (callbackInMap && !page->isProcessingMouseEvents())
            finishMouseInteractionAfterDragUpdates(page);
    });
#endif // ENABLE(WEBDRIVER_MOUSE_INTERACTIONS)
}

void WebAutomationSession::performKeyboardInteractions(const Inspector::Protocol::Automation::BrowsingContextHandle& handle, Ref<JSON::Array>&& interactionsMoveIn, CommandCallback<void>&& callback)
{
#if !ENABLE(WEBDRIVER_KEYBOARD_INTERACTIONS)
    ASYNC_FAIL_WITH_PREDEFINED_ERROR(NotImplemented);
#else
    const Ref interactions = WTF::move(interactionsMoveIn);
    auto page = webPageProxyForHandle(handle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!interactions->length(), InvalidParameter, "The parameter 'interactions' was not found or empty."_s);

    // Validate all of the parameters before performing any interactions with the browsing context under test.
    Vector<WTF::Function<void()>> actionsToPerform;
    actionsToPerform.reserveCapacity(interactions->length());

    for (Ref interactionValue : interactions.get()) {
        auto interactionObject = interactionValue->asObject();
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!interactionObject, InvalidParameter, "An interaction in the 'interactions' parameter was invalid."_s);

        String interactionTypeString = interactionObject->getString("type"_s);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!interactionTypeString, InvalidParameter, "An interaction in the 'interactions' parameter is missing the 'type' key."_s);
        auto interactionType = Inspector::Protocol::AutomationHelpers::parseEnumValueFromString<Inspector::Protocol::Automation::KeyboardInteractionType>(interactionTypeString);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!interactionType, InvalidParameter, "An interaction in the 'interactions' parameter has an invalid 'type' key."_s);

        String virtualKeyString = interactionObject->getString("key"_s);
        if (!!virtualKeyString) {
            std::optional<VirtualKey> virtualKey = Inspector::Protocol::AutomationHelpers::parseEnumValueFromString<Inspector::Protocol::Automation::VirtualKey>(virtualKeyString);
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!virtualKey, InvalidParameter, "An interaction in the 'interactions' parameter has an invalid 'key' value."_s);

            actionsToPerform.append([this, protectedThis = Ref { *this }, page, interactionType, virtualKey] {
                platformSimulateKeyboardInteraction(*page, interactionType.value(), virtualKey.value());
            });
        }

        String keySequence = interactionObject->getString("text"_s);
        if (!!keySequence) {
            switch (interactionType.value()) {
            case Inspector::Protocol::Automation::KeyboardInteractionType::KeyPress:
            case Inspector::Protocol::Automation::KeyboardInteractionType::KeyRelease:
                // 'KeyPress' and 'KeyRelease' are meant for a virtual key and are not supported for a string (sequence of codepoints).
                ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(InvalidParameter, "An interaction in the 'interactions' parameter has an invalid 'key' value."_s);

            case Inspector::Protocol::Automation::KeyboardInteractionType::InsertByKey:
                actionsToPerform.append([this, protectedThis = Ref { *this }, page, keySequence] {
                    platformSimulateKeySequence(*page, keySequence);
                });
                break;
            }
        }

        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!virtualKeyString && !keySequence, MissingParameter, "An interaction in the 'interactions' parameter is missing both 'key' and 'text'. One must be provided."_s);
    }

    ASSERT(actionsToPerform.size());
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!actionsToPerform.size(), InternalError, "No actions to perform."_s);

    auto keyboardEventsFlushedCallback = [protectedThis = Ref { *this }, callback = WTF::move(callback), page = protect(*page)](Inspector::CommandResult<void> result) {
        if (!result) {
            callback(makeUnexpected(result.error()));
            return;
        }

        callback({ });
    };

    auto& callbackInMap = m_pendingKeyboardEventsFlushedCallbacksPerPage.add(page->identifier(), nullptr).iterator->value;
    if (callbackInMap)
        callbackInMap(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(Timeout)));

    callbackInMap = WTF::move(keyboardEventsFlushedCallback);

    for (auto& action : borrow(actionsToPerform))
        action();
#endif // ENABLE(WEBDRIVER_KEYBOARD_INTERACTIONS)
}

#if ENABLE(WEBDRIVER_ACTIONS_API)
NODELETE static SimulatedInputSourceType simulatedInputSourceTypeFromProtocolSourceType(Inspector::Protocol::Automation::InputSourceType protocolType)
{
    switch (protocolType) {
    case Inspector::Protocol::Automation::InputSourceType::Null:
        return SimulatedInputSourceType::Null;
    case Inspector::Protocol::Automation::InputSourceType::Keyboard:
        return SimulatedInputSourceType::Keyboard;
    case Inspector::Protocol::Automation::InputSourceType::Mouse:
        return SimulatedInputSourceType::Mouse;
    case Inspector::Protocol::Automation::InputSourceType::Touch:
        return SimulatedInputSourceType::Touch;
    case Inspector::Protocol::Automation::InputSourceType::Wheel:
        return SimulatedInputSourceType::Wheel;
    case Inspector::Protocol::Automation::InputSourceType::Pen:
        return SimulatedInputSourceType::Pen;
    }

    RELEASE_ASSERT_NOT_REACHED();
}
#endif // ENABLE(WEBDRIVER_ACTIONS_API)

void WebAutomationSession::performInteractionSequence(const Inspector::Protocol::Automation::BrowsingContextHandle& handle, const Inspector::Protocol::Automation::FrameHandle& frameHandle, Ref<JSON::Array>&& inputSourcesMoveIn, Ref<JSON::Array>&& stepsMoveIn, CommandCallback<void>&& callback)
{
    // This command implements WebKit support for §17.5 Perform Actions.

#if !ENABLE(WEBDRIVER_ACTIONS_API)
    ASYNC_FAIL_WITH_PREDEFINED_ERROR(NotImplemented);
#else
    const Ref inputSources = WTF::move(inputSourcesMoveIn);
    const Ref steps = WTF::move(stepsMoveIn);
    auto page = webPageProxyForHandle(handle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    bool frameNotFound = false;
    auto frameID = webFrameIDForHandle(frameHandle, frameNotFound);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(frameNotFound, WindowNotFound);

    // Parse and validate Automation protocol arguments. By this point, the driver has
    // already performed the steps in §17.3 Processing Actions Requests.
    if (!inputSources->length())
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(InvalidParameter, "The parameter 'inputSources' was not found or empty."_s);

    HashSet<String> sourceIdSet;
    for (Ref inputSourceValue : inputSources.get()) {
        auto inputSourceObject = inputSourceValue->asObject();
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!inputSourceObject, InvalidParameter, "An input source in the 'inputSources' parameter was invalid."_s);

        String sourceId = inputSourceObject->getString("sourceId"_s);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!sourceId, InvalidParameter, "An input source in the 'inputSources' parameter is missing a 'sourceId'."_s);

        String sourceType = inputSourceObject->getString("sourceType"_s);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!sourceType, InvalidParameter, "An input source in the 'inputSources' parameter is missing a 'sourceType'."_s);

        auto parsedInputSourceType = Inspector::Protocol::AutomationHelpers::parseEnumValueFromString<Inspector::Protocol::Automation::InputSourceType>(sourceType);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!parsedInputSourceType, InvalidParameter, "An input source in the 'inputSources' parameter has an invalid 'sourceType'."_s);

        SimulatedInputSourceType inputSourceType = simulatedInputSourceTypeFromProtocolSourceType(*parsedInputSourceType);

        // Note: iOS does not support mouse input sources, and other platforms do not support touch input sources.
        // If a mismatch happens, alias to the supported input source. This works because both Mouse and Touch input sources
        // use a MouseButton to indicate the result of interacting (down/up/move), which can be interpreted for touch or mouse.
#if !ENABLE(WEBDRIVER_MOUSE_INTERACTIONS) && ENABLE(WEBDRIVER_TOUCH_INTERACTIONS)
        if (inputSourceType == SimulatedInputSourceType::Mouse || inputSourceType == SimulatedInputSourceType::Pen)
            inputSourceType = SimulatedInputSourceType::Touch;
#elif ENABLE(WEBDRIVER_MOUSE_INTERACTIONS) && !ENABLE(WEBDRIVER_TOUCH_INTERACTIONS)
        if (inputSourceType == SimulatedInputSourceType::Touch)
            inputSourceType = SimulatedInputSourceType::Mouse;
#endif
#if !ENABLE(WEBDRIVER_MOUSE_INTERACTIONS)
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(inputSourceType == SimulatedInputSourceType::Mouse, NotImplemented, "Mouse input sources are not yet supported."_s);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(inputSourceType == SimulatedInputSourceType::Pen, NotImplemented, "Pen input sources are not yet supported."_s);
#endif
#if !ENABLE(WEBDRIVER_TOUCH_INTERACTIONS)
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(inputSourceType == SimulatedInputSourceType::Touch, NotImplemented, "Touch input sources are not yet supported."_s);
#endif
#if !ENABLE(WEBDRIVER_KEYBOARD_INTERACTIONS)
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(inputSourceType == SimulatedInputSourceType::Keyboard, NotImplemented, "Keyboard input sources are not yet supported."_s);
#endif
#if !ENABLE(WEBDRIVER_WHEEL_INTERACTIONS)
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(inputSourceType == SimulatedInputSourceType::Wheel, NotImplemented, "Wheel input sources are not yet supported."_s);
#endif
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(sourceIdSet.contains(sourceId), InvalidParameter, "Two input sources with the same sourceId were specified."_s);

        sourceIdSet.add(sourceId);
        m_inputSources.ensure(sourceId, [inputSourceType] {
            return SimulatedInputSource::create(inputSourceType);
        });
    }

    Vector<SimulatedInputKeyFrame> keyFrames;

    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!steps->length(), InvalidParameter, "The parameter 'steps' was not found or empty."_s);

    for (Ref stepValue : steps.get()) {
        auto stepObject = stepValue->asObject();
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!stepObject, InvalidParameter, "A step in the 'steps' parameter was not an object."_s);

        auto stepStates = stepObject->getArray("states"_s);
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!stepStates, InvalidParameter, "A step is missing the 'states' property."_s);

        Vector<SimulatedInputKeyFrame::StateEntry> entries;
        entries.reserveCapacity(stepStates->length());

        for (Ref stateValue : *stepStates) {
            auto stateObject = stateValue->asObject();
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!stateObject, InvalidParameter, "Encountered a non-object step state."_s);

            String sourceId = stateObject->getString("sourceId"_s);
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!sourceId, InvalidParameter, "Step state lacks required 'sourceId' property."_s);

            ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!m_inputSources.contains(sourceId), InvalidParameter, "Unknown 'sourceId' specified."_s);

            Ref inputSource = *m_inputSources.get(sourceId);
            SimulatedInputSourceState sourceState { };

            // 'pressedCharKey' is the deprecated singular form of 'pressedCharKeys'; prefer the plural
            // form when a client sends both.
            if (auto pressedCharKeysArray = stateObject->getArray("pressedCharKeys"_s)) {
                for (auto& value : *pressedCharKeysArray) {
                    String pressedCharKeyString = value->asString();
                    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!pressedCharKeyString, InvalidParameter, "Encountered a non-string character key value."_s);
#if ENABLE(WEBDRIVER_KEYBOARD_GRAPHEME_CLUSTERS)
                    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(WTF::numGraphemeClusters(pressedCharKeyString) != 1, InvalidParameter, "Invalid 'pressedCharKeys'."_s);
                    sourceState.pressedCharKeys.add(pressedCharKeyString);
#else
                    auto charKey = pressedCharKey(pressedCharKeyString);
                    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!charKey, InvalidParameter, "Invalid 'pressedCharKeys'."_s);
                    sourceState.pressedCharKeys.add(*charKey);
#endif
                }
            } else if (String pressedCharKeyString = stateObject->getString("pressedCharKey"_s); !!pressedCharKeyString) {
#if ENABLE(WEBDRIVER_KEYBOARD_GRAPHEME_CLUSTERS)
                ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(WTF::numGraphemeClusters(pressedCharKeyString) != 1, InvalidParameter, "Invalid 'pressedCharKey'."_s);
                sourceState.pressedCharKeys.add(pressedCharKeyString);
#else
                auto charKey = pressedCharKey(pressedCharKeyString);
                ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!charKey, InvalidParameter, "Invalid 'pressedCharKey'."_s);
                sourceState.pressedCharKeys.add(*charKey);
#endif
            }

            if (auto pressedVirtualKeysArray = stateObject->getArray("pressedVirtualKeys"_s)) {
                VirtualKeyMap pressedVirtualKeys;

                for (auto& value : *pressedVirtualKeysArray) {
                    String pressedVirtualKeyString = value->asString();
                    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!pressedVirtualKeyString, InvalidParameter, "Encountered a non-string virtual key value."_s);

                    std::optional<VirtualKey> parsedVirtualKey = Inspector::Protocol::AutomationHelpers::parseEnumValueFromString<Inspector::Protocol::Automation::VirtualKey>(pressedVirtualKeyString);
                    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!parsedVirtualKey, InvalidParameter, "Encountered an unknown virtual key value."_s);

                    pressedVirtualKeys.add(normalizedVirtualKey(parsedVirtualKey.value()), parsedVirtualKey.value());
                }

                sourceState.pressedVirtualKeys = pressedVirtualKeys;
            }

            String pressedButtonString = stateObject->getString("pressedButton"_s);
            if (!!pressedButtonString) {
                auto protocolButton = Inspector::Protocol::AutomationHelpers::parseEnumValueFromString<Inspector::Protocol::Automation::MouseButton>(pressedButtonString);
                sourceState.pressedMouseButton = protocolButton.value_or(MouseButton::None);
            }

            String mouseInteractionString = stateObject->getString("mouseInteraction"_s);
            if (!!mouseInteractionString)
                sourceState.mouseInteraction = Inspector::Protocol::AutomationHelpers::parseEnumValueFromString<Inspector::Protocol::Automation::MouseInteraction>(mouseInteractionString);

            String originString = stateObject->getString("origin"_s);
            if (!!originString)
                sourceState.origin = Inspector::Protocol::AutomationHelpers::parseEnumValueFromString<Inspector::Protocol::Automation::MouseMoveOrigin>(originString);

            if (sourceState.origin && sourceState.origin.value() == Inspector::Protocol::Automation::MouseMoveOrigin::Element) {
                String nodeHandleString = stateObject->getString("nodeHandle"_s);
                ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!nodeHandleString, InvalidParameter, "Node handle not provided for 'Element' origin"_s);
                sourceState.nodeHandle = nodeHandleString;
            }

            if (auto locationObject = stateObject->getObject("location"_s)) {
                auto x = locationObject->getInteger("x"_s);
                auto y = locationObject->getInteger("y"_s);
                if (x && y)
                    sourceState.location = WebCore::IntPoint(*x, *y);
            }

            if (auto deltaObject = stateObject->getObject("delta"_s)) {
                auto deltaX = deltaObject->getInteger("width"_s);
                auto deltaY = deltaObject->getInteger("height"_s);
                if (deltaX && deltaY)
                    sourceState.scrollDelta = WebCore::IntSize(*deltaX, *deltaY);
            }

            if (auto duration = stateObject->getInteger("duration"_s))
                sourceState.duration = Seconds::fromMilliseconds(*duration);

            entries.append(std::pair<SimulatedInputSource&, SimulatedInputSourceState> { inputSource, sourceState });
        }

        keyFrames.append(SimulatedInputKeyFrame(WTF::move(entries)));
    }

    runInteractionSequence(*page, frameID, WTF::move(keyFrames), m_inputSources, SimulatedInputRunOptions { }, [protectedThis = Ref { *this }, callback = WTF::move(callback)](std::optional<AutomationCommandError> error) {
        if (error)
            callback(makeUnexpected(error.value().toProtocolString()));
        else
            callback({ });
    });
#endif // ENABLE(WEBDRIVER_ACTIONS_API)
}

void WebAutomationSession::cancelInteractionSequence(const Inspector::Protocol::Automation::BrowsingContextHandle& handle, const Inspector::Protocol::Automation::FrameHandle& frameHandle, CommandCallback<void>&& callback)
{
    // This command implements WebKit support for §17.6 Release Actions.

#if !ENABLE(WEBDRIVER_ACTIONS_API)
    ASYNC_FAIL_WITH_PREDEFINED_ERROR(NotImplemented);
#else
    auto page = webPageProxyForHandle(handle);
    if (!page) {
        // Input state is per session and outlives the page, so reset it even though there is nowhere
        // to dispatch release events to. Otherwise every later interaction in the session sees keys
        // that are still held down. Modifier state has to be reset along with it: it only changes
        // when a release is dispatched, so it would otherwise stay set with nothing left to clear it.
        m_inputSources.clear();
#if ENABLE(WEBDRIVER_KEYBOARD_INTERACTIONS)
        m_currentModifiers = 0;
#endif
        ASYNC_FAIL_WITH_PREDEFINED_ERROR(WindowNotFound);
    }

    bool frameNotFound = false;
    auto frameID = webFrameIDForHandle(frameHandle, frameNotFound);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(frameNotFound, WindowNotFound);

    Vector<SimulatedInputKeyFrame> keyFrames({ SimulatedInputKeyFrame::keyFrameToResetInputSources(m_inputSources) });
    Ref inputDispatcher = inputDispatcherForPage(*page);
    inputDispatcher->cancel(AUTOMATION_COMMAND_ERROR_WITH_NAME(InternalError));
    
    inputDispatcher->run(frameID, WTF::move(keyFrames), m_inputSources, SimulatedInputRunOptions { }, [this, protectedThis = Ref { *this }, callback = WTF::move(callback)](std::optional<AutomationCommandError> error) {
        if (error)
            callback(makeUnexpected(error.value().toProtocolString()));
        else
            callback({ });
        m_inputSources.clear();
    });
#endif // ENABLE(WEBDRIVER_ACTIONS_API)
}

void WebAutomationSession::takeScreenshot(const Inspector::Protocol::Automation::BrowsingContextHandle& handle, const Inspector::Protocol::Automation::FrameHandle& frameHandle, const Inspector::Protocol::Automation::NodeHandle& nodeHandle, std::optional<bool>&& optionalScrollIntoViewIfNeeded, std::optional<bool>&& optionalClipToViewport, CommandCallback<String>&& callback)
{
    auto page = webPageProxyForHandle(handle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, WindowNotFound);

    bool frameNotFound = false;
    auto frameID = webFrameIDForHandle(frameHandle, frameNotFound);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(frameNotFound, WindowNotFound);
    bool scrollIntoViewIfNeeded = optionalScrollIntoViewIfNeeded && *optionalScrollIntoViewIfNeeded;
    bool clipToViewport = optionalClipToViewport && *optionalClipToViewport;

#if PLATFORM(COCOA) || (!PLATFORM(GTK) && !PLATFORM(WPE))
    auto ipcCompletionHandler = [] (CommandCallback<String>&& callback) mutable {
        return CompletionHandler<void(std::optional<ShareableBitmap::Handle>&&, String&&)> { [callback = WTF::move(callback)] (std::optional<ShareableBitmap::Handle>&& imageDataHandle, String&& errorType) mutable {
            if (!errorType.isEmpty())
                return callback(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_MESSAGE(errorType)));

            ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!imageDataHandle, InternalError);
            std::optional<String> base64EncodedData = platformGetBase64EncodedPNGData(WTF::move(*imageDataHandle));
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!base64EncodedData, InternalError);

            callback(base64EncodedData.value());
        } };
    };
#endif
#if PLATFORM(COCOA)
    // We can only get viewport-bounded snapshots from the UIProcess (the on-screen window capture is physically clipped
    // to the visible viewport), so fall back to taking the snapshot in the WebProcess whenever we need pixels outside the
    // viewport: either a specific element (which may be scrolled out of view) or a non-clipped whole-page snapshot, which
    // must expand to the full document contentsSize() rather than just the viewport. See <webkit.org/b/317220>.
    if (!nodeHandle.isEmpty() || !clipToViewport) {
        // With Site Isolation, a WebProcess can only paint the frames that it hosts. Get the rect from it, and let
        // WebPageProxy::takeSnapshot() paint it, which has the frames hosted by other processes drawn too.
        if (protect(page->preferences())->siteIsolationEnabled()) {
            CompletionHandler<void(std::optional<String>&&, WebCore::IntRect&&)> completionHandler = [page = protect(*page), callback = WTF::move(callback)](std::optional<String>&& optionalError, WebCore::IntRect&& rect) mutable {
                ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF_SET(optionalError);

                page->takeSnapshot(rect, { }, SnapshotOption::Shareable, [callback = WTF::move(callback)](CGImageRef image) mutable {
                    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!image, ScreenshotError);

                    std::optional<String> base64EncodedData = platformGetBase64EncodedPNGData(image);
                    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!base64EncodedData, InternalError);

                    callback(base64EncodedData.value());
                });
            };
            page->sendWithAsyncReplyToProcessContainingFrameWithoutDestinationIdentifier(frameID, Messages::WebAutomationSessionProxy::DocumentRectForScreenshot(page->webPageIDInProcessForFrame(frameID), frameID, nodeHandle, scrollIntoViewIfNeeded, clipToViewport), WTF::move(completionHandler));
            return;
        }

        return page->sendWithAsyncReplyToProcessContainingFrameWithoutDestinationIdentifier(frameID, Messages::WebAutomationSessionProxy::TakeScreenshot(page->webPageIDInProcessForFrame(frameID), frameID, nodeHandle, scrollIntoViewIfNeeded, clipToViewport), ipcCompletionHandler(WTF::move(callback)));
    }
#endif
#if PLATFORM(GTK) || PLATFORM(COCOA) || PLATFORM(WPE)
    Function<void(WebPageProxy&, std::optional<WebCore::IntRect>&&, CommandCallback<String>&&)> takeViewSnapshot = [](WebPageProxy& page, std::optional<WebCore::IntRect>&& rect, CommandCallback<String>&& callback) {
        page.callAfterNextPresentationUpdate([page = protect(page), rect = WTF::move(rect), callback = WTF::move(callback)] () mutable {
            auto snapshotView = [page, rect = WTF::move(rect), callback = WTF::move(callback)] mutable {
                RefPtr snapshot = page->takeViewSnapshot(WTF::move(rect), ForceSoftwareCapturingViewportSnapshot::Yes);
                ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!snapshot, InternalError);

                std::optional<String> base64EncodedData = platformGetBase64EncodedPNGData(*snapshot);
                ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!base64EncodedData, InternalError);

                callback(base64EncodedData.value());
            };
#if PLATFORM(MAC)
            // The view snapshot is a window server capture, and the layer changes this presentation update waited for haven't reached the window server yet.
            platformCallAfterWindowServerDrawsView(page, WTF::move(snapshotView));
#else
            snapshotView();
#endif
        });
    };

    if (nodeHandle.isEmpty()) {
        takeViewSnapshot(*page, std::nullopt, WTF::move(callback));
        return;
    }

    CompletionHandler<void(std::optional<String>&&, WebCore::IntRect&&)> completionHandler = [page = protect(*page), callback = WTF::move(callback), takeViewSnapshot = WTF::move(takeViewSnapshot)](std::optional<String>&& optionalError, WebCore::IntRect&& rect) mutable {
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF_SET(optionalError);

        takeViewSnapshot(page.get(), WTF::move(rect), WTF::move(callback));
    };

    page->sendWithAsyncReplyToProcessContainingFrameWithoutDestinationIdentifier(frameID, Messages::WebAutomationSessionProxy::SnapshotRectForScreenshot(page->webPageIDInProcessForFrame(frameID), frameID, nodeHandle, scrollIntoViewIfNeeded, clipToViewport), WTF::move(completionHandler));
#else
    page->sendWithAsyncReplyToProcessContainingFrameWithoutDestinationIdentifier(frameID, Messages::WebAutomationSessionProxy::TakeScreenshot(page->webPageIDInProcessForFrame(frameID), frameID, nodeHandle, scrollIntoViewIfNeeded, clipToViewport), ipcCompletionHandler(WTF::move(callback)));
#endif
}

#if ENABLE(WEBDRIVER_BIDI)
// https://w3c.github.io/webdriver-bidi/#encode-a-canvas-as-base64
static std::optional<String> base64EncodedBidiScreenshotData(const RefPtr<WebCore::NativeImage>& image, const String& mimeType, std::optional<double> quality)
{
    const auto data = WebCore::encodeData(image, mimeType, quality);
    if (data.isEmpty())
        return std::nullopt;

    String base64EncodedData = WTF::base64EncodeToStringReturnNullIfOverflow(std::as_bytes(data.span()));
    if (base64EncodedData.isNull())
        return std::nullopt;

    return base64EncodedData;
}

void WebAutomationSession::captureBidiScreenshot(const Inspector::Protocol::Automation::BrowsingContextHandle& handle, const Inspector::Protocol::Automation::FrameHandle& frameHandle, bool documentOrigin, std::optional<WebCore::FloatRect>&& clip, const String& clipElementSharedId, std::optional<double>&& maxWidth, std::optional<double>&& maxHeight, const String& mimeType, std::optional<double>&& quality, CommandCallback<String>&& callback)
{
    // https://w3c.github.io/webdriver-bidi/#get-a-navigable fails with "no such frame".
    auto page = webPageProxyForHandle(handle);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!page, FrameNotFound);

    bool frameNotFound = false;
    auto frameID = webFrameIDForHandle(frameHandle, frameNotFound);
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(frameNotFound, FrameNotFound);

    // The process that hosts the navigable's document computes the rect, in its frame view's contents coordinates, and the
    // bitmap size. WebPageProxy::takeSnapshot() then paints the navigable's own document, rather than what the top-level page
    // shows of it, and with Site Isolation, it has the frames hosted by other processes drawn too. As with classic screenshots,
    // the two steps aren't atomic, so the page can scroll or navigate in between.
    CompletionHandler<void(std::optional<String>&&, WebCore::IntRect&&, WebCore::IntSize&&)> completionHandler = [page = protect(*page), frameID, mimeType = String { mimeType }, quality = WTF::move(quality), callback = WTF::move(callback)](std::optional<String>&& optionalError, WebCore::IntRect&& rect, WebCore::IntSize&& bitmapSize) mutable {
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF_SET(optionalError);

        // An empty reply with no error means the WebContent process went away before answering.
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(rect.isEmpty() || bitmapSize.isEmpty(), InternalError);

        // The capture is encoded the way a canvas serializes its bitmap, so image/jpeg reads the quality and has
        // transparent pixels composited onto black.
#if PLATFORM(COCOA)
        page->takeSnapshot(frameID, rect, bitmapSize, SnapshotOption::Shareable, [mimeType = WTF::move(mimeType), quality, callback = WTF::move(callback)](CGImageRef image) mutable {
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!image, ScreenshotError);

            auto base64EncodedData = base64EncodedBidiScreenshotData(WebCore::NativeImage::create(RetainPtr { image }), mimeType, quality);
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!base64EncodedData, ScreenshotError);

            callback(WTF::move(*base64EncodedData));
        });
#else
        page->takeSnapshotLegacy(frameID, rect, bitmapSize, SnapshotOption::Shareable, [mimeType = WTF::move(mimeType), quality, callback = WTF::move(callback)](std::optional<ShareableBitmap::Handle>&& imageDataHandle) mutable {
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!imageDataHandle, ScreenshotError);

            RefPtr bitmap = ShareableBitmap::create(WTF::move(*imageDataHandle), SharedMemory::Protection::ReadOnly);
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!bitmap, ScreenshotError);

            auto base64EncodedData = base64EncodedBidiScreenshotData(bitmap->createNativeImage(), mimeType, quality);
            ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!base64EncodedData, ScreenshotError);

            callback(WTF::move(*base64EncodedData));
        });
#endif
    };
    page->sendWithAsyncReplyToProcessContainingFrameWithoutDestinationIdentifier(frameID, Messages::WebAutomationSessionProxy::RectForBidiScreenshot(page->webPageIDInProcessForFrame(frameID), frameID, documentOrigin, WTF::move(clip), clipElementSharedId, WTF::move(maxWidth), WTF::move(maxHeight)), WTF::move(completionHandler));
}

// The name of the console method that reported a message, or that would have reported it for messages that don't come
// from the console API.
static String logEntryMethodForMessage(JSC::MessageType messageType, JSC::MessageLevel messageLevel)
{
    switch (messageType) {
    case JSC::MessageType::Dir:
        return "dir"_s;
    case JSC::MessageType::DirXML:
        return "dirxml"_s;
    case JSC::MessageType::Table:
        return "table"_s;
    case JSC::MessageType::Trace:
        return "trace"_s;
    case JSC::MessageType::StartGroup:
        return "group"_s;
    case JSC::MessageType::StartGroupCollapsed:
        return "groupCollapsed"_s;
    case JSC::MessageType::EndGroup:
        return "groupEnd"_s;
    case JSC::MessageType::Clear:
        return "clear"_s;
    case JSC::MessageType::Assert:
        return "assert"_s;
    case JSC::MessageType::Image:
        return "screenshot"_s;
    case JSC::MessageType::Log:
        break;
    // Only Web Inspector's console agent makes these, for console.time() and the profiling methods, so they don't get
    // here. See FrameConsoleClient::count().
    case JSC::MessageType::Timing:
    case JSC::MessageType::Profile:
    case JSC::MessageType::ProfileEnd:
        break;
    }

    switch (messageLevel) {
    case JSC::MessageLevel::Log:
        return "log"_s;
    case JSC::MessageLevel::Warning:
        return "warn"_s;
    case JSC::MessageLevel::Error:
        return "error"_s;
    case JSC::MessageLevel::Debug:
        return "debug"_s;
    case JSC::MessageLevel::Info:
        return "info"_s;
    }

    ASSERT_NOT_REACHED();
    return "log"_s;
}

static Inspector::Protocol::BidiLog::Level logEntryLevelForMethod(const String& method)
{
    if (method == "error"_s || method == "assert"_s)
        return Inspector::Protocol::BidiLog::Level::Error;
    if (method == "debug"_s || method == "trace"_s)
        return Inspector::Protocol::BidiLog::Level::Debug;
    if (method == "warn"_s)
        return Inspector::Protocol::BidiLog::Level::Warn;
    return Inspector::Protocol::BidiLog::Level::Info;
}

static Ref<Inspector::Protocol::BidiScript::StackTrace> logEntryStackTrace(const Vector<Inspector::InitiatorCallFrame>& stackFrames)
{
    using namespace Inspector::Protocol;

    auto callFrames = JSON::ArrayOf<BidiScript::StackFrame>::create();
    for (auto& [functionName, url, sourceID, lineNumber, columnNumber] : borrow(stackFrames)) {
        // JSC names the code that isn't in a function, and the spec leaves it unnamed.
        bool isFunction = !functionName.isNull() && functionName != "global code"_s && functionName != "eval code"_s && functionName != "module code"_s;
        callFrames->addItem(BidiScript::StackFrame::create()
            // JSC counts lines and columns from 1, and the spec from 0.
            // FIXME: <https://webkit.org/b/282979> For a call, JSC reports the column of the opening parenthesis, and
            // other browsers the start of the function name.
            .setLineNumber(lineNumber ? lineNumber - 1 : 0)
            .setColumnNumber(columnNumber ? columnNumber - 1 : 0)
            .setFunctionName(isFunction ? functionName : emptyString())
            .setUrl(url.isNull() ? emptyString() : url)
            .release());
    }

    return BidiScript::StackTrace::create()
        .setCallFrames(WTF::move(callFrames))
        .release();
}
#endif // ENABLE(WEBDRIVER_BIDI)

// A reference this session never issued must report "no such element", so the record
// cannot be probabilistic and cannot be dropped wholesale. It can be bounded: a client
// holding a handle older than this many issued since, in the same frame, is beyond what
// any real automation script does, and the cost of being wrong is the pre-fix error
// rather than a crash. Roughly 1 MB per frame at this size.
static constexpr unsigned maxKnownNodeReferencesPerFrame = 10000;

void WebAutomationSession::transferKnownNodeReferences(WebCore::FrameIdentifier oldFrameID, WebCore::FrameIdentifier newFrameID)
{
    auto references = m_knownNodeReferences.take(oldFrameID);
    if (references.isEmpty())
        return;

    auto& destination = m_knownNodeReferences.add(newFrameID, ListHashSet<String>()).iterator->value;
    for (auto& reference : references)
        destination.add(reference);
    while (destination.size() > maxKnownNodeReferencesPerFrame)
        destination.removeFirst();
}

void WebAutomationSession::addKnownNodeReference(WebCore::FrameIdentifier frameID, const String& nodeHandle)
{
    auto& references = m_knownNodeReferences.add(frameID, ListHashSet<String>()).iterator->value;
    references.add(nodeHandle);
    if (references.size() > maxKnownNodeReferencesPerFrame)
        references.removeFirst();
}

void WebAutomationSession::isKnownNodeReference(WebCore::FrameIdentifier frameID, const String& nodeHandle, CompletionHandler<void(bool)>&& completionHandler)
{
    completionHandler([&] {
        Borrow knownNodeReferences { m_knownNodeReferences };
        auto findResult = knownNodeReferences->find(frameID);
        return findResult != knownNodeReferences->end() && findResult->value.contains(nodeHandle);
    }());
}

#if ENABLE(WEBDRIVER_BIDI)
// Every web process in the process pool reports realms and console messages, including the ones of pages that the
// automation client doesn't control, such as pages that the browser's user opened. Only report frames of pages that
// the session controls, and only from the process that hosts the frame or is loading a new document into it. A
// message from another process is dropped rather than treated as a violation, because a frame can move to another
// process while the old one's messages are on their way.
static RefPtr<WebFrameProxy> frameControlledBySession(const WebAutomationSession& session, IPC::Connection& connection, WebCore::FrameIdentifier frameID)
{
    RefPtr frame = WebFrameProxy::webFrame(frameID);
    if (!frame)
        return nullptr;

    Ref process = WebProcessProxy::fromConnection(connection);
    if (&frame->process() != process.ptr() && &frame->provisionalLoadProcess() != process.ptr())
        return nullptr;

    RefPtr page = frame->page();
    if (!page || page->activeAutomationSession().get() != &session)
        return nullptr;

    return frame;
}

void WebAutomationSession::canSendBidiScriptMessage(IPC::Connection& connection, const String& sessionIdentifier, WebCore::FrameIdentifier frameID, RealmIdentifier realmIdentifier, CompletionHandler<void(bool)>&& completionHandler)
{
    Ref process = WebProcessProxy::fromConnection(connection);
    MESSAGE_CHECK_COMPLETION_BASE(realmIdentifier.processIdentifier() == process->coreProcessIdentifier(), connection, completionHandler(false));
    if (sessionIdentifier != m_sessionIdentifier || !m_frontendRouter->hasFrontends())
        return completionHandler(false);

    RefPtr frame = frameControlledBySession(*this, connection, frameID);
    if (!frame || !m_bidiProcessor->eventIsEnabled(BidiEventNames::Script::Message, bidiSubscriptionScopeForFrame(*frame)))
        return completionHandler(false);

    completionHandler(m_bidiProcessor->scriptAgent().realmIdentifierForBrowsingContext(effectiveHandleForWebFrameProxy(*frame)) == realmIdentifier);
}

void WebAutomationSession::bidiScriptMessageSent(IPC::Connection& connection, const String& sessionIdentifier, WebCore::FrameIdentifier frameID, RealmIdentifier realmIdentifier, const String& channel, const String& serializedMessage, const String& handle, CompletionHandler<void(bool)>&& completionHandler)
{
    Ref process = WebProcessProxy::fromConnection(connection);
    MESSAGE_CHECK_COMPLETION_BASE(realmIdentifier.processIdentifier() == process->coreProcessIdentifier(), connection, completionHandler(false));
    if (sessionIdentifier != m_sessionIdentifier || !m_frontendRouter->hasFrontends())
        return completionHandler(false);

    RefPtr frame = frameControlledBySession(*this, connection, frameID);
    if (!frame)
        return completionHandler(false);

    CheckedRef scriptAgent = m_bidiProcessor->scriptAgent();
    auto source = scriptAgent->sourceForFrame(*frame, realmIdentifier);
    if (!source)
        return completionHandler(false);

    auto channels = m_bidiChannelNamesByContext.find(effectiveHandleForWebFrameProxy(*frame));
    MESSAGE_CHECK_COMPLETION_BASE(channels != m_bidiChannelNamesByContext.end() && channels->value.contains(channel), connection, completionHandler(false));

    // The client can unsubscribe while the WebProcess serializes the payload.
    if (!m_bidiProcessor->eventIsEnabled(BidiEventNames::Script::Message, bidiSubscriptionScopeForFrame(*frame)))
        return completionHandler(false);

    RefPtr value = JSON::Value::parseJSON(serializedMessage);
    RefPtr object = value ? value->asObject() : nullptr;
    if (!object || !Inspector::Protocol::WebDriverBidiHelpers::parseEnumValueFromString<Inspector::Protocol::BidiScript::RemoteValueType>(object->getString("type"_s)))
        return completionHandler(false);

    // Page code can change the serialized value through a JSON hook.
    if (handle.isEmpty() ? !!object->getValue("handle"_s) : !equal(object->getString("handle"_s), handle))
        return completionHandler(false);

    m_bidiProcessor->scriptDomainNotifier().message(channel, scriptAgent->remoteValueFromSerializedValue(*object), source.releaseNonNull());
    completionHandler(true);
}

void WebAutomationSession::logEntryAdded(IPC::Connection& connection, WebCore::FrameIdentifier frameID, RealmIdentifier realmIdentifier, JSC::MessageSource messageSource, JSC::MessageLevel messageLevel, JSC::MessageType messageType, const String& messageText, WallTime timestamp, std::optional<String>&& serializedConsoleArguments, Vector<Inspector::InitiatorCallFrame>&& stackFrames)
{
    using namespace Inspector::Protocol;

    Ref process = WebProcessProxy::fromConnection(connection);
    MESSAGE_CHECK_BASE(realmIdentifier.processIdentifier() == process->coreProcessIdentifier(), connection);

    RefPtr frame = frameControlledBySession(*this, connection, frameID);
    if (!frame)
        return;

    m_bidiProcessor->emitEventIfEnabled(BidiEventNames::Log::EntryAdded, bidiSubscriptionScopeForFrame(*frame), [&] {
        CheckedRef scriptAgent = m_bidiProcessor->scriptAgent();
        RefPtr source = scriptAgent->sourceForFrame(*frame, realmIdentifier);
        if (!source)
            return;

        auto method = logEntryMethodForMessage(messageType, messageLevel);
        auto level = logEntryLevelForMethod(method);
        // Time values are whole milliseconds.
        auto milliseconds = std::floor(timestamp.secondsSinceEpoch().milliseconds());

        // Only uncaught exceptions are javascript entries. WebCore also reports warnings with this source.
        if (messageSource == JSC::MessageSource::JS && messageLevel == JSC::MessageLevel::Error) {
            m_bidiProcessor->logDomainNotifier().entryAdded("javascript"_s, level, source.releaseNonNull(), messageText, milliseconds, logEntryStackTrace(stackFrames), { }, nullptr);
            return;
        }

        String text;
        auto args = JSON::ArrayOf<BidiScript::RemoteValue>::create();
        if (serializedConsoleArguments) {
            auto parsedConsoleArguments = JSON::Value::parseJSON(*serializedConsoleArguments);
            auto consoleArguments = parsedConsoleArguments ? parsedConsoleArguments->asObject() : nullptr;
            auto serializedArgs = consoleArguments ? consoleArguments->getArray("args"_s) : nullptr;
            text = consoleArguments ? consoleArguments->getString("text"_s) : String();
            if (!serializedArgs || text.isNull())
                return;

            for (Ref serializedArg : *serializedArgs)
                args->addItem(scriptAgent->remoteValueFromSerializedValue(serializedArg));
        } else {
            // Messages that WebKit reports itself, such as failed loads, are reported like console methods that were
            // called with the message.
            // FIXME: These aren't console method calls. Report them as another type of log entry, which the spec
            // allows, or not at all, as Chromium does.
            text = messageText;
            auto textArgument = BidiScript::RemoteValue::create()
                .setType(BidiScript::RemoteValueType::String)
                .release();
            textArgument->setValue(JSON::Value::create(messageText.impl()));
            args->addItem(WTF::move(textArgument));
        }

        m_bidiProcessor->logDomainNotifier().entryAdded("console"_s, level, source.releaseNonNull(), text, milliseconds, logEntryStackTrace(stackFrames), method, WTF::move(args));
    });
}
#endif // ENABLE(WEBDRIVER_BIDI)

void WebAutomationSession::didEnsureAutomationSessionProxy(WebProcessProxy& process)
{
#if ENABLE(WEBDRIVER_BIDI)
    if (m_logEntriesEnabled)
        process.send(Messages::WebAutomationSessionProxy::SetLogEntriesEnabled(true), 0);
    if (m_networkEventsEnabled)
        process.send(Messages::WebAutomationSessionProxy::SetNetworkEventsEnabled(true), 0);
#else
    UNUSED_PARAM(process);
#endif
}

#if ENABLE(WEBDRIVER_BIDI)
void WebAutomationSession::bidiSubscriptionsDidChange()
{
    RefPtr processPool = m_processPool;

    bool logEntriesEnabled = m_bidiProcessor->hasSubscriptionToEvent(BidiEventNames::Log::EntryAdded);
    if (logEntriesEnabled != m_logEntriesEnabled) {
        m_logEntriesEnabled = logEntriesEnabled;
        if (processPool)
            processPool->sendToAllProcesses(Messages::WebAutomationSessionProxy::SetLogEntriesEnabled(logEntriesEnabled));
    }

    bool networkEventsEnabled = std::ranges::any_of(std::array { BidiEventNames::Network::BeforeRequestSent, BidiEventNames::Network::ResponseStarted, BidiEventNames::Network::ResponseCompleted, BidiEventNames::Network::FetchError }, [&](auto eventName) {
        return m_bidiProcessor->hasSubscriptionToEvent(eventName);
    });
    if (networkEventsEnabled != m_networkEventsEnabled) {
        m_networkEventsEnabled = networkEventsEnabled;
        // Processes stop reporting loads, so the loads in flight will never complete.
        if (!networkEventsEnabled)
            m_bidiProcessor->networkAgent().forgetRequests();
        if (processPool)
            processPool->sendToAllProcesses(Messages::WebAutomationSessionProxy::SetNetworkEventsEnabled(networkEventsEnabled));
    }
}

static WebCore::ScopedResourceLoaderIdentifier scopedLoaderIdentifier(IPC::Connection& connection, WebCore::ResourceLoaderIdentifier loaderID)
{
    // The process that reports a load is the one that started it, so its identifier qualifies the load's.
    return WebCore::ScopedResourceLoaderIdentifier { loaderID, WebProcessProxy::fromConnection(connection)->coreProcessIdentifier() };
}

void WebAutomationSession::networkRequestWillBeSent(IPC::Connection& connection, WebCore::FrameIdentifier frameID, WebCore::ResourceLoaderIdentifier loaderID, WebCore::ResourceRequest&& request, WebCore::ResourceResponse&& redirectResponse, std::optional<uint64_t> bodySize, WebCore::FetchOptionsDestination destination, String&& initiatorType, WallTime timestamp)
{
    // A process may report a load before it learns that no subscription includes a network event anymore.
    if (!m_networkEventsEnabled)
        return;

    RefPtr frame = frameControlledBySession(*this, connection, frameID);
    if (!frame)
        return;

    m_bidiProcessor->networkAgent().requestWillBeSent(*frame, scopedLoaderIdentifier(connection, loaderID), request, redirectResponse, bodySize, destination, initiatorType, timestamp);
}

void WebAutomationSession::networkResponseReceived(IPC::Connection& connection, WebCore::ResourceLoaderIdentifier loaderID, WebCore::ResourceResponse&& response, WallTime timestamp)
{
    if (!m_networkEventsEnabled)
        return;

    m_bidiProcessor->networkAgent().responseReceived(scopedLoaderIdentifier(connection, loaderID), response, timestamp);
}

void WebAutomationSession::networkLoadFinished(IPC::Connection& connection, WebCore::ResourceLoaderIdentifier loaderID, WebCore::NetworkLoadMetrics&& metrics, WallTime timestamp)
{
    if (!m_networkEventsEnabled)
        return;

    m_bidiProcessor->networkAgent().loadFinished(scopedLoaderIdentifier(connection, loaderID), metrics, timestamp);
}

void WebAutomationSession::networkLoadFailed(IPC::Connection& connection, WebCore::ResourceLoaderIdentifier loaderID, WebCore::ResourceError&& error, WallTime timestamp)
{
    if (!m_networkEventsEnabled)
        return;

    m_bidiProcessor->networkAgent().loadFailed(scopedLoaderIdentifier(connection, loaderID), error, timestamp);
}

void WebAutomationSession::scriptRealmCreated(IPC::Connection& connection, WebCore::FrameIdentifier frameID, RealmIdentifier realmIdentifier, IPC::Untrusted<WebCore::SecurityOriginData>&& untrustedOrigin)
{
    Ref process = WebProcessProxy::fromConnection(connection);
    MESSAGE_CHECK_BASE(realmIdentifier.processIdentifier() == process->coreProcessIdentifier(), connection);

    RefPtr frame = frameControlledBySession(*this, connection, frameID);
    if (!frame)
        return;

    auto browsingContext = effectiveHandleForWebFrameProxy(*frame);
    if (browsingContext.isEmpty())
        return;

    RefPtr page = frame->page();
    if (!page)
        return;

    auto& scriptAgent = m_bidiProcessor->scriptAgent();
    MESSAGE_CHECK_BASE(!scriptAgent.activeRealms().contains(realmIdentifier), connection);

    // Not security sensitive because it labels a realm for the automation client which already has full control of the browser.
    auto origin = WTF::move(untrustedOrigin).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::NotSecuritySensitive);
    scriptAgent.notifyRealmCreatedFromBrowsingContext(realmIdentifier, frameID, browsingContext, handleForWebPageProxy(*page), bidiUserContextForPage(*page), origin);
}

void WebAutomationSession::scriptRealmDestroyed(IPC::Connection& connection, WebCore::FrameIdentifier frameID, RealmIdentifier realmIdentifier)
{
    Ref process = WebProcessProxy::fromConnection(connection);
    MESSAGE_CHECK_BASE(realmIdentifier.processIdentifier() == process->coreProcessIdentifier(), connection);

    // Look up the realm in m_activeRealms to get its browsing context.
    // This avoids a race where the IPC message arrives after WebFrameProxy is destroyed
    // (common for iframe removal and cross-process navigations).
    auto& scriptAgent = m_bidiProcessor->scriptAgent();
    auto it = scriptAgent.activeRealms().find(realmIdentifier);
    if (it == scriptAgent.activeRealms().end())
        return; // Realm not found or already destroyed.

    MESSAGE_CHECK_BASE(it->value.type == Inspector::Protocol::BidiScript::RealmType::Window, connection);
    MESSAGE_CHECK_BASE(it->value.context.has_value(), connection);
    MESSAGE_CHECK_BASE(it->value.frameIdentifier == frameID, connection);
    scriptAgent.notifyRealmDestroyedFromBrowsingContext(realmIdentifier, *it->value.context);
}

void WebAutomationSession::scriptDedicatedWorkerRealmCreated(IPC::Connection& connection, const String& workerIdentifier, WebCore::FrameIdentifier ownerFrameIdentifier, RealmIdentifier realmIdentifier, RealmIdentifier ownerRealmIdentifier, IPC::Untrusted<WebCore::SecurityOriginData>&& untrustedOrigin)
{
    Ref process = WebProcessProxy::fromConnection(connection);
    MESSAGE_CHECK_BASE(realmIdentifier.processIdentifier() == process->coreProcessIdentifier(), connection);
    MESSAGE_CHECK_BASE(ownerRealmIdentifier.processIdentifier() == process->coreProcessIdentifier(), connection);
    MESSAGE_CHECK_BASE(realmIdentifier != ownerRealmIdentifier, connection);

    RefPtr ownerFrame = frameControlledBySession(*this, connection, ownerFrameIdentifier);
    if (!ownerFrame)
        return;

    if (!ownerFrame->isMainFrame())
        return;

    RefPtr page = ownerFrame->page();
    if (!page)
        return;

    auto ownerBrowsingContext = m_webPageHandleMap.getOptional(page->identifier());
    if (!ownerBrowsingContext)
        return;

    auto& scriptAgent = m_bidiProcessor->scriptAgent();
    auto ownerRealmIterator = scriptAgent.activeRealms().find(ownerRealmIdentifier);
    if (ownerRealmIterator == scriptAgent.activeRealms().end())
        return;

    MESSAGE_CHECK_BASE(ownerRealmIterator->value.type == Inspector::Protocol::BidiScript::RealmType::Window, connection);
    MESSAGE_CHECK_BASE(ownerRealmIterator->value.frameIdentifier == ownerFrameIdentifier, connection);
    MESSAGE_CHECK_BASE(ownerRealmIterator->value.context.has_value(), connection);
    MESSAGE_CHECK_BASE(*ownerRealmIterator->value.context == *ownerBrowsingContext, connection);

    if (auto existingWorkerMatches = scriptAgent.dedicatedWorkerRealmMatches(realmIdentifier, workerIdentifier, ownerFrameIdentifier, ownerRealmIdentifier))
        MESSAGE_CHECK_BASE(*existingWorkerMatches, connection);
    else
        MESSAGE_CHECK_BASE(!scriptAgent.activeRealms().contains(realmIdentifier), connection);

    // Not security sensitive because it labels a realm for the automation client which already has full control of the browser.
    auto origin = WTF::move(untrustedOrigin).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::NotSecuritySensitive);
    scriptAgent.notifyRealmCreatedFromWorker(workerIdentifier, ownerFrameIdentifier, realmIdentifier, ownerRealmIdentifier, *ownerBrowsingContext, origin);
}

void WebAutomationSession::scriptDedicatedWorkerRealmDestroyed(IPC::Connection& connection, const String& workerIdentifier, WebCore::FrameIdentifier ownerFrameIdentifier, RealmIdentifier realmIdentifier, RealmIdentifier ownerRealmIdentifier)
{
    Ref process = WebProcessProxy::fromConnection(connection);
    MESSAGE_CHECK_BASE(realmIdentifier.processIdentifier() == process->coreProcessIdentifier(), connection);
    MESSAGE_CHECK_BASE(ownerRealmIdentifier.processIdentifier() == process->coreProcessIdentifier(), connection);
    MESSAGE_CHECK_BASE(realmIdentifier != ownerRealmIdentifier, connection);

    auto& scriptAgent = m_bidiProcessor->scriptAgent();
    auto existingWorkerMatches = scriptAgent.dedicatedWorkerRealmMatches(realmIdentifier, workerIdentifier, ownerFrameIdentifier, ownerRealmIdentifier);
    if (!existingWorkerMatches)
        return;

    MESSAGE_CHECK_BASE(*existingWorkerMatches, connection);
    scriptAgent.notifyRealmDestroyedFromWorker(workerIdentifier, ownerFrameIdentifier, realmIdentifier, ownerRealmIdentifier);
}
#endif

#if !PLATFORM(COCOA) && !USE(CAIRO) && !USE(SKIA)
std::optional<String> WebAutomationSession::platformGetBase64EncodedPNGData(ShareableBitmap::Handle&&)
{
    return std::nullopt;
}

std::optional<String> WebAutomationSession::platformGetBase64EncodedPNGData(const ViewSnapshot&)
{
    return std::nullopt;
}
#endif // !PLATFORM(COCOA) && !USE(CAIRO) && !USE(SKIA)

#if !PLATFORM(COCOA)
std::optional<String> WebAutomationSession::platformGenerateLocalFilePathForRemoteFile(const String&, const String&)
{
    return std::nullopt;
}
#endif // !PLATFORM(COCOA)

} // namespace WebKit
