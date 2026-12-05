/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2007 David Smith (catfish.man@gmail.com)
 * Copyright (C) 2003-2024 Apple Inc. All rights reserved.
 * Copyright (C) Research In Motion Limited 2010. All rights reserved.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 */

#include "config.h"
#include "RenderTreeBuilderMultiColumn.h"

#include "RenderBlockFlow.h"
#include "RenderChildIterator.h"
#include "RenderElementInlines.h"
#include "RenderListItem.h"
#include "RenderMultiColumnFlow.h"
#include "RenderMultiColumnSet.h"
#include "RenderMultiColumnSpannerPlaceholder.h"
#include "RenderObjectInlines.h"
#include "RenderTextControl.h"
#include "RenderTreeBuilder.h"
#include "RenderTreeBuilderBlock.h"
#include "RenderTreePosition.h"
#include "RenderView.h"
#include "StyleComputedStyle+GettersInlines.h"
#include <wtf/SetForScope.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

static bool gRestoringColumnSpannersForContainer = false;
static bool gShiftingSpanner = false;

WTF_MAKE_TZONE_ALLOCATED_IMPL(RenderTreeBuilder::MultiColumn);

static CheckedPtr<RenderMultiColumnSet> findSetRendering(const RenderMultiColumnFlow& fragmentedFlow, const RenderObject& renderer)
{
    // Find the set inside which the specified renderer would be rendered.
    for (CheckedPtr multicolSet = fragmentedFlow.firstMultiColumnSet(); multicolSet; multicolSet = multicolSet->nextSiblingMultiColumnSet()) {
        if (multicolSet->containsRendererInFragmentedFlow(renderer))
            return multicolSet;
    }
    return nullptr;
}

NODELETE static RenderObject* spannerPlacehoderCandidate(const RenderObject& renderer, const RenderMultiColumnFlow& stayWithin)
{
    // Spanner candidate is a next sibling/ancestor's next child within the flow thread and
    // it is in the same inflow/out-of-flow layout context.
    if (renderer.isOutOfFlowPositioned())
        return nullptr;

    ASSERT(renderer.isDescendantOf(&stayWithin));
    auto* current = &renderer;
    while (true) {
        // Skip to the first in-flow sibling.
        auto* nextSibling = current->nextSibling();
        while (nextSibling && nextSibling->isOutOfFlowPositioned())
            nextSibling = nextSibling->nextSibling();
        if (nextSibling)
            return nextSibling;
        // No sibling candidate, jump to the parent and check its siblings.
        current = current->parent();
        if (!current || current == &stayWithin || current->isOutOfFlowPositioned())
            return nullptr;
    }
    return nullptr;
}

static bool isValidColumnSpanner(const RenderMultiColumnFlow& fragmentedFlow, const RenderObject& descendant)
{
    // We assume that we're inside the flow thread. This function is not to be called otherwise.
    ASSERT(descendant.isDescendantOf(&fragmentedFlow));
    // First make sure that the renderer itself has the right properties for becoming a spanner.
    auto* descendantBox = dynamicDowncast<RenderBox>(descendant);
    if (!descendantBox)
        return false;

    if (descendantBox->isFloatingOrOutOfFlowPositioned())
        return false;

    if (!descendantBox->isBlockLevelBox())
        return false;

    if (descendantBox->style().columnSpan() != ColumnSpan::All)
        return false;

    if (descendantBox->isLegend())
        return false;

    CheckedPtr parent = descendantBox->parent();
    if (!is<RenderBlockFlow>(parent) && !(parent && parent->isInlineBox()))
        return false;

    // We need to have the flow thread as the containing block. A spanner cannot break out of the flow thread.
    if (descendantBox->enclosingFragmentedFlow() != &fragmentedFlow)
        return false;

    // This looks like a spanner, but if we're inside something unbreakable, it's not to be treated as one.
    for (CheckedPtr<RenderBoxModelObject> ancestor = descendantBox->containingBlock(); ancestor; ancestor = ancestor->containingBlock()) {
        if (is<RenderView>(*ancestor))
            return false;
        if (ancestor->isLegend())
            return false;
        if (is<RenderTextControl>(*ancestor))
            return false;
        if (is<RenderFragmentedFlow>(*ancestor)) {
            // Don't allow any intervening non-multicol fragmentation contexts. The spec doesn't say
            // anything about disallowing this, but it's just going to be too complicated to
            // implement (not to mention specify behavior).
            return ancestor == &fragmentedFlow;
        }
        // It spans "the nearest multicol ancestor in the same block formatting context" (css-multicol-1 §6.1).
        if (CheckedPtr block = dynamicDowncast<RenderBlock>(*ancestor); block && block->createsNewFormattingContext())
            return false;
        if (CheckedPtr blockFlowAncestor = dynamicDowncast<RenderBlockFlow>(*ancestor)) {
            if (blockFlowAncestor->willCreateColumns()) {
                // This ancestor (descendent of the fragmentedFlow) will create columns later. The spanner belongs to it.
                return false;
            }
            if (blockFlowAncestor->multiColumnFlow()) {
                // While this ancestor (descendent of the fragmentedFlow) has a fragmented flow context, this context is being destroyed.
                // However the spanner still belongs to it (will most likely be moved to the parent fragmented context as the next step).
                return false;
            }
        }
        ASSERT(ancestor->style().columnSpan() != ColumnSpan::All || !isValidColumnSpanner(fragmentedFlow, *ancestor));
        // Inline boxes split across columns.
        if (CheckedPtr box = dynamicDowncast<RenderBox>(*ancestor); box && box->isUnsplittableForPagination())
            return false;
    }
    ASSERT_NOT_REACHED();
    return false;
}

RenderTreeBuilder::MultiColumn::MultiColumn(RenderTreeBuilder& builder)
    : m_builder(builder)
{
}

void RenderTreeBuilder::MultiColumn::updateAfterDescendants(RenderBlockFlow& flow)
{
    bool needsFragmentedFlow = flow.requiresFragmentedFlow();
    bool hasFragmentedFlow = flow.multiColumnFlow();

    if (!hasFragmentedFlow && needsFragmentedFlow) {
        createFragmentedFlow(flow);
        return;
    }
    if (hasFragmentedFlow && !needsFragmentedFlow) {
        destroyFragmentedFlow(flow);
        return;
    }
}

RenderObject* RenderTreeBuilder::MultiColumn::resolveMovedChild(RenderFragmentedFlow& enclosingFragmentedFlow, RenderObject* beforeChild)
{
    if (!beforeChild)
        return nullptr;

    auto* beforeChildRenderBox = dynamicDowncast<RenderBox>(*beforeChild);
    if (!beforeChildRenderBox)
        return beforeChild;

    auto* renderMultiColumnFlow = dynamicDowncast<RenderMultiColumnFlow>(enclosingFragmentedFlow);
    if (!renderMultiColumnFlow)
        return beforeChild;

    // We only need to resolve for column spanners.
    if (beforeChild->style().columnSpan() != ColumnSpan::All)
        return beforeChild;

    // The renderer for the actual DOM node that establishes a spanner is moved from its original
    // location in the render tree to becoming a sibling of the column sets. In other words, it's
    // moved out from the flow thread (and becomes a sibling of it). When we for instance want to
    // create and insert a renderer for the sibling node immediately preceding the spanner, we need
    // to map that spanner renderer to the spanner's placeholder, which is where the new inserted
    // renderer belongs.
    if (auto* placeholder = renderMultiColumnFlow->findColumnSpannerPlaceholder(*beforeChildRenderBox))
        return placeholder;

    // This is an invalid spanner, or its placeholder hasn't been created yet. This happens when
    // moving an entire subtree into the flow thread, when we are processing the insertion of this
    // spanner's preceding sibling, and we obviously haven't got as far as processing this spanner
    // yet.
    return beforeChild;
}

void RenderTreeBuilder::MultiColumn::restoreColumnSpannersForContainer(RenderMultiColumnFlow& multiColumnFlow, const RenderElement& container)
{
    auto& spanners = multiColumnFlow.spannerMap();
    Vector<RenderMultiColumnSpannerPlaceholder*> placeholdersToRestore;
    for (auto spannerAndPlaceholder : spanners) {
        auto& placeholder = spannerAndPlaceholder.value;
        if (!placeholder || !placeholder->isDescendantOf(&container))
            continue;
        placeholdersToRestore.append(placeholder.get());
    }
    for (CheckedPtr placeholder : placeholdersToRestore) {
        CheckedPtr spanner = placeholder->spanner();
        if (!spanner) {
            ASSERT_NOT_REACHED();
            continue;
        }
        // Move the spanner back to its original position, before the renderer of what follows it in the DOM.
        CheckedRef spannerOriginalParent = *placeholder->parent();
        // Detaching the spanner takes care of removing the placeholder (and merges the RenderMultiColumnSets).
        placeholder = nullptr;
        auto spannerToReInsert = m_builder.detach(*protect(spanner->parent()), *spanner, WillBeDestroyed::No);
        auto restoreColumnSpannersScope = SetForScope { gRestoringColumnSpannersForContainer, true };
        CheckedPtr element = spannerToReInsert->node();
        auto* beforeChild = element ? RenderTreePosition { spannerOriginalParent }.nextSiblingRenderer(*element) : nullptr;
        m_builder.attach(spannerOriginalParent, WTF::move(spannerToReInsert), beforeChild);
    }
}

void RenderTreeBuilder::MultiColumn::multiColumnDescendantInserted(RenderMultiColumnFlow& flow, RenderObject& newDescendant)
{
    if (gShiftingSpanner || gRestoringColumnSpannersForContainer || newDescendant.isRenderFragmentedFlow())
        return;

    auto* subtreeRoot = &newDescendant;
    CheckedPtr descendant = subtreeRoot;
    while (descendant) {
        // Skip nested multicolumn flows.
        if (is<RenderMultiColumnFlow>(*descendant)) {
            descendant = descendant->nextSibling();
            continue;
        }
        if (CheckedPtr placeholder = dynamicDowncast<RenderMultiColumnSpannerPlaceholder>(*descendant)) {
            // A spanner's placeholder has been inserted. The actual spanner renderer is moved from
            // where it would otherwise occur (if it weren't a spanner) to becoming a sibling of the
            // column sets.
            ASSERT(!flow.spannerMap().get(*placeholder->spanner()));
            flow.spannerMap().add(*protect(placeholder->spanner()), placeholder.get());
            ASSERT(!placeholder->firstChild()); // There should be no children here, but if there are, we ought to skip them.
        } else
            descendant = processPossibleSpannerDescendant(flow, subtreeRoot, *descendant);
        if (descendant)
            descendant = descendant->nextInPreOrder(subtreeRoot);
    }
}

void RenderTreeBuilder::MultiColumn::multiColumnRelativeWillBeRemoved(RenderMultiColumnFlow& flow, RenderObject& relative, RenderTreeBuilder::CanCollapseAnonymousBlock canCollapseAnonymousBlock)
{
    flow.invalidateFragments();
    if (auto* placeholder = dynamicDowncast<RenderMultiColumnSpannerPlaceholder>(relative)) {
        // Remove the map entry for this spanner, but leave the actual spanner renderer alone. Also
        // keep the reference to the spanner, since the placeholder may be about to be re-inserted
        // in the tree.
        ASSERT(relative.isDescendantOf(&flow));
        flow.spannerMap().remove(*protect(placeholder->spanner()));
        return;
    }
    if (relative.style().columnSpan() == ColumnSpan::All) {
        if (relative.parent() != flow.parent())
            return; // not a valid spanner.

        handleSpannerRemoval(flow, relative, canCollapseAnonymousBlock);
    }
    // Note that we might end up with empty column sets if all column content is removed. That's no
    // big deal though (and locating them would be expensive), and they will be found and re-used if
    // content is added again later.
}

RenderObject* RenderTreeBuilder::MultiColumn::adjustBeforeChildForMultiColumnSpannerIfNeeded(RenderObject& beforeChild)
{
    auto* beforeChildBox = dynamicDowncast<RenderBox>(beforeChild);
    if (!beforeChildBox)
        return &beforeChild;

    auto* nextSibling = beforeChildBox->nextSibling();
    if (!nextSibling)
        return &beforeChild;

    auto* renderMultiColumnSet = dynamicDowncast<RenderMultiColumnSet>(*nextSibling);
    if (!renderMultiColumnSet)
        return &beforeChild;

    auto* multiColumnFlow = renderMultiColumnSet->multiColumnFlow();
    if (!multiColumnFlow)
        return &beforeChild;

    return multiColumnFlow->findColumnSpannerPlaceholder(*beforeChildBox);
}

void RenderTreeBuilder::MultiColumn::createFragmentedFlow(RenderBlockFlow& flow)
{
    flow.setChildrenInline(false); // Do this to avoid wrapping inline children that are just going to move into the flow thread.
    flow.invalidateLineLayout(RenderBlockFlow::InvalidationReason::InternalMove);
    // If this soon-to-be multicolumn flow is already part of a multicolumn context, we need to move back the descendant spanners
    // to their original position before moving subtrees around.
    if (CheckedPtr enclosingflow = dynamicDowncast<RenderMultiColumnFlow>(flow.enclosingFragmentedFlow()))
        restoreColumnSpannersForContainer(*enclosingflow, flow);

    auto fragmentedFlowStyle = Style::ComputedStyle::createAnonymousStyleWithDisplay(protect(flow.style()), Style::DisplayType::BlockFlow);
    auto newFragmentedFlow = WebCore::createRenderer<RenderMultiColumnFlow>(protect(flow.document()), WTF::move(fragmentedFlowStyle));
    newFragmentedFlow->initializeStyle();
    CheckedRef fragmentedFlow = *newFragmentedFlow;
    m_builder.blockBuilder().attach(flow, WTF::move(newFragmentedFlow), nullptr);

    // Reparent children preceding the fragmented flow into the fragmented flow, all but the outside marker: it takes no
    // part in multi-column layout, and the list item positions it against its first formatted line afterwards, which it
    // can only do while the marker is its own child.
    CheckedPtr listItem = dynamicDowncast<RenderListItem>(flow);
    CheckedPtr marker = listItem ? listItem->outsideMarker() : nullptr;
    if (marker)
        m_builder.moveChildren(flow, fragmentedFlow, protect(flow.firstChild()), marker.get(), RenderTreeBuilder::NormalizeAfterInsertion::Yes);
    m_builder.moveChildren(flow, fragmentedFlow, protect(marker ? marker->nextSibling() : flow.firstChild()), fragmentedFlow.ptr(), RenderTreeBuilder::NormalizeAfterInsertion::Yes);
    if (flow.isFieldset()) {
        // Keep legends out of the flow thread.
        for (CheckedRef box : childrenOfType<RenderBox>(fragmentedFlow.get())) {
            if (box->isLegend())
                m_builder.move(fragmentedFlow, flow, box, RenderTreeBuilder::NormalizeAfterInsertion::Yes);
        }
    }

    flow.setMultiColumnFlow(fragmentedFlow);
}

void RenderTreeBuilder::MultiColumn::destroyFragmentedFlow(RenderBlockFlow& flow)
{
    CheckedPtr multiColumnFlow = flow.multiColumnFlow();
    multiColumnFlow->invalidateLineLayout(RenderBlockFlow::InvalidationReason::InternalMove);

    // Move spanners back to their original DOM position in the tree, and destroy the placeholders.
    auto& spanners = multiColumnFlow->spannerMap();
    Vector<RenderMultiColumnSpannerPlaceholder*> placeholdersToDelete;
    for (auto spannerAndPlaceholder : spanners)
        placeholdersToDelete.append(spannerAndPlaceholder.value.get());
    Vector<std::pair<RenderElement*, RenderPtr<RenderObject>>> parentAndSpannerList;
    for (CheckedPtr placeholder : placeholdersToDelete) {
        CheckedPtr spannerOriginalParent = placeholder->parent();
        if (spannerOriginalParent == multiColumnFlow)
            spannerOriginalParent = &flow;
        // Detaching the spanner takes care of removing the placeholder (and merges the RenderMultiColumnSets).
        CheckedPtr spanner = placeholder->spanner();
        placeholder = nullptr;
        parentAndSpannerList.append(std::make_pair(spannerOriginalParent.get(), m_builder.detach(*protect(spanner->parent()), *spanner, WillBeDestroyed::No, CanCollapseAnonymousBlock::No)));
    }
    while (multiColumnFlow->firstMultiColumnSet()) {
        // destroy() deletes the renderer, so it cannot be protected.
        SUPPRESS_UNCHECKED_ARG m_builder.destroy(*multiColumnFlow->firstMultiColumnSet());
    }

    flow.clearMultiColumnFlow();
    auto hasInitialBlockChild = [&] {
        if (!flow.isFieldset())
            return false;
        // We don't move the legend under the multicolumn flow (see MultiColumn::createFragmentedFlow), so when the multicolumn context is destroyed
        // the fieldset already has a legend block level box.
        for (auto& box : childrenOfType<RenderBox>(flow)) {
            if (box.isLegend())
                return true;
        }
        return false;
    }();
    flow.setChildrenInline(!hasInitialBlockChild);
    m_builder.moveAllChildren(*multiColumnFlow, flow, RenderTreeBuilder::NormalizeAfterInsertion::Yes);
    WeakPtr multiColumnFlowToDestroy = multiColumnFlow.get();
    multiColumnFlow = nullptr;
    // destroy() deletes the renderer, so it cannot be protected.
    SUPPRESS_UNCHECKED_ARG m_builder.destroy(*multiColumnFlowToDestroy);
    for (auto& parentAndSpanner : parentAndSpannerList)
        m_builder.attach(*protect(parentAndSpanner.first), WTF::move(parentAndSpanner.second));
}

CheckedPtr<RenderObject> RenderTreeBuilder::MultiColumn::processPossibleSpannerDescendant(RenderMultiColumnFlow& flow, RenderObject*& subtreeRoot, RenderObject& descendant)
{
    CheckedPtr multicolContainer = flow.multiColumnBlockFlow();
    CheckedPtr nextRendererInFragmentedFlow = spannerPlacehoderCandidate(descendant, flow);
    CheckedPtr<RenderObject> insertBeforeMulticolChild;
    CheckedPtr<RenderObject> nextDescendant = &descendant;

    if (!multicolContainer)
        return nullptr;

    if (isValidColumnSpanner(flow, descendant)) {
        // This is a spanner (column-span:all). Such renderers are moved from where they would
        // otherwise occur in the render tree to becoming a direct child of the multicol container,
        // so that they live among the column sets. This simplifies the layout implementation, and
        // basically just relies on regular block layout done by the RenderBlockFlow that
        // establishes the multicol container.
        CheckedPtr container = descendant.parent();
        CheckedPtr<RenderMultiColumnSet> setToSplit;
        if (nextRendererInFragmentedFlow) {
            setToSplit = findSetRendering(flow, descendant);
            if (setToSplit) {
                setToSplit->setNeedsLayout();
                insertBeforeMulticolChild = setToSplit->nextSibling();
            }
        }
        // Moving a spanner's renderer so that it becomes a sibling of the column sets requires us
        // to insert an anonymous placeholder in the tree where the spanner's renderer otherwise
        // would have been. This is needed for a two reasons: We need a way of separating inline
        // content before and after the spanner, so that it becomes separate line boxes. Secondly,
        // this placeholder serves as a break point for column sets, so that, when encountered, we
        // end flowing one column set and move to the next one.
        auto newPlaceholder = RenderMultiColumnSpannerPlaceholder::createAnonymous(flow, downcast<RenderBox>(descendant), protect(container->style()));
        CheckedRef placeholder = *newPlaceholder;
        m_builder.attach(*container, WTF::move(newPlaceholder), protect(descendant.nextSibling()));
        auto takenDescendant = m_builder.detach(*container, descendant, WillBeDestroyed::No);

        // This is a guard to stop an ancestor flow thread from processing the spanner.
        auto shiftingSpannerScope = SetForScope { gShiftingSpanner, true };
        m_builder.blockBuilder().attach(*multicolContainer, WTF::move(takenDescendant), insertBeforeMulticolChild);

        // The spanner has now been moved out from the flow thread, but we don't want to
        // examine its children anyway. They are all part of the spanner and shouldn't trigger
        // creation of column sets or anything like that. Continue at its original position in
        // the tree, i.e. where the placeholder was just put.
        if (subtreeRoot == &descendant)
            subtreeRoot = placeholder.ptr();
        nextDescendant = placeholder.ptr();
    } else {
        // This is regular multicol content, i.e. not part of a spanner.
        if (auto* placeholder = dynamicDowncast<RenderMultiColumnSpannerPlaceholder>(nextRendererInFragmentedFlow)) {
            // Inserted right before a spanner. Is there a set for us there?
            if (RenderObject* previous = placeholder->spanner()->previousSibling()) {
                if (is<RenderMultiColumnSet>(*previous))
                    return nextDescendant; // There's already a set there. Nothing to do.
            }
            insertBeforeMulticolChild = placeholder->spanner();
        } else if (RenderMultiColumnSet* lastSet = flow.lastMultiColumnSet()) {
            // This child is not an immediate predecessor of a spanner, which means that if this
            // child precedes a spanner at all, there has to be a column set created for us there
            // already. If it doesn't precede any spanner at all, on the other hand, we need a
            // column set at the end of the multicol container. We don't really check here if the
            // child inserted precedes any spanner or not (as that's an expensive operation). Just
            // make sure we have a column set at the end. It's no big deal if it remains unused.

            // Legends are siblings of RenderMultiColumnSets not because they are spanners, but because they don't participate in multi-column context.
            auto hasMultiColumnSet = !lastSet->nextSibling() || lastSet->nextSibling()->isLegend();
            if (hasMultiColumnSet)
                return nextDescendant;
        }
    }
    // Need to create a new column set when there's no set already created. We also always insert
    // another column set after a spanner. Even if it turns out that there are no renderers
    // following the spanner, there may be bottom margins there, which take up space.
    auto setStyle = Style::ComputedStyle::createAnonymousStyleWithDisplay(protect(multicolContainer->style()), Style::DisplayType::BlockFlow);
    auto newSet = createRenderer<RenderMultiColumnSet>(flow, WTF::move(setStyle));
    newSet->initializeStyle();
    CheckedRef set = *newSet;
    m_builder.blockBuilder().attach(*multicolContainer, WTF::move(newSet), insertBeforeMulticolChild);
    flow.invalidateFragments();

    // We cannot handle immediate column set siblings at the moment (and there's no need for
    // it, either). There has to be at least one spanner separating them.
    ASSERT_UNUSED(set, !RenderMultiColumnFlow::previousColumnSetOrSpannerSiblingOf(set.ptr())
        || !RenderMultiColumnFlow::previousColumnSetOrSpannerSiblingOf(set.ptr())->isRenderMultiColumnSet());
    ASSERT(!RenderMultiColumnFlow::nextColumnSetOrSpannerSiblingOf(set.ptr())
        || !RenderMultiColumnFlow::nextColumnSetOrSpannerSiblingOf(set.ptr())->isRenderMultiColumnSet());

    return nextDescendant;
}

void RenderTreeBuilder::MultiColumn::handleSpannerRemoval(RenderMultiColumnFlow& flow, RenderObject& spanner, RenderTreeBuilder::CanCollapseAnonymousBlock canCollapseAnonymousBlock)
{
    // The placeholder may already have been removed, but if it hasn't, do so now.
    if (auto placeholder = flow.spannerMap().take(downcast<RenderBox>(spanner)))
        // The renderer is destroyed by this call, so it cannot be protected.
        SUPPRESS_UNCHECKED_ARG m_builder.destroy(*placeholder, canCollapseAnonymousBlock);

    if (CheckedPtr next = spanner.nextSibling()) {
        if (CheckedPtr previous = spanner.previousSibling()) {
            if (previous->isRenderMultiColumnSet() && next->isRenderMultiColumnSet()) {
                // Merge two sets that no longer will be separated by a spanner.
                next = nullptr;
                // destroy() deletes the renderer, so it cannot be protected.
                SUPPRESS_UNCHECKED_ARG m_builder.destroy(*spanner.nextSibling());
                previous->setNeedsLayout();
            }
        }
    }
}

} // namespace WebCore
