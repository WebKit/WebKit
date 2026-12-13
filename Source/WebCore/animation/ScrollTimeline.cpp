/*
 * Copyright (C) 2023-2025 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "ScrollTimeline.h"

#include "AnimationTimelinesController.h"
#include "ContainerNodeInlines.h"
#include "Document.h"
#include "Element.h"
#include "KeyframeEffect.h"
#include "RenderElementInlines.h"
#include "RenderLayer.h"
#include "RenderLayerBacking.h"
#include "RenderLayerModelObject.h"
#include "RenderLayerScrollableArea.h"
#include "RenderObjectInlines.h"
#include "RenderView.h"
#include "StyleableInlines.h"
#include "StyleComputedStyle+InitialInlines.h"
#include "StylePrimitiveNumericTypes+Evaluation.h"
#include "StyleSingleAnimationRange.h"
#include "WebAnimation.h"

#if ENABLE(THREADED_ANIMATIONS)
#include "AcceleratedEffectStackUpdater.h"
#endif

#ifndef NDEBUG
#include "Settings.h"
#endif

namespace WebCore {

Ref<ScrollTimeline> ScrollTimeline::create(Document& document, ScrollTimelineOptions&& options)
{
    // https://drafts.csswg.org/scroll-animations-1/#dom-scrolltimeline-scrolltimeline

    // 1. Let timeline be the new ScrollTimeline object.
    auto timeline = adoptRef(*new ScrollTimeline);

    // 2. Set the source of timeline to:
    if (auto optionalSource = options.source) {
        // If the source member of options is present,
        // The source member of options.
        timeline->setSource(optionalSource->get());
    } else if (RefPtr scrollingElement = Ref { document }->scrollingElementForAPI()) {
        // Otherwise,
        // The scrollingElement of the Document associated with the Window that is the current global object.
        timeline->setSource(scrollingElement.get());
    }

    // 3. Set the axis property of timeline to the corresponding value from options.
    timeline->setAxis(options.axis);

    if (auto source = timeline->m_source.element()) {
        protect(source->document())->updateLayoutIgnorePendingStylesheets();
        timeline->cacheCurrentTime();
    }

    return timeline;
}

Ref<ScrollTimeline> ScrollTimeline::create(const Style::ScopedName& name, ScrollAxis axis)
{
    return adoptRef(*new ScrollTimeline(name, axis));
}

Ref<ScrollTimeline> ScrollTimeline::create(Scroller scroller, ScrollAxis axis)
{
    return adoptRef(*new ScrollTimeline(scroller, axis));
}

Ref<ScrollTimeline> ScrollTimeline::createInactiveStyleOriginatedTimeline(const AtomString& name)
{
    Ref timeline = adoptRef(*new ScrollTimeline({ name }, ScrollAxis::Block));
    timeline->m_isInactiveStyleOriginatedTimeline = true;
    return timeline;
}

// https://drafts.csswg.org/web-animations-2/#timelines
// For a monotonic timeline, there is no upper bound on current time, and
// timeline duration is unresolved. For a non-monotonic (e.g. scroll) timeline,
// the duration has a fixed upper bound. In this case, the timeline is a
// progress-based timeline, and its timeline duration is 100%.
ScrollTimeline::ScrollTimeline()
    : AnimationTimeline(WebAnimationTime::fromPercentage(100))
{
}

ScrollTimeline::ScrollTimeline(const Style::ScopedName& name, ScrollAxis axis)
    : ScrollTimeline()
{
    m_axis = axis;
    m_name = name;
    m_isStyleOriginated = true;
}

ScrollTimeline::ScrollTimeline(Scroller scroller, ScrollAxis axis)
    : ScrollTimeline()
{
    m_axis = axis;
    m_scroller = scroller;
    m_isStyleOriginated = true;
}

RefPtr<Element> ScrollTimeline::bindingsSource() const
{
    return source();
}

RefPtr<Element> ScrollTimeline::source() const
{
    auto source = m_source.styleable();
    if (!source)
        return nullptr;

    switch (m_scroller) {
    case Scroller::Nearest: {
        if (CheckedPtr subjectRenderer = source->renderer()) {
            auto nearest = nearestScrollContainer(*subjectRenderer);
            if (CheckedPtr nearestScrollableContainer = nearest ? nearest->renderer : nullptr) {
                if (RefPtr nearestSource = nearestScrollableContainer->element()) {
                    Ref document = nearestSource->document();
                    RefPtr documentElement = document->documentElement();
                    if (nearestSource != documentElement)
                        return nearestSource;
                    // RenderObject::enclosingScrollableContainer() will return the document element even in
                    // quirks mode, but the scrolling element in that case is the <body> element, so we must
                    // make sure to return Document::scrollingElement() in case the document element is
                    // returned by enclosingScrollableContainer() but it was not explicitly set as the source.
                    return source->element.ptr() == documentElement ? nearestSource : document->scrollingElement();
                }
            }
        }
        return nullptr;
    }
    case Scroller::Root:
        return protect(source->element->document())->scrollingElement();
    case Scroller::Self:
        return source->element.ptr();
    }

    ASSERT_NOT_REACHED();
    return nullptr;
}

const RenderElement* ScrollTimeline::sourceRenderer() const
{
    if (m_scroller == Scroller::Self) {
        if (auto styleable = m_source.styleable())
            return styleable->renderer();
        return nullptr;
    }
    if (RefPtr source = this->source())
        return source->renderer();
    return nullptr;
}

void ScrollTimeline::setSource(Element* source)
{
    if (source)
        setSource(Styleable::fromElement(*source));
    else {
        removeTimelineFromDocument(protect(m_source.element().get()));
        m_source = WeakStyleable();
    }
}

void ScrollTimeline::setSource(const Styleable& styleable)
{
    if (m_source == styleable)
        return;

    auto previousSource = m_source.element();
    m_source = styleable;

    if (previousSource && &previousSource->document() == &styleable.element->document())
        return;

    removeTimelineFromDocument(protect(previousSource.get()));

    protect(protect(styleable.element->document())->ensureTimelinesController())->addTimeline(*this);
}

void ScrollTimeline::removeTimelineFromDocument(Element* element)
{
    if (element) {
        if (CheckedPtr timelinesController = element->document().timelinesController())
            timelinesController->removeTimeline(*this);
    }
}

AnimationTimelinesController* ScrollTimeline::controller() const
{
    if (auto stylable = m_source.styleable())
        return &protect(stylable->element->document())->ensureTimelinesController();
    return nullptr;
}

auto ScrollTimeline::sourceFromNearestScrollContainer() const -> std::optional<NearestScrollContainer>
{
    if (m_scroller != Scroller::Nearest)
        return std::nullopt;
    auto source = m_source.styleable();
    if (!source)
        return std::nullopt;
    CheckedPtr renderer = source->renderer();
    if (!renderer)
        return std::nullopt;
    return nearestScrollContainer(*renderer);
}

auto ScrollTimeline::nearestScrollContainer(const RenderElement& renderer) const -> std::optional<NearestScrollContainer>
{
    // https://drafts.csswg.org/scroll-animations-1/#valdef-scroll-nearest
    // With single-axis scroll containers, the nearest scroll container is the nearest one that scrolls in the
    // timeline's axis. A logical axis resolves against the writing mode of the nearest scroll container of either axis.
    // https://github.com/w3c/csswg-drafts/issues/12289
    CheckedPtr nearestScrollContainer = renderer.enclosingScrollableContainer();
    if (!nearestScrollContainer)
        return std::nullopt;

    bool isVertical = isVerticalAxis(nearestScrollContainer->writingMode());
    // The document element stands for the viewport, which scrolls in both axes whatever its overflow: clip on the
    // viewport behaves as hidden, which still scrolls (https://drafts.csswg.org/css-overflow-3/#overflow-propagation).
    CheckedRef style = nearestScrollContainer->style();
    if (nearestScrollContainer->isDocumentElementRenderer() || isScrollableOverflow(isVertical ? style->overflowY() : style->overflowX()))
        return NearestScrollContainer { nearestScrollContainer.get(), isVertical };

    // A single-axis scroll container that doesn't scroll in the axis; keep looking further out, up to the document element.
    return NearestScrollContainer { nearestScrollContainer->enclosingScrollableContainer(isVertical ? BoxAxis::Vertical : BoxAxis::Horizontal), isVertical };
}

bool ScrollTimeline::isVerticalAxis(WritingMode writingMode) const
{
    switch (m_axis) {
    case ScrollAxis::Block:
        // https://drafts.csswg.org/scroll-animations-1/#valdef-scroll-block
        // Specifies to use the measure of progress along the block axis of the scroll container.
        // https://drafts.csswg.org/css-writing-modes-4/#block-axis
        // The axis in the block dimension, i.e. the vertical axis in horizontal writing modes and
        // the horizontal axis in vertical writing modes.
        return writingMode.isHorizontal();
    case ScrollAxis::Inline:
        // https://drafts.csswg.org/scroll-animations-1/#valdef-scroll-inline
        // Specifies to use the measure of progress along the inline axis of the scroll container.
        // https://drafts.csswg.org/css-writing-modes-4/#inline-axis
        // The axis in the inline dimension, i.e. the horizontal axis in horizontal writing modes and
        // the vertical axis in vertical writing modes.
        return writingMode.isVertical();
    case ScrollAxis::X:
        // https://drafts.csswg.org/scroll-animations-1/#valdef-scroll-x
        // Specifies to use the measure of progress along the horizontal axis of the scroll container.
        return false;
    case ScrollAxis::Y:
        // https://drafts.csswg.org/scroll-animations-1/#valdef-scroll-y
        // Specifies to use the measure of progress along the vertical axis of the scroll container.
        return true;
    }
    ASSERT_NOT_REACHED();
    return true;
}

ScrollTimeline::ResolvedScrollDirection ScrollTimeline::resolvedScrollDirection() const
{
    auto writingMode = [&] -> WritingMode {
        if (CheckedPtr renderer = sourceRenderer())
            return renderer->style().writingMode();

        return { Style::ComputedStyle::initialWritingMode(), Style::ComputedStyle::initialDirection(), Style::ComputedStyle::initialTextOrientation() };
    }();

    // Use the same physical axis that was used to pick the source.
    auto isVertical = [&] {
        if (auto nearestScrollContainer = sourceFromNearestScrollContainer())
            return nearestScrollContainer->isVertical;
        return isVerticalAxis(writingMode);
    }();
    auto isReversed = (isVertical && !writingMode.isAnyTopToBottom()) || (!isVertical && !writingMode.isAnyLeftToRight());

    return { isVertical, isReversed };
}

auto ScrollTimeline::computeCurrentTimeData() const -> CurrentTimeData
{
    CheckedPtr renderer = sourceRenderer();
    if (!renderer)
        return { };
    CheckedPtr sourceScrollableArea = scrollableAreaForSourceRenderer(renderer, protect(renderer->document()));
    if (!sourceScrollableArea)
        return { };
    auto scrollDirection = resolvedScrollDirection();
    float scrollOffset = scrollDirection.isVertical ? sourceScrollableArea->scrollOffset().y() : sourceScrollableArea->scrollOffset().x();
    float maxScrollOffset = scrollDirection.isVertical ? sourceScrollableArea->maximumScrollOffset().y() : sourceScrollableArea->maximumScrollOffset().x();
    // Chrome appears to clip the current time of a scroll timeline in the [0-100] range.
    // We match this behavior for compatibility reasons, see https://github.com/w3c/csswg-drafts/issues/11033.
    if (maxScrollOffset > 0)
        scrollOffset = std::clamp(scrollOffset, 0.f, maxScrollOffset);
    return { scrollOffset, maxScrollOffset };
}

void ScrollTimeline::cacheCurrentTime()
{
    auto previousMaxScrollOffset = m_cachedCurrentTimeData.maxScrollOffset;
    m_cachedCurrentTimeData = computeCurrentTimeData();
    if (previousMaxScrollOffset != m_cachedCurrentTimeData.maxScrollOffset)
        sourceMetricsDidChange();
}

void ScrollTimeline::sourceMetricsDidChange()
{
    for (auto& animation : m_animations)
        animation->progressBasedTimelineSourceDidChangeMetrics();
#if ENABLE(THREADED_ANIMATIONS)
    if (m_acceleratedRepresentation)
        scheduleAcceleratedRepresentationUpdate();
#endif
}

AnimationTimeline::ShouldUpdateAnimationsAndSendEvents ScrollTimeline::documentWillUpdateAnimationsAndSendEvents()
{
    cacheCurrentTime();
    auto source = m_source.styleable();
    if (source && source->element->isConnected())
        return AnimationTimeline::ShouldUpdateAnimationsAndSendEvents::Yes;
    return AnimationTimeline::ShouldUpdateAnimationsAndSendEvents::No;
}

void ScrollTimeline::updateCurrentTimeIfStale()
{
    // https://drafts.csswg.org/scroll-animations-1/#event-loop
    // We must update timelines that became stale in the process of updating the page rendering.
    // This function will be called during Page::updateRendering() after animations have been
    // updated, requestAnimationFrame callbacks have been serviced, styles have been updated
    // and resize observers have been run.
    // See https://github.com/w3c/csswg-drafts/issues/12120 about clarifying this.
    auto source = m_source.styleable();
    if (!source || m_animations.isEmpty())
        return;

    auto previousMaxScrollOffset = m_cachedCurrentTimeData.maxScrollOffset;
    cacheCurrentTime();
    if (previousMaxScrollOffset == m_cachedCurrentTimeData.maxScrollOffset)
        return;

    bool needsStyleUpdate = false;
    for (auto& animation : m_animations) {
        if (RefPtr effect = animation->keyframeEffect()) {
            effect->invalidate();
            needsStyleUpdate = true;
        }
    }

    if (needsStyleUpdate)
        protect(source->element->document())->updateStyleIfNeeded();
}

void ScrollTimeline::setScopeElement(const Element& element)
{
    m_scopeElement = WeakPtr { &element };
}

ScrollableArea* ScrollTimeline::scrollableAreaForSourceRenderer(const RenderElement* renderer, Document& document)
{
    CheckedPtr renderBox = dynamicDowncast<RenderBox>(renderer);
    if (!renderBox)
        return nullptr;

    if (RefPtr element = renderer->element(); element && element == Ref { document }->scrollingElement())
        return &renderer->view().frameView();

    return renderBox->hasLayer() ? renderBox->layer()->scrollableArea() : nullptr;
}

Style::SingleAnimationRange ScrollTimeline::defaultRange() const
{
    return Style::SingleAnimationRange::defaultForScrollTimeline();
}

ScrollTimeline::Data ScrollTimeline::computeTimelineData(UseCachedCurrentTime useCachedCurrentTime) const
{
    auto currentTimeData = useCachedCurrentTime == UseCachedCurrentTime::Yes ? m_cachedCurrentTimeData : computeCurrentTimeData();
    if (!currentTimeData.scrollOffset && !currentTimeData.maxScrollOffset)
        return { };
    return {
        currentTimeData.scrollOffset,
        0.f,
        currentTimeData.maxScrollOffset
    };
}

std::pair<WebAnimationTime, WebAnimationTime> ScrollTimeline::intervalForAttachmentRange(const ResolvableTimelineRange& resolvableTimelineRange) const
{
    auto maxScrollOffset = m_cachedCurrentTimeData.maxScrollOffset;
    if (!maxScrollOffset)
        return { WebAnimationTime::fromPercentage(0), WebAnimationTime::fromPercentage(100) };

    auto computedTime = [&](const auto& edge, auto zoom) {
        if (auto percentage = edge.offset().tryPercentage())
            return WebAnimationTime::fromPercentage(percentage->value);
        return WebAnimationTime::fromPercentage(Style::evaluate<float>(edge.offset(), maxScrollOffset, zoom) / maxScrollOffset * 100);
    };

    if (resolvableTimelineRange.isDefault()) {
        auto range = defaultRange();
        return {
            computedTime(range.start, Style::ZoomFactor::none()),
            computedTime(range.end, Style::ZoomFactor::none()),
        };
    }

    return {
        computedTime(resolvableTimelineRange.start, resolvableTimelineRange.startZoom),
        computedTime(resolvableTimelineRange.end, resolvableTimelineRange.endZoom),
    };
}

std::optional<WebAnimationTime> ScrollTimeline::currentTime(UseCachedCurrentTime useCachedCurrentTime)
{
    // https://drafts.csswg.org/scroll-animations-1/#scroll-timeline-progress
    // Progress (the current time) for a scroll progress timeline is calculated as:
    // scroll offset ÷ (scrollable overflow size − scroll container size)
    auto data = computeTimelineData(useCachedCurrentTime);
    auto range = data.rangeEnd - data.rangeStart;
    if (!range)
        return { };

    auto scrollDirection = resolvedScrollDirection();
    auto distance = scrollDirection.isReversed ? data.rangeEnd - data.scrollOffset : data.scrollOffset - data.rangeStart;
    auto progress = distance / range;
    return WebAnimationTime::fromPercentage(progress * 100);
}

void ScrollTimeline::animationTimingDidChange(WebAnimation& animation)
{
    AnimationTimeline::animationTimingDidChange(animation);

    if (!animation.pending() || animation.isEffectInvalidationSuspended())
        return;

    RefPtr sourceElement = source();
    if (!sourceElement)
        return;

    if (RefPtr page = sourceElement->document().page())
        page->scheduleRenderingUpdate(RenderingUpdateStep::Animations);
}

bool ScrollTimeline::matchesAnonymousScrollFunctionForSource(const Style::ScrollFunction& scrollFunction, const Styleable& source) const
{
    return m_isStyleOriginated && m_name.name.isEmpty() && m_scroller == scrollFunction->scroller && m_axis == scrollFunction->axis && m_source.styleable() == source;
}

#if ENABLE(THREADED_ANIMATIONS)
bool ScrollTimeline::canBeAccelerated() const
{
    CheckedPtr renderer = sourceRenderer();
    if (!renderer)
        return false;

    ASSERT(renderer->document().settings().threadedScrollDrivenAnimationsEnabled());

    auto data = computeTimelineData();
    if (!(data.rangeEnd - data.rangeStart))
        return false;

    CheckedPtr sourceScrollableArea = scrollableAreaForSourceRenderer(renderer, protect(renderer->document()));
    return sourceScrollableArea && !!sourceScrollableArea->scrollingNodeID();
}

void ScrollTimeline::scheduleAcceleratedRepresentationUpdate()
{
    if (RefPtr source = this->source()) {
        if (RefPtr page = source->document().page()) {
            if (auto* acceleratedTimelinesUpdater = page->acceleratedTimelinesUpdater())
                acceleratedTimelinesUpdater->scrollTimelineDidChange(*this);
        }
    }
}

ProgressResolutionData ScrollTimeline::computeProgressResolutionData() const
{
    CheckedPtr renderer = sourceRenderer();
    ASSERT(renderer);
    ASSERT(renderer->document().settings().threadedScrollDrivenAnimationsEnabled());
    CheckedPtr sourceScrollableArea = scrollableAreaForSourceRenderer(renderer, protect(renderer->document()));
    ASSERT(sourceScrollableArea);
    ASSERT(sourceScrollableArea->scrollingNodeID());

    ASSERT(duration());
    auto direction = resolvedScrollDirection();
    auto data = computeTimelineData();

    return {
        .source = *sourceScrollableArea->scrollingNodeID(),
        .duration = *duration(),
        .isVertical = direction.isVertical,
        .isReversed = direction.isReversed,
        .scrollOffset = data.scrollOffset,
        .rangeStart = data.rangeStart,
        .rangeEnd = data.rangeEnd
    };
}

void ScrollTimeline::updateAcceleratedRepresentation()
{
    if (m_acceleratedRepresentation)
        protect(m_acceleratedRepresentation)->setProgressResolutionData(computeProgressResolutionData());
}

Ref<AcceleratedTimeline> ScrollTimeline::createAcceleratedRepresentation() const
{
    return AcceleratedTimeline::create(m_acceleratedTimelineIdentifier, computeProgressResolutionData());
}

std::optional<ScrollingNodeID> ScrollTimeline::scrollingNodeIDForTesting() const
{
    if (!m_acceleratedRepresentation)
        return std::nullopt;
    if (CheckedPtr sourceScrollableArea = this->sourceScrollableArea())
        return sourceScrollableArea->scrollingNodeID();
    return std::nullopt;
}
#endif

ScrollableArea* ScrollTimeline::sourceScrollableArea() const
{
    if (CheckedPtr renderer = sourceRenderer())
        return scrollableAreaForSourceRenderer(renderer.get(), protect(renderer->document()));
    return nullptr;
}

TextStream& operator<<(TextStream& ts, const ScrollTimeline& timeline)
{
    return ts << timeline.name() << ' ' << timeline.axis();
}

} // namespace WebCore
