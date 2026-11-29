/*
 * Copyright (C) 2007-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2010, 2011 Google Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "EditingStyle.h"

#include "ApplyStyleCommand.h"
#include "ContainerNodeInlines.h"
#include "CSSColorValue.h"
#include "CSSComputedStyleDeclaration.h"
#include "CSSFontFamilyNameValue.h"
#include "CSSFontStyleWithAngleValue.h"
#include "CSSKeywordValueInlines.h"
#include "CSSParserIdioms.h"
#include "CSSPropertyParserConsumer+Font.h"
#include "CSSRuleList.h"
#include "CSSSerializationContext.h"
#include "CSSStyleRule.h"
#include "CSSValueList.h"
#include "CSSValuePool.h"
#include "ColorSerialization.h"
#include "EditingInlines.h"
#include "Editor.h"
#include "ElementInlines.h"
#include "FilterOperations.h"
#include "FrameDestructionObserverInlines.h"
#include "FontCache.h"
#include "FontCascade.h"
#include "HTMLFontElement.h"
#include "HTMLInterchange.h"
#include "HTMLNames.h"
#include "HTMLSpanElement.h"
#include "LocalFrameInlines.h"
#include "MutableStyleProperties.h"
#include "Node.h"
#include "NodeTraversal.h"
#include "QualifiedName.h"
#include "Range.h"
#include "RenderElement.h"
#include "Settings.h"
#include "SimpleRange.h"
#include "StyleAppleColorFilter.h"
#include "StyleColor.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleExtractor.h"
#include "StyleFontSizeFunctions.h"
#include "StyleFontWeight.h"
#include "StylePrimitiveNumericTypes+DeprecatedCSSValueConversion.h"
#include "StylePropertyShorthand.h"
#include "StyleResolveForFont.h"
#include "StyleResolver.h"
#include "StyleRule.h"
#include "StyledElement.h"
#include "VisibleUnits.h"
#include <array>
#include <wtf/Borrow.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/MakeString.h>

namespace WebCore {

// Editing style properties must be preserved during editing operation.
// e.g. when a user inserts a new paragraph, all properties listed here must be copied to the new paragraph.
static constexpr std::array editingProperties {
    CSSPropertyID::CaretColor,
    CSSPropertyID::Color,
    CSSPropertyID::FontFamily,
    CSSPropertyID::FontSize,
    CSSPropertyID::FontStyle,
    CSSPropertyID::FontVariantCaps,
    CSSPropertyID::FontWeight,
    CSSPropertyID::LetterSpacing,
    CSSPropertyID::Orphans,
    CSSPropertyID::TextAlign,
    CSSPropertyID::TextIndent,
    CSSPropertyID::TextTransform,
    CSSPropertyID::TextWrapMode,
    CSSPropertyID::WhiteSpaceCollapse,
    CSSPropertyID::WhiteSpaceTrim,
    CSSPropertyID::Widows,
    CSSPropertyID::WordSpacing,
#if ENABLE(CSS_TAP_HIGHLIGHT_COLOR)
    CSSPropertyID::WebkitTapHighlightColor,
#endif
    CSSPropertyID::WebkitTextDecorationsInEffect,
    CSSPropertyID::WebkitTextFillColor,
    CSSPropertyID::WebkitTextSizeAdjust,
    CSSPropertyID::WebkitTextStrokeColor,
    CSSPropertyID::WebkitTextStrokeWidth,

    // Non-inheritable properties
    CSSPropertyID::BackgroundColor,
    CSSPropertyID::TextDecorationLine,
    CSSPropertyID::TextDecorationThickness,
    CSSPropertyID::TextDecorationStyle,
    CSSPropertyID::TextDecorationColor
};

static constexpr std::array postLayoutEditingProperties {
    CSSPropertyID::FontWeight,
    CSSPropertyID::FontStyle,
    CSSPropertyID::WebkitTextDecorationsInEffect,
    CSSPropertyID::Direction,
    CSSPropertyID::TextAlign,
    CSSPropertyID::Color,
};

const unsigned numAllEditingProperties = std::size(editingProperties);
const unsigned numInheritableEditingProperties = numAllEditingProperties - 5;

enum class EditingPropertiesToInclude { OnlyInheritableEditingProperties, AllEditingProperties, PostLayoutProperties };
template <class StyleDeclarationType>
static Ref<MutableStyleProperties> copyEditingProperties(StyleDeclarationType* style, EditingPropertiesToInclude type)
{
    if (type == EditingPropertiesToInclude::AllEditingProperties)
        return style->copyProperties(editingProperties);
    if (type == EditingPropertiesToInclude::PostLayoutProperties)
        return style->copyProperties(postLayoutEditingProperties);
    return style->copyProperties(std::span { editingProperties }.first(numInheritableEditingProperties));
}

NODELETE static inline bool isEditingProperty(CSSPropertyID id)
{
    for (auto& editingProperty : editingProperties) {
        if (editingProperty == id)
            return true;
    }
    return false;
}

static Ref<MutableStyleProperties> copyPropertiesFromComputedStyle(Style::Extractor& computedStyle, EditingStyle::PropertiesToInclude propertiesToInclude)
{
    switch (propertiesToInclude) {
    case EditingStyle::PropertiesToInclude::OnlyEditingInheritableProperties:
        return copyEditingProperties(&computedStyle, EditingPropertiesToInclude::OnlyInheritableEditingProperties);
    case EditingStyle::PropertiesToInclude::EditingPropertiesInEffect:
        return copyEditingProperties(&computedStyle, EditingPropertiesToInclude::AllEditingProperties);
    case EditingStyle::PropertiesToInclude::PostLayoutProperties:
        return copyEditingProperties(&computedStyle, EditingPropertiesToInclude::PostLayoutProperties);
    case EditingStyle::PropertiesToInclude::AllProperties:
        break;
    }
    return computedStyle.copyProperties();
}

static Ref<MutableStyleProperties> copyPropertiesFromComputedStyle(Node* node, EditingStyle::PropertiesToInclude propertiesToInclude)
{
    Style::Extractor computedStyle(node);
    return copyPropertiesFromComputedStyle(computedStyle, propertiesToInclude);
}

static RefPtr<CSSValue> extractPropertyValue(const StyleProperties& style, CSSPropertyID propertyID)
{
    return style.getPropertyCSSValue(propertyID);
}

static RefPtr<CSSValue> extractPropertyValue(Style::Extractor& computedStyle, CSSPropertyID propertyID)
{
    return computedStyle.propertyValue(propertyID);
}

// This synthesizes CSSValueID::Bold and CSSValueID::Italic when appropriate, and never returns CSSValueID::Oblique.
template<typename T> CSSValueID identifierForStyleProperty(T& style, CSSPropertyID propertyID)
{
    RefPtr<CSSValue> value = extractPropertyValue(style, propertyID);
    if (RefPtr fontStyleValue = dynamicDowncast<CSSFontStyleWithAngleValue>(value.get())) {
        ASSERT(propertyID == CSSPropertyID::FontStyle);
        auto resolvedAngle = Style::fontStyleAngleFromCSSFontStyleWithAngleValueDeprecated(*fontStyleValue);
        if (!resolvedAngle)
            return CSSValueID::Normal;
        return *resolvedAngle >= italicThreshold() ? CSSValueID::Italic : CSSValueID::Normal;
    }
    if (RefPtr primitiveValue = dynamicDowncast<CSSPrimitiveValue>(value)) {
        if (propertyID == CSSPropertyID::FontWeight && primitiveValue->isNumber() && Style::deprecatedToStyleFromCSSValue<Style::FontWeight::Number>(*primitiveValue)->value >= boldThreshold())
            return CSSValueID::Bold;
    } else if (RefPtr keywordValue = dynamicDowncast<CSSKeywordValue>(value)) {
        auto identifier = keywordValue->valueID();
        if (identifier == CSSValueID::Oblique) {
            ASSERT(propertyID == CSSPropertyID::FontStyle);
            return CSSValueID::Italic;
        }
        return identifier;
    }
    return CSSValueID::Invalid;
}

template<typename T> Ref<MutableStyleProperties> getPropertiesNotIn(StyleProperties& styleWithRedundantProperties, T& baseStyle);
enum class LegacyFontSizeMode : bool { AlwaysUseLegacyFontSize, UseLegacyFontSizeOnlyIfPixelValuesMatch };
static int legacyFontSizeFromCSSValue(Document&, CSSValue&, bool shouldUseFixedFontDefaultSize, LegacyFontSizeMode);
static bool hasTransparentBackgroundColor(StyleProperties*);
static RefPtr<CSSValue> backgroundColorInEffect(Node*);

class HTMLElementEquivalent {
    WTF_MAKE_TZONE_ALLOCATED(HTMLElementEquivalent);
public:
    NODELETE HTMLElementEquivalent(CSSPropertyID, CSSValueID, const QualifiedName&);
    virtual ~HTMLElementEquivalent() = default;

    virtual bool matches(const Element& element) const { return !m_tagName || element.hasTagName(*m_tagName); }
    virtual bool hasAttribute() const { return false; }
    virtual bool propertyExistsInStyle(const Element&, const EditingStyle& style) const { return style.m_mutableStyle && protect(style.style())->getPropertyCSSValue(m_propertyID); }
    virtual bool valueIsPresentInStyle(Element&, const EditingStyle&) const;
    virtual void addToStyle(Element*, EditingStyle*) const;

protected:
    NODELETE HTMLElementEquivalent(CSSPropertyID);
    NODELETE HTMLElementEquivalent(CSSPropertyID, const QualifiedName&);
    const CSSPropertyID m_propertyID;
    const RefPtr<CSSKeywordValue> m_keywordValue;
    const QualifiedName* m_tagName { nullptr }; // We can store a pointer because HTML tag names are const global.
};

WTF_MAKE_TZONE_ALLOCATED_IMPL(HTMLElementEquivalent);

HTMLElementEquivalent::HTMLElementEquivalent(CSSPropertyID id)
    : m_propertyID(id)
{
}

HTMLElementEquivalent::HTMLElementEquivalent(CSSPropertyID id, const QualifiedName& tagName)
    : m_propertyID(id)
    , m_tagName(&tagName)
{
}

HTMLElementEquivalent::HTMLElementEquivalent(CSSPropertyID id, CSSValueID keywordValue, const QualifiedName& tagName)
    : m_propertyID(id)
    , m_keywordValue(CSSKeywordValue::create(keywordValue))
    , m_tagName(&tagName)
{
    ASSERT(keywordValue != CSSValueID::Invalid);
}

bool HTMLElementEquivalent::valueIsPresentInStyle(Element& element, const EditingStyle& style) const
{
    return matches(element) && protect(style.style())->propertyAsValueID(m_propertyID) == m_keywordValue->valueID();
}

void HTMLElementEquivalent::addToStyle(Element*, EditingStyle* style) const
{
    style->setProperty(m_propertyID, m_keywordValue->cssText(CSS::defaultSerializationContext()));
}

class HTMLTextDecorationEquivalent : public HTMLElementEquivalent {
public:
    HTMLTextDecorationEquivalent(CSSValueID primitiveValue, const QualifiedName& tagName)
        : HTMLElementEquivalent(CSSPropertyID::TextDecorationLine, primitiveValue, tagName)
        , m_isUnderline(primitiveValue == CSSValueID::Underline)
    {
    }

    bool propertyExistsInStyle(const Element&, const EditingStyle& style) const override
    {
        if (changeInStyle(style) != TextDecorationChange::None)
            return true;

        if (!style.m_mutableStyle)
            return false;

        Ref mutableStyle = *style.m_mutableStyle;
        return mutableStyle->getPropertyCSSValue(CSSPropertyID::WebkitTextDecorationsInEffect)
            || mutableStyle->getPropertyCSSValue(CSSPropertyID::TextDecorationLine);
    }

    bool valueIsPresentInStyle(Element& element, const EditingStyle& style) const override
    {
        if (!matches(element))
            return false;
        auto change = changeInStyle(style);
        if (change != TextDecorationChange::None)
            return change == TextDecorationChange::Add;
        RefPtr mutableStyle = style.style();
        RefPtr styleValue = mutableStyle->getPropertyCSSValue(CSSPropertyID::WebkitTextDecorationsInEffect);
        if (!styleValue)
            styleValue = mutableStyle->getPropertyCSSValue(CSSPropertyID::TextDecorationLine);
        if (!m_keywordValue)
            return false;
        RefPtr valueList = dynamicDowncast<CSSValueList>(WTF::move(styleValue));
        return valueList && valueList->hasValue(protect(*m_keywordValue));
    }

private:
    NODELETE TextDecorationChange changeInStyle(const EditingStyle& style) const
    {
        return m_isUnderline ? style.underlineChange() : style.strikeThroughChange();
    }

    bool m_isUnderline;
};

static bool fontWeightValueIsBold(CSSValue& fontWeight)
{
    if (RefPtr keywordValue = dynamicDowncast<CSSKeywordValue>(fontWeight))
        return keywordValue->valueID() == CSSValueID::Bold;

    RefPtr primitiveValue = dynamicDowncast<CSSPrimitiveValue>(fontWeight);
    if (!primitiveValue)
        return false;

    ASSERT(primitiveValue->isNumber());
    return Style::deprecatedToStyleFromCSSValue<Style::FontWeight::Number>(*primitiveValue)->value >= boldThreshold();
}

class HTMLFontWeightEquivalent : public HTMLElementEquivalent {
public:
    HTMLFontWeightEquivalent(const QualifiedName& tagName)
        : HTMLElementEquivalent(CSSPropertyID::FontWeight, CSSValueID::Bold, tagName)
    {
    }

private:
    bool valueIsPresentInStyle(Element& element, const EditingStyle& style) const
    {
        RefPtr<CSSValue> value = protect(style.style())->getPropertyCSSValue(m_propertyID);
        return matches(element) && value && fontWeightValueIsBold(*value);
    }
};

// The equivalents of <sub> and <sup>. With 'vertical-align' as the CSS Inline 3 shorthand, sub and super live
// in 'baseline-shift', and the shorthand is written so that the style comes out as 'vertical-align' in markup.
class HTMLVerticalAlignEquivalent final : public HTMLElementEquivalent {
public:
    HTMLVerticalAlignEquivalent(CSSValueID keywordValue, const QualifiedName& tagName)
        : HTMLElementEquivalent(CSSPropertyID::VerticalAlign, keywordValue, tagName)
    {
    }

private:
    static bool verticalAlignIsShorthand(const Element& element)
    {
        return protect(element.document())->settings().cssVerticalAlignShorthandEnabled();
    }

    bool propertyExistsInStyle(const Element& element, const EditingStyle& style) const override
    {
        if (verticalAlignIsShorthand(element)) [[unlikely]] {
            RefPtr mutableStyle = style.style();
            return mutableStyle && mutableStyle->getPropertyCSSValue(CSSPropertyID::BaselineShift);
        }
        return HTMLElementEquivalent::propertyExistsInStyle(element, style);
    }

    bool valueIsPresentInStyle(Element& element, const EditingStyle& style) const override
    {
        if (verticalAlignIsShorthand(element)) [[unlikely]]
            return matches(element) && protect(style.style())->propertyAsValueID(CSSPropertyID::BaselineShift) == m_keywordValue->valueID();
        return HTMLElementEquivalent::valueIsPresentInStyle(element, style);
    }

    void addToStyle(Element* element, EditingStyle* style) const override
    {
        if (element && verticalAlignIsShorthand(*element)) [[unlikely]] {
            style->setProperty(CSSPropertyID::InternalVerticalAlign, m_keywordValue->cssText(CSS::defaultSerializationContext()));
            return;
        }
        HTMLElementEquivalent::addToStyle(element, style);
    }
};

class HTMLAttributeEquivalent : public HTMLElementEquivalent {
public:
    NODELETE HTMLAttributeEquivalent(CSSPropertyID, const QualifiedName& tagName, const QualifiedName& attrName);
    NODELETE HTMLAttributeEquivalent(CSSPropertyID, const QualifiedName& attrName);

    bool matches(const Element& element) const override { return HTMLElementEquivalent::matches(element) && element.hasAttribute(m_attrName); }
    bool hasAttribute() const override { return true; }
    bool valueIsPresentInStyle(Element&, const EditingStyle&) const override;
    void addToStyle(Element*, EditingStyle*) const override;
    virtual RefPtr<CSSValue> attributeValueAsCSSValue(Element*) const;
    NODELETE inline const QualifiedName& attributeName() const { return m_attrName; }

protected:
    const QualifiedName& m_attrName; // We can store a reference because HTML attribute names are const global.
};

HTMLAttributeEquivalent::HTMLAttributeEquivalent(CSSPropertyID id, const QualifiedName& tagName, const QualifiedName& attrName)
    : HTMLElementEquivalent(id, tagName)
    , m_attrName(attrName)
{
}

HTMLAttributeEquivalent::HTMLAttributeEquivalent(CSSPropertyID id, const QualifiedName& attrName)
    : HTMLElementEquivalent(id)
    , m_attrName(attrName)
{
}

bool HTMLAttributeEquivalent::valueIsPresentInStyle(Element& element, const EditingStyle& style) const
{
    RefPtr<CSSValue> value = attributeValueAsCSSValue(&element);
    RefPtr<CSSValue> styleValue = protect(style.style())->getPropertyCSSValue(m_propertyID);
    
    return compareCSSValuePtr(value, styleValue);
}

void HTMLAttributeEquivalent::addToStyle(Element* element, EditingStyle* style) const
{
    if (RefPtr<CSSValue> value = attributeValueAsCSSValue(element))
        style->setProperty(m_propertyID, value->cssText(CSS::defaultSerializationContext()));
}

RefPtr<CSSValue> HTMLAttributeEquivalent::attributeValueAsCSSValue(Element* element) const
{
    ASSERT(element);
    const AtomString& value = element->getAttribute(m_attrName);
    if (value.isNull())
        return nullptr;
    
    RefPtr<MutableStyleProperties> dummyStyle;
    dummyStyle = MutableStyleProperties::create();
    dummyStyle->setProperty(m_propertyID, value);
    return dummyStyle->getPropertyCSSValue(m_propertyID);
}

class HTMLFontSizeEquivalent : public HTMLAttributeEquivalent {
public:
    NODELETE HTMLFontSizeEquivalent();

    RefPtr<CSSValue> attributeValueAsCSSValue(Element*) const override;
};

HTMLFontSizeEquivalent::HTMLFontSizeEquivalent()
    : HTMLAttributeEquivalent(CSSPropertyID::FontSize, HTMLNames::fontTag, HTMLNames::sizeAttr)
{
}

RefPtr<CSSValue> HTMLFontSizeEquivalent::attributeValueAsCSSValue(Element* element) const
{
    ASSERT(element);
    const AtomString& value = element->getAttribute(m_attrName);
    if (value.isNull())
        return nullptr;
    CSSValueID size;
    if (!HTMLFontElement::cssValueFromFontSizeNumber(value, size))
        return nullptr;
    return CSSKeywordValue::create(size);
}

static bool removeAll(CSSValueListBuilder& list, CSSValueID valueID)
{
    return list.removeAllMatching([&](auto& item) {
        return isValueID(item, valueID);
    });
}

static bool removeAll(CSSValueListBuilder& list, const CSSValue& value)
{
    return list.removeAllMatching([&](auto& item) {
        return value.equals(item);
    });
}

static bool contains(const CSSValueListBuilder& list, CSSValueID valueID)
{
    return list.containsIf([&](auto& item) {
        return isValueID(item, valueID);
    });
}

float EditingStyle::NoFontDelta = 0.0f;

EditingStyle::EditingStyle()
    : m_shouldUseFixedDefaultFontSize(false)
    , m_underlineChange(static_cast<unsigned>(TextDecorationChange::None))
    , m_strikeThroughChange(static_cast<unsigned>(TextDecorationChange::None))
{
}

EditingStyle::EditingStyle(Node* node, PropertiesToInclude propertiesToInclude)
    : EditingStyle()
{
    init(node, propertiesToInclude);
}

EditingStyle::EditingStyle(const Position& position, PropertiesToInclude propertiesToInclude)
    : EditingStyle()
{
    init(protect(position.deprecatedNode()).get(), propertiesToInclude);
}

EditingStyle::EditingStyle(const CSSStyleProperties* style)
    : EditingStyle()
{
    if (style)
        m_mutableStyle = style->copyProperties();
    extractFontSizeDelta();
}

EditingStyle::EditingStyle(const StyleProperties* style)
    : EditingStyle()
{
    if (style)
        m_mutableStyle = style->mutableCopy();
    extractFontSizeDelta();
}

EditingStyle::EditingStyle(CSSPropertyID propertyID, const String& value)
    : EditingStyle()
{
    setProperty(propertyID, value);
    extractFontSizeDelta();
}

EditingStyle::EditingStyle(CSSPropertyID propertyID, CSSValueID value)
    : EditingStyle()
{
    m_mutableStyle = MutableStyleProperties::create();
    protect(style())->setProperty(propertyID, value);
    extractFontSizeDelta();
}

EditingStyle::~EditingStyle() = default;

static Color cssValueToColor(CSSValue* value)
{
    if (!value)
        return Color::transparentBlack;

    auto color = CSSColorValue::absoluteColor(*value);
    if (!color.isValid())
        return Color::transparentBlack;
    return color;
}

template<typename T>
static inline Color textColorFromStyle(T& style)
{
    return cssValueToColor(extractPropertyValue(style, CSSPropertyID::Color).get());
}

template<typename T>
static inline Color caretColorFromStyle(T& style)
{
    return cssValueToColor(extractPropertyValue(style, CSSPropertyID::CaretColor).get());
}

template<typename T>
static inline Color backgroundColorFromStyle(T& style)
{
    return cssValueToColor(extractPropertyValue(style, CSSPropertyID::BackgroundColor).get());
}

static inline Color rgbaBackgroundColorInEffect(Node* node)
{
    return cssValueToColor(backgroundColorInEffect(node).get());
}

NODELETE static CSSValueID textAlignResolvingStartAndEnd(CSSValueID textAlign, CSSValueID direction)
{
    switch (textAlign) {
    case CSSValueID::Center:
    case CSSValueID::WebkitCenter:
        return CSSValueID::Center;
    case CSSValueID::Justify:
        return CSSValueID::Justify;
    case CSSValueID::Left:
    case CSSValueID::WebkitLeft:
        return CSSValueID::Left;
    case CSSValueID::Right:
    case CSSValueID::WebkitRight:
        return CSSValueID::Right;
    case CSSValueID::Start:
        return direction != CSSValueID::Rtl ? CSSValueID::Left : CSSValueID::Right;
    case CSSValueID::End:
        return direction == CSSValueID::Rtl ? CSSValueID::Right : CSSValueID::Left;
    default:
        return CSSValueID::Invalid;
    }
}

template<typename T>
static CSSValueID textAlignResolvingStartAndEnd(T& style)
{
    return textAlignResolvingStartAndEnd(identifierForStyleProperty(style, CSSPropertyID::TextAlign), identifierForStyleProperty(style, CSSPropertyID::Direction));
}

void EditingStyle::init(Node* initialNode, PropertiesToInclude propertiesToInclude)
{
    RefPtr node = initialNode;
    if (RefPtr tabSpan = parentTabSpanNode(node.get()))
        node = tabSpan->parentNode();
    else if (tabSpanNode(node.get()))
        node = node->parentNode();

    Style::Extractor computedStyleAtPosition(node.get());
    // FIXME: It's strange to not set background-color and text-decoration when propertiesToInclude is EditingPropertiesInEffect.
    // However editing/selection/contains-boundaries.html fails without this ternary.
    m_mutableStyle = copyPropertiesFromComputedStyle(computedStyleAtPosition,
        propertiesToInclude == PropertiesToInclude::EditingPropertiesInEffect ? PropertiesToInclude::OnlyEditingInheritableProperties : propertiesToInclude);

    RefPtr mutableStyle = style();
    if (propertiesToInclude == PropertiesToInclude::EditingPropertiesInEffect) {
        if (RefPtr value = backgroundColorInEffect(node.get()))
            mutableStyle->setProperty(CSSPropertyID::BackgroundColor, value->cssText(CSS::defaultSerializationContext()));
        if (RefPtr value = computedStyleAtPosition.propertyValue(CSSPropertyID::WebkitTextDecorationsInEffect)) {
            mutableStyle->setProperty(CSSPropertyID::TextDecorationLine, value->cssText(CSS::defaultSerializationContext()));
            mutableStyle->setProperty(CSSPropertyID::TextDecorationThickness, CSSValueID::Auto);
            mutableStyle->setProperty(CSSPropertyID::TextDecorationStyle, CSSValueID::Solid);
            mutableStyle->setProperty(CSSPropertyID::TextDecorationColor, CSSValueID::Currentcolor);
            mutableStyle->removeProperty(CSSPropertyID::WebkitTextDecorationsInEffect);
        }
    }

    if (node && node->computedStyle()) {
        bool shouldSetFontSize = false;
        {
            CheckedPtr renderStyle = node->computedStyle();
            removeTextFillAndStrokeColorsIfNeeded(renderStyle.get());
            shouldSetFontSize = renderStyle->fontDescription().keywordSize();
        }

        if (shouldSetFontSize) {
            if (auto cssValue = computedStyleAtPosition.getFontSizeCSSValuePreferringKeyword())
                mutableStyle->setProperty(CSSPropertyID::FontSize, cssValue->cssText(CSS::defaultSerializationContext()));
        }
    }

    m_shouldUseFixedDefaultFontSize = computedStyleAtPosition.useFixedFontDefaultSize();
    extractFontSizeDelta();
}

void EditingStyle::removeTextFillAndStrokeColorsIfNeeded(const Style::ComputedStyle* renderStyle)
{
    RefPtr mutableStyle = style();
    if (renderStyle->textFillColor().isCurrentColor())
        mutableStyle->removeProperty(CSSPropertyID::WebkitTextFillColor);
    if (renderStyle->textStrokeColor().isCurrentColor())
        mutableStyle->removeProperty(CSSPropertyID::WebkitTextStrokeColor);
}

void EditingStyle::setProperty(CSSPropertyID propertyID, const String& value, IsImportant important)
{
    if (!m_mutableStyle)
        m_mutableStyle = MutableStyleProperties::create();

    protect(style())->setProperty(propertyID, value, important);
}

void EditingStyle::extractFontSizeDelta()
{
    if (!m_mutableStyle)
        return;

    RefPtr mutableStyle = style();
    if (mutableStyle->getPropertyCSSValue(CSSPropertyID::FontSize)) {
        // Explicit font size overrides any delta.
        mutableStyle->removeProperty(CSSPropertyID::WebkitFontSizeDelta);
        return;
    }

    // Get the adjustment amount out of the style.
    RefPtr primitiveValue = dynamicDowncast<CSSPrimitiveValue>(mutableStyle->getPropertyCSSValue(CSSPropertyID::WebkitFontSizeDelta));
    if (!primitiveValue)
        return;

    // Only PX handled now. If we handle more types in the future, perhaps
    // a switch statement here would be more appropriate.
    if (!primitiveValue->isPx())
        return;

    m_fontSizeDelta = Style::deprecatedToStyleFromCSSValue<Style::Length<CSS::All, float>>(*primitiveValue)->resolveZoom(Style::ZoomFactor::none());
    mutableStyle->removeProperty(CSSPropertyID::WebkitFontSizeDelta);
}

bool EditingStyle::isEmpty() const
{
    return (!m_mutableStyle || m_mutableStyle->isEmpty()) && m_fontSizeDelta == NoFontDelta
        && underlineChange() == TextDecorationChange::None && strikeThroughChange() == TextDecorationChange::None;
}

Ref<MutableStyleProperties> EditingStyle::styleWithResolvedTextDecorations() const
{
    bool hasTextDecorationChanges = underlineChange() != TextDecorationChange::None || strikeThroughChange() != TextDecorationChange::None;
    if (m_mutableStyle && !hasTextDecorationChanges)
        return *m_mutableStyle;

    Ref<MutableStyleProperties> style = m_mutableStyle ? protect(this->style())->mutableCopy() : MutableStyleProperties::create();

    CSSValueListBuilder valueList;
    if (underlineChange() == TextDecorationChange::Add)
        valueList.append(CSSKeywordValue::create(CSSValueID::Underline));
    if (strikeThroughChange() == TextDecorationChange::Add)
        valueList.append(CSSKeywordValue::create(CSSValueID::LineThrough));
    if (valueList.isEmpty())
        style->removeProperty(CSSPropertyID::TextDecorationLine);
    else
        style->setProperty(CSSPropertyID::TextDecorationLine, CSSValueList::createSpaceSeparated(WTF::move(valueList)));

    style->setProperty(CSSPropertyID::TextDecorationThickness, CSSValueID::Auto);
    style->setProperty(CSSPropertyID::TextDecorationStyle, CSSValueID::Solid);
    style->setProperty(CSSPropertyID::TextDecorationColor, CSSValueID::Currentcolor);

    return style;
}

std::optional<WritingDirection> EditingStyle::textDirection() const
{
    if (!m_mutableStyle)
        return std::nullopt;

    RefPtr mutableStyle = style();
    auto unicodeBidi = mutableStyle->propertyAsValueID(CSSPropertyID::UnicodeBidi);

    if (unicodeBidi == CSSValueID::Embed) {
        auto direction = mutableStyle->propertyAsValueID(CSSPropertyID::Direction);
        if (!direction)
            return std::nullopt;

        return direction == CSSValueID::Ltr ? WritingDirection::LeftToRight : WritingDirection::RightToLeft;
    }

    if (unicodeBidi == CSSValueID::Normal)
        return WritingDirection::Natural;

    return std::nullopt;
}

void EditingStyle::setStyle(RefPtr<MutableStyleProperties>&& style)
{
    m_mutableStyle = WTF::move(style);
    // FIXME: We should be able to figure out whether or not font is fixed width for mutable style.
    // We need to check font-family is monospace as in FontDescription but we don't want to duplicate code here.
    m_shouldUseFixedDefaultFontSize = false;
    extractFontSizeDelta();
}

void EditingStyle::overrideWithStyle(const StyleProperties& style)
{
    return mergeStyle(&style, CSSPropertyOverrideMode::OverrideValues);
}

static void applyTextDecorationChangeToValueList(CSSValueListBuilder& valueList, TextDecorationChange change, Ref<CSSValue>&& valueMoveIn)
{
    Ref value = WTF::move(valueMoveIn);
    switch (change) {
    case TextDecorationChange::None:
        break;
    case TextDecorationChange::Add:
        valueList.append(WTF::move(value));
        break;
    case TextDecorationChange::Remove:
        removeAll(valueList, value);
        break;
    }
}

void EditingStyle::overrideTypingStyleAt(const EditingStyle& style, const Position& position)
{
    mergeStyle(protect(style.style()).get(), CSSPropertyOverrideMode::OverrideValues);

    m_fontSizeDelta += style.m_fontSizeDelta;

    prepareToApplyAt(position, EditingStyle::ShouldPreserveWritingDirection::Yes);

    auto underlineChange = style.underlineChange();
    auto strikeThroughChange = style.strikeThroughChange();
    if (underlineChange == TextDecorationChange::None && strikeThroughChange == TextDecorationChange::None)
        return;

    if (!m_mutableStyle)
        m_mutableStyle = MutableStyleProperties::create();

    RefPtr mutableStyle = m_mutableStyle;
    Ref underline = CSSKeywordValue::create(CSSValueID::Underline);
    Ref lineThrough = CSSKeywordValue::create(CSSValueID::LineThrough);
    RefPtr value = mutableStyle->getPropertyCSSValue(CSSPropertyID::WebkitTextDecorationsInEffect);
    CSSValueListBuilder valueList;
    if (RefPtr list = dynamicDowncast<CSSValueList>(value.get())) {
        valueList = list->copyValues();
        applyTextDecorationChangeToValueList(valueList, underlineChange, WTF::move(underline));
        applyTextDecorationChangeToValueList(valueList, strikeThroughChange, WTF::move(lineThrough));
    } else {
        if (underlineChange == TextDecorationChange::Add)
            valueList.append(WTF::move(underline));
        if (strikeThroughChange == TextDecorationChange::Add)
            valueList.append(WTF::move(lineThrough));
    }
    mutableStyle->setProperty(CSSPropertyID::WebkitTextDecorationsInEffect, CSSValueList::createSpaceSeparated(WTF::move(valueList)));
}

void EditingStyle::clear()
{
    m_mutableStyle = nullptr;
    m_shouldUseFixedDefaultFontSize = false;
    m_fontSizeDelta = NoFontDelta;
    setUnderlineChange(TextDecorationChange::None);
    setStrikeThroughChange(TextDecorationChange::None);
}

Ref<EditingStyle> EditingStyle::copy() const
{
    auto copy = EditingStyle::create();
    if (m_mutableStyle)
        copy->m_mutableStyle = protect(style())->mutableCopy();
    copy->m_shouldUseFixedDefaultFontSize = m_shouldUseFixedDefaultFontSize;
    copy->m_underlineChange = m_underlineChange;
    copy->m_strikeThroughChange = m_strikeThroughChange;
    copy->m_fontSizeDelta = m_fontSizeDelta;
    return copy;
}

// CSS properties that apply specially to block-level elements.
static constexpr auto blockProperties = WTF::toArray<CSSPropertyID>({
    CSSPropertyID::Orphans,
    CSSPropertyID::Overflow, // This can be also be applied to replaced elements
    CSSPropertyID::ColumnCount,
    CSSPropertyID::ColumnGap,
    CSSPropertyID::RowGap,
    CSSPropertyID::ColumnRuleColor,
    CSSPropertyID::ColumnRuleStyle,
    CSSPropertyID::ColumnRuleWidth,
    CSSPropertyID::WebkitColumnBreakBefore,
    CSSPropertyID::WebkitColumnBreakAfter,
    CSSPropertyID::WebkitColumnBreakInside,
    CSSPropertyID::ColumnWidth,
    CSSPropertyID::PageBreakAfter,
    CSSPropertyID::PageBreakBefore,
    CSSPropertyID::PageBreakInside,
    CSSPropertyID::TextAlign,
    CSSPropertyID::TextAlignLast,
    CSSPropertyID::TextJustify,
    CSSPropertyID::TextIndent,
    CSSPropertyID::Widows
});

Ref<EditingStyle> EditingStyle::extractAndRemoveBlockProperties()
{
    auto result = EditingStyle::create();
    if (m_mutableStyle) {
        RefPtr mutableStyle = style();
        result->m_mutableStyle = mutableStyle->copyProperties(blockProperties);
        mutableStyle->removeProperties(blockProperties);
    }
    return result;
}

Ref<EditingStyle> EditingStyle::extractAndRemoveTextDirection()
{
    auto textDirection = EditingStyle::create();
    textDirection->m_mutableStyle = MutableStyleProperties::create();
    RefPtr mutableStyleForTextDirection = textDirection->style();
    RefPtr mutableStyle = style();
    mutableStyleForTextDirection->setProperty(CSSPropertyID::UnicodeBidi, CSSValueID::Embed, mutableStyle->propertyIsImportant(CSSPropertyID::UnicodeBidi) ? IsImportant::Yes : IsImportant::No);
    mutableStyleForTextDirection->setProperty(CSSPropertyID::Direction, mutableStyle->getPropertyValue(CSSPropertyID::Direction),
        static_cast<IsImportant>(mutableStyle->propertyIsImportant(CSSPropertyID::Direction)));

    mutableStyle->removeProperty(CSSPropertyID::UnicodeBidi);
    mutableStyle->removeProperty(CSSPropertyID::Direction);

    return textDirection;
}

void EditingStyle::removeBlockProperties()
{
    if (!m_mutableStyle)
        return;

    protect(style())->removeProperties(blockProperties);
}

void EditingStyle::removeStyleAddedByNode(Node* node)
{
    if (!node || !node->parentNode())
        return;
    auto parentStyle = copyPropertiesFromComputedStyle(protect(node->parentNode()).get(), PropertiesToInclude::EditingPropertiesInEffect);
    auto nodeStyle = copyPropertiesFromComputedStyle(node, PropertiesToInclude::EditingPropertiesInEffect);
    removeEquivalentProperties(parentStyle.get());
    removeEquivalentProperties(nodeStyle.get());
}

void EditingStyle::removeStyleConflictingWithStyleOfNode(Node& node)
{
    if (!node.parentNode() || !m_mutableStyle)
        return;

    auto parentStyle = EditingStyle::create(protect(node.parentNode()).get(), PropertiesToInclude::EditingPropertiesInEffect);
    auto nodeStyle = EditingStyle::create(protect(node).ptr(), PropertiesToInclude::EditingPropertiesInEffect);
    if (RefPtr parentMutableStyle = parentStyle->style())
        nodeStyle->removeEquivalentProperties(*parentMutableStyle);

    RefPtr mutableStyle = style();
    for (auto property : *nodeStyle->style())
        mutableStyle->removeProperty(property.id());
}

void EditingStyle::collapseTextDecorationProperties()
{
    if (!m_mutableStyle)
        return;

    RefPtr mutableStyle = style();
    RefPtr<CSSValue> textDecorationsInEffect = mutableStyle->getPropertyCSSValue(CSSPropertyID::WebkitTextDecorationsInEffect);
    if (!textDecorationsInEffect)
        return;

    if (textDecorationsInEffect->isValueList()) {
        auto isImportant = mutableStyle->propertyIsImportant(CSSPropertyID::TextDecorationLine) ? IsImportant::Yes : IsImportant::No;
        mutableStyle->setProperty(CSSPropertyID::TextDecoration, textDecorationsInEffect->cssText(CSS::defaultSerializationContext()), isImportant);
    } else
        mutableStyle->removeProperty(CSSPropertyID::TextDecoration);
    mutableStyle->removeProperty(CSSPropertyID::WebkitTextDecorationsInEffect);
}

// CSS properties that create a visual difference only when applied to text.
static constexpr auto textOnlyProperties = WTF::toArray<CSSPropertyID>({
    CSSPropertyID::TextDecorationLine,
    CSSPropertyID::WebkitTextDecorationsInEffect,
    CSSPropertyID::FontStyle,
    CSSPropertyID::FontWeight,
    CSSPropertyID::Color,
});

TriState EditingStyle::triStateOfStyle(EditingStyle* style) const
{
    if (!style || !style->m_mutableStyle)
        return TriState::False;
    return triStateOfStyle(protect(*style->m_mutableStyle).get(), ShouldIgnoreTextOnlyProperties::No);
}

template<typename T>
TriState EditingStyle::triStateOfStyle(T& styleToCompare, ShouldIgnoreTextOnlyProperties shouldIgnoreTextOnlyProperties) const
{
    RefPtr mutableStyle = m_mutableStyle;
    if (!mutableStyle)
        return TriState::True;

    auto difference = getPropertiesNotIn(*mutableStyle, styleToCompare);

    if (shouldIgnoreTextOnlyProperties == ShouldIgnoreTextOnlyProperties::Yes)
        difference->removeProperties(textOnlyProperties);

    if (difference->isEmpty())
        return TriState::True;
    if (difference->propertyCount() == mutableStyle->propertyCount())
        return TriState::False;

    return TriState::Indeterminate;
}

TriState EditingStyle::triStateOfStyle(const VisibleSelection& selection) const
{
    if (!selection.isCaretOrRange())
        return TriState::False;

    if (selection.isCaret())
        return triStateOfStyle(EditingStyle::styleAtSelectionStart(selection).get());

    TriState state = TriState::False;
    bool nodeIsStart = true;
    for (RefPtr node = selection.start().deprecatedNode(); node; node = NodeTraversal::next(*node)) {
        if (node->renderer() && node->hasEditableStyle()) {
            Style::Extractor computedStyle(node.get());
            TriState nodeState = triStateOfStyle(computedStyle, node->isTextNode() ? EditingStyle::ShouldIgnoreTextOnlyProperties::No : EditingStyle::ShouldIgnoreTextOnlyProperties::Yes);
            if (nodeIsStart) {
                state = nodeState;
                nodeIsStart = false;
            } else if (state != nodeState && node->isTextNode()) {
                state = TriState::Indeterminate;
                break;
            }
        }

        if (node == selection.end().deprecatedNode())
            break;
    }

    return state;
}

static RefPtr<CSSValueList> textDecorationValueList(const StyleProperties& properties)
{
    return dynamicDowncast<CSSValueList>(properties.getPropertyCSSValue(CSSPropertyID::TextDecorationLine).get());
}

bool EditingStyle::conflictsWithInlineStyleOfElement(StyledElement& element, RefPtr<MutableStyleProperties>* newInlineStylePtr, EditingStyle* extractedStyle) const
{
    RefPtr inlineStyle = element.inlineStyle();
    if (!inlineStyle)
        return false;
    bool conflicts = false;
    RefPtr<MutableStyleProperties> newInlineStyle;
    if (newInlineStylePtr) {
        newInlineStyle = inlineStyle->mutableCopy();
        *newInlineStylePtr = newInlineStyle;
    }

    bool shouldRemoveUnderline = underlineChange() == TextDecorationChange::Remove;
    bool shouldRemoveStrikeThrough = strikeThroughChange() == TextDecorationChange::Remove;
    if (shouldRemoveUnderline || shouldRemoveStrikeThrough) {
        if (auto valueList = textDecorationValueList(*inlineStyle)) {
            auto newValueList = valueList->copyValues();
            CSSValueListBuilder extractedValueList;

            if (shouldRemoveUnderline && valueList->hasValue(CSSValueID::Underline)) {
                if (!newInlineStyle)
                    return true;
                removeAll(newValueList, CSSValueID::Underline);
                extractedValueList.append(CSSKeywordValue::create(CSSValueID::Underline));
            }

            if (shouldRemoveStrikeThrough && valueList->hasValue(CSSValueID::LineThrough)) {
                if (!newInlineStyle)
                    return true;
                removeAll(newValueList, CSSValueID::LineThrough);
                extractedValueList.append(CSSKeywordValue::create(CSSValueID::LineThrough));
            }

            if (!extractedValueList.isEmpty()) {
                conflicts = true;
                if (newValueList.isEmpty())
                    newInlineStyle->removeProperty(CSSPropertyID::TextDecoration);
                else {
                    newInlineStyle->setProperty(CSSPropertyID::TextDecorationThickness, CSSValueID::Auto);
                    newInlineStyle->setProperty(CSSPropertyID::TextDecorationStyle, CSSValueID::Solid);
                    newInlineStyle->setProperty(CSSPropertyID::TextDecorationColor, CSSValueID::Currentcolor);
                    newInlineStyle->setProperty(CSSPropertyID::TextDecorationLine, CSSValueList::createSpaceSeparated(WTF::move(newValueList))->cssText(CSS::defaultSerializationContext()));
                }
                if (extractedStyle) {
                    auto isImportant = inlineStyle->propertyIsImportant(CSSPropertyID::TextDecorationLine) ? IsImportant::Yes : IsImportant::No;
                    extractedStyle->setProperty(CSSPropertyID::TextDecoration, CSSValueList::createSpaceSeparated(extractedValueList)->cssText(CSS::defaultSerializationContext()), isImportant);
                }
            }
        }
    }

    if (!m_mutableStyle)
        return conflicts;

    for (auto property : *m_mutableStyle) {
        auto propertyID = property.id();

        // We don't override whitespace property of a tab span because that would collapse the tab into a space.
        if ((propertyID == CSSPropertyID::WhiteSpaceCollapse || propertyID == CSSPropertyID::TextWrapMode || propertyID == CSSPropertyID::WhiteSpaceTrim) && tabSpanNode(&element))
            continue;

        if (propertyID == CSSPropertyID::WebkitTextDecorationsInEffect && inlineStyle->getPropertyCSSValue(CSSPropertyID::TextDecorationLine)) {
            if (!newInlineStyle)
                return true;
            conflicts = true;
            newInlineStyle->removeProperty(CSSPropertyID::TextDecoration);
            if (extractedStyle) {
                auto isImportant = inlineStyle->propertyIsImportant(CSSPropertyID::TextDecorationLine) ? IsImportant::Yes : IsImportant::No;
                extractedStyle->setProperty(CSSPropertyID::TextDecoration, inlineStyle->getPropertyValue(CSSPropertyID::TextDecorationLine), isImportant);
            }
        }

        if (!inlineStyle->getPropertyCSSValue(propertyID))
            continue;

        if (propertyID == CSSPropertyID::UnicodeBidi && inlineStyle->getPropertyCSSValue(CSSPropertyID::Direction)) {
            if (!newInlineStyle)
                return true;
            conflicts = true;
            newInlineStyle->removeProperty(CSSPropertyID::Direction);
            if (extractedStyle) {
                auto isImportant = inlineStyle->propertyIsImportant(propertyID) ? IsImportant::Yes : IsImportant::No;
                extractedStyle->setProperty(propertyID, inlineStyle->getPropertyValue(propertyID), isImportant);
            }
        }

        if (!newInlineStyle)
            return true;

        conflicts = true;
        newInlineStyle->removeProperty(propertyID);
        if (extractedStyle) {
            // Copy the longhands of the CSS Inline 3 'vertical-align' shorthand with their shorthand metadata,
            // so that the extracted style still serializes them as 'vertical-align' rather than as lone longhands
            // like 'baseline-shift: super', which other engines ignore in markup.
            if (auto index = inlineStyle->findPropertyIndex(propertyID); index != -1 && inlineStyle->propertyAt(index).shorthandID() == CSSPropertyID::InternalVerticalAlign) [[unlikely]] {
                if (!extractedStyle->m_mutableStyle)
                    extractedStyle->m_mutableStyle = MutableStyleProperties::create();
                protect(extractedStyle->style())->setProperty(inlineStyle->propertyAt(index).toCSSProperty());
                continue;
            }
            auto isImportant = inlineStyle->propertyIsImportant(propertyID) ? IsImportant::Yes : IsImportant::No;
            extractedStyle->setProperty(propertyID, inlineStyle->getPropertyValue(propertyID), isImportant);
        }
    }

    return conflicts;
}

NODELETE static std::span<const HTMLElementEquivalent* const> htmlElementEquivalents()
{
    static const auto equivalents = WTF::toArray<const HTMLElementEquivalent*>({
        new HTMLFontWeightEquivalent(HTMLNames::bTag),
        new HTMLFontWeightEquivalent(HTMLNames::strongTag),

        new HTMLVerticalAlignEquivalent(CSSValueID::Sub, HTMLNames::subTag),
        new HTMLVerticalAlignEquivalent(CSSValueID::Super, HTMLNames::supTag),
        new HTMLElementEquivalent(CSSPropertyID::FontStyle, CSSValueID::Italic, HTMLNames::iTag),
        new HTMLElementEquivalent(CSSPropertyID::FontStyle, CSSValueID::Italic, HTMLNames::emTag),

        new HTMLTextDecorationEquivalent(CSSValueID::Underline, HTMLNames::uTag),
        new HTMLTextDecorationEquivalent(CSSValueID::LineThrough, HTMLNames::sTag),
        new HTMLTextDecorationEquivalent(CSSValueID::LineThrough, HTMLNames::strikeTag),
    });
    return equivalents;
}

bool EditingStyle::conflictsWithImplicitStyleOfElement(HTMLElement& element, EditingStyle* extractedStyle, ShouldExtractMatchingStyle shouldExtractMatchingStyle) const
{
    if (isEmpty())
        return false;

    for (auto& equivalent : htmlElementEquivalents()) {
        if (equivalent->matches(element) && equivalent->propertyExistsInStyle(element, *this)
            && (shouldExtractMatchingStyle == ShouldExtractMatchingStyle::Yes || !equivalent->valueIsPresentInStyle(element, *this))) {
            if (extractedStyle)
                equivalent->addToStyle(&element, extractedStyle);
            return true;
        }
    }
    return false;
}

NODELETE static std::span<const HTMLAttributeEquivalent* const> htmlAttributeEquivalents()
{
    static const auto equivalents = WTF::toArray<const HTMLAttributeEquivalent*>({
        // elementIsStyledSpanOrHTMLEquivalent depends on the fact each HTMLAttriuteEquivalent matches exactly one attribute
        // of exactly one element except dirAttr.
        new HTMLAttributeEquivalent(CSSPropertyID::Color, HTMLNames::fontTag, HTMLNames::colorAttr),
        new HTMLAttributeEquivalent(CSSPropertyID::FontFamily, HTMLNames::fontTag, HTMLNames::faceAttr),
        new HTMLFontSizeEquivalent,

        new HTMLAttributeEquivalent(CSSPropertyID::Direction, HTMLNames::dirAttr),
        new HTMLAttributeEquivalent(CSSPropertyID::UnicodeBidi, HTMLNames::dirAttr),
    });
    return equivalents;
}

bool EditingStyle::conflictsWithImplicitStyleOfAttributes(HTMLElement& element) const
{
    if (isEmpty())
        return false;

    for (auto& equivalent : htmlAttributeEquivalents()) {
        if (equivalent->matches(element) && equivalent->propertyExistsInStyle(element, *this) && !equivalent->valueIsPresentInStyle(element, *this))
            return true;
    }

    return false;
}

bool EditingStyle::extractConflictingImplicitStyleOfAttributes(HTMLElement& element, ShouldPreserveWritingDirection shouldPreserveWritingDirection,
    EditingStyle* extractedStyle, Vector<QualifiedName>& conflictingAttributes, ShouldExtractMatchingStyle shouldExtractMatchingStyle) const
{
    // HTMLAttributeEquivalent::addToStyle doesn't support unicode-bidi and direction properties
    ASSERT(!extractedStyle || shouldPreserveWritingDirection == ShouldPreserveWritingDirection::Yes);
    if (!m_mutableStyle)
        return false;

    bool removed = false;
    for (auto& equivalent : htmlAttributeEquivalents()) {
        // unicode-bidi and direction are pushed down separately so don't push down with other styles.
        if (shouldPreserveWritingDirection == ShouldPreserveWritingDirection::Yes && equivalent->attributeName() == HTMLNames::dirAttr)
            continue;

        if (!equivalent->matches(element) || !equivalent->propertyExistsInStyle(element, *this)
            || (shouldExtractMatchingStyle == ShouldExtractMatchingStyle::No && equivalent->valueIsPresentInStyle(element, *this)))
            continue;

        if (extractedStyle)
            equivalent->addToStyle(&element, extractedStyle);
        conflictingAttributes.append(equivalent->attributeName());
        removed = true;
    }

    return removed;
}

bool EditingStyle::styleIsPresentInComputedStyleOfNode(Node& node) const
{
    if (isEmpty())
        return true;
    Style::Extractor computedStyle(&node);

    bool shouldAddUnderline = underlineChange() == TextDecorationChange::Add;
    bool shouldAddLineThrough = strikeThroughChange() == TextDecorationChange::Add;
    if (shouldAddUnderline || shouldAddLineThrough) {
        bool hasUnderline = false;
        bool hasLineThrough = false;
        if (RefPtr value = computedStyle.propertyValue(CSSPropertyID::TextDecorationLine)) {
            if (auto* valueList = dynamicDowncast<CSSValueList>(*value)) {
                hasUnderline = valueList->hasValue(CSSValueID::Underline);
                hasLineThrough = valueList->hasValue(CSSValueID::LineThrough);
            }
        }
        if ((shouldAddUnderline && !hasUnderline) || (shouldAddLineThrough && !hasLineThrough))
            return false;
    }

    return !m_mutableStyle || getPropertiesNotIn(protect(*m_mutableStyle), computedStyle)->isEmpty();
}

bool EditingStyle::elementIsStyledSpanOrHTMLEquivalent(const HTMLElement& element)
{
    bool elementIsSpanOrElementEquivalent = false;
    if (element.hasTagName(HTMLNames::spanTag))
        elementIsSpanOrElementEquivalent = true;
    else {
        for (auto& equivalent : htmlElementEquivalents()) {
            if (equivalent->matches(element)) {
                elementIsSpanOrElementEquivalent = true;
                break;
            }
        }
    }

    if (!element.hasAttributes())
        return elementIsSpanOrElementEquivalent; // span, b, etc... without any attributes

    unsigned matchedAttributes = 0;
    for (auto& equivalent : htmlAttributeEquivalents()) {
        if (equivalent->matches(element) && equivalent->attributeName() != HTMLNames::dirAttr)
            matchedAttributes++;
    }

    if (!elementIsSpanOrElementEquivalent && !matchedAttributes)
        return false; // element is not a span, a html element equivalent, or font element.
    
    if (element.attributeWithoutSynchronization(HTMLNames::classAttr) == AppleStyleSpanClass)
        matchedAttributes++;

    if (element.hasAttribute(HTMLNames::styleAttr)) {
        if (const RefPtr style = element.inlineStyle()) {
            for (auto property : *style) {
                if (!isEditingProperty(property.id()))
                    return false;
            }
        }
        matchedAttributes++;
    }

    // font with color attribute, span with style attribute, etc...
    ASSERT(matchedAttributes <= element.attributeCount());
    return matchedAttributes >= element.attributeCount();
}

void EditingStyle::prepareToApplyAt(const Position& position, ShouldPreserveWritingDirection shouldPreserveWritingDirection)
{
    RefPtr mutableStyle = m_mutableStyle;
    if (!mutableStyle)
        return;

    // ReplaceSelectionCommand::handleStyleSpans() requires that this function only removes the editing style.
    // If this function was modified in the future to delete all redundant properties, then add a boolean value to indicate
    // which one of editingStyleAtPosition or computedStyle is called.
    auto editingStyleAtPosition = EditingStyle::create(position, PropertiesToInclude::EditingPropertiesInEffect);
    RefPtr styleAtPosition = editingStyleAtPosition->m_mutableStyle.get();

    std::optional<CSSValueID> unicodeBidi;
    std::optional<CSSValueID> direction;
    if (shouldPreserveWritingDirection == ShouldPreserveWritingDirection::Yes) {
        unicodeBidi = mutableStyle->propertyAsValueID(CSSPropertyID::UnicodeBidi);
        direction = mutableStyle->propertyAsValueID(CSSPropertyID::Direction);
    }

    removeEquivalentProperties(*styleAtPosition);

    if (textAlignResolvingStartAndEnd(*mutableStyle) == textAlignResolvingStartAndEnd(*styleAtPosition))
        mutableStyle->removeProperty(CSSPropertyID::TextAlign);

    if (equalIgnoringSemanticColor(textColorFromStyle(*mutableStyle), textColorFromStyle(*styleAtPosition)))
        mutableStyle->removeProperty(CSSPropertyID::Color);

    if (equalIgnoringSemanticColor(caretColorFromStyle(*mutableStyle), caretColorFromStyle(*styleAtPosition)))
        mutableStyle->removeProperty(CSSPropertyID::CaretColor);

    if (hasTransparentBackgroundColor(mutableStyle.get())
        || cssValueToColor(mutableStyle->getPropertyCSSValue(CSSPropertyID::BackgroundColor).get()) == rgbaBackgroundColorInEffect(protect(position.containerNode()).get()))
        mutableStyle->removeProperty(CSSPropertyID::BackgroundColor);

    if (unicodeBidi) {
        mutableStyle->setProperty(CSSPropertyID::UnicodeBidi, *unicodeBidi);
        if (direction)
            mutableStyle->setProperty(CSSPropertyID::Direction, *direction);
    }
}

void EditingStyle::mergeTypingStyle(Document& document)
{
    RefPtr<EditingStyle> typingStyle = document.frame()->selection().typingStyle();
    if (!typingStyle || typingStyle == this)
        return;

    mergeStyle(protect(typingStyle->style()).get(), CSSPropertyOverrideMode::OverrideValues);
}

void EditingStyle::mergeInlineStyleOfElement(StyledElement& element, CSSPropertyOverrideMode mode, PropertiesToInclude propertiesToInclude)
{
    RefPtr inlineStyle = element.inlineStyle();
    if (!inlineStyle)
        return;

    switch (propertiesToInclude) {
    case PropertiesToInclude::AllProperties:
        mergeStyle(inlineStyle.get(), mode);
        return;
    case PropertiesToInclude::OnlyEditingInheritableProperties:
        mergeStyle(copyEditingProperties(inlineStyle.get(), EditingPropertiesToInclude::OnlyInheritableEditingProperties).ptr(), mode);
        return;
    case PropertiesToInclude::EditingPropertiesInEffect:
        mergeStyle(copyEditingProperties(inlineStyle.get(), EditingPropertiesToInclude::AllEditingProperties).ptr(), mode);
        return;
    case PropertiesToInclude::PostLayoutProperties:
        mergeStyle(copyEditingProperties(inlineStyle.get(), EditingPropertiesToInclude::PostLayoutProperties).ptr(), mode);
        return;

    }
}

static inline bool elementMatchesAndPropertyIsNotInInlineStyleDecl(const HTMLElementEquivalent& equivalent, const StyledElement& element,
    EditingStyle::CSSPropertyOverrideMode mode, EditingStyle& style)
{
    if (!equivalent.matches(element))
        return false;
    if (mode != EditingStyle::CSSPropertyOverrideMode::OverrideValues && equivalent.propertyExistsInStyle(element, style))
        return false;

    return !element.inlineStyle() || !equivalent.propertyExistsInStyle(element, EditingStyle::create(protect(element.inlineStyle()).get()).get());
}

static RefPtr<MutableStyleProperties> extractEditingProperties(const StyleProperties* style, EditingStyle::PropertiesToInclude propertiesToInclude)
{
    if (!style)
        return nullptr;

    switch (propertiesToInclude) {
    case EditingStyle::PropertiesToInclude::OnlyEditingInheritableProperties:
        return copyEditingProperties(style, EditingPropertiesToInclude::OnlyInheritableEditingProperties);
    case EditingStyle::PropertiesToInclude::PostLayoutProperties:
        return copyEditingProperties(style, EditingPropertiesToInclude::PostLayoutProperties);
    case EditingStyle::PropertiesToInclude::AllProperties:
    case EditingStyle::PropertiesToInclude::EditingPropertiesInEffect:
        break;
    }
    return copyEditingProperties(style, EditingPropertiesToInclude::AllEditingProperties);
}

void EditingStyle::mergeInlineAndImplicitStyleOfElement(StyledElement& element, CSSPropertyOverrideMode mode, PropertiesToInclude propertiesToInclude, StandardFontFamilySerializationMode standardFontFamilySerializationMode)
{
    auto styleFromRules = EditingStyle::create();
    styleFromRules->mergeStyleFromRulesForSerialization(element, standardFontFamilySerializationMode);

    if (element.inlineStyle())
        protect(styleFromRules->style())->mergeAndOverrideOnConflict(*protect(element.inlineStyle()));

    styleFromRules->m_mutableStyle = extractEditingProperties(styleFromRules->m_mutableStyle.get(), propertiesToInclude);
    mergeStyle(styleFromRules->m_mutableStyle.get(), mode);

    for (auto& equivalent : htmlElementEquivalents()) {
        if (elementMatchesAndPropertyIsNotInInlineStyleDecl(*equivalent, element, mode, *this))
            equivalent->addToStyle(&element, this);
    }

    for (auto& equivalent : htmlAttributeEquivalents()) {
        if (equivalent->attributeName() == HTMLNames::dirAttr)
            continue; // We don't want to include directionality
        if (elementMatchesAndPropertyIsNotInInlineStyleDecl(*equivalent, element, mode, *this))
            equivalent->addToStyle(&element, this);
    }
}

Ref<EditingStyle> EditingStyle::wrappingStyleForSerialization(Node& context, bool shouldAnnotate, StandardFontFamilySerializationMode standardFontFamilySerializationMode)
{
    if (shouldAnnotate) {
        auto wrappingStyle = EditingStyle::create(&context, PropertiesToInclude::EditingPropertiesInEffect);

        // Styles that Mail blockquotes contribute should only be placed on the Mail blockquote,
        // to help us differentiate those styles from ones that the user has applied.
        // This helps us get the color of content pasted into blockquotes right.
        wrappingStyle->removeStyleAddedByNode(enclosingNodeOfType(firstPositionInOrBeforeNode(&context), isMailBlockquote, EditingBoundaryCrossingRule::CanCross).get());

        // Call collapseTextDecorationProperties first or otherwise it'll copy the value over from in-effect to text-decorations.
        wrappingStyle->collapseTextDecorationProperties();

        if (CheckedPtr contextStyle = context.computedStyle(); contextStyle && contextStyle->caretColor().isAuto()) {
            if (RefPtr wrappingMutableStyle = wrappingStyle->style())
                wrappingMutableStyle->removeProperty(CSSPropertyID::CaretColor);
        }

        return wrappingStyle;
    }

    auto wrappingStyle = EditingStyle::create();

    // When not annotating for interchange, we only preserve inline style declarations.
    for (RefPtr node = context; node && !node->isDocumentNode(); node = node->parentNode()) {
        if (auto* element = dynamicDowncast<StyledElement>(*node); element && !isMailBlockquote(*element))
            wrappingStyle->mergeInlineAndImplicitStyleOfElement(*element, CSSPropertyOverrideMode::DoNotOverrideValues, PropertiesToInclude::EditingPropertiesInEffect, standardFontFamilySerializationMode);
    }

    return wrappingStyle;
}


static void mergeTextDecorationValues(CSSValueListBuilder& mergedValue, const CSSValueList& valueToMerge)
{
    if (valueToMerge.hasValue(CSSValueID::Underline) && !contains(mergedValue, CSSValueID::Underline))
        mergedValue.append(CSSKeywordValue::create(CSSValueID::Underline));

    if (valueToMerge.hasValue(CSSValueID::LineThrough) && !contains(mergedValue, CSSValueID::LineThrough))
        mergedValue.append(CSSKeywordValue::create(CSSValueID::LineThrough));
}

void EditingStyle::mergeStyle(const StyleProperties* style, CSSPropertyOverrideMode mode)
{
    if (!style)
        return;

    if (!m_mutableStyle) {
        m_mutableStyle = style->mutableCopy();
        return;
    }

    RefPtr mutableStyle = this->style();
    for (auto property : *style) {
        auto value = mutableStyle->getPropertyCSSValue(property.id());

        // text decorations never override values.
        if ((property.id() == CSSPropertyID::TextDecorationLine || property.id() == CSSPropertyID::WebkitTextDecorationsInEffect) && value) {
            if (RefPtr propertyValueList = dynamicDowncast<CSSValueList>(*property.value())) {
                if (RefPtr valueList = dynamicDowncast<CSSValueList>(*value)) {
                    auto newValue = valueList->copyValues();
                    mergeTextDecorationValues(newValue, *propertyValueList);
                    auto isImportant = property.isImportant() ? IsImportant::Yes : IsImportant::No;
                    mutableStyle->setProperty(property.id(), CSSValueList::createSpaceSeparated(WTF::move(newValue))->cssText(CSS::defaultSerializationContext()), isImportant);
                    continue;
                }
                value = nullptr; // text-decoration: none is equivalent to not having the property.
            }
        }

        if (mode == CSSPropertyOverrideMode::OverrideValues || (mode == CSSPropertyOverrideMode::DoNotOverrideValues && !value)) {
            // Copy the longhands of the CSS Inline 3 'vertical-align' shorthand with their shorthand metadata,
            // so that the merged style still serializes them as 'vertical-align' rather than as lone longhands
            // like 'baseline-shift: sub', which other engines ignore in markup.
            if (property.shorthandID() == CSSPropertyID::InternalVerticalAlign) [[unlikely]] {
                mutableStyle->setProperty(property.toCSSProperty());
                continue;
            }
            mutableStyle->setProperty(property.id(), protect(*property.value()), property.isImportant() ? IsImportant::Yes : IsImportant::No);
        }
    }

    int oldFontSizeDelta = m_fontSizeDelta;
    extractFontSizeDelta();
    m_fontSizeDelta += oldFontSizeDelta;
}

static Ref<MutableStyleProperties> styleFromMatchedRulesForElement(Element& element, unsigned rulesToInclude)
{
    Ref style = MutableStyleProperties::create();

    if (!element.isConnected())
        return style;

    for (auto& matchedRule : protect(element.styleResolver())->styleRulesForElement(&element, rulesToInclude))
        style->mergeAndOverrideOnConflict(protect(matchedRule.rule->properties()));
    
    return style;
}

void EditingStyle::mergeStyleFromRules(StyledElement& element)
{
    auto styleFromMatchedRules = styleFromMatchedRulesForElement(element, Style::Resolver::AuthorCSSRules);
    // Styles from the inline style declaration, held in the variable "style", take precedence 
    // over those from matched rules.
    if (RefPtr mutableStyle = m_mutableStyle)
        styleFromMatchedRules->mergeAndOverrideOnConflict(*mutableStyle);

    clear();
    m_mutableStyle = WTF::move(styleFromMatchedRules);
}

static AtomString loneFontFamilyName(const CSSValue& value)
{
    if (RefPtr fontFamilyNameValue = dynamicDowncast<CSSFontFamilyNameValue>(value))
        return fontFamilyNameValue->fontFamilyName().value;
    RefPtr list = dynamicDowncast<CSSValueList>(value);
    if (!list || list->length() != 1)
        return nullAtom();
    RefPtr item = dynamicDowncast<CSSFontFamilyNameValue>(list->item(0));
    return item ? item->fontFamilyName().value : nullAtom();
}

void EditingStyle::mergeStyleFromRulesForSerialization(StyledElement& element, StandardFontFamilySerializationMode standardFontFamilySerializationMode)
{
    mergeStyleFromRules(element);

    // The property value, if it's a percentage, may not reflect the actual computed value.  
    // For example: style="height: 1%; overflow: visible;" in quirksmode
    // FIXME: There are others like this, see <rdar://problem/5195123> Slashdot copy/paste fidelity problem
    auto fromComputedStyle = MutableStyleProperties::create();
    Style::Extractor computedStyle(&element);
    RefPtr mutableStyle = style();
    bool shouldRemoveFontFamily = false;
    {
        for (auto property : *mutableStyle) {
            Ref value = *property.value();
            if (property.id() == CSSPropertyID::FontFamily) {
                auto familyName = loneFontFamilyName(value);
                if (FontCache::isSystemFontForbiddenForEditing(familyName)
                    || (standardFontFamilySerializationMode == StandardFontFamilySerializationMode::Strip && familyName == standardFamily))
                    shouldRemoveFontFamily = true;
                continue;
            }
            RefPtr primitiveValue = dynamicDowncast<CSSPrimitiveValue>(WTF::move(value));
            if (!primitiveValue)
                continue;
            if (primitiveValue->isPercentage()) {
                if (auto computedPropertyValue = computedStyle.propertyValue(property.id()))
                    fromComputedStyle->addParsedProperty(CSSProperty(property.id(), computedPropertyValue.releaseNonNull()));
            }
        }
    }
    if (shouldRemoveFontFamily) {
        mutableStyle->removeProperty(CSSPropertyID::FontFamily);
        fromComputedStyle->removeProperty(CSSPropertyID::FontFamily);
    }
    mutableStyle->mergeAndOverrideOnConflict(fromComputedStyle.get());
}

static void removePropertiesInStyle(MutableStyleProperties& styleToRemovePropertiesFrom, MutableStyleProperties& style)
{
    styleToRemovePropertiesFrom.removeProperties(map(style, [](auto property) {
        return property.id();
    }).span());
}

Ref<MutableStyleProperties> EditingStyle::removeInlineStyleRedundantDueToMatchedRules(StyledElement& element)
{
    auto styleFromMatchedRules = styleFromMatchedRulesForElement(element, Style::Resolver::AllButEmptyCSSRules);
    if (!styleFromMatchedRules->isEmpty())
        m_mutableStyle = getPropertiesNotIn(protect(*m_mutableStyle), styleFromMatchedRules.get());
    return styleFromMatchedRules;
}

void EditingStyle::removeStyleInContextNotOverridenByMatchedRules(StyledElement& element, Node* context, MutableStyleProperties& styleFromMatchedRules)
{
    auto computedStyle = EditingStyle::create(context, PropertiesToInclude::EditingPropertiesInEffect);
    if (RefPtr computedStyleMutableStyle = computedStyle->m_mutableStyle) {
        if (!computedStyleMutableStyle->getPropertyCSSValue(CSSPropertyID::BackgroundColor))
            computedStyleMutableStyle->setProperty(CSSPropertyID::BackgroundColor, CSSValueID::Transparent);

        // If white-space differs from context, do not remove white-space longhand values.
        // They are necessary for reconstructing the corresponding white-space shorthand value.
        Ref mutableStyle = *m_mutableStyle;
        auto matchesContext = [&](CSSPropertyID propertyID) {
            // Compare by value, not by identity: white-space-trim is a list value for anything but 'none'.
            return arePointingToEqualData(mutableStyle->getPropertyCSSValue(propertyID), computedStyleMutableStyle->getPropertyCSSValue(propertyID));
        };

        if (!matchesContext(CSSPropertyID::WhiteSpaceCollapse) || !matchesContext(CSSPropertyID::TextWrapMode) || !matchesContext(CSSPropertyID::WhiteSpaceTrim)) {
            computedStyleMutableStyle->removeProperty(CSSPropertyID::WhiteSpaceCollapse);
            computedStyleMutableStyle->removeProperty(CSSPropertyID::TextWrapMode);
            computedStyleMutableStyle->removeProperty(CSSPropertyID::WhiteSpaceTrim);
        }

        RefPtr<EditingStyle> computedStyleOfElement;
        auto replaceSpecifiedValueWithComputedValue = [&](const CSSPropertyID id) {
            if (mutableStyle->findPropertyIndex(id) == -1)
                return;
            if (!computedStyleOfElement)
                computedStyleOfElement = EditingStyle::create(&element, PropertiesToInclude::EditingPropertiesInEffect);

            if (!computedStyleOfElement->m_mutableStyle)
                return;

            auto computedValue = protect(computedStyleOfElement->style())->getPropertyValue(id);
            if (!computedValue)
                return;

            mutableStyle->setProperty(id, computedValue);

        };
        auto replaceSemanticColorWithComputedValue = [&](const CSSPropertyID id) {
            auto color = mutableStyle->propertyAsColor(id);
            if (!color || (color->isVisible() && !color->isSemantic()))
                return;
            replaceSpecifiedValueWithComputedValue(id);
        };

        // Replace semantic color identifiers like -apple-system-label with RGB values so that comparsions in getPropertiesNotIn below would work.
        replaceSemanticColorWithComputedValue(CSSPropertyID::Color);
        replaceSemanticColorWithComputedValue(CSSPropertyID::CaretColor);
        replaceSemanticColorWithComputedValue(CSSPropertyID::BackgroundColor);

        // This avoid us from comparing non-resolved css-wide keywords (like initial) to resolved values (like text-decoration-style: solid)
        // This will make sure getPropertiesNotIn below would work, just like the semantic example above.
        replaceSpecifiedValueWithComputedValue(CSSPropertyID::TextDecorationLine);
        replaceSpecifiedValueWithComputedValue(CSSPropertyID::TextDecorationThickness);
        replaceSpecifiedValueWithComputedValue(CSSPropertyID::TextDecorationStyle);
        replaceSpecifiedValueWithComputedValue(CSSPropertyID::TextDecorationColor);

        removePropertiesInStyle(*computedStyleMutableStyle, styleFromMatchedRules);
        m_mutableStyle = getPropertiesNotIn(mutableStyle, *computedStyleMutableStyle);
    }
}

void EditingStyle::removeDisplayPropertyFromSpanStyleIfRedundant(StyledElement& element, MutableStyleProperties& styleFromMatchedRules)
{
    // If this element is a span and has display: inline or float: none, remove them unless they are overridden by rules.
    // These rules are added by serialization code to wrap text nodes.
    if (!isStyleSpanOrSpanWithOnlyStyleAttribute(element))
        return;

    Ref mutableStyle = *m_mutableStyle;
    if (!styleFromMatchedRules.getPropertyCSSValue(CSSPropertyID::Display) && identifierForStyleProperty(mutableStyle, CSSPropertyID::Display) == CSSValueID::Inline)
        mutableStyle->removeProperty(CSSPropertyID::Display);
    if (!styleFromMatchedRules.getPropertyCSSValue(CSSPropertyID::Float) && identifierForStyleProperty(mutableStyle, CSSPropertyID::Float) == CSSValueID::None)
    mutableStyle->removeProperty(CSSPropertyID::Float);
}


void EditingStyle::removeStyleFromRulesAndContext(StyledElement& element, Node* context)
{
    if (!m_mutableStyle)
        return;

    auto styleFromMatchedRules = removeInlineStyleRedundantDueToMatchedRules(element);
    removeStyleInContextNotOverridenByMatchedRules(element, context, styleFromMatchedRules.get());
    removeDisplayPropertyFromSpanStyleIfRedundant(element, styleFromMatchedRules.get());

}

void EditingStyle::removePropertiesInElementDefaultStyle(Element& element)
{
    RefPtr mutableStyle = m_mutableStyle;
    if (!mutableStyle || mutableStyle->isEmpty())
        return;

    auto defaultStyle = styleFromMatchedRulesForElement(element, Style::Resolver::UAAndUserCSSRules);

    removePropertiesInStyle(*mutableStyle, defaultStyle.get());
}

template<typename T>
void EditingStyle::removeEquivalentProperties(T& style)
{
    Vector<CSSPropertyID> propertiesToRemove;
    HashSet<CSSPropertyID> alreadyHandled;
    RefPtr mutableStyle = this->style();
    for (auto property : *mutableStyle) {
        auto id = property.id();
        if (alreadyHandled.contains(id))
            continue;

        auto shorthandID = property.shorthandID();

        // The longhands of the CSS Inline 3 'vertical-align' shorthand are removed together or not at all, so
        // that a partially redundant set still serializes as 'vertical-align' rather than as lone longhands
        // like 'baseline-shift: sub', which other engines ignore in markup.
        if (shorthandID == CSSPropertyID::InternalVerticalAlign) {
            // Only if the shorthand still serializes; otherwise keep the longhands as they are.
            bool canRemoveAllLonghands = !mutableStyle->getPropertyValue(shorthandID).isEmpty();
            for (auto longhandID : shorthandForProperty(shorthandID)) {
                if (!canRemoveAllLonghands)
                    break;
                RefPtr longhandValue = mutableStyle->getPropertyCSSValue(longhandID);
                if (longhandValue && style.propertyMatches(longhandID, longhandValue.get()))
                    continue;
                // 'baseline-source' is only parsed when CSSBaselineSourceEnabled is enabled, so when the
                // base style does not vend it, its computed value is the initial 'auto'.
                canRemoveAllLonghands = longhandID == CSSPropertyID::BaselineSource && !extractPropertyValue(style, longhandID) && isValueID(longhandValue, CSSValueID::Auto);
            }
            for (auto longhandID : shorthandForProperty(shorthandID)) {
                if (canRemoveAllLonghands)
                    propertiesToRemove.append(longhandID);
                alreadyHandled.add(longhandID);
            }
            continue;
        }

        if (!style.propertyMatches(property.id(), protect(property.value())))
            continue;

        // Only the text-decoration longhands support serializing with the shorthand in all editing properties.
        if (shorthandID != CSSPropertyID::TextDecoration) {
            propertiesToRemove.append(property.id());
            continue;
        }

        // Do not remove equivalent properties when they share a shorthand with non-equivalent ones, and the removal would prevent them from being serialized with the shorthand.
        if (mutableStyle->getPropertyValue(shorthandID).isEmpty()) {
            propertiesToRemove.append(property.id());
            continue;
        }
        auto shorthand = shorthandForProperty(shorthandID);
        bool canRemoveAllLonghands = true;
        for (auto longhandID : shorthand) {
            if (id != longhandID && !style.propertyMatches(longhandID, mutableStyle->getPropertyCSSValue(longhandID).get())) {
                canRemoveAllLonghands = false;
                break;
            }
        }
        for (auto longhandID : shorthand) {
            if (canRemoveAllLonghands)
                propertiesToRemove.append(longhandID);
            alreadyHandled.add(longhandID);
        }
    }
    mutableStyle->removeProperties(borrow(propertiesToRemove)->span());
}

void EditingStyle::forceDisplayInline()
{
    if (!m_mutableStyle)
        m_mutableStyle = MutableStyleProperties::create();
    protect(style())->setProperty(CSSPropertyID::Display, CSSValueID::Inline, IsImportant::Yes);
}

void EditingStyle::addDisplayContents()
{
    if (!m_mutableStyle)
        m_mutableStyle = MutableStyleProperties::create();
    protect(style())->setProperty(CSSPropertyID::Display, CSSValueID::Contents);
}

bool EditingStyle::convertPositionStyle()
{
    if (!m_mutableStyle)
        return false;

    RefPtr mutableStyle = style();
    RefPtr sticky = CSSKeywordValue::create(CSSValueID::Sticky);
    if (mutableStyle->propertyMatches(CSSPropertyID::Position, sticky.get())) {
        mutableStyle->setProperty(CSSPropertyID::Position, CSSKeywordValue::create(CSSValueID::Static), mutableStyle->propertyIsImportant(CSSPropertyID::Position) ? IsImportant::Yes : IsImportant::No);
        return false;
    }
    RefPtr fixed = CSSKeywordValue::create(CSSValueID::Fixed);
    if (mutableStyle->propertyMatches(CSSPropertyID::Position, fixed.get())) {
        mutableStyle->setProperty(CSSPropertyID::Position, CSSKeywordValue::create(CSSValueID::Absolute), mutableStyle->propertyIsImportant(CSSPropertyID::Position) ? IsImportant::Yes : IsImportant::No);
        return true;
    }
    RefPtr absolute = CSSKeywordValue::create(CSSValueID::Absolute);
    if (mutableStyle->propertyMatches(CSSPropertyID::Position, absolute.get()))
        return true;
#if ENABLE(SPATIAL_PORTAL)
    RefPtr spatialAbsolute = CSSKeywordValue::create(CSSValueID::SpatialAbsolute);
    if (mutableStyle->propertyMatches(CSSPropertyID::Position, spatialAbsolute.get()))
        return true;
#endif
    return false;
}

bool EditingStyle::isFloating()
{
    RefPtr v = protect(style())->getPropertyCSSValue(CSSPropertyID::Float);
    RefPtr noneValue = CSSKeywordValue::create(CSSValueID::None);
    return v && !v->equals(*noneValue);
}

int EditingStyle::legacyFontSize(Document& document) const
{
    RefPtr cssValue = protect(style())->getPropertyCSSValue(CSSPropertyID::FontSize);
    if (!cssValue)
        return 0;
    return legacyFontSizeFromCSSValue(document, *cssValue, m_shouldUseFixedDefaultFontSize, LegacyFontSizeMode::AlwaysUseLegacyFontSize);
}

bool EditingStyle::hasStyle(CSSPropertyID propertyID, const String& value)
{
    return EditingStyle::create(propertyID, value)->triStateOfStyle(this) != TriState::False;
}

template<typename T>
static bool fontWeightIsBold(T& style)
{
    RefPtr<CSSValue> fontWeight = extractPropertyValue(style, CSSPropertyID::FontWeight);
    return fontWeight && fontWeightValueIsBold(*fontWeight);
}

bool EditingStyle::fontWeightIsBold()
{
    if (!m_mutableStyle)
        return false;

    return WebCore::fontWeightIsBold(protect(*m_mutableStyle).get());
}

bool EditingStyle::fontStyleIsItalic()
{
    if (!m_mutableStyle)
        return false;
    RefPtr fontStyle = extractPropertyValue(protect(*m_mutableStyle), CSSPropertyID::FontStyle);
    if (!fontStyle)
        return false;

    RefPtr keywordValue = dynamicDowncast<CSSKeywordValue>(*fontStyle);
    auto keyword = keywordValue ? keywordValue->valueID() : CSSValueID::Oblique;
    return keyword == CSSValueID::Oblique || keyword == CSSValueID::Italic;
}

bool EditingStyle::webkitTextDecorationsInEffectIsUnderline()
{
    if (!m_mutableStyle)
        return false;
    RefPtr textDecorations = dynamicDowncast<CSSValueList>(extractPropertyValue(protect(*m_mutableStyle), CSSPropertyID::WebkitTextDecorationsInEffect));
    if (!textDecorations)
        return false;
    return textDecorations->hasValue(CSSValueID::Underline);
}

RefPtr<EditingStyle> EditingStyle::styleAtSelectionStart(const VisibleSelection& selection, bool shouldUseBackgroundColorInEffect, PropertiesToInclude propertiesToInclude)
{
    if (selection.isNone())
        return nullptr;

    Position position = adjustedSelectionStartForStyleComputation(selection);

    // If the pos is at the end of a text node, then this node is not fully selected. 
    // Move it to the next deep equivalent position to avoid removing the style from this node. 
    // e.g. if pos was at Position("hello", 5) in <b>hello<div>world</div></b>, we want Position("world", 0) instead. 
    // We only do this for range because caret at Position("hello", 5) in <b>hello</b>world should give you font-weight: bold. 
    if (RefPtr text = dynamicDowncast<Text>(position.containerNode()); text && selection.isRange() && static_cast<unsigned>(position.computeOffsetInContainerNode()) == text->length())
        position = nextVisuallyDistinctCandidate(position);

    RefPtr element = position.anchorElementAncestor();
    if (!element)
        return nullptr;

    Ref style = EditingStyle::create(element.get(), propertiesToInclude);
    style->mergeTypingStyle(protect(element->document()));

    // If background color is transparent, traverse parent nodes until we hit a different value or document root
    // Also, if the selection is a range, ignore the background color at the start of selection,
    // and find the background color of the common ancestor.
    if (shouldUseBackgroundColorInEffect && (selection.isRange() || hasTransparentBackgroundColor(protect(style->style()).get()))) {
        if (auto range = selection.toNormalizedRange()) {
            if (RefPtr value = backgroundColorInEffect(protect(commonInclusiveAncestor<ComposedTree>(*range))))
                style->setProperty(CSSPropertyID::BackgroundColor, value->cssText(CSS::defaultSerializationContext()));
        }
    }

    return style;
}

WritingDirection EditingStyle::textDirectionForSelection(const VisibleSelection& selection, EditingStyle* typingStyle, bool& hasNestedOrMultipleEmbeddings)
{
    hasNestedOrMultipleEmbeddings = true;

    if (selection.isNone())
        return WritingDirection::Natural;

    Position position = selection.start().downstream();

    RefPtr node = position.deprecatedNode();
    if (!node)
        return WritingDirection::Natural;

    Position end;
    if (selection.isRange()) {
        end = selection.end().upstream();
        for (Ref intersectingNode : intersectingNodes(*makeSimpleRange(position, end))) {
            if (!intersectingNode->isStyledElement())
                continue;
            auto value = valueID(Style::Extractor(intersectingNode.ptr()).propertyValue(CSSPropertyID::UnicodeBidi).get());
            if (value == CSSValueID::Embed || value == CSSValueID::BidiOverride)
                return WritingDirection::Natural;
        }
    }

    if (selection.isCaret()) {
        if (typingStyle) {
            if (auto direction = typingStyle->textDirection()) {
                hasNestedOrMultipleEmbeddings = false;
                return *direction;
            }
        }
        node = selection.visibleStart().deepEquivalent().deprecatedNode();
    }

    // The selection is either a caret with no typing attributes or a range in which no embedding is added, so just use the start position
    // to decide.
    RefPtr block = enclosingBlock(node.get());
    auto foundDirection = WritingDirection::Natural;

    for (; node != block; node = node->parentNode()) {
        if (!node->isStyledElement())
            continue;

        Style::Extractor computedStyle(node.get());
        RefPtr unicodeBidi = dynamicDowncast<CSSKeywordValue>(computedStyle.propertyValue(CSSPropertyID::UnicodeBidi));
        if (!unicodeBidi)
            continue;

        auto unicodeBidiValue = unicodeBidi->valueID();
        if (unicodeBidiValue == CSSValueID::Normal)
            continue;

        if (unicodeBidiValue == CSSValueID::BidiOverride)
            return WritingDirection::Natural;

        ASSERT(isEmbedOrIsolate(unicodeBidiValue));
        RefPtr direction = dynamicDowncast<CSSKeywordValue>(computedStyle.propertyValue(CSSPropertyID::Direction));
        if (!direction)
            continue;

        auto directionValue = direction->valueID();
        if (directionValue != CSSValueID::Ltr && directionValue != CSSValueID::Rtl)
            continue;

        if (foundDirection != WritingDirection::Natural)
            return WritingDirection::Natural;

        // In the range case, make sure that the embedding element persists until the end of the range.
        if (selection.isRange() && !end.deprecatedNode()->isDescendantOf(*node))
            return WritingDirection::Natural;
        
        foundDirection = directionValue == CSSValueID::Ltr ? WritingDirection::LeftToRight : WritingDirection::RightToLeft;
    }
    hasNestedOrMultipleEmbeddings = false;
    return foundDirection;
}

Ref<EditingStyle> EditingStyle::inverseTransformColorIfNeeded(Element& element)
{
    CheckedPtr renderer = element.renderer();
    if (!m_mutableStyle || !renderer || renderer->style().appleColorFilter().isNone())
        return *this;

    auto colorForPropertyIfInvertible = [&](CSSPropertyID id) -> std::optional<Color> {
        auto color = protect(style())->propertyAsColor(id);
        if (!color || !color->isVisible() || color->isSemantic())
            return std::nullopt;
        return color;
    };

    auto color = colorForPropertyIfInvertible(CSSPropertyID::Color);
    auto caretColor = colorForPropertyIfInvertible(CSSPropertyID::CaretColor);
    auto backgroundColor = colorForPropertyIfInvertible(CSSPropertyID::BackgroundColor);
    if (!color && !caretColor && !backgroundColor)
        return *this;

    auto styleWithInvertedColors = copy();
    ASSERT(styleWithInvertedColors->m_mutableStyle);

    const auto& colorFilter = renderer->style().appleColorFilter();
    auto invertedColor = [&](CSSPropertyID propertyID) {
        Color newColor = cssValueToColor(extractPropertyValue(protect(*m_mutableStyle), propertyID).get());
        colorFilter.inverseTransformColor(newColor);
        protect(styleWithInvertedColors->style())->setProperty(propertyID, serializationForCSS(newColor));
    };

    if (color)
        invertedColor(CSSPropertyID::Color);

    if (caretColor)
        invertedColor(CSSPropertyID::CaretColor);

    if (backgroundColor)
        invertedColor(CSSPropertyID::BackgroundColor);

    return styleWithInvertedColors;
}

static void reconcileTextDecorationProperties(MutableStyleProperties& style)
{    
    auto textDecorationsInEffect = style.getPropertyCSSValue(CSSPropertyID::WebkitTextDecorationsInEffect);
    auto textDecoration = style.getPropertyCSSValue(CSSPropertyID::TextDecorationLine);
    // We shouldn't have both text-decoration and -webkit-text-decorations-in-effect because that wouldn't make sense.
    ASSERT(!textDecorationsInEffect || !textDecoration);
    if (textDecorationsInEffect) {
        style.setProperty(CSSPropertyID::TextDecoration, textDecorationsInEffect->cssText(CSS::defaultSerializationContext()));
        style.removeProperty(CSSPropertyID::WebkitTextDecorationsInEffect);
        textDecoration = textDecorationsInEffect;
    }

    // If text-decoration is set to "none", remove the property because we don't want to add redundant "text-decoration: none".
    if (textDecoration && !textDecoration->isValueList())
        style.removeProperty(CSSPropertyID::TextDecoration);
}

StyleChange::StyleChange(EditingStyle* style, const Position& position)
    : m_applyBold(false)
    , m_applyItalic(false)
    , m_applyUnderline(false)
    , m_applyLineThrough(false)
    , m_applySubscript(false)
    , m_applySuperscript(false)
{
    RefPtr document = position.deprecatedNode() ? &position.deprecatedNode()->document() : 0;
    if (!style || style->isEmpty() || !document || !document->frame())
        return;

    RefPtr node = position.containerNode();
    if (!node)
        return;

    Style::Extractor computedStyle(node.get());

    // FIXME: take care of background-color in effect
    Ref mutableStyle = style->style() ? getPropertiesNotIn(*protect(style->style()), computedStyle) : MutableStyleProperties::create();

    reconcileTextDecorationProperties(mutableStyle.get());
    bool shouldStyleWithCSS = document->editor().shouldStyleWithCSS();
    if (!shouldStyleWithCSS)
        extractTextStyles(*document, mutableStyle.get(), computedStyle.useFixedFontDefaultSize());

    bool shouldAddUnderline = style->underlineChange() == TextDecorationChange::Add;
    bool shouldAddStrikeThrough = style->strikeThroughChange() == TextDecorationChange::Add;
    if (shouldAddUnderline || shouldAddStrikeThrough) {
        RefPtr value = computedStyle.propertyValue(CSSPropertyID::WebkitTextDecorationsInEffect);
        if (!is<CSSValueList>(value))
            value = computedStyle.propertyValue(CSSPropertyID::TextDecorationLine);

        CSSValueListBuilder valueList;
        if (RefPtr list = dynamicDowncast<CSSValueList>(value.get()))
            valueList = list->copyValues();

        bool hasUnderline = contains(valueList, CSSValueID::Underline);
        bool hasLineThrough = contains(valueList, CSSValueID::LineThrough);

        if (shouldStyleWithCSS) {
            if (shouldAddUnderline && !hasUnderline)
                valueList.append(CSSKeywordValue::create(CSSValueID::Underline));
            if (shouldAddStrikeThrough && !hasLineThrough)
                valueList.append(CSSKeywordValue::create(CSSValueID::LineThrough));
            mutableStyle->setProperty(CSSPropertyID::TextDecoration, CSSValueList::createSpaceSeparated(WTF::move(valueList))->cssText(CSS::defaultSerializationContext()));
        } else {
            m_applyUnderline = shouldAddUnderline && !hasUnderline;
            m_applyLineThrough = shouldAddStrikeThrough && !hasLineThrough;
        }
    }

    // Changing the whitespace style in a tab span would collapse the tab into a space.
    if (RefPtr positionDeprecatedNode = position.deprecatedNode()) {
        if (parentTabSpanNode(positionDeprecatedNode.get()) || tabSpanNode(positionDeprecatedNode.get())) {
            mutableStyle->removeProperty(CSSPropertyID::WhiteSpaceCollapse);
            mutableStyle->removeProperty(CSSPropertyID::TextWrapMode);
            mutableStyle->removeProperty(CSSPropertyID::WhiteSpaceTrim);
        }
    }

    // If unicode-bidi is present in mutableStyle and direction is not, then add direction to mutableStyle.
    // FIXME: Shouldn't this be done in getPropertiesNotIn?
    if (mutableStyle->getPropertyCSSValue(CSSPropertyID::UnicodeBidi) && !protect(style->style())->getPropertyCSSValue(CSSPropertyID::Direction))
        mutableStyle->setProperty(CSSPropertyID::Direction, protect(style->style())->getPropertyValue(CSSPropertyID::Direction));

    if (!mutableStyle->isEmpty())
        m_cssStyle = WTF::move(mutableStyle);
}

StyleChange::~StyleChange() = default;

bool StyleChange::operator==(const StyleChange& other)
{
    if (m_applyBold != other.m_applyBold
        || m_applyItalic != other.m_applyItalic
        || m_applyUnderline != other.m_applyUnderline
        || m_applyLineThrough != other.m_applyLineThrough
        || m_applySubscript != other.m_applySubscript
        || m_applySuperscript != other.m_applySuperscript
        || m_applyFontColor != other.m_applyFontColor
        || m_applyFontFace != other.m_applyFontFace
        || m_applyFontSize != other.m_applyFontSize)
        return false;

    return (!m_cssStyle && !other.m_cssStyle)
        || (m_cssStyle && other.m_cssStyle && protect(cssStyle())->asText(CSS::defaultSerializationContext()) == protect(other.cssStyle())->asText(CSS::defaultSerializationContext()));
}

static void setTextDecorationProperty(MutableStyleProperties& style, const CSSValueList& newTextDecoration, CSSPropertyID propertyID)
{
    if (newTextDecoration.length()) {
        auto isImportant = style.propertyIsImportant(propertyID == CSSPropertyID::TextDecoration ? CSSPropertyID::TextDecorationLine : propertyID) ? IsImportant::Yes : IsImportant::No;
        style.setProperty(propertyID, newTextDecoration.cssText(CSS::defaultSerializationContext()), isImportant);
    } else {
        // text-decoration: none is redundant since it does not remove any text decorations.
        style.removeProperty(propertyID);
    }
}

void StyleChange::extractTextStyles(Document& document, MutableStyleProperties& style, bool shouldUseFixedFontDefaultSize)
{
    if (identifierForStyleProperty(style, CSSPropertyID::FontWeight) == CSSValueID::Bold) {
        style.removeProperty(CSSPropertyID::FontWeight);
        m_applyBold = true;
    }

    auto fontStyle = identifierForStyleProperty(style, CSSPropertyID::FontStyle);
    if (fontStyle == CSSValueID::Italic) {
        style.removeProperty(CSSPropertyID::FontStyle);
        m_applyItalic = true;
    }

    // Assuming reconcileTextDecorationProperties has been called, there should not be -webkit-text-decorations-in-effect
    // Furthermore, text-decoration: none has been trimmed so that text-decoration property is always a CSSValueList.
    if (RefPtr textDecoration = dynamicDowncast<CSSValueList>(style.getPropertyCSSValue(CSSPropertyID::TextDecorationLine))) {
        auto newTextDecoration = textDecoration->copyValues();
        if (removeAll(newTextDecoration, CSSValueID::Underline))
            m_applyUnderline = true;
        if (removeAll(newTextDecoration, CSSValueID::LineThrough))
            m_applyLineThrough = true;

        // If trimTextDecorations, delete underline and line-through
        setTextDecorationProperty(style, CSSValueList::createSpaceSeparated(WTF::move(newTextDecoration)), CSSPropertyID::TextDecoration);
    }

    // With 'vertical-align' as the CSS Inline 3 shorthand, sub and super live in 'baseline-shift'.
    if (document.settings().cssVerticalAlignShorthandEnabled()) [[unlikely]] {
        auto baselineShift = identifierForStyleProperty(style, CSSPropertyID::BaselineShift);
        if (baselineShift == CSSValueID::Sub || baselineShift == CSSValueID::Super) {
            style.removeProperty(CSSPropertyID::BaselineShift);
            // Remove the other longhands of the shorthand when they hold their initial values, so that no
            // leftover longhands end up in the markup.
            if (identifierForStyleProperty(style, CSSPropertyID::AlignmentBaseline) == CSSValueID::Baseline)
                style.removeProperty(CSSPropertyID::AlignmentBaseline);
            if (identifierForStyleProperty(style, CSSPropertyID::BaselineSource) == CSSValueID::Auto)
                style.removeProperty(CSSPropertyID::BaselineSource);
            if (baselineShift == CSSValueID::Sub)
                m_applySubscript = true;
            else
                m_applySuperscript = true;
        }
    } else {
        auto verticalAlign = identifierForStyleProperty(style, CSSPropertyID::VerticalAlign);
        switch (verticalAlign) {
        case CSSValueID::Sub:
            style.removeProperty(CSSPropertyID::VerticalAlign);
            m_applySubscript = true;
            break;
        case CSSValueID::Super:
            style.removeProperty(CSSPropertyID::VerticalAlign);
            m_applySuperscript = true;
            break;
        default:
            break;
        }
    }

    if (style.getPropertyCSSValue(CSSPropertyID::Color)) {
        auto color = textColorFromStyle(style);
        if (color.isOpaque()) {
            m_applyFontColor = AtomString { serializationForHTML(color) };
            style.removeProperty(CSSPropertyID::Color);
        }
    }

    // Remove quotes for Outlook 2007 compatibility. See https://bugs.webkit.org/show_bug.cgi?id=79448
    m_applyFontFace = AtomString { makeStringByReplacingAll(style.getPropertyValue(CSSPropertyID::FontFamily), '\"', ""_s) };
    style.removeProperty(CSSPropertyID::FontFamily);

    if (RefPtr fontSize = style.getPropertyCSSValue(CSSPropertyID::FontSize)) {
        if (int legacyFontSize = legacyFontSizeFromCSSValue(document, *fontSize, shouldUseFixedFontDefaultSize, LegacyFontSizeMode::UseLegacyFontSizeOnlyIfPixelValuesMatch)) {
            m_applyFontSize = AtomString::number(legacyFontSize);
            // For CSS keyword values (e.g. "large"), the legacy <font size> is
            // a lossless representation, so remove the CSS property.
            // For explicit lengths (e.g. "13px"), keep the CSS property nested inside
            // the legacy <font size> so that renderers that understand CSS use the exact value.
            RefPtr primitiveValue = dynamicDowncast<CSSPrimitiveValue>(*fontSize);
            if (!primitiveValue || !primitiveValue->isFontIndependentLength())
                style.removeProperty(CSSPropertyID::FontSize);
        }
    }
}

static void diffTextDecorations(MutableStyleProperties& style, CSSPropertyID propertyID, CSSValue* refTextDecoration)
{
    RefPtr textDecoration = dynamicDowncast<CSSValueList>(style.getPropertyCSSValue(propertyID));
    auto* refTextDecorationList = dynamicDowncast<CSSValueList>(refTextDecoration);
    if (!textDecoration || !refTextDecorationList)
        return;
    auto newTextDecoration = textDecoration->copyValues();
    for (Ref value : *refTextDecorationList)
        removeAll(newTextDecoration, value);
    setTextDecorationProperty(style, CSSValueList::createSpaceSeparated(WTF::move(newTextDecoration)), propertyID);
}

template<typename T>
static Ref<MutableStyleProperties> extractPropertiesNotIn(StyleProperties& styleWithRedundantProperties, T& baseStyle)
{
    auto result = EditingStyle::create(&styleWithRedundantProperties);
    result->removeEquivalentProperties(baseStyle);
    ASSERT(result->style());
    Ref mutableStyle = *result->style();

    auto baseTextDecorationsInEffect = extractPropertyValue(baseStyle, CSSPropertyID::WebkitTextDecorationsInEffect);
    diffTextDecorations(mutableStyle.get(), CSSPropertyID::TextDecorationLine, baseTextDecorationsInEffect.get());
    diffTextDecorations(mutableStyle.get(), CSSPropertyID::WebkitTextDecorationsInEffect, baseTextDecorationsInEffect.get());

    if (extractPropertyValue(baseStyle, CSSPropertyID::FontWeight) && fontWeightIsBold(mutableStyle.get()) == fontWeightIsBold(baseStyle))
        mutableStyle->removeProperty(CSSPropertyID::FontWeight);

    if (extractPropertyValue(baseStyle, CSSPropertyID::Color) && equalIgnoringSemanticColor(textColorFromStyle(mutableStyle.get()), textColorFromStyle(baseStyle)))
        mutableStyle->removeProperty(CSSPropertyID::Color);

    if (extractPropertyValue(baseStyle, CSSPropertyID::CaretColor) && equalIgnoringSemanticColor(caretColorFromStyle(mutableStyle.get()), caretColorFromStyle(baseStyle)))
        mutableStyle->removeProperty(CSSPropertyID::CaretColor);

    if (extractPropertyValue(baseStyle, CSSPropertyID::TextAlign) && textAlignResolvingStartAndEnd(mutableStyle.get()) == textAlignResolvingStartAndEnd(baseStyle))
        mutableStyle->removeProperty(CSSPropertyID::TextAlign);

    if (extractPropertyValue(baseStyle, CSSPropertyID::BackgroundColor) && equalIgnoringSemanticColor(backgroundColorFromStyle(mutableStyle.get()), backgroundColorFromStyle(baseStyle)))
        mutableStyle->removeProperty(CSSPropertyID::BackgroundColor);

    return mutableStyle;
}

template<typename T>
Ref<MutableStyleProperties> getPropertiesNotIn(StyleProperties& styleWithRedundantProperties, T& baseStyle)
{
    return extractPropertiesNotIn(styleWithRedundantProperties, baseStyle);
}

NODELETE static bool isCSSValueLength(CSSPrimitiveValue& value)
{
    return value.isFontIndependentLength();
}

int legacyFontSizeFromCSSValue(Document& document, CSSValue& value, bool shouldUseFixedFontDefaultSize, LegacyFontSizeMode mode)
{
    if (RefPtr primitiveValue = dynamicDowncast<CSSPrimitiveValue>(value); primitiveValue && isCSSValueLength(*primitiveValue)) {
        int pixelFontSize = Style::deprecatedToStyleFromCSSValue<Style::Length<CSS::Nonnegative, int>>(*primitiveValue)->resolveZoom(Style::ZoomFactor::none());
        int legacyFontSize = Style::legacyFontSizeForPixelSize(pixelFontSize, shouldUseFixedFontDefaultSize, document);
        // Use legacy font size only if pixel value matches exactly to that of legacy font size.
        auto cssPrimitiveEquivalent = static_cast<CSSValueID>(legacyFontSize - 1 + std::to_underlying(CSSValueID::XSmall));
        if (mode == LegacyFontSizeMode::AlwaysUseLegacyFontSize || Style::fontSizeForKeyword(cssPrimitiveEquivalent, shouldUseFixedFontDefaultSize, document) == pixelFontSize)
            return legacyFontSize;

        return 0;
    }

    if (RefPtr keywordValue = dynamicDowncast<CSSKeywordValue>(value)) {
        if (auto valueID = keywordValue->valueID(); CSSValueID::XSmall <= valueID && valueID <= CSSValueID::XxxLarge)
            return std::to_underlying(valueID) - std::to_underlying(CSSValueID::XSmall) + 1;
    }

    return 0;
}

static bool isTransparentColorValue(CSSValue* value)
{
    if (!value)
        return true;
    if (isValueID(value, CSSValueID::Transparent))
        return true;
    return !cssValueToColor(value).isVisible();
}

bool hasTransparentBackgroundColor(StyleProperties* style)
{
    return isTransparentColorValue(style->getPropertyCSSValue(CSSPropertyID::BackgroundColor).get());
}

RefPtr<CSSValue> backgroundColorInEffect(Node* node)
{
    for (RefPtr ancestor = node; ancestor; ancestor = ancestor->parentNode()) {
        auto value = Style::Extractor(ancestor.get()).propertyValue(CSSPropertyID::BackgroundColor);
        if (!isTransparentColorValue(value.get()))
            return value;
    }
    return nullptr;
}

}
