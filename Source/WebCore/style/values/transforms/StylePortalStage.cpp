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

#include "AnimationUtilities.h"
#include "CSSKeywordValue.h"
#include "CSSPrimitiveValue.h"
#include "CSSValueList.h"
#include "StyleBuilderChecking.h"
#include "StylePrimitiveNumericTypes+Blending.h"
#include "StylePrimitiveNumericTypes+CSSValueConversion.h"
#include "StylePrimitiveNumericTypes+CSSValueCreation.h"

namespace WebCore::Style {

static PortalStageSide convertStageSide(BuilderState& state, const CSSValue& value)
{
    if (auto* keywordValue = dynamicDowncast<CSSKeywordValue>(value)) {
        if (keywordValue->valueID() == CSSValueID::Auto)
            return CSS::Keyword::Auto { };
        state.setCurrentPropertyInvalidAtComputedValueTime();
        return CSS::Keyword::Auto { };
    }

    RefPtr primitiveValue = requiredDowncast<CSSPrimitiveValue>(state, value);
    if (!primitiveValue || !primitiveValue->isLength()) {
        state.setCurrentPropertyInvalidAtComputedValueTime();
        return CSS::Keyword::Auto { };
    }

    return toStyleFromCSSValue<PortalStageSide::Length>(state, *primitiveValue);
}

static std::array<PortalStageSide, 4> convertStageEdges(BuilderState& state, const CSSValue& value)
{
    if (auto* list = dynamicDowncast<CSSValueList>(value)) {
        auto count = list->size();
        if (count >= 1 && count <= 4) {
            auto top = convertStageSide(state, (*list)[0]);
            auto right = count >= 2 ? convertStageSide(state, (*list)[1]) : top;
            auto bottom = count >= 3 ? convertStageSide(state, (*list)[2]) : top;
            auto left = count >= 4 ? convertStageSide(state, (*list)[3]) : right;
            return { top, right, bottom, left };
        }
        state.setCurrentPropertyInvalidAtComputedValueTime();
        return { CSS::Keyword::Auto { }, CSS::Keyword::Auto { }, CSS::Keyword::Auto { }, CSS::Keyword::Auto { } };
    }

    auto all = convertStageSide(state, value);
    return { all, all, all, all };
}

static std::pair<PortalStageSide, PortalStageSide> convertStageDepth(BuilderState& state, const CSSValue& value)
{
    if (auto* list = dynamicDowncast<CSSValueList>(value)) {
        auto count = list->size();
        if (count >= 1 && count <= 2) {
            auto back = convertStageSide(state, (*list)[0]);
            auto front = count == 2 ? convertStageSide(state, (*list)[1]) : back;
            return { back, front };
        }
        state.setCurrentPropertyInvalidAtComputedValueTime();
        return { CSS::Keyword::Auto { }, CSS::Keyword::Auto { } };
    }

    auto both = convertStageSide(state, value);
    return { both, both };
}

auto CSSValueConversion<PortalStage>::operator()(BuilderState& state, const CSSValue& value) -> PortalStage
{
    if (auto* list = dynamicDowncast<CSSValueList>(value); list && list->separator() == CSSValueList::ValueSeparator::Slash) {
        if (list->size() != 2) {
            state.setCurrentPropertyInvalidAtComputedValueTime();
            return CSS::Keyword::Auto { };
        }
        auto [top, right, bottom, left] = convertStageEdges(state, (*list)[0]);
        auto [back, front] = convertStageDepth(state, (*list)[1]);
        return PortalStage { top, right, bottom, left, back, front };
    }

    auto [top, right, bottom, left] = convertStageEdges(state, value);
    return PortalStage { top, right, bottom, left, CSS::Keyword::Auto { }, CSS::Keyword::Auto { } };
}

static Ref<CSSValue> createStageEdgesCSSValue(CSSValuePool& pool, const Style::ComputedStyle& style, const PortalStage& stage)
{
    auto& top = stage.top();
    auto& right = stage.right();
    auto& bottom = stage.bottom();
    auto& left = stage.left();

    if (left == right && bottom == top && right == top)
        return createCSSValue(pool, style, top);

    CSSValueListBuilder list;
    list.append(createCSSValue(pool, style, top));
    list.append(createCSSValue(pool, style, right));
    if (left != right || bottom != top) {
        list.append(createCSSValue(pool, style, bottom));
        if (left != right)
            list.append(createCSSValue(pool, style, left));
    }
    return CSSValueList::createSpaceSeparated(WTF::move(list));
}

Ref<CSSValue> CSSValueCreation<PortalStage>::operator()(CSSValuePool& pool, const Style::ComputedStyle& style, const PortalStage& stage)
{
    Ref edgesValue = createStageEdgesCSSValue(pool, style, stage);
    if (!stage.depth)
        return edgesValue;

    Ref<CSSValue> depthValue = [&] -> Ref<CSSValue> {
        if (stage.front() == stage.back())
            return createCSSValue(pool, style, stage.back());
        return CSSValueList::createSpaceSeparated(
            createCSSValue(pool, style, stage.back()),
            createCSSValue(pool, style, stage.front())
        );
    }();
    return CSSValueList::createSlashSeparated(WTF::move(edgesValue), WTF::move(depthValue));
}

static bool canBlendStageSide(const PortalStageSide& from, const PortalStageSide& to)
{
    return from.isAuto() == to.isAuto();
}

static PortalStageSide blendStageSide(const PortalStageSide& from, const PortalStageSide& to, const BlendingContext& context)
{
    if (from.isAuto() || to.isAuto())
        return context.progress < 0.5 ? from : to;
    return Style::blend(*from.tryLength(), *to.tryLength(), context);
}

auto Blending<PortalStage>::canBlend(const PortalStage& from, const PortalStage& to) -> bool
{
    return canBlendStageSide(from.top(), to.top())
        || canBlendStageSide(from.right(), to.right())
        || canBlendStageSide(from.bottom(), to.bottom())
        || canBlendStageSide(from.left(), to.left())
        || canBlendStageSide(from.back(), to.back())
        || canBlendStageSide(from.front(), to.front());
}

auto Blending<PortalStage>::blend(const PortalStage& from, const PortalStage& to, const BlendingContext& context) -> PortalStage
{
    return PortalStage {
        blendStageSide(from.top(), to.top(), context),
        blendStageSide(from.right(), to.right(), context),
        blendStageSide(from.bottom(), to.bottom(), context),
        blendStageSide(from.left(), to.left(), context),
        blendStageSide(from.back(), to.back(), context),
        blendStageSide(from.front(), to.front(), context),
    };
}

} // namespace WebCore::Style
