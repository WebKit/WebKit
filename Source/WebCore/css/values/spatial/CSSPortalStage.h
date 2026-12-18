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

#if ENABLE(SPATIAL_PORTAL)

#include "CSSPrimitiveNumeric.h"

namespace WebCore::CSS {

struct PortalStageEdge : ValueOrKeyword<Length<>, Keyword::Auto> {
    using Base::Base;
    using Length = typename Base::Value;

    bool isAuto() const { return isKeyword(); }
};

struct PortalStageDepth {
    PortalStageDepth(PortalStageEdge back, std::optional<PortalStageEdge> front)
        : back { WTF::move(back) }
    {
        if (front && !front->isAuto())
            this->front = WTF::move(front);
    }

    bool isAuto() const { return back.isAuto() && !front; }

    bool operator==(const PortalStageDepth&) const = default;

    PortalStageEdge back;
    std::optional<PortalStageEdge> front;
};

template<size_t I> const auto& get(const PortalStageDepth& value LIFETIME_BOUND)
{
    if constexpr (!I)
        return value.back;
    else if constexpr (I == 1)
        return value.front;
}

struct PortalStage {
    using Sides = MinimallySerializingSpaceSeparatedRectEdges<PortalStageEdge>;

    PortalStage(Keyword::Auto keyword)
        : sides { PortalStageEdge { keyword } }
    {
    }

    PortalStage(Sides sides, std::optional<PortalStageDepth> depth)
        : sides { WTF::move(sides) }
    {
        if (depth && !depth->isAuto())
            this->depth = WTF::move(depth);
    }

    bool operator==(const PortalStage&) const = default;

    Sides sides;
    std::optional<PortalStageDepth> depth;
};

template<size_t I> const auto& get(const PortalStage& value LIFETIME_BOUND)
{
    if constexpr (!I)
        return value.sides;
    else if constexpr (I == 1)
        return value.depth;
}

template<> struct CSSValueCreation<PortalStage> {
    auto operator()(CSSValuePool&, const PortalStage&) -> Ref<CSSValue>;
};

} // namespace WebCore::CSS

DEFINE_VARIANT_LIKE_CONFORMANCE(WebCore::CSS::PortalStageEdge)
DEFINE_SPACE_SEPARATED_TUPLE_LIKE_CONFORMANCE(WebCore::CSS::PortalStageDepth, 2)
DEFINE_SLASH_SEPARATED_TUPLE_LIKE_CONFORMANCE(WebCore::CSS::PortalStage, 2)

#endif // ENABLE(SPATIAL_PORTAL)
