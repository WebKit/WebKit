/*
 * Copyright (C) 2023 Igalia S.L. All rights reserved.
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
#include "ContentVisibilityDocumentState.h"

#include "ContainerNodeInlines.h"
#include "ContentVisibilityAutoStateChangeEvent.h"
#include "DocumentTimeline.h"
#include "ElementInlinesLight.h"
#include "EventNames.h"
#include "FrameDestructionObserverInlines.h"
#include "FrameSelection.h"
#include "GCRootedContainers.h"
#include "IntersectionObserverCallback.h"
#include "IntersectionObserverEntry.h"
#include "Logging.h"
#include "NodeDocument.h"
#include "NodeRenderStyle.h"
#include "RenderDescendantIterator.h"
#include "RenderElement.h"
#include "RenderObjectInlines.h"
#include "Settings.h"
#include "SimpleRange.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleOriginatedAnimation.h"
#include "VisibleSelection.h"
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/TextStream.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(ContentVisibilityDocumentState);

class ContentVisibilityIntersectionObserverCallback final : public IntersectionObserverCallback {
public:
    static Ref<ContentVisibilityIntersectionObserverCallback> create(Document& document)
    {
        return adoptRef(*new ContentVisibilityIntersectionObserverCallback(document));
    }

private:
    ContentVisibilityIntersectionObserverCallback(Document& document)
        : IntersectionObserverCallback(&document)
    {
    }

    bool hasCallback() const final { return true; }

    CallbackResult<void> invoke(IntersectionObserver&, const Vector<GCPersistent<IntersectionObserverEntry>>& entries, IntersectionObserver&) final
    {
        ASSERT(!entries.isEmpty());

        for (auto& entry : entries) {
            auto& element = entry->target();
            element.document().contentVisibilityDocumentState()->updateViewportProximity(element, entry->isIntersecting() ? ViewportProximity::Near : ViewportProximity::Far);
        }
        return { };
    }

    CallbackResult<void> invokeRethrowingException(IntersectionObserver& thisObserver, const Vector<GCPersistent<IntersectionObserverEntry>>& entries, IntersectionObserver& observer) final
    {
        return invoke(thisObserver, entries, observer);
    }
};

void ContentVisibilityDocumentState::observe(Element& element)
{
    auto& document = element.document();
    auto state = document.contentVisibilityDocumentState();
    state->m_elementsWithRetainedRelevancy.remove(element);
    if (RefPtr intersectionObserver = state->intersectionObserver(document))
        intersectionObserver->observe(element);
}

void ContentVisibilityDocumentState::unobserve(Element& element)
{
    auto& document = element.document();
    auto state = document.contentVisibilityDocumentState();
    if (RefPtr intersectionObserver = state->m_observer) {
        intersectionObserver->unobserve(element);
        state->removeViewportProximity(element);
    }
    element.setContentRelevancy({ });
}

void ContentVisibilityDocumentState::rendererWillBeDestroyed(Element& element)
{
    auto& document = element.document();
    if (!document.inRenderTreeUpdate() || !element.isConnected()) {
        unobserve(element);
        return;
    }

    // A render tree update that destroys the renderer of a connected element usually creates a new one for it right away, for example
    // when the renderers of a subtree are rebuilt. The style of the new renderer was resolved against the element's current relevancy,
    // so resetting the relevancy here would make the skipped state in that style disagree with the element's, and layout would skip
    // content that style considers relevant. Keep the relevancy until the update is done; finishRenderTreeUpdate() resets it for
    // elements that did not get a new content-visibility:auto renderer.
    auto state = document.contentVisibilityDocumentState();
    if (RefPtr intersectionObserver = state->m_observer)
        intersectionObserver->unobserve(element);
    state->m_elementsWithRetainedRelevancy.add(element);
}

void ContentVisibilityDocumentState::finishRenderTreeUpdate()
{
    if (m_elementsWithRetainedRelevancy.computeIsEmpty())
        return;

    GCRootedVector<Element*> elements;
    for (auto& weakElement : m_elementsWithRetainedRelevancy) {
        if (auto* element = weakElement.get())
            elements.append(element);
    }
    m_elementsWithRetainedRelevancy.clear();

    for (auto* element : elements) {
        removeViewportProximity(*element);
        element->setContentRelevancy({ });
    }
}

IntersectionObserver* ContentVisibilityDocumentState::intersectionObserver(Document& document)
{
    if (!m_observer) {
        auto callback = ContentVisibilityIntersectionObserverCallback::create(document);
        IntersectionObserver::Init options { document, { }, { }, { } };
        auto includeObscuredInsets = document.settings().contentInsetBackgroundFillEnabled() ? IncludeObscuredInsets::Yes : IncludeObscuredInsets::No;
        auto observer = IntersectionObserver::create(document, WTF::move(callback), WTF::move(options), includeObscuredInsets);
        if (observer.hasException())
            return nullptr;
        lazyInitialize(m_observer, observer.releaseReturnValue());
    }
    return m_observer.get();
}

// When a skipped content root is laid out, the layout bits of its whole subtree are cleared without the descendants being laid out.
// Those descendants get laid out when the root becomes relevant because the change in used content-visibility makes style
// resolution give every descendant a layout-affecting style change. That does not happen when the renderer was replaced in the
// meantime: the new renderer already got the style for the relevant state, so the style does not change again when the
// element's relevancy catches up. Dirty the stale content explicitly.
static void markSkippedContentForRelayout(Element& target)
{
    CheckedPtr renderer = target.renderer();
    if (!renderer)
        return;

    renderer->setNeedsLayout();
    for (CheckedRef descendant : descendantsOfType<RenderObject>(*renderer)) {
        auto wasSkippedDuringLastLayout = descendant->wasSkippedDuringLastLayoutDueToContentVisibility();
        // Never had layout, or was skipped during the last one.
        if (!wasSkippedDuringLastLayout || *wasSkippedDuringLastLayout)
            descendant->setNeedsLayout(MarkingBehavior::OnlyThis);
    }
}

bool ContentVisibilityDocumentState::checkRelevancyOfContentVisibilityElement(Element& target, OptionSet<ContentRelevancy> relevancyToCheck) const
{
    auto oldRelevancy = target.contentRelevancy();
    OptionSet<ContentRelevancy> newRelevancy;
    if (oldRelevancy)
        newRelevancy = *oldRelevancy;

    auto setRelevancyValue = [&](ContentRelevancy reason, bool value) {
        if (value)
            newRelevancy.add(reason);
        else
            newRelevancy.remove(reason);
    };

    if (relevancyToCheck.contains(ContentRelevancy::OnScreen)) {
        auto viewportProximityIterator = m_elementViewportProximities.find(target);
        auto viewportProximity = ViewportProximity::Far;
        if (viewportProximityIterator != m_elementViewportProximities.end())
            viewportProximity = viewportProximityIterator->value;
        setRelevancyValue(ContentRelevancy::OnScreen, viewportProximity == ViewportProximity::Near);
    }

    if (relevancyToCheck.contains(ContentRelevancy::Focused))
        setRelevancyValue(ContentRelevancy::Focused, target.hasFocusWithin());

    auto targetContainsSelection = [](Element& target) {
        auto selectionRange = target.document().selection().selection().range();
        return selectionRange && intersects<ComposedTree>(*selectionRange, target);
    };

    if (relevancyToCheck.contains(ContentRelevancy::Selected))
        setRelevancyValue(ContentRelevancy::Selected, targetContainsSelection(target));

    auto hasTopLayerinSubtree = [](const Element& target) {
        for (auto& element : target.document().topLayerElements()) {
            if (element->isDescendantOf(target))
                return true;
        }
        return false;
    };
    if (relevancyToCheck.contains(ContentRelevancy::IsInTopLayer))
        setRelevancyValue(ContentRelevancy::IsInTopLayer, hasTopLayerinSubtree(target));

    if (oldRelevancy && oldRelevancy == newRelevancy)
        return false;

    LOG_WITH_STREAM(ContentVisibility, stream << "ContentVisibilityDocumentState::checkRelevancyOfContentVisibilityElement - relevancy of " << target << " changed from " << oldRelevancy << " to " << newRelevancy);

    auto wasSkippedContent = target.isRelevantToUser() ? IsSkippedContent::No : IsSkippedContent::Yes;
    target.setContentRelevancy(newRelevancy);
    auto isSkippedContent = target.isRelevantToUser() ? IsSkippedContent::No : IsSkippedContent::Yes;
    if (wasSkippedContent == IsSkippedContent::Yes && isSkippedContent == IsSkippedContent::No)
        markSkippedContentForRelayout(target);
    target.invalidateStyle();
    updateAnimations(target, wasSkippedContent, isSkippedContent);
    Node::queueTaskKeepingNodeAlive(target, TaskSource::DOMManipulation, [isSkippedContent](auto& element) {
        if (!element.isConnected())
            return;

        ContentVisibilityAutoStateChangeEvent::Init init {
            { false, false, false },
            isSkippedContent == IsSkippedContent::Yes
        };
        element.dispatchEvent(ContentVisibilityAutoStateChangeEvent::create(eventNames().contentvisibilityautostatechangeEvent, WTF::move(init)));
    });
    return true;
}

DidUpdateAnyContentRelevancy ContentVisibilityDocumentState::updateRelevancyOfContentVisibilityElements(OptionSet<ContentRelevancy> relevancyToCheck) const
{
    auto didUpdateAnyContentRelevancy = DidUpdateAnyContentRelevancy::No;
    for (auto& target : m_observer->observationTargets()) {
        if (checkRelevancyOfContentVisibilityElement(*target, relevancyToCheck))
            didUpdateAnyContentRelevancy = DidUpdateAnyContentRelevancy::Yes;
    }
    return didUpdateAnyContentRelevancy;
}

HadInitialVisibleContentVisibilityDetermination ContentVisibilityDocumentState::determineInitialVisibleContentVisibility() const
{
    if (!m_observer)
        return HadInitialVisibleContentVisibilityDetermination::No;
    GCRootedVector<Element*> elementsToCheck;
    for (auto& target : m_observer->observationTargets()) {
        bool checkForInitialDetermination = !m_elementViewportProximities.contains(target.get()) && !target->isRelevantToUser();
        if (checkForInitialDetermination)
            elementsToCheck.append(target.get());
    }
    auto hadInitialVisibleContentVisibilityDetermination = HadInitialVisibleContentVisibilityDetermination::No;
    if (!elementsToCheck.isEmpty()) {
        auto& document = elementsToCheck.first()->document();
        if (m_observer->updateObservations(*protect(document.frame())) == IntersectionObserver::NeedNotify::Yes)
            m_observer->notify();

        for (auto* element : elementsToCheck) {
            checkRelevancyOfContentVisibilityElement(*element, { ContentRelevancy::OnScreen });
            if (element->isRelevantToUser())
                hadInitialVisibleContentVisibilityDetermination = HadInitialVisibleContentVisibilityDetermination::Yes;
        }
    }
    return hadInitialVisibleContentVisibilityDetermination;
}

// Make sure any skipped content we want to scroll to is in the viewport, so it can be actually
// scrolled to (i.e. the skipped content early exit in LocalFrameView::scrollRectToVisible does
// not apply anymore).
void ContentVisibilityDocumentState::updateContentRelevancyForScrollIfNeeded(const Element& scrollAnchor)
{
    if (!m_observer)
        return;
    auto findSkippedContentRoot = [](const Element& element) -> const Element* {
        const Element* found = nullptr;
        if (CheckedPtr renderer = element.renderer(); renderer && renderer->isSkippedContent()) {
            for (const Element* candidate = &element; candidate; candidate = candidate->parentElementInComposedTree()) {
                if (candidate->renderer() && candidate->renderStyle()->contentVisibility() == ContentVisibility::Auto)
                    found = candidate;
            }
        }
        return found;
    };

    if (auto* scrollAnchorRoot = findSkippedContentRoot(scrollAnchor)) {
        updateViewportProximity(*scrollAnchorRoot, ViewportProximity::Near);
        // Proximity was forced Near out-of-band, so re-sync the observer to re-evaluate after the scroll.
        if (auto* observer = m_observer.get())
            observer->resetPreviousThresholdIndexForTarget(*scrollAnchorRoot);
        // Since we may not have determined initial visibility yet, force scheduling the content relevancy update.
        scrollAnchorRoot->document().scheduleContentRelevancyUpdate(ContentRelevancy::OnScreen);
        scrollAnchorRoot->document().updateRelevancyOfContentVisibilityElements();
    }
}

void ContentVisibilityDocumentState::updateViewportProximity(const Element& element, ViewportProximity viewportProximity)
{
    auto result = m_elementViewportProximities.ensure(element, [] {
        return ViewportProximity::Far;
    });
    // No need to schedule content relevancy update for first time call, since
    // that will be handled by determineInitialVisibleContentVisibility.
    if (!result.isNewEntry)
        element.document().scheduleContentRelevancyUpdate(ContentRelevancy::OnScreen);
    result.iterator->value = viewportProximity;
}

void ContentVisibilityDocumentState::removeViewportProximity(const Element& element)
{
    m_elementViewportProximities.remove(element);
}

void ContentVisibilityDocumentState::updateAnimations(const Element& element, IsSkippedContent wasSkipped, IsSkippedContent becomesSkipped)
{
    if (wasSkipped == IsSkippedContent::No || becomesSkipped == IsSkippedContent::Yes)
        return;
    for (auto& weakAnimation : WebAnimation::instances()) {
        auto* styleOriginatedAnimation = dynamicDowncast<StyleOriginatedAnimation>(weakAnimation.get());
        if (!styleOriginatedAnimation)
            continue;
        auto owningElement = styleOriginatedAnimation->owningElement();
        if (!owningElement || !owningElement->element->isShadowIncludingDescendantOf(&element))
            continue;

        if (RefPtr timeline = styleOriginatedAnimation->timeline())
            timeline->animationTimingDidChange(*styleOriginatedAnimation);
    }
}

}
