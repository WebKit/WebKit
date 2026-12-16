/*
 * Copyright (C) 2025 Samuel Weinig <sam@webkit.org>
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "StyleComputedStyleBase.h"
#include "StyleComputedStyleBase+SettersInlines.h"

#include "AutosizeStatus.h"
#include "CSSPrimitiveNumericUnits.h"
#include "CSSPropertyNames.h"
#include "FontCascadeInlines.h"
#include "FontSelector.h"
#include "LayoutUnit.h"
#include "Logging.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleComputedStyle+DifferenceLogging.h"
#include "StyleCustomProperty.h"
#include "StyleKeyword+Logging.h"
#include "StyleLengthResolution.h"
#include "StylePrimitiveNumericTypes+Evaluation.h"
#include "StyleTextDecorationLine.h"
#include "StyleTextTransform.h"
#include "StyleZoom.h"
#include <algorithm>
#include <wtf/MathExtras.h>
#include <wtf/StdLibExtras.h>
#include <wtf/text/TextStream.h>

#define SET_VAR(group, variable, value) do { \
        if (!compareEqual(group->variable, value)) \
            group.access().variable = value; \
    } while (0)

#define SET_NESTED_VAR(group, parentVariable, variable, value) do { \
        if (!compareEqual(group->parentVariable->variable, value)) \
            group.access().parentVariable.access().variable = value; \
    } while (0)

namespace WebCore::Style {

static_assert(ComputedStyleBase::PublicPseudoIDBits == allPublicPseudoElementTypes.size());
static_assert(!(static_cast<unsigned>(maxTextTransformValue) >> ComputedStyleBase::TextTransformBits));

// Value zero is used to indicate no pseudo-element.
static_assert(!((std::to_underlying(PseudoElementType::HighestEnumValue) + 1) >> ComputedStyleBase::PseudoElementTypeBits));

DEFINE_ALLOCATOR_WITH_HEAP_IDENTIFIER(ComputedStyleBase);

ComputedStyleBase::~ComputedStyleBase()
{
#if ASSERT_ENABLED || ENABLE(SECURITY_ASSERTIONS)
    ASSERT_WITH_SECURITY_IMPLICATION(!m_deletionHasBegun);
    m_deletionHasBegun = true;
#endif
}

bool ComputedStyleBase::effectiveInertOutOfLine() const
{
    return effectiveInert();
}

// MARK: - Text Autosizing

AutosizeStatus ComputedStyleBase::autosizeStatus() const
{
    return OptionSet<AutosizeStatus::Fields>::fromRaw(m_inheritedFlags.autosizeStatus);
}

void ComputedStyleBase::setAutosizeStatus(AutosizeStatus autosizeStatus)
{
    m_inheritedFlags.autosizeStatus = autosizeStatus.fields().toRaw();
}

// MARK: - Pseudo element/style

std::optional<PseudoElementIdentifier> ComputedStyleBase::pseudoElementIdentifier() const
{
    if (!pseudoElementType())
        return { };
    return PseudoElementIdentifier { *pseudoElementType(), pseudoElementNameArgument() };
}

Style::ComputedStyle* ComputedStyleBase::pseudoElementStyle(const PseudoElementIdentifier& pseudoElementIdentifier) const
{
    return m_pseudoElementStyles.get(pseudoElementIdentifier);
}

Style::ComputedStyle* ComputedStyleBase::addPseudoElementStyle(std::unique_ptr<Style::ComputedStyle> pseudo)
{
    if (!pseudo)
        return nullptr;

    ASSERT(pseudo->pseudoElementType());

    return m_pseudoElementStyles.add(*pseudo->pseudoElementIdentifier(), WTF::move(pseudo)).iterator->value.get();
}

// MARK: - Custom properties

const CustomProperty* ComputedStyleBase::customPropertyValue(const AtomString& name) const
{
    for (RefPtr map : { &nonInheritedCustomProperties(), &inheritedCustomProperties() }) {
        if (auto* value = map->get(name))
            return value;
    }
    return nullptr;
}

void ComputedStyleBase::setCustomPropertyValue(Ref<const CustomProperty>&& value, bool isInherited)
{
    auto& name = value->name();
    if (isInherited) {
        if (RefPtr existingValue = m_inheritedRareData->customProperties->get(name); !existingValue || *existingValue != value.get())
            protect(m_inheritedRareData.access().customProperties.access())->set(name, WTF::move(value));
    } else {
        if (RefPtr existingValue = m_nonInheritedData->rareData->customProperties->get(name); !existingValue || *existingValue != value.get())
            protect(m_nonInheritedData.access().rareData.access().customProperties.access())->set(name, WTF::move(value));
    }
}

bool ComputedStyleBase::customPropertyValueEqual(const ComputedStyleBase& other, const AtomString& name) const
{
    if (&nonInheritedCustomProperties() == &other.nonInheritedCustomProperties() && &inheritedCustomProperties() == &other.inheritedCustomProperties())
        return true;

    RefPtr value = customPropertyValue(name);
    RefPtr otherValue = other.customPropertyValue(name);
    if (value == otherValue)
        return true;
    if (!value || !otherValue)
        return false;
    return *value == *otherValue;
}

bool ComputedStyleBase::customPropertiesEqual(const ComputedStyleBase& other) const
{
    return m_nonInheritedData->rareData->customProperties == other.m_nonInheritedData->rareData->customProperties
        && m_inheritedRareData->customProperties == other.m_inheritedRareData->customProperties;
}

void ComputedStyleBase::deduplicateCustomProperties(const ComputedStyleBase& other)
{
    auto deduplicate = [&] <typename T> (const DataRef<T>& data, const DataRef<T>& otherData) {
        auto& properties = const_cast<DataRef<CustomPropertyData>&>(data->customProperties);
        auto& otherProperties = otherData->customProperties;
        if (properties.ptr() == otherProperties.ptr() || *properties != *otherProperties)
            return;
        properties = otherProperties;
    };

    deduplicate(m_inheritedRareData, other.m_inheritedRareData);
    deduplicate(m_nonInheritedData->rareData, other.m_nonInheritedData->rareData);
}

// MARK: - Custom paint

void ComputedStyleBase::addCustomPaintWatchProperty(const AtomString& name)
{
    Ref data = m_nonInheritedData.access().rareData.access();
    data->customPaintWatchedProperties.add(name);
}

// MARK: - FontCascade support.

const FontCascade& ComputedStyleBase::fontCascadeOutOfLine() const
{
    return fontCascade();
}

FontCascade& ComputedStyleBase::mutableFontCascadeWithoutUpdate()
{
    return m_inheritedData.access().fontData.access().fontCascade;
}

void ComputedStyleBase::setFontCascade(FontCascade&& fontCascade)
{
    if (fontCascade == this->fontCascade())
        return;

    m_inheritedData.access().fontData.access().fontCascade = fontCascade;
}

// MARK: - FontCascadeDescription support.

const FontCascadeDescription& ComputedStyleBase::fontDescription() const
{
    return m_inheritedData->fontData->fontCascade.fontDescription();
}

FontCascadeDescription& ComputedStyleBase::mutableFontDescriptionWithoutUpdate()
{
    return m_inheritedData.access().fontData.access().fontCascade.mutableFontDescription();
}

void ComputedStyleBase::setFontDescription(FontCascadeDescription&& description)
{
    if (fontDescription() == description)
        return;

    auto& existingFontCascade = this->fontCascade();
    RefPtr fontSelector = existingFontCascade.fontSelector();

    auto newCascade = FontCascade { WTF::move(description), existingFontCascade };
    newCascade.update(WTF::move(fontSelector));
    setFontCascade(WTF::move(newCascade));
    synchronizeTextAutospaceWithFontCascade();
}

bool ComputedStyleBase::setFontDescriptionWithoutUpdate(FontCascadeDescription&& description)
{
    if (fontDescription() == description)
        return false;

    auto& cascade = m_inheritedData.access().fontData.access().fontCascade;
    cascade = FontCascade { WTF::move(description), cascade };
    return true;
}

const Font& ComputedStyleBase::primaryFont() const
{
    if (m_inheritedData->fontData->fontCascade.cachedPrimaryFont()) [[likely]]
        return *m_inheritedData->fontData->fontCascade.cachedPrimaryFont();
    return m_inheritedData->fontData->fontCascade.primaryFont();
}

const FontMetrics& ComputedStyleBase::metricsOfPrimaryFont() const
{
    if (m_inheritedData->fontData->fontCascade.cachedPrimaryFont()) [[likely]]
        return m_inheritedData->fontData->fontCascade.cachedPrimaryFont()->fontMetrics();
    return m_inheritedData->fontData->fontCascade.metricsOfPrimaryFont();
}

std::pair<FontOrientation, NonCJKGlyphOrientation> ComputedStyleBase::fontAndGlyphOrientation() const
{
    if (!writingMode().isVerticalTypographic())
        return { FontOrientation::Horizontal, NonCJKGlyphOrientation::Mixed };

    switch (writingMode().computedTextOrientation()) {
    case TextOrientation::Mixed:
        return { FontOrientation::Vertical, NonCJKGlyphOrientation::Mixed };
    case TextOrientation::Upright:
        return { FontOrientation::Vertical, NonCJKGlyphOrientation::Upright };
    case TextOrientation::Sideways:
        return { FontOrientation::Horizontal, NonCJKGlyphOrientation::Mixed };
    default:
        ASSERT_NOT_REACHED();
        return { FontOrientation::Horizontal, NonCJKGlyphOrientation::Mixed };
    }
}

float ComputedStyleBase::usedFontSize() const
{
    return fontDescription().usedSize();
}

const LineHeight& ComputedStyleBase::textAutosizingAdjustedLineHeight() const
{
    return m_inheritedData->textAutosizingAdjustedLineHeight;
}

void ComputedStyleBase::setTextAutosizingAdjustedLineHeight(LineHeight&& lineHeight)
{
    SET_VAR(m_inheritedData, textAutosizingAdjustedLineHeight, WTF::move(lineHeight));
}

void ComputedStyleBase::setLineHeightFromAnimation(LineHeight&& lineHeight)
{
    bool lineHeightChanged = m_inheritedData->lineHeight != lineHeight;
    bool textAutosizingAdjustedLineHeightChanged = m_inheritedData->textAutosizingAdjustedLineHeight != lineHeight;
    if (lineHeightChanged)
        m_inheritedData.access().lineHeight = lineHeight;
    if (textAutosizingAdjustedLineHeightChanged)
        m_inheritedData.access().textAutosizingAdjustedLineHeight = WTF::move(lineHeight);
}

void ComputedStyleBase::setLetterSpacingFromAnimation(LetterSpacing&& value)
{
    if (value != m_inheritedData->fontData->letterSpacing) {
        m_inheritedData.access().fontData.access().letterSpacing = value;

        synchronizeLetterSpacingWithFontCascade();
    }
}

void ComputedStyleBase::setWordSpacingFromAnimation(WordSpacing&& value)
{
    if (value != m_inheritedData->fontData->wordSpacing) {
        m_inheritedData.access().fontData.access().wordSpacing = value;

        synchronizeWordSpacingWithFontCascade();
    }
}

void ComputedStyleBase::setTextAutospaceSizeFromAnimation(TextAutospaceSize value)
{
    if (value != m_inheritedData->fontData->textAutospaceSize) {
        m_inheritedData.access().fontData.access().textAutospaceSize = value;

        synchronizeTextAutospaceWithFontCascade();
    }
}

void ComputedStyleBase::setZoomFromAnimation(Zoom value)
{
    // Match StyleBuilderCustom::applyValueZoom: treat zoom: 0 as 1.
    if (evaluate<float>(value) < Zoom::minEffective)
        value = Zoom { 1.0f };

    // Replay StyleBuilderCustom::resetUsedZoom: recover parent.usedZoom from (zoom, usedZoom) so setUsedZoom below ends at parent.usedZoom * specifiedZoom.
    auto currentSpecified = evaluate<float>(m_nonInheritedData->rareData->zoom);
    auto parentUsedZoom = currentSpecified < Zoom::minEffective ? 1.0f : usedZoom() / currentSpecified;
    setUsedZoom(clampTo<float>(parentUsedZoom * evaluate<float>(value), Zoom::minEffective, Zoom::maxEffective));

    if (value != m_nonInheritedData->rareData->zoom)
        m_nonInheritedData.access().rareData.access().zoom = value;
}

void ComputedStyleBase::synchronizeLetterSpacingWithFontCascade()
{
    auto newLetterSpacing = evaluate<float>(m_inheritedData->fontData->letterSpacing, fontCascade().size(), usedZoomForLength());

    if (newLetterSpacing != fontCascade().letterSpacing()) {
        mutableFontCascadeWithoutUpdate().setLetterSpacing(newLetterSpacing);

        auto oldFontDescription = fontDescription();

        bool oldShouldDisableLigatures = oldFontDescription.shouldDisableLigaturesForSpacing();
        bool newShouldDisableLigatures = newLetterSpacing != 0;

        // Switching letter-spacing between zero and non-zero requires updating to enable/disable ligatures.
        if (oldShouldDisableLigatures != newShouldDisableLigatures) {
            auto newFontDescription = oldFontDescription;
            newFontDescription.setShouldDisableLigaturesForSpacing(newShouldDisableLigatures);
            setFontDescription(WTF::move(newFontDescription));
        }
    }
}

void ComputedStyleBase::synchronizeLetterSpacingWithFontCascadeWithoutUpdate()
{
    auto newLetterSpacing = evaluate<float>(m_inheritedData->fontData->letterSpacing, fontCascade().size(), usedZoomForLength());

    if (newLetterSpacing != fontCascade().letterSpacing()) {
        mutableFontCascadeWithoutUpdate().setLetterSpacing(newLetterSpacing);

        auto oldFontDescription = fontDescription();

        bool oldShouldDisableLigatures = oldFontDescription.shouldDisableLigaturesForSpacing();
        bool newShouldDisableLigatures = newLetterSpacing != 0;

        // Switching letter-spacing between zero and non-zero requires updating to enable/disable ligatures.
        if (oldShouldDisableLigatures != newShouldDisableLigatures) {
            auto newFontDescription = oldFontDescription;
            newFontDescription.setShouldDisableLigaturesForSpacing(newShouldDisableLigatures);
            setFontDescriptionWithoutUpdate(WTF::move(newFontDescription));
        }
    }
}

void ComputedStyleBase::synchronizeWordSpacingWithFontCascade()
{
    auto newWordSpacing = evaluate<float>(m_inheritedData->fontData->wordSpacing, fontCascade().size(), usedZoomForLength());

    if (newWordSpacing != fontCascade().wordSpacing())
        mutableFontCascadeWithoutUpdate().setWordSpacing(newWordSpacing);
}

void ComputedStyleBase::synchronizeWordSpacingWithFontCascadeWithoutUpdate()
{
    synchronizeWordSpacingWithFontCascade();
}

void ComputedStyleBase::synchronizeTextAutospaceWithFontCascade()
{
    float newWidth = 0;
    // Measuring ic can load fonts, so only do it when autospacing applies.
    if (!fontDescription().textAutospace().isNoAutospace() && fontCascade().fonts()) {
        auto width = resolveLength(m_inheritedData->fontData->textAutospaceSize.value, CSS::LengthUnit::Ic, CSSPropertyID::TextAutospaceSize, fontCascade(), fontCascade(), nullptr) * usedZoomForLength().value;
        newWidth = clampTo<float>(width, 0, LayoutUnit::max().toFloat());
    }

    if (newWidth != fontCascade().textAutospaceWidth())
        mutableFontCascadeWithoutUpdate().setTextAutospaceWidth(newWidth);
}

// MARK: - Used Counter Directives

const CounterDirectiveMap& ComputedStyleBase::usedCounterDirectives() const
{
    return m_nonInheritedData->rareData->usedCounterDirectives;
}

void ComputedStyleBase::updateUsedCounterIncrementDirectives()
{
    auto& map = m_nonInheritedData.access().rareData.access().usedCounterDirectives.map;

    for (auto& keyValue : map)
        keyValue.value.incrementValue = std::nullopt;

    for (auto& counterIncrementValue : m_nonInheritedData->rareData->counterIncrement) {
        auto& directives = map.add(counterIncrementValue.name.value, CounterDirectives { }).iterator->value;
        directives.incrementValue = saturatingSum(directives.incrementValue.value_or(0), counterIncrementValue.value.value);
    }
}

void ComputedStyleBase::updateUsedCounterResetDirectives()
{
    auto& map = m_nonInheritedData.access().rareData.access().usedCounterDirectives.map;

    for (auto& keyValue : map)
        keyValue.value.resetValue = std::nullopt;

    for (auto& counterResetValue : m_nonInheritedData->rareData->counterReset) {
        auto& directives = map.add(counterResetValue.name.value, CounterDirectives { }).iterator->value;
        directives.resetValue = counterResetValue.value.value;
    }
}

void ComputedStyleBase::updateUsedCounterSetDirectives()
{
    auto& map = m_nonInheritedData.access().rareData.access().usedCounterDirectives.map;

    for (auto& keyValue : map)
        keyValue.value.setValue = std::nullopt;

    for (auto& counterSetValue : m_nonInheritedData->rareData->counterSet) {
        auto& directives = map.add(counterSetValue.name.value, CounterDirectives { }).iterator->value;
        directives.setValue = counterSetValue.value.value;
    }
}

// MARK: - Flags Diffing

bool ComputedStyleBase::computeHasZeroEffectiveBorderWidths() const
{
    auto& border = m_nonInheritedData->surroundData->border;
    return UsedBorderWidthsAccessor<BoxSide::Top>::get(border).isZero()
        && UsedBorderWidthsAccessor<BoxSide::Right>::get(border).isZero()
        && UsedBorderWidthsAccessor<BoxSide::Bottom>::get(border).isZero()
        && UsedBorderWidthsAccessor<BoxSide::Left>::get(border).isZero();
}

bool ComputedStyleBase::computeHasZeroPadding() const
{
    auto& padding = m_nonInheritedData->surroundData->padding;
    return padding.top().isKnownZero() && padding.right().isKnownZero() && padding.bottom().isKnownZero() && padding.left().isKnownZero();
}

void ComputedStyleBase::updateHasZeroEffectiveBorderWidths()
{
    m_nonInheritedFlags.hasZeroEffectiveBorderWidths = computeHasZeroEffectiveBorderWidths();
}

void ComputedStyleBase::updateHasZeroPadding()
{
    m_nonInheritedFlags.hasZeroPadding = computeHasZeroPadding();
}

#if !LOG_DISABLED
void ComputedStyleBase::NonInheritedFlags::dumpDifferences(TextStream& ts, const NonInheritedFlags& other) const
{
    if (*this == other)
        return;

    LOG_IF_DIFFERENT_WITH_CAST(Style::DisplayType, display);
    LOG_IF_DIFFERENT_WITH_CAST(Style::DisplayType, originalDisplay);
    LOG_IF_DIFFERENT_WITH_CAST(Overflow, overflowX);
    LOG_IF_DIFFERENT_WITH_CAST(Overflow, overflowY);
    LOG_IF_DIFFERENT_WITH_CAST(Clear, clear);
    LOG_IF_DIFFERENT_WITH_CAST(PositionType, position);
    LOG_IF_DIFFERENT_WITH_CAST(UnicodeBidi, unicodeBidi);
    LOG_IF_DIFFERENT_WITH_CAST(Float, floating);
    LOG_IF_DIFFERENT_WITH_CAST(BoxSizing, boxSizing);


    LOG_IF_DIFFERENT_WITH_FROM_RAW(TextDecorationLine, textDecorationLine);

    LOG_IF_DIFFERENT(hasAuthorHighlightColors);
    LOG_IF_DIFFERENT(hasZeroEffectiveBorderWidths);
    LOG_IF_DIFFERENT(hasZeroPadding);
    LOG_IF_DIFFERENT_WITH_CAST(BorderRadiusPercentageBasis, borderRadiusPercentageBasis);

    LOG_IF_DIFFERENT(isLink);

    LOG_IF_DIFFERENT_WITH_CAST(PseudoId, pseudoElementType);
    LOG_IF_DIFFERENT_WITH_CAST(unsigned, pseudoBits);
    LOG_IF_DIFFERENT(pseudoElementBoxGeneration);
    LOG_IF_DIFFERENT(useSVGZoomRulesForLength);
}

void ComputedStyleBase::InheritedFlags::dumpDifferences(TextStream& ts, const InheritedFlags& other) const
{
    if (*this == other)
        return;

    LOG_IF_DIFFERENT(writingMode);

    LOG_IF_DIFFERENT_WITH_CAST(WhiteSpaceCollapse, whiteSpaceCollapse);
    LOG_IF_DIFFERENT_WITH_CAST(TextWrapMode, textWrapMode);
    LOG_IF_DIFFERENT_WITH_CAST(TextAlign, textAlign);
    LOG_IF_DIFFERENT_WITH_CAST(TextWrapStyle, textWrapStyle);

    LOG_IF_DIFFERENT_WITH_FROM_RAW(TextTransform, textTransform);
    LOG_IF_DIFFERENT_WITH_FROM_RAW(TextDecorationLine, textDecorationLineInEffect);

    LOG_IF_DIFFERENT_WITH_CAST(bool, isZoomed);

    LOG_IF_DIFFERENT_WITH_CAST(PointerEvents, pointerEvents);
    LOG_IF_DIFFERENT_WITH_CAST(Visibility, visibility);
    LOG_IF_DIFFERENT_WITH_CAST(CursorType, cursorType);

#if ENABLE(CURSOR_VISIBILITY)
    LOG_IF_DIFFERENT_WITH_CAST(CursorVisibility, cursorVisibility);
#endif

    LOG_IF_DIFFERENT_WITH_CAST(ListStylePosition, listStylePosition);
    LOG_IF_DIFFERENT_WITH_CAST(EmptyCell, emptyCells);
    LOG_IF_DIFFERENT_WITH_CAST(BorderCollapse, borderCollapse);
    LOG_IF_DIFFERENT_WITH_CAST(CaptionSide, captionSide);

    LOG_IF_DIFFERENT_WITH_CAST(BoxDirection, boxDirection);
    LOG_IF_DIFFERENT_WITH_CAST(Order, rtlOrdering);

    LOG_IF_DIFFERENT_WITH_CAST(bool, hasExplicitlySetColor);
    LOG_IF_DIFFERENT_WITH_CAST(PrintColorAdjust, printColorAdjust);
    LOG_IF_DIFFERENT_WITH_CAST(InsideLink, insideLink);
    LOG_IF_DIFFERENT_WITH_CAST(unsigned, autosizeStatus);
}
#endif

} // namespace WebCore::Style

#undef SET_VAR
#undef SET_NESTED_VAR
