/*
 * Copyright (C) 2010-2025 Apple Inc. All rights reserved.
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
#include "WebInspectorBackend.h"

#include "EmulationManager.h"
#include "FrameNetworkAgentProxy.h"
#include "NetworkInterceptionSink.h"
#include "PageAgentProxy.h"
#include "WebFrame.h"
#include "WebInspectorBackendMessages.h"
#include "WebInspectorBackendProxyMessages.h"
#include "WebInspectorUIMessages.h"
#include "WebPage.h"
#include "WebProcess.h"
#include <JavaScriptCore/ContentSearchUtilities.h>
#include <JavaScriptCore/InspectorProtocolObjects.h>
#include <JavaScriptCore/RegularExpression.h>
#include <WebCore/CachedResource.h>
#include <WebCore/Chrome.h>
#include <WebCore/Document.h>
#include <WebCore/DocumentLoader.h>
#include <WebCore/DocumentPage.h>
#include <WebCore/DocumentView.h>
#include <WebCore/FrameDestructionObserverInlines.h>
#include <WebCore/FrameInspectorController.h>
#include <WebCore/FrameLoadRequest.h>
#include <WebCore/FrameLoader.h>
#include <WebCore/FrameSnapshotting.h>
#include <WebCore/GraphicsContext.h>
#include <WebCore/ImageBuffer.h>
#include <WebCore/ImageBufferParameters.h>
#include <WebCore/ImageUtilities.h>
#include <WebCore/InspectorFrontendClient.h>
#include <WebCore/InspectorIdentifierRegistry.h>
#include <WebCore/InspectorPageAgent.h>
#include <WebCore/InspectorResourceUtilities.h>
#include <WebCore/InstrumentingAgents.h>
#include <WebCore/LocalFrame.h>
#include <WebCore/LocalFrameInlines.h>
#include <WebCore/LocalFrameView.h>
#include <WebCore/NavigationAction.h>
#include <WebCore/NodeDocument.h>
#include <WebCore/NotImplemented.h>
#include <WebCore/Page.h>
#include <WebCore/PageInspectorController.h>
#include <WebCore/RenderObject.h>
#include <WebCore/ScriptController.h>
#include <WebCore/Settings.h>
#include <WebCore/WebInjectedScriptManager.h>
#include <WebCore/WindowFeatures.h>
#include <wtf/Borrow.h>
#include <wtf/CallbackAggregator.h>
#include <wtf/HashSet.h>
#include <wtf/URL.h>
#include <wtf/text/StringHash.h>

static const float minimumAttachedHeight = 250;
static const float maximumAttachedHeightRatio = 0.75;
static const float minimumAttachedWidth = 500;

namespace WebKit {
using namespace WebCore;

Ref<WebInspectorBackend> WebInspectorBackend::create(WebPage& page)
{
    return adoptRef(*new WebInspectorBackend(page));
}

WebInspectorBackend::WebInspectorBackend(WebPage& page)
    : m_page(page)
    , m_emulationManager(Inspector::EmulationManager::create(*this))
    , m_resourceDataStore(makeUniqueRef<BackendResourceDataStore>(BackendResourceDataStore::Settings { }))
{
}

WebInspectorBackend::~WebInspectorBackend()
{
    tearDownInstrumentation();
    ASSERT(!m_hasRemoteInstrumentationConnection);

    if (RefPtr frontendConnection = m_frontendConnection)
        frontendConnection->invalidate();
}

WebPage* WebInspectorBackend::page() const
{
    return m_page.get();
}

void WebInspectorBackend::openLocalInspectorFrontend()
{
    protect(WebProcess::singleton().parentProcessConnection())->send(Messages::WebInspectorBackendProxy::RequestOpenLocalInspectorFrontend(), m_page->identifier());
}

void WebInspectorBackend::setFrontendConnection(IPC::Connection::Handle&& connectionHandle)
{
    // We might receive multiple updates if this web process got swapped into a WebPageProxy
    // shortly after another process established the connection.
    if (RefPtr frontendConnection = std::exchange(m_frontendConnection, nullptr))
        frontendConnection->invalidate();

    if (!connectionHandle)
        return;

    Ref frontendConnection = IPC::Connection::createClientConnection(IPC::Connection::Identifier { WTF::move(connectionHandle) });
    m_frontendConnection = frontendConnection.copyRef();
    frontendConnection->open(*this);

    for (auto& callback : borrow(m_frontendConnectionActions).get())
        callback(frontendConnection.get());
    m_frontendConnectionActions.clear();
}

void WebInspectorBackend::closeFrontendConnection()
{
    protect(WebProcess::singleton().parentProcessConnection())->send(Messages::WebInspectorBackendProxy::DidClose(), m_page->identifier());

    // If we tried to close the frontend before it was created, then no connection exists yet.
    if (RefPtr frontendConnection = m_frontendConnection) {
        frontendConnection->invalidate();
        m_frontendConnection = nullptr;
    }

    m_frontendConnectionActions.clear();

    m_attached = false;
    m_previousCanAttach = false;
}

void WebInspectorBackend::bringToFront()
{
    protect(WebProcess::singleton().parentProcessConnection())->send(Messages::WebInspectorBackendProxy::BringToFront(), m_page->identifier());
}

void WebInspectorBackend::whenFrontendConnectionEstablished(Function<void(IPC::Connection&)>&& callback)
{
    if (RefPtr connection = m_frontendConnection) {
        callback(*connection);
        return;
    }

    m_frontendConnectionActions.append(WTF::move(callback));
}

// Called by WebInspectorBackend messages
void WebInspectorBackend::show(CompletionHandler<void(bool success)>&& completionHandler)
{
    if (!m_page->corePage()) {
        completionHandler(false);
        return;
    }

    protect(m_page->corePage()->inspectorController())->show();
    completionHandler(true);
}

void WebInspectorBackend::close()
{
    if (!m_page->corePage())
        return;

    // Close could be called multiple times during teardown.
    if (!m_frontendConnection)
        return;

    closeFrontendConnection();
}

void WebInspectorBackend::disconnectFromPage()
{
    // WebPage::close() can run in a nested run loop while WebPage::dispatchMessage() still holds a ref to this backend.
    tearDownInstrumentation();
    close();
}

void WebInspectorBackend::tearDownInstrumentation()
{
    disableNetworkInstrumentation();

    // Don't call disablePageInstrumentation(): its applyLocally() would run media query listeners in the closing page.
    m_framePageAgentProxies.clear();
    m_pageInstrumentationEnabled = false;
    updateRemoteInstrumentation();
}

void WebInspectorBackend::evaluateScriptForTest(const String& script)
{
    if (!m_page->corePage())
        return;

    protect(m_page->corePage()->inspectorController())->evaluateForTestInFrontend(script);
}

void WebInspectorBackend::showConsole()
{
    if (!m_page->corePage())
        return;

    whenFrontendConnectionEstablished([](auto& frontendConnection) {
        frontendConnection.send(Messages::WebInspectorUI::ShowConsole(), 0);
    });
}

void WebInspectorBackend::showResources()
{
    if (!m_page->corePage())
        return;

    whenFrontendConnectionEstablished([](auto& frontendConnection) {
        frontendConnection.send(Messages::WebInspectorUI::ShowResources(), 0);
    });
}

void WebInspectorBackend::showMainResourceForFrame(WebCore::FrameIdentifier frameIdentifier)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameIdentifier);
    if (!frame)
        return;

    if (!m_page->corePage())
        return;

    String inspectorFrameIdentifier = protect(protect(m_page->corePage()->inspectorController())->ensurePageAgent())->frameId(protect(frame->coreLocalFrame()).get());

    whenFrontendConnectionEstablished([inspectorFrameIdentifier](auto& frontendConnection) {
        frontendConnection.send(Messages::WebInspectorUI::ShowMainResourceForFrame(inspectorFrameIdentifier), 0);
    });
}

void WebInspectorBackend::startPageProfiling()
{
    if (!m_page->corePage())
        return;

    whenFrontendConnectionEstablished([](auto& frontendConnection) {
        frontendConnection.send(Messages::WebInspectorUI::StartPageProfiling(), 0);
    });
}

void WebInspectorBackend::stopPageProfiling()
{
    if (!m_page->corePage())
        return;

    whenFrontendConnectionEstablished([](auto& frontendConnection) {
        frontendConnection.send(Messages::WebInspectorUI::StopPageProfiling(), 0);
    });
}

void WebInspectorBackend::startElementSelection()
{
    if (!m_page->corePage())
        return;

    whenFrontendConnectionEstablished([](auto& frontendConnection) {
        frontendConnection.send(Messages::WebInspectorUI::StartElementSelection(), 0);
    });
}

void WebInspectorBackend::stopElementSelection()
{
    if (!m_page->corePage())
        return;

    whenFrontendConnectionEstablished([](auto& frontendConnection) {
        frontendConnection.send(Messages::WebInspectorUI::StopElementSelection(), 0);
    });
}

void WebInspectorBackend::elementSelectionChanged(bool active)
{
    m_isElementSelectionActive = active;
    protect(WebProcess::singleton().parentProcessConnection())->send(Messages::WebInspectorBackendProxy::ElementSelectionChanged(active), m_page->identifier());
}

void WebInspectorBackend::timelineRecordingChanged(bool active)
{
    protect(WebProcess::singleton().parentProcessConnection())->send(Messages::WebInspectorBackendProxy::TimelineRecordingChanged(active), m_page->identifier());
}

void WebInspectorBackend::takeTimelineScreenshot(const WebCore::IntRect& rect, double timestamp, CompletionHandler<void()>&& completionHandler)
{
    // The UI process takes the screenshot of every process's frames and sends the record to the frontend itself.
    protect(WebProcess::singleton().parentProcessConnection())->sendWithAsyncReply(Messages::WebInspectorBackendProxy::TakeTimelineScreenshot(rect, timestamp), WTF::move(completionHandler), m_page->identifier());
}

void WebInspectorBackend::showPaintRectsChanged(bool show)
{
    // Forward the main-frame process's paint-rects toggle to the UIProcess, which fans it out to the
    // cross-origin subframe processes via ProxyingPageAgent (the frontend's Page domain only reaches
    // this main-frame process).
    protect(WebProcess::singleton().parentProcessConnection())->send(Messages::WebInspectorBackendProxy::ShowPaintRectsChanged(show), m_page->identifier());
}

void WebInspectorBackend::pageTargetEmulatedMediaChanged(const String& media)
{
    // Relay a page-target Page.setEmulatedMedia, which this main-frame process already applied, to the UIProcess, whose
    // ProxyingPageAgent sends it to the cross-origin subframe processes (a page-target command only reaches this one).
    protect(WebProcess::singleton().parentProcessConnection())->send(Messages::WebInspectorBackendProxy::PageTargetEmulatedMediaChanged(media), m_page->identifier());
}

void WebInspectorBackend::setDeveloperPreferenceOverride(InspectorBackendClient::DeveloperPreference developerPreference, std::optional<bool> overrideValue)
{
    protect(WebProcess::singleton().parentProcessConnection())->send(Messages::WebInspectorBackendProxy::SetDeveloperPreferenceOverride(developerPreference, overrideValue), m_page->identifier());
}

#if ENABLE(INSPECTOR_NETWORK_THROTTLING)

void WebInspectorBackend::setEmulatedConditions(std::optional<uint64_t> bandwidthBytesPerSecond, Seconds latency)
{
    protect(WebProcess::singleton().parentProcessConnection())->send(Messages::WebInspectorBackendProxy::SetEmulatedConditions(bandwidthBytesPerSecond, latency), m_page->identifier());
}

#endif // ENABLE(INSPECTOR_NETWORK_THROTTLING)

// FIXME <https://webkit.org/b/283435>: Remove this unused canAttachWindow function. Its return value is no longer used
// or respected by the UI process.
bool WebInspectorBackend::canAttachWindow()
{
    if (!m_page->corePage())
        return false;

    // Don't allow attaching to another inspector -- two inspectors in one window is too much!
    if (m_page->isInspectorPage())
        return false;

    // If we are already attached, allow attaching again to allow switching sides.
    if (m_attached)
        return true;

    // Don't allow the attach if the window would be too small to accommodate the minimum inspector size.
    RefPtr localMainFrame = RefPtr { m_page.get() }->localMainFrame();
    if (!localMainFrame)
        return false;
    unsigned inspectedPageHeight = protect(localMainFrame->view())->visibleHeight();
    unsigned inspectedPageWidth = protect(localMainFrame->view())->visibleWidth();
    unsigned maximumAttachedHeight = inspectedPageHeight * maximumAttachedHeightRatio;
    return minimumAttachedHeight <= maximumAttachedHeight && minimumAttachedWidth <= inspectedPageWidth;
}

void WebInspectorBackend::updateDockingAvailability()
{
    if (m_attached)
        return;

    bool canAttachWindow = this->canAttachWindow();
    if (m_previousCanAttach == canAttachWindow)
        return;

    m_previousCanAttach = canAttachWindow;

    protect(WebProcess::singleton().parentProcessConnection())->send(Messages::WebInspectorBackendProxy::AttachAvailabilityChanged(canAttachWindow), m_page->identifier());
}

static void forEachLocalOrProvisionalFrame(Page& page, NOESCAPE const Function<void(LocalFrame&)>& function)
{
    Vector<Ref<LocalFrame>> frames;
    for (RefPtr frame = &page.mainFrame(); frame; frame = frame->tree().traverseNext()) {
        RefPtr localFrame = dynamicDowncast<LocalFrame>(*frame);
        if (!localFrame) {
            if (RefPtr webFrame = WebFrame::fromCoreFrame(*frame))
                localFrame = webFrame->provisionalFrame();
        }
        if (localFrame)
            frames.append(localFrame.releaseNonNull());
    }

    for (auto& frame : borrow(frames))
        function(frame);
}

void WebInspectorBackend::ensureInstrumentationForFrame(LocalFrame& frame)
{
    ensureNetworkInstrumentationForFrame(frame);
    ensurePageInstrumentationForFrame(frame);
}

void WebInspectorBackend::ensureNetworkInstrumentationForFrame(LocalFrame& frame)
{
    if (!m_networkInstrumentationEnabled)
        return;

    auto frameID = frame.frameID();
    if (m_frameNetworkAgentProxies.contains(frameID))
        return;

    RefPtr page = m_page.get();
    if (!page)
        return;

    RefPtr corePage = page->corePage();
    if (!corePage)
        return;

    auto& pageInspectorController = corePage->inspectorController();
    auto& frameController = frame.inspectorController();
    Inspector::AgentContext baseContext = {
        frameController,
        pageInspectorController.injectedScriptManager(),
        pageInspectorController.frontendRouter(),
        pageInspectorController.backendDispatcher()
    };
    Ref instrumentingAgents = frameController.instrumentingAgents();
    WebAgentContext webContext = {
        baseContext,
        instrumentingAgents.get()
    };

    CheckedRef resourceDataStore = m_resourceDataStore.get();
    auto proxy = makeUnique<FrameNetworkAgentProxy>(webContext, *page, frameID, resourceDataStore.get(), m_extraRequestHeaders);
    std::ignore = proxy->enable();
    m_frameNetworkAgentProxies.add(frameID, WTF::move(proxy));
}

void WebInspectorBackend::updateRemoteInstrumentation()
{
    bool shouldConnect = m_networkInstrumentationEnabled || m_pageInstrumentationEnabled;
    if (m_hasRemoteInstrumentationConnection == shouldConnect)
        return;

    RefPtr page = m_page;
    RefPtr corePage = page ? page->corePage() : nullptr;
    if (!corePage)
        return;

    m_hasRemoteInstrumentationConnection = shouldConnect;
    if (shouldConnect)
        corePage->inspectorController().connectRemoteInstrumentation();
    else
        corePage->inspectorController().disconnectRemoteInstrumentation();
}

void WebInspectorBackend::enableNetworkInstrumentation()
{
    if (!m_page)
        return;

    RefPtr corePage = m_page->corePage();
    if (!corePage)
        return;

    if (!m_networkInstrumentationEnabled) {
        m_networkInstrumentationEnabled = true;
        corePage->settings().setDeveloperExtrasEnabled(true);
        updateRemoteInstrumentation();

        // Use the page's content size limit, and buffer certificates only when the page opts in, matching PageNetworkAgent.
        CheckedRef resourceDataStore = m_resourceDataStore;
        resourceDataStore->setMaximumResourcesContentSize(corePage->settings().inspectorMaximumResourcesContentSize() * MB);
        resourceDataStore->setSupportsShowingCertificate(corePage->settings().inspectorSupportsShowingCertificate());
    }

    forEachLocalOrProvisionalFrame(*corePage, [&](LocalFrame& frame) {
        ensureNetworkInstrumentationForFrame(frame);
    });
}

void WebInspectorBackend::disableNetworkInstrumentation()
{
    if (!m_networkInstrumentationEnabled)
        return;

    m_frameNetworkAgentProxies.clear();
    m_networkInstrumentationEnabled = false;
    CheckedRef { m_resourceDataStore }->clear();

    // Reset latched Network overrides so nothing persists past inspection. The caching flag lives
    // on the Page and would otherwise stay disabled with no inspector attached. Mirrors
    // InspectorNetworkAgent::disable().
    m_extraRequestHeaders.clear();
    m_resourceCachingDisabled = false;
    CheckedRef { m_resourceDataStore }->setClearResourceDataOnNavigate(true);

    if (!m_page)
        return;

    if (RefPtr corePage = m_page->corePage())
        corePage->setResourceCachingDisabledByWebInspector(false);

    updateRemoteInstrumentation();

    // Loads that Web Inspector paused go on unchanged once nobody can resolve them.
    if (RefPtr page = m_page)
        page->networkInterceptionSink().continueInspectorPauses();
}

void WebInspectorBackend::removeInstrumentationForFrame(LocalFrame& frame)
{
    auto frameID = frame.frameID();
    m_frameNetworkAgentProxies.remove(frameID);
    m_framePageAgentProxies.remove(frameID);

    // Tear down the frame's paint-rect overlay (if it owned one). The overlay is held by the page
    // overlay controller, so it wouldn't be released just by the proxy above going away.
    if (RefPtr corePage = m_page ? m_page->corePage() : nullptr) {
        if (auto* client = corePage->inspectorController().inspectorBackendClient())
            client->willDestroyFrameOverlays(frame);
    }
}

void WebInspectorBackend::removeInstrumentationForDestroyedFrame(LocalFrame& frame)
{
    // A proxy unregisters from the frame's InstrumentingAgents when destroyed, so it must go while they are alive.
    // A FrameIdentifier names the logical frame, not this LocalFrame, so only remove a proxy registered on this frame's agents.
    Ref agents = frame.inspectorController().instrumentingAgents();
    auto frameID = frame.frameID();

    if (auto it = m_frameNetworkAgentProxies.find(frameID); it != m_frameNetworkAgentProxies.end() && agents->enabledNetworkProxy() == it->value.get())
        m_frameNetworkAgentProxies.remove(it);

    if (auto it = m_framePageAgentProxies.find(frameID); it != m_framePageAgentProxies.end() && agents->enabledPageProxy() == it->value.get())
        m_framePageAgentProxies.remove(it);
}

void WebInspectorBackend::getResponseBody(ResourceLoaderIdentifier resourceID, CompletionHandler<void(std::expected<std::pair<String, bool>, String>&&)>&& completionHandler)
{
    CheckedRef resourceDataStore = m_resourceDataStore.get();
    auto result = resourceDataStore->getResponseBody(resourceID);
    // ProxyingNetworkAgent reads an empty error as the AsyncReplyError connection-loss sentinel, so
    // every genuine failure here must carry a non-empty message.
    // FIXME: <https://webkit.org/b/320234> The sibling proxying replies (Page.getResourceContent,
    // Page.searchInResource) still use a bare error-string reply and should adopt this same
    // Expected-based discriminator.
    ASSERT(result.has_value() || !result.error().isEmpty());
    completionHandler(WTF::move(result));
}

void WebInspectorBackend::getSerializedCertificate(ResourceLoaderIdentifier resourceID, CompletionHandler<void(std::expected<String, String>&&)>&& completionHandler)
{
    CheckedRef resourceDataStore = m_resourceDataStore.get();
    auto result = resourceDataStore->getSerializedCertificate(resourceID);
    // See getResponseBody: a genuine failure must carry a non-empty message (empty is connection loss).
    ASSERT(result.has_value() || !result.error().isEmpty());
    completionHandler(WTF::move(result));
}

void WebInspectorBackend::resolveWebSocket(uint64_t channelID, const String& objectGroup, CompletionHandler<void(std::expected<String, String>&&)>&& completionHandler)
{
    RefPtr page = m_page;
    RefPtr corePage = page ? page->corePage() : nullptr;
    if (!corePage) {
        completionHandler(makeUnexpected("Inspected page is gone"_s));
        return;
    }

    auto result = Inspector::ResourceUtilities::resolveWebSocketInFrame(*corePage, channelID, objectGroup);
    if (!result) {
        ASSERT(!result.error().isEmpty());
        completionHandler(makeUnexpected(result.error()));
        return;
    }

    Ref remoteObject = WTF::move(result.value());
    completionHandler(remoteObject->toJSONString());
}

void WebInspectorBackend::loadResource(WebCore::FrameIdentifier frameID, const String& url, CompletionHandler<void(std::expected<std::tuple<String, String, int>, String>&&)>&& completionHandler)
{
    // Site Isolation load leg for Network.loadResource: ProxyingNetworkAgent already routed this to
    // the frame's hosting process, so resolve the frame locally and run the load in its document
    // context. Failures carry a non-empty error string (empty is reserved for the connection-loss
    // AsyncReplyError; see WebInspectorBackend.messages.in).
    RefPtr webFrame = WebProcess::singleton().webFrame(frameID);
    if (!webFrame) {
        completionHandler(makeUnexpected("Frame not found in this process"_s));
        return;
    }

    RefPtr localFrame = webFrame->coreLocalFrame();
    if (!localFrame) {
        completionHandler(makeUnexpected("Frame is not local to this process"_s));
        return;
    }

    RefPtr document = localFrame->document();
    if (!document) {
        completionHandler(makeUnexpected("No document for frame"_s));
        return;
    }

    Inspector::ResourceUtilities::loadResource(*document, url, WTF::move(completionHandler));
}

// Convert the JSON protocol matches from ContentSearchUtilities::searchInTextByLines into the plain
// typed-IPC mirror, so the UIProcess rebuilds the protocol objects on its side (as with FrameResource).
static Vector<Inspector::SearchMatch> convertSearchMatches(JSON::ArrayOf<Inspector::Protocol::GenericTypes::SearchMatch>& matches)
{
    auto length = matches.length();
    Vector<Inspector::SearchMatch> result(ReserveCapacityTag { }, length);
    for (size_t i = 0; i < length; ++i) {
        RefPtr object = matches.get(i)->asObject();
        if (!object)
            continue;
        Inspector::SearchMatch match;
        if (auto lineNumber = object->getInteger("lineNumber"_s))
            match.lineNumber = *lineNumber;
        match.lineContent = object->getString("lineContent"_s);
        result.append(WTF::move(match));
    }
    return result;
}

void WebInspectorBackend::searchInRequest(WebCore::ResourceLoaderIdentifier resourceID, const String& query, bool caseSensitive, bool isRegex, CompletionHandler<void(Vector<Inspector::SearchMatch>&&, String&& errorString)>&& completionHandler)
{
    // Mirrors InspectorNetworkAgent::searchInRequest, reading from this process's
    // BackendResourceDataStore (the Site Isolation analog of NetworkResourcesData).
    CheckedRef resourceDataStore = m_resourceDataStore.get();
    auto const* resourceData = resourceDataStore->data(resourceID);
    if (!resourceData) {
        completionHandler({ }, "Missing resource for given requestId"_s);
        return;
    }

    if (!resourceData->hasContent()) {
        completionHandler({ }, "Missing content of resource for given requestId"_s);
        return;
    }

    if (resourceData->base64Encoded()) {
        completionHandler({ }, "Search not supported on base64-encoded resource"_s);
        return;
    }

    auto matches = Inspector::ContentSearchUtilities::searchInTextByLines(resourceData->content().impl(), query.impl(), caseSensitive, isRegex);
    completionHandler(convertSearchMatches(matches.get()), String());
}

void WebInspectorBackend::searchInFrameResource(WebCore::FrameIdentifier frameID, const String& url, const String& query, bool caseSensitive, bool isRegex, CompletionHandler<void(Vector<Inspector::SearchMatch>&&, String&& errorString)>&& completionHandler)
{
    // Mirrors the frame+URL half of InspectorPageAgent::searchInResource: find the resource by URL
    // (main resource vs. cached resource) in this process's copy of the frame, then search its text.
    RefPtr webFrame = WebProcess::singleton().webFrame(frameID);
    if (!webFrame) {
        completionHandler({ }, "Frame not found in this process"_s);
        return;
    }
    RefPtr localFrame = webFrame->coreLocalFrame();
    if (!localFrame) {
        completionHandler({ }, "Frame is not local to this process"_s);
        return;
    }

    RefPtr loader = localFrame->loader().documentLoader();
    if (!loader) {
        completionHandler({ }, "No document loader for frame"_s);
        return;
    }

    URL parsedURL({ }, url.impl());

    String content;
    bool success = false;
    if (equalIgnoringFragmentIdentifier(parsedURL, loader->url()))
        success = Inspector::ResourceUtilities::mainResourceContent(localFrame.get(), false, &content);

    if (!success) {
        if (RefPtr resource = Inspector::ResourceUtilities::cachedResource(localFrame.get(), parsedURL)) {
            if (auto textContent = Inspector::ResourceUtilities::textContentForCachedResource(*resource)) {
                content = *textContent;
                success = true;
            }
        }
    }

    if (!success) {
        completionHandler({ }, String());
        return;
    }

    auto matches = Inspector::ContentSearchUtilities::searchInTextByLines(content.impl(), query.impl(), caseSensitive, isRegex);
    completionHandler(convertSearchMatches(matches.get()), String());
}

void WebInspectorBackend::searchInFramesAndRequests(Vector<WebCore::FrameIdentifier>&& frameIDsMoveIn, const String& query, bool caseSensitive, bool isRegex, CompletionHandler<void(Vector<Inspector::SearchResult>&&)>&& completionHandler)
{
    const auto frameIDs = WTF::move(frameIDsMoveIn);
    // Combines both halves of InspectorPageAgent::searchInResources for the frames this process
    // hosts: match each frame's cached subresources, and also this process's BackendResourceDataStore
    // (XHR/Fetch bodies). Consolidating them here collapses the legacy Page->Network cross-agent call.
    Vector<Inspector::SearchResult> results;

    // Track URLs seen in the cached-resource walk so the data-store walk can skip them: a resource
    // that is both a CachedResource and a tracked request is reported once. This intentionally
    // diverges from the legacy path, which double-counts it.
    // Caveat: the join key is a URL string, and a redirected resource has different URLs in the two
    // walks (request vs. final URL), so it can still be counted twice.
    HashSet<String> cachedResourceURLs;

    auto searchType = isRegex ? Inspector::ContentSearchUtilities::SearchType::Regex : Inspector::ContentSearchUtilities::SearchType::ContainsString;
    auto searchCaseSensitive = caseSensitive ? Inspector::ContentSearchUtilities::SearchCaseSensitive::Yes : Inspector::ContentSearchUtilities::SearchCaseSensitive::No;
    auto regex = Inspector::ContentSearchUtilities::createRegularExpressionForString(query.impl(), searchType, searchCaseSensitive);

    for (auto frameID : frameIDs) {
        RefPtr webFrame = WebProcess::singleton().webFrame(frameID);
        if (!webFrame)
            continue;
        RefPtr localFrame = webFrame->coreLocalFrame();
        if (!localFrame)
            continue;

        for (RefPtr cachedResource : Inspector::ResourceUtilities::cachedResourcesForFrame(localFrame.get())) {
            auto textContent = Inspector::ResourceUtilities::textContentForCachedResource(*cachedResource);
            if (!textContent)
                continue;
            String urlString = cachedResource->url().string();
            cachedResourceURLs.add(urlString);
            int matchesCount = Inspector::ContentSearchUtilities::countRegularExpressionMatches(regex, textContent->impl());
            if (!matchesCount)
                continue;
            Inspector::SearchResult result;
            result.url = urlString;
            result.frameID = frameID;
            result.matchesCount = matchesCount;
            results.append(WTF::move(result));
        }
    }

    CheckedRef resourceDataStore = m_resourceDataStore.get();
    resourceDataStore->forEach([&](const BackendResourceDataStore::ResourceData& entry) {
        if (!entry.hasContent() || entry.base64Encoded() || entry.url().isNull())
            return;
        // Skip entries already emitted by the cached-resource walk to avoid double-counting
        // (e.g. a stylesheet is both a CachedResource and a buffered data-store entry).
        if (cachedResourceURLs.contains(entry.url()))
            return;
        int matchesCount = Inspector::ContentSearchUtilities::countRegularExpressionMatches(regex, entry.content().impl());
        if (!matchesCount)
            return;
        Inspector::SearchResult result;
        result.url = entry.url();
        if (auto frameID = entry.frameID())
            result.frameID = *frameID;
        result.matchesCount = matchesCount;
        result.resourceID = entry.resourceID();
        results.append(WTF::move(result));
    });

    completionHandler(WTF::move(results));
}

void WebInspectorBackend::setExtraHTTPHeaders(WebCore::HTTPHeaderMap&& headers)
{
    // Each FrameNetworkAgentProxy reads this in willSendRequest, so frames created after this
    // arrives also apply it.
    m_extraRequestHeaders = WTF::move(headers);
}

void WebInspectorBackend::setResourceCachingDisabled(bool disabled)
{
    m_resourceCachingDisabled = disabled;

    // The flag lives on the Page, so one application covers every frame in this process.
    RefPtr page = m_page.get();
    if (RefPtr corePage = page ? page->corePage() : nullptr)
        corePage->setResourceCachingDisabledByWebInspector(disabled);
}

void WebInspectorBackend::setClearResourceDataOnNavigate(bool clearResourceDataOnNavigate)
{
    CheckedRef { m_resourceDataStore }->setClearResourceDataOnNavigate(clearResourceDataOnNavigate);
}

void WebInspectorBackend::ensurePageInstrumentationForFrame(LocalFrame& frame)
{
    if (!m_pageInstrumentationEnabled)
        return;

    auto frameID = frame.frameID();
    if (m_framePageAgentProxies.contains(frameID))
        return;

    RefPtr page = m_page.get();
    if (!page)
        return;

    RefPtr corePage = page->corePage();
    if (!corePage)
        return;

    // A frame detached from its page has already had removeInstrumentationForFrame(); a proxy installed
    // now would outlive its frame's InstrumentingAgents. Only check the page: a provisional frame is
    // instrumented before it is parented.
    if (frame.page() != corePage.get())
        return;

    // Register the PageAgentProxy on the frame's OWN InstrumentingAgents (mirroring
    // FrameNetworkAgentProxy in ensureNetworkInstrumentationForFrame), rather than the page's.
    // The frame's first commit dispatches frameNavigated via instrumentingAgents(frame),
    // which resolves the frame's own InstrumentingAgents; setting the slot there fires
    // the proxy directly without depending on the frame->page fallback. Under Site
    // Isolation a cross-origin child loads in a brand-new process whose page-level slot
    // is set up too late / via a fallback that doesn't fire, so the page-level + fallback
    // model never delivered the child's initial frameNavigated. See webkit.org/b/308896.
    auto& pageInspectorController = corePage->inspectorController();
    auto& frameController = frame.inspectorController();
    Inspector::AgentContext baseContext = {
        frameController,
        pageInspectorController.injectedScriptManager(),
        pageInspectorController.frontendRouter(),
        pageInspectorController.backendDispatcher()
    };
    Ref instrumentingAgents = frameController.instrumentingAgents();
    WebAgentContext webContext = {
        baseContext,
        instrumentingAgents.get()
    };

    auto proxy = makeUnique<PageAgentProxy>(webContext, *page);
    std::ignore = proxy->enable();

    // Seed the just-created proxy with the current toggle and script: a frame can commit after
    // they were fanned out, and would otherwise default to off.
    proxy->setShowPaintRects(m_showPaintRects);
    proxy->setBootstrapScript(m_bootstrapScript);

    m_framePageAgentProxies.add(frameID, WTF::move(proxy));
}

void WebInspectorBackend::suspendForDebugger(WebCore::DebuggerPauseSessionIdentifier sessionID)
{
    if (RefPtr corePage = m_page ? m_page->corePage() : nullptr)
        corePage->inspectorController().suspendForDebuggerSession(sessionID);
}

void WebInspectorBackend::resumeFromDebugger(WebCore::DebuggerPauseSessionIdentifier sessionID)
{
    if (RefPtr corePage = m_page ? m_page->corePage() : nullptr)
        corePage->inspectorController().resumeFromDebuggerSession(sessionID);
}

void WebInspectorBackend::enablePageInstrumentation()
{
    if (!m_page || !m_page->corePage())
        return;

    if (m_pageInstrumentationEnabled)
        return;

    m_pageInstrumentationEnabled = true;

    RefPtr corePage = m_page->corePage();
    corePage->settings().setDeveloperExtrasEnabled(true);
    updateRemoteInstrumentation();

    // Install every proxy before applying anything: applyLocally() can run page script synchronously
    // (media query change listeners), and that script can detach a frame later in the snapshot.
    forEachLocalOrProvisionalFrame(*corePage, [&](LocalFrame& frame) {
        ensurePageInstrumentationForFrame(frame);
    });

    // Already-committed frames resolved their style before their proxy existed, so apply any override
    // this process already holds. Frames created later resolve style under the proxy from the start.
    Ref emulationManager = m_emulationManager;
    corePage->forEachLocalFrame([&](LocalFrame& frame) {
        if (Inspector::EmulationManager::isFrameInPage(frame, *corePage))
            emulationManager->applyLocally(frame);
    });
}

void WebInspectorBackend::disablePageInstrumentation()
{
    if (!m_pageInstrumentationEnabled)
        return;

    // Clearing the map destroys each PageAgentProxy, whose destructor (via disable())
    // clears the enabledPageProxy slot on its frame's InstrumentingAgents. Without that,
    // a later frame commit in this process would dereference a freed pointer from
    // InspectorInstrumentation. The page is still alive here (this is an explicit
    // DisablePageInstrumentation IPC, not process teardown).
    m_framePageAgentProxies.clear();
    m_pageInstrumentationEnabled = false;
    updateRemoteInstrumentation();

    // Reset so a later re-enable seeds fresh proxies as off; the UIProcess ProxyingPageAgent also
    // resets on disable().
    m_showPaintRects = false;
    m_bootstrapScript = { };

    if (RefPtr corePage = m_page ? m_page->corePage() : nullptr) {
        for (auto& settingName : std::exchange(m_overriddenSettings, { })) {
            if (auto setting = Inspector::Protocol::Helpers::parseEnumValueFromString<Inspector::Protocol::Page::Setting>(settingName))
                InspectorPageAgent::applySettingOverride(*corePage, *setting, std::nullopt);
        }
    }

    // Clear every emulation override. The user preferences go back to the system values only when one was
    // set: without Site Isolation the InspectorPageAgent applies them itself, and this process never held one.
    Ref emulationManager = m_emulationManager;
    const auto& overrides = emulationManager->overrides();
    bool hadUserPreferences = overrides.prefersReducedMotion || overrides.prefersContrast || overrides.prefersDarkColorScheme;
    emulationManager->setOverrides({ });
    if (hadUserPreferences)
        emulationManager->applyUserPreferences();
    emulationManager->applyLocally();
}

void WebInspectorBackend::setShowPaintRects(bool show)
{
    // Remember it for frames that commit later (ensurePageInstrumentationForFrame), then drive every
    // per-frame proxy this process hosts; each draws its frame's paint rects locally.
    m_showPaintRects = show;
    for (auto& proxy : m_framePageAgentProxies.values())
        proxy->setShowPaintRects(show);
}

void WebInspectorBackend::setSettingOverride(const String& settingName, std::optional<bool> value)
{
    RefPtr corePage = m_page ? m_page->corePage() : nullptr;
    if (!corePage)
        return;

    auto setting = Inspector::Protocol::Helpers::parseEnumValueFromString<Inspector::Protocol::Page::Setting>(settingName);
    if (!setting || !InspectorPageAgent::applySettingOverride(*corePage, *setting, value))
        return;

    if (value)
        m_overriddenSettings.add(settingName);
    else
        m_overriddenSettings.remove(settingName);
}

void WebInspectorBackend::setBootstrapScript(const String& source)
{
    m_bootstrapScript = source;
    for (auto& proxy : borrow(m_framePageAgentProxies).values())
        proxy->setBootstrapScript(source);
}

void WebInspectorBackend::setEmulationOverrides(Inspector::EmulationOverrides&& overrides, CompletionHandler<void()>&& completionHandler)
{
    // Apply each materialized emulation override forwarded from the UIProcess; an absent value clears
    // the override. The per-frame PageAgentProxies read the emulated media type and the user agent back
    // through the EmulationManager in applyEmulatedMedia and applyUserAgentOverride, so there is nothing
    // to push to them here. Bail out only when no field changed (e.g. the catch-up send at registration
    // of values the creation parameters already carried). A user agent change needs no style update: it
    // reaches the next request and the next document.
    Ref emulationManager = m_emulationManager;
    const auto& current = emulationManager->overrides();
    bool emulatedMediaChanged = current.emulatedMedia != overrides.emulatedMedia;
    bool userAgentChanged = current.userAgent != overrides.userAgent;
    bool userPreferencesChanged = current.prefersReducedMotion != overrides.prefersReducedMotion
        || current.prefersContrast != overrides.prefersContrast
        || current.prefersDarkColorScheme != overrides.prefersDarkColorScheme;
    if (!emulatedMediaChanged && !userAgentChanged && !userPreferencesChanged) {
        completionHandler();
        return;
    }

    emulationManager->setOverrides(overrides);

    // The page's Settings and appearance updates already restyle its frames.
    if (userPreferencesChanged)
        emulationManager->applyUserPreferences();
    if (emulatedMediaChanged)
        emulationManager->applyLocally();

    completionHandler();
}

void WebInspectorBackend::getFrameResourceData(Vector<WebCore::FrameIdentifier>&& frameIDsMoveIn, CompletionHandler<void(Vector<std::pair<WebCore::FrameIdentifier, Inspector::FrameResourceData>>&&)>&& completionHandler)
{
    const auto frameIDs = WTF::move(frameIDsMoveIn);
    // Return, for each requested frame that is local to this WebContent process, its committed
    // document's protocol loaderId string (computed here via IdentifierRegistry so it matches the
    // live Network/Page events) and cached subresources. The UIProcess ProxyingPageAgent walks the
    // authoritative cross-process frame tree, groups frame IDs by hosting process, and asks each
    // process only for the frames it hosts; it then builds the Page.getResourceTree protocol objects
    // from this typed data under Site Isolation. Frames not local to this process are silently
    // skipped (another process answers for them). See webkit.org/b/308896.
    Vector<std::pair<WebCore::FrameIdentifier, Inspector::FrameResourceData>> resourcesByFrame(ReserveCapacityTag { }, frameIDs.size());

    for (auto frameID : frameIDs) {
        RefPtr webFrame = WebProcess::singleton().webFrame(frameID);
        if (!webFrame)
            continue;
        RefPtr localFrame = webFrame->coreLocalFrame();
        if (!localFrame)
            continue;

        Inspector::FrameResourceData frameData;
        if (RefPtr framePage = localFrame->page()) {
            Ref registry = framePage->inspectorController().identifierRegistry();
            RefPtr documentLoader = localFrame->loader().documentLoader();
            frameData.loaderId = registry->loaderId(documentLoader.get());
        }
        frameData.resources = Inspector::ResourceUtilities::buildResourceDataForFrame(*localFrame);
        resourcesByFrame.append({ frameID, WTF::move(frameData) });
    }

    completionHandler(WTF::move(resourcesByFrame));
}

void WebInspectorBackend::getFrameCookies(Vector<WebCore::FrameIdentifier>&& frameIDsMoveIn, CompletionHandler<void(Vector<WebCore::Cookie>&&)>&& completionHandler)
{
    const auto frameIDs = WTF::move(frameIDsMoveIn);
    // Return the cookies each requested frame local to this WebContent process would send to its document's URL and to its
    // cached same-site subresources' URLs, the lookup Page.getCookies does without Site Isolation. Cross-site subresource
    // URLs are skipped because the NetworkProcess refuses them for this process; the Storage tab never listed their
    // cookies, since it only has a section per frame host. The UIProcess InspectorStorageAgent asks each process only for
    // the frames it hosts and merges the results.
    ListHashSet<WebCore::Cookie> cookies;
    for (auto frameID : frameIDs) {
        RefPtr webFrame = WebProcess::singleton().webFrame(frameID);
        if (RefPtr localFrame = webFrame ? webFrame->coreLocalFrame() : nullptr)
            Inspector::ResourceUtilities::collectRawCookiesForFrame(*localFrame, cookies, Inspector::ResourceUtilities::SubresourceSites::FrameSiteOnly);
    }

    completionHandler(copyToVector(cookies));
}

void WebInspectorBackend::getFrameResourceContent(WebCore::FrameIdentifier frameID, const String& url, CompletionHandler<void(String&& content, bool base64Encoded, String&& errorString)>&& completionHandler)
{
    // Return the content of a resource hosted by this WebContent process, for the UIProcess
    // ProxyingPageAgent to serve Page.getResourceContent cross-process under Site Isolation.
    // The UIProcess routes this message to the frame's hosting process (parsed from the
    // process-qualified protocol frameId), so the frame is expected to be local here; a null
    // WebFrame / LocalFrame / DocumentLoader means the frame swapped or detached between the
    // request and this reply, which we surface as an errorString (unlike a lookup miss below,
    // this case has no InspectorPageAgent precedent to mimic).
    // Frame resolution mirrors searchInFrameResource() / getFrameResourceData().
    // See webkit.org/b/171780776.
    RefPtr webFrame = WebProcess::singleton().webFrame(frameID);
    if (!webFrame) {
        completionHandler(String(), false, "Frame not found in this process"_s);
        return;
    }
    RefPtr localFrame = webFrame->coreLocalFrame();
    if (!localFrame) {
        completionHandler(String(), false, "Frame is not local to this process"_s);
        return;
    }
    RefPtr loader = localFrame->loader().documentLoader();
    if (!loader) {
        completionHandler(String(), false, "No document loader for frame"_s);
        return;
    }

    // Serve the frame's committed main document, else a cached subresource matched by url --
    // the same two-step lookup as WebCore's ResourceUtilities::resourceContent (which is not
    // WEBCORE_EXPORT and so can't be linked from WebKit), composed here from the exported
    // primitives, the same way searchInFrameResource() does above. Runs on the main thread (same
    // dispatch as getFrameResourceData) because it touches Document / CachedResourceLoader /
    // DocumentLoader.
    URL parsedURL({ }, url.impl());
    URL loaderURL = loader->url();

    String content;
    // Initialize before use: the cached-subresource branch (cachedResourceContent) has a
    // return-false path that leaves base64Encoded untouched, and this reply serializes it across
    // IPC unconditionally, so an uninitialized bool would be undefined behavior.
    bool base64Encoded = false;
    bool success = false;

    if (equalIgnoringFragmentIdentifier(parsedURL, loaderURL))
        success = Inspector::ResourceUtilities::mainResourceContent(localFrame.get(), false, &content);

    if (!success) {
        if (RefPtr resource = Inspector::ResourceUtilities::cachedResource(localFrame.get(), parsedURL))
            Inspector::ResourceUtilities::cachedResourceContent(*resource, &content, &base64Encoded);
    }

    // Matches InspectorPageAgent::getResourceContent: on a lookup miss, report success with
    // empty content rather than an error -- the frontend already tolerates empty content here.
    completionHandler(WTF::move(content), base64Encoded, String());
}

struct NodeForSnapshot {
    Ref<LocalFrame> rootFrame;
    Ref<Node> node;
};

// Finds the node that the DOM agent of the frame target for frameID, or of the page target, gave this id.
// The root is that target's frame. The node is in it, or in a frame below it in this process.
static std::expected<NodeForSnapshot, String> nodeForSnapshot(WebPage* page, std::optional<FrameIdentifier> frameID, int nodeId)
{
    RefPtr corePage = page ? page->corePage() : nullptr;
    if (!corePage)
        return makeUnexpected("Missing page"_s);

    RefPtr<LocalFrame> rootFrame;
    RefPtr<Node> node;
    if (frameID) {
        RefPtr webFrame = WebProcess::singleton().webFrame(*frameID);
        rootFrame = webFrame ? webFrame->coreLocalFrame() : nullptr;
        if (!rootFrame || rootFrame->page() != corePage)
            return makeUnexpected("Frame is not local to this process"_s);
        node = rootFrame->inspectorController().nodeForId(nodeId);
    } else {
        rootFrame = page->localMainFrame();
        if (!rootFrame)
            return makeUnexpected("Main frame isn't local"_s);
        node = corePage->inspectorController().nodeForId(nodeId);
    }

    if (!node)
        return makeUnexpected("Missing node for given nodeId"_s);
    return NodeForSnapshot { rootFrame.releaseNonNull(), node.releaseNonNull() };
}

void WebInspectorBackend::snapshotNode(std::optional<FrameIdentifier> frameID, int nodeId, CompletionHandler<void(std::expected<String, String>&&)>&& completionHandler)
{
    RefPtr page = m_page;
    auto result = nodeForSnapshot(page.get(), frameID, nodeId);
    if (!result) {
        completionHandler(makeUnexpected(result.error()));
        return;
    }

    // Paint the node's own frame, which may be below the root.
    Ref node = result->node;
    RefPtr frame = node->document().frame();
    RefPtr snapshot = frame ? WebCore::snapshotNode(*frame, node, { { }, PixelFormat::BGRA8, ColorSpace::SRGB() }) : nullptr;
    if (!snapshot) {
        completionHandler(makeUnexpected("Could not capture snapshot"_s));
        return;
    }
    completionHandler(encodeDataURL(WTF::move(snapshot), "image/png"_s));
}

// Paints like WebCore::snapshotNode(), but records into the remote snapshot, so frames of other processes
// inside the node are drawn too. Modeled on WebPage::takeRemoteSnapshotForTargetedElement().
void WebInspectorBackend::snapshotNodeToRemoteSnapshot(std::optional<FrameIdentifier> frameID, int nodeId, RemoteSnapshotIdentifier snapshotIdentifier, CompletionHandler<void(std::expected<void, String>&&)>&& completionHandler)
{
#if ENABLE(GPU_PROCESS)
    RefPtr page = m_page;

    auto fail = [&](const String& errorString) {
        // The UI process waits for the snapshot in the GPU process, which has to hear that the root failed.
        WebProcess::singleton().failSnapshot(snapshotIdentifier);
        completionHandler(makeUnexpected(errorString));
    };

    auto result = nodeForSnapshot(page.get(), frameID, nodeId);
    if (!result) {
        fail(result.error());
        return;
    }

    Ref corePage = *page->corePage();
    ASSERT(corePage->settings().remoteSnapshottingEnabled());

    Ref rootFrame = result->rootFrame;
    Ref node = result->node;
    RefPtr frame = node->document().frame();
    RefPtr frameView = frame ? frame->view() : nullptr;
    if (!frameView) {
        fail("Could not capture snapshot"_s);
        return;
    }
    frameView->updateLayoutAndStyleIfNeededRecursive();

    // Painting updates layout again, which can destroy the renderer, so do not hold it past this block.
    IntRect paintingRect;
    if (CheckedPtr renderer = node->renderer()) {
        LayoutRect elementRect;
        paintingRect = snappedIntRect(renderer->subtreePaintRootRect(elementRect, RenderObject::RespectTransforms::Yes));
    }
    if (paintingRect.isEmpty()) {
        fail("Could not capture snapshot"_s);
        return;
    }

    float scaleFactor = corePage->deviceScaleFactor() * (corePage->delegatesScaling() ? corePage->pageScaleFactor() : 1);
    auto bitmapSize = calculateImageBufferBackendSize(paintingRect.size(), scaleFactor);

    Ref callback = MainRunLoopSuccessCallbackAggregator::create(WebPage::failRemoteSnapshotIfRootFails(snapshotIdentifier, [completionHandler = WTF::move(completionHandler)](bool success) mutable {
        if (!success) {
            completionHandler(makeUnexpected("Could not capture snapshot"_s));
            return;
        }
        completionHandler({ });
    }));

    auto savedBackgroundColor = frameView->baseBackgroundColor();
    frameView->setBaseBackgroundColor(Color::transparentBlack);
    page->recordRemoteSnapshot(snapshotIdentifier, rootFrame->frameID(), WebPage::RemoteSnapshotRole::Root, RenderingMode::DisplayList, IntRect { { }, bitmapSize }, { 1, 1 }, bitmapSize, WTF::move(callback), [&](GraphicsContext& context) {
        context.applyDeviceScaleFactor(scaleFactor);
        context.translate(-paintingRect.location());
        frameView->paintContentsForSnapshot(context, paintingRect, node.ptr(), LocalFrameView::IncludeSelection, LocalFrameView::DocumentCoordinates);
    });
    frameView->setBaseBackgroundColor(savedBackgroundColor);
#else
    UNUSED_PARAM(frameID);
    UNUSED_PARAM(nodeId);
    UNUSED_PARAM(snapshotIdentifier);
    completionHandler(makeUnexpected("Remote snapshots are not supported"_s));
#endif
}

} // namespace WebKit
