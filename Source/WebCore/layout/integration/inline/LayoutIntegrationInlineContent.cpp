/*
* Copyright (C) 2019 Apple Inc. All rights reserved.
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
#include "LayoutIntegrationInlineContent.h"

#include "InlineIteratorBox.h"
#include "LayoutIntegrationLineLayout.h"
#include "SVGTextFragment.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "TextPainter.h"

namespace WebCore::LayoutIntegration {

InlineContent::InlineContent(const RenderBlockFlow& formattingContextRoot)
    : m_formattingContextRoot(&formattingContextRoot)
{
}

InlineContent::~InlineContent() = default;

bool InlineContent::hasContentfulInFlowBox() const
{
    ASSERT(m_displayContent.boxes.isEmpty() || m_displayContent.boxes[0].isRootInlineBox());
    for (auto& line : m_displayContent.lines) {
        if (line.hasContentfulInFlowBox())
            return true;
    }
    return false;
}

bool InlineContent::hasContentfulInlineLevelBox() const
{
    for (auto& line : m_displayContent.lines) {
        if (line.hasContentfulInlineLevelBox())
            return true;
    }
    return false;
}

std::pair<size_t, size_t> InlineContent::linesForRect(const LayoutRect& rect) const
{
    auto& lines = m_displayContent.lines;
    auto allLines = std::pair<size_t, size_t> { 0, lines.size() - 1 };

    // FIXME: Do the flips.
    if (formattingContextRoot().writingMode().isBlockFlipped())
        return allLines;

    if (lines.first().inkOverflow().maxY() > rect.y() && lines.last().inkOverflow().y() < rect.maxY())
        return allLines;

    // The optimization below relies on line paint bounds not exeeding those of the neighboring lines
    if (m_hasMultilinePaintOverlap)
        return allLines;

    auto height = lines.last().lineBoxBottom() - lines.first().lineBoxTop();
    auto averageLineHeight = height / lines.size();
    if (averageLineHeight <= 0)
        return allLines;

    auto approximateLine = [&](LayoutUnit y) {
        y = std::max(y, 0_lu);
        return std::min(static_cast<size_t>(y / averageLineHeight), lines.size() - 1);
    };

    auto startLine = approximateLine(rect.y());
    for (; startLine; --startLine) {
        if (lines[startLine - 1].inkOverflow().maxY() < rect.y())
            break;
    }

    auto endLine = approximateLine(rect.maxY());
    for (; endLine < lines.size() - 1; ++endLine) {
        if (lines[endLine + 1].inkOverflow().y() > rect.maxY())
            break;
    }
    return { startLine, endLine };
}

IteratorRange<const InlineDisplay::Box*> InlineContent::boxesOnLines(size_t firstLine, size_t lastLine) const
{
    auto& lines = m_displayContent.lines;
    auto firstBox = lines[firstLine].firstBoxIndex();
    auto lastBox = lines[lastLine].firstBoxIndex() + lines[lastLine].boxCount();

    auto boxSpan = m_displayContent.boxes.subspan(firstBox, lastBox - firstBox);
    return { std::to_address(boxSpan.begin()), std::to_address(boxSpan.end()) };
}

IteratorRange<const InlineDisplay::Box*> InlineContent::boxesForRect(const LayoutRect& rect) const
{
    if (m_displayContent.boxes.isEmpty())
        return { nullptr, nullptr };

    auto [startLine, endLine] = linesForRect(rect);
    return boxesOnLines(startLine, endLine);
}

IteratorRange<const InlineDisplay::Box*> InlineContent::boxesForInlineBoxInRect(const Layout::ElementBox& inlineBox, const LayoutRect& rect) const
{
    auto& inlineBoxIndexes = nonRootInlineBoxIndexesForLayoutBox(inlineBox);
    if (inlineBoxIndexes.isEmpty())
        return { nullptr, nullptr };

    auto& boxes = m_displayContent.boxes;
    auto [startLine, endLine] = linesForRect(rect);
    startLine = std::max(startLine, boxes[inlineBoxIndexes.first()].lineIndex());
    endLine = std::min(endLine, boxes[inlineBoxIndexes.last()].lineIndex());
    if (startLine > endLine)
        return { nullptr, nullptr };
    return boxesOnLines(startLine, endLine);
}

const RenderBlockFlow& InlineContent::formattingContextRoot() const
{
    return *m_formattingContextRoot;
}

size_t InlineContent::indexForBox(const InlineDisplay::Box& box) const
{
    auto index = static_cast<size_t>(&box - m_displayContent.boxes.begin());
    RELEASE_ASSERT(index < m_displayContent.boxes.size());
    return index;
}

const InlineDisplay::Box* InlineContent::firstBoxForLayoutBox(const Layout::Box& layoutBox) const
{
    auto index = firstBoxIndexForLayoutBox(layoutBox);
    return index ? &m_displayContent.boxes[*index] : nullptr;
}

std::optional<size_t> InlineContent::firstBoxIndexForLayoutBox(const Layout::Box& layoutBox) const
{
    constexpr auto cacheThreshold = 16;
    auto& boxes = m_displayContent.boxes;

    if (boxes.size() < cacheThreshold) {
        for (size_t i = 0; i < boxes.size(); ++i) {
            auto& box = boxes[i];
            if (&box.layoutBox() == &layoutBox)
                return i;
        }
        return { };
    }
    
    if (!m_firstBoxIndexCache) {
        m_firstBoxIndexCache = makeUnique<FirstBoxIndexCache>();
        for (size_t i = 0; i < boxes.size(); ++i) {
            auto& box = boxes[i];
            if (box.isRootInlineBox())
                continue;
            m_firstBoxIndexCache->add(box.layoutBox(), i);
        }
    }

    auto it = m_firstBoxIndexCache->find(layoutBox);
    if (it == m_firstBoxIndexCache->end())
        return { };

    return it->value;
}

// Returns a block level box if the line is for block-in-inline.
const InlineDisplay::Box* InlineContent::blockLevelBoxForLine(const InlineDisplay::Line& line) const
{
    if (!line.hasBlockLevelBox())
        return nullptr;
    auto& lastBox = displayContent().boxes[line.lastBoxIndex()];
    ASSERT(lastBox.isBlockLevelBox());
    return lastBox.isBlockLevelBox() ? &lastBox : nullptr;
}

bool InlineContent::isInlineBoxWrapperForBlockLevelBox(const InlineDisplay::Box& box) const
{
    if (!box.isInlineBox() || !m_hasBlockLevelBoxes)
        return false;
    return lineForBox(box).hasBlockLevelBox();
}

const Vector<size_t>& InlineContent::nonRootInlineBoxIndexesForLayoutBox(const Layout::Box& layoutBox) const
{
    ASSERT(layoutBox.isElementBox());
    auto& boxes = m_displayContent.boxes;

    if (!m_inlineBoxIndexCache) {
        m_inlineBoxIndexCache = makeUnique<InlineBoxIndexCache>();
        for (size_t i = 0; i < boxes.size(); ++i) {
            auto& box = boxes[i];
            if (!box.isNonRootInlineBox())
                continue;
            m_inlineBoxIndexCache->ensure(box.layoutBox(), [&] {
                return Vector<size_t> { };
            }).iterator->value.append(i);
        }
        for (auto& entry : *m_inlineBoxIndexCache)
            entry.value.shrinkToFit();
    }

    auto it = m_inlineBoxIndexCache->find(layoutBox);
    if (it == m_inlineBoxIndexCache->end()) {
        static NeverDestroyed<Vector<size_t>> emptyVector;
        return emptyVector.get();
    }

    return it->value;
}

const Vector<SVGTextFragment>& InlineContent::svgTextFragments(size_t index) const
{
    RELEASE_ASSERT(m_svgTextFragmentsForBoxes.size() > index);
    return m_svgTextFragmentsForBoxes[index];
}

void InlineContent::releaseCaches()
{
    m_firstBoxIndexCache = { };
    m_inlineBoxIndexCache = { };
}

void InlineContent::clearFormattingContextRoot()
{
    m_formattingContextRoot = nullptr;
}

void InlineContent::shrinkToFit()
{
    m_displayContent.boxes.shrinkToFit();
    m_displayContent.lines.shrinkToFit();
}

}
