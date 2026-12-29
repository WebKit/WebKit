/*
 * Copyright (C) 2007, 2008, 2009, 2010, 2011, 2012, 2013 Apple Inc. All rights reserved.
 * Copyright (C) 2026 Samuel Weinig <sam@webkit.org>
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
#include "TextAutoSizing.h"

#include "CSSFontSelector.h"
#include "Document.h"
#include "FontCascade.h"
#include "Logging.h"
#include "RenderBlock.h"
#include "RenderElementInlines.h"
#include "RenderListItem.h"
#include "RenderObjectInlines.h"
#include "RenderText.h"
#include "RenderTextFragment.h"
#include "RenderTreeBuilder.h"
#include "RenderTreePageSettings.h"
#include "StyleComputedStyle+SettersInlines.h"
#include "StylePrimitiveNumericTypes+Evaluation.h"
#include "StyleResolver.h"
#include "StyleTextSizeAdjust.h"
#include <bit>
#include <utility>
#include <wtf/HashSet.h>
#include <wtf/Ref.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/StringHash.h>

namespace WebCore {

static constexpr TextAutoSizingCoefficients defaultTextAutoSizingCoefficients {
    .oneLineTextMultiplier = 1.7f,
    .multiLineTextMultiplier = 1.95f,
    .maxScaleIncrease = 1.7f,
};

static constexpr TextAutoSizingCoefficients boostedTextAutoSizingCoefficients {
    .oneLineTextMultiplier = 2.23125f,
    .multiLineTextMultiplier = 2.48125f,
    .maxScaleIncrease = 5.0f,
};

const TextAutoSizingCoefficients& textAutoSizingCoefficients(const RenderTreePageSettings& settings)
{
    return settings.shouldEnableTextAutosizingBoost ? boostedTextAutoSizingCoefficients : defaultTextAutoSizingCoefficients;
}

struct TextAutoSizingHashTranslator {
    static unsigned hash(const Style::ComputedStyle&);
    static bool equal(const Style::ComputedStyle&, const Style::ComputedStyle&);
    static bool equal(const TextAutoSizingKey&, const Style::ComputedStyle&);
    static void translate(TextAutoSizingKey*, const Style::ComputedStyle&, unsigned hash);
};

class TextAutoSizingValue {
    WTF_MAKE_TZONE_ALLOCATED(TextAutoSizingValue);
public:
    TextAutoSizingValue() = default;
    ~TextAutoSizingValue();

    void addTextNode(Text&, float size);

    enum class StillHasNodes : bool { No, Yes };
    StillHasNodes adjustTextNodeSizes();

private:
    void reset();

    HashSet<Ref<Text>> m_autoSizedNodes;
};

WTF_MAKE_TZONE_ALLOCATED_IMPL(TextAutoSizingValue);
WTF_MAKE_TZONE_ALLOCATED_IMPL(TextAutoSizing);

// MARK: - TextAutoSizingKey

TextAutoSizingKey::TextAutoSizingKey(DeletedTag)
{
    HashTraits<std::unique_ptr<Style::ComputedStyle>>::constructDeletedValue(m_style);
}

TextAutoSizingKey::TextAutoSizingKey(const Style::ComputedStyle& style, unsigned hash)
    : m_style(Style::ComputedStyle::clonePtr(style)) // FIXME: This seems very inefficient.
    , m_hash(hash)
{
}

bool TextAutoSizingKey::operator==(const TextAutoSizingKey& other) const
{
    if (isDeleted() || other.isDeleted())
        return false;
    if (!style() || !other.style())
        return style() == other.style();
    return TextAutoSizingHashTranslator::equal(*style(), *other.style());
}

// MARK: - TextAutoSizingHashTranslator

static unsigned computeFontHash(const FontCascade& font)
{
    // FIXME: Would be better to hash the family name rather than hashing a hash of the family name. Also, should this use FontFamilyName::hash?
    return computeHash(
        ASCIICaseInsensitiveHash::hash(font.fontDescription().firstFamily().name),
        font.fontDescription().computedSize()
    );
}

unsigned TextAutoSizingHashTranslator::hash(const Style::ComputedStyle& style)
{
    uint64_t flags = static_cast<uint64_t>(std::to_underlying(style.usedAppearance()))
        | (static_cast<uint64_t>(std::to_underlying(style.overflowWrap())) << 8)
        | (static_cast<uint64_t>(std::to_underlying(style.nbspMode())) << 12)
        | (static_cast<uint64_t>(std::to_underlying(style.lineBreak())) << 16)
        | (static_cast<uint64_t>(std::to_underlying(style.textSecurity())) << 20)
        | (static_cast<uint64_t>(std::to_underlying(style.boxDirection())) << 24)
        | (static_cast<uint64_t>(std::to_underlying(style.rtlOrdering())) << 28)
        | (static_cast<uint64_t>(std::to_underlying(style.position())) << 32)
        | (static_cast<uint64_t>(std::to_underlying(style.floating())) << 36);
    unsigned hash = WTF::IntHash<uint64_t>::hash(flags);
    hash ^= style.maxLines().valueForHash();
    hash ^= style.lineHeight().valueForHash();
    hash ^= computeFontHash(style.fontCascade());
    hash ^= WTF::FloatHash<float>::hash(style.borderHorizontalSpacing().unresolvedValue());
    hash ^= std::rotl(WTF::FloatHash<float>::hash(style.borderVerticalSpacing().unresolvedValue()), 17);
    hash ^= style.textOverflow().switchOn(
        [](const CSS::Keyword::Clip&) -> unsigned { return computeHash(0); },
        [](const CSS::Keyword::Ellipsis&) -> unsigned { return computeHash(1); },
        [](const Style::String& string) -> unsigned { return computeHash(2, string.value); }
    );
    return hash;
}

bool TextAutoSizingHashTranslator::equal(const TextAutoSizingKey& key, const Style::ComputedStyle& styleB)
{
    return !key.isDeleted() && key.style() && equal(*key.style(), styleB);
}

bool TextAutoSizingHashTranslator::equal(const Style::ComputedStyle& styleA, const Style::ComputedStyle& styleB)
{
    return styleA.usedAppearance() == styleB.usedAppearance()
        && styleA.maxLines() == styleB.maxLines()
        && styleA.textSizeAdjust() == styleB.textSizeAdjust()
        && styleA.overflowWrap() == styleB.overflowWrap()
        && styleA.nbspMode() == styleB.nbspMode()
        && styleA.lineBreak() == styleB.lineBreak()
        && styleA.textSecurity() == styleB.textSecurity()
        && styleA.lineHeight() == styleB.lineHeight()
        && styleA.fontCascade().equalForTextAutoSizing(styleB.fontCascade())
        && styleA.borderHorizontalSpacing() == styleB.borderHorizontalSpacing()
        && styleA.borderVerticalSpacing() == styleB.borderVerticalSpacing()
        && styleA.boxDirection() == styleB.boxDirection()
        && styleA.rtlOrdering() == styleB.rtlOrdering()
        && styleA.position() == styleB.position()
        && styleA.floating() == styleB.floating()
        && styleA.textOverflow() == styleB.textOverflow();
}

void TextAutoSizingHashTranslator::translate(TextAutoSizingKey* key, const Style::ComputedStyle& style, unsigned hash)
{
    new (NotNull, key) TextAutoSizingKey(style, hash);
}

// MARK: - TextAutoSizingValue

static UniqueRef<Style::ComputedStyle> cloneRenderStyleWithFirstLetterStyle(const Style::ComputedStyle& currentStyle)
{
    auto newStyle = Style::ComputedStyle::clone(currentStyle);

    // FIXME: This should probably handle at least ::first-line too.
    if (CheckedPtr firstLetterStyle = currentStyle.pseudoElementStyle({ PseudoElementType::FirstLetter }))
        newStyle->addPseudoElementStyle(Style::ComputedStyle::clonePtr(*firstLetterStyle));

    return newStyle;
}

void TextAutoSizingValue::addTextNode(Text& node, float size)
{
    node.renderer()->setCandidateComputedTextSize(size);
    m_autoSizedNodes.add(node);
}

auto TextAutoSizingValue::adjustTextNodeSizes() -> StillHasNodes
{
    // Remove stale nodes. Nodes may have had their renderers detached. We'll also need to remove the style from the documents m_textAutoSizedNodes
    // collection. Return true indicates we need to do that removal.
    m_autoSizedNodes.removeIf([&](auto& textNode) {
        auto* renderer = textNode->renderer();
        return !renderer || !renderer->style().textSizeAdjust().isAuto() || !renderer->candidateComputedTextSize();
    });

    StillHasNodes stillHasNodes = m_autoSizedNodes.isEmpty() ? StillHasNodes::No : StillHasNodes::Yes;

    // If we only have one piece of text with the style on the page don't adjust it's size.
    if (m_autoSizedNodes.size() <= 1)
        return stillHasNodes;

    // Compute average size.
    float cumulativeSize = 0;
    for (auto& node : m_autoSizedNodes)
        cumulativeSize += node->renderer()->candidateComputedTextSize();

    float averageSize = std::round(cumulativeSize / m_autoSizedNodes.size());

    // FIXME: Figure out how to make this code use RenderTreeUpdater/Builder properly.
    RenderTreeBuilder builder(protect((*m_autoSizedNodes.begin())->renderer()->view()));

    // Adjust sizes.
    bool firstPass = true;
    for (auto& node : m_autoSizedNodes) {
        CheckedPtr renderer = node->renderer();
        if (renderer->style().fontDescription().usedSize() == averageSize)
            continue;

        float computedSize = renderer->style().fontDescription().computedSize();
        float maxScaleIncrease = textAutoSizingCoefficients(renderer->pageSettings()).maxScaleIncrease;
        float scaleChange = averageSize / computedSize;
        if (scaleChange > maxScaleIncrease && firstPass) {
            firstPass = false;
            averageSize = std::round(computedSize * maxScaleIncrease);
            scaleChange = averageSize / computedSize;
        }

        LOG(TextAutosizing, "  adjust node size %p firstPass=%d averageSize=%f scaleChange=%f", node.ptr(), firstPass, averageSize, scaleChange);

        CheckedPtr parentRenderer = renderer->parent();
        // updateAfterDescendants() below may destroy the text renderer.
        renderer = nullptr;

        auto style = cloneRenderStyleWithFirstLetterStyle(protect(parentRenderer->style()));
        auto fontDescription = style->fontDescription();
        fontDescription.setUsedSize(averageSize);
        style->setFontDescription(FontCascadeDescription { fontDescription });
        parentRenderer->setStyle(WTF::move(style));

        if (parentRenderer->isAnonymousBlock())
            parentRenderer = parentRenderer->parent();

        // If we have a list we should resize ListMarkers separately.
        if (CheckedPtr listMarkerRenderer = dynamicDowncast<RenderElement>(parentRenderer->firstChild()); listMarkerRenderer && listMarkerRenderer->isOutsideListMarker()) {
            auto style = cloneRenderStyleWithFirstLetterStyle(protect(listMarkerRenderer->style()));
            style->setFontDescription(FontCascadeDescription { fontDescription });
            listMarkerRenderer->setStyle(WTF::move(style));
        }

        // Resize the line height of the parent.
        CheckedRef parentStyle = parentRenderer->style();
        auto& parentLineHeight = parentStyle->lineHeight();

        int parentEvaluatedLineHeight = WTF::switchOn(parentLineHeight,
            [&](const CSS::Keyword::Normal&) {
                return 0;
            },
            [&](const Style::LineHeight::Length& length) {
                return Style::evaluate<LayoutUnit>(length, Style::ZoomFactor::none()).toInt();
            },
            [&](const Style::LineHeight::Number& number) {
                return LayoutUnit { number.value * LayoutUnit { fontDescription.computedSize() } }.toInt();
            }
        );
        parentEvaluatedLineHeight *= scaleChange;

        // This calculation matches the line-height computed size calculation in Style::BuilderCustom::applyValueLineHeight().
        if (auto fixedLineHeight = parentLineHeight.tryLength(); fixedLineHeight && fixedLineHeight->resolveZoom(Style::ZoomFactor::none()) == parentEvaluatedLineHeight)
            continue;

        auto newParentStyle = cloneRenderStyleWithFirstLetterStyle(parentStyle);
        newParentStyle->setTextAutosizingAdjustedLineHeight(parentLineHeight.isNormal()
            ? Style::LineHeight { parentLineHeight }
            : Style::LineHeight { Style::LineHeight::Length { static_cast<float>(parentEvaluatedLineHeight) } }
        );
        newParentStyle->setLineHeight(Style::LineHeight { parentLineHeight });
        newParentStyle->setFontDescription(WTF::move(fontDescription));
        parentRenderer->setStyle(WTF::move(newParentStyle));

        builder.updateAfterDescendants(*parentRenderer);
    }

    for (auto& node : m_autoSizedNodes) {
        CheckedPtr<RenderBlock> block;
        if (CheckedPtr textRenderer = dynamicDowncast<RenderTextFragment>(*node->renderer()))
            block = textRenderer->blockForAccompanyingFirstLetter();
        if (!block)
            continue;

        if (CheckedPtr firstLetter = block->firstLetterAndContainer().first; firstLetter && firstLetter->parent() && firstLetter->parent()->parent()) {
            CheckedRef parentStyle = firstLetter->parent()->parent()->style();
            CheckedPtr firstLetterStyle = parentStyle->pseudoElementStyle({ PseudoElementType::FirstLetter });
            if (!firstLetterStyle)
                continue;
            auto fontDescription = firstLetterStyle->fontDescription();
            fontDescription.setUsedSize(averageSize * fontDescription.computedSize() / parentStyle->fontDescription().computedSize());
            firstLetterStyle->setFontDescription(FontCascadeDescription { fontDescription });
        }

        builder.updateAfterDescendants(*block);
    }

    return stillHasNodes;
}

TextAutoSizingValue::~TextAutoSizingValue()
{
    reset();
}

void TextAutoSizingValue::reset()
{
    for (auto& node : m_autoSizedNodes) {
        CheckedPtr renderer = node->renderer();
        if (!renderer)
            continue;

        CheckedPtr parentRenderer = renderer->parent();
        if (!parentRenderer)
            continue;

        // Reset the font size back to the original specified size
        auto fontDescription = renderer->style().fontDescription();
        float originalSize = fontDescription.computedSize();
        if (fontDescription.usedSize() != originalSize) {
            fontDescription.setUsedSize(originalSize);
            auto style = cloneRenderStyleWithFirstLetterStyle(protect(parentRenderer->style()));
            style->setFontDescription(FontCascadeDescription { fontDescription });
            parentRenderer->setStyle(WTF::move(style));
        }

        // Reset the line height of the parent.
        if (parentRenderer->isAnonymousBlock())
            parentRenderer = parentRenderer->parent();

        CheckedRef parentStyle = parentRenderer->style();
        auto& originalLineHeight = parentStyle->lineHeight();
        if (originalLineHeight == parentStyle->textAutosizingAdjustedLineHeight())
            continue;

        auto newParentStyle = cloneRenderStyleWithFirstLetterStyle(parentStyle);
        newParentStyle->setTextAutosizingAdjustedLineHeight(Style::LineHeight { originalLineHeight });
        newParentStyle->setFontDescription(WTF::move(fontDescription));
        parentRenderer->setStyle(WTF::move(newParentStyle));
    }
}

// MARK: - TextAutoSizing

TextAutoSizing::TextAutoSizing() = default;
TextAutoSizing::~TextAutoSizing() = default;

void TextAutoSizing::addTextNode(Text& node, float candidateSize)
{
    LOG(TextAutosizing, " addAutoSizedNode %p candidateSize=%f", &node, candidateSize);
    CheckedRef style = node.renderer()->parent()->style();
    auto addResult = m_textNodes.add<TextAutoSizingHashTranslator>(style.get(), nullptr);
    if (addResult.isNewEntry)
        addResult.iterator->value = makeUnique<TextAutoSizingValue>();
    addResult.iterator->value->addTextNode(node, candidateSize);
}

void TextAutoSizing::updateRenderTree()
{
    m_textNodes.removeIf([](auto& keyAndValue) {
        return keyAndValue.value->adjustTextNodeSizes() == TextAutoSizingValue::StillHasNodes::No;
    });
}

void TextAutoSizing::reset()
{
    m_textNodes.clear();
}

} // namespace WebCore
