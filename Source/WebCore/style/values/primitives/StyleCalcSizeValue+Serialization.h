/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

#include "CSSCalcSizeValue.h"
#include "StyleCalcSizeValue.h"
#include "StyleSizeOrKeyword.h"
#include "StyleUnevaluatedCalcSize.h"
#include "StyleValueTypes.h"

namespace WebCore::Style {

// Rebuilding the CSS side keeps serialization in step with the parser, and lets serialization and
// CSSValue creation share one path.
CSS::CalcSizeFunction toCSSCalcSizeFunction(const CalcSizeValue&);

template<> struct Serialize<UnevaluatedCalcSize> {
    void operator()(StringBuilder& builder, const CSS::SerializationContext& context, const ComputedStyle&, const UnevaluatedCalcSize& value)
    {
        CSS::serializationForCSS(builder, context, toCSSCalcSizeFunction(protect(value.calcSize())));
    }
};

template<> struct CSSValueCreation<UnevaluatedCalcSize> {
    Ref<CSSValue> operator()(CSSValuePool&, const ComputedStyle&, const UnevaluatedCalcSize& value)
    {
        return CSSCalcSizeValue::create(toCSSCalcSizeFunction(protect(value.calcSize())));
    }
};

} // namespace WebCore::Style
