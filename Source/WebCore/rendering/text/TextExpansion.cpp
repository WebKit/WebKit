/*
 * Copyright (C) 2026 Samuel Weinig <sam@webkit.org>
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
#include "TextExpansion.h"

#include "TextRenderingPolicies.h"
#include <ranges>
#include <unicode/utf16.h>
#include <wtf/text/StringView.h>

namespace WebCore {

auto TextExpansion::opportunities(std::span<const Latin1Character> characters, TextDirection direction, ExpansionBehavior expansionBehavior) -> Opportunities
{
    unsigned count = 0;
    bool isAfterExpansion = expansionBehavior.left == ExpansionBehavior::Behavior::Forbid;
    if (expansionBehavior.left == ExpansionBehavior::Behavior::Force) {
        ++count;
        isAfterExpansion = true;
    }
    auto handleExpansionsForCharacters = [&](const auto& range) {
        for (auto character : range) {
            if (TextRenderingPolicies::treatAsSpace(character)) {
                ++count;
                isAfterExpansion = true;
            } else
                isAfterExpansion = false;
        }
    };

    if (direction == TextDirection::LTR)
        handleExpansionsForCharacters(characters);
    else
        handleExpansionsForCharacters(characters | std::views::reverse);

    if (!isAfterExpansion && expansionBehavior.right == ExpansionBehavior::Behavior::Force) {
        ++count;
        isAfterExpansion = true;
    } else if (isAfterExpansion && expansionBehavior.right == ExpansionBehavior::Behavior::Forbid) {
        ASSERT(count);
        --count;
        isAfterExpansion = false;
    }
    return { count, isAfterExpansion };
}

auto TextExpansion::opportunities(std::span<const char16_t> characters, TextDirection direction, ExpansionBehavior expansionBehavior) -> Opportunities
{
    unsigned count = 0;
    bool isAfterExpansion = expansionBehavior.left == ExpansionBehavior::Behavior::Forbid;
    if (expansionBehavior.left == ExpansionBehavior::Behavior::Force) {
        ++count;
        isAfterExpansion = true;
    }
    if (direction == TextDirection::LTR) {
        for (size_t i = 0; i < characters.size(); ++i) {
            char32_t character = characters[i];
            if (TextRenderingPolicies::treatAsSpace(character)) {
                ++count;
                isAfterExpansion = true;
                continue;
            }
            if (U16_IS_LEAD(character) && i + 1 < characters.size() && U16_IS_TRAIL(characters[i + 1])) {
                character = U16_GET_SUPPLEMENTARY(character, characters[i + 1]);
                ++i;
            }
            if (TextRenderingPolicies::isExpansionOpportunityIdeograph(character)) {
                if (!isAfterExpansion)
                    ++count;
                ++count;
                isAfterExpansion = true;
                continue;
            }
            isAfterExpansion = false;
        }
    } else {
        for (size_t i = characters.size(); i > 0; --i) {
            char32_t character = characters[i - 1];
            if (TextRenderingPolicies::treatAsSpace(character)) {
                ++count;
                isAfterExpansion = true;
                continue;
            }
            if (U16_IS_TRAIL(character) && i > 1 && U16_IS_LEAD(characters[i - 2])) {
                character = U16_GET_SUPPLEMENTARY(characters[i - 2], character);
                --i;
            }
            if (TextRenderingPolicies::isExpansionOpportunityIdeograph(character)) {
                if (!isAfterExpansion)
                    ++count;
                ++count;
                isAfterExpansion = true;
                continue;
            }
            isAfterExpansion = false;
        }
    }
    if (!isAfterExpansion && expansionBehavior.right == ExpansionBehavior::Behavior::Force) {
        ++count;
        isAfterExpansion = true;
    } else if (isAfterExpansion && expansionBehavior.right == ExpansionBehavior::Behavior::Forbid) {
        ASSERT(count);
        --count;
        isAfterExpansion = false;
    }
    return { count, isAfterExpansion };
}

auto TextExpansion::opportunities(StringView stringView, TextDirection direction, ExpansionBehavior expansionBehavior) -> Opportunities
{
    // From left to right, a space has an opportunity after it, and an ideograph has one before and one after it.
    // Adjacent opportunities count as one.
    if (stringView.is8Bit())
        return opportunities(stringView.span8(), direction, expansionBehavior);
    return opportunities(stringView.span16(), direction, expansionBehavior);
}

float TextExpansion::amountPerOpportunity(const TextRun& run)
{
    if (!run.spacing().expansion)
        return 0;

    auto count = opportunities(run.text(), run.direction(), run.spacing().expansionBehavior).count;
    return count ? run.spacing().expansion / count : 0;
}

TextExpansion::TextExpansion(const TextRun& run, Order order)
    : m_remaining(run.spacing().expansion)
    , m_amountPerOpportunity(amountPerOpportunity(run))
    , m_behavior(run.spacing().expansionBehavior)
    , m_direction(run.direction())
    , m_order(order)
    , m_isAfterExpansion(m_behavior.left == ExpansionBehavior::Behavior::Forbid)
{
}

auto TextExpansion::expand(char32_t character, bool isLeftmostCharacter, bool isRightmostCharacter) -> Amounts
{
    using Behavior = ExpansionBehavior::Behavior;

    bool treatAsSpace = TextRenderingPolicies::treatAsSpace(character);
    bool isIdeograph = TextRenderingPolicies::isExpansionOpportunityIdeograph(character);
    bool forceLeft = isLeftmostCharacter && m_behavior.left == Behavior::Force;
    bool forceRight = isRightmostCharacter && m_behavior.right == Behavior::Force;

    // FIXME: Handle negative expansion the same way in both orders.
    bool canExpand = m_order == Order::Logical ? m_remaining > 0 : !!m_remaining;
    if (!canExpand || !(treatAsSpace || isIdeograph || forceLeft || forceRight)) {
        m_isAfterExpansion = false;
        return { };
    }

    bool isLTR = m_direction == TextDirection::LTR;
    bool previousCharacterIsOnLeft = m_order == Order::Visual || isLTR;
    bool forbidLeft = (isLeftmostCharacter && m_behavior.left == Behavior::Forbid) || (m_isAfterExpansion && previousCharacterIsOnLeft);
    bool forbidRight = (isRightmostCharacter && m_behavior.right == Behavior::Forbid) || (m_isAfterExpansion && !previousCharacterIsOnLeft);

    bool expandLeft = forceLeft || ((isIdeograph || (treatAsSpace && !isLTR)) && !forbidLeft);
    bool expandRight = forceRight || ((isIdeograph || (treatAsSpace && isLTR)) && !forbidRight);

    if (m_order == Order::Logical)
        m_isAfterExpansion = isLTR ? expandRight : expandLeft;
    else if (expandRight)
        m_isAfterExpansion = true;

    Amounts amounts {
        .left = expandLeft ? m_amountPerOpportunity : 0,
        .right = expandRight ? m_amountPerOpportunity : 0,
    };
    m_remaining -= amounts.left + amounts.right;
    return amounts;
}

} // namespace WebCore
