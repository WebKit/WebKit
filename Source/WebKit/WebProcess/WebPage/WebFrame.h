/*
 * Copyright (C) 2010-2022 Apple Inc. All rights reserved.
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

#pragma once

#include "APIObject.h"
#include "DownloadID.h"
#include "IdentifierTypes.h"
#include "MessageReceiver.h"
#include "MessageSender.h"
#include "PolicyDecision.h"
#include "PolicyListenerIdentifier.h"
#include "TransactionID.h"
#include "WKBase.h"
#include "WebLocalFrameLoaderClient.h"
#include <JavaScriptCore/ConsoleTypes.h>
#include <JavaScriptCore/InspectorFrontendChannel.h>
#include <JavaScriptCore/JSBase.h>
#include <WebCore/AdvancedPrivacyProtections.h>
#include <WebCore/FrameLoaderTypes.h>
#include <WebCore/HitTestRequest.h>
#include <WebCore/LayerHostingContextIdentifier.h>
#include <WebCore/LocalFrameLoaderClient.h>
#include <WebCore/MarkupExclusionRule.h>
#include <WebCore/PendingNavigateEventIdentifier.h>
#include <WebCore/ProcessIdentifier.h>
#include <WebCore/ScriptExecutionContextIdentifier.h>
#include <WebCore/ShareableBitmap.h>
#include <wtf/Forward.h>
#include <wtf/HashMap.h>
#include <wtf/Markable.h>
#include <wtf/RefPtr.h>
#include <wtf/RetainPtr.h>
#include <wtf/WeakPtr.h>

namespace API {
class Array;
}

namespace WebCore {
class CertificateInfo;
class DocumentLoader;
class FloatRect;
class Frame;
class FrameTreeSyncData;
class HTMLFrameOwnerElement;
class HandleUserInputEventResult;
class ImageData;
class IntPoint;
class IntRect;
class LocalFrame;
#if ENABLE(OFFSCREEN_CANVAS)
class OffscreenCanvas;
#endif
class PlatformMouseEvent;
class RemoteFrame;
class TextIndicator;
class WebKitJSHandle;

namespace TextExtraction {
struct ExtractedText;
struct InteractionDescription;
struct Interaction;
struct Request;
struct Result;
}

enum class ClearProvisionalItem : bool;
enum class FocusDirection : uint8_t;
enum class FoundElementInRemoteFrame : bool;
enum class ShouldFocusElement : bool;

struct FocusEventData;
struct GlobalWindowIdentifier;
struct ScrollRectToVisibleOptions;

struct JSHandleIdentifierType;
using WebProcessJSHandleIdentifier = ObjectIdentifier<JSHandleIdentifierType>;
using JSHandleIdentifier = ProcessQualified<WebProcessJSHandleIdentifier>;
}

namespace WebKit {

class InjectedBundleCSSStyleDeclarationHandle;
class InjectedBundleHitTestResult;
class InjectedBundleNodeHandle;
class InjectedBundleRangeHandle;
class InjectedBundleScriptWorld;
class FrameInspectorTarget;
class WebKeyboardEvent;
class WebImage;
class WebMouseEvent;
class WebPage;
class WebRemoteFrameClient;

enum class DidCacheOutgoingDocument : bool;

struct BackForwardItemIdentifiers;
struct ContentWorldData;
struct FrameInfoData;
struct FrameTreeNodeData;
struct JSHandleInfo;
struct ProvisionalFrameCreationParameters;
struct WebsitePoliciesData;

class WebFrame : public API::ObjectImpl<API::Object::Type::BundleFrame>, public IPC::MessageReceiver, public IPC::MessageSender {
public:
    static Ref<WebFrame> create(WebPage& page, WebCore::FrameIdentifier frameID) { return adoptRef(*new WebFrame(page, frameID)); }
    static Ref<WebFrame> createSubframe(WebPage&, WebFrame& parent, const AtomString& frameName, WebCore::HTMLFrameOwnerElement&);
    static Ref<WebFrame> createRemoteSubframe(WebPage&, WebFrame& parent, WebCore::FrameIdentifier, const String& frameName, std::optional<WebCore::FrameIdentifier> openerFrameID, WebCore::ProcessIdentifier hostingProcessID, Ref<WebCore::FrameTreeSyncData>&&);
    ~WebFrame();

    void ref() const final { API::ObjectImpl<API::Object::Type::BundleFrame>::ref(); }
    void deref() const final { API::ObjectImpl<API::Object::Type::BundleFrame>::deref(); }

    void initWithCoreMainFrame(WebPage&, WebCore::Frame&);

    // Called when the FrameLoaderClient (and therefore the WebCore::Frame) is being torn down.
    void invalidate();
    ScopeExit<Function<void()>> makeInvalidator();

    WebPage* page() const;

    static WebFrame* webFrame(std::optional<WebCore::FrameIdentifier>);
    NODELETE static WebFrame* fromCoreFrame(const WebCore::Frame&);
    NODELETE WebCore::LocalFrame* coreLocalFrame() const;
    NODELETE WebCore::RemoteFrame* coreRemoteFrame() const;
    NODELETE WebCore::Frame* coreFrame() const;

    void createProvisionalFrame(ProvisionalFrameCreationParameters&&);
    void useCachedMainFrameAsProvisionalFrame(WebCore::BackForwardFrameItemIdentifier);
    void commitProvisionalFrame();
    void destroyProvisionalFrame();
    void stopLoadingDueToProcessSwap(WebCore::NavigationIdentifier);
    bool cancelProvisionalLoadDueToProcessSwap(WebCore::NavigationIdentifier);
    void stopAllLoadersFromParentFrame(WebCore::ClearProvisionalItem);
    void disposeOfForwardNavigationEntriesInParents(WebCore::FrameIdentifier navigatedFrameID, WebCore::BackForwardItemIdentifier);
    void updateSandboxFlags(WebCore::SandboxFlags);
    void didAddHistoryItemToBackForwardItem(WebCore::BackForwardFrameItemIdentifier, WebCore::BackForwardItemIdentifier);
    DidCacheOutgoingDocument loadDidCommitInAnotherProcess(WebCore::ProcessIdentifier hostingProcessID, std::optional<WebCore::LayerHostingContextIdentifier>, std::optional<BackForwardItemIdentifiers>&& cacheIdentifiers);
    WebCore::LocalFrame* provisionalFrame() LIFETIME_BOUND { return m_provisionalFrame.get(); }

    Awaitable<std::optional<FrameInfoData>> getFrameInfo();
    FrameInfoData info() const;
    std::optional<FrameTreeNodeData> frameTreeData() const;

    WebCore::FrameIdentifier frameID() const { return m_frameID; }

    enum class ForNavigationAction : bool { No, Yes };
    // A check that does not navigate this frame outlives whatever the frame does next, so it carries the
    // document that made it: once the frame has a different document, the check can no longer be honored. A
    // download attribute check also carries the load it was made for, which a newer navigation can replace.
    enum class PolicyCheckKind : uint8_t { Navigation, DownloadAttribute, NewWindow };
    PolicyListenerIdentifier setUpPolicyListener(WebCore::FramePolicyFunction&&, ForNavigationAction, PolicyCheckKind, Markable<WebCore::ScriptExecutionContextIdentifier> initiatingDocument = { }, SingleThreadWeakPtr<WebCore::DocumentLoader>&& downloadAttributePolicyDocumentLoader = { });
    void invalidatePolicyListeners();
    void didReceivePolicyDecision(PolicyListenerIdentifier, PolicyDecision&&);
    bool dispatchPendingNavigateEventAfterNavigationPolicy(WebCore::PendingNavigateEventIdentifier);

    void didFinishLoadInAnotherProcess();
    void removeFromTree();

    void startDownload(const WebCore::ResourceRequest&, const String& suggestedName = { }, WebCore::FromDownloadAttribute = WebCore::FromDownloadAttribute::No);
    void convertMainResourceLoadToDownload(WebCore::DocumentLoader*, const WebCore::ResourceRequest&, const WebCore::ResourceResponse&);

    void addConsoleMessage(MessageSource, MessageLevel, const String&, uint64_t requestID = 0);

    String source() const;
    String contentsAsString() const;
    String selectionAsString() const;

    WebCore::IntSize size() const;

    // WKBundleFrame API and SPI functions
    NODELETE bool isMainFrame() const;
    bool isRootFrame() const;
    String name() const;
    URL url() const;
    WebCore::CertificateInfo certificateInfo() const;
    String innerText() const;
    bool isFrameSet() const;
    NODELETE RefPtr<WebFrame> parentFrame() const;
    Ref<API::Array> childFrames();
    JSGlobalContextRef jsContext();
    JSGlobalContextRef jsContextForWorld(WebCore::DOMWrapperWorld&);
    JSGlobalContextRef jsContextForWorld(InjectedBundleScriptWorld*);
    JSGlobalContextRef jsContextForServiceWorkerWorld(WebCore::DOMWrapperWorld&);
    JSGlobalContextRef jsContextForServiceWorkerWorld(InjectedBundleScriptWorld*);
    WebCore::IntRect contentBounds() const;
    WebCore::IntRect visibleContentBounds() const;
    WebCore::IntRect visibleContentBoundsExcludingScrollbars() const;
    WebCore::IntSize scrollOffset() const;
    bool hasHorizontalScrollbar() const;
    bool hasVerticalScrollbar() const;

    static constexpr OptionSet<WebCore::HitTestRequest::Type> defaultHitTestRequestTypes()
    {
        return {{
            WebCore::HitTestRequest::Type::ReadOnly,
            WebCore::HitTestRequest::Type::Active,
            WebCore::HitTestRequest::Type::IgnoreClipping,
            WebCore::HitTestRequest::Type::AllowChildFrameContent,
            WebCore::HitTestRequest::Type::DisallowUserAgentShadowContent,
        }};
    }

    RefPtr<InjectedBundleHitTestResult> hitTest(const WebCore::IntPoint, OptionSet<WebCore::HitTestRequest::Type> = defaultHitTestRequestTypes()) const;

    bool getDocumentBackgroundColor(double* red, double* green, double* blue, double* alpha);
    NODELETE bool containsAnyFormElements() const;
    bool containsAnyFormControls() const;
    void stopLoading();
    void setAccessibleName(const AtomString&);

    static RefPtr<WebFrame> frameForContext(JSContextRef);
    static RefPtr<WebFrame> contentFrameForWindowOrFrameElement(JSContextRef, JSValueRef);
    static bool isWindowOrFrameElement(JSContextRef, JSValueRef);

    JSValueRef jsWrapperForWorld(InjectedBundleCSSStyleDeclarationHandle*, InjectedBundleScriptWorld*);
    JSValueRef jsWrapperForWorld(InjectedBundleNodeHandle*, InjectedBundleScriptWorld*);
    JSValueRef jsWrapperForWorld(InjectedBundleRangeHandle*, InjectedBundleScriptWorld*);

    static String counterValue(JSObjectRef element);

    String layerTreeAsText() const;
    
    unsigned pendingUnloadCount() const;
    
    bool allowsFollowingLink(const URL&) const;

    String provisionalURL() const;
    enum class ResourceType : uint8_t { Generic, Image };
    String suggestedFilenameForResourceWithURL(const URL&, ResourceType = ResourceType::Generic) const;
    String mimeTypeForResourceWithURL(const URL&, ResourceType = ResourceType::Generic) const;

    void setTextDirection(const String&);
    void updateFrameRectFromRemote(WebCore::IntRect);

#if PLATFORM(COCOA)
    typedef bool (*FrameFilterFunction)(WKBundleFrameRef, WKBundleFrameRef subframe, void* context);
    RetainPtr<CFDataRef> webArchiveData(FrameFilterFunction, void* context);
#endif

    RefPtr<WebImage> createSelectionSnapshot() const;

#if ENABLE(TWO_PHASE_CLICKS) || ENABLE(UI_SIDE_COMPOSITING)
    std::optional<TransactionID> firstLayerTreeTransactionIDAfterDidCommitLoad() const { return m_firstLayerTreeTransactionIDAfterDidCommitLoad; }
    void setFirstLayerTreeTransactionIDAfterDidCommitLoad(TransactionID transactionID) { m_firstLayerTreeTransactionIDAfterDidCommitLoad = transactionID; }
#endif

    NODELETE WebLocalFrameLoaderClient* localFrameLoaderClient() const;

    NODELETE WebRemoteFrameClient* remoteFrameClient() const;
    NODELETE WebFrameLoaderClient* frameLoaderClient() const;

#if ENABLE(APP_BOUND_DOMAINS)
    bool shouldEnableInAppBrowserPrivacyProtections();
    void setIsNavigatingToAppBoundDomain(std::optional<NavigatingToAppBoundDomain> isNavigatingToAppBoundDomain) { m_isNavigatingToAppBoundDomain = isNavigatingToAppBoundDomain; };
    std::optional<NavigatingToAppBoundDomain> isNavigatingToAppBoundDomain() const { return m_isNavigatingToAppBoundDomain; }
    std::optional<NavigatingToAppBoundDomain> isTopFrameNavigatingToAppBoundDomain() const;
#endif

    void setIsSafeBrowsingCheckOngoing(SafeBrowsingCheckOngoing isSafeBrowsingCheckOngoing) { m_isSafeBrowsingCheckOngoing = isSafeBrowsingCheckOngoing; };
    SafeBrowsingCheckOngoing isSafeBrowsingCheckOngoing() const { return m_isSafeBrowsingCheckOngoing; }

    Markable<WebCore::LayerHostingContextIdentifier> layerHostingContextIdentifier() { return m_layerHostingContextIdentifier; }

    OptionSet<WebCore::AdvancedPrivacyProtections> advancedPrivacyProtections() const;
    std::optional<OptionSet<WebCore::AdvancedPrivacyProtections>> originatorAdvancedPrivacyProtections() const;

    bool handleContextMenuEvent(const WebCore::PlatformMouseEvent&);
    WebCore::HandleUserInputEventResult handleMouseEvent(const WebMouseEvent&);
    bool handleKeyEvent(const WebKeyboardEvent&);

    NODELETE bool isFocused() const;

    String frameTextForTesting(bool);

    std::optional<std::pair<Ref<WebCore::WebKitJSHandle>, JSHandleInfo>> createAndPrepareToSendJSHandle(WebCore::Node&) const;
    std::optional<std::pair<Ref<WebCore::WebKitJSHandle>, JSHandleInfo>> createAndPrepareToSendJSHandle(WebCore::Node&, InjectedBundleScriptWorld&) const;

    void markAsRemovedInAnotherProcess() { m_wasRemovedInAnotherProcess = true; }
    bool wasRemovedInAnotherProcess() const { return m_wasRemovedInAnotherProcess; }

    void didReceiveMessage(IPC::Connection&, IPC::Decoder&);

    void setAppBadge(const WebCore::SecurityOriginData&, std::optional<uint64_t> badge);

    std::optional<WebCore::ResourceResponse> resourceResponseForURL(const URL&) const;

    void takeSnapshotOfNode(WebCore::JSHandleIdentifier, CompletionHandler<void(std::optional<WebCore::ShareableBitmapHandle>&&)>&&);

    void connectInspector(Inspector::FrontendChannel::ConnectionType);
    void disconnectInspector();
    void sendMessageToInspectorTarget(RefPtr<StringImpl>&& message);

    void requestTextExtraction(WebCore::TextExtraction::Request&&, CompletionHandler<void(WebCore::TextExtraction::Result&&)>&&);
    void handleTextExtractionInteraction(WebCore::TextExtraction::Interaction&&, CompletionHandler<void(bool, String&&, Vector<String>&&, WebCore::FloatRect)>&&);
    void describeTextExtractionInteraction(WebCore::TextExtraction::Interaction&&, CompletionHandler<void(WebCore::TextExtraction::InteractionDescription&&)>&&);
    void takeSnapshotOfExtractedText(WebCore::TextExtraction::ExtractedText&&, CompletionHandler<void(RefPtr<WebCore::TextIndicator>&&)>&&);
    void requestJSHandleForExtractedText(WebCore::TextExtraction::ExtractedText&&, CompletionHandler<void(std::optional<JSHandleInfo>&&)>&&);
    void requestContainerJSHandleForExtractedText(WebCore::TextExtraction::ExtractedText&&, CompletionHandler<void(std::optional<JSHandleInfo>&&)>&&);
    void requestContainerJSHandleForSearchTexts(Vector<String>&&, std::optional<WebCore::NodeIdentifier>&&, CompletionHandler<void(std::optional<JSHandleInfo>&&)>&&);
    void requestContentFrameIdentifierForNode(WebCore::NodeIdentifier, CompletionHandler<void(std::optional<WebCore::FrameIdentifier>&&)>&&);
    void requestJSHandlesForOutOfFlowElements(const ContentWorldData&, CompletionHandler<void(Vector<JSHandleInfo>&&)>&&);
    void findFirstConnectedNode(Vector<WebCore::NodeIdentifier>&&, CompletionHandler<void(std::optional<WebCore::NodeIdentifier>)>&&);

    void getSelectorPathsForNode(JSHandleInfo&&, CompletionHandler<void(Vector<HashSet<String>>&&)>&&);
    void getNodeForSelectorPaths(Vector<HashSet<String>>&&, CompletionHandler<void(std::optional<JSHandleInfo>&&)>&&);

private:
    WebFrame(WebPage&, WebCore::FrameIdentifier);

    IPC::Connection* messageSenderConnection() const final;
    uint64_t messageSenderDestinationID() const final;

    void setLayerHostingContextIdentifier(WebCore::LayerHostingContextIdentifier identifier) { m_layerHostingContextIdentifier = identifier; }
    enum class IsInitialFrameRect : bool { No, Yes };
    void updateLocalFrameRect(WebCore::LocalFrame&, WebCore::IntRect, IsInitialFrameRect);
    IsInitialFrameRect consumeIsInitialFrameRect() { return std::exchange(m_hasAppliedInitialRemoteFrameRect, true) ? IsInitialFrameRect::No : IsInitialFrameRect::Yes; }

    inline WebCore::DocumentLoader* policySourceDocumentLoader() const;

    RefPtr<WebCore::LocalFrame> localFrame();

    void findFocusableElementDescendingIntoRemoteFrame(WebCore::FocusDirection, const WebCore::FocusEventData&, WebCore::ShouldFocusElement, CompletionHandler<void(WebCore::FoundElementInRemoteFrame)>&&);
    void findFocusableElementContinuingFromFrame(WebCore::FocusDirection, WebCore::FrameIdentifier, const WebCore::FocusEventData&, WebCore::ShouldFocusElement, CompletionHandler<void()>&&);
    void scrollRectToVisibleContinuingFromFrame(WebCore::FrameIdentifier, const WebCore::IntRect&, const WebCore::ScrollRectToVisibleOptions&);
    void scrollRectToVisibleContinuingFromFrameAndNotifyWhenScrolled(WebCore::FrameIdentifier, const WebCore::IntRect&, const WebCore::ScrollRectToVisibleOptions&, CompletionHandler<void()>&&);
    void scrollRectToVisibleContinuingFromFrameInternal(WebCore::FrameIdentifier, const WebCore::IntRect&, const WebCore::ScrollRectToVisibleOptions&, CompletionHandlerCallingScope&& didScroll);

    CheckedRef<FrameInspectorTarget> ensureInspectorTarget();

    void setHistoryItemForBackForwardNavigation(const FrameState&);

    WeakPtr<WebCore::Frame> m_coreFrame;
    WeakPtr<WebPage> m_page;
    RefPtr<WebCore::LocalFrame> m_provisionalFrame;

    struct PolicyCheck {
        ForNavigationAction forNavigationAction { ForNavigationAction::No };
        PolicyCheckKind kind { PolicyCheckKind::Navigation };
        Markable<WebCore::ScriptExecutionContextIdentifier> initiatingDocument;
        SingleThreadWeakPtr<WebCore::DocumentLoader> downloadAttributePolicyDocumentLoader;
        WebCore::FramePolicyFunction policyFunction;
    };
    HashMap<PolicyListenerIdentifier, PolicyCheck> m_pendingPolicyChecks;

    bool initiatingDocumentIsStillCurrent(const PolicyCheck&) const;
    bool newerNavigationOwnsDownloadAttributePolicyCheckLoad(const PolicyCheck&) const;

    std::optional<DownloadID> m_policyDownloadID;

    const WebCore::FrameIdentifier m_frameID;
    bool m_wasRemovedInAnotherProcess { false };
    bool m_hasAppliedInitialRemoteFrameRect { false };

#if ENABLE(TWO_PHASE_CLICKS) || ENABLE(UI_SIDE_COMPOSITING)
    std::optional<TransactionID> m_firstLayerTreeTransactionIDAfterDidCommitLoad;
#endif
    std::optional<NavigatingToAppBoundDomain> m_isNavigatingToAppBoundDomain;
    SafeBrowsingCheckOngoing m_isSafeBrowsingCheckOngoing { SafeBrowsingCheckOngoing::No };
    Markable<WebCore::LayerHostingContextIdentifier> m_layerHostingContextIdentifier;
    Markable<WebCore::FrameIdentifier> m_frameIDBeforeProvisionalNavigation;

    const std::unique_ptr<FrameInspectorTarget> m_inspectorTarget;
};

RefPtr<WebCore::ShareableBitmap> shareableBitmapFromImageData(WebCore::ImageData&);
#if ENABLE(OFFSCREEN_CANVAS)
RefPtr<WebCore::ShareableBitmap> shareableBitmapFromOffscreenCanvas(WebCore::OffscreenCanvas&);
#endif

} // namespace WebKit

SPECIALIZE_TYPE_TRAITS_BEGIN(WebKit::WebFrame) \
    static bool isType(const API::Object& object) { return object.type() == API::Object::Type::BundleFrame; } \
SPECIALIZE_TYPE_TRAITS_END()
