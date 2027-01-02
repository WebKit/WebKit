/*
 * Copyright (C) 2016-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2020 Google Inc. All rights reserved.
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
#include "IntersectionObserver.h"

#include "ContainerNodeInlines.h"
#include "ContextDestructionObserverInlines.h"
#include "CSSParserTokenRange.h"
#include "CSSPropertyParserConsumer+Background.h"
#include "CSSPropertyParserConsumer+LengthPercentageDefinitions.h"
#include "CSSPropertyParserConsumer+MetaConsumer.h"
#include "CSSTokenizer.h"
#include "DocumentQuirks.h"
#include "DocumentSecurityOrigin.h"
#include "DocumentView.h"
#include "Element.h"
#include "FrameDestructionObserverInlines.h"
#include "FrameView.h"
#include "InspectorInstrumentation.h"
#include "IntersectionObserverCallback.h"
#include "IntersectionObserverEntry.h"
#include "JSNodeCustom.h"
#include "LegacyRenderSVGRoot.h"
#include "LocalDOMWindow.h"
#include "Logging.h"
#include "Performance.h"
#include "RenderAncestorIterator.h"
#include "RenderBlock.h"
#include "RenderBoxInlines.h"
#include "RenderObjectInlines.h"
#include "RenderSVGRoot.h"
#include "RenderView.h"
#include "SVGRenderSupport.h"
#include "StyleKeyword+Logging.h"
#include "StylePrimitiveNumericTypes+Conversions.h"
#include "StylePrimitiveNumericTypes+Evaluation.h"
#include "StylePrimitiveNumericTypes+Logging.h"
#include "TransformState.h"
#include "VisibleRectContext.h"
#include "WebCoreOpaqueRootInlines.h"
#include <JavaScriptCore/AbstractSlotVisitorInlines.h>
#include <ranges>
#include <wtf/Borrow.h>
#include <wtf/ScopedLambda.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/Vector.h>

namespace WebCore {

static ExceptionOr<IntersectionObserverMarginBox> parseMargin(String& margin, const String& marginName)
{
    using namespace CSSPropertyParserHelpers;

    auto parserContext = CSSParserContext { HTMLStandardMode };
    auto parserState = CSS::PropertyParserState {
        .context = parserContext,
        .absoluteLengthUnitsOnly = true
    };

    CSSTokenizer tokenizer(margin);
    auto tokenRange = tokenizer.tokenRange();
    tokenRange.consumeWhitespace();

    if (tokenRange.atEnd())
        return IntersectionObserverMarginBox { IntersectionObserverMarginEdge::Dimension { 0 } };

    auto consumeEdge = [&] -> ExceptionOr<IntersectionObserverMarginEdge> {
        auto parsedValue = MetaConsumer<CSS::LengthPercentageRaw<>>::consume(tokenRange, parserState);

        if (!parsedValue)
            return Exception { ExceptionCode::SyntaxError, makeString("Failed to construct 'IntersectionObserver': "_s, marginName, " must be specified as an absolute length or a percentage."_s) };

        // Due to setting the parser state's `absoluteLengthUnitsOnly` to true, no units requiring conversion data should be present.
        ASSERT(!conversionToCanonicalUnitRequiresConversionData(parsedValue->unit));

        return Style::toStyle(*parsedValue, NoConversionDataRequiredToken { });
    };

    auto edge1 = consumeEdge();
    if (edge1.hasException())
        return edge1.releaseException();

    if (tokenRange.atEnd())
        return completeQuad<IntersectionObserverMarginBox>(edge1.releaseReturnValue());

    auto edge2 = consumeEdge();
    if (edge2.hasException())
        return edge2.releaseException();

    if (tokenRange.atEnd())
        return completeQuad<IntersectionObserverMarginBox>(edge1.releaseReturnValue(), edge2.releaseReturnValue());

    auto edge3 = consumeEdge();
    if (edge3.hasException())
        return edge3.releaseException();

    if (tokenRange.atEnd())
        return completeQuad<IntersectionObserverMarginBox>(edge1.releaseReturnValue(), edge2.releaseReturnValue(), edge3.releaseReturnValue());

    auto edge4 = consumeEdge();
    if (edge4.hasException())
        return edge4.releaseException();

    if (!tokenRange.atEnd())
        return Exception { ExceptionCode::SyntaxError, makeString("Failed to construct 'IntersectionObserver': Extra text found at the end of "_s, marginName, "."_s) };

    return IntersectionObserverMarginBox { edge1.releaseReturnValue(), edge2.releaseReturnValue(), edge3.releaseReturnValue(), edge4.releaseReturnValue() };
}

ExceptionOr<Ref<IntersectionObserver>> IntersectionObserver::create(Document& document, Ref<IntersectionObserverCallback>&& callback, IntersectionObserver::Init&& init, IncludeObscuredInsets includeObscuredInsets)
{
    RefPtr<ContainerNode> root;
    if (init.root) {
        root = WTF::switchOn(*init.root,
            [](auto elementOrDocument) -> RefPtr<ContainerNode> {
                return elementOrDocument.get();
            }
        );
    }

    auto rootMarginOrException = parseMargin(init.rootMargin, "rootMargin"_s);
    if (rootMarginOrException.hasException())
        return rootMarginOrException.releaseException();

    auto scrollMarginOrException = parseMargin(init.scrollMargin, "scrollMargin"_s);
    if (scrollMarginOrException.hasException())
        return scrollMarginOrException.releaseException();

    Vector<double> thresholds;
    WTF::switchOn(init.threshold,
        [&thresholds](double initThreshold) {
            thresholds.append(initThreshold);
        },
        [&thresholds](Vector<double>& initThresholds) {
            thresholds = WTF::move(initThresholds);
        }
    );

    if (thresholds.isEmpty())
        thresholds.append(0.f);

    for (auto threshold : thresholds) {
        if (!(threshold >= 0 && threshold <= 1))
            return Exception { ExceptionCode::RangeError, "Failed to construct 'IntersectionObserver': all thresholds must lie in the range [0.0, 1.0]."_s };
    }

    return adoptRef(*new IntersectionObserver(document, WTF::move(callback), root.get(), rootMarginOrException.releaseReturnValue(), scrollMarginOrException.releaseReturnValue(), WTF::move(thresholds), includeObscuredInsets));
}

WTF_MAKE_TZONE_ALLOCATED_IMPL(IntersectionObserver);

static bool hasNonZeroMargin(const IntersectionObserverMarginBox& marginBox)
{
    return !marginBox.top().isKnownZero()
        || !marginBox.right().isKnownZero()
        || !marginBox.bottom().isKnownZero()
        || !marginBox.left().isKnownZero();
}

IntersectionObserver::IntersectionObserver(Document& document, Ref<IntersectionObserverCallback>&& callback, ContainerNode* root, IntersectionObserverMarginBox&& parsedRootMargin, IntersectionObserverMarginBox&& parsedScrollMargin, Vector<double>&& thresholds, IncludeObscuredInsets includeObscuredInsets)
    : m_root(root)
    , m_rootMargin(WTF::move(parsedRootMargin))
    , m_scrollMargin(WTF::move(parsedScrollMargin))
    , m_thresholds(WTF::move(thresholds))
    , m_callback(WTF::move(callback))
    , m_includeObscuredInsets(includeObscuredInsets)
    , m_hasRootMargin(hasNonZeroMargin(m_rootMargin))
    , m_hasScrollMargin(hasNonZeroMargin(m_scrollMargin))
{
    if (RefPtr rootDocument = dynamicDowncast<Document>(root)) {
        auto& observerData = rootDocument->ensureIntersectionObserverData();
        observerData.observers.append(*this);
    } else if (root) {
        auto& observerData = downcast<Element>(*root).ensureIntersectionObserverData();
        observerData.observers.append(*this);
    } else if (RefPtr frame = document.frame()) {
        if (RefPtr localFrame = dynamicDowncast<LocalFrame>(frame->mainFrame())) {
            // implicitRootDocument is in same process
            m_implicitRootDocument = localFrame->document();
        } else {
            // Main frame's document is in different process, so the current document tracks it.
            m_type = Type::Remote;
            m_implicitRootDocument = document;
        }
    }

    std::ranges::sort(m_thresholds);

    LOG_WITH_STREAM(IntersectionObserver, stream << "Created IntersectionObserver " << this << " root " << root << " root margin " << m_rootMargin << " scroll margin " << m_scrollMargin << " thresholds " << m_thresholds);
}

IntersectionObserver::~IntersectionObserver()
{
    RefPtr root = m_root.get();
    if (RefPtr document = dynamicDowncast<Document>(root))
        document->intersectionObserverDataIfExists()->observers.removeFirst(this);
    else if (root)
        downcast<Element>(*root).intersectionObserverDataIfExists()->observers.removeFirst(this);
    disconnect();
}

Document* IntersectionObserver::trackingDocument() const
{
    return m_root ? &m_root->document() : m_implicitRootDocument.get();
}

static String marginBoxToString(const IntersectionObserverMarginBox& marginBox)
{
    StringBuilder stringBuilder;
    for (auto side : allBoxSides) {
        auto& edge = marginBox.at(side);
        if (auto percentage = edge.tryPercentage())
            stringBuilder.append(static_cast<int>(percentage->value), "%"_s, side != BoxSide::Left ? " "_s : ""_s);
        else
            stringBuilder.append(static_cast<int>(edge.tryDimension()->resolveZoom(Style::ZoomFactor::none())), "px"_s, side != BoxSide::Left ? " "_s : ""_s);
    }
    return stringBuilder.toString();
}

String IntersectionObserver::rootMargin() const
{
    return marginBoxToString(m_rootMargin);
}

String IntersectionObserver::scrollMargin() const
{
    return marginBoxToString(m_scrollMargin);
}

bool IntersectionObserver::isObserving(const Element& element) const
{
    Locker locker { m_observationTargetsLock };
    return m_observationTargets.contains(element);
}

void IntersectionObserver::resetPreviousThresholdIndexForTarget(const Element& target)
{
    auto* data = target.intersectionObserverDataIfExists();
    if (!data)
        return;
    for (auto& registration : data->registrations) {
        if (registration.observer.get() == this)
            registration.previousThresholdIndex = std::nullopt;
    }
}

Vector<Ref<Element>> IntersectionObserver::observationTargets() const
{
    Locker locker { m_observationTargetsLock };
    return copyToVectorOf<Ref<Element>>(m_observationTargets);
}

Vector<Ref<Element>> IntersectionObserver::takeAllTargets()
{
    Locker locker { m_observationTargetsLock };
    auto targets = copyToVectorOf<Ref<Element>>(m_observationTargets);
    m_observationTargets.clear();
    m_targetsWaitingForFirstObservation.clear();
    return targets;
}

void IntersectionObserver::observe(Element& target)
{
    if (!trackingDocument() || isObserving(target))
        return;

    target.ensureIntersectionObserverData().registrations.append({ *this, std::nullopt });
    bool hadObservationTargets = hasObservationTargets();
    {
        Locker locker { m_observationTargetsLock };
        m_observationTargets.add(target);

        // Per the specification, we should dispatch at least one observation for the target. For this reason, we make sure to keep the
        // target alive until this first observation. This, in turn, will keep the IntersectionObserver's JS wrapper alive via
        // isReachableFromOpaqueRoots(), so the callback stays alive.
        m_targetsWaitingForFirstObservation.add(target);
    }

    RefPtr document = trackingDocument();
    if (!hadObservationTargets)
        document->addIntersectionObserver(*this);
    document->scheduleInitialIntersectionObservationUpdate();
}

void IntersectionObserver::unobserve(Element& target)
{
    if (!removeTargetRegistration(target))
        return;

    {
        Locker locker { m_observationTargetsLock };
        bool removed = m_observationTargets.remove(&target);
        ASSERT_UNUSED(removed, removed);
        m_targetsWaitingForFirstObservation.remove(&target);
    }

    if (!hasObservationTargets()) {
        if (RefPtr document = trackingDocument())
            document->removeIntersectionObserver(*this);
    }
}

void IntersectionObserver::disconnect()
{
    if (!hasObservationTargets()) {
        ASSERT(!hasTargetsWaitingForFirstObservation());
        return;
    }

    removeAllTargets();
    if (RefPtr document = trackingDocument())
        document->removeIntersectionObserver(*this);
}

auto IntersectionObserver::takeRecords() -> TakenRecords
{
    Locker locker { m_observationTargetsLock };
    return { WTF::move(m_queuedEntries), WTF::move(m_pendingTargets) };
}

void IntersectionObserver::targetDestroyed(Element& target)
{
    {
        Locker locker { m_observationTargetsLock };
        m_observationTargets.remove(target);
        ASSERT(!m_targetsWaitingForFirstObservation.contains(&target));
    }

    if (!hasObservationTargets()) {
        if (RefPtr document = trackingDocument())
            document->removeIntersectionObserver(*this);
    }
}

bool IntersectionObserver::removeTargetRegistration(Element& target)
{
    auto* observerData = target.intersectionObserverDataIfExists();
    if (!observerData)
        return false;

    auto& registrations = observerData->registrations;
    return registrations.removeFirstMatching([this](auto& registration) {
        return registration.observer.get() == this;
    });
}

void IntersectionObserver::removeAllTargets()
{
    for (Ref target : takeAllTargets()) {
        bool removed = removeTargetRegistration(target);
        ASSERT_UNUSED(removed, removed);
    }
}

void IntersectionObserver::rootDestroyed()
{
    ASSERT(m_root);
    disconnect();
    m_root = nullptr;
}

static void expandRootBoundsWithRootMargin(FloatRect& rootBounds, const IntersectionObserverMarginBox& rootMargin, Style::ZoomFactor zoomFactor)
{
    auto rootMarginEdges = FloatBoxExtent {
        Style::evaluate<float>(rootMargin.top(), rootBounds.height(), zoomFactor),
        Style::evaluate<float>(rootMargin.right(), rootBounds.width(), zoomFactor),
        Style::evaluate<float>(rootMargin.bottom(), rootBounds.height(), zoomFactor),
        Style::evaluate<float>(rootMargin.left(), rootBounds.width(), zoomFactor)
    };

    rootBounds.expand(rootMarginEdges);
}

struct IntersectionObserver::RootObservationContext {
    // Not set when the root is implicit, cross-origin with the target, and Site Isolation is enabled.
    CheckedPtr<RenderBox> rootRenderer;
    CheckedPtr<LegacyRenderSVGRoot> rootLegacySVGRoot;
    CheckedPtr<RenderSVGRoot> rootSVGRoot;
    CheckedPtr<RenderBlock> rootBlock;
    FloatRect layoutViewportRootBounds;
    FloatRect expandedLayoutViewportRootBounds;
    FloatRect boxRootBounds;
    FloatRect expandedBoxRootBounds;
    FloatRect cachedAbsoluteRootBoundsKey;
    std::optional<FloatRect> cachedAbsoluteRootBounds;
    FloatRect cachedClientRootBoundsKey;
    std::optional<FloatRect> cachedClientRootBounds;
    bool hasValidRoot { false };
    bool hasExpandedRootBounds { false };
};

auto IntersectionObserver::computeIntersectionState(const IntersectionObserverRegistration& registration, FrameView& hostFrameView, Element& target, ApplyRootMargin applyRootMargin, RootObservationContext& rootContext) const -> IntersectionObservationState
{
    bool isFirstObservation = !registration.previousThresholdIndex;

    CheckedPtr<RenderBox> rootRenderer = rootContext.rootRenderer;
    CheckedPtr<RenderElement> targetRenderer;
    IntersectionObservationState intersectionState;

    auto computeRootBounds = [&]() {
        if (!rootContext.hasValidRoot)
            return;

        targetRenderer = target.renderer();
        if (!targetRenderer)
            return;

        if (root()) {
            auto isRootAncestorOfTarget = [&] {
                // containingBlock() skips the SVG boundary (the SVG root is a
                // RenderReplaced), so resolve an explicit SVG root via the target's SVG tree root.
                if (rootContext.rootLegacySVGRoot)
                    return SVGRenderSupport::findTreeRootObject(*targetRenderer) == rootContext.rootLegacySVGRoot;
                if (rootContext.rootSVGRoot)
                    return selfOrAncestorOfType<RenderSVGRoot>(*targetRenderer) == rootContext.rootSVGRoot;

                // isContainingBlockAncestorFor is only available on RenderBlock.
                CheckedPtr rootBlock = rootContext.rootBlock;
                return rootBlock && rootBlock->isContainingBlockAncestorFor(*targetRenderer);
            };

            if (!isRootAncestorOfTarget())
                return;

            intersectionState.canComputeIntersection = true;
            if (root() == &target.document())
                intersectionState.rootBounds = applyRootMargin == ApplyRootMargin::Yes ? rootContext.expandedLayoutViewportRootBounds : rootContext.layoutViewportRootBounds;
            else
                intersectionState.rootBounds = applyRootMargin == ApplyRootMargin::Yes ? rootContext.expandedBoxRootBounds : rootContext.boxRootBounds;
            return;
        }

        intersectionState.canComputeIntersection = true;
        if (applyRootMargin == ApplyRootMargin::Yes) {
            // If applyRootMargin is Yes, the root and target frames are same-origin.
            // Therefore the root renderer should be available, as the root is in the
            // same process as the target (with or without Site Isolation).
            ASSERT(rootRenderer && rootContext.hasExpandedRootBounds);
            intersectionState.rootBounds = rootContext.expandedLayoutViewportRootBounds;
        } else
            intersectionState.rootBounds = rootContext.layoutViewportRootBounds;
    };

    computeRootBounds();
    if (!intersectionState.canComputeIntersection) {
        intersectionState.observationChanged = isFirstObservation || *registration.previousThresholdIndex != 0;
        return intersectionState;
    }

    auto localTargetBounds = targetRenderer->localBoundsForIntersection();

    auto& scrollMargin = scrollMarginBox();
    auto expandedByScrollMargin = [&](const LayoutRect& clipRect) {
        auto adjustedClipRect = clipRect;
        adjustedClipRect.expand(LayoutBoxExtent {
            Style::evaluate<LayoutUnit>(scrollMargin.top(), clipRect.height(), Style::ZoomFactor::none()),
            Style::evaluate<LayoutUnit>(scrollMargin.right(), clipRect.width(), Style::ZoomFactor::none()),
            Style::evaluate<LayoutUnit>(scrollMargin.bottom(), clipRect.height(), Style::ZoomFactor::none()),
            Style::evaluate<LayoutUnit>(scrollMargin.left(), clipRect.width(), Style::ZoomFactor::none())
        });
        return adjustedClipRect;
    };

    auto rootRelativeTargetRect = [&]() -> std::optional<LayoutRect> {
        if (targetRenderer->isSkippedContent())
            return std::nullopt;

        if (root()) {
            OptionSet<VisibleRectContext::Option> options {
                VisibleRectContext::Option::UseEdgeInclusiveIntersection,
                VisibleRectContext::Option::ApplyCompositedClips,
                VisibleRectContext::Option::ApplyCompositedContainerScrolls
            };
            if (!m_hasScrollMargin) {
                options.add(VisibleRectContext::Option::UseScrollportClip);
                auto result = targetRenderer->computeVisibleRectsInContainer({ localTargetBounds }, rootRenderer, { .options = options }, { });
                if (!result)
                    return std::nullopt;
                return result->clippedOverflowRect;
            }
            auto applyScrollMargin = [&](const Frame&, const LayoutRect& clipRect) -> std::optional<LayoutRect> {
                return expandedByScrollMargin(clipRect);
            };
            ClipRectAdjuster scrollMarginAdjuster { applyScrollMargin };
            auto result = targetRenderer->computeVisibleRectsInContainer(
                { localTargetBounds },
                rootRenderer,
                {
                    .options = options,
                    .scrollContainerClipRectAdjuster = &scrollMarginAdjuster,
                },
                { }
            );
            if (!result)
                return std::nullopt;
            return result->clippedOverflowRect;
        }

        if (!m_hasScrollMargin)
            return targetRenderer->computeClippedRectInMainFrameContentCoordinates(localTargetBounds, RenderObject::UseScrollportClip::Yes);

        // Scroll margin should not propagate past the first cross-origin frame in the chain leading to the main frame.
        // e.g given the chain: main <- cross-origin <- same-origin 2 <- same-origin 1 <- target
        // then scroll margin is applied to same-origin frame 1/2 but not to cross-origin and main frames.
        // Clips are visited from the target's frame outwards, so stop applying scroll margin once we see a cross-origin frame.
        Ref targetSecurityOrigin = protect(target.document())->securityOrigin();
        bool hasSeenCrossOriginFrame = false;
        auto applyScrollMargin = [&](const Frame& frame, const LayoutRect& clipRect) -> std::optional<LayoutRect> {
            if (!hasSeenCrossOriginFrame) {
                RefPtr frameSecurityOrigin = frame.frameDocumentSecurityOrigin();
                hasSeenCrossOriginFrame = !frameSecurityOrigin || !frameSecurityOrigin->isSameOriginDomain(targetSecurityOrigin);
            }
            if (hasSeenCrossOriginFrame)
                return std::nullopt;

            return expandedByScrollMargin(clipRect);
        };

        return targetRenderer->computeClippedRectInMainFrameContentCoordinates(localTargetBounds, applyScrollMargin);
    }();

    auto rootLocalIntersectionRect = intersectionState.rootBounds;
    intersectionState.isIntersecting = rootRelativeTargetRect && rootLocalIntersectionRect.edgeInclusiveIntersect(*rootRelativeTargetRect);

    if (isFirstObservation || intersectionState.isIntersecting)
        intersectionState.absoluteTargetRect = targetRenderer->localToAbsoluteQuad(FloatRect(localTargetBounds)).boundingBox();

    auto rootLocalToAbsoluteRect = [&] (FloatRect rect) {
        if (rootRenderer)
            return rootRenderer->localToAbsoluteQuad(rect).boundingBox();

        // The below codepath is specific to implicit root, where the root is the main frame.
        ASSERT(!root());

        // When page scale is > 1 (e.g by pinch-to-zoom), a scale transform of frameScaleFactor() is
        // applied on the main frame's RenderView in Style::resolveForDocument(). Therefore we have to
        // apply this transform to the local coordinate to turn it into absolute.
        // This is identical to calling localToAbsoluteQuad() on the main frame's RenderView,
        // as it'll apply the same transform. frameScaleFactor() is 1 when page scale is delegated
        // to the UI process, in which case no transform is applied.
        rect.scale(protect(hostFrameView.frame())->frameScaleFactor());

        return rect;
    };

    if (intersectionState.isIntersecting) {
        auto rootAbsoluteIntersectionRect = rootLocalToAbsoluteRect(rootLocalIntersectionRect);

        if (root() && &targetRenderer->frame() == &rootRenderer->frame())
            intersectionState.absoluteIntersectionRect = rootAbsoluteIntersectionRect;
        else {
            auto rootViewIntersectionRect = hostFrameView.contentsToView(rootAbsoluteIntersectionRect);
            intersectionState.absoluteIntersectionRect = protect(targetRenderer->view().frameView())->rootViewToContentsAcrossIsolatedFrames(rootViewIntersectionRect);
        }

        intersectionState.isIntersecting = intersectionState.absoluteIntersectionRect->edgeInclusiveIntersect(*intersectionState.absoluteTargetRect);
    }

    if (intersectionState.isIntersecting) {
        float absTargetArea = intersectionState.absoluteTargetRect->area();
        if (absTargetArea)
            intersectionState.intersectionRatio = intersectionState.absoluteIntersectionRect->area() / absTargetArea;
        else
            intersectionState.intersectionRatio = 1;

        size_t thresholdIndex = 0;
        for (auto threshold : thresholds()) {
            if (!(threshold <= intersectionState.intersectionRatio || WTF::areEssentiallyEqual<float>(threshold, intersectionState.intersectionRatio)))
                break;
            ++thresholdIndex;
        }

        intersectionState.thresholdIndex = thresholdIndex;
    }

    intersectionState.observationChanged = isFirstObservation || intersectionState.thresholdIndex != registration.previousThresholdIndex;
    if (intersectionState.observationChanged) {
        if (rootContext.cachedAbsoluteRootBounds && rootContext.cachedAbsoluteRootBoundsKey == intersectionState.rootBounds)
            intersectionState.absoluteRootBounds = *rootContext.cachedAbsoluteRootBounds;
        else {
            intersectionState.absoluteRootBounds = rootLocalToAbsoluteRect(intersectionState.rootBounds);
            rootContext.cachedAbsoluteRootBoundsKey = intersectionState.rootBounds;
            rootContext.cachedAbsoluteRootBounds = intersectionState.absoluteRootBounds;
        }

        if (!intersectionState.absoluteTargetRect)
            intersectionState.absoluteTargetRect = targetRenderer->localToAbsoluteQuad(FloatRect(localTargetBounds)).boundingBox();
    }

    return intersectionState;
}

auto IntersectionObserver::updateObservations(const Frame& hostFrame) -> NeedNotify
{
    RefPtr hostFrameView = hostFrame.virtualView();
    if (!hostFrameView)
        return NeedNotify::No;

    auto timestamp = nowTimestamp();
    if (!timestamp)
        return NeedNotify::No;

    const auto targets = observationTargets();
    if (targets.isEmpty())
        return NeedNotify::No;

    auto needNotify = NeedNotify::No;

    auto layoutViewportRectForIntersection = [&] {
        if (m_includeObscuredInsets == IncludeObscuredInsets::Yes) {
            // IncludeObscuredInsets::Yes is only used by ContentVisibilityDocumentState, which
            // tracks the visibility of an element wrt. its document.
            // Therefore the intersection observer is guaranteed to be a local and explicit root
            // observer, so frameView must be local too.
            return downcast<LocalFrameView>(*hostFrameView).layoutViewportRectIncludingObscuredInsets();
        }

        return hostFrameView->layoutViewportRect();
    };

    auto expandBounds = [&](FloatRect bounds, Style::ZoomFactor zoomFactor) {
        if (m_hasScrollMargin)
            expandRootBoundsWithRootMargin(bounds, m_scrollMargin, zoomFactor);
        if (m_hasRootMargin)
            expandRootBoundsWithRootMargin(bounds, m_rootMargin, zoomFactor);
        return bounds;
    };

    RootObservationContext rootContext;
    if (RefPtr rootNode = root()) {
        // Use RenderBox here rather than RenderBlock so explicit SVG roots
        // (LegacyRenderSVGRoot and RenderSVGRoot are RenderReplaced) are accepted.
        if (CheckedPtr rootRenderer = dynamicDowncast<RenderBox>(rootNode->renderer())) {
            rootContext.rootRenderer = rootRenderer;
            rootContext.hasValidRoot = true;
            rootContext.rootLegacySVGRoot = dynamicDowncast<LegacyRenderSVGRoot>(rootRenderer);
            if (!rootContext.rootLegacySVGRoot) {
                rootContext.rootSVGRoot = dynamicDowncast<RenderSVGRoot>(rootRenderer);
                if (!rootContext.rootSVGRoot)
                    rootContext.rootBlock = dynamicDowncast<RenderBlock>(rootRenderer);
            }

            auto rootUsedZoom = Style::ZoomFactor { rootRenderer->style().usedZoom() };
            if (is<Document>(*rootNode)) {
                rootContext.layoutViewportRootBounds = layoutViewportRectForIntersection();
                rootContext.expandedLayoutViewportRootBounds = expandBounds(rootContext.layoutViewportRootBounds, rootUsedZoom);
            }
            if (rootRenderer->hasNonVisibleOverflow())
                rootContext.boxRootBounds = rootRenderer->paddingBoxRect();
            else
                rootContext.boxRootBounds = { FloatPoint(), rootRenderer->borderBoxSize() };
            rootContext.expandedBoxRootBounds = expandBounds(rootContext.boxRootBounds, rootUsedZoom);
            rootContext.hasExpandedRootBounds = true;
        }
    } else {
        if (RefPtr hostLocalFrameView = dynamicDowncast<LocalFrameView>(*hostFrameView))
            rootContext.rootRenderer = hostLocalFrameView->renderView();
        rootContext.hasValidRoot = true;
        rootContext.layoutViewportRootBounds = layoutViewportRectForIntersection();
        if (rootContext.rootRenderer) {
            auto rootUsedZoom = Style::ZoomFactor { rootContext.rootRenderer->style().usedZoom() };
            rootContext.expandedLayoutViewportRootBounds = expandBounds(rootContext.layoutViewportRootBounds, rootUsedZoom);
            rootContext.hasExpandedRootBounds = true;
        }
    }

    bool shouldDeferDuringResize = false;
    if (RefPtr document = dynamicDowncast<Document>(m_callback->scriptExecutionContext())) {
        if (RefPtr page = document->page())
            shouldDeferDuringResize = document->quirks().shouldDeferIntersectionObserversDuringResize() && page->isWithinResizeDebounceWindow();
    }

    struct DocumentObservationInfo {
        bool isFullyActive { false };
        bool isSameOrigin { false };
    };
    RefPtr hostFrameSecurityOrigin = hostFrame.frameDocumentSecurityOrigin();
    RefPtr<const Document> cachedDocument;
    DocumentObservationInfo cachedDocumentInfo;
    WeakHashMap<Document, DocumentObservationInfo, WeakPtrImplWithEventTargetData> documentInfoCache;

    auto computeDocumentInfo = [&](const Document& document) -> DocumentObservationInfo {
        bool isFullyActive = root() ? true : document.isFullyActive();
        bool isSameOrigin = hostFrameSecurityOrigin ? protect(document.securityOrigin())->isSameOriginDomain(*hostFrameSecurityOrigin) : false;
        return { isFullyActive, isSameOrigin };
    };

    auto documentInfoFor = [&](const Document& document) -> DocumentObservationInfo {
        if (cachedDocument.get() == &document)
            return cachedDocumentInfo;

        if (!cachedDocument) {
            cachedDocument = &document;
            cachedDocumentInfo = computeDocumentInfo(document);
            return cachedDocumentInfo;
        }

        auto info = documentInfoCache.ensure(document, [&] {
            return computeDocumentInfo(document);
        }).iterator->value;
        ASSERT(root() || info.isFullyActive == document.isFullyActive());
        return info;
    };

    for (const auto& target : targets) {
        auto documentInfo = documentInfoFor(protect(target->document()));

        // Per HTML spec, "update the rendering" step (which includes "run the update intersection
        // observations") only occurs for fully active documents. Hence skip updating the target if
        // its document is not fully active.
        if (!root() && !documentInfo.isFullyActive)
            continue;

        auto& targetRegistrations = target->intersectionObserverDataIfExists()->registrations;
        auto index = targetRegistrations.findIf([&](auto& registration) {
            return registration.observer.get() == this;
        });
        ASSERT(index != notFound);
        Borrow borrowedRegistrations = targetRegistrations;
        auto& registration = borrowedRegistrations[index];

        bool isSameOriginObservation = documentInfo.isSameOrigin;
        auto applyRootMargin = isSameOriginObservation ? ApplyRootMargin::Yes : ApplyRootMargin::No;
        auto intersectionState = computeIntersectionState(registration, *hostFrameView, target, applyRootMargin, rootContext);

        if (intersectionState.observationChanged) {
            if (intersectionState.isIntersecting && shouldDeferDuringResize) {
                if (!registration.previousThresholdIndex) {
                    Locker locker { m_observationTargetsLock };
                    m_targetsWaitingForFirstObservation.remove(target.ptr());
                }
                registration.previousThresholdIndex = intersectionState.thresholdIndex;
                continue;
            }
            FloatRect targetBoundingClientRect;
            FloatRect clientIntersectionRect;
            FloatRect clientRootBounds;
            if (intersectionState.canComputeIntersection) {
                ASSERT(intersectionState.absoluteTargetRect);
                ASSERT(intersectionState.absoluteRootBounds);

                RefPtr targetFrameView = target->document().view();
                auto targetZoomForClient = target->document().zoomForClient(target->renderer()->style());
                targetBoundingClientRect = targetFrameView->absoluteToClientRect(*intersectionState.absoluteTargetRect, targetZoomForClient);
                if (rootContext.cachedClientRootBounds && rootContext.cachedClientRootBoundsKey == *intersectionState.absoluteRootBounds)
                    clientRootBounds = *rootContext.cachedClientRootBounds;
                else {
                    clientRootBounds = hostFrameView->absoluteToLayoutViewportRect(*intersectionState.absoluteRootBounds);
                    rootContext.cachedClientRootBoundsKey = *intersectionState.absoluteRootBounds;
                    rootContext.cachedClientRootBounds = clientRootBounds;
                }

                if (intersectionState.isIntersecting) {
                    ASSERT(intersectionState.absoluteIntersectionRect);
                    clientIntersectionRect = targetFrameView->absoluteToClientRect(*intersectionState.absoluteIntersectionRect, targetZoomForClient);
                }
            }

            std::optional<DOMRectInit> reportedRootBounds;
            if (isSameOriginObservation) {
                reportedRootBounds = DOMRectInit({
                    clientRootBounds.x(),
                    clientRootBounds.y(),
                    clientRootBounds.width(),
                    clientRootBounds.height()
                });
            }

            appendQueuedEntry(IntersectionObserverEntry::create({
                timestamp->milliseconds(),
                reportedRootBounds,
                { targetBoundingClientRect.x(), targetBoundingClientRect.y(), targetBoundingClientRect.width(), targetBoundingClientRect.height() },
                { clientIntersectionRect.x(), clientIntersectionRect.y(), clientIntersectionRect.width(), clientIntersectionRect.height() },
                intersectionState.thresholdIndex > 0,
                intersectionState.intersectionRatio,
                target,
            }));

            needNotify = NeedNotify::Yes;
            registration.previousThresholdIndex = intersectionState.thresholdIndex;
        }
    }

    return needNotify;
}

std::optional<ReducedResolutionSeconds> IntersectionObserver::nowTimestamp() const
{
    RefPtr<LocalDOMWindow> window;
    {
        RefPtr context = m_callback->scriptExecutionContext();
        if (!context)
            return std::nullopt;
        Ref document = downcast<Document>(*context);
        window = document->window();
        if (!window)
            return std::nullopt;
    }
    return window->frozenNowTimestamp();
}

void IntersectionObserver::appendQueuedEntry(Ref<IntersectionObserverEntry>&& entryMoveIn)
{
    Ref entry = WTF::move(entryMoveIn);
    {
        Locker locker { m_observationTargetsLock };
        m_pendingTargets.append(entry->target());
        if (!m_targetsWaitingForFirstObservation.isEmpty())
            m_targetsWaitingForFirstObservation.remove(&entry->target());
    }
    m_queuedEntries.append(WTF::move(entry));
}

void IntersectionObserver::notify()
{
    if (m_queuedEntries.isEmpty()) {
        ASSERT(!hasPendingTargets());
        return;
    }

    if (RefPtr context = m_callback->scriptExecutionContext()) {
        if (RefPtr document = dynamicDowncast<Document>(context.get())) {
            if (RefPtr page = document->page()) {
                if (document->quirks().shouldDeferIntersectionObserversDuringResize() && page->isWithinResizeDebounceWindow())
                    return;
            }
        }
    }

    auto takenRecords = takeRecords();

    // FIXME: The JSIntersectionObserver wrapper should be kept alive as long as the intersection observer can fire events.
    ASSERT(m_callback->hasCallback());
    if (!m_callback->hasCallback())
        return;

    RefPtr context = m_callback->scriptExecutionContext();
    if (!context)
        return;

#if !LOG_DISABLED
    if (LogIntersectionObserver.state == WTFLogChannelState::On) {
        TextStream recordsStream(TextStream::LineMode::MultipleLine);
        recordsStream << takenRecords.records;
        LOG_WITH_STREAM(IntersectionObserver, stream << "IntersectionObserver " << this << " notify - records " << recordsStream.release());
    }
#endif

    InspectorInstrumentation::willFireObserverCallback(*context, "IntersectionObserver"_s);
    m_callback->invoke(*this, WTF::move(takenRecords.records), *this);
    InspectorInstrumentation::didFireObserverCallback(*context);
}

bool IntersectionObserver::isReachableFromOpaqueRoots(JSC::AbstractSlotVisitor& visitor) const
{
    Locker locker { m_observationTargetsLock };

    // Cannot ref on the GC thread.
    for (SUPPRESS_UNCOUNTED_LOCAL auto& target : m_observationTargets) {
        if (containsWebCoreOpaqueRoot(visitor, target))
            return true;
    }

    // Cannot borrow on the GC thread.
    for (SUPPRESS_UNBORROWED_LOCAL auto& target : m_pendingTargets) {
        SUPPRESS_UNCOUNTED_ARG SUPPRESS_UNCHECKED_ARG if (containsWebCoreOpaqueRoot(visitor, target.get()))
            return true;
    }

    // Cannot borrow on the GC thread.
    for (SUPPRESS_UNBORROWED_LOCAL auto& target : m_targetsWaitingForFirstObservation) {
        SUPPRESS_UNCOUNTED_ARG SUPPRESS_UNCHECKED_ARG if (containsWebCoreOpaqueRoot(visitor, target.get()))
            return true;
    }

    return false;
}

} // namespace WebCore
