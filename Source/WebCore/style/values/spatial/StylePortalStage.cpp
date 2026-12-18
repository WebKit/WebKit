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

#include "config.h"
#include "StylePortalStage.h"

#if ENABLE(SPATIAL_PORTAL)

#include "AnimationUtilities.h"
#include "CSSKeywordValueInlines.h"
#include "CSSPortalStageValue.h"
#include "CSSPrimitiveNumericTypes+Serialization.h"
#include "CSSPrimitiveValue.h"
#include "StyleBuilderChecking.h"
#include "StylePrimitiveNumericTypes+Blending.h"
#include "StylePrimitiveNumericTypes+CSSValueConversion.h"
#include "StylePrimitiveNumericTypes+CSSValueCreation.h"

namespace WebCore::Style {

// MARK: - Conversion

auto ToCSS<PortalStage>::operator()(const PortalStage& value, const ComputedStyle& style) -> CSS::PortalStage
{
    return {
        toCSS(value.sides, style),
        CSS::PortalStageDepth { toCSS(value.back(), style), toCSS(value.front(), style) },
    };
}

auto ToStyle<CSS::PortalStage>::operator()(const CSS::PortalStage& value, const BuilderState& state) -> PortalStage
{
    auto depth = PortalStageDepth { PortalStageEdge { CSS::Keyword::Auto { } }, PortalStageEdge { CSS::Keyword::Auto { } } };
    if (value.depth) {
        depth.back = toStyle(value.depth->back, state);
        if (value.depth->front)
            depth.front = toStyle(*value.depth->front, state);
    }
    return { toStyle(value.sides, state), WTF::move(depth) };
}

auto CSSValueConversion<PortalStage>::operator()(BuilderState& state, const CSSValue& value) -> PortalStage
{
    if (isValueID(value, CSSValueID::Auto))
        return CSS::Keyword::Auto { };

    if (RefPtr stageValue = dynamicDowncast<CSSPortalStageValue>(value))
        return toStyle(stageValue->stage(), state);

    // CSS Typed OM stores a single <length> as a CSSPrimitiveValue, without the CSSPortalStageValue wrapper.
    RefPtr primitiveValue = requiredDowncast<CSSPrimitiveValue>(state, value);
    if (!primitiveValue)
        return CSS::Keyword::Auto { };

    auto stage = PortalStage { CSS::Keyword::Auto { } };
    stage.sides = PortalStageEdge { toStyleFromCSSValue<PortalStageEdge::Length>(state, *primitiveValue) };
    return stage;
}

auto CSSValueCreation<PortalStage>::operator()(CSSValuePool&, const ComputedStyle& style, const PortalStage& value) -> Ref<CSSValue>
{
    return CSSPortalStageValue::create(toCSS(value, style));
}

// MARK: - Serialization

void Serialize<PortalStage>::operator()(StringBuilder& builder, const CSS::SerializationContext& context, const ComputedStyle& style, const PortalStage& value)
{
    CSS::serializationForCSS(builder, context, toCSS(value, style));
}

// MARK: - Blending

auto Blending<PortalStageEdge>::canBlend(const PortalStageEdge& a, const PortalStageEdge& b) -> bool
{
    return a.isAuto() == b.isAuto();
}

auto Blending<PortalStageEdge>::requiresInterpolationForAccumulativeIteration(const PortalStageEdge& a, const PortalStageEdge& b) -> bool
{
    if (a.isAuto() || b.isAuto())
        return a.isAuto() != b.isAuto();
    return Style::requiresInterpolationForAccumulativeIteration(*a.tryLength(), *b.tryLength());
}

auto Blending<PortalStageEdge>::blend(const PortalStageEdge& a, const PortalStageEdge& b, const BlendingContext& context) -> PortalStageEdge
{
    if (context.isDiscrete || a.isAuto() || b.isAuto())
        return context.progress < 0.5 ? a : b;
    return Style::blend(*a.tryLength(), *b.tryLength(), context);
}

} // namespace WebCore::Style

#endif // ENABLE(SPATIAL_PORTAL)
