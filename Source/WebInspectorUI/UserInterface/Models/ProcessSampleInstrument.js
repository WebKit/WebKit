/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

// CPU and Memory samples describe a whole process, so these instruments track only the target that leads each process.
WI.ProcessSampleInstrument = class ProcessSampleInstrument extends WI.Instrument
{
    // Protected

    get trackingDomain()
    {
        throw WI.NotImplementedError.subclassMustOverride();
    }

    startTrackingForTarget(target)
    {
        throw WI.NotImplementedError.subclassMustOverride();
    }

    startInstrumentation(initiatingTarget)
    {
        // FIXME: <https://webkit.org/b/333646> After the main frame's process crashes, the page target keeps the dead
        // process identifier, so it can lead a process that no longer exists.
        let timeline = WI.timelineManager.activeRecording.timelineForRecordType(this.timelineRecordType);
        for (let target of WI.targetManager.processLeaders) {
            // A page target that starts a capture also starts its own tracking. A frame target never does.
            let startsItself = target === initiatingTarget && target.type === WI.TargetType.Page;
            if (!startsItself && !this._startTrackingForTargetIfNeeded(target))
                continue;

            // The first records wait for every leader, including the initiating page target, which can report second.
            timeline.setReportingTarget(target);
        }
    }

    startInstrumentationForTarget(target)
    {
        // Nothing to do, a target is instrumented once it leads its process.
    }

    startInstrumentationForProcessLeader(target)
    {
        // Wait for the new leader as for the previous one, so that its process does not drop out for a sample. A sample
        // that arrives after the record of its bin was added would also be dropped.
        if (this._startTrackingForTargetIfNeeded(target))
            WI.timelineManager.activeRecording.timelineForRecordType(this.timelineRecordType).setReportingTarget(target);
    }

    stopInstrumentation()
    {
        // Nothing to do, TimelineManager stops every domain that is tracking.
    }

    // Private

    _startTrackingForTargetIfNeeded(target)
    {
        // COMPATIBILITY (macOS 27.3, iOS 27.3): The CPUProfiler and Memory domains did not exist on frame targets.
        if (!target.hasDomain(this.trackingDomain))
            return false;

        if (!WI.timelineManager.isTrackingDomainForTarget(target, this.trackingDomain)) {
            WI.timelineManager.willStartTrackingForTarget(target, this.trackingDomain);
            this.startTrackingForTarget(target);
        }
        return true;
    }
};
