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
#include "WebRemoteFrameClient.h"

#include "MessageSenderInlines.h"
#include "RemoteDisplayListRecorderProxy.h"
#include "WebFrameProxyMessages.h"
#include "WebMessagePortChannelProvider.h"
#include <WebCore/SerializedScriptValue.h>
#include "WebPage.h"
#include "WebPageProxyMessages.h"
#include "WebProcess.h"
#include "WebsitePoliciesDataWebProcess.h"
#include <WebCore/AXObjectCache.h>
#include <WebCore/Document.h>
#include <WebCore/DocumentPage.h>
#include <WebCore/FocusControllerTypes.h>
#include <WebCore/FrameInlines.h>
#include <WebCore/FrameLoadRequest.h>
#include <WebCore/FrameTree.h>
#include <WebCore/GraphicsContext.h>
#include <WebCore/HTMLFrameOwnerElement.h>
#include <WebCore/HitTestResult.h>
#include <WebCore/NodeDocument.h>
#include <WebCore/Page.h>
#include <WebCore/PolicyChecker.h>
#include <WebCore/PrivateClickMeasurement.h>
#include <WebCore/RemoteFrame.h>
#include <WebCore/RenderLayer.h>
#include <WebCore/Settings.h>
#include <WebCore/URLKeepingBlobAlive.h>
#include <WebCore/UserGestureIndicator.h>
#include <wtf/Borrow.h>

namespace WebKit {
using namespace WebCore;

WebRemoteFrameClient::WebRemoteFrameClient(Ref<WebFrame>&& frame, ScopeExit<Function<void()>>&& frameInvalidator)
    : WebFrameLoaderClient(WTF::move(frame), WTF::move(frameInvalidator))
{
}

WebRemoteFrameClient::~WebRemoteFrameClient() = default;

void WebRemoteFrameClient::frameDetached()
{
    RefPtr coreFrame = m_frame->coreRemoteFrame();
    if (!coreFrame) {
        ASSERT_NOT_REACHED();
        return;
    }

    RefPtr ownerElement = coreFrame->ownerElement();

    if (RefPtr parent = coreFrame->tree().parent()) {
        coreFrame->tree().detachFromParent();
        parent->tree().removeChild(*coreFrame);
    }
    m_frame->invalidate();

    if (ownerElement)
        protect(ownerElement->document())->checkCompleted();
}

void WebRemoteFrameClient::destroyProvisionalFrame()
{
    m_frame->destroyProvisionalFrame();
}

void WebRemoteFrameClient::stopProvisionalFrameForBackForwardCache()
{
    m_frame->stopProvisionalFrameForBackForwardCache();
}

void WebRemoteFrameClient::frameRectAndZoomDidChange(const FrameRectAndZoom& frameRectAndZoom)
{
    broadcastFrameRectAndZoomToOtherProcesses(frameRectAndZoom);
}

void WebRemoteFrameClient::paintContents(GraphicsContext& context, const IntRect& rect)
{
    RefPtr page = m_frame->page();
    if (!page)
        return;
    page->paintRemoteFrameContents(m_frame->frameID(), rect, context);
}

static void sendPostMessageToRemote(WebPage& page, FrameIdentifier source, const SecurityOriginData& sourceOrigin, FrameIdentifier target, const std::optional<SecurityOriginData>& targetOrigin, const MessageWithMessagePorts& message, const std::optional<WebCore::UserGestureTokenData>& userGestureToken, const Vector<Vector<RemoteMessageCallFrame>>& senderStackTrace)
{
    RefPtr serializedValue = message.message;
    if (!serializedValue || !serializedValue->hasBlobURLs()) {
        page.send(Messages::WebPageProxy::PostMessageToRemote(source, sourceOrigin, target, targetOrigin, message, userGestureToken, senderStackTrace));
        return;
    }

    page.sendWithAsyncReply(Messages::WebPageProxy::PostMessageToRemoteAndNotifyWhenDispatched(source, sourceOrigin, target, targetOrigin, message, userGestureToken, senderStackTrace), [blobHandles = serializedValue->blobHandles()] { });
}

void WebRemoteFrameClient::postMessageToRemote(FrameIdentifier source, const SecurityOriginData& sourceOrigin, FrameIdentifier target, std::optional<SecurityOriginData> targetOrigin, const MessageWithMessagePorts& message, const std::optional<WebCore::UserGestureTokenData>& userGestureToken, Vector<Vector<RemoteMessageCallFrame>>&& senderStackTrace)
{
    for (auto& port : borrow(message.transferredPorts))
        WebMessagePortChannelProvider::singleton().messagePortSentToRemote(port.first);

    if (RefPtr serializedValue = message.message)
        serializedValue->sinkBuffersIntoTransferHandles();

    RefPtr page = m_frame->page();
    if (!page)
        return;

    if (message.transferredPorts.isEmpty() && (!m_pendingPostMessages || m_pendingPostMessages->isEmpty())) {
        sendPostMessageToRemote(*page, source, sourceOrigin, target, targetOrigin, message, userGestureToken, senderStackTrace);
        return;
    }

    if (!m_pendingPostMessages)
        lazyInitialize(m_pendingPostMessages, PendingPostMessages::create());

    RefPtr pendingPostMessages = m_pendingPostMessages;
    pendingPostMessages->append(PendingPostMessages::PendingPostMessage { source, sourceOrigin, target, targetOrigin, message, userGestureToken, WTF::move(senderStackTrace), { } });

    if (message.transferredPorts.isEmpty())
        return;

    WebMessagePortChannelProvider::singleton().ensureMessagePortCreatedWithRoundtrip([pendingPostMessages, page] {
        const Vector messagesToSend = pendingPostMessages->takeMessagesThroughNextPortTransfer();
        for (auto& pendingPostMessage : messagesToSend)
            sendPostMessageToRemote(*page, pendingPostMessage.source, pendingPostMessage.sourceOrigin, pendingPostMessage.target, pendingPostMessage.targetOrigin, pendingPostMessage.message, pendingPostMessage.userGestureToken, pendingPostMessage.senderStackTrace);
    });
}

void WebRemoteFrameClient::changeLocation(FrameLoadRequest&& request, std::optional<PrivateClickMeasurement>&& privateClickMeasurement)
{
    if (RefPtr page = protect(request.requester())->page())
        request.resourceRequest().setIsAppInitiated(page->topDocumentLastNavigationWasAppInitiated());

    NavigationAction action(request);
    // Private Click Measurement parsed in this process for a cross-process main-frame navigation
    // (e.g. <a target="_top"> in a cross-origin iframe) is passed in explicitly; attach it to the
    // NavigationAction so it is sent to the UI process in the NavigationActionData.
    if (privateClickMeasurement)
        action.setPrivateClickMeasurement(WTF::move(*privateClickMeasurement));
    // FIXME: action.request and request are probably duplicate information. <rdar://116203126>
    // FIXME: Get more parameters correct and add tests for each one. <rdar://116203354>
    dispatchDecidePolicyForNavigationAction(action, action.originalRequest(), ResourceResponse(), nullptr, { }, { }, { }, { }, NavigationUpgradeToHTTPSBehavior::BasedOnPolicy, { }, PolicyDecisionMode::Asynchronous, [protectedFrame = Ref { m_frame }, request = WTF::move(request)] (PolicyAction policyAction) mutable {
        // WebPage::loadRequest will make this load happen if needed.
        // FIXME: What if PolicyAction::Ignore is sent. Is everything in the right state? We probably need to make sure the load event still happens on the parent frame. <rdar://116203453>
    });
}

String WebRemoteFrameClient::renderTreeAsText(size_t baseIndent, OptionSet<RenderAsTextFlag> behavior)
{
    RefPtr page = m_frame->page();
    if (!page)
        return "Test Error - Missing page\n"_s;
    auto sendResult = page->sendSync(Messages::WebPageProxy::RenderTreeAsTextForTesting(m_frame->frameID(), baseIndent, behavior), IPC::Timeout::infinity(), IPC::SendSyncOption::MaintainOrderingWithAsyncMessages);
    if (!sendResult.succeeded())
        return "Test Error - sending WebPageProxy::RenderTreeAsTextForTesting failed\n"_s;
    auto [result] = sendResult.takeReply();
    return result;
}

String WebRemoteFrameClient::layerTreeAsText(size_t baseIndent, OptionSet<LayerTreeAsTextOptions> options)
{
    RefPtr page = m_frame->page();
    if (!page)
        return "Test Error - Missing page\n"_s;
    options.add(LayerTreeAsTextOptions::IncludeRootLayers);
    auto sendResult = page->sendSync(Messages::WebPageProxy::LayerTreeAsTextForTesting(m_frame->frameID(), baseIndent, options));
    if (!sendResult.succeeded())
        return "Test Error - sending WebPageProxy::LayerTreeAsTextForTesting failed\n"_s;
    auto [result] = sendResult.takeReply();
    return result;
}

void WebRemoteFrameClient::unbindRemoteAccessibilityFrames(int processIdentifier)
{
#if PLATFORM(COCOA)
    // Make sure AppKit system knows about our remote UI process status now.
    if (RefPtr page = m_frame->page())
        page->accessibilityManageRemoteElementStatus(false, processIdentifier);
#else
    UNUSED_PARAM(processIdentifier);
#endif
}

void WebRemoteFrameClient::updateRemoteFrameOffsetInMainFrame(WebCore::FrameIdentifier frameID, WebCore::IntPoint offset)
{
    if (RefPtr page = m_frame->page())
        page->send(Messages::WebPageProxy::UpdateRemoteFrameOffsetInMainFrame(frameID, offset));
}

#if ENABLE(ACCESSIBILITY_LOCAL_FRAME)
void WebRemoteFrameClient::updateRemoteFrameAccessibilityInheritedState(WebCore::FrameIdentifier frameID, const WebCore::InheritedFrameState& state)
{
    if (RefPtr page = m_frame->page())
        page->send(Messages::WebPageProxy::UpdateRemoteFrameAccessibilityInheritedState(frameID, state));
}
#endif

void WebRemoteFrameClient::bindRemoteAccessibilityFrames(int processIdentifier, WebCore::FrameIdentifier frameID, WebCore::AccessibilityRemoteToken dataToken, CompletionHandler<void(AccessibilityRemoteToken, int)>&& completionHandler)
{
    RefPtr page = m_frame->page();
    if (!page) {
        completionHandler({ }, 0);
        return;
    }

    auto sendResult = page->sendSync(Messages::WebPageProxy::BindRemoteAccessibilityFrames(processIdentifier, frameID, dataToken));
    if (!sendResult.succeeded()) {
        completionHandler({ }, 0);
        return;
    }

    auto [resultToken, processIdentifierResult] = sendResult.takeReply();

#if PLATFORM(MAC)
    // Make sure AppKit system knows about our remote UI process status now.
    page->accessibilityManageRemoteElementStatus(true, processIdentifierResult);
#endif
    completionHandler(resultToken, processIdentifierResult);
}

void WebRemoteFrameClient::closePage()
{
    if (RefPtr page = m_frame->page())
        page->sendClose();
}

void WebRemoteFrameClient::focus(bool allowWindowFocus)
{
    if (RefPtr page = m_frame->page()) {
        auto tokenIdentifier = WebProcess::singleton().userGestureTokenIdentifier(page->identifier(), UserGestureIndicator::currentUserGesture());
        page->send(Messages::WebPageProxy::FocusRemoteFrame(m_frame->frameID(), allowWindowFocus, tokenIdentifier));
    }
}

void WebRemoteFrameClient::unfocus()
{
    if (RefPtr page = m_frame->page())
        page->send(Messages::WebPageProxy::SetFocus(false, std::nullopt));
}

void WebRemoteFrameClient::dispatchDecidePolicyForNavigationAction(const NavigationAction& navigationAction, const ResourceRequest& request, const ResourceResponse& redirectResponse,
    FormState* formState, const String& clientRedirectSourceForHistory, std::optional<WebCore::NavigationIdentifier> navigationID, std::optional<HitTestResult>&& hitTestResult, bool hasOpener, NavigationUpgradeToHTTPSBehavior navigationUpgradeToHTTPSBehavior, SandboxFlags sandboxFlags, PolicyDecisionMode policyDecisionMode, FramePolicyFunction&& function)
{
    WebFrameLoaderClient::dispatchDecidePolicyForNavigationAction(navigationAction, request, redirectResponse, formState, clientRedirectSourceForHistory, navigationID, WTF::move(hitTestResult), hasOpener, navigationUpgradeToHTTPSBehavior, sandboxFlags, policyDecisionMode, WTF::move(function));
}

void WebRemoteFrameClient::updateSandboxFlags(WebCore::SandboxFlags sandboxFlags)
{
    WebFrameLoaderClient::updateSandboxFlags(sandboxFlags);
}

void WebRemoteFrameClient::updateOpener(std::optional<WebCore::FrameIdentifier> newOpener)
{
    WebFrameLoaderClient::updateOpener(newOpener);
}

void WebRemoteFrameClient::setPrinting(bool printing, FloatSize pageSize, FloatSize originalPageSize, float maximumShrinkRatio, AdjustViewSize adjustViewSize)
{
    WebFrameLoaderClient::setPrinting(printing, pageSize, originalPageSize, maximumShrinkRatio, adjustViewSize);
}

void WebRemoteFrameClient::broadcastFrameTreeSyncDataToOtherProcesses(FrameTreeSyncSerializationData&& data)
{
    WebFrameLoaderClient::broadcastFrameTreeSyncDataToOtherProcesses(WTF::move(data));
}

void WebRemoteFrameClient::didNotifyUserActivation(MonotonicTime activationTime, std::optional<WebCore::UserGestureTokenIdentifier> forcedActivationToken)
{
    WebFrameLoaderClient::didNotifyUserActivation(activationTime, forcedActivationToken);
}

void WebRemoteFrameClient::didConsumeUserActivation()
{
    WebFrameLoaderClient::didConsumeUserActivation();
}

void WebRemoteFrameClient::applyWebsitePolicies(WebsitePoliciesData&& websitePolicies)
{
    RefPtr coreFrame = m_frame->coreRemoteFrame();
    if (!coreFrame) {
        ASSERT_NOT_REACHED();
        return;
    }

    if (coreFrame->isMainFrame())
        applyWebsitePoliciesToSettings(websitePolicies, coreFrame->settings());

    coreFrame->setCustomUserAgent(WTF::move(websitePolicies.customUserAgent));
    coreFrame->setCustomUserAgentAsSiteSpecificQuirks(WTF::move(websitePolicies.customUserAgentAsSiteSpecificQuirks));
    coreFrame->setAdvancedPrivacyProtections(websitePolicies.advancedPrivacyProtections);
    coreFrame->setAllowPrivacyProxy(websitePolicies.allowPrivacyProxy);
    coreFrame->setCustomNavigatorPlatform(WTF::move(websitePolicies.customNavigatorPlatform));
    coreFrame->setAutoplayPolicy(core(websitePolicies.autoplayPolicy));
    coreFrame->setColorSchemePreference(websitePolicies.colorSchemePreference);
    coreFrame->setContentExtensionEnablement(WTF::move(websitePolicies.contentExtensionEnablement));
}

void WebRemoteFrameClient::updateScrollingMode(ScrollbarMode scrollingMode)
{
    if (RefPtr page = m_frame->page())
        page->send(Messages::WebPageProxy::UpdateScrollingMode(m_frame->frameID(), scrollingMode));
}

void WebRemoteFrameClient::reportMixedContentViolation(bool blocked, const URL& target)
{
    if (RefPtr page = m_frame->page())
        page->send(Messages::WebPageProxy::ReportMixedContentViolation(m_frame->frameID(), blocked, target));
}

void WebRemoteFrameClient::addResourceTimingFromChild(WebCore::FrameIdentifier childFrameID, WebCore::ResourceTiming&& resourceTiming)
{
    if (RefPtr page = m_frame->page())
        page->send(Messages::WebPageProxy::AddResourceTimingFromSubframe(childFrameID, WTF::move(resourceTiming)));
}

void WebRemoteFrameClient::findFocusableElementDescendingIntoRemoteFrame(WebCore::FocusDirection direction, const WebCore::FocusEventData& focusEventData, WebCore::ShouldFocusElement shouldFocusElement, CompletionHandler<void(WebCore::FoundElementInRemoteFrame)>&& completionHandler)
{
    m_frame->sendWithAsyncReply(Messages::WebFrameProxy::FindFocusableElementDescendingIntoRemoteFrame(direction, focusEventData, shouldFocusElement), WTF::move(completionHandler));
}

void WebRemoteFrameClient::findFocusableElementContinuingFromFrame(WebCore::FocusDirection direction, WebCore::FrameIdentifier frameID, const WebCore::FocusEventData& focusEventData, WebCore::ShouldFocusElement shouldFocusElement)
{
    m_frame->send(Messages::WebFrameProxy::FindFocusableElementContinuingFromFrame(direction, frameID, focusEventData, shouldFocusElement));
}

void WebRemoteFrameClient::scrollRectToVisibleContinuingFromFrame(WebCore::FrameIdentifier childFrameID, const WebCore::IntRect& rectInChildFrameView, const WebCore::ScrollRectToVisibleOptions& options)
{
    RefPtr page { m_frame->page() };
    if (RefPtr callbackAggregator = page ? page->remoteParentScrollCallbackAggregator() : nullptr) {
        m_frame->sendWithAsyncReply(Messages::WebFrameProxy::ScrollRectToVisibleContinuingFromFrameAndNotifyWhenScrolled(childFrameID, rectInChildFrameView, options), [callbackAggregator = WTF::move(callbackAggregator)] { });
        return;
    }
    m_frame->send(Messages::WebFrameProxy::ScrollRectToVisibleContinuingFromFrame(childFrameID, rectInChildFrameView, options));
}

void WebRemoteFrameClient::dispatchCrossOriginBeforeUnloadCheck(const WebCore::SecurityOriginData& navigatingFrameOrigin)
{
    if (RefPtr page = m_frame->page())
        page->send(Messages::WebPageProxy::DispatchCrossOriginBeforeUnloadCheckForFrame(m_frame->frameID(), navigatingFrameOrigin));
}

void WebRemoteFrameClient::dispatchEnqueueHistoryTraversalDelta(int delta)
{
    if (RefPtr page = m_frame->page())
        page->send(Messages::WebPageProxy::EnqueueHistoryTraversalDelta(delta));
}

void WebRemoteFrameClient::stopAllLoaders(WebCore::ClearProvisionalItem clearProvisionalItem)
{
    m_frame->send(Messages::WebFrameProxy::StopAllLoadersFromParentFrame(clearProvisionalItem));
}

void WebRemoteFrameClient::disposeOfForwardNavigationEntriesInParents(WebCore::FrameIdentifier navigatedFrameID, WebCore::BackForwardItemIdentifier itemID)
{
    m_frame->send(Messages::WebFrameProxy::DisposeOfForwardNavigationEntriesInParents(navigatedFrameID, itemID));
}

}
