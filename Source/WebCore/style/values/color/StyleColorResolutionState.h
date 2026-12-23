/*
 * Copyright (C) 2023 Apple Inc. All rights reserved.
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

#pragma once

#include "CSSToLengthConversionData.h"
#include <wtf/ForbidHeapAllocation.h>

namespace WebCore {

class Document;

namespace Style {

class ComputedStyle;
enum class ForVisitedLink : bool;

// Used to resolve a CSS::Color to a Style::Color during style building.

struct ColorResolutionState {
    WTF_FORBID_HEAP_ALLOCATION;
public:
    const Document& document;
    const CheckedRef<const ComputedStyle> style;
    const CheckedPtr<const ComputedStyle> parentStyle;
    CSSToLengthConversionData conversionData;
    CSSPropertyID resolvingProperty;
    ForVisitedLink forVisitedLink;
    WebCore::Color bodyTextColor;
    WebCore::Color bodyTextRenderingColor;

    unsigned nestingLevel = 0;
};

// RAII helper to increment/decrement nesting level.
struct ColorResolutionStateNester {
    WTF_FORBID_HEAP_ALLOCATION;
public:
    ColorResolutionStateNester(ColorResolutionState& state)
        : state { state }
    {
        state.nestingLevel++;
    }

    ~ColorResolutionStateNester()
    {
        state.nestingLevel--;
    }

    ColorResolutionState& state;
};

} // namespace Style
} // namespace WebCore
