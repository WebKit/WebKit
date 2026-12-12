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

// The details view of a timeline with samples per process, such as CPU or Memory. With more than one process, a picker
// in the path components shows the details of one process.
WI.ProcessSampleTimelineView = class ProcessSampleTimelineView extends WI.TimelineView
{
    constructor(timeline, extraArguments)
    {
        super(timeline, extraArguments);

        console.assert(timeline instanceof WI.ProcessSampleTimeline, timeline);

        this._selectedProcessKey = null;
        this._processPathComponents = new Map;

        timeline.addEventListener(WI.Timeline.Event.RecordAdded, this._handleTimelineRecordAdded, this);
    }

    // Public

    get selectionPathComponents()
    {
        let pathComponent = this._processPathComponents.get(this._selectedProcessKey);
        return pathComponent ? [pathComponent] : super.selectionPathComponents;
    }

    closed()
    {
        this.representedObject.removeEventListener(WI.Timeline.Event.RecordAdded, this._handleTimelineRecordAdded, this);

        super.closed();
    }

    reset()
    {
        super.reset();

        this._selectedProcessKey = null;
        if (this._processPathComponents.size) {
            this._processPathComponents.clear();
            this.dispatchEventToListeners(WI.ContentView.Event.SelectionPathComponentsDidChange);
        }
    }

    // Protected

    // The path components hold the process picker, not the record selected in the overview graph.
    get showsSelectedRecordInPathComponents() { return false; }

    get selectedProcessKey() { return this._selectedProcessKey; }

    get canPickProcess()
    {
        // Implemented by sub-classes if needed.
        return true;
    }

    updateProcessPathComponents()
    {
        if (this.representedObject.processRecords.size <= 1 || !this.canPickProcess)
            return;

        let createPathComponent = (displayName, processKey) => {
            const textOnly = false;
            const showSelectorArrows = true;
            let pathComponent = new WI.HierarchicalPathComponent(displayName, "page-icon", processKey, textOnly, showSelectorArrows);
            pathComponent.addEventListener(WI.HierarchicalPathComponent.Event.SiblingWasSelected, this._handleProcessPathComponentSelected, this);
            // Another view can have a picker with the same processes.
            pathComponent.comparisonData = this.representedObject;
            this._processPathComponents.set(processKey, pathComponent);
        };

        let changed = false;
        if (!this._processPathComponents.size) {
            createPathComponent(WI.UIString("All Processes"), null);
            changed = true;
        }

        let processKeys = this.representedObject.processKeys;
        for (let processKey of processKeys) {
            let displayName = this.representedObject.displayNameForProcess(processKey);
            let pathComponent = this._processPathComponents.get(processKey);
            if (!pathComponent) {
                createPathComponent(displayName, processKey);
                changed = true;
            } else if (pathComponent.displayName !== displayName) {
                pathComponent.displayName = displayName;
                pathComponent.tooltip = displayName;
                changed = true;
            }
        }

        // The page's process can move to the front after the picker lists it.
        let pathComponents = [null, ...processKeys].map((processKey) => this._processPathComponents.get(processKey));
        if (!changed && pathComponents.every((pathComponent, i) => pathComponent.nextSibling === (pathComponents[i + 1] || null)))
            return;

        for (let [a, b] of pathComponents.adjacencies()) {
            a.nextSibling = b;
            b.previousSibling = a;
        }
        pathComponents.lastValue.nextSibling = null;
        this.dispatchEventToListeners(WI.ContentView.Event.SelectionPathComponentsDidChange);
    }

    selectedProcessDidChange()
    {
        // Implemented by sub-classes if needed.
    }

    recordsForSelectedProcessInTimeRange(startTime, endTime, options)
    {
        if (!this._selectedProcessKey)
            return this.representedObject.recordsInTimeRange(startTime, endTime, options);

        // Unlike the combined records, the samples of a process can start and stop inside the range.
        let records = this.representedObject.recordsForProcessInTimeRange(this._selectedProcessKey, startTime, endTime, options);
        if (!records.some((record) => record.endTime >= startTime && record.startTime <= endTime))
            return [];
        return records;
    }

    // Private

    _handleTimelineRecordAdded(event)
    {
        // The view lays out only for records in its range, but a new process can start outside it.
        this.updateProcessPathComponents();
    }

    _handleProcessPathComponentSelected(event)
    {
        let processKey = event.data.pathComponent.representedObject;
        if (processKey === this._selectedProcessKey)
            return;

        this._selectedProcessKey = processKey;
        this.dispatchEventToListeners(WI.ContentView.Event.SelectionPathComponentsDidChange);

        this.selectedProcessDidChange();
        this.needsLayout();
    }
};
