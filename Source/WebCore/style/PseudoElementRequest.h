/*
 * Copyright (C) 2024 Apple Inc. All rights reserved.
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

#include "PseudoElementIdentifier.h"
#include "RenderStyleConstants.h"
#include "StyleScrollbarState.h"
#include <wtf/text/AtomString.h>

namespace WebCore::Style {

class PseudoElementRequest {
public:
    PseudoElementRequest(PseudoElementType type, std::optional<StyleScrollbarState> scrollbarState = std::nullopt)
        : m_identifier({ type })
        , m_scrollbarState(scrollbarState)
    {
    }

    PseudoElementRequest(PseudoElementType type, const AtomString& nameOrPart)
        : m_identifier({ type, nameOrPart })
    {
        ASSERT(type == PseudoElementType::Highlight || type == PseudoElementType::ViewTransitionGroup || type == PseudoElementType::ViewTransitionImagePair || type == PseudoElementType::ViewTransitionOld || type == PseudoElementType::ViewTransitionNew);
    }

    PseudoElementRequest(const PseudoElementIdentifier& pseudoElementIdentifier)
        : m_identifier(pseudoElementIdentifier)
    {
    }

    static PseudoElementRequest markerOfPseudoElement(PseudoElementType originatingPseudoElementType)
    {
        ASSERT(originatingPseudoElementType == PseudoElementType::Before || originatingPseudoElementType == PseudoElementType::After);
        PseudoElementRequest request(PseudoElementType::Marker);
        request.m_originatingPseudoElementType = originatingPseudoElementType;
        return request;
    }

    const PseudoElementIdentifier& identifier() const LIFETIME_BOUND { return m_identifier; }
    PseudoElementType type() const { return m_identifier.type; }
    const AtomString& nameOrPart() const LIFETIME_BOUND { return m_identifier.nameOrPart; }
    const std::optional<StyleScrollbarState>& scrollbarState() const LIFETIME_BOUND { return m_scrollbarState; }
    std::optional<PseudoElementType> originatingPseudoElementType() const { return m_originatingPseudoElementType; }

private:
    PseudoElementIdentifier m_identifier;
    std::optional<StyleScrollbarState> m_scrollbarState;
    std::optional<PseudoElementType> m_originatingPseudoElementType;
};

} // namespace WebCore
