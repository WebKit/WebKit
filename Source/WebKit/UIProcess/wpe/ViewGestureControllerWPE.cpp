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
#include "ViewGestureController.h"

#include "WebBackForwardListItem.h"
#include "WebPageProxy.h"

// WPE only uses ViewGestureController for the magnification gesture. The navigation swipe is not supported.

namespace WebKit {
using namespace WebCore;

void ViewGestureController::platformInitialize()
{
    setSwipeGestureEnabled(false);
}

void ViewGestureController::platformTeardown()
{
}

bool ViewGestureController::PendingSwipeTracker::scrollEventCanStartSwipe(PlatformScrollEvent)
{
    return false;
}

bool ViewGestureController::PendingSwipeTracker::scrollEventCanEndSwipe(PlatformScrollEvent)
{
    return false;
}

bool ViewGestureController::PendingSwipeTracker::scrollEventCanInfluenceSwipe(PlatformScrollEvent)
{
    return false;
}

FloatSize ViewGestureController::PendingSwipeTracker::scrollEventGetScrollingDeltas(PlatformScrollEvent)
{
    return { };
}

void ViewGestureController::trackSwipeGesture(PlatformScrollEvent, SwipeDirection, RefPtr<WebBackForwardListItem>)
{
}

void ViewGestureController::removeSwipeSnapshot()
{
    m_snapshotRemovalTracker->reset();
}

} // namespace WebKit
