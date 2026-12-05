/*
 * Copyright (C) 2026 Igalia S.L.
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
#include "TouchActionPanFilter.h"

#include <cmath>

namespace WebKit {
using namespace WebCore;

static bool allowsPanX(OptionSet<TouchAction> touchActions)
{
    return touchActions.containsAny({ TouchAction::Auto, TouchAction::Manipulation, TouchAction::PanX });
}

static bool allowsPanY(OptionSet<TouchAction> touchActions)
{
    return touchActions.containsAny({ TouchAction::Auto, TouchAction::Manipulation, TouchAction::PanY });
}

bool TouchActionPanFilter::filter(OptionSet<TouchAction> touchActions, Phase phase, double& deltaX, double& deltaY)
{
    bool canPanX = allowsPanX(touchActions);
    bool canPanY = allowsPanY(touchActions);

    if (phase == Phase::Begin)
        m_state = State::Idle;

    if (m_state == State::Idle) {
        bool isHorizontal = std::abs(deltaX) > std::abs(deltaY);
        bool isVertical = std::abs(deltaY) > std::abs(deltaX);
        bool canScroll = (canPanX || canPanY) && !(isHorizontal && !canPanX) && !(isVertical && !canPanY);
        m_state = canScroll ? State::Scrolling : State::Dropped;
    }

    bool wasScrolling = m_state == State::Scrolling;
    if (phase == Phase::End)
        m_state = State::Idle;
    if (!wasScrolling)
        return false;

    if (!canPanX)
        deltaX = 0;
    if (!canPanY)
        deltaY = 0;
    return canPanX || canPanY || phase == Phase::End;
}

} // namespace WebKit
