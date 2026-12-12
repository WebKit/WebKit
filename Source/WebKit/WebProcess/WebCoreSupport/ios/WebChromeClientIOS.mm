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
#import "WebChromeClient.h"

#if PLATFORM(IOS_FAMILY)

#import "DrawingArea.h"
#import "InteractionInformationAtPosition.h"
#import "InteractionInformationRequest.h"
#import "MessageSenderInlines.h"
#import "UIKitSPI.h"
#import "WebFrame.h"
#import "WebIconUtilities.h"
#import "WebPage.h"
#import "WebPageProxyMessages.h"
#import <WebCore/AudioSession.h>
#import <WebCore/ContentChangeObserver.h>
#import <WebCore/FrameDestructionObserverInlines.h>
#import <WebCore/Icon.h>
#import <WebCore/LocalFrame.h>
#import <WebCore/MouseEvent.h>
#import <WebCore/NodeDocument.h>
#import <WebCore/NotImplemented.h>
#import <WebCore/Page.h>
#import <WebCore/PlatformMouseEvent.h>
#import <wtf/RefPtr.h>

namespace WebKit {
using namespace WebCore;

#if ENABLE(IOS_TOUCH_EVENTS)

void WebChromeClient::didPreventDefaultForEvent()
{
    RefPtr page = m_page;
    if (!page)
        return;

    RefPtr corePage = page->corePage();
    if (!corePage)
        return;

    for (Ref rootFrame : copyToVectorOf<Ref<LocalFrame>>(corePage->rootFrames()))
        ContentChangeObserver::didPreventDefaultForEvent(rootFrame);
}

#endif

void WebChromeClient::updateViewportDefaultConfiguration(bool hasMobileDoctype)
{
    if (RefPtr page = m_page.get())
        page->updateViewportDefaultConfiguration(hasMobileDoctype);
}

void WebChromeClient::setNeedsScrollNotifications(WebCore::LocalFrame&, bool)
{
    notImplemented();
}

void WebChromeClient::notifyRevealedSelectionByScrollingFrame(WebCore::LocalFrame&)
{
    if (RefPtr page = m_page.get())
        page->didScrollSelection();
}

bool WebChromeClient::isStopping()
{
    notImplemented();
    return false;
}

void WebChromeClient::didLayout(LayoutType type)
{
    if (type == Scroll) {
        if (RefPtr page = m_page.get())
            page->didScrollSelection();
    }
}

void WebChromeClient::didStartOverflowScroll()
{
    // FIXME: This is only relevant for legacy touch-driven overflow in the web process (see ScrollAnimatorIOS::handleTouchEvent), and should be removed.
    if (RefPtr page = m_page.get())
        page->send(Messages::WebPageProxy::ScrollingNodeScrollWillStartScroll(std::nullopt));
}

void WebChromeClient::didEndOverflowScroll()
{
    // FIXME: This is only relevant for legacy touch-driven overflow in the web process (see ScrollAnimatorIOS::handleTouchEvent), and should be removed.
    if (RefPtr page = m_page.get())
        page->send(Messages::WebPageProxy::ScrollingNodeScrollDidEndScroll(std::nullopt));
}

void WebChromeClient::suppressFormNotifications()
{
    notImplemented();
}

void WebChromeClient::restoreFormNotifications()
{
    notImplemented();
}

void WebChromeClient::addOrUpdateScrollingLayer(WebCore::Node*, PlatformLayer*, PlatformLayer*, const WebCore::IntSize&, bool, bool)
{
    notImplemented();
}

void WebChromeClient::removeScrollingLayer(WebCore::Node*, PlatformLayer*, PlatformLayer*)
{
    notImplemented();
}

void WebChromeClient::webAppOrientationsUpdated()
{
    notImplemented();
}

void WebChromeClient::showPlaybackTargetPicker(bool hasVideo, WebCore::RouteSharingPolicy policy, const String& routingContextUID)
{
    if (RefPtr page = m_page.get())
        page->send(Messages::WebPageProxy::ShowPlaybackTargetPicker(hasVideo, page->rectForElementAtInteractionLocation(), policy, routingContextUID));
}

Seconds WebChromeClient::eventThrottlingDelay()
{
    RefPtr page = m_page.get();
    return page ? page->eventThrottlingDelay() : Seconds();
}

#if ENABLE(ORIENTATION_EVENTS)
IntDegrees WebChromeClient::deviceOrientation() const
{
    RefPtr page = m_page.get();
    return page ? page->deviceOrientation() : IntDegrees();
}
#endif

bool WebChromeClient::shouldUseMouseEventForSelection(const WebCore::PlatformMouseEvent& event)
{
    // In iPadOS and macCatalyst, despite getting mouse events, we still want UITextInteraction and friends to own selection gestures.
    // However, we need to allow single-clicks to set the selection, because that is how UITextInteraction is activated.
#if HAVE(UIKIT_WITH_MOUSE_SUPPORT)
    return event.clickCount() <= 1;
#else
    return true;
#endif
}

bool WebChromeClient::showDataDetectorsUIForElement(const Element& element, const Event& event)
{
    auto* mouseEvent = dynamicDowncast<MouseEvent>(event);
    if (!mouseEvent)
        return false;

    RefPtr page = m_page.get();
    if (!page)
        return false;

    RefPtr frame = element.document().frame();
    if (!frame)
        return false;

    // FIXME: Ideally, we would be able to generate InteractionInformationAtPosition without re-hit-testing the element.
    auto request = InteractionInformationRequest { roundedIntPoint(mouseEvent->locationInRootViewCoordinates()) };
    request.includeLinkIndicator = true;
    auto positionInformation = page->positionInformation(protect(frame->rootFrame()), request);
    if (!positionInformation)
        return false;
    page->send(Messages::WebPageProxy::ShowDataDetectorsUIForPositionInformation(*positionInformation));
    return true;
}

void WebChromeClient::relayAccessibilityNotification(String&& notificationName, RetainPtr<NSData>&& notificationData) const
{
    if (RefPtr page = m_page.get())
        page->relayAccessibilityNotification(WTF::move(notificationName), WTF::move(notificationData));
}

void WebChromeClient::relayAriaNotifyNotification(WebCore::AriaNotifyData&& notificationData) const
{
    if (RefPtr page = m_page.get())
        page->relayAriaNotifyNotification(WTF::move(notificationData));
}

void WebChromeClient::relayLiveRegionNotification(WebCore::LiveRegionAnnouncementData&& notificationData) const
{
    if (RefPtr page = m_page.get())
        page->relayLiveRegionNotification(WTF::move(notificationData));
}

void WebChromeClient::didDisplayCaptions(Vector<String>&& captions) const
{
    if (RefPtr page = m_page.get())
        page->didDisplayCaptions(WTF::move(captions));
}

} // namespace WebKit

#endif // PLATFORM(IOS_FAMILY)
