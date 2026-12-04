/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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
#import "TabCaptureWindow.h"

#if HAVE(WINDOW_CAPTURE)

#import "Logging.h"
#import "RemoteLayerTreeDrawingAreaProxy.h"
#import "WKWebViewInternal.h"
#import "WebPageProxy.h"
#import <WebCore/WebActionDisablingCALayerDelegate.h>
#import <wtf/HashMap.h>
#import <wtf/NeverDestroyed.h>
#import <wtf/TZoneMallocInlines.h>

@interface WKTabCaptureFlippedView : NSView
@end

@implementation WKTabCaptureFlippedView
- (BOOL)isFlipped
{
    return YES;
}
@end

namespace WebKit {

WTF_MAKE_TZONE_ALLOCATED_IMPL(TabCaptureWindow);

constexpr CGFloat initialWidth = 640;
constexpr CGFloat initialHeight = 480;
constexpr CGFloat offscreenCoordinate = -100000;

static RetainPtr<NSWindow> createOffscreenWindow()
{
    NSRect offscreenFrame = NSMakeRect(offscreenCoordinate, offscreenCoordinate, initialWidth, initialHeight);
    RetainPtr window = adoptNS([[NSWindow alloc] initWithContentRect:offscreenFrame styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO]);
    [window setReleasedWhenClosed:NO];
    [window setBackgroundColor:[NSColor whiteColor]];
    [window setCollectionBehavior:NSWindowCollectionBehaviorTransient];

    RetainPtr contentView = adoptNS([[WKTabCaptureFlippedView alloc] init]);
    [contentView setWantsLayer:YES];
    [window setContentView:contentView];
    [window orderFrontRegardless];

    if ([window windowNumber] <= 0) {
        RELEASE_LOG_ERROR(WebRTC, "TabCaptureWindow createOffscreenWindow - no windowNumber for window %p.", window.get());
        [window close];
        return nullptr;
    }

    return window;
}

static HashMap<TabCaptureWindowIdentifier, WeakRef<TabCaptureWindow>>& allWindows()
{
    RELEASE_ASSERT(RunLoop::isMain());
    static NeverDestroyed<HashMap<TabCaptureWindowIdentifier, WeakRef<TabCaptureWindow>>> map;
    return map.get();
}

TabCaptureWindow* TabCaptureWindow::fromIdentifier(TabCaptureWindowIdentifier identifier)
{
    return allWindows().get(identifier);
}

RefPtr<TabCaptureWindow> TabCaptureWindow::create(WebPageProxy& page)
{
    RetainPtr window = createOffscreenWindow();
    if (!window)
        return nullptr;

    return adoptRef(*new TabCaptureWindow(page, WTF::move(window)));
}

TabCaptureWindow::TabCaptureWindow(WebPageProxy& page, RetainPtr<NSWindow>&& window)
    : m_page(page)
    , m_window(WTF::move(window))
    , m_mirrorRequest(NativePromiseRequest::create())
    , m_pendingCaptureCounter([weakThis = WeakRef { *this }](RefCounterEvent) { Ref(weakThis)->updateMuted(); })
{
    allWindows().add(m_identifier, *this);
    attachLayer(page);
    updateSize();
}

TabCaptureWindow::~TabCaptureWindow()
{
    allWindows().remove(m_identifier);
    invalidate();
}

uint32_t TabCaptureWindow::windowID() const
{
    return static_cast<uint32_t>([m_window windowNumber]);
}

bool TabCaptureWindow::isCurrentlyMirrored(const DrawingAreaProxy& drawingArea) const
{
    return drawingArea.identifier() == m_mirroredDrawingAreaIdentifier;
}

void TabCaptureWindow::attachLayer(WebPageProxy& page)
{
    RefPtr drawingArea = dynamicDowncast<RemoteLayerTreeDrawingAreaProxy>(page.drawingArea());
    if (!drawingArea) {
        RELEASE_LOG_ERROR(WebRTC, "TabCaptureWindow::attachLayer - drawing area is not a RemoteLayerTreeDrawingAreaProxy; mirror unavailable.");
        invalidate();
        if (!m_readyPromiseProducer.isSettled())
            m_readyPromiseProducer.reject();
        return;
    }

    m_mirroredDrawingAreaIdentifier = drawingArea->identifier();
    drawingArea->enableMirrorLayerTree()->whenSettled(RunLoop::mainSingleton(), [weakThis = WeakPtr { *this }, weakDrawingArea = WeakPtr { *drawingArea }](auto&& result) {
        RefPtr protectedThis = weakThis;
        if (!protectedThis)
            return;

        protectedThis->m_mirrorRequest->complete();
        if (!result) {
            RELEASE_LOG_ERROR(WebRTC, "TabCaptureWindow::attachLayer - could not mirror the layer tree; aborting.");
            protectedThis->invalidate();
            if (!protectedThis->m_readyPromiseProducer.isSettled())
                protectedThis->m_readyPromiseProducer.reject();
            return;
        }

        // Set the layer first so that invalidate() disables the mirror even if we fail to use it.
        [std::exchange(protectedThis->m_layer, result->layer) removeFromSuperlayer];
        RetainPtr contentViewLayer = [[protectedThis->m_window contentView] layer];
        if (!contentViewLayer) {
            RELEASE_LOG_ERROR(WebRTC, "TabCaptureWindow::attachLayer - no content view layer; aborting.");
            protectedThis->invalidate();
            if (!protectedThis->m_readyPromiseProducer.isSettled())
                protectedThis->m_readyPromiseProducer.reject();
            return;
        }

        [contentViewLayer insertSublayer:result->layer.get() atIndex:0];
        if (RefPtr drawingArea = weakDrawingArea)
            drawingArea->mirrorLayerWasParented();
        protectedThis->updateSize();
        if (!protectedThis->m_readyPromiseProducer.isSettled())
            protectedThis->m_readyPromiseProducer.resolve();

        result->invalidationPromise->whenSettled(RunLoop::mainSingleton(), [weakThis] {
            RefPtr protectedThis = weakThis;
            if (!protectedThis || protectedThis->isInvalidated())
                return;

            protectedThis->m_mirrorRequest->complete();

            RefPtr page = protectedThis->m_page;
            RefPtr drawingArea = page ? page->drawingArea() : nullptr;
            if (drawingArea && !protectedThis->isCurrentlyMirrored(*drawingArea)) {
                RELEASE_LOG(WebRTC, "TabCaptureWindow::attachLayer - attaching a mirror to the new drawing area.");
                protectedThis->attachLayer(*page);
                return;
            }

            RELEASE_LOG(WebRTC, "TabCaptureWindow::attachLayer - the mirror of the page layer tree went away, closing the window to stop capture.");
            protectedThis->invalidate();
        })->track(protectedThis->m_mirrorRequest);
    })->track(m_mirrorRequest);
}

void TabCaptureWindow::invalidate()
{
    if (m_isInvalidated)
        return;

    m_isInvalidated = true;
    RetainPtr layer = std::exchange(m_layer, nullptr);
    [layer removeFromSuperlayer];
    [std::exchange(m_window, nullptr) close];
    [std::exchange(m_cursorLayer, nullptr) removeFromSuperlayer];

    bool isMirrorRequestPending = m_mirrorRequest->hasCallback();
    if (isMirrorRequestPending)
        m_mirrorRequest->disconnect();

    RefPtr page = m_page;
    if (!page)
        return;

    RefPtr drawingArea = dynamicDowncast<RemoteLayerTreeDrawingAreaProxy>(page->drawingArea());
    if (drawingArea && isCurrentlyMirrored(*drawingArea) && (isMirrorRequestPending || drawingArea->isMirrorLayer(layer)))
        drawingArea->disableMirrorLayerTree();

    page->tabCaptureWindowStateDidChange();
}

void TabCaptureWindow::addConsumer(TabCaptureWindowConsumerIdentifier identifier)
{
    ASSERT(!m_consumers.contains(identifier));
    m_consumers.add(identifier);
    updateMuted();
}

void TabCaptureWindow::setConsumerMuted(TabCaptureWindowConsumerIdentifier identifier, bool isMuted)
{
    if (!m_consumers.contains(identifier))
        return;

    if (isMuted)
        m_mutedConsumers.add(identifier);
    else
        m_mutedConsumers.remove(identifier);
    updateMuted();
}

void TabCaptureWindow::removeConsumer(TabCaptureWindowConsumerIdentifier identifier)
{
    m_consumers.remove(identifier);
    m_mutedConsumers.remove(identifier);
    updateMuted();
}

void TabCaptureWindow::updateMuted()
{
    bool isMuted = !m_pendingCaptureCounter.value() && m_mutedConsumers.size() == m_consumers.size();
    if (m_isMuted == isMuted)
        return;

    RELEASE_LOG(WebRTC, "TabCaptureWindow::updateMuted %d", isMuted);
    m_isMuted = isMuted;
    if (RefPtr page = m_page)
        page->tabCaptureWindowStateDidChange();
}

void TabCaptureWindow::updateSize()
{
    RefPtr page = m_page;
    if (!page)
        return;

    RetainPtr webView = page->cocoaView();
    if (!webView)
        return;

    auto insets = page->obscuredContentInsets();
    RetainPtr contentViewLayer = [[m_window contentView] layer];
    auto sublayerTransform = CATransform3DMakeTranslation(-insets.left(), -insets.top(), 0);
    if (!CATransform3DEqualToTransform(sublayerTransform, [contentViewLayer sublayerTransform]))
        [contentViewLayer setSublayerTransform:sublayerTransform];

    NSSize size = [webView frame].size;
    size.width -= insets.left() + insets.right();
    size.height -= insets.top() + insets.bottom();
    if (size.width > 0 && size.height > 0 && !NSEqualSizes(size, [[m_window contentView] frame].size))
        [m_window setContentSize:size];
}

static std::optional<WebCore::FloatPoint> cursorLocation(WebPageProxy& page)
{
    RetainPtr webView = page.cocoaView();
    RetainPtr webViewWindow = [webView window];
    if (!webViewWindow)
        return std::nullopt;

    WebCore::FloatPoint location = [webView convertPoint:[webViewWindow mouseLocationOutsideOfEventStream] fromView:nil];
    WebCore::FloatRect contentRect = [webView bounds];
    contentRect.contract(page.obscuredContentInsets());
    if (!contentRect.contains(location))
        return std::nullopt;

    return location;
}

void TabCaptureWindow::updateCursor()
{
    RefPtr page = m_page;
    if (m_isInvalidated || !page)
        return;

    auto location = page->isViewWindowActive() ? cursorLocation(*page) : std::nullopt;
    if (location)
        updateCursorLayer(*location);
    [m_cursorLayer setHidden:!location];
}

void TabCaptureWindow::updateCursorLayer(const WebCore::FloatPoint& location)
{
    if (!m_cursorLayer) {
        m_cursorLayer = adoptNS([[CALayer alloc] init]);
        [m_cursorLayer setDelegate:[WebActionDisablingCALayerDelegate shared]];
        [[[m_window contentView] layer] addSublayer:m_cursorLayer];
    }

    if (RetainPtr cursor = [NSCursor currentCursor]; cursor != m_cursor) {
        m_cursor = WTF::move(cursor);
        RetainPtr image = [m_cursor image];
        RetainPtr cgImage = [image CGImageForProposedRect:nullptr context:nil hints:nil];
        [m_cursorLayer setContents:(__bridge id)cgImage.get()];
        if (!cgImage) {
            bool isCursorNone = ![[image representations] count];
            RELEASE_LOG_ERROR_IF(!isCursorNone, WebRTC, "TabCaptureWindow::updateCursorLayer - no image for the cursor.");
            return;
        }

        NSSize imageSize = [image size];
        NSPoint hotSpot = [m_cursor hotSpot];
        [m_cursorLayer setBounds:CGRectMake(0, 0, imageSize.width, imageSize.height)];
        [m_cursorLayer setAnchorPoint:CGPointMake(hotSpot.x / imageSize.width, hotSpot.y / imageSize.height)];
    }

    [m_cursorLayer setPosition:location];
}

std::optional<WebCore::FloatPoint> TabCaptureWindow::cursorLocationForTesting() const
{
    if (!m_cursorLayer || [m_cursorLayer isHidden] || ![m_cursorLayer contents])
        return std::nullopt;
    return WebCore::FloatPoint { [m_cursorLayer position] };
}

} // namespace WebKit

#endif // HAVE(WINDOW_CAPTURE)
