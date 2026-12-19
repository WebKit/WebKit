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
WI.RenderingFrameTimeline = class RenderingFrameTimeline extends WI.Timeline
{
    // Protected

    insertRecord(record)
    {
        console.assert(record instanceof WI.RenderingFrameTimelineRecord, record);

        // Under site isolation, the frames of different processes overlap. Keep arrival order instead of sorting by
        // start time, so that frame numbers, which the views use as positions, never change once shown.
        record.frameIndex = this.records.length;
        this.records.push(record);

        record.addEventListener(WI.RenderingFrameTimelineRecord.Event.ChildAdded, this._handleRecordChildAdded, this);
    }

    // Private

    _handleRecordChildAdded(event)
    {
        this.dispatchEventToListeners(WI.RenderingFrameTimeline.Event.RecordChildAdded, {record: event.target, child: event.data.record});
    }
};

WI.RenderingFrameTimeline.Event = {
    RecordChildAdded: "rendering-frame-timeline-record-child-added-to-record",
};
