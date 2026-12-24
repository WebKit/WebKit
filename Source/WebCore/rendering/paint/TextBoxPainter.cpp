/*
 * Copyright (C) 2021-2023 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
 * ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "TextBoxPainter.h"

#include "CaretRectComputation.h"
#include "CompositionHighlight.h"
#include "DocumentMarkerController.h"
#include "DocumentView.h"
#include "Editor.h"
#include "EventRegion.h"
#include "FontCascadeInlines.h"
#include "GraphicsContext.h"
#include "HTMLAnchorElement.h"
#include "InlineIteratorBoxInlines.h"
#include "InlineIteratorInlineBox.h"
#include "InlineIteratorLineBox.h"
#include "InlineIteratorTextBox.h"
#include "InlineTextBoxStyle.h"
#include "LayoutInlineTextBox.h"
#include "LineSelection.h"
#include "PaintInfo.h"
#include "PaintInfoInlines.h"
#include "PaintSelectionFillTracker.h"
#include "PaintTextStyle.h"
#include "PlatformRenderTheme.h"
#include "RenderBlock.h"
#include "RenderBoxModelObjectInlines.h"
#include "RenderElementInlines.h"
#include "RenderElementStyleInlines.h"
#include "RenderObjectInlines.h"
#include "RenderText.h"
#include "RenderTheme.h"
#include "RenderView.h"
#include "RenderedDocumentMarker.h"
#include "Settings.h"
#include "StyleTextDecorationInset.h"
#include "StyleTextDecorationLine.h"
#include "StyleTextDecorationThickness.h"
#include "StyledMarkedText.h"
#include "TextPainter.h"
#include <numeric>
#include <ranges>

#if ENABLE(WRITING_TOOLS)
#include "GraphicsContextCG.h"
#endif

namespace WebCore {
namespace Paint {

static FloatRect calculateDocumentMarkerBounds(const InlineIterator::TextBoxIterator&, const MarkedText&);

static std::optional<bool> emphasisMarkExistsAndIsAbove(const RenderText& renderer, const Style::ComputedStyle& style)
{
    // This function returns true if there are text emphasis marks and they are suppressed by ruby text.
    if (style.textEmphasisStyle().isNone())
        return { };

    auto emphasisPosition = style.textEmphasisPosition();
    bool isAbove = !emphasisPosition.contains(Style::TextEmphasisPositionValue::Under);
    if (style.writingMode().isVerticalTypographic())
        isAbove = !emphasisPosition.contains(Style::TextEmphasisPositionValue::Left);

    auto findRubyAnnotation = [&] -> const RenderBlockFlow* {
        for (auto* baseCandidate = renderer.parent(); baseCandidate; baseCandidate = baseCandidate->parent()) {
            if (!baseCandidate->isInline())
                return { };
            if (baseCandidate->style().display() == Style::DisplayType::RubyBase) {
                if (auto* annotationCandidate = dynamicDowncast<RenderBlockFlow>(baseCandidate->nextSibling()); annotationCandidate && annotationCandidate->style().display() == Style::DisplayType::RubyText)
                    return annotationCandidate;
                return { };
            }
        }
        return { };
    };

    if (auto* annotation = findRubyAnnotation()) {
        // The emphasis marks are suppressed only if there is a ruby annotation box on the same side and it is not empty.
        if (annotation->hasContentfulInlineLine() && isAbove == (annotation->style().rubyPosition() == RubyPosition::Over))
            return { };
    }

    return isAbove;
}

struct ShapedContent {
    StringBuilder text;
    float visualLeft { 0.f }; // visual left of the shaped content.
    size_t textBoxStartOffset { 0 }; // text box's position relative to the shaped content.
    float textBoxVisualLeft { 0.f }; // text box's left relative to the visual left of the shaped content.
};
static void buildTextForShaping(ShapedContent& shapedContent, const InlineIterator::TextBoxIterator& textBox, bool needsTextBoxVisualLeft = false)
{
    ASSERT(textBox->direction() == TextDirection::RTL);

    InlineIterator::LeafBoxIterator shapingBoundaryIterator = textBox;
    // 1. Find shaping boundary start when we are at the end or inside a shape range (note that we deal with
    // rtl content hence the opposite direction walk)
    // 2. Walk from the start to the end and build the text content.

    auto moveToShapingBoundaryStart = [&] {
        if (shapingBoundaryIterator->displayBox().text().isAtShapingBoundaryStart())
            return;

        shapingBoundaryIterator.traverseLineRightwardOnLine();
        for (; !shapingBoundaryIterator.atEnd(); shapingBoundaryIterator.traverseLineRightwardOnLine()) {
            auto& displayBox = shapingBoundaryIterator->displayBox();
            if (displayBox.isText()) {
                shapedContent.textBoxStartOffset += displayBox.text().length();
                if (displayBox.text().isAtShapingBoundaryStart())
                    break;
            }
        }
    };
    moveToShapingBoundaryStart();

    if (shapingBoundaryIterator.atEnd() || !shapingBoundaryIterator->isText()) {
        ASSERT_NOT_REACHED();
        return;
    }

    auto buildTextContent = [&] {
        for (; !shapingBoundaryIterator.atEnd(); shapingBoundaryIterator.traverseLineLeftwardOnLine()) {
            auto& displayBox = shapingBoundaryIterator->displayBox();
            if (!displayBox.isText())
                continue;
            auto& text = displayBox.text();
            if (shapingBoundaryIterator->direction() == TextDirection::LTR) {
                shapedContent.text.clear();
                return;
            }

            shapedContent.text.append(text.renderedContent());
            if (text.isAtShapingBoundaryEnd()) {
                shapedContent.visualLeft = displayBox.blockStartRelativePhysicalRect().x();
                return;
            }
        }
        // We should always find the boundary end.
        ASSERT_NOT_REACHED();
        shapedContent.text.clear();
    };
    buildTextContent();

    // LTR content (e.g. an LTR embedding) may sit visually inside the range, in which case we bail out with empty text.
    if (shapedContent.text.isEmpty())
        return;

    auto computeVisualLeftForTextBox = [&] {
        if (!needsTextBoxVisualLeft)
            return;
        // Starting from visual left, walk all the way to the current text box.
        for (; !shapingBoundaryIterator.atEnd(); shapingBoundaryIterator.traverseLineRightwardOnLine()) {
            if (shapingBoundaryIterator == textBox)
                return;
            auto& displayBox = shapingBoundaryIterator->displayBox();
            if (displayBox.isText())
                shapedContent.textBoxVisualLeft += displayBox.blockStartRelativePhysicalRect().width();
        }
    };
    computeVisualLeftForTextBox();
}

TextBoxPainter::TextBoxPainter(const LayoutIntegration::InlineContent& inlineContent, const InlineDisplay::Box& box, const Style::ComputedStyle& style, PaintInfo& paintInfo, const LayoutPoint& paintOffset)
    : m_textBox(inlineContent, inlineContent.indexForBox(box))
    , m_renderer(m_textBox.renderer())
    , m_document(m_renderer->document())
    , m_style(style)
    , m_visibleContent(m_textBox.visibleContent())
    , m_paintInfo(paintInfo)
    , m_paintOffset(paintOffset)
    , m_paintRect(computePaintRect(paintOffset))
    , m_isFirstLine(m_textBox.displayBox().isFirstFormattedLine())
    , m_isCombinedText(m_renderer->layoutBox().isCombined())
    , m_isPrinting(m_renderer->documentState().printing)
    , m_haveSelection(computeHaveSelection())
{
    ASSERT(paintInfo.phase == PaintPhase::Foreground || paintInfo.phase == PaintPhase::Selection || paintInfo.phase == PaintPhase::TextClip || paintInfo.phase == PaintPhase::EventRegion || paintInfo.phase == PaintPhase::Accessibility
#if ENABLE(ADAPTIVE_DARK_MODE)
        || paintInfo.phase == PaintPhase::AXCustomColorComputeBackdrops
        || paintInfo.phase == PaintPhase::AXCustomColorCollectBackgrounds
#endif
    );

    SUPPRESS_UNCOUNTED_LOCAL auto& editor = m_renderer->frame().editor();
    m_containsComposition = m_renderer->textNode() && editor.compositionNode() == m_renderer->textNode();
    m_compositionWithCustomUnderlines = m_containsComposition && editor.compositionUsesCustomUnderlines();
}

TextBoxPainter::~TextBoxPainter() = default;

InlineIterator::TextBoxIterator TextBoxPainter::makeIterator() const
{
    return { m_textBox };
}

void TextBoxPainter::paint()
{
    if (m_paintInfo.paintBehavior.contains(PaintBehavior::ExcludeText))
        return;

    if (m_paintInfo.phase == PaintPhase::Selection && !m_haveSelection && !m_paintInfo.paintBehavior.contains(PaintBehavior::IncludeDocumentMarkers))
        return;

    if (m_paintInfo.phase == PaintPhase::EventRegion) {
        constexpr OptionSet<HitTestRequest::Type> hitType { HitTestRequest::Type::IgnoreCSSPointerEventsProperty };
        if (protect(m_renderer->parent())->visibleToHitTesting(hitType))
            protect(m_paintInfo.eventRegionContext())->unite(FloatRoundedRect(m_paintRect), m_renderer, m_style);
        return;
    }

#if ENABLE(ADAPTIVE_DARK_MODE)
    if (m_paintInfo.phase == PaintPhase::AXCustomColorCollectBackgrounds)
        return;

    if (m_paintInfo.phase == PaintPhase::AXCustomColorComputeBackdrops) {
        m_paintInfo.axCustomColorBackdropContext()->updateTextBackdrop(m_renderer, m_paintRect);
        return;
    }
#endif

    std::optional<RotationDirection> glyphRotation;
    if (!textBox().isHorizontal() && !m_isCombinedText) {
        glyphRotation = textBox().writingMode().isLineOverLeft()
            ? RotationDirection::Counterclockwise
            : RotationDirection::Clockwise;
        m_paintInfo.context().concatCTM(rotation(m_paintRect, *glyphRotation));
    }

    if (m_paintInfo.phase == PaintPhase::Accessibility) {
        if (glyphRotation) {
            auto transform = rotation(m_paintRect, *glyphRotation);
            protect(m_paintInfo.accessibilityRegionContext())->takeBounds(m_renderer, transform.mapRect(m_paintRect), textBox().lineIndex());
        } else
            protect(m_paintInfo.accessibilityRegionContext())->takeBounds(m_renderer, m_paintRect, textBox().lineIndex());

        return;
    }

    if (m_paintInfo.phase == PaintPhase::Selection && m_paintInfo.paintBehavior.contains(PaintBehavior::IncludeDocumentMarkers))
        paintPlatformDocumentMarkers();

    if (hasSynthesizedGlyph()) {
        if (m_paintInfo.phase == PaintPhase::Foreground)
            paintSynthesizedGlyph();
        if (glyphRotation) {
            auto backRotation = *glyphRotation == RotationDirection::Clockwise ? RotationDirection::Counterclockwise : RotationDirection::Clockwise;
            m_paintInfo.context().concatCTM(rotation(m_paintRect, backRotation));
        }
        return;
    }

    if (m_paintInfo.phase == PaintPhase::Foreground) {
        auto shouldPaintBackgroundFill = [&] {
            if (m_isPrinting)
                return false;
#if ENABLE(TEXT_SELECTION)
            if (m_haveSelection && !m_compositionWithCustomUnderlines)
                return true;
#endif
            if (m_containsComposition && !m_compositionWithCustomUnderlines)
                return true;
            if (auto* markers = m_document->markersIfExists(); markers && markers->hasMarkers())
                return true;
            if (m_document->hasHighlight())
                return true;
            return false;
        };
        if (shouldPaintBackgroundFill())
            paintBackgroundFill();

        paintPlatformDocumentMarkers();
    }

    paintForegroundAndDecorations();

    if (m_paintInfo.phase == PaintPhase::Foreground) {
        if (m_compositionWithCustomUnderlines)
            paintCompositionUnderlines();

        protect(m_renderer->page())->addRelevantRepaintedObject(m_renderer, enclosingLayoutRect(m_paintRect));

        bool isOnlyTextBoxForElement = [&] {
            if (m_textBox.boxIndex() != 1)
                return false;
            auto& content = m_textBox.inlineContent().displayContent();
            return content.lines.size() == 1 && content.boxes.size() == 2;
        }();

        m_document->didPaintText(protect(textBox().formattingContextRoot()), textBox().blockStartRelativePhysicalRect(), isOnlyTextBoxForElement);
    }

    if (glyphRotation) {
        auto backRotation = *glyphRotation == RotationDirection::Clockwise
            ? RotationDirection::Counterclockwise
            : RotationDirection::Clockwise;
        m_paintInfo.context().concatCTM(rotation(m_paintRect, backRotation));
    }
}

std::pair<unsigned, unsigned> TextBoxPainter::selectionStartEnd() const
{
    return m_renderer->view().selection().rangeForTextBox(m_renderer, m_visibleContent.selectableRange);
}

MarkedText TextBoxPainter::createMarkedTextFromSelectionInBox()
{
    auto [selectionStart, selectionEnd] = selectionStartEnd();
    if (selectionStart < selectionEnd)
        return { selectionStart, selectionEnd, MarkedText::Type::Selection };
    return { };
}

void TextBoxPainter::paintCompositionForeground(const StyledMarkedText& markedText)
{
    auto hasCompositionCustomHighlights = [&] {
        if (!m_containsComposition)
            return false;

        Ref editor = protect(m_renderer->frame())->editor();
        return editor->compositionUsesCustomHighlights();
    };

    if (!hasCompositionCustomHighlights()) {
        paintForeground(markedText);
        return;
    }

    // The highlight ranges must be "packed" so that there is no non-empty interval between
    // any two adjacent highlight ranges. This is needed since otherwise, `paintForeground`
    // will not be called in those would-be non-empty intervals.
    Ref editor = protect(m_renderer->frame())->editor();
    auto highlights = editor->customCompositionHighlights();

    Vector<CompositionHighlight> highlightsWithForeground;
    highlightsWithForeground.append({ textBox().start(), highlights[0].startOffset, { }, { } });

    for (size_t i = 0; i < highlights.size(); ++i) {
        highlightsWithForeground.append(highlights[i]);
        if (i != highlights.size() - 1)
            highlightsWithForeground.append({ highlights[i].endOffset, highlights[i + 1].startOffset, { }, { } });
    }

    highlightsWithForeground.append({ highlights.last().endOffset, textBox().end(), { }, { } });

    for (auto& highlight : highlightsWithForeground) {
        auto style = StyledMarkedText::computeStyleForUnmarkedMarkedText(m_renderer, m_style, m_isFirstLine, m_paintInfo);

        if (highlight.endOffset <= textBox().start())
            continue;

        if (highlight.startOffset >= textBox().end())
            break;

        auto [clampedStart, clampedEnd] = m_visibleContent.selectableRange.clamp(highlight.startOffset, highlight.endOffset);

        if (highlight.foregroundColor)
            style.textStyles.fillColor = *highlight.foregroundColor;

        paintForeground({ MarkedText { clampedStart, clampedEnd, MarkedText::Type::Unmarked }, style });

        if (highlight.endOffset > textBox().end())
            break;
    }
}

void TextBoxPainter::paintForegroundAndDecorations()
{
    auto shouldPaintSelectionForeground = m_haveSelection && !m_compositionWithCustomUnderlines;
    auto hasTextDecoration = !m_style->textDecorationLineInEffect().isNone();
    auto hasHighlightDecoration = m_document->hasHighlight() && !MarkedText::collectForHighlights(m_renderer, m_visibleContent.selectableRange, MarkedText::PaintPhase::Decoration).isEmpty();

    auto hasSpellingOrGrammarDecoration = [&] {
        auto markedTexts = MarkedText::collectForDocumentMarkers(m_renderer, m_visibleContent.selectableRange, MarkedText::PaintPhase::Decoration, m_paintInfo.paintBehavior);

        auto hasSpellingError = markedTexts.containsIf([](auto&& markedText) {
            return markedText.type == MarkedText::Type::SpellingError;
        });

        if (hasSpellingError) {
            CheckedPtr spellingErrorStyle = m_renderer->spellingErrorPseudoStyle();
            if (spellingErrorStyle)
                return !spellingErrorStyle->textDecorationLineInEffect().isNone();
        }

        auto hasGrammarError = markedTexts.containsIf([](auto&& markedText) {
            return markedText.type == MarkedText::Type::GrammarError;
        });

        if (hasGrammarError) {
            CheckedPtr grammarErrorStyle = m_renderer->grammarErrorPseudoStyle();
            if (grammarErrorStyle)
                return !grammarErrorStyle->textDecorationLineInEffect().isNone();
        }

        return false;
    };

    auto hasSelectionDecoration = [&] {
        if (!shouldPaintSelectionForeground)
            return false;
        CheckedPtr selectionStyle = m_renderer->selectionPseudoStyle();
        return selectionStyle && !selectionStyle->textDecorationLineInEffect().isNone();
    };

    auto hasDecoration = hasTextDecoration || hasHighlightDecoration || hasSpellingOrGrammarDecoration() || hasSelectionDecoration();

    auto contentMayNeedStyledMarkedText = [&] {
        if (hasDecoration)
            return true;
        if (shouldPaintSelectionForeground)
            return true;
        if (auto* markers = m_document->markersIfExists(); markers && markers->hasMarkers())
            return true;
        if (m_document->hasHighlight())
            return true;
        return false;
    };
    auto startPosition = m_visibleContent.selectableRange.clamp(textBox().start());
    auto endPosition = m_visibleContent.selectableRange.clamp(textBox().end());

    if (!contentMayNeedStyledMarkedText()) {
        auto markedText = MarkedText { startPosition, endPosition, MarkedText::Type::Unmarked };
        auto styledMarkedText = StyledMarkedText { markedText, StyledMarkedText::computeStyleForUnmarkedMarkedText(m_renderer, m_style, m_isFirstLine, m_paintInfo) };
        paintCompositionForeground(styledMarkedText);
        return;
    }

    Vector<MarkedText> markedTexts;
    if (m_paintInfo.phase != PaintPhase::Selection) {
        // The marked texts for the gaps between document markers and selection are implicitly created by subdividing the entire line.
        markedTexts.append({ startPosition, endPosition, MarkedText::Type::Unmarked });

        if (!m_isPrinting) {
            markedTexts.appendVector(MarkedText::collectForDocumentMarkers(m_renderer, m_visibleContent.selectableRange, MarkedText::PaintPhase::Foreground, m_paintInfo.paintBehavior));
            markedTexts.appendVector(MarkedText::collectForHighlights(m_renderer, m_visibleContent.selectableRange, MarkedText::PaintPhase::Foreground));

            bool shouldPaintDraggedContent = !(m_paintInfo.paintBehavior.contains(PaintBehavior::ExcludeSelection));
            if (shouldPaintDraggedContent) {
                auto markedTextsForDraggedContent = MarkedText::collectForDraggedAndTransparentContent(DocumentMarkerType::DraggedContent, m_renderer, m_visibleContent.selectableRange);
                if (!markedTextsForDraggedContent.isEmpty()) {
                    shouldPaintSelectionForeground = false;
                    markedTexts.appendVector(WTF::move(markedTextsForDraggedContent));
                }
            }
            auto markedTextsForTransparentContent = MarkedText::collectForDraggedAndTransparentContent(DocumentMarkerType::TransparentContent, m_renderer, m_visibleContent.selectableRange);
            if (!markedTextsForTransparentContent.isEmpty())
                markedTexts.appendVector(WTF::move(markedTextsForTransparentContent));

            markedTexts.appendVector(MarkedText::collectForDictationStreamingOpacity(m_renderer, m_visibleContent.selectableRange));
        }
    }
    // The selection marked text acts as a placeholder when computing the marked texts for the gaps...
    if (shouldPaintSelectionForeground) {
        ASSERT(!m_isPrinting);
        auto selectionMarkedText = createMarkedTextFromSelectionInBox();
        if (!selectionMarkedText.isEmpty())
            markedTexts.append(WTF::move(selectionMarkedText));
    }

    auto styledMarkedTexts = StyledMarkedText::subdivideAndResolve(markedTexts, m_renderer, m_isFirstLine, m_paintInfo);

    // ... now remove the selection marked text if we are excluding selection.
    if (!m_isPrinting && m_paintInfo.paintBehavior.contains(PaintBehavior::ExcludeSelection)) {
        styledMarkedTexts.removeAllMatching([](const StyledMarkedText& markedText) {
            return markedText.type == MarkedText::Type::Selection;
        });
    }

    if (hasDecoration && m_paintInfo.phase != PaintPhase::Selection) {
        unsigned length = m_visibleContent.textRun.length();
        unsigned selectionStart = 0;
        unsigned selectionEnd = 0;
        if (m_haveSelection)
            std::tie(selectionStart, selectionEnd) = selectionStartEnd();

        FloatRect textDecorationSelectionClipOutRect;
        if ((m_paintInfo.paintBehavior.contains(PaintBehavior::ExcludeSelection)) && selectionStart < selectionEnd && selectionEnd <= length) {
            textDecorationSelectionClipOutRect = m_paintRect;
            float logicalWidthBeforeRange;
            float logicalWidthAfterRange;
            float logicalSelectionWidth = fontCascade().widthOfTextRange(m_visibleContent.textRun, selectionStart, selectionEnd, logicalWidthBeforeRange, logicalWidthAfterRange);
            // FIXME: Do we need to handle vertical bottom to top text?
            if (!textBox().isHorizontal()) {
                textDecorationSelectionClipOutRect.move(0, logicalWidthBeforeRange);
                textDecorationSelectionClipOutRect.setHeight(logicalSelectionWidth);
            } else if (textBox().direction() == TextDirection::RTL) {
                textDecorationSelectionClipOutRect.move(logicalWidthAfterRange, 0);
                textDecorationSelectionClipOutRect.setWidth(logicalSelectionWidth);
            } else {
                textDecorationSelectionClipOutRect.move(logicalWidthBeforeRange, 0);
                textDecorationSelectionClipOutRect.setWidth(logicalSelectionWidth);
            }
        }

        // Coalesce styles of adjacent marked texts to minimize the number of drawing commands.
        auto coalescedStyledMarkedTexts = StyledMarkedText::coalesceAdjacentWithEqualDecorations(styledMarkedTexts);

        for (auto& markedText : coalescedStyledMarkedTexts) {
            unsigned startOffset = markedText.startOffset;
            unsigned endOffset = markedText.endOffset;
            if (startOffset < endOffset) {
                // Avoid measuring the text when the entire line box is selected as an optimization.
                auto snappedPaintRect = snapRectToDevicePixelsWithWritingDirection(LayoutRect { m_paintRect }, m_renderer->documentState().deviceScaleFactor, m_visibleContent.textRun.ltr());
                if (startOffset || endOffset != m_visibleContent.textRun.length()) {
                    LayoutRect selectionRect = { m_paintRect.x(), m_paintRect.y(), m_paintRect.width(), m_paintRect.height() };
                    fontCascade().adjustSelectionRectForText(m_renderer->canUseSimplifiedTextMeasuring(), m_visibleContent.textRun, selectionRect, startOffset, endOffset);
                    snappedPaintRect = snapRectToDevicePixelsWithWritingDirection(selectionRect, m_renderer->documentState().deviceScaleFactor, m_visibleContent.textRun.ltr());
                }
                auto decorationPaintRect = writingMode().isHorizontal() ? FloatRect { snappedPaintRect.x(), m_paintRect.y(), snappedPaintRect.width(), snappedPaintRect.height() } : snappedPaintRect;
                auto decorationPainter = createDecorationPainter(markedText, textDecorationSelectionClipOutRect);
                paintBackgroundDecorations(decorationPainter, markedText, decorationPaintRect);
                paintCompositionForeground(markedText);
                paintForegroundDecorations(decorationPainter, markedText, decorationPaintRect);
            }
        }
    } else {
        // Coalesce styles of adjacent marked texts to minimize the number of drawing commands.
        auto coalescedStyledMarkedTexts = StyledMarkedText::coalesceAdjacentWithEqualForeground(styledMarkedTexts);

        if (coalescedStyledMarkedTexts.isEmpty())
            return;

        for (auto& markedText : coalescedStyledMarkedTexts)
            paintCompositionForeground(markedText);
    }
}

void TextBoxPainter::paintBackgroundFill()
{
    // Composition, highlights and other marked text cover the content, while the selection uses the line's selection extent.
    auto lineBox = makeIterator()->lineBox();
    auto contentLogicalTop = lineBox.contentAreaLogicalTopAdjustedForPrecedingLineBox();
    auto contentLogicalBottom = lineBox.contentAreaLogicalBottomAdjustedForFollowingLineBox();

    if (m_containsComposition && !m_compositionWithCustomUnderlines) {
        Ref editor = protect(m_renderer->frame())->editor();

        if (editor->compositionUsesCustomHighlights()) {
            for (auto& highlight : editor->customCompositionHighlights()) {
                if (!highlight.backgroundColor)
                    continue;

                if (highlight.endOffset <= textBox().start())
                    continue;

                if (highlight.startOffset >= textBox().end())
                    break;

                auto [clampedStart, clampedEnd] = m_visibleContent.selectableRange.clamp(highlight.startOffset, highlight.endOffset);
                paintBackgroundFillForRange(clampedStart, clampedEnd, contentLogicalTop, contentLogicalBottom, *highlight.backgroundColor, BackgroundStyle::Rounded);

                if (highlight.endOffset > textBox().end())
                    break;
            }
        } else {
            auto [clampedStart, clampedEnd] = m_visibleContent.selectableRange.clamp(editor->compositionStart(), editor->compositionEnd());
            paintBackgroundFillForRange(clampedStart, clampedEnd, contentLogicalTop, contentLogicalBottom, CompositionHighlight::defaultCompositionFillColor, BackgroundStyle::Normal);
        }
    }

    Vector<MarkedText> markedTexts;
    markedTexts.appendVector(MarkedText::collectForDocumentMarkers(m_renderer, m_visibleContent.selectableRange, MarkedText::PaintPhase::Background, m_paintInfo.paintBehavior));
    markedTexts.appendVector(MarkedText::collectForHighlights(m_renderer, m_visibleContent.selectableRange, MarkedText::PaintPhase::Background));

    auto styledMarkedTexts = StyledMarkedText::subdivideAndResolve(markedTexts, m_renderer, m_isFirstLine, m_paintInfo);

    // Coalesce styles of adjacent marked texts to minimize the number of drawing commands.
    auto coalescedStyledMarkedTexts = StyledMarkedText::coalesceAdjacentWithEqualBackground(styledMarkedTexts);
    for (auto& markedText : coalescedStyledMarkedTexts)
        paintBackgroundFillForRange(markedText.startOffset, markedText.endOffset, contentLogicalTop, contentLogicalBottom, markedText.style.backgroundColor, BackgroundStyle::Normal);

#if ENABLE(TEXT_SELECTION)
    auto hasSelectionWithNonCustomUnderline = m_haveSelection && !m_compositionWithCustomUnderlines;
    if (hasSelectionWithNonCustomUnderline && !m_paintInfo.context().paintingDisabled()) {
        auto selectionMarkedText = createMarkedTextFromSelectionInBox();
        if (!selectionMarkedText.isEmpty()) {
            auto selectionLogicalTop = LineSelection::logicalTopAdjustedForPrecedingBlock(lineBox);
            auto selectionLogicalBottom = LineSelection::logicalBottom(lineBox);
            auto selectionMarkedTexts = Vector<MarkedText>::from(WTF::move(selectionMarkedText));
            for (auto& markedText : StyledMarkedText::subdivideAndResolve(selectionMarkedTexts, m_renderer, m_isFirstLine, m_paintInfo))
                paintBackgroundFillForRange(markedText.startOffset, markedText.endOffset, selectionLogicalTop, selectionLogicalBottom, markedText.style.backgroundColor, BackgroundStyle::Selection);
        }
    }
#endif
}

LayoutRect TextBoxPainter::backgroundRectForRange(unsigned startOffset, unsigned endOffset, float logicalTop, float logicalBottom) const
{
    float boxWidth = m_visibleContent.logicalRect.width();
    float textSpaceStart = 0;
    float textSpaceEnd = boxWidth;

    bool rangeReachesVisualLeft = m_visibleContent.textRun.ltr() ? !startOffset : endOffset == m_visibleContent.textRun.length();
    bool rangeReachesVisualRight = m_visibleContent.textRun.ltr() ? endOffset == m_visibleContent.textRun.length() : !startOffset;
    if (!rangeReachesVisualLeft || !rangeReachesVisualRight) {
        auto runLeft = LayoutUnit { m_paintRect.x() };
        auto measuredRect = measuredSelectionRectForRange(startOffset, endOffset);
        if (!rangeReachesVisualLeft)
            textSpaceStart = (measuredRect.x() - runLeft).toFloat();
        if (!rangeReachesVisualRight)
            textSpaceEnd = (measuredRect.maxX() - runLeft).toFloat();
    }

    float inlineStart = m_visibleContent.logicalRect.x() + textSpaceStart;
    float inlineEnd = m_visibleContent.logicalRect.x() + textSpaceEnd;
    if (!textBox().isHorizontal() && textBox().writingMode().isLineOverLeft()) {
        inlineStart = m_visibleContent.logicalRect.x() + boxWidth - textSpaceEnd;
        inlineEnd = m_visibleContent.logicalRect.x() + boxWidth - textSpaceStart;
    }

    auto logicalRect = LineSelection::logicalRectForPainting({ FloatPoint { inlineStart, logicalTop }, FloatPoint { inlineEnd, logicalBottom } });
    return textBox().formattingContextRoot().logicalRectToPhysicalRect(m_paintOffset, logicalRect);
}

LayoutRect TextBoxPainter::measuredSelectionRectForRange(unsigned startOffset, unsigned endOffset) const
{
    // Note that if the text is truncated, we let the thing being painted in the truncation
    // draw its own highlight.
    auto rect = LayoutRect { LayoutUnit(m_paintRect.x()), LayoutUnit(m_paintRect.y()), LayoutUnit(m_visibleContent.logicalRect.width()), LayoutUnit(m_visibleContent.logicalRect.height()) };

    if (isInsideShapedContent()) {
        auto shapedContent = ShapedContent { };

        buildTextForShaping(shapedContent, makeIterator(), true);
        if (shapedContent.text.isEmpty()) {
            fontCascade().adjustSelectionRectForText(m_renderer->canUseSimplifiedTextMeasuring(), m_visibleContent.textRun, rect, startOffset, endOffset);
            return rect;
        }
        rect.setX(rect.x() - shapedContent.textBoxVisualLeft);
        auto rangeLength = endOffset - startOffset;
        auto adjustedStartOffset = shapedContent.textBoxStartOffset + startOffset;

        auto expansion = m_textBox.displayBox().expansion();
        auto paintRect = m_paintRect;
        paintRect.shiftXEdgeTo(shapedContent.visualLeft);
        auto run = TextRun { shapedContent.text, {
            .direction = m_textBox.direction(),
            .directionalOverride = m_style->rtlOrdering() == Order::Visual,
            .spacing = {
                .xPos = paintRect.x(),
                .expansion = expansion.horizontalExpansion,
                .expansionBehavior = expansion.behavior,
            },
        } };

        fontCascade().adjustSelectionRectForText(false, run, rect, adjustedStartOffset, adjustedStartOffset + rangeLength);
        return rect;
    }

    fontCascade().adjustSelectionRectForText(m_renderer->canUseSimplifiedTextMeasuring(), m_visibleContent.textRun, rect, startOffset, endOffset);
    return rect;
}

void TextBoxPainter::paintBackgroundFillForRange(unsigned startOffset, unsigned endOffset, float logicalTop, float logicalBottom, const Color& color, BackgroundStyle backgroundStyle)
{
    if (startOffset >= endOffset)
        return;

    GraphicsContext& context = m_paintInfo.context();
    GraphicsContextStateSaver stateSaver { context };
    updateGraphicsContext(context, TextStyle { color }); // Don't draw text at all!

    auto backgroundRect = snapRectToDevicePixels(backgroundRectForRange(startOffset, endOffset, logicalTop, logicalBottom), m_renderer->documentState().deviceScaleFactor);
    if (!textBox().isHorizontal() && !m_isCombinedText) {
        auto glyphRotation = textBox().writingMode().isLineOverLeft() ? RotationDirection::Counterclockwise : RotationDirection::Clockwise;
        if (auto inverseRotation = rotation(m_paintRect, glyphRotation).inverse())
            backgroundRect = inverseRotation->mapRect(backgroundRect);
    }
    if (backgroundStyle == BackgroundStyle::Rounded) {
        backgroundRect.expand(-1, -1);
        backgroundRect.move(0.5, 0.5);
        context.fillRoundedRect(FloatRoundedRect { backgroundRect, CornerRadii { 2 } }, color);
        return;
    }

    if (backgroundStyle == BackgroundStyle::Selection) {
        fillSelectionRect(m_paintInfo, backgroundRect, color);
        return;
    }

    context.fillRect(backgroundRect, color);
}

NODELETE static bool isTransparent(const StyledMarkedText& markedText)
{
    switch (markedText.type) {
    case MarkedText::Type::DraggedContent:
    case MarkedText::Type::TransparentContent:
    case MarkedText::Type::DictationStreamingOpacity:
        return true;

    default:
        return false;
    }
}

bool TextBoxPainter::hasSynthesizedGlyph() const
{
    CheckedPtr inlineTextBox = dynamicDowncast<Layout::InlineTextBox>(m_textBox.displayBox().layoutBox());
    return inlineTextBox && inlineTextBox->hasSynthesizedGlyph();
}

void TextBoxPainter::paintSynthesizedGlyph()
{
    // Drawn from the font metrics rather than from the character the counter style produced, matching the width TextUtil::width reserved for it.
    CheckedRef fontMetrics = m_style->metricsOfPrimaryFont();
    auto ascent = fontMetrics->ascent();
    auto bulletWidth = Layout::InlineTextBox::listBulletSize(ascent);

    auto& context = m_paintInfo.context();
    auto color = m_style->visitedDependentTextFillColorApplyingColorFilter();
    context.setFillColor(color);
    context.setStrokeColor(color);
    context.setStrokeStyle(StrokeStyle::SolidStroke);

    // Check 'content' before 'list-style-type'.
    if (auto contentGlyph = m_renderer->layoutBox().contentGlyph()) {
        auto fontSize = m_style->fontCascade().size();
        auto size = fontSize / 4;
        FloatPoint center { Layout::InlineTextBox::contentGlyphAdvanceRatio * fontSize / 2, fontMetrics->ascent(FontBaseline::Central) };
        center.moveBy(m_paintRect.location());

        bool shouldFlip = (*contentGlyph == SynthesizedGlyph::PickerDown) == textBox().writingMode().isLineInverted();
        GraphicsContextStateSaver stateSaver(context);
        if (shouldFlip)
            context.concatCTM(AffineTransform { }.translate(center.x(), center.y()).rotate(180).translate(-center.x(), -center.y()));

        context.setLineCap(LineCap::Butt);
        context.setLineJoin(LineJoin::Miter);
        context.setStrokeThickness(std::max(1.0f, fontSize * 0.05f));

        // A chevron's optical center is offset, so shift it by a quarter of the glyph size.
        center.move(0, size / 4);
        // Draw chevron pointing down.
        Path chevron;
        chevron.moveTo({ center.x() - size, center.y() - size / 2 });
        chevron.addLineTo({ center.x(), center.y() + size / 2 });
        chevron.addLineTo({ center.x() + size, center.y() - size / 2 });
        context.strokePath(chevron);
        return;
    }

    auto markerRect = FloatRect { 1, 3 * (ascent - ascent * 2 / 3) / 2, bulletWidth, bulletWidth };
    markerRect.moveBy(m_paintRect.location());

    auto listStyleType = m_style->listStyleType();
    if (listStyleType.isDisc())
        context.fillEllipse(markerRect);
    else if (listStyleType.isSquare())
        context.fillRect(markerRect);
    else if (listStyleType.isCircle()) {
        context.setStrokeThickness(1.0f);
        context.strokeEllipse(markerRect);
    } else
        ASSERT_NOT_REACHED();
}

void TextBoxPainter::paintForeground(const StyledMarkedText& markedText)
{
    if (markedText.startOffset >= markedText.endOffset)
        return;

    auto& context = m_paintInfo.context();
    const FontCascade& font = fontCascade();

    float emphasisMarkOffset = 0;
    auto emphasisExistsAndIsAbove = emphasisMarkExistsAndIsAbove(m_renderer, m_style);
    auto& emphasisMark = emphasisExistsAndIsAbove ? m_style->textEmphasisStyle().markString() : nullAtom();
    if (!emphasisMark.isEmpty()) {
        emphasisMarkOffset = *emphasisExistsAndIsAbove ? -font.metricsOfPrimaryFont().ascent() - font.emphasisMarkDescent(emphasisMark) : font.metricsOfPrimaryFont().descent() + font.emphasisMarkAscent(emphasisMark);
        if (writingMode().isHorizontal()) {
            // Round the exact position of the marks, like the text origin.
            auto deviceScaleFactor = m_renderer->documentState().deviceScaleFactor;
            auto baseline = m_paintRect.y() + m_style->metricsOfPrimaryFont().ascent();
            emphasisMarkOffset = roundToDevicePixel(LayoutUnit { baseline + emphasisMarkOffset }, deviceScaleFactor) - roundToDevicePixel(LayoutUnit { baseline }, deviceScaleFactor);
        }
    }

    TextPainter textPainter {
        context,
        font,
        m_style,
        markedText.style.textStyles,
        markedText.style.textShadow,
        (!markedText.style.textShadow.isNone() && !m_style->appleColorFilter().isNone()) ? m_style->appleColorFilter() : Style::AppleColorFilter::none(),
        emphasisMark,
        emphasisMarkOffset,
        m_isCombinedText
    };

    bool isTransparentMarkedText = isTransparent(markedText);
    GraphicsContextStateSaver stateSaver(context, markedText.style.textStyles.strokeWidth > 0 || isTransparentMarkedText);
    if (isTransparentMarkedText)
        context.setAlpha(markedText.style.alpha);
    updateGraphicsContext(context, markedText.style.textStyles);

    if (isInsideShapedContent() && paintForegroundForShapeRange(textPainter))
        return;

    // Backgrounds paint before all text, so clip a stroked partial segment to its forward edge to keep its stroke overflow off a following highlight's background (adjacent inline boxes composite this way); the slack leaves the other edges effectively unclipped.
    GraphicsContextStateSaver clipStateSaver(context, false);
    if (markedText.style.textStyles.strokeWidth > 0 && markedText.endOffset < m_visibleContent.textRun.length()) {
        LayoutRect segmentRect { m_paintRect };
        fontCascade().adjustSelectionRectForText(m_renderer->canUseSimplifiedTextMeasuring(), m_visibleContent.textRun, segmentRect, markedText.startOffset, markedText.endOffset);
        auto snapped = snapRectToDevicePixelsWithWritingDirection(segmentRect, m_renderer->documentState().deviceScaleFactor, m_visibleContent.textRun.ltr());
        static constexpr float overflowSlack = 4096;
        bool ltr = m_visibleContent.textRun.ltr();
        FloatRect clipRect;
        if (writingMode().isHorizontal()) {
            float minX = ltr ? m_paintRect.x() - overflowSlack : snapped.x();
            float maxX = ltr ? snapped.maxX() : m_paintRect.maxX() + overflowSlack;
            clipRect = { minX, m_paintRect.y() - overflowSlack, maxX - minX, m_paintRect.height() + 2 * overflowSlack };
        } else {
            float minY = ltr ? m_paintRect.y() - overflowSlack : snapped.y();
            float maxY = ltr ? snapped.maxY() : m_paintRect.maxY() + overflowSlack;
            clipRect = { m_paintRect.x() - overflowSlack, minY, m_paintRect.width() + 2 * overflowSlack, maxY - minY };
        }
        clipStateSaver.save();
        context.clip(clipRect);
    }

    textPainter.setGlyphDisplayListIfNeeded(textBox().displayBox(), m_paintInfo, m_style, m_visibleContent.textRun);
    // TextPainter wants the box rectangle and text origin of the entire line box.
    textPainter.paintRange(m_visibleContent.textRun, m_paintRect, textOriginFromPaintRect(m_paintRect), markedText.startOffset, markedText.endOffset);
}

bool TextBoxPainter::paintForegroundForShapeRange(TextPainter& textPainter)
{
    ASSERT(m_renderer->pageSettings().textShapingAcrossInlineBoxes);
    ASSERT(m_textBox.direction() == TextDirection::RTL);

    auto& context = m_paintInfo.context();

    auto clipRect = [&] {
        // We could also just use ink overflow here but since non-range painting
        // sets up no clipping, we should not do that either here.
        auto rect = FloatRect::infiniteRect();
        rect.setX(m_paintRect.x());
        // Note that this is RTL direction.
        auto& textContent = m_textBox.displayBox().text();
        if (!textContent.isAtShapingBoundaryStart())
            rect.setWidth(m_paintRect.width());
        // FIXME: Setup a semi-inifite rect for the (visually) first box where x is -inifite with fixed maxX.
        return rect;
    };
    GraphicsContextStateSaver stateSaver(context);
    context.clip(clipRect());
    auto shapedContent = ShapedContent { };
    buildTextForShaping(shapedContent, makeIterator());

    if (shapedContent.text.isEmpty())
        return false;

    auto paintRect = m_paintRect;
    paintRect.shiftXEdgeTo(m_paintOffset.x() + shapedContent.visualLeft);

    auto expansion = m_textBox.displayBox().expansion();
    auto run = TextRun { shapedContent.text, {
        .direction = m_textBox.direction(),
        .directionalOverride = m_style->rtlOrdering() == Order::Visual,
        .spacing = {
            .xPos = paintRect.x(),
            .expansion = expansion.horizontalExpansion,
            .expansionBehavior = expansion.behavior,
            .isDisabled = true,
        },
    } };

    textPainter.paintRange(run, paintRect, textOriginFromPaintRect(paintRect), 0, shapedContent.text.length());
    return true;
}

TextDecorationPainter TextBoxPainter::createDecorationPainter(const StyledMarkedText& markedText, const FloatRect& clipOutRect)
{
    auto& context = m_paintInfo.context();

    updateGraphicsContext(context, markedText.style.textStyles);

    // Note that if the text is truncated, we let the thing being painted in the truncation
    // draw its own decoration.
    GraphicsContextStateSaver stateSaver { context, false };
    bool isTransparentContent = isTransparent(markedText);
    if (isTransparentContent || !clipOutRect.isEmpty()) {
        stateSaver.save();
        if (isTransparentContent)
            context.setAlpha(markedText.style.alpha);
        if (!clipOutRect.isEmpty())
            context.clipOut(clipOutRect);
    }

    // Create painter
    return {
        context,
        fontCascade(),
        markedText.style.textShadow,
        (!markedText.style.textShadow.isNone() && !m_style->appleColorFilter().isNone()) ? m_style->appleColorFilter() : Style::AppleColorFilter::none(),
        m_renderer->documentState().printing,
        writingMode()
    };
}

static inline float computedAutoTextDecorationThickness(const Style::ComputedStyle& styleToUse, float deviceScaleFactor)
{
    return ceilToDevicePixel(Style::TextDecorationThickness { CSS::Keyword::Auto { } }.resolve(styleToUse), deviceScaleFactor);
}

static inline float resolveTextDecorationThicknessForPaintingBox(const std::optional<Style::TextDecorationThickness>& originatorThickness, const Style::ComputedStyle& paintingBoxStyle, float deviceScaleFactor)
{
    // The originator's text-decoration-thickness propagates to descendants and is resolved against the painting
    // box so its font size and zoom apply. When the originator did not specify a thickness, fall back to auto.
    auto thickness = originatorThickness.value_or(Style::TextDecorationThickness { CSS::Keyword::Auto { } });
    return ceilToDevicePixel(thickness.resolve(paintingBoxStyle), deviceScaleFactor);
}

static inline float computedLinethroughCenter(const Style::ComputedStyle& styleToUse, float textDecorationThickness, float autoTextDecorationThickness)
{
    auto center = 2 * styleToUse.metricsOfPrimaryFont().ascent() / 3 + autoTextDecorationThickness / 2;
    return center - textDecorationThickness / 2;
}

static inline Style::TextDecorationLine computedTextDecorationType(const Style::ComputedStyle& style, const TextDecorationPainter::Styles& textDecorationStyles)
{
    auto textDecorations = style.textDecorationLineInEffect();
    textDecorations.addOrReplaceIfNotNone(TextDecorationPainter::textDecorationsInEffectForStyle(textDecorationStyles));
    return textDecorations;
}

NODELETE static inline CheckedRef<const Style::ComputedStyle> decoratingBoxStyleForInlineBox(const InlineIterator::InlineBox& inlineBox, bool isFirstLine)
{
    if (!inlineBox.isRootInlineBox())
        return inlineBox.style();
    // "When specified on or propagated to a block container that establishes an inline formatting context, the decorations are propagated to an anonymous
    // inline box that wraps all the in-flow inline-level children of the block container"
    // https://drafts.csswg.org/css-text-decor-4/#line-decoration
    // Sadly we don't have the concept of anonymous inline box for all inline-level chidren when content forces us to generate anonymous block containers.
    for (const RenderElement* ancestor = &inlineBox.renderer(); ancestor; ancestor = ancestor->parent()) {
        if (!ancestor->isAnonymous())
            return isFirstLine ? ancestor->firstLineStyle() : ancestor->style();
    }
    ASSERT_NOT_REACHED();
    return inlineBox.style();
}

static inline bool isAlwaysDecoratingBoxForBackground(const InlineIterator::InlineBox& inlineBox)
{
    // <font> and <a> are always considered decorating boxes, so a propagated under/overline is drawn at their
    // position, not only at the root inline box.
    RefPtr element = inlineBox.renderer().element();
    return element && (is<HTMLAnchorElement>(*element) || element->hasTagName(HTMLNames::fontTag));
}

static inline bool isDecoratingBoxForBackground(const InlineIterator::InlineBox& inlineBox, const Style::ComputedStyle& styleToUse)
{
    if (isAlwaysDecoratingBoxForBackground(inlineBox))
        return true;
    return styleToUse.textDecorationLine().containsAny({ Style::TextDecorationLine::Flag::Underline, Style::TextDecorationLine::Flag::Overline })
        || (inlineBox.isRootInlineBox() && styleToUse.textDecorationLineInEffect().containsAny({ Style::TextDecorationLine::Flag::Underline, Style::TextDecorationLine::Flag::Overline }));
}

static inline bool isDecoratingBoxForForeground(const InlineIterator::InlineBox& inlineBox, const Style::ComputedStyle& styleToUse)
{
    // Line-through has no <a>/<font> always-decorating quirk (that is an under/overline behavior). A box
    // establishes line-through when its own style sets it, or - for the root inline box - when it is in effect.
    return styleToUse.textDecorationLine().containsAny({ Style::TextDecorationLine::Flag::LineThrough })
        || (inlineBox.isRootInlineBox() && styleToUse.textDecorationLineInEffect().containsAny({ Style::TextDecorationLine::Flag::LineThrough }));
}

void TextBoxPainter::collectDecoratingBoxesForBackgroundPainting(DecoratingBoxList& decoratingBoxList, const InlineIterator::TextBoxIterator& textBox, const FloatRect& textBoxRect, const TextDecorationPainter::Styles& overrideDecorationStyle)
{
    auto parentInlineBox = textBox->parentInlineBox();
    if (!parentInlineBox) {
        ASSERT_NOT_REACHED();
        return;
    }

    auto textBoxLocation = textBoxRect.location();
    auto decorationWidth = textBoxRect.width();
    if (parentInlineBox->isRootInlineBox()) {
        CheckedRef rootStyle = decoratingBoxStyleForInlineBox(*parentInlineBox, m_isFirstLine);
        decoratingBoxList.append({ parentInlineBox, rootStyle, overrideDecorationStyle, textBoxLocation, decorationWidth });
        // The highlight overlay's decoration layers over the originating box's own decoration rather than replacing it.
        auto rootDecorationStyle = TextDecorationPainter::stylesForRenderer(protect(parentInlineBox->renderer()), rootStyle->textDecorationLineInEffect(), m_isFirstLine);
        if (!rootStyle->textDecorationLineInEffect().isNone() && overrideDecorationStyle != rootDecorationStyle)
            decoratingBoxList.append({ parentInlineBox, rootStyle, rootDecorationStyle, textBoxLocation, decorationWidth });
        return;
    }

    if (writingMode().isLineInverted()) {
        // FIXME: underlineOffsetForTextBoxPainting returns incorrect value for vertical-lr.
        decoratingBoxList.append({ parentInlineBox, m_style.get(), overrideDecorationStyle, textBoxLocation, decorationWidth });
        return;
    }

    auto appendIfIsDecoratingBoxForBackground = [&](auto& inlineBox) {
        CheckedRef style = decoratingBoxStyleForInlineBox(*inlineBox, m_isFirstLine);
        auto computedDecorationStyle = TextDecorationPainter::stylesForRenderer(protect(inlineBox->renderer()), style->textDecorationLineInEffect(), m_isFirstLine);
        auto isParentInlineBox = &inlineBox == &parentInlineBox;

        if (inlineBox->isRubyBase()) {
            decorationWidth = inlineBox->logicalWidth();
            writingMode().isHorizontal() ? textBoxLocation.setX(m_paintOffset.x() + inlineBox->logicalLeft()) : textBoxLocation.setX(textBoxLocation.x() - (textBox->logicalLeft() - inlineBox->logicalLeft()));
        }

        // Some cases even non-decoration boxes may have some decoration pieces coming from the marked text (e.g. highlight).
        if (!isDecoratingBoxForBackground(*inlineBox, style) && (!isParentInlineBox || overrideDecorationStyle == computedDecorationStyle))
            return;

        auto decoratingBoxLocation = textBoxLocation;
        // Normally text box top is aligned with the parent inline box top (i.e. textBox->logicalTop() == parentInlineBox->logicalTop()) but when inline box sides are trimmed (see: text-box property)
        // inline box gets an offset while text box does not.
        if (&inlineBox->renderer() != &parentInlineBox->renderer()) {
            auto decoratingBoxContentBoxTop = inlineBox->logicalTop() + (!inlineBox->isRootInlineBox() ? protect(inlineBox->renderer())->borderAndPaddingBefore() : LayoutUnit(0_lu));
            SUPPRESS_MEMORY_UNSAFE_CAST auto parentInlineBoxContentBoxTop = parentInlineBox->logicalTop() + (!parentInlineBox->isRootInlineBox() ? parentInlineBox->renderer().borderAndPaddingBefore() : LayoutUnit(0_lu));
            decoratingBoxLocation.moveBy(FloatPoint { 0.f, decoratingBoxContentBoxTop - parentInlineBoxContentBoxTop + textBoxEdgeAdjustmentForUnderline(parentInlineBox->style()) });
        } else
            decoratingBoxLocation.moveBy(FloatPoint { 0.f, textBoxEdgeAdjustmentForUnderline(inlineBox->style()) });

        auto decorationStyles = [&] {
            auto styles = isParentInlineBox ? overrideDecorationStyle : computedDecorationStyle;
            if (inlineBox->isRootInlineBox() || isAlwaysDecoratingBoxForBackground(*inlineBox))
                return styles;

            // A non-root inline box only originates the decorations set on it directly. An underline or overline that
            // propagates through it is painted by the box that introduced it (an ancestor, ultimately the root inline
            // box; <a>/<font> are decorating boxes too), so this box must not paint it again at its own position.
            auto ownDecorations = style->textDecorationLine();
            if (!ownDecorations.hasUnderline() && (!isParentInlineBox || styles.underline == computedDecorationStyle.underline))
                styles.underline = { };
            if (!ownDecorations.hasOverline() && (!isParentInlineBox || styles.overline == computedDecorationStyle.overline))
                styles.overline = { };
            return styles;
        };

        decoratingBoxList.append({
            inlineBox,
            style,
            decorationStyles(),
            decoratingBoxLocation,
            decorationWidth
        });
    };

    // FIXME: Figure out if the decoration styles coming from the styled marked text should be used only on the closest inline box (direct parent).
    appendIfIsDecoratingBoxForBackground(parentInlineBox);
    for (auto ancestorInlineBox = parentInlineBox->parentInlineBox(); ancestorInlineBox; ancestorInlineBox = ancestorInlineBox->parentInlineBox()) {
        appendIfIsDecoratingBoxForBackground(ancestorInlineBox);
        if (ancestorInlineBox->isRootInlineBox())
            break;
    }
}

NODELETE static float autoTextDecorationInset(const Style::ComputedStyle& style)
{
    // A small UA-chosen inset (relative to font size) so that two adjacent identical underlined
    // elements do not appear to share a single continuous underline (important for e.g. Chinese,
    // where underlining is a form of punctuation).
    return style.usedFontSize() / 8;
}

struct DecoratingBoxFragmentInlineSizes {
    float preceding { 0.f };
    float current { 0.f };
    float following { 0.f };

    NODELETE float total() const { return preceding + current + following; }
};
NODELETE static DecoratingBoxFragmentInlineSizes decoratingBoxFragmentInlineSizes(const InlineIterator::InlineBox& decoratingInlineBox)
{
    auto inlineSizes = DecoratingBoxFragmentInlineSizes { .current = decoratingInlineBox.logicalWidth() };
    for (auto fragment = decoratingInlineBox.nextInlineBoxLineLeftward(); fragment; fragment.traverseInlineBoxLineLeftward())
        inlineSizes.preceding += fragment->logicalWidth();
    for (auto fragment = decoratingInlineBox.nextInlineBoxLineRightward(); fragment; fragment.traverseInlineBoxLineRightward())
        inlineSizes.following += fragment->logicalWidth();
    return inlineSizes;
}

std::pair<FloatPoint, float> TextBoxPainter::insetAdjustedDecorationLocationAndWidth(const DecoratingBox& decoratingBox, const StyledMarkedText& markedText) const
{
    auto boxOrigin = decoratingBox.location;
    auto width = decoratingBox.contentWidth;

    // text-decoration-inset and box-decoration-break are not inherited, but a decoration propagates from
    // the box that introduces it to the (possibly descendant) box that paints it, so they are resolved
    // from the originating box and carried on the decoration Styles (see collectStylesForRenderer()),
    // alongside the decoration color/thickness.
    auto& insetStyles = decoratingBox.textDecorationStyles;
    if (!insetStyles.inset)
        return { boxOrigin, width };
    auto& inset = *insetStyles.inset;

    auto& style = decoratingBox.style.get();
    auto writingMode = style.writingMode();
    auto decoratingInlineBox = decoratingBox.inlineBox;
    auto isSliced = insetStyles.boxDecorationBreak != BoxDecorationBreak::Clone;

    auto fragmentInlineSizes = isSliced ? decoratingBoxFragmentInlineSizes(*decoratingInlineBox) : DecoratingBoxFragmentInlineSizes { .current = decoratingInlineBox->logicalWidth() };
    auto autoValue = inset.isAuto() ? autoTextDecorationInset(style) : 0.f;
    auto percentageBasis = fragmentInlineSizes.total();
    auto startInset = inset.resolvedStart(style, autoValue, percentageBasis);
    auto endInset = inset.resolvedEnd(style, autoValue, percentageBasis);
    if (!startInset && !endInset)
        return { boxOrigin, width };

    // box-decoration-break: the start inset applies only to the first fragment's start edge and the
    // end inset only to the last fragment's end edge; for box-decoration-break: clone every fragment is
    // a complete box, so both endpoints are inset on every line.
    auto closedEdges = isSliced ? decoratingInlineBox->closedEdges() : RectEdges<bool>(true);
    auto hasLogicalStartEdge = closedEdges.start(writingMode);
    auto hasLogicalEndEdge = closedEdges.end(writingMode);

    auto insetForFragment = [](float inset, float inlineSizeToBoxEdge, bool ownsEdge) {
        if (inset > 0)
            return std::max(0.f, inset - inlineSizeToBoxEdge);
        return ownsEdge ? inset : 0.f;
    };
    startInset = insetForFragment(startInset, fragmentInlineSizes.preceding, hasLogicalStartEdge);
    endInset = insetForFragment(endInset, fragmentInlineSizes.following, hasLogicalEndEdge);
    auto startEdgeOnFragment = hasLogicalStartEdge || startInset > 0;
    auto endEdgeOnFragment = hasLogicalEndEdge || endInset > 0;

    bool isLTR = writingMode.isBidiLTR();

    auto textBox = makeIterator();
    bool ownsLineLeftEdge = !decoratingInlineBox || textBox == decoratingInlineBox->firstLeafBox();
    bool ownsLineRightEdge = !decoratingInlineBox || textBox == decoratingInlineBox->lastLeafBox();
    bool ownsLogicalStart = !markedText.startOffset;
    bool ownsLogicalEnd = markedText.endOffset == m_visibleContent.textRun.length();

    auto visualLeftInset = isLTR ? startInset : endInset;
    auto visualRightInset = isLTR ? endInset : startInset;
    auto leftEdgeOnFragment = isLTR ? startEdgeOnFragment : endEdgeOnFragment;
    auto rightEdgeOnFragment = isLTR ? endEdgeOnFragment : startEdgeOnFragment;
    float leftEdgeMove = leftEdgeOnFragment ? visualLeftInset : 0.f;
    float rightEdgeMove = rightEdgeOnFragment ? -visualRightInset : 0.f;

    // The part of the inset that moves both visual edges the same way is a shift of the whole decoration,
    // so every painted piece gets it and a symmetric inset stays rigid across bidi runs.
    // The rest is the extend/trim overhang, which only the piece reaching that visual edge gets, leaving
    // interior pieces (e.g. a superscript at another baseline) where they are for a pure extend/trim.
    float decorationInlineShift = (leftEdgeOnFragment && rightEdgeOnFragment) ? (leftEdgeMove + rightEdgeMove) / 2.f : 0.f;
    bool reachesVisualLeft = leftEdgeOnFragment && ownsLineLeftEdge && (isLTR ? ownsLogicalStart : ownsLogicalEnd);
    bool reachesVisualRight = rightEdgeOnFragment && ownsLineRightEdge && (isLTR ? ownsLogicalEnd : ownsLogicalStart);
    float leftOverhang = reachesVisualLeft ? leftEdgeMove - decorationInlineShift : 0.f;
    float rightOverhang = reachesVisualRight ? rightEdgeMove - decorationInlineShift : 0.f;

    float adjustedLeft = boxOrigin.x() + decorationInlineShift + leftOverhang;
    float adjustedRight = boxOrigin.x() + width + decorationInlineShift + rightOverhang;
    boxOrigin.setX(adjustedLeft);
    width = std::max(0.f, adjustedRight - adjustedLeft);
    return { boxOrigin, width };
}

void TextBoxPainter::paintBackgroundDecorations(TextDecorationPainter& decorationPainter, const StyledMarkedText& markedText, const FloatRect& textBoxPaintRect)
{
    if (m_isCombinedText)
        m_paintInfo.context().concatCTM(rotation(m_paintRect, RotationDirection::Clockwise));

    auto textRun = m_visibleContent.textRun.subRun(markedText.startOffset, markedText.endOffset - markedText.startOffset);

    auto textBox = makeIterator();
    auto decoratingBoxList = DecoratingBoxList { };
    collectDecoratingBoxesForBackgroundPainting(decoratingBoxList, textBox, textBoxPaintRect, markedText.style.textDecorationStyles);

    for (auto& decoratingBox : decoratingBoxList | std::views::reverse) {
        auto computedTextDecorationType = Paint::computedTextDecorationType(decoratingBox.style.get(), decoratingBox.textDecorationStyles);
        auto computedBackgroundDecorationGeometry = [&] {
            // text-decoration-thickness is set on the originating box and applies to every line that box paints,
            // so the per-line slots in textDecorationStyles all carry the same value. We pick whichever line
            // we're about to draw just so we have a populated slot to read; the others would do.
            auto& thicknessDecoration = computedTextDecorationType.hasUnderline() ? decoratingBox.textDecorationStyles.underline : computedTextDecorationType.hasOverline() ? decoratingBox.textDecorationStyles.overline : decoratingBox.textDecorationStyles.linethrough;
            auto textDecorationThickness = resolveTextDecorationThicknessForPaintingBox(thicknessDecoration.thickness, decoratingBox.style.get(), m_renderer->documentState().deviceScaleFactor);
            auto underlineOffset = [&] {
                if (!computedTextDecorationType.hasUnderline())
                    return 0.f;
                auto baseOffset = underlineOffsetForTextBoxPainting(*decoratingBox.inlineBox, decoratingBox.style.get(), decoratingBox.textDecorationStyles.underlineOffset);
                auto wavyOffset = decoratingBox.textDecorationStyles.underline.decorationStyle == TextDecorationStyle::Wavy ? wavyOffsetFromDecoration() : 0.f;
                return baseOffset + wavyOffset;
            };
            auto autoTextDecorationThickness = computedAutoTextDecorationThickness(decoratingBox.style.get(), m_renderer->documentState().deviceScaleFactor);
            auto overlineOffset = [&] {
                if (!computedTextDecorationType.hasOverline())
                    return 0.f;
                auto baseOffset = overlineOffsetForTextBoxPainting(*decoratingBox.inlineBox, decoratingBox.style.get());
                baseOffset += (autoTextDecorationThickness - textDecorationThickness);
                auto wavyOffset = decoratingBox.textDecorationStyles.overline.decorationStyle == TextDecorationStyle::Wavy ? wavyOffsetFromDecoration() : 0.f;
                return baseOffset - wavyOffset;
            };

            auto [insetBoxOrigin, insetWidth] = insetAdjustedDecorationLocationAndWidth(decoratingBox, markedText);
            return TextDecorationPainter::BackgroundDecorationGeometry {
                textOriginFromPaintRect(textBoxPaintRect),
                insetBoxOrigin,
                insetWidth,
                textDecorationThickness,
                underlineOffset(),
                overlineOffset(),
                computedLinethroughCenter(decoratingBox.style.get(), textDecorationThickness, autoTextDecorationThickness),
                decoratingBox.style->metricsOfPrimaryFont().ascent() + 2.f,
                wavyStrokeParameters(decoratingBox.style->usedFontSize())
            };
        };

        decorationPainter.paintBackgroundDecorations(m_style, textRun, computedBackgroundDecorationGeometry(), computedTextDecorationType, decoratingBox.textDecorationStyles, m_renderer->documentState().deviceScaleFactor);
    }

    if (m_isCombinedText)
        m_paintInfo.context().concatCTM(rotation(m_paintRect, RotationDirection::Counterclockwise));
}

void TextBoxPainter::collectDecoratingBoxesForForegroundPainting(DecoratingBoxList& decoratingBoxList, const InlineIterator::TextBoxIterator& textBox, const FloatRect& textBoxRect, const TextDecorationPainter::Styles& overrideDecorationStyle)
{
    auto parentInlineBox = textBox->parentInlineBox();
    if (!parentInlineBox) {
        ASSERT_NOT_REACHED();
        return;
    }

    auto textBoxLocation = textBoxRect.location();
    auto decorationWidth = textBoxRect.width();
    if (parentInlineBox->isRootInlineBox()) {
        CheckedRef rootStyle = decoratingBoxStyleForInlineBox(*parentInlineBox, m_isFirstLine);
        decoratingBoxList.append({ parentInlineBox, rootStyle, overrideDecorationStyle, textBoxLocation, decorationWidth });
        // The highlight overlay's decoration layers over the originating box's own decoration rather than replacing it.
        auto rootDecorationStyle = TextDecorationPainter::stylesForRenderer(protect(parentInlineBox->renderer()), rootStyle->textDecorationLineInEffect(), m_isFirstLine);
        if (!rootStyle->textDecorationLineInEffect().isNone() && overrideDecorationStyle != rootDecorationStyle)
            decoratingBoxList.append({ parentInlineBox, rootStyle, rootDecorationStyle, textBoxLocation, decorationWidth });
        return;
    }

    auto appendIfIsDecoratingBoxForForeground = [&](auto& inlineBox) {
        CheckedRef style = decoratingBoxStyleForInlineBox(*inlineBox, m_isFirstLine);
        auto computedDecorationStyle = TextDecorationPainter::stylesForRenderer(protect(inlineBox->renderer()), style->textDecorationLineInEffect(), m_isFirstLine);
        auto isParentInlineBox = &inlineBox == &parentInlineBox;

        if (!isDecoratingBoxForForeground(*inlineBox, style) && (!isParentInlineBox || overrideDecorationStyle == computedDecorationStyle))
            return;

        // Unlike under/overline, line-through is positioned by linethroughCenter (from the decorating box's
        // font metrics), so we only carry the inter-box vertical offset, not textBoxEdgeAdjustmentForUnderline.
        auto decoratingBoxLocation = textBoxLocation;
        if (&inlineBox->renderer() != &parentInlineBox->renderer()) {
            auto decoratingBoxContentBoxTop = inlineBox->logicalTop() + (!inlineBox->isRootInlineBox() ? protect(inlineBox->renderer())->borderAndPaddingBefore() : 0_lu);
            auto parentInlineBoxContentBoxTop = parentInlineBox->logicalTop() + (!parentInlineBox->isRootInlineBox() ? protect(parentInlineBox->renderer())->borderAndPaddingBefore() : 0_lu);
            decoratingBoxLocation.moveBy(FloatPoint { 0.f, decoratingBoxContentBoxTop - parentInlineBoxContentBoxTop });
        }

        decoratingBoxList.append({
            inlineBox,
            style,
            isParentInlineBox ? overrideDecorationStyle : computedDecorationStyle,
            decoratingBoxLocation,
            decorationWidth
        });
    };

    appendIfIsDecoratingBoxForForeground(parentInlineBox);
    for (auto ancestorInlineBox = parentInlineBox->parentInlineBox(); ancestorInlineBox; ancestorInlineBox = ancestorInlineBox->parentInlineBox()) {
        appendIfIsDecoratingBoxForForeground(ancestorInlineBox);
        if (ancestorInlineBox->isRootInlineBox())
            break;
    }
}

void TextBoxPainter::paintForegroundDecorations(TextDecorationPainter& decorationPainter, const StyledMarkedText& markedText, const FloatRect& textBoxPaintRect)
{
    auto textBox = makeIterator();
    auto decoratingBoxList = DecoratingBoxList { };
    collectDecoratingBoxesForForegroundPainting(decoratingBoxList, textBox, textBoxPaintRect, markedText.style.textDecorationStyles);

    if (m_isCombinedText)
        m_paintInfo.context().concatCTM(rotation(m_paintRect, RotationDirection::Clockwise));

    auto deviceScaleFactor = m_renderer->documentState().deviceScaleFactor;
    for (auto& decoratingBox : decoratingBoxList | std::views::reverse) {
        if (!Paint::computedTextDecorationType(decoratingBox.style.get(), decoratingBox.textDecorationStyles).hasLineThrough())
            continue;

        auto textDecorationThickness = resolveTextDecorationThicknessForPaintingBox(decoratingBox.textDecorationStyles.linethrough.thickness, decoratingBox.style.get(), deviceScaleFactor);
        auto linethroughCenter = computedLinethroughCenter(decoratingBox.style.get(), textDecorationThickness, computedAutoTextDecorationThickness(decoratingBox.style.get(), deviceScaleFactor));
        auto [insetBoxOrigin, insetWidth] = insetAdjustedDecorationLocationAndWidth(decoratingBox, markedText);
        decorationPainter.paintForegroundDecorations({ insetBoxOrigin
            , insetWidth
            , textDecorationThickness
            , linethroughCenter
            , wavyStrokeParameters(decoratingBox.style->usedFontSize()) }, decoratingBox.textDecorationStyles);
    }

    if (m_isCombinedText)
        m_paintInfo.context().concatCTM(rotation(m_paintRect, RotationDirection::Counterclockwise));
}

static CornerRadii radiiForUnderline(const CompositionUnderline& underline, unsigned markedTextStartOffset, unsigned markedTextEndOffset)
{
    auto radii = CornerRadii { 0 };

#if HAVE(REDESIGNED_TEXT_CURSOR)
    if (!redesignedTextCursorEnabled())
        return radii;

    if (underline.startOffset >= markedTextStartOffset) {
        radii.setTopLeft({ 1, 1 });
        radii.setBottomLeft({ 1, 1 });
    }

    if (underline.endOffset <= markedTextEndOffset) {
        radii.setTopRight({ 1, 1 });
        radii.setBottomRight({ 1, 1 });
    }
#else
    UNUSED_PARAM(underline);
    UNUSED_PARAM(markedTextStartOffset);
    UNUSED_PARAM(markedTextEndOffset);
#endif

    return radii;
}

#if HAVE(REDESIGNED_TEXT_CURSOR)
enum class TrimSide : bool {
    Left,
    Right,
};

NODELETE static CornerRadii trimRadii(const CornerRadii& radii, TrimSide trimSide)
{
    switch (trimSide) {
    case TrimSide::Left:
        return { { }, radii.topRight(), { }, radii.bottomRight() };
    case TrimSide::Right:
        return { radii.topLeft(), { }, radii.bottomLeft(), { } };
    }
}

enum class TextBoxSnapDirection : uint8_t {
    Left,
    Right,
    Both,
};

static FloatRect snapRectToDevicePixelsInDirection(const FloatRect& rect, float deviceScaleFactor, TextBoxSnapDirection snapDirection)
{
    const auto layoutRect = LayoutRect { rect };
    switch (snapDirection) {
    case TextBoxSnapDirection::Left:
        return snapRectToDevicePixelsWithWritingDirection(layoutRect, deviceScaleFactor, true);
    case TextBoxSnapDirection::Right:
        return snapRectToDevicePixelsWithWritingDirection(layoutRect, deviceScaleFactor, false);
    case TextBoxSnapDirection::Both:
        auto snappedRectLeft = snapRectToDevicePixelsWithWritingDirection(layoutRect, deviceScaleFactor, true);
        return snapRectToDevicePixelsWithWritingDirection(LayoutRect { snappedRectLeft }, deviceScaleFactor, false);
    }
}

enum class TextBoxFragmentLocationWithinLayoutBox : uint8_t { First = 1 << 0, Last = 1 << 1 };
NODELETE static OptionSet<TextBoxFragmentLocationWithinLayoutBox> textBoxFragmentLocationWithinLayoutBox(const InlineIterator::TextBox& textBox)
{
    OptionSet<TextBoxFragmentLocationWithinLayoutBox> location;
    if (textBox.displayBox().isFirstForLayoutBox())
        location.add(TextBoxFragmentLocationWithinLayoutBox::First);
    if (textBox.displayBox().isLastForLayoutBox())
        location.add(TextBoxFragmentLocationWithinLayoutBox::Last);
    return location;
}
#endif

void TextBoxPainter::fillCompositionUnderline(float start, float width, const CompositionUnderline& underline, const CornerRadii& radii, bool hasLiveConversion) const
{
#if HAVE(REDESIGNED_TEXT_CURSOR)
    if (!redesignedTextCursorEnabled())
#endif
    {
        // Thick marked text underlines are 2px thick as long as there is room for the 2px line under the baseline.
        // All other marked text underlines are 1px thick.
        // If there's not enough space the underline will touch or overlap characters.
        int lineThickness = 1;
        int baseline = m_style->metricsOfPrimaryFont().ascent();
        if (underline.thick && m_visibleContent.logicalRect.height() - baseline >= 2)
            lineThickness = 2;

        // We need to have some space between underlines of subsequent clauses, because some input methods do not use different underline styles for those.
        // We make each line shorter, which has a harmless side effect of shortening the first and last clauses, too.
        start += 1;
        width -= 2;

        auto underlineColor = underline.compositionUnderlineColor == CompositionUnderlineColor::TextColor
            ? m_style->visitedDependentTextFillColorApplyingColorFilter()
            : Style::ColorResolver { m_style }.colorResolvingCurrentColorApplyingColorFilter(underline.color);

        auto& context = m_paintInfo.context();
        context.setStrokeColor(underlineColor);
        context.setStrokeThickness(lineThickness);
        context.drawLineForText(FloatRect(m_paintRect.x() + start, m_paintRect.y() + m_visibleContent.logicalRect.height() - lineThickness, width, lineThickness), m_isPrinting);
        return;
    }

#if HAVE(REDESIGNED_TEXT_CURSOR)
    if (!underline.color.isVisible())
        return;

    // Thick marked text underlines are 2px thick as long as there is room for the 2px line under the baseline.
    // All other marked text underlines are 1px thick.
    // If there's not enough space the underline will touch or overlap characters.
    int lineThickness = 1;
    int baseline = m_style->metricsOfPrimaryFont().ascent();
    if (m_visibleContent.logicalRect.height() - baseline >= 2)
        lineThickness = 2;

    auto underlineColor = [this] {
#if PLATFORM(MAC)
        auto cssColorValue = CSSValueID::AppleSystemControlAccent;
#else
        auto cssColorValue = CSSValueID::AppleSystemBlue;
#endif
        auto styleColorOptions = m_renderer->styleColorOptions(StyleColorOptionsPurpose::Rendering);
        return RenderTheme::singleton().systemColor(cssColorValue, styleColorOptions | StyleColorOptions::UseSystemAppearance);
    }();

    if (!underline.thick && hasLiveConversion)
        underlineColor = underlineColor.colorWithAlpha(0.35);

    auto& context = m_paintInfo.context();
    context.setStrokeColor(underlineColor);
    context.setStrokeThickness(lineThickness);

    auto rect = FloatRect(m_paintRect.x() + start, m_paintRect.y() + m_visibleContent.logicalRect.height() - lineThickness, width, lineThickness);

    if (radii.isZero()) {
        context.drawLineForText(rect, m_isPrinting);
        return;
    }

    // We cannot directly draw rounded edges for every rect, since a single textbox path may be split up over multiple rects.
    // Drawing rounded edges unconditionally could then produce broken underlines between continuous rects.
    // As a mitigation, we consult the textbox path to understand the current rect's position in the textbox path.
    // If we're the only box in the path, then we fallback to unconditionally drawing rounded edges.
    // If not, we flatten out the right, left, or both edges depending on whether we're at the start, end, or middle of a path, respectively.
    auto fragmentLocation = textBoxFragmentLocationWithinLayoutBox(m_textBox);
    auto deviceScaleFactor = m_renderer->documentState().deviceScaleFactor;
    if (fragmentLocation.containsAll({ TextBoxFragmentLocationWithinLayoutBox::First, TextBoxFragmentLocationWithinLayoutBox::Last }))
        context.fillRoundedRect(FloatRoundedRect { rect, radii }, underlineColor);
    else if (fragmentLocation == TextBoxFragmentLocationWithinLayoutBox::First)
        context.fillRoundedRect(FloatRoundedRect { snapRectToDevicePixelsInDirection(rect, deviceScaleFactor, TextBoxSnapDirection::Right), trimRadii(radii, TrimSide::Right) }, underlineColor);
    else if (fragmentLocation == TextBoxFragmentLocationWithinLayoutBox::Last)
        context.fillRoundedRect(FloatRoundedRect { snapRectToDevicePixelsInDirection(rect, deviceScaleFactor, TextBoxSnapDirection::Left), trimRadii(radii, TrimSide::Left) }, underlineColor);
    else {
        ASSERT(fragmentLocation.isEmpty());
        // This text fragment is right in the middle of the box content.
        context.fillRect(snapRectToDevicePixelsInDirection(rect, deviceScaleFactor, TextBoxSnapDirection::Both), underlineColor);
    }
#else
    UNUSED_PARAM(radii);
    UNUSED_PARAM(hasLiveConversion);
#endif
}

void TextBoxPainter::paintCompositionUnderlines()
{
    Ref protectedFrame = m_renderer->frame();
    auto& underlines = protectedFrame->editor().customCompositionUnderlines();
    auto underlineCount = underlines.size();

    if (!underlineCount)
        return;

    auto hasLiveConversion = false;

    auto markedTextStartOffset = underlines[0].startOffset;
    auto markedTextEndOffset = underlines[0].endOffset;

    for (const auto& underline : underlines) {
        if (underline.thick)
            hasLiveConversion = true;

        if (underline.startOffset < markedTextStartOffset)
            markedTextStartOffset = underline.startOffset;

        if (underline.endOffset > markedTextEndOffset)
            markedTextEndOffset = underline.endOffset;
    }

    for (size_t i = 0; i < underlineCount; ++i) {
        auto& underline = underlines[i];
        if (underline.endOffset <= textBox().start()) {
            // Underline is completely before this run. This might be an underline that sits
            // before the first run we draw, or underlines that were within runs we skipped
            // due to truncation.
            continue;
        }

        if (underline.startOffset >= textBox().end())
            break; // Underline is completely after this run, bail. A later run will paint it.

        auto underlineRadii = radiiForUnderline(underline, markedTextStartOffset, markedTextEndOffset);

        // Underline intersects this run. Paint it.
        paintCompositionUnderline(underline, underlineRadii, hasLiveConversion);

        if (underline.endOffset > textBox().end())
            break; // Underline also runs into the next run. Bail now, no more marker advancement.
    }
}

void TextBoxPainter::paintCompositionUnderline(const CompositionUnderline& underline, const CornerRadii& radii, bool hasLiveConversion)
{
    float start = 0; // start of line to draw, relative to tx
    float width = m_visibleContent.logicalRect.width(); // how much line to draw
    bool useWholeWidth = true;
    unsigned paintStart = m_visibleContent.selectableRange.start;
    unsigned paintEnd = m_visibleContent.selectableRange.start + m_visibleContent.selectableRange.length;
    if (paintStart <= underline.startOffset) {
        paintStart = underline.startOffset;
        useWholeWidth = false;
    }
    if (paintEnd != underline.endOffset) {
        paintEnd = std::min(paintEnd, (unsigned)underline.endOffset);
        useWholeWidth = false;
    }
    if (paintEnd <= paintStart)
        return;
    if (!useWholeWidth) {
        float widthBeforeRange;
        float widthAfterRange;
        width = fontCascade().widthOfTextRange(m_visibleContent.textRun, paintStart - m_visibleContent.selectableRange.start, paintEnd - m_visibleContent.selectableRange.start, widthBeforeRange, widthAfterRange);
        start = m_visibleContent.textRun.ltr() ? widthBeforeRange : widthAfterRange;
    }

    fillCompositionUnderline(start, width, underline, radii, hasLiveConversion);
}

static void removeMarkersPaintedByTextDecorationPainter(const RenderText& renderer, Vector<MarkedText>& markedTexts)
{
    // SpellingError marked text that is styled via ::spelling-error is removed from being painted here and it is painted as regular text-decoration at TextDecorationPainter,
    // unless its text-decoration-line is spelling-error itself. In the latter case we should paint decoration with our native spelling error markers.
    CheckedPtr spellingErrorPseudoStyle = renderer.spellingErrorPseudoStyle();
    if (spellingErrorPseudoStyle && !spellingErrorPseudoStyle->textDecorationLineInEffect().isSpellingError()) {
        markedTexts.removeAllMatching([](auto&& markedText) {
            return markedText.type == MarkedText::Type::SpellingError;
        });
    }

    // Same for GrammarError marked text styled via ::grammar-error, unless its text-decoration-line is grammar-error itself.
    CheckedPtr grammarErrorPseudoStyle = renderer.grammarErrorPseudoStyle();
    if (grammarErrorPseudoStyle && !grammarErrorPseudoStyle->textDecorationLineInEffect().isGrammarError()) {
        markedTexts.removeAllMatching([](auto&& markedText) {
            return markedText.type == MarkedText::Type::GrammarError;
        });
    }
}

NODELETE static std::optional<MarkedText> markedTextForTextDecorationLineSpellingError(const RenderText& renderer)
{
    if (!renderer.style().textDecorationLineInEffect().isSpellingError())
        return std::nullopt;
    return std::make_optional<MarkedText>(0, static_cast<unsigned>(renderer.length()), MarkedText::Type::SpellingError);
}

NODELETE static std::optional<MarkedText> markedTextForTextDecorationLineGrammarError(const RenderText& renderer)
{
    if (!renderer.style().textDecorationLineInEffect().isGrammarError())
        return std::nullopt;
    return std::make_optional<MarkedText>(0, static_cast<unsigned>(renderer.length()), MarkedText::Type::GrammarError);
}

void TextBoxPainter::paintPlatformDocumentMarkers()
{
    if (m_paintInfo.paintBehavior.contains(PaintBehavior::Snapshotting) && !m_paintInfo.paintBehavior.contains(PaintBehavior::IncludeDocumentMarkers))
        return;

    auto markedTexts = MarkedText::collectForDocumentMarkers(m_renderer, m_visibleContent.selectableRange, MarkedText::PaintPhase::Decoration, m_paintInfo.paintBehavior);
    // We want to paint text-decoration-line: spelling-error and grammar-error the same way we natively paint text marked with spelling errors
    auto textDecorationLineSpellingErrorAsMarkedText = markedTextForTextDecorationLineSpellingError(m_renderer);
    auto textDecorationLineGrammarErrorAsMarkedText = markedTextForTextDecorationLineGrammarError(m_renderer);

    if (markedTexts.isEmpty() && !textDecorationLineSpellingErrorAsMarkedText && !textDecorationLineGrammarErrorAsMarkedText)
        return;

    // Defer painting to TextDecorationPainter if needed
    removeMarkersPaintedByTextDecorationPainter(m_renderer, markedTexts);

    auto transparentContentMarkedTexts = MarkedText::collectForDraggedAndTransparentContent(DocumentMarkerType::TransparentContent, m_renderer, m_visibleContent.selectableRange);

    // Ensure the transparent content marked texts go first in the vector, so that they take precedence over
    // the other marked texts when being subdivided so that they do not get painted.
    Vector<MarkedText> allMarkedTexts;
    allMarkedTexts.appendVector(transparentContentMarkedTexts);
    allMarkedTexts.appendVector(MarkedText::collectForDictationStreamingOpacity(m_renderer, m_visibleContent.selectableRange));
    allMarkedTexts.appendVector(markedTexts);
    if (textDecorationLineSpellingErrorAsMarkedText)
        allMarkedTexts.append(*textDecorationLineSpellingErrorAsMarkedText);
    if (textDecorationLineGrammarErrorAsMarkedText)
        allMarkedTexts.append(*textDecorationLineGrammarErrorAsMarkedText);

    for (auto& markedText : MarkedText::subdivide(allMarkedTexts, MarkedText::OverlapStrategy::Frontmost)) {
        switch (markedText.type) {
        case MarkedText::Type::DraggedContent:
        case MarkedText::Type::TransparentContent:
        case MarkedText::Type::DictationStreamingOpacity:
            continue;

        default:
            paintPlatformDocumentMarker(markedText);
            break;
        }
    }
}

#if ENABLE(WRITING_TOOLS)

constexpr Seconds writingToolsAnimationLoop = 10000_ms;
static void drawWritingToolsUnderline(GraphicsContext& context, const FloatRect& rect, IntSize frameSize)
{
    auto radius = rect.height() / 2.0;
    auto minX = rect.x();
    auto maxX = rect.maxX();
    auto minY = rect.y();
    auto maxY = rect.maxY();
    auto midY = std::midpoint(minY, maxY);

    auto frameX = frameSize.width();
    auto frameY = frameSize.height();

    constexpr auto redColor = SRGBA<uint8_t> { 227, 100, 136 };
    constexpr auto yellowColor = SRGBA<uint8_t> { 242, 225, 162 };
    constexpr auto purpleColor = SRGBA<uint8_t> { 154, 109, 209 };

    auto animationProgress = (MonotonicTime::now() % writingToolsAnimationLoop).value() / 10;

    auto xOffset = frameX * fmod(animationProgress + midY / frameY, 1.0);
    constexpr std::array colorList { purpleColor, redColor, yellowColor, redColor, purpleColor, purpleColor, redColor, yellowColor, redColor, purpleColor };

    GradientColorStops::StopVector stops;
    stops.reserveInitialCapacity(colorList.size());
    auto colorStop = 0.f;
    auto colorIncrement = 1.0 / colorList.size();
    for (auto color : colorList) {
        stops.append(GradientColorStop { colorStop, color });
        colorStop += colorIncrement;
    }

    Ref gradient = Gradient::create(Gradient::LinearData { FloatPoint(0 - xOffset, 0), FloatPoint(frameX * 2 - xOffset, frameY) }, { ColorInterpolationMethod::SRGB { }, AlphaPremultiplication::Unpremultiplied }, GradientSpreadMethod::Pad, WTF::move(stops));

    context.save();
    context.setFillGradient(WTF::move(gradient));

    Path path;
    path.moveTo(FloatPoint(minX + radius, maxY));
    path.addArc(FloatPoint(minX + radius, midY), radius, piOverTwoDouble, 3 * piOverTwoDouble, RotationDirection::Clockwise);
    path.addLineTo(FloatPoint(maxX - radius, minY));
    path.addArc(FloatPoint(maxX - radius, midY), radius, 3 * piOverTwoDouble, piOverTwoDouble, RotationDirection::Clockwise);

    context.fillPath(path);
    context.restore();
}

#endif // ENABLE(WRITING_TOOLS)

void TextBoxPainter::paintPlatformDocumentMarker(const MarkedText& markedText)
{
    // Never print document markers (rdar://5327887)
    if (m_renderer->documentState().printing)
        return;

    auto bounds = calculateDocumentMarkerBounds(makeIterator(), markedText);
    bounds.moveBy(m_paintRect.location());

#if ENABLE(WRITING_TOOLS)
#if ENABLE(SIMPLIFIED_SUGGESTION_UNDERLINE)
    constexpr static bool useSimplifiedSuggestionUnderline = true;
#else
    constexpr static bool useSimplifiedSuggestionUnderline = false;
#endif
    if (!useSimplifiedSuggestionUnderline && markedText.type == MarkedText::Type::WritingToolsTextSuggestion) {
        drawWritingToolsUnderline(m_paintInfo.context(), bounds,  protect(m_renderer->frame().view())->size());
        return;
    }
#endif

    auto lineStyleMode = [&] {
        switch (markedText.type) {
        case MarkedText::Type::SpellingError:
            return DocumentMarkerLineStyleMode::Spelling;
        case MarkedText::Type::GrammarError:
            return DocumentMarkerLineStyleMode::Grammar;
        case MarkedText::Type::Correction:
#if ENABLE(WRITING_TOOLS)
        case MarkedText::Type::WritingToolsTextSuggestion:
#endif
            return DocumentMarkerLineStyleMode::AutocorrectionReplacement;
        case MarkedText::Type::DictationAlternatives:
            return DocumentMarkerLineStyleMode::DictationAlternatives;
#if PLATFORM(IOS_FAMILY)
        case MarkedText::Type::DictationPhraseWithAlternatives:
            // FIXME: Rename DocumentMarkerLineStyle::TextCheckingDictationPhraseWithAlternatives and remove the PLATFORM(IOS_FAMILY)-guard.
            return DocumentMarkerLineStyleMode::TextCheckingDictationPhraseWithAlternatives;
#endif
        default:
            ASSERT_NOT_REACHED();
            return DocumentMarkerLineStyleMode::Spelling;
        }
    }();

    auto lineStyleColor = RenderTheme::singleton().documentMarkerLineColor(m_renderer, lineStyleMode);
    if (CheckedPtr marker = markedText.marker)
        lineStyleColor = lineStyleColor.colorWithAlphaMultipliedBy(marker->opacity());

    m_paintInfo.context().drawDotsForDocumentMarker(bounds, { lineStyleMode, lineStyleColor });
}

FloatRect TextBoxPainter::computePaintRect(const LayoutPoint& paintOffset)
{
    FloatPoint localPaintOffset(paintOffset);
    if (writingMode().isVertical()) {
        localPaintOffset.move(0, -m_visibleContent.logicalRect.height());
        if (writingMode().isLineOverLeft())
            localPaintOffset.move(m_visibleContent.logicalRect.height(), m_visibleContent.logicalRect.width());
    }

    // Truncated text paints only its visible part (see InlineIterator::TextBox::visibleContent()).
    auto visualRect = textBox().isHorizontal() ? m_visibleContent.logicalRect : m_visibleContent.logicalRect.transposedRect();
    textBox().formattingContextRoot().blockStartRelativeToPhysical(visualRect);

    auto boxOrigin = visualRect.location();

    boxOrigin.moveBy(localPaintOffset);
    if (writingMode().isVertical()) {
        // This is required by the CTM rotation we do for vertical content.
        boxOrigin.setX(roundToDevicePixel(LayoutUnit { boxOrigin.x() }, m_renderer->documentState().deviceScaleFactor));
    }
    return { boxOrigin, FloatSize(m_visibleContent.logicalRect.width(), m_visibleContent.logicalRect.height()) };
}

FloatRect calculateDocumentMarkerBounds(const InlineIterator::TextBoxIterator& textBox, const MarkedText& markedText)
{
    auto& font = textBox->fontCascade();
    auto [y, height] = DocumentMarkerController::markerYPositionAndHeightForFont(font);

    // Avoid measuring the text when the entire line box is selected as an optimization.
    auto visibleContent = textBox->visibleContent();
    if (markedText.startOffset || markedText.endOffset != visibleContent.selectableRange.clamp(textBox->end())) {
        auto selectionRect = LayoutRect { 0_lu, y, 0_lu, height };
        font.adjustSelectionRectForText(textBox->renderer().canUseSimplifiedTextMeasuring(), visibleContent.textRun, selectionRect, markedText.startOffset, markedText.endOffset);
        return selectionRect;
    }

    return FloatRect(0, y, visibleContent.logicalRect.width(), height);
}

bool TextBoxPainter::computeHaveSelection() const
{
    if (m_isPrinting || m_paintInfo.phase == PaintPhase::TextClip)
        return false;

    return m_renderer->view().selection().highlightStateForTextBox(m_renderer, m_visibleContent.selectableRange) != RenderObject::HighlightState::None;
}

const FontCascade& TextBoxPainter::fontCascade() const
{
    if (m_isCombinedText)
        return m_renderer->layoutBox().combinedText().font;

    return m_style->fontCascade();
}

FloatPoint TextBoxPainter::textOriginFromPaintRect(const FloatRect& paintRect) const
{
    auto ascent = m_style->metricsOfPrimaryFont().ascent();
    if (writingMode().isVertical()) {
        // FIXME: This is required by the CTM rotation logic. We should eventually (re)move it though.
        ascent = roundToDevicePixel(LayoutUnit { ascent }, m_renderer->documentState().deviceScaleFactor);
    }

    auto textOrigin = FloatPoint { paintRect.x(), paintRect.y() + ascent };

    if (m_isCombinedText) {
        // Visually center the combined text within the paint rect.
        auto& textCombine = m_renderer->layoutBox().combinedText();
        textOrigin = paintRect.minXMaxYCorner();
        textOrigin.move((paintRect.size().transposedSize() - FloatSize { textCombine.width, textCombine.ascent + textCombine.descent }) / 2);
        textOrigin.move(0, textCombine.ascent);
    }

    if (writingMode().isHorizontal())
        textOrigin.setY(roundToDevicePixel(LayoutUnit { textOrigin.y() }, m_renderer->documentState().deviceScaleFactor));
    else
        textOrigin.setX(roundToDevicePixel(LayoutUnit { textOrigin.x() }, m_renderer->documentState().deviceScaleFactor));

    return textOrigin;
}

bool TextBoxPainter::isInsideShapedContent() const
{
    auto& textContent = textBox().displayBox().text();
    return textContent.isAtShapingBoundaryStart() || textContent.isAtShapingBoundaryEnd() || textContent.isInsideShapingBoundary();
}

} // namespace Paint
} // namespace WebCore
