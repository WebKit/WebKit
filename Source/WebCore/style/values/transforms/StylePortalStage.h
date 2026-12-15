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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <WebCore/StylePrimitiveNumericTypes.h>
#include <WebCore/StyleValueTypes.h>
#include <WebCore/StyleZoomPrimitives.h>
#include <optional>

namespace WebCore::Style {

// <'portal-stage'> = [ auto | <length> ]{1,4} [ / [ auto | <length> ]{1,2} ]?
// https://webkit.github.io/explainers/css-spatial/Overview.html#propdef-portal-stage

struct PortalStageSide : ValueOrKeyword<Length<>, CSS::Keyword::Auto> {
    using Base::Base;
    using Length = typename Base::Value;

    bool isAuto() const { return isKeyword(); }
    bool isLength() const { return isValue(); }
    std::optional<Length> tryLength() const { return tryValue(); }
};

struct PortalStage {
    using Side = PortalStageSide;
    using Sides = MinimallySerializingSpaceSeparatedRectEdges<Side>;
    using Depth = MinimallySerializingSpaceSeparatedPair<Side>;

    Sides edges { CSS::Keyword::Auto { } };
    std::optional<Depth> depth { };

    PortalStage(CSS::Keyword::Auto)
    {
    }

    PortalStage(PortalStageSide top, PortalStageSide right, PortalStageSide bottom, PortalStageSide left, PortalStageSide back, PortalStageSide front)
        : edges { top, right, bottom, left }
    {
        if (!back.isAuto() || !front.isAuto())
            depth = Depth { back, front };
    }

    const PortalStageSide& top() const LIFETIME_BOUND { return edges.top(); }
    const PortalStageSide& right() const LIFETIME_BOUND { return edges.right(); }
    const PortalStageSide& bottom() const LIFETIME_BOUND { return edges.bottom(); }
    const PortalStageSide& left() const LIFETIME_BOUND { return edges.left(); }
    PortalStageSide back() const { return depth ? depth->first() : PortalStageSide { CSS::Keyword::Auto { } }; }
    PortalStageSide front() const { return depth ? depth->second() : PortalStageSide { CSS::Keyword::Auto { } }; }

    bool operator==(const PortalStage&) const = default;
};

template<size_t I> const auto& get(const PortalStage& value LIFETIME_BOUND)
{
    if constexpr (!I)
        return value.edges;
    else if constexpr (I == 1)
        return value.depth;
}

// MARK: - Conversion

template<> struct CSSValueConversion<PortalStage> {
    auto operator()(BuilderState&, const CSSValue&) -> PortalStage;
};

template<> struct CSSValueCreation<PortalStage> {
    Ref<CSSValue> operator()(CSSValuePool&, const Style::ComputedStyle&, const PortalStage&);
};

// MARK: - Blending

template<> struct Blending<PortalStage> {
    auto canBlend(const PortalStage&, const PortalStage&) -> bool;
    auto blend(const PortalStage&, const PortalStage&, const BlendingContext&) -> PortalStage;
};

} // namespace WebCore::Style

DEFINE_VARIANT_LIKE_CONFORMANCE(WebCore::Style::PortalStageSide)
DEFINE_SLASH_SEPARATED_TUPLE_LIKE_CONFORMANCE(WebCore::Style::PortalStage, 2)
