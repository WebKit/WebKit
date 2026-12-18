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

#if ENABLE(SPATIAL_PORTAL)

#include <WebCore/StylePrimitiveNumericTypes.h>
#include <WebCore/StyleValueTypes.h>

namespace WebCore {

namespace CSS {
struct PortalStage;
struct PortalStageEdge;
}

namespace Style {

struct PortalStageEdge : ValueOrKeyword<Length<>, CSS::Keyword::Auto> {
    using Base::Base;
    using Length = typename Base::Value;

    bool isAuto() const { return isKeyword(); }
    std::optional<Length> tryLength() const { return tryValue(); }
};

struct PortalStageDepth {
    PortalStageEdge back;
    PortalStageEdge front;

    bool operator==(const PortalStageDepth&) const = default;
};

template<size_t I> const auto& get(const PortalStageDepth& value LIFETIME_BOUND)
{
    if constexpr (!I)
        return value.back;
    else if constexpr (I == 1)
        return value.front;
}

// <'portal-stage'> = [ auto | <length> ]{1,4} [ / [ auto | <length> ]{1,2} ]?
// https://drafts.csswg.org/css-spatial-1/#propdef-portal-stage
struct PortalStage {
    using Edge = PortalStageEdge;
    using Sides = MinimallySerializingSpaceSeparatedRectEdges<Edge>;
    using Depth = PortalStageDepth;

    PortalStage(CSS::Keyword::Auto keyword)
        : sides { Edge { keyword } }
        , depth { Edge { keyword }, Edge { keyword } }
    {
    }

    PortalStage(Sides sides, Depth depth)
        : sides { WTF::move(sides) }
        , depth { WTF::move(depth) }
    {
    }

    const Edge& top() const LIFETIME_BOUND { return sides.top(); }
    const Edge& right() const LIFETIME_BOUND { return sides.right(); }
    const Edge& bottom() const LIFETIME_BOUND { return sides.bottom(); }
    const Edge& left() const LIFETIME_BOUND { return sides.left(); }
    const Edge& back() const LIFETIME_BOUND { return depth.back; }
    const Edge& front() const LIFETIME_BOUND { return depth.front; }

    bool operator==(const PortalStage&) const = default;

    Sides sides;
    Depth depth;
};

template<size_t I> const auto& get(const PortalStage& value LIFETIME_BOUND)
{
    if constexpr (!I)
        return value.sides;
    else if constexpr (I == 1)
        return value.depth;
}

// MARK: - Conversion

DEFINE_TYPE_MAPPING(CSS::PortalStageEdge, PortalStageEdge);
DEFINE_TYPE_MAPPING(CSS::PortalStage, PortalStage);

template<> struct ToCSS<PortalStage> {
    auto operator()(const PortalStage&, const ComputedStyle&) -> CSS::PortalStage;
};

template<> struct ToStyle<CSS::PortalStage> {
    auto operator()(const CSS::PortalStage&, const BuilderState&) -> PortalStage;
};

template<> struct CSSValueConversion<PortalStage> {
    auto operator()(BuilderState&, const CSSValue&) -> PortalStage;
};

// `PortalStage` is special-cased to return a `CSSPortalStageValue`.
template<> struct CSSValueCreation<PortalStage> {
    auto operator()(CSSValuePool&, const ComputedStyle&, const PortalStage&) -> Ref<CSSValue>;
};

// MARK: - Serialization

template<> struct Serialize<PortalStage> {
    void operator()(StringBuilder&, const CSS::SerializationContext&, const ComputedStyle&, const PortalStage&);
};

// MARK: - Blending

template<> struct Blending<PortalStageEdge> {
    bool canBlend(const PortalStageEdge&, const PortalStageEdge&);
    bool requiresInterpolationForAccumulativeIteration(const PortalStageEdge&, const PortalStageEdge&);
    PortalStageEdge blend(const PortalStageEdge&, const PortalStageEdge&, const BlendingContext&);
};

} // namespace Style
} // namespace WebCore

DEFINE_VARIANT_LIKE_CONFORMANCE(WebCore::Style::PortalStageEdge)
DEFINE_SPACE_SEPARATED_TUPLE_LIKE_CONFORMANCE(WebCore::Style::PortalStageDepth, 2)
DEFINE_SLASH_SEPARATED_TUPLE_LIKE_CONFORMANCE(WebCore::Style::PortalStage, 2)

#endif // ENABLE(SPATIAL_PORTAL)
