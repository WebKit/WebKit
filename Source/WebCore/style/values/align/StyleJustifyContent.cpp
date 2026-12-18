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
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "StyleJustifyContent.h"

#include "CSSKeywordValue.h"
#include "StyleBuilderChecking.h"
#include "StylePrimitiveNumericTypes+CSSValueConversion.h"

namespace WebCore::Style {

// MARK: - Conversion

auto CSSValueConversion<JustifyContent>::operator()(BuilderState& state, const CSSValue& value) -> JustifyContent
{
    if (RefPtr keywordValue = dynamicDowncast<CSSKeywordValue>(value)) {
        switch (keywordValue->valueID()) {
        // <normal>
        case CSSValueID::Normal:
            return CSS::Keyword::Normal { };
        // <content-distribution>
        case CSSValueID::SpaceBetween:
            return CSS::Keyword::SpaceBetween { };
        case CSSValueID::SpaceAround:
            return CSS::Keyword::SpaceAround { };
        case CSSValueID::SpaceEvenly:
            return CSS::Keyword::SpaceEvenly { };
        case CSSValueID::Stretch:
            return CSS::Keyword::Stretch { };
        // <overflow-position>? [ <content-position> | left | right ]
        case CSSValueID::Center:
            return CSS::Keyword::Center { };
        case CSSValueID::Start:
            return CSS::Keyword::Start { };
        case CSSValueID::End:
            return CSS::Keyword::End { };
        case CSSValueID::FlexStart:
        case CSSValueID::FlowStart:
            return CSS::Keyword::FlowStart { };
        case CSSValueID::FlexEnd:
        case CSSValueID::FlowEnd:
            return CSS::Keyword::FlowEnd { };
        case CSSValueID::Left:
            return CSS::Keyword::Left { };
        case CSSValueID::Right:
            return CSS::Keyword::Right { };
        default:
            state.setCurrentPropertyInvalidAtComputedValueTime();
            return CSS::Keyword::Normal { };
        }
    }

    auto pair = requiredPairDowncast<CSSKeywordValue>(state, value);
    if (!pair)
        return CSS::Keyword::Normal { };

    auto consumeAfterOverflowPosition = [&](auto overflowPosition, auto secondValueID) -> JustifyContent {
        switch (secondValueID) {
        case CSSValueID::Center:
            return { CSS::Keyword::Center { }, overflowPosition };
        case CSSValueID::Start:
            return { CSS::Keyword::Start { }, overflowPosition };
        case CSSValueID::End:
            return { CSS::Keyword::End { }, overflowPosition };
        case CSSValueID::FlexStart:
        case CSSValueID::FlowStart:
            return { CSS::Keyword::FlowStart { }, overflowPosition };
        case CSSValueID::FlexEnd:
        case CSSValueID::FlowEnd:
            return { CSS::Keyword::FlowEnd { }, overflowPosition };
        case CSSValueID::Left:
            return { CSS::Keyword::Left { }, overflowPosition };
        case CSSValueID::Right:
            return { CSS::Keyword::Right { }, overflowPosition };
        default:
            state.setCurrentPropertyInvalidAtComputedValueTime();
            return CSS::Keyword::Normal { };
        }
    };

    switch (pair->first->valueID()) {
    case CSSValueID::Unsafe:
        return consumeAfterOverflowPosition(CSS::Keyword::Unsafe { }, pair->second->valueID());
    case CSSValueID::Safe:
        return consumeAfterOverflowPosition(CSS::Keyword::Safe { }, pair->second->valueID());
    default:
        state.setCurrentPropertyInvalidAtComputedValueTime();
        return CSS::Keyword::Normal { };
    }
}

} // namespace WebCore::Style
