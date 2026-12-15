/*
 * Copyright (C) 2023 Apple Inc. All rights reserved.
 * Copyright (C) 2026 Samuel Weinig <sam@webkit.org>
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
#include "ShorthandSerializer.h"

#include "CSSBorderImageWidthValue.h"
#include "CSSCustomIdentValue.h"
#include "CSSFunctionValue.h"
#include "CSSGridAutoFlowValue.h"
#include "CSSGridLineValue.h"
#include "CSSGridTemplateAreasValue.h"
#include "CSSGridTemplateListValue.h"
#include "CSSGridTrackSizesValue.h"
#include "CSSKeywordValueInlines.h"
#include "CSSParserIdioms.h"
#include "CSSPrimitiveNumericTypes+Serialization.h"
#include "CSSPropertyInitialValues.h"
#include "CSSPropertyNames.h"
#include "CSSPropertyParser.h"
#include "CSSPropertyParserConsumer+Font.h"
#include "CSSPropertyParserConsumer+Grid.h"
#include "CSSPropertyParserConsumer+Ident.h"
#include "CSSPropertyParserConsumer+Timeline.h"
#include "CSSSerializationContext.h"
#include "CSSShorthandSubstitutionValue.h"
#include "CSSSubstitutionValue.h"
#include "CSSUnevaluatedCalc.h"
#include "CSSValueKeywords.h"
#include "CSSValueList.h"
#include "CSSValuePair.h"
#include "FontSelectionValueInlines.h"
#include "StyleExtractor.h"
#include "StylePropertiesInlines.h"
#include "StylePropertyShorthand.h"
#include "StyleSingleAnimationRange.h"
#include <algorithm>
#include <wtf/Borrow.h>
#include <wtf/IndexedRange.h>
#include <wtf/text/MakeString.h>

namespace WebCore {

constexpr unsigned maxShorthandLength = 18; // FIXME: Generate this from CSSProperties.json.

class ShorthandSerializer {
public:
    template<typename PropertiesType> explicit ShorthandSerializer(const CSS::SerializationContext&, const PropertiesType&, CSSPropertyID shorthandID);
    String serialize();

private:
    struct Longhand {
        CSSPropertyID property;
        Ref<CSSValue> value;
    };
    struct LonghandIteratorBase {
        NODELETE void operator++() { ++index; }
        NODELETE bool operator==(std::nullptr_t) const { return index >= serializer.length(); }
        const ShorthandSerializer& serializer;
        unsigned index { 0 };
    };
    struct LonghandIterator : LonghandIteratorBase {
        NODELETE Longhand operator*() const { return { serializer.longhand(index) }; }
    };
    struct LonghandValueIterator : LonghandIteratorBase {
        NODELETE CSSValue& operator*() const { return { serializer.longhandValue(index) }; }
    };
    template<typename IteratorType> struct LonghandRange {
        NODELETE IteratorType begin() const { return { { serializer } }; }
        NODELETE static constexpr std::nullptr_t end() { return nullptr; }
        NODELETE unsigned size() const { return serializer.length(); }
        const ShorthandSerializer& serializer;
    };

    static bool isInitialValue(Longhand);
    String serializeValue(Longhand) const;

    NODELETE unsigned length() const { return m_shorthand.length(); }
    NODELETE Longhand longhand(unsigned index) const { return { longhandProperty(index), longhandValue(index) }; }
    CSSPropertyID longhandProperty(unsigned index) const;
    CSSValue& longhandValue(unsigned index) const;

    unsigned longhandIndex(unsigned index, CSSPropertyID) const;

    NODELETE LonghandRange<LonghandIterator> longhands() const { return { *this }; }
    NODELETE LonghandRange<LonghandValueIterator> longhandValues() const { return { *this }; }

    CSSValueID longhandValueID(unsigned index) const;
    bool isLonghandValueID(unsigned index, CSSValueID valueID) const { return longhandValueID(index) == valueID; }
    bool isLonghandValueNone(unsigned index) const { return isLonghandValueID(index, CSSValueID::None); }
    bool isLonghandInitialValue(unsigned index) const { return isInitialValue(longhand(index)); }
    String serializeLonghandValue(unsigned index) const;

    bool subsequentLonghandsHaveInitialValues(unsigned index) const;

    bool commonSerializationChecks(const Style::Extractor&);
    bool commonSerializationChecks(const StyleProperties&);

    String serializeLonghands() const;
    String serializeLonghands(unsigned lengthLimit, ASCIILiteral separator = " "_s) const;
    String serializeLonghandsOmittingInitialValues() const;
    String serializeLonghandsOmittingTrailingInitialValue(ASCIILiteral separator = " "_s) const;

    String serializeCommonValue() const;
    String serializeCommonValue(unsigned startIndex, unsigned count) const;
    String serializePair() const;
    String serializeQuad() const;

    String serializeCorner() const;
    String serializeCornerRadii(unsigned count) const;
    String serializeCornerShapes(unsigned count) const;

    String serializeLayered() const;
    String serializeCoordinatingListPropertyGroup() const;

    String serializeBorder(unsigned sectionLength) const;
    String serializeBorderImage() const;
    String serializeMaskBorder() const;
    String serializeBorderRadius() const;
    String serializeBorderRadiusSide() const;
    String serializeBreakInside() const;
    String serializeColumnBreak() const;
    String serializeFont() const;
    String serializeFontSynthesis() const;
    String serializeFontVariant() const;
    String serializeGrid() const;
    String serializeGridArea() const;
    String serializeGridRowColumn() const;
    String serializeGridTemplate() const;
    String serializeHyphenateLimitChars() const;
    String serializeInset() const;
    String serializeOffset() const;
    String serializePageBreak() const;
    String serializePositionTry() const;
    String serializeLineClamp() const;
    String serializeLegacyLineClamp() const;
    String serializeTextBox() const;
    String serializeTextWrap() const;
    String serializeVerticalAlign() const;
    String serializeWhiteSpace() const;
    String serializeAnimationRange() const;
    String serializeAnimationRangeItem(const CSSValue& start, const CSSValue& end, CSSPropertyID endProperty) const;
    String serializeSingleAnimationRange(const CSSValue&, Style::SingleAnimationRangeType, CSSValueID startValueID = CSSValueID::Invalid, CSSValueID initialEndValueID = CSSValueID::Normal) const;
    String serializeTimelineTrigger() const;

    const CSS::SerializationContext& m_serializationContext;
    StylePropertyShorthand m_shorthand;
    std::array<RefPtr<CSSValue>, maxShorthandLength> m_longhandValues;
    String m_result;
    bool m_commonSerializationChecksSuppliedResult { false };
};

template<typename PropertiesType>
inline ShorthandSerializer::ShorthandSerializer(const CSS::SerializationContext& serializationContext, const PropertiesType& properties, CSSPropertyID shorthandID)
    : m_serializationContext(serializationContext)
    , m_shorthand(shorthandForProperty(shorthandID))
    , m_commonSerializationChecksSuppliedResult(commonSerializationChecks(properties))
{
}

NODELETE inline CSSPropertyID ShorthandSerializer::longhandProperty(unsigned index) const
{
    return m_shorthand.properties()[index];
}

NODELETE inline CSSValue& ShorthandSerializer::longhandValue(unsigned index) const
{
    return *m_longhandValues[index];
}

inline String ShorthandSerializer::serializeValue(Longhand longhand) const
{
    return WebCore::serializeLonghandValue(m_serializationContext, longhand.property, protect(longhand.value));
}

inline bool ShorthandSerializer::isInitialValue(Longhand longhand)
{
    return isInitialValueForLonghand(longhand.property, protect(longhand.value));
}

NODELETE inline unsigned ShorthandSerializer::longhandIndex(unsigned index, CSSPropertyID longhand) const
{
    ASSERT_UNUSED(longhand, longhandProperty(index) == longhand);
    return index;
}

inline CSSValueID ShorthandSerializer::longhandValueID(unsigned index) const
{
    return WebCore::longhandValueID(longhandProperty(index), protect(longhandValue(index)));
}

inline String ShorthandSerializer::serializeLonghandValue(unsigned index) const
{
    return serializeValue(longhand(index));
}

bool ShorthandSerializer::subsequentLonghandsHaveInitialValues(unsigned startIndex) const
{
    for (unsigned i = startIndex; i < length(); ++i) {
        if (!isLonghandInitialValue(i))
            return false;
    }
    return true;
}

bool ShorthandSerializer::commonSerializationChecks(const Style::Extractor& properties)
{
    ASSERT(length() && length() <= maxShorthandLength);

    ASSERT(m_shorthand.id() != CSSPropertyID::All);

    for (unsigned i = 0; i < length(); ++i) {
        auto longhandValue = properties.propertyValue(longhandProperty(i));
        if (!longhandValue) {
            m_result = emptyString();
            return true;
        }
        m_longhandValues[i] = longhandValue;
    }

    return false;
}

bool ShorthandSerializer::commonSerializationChecks(const StyleProperties& properties)
{
    ASSERT(length());
    ASSERT(length() <= maxShorthandLength || m_shorthand.id() == CSSPropertyID::All);

    std::optional<CSSValueID> specialKeyword;
    bool allSpecialKeywords = true;
    std::optional<bool> importance;
    std::optional<CSSShorthandSubstitutionValue*> firstValueFromShorthand;
    String commonValue;
    for (unsigned i = 0; i < length(); ++i) {
        auto longhand = longhandProperty(i);

        int propertyIndex = properties.findPropertyIndex(longhand);
        if (propertyIndex == -1) {
            // Internal-only longhands can never be set (or removed) independently through the
            // CSSOM, so a shorthand containing one should never fail to serialize purely because
            // it happens to be absent from the property set — treat it as if it were present and
            // set to its initial value instead.
            if (isInternal(longhand)) {
                if (m_shorthand.id() != CSSPropertyID::All)
                    m_longhandValues[i] = initialCSSValueForLonghand(longhand);
                continue;
            }
            return true;
        }
        auto property = properties.propertyAt(propertyIndex);

        // Don't serialize if longhands have different importance.
        bool isImportant = property.isImportant();
        if (importance.value_or(isImportant) != isImportant)
            return true;
        importance = isImportant;

        RefPtr value = property.value();

        // Don't serialize if longhands have different CSS-wide keywords.
        if (!isCSSWideKeyword(valueID(*value)) || value->isImplicitInitialValue()) {
            if (specialKeyword)
                return true;
            allSpecialKeywords = false;
        } else {
            if (!allSpecialKeywords)
                return true;
            auto keyword = valueID(value);
            if (specialKeyword.value_or(keyword) != keyword)
                return true;
            specialKeyword = keyword;
            continue;
        }

        // Don't serialize if any longhand was set to a variable or substitution function.
        if (is<CSSSubstitutionValue>(value))
            return true;

        // Don't serialize if any longhand was set by a different shorthand.
        RefPtr valueFromShorthand = dynamicDowncast<CSSShorthandSubstitutionValue>(value);
        if (valueFromShorthand && valueFromShorthand->shorthandPropertyId() != m_shorthand.id())
            return true;

        // Don't serialize if longhands are inconsistent about whether they were set by the shorthand.
        if (!firstValueFromShorthand)
            firstValueFromShorthand = valueFromShorthand;
        else {
            bool wasSetByShorthand = valueFromShorthand;
            bool firstWasSetByShorthand = *firstValueFromShorthand;
            if (firstWasSetByShorthand != wasSetByShorthand)
                return true;
        }

        if (m_shorthand.id() != CSSPropertyID::All)
            m_longhandValues[i] = WTF::move(value);
    }
    if (specialKeyword) {
        m_result = nameString(*specialKeyword);
        return true;
    }
    if (*firstValueFromShorthand) {
        m_result = protect((*firstValueFromShorthand)->shorthandValue())->cssText(m_serializationContext);
        return true;
    }
    return false;
}

String ShorthandSerializer::serialize()
{
    if (m_commonSerializationChecksSuppliedResult)
        return WTF::move(m_result);

    switch (m_shorthand.id()) {
    case CSSPropertyID::All:
        return String();
    case CSSPropertyID::Animation:
    case CSSPropertyID::Background:
    case CSSPropertyID::BackgroundPosition:
    case CSSPropertyID::Mask:
    case CSSPropertyID::MaskPosition:
    case CSSPropertyID::Transition:
    case CSSPropertyID::WebkitMask:
    case CSSPropertyID::WebkitMaskPosition:
        return serializeLayered();
    case CSSPropertyID::Border:
        return serializeBorder(4);
    case CSSPropertyID::BorderBlock:
    case CSSPropertyID::BorderInline:
        return serializeBorder(2);
    case CSSPropertyID::BorderBlockColor:
    case CSSPropertyID::BorderBlockStyle:
    case CSSPropertyID::BorderBlockWidth:
    case CSSPropertyID::BorderInlineColor:
    case CSSPropertyID::BorderInlineStyle:
    case CSSPropertyID::BorderInlineWidth:
    case CSSPropertyID::BorderSpacing:
    case CSSPropertyID::ContainIntrinsicSize:
    case CSSPropertyID::CornerBlockEndShape:
    case CSSPropertyID::CornerBlockStartShape:
    case CSSPropertyID::CornerBottomShape:
    case CSSPropertyID::CornerInlineEndShape:
    case CSSPropertyID::CornerInlineStartShape:
    case CSSPropertyID::CornerLeftShape:
    case CSSPropertyID::CornerRightShape:
    case CSSPropertyID::CornerTopShape:
    case CSSPropertyID::Gap:
    case CSSPropertyID::InsetBlock:
    case CSSPropertyID::InsetInline:
    case CSSPropertyID::MarginBlock:
    case CSSPropertyID::MarginInline:
    case CSSPropertyID::MaxSize:
    case CSSPropertyID::MinSize:
    case CSSPropertyID::Overflow:
    case CSSPropertyID::OverscrollBehavior:
    case CSSPropertyID::PaddingBlock:
    case CSSPropertyID::PaddingInline:
    case CSSPropertyID::PlaceContent:
    case CSSPropertyID::PlaceItems:
    case CSSPropertyID::PlaceSelf:
    case CSSPropertyID::ScrollMarginBlock:
    case CSSPropertyID::ScrollMarginInline:
    case CSSPropertyID::ScrollPaddingBlock:
    case CSSPropertyID::ScrollPaddingInline:
    case CSSPropertyID::Size:
        return serializePair();
    case CSSPropertyID::CornerTopLeft:
    case CSSPropertyID::CornerTopRight:
    case CSSPropertyID::CornerBottomLeft:
    case CSSPropertyID::CornerBottomRight:
    case CSSPropertyID::CornerStartStart:
    case CSSPropertyID::CornerStartEnd:
    case CSSPropertyID::CornerEndStart:
    case CSSPropertyID::CornerEndEnd:
    case CSSPropertyID::CornerTop:
    case CSSPropertyID::CornerRight:
    case CSSPropertyID::CornerBottom:
    case CSSPropertyID::CornerLeft:
    case CSSPropertyID::CornerBlockStart:
    case CSSPropertyID::CornerBlockEnd:
    case CSSPropertyID::CornerInlineStart:
    case CSSPropertyID::CornerInlineEnd:
    case CSSPropertyID::Corner:
        return serializeCorner();
    case CSSPropertyID::BlockStep:
    case CSSPropertyID::BorderBlockEnd:
    case CSSPropertyID::BorderBlockStart:
    case CSSPropertyID::BorderBottom:
    case CSSPropertyID::BorderInlineEnd:
    case CSSPropertyID::BorderInlineStart:
    case CSSPropertyID::BorderLeft:
    case CSSPropertyID::BorderRight:
    case CSSPropertyID::BorderTop:
    case CSSPropertyID::ColumnRule:
    case CSSPropertyID::Columns:
    case CSSPropertyID::FlexFlow:
    case CSSPropertyID::ListStyle:
    case CSSPropertyID::Outline:
    case CSSPropertyID::TextEmphasis:
    case CSSPropertyID::TextDecoration:
        return serializeLonghandsOmittingInitialValues();
    case CSSPropertyID::WebkitTextStroke:
        return serializeLonghands();
    case CSSPropertyID::BorderColor:
    case CSSPropertyID::BorderStyle:
    case CSSPropertyID::BorderWidth:
    case CSSPropertyID::CornerShape:
    case CSSPropertyID::Margin:
    case CSSPropertyID::Padding:
    case CSSPropertyID::ScrollMargin:
    case CSSPropertyID::ScrollPadding:
        return serializeQuad();
    case CSSPropertyID::Inset:
        return serializeInset();
    case CSSPropertyID::BorderImage:
    case CSSPropertyID::WebkitBorderImage:
        return serializeBorderImage();
    case CSSPropertyID::WebkitMaskBoxImage:
    case CSSPropertyID::MaskBorder:
        return serializeMaskBorder();
    case CSSPropertyID::BorderRadius:
    case CSSPropertyID::WebkitBorderRadius:
        return serializeBorderRadius();
    case CSSPropertyID::BorderBlockEndRadius:
    case CSSPropertyID::BorderBlockStartRadius:
    case CSSPropertyID::BorderBottomRadius:
    case CSSPropertyID::BorderInlineEndRadius:
    case CSSPropertyID::BorderInlineStartRadius:
    case CSSPropertyID::BorderLeftRadius:
    case CSSPropertyID::BorderRightRadius:
    case CSSPropertyID::BorderTopRadius:
        return serializeBorderRadiusSide();
    case CSSPropertyID::Container:
        return serializeLonghandsOmittingTrailingInitialValue(" / "_s);
    case CSSPropertyID::Flex:
    case CSSPropertyID::PerspectiveOrigin:
        return serializeLonghands();
    case CSSPropertyID::Font:
        return serializeFont();
    case CSSPropertyID::FontVariant:
        return serializeFontVariant();
    case CSSPropertyID::FontSynthesis:
        return serializeFontSynthesis();
    case CSSPropertyID::Grid:
        return serializeGrid();
    case CSSPropertyID::GridArea:
        return serializeGridArea();
    case CSSPropertyID::GridColumn:
    case CSSPropertyID::GridRow:
        return serializeGridRowColumn();
    case CSSPropertyID::GridTemplate:
        return serializeGridTemplate();
    case CSSPropertyID::HyphenateLimitChars:
        return serializeHyphenateLimitChars();
    case CSSPropertyID::LineClamp:
        return serializeLineClamp();
    case CSSPropertyID::WebkitLineClamp:
        return serializeLegacyLineClamp();
    case CSSPropertyID::Marker:
        return serializeCommonValue();
    case CSSPropertyID::Offset:
        return serializeOffset();
    case CSSPropertyID::PageBreakAfter:
    case CSSPropertyID::PageBreakBefore:
        return serializePageBreak();
    case CSSPropertyID::PageBreakInside:
    case CSSPropertyID::WebkitColumnBreakInside:
        return serializeBreakInside();
    case CSSPropertyID::PositionTry:
        return serializePositionTry();
    case CSSPropertyID::TextDecorationSkip:
    case CSSPropertyID::WebkitBackgroundSize:
    case CSSPropertyID::WebkitPerspective:
    case CSSPropertyID::WebkitTextOrientation:
        return serializeLonghandValue(0);
    case CSSPropertyID::TransformOrigin:
        return serializeLonghandsOmittingTrailingInitialValue();
    case CSSPropertyID::TextWrap:
        return serializeTextWrap();
    case CSSPropertyID::TextBox:
        return serializeTextBox();
    case CSSPropertyID::WebkitColumnBreakAfter:
    case CSSPropertyID::WebkitColumnBreakBefore:
        return serializeColumnBreak();
    case CSSPropertyID::InternalVerticalAlign:
        return serializeVerticalAlign();
    case CSSPropertyID::WhiteSpace:
        return serializeWhiteSpace();
    case CSSPropertyID::ScrollTimeline:
    case CSSPropertyID::ViewTimeline:
        return serializeCoordinatingListPropertyGroup();
    case CSSPropertyID::AnimationRange:
    case CSSPropertyID::TimelineTriggerActivationRange:
    case CSSPropertyID::TimelineTriggerActiveRange:
        return serializeAnimationRange();
    case CSSPropertyID::TimelineTrigger:
        return serializeTimelineTrigger();
    default:
        ASSERT_NOT_REACHED();
        return String();
    }
}

String ShorthandSerializer::serializeLonghands() const
{
    return serializeLonghands(length());
}

String ShorthandSerializer::serializeLonghands(unsigned lengthLimit, ASCIILiteral separator) const
{
    ASSERT(lengthLimit <= length());
    switch (lengthLimit) {
    case 1:
        return serializeLonghandValue(0);
    case 2:
        return makeString(serializeLonghandValue(0), separator, serializeLonghandValue(1));
    case 3:
        return makeString(serializeLonghandValue(0), separator, serializeLonghandValue(1), separator, serializeLonghandValue(2));
    case 4:
        return makeString(serializeLonghandValue(0), separator, serializeLonghandValue(1), separator, serializeLonghandValue(2), separator, serializeLonghandValue(3));
    default:
        StringBuilder result;
        auto prefix = ""_s;
        for (unsigned i = 0; i < lengthLimit; ++i)
            result.append(std::exchange(prefix, separator), serializeLonghandValue(i));
        return result.toString();
    }
}

String ShorthandSerializer::serializeLonghandsOmittingInitialValues() const
{
    StringBuilder result;
    auto prefix = ""_s;
    for (auto longhand : longhands()) {
        if (!isInitialValue(longhand))
            result.append(std::exchange(prefix, " "_s), serializeValue(longhand));
    }
    return result.isEmpty() ? serializeLonghandValue(0) : result.toString();
}

String ShorthandSerializer::serializeLonghandsOmittingTrailingInitialValue(ASCIILiteral separator) const
{
    ASSERT(length() >= 2);
    return serializeLonghands(length() - isLonghandInitialValue(length() - 1), separator);
}

inline String ShorthandSerializer::serializeCommonValue() const
{
    return serializeCommonValue(0, length());
}

String ShorthandSerializer::serializeCommonValue(unsigned startIndex, unsigned count) const
{
    String result;
    for (unsigned i = 0; i < count; ++i) {
        String text = serializeLonghandValue(startIndex + i);
        if (result.isNull())
            result = text;
        else if (result != text)
            return String();
    }
    return result;
}

String ShorthandSerializer::serializePair() const
{
    ASSERT(length() == 2);
    auto first = serializeLonghandValue(0);
    auto second = serializeLonghandValue(1);
    if (first != second)
        return makeString(first, ' ', second);
    return first;
}

String ShorthandSerializer::serializeQuad() const
{
    ASSERT(length() >= 4);
    auto top = serializeLonghandValue(0);
    auto right = serializeLonghandValue(1);
    auto bottom = serializeLonghandValue(2);
    auto left = serializeLonghandValue(3);
    if (left != right)
        return makeString(top, ' ', right, ' ', bottom, ' ', left);
    if (bottom != top)
        return makeString(top, ' ', right, ' ', bottom);
    if (right != top)
        return makeString(top, ' ', right);
    return top;
}

String ShorthandSerializer::serializeInset() const
{
    auto sides = serializeQuad();
#if ENABLE(SPATIAL_PORTAL)
    auto back = serializeLonghandValue(longhandIndex(4, CSSPropertyID::InsetBack));
    auto front = serializeLonghandValue(longhandIndex(5, CSSPropertyID::InsetFront));
    if (front != "auto"_s)
        return makeString(sides, " / "_s, back, ' ', front);
    if (back != "auto"_s)
        return makeString(sides, " / "_s, back);
#endif
    return sides;
}

// The corner shorthands serialize as `<radius> || <shape>`, omitting a
// component that is at its initial value. A zero percentage radius is not the
// initial value and is therefore kept.
// https://drafts.csswg.org/css-borders-4/#corner-shorthands

String ShorthandSerializer::serializeCornerRadii(unsigned count) const
{
    auto horizontalRadius = [&](unsigned i) {
        return protect(longhandValue(i).first());
    };
    auto verticalRadius = [&](unsigned i) {
        return protect(longhandValue(i).second());
    };

    bool serializeVertical = false;
    for (unsigned i = 0; i < count; ++i) {
        if (!horizontalRadius(i)->equals(verticalRadius(i))) {
            serializeVertical = true;
            break;
        }
    }

    // A single corner is written as `<horizontal> <vertical>` rather than with a slash.
    if (count == 1) {
        if (!serializeVertical)
            return horizontalRadius(0)->cssText(m_serializationContext);
        return makeString(horizontalRadius(0)->cssText(m_serializationContext), ' ', verticalRadius(0)->cssText(m_serializationContext));
    }

    auto serializeAxis = [&](auto&& radius) {
        StringBuilder axis;
        unsigned lastIndex = count - 1;
        while (lastIndex && radius(lastIndex)->equals(radius(lastIndex == 3 ? 1 : 0)))
            --lastIndex;
        for (unsigned i = 0; i <= lastIndex; ++i)
            axis.append(i ? " "_s : ""_s, radius(i)->cssText(m_serializationContext));
        return axis.toString();
    };

    auto horizontal = serializeAxis(horizontalRadius);
    if (!serializeVertical)
        return horizontal;
    return makeString(horizontal, " / "_s, serializeAxis(verticalRadius));
}

String ShorthandSerializer::serializeCornerShapes(unsigned count) const
{
    auto shape = [&](unsigned i) {
        return serializeLonghandValue(count + i);
    };

    unsigned lastIndex = count - 1;
    while (lastIndex && shape(lastIndex) == shape(lastIndex == 3 ? 1 : 0))
        --lastIndex;

    StringBuilder result;
    for (unsigned i = 0; i <= lastIndex; ++i)
        result.append(i ? " "_s : ""_s, shape(i));
    return result.toString();
}

String ShorthandSerializer::serializeCorner() const
{
    ASSERT(!(length() % 2));
    unsigned count = length() / 2;

    auto shapes = serializeCornerShapes(count);
    auto radii = serializeCornerRadii(count);

    if (shapes == "round"_s)
        return radii;
    if (radii == "0px"_s)
        return shapes;
    return makeString(shapes, ' ', radii);
}

class LayerValues {
public:
    explicit LayerValues(const StylePropertyShorthand& shorthand)
        : m_shorthand(shorthand)
    {
        ASSERT(m_shorthand.length() <= maxShorthandLength);
    }

    void set(unsigned index, const CSSValue* value, bool skipSerializing = false)
    {
        ASSERT(index < m_shorthand.length());
        m_skipSerializing[index] = skipSerializing
            || !value || isInitialValueForLonghand(m_shorthand.properties()[index], *value);
        m_values[index] = value;
    }

    NODELETE bool& skip(unsigned index)
    {
        ASSERT(index < m_shorthand.length());
        return m_skipSerializing[index];
    }

    std::optional<CSSValueID> valueID(unsigned index) const
    {
        return longhandValueID(m_shorthand.properties()[index], m_values[index].get());
    }

    CSSValueID valueIDIncludingCustomIdent(unsigned index) const
    {
        if (RefPtr customIdentValue = dynamicDowncast<CSSCustomIdentValue>(m_values[index].get()))
            return cssValueKeywordID(customIdentValue->customIdent().value);
        return valueID(index).value_or(CSSValueID::Invalid);
    }

    bool equalValueIDs(unsigned indexA, unsigned indexB) const
    {
        auto valueA = valueID(indexA);
        auto valueB = valueID(indexB);
        return valueA && valueB && *valueA == *valueB;
    }

    bool isValueID(unsigned index) const
    {
        auto result = valueID(index);
        return result && *result != CSSValueID::Invalid;
    }

    NODELETE bool isPair(unsigned index) const
    {
        // This returns false for implicit initial values that are pairs, which is OK for now.
        ASSERT(index < m_shorthand.length());
        auto* value = m_values[index].get();
        return value && value->isPair();
    }

    void serialize(StringBuilder& builder, const CSS::SerializationContext& context) const
    {
        // If all are skipped, then serialize the first.
        auto range = std::span { m_skipSerializing }.first(m_shorthand.length());
        bool allSkipped = std::ranges::find(range, false) == range.end();

        auto separator = builder.isEmpty() ? ""_s : ", "_s;
        auto longhands = m_shorthand.properties();
        for (auto [j, longhand] : indexedRange(longhands)) {
            if (allSkipped ? j : m_skipSerializing[j])
                continue;
            if (longhand == CSSPropertyID::BackgroundSize || longhand == CSSPropertyID::MaskSize)
                separator = " / "_s;
            if (auto& value = m_values[j])
                builder.append(separator, serializeLonghandValue(context, longhand, *value));
            else
                builder.append(separator, initialValueTextForLonghand(longhand));
            separator = " "_s;
        }
    }

private:
    const StylePropertyShorthand& m_shorthand;
    std::array<bool, maxShorthandLength> m_skipSerializing = { };
    std::array<RefPtr<const CSSValue>, maxShorthandLength> m_values;
};

String ShorthandSerializer::serializeCoordinatingListPropertyGroup() const
{
    ASSERT(length() > 1);

    // https://drafts.csswg.org/css-values-4/#linked-properties

    // First, figure out the number of items in the coordinating list base property,
    // which we'll need to match for all coordinated longhands.
    unsigned numberOfItemsForCoordinatingListBaseProperty = 1;
    if (RefPtr valueList = dynamicDowncast<CSSValueList>(longhandValue(0)))
        numberOfItemsForCoordinatingListBaseProperty = std::max(valueList->length(), numberOfItemsForCoordinatingListBaseProperty);

    // If any longhand has a different number of items than the coordinating list base
    // property, there is no serialization that will round-trip, so the serialization fails
    for (unsigned longhandIndex = 1; longhandIndex < length(); ++longhandIndex) {
        auto& value = longhandValue(longhandIndex);
        if (auto* valueList = dynamicDowncast<CSSValueList>(value)) {
            if (valueList->length() != numberOfItemsForCoordinatingListBaseProperty)
                return String();
        }
    }

    StringBuilder result;
    for (unsigned listItemIndex = 0; listItemIndex < numberOfItemsForCoordinatingListBaseProperty; ++listItemIndex) {
        LayerValues layerValues { m_shorthand };
        for (unsigned longhandIndex = 0; longhandIndex < length(); ++longhandIndex) {
            Ref value = longhandValue(longhandIndex);
            if (RefPtr valueList = dynamicDowncast<CSSValueList>(value.ptr()))
                layerValues.set(longhandIndex, protect(valueList->item(listItemIndex)));
            else
                layerValues.set(longhandIndex, value.ptr());
        }
        // The coordinating list base property must never be skipped.
        layerValues.skip(0) = false;
        layerValues.serialize(result, m_serializationContext);
    }
    return result.toString();
}

String ShorthandSerializer::serializeLayered() const
{
    unsigned numLayers = 1;
    for (Ref value : longhandValues()) {
        if (auto* valueList = dynamicDowncast<CSSValueList>(value.ptr()))
            numLayers = std::max(valueList->length(), numLayers);
    }

    StringBuilder result;
    for (unsigned i = 0; i < numLayers; i++) {
        LayerValues layerValues { m_shorthand };

        for (unsigned j = 0; j < length(); j++) {
            Ref value = longhandValue(j);
            if (RefPtr valueList = dynamicDowncast<CSSValueList>(value.ptr()))
                layerValues.set(j, protect(valueList->item(i)));
            else {
                // Color is only in the last layer. Other singletons are only in the first.
                auto singletonLayer = longhandProperty(j) == CSSPropertyID::BackgroundColor ? numLayers - 1 : 0;
                layerValues.set(j, value.ptr(), i != singletonLayer);
            }
        }

        bool hasUnskippedValue = false;
        for (unsigned j = 0; j < length(); j++) {
            auto longhand = longhandProperty(j);

            // A single box value sets both background-origin and background-clip.
            // A single geometry-box value sets both mask-origin and mask-clip.
            // A single geometry-box value sets both mask-origin and -webkit-mask-clip.
            if (longhand == CSSPropertyID::BackgroundClip || longhand == CSSPropertyID::MaskClip || longhand == CSSPropertyID::WebkitMaskClip) {
                // The previous property is origin.
                ASSERT(j >= 1);
                ASSERT(longhandProperty(j - 1) == CSSPropertyID::BackgroundOrigin
                    || longhandProperty(j - 1) == CSSPropertyID::MaskOrigin);
                if (layerValues.equalValueIDs(j - 1, j)) {
                    // If the two are the same, one value sets both.
                    if (!layerValues.skip(j - 1) && !layerValues.skip(j))
                        layerValues.skip(j) = true;
                } else if (!layerValues.skip(j - 1) || !layerValues.skip(j)) {
                    // If the two are different, both need to be serialized, unless clip is invalid as origin
                    if (layerValues.valueID(j) == CSSValueID::NoClip)
                        continue;
                    if (layerValues.valueID(j) == CSSValueID::BorderArea || layerValues.isPair(j)) {
                        layerValues.skip(j - 1) = layerValues.valueID(j - 1) == CSSValueID::BorderBox;
                        continue;
                    }
                    layerValues.skip(j - 1) = false;
                    layerValues.skip(j) = false;
                }
            }

            // A single background-position value (identifier or numeric) sets the other value to center.
            // A single mask-position value (identifier or numeric) sets the other value to center.
            // Order matters when one is numeric, but not when both are identifiers.
            if (longhand == CSSPropertyID::BackgroundPositionY || longhand == CSSPropertyID::WebkitMaskPositionY) {
                // The previous property is X.
                ASSERT(j >= 1);
                ASSERT(longhandProperty(j - 1) == CSSPropertyID::BackgroundPositionX || longhandProperty(j - 1) == CSSPropertyID::WebkitMaskPositionX);
                if (length() == 2) {
                    ASSERT(j == 1);
                    layerValues.skip(0) = false;
                    layerValues.skip(1) = false;
                } else {
                    // Always serialize positions to at least 2 values.
                    // https://drafts.csswg.org/css-values-4/#position-serialization
                    if (!layerValues.skip(j - 1))
                        layerValues.skip(j) = false;
                }
            }

            // If we get to "animation-timeline" and yet haven't encountered an unskipped value,
            // this means that this "animation" shorthand only has initial values for the non
            // reset-only longhands and so we cannot serialize it. We only do this when we deal
            // with multiple layers since the single "none" case would be caught otherwise.
            if (numLayers > 1 && longhand == CSSPropertyID::AnimationTimeline && !hasUnskippedValue)
                return String();

            if (layerValues.skip(j))
                continue;

            hasUnskippedValue = true;

            // If we encounter one of the reset-only "animation" longhands and the value was not skipped,
            // then it was set to a non-initial value and we cannot serialize it.
            if (longhand == CSSPropertyID::AnimationTimeline || longhand == CSSPropertyID::AnimationRangeStart || longhand == CSSPropertyID::AnimationRangeEnd)
                return String();

            // The syntax for background-size means that if it is present, background-position must be too.
            // The syntax for mask-size means that if it is present, mask-position must be too.
            if (longhand == CSSPropertyID::BackgroundSize || longhand == CSSPropertyID::MaskSize) {
                // The previous properties are X and Y.
                ASSERT(j >= 2);
                ASSERT(longhandProperty(j - 2) == CSSPropertyID::BackgroundPositionX
                    || longhandProperty(j - 2) == CSSPropertyID::WebkitMaskPositionX);
                ASSERT(longhandProperty(j - 1) == CSSPropertyID::BackgroundPositionY
                    || longhandProperty(j - 1) == CSSPropertyID::WebkitMaskPositionY);
                layerValues.skip(j - 2) = false;
                layerValues.skip(j - 1) = false;
            }

            // The first value in each animation shorthand that can be parsed as a time is assigned to
            // animation-duration, and the second is assigned to animation-delay, so we must serialize
            // both if we are serializing animation-delay.
            if (longhand == CSSPropertyID::AnimationDelay)
                layerValues.skip(longhandIndex(0, CSSPropertyID::AnimationDuration)) = false;
        }

        // In the animation shorthand, if the value of animation-name could be parsed as one of
        // the other longhands that longhand must be serialized to avoid ambiguity.
        if (m_shorthand.id() == CSSPropertyID::Animation) {
            auto animationTimingFunctionIndex = longhandIndex(1, CSSPropertyID::AnimationTimingFunction);
            auto animationIterationCountIndex = longhandIndex(3, CSSPropertyID::AnimationIterationCount);
            auto animationDirectionIndex = longhandIndex(4, CSSPropertyID::AnimationDirection);
            auto animationFillModeIndex = longhandIndex(5, CSSPropertyID::AnimationFillMode);
            auto animationPlayStateIndex = longhandIndex(6, CSSPropertyID::AnimationPlayState);
            auto animationNameIndex = longhandIndex(7, CSSPropertyID::AnimationName);
            if (!layerValues.skip(animationNameIndex)) {
                switch (layerValues.valueIDIncludingCustomIdent(animationNameIndex)) {
                case CSSValueID::Alternate:
                case CSSValueID::AlternateReverse:
                case CSSValueID::Normal:
                case CSSValueID::Reverse:
                    layerValues.skip(animationDirectionIndex) = false;
                    break;
                case CSSValueID::Backwards:
                case CSSValueID::Both:
                case CSSValueID::Forwards:
                    layerValues.skip(animationFillModeIndex) = false;
                    break;
                case CSSValueID::Ease:
                case CSSValueID::EaseIn:
                case CSSValueID::EaseInOut:
                case CSSValueID::EaseOut:
                case CSSValueID::Linear:
                case CSSValueID::StepEnd:
                case CSSValueID::StepStart:
                    layerValues.skip(animationTimingFunctionIndex) = false;
                    break;
                case CSSValueID::Infinite:
                    layerValues.skip(animationIterationCountIndex) = false;
                    break;
                case CSSValueID::Paused:
                case CSSValueID::Running:
                    layerValues.skip(animationPlayStateIndex) = false;
                    break;
                default:
                    break;
                }
            }
        }

        layerValues.serialize(result, m_serializationContext);
    }

    return result.toString();
}

String ShorthandSerializer::serializeBorder(unsigned sectionLength) const
{
    ASSERT(3 * sectionLength <= length());

    bool mustSerializeAsEmptyString = false;
    auto serializeSection = [&](unsigned index, CSSValueID defaultValue) {
        auto value = serializeCommonValue(index * sectionLength, sectionLength);
        if (value.isNull())
            mustSerializeAsEmptyString = true;
        else if (value == nameLiteral(defaultValue))
            value = String();
        return value;
    };
    auto width = serializeSection(0, CSSValueID::Medium); // widths
    auto style = serializeSection(1, CSSValueID::None); // styles
    auto color = serializeSection(2, CSSValueID::Currentcolor); // colors
    if (mustSerializeAsEmptyString || !subsequentLonghandsHaveInitialValues(3 * sectionLength))
        return String();

    unsigned bits = !width.isNull() << 2 | !style.isNull() << 1 | !color.isNull();
    switch (bits) {
    case 0b000: return nameString(CSSValueID::Medium);
    case 0b001: return color;
    case 0b010: return style;
    case 0b011: return makeString(style, ' ', color);
    case 0b100: return width;
    case 0b101: return makeString(width, ' ', color);
    case 0b110: return makeString(width, ' ', style);
    case 0b111: return makeString(width, ' ', style, ' ', color);
    }

    ASSERT_NOT_REACHED();
    return String();
}

String ShorthandSerializer::serializeBorderImage() const
{
    auto isLength = [](const CSS::BorderImageWidth::Value& value) {
        return value.isLength();
    };

    ASSERT(length() == 5);
    StringBuilder result;
    bool omittedSlice = false;
    bool omittedWidth = false;
    auto separator = ""_s;
    for (auto longhand : longhands()) {
        if (isInitialValue(longhand)) {
            if (longhand.property == CSSPropertyID::BorderImageSlice)
                omittedSlice = true;
            else if (longhand.property == CSSPropertyID::BorderImageWidth)
                omittedWidth = true;
            continue;
        }
        if (omittedSlice && (longhand.property == CSSPropertyID::BorderImageWidth || longhand.property == CSSPropertyID::BorderImageOutset))
            return String();

        String valueText;

        // -webkit-border-image has a legacy behavior that makes fixed border slices also set the border widths.
        if (RefPtr width = dynamicDowncast<CSSBorderImageWidthValue>(longhand.value)) {
            auto& widths = width->widths();
            bool overridesBorderWidths = m_shorthand.id() == CSSPropertyID::WebkitBorderImage && widths.values.anyOf([&](auto& edge) { return isLength(edge); });
            if (overridesBorderWidths != widths.overridesBorderWidths())
                return String();
            valueText = CSS::serializationForCSS(m_serializationContext, widths.values);
        } else
            valueText = serializeValue(longhand);

        // Append separator and text.
        if (longhand.property == CSSPropertyID::BorderImageWidth)
            separator = " / "_s;
        else if (longhand.property == CSSPropertyID::BorderImageOutset)
            separator = omittedWidth ? " / / "_s : " / "_s;
        result.append(separator, valueText);
        separator = " "_s;
    }
    if (result.isEmpty())
        return nameString(CSSValueID::None);
    return result.toString();
}

String ShorthandSerializer::serializeMaskBorder() const
{
    ASSERT(length() == 5);
    StringBuilder result;
    bool omittedSlice = false;
    bool omittedWidth = false;
    auto separator = ""_s;
    for (auto longhand : longhands()) {
        if (isInitialValue(longhand)) {
            if (longhand.property == CSSPropertyID::MaskBorderSlice)
                omittedSlice = true;
            else if (longhand.property == CSSPropertyID::MaskBorderWidth)
                omittedWidth = true;
            continue;
        }
        if (omittedSlice && (longhand.property == CSSPropertyID::MaskBorderWidth || longhand.property == CSSPropertyID::MaskBorderOutset))
            return String();

        auto valueText = serializeValue(longhand);

        // Append separator and text.
        if (longhand.property == CSSPropertyID::MaskBorderWidth)
            separator = " / "_s;
        else if (longhand.property == CSSPropertyID::MaskBorderOutset)
            separator = omittedWidth ? " / / "_s : " / "_s;
        result.append(separator, valueText);
        separator = " "_s;
    }
    if (result.isEmpty())
        return nameString(CSSValueID::None);
    return result.toString();
}

String ShorthandSerializer::serializeBorderRadius() const
{
    ASSERT(length() == 4);
    std::array<RefPtr<const CSSValue>, 4> horizontalRadii;
    std::array<RefPtr<const CSSValue>, 4> verticalRadii;
    for (unsigned i = 0; i < 4; ++i) {
        Ref value = longhandValue(i);
        horizontalRadii[i] = value->first();
        verticalRadii[i] = value->second();
    }

    bool serializeBoth = false;
    for (unsigned i = 0; i < 4; ++i) {
        if (!protect(*horizontalRadii[i])->equals(protect(*verticalRadii[i]))) {
            serializeBoth = true;
            break;
        }
    }

    StringBuilder result;
    auto serializeRadii = [&](const std::array<RefPtr<const CSSValue>, 4>& r) {
        Ref r0 = *r[0];
        Ref r1 = *r[1];
        Ref r2 = *r[2];
        Ref r3 = *r[3];
        if (!r3->equals(r1))
            result.append(r0->cssText(m_serializationContext), ' ', r1->cssText(m_serializationContext), ' ', r2->cssText(m_serializationContext), ' ', r3->cssText(m_serializationContext));
        else if (!r2->equals(r0) || (m_shorthand.id() == CSSPropertyID::WebkitBorderRadius && !serializeBoth && !r1->equals(r0)))
            result.append(r0->cssText(m_serializationContext), ' ', r1->cssText(m_serializationContext), ' ', r2->cssText(m_serializationContext));
        else if (!r1->equals(r0))
            result.append(r0->cssText(m_serializationContext), ' ', r1->cssText(m_serializationContext));
        else
            result.append(r0->cssText(m_serializationContext));
    };
    serializeRadii(horizontalRadii);
    if (serializeBoth) {
        result.append(" / "_s);
        serializeRadii(verticalRadii);
    }
    return result.toString();
}

String ShorthandSerializer::serializeBorderRadiusSide() const
{
    ASSERT(length() == 2);
    std::array<RefPtr<const CSSValue>, 2> horizontalRadii;
    std::array<RefPtr<const CSSValue>, 2> verticalRadii;
    for (unsigned i = 0; i < 2; ++i) {
        Ref value = longhandValue(i);
        horizontalRadii[i] = value->first();
        verticalRadii[i] = value->second();
    }

    bool serializeBoth = false;
    for (unsigned i = 0; i < 2; ++i) {
        if (!protect(*horizontalRadii[i])->equals(protect(*verticalRadii[i]))) {
            serializeBoth = true;
            break;
        }
    }

    StringBuilder result;
    auto serializeRadii = [&](const std::array<RefPtr<const CSSValue>, 2>& r) {
        Ref r0 = *r[0];
        Ref r1 = *r[1];
        if (!r1->equals(r0))
            result.append(r0->cssText(m_serializationContext), ' ', r1->cssText(m_serializationContext));
        else
            result.append(r0->cssText(m_serializationContext));
    };
    serializeRadii(horizontalRadii);
    if (serializeBoth) {
        result.append(" / "_s);
        serializeRadii(verticalRadii);
    }
    return result.toString();
}

String ShorthandSerializer::serializeBreakInside() const
{
    auto keyword = longhandValueID(0);
    switch (keyword) {
    case CSSValueID::Auto:
    case CSSValueID::Avoid:
        return nameString(keyword);
    default:
        return String();
    }
}

String ShorthandSerializer::serializeColumnBreak() const
{
    switch (longhandValueID(0)) {
    case CSSValueID::Column:
        return nameString(CSSValueID::Always);
    case CSSValueID::AvoidColumn:
        return nameString(CSSValueID::Avoid);
    case CSSValueID::Auto:
        return nameString(CSSValueID::Auto);
    default:
        return String();
    }
}

NODELETE static std::optional<CSSValueID> fontWidthKeyword(double value)
{
    // If the numeric value does not fit in the fixed point FontSelectionValue, don't convert it to a keyword even if it rounds to a keyword value.
    float valueAsFloat = value;
    FontSelectionValue valueAsFontSelectionValue { valueAsFloat };
    float valueAsFloatAfterRoundTrip = valueAsFontSelectionValue;
    if (value != valueAsFloatAfterRoundTrip)
        return std::nullopt;
    return fontWidthKeyword(valueAsFontSelectionValue);
}

String ShorthandSerializer::serializeFont() const
{
    // If all properties are set to the same system font shorthand, serialize as that.
    // If some but not all properties are, the font shorthand can't represent that, serialize as empty string.
    std::optional<CSSValueID> specialKeyword;
    bool allSpecialKeywords = true;
    for (auto& longhandValue : longhandValues()) {
        auto keyword = valueID(&longhandValue);
        if (!CSSPropertyParserHelpers::isSystemFontShorthand(keyword))
            allSpecialKeywords = false;
        else {
            if (specialKeyword.value_or(keyword) != keyword)
                return String();
            specialKeyword = keyword;
        }
    }
    if (specialKeyword)
        return allSpecialKeywords ? nameString(*specialKeyword) : String();

    auto styleIndex = longhandIndex(0, CSSPropertyID::FontStyle);
    auto capsIndex = longhandIndex(1, CSSPropertyID::FontVariantCaps);
    auto weightIndex = longhandIndex(2, CSSPropertyID::FontWeight);
    auto widthIndex = longhandIndex(3, CSSPropertyID::FontWidth);
    auto sizeIndex = longhandIndex(4, CSSPropertyID::FontSize);
    auto lineHeightIndex = longhandIndex(5, CSSPropertyID::LineHeight);
    auto familyIndex = longhandIndex(6, CSSPropertyID::FontFamily);

    // Properties after font-family are reset but not represented by the shorthand.
    // If any is not the initial value, serialize as empty string.
    if (!subsequentLonghandsHaveInitialValues(familyIndex + 1))
        return String();

    // Only two values of variant-caps can be serialized in the font shorthand.
    // If the value is anything else, serialize as empty string.
    auto capsKeyword = longhandValueID(capsIndex);
    if (capsKeyword != CSSValueID::Normal && capsKeyword != CSSValueID::SmallCaps)
        return String();

    // Font width values can only be serialized in the font shorthand as keywords, since percentages are also valid font sizes.
    // If a font width percentage can be expressed as a keyword, then do that.
    auto widthKeyword = longhandValueID(widthIndex);
    if (widthKeyword == CSSValueID::Invalid) {
        Ref widthValue = downcast<CSSPrimitiveValue>(longhandValue(widthIndex));
        auto keyword = WTF::switchOn(widthValue.get(),
            [](const CSSPrimitiveValue::Calc&) -> std::optional<CSSValueID> {
                return std::nullopt;
            },
            [](const CSSPrimitiveValue::Raw& raw) -> std::optional<CSSValueID> {
                if (raw.unit != CSSUnitType::Percentage)
                    return std::nullopt;
                return fontWidthKeyword(raw.value);
            }
        );
        if (!keyword)
            return String();
        widthKeyword = *keyword;
    }

    bool includeStyle = !isLonghandInitialValue(styleIndex);
    bool includeCaps = capsKeyword != CSSValueID::Normal;
    bool includeWeight = !isLonghandInitialValue(weightIndex);
    bool includeWidth = widthKeyword != CSSValueID::Normal;
    bool includeLineHeight = !isLonghandInitialValue(lineHeightIndex);

    auto style = includeStyle ? serializeLonghandValue(styleIndex) : String();
    auto capsSeparator = includeCaps && includeStyle ? " "_s : ""_s;
    auto caps = includeCaps ? nameLiteral(capsKeyword) : ""_s;
    auto weightSeparator = includeWeight && (includeStyle || includeCaps) ? " "_s : ""_s;
    auto weight = includeWeight ? serializeLonghandValue(weightIndex) : String();
    auto widthSeparator = includeWidth && (includeStyle || includeCaps || includeWeight) ? " "_s : ""_s;
    auto width = includeWidth ? nameLiteral(widthKeyword) : ""_s;
    auto sizeSeparator = includeStyle || includeCaps || includeWeight || includeWidth ? " "_s : ""_s;
    auto lineHeightSeparator = includeLineHeight ? " / "_s : ""_s;
    auto lineHeight = includeLineHeight ? serializeLonghandValue(lineHeightIndex) : String();

    return makeString(style,
        capsSeparator, caps,
        weightSeparator, weight,
        widthSeparator, width,
        sizeSeparator, serializeLonghandValue(sizeIndex),
        lineHeightSeparator, lineHeight,
        ' ', serializeLonghandValue(familyIndex));
}

String ShorthandSerializer::serializeFontSynthesis() const
{
    // font-synthesis: none | [ weight || style || small-caps ]
    ASSERT(length() == 3);

    unsigned bits = !isLonghandValueNone(longhandIndex(0, CSSPropertyID::FontSynthesisWeight)) << 2
        | !isLonghandValueNone(longhandIndex(1, CSSPropertyID::FontSynthesisStyle)) << 1
        | !isLonghandValueNone(longhandIndex(2, CSSPropertyID::FontSynthesisSmallCaps));

    switch (bits) {
    case 0b000: return nameString(CSSValueID::None);
    case 0b001: return nameString(CSSValueID::SmallCaps);
    case 0b010: return nameString(CSSValueID::Style);
    case 0b011: return "style small-caps"_s;
    case 0b100: return nameString(CSSValueID::Weight);
    case 0b101: return "weight small-caps"_s;
    case 0b110: return "weight style"_s;
    case 0b111: return "weight style small-caps"_s;
    }

    ASSERT_NOT_REACHED();
    return String();
}

String ShorthandSerializer::serializeFontVariant() const
{
    auto wasSetBySystemFontShorthand = [&](const Longhand& longhand) {
        return CSSPropertyParserHelpers::isSystemFontShorthand(valueID(longhand.value));
    };

    // font-variant cannot represent "font-variant-ligatures: none" alongside any other non-normal longhand.
    if (isLonghandValueNone(longhandIndex(0, CSSPropertyID::FontVariantLigatures))) {
        for (auto longhand : longhands()) {
            if (longhand.property != CSSPropertyID::FontVariantLigatures && !isInitialValue(longhand) && !wasSetBySystemFontShorthand(longhand))
                return String();
        }
    }

    // Per CSSOM §6.7.2, a shorthand serializes its longhand declarations. Longhands implicitly set
    // by a system font shorthand (e.g. `font: menu`) are not font-variant declarations, so skip their
    // sentinel values so explicitly-set ones surface
    // (e.g. `font: menu; font-variant-numeric: tabular-nums` serializes as `tabular-nums`).
    StringBuilder result;
    auto prefix = ""_s;
    bool allSystemFont = true;
    for (auto longhand : longhands()) {
        if (wasSetBySystemFontShorthand(longhand))
            continue;
        allSystemFont = false;
        if (!isInitialValue(longhand))
            result.append(std::exchange(prefix, " "_s), serializeValue(longhand));
    }
    if (allSystemFont)
        return String();
    return result.isEmpty() ? nameString(CSSValueID::Normal) : result.toString();
}

NODELETE static bool gridTemplateListIsNone(const CSSValue& value)
{
    if (auto* list = dynamicDowncast<CSSGridTemplateListValue>(value))
        return list->list().isNone();
    return isValueID(value, CSSValueID::None);
}

static bool gridTrackSizesIsAuto(const CSSValue& value)
{
    if (auto* trackSizes = dynamicDowncast<CSSGridTrackSizesValue>(value)) {
        if (trackSizes->list().isAuto())
            return true;
        if (trackSizes->list().size() != 1)
            return false;
        return trackSizes->list()[0].isAuto();
    }
    return isValueID(value, CSSValueID::Auto);
}

NODELETE static bool gridAutoFlowIsRow(CSSValue& value)
{
    if (auto* autoFlowValue = dynamicDowncast<CSSGridAutoFlowValue>(value))
        return autoFlowValue->autoFlow().isRow() && autoFlowValue->autoFlow().isSparse();

    // NOTE: Style::Extractor can create CSSValueList values for `grid-auto-flow`,
    // so we need to check that form as well.
    if (auto* valueList = dynamicDowncast<CSSValueList>(value)) {
        if (valueList->size() != 1)
             return false;
        auto* item = valueList->item(0);
        return item && isValueID(*item, CSSValueID::Row);
    }

    return isValueID(value, CSSValueID::Row);
}

NODELETE static bool gridAutoFlowContains(CSSValue& value, CSSValueID id)
{
    if (auto* autoFlowValue = dynamicDowncast<CSSGridAutoFlowValue>(value)) {
        switch (id) {
        case CSSValueID::Dense:
            return autoFlowValue->autoFlow().isDense();
        case CSSValueID::Column:
            return autoFlowValue->autoFlow().isColumn();
        case CSSValueID::Row:
            return autoFlowValue->autoFlow().isRow();
        default:
            return false;
        }
    }

    // NOTE: Style::Extractor can create CSSValueList values for `grid-auto-flow`,
    // so we need to check that form as well.
    if (auto* valueList = dynamicDowncast<CSSValueList>(value)) {
        for (auto& currentValue : *valueList) {
            if (isValueID(&currentValue, id))
                return true;
        }
        return false;
    }

    return isValueID(value, id);
}

String ShorthandSerializer::serializeGrid() const
{
    ASSERT(length() == 6);

    auto rowsIndex = longhandIndex(0, CSSPropertyID::GridTemplateRows);
    auto columnsIndex = longhandIndex(1, CSSPropertyID::GridTemplateColumns);
    auto areasIndex = longhandIndex(2, CSSPropertyID::GridTemplateAreas);
    auto autoFlowIndex = longhandIndex(3, CSSPropertyID::GridAutoFlow);
    auto autoRowsIndex = longhandIndex(4, CSSPropertyID::GridAutoRows);
    auto autoColumnsIndex = longhandIndex(5, CSSPropertyID::GridAutoColumns);

    Ref autoColumns = longhandValue(autoColumnsIndex);
    Ref autoRows = longhandValue(autoRowsIndex);
    Ref autoFlow = longhandValue(autoFlowIndex);

    if (gridTrackSizesIsAuto(autoColumns.get()) && gridTrackSizesIsAuto(autoRows.get()) && gridAutoFlowIsRow(autoFlow.get()))
        return serializeGridTemplate();

    if (!isLonghandValueNone(areasIndex))
        return String();

    Ref rows = longhandValue(rowsIndex);
    Ref columns = longhandValue(columnsIndex);

    bool autoFlowContainsDense = gridAutoFlowContains(autoFlow.get(), CSSValueID::Dense);
    auto dense = autoFlowContainsDense ? " dense"_s : ""_s;

    if (gridAutoFlowContains(autoFlow.get(), CSSValueID::Column)) {
        if (!gridTrackSizesIsAuto(autoRows.get()) || !gridTemplateListIsNone(columns.get()))
            return String();

        if (gridTrackSizesIsAuto(autoColumns.get()))
            return makeString(serializeLonghandValue(rowsIndex), " / auto-flow"_s, dense);
        return makeString(serializeLonghandValue(rowsIndex), " / auto-flow"_s, dense, ' ', serializeLonghandValue(autoColumnsIndex));
    }

    if (!gridAutoFlowContains(autoFlow.get(), CSSValueID::Row) && !autoFlowContainsDense)
        return String();
    if (!gridTrackSizesIsAuto(autoColumns.get()) || !gridTemplateListIsNone(rows.get()))
        return String();

    if (gridTrackSizesIsAuto(autoRows.get()))
        return makeString("auto-flow"_s, dense, " / "_s, serializeLonghandValue(columnsIndex));
    return makeString("auto-flow"_s, dense, ' ', serializeLonghandValue(autoRowsIndex), " / "_s, serializeLonghandValue(columnsIndex));
}

static bool canOmitTrailingGridAreaValue(CSSValue& value, CSSValue& trailing)
{
    if (RefPtr gridLineValue = dynamicDowncast<CSSGridLineValue>(value)) {
        if (RefPtr gridLineTrailing = dynamicDowncast<CSSGridLineValue>(trailing)) {
            if (auto customIdent = gridLineValue->line().customIdent()) {
                auto trailingCustomIdent = gridLineTrailing->line().customIdent();
                return trailingCustomIdent && *customIdent == *trailingCustomIdent;
            }
        }
    }
    if (RefPtr gridLineTrailing = dynamicDowncast<CSSGridLineValue>(trailing))
        return gridLineTrailing->line().isAuto();
    return isValueID(trailing, CSSValueID::Auto);
}

String ShorthandSerializer::serializeGridArea() const
{
    ASSERT(length() == 4);
    unsigned longhandsToSerialize = 4;
    if (canOmitTrailingGridAreaValue(protect(longhandValue(1)), protect(longhandValue(3)))) {
        --longhandsToSerialize;
        if (canOmitTrailingGridAreaValue(protect(longhandValue(0)), protect(longhandValue(2)))) {
            --longhandsToSerialize;
            if (canOmitTrailingGridAreaValue(protect(longhandValue(0)), protect(longhandValue(1))))
                --longhandsToSerialize;
        }
    }
    return serializeLonghands(longhandsToSerialize, " / "_s);
}

String ShorthandSerializer::serializeGridRowColumn() const
{
    ASSERT(length() == 2);
    return serializeLonghands(canOmitTrailingGridAreaValue(protect(longhandValue(0)), protect(longhandValue(1))) ? 1 : 2, " / "_s);
}

String ShorthandSerializer::serializeGridTemplate() const
{
    ASSERT(length() >= 3);

    auto rowsIndex = longhandIndex(0, CSSPropertyID::GridTemplateRows);
    auto columnsIndex = longhandIndex(1, CSSPropertyID::GridTemplateColumns);
    auto areasIndex = longhandIndex(2, CSSPropertyID::GridTemplateAreas);

    Ref rowsValue = longhandValue(rowsIndex);
    Ref columnsValue = longhandValue(columnsIndex);

    RefPtr areasValue = dynamicDowncast<CSSGridTemplateAreasValue>(longhandValue(areasIndex));
    if (!areasValue) {
        if (gridTemplateListIsNone(rowsValue) && gridTemplateListIsNone(columnsValue))
            return nameString(CSSValueID::None);
        return serializeLonghands(2, " / "_s);
    }

    // Depending on the values of grid-template-rows and grid-template-columns, we may not
    // be able to completely represent them in this version of the grid-template shorthand.
    // We need to make sure that those values map to a value the syntax supports
    auto isValidExplicitTrackList = [&](const CSSValue& value) {
        auto* templateList = dynamicDowncast<CSSGridTemplateListValue>(value);
        if (!templateList)
            return false;
        return WTF::switchOn(templateList->list(),
            [](CSS::Keyword::None) {
                return false;
            },
            [](const CSS::GridSubgrid&) {
                return false;
            },
            [&](const CSS::GridTrackList& trackList) {
                auto hasAtLeastOneTrackSize = false;
                for (auto& track : trackList.value) {
                    auto success = WTF::switchOn(track,
                        [&](const CSS::GridLineNames&) {
                            return true;
                        },
                        [&](const CSS::GridTrackSize&) {
                            hasAtLeastOneTrackSize = true;
                            return true;
                        },
                        [&](const CSS::GridTrackRepeatFunction&) {
                            return false;
                        }
                    );
                    if (!success)
                        return false;
                }
                return hasAtLeastOneTrackSize;
            }
        );
    };

    // Make sure the longhands can be expressed in this version of the shorthand.

    RefPtr rowsTemplateListValue = dynamicDowncast<CSSGridTemplateListValue>(rowsValue);
    if (!rowsTemplateListValue)
        return String();

    bool isColumnsNone = gridTemplateListIsNone(columnsValue);
    if (!isColumnsNone && !isValidExplicitTrackList(columnsValue))
        return String();

    StringBuilder result;
    unsigned row = 0;
    bool validForShorthand = WTF::switchOn(rowsTemplateListValue->list(),
        [&](const CSS::Keyword::None&) {
            return false;
        },
        [&](const CSS::GridSubgrid&) {
            return false;
        },
        [&](const CSS::GridTrackList& trackList) {
            for (auto& track : trackList.value) {
                if (!result.isEmpty())
                    result.append(' ');

                bool validForShorthand = WTF::switchOn(track,
                    [&](const CSS::GridLineNames& lineNames) {
                        CSS::serializationForCSS(result, m_serializationContext, lineNames);
                        return true;
                    },
                    [&](const CSS::GridTrackSize& trackSize) {
                        result.append('"', areasValue->stringForRow(row), '"');
                        row++;

                        if (!trackSize.isAuto()) {
                            result.append(' ');
                            CSS::serializationForCSS(result, m_serializationContext, trackSize);
                        }
                        return true;
                    },
                    [&](const CSS::GridTrackRepeatFunction&) {
                        return false;
                    }
                );
                if (!validForShorthand)
                    return false;
            }
            return true;
        }
    );
    if (!validForShorthand)
        return String();

    if (!isColumnsNone)
        result.append(" / "_s, serializeLonghandValue(columnsIndex));

    return result.toString();
}

String ShorthandSerializer::serializeOffset() const
{
    auto positionIndex = longhandIndex(0, CSSPropertyID::OffsetPosition);
    auto pathIndex = longhandIndex(1, CSSPropertyID::OffsetPath);
    auto distanceIndex = longhandIndex(2, CSSPropertyID::OffsetDistance);
    auto rotateIndex = longhandIndex(3, CSSPropertyID::OffsetRotate);
    auto anchorIndex = longhandIndex(4, CSSPropertyID::OffsetAnchor);

    bool includeDistance = !isLonghandInitialValue(distanceIndex);
    bool includeRotate = !isLonghandInitialValue(rotateIndex);
    bool includePath = includeDistance || includeRotate || !isLonghandInitialValue(pathIndex);
    bool includePosition = !includePath || !isLonghandInitialValue(positionIndex);
    bool includeAnchor = !isLonghandInitialValue(anchorIndex);

    if (!includeDistance && !includeRotate && !includeAnchor) {
        if (includePosition && includePath)
            return serializeLonghands(2);
        if (includePosition)
            return serializeLonghandValue(positionIndex);
        ASSERT(includePath);
        return serializeLonghandValue(pathIndex);
    }

    auto position = includePosition ? serializeLonghandValue(positionIndex) : String();
    auto pathSeparator = includePosition && includePath ? " "_s : ""_s;
    auto path = includePath ? serializeLonghandValue(pathIndex) : String();
    auto distanceSeparator = includeDistance ? " "_s : ""_s;
    auto distance = includeDistance ? serializeLonghandValue(distanceIndex) : String();
    auto rotateSeparator = includeRotate ? " "_s : ""_s;
    auto rotate = includeRotate ? serializeLonghandValue(rotateIndex) : String();
    auto anchorSeparator = includeAnchor ? " / "_s : ""_s;
    auto anchor = includeAnchor ? serializeLonghandValue(anchorIndex) : String();

    return makeString(position,
        pathSeparator, path,
        distanceSeparator, distance,
        rotateSeparator, rotate,
        anchorSeparator, anchor);
}

String ShorthandSerializer::serializePageBreak() const
{
    auto keyword = longhandValueID(0);
    switch (keyword) {
    case CSSValueID::Page:
        return nameString(CSSValueID::Always);
    case CSSValueID::Auto:
    case CSSValueID::Avoid:
    case CSSValueID::Left:
    case CSSValueID::Right:
        return nameString(keyword);
    default:
        return String();
    }
}

String ShorthandSerializer::serializePositionTry() const
{
    auto positionTryOrderIndex = longhandIndex(0, CSSPropertyID::PositionTryOrder);
    auto positionTryFallbacksIndex = longhandIndex(1, CSSPropertyID::PositionTryFallbacks);

    auto positionTryFallbacksSerialization = serializeLonghandValue(positionTryFallbacksIndex);
    if (isLonghandInitialValue(positionTryOrderIndex))
        return positionTryFallbacksSerialization;

    return makeString(serializeLonghandValue(positionTryOrderIndex), " "_s, positionTryFallbacksSerialization);
}

String ShorthandSerializer::serializeHyphenateLimitChars() const
{
    ASSERT(length() == 3);

    auto total = serializeLonghandValue(0);
    auto before = serializeLonghandValue(1);
    auto after = serializeLonghandValue(2);

    bool showAfter = after != before;
    bool showBefore = showAfter || !isLonghandValueID(1, CSSValueID::Auto);

    if (showAfter)
        return makeString(total, ' ', before, ' ', after);
    if (showBefore)
        return makeString(total, ' ', before);
    return total;
}

String ShorthandSerializer::serializeLineClamp() const
{
    auto isMaxLinesInitial = isLonghandInitialValue(0);
    auto isBlockEllipsisInitial = isLonghandInitialValue(1);
    auto isContinueInitial = isLonghandInitialValue(2);
    if (isMaxLinesInitial && isBlockEllipsisInitial && isContinueInitial)
        return nameString(CSSValueID::None);

    StringBuilder result;
    auto prefix = ""_s;
    result.append(std::exchange(prefix, " "_s), serializeLonghandValue(0));
    auto blockEllipsis = longhandValueID(1);
    if (blockEllipsis != CSSValueID::Ellipsis)
        result.append(std::exchange(prefix, " "_s), serializeLonghandValue(1));
    if (longhandValueID(2) == CSSValueID::WebkitLegacy)
        result.append(std::exchange(prefix, " "_s), serializeLonghandValue(2));
    return result.toString();
}

String ShorthandSerializer::serializeLegacyLineClamp() const
{
    auto isMaxLinesInitial = isLonghandInitialValue(0);
    auto isBlockEllipsisInitial = isLonghandInitialValue(1);
    if (isMaxLinesInitial && isBlockEllipsisInitial)
        return nameString(CSSValueID::None);

    return serializeLonghands(1);
}

String ShorthandSerializer::serializeTextBox() const
{
    auto textBoxTrim = longhandValueID(0);
    Ref textBoxEdge = longhandValue(longhandIndex(1, CSSPropertyID::TextBoxEdge));
    auto textBoxEdgeIsAuto = isValueID(textBoxEdge, CSSValueID::Auto);

    if (textBoxTrim == CSSValueID::None && textBoxEdgeIsAuto)
        return nameString(CSSValueID::Normal);

    if (textBoxEdgeIsAuto)
        return nameLiteral(textBoxTrim);

    if (textBoxTrim == CSSValueID::TrimBoth)
        return textBoxEdge->cssText(m_serializationContext);

    return makeString(nameLiteral(textBoxTrim), ' ', textBoxEdge->cssText(m_serializationContext));
}

String ShorthandSerializer::serializeTextWrap() const
{
    auto mode = longhandValueID(0);
    auto style = longhandValueID(1);

    if (style == CSSValueID::Auto)
        return nameString(mode);
    if (mode == CSSValueID::Wrap)
        return nameString(style);

    return makeString(nameLiteral(mode), ' ', nameLiteral(style));
}

String ShorthandSerializer::serializeSingleAnimationRange(const CSSValue& value, Style::SingleAnimationRangeType type, CSSValueID startValueID, CSSValueID initialEndValueID) const
{
    auto isDefault = [](const auto& primitiveValue, auto type) {
        if (!primitiveValue)
            return false;
        return WTF::switchOn(*primitiveValue,
            [](const CSSPrimitiveValue::Calc&) {
                return false;
            },
            [type](const CSSPrimitiveValue::Raw& raw) {
                if (raw.unit != CSSUnitType::Percentage)
                    return false;
                if (type == Style::SingleAnimationRangeType::Start)
                    return raw.value == 0;
                return raw.value == 100;
            }
        );
    };

    auto isRangeOffset = [](const auto& value) {
        return value.isLength() || value.isPercentage() || value.isCalculatedPercentageWithLength();
    };

    if (RefPtr pair = dynamicDowncast<CSSValuePair>(value)) {
        bool isSameNameAsStart = isValueID(pair->first(), startValueID);
        bool isStartValue = type == Style::SingleAnimationRangeType::Start;
        bool isDefaultValue = isDefault(dynamicDowncast<CSSPrimitiveValue>(pair->second()), type);
        if (isDefaultValue && (isStartValue || !isSameNameAsStart))
            return nameLiteral(valueID(pair->first()));
        return pair->cssText(m_serializationContext);
    }
    if (RefPtr primitiveValue = dynamicDowncast<CSSPrimitiveValue>(value)) {
        if (isRangeOffset(*primitiveValue))
            return primitiveValue->cssText(m_serializationContext);
    } else if (RefPtr keywordValue = dynamicDowncast<CSSKeywordValue>(value)) {
        // An end is only omitted if it is what an omitted end parses to: the <timeline-range-name> of the start
        // with its default offset if the start has one, the initial value of the end otherwise.
        auto impliedEndValueID = CSSPropertyParserHelpers::isTimelineRangeName(startValueID) ? startValueID : initialEndValueID;
        bool isStartValue = type == Style::SingleAnimationRangeType::Start;
        if (isStartValue || keywordValue->valueID() != impliedEndValueID)
            return nameLiteral(keywordValue->valueID());
    }
    return emptyString();
}

String ShorthandSerializer::serializeAnimationRangeItem(const CSSValue& start, const CSSValue& end, CSSPropertyID endProperty) const
{
    RefPtr startPair = dynamicDowncast<const CSSValuePair>(start);
    auto startID = startPair ? valueID(startPair->first()) : valueID(start);

    auto serializedStart = serializeSingleAnimationRange(start, Style::SingleAnimationRangeType::Start);
    auto serializedEnd = serializeSingleAnimationRange(end, Style::SingleAnimationRangeType::End, startID, initialValueIDForLonghand(endProperty));
    if (serializedEnd.isEmpty())
        return serializedStart;
    return makeString(serializedStart, ' ', serializedEnd);
}

String ShorthandSerializer::serializeAnimationRange() const
{
    StringBuilder builder;
    Ref startValue = longhandValue(0);
    Ref endValue = longhandValue(1);
    RefPtr startList = dynamicDowncast<CSSValueList>(startValue.ptr());
    RefPtr endList = dynamicDowncast<CSSValueList>(endValue.ptr());
    if (startList && endList) {
        if (startList->size() != endList->size())
            return emptyString();

        for (unsigned i = 0; i < startList->size(); i++) {
            builder.append(
                serializeAnimationRangeItem(protect(*startList->item(i)), protect(*endList->item(i)), longhandProperty(1)),
                (i < startList->size() - 1) ? ", "_s : emptyString()
            );
        }
        return builder.toString();
    }

    return serializeAnimationRangeItem(startValue.get(), endValue.get(), longhandProperty(1));
}

String ShorthandSerializer::serializeTimelineTrigger() const
{
    // Longhands, in order: name, source, activation range start and end, active range start and end.
    ASSERT(length() == 6);

    auto numberOfItems = [&](unsigned longhandIndex) -> unsigned {
        if (RefPtr valueList = dynamicDowncast<CSSValueList>(longhandValue(longhandIndex)))
            return valueList->length();
        return 1;
    };

    // There is no serialization that can round-trip if any longhand has a
    // different number of items than timeline-trigger-name.
    auto numberOfTriggers = numberOfItems(0);
    for (unsigned longhandIndex = 1; longhandIndex < length(); ++longhandIndex) {
        if (numberOfItems(longhandIndex) != numberOfTriggers)
            return String();
    }

    StringBuilder result;
    for (unsigned triggerIndex = 0; triggerIndex < numberOfTriggers; ++triggerIndex) {
        auto value = [&](unsigned longhandIndex) -> Ref<const CSSValue> {
            Ref value = longhandValue(longhandIndex);
            if (RefPtr valueList = dynamicDowncast<CSSValueList>(value.ptr()))
                return *valueList->item(triggerIndex);
            return value;
        };
        auto isInitial = [&](unsigned longhandIndex) {
            return isInitialValueForLonghand(longhandProperty(longhandIndex), value(longhandIndex));
        };

        Ref source = value(1);
        bool serializeSource = !isInitial(1);
        bool serializeActivationRange = !isInitial(2) || !isInitial(3);
        bool serializeActiveRange = !isInitial(4) || !isInitial(5);
        bool sourceCouldBeName = isValueID(source.get(), CSSValueID::None) || is<CSSCustomIdentValue>(source);
        bool serializeName = !isInitial(0) || (serializeSource && sourceCouldBeName) || (!serializeSource && !serializeActivationRange);

        Vector<String, 4> components;
        if (serializeName)
            components.append(WebCore::serializeLonghandValue(m_serializationContext, longhandProperty(0), value(0)));
        if (serializeSource)
            components.append(WebCore::serializeLonghandValue(m_serializationContext, longhandProperty(1), source));
        if (serializeActivationRange)
            components.append(serializeAnimationRangeItem(value(2), value(3), longhandProperty(3)));
        if (serializeActiveRange)
            components.append(makeString("/ "_s, serializeAnimationRangeItem(value(4), value(5), longhandProperty(5))));

        if (triggerIndex)
            result.append(", "_s);
        result.append(makeStringByJoining(borrow(components)->span(), " "_s));
    }
    return result.toString();
}

String ShorthandSerializer::serializeVerticalAlign() const
{
    // https://drafts.csswg.org/css-inline-3/#transverse-alignment
    auto baselineSource = longhandValueID(0);
    auto alignmentBaseline = longhandValueID(1);
    Ref baselineShift = longhandValue(2);

    // The legacy SVG values of the longhands are not allowed in the shorthand, so it can't represent them,
    // except for the legacy 'baseline' keyword of 'baseline-shift', which computes to its initial value of 0.
    switch (alignmentBaseline) {
    case CSSValueID::AfterEdge:
    case CSSValueID::TextAfterEdge:
    case CSSValueID::Hanging:
    case CSSValueID::BeforeEdge:
    case CSSValueID::TextBeforeEdge:
        return String();
    default:
        break;
    }

    bool hasInitialBaselineShift = [&] {
        if (isValueID(baselineShift, CSSValueID::Baseline))
            return true;
        RefPtr primitiveValue = dynamicDowncast<CSSPrimitiveValue>(baselineShift);
        return primitiveValue && primitiveValue->isLength() && primitiveValue->isZero().value_or(false);
    }();

    // Omit initial values, in the canonical order of the grammar.
    StringBuilder result;
    auto separator = ""_s;
    if (baselineSource != CSSValueID::Auto)
        result.append(std::exchange(separator, " "_s), nameLiteral(baselineSource));
    if (alignmentBaseline != CSSValueID::Baseline)
        result.append(std::exchange(separator, " "_s), nameLiteral(alignmentBaseline));
    if (!hasInitialBaselineShift)
        result.append(std::exchange(separator, " "_s), serializeLonghandValue(2));
    if (result.isEmpty())
        return nameString(CSSValueID::Baseline);
    return result.toString();
}

String ShorthandSerializer::serializeWhiteSpace() const
{
    auto whiteSpaceCollapse = longhandValueID(0);
    auto textWrapMode = longhandValueID(1);
    auto hasInitialWhiteSpaceTrim = isLonghandValueNone(2);

    if (hasInitialWhiteSpaceTrim) {
        // Convert to backwards-compatible keywords if possible.
        if (whiteSpaceCollapse == CSSValueID::Collapse && textWrapMode == CSSValueID::Wrap)
            return nameString(CSSValueID::Normal);
        if (whiteSpaceCollapse == CSSValueID::Preserve && textWrapMode == CSSValueID::Nowrap)
            return nameString(CSSValueID::Pre);
        if (whiteSpaceCollapse == CSSValueID::Preserve && textWrapMode == CSSValueID::Wrap)
            return nameString(CSSValueID::PreWrap);
        if (whiteSpaceCollapse == CSSValueID::PreserveBreaks && textWrapMode == CSSValueID::Wrap)
            return nameString(CSSValueID::PreLine);

        // Omit default longhand values.
        if (whiteSpaceCollapse == CSSValueID::Collapse)
            return nameString(textWrapMode);
        if (textWrapMode == CSSValueID::Wrap)
            return nameString(whiteSpaceCollapse);

        return makeString(nameLiteral(whiteSpaceCollapse), ' ', nameLiteral(textWrapMode));
    }

    // white-space-trim has a non-initial value, so the backwards-compatible keywords don't apply.
    // Omit default longhand values.
    if (whiteSpaceCollapse == CSSValueID::Collapse && textWrapMode == CSSValueID::Wrap)
        return serializeLonghandValue(2);
    if (whiteSpaceCollapse == CSSValueID::Collapse)
        return makeString(nameLiteral(textWrapMode), ' ', serializeLonghandValue(2));
    if (textWrapMode == CSSValueID::Wrap)
        return makeString(nameLiteral(whiteSpaceCollapse), ' ', serializeLonghandValue(2));

    return makeString(nameLiteral(whiteSpaceCollapse), ' ', nameLiteral(textWrapMode), ' ', serializeLonghandValue(2));
}

String serializeShorthandValue(const CSS::SerializationContext& context, const StyleProperties& properties, CSSPropertyID shorthand)
{
    return ShorthandSerializer(context, properties, shorthand).serialize();
}

String serializeShorthandValue(const CSS::SerializationContext& context, const Style::Extractor& extractor, CSSPropertyID shorthand)
{
    return ShorthandSerializer(context, extractor, shorthand).serialize();
}

}
