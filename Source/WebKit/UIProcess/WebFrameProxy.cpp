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
#include "WebFrameProxy.h"

#include "APIContentWorld.h"
#include "APIFrameInfo.h"
#include "APINavigation.h"
#include "APIUIClient.h"
#include "BrowsingContextGroup.h"
#include "Connection.h"
#include "DrawingAreaMessages.h"
#include "DrawingAreaProxy.h"
#include "FrameInspectorTarget.h"
#include "FrameProcess.h"
#include "FrameTreeCreationParameters.h"
#include "FrameTreeNodeData.h"
#include "JSHandleInfo.h"
#include "LoadedWebArchive.h"
#include "Logging.h"
#include "MessageSenderInlines.h"
#include "NetworkProcessMessages.h"
#include "NetworkProcessProxyMessages.h"
#include "PageLoadState.h"
#include "ProvisionalFrameCreationParameters.h"
#include "ProvisionalFrameProxy.h"
#include "ProvisionalPageProxy.h"
#include "RemotePageProxy.h"
#include "ValidationProcedures.h"
#include "WebBackForwardListFrameItem.h"
#include "WebFrameMessages.h"
#include "WebFramePolicyListenerProxy.h"
#include "WebFrameProxyFromNetworkProcessMessages.h"
#include "WebNavigationState.h"
#include "WebPageInspectorController.h"
#include "WebPageMessages.h"
#include "WebPageProxy.h"
#include "WebPageProxyMessages.h"
#include "WebPasteboardProxy.h"
#include "WebProcessMessages.h"
#include "WebProcessPool.h"
#include "WebsiteDataStore.h"
#include "WebsitePoliciesData.h"
#include <WebCore/CertificateInfo.h>
#include <WebCore/DocumentSyncData.h>
#include <WebCore/FloatRect.h>
#include <WebCore/FocusController.h>
#include <WebCore/FocusControllerTypes.h>
#include <WebCore/FocusEventData.h>
#include <WebCore/FrameTreeSyncData.h>
#include <WebCore/Image.h>
#include <WebCore/LayoutRect.h>
#include <WebCore/LocalDOMWindow.h>
#include <WebCore/MIMETypeRegistry.h>
#include <WebCore/NavigationScheduler.h>
#include <WebCore/RemoteFrameLayoutInfo.h>
#include <WebCore/RenderLayer.h>
#include <WebCore/SecurityOrigin.h>
#include <WebCore/SecurityOriginData.h>
#include <WebCore/SecurityPolicy.h>
#include <WebCore/ShareableBitmapHandle.h>
#include <WebCore/Site.h>
#include <WebCore/WebKitJSHandle.h>
#include <stdio.h>
#include <wtf/Borrow.h>
#include <wtf/CallbackAggregator.h>
#include <wtf/CheckedPtr.h>
#include <wtf/RefCountedAndCanMakeWeakPtr.h>
#include <wtf/RunLoop.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/WeakPtr.h>
#include <wtf/WeakRef.h>
#include <wtf/text/WTFString.h>

#if ENABLE(WEBDRIVER_BIDI)
#include "WebAutomationSession.h"
#endif

#if ENABLE(APPLE_PAY)
#include <WebCore/PaymentSession.h>
#endif

#if HAVE(WEBCONTENTRESTRICTIONS)
#include <WebCore/ParentalControlsURLFilterParameters.h>
#endif

#if HAVE(BROWSERENGINEKIT_WEBCONTENTFILTER) && HAVE(WEBCONTENTRESTRICTIONS_ASK_TO)
#include <WebCore/CocoaView.h>
#endif

#define MESSAGE_CHECK(assertion) MESSAGE_CHECK_BASE(assertion, process().connection())

#define EXTRACT_WITH_MESSAGE_CHECK(name, untrusted, ...) \
    EXTRACT_WITH_MESSAGE_CHECK_BASE(connection, name, untrusted, (void)0, __VA_ARGS__)

namespace WebKit {
using namespace WebCore;

WTF_MAKE_STRUCT_TZONE_ALLOCATED_IMPL(FrameStateSnapshot);

class WebPageProxy;

class FrameProcessRefWithExpiration : public RefCountedAndCanMakeWeakPtr<FrameProcessRefWithExpiration> {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(FrameProcessRefWithExpiration);
public:
    static Ref<FrameProcessRefWithExpiration> create(Ref<FrameProcess>&& frameProcess, Seconds expirationDelay)
    {
        ASSERT(RunLoop::isMain());
        return adoptRef(*new FrameProcessRefWithExpiration(WTF::move(frameProcess), expirationDelay));
    }

private:
    FrameProcessRefWithExpiration(Ref<FrameProcess>&& frameProcess, Seconds expirationDelay)
        : m_frameProcess(WTF::move(frameProcess))
        , m_expirationTimer(RunLoop::mainSingleton(), "FrameProcessRefWithExpiration::ExpirationTimer"_s, [weakThis = WeakPtr { *this }] {
            if (RefPtr protectedThis = weakThis)
                protectedThis->m_frameProcess = nullptr;
        })
    {
        m_expirationTimer.startOneShot(expirationDelay);
    }

    RefPtr<FrameProcess> m_frameProcess;
    RunLoop::Timer m_expirationTimer;
};

NODELETE static HashMap<FrameIdentifier, WeakRef<WebFrameProxy>>& allFrames()
{
    RELEASE_ASSERT(RunLoop::isMain());
    static NeverDestroyed<HashMap<FrameIdentifier, WeakRef<WebFrameProxy>>> map;
    return map.get();
}

WebFrameProxy* WebFrameProxy::webFrame(std::optional<FrameIdentifier> identifier)
{
    if (!identifier)
        return nullptr;
    return allFrames().get(*identifier);
}

bool WebFrameProxy::canCreateFrame(FrameIdentifier frameID)
{
    return !allFrames().contains(frameID);
}

WebFrameProxy::WebFrameProxy(WebPageProxy& page, FrameProcess& process, FrameIdentifier frameID, SandboxFlags effectiveSandboxFlags, ReferrerPolicy effectiveReferrerPolicy, WebCore::ScrollbarMode scrollingMode, WebFrameProxy* opener, WebFrameProxy* parent, IsMainFrame isMainFrame, std::optional<URL>&& previousURL)
    : m_page(page)
    , m_frameProcess(process)
    , m_opener(opener)
    , m_frameLoadState(isMainFrame)
    , m_frameID(frameID)
    , m_layerHostingContextIdentifier(LayerHostingContextIdentifier::generate())
    , m_effectiveSandboxFlags(effectiveSandboxFlags)
    , m_effectiveReferrerPolicy(effectiveReferrerPolicy)
    , m_scrollingMode(scrollingMode)
{
    ASSERT(!allFrames().contains(frameID));
    allFrames().set(frameID, *this);
    WebProcessPool::statistics().wkFrameCount++;

    m_frameProcess->incrementFrameCount();

    m_parentFrame = parent;

    if (previousURL)
        frameLoadState().setURL(WTF::move(*previousURL));

    updateDocumentSecurityOrigin();

    // The initial about:blank document is as secure as its creator and in its agent cluster.
    if (RefPtr creator = parent ? parent : opener; creator && creator->m_documentSecurityPolicy) {
        m_documentSecurityPolicy = DocumentSecurityPolicy {
            .crossOriginEmbedderPolicy = { },
            .crossOriginOpenerPolicy = { },
            .isSecureContext = creator->m_documentSecurityPolicy->isSecureContext,
            .agentClusterIdentifier = creator->m_documentSecurityPolicy->agentClusterIdentifier,
            .isSandboxedOrigin = m_effectiveSandboxFlags.contains(WebCore::SandboxFlag::Origin),
            .isContentDispositionAttachmentSandboxed = false,
            .hasUpgradeInsecureRequests = parent && creator->m_documentSecurityPolicy->hasUpgradeInsecureRequests,
        };
    }
    if (parent)
        m_cspOriginsThatUpgradeInsecureNavigations = parent->m_cspOriginsThatUpgradeInsecureNavigations;
}

WebFrameProxy::~WebFrameProxy()
{
    if (RefPtr page = m_page.get())
        page->inspectorController().willDestroyFrame(*this);

    WebProcessPool::statistics().wkFrameCount--;
#if PLATFORM(GTK)
    WebPasteboardProxy::singleton().didDestroyFrame(this);
#endif

    if (m_navigateCallback)
        m_navigateCallback({ }, { });

    ASSERT(allFrames().get(m_frameID) == this);
    allFrames().remove(m_frameID);

    m_frameProcess->decrementFrameCount();
}

template<typename M, typename C> void WebFrameProxy::sendWithAsyncReply(M&& message, C&& completionHandler)
{
    // Use AuxiliaryProcessProxy::sendMessage to handle process crashes and launches more gracefully.
    protect(process())->sendWithAsyncReply(std::forward<M>(message), std::forward<C>(completionHandler), m_frameID);
}

template<typename M> void WebFrameProxy::send(M&& message)
{
    // Use AuxiliaryProcessProxy::sendMessage to handle process crashes and launches more gracefully.
    protect(process())->send(std::forward<M>(message), m_frameID);
}

WebPageProxy* WebFrameProxy::page() const
{
    return m_page.get();
}

RefPtr<ProvisionalFrameProxy> WebFrameProxy::takeProvisionalFrame()
{
    return std::exchange(m_provisionalFrame, nullptr);
}

void WebFrameProxy::cancelProvisionalFrame(WebProcessProxy& provisionalProcess)
{
    takeProvisionalFrame();
    notifyParentOfLoadCompletion(provisionalProcess);
}

WebProcessProxy& WebFrameProxy::provisionalLoadProcess()
{
    if (auto* provisionalFrame = m_provisionalFrame.get())
        return provisionalFrame->process();
    if (isMainFrame()) {
        if (WeakPtr provisionalPage = m_page ? m_page->provisionalPageProxy() : nullptr)
            return provisionalPage->process();
    }
    return process();
}

void WebFrameProxy::webProcessWillShutDown()
{
    for (Ref childFrame : std::exchange(m_childFrames, { })) {
        childFrame->m_parentFrame = nullptr;
        childFrame->webProcessWillShutDown();
    }

    if (RefPtr page = m_page.get())
        page->inspectorController().willDestroyFrame(*this);

    m_page = nullptr;

    if (RefPtr activeListener = m_activeListener) {
        activeListener->ignore();
        m_activeListener = nullptr;
    }

    // A check that does not navigate this frame survives navigation, but not the frame itself.
    auto activeNonNavigationListeners = std::exchange(m_activeNonNavigationListeners, { });
    for (Ref listener : activeNonNavigationListeners.values())
        listener->ignore();

    if (m_navigateCallback)
        m_navigateCallback({ }, { });
}

WebProcessProxy& WebFrameProxy::process() const LIFETIME_BOUND
{
    return m_frameProcess->process();
}

ProcessID WebFrameProxy::processID() const
{
    return process().processID();
}

void WebFrameProxy::navigateServiceWorkerClient(WebCore::ScriptExecutionContextIdentifier documentIdentifier, const URL& url, CompletionHandler<void(std::optional<PageIdentifier>, std::optional<FrameIdentifier>)>&& callback)
{
    if (!m_page) {
        callback({ }, { });
        return;
    }

    protect(page())->sendWithAsyncReplyToProcessContainingFrame(frameID(), Messages::WebPage::NavigateServiceWorkerClient { documentIdentifier, url }, CompletionHandler<void(WebCore::ScheduleLocationChangeResult)> { [this, protectedThis = Ref { *this }, callback = WTF::move(callback)](auto result) mutable {
        switch (result) {
        case WebCore::ScheduleLocationChangeResult::Stopped:
            callback({ }, { });
            return;
        case WebCore::ScheduleLocationChangeResult::Completed:
            callback(webPageIDInCurrentProcess(), frameID());
            return;
        case WebCore::ScheduleLocationChangeResult::Started:
            if (m_navigateCallback)
                m_navigateCallback({ }, { });

            m_navigateCallback = WTF::move(callback);
            return;
        }
    } });
}

void WebFrameProxy::bindAccessibilityFrameWithData(std::span<const uint8_t> data)
{
    if (RefPtr page = m_page.get())
        page->sendToProcessContainingFrame(m_frameID, Messages::WebProcess::BindAccessibilityFrameWithData(m_frameID, data));
}

void WebFrameProxy::loadURL(const URL& url, const String& referrer, WebCore::AllowFragmentNavigationToCurrentURL allowFragmentNavigationToCurrentURL)
{
    if (RefPtr page = m_page.get())
        page->sendToProcessContainingFrame(m_frameID, Messages::WebPage::LoadURLInFrame(url, referrer, m_frameID, allowFragmentNavigationToCurrentURL));
}

void WebFrameProxy::loadData(std::span<const uint8_t> data, const String& type, const String& encodingName, const URL& baseURL)
{
    ASSERT(!isMainFrame());
    RefPtr page = m_page;
    if (!page)
        return;

    if (baseURL.protocolIsFile())
        protect(process())->addPreviouslyApprovedFileURL(baseURL);
    // This load skips both policy decisions, which otherwise assign the agent cluster.
    auto agentClusterAssignment = protect(page->browsingContextGroup())->assignAgentCluster(AgentClusterRequest::forNavigationAction(baseURL, page->topLevelCreationURL(baseURL, isMainFrame()), IsSubstituteData::Yes), AgentClusterKeyingRecording::Now).first;
    // FIXME: Skipping the policy decisions also means this load is not placed in a process for baseURL's site
    // (https://bugs.webkit.org/show_bug.cgi?id=334938). Until it is, the process may adopt baseURL as the frame's URL.
    m_frameLoadState.setLoadDataURLExemptUntilCommit(baseURL, process().coreProcessIdentifier());
    page->sendToProcessContainingFrame(m_frameID, Messages::WebPage::LoadDataInFrame(data, type, encodingName, baseURL, m_frameID, agentClusterAssignment));
}
    
bool WebFrameProxy::canProvideSource() const
{
    return isDisplayingMarkupDocument();
}

bool WebFrameProxy::isDisplayingStandaloneImageDocument() const
{
    return Image::supportsType(m_MIMEType);
}

bool WebFrameProxy::isDisplayingStandaloneMediaDocument() const
{
    return MIMETypeRegistry::isSupportedMediaMIMEType(m_MIMEType);
}

bool WebFrameProxy::isDisplayingMarkupDocument() const
{
    // FIXME: This should be a call to a single MIMETypeRegistry function; adding a new one if needed.
    // FIXME: This is doing case sensitive comparisons on MIME types, should be using ASCII case insensitive instead.
    return m_MIMEType == "text/html"_s || m_MIMEType == "image/svg+xml"_s || m_MIMEType == "application/x-webarchive"_s || MIMETypeRegistry::isXMLMIMEType(m_MIMEType);
}

bool WebFrameProxy::isDisplayingPDFDocument() const
{
    return MIMETypeRegistry::isPDFMIMEType(m_MIMEType);
}

void WebFrameProxy::didStartProvisionalLoad(URL&& url, ProvisionalURLIsRejected isRejected)
{
    m_frameLoadState.didStartProvisionalLoad(WTF::move(url), isRejected);
}

void WebFrameProxy::didExplicitOpen(URL&& url, String&& mimeType, ShouldClearProvisionalURL shouldClearProvisionalURL)
{
    m_MIMEType = WTF::move(mimeType);
    m_frameLoadState.didExplicitOpen(WTF::move(url), shouldClearProvisionalURL);
}

void WebFrameProxy::didReceiveServerRedirectForProvisionalLoad(URL&& url)
{
    m_frameLoadState.didReceiveServerRedirectForProvisionalLoad(WTF::move(url));
}

void WebFrameProxy::didFailProvisionalLoad()
{
    m_frameLoadState.didFailProvisionalLoad();

    if (m_navigateCallback)
        m_navigateCallback({ }, { });
}

void WebFrameProxy::didCommitLoad(const String& contentType, bool containsPluginDocument, DocumentSecurityPolicy&& documentSecurityPolicy, HashSet<WebCore::SecurityOriginData>&& cspOriginsThatUpgradeInsecureNavigations, std::optional<WebCore::SecurityOriginData>&& webArchiveMainFrameOrigin, std::optional<WebCore::ProcessQualified<WebCore::OpaqueOriginIdentifier>>&& reportedOpaqueOriginIdentifier, WebCore::SandboxFlags responseSandboxFlags)
{
    m_frameLoadState.didCommitLoad();

    if (m_isShowingInitialAboutBlank && !url().isAboutBlank())
        m_isShowingInitialAboutBlank = false;

    m_title = String();
    m_MIMEType = contentType;
    m_containsPluginDocument = containsPluginDocument;
#if ENABLE(PDF_PLUGIN)
    m_hasPDFPlugin = false;
#endif
    m_documentSecurityPolicy = WTF::move(documentSecurityPolicy);
    if ((m_effectiveSandboxFlags | responseSandboxFlags).contains(WebCore::SandboxFlag::Origin))
        m_documentSecurityPolicy->isSandboxedOrigin = true;
    if (RefPtr parent = parentFrame())
        cspOriginsThatUpgradeInsecureNavigations.addAll(parent->cspOriginsThatUpgradeInsecureNavigations());
    m_cspOriginsThatUpgradeInsecureNavigations = WTF::move(cspOriginsThatUpgradeInsecureNavigations);
    m_lastActivationTimestamp = -MonotonicTime::infinity();

    updateDocumentSecurityOrigin(responseSandboxFlags);

    // The UI process cannot derive the origin of a web archive's main resource from its URL,
    // so the caller has vouched that this is a web archive load and we use the reported origin.
    if (webArchiveMainFrameOrigin)
        m_documentSecurityOrigin = webArchiveMainFrameOrigin->securityOrigin();
    else if (reportedOpaqueOriginIdentifier && m_documentSecurityOrigin->isOpaque())
        m_documentSecurityOrigin = SecurityOriginData { *reportedOpaqueOriginIdentifier }.securityOrigin();

    if (RefPtr page = m_page) {
        RefPtr mainFrame = page->mainFrame();
        protect(process())->didCommitLoadClientOrigin(ClientOrigin { mainFrame ? mainFrame->documentSecurityOriginData() : SecurityOriginData { }, documentSecurityOriginData() });
    }

    m_frameGeometry = { };
    m_frameViewportInfo = { };
#if PLATFORM(COCOA)
    clearFindOverlayData();
#endif

    RefPtr webPage = page();
    if (webPage && protect(webPage->preferences())->siteIsolationEnabled())
        broadcastFrameTreeSyncData(calculateFrameTreeSyncData());
}

void WebFrameProxy::didFinishLoad()
{
    m_frameLoadState.didFinishLoad();

    if (m_navigateCallback)
        m_navigateCallback(webPageIDInCurrentProcess(), frameID());
}

void WebFrameProxy::didFailLoad()
{
    m_frameLoadState.didFailLoad();

    if (m_navigateCallback)
        m_navigateCallback({ }, { });
}

void WebFrameProxy::didSameDocumentNavigation(URL&& url)
{
    m_frameLoadState.didSameDocumentNotification(WTF::move(url));
}

void WebFrameProxy::didChangeTitle(String&& title)
{
    m_title = WTF::move(title);
}

RefPtr<API::Navigation> WebFrameProxy::activeNavigationPolicyListenerNavigation() const
{
    return m_activeListener ? m_activeListener->navigation() : nullptr;
}

WebFramePolicyListenerProxy& WebFrameProxy::setUpPolicyListenerProxy(CompletionHandler<void(PolicyAction, API::WebsitePolicies*, ProcessSwapRequestedByClient, std::optional<NavigatingToAppBoundDomain>, WasNavigationIntercepted)>&& completionHandler, ShouldExpectSafeBrowsingResult expectSafeBrowsingResult, ShouldExpectAppBoundDomainResult expectAppBoundDomainResult, ShouldWaitForInitialLinkDecorationFilteringData shouldWaitForInitialLinkDecorationFilteringData, ShouldWaitForSiteHasStorageCheck shouldWaitForSiteHasStorageCheck, ShouldWaitForEnhancedSecurityLinkCheck shouldWaitForEnhancedSecurityLinkCheck, NavigatesThisFrame navigatesThisFrame, API::Navigation* navigation)
{
    bool isNavigation = navigatesThisFrame == NavigatesThisFrame::Yes;
    auto listenerID = isNavigation ? 0 : ++m_nextNonNavigationListenerID;

    if (isNavigation) {
        if (RefPtr previousListener = m_activeListener)
            previousListener->ignore();
    }

    auto reply = [
        this,
        protectedThis = Ref { *this },
        completionHandler = WTF::move(completionHandler),
        isNavigation,
        listenerID
    ] (PolicyAction action, API::WebsitePolicies* policies, ProcessSwapRequestedByClient processSwapRequestedByClient, std::optional<NavigatingToAppBoundDomain> isNavigatingToAppBoundDomain, WasNavigationIntercepted wasNavigationIntercepted) mutable {
        if (action != PolicyAction::Use && m_navigateCallback)
            m_navigateCallback(webPageIDInCurrentProcess(), frameID());

        completionHandler(action, policies, processSwapRequestedByClient, isNavigatingToAppBoundDomain, wasNavigationIntercepted);

        if (isNavigation)
            m_activeListener = nullptr;
        else
            m_activeNonNavigationListeners.remove(listenerID);
    };

    if (!isNavigation) {
        m_activeNonNavigationListeners.add(listenerID, WebFramePolicyListenerProxy::create(WTF::move(reply), expectSafeBrowsingResult, expectAppBoundDomainResult, shouldWaitForInitialLinkDecorationFilteringData, shouldWaitForSiteHasStorageCheck, shouldWaitForEnhancedSecurityLinkCheck, navigation));
        return *m_activeNonNavigationListeners.get(listenerID);
    }

    m_activeListener = WebFramePolicyListenerProxy::create(WTF::move(reply), expectSafeBrowsingResult, expectAppBoundDomainResult, shouldWaitForInitialLinkDecorationFilteringData, shouldWaitForSiteHasStorageCheck, shouldWaitForEnhancedSecurityLinkCheck, navigation);
    return *m_activeListener;
}

void WebFrameProxy::getWebArchive(CompletionHandler<void(API::Data*)>&& callback)
{
#if PLATFORM(COCOA)
    if (RefPtr page = m_page.get()) {
        page->getWebArchiveDataWithFrame(*this, WTF::move(callback));
        return;
    }
#endif
    callback(nullptr);
}

void WebFrameProxy::getMainResourceData(CompletionHandler<void(API::Data*)>&& callback)
{
    if (RefPtr page = m_page.get())
        page->getMainResourceDataOfFrame(this, WTF::move(callback));
    else
        callback(nullptr);
}

void WebFrameProxy::getResourceData(API::URL* resourceURL, CompletionHandler<void(API::Data*)>&& callback)
{
    if (RefPtr page = m_page.get())
        page->getResourceDataFromFrame(*this, resourceURL, WTF::move(callback));
    else
        callback(nullptr);
}

void WebFrameProxy::setUnreachableURL(const URL& unreachableURL)
{
    m_frameLoadState.setUnreachableURL(unreachableURL);
}

void WebFrameProxy::transferNavigationCallbackToFrame(WebFrameProxy& frame)
{
    frame.setNavigationCallback(WTF::move(m_navigateCallback));
}

void WebFrameProxy::setNavigationCallback(CompletionHandler<void(std::optional<WebCore::PageIdentifier>, std::optional<WebCore::FrameIdentifier>)>&& navigateCallback)
{
    ASSERT(!m_navigateCallback);
    m_navigateCallback = WTF::move(navigateCallback);
}

#if ENABLE(CONTENT_FILTERING)
bool WebFrameProxy::didHandleContentFilterUnblockNavigation(const ResourceRequest& request)
{
    if (!m_contentFilterUnblockHandler.canHandleRequest(request)) {
        m_contentFilterUnblockHandler = { };
        return false;
    }

    RefPtr page = m_page.get();
    ASSERT(page);

#if HAVE(WEBCONTENTRESTRICTIONS_PATH_SPI)
    m_contentFilterUnblockHandler.setConfigurationPath(protect(page->websiteDataStore())->configuration().webContentRestrictionsConfigurationFile());
#endif

    std::optional<URL> unblockRequestURL;
#if HAVE(WEBCONTENTRESTRICTIONS_ASK_TO)
    bool webContentRestrictionsAskToEnabled = page->preferences().webContentRestrictionsAskToEnabled();
    if (webContentRestrictionsAskToEnabled)
        unblockRequestURL = request.url();
#if HAVE(BROWSERENGINEKIT_WEBCONTENTFILTER) && HAVE(UI_VIEW)
    RetainPtr<CocoaView> presentingView = webContentRestrictionsAskToEnabled ? reinterpret_cast<CocoaView *>(page->cocoaView().get()) : nullptr;
#endif
#endif

#if HAVE(WEBCONTENTRESTRICTIONS)
    if (m_contentFilterUnblockHandler.needsNetworkProcess()) {
        if (auto evaluatedURL = m_contentFilterUnblockHandler.evaluatedURL()) {
            WebCore::ParentalControlsURLFilterParameters parameters {
                *evaluatedURL,
#if HAVE(WEBCONTENTRESTRICTIONS_PATH_SPI)
                m_contentFilterUnblockHandler.configurationPath(),
#endif
#if HAVE(WEBCONTENTRESTRICTIONS_ASK_TO)
                unblockRequestURL,
#endif
            };
            protect(protect(page->websiteDataStore())->networkProcess())->allowEvaluatedURL(parameters, [page](bool unblocked) {
            if (unblocked)
                    page->reload({ });
            });
            return true;
        }
    }
#endif

    SUPPRESS_FORWARD_DECL_ARG m_contentFilterUnblockHandler.requestUnblockAsync([page](bool unblocked) {
        if (unblocked)
            page->reload({ });
    }, unblockRequestURL
#if HAVE(WEBCONTENTRESTRICTIONS_ASK_TO) && HAVE(BROWSERENGINEKIT_WEBCONTENTFILTER) && HAVE(UI_VIEW)
    , presentingView
#endif
    );
    return true;
}
#endif

#if PLATFORM(GTK)
void WebFrameProxy::collapseSelection()
{
    if (RefPtr page = m_page.get())
        page->sendToProcessContainingFrame(frameID(), Messages::WebPage::CollapseSelectionInFrame(m_frameID));
}
#endif

void WebFrameProxy::disconnect()
{
    if (RefPtr parentFrame = m_parentFrame.get()) {
#if ENABLE(WEBDRIVER_BIDI)
        if (RefPtr page = m_page.get()) {
            if (RefPtr session = page->activeAutomationSession())
                session->willDestroyFrame(*this);
        }
#endif
        parentFrame->m_childFrames.remove(*this);
        parentFrame->m_frameGeometry.childrenFrameLayoutInfo.remove(m_frameID);
    }
    m_parentFrame = nullptr;
}

bool WebFrameProxy::isConnected() const
{
    if (RefPtr parentFrame = m_parentFrame.get())
        return parentFrame->m_childFrames.contains(*this);
    return false;
}

void WebFrameProxy::didCreateSubframe(WebCore::FrameIdentifier frameID, String&& frameName, SandboxFlags effectiveSandboxFlags, ReferrerPolicy effectiveReferrerPolicy, WebCore::ScrollbarMode scrollingMode)
{
    // The DecidePolicyForNavigationActionSync IPC is synchronous and may therefore get processed before the DidCreateSubframe one.
    // When this happens, decidePolicyForNavigationActionSync() calls didCreateSubframe() and we need to ignore the DidCreateSubframe
    // IPC when it later gets processed.
    if (WebFrameProxy::webFrame(frameID))
        return;

    RefPtr page = m_page.get();
    MESSAGE_CHECK(page);
    MESSAGE_CHECK(WebFrameProxy::canCreateFrame(frameID));

    // This can happen with site isolation right after a frame does a cross-site navigation
    // if the old process creates a subframe before it is told the frame has become a RemoteFrame.
    if ((frameID.toUInt64() >> 32) != process().coreProcessIdentifier().toUInt64())
        return;

    Ref child = WebFrameProxy::create(*page, protect(m_frameProcess), frameID, effectiveSandboxFlags, effectiveReferrerPolicy, scrollingMode, nullptr, this, IsMainFrame::No, std::nullopt);
    child->m_parentFrame = *this;
    child->m_frameName = WTF::move(frameName);
    page->inspectorController().didCreateFrame(child);
    page->observeAndCreateRemoteSubframesInOtherProcesses(child, child->m_frameName);
    m_childFrames.add(child.copyRef());

#if ENABLE(WEBDRIVER_BIDI)
    if (RefPtr session = page->activeAutomationSession())
        session->didCreateFrame(child);
#endif
}

void WebFrameProxy::prepareForProvisionalLoadInProcess(WebProcessProxy& process, API::Navigation& navigation, BrowsingContextGroup& group, std::optional<Site> effectiveSite, CompletionHandler<void(std::optional<WebCore::PageIdentifier>)>&& completionHandler)
{
    if (isMainFrame())
        return completionHandler(webPageIDInCurrentProcess());

    // A response can send the navigation back to the process of the frame's current document.
    if (process.coreProcessIdentifier() == this->process().coreProcessIdentifier()) {
        if (RefPtr previousProvisionalFrame = std::exchange(m_provisionalFrame, nullptr); previousProvisionalFrame && previousProvisionalFrame->navigationID() == navigation.navigationID())
            previousProvisionalFrame->navigationWillContinueInAnotherProcess();
        return completionHandler(webPageIDInCurrentProcess());
    }

    Site site = effectiveSite ? *effectiveSite : Site { navigation.currentRequest().url() };
    // A document without a site, such as a data: URL document, joins the process's site.
    if (auto& processSite = process.site(); site.isEmpty() && processSite)
        site = *processSite;
    RefPtr page = m_page.get();

    // Joining a process to a suspended page would leave content running that `_suspendPage:`
    // promised was frozen. std::nullopt cancels the navigation before the load is sent.
    if (page->isSuspended())
        return completionHandler(std::nullopt);

    // FIXME: Main resource (of main or subframe) request redirects should go straight from the network to UI process so we don't need to make the processes for each domain in a redirect chain. <rdar://116202119>
    Site mainFrameSite(page->mainFrame()->url());
    // Built from the main frame's security origin rather than its URL so that it matches the Site the
    // WebContent process derives from Document::topOrigin() for a shared worker request, including when
    // the main frame is sandboxed into an opaque origin.
    auto mainFrameFirstPartySite = WebCore::Site { protect(page->mainFrame())->securityOrigin()->data() };

    // If we have an effectiveSite, it means we are loading about:blank which doesn't have any resources
    // to load can commit it's provisional frame immediately
    CommitTiming commitTiming = effectiveSite ? CommitTiming::Immediately : CommitTiming::WaitForLoad;

    if (RefPtr previousProvisionalFrame = std::exchange(m_provisionalFrame, nullptr); previousProvisionalFrame && previousProvisionalFrame->navigationID() == navigation.navigationID())
        previousProvisionalFrame->navigationWillContinueInAnotherProcess();
    m_provisionalFrame = adoptRef(*new ProvisionalFrameProxy(*this, group.ensureProcessForSite(site, mainFrameSite, process, protect(page->preferences())), commitTiming, navigation.navigationID()));
    Ref provisionalFrame = *m_provisionalFrame;

    page->inspectorController().didCreateProvisionalFrame(provisionalFrame);

    auto continuation = [page = Ref { *page }, process = Ref { process }, mainFrameSite, mainFrameFirstPartySite, weakProvisionalFrame = WeakPtr { m_provisionalFrame }, pageID = page->webPageIDInProcess(process), completionHandler = WTF::move(completionHandler)] mutable {
        RefPtr provisionalFrame = weakProvisionalFrame.get();
        bool cancelled = !provisionalFrame || !protect(provisionalFrame->frame())->isConnected();
        if (cancelled) {
            completionHandler(std::nullopt);
            return;
        }

        // FIXME: Ideally we'd only add one first party here, but sometimes we use Document::topOrigin and sometimes we use mainFrameURL, and they differ in edge cases.
        // Covered by imported/w3c/web-platform-tests/content-security-policy/inheritance/about-blank-from-javascript-url-inherits-csp-from-initiator.sub.html
        // and imported/w3c/web-platform-tests/html/browsers/origin/origin-keyed-agent-clusters/about-blank-popup-insecure-opener.tentative.sub.html
        // with site isolation on, and SiteIsolation.CrossSiteIframeOfOpaqueOriginCustomSchemeMainFrame
        page->addAllowedFirstPartyForCookies(process, mainFrameSite, LoadedWebArchive::No, [weakProvisionalFrame = WTF::move(weakProvisionalFrame), mainFrameFirstPartySite, page, process, pageID, completionHandler = WTF::move(completionHandler)] mutable {
            page->addAllowedFirstPartyForCookies(process, mainFrameFirstPartySite, LoadedWebArchive::No, [weakProvisionalFrame = WTF::move(weakProvisionalFrame), mainFrameFirstPartySite, pageID, completionHandler = WTF::move(completionHandler)] mutable {
                RefPtr provisionalFrame = weakProvisionalFrame;
                bool cancelled = !provisionalFrame || !protect(provisionalFrame->frame())->isConnected();
                if (cancelled) {
                    completionHandler(std::nullopt);
                    return;
                }

                completionHandler(pageID);
            });
        });
    };

    if (page->inspectorController().shouldPauseLoadingForFrame(provisionalFrame))
        page->inspectorController().setContinueLoadingCallbackForFrame(provisionalFrame, WTF::move(continuation));
    else
        continuation();
}

void WebFrameProxy::commitProvisionalFrame(IPC::Connection& connection, FrameIdentifier frameID, FrameInfoData&& frameInfo, IPC::Untrusted<std::optional<WebCore::SecurityOriginData>>&& untrustedReportedOrigin, ResourceRequest&& request, std::optional<WebCore::NavigationIdentifier> navigationID, String&& mimeType, bool frameHasCustomContentProvider, FrameLoadType frameLoadType, bool hasCertificateInfo, bool usedLegacyTLS, bool privateRelayed, String&& proxyName, WebCore::ResourceResponseSource source, bool containsPluginDocument, HasInsecureContent hasInsecureContent, MouseEventPolicy mouseEventPolicy, DocumentSecurityPolicy&& documentSecurityPolicy, HashSet<WebCore::SecurityOriginData>&& cspOriginsThatUpgradeInsecureNavigations, const UserData& userData, RestoredFromBackForwardCache restoredFromBackForwardCache, RefPtr<FrameState>&& redirectReplaceFrameState)
{
    ASSERT(m_page);
    if (m_provisionalFrame) {
        ASSERT(url().isEmpty() || WebCore::Site { url() } != WebCore::Site { request.url() } || process().isDocumentIsolationPolicyProcess() != m_provisionalFrame->process().isDocumentIsolationPolicyProcess() || process().wasTerminated());

        WebCore::ProcessIdentifier oldProcessID = process().coreProcessIdentifier();
        std::optional<WebCore::PageIdentifier> oldPageID = webPageIDInCurrentProcess();
        WebCore::ProcessIdentifier newProcessID = m_provisionalFrame->process().coreProcessIdentifier();

        // Keep FrameProcess alive until message reply, so the current active document can finish dispatching necessary events.
        if (oldPageID) {
            m_formerDocumentSnapshots.set(oldProcessID, makeUniqueRef<FrameStateSnapshot>(stateSnapshot()));
            protect(process())->sendWithAsyncReply(Messages::WebPage::LoadDidCommitInAnotherProcess(frameID, newProcessID, m_layerHostingContextIdentifier, nullptr, std::nullopt), [weakThis = WeakPtr { *this }, oldProcessID, protectedFrameProcess = FrameProcessRefWithExpiration::create(Ref { frameProcess() }, unloadEventsExpirationDelay)](DidCacheOutgoingDocument) {
                if (RefPtr protectedThis = weakThis)
                    protectedThis->m_formerDocumentSnapshots.remove(oldProcessID);
            }, *oldPageID);
        }

        if (RefPtr process = std::exchange(m_provisionalFrame, nullptr)->takeFrameProcess()) {
            setProcess(process.releaseNonNull());

            // The parent frame's process binds its accessibility tree to the process hosting this frame. If the
            // parent shares the old or new process, the frame turns remote or local there, which binds it. Otherwise
            // the frame stays remote in the parent, and committing here is when the new process takes over the frame,
            // so this is where the parent is asked to rebind to it.
            RefPtr page = m_page;
            if (RefPtr parent = parentFrame(); page && parent) {
                auto parentProcessID = parent->process().coreProcessIdentifier();
                if (parentProcessID != oldProcessID && parentProcessID != newProcessID)
                    page->sendToProcessContainingFrame(parent->frameID(), Messages::WebPage::RebindRemoteAccessibilityFrames(frameID));
            }
        }

        if (RefPtr page = m_page.get())
            page->inspectorController().didCommitProvisionalFrame(*this, oldProcessID, newProcessID);

#if PLATFORM(COCOA)
        protect(page())->resendFixedContainerEdgeSamplingSides(frameID);
#endif
    }

    protect(page())->didCommitLoadForFrame(connection, frameID, WTF::move(frameInfo), WTF::move(untrustedReportedOrigin), WTF::move(request), navigationID, WTF::move(mimeType), frameHasCustomContentProvider, frameLoadType, hasCertificateInfo, usedLegacyTLS, privateRelayed, WTF::move(proxyName), source, containsPluginDocument, hasInsecureContent, mouseEventPolicy, WTF::move(documentSecurityPolicy), IPC::Untrusted<HashSet<WebCore::SecurityOriginData>> { WTF::move(cspOriginsThatUpgradeInsecureNavigations) }, userData, restoredFromBackForwardCache, WTF::move(redirectReplaceFrameState));
}

void WebFrameProxy::getFrameInfo(CompletionHandler<void(std::optional<FrameInfoData>&&)>&& completionHandler)
{
    sendWithAsyncReply(Messages::WebFrame::GetFrameInfo(), [this, protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler)](auto&& frameInfo) mutable {
        if (!frameInfo)
            return completionHandler({ });

        if (frameInfo->frameID != frameID()) {
            RELEASE_LOG_ERROR(IPC, "WebFrameProxy::getFrameInfo: frameID mismatch");
            frameInfo->frameID = frameID();
        }
        completionHandler(WTF::move(*frameInfo));
    });
}

void WebFrameProxy::getFrameTree(CompletionHandler<void(std::optional<FrameTreeNodeData>&&)>&& completionHandler)
{
    class FrameInfoCallbackAggregator : public RefCounted<FrameInfoCallbackAggregator> {
    public:
        static Ref<FrameInfoCallbackAggregator> create(CompletionHandler<void(std::optional<FrameTreeNodeData>&&)>&& completionHandler, size_t childCount) { return adoptRef(*new FrameInfoCallbackAggregator(WTF::move(completionHandler), childCount)); }
        void setCurrentFrameData(FrameInfoData&& data) { m_currentFrameData = WTF::move(data); }
        void addChildFrameData(size_t index, FrameTreeNodeData&& data) { borrow(m_childFrameData)[index] = WTF::move(data); }
        ~FrameInfoCallbackAggregator()
        {
            // Drop child frames whose process did not reply.
            auto nonEmptyChildFrameData = WTF::compactMap(WTF::move(m_childFrameData), [](std::optional<FrameTreeNodeData>&& data) {
                return std::forward<decltype(data)>(data);
            });
            m_completionHandler(m_currentFrameData ? std::optional(FrameTreeNodeData {
                WTF::move(*m_currentFrameData),
                WTF::move(nonEmptyChildFrameData),
                { }, { }
            }) : std::nullopt);
        }

    private:
        FrameInfoCallbackAggregator(CompletionHandler<void(std::optional<FrameTreeNodeData>&&)>&& completionHandler, size_t childCount)
            : m_completionHandler(WTF::move(completionHandler))
            , m_childFrameData(FillWith { }, childCount, { }) { }

        CompletionHandler<void(std::optional<FrameTreeNodeData>&&)> m_completionHandler;
        std::optional<FrameInfoData> m_currentFrameData;
        Vector<std::optional<FrameTreeNodeData>> m_childFrameData;
    };

    Ref aggregator = FrameInfoCallbackAggregator::create(WTF::move(completionHandler), m_childFrames.size());
    getFrameInfo([aggregator] (std::optional<FrameInfoData>&& info) {
        if (info)
            aggregator->setCurrentFrameData(WTF::move(*info));
    });

    size_t index = 0;
    for (Ref childFrame : m_childFrames) {
        childFrame->getFrameTree([aggregator, index = index++] (std::optional<FrameTreeNodeData>&& data) {
            if (!data)
                return;
            aggregator->addChildFrameData(index, WTF::move(*data));
        });
    }
}

FrameTreeCreationParameters WebFrameProxy::frameTreeCreationParameters() const
{
    return {
        m_frameID,
        m_opener ? std::optional(m_opener->frameID()) : std::nullopt,
        m_frameName,
        process().coreProcessIdentifier(),
        calculateFrameTreeSyncData(),
        WTF::map(m_childFrames, [] (auto& frame) {
            return frame->frameTreeCreationParameters();
        })
    };
}

void WebFrameProxy::setProcess(FrameProcess& process)
{
    ASSERT(m_frameProcess.ptr() != &process);

    m_frameProcess->decrementFrameCount();
    m_frameProcess = process;
    if (RefPtr provisionalPage = m_page ? m_page->provisionalPageProxy() : nullptr)
        provisionalPage->updateFrameProcess();
    m_frameProcess->incrementFrameCount();

    if (m_page)
        m_page->inspectorController().frameDidChangeProcess(m_frameID, process.process().coreProcessIdentifier());
}

#if PLATFORM(COCOA)
void WebFrameProxy::setFindOverlayData(WebCore::PlatformLayerIdentifier rootContentsLayerID, Vector<WebCore::FloatRect>&& matchRects)
{
    ++m_receivedFindOverlayDataCount;
    if (matchRects.isEmpty()) {
        clearFindOverlayData();
        return;
    }
    FindOverlayData data { rootContentsLayerID, WTF::move(matchRects) };
    if (m_findOverlayData == data)
        return;
    m_findOverlayData = WTF::move(data);
    m_findOverlayDataGeneration.increment();
}

void WebFrameProxy::clearFindOverlayData()
{
    if (!m_findOverlayData)
        return;
    m_findOverlayData = std::nullopt;
    m_findOverlayDataGeneration.increment();
}
#endif

void WebFrameProxy::removeChildFrames()
{
    for (Ref childFrame : std::exchange(m_childFrames, { }))
        childFrame->m_parentFrame = nullptr;
}

Vector<Ref<WebFrameProxy>> WebFrameProxy::takeChildFrames()
{
    Vector<Ref<WebFrameProxy>> frames(ReserveCapacityTag { }, m_childFrames.size());
    for (auto& child : m_childFrames)
        frames.append(child.copyRef());

    // The back/forward cache is the only caller. The frames leave the page's frame tree without being destroyed.
    if (RefPtr page = m_page)
        page->inspectorController().framesWillDetachForBackForwardCache(frames);

    m_childFrames.clear();
    for (auto& frame : frames)
        frame->m_parentFrame = nullptr;
    return frames;
}

void WebFrameProxy::adoptChildFrames(Vector<Ref<WebFrameProxy>>&& frames)
{
    for (auto& frame : borrow(frames)) {
        frame->m_parentFrame = *this;
        m_childFrames.add(frame.copyRef());
    }

    if (RefPtr page = m_page)
        page->inspectorController().framesDidAttachFromBackForwardCache(frames);
}

bool WebFrameProxy::isFocused() const
{
    auto* webPage = page();
    return webPage && webPage->focusedFrame() == this;
}

void WebFrameProxy::remoteProcessDidTerminate(WebProcessProxy& process)
{
    if (RefPtr provisionalFrame = m_provisionalFrame; provisionalFrame && provisionalFrame->process().coreProcessIdentifier() == process.coreProcessIdentifier())
        cancelProvisionalFrame(process);

    for (Ref child : copyToVector(m_childFrames))
        child->remoteProcessDidTerminate(process);
    if (process.coreProcessIdentifier() != this->process().coreProcessIdentifier())
        return;

    if (RefPtr page = m_page) {
        for (Ref child : copyToVector(m_childFrames))
            page->frameWasRemoved(child->frameID(), child.ptr(), nullptr);
    }

#if PLATFORM(COCOA)
    clearFindOverlayData();
#endif

    if (m_frameLoadState.state() == FrameLoadState::State::Finished)
        return;

    notifyParentOfLoadCompletion(protect(this->process()));
}

Ref<FrameTreeSyncData> WebFrameProxy::calculateFrameTreeSyncData() const
{
#if ENABLE(APPLE_PAY)
    std::optional<const CertificateInfo> certificateInfo = m_certificateInfo.isEmpty() ? std::nullopt : std::optional<const CertificateInfo>(m_certificateInfo);
    bool isSecureForPaymentSession = PaymentSession::isSecureForSession(url(), WTF::move(certificateInfo));
#else
    bool isSecureForPaymentSession = false;
#endif

    return FrameTreeSyncData::create(isSecureForPaymentSession, securityOrigin(), m_documentSecurityPolicy, m_cspOriginsThatUpgradeInsecureNavigations, url().protocol().toString(), FrameRectAndZoom { { }, frameOwnerZoom() }, m_subresourceCachePolicy, FrameGeometrySyncData { m_frameGeometry }, FrameViewportInfo { m_frameViewportInfo });
}

Ref<SecurityOrigin> WebFrameProxy::securityOrigin() const
{
    ASSERT(m_documentSecurityOrigin);
    return *m_documentSecurityOrigin;
}

SecurityOriginData WebFrameProxy::documentSecurityOriginData() const
{
    if (RefPtr origin = m_documentSecurityOrigin)
        return origin->data();
    return SecurityOriginData::fromURL(url());
}

FrameStateSnapshot WebFrameProxy::stateSnapshot() const
{
    RefPtr parent = parentFrame();
    RefPtr mainFrame = this->mainFrame();
    return FrameStateSnapshot {
        certificateInfo(),
        url(),
        documentSecurityOriginData(),
        mainFrame ? mainFrame->documentSecurityOriginData() : SecurityOriginData { },
        parent ? std::optional(parent->frameID()) : std::nullopt,
        title(),
        isMainFrame(),
        processID(),
        page()
    };
}

const FrameStateSnapshot* WebFrameProxy::formerDocumentSnapshot(ProcessIdentifier processID) const
{
    return m_formerDocumentSnapshots.get(processID);
}

bool WebFrameProxy::isSameOriginAs(const WebFrameProxy& frame) const
{
    return &frame == this || securityOrigin()->isSameOriginAs(frame.securityOrigin());
}

void WebFrameProxy::broadcastFrameTreeSyncData(Ref<FrameTreeSyncData>&& data)
{
    RefPtr webPage = m_page.get();
    if (!webPage)
        return;

    RELEASE_ASSERT(protect(webPage->preferences())->siteIsolationEnabled());

    webPage->forEachWebContentProcess([&](auto& webProcess, auto pageID) {
        webProcess.send(Messages::WebPage::AllFrameTreeSyncDataChangedInAnotherProcess(m_frameID, data), pageID);
    });

    if (isMainFrame()) {
        protect(webPage->browsingContextGroup())->forEachRemotePage(*webPage, [&](auto& remotePage) {
            remotePage.setLastSentMainFrameViewportInfo(data->frameViewportInfo);
        });
    }
}

void WebFrameProxy::notifyParentOfLoadCompletion(WebProcessProxy& childFrameProcess)
{
    RefPtr parentFrame = this->parentFrame();
    if (!parentFrame)
        return;
    auto webPageID = parentFrame->webPageIDInCurrentProcess();
    if (!webPageID)
        return;
    Ref parentFrameProcess = parentFrame->process();
    if (parentFrameProcess->coreProcessIdentifier() == childFrameProcess.coreProcessIdentifier())
        return;

    parentFrameProcess->send(Messages::WebPage::DidFinishLoadInAnotherProcess(frameID()), *webPageID);
}

std::optional<WebCore::PageIdentifier> WebFrameProxy::webPageIDInCurrentProcess() const
{
    RefPtr page = m_page;
    if (!page)
        return std::nullopt;
    Ref process = this->process();
    if (page->isTerminatedSubframeProcess(process))
        return std::nullopt;
    return page->webPageIDInProcess(process);
}

auto WebFrameProxy::traverseNext() const -> TraversalResult
{
    if (RefPtr child = firstChild())
        return { WTF::move(child), DidWrap::No };

    RefPtr sibling = nextSibling();
    if (sibling)
        return { WTF::move(sibling), DidWrap::No };

    RefPtr frame = this;
    while (!sibling) {
        frame = frame->parentFrame();
        if (!frame)
            return { };
        sibling = frame->nextSibling();
    }

    if (frame)
        return { WTF::move(sibling), DidWrap::No };

    return { };
}

auto WebFrameProxy::traverseNext(CanWrap canWrap) const -> TraversalResult
{
    if (RefPtr frame = traverseNext().frame)
        return { WTF::move(frame), DidWrap::No };

    if (canWrap == CanWrap::Yes) {
        if (RefPtr page = m_page.get())
            return { page->mainFrame(), DidWrap::Yes };

    }
    return { };
}

WebFrameProxy* WebFrameProxy::traverseNext(const WebFrameProxy* stayWithin) const
{
    if (auto* child = firstChild())
        return child;

    if (this == stayWithin)
        return nullptr;

    if (auto* sibling = nextSibling())
        return sibling;

    auto* frame = this;
    while (frame && (!stayWithin || frame->parentFrame() != stayWithin)) {
        frame = frame->parentFrame();
        if (!frame)
            return nullptr;
        if (auto* sibling = frame->nextSibling())
            return sibling;
    }
    return nullptr;
}

auto WebFrameProxy::traversePrevious(CanWrap canWrap) -> TraversalResult
{
    if (RefPtr previousSibling = this->previousSibling())
        return { previousSibling->deepLastChild(), DidWrap::No };
    if (RefPtr parent = parentFrame())
        return { WTF::move(parent), DidWrap::No };

    if (canWrap == CanWrap::Yes)
        return { deepLastChild(), DidWrap::Yes };
    return { };
}

RefPtr<WebFrameProxy> WebFrameProxy::deepLastChild()
{
    WebFrameProxy* result = this;
    for (auto* last = lastChild(); last; last = last->lastChild())
        result = last;
    return result;
}

WebFrameProxy* WebFrameProxy::firstChild() const
{
    if (m_childFrames.isEmpty())
        return nullptr;
    return m_childFrames.first().ptr();
}

WebFrameProxy* WebFrameProxy::lastChild() const
{
    if (m_childFrames.isEmpty())
        return nullptr;
    return m_childFrames.last().ptr();
}

WebFrameProxy* WebFrameProxy::nextSibling() const
{
    if (!m_parentFrame)
        return nullptr;

    auto& siblings = m_parentFrame->m_childFrames;
    auto it = siblings.find(this);
    ASSERT(it != siblings.end());
    if (it == siblings.end() || ++it == siblings.end())
        return nullptr;
    return it->ptr();
}

WebFrameProxy* WebFrameProxy::previousSibling() const
{
    if (!m_parentFrame)
        return nullptr;

    auto& siblings = m_parentFrame->m_childFrames;
    auto it = siblings.find(this);
    ASSERT(it != siblings.end());
    if (it == siblings.end() || it == siblings.begin())
        return nullptr;
    return (--it)->ptr();
}

RefPtr<WebFrameProxy> WebFrameProxy::childFrame(uint64_t index) const
{
    if (index >= m_childFrames.size())
        return nullptr;
    return std::next(m_childFrames.begin(), static_cast<ptrdiff_t>(index))->ptr();
}

std::optional<uint64_t> WebFrameProxy::indexInFrameTreeSiblings() const
{
    auto* parent = m_parentFrame.get();
    if (!parent)
        return std::nullopt;
    uint64_t index = 0;
    for (auto& child : parent->m_childFrames) {
        if (child.ptr() == this)
            return index;
        index++;
    }
    ASSERT_NOT_REACHED("This frame should be in its parent's child frames");
    return std::nullopt;
}

void WebFrameProxy::updateOpener(std::optional<WebCore::FrameIdentifier> newOpener)
{
    RefPtr previousOpener = m_opener.get();
    m_opener = WebFrameProxy::webFrame(newOpener);

    RefPtr webPage = page();
    if (!m_opener && webPage && !protect(webPage->preferences())->siteIsolationEnabled())
        m_disownedOpener = previousOpener.get();
}

Ref<WebFrameProxy> WebFrameProxy::rootFrame()
{
    Ref rootFrame = *this;
    while (rootFrame->m_parentFrame && rootFrame->m_parentFrame->process().coreProcessIdentifier() == process().coreProcessIdentifier())
        rootFrame = *rootFrame->m_parentFrame;
    return rootFrame;
}

RefPtr<WebFrameProxy> WebFrameProxy::mainFrame()
{
    Ref mainFrame = *this;
    while (mainFrame->m_parentFrame)
        mainFrame = *mainFrame->m_parentFrame;
    if (!mainFrame->isMainFrame())
        return nullptr;
    return mainFrame;
}

RefPtr<const WebFrameProxy> WebFrameProxy::mainFrame() const
{
    Ref mainFrame = *this;
    while (mainFrame->m_parentFrame)
        mainFrame = *mainFrame->m_parentFrame;
    if (!mainFrame->isMainFrame())
        return nullptr;
    return mainFrame;
}

// https://html.spec.whatwg.org/multipage/interaction.html#activation-notification
// Mirrors LocalDOMWindow::notifyActivated. We track activation in the UIProcess so that a
// compromised WebContent process cannot fabricate transient activation when calling APIs
// such as RequestDOMPasteAccess.
void WebFrameProxy::notifyActivated(MonotonicTime activationTime)
{
    m_lastActivationTimestamp = activationTime;

    for (RefPtr ancestor = m_parentFrame.get(); ancestor; ancestor = ancestor->m_parentFrame.get())
        ancestor->m_lastActivationTimestamp = activationTime;

    propagateActivationToSameOriginDescendants(documentSecurityOriginData(), activationTime);
}

void WebFrameProxy::propagateActivationToSameOriginDescendants(const WebCore::SecurityOriginData& rootOrigin, MonotonicTime activationTime)
{
    for (Ref child : m_childFrames) {
        if (child->documentSecurityOriginData() == rootOrigin)
            child->m_lastActivationTimestamp = activationTime;
        child->propagateActivationToSameOriginDescendants(rootOrigin, activationTime);
    }
}

bool WebFrameProxy::hasTransientActivation() const
{
    auto now = MonotonicTime::now();
    return now >= m_lastActivationTimestamp && now < (m_lastActivationTimestamp + WebCore::LocalDOMWindow::transientActivationDuration());
}

// https://html.spec.whatwg.org/multipage/interaction.html#consume-user-activation
// Mirrors LocalDOMWindow::consumeTransientActivation, for APIs that consume transient activation
// once the UIProcess has validated it.
bool WebFrameProxy::consumeTransientActivation()
{
    if (!hasTransientActivation())
        return false;

    Ref top = *this;
    while (RefPtr parent = top->m_parentFrame)
        top = parent.releaseNonNull();

    for (RefPtr frame = top.ptr(); frame; frame = frame->traverseNext(top.ptr())) {
        if (!frame->m_lastActivationTimestamp.isInfinity())
            frame->m_lastActivationTimestamp = -MonotonicTime::infinity();
    }
    return true;
}

bool WebFrameProxy::isMainFrame() const
{
    return m_frameLoadState.isMainFrame() == IsMainFrame::Yes;
}

void WebFrameProxy::updateScrollingMode(WebCore::ScrollbarMode scrollingMode)
{
    m_scrollingMode = scrollingMode;
    if (RefPtr page = m_page.get())
        page->sendToProcessContainingFrame(m_frameID, Messages::WebPage::UpdateFrameScrollingMode(m_frameID, scrollingMode));
}

void WebFrameProxy::setAppBadge(IPC::Connection& connection, IPC::Untrusted<WebCore::SecurityOriginData>&& untrustedOrigin, std::optional<uint64_t> badge)
{
    // A web archive can claim any origin, so it must not badge the app of one.
    if (WebProcessProxy::fromConnection(connection)->hasCommittedWebArchive())
        return;

    EXTRACT_WITH_MESSAGE_CHECK(origin, untrustedOrigin, ProcessSpeaksForDomain { connection, ShouldCheckWithoutSiteIsolation::Yes });

    if (RefPtr webPageProxy = m_page.get())
        webPageProxy->uiClient().updateAppBadge(*webPageProxy, origin, badge);
}

void WebFrameProxy::didChangeCSPOriginsThatUpgradeInsecureNavigations(IPC::Connection& connection, IPC::Untrusted<HashSet<WebCore::SecurityOriginData>>&& untrustedCspOriginsThatUpgradeInsecureNavigations)
{
    EXTRACT_WITH_MESSAGE_CHECK(cspOriginsThatUpgradeInsecureNavigations, untrustedCspOriginsThatUpgradeInsecureNavigations, ProcessSpeaksForDomain { connection });

    // Only the process hosting the frame may replace its set.
    if (!process().hasConnection(connection))
        return;

    if (RefPtr parent = parentFrame())
        cspOriginsThatUpgradeInsecureNavigations.addAll(parent->cspOriginsThatUpgradeInsecureNavigations());
    setCSPOriginsThatUpgradeInsecureNavigations(WTF::move(cspOriginsThatUpgradeInsecureNavigations));
    if (m_documentSecurityPolicy)
        m_documentSecurityPolicy->hasUpgradeInsecureRequests = true;
    if (RefPtr webPage = page(); webPage && protect(webPage->preferences())->siteIsolationEnabled())
        broadcastFrameTreeSyncData(calculateFrameTreeSyncData());
}

void WebFrameProxy::findFocusableElementDescendingIntoRemoteFrame(WebCore::FocusDirection direction, const WebCore::FocusEventData& focusEventData, WebCore::ShouldFocusElement shouldFocusElement, CompletionHandler<void(WebCore::FoundElementInRemoteFrame)>&& completionHandler)
{
    RefPtr page = m_page.get();
    if (!page) {
        completionHandler(WebCore::FoundElementInRemoteFrame::No);
        return;
    }

    Ref targetProcess = process();
    targetProcess->startResponsivenessTimer();
    page->crossProcessFocusSearchWillStart();
    sendWithAsyncReply(Messages::WebFrame::FindFocusableElementDescendingIntoRemoteFrame(direction, focusEventData, shouldFocusElement), [protectedThis = Ref { *this }, weakTargetProcess = WeakPtr { targetProcess.get() }, shouldFocusElement, completionHandler = WTF::move(completionHandler)](WebCore::FoundElementInRemoteFrame foundElement) mutable {
        if (RefPtr targetProcess = weakTargetProcess)
            targetProcess->stopResponsivenessTimer();
        completionHandler(foundElement);
        RefPtr page = protectedThis->page();
        if (!page)
            return;
        bool frameWillBeFocused = foundElement == WebCore::FoundElementInRemoteFrame::No && shouldFocusElement == WebCore::ShouldFocusElement::Yes;
        page->crossProcessFocusSearchDidFinish(frameWillBeFocused ? protectedThis.ptr() : nullptr);
    });
}

void WebFrameProxy::findFocusableElementContinuingFromFrame(IPC::Connection& connection, WebCore::FocusDirection direction, WebCore::FrameIdentifier frameID, const WebCore::FocusEventData& focusEventData, WebCore::ShouldFocusElement shouldFocusElement)
{
    RefPtr frame = WebFrameProxy::webFrame(frameID);
    if (!frame || !frame->process().hasConnection(connection))
        return;

    Ref targetProcess = process();
    targetProcess->startResponsivenessTimer();
    if (RefPtr page = m_page)
        page->crossProcessFocusSearchWillStart();
    sendWithAsyncReply(Messages::WebFrame::FindFocusableElementContinuingFromFrame(direction, frameID, focusEventData, shouldFocusElement), [weakPage = m_page, weakTargetProcess = WeakPtr { targetProcess.get() }] {
        if (RefPtr targetProcess = weakTargetProcess)
            targetProcess->stopResponsivenessTimer();
        if (RefPtr page = weakPage)
            page->crossProcessFocusSearchDidFinish(nullptr);
    });
}

void WebFrameProxy::scrollRectToVisibleContinuingFromFrame(IPC::Connection& connection, WebCore::FrameIdentifier childFrameID, const WebCore::IntRect& rectInChildFrameView, const WebCore::ScrollRectToVisibleOptions& options)
{
    scrollRectToVisibleContinuingFromFrameInternal(connection, childFrameID, rectInChildFrameView, options, { });
}

void WebFrameProxy::scrollRectToVisibleContinuingFromFrameAndNotifyWhenScrolled(IPC::Connection& connection, WebCore::FrameIdentifier childFrameID, const WebCore::IntRect& rectInChildFrameView, const WebCore::ScrollRectToVisibleOptions& options, CompletionHandler<void()>&& completionHandler)
{
    scrollRectToVisibleContinuingFromFrameInternal(connection, childFrameID, rectInChildFrameView, options, WTF::move(completionHandler));
}

void WebFrameProxy::scrollRectToVisibleContinuingFromFrameInternal(IPC::Connection& connection, WebCore::FrameIdentifier childFrameID, const WebCore::IntRect& rectInChildFrameView, const WebCore::ScrollRectToVisibleOptions& options, CompletionHandlerCallingScope&& didScroll)
{
    RefPtr childFrame = WebFrameProxy::webFrame(childFrameID);
    if (!childFrame || childFrame->parentFrame() != this || !childFrame->process().hasConnection(connection))
        return;
    if (!didScroll) {
        send(Messages::WebFrame::ScrollRectToVisibleContinuingFromFrame(childFrameID, rectInChildFrameView, options));
        return;
    }
    sendWithAsyncReply(Messages::WebFrame::ScrollRectToVisibleContinuingFromFrameAndNotifyWhenScrolled(childFrameID, rectInChildFrameView, options), didScroll.release());
}

void WebFrameProxy::stopAllLoadersFromParentFrame(IPC::Connection& connection, WebCore::ClearProvisionalItem clearProvisionalItem)
{
    RefPtr parentFrame = this->parentFrame();
    if (!parentFrame || !parentFrame->process().hasConnection(connection))
        return;
    send(Messages::WebFrame::StopAllLoadersFromParentFrame(clearProvisionalItem));
    if (clearProvisionalItem == WebCore::ClearProvisionalItem::Yes)
        takeProvisionalFrame();
}

void WebFrameProxy::disposeOfForwardNavigationEntriesInParents(IPC::Connection& connection, WebCore::FrameIdentifier navigatedFrameID, WebCore::BackForwardItemIdentifier itemID)
{
    RefPtr navigatedFrame = WebFrameProxy::webFrame(navigatedFrameID);
    if (!navigatedFrame || navigatedFrame->page() != page())
        return;

    // Either the process of the navigated frame is starting from the main frame, or the process of the parent of this
    // frame is continuing down to it.
    RefPtr parentFrame = this->parentFrame();
    if (!navigatedFrame->process().hasConnection(connection) && !(parentFrame && parentFrame->process().hasConnection(connection)))
        return;

    send(Messages::WebFrame::DisposeOfForwardNavigationEntriesInParents(navigatedFrameID, itemID));
}

std::optional<SharedPreferencesForWebProcess> WebFrameProxy::sharedPreferencesForWebProcess() const
{
    return process().sharedPreferencesForWebProcess();
}

void WebFrameProxy::takeSnapshotOfNode(JSHandleIdentifier identifier, CompletionHandler<void(std::optional<ShareableBitmapHandle>&&)>&& completion)
{
    if (!m_page)
        return completion({ });

    sendWithAsyncReply(Messages::WebFrame::TakeSnapshotOfNode(identifier), WTF::move(completion));
}

void WebFrameProxy::sendMessageToInspectorFrontend(const String& targetId, const String& message)
{
    if (RefPtr page = m_page.get())
        page->inspectorController().sendMessageToInspectorFrontend(targetId, message);
}

void WebFrameProxy::requestTextExtraction(WebCore::TextExtraction::Request&& request, CompletionHandler<void(WebCore::TextExtraction::Result&&)>&& completion)
{
    if (RefPtr page = m_page.get(); !page || !page->hasRunningProcess())
        return completion({ });

    sendWithAsyncReply(Messages::WebFrame::RequestTextExtraction(WTF::move(request)), WTF::move(completion));
}

void WebFrameProxy::handleTextExtractionInteraction(TextExtraction::Interaction&& interaction, CompletionHandler<void(bool, String&&, Vector<String>&&, FloatRect)>&& completion)
{
    if (RefPtr page = m_page.get(); !page || !page->hasRunningProcess()) {
        ASSERT_NOT_REACHED();
        return completion(false, "Internal inconsistency / unexpected state. Please file a bug"_s, { }, { });
    }

    sendWithAsyncReply(Messages::WebFrame::HandleTextExtractionInteraction(WTF::move(interaction)), WTF::move(completion));
}

void WebFrameProxy::takeSnapshotOfExtractedText(TextExtraction::ExtractedText&& extractedText, CompletionHandler<void(RefPtr<TextIndicator>&&)>&& completion)
{
    if (RefPtr page = m_page.get(); !page || !page->hasRunningProcess())
        return completion({ });

    sendWithAsyncReply(Messages::WebFrame::TakeSnapshotOfExtractedText(WTF::move(extractedText)), WTF::move(completion));
}

void WebFrameProxy::describeTextExtractionInteraction(TextExtraction::Interaction&& interaction, CompletionHandler<void(TextExtraction::InteractionDescription&&)>&& completion)
{
    if (RefPtr page = m_page.get(); !page || !page->hasRunningProcess()) {
        ASSERT_NOT_REACHED();
        return completion({ "Internal inconsistency / unexpected state. Please file a bug"_s, { } });
    }

    sendWithAsyncReply(Messages::WebFrame::DescribeTextExtractionInteraction(WTF::move(interaction)), WTF::move(completion));
}

void WebFrameProxy::requestJSHandleForExtractedText(TextExtraction::ExtractedText&& extractedText, CompletionHandler<void(std::optional<JSHandleInfo>&&)>&& completion)
{
    if (RefPtr page = m_page.get(); !page || !page->hasRunningProcess())
        return completion({ });

    sendWithAsyncReply(Messages::WebFrame::RequestJSHandleForExtractedText(WTF::move(extractedText)), WTF::move(completion));
}

void WebFrameProxy::requestContainerJSHandleForExtractedText(TextExtraction::ExtractedText&& extractedText, CompletionHandler<void(std::optional<JSHandleInfo>&&)>&& completion)
{
    if (RefPtr page = m_page.get(); !page || !page->hasRunningProcess())
        return completion({ });

    sendWithAsyncReply(Messages::WebFrame::RequestContainerJSHandleForExtractedText(WTF::move(extractedText)), WTF::move(completion));
}

void WebFrameProxy::requestContainerJSHandleForSearchTexts(Vector<String>&& searchTexts, std::optional<NodeIdentifier>&& targetNodeIdentifier, CompletionHandler<void(std::optional<JSHandleInfo>&&)>&& completion)
{
    if (RefPtr page = m_page.get(); !page || !page->hasRunningProcess())
        return completion({ });

    sendWithAsyncReply(Messages::WebFrame::RequestContainerJSHandleForSearchTexts(WTF::move(searchTexts), WTF::move(targetNodeIdentifier)), WTF::move(completion));
}

void WebFrameProxy::requestContentFrameIdentifierForNode(NodeIdentifier nodeIdentifier, CompletionHandler<void(std::optional<WebCore::FrameIdentifier>&&)>&& completion)
{
    if (RefPtr page = m_page.get(); !page || !page->hasRunningProcess())
        return completion({ });

    sendWithAsyncReply(Messages::WebFrame::RequestContentFrameIdentifierForNode(nodeIdentifier), WTF::move(completion));
}

void WebFrameProxy::requestJSHandlesForOutOfFlowElements(API::ContentWorld& world, CompletionHandler<void(Vector<JSHandleInfo>&&)>&& completion)
{
    if (RefPtr page = m_page; !page || !page->hasRunningProcess())
        return completion({ });

    sendWithAsyncReply(Messages::WebFrame::RequestJSHandlesForOutOfFlowElements(world.worldDataForProcess(protect(process()))), WTF::move(completion));
}

void WebFrameProxy::findFirstConnectedNode(Vector<NodeIdentifier>&& candidates, CompletionHandler<void(std::optional<NodeIdentifier>)>&& completion)
{
    if (RefPtr page = m_page.get(); !page || !page->hasRunningProcess())
        return completion({ });

    sendWithAsyncReply(Messages::WebFrame::FindFirstConnectedNode(WTF::move(candidates)), WTF::move(completion));
}

void WebFrameProxy::getSelectorPathsForNode(JSHandleInfo&& handle, CompletionHandler<void(Vector<HashSet<String>>&&)>&& completion)
{
    if (RefPtr page = m_page.get(); !page || !page->hasRunningProcess())
        return completion({ });

    sendWithAsyncReply(Messages::WebFrame::GetSelectorPathsForNode(WTF::move(handle)), WTF::move(completion));
}

void WebFrameProxy::getNodeForSelectorPaths(Vector<HashSet<String>>&& selectors, CompletionHandler<void(std::optional<JSHandleInfo>&&)>&& completion)
{
    if (RefPtr page = m_page.get(); !page || !page->hasRunningProcess())
        return completion({ });

    sendWithAsyncReply(Messages::WebFrame::GetNodeForSelectorPaths(WTF::move(selectors)), WTF::move(completion));
}

ProvisionalFrameCreationParameters WebFrameProxy::provisionalFrameCreationParameters(std::optional<WebCore::FrameIdentifier> frameIDBeforeProvisionalNavigation, std::optional<LayerHostingContextIdentifier> layerHostingContextIdentifier, CommitTiming commitTiming)
{
    return ProvisionalFrameCreationParameters {
        frameID(),
        frameIDBeforeProvisionalNavigation,
        layerHostingContextIdentifier,
        effectiveSandboxFlags(),
        effectiveReferrerPolicy(),
        scrollingMode(),
        remoteFrameRect(),
        commitTiming,
        m_page ? m_page->pageZoomFactor() : 1,
        m_page ? m_page->textZoomFactor() : 1,
    };
}

void WebFrameProxy::updateDocumentSecurityOrigin(WebCore::SandboxFlags responseSandboxFlags)
{
    // Match Document::initSecurityContext(), which can only inherit from a parent or opener in its own process.
    RefPtr owner = parentFrame();
    if (!owner || &owner->process() != &process())
        owner = opener();
    if (owner && &owner->process() != &process())
        owner = nullptr;
    RefPtr ownerOrigin = owner ? owner->securityOrigin().ptr() : nullptr;
    m_documentSecurityOrigin = SecurityPolicy::determineOrigin(url(), m_effectiveSandboxFlags | responseSandboxFlags, ownerOrigin.get());
}

WebCore::CertificateInfo WebFrameProxy::provisionalCertificateInfoFromNetworkProcess(const URL& url) const
{
    String hostAndPort = url.hostAndPort();
    if (hostAndPort.isNull())
        return { };

    if (!url.protocolIsSecure())
        return { };

    RefPtr provisionalFrame = m_provisionalFrame;
    Ref process = provisionalFrame ? provisionalFrame->process() : this->process();
    if (auto certificateInfo = process->certificateInfoForHostAndPort(hostAndPort); !certificateInfo.isEmpty())
        return certificateInfo;

    RefPtr page = m_page.get();
    if (!page)
        return { };
    RefPtr networkProcess = page->websiteDataStore().networkProcessIfExists();
    if (!networkProcess)
        return { };
    RefPtr connection = networkProcess->connection();
    if (!connection)
        return { };

    connection->waitForAndDispatchImmediately<Messages::WebFrameProxyFromNetworkProcess::ReceivedMainResourceResponseWithCertificateInfo>(frameID(), 0_s);

    auto certificateInfo = process->certificateInfoForHostAndPort(hostAndPort);
    if (certificateInfo.isEmpty())
        RELEASE_LOG_ERROR(Network, "Unexpectedly missing certificate info");
    return certificateInfo;
}

void WebFrameProxy::commitCertificateInfo(const URL& url, bool hasCertificateInfo)
{
    m_certificateInfo = hasCertificateInfo ? provisionalCertificateInfoFromNetworkProcess(url) : CertificateInfo();
}

void WebFrameProxy::receivedMainResourceResponseWithCertificateInfo(String&& hostAndPort, WebCore::CertificateInfo&& certificateInfo)
{
    if (RefPtr provisionalFrame = m_provisionalFrame)
        return protect(provisionalFrame->process())->setCertificateInfoForHostAndPort(WTF::move(hostAndPort), WTF::move(certificateInfo));
    protect(process())->setCertificateInfoForHostAndPort(WTF::move(hostAndPort), WTF::move(certificateInfo));
}

} // namespace WebKit

#undef MESSAGE_CHECK
#undef EXTRACT_WITH_MESSAGE_CHECK
