/*
 * Copyright (C) 2015 Apple Inc. All rights reserved.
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

WI.Instrument = class Instrument
{
    // Static

    static createForTimelineType(type)
    {
        switch (type) {
        case WI.TimelineRecord.Type.Network:
            return new WI.NetworkInstrument;
        case WI.TimelineRecord.Type.Layout:
            return new WI.LayoutInstrument;
        case WI.TimelineRecord.Type.Script:
            return new WI.ScriptInstrument;
        case WI.TimelineRecord.Type.RenderingFrame:
            return new WI.FPSInstrument;
        case WI.TimelineRecord.Type.CPU:
            return new WI.CPUInstrument;
        case WI.TimelineRecord.Type.Memory:
            return new WI.MemoryInstrument;
        case WI.TimelineRecord.Type.HeapAllocations:
            return new WI.HeapAllocationsInstrument;
        case WI.TimelineRecord.Type.Media:
            return new WI.MediaInstrument;
        case WI.TimelineRecord.Type.Screenshots:
            return new WI.ScreenshotsInstrument;
        case WI.TimelineRecord.Type.UserTiming:
            return new WI.UserTimingInstrument;
        default:
            console.error("Unknown TimelineRecord.Type: " + type);
            return null;
        }
    }

    static startLegacyTimelineAgent(initiatingTarget)
    {
        console.assert(WI.timelineManager._enabled);

        if (WI.Instrument._legacyTimelineAgentStarted)
            return;

        WI.Instrument._legacyTimelineAgentStarted = true;

        for (let target of WI.targets) {
            // The target that started capturing on its own has already started its Timeline domain. Starting it again
            // would make that target ignore its own `console.profileEnd()`, so capturing would not stop.
            if (target === initiatingTarget)
                continue;

            WI.Instrument._startLegacyTimelineAgentOnTargetIfNeeded(target);
        }
    }

    static startLegacyTimelineAgentForTarget(target)
    {
        console.assert(WI.timelineManager._enabled);

        // Only instrument a new target if the current capture uses the Timeline agent.
        if (!WI.Instrument._legacyTimelineAgentStarted)
            return;

        WI.Instrument._startLegacyTimelineAgentOnTargetIfNeeded(target);
    }

    static stopLegacyTimelineAgent()
    {
        console.assert(WI.timelineManager._enabled);

        if (!WI.Instrument._legacyTimelineAgentStarted)
            return;

        WI.Instrument._legacyTimelineAgentStarted = false;

        // TimelineManager stops every domain that is tracking.
        WI.Instrument._legacyTimelineAgentTargets.clear();
    }

    static _startLegacyTimelineAgentOnTargetIfNeeded(target)
    {
        // COMPATIBILITY (macOS 15.4, iOS 18.4): `Timeline.start` did not exist yet for Worker targets.
        if (!target.hasDomain("Timeline"))
            return;

        // Several instruments share the Timeline agent of each target.
        if (WI.Instrument._legacyTimelineAgentTargets.has(target))
            return;

        WI.Instrument._legacyTimelineAgentTargets.add(target);

        WI.timelineManager.willStartTrackingForTarget(target, "Timeline");
        let objectGroup = target.hasCommand("Timeline.start", "objectGroup") ? WI.timelineManager.activeRecording?.objectGroup : undefined;
        target.TimelineAgent.start.invoke({objectGroup});
    }

    // Protected

    get timelineRecordType()
    {
        return null; // Implemented by subclasses.
    }

    startInstrumentation(initiatingTarget, {autoCapture} = {})
    {
        WI.Instrument.startLegacyTimelineAgent(initiatingTarget);
    }

    startInstrumentationForTarget(target)
    {
        WI.Instrument.startLegacyTimelineAgentForTarget(target);
    }

    startInstrumentationForProcessLeader(target)
    {
        // Implemented by subclasses that do not instrument every target.
    }

    stopInstrumentation()
    {
        WI.Instrument.stopLegacyTimelineAgent();
    }
};

WI.Instrument._legacyTimelineAgentStarted = false;
WI.Instrument._legacyTimelineAgentTargets = new Set;
