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

WI.HeapAllocationsTimelineRecord = class HeapAllocationsTimelineRecord extends WI.TimelineRecord
{
    constructor(timestamp, heapSnapshot)
    {
        super(WI.TimelineRecord.Type.HeapAllocations, timestamp, timestamp);

        console.assert(typeof timestamp === "number", timestamp);
        console.assert(heapSnapshot instanceof WI.HeapSnapshotProxy, heapSnapshot);

        this._timestamp = timestamp;
        this._heapSnapshot = heapSnapshot;
    }

    // Static

    // The two records in the order to compare their snapshots, earlier first. A snapshot imported from a heap snapshot file
    // has a `NaN` timestamp, so then the baseline that the user picked stays first.
    static orderForComparison(baselineRecord, otherRecord)
    {
        let baselineIsLater = baselineRecord.timestamp > otherRecord.timestamp;

        // Snapshots taken while the debugger is paused can share a timestamp, since the backend's execution stopwatch stops
        // during a pause. Comparable snapshots with the same timestamp have the same target, whose snapshot identifiers increase.
        if (baselineRecord.timestamp === otherRecord.timestamp)
            baselineIsLater = baselineRecord.heapSnapshot.identifier > otherRecord.heapSnapshot.identifier;

        if (baselineIsLater)
            return [otherRecord, baselineRecord];
        return [baselineRecord, otherRecord];
    }

    // Import / Export

    static async fromJSON(json)
    {
        // NOTE: This just goes through and generates a new heap snapshot,
        // it is not perfect but does what we want. It asynchronously creates
        // a heap snapshot at the right time, and insert it into the active
        // recording, which on an import should be the newly imported recording.
        let {target, timestamp, title, snapshotStringData} = json;

        return new Promise((resolve, reject) => {
            let workerProxy = WI.HeapSnapshotWorkerProxy.singleton();
            workerProxy.createImportedSnapshot(snapshotStringData, title, ({objectId, snapshot: serializedSnapshot}) => {
                let snapshot = WI.HeapSnapshotProxy.deserialize(target ? WI.ImportedTarget.import(target) : null, objectId, serializedSnapshot);
                snapshot.snapshotStringData = snapshotStringData;
                resolve(new WI.HeapAllocationsTimelineRecord(timestamp ?? NaN, snapshot));
            });
        });
    }

    toJSON()
    {
        return {
            target: this._heapSnapshot.target?.exportData(),
            type: this.type,
            timestamp: this._timestamp,
            title: this._heapSnapshot.imported ? this._heapSnapshot.title : WI.TimelineTabContentView.displayNameForRecord(this),
            snapshotStringData: this._heapSnapshot.snapshotStringData,
        };
    }

    // Public

    get timestamp() { return this._timestamp; }
    get heapSnapshot() { return this._heapSnapshot; }
};
