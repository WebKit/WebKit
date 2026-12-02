function savePageData(data) {
    TestPage.dispatchEventToFrontend("SavePageData", data);
}

TestPage.registerInitializer(() => {
    InspectorTest.TimelineEvent = {};

    function captureTimeline(expression, silent, callback) {
        let savePageDataPromise = InspectorTest.awaitEvent("SavePageData").then((event) => event.data);

        let promise = new Promise((resolve, reject) => {
            let started = false;
            let eventReceived = false;
            let evaluated = false;

            function stopCapturingIfDone() {
                if (!eventReceived || !evaluated)
                    return;

                if (!silent)
                    InspectorTest.log("Stopping Capture...");
                WI.timelineManager.stopCapturing();
            }

            let listener = WI.timelineManager.addEventListener(WI.TimelineManager.Event.CapturingStateChanged, (event) => {
                if (!started && WI.timelineManager.capturingState === WI.TimelineManager.CapturingState.Active) {
                    started = true;
                    callback(function() {
                        eventReceived = true;
                        stopCapturingIfDone();
                    });

                    if (!silent)
                        InspectorTest.log("Evaluating...");
                    InspectorTest.evaluateInPage(expression).then(() => {
                        evaluated = true;
                        stopCapturingIfDone();
                    }, reject);
                    return;
                }

                if (WI.timelineManager.capturingState === WI.TimelineManager.CapturingState.Inactive) {
                    WI.timelineManager.removeEventListener(WI.TimelineManager.Event.CapturingStateChanged, listener);
                    InspectorTest.assert(savePageDataPromise, "savePageData should have been called in the page before capturing was stopped.");
                    savePageDataPromise.then(resolve);
                    return;
                }
            });
        });

        if (!silent)
            InspectorTest.log("Starting Capture...");
        const newRecording = true;
        WI.timelineManager.startCapturing(newRecording);

        return promise;
    }

    InspectorTest.TimelineEvent.captureTimelineWithScript = function({expression, eventType, timelineType, silent = false}) {
        return captureTimeline(expression, silent, function(callback) {
            let recording = WI.timelineManager.activeRecording;
            let timeline = recording.timelines.get(timelineType ?? WI.TimelineRecord.Type.Script);
            let recordAddedListener = timeline.addEventListener(WI.Timeline.Event.RecordAdded, function(recordAddedEvent) {
                let {record} = recordAddedEvent.data;
                if (eventType && record.eventType !== eventType)
                    return;
                timeline.removeEventListener(WI.Timeline.Event.RecordAdded, recordAddedListener);
                callback();
            });
        });
    }

    InspectorTest.TimelineEvent.captureTimelineWithMarker = function({expression, checkMarker, markerType, silent = false}) {
        return captureTimeline(expression, silent, function(callback) {
            let recording = WI.timelineManager.activeRecording;
            let markerAddedListener = recording.addEventListener(WI.TimelineRecording.Event.MarkerAdded, function(markerAddedEvent) {
                let {marker} = markerAddedEvent.data;
                if ((markerType && marker.type !== markerType) || (checkMarker && !checkMarker(marker)))
                    return;
                recording.removeEventListener(WI.TimelineRecording.Event.MarkerAdded, markerAddedListener);
                callback();
            });
        });
    }
});
