/*
 * Copyright (C) 2014-2025 Apple Inc. All rights reserved.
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

#import "APIAttachment.h"
#import "APINavigation.h"
#import "APIPageConfiguration.h"
#import "APIUIClient.h"
#import "AppleMediaServicesUISPI.h"
#import "BrowsingWarning.h"
#import "CocoaImage.h"
#import "Connection.h"
#import "CoreTelephonyUtilities.h"
#import "DataDetectionResult.h"
#import "DrawingAreaProxy.h"
#import "ExtensionCapabilityGranter.h"
#import "InsertTextOptions.h"
#import "InteractionInformationAtPosition.h"
#import "LegacyWebArchiveCallbackAggregator.h"
#import "LoadParameters.h"
#import "MessageSenderInlines.h"
#import "NativeWebGestureEvent.h"
#import "NativeWebKeyboardEvent.h"
#import "NativeWebMouseEvent.h"
#import "NavigationState.h"
#import "PageClient.h"
#import "PlatformXRSystem.h"
#import "PlaybackSessionManagerProxy.h"
#import "RemoteLayerTreeCommitBundle.h"
#import "RemoteLayerTreeTransaction.h"
#import "SafeBrowsingSPI.h"
#import "SafeBrowsingUtilities.h"
#import "SharedBufferReference.h"
#import "SynapseSPI.h"
#import "UIRemoteObjectRegistry.h"
#import "VideoPresentationManagerProxy.h"
#import "ViewUpdateDispatcherMessages.h"
#import "VisibleContentRectUpdateInfo.h"
#import "WKErrorInternal.h"
#import "WKHistoryDelegatePrivate.h"
#import "WKWebViewPrivate.h"
#import "WebContextMenuProxy.h"
#import "WebEventModifier.h"
#import "WebFrameProxy.h"
#import "WebIconUtilities.h"
#import "WebPageInspectorController.h"
#import "WebPageLoadTiming.h"
#import "WebPageMessages.h"
#import "WebPageProxyInternals.h"
#import "WebPasteboardProxy.h"
#import "WebPrivacyHelpers.h"
#import "WebProcessMessages.h"
#import "WebProcessPool.h"
#import "WebProcessProxy.h"
#import "WebScreenOrientationManagerProxy.h"
#import "WebsiteDataStore.h"
#import "_WKRemoteObjectRegistryInternal.h"
#import <Foundation/NSURLRequest.h>
#import <WebCore/AXObjectCache.h>
#import <WebCore/AppHighlight.h>
#import <WebCore/ApplePayAMSUIRequest.h>
#import <WebCore/AttachmentIcon.h>
#import <WebCore/DictationAlternative.h>
#import <WebCore/DragItem.h>
#import <WebCore/GeometryUtilities.h>
#import <WebCore/HighlightVisibility.h>
#import <WebCore/ImageBuffer.h>
#import <WebCore/LegacyWebArchive.h>
#import <WebCore/LocalCurrentGraphicsContext.h>
#import <WebCore/LocalFrameView.h>
#import <WebCore/NetworkExtensionContentFilter.h>
#import <WebCore/NotImplemented.h>
#import <WebCore/NowPlayingInfo.h>
#import <WebCore/NullPlaybackSessionInterface.h>
#import <WebCore/PageColorSampler.h>
#import <WebCore/PlatformPasteboard.h>
#import <WebCore/PlatformPlaybackSessionInterface.h>
#import <WebCore/PlatformRenderTheme.h>
#import <WebCore/PlaybackSessionInterfaceAVKitLegacy.h>
#import <WebCore/PlaybackSessionInterfaceMac.h>
#import <WebCore/PlaybackSessionInterfaceTVOS.h>
#import <WebCore/RemoteUserInputEventData.h>
#import <WebCore/RunLoopObserver.h>
#import <WebCore/SearchPopupMenuCocoa.h>
#import <WebCore/SleepDisabler.h>
#import <WebCore/TextAlternativeWithRange.h>
#import <WebCore/TextAnimationTypes.h>
#import <WebCore/ValidationBubble.h>
#import <WebCore/VideoPresentationInterfaceIOS.h>
#import <WebCore/WebTextIndicatorLayer.h>
#import <pal/spi/cocoa/FeatureFlagsSPI.h>
#import <pal/spi/cocoa/LaunchServicesSPI.h>
#import <pal/spi/cocoa/QuartzCoreSPI.h>
#import <pal/spi/ios/BrowserEngineKitSPI.h>
#import <pal/spi/mac/QuarantineSPI.h>
#import <wtf/BlockPtr.h>
#import <wtf/Borrow.h>
#import <wtf/Box.h>
#import <wtf/CallbackAggregator.h>
#import <wtf/SoftLinking.h>
#import <wtf/cf/TypeCastsCF.h>
#import <wtf/cf/VectorCF.h>
#import <wtf/cocoa/SpanCocoa.h>
#import <wtf/cocoa/VectorCocoa.h>

#if !defined(SAFE_BROWSING_RESULT_CHECK_ADDITIONS)
#define SAFE_BROWSING_RESULT_CHECK_ADDITIONS false
#endif

#if ENABLE(MEDIA_USAGE)
#import "MediaUsageManagerCocoa.h"
#endif

#if ENABLE(APP_HIGHLIGHTS)
SOFT_LINK_PRIVATE_FRAMEWORK_OPTIONAL(Synapse)
SOFT_LINK_CLASS_OPTIONAL(Synapse, SYNotesActivationObserver)
#endif

#if USE(APPKIT)
#import <AppKit/NSImage.h>
#else
#import <UIKit/UIImage.h>
#endif

#if PLATFORM(IOS_FAMILY)
#import "UIKitSPI.h"
#endif

#if HAVE(SCREEN_CAPTURE_KIT)
#import <WebCore/ScreenCaptureKitSharingSessionManager.h>
#endif

#if ENABLE(APPLE_PAY_REFERENCE_SESSION)
#import <WebCore/LocalDOMWindow.h>
#endif

#if ENABLE(APPLE_PAY_AMS_UI)
SOFT_LINK_PRIVATE_FRAMEWORK_OPTIONAL(AppleMediaServices)
SOFT_LINK_CLASS_OPTIONAL(AppleMediaServices, AMSEngagementRequest)

SOFT_LINK_PRIVATE_FRAMEWORK_OPTIONAL(AppleMediaServicesUI)
SOFT_LINK_CLASS_OPTIONAL(AppleMediaServicesUI, AMSUIEngagementTask)
#endif

#define MESSAGE_CHECK(assertion, connection) MESSAGE_CHECK_BASE(assertion, connection)
#define MESSAGE_CHECK_COMPLETION(assertion, connection, completion) MESSAGE_CHECK_COMPLETION_BASE(assertion, connection, completion)

#define WEBPAGEPROXY_RELEASE_LOG(channel, fmt, ...) RELEASE_LOG(channel, "%p - [pageProxyID=%llu, webPageID=%llu, PID=%i] WebPageProxy::" fmt, this, identifier().toUInt64(), webPageIDInMainFrameProcess().toUInt64(), m_legacyMainFrameProcess->processID(), ##__VA_ARGS__)

#if USE(APPLE_INTERNAL_SDK) && __has_include(<WebKitAdditions/WebPageProxyCocoaAdditionsImpl.mm>)
#import <WebKitAdditions/WebPageProxyCocoaAdditionsImpl.mm>
#endif

namespace WebKit {
using namespace WebCore;

void WebPageProxy::didGeneratePageLoadTiming(const WebPageLoadTiming& timing)
{
    // These times will not exactly match times reported by the PLT benchmark, since the benchmark
    // uses loadRequestForNavigation as the start timestamp, while this object uses navigationStart
    // (didStartProvisionalLoadForFrameShared) as the start timestamp.
    auto url = m_mainFrame ? m_mainFrame->url() : URL();
    auto startTime = timing.navigationStart();
    auto firstVisualLayoutDuration = timing.firstVisualLayout() - startTime;
    auto firstMeaningfulPaintDuration = timing.firstMeaningfulPaint() - startTime;
    auto documentFinishedLoadingDuration = timing.documentFinishedLoading() - startTime;
    auto finishedLoadingDuration = timing.finishedLoading() - startTime;
    auto subresourcesFinishedLoadingDuration = timing.allSubresourcesFinishedLoading() - startTime;

    WEBPAGEPROXY_RELEASE_LOG(Loading, "didGeneratePageLoadTiming: url=%" SENSITIVE_LOG_STRING " firstVisualLayout=%.3f firstMeaningfulPaint=%.3f domContentLoaded=%.3f loadEvent=%.3f subresourcesFinished=%.3f", url, firstVisualLayoutDuration.seconds(), firstMeaningfulPaintDuration.seconds(), documentFinishedLoadingDuration.seconds(), finishedLoadingDuration.seconds(), subresourcesFinishedLoadingDuration.seconds());

    static bool shouldLogFrameTree = CFPreferencesGetAppBooleanValue(CFSTR("WebKitDebugLogFrameTreesWithPageLoadTiming"), kCFPreferencesCurrentApplication, nullptr);
    if (shouldLogFrameTree)
        logFrameTree();

    if (RefPtr state = NavigationState::fromWebPage(*this))
        state->didGeneratePageLoadTiming(timing);
}

NODELETE static bool exceedsRenderTreeSizeSizeThreshold(uint64_t thresholdSize, uint64_t committedSize)
{
    const double thesholdSizeFraction = 0.5; // Empirically-derived.
    return committedSize > thresholdSize * thesholdSizeFraction;
}

void WebPageProxy::didCommitLayerTree(const RemoteLayerTreeTransaction& layerTreeTransaction, const std::optional<MainFrameData>& mainFrameData, const PageData& pageData, const TransactionID& transactionID)
{
    if (RefPtr pageClient = this->pageClient()) {
        pageClient->didCommitLayerTree(layerTreeTransaction, mainFrameData, pageData, transactionID);

#if PLATFORM(MAC)
        // Frame highlights draw rulers and labels against the page's scroll position and viewport.
        if (mainFrameData && !m_inspectorController->frameHighlights().isEmpty())
            pageClient->frameInspectorHighlightPageGeometryMayHaveChanged();
#endif
    }

    // FIXME: Remove this special mechanism and fold it into the transaction's layout milestones.
    if (internals().observedLayoutMilestones.contains(WebCore::LayoutMilestone::ReachedSessionRestorationRenderTreeSizeThreshold) && !m_hitRenderTreeSizeThreshold
        && exceedsRenderTreeSizeSizeThreshold(m_sessionRestorationRenderTreeSize, pageData.renderTreeSize)) {
        m_hitRenderTreeSizeThreshold = true;
        didReachLayoutMilestone(WebCore::LayoutMilestone::ReachedSessionRestorationRenderTreeSizeThreshold, WallTime::now());
    }
}

WebCore::ColorSpace WebPageProxy::colorSpace() const
{
    if (RefPtr pageClient = this->pageClient())
        return pageClient->colorSpace();

    return WebCore::ColorSpace::SRGB();
}

void WebPageProxy::didCommitMainFrameData(const MainFrameData& mainFrameData, const TransactionID& transactionID)
{
    themeColorChanged(mainFrameData.themeColor);
    pageExtendedBackgroundColorDidChange(mainFrameData.pageExtendedBackgroundColor);
    sampledPageTopColorChanged(mainFrameData.sampledPageTopColor);

    if (!m_hasUpdatedRenderingAfterDidCommitLoad
        && (internals().firstLayerTreeTransactionIdAfterDidCommitLoad && transactionID.greaterThanOrEqualSameProcess(*internals().firstLayerTreeTransactionIdAfterDidCommitLoad))) {
        m_hasUpdatedRenderingAfterDidCommitLoad = true;
#if ENABLE(SCREEN_TIME)
        if (RefPtr pageClient = this->pageClient())
            pageClient->didChangeScreenTimeWebpageControllerURL();
#endif
        stopMakingViewBlankDueToLackOfRenderingUpdateIfNecessary();
        internals().lastVisibleContentRectUpdate = { };
    }

    if (std::exchange(internals().needsFixedContainerEdgesUpdateAfterNextCommit, false))
        protect(legacyMainFrameProcess())->send(Messages::WebPage::SetNeedsFixedContainerEdgesUpdate(), webPageIDInMainFrameProcess());

    if (mainFrameData.fixedContainerEdges)
        updateFixedContainerEdgeSampling(*mainFrameData.fixedContainerEdges, mainFrameData.topFixedContainerEdgeIsLocked);
}

static HashMap<FrameIdentifier, RectEdges<bool>> fixedContainerEdgeSamplingSides(const WebPageProxy& page, const FixedContainerEdges& edges, bool topIsLocked)
{
    HashMap<FrameIdentifier, RectEdges<bool>> sidesByFrame;
    for (auto side : allBoxSides) {
        if (side == BoxSide::Top && topIsLocked)
            continue;

        auto* frameID = std::get_if<FrameIdentifier>(&edges.colors.at(side));
        if (!frameID)
            continue;

        RefPtr frame = WebFrameProxy::webFrame(*frameID);
        RefPtr parentFrame = frame ? frame->parentFrame() : nullptr;
        if (!parentFrame || frame->page() != &page || !parentFrame->isMainFrame() || &frame->process() == &parentFrame->process())
            continue;

        sidesByFrame.add(*frameID, RectEdges<bool> { }).iterator->value.setAt(side, true);
    }
    return sidesByFrame;
}

void WebPageProxy::updateFixedContainerEdgeSampling(const FixedContainerEdges& edges, bool topIsLocked)
{
    auto previousSides = fixedContainerEdgeSamplingSides(*this, internals().mainFrameFixedContainerEdges, internals().topFixedContainerEdgeIsLocked);
    internals().mainFrameFixedContainerEdges = edges;
    internals().topFixedContainerEdgeIsLocked = topIsLocked;

    auto sidesByFrame = fixedContainerEdgeSamplingSides(*this, edges, topIsLocked);
    auto previousFrames = std::exchange(internals().fixedContainerEdgeSamplingFrames, { });
    for (auto& [frameID, sides] : borrow(sidesByFrame)) {
        auto previous = previousSides.getOptional(frameID);
        if (previous && *previous == sides && previousFrames.contains(frameID)) {
            internals().fixedContainerEdgeSamplingFrames.add(frameID, previousFrames.get(frameID));
            continue;
        }

        internals().fixedContainerEdgeSamplingFrames.add(frameID, std::nullopt);
        sendToProcessContainingFrame(frameID, Messages::WebPage::SetFixedContainerEdgeSamplingSides(frameID, sides));
    }

    for (auto& [frameID, results] : borrow(previousFrames)) {
        if (!sidesByFrame.contains(frameID) && WebFrameProxy::webFrame(frameID))
            sendToProcessContainingFrame(frameID, Messages::WebPage::SetFixedContainerEdgeSamplingSides(frameID, RectEdges<bool> { }));
    }

    resolveFixedContainerEdges();
}

void WebPageProxy::didReceiveFixedContainerEdges(IPC::Connection& connection, FrameIdentifier frameID, const FixedContainerEdges& edges)
{
    RefPtr frame = WebFrameProxy::webFrame(frameID);
    if (!frame || frame->page() != this || !frame->process().hasConnection(connection))
        return;

    {
        Borrow samplingFrames { internals().fixedContainerEdgeSamplingFrames };
        auto sampling = samplingFrames->find(frameID);
        if (sampling == samplingFrames->end())
            return;

        sampling->value = edges;
    }
    resolveFixedContainerEdges();
}

void WebPageProxy::resendFixedContainerEdgeSamplingSides(FrameIdentifier frameID)
{
    auto sidesByFrame = fixedContainerEdgeSamplingSides(*this, internals().mainFrameFixedContainerEdges, internals().topFixedContainerEdgeIsLocked);
    auto sides = sidesByFrame.getOptional(frameID);
    if (!sides)
        return;

    {
        Borrow samplingFrames { internals().fixedContainerEdgeSamplingFrames };
        auto sampling = samplingFrames->find(frameID);
        if (sampling == samplingFrames->end())
            return;

        sampling->value = std::nullopt;
    }
    sendToProcessContainingFrame(frameID, Messages::WebPage::SetFixedContainerEdgeSamplingSides(frameID, *sides));
}

void WebPageProxy::resolveFixedContainerEdges()
{
    auto resolved = internals().mainFrameFixedContainerEdges;
    for (auto side : allBoxSides) {
        auto* frameID = std::get_if<FrameIdentifier>(&resolved.colors.at(side));
        if (!frameID)
            continue;

        if (side == BoxSide::Top && internals().topFixedContainerEdgeIsLocked) {
            resolved.colors.setAt(side, internals().resolvedFixedContainerEdges.colors.at(side));
            continue;
        }

        auto sampling = internals().fixedContainerEdgeSamplingFrames.get(*frameID);
        if (!sampling) {
            resolved.colors.setAt(side, internals().resolvedFixedContainerEdges.colors.at(side));
            continue;
        }

        auto edge = sampling->colors.at(side);
        if (auto* color = std::get_if<Color>(&edge))
            edge = PageColorSampler::finishedFixedContainerColor(*color, false, pageExtendedBackgroundColor());
        else if (std::holds_alternative<FrameIdentifier>(edge))
            edge = PredominantColorType::None;
        resolved.colors.setAt(side, edge);
    }

    internals().resolvedFixedContainerEdges = resolved;
    if (RefPtr pageClient = this->pageClient())
        pageClient->didUpdateFixedContainerEdges(resolved);
}

void WebPageProxy::resetFixedContainerEdgeSamplingForMainFrameLoad()
{
    // Frames of the old document can stay alive in the back/forward cache.
    for (auto frameID : internals().fixedContainerEdgeSamplingFrames.keys()) {
        if (WebFrameProxy::webFrame(frameID))
            sendToProcessContainingFrame(frameID, Messages::WebPage::SetFixedContainerEdgeSamplingSides(frameID, RectEdges<bool> { }));
    }

    internals().mainFrameFixedContainerEdges = { };
    internals().topFixedContainerEdgeIsLocked = false;
    internals().resolvedFixedContainerEdges = { };
    internals().fixedContainerEdgeSamplingFrames.clear();
}

void WebPageProxy::layerTreeCommitComplete()
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->layerTreeCommitComplete();
}

#if ENABLE(DATA_DETECTION)

void WebPageProxy::setDataDetectionResult(DataDetectionResult&& dataDetectionResult)
{
    m_dataDetectionResults = createNSArray(dataDetectionResult.results, [](const RetainPtr<DDScannerResult>& result) {
        return result.get();
    });
}

void WebPageProxy::handleClickForDataDetectionResult(const DataDetectorElementInfo& info, const IntPoint& clickLocation)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->handleClickForDataDetectionResult(info, clickLocation);
}

#endif

void WebPageProxy::saveRecentSearches(IPC::Connection& connection, const String& name, const Vector<WebCore::RecentSearch>& searchItems)
{
    MESSAGE_CHECK(!name.isNull(), connection);

    protect(websiteDataStore())->saveRecentSearches(name, searchItems);
}

void WebPageProxy::loadRecentSearches(IPC::Connection& connection, const String& name, CompletionHandler<void(Vector<WebCore::RecentSearch>&&)>&& completionHandler)
{
    MESSAGE_CHECK_COMPLETION(!name.isNull(), connection, completionHandler({ }));

    protect(websiteDataStore())->loadRecentSearches(name, WTF::move(completionHandler));
}

std::optional<IPC::AsyncReplyID> WebPageProxy::grantAccessToCurrentPasteboardData(const String& pasteboardName, CompletionHandler<void()>&& completionHandler, std::optional<FrameIdentifier> frameID)
{
    if (!hasRunningProcess()) {
        completionHandler();
        return std::nullopt;
    }
    if (RefPtr frame = WebFrameProxy::webFrame(frameID))
        return WebPasteboardProxy::singleton().grantAccessToCurrentData(protect(frame->process()), pasteboardName, WTF::move(completionHandler));
    return WebPasteboardProxy::singleton().grantAccessToCurrentData(protect(m_legacyMainFrameProcess), pasteboardName, WTF::move(completionHandler));
}

#if USE(APPLE_INTERNAL_SDK) && __has_include(<WebKitAdditions/WebPageProxyCocoaAdditions.mm>)
#import <WebKitAdditions/WebPageProxyCocoaAdditions.mm>
#else
#undef SAFE_BROWSING_LOOKUP_RESULT_ADDITIONS
#define SAFE_BROWSING_LOOKUP_RESULT_ADDITIONS(lookupResult) (void)lookupResult;
#endif

void WebPageProxy::beginSafeBrowsingCheck(const URL& url, API::Navigation& navigation, bool forMainFrameNavigation)
{
#if HAVE(SAFE_BROWSING)
    if (!SafeBrowsingUtilities::canLookUp(url))
        return;

    size_t redirectChainIndex = navigation.redirectChainIndex(url);

    navigation.setSafeBrowsingCheckOngoing(redirectChainIndex, true);

    auto performLookup = [weakThis = WeakPtr { *this }, navigation = protect(navigation), forMainFrameNavigation, url = url.isolatedCopy(), redirectChainIndex](RetainPtr<SSBLookupResult> cachedResult) mutable {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;

        auto navigationType = forMainFrameNavigation ? SafeBrowsingUtilities::NavigationType::MainFrame : SafeBrowsingUtilities::NavigationType::SubFrame;
        SafeBrowsingUtilities::lookUp(url, navigationType, cachedResult.get(), [weakThis = WTF::move(weakThis), navigation = WTF::move(navigation), forMainFrameNavigation, url = url.isolatedCopy(), redirectChainIndex](SSBLookupResult *result, NSError *error) mutable {
            RefPtr protectedThis = weakThis.get();
            if (!protectedThis)
                return;

            navigation->setSafeBrowsingCheckOngoing(redirectChainIndex, false);
            if (error) {
                RELEASE_LOG(Loading, "beginSafeBrowsingCheck: error navigationID=%" PRIu64, navigation->navigationID().object().toUInt64());
                if (!navigation->safeBrowsingCheckOngoing())
                    navigation->fireSafeBrowsingCheckCompletionCallbacks();
                if (protectedThis->m_committedMainFrameNavigationID == navigation->navigationID())
                    protectedThis->completeSafeBrowsingCheckForModals(true);
                return;
            }

            RefPtr navigationState = NavigationState::fromWebPage(*protectedThis);
            auto historyDelegate = navigationState ? navigationState->historyDelegate() : nullptr;
            if (historyDelegate && [historyDelegate respondsToSelector:@selector(_webView:didReceiveSafeBrowsingResult:forURL:)]) {
                if (auto webView = protectedThis->cocoaView())
                    [historyDelegate _webView:webView.get() didReceiveSafeBrowsingResult:result forURL:url.createNSURL().get()];
            }

            for (SSBServiceLookupResult *lookupResult in [result serviceLookupResults]) {
                SAFE_BROWSING_LOOKUP_RESULT_ADDITIONS(lookupResult);
                if (lookupResult.isPhishing || lookupResult.isMalware || lookupResult.isUnwantedSoftware || SAFE_BROWSING_RESULT_CHECK_ADDITIONS) {
                    RELEASE_LOG(Loading, "beginSafeBrowsingCheck: threat found navigationID=%" PRIu64 ", type=%s", navigation->navigationID().object().toUInt64(), lookupResult.isPhishing ? "phishing" : lookupResult.isMalware ? "malware" : "unwanted");
                    navigation->setSafeBrowsingWarning(BrowsingWarning::create(url, forMainFrameNavigation, BrowsingWarning::SafeBrowsingWarningData { lookupResult }));
                    break;
                }
            }

            if (navigation->safeBrowsingCheckOngoing())
                return;

            navigation->fireSafeBrowsingCheckCompletionCallbacks();

            if (navigation->safeBrowsingWarning()) {
                RELEASE_LOG(Loading, "beginSafeBrowsingCheck: showing warning navigationID=%" PRIu64, navigation->navigationID().object().toUInt64());
                if (navigation->safeBrowsingWarning()->forMainFrameNavigation()) {
                    RefPtr safeBrowsingWarning = navigation->safeBrowsingWarning();
                    navigation->setSafeBrowsingWarning(nullptr);
                    if (safeBrowsingWarning->url().isValid()) {
                        Ref protectedPageLoadState = protectedThis->pageLoadState();
                        auto transaction = protectedPageLoadState->transaction();
                        protectedPageLoadState->setHadSafeBrowsingWarning(transaction);
                        protectedPageLoadState->setPendingAPIRequest(transaction, { navigation->navigationID(), safeBrowsingWarning->url() });
                        protectedPageLoadState->commitChanges();
                    }
                    protectedThis->setSafeBrowsingWarningShownForNavigation(navigation->navigationID());
                    protectedThis->showBrowsingWarning(WTF::move(safeBrowsingWarning));
                }
            } else {
                RELEASE_LOG(Loading, "beginSafeBrowsingCheck: no threat, completing navigationID=%" PRIu64, navigation->navigationID().object().toUInt64());
                if (protectedThis->m_committedMainFrameNavigationID == navigation->navigationID())
                    protectedThis->completeSafeBrowsingCheckForModals(true);
            }
        });
    };

    RefPtr navigationState = NavigationState::fromWebPage(*this);
    auto historyDelegate = navigationState ? navigationState->historyDelegate() : nullptr;
    if (!historyDelegate || ![historyDelegate respondsToSelector:@selector(_webView:cachedSafeBrowsingResultForURL:completionHandler:)]) {
        performLookup(nullptr);
        return;
    }

    auto webView = cocoaView();
    auto cacheCompletionHandler = makeBlockPtr([performLookup = WTF::move(performLookup)] (SSBLookupResult *cachedResult, NSError *error) mutable {
        performLookup(retainPtr(cachedResult));
    });
    [historyDelegate _webView:webView.get() cachedSafeBrowsingResultForURL:url.createNSURL().get() completionHandler:cacheCompletionHandler.get()];
#endif
}

#if HAVE(SAFE_BROWSING)
void WebPageProxy::completeSafeBrowsingCheckForModals(bool userProceeded)
{
    RELEASE_ASSERT(isMainRunLoop());

    m_isSafeBrowsingCheckInProgress = false;

    if (userProceeded)
        runNextModalJavaScriptDialogIfNeeded();
    else
        purgeQueuedModalDialogs();
}

void WebPageProxy::drainDeferredModalsForNewNavigation()
{
    RELEASE_ASSERT(isMainRunLoop());
    purgeQueuedModalDialogs();

    if (m_isSafeBrowsingCheckInProgress) {
        m_isSafeBrowsingCheckInProgress = false;
        m_safeBrowsingWarningShownForNavigation = std::nullopt;
        protect(pageClient())->clearBrowsingWarning();
    }
}
#endif

#if ENABLE(CONTENT_FILTERING)
void WebPageProxy::contentFilterDidBlockLoadForFrame(IPC::Connection& connection, const WebCore::ContentFilterUnblockHandler& unblockHandler, FrameIdentifier frameID)
{
    contentFilterDidBlockLoadForFrameShared(connection, unblockHandler, frameID);
}

void WebPageProxy::contentFilterDidBlockLoadForFrameShared(IPC::Connection& connection, const WebCore::ContentFilterUnblockHandler& unblockHandler, FrameIdentifier frameID)
{
    RefPtr frame = WebFrameProxy::webFrame(frameID);
    if (!frame)
        return;
    MESSAGE_CHECK(frame->page() == this, connection);
    frame->contentFilterDidBlockLoad(unblockHandler);
}
#endif

void WebPageProxy::addPlatformLoadParameters(WebProcessProxy& process, LoadParameters& loadParameters)
{
    loadParameters.dataDetectionReferenceDate = m_uiClient->dataDetectionReferenceDate();
}

static std::optional<SandboxExtension::Handle> createReadOnlySandboxExtensionForProcess(const WebProcessProxy& process, const String& path)
{
    auto token = protect(process.connection())->getAuditToken();
    ASSERT(token);

    return token
        .and_then([&path](auto token) { return SandboxExtension::createHandleForReadByAuditToken(path, token); })
        .or_else([&path] {
            return SandboxExtension::createHandle(path, SandboxExtension::Type::ReadOnly);
        });
}

void WebPageProxy::createSandboxExtensionsIfNeeded(const Vector<String>& files, SandboxExtension::Handle& fileReadHandle, Vector<SandboxExtension::Handle>& fileUploadHandles)
{
    WEBPAGEPROXY_RELEASE_LOG(Loading, "WebPageProxy::createSandboxExtensionsIfNeeded: %zu files", files.size());

    if (!files.size())
        return;

    Ref process = m_legacyMainFrameProcess;

    if (files.size() == 1) {
        BOOL isDirectory;
        Borrow borrowedFiles = files;
        if ([[NSFileManager defaultManager] fileExistsAtPath:borrowedFiles[0].createNSString().get() isDirectory:&isDirectory] && !isDirectory) {
            if (auto handle = createReadOnlySandboxExtensionForProcess(process, "/"_s))
                fileReadHandle = WTF::move(*handle);
            else if (auto handle = createReadOnlySandboxExtensionForProcess(process, borrowedFiles[0]))
                fileReadHandle = WTF::move(*handle);
            willAcquireUniversalFileReadSandboxExtension(process);
        }
    }

    createSandboxExtensionsForUpload(process, files, fileUploadHandles);
}

void WebPageProxy::createSandboxExtensionsForUpload(const WebProcessProxy& process, const Vector<String>& files, Vector<SandboxExtension::Handle>& fileUploadHandles)
{
    for (auto& file : borrow(files)) {
        if (![[NSFileManager defaultManager] fileExistsAtPath:file.createNSString().get()])
            continue;
        if (auto handle = createReadOnlySandboxExtensionForProcess(process, file))
            fileUploadHandles.append(WTF::move(*handle));
    }
}

void WebPageProxy::scrollingNodeScrollViewDidScroll(ScrollingNodeID nodeID)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->scrollingNodeScrollViewDidScroll(nodeID);
}

bool WebPageProxy::scrollingUpdatesDisabledForTesting()
{
    RefPtr pageClient = this->pageClient();
    return pageClient && pageClient->scrollingUpdatesDisabledForTesting();
}

#if ENABLE(DRAG_SUPPORT)

void WebPageProxy::startDrag(IPC::Connection& connection, const DragItem& dragItem, OptionSet<DragOperation> dragSourceOperationMask, ShareableBitmap::Handle&& dragImageHandle, const std::optional<NodeIdentifier>& nodeID, const std::optional<FrameIdentifier>& frameID)
{
    auto& promisedAttachmentInfo = dragItem.promisedAttachmentInfo;
#if ENABLE(ATTACHMENT_ELEMENT)
    MESSAGE_CHECK(promisedAttachmentInfo.attachmentIdentifier.isEmpty() || protect(preferences())->attachmentElementEnabled(), connection);
#endif
    for (auto& [type, data] : borrow(promisedAttachmentInfo.additionalTypesAndData)) {
        // These are written to the platform drag pasteboard verbatim, so hold them to the same
        // standard as any other pasteboard write coming from the web process: it must never be able
        // to plant a file reference on the drag pasteboard. Editor::getPasteboardTypesAndDataForAttachment
        // never produces a file type, so this is not a limitation on any legitimate drag.
        MESSAGE_CHECK(!type.isEmpty(), connection);
        MESSAGE_CHECK(data, connection);
#if PLATFORM(MAC)
        MESSAGE_CHECK(!PlatformPasteboard::isFilePasteboardType(type), connection);
#endif
    }

    m_dragSourceFrameID = frameID;
    m_dragSourceProcess = WebProcessProxy::fromConnection(connection).ptr();
    m_dragSourceOperationMask = dragSourceOperationMask;
    if (RefPtr pageClient = this->pageClient())
        pageClient->startDrag(dragItem, WTF::move(dragImageHandle), nodeID, frameID);
}

#endif

#if ENABLE(ATTACHMENT_ELEMENT)

void WebPageProxy::platformRegisterAttachment(Ref<API::Attachment>&& attachmentMoveIn, const String& preferredFileName, const IPC::SharedBufferReference& bufferCopy)
{
    const Ref attachment = WTF::move(attachmentMoveIn);
    if (bufferCopy.isEmpty())
        return;

    RefPtr pageClient = this->pageClient();
    if (!pageClient)
        return;

    RetainPtr fileWrapper = adoptNS([pageClient->allocFileWrapperInstance() initRegularFileWithContents:bufferCopy.unsafeBuffer()->createNSData().get()]);
    [fileWrapper setPreferredFilename:preferredFileName.createNSString().get()];
    attachment->setFileWrapper(fileWrapper.get());
}

void WebPageProxy::platformRegisterAttachment(Ref<API::Attachment>&& attachmentMoveIn, const String& filePath)
{
    const Ref attachment = WTF::move(attachmentMoveIn);
    if (!filePath)
        return;

    RefPtr pageClient = this->pageClient();
    if (!pageClient)
        return;

    RetainPtr fileWrapper = adoptNS([pageClient->allocFileWrapperInstance() initWithURL:adoptNS([[NSURL alloc] initFileURLWithPath:filePath.createNSString().get()]).get() options:0 error:nil]);
    attachment->setFileWrapper(fileWrapper.get());
}

void WebPageProxy::platformCloneAttachment(Ref<API::Attachment>&& fromAttachment, Ref<API::Attachment>&& toAttachment)
{
    Ref { WTF::move(fromAttachment) }->cloneFileWrapperTo(Ref { WTF::move(toAttachment) });
}

#if PLATFORM(MAC)
static RefPtr<WebCore::NativeImage> convertPlatformImageToNativeImage(CocoaImage *image, const WebCore::FloatSize& fittingSize)
{
    FloatSize originalThumbnailSize([image size]);
    if (originalThumbnailSize.isEmpty())
        return nullptr;

    auto resultRect = roundedIntRect(largestRectWithAspectRatioInsideRect(originalThumbnailSize.aspectRatio(), { { }, fittingSize }));
    resultRect.setLocation({ });

    RefPtr imageBuffer = ImageBuffer::create(resultRect.size(), RenderingMode::Unaccelerated, RenderingPurpose::Unspecified, 1, ColorSpace::SRGB(), PixelFormat::BGRA8);
    if (!imageBuffer)
        return nullptr;

    {
        LocalCurrentGraphicsContext savedContext(imageBuffer->context());
        [image drawInRect:resultRect];
    }

    return ImageBuffer::sinkIntoNativeImage(WTF::move(imageBuffer));
}
#endif

void WebPageProxy::iconForAttachment(const AttachmentIconRequest& request, CompletionHandler<void(AttachmentIcon&&)>&& completionHandler)
{
    auto includeDownloadVariant = request.includeDownloadVariant ? IncludeDownloadVariant::Yes : IncludeDownloadVariant::No;
    WebKit::iconForAttachment(request.fileExtension, request.contentType, request.title, request.size, deviceScaleFactor(), includeDownloadVariant, [fittingSize = request.size, completionHandler = WTF::move(completionHandler)](RetainPtr<CGImageRef>&& cgImage, RetainPtr<CGImageRef>&& downloadCGImage) mutable {
        RefPtr image = NativeImage::create(WTF::move(cgImage));
        if (!image || image->size().isEmpty())
            return completionHandler({ .size = fittingSize });

        RefPtr downloadImage = NativeImage::create(WTF::move(downloadCGImage));
        if (downloadImage && downloadImage->size().isEmpty())
            downloadImage = nullptr;

        auto size = largestRectWithAspectRatioInsideRect(FloatSize(image->size()).aspectRatio(), { { }, fittingSize }).size();
        completionHandler({ .icon = WTF::move(image), .downloadIcon = WTF::move(downloadImage), .size = size });
    });
}

#endif // ENABLE(ATTACHMENT_ELEMENT)

void WebPageProxy::performDictionaryLookupAtLocation(const WebCore::FloatPoint& point)
{
    if (!hasRunningProcess())
        return;

    RefPtr mainFrame = m_mainFrame;
    if (!mainFrame)
        return;

    performDictionaryLookupAtLocationInFrame(mainFrame->frameID(), point);
}

void WebPageProxy::performDictionaryLookupAtLocationInFrame(WebCore::FrameIdentifier frameID, const WebCore::FloatPoint& point)
{
    sendWithAsyncReplyToProcessContainingFrame(frameID, Messages::WebPage::PerformDictionaryLookupAtLocation(frameID, point), ReplyWithConnection<Messages::WebPage::PerformDictionaryLookupAtLocation> { [weakThis = WeakPtr { *this }, frameID](IPC::Connection* connection, std::optional<WebCore::RemoteUserInputEventData> remoteUserInputEventData) {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis || !remoteUserInputEventData)
            return;
        RefPtr targetFrame = protectedThis->frameForRemoteUserInputEventRedispatch(connection, frameID, remoteUserInputEventData->targetFrameID);
        if (!targetFrame)
            return;
        protectedThis->performDictionaryLookupAtLocationInFrame(targetFrame->frameID(), WebCore::FloatPoint(remoteUserInputEventData->transformedPoint));
    } });
}

void WebPageProxy::insertDictatedTextAsync(const String& text, const EditingRange& replacementRange, const Vector<TextAlternativeWithRange>& dictationAlternativesWithRange, InsertTextOptions&& options)
{
    if (!hasRunningProcess())
        return;

    RefPtr pageClient = this->pageClient();
    if (!pageClient)
        return;

    Vector<DictationAlternative> dictationAlternatives;
    for (const auto& alternativeWithRange : borrow(dictationAlternativesWithRange)) {
        if (auto context = pageClient->addDictationAlternatives(alternativeWithRange.alternatives.get()))
            dictationAlternatives.append({ alternativeWithRange.range, *context });
    }

    if (dictationAlternatives.isEmpty()) {
        insertTextAsync(text, replacementRange, WTF::move(options));
        return;
    }

    sendToProcessContainingFrame(focusedOrMainFrame()->frameID(), Messages::WebPage::InsertDictatedTextAsync { text, replacementRange, dictationAlternatives, WTF::move(options) });
}

void WebPageProxy::addDictationAlternative(TextAlternativeWithRange&& alternative)
{
    if (!hasRunningProcess())
        return;

    RefPtr pageClient = this->pageClient();
    if (!pageClient)
        return;

    RetainPtr nsAlternatives = alternative.alternatives.get();
    auto context = pageClient->addDictationAlternatives(nsAlternatives.get());
    sendWithAsyncReplyToFocusedOrMainFrameProcess(Messages::WebPage::AddDictationAlternative { nsAlternatives.get().primaryString, *context }, Messages::WebPage::AddDictationAlternative::Reply { [context, weakThis = WeakPtr { *this }](bool success) {
        if (RefPtr protectedThis = weakThis.get(); protectedThis && !success)
            protectedThis->removeDictationAlternatives(*context);
    } });
}

void WebPageProxy::dictationAlternativesAtSelection(CompletionHandler<void(Vector<DictationContext>&&)>&& completion)
{
    if (!hasRunningProcess()) {
        completion({ });
        return;
    }

    sendWithAsyncReplyToFocusedOrMainFrameProcess(Messages::WebPage::DictationAlternativesAtSelection(), WTF::move(completion));
}

void WebPageProxy::clearDictationAlternatives(Vector<DictationContext>&& alternativesToClear)
{
    if (!hasRunningProcess() || alternativesToClear.isEmpty())
        return;

    sendToFocusedOrMainFrameProcess(Messages::WebPage::ClearDictationAlternatives(WTF::move(alternativesToClear)));
}

void WebPageProxy::setDictationStreamingOpacity(const String& hypothesisText, WebCore::CharacterRange streamingRangeInHypothesis, float opacity)
{
    if (!hasRunningProcess())
        return;

    sendToFocusedOrMainFrameProcess(Messages::WebPage::SetDictationStreamingOpacity(hypothesisText, streamingRangeInHypothesis, opacity));
}

void WebPageProxy::clearDictationStreamingOpacity()
{
    if (!hasRunningProcess())
        return;

    sendToFocusedOrMainFrameProcess(Messages::WebPage::ClearDictationStreamingOpacity());
}

ResourceError WebPageProxy::errorForUnpermittedAppBoundDomainNavigation(const URL& url)
{
    return { WKErrorDomain, WKErrorNavigationAppBoundDomain, url, localizedDescriptionForErrorCode(WKErrorNavigationAppBoundDomain).get() };
}

WebPageProxy::Internals::~Internals() = default;

_WKRemoteObjectRegistry *WebPageProxy::remoteObjectRegistry()
{
    return [cocoaView() _remoteObjectRegistry];
}

RemoteObjectRegistry* WebPageProxy::uiRemoteObjectRegistry()
{
    if (RetainPtr registry = remoteObjectRegistry())
        return [registry remoteObjectRegistry];
    return nullptr;
}

#if ENABLE(APPLE_PAY)

std::optional<SharedPreferencesForWebProcess> WebPageProxy::Internals::sharedPreferencesForWebPaymentMessages() const
{
    return page->legacyMainFrameProcess().sharedPreferencesForWebProcess();
}

IPC::Connection* WebPageProxy::Internals::paymentCoordinatorConnection(const WebPaymentCoordinatorProxy&)
{
    return &page->legacyMainFrameProcess().connection();
}

const String& WebPageProxy::Internals::paymentCoordinatorBoundInterfaceIdentifier(const WebPaymentCoordinatorProxy&)
{
    return page->websiteDataStore().configuration().boundInterfaceIdentifier();
}

void WebPageProxy::Internals::getPaymentCoordinatorEmbeddingUserAgent(WebPageProxyIdentifier, CompletionHandler<void(const String&)>&& completionHandler)
{
    completionHandler(page->userAgent());
}

#if ENABLE(APPLE_PAY_REFERENCE_SESSION)
void WebPageProxy::Internals::paymentCoordinatorConsumeUserActivationForReferencePayment(WebPageProxyIdentifier, CompletionHandler<void(ReferencePaymentUIAllowed)>&& completionHandler)
{
    completionHandler(protect(page)->consumeUserActivationForReferencePayment());
}

void WebPageProxy::Internals::paymentCoordinatorDidUseUserActivation(WebPageProxyIdentifier)
{
    protect(page)->didUseUserActivationForPaymentUI();
}
#endif

CocoaWindow *WebPageProxy::Internals::paymentCoordinatorPresentingWindow(const WebPaymentCoordinatorProxy&) const
{
    RefPtr pageClient = page->pageClient();
    return pageClient ? pageClient->platformWindow() : nullptr;
}

const String& WebPageProxy::Internals::paymentCoordinatorSourceApplicationBundleIdentifier(const WebPaymentCoordinatorProxy&)
{
    return page->websiteDataStore().configuration().sourceApplicationBundleIdentifier();
}

const String& WebPageProxy::Internals::paymentCoordinatorSourceApplicationSecondaryIdentifier(const WebPaymentCoordinatorProxy&)
{
    return page->websiteDataStore().configuration().sourceApplicationSecondaryIdentifier();
}

void WebPageProxy::Internals::paymentCoordinatorAddMessageReceiver(WebPaymentCoordinatorProxy&, IPC::ReceiverName receiverName, IPC::MessageReceiver& messageReceiver)
{
    protect(protect(page)->legacyMainFrameProcess())->addMessageReceiver(receiverName, page->webPageIDInMainFrameProcess(), messageReceiver);
}

void WebPageProxy::Internals::paymentCoordinatorRemoveMessageReceiver(WebPaymentCoordinatorProxy&, IPC::ReceiverName receiverName)
{
    protect(protect(page)->legacyMainFrameProcess())->removeMessageReceiver(receiverName, page->webPageIDInMainFrameProcess());
}

#endif // ENABLE(APPLE_PAY)

#if ENABLE(SPEECH_SYNTHESIS)

void WebPageProxy::Internals::didStartSpeaking(WebCore::PlatformSpeechSynthesisUtterance&)
{
    if (speechSynthesisData().speakingStartedCompletionHandler)
        speechSynthesisData().speakingStartedCompletionHandler();
}

void WebPageProxy::Internals::didFinishSpeaking(WebCore::PlatformSpeechSynthesisUtterance&)
{
    if (speechSynthesisData().speakingFinishedCompletionHandler)
        speechSynthesisData().speakingFinishedCompletionHandler();
}

void WebPageProxy::Internals::didPauseSpeaking(WebCore::PlatformSpeechSynthesisUtterance&)
{
    if (speechSynthesisData().speakingPausedCompletionHandler)
        speechSynthesisData().speakingPausedCompletionHandler();
}

void WebPageProxy::Internals::didResumeSpeaking(WebCore::PlatformSpeechSynthesisUtterance&)
{
    if (speechSynthesisData().speakingResumedCompletionHandler)
        speechSynthesisData().speakingResumedCompletionHandler();
}

void WebPageProxy::Internals::speakingErrorOccurred(WebCore::PlatformSpeechSynthesisUtterance&)
{
    RefPtr process = speechSynthesisData().processSpeaking;
    if (!process)
        return;

    Ref protectedPage = page.get();
    auto webPageID = protectedPage->webPageIDInProcess(*process);
    if (!protectedPage->hasWebPageInProcess(*process, webPageID))
        return;

    process->send(Messages::WebPage::SpeakingErrorOccurred(), webPageID);
}

void WebPageProxy::Internals::boundaryEventOccurred(WebCore::PlatformSpeechSynthesisUtterance&, WebCore::SpeechBoundary speechBoundary, unsigned charIndex, unsigned charLength)
{
    RefPtr process = speechSynthesisData().processSpeaking;
    if (!process)
        return;

    Ref protectedPage = page.get();
    auto webPageID = protectedPage->webPageIDInProcess(*process);
    if (!protectedPage->hasWebPageInProcess(*process, webPageID))
        return;

    process->send(Messages::WebPage::BoundaryEventOccurred(speechBoundary == WebCore::SpeechBoundary::SpeechWordBoundary, charIndex, charLength), webPageID);
}

void WebPageProxy::Internals::voicesDidChange()
{
    Ref protectedPage = page.get();
    protectedPage->forEachWebContentProcess([](auto& process, auto pageID) {
        process.send(Messages::WebPage::VoicesDidChange(), pageID);
    });
}

#endif // ENABLE(SPEECH_SYNTHESIS)

#if HAVE(VISIBILITY_PROPAGATION_VIEW)
void WebPageProxy::didCreateContextInWebProcessForVisibilityPropagation(LayerHostingContextID contextID)
{
    m_contextIDForVisibilityPropagationInWebProcess = contextID;
    if (RefPtr pageClient = this->pageClient())
        pageClient->didCreateContextInWebProcessForVisibilityPropagation(contextID);
}

#if ENABLE(GPU_PROCESS)
void WebPageProxy::didCreateContextInGPUProcessForVisibilityPropagation(LayerHostingContextID contextID)
{
    m_contextIDForVisibilityPropagationInGPUProcess = contextID;
    if (RefPtr pageClient = this->pageClient())
        pageClient->didCreateContextInGPUProcessForVisibilityPropagation(contextID);
}
#endif // ENABLE(GPU_PROCESS)

#if ENABLE(MODEL_PROCESS)
void WebPageProxy::didCreateContextInModelProcessForVisibilityPropagation(LayerHostingContextID contextID)
{
    m_contextIDForVisibilityPropagationInModelProcess = contextID;
    if (RefPtr pageClient = this->pageClient())
        pageClient->didCreateContextInModelProcessForVisibilityPropagation(contextID);
}
#endif // ENABLE(MODEL_PROCESS)
#endif // HAVE(VISIBILITY_PROPAGATION_VIEW)

#if ENABLE(MEDIA_USAGE)
MediaUsageManager& WebPageProxy::mediaUsageManager()
{
    if (!m_mediaUsageManager)
        lazyInitialize(m_mediaUsageManager, MediaUsageManager::create());

    return *m_mediaUsageManager;
}

void WebPageProxy::addMediaUsageManagerSession(WebCore::MediaSessionIdentifier identifier, const String& bundleIdentifier, IPC::Untrusted<URL>&& untrustedPageURL)
{
    auto pageURL = WTF::move(untrustedPageURL).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::NeedsReview);

    mediaUsageManager().addMediaSession(identifier, bundleIdentifier, pageURL);
}

void WebPageProxy::updateMediaUsageManagerSessionState(WebCore::MediaSessionIdentifier identifier, const WebCore::MediaUsageInfo& info)
{
    mediaUsageManager().updateMediaUsage(identifier, info);
}

void WebPageProxy::removeMediaUsageManagerSession(WebCore::MediaSessionIdentifier identifier)
{
    mediaUsageManager().removeMediaSession(identifier);
}
#endif

#if PLATFORM(VISION)
void WebPageProxy::enterExternalPlaybackForNowPlayingMediaSession(CompletionHandler<void(bool, UIViewController *)>&& enterHandler, CompletionHandler<void(bool)>&& exitHandler)
{
    if (!m_videoPresentationManager) {
        enterHandler(false, nil);
        exitHandler(false);
        return;
    }

    RefPtr videoPresentationInterface = m_videoPresentationManager->controlsManagerInterface();
    if (!videoPresentationInterface) {
        enterHandler(false, nil);
        exitHandler(false);
        return;
    }

    videoPresentationInterface->enterExternalPlayback(WTF::move(enterHandler), WTF::move(exitHandler));
}

void WebPageProxy::exitExternalPlayback()
{
    if (!m_videoPresentationManager)
        return;

    RefPtr videoPresentationInterface = m_videoPresentationManager->controlsManagerInterface();
    if (!videoPresentationInterface)
        return;

    videoPresentationInterface->exitExternalPlayback();
}
#endif

#if ENABLE(ATTACHMENT_ELEMENT) && PLATFORM(MAC)

RefPtr<NativeImage> WebPageProxy::iconForDirectory(NSFileWrapper *fileWrapper, const FloatSize& size)
{
    RetainPtr image = [fileWrapper icon];
    if (!image)
        return nullptr;

    return convertPlatformImageToNativeImage(image.get(), size.scaled(deviceScaleFactor()));
}

#endif

void WebPageProxy::scheduleActivityStateUpdate()
{
    bool hasScheduledObserver = m_activityStateChangeDispatcher->isScheduled();
    bool hasActiveCATransaction = [CATransaction currentState];

    if (hasScheduledObserver && hasActiveCATransaction) {
        ASSERT(m_hasScheduledActivityStateUpdate);
        m_hasScheduledActivityStateUpdate = false;
        m_activityStateChangeDispatcher->invalidate();
    }

    if (m_hasScheduledActivityStateUpdate)
        return;
    m_hasScheduledActivityStateUpdate = true;

    // If there is an active transaction, we need to dispatch the update after the transaction is committed,
    // to avoid flash caused by web process setting root layer too early.
    // If there is no active transaction, likely there is no root layer change or change is committed,
    // then schedule dispatch on runloop observer to collect changes in the same runloop cycle before dispatching.
    if (hasActiveCATransaction) {
        [CATransaction addCommitHandler:[weakThis = WeakPtr { *this }] {
            // We can't call dispatchActivityStateChange directly underneath this commit handler, because it has side-effects
            // that may result in other frameworks trying to install commit handlers for the same phase, which is not allowed.
            // So, dispatch_async here; we only care that the activity state change doesn't apply until after the active commit is complete.
            WorkQueue::mainSingleton().dispatch([weakThis] {
                RefPtr protectedThis { weakThis.get() };
                if (!protectedThis)
                    return;

                protectedThis->dispatchActivityStateChange();
            });
        } forPhase:kCATransactionPhasePostCommit];
        return;
    }

    m_activityStateChangeDispatcher->schedule();
}

void WebPageProxy::addActivityStateUpdateCompletionHandler(CompletionHandler<void()>&& completionHandler)
{
    if (!m_hasScheduledActivityStateUpdate) {
        completionHandler();
        return;
    }

    m_activityStateUpdateCallbacks.append(WTF::move(completionHandler));
}

void WebPageProxy::createTextFragmentDirectiveFromSelection(CompletionHandler<void(URL&&)>&& completionHandler)
{
    if (!hasRunningProcess())
        return;

    sendWithAsyncReplyToFocusedOrMainFrameProcess(Messages::WebPage::CreateTextFragmentDirectiveFromSelection(), Messages::WebPage::CreateTextFragmentDirectiveFromSelection::Reply { WTF::move(completionHandler) });
}

void WebPageProxy::getTextFragmentRanges(CompletionHandler<void(const Vector<EditingRange>&&)>&& completionHandler)
{
    if (!hasRunningProcess()) {
        completionHandler({ });
        return;
    }

    protect(legacyMainFrameProcess())->sendWithAsyncReply(Messages::WebPage::GetTextFragmentRanges(), WTF::move(completionHandler), webPageIDInMainFrameProcess());
}

#if ENABLE(APP_HIGHLIGHTS)
void WebPageProxy::createAppHighlightInSelectedRange(WebCore::CreateNewGroupForHighlight createNewGroup, WebCore::HighlightRequestOriginatedInApp requestOriginatedInApp)
{
    if (RefPtr frame = focusedOrMainFrame())
        createAppHighlightInSelectedRange(frame->frameID(), createNewGroup, requestOriginatedInApp);
}

void WebPageProxy::createAppHighlightInSelectedRange(WebCore::FrameIdentifier frameID, WebCore::CreateNewGroupForHighlight createNewGroup, WebCore::HighlightRequestOriginatedInApp requestOriginatedInApp)
{
    if (!hasRunningProcess())
        return;

    setUpHighlightsObserver();

    auto completionHandler = [this, protectedThis = Ref { *this }] (WebCore::AppHighlight&& highlight) {
        // The web process replies with an empty highlight when there's nothing to highlight, and a request
        // that's cancelled because its process exited gets an empty highlight too. Neither is an error.
        if (highlight.highlight->isEmpty())
            return;
        if (RefPtr pageClient = this->pageClient())
            pageClient->storeAppHighlight(highlight);
    };
    sendWithAsyncReplyToProcessContainingFrame(frameID, Messages::WebPage::CreateAppHighlightInSelectedRange(frameID, createNewGroup, requestOriginatedInApp), Messages::WebPage::CreateAppHighlightInSelectedRange::Reply { WTF::move(completionHandler) });
}

void WebPageProxy::restoreAppHighlightsAndScrollToIndex(const Vector<Ref<SharedMemory>>& highlights, const std::optional<unsigned> index)
{
    if (!hasRunningProcess())
        return;

    auto memoryHandles = WTF::compactMap(highlights, [](auto& highlight) {
        return highlight->createHandle(SharedMemory::Protection::ReadOnly);
    });
    
    setUpHighlightsObserver();

    sendToFocusedOrMainFrameProcess(Messages::WebPage::RestoreAppHighlightsAndScrollToIndex(WTF::move(memoryHandles), index));
}

void WebPageProxy::setAppHighlightsVisibility(WebCore::HighlightVisibility appHighlightsVisibility)
{
    RELEASE_ASSERT(isMainRunLoop());
    
    if (!hasRunningProcess())
        return;

    forEachWebContentProcess([&](auto& process, auto pageID) {
        process.send(Messages::WebPage::SetAppHighlightsVisibility(appHighlightsVisibility), pageID);
    });
}

bool WebPageProxy::appHighlightsVisibility()
{
    return [m_appHighlightsObserver isVisible];
}

CGRect WebPageProxy::appHighlightsOverlayRect()
{
    if (!m_appHighlightsObserver)
        return CGRectNull;
    return [m_appHighlightsObserver visibleFrame];
}

void WebPageProxy::setUpHighlightsObserver()
{
    if (m_appHighlightsObserver)
        return;

    WeakPtr weakThis { *this };
    auto updateAppHighlightsVisibility = ^(BOOL isVisible) {
        ensureOnMainRunLoop([weakThis, isVisible] {
            if (RefPtr protectedThis = weakThis)
                protectedThis->setAppHighlightsVisibility(isVisible ? WebCore::HighlightVisibility::Visible : WebCore::HighlightVisibility::Hidden);
        });
    };
    
    lazyInitialize(m_appHighlightsObserver, adoptNS([allocSYNotesActivationObserverInstance() initWithHandler:updateAppHighlightsVisibility]));
}

#endif

#if ENABLE(APPLE_PAY)

void WebPageProxy::didCompleteApplePayPayment()
{
    uiClient().didCompleteApplePayPayment(*this);
}

#endif

#if ENABLE(APPLE_PAY_REFERENCE_SESSION)

ReferencePaymentUIAllowed WebPageProxy::consumeUserActivationForReferencePayment()
{
    auto lastActivationTimestamp = internals().lastActivationTimestamp;
    auto timeSinceActivation = MonotonicTime::now() - lastActivationTimestamp;
    bool hasRecentActivation = timeSinceActivation < WebCore::LocalDOMWindow::transientActivationDuration();
    bool activationWasConsumed = lastActivationTimestamp <= internals().lastConsumedPaymentUIActivationTimestamp;
    bool hasUserAttention = isViewVisible() && isViewFocused() && isViewWindowActive();
    if (!hasRecentActivation || activationWasConsumed || !hasUserAttention) {
        WEBPAGEPROXY_RELEASE_LOG(ViewState, "consumeUserActivationForReferencePayment: rejected (secondsSinceActivation=%.3f, activationWasConsumed=%d, hasUserAttention=%d)", timeSinceActivation.seconds(), activationWasConsumed, hasUserAttention);
        return ReferencePaymentUIAllowed::No;
    }

    internals().lastConsumedPaymentUIActivationTimestamp = lastActivationTimestamp;
    return ReferencePaymentUIAllowed::Yes;
}

void WebPageProxy::didUseUserActivationForPaymentUI()
{
    internals().lastConsumedPaymentUIActivationTimestamp = internals().lastActivationTimestamp;
}

#endif

#if ENABLE(APPLE_PAY_AMS_UI)

void WebPageProxy::startApplePayAMSUISession(IPC::Untrusted<URL>&& untrustedOriginatingURL, ApplePayAMSUIRequest&& request, CompletionHandler<void(std::optional<bool>&&)>&& completionHandler)
{
    auto originatingURL = WTF::move(untrustedOriginatingURL).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::NeedsReview);

    if (!AppleMediaServicesUILibrary()) {
        completionHandler(std::nullopt);
        return;
    }

    // FIXME: When in element fullscreen, UIClient::presentingViewController() may not return the
    // WKFullScreenViewController even though that is the presenting view controller of the WKWebView.
    // We should call PageClientImpl::presentingViewController() instead.
    RetainPtr presentingViewController = uiClient().presentingViewController();
    if (!presentingViewController) {
        completionHandler(std::nullopt);
        return;
    }

    RetainPtr amsRequest = adoptNS([allocAMSEngagementRequestInstance() initWithRequestDictionary:dynamic_objc_cast<NSDictionary>([NSJSONSerialization JSONObjectWithData:retainPtr([request.engagementRequest.createNSString() dataUsingEncoding:NSUTF8StringEncoding]).get() options:0 error:nil])]);
    [amsRequest setOriginatingURL:originatingURL.createNSURL().get()];

    auto amsBag = retainPtr([getAMSUIEngagementTaskClassSingleton() createBagForSubProfile]);

    m_applePayAMSUISession = adoptNS([allocAMSUIEngagementTaskInstance() initWithRequest:amsRequest.get() bag:amsBag.get() presentingViewController:presentingViewController.get()]);
    [m_applePayAMSUISession setRemotePresentation:YES];

    auto amsResult = retainPtr([m_applePayAMSUISession presentEngagement]);
    [amsResult addFinishBlock:makeBlockPtr([completionHandler = WTF::move(completionHandler)] (AMSEngagementResult *result, NSError *error) mutable {
        if (error) {
            completionHandler(std::nullopt);
            return;
        }

        completionHandler(result);
    }).get()];
}

void WebPageProxy::abortApplePayAMSUISession()
{
    [std::exchange(m_applePayAMSUISession, nullptr) cancel];
}

#endif // ENABLE(APPLE_PAY_AMS_UI)

#if ENABLE(CONTEXT_MENUS)

#if HAVE(TRANSLATION_UI_SERVICES)

bool WebPageProxy::canHandleContextMenuTranslation() const
{
    RefPtr pageClient = this->pageClient();
    return pageClient && pageClient->canHandleContextMenuTranslation();
}

void WebPageProxy::handleContextMenuTranslation(const TranslationContextMenuInfo& info)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->handleContextMenuTranslation(info);
}

#endif // HAVE(TRANSLATION_UI_SERVICES)

#if ENABLE(WRITING_TOOLS)

bool WebPageProxy::canHandleContextMenuWritingTools() const
{
    RefPtr pageClient = this->pageClient();
    return pageClient && pageClient->canHandleContextMenuWritingTools();
}

#endif // ENABLE(WRITING_TOOLS)

#endif // ENABLE(CONTEXT_MENUS)

namespace {

struct NowPlayingSessionReply {
    bool registeredAsNowPlayingApplication { false };
    std::optional<WebCore::NowPlayingInfo> nowPlayingInfo;
    WebCore::NowPlayingSelectionState selectionState;
    bool isInMainFrameProcess { false };
};

}

// The same rule as PlatformMediaSessionManager::bestEligibleSessionForRemoteControls() and
// HTMLMediaElement::selectBestMediaSession(), applied across processes. The page-wide choice is always
// one process's own choice, or none, so the chosen process's cached info is the answer.
static NowPlayingSessionReply* chooseNowPlayingReply(Vector<NowPlayingSessionReply>& replies)
{
    bool hasEligibleAudioVideoSession = std::ranges::any_of(replies, [](auto& reply) {
        return reply.selectionState.hasEligibleAudioVideoSession;
    });

    if (hasEligibleAudioVideoSession) {
        NowPlayingSessionReply* bestReply = nullptr;
        for (auto& reply : replies) {
            auto& candidate = reply.selectionState.bestAudioVideoCandidate;
            if (!candidate)
                continue;
            if (!bestReply) {
                bestReply = &reply;
                continue;
            }
            auto& bestCandidate = *bestReply->selectionState.bestAudioVideoCandidate;
            if (candidate->isLargeEnoughForMainContent != bestCandidate.isLargeEnoughForMainContent) {
                if (candidate->isLargeEnoughForMainContent)
                    bestReply = &reply;
                continue;
            }
            auto interactionTime = candidate->mostRecentUserInteractionTime.value_or(MonotonicTime { });
            auto bestInteractionTime = bestCandidate.mostRecentUserInteractionTime.value_or(MonotonicTime { });
            if (interactionTime > bestInteractionTime || (interactionTime == bestInteractionTime && reply.isInMainFrameProcess))
                bestReply = &reply;
        }
        if (!bestReply)
            return nullptr;

        // Media playing audio in any frame vetoes a hidden, silent choice that it could be confused with.
        auto& bestCandidate = *bestReply->selectionState.bestAudioVideoCandidate;
        bool mayBeConfusedWithMainContent = std::ranges::any_of(replies, [](auto& reply) {
            return reply.selectionState.hasNonCandidateThatMayBeConfusedWithMainContent;
        });
        if (!bestCandidate.isVisibleInViewportOrFullscreen && !bestCandidate.isPlayingAudio && mayBeConfusedWithMainContent)
            return nullptr;
        return bestReply;
    }

    // Web Audio: a playing session first. A single process takes the first session it registered, which
    // processes can't reproduce, so ties go to the main frame's process.
    NowPlayingSessionReply* bestReply = nullptr;
    auto rank = [](const NowPlayingSessionReply& reply) {
        return std::pair { reply.selectionState.hasPlayingWebAudioSession, reply.isInMainFrameProcess };
    };
    for (auto& reply : replies) {
        if (reply.nowPlayingInfo && (!bestReply || rank(reply) > rank(*bestReply)))
            bestReply = &reply;
    }
    return bestReply;
}

void WebPageProxy::requestActiveNowPlayingSessionInfo(CompletionHandler<void(bool, WebCore::NowPlayingInfo&&)>&& callback)
{
    if (!hasRunningProcess()) {
        callback(false, { });
        return;
    }

    // Each process only knows about the media in its own frames, so ask them all and pick the reply a single process would have chosen.
    auto replies = Box<Vector<NowPlayingSessionReply>>::create();
    Ref aggregator = CallbackAggregator::create([replies, callback = WTF::move(callback)] mutable {
        auto* chosenReply = chooseNowPlayingReply(*replies);
        if (!chosenReply || !chosenReply->nowPlayingInfo)
            return callback(false, { });
        callback(chosenReply->registeredAsNowPlayingApplication, WTF::move(*chosenReply->nowPlayingInfo));
    });
    forEachWebContentProcess([&](auto& process, auto pageID) {
        bool isInMainFrameProcess = &process == &legacyMainFrameProcess();
        process.sendWithAsyncReply(Messages::WebPage::RequestActiveNowPlayingSessionInfo(), [aggregator, replies, isInMainFrameProcess](bool registeredAsNowPlayingApplication, std::optional<WebCore::NowPlayingInfo>&& nowPlayingInfo, WebCore::NowPlayingSelectionState&& selectionState) {
            replies->append({ registeredAsNowPlayingApplication, WTF::move(nowPlayingInfo), WTF::move(selectionState), isInMainFrameProcess });
        }, pageID);
    });
}

void WebPageProxy::setLastNavigationWasAppInitiated(ResourceRequest& request)
{
#if ENABLE(APP_PRIVACY_REPORT)
    auto isAppInitiated = [protect(request.nsURLRequest(WebCore::HTTPBodyUpdatePolicy::DoNotUpdateHTTPBody)) attribution] == NSURLRequestAttributionDeveloper;
    if (m_configuration->appInitiatedOverrideValueForTesting() != AttributionOverrideTesting::NoOverride)
        isAppInitiated = m_configuration->appInitiatedOverrideValueForTesting() == AttributionOverrideTesting::AppInitiated;

    request.setIsAppInitiated(isAppInitiated);
    m_lastNavigationWasAppInitiated = isAppInitiated;
#endif
}

void WebPageProxy::lastNavigationWasAppInitiated(CompletionHandler<void(bool)>&& completionHandler)
{
    protect(legacyMainFrameProcess())->sendWithAsyncReply(Messages::WebPage::LastNavigationWasAppInitiated(), WTF::move(completionHandler), webPageIDInMainFrameProcess());
}

void WebPageProxy::grantAccessToAssetServices()
{
    auto handles = SandboxExtension::createHandlesForMachLookup({ "com.apple.mobileassetd.v2"_s }, protect(legacyMainFrameProcess())->auditToken(), SandboxExtension::MachBootstrapOptions::EnableMachBootstrap);
    protect(legacyMainFrameProcess())->send(Messages::WebProcess::GrantAccessToAssetServices(WTF::move(handles)), 0);
}

void WebPageProxy::revokeAccessToAssetServices()
{
    protect(legacyMainFrameProcess())->send(Messages::WebProcess::RevokeAccessToAssetServices(), 0);
}

void WebPageProxy::disableURLSchemeCheckInDataDetectors() const
{
    protect(legacyMainFrameProcess())->send(Messages::WebProcess::DisableURLSchemeCheckInDataDetectors(), 0);
}

#if !ENABLE(REMOVE_XPC_AND_MACH_SANDBOX_EXTENSIONS_IN_WEBCONTENT)
void WebPageProxy::switchFromStaticFontRegistryToUserFontRegistry()
{
    if (auto handles = protect(legacyMainFrameProcess())->fontdMachExtensionHandles())
        protect(legacyMainFrameProcess())->send(Messages::WebProcess::SwitchFromStaticFontRegistryToUserFontRegistry(WTF::move(*handles)), 0);
}
#endif // !ENABLE(REMOVE_XPC_AND_MACH_SANDBOX_EXTENSIONS_IN_WEBCONTENT)

NSDictionary *WebPageProxy::contentsOfUserInterfaceItem(NSString *userInterfaceItem)
{
#if ENABLE(CONTEXT_MENUS)
    RefPtr activeContextMenu = m_activeContextMenu;
    if (activeContextMenu && [userInterfaceItem isEqualToString:@"mediaControlsContextMenu"])
        return @{ userInterfaceItem: activeContextMenu->platformData().get() };
#endif // ENABLE(CONTEXT_MENUS)

#if PLATFORM(MAC)
    if ([userInterfaceItem isEqualToString:@"inspectorHighlight"])
        return @{ userInterfaceItem: frameInspectorHighlightsForTesting().get() };
#endif

    return nil;
}

#if PLATFORM(MAC)
bool WebPageProxy::isQuarantinedAndNotUserApproved(const URL& fileURL)
{
    String filePath = fileURL.fileSystemPath();
    if (!filePath.endsWithIgnoringASCIICase(".webarchive"_s))
        return false;

    RetainPtr nsFileURL = adoptNS([[NSURL alloc] initFileURLWithPath:filePath.createNSString().get()]);

    qtn_file_t qf = qtn_file_alloc();

    int quarantineError = qtn_file_init_with_path(qf, nsFileURL.get().path.fileSystemRepresentation);

    if (quarantineError == ENOENT || quarantineError == QTN_NOT_QUARANTINED)
        return false;

    if (quarantineError) {
        // If we fail to check the quarantine status, assume the file is quarantined and not user approved to be safe.
        WEBPAGEPROXY_RELEASE_LOG(Loading, "isQuarantinedAndNotUserApproved: failed to initialize quarantine file with path.");
        qtn_file_free(qf);
        return true;
    }

    uint32_t fileflags = qtn_file_get_flags(qf);
    qtn_file_free(qf);

    if (fileflags & QTN_FLAG_USER_APPROVED)
        return false;

    return true;
}
#endif

#if ENABLE(MULTI_REPRESENTATION_HEIC)

void WebPageProxy::insertMultiRepresentationHEIC(NSData *data, NSString *altText)
{
    sendToFocusedOrMainFrameProcess(Messages::WebPage::InsertMultiRepresentationHEIC(span(data), altText));
}

#endif

void WebPageProxy::replaceSelectionWithPasteboardData(const PasteboardTypeNames& types, NOESCAPE std::span<const uint8_t> data)
{
    sendToFocusedOrMainFrameProcess(Messages::WebPage::ReplaceSelectionWithPasteboardData(types, data));
}

RetainPtr<WKWebView> WebPageProxy::cocoaView()
{
    return internals().cocoaView.get();
}

void WebPageProxy::setCocoaView(WKWebView *view)
{
    internals().cocoaView = view;
}

#if ENABLE(IMAGE_ANALYSIS)

void WebPageProxy::replaceImageForRemoveBackground(const ElementContext& elementContext, const Vector<String>& types, std::span<const uint8_t> data)
{
    if (RefPtr process = processForElementContext(elementContext))
        process->send(Messages::WebPage::ReplaceImageForRemoveBackground(elementContext, types, data), *elementContext.webPageIdentifier);
}

#endif

bool WebPageProxy::shouldForceForegroundPriorityForClientNavigation() const
{
    // The client may request that we do client navigations at foreground priority, even if the
    // view is not visible, as long as the application is foreground.
    if (!configuration().clientNavigationsRunAtForegroundPriority())
        return false;

    // This setting only applies to background views. There is no need to force foreground
    // priority for foreground views since they get foreground priority by virtue of being
    // visible.
    if (isViewVisible())
        return false;

    RefPtr pageClient = this->pageClient();
    if (!pageClient)
        return false;

    bool canTakeForegroundAssertions = pageClient->canTakeForegroundAssertions();
    WEBPAGEPROXY_RELEASE_LOG(Process, "WebPageProxy::shouldForceForegroundPriorityForClientNavigation() returns %d based on PageClient::canTakeForegroundAssertions()", canTakeForegroundAssertions);
    return canTakeForegroundAssertions;
}

void WebPageProxy::setClientNavigationActivity(API::Navigation& navigation)
{
    ASCIILiteral activityName = "Client navigation"_s;

    Seconds timeout(API::Navigation::navigationActivityTimeout);

    if (protect(preferences())->siteIsolationEnabled()) {
        navigation.setClientNavigationActivity(internals().foregroundProcessActivityGroup(activityName, timeout));
        return;
    }

    Ref legacyMainFrameProcess = m_legacyMainFrameProcess;
    Ref timedActivity = ProcessThrottler::TimedActivity::create(timeout);
    timedActivity->setActivity(protect(legacyMainFrameProcess->throttler())->foregroundActivity(activityName));
    navigation.setClientNavigationActivity(WTF::move(timedActivity));
}

#if HAVE(ESIM_AUTOFILL_SYSTEM_SUPPORT)

bool WebPageProxy::shouldAllowAutoFillForCellularIdentifiers() const
{
    return WebKit::shouldAllowAutoFillForCellularIdentifiers(protect(pageLoadState())->activeURL());
}

#endif

#if ENABLE(EXTENSION_MEDIA_CAPABILITIES)

const MediaCapability* WebPageProxy::mediaCapability() const
{
    return internals().mediaCapability.get();
}

void WebPageProxy::setMediaCapability(RefPtr<MediaCapability>&& capability)
{
    if (RefPtr oldCapability = std::exchange(internals().mediaCapability, nullptr))
        deactivateMediaCapability(*oldCapability);

    internals().mediaCapability = WTF::move(capability);

    if (!internals().mediaCapability) {
        WEBPAGEPROXY_RELEASE_LOG(ProcessCapabilities, "setMediaCapability: clearing media capability");
        protect(legacyMainFrameProcess())->send(Messages::WebPage::SetMediaPlaybackEnvironment({ }, { }), webPageIDInMainFrameProcess());
        return;
    }

    Ref mediaCapability = *internals().mediaCapability;
    WEBPAGEPROXY_RELEASE_LOG(ProcessCapabilities, "setMediaCapability: creating (envID=%{public}s) for URL '%{sensitive}s'", mediaCapability->environmentIdentifier(), mediaCapability->webPageURL());
    protect(legacyMainFrameProcess())->send(Messages::WebPage::SetMediaPlaybackEnvironment(mediaCapability->environmentIdentifier(), mediaCapability->environmentURL()), webPageIDInMainFrameProcess());
}

void WebPageProxy::deactivateMediaCapability(MediaCapability& capability)
{
    WEBPAGEPROXY_RELEASE_LOG(ProcessCapabilities, "deactivateMediaCapability: deactivating (envID=%{public}s) for URL '%{sensitive}s'", capability.environmentIdentifier(), capability.webPageURL());
    Ref processPool = protect(legacyMainFrameProcess())->processPool();
    Ref granter = processPool->extensionCapabilityGranter();
    granter->setMediaCapabilityActive(capability, false);
    granter->revoke(capability, *this);
}

void WebPageProxy::resetMediaCapability()
{
    if (!protect(preferences())->mediaCapabilityGrantsEnabled())
        return;

    URL currentURL { this->currentURL().impl() };

    if (!hasRunningProcess() || !currentURL.isValid()) {
        setMediaCapability(nullptr);
        return;
    }

    RefPtr mediaCapability = this->mediaCapability();
    if (!mediaCapability || !protocolHostAndPortAreEqual(mediaCapability->webPageURL(), currentURL))
        setMediaCapability(MediaCapability::create(WTF::move(currentURL), MediaCapability::Kind::MediaPlayback));
}

void WebPageProxy::updateMediaCapability()
{
    RefPtr mediaCapability = internals().mediaCapability;
    if (!mediaCapability)
        return;

    if (shouldDeactivateMediaCapability()) {
        deactivateMediaCapability(*mediaCapability);
        return;
    }

    Ref processPool = protect(legacyMainFrameProcess())->processPool();

    if (shouldActivateMediaCapability())
        protect(processPool->extensionCapabilityGranter())->setMediaCapabilityActive(*mediaCapability, true);

    if (mediaCapability->isActivatingOrActive())
        protect(processPool->extensionCapabilityGranter())->grant(*mediaCapability, *this);
}

bool WebPageProxy::shouldActivateMediaCapability() const
{
    if (!isViewVisible())
        return false;

    return MediaProducer::needsMediaCapability(internals().mediaState);
}

bool WebPageProxy::shouldDeactivateMediaCapability() const
{
    RefPtr mediaCapability = this->mediaCapability();
    if (!mediaCapability || !mediaCapability->isActivatingOrActive())
        return false;

    if (internals().mediaState & WebCore::MediaProducer::MediaCaptureMask)
        return false;

    if (internals().mediaState.containsAny(MediaProducerMediaState::HasAudioOrVideo))
        return false;

    if (hasValidAudibleActivity())
        return false;

    return true;
}

const MediaCapability* WebPageProxy::displayCaptureCapability() const
{
    return internals().displayCaptureCapability.get();
}

void WebPageProxy::setDisplayCaptureCapability(RefPtr<MediaCapability>&& capability)
{
    if (RefPtr oldCapability = std::exchange(internals().displayCaptureCapability, nullptr))
        deactivateDisplayCaptureCapability(*oldCapability);

    internals().displayCaptureCapability = WTF::move(capability);

    if (!internals().displayCaptureCapability) {
        WEBPAGEPROXY_RELEASE_LOG(ProcessCapabilities, "setDisplayCaptureCapability: clearing capability");
        protect(legacyMainFrameProcess())->send(Messages::WebPage::SetDisplayCaptureEnvironment({ }), webPageIDInMainFrameProcess());
        return;
    }

    WEBPAGEPROXY_RELEASE_LOG(ProcessCapabilities, "setDisplayCaptureCapability: creating (envID=%{public}s) for URL '%{sensitive}s'", internals().displayCaptureCapability->environmentIdentifier(), internals().displayCaptureCapability->webPageURL());
    protect(legacyMainFrameProcess())->send(Messages::WebPage::SetDisplayCaptureEnvironment(protect(internals().displayCaptureCapability)->environmentIdentifier()), webPageIDInMainFrameProcess());
}

void WebPageProxy::deactivateDisplayCaptureCapability(MediaCapability& capability)
{
    WEBPAGEPROXY_RELEASE_LOG(ProcessCapabilities, "deactivateDisplayCaptureCapability: deactivating (envID=%{public}s) for URL '%{sensitive}s'", capability.environmentIdentifier(), capability.webPageURL());
    Ref processPool = protect(legacyMainFrameProcess())->processPool();
    Ref granter = processPool->extensionCapabilityGranter();
    granter->setMediaCapabilityActive(capability, false);
    granter->revoke(capability, *this);
}

void WebPageProxy::resetDisplayCaptureCapability()
{
    if (!protect(preferences())->mediaCapabilityGrantsEnabled())
        return;

    URL currentURL { this->currentURL().impl() };

    if (!hasRunningProcess() || !currentURL.isValid()) {
        setDisplayCaptureCapability(nullptr);
        return;
    }

    RefPtr displayCaptureCapability = this->displayCaptureCapability();
    if (!displayCaptureCapability || !protocolHostAndPortAreEqual(displayCaptureCapability->webPageURL(), currentURL))
        setDisplayCaptureCapability(MediaCapability::create(WTF::move(currentURL), MediaCapability::Kind::DisplayCapture));
}

void WebPageProxy::updateDisplayCaptureCapability()
{
    RefPtr displayCaptureCapability = internals().displayCaptureCapability;
    if (!displayCaptureCapability)
        return;

    if (shouldDeactivateDisplayCaptureCapability()) {
        deactivateDisplayCaptureCapability(*displayCaptureCapability);
        return;
    }

    Ref processPool = protect(legacyMainFrameProcess())->processPool();

    if (shouldActivateDisplayCaptureCapability())
        protect(processPool->extensionCapabilityGranter())->setMediaCapabilityActive(*displayCaptureCapability, true);

    if (displayCaptureCapability->isActivatingOrActive())
        protect(processPool->extensionCapabilityGranter())->grant(*displayCaptureCapability, *this);
}

bool WebPageProxy::hasDisplayCaptureAuthorization() const
{
#if ENABLE(MEDIA_STREAM)
    return m_isPromptingForDisplayCapture || m_hasGrantedDisplayCapture;
#else
    return false;
#endif
}

bool WebPageProxy::shouldActivateDisplayCaptureCapability() const
{
    if (!isViewVisible())
        return false;

    if (!hasDisplayCaptureAuthorization())
        return false;

    return internals().mediaState.containsAny(MediaProducer::DisplayCaptureMask | MediaProducer::IsPromptingForDisplayCaptureMask);
}

bool WebPageProxy::shouldDeactivateDisplayCaptureCapability() const
{
    RefPtr displayCaptureCapability = this->displayCaptureCapability();
    if (!displayCaptureCapability || !displayCaptureCapability->isActivatingOrActive())
        return false;

    if (!hasDisplayCaptureAuthorization())
        return true;

    if (internals().mediaState.containsAny(MediaProducer::DisplayCaptureMask | MediaProducer::IsPromptingForDisplayCaptureMask))
        return false;

    return true;
}
#endif // ENABLE(EXTENSION_MEDIA_CAPABILITIES)

#if ENABLE(WRITING_TOOLS)

void WebPageProxy::setWritingToolsActive(bool active)
{
    if (m_isWritingToolsActive == active)
        return;

    RefPtr pageClient = this->pageClient();
    if (!pageClient)
        return;

    pageClient->writingToolsActiveWillChange();
    m_isWritingToolsActive = active;
    pageClient->writingToolsActiveDidChange();
}

WebCore::WritingTools::Behavior WebPageProxy::writingToolsBehavior() const
{
    if (isEditable())
        return WebCore::WritingTools::Behavior::Complete;

    auto& editorState = this->editorState();
    auto& configuration = this->configuration();

    if (configuration.writingToolsBehavior() == WebCore::WritingTools::Behavior::None || editorState.selectionType == WebCore::SelectionType::None || editorState.isInPasswordField || editorState.isInPlugin)
        return WebCore::WritingTools::Behavior::None;

    if (configuration.writingToolsBehavior() == WebCore::WritingTools::Behavior::Complete && editorState.isContentEditable)
        return WebCore::WritingTools::Behavior::Complete;

    return WebCore::WritingTools::Behavior::Limited;
}

void WebPageProxy::willBeginWritingToolsSession(const std::optional<WebCore::WritingTools::Session>& session, Vector<WebCore::JSHandleIdentifier>&& preservedNodeIdentifiers, CompletionHandler<void(const Vector<WebCore::WritingTools::Context>&)>&& completionHandler)
{
    RefPtr frame = focusedOrMainFrame();
    if (!frame) {
        if (session)
            m_writingToolsSessionFrame = nullptr;
        return completionHandler({ });
    }

    if (session)
        m_writingToolsSessionFrame = frame;
    sendWithAsyncReplyToProcessContainingFrame(frame->frameID(), Messages::WebPage::WillBeginWritingToolsSession(session, WTF::move(preservedNodeIdentifiers)), Messages::WebPage::WillBeginWritingToolsSession::Reply { WTF::move(completionHandler) });
}

void WebPageProxy::didBeginWritingToolsSession(const WebCore::WritingTools::Session& session, const Vector<WebCore::WritingTools::Context>& contexts)
{
    RefPtr frame { m_writingToolsSessionFrame };
    if (!frame)
        return;
    sendToProcessContainingFrame(frame->frameID(), Messages::WebPage::DidBeginWritingToolsSession(session, contexts));
}

void WebPageProxy::proofreadingSessionDidReceiveSuggestions(const WebCore::WritingTools::Session& session, const Vector<WebCore::WritingTools::TextSuggestion>& suggestions, const WebCore::CharacterRange& processedRange, const WebCore::WritingTools::Context& context, bool finished, CompletionHandler<void()>&& completionHandler)
{
    RefPtr frame { m_writingToolsSessionFrame };
    if (!frame)
        return completionHandler();
    sendWithAsyncReplyToProcessContainingFrame(frame->frameID(), Messages::WebPage::ProofreadingSessionDidReceiveSuggestions(session, suggestions, processedRange, context, finished), WTF::move(completionHandler));
}

void WebPageProxy::proofreadingSessionDidUpdateStateForSuggestion(const WebCore::WritingTools::Session& session, WebCore::WritingTools::TextSuggestion::State state, const WebCore::WritingTools::TextSuggestion& suggestion, const WebCore::WritingTools::Context& context)
{
    RefPtr frame { m_writingToolsSessionFrame };
    if (!frame)
        return;
    sendToProcessContainingFrame(frame->frameID(), Messages::WebPage::ProofreadingSessionDidUpdateStateForSuggestion(session, state, suggestion, context));
}

void WebPageProxy::willEndWritingToolsSession(const WebCore::WritingTools::Session& session, bool accepted, CompletionHandler<void()>&& completionHandler)
{
    RefPtr frame { m_writingToolsSessionFrame };
    if (!frame)
        return completionHandler();
    sendWithAsyncReplyToProcessContainingFrame(frame->frameID(), Messages::WebPage::WillEndWritingToolsSession(session, accepted), WTF::move(completionHandler));
}

void WebPageProxy::didEndWritingToolsSession(const WebCore::WritingTools::Session& session, bool accepted, bool hasPendingTextAnimations)
{
    RefPtr frame { m_writingToolsSessionFrame };
    if (!frame)
        return;
    sendToProcessContainingFrame(frame->frameID(), Messages::WebPage::DidEndWritingToolsSession(session, accepted));

    // Keep m_writingToolsSessionFrame alive if composition animations are still running
    if (!hasPendingTextAnimations)
        m_writingToolsSessionFrame = nullptr;
}

void WebPageProxy::compositionSessionDidReceiveTextWithReplacementRange(const WebCore::WritingTools::Session& session, const WebCore::AttributedString& attributedText, const WebCore::CharacterRange& range, const WebCore::WritingTools::Context& context, bool finished, CompletionHandler<void()>&& completionHandler)
{
    RefPtr frame { m_writingToolsSessionFrame };
    if (!frame)
        return completionHandler();
    sendWithAsyncReplyToProcessContainingFrame(frame->frameID(), Messages::WebPage::CompositionSessionDidReceiveTextWithReplacementRange(session, attributedText, range, context, finished), WTF::move(completionHandler));
}

void WebPageProxy::writingToolsSessionDidReceiveAction(const WebCore::WritingTools::Session& session, WebCore::WritingTools::Action action)
{
    RefPtr frame { m_writingToolsSessionFrame };
    if (!frame)
        return;
    sendToProcessContainingFrame(frame->frameID(), Messages::WebPage::WritingToolsSessionDidReceiveAction(session, action));
}

void WebPageProxy::proofreadingSessionSuggestionTextRectsInRootViewCoordinates(const WebCore::CharacterRange& enclosingRangeRelativeToSessionRange, CompletionHandler<void(Vector<WebCore::FloatRect>&&)>&& completionHandler)
{
    RefPtr frame { m_writingToolsSessionFrame };
    if (!frame)
        return completionHandler({ });
    sendWithAsyncReplyToProcessContainingFrame(frame->frameID(), Messages::WebPage::ProofreadingSessionSuggestionTextRectsInRootViewCoordinates(enclosingRangeRelativeToSessionRange), WTF::move(completionHandler));
}

void WebPageProxy::updateTextVisibilityForActiveWritingToolsSession(const WebCore::CharacterRange& rangeRelativeToSessionRange, bool visible, const WTF::UUID& identifier, CompletionHandler<void()>&& completionHandler)
{
    RefPtr frame { m_writingToolsSessionFrame };
    if (!frame)
        return completionHandler();
    sendWithAsyncReplyToProcessContainingFrame(frame->frameID(), Messages::WebPage::UpdateTextVisibilityForActiveWritingToolsSession(rangeRelativeToSessionRange, visible, identifier), WTF::move(completionHandler));
}

void WebPageProxy::textPreviewDataForActiveWritingToolsSession(const WebCore::CharacterRange& rangeRelativeToSessionRange, CompletionHandler<void(RefPtr<WebCore::TextIndicator>&&)>&& completionHandler)
{
    RefPtr frame { m_writingToolsSessionFrame };
    if (!frame)
        return completionHandler(nullptr);
    sendWithAsyncReplyToProcessContainingFrame(frame->frameID(), Messages::WebPage::TextPreviewDataForActiveWritingToolsSession(rangeRelativeToSessionRange), WTF::move(completionHandler));
}

void WebPageProxy::decorateTextReplacementsForActiveWritingToolsSession(const WebCore::CharacterRange& rangeRelativeToSessionRange, CompletionHandler<void()>&& completionHandler)
{
    RefPtr frame { m_writingToolsSessionFrame };
    if (!frame)
        return completionHandler();
    sendWithAsyncReplyToProcessContainingFrame(frame->frameID(), Messages::WebPage::DecorateTextReplacementsForActiveWritingToolsSession(rangeRelativeToSessionRange), WTF::move(completionHandler));
}

void WebPageProxy::setSelectionForActiveWritingToolsSession(const WebCore::CharacterRange& rangeRelativeToSessionRange, CompletionHandler<void()>&& completionHandler)
{
    RefPtr frame { m_writingToolsSessionFrame };
    if (!frame)
        return completionHandler();
    sendWithAsyncReplyToProcessContainingFrame(frame->frameID(), Messages::WebPage::SetSelectionForActiveWritingToolsSession(rangeRelativeToSessionRange), WTF::move(completionHandler));
}

#if ENABLE(WRITING_TOOLS_TEXT_EFFECTS)
void WebPageProxy::addTextEffectForID(IPC::Connection& connection, const WTF::UUID& uuid, WebCore::TextEffectData&& data, RefPtr<WebCore::TextIndicator>&& textIndicator, RefPtr<WebCore::TextIndicator>&& decorationIndicator)
{
    MESSAGE_CHECK(uuid.isValid(), connection);
    MESSAGE_CHECK(!internals().textIndicatorForAnimationID.contains(uuid), connection);

    internals().textIndicatorForAnimationID.add(uuid, textIndicator);
    internals().decorationIndicatorForAnimationID.add(uuid, decorationIndicator);

    if (RefPtr pageClient = this->pageClient())
        pageClient->addTextEffectForID(uuid, WTF::move(data));
}

void WebPageProxy::removeTextEffectForID(IPC::Connection& connection, const WTF::UUID& uuid)
{
    MESSAGE_CHECK(uuid.isValid(), connection);

    if (RefPtr pageClient = this->pageClient())
        pageClient->removeTextEffectForID(uuid);
}
#endif // ENABLE(WRITING_TOOLS_TEXT_EFFECTS)

static bool isValidTextAnimationData(const WebCore::TextAnimationData& styleData)
{
    if (styleData.unanimatedRangeUUID && !styleData.unanimatedRangeUUID->isValid())
        return false;

    if (styleData.style != WebCore::TextAnimationType::Source)
        return true;

    return styleData.destinationAnimationUUID && styleData.destinationAnimationUUID->isValid();
}

void WebPageProxy::addTextAnimationForAnimationID(IPC::Connection& connection, const WTF::UUID& uuid, const WebCore::TextAnimationData& styleData, const RefPtr<WebCore::TextIndicator> textIndicator)
{
    addTextAnimationForAnimationIDWithCompletionHandler(connection, uuid, styleData, textIndicator, { });
}

void WebPageProxy::addTextAnimationForAnimationIDWithCompletionHandler(IPC::Connection& connection, const WTF::UUID& uuid, const WebCore::TextAnimationData& styleData, const RefPtr<WebCore::TextIndicator> textIndicator, CompletionHandler<void(WebCore::TextAnimationRunMode)>&& completionHandler)
{
    if (completionHandler) {
        MESSAGE_CHECK_COMPLETION(uuid.isValid(), connection, completionHandler({ }));
        MESSAGE_CHECK_COMPLETION(isValidTextAnimationData(styleData), connection, completionHandler({ }));
    } else {
        MESSAGE_CHECK(uuid.isValid(), connection);
        MESSAGE_CHECK(isValidTextAnimationData(styleData), connection);
    }

    internals().textIndicatorForAnimationID.add(uuid, textIndicator);
    WeakPtr process = WebProcessProxy::fromConnection(connection);
    internals().processForTextAnimationID.add(uuid, process);

    if (auto unanimatedRangeUUID = styleData.unanimatedRangeUUID) {
        internals().processForTextAnimationID.set(*unanimatedRangeUUID, process);
        internals().unanimatedRangeIDForTextAnimationID.set(uuid, *unanimatedRangeUUID);
    }

    if (completionHandler)
        internals().completionHandlerForAnimationID.add(uuid, WTF::move(completionHandler));

#if PLATFORM(IOS_FAMILY)
    // The shape of the iOS API requires us to have stored this completionHandler when we call into the WebProcess
    // to replace the text and generate the text indicator of the replacement text.
    if (auto destinationAnimationCompletionHandler = internals().completionHandlerForDestinationTextIndicatorForSourceID.take(uuid))
        destinationAnimationCompletionHandler(textIndicator);

    // Storing and sending information for the different shaped SPI on iOS.
    if (styleData.runMode == WebCore::TextAnimationRunMode::RunAnimation) {
        if (styleData.style == WebCore::TextAnimationType::Source)
            internals().sourceAnimationIDtoDestinationAnimationID.add(*styleData.destinationAnimationUUID, uuid);

        if (styleData.style == WebCore::TextAnimationType::Final) {
            if (auto sourceAnimationID = internals().sourceAnimationIDtoDestinationAnimationID.take(uuid)) {
                if (auto completionHandler = internals().completionHandlerForDestinationTextIndicatorForSourceID.take(sourceAnimationID))
                    completionHandler(textIndicator);
            }
        }
    }
#endif

    if (RefPtr pageClient = this->pageClient())
        pageClient->addTextAnimationForAnimationID(uuid, styleData);
}

void WebPageProxy::callCompletionHandlerForAnimationID(const WTF::UUID& uuid, WebCore::TextAnimationRunMode runMode)
{
    if (!hasRunningProcess())
        return;

    if (auto completionHandler = internals().completionHandlerForAnimationID.take(uuid))
        completionHandler(runMode);
}

#if PLATFORM(IOS_FAMILY)
void WebPageProxy::storeDestinationCompletionHandlerForAnimationID(const WTF::UUID& destinationAnimationUUID, CompletionHandler<void(RefPtr<WebCore::TextIndicator>&&)>&& completionHandler)
{
    internals().completionHandlerForDestinationTextIndicatorForSourceID.add(destinationAnimationUUID, WTF::move(completionHandler));
}
#endif

void WebPageProxy::getTextIndicatorForID(const WTF::UUID& uuid, CompletionHandler<void(RefPtr<WebCore::TextIndicator>&&)>&& completionHandler)
{
    if (!hasRunningProcess()) {
        completionHandler(nullptr);
        return;
    }

    RefPtr textIndicator = internals().textIndicatorForAnimationID.get(uuid);

    if (textIndicator) {
        completionHandler(WTF::move(textIndicator));
        return;
    }

    // FIXME: This shouldn't be reached/called anymore. Verify and remove.
    protect(legacyMainFrameProcess())->sendWithAsyncReply(Messages::WebPage::CreateTextIndicatorForTextAnimationID(uuid), WTF::move(completionHandler), webPageIDInMainFrameProcess());
}

void WebPageProxy::updateUnderlyingTextVisibilityForTextAnimationID(const WTF::UUID& uuid, bool visible, CompletionHandler<void()>&& completionHandler)
{
    if (!hasRunningProcess()) {
        completionHandler();
        return;
    }

    RefPtr process = internals().processForTextAnimationID.get(uuid);
    if (!process) {
        completionHandler();
        return;
    }

    auto pageID = webPageIDInProcess(*process);
    if (!hasWebPageInProcess(*process, pageID)) {
        completionHandler();
        return;
    }

    process->sendWithAsyncReply(Messages::WebPage::UpdateUnderlyingTextVisibilityForTextAnimationID(uuid, visible), WTF::move(completionHandler), pageID);
}

void WebPageProxy::didEndPartialIntelligenceTextAnimationImpl()
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->didEndPartialIntelligenceTextAnimation();
}

void WebPageProxy::didEndPartialIntelligenceTextAnimation(IPC::Connection&)
{
    didEndPartialIntelligenceTextAnimationImpl();
}

void WebPageProxy::showWritingToolsAffordance(IPC::Connection&)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->showWritingToolsAffordance();
}

#if ENABLE(WRITING_TOOLS_TEXT_EFFECTS)
void WebPageProxy::updateUnderlyingTextVisibilityForTextEffectID(const WTF::UUID& uuid, bool visible, CompletionHandler<void()>&& completionHandler)
{
    if (!hasRunningProcess()) {
        completionHandler();
        return;
    }

    protect(legacyMainFrameProcess())->sendWithAsyncReply(Messages::WebPage::UpdateUnderlyingTextVisibilityForTextEffectID(uuid, visible), WTF::move(completionHandler), webPageIDInMainFrameProcess());
}

void WebPageProxy::textIndicatorForTextEffectID(const WTF::UUID& uuid, CompletionHandler<void(RefPtr<WebCore::TextIndicator>&&)>&& completionHandler)
{
    if (!hasRunningProcess()) {
        completionHandler(nullptr);
        return;
    }

    auto maybeTextIndicator = internals().textIndicatorForAnimationID.takeOptional(uuid);
    if (RefPtr textIndicator = maybeTextIndicator.value_or(nullptr)) {
        completionHandler(WTF::move(textIndicator));
        return;
    }

    // Fallback if we are missing the indicator.
    protect(legacyMainFrameProcess())->sendWithAsyncReply(Messages::WebPage::CreateTextIndicatorForTextEffectID(uuid), WTF::move(completionHandler), webPageIDInMainFrameProcess());
}

void WebPageProxy::decorationIndicatorForTextEffectID(const WTF::UUID& uuid, CompletionHandler<void(RefPtr<WebCore::TextIndicator>&&)>&& completionHandler)
{
    if (!hasRunningProcess()) {
        completionHandler(nullptr);
        return;
    }

    RefPtr decorationIndicator = internals().decorationIndicatorForAnimationID.get(uuid);
    completionHandler(WTF::move(decorationIndicator));
}
#endif // ENABLE(WRITING_TOOLS_TEXT_EFFECTS)

bool WebPageProxy::writingToolsTextReplacementsFinished()
{
    if (RefPtr pageClient = this->pageClient())
        return pageClient->writingToolsTextReplacementsFinished();
    return true;
}

void WebPageProxy::intelligenceTextAnimationsDidComplete()
{
    if (!hasRunningProcess())
        return;

    RefPtr frame = m_writingToolsSessionFrame;
    if (!frame)
        return;

    sendToProcessContainingFrame(frame->frameID(), Messages::WebPage::IntelligenceTextAnimationsDidComplete());

    if (!m_isWritingToolsActive)
        m_writingToolsSessionFrame = nullptr;
}

void WebPageProxy::removeTextAnimationForAnimationID(IPC::Connection& connection, const WTF::UUID& uuid)
{
    MESSAGE_CHECK(uuid.isValid(), connection);

    auto& processForTextAnimationID = internals().processForTextAnimationID;
    if (processForTextAnimationID.get(uuid) != WebProcessProxy::fromConnection(connection).ptr())
        return;

    processForTextAnimationID.remove(uuid);

    if (auto unanimatedRangeUUID = internals().unanimatedRangeIDForTextAnimationID.takeOptional(uuid))
        processForTextAnimationID.remove(*unanimatedRangeUUID);

    if (RefPtr pageClient = this->pageClient())
        pageClient->removeTextAnimationForAnimationID(uuid);
}

void WebPageProxy::proofreadingSessionShowDetailsForSuggestionWithIDRelativeToRect(IPC::Connection& connection, const WebCore::WritingTools::TextSuggestion::ID& replacementID, WebCore::IntRect selectionBoundsInRootView)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->proofreadingSessionShowDetailsForSuggestionWithIDRelativeToRect(replacementID, selectionBoundsInRootView);
}

void WebPageProxy::proofreadingSessionUpdateStateForSuggestionWithID(IPC::Connection& connection, WebCore::WritingTools::TextSuggestion::State state, const WebCore::WritingTools::TextSuggestion::ID& replacementID)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->proofreadingSessionUpdateStateForSuggestionWithID(state, replacementID);
}

#endif // ENABLE(WRITING_TOOLS)

void WebPageProxy::createTextIndicatorForElementWithID(const String& elementID, CompletionHandler<void(RefPtr<WebCore::TextIndicator>&&)>&& completionHandler)
{
    if (!hasRunningProcess()) {
        completionHandler(nil);
        return;
    }

    auto mainFrameProcessResult = Box<RefPtr<WebCore::TextIndicator>>::create();
    auto otherProcessesResult = Box<RefPtr<WebCore::TextIndicator>>::create();
    Ref aggregator = CallbackAggregator::create([mainFrameProcessResult, otherProcessesResult, completionHandler = WTF::move(completionHandler)] mutable {
        completionHandler(*mainFrameProcessResult ? WTF::move(*mainFrameProcessResult) : WTF::move(*otherProcessesResult));
    });
    forEachWebContentProcess([&](auto& process, auto pageID) {
        auto result = &process == &legacyMainFrameProcess() ? mainFrameProcessResult : otherProcessesResult;
        process.sendWithAsyncReply(Messages::WebPage::CreateTextIndicatorForElementWithID(elementID), [aggregator, result](RefPtr<WebCore::TextIndicator>&& textIndicator) {
            if (textIndicator && !*result)
                *result = WTF::move(textIndicator);
        }, pageID);
    });
}

void WebPageProxy::setTextIndicatorFromFrame(FrameIdentifier frameID, RefPtr<WebCore::TextIndicator>&& textIndicator, WebCore::TextIndicatorLifetime lifetime)
{
    RefPtr frame = WebFrameProxy::webFrame(frameID);
    if (!frame)
        return;

    if (!textIndicator || !pageClient())
        return;

    setTextIndicator(WTF::move(textIndicator), lifetime);
    m_textIndicatorIsFromWebProcess = true;
}

void WebPageProxy::setTextIndicator(RefPtr<WebCore::TextIndicator>&& textIndicator, WebCore::TextIndicatorLifetime lifetime)
{
    RefPtr pageClient = this->pageClient();
    if (!pageClient)
        return;

    RetainPtr<CALayer> installationLayer = pageClient->textIndicatorInstallationLayer();

    teardownTextIndicatorLayer();
    m_textIndicatorFadeTimer.stop();

    m_textIndicator = textIndicator;
    m_textIndicatorLifetime = lifetime;
    m_textIndicatorIsFromWebProcess = false;

    CGRect frame = m_textIndicator->textBoundingRectInRootViewCoordinates();
    m_textIndicatorLayer = adoptNS([[WebTextIndicatorLayer alloc] initWithFrame:frame
        textIndicator:m_textIndicator margin:CGSizeZero offset:CGPointZero]);

    [installationLayer addSublayer:m_textIndicatorLayer.get()];

    if (m_textIndicator->presentationTransition() != WebCore::TextIndicatorPresentationTransition::None)
        [m_textIndicatorLayer present];

    if ((TextIndicatorLifetime)lifetime == TextIndicatorLifetime::Temporary && !m_isTextIndicatorFadeSuspendedForTesting)
        m_textIndicatorFadeTimer.startOneShot(WebCore::timeBeforeFadeStarts);
}

void WebPageProxy::updateTextIndicatorFromFrame(FrameIdentifier frameID, RefPtr<WebCore::TextIndicator>&& textIndicator)
{
    RefPtr frame = WebFrameProxy::webFrame(frameID);
    if (!frame)
        return;

    if (!textIndicator)
        return;

    updateTextIndicator(WTF::move(textIndicator));
}

void WebPageProxy::updateTextIndicator(RefPtr<WebCore::TextIndicator>&& textIndicator)
{
    if (m_textIndicator && m_textIndicatorLayer)
        [m_textIndicatorLayer updateWithFrame:m_textIndicator->textBoundingRectInRootViewCoordinates() textIndicator:textIndicator.get() margin:CGSizeZero offset:CGPointZero updatingIndicator:YES];
}

void WebPageProxy::clearTextIndicator()
{
    clearTextIndicatorWithAnimation(WebCore::TextIndicatorDismissalAnimation::FadeOut);
}

// A web process sends a permanent text indicator only from FindIndicator and only while the find overlay shows.
void WebPageProxy::clearFindIndicatorShownWithFindOverlay()
{
    if (RefPtr drawingArea { m_drawingArea })
        drawingArea->clearFindControllerTextIndicator();

    if (!m_textIndicatorIsFromWebProcess || m_textIndicatorLifetime != TextIndicatorLifetime::Permanent)
        return;

    m_textIndicatorIsFromWebProcess = false;
    clearTextIndicatorWithAnimation(WebCore::TextIndicatorDismissalAnimation::FadeOut);
}

void WebPageProxy::clearTextIndicatorWithAnimation(WebCore::TextIndicatorDismissalAnimation animation)
{
    if ([m_textIndicatorLayer isFadingOut])
        return;

    RefPtr textIndicator = m_textIndicator;

    if (textIndicator && textIndicator->wantsManualAnimation() && [m_textIndicatorLayer hasCompletedAnimation] && animation == WebCore::TextIndicatorDismissalAnimation::FadeOut) {
        startTextIndicatorFadeOut();
        return;
    }

    teardownTextIndicatorLayer();
}

void WebPageProxy::setTextIndicatorAnimationProgress(float animationProgress)
{
    if (!m_textIndicator)
        return;

    [m_textIndicatorLayer setAnimationProgress:animationProgress];
}

void WebPageProxy::teardownTextIndicatorLayer()
{
    [m_textIndicatorLayer removeFromSuperlayer];
    m_textIndicatorLayer = nil;
}

void WebPageProxy::startTextIndicatorFadeOut()
{
    [m_textIndicatorLayer setFadingOut:YES];

    [m_textIndicatorLayer hideWithCompletionHandler:[weakThis = WeakPtr { *this }] {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;
        protectedThis->teardownTextIndicatorLayer();
    }];
}

#if ENABLE(VIDEO_PRESENTATION_MODE)

void WebPageProxy::playPredominantOrNowPlayingMediaSession(CompletionHandler<void(bool)>&& completion)
{
    if (tryToSendCommandToActiveControlledVideo(PlatformMediaSession::RemoteControlCommandType::PlayCommand)) {
        completion(true);
        return;
    }

    protect(legacyMainFrameProcess())->sendWithAsyncReply(Messages::WebPage::StartPlayingPredominantVideo(), WTF::move(completion), webPageIDInMainFrameProcess());
}

void WebPageProxy::pauseNowPlayingMediaSession(CompletionHandler<void(bool)>&& completion)
{
    completion(tryToSendCommandToActiveControlledVideo(PlatformMediaSession::RemoteControlCommandType::PauseCommand));
}

bool WebPageProxy::tryToSendCommandToActiveControlledVideo(PlatformMediaSession::RemoteControlCommandType command)
{
    if (!hasActiveVideoForControlsManager())
        return false;

    CheckedPtr model = protect(protect(playbackSessionManager())->controlsManagerInterface())->playbackSessionModel();
    if (!model)
        return false;

    model->sendRemoteCommand(command, { });
    return true;
}

#endif // ENABLE(VIDEO_PRESENTATION_MODE)

void WebPageProxy::getInformationFromImageData(Vector<uint8_t>&& data, CompletionHandler<void(std::expected<std::pair<String, Vector<IntSize>>, WebCore::ImageDecodingError>&&)>&& completionHandler)
{
    if (isClosed())
        return completionHandler(makeUnexpected(WebCore::ImageDecodingError::Internal));

    protect(ensureRunningProcess())->sendWithAsyncReply(Messages::WebPage::GetInformationFromImageData(WTF::move(data)), [preventProcessShutdownScope = protect(legacyMainFrameProcess())->shutdownPreventingScope(), completionHandler = WTF::move(completionHandler)] (auto result) mutable {
        completionHandler(WTF::move(result));
    }, webPageIDInMainFrameProcess());
}

void WebPageProxy::getImageMetadata(Vector<uint8_t>&& data, CompletionHandler<void(std::expected<Vector<std::pair<String, float>>, WebCore::ImageDecodingError>&&)>&& completionHandler)
{
    if (isClosed())
        return completionHandler(makeUnexpected(WebCore::ImageDecodingError::Internal));

    protect(ensureRunningProcess())->sendWithAsyncReply(Messages::WebPage::GetImageMetadata(WTF::move(data)), [preventProcessShutdownScope = protect(legacyMainFrameProcess())->shutdownPreventingScope(), completionHandler = WTF::move(completionHandler)] (auto result) mutable {
        completionHandler(WTF::move(result));
    }, webPageIDInMainFrameProcess());
}

void WebPageProxy::createIconDataFromImageData(Ref<WebCore::SharedBuffer>&& buffer, const Vector<unsigned>& lengths, CompletionHandler<void(RefPtr<WebCore::SharedBuffer>&&)>&& completionHandler)
{
    if (isClosed())
        return completionHandler(nullptr);

    // Supported ICO image sizes by ImageIO.
    constexpr std::array<unsigned, 5> availableLengths { { 16, 32, 48, 128, 256 } };
    auto targetLengths = lengths.isEmpty() ? std::span { availableLengths } : lengths;

    protect(ensureRunningProcess())->sendWithAsyncReply(Messages::WebPage::CreateBitmapsFromImageData(WTF::move(buffer), targetLengths), [preventProcessShutdownScope = protect(legacyMainFrameProcess())->shutdownPreventingScope(), completionHandler = WTF::move(completionHandler)] (auto bitmaps) mutable {
        if (bitmaps.isEmpty())
            return completionHandler(nullptr);

        completionHandler(createIconDataFromBitmaps(WTF::move(bitmaps)));
    }, webPageIDInMainFrameProcess());
}

void WebPageProxy::decodeImageData(Ref<WebCore::SharedBuffer>&& buffer, std::optional<WebCore::FloatSize> preferredSize, CompletionHandler<void(RefPtr<WebCore::ShareableBitmap>&&)>&& completionHandler)
{
    if (isClosed())
        return completionHandler(nullptr);

    protect(ensureRunningProcess())->sendWithAsyncReply(Messages::WebPage::DecodeImageData(WTF::move(buffer), preferredSize), [preventProcessShutdownScope = protect(legacyMainFrameProcess())->shutdownPreventingScope(), completionHandler = WTF::move(completionHandler)] (auto result) mutable {
        completionHandler(WTF::move(result));
    }, webPageIDInMainFrameProcess());
}

void WebPageProxy::getWebArchiveData(CompletionHandler<void(API::Data*)>&& completionHandler)
{
    RefPtr mainFrame = m_mainFrame;
    if (!mainFrame) {
        // Return blank page data for backforward compatibility; see rdar://127469660.
        launchInitialProcessIfNecessary();
        protect(legacyMainFrameProcess())->sendWithAsyncReply(Messages::WebPage::GetWebArchiveData(), [completionHandler = WTF::move(completionHandler)](auto&& result) mutable {
            if (!result)
                return completionHandler(nullptr);

            completionHandler(API::Data::create(result->span()).ptr());
        }, webPageIDInMainFrameProcess());
        return;
    }

    getWebArchiveDataWithFrame(*mainFrame, WTF::move(completionHandler));
}

void WebPageProxy::getWebArchiveDataWithFrame(WebFrameProxy& frame, CompletionHandler<void(API::Data*)>&& completionHandler)
{
    return getWebArchiveDataWithSelectedFrames(frame, std::nullopt, WTF::move(completionHandler));
}

void WebPageProxy::getWebArchiveDataWithSelectedFrames(WebFrameProxy& rootFrame, const std::optional<HashSet<WebCore::FrameIdentifier>>& selectedFrameIdentifiers, CompletionHandler<void(API::Data*)>&& completionHandler)
{
    getWebArchiveForFrameTree(rootFrame, selectedFrameIdentifiers, { }, { }, [completionHandler = WTF::move(completionHandler)](auto webArchive) mutable {
        if (!webArchive)
            return completionHandler(nullptr);

        RetainPtr data = webArchive->rawDataRepresentation();
        if (!data)
            return completionHandler(nullptr);
        completionHandler(API::Data::create(span(data.get())).ptr());
    });
}

void WebPageProxy::getWebArchiveForFrameTree(WebFrameProxy& rootFrame, const std::optional<HashSet<WebCore::FrameIdentifier>>& selectedFrameIdentifiers, const Vector<WebCore::MarkupExclusionRule>& markupExclusionRules, const String& mainResourceFileName, CompletionHandler<void(RefPtr<WebCore::LegacyWebArchive>&&)>&& completionHandler)
{
    if (selectedFrameIdentifiers && !selectedFrameIdentifiers->contains(rootFrame.frameID()))
        return completionHandler(nullptr);

    auto callbackAggregator = LegacyWebArchiveCallbackAggregator::create(rootFrame.frameID(), { }, WTF::move(completionHandler));
    HashMap<Ref<WebProcessProxy>, Vector<WebCore::FrameIdentifier>> processFrames;
    RefPtr currentFrame = &rootFrame;
    while (currentFrame) {
        if (!selectedFrameIdentifiers || selectedFrameIdentifiers->contains(currentFrame->frameID())) {
            processFrames.ensure(protect(currentFrame->process()), [&] {
                return Vector<WebCore::FrameIdentifier> { };
            }).iterator->value.append(currentFrame->frameID());
        }

        currentFrame = currentFrame->traverseNext().frame;
    }

    for (auto& [process, frameIDs] : borrow(processFrames)) {
        Ref protectedProcess = process;
        protectedProcess->sendWithAsyncReply(Messages::WebPage::GetWebArchivesForFrames(frameIDs, markupExclusionRules, mainResourceFileName), [frameIDs, callbackAggregator](auto&& result) {
            {
                Borrow borrowedResult { result };
                for (auto& frameID : borrowedResult.keys()) {
                    if (!frameIDs.contains(frameID))
                        return;
                }
            }

            callbackAggregator->addResult(WTF::move(result));
        }, webPageIDInProcess(protectedProcess));
    }
}

static bool validateFrameIdentifiersForAttributedStringCollection(FrameIdentifier rootFrameIdentifier, const Vector<FrameIdentifier>& frameIdentifiers)
{
    auto isInSubtree = [&](WebFrameProxy& frame) {
        for (RefPtr ancestor = &frame; ancestor; ancestor = ancestor->parentFrame()) {
            if (ancestor->frameID() == rootFrameIdentifier)
                return true;
        }
        return false;
    };

    for (auto identifier : borrow(frameIdentifiers)) {
        if (identifier == rootFrameIdentifier)
            continue;

        RefPtr frame = WebFrameProxy::webFrame(identifier);
        if (frame && !isInSubtree(*frame))
            return false;
    }

    return true;
}

void WebPageProxy::getAttributedStringsForRemoteFrames(IPC::Connection& connection, FrameIdentifier rootFrameIdentifier, const Vector<FrameIdentifier>& frameIdentifiers, CompletionHandler<void(HashMap<FrameIdentifier, AttributedString>&&)>&& completionHandler)
{
    if (!hasRunningProcess() || frameIdentifiers.isEmpty()) {
        completionHandler({ });
        return;
    }

    RefPtr rootFrame = WebFrameProxy::webFrame(rootFrameIdentifier);
    MESSAGE_CHECK_COMPLETION(rootFrame && rootFrame->page() == this && &rootFrame->process() == WebProcessProxy::fromConnection(connection).ptr(), connection, completionHandler({ }));
    MESSAGE_CHECK_COMPLETION(validateFrameIdentifiersForAttributedStringCollection(rootFrameIdentifier, frameIdentifiers), connection, completionHandler({ }));

    Ref senderProcess = WebProcessProxy::fromConnection(connection);

    unsigned frameCountInRootSubtree = 1;
    for (RefPtr frame = rootFrame->traverseNext(rootFrame.get()); frame; frame = frame->traverseNext(rootFrame.get()))
        ++frameCountInRootSubtree;

    HashMap<Ref<WebProcessProxy>, Vector<FrameIdentifier>> processFrames;
    HashSet<FrameIdentifier> expandedSubframes;
    HashSet<FrameIdentifier> collectedFrames;
    for (auto frameIdentifier : borrow(frameIdentifiers)) {
        RefPtr selectedSubframe = WebFrameProxy::webFrame(frameIdentifier);
        if (!selectedSubframe || selectedSubframe->page() != this)
            continue;

        if (!expandedSubframes.add(frameIdentifier).isNewEntry)
            continue;

        if (expandedSubframes.size() > frameCountInRootSubtree)
            break;

        for (RefPtr frame = selectedSubframe; frame; frame = frame->traverseNext(selectedSubframe.get())) {
            if (&frame->process() == senderProcess.ptr())
                continue;

            if (!collectedFrames.add(frame->frameID()).isNewEntry)
                continue;

            processFrames.ensure(protect(frame->process()), [] {
                return Vector<FrameIdentifier> { };
            }).iterator->value.append(frame->frameID());
        }
    }

    if (processFrames.isEmpty()) {
        completionHandler({ });
        return;
    }

    class AttributedStringMapCallbackAggregator final : public RefCounted<AttributedStringMapCallbackAggregator> {
    public:
        static Ref<AttributedStringMapCallbackAggregator> create(CompletionHandler<void(HashMap<FrameIdentifier, AttributedString>&&)>&& completionHandler)
        {
            return adoptRef(*new AttributedStringMapCallbackAggregator(WTF::move(completionHandler)));
        }

        ~AttributedStringMapCallbackAggregator()
        {
            m_completionHandler(WTF::move(m_result));
        }

        void addResult(HashMap<FrameIdentifier, AttributedString>&& result)
        {
            for (auto&& [frameIdentifier, attributedString] : borrow(result))
                m_result.set(frameIdentifier, WTF::move(attributedString));
        }

    private:
        AttributedStringMapCallbackAggregator(CompletionHandler<void(HashMap<FrameIdentifier, AttributedString>&&)>&& completionHandler)
            : m_completionHandler(WTF::move(completionHandler))
        {
        }

        HashMap<FrameIdentifier, AttributedString> m_result;
        CompletionHandler<void(HashMap<FrameIdentifier, AttributedString>&&)> m_completionHandler;
    };

    Ref aggregator = AttributedStringMapCallbackAggregator::create(WTF::move(completionHandler));
    for (auto& [process, frameIDs] : borrow(processFrames)) {
        Ref protectedProcess = process;
        protectedProcess->sendWithAsyncReply(Messages::WebPage::GetContentsAsAttributedStringForFrames(frameIDs), [frameIDs, aggregator](auto&& result) {
            if (result.size() <= frameIDs.size())
                aggregator->addResult(WTF::move(result));
        }, webPageIDInProcess(protectedProcess));
    }
}

String WebPageProxy::presentingApplicationBundleIdentifier() const
{
    if (std::optional auditToken = presentingApplicationAuditToken()) {
        NSError *error = nil;
        RetainPtr bundleProxy = [LSBundleProxy bundleProxyWithAuditToken:*auditToken error:&error];
        if (error)
            RELEASE_LOG_ERROR(WebRTC, "Failed to get attribution bundleID from audit token with error: %@.", error.localizedDescription);
        else
            return bundleProxy.get().bundleIdentifier;
    }
#if PLATFORM(MAC)
    else
        return [NSRunningApplication currentApplication].bundleIdentifier;
#endif

    return { };
}

#if PLATFORM(MAC)
NSDictionary *WebPageProxy::getAccessibilityWebProcessDebugInfo()
{
    const Seconds messageTimeout(2);
    auto sendResult = protect(legacyMainFrameProcess())->sendSync(Messages::WebPage::GetAccessibilityWebProcessDebugInfo(), webPageIDInMainFrameProcess(), messageTimeout);

    if (!sendResult.succeeded())
        return @{ };

    auto [result] = sendResult.takeReplyOr(WebCore::AXDebugInfo({ }));

    return @{
        @"axIsEnabled": [NSNumber numberWithBool:!WebCore::isAccessibilityModeOff(result.accessibilityMode)],
        @"axIsThreadInitialized": [NSNumber numberWithBool:result.accessibilityMode == WebCore::AccessibilityMode::AXThread],
        @"axLiveTree": result.liveTree.createNSString().get(),
        @"axIsolatedTree": result.isolatedTree.createNSString().get(),
        @"warnings": createNSArray(result.warnings).get(),
        @"axWebProcessRemoteHash": [NSNumber numberWithUnsignedInteger:result.remoteTokenHash],
        @"axWebProcessLocalHash": [NSNumber numberWithUnsignedInteger:result.webProcessLocalTokenHash]
    };
}

NSArray *WebPageProxy::getAccessibilityWebProcessDebugInfoForAllProcesses()
{
    const Seconds messageTimeout(5);
    RetainPtr<NSMutableArray<NSDictionary *>> allResults = adoptNS([[NSMutableArray alloc] init]);

    forEachWebContentProcess([&](auto& webProcess, auto pageID) {
        auto sendResult = webProcess.sendSync(Messages::WebPage::GetAccessibilityWebProcessDebugInfo(), pageID, messageTimeout);
        if (!sendResult.succeeded())
            return;

        auto [result] = sendResult.takeReplyOr(WebCore::AXDebugInfo({ }));

        [allResults addObject:@{
            @"pid": [NSNumber numberWithInt:webProcess.processID()],
            @"axIsEnabled": [NSNumber numberWithBool:!WebCore::isAccessibilityModeOff(result.accessibilityMode)],
            @"axIsThreadInitialized": [NSNumber numberWithBool:result.accessibilityMode == WebCore::AccessibilityMode::AXThread],
            @"axLiveTree": result.liveTree.createNSString().get(),
            @"axIsolatedTree": result.isolatedTree.createNSString().get(),
            @"warnings": createNSArray(result.warnings).get(),
            @"axWebProcessRemoteHash": [NSNumber numberWithUnsignedInteger:result.remoteTokenHash],
            @"axWebProcessLocalHash": [NSNumber numberWithUnsignedInteger:result.webProcessLocalTokenHash]
        }];
    });

    return allResults.autorelease();
}

#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
void WebPageProxy::clearAccessibilityIsolatedTree()
{
    forEachWebContentProcess([&](auto& webProcess, auto pageID) {
        webProcess.send(Messages::WebPage::ClearAccessibilityIsolatedTree(), pageID);
    });
}
#endif
#endif // PLATFORM(MAC)

void WebPageProxy::selectWithGesture(std::optional<WebCore::FrameIdentifier> frameID, IntPoint point, GestureType gestureType, GestureRecognizerState gestureState, bool isInteractingWithFocusedElement, SelectWithGestureCompletionHandler&& callback)
{
    if (!hasRunningProcess())
        return callback({ });

    sendWithAsyncReplyToProcessContainingFrame(frameID, Messages::WebPage::SelectWithGesture(frameID, point, gestureType, gestureState, isInteractingWithFocusedElement), ReplyWithConnection<Messages::WebPage::SelectWithGesture> { [weakThis = WeakPtr { *this }, frameID, pointInContentViewCoordinates = point, gestureType, gestureState, isInteractingWithFocusedElement, callback = WTF::move(callback)](IPC::Connection* connection, SelectWithGestureResult result, std::optional<WebCore::RemoteUserInputEventData> remoteUserInputEventData) mutable {
        RefPtr protectedThis = weakThis.get();
        if (RefPtr targetFrame = protectedThis && remoteUserInputEventData ? protectedThis->frameForRemoteUserInputEventRedispatch(connection, frameID, remoteUserInputEventData->targetFrameID) : nullptr) {
            // The gesture landed on a cross-origin frame; re-dispatch it into that frame's process.
            // Keep reporting the original gesture location in content-view coordinates: the subframe
            // reports the point in its own coordinates, but selectionChangedWithGesture() (UIKit)
            // expects content-view coordinates.
            protectedThis->selectWithGesture(targetFrame->frameID(), roundedIntPoint(FloatPoint { remoteUserInputEventData->transformedPoint }), gestureType, gestureState, isInteractingWithFocusedElement,
                [pointInContentViewCoordinates, callback = WTF::move(callback)](SelectWithGestureResult result) mutable {
                result.point = pointInContentViewCoordinates;
                callback(WTF::move(result));
            });
            return;
        }
        callback(WTF::move(result));
    } });
}

void WebPageProxy::didReceivePositionInformation(const InteractionInformationAtPosition& info, std::optional<WebCore::FrameIdentifier> frameID)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->positionInformationDidChange(info, frameID);
}

std::optional<std::pair<IPC::AsyncReplyID, Ref<IPC::Connection>>> WebPageProxy::takeOutstandingPositionInformationReply()
{
    auto outstandingRequest = std::exchange(internals().outstandingPositionInformationRequest, std::nullopt);
    if (!outstandingRequest)
        return std::nullopt;

    RefPtr process = outstandingRequest->process.get();
    if (!process || !process->hasConnection())
        return std::nullopt;
    return { { outstandingRequest->replyID, process->connection() } };
}

void WebPageProxy::requestPositionInformation(const InteractionInformationRequest& request)
{
    auto& outstandingRequest = internals().outstandingPositionInformationRequest;
    if (outstandingRequest && outstandingRequest->request.isValidForRequest(request))
        return;

    requestPositionInformationInFrame(std::nullopt, request.point, request);
}

void WebPageProxy::requestPositionInformationInFrame(std::optional<WebCore::FrameIdentifier> frameID, WebCore::IntPoint pointInFrameRootViewCoordinates, const InteractionInformationRequest& request)
{
    auto requestInFrame = request;
    requestInFrame.point = pointInFrameRootViewCoordinates;

    Ref process = processContainingFrame(frameID);
    auto replyID = process->sendWithAsyncReply(Messages::WebPage::RequestPositionInformation(frameID, requestInFrame), [weakThis = WeakPtr { *this }, frameID, request](IPC::Connection* connection, Variant<InteractionInformationAtPosition, WebCore::RemoteUserInputEventData>&& reply) {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;

        auto& outstandingRequest = protectedThis->internals().outstandingPositionInformationRequest;
        if (outstandingRequest && outstandingRequest->request.isValidForRequest(request))
            outstandingRequest = std::nullopt;

        WTF::switchOn(WTF::move(reply), [&](InteractionInformationAtPosition&& information) {
            // The process that answered echoed the request back with its point converted out of and
            // back into main frame coordinates. Report it exactly as it was asked instead, so that
            // callers can match the information against their own request.
            information.request = request;
            protectedThis->didReceivePositionInformation(information, frameID);
        }, [&](WebCore::RemoteUserInputEventData&& remoteUserInputEventData) {
            if (RefPtr targetFrame = protectedThis->frameForRemoteUserInputEventRedispatch(connection, frameID, remoteUserInputEventData.targetFrameID))
                protectedThis->requestPositionInformationInFrame(targetFrame->frameID(), roundedIntPoint(FloatPoint { remoteUserInputEventData.transformedPoint }), request);
        });
    }, webPageIDInProcessForFrame(frameID));

    if (replyID)
        internals().outstandingPositionInformationRequest = { { request, *replyID, process } };
}

void WebPageProxy::selectPositionAtPoint(std::optional<WebCore::FrameIdentifier> frameID, WebCore::IntPoint point, bool isInteractingWithFocusedElement, CompletionHandler<void()>&& callbackFunction)
{
    if (!hasRunningProcess()) {
        callbackFunction();
        return;
    }

    Ref process = processContainingFrame(frameID);
    auto backgroundActivity = protect(process->throttler())->backgroundActivity("WebPageProxy::selectPositionAtPoint"_s);
    sendWithAsyncReplyToProcessContainingFrame(frameID, Messages::WebPage::SelectPositionAtPoint(frameID, point, isInteractingWithFocusedElement), ReplyWithConnection<Messages::WebPage::SelectPositionAtPoint> { [weakThis = WeakPtr { *this }, frameID, isInteractingWithFocusedElement, callbackFunction = WTF::move(callbackFunction), backgroundActivity = WTF::move(backgroundActivity)](IPC::Connection* connection, std::optional<WebCore::RemoteUserInputEventData> remoteUserInputEventData) mutable {
        RefPtr protectedThis = weakThis.get();
        if (RefPtr targetFrame = protectedThis && remoteUserInputEventData ? protectedThis->frameForRemoteUserInputEventRedispatch(connection, frameID, remoteUserInputEventData->targetFrameID) : nullptr) {
            // The gesture landed on a cross-origin frame; re-dispatch it into that frame's process.
            protectedThis->selectPositionAtPoint(targetFrame->frameID(), roundedIntPoint(FloatPoint { remoteUserInputEventData->transformedPoint }), isInteractingWithFocusedElement, WTF::move(callbackFunction));
            return;
        }
        callbackFunction();
    } });
}

void WebPageProxy::updateSelectionWithTouches(WebCore::IntPoint point, SelectionTouch touches, bool baseIsStart, CompletionHandler<void(const WebCore::IntPoint&, SelectionTouch, OptionSet<SelectionFlags>)>&& callback)
{
    if (!hasRunningProcess())
        return callback(WebCore::IntPoint(), SelectionTouch::Started, { });

    RefPtr focusedFrame = focusedOrMainFrame();
    sendWithAsyncReplyToProcessContainingFrame(focusedFrame ? std::optional(focusedFrame->frameID()) : std::nullopt, Messages::WebPage::UpdateSelectionWithTouches(point, touches, baseIsStart), Messages::WebPage::UpdateSelectionWithTouches::Reply { WTF::move(callback) });
}

void WebPageProxy::updateSelectionWithTouch(WebCore::IntPoint point, SelectionTouch touch, bool baseIsStart, CompletionHandler<void(bool)>&& completionHandler)
{
    updateSelectionWithTouches(point, touch, baseIsStart, [completionHandler = WTF::move(completionHandler)](const WebCore::IntPoint&, SelectionTouch, OptionSet<SelectionFlags> flags) mutable {
        completionHandler(flags.contains(SelectionFlags::SelectionFlipped));
    });
}

void WebPageProxy::selectTextWithGranularityAtPoint(std::optional<WebCore::FrameIdentifier> frameID, WebCore::IntPoint point, WebCore::TextGranularity granularity, bool isInteractingWithFocusedElement, CompletionHandler<void(bool preventedByPage)>&& callbackFunction)
{
    if (!hasRunningProcess()) {
        callbackFunction(false);
        return;
    }

    sendWithAsyncReplyToProcessContainingFrame(frameID, Messages::WebPage::SelectTextWithGranularityAtPoint(frameID, point, granularity, isInteractingWithFocusedElement), ReplyWithConnection<Messages::WebPage::SelectTextWithGranularityAtPoint> { [weakThis = WeakPtr { *this }, frameID, granularity, isInteractingWithFocusedElement, callbackFunction = WTF::move(callbackFunction)](IPC::Connection* connection, std::optional<WebCore::RemoteUserInputEventData> remoteUserInputEventData, bool preventedByPage) mutable {
        RefPtr protectedThis = weakThis.get();
        if (RefPtr targetFrame = protectedThis && remoteUserInputEventData ? protectedThis->frameForRemoteUserInputEventRedispatch(connection, frameID, remoteUserInputEventData->targetFrameID) : nullptr) {
            // The gesture landed on a cross-origin frame; re-dispatch it into that frame's process.
            protectedThis->selectTextWithGranularityAtPoint(targetFrame->frameID(), roundedIntPoint(FloatPoint { remoteUserInputEventData->transformedPoint }), granularity, isInteractingWithFocusedElement, WTF::move(callbackFunction));
            return;
        }
        callbackFunction(preventedByPage);
    } });
}

void WebPageProxy::updateSelectionWithExtentPoint(WebCore::IntPoint point, bool isInteractingWithFocusedElement, RespectSelectionAnchor respectSelectionAnchor, CompletionHandler<void(bool)>&& callback)
{
    RefPtr focusedFrame = focusedOrMainFrame();
    sendWithAsyncReplyToProcessContainingFrame(focusedFrame ? std::optional(focusedFrame->frameID()) : std::nullopt, Messages::WebPage::UpdateSelectionWithExtentPoint(point, isInteractingWithFocusedElement, respectSelectionAnchor), Messages::WebPage::UpdateSelectionWithExtentPoint::Reply { WTF::move(callback) });
}

void WebPageProxy::updateSelectionWithExtentPointAndBoundary(WebCore::IntPoint point, WebCore::TextGranularity granularity, bool isInteractingWithFocusedElement, TextInteractionSource source, SelectionExtentAnchor anchor, CompletionHandler<void(bool)>&& callback)
{
    RefPtr focusedFrame = focusedOrMainFrame();
    sendWithAsyncReplyToProcessContainingFrame(focusedFrame ? std::optional(focusedFrame->frameID()) : std::nullopt, Messages::WebPage::UpdateSelectionWithExtentPointAndBoundary(point, granularity, isInteractingWithFocusedElement, source, anchor), Messages::WebPage::UpdateSelectionWithExtentPointAndBoundary::Reply { WTF::move(callback) });
}

void WebPageProxy::updateSelectionWithExtentPointAndBoundary(WebCore::IntPoint point, WebCore::TextGranularity granularity, bool isInteractingWithFocusedElement, TextInteractionSource source, CompletionHandler<void(bool)>&& callback)
{
    updateSelectionWithExtentPointAndBoundary(point, granularity, isInteractingWithFocusedElement, source, SelectionExtentAnchor::GestureStart, WTF::move(callback));
}

void WebPageProxy::startAutoscrollAtPosition(const WebCore::FloatPoint& positionInWindow)
{
    if (m_autoscrollState == AutoscrollState::Inactive)
        m_autoscrollState = AutoscrollState::Pending;

    sendWithAsyncReplyToFocusedOrMainFrameProcess(Messages::WebPage::StartAutoscrollAtPosition(positionInWindow), Messages::WebPage::StartAutoscrollAtPosition::Reply { [weakThis = WeakPtr { *this }](bool didStartAutoscrolling) {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis || protectedThis->m_autoscrollState == AutoscrollState::Inactive)
            return;

        protectedThis->m_autoscrollState = didStartAutoscrolling ? AutoscrollState::Active : AutoscrollState::Inactive;
    } });
}

void WebPageProxy::cancelAutoscroll()
{
    m_autoscrollState = AutoscrollState::Inactive;
    sendToFocusedOrMainFrameProcess(Messages::WebPage::CancelAutoscroll());
}

#if ENABLE(UI_SIDE_COMPOSITING)

bool WebPageProxy::updateLayoutViewportParameters(const MainFrameData& mainFrameData)
{
    if (internals().baseLayoutViewportSize == mainFrameData.baseLayoutViewportSize
        && internals().minStableLayoutViewportOrigin == mainFrameData.minStableLayoutViewportOrigin
        && internals().maxStableLayoutViewportOrigin == mainFrameData.maxStableLayoutViewportOrigin)
        return false;
    internals().baseLayoutViewportSize = mainFrameData.baseLayoutViewportSize;
    internals().minStableLayoutViewportOrigin = mainFrameData.minStableLayoutViewportOrigin;
    internals().maxStableLayoutViewportOrigin = mainFrameData.maxStableLayoutViewportOrigin;
    LOG_WITH_STREAM(VisibleRects, stream << "WebPageProxy::updateLayoutViewportParameters: baseLayoutViewportSize: " << internals().baseLayoutViewportSize << " minStableLayoutViewportOrigin: " << internals().minStableLayoutViewportOrigin << " maxStableLayoutViewportOrigin: " << internals().maxStableLayoutViewportOrigin);
    return true;
}

void WebPageProxy::updateVisibleContentRects(const VisibleContentRectUpdateInfo& visibleContentRectUpdate, bool sendEvenIfUnchanged)
{
    if (visibleContentRectUpdate == internals().lastVisibleContentRectUpdate && !sendEvenIfUnchanged)
        return;

    internals().lastVisibleContentRectUpdate = visibleContentRectUpdate;
#if PLATFORM(IOS_FAMILY)
    updateUnobscuredSafeAreaInsets(visibleContentRectUpdate.unobscuredSafeAreaInsets());
#endif

    if (!hasRunningProcess())
        return;

    protect(m_legacyMainFrameProcess)->send(Messages::ViewUpdateDispatcher::VisibleContentRectUpdate(webPageIDInMainFrameProcess(), visibleContentRectUpdate), 0);
}

void WebPageProxy::updateVisibleContentRectsLocally(const VisibleContentRectUpdateInfo& visibleContentRectUpdate)
{
    internals().lastVisibleContentRectUpdate = visibleContentRectUpdate;
}

#if PLATFORM(MAC)
bool WebPageProxy::isRedundantUnstableVisibleContentRectUpdate(const VisibleContentRectUpdateInfo& visibleContentRectUpdate) const
{
    const auto& lastUpdate = internals().lastVisibleContentRectUpdate;
    if (!lastUpdate || !lastUpdate->inStableState() || visibleContentRectUpdate.inStableState())
        return false;
    return equalIgnoringViewStability(*lastUpdate, visibleContentRectUpdate);
}
#endif

FloatRect WebPageProxy::updateVisibleContentRectsAndAdjustLayers(const VisibleContentRectUpdateInfo& visibleContentRectUpdate, bool sendEvenIfUnchanged)
{
    updateVisibleContentRects(visibleContentRectUpdate, sendEvenIfUnchanged);

    auto layoutViewport = unconstrainedLayoutViewportRect();
    adjustLayersForLayoutViewport(unobscuredContentRect().location(), layoutViewport, displayedContentScale());
    return layoutViewport;
}

void WebPageProxy::resendLastVisibleContentRects()
{
    if (internals().lastVisibleContentRectUpdate)
        protect(m_legacyMainFrameProcess)->send(Messages::ViewUpdateDispatcher::VisibleContentRectUpdate(webPageIDInMainFrameProcess(), *internals().lastVisibleContentRectUpdate), 0);
}

double WebPageProxy::displayedContentScale() const
{
    if (internals().lastVisibleContentRectUpdate)
        return internals().lastVisibleContentRectUpdate->scale();
    return 1;
}

FloatRect WebPageProxy::exposedContentRect() const
{
    if (internals().lastVisibleContentRectUpdate)
        return internals().lastVisibleContentRectUpdate->exposedContentRect();
    return { };
}

FloatRect WebPageProxy::unobscuredContentRect() const
{
    if (internals().lastVisibleContentRectUpdate)
        return internals().lastVisibleContentRectUpdate->unobscuredContentRect();
    return { };
}

bool WebPageProxy::inStableState() const
{
    if (internals().lastVisibleContentRectUpdate)
        return internals().lastVisibleContentRectUpdate->inStableState();
    return false;
}

FloatRect WebPageProxy::unobscuredContentRectRespectingInputViewBounds() const
{
    if (internals().lastVisibleContentRectUpdate)
        return internals().lastVisibleContentRectUpdate->unobscuredContentRectRespectingInputViewBounds();
    return { };
}

FloatRect WebPageProxy::layoutViewportRect() const
{
    if (internals().lastVisibleContentRectUpdate)
        return internals().lastVisibleContentRectUpdate->layoutViewportRect();
    return { };
}

static inline float adjustedUnexposedEdge(float documentEdge, float exposedRectEdge, float factor)
{
    if (exposedRectEdge < documentEdge)
        return documentEdge - factor * (documentEdge - exposedRectEdge);

    return exposedRectEdge;
}

static inline float adjustedUnexposedMaxEdge(float documentEdge, float exposedRectEdge, float factor)
{
    if (exposedRectEdge > documentEdge)
        return documentEdge + factor * (exposedRectEdge - documentEdge);

    return exposedRectEdge;
}

WebCore::FloatRect WebPageProxy::computeLayoutViewportRect(const FloatRect& unobscuredContentRect, const FloatRect& unobscuredContentRectRespectingInputViewBounds, const FloatRect& currentLayoutViewportRect, double displayedContentScale, LayoutViewportConstraint constraint) const
{
    RefPtr pageClient = this->pageClient();
    if (!pageClient)
        return { };

    FloatRect constrainedUnobscuredRect = unobscuredContentRect;
    FloatRect documentRect = pageClient->documentRect();

    if (constraint == LayoutViewportConstraint::ConstrainedToDocumentRect)
        constrainedUnobscuredRect.intersect(documentRect);

    double minimumScale = pageClient->minimumZoomScale();
    bool isBelowMinimumScale = displayedContentScale < minimumScale && !WebKit::scalesAreEssentiallyEqual(displayedContentScale, minimumScale);

    // Below the minimum scale the viewport's off-document edges get pulled back onto the document, so fixed
    // elements stay with the page as it shrinks inside the view.
    if (isBelowMinimumScale) {
        const CGFloat slope = 12;
        CGFloat factor = std::max<CGFloat>(1 - slope * (minimumScale - displayedContentScale), 0);

        constrainedUnobscuredRect.setX(adjustedUnexposedEdge(documentRect.x(), constrainedUnobscuredRect.x(), factor));
        constrainedUnobscuredRect.setY(adjustedUnexposedEdge(documentRect.y(), constrainedUnobscuredRect.y(), factor));
        constrainedUnobscuredRect.setWidth(adjustedUnexposedMaxEdge(documentRect.maxX(), constrainedUnobscuredRect.maxX(), factor) - constrainedUnobscuredRect.x());
        constrainedUnobscuredRect.setHeight(adjustedUnexposedMaxEdge(documentRect.maxY(), constrainedUnobscuredRect.maxY(), factor) - constrainedUnobscuredRect.y());
    }

#if PLATFORM(IOS_FAMILY)
    // interactive-widget comes from the meta viewport tag, so it only applies where META_VIEWPORT is on.
    bool resizesContent = pageClient->viewportMetaTagInteractiveWidget() == WebCore::InteractiveWidgetValue::ResizesContent;
#else
    bool resizesContent = false;
#endif
    FloatRect sizeSourceRect = resizesContent ? unobscuredContentRectRespectingInputViewBounds : unobscuredContentRect;
    FloatSize constrainedSize = isBelowMinimumScale ? constrainedUnobscuredRect.size() : sizeSourceRect.size();

    FloatRect unobscuredContentRectForViewport = isBelowMinimumScale ? constrainedUnobscuredRect : unobscuredContentRectRespectingInputViewBounds;

    double heightExpansionFactor = internals().allowsLayoutViewportHeightExpansion ? protect(m_preferences)->layoutViewportHeightExpansionFactor() : 0;
    auto layoutViewportSize = LocalFrameView::expandedLayoutViewportSize(internals().baseLayoutViewportSize, LayoutSize(documentRect.size()), heightExpansionFactor);

    auto minStableOrigin = internals().minStableLayoutViewportOrigin;
    auto maxStableOrigin = internals().maxStableLayoutViewportOrigin;

#if PLATFORM(MAC)
    // Mac only: iOS needs the web process's values, which subtract headerHeight() + footerHeight(). We can't
    // work those out here.
    if (delegatesScalingToUIProcess() && displayedContentScale > 0) {
        // The web process reports these limits unscaled, so they're far too small once zoomed (the X limit is
        // 0 on a viewport-width document, and scaling 0 doesn't help). Recompute them from the same document
        // rect and the zoomed viewport size.
        auto zoomedViewportSize = unobscuredContentRect.size();
        maxStableOrigin = LayoutPoint {
            std::max<float>(0, documentRect.maxX() - zoomedViewportSize.width()),
            std::max<float>(0, documentRect.maxY() - zoomedViewportSize.height())
        };
        minStableOrigin = LayoutPoint { documentRect.location() };
    }
#endif

    FloatRect layoutViewportRect = LocalFrameView::computeUpdatedLayoutViewportRect(LayoutRect(currentLayoutViewportRect), LayoutRect(documentRect), LayoutSize(constrainedSize), LayoutRect(unobscuredContentRectForViewport), layoutViewportSize, minStableOrigin, maxStableOrigin, constraint);

    if (layoutViewportRect != currentLayoutViewportRect)
        LOG_WITH_STREAM(VisibleRects, stream << "WebPageProxy::computeLayoutViewportRect: new layout viewport  " << layoutViewportRect);
    return layoutViewportRect;
}

FloatRect WebPageProxy::unconstrainedLayoutViewportRect() const
{
    return computeLayoutViewportRect(unobscuredContentRect(), unobscuredContentRectRespectingInputViewBounds(), layoutViewportRect(), displayedContentScale(), LayoutViewportConstraint::Unconstrained);
}

#endif // ENABLE(UI_SIDE_COMPOSITING)

#if ENABLE(TWO_PHASE_CLICKS)

void WebPageProxy::potentialTapAtPosition(std::optional<WebCore::FrameIdentifier> remoteFrameID, const WebCore::FloatPoint& position, bool shouldRequestMagnificationInformation, WebKit::TapIdentifier requestID, WebEventInputSource inputSource)
{
    hideValidationMessage();
    if (!remoteFrameID)
        internals().potentialTap = Internals::PotentialTap { requestID };
    sendWithAsyncReplyToProcessContainingFrame(remoteFrameID, Messages::WebPage::PotentialTapAtPosition(remoteFrameID, requestID, position, shouldRequestMagnificationInformation, inputSource), ReplyWithConnection<Messages::WebPage::PotentialTapAtPosition> { [weakThis = WeakPtr { *this }, remoteFrameID, shouldRequestMagnificationInformation, requestID, inputSource](IPC::Connection* connection, std::optional<WebCore::RemoteUserInputEventData> data) {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis || !data)
            return;
        RefPtr targetFrame = protectedThis->frameForRemoteUserInputEventRedispatch(connection, remoteFrameID, data->targetFrameID);
        if (!targetFrame)
            return;
        auto& potentialTap = protectedThis->internals().potentialTap;
        if (!potentialTap || potentialTap->identifier != requestID)
            return;
        potentialTap->forwardedFrameIDs.append(targetFrame->frameID());
        protectedThis->potentialTapAtPosition(targetFrame->frameID(), FloatPoint(data->transformedPoint), shouldRequestMagnificationInformation, requestID, inputSource);
    } });
}

void WebPageProxy::commitPotentialTap(std::optional<WebCore::FrameIdentifier> remoteFrameID, OptionSet<WebEventModifier> modifiers, TransactionID layerTreeTransactionIdAtLastTouchStart, WebCore::PointerID pointerId, CompletesDoubleClick completesDoubleClick)
{
    if (RefPtr frame = remoteFrameID ? WebFrameProxy::webFrame(*remoteFrameID) : m_mainFrame.get())
        frame->notifyActivated(MonotonicTime::now());

    if (auto& potentialTap = internals().potentialTap; !remoteFrameID && potentialTap)
        potentialTap->isCommitted = true;

    sendWithAsyncReplyToProcessContainingFrame(remoteFrameID, Messages::WebPage::CommitPotentialTap(remoteFrameID, modifiers, layerTreeTransactionIdAtLastTouchStart, pointerId, completesDoubleClick), ReplyWithConnection<Messages::WebPage::CommitPotentialTap> { [weakThis = WeakPtr { *this }, remoteFrameID, modifiers, layerTreeTransactionIdAtLastTouchStart, pointerId, completesDoubleClick](IPC::Connection* connection, std::optional<WebCore::FrameIdentifier> targetFrameID) {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis || !targetFrameID)
            return;
        RefPtr targetFrame = protectedThis->frameForRemoteUserInputEventRedispatch(connection, remoteFrameID, *targetFrameID);
        if (!targetFrame) {
            // The replying process has already dropped its potential tap, so no process will end this one.
            protectedThis->commitPotentialTapFailed();
            return;
        }
        protectedThis->commitPotentialTap(targetFrame->frameID(), modifiers, layerTreeTransactionIdAtLastTouchStart, pointerId, completesDoubleClick);
    } });
}

void WebPageProxy::cancelPotentialTap()
{
    Ref mainFrameProcess = legacyMainFrameProcess();
    mainFrameProcess->send(Messages::WebPage::CancelPotentialTap(), webPageIDInMainFrameProcess());

    auto& potentialTap = internals().potentialTap;
    if (!potentialTap || potentialTap->isCommitted)
        return;

    auto forwardedFrameIDs = WTF::move(potentialTap->forwardedFrameIDs);
    potentialTap = std::nullopt;

    Vector<Ref<WebProcessProxy>> notifiedProcesses { WTF::move(mainFrameProcess) };
    for (auto frameID : forwardedFrameIDs) {
        Ref process = processContainingFrame(frameID);
        if (notifiedProcesses.containsIf([&](auto& notifiedProcess) { return notifiedProcess.ptr() == process.ptr(); }))
            continue;
        process->send(Messages::WebPage::CancelPotentialTap(), webPageIDInProcess(process));
        notifiedProcesses.append(WTF::move(process));
    }
}

void WebPageProxy::didGetTapHighlightGeometries(WebKit::TapIdentifier requestID, const WebCore::Color& color, const Vector<WebCore::FloatQuad>& highlightedQuads, WebCore::CornerRadii&& cornerRadii, bool nodeHasBuiltInClickHandling)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->didGetTapHighlightGeometries(requestID, color, highlightedQuads, WTF::move(cornerRadii), nodeHasBuiltInClickHandling);
}

void WebPageProxy::commitPotentialTapFailed()
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->commitPotentialTapFailed();
}

void WebPageProxy::handleDoubleTapForDoubleClickAtPoint(const WebCore::IntPoint& point, OptionSet<WebEventModifier> modifiers, TransactionID layerTreeTransactionIdAtLastInteractionStart, WebEventInputSource inputSource, WebMouseEventSyntheticClickType syntheticClickType)
{
    handleDoubleTapForDoubleClickAtPointInFrame(std::nullopt, point, modifiers, layerTreeTransactionIdAtLastInteractionStart, inputSource, syntheticClickType);
}

void WebPageProxy::handleDoubleTapForDoubleClickAtPointInFrame(std::optional<WebCore::FrameIdentifier> frameID, const WebCore::IntPoint& point, OptionSet<WebEventModifier> modifiers, TransactionID layerTreeTransactionIdAtLastInteractionStart, WebEventInputSource inputSource, WebMouseEventSyntheticClickType syntheticClickType)
{
    RefPtr frame = frameID ? WebFrameProxy::webFrame(*frameID) : m_mainFrame.get();
    if (!frame || frame->page() != this)
        return;

    frame->notifyActivated(MonotonicTime::now());

    sendWithAsyncReplyToProcessContainingFrame(frameID, Messages::WebPage::HandleDoubleTapForDoubleClickAtPoint(frameID, point, modifiers, layerTreeTransactionIdAtLastInteractionStart, inputSource, syntheticClickType), ReplyWithConnection<Messages::WebPage::HandleDoubleTapForDoubleClickAtPoint> { [weakThis = WeakPtr { *this }, frameID, modifiers, layerTreeTransactionIdAtLastInteractionStart, inputSource, syntheticClickType](IPC::Connection* connection, std::optional<WebCore::RemoteUserInputEventData> remoteUserInputEventData) {
        RefPtr protectedThis = weakThis;
        if (!protectedThis || !remoteUserInputEventData)
            return;
        RefPtr targetFrame = protectedThis->frameForRemoteUserInputEventRedispatch(connection, frameID, remoteUserInputEventData->targetFrameID);
        if (!targetFrame)
            return;
        protectedThis->handleDoubleTapForDoubleClickAtPointInFrame(targetFrame->frameID(), roundedIntPoint(FloatPoint { remoteUserInputEventData->transformedPoint }), modifiers, layerTreeTransactionIdAtLastInteractionStart, inputSource, syntheticClickType);
    } });
}

void WebPageProxy::didNotHandleTapAsClick(const WebCore::IntPoint& point)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->didNotHandleTapAsClick(point);

#if PLATFORM(IOS_FAMILY)
    m_uiClient->didNotHandleTapAsClick(point);
#endif
}

void WebPageProxy::didHandleTapAsHover()
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->didHandleTapAsHover();
}

#if HAVE(APPKIT_GESTURES_SUPPORT)
void WebPageProxy::setHoverActivatedByClickBounds(std::optional<WebCore::IntRect>&& bounds)
{
    m_hoverActivatedByClickBounds = WTF::move(bounds);
}
#endif

void WebPageProxy::didCompleteSyntheticClick()
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->didCompleteSyntheticClick();
}

void WebPageProxy::disableDoubleTapGesturesDuringTapIfNecessary(WebKit::TapIdentifier requestID)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->disableDoubleTapGesturesDuringTapIfNecessary(requestID);
}

void WebPageProxy::handleSmartMagnificationInformationForPotentialTap(WebKit::TapIdentifier requestID, const WebCore::FloatRect& renderRect, bool fitEntireRect, double viewportMinimumScale, double viewportMaximumScale, bool nodeIsRootLevel, bool nodeIsPluginElement)
{
    if (RefPtr pageClient = this->pageClient())
        pageClient->handleSmartMagnificationInformationForPotentialTap(requestID, renderRect, fitEntireRect, viewportMinimumScale, viewportMaximumScale, nodeIsRootLevel, nodeIsPluginElement);
}

void WebPageProxy::isPotentialTapInProgress(CompletionHandler<void(bool)>&& completion)
{
    completion(protect(pageClient())->isPotentialTapInProgress());
}

#endif // ENABLE(TWO_PHASE_CLICKS)

} // namespace WebKit

#undef MESSAGE_CHECK_COMPLETION
#undef MESSAGE_CHECK
