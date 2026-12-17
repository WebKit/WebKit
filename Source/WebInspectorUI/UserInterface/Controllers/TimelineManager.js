/*
 * Copyright (C) 2013, 2016 Apple Inc. All rights reserved.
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

WI.TimelineManager = class TimelineManager extends WI.Object
{
    constructor()
    {
        super();

        this._enabled = false;

        WI.Frame.addEventListener(WI.Frame.Event.ProvisionalLoadStarted, this._provisionalLoadStarted, this);
        WI.Frame.addEventListener(WI.Frame.Event.MainResourceDidChange, this._mainResourceDidChange, this);
        WI.TimelineRecording.addEventListener(WI.TimelineRecording.Event.Reset, this._recordingReset, this);

        WI.consoleManager.addEventListener(WI.ConsoleManager.Event.MessageAdded, this._handleMessageAdded, this);

        WI.targetManager.addEventListener(WI.TargetManager.Event.TargetRemoved, this._handleTargetRemoved, this);
        WI.Target.addEventListener(WI.Target.Event.NameChanged, this._handleTargetNameChanged, this);
        WI.targetManager.addEventListener(WI.TargetManager.Event.ProcessLeaderChanged, this._handleProcessLeaderChanged, this);

        this._enabledTimelineTypesSetting = new WI.Setting("enabled-instrument-types", WI.TimelineManager.defaultTimelineTypes());

        this._capturingState = TimelineManager.CapturingState.Inactive;
        this._capturingStartTime = NaN;
        this._capturingEndTime = NaN;

        this._openConsoleTimeRecords = new WeakMap;

        // For each process key, the top-level records of frame targets in that process that no rendering frame has
        // covered yet. See `_addBufferedRecordsToRenderingFrame`.
        this._recordsAwaitingRenderingFrameForProcess = new Map;

        // For each process key, the last rendering frame that arrived. A record that was still open when that frame
        // ended arrives after it, and still joins it. See `_bufferRecordForRenderingFrame`.
        this._lastRenderingFrameForProcess = new Map;

        // The last known URL of the frame of each frame target. While a frame navigates within its process, its target
        // has no execution context, and its `displayName` is a generic label.
        this._lastKnownFrameURLForTarget = new WeakMap;

        // The target that started capturing on its own (with `console.profile()` or auto-capture), if any. The
        // frontend does not start it, since it has already started its own domains, and a target that the frontend
        // started ignores its own `console.profileEnd()`.
        this._programmaticStartTarget = null;
        this._programmaticStopTarget = null;

        // For each target, the domains that are tracking and have not reported that they stopped, each
        // mapped to whether the frontend started it. Capturing only finishes stopping once this is empty.
        this._trackingDomainsForTarget = new Map;

        // For each target, the domains of earlier captures whose stops are still expected, oldest first. Each entry says
        // which capture it belongs to and whether the user stopped waiting for it, or cleared it and then restarted. Their
        // stops are ignored.
        this._previousCaptureTrackingDomainsForTarget = new Map;

        // Matches the answer to a stop command with the capture that sent it.
        this._captureIdentifier = 0;
        // For each target, the time at which each of its domains started in the current capture. Each domain is
        // started by its own command, so they can start far apart.
        this._trackingStartTimesForTarget = new Map;

        this._capturingBecameActive = false;
        this._resetWhenStopped = false;
        this._heapSnapshotCapturesByTimestamp = new Map;
        this._autoCaptureTimelineTypes = [];
        this._shouldUpdateAutoCaptureInstrumentsWhenInactive = false;

        this._isCapturingPageReload = false;
        this._autoCaptureOnPageLoad = false;
        this._mainResourceForAutoCapturing = null;
        this._shouldSetAutoCapturingMainResource = false;
        this._transitioningPageTarget = false;

        this._webTimelineScriptRecordsExpectingScriptProfilerEventsForTarget = new Map;
        this._scriptProfilerRecordsForTarget = new Map;

        this._boundStopCapturing = this.stopCapturing.bind(this);
        this._stopCapturingTimeout = undefined;
        this._deadTimeTimeout = undefined;
        this._lastDeadTimeTickle = 0;
    }

    // Agent

    get domains() { return ["Timeline"]; }

    activateExtraDomain(domain)
    {
        // COMPATIBILITY (iOS 14.0): Inspector.activateExtraDomains was removed in favor of a declared debuggable type

        console.assert(domain === "Timeline");

        for (let target of WI.targets)
            this.initializeTarget(target);
    }

    // Target

    initializeTarget(target)
    {
        if (!this._enabled)
            return;

        // COMPATIBILITY (iOS 13): Timeline.enable did not exist yet.
        // COMPATIBILITY (macOS 15.4, iOS 18.4): `Timeline.enable` did not exist yet for Worker targets.
        if (target.hasCommand("Timeline.enable"))
            target.TimelineAgent.enable();

        this._updateAutoCaptureInstruments([target]);

        if (target.hasCommand("Timeline.setAutoCaptureEnabled"))
            target.TimelineAgent.setAutoCaptureEnabled(this._autoCaptureOnPageLoad);

        // Targets created while capturing, including provisional targets, are instrumented too.
        if (this._capturingState === TimelineManager.CapturingState.Starting || this._capturingState === TimelineManager.CapturingState.Active)
            this._activeRecording.startInstrumentationForTarget(target);
    }

    transitionPageTarget()
    {
        this._transitioningPageTarget = true;
    }

    // Static

    static defaultTimelineTypes()
    {
        if (WI.sharedApp.debuggableType === WI.DebuggableType.JavaScript || WI.sharedApp.debuggableType === WI.DebuggableType.ITML) {
            return [
                WI.TimelineRecord.Type.Script,
                WI.TimelineRecord.Type.HeapAllocations,
            ];
        }

        if (WI.sharedApp.debuggableType === WI.DebuggableType.ServiceWorker) {
            // FIXME: Support Network Timeline in ServiceWorker.
            let defaultTypes = [
                WI.TimelineRecord.Type.Script,
                WI.TimelineRecord.Type.HeapAllocations,
            ];
            if (WI.UserTimingInstrument.supported())
                defaultTypes.push(WI.TimelineRecord.Type.UserTiming);
            return defaultTypes;
        }

        let defaultTypes = [];

        if (WI.ScreenshotsInstrument.supported())
            defaultTypes.push(WI.TimelineRecord.Type.Screenshots);

        defaultTypes.push(WI.TimelineRecord.Type.Network);
        defaultTypes.push(WI.TimelineRecord.Type.Layout);
        defaultTypes.push(WI.TimelineRecord.Type.Script);
        defaultTypes.push(WI.TimelineRecord.Type.RenderingFrame);
        defaultTypes.push(WI.TimelineRecord.Type.CPU);

        if (WI.UserTimingInstrument.supported())
            defaultTypes.push(WI.TimelineRecord.Type.UserTiming);

        return defaultTypes;
    }

    static availableTimelineTypes()
    {
        let types = WI.TimelineManager.defaultTimelineTypes();
        if (WI.sharedApp.debuggableType === WI.DebuggableType.JavaScript || WI.sharedApp.debuggableType === WI.DebuggableType.ServiceWorker || WI.sharedApp.debuggableType === WI.DebuggableType.ITML)
            return types;

        let cpuIndex = types.indexOf(WI.TimelineRecord.Type.CPU);
        types.insertAtIndex(WI.TimelineRecord.Type.Memory, cpuIndex + 1);
        types.insertAtIndex(WI.TimelineRecord.Type.HeapAllocations, cpuIndex + 2);

        types.insertAtIndex(WI.TimelineRecord.Type.Media, types.indexOf(WI.TimelineRecord.Type.Layout) + 1);

        return types;
    }

    static synthesizeImportError(message)
    {
        message = WI.UIString("Timeline Recording Import Error: %s").format(message);

        if (window.InspectorTest) {
            // eslint-disable-next-line no-console
            console.error(message);
            return;
        }

        let consoleMessage = new WI.ConsoleMessage(WI.mainTarget, WI.ConsoleMessage.MessageSource.Other, WI.ConsoleMessage.MessageLevel.Error, message);
        consoleMessage.shouldRevealConsole = true;

        WI.consoleLogViewController.appendConsoleMessage(consoleMessage);
    }

    static _belongsInRenderingFrame(record)
    {
        // These are the records that the backend nests under its own rendering frames (see `InspectorTimelineAgent::shouldNestUnder`).
        switch (record.type) {
        case WI.TimelineRecord.Type.Layout:
            return true;
        case WI.TimelineRecord.Type.Script:
            return record.eventType !== WI.ScriptTimelineRecord.EventType.ConsoleProfileRecorded;
        }
        return false;
    }

    // Public

    get capturingState() { return this._capturingState; }

    reset()
    {
        if (this._capturingState === TimelineManager.CapturingState.Starting || this._capturingState === TimelineManager.CapturingState.Active)
            this.stopCapturing();

        for (let recording of this._recordings ?? [])
            recording.close();

        this._recordings = [];
        this._activeRecording = null;
        this._heapSnapshotCapturesByTimestamp.clear();
        this._nextRecordingIdentifier = 1;

        this._loadNewRecording();
    }

    // The current recording that new timeline records will be appended to, if any.
    get activeRecording()
    {
        console.assert(this._activeRecording || !this.isCapturing());
        return this._activeRecording;
    }

    get autoCaptureOnPageLoad()
    {
        return this._autoCaptureOnPageLoad;
    }

    set autoCaptureOnPageLoad(autoCapture)
    {
        console.assert(this._enabled);

        autoCapture = !!autoCapture;

        if (this._autoCaptureOnPageLoad === autoCapture)
            return;

        this._autoCaptureOnPageLoad = autoCapture;

        for (let target of WI.targets) {
            if (target.hasCommand("Timeline.setAutoCaptureEnabled"))
                target.TimelineAgent.setAutoCaptureEnabled(this._autoCaptureOnPageLoad);
        }
    }

    get enabledTimelineTypes()
    {
        let availableTimelineTypes = WI.TimelineManager.availableTimelineTypes();
        return this._enabledTimelineTypesSetting.value.filter((type) => availableTimelineTypes.includes(type));
    }

    set enabledTimelineTypes(x)
    {
        this._enabledTimelineTypesSetting.value = x || [];

        // A target stops a capture that it started itself with the instruments it has at that time, so changing them
        // while capturing would leave some of them running.
        if (this.isCapturing()) {
            this._shouldUpdateAutoCaptureInstrumentsWhenInactive = true;
            return;
        }

        this._updateAutoCaptureInstruments(WI.targets);
    }

    isCapturing()
    {
        return this._capturingState !== TimelineManager.CapturingState.Inactive;
    }

    isCapturingPageReload()
    {
        return this._isCapturingPageReload;
    }

    willAutoStop()
    {
        return !!this._stopCapturingTimeout;
    }

    relaxAutoStop()
    {
        if (this._stopCapturingTimeout) {
            clearTimeout(this._stopCapturingTimeout);
            this._stopCapturingTimeout = undefined;
        }

        if (this._deadTimeTimeout) {
            clearTimeout(this._deadTimeTimeout);
            this._deadTimeTimeout = undefined;
        }
    }

    enable()
    {
        if (this._enabled)
            return;

        this._enabled = true;

        this.reset();

        for (let target of WI.targets)
            this.initializeTarget(target);
    }

    disable()
    {
        if (!this._enabled)
            return;

        this.reset();

        for (let target of WI.targets) {
            // COMPATIBILITY (iOS 13): Timeline.disable did not exist yet.
            // COMPATIBILITY (macOS 15.4, iOS 18.4): `Timeline.disable` did not exist yet for Worker targets.
            if (target.hasCommand("Timeline.disable"))
                target.TimelineAgent.disable();
        }

        // The agents are disabled, so nothing will report that it stopped anymore.
        this._trackingDomainsForTarget.clear();
        this._previousCaptureTrackingDomainsForTarget.clear();
        if (this._capturingState === TimelineManager.CapturingState.Stopping)
            this._finishStoppingCapturingIfPossible();

        this._enabled = false;
    }

    startCapturing(shouldCreateRecording, {autoCapture} = {})
    {
        console.assert(this._enabled);

        console.assert(this._capturingState === TimelineManager.CapturingState.Stopping || this._capturingState === TimelineManager.CapturingState.Inactive, "TimelineManager is already capturing.");
        if (this._capturingState !== TimelineManager.CapturingState.Stopping && this._capturingState !== TimelineManager.CapturingState.Inactive)
            return;

        // Elect before moving to Starting, so that processLeaders is up to date when instruments start and
        // _handleProcessLeaderChanged does not start leaders a second time.
        WI.targetManager.electProcessLeadersIfNeeded();

        let clearPending = this._resetWhenStopped;
        this._resetWhenStopped = false;
        if (clearPending)
            this._activeRecording.reset();

        if (!this._activeRecording || shouldCreateRecording)
            this._loadNewRecording();

        // Capturing can restart while the previous capture is still stopping. Keep that capture's domains apart, so
        // that their stops are ignored, and, if the capture was cleared, so that its late reports are dropped.
        if (this._capturingState === TimelineManager.CapturingState.Stopping)
            this._setAsideTrackingDomains(clearPending);

        ++this._captureIdentifier;
        this._programmaticStopTarget = null;
        this._trackingStartTimesForTarget.clear();
        this._recordsAwaitingRenderingFrameForProcess.clear();
        this._lastRenderingFrameForProcess.clear();

        this._updateCapturingState(TimelineManager.CapturingState.Starting);

        this._capturingStartTime = NaN;
        this._activeRecording.start(this._programmaticStartTarget, {autoCapture});
    }

    stopCapturing()
    {
        console.assert(this._enabled);

        console.assert(this._capturingState === TimelineManager.CapturingState.Starting || this._capturingState === TimelineManager.CapturingState.Active, "TimelineManager is not capturing.");
        if (this._capturingState !== TimelineManager.CapturingState.Starting && this._capturingState !== TimelineManager.CapturingState.Active)
            return;

        this._updateCapturingState(TimelineManager.CapturingState.Stopping);

        this._capturingEndTime = NaN;
        this._activeRecording.stop();

        // Stop every domain that capturing waits for, including ones that a target started on its own (e.g. with
        // `console.profile()`) or whose instrument was removed from the recording.
        for (let [target, trackingDomains] of this._trackingDomainsForTarget) {
            for (let [domain, startedByFrontend] of trackingDomains) {
                // The target that stopped programmatically stops what it started itself, and a stop command could
                // reach a capture that it has already restarted.
                if (target === this._programmaticStopTarget && !startedByFrontend)
                    continue;

                this._stopTrackingDomainForTarget(target, domain);
            }
        }

        // Finish now if nothing is left to wait for. A programmatic stop finishes in `capturingStopped` instead,
        // after it has recorded the end time.
        if (!this._programmaticStopTarget)
            this._finishStoppingCapturingIfPossible();
    }

    stopWaitingForTargets()
    {
        console.assert(this._enabled);

        console.assert(this._capturingState === TimelineManager.CapturingState.Stopping, "TimelineManager is not stopping.");
        if (this._capturingState !== TimelineManager.CapturingState.Stopping)
            return;

        // The targets may still report later, even during the next capture.
        const abandoned = true;
        this._setAsideTrackingDomains(abandoned);
        this._finishStoppingCapturingIfPossible();
    }

    stopCapturingAndResetActiveRecording()
    {
        console.assert(this._enabled);

        console.assert(this.isCapturing(), "TimelineManager is not capturing.");
        if (!this.isCapturing())
            return;

        // The capture delivers its remaining records until the stop finishes, so the recording is reset
        // when the stop finishes, not now.
        this._resetWhenStopped = true;

        if (this._capturingState !== TimelineManager.CapturingState.Stopping)
            this.stopCapturing();
    }

    async processJSON({filename, json, error})
    {
        if (error) {
            WI.TimelineManager.synthesizeImportError(error);
            return;
        }

        if (typeof json !== "object" || json === null) {
            WI.TimelineManager.synthesizeImportError(WI.UIString("invalid JSON"));
            return;
        }

        if (!json.recording || typeof json.recording !== "object" || !json.overview || typeof json.overview !== "object" || typeof json.version !== "number") {
            WI.TimelineManager.synthesizeImportError(WI.UIString("invalid JSON"));
            return;
        }

        if (json.version !== WI.TimelineRecording.SerializationVersion) {
            WI.TimelineManager.synthesizeImportError(WI.UIString("unsupported version"));
            return;
        }

        let recordingData = json.recording;
        let overviewData = json.overview;

        let identifier = this._nextRecordingIdentifier++;
        let newRecording = await WI.TimelineRecording.import(identifier, recordingData, filename);
        this._recordings.push(newRecording);

        this.dispatchEventToListeners(WI.TimelineManager.Event.RecordingCreated, {recording: newRecording});

        if (this._capturingState === TimelineManager.CapturingState.Starting || this._capturingState === TimelineManager.CapturingState.Active)
            this.stopCapturing();

        // Nothing waits for a cleared capture anymore. Stop waiting for it, which resets its recording, so that what it
        // still sends (e.g. its last Heap snapshot) is dropped instead of reaching the imported recording.
        if (this._resetWhenStopped)
            this.stopWaitingForTargets();

        let oldRecording = this._activeRecording;
        if (oldRecording) {
            const importing = true;
            oldRecording.unloaded(importing);
        }

        this._activeRecording = newRecording;

        this.dispatchEventToListeners(WI.TimelineManager.Event.RecordingLoaded, {oldRecording});
        this.dispatchEventToListeners(WI.TimelineManager.Event.RecordingImported, {recording: newRecording, overviewData});
    }

    computeElapsedTime(timestamp)
    {
        if (!this._activeRecording)
            return 0;

        return this._activeRecording.computeElapsedTime(timestamp);
    }

    scriptProfilerIsTracking()
    {
        return this._scriptProfilerRecordsForTarget.size;
    }

    isTrackingDomainForTarget(target, domain)
    {
        return !!this._trackingDomainsForTarget.get(target)?.has(domain);
    }

    willStartTrackingForTarget(target, domain)
    {
        console.assert(this.isCapturing());

        // A destroyed target is no longer waited for (see `_handleTargetRemoved`).
        if (target.isDestroyed)
            return;

        // Expect a stop from the target even before it reports that it started, because messages
        // from a provisional target are held until it is committed.
        this._trackingDomainsForTarget.getOrInsertComputed(target, () => new Map).set(domain, true);
    }

    // ConsoleObserver, HeapObserver

    heapSnapshotAdded(timestamp, snapshot)
    {
        if (!this._enabled)
            return;

        // A snapshot of a Heap capture is parsed in a worker and can arrive after its capture stopped,
        // so drop it when its recording was cleared in the meantime.
        let capture = this._heapSnapshotCapturesByTimestamp.take(timestamp);
        if (capture && capture.recording.resetCount !== capture.resetCount)
            return;

        this._addRecord(new WI.HeapAllocationsTimelineRecord(timestamp, snapshot));
    }

    // TimelineObserver

    capturingStarted(target, domain, startTime)
    {
        // Events that were already on their way when Timeline was disabled must not start a new capture.
        if (!this._enabled)
            return;

        // Ignore late events from a destroyed target, which is no longer waited for (see `_handleTargetRemoved`).
        if (target.isDestroyed)
            return;

        // Each agent reports a start before its matching stop, so a start for a domain whose stop from the previous
        // capture is still expected belongs to that capture.
        if (this._previousCaptureTrackingDomainsForTarget.get(target)?.has(domain))
            return;

        // The frontend didn't start capturing, so this is a programmatic start. The target that stopped
        // programmatically can start again before every other target has stopped (e.g. `console.profileEnd()` then
        // `console.profile()`), which starts a new capture.
        let restartedProgrammatically = this._capturingState === TimelineManager.CapturingState.Stopping && target === this._programmaticStopTarget;
        if (restartedProgrammatically) {
            // The stopped capture never finishes, so its auto-capture state must not carry over.
            this._resetAutoCaptureState();
        }
        if (this._capturingState === TimelineManager.CapturingState.Inactive || restartedProgrammatically) {
            this._programmaticStartTarget = target;
            this._activeRecording.addScriptInstrumentForProgrammaticCapture();
            this.startCapturing();
        }

        if (!isNaN(startTime))
            this._trackingStartTimesForTarget.getOrInsertComputed(target, () => new Map).set(domain, startTime);

        let trackingDomains = this._trackingDomainsForTarget.getOrInsertComputed(target, () => new Map);
        if (!trackingDomains.has(domain)) {
            trackingDomains.set(domain, false);

            // A target that starts on its own after capturing was asked to stop (e.g. with `console.profile()`)
            // must be stopped too.
            if (this._capturingState === TimelineManager.CapturingState.Stopping)
                this._stopTrackingDomainForTarget(target, domain);
        }

        if (!isNaN(startTime)) {
            if (isNaN(this._capturingStartTime) || startTime < this._capturingStartTime)
                this._capturingStartTime = startTime;

            this._activeRecording.initializeTimeBoundsIfNecessary(startTime);
        }

        // Only the first target to start makes capturing active, unless capturing was already asked to stop.
        if (this._capturingState !== TimelineManager.CapturingState.Starting)
            return;

        this._lastDeadTimeTickle = 0;

        this._webTimelineScriptRecordsExpectingScriptProfilerEventsForTarget.clear();

        this._activeRecording.capturingStarted(this._capturingStartTime);

        // A capture that restarted before the previous one finished stopping still has its listeners.
        if (!this._capturingBecameActive) {
            this._capturingBecameActive = true;

            WI.settings.timelinesAutoStop.addEventListener(WI.Setting.Event.Changed, this._handleTimelinesAutoStopSettingChanged, this);

            WI.Frame.addEventListener(WI.Frame.Event.ResourceWasAdded, this._resourceWasAdded, this);
            WI.Target.addEventListener(WI.Target.Event.ResourceAdded, this._resourceWasAdded, this);

            WI.heapManager.addEventListener(WI.HeapManager.Event.GarbageCollected, this._garbageCollected, this);

            WI.memoryManager.addEventListener(WI.MemoryManager.Event.MemoryPressure, this._memoryPressure, this);

            WI.DOMNode.addEventListener(WI.DOMNode.Event.DidFireEvent, this._handleDOMNodeDidFireEvent, this);
            WI.DOMNode.addEventListener(WI.DOMNode.Event.PowerEfficientPlaybackStateChanged, this._handleDOMNodePowerEfficientPlaybackStateChanged, this);
        }

        this._updateCapturingState(TimelineManager.CapturingState.Active, {startTime: this._capturingStartTime});
    }

    capturingStopped(target, domain, endTime)
    {
        if (!this._enabled)
            return;

        // See `capturingStarted`. A stop from a destroyed target isn't a programmatic stop either.
        if (target.isDestroyed)
            return;

        let previousTrackingDomains = this._previousCaptureTrackingDomainsForTarget.get(target);
        let previousCaptures = previousTrackingDomains?.get(domain);
        if (previousCaptures) {
            previousCaptures.shift();
            if (!previousCaptures.length)
                previousTrackingDomains.delete(domain);
            if (!previousTrackingDomains.size)
                this._previousCaptureTrackingDomainsForTarget.delete(target);

            this._stopWaitingIfPossible();
            return;
        }

        let trackingDomains = this._trackingDomainsForTarget.get(target);
        let startedByFrontend = !!trackingDomains?.get(domain);
        if (trackingDomains) {
            trackingDomains.delete(domain);
            if (!trackingDomains.size)
                this._trackingDomainsForTarget.delete(target);
        }

        // The frontend didn't stop capturing, so this was a programmatic stop. A target that the frontend
        // started can also stop on its own (e.g. when it is being destroyed), which doesn't stop capturing.
        if (this._capturingState === TimelineManager.CapturingState.Active && !startedByFrontend) {
            this._programmaticStopTarget = target;
            this.stopCapturing();
        }

        if (!isNaN(endTime)) {
            if (isNaN(this._capturingEndTime) || endTime > this._capturingEndTime)
                this._capturingEndTime = endTime;
        }

        this._stopWaitingIfPossible();
    }

    autoCaptureStarted(target)
    {
        console.assert(this._enabled);

        let waitingForCapturingStartedEvent = this._capturingState === TimelineManager.CapturingState.Starting;

        if (this._capturingState === TimelineManager.CapturingState.Starting || this._capturingState === TimelineManager.CapturingState.Active)
            this.stopCapturing();

        // We may already have an fresh TimelineRecording created if autoCaptureStarted is received
        // between sending the Timeline.start command and receiving Timeline.capturingStarted event.
        // In that case, there is no need to call startCapturing again. Reuse the fresh recording.
        if (!waitingForCapturingStartedEvent) {
            this._programmaticStartTarget = target;

            const createNewRecording = true;
            this.startCapturing(createNewRecording, {autoCapture: true});
        }

        this._shouldSetAutoCapturingMainResource = true;
    }

    eventRecorded(target, recordPayload)
    {
        if (!this._enabled)
            return;

        // FIXME: <https://webkit.org/b/333956> A record of a cleared capture can still arrive after its domain reported that it stopped.
        if (this._isTrackingDomainAbandoned(target, "Timeline"))
            return;

        console.assert(this.isCapturing());
        if (!this.isCapturing())
            return;

        if (target instanceof WI.FrameTarget)
            this._updateLastKnownFrameURL(target);

        var records = [];
        let topLevelRecords = [];

        // Iterate over the records tree using a stack. Doing this recursively has
        // been known to cause a call stack overflow. https://webkit.org/b/79106
        var stack = [{array: [recordPayload], parent: null, parentRecord: null, index: 0}];
        while (stack.length) {
            var entry = stack.lastValue;
            var recordPayloads = entry.array;

            if (entry.index < recordPayloads.length) {
                var recordPayload = recordPayloads[entry.index];
                var record = this._processRecord(target, recordPayload, entry.parent);
                if (record) {
                    record.parent = entry.parentRecord;
                    records.push(record);
                    if (entry.parentRecord)
                        entry.parentRecord.children.push(record);
                    else
                        topLevelRecords.push(record);
                }

                if (recordPayload.children && recordPayload.children.length)
                    stack.push({array: recordPayload.children, parent: recordPayload, parentRecord: record || entry.parentRecord, index: 0});
                ++entry.index;
            } else
                stack.pop();
        }

        for (let record of topLevelRecords) {
            if (record.type === WI.TimelineRecord.Type.RenderingFrame)
                this._addBufferedRecordsToRenderingFrame(target, record);
            else if (target.type === WI.TargetType.Frame && WI.TimelineManager._belongsInRenderingFrame(record))
                this._bufferRecordForRenderingFrame(target, record);
        }

        for (var record of records) {
            // Only show frames in which work happened.
            if (record.type === WI.TimelineRecord.Type.RenderingFrame && !record.children.length)
                continue;

            this._addRecord(record);
        }
    }

    // PageObserver

    pageDOMContentLoadedEventFired(timestamp)
    {
        if (!this._enabled)
            return;

        console.assert(this._activeRecording);

        let computedTimestamp = this._activeRecording.computeElapsedTime(timestamp);

        if (WI.networkManager.mainFrame)
            WI.networkManager.mainFrame.markDOMContentReadyEvent(computedTimestamp);

        let eventMarker = new WI.TimelineMarker(computedTimestamp, WI.TimelineMarker.Type.DOMContentEvent);
        this._activeRecording.addEventMarker(eventMarker);
    }

    pageLoadEventFired(timestamp)
    {
        if (!this._enabled)
            return;

        console.assert(this._activeRecording);

        let computedTimestamp = this._activeRecording.computeElapsedTime(timestamp);

        if (WI.networkManager.mainFrame)
            WI.networkManager.mainFrame.markLoadEvent(computedTimestamp);

        let eventMarker = new WI.TimelineMarker(computedTimestamp, WI.TimelineMarker.Type.LoadEvent);
        this._activeRecording.addEventMarker(eventMarker);

        this._stopAutoRecordingSoon();
    }

    // CPUProfilerObserver

    cpuProfilerTrackingStarted(target, timestamp)
    {
        this.capturingStarted(target, "CPUProfiler", timestamp);
    }

    cpuProfilerTrackingUpdated(target, event)
    {
        if (!this._enabled)
            return;

        if (this._isTrackingDomainAbandoned(target, "CPUProfiler"))
            return;

        console.assert(this.isCapturing());
        if (!this.isCapturing())
            return;

        this._addProcessRecord(target, new WI.CPUTimelineRecord(event));
    }

    cpuProfilerTrackingCompleted(target, timestamp)
    {
        this.capturingStopped(target, "CPUProfiler", timestamp);
    }

    // ScriptProfilerObserver

    scriptProfilerTrackingStarted(target, timestamp)
    {
        if (this._isTrackingDomainAbandoned(target, "ScriptProfiler"))
            return;

        console.assert(!this._scriptProfilerRecordsForTarget.has(target), this._scriptProfilerRecordsForTarget, target);
        this._scriptProfilerRecordsForTarget.set(target, []);

        this.capturingStarted(target, "ScriptProfiler", timestamp);
    }

    scriptProfilerTrackingUpdated(target, event)
    {
        if (!this._enabled)
            return;

        if (this._isTrackingDomainAbandoned(target, "ScriptProfiler"))
            return;

        let {startTime, endTime, type} = event;
        let scriptRecordType = this._scriptProfilerTypeToScriptTimelineRecordType(type);
        let record = new WI.ScriptTimelineRecord(target, scriptRecordType, startTime, endTime);
        record.__scriptProfilerType = type;

        let scriptProfilerRecords = this._scriptProfilerRecordsForTarget.get(target);
        console.assert(scriptProfilerRecords, this._scriptProfilerRecordsForTarget, target);
        scriptProfilerRecords.push(record);

        // "Other" events, generated by Web content, will have wrapping Timeline records
        // and need to be merged. Non-Other events, generated purely by the JavaScript
        // engine or outside of the page via APIs, will not have wrapping Timeline
        // records, so these records can just be added right now.
        if (type !== InspectorBackend.Enum.ScriptProfiler.EventType.Other)
            this._addRecord(record);
    }

    scriptProfilerTrackingCompleted(target, timestamp, samples)
    {
        if (this._enabled && !this._isTrackingDomainAbandoned(target, "ScriptProfiler")) {
            let scriptTimeline = this._activeRecording.timelineForRecordType(WI.TimelineRecord.Type.Script);

            let scriptProfilerRecords = this._scriptProfilerRecordsForTarget.get(target);
            console.assert(scriptProfilerRecords, this._scriptProfilerRecordsForTarget, target);

            let webTimelineScriptRecordsExpectingScriptProfilerEvents = this._webTimelineScriptRecordsExpectingScriptProfilerEventsForTarget.get(target) || [];

            // Script that ran while only Timeline was tracking (e.g. while the target was busy loading the page that
            // started an auto-capture) has a Timeline record but no ScriptProfiler event, and the other way around.
            let trackingStartTimes = this._trackingStartTimesForTarget.get(target);
            let scriptProfilerStartTime = trackingStartTimes?.get("ScriptProfiler") ?? NaN;
            if (!isNaN(scriptProfilerStartTime)) {
                webTimelineScriptRecordsExpectingScriptProfilerEvents = webTimelineScriptRecordsExpectingScriptProfilerEvents.filter((record) => record.startTime >= scriptProfilerStartTime);
                this._webTimelineScriptRecordsExpectingScriptProfilerEventsForTarget.set(target, webTimelineScriptRecordsExpectingScriptProfilerEvents);
            }

            console.assert(scriptProfilerRecords.length >= webTimelineScriptRecordsExpectingScriptProfilerEvents.length);

            if (samples) {
                let {stackTraces} = samples;

                // Calculate a per-sample duration.
                let timestampIndex = 0;
                let timestampCount = stackTraces.length;
                let sampleDurations = new Array(timestampCount);
                let sampleDurationIndex = 0;
                const defaultDuration = 1 / 1000; // 1ms.
                for (let i = 0; i < scriptProfilerRecords.length; ++i) {
                    let record = scriptProfilerRecords[i];

                    // Use a default duration for timestamps recorded outside of ScriptProfiler events.
                    while (timestampIndex < timestampCount && stackTraces[timestampIndex].timestamp < record.startTime) {
                        sampleDurations[sampleDurationIndex++] = defaultDuration;
                        timestampIndex++;
                    }

                    // Average the duration per sample across all samples during the record.
                    let samplesInRecord = 0;
                    while (timestampIndex < timestampCount && stackTraces[timestampIndex].timestamp < record.endTime) {
                        timestampIndex++;
                        samplesInRecord++;
                    }
                    if (samplesInRecord) {
                        let averageDuration = (record.endTime - record.startTime) / samplesInRecord;
                        sampleDurations.fill(averageDuration, sampleDurationIndex, sampleDurationIndex + samplesInRecord);
                        sampleDurationIndex += samplesInRecord;
                    }
                }

                // Use a default duration for timestamps recorded outside of ScriptProfiler events.
                if (timestampIndex < timestampCount)
                    sampleDurations.fill(defaultDuration, sampleDurationIndex);

                this._activeRecording.updateCallingContextTrees(target, stackTraces, sampleDurations);

                // FIXME: This transformation should not be needed after introducing ProfileView.
                // Once we eliminate ProfileNodeTreeElements and ProfileNodeDataGridNodes.
                // <https://webkit.org/b/154973> Web Inspector: Timelines UI redesign: Remove TimelineSidebarPanel
                let topDownCallingContextTree = scriptTimeline.callingContextTree(target, WI.CallingContextTree.Type.TopDown);
                console.assert(topDownCallingContextTree, scriptTimeline);
                for (let i = 0; i < scriptProfilerRecords.length; ++i) {
                    let record = scriptProfilerRecords[i];
                    record.profilePayload = topDownCallingContextTree.toCPUProfilePayload(record.startTime, record.endTime);
                }
            }

            // Associate the ScriptProfiler created records with Web Timeline records.
            // Filter out the already added ScriptProfiler events which should not have been wrapped.
            if (WI.sharedApp.debuggableType !== WI.DebuggableType.JavaScript && WI.sharedApp.debuggableType !== WI.DebuggableType.ITML) {
                scriptProfilerRecords = scriptProfilerRecords.filter((x) => x.__scriptProfilerType === InspectorBackend.Enum.ScriptProfiler.EventType.Other);
                this._scriptProfilerRecordsForTarget.set(target, scriptProfilerRecords);

                // ScriptProfiler events from before this target's Timeline started have no Timeline record to join.
                let timelineStartTime = trackingStartTimes?.get("Timeline") ?? NaN;
                if (!isNaN(timelineStartTime)) {
                    for (let record of scriptProfilerRecords) {
                        if (record.startTime < timelineStartTime)
                            this._addRecord(record);
                    }
                    scriptProfilerRecords = scriptProfilerRecords.filter((record) => record.startTime >= timelineStartTime);
                }

                this._mergeScriptProfileRecords(scriptProfilerRecords, webTimelineScriptRecordsExpectingScriptProfilerEvents);
            }

            this._scriptProfilerRecordsForTarget.delete(target);

            scriptTimeline.refresh();
        }

        this.capturingStopped(target, "ScriptProfiler", timestamp);
    }

    // MemoryObserver

    memoryTrackingStarted(target, timestamp)
    {
        this.capturingStarted(target, "Memory", timestamp);
    }

    memoryTrackingUpdated(target, event)
    {
        if (!this._enabled)
            return;

        if (this._isTrackingDomainAbandoned(target, "Memory"))
            return;

        console.assert(this.isCapturing());
        if (!this.isCapturing())
            return;

        this._addProcessRecord(target, new WI.MemoryTimelineRecord(event.timestamp, event.categories));
    }

    memoryTrackingCompleted(target, timestamp)
    {
        this.capturingStopped(target, "Memory", timestamp);
    }

    // HeapAllocationsInstrument, HeapObserver

    // These return whether the snapshot belongs to a capture that the user stopped waiting for, or cleared and then
    // restarted, so that the snapshot, which is parsed asynchronously, can be skipped instead of recorded.
    heapSnapshotTaken(target, timestamp)
    {
        let abandoned = this._isTrackingDomainAbandoned(target, "Heap");

        // A target that failed to start tracking reports that it stopped without a snapshot.
        if (!abandoned && timestamp !== undefined) {
            this._heapSnapshotCapturesByTimestamp.set(timestamp, {
                recording: this._activeRecording,
                resetCount: this._activeRecording.resetCount,
            });
        }

        return abandoned;
    }

    heapTrackingStarted(target, timestamp)
    {
        let abandoned = this.heapSnapshotTaken(target, timestamp);
        this.capturingStarted(target, "Heap", timestamp);
        return abandoned;
    }

    heapTrackingCompleted(target, timestamp)
    {
        // Reporting the stop takes back the abandoned capture's expectation, so decide before it.
        let abandoned = this.heapSnapshotTaken(target, timestamp);
        this.capturingStopped(target, "Heap");
        return abandoned;
    }

    // AnimationObserver

    animationTrackingStarted(target, timestamp)
    {
        this.capturingStarted(target, "Animation", timestamp);
    }

    animationTrackingUpdated(target, timestamp, event)
    {
        if (!this._enabled)
            return;

        if (this._isTrackingDomainAbandoned(target, "Animation"))
            return;

        console.assert(this.isCapturing());
        if (!this.isCapturing())
            return;

        let mediaTimeline = this._activeRecording.timelineForRecordType(WI.TimelineRecord.Type.Media);
        console.assert(mediaTimeline);

        let record = mediaTimeline.recordForTrackingAnimationId(event.trackingAnimationId);
        if (!record) {
            let details = {
                trackingAnimationId: event.trackingAnimationId,
            };

            let eventType;
            if (event.animationName) {
                eventType = WI.MediaTimelineRecord.EventType.CSSAnimation;
                details.animationName = event.animationName;
            } else if (event.transitionProperty) {
                eventType = WI.MediaTimelineRecord.EventType.CSSTransition;
                details.transitionProperty = event.transitionProperty;
            } else {
                WI.reportInternalError(`Unknown event type for event '${JSON.stringify(event)}'`);
                return;
            }

            details.target = target;

            // A frame target sends no node until the frontend has requested the frame's document.
            let domNode = event.nodeId ? WI.domManager.nodeForIdInTarget(event.nodeId, target) : null;

            record = new WI.MediaTimelineRecord(eventType, domNode, details);
            this._addRecord(record);
        }

        record.updateAnimationState(timestamp, event.animationState);
    }

    animationTrackingCompleted(target, timestamp)
    {
        this.capturingStopped(target, "Animation", timestamp);
    }

    // Private

    _updateCapturingState(state, data = {})
    {
        if (this._capturingState === state)
            return;

        this._capturingState = state;

        this.dispatchEventToListeners(TimelineManager.Event.CapturingStateChanged, data);
    }

    _stopTrackingDomainForTarget(target, domain)
    {
        let captureIdentifier = this._captureIdentifier;
        let callback = () => {
            this._handleStopTrackingAnswered(target, domain, captureIdentifier);
        };

        switch (domain) {
        case "Timeline":
            target.TimelineAgent.stop(callback);
            return;

        case "ScriptProfiler":
            target.ScriptProfilerAgent.stopTracking(callback);
            return;

        case "CPUProfiler":
            target.CPUProfilerAgent.stopTracking(callback);
            return;

        case "Memory":
            target.MemoryAgent.stopTracking(callback);
            return;

        case "Heap":
            target.HeapAgent.stopTracking(callback);
            return;

        case "Animation":
            target.AnimationAgent.stopTracking(callback);
            return;
        }

        console.assert(false, "Unknown tracking domain", domain);
    }

    // A target reports that it stopped before it answers the stop command. Agents ignore a stop when they aren't
    // tracking, so if the stop of this capture is still expected, it will never come.
    _handleStopTrackingAnswered(target, domain, captureIdentifier)
    {
        if (!this._enabled)
            return;

        let previousTrackingDomains = this._previousCaptureTrackingDomainsForTarget.get(target);
        let previousCaptures = previousTrackingDomains?.get(domain);
        let index = previousCaptures?.findIndex((previousCapture) => previousCapture.captureIdentifier === captureIdentifier) ?? -1;
        if (index >= 0) {
            previousCaptures.splice(index, 1);
            if (!previousCaptures.length)
                previousTrackingDomains.delete(domain);
            if (!previousTrackingDomains.size)
                this._previousCaptureTrackingDomainsForTarget.delete(target);
        } else {
            let trackingDomains = this._trackingDomainsForTarget.get(target);
            if (captureIdentifier !== this._captureIdentifier || !trackingDomains?.delete(domain))
                return;

            if (!trackingDomains.size)
                this._trackingDomainsForTarget.delete(target);
        }

        // Nothing will complete these records anymore.
        if (domain === "ScriptProfiler")
            this._scriptProfilerRecordsForTarget.delete(target);

        this._stopWaitingIfPossible();
    }

    _resetAutoCaptureState()
    {
        this.relaxAutoStop();

        this._isCapturingPageReload = false;
        this._shouldSetAutoCapturingMainResource = false;
        this._mainResourceForAutoCapturing = null;
    }

    _setAsideTrackingDomains(abandoned)
    {
        let previousCapture = {captureIdentifier: this._captureIdentifier, abandoned};
        for (let [target, trackingDomains] of this._trackingDomainsForTarget) {
            // Nothing waits for these records anymore, because they are dropped when they arrive.
            if (abandoned && trackingDomains.has("ScriptProfiler"))
                this._scriptProfilerRecordsForTarget.delete(target);

            let previousTrackingDomains = this._previousCaptureTrackingDomainsForTarget.getOrInsertComputed(target, () => new Map);
            for (let domain of trackingDomains.keys())
                previousTrackingDomains.getOrInsertComputed(domain, () => []).push(previousCapture);
        }
        this._trackingDomainsForTarget.clear();
    }

    // A target reports in order, so what it reports now belongs to the oldest capture whose stop is still expected.
    // If a later capture in the queue was abandoned, everything ahead of it belongs to an earlier capture too.
    _isTrackingDomainAbandoned(target, domain)
    {
        let previousCaptures = this._previousCaptureTrackingDomainsForTarget.get(target)?.get(domain);
        return !!previousCaptures?.some((previousCapture) => previousCapture.abandoned);
    }

    _hasAbandonedTrackingDomainForTarget(target)
    {
        let previousTrackingDomains = this._previousCaptureTrackingDomainsForTarget.get(target);
        if (!previousTrackingDomains)
            return false;

        for (let previousCaptures of previousTrackingDomains.values()) {
            if (previousCaptures.some((previousCapture) => previousCapture.abandoned))
                return true;
        }
        return false;
    }

    // Called whenever a domain stops being waited for, because it reported that it stopped or its target was destroyed.
    _stopWaitingIfPossible()
    {
        switch (this._capturingState) {
        case TimelineManager.CapturingState.Starting:
            // A starting capture that waits for nothing will never become active (e.g. a restarted auto-capture whose
            // domains were already tracking).
            if (!this._trackingDomainsForTarget.size && !this._previousCaptureTrackingDomainsForTarget.size)
                this.stopCapturing();
            return;

        case TimelineManager.CapturingState.Stopping:
            this._finishStoppingCapturingIfPossible();
            return;
        }
    }

    _finishStoppingCapturingIfPossible()
    {
        console.assert(this._capturingState === TimelineManager.CapturingState.Stopping);

        // Wait until every target that is tracking has reported that it stopped or has been destroyed.
        if (this._trackingDomainsForTarget.size)
            return;

        if (this._capturingBecameActive) {
            WI.DOMNode.removeEventListener(WI.DOMNode.Event.DidFireEvent, this._handleDOMNodeDidFireEvent, this);
            WI.DOMNode.removeEventListener(WI.DOMNode.Event.PowerEfficientPlaybackStateChanged, this._handleDOMNodePowerEfficientPlaybackStateChanged, this);

            WI.heapManager.removeEventListener(WI.HeapManager.Event.GarbageCollected, this._garbageCollected, this);

            WI.memoryManager.removeEventListener(WI.MemoryManager.Event.MemoryPressure, this._memoryPressure, this);

            WI.Target.removeEventListener(WI.Target.Event.ResourceAdded, this._resourceWasAdded, this);
            WI.Frame.removeEventListener(WI.Frame.Event.ResourceWasAdded, this._resourceWasAdded, this);

            WI.settings.timelinesAutoStop.removeEventListener(WI.Setting.Event.Changed, this._handleTimelinesAutoStopSettingChanged, this);

            this._capturingBecameActive = false;
        }

        this._activeRecording.capturingStopped(this._capturingEndTime);

        // These records are already in the recording; they just stay outside of any rendering frame.
        this._recordsAwaitingRenderingFrameForProcess.clear();
        this._lastRenderingFrameForProcess.clear();

        if (this._resetWhenStopped) {
            this._resetWhenStopped = false;
            this._activeRecording.reset();
        }

        this._resetAutoCaptureState();
        this._programmaticStartTarget = null;
        this._programmaticStopTarget = null;

        if (this._shouldUpdateAutoCaptureInstrumentsWhenInactive) {
            this._shouldUpdateAutoCaptureInstrumentsWhenInactive = false;
            this._updateAutoCaptureInstruments(WI.targets);
        }

        this._updateCapturingState(TimelineManager.CapturingState.Inactive, {endTime: this._capturingEndTime});
    }

    _processRecord(target, recordPayload, parentRecordPayload)
    {
        console.assert(this.isCapturing());

        var startTime = this._activeRecording.computeElapsedTime(recordPayload.startTime);
        var endTime = this._activeRecording.computeElapsedTime(recordPayload.endTime);
        let stackTrace = this._stackTraceFromPayload(target, recordPayload.stackTrace);

        var significantCallFrame = null;
        if (stackTrace) {
            for (let callFrame of stackTrace.callFrames) {
                if (callFrame.nativeCode)
                    continue;
                significantCallFrame = callFrame;
                break;
            }
        }

        var sourceCodeLocation = significantCallFrame && significantCallFrame.sourceCodeLocation;

        switch (recordPayload.type) {
        case InspectorBackend.Enum.Timeline.EventType.ScheduleStyleRecalculation:
            console.assert(isNaN(endTime));

            // Pass the startTime as the endTime since this record type has no duration.
            return new WI.LayoutTimelineRecord(WI.LayoutTimelineRecord.EventType.InvalidateStyles, startTime, startTime, stackTrace, sourceCodeLocation, {
                domNodeOrInfo: WI.domManager.nodeForIdInTarget(recordPayload.data.nodeId, target),
                target,
            });

        case InspectorBackend.Enum.Timeline.EventType.RecalculateStyles:
            return new WI.LayoutTimelineRecord(WI.LayoutTimelineRecord.EventType.RecalculateStyles, startTime, endTime, stackTrace, sourceCodeLocation, {
                domNodeOrInfo: WI.domManager.nodeForIdInTarget(recordPayload.data.nodeId, target),
                target,
            });

        case InspectorBackend.Enum.Timeline.EventType.InvalidateLayout:
            console.assert(isNaN(endTime));

            // Pass the startTime as the endTime since this record type has no duration.
            return new WI.LayoutTimelineRecord(WI.LayoutTimelineRecord.EventType.InvalidateLayout, startTime, startTime, stackTrace, sourceCodeLocation, {
                domNodeOrInfo: WI.domManager.nodeForIdInTarget(recordPayload.data.nodeId, target),
                target,
            });

        case InspectorBackend.Enum.Timeline.EventType.ScheduleLayout:
            console.assert(isNaN(endTime));

            // Pass the startTime as the endTime since this record type has no duration.
            return new WI.LayoutTimelineRecord(WI.LayoutTimelineRecord.EventType.ScheduleLayout, startTime, startTime, stackTrace, sourceCodeLocation, {
                domNodeOrInfo: WI.domManager.nodeForIdInTarget(recordPayload.data.nodeId, target),
                target,
            });

        case InspectorBackend.Enum.Timeline.EventType.Layout:
            var layoutRecordType = sourceCodeLocation ? WI.LayoutTimelineRecord.EventType.ForcedLayout : WI.LayoutTimelineRecord.EventType.Layout;
            return new WI.LayoutTimelineRecord(layoutRecordType, startTime, endTime, stackTrace, sourceCodeLocation, {
                quad: new WI.Quad(recordPayload.data.root),
                domNodeOrInfo: WI.domManager.nodeForIdInTarget(recordPayload.data.nodeId, target),
                target,
            });

        case InspectorBackend.Enum.Timeline.EventType.Paint:
            return new WI.LayoutTimelineRecord(WI.LayoutTimelineRecord.EventType.Paint, startTime, endTime, stackTrace, sourceCodeLocation, {
                quad: new WI.Quad(recordPayload.data.clip),
                domNodeOrInfo: WI.domManager.nodeForIdInTarget(recordPayload.data.nodeId, target),
                target,
            });

        case InspectorBackend.Enum.Timeline.EventType.Composite:
            return new WI.LayoutTimelineRecord(WI.LayoutTimelineRecord.EventType.Composite, startTime, endTime, stackTrace, sourceCodeLocation, {
                domNodeOrInfo: WI.domManager.nodeForIdInTarget(recordPayload.data.nodeId, target),
                target,
            });

        case InspectorBackend.Enum.Timeline.EventType.FirstContentfulPaint:
            return new WI.LayoutTimelineRecord(WI.LayoutTimelineRecord.EventType.FirstContentfulPaint, startTime, startTime, stackTrace, sourceCodeLocation, {target});

        case InspectorBackend.Enum.Timeline.EventType.LargestContentfulPaint:
            return new WI.LayoutTimelineRecord(WI.LayoutTimelineRecord.EventType.LargestContentfulPaint, startTime, startTime, stackTrace, sourceCodeLocation, {
                area: recordPayload.data.area,
                domNodeOrInfo: WI.domManager.nodeForIdInTarget(recordPayload.data.nodeId, target),
                target,
            });

        case InspectorBackend.Enum.Timeline.EventType.RenderingFrame:
            return new WI.RenderingFrameTimelineRecord(startTime, endTime, recordPayload.data.name, {target});

        case InspectorBackend.Enum.Timeline.EventType.EvaluateScript:
            if (!sourceCodeLocation) {
                var mainFrame = WI.networkManager.mainFrame;
                const recursivelySearchChildFrames = true;
                let scriptResource = mainFrame.url === recordPayload.data.url ? mainFrame.mainResource : mainFrame.resourcesForURL(recordPayload.data.url, recursivelySearchChildFrames).lastValue;
                if (scriptResource) {
                    // The lineNumber is 1-based, but we expect 0-based.
                    let lineNumber = recordPayload.data.lineNumber - 1;
                    let columnNumber = "columnNumber" in recordPayload.data ? recordPayload.data.columnNumber - 1 : 0;
                    sourceCodeLocation = scriptResource.createSourceCodeLocation(lineNumber, columnNumber);
                }
            }

            var record;
            switch (parentRecordPayload && parentRecordPayload.type) {
            case InspectorBackend.Enum.Timeline.EventType.TimerFire:
                record = new WI.ScriptTimelineRecord(target, WI.ScriptTimelineRecord.EventType.TimerFired, startTime, endTime, {
                    stackTrace,
                    sourceCodeLocation,
                    details: parentRecordPayload.data.timerId,
                    profilePayload: recordPayload.data.profile,
                });
                break;
            case InspectorBackend.Enum.Timeline.EventType.ObserverCallback:
                record = new WI.ScriptTimelineRecord(target, WI.ScriptTimelineRecord.EventType.ObserverCallback, startTime, endTime, {
                    stackTrace,
                    sourceCodeLocation,
                    details: parentRecordPayload.data.type,
                    profilePayload: recordPayload.data.profile,
                });
                break;
            case InspectorBackend.Enum.Timeline.EventType.FireAnimationFrame:
                record = new WI.ScriptTimelineRecord(target, WI.ScriptTimelineRecord.EventType.AnimationFrameFired, startTime, endTime, {
                    stackTrace,
                    sourceCodeLocation,
                    details: parentRecordPayload.data.id,
                    profilePayload: recordPayload.data.profile,
                });
                break;
            default:
                record = new WI.ScriptTimelineRecord(target, WI.ScriptTimelineRecord.EventType.ScriptEvaluated, startTime, endTime, {
                    stackTrace,
                    sourceCodeLocation,
                    profilePayload: recordPayload.data.profile,
                });
                break;
            }

            this._webTimelineScriptRecordsExpectingScriptProfilerEventsForTarget.getOrInsert(target, []).push(record);
            return record;

        case InspectorBackend.Enum.Timeline.EventType.TimeStamp: {
            let eventMarker = new WI.TimelineMarker(startTime, WI.TimelineMarker.Type.TimeStamp, recordPayload.data.message);
            this._activeRecording.addEventMarker(eventMarker);
            return null;
        }

        case InspectorBackend.Enum.Timeline.EventType.PerformanceMark: {
            let eventMarker = new WI.TimelineMarker(startTime, WI.TimelineMarker.Type.PerformanceMark, recordPayload.data.message);
            this._activeRecording.addEventMarker(eventMarker);
            return null;
        }

        case InspectorBackend.Enum.Timeline.EventType.Time: {
            if (!this._activeRecording.timelines.has(WI.TimelineRecord.Type.UserTiming))
                return null;

            let label = recordPayload.data.message;
            let openRecords = this._openConsoleTimeRecords.getOrInsert(target, new Map);
            if (openRecords.has(label))
                return null;
            let record = new WI.UserTimingTimelineRecord(WI.UserTimingTimelineRecord.EventType.ConsoleTime, label, startTime, stackTrace, sourceCodeLocation);
            openRecords.set(label, record);
            return record;
        }

        case InspectorBackend.Enum.Timeline.EventType.TimeEnd: {
            let label = recordPayload.data.message;
            let record = this._openConsoleTimeRecords.get(target)?.take(label);
            if (!record)
                return null;
            record.finish(startTime);
            return null;
        }

        case InspectorBackend.Enum.Timeline.EventType.PerformanceMeasure: {
            let label = recordPayload.data.message;
            let measureStartTime = this._activeRecording.computeElapsedTime(recordPayload.data.startTime);
            let measureEndTime = this._activeRecording.computeElapsedTime(recordPayload.data.endTime);
            return new WI.UserTimingTimelineRecord(WI.UserTimingTimelineRecord.EventType.PerformanceMeasure, label, measureStartTime, stackTrace, sourceCodeLocation, {
                endTime: measureEndTime,
                target,
                detail: recordPayload.data.detail || null,
            });
        }

        case InspectorBackend.Enum.Timeline.EventType.ConsoleProfile:
            return new WI.ScriptTimelineRecord(target, WI.ScriptTimelineRecord.EventType.ConsoleProfileRecorded, startTime, endTime, {
                stackTrace,
                sourceCodeLocation,
                details: recordPayload.data.title,
            });

        case InspectorBackend.Enum.Timeline.EventType.TimerFire:
        case InspectorBackend.Enum.Timeline.EventType.EventDispatch:
        case InspectorBackend.Enum.Timeline.EventType.FireAnimationFrame:
        case InspectorBackend.Enum.Timeline.EventType.ObserverCallback:
            // These are handled when we see the child FunctionCall or EvaluateScript.
            break;

        case InspectorBackend.Enum.Timeline.EventType.FunctionCall:
            // FunctionCall always happens as a child of another record, and since the FunctionCall record
            // has useful info we just make the timeline record here (combining the data from both records).
            if (!parentRecordPayload) {
                console.assert(false, recordPayload);
                break;
            }

            if (!sourceCodeLocation) {
                var mainFrame = WI.networkManager.mainFrame;
                const recursivelySearchChildFrames = true;
                let scriptResource = mainFrame.url === recordPayload.data.scriptName ? mainFrame.mainResource : mainFrame.resourcesForURL(recordPayload.data.scriptName, recursivelySearchChildFrames).lastValue;
                if (scriptResource) {
                    // The lineNumber is 1-based, but we expect 0-based.
                    let lineNumber = recordPayload.data.scriptLine - 1;
                    let columnNumber = "scriptColumn" in recordPayload.data ? recordPayload.data.scriptColumn - 1 : 0;
                    sourceCodeLocation = scriptResource.createSourceCodeLocation(lineNumber, columnNumber);
                }
            }

            var record;
            switch (parentRecordPayload.type) {
            case InspectorBackend.Enum.Timeline.EventType.TimerFire:
                record = new WI.ScriptTimelineRecord(target, WI.ScriptTimelineRecord.EventType.TimerFired, startTime, endTime, {
                    stackTrace,
                    sourceCodeLocation,
                    details: parentRecordPayload.data.timerId,
                    profilePayload: recordPayload.data.profile,
                });
                break;
            case InspectorBackend.Enum.Timeline.EventType.EventDispatch:
                record = new WI.ScriptTimelineRecord(target, WI.ScriptTimelineRecord.EventType.EventDispatched, startTime, endTime, {
                    stackTrace,
                    sourceCodeLocation,
                    details: parentRecordPayload.data.type,
                    profilePayload: recordPayload.data.profile,
                    extraDetails: parentRecordPayload.data,
                });
                break;
            case InspectorBackend.Enum.Timeline.EventType.ObserverCallback:
                record = new WI.ScriptTimelineRecord(target, WI.ScriptTimelineRecord.EventType.ObserverCallback, startTime, endTime, {
                    stackTrace,
                    sourceCodeLocation,
                    details: parentRecordPayload.data.type,
                    profilePayload: recordPayload.data.profile,
                });
                break;
            case InspectorBackend.Enum.Timeline.EventType.FireAnimationFrame:
                record = new WI.ScriptTimelineRecord(target, WI.ScriptTimelineRecord.EventType.AnimationFrameFired, startTime, endTime, {
                    stackTrace,
                    sourceCodeLocation,
                    details: parentRecordPayload.data.id,
                    profilePayload: recordPayload.data.profile,
                });
                break;
            case InspectorBackend.Enum.Timeline.EventType.FunctionCall:
                record = new WI.ScriptTimelineRecord(target, WI.ScriptTimelineRecord.EventType.ScriptEvaluated, startTime, endTime, {
                    stackTrace,
                    sourceCodeLocation,
                    details: parentRecordPayload.data.id,
                    profilePayload: recordPayload.data.profile,
                });
                break;
            case InspectorBackend.Enum.Timeline.EventType.RenderingFrame:
                record = new WI.ScriptTimelineRecord(target, WI.ScriptTimelineRecord.EventType.ScriptEvaluated, startTime, endTime, {
                    stackTrace,
                    sourceCodeLocation,
                    details: parentRecordPayload.data.id,
                    profilePayload: recordPayload.data.profile,
                });
                break;

            default:
                console.assert(false, parentRecordPayload);
                break;
            }

            if (record) {
                this._webTimelineScriptRecordsExpectingScriptProfilerEventsForTarget.getOrInsert(target, []).push(record);
                return record;
            }
            break;

        case InspectorBackend.Enum.Timeline.EventType.ProbeSample: {
            let probe = WI.debuggerManager.probeForIdentifier(recordPayload.data.probeId);
            if (probe.breakpoint instanceof WI.JavaScriptBreakpoint)
                sourceCodeLocation = probe.breakpoint.sourceCodeLocation;

            // Pass the startTime as the endTime since this record type has no duration.
            return new WI.ScriptTimelineRecord(target, WI.ScriptTimelineRecord.EventType.ProbeSampleRecorded, startTime, startTime, {
                stackTrace,
                sourceCodeLocation,
                details: recordPayload.data.probeId,
            });
        }

        case InspectorBackend.Enum.Timeline.EventType.TimerInstall:
            console.assert(isNaN(endTime));

            // Pass the startTime as the endTime since this record type has no duration.
            var timerDetails = {timerId: recordPayload.data.timerId, timeout: recordPayload.data.timeout, repeating: !recordPayload.data.singleShot};
            return new WI.ScriptTimelineRecord(target, WI.ScriptTimelineRecord.EventType.TimerInstalled, startTime, startTime, {
                stackTrace,
                sourceCodeLocation,
                details: timerDetails,
            });

        case InspectorBackend.Enum.Timeline.EventType.TimerRemove:
            console.assert(isNaN(endTime));

            // Pass the startTime as the endTime since this record type has no duration.
            return new WI.ScriptTimelineRecord(target, WI.ScriptTimelineRecord.EventType.TimerRemoved, startTime, startTime, {
                stackTrace,
                sourceCodeLocation,
                details: recordPayload.data.timerId,
            });

        case InspectorBackend.Enum.Timeline.EventType.RequestAnimationFrame:
            console.assert(isNaN(endTime));

            // Pass the startTime as the endTime since this record type has no duration.
            return new WI.ScriptTimelineRecord(target, WI.ScriptTimelineRecord.EventType.AnimationFrameRequested, startTime, startTime, {
                stackTrace,
                sourceCodeLocation,
                details: recordPayload.data.id,
            });

        case InspectorBackend.Enum.Timeline.EventType.CancelAnimationFrame:
            console.assert(isNaN(endTime));

            // Pass the startTime as the endTime since this record type has no duration.
            return new WI.ScriptTimelineRecord(target, WI.ScriptTimelineRecord.EventType.AnimationFrameCanceled, startTime, startTime, {
                stackTrace,
                sourceCodeLocation,
                details: recordPayload.data.id,
            });

        case InspectorBackend.Enum.Timeline.EventType.Screenshot:
            console.assert(isNaN(endTime));

            return new WI.ScreenshotsTimelineRecord(startTime, recordPayload.data.imageData);

        default:
            console.assert(false, recordPayload);
            break;
        }

        return null;
    }

    _loadNewRecording()
    {
        if (this._activeRecording && this._activeRecording.isEmpty())
            return;

        let instruments = this.enabledTimelineTypes.map((type) => WI.Instrument.createForTimelineType(type));
        let identifier = this._nextRecordingIdentifier++;
        let newRecording = new WI.TimelineRecording(identifier, WI.UIString("Timeline Recording %d").format(identifier), instruments);

        this._recordings.push(newRecording);
        this.dispatchEventToListeners(WI.TimelineManager.Event.RecordingCreated, {recording: newRecording});

        if (this._capturingState === TimelineManager.CapturingState.Starting || this._capturingState === TimelineManager.CapturingState.Active)
            this.stopCapturing();

        var oldRecording = this._activeRecording;
        if (oldRecording)
            oldRecording.unloaded();

        this._openConsoleTimeRecords = new WeakMap;

        this._activeRecording = newRecording;

        this.dispatchEventToListeners(WI.TimelineManager.Event.RecordingLoaded, {oldRecording});
    }

    _recordingReset(event)
    {
        if (event.target === this._activeRecording) {
            this._openConsoleTimeRecords = new WeakMap;
            this._recordsAwaitingRenderingFrameForProcess.clear();
            this._lastRenderingFrameForProcess.clear();
        }
    }

    _stackTraceFromPayload(target, payload)
    {
        // COMPATIBILITY (macOS 13.0, iOS 16.0): `stackTrace` was an array of `Console.CallFrame`.
        if (Array.isArray(payload))
            payload = {callFrames: payload};

        return WI.StackTrace.fromPayload(target, payload, {deliveredOnTarget: true});
    }

    _addRecord(record)
    {
        this._activeRecording.addRecord(record);

        // Only worry about dead time after the load event.
        if (WI.networkManager.mainFrame && isNaN(WI.networkManager.mainFrame.loadEventTimestamp))
            this._resetAutoRecordingDeadTimeTimeout();
    }

    _bufferRecordForRenderingFrame(target, record)
    {
        let processKey = WI.TargetManager.processKeyForTarget(target);
        if (processKey === null || processKey === undefined)
            return;

        // A record that was still open when the rendering frame of its process ended (e.g. a script that spun a nested
        // run loop) arrives after that frame.
        let lastRenderingFrame = this._lastRenderingFrameForProcess.get(processKey);
        if (lastRenderingFrame && record.startTime >= lastRenderingFrame.startTime && record.startTime <= lastRenderingFrame.endTime) {
            lastRenderingFrame.addLateChild(record, this._frameURLForTarget(target));

            // The frame was not shown if no work had happened in it yet.
            if (lastRenderingFrame.frameIndex === -1)
                this._addRecord(lastRenderingFrame);
            return;
        }

        let records = this._recordsAwaitingRenderingFrameForProcess.get(processKey);
        if (!records) {
            records = [];
            this._recordsAwaitingRenderingFrameForProcess.set(processKey, records);
        }
        records.push(record);
    }

    _addBufferedRecordsToRenderingFrame(target, renderingFrameRecord)
    {
        // Records of frame targets in the same process (one run loop) become children of the rendering frame that contains
        // their start time. A rendering frame is only sent once it ends, and the messages of committed targets in one process
        // arrive in order, so the records that ended within it have already arrived (one that was still open arrives later,
        // see `_bufferRecordForRenderingFrame`). The frames of one process don't overlap, so buffered records that start
        // before this frame won't be in a later one either. (A provisional target's messages are held until it commits, so its
        // records may arrive too late and stay outside of any rendering frame.)
        let processKey = WI.TargetManager.processKeyForTarget(target);
        if (processKey !== null && processKey !== undefined)
            this._lastRenderingFrameForProcess.set(processKey, renderingFrameRecord);

        let records = this._recordsAwaitingRenderingFrameForProcess.get(processKey);
        if (!records)
            return;

        let remainingRecords = [];
        let addedChildren = false;
        for (let record of records) {
            if (record.startTime < renderingFrameRecord.startTime)
                continue;

            if (record.startTime > renderingFrameRecord.endTime) {
                remainingRecords.push(record);
                continue;
            }

            console.assert(!record.parent, record);
            record.parent = renderingFrameRecord;
            renderingFrameRecord.children.push(record);
            addedChildren = true;

            if (record.target)
                renderingFrameRecord.addFrameURLForTarget(record.target, this._frameURLForTarget(record.target));
        }

        if (addedChildren)
            renderingFrameRecord.children.sort((a, b) => a.startTime - b.startTime);

        if (remainingRecords.length)
            this._recordsAwaitingRenderingFrameForProcess.set(processKey, remainingRecords);
        else
            this._recordsAwaitingRenderingFrameForProcess.delete(processKey);
    }

    _frameURLForTarget(target)
    {
        if (!(target instanceof WI.FrameTarget))
            return null;

        this._updateLastKnownFrameURL(target);
        return this._lastKnownFrameURLForTarget.get(target) || null;
    }

    _updateLastKnownFrameURL(target)
    {
        console.assert(target instanceof WI.FrameTarget, target);

        let url = target.executionContext?.frame?.url;
        if (url)
            this._lastKnownFrameURLForTarget.set(target, url);
    }

    _handleTargetNameChanged(event)
    {
        if (event.target instanceof WI.FrameTarget)
            this._updateLastKnownFrameURL(event.target);
    }

    _addProcessRecord(target, record)
    {
        // The removal of a leader can come just before this sample, in the same batch of messages. Elect the next
        // leader first, so that its process is not left out of a record.
        WI.targetManager.electProcessLeadersIfNeeded();

        // A previous leader can still deliver a sample. A process whose frames are all orphaned has no leader.
        let leader = WI.targetManager.processLeaderForTarget(target);
        if (leader && leader !== target)
            return;

        let timeline = this._activeRecording.timelineForRecordType(record.type);
        for (let aggregateRecord of timeline.addProcessRecord(target, record, WI.targetManager.processLeaders))
            this._addRecord(aggregateRecord);
    }

    _attemptAutoCapturingForFrame(frame)
    {
        if (!this._autoCaptureOnPageLoad)
            return false;

        if (!frame.isMainFrame())
            return false;

        if (!InspectorBackend.hasDomain("Timeline"))
            return false;

        if (!this._shouldSetAutoCapturingMainResource)
            return false;

        console.assert(this.isCapturing(), "We saw autoCaptureStarted so we should already be capturing");

        let mainResource = frame.provisionalMainResource || frame.mainResource;
        if (mainResource === this._mainResourceForAutoCapturing)
            return false;

        let oldMainResource = frame.mainResource || null;
        this._isCapturingPageReload = oldMainResource !== null && oldMainResource.url === mainResource.url;

        this._mainResourceForAutoCapturing = mainResource;

        this._addRecord(new WI.ResourceTimelineRecord(mainResource));

        this._resetAutoRecordingMaxTimeTimeout();

        this._shouldSetAutoCapturingMainResource = false;

        return true;
    }

    _legacyAttemptStartAutoCapturingForFrame(frame)
    {
        if (this.isCapturing() && !this._mainResourceForAutoCapturing)
            return false;

        let mainResource = frame.provisionalMainResource || frame.mainResource;
        if (mainResource === this._mainResourceForAutoCapturing)
            return false;

        let oldMainResource = frame.mainResource || null;
        this._isCapturingPageReload = oldMainResource !== null && oldMainResource.url === mainResource.url;

        if (this._capturingState === TimelineManager.CapturingState.Starting || this._capturingState === TimelineManager.CapturingState.Active)
            this.stopCapturing();

        this._mainResourceForAutoCapturing = mainResource;

        this._loadNewRecording();

        // The frontend starts this capture, even if the previous one was started by the backend.
        this._programmaticStartTarget = null;
        this.startCapturing();

        this._addRecord(new WI.ResourceTimelineRecord(mainResource));

        this._resetAutoRecordingMaxTimeTimeout();

        return true;
    }

    _stopAutoRecordingSoon()
    {
        if (!WI.settings.timelinesAutoStop.value)
            return;

        // Only auto stop when auto capturing.
        if (!this.isCapturing() || !this._mainResourceForAutoCapturing)
            return;

        if (this._stopCapturingTimeout)
            clearTimeout(this._stopCapturingTimeout);
        this._stopCapturingTimeout = setTimeout(this._boundStopCapturing, WI.TimelineManager.MaximumAutoRecordDurationAfterLoadEvent);
    }

    _resetAutoRecordingMaxTimeTimeout()
    {
        if (!WI.settings.timelinesAutoStop.value)
            return;

        if (this._stopCapturingTimeout)
            clearTimeout(this._stopCapturingTimeout);
        this._stopCapturingTimeout = setTimeout(this._boundStopCapturing, WI.TimelineManager.MaximumAutoRecordDuration);
    }

    _resetAutoRecordingDeadTimeTimeout()
    {
        if (!WI.settings.timelinesAutoStop.value)
            return;

        // Only monitor dead time when auto capturing.
        if (!this.isCapturing() || !this._mainResourceForAutoCapturing)
            return;

        // Avoid unnecessary churning of timeout identifier by not tickling until 10ms have passed.
        let now = Date.now();
        if (now <= this._lastDeadTimeTickle)
            return;
        this._lastDeadTimeTickle = now + 10;

        if (this._deadTimeTimeout)
            clearTimeout(this._deadTimeTimeout);
        this._deadTimeTimeout = setTimeout(this._boundStopCapturing, WI.TimelineManager.DeadTimeRequiredToStopAutoRecordingEarly);
    }

    _provisionalLoadStarted(event)
    {
        if (!this._enabled)
            return;

        this._attemptAutoCapturingForFrame(event.target);
    }

    _mainResourceDidChange(event)
    {
        if (!this._enabled)
            return;

        // Ignore resource events when there isn't a main frame yet. Those events are triggered by
        // loading the cached resources when the inspector opens, and they do not have timing information.
        if (!WI.networkManager.mainFrame)
            return;

        let frame = event.target;

        // When performing a page transition start a recording once the main resource changes.
        // We start a legacy capture because the backend wasn't available to automatically
        // initiate the capture, so the frontend must start the capture.
        if (this._transitioningPageTarget) {
            this._transitioningPageTarget = false;
            if (this._autoCaptureOnPageLoad)
                this._legacyAttemptStartAutoCapturingForFrame(frame);
            return;
        }

        if (this._attemptAutoCapturingForFrame(frame))
            return;

        if (!this.isCapturing())
            return;

        let mainResource = frame.mainResource;
        if (mainResource === this._mainResourceForAutoCapturing)
            return;

        this._addRecord(new WI.ResourceTimelineRecord(mainResource));
    }

    _handleMessageAdded(event)
    {
        if (!this._enabled)
            return;

        if (this._activeRecording.readonly)
            return;

        let {message} = event.data;

        if (WI.ScreenshotsInstrument.supported() && message.source === WI.ConsoleMessage.MessageSource.ConsoleAPI && message.type === WI.ConsoleMessage.MessageType.Image && message.level === WI.ConsoleMessage.MessageLevel.Log && message.messageText)
            this._addRecord(new WI.ScreenshotsTimelineRecord(message.timestamp, message.messageText));
    }

    _resourceWasAdded(event)
    {
        if (!this._enabled)
            return;

        // Ignore resource events when there isn't a main frame yet. Those events are triggered by
        // loading the cached resources when the inspector opens, and they do not have timing information.
        if (!WI.networkManager.mainFrame)
            return;

        this._addRecord(new WI.ResourceTimelineRecord(event.data.resource));
    }

    _garbageCollected(event)
    {
        if (!this._enabled)
            return;

        let {target, collection} = event.data;
        if (this._hasAbandonedTrackingDomainForTarget(target))
            return;

        this._addRecord(new WI.ScriptTimelineRecord(target, WI.ScriptTimelineRecord.EventType.GarbageCollected, collection.startTime, collection.endTime, {
            details: collection,
        }));
    }

    _memoryPressure(event)
    {
        if (!this._enabled)
            return;

        let {target, memoryPressureEvent} = event.data;
        if (this._hasAbandonedTrackingDomainForTarget(target))
            return;

        this._activeRecording.addMemoryPressureEvent(memoryPressureEvent);
    }

    _handleTimelinesAutoStopSettingChanged(event)
    {
        if (WI.settings.timelinesAutoStop.value) {
            if (this._mainResourceForAutoCapturing && !isNaN(this._mainResourceForAutoCapturing.parentFrame.loadEventTimestamp))
                this._stopAutoRecordingSoon();
            else
                this._resetAutoRecordingMaxTimeTimeout();
            this._resetAutoRecordingDeadTimeTimeout();
        } else
            this.relaxAutoStop();
    }

    _scriptProfilerTypeToScriptTimelineRecordType(type)
    {
        switch (type) {
        case InspectorBackend.Enum.ScriptProfiler.EventType.API:
            return WI.ScriptTimelineRecord.EventType.APIScriptEvaluated;
        case InspectorBackend.Enum.ScriptProfiler.EventType.Microtask:
            return WI.ScriptTimelineRecord.EventType.MicrotaskDispatched;
        case InspectorBackend.Enum.ScriptProfiler.EventType.Other:
            return WI.ScriptTimelineRecord.EventType.ScriptEvaluated;
        }
    }

    _mergeScriptProfileRecords(scriptProfilerRecords, webTimelineScriptRecordsExpectingScriptProfilerEvents)
    {
        let nextRecord = function(list) { return list.shift() || null; };
        let nextWebTimelineRecord = nextRecord.bind(null, webTimelineScriptRecordsExpectingScriptProfilerEvents);
        let nextScriptProfilerRecord = nextRecord.bind(null, scriptProfilerRecords);
        let recordEnclosesRecord = function(record1, record2) {
            return record1.startTime <= record2.startTime && record1.endTime >= record2.endTime;
        };

        let webRecord = nextWebTimelineRecord();
        let profilerRecord = nextScriptProfilerRecord();

        while (webRecord && profilerRecord) {
            // Skip web records with parent web records. For example an EvaluateScript with an EvaluateScript parent.
            if (webRecord.parent instanceof WI.ScriptTimelineRecord) {
                console.assert(recordEnclosesRecord(webRecord.parent, webRecord), "Timeline Record incorrectly wrapping another Timeline Record");
                webRecord = nextWebTimelineRecord();
                continue;
            }

            // Normal case of a Web record wrapping a Script record.
            if (recordEnclosesRecord(webRecord, profilerRecord)) {
                webRecord.profilePayload = profilerRecord.profilePayload;
                profilerRecord = nextScriptProfilerRecord();

                // If there are more script profile records in the same time interval, add them
                // as individual script evaluated records with profiles. This can happen with
                // web microtask checkpoints that are technically inside of other web records.
                // FIXME: <https://webkit.org/b/152903> Web Inspector: Timeline Cleanup: Better Timeline Record for Microtask Checkpoints
                while (profilerRecord && recordEnclosesRecord(webRecord, profilerRecord)) {
                    this._addRecord(profilerRecord);
                    profilerRecord = nextScriptProfilerRecord();
                }

                webRecord = nextWebTimelineRecord();
                continue;
            }

            // Profiler Record is entirely after the Web Record. This would mean an empty web record.
            if (profilerRecord.startTime > webRecord.endTime) {
                console.assert(false, profilerRecord, webRecord);
                webRecord = nextWebTimelineRecord();
                continue;
            }

            // Non-wrapped profiler record.
            console.assert(false, profilerRecord, webRecord);
            this._addRecord(profilerRecord);
            profilerRecord = nextScriptProfilerRecord();
        }

        // Skipping the remaining ScriptProfiler events to match the current UI for handling Timeline records.
        // However, the remaining ScriptProfiler records are valid and could be shown.
        // FIXME: <https://webkit.org/b/152904> Web Inspector: Timeline UI should keep up with processing all incoming records
    }

    _updateAutoCaptureInstruments(targets)
    {
        console.assert(this._enabled);

        // While a change is waiting for capturing to finish, targets created meanwhile get the same instruments as the others.
        if (!this._shouldUpdateAutoCaptureInstrumentsWhenInactive)
            this._autoCaptureTimelineTypes = this.enabledTimelineTypes;
        let enabledTimelineTypes = this._autoCaptureTimelineTypes;

        for (let target of targets) {
            // COMPATIBILITY (macOS 15.4, iOS 18.4): `Timeline.setInstruments` did not exist yet for Worker targets.
            if (!target.hasCommand("Timeline.setInstruments"))
                continue;

            let instrumentSet = new Set;
            for (let timelineType of enabledTimelineTypes) {
                switch (timelineType) {
                case WI.TimelineRecord.Type.Script:
                    instrumentSet.add(InspectorBackend.Enum.Timeline.Instrument.ScriptProfiler);
                    break;
                case WI.TimelineRecord.Type.HeapAllocations:
                    instrumentSet.add(InspectorBackend.Enum.Timeline.Instrument.Heap);
                    break;
                case WI.TimelineRecord.Type.Network:
                case WI.TimelineRecord.Type.RenderingFrame:
                case WI.TimelineRecord.Type.Layout:
                case WI.TimelineRecord.Type.UserTiming:
                    instrumentSet.add(InspectorBackend.Enum.Timeline.Instrument.Timeline);
                    break;
                case WI.TimelineRecord.Type.CPU:
                    instrumentSet.add(InspectorBackend.Enum.Timeline.Instrument.CPU);
                    break;
                case WI.TimelineRecord.Type.Screenshots:
                    instrumentSet.add(InspectorBackend.Enum.Timeline.Instrument.Screenshot);
                    break;
                case WI.TimelineRecord.Type.Memory:
                    instrumentSet.add(InspectorBackend.Enum.Timeline.Instrument.Memory);
                    break;
                case WI.TimelineRecord.Type.Media:
                    // COMPATIBILITY (iOS 13): Animation domain did not exist yet.
                    if (InspectorBackend.hasDomain("Animation"))
                        instrumentSet.add(InspectorBackend.Enum.Timeline.Instrument.Animation);
                    break;
                }
            }

            target.TimelineAgent.setInstruments(Array.from(instrumentSet));
        }
    }

    _handleTargetRemoved(event)
    {
        let {target} = event.data;

        // A destroyed target may never report that it stopped, so stop waiting for it.
        let wasWaitedFor = this._trackingDomainsForTarget.delete(target);
        if (this._previousCaptureTrackingDomainsForTarget.delete(target))
            wasWaitedFor = true;
        this._scriptProfilerRecordsForTarget.delete(target);
        this._webTimelineScriptRecordsExpectingScriptProfilerEventsForTarget.delete(target);
        this._trackingStartTimesForTarget.delete(target);

        // A target that was not waited for must not stop a capture that is still waiting for its starts.
        if (wasWaitedFor)
            this._stopWaitingIfPossible();
    }

    _handleProcessLeaderChanged(event)
    {
        if (this._capturingState !== TimelineManager.CapturingState.Starting && this._capturingState !== TimelineManager.CapturingState.Active)
            return;

        // FIXME: <https://webkit.org/b/331589> Without Site Isolation, the clock of a page target that replaces the main
        // target restarts, so its records would land too early. Only Site Isolation shares the clock between processes.
        if (!WI.networkManager.enabledPageForSiteIsolation)
            return;

        let {leader} = event.data;
        if (!leader)
            return;

        // A page target that replaces the main target leads its process once it commits, which is after the previous
        // main target was removed. Instruments that track process leaders start it then, not when it is created, so
        // that the two never report at the same time.
        this._activeRecording.startInstrumentationForProcessLeader(leader);
    }

    _handleDOMNodeDidFireEvent(event)
    {
        if (!this._enabled)
            return;

        let domNode = event.target;
        if (!domNode.isMediaElement())
            return;

        let {domEvent} = event.data;

        let mediaTimeline = this._activeRecording.timelineForRecordType(WI.TimelineRecord.Type.Media);
        console.assert(mediaTimeline);

        let record = mediaTimeline.recordForMediaElementEvents(domNode);
        if (!record) {
            record = new WI.MediaTimelineRecord(WI.MediaTimelineRecord.EventType.MediaElement, domNode);
            this._addRecord(record);
        }

        record.addDOMEvent(domEvent.timestamp, domEvent);
    }

    _handleDOMNodePowerEfficientPlaybackStateChanged(event)
    {
        if (!this._enabled)
            return;

        let domNode = event.target;
        console.assert(domNode.isMediaElement());

        let {timestamp, isPowerEfficient} = event.data;

        let mediaTimeline = this._activeRecording.timelineForRecordType(WI.TimelineRecord.Type.Media);
        console.assert(mediaTimeline);

        let record = mediaTimeline.recordForMediaElementEvents(domNode);
        if (!record) {
            record = new WI.MediaTimelineRecord(WI.MediaTimelineRecord.EventType.MediaElement, domNode);
            this._addRecord(record);
        }

        record.powerEfficientPlaybackStateChanged(timestamp, isPowerEfficient);
    }
};

WI.TimelineManager.CapturingState = {
    Inactive: "inactive",
    Starting: "starting",
    Active: "active",
    Stopping: "stopping",
};

WI.TimelineManager.Event = {
    CapturingStateChanged: "timeline-manager-capturing-started",
    RecordingCreated: "timeline-manager-recording-created",
    RecordingLoaded: "timeline-manager-recording-loaded",
    RecordingImported: "timeline-manager-recording-imported",
};

WI.TimelineManager.MaximumAutoRecordDuration = 90_000; // 90 seconds
WI.TimelineManager.MaximumAutoRecordDurationAfterLoadEvent = 10_000; // 10 seconds
WI.TimelineManager.DeadTimeRequiredToStopAutoRecordingEarly = 2_000; // 2 seconds
