/*
 * Copyright (C) 2016 Apple Inc. All rights reserved.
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

WI.MemoryInstrument = class MemoryInstrument extends WI.Instrument
{
    // Protected

    get timelineRecordType()
    {
        return WI.TimelineRecord.Type.Memory;
    }

    startInstrumentation(initiatingTarget)
    {
        let target = WI.assumingMainTarget();
        if (target === initiatingTarget)
            return;

        WI.timelineManager.willStartTrackingForTarget(target, "Memory");
        target.MemoryAgent.startTracking();
    }

    startInstrumentationForTarget(target)
    {
        // Nothing to do, a page target that replaces the main target is instrumented once it leads its process.
    }

    startInstrumentationForProcessLeader(target)
    {
        // FIXME: <https://webkit.org/b/333645> Only the main target is instrumented, so the Memory timeline leaves out
        // cross-origin iframes.
        if (target !== WI.mainTarget || WI.timelineManager.isTrackingDomainForTarget(target, "Memory"))
            return;

        WI.timelineManager.willStartTrackingForTarget(target, "Memory");
        target.MemoryAgent.startTracking();
    }

    stopInstrumentation()
    {
        // Nothing to do, TimelineManager stops every domain that is tracking.
    }
};
