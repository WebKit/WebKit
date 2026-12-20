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
#include "StylePrimitiveNumeric+Forward.h"
#include <wtf/Forward.h>

namespace WebCore {

class CSSParserTokenRange;
class CSSValue;
class Document;
enum class CSSValueID : uint16_t;
struct CSSParserContext;

namespace CSS {
struct PropertyParserState;
}

namespace CSSPropertyParserHelpers {

// MARK: <keyframe-selector> consuming
// https://drafts.csswg.org/css-animations-1/#typedef-keyframe-selector
Vector<std::pair<CSSValueID, CSS::Percentage<>>> consumeKeyframeKeyList(CSSParserTokenRange&, CSS::PropertyParserState&);

// MARK: <keyframe-selector> parsing
// https://drafts.csswg.org/css-animations-1/#typedef-keyframe-selector
Vector<std::pair<CSSValueID, CSS::Percentage<>>> parseKeyframeKeyList(StringView, const CSSParserContext&);

// MARK: Web Animations keyframe offset <number> parsing
// https://drafts.csswg.org/web-animations-2/#keyframe-offset-type
// The specification only defines string keyframe offsets in terms of <keyframe-selector> but, since keyframe offsets
// were a `double` in Web Animations Level 1, numeric strings such as "0.5" are also accepted and we allow any <number>,
// including math functions, as long as it only uses absolute units.
// https://github.com/w3c/csswg-drafts/issues/14092
std::optional<Style::Number<>> parseAbsoluteKeyframeOffsetNumberRaw(StringView, const CSSParserContext&, const Document&);

// MARK: <keyframes-name> consuming
// https://drafts.csswg.org/css-animations/#typedef-keyframes-name
RefPtr<CSSValue> consumeKeyframesName(CSSParserTokenRange&, CSS::PropertyParserState&);

} // namespace CSSPropertyParserHelpers
} // namespace WebCore
