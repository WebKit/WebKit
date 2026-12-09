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
#include "RenderTreeBuilderFirstLetter.h"

#include "FontCascade.h"
#include "NodeInlines.h"
#include "RenderBlock.h"
#include "RenderButton.h"
#include "RenderObjectDocument.h"
#include "RenderSVGText.h"
#include "RenderTable.h"
#include "RenderTextFragment.h"
#include "RenderTreeBuilder.h"
#include "RenderView.h"
#include "StyleComputedStyle+SettersInlines.h"
#include "StyleChange.h"
#include "Text.h"
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/CharacterProperties.h>
#include <wtf/text/TextBreakIterator.h>
#include <wtf/unicode/CharacterNames.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RenderTreeBuilder::FirstLetter);

static const Style::ComputedStyle* firstLetterPseudoStyle(const RenderElement& firstLetterContainer)
{
    CheckedRef styleContainer = firstLetterContainer.isAnonymous() ? *firstLetterContainer.firstNonAnonymousAncestor() : firstLetterContainer;
    return styleContainer->style().pseudoElementStyle({ PseudoElementType::FirstLetter });
}

static UniqueRef<Style::ComputedStyle> styleForFirstLetter(const RenderElement& firstLetterContainer, const Style::ComputedStyle& pseudoStyle)
{
    auto firstLetterStyle = Style::ComputedStyle::clone(pseudoStyle);

    // If we have an initial letter drop that is >= 1, then we need to force floating to be on.
    if (firstLetterStyle->initialLetter().drop() >= 1 && firstLetterStyle->floating() == Float::None)
        firstLetterStyle->setFloating(firstLetterStyle->writingMode().isBidiLTR() ? Float::Left : Float::Right);

    // We have to compute the correct font-size for the first-letter if it has an initial letter height set.
    CheckedRef paragraphStyle = (firstLetterContainer.isRenderBlockFlow() ? &firstLetterContainer : firstLetterContainer.containingBlock())->style();
    if (firstLetterStyle->initialLetter().height() >= 1 && firstLetterStyle->metricsOfPrimaryFont().capHeight() && paragraphStyle->metricsOfPrimaryFont().capHeight()) {
        // FIXME: For ideographic baselines, we want to go from line edge to line edge. This is equivalent to (N-1)*line-height + the font height.
        // We don't yet support ideographic baselines.
        // For an N-line first-letter and for alphabetic baselines, the cap-height of the first letter needs to equal (N-1)*line-height of paragraph lines + cap-height of the paragraph
        // Mathematically we can't rely on font-size, since font().height() doesn't necessarily match. For reliability, the best approach is simply to
        // compare the final measured cap-heights of the two fonts in order to get to the closest possible value.
        firstLetterStyle->setLineBoxContain({ Style::WebkitLineBoxContainValue::InitialLetter });
        int lineHeight = paragraphStyle->usedLineHeight();

        // Set the font to be one line too big and then ratchet back to get to a precise fit. We can't just set the desired font size based off font height metrics
        // because many fonts bake ascent into the font metrics. Therefore we have to look at actual measured cap height values in order to know when we have a good fit.
        auto newFontDescription = firstLetterStyle->fontDescription();
        float capRatio = firstLetterStyle->metricsOfPrimaryFont().capHeight().value() / firstLetterStyle->usedFontSize();
        float startingFontSize = ((firstLetterStyle->initialLetter().height() - 1) * lineHeight + paragraphStyle->metricsOfPrimaryFont().intCapHeight()) / capRatio;
        newFontDescription.setComputedSize(startingFontSize);
        newFontDescription.setUsedSize(startingFontSize);
        firstLetterStyle->setFontDescription(WTF::move(newFontDescription));

        int desiredCapHeight = (firstLetterStyle->initialLetter().height() - 1) * lineHeight + paragraphStyle->metricsOfPrimaryFont().intCapHeight();
        int actualCapHeight = firstLetterStyle->metricsOfPrimaryFont().intCapHeight();
        while (actualCapHeight > desiredCapHeight) {
            auto newFontDescription = firstLetterStyle->fontDescription();
            newFontDescription.setComputedSize(newFontDescription.computedSize() - 1);
            newFontDescription.setUsedSize(newFontDescription.usedSize() - 1);
            firstLetterStyle->setFontDescription(WTF::move(newFontDescription));
            actualCapHeight = firstLetterStyle->metricsOfPrimaryFont().intCapHeight();
        }
    }

    firstLetterStyle->setPseudoElementIdentifier({ { PseudoElementType::FirstLetter } });
    // Force inline display (except for floating first-letters).
    firstLetterStyle->setDisplay(firstLetterStyle->floating() != Float::None ? Style::DisplayType::BlockFlow : Style::DisplayType::InlineFlow);
    // CSS2 says first-letter can't be positioned.
    firstLetterStyle->setPosition(PositionType::Static);

    return firstLetterStyle;
}

// https://drafts.csswg.org/css-pseudo/#first-letter-pattern
static inline bool isPrecedingPunctuationForFirstLetter(char32_t c)
{
    return isPunctuation(c);
}

static inline bool isFollowingPunctuationForFirstLetter(char32_t c)
{
    auto mask = U_GET_GC_MASK(c);
    return (mask & U_GC_P_MASK) && !(mask & (U_GC_PS_MASK | U_GC_PD_MASK));
}

static inline bool isPrecedingTypographicSpaceForFirstLetter(char32_t c)
{
    if (c == ideographicSpace)
        return false;
    return U_GET_GC_MASK(c) & U_GC_ZS_MASK;
}

// https://drafts.csswg.org/css-text/#word-separator
NODELETE static inline bool isWordSeparator(char32_t c)
{
    switch (c) {
    case ' ':
    case noBreakSpace:
    case ethiopicWordspace:
    case aegeanWordSeparatorLine:
    case aegeanWordSeparatorDot:
    case ugariticWordDivider:
    case phoenicianWordSeparator:
        return true;
    }
    return false;
}

static inline bool isFollowingTypographicSpaceForFirstLetter(char32_t c)
{
    if (isWordSeparator(c))
        return false;
    return isPrecedingTypographicSpaceForFirstLetter(c);
}

static inline bool shouldSkipBeforeFirstLetter(char32_t c)
{
    // isASCIIWhitespace covers HTML source whitespace that may still be present
    // in originalText() before whitespace collapsing.
    return isASCIIWhitespace(c)
        || isPrecedingPunctuationForFirstLetter(c)
        || isPrecedingTypographicSpaceForFirstLetter(c);
}

NODELETE static bool isDutchIJDigraph(StringView text, unsigned offset)
{
    if (offset + 1 >= text.length())
        return false;
    auto first = text[offset];
    auto second = text[offset + 1];
    return (first == 'i' && second == 'j') || (first == 'I' && second == 'J');
}

static unsigned firstLetterLength(StringView text, const AtomString& locale)
{
    if (text.isEmpty())
        return 0;

    unsigned length = 0;

    // Account for leading spaces and punctuation.
    while (length < text.length() && shouldSkipBeforeFirstLetter(text.codePointAt(length)))
        length += numCodeUnitsInGraphemeClusters(text.substring(length), 1);

    // Account for first grapheme cluster.
    length += numCodeUnitsInGraphemeClusters(text.substring(length), 1);

    // In Dutch, "ij" is a digraph treated as a single letter for ::first-letter.
    if (length < text.length() && isDutchLocale(locale) && isDutchIJDigraph(text, length - 1))
        length += numCodeUnitsInGraphemeClusters(text.substring(length), 1);

    // Keep looking for following punctuation and intervening typographic space,
    // but avoid accumulating just whitespace into the :first-letter.
    unsigned numCodeUnits = 0;
    for (unsigned scanLength = length; scanLength < text.length(); scanLength += numCodeUnits) {
        char32_t c = text.codePointAt(scanLength);

        bool isFollowingPunctuation = isFollowingPunctuationForFirstLetter(c);
        if (!isFollowingPunctuation && !isFollowingTypographicSpaceForFirstLetter(c))
            break;

        numCodeUnits = numCodeUnitsInGraphemeClusters(text.substring(scanLength), 1);

        if (isFollowingPunctuation)
            length = scanLength + numCodeUnits;
    }

    return length;
}

static bool supportsFirstLetter(RenderBlock& block)
{
    if (is<RenderButton>(block))
        return true;
    if (!is<RenderBlockFlow>(block))
        return false;
    if (is<RenderSVGText>(block))
        return false;
    return block.canHaveGeneratedChildren();
}

RenderTreeBuilder::FirstLetter::FirstLetter(RenderTreeBuilder& builder)
    : m_builder(builder)
{
}

void RenderTreeBuilder::FirstLetter::updateAfterDescendants(RenderBlock& block)
{
    if (!block.style().hasPseudoStyle(PseudoElementType::FirstLetter))
        return;

    if (!supportsFirstLetter(block))
        return;

    // FIXME: This should be refactored, firstLetterContainer is not needed.
    auto firstLetterAndContainer = block.firstLetterAndContainer();
    WeakPtr firstLetter = firstLetterAndContainer.first;
    if (!firstLetter)
        return;

    // Other containers are handled when updating their renderers.
    if (&block != firstLetterAndContainer.second)
        return;

    // If the child already has style, then it has already been created, so we just want
    // to update it — unless the first letter text is stale because a new text node was
    // inserted before it in the DOM. In that case, reset the remaining fragment to its
    // full text (which tears down the old first-letter) and let createRenderers rebuild.
    if (WeakPtr anonymousFirstLetterContainer = dynamicDowncast<RenderBoxModelObject>(firstLetter->parent()); anonymousFirstLetterContainer && anonymousFirstLetterContainer->style().pseudoElementType() == PseudoElementType::FirstLetter) {
        WeakPtr remainingText = anonymousFirstLetterContainer->firstLetterRemainingText();
        auto isFirstLetterStale = [&] {
            if (!remainingText)
                return false;
            if (auto* firstLetterNextSibling = dynamicDowncast<RenderElement>(anonymousFirstLetterContainer->nextSibling()); firstLetterNextSibling && firstLetterNextSibling->style().pseudoElementType() == PseudoElementType::Before) {
                // When ::before is dynamically added, its renderer is placed after the existing first-letter wrapper (which already holds the first-child slot).
                // If the first letter were already from ::before content, the wrapper would be inside the ::before renderer, not beside it.
                return true;
            }
            // The first-letter split is anchored to the remaining fragment's text node.
            RefPtr textNode = remainingText->textNode();
            if (!textNode)
                return false;
            // If a new text node was inserted before the first-letter's text node,
            // the first letter of the block has changed and the split must be rebuilt.
            if (is<Text>(textNode->previousSibling()))
                return true;
            // Length can change due to a locale change.
            // FIXME: This should probably be using `fontDescription().usedLocale()`, as that is what is used for shaping.
            return firstLetterLength(textNode->data(), remainingText->style().fontDescription().computedLocale()) != remainingText->start();
        };
        if (isFirstLetterStale()) {
            ASSERT(remainingText.get());
            // <div>BC</div> splits into first-letter "B" + remaining "C".
            // When "A" is added before "BC": <div>ABC</div>, the first letter should now be "A".
            // Reset the remaining renderer from "C" back to the full text "BC" - this
            // triggers setTextInternal which destroys the stale first-letter "B".
            // createRenderers then rebuilds the split from the actual first text ("A").
            protect(remainingText)->setText(remainingText->textNode()->data(), true);
            auto newFirstLetterAndContainer = block.firstLetterAndContainer();
            ASSERT(newFirstLetterAndContainer.second == firstLetterAndContainer.second);
            ASSERT(is<RenderText>(newFirstLetterAndContainer.first));
            if (WeakPtr renderer = dynamicDowncast<RenderText>(newFirstLetterAndContainer.first)) {
                // The renderer is destroyed by this call, so it cannot be protected.
                SUPPRESS_UNCHECKED_ARG createRenderers(*renderer);
            }
            return;
        }
        updateStyle(block, protect(*firstLetter));
        return;
    }

    if (!is<RenderText>(firstLetter))
        return;

    // The renderer is destroyed by this call, so it cannot be protected.
    SUPPRESS_UNCHECKED_ARG createRenderers(downcast<RenderText>(*firstLetter));
}

void RenderTreeBuilder::FirstLetter::cleanupOnDestroy(RenderTextFragment& textFragment)
{
    if (!textFragment.firstLetter())
        return;
    // The renderer is destroyed by this call, so it cannot be protected.
    SUPPRESS_UNCHECKED_ARG m_builder.destroy(*textFragment.firstLetter(), CanCollapseAnonymousBlock::No);
}

void RenderTreeBuilder::FirstLetter::updateStyle(RenderBlock& firstLetterBlock, RenderObject& currentChild)
{
    CheckedPtr firstLetter = currentChild.parent();
    ASSERT(firstLetter->isFirstLetter());
    ASSERT(firstLetter->isFloating() || firstLetter->isInline());
    if (!firstLetter || !firstLetter->parent())
        return;

    CheckedRef firstLetterContainer = *firstLetter->parent();
    CheckedPtr pseudoStyle = firstLetterPseudoStyle(firstLetterContainer);
    if (!pseudoStyle) {
        ASSERT_NOT_REACHED();
        return;
    }
    auto newStyle = styleForFirstLetter(firstLetterContainer, *pseudoStyle);

    if (!Style::determineChanges(protect(firstLetter->style()), newStyle.get()).contains(Style::Change::Renderer)) {
        firstLetter->setStyle(WTF::move(newStyle));
        return;
    }

    // The first-letter renderer needs to be replaced. Create a new renderer of the right type.
    RenderPtr<RenderBoxModelObject> newFirstLetter;
    if (newStyle->display() == Style::DisplayType::InlineFlow)
        newFirstLetter = createRenderer<RenderBoxModelObject>(RenderObject::Type::Inline, protect(firstLetterBlock.document()), WTF::move(newStyle));
    else
        newFirstLetter = createRenderer<RenderBlockFlow>(RenderObject::Type::BlockFlow, protect(firstLetterBlock.document()), WTF::move(newStyle));
    newFirstLetter->initializeStyle();
    newFirstLetter->setIsFirstLetter();

    // Move the first letter into the new renderer.
    while (CheckedPtr child = firstLetter->firstChild()) {
        auto toMove = m_builder.detach(*firstLetter, *child, WillBeDestroyed::No);
        m_builder.attach(*newFirstLetter, WTF::move(toMove));
    }

    WeakPtr remainingText = downcast<RenderBoxModelObject>(*firstLetter).firstLetterRemainingText();
    ASSERT(!remainingText || remainingText->isAnonymous() || remainingText->textNode()->renderer() == remainingText);
    WeakPtr nextSibling = firstLetter->nextSibling();
    WeakPtr firstLetterToDestroy = firstLetter.get();
    firstLetter = nullptr;
    // The renderer is destroyed by this call, so it cannot be protected.
    SUPPRESS_UNCHECKED_ARG m_builder.destroy(*firstLetterToDestroy);
    if (remainingText) {
        // Replace the old renderer with the new one.
        remainingText->setFirstLetter(*newFirstLetter);
        newFirstLetter->setFirstLetterRemainingText(protect(*remainingText));
    }
    m_builder.attach(firstLetterContainer, WTF::move(newFirstLetter), protect(nextSibling));
}

void RenderTreeBuilder::FirstLetter::createRenderers(RenderText& currentTextChild)
{
    CheckedPtr textContentParent = currentTextChild.parent();
    CheckedPtr firstLetterContainer = textContentParent;
    if (!firstLetterContainer)
        return;

    CheckedPtr pseudoStyle = firstLetterPseudoStyle(*firstLetterContainer);
    if (!pseudoStyle)
        return;
    auto newStyle = styleForFirstLetter(*firstLetterContainer, *pseudoStyle);

    RenderPtr<RenderBoxModelObject> newFirstLetter;
    if (newStyle->display() == Style::DisplayType::InlineFlow)
        newFirstLetter = createRenderer<RenderBoxModelObject>(RenderObject::Type::Inline, protect(currentTextChild.document()), WTF::move(newStyle));
    else
        newFirstLetter = createRenderer<RenderBlockFlow>(RenderObject::Type::BlockFlow, protect(currentTextChild.document()), WTF::move(newStyle));
    newFirstLetter->initializeStyle();
    newFirstLetter->setIsFirstLetter();

    // The original string is going to be either a generated content string or a DOM node's
    // string. We want the original string before it got transformed in case first-letter has
    // no text-transform or a different text-transform applied to it.
    String oldText = currentTextChild.originalText();
    ASSERT(!oldText.isNull());

    if (!oldText.isEmpty()) {
        // FIXME: This should probably be using `fontDescription().usedLocale()`, as that is what is used for shaping.
        unsigned length = firstLetterLength(oldText, currentTextChild.style().fontDescription().computedLocale());

        GCKeepAlivePtr textNode = currentTextChild.textNode();
        WeakPtr beforeChild = currentTextChild.nextSibling();
        std::unique_ptr<Style::ComputedStyle> displayContentsParentStyle;
        if (currentTextChild.inheritsStyleFromDisplayContentsParent())
            displayContentsParentStyle = Style::ComputedStyle::clonePtr(protect(currentTextChild.style()));
        auto quoteType = [&] -> std::optional<QuoteType> {
            if (CheckedPtr textFragment = dynamicDowncast<RenderTextFragment>(currentTextChild))
                return textFragment->quoteType();
            return { };
        }();
        m_builder.destroy(currentTextChild);

        // Construct a text fragment for the text after the first letter.
        // This text fragment might be empty.
        RenderPtr<RenderTextFragment> newRemainingText;
        if (textNode) {
            newRemainingText = createRenderer<RenderTextFragment>(*textNode, oldText, length, oldText.length() - length);
            textNode->setRenderer(newRemainingText.get());
        } else {
            newRemainingText = createRenderer<RenderTextFragment>(protect(m_builder.m_view->document()), oldText, length, oldText.length() - length);
            // Like the text node above, the quote moves over to the remaining text.
            if (quoteType)
                newRemainingText->setQuoteTypeForRemainingText(*quoteType, oldText);
        }

        CheckedRef remainingText = *newRemainingText;
        if (displayContentsParentStyle)
            remainingText->setStyleInheritedFromDisplayContentsParent(makeUniqueRefFromNonNullUniquePtr(WTF::move(displayContentsParentStyle)));
        m_builder.attach(*textContentParent, WTF::move(newRemainingText), protect(beforeChild));

        // FIXME: Make attach the final step so that we don't need to keep firstLetter around.
        CheckedRef firstLetter = *newFirstLetter;
        remainingText->setFirstLetter(firstLetter);
        firstLetter->setFirstLetterRemainingText(remainingText);
        m_builder.attach(*firstLetterContainer, WTF::move(newFirstLetter), remainingText.ptr());

        // Construct text fragment for the first letter.
        auto letter = createRenderer<RenderTextFragment>(protect(m_builder.m_view->document()), oldText, 0, length);
        m_builder.attach(firstLetter, WTF::move(letter));
    }
}

};
