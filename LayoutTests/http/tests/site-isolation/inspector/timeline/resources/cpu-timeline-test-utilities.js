TestPage.registerInitializer(() => {
    window.CPUTimelineTest = {};

    CPUTimelineTest.cpuTimeline = function() { return WI.timelineManager.activeRecording.timelineForRecordType(WI.TimelineRecord.Type.CPU); };

    // Capturing reuses an empty recording, which keeps its instruments. Add the missing one, as the Timelines tab does.
    CPUTimelineTest.ensureCPUInstrument = function() {
        WI.timelineManager.enabledTimelineTypes = Array.from(new Set([...WI.timelineManager.enabledTimelineTypes, WI.TimelineRecord.Type.CPU]));

        let recording = WI.timelineManager.activeRecording;
        if (!recording.instruments.some((instrument) => instrument.timelineRecordType === WI.TimelineRecord.Type.CPU))
            recording.addInstrument(WI.Instrument.createForTimelineType(WI.TimelineRecord.Type.CPU));
    };

    CPUTimelineTest.processKeysOfRecord = function(record) {
        return new Set(record.threads.map((thread) => thread.processKey).filter((processKey) => processKey));
    };

    CPUTimelineTest.awaitEventMatching = function(object, eventType, predicate) {
        return new Promise((resolve) => {
            let listener = object.addEventListener(eventType, (event) => {
                if (!predicate(event))
                    return;

                object.removeEventListener(eventType, listener);
                resolve(event);
            });
        });
    };

    // The main process reports while capturing, so this resolves with or without the changes that the tests check.
    CPUTimelineTest.awaitMoreCPURecords = async function(count) {
        let timeline = CPUTimelineTest.cpuTimeline();
        let recordCount = timeline.records.length + count;
        while (timeline.records.length < recordCount)
            await timeline.awaitEvent(WI.Timeline.Event.RecordAdded);
    };

    // Waits for new records, at most `maximumRecords`, until one in the timeline matches. Resolves with it, or null.
    CPUTimelineTest.awaitCPURecord = async function(predicate, maximumRecords = 6) {
        let record = null;
        for (let i = 0; i < maximumRecords && !record; ++i) {
            await CPUTimelineTest.awaitMoreCPURecords(1);
            record = CPUTimelineTest.cpuTimeline().records.find(predicate) ?? null;
        }
        return record;
    };
});
