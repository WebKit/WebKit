// Needs `frameTargetForURLContaining` from site-isolation-debugger-test-utilities.js.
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

    // Resolves with the first new record that matches, or null if none of the next `maximumRecords` does.
    CPUTimelineTest.awaitCPURecord = async function(predicate, maximumRecords = 6) {
        let record = null;
        for (let i = 0; i < maximumRecords && !record; ++i) {
            await CPUTimelineTest.awaitMoreCPURecords(1);
            record = CPUTimelineTest.cpuTimeline().records.find(predicate) ?? null;
        }
        return record;
    };

    // A frame target that commits into another process first appears in the old one, so poll for the committed target.
    // Each attempt has a timeout, so a dead or stuck target cannot hold the loop.
    CPUTimelineTest.waitForCommittedFrameTargetForURLContaining = async function(substring, {excluding, deadline = 8000} = {}) {
        let end = Date.now() + deadline;
        do {
            let target = await Promise.race([
                frameTargetForURLContaining(substring),
                new Promise((resolve) => setTimeout(resolve, 1000)),
            ]);
            if (target && !target.isProvisional && target !== excluding)
                return target;
            await new Promise((resolve) => setTimeout(resolve, 200));
        } while (Date.now() < end);
        return null;
    };
});
