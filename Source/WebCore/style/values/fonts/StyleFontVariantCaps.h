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

#include <WebCore/StyleValueTypes.h>

namespace WebCore::Style {

// <'font-variant-caps'> = normal | small-caps | all-small-caps | petite-caps | all-petite-caps | unicase | titling-caps
// https://drafts.csswg.org/css-fonts-4/#propdef-font-variant-caps
enum class FontVariantCaps : uint8_t {
    Normal,
    Small,
    AllSmall,
    Petite,
    AllPetite,
    Unicase,
    Titling,
};

// MARK: - Value Representation

template<> struct ValueRepresentation<FontVariantCaps> {
    template<typename... F> constexpr decltype(auto) operator()(FontVariantCaps value, NOESCAPE F&&... f)
    {
        auto visitor = WTF::makeVisitor(std::forward<F>(f)...);
        switch (value) {
        case FontVariantCaps::Normal:
            return visitor(CSS::Keyword::Normal { });
        case FontVariantCaps::Small:
            return visitor(CSS::Keyword::SmallCaps { });
        case FontVariantCaps::AllSmall:
            return visitor(CSS::Keyword::AllSmallCaps { });
        case FontVariantCaps::Petite:
            return visitor(CSS::Keyword::PetiteCaps { });
        case FontVariantCaps::AllPetite:
            return visitor(CSS::Keyword::AllPetiteCaps { });
        case FontVariantCaps::Unicase:
            return visitor(CSS::Keyword::Unicase { });
        case FontVariantCaps::Titling:
            return visitor(CSS::Keyword::TitlingCaps { });
        }
        RELEASE_ASSERT_NOT_REACHED_UNDER_CONSTEXPR_CONTEXT();
    }
};

} // namespace WebCore::Style
