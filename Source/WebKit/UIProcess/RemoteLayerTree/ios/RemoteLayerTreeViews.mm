/*
 * Copyright (C) 2014-2023 Apple Inc. All rights reserved.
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
#import "RemoteLayerTreeViews.h"

#if PLATFORM(IOS_FAMILY)

#import "Logging.h"
#import "RemoteLayerTreeHost.h"
#import "RemoteLayerTreeLayers.h"
#import "RemoteLayerTreeNode.h"
#import "UIKitSPI.h"
#import "WKDeferringGestureRecognizer.h"
#import "WebFrameProxy.h"
#import "WebProcessProxy.h"
#import <WebCore/Region.h>
#import <WebCore/RenderStyleConstants.h>
#import <WebCore/TouchAction.h>
#import <WebCore/TransformationMatrix.h>
#import <WebCore/WebCoreCALayerExtras.h>
#import <pal/spi/cocoa/QuartzCoreSPI.h>
#import <ranges>
#import <wtf/SoftLinking.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/cocoa/VectorCocoa.h>

#if HAVE(CORE_ANIMATION_SEPARATED_LAYERS)
#import "WKSeparatedImageView.h"
#endif

#import <pal/cocoa/CoreMaterialSoftLink.h>

namespace WebKit {

static void collectDescendantViewsAtPoint(Vector<RetainPtr<UIView>, 16>& viewsAtPoint, UIView *parent, CGPoint point, UIEvent *event)
{
    if (parent.clipsToBounds && ![parent pointInside:point withEvent:event])
        return;

    if (parent.layer.mask && ![parent.layer _web_maskContainsPoint:point])
        return;

    auto subviews = makeVector<RetainPtr<UIView>>([parent subviews]);
    for (RetainPtr view : subviews) {
        CGPoint subviewPoint = [view convertPoint:point fromView:parent];

        auto transform = WebCore::TransformationMatrix { [[view layer] transform] };
        if (!transform.isInvertible())
            continue;

        auto handlesEvent = [&] {
            // FIXME: isUserInteractionEnabled is mostly redundant with event regions for web content layers.
            // It is currently only needed for scroll views.
            if (![view isUserInteractionEnabled])
                return false;

            if (CGRectIsEmpty([view frame]))
                return false;

            if (![view pointInside:subviewPoint withEvent:event])
                return false;

            if ([view conformsToProtocol:@protocol(WKNativelyInteractible)])
                return true;

            if (![view isKindOfClass:[WKCompositingView class]])
                return true;
            if (RefPtr node = RemoteLayerTreeNode::forCALayer([view layer]))
                return node->eventRegion().contains(WebCore::IntPoint(subviewPoint));
            return false;
        }();

        if (handlesEvent)
            viewsAtPoint.append(view);

        if (![view subviews])
            return;

        collectDescendantViewsAtPoint(viewsAtPoint, view.get(), subviewPoint, event);
    };
}

#if ENABLE(EDITABLE_REGION)

static void collectDescendantViewsInRect(Vector<RetainPtr<UIView>, 16>& viewsInRect, UIView *parent, CGRect rect)
{
    if (parent.clipsToBounds && !CGRectIntersectsRect(parent.bounds, rect))
        return;

    if (parent.layer.mask && ![parent.layer _web_maskMayIntersectRect:rect])
        return;

    auto subviews = makeVector<RetainPtr<UIView>>([parent subviews]);
    for (RetainPtr view : subviews) {
        CGRect subviewRect = [view convertRect:rect fromView:parent];

        auto intersectsRect = [&] {
            // FIXME: isUserInteractionEnabled is mostly redundant with event regions for web content layers.
            //        It is currently only needed for scroll views.
            if (![view isUserInteractionEnabled])
                return false;

            if (CGRectIsEmpty([view frame]))
                return false;

            if (!CGRectIntersectsRect(subviewRect, [view bounds]))
                return false;

            if (![view isKindOfClass:WKCompositingView.class])
                return true;
            if (RefPtr node = RemoteLayerTreeNode::forCALayer([view layer]))
                return node->eventRegion().intersects(WebCore::IntRect { subviewRect });
            return false;
        }();

        if (intersectsRect)
            viewsInRect.append(view);

        if (![view subviews])
            return;

        collectDescendantViewsInRect(viewsInRect, view.get(), subviewRect);
    };
}

bool mayContainEditableElementsInRect(UIView *rootView, const WebCore::FloatRect& rect)
{
    Vector<RetainPtr<UIView>, 16> viewsInRect;
    collectDescendantViewsInRect(viewsInRect, rootView, rect);
    if (viewsInRect.isEmpty())
        return false;
    bool possiblyHasEditableElements = true;
    for (RetainPtr view : viewsInRect | std::views::reverse) {
        if (![view isKindOfClass:WKCompositingView.class])
            continue;
        RefPtr node = RemoteLayerTreeNode::forCALayer([view layer]);
        if (!node)
            continue;
        WebCore::IntRect rectToTest { [view convertRect:rect fromView:rootView] };
        if (node->eventRegion().containsEditableElementsInRect(rectToTest))
            return true;
        bool hasEditableRegion = node->eventRegion().hasEditableRegion();
        if (hasEditableRegion && node->eventRegion().contains(rectToTest))
            return false;
        if (hasEditableRegion)
            possiblyHasEditableElements = false;
    }
    return possiblyHasEditableElements;
}

#endif // ENABLE(EDITABLE_REGION)

static bool isScrolledBy(WKChildScrollView* scrollView, UIView *hitView)
{
    auto scrollLayerID = RemoteLayerTreeNode::layerID(scrollView.layer);

    for (UIView *view = hitView; view; view = [view superview]) {
        if (view == scrollView)
            return true;

        RefPtr node = RemoteLayerTreeNode::forCALayer(view.layer);
        if (node && scrollLayerID) {
            if (node->actingScrollContainerID() == scrollLayerID)
                return true;
            if (node->stationaryScrollContainerIDs().contains(scrollLayerID))
                return false;
        }
    }

    return false;
}

// We only hit WKChildScrollView directly if its content layer doesn't have an event region, as there is nothing interesting in it.
enum class ChildScrollViewBehavior : bool { Occludes, Ignore };

struct HitRemoteLayerTreeNode {
    Ref<RemoteLayerTreeNode> node;
    WebCore::IntPoint pointInNode;
};

static std::optional<HitRemoteLayerTreeNode> remoteLayerTreeNodeAtPoint(UIView *rootView, const WebCore::IntPoint& point, ChildScrollViewBehavior childScrollViewBehavior)
{
    Vector<RetainPtr<UIView>, 16> viewsAtPoint;
    collectDescendantViewsAtPoint(viewsAtPoint, rootView, point, nil);

    for (RetainPtr view : viewsAtPoint | std::views::reverse) {
        if (childScrollViewBehavior == ChildScrollViewBehavior::Occludes && [view isKindOfClass:[WKChildScrollView class]])
            return std::nullopt;

        if (![view isKindOfClass:[WKCompositingView class]])
            continue;

        RefPtr node = RemoteLayerTreeNode::forCALayer([view layer]);
        if (!node)
            return std::nullopt;

        return HitRemoteLayerTreeNode { node.releaseNonNull(), WebCore::IntPoint { [view convertPoint:point fromView:rootView] } };
    }

    return std::nullopt;
}

OptionSet<WebCore::TouchAction> touchActionsForPoint(UIView *rootView, const WebCore::IntPoint& point)
{
    auto hit = remoteLayerTreeNodeAtPoint(rootView, point, ChildScrollViewBehavior::Occludes);
    if (!hit)
        return { WebCore::TouchAction::Auto };

    return hit->node->eventRegion().touchActionsForPoint(hit->pointInNode);
}

#if ENABLE(CONTROL_TRACKING_REGIONS)
std::optional<ControlTrackingHit> controlTrackingHitForPoint(UIView *rootView, const WebCore::IntPoint& point)
{
    auto hit = remoteLayerTreeNodeAtPoint(rootView, point, ChildScrollViewBehavior::Occludes);
    if (!hit)
        return std::nullopt;

    auto target = hit->node->eventRegion().controlTrackingTargetForPoint(hit->pointInNode);
    if (!target)
        return std::nullopt;

    RefPtr frame = WebFrameProxy::webFrame(target->frameIdentifier);
    if (!frame || frame->process().coreProcessIdentifier() != target->processIdentifier)
        return std::nullopt;

    auto touchActions = hit->node->eventRegion().touchActionsForPoint(hit->pointInNode);

    // Locations for a frame in another process than its parent are relative to the root of its hosted layer tree.
    for (RetainPtr view = hit->node->uiView(); view && view != rootView; view = [view superview]) {
        if (RefPtr node = RemoteLayerTreeNode::forCALayer([view layer]); node && node->remoteContextHostedIdentifier())
            return ControlTrackingHit { *target, WTF::move(view), touchActions };
    }
    return ControlTrackingHit { *target, rootView, touchActions };
}
#endif

#if ENABLE(WHEEL_EVENT_REGIONS)
OptionSet<WebCore::EventListenerRegionType> eventListenerTypesAtPoint(UIView *rootView, const WebCore::IntPoint& point)
{
    auto hit = remoteLayerTreeNodeAtPoint(rootView, point, ChildScrollViewBehavior::Ignore);
    if (!hit)
        return { };

    return hit->node->eventRegion().eventListenerRegionTypesForPoint(hit->pointInNode);
}
#endif

UIScrollView *findActingScrollParent(UIScrollView *scrollView, const RemoteLayerTreeHost& host)
{
    HashSet<WebCore::PlatformLayerIdentifier> scrollersToSkip;

    for (UIView *view = [scrollView superview]; view; view = [view superview]) {
        if ([view isKindOfClass:[WKChildScrollView class]] && !scrollersToSkip.contains(*RemoteLayerTreeNode::layerID(view.layer))) {
            // FIXME: Ideally we would return the scroller we want in all cases but the current UIKit SPI only allows returning a non-ancestor.
            return nil;
        }
        if (RefPtr node = RemoteLayerTreeNode::forCALayer(view.layer)) {
            if (RefPtr actingParent = host.nodeForID(node->actingScrollContainerID())) {
                if (auto scrollView = dynamic_objc_cast<UIScrollView>(actingParent->uiView()))
                    return scrollView;
            }

            scrollersToSkip.addAll(node->stationaryScrollContainerIDs());
        }
    }
    return nil;
}

static Class scrollViewScrollIndicatorClassSingleton()
{
    static Class scrollIndicatorClass = NSClassFromString(@"_UIScrollViewScrollIndicator");
    return scrollIndicatorClass;
}

}

@interface UIView (WKHitTesting)
- (UIView *)_web_findDescendantViewAtPoint:(CGPoint)point withEvent:(UIEvent *)event;
@end

@implementation UIView (WKHitTesting)

- (UIView *)_web_findDescendantViewAtPoint:(CGPoint)point withEvent:(UIEvent *)event
{
    Vector<RetainPtr<UIView>, 16> viewsAtPoint;
    WebKit::collectDescendantViewsAtPoint(viewsAtPoint, self, point, event);

    LOG_WITH_STREAM(UIHitTesting, stream << (void*)self << "_web_findDescendantViewAtPoint " << WebCore::FloatPoint(point) << " found " << viewsAtPoint.size() << " views");

    for (RetainPtr view : viewsAtPoint | std::views::reverse) {
        if ([view conformsToProtocol:@protocol(WKNativelyInteractible)]) {
            LOG_WITH_STREAM(UIHitTesting, stream << " " << (void*)view.get() << " is natively interactible");
            CGPoint subviewPoint = [view convertPoint:point fromView:self];
            return [view hitTest:subviewPoint withEvent:event];
        }

        if ([view isKindOfClass:[WKChildScrollView class]]) {
            if (WebKit::isScrolledBy((WKChildScrollView *)view.get(), viewsAtPoint.last().get())) {
                LOG_WITH_STREAM(UIHitTesting, stream << " " << (void*)view.get() << " is child scroll view and scrolled by " << (void*)viewsAtPoint.last().get());
                return view.autorelease();
            }
        }

        if ([view isKindOfClass:WebKit::scrollViewScrollIndicatorClassSingleton()] && [[view superview] isKindOfClass:WKChildScrollView.class]) {
            if (WebKit::isScrolledBy((WKChildScrollView *)[view superview], viewsAtPoint.last().get())) {
                LOG_WITH_STREAM(UIHitTesting, stream << " " << (void*)view.get() << " is the scroll indicator of child scroll view, which is scrolled by " << (void*)viewsAtPoint.last().get());
                return view.autorelease();
            }
        }

        LOG_WITH_STREAM(UIHitTesting, stream << " ignoring " << [view class] << " " << (void*)view.get());
    }

    LOG_WITH_STREAM(UIHitTesting, stream << (void*)self << "_web_findDescendantViewAtPoint found no interactive views");
    return nil;
}

@end

@implementation WKCompositingView

+ (Class)layerClass
{
    return [WKCompositingLayer class];
}

- (UIView *)hitTest:(CGPoint)point withEvent:(UIEvent *)event
{
    return [self _web_findDescendantViewAtPoint:point withEvent:event];
}

- (NSString *)description
{
    return WebKit::RemoteLayerTreeNode::appendLayerDescription(super.description, self.layer);
}

@end

@implementation WKTransformView

+ (Class)layerClass
{
    return [CATransformLayer class];
}

@end

@implementation WKBackdropView

+ (Class)layerClass
{
    return [CABackdropLayer class];
}

@end

@implementation WKPortalView

+ (Class)layerClass
{
    return [CAPortalLayer class];
}

@end

@implementation WKShapeView

+ (Class)layerClass
{
    return [CAShapeLayer class];
}

@end

#if HAVE(CORE_MATERIAL)

@implementation WKMaterialView

+ (Class)layerClass
{
    return PAL::getMTMaterialLayerClassSingleton();
}

@end

#endif

#if HAVE(MATERIAL_HOSTING)

@implementation WKMaterialHostingView {
    RetainPtr<UIView> _hostingView;
    RetainPtr<UIView> _contentView;
}

- (instancetype)init
{
    self = [super init];
    if (!self)
        return nil;

    _contentView = adoptNS([[UIView alloc] init]);
    _hostingView = [WKMaterialHostingSupport hostingView:_contentView.get()];

    [self addSubview:_hostingView.get()];

    return self;
}

- (UIView *)contentView
{
    return _contentView.get();
}

- (void)updateHostingSize:(WebCore::FloatSize)size
{
    [_hostingView setFrame:CGRectMake(0, 0, size.width(), size.height())];
}

- (void)updateMaterialEffectType:(WKHostedMaterialEffectType)materialEffectType colorScheme:(WKHostedMaterialColorScheme)colorScheme cornerRadius:(CGFloat)cornerRadius
{
    [WKMaterialHostingSupport updateHostingView:_hostingView.get() contentView:_contentView.get() materialEffectType:materialEffectType colorScheme:colorScheme cornerRadius:cornerRadius];
}

@end

#endif

#if HAVE(CORE_ANIMATION_SEPARATED_LAYERS)
@interface WKSeparatedImageView (WKContentControlled) <WKContentControlled>
@end
@implementation WKSeparatedImageView (WKContentControlled)
@end
#endif

@implementation WKUIRemoteView

- (instancetype)initWithFrame:(CGRect)frame pid:(pid_t)pid contextID:(uint32_t)contextID
{
    self = [super initWithFrame:frame pid:pid contextID:contextID];
    if (!self)
        return nil;

#if PLATFORM(MACCATALYST)
    // When running iOS apps on macOS, kCAContextIgnoresHitTest isn't respected; instead, we avoid
    // hit-testing to the remote context by disabling hit-testing on its host layer. See
    // <rdar://problem/40591107> for more details.
    self.layerHost.allowsHitTesting = NO;
#endif

    return self;
}

- (UIView *)hitTest:(CGPoint)point withEvent:(UIEvent *)event
{
    return [self _web_findDescendantViewAtPoint:point withEvent:event];
}

- (NSString *)description
{
    return WebKit::RemoteLayerTreeNode::appendLayerDescription(super.description, self.layer);
}

@end

@implementation WKChildScrollView

- (instancetype)initWithFrame:(CGRect)frame
{
    self = [super initWithFrame:frame];
    if (!self)
        return nil;

// FIXME: Likely we can remove this special case for watchOS.
#if !PLATFORM(WATCHOS)
    self.contentInsetAdjustmentBehavior = UIScrollViewContentInsetAdjustmentNever;
#endif

    return self;
}

- (BOOL)gestureRecognizer:(UIGestureRecognizer *)gestureRecognizer shouldRequireFailureOfGestureRecognizer:(UIGestureRecognizer *)otherGestureRecognizer
{
    if (RetainPtr otherDeferringGestureRecognizer = dynamic_objc_cast<WKDeferringGestureRecognizer>(otherGestureRecognizer))
        return [otherDeferringGestureRecognizer shouldDeferGestureRecognizer:gestureRecognizer];

    return NO;
}

- (BOOL)gestureRecognizer:(UIGestureRecognizer *)gestureRecognizer shouldBeRequiredToFailByGestureRecognizer:(UIGestureRecognizer *)otherGestureRecognizer
{
    if (RetainPtr deferringGestureRecognizer = dynamic_objc_cast<WKDeferringGestureRecognizer>(gestureRecognizer))
        return [deferringGestureRecognizer shouldDeferGestureRecognizer:otherGestureRecognizer];

    return NO;
}

@end

#endif // PLATFORM(IOS_FAMILY)
