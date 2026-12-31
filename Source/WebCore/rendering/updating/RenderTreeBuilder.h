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

#pragma once

#include "RenderTreePosition.h"
#include "RenderWidget.h"
#include <wtf/WeakHashSet.h>

namespace WebCore {

class RenderGrid;
class RenderListItem;
class RenderTreeUpdater;

class RenderTreeBuilder {
public:
    RenderTreeBuilder(RenderView&);
    ~RenderTreeBuilder();

    // This avoids having to convert all sites that need RenderTreeBuilder in one go.
    // FIXME: Remove.
    static RenderTreeBuilder* current() { return s_current; }

    NODELETE const RenderView& view() const;

    NODELETE static bool isRebuildRootForChildren(const RenderElement&);

    void attach(RenderElement& parent, RenderPtr<RenderObject>, RenderObject* beforeChild = nullptr);

    enum class IsInternalMove : bool { No, Yes };
    enum class WillBeDestroyed : bool { No, Yes };
    enum class CanCollapseAnonymousBlock : bool { No, Yes };
    [[nodiscard]] RenderPtr<RenderObject> detach(RenderElement&, RenderObject&, WillBeDestroyed, CanCollapseAnonymousBlock = CanCollapseAnonymousBlock::Yes);

    enum class TearDownType : uint8_t {
        Root,                          // destroy root renderer
        SubtreeWithRootStillAttached,  // subtree teardown when renderers are still attached to the tree (common case)
        SubtreeWithRootAlreadyDetached // subtree teardown when destroy root gets detached first followed by destroying renderers (e.g. pseudo subtree)
    };
    void destroy(RenderObject& renderer, CanCollapseAnonymousBlock = CanCollapseAnonymousBlock::Yes);

    // NormalizeAfterInsertion::Yes ensures that the destination subtree is consistent after the insertion (anonymous wrappers etc).
    enum class NormalizeAfterInsertion : bool { No, Yes };
    void move(RenderBoxModelObject& from, RenderBoxModelObject& to, RenderObject& child, NormalizeAfterInsertion);

    void updateAfterDescendants(RenderElement&);
    void destroyAndCleanUpAnonymousWrappers(RenderObject& child, const RenderElement* destroyRoot);
    void normalizeTreeAfterStyleChange(RenderElement&, Style::ComputedStyle& oldStyle);

    // Fills in what the marker registration below collected. Called from RenderTreeUpdater::GeneratedContent.
    void updateListMarkerContents();

private:
    // Collected while the tree is being built: a marker's text is made of its list item's list-item counter value,
    // which is only settled once the tree is done changing.
    void addListItemNeedingMarkerUpdate(RenderListItem&);

    static void markBoxForRelayoutAfterSplit(RenderBoxModelObject&);

    void attachInternal(RenderElement& parent, RenderPtr<RenderObject>, RenderObject* beforeChild);

    void childFlowStateChangesAndAffectsParentBlock(RenderElement& child);
    void childFlowStateChangesAndNoLongerAffectsParentBlock(RenderElement& child);
    void attachToRenderGrid(RenderGrid& parent, RenderPtr<RenderObject> child, RenderObject* beforeChild = nullptr);
    void attachToRenderElement(RenderElement& parent, RenderPtr<RenderObject> child, RenderObject* beforeChild = nullptr);
    void attachToRenderElementInternal(RenderElement& parent, RenderPtr<RenderObject> child, RenderObject* beforeChild = nullptr);

    [[nodiscard]] RenderPtr<RenderObject> detachFromRenderElement(RenderElement& parent, RenderObject& child, WillBeDestroyed);
    [[nodiscard]] RenderPtr<RenderObject> detachFromRenderGrid(RenderGrid& parent, RenderObject& child, WillBeDestroyed);

    void move(RenderBoxModelObject& from, RenderBoxModelObject& to, RenderObject& child, RenderObject* beforeChild, NormalizeAfterInsertion);
    // Move all of the kids from |startChild| up to but excluding |endChild|. 0 can be passed as the |endChild| to denote
    // that all the kids from |startChild| onwards should be moved.
    void moveChildren(RenderBoxModelObject& from, RenderBoxModelObject& to, RenderObject* startChild, RenderObject* endChild, NormalizeAfterInsertion);
    void moveChildren(RenderBoxModelObject& from, RenderBoxModelObject& to, RenderObject* startChild, RenderObject* endChild, RenderObject* beforeChild, NormalizeAfterInsertion);
    void moveAllChildrenIncludingFloats(RenderBlock& from, RenderBlock& toBlock, RenderTreeBuilder::NormalizeAfterInsertion);
    void moveAllChildren(RenderBoxModelObject& from, RenderBoxModelObject& to, NormalizeAfterInsertion);
    void moveAllChildren(RenderBoxModelObject& from, RenderBoxModelObject& to, RenderObject* beforeChild, NormalizeAfterInsertion);

    void removePlacedFloats(RenderBlock&);

    CheckedPtr<RenderObject> splitAnonymousBoxesAroundChild(RenderBoxModelObject& parent, RenderObject& originalBeforeChild);
    void createAnonymousWrappersForInlineContent(RenderBlock& parent, RenderObject* insertionPoint = nullptr);
    // Moves the siblings from |firstChild| to |lastChild| into |anonymousBlock|, or into a new anonymous block in front of them.
    void moveToAnonymousBlock(RenderBlock& parent, RenderObject& firstChild, RenderObject& lastChild, RenderBlock* anonymousBlock = nullptr);
    // Moves an inline child of a block with block-level children, with the floating and out-of-flow siblings after it, into the anonymous block in front of it, or into a new one.
    void moveInlineChildToAnonymousBlock(RenderBlock& parent, RenderObject& child);
    void removeAnonymousWrappersForInlineChildrenIfNeeded(RenderElement& parent);

    void reportVisuallyNonEmptyContent(const RenderElement& parent, const RenderObject& child);

    static RenderPtr<RenderBox> createAnonymousBoxWithSameTypeAndWithStyle(const RenderBox&, const Style::ComputedStyle&);

    class FirstLetter;
    class List;
    class MultiColumn;
    class Table;
    class Ruby;
    class FormControls;
    class Block;
    class BlockFlow;
    class Canvas;
    class Inline;
    class SVG;
#if ENABLE(MATHML)
    class MathML;
#endif

    FirstLetter& firstLetterBuilder() LIFETIME_BOUND { return m_firstLetterBuilder; }
    List& listBuilder() LIFETIME_BOUND { return m_listBuilder; }
    MultiColumn& multiColumnBuilder() LIFETIME_BOUND { return m_multiColumnBuilder; }
    Table& tableBuilder() LIFETIME_BOUND { return m_tableBuilder; }
    Ruby& rubyBuilder() LIFETIME_BOUND { return m_rubyBuilder; }
    FormControls& formControlsBuilder() LIFETIME_BOUND { return m_formControlsBuilder; }
    Block& blockBuilder() LIFETIME_BOUND { return m_blockBuilder; }
    BlockFlow& blockFlowBuilder() LIFETIME_BOUND { return m_blockFlowBuilder; }
    Inline& inlineBuilder() LIFETIME_BOUND { return m_inlineBuilder; }
    SVG& svgBuilder() LIFETIME_BOUND { return m_svgBuilder; }
    Canvas& canvasBuilder() LIFETIME_BOUND { return m_canvasBuilder; }
#if ENABLE(MATHML)
    MathML& mathMLBuilder() LIFETIME_BOUND { return m_mathMLBuilder; }
#endif

    WidgetHierarchyUpdatesSuspensionScope m_widgetHierarchyUpdatesSuspensionScope;
    const CheckedRef<RenderView> m_view;
    SingleThreadWeakHashSet<RenderListItem> m_listItemsNeedingMarkerUpdate;
    RenderTreeBuilder* m_previous { nullptr };
    static RenderTreeBuilder* s_current;

    const UniqueRef<FirstLetter> m_firstLetterBuilder;
    const UniqueRef<List> m_listBuilder;
    const UniqueRef<MultiColumn> m_multiColumnBuilder;
    const UniqueRef<Table> m_tableBuilder;
    const UniqueRef<Ruby> m_rubyBuilder;
    const UniqueRef<FormControls> m_formControlsBuilder;
    const UniqueRef<Block> m_blockBuilder;
    const UniqueRef<BlockFlow> m_blockFlowBuilder;
    const UniqueRef<Inline> m_inlineBuilder;
    const UniqueRef<SVG> m_svgBuilder;
    const UniqueRef<Canvas> m_canvasBuilder;
#if ENABLE(MATHML)
    const UniqueRef<MathML> m_mathMLBuilder;
#endif
    IsInternalMove m_internalMovesType { IsInternalMove::No };
    TearDownType m_tearDownType { TearDownType::Root };
    CheckedPtr<const RenderElement> m_subtreeDestroyRoot;
    SingleThreadWeakPtr<const RenderObject> m_anonymousDestroyRoot;
};

}
