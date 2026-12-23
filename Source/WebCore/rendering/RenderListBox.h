/*
 * This file is part of the select element renderer in WebCore.
 *
 * Copyright (C) 2006-2024 Apple Inc. All rights reserved.
 * Copyright (C) 2014 Google Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer. 
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution. 
 * 3.  Neither the name of Apple Inc. ("Apple") nor the names of
 *     its contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission. 
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE AND ITS CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include "Color.h"
#include "GCWeak.h"
#include "RenderBlockFlow.h"
#include "ScrollableArea.h"
#include "StyleTextAlign.h"

namespace WebCore {

class HTMLElement;
class HTMLOptGroupElement;
class HTMLOptionElement;
class HTMLSelectElement;

namespace Paint {
class FormControlHitTester;
class FormControlPainter;
}

class RenderListBox final : public RenderBlockFlow, public ScrollableArea {
    WTF_MAKE_TZONE_ALLOCATED(RenderListBox);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(RenderListBox);
    friend class Paint::FormControlHitTester;
    friend class Paint::FormControlPainter;
    friend class RenderTreeUpdater;
    friend class StyleChangeInvalidation;
public:
    // An option, group label or separator of the <select>.
    struct Item {
        enum class Kind : uint8_t { Option, GroupLabel, Separator };

        GCWeak<HTMLElement, WeakPtrImplWithEventTargetData> element;
        String label;
        Kind kind { Kind::Separator };
        bool isSelected { false };
        bool isDisabled { false };
        // The item of the label of the group of an option.
        std::optional<size_t> groupLabelIndex;

        // From the style of the item.
        bool hasStyle { false };
        bool isHidden { false };
        Color color;
        Color backgroundColor;
        WritingMode writingMode;
        bool hasBidiOverride { false };
        Style::TextAlign textAlign { Style::TextAlign::Start };

        bool operator==(const Item&) const = default;
    };

    // The state of the <select> that the list box shows. RenderTreeUpdater transfers it.
    struct SelectState {
        Vector<Item> items;
        unsigned size { 0 };
        bool allowsNonContiguousSelection { false };
        bool isDisabled { false };
        bool isFocused { false };
        int activeSelectionStartIndex { -1 };
        int activeSelectionEndIndex { -1 };

        bool operator==(const SelectState&) const = default;
    };

    const SelectState& selectState() const LIFETIME_BOUND { return m_selectState; }
#if ASSERT_ENABLED
    // Whether the state matches the <select>, unless an update is pending.
    bool selectStateIsCurrent() const;
#endif

    RenderListBox(HTMLSelectElement&, UniqueRef<Style::ComputedStyle>&&);
    virtual ~RenderListBox();

    // CheckedPtr interface
    uint32_t checkedPtrCount() const final { return RenderBlockFlow::checkedPtrCount(); }
    uint32_t checkedPtrCountWithoutThreadCheck() const final { return RenderBlockFlow::checkedPtrCountWithoutThreadCheck(); }
    void incrementCheckedPtrCount() const final { RenderBlockFlow::incrementCheckedPtrCount(); }
    void decrementCheckedPtrCount() const final { RenderBlockFlow::decrementCheckedPtrCount(); }
    void setDidBeginCheckedPtrDeletion() final { RenderBlockFlow::setDidBeginCheckedPtrDeletion(); }

    NODELETE HTMLSelectElement& selectElement() const;

    void selectionChanged();

    int listIndexAtOffset(const LayoutSize&) const;
    LayoutRect itemBoundingBoxRect(const LayoutPoint&, int index) const;

    std::optional<LayoutRect> localBoundsOfOption(const HTMLOptionElement&) const;
    std::optional<LayoutRect> localBoundsOfOptGroup(const HTMLOptGroupElement&) const;

    bool scrollToRevealElementAtListIndex(int index);
    bool listIndexIsVisible(int index);

    int scrollToward(const IntPoint&); // Returns the new index or -1 if no scroll occurred
    // Scrolls toward the mouse position while pan scrolling. Returns the new index or -1 if no scroll occurred.
    int panScrollToward(const IntPoint& panStartMousePosition);

    unsigned size() const;

    bool scroll(ScrollDirection, ScrollGranularity, unsigned stepCount = 1, Element** stopElement = nullptr, RenderBox* startBox = nullptr, const IntPoint& wheelEventAbsolutePoint = IntPoint()) override;
    std::optional<FrameIdentifier> rootFrameID() const final;

    void scrollDidEnd() final;

    NODELETE bool isScrollableOrRubberbandable() final;

private:
    static constexpr int optionsSpacingInlineStart = 2;

    bool isVisibleToHitTesting() const final;

    void willBeDestroyed() override;

    void element() const = delete;

    ASCIILiteral renderName() const override { return "RenderListBox"_s; }

    bool hasControlClip() const override { return true; }
    LayoutRect controlClipRect(const LayoutPoint&) const override;

    bool logicalScroll(ScrollLogicalDirection, ScrollGranularity, unsigned stepCount = 1, Element** stopElement = nullptr) override;


    std::pair<LayoutUnit, LayoutUnit> computeIntrinsicLogicalWidths() const override;
    std::pair<LayoutUnit, LayoutUnit> computeIntrinsicLogicalWidthContributions() override;
    LogicalExtentComputedValues computeLogicalHeight(LayoutUnit logicalHeight, LayoutUnit logicalTop) const override;

    void layout() override;
    void insertedIntoTree() final;

    bool canBeProgramaticallyScrolled() const override { return true; }
    int verticalScrollbarWidth() const override;
    int horizontalScrollbarHeight() const override;
    int scrollLeft() const override;
    int scrollTop() const override;
    int scrollWidth() const override;
    int scrollHeight() const override;
    void setScrollLeft(int, const ScrollPositionChangeOptions&) override;
    void setScrollTop(int, const ScrollPositionChangeOptions&) override;

    int logicalScrollTop() const;
    void setLogicalScrollTop(int);

    // ScrollableArea interface.
    bool hasSteppedScrolling() const final { return true; }

    void setScrollOffset(const ScrollOffset&) final;

    NODELETE ScrollPosition scrollPosition() const final;
    ScrollPosition minimumScrollPosition() const final;
    ScrollPosition maximumScrollPosition() const final;

    void invalidateScrollbarRect(Scrollbar&, const IntRect&) final;
    NODELETE bool isActive() const final;
    bool isScrollCornerVisible() const final { return false; } // We don't support resize on list boxes yet. If we did these would have to change.
    IntRect scrollCornerRect() const final { return IntRect(); }
    void invalidateScrollCornerRect(const IntRect&) final { }
    IntRect convertFromScrollbarToContainingView(const Scrollbar&, const IntRect&) const final;
    IntRect convertFromContainingViewToScrollbar(const Scrollbar&, const IntRect&) const final;
    IntPoint convertFromScrollbarToContainingView(const Scrollbar&, const IntPoint&) const final;
    IntPoint convertFromContainingViewToScrollbar(const Scrollbar&, const IntPoint&) const final;
    NODELETE Scrollbar* verticalScrollbar() const final;
    NODELETE Scrollbar* horizontalScrollbar() const final;
    IntSize contentsSize() const final;
    IntSize visibleSize() const final { return IntSize(borderBoxWidth(), borderBoxHeight()); }
    IntPoint lastKnownMousePositionInView() const final;
    bool isHandlingWheelEvent() const final;
    bool shouldSuspendScrollAnimations() const final;
    NODELETE bool forceUpdateScrollbarsOnMainThreadForPerformanceTesting() const final;

    ScrollableArea* enclosingScrollableArea() const final;
    bool hasScrollableOrRubberbandableAncestor() final;
    IntRect scrollableAreaBoundingBox(bool* = nullptr) const final;
    NODELETE bool mockScrollbarsControllerEnabled() const final;
    void logMockScrollbarsControllerMessage(const String&) const final;
    String debugDescription() const final;
    void didStartScrollAnimation() final;

    bool useDarkAppearance() const final;
    std::optional<ScrollbarStyle> scrollbarStyleOverride() const final;

    // NOTE: This should only be called by the overridden setScrollOffset from ScrollableArea.
    void scrollTo(const ScrollPosition&);

    void scrollToPosition(int positionIndex);


    void setHasScrollbar(ScrollbarOrientation);
    Ref<Scrollbar> createScrollbar(ScrollbarOrientation);
    void destroyScrollbar();

    int maximumNumberOfItemsThatFitInPaddingAfterArea() const;

    int numberOfVisibleItemsInPaddingBefore() const;
    int numberOfVisibleItemsInPaddingAfter() const;

    void computeFirstIndexesVisibleInPaddingBeforeAfterAreas();

    LayoutUnit itemLogicalHeight() const;

    enum class ConsiderPadding : bool { No, Yes };
    int numVisibleItems(ConsiderPadding = ConsiderPadding::No) const;
    int numItems() const;
    LayoutUnit listLogicalHeight() const;

    std::optional<int> optionRowIndex(const HTMLOptionElement&) const;

    void setSelectState(SelectState&&);

    NODELETE float deviceScaleFactor() const final;

    LayoutRect rectForScrollbar(const Scrollbar&) const;

    void scrollToRevealSelection();

    NODELETE ScrollbarOrientation scrollbarOrientationForWritingMode() const;
    bool hasScrollbar() const { return !!m_scrollbar; }

    bool shouldPlaceVerticalScrollbarOnLeft() const final { return RenderBlockFlow::shouldPlaceVerticalScrollbarOnLeft(); }

    int indexOffset() const;

    void updateOptionsWidth();

    SelectState m_selectState;
    bool m_needsOptionsWidthUpdate { true };
    bool m_scrollToRevealSelectionAfterLayout { false };
    int m_optionsLogicalWidth { 0 };

    RefPtr<Scrollbar> m_scrollbar;

    // Note: This is based on item index rather than a pixel offset.
    ScrollPosition m_scrollPosition;

    std::optional<int> m_indexOfFirstVisibleItemInsidePaddingBeforeArea;
    std::optional<int> m_indexOfFirstVisibleItemInsidePaddingAfterArea;

};

} // namepace WebCore

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::RenderListBox)
    static bool isType(const WebCore::RenderObject& renderer) { return renderer.isRenderListBox(); }
    static bool isType(const WebCore::ScrollableArea& area) { return area.isListBox(); }
SPECIALIZE_TYPE_TRAITS_END()
