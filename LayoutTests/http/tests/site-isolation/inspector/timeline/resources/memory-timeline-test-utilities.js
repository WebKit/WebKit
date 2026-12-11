TestPage.registerInitializer(() => {
    window.MemoryTimelineTest = {};

    MemoryTimelineTest.memoryTimeline = function() { return WI.timelineManager.activeRecording.timelineForRecordType(WI.TimelineRecord.Type.Memory); };

    // Capturing reuses an empty recording, which keeps its instruments. Add the missing one, as the Timelines tab does.
    MemoryTimelineTest.ensureMemoryInstrument = function() {
        WI.timelineManager.enabledTimelineTypes = Array.from(new Set([...WI.timelineManager.enabledTimelineTypes, WI.TimelineRecord.Type.Memory]));

        let recording = WI.timelineManager.activeRecording;
        if (!recording.instruments.some((instrument) => instrument.timelineRecordType === WI.TimelineRecord.Type.Memory))
            recording.addInstrument(WI.Instrument.createForTimelineType(WI.TimelineRecord.Type.Memory));
    };

    // The main process reports while capturing, so this resolves with or without the changes that the tests check.
    MemoryTimelineTest.awaitMoreMemoryRecords = async function(count) {
        let timeline = MemoryTimelineTest.memoryTimeline();
        let recordCount = timeline.records.length + count;
        while (timeline.records.length < recordCount)
            await timeline.awaitEvent(WI.Timeline.Event.RecordAdded);
    };

    MemoryTimelineTest.latestSample = function(processKey, timestamp) {
        let samples = MemoryTimelineTest.memoryTimeline().processRecords.get(processKey) || [];
        return samples.findLast((sample) => sample.timestamp <= timestamp) ?? null;
    };
});
