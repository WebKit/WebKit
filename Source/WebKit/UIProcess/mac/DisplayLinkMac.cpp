/*
 * Copyright (C) 2018-2022 Apple Inc. All rights reserved.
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
#include "DisplayLink.h"

#if HAVE(DISPLAY_LINK)

#include "Logging.h"
#include <cmath>
#include <wtf/ProcessPrivilege.h>
#include <wtf/RunLoop.h>
#include <wtf/text/TextStream.h>

namespace WebKit {

using namespace WebCore;

static RetainPtr<CVDisplayLinkRef> createDisplayLinkWithDisplay(CGDirectDisplayID displayID)
{
    CVDisplayLinkRef displayLink = nullptr;
ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    CVReturn error = CVDisplayLinkCreateWithCGDisplay(displayID, &displayLink);
ALLOW_DEPRECATED_DECLARATIONS_END
    if (error) {
        RELEASE_LOG_FAULT(DisplayLink, "Could not create a display link for display %u: error %d", displayID, error);
        return nullptr;
    }
    return adoptCF(displayLink);
}

void DisplayLink::platformInitialize()
{
    // FIXME: We can get here with displayID == 0 (webkit.org/b/212120), in which case CVDisplayLinkCreateWithCGDisplay()
    // probably defaults to the main screen.
    ASSERT(hasProcessPrivilege(ProcessPrivilege::CanCommunicateWithWindowServer));
    m_displayLink = createDisplayLinkWithDisplay(m_displayID);
    if (!m_displayLink)
        return;

ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    auto error = CVDisplayLinkSetOutputCallback(m_displayLink.get(), displayLinkCallback, this);
ALLOW_DEPRECATED_DECLARATIONS_END
    if (error) {
        RELEASE_LOG_FAULT(DisplayLink, "DisplayLink: Could not set the display link output callback for display %u: error %d", m_displayID, error);
        return;
    }

    m_displayNominalFramesPerSecond = nominalFramesPerSecondFromDisplayLink(m_displayLink.get());
}

void DisplayLink::platformFinalize()
{
    ASSERT(hasProcessPrivilege(ProcessPrivilege::CanCommunicateWithWindowServer));
    ASSERT(m_displayLink);
    if (!m_displayLink)
        return;

ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    CVDisplayLinkStop(m_displayLink.get());
    m_displayLink = nullptr;
ALLOW_DEPRECATED_DECLARATIONS_END
}

FramesPerSecond DisplayLink::nominalFramesPerSecondFromDisplayLink(CVDisplayLinkRef displayLink)
{
ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    CVTime refreshPeriod = CVDisplayLinkGetNominalOutputVideoRefreshPeriod(displayLink);
ALLOW_DEPRECATED_DECLARATIONS_END
    if (!refreshPeriod.timeValue)
        return FullSpeedFramesPerSecond;

    FramesPerSecond result = round((double)refreshPeriod.timeScale / (double)refreshPeriod.timeValue);
    return result ?: FullSpeedFramesPerSecond;
}

bool DisplayLink::displayPropertiesChanged()
{
    if (!m_displayLink)
        return false;

    return setNominalFramesPerSecond(nominalFramesPerSecondFromDisplayLink(m_displayLink.get()));
}

bool DisplayLink::setNominalFramesPerSecondForTesting(FramesPerSecond framesPerSecond)
{
    return setNominalFramesPerSecond(framesPerSecond);
}

bool DisplayLink::setNominalFramesPerSecond(FramesPerSecond framesPerSecond)
{
    ASSERT(RunLoop::isMain());

    if (framesPerSecond == m_displayNominalFramesPerSecond)
        return false;

    RELEASE_LOG(DisplayLink, "DisplayLink %p for display %u: nominal refresh rate changed from %u to %u fps", this, m_displayID, m_displayNominalFramesPerSecond, framesPerSecond);

    Locker locker { m_clientsLock };
    m_displayNominalFramesPerSecond = framesPerSecond;
    m_currentUpdate = { 0, framesPerSecond };
    return true;
}

bool DisplayLink::platformIsRunning() const
{
ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    return CVDisplayLinkIsRunning(m_displayLink.get());
ALLOW_DEPRECATED_DECLARATIONS_END
}

void DisplayLink::platformStart()
{
ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    CVReturn error = CVDisplayLinkStart(m_displayLink.get());
ALLOW_DEPRECATED_DECLARATIONS_END
    if (error)
        RELEASE_LOG_FAULT(DisplayLink, "DisplayLink: Could not start the display link: %d", error);
}

void DisplayLink::platformStop()
{
ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    CVDisplayLinkStop(m_displayLink.get());
ALLOW_DEPRECATED_DECLARATIONS_END
}

// inNow is the time the callback ran, so it isn't jitter-free. inOutputTime is a future display refresh
// that lands exactly on the refresh grid. We step back from it by whole refresh periods to the most recent
// refresh at or before now. The result is jitter-free, never ahead of the current time, and the same
// quantity as CADisplayLink's timestamp.
static MonotonicTime displayLinkTimestampFromOutputTime(const CVTimeStamp* inOutputTime)
{
    auto now = MonotonicTime::now();
    constexpr CVTimeStampFlags requiredFlags = kCVTimeStampHostTimeValid | kCVTimeStampVideoRefreshPeriodValid;
    if (!inOutputTime || (inOutputTime->flags & requiredFlags) != requiredFlags || !inOutputTime->videoTimeScale || !inOutputTime->videoRefreshPeriod)
        return now;

    auto outputRefreshTime = MonotonicTime::fromMachAbsoluteTime(inOutputTime->hostTime);
    Seconds refreshPeriod { static_cast<double>(inOutputTime->videoRefreshPeriod) / inOutputTime->videoTimeScale };
    double periodsAhead = std::max(0.0, std::ceil((outputRefreshTime - now) / refreshPeriod));
    return outputRefreshTime - refreshPeriod * periodsAhead;
}

CVReturn DisplayLink::displayLinkCallback(CVDisplayLinkRef displayLinkRef, const CVTimeStamp* /* inNow */, const CVTimeStamp* inOutputTime, CVOptionFlags, CVOptionFlags*, void* data)
{
    static_cast<DisplayLink*>(data)->notifyObserversDisplayDidRefresh(displayLinkTimestampFromOutputTime(inOutputTime));
    return kCVReturnSuccess;
}

} // namespace WebKit

#endif // HAVE(DISPLAY_LINK)
