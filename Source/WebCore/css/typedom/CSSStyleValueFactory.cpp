/*
 * Copyright (C) 2021 Apple Inc. All rights reserved.
 * Copyright (C) 2026 Samuel Weinig <sam@webkit.org>
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1. Redistributions of source code must retain the above
 *    copyright notice, this list of conditions and the following
 *    disclaimer.
 * 2. Redistributions in binary form must reproduce the above
 *    copyright notice, this list of conditions and the following
 *    disclaimer in the documentation and/or other materials
 *    provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDER “AS IS” AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER BE
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY,
 * OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR
 * TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF
 * THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 */

#include "config.h"
#include "CSSStyleValueFactory.h"

#include "CSSAppleColorFilterValue.h"
#include "CSSBorderImageSourceValue.h"
#include "CSSBoxShadowPropertyValue.h"
#include "CSSClipValue.h"
#include "CSSContentValue.h"
#include "CSSCustomIdentValue.h"
#include "CSSCustomPropertyValue.h"
#include "CSSEasingFunctionValue.h"
#include "CSSFilterValue.h"
#include "CSSFontPaletteValue.h"
#include "CSSGridLineValue.h"
#include "CSSGridTemplateListValue.h"
#include "CSSGridTrackSizesValue.h"
#include "CSSMaskBorderSourceValue.h"
#include "CSSNumericFactory.h"
#include "CSSOMKeywordValue.h"
#include "CSSParser.h"
#include "CSSProperty.h"
#include "CSSPropertyNames.h"
#include "CSSPropertyParser.h"
#include "CSSQuotesValue.h"
#include "CSSSerializationContext.h"
#include "CSSShorthandSubstitutionValue.h"
#include "CSSStyleImageValue.h"
#include "CSSStyleValue.h"
#include "CSSSubstitutionValue.h"
#include "CSSTextShadowPropertyValue.h"
#include "CSSTokenizer.h"
#include "CSSTransformListValue.h"
#include "CSSTransformValue.h"
#include "CSSURLValue.h"
#include "CSSUnevaluatedCalc.h"
#include "CSSUnitValue.h"
#include "CSSUnparsedValue.h"
#include "CSSValueList.h"
#include "CSSValuePool.h"
#include "CSSValueTypeSwitch.h"
#include "CSSVariableData.h"
#include "Document.h"
#include "ExceptionOr.h"
#include "StyleComputedStyle.h"
#include "ScriptWrappableInlines.h"
#include "Settings.h"
#include "StylePropertiesInlines.h"
#include "StylePropertyShorthand.h"
#include "StyleURL.h"
#include <wtf/FixedVector.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringBuilder.h>
#include <wtf/text/StringView.h>

namespace WebCore {

RefPtr<CSSStyleValue> CSSStyleValueFactory::constructStyleValueForShorthandSerialization(Document& document, const String& serialization, CSSPropertyID propertyID)
{
    if (serialization.isNull())
        return nullptr;

    CSSTokenizer tokenizer(serialization);
    if (serialization.contains("var("_s))
        return CSSUnparsedValue::create(tokenizer.tokenRange());
    return CSSStyleValue::create(CSSSubstitutionValue::create(tokenizer.tokenRange(), { }, { document }), propertyID);
}

ExceptionOr<RefPtr<CSSValue>> CSSStyleValueFactory::extractCSSValue(Document& document, const CSSPropertyID& propertyID, const String& cssText)
{
    auto styleDeclaration = MutableStyleProperties::create();
    auto parseResult = CSSParser::parseValue(styleDeclaration, propertyID, cssText, IsImportant::Yes, { document });

    if (parseResult == CSSParser::ParseResult::Error)
        return Exception { ExceptionCode::TypeError, makeString(cssText, " cannot be parsed."_s) };

    return styleDeclaration->getPropertyCSSValue(propertyID);
}

ExceptionOr<RefPtr<CSSStyleValue>> CSSStyleValueFactory::extractShorthandCSSValues(Document& document, const CSSPropertyID& propertyID, const String& cssText)
{
    auto styleDeclaration = MutableStyleProperties::create();
    auto parseResult = CSSParser::parseValue(styleDeclaration, propertyID, cssText, IsImportant::Yes, { document });

    if (parseResult == CSSParser::ParseResult::Error)
        return Exception { ExceptionCode::TypeError, makeString(cssText, " cannot be parsed."_s) };

    return constructStyleValueForShorthandSerialization(document, styleDeclaration->getPropertyValue(propertyID), propertyID);
}

ExceptionOr<Ref<CSSUnparsedValue>> CSSStyleValueFactory::extractCustomCSSValues(const String& cssText)
{
    CSSTokenizer tokenizer(cssText);
    return { CSSUnparsedValue::create(tokenizer.tokenRange()) };
}

// https://drafts.css-houdini.org/css-typed-om-1/#parse-a-cssstylevalue

ExceptionOr<Vector<Ref<CSSStyleValue>>> CSSStyleValueFactory::parseStyleValue(Document& document, const AtomString& property, const String& cssText, bool parseMultiple)
{
    if (isCustomPropertyName(property))
         return parseStyleValueForCustomProperty(document, property, cssText, parseMultiple);

    auto propertyID = cssPropertyID(property.convertToASCIILowercase());
    if (!isExposed(propertyID, document.settings()) || CSSProperty::isDescriptorOnly(propertyID))
        return Exception { ExceptionCode::TypeError, "Property String is not a valid CSS property."_s };
    return parseStyleValueForKnownProperty(document, propertyID, cssText, parseMultiple);
}

ExceptionOr<Vector<Ref<CSSStyleValue>>> CSSStyleValueFactory::parseStyleValueForCustomProperty(Document&, const AtomString& customPropertyName, const String& cssText, bool /*parseMultiple*/)
{
    ASSERT_UNUSED(customPropertyName, isCustomPropertyName(customPropertyName));

    if (cssText.isEmpty())
        return Exception { ExceptionCode::TypeError, "Value cannot be parsed."_s };

    auto result = extractCustomCSSValues(cssText);
    if (result.hasException())
        return result.releaseException();
    return Vector { Ref<CSSStyleValue> { result.releaseReturnValue() } };
}

ExceptionOr<Vector<Ref<CSSStyleValue>>> CSSStyleValueFactory::parseStyleValueForKnownProperty(Document& document, CSSPropertyID propertyID, const String& cssText, bool parseMultiple)
{
    ASSERT(propertyID != CSSPropertyID::Invalid);

    if (cssText.isEmpty())
        return Exception { ExceptionCode::TypeError, "Value cannot be parsed."_s };

    if (isShorthand(propertyID)) {
        auto result = extractShorthandCSSValues(document, propertyID, cssText);
        if (result.hasException())
            return result.releaseException();
        auto cssValue = result.releaseReturnValue();
        if (!cssValue)
            return Vector<Ref<CSSStyleValue>> { };
        return Vector { cssValue.releaseNonNull() };
    }

    auto result = extractCSSValue(document, propertyID, cssText);
    if (result.hasException())
        return result.releaseException();

    Vector<Ref<CSSValue>> cssValues;
    if (auto cssValue = result.releaseReturnValue()) {
        // https://drafts.css-houdini.org/css-typed-om/#subdivide-into-iterations
        if (CSSProperty::isListValuedProperty(propertyID)) {
            if (auto* values = dynamicDowncast<CSSValueContainingVector>(*cssValue)) {
                for (Ref value : *values) {
                    cssValues.append(protect(const_cast<CSSValue&>(value.get())));
                }
            }
        }
        if (cssValues.isEmpty())
            cssValues.append(cssValue.releaseNonNull());
    }

    Vector<Ref<CSSStyleValue>> results;

    for (auto& cssValue : cssValues) {
        auto reifiedValue = reifyValue(document, WTF::move(cssValue), propertyID);
        if (reifiedValue.hasException())
            return reifiedValue.releaseException();

        results.append(reifiedValue.releaseReturnValue());
        
        if (!parseMultiple)
            break;
    }
    
    return results;
}

NODELETE static bool mayConvertCSSValueListToSingleValue(const AssociatedProperty& property)
{
    auto propertyID = property.propertyID();
    if (!propertyID)
        return true;

    // Even though the CSS Parser uses a CSSValueList to represent these, they are not
    // really lists and CSS-Typed-OM does not expect them to treat them as such.
    return *propertyID != CSSPropertyID::GridRowStart
        && *propertyID != CSSPropertyID::GridRowEnd
        && *propertyID != CSSPropertyID::GridColumnStart
        && *propertyID != CSSPropertyID::GridColumnEnd;
}

static bool mayTreatAsListValuedProperty(const AssociatedProperty& property)
{
    auto propertyID = property.propertyID();
    if (!propertyID)
        return true;

    return CSSProperty::isListValuedProperty(*propertyID);
}

template<CSS::Numeric T>
static ExceptionOr<Ref<CSSStyleValue>> reifyValue(const T& numeric)
{
    return WTF::switchOn(numeric,
        [&](const typename T::Calc& calc) -> ExceptionOr<Ref<CSSStyleValue>> {
            auto result = CSSNumericValue::reifyMathExpression(calc);
            if (result.hasException())
                return result.releaseException();
            return upcast<CSSStyleValue>(result.releaseReturnValue());
        },
        [&](const typename T::Raw& raw) -> ExceptionOr<Ref<CSSStyleValue>> {
            if constexpr (T::category == CSS::Category::Integer) {
                // Integer is special cased to resolved the same as <number>.
                return upcast<CSSStyleValue>(CSSUnitValue::create(raw.value, CSSUnitType::Number));
            } else {
                return upcast<CSSStyleValue>(CSSUnitValue::create(raw.value, toCSSUnitType(raw.unit)));
            }
        }
    );
}

static ExceptionOr<Ref<CSSStyleValue>> reifyValue(const CSSPrimitiveValue& primitiveValue)
{
    return WTF::switchOn(primitiveValue,
        [&](const CSSPrimitiveValue::Calc& calc) -> ExceptionOr<Ref<CSSStyleValue>> {
            auto result = CSSNumericValue::reifyMathExpression(calc);
            if (result.hasException())
                return result.releaseException();
            return upcast<CSSStyleValue>(result.releaseReturnValue());
        },
        [&](const CSSPrimitiveValue::Raw& raw) -> ExceptionOr<Ref<CSSStyleValue>> {
            if (raw.unit == CSSUnitType::Integer) {
                // Integer is special cased to resolved the same as <number>.
                return upcast<CSSStyleValue>(CSSUnitValue::create(raw.value, CSSUnitType::Number));
            } else {
                return upcast<CSSStyleValue>(CSSUnitValue::create(raw.value, raw.unit));
            }
        }
    );
}

static ExceptionOr<Ref<CSSStyleValue>> reifyValue(CSSValueID keyword)
{
    // Per the specification, the CSSKeywordValue's value slot should be set to the serialization
    // of the identifier. As a result, the identifier will be lowercase:
    // https://drafts.css-houdini.org/css-typed-om-1/#reify-ident
    return upcast<CSSStyleValue>(CSSOMKeywordValue::rectifyKeywordish(nameLiteralForSerialization(keyword)));
}

static ExceptionOr<Ref<CSSStyleValue>> reifyValue(CSS::Keyword keyword)
{
    return WebCore::reifyValue(keyword.value);
}

static ExceptionOr<Ref<CSSStyleValue>> reifyValue(CSS::SpecificKeyword auto const& keyword)
{
    return WebCore::reifyValue(keyword.value);
}

static ExceptionOr<Ref<CSSStyleValue>> reifyValue(const CSS::CustomIdent& customIdent)
{
    return upcast<CSSStyleValue>(CSSOMKeywordValue::rectifyKeywordish(CSS::serializationForCSS(CSS::defaultSerializationContext(), customIdent)));
}

ExceptionOr<Ref<CSSStyleValue>> CSSStyleValueFactory::reifyValue(Document& document, const CSSValue& cssValue, AssociatedProperty&& associatedProperty)
{
    auto fallbackProperty = associatedProperty;
    auto result = switchOnType(cssValue,
        [&](const CSSPrimitiveValue& primitiveValue) -> ExceptionOr<Ref<CSSStyleValue>> {
            return WebCore::reifyValue(primitiveValue);
        },
        [&](const CSSKeywordValue& keywordValue) -> ExceptionOr<Ref<CSSStyleValue>> {
            return WebCore::reifyValue(keywordValue.keyword());
        },
        [&](const CSSCustomIdentValue& customIdentValue) -> ExceptionOr<Ref<CSSStyleValue>> {
            return WebCore::reifyValue(customIdentValue.customIdent());
        },
        [&](const CSSImageValue& imageValue) -> ExceptionOr<Ref<CSSStyleValue>> {
            return Ref<CSSStyleValue> { CSSStyleImageValue::create(const_cast<CSSImageValue&>(imageValue), document) };
        },
        [&](const CSSSubstitutionValue& referenceValue) -> ExceptionOr<Ref<CSSStyleValue>> {
            return Ref<CSSStyleValue> { CSSUnparsedValue::create(referenceValue.data().tokenRange()) };
        },
        [&](const CSSShorthandSubstitutionValue& substitutionValue) -> ExceptionOr<Ref<CSSStyleValue>> {
            return Ref<CSSStyleValue> { CSSUnparsedValue::create(substitutionValue.shorthandValue().data().tokenRange()) };
        },
        [&](const CSSCustomPropertyValue& customPropertyValue) -> ExceptionOr<Ref<CSSStyleValue>> {
            // FIXME: remove CSSStyleValue::create(WTF::move(cssValue)), add reification control flow
            return WTF::switchOn(customPropertyValue.value(),
                [&](const Ref<CSSSubstitutionValue>& value) {
                    return reifyValue(document, value, WTF::move(associatedProperty));
                },
                [&](const Ref<CSSVariableData>& value) {
                    return reifyValue(document, CSSSubstitutionValue::create(value.copyRef()), WTF::move(associatedProperty));
                },
                [&](const CSSWideKeyword&) {
                    return ExceptionOr<Ref<CSSStyleValue>> { CSSStyleValue::create(Ref(const_cast<CSSValue&>(cssValue)), WTF::move(associatedProperty)) };
                }
            );
        },
        [&](const CSSTransformListValue& transformList) -> ExceptionOr<Ref<CSSStyleValue>> {
            auto transformValue = CSSTransformValue::create(transformList, document);
            if (transformValue.hasException())
                return transformValue.releaseException();
            return Ref<CSSStyleValue> { transformValue.releaseReturnValue() };
        },
        [&](const CSSContentValue& property) -> ExceptionOr<Ref<CSSStyleValue>> {
            return WTF::switchOn(property.content(),
                [&](CSS::SpecificKeyword auto const& keyword) -> ExceptionOr<Ref<CSSStyleValue>> {
                    return WebCore::reifyValue(keyword);
                },
                [&](const auto&) -> ExceptionOr<Ref<CSSStyleValue>> {
                    return CSSStyleValue::create(Ref(const_cast<CSSValue&>(cssValue)), WTF::move(associatedProperty));
                }
            );
        },
        [&](const CSSQuotesValue& property) -> ExceptionOr<Ref<CSSStyleValue>> {
            return WTF::switchOn(property.quotes(),
                [&](CSS::SpecificKeyword auto const& keyword) -> ExceptionOr<Ref<CSSStyleValue>> {
                    return WebCore::reifyValue(keyword);
                },
                [&](const auto&) -> ExceptionOr<Ref<CSSStyleValue>> {
                    return CSSStyleValue::create(Ref(const_cast<CSSValue&>(cssValue)), WTF::move(associatedProperty));
                }
            );
        },
        [&](const CSSFilterValue& property) -> ExceptionOr<Ref<CSSStyleValue>> {
            return WTF::switchOn(property.filter(),
                [&](CSS::Keyword::None keyword) -> ExceptionOr<Ref<CSSStyleValue>> {
                    return WebCore::reifyValue(keyword);
                },
                [&](const auto&) -> ExceptionOr<Ref<CSSStyleValue>> {
                    return CSSStyleValue::create(Ref(const_cast<CSSValue&>(cssValue)), WTF::move(associatedProperty));
                }
            );
        },
        [&](const CSSAppleColorFilterValue& property) -> ExceptionOr<Ref<CSSStyleValue>> {
            return WTF::switchOn(property.filter(),
                [&](CSS::Keyword::None keyword) -> ExceptionOr<Ref<CSSStyleValue>> {
                    return WebCore::reifyValue(keyword);
                },
                [&](const auto&) -> ExceptionOr<Ref<CSSStyleValue>> {
                    return CSSStyleValue::create(Ref(const_cast<CSSValue&>(cssValue)), WTF::move(associatedProperty));
                }
            );
        },
        [&](const CSSBoxShadowPropertyValue& property) -> ExceptionOr<Ref<CSSStyleValue>> {
            return WTF::switchOn(property.shadow(),
                [&](CSS::Keyword::None keyword) -> ExceptionOr<Ref<CSSStyleValue>> {
                    return WebCore::reifyValue(keyword);
                },
                [&](const auto&) -> ExceptionOr<Ref<CSSStyleValue>> {
                    return CSSStyleValue::create(Ref(const_cast<CSSValue&>(cssValue)), WTF::move(associatedProperty));
                }
            );
        },
        [&](const CSSTextShadowPropertyValue& property) -> ExceptionOr<Ref<CSSStyleValue>> {
            return WTF::switchOn(property.shadow(),
                [&](CSS::Keyword::None keyword) -> ExceptionOr<Ref<CSSStyleValue>> {
                    return WebCore::reifyValue(keyword);
                },
                [&](const auto&) -> ExceptionOr<Ref<CSSStyleValue>> {
                    return CSSStyleValue::create(Ref(const_cast<CSSValue&>(cssValue)), WTF::move(associatedProperty));
                }
            );
        },
        [&](const CSSEasingFunctionValue& property) -> ExceptionOr<Ref<CSSStyleValue>> {
            return WTF::switchOn(property.easingFunction(),
                [&](CSS::SpecificKeyword auto const& keyword) -> ExceptionOr<Ref<CSSStyleValue>> {
                    return WebCore::reifyValue(keyword);
                },
                [&](const auto&) -> ExceptionOr<Ref<CSSStyleValue>> {
                    return CSSStyleValue::create(Ref(const_cast<CSSValue&>(cssValue)), WTF::move(associatedProperty));
                }
            );
        },
        [&](const CSSGridLineValue& property) -> ExceptionOr<Ref<CSSStyleValue>> {
            return WTF::switchOn(property.line(),
                [&](CSS::Keyword::Auto keyword) -> ExceptionOr<Ref<CSSStyleValue>> {
                    return WebCore::reifyValue(keyword);
                },
                [&](const CSS::CustomIdent& customIdent) -> ExceptionOr<Ref<CSSStyleValue>> {
                    return WebCore::reifyValue(customIdent);
                },
                [&](const auto&) -> ExceptionOr<Ref<CSSStyleValue>> {
                    return CSSStyleValue::create(Ref(const_cast<CSSValue&>(cssValue)), WTF::move(associatedProperty));
                }
            );
        },
        [&](const CSSGridTemplateListValue& property) -> ExceptionOr<Ref<CSSStyleValue>> {
            return WTF::switchOn(property.list(),
                [&](CSS::Keyword::None keyword) -> ExceptionOr<Ref<CSSStyleValue>> {
                    return WebCore::reifyValue(keyword);
                },
                [&](const CSS::GridTrackList& trackList) -> ExceptionOr<Ref<CSSStyleValue>> {
                    if (trackList.size() == 1) {
                        return WTF::switchOn(trackList[0],
                            [&](const CSS::GridLineNames&) -> ExceptionOr<Ref<CSSStyleValue>> {
                                return CSSStyleValue::create(Ref(const_cast<CSSValue&>(cssValue)), WTF::move(associatedProperty));
                            },
                            [&](const CSS::GridTrackSize& trackSize) -> ExceptionOr<Ref<CSSStyleValue>> {
                                return WTF::switchOn(trackSize,
                                    [&](const CSS::GridTrackBreadth& breadth) -> ExceptionOr<Ref<CSSStyleValue>> {
                                        return WTF::switchOn(breadth,
                                            [&](const auto& value) -> ExceptionOr<Ref<CSSStyleValue>> {
                                                return WebCore::reifyValue(value);
                                            }
                                        );
                                    },
                                    [&](const CSS::GridMinMaxFunction&) -> ExceptionOr<Ref<CSSStyleValue>> {
                                        return CSSStyleValue::create(Ref(const_cast<CSSValue&>(cssValue)), WTF::move(associatedProperty));
                                    },
                                    [&](const CSS::GridFitContentFunction&) -> ExceptionOr<Ref<CSSStyleValue>> {
                                        return CSSStyleValue::create(Ref(const_cast<CSSValue&>(cssValue)), WTF::move(associatedProperty));
                                    }
                                );
                            },
                            [&](const CSS::GridTrackRepeatFunction&) -> ExceptionOr<Ref<CSSStyleValue>> {
                                return CSSStyleValue::create(Ref(const_cast<CSSValue&>(cssValue)), WTF::move(associatedProperty));
                            }
                        );
                    }
                    return CSSStyleValue::create(Ref(const_cast<CSSValue&>(cssValue)), WTF::move(associatedProperty));
                },
                [&](const auto&) -> ExceptionOr<Ref<CSSStyleValue>> {
                    return CSSStyleValue::create(Ref(const_cast<CSSValue&>(cssValue)), WTF::move(associatedProperty));
                }
            );
        },
        [&](const CSSGridTrackSizesValue& property) -> ExceptionOr<Ref<CSSStyleValue>> {
            if (property.list().size() == 1) {
                return WTF::switchOn(property.list()[0],
                    [&](const CSS::GridTrackBreadth& breadth) -> ExceptionOr<Ref<CSSStyleValue>> {
                        return WTF::switchOn(breadth,
                            [&](const auto& value) -> ExceptionOr<Ref<CSSStyleValue>> {
                                return WebCore::reifyValue(value);
                            }
                        );
                    },
                    [&](const CSS::GridMinMaxFunction&) -> ExceptionOr<Ref<CSSStyleValue>> {
                        return CSSStyleValue::create(Ref(const_cast<CSSValue&>(cssValue)), WTF::move(associatedProperty));
                    },
                    [&](const CSS::GridFitContentFunction&) -> ExceptionOr<Ref<CSSStyleValue>> {
                        return CSSStyleValue::create(Ref(const_cast<CSSValue&>(cssValue)), WTF::move(associatedProperty));
                    }
                );
            }
            return CSSStyleValue::create(Ref(const_cast<CSSValue&>(cssValue)), WTF::move(associatedProperty));
        },
        [&](const CSSBorderImageSourceValue& property) -> ExceptionOr<Ref<CSSStyleValue>> {
            return WTF::switchOn(property.source(),
                [&](CSS::Keyword::None keyword) -> ExceptionOr<Ref<CSSStyleValue>> {
                    return WebCore::reifyValue(keyword);
                },
                [&](const CSS::ImageWrapper& imageWrapper) -> ExceptionOr<Ref<CSSStyleValue>> {
                    return reifyValue(document, protect(imageWrapper.value), WTF::move(associatedProperty));
                }
            );
        },
        [&](const CSSMaskBorderSourceValue& property) -> ExceptionOr<Ref<CSSStyleValue>> {
            return WTF::switchOn(property.source(),
                [&](CSS::Keyword::None keyword) -> ExceptionOr<Ref<CSSStyleValue>> {
                    return WebCore::reifyValue(keyword);
                },
                [&](const CSS::ImageWrapper& imageWrapper) -> ExceptionOr<Ref<CSSStyleValue>> {
                    return reifyValue(document, protect(imageWrapper.value), WTF::move(associatedProperty));
                }
            );
        },
        [&](const CSSClipValue& property) -> ExceptionOr<Ref<CSSStyleValue>> {
            return WTF::switchOn(property.clip(),
                [&](CSS::Keyword::Auto keyword) -> ExceptionOr<Ref<CSSStyleValue>> {
                    return WebCore::reifyValue(keyword);
                },
                [&](const CSS::ClipRect&) -> ExceptionOr<Ref<CSSStyleValue>> {
                    return CSSStyleValue::create(Ref(const_cast<CSSValue&>(cssValue)), WTF::move(associatedProperty));
                }
            );
        },
        [&](const CSSFontPaletteValue& property) -> ExceptionOr<Ref<CSSStyleValue>> {
            return WTF::switchOn(property.fontPalette(),
                [&]<CSSValueID Id>(const Constant<Id>& keyword) -> ExceptionOr<Ref<CSSStyleValue>> {
                    return WebCore::reifyValue(keyword);
                },
                [&](const CSS::CustomIdent& customIdent) -> ExceptionOr<Ref<CSSStyleValue>> {
                    return WebCore::reifyValue(customIdent);
                },
                [&](const CSS::FontPaletteMixFunction&) -> ExceptionOr<Ref<CSSStyleValue>> {
                    return CSSStyleValue::create(Ref(const_cast<CSSValue&>(cssValue)), WTF::move(associatedProperty));
                }
            );
        },
        [&](const CSSValueList& valueList) -> ExceptionOr<Ref<CSSStyleValue>> {
            // Reifying the first value in value list.
            // FIXME: Verify this is the expected behavior.
            // Refer to LayoutTests/imported/w3c/web-platform-tests/css/css-typed-om/the-stylepropertymap/inline/get.html
            if (!valueList.length())
                return Exception { ExceptionCode::TypeError, "The CSSValueList should not be empty."_s };

            if ((valueList.length() == 1 && mayConvertCSSValueListToSingleValue(associatedProperty)) || mayTreatAsListValuedProperty(associatedProperty))
                return reifyValue(document, protect(valueList[0]), WTF::move(associatedProperty));

            return CSSStyleValue::create(Ref(const_cast<CSSValue&>(cssValue)), WTF::move(associatedProperty));
        },
        [&](const CSSValue&) -> ExceptionOr<Ref<CSSStyleValue>> {
            return CSSStyleValue::create(Ref(const_cast<CSSValue&>(cssValue)), WTF::move(associatedProperty));
        }
    );

    // Math functions with no CSSNumericValue representation reify as a plain CSSStyleValue.
    if (result.hasException() && result.exception().code() == ExceptionCode::UnknownError)
        return CSSStyleValue::create(Ref(const_cast<CSSValue&>(cssValue)), WTF::move(fallbackProperty));
    return result;
}

ExceptionOr<Vector<Ref<CSSStyleValue>>> CSSStyleValueFactory::vectorFromStyleValuesOrStringsForCustomProperty(Document& document, const AtomString& customPropertyName, FixedVector<Variant<Ref<CSSStyleValue>, String>>&& values)
{
    Vector<Ref<CSSStyleValue>> styleValues;
    for (auto&& value : WTF::move(values)) {
        auto exception = switchOn(WTF::move(value),
            [&](Ref<CSSStyleValue>&& styleValue) -> std::optional<Exception> {
                styleValues.append(WTF::move(styleValue));
                return std::nullopt;
            },
            [&](String&& string) -> std::optional<Exception> {
                constexpr bool parseMultiple = true;
                auto result = CSSStyleValueFactory::parseStyleValueForCustomProperty(document, customPropertyName, string, parseMultiple);
                if (result.hasException())
                    return result.releaseException();
                styleValues.appendVector(result.releaseReturnValue());
                return std::nullopt;
            }
        );
        if (exception)
            return { WTF::move(*exception) };
    }
    return { WTF::move(styleValues) };
}

ExceptionOr<Vector<Ref<CSSStyleValue>>> CSSStyleValueFactory::vectorFromStyleValuesOrStringsForKnownProperty(Document& document, CSSPropertyID propertyID, FixedVector<Variant<Ref<CSSStyleValue>, String>>&& values)
{
    Vector<Ref<CSSStyleValue>> styleValues;
    for (auto&& value : WTF::move(values)) {
        auto exception = switchOn(WTF::move(value),
            [&](Ref<CSSStyleValue>&& styleValue) -> std::optional<Exception> {
                styleValues.append(WTF::move(styleValue));
                return std::nullopt;
            },
            [&](String&& string) -> std::optional<Exception> {
                constexpr bool parseMultiple = true;
                auto result = CSSStyleValueFactory::parseStyleValueForKnownProperty(document, propertyID, string, parseMultiple);
                if (result.hasException())
                    return result.releaseException();
                styleValues.appendVector(result.releaseReturnValue());
                return std::nullopt;
            }
        );
        if (exception)
            return { WTF::move(*exception) };
    }
    return { WTF::move(styleValues) };
}

CSSStyleValueFactory::~CSSStyleValueFactory() = default;

} // namespace WebCore
