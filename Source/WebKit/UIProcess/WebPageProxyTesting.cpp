/*
 * Copyright (C) 2024 Apple Inc. All rights reserved.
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
#include "WebPageProxyTesting.h"

#include "BrowsingContextGroup.h"
#include "Connection.h"
#include "MessageSenderInlines.h"
#include "NetworkProcessMessages.h"
#include "SessionState.h"
#include "WebBackForwardList.h"
#include "WebBackForwardListFrameItem.h"
#include "WebFrameProxy.h"
#include "WebPageMessages.h"
#include "WebPageProxy.h"
#include "WebPageTestingMessages.h"
#include "WebProcessMessages.h"
#include "WebProcessPool.h"
#include "WebProcessProxy.h"
#include <WebCore/IntPoint.h>
#include <wtf/CallbackAggregator.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/StringBuilder.h>

#if PLATFORM(COCOA) && ENABLE(MEDIA_STREAM)
#include "DisplayCaptureSessionManager.h"
#endif

#if ENABLE(PHONE_NUMBER_POSSESSION)
#include "WebPhoneNumberPossessionCoordinatorProxy.h"
#endif

#if ENABLE(EXTENSION_MEDIA_CAPABILITIES)
#include "MediaCapability.h"
#endif

namespace WebKit {
using namespace WebCore;

WTF_MAKE_TZONE_ALLOCATED_IMPL(WebPageProxyTesting);

WebPageProxyTesting::WebPageProxyTesting(WebPageProxy& page)
    : m_page(page)
{
}

bool WebPageProxyTesting::sendMessage(UniqueRef<IPC::Encoder>&& encoder, OptionSet<IPC::SendOption> sendOptions)
{
    return protect(protect(page())->legacyMainFrameProcess())->sendMessage(WTF::move(encoder), sendOptions);
}

bool WebPageProxyTesting::sendMessageWithAsyncReply(UniqueRef<IPC::Encoder>&& encoder, AsyncReplyHandler handler, OptionSet<IPC::SendOption> sendOptions)
{
    return protect(protect(page())->legacyMainFrameProcess())->sendMessage(WTF::move(encoder), sendOptions, WTF::move(handler));
}

IPC::Connection* WebPageProxyTesting::messageSenderConnection() const
{
    return &page().legacyMainFrameProcess().connection();
}

uint64_t WebPageProxyTesting::messageSenderDestinationID() const
{
    return page().webPageIDInMainFrameProcess().toUInt64();
}

void WebPageProxyTesting::dispatchActivityStateUpdate()
{
    RunLoop::currentSingleton().dispatch([protectedPage = protect(page())] {
        protectedPage->updateActivityState();
        protectedPage->dispatchActivityStateChange();
    });
}

void WebPageProxyTesting::isLayerTreeFrozen(CompletionHandler<void(bool)>&& completionHandler)
{
    sendWithAsyncReply(Messages::WebPageTesting::IsLayerTreeFrozen(), WTF::move(completionHandler));
}

void WebPageProxyTesting::isLayerTreeFrozen(FrameIdentifier frameID, CompletionHandler<void(bool)>&& completionHandler)
{
    Ref page = m_page;
    Ref process = page->processContainingFrame(frameID);
    process->sendWithAsyncReply(Messages::WebPageTesting::IsLayerTreeFrozen(), WTF::move(completionHandler), page->webPageIDInProcess(process.get()));
}

void WebPageProxyTesting::numberOfLiveDocuments(CompletionHandler<void(uint64_t)>&& completionHandler)
{
    sendWithAsyncReply(Messages::WebPageTesting::NumberOfLiveDocuments(), WTF::move(completionHandler));
}

void WebPageProxyTesting::enabledJSCTiers(CompletionHandler<void(Vector<String>&&)>&& completionHandler)
{
    sendWithAsyncReply(Messages::WebPageTesting::EnabledJSCTiers(), WTF::move(completionHandler));
}

void WebPageProxyTesting::setDisplayForTesting(uint32_t displayID, unsigned nominalFramesPerSecond)
{
    m_displayNominalFramesPerSecondOverride = nominalFramesPerSecond;
    protect(page())->windowScreenDidChange(displayID);
}

void WebPageProxyTesting::preferredRenderingUpdateIntervalsInMilliseconds(CompletionHandler<void(Vector<double>&&)>&& completionHandler)
{
    class IntervalAggregator : public RefCounted<IntervalAggregator> {
    public:
        static Ref<IntervalAggregator> create(CompletionHandler<void(Vector<double>&&)>&& completionHandler) { return adoptRef(*new IntervalAggregator(WTF::move(completionHandler))); }
        void add(double interval) { m_intervals.append(interval); }
        ~IntervalAggregator()
        {
            m_completionHandler(WTF::move(m_intervals));
        }
    private:
        explicit IntervalAggregator(CompletionHandler<void(Vector<double>&&)>&& completionHandler)
            : m_completionHandler(WTF::move(completionHandler)) { }
        CompletionHandler<void(Vector<double>&&)> m_completionHandler;
        Vector<double> m_intervals;
    };

    Ref aggregator = IntervalAggregator::create(WTF::move(completionHandler));
    protect(page())->forEachWebContentProcess([&](auto& webProcess, auto pageID) {
        webProcess.sendWithAsyncReply(Messages::WebPageTesting::PreferredRenderingUpdateIntervalInMilliseconds(), [aggregator](double interval) {
            aggregator->add(interval);
        }, pageID);
    });
}

void WebPageProxyTesting::setCrossSiteLoadWithLinkDecorationForTesting(const URL& fromURL, const URL& toURL, bool wasFiltered, CompletionHandler<void()>&& completionHandler)
{
    protect(protect(protect(page())->websiteDataStore())->networkProcess())->setCrossSiteLoadWithLinkDecorationForTesting(protect(page())->sessionID(), WebCore::RegistrableDomain { fromURL }, WebCore::RegistrableDomain { toURL }, wasFiltered, WTF::move(completionHandler));
}

void WebPageProxyTesting::setPermissionLevel(const String& origin, bool allowed)
{
    protect(page())->forEachWebContentProcess([&](auto& webProcess, auto pageID) {
        webProcess.send(Messages::WebPageTesting::SetPermissionLevel(origin, allowed), pageID);
    });
}

bool WebPageProxyTesting::isEditingCommandEnabled(const String& commandName)
{
    RefPtr focusedOrMainFrame = m_page->focusedOrMainFrame();
    auto targetFrameID = focusedOrMainFrame ? std::optional(focusedOrMainFrame->frameID()) : std::nullopt;
    auto sendResult = protect(page())->sendSyncToProcessContainingFrame(targetFrameID, Messages::WebPageTesting::IsEditingCommandEnabled(commandName), Seconds::infinity());
    if (!sendResult.succeeded())
        return false;
    auto [result] = sendResult.takeReply();
    return result;
}

#if PLATFORM(IOS_FAMILY)
void WebPageProxyTesting::screenIsBeingCaptured(FrameIdentifier frameID, CompletionHandler<void(bool)>&& completionHandler)
{
    Ref page = m_page.get();
    Ref process = page->processContainingFrame(frameID);
    process->sendWithAsyncReply(Messages::WebPageTesting::ScreenIsBeingCaptured(), WTF::move(completionHandler), page->webPageIDInProcess(process.get()));
}
#endif

#if USE(UICONTEXTMENU)
void WebPageProxyTesting::hasActiveContextMenuInteraction(FrameIdentifier frameID, CompletionHandler<void(bool)>&& completionHandler)
{
    Ref page = this->page();
    Ref process = page->processContainingFrame(frameID);
    process->sendWithAsyncReply(Messages::WebPageTesting::HasActiveContextMenuInteraction(), WTF::move(completionHandler), page->webPageIDInProcess(process.get()));
}
#endif

void WebPageProxyTesting::dumpPrivateClickMeasurement(CompletionHandler<void(const String&)>&& completionHandler)
{
    protect(protect(protect(page())->websiteDataStore())->networkProcess())->sendWithAsyncReply(Messages::NetworkProcess::DumpPrivateClickMeasurement(m_page->websiteDataStore().sessionID()), WTF::move(completionHandler));
}

void WebPageProxyTesting::clearPrivateClickMeasurement(CompletionHandler<void()>&& completionHandler)
{
    protect(protect(protect(page())->websiteDataStore())->networkProcess())->sendWithAsyncReply(Messages::NetworkProcess::ClearPrivateClickMeasurement(m_page->websiteDataStore().sessionID()), WTF::move(completionHandler));
}

void WebPageProxyTesting::setPrivateClickMeasurementOverrideTimer(bool value, CompletionHandler<void()>&& completionHandler)
{
    protect(protect(protect(page())->websiteDataStore())->networkProcess())->sendWithAsyncReply(Messages::NetworkProcess::SetPrivateClickMeasurementOverrideTimerForTesting(m_page->websiteDataStore().sessionID(), value), WTF::move(completionHandler));
}

void WebPageProxyTesting::markAttributedPrivateClickMeasurementsAsExpired(CompletionHandler<void()>&& completionHandler)
{
    protect(protect(protect(page())->websiteDataStore())->networkProcess())->sendWithAsyncReply(Messages::NetworkProcess::MarkAttributedPrivateClickMeasurementsAsExpiredForTesting(m_page->websiteDataStore().sessionID()), WTF::move(completionHandler));
}

void WebPageProxyTesting::setPrivateClickMeasurementEphemeralMeasurement(bool value, CompletionHandler<void()>&& completionHandler)
{
    protect(protect(protect(page())->websiteDataStore())->networkProcess())->sendWithAsyncReply(Messages::NetworkProcess::SetPrivateClickMeasurementEphemeralMeasurementForTesting(m_page->websiteDataStore().sessionID(), value), WTF::move(completionHandler));
}

void WebPageProxyTesting::simulatePrivateClickMeasurementSessionRestart(CompletionHandler<void()>&& completionHandler)
{
    protect(protect(protect(page())->websiteDataStore())->networkProcess())->sendWithAsyncReply(Messages::NetworkProcess::SimulatePrivateClickMeasurementSessionRestart(m_page->websiteDataStore().sessionID()), WTF::move(completionHandler));
}

void WebPageProxyTesting::setPrivateClickMeasurementTokenPublicKeyURL(const URL& url, CompletionHandler<void()>&& completionHandler)
{
    protect(protect(protect(page())->websiteDataStore())->networkProcess())->sendWithAsyncReply(Messages::NetworkProcess::SetPrivateClickMeasurementTokenPublicKeyURLForTesting(m_page->websiteDataStore().sessionID(), url), WTF::move(completionHandler));
}

void WebPageProxyTesting::setPrivateClickMeasurementTokenSignatureURL(const URL& url, CompletionHandler<void()>&& completionHandler)
{
    protect(protect(protect(page())->websiteDataStore())->networkProcess())->sendWithAsyncReply(Messages::NetworkProcess::SetPrivateClickMeasurementTokenSignatureURLForTesting(m_page->websiteDataStore().sessionID(), url), WTF::move(completionHandler));
}

void WebPageProxyTesting::setPrivateClickMeasurementAttributionReportURLs(const URL& sourceURL, const URL& destinationURL, CompletionHandler<void()>&& completionHandler)
{
    protect(protect(protect(page())->websiteDataStore())->networkProcess())->sendWithAsyncReply(Messages::NetworkProcess::SetPrivateClickMeasurementAttributionReportURLsForTesting(m_page->websiteDataStore().sessionID(), sourceURL, destinationURL), WTF::move(completionHandler));
}

void WebPageProxyTesting::markPrivateClickMeasurementsAsExpired(CompletionHandler<void()>&& completionHandler)
{
    protect(protect(protect(page())->websiteDataStore())->networkProcess())->sendWithAsyncReply(Messages::NetworkProcess::MarkPrivateClickMeasurementsAsExpiredForTesting(m_page->websiteDataStore().sessionID()), WTF::move(completionHandler));
}

void WebPageProxyTesting::setPCMFraudPreventionValues(const String& unlinkableToken, const String& secretToken, const String& signature, const String& keyID, CompletionHandler<void()>&& completionHandler)
{
    protect(protect(protect(page())->websiteDataStore())->networkProcess())->sendWithAsyncReply(Messages::NetworkProcess::SetPCMFraudPreventionValuesForTesting(m_page->websiteDataStore().sessionID(), unlinkableToken, secretToken, signature, keyID), WTF::move(completionHandler));
}

void WebPageProxyTesting::setPrivateClickMeasurementAppBundleID(const String& appBundleIDForTesting, CompletionHandler<void()>&& completionHandler)
{
    protect(protect(protect(page())->websiteDataStore())->networkProcess())->sendWithAsyncReply(Messages::NetworkProcess::SetPrivateClickMeasurementAppBundleIDForTesting(m_page->websiteDataStore().sessionID(), appBundleIDForTesting), WTF::move(completionHandler));
}

#if ENABLE(NOTIFICATIONS)
void WebPageProxyTesting::clearNotificationPermissionState()
{
    send(Messages::WebPageTesting::ClearNotificationPermissionState());
}
#endif

void WebPageProxyTesting::clearWheelEventTestMonitor()
{
    if (!page().hasRunningProcess())
        return;
    send(Messages::WebPageTesting::ClearWheelEventTestMonitor());
}

void WebPageProxyTesting::startMonitoringWheelEventsForTesting(CompletionHandler<void()>&& completionHandler)
{
    if (!page().hasRunningProcess()) {
        completionHandler();
        return;
    }
    sendWithAsyncReply(Messages::WebPageTesting::StartMonitoringWheelEventsForTesting(), WTF::move(completionHandler));
}

void WebPageProxyTesting::waitForWheelEventsToCompleteForTesting(bool expectMomentumEnd, CompletionHandler<void()>&& completionHandler)
{
    if (!page().hasRunningProcess()) {
        completionHandler();
        return;
    }
    sendWithAsyncReply(Messages::WebPageTesting::WaitForWheelEventsToCompleteForTesting(expectMomentumEnd), WTF::move(completionHandler));
}

#if PLATFORM(COCOA) && ENABLE(MEDIA_STREAM)
void WebPageProxyTesting::setIndexOfGetDisplayMediaDeviceSelectedForTesting(std::optional<unsigned> index)
{
    DisplayCaptureSessionManager::singleton().setIndexOfDeviceSelectedForTesting(index);
}

void WebPageProxyTesting::setSystemCanPromptForGetDisplayMediaForTesting(bool canPrompt)
{
    DisplayCaptureSessionManager::singleton().setSystemCanPromptForTesting(canPrompt);
}

void WebPageProxyTesting::setTabPickedForGetDisplayMediaForTesting(WebPageProxy* capturedPage)
{
    m_tabPickedForGetDisplayMediaForTesting = capturedPage;
}

WebPageProxy* WebPageProxyTesting::tabPickedForGetDisplayMediaForTesting() const
{
    return m_tabPickedForGetDisplayMediaForTesting.get();
}
#endif

#if ENABLE(EXTENSION_MEDIA_CAPABILITIES)
bool WebPageProxyTesting::isDisplayCaptureCapabilityActive() const
{
    Ref page = m_page;
    RefPtr capability = page->displayCaptureCapability();
    return capability && capability->isActivatingOrActive();
}
#endif

void WebPageProxyTesting::setObscuredContentInsets(float top, float right, float bottom, float left, CompletionHandler<void()>&& completionHandler)
{
    sendWithAsyncReply(Messages::WebPageTesting::SetObscuredContentInsets(top, right, bottom, left), WTF::move(completionHandler));
}

void WebPageProxyTesting::setScrollbarStyleOverride(std::optional<WebCore::ScrollbarStyle> styleOverride, CompletionHandler<void()>&& completionHandler)
{
    Ref page = m_page;
    page->setScrollbarStyleOverride(styleOverride);

    // By then, every web process of the page has the override, and the UI process draws with it.
    page->callAfterNextPresentationUpdate(WTF::move(completionHandler));
}

void WebPageProxyTesting::resetStateBetweenTests()
{
    Ref page = m_page;
    page->legacyMainFrameProcess().resetState();
    page->setScrollbarStyleOverride(std::nullopt);

    if (auto* mainFrame = page->mainFrame())
        mainFrame->disownOpener();

#if ENABLE(VIDEO_PRESENTATION_MODE)
    page->setMockVideoPresentationModeEnabled(false);
#endif

    page->forEachWebContentProcess([&](auto& webProcess, auto pageID) {
        webProcess.send(Messages::WebPageTesting::ResetStateBetweenTests(), pageID);
    });

    protect(page->browsingContextGroup())->clearBrowsingContextGroupForTesting();

#if ENABLE(PHONE_NUMBER_POSSESSION)
    if (RefPtr phoneNumberPossessionCoordinatorProxy = page->phoneNumberPossessionCoordinatorProxy())
        phoneNumberPossessionCoordinatorProxy->clearMockConfigurationForTesting();
#endif
}

CompletionHandler<void(NavigationResponseProcessSwapResult&&)> WebPageProxyTesting::holdNavigationResponseProcessSwapReply(CompletionHandler<void(NavigationResponseProcessSwapResult&&)>&& completionHandler)
{
    if (!m_navigationResponseProcessSwapReplyHandler)
        return WTF::move(completionHandler);

    return [protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler)](NavigationResponseProcessSwapResult&& result) mutable {
        if (!protectedThis->m_navigationResponseProcessSwapReplyHandler)
            return completionHandler(WTF::move(result));
        auto resultForHandler = result;
        protectedThis->m_navigationResponseProcessSwapReplyHandler(WTF::move(resultForHandler), [completionHandler = WTF::move(completionHandler), result = WTF::move(result)] mutable {
            completionHandler(WTF::move(result));
        });
    };
}

void WebPageProxyTesting::clearBackForwardList(CompletionHandler<void()>&& completionHandler)
{
    Ref page = m_page.get();
    protect(page->backForwardListWrapper())->clear();

    Ref callbackAggregator = CallbackAggregator::create(WTF::move(completionHandler));
    page->forEachWebContentProcess([&](auto& webProcess, auto pageID) {
        webProcess.sendWithAsyncReply(Messages::WebPageTesting::ClearCachedBackForwardListCounts(), [callbackAggregator] { }, pageID);
    });
}

static void dumpFrameState(const FrameState& frameState, size_t indent, bool isCurrentItem, StringBuilder& builder, const String& directoryName)
{
    if (isCurrentItem)
        builder.append("curr->  "_s);
    else {
        for (size_t i = 0; i < indent; ++i)
            builder.append(' ');
    }

    URL url { frameState.urlString.impl() };
    if (url.protocolIsFile()) {
        size_t start = find(url.string(), directoryName);
        if (start == notFound)
            start = 0;
        else
            start += directoryName.length();
        builder.append("(file test):"_s, StringView { url.string() }.substring(start));
    } else
        builder.append(url.string());

    if (frameState.target.length())
        builder.append(" (in frame \""_s, frameState.target, "\")"_s);

    builder.append('\n');

    auto children = frameState.children.map([](auto& child) -> Ref<FrameState> {
        return child;
    });
    std::ranges::stable_sort(children, [](auto& a, auto& b) {
        return codePointCompare(a->target, b->target) < 0;
    });
    for (Ref child : children)
        dumpFrameState(child, indent + 4, false, builder, directoryName);
}

String WebPageProxyTesting::dumpBackForwardList(const String& directory)
{
    Ref list = protect(m_page.get())->backForwardListWrapper();

    if (!list->currentItem())
        return { };

    auto itemAtDelta = [&](int index) {
        return list->itemAtDeltaFromCurrentIndex(index, AllowSkippingBackForwardItems::No);
    };

    int begin = 0;
    while (itemAtDelta(begin - 1))
        --begin;
    int end = 0;
    while (itemAtDelta(end + 1))
        ++end;

    auto frameStateAtIndex = [&](int index) -> RefPtr<FrameState> {
        RefPtr item = itemAtDelta(index);
        if (!item)
            return nullptr;
        return protect(item->mainFrameItem())->copyFrameStateWithChildren();
    };

    if (RefPtr frameState = frameStateAtIndex(begin); frameState && URL { frameState->urlString.impl() } == aboutBlankURL())
        ++begin;

    StringBuilder builder;
    for (int i = begin; i <= end; ++i) {
        if (RefPtr frameState = frameStateAtIndex(i))
            dumpFrameState(*frameState, 8, !i, builder, directory);
    }
    return builder.toString();
}

void WebPageProxyTesting::setTracksRepaints(bool trackRepaints, CompletionHandler<void()>&& completionHandler)
{
    Ref callbackAggregator = CallbackAggregator::create(WTF::move(completionHandler));
    protect(page())->forEachWebContentProcess([&](auto& webProcess, auto pageID) {
        webProcess.sendWithAsyncReply(Messages::WebPageTesting::SetTracksRepaints(trackRepaints), [callbackAggregator] { }, pageID);
    });
}

void WebPageProxyTesting::displayAndTrackRepaints(CompletionHandler<void()>&& completionHandler)
{
    Ref callbackAggregator = CallbackAggregator::create(WTF::move(completionHandler));
    protect(page())->forEachWebContentProcess([&](auto& webProcess, auto pageID) {
        webProcess.sendWithAsyncReply(Messages::WebPageTesting::DisplayAndTrackRepaints(), [callbackAggregator] { }, pageID);
    });
}

void WebPageProxyTesting::storageAreaMapCount(CompletionHandler<void(uint64_t)>&& completionHandler)
{
    Ref processPool = page().legacyMainFrameProcess().processPool();

    struct TotalCount : RefCounted<TotalCount> {
        uint64_t value { 0 };
    };
    Ref totalCount = adoptRef(*new TotalCount);
    Ref callbackAggregator = CallbackAggregator::create([totalCount, completionHandler = WTF::move(completionHandler)]() mutable {
        completionHandler(totalCount->value);
    });
    for (Ref process : processPool->processes()) {
        if (!process->pageCount())
            continue;
        process->sendWithAsyncReply(Messages::WebProcess::GetStorageAreaMapCountForTesting(), [totalCount, callbackAggregator](uint64_t count) {
            totalCount->value += count;
        });
    }
}

} // namespace WebKit
