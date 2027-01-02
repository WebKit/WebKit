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
#include "WebFrame.h"

#include "APIArray.h"
#include "ContentWorldShared.h"
#include "DownloadManager.h"
#include "DrawingArea.h"
#include "FrameInfoData.h"
#include "FrameInspectorTarget.h"
#include "FrameTreeNodeData.h"
#include "InjectedBundleCSSStyleDeclarationHandle.h"
#include "InjectedBundleHitTestResult.h"
#include "InjectedBundleNodeHandle.h"
#include "InjectedBundleRangeHandle.h"
#include "InjectedBundleScriptWorld.h"
#include "JSHandleInfo.h"
#include "Logging.h"
#include "MessageSenderInlines.h"
#include "NetworkConnectionToWebProcessMessages.h"
#include "NetworkProcessConnection.h"
#include "PluginView.h"
#include "ProvisionalFrameCreationParameters.h"
#include "SessionState.h"
#include "SessionStateConversion.h"
#include "WKAPICast.h"
#include "WKBundleAPICast.h"
#include "WebChromeClient.h"
#include "WebContextMenu.h"
#include "WebEventConversion.h"
#include "WebFrameProxyMessages.h"
#include "WebHistoryItemClient.h"
#include "WebImage.h"
#include "WebInspectorBackend.h"
#include "WebKeyboardEvent.h"
#include "WebLocalFrameLoaderClient.h"
#include "WebPage.h"
#include "WebPageProxyMessages.h"
#include "WebProcess.h"
#include "WebRemoteFrameClient.h"
#include "WebsitePoliciesData.h"
#include <JavaScriptCore/APICast.h>
#include <JavaScriptCore/JSContextRef.h>
#include <JavaScriptCore/JSGlobalObjectInlines.h>
#include <JavaScriptCore/JSLock.h>
#include <JavaScriptCore/JSValueRef.h>
#include <WebCore/AXObjectCache.h>
#include <WebCore/ArchiveResource.h>
#include <WebCore/BackForwardCache.h>
#include <WebCore/CertificateInfo.h>
#include <WebCore/Chrome.h>
#include <WebCore/ContainerNodeInlines.h>
#include <WebCore/ContextMenuController.h>
#include <WebCore/DOMWrapperWorld.h>
#include <WebCore/DocumentInlines.h>
#include <WebCore/DocumentLoader.h>
#include <WebCore/DocumentPage.h>
#include <WebCore/DocumentQuirks.h>
#include <WebCore/DocumentSecurityOrigin.h>
#include <WebCore/DocumentView.h>
#include <WebCore/DocumentWindow.h>
#include <WebCore/Editor.h>
#include <WebCore/ElementChildIteratorInlines.h>
#include <WebCore/ElementInlines.h>
#include <WebCore/ElementTargetingController.h>
#include <WebCore/EventHandler.h>
#include <WebCore/File.h>
#include <WebCore/FocusController.h>
#include <WebCore/FocusControllerTypes.h>
#include <WebCore/FocusEventData.h>
#include <WebCore/FrameDestructionObserverInlines.h>
#include <WebCore/FrameInlines.h>
#include <WebCore/FrameLoader.h>
#include <WebCore/FrameSnapshotting.h>
#include <WebCore/HTMLFormElement.h>
#include <WebCore/HTMLFrameOwnerElement.h>
#include <WebCore/HTMLInputElement.h>
#include <WebCore/HTMLNames.h>
#include <WebCore/HTMLSelectElement.h>
#include <WebCore/HTMLTextAreaElement.h>
#include <WebCore/HandleUserInputEventResult.h>
#include <WebCore/HistoryController.h>
#include <WebCore/HistoryItem.h>
#include <WebCore/ImageBuffer.h>
#include <WebCore/ImageData.h>
#include <WebCore/JSCSSStyleDeclaration.h>
#include <WebCore/JSElement.h>
#include <WebCore/JSFile.h>
#include <WebCore/JSImageData.h>
#include <WebCore/JSNode.h>
#include <WebCore/JSOffscreenCanvas.h>
#include <WebCore/JSRange.h>
#include <WebCore/LocalFrameInlines.h>
#include <WebCore/LocalFrameView.h>
#include <WebCore/MouseEventTypes.h>
#include <WebCore/NativeImage.h>
#include <WebCore/NavigationActivation.h>
#include <WebCore/NodeDocument.h>
#include <WebCore/OffscreenCanvas.h>
#include <WebCore/OriginAccessPatterns.h>
#include <WebCore/PluginDocument.h>
#include <WebCore/PointerCaptureController.h>
#include <WebCore/ReferrerPolicy.h>
#include <WebCore/RemoteDOMWindow.h>
#include <WebCore/RemoteFrame.h>
#include <WebCore/RemoteFrameView.h>
#include <WebCore/RemoteUserInputEventData.h>
#include <WebCore/RenderElementInlines.h>
#include <WebCore/RenderLayer.h>
#include <WebCore/RenderLayerCompositor.h>
#include <WebCore/RenderTreeAsText.h>
#include <WebCore/RenderView.h>
#include <WebCore/ScriptController.h>
#include <WebCore/SecurityOrigin.h>
#include <WebCore/Settings.h>
#include <WebCore/ShareableBitmap.h>
#include <WebCore/ShareableBitmapHandle.h>
#include <WebCore/SharedMemory.h>
#include <WebCore/SubresourceLoader.h>
#include <WebCore/TextExtraction.h>
#include <WebCore/TextIterator.h>
#include <WebCore/TextResourceDecoder.h>
#include <WebCore/WebKitJSHandle.h>
#include <wtf/Borrow.h>
#include <wtf/CoroutineUtilities.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringBuilder.h>

#if PLATFORM(COCOA)
#include <WebCore/LegacyWebArchive.h>
#endif

#if ENABLE(PDF_PLUGIN)
#include "PDFPluginBase.h"
#endif

namespace WebKit {
using namespace WebCore;

void WebFrame::initWithCoreMainFrame(WebPage& page, Frame& coreFrame)
{
    m_coreFrame = coreFrame;
    m_coreFrame->tree().setSpecifiedName(nullAtom());
    if (RefPtr localFrame = dynamicDowncast<LocalFrame>(coreFrame))
        localFrame->init();
}

Ref<WebFrame> WebFrame::createSubframe(WebPage& page, WebFrame& parent, const AtomString& frameName, HTMLFrameOwnerElement& ownerElement)
{
    auto effectiveSandboxFlags = ownerElement.sandboxFlags();
    if (RefPtr parentLocalFrame = parent.coreLocalFrame())
        effectiveSandboxFlags.add(parentLocalFrame->effectiveSandboxFlags());
    auto effectiveReferrerPolicy = resolveEmptyReferrerPolicy(ownerElement.referrerPolicy(), protect(ownerElement.document())->referrerPolicy());

    auto frameID = WebCore::generateFrameIdentifier();
    auto frame = create(page, frameID);
    ASSERT(page.corePage());
    auto coreFrame = LocalFrame::createSubframe(*protect(page.corePage()), [frame] (auto& localFrame, auto& frameLoader) {
        return makeUniqueRefWithoutRefCountedCheck<WebLocalFrameLoaderClient>(localFrame, frameLoader, frame.get(), frame->makeInvalidator());
    }, frameID, effectiveSandboxFlags, effectiveReferrerPolicy, ownerElement, WebCore::FrameTreeSyncData::create());
    frame->m_coreFrame = coreFrame.get();

    page.send(Messages::WebPageProxy::DidCreateSubframe(parent.frameID(), coreFrame->frameID(), frameName, effectiveSandboxFlags, effectiveReferrerPolicy, ownerElement.scrollingMode()));

    coreFrame->tree().setSpecifiedName(frameName);
    ASSERT(ownerElement.document().frame());
    coreFrame->init();

    if (RefPtr backend = Ref { page }->inspector(WebPage::LazyCreationPolicy::UseExistingOnly))
        backend->ensureInstrumentationForFrame(coreFrame.get());

    return frame;
}

Ref<WebFrame> WebFrame::createRemoteSubframe(WebPage& page, WebFrame& parent, WebCore::FrameIdentifier frameID, const String& frameName, std::optional<WebCore::FrameIdentifier> openerFrameID, WebCore::ProcessIdentifier hostingProcessID, Ref<WebCore::FrameTreeSyncData>&& frameTreeSyncData)
{
    RefPtr<WebCore::Frame> opener;
    if (openerFrameID) {
        if (RefPtr openerWebFrame = WebProcess::singleton().webFrame(*openerFrameID))
            opener = openerWebFrame->coreFrame();
    }

    RefPtr corePage = page.corePage();
    RefPtr parentCoreFrame = parent.coreFrame();

    auto frame = create(page, frameID);
    RELEASE_ASSERT(corePage);
    RELEASE_ASSERT(parentCoreFrame);
    auto coreFrame = RemoteFrame::createSubframe(*corePage, [frame] (auto&) {
        return makeUniqueRef<WebRemoteFrameClient>(frame.copyRef(), frame->makeInvalidator());
    }, frameID, *parentCoreFrame, opener.get(), std::nullopt, WTF::move(frameTreeSyncData), WebCore::Frame::AddToFrameTree::Yes);
    coreFrame->setHostingProcessIdentifier(hostingProcessID);
    frame->m_coreFrame = coreFrame.get();
    coreFrame->tree().setSpecifiedName(AtomString(frameName));
    return frame;
}

WebFrame::WebFrame(WebPage& page, WebCore::FrameIdentifier frameID)
    : m_page(page)
    , m_frameID(frameID)
{
    ASSERT(!WebProcess::singleton().webFrame(m_frameID));
    WebProcess::singleton().addWebFrame(m_frameID, this);
}

WebLocalFrameLoaderClient* WebFrame::localFrameLoaderClient() const
{
    if (auto* localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get()))
        return dynamicDowncast<WebLocalFrameLoaderClient>(localFrame->loader().client());
    return nullptr;
}

WebRemoteFrameClient* WebFrame::remoteFrameClient() const
{
    if (auto* remoteFrame = dynamicDowncast<RemoteFrame>(m_coreFrame.get()))
        return downcast<WebRemoteFrameClient>(&remoteFrame->client());
    return nullptr;
}

WebFrameLoaderClient* WebFrame::frameLoaderClient() const
{
    if (auto* localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get()))
        return dynamicDowncast<WebLocalFrameLoaderClient>(localFrame->loader().client());
    if (auto* remoteFrame = dynamicDowncast<RemoteFrame>(m_coreFrame.get()))
        return downcast<WebRemoteFrameClient>(&remoteFrame->client());
    return nullptr;
}

WebFrame::~WebFrame()
{
    ASSERT(!m_coreFrame);

    ASSERT_WITH_MESSAGE(WebProcess::singleton().webFrame(m_frameID) != this, "invalidate should have removed this WebFrame before destruction");
}

WebPage* WebFrame::page() const
{
    if (!m_coreFrame)
        return nullptr;

    RefPtr page = m_coreFrame->page();
    return page ? WebPage::fromCorePage(*page) : nullptr;
}

WebFrame* WebFrame::fromCoreFrame(const Frame& frame)
{
    if (auto* localFrame = dynamicDowncast<LocalFrame>(frame)) {
        auto* webLocalFrameLoaderClient = dynamicDowncast<WebLocalFrameLoaderClient>(localFrame->loader().client());
        if (!webLocalFrameLoaderClient)
            return nullptr;
        return &webLocalFrameLoaderClient->webFrame();
    }
    if (auto* remoteFrame = dynamicDowncast<RemoteFrame>(frame)) {
        auto& client = downcast<WebRemoteFrameClient>(remoteFrame->client());
        return &client.webFrame();
    }
    return nullptr;
}

WebCore::LocalFrame* WebFrame::coreLocalFrame() const
{
    return dynamicDowncast<LocalFrame>(m_coreFrame.get());
}

WebCore::RemoteFrame* WebFrame::coreRemoteFrame() const
{
    return dynamicDowncast<RemoteFrame>(m_coreFrame.get());
}

WebCore::Frame* WebFrame::coreFrame() const
{
    return m_coreFrame.get();
}

Awaitable<std::optional<FrameInfoData>> WebFrame::getFrameInfo()
{
    co_return info();
}

FrameInfoData WebFrame::info() const
{
    RefPtr coreFrame = this->coreFrame();
    RefPtr coreLocalFrame = this->coreLocalFrame();
    RefPtr document = coreLocalFrame ? coreLocalFrame->document() : nullptr;
    RefPtr loadingFrame = m_provisionalFrame ? m_provisionalFrame : coreLocalFrame;

    WebFrameMetrics metrics;
    if (RefPtr coreView = coreFrame ? coreFrame->virtualView() : nullptr) {
        IsScrollable isScrollable = hasHorizontalScrollbar() || hasVerticalScrollbar() ? IsScrollable::Yes : IsScrollable::No;
        IntSize contentSize { coreView->contentsWidth(), coreView->contentsHeight() };
        auto visibleContentSize = coreView->visibleContentRectIncludingScrollbars().size();
        auto visibleContentSizeExcludingScrollbars = coreView->visibleContentRect().size();
        metrics = { isScrollable, contentSize, visibleContentSize, visibleContentSizeExcludingScrollbars };
    }

    return {
        coreFrame ? coreFrame->tree().specifiedName().string() : String(),
        frameID(),
        document ? std::optional { document->identifier() } : std::nullopt,
        isFocused(),
        loadingFrame && loadingFrame->loader().errorOccurredInLoading(),
        WTF::move(metrics)
    };
}

std::optional<FrameTreeNodeData> WebFrame::frameTreeData() const
{
    if (!m_coreFrame) {
        ASSERT_NOT_REACHED();
        return std::nullopt;
    }

    Vector<FrameTreeNodeData> children(ReserveCapacityTag { }, m_coreFrame->tree().childCount());
    for (RefPtr child = m_coreFrame->tree().firstChild(); child; child = child->tree().nextSibling()) {
        RefPtr childWebFrame = WebFrame::fromCoreFrame(*child);
        if (!childWebFrame) {
            ASSERT_NOT_REACHED();
            continue;
        }
        auto data = childWebFrame->frameTreeData();
        if (!data) {
            ASSERT_NOT_REACHED();
            continue;
        }
        children.append(WTF::move(*data));
    }

    RefPtr page = m_coreFrame->page();

    return FrameTreeNodeData {
        info(),
        WTF::move(children),
        page ? page->mainFrameURL() : URL(),
        getCurrentProcessID()
    };
}

void WebFrame::invalidate()
{
    ASSERT(!WebProcess::singleton().webFrame(m_frameID) || WebProcess::singleton().webFrame(m_frameID) == this);

    // A download check survives navigation, including the navigation that tears this frame down.
    auto pendingPolicyChecks = std::exchange(m_pendingPolicyChecks, { });
    for (auto& policyCheck : borrow(pendingPolicyChecks).values())
        policyCheck.policyFunction(PolicyAction::Ignore);

    RefPtr page = m_page.get();
    WebProcess::singleton().removeWebFrame(frameID(), page.get());
    m_coreFrame = nullptr;
}

ScopeExit<Function<void()>> WebFrame::makeInvalidator()
{
    return makeScopeExit<Function<void()>>([protectedThis = Ref { *this }] {
        protectedThis->invalidate();
    });
}

PolicyListenerIdentifier WebFrame::setUpPolicyListener(WebCore::FramePolicyFunction&& policyFunction, ForNavigationAction forNavigationAction, PolicyCheckKind kind, Markable<WebCore::ScriptExecutionContextIdentifier> initiatingDocument, SingleThreadWeakPtr<WebCore::DocumentLoader>&& downloadAttributePolicyDocumentLoader)
{
    auto policyListenerID = PolicyListenerIdentifier::generate();
    m_pendingPolicyChecks.add(policyListenerID, PolicyCheck {
        forNavigationAction,
        kind,
        initiatingDocument,
        WTF::move(downloadAttributePolicyDocumentLoader),
        WTF::move(policyFunction)
    });

    return policyListenerID;
}

// Unlike a navigation check, a check that does not navigate this frame is not cancelled by what the frame does
// next, so it can be answered once the frame is no longer in a page - which startDownload() requires - or once
// another document has committed. The document matters because PolicyChecker decides against live frame state:
// for a download, the sandbox allow-downloads flag that LocalFrame::effectiveSandboxFlags() takes from the
// current document; for a new window, whether that document is allowed to open one at all.
bool WebFrame::initiatingDocumentIsStillCurrent(const PolicyCheck& policyCheck) const
{
    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    if (!localFrame || !localFrame->page())
        return false;
    RefPtr document = localFrame->document();
    return document && document->identifier() == policyCheck.initiatingDocument;
}

// A download check outliving the navigation that started it also means its decision can arrive once a newer
// navigation owns the load: FrameLoader::loadWithDocumentLoader() will not continue the load the check was
// made for then, so all that is left of the decision is the download itself. Everything else in it - the
// website policies, the navigation identifier - would be applied to the newer navigation instead.
bool WebFrame::newerNavigationOwnsDownloadAttributePolicyCheckLoad(const PolicyCheck& policyCheck) const
{
    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    return !localFrame || localFrame->loader().policyDocumentLoader() != policyCheck.downloadAttributePolicyDocumentLoader.get();
}

DidCacheOutgoingDocument WebFrame::loadDidCommitInAnotherProcess(WebCore::ProcessIdentifier hostingProcessID, std::optional<WebCore::LayerHostingContextIdentifier> layerHostingContextIdentifier, std::optional<BackForwardItemIdentifiers>&& cacheIdentifiers)
{
    RefPtr localFrame = coreLocalFrame();
    if (!localFrame) {
        ASSERT_NOT_REACHED();
        return DidCacheOutgoingDocument::No;
    }

    RefPtr corePage = localFrame->page();
    if (!corePage) {
        ASSERT_NOT_REACHED();
        return DidCacheOutgoingDocument::No;
    }

    RefPtr parent = localFrame->tree().parent();
    RefPtr ownerElement = localFrame->ownerElement();

    // Subframes in the back/forward cache are detached from their parents.
    if (!parent && !localFrame->isMainFrame()) {
        RELEASE_LOG(SiteIsolation, "WebFrame::loadDidCommitInAnotherProcess: evicting the cached page of detached subframe %" PRIu64, m_frameID.toUInt64());
        auto removedItems = WebCore::BackForwardCache::singleton().removeItemsContainingFrame(*localFrame);
        if (RefPtr page = m_page) {
            for (auto frameItemID : removedItems)
                page->send(Messages::WebPageProxy::DidEvictBackForwardFrameItem(frameItemID));
        }
        return DidCacheOutgoingDocument::No;
    }

    // loadDidCommitInAnotherProcess implies the new frame is cross-origin to the current frame.
    // Cross-origin navigation doesn't trigger view transitions, and does not provide any activation information.
    protect(localFrame->document())->dispatchPageswapEvent(CanTriggerCrossDocumentViewTransition::No, nullptr);

    // Must precede setMainFrame() because CachedPage captures the page's current main frame.
    bool didCache = false;
    if (!parent) {
        if (cacheIdentifiers)
            didCache = BackForwardCache::singleton().addIfCacheable(cacheIdentifiers->mainFrameItemID, *corePage, LoadWillContinueInAnotherProcess::Yes, cacheIdentifiers->itemID);
        if (!didCache) {
            // Tearing down the uncached document detaches this frame from the page, so pages cached
            // earlier in it can no longer be restored.
            BackForwardCache::singleton().removeAllItemsForMainFrame(*localFrame);
        }
    }

    RefPtr ownerRenderer = localFrame->ownerRenderer();

    auto newFrame = [&]() {
        // Don't reuse the dying LocalFrame's sync data — its pre-swap origin would remain visible
        // until the post-commit FrameTreeSyncDataChangedInAnotherProcess IPC arrives. Opaque is
        // an honest placeholder that never spuriously matches the active document.
        Ref frameTreeSyncData = FrameTreeSyncData::create();

        auto invalidator = protect(localFrameLoaderClient())->takeFrameInvalidator();
        auto clientCreator = [protectedThis = Ref { *this }, invalidator = WTF::move(invalidator)] (auto&) mutable {
            return makeUniqueRef<WebRemoteFrameClient>(WTF::move(protectedThis), WTF::move(invalidator));
        };

        if (ownerElement)
            ASSERT(ownerElement->document().frame() == parent.get());

        if (parent)
            return WebCore::RemoteFrame::createSubframe(*corePage, WTF::move(clientCreator), m_frameID, *parent, nullptr, layerHostingContextIdentifier, WTF::move(frameTreeSyncData), WebCore::Frame::AddToFrameTree::No);

        return WebCore::RemoteFrame::createMainFrame(*corePage, WTF::move(clientCreator), m_frameID, nullptr, WTF::move(frameTreeSyncData));
    }();
    newFrame->setHostingProcessIdentifier(hostingProcessID);

    if (corePage->focusController().focusedFrame() == localFrame.get())
        corePage->focusController().setFocusedFrame(newFrame.ptr(), WebCore::BroadcastFocusedFrame::No);

    if (parent) {
        parent->tree().replaceChild(*localFrame, newFrame);
        m_coreFrame = newFrame.get();
    } else {
        localFrame->willBeReplacedByRemoteFrame();
        m_coreFrame = newFrame.get();
        corePage->setMainFrame(newFrame.copyRef());
        if (RefPtr page = m_page.get())
            page->updateRemoteMainFrameViewDelegatedScrolling();
    }

    if (ownerElement) {
        localFrame->disconnectOwnerElement();
        newFrame->setOwnerElement(ownerElement);
    }

    newFrame->takeWindowProxyAndOpenerFrom(*localFrame);

    newFrame->tree().setSpecifiedName(localFrame->tree().specifiedName());
    if (ownerRenderer)
        ownerRenderer->setWidget(newFrame->view());

    if (ownerElement)
        ownerElement->contentFrameCompositingChanged();

    return didCache ? DidCacheOutgoingDocument::Yes : DidCacheOutgoingDocument::No;
}

void WebFrame::createProvisionalFrame(ProvisionalFrameCreationParameters&& parameters)
{
    RefPtr remoteFrame = coreRemoteFrame();
    if (!remoteFrame) {
        ASSERT_NOT_REACHED();
        return;
    }

    RefPtr corePage = remoteFrame->page();
    if (!corePage) {
        ASSERT_NOT_REACHED();
        return;
    }

    RefPtr parent = remoteFrame->tree().parent();
    auto clientCreator = [this, protectedThis = Ref { *this }] (auto& localFrame, auto& frameLoader) mutable {
        return makeUniqueRefWithoutRefCountedCheck<WebLocalFrameLoaderClient>(localFrame, frameLoader, WTF::move(protectedThis), makeInvalidator());
    };
    auto localFrame = parent ? LocalFrame::createProvisionalSubframe(*corePage, WTF::move(clientCreator), m_frameID, parameters.effectiveSandboxFlags, parameters.effectiveReferrerPolicy, parameters.scrollingMode, *parent, Ref { remoteFrame->frameTreeSyncData() }, parameters.pageZoomFactor, parameters.textZoomFactor) : LocalFrame::createMainFrame(*corePage, WTF::move(clientCreator), m_frameID, parameters.effectiveSandboxFlags, parameters.effectiveReferrerPolicy, nullptr, Ref { remoteFrame->frameTreeSyncData() }, parameters.pageZoomFactor, parameters.textZoomFactor);
    ASSERT(!m_provisionalFrame);
    m_provisionalFrame = localFrame.ptr();
    localFrame->setFrameBeingReplaced(remoteFrame.get());
    m_frameIDBeforeProvisionalNavigation = parameters.frameIDBeforeProvisionalNavigation;
    localFrame->init();
    if (!localFrame->isMainFrame())
        protect(localFrame->document())->setURL(URL { aboutBlankURL() });

    // If network/page instrumentation was enabled via WebPageCreationParameters (before
    // this frame existed), create the per-frame proxies for it now. Under Site Isolation
    // a cross-origin child provisional-loads in a brand-new process; registering the
    // PageAgentProxy on this frame's own InstrumentingAgents here guarantees its initial
    // frameNavigated reaches the UIProcess ProxyingPageAgent. See webkit.org/b/308896.
    if (RefPtr page = m_page.get()) {
        RefPtr backend = page->inspector(WebPage::LazyCreationPolicy::UseExistingOnly);
        if (backend)
            backend->ensureInstrumentationForFrame(localFrame.get());
    }

    if (parameters.layerHostingContextIdentifier)
        setLayerHostingContextIdentifier(*parameters.layerHostingContextIdentifier);
    m_hasAppliedInitialRemoteFrameRect = false;
    if (parameters.initialRect)
        updateLocalFrameRect(localFrame, *parameters.initialRect, consumeIsInitialFrameRect());

    if (parameters.commitTiming == CommitTiming::Immediately)
        commitProvisionalFrame();
}

void WebFrame::useCachedMainFrameAsProvisionalFrame(BackForwardFrameItemIdentifier mainFrameItemID)
{
    RefPtr remoteFrame = coreRemoteFrame();
    if (!m_provisionalFrame || !remoteFrame || !remoteFrame->isMainFrame())
        return;

    RefPtr corePage = remoteFrame->page();
    if (!corePage || !corePage->settings().siteIsolationInPlaceBackForwardCacheEnabled())
        return;

    RefPtr cachedMainFrame = BackForwardCache::singleton().replacedMainFrame(mainFrameItemID, *corePage);
    if (!cachedMainFrame || cachedMainFrame->frameID() != m_frameID)
        return;

    auto frameIDBeforeProvisionalNavigation = m_frameIDBeforeProvisionalNavigation;
    destroyProvisionalFrame();
    m_frameIDBeforeProvisionalNavigation = frameIDBeforeProvisionalNavigation;

    m_provisionalFrame = cachedMainFrame.copyRef();
    cachedMainFrame->setFrameBeingReplaced(remoteFrame.get());
    downcast<WebLocalFrameLoaderClient>(cachedMainFrame->loader().client()).setFrameInvalidator(makeInvalidator());

    if (RefPtr page = m_page) {
        if (RefPtr backend = page->inspector(WebPage::LazyCreationPolicy::UseExistingOnly))
            backend->ensureInstrumentationForFrame(*cachedMainFrame);
    }
}

void WebFrame::destroyProvisionalFrame()
{
    if (RefPtr frame = std::exchange(m_provisionalFrame, nullptr)) {
        if (auto* client = dynamicDowncast<WebLocalFrameLoaderClient>(frame->loader().client()))
            client->takeFrameInvalidator().release();
        m_frameIDBeforeProvisionalNavigation = std::nullopt;

        if (frame->existsOnlyForCachedPages()) {
            // The frame is detached from the page with the last of its cached pages.
            frame->setFrameBeingReplaced(nullptr);
            BackForwardCache::singleton().removeAllItemsForMainFrame(*frame);
            return;
        }

        frame->loader().detachFromParent();
        frame->setView(nullptr);
    }
}

// The navigation's response moved to another process. Unlike loadDidCommitInAnotherProcess(), this runs before it commits
// there, so the frame keeps its document and only drops the provisional load, without reporting it as failed.
void WebFrame::stopLoadingDueToProcessSwap(WebCore::NavigationIdentifier navigationID)
{
    cancelProvisionalLoadDueToProcessSwap(navigationID);
}

bool WebFrame::cancelProvisionalLoadDueToProcessSwap(WebCore::NavigationIdentifier navigationID)
{
    RefPtr localFrame = coreLocalFrame() ? coreLocalFrame() : m_provisionalFrame.get();
    RefPtr documentLoader = localFrame ? localFrame->loader().provisionalDocumentLoader() : nullptr;
    if (!documentLoader || documentLoader->navigationID() != navigationID)
        return false;
    documentLoader->cancelMainResourceLoad({ }, LoadWillContinueInAnotherProcess::Yes);
    return true;
}

void WebFrame::stopAllLoadersFromParentFrame(WebCore::ClearProvisionalItem clearProvisionalItem)
{
    if (clearProvisionalItem == WebCore::ClearProvisionalItem::Yes)
        destroyProvisionalFrame();
    if (RefPtr localFrame = coreLocalFrame())
        localFrame->loader().stopAllLoaders(clearProvisionalItem);
}

void WebFrame::disposeOfForwardNavigationEntriesInParents(WebCore::FrameIdentifier navigatedFrameID, WebCore::BackForwardItemIdentifier itemID)
{
    if (RefPtr localFrame = coreLocalFrame())
        localFrame->disposeOfForwardNavigationEntriesInParents(navigatedFrameID, itemID);
}

void WebFrame::updateSandboxFlags(SandboxFlags sandboxFlags)
{
    if (RefPtr localFrame = coreLocalFrame())
        localFrame->updateSandboxFlags(sandboxFlags, Frame::NotifyUIProcess::No);
    if (RefPtr provisionalFrame = m_provisionalFrame)
        provisionalFrame->updateSandboxFlags(sandboxFlags, Frame::NotifyUIProcess::No);
}

static bool shouldClearWindowNameOnReplacement(const WebCore::RemoteFrame& remoteFrame, const WebCore::LocalFrame& localFrame)
{
    if (!remoteFrame.isMainFrame() || remoteFrame.opener())
        return false;

    RefPtr document = localFrame.document();
    return !document || !protect(document->securityOrigin())->isSameOriginAs(protect(remoteFrame.frameDocumentSecurityOriginOrOpaque()));
}

NODELETE static void setBackForwardItemIdentifier(HistoryItem& item, BackForwardItemIdentifier itemID)
{
    item.setItemID(itemID);
    for (auto& child : item.children())
        setBackForwardItemIdentifier(child, itemID);
}

void WebFrame::didAddHistoryItemToBackForwardItem(BackForwardFrameItemIdentifier frameItemID, BackForwardItemIdentifier itemID)
{
    RefPtr localFrame = coreLocalFrame();
    if (!localFrame)
        return;

    RefPtr currentItem = localFrame->loader().history().currentItem();
    if (!currentItem || currentItem->frameItemID() != frameItemID)
        return;

    // The UI process looks up the items by the identifier of the back/forward item they belong to, so updates have to
    // carry it.
    setBackForwardItemIdentifier(*currentItem, itemID);
}

// Frames in this process refer to the main frame without keeping it alive, so they must not outlive it.
static void detachDescendantsOfReplacedMainFrame(RemoteFrame& mainFrame)
{
    Vector<Ref<WebFrame>> descendants;
    for (RefPtr descendant = mainFrame.tree().firstChild(); descendant; descendant = descendant->tree().traverseNext(&mainFrame)) {
        if (RefPtr webFrame = WebFrame::fromCoreFrame(*descendant))
            descendants.append(webFrame.releaseNonNull());
    }
    for (Ref descendant : descendants)
        descendant->destroyProvisionalFrame();

    mainFrame.detachLocalDescendants();
}

void WebFrame::commitProvisionalFrame()
{
    RefPtr localFrame = std::exchange(m_provisionalFrame, nullptr);
    if (!localFrame)
        return;

    localFrame->setFrameBeingReplaced(nullptr);

    RefPtr remoteFrame = coreRemoteFrame();
    if (!remoteFrame) {
        ASSERT_NOT_REACHED();
        return;
    }

    RefPtr corePage = remoteFrame->page();
    if (!corePage) {
        ASSERT_NOT_REACHED();
        return;
    }

    if (remoteFrame->isMainFrame())
        detachDescendantsOfReplacedMainFrame(*remoteFrame);

    bool restoresCachedMainFrame = localFrame->existsOnlyForCachedPages();
    if (restoresCachedMainFrame)
        localFrame->willReplaceRemoteFrame();

    if (RefPtr frame = WebProcess::singleton().webFrame(std::exchange(m_frameIDBeforeProvisionalNavigation, { }))) {
        if (RefPtr coreFrame = frame->coreFrame())
            remoteFrame->takeWindowProxyAndOpenerFrom(*coreFrame);
    }

    RefPtr parent = remoteFrame->tree().parent();
    RefPtr ownerElement = remoteFrame->ownerElement();
    RefPtr ownerRenderer = remoteFrame->ownerRenderer();

    if (parent)
        parent->tree().replaceChild(*remoteFrame, *localFrame);
    remoteFrame->disconnectOwnerElement();
    downcast<WebRemoteFrameClient>(remoteFrame->client()).takeFrameInvalidator().release();

    m_coreFrame = localFrame.get();
    remoteFrame->setView(nullptr);
    localFrame->tree().setSpecifiedName(shouldClearWindowNameOnReplacement(*remoteFrame, *localFrame) ? nullAtom() : remoteFrame->tree().specifiedName());

    if (ownerRenderer)
        ownerRenderer->setWidget(localFrame->view());

    localFrame->setOwnerElement(ownerElement.get());
    // Reading the owner zoom needs the parent and owner element set above.
    localFrame->frameOwnerZoomDidChange();
    if (remoteFrame->isMainFrame())
        corePage->setMainFrame(*localFrame);
    localFrame->takeWindowProxyAndOpenerFrom(*remoteFrame);
    // A cached document becomes current when FrameLoader restores it.
    if (RefPtr document = localFrame->document(); document && !restoresCachedMainFrame)
        document->didBecomeCurrentDocumentInFrame();

    if (corePage->focusController().focusedFrame() == remoteFrame.get())
        corePage->focusController().setFocusedFrame(localFrame.get(), WebCore::BroadcastFocusedFrame::No);

    if (ownerElement)
        ownerElement->contentFrameCompositingChanged();
}

void WebFrame::removeFromTree()
{
    RefPtr coreFrame = m_coreFrame.get();
    if (!coreFrame) {
        ASSERT_NOT_REACHED();
        return;
    }

    RefPtr webPage = m_page.get();
    if (!webPage) {
        ASSERT_NOT_REACHED();
        return;
    }

    RefPtr corePage = webPage->corePage();
    if (!corePage) {
        ASSERT_NOT_REACHED();
        return;
    }

    if (RefPtr client = localFrameLoaderClient())
        client->removeStorageAccess();

    if (RefPtr localFrame = dynamicDowncast<LocalFrame>(*coreFrame)) {
        Ref loader = localFrame->loader();
        loader->closeURL();
        loader->stopAllLoaders(ClearProvisionalItem::Yes, StopLoadingPolicy::AlwaysStopLoading);

        // Instrumentation is added in createSubframe()/createProvisionalFrame() and normally removed in
        // detachedFromParent2(). This removal path (a remote ancestor removing the frame ->
        // frameWasRemovedInAnotherProcess -> removeFromTree) skips detachedFromParent2(), so tear the
        // instrumentation (incl. the paint-rect overlay) down here too; removeInstrumentationForFrame() is
        // idempotent, so the two removal paths never double-free. For a remote frame, the only local frame
        // with instrumentation is the provisional one, which destroyProvisionalFrame() below detaches.
        if (RefPtr backend = webPage->inspector(WebPage::LazyCreationPolicy::UseExistingOnly))
            backend->removeInstrumentationForFrame(*localFrame);
    }

    if (is<RemoteFrame>(*coreFrame))
        coreFrame->disconnectOwnerElement();

    destroyProvisionalFrame();

    if (RefPtr parent = coreFrame->tree().parent())
        parent->tree().removeChild(*coreFrame);
    coreFrame->disconnectView();
}

void WebFrame::didFinishLoadInAnotherProcess()
{
    if (RefPtr coreFrame = m_coreFrame.get())
        coreFrame->didFinishLoadInAnotherProcess();
}

void WebFrame::invalidatePolicyListeners()
{
    Ref protectedThis { *this };

    // "Download the hyperlink" runs in parallel with the navigable, so a later navigation must not cancel a
    // download: https://html.spec.whatwg.org/multipage/links.html#downloading-hyperlinks
    m_policyDownloadID = { };

    HashMap<PolicyListenerIdentifier, PolicyCheck> policyChecksToCancel;
    for (auto& [listenerID, policyCheck] : std::exchange(m_pendingPolicyChecks, { })) {
        if (policyCheck.kind != PolicyCheckKind::Navigation && initiatingDocumentIsStillCurrent(policyCheck))
            m_pendingPolicyChecks.add(listenerID, WTF::move(policyCheck));
        else
            policyChecksToCancel.add(listenerID, WTF::move(policyCheck));
    }

    // Survivors go back before this point because cancelling can start a load, adding new checks.
    for (auto& policyCheck : borrow(policyChecksToCancel).values())
        policyCheck.policyFunction(PolicyAction::Ignore);
}

bool WebFrame::dispatchPendingNavigateEventAfterNavigationPolicy(WebCore::PendingNavigateEventIdentifier identifier)
{
    RefPtr coreFrame = coreLocalFrame();
    if (!coreFrame)
        return true;

    return coreFrame->loader().dispatchPendingNavigateEventAfterNavigationPolicy(identifier);
}

void WebFrame::didReceivePolicyDecision(PolicyListenerIdentifier listenerID, PolicyDecision&& policyDecision)
{
    if (RefPtr page = m_page.get()) {
#if ENABLE(APP_BOUND_DOMAINS)
        page->setIsNavigatingToAppBoundDomain(policyDecision.isNavigatingToAppBoundDomain, Ref { *this });
#endif
        if (auto& message = policyDecision.consoleMessage)
            page->addConsoleMessage(m_frameID, message->messageSource, message->messageLevel, message->message);
    }

    if (!m_coreFrame) {
        // Answer rather than drop the check: FramePolicyFunction is a CompletionHandler.
        if (auto policyCheck = m_pendingPolicyChecks.take(listenerID); policyCheck.policyFunction)
            policyCheck.policyFunction(PolicyAction::Ignore);
        return;
    }
    setIsSafeBrowsingCheckOngoing(policyDecision.isSafeBrowsingCheckOngoing);

    auto policyCheck = m_pendingPolicyChecks.take(listenerID);
    if (!policyCheck.policyFunction)
        return;

    FramePolicyFunction function = WTF::move(policyCheck.policyFunction);
    bool forNavigationAction = policyCheck.forNavigationAction == ForNavigationAction::Yes;

    if (policyCheck.kind != PolicyCheckKind::Navigation && !initiatingDocumentIsStillCurrent(policyCheck))
        return function(PolicyAction::Ignore);

    // Nothing below is the download's to apply once a newer navigation owns the load this check was made for.
    // The website policies are the clearest of these: they would disable content JavaScript in a document the
    // client allowed it for. Only a download is still meaningful, so answer anything else Ignore, which
    // FrameLoader::loadWithDocumentLoader() drops rather than continue with, since it no longer owns the
    // policy document loader.
    bool newerNavigationOwnsTheLoad = policyCheck.kind == PolicyCheckKind::DownloadAttribute && newerNavigationOwnsDownloadAttributePolicyCheckLoad(policyCheck);
    if (newerNavigationOwnsTheLoad && policyDecision.policyAction != PolicyAction::Download)
        return function(PolicyAction::Ignore);

    if (forNavigationAction && !newerNavigationOwnsTheLoad && localFrameLoaderClient() && policyDecision.websitePoliciesData) {
        ASSERT(page());
        if (page())
            page()->setAllowsContentJavaScriptFromMostRecentNavigation(policyDecision.websitePoliciesData->allowsContentJavaScript);
        protect(localFrameLoaderClient())->applyWebsitePolicies(WTF::move(*policyDecision.websitePoliciesData));
    }

    m_policyDownloadID = policyDecision.downloadID;
    // Only a download skips this: a download attribute link the client answered Use for is a navigation like
    // any other, and m_policyDocumentLoader is its own. A new window skips it too, since its navigation state
    // belongs to the window being opened rather than to this frame.
    if (policyDecision.policyAction != PolicyAction::Download && policyCheck.kind != PolicyCheckKind::NewWindow) {
        if (RefPtr localFrame = m_provisionalFrame ? m_provisionalFrame.get() : coreLocalFrame()) {
            auto& loader = localFrame->loader();
            if (RefPtr policyDocumentLoader = loader.policyDocumentLoader()) {
                if (policyDecision.navigationID)
                    policyDocumentLoader->setNavigationID(*policyDecision.navigationID);
                policyDocumentLoader->setAgentClusterAssignment(policyDecision.agentClusterAssignment);
                if (forNavigationAction)
                    policyDocumentLoader->setUnpartitionedStorageSite(WTF::move(policyDecision.unpartitionedStorageSite));
            } else if (RefPtr provisionalDocumentLoader = loader.provisionalDocumentLoader(); provisionalDocumentLoader && (!forNavigationAction || (policyDecision.navigationID && policyDecision.navigationID == provisionalDocumentLoader->navigationID()))) {
                // A navigation action decision without a policy document loader, such as for a fragment navigation, belongs to another navigation than the provisional one, unless it is for a redirect.
                provisionalDocumentLoader->setAgentClusterAssignment(policyDecision.agentClusterAssignment);
                if (forNavigationAction)
                    provisionalDocumentLoader->setUnpartitionedStorageSite(WTF::move(policyDecision.unpartitionedStorageSite));
            } else if (forNavigationAction && policyDecision.policyAction == PolicyAction::Use && loader.isWaitingForDelegatedBackForwardLoad())
                loader.setDelegatedBackForwardLoadDecision({ policyDecision.navigationID, policyDecision.agentClusterAssignment, WTF::move(policyDecision.unpartitionedStorageSite) });
        }
    }

    if (policyDecision.backForwardFrameState) {
        RELEASE_LOG(Loading, "didReceivePolicyDecision: Received FrameState for child frame, URL=%" SENSITIVE_LOG_STRING, policyDecision.backForwardFrameState->urlString);
        setHistoryItemForBackForwardNavigation(protect(*policyDecision.backForwardFrameState));
    }

    if (policyDecision.policyAction == PolicyAction::Use && policyDecision.sandboxExtensionHandle) {
        if (RefPtr page = this->page()) {
            Ref mainWebFrame = page->mainWebFrame();
            page->sandboxExtensionTracker().beginLoad(WTF::move(*(policyDecision.sandboxExtensionHandle)));
        }
    }

    function(policyDecision.policyAction);
}

void WebFrame::setHistoryItemForBackForwardNavigation(const FrameState& frameState)
{
    RefPtr page = m_page.get();
    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    if (!localFrame || !page)
        return;

    // Build HistoryItem from FrameState
    Ref historyItemClient = page->historyItemClient();
    auto ignoreHistoryItemChangesForScope = historyItemClient->ignoreChangesForScope();
    ASSERT(!page->corePage()->settings().useUIProcessForBackForwardItemLoading() || frameState.children.isEmpty());
    Ref historyItem = toHistoryItem(historyItemClient, protect(frameState));

    Ref frameLoader = localFrame->loader();
    frameLoader->setRequestedHistoryItem(historyItem);
}

void WebFrame::startDownload(const WebCore::ResourceRequest& request, const String& suggestedName, FromDownloadAttribute fromDownloadAttribute)
{
    if (!m_policyDownloadID) {
        ASSERT_NOT_REACHED();
        return;
    }
    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    auto topOrigin = localFrame && localFrame->document() ? std::optional { protect(localFrame->document())->topOrigin().data() } : std::nullopt;
    auto policyDownloadID = *std::exchange(m_policyDownloadID, std::nullopt);

    std::optional<NavigatingToAppBoundDomain> isAppBound = NavigatingToAppBoundDomain::No;
    isAppBound = m_isNavigatingToAppBoundDomain;
    if (localFrame) {
        OptionSet<WebCore::AdvancedPrivacyProtections> advancedPrivacyProtections;
        if (RefPtr documentLoader = localFrame->loader().documentLoader())
            advancedPrivacyProtections = documentLoader->advancedPrivacyProtections();
        protect(WebProcess::singleton().ensureNetworkProcessConnection().connection())->send(Messages::NetworkConnectionToWebProcess::StartDownload(policyDownloadID, request, topOrigin, isAppBound, advancedPrivacyProtections, suggestedName, fromDownloadAttribute, localFrame->frameID(), localFrame->pageID()), 0);
    }
}

void WebFrame::convertMainResourceLoadToDownload(DocumentLoader* documentLoader, const ResourceRequest& request, const ResourceResponse& response)
{
    if (!m_policyDownloadID) {
        ASSERT_NOT_REACHED();
        return;
    }
    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    if (!localFrame)
        localFrame = m_provisionalFrame.get();
    auto topOrigin = localFrame && localFrame->document() ? std::optional { protect(localFrame->document())->topOrigin().data() } : std::nullopt;
    auto policyDownloadID = *std::exchange(m_policyDownloadID, std::nullopt);

    RefPtr mainResourceLoader = documentLoader->mainResourceLoader();

    auto& webProcess = WebProcess::singleton();
    // Use std::nullopt to indicate that the resource load can't be converted and a new download must be started.
    // This can happen if there is no loader because the main resource is in the WebCore memory cache,
    // or because the conversion was attempted when not calling SubresourceLoader::didReceiveResponse().
    std::optional<WebCore::ResourceLoaderIdentifier> mainResourceLoadIdentifier;
    if (mainResourceLoader && response.source() != WebCore::ResourceResponse::Source::MemoryCache && response.source() != WebCore::ResourceResponse::Source::MemoryCacheAfterValidation)
        mainResourceLoadIdentifier = mainResourceLoader->identifier();

    std::optional<NavigatingToAppBoundDomain> isAppBound = NavigatingToAppBoundDomain::No;
    isAppBound = m_isNavigatingToAppBoundDomain;
    protect(webProcess.ensureNetworkProcessConnection().connection())->send(Messages::NetworkConnectionToWebProcess::ConvertMainResourceLoadToDownload(mainResourceLoadIdentifier, policyDownloadID, request, topOrigin, response, isAppBound), 0);
}

void WebFrame::addConsoleMessage(MessageSource messageSource, MessageLevel messageLevel, const String& message, uint64_t requestID)
{
    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    if (!localFrame)
        localFrame = m_provisionalFrame.get();

    if (!localFrame)
        return;

    if (RefPtr document = localFrame->document())
        document->addConsoleMessage(messageSource, messageLevel, message, requestID);
}

String WebFrame::source() const
{
    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    if (!localFrame)
        return String();
    RefPtr document = localFrame->document();
    if (!document)
        return String();
    RefPtr decoder = document->decoder();
    if (!decoder)
        return String();
    RefPtr documentLoader = localFrame->loader().activeDocumentLoader();
    if (!documentLoader)
        return String();
    RefPtr<FragmentedSharedBuffer> mainResourceData = documentLoader->mainResourceData();
    if (!mainResourceData)
        return String();
    return decoder->encoding().decode(mainResourceData->makeContiguous()->span());
}

String WebFrame::contentsAsString() const 
{
    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    if (!localFrame)
        return String();

    if (isFrameSet()) {
        StringBuilder builder;
        for (RefPtr child = m_coreFrame->tree().firstChild(); child; child = child->tree().nextSibling()) {
            if (!builder.isEmpty())
                builder.append(' ');

            RefPtr webFrame = WebFrame::fromCoreFrame(*child);
            ASSERT(webFrame);
            if (!webFrame)
                continue;

            builder.append(webFrame->contentsAsString());
        }
        // FIXME: It may make sense to use toStringPreserveCapacity() here.
        return builder.toString();
    }

    RefPtr document = localFrame->document();
    if (!document)
        return String();

    RefPtr documentElement = document->documentElement();
    if (!documentElement)
        return String();

    return plainText(makeRangeSelectingNodeContents(*documentElement));
}

String WebFrame::selectionAsString() const 
{
    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    if (!localFrame)
        return String();

    return localFrame->displayStringModifiedByEncoding(protect(localFrame->editor())->selectedText());
}

IntSize WebFrame::size() const
{
    RefPtr localFrame = coreFrame();
    if (!localFrame)
        return IntSize();

    RefPtr frameView = localFrame->virtualView();
    if (!frameView)
        return IntSize();

    return frameView->contentsSize();
}

bool WebFrame::isFrameSet() const
{
    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    if (!localFrame)
        return false;

    RefPtr document = localFrame->document();
    if (!document)
        return false;
    return document->isFrameSet();
}

bool WebFrame::isMainFrame() const
{
    auto* coreFrame = m_coreFrame.get();
    return coreFrame && coreFrame->isMainFrame();
}

bool WebFrame::isRootFrame() const
{
    RefPtr coreFrame = m_coreFrame.get();
    return coreFrame && coreFrame->isRootFrame();
}

String WebFrame::name() const
{
    RefPtr coreFrame = m_coreFrame.get();
    if (!coreFrame)
        return String();

    return coreFrame->tree().uniqueName();
}

URL WebFrame::url() const
{
    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    if (!localFrame)
        return { };

    RefPtr documentLoader = localFrame->loader().documentLoader();
    if (!documentLoader)
        return { };

    return documentLoader->url();
}

CertificateInfo WebFrame::certificateInfo() const
{
    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    if (!localFrame)
        return { };

    RefPtr documentLoader = localFrame->loader().documentLoader();
    if (!documentLoader)
        return { };

    return valueOrCompute(documentLoader->response().certificateInfo(), [] { return CertificateInfo(); });
}

String WebFrame::innerText() const
{
    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    if (!localFrame)
        return String();

    if (!localFrame->document()->documentElement())
        return String();

    return protect(protect(localFrame->document())->documentElement())->innerText();
}

RefPtr<WebFrame> WebFrame::parentFrame() const
{
    auto* frame = m_coreFrame.get();
    if (!frame)
        return nullptr;

    auto* parentFrame = frame->tree().parent();
    if (!parentFrame)
        return nullptr;

    return WebFrame::fromCoreFrame(*parentFrame);
}

Ref<API::Array> WebFrame::childFrames()
{
    if (!m_coreFrame)
        return API::Array::create();

    size_t size = m_coreFrame->tree().childCount();
    if (!size)
        return API::Array::create();

    Vector<RefPtr<API::Object>> vector(ReserveCapacityTag { }, size);

    for (RefPtr child = m_coreFrame->tree().firstChild(); child; child = child->tree().nextSibling()) {
        RefPtr webFrame = WebFrame::fromCoreFrame(*child);
        ASSERT(webFrame);
        if (!webFrame)
            continue;
        vector.append(webFrame);
    }

    return API::Array::create(WTF::move(vector));
}

String WebFrame::layerTreeAsText() const
{
    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    if (!localFrame)
        return emptyString();

    return protect(protect(localFrame->contentRenderer())->compositor())->layerTreeAsText();
}

unsigned WebFrame::pendingUnloadCount() const
{
    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    if (!localFrame)
        return 0;

    return protect(protect(localFrame->document())->window())->pendingUnloadEventListeners();
}

bool WebFrame::allowsFollowingLink(const URL& url) const
{
    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    if (!localFrame)
        return true;

    return protect(protect(localFrame->document())->securityOrigin())->canDisplay(url, WebCore::OriginAccessPatternsForWebProcess::singleton());
}

JSGlobalContextRef WebFrame::jsContext()
{
    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    if (!localFrame)
        return nullptr;

    return toGlobalRef(protect(localFrame->script())->globalObject(mainThreadNormalWorldSingleton()));
}

JSGlobalContextRef WebFrame::jsContextForWorld(DOMWrapperWorld& world)
{
    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    if (!localFrame)
        return nullptr;

    return toGlobalRef(protect(localFrame->script())->globalObject(world));
}

JSGlobalContextRef WebFrame::jsContextForWorld(InjectedBundleScriptWorld* world)
{
    return jsContextForWorld(protect(world->coreWorld()));
}

JSGlobalContextRef WebFrame::jsContextForServiceWorkerWorld(DOMWrapperWorld& world)
{
    if (!m_coreFrame || !m_coreFrame->page())
        return nullptr;

    return toGlobalRef(protect(m_coreFrame->page())->serviceWorkerGlobalObject(world));
}

JSGlobalContextRef WebFrame::jsContextForServiceWorkerWorld(InjectedBundleScriptWorld* world)
{
    return jsContextForServiceWorkerWorld(protect(world->coreWorld()));
}

void WebFrame::setAccessibleName(const AtomString& accessibleName)
{
    if (!AXObjectCache::accessibilityEnabled())
        return;

    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    if (!localFrame)
        return;

    RefPtr document = localFrame->document();
    if (!document)
        return;

    RefPtr rootObject = protect(document->axObjectCache())->rootObjectForFrame(*localFrame);
    if (!rootObject)
        return;

    rootObject->setAccessibleName(accessibleName);
}

IntRect WebFrame::contentBounds() const
{
    RefPtr localCoreFrame = coreFrame();
    if (!localCoreFrame)
        return IntRect();
    
    RefPtr view = localCoreFrame->virtualView();
    if (!view)
        return IntRect();
    
    return IntRect(0, 0, view->contentsWidth(), view->contentsHeight());
}

IntRect WebFrame::visibleContentBounds() const
{
    RefPtr coreFrame = m_coreFrame.get();
    if (!coreFrame)
        return IntRect();

    RefPtr view = coreFrame->virtualView();
    if (!view)
        return IntRect();
    
    IntRect contentRect = view->visibleContentRectIncludingScrollbars();
    return IntRect(0, 0, contentRect.width(), contentRect.height());
}

IntRect WebFrame::visibleContentBoundsExcludingScrollbars() const
{
    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    if (!localFrame)
        return IntRect();
    
    RefPtr view = localFrame->view();
    if (!view)
        return IntRect();
    
    IntRect contentRect = view->visibleContentRect();
    return IntRect(0, 0, contentRect.width(), contentRect.height());
}

IntSize WebFrame::scrollOffset() const
{
    RefPtr localCoreFrame = coreFrame();
    if (!localCoreFrame)
        return IntSize();
    
    RefPtr view = localCoreFrame->virtualView();
    if (!view)
        return IntSize();

    return toIntSize(view->scrollPosition());
}

bool WebFrame::hasHorizontalScrollbar() const
{
    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    if (!localFrame)
        return false;

    RefPtr view = localFrame->view();
    if (!view)
        return false;

    return view->horizontalScrollbar();
}

bool WebFrame::hasVerticalScrollbar() const
{
    RefPtr localCoreFrame = coreFrame();
    if (!localCoreFrame)
        return false;

    RefPtr view = localCoreFrame->virtualView();
    if (!view)
        return false;

    return view->verticalScrollbar();
}

RefPtr<InjectedBundleHitTestResult> WebFrame::hitTest(const IntPoint point, OptionSet<HitTestRequest::Type> types) const
{
    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    if (!localFrame)
        return nullptr;

    return InjectedBundleHitTestResult::create(localFrame->eventHandler().hitTestResultAtPoint(point, types));
}

bool WebFrame::getDocumentBackgroundColor(double* red, double* green, double* blue, double* alpha)
{
    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    if (!localFrame)
        return false;

    RefPtr view = localFrame->view();
    if (!view)
        return false;

    Color bgColor = view->documentBackgroundColor();
    if (!bgColor.isValid())
        return false;

    auto [r, g, b, a] = bgColor.toColorTypeLossy<SRGBA<float>>().resolved();
    *red = r;
    *green = g;
    *blue = b;
    *alpha = a;
    return true;
}

bool WebFrame::containsAnyFormElements() const
{
    auto* localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    if (!localFrame)
        return false;

    auto* document = localFrame->document();
    return document && childrenOfType<HTMLFormElement>(*document).first();
}

bool WebFrame::containsAnyFormControls() const
{
    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    if (!localFrame)
        return false;

    RefPtr document = localFrame->document();
    if (!document)
        return false;

    for (Ref child : childrenOfType<Element>(*document)) {
        if (is<HTMLTextFormControlElement>(child) || is<HTMLSelectElement>(child))
            return true;
    }
    return false;
}

void WebFrame::stopLoading()
{
    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    if (!localFrame)
        return;

    localFrame->loader().stopForUserCancel();
}

RefPtr<WebFrame> WebFrame::frameForContext(JSContextRef context)
{
    RefPtr coreFrame = LocalFrame::fromJSContext(context);
    return coreFrame ? WebFrame::fromCoreFrame(*coreFrame) : nullptr;
}

RefPtr<WebFrame> WebFrame::contentFrameForWindowOrFrameElement(JSContextRef context, JSValueRef value)
{
    RefPtr coreFrame = LocalFrame::contentFrameFromWindowOrFrameElement(context, value);
    return coreFrame ? WebFrame::fromCoreFrame(*coreFrame) : nullptr;
}

bool WebFrame::isWindowOrFrameElement(JSContextRef context, JSValueRef value)
{
    return LocalFrame::isWindowOrFrameElement(context, value);
}

JSValueRef WebFrame::jsWrapperForWorld(InjectedBundleCSSStyleDeclarationHandle* cssStyleDeclarationHandle, InjectedBundleScriptWorld* world)
{
    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    if (!localFrame)
        return nullptr;

    auto* globalObject = protect(localFrame->script())->globalObject(protect(world->coreWorld()));
    if (!globalObject)
        return nullptr;

    JSC::JSLockHolder lock(globalObject);
    return toRef(globalObject, toJS(globalObject, globalObject, cssStyleDeclarationHandle->coreCSSStyleDeclaration()));
}

JSValueRef WebFrame::jsWrapperForWorld(InjectedBundleNodeHandle* nodeHandle, InjectedBundleScriptWorld* world)
{
    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    if (!localFrame)
        return nullptr;

    auto* globalObject = protect(localFrame->script())->globalObject(protect(world->coreWorld()));
    if (!globalObject)
        return nullptr;

    JSC::JSLockHolder lock(globalObject);
    RefPtr coreNode = nodeHandle->coreNode();
    return toRef(globalObject, coreNode ? toJS(globalObject, globalObject, coreNode.releaseNonNull()) : JSC::jsNull());
}

JSValueRef WebFrame::jsWrapperForWorld(InjectedBundleRangeHandle* rangeHandle, InjectedBundleScriptWorld* world)
{
    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    if (!localFrame)
        return nullptr;

    auto* globalObject = protect(localFrame->script())->globalObject(protect(world->coreWorld()));
    if (!globalObject)
        return nullptr;

    JSC::JSLockHolder lock(globalObject);
    return toRef(globalObject, toJS(globalObject, globalObject, Ref { rangeHandle->coreRange() }.get()));
}

String WebFrame::counterValue(JSObjectRef element)
{
    if (!toJS(element)->inherits<JSElement>())
        return String();

    Ref coreElement = downcast<JSElement>(toJS(element))->wrapped();
    return counterValueForElement(coreElement.ptr());
}

String WebFrame::provisionalURL() const
{
    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    if (!localFrame)
        return String();

    RefPtr provisionalDocumentLoader = localFrame->loader().provisionalDocumentLoader();
    if (!provisionalDocumentLoader)
        return String();

    return provisionalDocumentLoader->url().string();
}

String WebFrame::suggestedFilenameForResourceWithURL(const URL& url, ResourceType resourceType) const
{
    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    if (!localFrame)
        return String();

    RefPtr loader = localFrame->loader().documentLoader();
    if (!loader)
        return String();

    if (loader->url() == url) {
        const auto& mimeType = loader->response().mimeType();
        if (resourceType != ResourceType::Image || mimeType.startsWithIgnoringASCIICase("image/"_s))
            return loader->response().suggestedFilename();
    }

    RefPtr<ArchiveResource> resource = loader->subresource(url);
    if (resource)
        return resource->response().suggestedFilename();

    return String();
}

String WebFrame::mimeTypeForResourceWithURL(const URL& url, ResourceType resourceType) const
{
    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    if (!localFrame)
        return String();

    RefPtr loader = localFrame->loader().documentLoader();
    if (!loader)
        return String();

    if (loader->url() == url) {
        const auto& mimeType = loader->response().mimeType();
        if (resourceType != ResourceType::Image || mimeType.startsWithIgnoringASCIICase("image/"_s))
            return mimeType;
    }

    RefPtr<ArchiveResource> resource = loader->subresource(url);
    if (resource)
        return resource->mimeType();

    return String();
}

#if PLATFORM(IOS_FAMILY)
// The process of a cross-site iframe learns about viewport size changes only through the rect of its root frame,
// so match WebPage::scheduleTextAutosizingResetAfterLayout() for the local frames rooted at that frame.
static void scheduleTextAutosizingResetAfterLayout(LocalFrame& rootFrame)
{
    if (rootFrame.isMainFrame() || !rootFrame.isRootFrame())
        return;

    Ref settings = rootFrame.settings();
    if (!settings->textAutosizingEnabled() || settings->textAutosizingUsesIdempotentMode())
        return;

    for (RefPtr<Frame> frame = &rootFrame; frame; frame = frame->tree().traverseNext(&rootFrame)) {
        RefPtr localFrame = dynamicDowncast<LocalFrame>(*frame);
        if (!localFrame || &localFrame->rootFrame() != &rootFrame)
            continue;
        RefPtr document = localFrame->document();
        if (!document)
            continue;
        if (CheckedPtr renderView = document->renderView())
            renderView->setTextAutosizingState(RenderView::TextAutosizingState::ResetScheduled);
    }
}
#endif

void WebFrame::updateFrameRectFromRemote(WebCore::IntRect newRect)
{
    ASSERT(m_page->corePage()->settings().siteIsolationEnabled());
    if (RefPtr localFrame = coreLocalFrame())
        updateLocalFrameRect(*localFrame, newRect, consumeIsInitialFrameRect());
    else {
        RefPtr remoteFrame = coreRemoteFrame();
        RefPtr remoteFrameView = remoteFrame->view();

        if (remoteFrameView->frameRect() != newRect)
            remoteFrameView->setFrameRectWithoutSync(newRect);
    }
}

void WebFrame::updateLocalFrameRect(WebCore::LocalFrame& localFrame, WebCore::IntRect newRect, IsInitialFrameRect isInitialFrameRect)
{
    RefPtr frameView = localFrame.view();
    if (!frameView)
        return;

    auto oldRect = frameView->frameRect();
    auto rectChanged = oldRect != newRect;

    if (rectChanged) {
        if (isInitialFrameRect == IsInitialFrameRect::Yes) {
            RefPtr document = localFrame.document();
            bool loadedWhileHidden = document && document->loadEventFinished() && !frameView->ownerHasRendererInParentFrameProcess();
            if (!loadedWhileHidden)
                frameView->primeResizeEventBaseline(loadedWhileHidden ? IntSize { } : newRect.size());
        }
#if PLATFORM(IOS_FAMILY)
        if (isInitialFrameRect == IsInitialFrameRect::No && oldRect.width() && oldRect.width() != newRect.width())
            scheduleTextAutosizingResetAfterLayout(localFrame);
#endif

        frameView->setFrameRect(newRect);
    }

#if PLATFORM(IOS_FAMILY)
    // Only the main frame has obscured insets, so the unobscured size here is just the frame size.
    frameView->setUnobscuredContentSize(frameView->size());

    // Default to covering the entire view until the parent frame process sends an
    // exposedContentRect to us at least once to minimize blanking issues (see rdar://122429810).
    if (!frameView->hasEverSetExposedContentRectFromEmbedder())
        frameView->setExposedViewRect(inViewSpace(FloatRect { { }, frameView->size() }));
#endif

    if (oldRect.size() == newRect.size())
        return;

    if (RefPtr drawingArea = m_page ? m_page->drawingArea() : nullptr) {
        drawingArea->setNeedsDisplay();
        drawingArea->triggerRenderingUpdate();
    }
}

void WebFrame::setTextDirection(const String& direction)
{
    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    if (!localFrame)
        return;

    if (direction == "auto"_s)
        protect(localFrame->editor())->setBaseWritingDirection(WritingDirection::Natural);
    else if (direction == "ltr"_s)
        protect(localFrame->editor())->setBaseWritingDirection(WritingDirection::LeftToRight);
    else if (direction == "rtl"_s)
        protect(localFrame->editor())->setBaseWritingDirection(WritingDirection::RightToLeft);
}

#if PLATFORM(COCOA)
RetainPtr<CFDataRef> WebFrame::webArchiveData(FrameFilterFunction callback, void* context)
{
    Ref document = *coreLocalFrame()->document();
    LegacyWebArchive::ArchiveOptions options {
        LegacyWebArchive::ShouldSaveScriptsFromMemoryCache::Yes,
        LegacyWebArchive::ShouldArchiveSubframes::Yes
    };
    auto archive = LegacyWebArchive::create(document, WTF::move(options), [this, callback, context](auto& frame) -> bool {
        if (!callback)
            return true;

        RefPtr webFrame = WebFrame::fromCoreFrame(frame);
        ASSERT(webFrame);

        return callback(toAPI(this), toAPI(webFrame.get()), context);
    });

    if (!archive)
        return nullptr;

    return archive->rawDataRepresentation();
}
#endif

RefPtr<WebImage> WebFrame::createSelectionSnapshot() const
{
    auto snapshot = snapshotSelection(*protect(coreLocalFrame()), { { WebCore::SnapshotFlags::ForceBlackText, WebCore::SnapshotFlags::Shareable }, PixelFormat::BGRA8, ColorSpace::SRGB() });
    if (!snapshot)
        return nullptr;

    return WebImage::create(snapshot.releaseNonNull());
}

#if ENABLE(APP_BOUND_DOMAINS)
bool WebFrame::shouldEnableInAppBrowserPrivacyProtections()
{
    if (page() && page()->needsInAppBrowserPrivacyQuirks())
        return false;

    bool treeHasNonAppBoundFrame = m_isNavigatingToAppBoundDomain && m_isNavigatingToAppBoundDomain == NavigatingToAppBoundDomain::No;
    if (!treeHasNonAppBoundFrame) {
        for (RefPtr frame = this; frame; frame = frame->parentFrame()) {
            if (frame->isNavigatingToAppBoundDomain() && frame->isNavigatingToAppBoundDomain() == NavigatingToAppBoundDomain::No) {
                treeHasNonAppBoundFrame = true;
                break;
            }
        }
    }
    return treeHasNonAppBoundFrame;
}

std::optional<NavigatingToAppBoundDomain> WebFrame::isTopFrameNavigatingToAppBoundDomain() const
{
    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    if (!localFrame)
        return std::nullopt;
    RefPtr localMainFrame = dynamicDowncast<LocalFrame>(localFrame->mainFrame());
    if (!localMainFrame)
        return std::nullopt;
    return fromCoreFrame(*localMainFrame)->isNavigatingToAppBoundDomain();
}
#endif

inline DocumentLoader* WebFrame::policySourceDocumentLoader() const
{
    RefPtr coreFrame = coreLocalFrame();
    if (!coreFrame)
        return nullptr;

    RefPtr document = coreFrame->document();
    if (!document)
        return nullptr;

    RefPtr mainFrameDocument = document->mainFrameDocument();
    if (!mainFrameDocument)
        return document->loader();

    WeakPtr mainFrameDocumentLoader = mainFrameDocument->loader();
    if (!mainFrameDocumentLoader)
        return nullptr;

    if (mainFrameDocumentLoader->request().url().hasSpecialScheme() && document->url().protocolIsInHTTPFamily())
        return document->loader();

    return mainFrameDocumentLoader.get();
}

OptionSet<WebCore::AdvancedPrivacyProtections> WebFrame::advancedPrivacyProtections() const
{
    RefPtr loader = policySourceDocumentLoader();
    if (!loader)
        return { };

    return loader->advancedPrivacyProtections();
}

std::optional<OptionSet<WebCore::AdvancedPrivacyProtections>> WebFrame::originatorAdvancedPrivacyProtections() const
{
    RefPtr loader = policySourceDocumentLoader();
    if (!loader)
        return { };

    return loader->originatorAdvancedPrivacyProtections();
}

#if ENABLE(CONTEXT_MENU_EVENT)
NODELETE static bool isContextClick(const PlatformMouseEvent& event)
{
#if USE(APPKIT)
    return event.isContextMenuEvent();
#else
    return event.button() == WebCore::MouseButton::Right;
#endif
}

bool WebFrame::handleContextMenuEvent(const PlatformMouseEvent& platformMouseEvent)
{
    RefPtr coreLocalFrame = dynamicDowncast<LocalFrame>(coreFrame());
    if (!coreLocalFrame)
        return false;
    IntPoint point = protect(coreLocalFrame->view())->windowToContents(flooredIntPoint(platformMouseEvent.position()));
    constexpr OptionSet hitType { HitTestRequest::Type::ReadOnly, HitTestRequest::Type::Active, HitTestRequest::Type::DisallowUserAgentShadowContent,  HitTestRequest::Type::AllowChildFrameContent };
    HitTestResult result = coreLocalFrame->eventHandler().hitTestResultAtPoint(point, hitType);

    Ref frame = *coreLocalFrame;
    if (result.innerNonSharedNode())
        frame = *result.innerNonSharedNode()->document().frame();

    bool handled = frame->eventHandler().sendContextMenuEvent(platformMouseEvent);
#if ENABLE(CONTEXT_MENUS)
    if (handled && protect(protect(page())->contextMenu())->show())
        page()->corePage()->pointerCaptureController().clearUnmatchedMouseDown(platformMouseEvent.pointerId());

#endif
    return handled;
}
#endif

#if HAVE(APPKIT_GESTURES_SUPPORT)
static void dispatchMouseMoveBeforeTouchPressIfNeeded(LocalFrame& frame, const PlatformMouseEvent& pressEvent)
{
    if (pressEvent.inputSource() != MouseEventInputSource::Touch)
        return;

    auto position = pressEvent.position();
    auto lastKnownPosition = frame.eventHandler().lastKnownMousePosition();
    if (position == lastKnownPosition)
        return;

    PlatformMouseEvent moveEvent {
        position, pressEvent.globalPosition(),
        std::unexpected { MouseButtonState::None }, PlatformEvent::Type::MouseMoved, 0,
        pressEvent.modifiers(), pressEvent.timestamp(),
        0, SyntheticClickType::NoTap,
        MouseEventInputSource::Touch,
        pressEvent.pointerId(),
        DoublePoint { position.x() - lastKnownPosition.x(), position.y() - lastKnownPosition.y() }
    };
    frame.eventHandler().mouseMoved(moveEvent);
}
#endif

WebCore::HandleUserInputEventResult WebFrame::handleMouseEvent(const WebMouseEvent& mouseEvent)
{
    RefPtr coreLocalFrame = dynamicDowncast<LocalFrame>(coreFrame());
    if (!coreLocalFrame)
        return false;

    if (!coreLocalFrame->view())
        return false;

    PlatformMouseEvent platformMouseEvent = platform(mouseEvent);

    switch (platformMouseEvent.type()) {
    case PlatformEvent::Type::MousePressed: {
#if ENABLE(CONTEXT_MENUS)
        if (isContextClick(platformMouseEvent))
            protect(page()->corePage()->contextMenuController())->clearContextMenu();
#endif

#if HAVE(APPKIT_GESTURES_SUPPORT)
        dispatchMouseMoveBeforeTouchPressIfNeeded(*coreLocalFrame, platformMouseEvent);
#endif

        auto mousePressEventResult = coreLocalFrame->eventHandler().handleMousePressEvent(platformMouseEvent);
#if ENABLE(CONTEXT_MENU_EVENT)
        if (isContextClick(platformMouseEvent) && !mousePressEventResult.remoteUserInputEventData() && !mousePressEventResult.wasHandledByPageOverlay())
            mousePressEventResult.setHandled(handleContextMenuEvent(platformMouseEvent));
#endif
        return mousePressEventResult;
    }
    case PlatformEvent::Type::MouseReleased:
        if (mouseEvent.gestureWasCancelled() == GestureWasCancelled::Yes)
            coreLocalFrame->eventHandler().invalidateClick();
        return coreLocalFrame->eventHandler().handleMouseReleaseEvent(platformMouseEvent);

    case PlatformEvent::Type::MouseMoved:
#if PLATFORM(COCOA)
        // We need to do a full, normal hit test during this mouse event if the page is active or if a mouse
        // button is currently pressed. It is possible that neither of those things will be true since on
        // Lion when legacy scrollbars are enabled, WebKit receives mouse events all the time. If it is one
        // of those cases where the page is not active and the mouse is not pressed, then we can fire a more
        // efficient scrollbars-only version of the event.
        if (!(page()->corePage()->focusController().isActive() || (mouseEvent.button() != WebMouseEventButton::None)))
            return coreLocalFrame->eventHandler().passMouseMovedEventToScrollbars(platformMouseEvent);
#endif
        return coreLocalFrame->eventHandler().mouseMoved(platformMouseEvent);

    case PlatformEvent::Type::MouseForceChanged:
    case PlatformEvent::Type::MouseForceDown:
    case PlatformEvent::Type::MouseForceUp:
        return coreLocalFrame->eventHandler().handleMouseForceEvent(platformMouseEvent);

    default:
        ASSERT_NOT_REACHED();
        return false;
    }
}

bool WebFrame::handleKeyEvent(const WebKeyboardEvent& keyboardEvent)
{
    RefPtr coreFrame = coreLocalFrame();
    if (!coreFrame)
        return false;

    if (keyboardEvent.type() == WebEventType::Char && keyboardEvent.isSystemKey())
        return coreFrame->eventHandler().handleAccessKey(platform(keyboardEvent));
    return coreFrame->eventHandler().keyEvent(platform(keyboardEvent));
}

bool WebFrame::isFocused() const
{
    if (!m_coreFrame)
        return false;

    auto* page = m_coreFrame->page();
    if (!page)
        return false;

    return m_coreFrame->page()->focusController().focusedFrame() == coreFrame();
}

String WebFrame::frameTextForTesting(bool includeSubframes)
{
    if (!m_coreFrame)
        return { };

    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    if (!localFrame || !localFrame->document() || !localFrame->document()->documentElement())
        return { };

    StringBuilder builder;

    // Use plainText() directly instead of innerText() to avoid the WHATWG
    // spec-compliant newline changes (e.g. blank lines around <p>) that
    // would require rebaselining hundreds of layout tests.
    Ref documentElement = *protect(protect(localFrame->document())->documentElement());
    protect(localFrame->document())->updateLayoutIgnorePendingStylesheets();
    String text = documentElement->renderer()
        ? plainText(makeRangeSelectingNodeContents(documentElement))
        : documentElement->textContent(true);
    if (text.isNull())
        return { };

    // To keep things tidy, strip all trailing spaces: they are not a meaningful part of dumpAsText test output.
    // Breaking the string up into lines lets us efficiently strip and has a side effect of adding a newline after the last line.
    for (auto line : StringView(text).splitAllowingEmptyEntries('\n')) {
        while (line.endsWith(' '))
            line = line.left(line.length() - 1);
        builder.append(line, '\n');
    }

    if (!includeSubframes)
        return builder.toString();

    for (RefPtr child = m_coreFrame->tree().firstChild(); child; child = child->tree().nextSibling()) {
        RefPtr childWebFrame = fromCoreFrame(*child);
        if (!childWebFrame)
            continue;
        auto frameName = makeAtomString("\n--------\nFrame: '"_s, childWebFrame->name(), "'\n--------\n"_s);
        if (is<RemoteFrame>(*child))
            builder.append(frameName, m_page->sendSync(Messages::WebPageProxy::FrameTextForTesting(child->frameID())).takeReplyOr("Sending WebPageProxy::FrameTextForTesting failed\n"_s));
        else if (!childWebFrame->innerText().isNull())
            builder.append(frameName, childWebFrame->frameTextForTesting(includeSubframes));
    }

    return builder.toString();
}

static RefPtr<WebKitJSHandle> createJSHandle(Node& node, DOMWrapperWorld& world)
{
    Ref document = node.document();
    RefPtr frame = document->frame();
    if (!frame)
        return { };

    auto* domGlobalObject = protect(frame->script())->globalObject(world);
    if (!domGlobalObject)
        return { };

    JSC::JSLockHolder locker { domGlobalObject };
    return WebKitJSHandle::create(toJS(domGlobalObject, domGlobalObject, node).toObject(domGlobalObject));
}

std::optional<std::pair<Ref<WebKitJSHandle>, JSHandleInfo>> WebFrame::createAndPrepareToSendJSHandle(Node& node) const
{
    return createAndPrepareToSendJSHandle(node, InjectedBundleScriptWorld::normalWorldSingleton());
}

std::optional<std::pair<Ref<WebKitJSHandle>, JSHandleInfo>> WebFrame::createAndPrepareToSendJSHandle(Node& node, InjectedBundleScriptWorld& world) const
{
    RefPtr handle = createJSHandle(node, protect(world.coreWorld()));
    if (!handle)
        return std::nullopt;

    WebKitJSHandle::jsHandleSentToAnotherProcess(handle->identifier());
    JSHandleInfo handleInfo { handle->identifier(), world.identifier(), info(), handle->windowFrameIdentifier() };
    return { { handle.releaseNonNull(), WTF::move(handleInfo) } };
}

WebFrame* WebFrame::webFrame(std::optional<WebCore::FrameIdentifier> frameID)
{
    return WebProcess::singleton().webFrame(frameID);
}

IPC::Connection* WebFrame::messageSenderConnection() const
{
    return WebProcess::singleton().parentProcessConnection();
}

uint64_t WebFrame::messageSenderDestinationID() const
{
    return m_frameID.toUInt64();
}

void WebFrame::setAppBadge(const WebCore::SecurityOriginData& origin, std::optional<uint64_t> badge)
{
    send(Messages::WebFrameProxy::SetAppBadge(origin, badge));
}

std::optional<ResourceResponse> WebFrame::resourceResponseForURL(const URL& url) const
{
    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get());
    if (!localFrame)
        return std::nullopt;

    RefPtr loader = localFrame->loader().documentLoader();
    if (!loader)
        return std::nullopt;

    if (loader->url() == url)
        return loader->response();

    RefPtr resource = loader->subresource(url);
    if (resource)
        return resource->response();

    return std::nullopt;
}

void WebFrame::findFocusableElementDescendingIntoRemoteFrame(WebCore::FocusDirection direction, const WebCore::FocusEventData& focusEventData, WebCore::ShouldFocusElement shouldFocusElement, CompletionHandler<void(WebCore::FoundElementInRemoteFrame)>&& completionHandler)
{
    auto foundElementInRemoteFrame = WebCore::FoundElementInRemoteFrame::No;

    if (m_coreFrame) {
        if (RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get())) {
            if (RefPtr page = localFrame->page()) {
                auto result = page->focusController().findFocusableElementStartingWithLocalFrame(direction, focusEventData, *localFrame, shouldFocusElement);
                if (result.element || result.continuedSearchInRemoteFrame == WebCore::ContinuedSearchInRemoteFrame::Yes)
                    foundElementInRemoteFrame = WebCore::FoundElementInRemoteFrame::Yes;
            }
        }
    }

    completionHandler(foundElementInRemoteFrame);
}

void WebFrame::findFocusableElementContinuingFromFrame(WebCore::FocusDirection direction, WebCore::FrameIdentifier frameID, const WebCore::FocusEventData& focusEventData, WebCore::ShouldFocusElement shouldFocusElement, CompletionHandler<void()>&& completionHandler)
{
    if (RefPtr localFrame = dynamicDowncast<LocalFrame>(m_coreFrame.get())) {
        if (RefPtr page = localFrame->page())
            page->focusController().findFocusableElementContinuingFromFrame(direction, frameID, focusEventData, *localFrame, shouldFocusElement);
    }
    completionHandler();
}

void WebFrame::scrollRectToVisibleContinuingFromFrame(WebCore::FrameIdentifier childFrameID, const WebCore::IntRect& rectInChildFrameView, const WebCore::ScrollRectToVisibleOptions& options)
{
    scrollRectToVisibleContinuingFromFrameInternal(childFrameID, rectInChildFrameView, options, { });
}

void WebFrame::scrollRectToVisibleContinuingFromFrameAndNotifyWhenScrolled(WebCore::FrameIdentifier childFrameID, const WebCore::IntRect& rectInChildFrameView, const WebCore::ScrollRectToVisibleOptions& options, CompletionHandler<void()>&& completionHandler)
{
    scrollRectToVisibleContinuingFromFrameInternal(childFrameID, rectInChildFrameView, options, WTF::move(completionHandler));
}

void WebFrame::scrollRectToVisibleContinuingFromFrameInternal(WebCore::FrameIdentifier childFrameID, const WebCore::IntRect& rectInChildFrameView, const WebCore::ScrollRectToVisibleOptions& options, CompletionHandlerCallingScope&& didScroll)
{
    RefPtr localFrame = coreLocalFrame();
    if (!localFrame)
        return;

    RefPtr childWebFrame = WebFrame::webFrame(childFrameID);
    RefPtr childFrame = childWebFrame ? childWebFrame->coreFrame() : nullptr;
    if (!childFrame)
        return;

    RefPtr view { localFrame->view() };
    if (!view)
        return;

    if (!didScroll) {
        view->scrollRectToVisibleContinuingFromChildFrame(*childFrame, rectInChildFrameView, options);
        return;
    }

    RefPtr webPage { page() };
    if (!webPage)
        return;

    webPage->scrollAndCallAfterRemoteParentScrolls([&view, &childFrame, &rectInChildFrameView, &options] {
        view->scrollRectToVisibleContinuingFromChildFrame(*childFrame, rectInChildFrameView, options);
    }, [weakWebPage = WeakPtr { *webPage }, didScroll = WTF::move(didScroll)] mutable {
        // The child frame's process uses this frame geometry as soon as the reply arrives, before this process's next rendering update.
        if (RefPtr webPage = weakWebPage; webPage && webPage->corePage()) {
            webPage->layoutIfNeeded();
            webPage->broadcastFrameGeometryUpdatesIfNeeded();
        }
        didScroll.release()();
    });
}

static RefPtr<Node> nodeFromJSHandleIdentifier(JSHandleIdentifier identifier)
{
    auto* object = WebKitJSHandle::objectForIdentifier(identifier);
    if (!object)
        return { };

    auto* jsNode = dynamicDowncast<JSNode>(object);
    if (!jsNode)
        return { };

    return jsNode->wrapped();
}

static RefPtr<ImageData> imageDataFromJSHandleIdentifier(JSHandleIdentifier identifier)
{
    auto* object = WebKitJSHandle::objectForIdentifier(identifier);
    if (!object)
        return nullptr;
    return JSImageData::toWrapped(object->vm(), object);
}

#if ENABLE(OFFSCREEN_CANVAS)
static RefPtr<OffscreenCanvas> offscreenCanvasFromJSHandleIdentifier(JSHandleIdentifier identifier)
{
    auto* object = WebKitJSHandle::objectForIdentifier(identifier);
    if (!object)
        return nullptr;
    return JSOffscreenCanvas::toWrapped(object->vm(), object);
}
#endif

static RefPtr<ShareableBitmap> shareableBitmapFromImageBuffer(ImageBuffer& imageBuffer)
{
    RefPtr nativeImage = imageBuffer.copyNativeImage();
    if (!nativeImage)
        return nullptr;
    return ShareableBitmap::createFromImageDraw(*nativeImage, ColorSpace::SRGB());
}

RefPtr<ShareableBitmap> shareableBitmapFromImageData(ImageData& imageData)
{
    Ref pixelBuffer = imageData.byteArrayPixelBuffer();
    auto size = pixelBuffer->size();
    if (size.isEmpty())
        return nullptr;

    RefPtr imageBuffer = ImageBuffer::create(size, RenderingMode::Unaccelerated, RenderingPurpose::Unspecified, 1, ColorSpace::SRGB(), PixelFormat::BGRA8);
    if (!imageBuffer)
        return nullptr;

    imageBuffer->putPixelBuffer(pixelBuffer.get(), IntRect { { }, size });
    return shareableBitmapFromImageBuffer(*imageBuffer);
}

#if ENABLE(OFFSCREEN_CANVAS)
RefPtr<ShareableBitmap> shareableBitmapFromOffscreenCanvas(OffscreenCanvas& offscreenCanvas)
{
    RefPtr imageBuffer = offscreenCanvas.makeRenderingResultsAvailable();
    if (!imageBuffer)
        return nullptr;
    return shareableBitmapFromImageBuffer(*imageBuffer);
}
#endif

void WebFrame::takeSnapshotOfNode(JSHandleIdentifier identifier, CompletionHandler<void(std::optional<ShareableBitmapHandle>&&)>&& completion)
{
    RefPtr page = m_page.get();
    if (!page)
        return completion({ });

    RefPtr<ShareableBitmap> bitmap;
    if (RefPtr node = nodeFromJSHandleIdentifier(identifier)) {
        protect(node->document())->updateLayoutIgnorePendingStylesheets();
        bitmap = page->shareableBitmapForNodeIncludingOffscreen(*node);
    }
#if ENABLE(OFFSCREEN_CANVAS)
    else if (RefPtr offscreenCanvas = offscreenCanvasFromJSHandleIdentifier(identifier))
        bitmap = shareableBitmapFromOffscreenCanvas(*offscreenCanvas);
#endif
    else if (RefPtr imageData = imageDataFromJSHandleIdentifier(identifier))
        bitmap = shareableBitmapFromImageData(*imageData);

    if (!bitmap)
        return completion({ });

    completion(bitmap->createHandle(SharedMemory::Protection::ReadOnly));
}

CheckedRef<FrameInspectorTarget> WebFrame::ensureInspectorTarget()
{
    if (!m_inspectorTarget)
        lazyInitialize(m_inspectorTarget, makeUnique<FrameInspectorTarget>(*this));
    return *m_inspectorTarget;
}

void WebFrame::connectInspector(Inspector::FrontendChannel::ConnectionType connectionType)
{
    ensureInspectorTarget()->connect(connectionType);
}

void WebFrame::disconnectInspector()
{
    ensureInspectorTarget()->disconnect();
}

void WebFrame::sendMessageToInspectorTarget(RefPtr<StringImpl>&& message)
{
    ensureInspectorTarget()->sendMessageToTargetBackend(message.get());
}

#if ENABLE(PDF_PLUGIN)

static Vector<TextExtraction::Item> itemsForPDFTextAndLinks(String&& text, Vector<PDFPluginTextExtractionLink>&& links)
{
    std::ranges::sort(links, [](auto& a, auto& b) {
        return a.rangeInText.location < b.rangeInText.location;
    });

    Vector<TextExtraction::Item> items;
    unsigned cursor = 0;
    for (auto& link : borrow(links)) {
        auto linkLocation = static_cast<unsigned>(link.rangeInText.location);
        auto linkLength = static_cast<unsigned>(link.rangeInText.length);
        if (linkLocation < cursor)
            continue;

        if (linkLocation > cursor) {
            TextExtraction::Item textItem;
            textItem.data = TextExtraction::TextItemData { { }, { }, text.substring(cursor, linkLocation - cursor), { } };
            items.append(WTF::move(textItem));
        }

        TextExtraction::Item linkTextItem;
        linkTextItem.data = TextExtraction::TextItemData { { }, { }, text.substring(linkLocation, linkLength), { } };

        TextExtraction::Item linkItem;
        linkItem.data = TextExtraction::LinkItemData { { }, link.url, TextExtraction::shortenedURLString(link.url), false, { } };
        linkItem.rectInRootView = link.rectInMainFrameView;
        linkItem.nodeName = "a"_s;
        linkItem.children = { WTF::move(linkTextItem) };
        items.append(WTF::move(linkItem));

        cursor = linkLocation + linkLength;
    }

    if (cursor < text.length()) {
        TextExtraction::Item textItem;
        textItem.data = TextExtraction::TextItemData { { }, { }, text.substring(cursor), { } };
        items.append(WTF::move(textItem));
    }

    return items;
}

#endif // ENABLE(PDF_PLUGIN)

void WebFrame::requestTextExtraction(TextExtraction::Request&& request, CompletionHandler<void(TextExtraction::Result&&)>&& completion)
{
    RefPtr frame = coreLocalFrame();
    if (!frame)
        return completion({ });

#if ENABLE(PDF_PLUGIN)
    if (RefPtr pluginView = WebPage::pluginViewForFrame(frame.get())) {
        if (auto pdfContent = pluginView->textExtractionContent(); !pdfContent.text.isEmpty()) {
            TextExtraction::Result result;
            TextExtraction::ScrollableItemData scrollableData;
            if (RefPtr view = frame->view()) {
                scrollableData.contentSize = view->contentsSize();
                scrollableData.scrollPosition = view->scrollPosition();
            }
            scrollableData.isRoot = true;
            result.rootItem.data = WTF::move(scrollableData);
            result.rootItem.frameIdentifier = frame->frameID();
            result.visibleTextLength = pdfContent.text.length();
            result.rootItem.children = itemsForPDFTextAndLinks(WTF::move(pdfContent.text), WTF::move(pdfContent.links));
            return completion(WTF::move(result));
        }
    }
#endif

    completion(TextExtraction::extractItem(WTF::move(request), *frame));
}

void WebFrame::takeSnapshotOfExtractedText(TextExtraction::ExtractedText&& extractedText, CompletionHandler<void(RefPtr<TextIndicator>&&)>&& completion)
{
    RefPtr frame = coreLocalFrame();
    if (!frame)
        return completion({ });

    auto range = TextExtraction::rangeForExtractedText(*frame, WTF::move(extractedText));
    if (!range)
        return completion({ });

    using enum WebCore::TextIndicatorOption;
    constexpr OptionSet options {
        RespectTextColor,
        PaintBackgrounds,
        PaintAllContent,
        TightlyFitContent,
        UseBoundingRectAndPaintAllContentForComplexRanges,
        DoNotClipToVisibleRect
    };

    completion(TextIndicator::createWithRange(*range, options, TextIndicatorPresentationTransition::None));
}

static TextExtraction::Interaction interactionWithResolvedTargetNode(TextExtraction::Interaction interaction)
{
    if (interaction.nodeIdentifier || !interaction.targetNodeHandleIdentifier)
        return interaction;

    if (RefPtr node = nodeFromJSHandleIdentifier(*interaction.targetNodeHandleIdentifier))
        interaction.nodeIdentifier = node->nodeIdentifier();

    return interaction;
}

void WebFrame::describeTextExtractionInteraction(TextExtraction::Interaction&& interaction, CompletionHandler<void(TextExtraction::InteractionDescription&&)>&& completion)
{
    RefPtr frame = coreLocalFrame();
    if (!frame)
        return completion({ { }, { }, false, false });

    auto resolvedInteraction = interactionWithResolvedTargetNode(WTF::move(interaction));
    completion(TextExtraction::interactionDescription(resolvedInteraction, *frame));
}

void WebFrame::handleTextExtractionInteraction(TextExtraction::Interaction&& interaction, CompletionHandler<void(bool, String&&, Vector<String>&&, FloatRect)>&& completion)
{
    RefPtr frame = coreLocalFrame();
    if (!frame)
        return completion(false, "Browsing context is unavailable"_s, { }, { });

    auto resolvedInteraction = interactionWithResolvedTargetNode(WTF::move(interaction));
    auto description = TextExtraction::interactionDescription(resolvedInteraction, *frame, TextExtraction::Tense::Past);
    TextExtraction::handleInteraction(WTF::move(resolvedInteraction), *frame, [completion = WTF::move(completion), summary = WTF::move(description.description), stringsToValidate = WTF::move(description.stringsToValidate)](bool success, String&& message, Vector<String>&& additionalStringsToValidate, FloatRect interactedElementBounds) mutable {
        if (success && message.isEmpty())
            message = WTF::move(summary);
        stringsToValidate.appendVector(WTF::move(additionalStringsToValidate));
        completion(success, WTF::move(message), WTF::move(stringsToValidate), interactedElementBounds);
    });
}

void WebFrame::requestJSHandleForExtractedText(TextExtraction::ExtractedText&& extractedText, CompletionHandler<void(std::optional<JSHandleInfo>&&)>&& completion)
{
    RefPtr frame = coreLocalFrame();
    if (!frame)
        return completion({ });

    RefPtr element = TextExtraction::elementForExtractedText(*frame, WTF::move(extractedText));
    if (!element)
        return completion({ });

    auto handleAndInfo = createAndPrepareToSendJSHandle(*element);
    if (!handleAndInfo)
        return completion({ });

    completion({ WTF::move(handleAndInfo->second) });
}

void WebFrame::requestContainerJSHandleForExtractedText(TextExtraction::ExtractedText&& extractedText, CompletionHandler<void(std::optional<JSHandleInfo>&&)>&& completion)
{
    RefPtr frame = coreLocalFrame();
    if (!frame)
        return completion({ });

    RefPtr element = TextExtraction::containerElementForExtractedText(*frame, WTF::move(extractedText));
    if (!element)
        return completion({ });

    auto handleAndInfo = createAndPrepareToSendJSHandle(*element);
    if (!handleAndInfo)
        return completion({ });

    completion({ WTF::move(handleAndInfo->second) });
}

void WebFrame::requestContainerJSHandleForSearchTexts(Vector<String>&& searchTexts, std::optional<NodeIdentifier>&& targetNodeIdentifier, CompletionHandler<void(std::optional<JSHandleInfo>&&)>&& completion)
{
    RefPtr frame = coreLocalFrame();
    if (!frame)
        return completion({ });

    RefPtr element = TextExtraction::containerElementForSearchTexts(*frame, WTF::move(searchTexts), WTF::move(targetNodeIdentifier));
    if (!element)
        return completion({ });

    auto handleAndInfo = createAndPrepareToSendJSHandle(*element);
    if (!handleAndInfo)
        return completion({ });

    completion({ WTF::move(handleAndInfo->second) });
}

static CheckedPtr<RenderLayer> nextLayerInPreOrder(RenderLayer& layer, const RenderLayer& rootLayer)
{
    if (CheckedPtr firstChild = layer.firstChild())
        return firstChild;

    for (CheckedPtr current = &layer; current && current != &rootLayer; current = current->parent()) {
        if (CheckedPtr nextSibling = current->nextSibling())
            return nextSibling;
    }
    return { };
}

static Vector<Ref<Element>> outOfFlowElements(const RenderView& renderView)
{
    Vector<Ref<Element>> elements;
    CheckedPtr rootLayer = renderView.layer();
    if (!rootLayer)
        return elements;

    for (CheckedPtr layer = rootLayer; layer; layer = nextLayerInPreOrder(*layer, *rootLayer)) {
        CheckedRef renderer = layer->renderer();
        if (!renderer->isOutOfFlowPositioned() && !renderer->isStickilyPositioned())
            continue;

        if (RefPtr element = renderer->element(); element && !element->isPseudoElement())
            elements.append(element.releaseNonNull());
    }
    return elements;
}

void WebFrame::requestJSHandlesForOutOfFlowElements(const ContentWorldData& worldData, CompletionHandler<void(Vector<JSHandleInfo>&&)>&& completion)
{
    RefPtr frame = coreLocalFrame();
    if (!frame)
        return completion({ });

    RefPtr page = this->page();
    if (!page)
        return completion({ });

    RefPtr world = page->scriptWorldForContentWorld(worldData);
    if (!world)
        return completion({ });

    RefPtr document = frame->document();
    if (!document)
        return completion({ });

    document->updateStyleIfNeeded();

    CheckedPtr renderView = document->renderView();
    if (!renderView)
        return completion({ });

    auto elements = outOfFlowElements(*renderView);
    completion(WTF::compactMap(elements, [&](const Ref<Element>& element) -> std::optional<JSHandleInfo> {
        auto handleAndInfo = createAndPrepareToSendJSHandle(element.get(), *world);
        if (!handleAndInfo)
            return std::nullopt;
        return WTF::move(handleAndInfo->second);
    }));
}

void WebFrame::requestContentFrameIdentifierForNode(NodeIdentifier nodeIdentifier, CompletionHandler<void(std::optional<WebCore::FrameIdentifier>&&)>&& completion)
{
    completion(TextExtraction::contentFrameIdentifierForNode(nodeIdentifier));
}

void WebFrame::findFirstConnectedNode(Vector<NodeIdentifier>&& candidatesMoveIn, CompletionHandler<void(std::optional<NodeIdentifier>)>&& completion)
{
    const auto candidates = WTF::move(candidatesMoveIn);
    for (auto& candidate : candidates) {
        RefPtr node = Node::fromIdentifier(candidate);
        if (node && node->isConnected())
            return completion(candidate);
    }

    completion({ });
}

void WebFrame::getSelectorPathsForNode(JSHandleInfo&& handle, CompletionHandler<void(Vector<HashSet<String>>&&)>&& completion)
{
    RefPtr node = nodeFromJSHandleIdentifier(handle.identifier);
    if (!node)
        return completion({ });

    RefPtr element = dynamicDowncast<Element>(*node) ?: node->parentElementInComposedTree();
    if (!element)
        return completion({ });

    completion(ElementTargetingController::selectorsForElement(*element));
}

void WebFrame::getNodeForSelectorPaths(Vector<HashSet<String>>&& selectors, CompletionHandler<void(std::optional<JSHandleInfo>&&)>&& completion)
{
    RefPtr frame = coreLocalFrame();
    if (!frame)
        return completion({ });

    RefPtr document = frame->document();
    if (!document)
        return completion({ });

    RefPtr element = ElementTargetingController::elementFromSelectors(*document, selectors);
    if (!element)
        return completion({ });

    auto handleAndInfo = createAndPrepareToSendJSHandle(*element);
    if (!handleAndInfo)
        return completion({ });

    completion({ WTF::move(handleAndInfo->second) });
}

} // namespace WebKit
