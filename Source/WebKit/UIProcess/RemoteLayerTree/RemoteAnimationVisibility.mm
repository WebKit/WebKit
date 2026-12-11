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
#import "RemoteAnimationVisibility.h"

#if ENABLE(THREADED_ANIMATIONS)

#import "RemoteAnimationStack.h"
#import "RemoteLayerTreeNode.h"
#import <QuartzCore/CALayer.h>
#import <wtf/Borrow.h>

#if PLATFORM(IOS_FAMILY)
#import <UIKit/UIScrollView.h>
#endif

namespace WebKit {

#if PLATFORM(IOS_FAMILY)
// Content within this fraction of a scroll view's size outside of its visible area may soon be
// scrolled into view, so it is considered visible.
static constexpr CGFloat scrollViewVisibilityMarginRatio = 0.5;
#endif

// 480 points-per-second means 4 points-per-frame when updating at 120Hz
// which is what we use on ProMotion devices as the high frame rate display
// link update cadence.
static constexpr double fastAnimationSpeedThreshold = 480;

// Animations changing values in discrete steps warrant a high frame rate if they change values more
// often than the display update cadence at a lower frame rate so that all steps are visible.
static constexpr double maximumStepsPerSecondAtLowFrameRate = 60;

static constexpr Seconds speedUpdateInterval = 50_ms;
static constexpr Seconds fastAnimationHysteresis = 250_ms;

auto RemoteAnimationVisibility::update(CALayer *rootLayer, const Vector<AnimatedLayer>& animatedLayers, NOESCAPE const AnimationStackForNode& animationStackForNode) -> Vector<AnimatedLayer>
{
    m_needsUpdate = false;

    VisibilityCache visibilityCache;
    HashSet<WebCore::PlatformLayerIdentifier> layerIDsThatMayBeVisible;
    HashMap<WebCore::PlatformLayerIdentifier, ScreenGeometry> screenGeometries;
    Vector<AnimatedLayer> animatedLayersThatBecameVisible;
    bool hasVisibleMonotonicAnimations = false;

    for (auto& animatedLayer : borrow(animatedLayers)) {
        RefPtr node = animatedLayer.node;
        if (node && !animatedContentMayBeVisible(*node, rootLayer, visibilityCache, animationStackForNode))
            continue;

        layerIDsThatMayBeVisible.add(animatedLayer.layerID);

        if (!animatedLayer.animationStack->hasTimeBasedAnimations())
            continue;

        hasVisibleMonotonicAnimations = true;
        if (!m_layerIDsThatMayBeVisible.contains(animatedLayer.layerID))
            animatedLayersThatBecameVisible.append(animatedLayer);

        if (node && animatedLayer.animationStack->hasTimeBasedTransformAnimations())
            screenGeometries.set(animatedLayer.layerID, computeScreenGeometry(*node, rootLayer, animationStackForNode));
    }

    bool animatedLayersThatMayBeVisibleChanged = screenGeometries.size() != m_screenGeometries.size();
    for (auto layerID : screenGeometries.keys()) {
        if (animatedLayersThatMayBeVisibleChanged)
            break;
        animatedLayersThatMayBeVisibleChanged = !m_screenGeometries.contains(layerID);
    }

    m_layerIDsThatMayBeVisible = WTF::move(layerIDsThatMayBeVisible);
    m_screenGeometries = WTF::move(screenGeometries);
    m_hasVisibleMonotonicAnimations = hasVisibleMonotonicAnimations;

    // Speeds are determined again right away as layers with time-based transform animations come into view.
    auto now = MonotonicTime::now();
    auto forceUpdate = animatedLayersThatMayBeVisibleChanged ? ForceUpdate::Yes : ForceUpdate::No;
    if (shouldUpdateSpeeds(now, forceUpdate)) {
        HashMap<WebCore::PlatformLayerIdentifier, Ref<const RemoteAnimationStack>> animationStacks;
        for (auto& animatedLayer : borrow(animatedLayers))
            animationStacks.add(animatedLayer.layerID, animatedLayer.animationStack);
        updateHighImpactMonotonicAnimations(now, [&](WebCore::PlatformLayerIdentifier layerID) -> RefPtr<const RemoteAnimationStack> {
            auto iterator = animationStacks.find(layerID);
            if (iterator == animationStacks.end())
                return nullptr;
            return iterator->value.ptr();
        }, ForceUpdate::Yes);
    }

    return animatedLayersThatBecameVisible;
}

auto RemoteAnimationVisibility::computeScreenGeometry(const RemoteLayerTreeNode& node, CALayer *rootLayer, NOESCAPE const AnimationStackForNode& animationStackForNode) -> ScreenGeometry
{
    ScreenGeometry geometry;

    RetainPtr layer = node.layer();
    auto bounds = [layer bounds];
    auto anchorPoint = [layer anchorPoint];
    geometry.anchorPoint = { static_cast<float>(anchorPoint.x * bounds.size.width), static_cast<float>(anchorPoint.y * bounds.size.height) };

    RetainPtr<CALayer> superlayer = [layer superlayer];
    if (!superlayer || !rootLayer)
        return geometry;

    auto origin = [superlayer convertPoint:CGPointZero toLayer:rootLayer];
    auto mappedX = [superlayer convertPoint:CGPointMake(1, 0) toLayer:rootLayer];
    auto mappedY = [superlayer convertPoint:CGPointMake(0, 1) toLayer:rootLayer];
    auto scaleX = std::hypot(mappedX.x - origin.x, mappedX.y - origin.y);
    auto scaleY = std::hypot(mappedY.x - origin.x, mappedY.y - origin.y);
    auto scale = std::max(scaleX, scaleY);
    if (std::isfinite(scale))
        geometry.scale = scale;

    for (RetainPtr<CALayer> ancestor = superlayer; ancestor && ancestor.get() != rootLayer; ancestor = [ancestor superlayer]) {
        RefPtr ancestorNode = RemoteLayerTreeNode::forCALayer(ancestor.get());
        if (!ancestorNode)
            continue;
        RefPtr animationStack = animationStackForNode(*ancestorNode);
        if (animationStack && animationStack->hasTimeBasedTransformAnimations())
            geometry.animatedAncestors.append(ancestorNode->layerID());
    }

    return geometry;
}

bool RemoteAnimationVisibility::shouldUpdateSpeeds(MonotonicTime now, ForceUpdate forceUpdate) const
{
    return forceUpdate == ForceUpdate::Yes || !m_lastSpeedUpdateTime || now - m_lastSpeedUpdateTime >= speedUpdateInterval;
}

bool RemoteAnimationVisibility::updateHighImpactMonotonicAnimations(MonotonicTime now, NOESCAPE const AnimationStackForLayerID& animationStackForLayerID, ForceUpdate forceUpdate)
{
    if (!shouldUpdateSpeeds(now, forceUpdate))
        return false;
    m_lastSpeedUpdateTime = now;

    // First, determine how fast each animated layer moves on screen due to its own animations.
    HashMap<WebCore::PlatformLayerIdentifier, double> screenSpeeds;
    double maximumStepsPerSecond = 0;
    for (auto& [layerID, geometry] : m_screenGeometries) {
        RefPtr animationStack = animationStackForLayerID(layerID);
        if (!animationStack)
            continue;
        auto motion = animationStack->timeBasedTransformMotion(geometry.anchorPoint);
        if (!motion)
            continue;
        if (std::isfinite(motion->speed))
            screenSpeeds.set(layerID, motion->speed * geometry.scale);
        if (std::isfinite(motion->stepsPerSecond))
            maximumStepsPerSecond = std::max(maximumStepsPerSecond, motion->stepsPerSecond);
    }

    // Now, account for animated ancestors moving the layer as well.
    double maximumScreenSpeed = 0;
    for (auto& [layerID, screenSpeed] : screenSpeeds) {
        auto totalScreenSpeed = screenSpeed;
        if (auto iterator = m_screenGeometries.find(layerID); iterator != m_screenGeometries.end()) {
            for (auto ancestorLayerID : iterator->value.animatedAncestors)
                totalScreenSpeed += screenSpeeds.get(ancestorLayerID);
        }
        maximumScreenSpeed = std::max(maximumScreenSpeed, totalScreenSpeed);
    }

    if (maximumScreenSpeed >= fastAnimationSpeedThreshold || maximumStepsPerSecond > maximumStepsPerSecondAtLowFrameRate)
        m_lastFastAnimationTime = now;
    else if (m_screenGeometries.isEmpty()) {
        // Animations slowing down keep warranting a high frame rate for a little while, but not once
        // no layer with time-based transform animations may be visible anymore.
        m_lastFastAnimationTime = { };
    }

    bool hasHighImpactMonotonicAnimationsThatMayBeVisible = m_lastFastAnimationTime && now - m_lastFastAnimationTime < fastAnimationHysteresis;
    if (hasHighImpactMonotonicAnimationsThatMayBeVisible == m_hasHighImpactMonotonicAnimationsThatMayBeVisible)
        return false;

    m_hasHighImpactMonotonicAnimationsThatMayBeVisible = hasHighImpactMonotonicAnimationsThatMayBeVisible;
    return true;
}

bool RemoteAnimationVisibility::animatedContentMayBeVisible(const RemoteLayerTreeNode& node, CALayer *rootLayer, VisibilityCache& visibilityCache, NOESCAPE const AnimationStackForNode& animationStackForNode)
{
    if (auto cachedMayBeVisible = visibilityCache.getOptional(node.layerID()))
        return *cachedMayBeVisible;

    auto mayBeVisible = computeAnimatedContentMayBeVisible(node, rootLayer, visibilityCache, animationStackForNode);
    visibilityCache.set(node.layerID(), mayBeVisible);
    return mayBeVisible;
}

bool RemoteAnimationVisibility::computeAnimatedContentMayBeVisible(const RemoteLayerTreeNode& node, CALayer *rootLayer, VisibilityCache& visibilityCache, NOESCAPE const AnimationStackForNode& animationStackForNode)
{
    // Without a known extent, the animated content could be anywhere.
    auto& animationExtent = node.animationExtent();
    if (!animationExtent)
        return true;

    RetainPtr layer = node.layer();
    RetainPtr<CALayer> ancestor = [layer superlayer];
    // This layer is not in the hierarchy yet, we'll find out once the commit is applied.
    if (!ancestor)
        return true;

    if (!rootLayer)
        return true;

    // The extent is in the layer's coordinate space without its transform, which is what time-based animations
    // change, so map it to the superlayer's coordinate space using only the layer's position.
    auto bounds = [layer bounds];
    auto anchorPoint = [layer anchorPoint];
    auto position = [layer position];
    CGRect rect = CGRectOffset(*animationExtent, position.x - bounds.origin.x - anchorPoint.x * bounds.size.width, position.y - bounds.origin.y - anchorPoint.y * bounds.size.height);

    while (true) {
        // Layers outside of the root view's layer don't affect the visibility of its content.
        if (ancestor == rootLayer)
            return true;

        if ([ancestor isHidden] || ![ancestor opacity])
            return false;

        if ([ancestor masksToBounds]) {
            auto clipRect = [ancestor bounds];
#if PLATFORM(IOS_FAMILY)
            if ([[ancestor delegate] isKindOfClass:UIScrollView.class])
                clipRect = CGRectInset(clipRect, -clipRect.size.width * scrollViewVisibilityMarginRatio, -clipRect.size.height * scrollViewVisibilityMarginRatio);
#endif
            rect = CGRectIntersection(rect, clipRect);
            if (CGRectIsEmpty(rect))
                return false;
        }

        // Assume this layer may be visible if the ancestor's layer itself may be.
        if (RefPtr ancestorNode = RemoteLayerTreeNode::forCALayer(ancestor.get())) {
            RefPtr animationStack = animationStackForNode(*ancestorNode);
            if (animationStack && animationStack->hasTimeBasedAnimations() && animationStack->affectsTransform())
                return animatedContentMayBeVisible(*ancestorNode, rootLayer, visibilityCache, animationStackForNode);
        }

        RetainPtr<CALayer> superlayer = [ancestor superlayer];
        if (!superlayer)
            return true;

        rect = [ancestor convertRect:rect toLayer:superlayer.get()];
        ancestor = WTF::move(superlayer);
    }
}

} // namespace WebKit

#endif // ENABLE(THREADED_ANIMATIONS)
