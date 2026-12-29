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

#pragma once

#include <WebCore/ExpansionBehavior.h>
#include <WebCore/TextRun.h>
#include <span>
#include <wtf/Forward.h>

namespace WebCore {

// Distributes the extra width from justification evenly over a run's expansion opportunities.
class TextExpansion {
public:
    struct Opportunities {
        unsigned count { 0 };
        bool forbidsExpansionAfterRun { false };
    };
    static Opportunities opportunities(StringView, TextDirection, ExpansionBehavior);

    enum class Order : bool { Logical, Visual };

    TextExpansion(const TextRun&, Order);

    float remaining() const { return m_remaining; }

    struct Amounts {
        float left { 0 };
        float right { 0 };
    };
    Amounts expand(char32_t, bool isLeftmostCharacter, bool isRightmostCharacter);

private:
    static Opportunities opportunities(std::span<const Latin1Character>, TextDirection, ExpansionBehavior);
    static Opportunities opportunities(std::span<const char16_t>, TextDirection, ExpansionBehavior);
    static float amountPerOpportunity(const TextRun&);

    float m_remaining;
    float m_amountPerOpportunity;
    ExpansionBehavior m_behavior;
    TextDirection m_direction;
    Order m_order;
    bool m_isAfterExpansion;
};

} // namespace WebCore
