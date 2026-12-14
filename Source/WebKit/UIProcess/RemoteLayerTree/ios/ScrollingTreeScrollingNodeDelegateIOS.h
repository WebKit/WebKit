/*
 * Copyright (C) 2017 Igalia S.L. All rights reserved.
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

#if PLATFORM(IOS_FAMILY)

#import "WKBrowserEngineDefinitions.h"
#import <UIKit/UIScrollView.h>
#import <WebCore/ScrollingCoordinator.h>
#import <WebCore/ScrollingTreeScrollingNode.h>
#import <WebCore/ScrollingTreeScrollingNodeDelegate.h>
#import <wtf/TZoneMalloc.h>
#import <wtf/WeakPtr.h>

@class CALayer;
@class UIScrollView;
@class WKBaseScrollView;
@class WKBEScrollViewScrollUpdate;
@class WKBEScrollView;
@class WKScrollingNodeScrollViewDelegate;

namespace WebCore {

class FloatPoint;
class FloatRect;
class FloatSize;
class ScrollingTreeScrollingNode;

}

namespace WebKit {

class ScrollingTreeScrollingNodeDelegateIOS final : public WebCore::ScrollingTreeScrollingNodeDelegate, public CanMakeWeakPtr<ScrollingTreeScrollingNodeDelegateIOS>, public CanMakeCheckedPtr<ScrollingTreeScrollingNodeDelegateIOS> {
    WTF_MAKE_TZONE_ALLOCATED(ScrollingTreeScrollingNodeDelegateIOS);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(ScrollingTreeScrollingNodeDelegateIOS);
public:
    
    enum class AllowOverscrollToPreventScrollPropagation : bool { No, Yes };
    
    explicit ScrollingTreeScrollingNodeDelegateIOS(WebCore::ScrollingTreeScrollingNode&);
    ~ScrollingTreeScrollingNodeDelegateIOS() final;

    void scrollWillStart() const;
    void scrollDidEnd();
    void scrollViewWillStartPanGesture() const;
    void scrollViewDidScroll(const WebCore::FloatPoint& scrollOffset, bool inUserInteraction);
    bool isScrollingPerformanceTestingEnabled() const;
    String currentURL() const;

    void currentSnapPointIndicesDidChange(std::optional<unsigned> horizontal, std::optional<unsigned> vertical) const;
    CALayer *scrollLayer() const LIFETIME_BOUND { return m_scrollLayer.get(); }

    void resetScrollViewDelegate();
    void commitStateBeforeChildren(const WebCore::ScrollingStateScrollingNode&);
    void commitStateAfterChildren(const WebCore::ScrollingStateScrollingNode&);

    void repositionScrollingLayers();

#if HAVE(UISCROLLVIEW_ASYNCHRONOUS_SCROLL_EVENT_HANDLING)
    void handleAsynchronousCancelableScrollEvent(WKBaseScrollView *, WKBEScrollViewScrollUpdate *, void (^completion)(BOOL handled));
#endif

    OptionSet<WebCore::TouchAction> activeTouchActions() const { return m_activeTouchActions; }
    void computeActiveTouchActionsForGestureRecognizer(UIGestureRecognizer*);
    void clearActiveTouchActions() { m_activeTouchActions = { }; }
    void cancelPointersForGestureRecognizer(UIGestureRecognizer*);
    bool shouldAllowPanGestureRecognizerToReceiveTouches() const;

    UIScrollView *findActingScrollParent(UIScrollView *);
    WKBaseScrollView *scrollView() const;

    bool startAnimatedScrollToPosition(WebCore::FloatPoint, WebCore::ScrollAnimationCurve) final;
    void stopAnimatedScroll(EnumSet<WebCore::AnimatedScrollType>) final;

    void serviceScrollAnimation(MonotonicTime) final { }
    
    static void updateScrollViewForOverscrollBehavior(UIScrollView *, const WebCore::OverscrollBehavior, const WebCore::OverscrollBehavior, AllowOverscrollToPreventScrollPropagation);

private:
    RetainPtr<CALayer> m_scrollLayer;
#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
    const RetainPtr<CALayer> m_interactionRegionsLayer;
#endif
    const RetainPtr<CALayer> m_scrolledContentsLayer;
    const RetainPtr<WKScrollingNodeScrollViewDelegate> m_scrollViewDelegate;
    OptionSet<WebCore::TouchAction> m_activeTouchActions { };
    bool m_updatingFromStateNode { false };
};

} // namespace WebKit

#import "ScrollPerfIntervalState.h"

@interface WKScrollingNodeScrollViewDelegate : NSObject <WKBEScrollViewDelegate> {
    WeakPtr<WebKit::ScrollingTreeScrollingNodeDelegateIOS> _scrollingTreeNodeDelegate;
    ScrollPerfIntervalState _scrollPerfIntervalState;
    std::optional<CGPoint> _pendingSnapContentOffset;
    BOOL _isAnimatingToSnapContentOffset;
}

@property (nonatomic, getter=_isInUserInteraction) BOOL inUserInteraction;
@property (nonatomic) BOOL isReplacingScrollAnimation;

- (instancetype)initWithScrollingTreeNodeDelegate:(WebKit::ScrollingTreeScrollingNodeDelegateIOS&)delegate;

@end

#endif // PLATFORM(IOS_FAMILY)
