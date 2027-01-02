/*
 * Copyright (C) 2021 Apple Inc. All rights reserved.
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
#include "StyledMarkedText.h"

#include "ColorBlending.h"
#include "ElementRuleCollector.h"
#include "IntSize.h"
#include "LocalFrameView.h"
#include "LocalFrameViewInlines.h"
#include "RenderElement.h"
#include "RenderObjectDocument.h"
#include "RenderText.h"
#include "RenderTheme.h"
#include "RenderView.h"
#include "RenderedDocumentMarker.h"
#include "StyleComputedStyle+GettersInlines.h"
#include <algorithm>
#include <wtf/Borrow.h>

namespace WebCore {

static void computeDecorationStylesForPseudoElementStyle(StyledMarkedText::Style& style, const Style::ComputedStyle& pseudoElementStyle, const PaintInfo& paintInfo)
{
    auto color = Paint::TextDecorationPainter::decorationColor(pseudoElementStyle, paintInfo.paintBehavior);
    auto decorationStyle = pseudoElementStyle.textDecorationStyle();
    auto thickness = pseudoElementStyle.textDecorationThickness();
    auto decorations = pseudoElementStyle.textDecorationLine();

    if (decorations.hasUnderline()) {
        style.textDecorationStyles.underline.color = color;
        style.textDecorationStyles.underline.decorationStyle = decorationStyle;
        style.textDecorationStyles.underline.thickness = thickness;
        style.textDecorationStyles.underlineOffset = pseudoElementStyle.textUnderlineOffset();
    }
    if (decorations.hasOverline()) {
        style.textDecorationStyles.overline.color = color;
        style.textDecorationStyles.overline.decorationStyle = decorationStyle;
        style.textDecorationStyles.overline.thickness = thickness;
    }
    if (decorations.hasLineThrough()) {
        style.textDecorationStyles.linethrough.color = color;
        style.textDecorationStyles.linethrough.decorationStyle = decorationStyle;
        style.textDecorationStyles.linethrough.thickness = thickness;
    }
}

static void computeStyleForPseudoElementStyle(StyledMarkedText::Style& style, const Style::ComputedStyle* pseudoElementStyle, IntSize viewportSize, const PaintInfo& paintInfo)
{
    if (!pseudoElementStyle)
        return;

    CheckedRef checkedPseudoElementStyle = *pseudoElementStyle;
    style.backgroundColor = checkedPseudoElementStyle->visitedDependentUsedBackgroundColorApplyingColorFilter(paintInfo.paintBehavior);
    style.textStyles.fillColor = checkedPseudoElementStyle->visitedDependentTextFillColorApplyingColorFilter(paintInfo.paintBehavior);
    // Highlight pseudos apply only the unprefixed stroke properties; the legacy -webkit-text-stroke pair does not apply, so don't inherit the originating element's text stroke.
    if (checkedPseudoElementStyle->hasExplicitlySetStrokeColor()) {
        style.textStyles.strokeColor = checkedPseudoElementStyle->usedStrokeColor();
        style.textStyles.strokeWidth = checkedPseudoElementStyle->usedStrokeWidth(viewportSize);
    } else
        style.textStyles.strokeWidth = 0;
    style.textStyles.hasExplicitlySetFillColor = checkedPseudoElementStyle->hasExplicitlySetColor();

    computeDecorationStylesForPseudoElementStyle(style, checkedPseudoElementStyle.get(), paintInfo);

    style.textShadow = checkedPseudoElementStyle->textShadow();
}

static StyledMarkedText resolveStyleForMarkedText(const MarkedText& markedText, const StyledMarkedText::Style& baseStyle, const RenderText& renderer, const Style::ComputedStyle& lineStyle, IntSize viewportSize, const PaintInfo& paintInfo)
{
    static constexpr OptionSet systemAppearanceOptions { StyleColorOptions::UseSystemAppearance };

    auto style = baseStyle;
    switch (markedText.type) {
    case MarkedText::Type::Correction:
    case MarkedText::Type::DictationAlternatives:
#if PLATFORM(IOS_FAMILY)
    // FIXME: See <rdar://problem/8933352>. Also, remove the PLATFORM(IOS_FAMILY)-guard.
    case MarkedText::Type::DictationPhraseWithAlternatives:
#endif
#if ENABLE(WRITING_TOOLS)
    case MarkedText::Type::WritingToolsTextSuggestion:
#endif
    case MarkedText::Type::Unmarked:
        break;
    case MarkedText::Type::GrammarError: {
        CheckedPtr renderStyle = renderer.grammarErrorPseudoStyle();
        computeStyleForPseudoElementStyle(style, renderStyle.get(), viewportSize, paintInfo);
        break;
    }
    case MarkedText::Type::Highlight: {
        CheckedPtr renderStyle = renderer.lazyPseudoElementStyle({ PseudoElementType::Highlight, markedText.highlightName });
        computeStyleForPseudoElementStyle(style, renderStyle.get(), viewportSize, paintInfo);
        break;
    }
    case MarkedText::Type::SpellingError: {
        CheckedPtr renderStyle = renderer.spellingErrorPseudoStyle();
        computeStyleForPseudoElementStyle(style, renderStyle.get(), viewportSize, paintInfo);
        break;
    }
    case MarkedText::Type::FragmentHighlight: {
        if (CheckedPtr renderStyle = renderer.targetTextPseudoStyle()) {
            computeStyleForPseudoElementStyle(style, renderStyle.get(), viewportSize, paintInfo);
            if (renderStyle->hasAuthorHighlightColors())
                break;
        }

        style.backgroundColor = renderer.theme().annotationHighlightBackgroundColor(systemAppearanceOptions);
        style.textStyles.fillColor = renderer.theme().annotationHighlightForegroundColor(systemAppearanceOptions);
        break;
    }
    case MarkedText::Type::TextExtractionHighlight: {
        // FIXME: This just uses the same color as annotation highlights for now, but we may eventually require a different appearance.
        style.backgroundColor = renderer.theme().annotationHighlightBackgroundColor(systemAppearanceOptions);
        style.textStyles.fillColor = renderer.theme().annotationHighlightForegroundColor(systemAppearanceOptions);
        break;
    }
#if ENABLE(APP_HIGHLIGHTS)
    case MarkedText::Type::AppHighlight: {
        style.backgroundColor = renderer.theme().annotationHighlightBackgroundColor(systemAppearanceOptions);
        style.textStyles.fillColor = renderer.theme().annotationHighlightForegroundColor(systemAppearanceOptions);
        break;
    }
#endif
    case MarkedText::Type::DraggedContent:
        style.alpha = 0.25;
        break;
    case MarkedText::Type::TransparentContent:
        style.alpha = 0.0;
        break;
    case MarkedText::Type::DictationStreamingOpacity:
        if (CheckedPtr marker = markedText.marker)
            style.alpha = std::get<DocumentMarker::DictationStreamingOpacityData>(marker->data()).opacity;
        break;
    case MarkedText::Type::Selection: {
        style.textStyles = Paint::computeTextSelectionStyle(style.textStyles, renderer, lineStyle, paintInfo, style.textShadow);

        if (CheckedPtr selectionStyle = renderer.selectionPseudoStyle())
            computeDecorationStylesForPseudoElementStyle(style, *selectionStyle, paintInfo);

        Color selectionBackgroundColor = renderer.selectionBackgroundColor();
        style.backgroundColor = selectionBackgroundColor;
        if (selectionBackgroundColor.isValid() && selectionBackgroundColor.isVisible() && style.textStyles.fillColor == selectionBackgroundColor)
            style.backgroundColor = selectionBackgroundColor.invertedColorWithAlpha(1.0);
        break;
    }
    case MarkedText::Type::ActiveTextMatch:
    case MarkedText::Type::TextMatch: {
        // Text matches always use the light system appearance.
#if PLATFORM(MAC)
        style.textStyles.fillColor = renderer.theme().systemColor(CSSValueID::AppleSystemLabel, systemAppearanceOptions);
#endif
        style.backgroundColor = renderer.theme().textSearchHighlightColor(systemAppearanceOptions);
        break;
    }
    }
    StyledMarkedText styledMarkedText = markedText;
    styledMarkedText.style = WTF::move(style);
    return styledMarkedText;
}

StyledMarkedText::Style StyledMarkedText::computeStyleForUnmarkedMarkedText(const RenderText& renderer, const WebCore::Style::ComputedStyle& lineStyle, bool isFirstLine, const PaintInfo& paintInfo)
{
    StyledMarkedText::Style style;
    style.textDecorationStyles = Paint::TextDecorationPainter::stylesForRenderer(renderer, lineStyle.textDecorationLineInEffect(), isFirstLine, paintInfo.paintBehavior);
    style.textStyles = Paint::computeTextStyle(renderer, lineStyle, paintInfo);
    style.textShadow = paintInfo.forceTextColor() ? WebCore::Style::TextShadows { CSS::Keyword::None { } } : lineStyle.textShadow();
    return style;
}

static Paint::TextDecorationPainter::Styles computeStylesForTextDecorations(const Paint::TextDecorationPainter::Styles& previousTextDecorationStyles, const Paint::TextDecorationPainter::Styles& currentTextDecorationStyles)
{
    auto textDecorations = Paint::TextDecorationPainter::textDecorationsInEffectForStyle(currentTextDecorationStyles);

    if (textDecorations.isNone())
        return previousTextDecorationStyles;

    auto textDecorationStyles = previousTextDecorationStyles;

    if (textDecorations.hasUnderline()) {
        textDecorationStyles.underline.color = currentTextDecorationStyles.underline.color;
        textDecorationStyles.underline.decorationStyle = currentTextDecorationStyles.underline.decorationStyle;
        textDecorationStyles.underline.thickness = currentTextDecorationStyles.underline.thickness;
        textDecorationStyles.underlineOffset = currentTextDecorationStyles.underlineOffset;
    }
    if (textDecorations.hasOverline()) {
        textDecorationStyles.overline.color = currentTextDecorationStyles.overline.color;
        textDecorationStyles.overline.decorationStyle = currentTextDecorationStyles.overline.decorationStyle;
        textDecorationStyles.overline.thickness = currentTextDecorationStyles.overline.thickness;
    }
    if (textDecorations.hasLineThrough()) {
        textDecorationStyles.linethrough.color = currentTextDecorationStyles.linethrough.color;
        textDecorationStyles.linethrough.decorationStyle = currentTextDecorationStyles.linethrough.decorationStyle;
        textDecorationStyles.linethrough.thickness = currentTextDecorationStyles.linethrough.thickness;
    }
    return textDecorationStyles;
}

static Vector<StyledMarkedText> coalesceAdjacentWithSameRanges(Vector<StyledMarkedText>&& styledTexts)
{
    ASSERT(!styledTexts.isEmpty());
    Borrow borrowedStyledTexts { styledTexts };
    Vector<StyledMarkedText> frontmostMarkedTexts;
    frontmostMarkedTexts.append(borrowedStyledTexts[0]);
    for (size_t i = 1; i < borrowedStyledTexts->size(); ++i) {
        auto& text = borrowedStyledTexts[i];
        {
            Borrow borrowedFrontmostMarkedTexts { frontmostMarkedTexts };
            auto& previousStyledMarkedText = borrowedFrontmostMarkedTexts->last();
            // StyledMarkedTexts completely cover each other.
            if (previousStyledMarkedText.startOffset == text.startOffset && previousStyledMarkedText.endOffset == text.endOffset) {
                // If either background for two different custom highlight StyledMarkedTexts are not opaque, blend colors together.
                if (previousStyledMarkedText.highlightName != text.highlightName
                    && (!previousStyledMarkedText.style.backgroundColor.isOpaque()
                        || !text.style.backgroundColor.isOpaque()
                        || (text.highlightName.isNull() && text.style.backgroundColor.isVisible())))
                            previousStyledMarkedText.style.backgroundColor = blendSourceOver(previousStyledMarkedText.style.backgroundColor, text.style.backgroundColor);
                // Take text color of StyledMarkedText, maintaining insertion and priority order.
                if (text.type != MarkedText::Type::Unmarked && text.style.textStyles.hasExplicitlySetFillColor)
                    previousStyledMarkedText.style.textStyles.fillColor = text.style.textStyles.fillColor;
                // Take the text-shadow and stroke of the frontmost highlight.
                if (!text.highlightName.isNull()) {
                    previousStyledMarkedText.style.textShadow = text.style.textShadow;
                    previousStyledMarkedText.style.textStyles.strokeColor = text.style.textStyles.strokeColor;
                    previousStyledMarkedText.style.textStyles.strokeWidth = text.style.textStyles.strokeWidth;
                }
                // Take the highlightName of the latest StyledMarkedText, regardless of priority.
                if (!text.highlightName.isNull())
                    previousStyledMarkedText.highlightName = text.highlightName;

                if (previousStyledMarkedText.priority <= text.priority) {
                    previousStyledMarkedText.priority = text.priority;
                    // If highlight or selection, combine textDecorationStyles accordingly.
                    // FIXME: Check for taking textDecorationStyles needs to accommodate other MarkedText type.
                    if (!text.highlightName.isNull() || text.type == MarkedText::Type::Selection)
                        previousStyledMarkedText.style.textDecorationStyles = computeStylesForTextDecorations(previousStyledMarkedText.style.textDecorationStyles, text.style.textDecorationStyles);
                    // If higher or same priority and opaque, override background color.
                    if (text.style.backgroundColor.isOpaque())
                        previousStyledMarkedText.style.backgroundColor = text.style.backgroundColor;
                }
                continue;
            }
        }
        frontmostMarkedTexts.append(WTF::move(text));
    }
    return frontmostMarkedTexts;
}

static void orderHighlights(const OrderedHashSet<AtomString>& markedTextsNames, Vector<MarkedText>& markedTexts)
{
    if (markedTexts.isEmpty())
        return;

    HashMap<AtomString, int> markedTextsNamesPriority;
    int index = 0;
    for (auto& highlightName : markedTextsNames) {
        markedTextsNamesPriority.add(highlightName, index);
        index++;
    }

    auto highlightOrder = [&](const MarkedText& markedText) {
        return markedText.highlightName.isNull() ? -1 : markedTextsNamesPriority.get(markedText.highlightName);
    };

    // MarkedText::subdivide() sorts by (startOffset, type) with an unstable sort, so highlights sharing a range
    // may be in any order. Re-sort, breaking ties by highlight priority, then registration order.
    std::ranges::stable_sort(markedTexts, [&](const MarkedText& a, const MarkedText& b) {
        if (a.startOffset != b.startOffset)
            return a.startOffset < b.startOffset;
        if (a.type != b.type)
            return a.type < b.type;
        return highlightOrder(a) < highlightOrder(b);
    });
}

Vector<StyledMarkedText> StyledMarkedText::subdivideAndResolve(const Vector<MarkedText>& textsToSubdivide, const RenderText& renderer, bool isFirstLine, const PaintInfo& paintInfo)
{
    if (textsToSubdivide.isEmpty())
        return { };

    // Keep track of original order of highlights.
    OrderedHashSet<AtomString> markedTextsNames;
    for (auto& markedText : borrow(textsToSubdivide)) {
        if (!markedText.highlightName.isNull())
            markedTextsNames.add(markedText.highlightName);
    }

    CheckedRef lineStyle = isFirstLine ? renderer.firstLineStyle() : renderer.style();
    auto baseStyle = computeStyleForUnmarkedMarkedText(renderer, lineStyle, isFirstLine, paintInfo);

    if (textsToSubdivide.size() == 1 && textsToSubdivide[0].type == MarkedText::Type::Unmarked) {
        StyledMarkedText styledMarkedText = textsToSubdivide[0];
        styledMarkedText.style = WTF::move(baseStyle);
        return { styledMarkedText };
    }

    auto viewportSize = protect(renderer.view().frameView())->size();

    auto markedTexts = MarkedText::subdivide(textsToSubdivide, OverlapStrategy::None);
    ASSERT(!markedTexts.isEmpty());
    if (markedTexts.isEmpty()) [[unlikely]]
        return { };

    if (!markedTexts.isEmpty()) {
        // Check if vector contains custom highlights.
        bool containsHighlights = markedTexts.containsIf([](const auto& item) {
            return item.type == MarkedText::Type::Highlight;
        });

        // Sort custom highlights to follow correct priority/insertion order.
        if (containsHighlights) {
            orderHighlights(markedTextsNames, markedTexts);

            auto frontmostMarkedTexts = WTF::map(markedTexts, [&](auto& markedText) {
                return resolveStyleForMarkedText(markedText, baseStyle, renderer, lineStyle, viewportSize, paintInfo);
            });

            return coalesceAdjacentWithSameRanges(WTF::move(frontmostMarkedTexts));
        }
    }

    // Compute frontmost overlapping styled marked texts.
    Vector<StyledMarkedText> frontmostMarkedTexts(ReserveCapacityTag { }, markedTexts.size());
    Borrow borrowedMarkedTexts { markedTexts };
    frontmostMarkedTexts.append(resolveStyleForMarkedText(borrowedMarkedTexts[0], baseStyle, renderer, lineStyle, viewportSize, paintInfo));
    for (size_t i = 1; i < borrowedMarkedTexts->size(); ++i) {
        auto& text = borrowedMarkedTexts[i];
        {
            Borrow borrowedFrontmostMarkedTexts { frontmostMarkedTexts };
            auto& previousStyledMarkedText = borrowedFrontmostMarkedTexts->last();
            // Marked texts completely cover each other.
            if (previousStyledMarkedText.startOffset == text.startOffset && previousStyledMarkedText.endOffset == text.endOffset) {
                previousStyledMarkedText = resolveStyleForMarkedText(text, previousStyledMarkedText.style, renderer, lineStyle, viewportSize, paintInfo);
                continue;
            }
        }
        frontmostMarkedTexts.append(resolveStyleForMarkedText(text, baseStyle, renderer, lineStyle, viewportSize, paintInfo));
    }

    return frontmostMarkedTexts;
}

template<typename EqualityFunction>
static Vector<StyledMarkedText> coalesceAdjacent(const Vector<StyledMarkedText>& textsToCoalesce, NOESCAPE const EqualityFunction& equalityFunction)
{
    if (textsToCoalesce.size() <= 1)
        return textsToCoalesce;

    auto areAdjacentMarkedTextsWithSameStyle = [&] (const StyledMarkedText& a, const StyledMarkedText& b) {
        return a.endOffset == b.startOffset && equalityFunction(a.style, b.style);
    };

    Vector<StyledMarkedText> styledMarkedTexts(ReserveCapacityTag { }, textsToCoalesce.size());
    Borrow borrowedTextsToCoalesce { textsToCoalesce };
    styledMarkedTexts.append(borrowedTextsToCoalesce[0]);
    for (size_t i = 1; i < borrowedTextsToCoalesce->size(); ++i) {
        auto& text = borrowedTextsToCoalesce[i];
        {
            Borrow borrowedStyledMarkedTexts { styledMarkedTexts };
            auto& previousStyledMarkedText = borrowedStyledMarkedTexts->last();
            if (areAdjacentMarkedTextsWithSameStyle(previousStyledMarkedText, text)) {
                previousStyledMarkedText.endOffset = text.endOffset;
                continue;
            }
        }
        styledMarkedTexts.append(text);
    }

    return styledMarkedTexts;
}

Vector<StyledMarkedText> StyledMarkedText::coalesceAdjacentWithEqualBackground(const Vector<StyledMarkedText>& markedTexts)
{
    return coalesceAdjacent(markedTexts, [&](auto& a, auto& b) {
        return a.backgroundColor == b.backgroundColor;
    });
}

Vector<StyledMarkedText> StyledMarkedText::coalesceAdjacentWithEqualForeground(const Vector<StyledMarkedText>& markedTexts)
{
    return coalesceAdjacent(markedTexts, [&](auto& a, auto& b) {
        return a.textStyles == b.textStyles && a.textShadow == b.textShadow && a.alpha == b.alpha;
    });
}

Vector<StyledMarkedText> StyledMarkedText::coalesceAdjacentWithEqualDecorations(const Vector<StyledMarkedText>& markedTexts)
{
    return coalesceAdjacent(markedTexts, [&](auto& a, auto& b) {
        return a.textDecorationStyles == b.textDecorationStyles && a.textStyles == b.textStyles && a.textShadow == b.textShadow && a.alpha == b.alpha;
    });
}
}
