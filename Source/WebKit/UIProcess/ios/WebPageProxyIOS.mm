/*
 * Copyright (C) 2012-2025 Apple Inc. All rights reserved.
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
#import "WebPageProxy.h"

#if PLATFORM(IOS_FAMILY)

#import "APINavigationAction.h"
#import "APIPageConfiguration.h"
#import "APIUIClient.h"
#import "APIWebsitePolicies.h"
#import "BrowsingContextGroup.h"
#import "Connection.h"
#import "DocumentEditingContext.h"
#import "DragInitiationResult.h"
#import "DrawingAreaProxy.h"
#import "EditingRange.h"
#import "GPUProcessMessages.h"
#import "GlobalFindInPageState.h"
#import "InteractionInformationAtPosition.h"
#import "KeyEventInterpretationContext.h"
#import "Logging.h"
#import "MessageSenderInlines.h"
#import "NativeWebKeyboardEvent.h"
#import "NavigationState.h"
#import "PDFDisplayMode.h"
#import "PDFPluginIdentifier.h"
#import "PageClient.h"
#import "PaymentAuthorizationController.h"
#import "PendingSnapshotDrawing.h"
#import "PrintInfo.h"
#import "ProvisionalPageProxy.h"
#import "RemoteLayerTreeCommitBundle.h"
#import "RemoteLayerTreeHost.h"
#import "RemoteLayerTreeNode.h"
#import "RemoteLayerTreeTransaction.h"
#import "RemotePageProxy.h"
#import "RemoteScrollingCoordinatorProxy.h"
#import "RevealItem.h"
#import "TapHandlingResult.h"
#import "UIKitSPI.h"
#import "UserData.h"
#import "VideoPresentationManagerProxy.h"
#import "WKMouseDeviceObserver.h"
#import "WebAuthenticatorCoordinatorProxy.h"
#import "WebAutocorrectionContext.h"
#import "WebAutocorrectionData.h"
#import "WebFrameProxy.h"
#import "WebPage.h"
#import "WebPageMessages.h"
#import "WebPageProxyInternals.h"
#import "WebPageProxyMessages.h"
#import "WebProcessMessages.h"
#import "WebProcessPool.h"
#import "WebProcessProxy.h"
#import "WebScreenOrientationManagerProxy.h"
#import <WebCore/AXObjectCache.h>
#import <WebCore/LocalFrameView.h>
#import <WebCore/NodeIdentifier.h>
#import <WebCore/NotImplemented.h>
#import <WebCore/PlatformScreen.h>
#import <WebCore/Quirks.h>
#import <WebCore/RemoteUserInputEventData.h>
#import <WebCore/ShareableResource.h>
#import <WebCore/SharedBuffer.h>
#import <WebCore/UserAgent.h>
#import <WebCore/ValidationBubble.h>
#import <pal/spi/ios/MobileGestaltSPI.h>
#import <pal/system/ios/UserInterfaceIdiom.h>
#import <wtf/Box.h>
#import <wtf/RuntimeApplicationChecks.h>
#import <wtf/cocoa/Entitlements.h>
#import <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#import <wtf/cocoa/SpanCocoa.h>
#import <wtf/cocoa/VectorCocoa.h>
#import <wtf/text/TextStream.h>

#if USE(QUICK_LOOK)
#import "APILoaderClient.h"
#import "APINavigationClient.h"
#import <wtf/text/WTFString.h>
#endif

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
#import "VolumetricSceneContentContext.h"
#endif

#import <WebCore/MediaAccessibilitySoftLink.h>

#define WEBPAGEPROXY_RELEASE_LOG(channel, fmt, ...) RELEASE_LOG(channel, "%p - [pageProxyID=%llu, webPageID=%llu, PID=%i] WebPageProxy::" fmt, this, identifier().toUInt64(), webPageIDInMainFrameProcess().toUInt64(), m_legacyMainFrameProcess->processID(), ##__VA_ARGS__)
#define WEBPAGEPROXY_RELEASE_LOG_ERROR(channel, fmt, ...) RELEASE_LOG_ERROR(channel, "%p - [pageProxyID=%llu, webPageID=%llu, PID=%i] WebPageProxy::" fmt, this, identifier().toUInt64(), webPageIDInMainFrameProcess().toUInt64(), m_legacyMainFrameProcess->processID(), ##__VA_ARGS__)

#if PLATFORM(VISION)
static constexpr CGFloat kTargetFullscreenAspectRatio = 1.7778;
#endif

namespace WebKit {
using namespace WebCore;

void WebPageProxy::platformInitialize()
{
}

String WebPageProxy::userAgentForURL(const URL&)
{
    return userAgent();
}

String WebPageProxy::standardUserAgent(const String& applicationNameForUserAgent)
{
    return standardUserAgentWithApplicationName(applicationNameForUserAgent);
}

void WebPageProxy::getIsSpeaking(CompletionHandler<void(bool)>&& completionHandler)
{
    notImplemented();
    completionHandler(false);
}

void WebPageProxy::speak(const String&)
{
    notImplemented();
}

void WebPageProxy::stopSpeaking()
{
    notImplemented();
}

void WebPageProxy::searchTheWeb(const String&)
{
    notImplemented();
}

void WebPageProxy::windowAndViewFramesChanged(const FloatRect&, const FloatPoint&)
{
    notImplemented();
}

void WebPageProxy::updateMouseEventTargetAfterWindowAndViewFramesChanged()
{
    notImplemented();
}

String WebPageProxy::stringSelectionForPasteboard()
{
    notImplemented();
    return String();
}

RefPtr<WebCore::SharedBuffer> WebPageProxy::dataSelectionForPasteboard(const String&)
{
    notImplemented();
    return nullptr;
}

bool WebPageProxy::readSelectionFromPasteboard(const String&)
{
    notImplemented();
    return false;
}

void WebPageProxy::requestFocusedElementInformation(CompletionHandler<void(const std::optional<FocusedElementInformation>&)>&& callback)
{
    if (!hasRunningProcess())
        return callback({ });

    sendWithAsyncReplyToFocusedOrMainFrameProcess(Messages::WebPage::RequestFocusedElementInformation(), Messages::WebPage::RequestFocusedElementInformation::Reply { WTF::move(callback) });
}

void WebPageProxy::updateStringForFind(const String& string)
{
    if (!hasRunningProcess())
        return;

    WebKit::updateStringForFind(string);
}

void WebPageProxy::scrollingNodeScrollViewWillStartPanGesture(ScrollingNodeID nodeID)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->scrollingNodeScrollViewWillStartPanGesture(nodeID);
}

void WebPageProxy::scrollingNodeScrollWillStartScroll(std::optional<ScrollingNodeID> nodeID)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->scrollingNodeScrollWillStartScroll(nodeID);
}

void WebPageProxy::scrollingNodeScrollDidEndScroll(std::optional<ScrollingNodeID> nodeID)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->scrollingNodeScrollDidEndScroll(nodeID);
}

void WebPageProxy::dynamicViewportSizeUpdate(const DynamicViewportSizeUpdate& target)
{
    if (!hasRunningProcess())
        return;
    hideValidationMessage();
    internals().viewportConfigurationViewLayoutSize = target.viewLayoutSize;
    internals().defaultUnobscuredSize = target.maximumUnobscuredSize;
    internals().minimumUnobscuredSize = target.minimumUnobscuredSize;
    internals().maximumUnobscuredSize = target.maximumUnobscuredSize;
    protect(m_legacyMainFrameProcess)->send(Messages::WebPage::DynamicViewportSizeUpdate(target), webPageIDInMainFrameProcess());
    updateUnobscuredSafeAreaInsets(target.unobscuredSafeAreaInsets);
    setDeviceOrientation(target.deviceOrientation);
}

void WebPageProxy::updateUnobscuredSafeAreaInsets(const FloatBoxExtent& insets)
{
    if (internals().unobscuredSafeAreaInsets == insets)
        return;

    internals().unobscuredSafeAreaInsets = insets;

    if (!hasRunningProcess())
        return;

    forEachWebContentProcess([&](auto& process, auto pageID) {
        process.send(Messages::WebPage::SetUnobscuredSafeAreaInsets(insets), pageID);
    });
}

void WebPageProxy::setViewportConfigurationViewLayoutSize(const WebCore::FloatSize& size, double layoutSizeScaleFactorFromClient, double minimumEffectiveDeviceWidth)
{
    internals().viewportConfigurationViewLayoutSize = size;
    m_viewportConfigurationLayoutSizeScaleFactorFromClient = layoutSizeScaleFactorFromClient;
    m_viewportConfigurationMinimumEffectiveDeviceWidth = minimumEffectiveDeviceWidth;

    if (m_provisionalPage)
        m_provisionalPage->send(Messages::WebPage::SetViewportConfigurationViewLayoutSize(size, layoutSizeScaleFactorFromClient, minimumEffectiveDeviceWidth));
    if (hasRunningProcess())
        protect(m_legacyMainFrameProcess)->send(Messages::WebPage::SetViewportConfigurationViewLayoutSize(size, layoutSizeScaleFactorFromClient, minimumEffectiveDeviceWidth), webPageIDInMainFrameProcess());
}

void WebPageProxy::setSceneIdentifier(String&& sceneIdentifier)
{
    if (hasRunningProcess())
        protect(m_legacyMainFrameProcess)->send(Messages::WebPage::SetSceneIdentifier(WTF::move(sceneIdentifier)), webPageIDInMainFrameProcess());
}

void WebPageProxy::setForceAlwaysUserScalable(bool userScalable)
{
    if (m_forceAlwaysUserScalable == userScalable)
        return;
    m_forceAlwaysUserScalable = userScalable;

    if (hasRunningProcess())
        protect(m_legacyMainFrameProcess)->send(Messages::WebPage::SetForceAlwaysUserScalable(userScalable), webPageIDInMainFrameProcess());
}

WebCore::ScreenOrientationType WebPageProxy::toScreenOrientationType(IntDegrees angle)
{
    if (angle == -90)
        return WebCore::ScreenOrientationType::LandscapeSecondary;
    if (angle == 180)
        return WebCore::ScreenOrientationType::PortraitSecondary;
    if (angle == 90)
        return WebCore::ScreenOrientationType::LandscapePrimary;
    return WebCore::ScreenOrientationType::PortraitPrimary;
}

void WebPageProxy::setDeviceOrientation(IntDegrees deviceOrientation)
{
    if (deviceOrientation == m_deviceOrientation)
        return;

    m_deviceOrientation = deviceOrientation;
    auto orientation = toScreenOrientationType(deviceOrientation);

    // Update screen orientation for main page and all remote pages (site-isolated iframes)
    if (m_screenOrientationManager)
        protect(m_screenOrientationManager)->setCurrentOrientation(orientation);

    protect(browsingContextGroup())->forEachRemotePage(*this, [orientation](auto& remotePageProxy) {
        remotePageProxy.setCurrentOrientation(orientation);
    });

    // Update device orientation for all web processes
    forEachWebContentProcessIncludingProvisionalPage([deviceOrientation](auto& process, auto pageID) {
        process.send(Messages::WebPage::SetDeviceOrientation(deviceOrientation), pageID);
    });
}

void WebPageProxy::setOverrideViewportArguments(const std::optional<ViewportArguments>& viewportArguments)
{
    if (viewportArguments == internals().overrideViewportArguments)
        return;
    internals().overrideViewportArguments = viewportArguments;
    if (hasRunningProcess())
        protect(m_legacyMainFrameProcess)->send(Messages::WebPage::SetOverrideViewportArguments(viewportArguments), webPageIDInMainFrameProcess());
}

void WebPageProxy::willInsertFinalDictationResult()
{
    sendToFocusedOrMainFrameProcess(Messages::WebPage::WillInsertFinalDictationResult());
}

void WebPageProxy::didInsertFinalDictationResult()
{
    sendToFocusedOrMainFrameProcess(Messages::WebPage::DidInsertFinalDictationResult());
}

void WebPageProxy::replaceDictatedText(const String& oldText, const String& newText)
{
    RefPtr frame = focusedOrMainFrame();
    if (!frame)
        return;
    sendToProcessContainingFrame(frame->frameID(), Messages::WebPage::ReplaceDictatedText(oldText, newText));
}

void WebPageProxy::replaceSelectedText(const String& oldText, const String& newText)
{
    sendToFocusedOrMainFrameProcess(Messages::WebPage::ReplaceSelectedText(oldText, newText));
}

void WebPageProxy::requestAutocorrectionData(const String& textForAutocorrection, CompletionHandler<void(WebAutocorrectionData)>&& callback)
{
    if (!hasRunningProcess()) {
        callback({ });
        return;
    }
    sendWithAsyncReplyToFocusedOrMainFrameProcess(Messages::WebPage::RequestAutocorrectionData(textForAutocorrection), Messages::WebPage::RequestAutocorrectionData::Reply { WTF::move(callback) });
}

void WebPageProxy::applyAutocorrection(const String& correction, const String& originalText, bool isCandidate, CompletionHandler<void(String&&)>&& callback)
{
    auto targetFrameID = focusedOrMainFrame() ? std::optional(focusedOrMainFrame()->frameID()) : std::nullopt;
    sendWithAsyncReplyToProcessContainingFrame(targetFrameID, Messages::WebPage::ApplyAutocorrection(correction, originalText, isCandidate), WTF::move(callback));
}

bool WebPageProxy::applyAutocorrection(const String& correction, const String& originalText, bool isCandidate)
{
    if (m_isCallingCreateNewPage) {
        // Force async IPC here to avoid a deadlock.
        applyAutocorrection(correction, originalText, isCandidate, [](auto&&) { });
        return true;
    }

    auto targetFrameID = focusedOrMainFrame() ? std::optional(focusedOrMainFrame()->frameID()) : std::nullopt;
    auto sendSync = sendSyncToProcessContainingFrame(targetFrameID, Messages::WebPage::SyncApplyAutocorrection(correction, originalText, isCandidate), Seconds::infinity());
    auto [autocorrectionApplied] = sendSync.takeReplyOr(false);
    return autocorrectionApplied;
}

void WebPageProxy::selectPositionAtBoundaryWithDirection(std::optional<WebCore::FrameIdentifier> frameID, const WebCore::IntPoint point, WebCore::TextGranularity granularity, WebCore::SelectionDirection direction, bool isInteractingWithFocusedElement, CompletionHandler<void()>&& callbackFunction)
{
    if (!hasRunningProcess()) {
        callbackFunction();
        return;
    }

    Ref process = processContainingFrame(frameID);
    auto backgroundActivity = protect(process->throttler())->backgroundActivity("WebPageProxy::selectPositionAtBoundaryWithDirection"_s);
    sendWithAsyncReplyToProcessContainingFrame(frameID, Messages::WebPage::SelectPositionAtBoundaryWithDirection(frameID, point, granularity, direction, isInteractingWithFocusedElement), ReplyWithConnection<Messages::WebPage::SelectPositionAtBoundaryWithDirection> { [weakThis = WeakPtr { *this }, frameID, granularity, direction, isInteractingWithFocusedElement, callbackFunction = WTF::move(callbackFunction), backgroundActivity = WTF::move(backgroundActivity)](IPC::Connection* connection, std::optional<WebCore::RemoteUserInputEventData> remoteUserInputEventData) mutable {
        RefPtr protectedThis = weakThis.get();
        if (RefPtr targetFrame = protectedThis && remoteUserInputEventData ? protectedThis->frameForRemoteUserInputEventRedispatch(connection, frameID, remoteUserInputEventData->targetFrameID) : nullptr) {
            // The gesture landed on a cross-origin frame; re-dispatch it into that frame's process.
            protectedThis->selectPositionAtBoundaryWithDirection(targetFrame->frameID(), roundedIntPoint(FloatPoint { remoteUserInputEventData->transformedPoint }), granularity, direction, isInteractingWithFocusedElement, WTF::move(callbackFunction));
            return;
        }
        callbackFunction();
    } });
}

void WebPageProxy::moveSelectionAtBoundaryWithDirection(WebCore::TextGranularity granularity, WebCore::SelectionDirection direction, CompletionHandler<void()>&& callbackFunction)
{
    if (!hasRunningProcess()) {
        callbackFunction();
        return;
    }

    RefPtr frame = focusedOrMainFrame();
    Ref process = processContainingFrame(frame ? std::optional(frame->frameID()) : std::nullopt);
    auto backgroundActivity = protect(process->throttler())->backgroundActivity("WebPageProxy::moveSelectionAtBoundaryWithDirection"_s);
    sendWithAsyncReplyToFocusedOrMainFrameProcess(Messages::WebPage::MoveSelectionAtBoundaryWithDirection(granularity, direction), Messages::WebPage::MoveSelectionAtBoundaryWithDirection::Reply { [callbackFunction = WTF::move(callbackFunction), backgroundActivity = WTF::move(backgroundActivity)] () mutable {
        callbackFunction();
    } });
}

void WebPageProxy::beginSelectionInDirection(WebCore::SelectionDirection direction, CompletionHandler<void(bool)>&& callback)
{
    sendWithAsyncReplyToFocusedOrMainFrameProcess(Messages::WebPage::BeginSelectionInDirection(direction), WTF::move(callback));
}

#if ENABLE(REVEAL)
void WebPageProxy::requestRVItemInCurrentSelectedRange(CompletionHandler<void(const WebKit::RevealItem&)>&& callbackFunction)
{
    if (!hasRunningProcess())
        return callbackFunction(RevealItem());

    sendWithAsyncReplyToFocusedOrMainFrameProcess(Messages::WebPage::RequestRVItemInCurrentSelectedRange(), Messages::WebPage::RequestRVItemInCurrentSelectedRange::Reply { WTF::move(callbackFunction) });
}

void WebPageProxy::prepareSelectionForContextMenuWithLocationInView(std::optional<WebCore::FrameIdentifier> frameID, IntPoint point, CompletionHandler<void(bool, const RevealItem&)>&& callbackFunction)
{
    if (!hasRunningProcess())
        return callbackFunction(false, RevealItem());

    dispatchAfterCurrentContextMenuEvent([weakThis = WeakPtr { *this }, frameID, point, callbackFunction = WTF::move(callbackFunction)] (bool handled) mutable {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis || handled) {
            callbackFunction(false, RevealItem());
            return;
        }

        protectedThis->sendWithAsyncReplyToProcessContainingFrame(frameID, Messages::WebPage::PrepareSelectionForContextMenuWithLocationInView(frameID, point), ReplyWithConnection<Messages::WebPage::PrepareSelectionForContextMenuWithLocationInView> { [weakThis = WTF::move(weakThis), frameID, callbackFunction = WTF::move(callbackFunction)](IPC::Connection* connection, auto&& reply) mutable {
            WTF::switchOn(WTF::move(reply), [&](PrepareSelectionForContextMenuResult&& result) {
                callbackFunction(result.shouldShowMenu, result.item);
            }, [&](WebCore::RemoteUserInputEventData&& remoteUserInputEventData) {
                RefPtr protectedThis = weakThis.get();
                RefPtr targetFrame = protectedThis ? protectedThis->frameForRemoteUserInputEventRedispatch(connection, frameID, remoteUserInputEventData.targetFrameID) : nullptr;
                if (!targetFrame)
                    return callbackFunction(false, RevealItem());
                protectedThis->prepareSelectionForContextMenuWithLocationInView(targetFrame->frameID(), roundedIntPoint(FloatPoint { remoteUserInputEventData.transformedPoint }), WTF::move(callbackFunction));
            });
        } });
    });
}
#endif

void WebPageProxy::requestAutocorrectionContext()
{
    sendToFocusedOrMainFrameProcess(Messages::WebPage::HandleAutocorrectionContextRequest());
}

bool WebPageProxy::requestAutocorrectionContextAndWaitForReply(Seconds timeout)
{
    // The focused frame's process answers with a separate HandleAutocorrectionContext message, so wait on that
    // process's connection, for its page, rather than the main frame's.
    RefPtr frame = focusedOrMainFrame();
    auto frameID = frame ? std::optional(frame->frameID()) : std::nullopt;
    Ref process = processContainingFrame(frameID);
    if (!process->hasConnection())
        return false;

    auto pageID = webPageIDInProcessForFrame(frameID);
    process->send(Messages::WebPage::HandleAutocorrectionContextRequest(), pageID);
    auto error = protect(process->connection())->waitForAndDispatchImmediately<Messages::WebPageProxy::HandleAutocorrectionContext>(pageID, timeout, IPC::WaitForOption::DispatchIncomingSyncMessagesWhileWaiting);
    if (error == IPC::Error::NoError)
        return true;

    WEBPAGEPROXY_RELEASE_LOG_ERROR(TextInput, "requestAutocorrectionContextAndWaitForReply: %" PUBLIC_LOG_STRING " waiting for process %d, webPageID %llu, frameID %llu, isMainFrame %d, hasFocusedFrame %d, focused element process %llu", IPC::errorAsString(error), process->processID(), pageID.toUInt64(), frameID ? frameID->toUInt64() : 0, frame && frame->isMainFrame(), !!m_focusedFrame, m_focusedElementProcessID ? m_focusedElementProcessID->toUInt64() : 0);
    return false;
}

void WebPageProxy::handleAutocorrectionContext(const WebAutocorrectionContext& context)
{
    RefPtr frame = focusedOrMainFrame();
    if (context.frameID != (frame ? std::optional(frame->frameID()) : std::nullopt)) {
        WEBPAGEPROXY_RELEASE_LOG(TextInput, "handleAutocorrectionContext: ignoring context for frameID %llu, focused or main frameID is %llu", context.frameID ? context.frameID->toUInt64() : 0, frame ? frame->frameID().toUInt64() : 0);
        return;
    }

    if (RefPtr pageClient = this->pageClient())
        pageClient->handleAutocorrectionContext(context);
}

void WebPageProxy::clearSelectionAfterTappingSelectionHighlightIfNeeded(WebCore::FloatPoint location)
{
    if (hasRunningProcess())
        sendToFocusedOrMainFrameProcess(Messages::WebPage::ClearSelectionAfterTappingSelectionHighlightIfNeeded(location));
}

void WebPageProxy::getSelectionContext(CompletionHandler<void(const String&, const String&, const String&)>&& callbackFunction)
{
    if (!hasRunningProcess())
        return callbackFunction({ }, { }, { });
    sendWithAsyncReplyToFocusedOrMainFrameProcess(Messages::WebPage::GetSelectionContext(), Messages::WebPage::GetSelectionContext::Reply { WTF::move(callbackFunction) });
}

void WebPageProxy::handleTwoFingerTapAtPoint(const WebCore::IntPoint& point, OptionSet<WebEventModifier> modifiers, WebKit::TapIdentifier requestID)
{
    handleTwoFingerTapAtPointInFrame(std::nullopt, point, modifiers, requestID);
}

void WebPageProxy::handleTwoFingerTapAtPointInFrame(std::optional<FrameIdentifier> frameID, const WebCore::IntPoint& point, OptionSet<WebEventModifier> modifiers, WebKit::TapIdentifier requestID)
{
    RefPtr frame = frameID ? WebFrameProxy::webFrame(*frameID) : m_mainFrame.get();
    if (!frame || frame->page() != this)
        return;

    frame->notifyActivated(MonotonicTime::now());

    sendWithAsyncReplyToProcessContainingFrame(frameID, Messages::WebPage::HandleTwoFingerTapAtPoint(frameID, point, modifiers, requestID), ReplyWithConnection<Messages::WebPage::HandleTwoFingerTapAtPoint> { [weakThis = WeakPtr { *this }, frameID, modifiers, requestID](IPC::Connection* connection, std::optional<WebCore::RemoteUserInputEventData> remoteUserInputEventData) {
        RefPtr protectedThis = weakThis;
        if (!protectedThis || !remoteUserInputEventData)
            return;
        RefPtr targetFrame = protectedThis->frameForRemoteUserInputEventRedispatch(connection, frameID, remoteUserInputEventData->targetFrameID);
        if (!targetFrame)
            return;
        protectedThis->handleTwoFingerTapAtPointInFrame(targetFrame->frameID(), roundedIntPoint(FloatPoint { remoteUserInputEventData->transformedPoint }), modifiers, requestID);
    } });
}

void WebPageProxy::selectWithTwoTouches(std::optional<WebCore::FrameIdentifier> frameID, const WebCore::IntPoint from, const WebCore::IntPoint to, GestureType gestureType, GestureRecognizerState gestureState, CompletionHandler<void(const WebCore::IntPoint&, GestureType, GestureRecognizerState, OptionSet<SelectionFlags>)>&& callback)
{
    if (!hasRunningProcess())
        return callback({ }, GestureType::Loupe, GestureRecognizerState::Possible, { });

    sendWithAsyncReplyToProcessContainingFrame(frameID, Messages::WebPage::SelectWithTwoTouches(frameID, from, to, gestureType, gestureState), ReplyWithConnection<Messages::WebPage::SelectWithTwoTouches> { [weakThis = WeakPtr { *this }, frameID, from, to, gestureType, gestureState, callback = WTF::move(callback)](IPC::Connection* connection, const WebCore::IntPoint& point, GestureType innerGestureType, GestureRecognizerState innerGestureState, OptionSet<SelectionFlags> flags, std::optional<WebCore::RemoteUserInputEventData> remoteUserInputEventData) mutable {
        RefPtr protectedThis = weakThis.get();
        if (RefPtr targetFrame = protectedThis && remoteUserInputEventData ? protectedThis->frameForRemoteUserInputEventRedispatch(connection, frameID, remoteUserInputEventData->targetFrameID) : nullptr) {
            // The gesture landed on a cross-origin frame; re-dispatch it into that frame's process.
            auto transformedFrom = roundedIntPoint(FloatPoint { remoteUserInputEventData->transformedPoint });
            protectedThis->selectWithTwoTouches(targetFrame->frameID(), transformedFrom, to + (transformedFrom - from), gestureType, gestureState,
                [from, callback = WTF::move(callback)](const WebCore::IntPoint&, GestureType gestureType, GestureRecognizerState gestureState, OptionSet<SelectionFlags> flags) mutable {
                callback(from, gestureType, gestureState, flags);
            });
            return;
        }
        callback(point, innerGestureType, innerGestureState, flags);
    } });
}

void WebPageProxy::startInteractionWithPositionInformation(std::optional<WebCore::FrameIdentifier> frameID, const InteractionInformationAtPosition& positionInformation)
{
    internals().interactionFrameID = frameID;
    sendToProcessContainingFrame(frameID, Messages::WebPage::StartInteractionWithElementContextOrPosition(frameID, positionInformation.elementContext, positionInformation.request.point));
}

void WebPageProxy::stopInteraction()
{
    sendToProcessContainingFrame(internals().interactionFrameID.asOptional(), Messages::WebPage::StopInteraction());
    internals().interactionFrameID = { };
}

bool WebPageProxy::isValidPerformActionOnElementAuthorizationToken(const String& authorizationToken) const
{
    return !authorizationToken.isNull() && m_performActionOnElementAuthTokens.contains(authorizationToken);
}

void WebPageProxy::performActionOnElement(uint32_t action)
{
    String authorizationToken = createVersion4UUIDString();

    m_performActionOnElementAuthTokens.add(authorizationToken);

    sendWithAsyncReplyToProcessContainingFrame(internals().interactionFrameID.asOptional(), Messages::WebPage::PerformActionOnElement(action, authorizationToken), Messages::WebPage::PerformActionOnElement::Reply { [weakThis = WeakPtr { *this }, authorizationToken] () mutable {
        if (!weakThis)
            return;

        ASSERT(weakThis->isValidPerformActionOnElementAuthorizationToken(authorizationToken));
        weakThis->m_performActionOnElementAuthTokens.remove(authorizationToken);
    } });
}

void WebPageProxy::performActionOnElements(uint32_t action, Vector<WebCore::ElementContext>&& elements)
{
    sendToProcessContainingFrame(internals().interactionFrameID.asOptional(), Messages::WebPage::PerformActionOnElements(action, elements));
}

void WebPageProxy::saveImageToLibrary(IPC::Connection& connection, SharedMemory::Handle&& imageHandle, const String& authorizationToken)
{
    MESSAGE_CHECK_BASE(isValidPerformActionOnElementAuthorizationToken(authorizationToken), connection);

    auto sharedMemoryBuffer = SharedMemory::map(WTF::move(imageHandle), SharedMemory::Protection::ReadOnly);
    if (!sharedMemoryBuffer)
        return;

    RefPtr pageClient = this->pageClient();
    if (!pageClient)
        return;

    auto buffer = sharedMemoryBuffer->createSharedBuffer(sharedMemoryBuffer->size());
    pageClient->saveImageToLibrary(buffer);
}

void WebPageProxy::applicationDidEnterBackground()
{
    m_lastObservedStateWasBackground = true;

    bool isSuspendedUnderLock = UIApplication.sharedApplication.isSuspendedUnderLock;
    
    WEBPAGEPROXY_RELEASE_LOG(ViewState, "applicationDidEnterBackground: isSuspendedUnderLock? %d", isSuspendedUnderLock);

#if !PLATFORM(WATCHOS)
    // We normally delay process suspension when the app is backgrounded until the current page load completes. However,
    // we do not want to do so when the screen is locked for power reasons.
    if (isSuspendedUnderLock) {
        if (RefPtr navigationState = NavigationState::fromWebPage(*this))
            navigationState->releaseNetworkActivity(NavigationState::NetworkActivityReleaseReason::ScreenLocked);
    }
#endif
    forEachWebContentProcess([&](auto& process, auto pageID) {
        process.send(Messages::WebPage::ApplicationDidEnterBackground(isSuspendedUnderLock), pageID);
    });
}

void WebPageProxy::applicationDidFinishSnapshottingAfterEnteringBackground()
{
    if (m_drawingArea)
        protect(m_drawingArea)->hideContentUntilPendingUpdate();
    forEachWebContentProcess([&](auto& process, auto pageID) {
        process.send(Messages::WebPage::ApplicationDidFinishSnapshottingAfterEnteringBackground(), pageID);
    });
}

void WebPageProxy::applicationWillEnterForeground()
{
    m_lastObservedStateWasBackground = false;

    bool isSuspendedUnderLock = UIApplication.sharedApplication.isSuspendedUnderLock;
    WEBPAGEPROXY_RELEASE_LOG(ViewState, "applicationWillEnterForeground: isSuspendedUnderLock? %d", isSuspendedUnderLock);

    forEachWebContentProcess([&](auto& process, auto pageID) {
        process.send(Messages::WebPage::ApplicationWillEnterForeground(isSuspendedUnderLock), pageID);
    });

    hardwareKeyboardAvailabilityChanged(protect(m_configuration->processPool())->cachedHardwareKeyboardState());
}

void WebPageProxy::applicationWillResignActive()
{
    forEachWebContentProcess([&](auto& process, auto pageID) {
        process.send(Messages::WebPage::ApplicationWillResignActive(), pageID);
    });
}

void WebPageProxy::applicationDidEnterBackgroundForMedia()
{
    bool isSuspendedUnderLock = UIApplication.sharedApplication.isSuspendedUnderLock;
    WEBPAGEPROXY_RELEASE_LOG(ViewState, "applicationWillEnterForegroundForMedia: isSuspendedUnderLock? %d", isSuspendedUnderLock);

    forEachWebContentProcess([&](auto& process, auto pageID) {
        process.send(Messages::WebPage::ApplicationDidEnterBackgroundForMedia(isSuspendedUnderLock), pageID);
    });
}

void WebPageProxy::applicationWillEnterForegroundForMedia()
{
    bool isSuspendedUnderLock = UIApplication.sharedApplication.isSuspendedUnderLock;
    WEBPAGEPROXY_RELEASE_LOG(ViewState, "applicationWillEnterForegroundForMedia: isSuspendedUnderLock? %d", isSuspendedUnderLock);

    forEachWebContentProcess([&](auto& process, auto pageID) {
        process.send(Messages::WebPage::ApplicationWillEnterForegroundForMedia(isSuspendedUnderLock), pageID);
    });
}

void WebPageProxy::applicationDidBecomeActive()
{
#if ENABLE(VIDEO_PRESENTATION_MODE)
    if (m_videoPresentationManager)
        protect(m_videoPresentationManager)->applicationDidBecomeActive();
#endif
    forEachWebContentProcess([&](auto& process, auto pageID) {
        process.send(Messages::WebPage::ApplicationDidBecomeActive(), pageID);
    });
}

void WebPageProxy::extendSelection(WebCore::TextGranularity granularity, CompletionHandler<void()>&& completionHandler)
{
    sendWithAsyncReplyToFocusedOrMainFrameProcess(Messages::WebPage::ExtendSelection(granularity), WTF::move(completionHandler));
}

void WebPageProxy::selectWordBackward()
{
    sendToFocusedOrMainFrameProcess(Messages::WebPage::SelectWordBackward());
}

void WebPageProxy::extendSelectionForReplacement(CompletionHandler<void()>&& completion)
{
    sendWithAsyncReplyToFocusedOrMainFrameProcess(Messages::WebPage::ExtendSelectionForReplacement(), WTF::move(completion));
}

void WebPageProxy::requestRectsForGranularityWithSelectionOffset(WebCore::TextGranularity granularity, uint32_t offset, CompletionHandler<void(const Vector<WebCore::SelectionGeometry>&)>&& callback)
{
    if (!hasRunningProcess())
        return callback({ });
    
    sendWithAsyncReplyToFocusedOrMainFrameProcess(Messages::WebPage::GetRectsForGranularityWithSelectionOffset(granularity, offset), Messages::WebPage::GetRectsForGranularityWithSelectionOffset::Reply { WTF::move(callback) });
}

void WebPageProxy::requestRectsAtSelectionOffsetWithText(int32_t offset, const String& text, CompletionHandler<void(const Vector<WebCore::SelectionGeometry>&)>&& callback)
{
    if (!hasRunningProcess())
        return callback({ });
    
    sendWithAsyncReplyToFocusedOrMainFrameProcess(Messages::WebPage::GetRectsAtSelectionOffsetWithText(offset, text), Messages::WebPage::GetRectsAtSelectionOffsetWithText::Reply { WTF::move(callback) });
}

void WebPageProxy::storeSelectionForAccessibility(bool shouldStore)
{
    sendToFocusedOrMainFrameProcess(Messages::WebPage::StoreSelectionForAccessibility(shouldStore));
}

void WebPageProxy::moveSelectionByOffset(int32_t offset, CompletionHandler<void()>&& callbackFunction)
{
    if (!hasRunningProcess()) {
        callbackFunction();
        return;
    }
    
    RefPtr frame = focusedOrMainFrame();
    Ref process = processContainingFrame(frame ? std::optional(frame->frameID()) : std::nullopt);
    auto backgroundActivity = protect(process->throttler())->backgroundActivity("WebPageProxy::moveSelectionByOffset"_s);
    sendWithAsyncReplyToFocusedOrMainFrameProcess(Messages::WebPage::MoveSelectionByOffset(offset), Messages::WebPage::MoveSelectionByOffset::Reply { [callbackFunction = WTF::move(callbackFunction), backgroundActivity = WTF::move(backgroundActivity)] () mutable {
        callbackFunction();
    } });
}

void WebPageProxy::interpretKeyEvent(IPC::Connection& connection, EditorState&& state, KeyEventInterpretationContext&& context, CompletionHandler<void(bool)>&& completionHandler)
{
    updateEditorState(connection, WTF::move(state));
    if (!hasQueuedKeyEvent()) {
        completionHandler(false);
        return;
    }

    RefPtr pageClient = this->pageClient();
    if (!pageClient) {
        completionHandler(false);
        return;
    }

    auto didInterpret = pageClient->interpretKeyEvent(protect(firstQueuedKeyEvent()), WTF::move(context));
    completionHandler(didInterpret);
}

void WebPageProxy::setSmartInsertDeleteEnabled(bool)
{
    notImplemented();
}

void WebPageProxy::registerWebProcessAccessibilityToken(std::span<const uint8_t> data)
{
    // Note: The WebFrameProxy with this FrameIdentifier might not exist in the UI process. See rdar://130998804.
    if (RefPtr pageClient = this->pageClient())
        pageClient->accessibilityWebProcessTokenReceived(data, protect(protect(legacyMainFrameProcess())->connection())->remoteProcessID());
}

void WebPageProxy::relayAccessibilityNotification(String&& notificationName, std::span<const uint8_t> data)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->relayAccessibilityNotification(WTF::move(notificationName), toNSData(data));
}

void WebPageProxy::relayAriaNotifyNotification(WebCore::AriaNotifyData&& notificationData)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->relayAriaNotifyNotification(notificationData);
}

void WebPageProxy::relayLiveRegionNotification(WebCore::LiveRegionAnnouncementData&& notificationData)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->relayLiveRegionNotification(notificationData);
}

void WebPageProxy::didDisplayCaptions(Vector<String>&& captions)
{
    if (!canLoad_MediaAccessibility_MACaptionAppearanceDidDisplayCaptions())
        return;

    // The web process is untrusted, so bound how much text it can hand to assistive technology.
    static constexpr size_t maximumCaptionCount = 16;
    static constexpr unsigned maximumCaptionLength = 1024;
    if (captions.size() > maximumCaptionCount)
        captions.shrink(maximumCaptionCount);

    RetainPtr strings = createNSArray(captions, [](const String& caption) {
        return caption.left(maximumCaptionLength).createNSString();
    });

    // MediaAccessibility forwards this to UIAccessibility, which posts the notification VoiceOver uses
    // to speak or braille captions, depending on the user's Described Media setting.
    MACaptionAppearanceDidDisplayCaptions((__bridge CFArrayRef)strings.get());
}

void WebPageProxy::assistiveTechnologyMakeFirstResponder()
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->assistiveTechnologyMakeFirstResponder();
}

void WebPageProxy::makeFirstResponder()
{
    notImplemented();
}

void WebPageProxy::registerUIProcessAccessibilityTokens(WebCore::AccessibilityRemoteToken elementToken, WebCore::AccessibilityRemoteToken windowToken)
{
    if (!hasRunningProcess())
        return;

    protect(legacyMainFrameProcess())->send(Messages::WebPage::RegisterUIProcessAccessibilityTokens(elementToken, windowToken), webPageIDInMainFrameProcess());
}

void WebPageProxy::executeSavedCommandBySelector(IPC::Connection&, const String&, CompletionHandler<void(bool)>&& completionHandler)
{
    notImplemented();
    completionHandler(false);
}

bool WebPageProxy::shouldDelayWindowOrderingForEvent(Ref<WebKit::WebMouseEvent>&&)
{
    notImplemented();
    return false;
}

void WebPageProxy::willStartUserTriggeredZooming()
{
    protect(legacyMainFrameProcess())->send(Messages::WebPage::WillStartUserTriggeredZooming(), webPageIDInMainFrameProcess());
}

void WebPageProxy::didEndUserTriggeredZooming()
{
    protect(legacyMainFrameProcess())->send(Messages::WebPage::DidEndUserTriggeredZooming(), webPageIDInMainFrameProcess());
}

void WebPageProxy::tapHighlightAtPosition(const WebCore::FloatPoint& position, WebKit::TapIdentifier requestID)
{
    tapHighlightAtPositionInFrame(std::nullopt, position, requestID);
}

void WebPageProxy::tapHighlightAtPositionInFrame(std::optional<FrameIdentifier> frameID, const WebCore::FloatPoint& position, WebKit::TapIdentifier requestID)
{
    RefPtr frame = frameID ? WebFrameProxy::webFrame(*frameID) : m_mainFrame.get();
    if (!frame || frame->page() != this)
        return;

    sendWithAsyncReplyToProcessContainingFrame(frameID, Messages::WebPage::TapHighlightAtPosition(frameID, requestID, position), ReplyWithConnection<Messages::WebPage::TapHighlightAtPosition> { [weakThis = WeakPtr { *this }, frameID, requestID](IPC::Connection* connection, std::optional<WebCore::RemoteUserInputEventData> remoteUserInputEventData) {
        RefPtr protectedThis = weakThis;
        if (!protectedThis || !remoteUserInputEventData)
            return;
        RefPtr targetFrame = protectedThis->frameForRemoteUserInputEventRedispatch(connection, frameID, remoteUserInputEventData->targetFrameID);
        if (!targetFrame)
            return;
        protectedThis->tapHighlightAtPositionInFrame(targetFrame->frameID(), FloatPoint { remoteUserInputEventData->transformedPoint }, requestID);
    } });
}

void WebPageProxy::attemptSyntheticClick(const FloatPoint& location, OptionSet<WebEventModifier> modifiers, TransactionID layerTreeTransactionIdAtLastTouchStart)
{
    attemptSyntheticClickInFrame(std::nullopt, roundedIntPoint(location), modifiers, layerTreeTransactionIdAtLastTouchStart);
}

void WebPageProxy::attemptSyntheticClickInFrame(std::optional<FrameIdentifier> frameID, const IntPoint& point, OptionSet<WebEventModifier> modifiers, TransactionID layerTreeTransactionIdAtLastTouchStart)
{
    RefPtr frame = frameID ? WebFrameProxy::webFrame(*frameID) : m_mainFrame.get();
    if (!frame || frame->page() != this)
        return;

    frame->notifyActivated(MonotonicTime::now());

    sendWithAsyncReplyToProcessContainingFrame(frameID, Messages::WebPage::AttemptSyntheticClick(frameID, point, modifiers, layerTreeTransactionIdAtLastTouchStart), ReplyWithConnection<Messages::WebPage::AttemptSyntheticClick> { [weakThis = WeakPtr { *this }, frameID, modifiers, layerTreeTransactionIdAtLastTouchStart](IPC::Connection* connection, std::optional<WebCore::RemoteUserInputEventData> remoteUserInputEventData) {
        RefPtr protectedThis = weakThis;
        if (!protectedThis || !remoteUserInputEventData)
            return;
        RefPtr targetFrame = protectedThis->frameForRemoteUserInputEventRedispatch(connection, frameID, remoteUserInputEventData->targetFrameID);
        if (!targetFrame)
            return;
        protectedThis->attemptSyntheticClickInFrame(targetFrame->frameID(), roundedIntPoint(FloatPoint { remoteUserInputEventData->transformedPoint }), modifiers, layerTreeTransactionIdAtLastTouchStart);
    } });
}

void WebPageProxy::didRecognizeLongPress()
{
    forEachWebContentProcess([&](auto& process, auto pageID) {
        process.send(Messages::WebPage::DidRecognizeLongPress(), pageID);
    });
}

void WebPageProxy::inspectorNodeSearchMovedToPosition(const WebCore::FloatPoint& position)
{
    inspectorNodeSearchMovedToPositionInFrame(std::nullopt, position);
}

void WebPageProxy::inspectorNodeSearchMovedToPositionInFrame(std::optional<FrameIdentifier> frameID, const WebCore::FloatPoint& position)
{
    RefPtr frame = frameID ? WebFrameProxy::webFrame(*frameID) : m_mainFrame.get();
    if (!frame || frame->page() != this)
        return;

    auto resolvedFrameID = frame->frameID();
    sendWithAsyncReplyToProcessContainingFrame(frameID, Messages::WebPage::InspectorNodeSearchMovedToPosition(frameID, position), ReplyWithConnection<Messages::WebPage::InspectorNodeSearchMovedToPosition> { [weakThis = WeakPtr { *this }, frameID, resolvedFrameID](IPC::Connection* connection, std::optional<WebCore::RemoteUserInputEventData> remoteUserInputEventData) {
        RefPtr protectedThis = weakThis;
        if (!protectedThis)
            return;
        if (!remoteUserInputEventData) {
            if (connection)
                protectedThis->mouseMoveWasHandledInFrame(resolvedFrameID);
            return;
        }
        RefPtr targetFrame = protectedThis->frameForRemoteUserInputEventRedispatch(connection, frameID, remoteUserInputEventData->targetFrameID);
        if (!targetFrame)
            return;
        protectedThis->inspectorNodeSearchMovedToPositionInFrame(targetFrame->frameID(), FloatPoint { remoteUserInputEventData->transformedPoint });
    } });
}

void WebPageProxy::inspectorNodeSearchEndedAtPosition(const WebCore::FloatPoint& position)
{
    inspectorNodeSearchEndedAtPositionInFrame(std::nullopt, position);
}

void WebPageProxy::inspectorNodeSearchEndedAtPositionInFrame(std::optional<FrameIdentifier> frameID, const WebCore::FloatPoint& position)
{
    RefPtr frame = frameID ? WebFrameProxy::webFrame(*frameID) : m_mainFrame.get();
    if (!frame || frame->page() != this)
        return;

    sendWithAsyncReplyToProcessContainingFrame(frameID, Messages::WebPage::InspectorNodeSearchEndedAtPosition(frameID, position), ReplyWithConnection<Messages::WebPage::InspectorNodeSearchEndedAtPosition> { [weakThis = WeakPtr { *this }, frameID](IPC::Connection* connection, std::optional<WebCore::RemoteUserInputEventData> remoteUserInputEventData) {
        RefPtr protectedThis = weakThis;
        if (!protectedThis || !remoteUserInputEventData)
            return;
        RefPtr targetFrame = protectedThis->frameForRemoteUserInputEventRedispatch(connection, frameID, remoteUserInputEventData->targetFrameID);
        if (!targetFrame)
            return;
        protectedThis->inspectorNodeSearchEndedAtPositionInFrame(targetFrame->frameID(), FloatPoint { remoteUserInputEventData->transformedPoint });
    } });
}

void WebPageProxy::blurFocusedElement(std::optional<WebCore::FrameIdentifier> frameID)
{
    sendToProcessContainingFrame(frameID, Messages::WebPage::BlurFocusedElement());
}

FloatSize WebPageProxy::screenSize()
{
    return WebCore::screenSize();
}

#if PLATFORM(VISION)
static FloatSize fullscreenPreferencesScreenSize(CGFloat preferredWidth)
{
    CGFloat preferredHeight = preferredWidth / kTargetFullscreenAspectRatio;
    return FloatSize(CGSizeMake(preferredWidth, preferredHeight));
}
#endif

FloatSize WebPageProxy::availableScreenSize()
{
#if PLATFORM(VISION)
    if (PAL::currentUserInterfaceIdiomIsVision())
        return fullscreenPreferencesScreenSize(m_preferences->mediaPreferredFullscreenWidth());
#endif
    return WebCore::availableScreenSize();
}

FloatSize WebPageProxy::overrideScreenSize()
{
#if PLATFORM(VISION)
    if (PAL::currentUserInterfaceIdiomIsVision())
        return fullscreenPreferencesScreenSize(m_preferences->mediaPreferredFullscreenWidth());
#endif
    return WebCore::overrideScreenSize();
}

FloatSize WebPageProxy::overrideAvailableScreenSize()
{
#if PLATFORM(VISION)
    if (PAL::currentUserInterfaceIdiomIsVision())
        return fullscreenPreferencesScreenSize(m_preferences->mediaPreferredFullscreenWidth());
#endif
    return WebCore::overrideAvailableScreenSize();
}

float WebPageProxy::textAutosizingWidth()
{
    return WebCore::screenSize().width();
}

void WebPageProxy::couldNotRestorePageState()
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->couldNotRestorePageState();
}

void WebPageProxy::restorePageState(IPC::Connection& connection, std::optional<WebCore::FloatPoint> scrollPosition, const WebCore::FloatPoint& scrollOrigin, const WebCore::FloatBoxExtent& obscuredInsetsOnSave, double scale)
{
    MESSAGE_CHECK_BASE(scale > 0, connection);
    if (RefPtr pageClient = this->pageClient())
        pageClient->restorePageState(scrollPosition, scrollOrigin, obscuredInsetsOnSave, scale);
}

void WebPageProxy::restorePageCenterAndScale(IPC::Connection& connection, std::optional<WebCore::FloatPoint> center, double scale)
{
    MESSAGE_CHECK_BASE(scale > 0, connection);
    if (RefPtr pageClient = this->pageClient())
        pageClient->restorePageCenterAndScale(center, scale);
}

void WebPageProxy::setIsShowingInputViewForFocusedElement(std::optional<WebCore::FrameIdentifier> frameID, bool showingInputView)
{
    sendToProcessContainingFrame(frameID, Messages::WebPage::SetIsShowingInputViewForFocusedElement(showingInputView));
}

void WebPageProxy::updateInputContextAfterBlurringAndRefocusingElement()
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->updateInputContextAfterBlurringAndRefocusingElement();
}

void WebPageProxy::didProgrammaticallyClearFocusedElement(WebCore::ElementContext&& context)
{
    if (RefPtr client = pageClient())
        client->didProgrammaticallyClearFocusedElement(WTF::move(context));
}

void WebPageProxy::elementDidFocus(IPC::Connection& connection, const FocusedElementInformation& information, bool userIsInteracting, bool blurPreviousNode, OptionSet<WebCore::ActivityState> activityStateChanges, const UserData& userData)
{
    Ref process = WebProcessProxy::fromConnection(connection);

    m_pendingInputModeChange = std::nullopt;
    m_focusedElementProcessID = process->coreProcessIdentifier();

    if (RefPtr targetFrame = focusedOrMainFrame(); targetFrame && &targetFrame->process() != process.ptr())
        WEBPAGEPROXY_RELEASE_LOG_ERROR(TextInput, "elementDidFocus: focused element is in process %d, but text input goes to frameID %llu in process %d, hasFocusedFrame %d", process->processID(), targetFrame->frameID().toUInt64(), targetFrame->process().processID(), !!m_focusedFrame);

    RefPtr pageClient = this->pageClient();
    if (!pageClient)
        return;

    if (pageClient->hasFocusedElement())
        blurPreviousNode = true;

    RefPtr userDataObject = process->transformHandlesToObjects(protect(userData.object())).get();

    pageClient->elementDidFocus(information, userIsInteracting, blurPreviousNode, activityStateChanges, userDataObject.get());
}

void WebPageProxy::elementDidBlur(IPC::Connection& connection)
{
    if (m_focusedElementProcessID && *m_focusedElementProcessID != WebProcessProxy::fromConnection(connection)->coreProcessIdentifier())
        return;

    m_focusedElementProcessID = std::nullopt;
    m_pendingInputModeChange = std::nullopt;
    if (RefPtr pageClient = this->pageClient())
        pageClient->elementDidBlur();
}

void WebPageProxy::updateFocusedElementInformation(const FocusedElementInformation& information)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->updateFocusedElementInformation(information);
}

void WebPageProxy::focusedElementDidChangeInputMode(WebCore::InputMode mode)
{
#if ENABLE(TOUCH_EVENTS)
    if (internals().touchEventTracking.isTrackingAnything()) {
        m_pendingInputModeChange = mode;
        return;
    }
#endif

    if (RefPtr pageClient = this->pageClient())
        pageClient->focusedElementDidChangeInputMode(mode);
}

void WebPageProxy::didReleaseAllTouchPoints()
{
    forEachWebContentProcess([&](auto& process, auto pageID) {
        process.send(Messages::WebPage::DidReleaseAllTouchPoints(), pageID);
    });

    if (!m_pendingInputModeChange)
        return;

    if (RefPtr pageClient = this->pageClient())
        pageClient->focusedElementDidChangeInputMode(*m_pendingInputModeChange);
    m_pendingInputModeChange = std::nullopt;
}

void WebPageProxy::autofillLoginCredentials(std::optional<WebCore::FrameIdentifier> frameID, const String& username, const String& password)
{
#if HAVE(WEB_AUTHN_AS_MODERN)
    protect(m_webAuthnCredentialsMessenger)->recordAutofill(username, URL { currentURL().impl() });
#endif
    sendToProcessContainingFrame(frameID, Messages::WebPage::AutofillLoginCredentials(username, password));
}

void WebPageProxy::showInspectorHighlight(const WebCore::InspectorOverlay::Highlight& highlight)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->showInspectorHighlight(highlight);
}

void WebPageProxy::hideInspectorHighlight()
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->hideInspectorHighlight();
}

void WebPageProxy::showInspectorIndication()
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->showInspectorIndication();
}

void WebPageProxy::hideInspectorIndication()
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->hideInspectorIndication();
}

void WebPageProxy::enableInspectorNodeSearch()
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->enableInspectorNodeSearch();
}

void WebPageProxy::disableInspectorNodeSearch()
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->disableInspectorNodeSearch();
}

void WebPageProxy::focusNextFocusedElement(std::optional<WebCore::FrameIdentifier> frameID, bool isForward, CompletionHandler<void()>&& callbackFunction)
{
    if (!hasRunningProcess()) {
        callbackFunction();
        return;
    }

    sendWithAsyncReplyToProcessContainingFrame(frameID, Messages::WebPage::FocusNextFocusedElement(isForward), WTF::move(callbackFunction));
}

void WebPageProxy::setFocusedElementValue(std::optional<WebCore::FrameIdentifier> frameID, const WebCore::ElementContext& context, const String& value)
{
    sendToProcessContainingFrame(frameID, Messages::WebPage::SetFocusedElementValue(context, value));
}

void WebPageProxy::setFocusedElementSelectedIndex(std::optional<WebCore::FrameIdentifier> frameID, const WebCore::ElementContext& context, uint32_t index, bool allowMultipleSelection)
{
    sendToProcessContainingFrame(frameID, Messages::WebPage::SetFocusedElementSelectedIndex(context, index, allowMultipleSelection));
}

void WebPageProxy::setSelectElementIsOpen(std::optional<WebCore::FrameIdentifier> frameID, const WebCore::ElementContext& context, bool isOpen)
{
    sendToProcessContainingFrame(frameID, Messages::WebPage::SetSelectElementIsOpen(context, isOpen));
}

void WebPageProxy::didPerformDictionaryLookup(const DictionaryPopupInfo& dictionaryPopupInfo)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->didPerformDictionaryLookup(dictionaryPopupInfo);
}

void WebPageProxy::setRemoteLayerTreeRootNode(RemoteLayerTreeNode* rootNode)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->setRemoteLayerTreeRootNode(rootNode);
    m_frozenRemoteLayerTreeHost = nullptr;
}

void WebPageProxy::showPlaybackTargetPicker(bool hasVideo, const IntRect& elementRect, WebCore::RouteSharingPolicy policy, const String& contextUID)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->showPlaybackTargetPicker(hasVideo, elementRect, policy, contextUID);
}

PrintPageInfo WebPageProxy::computePageInfoForPrintingiOS(FrameIdentifier frameID, const PrintInfo& printInfo)
{
    ASSERT_WITH_MESSAGE(!printInfo.snapshotFirstPage, "If we are just snapshotting the first page, we don't need a synchronous message to determine the page count, which is 1.");

    if (!hasRunningProcess())
        return { 0, printInfo.margin };

    RefPtr frame = WebFrameProxy::webFrame(frameID);
    launchPrintProcessIfNeeded(frame.get());
    auto sendResult = sendSyncToProcessContainingFrame(frameID, Messages::WebPage::ComputePagesForPrintingiOS(frameID, printInfo), Seconds::infinity());
    auto [pageCount, computedPageMargin] = sendResult.takeReplyOr(0, printInfo.margin);
    return { static_cast<size_t>(pageCount), computedPageMargin };
}

std::optional<IPC::Connection::AsyncReplyID> WebPageProxy::drawToPDFiOS(FrameIdentifier frameID, const PrintInfo& printInfo, size_t pageCount, CompletionHandler<void(RefPtr<WebCore::SharedBuffer>&&)>&& completionHandler)
{
    if (!hasRunningProcess()) {
        completionHandler({ });
        return std::nullopt;
    }

    RefPtr frame = WebFrameProxy::webFrame(frameID);
    if (!shouldUseRemoteSnapshottingForPDFData(frame.get())) {
        Ref drawing = PendingSnapshotDrawing::create();
        auto replyID = sendWithAsyncReplyToProcessContainingFrame(frameID, Messages::WebPage::DrawToPDFiOS(frameID, printInfo, pageCount), drawing->completionHandler(WTF::move(completionHandler)));
        if (replyID)
            drawing->setReply<Messages::WebPage::DrawToPDFiOS>(processContainingFrame(frameID), *replyID);
        return replyID;
    }

    auto snapshotIdentifier = generateRemoteSnapshotIdentifier();
    Ref gpuProcess = GPUProcessProxy::getOrCreate();
    Ref drawing = PendingSnapshotDrawing::create(snapshotIdentifier);
    auto sinkReplyID = gpuProcess->sinkCompletedSnapshotToPDF(snapshotIdentifier, frameID, printProcessIdentifier(frame.get()), drawing->completionHandler(launchPrintProcessForDrawingIfNeeded(frame.get(), WTF::move(completionHandler))));
    auto replyID = sendWithAsyncReplyToProcessContainingFrame(frameID, Messages::WebPage::DrawPrintingPagesToSnapshotiOS(snapshotIdentifier, frameID, printInfo, pageCount), gpuProcess->releaseSnapshotIfRootFails(snapshotIdentifier));
    if (replyID)
        drawing->setReply<Messages::GPUProcess::SinkCompletedSnapshotToPDF>(gpuProcess.get(), sinkReplyID, *replyID);
    return replyID;
}

void WebPageProxy::drawToPDFWhenPrintProcessIsReady(FrameIdentifier frameID, const PrintInfo& printInfo, size_t pageCount, CompletionHandler<void(RefPtr<WebCore::SharedBuffer>&&)>&& completionHandler)
{
    static constexpr auto printProcessReadyTimeout = 3_s;

    RefPtr frame = WebFrameProxy::webFrame(frameID);
    if (!hasRunningProcess() || !shouldLaunchPrintProcess(frame.get())) {
        drawToPDFiOS(frameID, printInfo, pageCount, WTF::move(completionHandler));
        return;
    }

    Ref processPool = configuration().processPool();
    auto lockdownMode = protect(frame->process())->lockdownMode();
    auto draw = Box<CompletionHandler<void()>>::create([weakThis = WeakPtr { *this }, frameID, printInfo, pageCount, completionHandler = WTF::move(completionHandler), printProcessUseToken = processPool->ensurePrintProcess(lockdownMode)] mutable {
        RefPtr protectedThis = weakThis;
        if (!protectedThis) {
            completionHandler({ });
            return;
        }
        protectedThis->drawToPDFiOS(frameID, printInfo, pageCount, WTF::move(completionHandler));
    });
    auto drawOnce = [draw] {
        if (auto callback = std::exchange(*draw, { }))
            callback();
    };
    processPool->whenPrintProcessReady(lockdownMode, [drawOnce](WebProcessProxy*) {
        drawOnce();
    });
    RunLoop::mainSingleton().dispatchAfter(printProcessReadyTimeout, WTF::move(drawOnce));
}

std::optional<IPC::Connection::AsyncReplyID> WebPageProxy::drawToImage(FrameIdentifier frameID, const PrintInfo& printInfo, CompletionHandler<void(std::optional<WebCore::ShareableBitmap::Handle>&&)>&& completionHandler)
{
    if (!hasRunningProcess()) {
        completionHandler({ });
        return std::nullopt;
    }

    RefPtr frame = WebFrameProxy::webFrame(frameID);
    if (!shouldUseRemoteSnapshotting(frame.get())) {
        Ref drawing = PendingSnapshotDrawing::create();
        auto replyID = sendWithAsyncReplyToProcessContainingFrame(frameID, Messages::WebPage::DrawToImage(frameID, printInfo), drawing->completionHandler(WTF::move(completionHandler)));
        if (replyID)
            drawing->setReply<Messages::WebPage::DrawToImage>(processContainingFrame(frameID), *replyID);
        return replyID;
    }

    auto snapshotIdentifier = generateRemoteSnapshotIdentifier();
    Ref gpuProcess = GPUProcessProxy::getOrCreate();
    Ref drawing = PendingSnapshotDrawing::create(snapshotIdentifier);
    auto sinkReplyID = gpuProcess->sinkCompletedSnapshotToBitmap(snapshotIdentifier, frameID, drawing->completionHandler(WTF::move(completionHandler)));
    auto replyID = sendWithAsyncReplyToProcessContainingFrame(frameID, Messages::WebPage::DrawPrintingToSnapshotiOS(snapshotIdentifier, frameID, printInfo), gpuProcess->releaseSnapshotIfRootFails(snapshotIdentifier));
    if (replyID)
        drawing->setReply<Messages::GPUProcess::SinkCompletedSnapshotToBitmap>(gpuProcess.get(), sinkReplyID, *replyID);
    return replyID;
}

void WebPageProxy::contentSizeCategoryDidChange(const String& contentSizeCategory)
{
    m_contentSizeCategory = contentSizeCategory;
    forEachWebContentProcessIncludingProvisionalPage([&](auto& process, auto pageID) {
        process.send(Messages::WebPage::ContentSizeCategoryDidChange(contentSizeCategory), pageID);
    });
}

void WebPageProxy::generateSyntheticEditingCommand(WebKit::SyntheticEditingCommandType command)
{
    if (!hasRunningProcess())
        return;

    sendToFocusedOrMainFrameProcess(Messages::WebPage::GenerateSyntheticEditingCommand(command));
}

void WebPageProxy::didUpdateEditorState(const EditorState& oldEditorState, const EditorState& newEditorState)
{
    bool couldChangeSecureInputState = newEditorState.isInPasswordField != oldEditorState.isInPasswordField || oldEditorState.selectionType == WebCore::SelectionType::None;

    // Selection being none is a temporary state when editing. Flipping secure input state too quickly was causing trouble (not fully understood).
    if (couldChangeSecureInputState && newEditorState.selectionType != WebCore::SelectionType::None) {
        if (RefPtr pageClient = this->pageClient())
            pageClient->updateSecureInputState();
    }
    
    if (newEditorState.shouldIgnoreSelectionChanges)
        return;

    updateFontAttributesAfterEditorStateChange();
    // We always need to notify the client on iOS to make sure the selection is redrawn,
    // even during composition to support phrase boundary gesture.
    if (RefPtr pageClient = this->pageClient())
        pageClient->selectionDidChange();
}

void WebPageProxy::dispatchDidUpdateEditorState()
{
    if (!m_waitingForPostLayoutEditorStateUpdateAfterFocusingElement || !editorState().hasPostLayoutData())
        return;

    RefPtr pageClient = this->pageClient();
    if (!pageClient)
        return;

    pageClient->didUpdateEditorState();
    m_waitingForPostLayoutEditorStateUpdateAfterFocusingElement = false;
}

void WebPageProxy::showValidationMessageWithMainFrameRect(const IntRect& mainFrameAnchorRect)
{
    RefPtr bubble = m_validationBubble;
    if (!bubble)
        return;

    RefPtr pageClient = this->pageClient();
    if (!pageClient)
        return;

    bubble->setShouldSuppressPresentation(pageClient->shouldSuppressFormValidationBubble());

    // FIXME: When in element fullscreen, UIClient::presentingViewController() may not return the
    // WKFullScreenViewController even though that is the presenting view controller of the WKWebView.
    // We should call PageClientImpl::presentingViewController() instead.
    bubble->setAnchorRect(mainFrameAnchorRect, protect(uiClient().presentingViewController()));

    // If we are currently doing a scrolling / zoom animation, then we'll delay showing the validation
    // bubble until the animation is over.
    if (!m_isScrollingOrZooming)
        bubble->show();
}

void WebPageProxy::setIsScrollingOrZooming(bool isScrollingOrZooming)
{
    m_isScrollingOrZooming = isScrollingOrZooming;

    // We finished doing the scrolling / zoom animation so we can now show the validation
    // bubble if we're supposed to.
    if (!m_isScrollingOrZooming && m_validationBubble)
        protect(m_validationBubble)->show();
}

void WebPageProxy::hardwareKeyboardAvailabilityChanged(HardwareKeyboardState hardwareKeyboardState)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->hardwareKeyboardAvailabilityChanged();

    updateCurrentModifierState();
    forEachWebContentProcessIncludingProvisionalPage([&](auto& process, auto pageID) {
        process.send(Messages::WebPage::HardwareKeyboardAvailabilityChanged(hardwareKeyboardState), pageID);
    });
}

void WebPageProxy::requestEvasionRectsAboveSelection(CompletionHandler<void(const Vector<WebCore::FloatRect>&)>&& callback)
{
    if (!hasRunningProcess()) {
        callback({ });
        return;
    }

    // Only the main frame's view knows the page's scale and unobscured area, so pass them to every process we ask.
    double scaleFactor = pageScaleFactor();
    double contextMenuAreaLimit = 0.5 * scaleFactor * unobscuredContentRect().area();

    auto rects = Box<Vector<FloatRect>>::create();
    Ref aggregator = CallbackAggregator::create([rects, callback = WTF::move(callback)] mutable {
        callback(*rects);
    });

    RefPtr focusedFrame = focusedOrMainFrame();
    std::optional<FrameIdentifier> focusedFrameID = focusedFrame ? std::optional(focusedFrame->frameID()) : std::nullopt;
    sendWithAsyncReplyToProcessContainingFrame(focusedFrameID, Messages::WebPage::RequestEvasionRectsAboveSelection(std::nullopt, scaleFactor, contextMenuAreaLimit), Messages::WebPage::RequestEvasionRectsAboveSelection::Reply { [rects, aggregator](Vector<FloatRect>&& focusedFrameRects) {
        rects->appendVector(WTF::move(focusedFrameRects));
    } });

    if (!focusedFrame)
        return;

    auto selectionBounds = selectionBoundingRectInRootViewCoordinates();
    if (selectionBounds.isEmpty())
        return;

    // The controls to evade can be in any frame near the selection, including frames in other processes. Each of those
    // processes looks under all of its local roots, given where the selection is.
    Ref focusedFrameProcess = focusedFrame->process();
    forEachWebContentProcess([&](auto& process, auto pageID) {
        if (&process == focusedFrameProcess.ptr())
            return;
        process.sendWithAsyncReply(Messages::WebPage::RequestEvasionRectsAboveSelection(selectionBounds, scaleFactor, contextMenuAreaLimit), [rects, aggregator](Vector<FloatRect>&& otherProcessRects) {
            rects->appendVector(WTF::move(otherProcessRects));
        }, pageID);
    });
}

void WebPageProxy::updateSelectionWithDelta(int64_t locationDelta, int64_t lengthDelta, CompletionHandler<void()>&& completionHandler)
{
    if (!hasRunningProcess()) {
        completionHandler();
        return;
    }

    sendWithAsyncReplyToFocusedOrMainFrameProcess(Messages::WebPage::UpdateSelectionWithDelta(locationDelta, lengthDelta), WTF::move(completionHandler));
}

WebCore::FloatRect WebPageProxy::selectionBoundingRectInRootViewCoordinates() const
{
    if (editorState().selectionType == WebCore::SelectionType::None)
        return { };

    if (!editorState().hasVisualData())
        return { };

    WebCore::FloatRect bounds;
    auto& visualData = *editorState().visualData;
    if (editorState().selectionType == WebCore::SelectionType::Range) {
        for (auto& geometry : visualData.selectionGeometries)
            bounds.unite(geometry.rect());
    } else
        bounds = visualData.caretRectAtStart;

    return bounds;
}

void WebPageProxy::requestDocumentEditingContext(WebKit::DocumentEditingContextRequest&& request, CompletionHandler<void(WebKit::DocumentEditingContext&&)>&& completionHandler)
{
    if (!hasRunningProcess()) {
        completionHandler({ });
        return;
    }

    // A request for a specific text input has to go to the process hosting that input, which need not be the one
    // containing the focused frame.
    if (request.textInputContext) {
        auto inputPageID = request.textInputContext->webPageIdentifier;
        RefPtr<WebProcessProxy> inputProcess;
        forEachWebContentProcess([&](auto& process, auto pageID) {
            if (inputPageID == pageID)
                inputProcess = &process;
        });
        if (!inputProcess) {
            completionHandler({ });
            return;
        }
        inputProcess->sendWithAsyncReply(Messages::WebPage::RequestDocumentEditingContext(WTF::move(request)), WTF::move(completionHandler), *inputPageID);
        return;
    }

    sendWithAsyncReplyToFocusedOrMainFrameProcess(Messages::WebPage::RequestDocumentEditingContext(WTF::move(request)), Messages::WebPage::RequestDocumentEditingContext::Reply { WTF::move(completionHandler) });
}

#if ENABLE(DRAG_SUPPORT)

void WebPageProxy::requestDragStart(std::optional<WebCore::FrameIdentifier> remoteFrameID, const WebCore::IntPoint& clientPosition, const WebCore::IntPoint& globalPosition, OptionSet<WebCore::DragSourceAction> allowedActionsMask, CompletionHandler<void(bool)>&& completionHandler)
{
    if (!hasRunningProcess())
        return completionHandler(false);

    sendWithAsyncReplyToProcessContainingFrame(remoteFrameID, Messages::WebPage::RequestDragStart(remoteFrameID, clientPosition, globalPosition, allowedActionsMask), ReplyWithConnection<Messages::WebPage::RequestDragStart> { [weakThis = WeakPtr { *this }, remoteFrameID, allowedActionsMask, completionHandler = WTF::move(completionHandler)](IPC::Connection* connection, auto result) mutable {
        WTF::switchOn(result.result, [&] (bool handled) {
            completionHandler(handled);
        }, [&] (DragInitiationResult::RemoteFrameData& data) {
            RefPtr protectedThis = weakThis.get();
            RefPtr targetFrame = protectedThis ? protectedThis->frameForRemoteUserInputEventRedispatch(connection, remoteFrameID, data.targetFrameID) : nullptr;
            if (!targetFrame)
                return completionHandler(false);
            protectedThis->requestDragStart(targetFrame->frameID(), data.transformedClientPosition, data.transformedGlobalPosition, allowedActionsMask, WTF::move(completionHandler));
        });
    } });
}

void WebPageProxy::requestAdditionalItemsForDragSession(std::optional<WebCore::FrameIdentifier> remoteFrameID, const IntPoint& clientPosition, const IntPoint& globalPosition, OptionSet<WebCore::DragSourceAction> allowedActionsMask, CompletionHandler<void(bool)>&& completionHandler)
{
    if (!hasRunningProcess())
        return completionHandler(false);

    sendWithAsyncReplyToProcessContainingFrame(remoteFrameID, Messages::WebPage::RequestAdditionalItemsForDragSession(remoteFrameID, clientPosition, globalPosition, allowedActionsMask), ReplyWithConnection<Messages::WebPage::RequestAdditionalItemsForDragSession> { [weakThis = WeakPtr { *this }, remoteFrameID, allowedActionsMask, completionHandler = WTF::move(completionHandler)](IPC::Connection* connection, auto result) mutable {
        WTF::switchOn(result.result, [&] (bool handled) {
            completionHandler(handled);
        }, [&] (DragInitiationResult::RemoteFrameData& data) {
            RefPtr protectedThis = weakThis.get();
            RefPtr targetFrame = protectedThis ? protectedThis->frameForRemoteUserInputEventRedispatch(connection, remoteFrameID, data.targetFrameID) : nullptr;
            if (!targetFrame)
                return completionHandler(false);
            protectedThis->requestAdditionalItemsForDragSession(targetFrame->frameID(), data.transformedClientPosition, data.transformedGlobalPosition, allowedActionsMask, WTF::move(completionHandler));
        });
    } });
}

void WebPageProxy::insertDroppedImagePlaceholders(const Vector<IntSize>& imageSizes, CompletionHandler<void(const Vector<IntRect>&, RefPtr<WebCore::TextIndicator>)>&& completionHandler)
{
    // The placeholders are inserted at the drop caret, which is in the process of the frame under the drop.
    if (hasRunningProcess())
        sendWithAsyncReplyToProcessContainingFrame(internals().currentDragTargetFrameID, Messages::WebPage::InsertDroppedImagePlaceholders(imageSizes), Messages::WebPage::InsertDroppedImagePlaceholders::Reply { WTF::move(completionHandler) });
    else
        completionHandler({ }, nullptr);
}

void WebPageProxy::willReceiveEditDragSnapshot()
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->willReceiveEditDragSnapshot();
}

void WebPageProxy::didReceiveEditDragSnapshot(RefPtr<WebCore::TextIndicator>&& textIndicator)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->didReceiveEditDragSnapshot(WTF::move(textIndicator));
}

void WebPageProxy::didConcludeDrop()
{
    // Until the drop has been performed, the frame that will perform it is the current drag target.
    auto frameID = std::exchange(internals().concludeDropFrameID, std::nullopt);
    if (!frameID)
        frameID = internals().currentDragTargetFrameID;
    sendToProcessContainingFrame(frameID, Messages::WebPage::DidConcludeDrop());
}
#endif // ENABLE(DRAG_SUPPORT)

#if ENABLE(MODEL_PROCESS)
void WebPageProxy::didReceiveInteractiveModelElement(std::optional<WebCore::FrameIdentifier> frameID, std::optional<WebCore::NodeIdentifier> nodeID)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->didReceiveInteractiveModelElement(frameID, nodeID);
}
#endif

#if USE(QUICK_LOOK)

void WebPageProxy::didStartLoadForQuickLookDocumentInMainFrame(const String& fileName, const String& uti)
{
    // Ensure that fileName isn't really a path name
    static_assert(notFound + 1 == 0, "The following line assumes WTF::notFound equals -1");
    m_navigationClient->didStartLoadForQuickLookDocumentInMainFrame(fileName.substring(fileName.reverseFind('/') + 1), uti);
}

void WebPageProxy::didFinishLoadForQuickLookDocumentInMainFrame(ShareableResource::Handle&& handle)
{
    auto buffer = WTF::move(handle).tryWrapInSharedBuffer();
    if (!buffer)
        return;

    m_navigationClient->didFinishLoadForQuickLookDocumentInMainFrame(*buffer);
}

void WebPageProxy::requestPasswordForQuickLookDocumentInMainFrame(const String& fileName, CompletionHandler<void(const String&)>&& completionHandler)
{
    requestPasswordForQuickLookDocumentInMainFrameShared(fileName, WTF::move(completionHandler));
}

void WebPageProxy::requestPasswordForQuickLookDocumentInMainFrameShared(const String& fileName, CompletionHandler<void(const String&)>&& completionHandler)
{
    RefPtr pageClient = this->pageClient();
    if (!pageClient)
        return completionHandler({ });
    pageClient->requestPasswordForQuickLookDocument(fileName, WTF::move(completionHandler));
}

#endif

#if ENABLE(APPLE_PAY)

Ref<PaymentAuthorizationPresenter> WebPageProxy::Internals::paymentCoordinatorAuthorizationPresenter(WebPaymentCoordinatorProxy& paymentCoordinatorProxy, PKPaymentRequest *paymentRequest)
{
    return PaymentAuthorizationController::create(paymentCoordinatorProxy, paymentRequest);
}

#if ENABLE(APPLE_PAY_DELEGATED_WEB_CHECKOUT)
RefPtr<PaymentAuthorizationPresenter> WebPageProxy::Internals::paymentCoordinatorDelegatedWebCheckoutPresenter(WebPaymentCoordinatorProxy& paymentCoordinatorProxy, const URL& originatingURL, const Vector<URL>& linkIconURLs)
{
    return PaymentAuthorizationController::createForDelegatedWebCheckout(paymentCoordinatorProxy, originatingURL, linkIconURLs);
}
#endif

UIViewController *WebPageProxy::Internals::paymentCoordinatorPresentingViewController(const WebPaymentCoordinatorProxy&)
{
    // FIXME: When in element fullscreen, UIClient::presentingViewController() may not return the
    // WKFullScreenViewController even though that is the presenting view controller of the WKWebView.
    // We should call PageClientImpl::presentingViewController() instead.
    return page->uiClient().presentingViewController();
}

const String& WebPageProxy::Internals::paymentCoordinatorCTDataConnectionServiceType(const WebPaymentCoordinatorProxy&)
{
    return page->websiteDataStore().configuration().dataConnectionServiceType();
}

#if ENABLE(APPLE_PAY_REFERENCE_SESSION)
bool WebPageProxy::Internals::paymentCoordinatorHostAppHasWebBrowserEntitlement(const WebPaymentCoordinatorProxy&)
{
    return WTF::processHasEntitlement("com.apple.developer.web-browser"_s);
}
#endif

#endif

#if ENABLE(APPLE_PAY) && ENABLE(APPLE_PAY_REMOTE_UI_USES_SCENE)

void WebPageProxy::Internals::getWindowSceneAndBundleIdentifierForPaymentPresentation(WebPageProxyIdentifier, CompletionHandler<void(const String&, const String&)>&& completionHandler)
{
    ASSERT_NOT_REACHED();
    completionHandler(nullString(), nullString());
}

void WebPageProxy::Internals::notifyWillPresentPaymentUI(WebPageProxyIdentifier)
{
    ASSERT_NOT_REACHED();
}

#endif

static bool desktopClassBrowsingSupported()
{
    static bool supportsDesktopClassBrowsing = !PAL::currentUserInterfaceIdiomIsSmallScreen();
    return supportsDesktopClassBrowsing;
}

#if !PLATFORM(MACCATALYST)

static bool webViewSizeIsNarrow(WebCore::IntSize viewSize)
{
    return !viewSize.isEmpty() && viewSize.width() <= 375;
}

#endif // !PLATFORM(MACCATALYST)

enum class RecommendDesktopClassBrowsingForRequest { No, Yes, Auto };
static RecommendDesktopClassBrowsingForRequest desktopClassBrowsingRecommendedForRequest(const WebCore::ResourceRequest& request, const WebCore::QuirksData* resolvedQuirks)
{
    // FIXME: This should be additionally gated on site-specific quirks being enabled.
    // See also: <rdar://problem/50035167>.
    // The list of domain names is currently available in Source/WebCore/page/Quirks.cpp
    std::optional<WebCore::QuirksData> localQuirks;
    if (!resolvedQuirks) {
        localQuirks = WebCore::resolveTopURLQuirks(request.url());
        resolvedQuirks = &*localQuirks;
    }
    if (resolvedQuirks->isBehaviorEnabled(WebCore::QuirkBehaviorID::NeedsIPadMiniUserAgentQuirk))
        return RecommendDesktopClassBrowsingForRequest::No;

    if (resolvedQuirks->isBehaviorEnabled(WebCore::QuirkBehaviorID::NeedsIPhoneUserAgentQuirk))
        return RecommendDesktopClassBrowsingForRequest::No;

    if (Quirks::needsDesktopUserAgent(request.url()))
        return RecommendDesktopClassBrowsingForRequest::Yes;

    return RecommendDesktopClassBrowsingForRequest::Auto;
}

bool WebPageProxy::isDesktopClassBrowsingRecommended(const WebCore::ResourceRequest& request, const WebCore::QuirksData* resolvedQuirks) const
{
    auto desktopClassBrowsingRecommendation = protect(m_preferences)->needsSiteSpecificQuirks() ? desktopClassBrowsingRecommendedForRequest(request, resolvedQuirks) : RecommendDesktopClassBrowsingForRequest::Auto;
    if (desktopClassBrowsingRecommendation == RecommendDesktopClassBrowsingForRequest::Yes)
        return true;

    if (desktopClassBrowsingRecommendation == RecommendDesktopClassBrowsingForRequest::No)
        return false;

#if !PLATFORM(MACCATALYST)
    if (RefPtr pageClient = this->pageClient(); pageClient && !pageClient->hasResizableWindows() && webViewSizeIsNarrow(viewSize()))
        return false;
#endif

    static bool shouldRecommendDesktopClassBrowsing = [&] {
        bool shouldRecommendDesktopClassBrowsing = false;
#if PLATFORM(MACCATALYST)
        shouldRecommendDesktopClassBrowsing = desktopClassBrowsingSupported();
#else
        // While desktop-class browsing is supported on all iPad models, it is not recommended for iPad mini.
        auto screenClass = MGGetSInt32Answer(kMGQMainScreenClass, MGScreenClassPad2);
        shouldRecommendDesktopClassBrowsing = screenClass != MGScreenClassPad3 && screenClass != MGScreenClassPad4 && screenClass != MGScreenClassPad11 && desktopClassBrowsingSupported();
#endif
        if (!m_navigationClient->shouldBypassContentModeSafeguards() && !linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::ModernCompabilityModeByDefault)) {
            // Opt out apps that haven't yet built against the iOS 13 SDK to limit any incompatibilities as a result of enabling desktop-class browsing by default in
            // WKWebView on appropriately-sized iPad models.
            shouldRecommendDesktopClassBrowsing = false;
        }
        return shouldRecommendDesktopClassBrowsing;
    }();
    return shouldRecommendDesktopClassBrowsing;
}

bool WebPageProxy::useDesktopClassBrowsing(const API::WebsitePolicies& policies, const WebCore::ResourceRequest& request, const WebCore::QuirksData* resolvedQuirks) const
{
    switch (policies.preferredContentMode()) {
    case WebContentMode::Recommended: {
        return isDesktopClassBrowsingRecommended(request, resolvedQuirks);
    }
    case WebContentMode::Mobile:
        return false;
    case WebContentMode::Desktop:
        return !policies.allowSiteSpecificQuirksToOverrideContentMode() || desktopClassBrowsingRecommendedForRequest(request, resolvedQuirks) != RecommendDesktopClassBrowsingForRequest::No;
    default:
        ASSERT_NOT_REACHED();
        return false;
    }
}

String WebPageProxy::predictedUserAgentForRequest(const WebCore::ResourceRequest& request) const
{
    if (!customUserAgent().isEmpty())
        return customUserAgent();

    Ref policies = m_configuration->defaultWebsitePolicies();
    if (!policies->customUserAgent().isEmpty())
        return policies->customUserAgent();

    if (policies->applicationNameForDesktopUserAgent().isEmpty())
        return userAgent();

    if (!useDesktopClassBrowsing(policies, request))
        return userAgent();

    return standardUserAgentWithApplicationName(policies->applicationNameForDesktopUserAgent(), emptyString(), UserAgentType::Desktop);
}

WebContentMode WebPageProxy::effectiveContentModeAfterAdjustingPolicies(API::WebsitePolicies& policies, const WebCore::ResourceRequest& request)
{
    Ref preferences = m_preferences;
    if (preferences->mediaSourceEnabled()) {
        // FIXME: This is a compatibility hack to ensure that turning MSE on via the existing preference still enables MSE.
        policies.setMediaSourcePolicy(WebsiteMediaSourcePolicy::Enable);
    }

    const bool needsSiteSpecificQuirks = preferences->needsSiteSpecificQuirks();

    auto applyIPhoneUserAgent = [&] {
        policies.setCustomUserAgent(makeStringByReplacingAll(standardUserAgentWithApplicationName(m_applicationNameForUserAgent), "iPad"_s, "iPhone"_s));
        policies.setCustomNavigatorPlatform("iPhone"_s);
    };

    auto applyCapabilityPoliciesForContentMode = [&](WebContentMode contentMode) {
        bool shouldEmulateDesktopClassHardware = contentMode == WebContentMode::Desktop && m_configuration->backgroundTextExtractionEnabled();
#if ENABLE(TOUCH_EVENTS)
        bool shouldOmitTouchEventDOMAttributes = shouldEmulateDesktopClassHardware
            || (contentMode == WebContentMode::Desktop && needsSiteSpecificQuirks && Quirks::shouldOmitTouchEventDOMAttributesForDesktopWebsite(request.url()));
        policies.setOverrideTouchEventDOMAttributesEnabled(!shouldOmitTouchEventDOMAttributes);
#endif
#if ENABLE(IOS_TOUCH_EVENTS)
        policies.setOverrideShouldReportZeroMaxTouchPoints(shouldEmulateDesktopClassHardware);
#endif
        policies.setOverrideShouldReportViewportSizeAsScreenSize(shouldEmulateDesktopClassHardware && !desktopClassBrowsingSupported());
        policies.setOverrideShouldReportDesktopClassPointingDevice(shouldEmulateDesktopClassHardware);
    };

    std::optional<WebCore::QuirksData> topURLQuirks;
    if (needsSiteSpecificQuirks) {
        topURLQuirks = WebCore::resolveTopURLQuirks(request.url());
        if (topURLQuirks->isBehaviorEnabled(WebCore::QuirkBehaviorID::NeedsIPhoneUserAgentQuirk)) {
            applyIPhoneUserAgent();
            applyCapabilityPoliciesForContentMode(WebContentMode::Mobile);
            return WebContentMode::Mobile;
        }
    }

    bool useDesktopBrowsingMode = useDesktopClassBrowsing(policies, request, topURLQuirks ? &*topURLQuirks : nullptr);

    m_preferFasterClickOverDoubleTap = false;

    if (!useDesktopBrowsingMode) {
        policies.setIdempotentModeAutosizingOnlyHonorsPercentages(true);
        applyCapabilityPoliciesForContentMode(WebContentMode::Mobile);
        return WebContentMode::Mobile;
    }

    if (policies.customUserAgent().isEmpty() && customUserAgent().isEmpty()) {
        auto applicationName = policies.applicationNameForDesktopUserAgent();
        if (applicationName.isEmpty())
            applicationName = applicationNameForDesktopUserAgent();
        std::optional<String> customUserAgentForQuirk;
        if (needsSiteSpecificQuirks)
            customUserAgentForQuirk = Quirks::needsCustomUserAgentOverride(request.url(), m_applicationNameForUserAgent, m_userAgent);

        if (customUserAgentForQuirk)
            policies.setCustomUserAgent(WTF::move(*customUserAgentForQuirk));
        else
            policies.setCustomUserAgent(standardUserAgentWithApplicationName(applicationName, emptyString(), UserAgentType::Desktop));
    }

    if (policies.customNavigatorPlatform().isEmpty()) {
        // FIXME: Grab this from WebCore instead of hard-coding it here.
        policies.setCustomNavigatorPlatform("MacIntel"_s);
    }

    if (desktopClassBrowsingSupported()) {
        // Apply some additional desktop-class browsing behaviors on supported devices.
        policies.setMetaViewportPolicy(WebsiteMetaViewportPolicy::Ignore);
        policies.setMediaSourcePolicy(WebsiteMediaSourcePolicy::Enable);
        policies.setSimulatedMouseEventsDispatchPolicy(WebsiteSimulatedMouseEventsDispatchPolicy::Allow);
        policies.setLegacyOverflowScrollingTouchPolicy(WebsiteLegacyOverflowScrollingTouchPolicy::Disable);
        m_preferFasterClickOverDoubleTap = true;
    }

    applyCapabilityPoliciesForContentMode(WebContentMode::Desktop);

    policies.setInlineMediaPlaybackPolicy(WebsiteInlineMediaPlaybackPolicy::DoesNotRequirePlaysInlineAttribute);

    return WebContentMode::Desktop;
}

void WebPageProxy::textInputContextsInRect(FloatRect rect, CompletionHandler<void(const Vector<ElementContext>&)>&& completionHandler)
{
    if (!hasRunningProcess()) {
        completionHandler({ });
        return;
    }

    auto contexts = Box<Vector<ElementContext>>::create();
    Ref aggregator = CallbackAggregator::create([contexts, completionHandler = WTF::move(completionHandler)]() mutable {
        completionHandler(*contexts);
    });

    forEachWebContentProcess([&](auto& process, auto pageID) {
        process.sendWithAsyncReply(Messages::WebPage::TextInputContextsInRect(rect), [contexts, aggregator](auto&& context) {
            contexts->appendVector(context);
        }, pageID);
    });
}

void WebPageProxy::focusTextInputContextAndPlaceCaret(const ElementContext& context, const IntPoint& point, CompletionHandler<void(bool)>&& completionHandler)
{
    RefPtr process = WebProcessProxy::processForIdentifier(context.documentIdentifier->processIdentifier());
    if (!process) {
        completionHandler(false);
        return;
    }

    auto webPageID = webPageIDInProcess(*process);
    if (!hasWebPageInProcess(*process, webPageID)) {
        completionHandler(false);
        return;
    }

    process->sendWithAsyncReply(Messages::WebPage::FocusTextInputContextAndPlaceCaret(context, point), WTF::move(completionHandler), webPageID);
}

void WebPageProxy::setShouldRevealCurrentSelectionAfterInsertion(bool shouldRevealCurrentSelectionAfterInsertion)
{
    if (!hasRunningProcess())
        return;

    forEachWebContentProcess([&](auto& process, auto pageID) {
        process.send(Messages::WebPage::SetShouldRevealCurrentSelectionAfterInsertion(shouldRevealCurrentSelectionAfterInsertion), pageID);
    });
}

void WebPageProxy::setScreenIsBeingCaptured(bool captured)
{
    if (!hasRunningProcess())
        return;

    forEachWebContentProcessIncludingProvisionalPage([&](auto& process, auto pageID) {
        process.send(Messages::WebPage::SetScreenIsBeingCaptured(captured), pageID);
    });
}

void WebPageProxy::willOpenAppLink()
{
    if (hasValidOpeningAppLinkActivity())
        return;

    // We take a background activity for 25 seconds when switching to another app via an app link in case the WebPage
    // needs to run script to pass information to the native app.
    // We chose 25 seconds because the system only gives us 30 seconds and we don't want to get too close to that limit
    // to avoid assertion invalidation (or even termination).
    takeOpeningAppLinkActivity();
    WorkQueue::mainSingleton().dispatchAfter(25_s, [weakThis = WeakPtr { *this }] {
        if (RefPtr protectedThis = weakThis.get())
            protectedThis->dropOpeningAppLinkActivity();
    });
}

void WebPageProxy::processWillBecomeSuspended(WebProcessProxy& process)
{
    if (!hasRunningProcess())
        return;

    // m_hasNetworkRequestsInProgress only tracks the main frame process.
    if (&process == &siteIsolatedProcess()) {
        m_hasNetworkRequestsOnSuspended = m_hasNetworkRequestsInProgress;
        if (m_hasNetworkRequestsOnSuspended)
            setNetworkRequestsInProgress(false);
    }
}

void WebPageProxy::processWillBecomeForeground(WebProcessProxy& process)
{
    if (!hasRunningProcess())
        return;

    if (&process == &siteIsolatedProcess() && m_hasNetworkRequestsOnSuspended) {
        setNetworkRequestsInProgress(true);
        m_hasNetworkRequestsOnSuspended = false;
    }
}

#if PLATFORM(MACCATALYST)

void WebPageProxy::Internals::isUserFacingChanged(bool isUserFacing)
{
    if (!isUserFacing)
        protect(page)->suspendAllMediaPlayback([] { });
    else
        protect(page)->resumeAllMediaPlayback([] { });
}

#endif

std::optional<IPC::AsyncReplyID> WebPageProxy::willPerformPasteCommand(DOMPasteAccessCategory pasteAccessCategory, CompletionHandler<void()>&& completionHandler, std::optional<FrameIdentifier> frameID)
{
    switch (pasteAccessCategory) {
    case DOMPasteAccessCategory::General:
    case DOMPasteAccessCategory::Fonts:
        return grantAccessToCurrentPasteboardData(UIPasteboardNameGeneral, WTF::move(completionHandler), frameID);
    }
}

void WebPageProxy::showDataDetectorsUIForPositionInformation(const InteractionInformationAtPosition& positionInfo)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->showDataDetectorsUIForPositionInformation(positionInfo);
}

void WebPageProxy::insertionPointColorDidChange()
{
    RefPtr pageClient = this->pageClient();
    if (!pageClient)
        return;

    auto insertionPointColor = pageClient->insertionPointColor();
    forEachWebContentProcess([&](auto& process, auto pageID) {
        process.send(Messages::WebPage::SetInsertionPointColor(insertionPointColor), pageID);
    });
}

void WebPageProxy::shouldDismissKeyboardAfterTapAtPoint(FloatPoint point, CompletionHandler<void(bool)>&& completion)
{
    if (!hasRunningProcess())
        return completion(false);

    shouldDismissKeyboardAfterTapAtPointInFrame(std::nullopt, point, WTF::move(completion));
}

void WebPageProxy::shouldDismissKeyboardAfterTapAtPointInFrame(std::optional<FrameIdentifier> frameID, FloatPoint point, CompletionHandler<void(bool)>&& completion)
{
    RefPtr frame = frameID ? WebFrameProxy::webFrame(*frameID) : m_mainFrame.get();
    if (!frame || frame->page() != this)
        return completion(false);

    // Only the main frame's view has the unobscured content size, so pass it along to other frames' processes.
    std::optional<float> unobscuredContentWidth;
    if (frameID)
        unobscuredContentWidth = unobscuredContentRect().width();

    sendWithAsyncReplyToProcessContainingFrame(frameID, Messages::WebPage::ShouldDismissKeyboardAfterTapAtPoint(frameID, point, unobscuredContentWidth), ReplyWithConnection<Messages::WebPage::ShouldDismissKeyboardAfterTapAtPoint> { [weakThis = WeakPtr { *this }, frameID, completion = WTF::move(completion)](IPC::Connection* connection, Variant<bool, RemoteUserInputEventData>&& result) mutable {
        auto* remoteUserInputEventData = std::get_if<RemoteUserInputEventData>(&result);
        if (!remoteUserInputEventData)
            return completion(std::get<bool>(result));
        RefPtr protectedThis = weakThis;
        if (!protectedThis)
            return completion(false);
        RefPtr targetFrame = protectedThis->frameForRemoteUserInputEventRedispatch(connection, frameID, remoteUserInputEventData->targetFrameID);
        if (!targetFrame)
            return completion(false);
        protectedThis->shouldDismissKeyboardAfterTapAtPointInFrame(targetFrame->frameID(), FloatPoint { remoteUserInputEventData->transformedPoint }, WTF::move(completion));
    } });
}

Color WebPageProxy::platformUnderPageBackgroundColor() const
{
    RefPtr pageClient = this->pageClient();
    if (!pageClient)
        return WebCore::Color::white;

#if ENABLE(ADAPTIVE_DARK_MODE)
    if (auto color = axCustomColorModeUnderPageBackgroundColor(); color.isValid())
        return color;
#endif

    if (auto contentViewBackgroundColor = pageClient->contentViewBackgroundColor(); contentViewBackgroundColor.isValid())
        return contentViewBackgroundColor;

    return WebCore::Color::white;
}

void WebPageProxy::statusBarWasTapped()
{
#if PLATFORM(IOS) || PLATFORM(VISION)
    RELEASE_LOG_INFO(WebRTC, "WebPageProxy::statusBarWasTapped");

#if USE(APPLE_INTERNAL_SDK)
    UIApplication *app = UIApplication.sharedApplication;
    if (!app.supportsMultipleScenes && app.applicationState != UIApplicationStateActive)
        [[LSApplicationWorkspace defaultWorkspace] openApplicationWithBundleID:[[NSBundle mainBundle] bundleIdentifier]];
#endif

    m_uiClient->statusBarWasTapped();
#endif
}

FloatBoxExtent WebPageProxy::computedObscuredInset() const
{
    if (RefPtr pageClient = this->pageClient())
        return pageClient->computedObscuredInset();

    return { };
}

FloatSize WebPageProxy::viewLayoutSize() const
{
    return internals().viewportConfigurationViewLayoutSize;
}

void WebPageProxy::didRefreshDisplay()
{
    protect(m_configuration->processPool())->didRefreshDisplay();
}

#if ENABLE(PDF_PAGE_NUMBER_INDICATOR)

void WebPageProxy::createPDFPageNumberIndicator(PDFPluginIdentifier identifier, const IntRect& rect, uint64_t pageCount)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->createPDFPageNumberIndicator(identifier, rect, pageCount);
}

void WebPageProxy::removePDFPageNumberIndicator(PDFPluginIdentifier identifier)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->removePDFPageNumberIndicator(identifier);
}

void WebPageProxy::updatePDFPageNumberIndicatorLocation(PDFPluginIdentifier identifier, const IntRect& rect)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->updatePDFPageNumberIndicatorLocation(identifier, rect);
}

void WebPageProxy::updatePDFPageNumberIndicatorCurrentPage(PDFPluginIdentifier identifier, uint64_t pageIndex)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->updatePDFPageNumberIndicatorCurrentPage(identifier, pageIndex);
}

#endif

#if ENABLE(UNIFIED_PDF)

PDFPluginDisplayMode WebPageProxy::pdfDisplayMode() const
{
    return internals().pdfDisplayMode;
}

void WebPageProxy::setPDFDisplayMode(PDFPluginDisplayMode mode)
{
    internals().pdfDisplayMode = mode;
}

void WebPageProxy::requestPDFDisplayMode(PDFPluginDisplayMode mode)
{
    if (!hasRunningProcess())
        return;

    protect(legacyMainFrameProcess())->send(Messages::WebPage::RequestPDFDisplayMode(mode), webPageIDInMainFrameProcess());
}

void WebPageProxy::setInitialPDFDisplayMode(PDFPluginDisplayMode mode)
{
    if (internals().initialPDFDisplayMode == mode)
        return;

    internals().initialPDFDisplayMode = mode;

    if (!hasRunningProcess())
        return;

    protect(legacyMainFrameProcess())->send(Messages::WebPage::SetInitialPDFDisplayMode(mode), webPageIDInMainFrameProcess());
}

#endif

#if ENABLE(DRAG_SUPPORT)

void WebPageProxy::setPromisedDataForImage(IPC::Connection&, const String&, Ref<WebCore::SharedBuffer>&&, const String&, RefPtr<WebCore::SharedBuffer>&&, const String&, const String&, const String&, const String&, const String&, RefPtr<WebCore::SharedBuffer>&&, const String&)
{
    notImplemented();
}

#endif

#if PLATFORM(IOS_FAMILY) && ENABLE(MODEL_PROCESS)
RefPtr<PortalPresentationManagerProxy> WebPageProxy::portalPresentationManagerProxy() const
{
    return internals().portalPresentationManagerProxy;
}

#if ENABLE(SPATIAL_PORTAL)
void WebPageProxy::setPortalInteractionRegionContexts(WebCore::PlatformLayerIdentifier modelLayerIdentifier, const Vector<std::pair<WebCore::NodeIdentifier, LayerHostingContextID>>& contexts)
{
    protect(m_legacyMainFrameProcess)->send(Messages::WebPage::SetPortalInteractionRegionContexts(modelLayerIdentifier, contexts), webPageIDInMainFrameProcess());
}
#endif
#endif

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)

void WebPageProxy::presentVolumetricScene(WebCore::NodeIdentifier nodeID, VolumetricSceneContentContext contentContext, CompletionHandler<void(bool)>&& completion)
{
    RefPtr portalPresentationManager = portalPresentationManagerProxy();
    if (!portalPresentationManager)
        return completion(false);

    portalPresentationManager->showVolumetricScene(nodeID, contentContext, WTF::move(completion));
}

void WebPageProxy::reconnectVolumetricSceneToContentContext(WebCore::NodeIdentifier nodeID, VolumetricSceneContentContext contentContext)
{
    if (RefPtr portalPresentationManager = portalPresentationManagerProxy())
        portalPresentationManager->reconnectVolumetricSceneToContentContext(nodeID, contentContext);
}

void WebPageProxy::dismissVolumetricScene(WebCore::NodeIdentifier nodeID)
{
    if (RefPtr portalPresentationManager = portalPresentationManagerProxy())
        portalPresentationManager->hideVolumetricScene(nodeID);
}

void WebPageProxy::updateVolumetricSceneHitSphere(WebCore::NodeIdentifier nodeID, const WebCore::FloatPoint3D& center, float radius)
{
    if (RefPtr portalPresentationManager = portalPresentationManagerProxy())
        portalPresentationManager->updateVolumetricSceneHitSphere(nodeID, center, radius);
}

void WebPageProxy::updateVolumetricSceneContentSize(WebCore::NodeIdentifier nodeID, const WebCore::FloatSize& contentSize)
{
    if (RefPtr portalPresentationManager = portalPresentationManagerProxy())
        portalPresentationManager->updateVolumetricSceneContentSize(nodeID, contentSize);
}

void WebPageProxy::volumetricSceneAsTextForTesting(WebCore::NodeIdentifier nodeID, CompletionHandler<void(String&&)>&& completionHandler)
{
    RefPtr portalPresentationManager = portalPresentationManagerProxy();
    completionHandler(portalPresentationManager ? portalPresentationManager->volumetricSceneAsTextForTesting(nodeID) : String { });
}

void WebPageProxy::setVolumetricSceneInteractionRegionContexts(WebCore::NodeIdentifier nodeID, const Vector<std::pair<WebCore::NodeIdentifier, LayerHostingContextID>>& contexts)
{
    protect(m_legacyMainFrameProcess)->send(Messages::WebPage::SetVolumetricSceneInteractionRegionContexts(nodeID, contexts), webPageIDInMainFrameProcess());
}

void WebPageProxy::volumetricSceneDidClose(WebCore::NodeIdentifier nodeID)
{
    protect(m_legacyMainFrameProcess)->send(Messages::WebPage::VolumetricSceneDidClose(nodeID), webPageIDInMainFrameProcess());
}

void WebPageProxy::updateVolumetricSceneSize(WebCore::NodeIdentifier nodeID, WebCore::FloatSize volumeSizeInMeters)
{
    protect(m_legacyMainFrameProcess)->send(Messages::WebPage::UpdateVolumetricSceneSize(nodeID, volumeSizeInMeters), webPageIDInMainFrameProcess());
}

#endif // ENABLE(CONNECTED_VOLUMETRIC_SCENE)

#if USE(UICONTEXTMENU)

void WebPageProxy::willBeginContextMenuInteraction()
{
    if (!hasRunningProcess())
        return;

    forEachWebContentProcess([](auto& process, auto pageID) {
        process.send(Messages::WebPage::WillBeginContextMenuInteraction(), pageID);
    });
}

void WebPageProxy::didEndContextMenuInteraction()
{
    if (!hasRunningProcess())
        return;

    forEachWebContentProcess([](auto& process, auto pageID) {
        process.send(Messages::WebPage::DidEndContextMenuInteraction(), pageID);
    });
}

#endif // USE(UICONTEXTMENU)

#if ENABLE(POINTER_LOCK)

void WebPageProxy::platformLockPointer()
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->beginPointerLockMouseTracking();
}

void WebPageProxy::platformUnlockPointer()
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->endPointerLockMouseTracking();
}

#endif

#if HAVE(MOUSE_DEVICE_OBSERVATION)
bool WebPageProxy::hasMouseDevice()
{
    return [[WKMouseDeviceObserver sharedInstance] hasMouseDevice];
}
#endif

} // namespace WebKit

#undef WEBPAGEPROXY_RELEASE_LOG
#undef WEBPAGEPROXY_RELEASE_LOG_ERROR

#endif // PLATFORM(IOS_FAMILY)
