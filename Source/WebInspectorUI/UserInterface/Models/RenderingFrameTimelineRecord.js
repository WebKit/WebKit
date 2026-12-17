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

WI.RenderingFrameTimelineRecord = class RenderingFrameTimelineRecord extends WI.TimelineRecord
{
    constructor(startTime, endTime, name, {target, frameURLs} = {})
    {
        super(WI.TimelineRecord.Type.RenderingFrame, startTime, endTime);

        console.assert(!target || target instanceof WI.Target, target);
        console.assert(!frameURLs || Array.isArray(frameURLs), frameURLs);

        this._name = name || "";
        this._durationByTaskType = new Map;
        this._frameIndex = -1;

        // The target that sent the record. Imported records have no target.
        this._target = target || null;

        // For each frame target with records in this frame, the URL of its frame when this frame arrived.
        this._frameURLForTarget = new Map;

        // Imported records have no children, so they keep the exported list.
        this._importedFrameURLs = frameURLs || [];
    }

    // Static

    static displayNameForTaskType(taskType)
    {
        switch (taskType) {
        case WI.RenderingFrameTimelineRecord.TaskType.Script:
            return WI.UIString("Script");
        case WI.RenderingFrameTimelineRecord.TaskType.Layout:
            return WI.repeatedUIString.timelineRecordLayout();
        case WI.RenderingFrameTimelineRecord.TaskType.Paint:
            return WI.repeatedUIString.timelineRecordPaint();
        case WI.RenderingFrameTimelineRecord.TaskType.Other:
            return WI.UIString("Other");
        }
    }

    static taskTypeForTimelineRecord(record)
    {
        switch (record.type) {
        case WI.TimelineRecord.Type.Script:
            return WI.RenderingFrameTimelineRecord.TaskType.Script;
        case WI.TimelineRecord.Type.Layout:
            if (record.eventType === WI.LayoutTimelineRecord.EventType.Paint || record.eventType === WI.LayoutTimelineRecord.EventType.Composite)
                return WI.RenderingFrameTimelineRecord.TaskType.Paint;
            return WI.RenderingFrameTimelineRecord.TaskType.Layout;
        default:
            console.assert(false, record);
            return null;
        }
    }

    // Import / Export

    static async fromJSON(json)
    {
        let {startTime, endTime, frameURLs} = json;
        if (Array.isArray(frameURLs))
            frameURLs = frameURLs.filter((url) => url && typeof url === "string");
        else
            frameURLs = undefined;
        return new WI.RenderingFrameTimelineRecord(startTime, endTime, undefined, {frameURLs});
    }

    toJSON()
    {
        // FIXME: durationByTaskType data cannot be calculated if this does not have children.

        let json = {
            type: this.type,
            startTime: this.startTime,
            endTime: this.endTime,
        };

        let frameURLs = this.frameURLs;
        if (frameURLs.length)
            json.frameURLs = frameURLs;

        return json;
    }

    // Public

    get frameIndex()
    {
        return this._frameIndex;
    }

    set frameIndex(frameIndex)
    {
        // Only `WI.RenderingFrameTimeline` sets this, when the record is added to it.
        console.assert(this._frameIndex === -1, "Frame index should only be set once.");
        console.assert(Number.isInteger(frameIndex) && frameIndex >= 0, frameIndex);
        this._frameIndex = frameIndex;
    }

    get frameNumber()
    {
        return this._frameIndex + 1;
    }

    get name()
    {
        return this._name;
    }

    isInFrameIndexRange(startIndex, endIndex)
    {
        // Frames of different processes can overlap in time, so a selection of frames is a range of indexes, not times.
        return startIndex <= this._frameIndex && this._frameIndex < endIndex;
    }

    get target()
    {
        return this._target;
    }

    get frameURLForTarget()
    {
        return this._frameURLForTarget;
    }

    get frameURLs()
    {
        if (this._frameURLForTarget.size)
            return Array.from(new Set(this._frameURLForTarget.values()));
        return this._importedFrameURLs;
    }

    addFrameURLForTarget(target, frameURL)
    {
        console.assert(target instanceof WI.Target, target);

        // The URL is saved when the target's first record joins this frame, so that it doesn't change afterwards.
        if (!frameURL || this._frameURLForTarget.has(target))
            return;
        this._frameURLForTarget.set(target, frameURL);
    }

    addLateChild(record, frameURL)
    {
        // A record that was still open when this frame ended arrives after this frame.
        console.assert(!record.parent, record);
        console.assert(!this.children.includes(record), record);

        record.parent = this;
        this.children.push(record);
        this.children.sort((a, b) => a.startTime - b.startTime);
        this._durationByTaskType.clear();

        if (record.target)
            this.addFrameURLForTarget(record.target, frameURL);

        this.dispatchEventToListeners(WI.RenderingFrameTimelineRecord.Event.ChildAdded, {record});
    }

    durationForTask(taskType)
    {
        if (this._durationByTaskType.has(taskType))
            return this._durationByTaskType.get(taskType);

        var duration;
        if (taskType === WI.RenderingFrameTimelineRecord.TaskType.Other)
            duration = this._calculateDurationRemainder();
        else {
            duration = this.children.reduce((previousValue, currentValue) => {
                if (taskType !== WI.RenderingFrameTimelineRecord.taskTypeForTimelineRecord(currentValue))
                    return previousValue;

                var currentDuration = this._durationWithinFrame(currentValue);
                if (currentValue.usesActiveStartTime)
                    currentDuration -= currentValue.inactiveDuration;
                return previousValue + currentDuration;
            }, 0);

            if (taskType === WI.RenderingFrameTimelineRecord.TaskType.Script) {
                // Layout events synchronously triggered from JavaScript must be subtracted from the total
                // script time, to prevent the time from being counted twice.
                duration -= this.children.reduce((previousValue, currentValue) => {
                    if (currentValue.type === WI.TimelineRecord.Type.Layout && (currentValue.sourceCodeLocation || currentValue.stackTrace))
                        return previousValue + this._durationWithinFrame(currentValue);
                    return previousValue;
                }, 0);
            }
        }

        this._durationByTaskType.set(taskType, duration);
        return duration;
    }

    // Private

    _durationWithinFrame(record)
    {
        // A record that was still open when this frame ended (see `addLateChild`) only counts until the frame's end.
        return Math.max(0, record.duration - Math.max(0, record.endTime - this.endTime));
    }

    _calculateDurationRemainder()
    {
        // Children can overlap in time (a Paint during a Composite, or under site isolation, a frame and a same-process
        // subframe that it calls into), so the other task types can add up to more than the duration of this frame.
        return Math.max(0, Object.keys(WI.RenderingFrameTimelineRecord.TaskType).reduce((previousValue, key) => {
            let taskType = WI.RenderingFrameTimelineRecord.TaskType[key];
            if (taskType === WI.RenderingFrameTimelineRecord.TaskType.Other)
                return previousValue;
            return previousValue - this.durationForTask(taskType);
        }, this.duration));
    }
};

WI.RenderingFrameTimelineRecord.TaskType = {
    Script: "rendering-frame-timeline-record-script",
    Layout: "rendering-frame-timeline-record-layout",
    Paint: "rendering-frame-timeline-record-paint",
    Other: "rendering-frame-timeline-record-other"
};

WI.RenderingFrameTimelineRecord.Event = {
    ChildAdded: "rendering-frame-timeline-record-child-added",
};

WI.RenderingFrameTimelineRecord.TypeIdentifier = "rendering-frame-timeline-record";
