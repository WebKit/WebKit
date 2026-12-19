/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2000 Dirk Mueller (mueller@kde.org)
 * Copyright (C) 2003-2025 Apple Inc. All rights reserved.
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
 *
 */

#include "config.h"
#include "FontCascade.h"

#include "ComplexTextController.h"
#include "DisplayList.h"
#include "DisplayListRecorderImpl.h"
#include "FloatRect.h"
#include "FontCache.h"
#include "FontCascadeCache.h"
#include "FontCascadeInlines.h"
#include "FontInlines.h"
#include "GlyphBuffer.h"
#include "GraphicsContext.h"
#include "LayoutRect.h"
#include "TextRun.h"
#include "TextShapingResultAndDisplayList.h"
#include "WidthIterator.h"
#include <ranges>
#include <unicode/uchar.h>
#include <wtf/MainThread.h>
#include <wtf/MathExtras.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/RobinHoodHashSet.h>
#include <wtf/SortedArrayMap.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/AtomStringHash.h>
#include <wtf/text/CharacterProperties.h>
#include <wtf/text/StringBuilder.h>
#include <wtf/text/TextStream.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(FontCascade);

using namespace WTF::Unicode;

TextShapingContext::TextShapingContext(const FontCascade& fontCascade)
    : hasKerningOrLigatures(fontCascade.enableKerning() || fontCascade.requiresShaping())
    , hasWordSpacingOrLetterSpacing(fontCascade.wordSpacing() || fontCascade.letterSpacing())
    , hasTextSpacing(!fontCascade.textAutospace().isNoAutospace())
{
}

Markable<FontCascade::CodePath> FontCascade::s_forcedCodePath = std::nullopt;

static std::atomic<unsigned> lastFontCascadeGeneration { 0 };

// ============================================================================================
// FontCascade Implementation (Cross-Platform Portion)
// ============================================================================================

FontCascade::FontCascade() = default;

FontCascade::FontCascade(FontCascadeDescription&& description)
    : m_fontDescription(WTF::move(description))
    , m_generation(++lastFontCascadeGeneration)
    , m_useBackslashAsYenSymbol(computeUseBackslashAsYenSymbol())
    , m_enableKerning(computeEnableKerning())
    , m_requiresShaping(computeRequiresShaping())
{
    m_fontDescription.setShouldDisableLigaturesForSpacing(false);
}

FontCascade::FontCascade(FontCascadeDescription&& description, const FontCascade& other)
    : m_fontDescription(WTF::move(description))
    , m_spacing(other.m_spacing)
    , m_generation(++lastFontCascadeGeneration)
    , m_useBackslashAsYenSymbol(computeUseBackslashAsYenSymbol())
    , m_enableKerning(computeEnableKerning())
    , m_requiresShaping(computeRequiresShaping())
{
}

static FontCascadeDescription descriptionForPlatformData(const FontPlatformData& platformData)
{
    FontCascadeDescription description;
    description.setComputedSize(platformData.size());
    description.setUsedSize(platformData.size());
    description.setIsItalic(platformData.hasItalicTrait());
    description.setWeight(platformData.hasBoldTrait() ? boldWeightValue() : normalWeightValue());
    return description;
}

FontCascade::FontCascade(const FontPlatformData& platformData)
    : m_fontDescription(descriptionForPlatformData(platformData))
    , m_fonts(FontCascadeFonts::createForPlatformFont(platformData))
    , m_enableKerning(computeEnableKerning())
    , m_requiresShaping(computeRequiresShaping())
{
}

FontCascade::FontCascade(const FontCascade& other)
    : m_fontDescription(other.m_fontDescription)
    , m_spacing(other.m_spacing)
    , m_fonts(other.m_fonts)
    , m_fontSelector(other.m_fontSelector)
    , m_generation(other.m_generation)
    , m_useBackslashAsYenSymbol(other.m_useBackslashAsYenSymbol)
    , m_enableKerning(other.m_enableKerning)
    , m_requiresShaping(other.m_requiresShaping)
{
}

FontCascade::~FontCascade() = default;

FontCascade& FontCascade::operator=(const FontCascade& other)
{
    m_fontDescription = other.m_fontDescription;
    m_fonts = other.m_fonts;
    m_spacing = other.m_spacing;
    m_generation = other.m_generation;
    m_useBackslashAsYenSymbol = other.m_useBackslashAsYenSymbol;
    m_enableKerning = other.m_enableKerning;
    m_requiresShaping = other.m_requiresShaping;
    m_fontSelector = other.m_fontSelector;
    return *this;
}

bool FontCascade::operator==(const FontCascade& other) const
{
    if (m_fontDescription != other.m_fontDescription || m_spacing != other.m_spacing)
        return false;

    if (m_fonts != other.m_fonts)
        return false;

    if (!m_fonts)
        return true;

    if (fontSelector() != other.fontSelector())
        return false;

    // Can these cases actually somehow occur? All fonts should get wiped out by full style recalc.
    if (fontSelectorVersion() != other.fontSelectorVersion())
        return false;

    if (m_fonts->generation() != other.m_fonts->generation())
        return false;

    return true;
}

bool FontCascade::isCurrent(const FontSelector& fontSelector) const
{
    if (!m_fonts)
        return false;
    if (m_fonts->generation() != FontCache::forCurrentThread().generation())
        return false;
    if (fontSelectorVersion() != fontSelector.version())
        return false;

    return true;
}

unsigned FontCascade::fontSelectorVersion() const
{
    return m_fontSelector ? m_fontSelector->version() : 0;
}

void FontCascade::updateFonts(Ref<FontCascadeFonts>&& fonts) const
{
    // FIXME: Ideally we'd only update m_generation if the fonts changed.
    m_fonts = WTF::move(fonts);
    m_generation = ++lastFontCascadeGeneration;
}

void FontCascade::update(RefPtr<FontSelector>&& fontSelector) const
{
    m_fontSelector = WTF::move(fontSelector);
    updateFonts(protect(FontCascadeCache::forCurrentThread())->retrieveOrAddCachedFonts(m_fontDescription, protect(this->fontSelector())));
}

TextShapingResult FontCascade::layoutText(CodePath codePathToUse, const TextRun& run, unsigned from, unsigned to, ForTextEmphasis forTextEmphasis) const
{
    if (RefPtr fonts = this->fonts()) {
        if (auto* cached = fonts->getOrCreateCachedShapedText(run, *this, from, to, forTextEmphasis))
            return cached->textShapingResult;
    }

    if (shouldUseComplexTextController(codePathToUse))
        return layoutComplexText(run, from, to, forTextEmphasis);

    return layoutSimpleText(run, from, to, forTextEmphasis);
}

FloatSize FontCascade::drawText(GraphicsContext& context, const TextRun& run, const FloatPoint& point, unsigned from, std::optional<unsigned> to, CustomFontNotReadyAction customFontNotReadyAction) const
{
    if (!context.drawsText())
        return { };

    unsigned destination = to.value_or(run.length());
    auto glyphBuffer = layoutText(codePath(run, from, to), run, from, destination).glyphBuffer;
    glyphBuffer.flatten();

    context.willDrawGlyphsForText(run.text(), glyphBuffer, from, destination, customFontNotReadyAction == CustomFontNotReadyAction::UseFallbackIfFontNotReady);

    if (glyphBuffer.isEmpty())
        return FloatSize();

    FloatPoint startPoint = point + WebCore::size(glyphBuffer.initialAdvance());
    drawGlyphBuffer(context, glyphBuffer, startPoint, customFontNotReadyAction);
    return startPoint - point;
}

void FontCascade::drawBidiText(GraphicsContext& context, const TextRun& run, const FloatPoint& point, CustomFontNotReadyAction customFontNotReadyAction) const
{
    auto currentPoint = point;
    for (auto& subrun : run.visuallyOrderedSubruns())
        currentPoint.move(drawText(context, subrun, currentPoint, 0, std::nullopt, customFontNotReadyAction));
}

void FontCascade::drawEmphasisMarks(GraphicsContext& context, const TextRun& run, const AtomString& mark, const FloatPoint& point, unsigned from, std::optional<unsigned> to) const
{
    if (context.paintingDisabled() || isLoadingCustomFonts())
        return;

    unsigned destination = to.value_or(run.length());

    auto glyphBuffer = layoutText(codePath(run, from, to), run, from, destination, ForTextEmphasis::Yes).glyphBuffer;
    glyphBuffer.flatten();

    if (glyphBuffer.isEmpty())
        return;

    FloatPoint startPoint = point + WebCore::size(glyphBuffer.initialAdvance());
    drawEmphasisMarks(context, glyphBuffer, mark, startPoint);
}

RefPtr<const DisplayList::DisplayList> FontCascade::displayListForTextRun(GraphicsContext& context, const TextRun& run, unsigned from, std::optional<unsigned> to, CustomFontNotReadyAction customFontNotReadyAction) const
{
    ASSERT(!context.paintingDisabled());
    unsigned destination = to.value_or(run.length());

    // FIXME: Use the fast code path once it handles partial runs with kerning and ligatures. See http://webkit.org/b/100050
    CodePath codePathToUse = codePath(run);
    if (codePathToUse != CodePath::Complex && !canHandleRunAsSimpleText(run, from, destination))
        codePathToUse = CodePath::Complex;

    auto glyphBuffer = layoutText(codePathToUse, run, from, destination).glyphBuffer;
    glyphBuffer.flatten();

    return displayListForGlyphBuffer(context, glyphBuffer, customFontNotReadyAction);
}

RefPtr<const DisplayList::DisplayList> FontCascade::displayListForGlyphBuffer(GraphicsContext& context, const GlyphBuffer& glyphBuffer,  CustomFontNotReadyAction customFontNotReadyAction) const
{
    ASSERT(!context.paintingDisabled());

    if (glyphBuffer.isEmpty())
        return nullptr;

    auto drawGlyphsMode = DisplayList::Recorder::drawGlyphsModeForGlyphDisplayList(context);

    Ref recordingContext = DisplayList::RecorderImpl::create(context.state().clone(GraphicsContextState::Purpose::Initial), { },
        context.getCTM(GraphicsContext::DefinitelyIncludeDeviceScale), context.colorSpace(), drawGlyphsMode);

    FloatPoint startPoint = toFloatPoint(WebCore::size(glyphBuffer.initialAdvance()));
    drawGlyphBuffer(recordingContext, glyphBuffer, startPoint, customFontNotReadyAction);

    return recordingContext->takeDisplayList();
}

float FontCascade::widthOfTextRange(const TextRun& run, unsigned from, unsigned to, float& outWidthBeforeRange, float& outWidthAfterRange) const
{
    ASSERT(from <= to);
    ASSERT(to <= run.length());

    if (!run.length())
        return 0;

    float offsetBeforeRange = 0;
    float offsetAfterRange = 0;
    float totalWidth = 0;

    if (shouldUseComplexTextController(codePath(run))) {
        ComplexTextController complexIterator(*this, run);
        complexIterator.advance(from, nullptr, GlyphIterationStyle::IncludePartialGlyphs);
        offsetBeforeRange = complexIterator.runWidthSoFar();
        complexIterator.advance(to, nullptr, GlyphIterationStyle::IncludePartialGlyphs);
        offsetAfterRange = complexIterator.runWidthSoFar();
        complexIterator.advance(run.length(), nullptr, GlyphIterationStyle::IncludePartialGlyphs);
        totalWidth = complexIterator.runWidthSoFar();
    } else {
        WidthIterator simpleIterator(*this, run);
        GlyphBuffer glyphBuffer;
        simpleIterator.advance(from, glyphBuffer);
        offsetBeforeRange = simpleIterator.runWidthSoFar();
        simpleIterator.advance(to, glyphBuffer);
        offsetAfterRange = simpleIterator.runWidthSoFar();
        simpleIterator.advance(run.length(), glyphBuffer);
        totalWidth = simpleIterator.runWidthSoFar();
        simpleIterator.finalize(glyphBuffer);
        // FIXME: Finalizing the WidthIterator can affect the total width.
        // We might need to adjust the various widths we've measured to account for that.
    }

    outWidthBeforeRange = offsetBeforeRange;
    outWidthAfterRange = totalWidth - offsetAfterRange;
    return offsetAfterRange - offsetBeforeRange;
}

float FontCascade::width(StringView text) const
{
    TextRun run { text };
    return width (run);
}

float FontCascade::width(const TextRun& run, GlyphOverflow* glyphOverflow) const
{
    if (!run.length())
        return 0;

    CodePath codePathToUse = codePath(run);
    if (codePathToUse != CodePath::Complex) {
        // The simple path can optimize the case where glyph overflow is not observable.
        if (codePathToUse != CodePath::SimpleWithGlyphOverflow && (glyphOverflow && !glyphOverflow->computeBounds))
            glyphOverflow = nullptr;
    }

    Ref fonts = *this->fonts();
    auto* cacheEntry = fonts->glyphGeometryCache().add(run, { }, TextShapingContext { *this });

    if (cacheEntry && cacheEntry->width) {
        if (!glyphOverflow)
            return *cacheEntry->width;
        if (cacheEntry->glyphOverflow && cacheEntry->glyphOverflow->computeBounds == glyphOverflow->computeBounds) {
            *glyphOverflow = *cacheEntry->glyphOverflow;
            return *cacheEntry->width;
        }
    }

    float result = width(codePathToUse, run, glyphOverflow);

    if (cacheEntry) {
        cacheEntry->width = result;
        if (glyphOverflow)
            cacheEntry->glyphOverflow = *glyphOverflow;
    }
    return result;
}

float FontCascade::width(CodePath codePathToUse, const TextRun& run, GlyphOverflow* glyphOverflow) const
{
    if (shouldUseComplexTextController(codePathToUse)) {
        ComplexTextController controller(*this, run, true);
        if (glyphOverflow) {
            glyphOverflow->top = std::max<double>(glyphOverflow->top, -controller.minGlyphBoundingBoxY() - (glyphOverflow->computeBounds ? 0 : metricsOfPrimaryFont().ascent()));
            glyphOverflow->bottom = std::max<double>(glyphOverflow->bottom, controller.maxGlyphBoundingBoxY() - (glyphOverflow->computeBounds ? 0 : metricsOfPrimaryFont().descent()));
            glyphOverflow->left = std::max<double>(0, -controller.minGlyphBoundingBoxX());
            glyphOverflow->right = std::max<double>(0, controller.maxGlyphBoundingBoxX() - controller.totalAdvance().width());
        }
        return controller.totalAdvance().width();
    }

    WidthIterator it(*this, run, glyphOverflow);
    GlyphBuffer glyphBuffer;
    it.advance(run.length(), glyphBuffer);
    it.finalize(glyphBuffer);
    if (glyphOverflow) {
        glyphOverflow->top = std::max<double>(glyphOverflow->top, -it.minGlyphBoundingBoxY() - (glyphOverflow->computeBounds ? 0 : metricsOfPrimaryFont().ascent()));
        glyphOverflow->bottom = std::max<double>(glyphOverflow->bottom, it.maxGlyphBoundingBoxY() - (glyphOverflow->computeBounds ? 0 : metricsOfPrimaryFont().descent()));
        glyphOverflow->left = it.firstGlyphOverflowX();
        glyphOverflow->right = it.lastGlyphOverflowX();
    }
    return it.runWidthSoFar();
}

NEVER_INLINE float FontCascade::widthForSimpleTextSlow(StringView text, TextDirection textDirection, DirectionalOverride directionalOverride, GlyphGeometryCacheEntry* cacheEntry) const
{
    float result = 0;
    if (!primaryFontCanApplyTransforms()) {
        TextRun run { text, 0, 0, ExpansionBehavior::defaultBehavior(), textDirection, directionalOverride == DirectionalOverride::Yes, false };
        result = width(CodePath::Simple, run);
    } else {
        // Like WidthIterator, the simple path shapes by direction alone.
        GlyphBuffer glyphBuffer;
        Ref font = primaryFont();

        auto addGlyphsFromText = [&](GlyphBuffer& glyphBuffer, const Font& font, auto characters) {
            for (size_t i = 0; i < characters.size(); ++i) {
                char32_t character = characters[i];
                auto glyph = font.glyphForCharacter(textDirection == TextDirection::RTL ? TextRenderingPolicies::mirrorCharacterIfNeeded(character) : character);
                glyphBuffer.add(glyph, font, font.widthForGlyph(glyph), i);
            }
        };

        if (text.is8Bit())
            addGlyphsFromText(glyphBuffer, font, text.span8());
        else
            addGlyphsFromText(glyphBuffer, font, text.span16());

        auto initialAdvance = font->applyTransforms(glyphBuffer, 0, 0, enableKerning(), requiresShaping(), fontDescription().usedLocale(), text, textDirection);
        for (size_t i = 0; i < glyphBuffer.size(); ++i)
            result += WebCore::width(glyphBuffer.advanceAt(i));
        result += WebCore::width(initialAdvance);
    }
    if (cacheEntry)
        cacheEntry->width = result;
    return result;
}

float FontCascade::widthForSimpleTextWithFixedPitch(StringView text, bool whitespaceIsCollapsed) const
{
    if (text.isEmpty())
        return 0;

    auto monospaceCharacterWidth = primaryFont().spaceWidth();
    if (whitespaceIsCollapsed)
        return text.length() * monospaceCharacterWidth;

    auto* cacheEntry = fonts()->glyphGeometryCache().add(text, { });
    if (cacheEntry && cacheEntry->width)
        return *cacheEntry->width;

    auto width = 0.f;
    for (unsigned index = 0; index < text.length(); ++index) {
        auto character = text[index];
        ASSERT(character != tabCharacter); // canUseSimplifiedTextMeasuring will return false for tab character with !whitespaceIsCollapsed.
        if (character == newlineCharacter || character == lineSeparator || character == paragraphSeparator) {
            // Zero width.
        } else if (character >= space)
            width += monospaceCharacterWidth;
        if (index && character == space)
            width += wordSpacing();
    }

    if (cacheEntry)
        cacheEntry->width = width;
    return width;
}

std::optional<float> FontCascade::zeroWidth() const
{
    if (!metricsOfPrimaryFont().zeroWidth())
        return std::nullopt;

    auto glyphData = glyphDataForCharacter('0', false);
    if (!glyphData.isValid())
        return std::nullopt;
    return glyphData.font->fontMetrics().zeroWidth();
}

std::optional<float> FontCascade::ideogramWidth() const
{
    return protect(m_fonts)->ideogramWidth(m_fontDescription, protect(fontSelector()).get());
}

GlyphData FontCascade::glyphDataForCharacter(char32_t c, bool mirror, FontVariant variant, std::optional<ResolvedEmojiPolicy> resolvedEmojiPolicy) const
{
    if (variant == FontVariant::Auto) {
        if (auto capital = capitalForSynthesizedSmallCaps(c)) {
            c = *capital;
            variant = FontVariant::SmallCaps;
        } else
            variant = FontVariant::Normal;
    }

    if (mirror)
        c = u_charMirror(c);

    auto emojiPolicy = resolvedEmojiPolicy.value_or(resolveEmojiPolicy(m_fontDescription.variantEmoji(), c));

    Ref fonts = *this->fonts();
    SUPPRESS_UNCOUNTED_ARG return fonts->glyphDataForCharacter(c, m_fontDescription, fontSelector(), variant, emojiPolicy);
}

std::optional<char32_t> FontCascade::capitalForSynthesizedSmallCaps(char32_t character) const
{
    if (!isSmallCaps())
        return std::nullopt;

    char32_t capital = u_toupper(character);
    if (capital == character)
        return std::nullopt;

    // A small-caps face already has small capitals: it draws the character itself, not its capital.
    RefPtr font = glyphDataForCharacter(character, false, FontVariant::Normal).font;
    if (font && font->isSmallCapsFace())
        return std::nullopt;

    return capital;
}

bool FontCascade::canUseSimplifiedTextMeasuring(char32_t character, FontVariant fontVariant, bool whitespaceIsCollapsed, const Font& primaryFont) const
{
    if (character == tabCharacter && !whitespaceIsCollapsed)
        return false;

    // We cache whitespaceIsCollapsed = true result. false case is handled above.
    whitespaceIsCollapsed = true;
    bool isCacheable = fontVariant == FontVariant::Auto && isLatin1(character);
    size_t baseIndex = static_cast<size_t>(character) * bitsPerCharacterInCanUseSimplifiedTextMeasuringForAutoVariantCache;
    if (isCacheable) {
        static_assert(0 < bitsPerCharacterInCanUseSimplifiedTextMeasuringForAutoVariantCache);
        static_assert(1 < bitsPerCharacterInCanUseSimplifiedTextMeasuringForAutoVariantCache);
        if (m_canUseSimplifiedTextMeasuringForAutoVariantCache.get(baseIndex))
            return m_canUseSimplifiedTextMeasuringForAutoVariantCache.get(baseIndex + 1);
    }

    bool result = WidthIterator::characterCanUseSimplifiedTextMeasuring(character, whitespaceIsCollapsed);
    if (result) {
        constexpr bool mirror = false;
        auto glyphData = glyphDataForCharacter(character, mirror, fontVariant);
        result = glyphData.isValid() && glyphData.font == &primaryFont;
    }

    if (isCacheable) {
        m_canUseSimplifiedTextMeasuringForAutoVariantCache.set(baseIndex, true);
        m_canUseSimplifiedTextMeasuringForAutoVariantCache.set(baseIndex + 1, result);
    }
    return result;
}

// For font families where any of the fonts don't have a valid entry in the OS/2 table
// for avgCharWidth, fallback to the legacy webkit behavior of getting the avgCharWidth
// from the width of a '0'. This only seems to apply to a fixed number of Mac fonts,
// but, in order to get similar rendering across platforms, we do this check for
// all platforms.
bool FontCascade::hasValidAverageCharWidth() const
{
    ASSERT(isMainThread());

    const auto& family = firstFamily().name;
    if (family.isEmpty())
        return false;

    if (!primaryFont().platformData().hasValidAverageCharWidth())
        return false;

    static constexpr SortedArraySet set { WTF::toArray<ComparableASCIILiteral>({
        "#GungSeo"_s,
        "#HeadLineA"_s,
        "#PCMyungjo"_s,
        "#PilGi"_s,
        "American Typewriter"_s,
        "Apple Braille"_s,
        "Apple LiGothic"_s,
        "Apple LiSung"_s,
        "Apple Symbols"_s,
        "AppleGothic"_s,
        "AppleMyungjo"_s,
        "Arial Hebrew"_s,
        "Chalkboard"_s,
        "Cochin"_s,
        "Corsiva Hebrew"_s,
        "Courier"_s,
        "Euphemia UCAS"_s,
        "Geneva"_s,
        "Gill Sans"_s,
        "Hei"_s,
        "Helvetica"_s,
        "Hoefler Text"_s,
        "InaiMathi"_s,
        "Kai"_s,
        "Lucida Grande"_s,
        "Marker Felt"_s,
        "Monaco"_s,
        "Mshtakan"_s,
        "New Peninim MT"_s,
        "Osaka"_s,
        "Raanana"_s,
        "STHeiti"_s,
        "Symbol"_s,
        "Times"_s,
    }) };
    return !set.contains(family);
}

bool FontCascade::fastAverageCharWidthIfAvailable(float& width) const
{
    bool success = hasValidAverageCharWidth();
    if (success)
        width = roundf(primaryFont().avgCharWidth()); // FIXME: primaryFont() might not correspond to firstFamily().
    return success;
}

Vector<LayoutRect> FontCascade::characterSelectionRectsForText(const TextRun& run, const LayoutRect& selectionRect, unsigned from, std::optional<unsigned> toOrEndOfRun) const
{
    unsigned to = toOrEndOfRun.value_or(run.length());
    ASSERT(from <= to);

    bool rtl = run.rtl();

    // FIXME: We could further optimize this by using the simple text codepath when applicable.
    ComplexTextController controller(*this, run);
    controller.advance(from);

    return Vector<LayoutRect>(to - from, [&](size_t i) {
        auto current = from + i + 1;
        auto characterRect = selectionRect;
        auto beforeWidth = controller.runWidthSoFar();

        controller.advance(current);
        auto afterWidth = controller.runWidthSoFar();

        characterRect.move(rtl ? controller.totalAdvance().width() - afterWidth : beforeWidth, 0);
        characterRect.setWidth(LayoutUnit::fromFloatCeil(afterWidth - beforeWidth));
        return characterRect;
    });
}

void FontCascade::adjustSelectionRectForText(bool canUseSimplifiedTextMeasuring, const TextRun& run, LayoutRect& selectionRect, unsigned from, std::optional<unsigned> to) const
{
    unsigned destination = to.value_or(run.length());

    // FIXME: Use the fast code path once it handles partial runs with kerning and ligatures. See http://webkit.org/b/100050
    CodePath codePathToUse = codePath(run);
    if (codePathToUse != CodePath::Complex) {
        if (canUseSimplifiedTextMeasuring && canTakeFixedPitchFastContentMeasuring())
            return adjustSelectionRectForSimpleTextWithFixedPitch(run, selectionRect, from, destination);

        if (!canHandleRunAsSimpleText(run, from, destination))
            codePathToUse = CodePath::Complex;
    }

    if (shouldUseComplexTextController(codePathToUse))
        return adjustSelectionRectForComplexText(run, selectionRect, from, destination);

    return adjustSelectionRectForSimpleText(run, selectionRect, from, destination);
}

int FontCascade::offsetForPosition(const TextRun& run, float x, bool includePartialGlyphs) const
{
    if (shouldUseComplexTextController(codePath(run, x)))
        return offsetForPositionForComplexText(run, x, includePartialGlyphs);

    return offsetForPositionForSimpleText(run, x, includePartialGlyphs);
}

bool FontCascade::canHandleRunAsSimpleText(const TextRun& run, unsigned from, unsigned to) const
{
    if (!(enableKerning() || requiresShaping()) || (!from && to == run.length()))
        return true;

    // FIXME: Use the fast code path once it handles partial runs with kerning and ligatures. See http://webkit.org/b/100050
    return !primaryFontCanApplyTransforms();
}

bool FontCascade::primaryFontCanApplyTransforms() const
{
    return protect(primaryFont())->canApplyTransforms({
        .enableKerning = enableKerning(),
        .requiresShaping = requiresShaping(),
        .synthesizesSmallCaps = fontDescription().variantCaps() != FontVariantCaps::Normal,
        .emojiPresentation = fontDescription().variantEmoji() == FontVariantEmoji::Emoji,
    });
}

void FontCascade::setForcedCodePath(Markable<CodePath> p)
{
    s_forcedCodePath = p;
}

Markable<FontCascade::CodePath> FontCascade::forcedCodePath()
{
    return s_forcedCodePath;
}

FontCascade::CodePath FontCascade::codePath(const TextRun& run, std::optional<unsigned> from, std::optional<unsigned> to) const
{
    if (s_forcedCodePath)
        return *s_forcedCodePath;

    if (!canHandleRunAsSimpleText(run, from.value_or(0), to.value_or(run.length())))
        return CodePath::Complex;

    // FIXME: https://bugs.webkit.org/show_bug.cgi?id=150791: @font-face features should also cause this to be complex.

    if (!run.characterScanForCodePath())
        return CodePath::Simple;

    if (run.is8Bit())
        return CodePath::Simple;

    // Start from 0 since drawing and highlighting also measure the characters before run->from.
    return characterRangeCodePath(run.span16());
}

FontCascade::CodePath FontCascade::characterRangeCodePath(std::span<const char16_t> span)
{
    // FIXME: Should use a UnicodeSet in ports where ICU is used. Note that we 
    // can't simply use UnicodeCharacter Property/class because some characters
    // are not 'combining', but still need to go to the complex path.
    // Alternatively, we may as well consider binary search over a sorted
    // list of ranges.
    CodePath result = CodePath::Simple;
    bool previousCharacterIsEmojiGroupCandidate = false;
    size_t size = span.size();
    for (size_t i = 0; i < size; ++i) {
        auto c = span[i];
        if (c == zeroWidthJoiner && previousCharacterIsEmojiGroupCandidate)
            return CodePath::Complex;
        
        previousCharacterIsEmojiGroupCandidate = false;
        if (c < 0x2E5) // U+02E5 through U+02E9 (Modifier Letters : Tone letters)  
            continue;
        if (c <= 0x2E9) 
            return CodePath::Complex;

        if (c < 0x300) // U+0300 through U+036F Combining diacritical marks
            continue;
        if (c <= 0x36F)
            return CodePath::Complex;

        if (c < 0x0591 || c == 0x05BE) // U+0591 through U+05CF excluding U+05BE Hebrew combining marks, Hebrew punctuation Paseq, Sof Pasuq and Nun Hafukha
            continue;
        if (c <= 0x05CF)
            return CodePath::Complex;

        // U+0600 through U+109F Arabic, Syriac, Thaana, NKo, Samaritan, Mandaic,
        // Devanagari, Bengali, Gurmukhi, Gujarati, Oriya, Tamil, Telugu, Kannada, 
        // Malayalam, Sinhala, Thai, Lao, Tibetan, Myanmar
        if (c < 0x0600) 
            continue;
        if (c <= 0x109F)
            return CodePath::Complex;

        // U+1100 through U+11FF Hangul Jamo (only Ancient Korean should be left here if you precompose;
        // Modern Korean will be precomposed as a result of step A)
        if (c < 0x1100)
            continue;
        if (c <= 0x11FF)
            return CodePath::Complex;

        if (c < 0x135D) // U+135D through U+135F Ethiopic combining marks
            continue;
        if (c <= 0x135F)
            return CodePath::Complex;

        if (c < 0x1700) // U+1780 through U+18AF Tagalog, Hanunoo, Buhid, Taghanwa,Khmer, Mongolian
            continue;
        if (c <= 0x18AF)
            return CodePath::Complex;

        if (c < 0x1900) // U+1900 through U+194F Limbu (Unicode 4.0)
            continue;
        if (c <= 0x194F)
            return CodePath::Complex;

        if (c < 0x1980) // U+1980 through U+19DF New Tai Lue
            continue;
        if (c <= 0x19DF)
            return CodePath::Complex;

        if (c < 0x1A00) // U+1A00 through U+1CFF Buginese, Tai Tham, Balinese, Batak, Lepcha, Vedic
            continue;
        if (c <= 0x1CFF)
            return CodePath::Complex;

        if (c < 0x1DC0) // U+1DC0 through U+1DFF Comining diacritical mark supplement
            continue;
        if (c <= 0x1DFF)
            return CodePath::Complex;

        // U+1E00 through U+2000 characters with diacritics and stacked diacritics
        if (c <= 0x2000) {
            result = CodePath::SimpleWithGlyphOverflow;
            continue;
        }

        if (c < 0x20D0) // U+20D0 through U+20FF Combining marks for symbols
            continue;
        if (c <= 0x20FF)
            return CodePath::Complex;

        if (c < 0x26F9)
            continue;
        if (c < 0x26FA)
            return CodePath::Complex;

        if (c < 0x2CEF) // U+2CEF through U+2CF1 Combining marks for Coptic
            continue;
        if (c <= 0x2CF1)
            return CodePath::Complex;

        if (c < 0x302A) // U+302A through U+302F Ideographic and Hangul Tone marks
            continue;
        if (c <= 0x302F)
            return CodePath::Complex;

        if (c < 0x3099)
            continue;
        if (c < 0x309D)
            return CodePath::Complex; // KATAKANA-HIRAGANA (SEMI-)VOICED SOUND MARKS require character composition

        if (c < 0xA67C) // U+A67C through U+A67D Combining marks for old Cyrillic
            continue;
        if (c <= 0xA67D)
            return CodePath::Complex;

        if (c < 0xA6F0) // U+A6F0 through U+A6F1 Combining mark for Bamum
            continue;
        if (c <= 0xA6F1)
            return CodePath::Complex;

        // U+A800 through U+ABFF Nagri, Phags-pa, Saurashtra, Devanagari Extended,
        // Hangul Jamo Ext. A, Javanese, Myanmar Extended A, Tai Viet, Meetei Mayek,
        if (c < 0xA800) 
            continue;
        if (c <= 0xABFF)
            return CodePath::Complex;

        if (c < 0xD7B0) // U+D7B0 through U+D7FF Hangul Jamo Ext. B
            continue;
        if (c <= 0xD7FF)
            return CodePath::Complex;

        if (c <= 0xDBFF) {
            // High surrogate

            if (i + 1 == size)
                continue;

            char16_t next = span[++i];
            if (!U16_IS_TRAIL(next))
                continue;

            char32_t supplementaryCharacter = U16_GET_SUPPLEMENTARY(c, next);

            if (supplementaryCharacter < 0x10A00)
                continue;
            if (supplementaryCharacter < 0x10A60) // Kharoshthi
                return CodePath::Complex;
            if (supplementaryCharacter < 0x11000)
                continue;
            if (supplementaryCharacter < 0x11080) // Brahmi
                return CodePath::Complex;
            if (supplementaryCharacter < 0x110D0) // Kaithi
                return CodePath::Complex;
            if (supplementaryCharacter < 0x11100)
                continue;
            if (supplementaryCharacter < 0x11150) // Chakma
                return CodePath::Complex;
            if (supplementaryCharacter < 0x11180) // Mahajani
                return CodePath::Complex;
            if (supplementaryCharacter < 0x111E0) // Sharada
                return CodePath::Complex;
            if (supplementaryCharacter < 0x11200)
                continue;
            if (supplementaryCharacter < 0x11250) // Khojki
                return CodePath::Complex;
            if (supplementaryCharacter < 0x112B0)
                continue;
            if (supplementaryCharacter < 0x11300) // Khudawadi
                return CodePath::Complex;
            if (supplementaryCharacter < 0x11380) // Grantha
                return CodePath::Complex;
            if (supplementaryCharacter < 0x11400)
                continue;
            if (supplementaryCharacter < 0x11480) // Newa
                return CodePath::Complex;
            if (supplementaryCharacter < 0x114E0) // Tirhuta
                return CodePath::Complex;
            if (supplementaryCharacter < 0x11580)
                continue;
            if (supplementaryCharacter < 0x11600) // Siddham
                return CodePath::Complex;
            if (supplementaryCharacter < 0x11660) // Modi
                return CodePath::Complex;
            if (supplementaryCharacter < 0x11680)
                continue;
            if (supplementaryCharacter < 0x116D0) // Takri
                return CodePath::Complex;
            if (supplementaryCharacter < 0x11700)
                continue;
            if (supplementaryCharacter < 0x11C00) // Ahom, Dogra, Dives Akuru, Nandinagari, Zanabazar Square, Soyombo, Warang Citi, Pau Cin Hau
                return CodePath::Complex;
            if (supplementaryCharacter < 0x11C70) // Bhaiksuki
                return CodePath::Complex;
            if (supplementaryCharacter < 0x11CC0) // Marchen
                return CodePath::Complex;
            if (supplementaryCharacter < 0x16B00)
                continue;
            if (supplementaryCharacter < 0x16B90) // Pahawh Hmong
                return CodePath::Complex;
            if (supplementaryCharacter < 0x1E900)
                continue;
            if (supplementaryCharacter < 0x1E960) // Adlam
                return CodePath::Complex;
            if (supplementaryCharacter < 0x1F1E6) // U+1F1E6 through U+1F1FF Regional Indicator Symbols
                continue;
            if (supplementaryCharacter <= 0x1F1FF)
                return CodePath::Complex;

            if (isEmojiFitzpatrickModifier(supplementaryCharacter))
                return CodePath::Complex;
            if (isEmojiGroupCandidate(supplementaryCharacter)) {
                previousCharacterIsEmojiGroupCandidate = true;
                continue;
            }

            if (supplementaryCharacter < 0xE0000)
                continue;
            if (supplementaryCharacter < 0xE0080) // Tags
                return CodePath::Complex;
            if (supplementaryCharacter < 0xE0100) // U+E0100 through U+E01EF Unicode variation selectors.
                continue;
            if (supplementaryCharacter <= 0xE01EF)
                return CodePath::Complex;

            // FIXME: Check for Brahmi (U+11000 block), Kaithi (U+11080 block) and other complex scripts
            // in plane 1 or higher.

            continue;
        }

        if (c < 0xFE00) // U+FE00 through U+FE0F Unicode variation selectors
            continue;
        if (c <= 0xFE0F)
            return CodePath::Complex;

        if (c < 0xFE20) // U+FE20 through U+FE2F Combining half marks
            continue;
        if (c <= 0xFE2F)
            return CodePath::Complex;
    }
    return result;
}

std::pair<unsigned, bool> FontCascade::expansionOpportunityCountInternal(std::span<const Latin1Character> characters, TextDirection direction, ExpansionBehavior expansionBehavior)
{
    unsigned count = 0;
    bool isAfterExpansion = expansionBehavior.left == ExpansionBehavior::Behavior::Forbid;
    if (expansionBehavior.left == ExpansionBehavior::Behavior::Force) {
        ++count;
        isAfterExpansion = true;
    }
    auto handleExpansionsForCharacters = [&](const auto& range) {
        for (auto character : range) {
            if (TextRenderingPolicies::treatAsSpace(character)) {
                ++count;
                isAfterExpansion = true;
            } else
                isAfterExpansion = false;
        }
    };

    if (direction == TextDirection::LTR)
        handleExpansionsForCharacters(characters);
    else
        handleExpansionsForCharacters(characters | std::views::reverse);

    if (!isAfterExpansion && expansionBehavior.right == ExpansionBehavior::Behavior::Force) {
        ++count;
        isAfterExpansion = true;
    } else if (isAfterExpansion && expansionBehavior.right == ExpansionBehavior::Behavior::Forbid) {
        ASSERT(count);
        --count;
        isAfterExpansion = false;
    }
    return std::make_pair(count, isAfterExpansion);
}

std::pair<unsigned, bool> FontCascade::expansionOpportunityCountInternal(std::span<const char16_t> characters, TextDirection direction, ExpansionBehavior expansionBehavior)
{
    unsigned count = 0;
    bool isAfterExpansion = expansionBehavior.left == ExpansionBehavior::Behavior::Forbid;
    if (expansionBehavior.left == ExpansionBehavior::Behavior::Force) {
        ++count;
        isAfterExpansion = true;
    }
    if (direction == TextDirection::LTR) {
        for (size_t i = 0; i < characters.size(); ++i) {
            char32_t character = characters[i];
            if (TextRenderingPolicies::treatAsSpace(character)) {
                ++count;
                isAfterExpansion = true;
                continue;
            }
            if (U16_IS_LEAD(character) && i + 1 < characters.size() && U16_IS_TRAIL(characters[i + 1])) {
                character = U16_GET_SUPPLEMENTARY(character, characters[i + 1]);
                ++i;
            }
            if (TextRenderingPolicies::isExpansionOpportunityIdeograph(character)) {
                if (!isAfterExpansion)
                    ++count;
                ++count;
                isAfterExpansion = true;
                continue;
            }
            isAfterExpansion = false;
        }
    } else {
        for (size_t i = characters.size(); i > 0; --i) {
            char32_t character = characters[i - 1];
            if (TextRenderingPolicies::treatAsSpace(character)) {
                ++count;
                isAfterExpansion = true;
                continue;
            }
            if (U16_IS_TRAIL(character) && i > 1 && U16_IS_LEAD(characters[i - 2])) {
                character = U16_GET_SUPPLEMENTARY(characters[i - 2], character);
                --i;
            }
            if (TextRenderingPolicies::isExpansionOpportunityIdeograph(character)) {
                if (!isAfterExpansion)
                    ++count;
                ++count;
                isAfterExpansion = true;
                continue;
            }
            isAfterExpansion = false;
        }
    }
    if (!isAfterExpansion && expansionBehavior.right == ExpansionBehavior::Behavior::Force) {
        ++count;
        isAfterExpansion = true;
    } else if (isAfterExpansion && expansionBehavior.right == ExpansionBehavior::Behavior::Forbid) {
        ASSERT(count);
        --count;
        isAfterExpansion = false;
    }
    return std::make_pair(count, isAfterExpansion);
}

std::pair<unsigned, bool> FontCascade::expansionOpportunityCount(StringView stringView, TextDirection direction, ExpansionBehavior expansionBehavior)
{
    // For each character, iterating from left to right:
    //   If it is recognized as a space, insert an opportunity after it
    //   If it is an ideograph, insert one opportunity before it and one opportunity after it
    // Do this such a way so that there are not two opportunities next to each other.
    if (stringView.is8Bit())
        return expansionOpportunityCountInternal(stringView.span8(), direction, expansionBehavior);
    return expansionOpportunityCountInternal(stringView.span16(), direction, expansionBehavior);
}

// https://www.w3.org/TR/css-text-decor-3/#text-emphasis-style-property
bool FontCascade::canReceiveTextEmphasis(char32_t c)
{
    auto mask = U_GET_GC_MASK(c);
    if (mask & (U_GC_Z_MASK | U_GC_CN_MASK | U_GC_CC_MASK | U_GC_CF_MASK))
        return false;

    // Additional word-separator characters listed in CSS Text Level 3 Editor's Draft 3 November 2010.
    // https://www.w3.org/TR/css-text-3/#word-separator
    if (c == ethiopicWordspace || c == aegeanWordSeparatorLine || c == aegeanWordSeparatorDot
        || c == ugariticWordDivider || c == tibetanMarkIntersyllabicTsheg || c == tibetanMarkDelimiterTshegBstar)
        return false;

    if (mask & U_GC_P_MASK) {
        return c == '#' || c == '%' || c == '&' || c == '@'
            || c == arabicIndicPerMilleSign
            || c == arabicIndicPerTenThousandSign
            || c == arabicPercentSign
            || c == fullwidthAmpersand
            || c == fullwidthCommercialAt
            || c == fullwidthNumberSign
            || c == fullwidthPercentSign
            || c == partAlternationMark
            || c == perMilleSign
            || c == perTenThousandSign
            || c == pilcrowSign
            || c == reversedPilcrowSign
            || c == sectionSign
            || c == smallAmpersand
            || c == smallCommercialAt
            || c == smallNumberSign
            || c == smallPercentSign
            || c == swungDash
            || c == tironianSignEt;
    }

    return true;
}

bool FontCascade::isLoadingCustomFonts() const
{
    RefPtr fonts = m_fonts;
    return fonts && fonts->isLoadingCustomFonts();
}

bool FontCascade::computeUseBackslashAsYenSymbol() const
{
    return protect(FontCache::forCurrentThread())->useBackslashAsYenSignForFamily(m_fontDescription.firstFamily().name);
}

enum class GlyphUnderlineType : uint8_t {
    SkipDescenders,
    SkipGlyph,
    DrawOverGlyph
};
    
static GlyphUnderlineType computeUnderlineType(const TextRun& textRun, const GlyphBuffer& glyphBuffer, unsigned index)
{
    // In general, we want to skip descenders. However, skipping descenders on CJK characters leads to undesirable renderings,
    // so we want to draw through CJK characters (on a character-by-character basis).
    // FIXME: The CSS spec says this should instead be done by the user-agent stylesheet using the lang= attribute.
    char32_t baseCharacter;
    auto offsetInString = glyphBuffer.checkedStringOffsetAt(index, textRun.length());
    if (!offsetInString)
        return GlyphUnderlineType::SkipDescenders;
    
    if (textRun.is8Bit())
        baseCharacter = textRun.span8()[offsetInString.value()];
    else {
        auto characters = textRun.span16();
        U16_GET(characters, 0, static_cast<unsigned>(offsetInString.value()), characters.size(), baseCharacter);
    }
    // u_getIntPropertyValue with UCHAR_IDEOGRAPHIC doesn't return true for Japanese or Korean codepoints.
    // Instead, we can use the "Unicode allocation block" for the character.
    UBlockCode blockCode = ublock_getCode(baseCharacter);
    switch (blockCode) {
    case UBLOCK_CJK_RADICALS_SUPPLEMENT:
    case UBLOCK_CJK_SYMBOLS_AND_PUNCTUATION:
    case UBLOCK_ENCLOSED_CJK_LETTERS_AND_MONTHS:
    case UBLOCK_CJK_COMPATIBILITY:
    case UBLOCK_CJK_UNIFIED_IDEOGRAPHS_EXTENSION_A:
    case UBLOCK_CJK_UNIFIED_IDEOGRAPHS:
    case UBLOCK_CJK_COMPATIBILITY_IDEOGRAPHS:
    case UBLOCK_CJK_COMPATIBILITY_FORMS:
    case UBLOCK_CJK_UNIFIED_IDEOGRAPHS_EXTENSION_B:
    case UBLOCK_CJK_COMPATIBILITY_IDEOGRAPHS_SUPPLEMENT:
    case UBLOCK_CJK_STROKES:
    case UBLOCK_CJK_UNIFIED_IDEOGRAPHS_EXTENSION_C:
    case UBLOCK_CJK_UNIFIED_IDEOGRAPHS_EXTENSION_D:
    case UBLOCK_IDEOGRAPHIC_DESCRIPTION_CHARACTERS:
    case UBLOCK_LINEAR_B_IDEOGRAMS:
    case UBLOCK_ENCLOSED_IDEOGRAPHIC_SUPPLEMENT:
    case UBLOCK_HIRAGANA:
    case UBLOCK_KATAKANA:
    case UBLOCK_BOPOMOFO:
    case UBLOCK_BOPOMOFO_EXTENDED:
    case UBLOCK_HANGUL_JAMO:
    case UBLOCK_HANGUL_COMPATIBILITY_JAMO:
    case UBLOCK_HANGUL_SYLLABLES:
    case UBLOCK_HANGUL_JAMO_EXTENDED_A:
    case UBLOCK_HANGUL_JAMO_EXTENDED_B:
    case UBLOCK_ARABIC:
    case UBLOCK_ARABIC_SUPPLEMENT:
    case UBLOCK_ARABIC_EXTENDED_A:
    case UBLOCK_ARABIC_EXTENDED_B:
#if U_ICU_VERSION_MAJOR_NUM >= 72
    // Arabic Extended-C is Unicode 15.0, which ICU only knows about since 72; older ICU
    // returns UBLOCK_NO_BLOCK for those code points, so the case is dead there anyway.
    case UBLOCK_ARABIC_EXTENDED_C:
#endif
    case UBLOCK_ARABIC_PRESENTATION_FORMS_A:
    case UBLOCK_ARABIC_PRESENTATION_FORMS_B:
        return GlyphUnderlineType::DrawOverGlyph;
    default:
        return GlyphUnderlineType::SkipDescenders;
    }
}

// FIXME: This function may not work if the emphasis mark uses a complex script, but none of the
// standard emphasis marks do so.
std::optional<GlyphData> FontCascade::getEmphasisMarkGlyphData(const AtomString& mark) const
{
    if (mark.isEmpty())
        return std::nullopt;

    char32_t character;
    if (!mark.is8Bit()) {
        size_t i = 0;
        auto span = mark.span16();
        U16_NEXT(span, i, span.size(), character);
        ASSERT(U16_IS_SINGLE(character)); // The CSS parser replaces unpaired surrogates with the object replacement character.
    } else
        character = mark[0];

    std::optional<GlyphData> glyphData(glyphDataForCharacter(character, false, FontVariant::EmphasisMark));
    return glyphData.value().isValid() ? glyphData : std::nullopt;
}

int FontCascade::emphasisMarkAscent(const AtomString& mark) const
{
    std::optional<GlyphData> markGlyphData = getEmphasisMarkGlyphData(mark);
    if (!markGlyphData)
        return 0;

    RefPtr markFontData = markGlyphData.value().font.get();
    ASSERT(markFontData);
    if (!markFontData)
        return 0;

    return markFontData->fontMetrics().intAscent();
}

int FontCascade::emphasisMarkDescent(const AtomString& mark) const
{
    std::optional<GlyphData> markGlyphData = getEmphasisMarkGlyphData(mark);
    if (!markGlyphData)
        return 0;

    RefPtr markFontData = markGlyphData.value().font.get();
    ASSERT(markFontData);
    if (!markFontData)
        return 0;

    return markFontData->fontMetrics().intDescent();
}

const Font* FontCascade::fontForEmphasisMark(const AtomString& mark) const
{
    auto markGlyphData = getEmphasisMarkGlyphData(mark);
    if (!markGlyphData)
        return { };

    ASSERT(markGlyphData->font);
    return markGlyphData->font.get();
}

float FontCascade::floatEmphasisMarkHeight(const AtomString& mark) const
{
    if (RefPtr font = fontForEmphasisMark(mark))
        return font->fontMetrics().height();
    return { };
}

TextShapingResult FontCascade::layoutSimpleText(const TextRun& run, unsigned from, unsigned to, ForTextEmphasis forTextEmphasis) const
{
    TextShapingResult result;

    WidthIterator it(*this, run, false, forTextEmphasis == ForTextEmphasis::Yes);
    // FIXME: Using separate glyph buffers for the prefix and the suffix is incorrect when kerning or
    // ligatures are enabled.
    GlyphBuffer localGlyphBuffer;
    it.advance(from, localGlyphBuffer);
    float beforeWidth = it.runWidthSoFar();
    it.advance(to, result.glyphBuffer);

    if (result.glyphBuffer.isEmpty())
        return result;

    float afterWidth = it.runWidthSoFar();
    result.width = afterWidth - beforeWidth;

    float initialAdvance = 0;
    if (run.rtl()) {
        it.advance(run.length(), localGlyphBuffer);
        it.finalize(localGlyphBuffer);
        initialAdvance = it.runWidthSoFar() - afterWidth;
    } else {
        it.finalize(localGlyphBuffer);
        initialAdvance = beforeWidth;
    }
    result.glyphBuffer.expandInitialAdvance(initialAdvance);

    // The glyph buffer is currently in logical order,
    // but we need to return the results in visual order.
    if (run.rtl())
        result.glyphBuffer.reverse(0, result.glyphBuffer.size());

    return result;
}

TextShapingResult FontCascade::layoutComplexText(const TextRun& run, unsigned from, unsigned to, ForTextEmphasis forTextEmphasis) const
{
    TextShapingResult result;

    ComplexTextController controller(*this, run, false, forTextEmphasis == ForTextEmphasis::Yes);
    GlyphBuffer glyphBufferForStartingIndex;
    controller.advance(from, &glyphBufferForStartingIndex);
    float widthBeforeSegment = controller.runWidthSoFar();
    controller.advance(to, &result.glyphBuffer);

    if (result.glyphBuffer.isEmpty())
        return result;

    result.width = controller.runWidthSoFar() - widthBeforeSegment;

    if (run.rtl()) {
        // Exploit the fact that the sum of the paint advances is equal to
        // the sum of the layout advances.
        FloatSize initialAdvance = controller.totalAdvance();
        for (unsigned i = 0; i < glyphBufferForStartingIndex.size(); ++i)
            initialAdvance -= WebCore::size(glyphBufferForStartingIndex.advanceAt(i));
        for (unsigned i = 0; i < result.glyphBuffer.size(); ++i)
            initialAdvance -= WebCore::size(result.glyphBuffer.advanceAt(i));
        // FIXME: Shouldn't we subtract the other initial advance?
        result.glyphBuffer.reverse(0, result.glyphBuffer.size());
        result.glyphBuffer.setInitialAdvance(makeGlyphBufferAdvance(initialAdvance));
    } else {
        FloatSize initialAdvance = WebCore::size(glyphBufferForStartingIndex.initialAdvance());
        for (unsigned i = 0; i < glyphBufferForStartingIndex.size(); ++i)
            initialAdvance += WebCore::size(glyphBufferForStartingIndex.advanceAt(i));
        // FIXME: Shouldn't we add the other initial advance?
        result.glyphBuffer.setInitialAdvance(makeGlyphBufferAdvance(initialAdvance));
    }

    return result;
}

NODELETE inline bool shouldDrawIfLoading(const Font& font, FontCascade::CustomFontNotReadyAction customFontNotReadyAction)
{
    // Don't draw anything while we are using custom fonts that are in the process of loading,
    // except if the 'customFontNotReadyAction' argument is set to UseFallbackIfFontNotReady
    // (in which case "font" will be a fallback font).
    return !font.isInterstitial() || font.visibility() == Font::Visibility::Visible || customFontNotReadyAction == FontCascade::CustomFontNotReadyAction::UseFallbackIfFontNotReady;
}

// This function assumes the GlyphBuffer's initial advance has already been incorporated into the start point.
void FontCascade::drawGlyphBuffer(GraphicsContext& context, const GlyphBuffer& glyphBuffer, FloatPoint& point, CustomFontNotReadyAction customFontNotReadyAction) const
{
    ASSERT(glyphBuffer.isFlattened());
    Ref fontData = glyphBuffer.fontAt(0);
    FloatPoint startPoint = point;
    float nextX = startPoint.x() + WebCore::width(glyphBuffer.advanceAt(0));
    float nextY = startPoint.y() + height(glyphBuffer.advanceAt(0));
    unsigned lastFrom = 0;
    unsigned nextGlyph = 1;
    while (nextGlyph < glyphBuffer.size()) {
        Ref nextFontData = glyphBuffer.fontAt(nextGlyph);

        if (nextFontData != fontData) {
            if (shouldDrawIfLoading(fontData.get(), customFontNotReadyAction)) {
                size_t glyphCount = nextGlyph - lastFrom;
                context.drawGlyphs(fontData.get(), glyphBuffer.glyphs(lastFrom, glyphCount), glyphBuffer.advances(lastFrom, glyphCount), startPoint, m_fontDescription.usedFontSmoothing());
            }
            lastFrom = nextGlyph;
            fontData = WTF::move(nextFontData);
            startPoint.setX(nextX);
            startPoint.setY(nextY);
        }
        nextX += WebCore::width(glyphBuffer.advanceAt(nextGlyph));
        nextY += height(glyphBuffer.advanceAt(nextGlyph));
        nextGlyph++;
    }

    if (shouldDrawIfLoading(fontData.get(), customFontNotReadyAction)) {
        size_t glyphCount = nextGlyph - lastFrom;
        context.drawGlyphs(fontData.get(), glyphBuffer.glyphs(lastFrom, glyphCount), glyphBuffer.advances(lastFrom, glyphCount), startPoint, m_fontDescription.usedFontSmoothing());
    }
    point.setX(nextX);
}

inline static float offsetToMiddleOfGlyph(const Font& fontData, Glyph glyph)
{
    if (fontData.platformData().orientation() == FontOrientation::Horizontal) {
        FloatRect bounds = fontData.boundsForGlyph(glyph);
        return bounds.x() + bounds.width() / 2;
    }
    // FIXME: Use glyph bounds once they make sense for vertical fonts.
    return fontData.widthForGlyph(glyph) / 2;
}

inline static float offsetToMiddleOfGlyphAtIndex(const GlyphBuffer& glyphBuffer, unsigned i)
{
    return offsetToMiddleOfGlyph(protect(glyphBuffer.fontAt(i)), glyphBuffer.glyphAt(i));
}

void FontCascade::drawEmphasisMarks(GraphicsContext& context, const GlyphBuffer& glyphBuffer, const AtomString& mark, const FloatPoint& point) const
{
    ASSERT(glyphBuffer.isFlattened());
    std::optional<GlyphData> markGlyphData = getEmphasisMarkGlyphData(mark);
    if (!markGlyphData)
        return;

    RefPtr markFontData = markGlyphData.value().font.get();
    ASSERT(markFontData);
    if (!markFontData)
        return;

    Glyph markGlyph = markGlyphData.value().glyph;
    Glyph spaceGlyph = markFontData->spaceGlyph();

    // FIXME: This needs to take the initial advance into account.
    // The problem might actually be harder for complex text, though.
    // Putting a mark over every glyph probably isn't great in complex scripts.
    float middleOfLastGlyph = offsetToMiddleOfGlyphAtIndex(glyphBuffer, 0);
    FloatPoint startPoint(point.x() + middleOfLastGlyph - offsetToMiddleOfGlyph(*markFontData, markGlyph), point.y());

    GlyphBuffer markBuffer;
    auto glyphForMarker = [&](unsigned index) {
        auto glyph = glyphBuffer.glyphAt(index);
        return (glyph && glyph != deletedGlyph) ? markGlyph : spaceGlyph;
    };

    for (unsigned i = 0; i + 1 < glyphBuffer.size(); ++i) {
        float middleOfNextGlyph = offsetToMiddleOfGlyphAtIndex(glyphBuffer, i + 1);
        float advance = WebCore::width(glyphBuffer.advanceAt(i)) - middleOfLastGlyph + middleOfNextGlyph;
        markBuffer.add(glyphForMarker(i), *markFontData, advance);
        middleOfLastGlyph = middleOfNextGlyph;
    }
    markBuffer.add(glyphForMarker(glyphBuffer.size() - 1), *markFontData, 0);

    drawGlyphBuffer(context, markBuffer, startPoint, CustomFontNotReadyAction::DoNotPaintIfFontNotReady);
}

void FontCascade::adjustSelectionRectForSimpleText(const TextRun& run, LayoutRect& selectionRect, unsigned from, unsigned to) const
{
    GlyphBuffer glyphBuffer;
    WidthIterator it(*this, run);
    it.advance(from, glyphBuffer);
    float beforeWidth = it.runWidthSoFar();
    it.advance(to, glyphBuffer);
    float afterWidth = it.runWidthSoFar();

    if (run.rtl()) {
        it.advance(run.length(), glyphBuffer);
        it.finalize(glyphBuffer);
        float totalWidth = it.runWidthSoFar();
        selectionRect.move(totalWidth - afterWidth, 0);
    } else {
        it.finalize(glyphBuffer);
        selectionRect.move(beforeWidth, 0);
    }
    selectionRect.setWidth(LayoutUnit::fromFloatCeil(afterWidth - beforeWidth));
}

void FontCascade::adjustSelectionRectForComplexText(const TextRun& run, LayoutRect& selectionRect, unsigned from, unsigned to) const
{
    ComplexTextController controller(*this, run);
    controller.advance(from);
    float beforeWidth = controller.runWidthSoFar();
    controller.advance(to);
    float afterWidth = controller.runWidthSoFar();

    if (run.rtl())
        selectionRect.move(controller.totalAdvance().width() - afterWidth, 0);
    else
        selectionRect.move(beforeWidth, 0);
    selectionRect.setWidth(LayoutUnit::fromFloatCeil(afterWidth - beforeWidth));
}

void FontCascade::adjustSelectionRectForSimpleTextWithFixedPitch(const TextRun& run, LayoutRect& selectionRect, unsigned from, unsigned to) const
{
    bool whitespaceIsCollapsed = !run.allowTabs();
    float beforeWidth = widthForSimpleTextWithFixedPitch(run.text().left(from), whitespaceIsCollapsed);
    float afterWidth = widthForSimpleTextWithFixedPitch(run.text().left(to), whitespaceIsCollapsed);
    if (run.rtl()) {
        float totalWidth = widthForSimpleTextWithFixedPitch(run.text(), whitespaceIsCollapsed);
        selectionRect.move(totalWidth - afterWidth, 0);
    } else
        selectionRect.move(beforeWidth, 0);
    selectionRect.setWidth(LayoutUnit::fromFloatCeil(afterWidth - beforeWidth));
}

int FontCascade::offsetForPositionForSimpleText(const TextRun& run, float x, bool includePartialGlyphs) const
{
    float delta = x;

    WidthIterator it(*this, run);
    GlyphBuffer localGlyphBuffer;
    unsigned offset;
    if (run.rtl()) {
        delta -= width(CodePath::Simple, run);
        while (1) {
            offset = it.currentCharacterIndex();
            float w;
            if (!it.advanceOneCharacter(w, localGlyphBuffer))
                break;
            delta += w;
            if (includePartialGlyphs) {
                if (delta - w / 2 >= 0)
                    break;
            } else {
                if (delta >= 0)
                    break;
            }
        }
    } else {
        while (1) {
            offset = it.currentCharacterIndex();
            float w;
            if (!it.advanceOneCharacter(w, localGlyphBuffer))
                break;
            delta -= w;
            if (includePartialGlyphs) {
                if (delta + w / 2 <= 0)
                    break;
            } else {
                if (delta <= 0)
                    break;
            }
        }
    }

    it.finalize(localGlyphBuffer);
    return offset;
}

int FontCascade::offsetForPositionForComplexText(const TextRun& run, float x, bool includePartialGlyphs) const
{
    ComplexTextController controller(*this, run);
    return controller.offsetForPosition(x, includePartialGlyphs);
}

ResolvedEmojiPolicy FontCascade::resolveEmojiPolicy(FontVariantEmoji fontVariantEmoji, char32_t character)
{
    switch (fontVariantEmoji) {
    case FontVariantEmoji::Normal:
        // https://www.unicode.org/reports/tr51/#Presentation_Style
        // There had been no clear line for implementers between three categories of Unicode characters:
        // 1. emoji-default: those expected to have an emoji presentation by default, but can also have a text presentation
        // 2. text-default: those expected to have a text presentation by default, but could also have an emoji presentation
        // 3. text-only: those that should only have a text presentation
        // These categories can be distinguished using properties listed in Annex A: Emoji Properties and Data Files.
        // The first category are characters with Emoji=Yes and Emoji_Presentation=Yes.
        // The second category are characters with Emoji=Yes and Emoji_Presentation=No.
        // The third category are characters with Emoji=No.
        if (isEmojiWithPresentationByDefault(character))
            return ResolvedEmojiPolicy::RequireEmoji;
#if ENABLE(EMOJI_POLICY_CHECKS_EMOJI_PROPERTIES)
        if (isEmojiModifierBase(character) || isEmojiFitzpatrickModifier(character))
            return ResolvedEmojiPolicy::RequireEmoji;
#endif
        return ResolvedEmojiPolicy::NoPreference;
    case FontVariantEmoji::Unicode:
        if (isEmojiWithPresentationByDefault(character))
            return ResolvedEmojiPolicy::RequireEmoji;
#if ENABLE(EMOJI_POLICY_CHECKS_EMOJI_PROPERTIES)
        if (u_hasBinaryProperty(character, UCHAR_EMOJI))
            return ResolvedEmojiPolicy::RequireText;
#endif
        return ResolvedEmojiPolicy::NoPreference;
    case FontVariantEmoji::Text:
        return ResolvedEmojiPolicy::RequireText;
    case FontVariantEmoji::Emoji:
#if ENABLE(EMOJI_POLICY_CHECKS_EMOJI_PROPERTIES)
        if (!u_hasBinaryProperty(character, UCHAR_EMOJI))
            return ResolvedEmojiPolicy::NoPreference;
#endif
        return ResolvedEmojiPolicy::RequireEmoji;
    }

    ASSERT_NOT_REACHED();
    return ResolvedEmojiPolicy::NoPreference;
}

#if ENABLE(VERTICAL_ORIENTATION_FONT_MATCHING)
static RefPtr<const Font> fontForOrientation(const Font& font, char32_t character, Glyph glyph, NonCJKGlyphOrientation nonCJKGlyphOrientation)
{
    if (font.platformData().orientation() != FontOrientation::Vertical)
        return &font;
    if (isCJKIdeographOrSymbol(character)) {
        if (!font.hasVerticalGlyphs())
            return &font.brokenIdeographFont();
    } else if (nonCJKGlyphOrientation == NonCJKGlyphOrientation::Mixed) {
        Ref verticalRightFont = font.verticalRightOrientationFont();
        Glyph verticalRightGlyph = verticalRightFont->glyphForCharacter(character);
        if (verticalRightGlyph == glyph)
            return verticalRightFont.ptr();
    } else {
        Ref uprightFont = font.uprightOrientationFont();
        Glyph uprightGlyph = uprightFont->glyphForCharacter(character);
        if (uprightGlyph != glyph)
            return uprightFont.ptr();
    }
    return &font;
}
#endif

RefPtr<const Font> FontCascade::fontForCombiningCharacterSequence(StringView stringView, std::optional<char32_t>& matchedPrecomposedCharacter) const
{
    matchedPrecomposedCharacter = std::nullopt;
    Ref fonts = *this->fonts();
    auto codePoints = stringView.codePoints();
    auto codePointsIterator = codePoints.begin();

    ASSERT(!stringView.isEmpty());
    char32_t baseCharacter = *codePointsIterator;
    ++codePointsIterator;
    bool isOnlySingleCodePoint = codePointsIterator == codePoints.end();

    auto [emojiPolicy, shouldForceEmojiFont] = [&] -> std::pair<ResolvedEmojiPolicy, bool> {
#if ENABLE(EMOJI_POLICY_FONT_MATCHING)
        if (!isOnlySingleCodePoint) {
            if (*codePointsIterator == emojiVariationSelector)
                return { ResolvedEmojiPolicy::RequireEmoji, true };

            if (*codePointsIterator == textVariationSelector)
                return { ResolvedEmojiPolicy::RequireText, false };
        }

        auto emojiPolicy = resolveEmojiPolicy(m_fontDescription.variantEmoji(), baseCharacter);
        return { emojiPolicy, emojiPolicy == ResolvedEmojiPolicy::RequireEmoji && m_fontDescription.variantEmoji() == FontVariantEmoji::Emoji };
#else
        return { resolveEmojiPolicy(m_fontDescription.variantEmoji(), baseCharacter), false };
#endif
    }();

    char32_t baseCharacterForBaseFont = baseCharacter;
    if (shouldForceEmojiFont) {
        // System fallback doesn't support character sequences, so here we override
        // the base character with the cat emoji to try to force an emoji font.
        baseCharacterForBaseFont = emojiCat;
    }

    GlyphData baseCharacterGlyphData = glyphDataForCharacter(baseCharacterForBaseFont, false, FontVariant::Normal, emojiPolicy);
    if (!baseCharacterGlyphData.glyph)
        return nullptr;

    auto fontMatchesEmojiPolicy = [&](const Font* font) {
#if ENABLE(EMOJI_POLICY_FONT_MATCHING)
        if (!font)
            return false;

        switch (emojiPolicy) {
        case ResolvedEmojiPolicy::RequireEmoji:
            return font->platformData().isColorBitmapFont();
        case ResolvedEmojiPolicy::RequireText:
            return !font->platformData().isColorBitmapFont();
        case ResolvedEmojiPolicy::NoPreference:
            break;
        }
#else
        UNUSED_PARAM(font);
#endif
        return true;
    };

    if (isOnlySingleCodePoint && !shouldForceEmojiFont && fontMatchesEmojiPolicy(baseCharacterGlyphData.font.get()))
        return baseCharacterGlyphData.font.get();

    // Computed once, and only when a font fails the first rule, because most clusters never need it.
    std::optional<std::optional<char32_t>> cachedPrecomposedCharacter;
    auto clusterPrecomposedCharacter = [&] {
        if (!cachedPrecomposedCharacter)
            cachedPrecomposedCharacter = stringView.precomposedCharacter();
        return *cachedPrecomposedCharacter;
    };

    // https://drafts.csswg.org/css-fonts-4/#cluster-matching: "If a sequence of multiple codepoints is canonically equivalent to a single character and the font supports that character, select this font for the sequence".
    auto fontForPrecomposedCharacter = [&](const FontRanges& fontRanges, char32_t character) -> RefPtr<const Font> {
        RefPtr font = fontRanges.fontForCharacter(character);
        if (!font || !fontMatchesEmojiPolicy(font.get()))
            return nullptr;
#if ENABLE(VERTICAL_ORIENTATION_FONT_MATCHING)
        if (font->platformData().orientation() == FontOrientation::Vertical)
            font = fontForOrientation(*font, character, glyphDataForCharacter(character, false, FontVariant::Normal).glyph, m_fontDescription.nonCJKGlyphOrientation());
#endif
        if (!font->supportsCodePoint(character))
            return nullptr;
        return font;
    };

    bool triedBaseCharacterFont = false;
    for (unsigned fallbackIndex = 0; ; ++fallbackIndex) {
        auto& fontRanges = fallbackRangesAt(fonts, fallbackIndex);
        if (fontRanges.isNull())
            break;
        if (fontRanges.isGenericFontFamily() && isPrivateUseAreaCharacter(baseCharacter))
            continue;
        RefPtr font = fontRanges.fontForCharacter(baseCharacter);
        if (!font)
            continue;
        if (baseCharacter >= 0x0600 && baseCharacter <= 0x06ff && font->shouldNotBeUsedForArabic())
            continue;
        if (!fontMatchesEmojiPolicy(font.get()))
            continue;
#if ENABLE(VERTICAL_ORIENTATION_FONT_MATCHING)
        font = fontForOrientation(*font, baseCharacter, baseCharacterGlyphData.glyph, m_fontDescription.nonCJKGlyphOrientation());
#endif

        if (font == baseCharacterGlyphData.font.get())
            triedBaseCharacterFont = true;

        if (font->canRenderCombiningCharacterSequence(stringView))
            return font;

        if (auto character = clusterPrecomposedCharacter()) {
            if (RefPtr precomposedCharacterFont = fontForPrecomposedCharacter(fontRanges, *character)) {
                matchedPrecomposedCharacter = character;
                return precomposedCharacterFont;
            }
        }
    }

    if (RefPtr font = baseCharacterGlyphData.font; font && !triedBaseCharacterFont) {
        if (font->canRenderCombiningCharacterSequence(stringView))
            return font;
        if (auto character = clusterPrecomposedCharacter(); character && font->supportsCodePoint(*character)) {
            matchedPrecomposedCharacter = character;
            return font;
        }
    }

#if ENABLE(SYSTEM_FONT_FALLBACK_DURING_SHAPING)
    return Font::createSystemFallbackFontPlaceholder();
#else
    bool clusterContainsOtherNonDefaultIgnorableCodePoints = [&] {
        if (isOnlySingleCodePoint)
            return false;

        do {
            if (!isDefaultIgnorableCodePoint(*codePointsIterator))
                return true;
            ++codePointsIterator;
        } while (codePointsIterator != codePoints.end());

        return false;
    }();

    // Try a system fallback for the whole cluster if needed.
    if (clusterContainsOtherNonDefaultIgnorableCodePoints) {
        auto preferColoredFont = emojiPolicy == ResolvedEmojiPolicy::RequireEmoji ? FontCache::PreferColoredFont::Yes : FontCache::PreferColoredFont::No;
        if (RefPtr systemFallback = FontCache::forCurrentThread().systemFallbackForCharacterCluster(m_fontDescription, fallbackRangesAt(fonts, 0).fontForFirstRange(), IsForPlatformFont::No, preferColoredFont, stringView)) {
            if (systemFallback->canRenderCombiningCharacterSequence(stringView))
                return systemFallback;
        }
    }

    return baseCharacterGlyphData.font.get();
#endif
}

struct GlyphIterationState {
    FloatPoint startingPoint;
    FloatPoint currentPoint;
    float y1;
    float y2;
    float minX;
    float maxX;
};

NODELETE static std::optional<float> findIntersectionPoint(float y, FloatPoint p1, FloatPoint p2)
{
    if ((p1.y() < y && p2.y() > y) || (p1.y() > y && p2.y() < y))
        return p1.x() + (y - p1.y()) * (p2.x() - p1.x()) / (p2.y() - p1.y());
    return std::nullopt;
}

NODELETE static void updateX(GlyphIterationState& state, float x)
{
    state.minX = std::min(state.minX, x);
    state.maxX = std::max(state.maxX, x);
}

// This function is called by CGPathApply and is therefore invoked for each
// contour in a glyph. This function models each contours as a straight line
// and calculates the intersections between each pseudo-contour and
// two horizontal lines (the upper and lower bounds of an underline) found in
// GlyphIterationState::y1 and GlyphIterationState::y2. It keeps track of the
// leftmost and rightmost intersection in GlyphIterationState::minX and
// GlyphIterationState::maxX.
NODELETE static void findPathIntersections(GlyphIterationState& state, const PathElement& element)
{
    bool doIntersection = false;
    FloatPoint point = FloatPoint();
    switch (element.type) {
    case PathElement::Type::MoveToPoint:
        state.startingPoint = element.points[0];
        state.currentPoint = element.points[0];
        break;
    case PathElement::Type::AddLineToPoint:
        doIntersection = true;
        point = element.points[0];
        break;
    case PathElement::Type::AddQuadCurveToPoint:
        doIntersection = true;
        point = element.points[1];
        break;
    case PathElement::Type::AddCurveToPoint:
        doIntersection = true;
        point = element.points[2];
        break;
    case PathElement::Type::CloseSubpath:
        doIntersection = true;
        point = state.startingPoint;
        break;
    }
    if (!doIntersection)
        return;
    if (auto intersectionPoint = findIntersectionPoint(state.y1, state.currentPoint, point))
        updateX(state, *intersectionPoint);
    if (auto intersectionPoint = findIntersectionPoint(state.y2, state.currentPoint, point))
        updateX(state, *intersectionPoint);
    if ((state.currentPoint.y() >= state.y1 && state.currentPoint.y() <= state.y2)
        || (state.currentPoint.y() <= state.y1 && state.currentPoint.y() >= state.y2))
        updateX(state, state.currentPoint.x());
    state.currentPoint = point;
}

class GlyphToPathTranslator {
public:
    GlyphToPathTranslator(const TextRun& textRun, const GlyphBuffer& glyphBuffer, const FloatPoint& textOrigin)
        : m_textRun(textRun)
        , m_glyphBuffer(glyphBuffer)
        , m_fontData(glyphBuffer.fontAt(m_index))
        , m_translation(AffineTransform::makeTranslation(toFloatSize(textOrigin)))
    {
    }

    NODELETE bool containsMorePaths() { return m_index != m_glyphBuffer.size(); }
    Path path();
    std::pair<float, float> extents();
    GlyphUnderlineType underlineType();
    void advance();

private:
    unsigned m_index { 0 };
    const TextRun m_textRun;
    const GlyphBuffer& m_glyphBuffer;
    Ref<const Font> m_fontData;
    AffineTransform m_translation;
};

Path GlyphToPathTranslator::path()
{
    // Upright glyphs in vertical text need per-glyph translations from CoreText that we don't have here.
    if (m_fontData->platformData().orientation() == FontOrientation::Vertical)
        return { };
    Path path = Ref { m_fontData }->pathForGlyph(m_glyphBuffer.glyphAt(m_index));
    path.transform(m_translation);
    return path;
}

std::pair<float, float> GlyphToPathTranslator::extents()
{
    auto beginning = m_translation.mapPoint(FloatPoint(0, 0));
    auto advance = m_glyphBuffer.advanceAt(m_index);
    auto end = m_translation.mapSize(size(advance));
    return std::make_pair(beginning.x(), beginning.x() + end.width());
}

auto GlyphToPathTranslator::underlineType() -> GlyphUnderlineType
{
    return computeUnderlineType(m_textRun, m_glyphBuffer, m_index);
}

void GlyphToPathTranslator::advance()
{
    GlyphBufferAdvance advance = m_glyphBuffer.advanceAt(m_index);
    m_translation.translate(size(advance));
    ++m_index;
    if (m_index < m_glyphBuffer.size())
        m_fontData = m_glyphBuffer.fontAt(m_index);
}

Vector<FloatSegment> FontCascade::lineSegmentsForIntersectionsWithRect(const TextRun& run, const FloatPoint& textOrigin, const FloatRect& lineExtents) const
{
    Vector<FloatSegment> result;
    if (isLoadingCustomFonts())
        return result;

    auto glyphBuffer = layoutText(codePath(run), run, 0, run.length()).glyphBuffer;
    if (!glyphBuffer.size())
        return result;

    FloatPoint origin = textOrigin + WebCore::size(glyphBuffer.initialAdvance());
    GlyphToPathTranslator translator(run, glyphBuffer, origin);
    for (; translator.containsMorePaths(); translator.advance()) {
        GlyphIterationState info = { FloatPoint(0, 0), FloatPoint(0, 0), lineExtents.y(), lineExtents.y() + lineExtents.height(), lineExtents.x() + lineExtents.width(), lineExtents.x() };
        switch (translator.underlineType()) {
        case GlyphUnderlineType::SkipDescenders: {
            Path path = translator.path();
            path.applyElements([&](const PathElement& element) {
                findPathIntersections(info, element);
            });
            if (info.minX < info.maxX)
                result.append({ info.minX - lineExtents.x(), info.maxX - lineExtents.x() });
            break;
        }
        case GlyphUnderlineType::SkipGlyph: {
            std::pair<float, float> extents = translator.extents();
            result.append({ extents.first - lineExtents.x(), extents.second - lineExtents.x() });
            break;
        }
        case GlyphUnderlineType::DrawOverGlyph:
            // Nothing to do
            break;
        }
    }
    return result;
}

bool shouldSynthesizeSmallCaps(bool dontSynthesizeSmallCaps, const Font* nextFont, char32_t baseCharacter, std::optional<char32_t> capitalizedBase, FontVariantCaps fontVariantCaps, bool engageAllSmallCapsProcessing)
{
    if (fontVariantCaps == FontVariantCaps::Normal)
        return false;

    if (dontSynthesizeSmallCaps)
        return false;
    if (!nextFont || nextFont->isSystemFontFallbackPlaceholder())
        return false;
    if (fontVariantCaps == FontVariantCaps::Small && nextFont->isSmallCapsFace())
        return false;
    if (engageAllSmallCapsProcessing && isUnicodeCompatibleASCIIWhitespace(baseCharacter))
        return false;
    if (!engageAllSmallCapsProcessing && !capitalizedBase)
        return false;
    return !nextFont->variantCapsSupportedForSynthesis(fontVariantCaps);
}

// FIXME: Capitalization is language-dependent and context-dependent and should operate on grapheme clusters instead of codepoints.
std::optional<char32_t> capitalized(char32_t baseCharacter)
{
    if (U_GET_GC_MASK(baseCharacter) & U_GC_M_MASK)
        return std::nullopt;

    char32_t uppercaseCharacter = u_toupper(baseCharacter);
    ASSERT(uppercaseCharacter == baseCharacter || (U_IS_BMP(baseCharacter) == U_IS_BMP(uppercaseCharacter)));
    if (uppercaseCharacter != baseCharacter)
        return uppercaseCharacter;
    return std::nullopt;
}

TextStream& operator<<(TextStream& ts, const FontCascade& fontCascade)
{
    ts << fontCascade.fontDescription();

    if (fontCascade.fontSelector())
        ts << ", font selector "_s << fontCascade.fontSelector();

    if (fontCascade.fonts())
        ts << ", generation "_s << fontCascade.fonts()->generation();

    return ts;
}

} // namespace WebCore
