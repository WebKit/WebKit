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
 *    distribution and/or other materials provided with the distribution.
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

WI.RecordBarTimelineOverviewGraph = class RecordBarTimelineOverviewGraph extends WI.TimelineOverviewGraph
{
    constructor(timelineOverview)
    {
        super(timelineOverview);

        this._usesSelectedRecordBar = true;
        this._recordBarGeometries = [];
        this._lastSelectedRecordInLayout = null;

        this.element.addEventListener("click", this._handleRecordBarClick.bindWeak(this));
    }

    // Public

    reset()
    {
        super.reset();

        this.selectedRecordBar = null;
        this._recordBarGeometries = [];
        this._lastSelectedRecordInLayout = null;
    }

    // Protected

    clearCanvas()
    {
        super.clearCanvas();

        this.selectedRecordBar = null;
        this._recordBarGeometries = [];
        this._lastSelectedRecordInLayout = this.selectedRecord;
    }

    beginRecordBarLayout()
    {
        this._recordBarGeometries = [];
    }

    addRecordBars(records, y, height, cornerRadius, roundAllCorners)
    {
        this.layoutRecordBars((records, renderMode) => {
            let geometry = this._createRecordBarGeometry(records, renderMode, y, height, cornerRadius, roundAllCorners);
            if (geometry)
                this._recordBarGeometries.push(geometry);
        }, records);
    }

    drawCanvas(context)
    {
        this.updateSelectedRecordBar(this._usesSelectedRecordBar ? [this._recordBarGeometries] : []);
        this._lastSelectedRecordInLayout = this.selectedRecord;

        let focusedSelection = this.selected && !!this.element.closest(":focus");
        let selectedStyles = {
            fill: this.cssVariableValue("--selected-text-background-color"),
            stroke: this.cssVariableValue("--glyph-color-active"),
        };
        let focusedSelectedStyles = {
            fill: this.cssVariableValue("--timeline-record-bar-segment-focused-selected-background-color"),
            stroke: this.cssVariableValue("--timeline-record-bar-segment-focused-selected-border-color"),
        };
        let focusedSelectedInactiveStyles = {
            fill: this.cssVariableValue("--timeline-record-bar-segment-focused-selected-inactive-background-color"),
            stroke: focusedSelectedStyles.stroke,
        };

        for (let recordBar of this._recordBarGeometries) {
            let record = recordBar.records[0];
            for (let segment of recordBar.segments) {
                let styles;
                if (recordBar.selected)
                    styles = focusedSelection ? (segment.inactive ? focusedSelectedInactiveStyles : focusedSelectedStyles) : selectedStyles;
                else
                    styles = this.canvasColorStyles(this._cssPrefixForRecordBar(record, segment.inactive));

                let {fill, stroke} = styles;
                this._drawRecordBarSegment(context, segment, recordBar.y, recordBar.height, recordBar.cornerRadius, fill, stroke);

                if (!segment.inactive && (record.type === WI.TimelineRecord.Type.Network || (segment.roundEnd && (record.type === WI.TimelineRecord.Type.Media || record.type === WI.TimelineRecord.Type.UserTiming))))
                    context.clearRect(segment.x + segment.width, recordBar.y, 1, recordBar.height);
            }
        }
    }

    updateSelectedRecord()
    {
        super.updateSelectedRecord();

        if (!this._usesSelectedRecordBar) {
            this.selectedRecordBar = null;
            return;
        }

        if (this._lastSelectedRecordInLayout === this.selectedRecord)
            return;

        this.updateSelectedRecordBar([this._recordBarGeometries]);
        this.needsLayout();
    }

    // Private

    _createRecordBarGeometry(records, renderMode, y, height, cornerRadius, roundAllCorners)
    {
        if (isNaN(this.secondsPerPixel) || !records.length)
            return null;

        let firstRecord = records[0];
        let barStartTime = firstRecord.startTime;
        if (isNaN(barStartTime))
            return null;

        let barEndTime = records.reduce((previousValue, currentValue) => Math.max(previousValue, currentValue.endTime), 0);
        if (barStartTime > this.currentTime || barEndTime < this.startTime || barStartTime > this.endTime)
            return null;

        let barUnfinished = isNaN(barEndTime) || barEndTime >= this.currentTime;
        if (barUnfinished)
            barEndTime = this.currentTime;

        let duration = barEndTime - barStartTime;
        let x = (barStartTime - this.startTime) / this.secondsPerPixel;
        let width = duration / this.secondsPerPixel;
        let segments = [];

        let addSegment = (startTime, endTime, inactive, roundStart, roundEnd) => {
            segments.push({
                x: (startTime - this.startTime) / this.secondsPerPixel,
                width: Math.max((endTime - startTime) / this.secondsPerPixel, WI.TimelineRecordBar.MinimumWidthPixels),
                inactive,
                roundStart: roundAllCorners || roundStart,
                roundEnd: roundAllCorners || roundEnd,
                strokeEnd: roundEnd,
            });
        };

        if (!firstRecord.usesActiveStartTime) {
            if (renderMode === WI.TimelineRecordBar.RenderMode.InactiveOnly)
                return null;

            addSegment(barStartTime, barEndTime, false, true, !barUnfinished);
        } else {
            let barActiveStartTime;
            if (renderMode === WI.TimelineRecordBar.RenderMode.ActiveOnly)
                barActiveStartTime = records.reduce((previousValue, currentValue) => Math.min(previousValue, currentValue.activeStartTime), Infinity);
            else
                barActiveStartTime = records.reduce((previousValue, currentValue) => Math.max(previousValue, currentValue.activeStartTime), 0);

            let inactiveUnfinished = isNaN(barActiveStartTime) || barActiveStartTime >= this.currentTime;
            if (inactiveUnfinished)
                barActiveStartTime = this.currentTime;
            else if (renderMode === WI.TimelineRecordBar.RenderMode.Normal) {
                let minimumSegmentDuration = this.secondsPerPixel * WI.TimelineRecordBar.MinimumWidthPixels;
                if (barActiveStartTime - barStartTime < minimumSegmentDuration)
                    barActiveStartTime = barStartTime;
            }

            let showInactiveSegment = barActiveStartTime > barStartTime;
            if (showInactiveSegment && renderMode !== WI.TimelineRecordBar.RenderMode.ActiveOnly)
                addSegment(barStartTime, barActiveStartTime, true, true, false);

            if (!inactiveUnfinished && renderMode !== WI.TimelineRecordBar.RenderMode.InactiveOnly)
                addSegment(barActiveStartTime, barEndTime, false, !showInactiveSegment, true);
        }

        if (!segments.length)
            return null;

        return {
            records,
            segments,
            duration,
            renderMode,
            selected: false,
            x,
            y,
            width,
            height,
            cornerRadius,
        };
    }

    _drawRecordBarSegment(context, segment, y, height, cornerRadius, fillStyle, strokeStyle)
    {
        let left = segment.x + 0.5;
        let right = segment.x + segment.width - 0.5;
        let top = y + 0.5;
        let bottom = y + height - 0.5;
        let maximumRadius = Math.min((right - left) / 2, (bottom - top) / 2);
        let startRadius = segment.roundStart ? Math.min(cornerRadius, maximumRadius) : 0;
        let endRadius = segment.roundEnd ? Math.min(cornerRadius, maximumRadius) : 0;

        context.beginPath();
        context.moveTo(left + startRadius, top);
        context.lineTo(right - endRadius, top);
        context.quadraticCurveTo(right, top, right, top + endRadius);
        context.lineTo(right, bottom - endRadius);
        context.quadraticCurveTo(right, bottom, right - endRadius, bottom);
        context.lineTo(left + startRadius, bottom);
        context.quadraticCurveTo(left, bottom, left, bottom - startRadius);
        context.lineTo(left, top + startRadius);
        context.quadraticCurveTo(left, top, left + startRadius, top);
        context.closePath();

        context.fillStyle = fillStyle;
        context.fill();

        if (strokeStyle === "transparent")
            return;

        context.strokeStyle = strokeStyle;
        context.lineWidth = 1;
        if (segment.strokeEnd) {
            context.stroke();
            return;
        }

        context.beginPath();
        context.moveTo(right, top + endRadius);
        context.quadraticCurveTo(right, top, right - endRadius, top);
        context.lineTo(left + startRadius, top);
        context.quadraticCurveTo(left, top, left, top + startRadius);
        context.lineTo(left, bottom - startRadius);
        context.quadraticCurveTo(left, bottom, left + startRadius, bottom);
        context.lineTo(right - endRadius, bottom);
        context.quadraticCurveTo(right, bottom, right, bottom - endRadius);
        context.stroke();
    }

    _cssPrefixForRecordBar(record, inactive)
    {
        switch (record.type) {
        case WI.TimelineRecord.Type.Network:
            return inactive ? "--timeline-record-bar-network-inactive" : "--timeline-record-bar-network";

        case WI.TimelineRecord.Type.Layout:
            switch (record.eventType) {
            case WI.LayoutTimelineRecord.EventType.InvalidateStyles:
            case WI.LayoutTimelineRecord.EventType.RecalculateStyles:
                return "--timeline-record-bar-style";

            case WI.LayoutTimelineRecord.EventType.Paint:
            case WI.LayoutTimelineRecord.EventType.Composite:
                return "--timeline-record-bar-paint";

            case WI.LayoutTimelineRecord.EventType.FirstContentfulPaint:
            case WI.LayoutTimelineRecord.EventType.LargestContentfulPaint:
                return "--timeline-record-bar-milestone";
            }
            return "--timeline-record-bar-layout";

        case WI.TimelineRecord.Type.Script:
            return record.isGarbageCollection() ? "--timeline-record-bar-garbage-collection" : "--timeline-record-bar-script";

        case WI.TimelineRecord.Type.Media:
            return "--timeline-record-bar-media";

        case WI.TimelineRecord.Type.UserTiming:
            return record.eventType === WI.UserTimingTimelineRecord.EventType.ConsoleTime ? "--timeline-record-bar-user-timing-console-time" : "--timeline-record-bar-user-timing";
        }

        return "--timeline-record-bar-default";
    }

    _handleRecordBarClick(event)
    {
        let {x, y} = this.canvasPositionForEvent(event);

        let recordBar = null;
        for (let i = this._recordBarGeometries.length - 1; i >= 0; --i) {
            let candidate = this._recordBarGeometries[i];
            let hitStart = candidate.x;
            let hitEnd = candidate.x + candidate.width;
            for (let segment of candidate.segments) {
                hitStart = Math.min(hitStart, segment.x);
                hitEnd = Math.max(hitEnd, segment.x + segment.width);
            }

            if (x >= hitStart && x <= hitEnd && y >= candidate.y && y <= candidate.y + candidate.height) {
                recordBar = candidate;
                break;
            }
        }
        if (!recordBar)
            return;

        // Ensure that the container "click" listener added by `WI.TimelineOverview` isn't called.
        event.__timelineRecordClickEventHandled = true;

        let record = this._recordForRecordBarAtPosition(recordBar, x);
        if (record)
            this.timelineRecordBarClicked(record);
    }

    _recordForRecordBarAtPosition(recordBar, x)
    {
        if (!recordBar.duration)
            return null;

        if (recordBar.records.length === 1)
            return recordBar.records[0];

        let relativeMouseX = Number.constrain((x - recordBar.x) / recordBar.width, 0, 1);
        let targetRecordTime = recordBar.records[0].startTime + (recordBar.duration * relativeMouseX);
        let closestRecord = null;
        let closestRecordTimeDelta = Infinity;
        for (let record of recordBar.records) {
            if (record.children.length)
                continue;

            if (targetRecordTime >= record.startTime && targetRecordTime <= record.endTime)
                return record;

            let timeBetweenRecordAndTargetTime = Math.min(Math.abs(record.startTime - targetRecordTime), Math.abs(record.endTime - targetRecordTime));
            if (timeBetweenRecordAndTargetTime > closestRecordTimeDelta)
                break;

            closestRecord = record;
            closestRecordTimeDelta = timeBetweenRecordAndTargetTime;
        }

        console.assert(closestRecord, recordBar, x);
        return closestRecord;
    }
};
