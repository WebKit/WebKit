/*
 * Copyright (C) 2018-2026 Apple Inc. All rights reserved.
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

#include <WebCore/LayoutUnits.h>
#include <WebCore/RenderObject.h>
#include <WebCore/RenderStyleConstants.h>
#include <WebCore/StyleComputedStyle.h>
#include <wtf/CheckedPtr.h>
#include <wtf/EnumSet.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/WeakPtr.h>

namespace WebCore {

class LayoutShape;
class RenderObject;
class UsedStyle;

namespace Layout {

class ElementBox;
class BoxGeometry;
class InitialContainingBlock;
class LayoutState;
class TreeBuilder;

// Boxes are base classes of the renderers. The initial containing block is the only box that is allocated on its own.
class Box {
public:
    enum class NodeType : uint8_t {
        Text,
        GenericElement,
        InlineBox,
        ReplacedElement,
        TableBox, // The table box is a block-level box that contains the table's internal table boxes.
        Image,
        LineBreak,
        WordBreakOpportunity,
        ImplicitFlexBox // These boxes are implicit flex boxes with no flex display type and they should probably turned into proper flex boxes.
    };

    enum class IsAnonymous : bool { No, Yes };

    // Form control type identity the theme needs. A type change creates a new box.
    enum class FormControlKind : uint8_t {
        None,
        TextField, // A text field other than a search field.
        DateOrTimeInput,
        SubmitButton, // A submit or image input, or a button explicitly of type submit.
    };

    struct ElementAttributes {
        NodeType nodeType;
        IsAnonymous isAnonymous;
        FormControlKind formControlKind;
    };

    enum BaseTypeFlag : uint8_t {
        InlineTextBoxFlag,
        ElementBoxFlag,
        InitialContainingBlockFlag,
    };

    // Counts CheckedPtrs to the box. RenderElement and RenderText add it to the RenderObject counter.
    // The deletion check also covers CheckedPtrs to the inline style.
    NODELETE ALWAYS_INLINE uint32_t checkedPtrCount() const { return m_checkedPtrCounter.checkedPtrCount(); }
    ALWAYS_INLINE uint32_t checkedPtrCountWithoutThreadCheck() const { return m_checkedPtrCounter.checkedPtrCountWithoutThreadCheck() + m_style.checkedPtrCountWithoutThreadCheck(); }
    NODELETE ALWAYS_INLINE void incrementCheckedPtrCount() const { m_checkedPtrCounter.incrementCheckedPtrCount(); }
    NODELETE SUPPRESS_NODELETE ALWAYS_INLINE void decrementCheckedPtrCount() const { m_checkedPtrCounter.decrementCheckedPtrCount(); }
    ALWAYS_INLINE void setDidBeginCheckedPtrDeletion()
    {
        m_checkedPtrCounter.setDidBeginCheckedPtrDeletion();
        m_style.setDidBeginCheckedPtrDeletion();
    }

    bool establishesFormattingContext() const;
    bool establishesBlockFormattingContext() const;
    NODELETE bool establishesInlineFormattingContext() const;
    NODELETE bool establishesTableFormattingContext() const;
    NODELETE bool establishesFlexFormattingContext() const;
    NODELETE bool establishesGridFormattingContext() const;
    bool establishesIndependentFormattingContext() const;

    bool isInFlow() const { return !isFloatingOrOutOfFlowPositioned(); }
    bool isPositioned() const { return isInFlowPositioned() || isOutOfFlowPositioned(); }
    bool isInFlowPositioned() const { return isRelativelyPositioned() || isStickyPositioned(); }
    bool isOutOfFlowPositioned() const { return isAbsolutelyPositioned(); }
    NODELETE bool isRelativelyPositioned() const;
    NODELETE bool isStickyPositioned() const;
    NODELETE bool isAbsolutelyPositioned() const;
    NODELETE bool isFixedPositioned() const;
    NODELETE bool isFloatingPositioned() const;
    NODELETE bool hasFloatClear() const;
    bool isFloatAvoider() const;

    bool isFloatingOrOutOfFlowPositioned() const { return isFloatingPositioned() || isOutOfFlowPositioned(); }

    bool isContainingBlockForInFlow() const;
    inline bool isContainingBlockForFixedPosition() const;
    inline bool isContainingBlockForOutOfFlowPosition() const;

    bool isAnonymous() const { return m_isAnonymous; }
    FormControlKind formControlKind() const { return static_cast<FormControlKind>(m_formControlKind); }

    // Block level elements generate block level boxes.
    NODELETE bool isBlockLevelBox() const;
    // A block-level box that is also a block container.
    NODELETE bool isBlockBox() const;
    // A block-level box is also a block container box unless it is a table box or the principal box of a replaced element.
    NODELETE bool isBlockContainer() const;
    NODELETE bool isInlineLevelBox() const;
    NODELETE bool isInlineBox() const;
    NODELETE bool isAtomicInlineBox() const;
    NODELETE bool isInlineBlockBox() const;
    NODELETE bool isInlineTableBox() const;
    bool isInitialContainingBlock() const { return baseTypeFlags().contains(InitialContainingBlockFlag); }
    bool isLayoutContainmentBox() const;
    bool isSizeContainmentBox() const;
    NODELETE bool isInternalRubyBox() const;
    NODELETE bool isRubyAnnotationBox() const;
    NODELETE bool isInterlinearRubyAnnotationBox() const;

    bool isTableBox() const { return m_nodeType == NodeType::TableBox; }
    bool isLineBreakBox() const { return m_nodeType == NodeType::LineBreak || m_nodeType == NodeType::WordBreakOpportunity; }
    bool isImage() const { return m_nodeType == NodeType::Image; }
    bool isReplacedBox() const { return m_nodeType == NodeType::ReplacedElement || m_nodeType == NodeType::Image; }
    bool isWordBreakOpportunity() const { return m_nodeType == NodeType::WordBreakOpportunity; }
    NODELETE bool isInternalTableBox() const;
    NODELETE inline bool isRuby() const;
    NODELETE bool isRubyBase() const;
    inline bool isRubyInlineBox() const;
    inline bool isTableCaption() const;
    inline bool isTableHeader() const;
    inline bool isTableBody() const;
    inline bool isTableFooter() const;
    inline bool isTableRow() const;
    inline bool isTableColumnGroup() const;
    inline bool isTableColumn() const;
    inline bool isTableCell() const;
    inline bool isFlexBox() const;
    NODELETE bool isFlexItem() const;
    inline bool isGridFormattingContext() const;
    inline bool isGridBox() const;
    inline bool isGridLanesBox() const;
    NODELETE bool isGridItem() const;
    inline bool isListItem() const;

    // Set while the box is the root of a live LineLayout or GridLayout.
    bool isInlineIntegrationRoot() const { return m_isInlineIntegrationRoot; }
    bool isGridIntegrationRoot() const { return m_isGridIntegrationRoot; }
    bool isIntegrationRoot() const { return m_isInlineIntegrationRoot || m_isGridIntegrationRoot; }
    bool isAnonymousTextIndentCandidateForIntegration() const { return m_isAnonymousTextIndentCandidateForIntegration; }

    // Navigation follows the render tree, skipping outside list markers. The initial containing block is the parent of
    // RenderView and of renderers without a parent. parent() is defined in RenderElement.h, the siblings in RenderText.h.
    inline const ElementBox& parent() const;
    inline const Box* nextSibling() const;
    NODELETE const Box* nextInFlowSibling() const;
    NODELETE const Box* nextInFlowOrFloatingSibling() const;
    NODELETE const Box* nextOutOfFlowSibling() const;
    inline const Box* previousSibling() const;
    NODELETE const Box* previousInFlowSibling() const;
    NODELETE const Box* previousInFlowOrFloatingSibling() const;
    NODELETE const Box* previousOutOfFlowSibling() const;
    NODELETE bool isDescendantOf(const Box&) const;
    bool isDescendantOfWithinFormattingContext(const Box&) const;
    bool isInFormattingContextEstablishedBy(const ElementBox& formattingContextRoot) const;

    bool isElementBox() const { return baseTypeFlags().contains(ElementBoxFlag); }
    bool isInlineTextBox() const { return baseTypeFlags().contains(InlineTextBoxFlag); }

    NODELETE bool isPaddingApplicable() const;
    NODELETE bool isOverflowVisible() const;

    // Always inlined so that RenderElement::style() costs the same in debug builds.
    ALWAYS_INLINE const Style::ComputedStyle& style() const LIFETIME_BOUND { return m_style; }
    // From the renderer. Text uses the first-line style of its parent when the parent has one.
    NODELETE const Style::ComputedStyle& firstLineStyle() const LIFETIME_BOUND
    {
        if (m_mayHaveFirstLineStyle) [[unlikely]]
            return firstLineStyleSlowCase();
        return m_style;
    }
    WritingMode writingMode() const { return style().writingMode(); }

    void setIsInlineIntegrationRoot(bool value) { m_isInlineIntegrationRoot = value; }
    void setIsGridIntegrationRoot(bool value) { m_isGridIntegrationRoot = value; }
    void setIsAnonymousTextIndentCandidateForIntegration(bool value) { m_isAnonymousTextIndentCandidateForIntegration = value; }
    bool mayHaveFirstLineStyle() const { return m_mayHaveFirstLineStyle; }
    void setMayHaveFirstLineStyle(bool value) { m_mayHaveFirstLineStyle = value; }

    NODELETE const LayoutShape* shape() const;
    void setShape(RefPtr<const LayoutShape>);

    NODELETE const ElementBox* associatedRubyAnnotationBox() const;

    // Null only for the initial containing block. Defined in RenderText.h.
    inline RenderObject* rendererForIntegration() const;

    NODELETE inline UsedStyle usedStyle() const; // Defined in RenderElementInlines.h.
    NODELETE inline UsedStyle firstLineUsedStyle() const; // Defined in RenderElementInlines.h.

    // Clears what the formatting context stored on the box, when the box leaves it or the formatting context goes away.
    void clearFormattingContextData();

protected:
    Box(UniqueRef<Style::ComputedStyle>&&, ElementAttributes, EnumSet<BaseTypeFlag>);
    // Clones the style directly into the box, without a temporary heap allocation.
    Box(const Style::ComputedStyle&, ElementAttributes, EnumSet<BaseTypeFlag>);
    ~Box();

    ALWAYS_INLINE Style::ComputedStyle& mutableStyle() LIFETIME_BOUND { return m_style; }

private:
    friend class ElementBox;
    friend class LayoutState;

    class BoxRareData {
        WTF_MAKE_TZONE_ALLOCATED(BoxRareData);
    public:
        BoxRareData() = default;

        RefPtr<const LayoutShape> shape;
    };

    // RenderView and renderers that are being detached.
    NODELETE const ElementBox& parentForRendererWithoutParent() const;

    // Named apart from the RenderObject rare data functions, which renderer code calls unqualified.
    bool hasBoxRareData() const { return m_hasRareData; }
    void setHasRareData(bool hasRareData) { m_hasRareData = hasRareData; }
    NODELETE const BoxRareData& boxRareData() const;
    NODELETE const Style::ComputedStyle& firstLineStyleSlowCase() const LIFETIME_BOUND;
    Box::BoxRareData& boxRareData();
    BoxRareData& ensureBoxRareData();
    void removeBoxRareData();
    
    EnumSet<BaseTypeFlag> baseTypeFlags() const { return EnumSet<BaseTypeFlag>::fromRaw(m_baseTypeFlags); }

    typedef HashMap<const Box*, std::unique_ptr<BoxRareData>> BoxRareDataMap;

    NODELETE static BoxRareDataMap& boxRareDataMap();

    WTF::CanMakeCheckedPtrBase<WTF::SingleThreadIntegralWrapper<uint32_t>, uint32_t, bool> m_checkedPtrCounter;

    NodeType m_nodeType : 4;
    bool m_isAnonymous : 1;

    unsigned m_baseTypeFlags : 4; // EnumSet<BaseTypeFlag>
    bool m_hasRareData : 1 { false };
    bool m_isInlineIntegrationRoot : 1 { false };
    bool m_isGridIntegrationRoot : 1 { false };
    bool m_isAnonymousTextIndentCandidateForIntegration : 1 { false }; // Either first anonymous block box child or simple anonymous block container (e.g flex item).
    // Set when the box may have a first-line style, or for text, its parent. Use of first-line styles is rare.
    bool m_mayHaveFirstLineStyle : 1 { false };

    // InlineTextBox state, packed into the padding before m_style. Byte-sized types so MSVC packs them next to the bools.
    friend class InlineTextBox;
    bool m_isCombinedText : 1 { false };
    bool m_textInheritsStyleFromDisplayContentsParent : 1 { false };
    uint8_t m_textContentGlyph : 2 { 0 }; // std::optional<SynthesizedGlyph>, 0 is none.
    uint8_t m_textContentCharacteristics : 2 { 0 }; // EnumSet<InlineTextBox::ContentCharacteristic>
    uint8_t m_textAnalysis : 4 { 0 }; // TextAnalysis

    PREFERRED_TYPE(FormControlKind) uint8_t m_formControlKind : 2 { 0 };

    Style::ComputedStyle m_style;

    // Primary LayoutState gets a direct cache.
#if ASSERT_ENABLED
    mutable WeakPtr<LayoutState> m_primaryLayoutState;
#endif
    mutable std::unique_ptr<BoxGeometry> m_cachedGeometryForPrimaryLayoutState;
};

inline bool Box::isContainingBlockForInFlow() const
{
    return isBlockContainer() || establishesFormattingContext();
}

}

}

#define SPECIALIZE_TYPE_TRAITS_LAYOUT_BOX(ToValueTypeName, predicate) \
SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::Layout::ToValueTypeName) \
    static bool isType(const WebCore::Layout::Box& box) { return box.predicate; } \
SPECIALIZE_TYPE_TRAITS_END()
