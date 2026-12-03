/*
 * Copyright (C) 2015 Apple Inc. All rights reserved.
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

// FIXME: HeapManager lacks advanced multi-target support. (Instruments/Profilers per-target)

WI.HeapManager = class HeapManager extends WI.Object
{
    constructor()
    {
        super();

        this._enabled = false;
    }

    // Agent

    get domains() { return ["Heap"]; }

    activateExtraDomain(domain)
    {
        // COMPATIBILITY (iOS 14.0): Inspector.activateExtraDomains was removed in favor of a declared debuggable type

        console.assert(domain === "Heap");

        for (let target of WI.targets)
            this.initializeTarget(target);
    }

    // Target

    initializeTarget(target)
    {
        if (!this._enabled)
            return;

        if (target.hasDomain("Heap"))
            target.HeapAgent.enable();
    }

    // Public

    enable()
    {
        if (this._enabled)
            return;

        this._enabled = true;

        for (let target of WI.targets)
            this.initializeTarget(target);
    }

    disable()
    {
        if (!this._enabled)
            return;

        for (let target of WI.targets) {
            if (target.hasDomain("Heap"))
                target.HeapAgent.disable();
        }

        this._enabled = false;
    }

    // Under Site Isolation, every frame target reports the heap of its own frame, and the page target reports nothing.
    targetReportsHeap(target)
    {
        if (!target.hasDomain("Heap"))
            return false;

        // COMPATIBILITY (macOS 27.3, iOS 27.3): Frame targets did not have the Heap domain, so the page target reported every frame of its process.
        if (target.type === WI.TargetType.Page)
            return !WI.targets.some((otherTarget) => otherTarget instanceof WI.FrameTarget && otherTarget.hasDomain("Heap"));

        return true;
    }

    garbageCollect()
    {
        // Frame targets of one process share one heap, so only ask one of them. Frame targets without a process
        // identifier come from WebKitLegacy, where every frame runs in one process.
        let collectedProcessIdentifiers = new Set;
        for (let target of WI.targets) {
            if (!this.targetReportsHeap(target))
                continue;

            if (target.type === WI.TargetType.Frame) {
                let processIdentifier = target.processIdentifier || "";
                if (collectedProcessIdentifiers.has(processIdentifier))
                    continue;
                collectedProcessIdentifiers.add(processIdentifier);
            }

            target.HeapAgent.gc();
        }
    }

    snapshot(target, callback)
    {
        console.assert(this._enabled);

        target.HeapAgent.snapshot((error, timestamp, snapshotStringData) => {
            if (error)
                WI.reportInternalError(error);
            callback(error, timestamp, snapshotStringData);
        });
    }

    getPreview(node, callback)
    {
        console.assert(this._enabled);
        console.assert(node instanceof WI.HeapSnapshotNodeProxy);

        // COMPATIBILITY (macOS 27.3, iOS 27.3): Frame targets did not have the Heap domain, but `console.takeHeapSnapshot()` in a frame reported its snapshot on the frame target.
        if (!node.target.hasDomain("Heap")) {
            callback("Heap domain is not available for this target.");
            return;
        }

        node.target.HeapAgent.getPreview(node.id, (error, string, functionDetails, preview) => {
            if (error)
                WI.reportInternalError(error);
            callback(error, string, functionDetails, preview);
        });
    }

    getRemoteObject(node, objectGroup, callback)
    {
        console.assert(this._enabled);
        console.assert(node instanceof WI.HeapSnapshotNodeProxy);

        // COMPATIBILITY (macOS 27.3, iOS 27.3): Frame targets did not have the Heap domain, but `console.takeHeapSnapshot()` in a frame reported its snapshot on the frame target.
        if (!node.target.hasDomain("Heap")) {
            callback("Heap domain is not available for this target.");
            return;
        }

        node.target.HeapAgent.getRemoteObject(node.id, objectGroup, (error, result) => {
            if (error)
                WI.reportInternalError(error);
            callback(error, result);
        });
    }

    // HeapObserver

    garbageCollected(target, payload)
    {
        if (!this._enabled)
            return;

        let collection = WI.GarbageCollection.fromPayload(payload);
        this.dispatchEventToListeners(WI.HeapManager.Event.GarbageCollected, {target, collection});
    }
};

WI.HeapManager.Event = {
    GarbageCollected: "heap-manager-garbage-collected"
};
