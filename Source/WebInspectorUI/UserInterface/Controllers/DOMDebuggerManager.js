/*
 * Copyright (C) 2017 Apple Inc. All rights reserved.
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

WI.DOMDebuggerManager = class DOMDebuggerManager extends WI.Object
{
    constructor()
    {
        super();

        this._domBreakpointURLMap = new Multimap;
        this._domBreakpointNodeMap = new Multimap;
        this._clearingDOMBreakpointsForRemovedDOMNode = false;

        this._listenerBreakpoints = [];
        this._allAnimationFramesBreakpoint = null;
        this._allIntervalsBreakpoint = null;
        this._allListenersBreakpoint = null;
        this._allTimeoutsBreakpoint = null;

        this._urlBreakpoints = [];
        this._allRequestsBreakpoint = null;

        WI.DOMBreakpoint.addEventListener(WI.Breakpoint.Event.DisabledStateDidChange, this._handleDOMBreakpointDisabledStateChanged, this);
        WI.DOMBreakpoint.addEventListener(WI.Breakpoint.Event.ConditionDidChange, this._handleDOMBreakpointEditablePropertyChanged, this);
        WI.DOMBreakpoint.addEventListener(WI.Breakpoint.Event.IgnoreCountDidChange, this._handleDOMBreakpointEditablePropertyChanged, this);
        WI.DOMBreakpoint.addEventListener(WI.Breakpoint.Event.AutoContinueDidChange, this._handleDOMBreakpointEditablePropertyChanged, this);
        WI.DOMBreakpoint.addEventListener(WI.Breakpoint.Event.ActionsDidChange, this._handleDOMBreakpointActionsChanged, this);
        WI.DOMBreakpoint.addEventListener(WI.DOMBreakpoint.Event.DOMNodeWillChange, this._handleDOMBreakpointDOMNodeWillChange, this);
        WI.DOMBreakpoint.addEventListener(WI.DOMBreakpoint.Event.DOMNodeDidChange, this._handleDOMBreakpointDOMNodeDidChange, this);

        WI.EventBreakpoint.addEventListener(WI.Breakpoint.Event.DisabledStateDidChange, this._handleEventBreakpointDisabledStateChanged, this);
        WI.EventBreakpoint.addEventListener(WI.Breakpoint.Event.ConditionDidChange, this._handleEventBreakpointEditablePropertyChanged, this);
        WI.EventBreakpoint.addEventListener(WI.Breakpoint.Event.IgnoreCountDidChange, this._handleEventBreakpointEditablePropertyChanged, this);
        WI.EventBreakpoint.addEventListener(WI.Breakpoint.Event.AutoContinueDidChange, this._handleEventBreakpointEditablePropertyChanged, this);
        WI.EventBreakpoint.addEventListener(WI.Breakpoint.Event.ActionsDidChange, this._handleEventBreakpointActionsChanged, this);

        WI.URLBreakpoint.addEventListener(WI.Breakpoint.Event.DisabledStateDidChange, this._handleURLBreakpointDisabledStateChanged, this);
        WI.URLBreakpoint.addEventListener(WI.Breakpoint.Event.ConditionDidChange, this._handleURLBreakpointEditablePropertyChanged, this);
        WI.URLBreakpoint.addEventListener(WI.Breakpoint.Event.IgnoreCountDidChange, this._handleURLBreakpointEditablePropertyChanged, this);
        WI.URLBreakpoint.addEventListener(WI.Breakpoint.Event.AutoContinueDidChange, this._handleURLBreakpointEditablePropertyChanged, this);
        WI.URLBreakpoint.addEventListener(WI.Breakpoint.Event.ActionsDidChange, this._handleURLBreakpointActionsChanged, this);

        WI.DOMNode.addEventListener(WI.DOMNode.Event.Removed, this._nodeRemoved, this);
        WI.DOMNode.addEventListener(WI.DOMNode.Event.Inserted, this._nodeInserted, this);

        WI.networkManager.addEventListener(WI.NetworkManager.Event.MainFrameDidChange, this._mainFrameDidChange, this);

        WI.Frame.addEventListener(WI.Frame.Event.ChildFrameWasRemoved, this._childFrameWasRemoved, this);
        WI.Frame.addEventListener(WI.Frame.Event.MainResourceDidChange, this._mainResourceDidChange, this);

        WI.targetManager.addEventListener(WI.TargetManager.Event.TargetRemoved, this._handleTargetRemoved, this);
        WI.domManager.addEventListener(WI.DOMManager.Event.FrameDocumentAvailable, this._handleFrameDocumentAvailable, this);

        let loadBreakpoints = (constructor, objectStore, callback) => {
            WI.Target.registerInitializationPromise((async () => {
                let serializedBreakpoints = await objectStore.getAll();

                this._restoringBreakpoints = true;
                for (let serializedBreakpoint of serializedBreakpoints) {
                    let breakpoint = constructor.fromJSON(serializedBreakpoint);

                    const key = null;
                    objectStore.associateObject(breakpoint, key, serializedBreakpoint);

                    callback(breakpoint);
                }
                this._restoringBreakpoints = false;
            })());
        };

        loadBreakpoints(WI.DOMBreakpoint, WI.objectStores.domBreakpoints, (breakpoint) => {
            this.addDOMBreakpoint(breakpoint);
        });

        loadBreakpoints(WI.EventBreakpoint, WI.objectStores.eventBreakpoints, (breakpoint) => {
            this.addEventBreakpoint(breakpoint);
        });

        loadBreakpoints(WI.URLBreakpoint, WI.objectStores.urlBreakpoints, (breakpoint) => {
            this.addURLBreakpoint(breakpoint);
        });
    }

    // Target

    initializeTarget(target)
    {
        if (target.hasDomain("DOMDebugger")) {
            this._restoringBreakpoints = true;

            if (target === WI.assumingMainTarget() && target.mainResource)
                this._speculativelyResolveDOMBreakpointsForURL(target.mainResource.url);

            if (this._allAnimationFramesBreakpoint && !this._allAnimationFramesBreakpoint.disabled)
                this._setEventBreakpoint(this._allAnimationFramesBreakpoint, target);

            if (this._allIntervalsBreakpoint && !this._allIntervalsBreakpoint.disabled)
                this._setEventBreakpoint(this._allIntervalsBreakpoint, target);

            if (this._allListenersBreakpoint && !this._allListenersBreakpoint.disabled)
                this._setEventBreakpoint(this._allListenersBreakpoint, target);

            if (this._allTimeoutsBreakpoint && !this._allTimeoutsBreakpoint.disabled)
                this._setEventBreakpoint(this._allTimeoutsBreakpoint, target);

            if (this._allRequestsBreakpoint && !this._allRequestsBreakpoint.disabled)
                this._setURLBreakpoint(this._allRequestsBreakpoint, target);

            for (let breakpoint of this._listenerBreakpoints) {
                if (!breakpoint.disabled)
                    this._setEventBreakpoint(breakpoint, target);
            }

            for (let breakpoint of this._urlBreakpoints) {
                if (!breakpoint.disabled)
                    this._setURLBreakpoint(breakpoint, target);
            }

            this._restoringBreakpoints = false;
        }
    }

    // Static

    static supportsAllListenersBreakpoint()
    {
        // COMPATIBILITY (iOS 13): DOMDebugger.EventBreakpointType.Interval and DOMDebugger.EventBreakpointType.Timeout did not exist yet.
        return InspectorBackend.Enum.DOMDebugger.EventBreakpointType.Interval
            && InspectorBackend.Enum.DOMDebugger.EventBreakpointType.Timeout;
    }

    // Public

    get supported()
    {
        return InspectorBackend.hasDomain("DOMDebugger");
    }

    get allAnimationFramesBreakpoint() { return this._allAnimationFramesBreakpoint; }
    get allIntervalsBreakpoint() { return this._allIntervalsBreakpoint; }
    get allListenersBreakpoint() { return this._allListenersBreakpoint; }
    get allTimeoutsBreakpoint() { return this._allTimeoutsBreakpoint; }
    get allRequestsBreakpoint() { return this._allRequestsBreakpoint; }

    get domBreakpoints()
    {
        return Array.from(this._domBreakpointNodeMap.values());
    }

    get listenerBreakpoints() { return this._listenerBreakpoints; }
    get urlBreakpoints() { return this._urlBreakpoints; }

    domBreakpointsForNode(node)
    {
        console.assert(node instanceof WI.DOMNode);

        if (!node)
            return [];

        let breakpoints = this._domBreakpointNodeMap.get(node);
        return breakpoints ? Array.from(breakpoints) : [];
    }

    domBreakpointsForURL(url)
    {
        let breakpoints = this._domBreakpointURLMap.get(url);
        return breakpoints ? Array.from(breakpoints) : [];
    }

    domBreakpointsInSubtree(node)
    {
        console.assert(node instanceof WI.DOMNode);

        let breakpoints = [];

        let children = [];
        if (node.children)
            children.pushAll(node.children);
        if (node.templateContent())
            children.push(node.templateContent());

        while (children.length) {
            let child = children.pop();
            if (child.children)
                children.pushAll(child.children);
            if (child.templateContent())
                children.push(child.templateContent());
            breakpoints.pushAll(this.domBreakpointsForNode(child));
        }

        return breakpoints;
    }

    addDOMBreakpoint(breakpoint)
    {
        console.assert(breakpoint instanceof WI.DOMBreakpoint, breakpoint);
        console.assert(breakpoint.url, breakpoint);
        if (!breakpoint || !breakpoint.url)
            return;

        console.assert(!breakpoint.special, breakpoint);

        if (breakpoint.domNode && !this.supportsDOMBreakpointsForNode(breakpoint.domNode))
            return;

        this._domBreakpointURLMap.add(breakpoint.url, breakpoint);

        if (breakpoint.domNode) {
            this._resolveDOMBreakpoint(breakpoint, breakpoint.domNode);

            if (!breakpoint.disabled) {
                let target = this.#targetForDOMBreakpoint(breakpoint);
                if (target)
                    this._setDOMBreakpoint(breakpoint, target);
            }

            this.dispatchEventToListeners(WI.DOMDebuggerManager.Event.DOMBreakpointAdded, {breakpoint});

            WI.debuggerManager.addProbesForBreakpoint(breakpoint);
        } else
            this._speculativelyResolveDOMBreakpoint(breakpoint);

        if (this.#shouldSaveDOMBreakpoint(breakpoint))
            WI.objectStores.domBreakpoints.putObject(breakpoint);
        else if (breakpoint.domNode && !breakpoint.path && !this._restoringBreakpoints)
            this.#resolvePathAndSaveDOMBreakpoint(breakpoint);
    }

    removeDOMBreakpoint(breakpoint)
    {
        console.assert(breakpoint instanceof WI.DOMBreakpoint, breakpoint);
        console.assert(breakpoint.url, breakpoint);
        if (!breakpoint || !breakpoint.url)
            return;

        console.assert(!breakpoint.special, breakpoint);

        // Disable the breakpoint first, so removing actions doesn't re-add the breakpoint.
        breakpoint.disabled = true;
        breakpoint.clearActions();

        this._domBreakpointURLMap.delete(breakpoint.url, breakpoint);

        if (breakpoint.domNode) {
            this._domBreakpointNodeMap.delete(breakpoint.domNode, breakpoint);

            this.dispatchEventToListeners(WI.DOMDebuggerManager.Event.DOMBreakpointRemoved, {breakpoint});

            breakpoint.domNode = null;
        }

        if (!this._restoringBreakpoints && breakpoint.path)
            WI.objectStores.domBreakpoints.deleteObject(breakpoint);
    }

    removeDOMBreakpointsForNode(node)
    {
        this.domBreakpointsForNode(node).forEach(this.removeDOMBreakpoint, this);
    }

    frameDOMContentLoaded()
    {
        if (WI.networkManager.mainFrame)
            this._speculativelyResolveDOMBreakpointsForURL(WI.networkManager.mainFrame.url);
    }

    supportsDOMBreakpointsForNode(node)
    {
        console.assert(node instanceof WI.DOMNode, node);

        let target = node.owningTarget;
        if (!target)
            return true;

        // COMPATIBILITY (macOS 27.0, iOS 27.0): DOMDebugger.setDOMBreakpoint was not supported on frame targets.
        if (!target.hasCommand("DOMDebugger.setDOMBreakpoint"))
            return false;

        // Matches FrameDOMDebuggerAgent::setDOMBreakpoint, which accepts nodes of its frame's
        // document, template contents, and nested same-process frames.
        let frameDocument = WI.domManager.frameTargetDocumentForTarget(target);
        for (let ancestor = node; ancestor; ancestor = ancestor.parentNode) {
            if (ancestor === frameDocument)
                return true;
        }

        return false;
    }

    domBreakpointForPauseData(pauseData, target)
    {
        // Under Site Isolation the page target's agent also pauses in frame targets, with node ids of the page target,
        // which can collide with the frame target's own. Only the frame target's agent sets `frameTarget`, and when
        // script of another same-process frame triggered the pause, `frameId` names the frame target whose DOM agent
        // produced `nodeId`.
        let node;
        if (pauseData.frameTarget) {
            let nodeTarget = pauseData.frameId ? WI.domManager.frameTargetForFrameIdentifier(pauseData.frameId) : target;
            node = nodeTarget ? WI.domManager.nodeForIdInFrameTarget(pauseData.nodeId, nodeTarget) : null;
        } else
            node = WI.domManager.nodeForId(pauseData.nodeId);
        if (!node)
            return null;
        return this.domBreakpointsForNode(node).find((breakpoint) => breakpoint.type === pauseData.type) || null;
    }

    listenerBreakpointsForEventName(eventName)
    {
        if (DOMDebuggerManager.supportsAllListenersBreakpoint() && this._allListenersBreakpoint && !this._allListenersBreakpoint.disabled)
            return this._allListenersBreakpoint;

        // Order event breakpoints based on how closely they match the given symbol. As an example,
        // a regular expression is likely going to match more events than a case-insensitive string.
        const rankFunctions = [
            (breakpoint) => breakpoint.caseSensitive && !breakpoint.isRegex,  // exact match
            (breakpoint) => !breakpoint.caseSensitive && !breakpoint.isRegex, // case-insensitive
            (breakpoint) => breakpoint.caseSensitive && breakpoint.isRegex,   // case-sensitive regex
            (breakpoint) => !breakpoint.caseSensitive && breakpoint.isRegex,  // case-insensitive regex
        ];
        return this._listenerBreakpoints
            .filter((breakpoint) => breakpoint.matches(eventName))
            .sort((a, b) => {
                let aRank = rankFunctions.findIndex((rankFunction) => rankFunction(a));
                let bRank = rankFunctions.findIndex((rankFunction) => rankFunction(b));
                return aRank - bRank;
            });
    }

    addEventBreakpoint(breakpoint)
    {
        console.assert(breakpoint instanceof WI.EventBreakpoint, breakpoint);
        if (!breakpoint)
            return false;

        console.assert(!breakpoint.special, breakpoint);

        switch (breakpoint.type) {
        case WI.EventBreakpoint.Type.AnimationFrame:
            console.assert(!this._allAnimationFramesBreakpoint, this._allAnimationFramesBreakpoint, breakpoint);
            this._allAnimationFramesBreakpoint = breakpoint;
            break;

        case WI.EventBreakpoint.Type.Interval:
            console.assert(!this._allIntervalsBreakpoint, this._allIntervalsBreakpoint, breakpoint);
            this._allIntervalsBreakpoint = breakpoint;
            break;

        case WI.EventBreakpoint.Type.Listener:
            if (breakpoint.eventName) {
                if (this._listenerBreakpoints.some((existing) => existing.equals(breakpoint)))
                    return false;

                this._listenerBreakpoints.push(breakpoint);
            } else {
                console.assert(!this._allListenersBreakpoint, this._allListenersBreakpoint, breakpoint);
                this._allListenersBreakpoint = breakpoint;
            }
            break;

        case WI.EventBreakpoint.Type.Timeout:
            console.assert(!this._allTimeoutsBreakpoint, this._allTimeoutsBreakpoint, breakpoint);
            this._allTimeoutsBreakpoint = breakpoint;
            break;
        }

        WI.debuggerManager.addProbesForBreakpoint(breakpoint);

        this.dispatchEventToListeners(WI.DOMDebuggerManager.Event.EventBreakpointAdded, {breakpoint});

        if (!breakpoint.disabled) {
            for (let target of this.#allSupportedTargets())
                this._setEventBreakpoint(breakpoint, target);
        }

        if (!this._restoringBreakpoints)
            WI.objectStores.eventBreakpoints.putObject(breakpoint);

        return true;
    }

    removeEventBreakpoint(breakpoint)
    {
        console.assert(breakpoint instanceof WI.EventBreakpoint, breakpoint);
        if (!breakpoint)
            return;

        // Disable the breakpoint first, so removing actions doesn't re-add the breakpoint.
        breakpoint.disabled = true;
        breakpoint.clearActions();

        switch (breakpoint.type) {
        case WI.EventBreakpoint.Type.AnimationFrame:
            console.assert(this._allAnimationFramesBreakpoint, this._allAnimationFramesBreakpoint);
            this._allAnimationFramesBreakpoint = null;
            break;

        case WI.EventBreakpoint.Type.Interval:
            console.assert(this._allIntervalsBreakpoint, this._allIntervalsBreakpoint);
            this._allIntervalsBreakpoint = null;
            break;

        case WI.EventBreakpoint.Type.Listener:
            if (breakpoint.eventName) {
                console.assert(this._listenerBreakpoints.includes(breakpoint), breakpoint);
                if (!this._listenerBreakpoints.includes(breakpoint))
                    return;

                this._listenerBreakpoints.remove(breakpoint);
            } else {
                console.assert(this._allListenersBreakpoint, this._allListenersBreakpoint);
                this._allListenersBreakpoint = null;
            }
            break;

        case WI.EventBreakpoint.Type.Timeout:
            console.assert(this._allTimeoutsBreakpoint, this._allTimeoutsBreakpoint);
            this._allTimeoutsBreakpoint = null;
            break;
        }

        if (!this._restoringBreakpoints)
            WI.objectStores.eventBreakpoints.deleteObject(breakpoint);

        WI.debuggerManager.removeProbesForBreakpoint(breakpoint);

        this.dispatchEventToListeners(WI.DOMDebuggerManager.Event.EventBreakpointRemoved, {breakpoint});
    }

    urlBreakpointForURL(url)
    {
        return this._urlBreakpoints.find((breakpoint) => breakpoint.url === url) || null;
    }

    urlBreakpointsMatchingURL(url)
    {
        return this._urlBreakpoints
            .filter((urlBreakpoint) => {
                switch (urlBreakpoint.type) {
                case WI.URLBreakpoint.Type.Text:
                    return urlBreakpoint.url.toLowerCase() === url.toLowerCase();

                case WI.URLBreakpoint.Type.RegularExpression:
                    return (new RegExp(urlBreakpoint.url, "i")).test(url);
                }

                return false;
            })
            .sort((a, b) => {
                // Order URL breakpoints based on how closely they match the given URL.
                const typeRankings = [
                    WI.URLBreakpoint.Type.Text,
                    WI.URLBreakpoint.Type.RegularExpression,
                ];
                return typeRankings.indexOf(a.type) - typeRankings.indexOf(b.type);
            });
    }

    addURLBreakpoint(breakpoint)
    {
        console.assert(breakpoint instanceof WI.URLBreakpoint, breakpoint);
        if (!breakpoint)
            return false;

        console.assert(!breakpoint.special, breakpoint);
        if (breakpoint.url) {
            if (this._urlBreakpoints.some((entry) => entry.type === breakpoint.type && entry.url === breakpoint.url))
                return false;

            this._urlBreakpoints.push(breakpoint);
        } else {
            console.assert(!this._allRequestsBreakpoint, this._allRequestsBreakpoint, breakpoint);
            this._allRequestsBreakpoint = breakpoint;
        }

        WI.debuggerManager.addProbesForBreakpoint(breakpoint);

        this.dispatchEventToListeners(WI.DOMDebuggerManager.Event.URLBreakpointAdded, {breakpoint});

        if (!breakpoint.disabled) {
            for (let target of this.#allSupportedTargets())
                this._setURLBreakpoint(breakpoint, target);
        }

        if (!this._restoringBreakpoints)
            WI.objectStores.urlBreakpoints.putObject(breakpoint);

        return true;
    }

    removeURLBreakpoint(breakpoint)
    {
        console.assert(breakpoint instanceof WI.URLBreakpoint, breakpoint);
        if (!breakpoint)
            return;

        // Disable the breakpoint first, so removing actions doesn't re-add the breakpoint.
        breakpoint.disabled = true;
        breakpoint.clearActions();

        if (breakpoint.url) {
            console.assert(this._urlBreakpoints.includes(breakpoint), breakpoint);
            if (!this._urlBreakpoints.includes(breakpoint))
                return;

            this._urlBreakpoints.remove(breakpoint);
        } else {
            console.assert(this._allRequestsBreakpoint, this._allRequestsBreakpoint);
            this._allRequestsBreakpoint = null;
        }

        if (!this._restoringBreakpoints)
            WI.objectStores.urlBreakpoints.deleteObject(breakpoint);

        WI.debuggerManager.removeProbesForBreakpoint(breakpoint);

        this.dispatchEventToListeners(WI.DOMDebuggerManager.Event.URLBreakpointRemoved, {breakpoint});
    }

    // Private

    _detachDOMBreakpointsForFrame(frame)
    {
        let frames = new Set;
        let collectFrames = (current) => {
            frames.add(current);
            for (let childFrame of current.childFrameCollection)
                collectFrames(childFrame);
        };
        collectFrames(frame);

        let frameKeys = new Set(Array.from(frames, (current) => WI.DOMManager.frameKeyForFrameIdentifier(current.id)));
        let breakpoints = [];
        for (let [domNode, nodeBreakpoints] of this._domBreakpointNodeMap.sets()) {
            // A frame target's own DOM events and TargetRemoved govern its nodes. A late Page.frameNavigated or
            // Page.frameDetached must not detach a breakpoint that was already restored onto the new document.
            if (domNode.owningTarget && !domNode.destroyed)
                continue;
            let nodeFrameKey = domNode.ownerDocument?.frameIdentifier ? WI.DOMManager.frameKeyForFrameIdentifier(domNode.ownerDocument.frameIdentifier) : null;
            if (frames.has(domNode.frame) || (nodeFrameKey && frameKeys.has(nodeFrameKey)))
                breakpoints.pushAll(nodeBreakpoints);
        }
        if (!breakpoints.length)
            return;

        this._clearingDOMBreakpointsForRemovedDOMNode = true;
        for (let breakpoint of breakpoints)
            this.#detachDOMBreakpoint(breakpoint);
        this._clearingDOMBreakpointsForRemovedDOMNode = false;
    }

    _detachDOMBreakpointsForFrameTarget(target, {destroyedNodesOnly} = {})
    {
        let breakpoints = [];
        for (let [domNode, nodeBreakpoints] of this._domBreakpointNodeMap.sets()) {
            if (domNode.owningTarget === target && (!destroyedNodesOnly || domNode.destroyed))
                breakpoints.pushAll(nodeBreakpoints);
        }
        if (!breakpoints.length)
            return;

        this._clearingDOMBreakpointsForRemovedDOMNode = true;
        for (let breakpoint of breakpoints)
            this.#detachDOMBreakpoint(breakpoint);
        this._clearingDOMBreakpointsForRemovedDOMNode = false;
    }

    _speculativelyResolveDOMBreakpointsForURL(url)
    {
        let domBreakpoints = this._domBreakpointURLMap.get(url);
        if (!domBreakpoints)
            return;

        for (let breakpoint of domBreakpoints)
            this._speculativelyResolveDOMBreakpoint(breakpoint);
    }

    _speculativelyResolveDOMBreakpoint(breakpoint)
    {
        if (breakpoint.domNode || !breakpoint.path)
            return;

        let mainFrame = WI.networkManager.mainFrame;
        if (!mainFrame || mainFrame.url !== breakpoint.url)
            return;

        WI.domManager.pushNodeByPathToFrontend(breakpoint.path, (nodeIdentifier) => {
            if (!nodeIdentifier)
                return;

            let node = WI.domManager.nodeForId(nodeIdentifier);
            if (!node || node.destroyed)
                return;

            if (!this._domBreakpointURLMap.has(breakpoint.url, breakpoint))
                return;

            if (WI.networkManager.mainFrame?.url !== breakpoint.url)
                return;

            if (breakpoint.domNode)
                return;

            if (!this.#matchesDOMBreakpointTargetDocument(breakpoint, node) || !this.supportsDOMBreakpointsForNode(node))
                return;

            this._restoringBreakpoints = true;
            this._resolveDOMBreakpoint(breakpoint, node);
            this._restoringBreakpoints = false;
        });
    }

    _resolveDOMBreakpoint(breakpoint, node)
    {
        console.assert(node instanceof WI.DOMNode, node);

        this._domBreakpointNodeMap.add(node, breakpoint);

        console.assert(!breakpoint.domNode || breakpoint.domNode === node, breakpoint, node);
        breakpoint.domNode ||= node;
    }

    _setDOMBreakpoint(breakpoint, target)
    {
        console.assert(!breakpoint.disabled, breakpoint);
        console.assert(breakpoint.domNode instanceof WI.DOMNode, breakpoint);
        console.assert(target.hasCommand("DOMDebugger.setDOMBreakpoint"), "Target does not support DOM breakpoints", target);

        target.DOMDebuggerAgent.setDOMBreakpoint.invoke({
            nodeId: breakpoint.domNode.backendNodeId,
            type: breakpoint.type,
            options: breakpoint.optionsToProtocol(),
        });
    }

    _removeDOMBreakpoint(breakpoint, target)
    {
        console.assert(breakpoint.domNode instanceof WI.DOMNode, breakpoint);
        console.assert(target.hasCommand("DOMDebugger.removeDOMBreakpoint"), "Target does not support DOM breakpoints", target);

        target.DOMDebuggerAgent.removeDOMBreakpoint(breakpoint.domNode.backendNodeId, breakpoint.type);
    }

    _commandArgumentsForEventBreakpoint(breakpoint)
    {
        let commandArguments = {};

        switch (breakpoint) {
        case this._allAnimationFramesBreakpoint:
            commandArguments.breakpointType = WI.EventBreakpoint.Type.AnimationFrame;
            if (!DOMDebuggerManager.supportsAllListenersBreakpoint())
                commandArguments.eventName = "requestAnimationFrame";
            break;

        case this._allIntervalsBreakpoint:
            if (DOMDebuggerManager.supportsAllListenersBreakpoint())
                commandArguments.breakpointType = WI.EventBreakpoint.Type.Interval;
            else {
                commandArguments.breakpointType = WI.EventBreakpoint.Type.Timer;
                commandArguments.eventName = "setInterval";
            }
            break;

        case this._allListenersBreakpoint:
            if (!DOMDebuggerManager.supportsAllListenersBreakpoint())
                return;

            commandArguments.breakpointType = WI.EventBreakpoint.Type.Listener;
            break;

        case this._allTimeoutsBreakpoint:
            if (DOMDebuggerManager.supportsAllListenersBreakpoint())
                commandArguments.breakpointType = WI.EventBreakpoint.Type.Timeout;
            else {
                commandArguments.breakpointType = WI.EventBreakpoint.Type.Timer;
                commandArguments.eventName = "setTimeout";
            }
            break;

        default:
            console.assert(breakpoint.type === WI.EventBreakpoint.Type.Listener, breakpoint.type);
            console.assert(breakpoint.eventName, breakpoint.eventName);
            commandArguments.breakpointType = breakpoint.type;
            commandArguments.eventName = breakpoint.eventName;
            commandArguments.caseSensitive = breakpoint.caseSensitive;
            commandArguments.isRegex = breakpoint.isRegex;
            break;
        }

        return commandArguments;
    }

    _supportsAllAnimationFramesBreakpoint(target)
    {
        // COMPATIBILITY (iOS 18.4, macOS 15.4): Worker targets did not support `requestAnimationFrame` breakpoints yet.
        // Since support can't be tested directly, check for the `shouldPartition`` parameter of `Page.setCookie`.
        // FIXME: Use explicit version checking once https://webkit.org/b/148680 is fixed.
        return target.type !== WI.TargetType.Worker || InspectorBackend.hasCommand("Page.setCookie", "shouldPartition");
    }

    _setEventBreakpoint(breakpoint, target)
    {
        console.assert(!breakpoint.disabled, breakpoint);

        if (breakpoint === this._allAnimationFramesBreakpoint && !this._supportsAllAnimationFramesBreakpoint(target))
            return;

        let commandArguments = this._commandArgumentsForEventBreakpoint(breakpoint);
        commandArguments.options = breakpoint.optionsToProtocol();
        target.DOMDebuggerAgent.setEventBreakpoint.invoke(commandArguments);
    }

    _removeEventBreakpoint(breakpoint, target)
    {
        if (breakpoint === this._allAnimationFramesBreakpoint && !this._supportsAllAnimationFramesBreakpoint(target))
            return;

        let commandArguments = this._commandArgumentsForEventBreakpoint(breakpoint);

        target.DOMDebuggerAgent.removeEventBreakpoint.invoke(commandArguments);
    }

    _setURLBreakpoint(breakpoint, target)
    {
        console.assert(!breakpoint.disabled, breakpoint);

        target.DOMDebuggerAgent.setURLBreakpoint.invoke({
            url: breakpoint.url,
            isRegex: breakpoint.type === WI.URLBreakpoint.Type.RegularExpression,
            options: breakpoint.optionsToProtocol(),
        });
    }

    _removeURLBreakpoint(breakpoint, target)
    {
        target.DOMDebuggerAgent.removeURLBreakpoint.invoke({
            url: breakpoint.url,
            isRegex: breakpoint.type === WI.URLBreakpoint.Type.RegularExpression,
        });
    }

    _handleDOMBreakpointDisabledStateChanged(event)
    {
        let breakpoint = event.target;

        if (this.#shouldSaveDOMBreakpoint(breakpoint))
            WI.objectStores.domBreakpoints.putObject(breakpoint);

        if (!breakpoint.domNode || this._clearingDOMBreakpointsForRemovedDOMNode)
            return;

        let target = this.#targetForDOMBreakpoint(breakpoint);
        if (target) {
            if (breakpoint.disabled)
                this._removeDOMBreakpoint(breakpoint, target);
            else
                this._setDOMBreakpoint(breakpoint, target);
        }
    }

    _handleDOMBreakpointEditablePropertyChanged(event)
    {
        let breakpoint = event.target;

        if (this.#shouldSaveDOMBreakpoint(breakpoint))
            WI.objectStores.domBreakpoints.putObject(breakpoint);

        if (!breakpoint.domNode)
            return;

        if (breakpoint.disabled)
            return;

        this._restoringBreakpoints = true;
        let target = this.#targetForDOMBreakpoint(breakpoint);
        if (target) {
            // Clear the old breakpoint from the backend before setting the new one.
            this._removeDOMBreakpoint(breakpoint, target);
            this._setDOMBreakpoint(breakpoint, target);
        }
        this._restoringBreakpoints = false;
    }

    _handleDOMBreakpointActionsChanged(event)
    {
        let breakpoint = event.target;

        this._handleDOMBreakpointEditablePropertyChanged(event);

        if (!breakpoint.domNode)
            return;

        WI.debuggerManager.updateProbesForBreakpoint(breakpoint);
    }

    _handleDOMBreakpointDOMNodeWillChange(event)
    {
        if (this._clearingDOMBreakpointsForRemovedDOMNode)
            return;

        let breakpoint = event.target;

        if (!breakpoint.domNode)
            return;

        if (!breakpoint.disabled) {
            let target = this.#targetForDOMBreakpoint(breakpoint);
            if (target)
                this._removeDOMBreakpoint(breakpoint, target);
        }

        WI.debuggerManager.removeProbesForBreakpoint(breakpoint);
    }

    _handleDOMBreakpointDOMNodeDidChange(event)
    {
        let breakpoint = event.target;

        if (!breakpoint.domNode)
            return;

        if (!breakpoint.disabled) {
            let target = this.#targetForDOMBreakpoint(breakpoint);
            if (target)
                this._setDOMBreakpoint(breakpoint, target);
        }

        WI.debuggerManager.addProbesForBreakpoint(breakpoint);
    }

    _handleEventBreakpointDisabledStateChanged(event)
    {
        let breakpoint = event.target;

        // Specific event listener breakpoints are handled by `DOMManager`.
        if (breakpoint.eventListener)
            return;

        for (let target of this.#allSupportedTargets()) {
            if (breakpoint.disabled)
                this._removeEventBreakpoint(breakpoint, target);
            else
                this._setEventBreakpoint(breakpoint, target);
        }

        if (!this._restoringBreakpoints)
            WI.objectStores.eventBreakpoints.putObject(breakpoint);
    }

    _handleEventBreakpointEditablePropertyChanged(event)
    {
        let breakpoint = event.target;

        // Specific event listener breakpoints are handled by `DOMManager`.
        if (breakpoint.eventListener)
            return;

        if (!this._restoringBreakpoints)
            WI.objectStores.eventBreakpoints.putObject(breakpoint);

        if (breakpoint.disabled)
            return;

        this._restoringBreakpoints = true;
        for (let target of this.#allSupportedTargets()) {
            // Clear the old breakpoint from the backend before setting the new one.
            this._removeEventBreakpoint(breakpoint, target);
            this._setEventBreakpoint(breakpoint, target);
        }
        this._restoringBreakpoints = false;
    }

    _handleEventBreakpointActionsChanged(event)
    {
        let breakpoint = event.target;

        // Specific event listener breakpoints are handled by `DOMManager`.
        if (breakpoint.eventListener)
            return;

        this._handleEventBreakpointEditablePropertyChanged(event);

        WI.debuggerManager.updateProbesForBreakpoint(breakpoint);
    }

    _handleURLBreakpointDisabledStateChanged(event)
    {
        let breakpoint = event.target;

        for (let target of this.#allSupportedTargets()) {
            if (breakpoint.disabled)
                this._removeURLBreakpoint(breakpoint, target);
            else
                this._setURLBreakpoint(breakpoint, target);
        }

        if (!this._restoringBreakpoints)
            WI.objectStores.urlBreakpoints.putObject(breakpoint);
    }

    _handleURLBreakpointEditablePropertyChanged(event)
    {
        let breakpoint = event.target;

        if (!this._restoringBreakpoints)
            WI.objectStores.urlBreakpoints.putObject(breakpoint);

        if (breakpoint.disabled)
            return;

        this._restoringBreakpoints = true;
        for (let target of this.#allSupportedTargets()) {
            // Clear the old breakpoint from the backend before setting the new one.
            this._removeURLBreakpoint(breakpoint, target)
            this._setURLBreakpoint(breakpoint, target);
        }
        this._restoringBreakpoints = false;
    }

    _handleURLBreakpointActionsChanged(event)
    {
        let breakpoint = event.target;

        this._handleURLBreakpointEditablePropertyChanged(event);

        WI.debuggerManager.updateProbesForBreakpoint(breakpoint);
    }

    _childFrameWasRemoved(event)
    {
        let frame = event.data.childFrame;
        this._detachDOMBreakpointsForFrame(frame);
    }

    _handleTargetRemoved(event)
    {
        let {target} = event.data;
        if (target instanceof WI.FrameTarget)
            this._detachDOMBreakpointsForFrameTarget(target);
    }

    _handleFrameDocumentAvailable(event)
    {
        // The frame target has a new document, and its agent dropped the breakpoints of the old one.
        let {target, document} = event.data;
        this._detachDOMBreakpointsForFrameTarget(target, { destroyedNodesOnly: true });

        let mainFrame = WI.networkManager.mainFrame;
        if (!mainFrame)
            return;

        // The main frame's duplicate frame target is never spliced into the page tree.
        if (document?.frameIdentifier && WI.DOMManager.frameKeyForFrameIdentifier(document.frameIdentifier) === WI.DOMManager.frameKeyForFrameIdentifier(mainFrame.id))
            return;

        this._speculativelyResolveDOMBreakpointsForURL(mainFrame.url);
    }

    _mainFrameDidChange(event)
    {
        // The main frame can be transiently null (e.g. while frame events from multiple
        // Site Isolation processes are being reconciled). webkit.org/b/308896
        if (WI.networkManager.mainFrame)
            this._speculativelyResolveDOMBreakpointsForURL(WI.networkManager.mainFrame.url);
    }

    _mainResourceDidChange(event)
    {
        let frame = event.target;
        if (frame.isMainFrame()) {
            this._clearingDOMBreakpointsForRemovedDOMNode = true;
            for (let breakpoint of Array.from(this._domBreakpointNodeMap.values()))
                this.#detachDOMBreakpoint(breakpoint);
            this._clearingDOMBreakpointsForRemovedDOMNode = false;

            this._domBreakpointNodeMap.clear();
        } else
            this._detachDOMBreakpointsForFrame(frame);

        let mainFrame = WI.networkManager.mainFrame;
        if (mainFrame)
            this._speculativelyResolveDOMBreakpointsForURL(mainFrame.url);
    }

    _nodeInserted(event)
    {
        let node = event.target;
        let nodeType = node.nodeType();
        if (nodeType !== Node.ELEMENT_NODE && nodeType !== Node.DOCUMENT_NODE)
            return;

        if (!WI.domManager.isNodeInPageTree(node))
            return;

        let mainFrame = WI.networkManager.mainFrame;
        if (!mainFrame)
            return;

        let breakpoints = this._domBreakpointURLMap.get(mainFrame.url);
        if (!breakpoints)
            return;

        let resolvableBreakpoints = [];
        for (let breakpoint of breakpoints) {
            if (!breakpoint.domNode && breakpoint.path)
                resolvableBreakpoints.push(breakpoint);
        }
        if (!resolvableBreakpoints.length)
            return;

        // This is not very expensive because `WI.DOMNode` children are lazily populated, so it's
        // unlikely that there will be a deep subtree to walk.
        let stack = [node];
        while (stack.length) {
            let child = stack.pop();
            let path = child.path();

            for (let i = resolvableBreakpoints.length - 1; i >= 0; --i) {
                let breakpoint = resolvableBreakpoints[i];
                if (breakpoint.path === path && this.#matchesDOMBreakpointTargetDocument(breakpoint, child) && this.supportsDOMBreakpointsForNode(child)) {
                    this._restoringBreakpoints = true;
                    this._resolveDOMBreakpoint(breakpoint, child);
                    this._restoringBreakpoints = false;

                    resolvableBreakpoints.splice(i, 1);
                }
            }
            if (!resolvableBreakpoints.length)
                break;

            if (child.children?.length)
                stack.pushAll(child.children);
        }
    }

    _nodeRemoved(event)
    {
        let node = event.target;
        let nodeType = node.nodeType();
        if (nodeType !== Node.ELEMENT_NODE && nodeType !== Node.DOCUMENT_NODE)
            return;

        let breakpointsToDetach = [];
        for (let [breakpointOwner, breakpoints] of this._domBreakpointNodeMap.sets()) {
            if (breakpointOwner === node || node.isAncestor(breakpointOwner))
                breakpointsToDetach.pushAll(breakpoints);
        }
        if (!breakpointsToDetach.length)
            return;

        this._clearingDOMBreakpointsForRemovedDOMNode = true;
        for (let breakpoint of breakpointsToDetach)
            this.#detachDOMBreakpoint(breakpoint);
        this._clearingDOMBreakpointsForRemovedDOMNode = false;
    }

    *#allSupportedTargets() {
        for (let target of WI.targets) {
            if (target.hasDomain("DOMDebugger"))
                yield target;
        }
    }

    async #resolvePathAndSaveDOMBreakpoint(breakpoint)
    {
        let domNode = breakpoint.domNode;
        if (!domNode || domNode.destroyed || breakpoint.path)
            return;

        let inPageTree = await WI.domManager.ensureNodeInPageTree(domNode);
        if (!inPageTree || domNode.destroyed || breakpoint.domNode !== domNode || breakpoint.path)
            return;

        if (!this._domBreakpointURLMap.has(breakpoint.url, breakpoint))
            return;

        let path = domNode.path();
        if (!path)
            return;

        breakpoint.path = path;

        if (this.#shouldSaveDOMBreakpoint(breakpoint))
            WI.objectStores.domBreakpoints.putObject(breakpoint);
    }

    #matchesDOMBreakpointTargetDocument(breakpoint, node)
    {
        return !breakpoint.frameURL || WI.DOMBreakpoint.subframeURLForNode(node) === breakpoint.frameURL;
    }

    #shouldSaveDOMBreakpoint(breakpoint)
    {
        return !this._restoringBreakpoints && !!breakpoint.path;
    }

    #detachDOMBreakpoint(breakpoint)
    {
        if (!breakpoint.domNode)
            return;

        this._domBreakpointNodeMap.delete(breakpoint.domNode, breakpoint);
        if (!breakpoint.path) {
            this.removeDOMBreakpoint(breakpoint);
            return;
        }

        breakpoint.domNode = null;
    }

    #targetForDOMBreakpoint(breakpoint)
    {
        // A frame target's node ids mean nothing to the page target, so never fall back to it.
        let target = breakpoint.domNode.owningTarget;
        if (!target)
            return WI.assumingMainTarget();
        if (breakpoint.domNode.destroyed || target.isDestroyed || !target.hasCommand("DOMDebugger.setDOMBreakpoint"))
            return null;
        return target;
    }
};

WI.DOMDebuggerManager.Event = {
    DOMBreakpointAdded: "dom-debugger-manager-dom-breakpoint-added",
    DOMBreakpointRemoved: "dom-debugger-manager-dom-breakpoint-removed",
    EventBreakpointAdded: "dom-debugger-manager-event-breakpoint-added",
    EventBreakpointRemoved: "dom-debugger-manager-event-breakpoint-removed",
    URLBreakpointAdded: "dom-debugger-manager-url-breakpoint-added",
    URLBreakpointRemoved: "dom-debugger-manager-url-breakpoint-removed",
};
