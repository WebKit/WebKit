/*
 * Copyright (C) 2016-2023 Apple Inc. All rights reserved.
 * Copyright (C) 2024 Samuel Weinig <sam@webkit.org>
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

#pragma once

#include "CSSPrimitiveNumeric+Forward.h"
#include <wtf/Forward.h>
#include <wtf/OptionSet.h>

namespace WebCore {

class CSSParserTokenRange;
class CSSValue;
struct CSSParserContext;
template<typename> struct SpaceSeparatedPoint;
enum class CSSValueID : uint16_t;

namespace CSS {
struct PropertyParserState;
using CoordinatePair = SpaceSeparatedPoint<LengthPercentage<>>;
}

namespace CSSPropertyParserHelpers {

enum class BasicShapeParsingOptions : uint8_t {
    None                       = 0,
    RejectPathFunctionFillRule = 1 << 0,
    RejectPathFunction         = 1 << 1,
    RejectShapeFunction        = 1 << 2,
};

inline constexpr size_t allBasicShapeFunctionsCount = 8;
Vector<CSSValueID, allBasicShapeFunctionsCount> enabledBasicShapeFunctions(const CSSParserContext&);

// <basic-shape> = <circle()> | <ellipse() | <inset()> | <path()> | <polygon()> | <rect()> | <shape()> | <xywh()>
// https://drafts.csswg.org/css-shapes/#typedef-basic-shape
RefPtr<CSSValue> consumeBasicShape(CSSParserTokenRange&, CSS::PropertyParserState&, OptionSet<BasicShapeParsingOptions> = { });

// <basic-shape-rect> = <inset()> | <rect()> | <xywh()>
// https://drafts.csswg.org/css-shapes-1/#typedef-basic-shape-rect
RefPtr<CSSValue> consumeBasicShapeRect(CSSParserTokenRange&, CSS::PropertyParserState&);

// <path()> = path( <'fill-rule'>? , <string> )
// https://drafts.csswg.org/css-shapes/#funcdef-basic-shape-path
RefPtr<CSSValue> consumePath(CSSParserTokenRange&, CSS::PropertyParserState&);

// <'shape-outside'> = none | [ <basic-shape> || <shape-box> ] | <image>
// https://drafts.csswg.org/css-shapes/#propdef-shape-outside
RefPtr<CSSValue> consumeShapeOutside(CSSParserTokenRange&, CSS::PropertyParserState&);

// <'border-shape'> = none | [ <basic-shape> <geometry-box>? ]{1,2}
// https://drafts.csswg.org/css-borders-4/#propdef-border-shape
RefPtr<CSSValue> consumeBorderShape(CSSParserTokenRange&, CSS::PropertyParserState&);

// <coordinate-pair> = <length-percentage>{2}
// https://drafts.csswg.org/css-shapes-2/#typedef-shape-coordinate-pair
std::optional<CSS::CoordinatePair> consumeCoordinatePair(CSSParserTokenRange&, CSS::PropertyParserState&);


} // namespace CSSPropertyParserHelpers
} // namespace WebCore
