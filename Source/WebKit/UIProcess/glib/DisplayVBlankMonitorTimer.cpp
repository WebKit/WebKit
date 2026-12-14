/*
 * Copyright (C) 2023 Igalia S.L.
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
#include "DisplayVBlankMonitorTimer.h"

#include "ScreenManager.h"
#include <WebCore/AnimationFrameRate.h>
#include <chrono>
#include <thread>

#if PLATFORM(WPE)
#include "WPEUtilities.h"
#endif

namespace WebKit {

static unsigned refreshRateForDisplay(PlatformDisplayID displayID)
{
#if PLATFORM(WPE)
    // The legacy API does not use a WPEDisplay, so there is no screen to query and the ScreenManager
    // must not be created, since its constructor requires the primary display.
    if (!WKWPE::isUsingWPEPlatformAPI()) {
        UNUSED_PARAM(displayID);
        return WebCore::FullSpeedFramesPerSecond;
    }
#endif
#if PLATFORM(GTK) || ENABLE(WPE_PLATFORM)
    if (RefPtr screen = ScreenManager::singleton().screen(displayID)) {
        if (auto rate = screen->refreshRate())
            return rate;
    }
#endif
    return WebCore::FullSpeedFramesPerSecond;
}

std::unique_ptr<DisplayVBlankMonitor> DisplayVBlankMonitorTimer::create(PlatformDisplayID displayID)
{
    return makeUnique<DisplayVBlankMonitorTimer>(refreshRateForDisplay(displayID));
}

DisplayVBlankMonitorTimer::DisplayVBlankMonitorTimer(unsigned refreshRate)
    : DisplayVBlankMonitorThreaded(refreshRate)
{
}

bool DisplayVBlankMonitorTimer::waitForVBlank() const
{
    auto period = std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(1.0 / m_refreshRate));
    auto now = std::chrono::steady_clock::now();

    // Restart the schedule after a stop or a long stall instead of catching up.
    if (!m_nextVBlank.time_since_epoch().count() || now - m_nextVBlank > period)
        m_nextVBlank = now;
    m_nextVBlank += period;

    std::this_thread::sleep_until(m_nextVBlank);
    return true;
}

} // namespace WebKit
