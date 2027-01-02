/*
 * Copyright (C) 2013 Apple Inc. All rights reserved.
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

WI.Timeline = class Timeline extends WI.Object
{
    constructor(type)
    {
        super();

        this._type = type;

        this.reset(true);
    }

    // Static

    static create(type)
    {
        switch (type) {
        case WI.TimelineRecord.Type.Network:
            return new WI.NetworkTimeline(type);
        case WI.TimelineRecord.Type.Script:
            return new WI.ScriptTimeline(type);
        case WI.TimelineRecord.Type.CPU:
            return new WI.CPUTimeline(type);
        case WI.TimelineRecord.Type.Memory:
            return new WI.MemoryTimeline(type);
        case WI.TimelineRecord.Type.Media:
            return new WI.MediaTimeline(type);
        }
        return new WI.Timeline(type);
    }

    static timeWeightedAverage(records, startTime, endTime, getValue)
    {
        let total = 0;
        let weightedSum = 0;
        let totalTime = 0;
        for (let record of records) {
            total += getValue(record);
            // A record may begin before or end after the time range, so only weight the part inside it.
            let duration = Math.min(record.endTime, endTime) - Math.max(record.startTime, startTime);
            if (duration <= 0)
                continue;
            weightedSum += getValue(record) * duration;
            totalTime += duration;
        }
        // Records can neighbor the time range without overlapping it, such as a selection inside
        // a gap between records. Fall back to the plain mean so the average stays consistent with
        // the min and max computed from the same records.
        return totalTime ? weightedSum / totalTime : (records.length ? total / records.length : 0);
    }

    // Public

    get type() { return this._type; }
    get startTime() { return this._startTime; }
    get endTime() { return this._endTime; }

    get records()
    {
        this._sortRecordsIfNeeded();
        return this._records;
    }

    reset(suppressEvents)
    {
        this._records = [];
        this._recordsNeedSort = false;
        this._maxEndTimes = [];
        this._startTime = NaN;
        this._endTime = NaN;

        if (!suppressEvents) {
            this.dispatchEventToListeners(WI.Timeline.Event.TimesUpdated);
            this.dispatchEventToListeners(WI.Timeline.Event.Reset);
        }
    }

    addRecord(record, options = {})
    {
        if (record.updatesDynamically)
            record.addEventListener(WI.TimelineRecord.Event.Updated, this._recordUpdated, this);

        // Because records can be nested, it is possible that outer records with an early start time
        // may be completed and added to the Timeline after inner records with a later start time
        // were already added. In most cases this is a small drift, so make an effort to still keep
        // the list sorted. Do it now, when inserting, so if the timeline is visible it has the
        // best chance of being as accurate as possible during a recording.
        this._tryInsertingRecordInSortedOrder(record);

        this._updateTimesIfNeeded(record);

        this.dispatchEventToListeners(WI.Timeline.Event.RecordAdded, {record});
    }

    saveIdentityToCookie(cookie)
    {
        cookie[WI.Timeline.TimelineTypeCookieKey] = this._type;
    }

    closestRecordTo(timestamp)
    {
        this._sortRecordsIfNeeded();

        let lowerIndex = this._records.lowerBound(timestamp, (time, record) => time - record.endTime);

        let recordBefore = this._records[lowerIndex - 1];
        let recordAfter = this._records[lowerIndex];
        if (!recordBefore && !recordAfter)
            return null;
        if (!recordBefore && recordAfter)
            return recordAfter;
        if (!recordAfter && recordBefore)
            return recordBefore;

        let before = Math.abs(recordBefore.endTime - timestamp);
        let after = Math.abs(recordAfter.startTime - timestamp);
        return (before < after) ? recordBefore : recordAfter;
    }

    recordsInTimeRange(startTime, endTime, {includeRecordBeforeStart, includeRecordAfterEnd} = {})
    {
        this._sortRecordsIfNeeded();
        this._updateMaxEndTimes();

        let lowerIndex = this._maxEndTimes.lowerBound(startTime);
        if (includeRecordBeforeStart && lowerIndex > 0) {
            lowerIndex--;

            // If the record right before is a child of the same type of record, then use the parent as the before index.
            let recordBefore = this._records[lowerIndex];
            if (recordBefore.parent && recordBefore.parent.type === recordBefore.type) {
                let parentIndex = this._records.lastIndexOf(recordBefore.parent, lowerIndex);
                if (parentIndex !== -1)
                    lowerIndex = parentIndex;
            }
        }

        let upperIndex = this._records.upperBound(endTime, (time, record) => time - record.startTime);
        if (includeRecordAfterEnd && upperIndex < this._records.length)
            ++upperIndex;

        // Records of another process can end before the range while a longer record still runs. Leave them out, but
        // keep the record before and the children of the records kept.
        let recordsBeforeStart = [];
        let keptRecords = new Set;
        let startIndex = lowerIndex;
        for (; startIndex < upperIndex && this._records[startIndex].startTime < startTime; ++startIndex) {
            let record = this._records[startIndex];
            if (record.endTime < startTime && !keptRecords.has(record.parent) && !(includeRecordBeforeStart && startIndex === lowerIndex))
                continue;

            recordsBeforeStart.push(record);
            keptRecords.add(record);
        }

        if (recordsBeforeStart.length === startIndex - lowerIndex)
            return this._records.slice(lowerIndex, upperIndex);
        return recordsBeforeStart.concat(this._records.slice(startIndex, upperIndex));
    }

    mainThreadRecordsInTimeRange(startTime, endTime, options, recording)
    {
        let records = this.recordsInTimeRange(startTime, endTime, options);
        let processRecords = recording?.timelineForRecordType(WI.TimelineRecord.Type.CPU)?.processRecords;
        if (!processRecords?.size)
            return records;

        return records.filter((record) => {
            if (!record.target || !record.target.processIdentifier)
                return true;

            let processKey = WI.TargetManager.processKeyForTarget(record.target);
            if (options?.processKey)
                return processKey === options.processKey;
            return processRecords.has(processKey);
        });
    }

    // Private

    _updateTimesIfNeeded(record)
    {
        let changed = false;

        // Some records adjust their start time / end time to values that may be before
        // or after the bounds the recording actually ran. Use the unadjusted times for
        // the Timeline's bounds. Otherwise we may extend the timeline graphs to a time
        // that was conceptually before / after the user started / stopping recording.
        let recordStartTime = record.unadjustedStartTime;
        let recordEndTime = record.unadjustedEndTime;

        if (isNaN(this._startTime) || recordStartTime < this._startTime) {
            this._startTime = recordStartTime;
            changed = true;
        }

        if (isNaN(this._endTime) || this._endTime < recordEndTime) {
            this._endTime = recordEndTime;
            changed = true;
        }

        if (changed)
            this.dispatchEventToListeners(WI.Timeline.Event.TimesUpdated);
    }

    _recordUpdated(event)
    {
        // A record that updates dynamically can end later.
        let index = this._records.lastIndexOf(event.target);
        if (index !== -1)
            this._maxEndTimes.length = Math.min(this._maxEndTimes.length, index);

        this._updateTimesIfNeeded(event.target);
    }

    _sortRecordsIfNeeded()
    {
        if (!this._recordsNeedSort)
            return;

        this._recordsNeedSort = false;
        this._records.sort((a, b) => a.startTime - b.startTime);
        this._maxEndTimes = [];
    }

    _updateMaxEndTimes()
    {
        // Records of different processes overlap without being nested, so end times are not sorted.
        let maxEndTime = this._maxEndTimes.lastValue ?? -Infinity;
        for (let i = this._maxEndTimes.length; i < this._records.length; ++i) {
            let endTime = this._records[i].endTime;
            // A record that has not ended yet runs through every later range.
            if (isNaN(endTime))
                endTime = Infinity;
            if (endTime > maxEndTime)
                maxEndTime = endTime;
            this._maxEndTimes.push(maxEndTime);
        }
    }

    _tryInsertingRecordInSortedOrder(record)
    {
        // Rendering frames are looked up by `frameIndex`, so they keep their arrival order.
        if (record.type === WI.TimelineRecord.Type.RenderingFrame) {
            this._records.push(record);
            return;
        }

        // Fast case add to the end.
        let lastValue = this._records.lastValue;
        if (!lastValue || lastValue.startTime <= record.startTime || record.updatesDynamically) {
            if (lastValue && record.startTime < lastValue.startTime)
                this._recordsNeedSort = true;
            this._records.push(record);
            return;
        }

        // Slow case, try to insert in the last 20 records.
        let start = this._records.length - 2;
        let end = Math.max(this._records.length - 20, 0);
        for (let i = start; i >= end; --i) {
            if (this._records[i].startTime <= record.startTime) {
                this._records.insertAtIndex(record, i + 1);
                this._maxEndTimes.length = Math.min(this._maxEndTimes.length, i + 1);
                return;
            }
        }

        // A long record can arrive after many shorter ones, such as a long task while another process keeps running.
        this._records.push(record);
        this._recordsNeedSort = true;
    }
};

WI.Timeline.Event = {
    Reset: "timeline-reset",
    RecordAdded: "timeline-record-added",
    TimesUpdated: "timeline-times-updated",
};

WI.Timeline.TimelineTypeCookieKey = "timeline-type";
