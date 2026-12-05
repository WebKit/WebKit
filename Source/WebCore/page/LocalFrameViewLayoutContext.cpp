/*
 * Copyright (C) 2017 Apple Inc. All rights reserved.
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
#include "LocalFrameViewLayoutContext.h"

#include "ContainerNodeInlines.h"
#include "DebugPageOverlays.h"
#include "Document.h"
#include "DocumentEnums.h"
#include "DocumentQuirks.h"
#include "FrameInlines.h"
#include "InspectorInstrumentation.h"
#include "LayoutBoxGeometry.h"
#include "LayoutDisallowedScope.h"
#include "LayoutIntegrationInlineContent.h"
#include "LayoutIntegrationLineLayout.h"
#include "LayoutState.h"
#include "LayoutTreeBuilder.h"
#include "LocalFrameView.h"
#include "Logging.h"
#include "Quirks.h"
#include "RenderBlockFlowInlines.h"
#include "RenderBoxInlines.h"
#include "RenderDescendantIterator.h"
#include "RenderElement.h"
#include "RenderElementInlines.h"
#include "RenderLayer.h"
#include "RenderLayerCompositor.h"
#include "RenderLayerModelObject.h"
#include "RenderLayoutState.h"
#include "RenderListItem.h"
#include "RenderSVGModelObject.h"
#include "RenderSVGText.h"
#include "RenderObjectInlines.h"
#include "RenderView.h"
#include "SVGTextFragment.h"
#include "ScriptDisallowedScope.h"
#include "Settings.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleDocumentScope.h"
#include <wtf/Borrow.h>
#include <wtf/SetForScope.h>
#include <wtf/SystemTracing.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/TextStream.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(LocalFrameViewLayoutContext);

UpdateScrollInfoAfterLayoutTransaction::UpdateScrollInfoAfterLayoutTransaction() = default;
UpdateScrollInfoAfterLayoutTransaction::~UpdateScrollInfoAfterLayoutTransaction() = default;

#ifndef NDEBUG
class RenderTreeNeedsLayoutChecker {
public :
    RenderTreeNeedsLayoutChecker(const RenderView& renderView)
        : m_renderView(renderView)
    {
    }

    ~RenderTreeNeedsLayoutChecker()
    {
        auto checkAndReportNeedsLayoutError = [] (const RenderObject& renderer) {
            auto needsLayout = [&] {
                if (renderer.needsLayout())
                    return true;
                if (auto* renderBlockFlow = dynamicDowncast<RenderBlockFlow>(renderer); renderBlockFlow && renderBlockFlow->inlineLayout())
                    return renderBlockFlow->inlineLayout()->hasTruncatedDisplayContent();
                return false;
            };

            if (needsLayout()) {
                WTFReportError(__FILE__, __LINE__, WTF_PRETTY_FUNCTION, "post-layout: dirty renderer(s)");
                renderer.showRenderTreeForThis();
                ASSERT_NOT_REACHED();
            }
        };

        checkAndReportNeedsLayoutError(m_renderView);

        // Style-interleaved layout doesn't lay out the content of query containers with unresolved descendants (see RenderBlock::layout()).
        Ref document = m_renderView.document();
        CheckedRef styleScope = document->styleScope();
        for (auto* descendant = m_renderView.firstChild(); descendant;) {
            checkAndReportNeedsLayoutError(*descendant);
            if (styleScope->isQueryContainerWithUnresolvedDescendants(dynamicDowncast<Element>(descendant->node()))) {
                descendant = descendant->nextInPreOrderAfterChildren(&m_renderView);
                continue;
            }
            descendant = descendant->nextInPreOrder(&m_renderView);
        }
    }

private:
    const RenderView& m_renderView;
};
#endif

RepaintBlocker::RepaintBlocker(Document& document)
    : m_document(document)
{
    if (auto* view = m_document->view())
        view->layoutContext().blockRepaints();
}

RepaintBlocker::~RepaintBlocker()
{
    if (auto* view = m_document->view())
        view->layoutContext().allowRepaints();
}

class LayoutFrameScope {
public:
    LayoutFrameScope(LocalFrameViewLayoutContext& layoutContext)
        : m_view(layoutContext.view())
        , m_nestedState(layoutContext.m_layoutNestedState, layoutContext.m_layoutNestedState == LocalFrameViewLayoutContext::LayoutNestedState::NotInLayout ? LocalFrameViewLayoutContext::LayoutNestedState::NotNested : LocalFrameViewLayoutContext::LayoutNestedState::Nested)
        , m_schedulingIsEnabled(layoutContext.m_layoutSchedulingIsEnabled, false)
        , m_previousScrollType(layoutContext.view().currentScrollType())
    {
        m_view->setCurrentScrollType(ScrollType::Programmatic);
    }
        
    ~LayoutFrameScope()
    {
        m_view->setCurrentScrollType(m_previousScrollType);
    }
        
private:
    const Ref<LocalFrameView> m_view;
    SetForScope<LocalFrameViewLayoutContext::LayoutNestedState> m_nestedState;
    SetForScope<bool> m_schedulingIsEnabled;
    ScrollType m_previousScrollType;
};

LocalFrameViewLayoutContext::LocalFrameViewLayoutContext(LocalFrameView& frameView)
    : m_frameView(frameView)
    , m_layoutTimer(*this, &LocalFrameViewLayoutContext::layoutTimerFired)
    , m_postLayoutTaskTimer(*this, &LocalFrameViewLayoutContext::runPostLayoutTasks)
{
}

LocalFrameViewLayoutContext::~LocalFrameViewLayoutContext() = default;

void LocalFrameViewLayoutContext::setSubtreeScrollbarChangesState(std::optional<SubtreeScrollbarChangesState> state)
{
    m_subtreeScrollbarChangesState = state;
}

UpdateScrollInfoAfterLayoutTransaction& LocalFrameViewLayoutContext::updateScrollInfoAfterLayoutTransaction()
{
    if (!m_updateScrollInfoAfterLayoutTransaction)
        lazyInitialize(m_updateScrollInfoAfterLayoutTransaction, makeUnique<UpdateScrollInfoAfterLayoutTransaction>());
    return *m_updateScrollInfoAfterLayoutTransaction;
}

void LocalFrameViewLayoutContext::layout(bool canDeferUpdateLayerPositions)
{
    LOG_WITH_STREAM(Layout, stream << "LocalFrameView " << &view() << " LocalFrameViewLayoutContext::layout() with size " << view().layoutSize());

    Ref protectedView(view());

    performLayout(canDeferUpdateLayerPositions);

    if (view().hasOneRef())
        return;

    Style::DocumentScope::LayoutDependencyUpdateContext layoutDependencyUpdateContext;
    while (document() && protect(document()->styleScope())->invalidateForLayoutDependencies(layoutDependencyUpdateContext)) {
        protect(document())->updateStyleIfNeeded();

        if (!needsLayout())
            break;

        performLayout(canDeferUpdateLayerPositions);

        if (view().hasOneRef())
            return;
    }
}

void LocalFrameViewLayoutContext::interleavedLayout()
{
    LOG_WITH_STREAM(Layout, stream << "LocalFrameView " << &view() << " LocalFrameViewLayoutContext::interleavedLayout() with size " << view().layoutSize());

    Ref protectedView(view());

    performLayout(false);

    RenderBlock::restoreLayoutBitsAfterInterleavedLayout();

    Style::DocumentScope::LayoutDependencyUpdateContext layoutDependencyUpdateContext;
    protect(document()->styleScope())->invalidateForLayoutDependencies(layoutDependencyUpdateContext);
}

void LocalFrameViewLayoutContext::performLayout(bool canDeferUpdateLayerPositions)
{
    Ref frame = this->frame();
    RELEASE_ASSERT_WITH_SECURITY_IMPLICATION(!document()->inRenderTreeUpdate());
    ASSERT_WITH_SECURITY_IMPLICATION(LayoutDisallowedScope::isLayoutAllowed());
    ASSERT_WITH_SECURITY_IMPLICATION(!view().isPainting());
    ASSERT(frame->view() == &view());
    ASSERT(document());
    ASSERT(document()->backForwardCacheState() == Document::NotInBackForwardCache
        || document()->backForwardCacheState() == Document::AboutToEnterBackForwardCache);
    if (!canPerformLayout()) {
        LOG(Layout, "  is not allowed, bailing");
        return;
    }

    LayoutFrameScope layoutFrameScope(*this);
    TraceScope tracingScope(PerformLayoutStart, PerformLayoutEnd);
    ScriptDisallowedScope::InMainThread scriptDisallowedScope;
    InspectorInstrumentation::willLayout(frame);
    SingleThreadWeakPtr<RenderElement> layoutRoot;
    
    m_layoutTimer.stop();
    m_setNeedsLayoutWasDeferred = false;

#if !LOG_DISABLED
    if (m_firstLayout && !frame->ownerElement())
        LOG_WITH_STREAM(Layout, stream << "LocalFrameView " << &view() << " elapsed time before first layout: " << document()->timeSinceDocumentCreation());
#endif
#if PLATFORM(IOS_FAMILY)
    if (protect(view())->updateFixedPositionLayoutRect() && subtreeLayoutRoot())
        convertSubtreeLayoutToFullLayout();
#endif
    {
        SetForScope layoutPhase(m_layoutPhase, LayoutPhase::InPreLayout);

        if (!protect(document())->isInStyleInterleavedLayoutForSelfOrAncestor()) {
            // If this is a new top-level layout and there are any remaining tasks from the previous layout, finish them now.
            if (!isLayoutNested() && m_postLayoutTaskTimer.isActive())
                runPostLayoutTasks();

            updateStyleForLayout();
        }

        if (view().hasOneRef())
            return;

        protect(view())->autoSizeIfEnabled();
        if (!renderView())
            return;

        layoutRoot = subtreeLayoutRoot() ? subtreeLayoutRoot() : renderView();
        m_needsFullRepaint = is<RenderView>(layoutRoot) && (m_firstLayout || protect(renderView())->printing());

        LOG_WITH_STREAM(Layout, stream << "LocalFrameView " << &view() << " layout " << m_layoutUpdateCount << " - subtree root " << subtreeLayoutRoot() << ", needsFullRepaint " << m_needsFullRepaint);

        protect(view())->willDoLayout(layoutRoot);
        m_firstLayout = false;
    }

    Vector<FloatQuad> layoutAreas;
    {
        TraceScope tracingScope(RenderTreeLayoutStart, RenderTreeLayoutEnd);
        SetForScope layoutPhase(m_layoutPhase, LayoutPhase::InRenderTreeLayout);
        ScriptDisallowedScope::InMainThread scriptDisallowedScope;
        SubtreeLayoutStateMaintainer subtreeLayoutStateMaintainer(protect(subtreeLayoutRoot()));
        RenderView::RepaintRegionAccumulator repaintRegionAccumulator(protect(renderView()));
#ifndef NDEBUG
        RenderTreeNeedsLayoutChecker checker(*renderView());
#endif
        protect(layoutRoot)->layout();
        {
            CheckedPtr renderView = this->renderView();
            auto state = renderView ? renderView->textAutosizingState() : RenderView::TextAutosizingState::Normal;
            switch (state) {
            case RenderView::TextAutosizingState::Normal:
                applyTextSizingIfNeeded(protect(*layoutRoot));
                break;
            case RenderView::TextAutosizingState::ResetScheduled: {
                renderView->resetTextAutosizing();
                // resetTextAutosizing() restores specified font sizes via setStyle. That
                // dirties the render tree only if autosized nodes existed; a dirty tree
                // forces a follow-up layout in this same resize transaction against the
                // still-stale block widths, which must also skip autosize.
                bool resetTriggeredFollowUpLayout = m_frameView->needsLayout();
                renderView->setTextAutosizingState(resetTriggeredFollowUpLayout
                    ? RenderView::TextAutosizingState::SkipAfterReset
                    : RenderView::TextAutosizingState::Normal);
                break;
            }
            case RenderView::TextAutosizingState::SkipAfterReset:
                renderView->setTextAutosizingState(RenderView::TextAutosizingState::Normal);
                break;
            }
        }
        protect(layoutRoot)->absoluteQuads(layoutAreas);

        clearSubtreeLayoutRoot();
        ASSERT(m_percentHeightIgnoreList.computeIsEmpty());

#if !LOG_DISABLED && ENABLE(TREE_DEBUGGING)
        auto layoutLogEnabled = [] {
            return LogLayout.state == WTFLogChannelState::On;
        };
        if (layoutLogEnabled())
            showRenderTree(renderView());
#endif
    }
    {
        SetForScope layoutPhase(m_layoutPhase, LayoutPhase::InViewSizeAdjust);
        ScriptDisallowedScope::InMainThread scriptDisallowedScope;
        if (is<RenderView>(layoutRoot) && !protect(renderView())->printing()) {
            // This is to protect m_needsFullRepaint's value when layout() is getting re-entered through adjustViewSize().
            SetForScope needsFullRepaint(m_needsFullRepaint);
            protect(view())->adjustViewSize();
            // FIXME: Firing media query callbacks synchronously on nested frames could produced a detached FrameView here by
            // navigating away from the current document (see webkit.org/b/173329).
            if (view().hasOneRef())
                return;
        }
    }
    {
        SetForScope layoutPhase(m_layoutPhase, LayoutPhase::InPostLayout);
        if (m_needsFullRepaint)
            protect(renderView())->repaintRootContents();
        ASSERT(!layoutRoot->needsLayout());
        protect(view())->didLayout(layoutRoot, canDeferUpdateLayerPositions);
        runOrScheduleAsynchronousTasks(canDeferUpdateLayerPositions);
    }
    InspectorInstrumentation::didLayout(frame, *protect(layoutRoot), layoutAreas);
    DebugPageOverlays::didLayout(frame);
}

void LocalFrameViewLayoutContext::runOrScheduleAsynchronousTasks(bool canDeferUpdateLayerPositions)
{
    if (m_postLayoutTaskTimer.isActive())
        return;

    if (document()->isInStyleInterleavedLayout()) {
        // We are doing layout from style resolution to resolve container queries and/or anchor-positioned elements.
        m_postLayoutTaskTimer.startOneShot(0_s);
        return;
    }

    // If we are already in performPostLayoutTasks(), defer post layout tasks until after we return
    // to avoid re-entrancy.
    if (m_inAsynchronousTasks) {
        m_postLayoutTaskTimer.startOneShot(0_s);
        return;
    }

    runPostLayoutTasks();
    if (needsLayoutInternal()) {
        // If runPostLayoutTasks() made us layout again, let's defer the tasks until after we return.
        m_postLayoutTaskTimer.startOneShot(0_s);
        layout(canDeferUpdateLayerPositions);
    }
}

void LocalFrameViewLayoutContext::runPostLayoutTasks()
{
    m_postLayoutTaskTimer.stop();
    if (m_inAsynchronousTasks)
        return;
    SetForScope inAsynchronousTasks(m_inAsynchronousTasks, true);
    protect(view())->performPostLayoutTasks();
}

void LocalFrameViewLayoutContext::flushPostLayoutTasks()
{
    if (!m_postLayoutTaskTimer.isActive())
        return;
    runPostLayoutTasks();
}

void LocalFrameViewLayoutContext::didLayout(bool canDeferUpdateLayerPositions)
{
    m_layoutUpdateCount++;

    requestUpdateLayerPositions(needsFullRepaint());

    if (!canDeferUpdateLayerPositions)
        flushUpdateLayerPositions();

    m_updateCompositingLayersIsPending = true;
}

void LocalFrameViewLayoutContext::requestUpdateLayerPositions(bool needsFullRepaint)
{
    auto updateLayerPositions = UpdateLayerPositions { needsFullRepaint };
    if (m_pendingUpdateLayerPositions)
        m_pendingUpdateLayerPositions->merge(updateLayerPositions);
    else
        m_pendingUpdateLayerPositions = updateLayerPositions;
}

void LocalFrameViewLayoutContext::flushUpdateLayerPositions()
{
    // LBSE: scroll-driven entry points reach this without going through Document::updateLayout.
    // Drain pending in-place SVG transform updates first so the position walk sees fresh transforms.
    // The recursive call from flushPendingSVGTransformAttributeUpdatesIfNeeded finds an empty queue and returns.
    flushPendingSVGTransformAttributeUpdatesIfNeeded();

    if (!m_pendingUpdateLayerPositions)
        return;

    CheckedPtr view = renderView();
    if (!view)
        return;

    auto repaintRectEnvironment = RepaintRectEnvironment { view->page().deviceScaleFactor(), protect(document())->printing(), protect(this->view())->useFixedLayout() };
    bool environmentChanged = repaintRectEnvironment != m_lastRepaintRectEnvironment;

    auto updateLayerPositions = *std::exchange(m_pendingUpdateLayerPositions, std::nullopt);
    protect(view->layer())->updateLayerPositionsAfterLayout(updateLayerPositions.needsFullRepaint, environmentChanged);

    m_renderLayerPositionUpdateCount++;
    m_lastRepaintRectEnvironment = WTF::move(repaintRectEnvironment);
}

bool LocalFrameViewLayoutContext::updateCompositingLayersAfterStyleChange()
{
    // If we expect to update compositing after an incipient layout, don't do so here.
    CheckedPtr view = renderView();
    if (!view)
        return false;

    if (needsLayout() || isInLayout())
        return false;

    auto repaintRectEnvironment = RepaintRectEnvironment { view->page().deviceScaleFactor(), protect(document())->printing(), protect(this->view())->useFixedLayout() };
    bool environmentChanged = repaintRectEnvironment != m_lastRepaintRectEnvironment;

    protect(view->layer())->updateLayerPositionsAfterStyleChange(environmentChanged);

    m_lastRepaintRectEnvironment = WTF::move(repaintRectEnvironment);

    return protect(view->compositor())->didRecalcStyleWithNoPendingLayout();
}

void LocalFrameViewLayoutContext::markForUpdateLayerPositionsAfterSVGTransformChange()
{
    CheckedPtr view = renderView();
    if (!view)
        return;

    if (needsLayout() || isInLayout())
        return;

    requestUpdateLayerPositions();
    protect(view->page())->scheduleRenderingUpdate({ RenderingUpdateStep::LayerFlush });
}

void LocalFrameViewLayoutContext::addPendingSVGTransformAttributeUpdate(RenderLayerModelObject& renderer)
{
    CheckedPtr view = renderView();
    if (!view)
        return;

    if (renderer.isInPendingSVGTransformAttributeUpdates())
        return;
    renderer.setIsInPendingSVGTransformAttributeUpdates(true);

    bool wasEmpty = m_pendingSVGTransformAttributeUpdates.isEmpty();
    m_pendingSVGTransformAttributeUpdates.append(SingleThreadWeakPtr<RenderLayerModelObject> { renderer });

    // Do not call requestUpdateLayerPositions() here - it would make needsLayout() true and
    // force a layout pass every animation frame. The flush runs the position update inline,
    // keeping needsLayout() false.
    if (wasEmpty)
        protect(view->page())->scheduleRenderingUpdate({ RenderingUpdateStep::LayerFlush });
}

void LocalFrameViewLayoutContext::flushPendingSVGTransformAttributeUpdatesIfNeeded()
{
    if (m_pendingSVGTransformAttributeUpdates.isEmpty())
        return;

    // Drain the queue and clear flags up front so re-enqueues during the flush land in the now-empty
    // queue, recording which renderers moved. The fast path below skips a child whose parent also moved,
    // since mapping the child's old rect through the parent's updated transform would misplace it. Such
    // a child takes the exact slow path instead.
    auto pending = std::exchange(m_pendingSVGTransformAttributeUpdates, { });
    HashSet<const RenderObject*> pendingSet;
    pendingSet.reserveInitialCapacity(pending.size());
    for (auto& weakRenderer : borrow(pending)) {
        if (CheckedPtr renderer = weakRenderer.get()) {
            renderer->setIsInPendingSVGTransformAttributeUpdates(false);
            pendingSet.add(renderer.get());
        }
    }

    // Map a child's local rect into its parent's coordinate space: apply the SVG transform, then the
    // location offset. This is the whole per-child cost on the fast path. The walk to the repaint
    // container happens once per parent in Pass 3, not once per child.
    auto childRectInParentSpace = [](const RenderSVGModelObject& shape) -> LayoutRect {
        auto localRect = shape.visualOverflowRectEquivalent();
        auto transform = shape.nominalTransform();
        auto rect = transform.isIdentity() ? localRect : enclosingLayoutRect(transform.mapRect(FloatRect { localRect }));
        rect.move(shape.locationOffsetEquivalent());
        return rect;
    };

    // Pass 1: record each renderer's old (pre-mutation) repaint rect. Fast path (the common case):
    // record the rect cheaply in the parent's space. Slow path (everything else): record the exact
    // rect in the repaint container's space.
    // Skipped: layered renderers and RenderSVGText (they invalidate themselves) and renderers already
    // needing layout (the layout pass repaints them).
    struct FastRecord {
        SingleThreadWeakPtr<RenderSVGModelObject> renderer;
        SingleThreadWeakPtr<const RenderLayerModelObject> parent;
        LayoutRect oldParentRect;
    };
    struct SlowRecord {
        SingleThreadWeakPtr<RenderLayerModelObject> renderer;
        SingleThreadWeakPtr<const RenderLayerModelObject> repaintContainer;
        LayoutRect oldRect;
    };
    Vector<FastRecord> fastRecords(ReserveCapacityTag { }, pending.size());
    Vector<SlowRecord> slowRecords;
    for (auto& weakRenderer : borrow(pending)) {
        CheckedPtr renderer = weakRenderer.get();
        if (!renderer || renderer->renderTreeBeingDestroyed())
            continue;
        if (renderer->hasLayer() || is<RenderSVGText>(*renderer) || renderer->needsLayout())
            continue;
        CheckedPtr svgRenderer = dynamicDowncast<RenderSVGModelObject>(*renderer);
        CheckedPtr svgParent = dynamicDowncast<RenderLayerModelObject>(renderer->parent());
        // The fast path takes a RenderSVGModelObject whose parent is a RenderLayerModelObject that does
        // not clip overflow and did not move this flush. Everything else falls to the slow path,
        // including content inside an entirely hidden layer (clipPath/mask/pattern), which must not
        // repaint directly. The repaint container is resolved once per parent in Pass 3, not here.
        if (svgRenderer && svgParent && !renderer->isInsideEntirelyHiddenLayer() && !svgParent->hasNonVisibleOverflow() && !pendingSet.contains(svgParent.get())) {
            fastRecords.append({
                SingleThreadWeakPtr<RenderSVGModelObject> { *svgRenderer },
                SingleThreadWeakPtr<const RenderLayerModelObject> { svgParent.get() },
                childRectInParentSpace(*svgRenderer)
            });
        } else {
            CheckedPtr repaintContainer = renderer->containerForRepaint().renderer;
            slowRecords.append({
                SingleThreadWeakPtr<RenderLayerModelObject> { *renderer },
                SingleThreadWeakPtr<const RenderLayerModelObject> { repaintContainer.get() },
                renderer->rectsForRepaintingAfterLayout(repaintContainer.get(), RepaintOutlineBounds::No).clippedOverflowRect
            });
        }
    }

    // Pass 2: apply the queued transform change to each renderer.
    bool anyWorkDone = false;
    for (auto& weakRenderer : borrow(pending)) {
        CheckedPtr renderer = weakRenderer.get();
        if (!renderer || renderer->renderTreeBeingDestroyed())
            continue;
        // Layered and text renderers repaint themselves, non-layered ones defer to Pass 3.
        // updateTransformAndRepaintForSVGAfterAttributeChange also invalidates the moved renderer's
        // ancestor bounding-box and visual-overflow caches, which fold in this descendant's transform.
        auto repaintMode = (renderer->hasLayer() || is<RenderSVGText>(*renderer))
            ? RenderLayerModelObject::SVGAttributeChangeRepaintMode::Issue
            : RenderLayerModelObject::SVGAttributeChangeRepaintMode::Defer;
        renderer->updateTransformAndRepaintForSVGAfterAttributeChange(repaintMode);
        anyWorkDone = true;
    }

    // Pass 3: build one union repaint rect per repaint container, then issue a single
    // repaintUsingContainer() per container. This keeps the repaint region tight while collapsing the
    // N per-shape backing invalidations into one per container, the dominant per-frame cost when many
    // shapes move in the same update.
    CheckedPtr view = renderView();
    HashMap<const RenderLayerModelObject*, LayoutRect> unionByContainer;
    auto addToContainer = [&](const RenderLayerModelObject* container, const LayoutRect& rect) {
        if (rect.isEmpty())
            return;
        const RenderLayerModelObject* key = container ? container : view.get();
        if (!key)
            return;
        auto addResult = unionByContainer.add(key, rect);
        if (!addResult.isNewEntry)
            addResult.iterator->value.unite(rect);
    };

    // Fast path: union each moved child's old and new rect in its parent's space, grouped by parent,
    // then map each parent's single union to its repaint container once (the only walk on this path).
    HashMap<const RenderLayerModelObject*, std::pair<const RenderLayerModelObject*, LayoutRect>> unionByParent;
    for (auto& record : borrow(fastRecords)) {
        CheckedPtr renderer = record.renderer.get();
        if (!renderer || renderer->renderTreeBeingDestroyed())
            continue;
        CheckedPtr parent = record.parent.get();
        if (!parent)
            continue;
        auto rect = record.oldParentRect;
        rect.unite(childRectInParentSpace(*renderer));
        if (rect.isEmpty())
            continue;
        // ensure() runs the functor only when inserting, so the repaint container is resolved once per
        // parent (all children of a parent share it), never once per child.
        auto addResult = unionByParent.ensure(parent.get(), [&] {
            return std::make_pair(renderer->containerForRepaint().renderer.get(), rect);
        });
        if (!addResult.isNewEntry)
            addResult.iterator->value.second.unite(rect);
    }
    // Map each parent-space union to its repaint container, once per parent.
    for (auto& entry : unionByParent) {
        CheckedPtr container = entry.value.first;
        addToContainer(container, protect(entry.key)->computeRectForRepaint(entry.value.second, container));
    }

    // Slow path: exact per-renderer mapping for the cases the fast path skipped.
    for (auto& record : borrow(slowRecords)) {
        CheckedPtr renderer = record.renderer.get();
        if (!renderer || renderer->renderTreeBeingDestroyed())
            continue;
        CheckedPtr repaintContainer = record.repaintContainer.get();
        auto rect = record.oldRect;
        rect.unite(renderer->rectsForRepaintingAfterLayout(repaintContainer.get(), RepaintOutlineBounds::No).clippedOverflowRect);
        addToContainer(repaintContainer.get(), rect);
    }

    for (auto& entry : unionByContainer)
        protect(entry.key)->repaintUsingContainer(SingleThreadWeakPtr<const RenderLayerModelObject> { entry.key }, entry.value);

    if (!anyWorkDone)
        return;

    // Defer the position-update walk to the upcoming layout pass when style or layout is already dirty,
    // since walking against stale geometry would emit incorrect intermediate repaints. The hot path
    // (clean style and layout) runs the walk inline and skips the layout phase.
    bool deferToLayoutPass = needsLayout() || isInLayout();
    requestUpdateLayerPositions();
    if (!deferToLayoutPass)
        flushUpdateLayerPositions();
}

void LocalFrameViewLayoutContext::updateCompositingLayersAfterLayout()
{
    CheckedPtr renderView = this->renderView();
    if (!renderView)
        return;

    protect(renderView->compositor())->updateCompositingLayers(CompositingUpdateType::AfterLayout);
    m_updateCompositingLayersIsPending = false;
}

bool LocalFrameViewLayoutContext::updateCompositingLayersAfterLayoutIfNeeded()
{
    if (m_updateCompositingLayersIsPending) {
        updateCompositingLayersAfterLayout();
        return true;
    }

    return false;
}

void LocalFrameViewLayoutContext::reset()
{
    m_layoutPhase = LayoutPhase::OutsideLayout;
    clearSubtreeLayoutRoot();
    m_layoutSchedulingIsEnabled = true;
    m_layoutTimer.stop();
    m_firstLayout = true;
    m_postLayoutTaskTimer.stop();
    m_needsFullRepaint = true;
}

bool LocalFrameViewLayoutContext::needsLayout(OptionSet<LayoutOptions> layoutOptions) const
{
    if (needsLayoutInternal())
        return true;

    if (layoutOptions.contains(LayoutOptions::CanDeferUpdateLayerPositions))
        return false;

    return hasPendingUpdateLayerPositions();
}

bool LocalFrameViewLayoutContext::needsLayoutInternal() const
{
    // This can return true in cases where the document does not have a body yet.
    // Document::shouldScheduleLayout takes care of preventing us from scheduling
    // layout in that case.
    CheckedPtr renderView = this->renderView();
    return isLayoutPending()
        || (renderView && renderView->needsLayout())
        || subtreeLayoutRoot()
        || (m_disableSetNeedsLayoutCount && m_setNeedsLayoutWasDeferred);
}

void LocalFrameViewLayoutContext::setNeedsLayoutAfterViewConfigurationChange()
{
    if (m_disableSetNeedsLayoutCount) {
        m_setNeedsLayoutWasDeferred = true;
        return;
    }

    if (CheckedPtr renderView = this->renderView()) {
        ASSERT(!document()->inHitTesting());
        renderView->setNeedsLayout();
        scheduleLayout();
    }
}

void LocalFrameViewLayoutContext::enableSetNeedsLayout()
{
    ASSERT(m_disableSetNeedsLayoutCount);
    if (!--m_disableSetNeedsLayoutCount)
        m_setNeedsLayoutWasDeferred = false; // FIXME: Find a way to make the deferred layout actually happen.
}

void LocalFrameViewLayoutContext::disableSetNeedsLayout()
{
    ++m_disableSetNeedsLayoutCount;
}

void LocalFrameViewLayoutContext::scheduleLayout()
{
    // FIXME: We should assert the page is not in the back/forward cache, but that is causing
    // too many false assertions. See <rdar://problem/7218118>.
    ASSERT(frame().view() == &view());
    RefPtr document = this->document();
    if (!document)
        return;

    if (subtreeLayoutRoot())
        convertSubtreeLayoutToFullLayout();

    if (isLayoutPending())
        return;

    if (!isLayoutSchedulingEnabled() || !document->shouldScheduleLayout())
        return;
    if (!needsLayout())
        return;

#if !LOG_DISABLED
    if (!document->ownerElement())
        LOG(Layout, "LocalFrameView %p layout timer scheduled at %.3fs", this, document->timeSinceDocumentCreation().value());
#endif

    ASSERT(renderView());
    InspectorInstrumentation::didScheduleLayout(protect(*renderView()));

    m_layoutTimer.startOneShot(0_s);
}

void LocalFrameViewLayoutContext::unscheduleLayout()
{
    if (m_postLayoutTaskTimer.isActive())
        m_postLayoutTaskTimer.stop();

    if (!m_layoutTimer.isActive())
        return;

#if !LOG_DISABLED
    if (!document()->ownerElement())
        LOG_WITH_STREAM(Layout, stream << "LocalFrameViewLayoutContext for LocalFrameView " << frame().view() << " layout timer unscheduled at " << document()->timeSinceDocumentCreation().value());
#endif

    m_layoutTimer.stop();
}

void LocalFrameViewLayoutContext::scheduleSubtreeLayout(RenderElement& layoutRoot)
{
    ASSERT(renderView());
    CheckedRef renderView = *this->renderView();

    // Try to catch unnecessary work during render tree teardown.
    ASSERT(!renderView->renderTreeBeingDestroyed());
    ASSERT(frame().view() == &view());

    if (renderView->needsLayout() && !subtreeLayoutRoot()) {
        layoutRoot.markContainingBlocksForLayout(renderView.ptr());
        return;
    }

    if (!isLayoutPending() && isLayoutSchedulingEnabled()) {
        ASSERT(!layoutRoot.container() || is<RenderView>(layoutRoot.container()) || !layoutRoot.container()->needsLayout());
        setSubtreeLayoutRoot(layoutRoot);
        InspectorInstrumentation::didScheduleLayout(layoutRoot);
        m_layoutTimer.startOneShot(0_s);
        return;
    }

    CheckedPtr subtreeLayoutRoot = this->subtreeLayoutRoot();
    if (subtreeLayoutRoot == &layoutRoot)
        return;

    if (!subtreeLayoutRoot) {
        // We already have a pending (full) layout. Just mark the subtree for layout.
        layoutRoot.markContainingBlocksForLayout(renderView.ptr());
        InspectorInstrumentation::didScheduleLayout(renderView);
        return;
    }

    if (subtreeLayoutRoot->isAncestorContainerOfRenderer(layoutRoot)) {
        // Keep the current root.
        layoutRoot.markContainingBlocksForLayout(subtreeLayoutRoot);
        ASSERT(!subtreeLayoutRoot->container() || is<RenderView>(subtreeLayoutRoot->container()) || !subtreeLayoutRoot->container()->needsLayout());
        return;
    }

    if (layoutRoot.isAncestorContainerOfRenderer(*subtreeLayoutRoot)) {
        // Re-root at newRelayoutRoot.
        subtreeLayoutRoot->markContainingBlocksForLayout(&layoutRoot);
        setSubtreeLayoutRoot(layoutRoot);
        ASSERT(!layoutRoot.container() || is<RenderView>(layoutRoot.container()) || !layoutRoot.container()->needsLayout());
        InspectorInstrumentation::didScheduleLayout(layoutRoot);
        return;
    }
    // Two disjoint subtrees need layout. Mark both of them and issue a full layout instead.
    convertSubtreeLayoutToFullLayout();
    layoutRoot.markContainingBlocksForLayout(renderView.ptr());
    InspectorInstrumentation::didScheduleLayout(renderView);
}

void LocalFrameViewLayoutContext::layoutTimerFired()
{
#if !LOG_DISABLED
    if (!document()->ownerElement())
        LOG_WITH_STREAM(Layout, stream << "LocalFrameViewLayoutContext for LocalFrameView " << frame().view() << " layout timer fired at " << document()->timeSinceDocumentCreation().value());
#endif
    layout();
}

RenderElement* LocalFrameViewLayoutContext::subtreeLayoutRoot() const
{
    return m_subtreeLayoutRoot.get();
}

void LocalFrameViewLayoutContext::convertSubtreeLayoutToFullLayout()
{
    ASSERT(subtreeLayoutRoot());
    protect(subtreeLayoutRoot())->markContainingBlocksForLayout(protect(renderView()));
    clearSubtreeLayoutRoot();
}

void LocalFrameViewLayoutContext::setSubtreeLayoutRoot(RenderElement& layoutRoot)
{
    m_subtreeLayoutRoot = layoutRoot;
}

bool LocalFrameViewLayoutContext::canPerformLayout() const
{
    if (isInRenderTreeLayout())
        return false;

    if (view().isPainting())
        return false;

    if (!subtreeLayoutRoot() && !document()->renderView())
        return false;

    return true;
}

void LocalFrameViewLayoutContext::applyTextSizingIfNeeded(RenderElement& layoutRoot)
{
    ASSERT(document());
    Ref document = *this->document();
    if (document->quirks().shouldIgnoreTextAutoSizing())
        return;
    Ref settings = layoutRoot.settings();
    bool idempotentMode = settings->textAutosizingUsesIdempotentMode();
    if (!document->textAutosizingEnabled() || idempotentMode || protect(renderView())->printing())
        return;
    auto minimumZoomFontSize = settings->minimumZoomFontSize();
    if (!idempotentMode && !minimumZoomFontSize)
        return;
    auto textAutosizingWidth = layoutRoot.page().textAutosizingWidth();
    if (auto overrideWidth = settings->textAutosizingWindowSizeOverrideWidth())
        textAutosizingWidth = overrideWidth;
    if (!idempotentMode && !textAutosizingWidth)
        return;
    layoutRoot.adjustFontSizesOnBlocks(minimumZoomFontSize, textAutosizingWidth);
    if (!layoutRoot.needsLayout())
        return;
    LOG(TextAutosizing, "Text Autosizing: minimumZoomFontSize=%.2f textAutosizingWidth=%.2f", minimumZoomFontSize, textAutosizingWidth);
    layoutRoot.layout();
}

void LocalFrameViewLayoutContext::updateStyleForLayout()
{
    ScriptDisallowedScope::InMainThread scriptDisallowedScope;
    Ref document = *this->document();

    // FIXME: This shouldn't be necessary, but see rdar://problem/36670246.
    if (!document->styleScope().resolverIfExists())
        document->styleScope().didChangeStyleSheetEnvironment();

    // Viewport-dependent media queries may cause us to need completely different style information.
    document->styleScope().evaluateMediaQueriesForViewportChange();

    document->updateElementsAffectedByMediaQueries();
    // If there is any pagination to apply, it will affect the RenderView's style, so we should
    // take care of that now.
    protect(view())->applyPaginationToViewport();
    // Always ensure our style info is up-to-date. This can happen in situations where
    // the layout beats any sort of style recalc update that needs to occur.
    document->updateStyleIfNeeded();
}

LayoutSize LocalFrameViewLayoutContext::layoutDelta() const
{
    if (auto* layoutState = this->layoutState())
        return layoutState->layoutDelta();
    return { };
}

void LocalFrameViewLayoutContext::addLayoutDelta(const LayoutSize& delta)
{
    if (auto* layoutState = this->layoutState())
        layoutState->addLayoutDelta(delta);
}

bool LocalFrameViewLayoutContext::isSkippedContentForLayout(const RenderElement& renderer) const
{
    if (isVisiblityHiddenIgnored() || isVisiblityAutoIgnored() || (isRevealedWhenFoundIgnored() && renderer.style().autoRevealsWhenFound())) {
        // In theory we should only descend into a hidden/auto subree when hidden/auto root is ignored (see isSkippedContentRootForLayout below).
        return false;
    }
    return renderer.isSkippedContent();
}

bool LocalFrameViewLayoutContext::isSkippedContentRootForLayout(const RenderBox& renderBox) const
{
    if (!isSkippedContentRoot(renderBox))
        return false;

    auto contentVisibility = renderBox.style().contentVisibility();
    if (contentVisibility == ContentVisibility::Hidden && isVisiblityHiddenIgnored())
        return false;

    if (contentVisibility == ContentVisibility::Auto && isVisiblityAutoIgnored())
        return false;

    if (renderBox.style().autoRevealsWhenFound() && isRevealedWhenFoundIgnored())
        return false;

    return true;
}

#if ASSERT_ENABLED
bool LocalFrameViewLayoutContext::layoutDeltaMatches(const LayoutSize& delta)
{
    if (auto* layoutState = this->layoutState())
        return layoutState->layoutDeltaMatches(delta);
    return false;
}
#endif

RenderLayoutState* LocalFrameViewLayoutContext::layoutState() const
{
    if (m_layoutStateStack.isEmpty())
        return nullptr;
    return m_layoutStateStack.last().get();
}

void LocalFrameViewLayoutContext::pushLayoutState(RenderElement& root)
{
    ASSERT(!m_paintOffsetCacheDisableCount);
    ASSERT(!layoutState());

    m_layoutStateStack.append(makeUnique<RenderLayoutState>(root));
}

bool LocalFrameViewLayoutContext::pushLayoutState(RenderBox& renderer, const LayoutSize& offset, LayoutUnit pageHeight, bool pageHeightChanged)
{
    // We push LayoutState even if layoutState is disabled because it stores layoutDelta too.
    auto* layoutState = this->layoutState();
    if (!layoutState || !needsFullRepaint() || layoutState->isPaginated() || renderer.enclosingFragmentedFlow()
        || layoutState->lineGrid() || (!renderer.style().lineGrid().isNone() && renderer.isRenderBlockFlow())) {
        m_layoutStateStack.append(makeUnique<RenderLayoutState>(m_layoutStateStack
            , renderer
            , offset
            , pageHeight
            , pageHeightChanged
            , layoutState ? layoutState->lineClamp() : std::nullopt
            , layoutState ? layoutState->legacyLineClamp() : std::nullopt));
        return true;
    }
    return false;
}
    
void LocalFrameViewLayoutContext::popLayoutState()
{
    if (!layoutState())
        return;

    auto currentLineClamp = layoutState()->legacyLineClamp();
    auto remainingLineClamp = layoutState()->lineClamp();

    m_layoutStateStack.removeLast();

    if (auto* layoutState = this->layoutState())
        layoutState->setLineClamp(remainingLineClamp);

    if (currentLineClamp) {
        // Propagates the current line clamp state to the parent.
        if (auto* layoutState = this->layoutState(); layoutState && layoutState->legacyLineClamp()) {
            ASSERT(layoutState->legacyLineClamp()->maximumLineCount == currentLineClamp->maximumLineCount);
            layoutState->setLegacyLineClamp(currentLineClamp);
        }
    }
}

bool LocalFrameViewLayoutContext::DetachedRendererList::append(RenderPtr<RenderObject>&& detachedRenderer)
{
    ASSERT(!detachedRenderer->parent());
    ASSERT_WITH_SECURITY_IMPLICATION(!detachedRenderer->beingDestroyed());

    if (detachedRenderer->renderTreeBeingDestroyed())
        return false;

    if (is<RenderWidget>(detachedRenderer)) {
        // FIXME: Cleanup RenderWidget's destruction process (ref vs. delete this. see RenderObject::destroy)
        return false;
    }

    static constexpr unsigned maximumNumberOfDetachedRenderers = 5000;
    if (m_renderers.size() == maximumNumberOfDetachedRenderers)
        clear();

    m_renderers.append(detachedRenderer.release());
    return true;
}

LocalFrameViewLayoutContext::DetachedInlineContentList::~DetachedInlineContentList() = default;

void LocalFrameViewLayoutContext::DetachedInlineContentList::append(std::unique_ptr<LayoutIntegration::InlineContent>&& content)
{
    static constexpr unsigned maximumNumberOfDeferredInlineContent = 5000;
    if (m_inlineContent.size() == maximumNumberOfDeferredInlineContent)
        clear();

    m_inlineContent.append(WTF::move(content));
}

void LocalFrameViewLayoutContext::DetachedInlineContentList::clear()
{
    m_inlineContent.clear();
}

void LocalFrameViewLayoutContext::detachInlineContent(std::unique_ptr<LayoutIntegration::InlineContent>&& content) const
{
    m_detachedInlineContent.append(WTF::move(content));
}

void LocalFrameViewLayoutContext::deleteDetachedInlineContentNow() const
{
    m_detachedInlineContent.clear();
}

void LocalFrameViewLayoutContext::setBoxNeedsTransformUpdateAfterContainerLayout(RenderBox& box, RenderBoxModelObject& container)
{
    auto it = m_containersWithDescendantsNeedingTransformUpdate.ensure(container, [] { return Vector<SingleThreadWeakPtr<RenderBox>>({ }); });
    it.iterator->value.append(WeakPtr { box });
}

Vector<SingleThreadWeakPtr<RenderBox>> LocalFrameViewLayoutContext::takeBoxesNeedingTransformUpdateAfterContainerLayout(RenderBoxModelObject& container)
{
    return m_containersWithDescendantsNeedingTransformUpdate.take(container);
}

void LocalFrameViewLayoutContext::disablePercentHeightResolveFor(const RenderBox& flexItem)
{
    m_percentHeightIgnoreList.add(flexItem);
}

void LocalFrameViewLayoutContext::enablePercentHeightResolveFor(const RenderBox& flexItem)
{
    m_percentHeightIgnoreList.remove(flexItem);
}

bool LocalFrameViewLayoutContext::isPercentHeightResolveDisabledFor(const RenderBox& flexItem)
{
    return m_percentHeightIgnoreList.contains(flexItem);
}

void LocalFrameViewLayoutContext::addOrthogonalIntrinsicContributionLayout(const RenderBox& box)
{
    m_boxesInOrthogonalIntrinsicContributionLayout.add(box);
}

void LocalFrameViewLayoutContext::removeOrthogonalIntrinsicContributionLayout(const RenderBox& box)
{
    m_boxesInOrthogonalIntrinsicContributionLayout.remove(box);
}

bool LocalFrameViewLayoutContext::isInOrthogonalIntrinsicContributionLayout(const RenderBox& box) const
{
    return m_boxesInOrthogonalIntrinsicContributionLayout.contains(box);
}

void LocalFrameViewLayoutContext::addIntrinsicLogicalWidthComputationFor(const RenderBox& box)
{
    ASSERT(!m_intrinsicLogicalWidthComputationList.contains(box));
    m_intrinsicLogicalWidthComputationList.add(box);
}

void LocalFrameViewLayoutContext::removeIntrinsicLogicalWidthComputationFor(const RenderBox& box)
{
    m_intrinsicLogicalWidthComputationList.remove(box);
}

bool LocalFrameViewLayoutContext::isComputingIntrinsicLogicalWidthFor(const RenderBox& box) const
{
    return m_intrinsicLogicalWidthComputationList.contains(box);
}

void LocalFrameViewLayoutContext::addRootWithFloatsPlacedByBlockFormattingContext(const RenderBlockFlow& root)
{
    m_rootsWithFloatsPlacedByBlockFormattingContext.add(root);
}

bool LocalFrameViewLayoutContext::hasFloatsPlacedByBlockFormattingContext(const RenderBlockFlow& root) const
{
    return !m_rootsWithFloatsPlacedByBlockFormattingContext.isEmptyIgnoringNullReferences() && m_rootsWithFloatsPlacedByBlockFormattingContext.contains(root);
}

auto LocalFrameViewLayoutContext::containingBlockBlockSizes(const RenderBox& box) const -> std::optional<ContainingBlockBlockSizes>
{
    return m_containingBlockBlockSizes.getOptional(box);
}

void LocalFrameViewLayoutContext::setContainingBlockBlockSizes(const RenderBox& box, const ContainingBlockBlockSizes& sizes)
{
    m_containingBlockBlockSizes.set(box, ContainingBlockBlockSizes { sizes });
}

void LocalFrameViewLayoutContext::clearContainingBlockBlockSizes(const RenderBox& box)
{
    m_containingBlockBlockSizes.remove(box);
}

auto LocalFrameViewLayoutContext::outOfFlowContainingBlockRanges(const RenderBox& box) const -> std::optional<OutOfFlowContainingBlockRanges>
{
    return m_outOfFlowContainingBlockRanges.getOptional(box);
}

void LocalFrameViewLayoutContext::setOutOfFlowContainingBlockRanges(const RenderBox& box, const OutOfFlowContainingBlockRanges& ranges)
{
    m_outOfFlowContainingBlockRanges.set(box, OutOfFlowContainingBlockRanges { ranges });
}

void LocalFrameViewLayoutContext::clearOutOfFlowContainingBlockRanges(const RenderBox& box)
{
    m_outOfFlowContainingBlockRanges.remove(box);
}

std::optional<LayoutUnit> LocalFrameViewLayoutContext::stretchFitInlineSize(const RenderBox& box) const
{
    return m_stretchFitInlineSizes.getOptional(box);
}

void LocalFrameViewLayoutContext::setStretchFitInlineSize(const RenderBox& box, LayoutUnit inlineSize)
{
    m_stretchFitInlineSizes.set(box, inlineSize);
}

void LocalFrameViewLayoutContext::clearStretchFitInlineSize(const RenderBox& box)
{
    m_stretchFitInlineSizes.remove(box);
}

std::optional<std::pair<LayoutUnit, LayoutUnit>> LocalFrameViewLayoutContext::intrinsicInlineSizeContributions(const RenderBox& box) const
{
    if (m_intrinsicInlineSizeContributions.isEmptyIgnoringNullReferences())
        return { };
    return m_intrinsicInlineSizeContributions.getOptional(box);
}

void LocalFrameViewLayoutContext::setIntrinsicInlineSizeContributions(const RenderBox& box, std::pair<LayoutUnit, LayoutUnit> contributions)
{
    m_intrinsicInlineSizeContributions.set(box, contributions);
}

void LocalFrameViewLayoutContext::clearIntrinsicInlineSizeContributions(const RenderBox& box)
{
    m_intrinsicInlineSizeContributions.remove(box);
}

bool LocalFrameViewLayoutContext::isMonolithicBox(const RenderBox& box) const
{
    return m_monolithicBoxes.contains(box);
}

void LocalFrameViewLayoutContext::addMonolithicBox(const RenderBox& box)
{
    m_monolithicBoxes.add(box);
}

void LocalFrameViewLayoutContext::removeMonolithicBox(const RenderBox& box)
{
    m_monolithicBoxes.remove(box);
}

std::optional<LayoutUnit> LocalFrameViewLayoutContext::offsetInFragmentedFlow(const RenderBox& box) const
{
    return m_offsetsInFragmentedFlow.getOptional(box);
}

void LocalFrameViewLayoutContext::setOffsetInFragmentedFlow(const RenderBox& box, LayoutUnit offset)
{
    m_offsetsInFragmentedFlow.set(box, offset);
}

void LocalFrameViewLayoutContext::clearOffsetInFragmentedFlow(const RenderBox& box)
{
    m_offsetsInFragmentedFlow.remove(box);
}

std::optional<std::optional<LayoutUnit>> LocalFrameViewLayoutContext::percentageBasisAtLastLayout(const RenderBlockFlow& box) const
{
    auto iterator = m_percentageBasesAtLastLayout.find(box);
    if (iterator == m_percentageBasesAtLastLayout.end())
        return std::nullopt;
    return iterator->value;
}

void LocalFrameViewLayoutContext::setPercentageBasisAtLastLayout(const RenderBlockFlow& box, std::optional<LayoutUnit> percentageBasis)
{
    m_percentageBasesAtLastLayout.set(box, percentageBasis);
}

void LocalFrameViewLayoutContext::setBoxFragments(const RenderBlockFlow& root, Vector<std::pair<CheckedRef<const RenderBox>, BoxFragments>>&& boxFragments, bool isColumnContent)
{
    // The ones of the boxes the root laid out last time go, and so do those of a root that is gone.
    if (!m_boxFragments.isEmptyIgnoringNullReferences()) {
        m_boxFragments.removeIf([&](auto& entry) {
            return !entry.value.root || entry.value.root.get() == &root;
        });
    }
    if (!m_multiColumnFlowsPaintingColumnsFromFragments.isEmptyIgnoringNullReferences())
        m_multiColumnFlowsPaintingColumnsFromFragments.remove(root);
    auto boxesPaintedByColumn = Vector<CheckedRef<const RenderBox>> { };
    for (auto& [box, fragments] : boxFragments) {
        if (fragments.clonesDecorations || fragments.monolithicBoxFragmentainerPosition)
            boxesPaintedByColumn.append(box);
        m_boxFragments.set(box.get(), RootBoxFragments { root, WTF::move(fragments) });
    }
    if (!isColumnContent || !root.isRenderMultiColumnFlow() || boxesPaintedByColumn.isEmpty())
        return;
    m_multiColumnFlowsPaintingColumnsFromFragments.add(root);
    for (auto& box : boxesPaintedByColumn) {
        for (CheckedPtr ancestor = box->parent(); ancestor && ancestor != &root; ancestor = ancestor->parent()) {
            CheckedPtr ancestorBox = dynamicDowncast<RenderBox>(*ancestor);
            if (!ancestorBox)
                continue;
            auto addResult = m_boxFragments.add(*ancestorBox, RootBoxFragments { root, { } });
            if (addResult.iterator->value.fragments.hasDescendantsPaintedByColumn)
                break;
            addResult.iterator->value.fragments.hasDescendantsPaintedByColumn = true;
        }
    }
}

bool LocalFrameViewLayoutContext::paintsColumnsFromFragments(const RenderBlockFlow& multiColumnFlow) const
{
    return !m_multiColumnFlowsPaintingColumnsFromFragments.isEmptyIgnoringNullReferences() && m_multiColumnFlowsPaintingColumnsFromFragments.contains(multiColumnFlow);
}

const LocalFrameViewLayoutContext::BoxFragments* LocalFrameViewLayoutContext::boxFragments(const RenderBox& box) const
{
    if (m_boxFragments.isEmptyIgnoringNullReferences())
        return nullptr;
    auto iterator = m_boxFragments.find(box);
    if (iterator == m_boxFragments.end() || !iterator->value.root)
        return nullptr;
    return &iterator->value.fragments;
}

#ifndef NDEBUG
void LocalFrameViewLayoutContext::checkLayoutState()
{
    ASSERT(layoutDeltaMatches(LayoutSize()));
    ASSERT(!m_paintOffsetCacheDisableCount);
}
#endif

const AnchorScrollAdjuster* LocalFrameViewLayoutContext::anchorScrollAdjusterFor(const RenderBox& anchored) const
{
    auto index = m_anchorScrollAdjusters.findIf([&](auto& item) {
        return item.anchored() == &anchored;
    });
    if (index == WTF::notFound)
        return { };
    return &m_anchorScrollAdjusters[index];
}

AnchorScrollAdjuster::Diff LocalFrameViewLayoutContext::registerAnchorScrollAdjuster(AnchorScrollAdjuster&& scrollAdjuster)
{
    auto index = m_anchorScrollAdjusters.findIf([&](auto& item) {
        return item.anchored() == scrollAdjuster.anchored();
    });

    bool recaptureDiffers = false;
    if (WTF::notFound == index) {
        m_anchorScrollAdjusters.append(WTF::move(scrollAdjuster));
        return AnchorScrollAdjuster::New;
    }

    recaptureDiffers = m_anchorScrollAdjusters[index].recaptureDiffers(scrollAdjuster);
    borrow(m_anchorScrollAdjusters)[index] = WTF::move(scrollAdjuster);
    return recaptureDiffers ? AnchorScrollAdjuster::SnapshotsDiffer : AnchorScrollAdjuster::SnapshotsMatch;
}

void LocalFrameViewLayoutContext::unregisterAnchorScrollAdjusterFor(const RenderBox& anchored, bool clearAnchorScrollAdjustment)
{
    m_anchorScrollAdjusters.removeFirstMatching([&](auto& item) {
        return item.anchored() == &anchored;
    });
    ASSERT(!m_anchorScrollAdjusters.containsIf([&](auto& item) {
        return item.anchored() == &anchored;
    }));

    if (CheckedPtr layer = anchored.layer()) {
        if (clearAnchorScrollAdjustment)
            layer->clearAnchorScrollAdjustment();
        else
            layer->setAnchorScrollAdjustment(LayoutSize { });
    }
}

void LocalFrameViewLayoutContext::invalidateAnchorDependenciesForScroller(const RenderBox& scroller)
{
    for (auto& adjuster : borrow(m_anchorScrollAdjusters))
        adjuster.invalidateForScroller(scroller);
}

void LocalFrameViewLayoutContext::removeScrollerFromAnchorScrollAdjusters(const RenderBox& scroller)
{
    if (!renderView() || renderView()->renderTreeBeingDestroyed())
        m_anchorScrollAdjusters.clear();
    else {
        // Collect the anchored boxes to unregister first: unregisterAnchorScrollAdjusterFor()
        // mutates m_anchorScrollAdjusters, which would invalidate this iteration.
        Vector<CheckedPtr<RenderBox>> anchoredToUnregister;
        for (auto& adjuster : borrow(m_anchorScrollAdjusters)) {
            if (adjuster.invalidateForScroller(scroller))
                anchoredToUnregister.append(adjuster.anchored());
        }
        for (auto& anchored : borrow(anchoredToUnregister))
            unregisterAnchorScrollAdjusterFor(*anchored);
    }
}

LocalFrame& LocalFrameViewLayoutContext::frame() const
{
    return view().frame();
}

LocalFrameView& LocalFrameViewLayoutContext::view() const
{
    return m_frameView.get();
}

RenderView* LocalFrameViewLayoutContext::renderView() const
{
    return view().renderView();
}

Document* LocalFrameViewLayoutContext::document() const
{
    return frame().document();
}

ListItemOutsideMarkerScope::ListItemOutsideMarkerScope(LocalFrameViewLayoutContext& layoutContext, RenderListItem& listItem)
    : m_layoutContext(layoutContext)
{
    // Nested list items lay out inside their ancestor's layout, so this is a stack: an ancestor stays in it while
    // its descendant list item lays out, because the line that descendant produces may well be the ancestor's
    // first formatted line too, and then it has to align both markers.
    layoutContext.m_listItemsWithOutsideMarker.append(listItem);
}

ListItemOutsideMarkerScope::ListItemOutsideMarkerScope(LocalFrameViewLayoutContext& layoutContext, const Vector<CheckedRef<RenderListItem>>& listItems)
    : m_layoutContext(layoutContext)
    , m_count(listItems.size())
{
    for (auto& listItem : listItems)
        layoutContext.m_listItemsWithOutsideMarker.append(listItem.get());
}

ListItemOutsideMarkerScope::~ListItemOutsideMarkerScope()
{
    for (size_t index = 0; index < m_count; ++index)
        m_layoutContext->m_listItemsWithOutsideMarker.removeLast();
}

} // namespace WebCore
