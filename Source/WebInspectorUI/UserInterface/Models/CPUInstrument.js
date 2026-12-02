/*
 * Copyright (C) 2019 Apple Inc. All rights reserved.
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

WI.CPUInstrument = class CPUInstrument extends WI.Instrument
{
    // Protected

    get timelineRecordType()
    {
        return WI.TimelineRecord.Type.CPU;
    }

    startInstrumentation(initiatingTarget)
    {
        // FIXME: <https://webkit.org/b/333646> After the main frame's process crashes, the page target keeps the dead
        // process identifier, so it can lead a process that no longer exists.
        let targets = new Set(WI.targetManager.processLeaders);

        // A page target that has just committed leads its process only after the next election.
        let mainTarget = WI.assumingMainTarget();
        if (!WI.targetManager.processLeaderForTarget(mainTarget))
            targets.add(mainTarget);

        let timeline = WI.timelineManager.activeRecording.timelineForRecordType(this.timelineRecordType);
        for (let target of targets) {
            // COMPATIBILITY (macOS 27.3, iOS 27.3): The CPUProfiler domain did not exist on frame targets.
            if (!target.hasDomain("CPUProfiler"))
                continue;

            // The first records wait for every leader, including the initiating page target, which can report second.
            timeline.setReportingTarget(target);

            // A page target that starts a capture also starts its own CPUProfiler. A frame target never does.
            if (target === initiatingTarget && target.type === WI.TargetType.Page)
                continue;

            this._startTrackingForTarget(target);
        }
    }

    startInstrumentationForTarget(target)
    {
        // Nothing to do, a target is instrumented once it leads its process.
    }

    startInstrumentationForProcessLeader(target)
    {
        this._startTrackingForTarget(target);
    }

    stopInstrumentation()
    {
        // Nothing to do, TimelineManager stops every domain that is tracking.
    }

    // Private

    _startTrackingForTarget(target)
    {
        // COMPATIBILITY (macOS 27.3, iOS 27.3): The CPUProfiler domain did not exist on frame targets.
        if (!target.hasDomain("CPUProfiler"))
            return;

        if (WI.timelineManager.isTrackingDomainForTarget(target, "CPUProfiler"))
            return;

        WI.timelineManager.willStartTrackingForTarget(target, "CPUProfiler");
        target.CPUProfilerAgent.startTracking();
    }
};
