/*
 * Copyright (C) 2020 Apple Inc. All rights reserved.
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

#include <WebCore/ExpansionBehavior.h>
#include <WebCore/GlyphDisplayListCacheRemoval.h>
#include <WebCore/InlineRect.h>
#include <WebCore/LayoutBox.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <unicode/ubidi.h>
#include <wtf/EnumSet.h>

namespace WebCore::InlineDisplay {

struct Box {
    WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(Box);

#pragma pack(push, 4)
    struct Text {
    public:
        Text() = default;
        enum ShapingBoundary : uint8_t { Start, Inside, End, NotApplicable };
        Text(size_t position, size_t length, const String& originalContent, String&& adjustedContentToRender = String(), bool hasHyphen = false, ShapingBoundary = ShapingBoundary::NotApplicable);

        size_t start() const { return m_start; }
        size_t end() const { return start() + length(); }
        size_t length() const { return m_length; }
        StringView originalContent() const LIFETIME_BOUND { return StringView(m_originalContent).substring(m_start, m_length); }
        StringView renderedContent() const LIFETIME_BOUND { return m_adjustedContentToRender.isNull() ? originalContent() : m_adjustedContentToRender; }
        bool isAtShapingBoundaryStart() const { return m_shapingBoundary == ShapingBoundary::Start; }
        bool isAtShapingBoundaryEnd() const { return m_shapingBoundary == ShapingBoundary::End; }
        bool isInsideShapingBoundary() const { return m_shapingBoundary == ShapingBoundary::Inside; }
        bool hasHyphen() const { return m_hasHyphen; }
        // Truncated text (see text-overflow) renders only its visible part, which is either the logically leading or the trailing part of the content.
        bool isPartiallyVisible() const { return m_isPartiallyVisible; }
        size_t visibleContentStart() const { return m_isTrailingContentVisible ? length() - visibleContentLength() : 0; }
        size_t visibleContentLength() const { return m_isPartiallyVisible ? m_adjustedContentToRender.length() : length(); }
        float visibleContentWidth() const { ASSERT(m_isPartiallyVisible); return m_visibleContentWidth; }
        void setPartiallyVisibleContent(size_t start, size_t length, float width);

    private:
        friend struct Box;

        String m_originalContent;
        String m_adjustedContentToRender;

        unsigned m_start { 0 };
        unsigned m_length { 0 };
        ShapingBoundary m_shapingBoundary { ShapingBoundary::NotApplicable };
        bool m_hasHyphen { false };
        bool m_isPartiallyVisible { false };
        bool m_isTrailingContentVisible { false };
        float m_visibleContentWidth { 0 };
    };
#pragma pack(pop)

    enum class Type : uint8_t {
        Text,
        WordSeparator,
        Ellipsis,
        SoftLineBreak,
        LineBreakBox,
        AtomicInlineBox,
        NonRootInlineBox,
        RootInlineBox,
        GenericInlineLevelBox,
        BlockLevelBox,
    };
    struct Expansion;
    enum class PositionWithinInlineLevelBox : bool {
        First,
        Last
    };
    Box(size_t lineIndex, Type, const Layout::Box&, UBiDiLevel, const FloatRect&, const FloatRect& inkOverflow, bool isFirstFormattedLine, Expansion, std::optional<Text> = std::nullopt, bool hasContent = true, bool isFullyTruncated = false, EnumSet<PositionWithinInlineLevelBox> = { });
    ~Box();

    bool isText() const { return m_type == Type::Text || isWordSeparator(); }
    bool isWordSeparator() const { return m_type == Type::WordSeparator; }
    bool isEllipsis() const { return m_type == Type::Ellipsis; }
    bool isSoftLineBreak() const { return m_type == Type::SoftLineBreak; }
    bool isTextOrSoftLineBreak() const { return isText() || isSoftLineBreak(); }
    bool isLineBreakBox() const { return m_type == Type::LineBreakBox; }
    bool isLineBreak() const { return isSoftLineBreak() || isLineBreakBox(); }
    bool isAtomicInlineBox() const { return m_type == Type::AtomicInlineBox; }
    bool isInlineBox() const { return isNonRootInlineBox() || isRootInlineBox(); }
    bool isNonRootInlineBox() const { return m_type == Type::NonRootInlineBox; }
    bool isRootInlineBox() const { return m_type == Type::RootInlineBox; }
    bool isRubyBase() const { return isNonRootInlineBox() && layoutBox().isRubyBase(); }
    bool isGenericInlineLevelBox() const { return m_type == Type::GenericInlineLevelBox; }
    bool isInlineLevelBox() const { return isAtomicInlineBox() || isLineBreakBox() || isInlineBox() || isGenericInlineLevelBox(); }
    bool isBlockLevelBox() const { return m_type == Type::BlockLevelBox; }
    bool isNonRootInlineLevelBox() const { return isInlineLevelBox() && !isRootInlineBox(); }

    UBiDiLevel bidiLevel() const { return m_bidiLevel; }

    inline bool isHorizontal() const;

    bool hasContent() const { return m_hasContent; }
    inline bool isVisible() const;
    // Inline boxes around blocks are visible to hit testing but don't paint.
    inline bool isScriptObservablyVisible() const; // Defined in InlineDisplayBoxInlines.h
    bool isFullyTruncated() const { return m_isFullyTruncated; } 

    const FloatRect& blockStartRelativePhysicalRect() const LIFETIME_BOUND { return m_blockStartRelativePhysicalRect; }
    static FloatRect blockStartRelativeVisibleRect(const Box&, const FloatRect& visibleLineRect);
    const FloatRect& inkOverflow() const LIFETIME_BOUND { return m_inkOverflow; }

    float top() const { return blockStartRelativePhysicalRect().y(); }
    float bottom() const { return blockStartRelativePhysicalRect().maxY(); }
    float left() const { return blockStartRelativePhysicalRect().x(); }
    float right() const { return blockStartRelativePhysicalRect().maxX(); }

    float width() const { return blockStartRelativePhysicalRect().width(); }
    float height() const { return blockStartRelativePhysicalRect().height(); }

    void moveVertically(float offset);
    void moveHorizontally(float offset);
    void expandVertically(float delta);
    void expandHorizontally(float delta);

    void setInkOverflow(const FloatRect& inkOverflow) { m_inkOverflow = inkOverflow; }
    FloatBoxExtent glyphOverflow() const { return { static_cast<float>(m_glyphOverflowTop), 0.f, static_cast<float>(m_glyphOverflowBottom), 0.f }; }
    void setGlyphOverflow(float top, float bottom)
    {
        constexpr float maximumGlyphOverflow = std::numeric_limits<uint8_t>::max();
        m_glyphOverflowTop = static_cast<uint8_t>(std::min(std::max(0.f, std::ceil(top)), maximumGlyphOverflow));
        m_glyphOverflowBottom = static_cast<uint8_t>(std::min(std::max(0.f, std::ceil(bottom)), maximumGlyphOverflow));
    }
    void setLeft(float physicalLeft);
    void setRight(float physicalRight);
    void setTop(float physicalTop);
    void setBottom(float physicalBottom);
    void setRect(const FloatRect&, const FloatRect& inkOverflow);
    void setHasContent() { m_hasContent = true; }
    void setIsFullyTruncated() { m_isFullyTruncated = true; }

    Text& text() LIFETIME_BOUND { ASSERT(isTextOrSoftLineBreak()); return m_text; }
    const Text& text() const LIFETIME_BOUND { ASSERT(isTextOrSoftLineBreak()); return m_text; }

    struct Expansion {
        ExpansionBehavior behavior { ExpansionBehavior::defaultBehavior() };
        float horizontalExpansion { 0 };
    };
    void setExpansion(Expansion);
    Expansion expansion() const { return { m_expansionBehavior, m_horizontalExpansion }; }

    const Layout::Box& layoutBox() const { return *m_layoutBox; }
    const Style::ComputedStyle& style() const LIFETIME_BOUND { return isFirstFormattedLine() ? layoutBox().firstLineStyle() : layoutBox().style(); }
    WritingMode writingMode() const { return style().writingMode(); }

    void moveToLine(unsigned lineIndex) { m_lineIndex = lineIndex; }
    size_t lineIndex() const { return m_lineIndex; }
    bool isFirstFormattedLine() const { return m_isFirstFormattedLine; }
    // These functions tell you whether this display box is the first/last for the associated inline level box (Layout::Box) and not whether it's the first/last box on the line.
    // (e.g. always true for atomic boxes, but inline boxes spanning over multiple lines can produce individual first/last boxes).
    bool isFirstForLayoutBox() const { return m_isFirstForLayoutBox; }
    bool isLastForLayoutBox() const { return m_isLastForLayoutBox; }
    // Whether this box fragment of an inline box has the start/end of the inline box (e.g. an inline box split by a line break has no end on the first line).
    bool isFirstFragment() const { return m_isFirstFragment; }
    bool isLastFragment() const { return m_isLastFragment; }
    void setIsFirstLastFragment(bool isFirstFragment, bool isLastFragment) { m_isFirstFragment = isFirstFragment; m_isLastFragment = isLastFragment; }

    void setIsFirstForLayoutBox() { m_isFirstForLayoutBox = true; }
    void setIsLastForLayoutBox() { m_isLastForLayoutBox = true; }

    bool isInGlyphDisplayListCache() const { return m_isInGlyphDisplayListCache; }
    void setIsInGlyphDisplayListCache() { m_isInGlyphDisplayListCache = true; }
    void removeFromGlyphDisplayListCache();
    void detachLayoutBox() { m_layoutBox = nullptr; }

private:
    friend bool operator==(const Box&, const Box&);

    CheckedPtr<const Layout::Box> m_layoutBox;
    FloatRect m_blockStartRelativePhysicalRect;
    FloatRect m_inkOverflow;

    unsigned m_lineIndex { 0 };

    float m_horizontalExpansion { 0 };
    
    ExpansionBehavior m_expansionBehavior { ExpansionBehavior::defaultBehavior() };

    UBiDiLevel m_bidiLevel { UBIDI_DEFAULT_LTR };
    const Type m_type : 4 { Type::GenericInlineLevelBox };
    bool m_hasContent : 1 { false };
    bool m_isFirstForLayoutBox : 1 { false };
    bool m_isLastForLayoutBox : 1 { false };
    bool m_isFullyTruncated : 1 { false };
    bool m_isInGlyphDisplayListCache : 1 { false };
    bool m_isFirstFormattedLine : 1 { false };
    bool m_isFirstFragment : 1 { false };
    bool m_isLastFragment : 1 { false };
    // FIXME: Move this to Box::Text when there's enough bit in there.
    uint8_t m_glyphOverflowTop { 0 };
    uint8_t m_glyphOverflowBottom { 0 };

    Text m_text;
};

inline Box::Box(size_t lineIndex, Type type, const Layout::Box& layoutBox, UBiDiLevel bidiLevel, const FloatRect& physicalRect, const FloatRect& inkOverflow, bool isFirstFormattedLine, Expansion expansion, std::optional<Text> text, bool hasContent, bool isFullyTruncated, EnumSet<PositionWithinInlineLevelBox> positionWithinInlineLevelBox)
    : m_layoutBox(&layoutBox)
    , m_blockStartRelativePhysicalRect(physicalRect)
    , m_inkOverflow(inkOverflow)
    , m_lineIndex(lineIndex)
    , m_horizontalExpansion(expansion.horizontalExpansion)
    , m_expansionBehavior(expansion.behavior)
    , m_bidiLevel(bidiLevel)
    , m_type(type)
    , m_hasContent(hasContent)
    , m_isFirstForLayoutBox(positionWithinInlineLevelBox.contains(PositionWithinInlineLevelBox::First))
    , m_isLastForLayoutBox(positionWithinInlineLevelBox.contains(PositionWithinInlineLevelBox::Last))
    , m_isFullyTruncated(isFullyTruncated)
    , m_isFirstFormattedLine(isFirstFormattedLine)
    , m_isFirstFragment(positionWithinInlineLevelBox.contains(PositionWithinInlineLevelBox::First))
    , m_isLastFragment(positionWithinInlineLevelBox.contains(PositionWithinInlineLevelBox::Last))
    , m_text(text ? WTF::move(*text) : Text { })
{
}

inline Box::~Box()
{
    if (m_isInGlyphDisplayListCache)
        removeBoxFromGlyphDisplayListCache(*this);
}

inline Box::Text::Text(size_t start, size_t length, const String& originalContent, String&& adjustedContentToRender, bool hasHyphen, ShapingBoundary shapingBoundary)
    : m_originalContent(originalContent)
    , m_adjustedContentToRender(WTF::move(adjustedContentToRender))
    , m_start(start)
    , m_length(length)
    , m_shapingBoundary(shapingBoundary)
    , m_hasHyphen(hasHyphen)
{
}

inline FloatRect Box::blockStartRelativeVisibleRect(const Box& box, const FloatRect& visibleLineRect)
{
    auto blockStartRelativePhysicalRect = box.blockStartRelativePhysicalRect();
    auto visibleBoxLeft = std::max(blockStartRelativePhysicalRect.x(), visibleLineRect.x());
    blockStartRelativePhysicalRect.setX(visibleBoxLeft);

    auto visibleBoxRight = std::min(blockStartRelativePhysicalRect.maxX(), visibleLineRect.maxX());
    blockStartRelativePhysicalRect.shiftMaxXEdgeTo(visibleBoxRight);

    return blockStartRelativePhysicalRect;
}

inline void Box::setExpansion(Expansion expansion)
{
    m_horizontalExpansion = expansion.horizontalExpansion;
    m_expansionBehavior = expansion.behavior;
}

inline void Box::moveVertically(float offset)
{
    m_blockStartRelativePhysicalRect.move({ { }, offset });
    m_inkOverflow.move({ { }, offset });
}

inline void Box::moveHorizontally(float offset)
{
    m_blockStartRelativePhysicalRect.move({ offset, { } });
    m_inkOverflow.move({ offset, { } });
}

inline void Box::expandVertically(float delta)
{
    m_blockStartRelativePhysicalRect.expand({ { }, delta });
    m_inkOverflow.expand({ { }, delta });
}

inline void Box::expandHorizontally(float delta)
{
    m_blockStartRelativePhysicalRect.expand({ delta, { } });
    m_inkOverflow.expand({ delta, { } });
}

inline void Box::setLeft(float physicalLeft)
{
    auto offset = physicalLeft - left();
    m_blockStartRelativePhysicalRect.setX(physicalLeft);
    m_inkOverflow.setX(m_inkOverflow.x() + offset);
}

inline void Box::setRight(float physicalRight)
{
    auto offset = physicalRight - right();
    m_blockStartRelativePhysicalRect.shiftMaxXEdgeTo(physicalRight);
    m_inkOverflow.shiftMaxXEdgeTo(m_inkOverflow.maxX() + offset);
}

inline void Box::setTop(float physicalTop)
{
    auto offset = physicalTop - top();
    m_blockStartRelativePhysicalRect.setY(physicalTop);
    m_inkOverflow.setY(m_inkOverflow.y() + offset);
}

inline void Box::setBottom(float physicalBottom)
{
    auto offset = physicalBottom - bottom();
    m_blockStartRelativePhysicalRect.shiftMaxYEdgeTo(physicalBottom);
    m_inkOverflow.shiftMaxYEdgeTo(m_inkOverflow.maxY() + offset);
}

inline void Box::setRect(const FloatRect& rect, const FloatRect& inkOverflow)
{
    m_blockStartRelativePhysicalRect = rect;
    m_inkOverflow = inkOverflow;
}

inline void Box::removeFromGlyphDisplayListCache()
{
    if (m_isInGlyphDisplayListCache) {
        removeBoxFromGlyphDisplayListCache(*this);
        m_isInGlyphDisplayListCache = false;
    }
}

inline void Box::Text::setPartiallyVisibleContent(size_t start, size_t length, float width)
{
    ASSERT(length && length <= this->length());
    ASSERT(!start || start + length == this->length());
    // The visible part is what is rendered, without the hyphen, which is at the end of the content.
    m_adjustedContentToRender = originalContent().substring(start, length).toString();
    m_isPartiallyVisible = true;
    m_isTrailingContentVisible = start > 0;
    m_visibleContentWidth = width;
}

inline bool operator==(const Box::Text& a, const Box::Text& b)
{
    return a.start() == b.start()
        && a.length() == b.length()
        && a.renderedContent() == b.renderedContent();
}

inline bool operator==(const Box& a, const Box& b)
{
    // Display boxes of the same layout box only differ in style through the first-line style.
    return a.m_layoutBox == b.m_layoutBox
        && a.isFirstFormattedLine() == b.isFirstFormattedLine()
        && a.lineIndex() == b.lineIndex()
        && a.bidiLevel() == b.bidiLevel()
        && a.blockStartRelativePhysicalRect() == b.blockStartRelativePhysicalRect()
        && a.inkOverflow() == b.inkOverflow()
        && a.isFullyTruncated() == b.isFullyTruncated()
        && (!a.isTextOrSoftLineBreak() || (a.text() == b.text()));
}

}
