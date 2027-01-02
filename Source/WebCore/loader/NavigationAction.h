/*
 * Copyright (C) 2006-2018 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer. 
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution. 
 * 3.  Neither the name of Apple Inc. ("Apple") nor the names of
 *     its contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission. 
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE AND ITS CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <WebCore/BackForwardFrameItemIdentifier.h>
#include <WebCore/BackForwardItemIdentifier.h>
#include <WebCore/CrossOriginOpenerPolicy.h>
#include <WebCore/FrameLoadRequest.h>
#include <WebCore/FrameLoaderTypes.h>
#include <WebCore/GlobalFrameIdentifier.h>
#include <WebCore/LayoutPoint.h>
#include <WebCore/NavigateEventDispatchResult.h>
#include <WebCore/NavigateEventIdentifier.h>
#include <WebCore/NavigationRequester.h>
#include <WebCore/PendingNavigateEventIdentifier.h>
#include <WebCore/PrivateClickMeasurement.h>
#include <WebCore/ResourceRequest.h>
#include <WebCore/SecurityOrigin.h>
#include <WebCore/UserGestureIndicator.h>
#include <expected>
#include <wtf/Forward.h>

namespace WebCore {

class Document;
class Event;
class HistoryItem;
class MouseEvent;
class UIEventWithKeyState;

enum class SyntheticClickType : uint8_t;
enum class MouseButton : int8_t;
enum class MouseButtonState : int8_t;
enum class NavigationNavigationType : uint8_t;
enum class PolicyAlreadyDecided : bool { No, Yes };

// NavigationAction should never hold a strong reference to the originating document either directly
// or indirectly as doing so prevents its destruction even after navigating away from it because
// DocumentLoader keeps around the NavigationAction for the last navigation.
class NavigationAction : public FrameLoadRequestBase {
public:
    NavigationAction();
    WEBCORE_EXPORT NavigationAction(Document&, const ResourceRequest&, InitiatedByMainFrame, bool, NavigationType = NavigationType::Other, ShouldOpenExternalURLsPolicy = ShouldOpenExternalURLsPolicy::ShouldNotAllow, Event* = nullptr, const AtomString& downloadAttribute = nullAtom(), Element* sourceElement = nullptr);
    WEBCORE_EXPORT NavigationAction(const NavigationRequester&, const ResourceRequest&, InitiatedByMainFrame, bool, FrameLoadType, bool isFormSubmission, Event* = nullptr, ShouldOpenExternalURLsPolicy = ShouldOpenExternalURLsPolicy::ShouldNotAllow, const AtomString& downloadAttribute = nullAtom(), Element* sourceElement = nullptr);
    NavigationAction(Document&, const ResourceRequest&, InitiatedByMainFrame, bool, FrameLoadType, bool isFormSubmission, Event* = nullptr, ShouldOpenExternalURLsPolicy = ShouldOpenExternalURLsPolicy::ShouldNotAllow, const AtomString& downloadAttribute = nullAtom(), Element* sourceElement = nullptr);
    WEBCORE_EXPORT NavigationAction(FrameLoadRequest&, NavigationType = NavigationType::Other, Event* = nullptr);

    WEBCORE_EXPORT ~NavigationAction();

    WEBCORE_EXPORT NavigationAction(const NavigationAction&);
    NavigationAction& operator=(const NavigationAction&);

    NavigationAction(NavigationAction&&);
    NavigationAction& operator=(NavigationAction&&);

    const std::optional<NavigationRequester>& requester() const LIFETIME_BOUND { return m_requester; }

    struct UIEventWithKeyStateData {
        NODELETE UIEventWithKeyStateData(const UIEventWithKeyState&);

        bool isTrusted;
        bool shiftKey;
        bool ctrlKey;
        bool altKey;
        bool metaKey;
    };
    struct MouseEventData : UIEventWithKeyStateData {
        MouseEventData(const MouseEvent&);

        LayoutPoint absoluteLocation;
        FloatPoint locationInMainFrameViewCoordinates;
        std::expected<MouseButton, MouseButtonState> button;
        SyntheticClickType syntheticClickType;
        bool buttonDown;
    };
    const std::optional<UIEventWithKeyStateData>& keyStateEventData() const LIFETIME_BOUND { return m_keyStateEventData; }
    const std::optional<MouseEventData>& mouseEventData() const LIFETIME_BOUND { return m_mouseEventData; }

    NavigationAction copyWithShouldOpenExternalURLsPolicy(ShouldOpenExternalURLsPolicy) const;

    bool isEmpty() const { return !m_requester || m_requester->url.isEmpty() || m_originalRequest.url().isEmpty(); }

    URL url() const { return m_originalRequest.url(); }
    const ResourceRequest& originalRequest() const LIFETIME_BOUND { return m_originalRequest; }

    NavigationType type() const { return m_type; }

    bool processingUserGesture() const { return m_userGestureToken && m_userGestureToken->processingUserGesture() && m_userGestureScope == GestureScope::All; }
    RefPtr<UserGestureToken> userGestureToken() const { return m_userGestureToken; }
    GestureScope userGestureScope() const { return m_userGestureScope; }

    bool hasOpenedFrames() const { return m_hasOpenedFrames; }
    void setHasOpenedFrames(bool value) { m_hasOpenedFrames = value; }

    bool openedByDOMWithOpener() const { return m_openedByDOMWithOpener; }
    void setOpenedByDOMWithOpener() { m_openedByDOMWithOpener = true; }

    NODELETE void setSourceBackForwardItem(HistoryItem*);
    const std::optional<BackForwardItemIdentifier>& sourceBackForwardItemIdentifier() const LIFETIME_BOUND { return m_sourceBackForwardItemIdentifier; }

    const std::optional<PrivateClickMeasurement>& privateClickMeasurement() const LIFETIME_BOUND { return m_privateClickMeasurement; };
    void setPrivateClickMeasurement(PrivateClickMeasurement&& privateClickMeasurement) { m_privateClickMeasurement = privateClickMeasurement; };


    std::optional<NavigationNavigationType> navigationAPIType() const { return m_navigationAPIType; }
    void setNavigationAPIType(NavigationNavigationType navigationAPIType) { m_navigationAPIType = navigationAPIType; }

    // The NavigationHistoryBehavior which m_navigationAPIType was resolved from, so that a process taking
    // over this navigation can resolve the navigation API type the same way.
    NODELETE WEBCORE_EXPORT NavigationHistoryBehavior navigationHistoryBehavior() const;

    using DispatchNavigateEventFunction = std::function<NavigateEventDispatchResult()>;

    void setPendingDispatchNavigateEvent(DispatchNavigateEventFunction&& function)
    {
        m_pendingDispatchNavigateEvent = PendingNavigateEvent { PendingNavigateEventIdentifier::generate(), WTF::move(function) };
    }

    Markable<PendingNavigateEventIdentifier> pendingDispatchNavigateEventIdentifier() const
    {
        return m_pendingDispatchNavigateEvent ? Markable { m_pendingDispatchNavigateEvent->identifier } : std::nullopt;
    }

    DispatchNavigateEventFunction takePendingDispatchNavigateEvent(PendingNavigateEventIdentifier identifier)
    {
        if (!m_pendingDispatchNavigateEvent || m_pendingDispatchNavigateEvent->identifier != identifier)
            return nullptr;
        return takePendingDispatchNavigateEvent();
    }

    DispatchNavigateEventFunction takePendingDispatchNavigateEvent()
    {
        auto pendingDispatchNavigateEvent = std::exchange(m_pendingDispatchNavigateEvent, std::nullopt);
        return pendingDispatchNavigateEvent ? WTF::move(pendingDispatchNavigateEvent->dispatch) : nullptr;
    }

    // Set when beforeunload already ran for this navigation, either ahead of the policy check or in this document before the
    // navigation left this process. The identifier is that of a navigate event dispatched ahead of the policy check, if any.
    bool dispatchedEventsBeforeNavigationPolicy() const { return m_dispatchedEventsBeforeNavigationPolicy; }
    Markable<NavigateEventIdentifier> navigateEventDispatchedBeforeNavigationPolicy() const { return m_navigateEventDispatchedBeforeNavigationPolicy; }
    void setDispatchedEventsBeforeNavigationPolicy(Markable<NavigateEventIdentifier> navigateEventIdentifier)
    {
        m_dispatchedEventsBeforeNavigationPolicy = true;
        m_navigateEventDispatchedBeforeNavigationPolicy = navigateEventIdentifier;
    }

    // Whether UIProcess has already made the policy decision for this navigation.
    PolicyAlreadyDecided policyAlreadyDecided() const { return m_policyAlreadyDecided; }
    void setPolicyAlreadyDecided(PolicyAlreadyDecided value) { m_policyAlreadyDecided = value; }

private:
    // Do not add a strong reference to the originating document or a subobject that holds the
    // originating document. See comment above the class for more details.
    std::optional<NavigationRequester> m_requester;
    ResourceRequest m_originalRequest;
    std::optional<UIEventWithKeyStateData> m_keyStateEventData;
    std::optional<MouseEventData> m_mouseEventData;
    RefPtr<UserGestureToken> m_userGestureToken { UserGestureIndicator::currentUserGesture() };
    GestureScope m_userGestureScope { UserGestureIndicator::currentScope() };
    std::optional<BackForwardItemIdentifier> m_sourceBackForwardItemIdentifier;
    std::optional<PrivateClickMeasurement> m_privateClickMeasurement;

    struct PendingNavigateEvent {
        PendingNavigateEventIdentifier identifier;
        DispatchNavigateEventFunction dispatch;
    };
    std::optional<PendingNavigateEvent> m_pendingDispatchNavigateEvent;
    Markable<NavigateEventIdentifier> m_navigateEventDispatchedBeforeNavigationPolicy;

    NavigationType m_type { NavigationType::Other };
    std::optional<NavigationNavigationType> m_navigationAPIType;

    bool m_hasOpenedFrames { false };
    bool m_openedByDOMWithOpener { false };
    bool m_dispatchedEventsBeforeNavigationPolicy { false };
    PolicyAlreadyDecided m_policyAlreadyDecided { PolicyAlreadyDecided::No };
};

} // namespace WebCore
