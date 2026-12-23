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

// CPU and Memory samples describe a whole process, and the targets of one page can run in several processes. Keep the
// samples of each process, and make one record per bin that combines every process. Bins end at the samples of one
// process (the clock), so with a single process each record has the values of one sample.
WI.ProcessSampleTimeline = class ProcessSampleTimeline extends WI.Timeline
{
    // Public

    get processRecords() { return this._processRecords; }

    // The page's processes come first, then the others, each in the order of their first sample.
    get processKeys()
    {
        let [pageProcessKeys, otherProcessKeys] = Array.from(this._processRecords.keys()).partition((processKey) => this._pageProcessKeys.has(processKey));
        return pageProcessKeys.concat(otherProcessKeys);
    }

    recordsForProcessInTimeRange(processKey, startTime, endTime, {includeRecordBeforeStart, includeRecordAfterEnd} = {})
    {
        let records = this._processRecords.get(processKey);
        if (!records)
            return [];

        let lowerIndex = records.lowerBound(startTime, (time, record) => time - record.endTime);
        if (includeRecordBeforeStart && lowerIndex > 0)
            --lowerIndex;

        let upperIndex = records.upperBound(endTime, (time, record) => time - record.startTime);
        if (includeRecordAfterEnd && upperIndex < records.length)
            ++upperIndex;

        return records.slice(lowerIndex, upperIndex);
    }

    recordForProcessNearTime(processKey, time)
    {
        let records = this._processRecords.get(processKey);
        if (!records)
            return null;

        let index = records.lowerBound(time, (time, record) => time - record.timestamp);
        let recordBefore = records[index - 1];
        let recordAfter = records[index];
        if (!recordBefore || !recordAfter)
            return recordBefore || recordAfter || null;
        return time - recordBefore.timestamp < recordAfter.timestamp - time ? recordBefore : recordAfter;
    }

    displayNameForProcess(processKey)
    {
        let host = this._hostForProcess.get(processKey);
        if (host)
            return WI.displayNameForHost(host);
        return WI.UIString("Process %d").format(this.processKeys.indexOf(processKey) + 1);
    }

    // Only the target that last reported counts. Another target can lead the process without reporting, e.g. a frame
    // of a new page in the old page's process.
    isReportingProcess(processKey, processLeaders)
    {
        return processLeaders.includes(this._reportingTargetForProcess.get(processKey));
    }

    addProcessRecord(target, record, processLeaders)
    {
        console.assert(record.type === this.type, record);

        let processKey = WI.TargetManager.processKeyForTarget(target);

        // When another target takes over reporting for a process, the previous one can still deliver a sample.
        let processRecords = this._processRecords.getOrInsertComputed(processKey, () => []);
        if (processRecords.length && record.timestamp <= processRecords.lastValue.timestamp)
            return [];

        processRecords.push(record);
        this._captureRecordsForProcess.getOrInsertComputed(processKey, () => []).push(record);
        this._reportingTargetForProcess.set(processKey, target);
        if (this._expectedTargetForProcess.get(processKey)?.target === target)
            this._expectedTargetForProcess.delete(processKey);

        // Name the process now, so it keeps its name after its targets are gone. A page target is named "Page", so name
        // its process after the main frame.
        let leader = processLeaders.find((target) => WI.TargetManager.processKeyForTarget(target) === processKey);
        let isPageProcess = leader && leader.type !== WI.TargetType.Frame;
        let url = isPageProcess ? WI.networkManager.mainFrame?.url : leader?.displayName;
        let host = url && parseURL(url).host;
        if (host)
            this._hostForProcess.set(processKey, host);
        if (isPageProcess)
            this._pageProcessKeys.add(processKey);

        // The record of this sample's bin was already added without it. Its process is busy, and as the clock it would
        // hold back every record.
        if (record.timestamp <= this._lastBinEndTime)
            return [];

        if (!this._clockProcessKey || !this.isReportingProcess(this._clockProcessKey, processLeaders))
            this._clockProcessKey = processKey;

        let lastBinEndTime = this._pendingBinEndTimes.lastValue ?? this._lastBinEndTime;
        if (processKey === this._clockProcessKey && (isNaN(lastBinEndTime) || record.timestamp > lastBinEndTime))
            this._pendingBinEndTimes.push(record.timestamp);

        return this._takeAggregateRecords(processLeaders);
    }

    flushProcessRecords(processLeaders)
    {
        let aggregateRecords = this._takeAggregateRecords(processLeaders, {flush: true});
        this._resetCapture();
        return aggregateRecords;
    }

    setReportingTarget(target)
    {
        let processKey = WI.TargetManager.processKeyForTarget(target);
        if (this._reportingTargetForProcess.get(processKey) === target) {
            this._expectedTargetForProcess.delete(processKey);
            return;
        }

        let records = this._captureRecordsForProcess.get(processKey);
        let lastBinEndTime = this._pendingBinEndTimes.lastValue ?? this._lastBinEndTime;
        let hasCurrentRecord = records && (isNaN(this._lastBinEndTime) || records.lastValue.timestamp >= this._lastBinEndTime);
        let startTime = hasCurrentRecord ? records.lastValue.timestamp : (isNaN(lastBinEndTime) ? -Infinity : lastBinEndTime);
        this._expectedTargetForProcess.set(processKey, {target, startTime});
    }

    // Import / Export

    exportProcessRecords()
    {
        let exportedProcesses = [];
        for (let [processKey, records] of this._processRecords) {
            // A process keyed by its target object cannot go into a file.
            // FIXME: <https://webkit.org/b/333707> Write the target's identifier instead.
            if (typeof processKey !== "string")
                continue;
            exportedProcesses.push({
                processKey,
                host: this._hostForProcess.get(processKey),
                isPage: this._pageProcessKeys.has(processKey),
                records: records.map((record) => record.toJSON()),
            });
        }
        return exportedProcesses;
    }

    async importProcessRecords(processes)
    {
        for (let {processKey, host, isPage, records} of processes) {
            let importedRecords = [];
            for (let recordJSON of records) {
                let record = await WI.TimelineRecord.fromJSON(recordJSON);
                if (record)
                    importedRecords.push(record);
            }
            this._processRecords.set(processKey, importedRecords);
            if (host && typeof host === "string")
                this._hostForProcess.set(processKey, host);
            if (isPage === true)
                this._pageProcessKeys.add(processKey);
        }
    }

    // Protected

    reset(suppressEvents)
    {
        super.reset(suppressEvents);

        this._processRecords = new Map;
        this._hostForProcess = new Map;
        this._pageProcessKeys = new Set;
        this._resetCapture();
    }

    createAggregateRecord(startTime, endTime, recordsForProcess, liveProcessKeys)
    {
        // `startTime` is NaN for the first bin of a capture.
        throw WI.NotImplementedError.subclassMustOverride();
    }

    // Private

    _resetCapture()
    {
        this._captureRecordsForProcess = new Map;
        this._reportingTargetForProcess = new Map;
        this._expectedTargetForProcess = new Map;
        this._clockProcessKey = null;
        this._pendingBinEndTimes = [];
        this._lastBinEndTime = NaN;
    }

    _isWaitingForExpectedProcess(processKey, endTime, processLeaders)
    {
        let expected = this._expectedTargetForProcess.get(processKey);
        if (!expected || !processLeaders.includes(expected.target))
            return false;

        let lastSampleTime = Math.max(this._captureRecordsForProcess.get(processKey)?.lastValue.timestamp ?? -Infinity, expected.startTime);
        return lastSampleTime < endTime;
    }

    _isWaitingForProcess(endTime, processLeaders)
    {
        for (let [processKey, records] of this._captureRecordsForProcess) {
            if (records.lastValue.timestamp < endTime && this.isReportingProcess(processKey, processLeaders))
                return true;
        }

        for (let processKey of this._expectedTargetForProcess.keys()) {
            if (this._isWaitingForExpectedProcess(processKey, endTime, processLeaders))
                return true;
        }

        return false;
    }

    _takeAggregateRecords(processLeaders, {flush} = {})
    {
        // A process delivers its samples late while its main thread is busy, and none while it is stuck. Wait for them
        // while the target that reports for the process leads it, but not more than two samples behind the clock.
        // FIXME: <https://webkit.org/b/336006> A sample that arrives after the record of its bin was added counts only for
        // its process, not in the records that combine processes.
        const maximumDelay = 2 * WI.CPUTimelineRecord.samplingRatePerSecond;

        let liveProcessKeys = new Set(processLeaders.map(WI.TargetManager.processKeyForTarget));
        let clockTime = this._pendingBinEndTimes.lastValue;
        let aggregateRecords = [];
        while (this._pendingBinEndTimes.length) {
            let endTime = this._pendingBinEndTimes[0];
            if (!flush && clockTime - endTime <= maximumDelay && this._isWaitingForProcess(endTime, processLeaders))
                break;

            this._pendingBinEndTimes.shift();

            if (!flush && clockTime - endTime > maximumDelay) {
                for (let processKey of this._expectedTargetForProcess.keys()) {
                    if (this._isWaitingForExpectedProcess(processKey, endTime, processLeaders))
                        this._expectedTargetForProcess.delete(processKey);
                }
            }

            aggregateRecords.push(this.createAggregateRecord(this._lastBinEndTime, endTime, this._captureRecordsForProcess, liveProcessKeys));
            this._lastBinEndTime = endTime;
        }
        return aggregateRecords;
    }
};
