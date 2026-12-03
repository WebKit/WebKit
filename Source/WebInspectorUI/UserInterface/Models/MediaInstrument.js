/*
 * Copyright (C) 2018 Apple Inc. All rights reserved.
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

WI.MediaInstrument = class MediaInstrument extends WI.Instrument
{
    // Protected

    get timelineRecordType()
    {
        return WI.TimelineRecord.Type.Media;
    }

    startInstrumentation(initiatingTarget)
    {
        // Audio/Video/Picture instrumentation is always happening.

        // Each frame target tracks the animations in its own frame. Without frame targets that can track (no Site
        // Isolation, WebKitLegacy, or an older backend), the main target tracks every frame it can reach.
        let frameTargets = WI.targets.filter(MediaInstrument._canTrackAnimationsInFrameTarget);
        if (!frameTargets.length) {
            // COMPATIBILITY (iOS 13): Animation domain did not exist yet.
            let mainTarget = WI.mainTarget;
            if (mainTarget?.hasCommand("Animation.startTracking") && mainTarget !== initiatingTarget)
                MediaInstrument._startTrackingAnimations(mainTarget);
            return;
        }

        for (let target of frameTargets) {
            if (target !== initiatingTarget)
                MediaInstrument._startTrackingAnimations(target);
        }
    }

    startInstrumentationForTarget(target)
    {
        // A page target added during a recording is not started: without Site Isolation its clock restarts when it
        // replaces the main target, and with Site Isolation it sends no updates.
        if (MediaInstrument._canTrackAnimationsInFrameTarget(target))
            MediaInstrument._startTrackingAnimations(target);
    }

    stopInstrumentation()
    {
        // Audio/Video/Picture instrumentation is always happening, and TimelineManager stops every domain that is tracking.
    }

    // Private

    static _canTrackAnimationsInFrameTarget(target)
    {
        // WebKitLegacy also has frame targets, but they have no frame agents, and only Site Isolation frame targets
        // have a process identifier.
        // COMPATIBILITY (macOS 27.3, iOS 27.3): Frame targets did not support `Animation.startTracking` yet.
        return target instanceof WI.FrameTarget && !!target.processIdentifier && target.hasCommand("Animation.startTracking");
    }

    static _startTrackingAnimations(target)
    {
        // A frame that `console.profile()` started is already tracking, so don't mark its domain as started by the
        // frontend.
        if (WI.timelineManager.isTrackingDomainForTarget(target, "Animation"))
            return;

        WI.timelineManager.willStartTrackingForTarget(target, "Animation");
        target.AnimationAgent.startTracking();
    }
};
