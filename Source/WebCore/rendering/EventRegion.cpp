/*
 * Copyright (C) 2019 Apple Inc. All rights reserved.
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
#include "EventRegion.h"

#include "BorderShapePainter.h"
#include "ContainerNodeInlines.h"
#include "DocumentQuirks.h"
#include "ElementInlines.h"
#include "EventTrackingRegions.h"
#include "FrameTree.h"
#include "HTMLFormControlElement.h"
#include "LocalFrame.h"
#include "Logging.h"
#include "Path.h"
#include "PathUtilities.h"
#include "PluginViewBase.h"
#include "Quirks.h"
#include "RenderAncestorIterator.h"
#include "RenderBox.h"
#include "RenderElementInlines.h"
#include "RenderObjectInlines.h"
#include "RenderWidget.h"
#include "SimpleRange.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "WindRule.h"
#include <wtf/Borrow.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/TextStream.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(EventRegionContext);

EventRegionContext::EventRegionContext(EventRegion& eventRegion)
    : m_eventRegion(eventRegion)
{
}

EventRegionContext::~EventRegionContext() = default;

static Region approximateShapeAsRegion(const Paint::BorderShapePainter& borderShape, unsigned stepLength = defaultRegionApproximationStepLength)
{
    auto shapeRect = FloatRect { borderShape.borderRect() };
    Region region { enclosingIntRect(shapeRect) };

    auto polygon = borderShape.outerShapeAsPolygon();
    if (polygon.isEmpty())
        return region;

    auto rectBetween = [](FloatPoint a, FloatPoint b) {
        FloatPoint minimumPoint { std::min(a.x(), b.x()), std::min(a.y(), b.y()) };
        FloatPoint maximumPoint { std::max(a.x(), b.x()), std::max(a.y(), b.y()) };
        return enclosingIntRect(FloatRect { minimumPoint, FloatSize { maximumPoint.x() - minimumPoint.x(), maximumPoint.y() - minimumPoint.y() } });
    };

    auto subtractCorner = [&](const FloatPoint& corner, const FloatRect& cornerBox) {
        if (cornerBox.isEmpty())
            return;

        auto searchBox = cornerBox;
        searchBox.inflate(1);

        auto isInCorner = [&](size_t index) {
            return searchBox.contains(polygon[index % polygon.size()]);
        };

        std::optional<size_t> runStart;
        for (size_t index = 0; index < polygon.size(); ++index) {
            if (isInCorner(index) && !isInCorner(index + polygon.size() - 1)) {
                runStart = index;
                break;
            }
        }
        if (!runStart)
            return;

        Vector<FloatPoint> outline;
        for (size_t index = *runStart; isInCorner(index) && outline.size() < polygon.size(); ++index)
            outline.append(polygon[index % polygon.size()]);
        if (outline.size() < 2)
            return;

        Vector<float> lengthUpTo { 0 };
        for (size_t index = 1; index < outline.size(); ++index)
            lengthUpTo.append(lengthUpTo.last() + (outline[index] - outline[index - 1]).diagonalLength());
        auto totalLength = lengthUpTo.last();
        if (!totalLength)
            return;

        auto count = regionApproximationRectCountForCorner(cornerBox.size(), stepLength);
        size_t segment = 1;
        for (unsigned sample = 1; sample <= count; ++sample) {
            auto targetLength = totalLength * sample / (count + 1);
            while (segment < outline.size() - 1 && lengthUpTo[segment] < targetLength)
                ++segment;
            auto segmentLength = lengthUpTo[segment] - lengthUpTo[segment - 1];
            auto fraction = segmentLength ? (targetLength - lengthUpTo[segment - 1]) / segmentLength : 0;
            auto point = outline[segment - 1] + (outline[segment] - outline[segment - 1]) * fraction;
            region.subtract(rectBetween(corner, point));
        }
    };

    auto& radii = borderShape.radii();

    auto cornerBoxAt = [&](const FloatPoint& corner, const LayoutSize& radius, float xDirection, float yDirection) {
        auto size = FloatSize { radius };
        FloatPoint origin {
            xDirection > 0 ? corner.x() : corner.x() - size.width(),
            yDirection > 0 ? corner.y() : corner.y() - size.height(),
        };
        return FloatRect { origin, size };
    };

    subtractCorner(shapeRect.minXMinYCorner(), cornerBoxAt(shapeRect.minXMinYCorner(), radii.topLeft(), 1, 1));
    subtractCorner(shapeRect.maxXMinYCorner(), cornerBoxAt(shapeRect.maxXMinYCorner(), radii.topRight(), -1, 1));
    subtractCorner(shapeRect.minXMaxYCorner(), cornerBoxAt(shapeRect.minXMaxYCorner(), radii.bottomLeft(), 1, -1));
    subtractCorner(shapeRect.maxXMaxYCorner(), cornerBoxAt(shapeRect.maxXMaxYCorner(), radii.bottomRight(), -1, -1));

    return region;
}

void EventRegionContext::unite(const FloatRoundedRect& roundedRect, const RenderObject& renderer, const Style::ComputedStyle& style, bool overrideUserModifyIsEditable, ContributeToInteractionRegions contributeToInteractionRegions)
{
    uniteShapeRegion(approximateAsRegion(roundedRect), roundedRect.rect(), renderer, style, overrideUserModifyIsEditable, contributeToInteractionRegions);
}

void EventRegionContext::unite(const Paint::BorderShapePainter& borderShape, float deviceScaleFactor, const RenderObject& renderer, const Style::ComputedStyle& style, bool overrideUserModifyIsEditable, ContributeToInteractionRegions contributeToInteractionRegions)
{
    if (!borderShape.hasNonRoundCornerShape()) {
        unite(borderShape.deprecatedPixelSnappedRoundedRect(deviceScaleFactor), renderer, style, overrideUserModifyIsEditable, contributeToInteractionRegions);
        return;
    }

    uniteShapeRegion(approximateShapeAsRegion(borderShape), FloatRect { borderShape.borderRect() }, renderer, style, overrideUserModifyIsEditable, contributeToInteractionRegions);
}

void EventRegionContext::uniteShapeRegion(Region&& shapeRegion, const FloatRect& shapeBounds, const RenderObject& renderer, const Style::ComputedStyle& style, bool overrideUserModifyIsEditable, ContributeToInteractionRegions contributeToInteractionRegions)
{
    m_eventRegion.unite(transformAndClip(WTF::move(shapeRegion)), renderer, style, overrideUserModifyIsEditable);

#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
    if (contributeToInteractionRegions == ContributeToInteractionRegions::No)
        return;

    auto rect = shapeBounds;
    if (auto* modelObject = dynamicDowncast<RenderLayerModelObject>(renderer))
        rect = snapRectToDevicePixelsIfNeeded(rect, *modelObject);
    // Same transform and clip as transformAndClip().
    auto layerBounds = rect;
    if (!m_transformStack.isEmpty())
        layerBounds = m_transformStack.last().mapRect(layerBounds);
    if (!m_clipStack.isEmpty())
        layerBounds.intersect(m_clipStack.last());

    // Same transform as transformAndClip().
    std::optional<AffineTransform> transform;
    if (!m_transformStack.isEmpty()) {
        transform = m_transformStack.last();
        rect = transform->mapRect(rect);
    }

    // The paths we generate to match shapes are complete and relative to the bounds.
    // But the layerBounds we pass are already clipped.
    // Keep track of the offset so we can adjust the paths location if needed.
    auto clipOffset = rect.location() - layerBounds.location();

    uniteInteractionRegions(renderer, layerBounds, clipOffset, transform);
#else
    UNUSED_PARAM(shapeBounds);
    UNUSED_PARAM(renderer);
    UNUSED_PARAM(contributeToInteractionRegions);
#endif
}

Region EventRegionContext::transformAndClip(Region&& region) const
{
    if (!m_transformStack.isEmpty())
        region = m_transformStack.last().mapRegion(region);
    if (!m_clipStack.isEmpty())
        region.intersect(m_clipStack.last());
    return WTF::move(region);
}

bool EventRegionContext::uniteWouldNotChangeRegions(const FloatRect& rect, const RenderObject& renderer, const Style::ComputedStyle& style, bool overrideUserModifyIsEditable) const
{
#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
    if (renderer.page().shouldBuildInteractionRegions())
        return false;
#endif
    auto region = approximateAsRegion(FloatRoundedRect(rect));
    auto transformedAndClippedRegion = transformAndClip(WTF::move(region));
    return m_eventRegion.uniteWouldNotChangeRegions(transformedAndClippedRegion, renderer, style, overrideUserModifyIsEditable);
}

bool EventRegionContext::contains(const IntRect& rect) const
{
    if (m_transformStack.isEmpty())
        return m_eventRegion.contains(rect);

    return m_eventRegion.contains(m_transformStack.last().mapRect(rect));
}

#if ENABLE(TOUCH_EVENT_REGIONS)
static void addRendererAndAncestors(SingleThreadWeakHashSet<const RenderElement>& renderers, const RenderElement* renderer)
{
    for (CheckedPtr current = renderer; current; current = current->parent()) {
        if (!renderers.add(*current).isNewEntry)
            return;
    }
}

static constexpr unsigned maximumTouchEventTargetCountForSubtreePruning = 64;

static std::optional<SingleThreadWeakHashSet<const RenderElement>> computeTouchEventTargetAncestors(const Document& document)
{
    // Mouse listeners are not always in touchEventTargets() when the simulated mouse quirk applies.
    if (document.quirks().mayDispatchSimulatedMouseEvents())
        return std::nullopt;

    SingleThreadWeakHashSet<const RenderElement> ancestors;
    unsigned targetCount = 0;
    auto addTarget = [&](Node& target) {
        if (++targetCount > maximumTouchEventTargetCountForSubtreePruning)
            return false;

        RefPtr element = dynamicDowncast<Element>(target);
        if (!element)
            return true;

        if (CheckedPtr renderer = element->renderer()) {
            // Exclude renderer itself; its own style already carries its listener types.
            CheckedPtr parent = renderer->parent();
            addRendererAndAncestors(ancestors, parent.get());
            return true;
        }

        // The children of a display: contents element can be in anonymous boxes, which don't
        // inherit its types.
        return !element->hasDisplayContents();
    };

    for (auto entry : document.touchEventTargetsIncludingSubframeDocuments()) {
        Ref target = entry.key;
        if (!addTarget(target))
            return std::nullopt;
    }
#if ENABLE(IOS_TOUCH_EVENTS)
    for (auto entry : document.touchEventHandlers()) {
        Ref target = entry.key;
        if (!addTarget(target))
            return std::nullopt;
    }
#endif

    // Reach subframe owners so non-composited subframes still paint into this event region.
    if (RefPtr frame = document.frame()) {
        for (RefPtr child = frame->tree().firstChild(); child; child = child->tree().nextSibling()) {
            CheckedPtr ownerRenderer = child->ownerRenderer();
            if (!ownerRenderer)
                continue;

            CheckedPtr parent = ownerRenderer->parent();
            addRendererAndAncestors(ancestors, parent.get());
        }
    }

    return ancestors;
}

bool EventRegionContext::mayHaveDescendantTouchEventTargets(const RenderElement& renderer)
{
    Ref<const Document> document = renderer.document();
    auto& ancestors = m_knownTouchEventTargetAncestors.ensure(document, [&] {
        return computeTouchEventTargetAncestors(document);
    }).iterator->value;
    return !ancestors || ancestors->contains(renderer);
}

bool EventRegionContext::touchEventListenerRegionsContain(const IntRect& rect, OptionSet<EventListenerRegionType> eventListenerRegionTypes) const
{
    // Descendants are clipped at least as much as this box.
    auto mappedRect = m_transformStack.isEmpty() ? rect : m_transformStack.last().mapRect(rect);
    if (!m_clipStack.isEmpty())
        mappedRect.intersect(m_clipStack.last());
    if (mappedRect.isEmpty())
        return true;

    return m_eventRegion.touchEventListenerRegionsContain(mappedRect, eventListenerRegionTypes);
}
#endif

#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)

static std::optional<FloatRect> guardRectForRegionBounds(const InteractionRegion& region, bool shapeIsInset)
{
    constexpr int minimumSize = 20;
    constexpr int occlusionMargin = 10;
    constexpr int complexSegmentsCount = 20;

    bool isSmallRect = false;
    bool isComplexShape =  region.clipPath
        && region.clipPath->segmentsIfExists()
        && region.clipPath->segmentsIfExists()->size() > complexSegmentsCount;

    auto guardRect = region.rectInLayerCoordinates;

    if (guardRect.width() < minimumSize) {
        guardRect.inflateX(occlusionMargin);
        isSmallRect = true;
    }

    if (guardRect.height() < minimumSize) {
        guardRect.inflateY(occlusionMargin);
        isSmallRect = true;
    }

    if (isSmallRect || isComplexShape || shapeIsInset)
        return guardRect;

    return std::nullopt;
}

void EventRegionContext::uniteInteractionRegions(const RenderObject& renderer, const FloatRect& layerBounds, const FloatSize& clipOffset, const std::optional<AffineTransform>& transform)
{
    if (!renderer.page().shouldBuildInteractionRegions())
        return;

    if (auto renderedRegion = interactionRegionForRenderedRegion(renderer, layerBounds, clipOffset, transform)) {
        auto& [interactionRegion, shapeIsInset, hasNoVisualBorders, guardsCompositedContent] = *renderedRegion;
        auto rectForTracking = enclosingIntRect(interactionRegion.rectInLayerCoordinates);

        if (interactionRegion.type == InteractionRegion::Type::Occlusion) {
            auto result = m_occlusionRects.add(rectForTracking);
            if (!result.isNewEntry)
                return;

            m_interactionRegions.append(interactionRegion);
            return;
        }

        if (interactionRegion.type == InteractionRegion::Type::Guard) {
            if (guardsCompositedContent)
                m_guardContainersWithCompositedContent.add(interactionRegion.nodeIdentifier);

            auto result = m_guardRects.add(rectForTracking, Inflated::No);
            if (!result.isNewEntry)
                return;

            m_interactionRegions.append(interactionRegion);
            return;
        }

        auto result = m_interactionRectsAndContentHints.set(rectForTracking, interactionRegion.contentHint);
        bool defaultContentHint = interactionRegion.contentHint == InteractionRegion::ContentHint::Default;
        if (!result.isNewEntry) {
            if (!defaultContentHint || !sharesRectWithContainerAncestor(renderer, rectForTracking, interactionRegion.nodeIdentifier))
                return;
            m_hasRegionSharingRectWithContainer = true;
        }

        if (defaultContentHint && shouldConsolidateInteractionRegion(renderer, rectForTracking, interactionRegion.nodeIdentifier)) {
            m_consolidatedElements.add(interactionRegion.nodeIdentifier);
            return;
        }

        // This region might be a container we can remove later.
        if (hasNoVisualBorders) {
            if (auto* renderElement = dynamicDowncast<RenderElement>(renderer))
                m_containerRemovalCandidates.add(renderElement->element()->nodeIdentifier());
        }

        auto discoveredAddResult = m_discoveredRegionsByElement.add(interactionRegion.nodeIdentifier, Vector<InteractionRegion>());
        discoveredAddResult.iterator->value.append(interactionRegion);
        if (!discoveredAddResult.isNewEntry)
            return;

        auto guardRect = guardRectForRegionBounds(interactionRegion, shapeIsInset);
        if (guardRect) {
            auto result = m_guardRects.add(enclosingIntRect(guardRect.value()), Inflated::Yes);
            if (result.isNewEntry) {
                m_interactionRegions.append({
                    InteractionRegion::Type::Guard,
                    interactionRegion.nodeIdentifier,
                    guardRect.value()
                });
            }
        }

        m_interactionRegions.append(interactionRegion);
    }
}

bool EventRegionContext::shouldConsolidateInteractionRegion(const RenderObject& renderer, const IntRect& bounds, const NodeIdentifier& nodeIdentifier)
{
    for (auto& ancestor : ancestorsOfType<RenderElement>(renderer)) {
        if (!ancestor.element())
            continue;

        auto ancestorElementIdentifier = ancestor.element()->nodeIdentifier();
        auto discoveredIterator = m_discoveredRegionsByElement.find(ancestorElementIdentifier);

        // The ancestor has no known InteractionRegion, we can skip it.
        if (discoveredIterator == m_discoveredRegionsByElement.end()) {
            // If it has a border / background, stop the search.
            if (ancestor.hasVisibleBoxDecorations())
                return false;
            continue;
        }

        // The ancestor has multiple known rects (e.g. multi-line links), we can skip it.
        if (discoveredIterator->value.size() > 1)
            continue;

        auto& ancestorBounds = discoveredIterator->value.first().rectInLayerCoordinates;

        constexpr float looseContainmentMargin = 3.0;
        FloatRect ancestorBoundsForLooseContainmentCheck = ancestorBounds;
        ancestorBoundsForLooseContainmentCheck.inflate(looseContainmentMargin);

        // The ancestor's InteractionRegion does not contain ours, we don't consolidate and stop the search.
        if (!ancestorBoundsForLooseContainmentCheck.contains(bounds))
            return false;

        constexpr auto maxMargin = 50;
        float marginLeft = bounds.x() - ancestorBounds.x();
        float marginRight = ancestorBounds.maxX() - bounds.maxX();
        float marginTop = bounds.y() - ancestorBounds.y();
        float marginBottom = ancestorBounds.maxY() - bounds.maxY();
        bool majorOverlap = marginLeft <= maxMargin
            && marginRight <= maxMargin
            && marginTop <= maxMargin
            && marginBottom <= maxMargin;

        bool hasNoVisualBorders = !renderer.hasVisibleBoxDecorations();

        bool canConsolidate = hasNoVisualBorders
            && (majorOverlap || nodeIdentifier == ancestorElementIdentifier);

        // We're consolidating the region based on this ancestor, it shouldn't be removed or candidate for removal.
        if (canConsolidate) {
            m_containerRemovalCandidates.remove(ancestorElementIdentifier);
            m_containersToRemove.remove(ancestorElementIdentifier);
            return true;
        }

        // We found a region nested inside a container candidate for removal, flag it for removal.
        if (m_containerRemovalCandidates.remove(ancestorElementIdentifier))
            m_containersToRemove.add(ancestorElementIdentifier);

        return false;
    }

    return false;
}

bool EventRegionContext::sharesRectWithContainerAncestor(const RenderObject& renderer, const IntRect& bounds, const NodeIdentifier& nodeIdentifier) const
{
    if (!renderer.hasVisibleBoxDecorations())
        return false;

    for (auto& ancestor : ancestorsOfType<RenderElement>(renderer)) {
        if (!ancestor.element())
            continue;

        auto ancestorElementIdentifier = ancestor.element()->nodeIdentifier();
        auto discoveredIterator = m_discoveredRegionsByElement.find(ancestorElementIdentifier);
        if (discoveredIterator == m_discoveredRegionsByElement.end()) {
            if (ancestor.hasVisibleBoxDecorations())
                return false;
            continue;
        }

        auto& discoveredRegions = discoveredIterator->value;
        return nodeIdentifier != ancestorElementIdentifier
            && m_containerRemovalCandidates.contains(ancestorElementIdentifier)
            && discoveredRegions.size() == 1
            && enclosingIntRect(discoveredRegions.first().rectInLayerCoordinates) == bounds;
    }

    return false;
}

void EventRegionContext::resolveGuardContainers(float minimumCornerRadius)
{
    m_interactionRegions.removeAllMatching([&](auto& region) {
        if (region.type != InteractionRegion::Type::Guard)
            return false;

        if (m_discoveredRegionsByElement.contains(region.nodeIdentifier))
            return false;

        if (m_consolidatedElements.contains(region.nodeIdentifier))
            return true;

        // The guarded child's region is in its own composited layer, which this context can't see.
        if (m_guardContainersWithCompositedContent.contains(region.nodeIdentifier))
            return false;

        auto rectForTracking = enclosingIntRect(region.rectInLayerCoordinates);
        auto result = m_interactionRectsAndContentHints.add(rectForTracking, region.contentHint);
        if (result.isNewEntry) {
            region.type = InteractionRegion::Type::Interaction;
            region.cornerRadius = minimumCornerRadius;
            m_discoveredRegionsByElement.add(region.nodeIdentifier, Vector<InteractionRegion>({ region }));
        }
        return false;
    });
}

void EventRegionContext::shrinkWrapInteractionRegions()
{
    for (size_t i = 0; i < m_interactionRegions.size(); ++i) {
        auto& region = m_interactionRegions[i];
        if (region.type != InteractionRegion::Type::Interaction)
            continue;

        auto discoveredIterator = m_discoveredRegionsByElement.find(region.nodeIdentifier);
        if (discoveredIterator == m_discoveredRegionsByElement.end())
            continue;

        auto discoveredRegions = discoveredIterator->value;
        if (discoveredRegions.size() == 1) {
            auto rectForTracking = enclosingIntRect(region.rectInLayerCoordinates);
            region.contentHint = m_interactionRectsAndContentHints.get(rectForTracking);
            continue;
        }

        FloatRect layerBounds;
        Region coveredRegion;
        Vector<InteractionRegion> toAddAfterMerge;
        Vector<FloatRect> discoveredRects(ReserveCapacityTag { }, discoveredRegions.size());
        Vector<Path> discoveredClipPaths(ReserveCapacityTag { }, discoveredRegions.size());

        // Small gaps don't prevent the regions from filling a single rect.
        constexpr float looseCoverageMargin = 3;

        for (const auto& discoveredRegion : discoveredRegions) {
            auto previousArea = layerBounds.area();
            auto rect = discoveredRegion.rectInLayerCoordinates;
            layerBounds.unite(rect);
            auto growth = layerBounds.area() - previousArea;

            auto coveredRect = rect;
            coveredRect.inflate(looseCoverageMargin);
            coveredRegion.unite(enclosingIntRect(coveredRect));

            auto rectForTracking = enclosingIntRect(rect);
            auto hint = m_interactionRectsAndContentHints.get(rectForTracking);
            if (hint != region.contentHint)
                toAddAfterMerge.append(discoveredRegion);
            else if (growth > std::numeric_limits<float>::epsilon()) {
                // If the discovered region's shape should not be a rounded-rect
                // with uniform corner radii, its clipPath will be non-empty.
                if (auto clipPath = discoveredRegion.clipPath) {
                    AffineTransform transform;
                    transform.translate(discoveredRegion.rectInLayerCoordinates.location());

                    Path foundPath = *clipPath;
                    foundPath.transform(transform);

                    discoveredClipPaths.append(foundPath);
                } else if (discoveredRegion.useContinuousCorners) {
                    // If this region has continuous corners, we won't be able to
                    // shrink wrap it. Instead, find it's path so that it can be
                    // included in the final clip.
                    Path path;
                    path.addContinuousRoundedRect(discoveredRegion.rectInLayerCoordinates, discoveredRegion.cornerRadius);
                    discoveredClipPaths.append(path);
                } else if (discoveredRegion.cornerRadius != region.cornerRadius && discoveredRegion.maskedCorners.isEmpty()) {
                    // Shrink wrapping uses the merged region's corner radius.
                    Path path;
                    path.addRoundedRect(rect, { discoveredRegion.cornerRadius, discoveredRegion.cornerRadius });
                    discoveredClipPaths.append(path);
                } else
                    discoveredRects.append(rect);
            }
        }

        auto layerBoundsForTracking = enclosingIntRect(layerBounds);
        bool canUseSingleRect = coveredRegion.contains(layerBoundsForTracking);
        // The clip path of this region is relative to its own rect, and only describes its own shape.
        if (region.clipPath && layerBoundsForTracking != enclosingIntRect(region.rectInLayerCoordinates))
            canUseSingleRect = false;

        if (canUseSingleRect)
            region.rectInLayerCoordinates = layerBounds;
        else {
            Path shrinkWrappedRects = PathUtilities::pathWithShrinkWrappedRects(discoveredRects, region.cornerRadius);

            Path path;
            path.addPath(shrinkWrappedRects, { });
            for (Path clipPath : discoveredClipPaths)
                path.addPath(clipPath, { });

            path.translate(-toFloatSize(layerBounds.location()));

            region.clipPath = path;
            region.cornerRadius = 0;
            region.rectInLayerCoordinates = layerBounds;
        }

        auto finalRegionRectForTracking = enclosingIntRect(region.rectInLayerCoordinates);

        // Do not insert a new region if it creates a duplicated Interaction Rect, use its content hint instead.
        bool hasDuplicatedRect = toAddAfterMerge.containsIf([&](const auto& extraRegion) {
            return enclosingIntRect(extraRegion.rectInLayerCoordinates) == finalRegionRectForTracking;
        });
        if (hasDuplicatedRect)
            region.contentHint = m_interactionRectsAndContentHints.get(finalRegionRectForTracking);

        bool coversRegionsWithContentHint = canUseSingleRect && !region.clipPath;
        auto contentHint = region.contentHint;
        for (auto& extraRegion : toAddAfterMerge) {
            auto extraRectForTracking = enclosingIntRect(extraRegion.rectInLayerCoordinates);
            if (finalRegionRectForTracking == extraRectForTracking)
                continue;
            extraRegion.contentHint = m_interactionRectsAndContentHints.get(extraRectForTracking);
            if (coversRegionsWithContentHint && extraRegion.contentHint == contentHint)
                continue;
            m_interactionRegions.insert(++i, WTF::move(extraRegion));
        }
    }
}

void EventRegionContext::removeSuperfluousInteractionRegions()
{
    m_interactionRegions.removeAllMatching([&] (auto& region) {
        if (region.type != InteractionRegion::Type::Guard)
            return m_containersToRemove.contains(region.nodeIdentifier);

        auto guardRect = enclosingIntRect(region.rectInLayerCoordinates);
        auto guardIterator = m_guardRects.find(guardRect);
        if (guardIterator != m_guardRects.end() && guardIterator->value == Inflated::No)
            return false;
        for (const auto& interactionRect : m_interactionRectsAndContentHints.keys()) {
            auto intersection = interactionRect;
            intersection.intersect(guardRect);

            if (intersection.isEmpty())
                continue;

            // This is an interactive container of the guarded region.
            if (intersection.contains(guardRect))
                continue;

            // This is probably the element being guarded.
            if (intersection.contains(interactionRect) && guardRect.center() == interactionRect.center())
                continue;

            bool tooMuchOverlap = interactionRect.width() / 2 < intersection.width()
                || interactionRect.height() / 2 < intersection.height();

            if (tooMuchOverlap)
                return true;
        }

        return false;
    });
}

void EventRegionContext::removeInteractionRegionsWithDuplicatedRects()
{
    HashSet<IntRect> interactionRects;
    m_interactionRegions.removeAllMatching([&](auto& region) {
        if (region.type != InteractionRegion::Type::Interaction)
            return false;
        return !interactionRects.add(enclosingIntRect(region.rectInLayerCoordinates)).isNewEntry;
    });
}

void EventRegionContext::copyInteractionRegionsToEventRegion(float minimumCornerRadius)
{
    resolveGuardContainers(minimumCornerRadius);
    removeSuperfluousInteractionRegions();
    shrinkWrapInteractionRegions();
    // A region that shares its container's rect duplicates the container's region if the container was kept.
    if (m_hasRegionSharingRectWithContainer)
        removeInteractionRegionsWithDuplicatedRects();
    m_eventRegion.appendInteractionRegions(m_interactionRegions);
}

void EventRegionContext::reserveCapacityForInteractionRegions(size_t previousSize)
{
    m_interactionRegions.reserveCapacity(previousSize);
}

#endif

EventRegion::EventRegion() = default;

EventRegion::EventRegion(Region&& region
#if ENABLE(TOUCH_ACTION_REGIONS)
    , Vector<WebCore::Region> touchActionRegions
#endif
#if ENABLE(WHEEL_EVENT_REGIONS)
    , WebCore::Region wheelEventListenerRegion
    , WebCore::Region nonPassiveWheelEventListenerRegion
#endif
#if ENABLE(TOUCH_EVENT_REGIONS)
    , EventTrackingRegions touchEventListenerRegion
#endif
#if ENABLE(EDITABLE_REGION)
    , std::optional<WebCore::Region> editableRegion
#endif
#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
    , Vector<WebCore::InteractionRegion> interactionRegions
#endif
    )
    : m_region(WTF::move(region))
#if ENABLE(TOUCH_ACTION_REGIONS)
    , m_touchActionRegions(WTF::move(touchActionRegions))
#endif
#if ENABLE(WHEEL_EVENT_REGIONS)
    , m_wheelEventListenerRegion(WTF::move(wheelEventListenerRegion))
    , m_nonPassiveWheelEventListenerRegion(WTF::move(nonPassiveWheelEventListenerRegion))
#endif
#if ENABLE(TOUCH_EVENT_REGIONS)
    , m_touchEventListenerRegion(WTF::move(touchEventListenerRegion))
#endif
#if ENABLE(EDITABLE_REGION)
    , m_editableRegion(WTF::move(editableRegion))
#endif
#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
    , m_interactionRegions(WTF::move(interactionRegions))
#endif
{
}

#if ENABLE(WHEEL_EVENT_REGIONS)
static bool needsSynchronousWheelEvents(const RenderObject& renderer)
{
    // A listbox scrolls on the main thread, so wheel events over it need to be handled synchronously, like those over a non-passive wheel event listener.
    if (renderer.isRenderListBox())
        return true;

    // So does a plugin that handles wheel events itself, like a PDF in a mode that changes pages, even though it has no listener.
    if (CheckedPtr widget = dynamicDowncast<RenderWidget>(renderer)) {
        if (RefPtr plugin = dynamicDowncast<PluginViewBase>(widget->widget()))
            return plugin->wantsWheelEvents();
    }
    return false;
}
#endif

// Keep uniteWouldNotChangeRegions() in sync with this function.
void EventRegion::unite(const Region& region, const RenderObject& renderer, const Style::ComputedStyle& style, bool overrideUserModifyIsEditable)
{
    if (renderer.usedPointerEvents() == PointerEvents::None)
        return;

    m_region.unite(region);

#if ENABLE(TOUCH_ACTION_REGIONS)
    if (auto touchAction = style.usedTouchAction(); !touchAction.isAuto())
        uniteTouchActions(region, Style::toPlatform(touchAction));
    else if (!m_touchActionRegions.isEmpty())
        subtractAutoFromTouchActions(region);
#endif

    auto eventListenerRegionTypes = style.eventListenerRegionTypes();
#if ENABLE(WHEEL_EVENT_REGIONS)
    if (needsSynchronousWheelEvents(renderer))
        eventListenerRegionTypes.add(EventListenerRegionType::NonPassiveWheel);
#endif
    uniteEventListeners(region, eventListenerRegionTypes);

#if ENABLE(EDITABLE_REGION)
    if (m_editableRegion && (overrideUserModifyIsEditable || style.usedUserModify() != UserModify::ReadOnly)) {
        m_editableRegion->unite(region);
        LOG_WITH_STREAM(EventRegions, stream << " uniting editable region");
    }
#else
    UNUSED_PARAM(overrideUserModifyIsEditable);
#endif

#if !ENABLE(TOUCH_ACTION_REGIONS) && !ENABLE(WHEEL_EVENT_REGIONS) && !ENABLE(EDITABLE_REGION)
    UNUSED_PARAM(style);
#endif
}

void EventRegion::translate(const IntSize& offset)
{
    m_region.translate(offset);

#if ENABLE(TOUCH_ACTION_REGIONS)
    for (auto& touchActionRegion : m_touchActionRegions)
        touchActionRegion.translate(offset);
#endif

#if ENABLE(WHEEL_EVENT_REGIONS)
    m_wheelEventListenerRegion.translate(offset);
    m_nonPassiveWheelEventListenerRegion.translate(offset);
#endif

#if ENABLE(TOUCH_EVENT_REGIONS)
    m_touchEventListenerRegion.translate(offset);
#endif

#if ENABLE(EDITABLE_REGION)
    if (m_editableRegion)
        m_editableRegion->translate(offset);
#endif

#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
    for (auto& region : m_interactionRegions)
        region.rectInLayerCoordinates.move(offset);
#endif
}

#if ENABLE(TOUCH_ACTION_REGIONS)
static inline unsigned toIndex(TouchAction touchAction)
{
    switch (touchAction) {
    case TouchAction::None:
        return 0;
    case TouchAction::Manipulation:
        return 1;
    case TouchAction::PanX:
        return 2;
    case TouchAction::PanY:
        return 3;
    case TouchAction::PinchZoom:
        return 4;
    case TouchAction::Auto:
        break;
    }
    ASSERT_NOT_REACHED();
    return 0;
}

static inline TouchAction toTouchAction(unsigned index)
{
    switch (index) {
    case 0:
        return TouchAction::None;
    case 1:
        return TouchAction::Manipulation;
    case 2:
        return TouchAction::PanX;
    case 3:
        return TouchAction::PanY;
    case 4:
        return TouchAction::PinchZoom;
    default:
        break;
    }
    ASSERT_NOT_REACHED();
    return TouchAction::Auto;
}

void EventRegion::uniteTouchActions(const Region& touchRegion, OptionSet<TouchAction> touchActions)
{
    for (auto touchAction : touchActions) {
        if (touchAction == TouchAction::Auto)
            break;
        auto index = toIndex(touchAction);
        if (m_touchActionRegions.size() < index + 1)
            m_touchActionRegions.grow(index + 1);
    }

    for (unsigned i = 0; i < m_touchActionRegions.size(); ++i) {
        auto regionTouchAction = toTouchAction(i);
        if (touchActions.contains(regionTouchAction)) {
            m_touchActionRegions[i].unite(touchRegion);
            LOG_WITH_STREAM(EventRegions, stream << " uniting for TouchAction " << regionTouchAction);
        } else {
            m_touchActionRegions[i].subtract(touchRegion);
            LOG_WITH_STREAM(EventRegions, stream << " subtracting for TouchAction " << regionTouchAction);
        }
    }
}

void EventRegion::subtractAutoFromTouchActions(const Region& region)
{
    for (auto& regionEntry : borrow(m_touchActionRegions))
        regionEntry.subtract(region);
}

const Region* EventRegion::regionForTouchAction(TouchAction action) const
{
    unsigned actionIndex = toIndex(action);
    if (actionIndex >= m_touchActionRegions.size())
        return nullptr;

    return &m_touchActionRegions[actionIndex];
}

OptionSet<TouchAction> EventRegion::touchActionsForPoint(const IntPoint& point) const
{
    OptionSet<TouchAction> actions;

    for (unsigned i = 0; i < m_touchActionRegions.size(); ++i) {
        if (m_touchActionRegions[i].contains(point)) {
            auto action = toTouchAction(i);
            actions.add(action);
            if (action == TouchAction::None || action == TouchAction::Manipulation)
                break;
        }
    }

    if (actions.isEmpty())
        return { TouchAction::Auto };

    return actions;
}
#endif

#if ENABLE(TOUCH_EVENT_REGIONS)
OptionSet<EventListenerRegionType> touchEventTypes =
{
    EventListenerRegionType::TouchStart, EventListenerRegionType::NonPassiveTouchStart
    , EventListenerRegionType::TouchEnd, EventListenerRegionType::NonPassiveTouchEnd
    , EventListenerRegionType::TouchMove, EventListenerRegionType::NonPassiveTouchMove
    , EventListenerRegionType::TouchCancel
    , EventListenerRegionType::TouchForceChange, EventListenerRegionType::NonPassiveTouchForceChange
    , EventListenerRegionType::PointerDown, EventListenerRegionType::NonPassivePointerDown
    , EventListenerRegionType::PointerEnter, EventListenerRegionType::NonPassivePointerEnter
    , EventListenerRegionType::PointerLeave, EventListenerRegionType::NonPassivePointerLeave
    , EventListenerRegionType::PointerMove, EventListenerRegionType::NonPassivePointerMove
    , EventListenerRegionType::PointerOut, EventListenerRegionType::NonPassivePointerOut
    , EventListenerRegionType::PointerOver, EventListenerRegionType::NonPassivePointerOver
    , EventListenerRegionType::PointerUp, EventListenerRegionType::NonPassivePointerUp
    , EventListenerRegionType::MouseMove, EventListenerRegionType::NonPassiveMouseMove
    , EventListenerRegionType::MouseDown, EventListenerRegionType::NonPassiveMouseDown
    , EventListenerRegionType::MouseUp, EventListenerRegionType::NonPassiveMouseUp
    , EventListenerRegionType::GestureChange, EventListenerRegionType::NonPassiveGestureChange
    , EventListenerRegionType::GestureEnd, EventListenerRegionType::NonPassiveGestureEnd
    , EventListenerRegionType::GestureStart, EventListenerRegionType::NonPassiveGestureStart
};

OptionSet<EventListenerRegionType> touchEventNonPassiveTypes =
{
    EventListenerRegionType::NonPassiveTouchStart
    , EventListenerRegionType::NonPassiveTouchEnd
    , EventListenerRegionType::NonPassiveTouchMove
    , EventListenerRegionType::NonPassiveTouchForceChange
    , EventListenerRegionType::NonPassivePointerDown
    , EventListenerRegionType::NonPassivePointerEnter
    , EventListenerRegionType::NonPassivePointerLeave
    , EventListenerRegionType::NonPassivePointerMove
    , EventListenerRegionType::NonPassivePointerOut
    , EventListenerRegionType::NonPassivePointerOver
    , EventListenerRegionType::NonPassivePointerUp
    , EventListenerRegionType::NonPassiveMouseDown
    , EventListenerRegionType::NonPassiveMouseUp
    , EventListenerRegionType::NonPassiveMouseMove
    , EventListenerRegionType::NonPassiveGestureChange
    , EventListenerRegionType::NonPassiveGestureEnd
    , EventListenerRegionType::NonPassiveGestureStart
};

static bool isNonPassiveTouchEventType(EventListenerRegionType eventListenerRegionType)
{
    return touchEventNonPassiveTypes.contains(eventListenerRegionType);
}

static bool containsTouchEventType(OptionSet<EventListenerRegionType> eventListenerRegionTypes)
{
    return eventListenerRegionTypes.containsAny(touchEventTypes);
}

static EventTrackingRegionsEventType eventTypeForEventListenerType(EventListenerRegionType eventType)
{
    switch (eventType) {
    case EventListenerRegionType::NonPassiveTouchStart:
        return EventTrackingRegionsEventType::Touchstart;
    case EventListenerRegionType::NonPassiveTouchEnd:
        return EventTrackingRegionsEventType::Touchend;
    case EventListenerRegionType::NonPassiveTouchMove:
        return EventTrackingRegionsEventType::Touchmove;
    case EventListenerRegionType::NonPassiveTouchForceChange:
        return EventTrackingRegionsEventType::Touchforcechange;
    case EventListenerRegionType::NonPassivePointerDown:
        return EventTrackingRegionsEventType::Pointerdown;
    case EventListenerRegionType::NonPassivePointerEnter:
        return EventTrackingRegionsEventType::Pointerenter;
    case EventListenerRegionType::NonPassivePointerLeave:
        return EventTrackingRegionsEventType::Pointerleave;
    case EventListenerRegionType::NonPassivePointerMove:
        return EventTrackingRegionsEventType::Pointermove;
    case EventListenerRegionType::NonPassivePointerOut:
        return EventTrackingRegionsEventType::Pointerout;
    case EventListenerRegionType::NonPassivePointerOver:
        return EventTrackingRegionsEventType::Pointerover;
    case EventListenerRegionType::NonPassivePointerUp:
        return EventTrackingRegionsEventType::Pointerup;
    case EventListenerRegionType::NonPassiveMouseDown:
        return EventTrackingRegionsEventType::Mousedown;
    case EventListenerRegionType::NonPassiveMouseUp:
        return EventTrackingRegionsEventType::Mouseup;
    case EventListenerRegionType::NonPassiveMouseMove:
        return EventTrackingRegionsEventType::Mousemove;
    case EventListenerRegionType::NonPassiveGestureChange:
        return EventTrackingRegionsEventType::Gesturechange;
    case EventListenerRegionType::NonPassiveGestureEnd:
        return EventTrackingRegionsEventType::Gestureend;
    case EventListenerRegionType::NonPassiveGestureStart:
        return EventTrackingRegionsEventType::Gesturestart;
    default:
        break;
    }
    ASSERT_NOT_REACHED();
    return EventTrackingRegionsEventType::Touchend;
}
#endif

void EventRegion::uniteEventListeners(const Region& region, OptionSet<EventListenerRegionType> eventListenerRegionTypes)
{
#if ENABLE(WHEEL_EVENT_REGIONS)
    if (eventListenerRegionTypes.contains(EventListenerRegionType::Wheel)) {
        m_wheelEventListenerRegion.unite(region);
        LOG_WITH_STREAM(EventRegions, stream << " uniting for passive wheel event listener");
    }
    if (eventListenerRegionTypes.contains(EventListenerRegionType::NonPassiveWheel)) {
        m_nonPassiveWheelEventListenerRegion.unite(region);
        LOG_WITH_STREAM(EventRegions, stream << " uniting for active wheel event listener");
    }
#endif // ENABLE(WHEEL_EVENT_REGIONS)
#if ENABLE(TOUCH_EVENT_REGIONS)
    if (containsTouchEventType(eventListenerRegionTypes)) {
        m_touchEventListenerRegion.asynchronousDispatchRegion.unite(region);
        for (auto eventType : eventListenerRegionTypes) {
            if (!isNonPassiveTouchEventType(eventType))
                continue;
            m_touchEventListenerRegion.uniteSynchronousRegion(eventTypeForEventListenerType(eventType), region);
        }
        LOG_WITH_STREAM(EventRegions, stream << " uniting for touch event listener");
    }
#endif
#if !ENABLE(TOUCH_EVENT_REGIONS) && !ENABLE(WHEEL_EVENT_REGIONS)
    UNUSED_PARAM(region);
    UNUSED_PARAM(eventListenerRegionTypes);
#endif
}

bool EventRegion::uniteWouldNotChangeRegions(const Region& region, const RenderObject& renderer, const Style::ComputedStyle& style, bool overrideUserModifyIsEditable) const
{
    if (renderer.usedPointerEvents() == PointerEvents::None)
        return true;

#if ENABLE(TOUCH_ACTION_REGIONS)
    // unite() adds touch-action region slots even for an empty region.
    if (!style.usedTouchAction().isAuto())
        return false;
#endif

    if (region.isEmpty())
        return true;

    if (!m_region.contains(region))
        return false;

#if ENABLE(TOUCH_ACTION_REGIONS)
    for (auto& touchActionRegion : borrow(m_touchActionRegions)) {
        if (touchActionRegion.intersects(region))
            return false;
    }
#endif

#if ENABLE(WHEEL_EVENT_REGIONS) || ENABLE(TOUCH_EVENT_REGIONS)
    auto eventListenerRegionTypes = style.eventListenerRegionTypes();
#endif
#if ENABLE(WHEEL_EVENT_REGIONS)
    if (needsSynchronousWheelEvents(renderer))
        eventListenerRegionTypes.add(EventListenerRegionType::NonPassiveWheel);
    if (eventListenerRegionTypes.contains(EventListenerRegionType::Wheel) && !m_wheelEventListenerRegion.contains(region))
        return false;
    if (eventListenerRegionTypes.contains(EventListenerRegionType::NonPassiveWheel) && !m_nonPassiveWheelEventListenerRegion.contains(region))
        return false;
#endif
#if ENABLE(TOUCH_EVENT_REGIONS)
    if (containsTouchEventType(eventListenerRegionTypes)) {
        if (!m_touchEventListenerRegion.asynchronousDispatchRegion.contains(region))
            return false;
        auto& synchronousRegions = m_touchEventListenerRegion.eventSpecificSynchronousDispatchRegions;
        for (auto eventType : eventListenerRegionTypes) {
            if (!isNonPassiveTouchEventType(eventType))
                continue;
            auto it = synchronousRegions.find(eventTypeForEventListenerType(eventType));
            if (it == synchronousRegions.end() || !it->value.contains(region))
                return false;
        }
    }
#endif

#if ENABLE(EDITABLE_REGION)
    if (m_editableRegion && (overrideUserModifyIsEditable || style.usedUserModify() != UserModify::ReadOnly) && !m_editableRegion->contains(region))
        return false;
#else
    UNUSED_PARAM(overrideUserModifyIsEditable);
#endif

#if !ENABLE(TOUCH_ACTION_REGIONS) && !ENABLE(WHEEL_EVENT_REGIONS) && !ENABLE(TOUCH_EVENT_REGIONS) && !ENABLE(EDITABLE_REGION)
    UNUSED_PARAM(style);
#endif
    return true;
}

#if ENABLE(TOUCH_EVENT_REGIONS)
bool EventRegion::touchEventListenerRegionsContain(const IntRect& rect, OptionSet<EventListenerRegionType> eventListenerRegionTypes) const
{
    if (!containsTouchEventType(eventListenerRegionTypes))
        return true;

    if (!m_touchEventListenerRegion.asynchronousDispatchRegion.contains(rect))
        return false;

    auto& synchronousRegions = m_touchEventListenerRegion.eventSpecificSynchronousDispatchRegions;
    for (auto eventType : eventListenerRegionTypes) {
        if (!isNonPassiveTouchEventType(eventType))
            continue;
        auto it = synchronousRegions.find(eventTypeForEventListenerType(eventType));
        if (it == synchronousRegions.end() || !it->value.contains(rect))
            return false;
    }
    return true;
}
#endif

#if ENABLE(TOUCH_EVENT_REGIONS)
TrackingType EventRegion::eventTrackingTypeForPoint(EventTrackingRegionsEventType event, const IntPoint& point) const
{
    return m_touchEventListenerRegion.trackingTypeForPoint(event, point);
}
#endif

#if ENABLE(WHEEL_EVENT_REGIONS)
OptionSet<EventListenerRegionType> EventRegion::eventListenerRegionTypesForPoint(const IntPoint& point) const
{
    OptionSet<EventListenerRegionType> regionTypes;
    if (m_wheelEventListenerRegion.contains(point))
        regionTypes.add(EventListenerRegionType::Wheel);
    if (m_nonPassiveWheelEventListenerRegion.contains(point))
        regionTypes.add(EventListenerRegionType::NonPassiveWheel);
    return regionTypes;
}

const Region& EventRegion::eventListenerRegionForType(EventListenerRegionType type) const
{
    switch (type) {
    case EventListenerRegionType::Wheel:
        return m_wheelEventListenerRegion;
    case EventListenerRegionType::NonPassiveWheel:
        return m_nonPassiveWheelEventListenerRegion;
    default:
            break;
    }
    ASSERT_NOT_REACHED();
    return m_wheelEventListenerRegion;
}
#endif

#if ENABLE(EDITABLE_REGION)

bool EventRegion::containsEditableElementsInRect(const IntRect& rect) const
{
    return m_editableRegion && m_editableRegion->intersects(rect);
}

#endif

#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)

void EventRegion::appendInteractionRegions(const Vector<InteractionRegion>& interactionRegions)
{
    m_interactionRegions.appendVector(interactionRegions);
}

void EventRegion::clearInteractionRegions()
{
    m_interactionRegions.clear();
}

#endif

void EventRegion::dump(TextStream& ts) const
{
    ts << m_region;

#if ENABLE(TOUCH_ACTION_REGIONS)
    if (!m_touchActionRegions.isEmpty()) {
        TextStream::IndentScope indentScope(ts);
        ts << indent << "(touch-action\n"_s;
        for (unsigned i = 0; i < m_touchActionRegions.size(); ++i) {
            if (m_touchActionRegions[i].isEmpty())
                continue;
            TextStream::IndentScope indentScope(ts);
            ts << indent << '(' << toTouchAction(i);
            ts << indent << m_touchActionRegions[i];
            ts << indent << ")\n"_s;
        }
        ts << indent << ")\n"_s;
    }
#endif

#if ENABLE(WHEEL_EVENT_REGIONS)
    if (!m_wheelEventListenerRegion.isEmpty()) {
        ts << indent << "(wheel event listener region"_s << m_wheelEventListenerRegion;
        if (!m_nonPassiveWheelEventListenerRegion.isEmpty()) {
            TextStream::IndentScope indentScope(ts);
            ts << indent << "(non-passive"_s << m_nonPassiveWheelEventListenerRegion;
            ts << indent << ")\n"_s;
        }
        ts << indent << ")\n"_s;
    }
#endif

#if ENABLE(TOUCH_EVENT_REGIONS)
    if (!m_touchEventListenerRegion.isEmpty())
        ts << indent << "(touch event listener region:"_s << m_touchEventListenerRegion << '\n';
#endif

#if ENABLE(EDITABLE_REGION)
    if (m_editableRegion && !m_editableRegion->isEmpty()) {
        ts << indent << "(editable region"_s << *m_editableRegion;
        ts << indent << ")\n"_s;
    }
#endif
    
#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
    if (!m_interactionRegions.isEmpty()) {
        ts.dumpProperty("interaction regions"_s, m_interactionRegions);
        ts << '\n';
    }
#endif
}

#if ENABLE(TOUCH_EVENT_REGIONS)
TextStream& operator<<(TextStream& ts, const TouchEventListenerRegion& region)
{
    if (!region.start.isEmpty())
        ts << " touchStart: "_s << region.start;
    if (!region.end.isEmpty())
        ts << " touchEnd: "_s << region.end;
    if (!region.cancel.isEmpty())
        ts << " touchCancel: "_s << region.cancel;
    if (!region.move.isEmpty())
        ts << " touchMove: "_s << region.move;
    return ts;
}
#endif

TextStream& operator<<(TextStream& ts, TouchAction touchAction)
{
    switch (touchAction) {
    case TouchAction::None:
        return ts << "none"_s;
    case TouchAction::Manipulation:
        return ts << "manipulation"_s;
    case TouchAction::PanX:
        return ts << "pan-x"_s;
    case TouchAction::PanY:
        return ts << "pan-y"_s;
    case TouchAction::PinchZoom:
        return ts << "pinch-zoom"_s;
    case TouchAction::Auto:
        return ts << "auto"_s;
    }
    ASSERT_NOT_REACHED();
    return ts;
}

TextStream& operator<<(TextStream& ts, const EventRegion& eventRegion)
{
    eventRegion.dump(ts);
    return ts;
}

}
