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

#pragma once

#include "MessageSender.h"
#include "NavigationResponseProcessSwap.h"
#include <WebCore/FrameIdentifier.h>
#include <WebCore/PageIdentifier.h>
#include <wtf/CompletionHandler.h>
#include <wtf/Function.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/WeakPtr.h>

namespace WebCore {
class IntPoint;
enum class ScrollbarStyle : uint8_t;
}

namespace WebKit {

class WebPageProxy;

class WebPageProxyTesting : public IPC::MessageSender, public RefCounted<WebPageProxyTesting> {
    WTF_MAKE_TZONE_ALLOCATED(WebPageProxyTesting);
    WTF_MAKE_NONCOPYABLE(WebPageProxyTesting);
public:
    static Ref<WebPageProxyTesting> create(WebPageProxy& page) { return adoptRef(*new WebPageProxyTesting(page)); }

    void isLayerTreeFrozen(CompletionHandler<void(bool)>&&);
    void isLayerTreeFrozen(WebCore::FrameIdentifier, CompletionHandler<void(bool)>&&);
    void numberOfLiveDocuments(CompletionHandler<void(uint64_t)>&&);
    void enabledJSCTiers(CompletionHandler<void(Vector<String>&&)>&&);

    void setDisplayForTesting(uint32_t displayID, unsigned nominalFramesPerSecond);
    std::optional<unsigned> displayNominalFramesPerSecondOverride() const { return m_displayNominalFramesPerSecondOverride; }
    void preferredRenderingUpdateIntervalsInMilliseconds(CompletionHandler<void(Vector<double>&&)>&&);
    void dispatchActivityStateUpdate();
    void setCrossSiteLoadWithLinkDecorationForTesting(const URL& fromURL, const URL& toURL, bool wasFiltered, CompletionHandler<void()>&&);
    void setPermissionLevel(const String& origin, bool allowed);
    bool isEditingCommandEnabled(const String& commandName);
    void resetStateBetweenTests();

    using NavigationResponseProcessSwapReplyHandler = Function<void(NavigationResponseProcessSwapResult, CompletionHandler<void()>&& sendReply)>;
    void setNavigationResponseProcessSwapReplyHandler(NavigationResponseProcessSwapReplyHandler&& handler) { m_navigationResponseProcessSwapReplyHandler = WTF::move(handler); }
    CompletionHandler<void(NavigationResponseProcessSwapResult&&)> holdNavigationResponseProcessSwapReply(CompletionHandler<void(NavigationResponseProcessSwapResult&&)>&&);

#if PLATFORM(IOS_FAMILY)
    void screenIsBeingCaptured(WebCore::FrameIdentifier, CompletionHandler<void(bool)>&&);
#endif

#if USE(UICONTEXTMENU)
    void hasActiveContextMenuInteraction(WebCore::FrameIdentifier, CompletionHandler<void(bool)>&&);
#endif

    void dumpPrivateClickMeasurement(CompletionHandler<void(const String&)>&&);
    void clearPrivateClickMeasurement(CompletionHandler<void()>&&);
    void setPrivateClickMeasurementOverrideTimer(bool value, CompletionHandler<void()>&&);
    void markAttributedPrivateClickMeasurementsAsExpired(CompletionHandler<void()>&&);
    void setPrivateClickMeasurementEphemeralMeasurement(bool value, CompletionHandler<void()>&&);
    void simulatePrivateClickMeasurementSessionRestart(CompletionHandler<void()>&&);
    void setPrivateClickMeasurementTokenPublicKeyURL(const URL&, CompletionHandler<void()>&&);
    void setPrivateClickMeasurementTokenSignatureURL(const URL&, CompletionHandler<void()>&&);
    void setPrivateClickMeasurementAttributionReportURLs(const URL& sourceURL, const URL& destinationURL, CompletionHandler<void()>&&);
    void markPrivateClickMeasurementsAsExpired(CompletionHandler<void()>&&);
    void setPCMFraudPreventionValues(const String& unlinkableToken, const String& secretToken, const String& signature, const String& keyID, CompletionHandler<void()>&&);
    void setPrivateClickMeasurementAppBundleID(const String& appBundleIDForTesting, CompletionHandler<void()>&&);

#if ENABLE(NOTIFICATIONS)
    void clearNotificationPermissionState();
#endif

    void clearWheelEventTestMonitor();
    void startMonitoringWheelEventsForTesting(CompletionHandler<void()>&&);
    void waitForWheelEventsToCompleteForTesting(bool expectMomentumEnd, CompletionHandler<void()>&&);

#if PLATFORM(COCOA) && ENABLE(MEDIA_STREAM)
    NODELETE void setIndexOfGetDisplayMediaDeviceSelectedForTesting(std::optional<unsigned>);
    NODELETE void setSystemCanPromptForGetDisplayMediaForTesting(bool);
    void setTabPickedForGetDisplayMediaForTesting(WebPageProxy*);
    WebPageProxy* tabPickedForGetDisplayMediaForTesting() const;
#endif

#if ENABLE(EXTENSION_MEDIA_CAPABILITIES)
    bool isDisplayCaptureCapabilityActive() const;
#endif

    void setObscuredContentInsets(float top, float right, float bottom, float left, CompletionHandler<void()>&&);
    void setScrollbarStyleOverride(std::optional<WebCore::ScrollbarStyle>, CompletionHandler<void()>&&);

    void clearBackForwardList(CompletionHandler<void()>&&);
    String dumpBackForwardList(const String& directory);

    void setTracksRepaints(bool, CompletionHandler<void()>&&);
    void displayAndTrackRepaints(CompletionHandler<void()>&&);

    void storageAreaMapCount(CompletionHandler<void(uint64_t)>&&);

private:
    explicit WebPageProxyTesting(WebPageProxy&);

    bool sendMessage(UniqueRef<IPC::Encoder>&&, OptionSet<IPC::SendOption>) final;
    bool sendMessageWithAsyncReply(UniqueRef<IPC::Encoder>&&, AsyncReplyHandler, OptionSet<IPC::SendOption>) final;

    IPC::Connection* messageSenderConnection() const final;
    uint64_t messageSenderDestinationID() const final;

    WebPageProxy& page() const { return m_page; }

    WeakRef<WebPageProxy> m_page;
    std::optional<unsigned> m_displayNominalFramesPerSecondOverride;
    NavigationResponseProcessSwapReplyHandler m_navigationResponseProcessSwapReplyHandler;
#if PLATFORM(COCOA) && ENABLE(MEDIA_STREAM)
    WeakPtr<WebPageProxy> m_tabPickedForGetDisplayMediaForTesting;
#endif
};

} // namespace WebKit
