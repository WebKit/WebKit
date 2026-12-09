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
#include "GCFinalization.h"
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

IntersectionObserver::IntersectionObserver(Document& document, Ref<IntersectionObserverCallback>&& callback, ContainerNode* root, IntersectionObserverMarginBox&& parsedRootMargin, IntersectionObserverMarginBox&& parsedScrollMargin, Vector<double>&& thresholds, IncludeObscuredInsets includeObscuredInsets)
    : m_root(root)
    , m_rootMargin(WTF::move(parsedRootMargin))
    , m_scrollMargin(WTF::move(parsedScrollMargin))
    , m_thresholds(WTF::move(thresholds))
    , m_callback(WTF::move(callback))
    , m_includeObscuredInsets(includeObscuredInsets)
{
    if (GCKeepAlivePtr rootDocument = dynamicDowncast<Document>(root)) {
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
    if (GCKeepAlivePtr document = dynamicDowncast<Document>(root))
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
    m_observationTargetEntryCount = 0;
    m_targetDeathsSinceCleanup = 0;
    m_targetsWaitingForFirstObservation.clear();
    return targets;
}

Vector<Ref<Element>> IntersectionObserver::takeTargetsWaitingForFirstObservation()
{
    Locker locker { m_observationTargetsLock };
    return std::exchange(m_targetsWaitingForFirstObservation, { });
}

void IntersectionObserver::observe(Element& target)
{
    if (!trackingDocument() || isObserving(target))
        return;

    // The observer forgets a dead target from a death callback, not from the target's destructor
    // (phase3-spec §7.2).
    if (m_targetsWithDeathCallbacks.add(target).isNewEntry) {
        runAfterDeath(target, [weakThis = WeakPtr { *this }] {
            if (RefPtr observer = weakThis.get())
                observer->targetDied();
        });
    }

    auto* document = trackingDocument();
    bool holdUntilFirstObservation = canBeObserved(target);
    target.ensureIntersectionObserverData().registrations.append({ *this, std::nullopt });
    {
        Locker locker { m_observationTargetsLock };
        m_observationTargets.add(target);
        ++m_observationTargetEntryCount;

        // Per the specification, we should dispatch at least one observation for the target. For this reason, we make sure to keep the
        // target alive until this first observation. This, in turn, will keep the IntersectionObserver's JS wrapper alive via
        // isReachableFromOpaqueRoots(), so the callback stays alive.
        // GC DOM: only if the observation can happen. It runs in a document with a frame (Document::updateIntersectionObservers()),
        // and without an explicit root only for targets in a fully active document (updateObservations()). The hold is a pin, and
        // the pinned target keeps this observer's wrapper reachable: a target that is never observed (in a frameless document) would
        // keep the observer, and the observer the target and its document, forever.
        if (holdUntilFirstObservation)
            m_targetsWaitingForFirstObservation.append(target);
    }

    // Registered for as long as there are targets. Not "if this is the first target": targets that died in a GC
    // whose death callbacks have not run yet no longer count as targets, but the registration is still there.
    if (!m_registeredDocument) {
        document->addIntersectionObserver(*this);
        m_registeredDocument = *document;
    }
    document->scheduleInitialIntersectionObservationUpdate();
}

bool IntersectionObserver::canBeObserved(const Element& target) const
{
    auto* document = trackingDocument();
    return document && document->frame() && (root() || target.document().frame());
}

void IntersectionObserver::unobserve(Element& target)
{
    if (!removeTargetRegistration(target))
        return;

    {
        Locker locker { m_observationTargetsLock };
        bool removed = m_observationTargets.remove(&target);
        ASSERT_UNUSED(removed, removed);
        --m_observationTargetEntryCount;
        m_targetsWaitingForFirstObservation.removeFirstMatching([&](auto& pendingTarget) { return pendingTarget.ptr() == &target; });
    }

    if (!hasObservationTargets())
        unregisterFromDocument();
}

void IntersectionObserver::disconnect()
{
    // Targets waiting for their first observation are held, so they are alive.
    ASSERT(hasObservationTargets() || !hasTargetsWaitingForFirstObservation());

    // Also without live targets: they may have died in a GC whose death callbacks have not run yet (and may never
    // run for this observer, when it is destroyed first), and the registration must not outlive the observer.
    removeAllTargets();
    unregisterFromDocument();
}

void IntersectionObserver::unregisterFromDocument()
{
    // Also at sweep (~IntersectionObserver, rootDestroyed()): a raw pointer, no ref. Null when the document died: its list
    // dies with it (~Document drops the registrations the GC cut).
    if (auto* document = m_registeredDocument.get())
        document->removeIntersectionObserver(*this);
    m_registeredDocument = nullptr;
}

auto IntersectionObserver::takeRecords() -> TakenRecords
{
    Locker locker { m_observationTargetsLock };
    return { WTF::move(m_queuedEntries), WTF::move(m_pendingTargets) };
}

void IntersectionObserver::targetDied()
{
    // Weak pointers to a dead target are already null. The target cannot be waiting for its first
    // observation, which holds it.
    // A collection that frees n targets runs n of these callbacks: remove the null entries (O(size)) only once at
    // least half of the entries may be dead, not in every callback. When every target has died, the deaths reach
    // the entry count (a target unobserved before it died only makes the count of deaths too high).
    if (2 * ++m_targetDeathsSinceCleanup < m_observationTargetEntryCount)
        return;
    {
        Locker locker { m_observationTargetsLock };
        m_observationTargets.removeNullReferences();
        m_observationTargetEntryCount = m_observationTargets.computeSize();
    }
    m_targetDeathsSinceCleanup = 0;

    // The target may have been unobserved earlier, in which case the observer left the document's list
    // when it lost its last target, if it did.
    if (!m_observationTargetEntryCount)
        unregisterFromDocument();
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
    for (Element& target : takeAllTargets()) {
        bool removed = removeTargetRegistration(target);
        ASSERT_UNUSED(removed, removed);
    }
}

void IntersectionObserver::rootDestroyed()
{
    disconnect();
    m_root = nullptr;
}

void IntersectionObserver::rootDidMoveToNewDocument(Document& newDocument)
{
    // The registration follows the explicit root's document (trackingDocument()).
    auto* registeredDocument = m_registeredDocument.get();
    if (!registeredDocument || registeredDocument == &newDocument)
        return;
    registeredDocument->removeIntersectionObserver(*this);
    newDocument.addIntersectionObserver(*this);
    m_registeredDocument = newDocument;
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

auto IntersectionObserver::computeIntersectionState(const IntersectionObserverRegistration& registration, FrameView& hostFrameView, Element& target, ApplyRootMargin applyRootMargin) const -> IntersectionObservationState
{
    bool isFirstObservation = !registration.previousThresholdIndex;

    // This is not set if the root is implicit (meaning the root is the main frame),
    // it's cross-origin with the target, and Site Isolation is enabled. In that case,
    // the renderer is in another process and can't be accessed.
    CheckedPtr<RenderBox> rootRenderer;

    CheckedPtr<RenderElement> targetRenderer;
    IntersectionObservationState intersectionState;

    auto layoutViewportRectForIntersection = [&] {
        if (m_includeObscuredInsets == IncludeObscuredInsets::Yes) {
            // IncludeObscuredInsets::Yes is only used by ContentVisibilityDocumentState, which
            // tracks the visibility of an element wrt. its document.
            // Therefore the intersection observer is guaranteed to be a local and explicit root
            // observer, so frameView must be local too.
            return downcast<LocalFrameView>(hostFrameView).layoutViewportRectIncludingObscuredInsets();
        }

        return hostFrameView.layoutViewportRect();
    };

    auto computeRootBounds = [&]() {
        targetRenderer = target.renderer();
        if (!targetRenderer)
            return;

        if (root()) {
            if (!root()->renderer())
                return;

            // Use RenderBox here rather than RenderBlock so explicit SVG roots
            // (LegacyRenderSVGRoot and RenderSVGRoot are RenderReplaced) are accepted.
            rootRenderer = dynamicDowncast<RenderBox>(root()->renderer());
            if (!rootRenderer)
                return;

            auto isRootAncestorOfTarget = [&] {
                // containingBlock() skips the SVG boundary (the SVG root is a
                // RenderReplaced), so resolve an explicit SVG root via the target's SVG tree root.
                if (CheckedPtr legacySVGRoot = dynamicDowncast<LegacyRenderSVGRoot>(rootRenderer))
                    return SVGRenderSupport::findTreeRootObject(*targetRenderer) == legacySVGRoot;
                if (CheckedPtr svgRoot = dynamicDowncast<RenderSVGRoot>(rootRenderer))
                    return lineageOfType<RenderSVGRoot>(*targetRenderer).first() == svgRoot;

                // isContainingBlockAncestorFor is only available on RenderBlock.
                CheckedPtr rootBlock = dynamicDowncast<RenderBlock>(rootRenderer);
                return rootBlock && rootBlock->isContainingBlockAncestorFor(*targetRenderer);
            };

            if (!isRootAncestorOfTarget())
                return;

            intersectionState.canComputeIntersection = true;
            if (root() == &target.document())
                intersectionState.rootBounds = layoutViewportRectForIntersection();
            else if (rootRenderer->hasNonVisibleOverflow())
                intersectionState.rootBounds = rootRenderer->paddingBoxRect();
            else
                intersectionState.rootBounds = { FloatPoint(), rootRenderer->borderBoxSize() };

            return;
        }

        if (RefPtr hostLocalFrameView = dynamicDowncast<LocalFrameView>(hostFrameView))
            rootRenderer = hostLocalFrameView->renderView();

        intersectionState.canComputeIntersection = true;
        intersectionState.rootBounds = layoutViewportRectForIntersection();
    };

    computeRootBounds();
    if (!intersectionState.canComputeIntersection) {
        intersectionState.observationChanged = isFirstObservation || *registration.previousThresholdIndex != 0;
        return intersectionState;
    }

    if (applyRootMargin == ApplyRootMargin::Yes) {
        // If applyRootMargin is Yes, the root and target frames are same-origin.
        // Therefore the root renderer should be available, as the root is in the
        // same process as the target (with or without Site Isolation)
        ASSERT(rootRenderer);
        auto rootUsedZoom = rootRenderer ? Style::ZoomFactor { rootRenderer->style().usedZoom() } : Style::ZoomFactor::none();

        expandRootBoundsWithRootMargin(intersectionState.rootBounds, scrollMarginBox(), rootUsedZoom);
        expandRootBoundsWithRootMargin(intersectionState.rootBounds, rootMarginBox(), rootUsedZoom);
    }

    auto localTargetBounds = targetRenderer->localBoundsForIntersection();

    auto rootRelativeTargetRect = [&]() -> std::optional<LayoutRect> {
        if (targetRenderer->isSkippedContent())
            return std::nullopt;

        if (root()) {
            auto result = targetRenderer->computeVisibleRectsInContainer(
                { localTargetBounds },
                rootRenderer,
                {
                    .options = {
                        VisibleRectContext::Option::UseEdgeInclusiveIntersection,
                        VisibleRectContext::Option::ApplyCompositedClips,
                        VisibleRectContext::Option::ApplyCompositedContainerScrolls
                    },
                },
                { }
            );
            if (!result)
                return std::nullopt;
            return result->clippedOverflowRect;
        }

        // Scroll margin should not propagate past the first cross-origin frame in the chain leading to the main frame.
        // e.g given the chain: main <- cross-origin <- same-origin 2 <- same-origin 1 <- target
        // then scroll margin is applied to same-origin frame 1/2 but not to cross-origin and main frames.
        // Clips are visited from the target's frame outwards, so stop applying scroll margin once we see a cross-origin frame.
        Ref targetSecurityOrigin = protect(target.document())->securityOrigin();
        auto& scrollMargin = scrollMarginBox();
        bool hasSeenCrossOriginFrame = false;
        auto applyScrollMargin = [&](const Frame& frame, const LayoutRect& clipRect) -> std::optional<LayoutRect> {
            if (!hasSeenCrossOriginFrame) {
                RefPtr frameSecurityOrigin = frame.frameDocumentSecurityOrigin();
                hasSeenCrossOriginFrame = !frameSecurityOrigin || !frameSecurityOrigin->isSameOriginDomain(targetSecurityOrigin);
            }
            if (hasSeenCrossOriginFrame)
                return std::nullopt;

            auto adjustedClipRect = clipRect;
            adjustedClipRect.expand(LayoutBoxExtent {
                Style::evaluate<LayoutUnit>(scrollMargin.top(), clipRect.height(), Style::ZoomFactor::none()),
                Style::evaluate<LayoutUnit>(scrollMargin.right(), clipRect.width(), Style::ZoomFactor::none()),
                Style::evaluate<LayoutUnit>(scrollMargin.bottom(), clipRect.height(), Style::ZoomFactor::none()),
                Style::evaluate<LayoutUnit>(scrollMargin.left(), clipRect.width(), Style::ZoomFactor::none())
            });
            return adjustedClipRect;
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
        intersectionState.absoluteRootBounds = rootLocalToAbsoluteRect(intersectionState.rootBounds);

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

    auto needNotify = NeedNotify::No;

    // Cache Document::isFullyActive() because it's expensive, and it's likely that observation
    // targets all belong to a handful of documents.
    auto isDocumentFullyActive = [cache = WeakHashMap<Document, bool, WeakPtrImplWithEventTargetData> { }] (const Document &document) mutable {
        auto isFullyActive = cache.ensure(document, [&] () {
            return document.isFullyActive();
        }).iterator->value;

        // Invariant: the fully active status of a document can't change when updating observations.
        ASSERT(isFullyActive == document.isFullyActive());
        return isFullyActive;
    };

    for (const auto& target : observationTargets()) {
        // Per HTML spec, "update the rendering" step (which includes "run the update intersection
        // observations") only occurs for fully active documents. Hence skip updating the target if
        // its document is not fully active.
        if (!root() && !isDocumentFullyActive(protect(target->document()))) {
            // A target whose document lost its frame (a removed frame) is never observed: release its hold (see observe()).
            if (!canBeObserved(target.get())) {
                Locker locker { m_observationTargetsLock };
                m_targetsWaitingForFirstObservation.removeFirstMatching([&](auto& waitingTarget) { return waitingTarget.ptr() == target.ptr(); });
            }
            continue;
        }

        auto& targetRegistrations = target->intersectionObserverDataIfExists()->registrations;
        auto index = targetRegistrations.findIf([&](auto& registration) {
            return registration.observer.get() == this;
        });
        ASSERT(index != notFound);
        Borrow borrowedRegistrations = targetRegistrations;
        auto& registration = borrowedRegistrations[index];

        bool isSameOriginObservation = [&] () {
            if (RefPtr hostFrameSecurityOrigin = hostFrame.frameDocumentSecurityOrigin())
                return protect(protect(target->document())->securityOrigin())->isSameOriginDomain(*hostFrameSecurityOrigin);

            return false;
        }();
        auto applyRootMargin = isSameOriginObservation ? ApplyRootMargin::Yes : ApplyRootMargin::No;
        auto intersectionState = computeIntersectionState(registration, *hostFrameView, target, applyRootMargin);

        if (intersectionState.observationChanged) {
            if (intersectionState.isIntersecting) {
                if (RefPtr document = dynamicDowncast<Document>(m_callback->scriptExecutionContext())) {
                    if (RefPtr page = document->page()) {
                        if (document->quirks().shouldDeferIntersectionObserversDuringResize() && page->isWithinResizeDebounceWindow()) {
                            registration.previousThresholdIndex = intersectionState.thresholdIndex;
                            continue;
                        }
                    }
                }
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
                clientRootBounds = hostFrameView->absoluteToLayoutViewportRect(*intersectionState.absoluteRootBounds);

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
        GCKeepAliveRef document = downcast<Document>(*context);
        window = document->window();
        if (!window)
            return std::nullopt;
    }
    return window->frozenNowTimestamp();
}

void IntersectionObserver::appendQueuedEntry(Ref<IntersectionObserverEntry>&& entry)
{
    {
        Locker locker { m_observationTargetsLock };
        m_pendingTargets.append(entry->target());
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
        if (GCKeepAlivePtr document = dynamicDowncast<Document>(context.get())) {
            if (RefPtr page = document->page()) {
                if (document->quirks().shouldDeferIntersectionObserversDuringResize() && page->isWithinResizeDebounceWindow())
                    return;
            }
        }
    }

    auto takenRecords = takeRecords();
    auto targetsWaitingForFirstObservation = takeTargetsWaitingForFirstObservation();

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
        if (isGCNodeMarked(visitor, target))
            return true;
    }

    // Cannot borrow on the GC thread.
    for (SUPPRESS_UNBORROWED_LOCAL auto& target : m_pendingTargets) {
        SUPPRESS_UNCOUNTED_ARG SUPPRESS_UNCHECKED_ARG if (isGCNodeMarked(visitor, target.get()))
            return true;
    }

    // Cannot borrow on the GC thread.
    for (SUPPRESS_UNBORROWED_LOCAL auto& target : m_targetsWaitingForFirstObservation) {
        SUPPRESS_UNCOUNTED_ARG SUPPRESS_UNCHECKED_ARG if (isGCNodeMarked(visitor, target.get()))
            return true;
    }

    return false;
}

} // namespace WebCore
