/*
 * Copyright (C) 2013 Apple Inc. All rights reserved.
 * Copyright (C) 2015 Tobias Reiss <tobi+webkit@basecode.de>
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

WI.ConsoleManager = class ConsoleManager extends WI.Object
{
    constructor()
    {
        super();

        this._warningCount = 0;
        this._errorCount = 0;
        this._issues = [];

        this._lastMessageLevelForTarget = new WeakMap;
        this._pendingPropagatedClearCountForTarget = new WeakMap;
        this._clearMessagesRequested = false;
        this._legacyPendingMainFrameNavigationClear = false;
        this._remoteObjectsToRelease = null;

        // Images of `console.screenshot()` messages that arrive apart from them, in either order.
        this._screenshotMessageForIdentifier = new Map;
        this._screenshotImageForIdentifier = new Map;

        this._customLoggingChannels = [];

        this._snippets = new Set;
        this._restoringSnippets = false;

        this._failedSourceMapConsoleMessages = new Set;

        WI.settings.consoleClearAPIEnabled.addEventListener(WI.Setting.Event.Changed, this._handleConsoleClearAPIEnabledSettingChanged, this);

        WI.ConsoleSnippet.addEventListener(WI.SourceCode.Event.ContentDidChange, this._handleSnippetContentChanged, this);

        WI.Frame.addEventListener(WI.Frame.Event.MainResourceDidChange, this._mainResourceDidChange, this);

        WI.Target.registerInitializationPromise((async () => {
            let serializedSnippets = await WI.objectStores.consoleSnippets.getAll();

            this._restoringSnippets = true;
            for (let serializedSnippet of serializedSnippets) {
                let snippet = WI.ConsoleSnippet.fromJSON(serializedSnippet);

                const key = null;
                WI.objectStores.consoleSnippets.associateObject(snippet, key, serializedSnippet);

                this.addSnippet(snippet);
            }
            this._restoringSnippets = false;
        })());
    }

    // Static

    static supportsLogChannels(target)
    {
        return (target || InspectorBackend).hasCommand("Console.setLoggingChannelLevel");
    }

    static issueMatchSourceCode(issue, sourceCode)
    {
        if (sourceCode instanceof WI.SourceMapResource)
            return issue.sourceCodeLocation && issue.sourceCodeLocation.displaySourceCode === sourceCode;
        if (sourceCode instanceof WI.Resource)
            return issue.url === sourceCode.url && (!issue.sourceCodeLocation || issue.sourceCodeLocation.sourceCode === sourceCode);
        if (sourceCode instanceof WI.Script)
            return issue.sourceCodeLocation && issue.sourceCodeLocation.sourceCode === sourceCode;
        return false;
    }

    // Target

    initializeTarget(target)
    {
        if (!target.hasDomain("Console"))
            return;

        // Intentionally defer ConsoleAgent initialization to the end. We do this so that any
        // previous initialization messages will have their responses arrive before a stream
        // of console message added events come in after enabling Console.
        // See WI.Target.prototype.initialize.

        this._setConsoleClearAPIEnabled(target);

        if (WI.ConsoleManager.supportsLogChannels(target)) {
            for (let channel of this._customLoggingChannels)
                target.ConsoleAgent.setLoggingChannelLevel(channel.source, channel.level);
        }
    }

    // Public

    get warningCount() { return this._warningCount; }
    get errorCount() { return this._errorCount; }
    get snippets() { return this._snippets; }
    get customLoggingChannels() { return this._customLoggingChannels; }
    get failedSourceMapConsoleMessages() { return this._failedSourceMapConsoleMessages; }

    issuesForSourceCode(sourceCode)
    {
        var issues = [];

        for (var i = 0; i < this._issues.length; ++i) {
            var issue = this._issues[i];
            if (WI.ConsoleManager.issueMatchSourceCode(issue, sourceCode))
                issues.push(issue);
        }

        return issues;
    }

    releaseRemoteObjectWithConsoleClear(remoteObject)
    {
        if (!this._remoteObjectsToRelease)
            this._remoteObjectsToRelease = new Set;
        this._remoteObjectsToRelease.add(remoteObject);
    }

    addSnippet(snippet)
    {
        console.assert(snippet instanceof WI.ConsoleSnippet, snippet);
        console.assert(!this._snippets.has(snippet), snippet);
        console.assert(!this._snippets.some((existingSnippet) => snippet.contentIdentifier === existingSnippet.contentIdentifier), snippet);

        this._snippets.add(snippet);

        if (!this._restoringSnippets)
            WI.objectStores.consoleSnippets.putObject(snippet);

        this.dispatchEventToListeners(WI.ConsoleManager.Event.SnippetAdded, {snippet});
    }

    removeSnippet(snippet)
    {
        console.assert(snippet instanceof WI.ConsoleSnippet, snippet);
        console.assert(this._snippets.has(snippet), snippet);

        this._snippets.delete(snippet);

        if (!this._restoringSnippets)
            WI.objectStores.consoleSnippets.deleteObject(snippet);

        this.dispatchEventToListeners(WI.ConsoleManager.Event.SnippetRemoved, {snippet});
    }

    // ConsoleObserver

    messageWasAdded(target, source, level, text, type, url, line, column, repeatCount, parameters, stackTrace, requestId, timestamp, screenshotId)
    {
        if (parameters)
            parameters = parameters.map((x) => WI.RemoteObject.fromPayload(x, target));

        // COMPATIBILITY (macOS 13.0, iOS 16.0): `stackTrace` was an array of `Console.CallFrame`.
        if (Array.isArray(stackTrace))
            stackTrace = {callFrames: stackTrace};

        if (stackTrace)
            stackTrace = WI.StackTrace.fromPayload(target, stackTrace, {deliveredOnTarget: true});

        let request = requestId ? WI.networkManager.resourceForConsoleMessage(requestId) : null;
        let message = new WI.ConsoleMessage(target, source, level, text, type, url, line, column, repeatCount, parameters, stackTrace, request, timestamp, screenshotId);

        if (message.screenshotId) {
            this._screenshotMessageForIdentifier.set(message.screenshotId, message);
            if (this._screenshotImageForIdentifier.has(message.screenshotId))
                message.screenshotWasCaptured(this._screenshotImageForIdentifier.get(message.screenshotId));
        }

        this._incrementMessageLevelCount(target, message.level, message.repeatCount);

        this.dispatchEventToListeners(WI.ConsoleManager.Event.MessageAdded, {message});

        if (message.level === WI.ConsoleMessage.MessageLevel.Warning || message.level === WI.ConsoleMessage.MessageLevel.Error) {
            this._addIssue(message);

            this._collectFailedSourceMapConsoleMessage(message);
        }
    }

    screenshotWasCaptured(screenshotId, imageData)
    {
        // The image is kept in case its message arrives later, or again.
        this._screenshotImageForIdentifier.set(screenshotId, imageData);

        let message = this._screenshotMessageForIdentifier.get(screenshotId);
        if (!message)
            return;

        let previousLevel = message.level;
        message.screenshotWasCaptured(imageData);

        // A failure makes the message an error after `messageWasAdded` counted it.
        if (message.level !== previousLevel) {
            this._errorCount += message.repeatCount;
            this.dispatchEventToListeners(WI.ConsoleManager.Event.MessageLevelChanged, {message});
            this._addIssue(message);
        }
    }

    messagesCleared(target, reason)
    {
        // The log was already cleared when the `console.clear()` that caused this arrived. Clearing it
        // again would also remove any message logged since then.
        if (reason === WI.ConsoleManager.ClearReason.Frontend && this._pendingPropagatedClearCountForTarget.get(target))
            return;

        if (this._remoteObjectsToRelease) {
            for (let remoteObject of this._remoteObjectsToRelease)
                remoteObject.release();
            this._remoteObjectsToRelease = null;
        }

        WI.ConsoleCommandResultMessage.clearMaximumSavedResultIndex();
        WI.javaScriptRuntimeCompletionProvider.clearCachedPropertyNames();

        // COMPATIBILITY (iOS 16.4, macOS 13.3): `Console.messagesCleared` did not have a `reason` parameter yet.
        if (!reason) {
            if (this._clearMessagesRequested) {
                // Frontend requested "clear console" and Backend successfully completed the request.
                this._clearMessagesRequested = false;
                this._clearMessages(WI.ConsoleManager.ClearReason.Frontend);
                return;
            }

            // Received an unrequested clear console event.
            // This could be for a navigation or other reasons (like console.clear()).
            // If this was a reload, we may not want to dispatch WI.ConsoleManager.Event.Cleared.
            // To detect if this is a reload we wait a turn and check if there was a main resource change reload.
            setTimeout(this._delayedMessagesCleared.bind(this), 0);

            return;
        }

        switch (reason) {
        case WI.ConsoleManager.ClearReason.Frontend:
            // COMPATIBILITY (macOS 14.4, iOS 17.4): `Console.ClearReason.Frontend` did not exist yet.
            // COMPATIBILITY (macOS 14.4, iOS 17.4): `Console.setConsoleClearAPIEnabled` did not exist yet.
            console.assert(InspectorBackend.hasCommand("Console.setConsoleClearAPIEnabled"));
            this._clearMessages(reason);
            return;

        case WI.ConsoleManager.ClearReason.ConsoleAPI:
            console.assert(WI.settings.consoleClearAPIEnabled.value);
            this._clearMessages(reason);
            this._clearMessagesForOtherTargets(target);
            return;

        case WI.ConsoleManager.ClearReason.MainFrameNavigation:
            if (WI.settings.clearLogOnNavigate.value)
                this._clearMessages(reason);

            return;
        }

        console.assert(false, reason);
    }

    messageRepeatCountUpdated(target, count, timestamp)
    {
        this._incrementMessageLevelCount(target, this._lastMessageLevelForTarget.get(target), 1);

        this.dispatchEventToListeners(WI.ConsoleManager.Event.PreviousMessageRepeatCountUpdated, {target, count, timestamp});
    }

    requestClearMessages()
    {
        this._clearMessagesRequested = true;

        for (let target of WI.targets) {
            if (target.hasDomain("Console"))
                target.ConsoleAgent.clearMessages();
        }
    }

    initializeLogChannels(target)
    {
        console.assert(target.hasDomain("Console"));

        if (!WI.ConsoleManager.supportsLogChannels(target))
            return;

        if (this._customLoggingChannels.length)
            return;

        target.ConsoleAgent.getLoggingChannels((error, channels) => {
            if (error)
                return;

            this._customLoggingChannels = channels.map(WI.LoggingChannel.fromPayload);
        });
    }

    // Private

    _clearMessagesForOtherTargets(target)
    {
        for (let otherTarget of WI.targets) {
            if (otherTarget === target)
                continue;

            // COMPATIBILITY (macOS 14.4, iOS 17.4): `Console.clearMessages` reported `Console.ClearReason.ConsoleAPI`
            // instead of `Console.ClearReason.Frontend`, so its `Console.messagesCleared` would look like another
            // `console.clear()` and clear every target again, endlessly.
            if (!otherTarget.hasCommand("Console.setConsoleClearAPIEnabled"))
                continue;

            // The backend sends `Console.messagesCleared` before replying, so the count is still nonzero when it arrives.
            this._pendingPropagatedClearCountForTarget.set(otherTarget, (this._pendingPropagatedClearCountForTarget.get(otherTarget) || 0) + 1);
            otherTarget.ConsoleAgent.clearMessages(() => {
                this._pendingPropagatedClearCountForTarget.set(otherTarget, this._pendingPropagatedClearCountForTarget.get(otherTarget) - 1);
            });
        }
    }

    _incrementMessageLevelCount(target, level, count)
    {
        switch (level) {
        case WI.ConsoleMessage.MessageLevel.Warning:
            this._warningCount += count;
            break;
        case WI.ConsoleMessage.MessageLevel.Error:
            this._errorCount += count;
            break;
        }

        this._lastMessageLevelForTarget.set(target, level);
    }

    _addIssue(message)
    {
        let issue = new WI.IssueMessage(message);
        this._issues.push(issue);

        this.dispatchEventToListeners(WI.ConsoleManager.Event.IssueAdded, {issue});
    }

    _clearMessages(reason)
    {
        this._warningCount = 0;
        this._errorCount = 0;
        this._issues = [];

        this._lastMessageLevelForTarget = new WeakMap;
        this._screenshotMessageForIdentifier.clear();
        this._screenshotImageForIdentifier.clear();

        this.dispatchEventToListeners(WI.ConsoleManager.Event.Cleared, { reason });
    }

    _setConsoleClearAPIEnabled(target)
    {
        // COMPATIBILITY (macOS 14.4, iOS 17.4): `Console.setConsoleClearAPIEnabled` did not exist yet.
        if (target.hasCommand("Console.setConsoleClearAPIEnabled"))
            target.ConsoleAgent.setConsoleClearAPIEnabled(WI.settings.consoleClearAPIEnabled.value);
    }
    
    _collectFailedSourceMapConsoleMessage(message)
    {
        if (!WI.settings.experimentalGroupSourceMapErrors.value)
            return;
    
        if (message.source !== WI.ConsoleMessage.MessageSource.Network && message.level !== WI.ConsoleMessage.MessageLevel.Error)
            return;
    
        if (WI.networkManager.isSourceMapURL(message.url))
            this._failedSourceMapConsoleMessages.add(message);
    }

    _delayedMessagesCleared()
    {
        let reason = WI.ConsoleManager.ClearReason.ConsoleAPI;
        if (this._legacyPendingMainFrameNavigationClear) {
            this._legacyPendingMainFrameNavigationClear = false;
            reason = WI.ConsoleManager.ClearReason.MainFrameNavigation;

            if (!WI.settings.clearLogOnNavigate.value)
                return;
        }

        this._clearMessages(reason);
    }

    _handleConsoleClearAPIEnabledSettingChanged(event)
    {
        for (let target of WI.targets)
            this._setConsoleClearAPIEnabled(target);
    }

    _handleSnippetContentChanged(event)
    {
        let snippet = event.target;

        console.assert(this._snippets.has(snippet), snippet);

        WI.objectStores.consoleSnippets.putObject(snippet);
    }

    _mainResourceDidChange(event)
    {
        console.assert(event.target instanceof WI.Frame);

        if (!event.target.isMainFrame())
            return;

        // COMPATIBILITY (iOS 16.4, macOS 13.3): `Console.messagesCleared` did not have a `reason` parameter yet.
        if (!InspectorBackend.hasEvent("Console.messagesCleared", "reason"))
            this._legacyPendingMainFrameNavigationClear = true;

        let timestamp = Date.now();
        let wasReloaded = event.data.oldMainResource && event.data.oldMainResource.url === event.target.mainResource.url;
        this.dispatchEventToListeners(WI.ConsoleManager.Event.SessionStarted, {timestamp, wasReloaded});

        WI.ConsoleCommandResultMessage.clearMaximumSavedResultIndex();
    }
};

WI.ConsoleManager.Event = {
    SessionStarted: "console-manager-session-was-started",
    Cleared: "console-manager-cleared",
    MessageAdded: "console-manager-message-added",
    MessageLevelChanged: "console-manager-message-level-changed",
    IssueAdded: "console-manager-issue-added",
    PreviousMessageRepeatCountUpdated: "console-manager-previous-message-repeat-count-updated",
    SnippetAdded: "console-manager-snippet-added",
    SnippetRemoved: "console-manager-snippet-removed",
};

WI.ConsoleManager.ClearReason = {
    ConsoleAPI: "console-api",
    Frontend: "frontend",
    MainFrameNavigation: "main-frame-navigation",
}
