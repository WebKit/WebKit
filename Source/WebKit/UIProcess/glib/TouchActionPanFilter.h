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

#pragma once

#include <WebCore/TouchAction.h>
#include <wtf/OptionSet.h>

namespace WebKit {

// Applies the CSS touch-action property to the scroll of a touch pan. As in Chromium, the direction of
// the first movement decides whether the pan scrolls at all, and the pan never scrolls in a direction
// that the touch actions don't allow.
class TouchActionPanFilter {
public:
    enum class Phase : uint8_t { Begin, Update, End };

    // Returns whether the event of the pan should be sent, after zeroing its deltas in the directions
    // that the touch actions don't allow. A pan begins with a Begin event or, when the view doesn't
    // send one, with the first event after the previous pan ended.
    bool filter(OptionSet<WebCore::TouchAction>, Phase, double& deltaX, double& deltaY);

private:
    enum class State : uint8_t { Idle, Scrolling, Dropped };
    State m_state { State::Idle };
};

} // namespace WebKit
