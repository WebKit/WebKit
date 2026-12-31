/*
 * Copyright (C) 2013, 2015 Apple Inc. All rights reserved.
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

// FIXME: <https://webkit.org/b/143545> Web Inspector: LogContentView should use higher level objects

WI.LogContentView = class LogContentView extends WI.ContentView
{
    constructor(representedObject)
    {
        super(representedObject);

        this._nestingLevel = 0;
        this._selectedMessages = [];
        this._immediatelyHiddenMessages = new Set;

        // FIXME: Try to use a marker, instead of a list of messages that get re-added.
        this._startedProvisionalLoad = false;
        this._provisionalMessages = [];

        this.element.classList.add("log");

        this.messagesElement = document.createElement("div");
        this.messagesElement.classList.add("console-messages");
        this.messagesElement.tabIndex = 0;
        this.messagesElement.setAttribute("role", "log");
        this.messagesElement.addEventListener("mousedown", this._mousedown.bind(this));
        this.messagesElement.addEventListener("keydown", this._keyDown.bind(this));
        this.messagesElement.addEventListener("keypress", this._keyPress.bind(this));
        this.messagesElement.addEventListener("dragstart", this._ondragstart.bind(this), true);
        this.messagesElement.addEventListener("dragover", this._handleDragOver.bind(this));
        this.messagesElement.addEventListener("drop", this._handleDrop.bind(this));
        this.element.appendChild(this.messagesElement);

        this.prompt = WI.quickConsole.prompt;

        this._keyboardShortcutCommandA = new WI.KeyboardShortcut(WI.KeyboardShortcut.Modifier.CommandOrControl, "A");
        this._keyboardShortcutEsc = new WI.KeyboardShortcut(null, WI.KeyboardShortcut.Key.Escape);

        this._logViewController = new WI.JavaScriptLogViewController(this.messagesElement, this.messagesElement, this.prompt, this, "console-prompt-history");
        this._lastMessageView = null;

        this._findBanner = new WI.FindBanner(this, {alwaysShowing: true, className: "console"});
        this._findBanner.visibilityPriority = WI.NavigationItem.VisibilityPriority.High;
        this._findBanner.targetElement = this.element;

        this._currentSearchQuery = "";
        this._searchMatches = [];
        this._selectedSearchMatch = null;
        this._selectedSearchMatchIsValid = false;

        this._otherFiltersNavigationItem = new WI.NavigationItem("console-other-filters-button", "button");
        this._otherFiltersNavigationItem.tooltip = WI.UIString("Other filter options\u2026");
        this._otherFiltersNavigationItem.visibilityPriority = WI.NavigationItem.VisibilityPriority.High;
        WI.addMouseDownContextMenuHandlers(this._otherFiltersNavigationItem.element, this._handleOtherFiltersNavigationItemContextMenu.bind(this));
        this._updateOtherFiltersNavigationItemState();
        this._otherFiltersNavigationItem.element.appendChild(WI.ImageUtilities.useSVGSymbol("Images/Filter.svg", "glyph"));

        // COMPATIBILITY (iOS 13): `Runtime.evaluate` did not have a `emulateUserGesture` parameter yet.
        if (WI.sharedApp.isWebDebuggable() && InspectorBackend.hasCommand("Runtime.evaluate", "emulateUserGesture")) {
            this._emulateUserGestureNavigationItem = new WI.CheckboxNavigationItem("emulate-in-user-gesture", WI.UIString("Emulate User Gesture", "Emulate User Gesture @ Console", "Checkbox shown in the Console to cause future evaluations as though they are in response to user interaction."), WI.settings.emulateInUserGesture.value);
            this._emulateUserGestureNavigationItem.tooltip = WI.UIString("Run console commands as if inside a user gesture");
            this._emulateUserGestureNavigationItem.addEventListener(WI.CheckboxNavigationItem.Event.CheckedDidChange, function(event) {
                WI.settings.emulateInUserGesture.value = !WI.settings.emulateInUserGesture.value;
            }, this);
            WI.settings.emulateInUserGesture.addEventListener(WI.Setting.Event.Changed, this._handleEmulateInUserGestureSettingChanged, this);

            this._emulateUserGestureNavigationItemGroup = new WI.GroupNavigationItem([this._emulateUserGestureNavigationItem, new WI.DividerNavigationItem]);
        }

        let scopeBarItems = [
            new WI.ScopeBarItem(WI.LogContentView.Scopes.All, WI.UIString("All"), {exclusive: true}),
            new WI.ScopeBarItem(WI.LogContentView.Scopes.Evaluations, WI.UIString("Evaluations"), {className: "evaluations"}),
            new WI.ScopeBarItem(WI.LogContentView.Scopes.Errors, WI.UIString("Errors"), {className: "errors"}),
            new WI.ScopeBarItem(WI.LogContentView.Scopes.Warnings, WI.UIString("Warnings"), {className: "warnings"}),
            new WI.ScopeBarItem(WI.LogContentView.Scopes.Logs, WI.UIString("Logs"), {className: "logs"}),
            new WI.ScopeBarItem(WI.LogContentView.Scopes.Infos, WI.UIString("Infos"), {className: "infos"}),
            new WI.ScopeBarItem(WI.LogContentView.Scopes.Debugs, WI.UIString("Debugs"), {className: "debugs"}),
        ];
        this._scopeBar = new WI.ScopeBar("log-scope-bar", scopeBarItems, scopeBarItems[0]);
        this._scopeBar.visibilityPriority = WI.NavigationItem.VisibilityPriority.Low;
        this._scopeBar.addEventListener(WI.ScopeBar.Event.SelectionChanged, this._scopeBarSelectionDidChange, this);

        this._scopesWithMessages = new Set;
        this._showOrHideConditionallyVisibleScopeBarItemsAsNeeded();

        this._hasNonDefaultLogChannelMessage = false;

        if (WI.ConsoleManager.supportsLogChannels()) {
            let messageChannelBarItems = [
                new WI.ScopeBarItem(WI.LogContentView.Scopes.AllChannels, WI.UIString("All Sources")),
                new WI.ScopeBarItem(WI.LogContentView.Scopes.Media, WI.UIString("Media"), {className: "media"}),
                new WI.ScopeBarItem(WI.LogContentView.Scopes.MediaSource, WI.UIString("MediaSource"), {className: "mediasource"}),
                new WI.ScopeBarItem(WI.LogContentView.Scopes.WebRTC, WI.UIString("WebRTC"), {className: "webrtc"}),
            ];

            const shouldGroupNonExclusiveItems = true;
            this._messageSourceBar = new WI.ScopeBar("message-channel-scope-bar", messageChannelBarItems, messageChannelBarItems[0], shouldGroupNonExclusiveItems);
            this._messageSourceBar.addEventListener(WI.ScopeBar.Event.SelectionChanged, this._messageSourceBarSelectionDidChange, this);
        }

        const consoleSnippetsImage = ""; // This is set in CSS to have dark mode support.
        this._consoleSnippetsNavigationItem = new WI.ButtonNavigationItem("console-snippets", WI.UIString("Run Console Snippet\u2026"), consoleSnippetsImage);
        this._consoleSnippetsNavigationItem.buttonStyle = WI.ButtonNavigationItem.Style.Image;
        this._consoleSnippetsNavigationItem.imageType = WI.ButtonNavigationItem.ImageType.IMG;
        WI.addMouseDownContextMenuHandlers(this._consoleSnippetsNavigationItem.element, this._handleSnippetsNavigationItemContextMenu.bind(this));

        this._garbageCollectNavigationItem = new WI.ButtonNavigationItem("garbage-collect", WI.UIString("Collect garbage"), "Images/NavigationItemGarbageCollect.svg", 16, 16);
        this._garbageCollectNavigationItem.addEventListener(WI.ButtonNavigationItem.Event.Clicked, this._garbageCollect, this);

        this._clearLogNavigationItem = new WI.ButtonNavigationItem("clear-log", WI.UIString("Clear log (%s or %s)").format(WI.clearKeyboardShortcut.displayName, this._logViewController.messagesAlternateClearKeyboardShortcut.displayName), "Images/NavigationItemTrash.svg", 15, 15);
        this._clearLogNavigationItem.visibilityPriority = WI.NavigationItem.VisibilityPriority.High;
        this._clearLogNavigationItem.addEventListener(WI.ButtonNavigationItem.Event.Clicked, this._clearLog, this);

        this._showConsoleTabNavigationItem = new WI.ButtonNavigationItem("show-tab", WI.UIString("Show Console Tab"), "Images/SplitToggleUp.svg", 16, 16);
        this._showConsoleTabNavigationItem.visibilityPriority = WI.NavigationItem.VisibilityPriority.High;
        this._showConsoleTabNavigationItem.addEventListener(WI.ButtonNavigationItem.Event.Clicked, this._showConsoleTab, this);

        this.messagesElement.addEventListener("contextmenu", this._handleContextMenuEvent.bind(this), false);

        WI.consoleManager.addEventListener(WI.ConsoleManager.Event.SessionStarted, this._sessionStarted, this);
        WI.consoleManager.addEventListener(WI.ConsoleManager.Event.MessageAdded, this._messageAdded, this);
        WI.consoleManager.addEventListener(WI.ConsoleManager.Event.MessageLevelChanged, this._messageLevelChanged, this);
        WI.consoleManager.addEventListener(WI.ConsoleManager.Event.PreviousMessageRepeatCountUpdated, this._previousMessageRepeatCountUpdated, this);
        WI.consoleManager.addEventListener(WI.ConsoleManager.Event.Cleared, this._logCleared, this);

        WI.Frame.addEventListener(WI.Frame.Event.ProvisionalLoadStarted, this._provisionalLoadStarted, this);
        WI.Frame.addEventListener(WI.Frame.Event.ProvisionalLoadCleared, this._provisionalLoadCleared, this);

        WI.settings.clearLogOnNavigate.addEventListener(WI.Setting.Event.Changed, this._handleClearLogOnNavigateSettingChanged, this);

        this._cachedOrderedMessageElements = null;
        this._topLevelItems = [];

        this._virtualizedGroupForElement = new Map;
        this._virtualizedItemForElement = new Map;
        this._virtualizedSpacersForSessionElement = new Map;
        this._virtualizedItemsShouldAttach = true;
        this._virtualizedItemsDirty = false;
        this._virtualizedScrollTop = NaN;

        this._updateVirtualizedElementsDebouncer = new Debouncer(() => {
            this._updateVirtualizedElements(false);
        });
        WI.settings.experimentalConsoleVirtualization.addEventListener(WI.Setting.Event.Changed, function(event) {
            this._updateVirtualizedElementsDebouncer.delayForFrame();
        }, this);
        this.messagesElement.addEventListener(WI.View.Event.ContentResized, (event) => {
            if (this.messagesElement.contains(event.target))
                this._updateVirtualizedElementsDebouncer.delayForFrame();
        });
        this._handleSelectionChange = (event) => {
            this._updateVirtualizedElementsDebouncer.delayForFrame();
        };

        let updateVirtualizedElementsThrottler = new Throttler(() => {
            this._updateVirtualizedElements(true);
        }, 1000 / 16);
        this.messagesElement.addEventListener("scroll", function(event) {
            updateVirtualizedElementsThrottler.fire();
        });

        this._cachedScrollTop = 0;
    }

    // Public

    get navigationItems()
    {
        let navigationItems = [
            this._findBanner,
            this._scopeBar,
        ];

        if (this._hasNonDefaultLogChannelMessage && this._messageSourceBar)
            navigationItems.push(new WI.DividerNavigationItem, this._messageSourceBar);

        navigationItems.push(this._otherFiltersNavigationItem, new WI.FlexibleSpaceNavigationItem);

        if (this._emulateUserGestureNavigationItemGroup)
            navigationItems.push(this._emulateUserGestureNavigationItemGroup);

        navigationItems.push(this._consoleSnippetsNavigationItem);

        if (InspectorBackend.hasCommand("Heap.gc"))
            navigationItems.push(this._garbageCollectNavigationItem);

        navigationItems.push(this._clearLogNavigationItem);

        if (WI.isShowingSplitConsole())
            navigationItems.push(new WI.DividerNavigationItem, this._showConsoleTabNavigationItem);

        return navigationItems;
    }

    get scopeBar()
    {
        return this._scopeBar;
    }

    get logViewController()
    {
        return this._logViewController;
    }

    get scrollableElements()
    {
        return [this.messagesElement];
    }

    get shouldKeepElementsScrolledToBottom()
    {
        return true;
    }

    attached()
    {
        super.attached();

        if (this._cachedScrollTop && !this.messagesElement.scrollTop)
            this.messagesElement.scrollTop = this._cachedScrollTop;

        this._logViewController.renderPendingMessages();

        this._updateVirtualizedElementsDebouncer.delayForFrame();

        WI.ConsoleGroup.addEventListener(WI.ConsoleGroup.Event.DisclosureChanged, this._handleVirtualizedElementChanged, this);
        WI.ConsoleMessageView.addEventListener(WI.ConsoleMessageView.Event.ImageLoaded, this._handleVirtualizedElementChanged, this);
        WI.ConsoleMessageView.addEventListener(WI.ConsoleMessageView.Event.ImageFailed, this._handleVirtualizedElementChanged, this);
        WI.ConsoleMessageView.addEventListener(WI.ConsoleMessageView.Event.LocationChanged, this._handleVirtualizedElementChanged, this);
        WI.ConsoleMessageView.addEventListener(WI.ConsoleMessageView.Event.DisclosureChanged, this._handleVirtualizedElementChanged, this);
        WI.ErrorObjectView.addEventListener(WI.ErrorObjectView.Event.DisclosureChanged, this._handleVirtualizedElementChanged, this);
        WI.ErrorObjectView.addEventListener(WI.ErrorObjectView.Event.StackChanged, this._handleVirtualizedElementChanged, this);
        WI.ObjectTreeView.addEventListener(WI.ObjectTreeView.Event.DisclosureChanged, this._handleVirtualizedElementChanged, this);
        WI.ObjectTreeView.addEventListener(WI.ObjectTreeView.Event.Updated, this._handleVirtualizedElementChanged, this);
        WI.TreeOutline.addEventListener(WI.TreeOutline.Event.ElementAdded, this._handleVirtualizedElementChanged, this);
        WI.TreeOutline.addEventListener(WI.TreeOutline.Event.ElementDidChange, this._handleVirtualizedElementChanged, this);
        WI.TreeOutline.addEventListener(WI.TreeOutline.Event.ElementRemoved, this._handleVirtualizedElementChanged, this);
        WI.TreeOutline.addEventListener(WI.TreeOutline.Event.ElementRevealed, this._handleVirtualizedElementChanged, this);
        WI.TreeOutline.addEventListener(WI.TreeOutline.Event.ElementDisclosureDidChanged, this._handleVirtualizedElementChanged, this);
        WI.TreeOutline.addEventListener(WI.TreeOutline.Event.ElementVisibilityDidChange, this._handleVirtualizedElementChanged, this);
        document.addEventListener("selectionchange", this._handleSelectionChange);
    }

    detached()
    {
        WI.ConsoleGroup.removeEventListener(WI.ConsoleGroup.Event.DisclosureChanged, this._handleVirtualizedElementChanged, this);
        WI.ConsoleMessageView.removeEventListener(WI.ConsoleMessageView.Event.ImageLoaded, this._handleVirtualizedElementChanged, this);
        WI.ConsoleMessageView.removeEventListener(WI.ConsoleMessageView.Event.ImageFailed, this._handleVirtualizedElementChanged, this);
        WI.ConsoleMessageView.removeEventListener(WI.ConsoleMessageView.Event.LocationChanged, this._handleVirtualizedElementChanged, this);
        WI.ConsoleMessageView.removeEventListener(WI.ConsoleMessageView.Event.DisclosureChanged, this._handleVirtualizedElementChanged, this);
        WI.ErrorObjectView.removeEventListener(WI.ErrorObjectView.Event.DisclosureChanged, this._handleVirtualizedElementChanged, this);
        WI.ErrorObjectView.removeEventListener(WI.ErrorObjectView.Event.StackChanged, this._handleVirtualizedElementChanged, this);
        WI.ObjectTreeView.removeEventListener(WI.ObjectTreeView.Event.DisclosureChanged, this._handleVirtualizedElementChanged, this);
        WI.ObjectTreeView.removeEventListener(WI.ObjectTreeView.Event.Updated, this._handleVirtualizedElementChanged, this);
        WI.TreeOutline.removeEventListener(WI.TreeOutline.Event.ElementAdded, this._handleVirtualizedElementChanged, this);
        WI.TreeOutline.removeEventListener(WI.TreeOutline.Event.ElementDidChange, this._handleVirtualizedElementChanged, this);
        WI.TreeOutline.removeEventListener(WI.TreeOutline.Event.ElementRemoved, this._handleVirtualizedElementChanged, this);
        WI.TreeOutline.removeEventListener(WI.TreeOutline.Event.ElementRevealed, this._handleVirtualizedElementChanged, this);
        WI.TreeOutline.removeEventListener(WI.TreeOutline.Event.ElementDisclosureDidChanged, this._handleVirtualizedElementChanged, this);
        WI.TreeOutline.removeEventListener(WI.TreeOutline.Event.ElementVisibilityDidChange, this._handleVirtualizedElementChanged, this);
        document.removeEventListener("selectionchange", this._handleSelectionChange);

        this._cachedScrollTop = this.messagesElement.scrollTop;

        this._updateVirtualizedElementsDebouncer.cancel();

        super.detached();
    }

    sizeDidChange()
    {
        super.sizeDidChange();

        this._virtualizedItemsDirty = true;
        this._updateVirtualizedElementsDebouncer.delayForFrame();
    }

    closed()
    {
        // While it may be possible to get here, this is a singleton ContentView instance
        // that is often re-inserted back into different ContentBrowsers, so we shouldn't
        // remove the event listeners. The singleton will never go away anyways.
        console.assert(this === WI.consoleContentView);

        super.closed();
    }

    didAppendConsoleMessageView(messageView)
    {
        console.assert(messageView instanceof WI.ConsoleMessageView || messageView instanceof WI.ConsoleCommandView);

        // Nest the message.
        var type = messageView instanceof WI.ConsoleCommandView ? null : messageView.message.type;
        if (this._nestingLevel && type !== WI.ConsoleMessage.MessageType.EndGroup) {
            var x = 16 * this._nestingLevel;
            var messageElement = messageView.element;
            messageElement.style.left = x + "px";
            messageElement.style.width = "calc(100% - " + x + "px)";
        }

        // Update the nesting level.
        switch (type) {
        case WI.ConsoleMessage.MessageType.StartGroup:
        case WI.ConsoleMessage.MessageType.StartGroupCollapsed:
            ++this._nestingLevel;
            break;
        case WI.ConsoleMessage.MessageType.EndGroup:
            if (this._nestingLevel > 0)
                --this._nestingLevel;
            return;
        }

        let addedMessageElements = this._registerMessageElement(messageView.element);

        function clearFocusableChildren() {
            for (let focusableElement of messageView.element.querySelectorAll("[tabindex]"))
                focusableElement.removeAttribute("tabindex");
        }
        clearFocusableChildren();

        // Some results don't populate until further backend dispatches occur (like the DOM tree).
        // We want to remove focusable children after those pending dispatches too.
        let activeCallFrame = WI.runtimeManager.useActiveCallFrame ? WI.debuggerManager.activeCallFrame : null;
        let target = messageView.message?.target || activeCallFrame?.target || WI.runtimeManager.activeExecutionContext.target;
        target.connection.runAfterPendingDispatches(clearFocusableChildren);

        if (!this._scopeBar.item(WI.LogContentView.Scopes.All).selected) {
            if (messageView instanceof WI.ConsoleCommandView || messageView.message instanceof WI.ConsoleCommandResultMessage)
                this._scopeBar.item(WI.LogContentView.Scopes.Evaluations).toggle(true, {extendSelection: true});
        }

        this._filterMessageElements(addedMessageElements);

        if (this._isMessageFilteredOut(messageView.element)) {
            this._immediatelyHiddenMessages.add(messageView);
            this._updateHiddenMessagesBanner();
        }

        this._lastMessageView = messageView;

        this._updateVirtualizedElementsDebouncer.delayForFrame();
    }

    get supportsSearch() { return true; }
    get numberOfSearchResults() { return this.hasPerformedSearch ? this._searchMatches.length : null; }
    get hasPerformedSearch() { return this._currentSearchQuery !== ""; }

    get supportsCustomFindBanner()
    {
        return true;
    }

    showCustomFindBanner()
    {
        if (!this.isAttached)
            return;

        this._findBanner.focus();
    }

    get supportsSave()
    {
        if (!this.isAttached)
            return false;

        if (WI.isShowingSplitConsole())
            return false;

        return true;
    }

    get saveMode()
    {
        return WI.FileUtilities.SaveMode.SingleFile;
    }

    get saveData()
    {
        return {
            content: this._formatMessagesAsData(false),
            suggestedName: WI.UIString("Console") + ".txt",
            forceSaveAs: true,
        };
    }

    handleCopyEvent(event)
    {
        if (!this._selectedMessages.length)
            return;

        event.clipboardData.setData("text/plain", this._formatMessagesAsData(true));
        event.stopPropagation();
        event.preventDefault();
    }

    handleClearShortcut(event)
    {
        this._logViewController.requestClearMessages();
    }

    handlePopulateFindShortcut()
    {
        if (!WI.updateFindString(this.searchQueryWithSelection()))
            return;

        this._findBanner.searchQuery = WI.findString;

        this.performSearch(this._findBanner.searchQuery);
    }

    handleFindNextShortcut()
    {
        this.highlightNextSearchMatch();
    }

    handleFindPreviousShortcut()
    {
        this.highlightPreviousSearchMatch();
    }

    findBannerRevealPreviousResult()
    {
        this.highlightPreviousSearchMatch();
    }

    highlightPreviousSearchMatch()
    {
        if (!this.hasPerformedSearch || (!this._findBanner.showing && this._findBanner.searchQuery !== WI.findString)) {
            this._findBanner.searchQuery = WI.findString;

            this.performSearch(this._findBanner.searchQuery);
        }

        if (isEmptyObject(this._searchMatches))
            return;

        var index = this._selectedSearchMatch ? this._searchMatches.indexOf(this._selectedSearchMatch) : this._searchMatches.length;
        this._highlightSearchMatchAtIndex(index - 1);
    }

    findBannerRevealNextResult()
    {
        this.highlightNextSearchMatch();
    }

    highlightNextSearchMatch()
    {
        if (!this.hasPerformedSearch || (!this._findBanner.showing && this._findBanner.searchQuery !== WI.findString)) {
            this._findBanner.searchQuery = WI.findString;

            this.performSearch(this._findBanner.searchQuery);
        }

        if (isEmptyObject(this._searchMatches))
            return;

        var index = this._selectedSearchMatch ? this._searchMatches.indexOf(this._selectedSearchMatch) + 1 : 0;
        this._highlightSearchMatchAtIndex(index);
    }

    findBannerWantsToClearAndBlur(findBanner)
    {
        if (this._selectedMessages.length)
            this.messagesElement.focus();
        else
            this.prompt.focus();
    }

    // Popover delegate

    willDismissPopover(popover)
    {
        if (popover instanceof WI.InputPopover) {
            let title = popover.value?.trim();
            if (!title) {
                InspectorFrontendHost.beep();
                return;
            }

            // Do not conflict with an existing console snippet.
            if (WI.consoleManager.snippets.some((consoleSnippet) => consoleSnippet.title === title)) {
                InspectorFrontendHost.beep();
                return;
            }

            let consoleSnippet = WI.ConsoleSnippet.createDefaultWithTitle(title);
            WI.consoleManager.addSnippet(consoleSnippet);

            const cookie = null;
            WI.showRepresentedObject(consoleSnippet, cookie, {
                ignoreNetworkTab: true,
                ignoreSearchTab: true,
            });
            return;
        }

        console.assert(false, popover);
    }

    // Private

    _formatMessagesAsData(onlySelected)
    {
        if (!this._virtualizedItemsShouldAttach) {
            this._attachVirtualizedItems();
            this._virtualizedItemsShouldAttach = true;
            this._updateVirtualizedElementsDebouncer.delayForFrame();
        }

        let messageElements = this._orderedMessageElements;

        if (onlySelected)
            messageElements = messageElements.filter((message) => message.classList.contains(WI.LogContentView.SelectedStyleClassName));

        var data = "";

        let isPrefixOptional = messageElements.length <= 1 && onlySelected;
        for (let messageElement of messageElements) {
            var messageView = messageElement.__messageView || messageElement.__commandView;
            if (!messageView)
                continue;

            if (data)
                data += "\n";
            data += messageView.toClipboardString(isPrefixOptional);
        }

        return data;
    }

    _sessionStarted(event)
    {
        if (WI.settings.clearLogOnNavigate.value)
            return;

        for (let messageElement of this._orderedMessageElements) {
            if (messageElement.__messageView)
                messageElement.__messageView.clearSessionState();
        }

        const isFirstSession = false;
        const newSessionReason = event.data.wasReloaded ? WI.ConsoleSession.NewSessionReason.PageReloaded : WI.ConsoleSession.NewSessionReason.PageNavigated;
        this._logViewController.startNewSession(isFirstSession, {newSessionReason, timestamp: event.data.timestamp});

        this._clearProvisionalState();
    }

    _scopeFromMessageSource(source)
    {
        switch (source) {
        case WI.ConsoleMessage.MessageSource.Media:
            return WI.LogContentView.Scopes.Media;
        case WI.ConsoleMessage.MessageSource.WebRTC:
            return WI.LogContentView.Scopes.WebRTC;
        case WI.ConsoleMessage.MessageSource.MediaSource:
            return WI.LogContentView.Scopes.MediaSource;
        }

        return undefined;
    }

    _scopeFromMessageLevel(level)
    {
        switch (level) {
        case WI.ConsoleMessage.MessageLevel.Warning:
            return WI.LogContentView.Scopes.Warnings;
        case WI.ConsoleMessage.MessageLevel.Error:
            return WI.LogContentView.Scopes.Errors;
        case WI.ConsoleMessage.MessageLevel.Log:
            return WI.LogContentView.Scopes.Logs;
        case WI.ConsoleMessage.MessageLevel.Info:
            return WI.LogContentView.Scopes.Infos;
        case WI.ConsoleMessage.MessageLevel.Debug:
            return WI.LogContentView.Scopes.Debugs;
        }
        console.assert(false, level);

        return undefined;
    }

    _messageAdded(event)
    {
        let message = event.data.message;
        if (this._startedProvisionalLoad)
            this._provisionalMessages.push(message);

        if (!this._hasNonDefaultLogChannelMessage && WI.consoleManager.customLoggingChannels.some((channel) => channel.source === message.source)) {
            this._hasNonDefaultLogChannelMessage = true;
            this.dispatchEventToListeners(WI.ContentView.Event.NavigationItemsDidChange);
        }

        let scope = this._scopeFromMessageLevel(message.level);
        this._scopesWithMessages.add(scope);
        if (WI.LogContentView.ConditionallyVisibleScopes.has(scope))
            this._scopeBar.item(scope).hidden = false;

        this._logViewController.appendConsoleMessage(message);
    }

    _messageLevelChanged(event)
    {
        // The level filter can now show or hide the message.
        this._virtualizedItemsDirty = true;
        this._filterMessageElements(this._orderedMessageElements);
    }

    _previousMessageRepeatCountUpdated(event)
    {
        let {target, count, timestamp} = event.data;
        if (!this._logViewController.updatePreviousMessageRepeatCount(target, count, timestamp))
            return;

        this._virtualizedItemsDirty = true;
        this._updateVirtualizedElementsDebouncer.delayForFrame();

        if (this._lastMessageView) {
            if (this._isMessageVisible(this._lastMessageView.element))
                return;

            this._immediatelyHiddenMessages.add(this._lastMessageView);
        }

        this._updateHiddenMessagesBanner();
    }

    _handleContextMenuEvent(event)
    {
        if (!window.getSelection().isCollapsed) {
            // If there is a selection, we want to show our normal context menu
            // (with Copy, etc.), and not Clear Log.
            return;
        }

        // In the case that there are selected messages, only clear that selection if the right-click
        // is not on the element or descendants of the selected messages.
        if (this._selectedMessages.length && !this._selectedMessages.some(element => element.contains(event.target))) {
            this._clearMessagesSelection();
            this._mousedown(event);
        }

        // If there are no selected messages, right-clicking will not reset the current mouse state
        // meaning that when the context menu is dismissed, console messages will be selected when
        // the user moves the mouse even though no buttons are pressed.
        if (!this._selectedMessages.length)
            this._mouseup(event);

        // We don't want to show the custom menu for links in the console.
        if (event.target.closest("a"))
            return;

        let contextMenu = WI.ContextMenu.createFromEvent(event);

        contextMenu.appendSeparator();

        if (this._selectedMessages.length) {
            contextMenu.appendItem(WI.UIString("Copy Selected"), () => {
                InspectorFrontendHost.copyText(this._formatMessagesAsData(true));
            });

            if (WI.FileUtilities.canSave(WI.FileUtilities.SaveMode.SingleFile)) {
                contextMenu.appendItem(WI.UIString("Save Selected"), () => {
                    const forceSaveAs = true;
                    WI.FileUtilities.save(WI.FileUtilities.SaveMode.SingleFile, {
                        content: this._formatMessagesAsData(true),
                        suggestedName: WI.UIString("Console") + ".txt",
                    }, forceSaveAs);
                });
            }

            contextMenu.appendSeparator();
        }

        contextMenu.appendItem(WI.UIString("Clear Log"), this._clearLog.bind(this));
        contextMenu.appendSeparator();
    }

    _mousedown(event)
    {
        if (this._selectedMessages.length && (event.button !== 0 || event.ctrlKey))
            return;

        if (event.defaultPrevented) {
            // Default was prevented on the event, so this means something deeper (like a disclosure triangle)
            // handled the mouse down. In this case we want to clear the selection and don't make a new selection.
            this._clearMessagesSelection();
            return;
        }

        this._mouseDownWrapper = event.target.closest("." + WI.LogContentView.ItemWrapperStyleClassName);
        this._mouseDownShiftKey = event.shiftKey;
        this._mouseDownCommandKey = event.metaKey;
        this._mouseMoveIsRowSelection = false;

        window.addEventListener("mousemove", this);
        window.addEventListener("mouseup", this);
    }

    _targetInMessageCanBeSelected(target, message)
    {
        if (target.closest("a"))
            return false;
        return true;
    }

    _mousemove(event)
    {
        var selection = window.getSelection();
        var wrapper = event.target.closest("." + WI.LogContentView.ItemWrapperStyleClassName);

        if (!wrapper) {
            // No wrapper under the mouse, so look at the selection to try and find one.
            if (!selection.isCollapsed) {
                let focusElement = selection.focusNode;
                if (!(focusElement instanceof Element))
                    focusElement = focusElement.parentElement;
                wrapper = focusElement.closest("." + WI.LogContentView.ItemWrapperStyleClassName);
            }

            if (!wrapper) {
                selection.removeAllRanges();
                return;
            }
        }

        if (!selection.isCollapsed)
            this._clearMessagesSelection();

        if (wrapper === this._mouseDownWrapper && !this._mouseMoveIsRowSelection)
            return;

        // Don't change the selection if the mouse has moved outside of the view (e.g. for faster scrolling).
        if (!this.element.contains(event.target))
            return;

        selection.removeAllRanges();

        if (!this._mouseMoveIsRowSelection)
            this._updateMessagesSelection(this._mouseDownWrapper, this._mouseDownCommandKey, this._mouseDownShiftKey, false);

        this._updateMessagesSelection(wrapper, false, true, false);

        this._mouseMoveIsRowSelection = true;

        event.preventDefault();
        event.stopPropagation();
    }

    _mouseup(event)
    {
        window.removeEventListener("mousemove", this);
        window.removeEventListener("mouseup", this);

        var selection = window.getSelection();
        var wrapper = event.target.closest("." + WI.LogContentView.ItemWrapperStyleClassName);

        if (wrapper && (selection.isCollapsed || event.shiftKey)) {
            selection.removeAllRanges();

            if (this._targetInMessageCanBeSelected(event.target, wrapper)) {
                var sameWrapper = wrapper === this._mouseDownWrapper;
                this._updateMessagesSelection(wrapper, sameWrapper ? this._mouseDownCommandKey : false, sameWrapper ? this._mouseDownShiftKey : true, false);
            }
        } else if (!selection.isCollapsed) {
            // There is a text selection, clear the row selection.
            this._clearMessagesSelection();
        } else if (!this._mouseDownWrapper) {
            // The mouse didn't hit a console item, so clear the row selection.
            this._clearMessagesSelection();

            // Focus the prompt. Focusing the prompt needs to happen after the click to work.
            setTimeout(() => { this.prompt.focus(); }, 0);
        }

        delete this._mouseMoveIsRowSelection;
        delete this._mouseDownWrapper;
        delete this._mouseDownShiftKey;
        delete this._mouseDownCommandKey;
    }

    _ondragstart(event)
    {
        if (event.target.closest("." + WI.DOMTreeOutline.StyleClassName)) {
            event.stopPropagation();
            event.preventDefault();
        }
    }

    _handleDragOver(event)
    {
        if (event.dataTransfer.types.includes(WI.DOMTreeOutline.DOMNodeIdDragType)) {
            event.preventDefault();
            event.dataTransfer.dropEffect = "copy";
        }
    }

    _handleDrop(event)
    {
        let domNodeId = event.dataTransfer.getData(WI.DOMTreeOutline.DOMNodeIdDragType);
        if (domNodeId) {
            event.preventDefault();

            let domNode = WI.domManager.nodeForId(domNodeId);
            WI.RemoteObject.resolveNode(domNode, WI.RuntimeManager.ConsoleObjectGroup)
            .then((remoteObject) => {
                let text = domNode.nodeType() === Node.ELEMENT_NODE ? WI.UIString("Dropped Element") : WI.UIString("Dropped Node");
                WI.consoleLogViewController.appendImmediateExecutionWithResult(text, remoteObject, {addSpecialUserLogClass: true});

                this.prompt.focus();
            });
        }
    }

    handleEvent(event)
    {
        switch (event.type) {
        case "mousemove":
            this._mousemove(event);
            break;
        case "mouseup":
            this._mouseup(event);
            break;
        }
    }

    _updateMessagesSelection(message, multipleSelection, rangeSelection, shouldScrollIntoView)
    {
        console.assert(message);
        if (!message)
            return;

        var alreadySelectedMessage = this._selectedMessages.includes(message);
        if (alreadySelectedMessage && this._selectedMessages.length && multipleSelection) {
            message.classList.remove(WI.LogContentView.SelectedStyleClassName);
            this._selectedMessages.remove(message);
            return;
        }

        if (!multipleSelection && !rangeSelection)
            this._clearMessagesSelection();

        if (rangeSelection) {
            var messages = this._visibleMessageElements();

            var refIndex = this._referenceMessageForRangeSelection ? messages.indexOf(this._referenceMessageForRangeSelection) : 0;
            var targetIndex = messages.indexOf(message);

            var newRange = [Math.min(refIndex, targetIndex), Math.max(refIndex, targetIndex)];

            if (this._selectionRange && this._selectionRange[0] === newRange[0] && this._selectionRange[1] === newRange[1])
                return;

            var startIndex = this._selectionRange ? Math.min(this._selectionRange[0], newRange[0]) : newRange[0];
            var endIndex = this._selectionRange ? Math.max(this._selectionRange[1], newRange[1]) : newRange[1];

            for (var i = startIndex; i <= endIndex; ++i) {
                var messageInRange = messages[i];
                if (i >= newRange[0] && i <= newRange[1] && !messageInRange.classList.contains(WI.LogContentView.SelectedStyleClassName)) {
                    messageInRange.classList.add(WI.LogContentView.SelectedStyleClassName);
                    this._selectedMessages.push(messageInRange);
                } else if ((i < newRange[0] || i > newRange[1]) && messageInRange.classList.contains(WI.LogContentView.SelectedStyleClassName)) {
                    messageInRange.classList.remove(WI.LogContentView.SelectedStyleClassName);
                    this._selectedMessages.remove(messageInRange);
                }
            }

            this._selectionRange = newRange;
        } else {
            message.classList.add(WI.LogContentView.SelectedStyleClassName);
            this._selectedMessages.push(message);
            this._selectionRange = null;
        }

        if (!rangeSelection)
            this._referenceMessageForRangeSelection = message;

        if (shouldScrollIntoView && !alreadySelectedMessage) {
            let lastMessage = this._selectedMessages.lastValue;
            if (lastMessage)
                this._revealElement(lastMessage, true);
        }
    }

    _isMessageFilteredOut(messageElement) {

        if (messageElement.classList.contains(WI.LogContentView.FilteredOutStyleClassName))
            return true;

        if (this.hasPerformedSearch && messageElement.classList.contains(WI.LogContentView.FilteredOutBySearchStyleClassName))
            return true;

        return false;
    }

    _isMessageVisible(message)
    {
        let node = message;

        if (this._isMessageFilteredOut(node))
            return false;

        let item = this._virtualizedItemForElement.get(message.classList.contains("console-group-title") ? message.parentElement : message);
        for (let parent = item?.parentGroup; parent; parent = parent.parentGroup) {
            if (parent.element.classList.contains("collapsed") || parent.element.classList.contains(WI.LogContentView.FilteredOutStyleClassName))
                return false;
        }

        if (message.classList.contains("console-group-title"))
            node = node.parentNode.parentNode;

        while (node && node !== this.messagesElement) {
            if (node.classList.contains("collapsed"))
                return false;
            node = node.parentNode;
        }

        return true;
    }

    _isMessageSelected(message)
    {
        return message.classList.contains(WI.LogContentView.SelectedStyleClassName);
    }

    _clearMessagesSelection()
    {
        this._selectedMessages.forEach(function(message) {
            message.classList.remove(WI.LogContentView.SelectedStyleClassName);
        });
        this._selectedMessages = [];
        delete this._referenceMessageForRangeSelection;
    }

    _selectAllMessages()
    {
        this._clearMessagesSelection();

        var messages = this._visibleMessageElements();
        for (var i = 0; i < messages.length; ++i) {
            var message = messages[i];
            message.classList.add(WI.LogContentView.SelectedStyleClassName);
            this._selectedMessages.push(message);
        }
    }

    _unfilteredMessageElements()
    {
        return this._orderedMessageElements.filter(function(message) {
            return !message.classList.contains(WI.LogContentView.FilteredOutStyleClassName);
        });
    }

    _visibleMessageElements()
    {
        var unfilteredMessages = this._unfilteredMessageElements();

        if (!this.hasPerformedSearch)
            return unfilteredMessages;

        return unfilteredMessages.filter(function(message) {
            return !message.classList.contains(WI.LogContentView.FilteredOutBySearchStyleClassName);
        });
    }

    _logCleared(event)
    {
        for (let messageElement of this._orderedMessageElements) {
            if (messageElement.__messageView)
                messageElement.__messageView.clearSessionState();
        }

        this._logViewController.clear();

        this._nestingLevel = 0;
        this._selectedMessages = [];
        this._immediatelyHiddenMessages.clear();

        this._resetVirtualizedElements();

        this._scopesWithMessages.clear();

        if (event.data.reason === WI.ConsoleManager.ClearReason.MainFrameNavigation)
            this._reappendProvisionalMessages();
        else
            this._provisionalMessages = [];

        if (this._currentSearchQuery)
            this.performSearch(this._currentSearchQuery);

        this._updateHiddenMessagesBanner();
        this._showOrHideConditionallyVisibleScopeBarItemsAsNeeded();
    }

    _showConsoleTab()
    {
        WI.showConsoleTab({
            initiatorHint: WI.TabBrowser.TabNavigationInitiator.ButtonClick,
        });
    }

    _clearLog()
    {
        WI.consoleManager.requestClearMessages();
    }

    _garbageCollect()
    {
        WI.heapManager.garbageCollect();
    }

    _messageShouldBeVisible(message)
    {
        let messageSource = this._messageSourceBar && this._scopeFromMessageSource(message.source);
        if (messageSource && !this._messageSourceBar.item(messageSource).selected && !this._messageSourceBar.item(WI.LogContentView.Scopes.AllChannels).selected)
            return false;

        let messageLevel = this._scopeFromMessageLevel(message.level);
        if (messageLevel)
            return this._scopeBar.item(messageLevel).selected || this._scopeBar.item(WI.LogContentView.Scopes.All).selected;

        return true;
    }

    _messageSourceBarSelectionDidChange(event)
    {
        this._virtualizedItemsDirty = true;
        this._filterMessageElements(this._orderedMessageElements);
    }

    _scopeBarSelectionDidChange(event)
    {
        this._virtualizedItemsDirty = true;
        this._filterMessageElements(this._orderedMessageElements);

        this._showOrHideConditionallyVisibleScopeBarItemsAsNeeded();
    }

    _filterMessageElements(messageElements)
    {
        messageElements.forEach(function(messageElement) {
            let visible;
            if (messageElement.__commandView instanceof WI.ConsoleCommandView || messageElement.__message instanceof WI.ConsoleCommandResultMessage)
                visible = this._scopeBar.selectedItems.some((item) => item.id === WI.LogContentView.Scopes.Evaluations || item.id === WI.LogContentView.Scopes.All);
            else
                visible = this._messageShouldBeVisible(messageElement.__message);

            let classList = messageElement.classList;
            if (visible) {
                classList.remove(WI.LogContentView.FilteredOutStyleClassName);
            } else {
                this._selectedMessages.remove(messageElement);
                classList.remove(WI.LogContentView.SelectedStyleClassName);
                classList.add(WI.LogContentView.FilteredOutStyleClassName);
            }
        }, this);

        this.performSearch(this._currentSearchQuery);

        this._updateVirtualizedElementsDebouncer.delayForFrame();
    }

    _updateOtherFiltersNavigationItemState()
    {
        this._otherFiltersNavigationItem.element.classList.toggle("active", !WI.settings.clearLogOnNavigate.value);
    }

    _handleOtherFiltersNavigationItemContextMenu(contextMenu)
    {
        contextMenu.appendCheckboxItem(WI.UIString("Preserve Log"), () => {
            WI.settings.clearLogOnNavigate.value = !WI.settings.clearLogOnNavigate.value;
        }, !WI.settings.clearLogOnNavigate.value);
    }

    _handleSnippetsNavigationItemContextMenu(contextMenu)
    {
        for (let consoleSnippet of WI.consoleManager.snippets) {
            contextMenu.appendItem(consoleSnippet.displayName, () => {
                consoleSnippet.run();
            });
        }

        contextMenu.appendSeparator();

        contextMenu.appendItem(WI.UIString("Create Console Snippet\u2026"), () => {
            let popover = new WI.InputPopover("create-snippet-popover", WI.UIString("Name"), this);
            popover.show(this._consoleSnippetsNavigationItem.element, [WI.RectEdge.MAX_Y, WI.RectEdge.MIN_Y, WI.RectEdge.MAX_X]);
        });
    }

    _handleClearLogOnNavigateSettingChanged()
    {
        this._updateOtherFiltersNavigationItemState();
    }

    _handleEmulateInUserGestureSettingChanged()
    {
        this._emulateUserGestureNavigationItem.checked = WI.settings.emulateInUserGesture.value;
    }

    _keyDown(event)
    {
        if (this._keyboardShortcutCommandA.matchesEvent(event))
            this._commandAWasPressed(event);
        else if (this._keyboardShortcutEsc.matchesEvent(event))
            this._escapeWasPressed(event);
        else if (event.keyIdentifier === "Up")
            this._upArrowWasPressed(event);
        else if (event.keyIdentifier === "Down")
            this._downArrowWasPressed(event);
        else if (event.keyIdentifier === "Left")
            this._leftArrowWasPressed(event);
        else if (event.keyIdentifier === "Right")
            this._rightArrowWasPressed(event);
        else if (event.keyIdentifier === "Enter" && event.metaKey)
            this._commandEnterWasPressed(event);
    }

    _keyPress(event)
    {
        const isCommandC = event.metaKey && event.keyCode === 99;
        if (!isCommandC)
            this.prompt.focus();
    }

    _commandAWasPressed(event)
    {
        this._selectAllMessages();
        event.preventDefault();
    }

    _escapeWasPressed(event)
    {
        if (this._selectedMessages.length)
            this._clearMessagesSelection();
        else
            this.prompt.focus();

        event.preventDefault();
    }

    _upArrowWasPressed(event)
    {
        var messages = this._visibleMessageElements();

        if (!this._selectedMessages.length) {
            if (messages.length)
                this._updateMessagesSelection(messages.lastValue, false, false, true);
            return;
        }

        var lastMessage = this._selectedMessages.lastValue;
        var previousMessage = this._previousMessage(lastMessage);
        if (previousMessage) {
            this._updateMessagesSelection(previousMessage, false, event.shiftKey, true);
            event.preventDefault();
        } else if (!event.shiftKey) {
            this._clearMessagesSelection();
            if (messages.length) {
                this._updateMessagesSelection(messages[0], false, false, true);
                event.preventDefault();
            }
        }
    }

    _downArrowWasPressed(event)
    {
        var messages = this._visibleMessageElements();

        if (!this._selectedMessages.length) {
            if (messages.length)
                this._updateMessagesSelection(messages[0], false, false, true);
            return;
        }

        var lastMessage = this._selectedMessages.lastValue;
        var nextMessage = this._nextMessage(lastMessage);
        if (nextMessage) {
            this._updateMessagesSelection(nextMessage, false, event.shiftKey, true);
            event.preventDefault();
        } else if (!event.shiftKey) {
            this._clearMessagesSelection();
            if (messages.length) {
                this._updateMessagesSelection(messages.lastValue, false, false, true);
                event.preventDefault();
            }
        }
    }

    _leftArrowWasPressed(event)
    {
        if (this._selectedMessages.length !== 1)
            return;

        var currentMessage = this._selectedMessages[0];
        if (currentMessage.classList.contains("console-group-title")) {
            currentMessage.parentNode.classList.add("collapsed");
            event.preventDefault();
        } else if (currentMessage.__messageView && currentMessage.__messageView.expandable) {
            currentMessage.__messageView.collapse();
            event.preventDefault();
        }

        this._updateVirtualizedElementsDebouncer.delayForFrame();
    }

    _rightArrowWasPressed(event)
    {
        if (this._selectedMessages.length !== 1)
            return;

        var currentMessage = this._selectedMessages[0];
        if (currentMessage.classList.contains("console-group-title")) {
            currentMessage.parentNode.classList.remove("collapsed");
            event.preventDefault();
        } else if (currentMessage.__messageView && currentMessage.__messageView.expandable) {
            currentMessage.__messageView.expand();
            event.preventDefault();
        }

        this._updateVirtualizedElementsDebouncer.delayForFrame();
    }

    _commandEnterWasPressed(event)
    {
        if (this._selectedMessages.length !== 1)
            return;

        let message = this._selectedMessages[0];
        if (message.__commandView && message.__commandView.commandText) {
            this._logViewController.consolePromptTextCommitted(null, message.__commandView.commandText);
            event.preventDefault();
        }
    }

    _previousMessage(message)
    {
        var messages = this._visibleMessageElements();
        for (var i = messages.indexOf(message) - 1; i >= 0; --i) {
            if (this._isMessageVisible(messages[i]))
                return messages[i];
        }
        return null;
    }

    _nextMessage(message)
    {
        var messages = this._visibleMessageElements();
        for (var i = messages.indexOf(message) + 1; i < messages.length; ++i) {
            if (this._isMessageVisible(messages[i]))
                return messages[i];
        }
        return null;
    }

    findBannerPerformSearch(findBanner, searchQuery)
    {
        this.performSearch(searchQuery);
    }

    findBannerSearchCleared()
    {
        this.searchCleared();
    }

    revealNextSearchResult()
    {
        this.findBannerRevealNextResult();
    }

    revealPreviousSearchResult()
    {
        this.findBannerRevealPreviousResult();
    }

    performSearch(searchQuery)
    {
        if (!isEmptyObject(this._searchHighlightDOMChanges))
            WI.revertDOMChanges(this._searchHighlightDOMChanges);

        this._currentSearchQuery = searchQuery;
        this._searchHighlightDOMChanges = [];
        this._searchMatches = [];
        this._selectedSearchMatchIsValid = false;
        this._selectedSearchMatch = null;
        let numberOfResults = 0;

        if (this.hasPerformedSearch && !this._virtualizedItemsShouldAttach) {
            this._attachVirtualizedItems();
            this._virtualizedItemsShouldAttach = true;
        }

        this._updateVirtualizedElementsDebouncer.delayForFrame();

        if (this._currentSearchQuery === "") {
            this.element.classList.remove(WI.LogContentView.SearchInProgressStyleClassName);
            this.dispatchEventToListeners(WI.ContentView.Event.NumberOfSearchResultsDidChange);
            this._updateHiddenMessagesBanner();
            return;
        }

        let searchRegex = WI.SearchUtilities.searchRegExpForString(this._currentSearchQuery, WI.SearchUtilities.defaultSettings);
        if (!searchRegex) {
            this._findBanner.numberOfResults = 0;
            this.element.classList.remove(WI.LogContentView.SearchInProgressStyleClassName);
            this.dispatchEventToListeners(WI.ContentView.Event.NumberOfSearchResultsDidChange);
            this._updateHiddenMessagesBanner();
            return;
        }

        this.element.classList.add(WI.LogContentView.SearchInProgressStyleClassName);

        this._unfilteredMessageElements().forEach(function(message) {
            let matchRanges = [];
            let text = message.textContent;
            WI.SearchUtilities.forEachMatch(searchRegex, text, (match) => {
                numberOfResults++;
                matchRanges.push({offset: match.index, length: match[0].length});
            });

            if (!isEmptyObject(matchRanges))
                this._highlightRanges(message, matchRanges);

            let classList = message.classList;
            if (!isEmptyObject(matchRanges))
                classList.remove(WI.LogContentView.FilteredOutBySearchStyleClassName);
            else
                classList.add(WI.LogContentView.FilteredOutBySearchStyleClassName);
        }, this);

        this.dispatchEventToListeners(WI.ContentView.Event.NumberOfSearchResultsDidChange);

        this._findBanner.numberOfResults = numberOfResults;

        if (!this._selectedSearchMatchIsValid && this._selectedSearchMatch) {
            this._selectedSearchMatch.highlight.classList.remove(WI.LogContentView.SelectedStyleClassName);
            this._selectedSearchMatch = null;
        }

        this._updateHiddenMessagesBanner();
    }

    searchHidden()
    {
        this.searchCleared();
    }

    searchCleared()
    {
        this.performSearch("");
    }

    _highlightRanges(message, matchRanges)
    {
        var highlightedElements = WI.highlightRangesWithStyleClass(message, matchRanges, WI.LogContentView.HighlightedStyleClassName, this._searchHighlightDOMChanges);

        console.assert(highlightedElements.length === matchRanges.length);

        matchRanges.forEach(function(range, index) {
            this._searchMatches.push({message, range, highlight: highlightedElements[index]});

            if (this._selectedSearchMatch && !this._selectedSearchMatchIsValid && this._selectedSearchMatch.message === message) {
                this._selectedSearchMatchIsValid = this._rangesOverlap(this._selectedSearchMatch.range, range);
                if (this._selectedSearchMatchIsValid) {
                    delete this._selectedSearchMatch;
                    this._highlightSearchMatchAtIndex(this._searchMatches.length - 1);
                }
            }
        }, this);
    }

    _rangesOverlap(range1, range2)
    {
        return range1.offset <= range2.offset + range2.length && range2.offset <= range1.offset + range1.length;
    }

    _highlightSearchMatchAtIndex(index)
    {
        if (index >= this._searchMatches.length)
            index = 0;
        else if (index < 0)
            index = this._searchMatches.length - 1;

        if (this._selectedSearchMatch)
            this._selectedSearchMatch.highlight.classList.remove(WI.LogContentView.SelectedStyleClassName);

        this._selectedSearchMatch = this._searchMatches[index];
        this._selectedSearchMatch.highlight.classList.add(WI.LogContentView.SelectedStyleClassName);

        this._revealElement(this._selectedSearchMatch.message);
    }

    _provisionalLoadStarted(event)
    {
        if (!event.target.isMainFrame())
            return;

        this._startedProvisionalLoad = true;
        this._provisionalMessages = [];
    }

    _provisionalLoadCleared(event)
    {
        if (!event.target.isMainFrame())
            return;

        this._clearProvisionalState();
    }

    _reappendProvisionalMessages()
    {
        if (!this._startedProvisionalLoad)
            return;

        let provisionalMessages = this._provisionalMessages;
        this._clearProvisionalState();

        for (let provisionalMessage of provisionalMessages) {
            let scope = this._scopeFromMessageLevel(provisionalMessage.level);
            this._scopesWithMessages.add(scope);

            this._logViewController.appendConsoleMessage(provisionalMessage);
        }
    }

    _clearProvisionalState()
    {
        this._startedProvisionalLoad = false;
        this._provisionalMessages = [];
    }

    _updateHiddenMessagesBanner()
    {
        for (let messageView of this._immediatelyHiddenMessages)
            if (!this._isMessageFilteredOut(messageView.element))
                this._immediatelyHiddenMessages.delete(messageView);

        if (!this._immediatelyHiddenMessages.size) {
            if (this._hiddenMessagesBannerElement)
                this._hiddenMessagesBannerElement.remove();
            return;
        }

        if (!this._hiddenMessagesBannerElement) {
            this._hiddenMessagesBannerElement = document.createElement("div");
            this._hiddenMessagesBannerElement.className = "hidden-messages-banner";

            this._hiddenMessagesBannerElement.appendChild(document.createTextNode(WI.UIString("There are unread messages that have been filtered")));

            let clearFiltersButtonElement = this._hiddenMessagesBannerElement.appendChild(document.createElement("button"));
            clearFiltersButtonElement.textContent = WI.UIString("Clear Filters");
            clearFiltersButtonElement.addEventListener("click", (event) => {
                this._findBanner.clearAndBlur();
                this._scopeBar.resetToDefault();
                this._messageSourceBar?.resetToDefault();
                console.assert(!this._immediatelyHiddenMessages.size);

                this._hiddenMessagesBannerElement.remove();
            });

            let dismissBannerIconElement = this._hiddenMessagesBannerElement.appendChild(WI.ImageUtilities.useSVGSymbol("Images/Close.svg", "dismiss", WI.UIString("Dismiss")));
            dismissBannerIconElement.addEventListener("click", (event) => {
                this._immediatelyHiddenMessages.clear();
                this._hiddenMessagesBannerElement.remove();
            });
        }

        if (this.element.firstChild !== this._hiddenMessagesBannerElement)
            this.element.insertAdjacentElement("afterbegin", this._hiddenMessagesBannerElement);
    }

    _showOrHideConditionallyVisibleScopeBarItemsAsNeeded()
    {
        for (let scope of WI.LogContentView.ConditionallyVisibleScopes) {
            let item = this._scopeBar.item(scope);
            item.hidden = !item.selected && !this._scopesWithMessages.has(scope);
        }
    }

    get _virtualized()
    {
        if (!WI.settings.experimentalConsoleVirtualization.value || !this.isAttached || this.hasPerformedSearch || this._virtualizedItemForElement.size <= 100)
            return false;

        let selection = window.getSelection();
        return selection?.isCollapsed !== false || (!this.messagesElement.contains(selection.anchorNode) && !this.messagesElement.contains(selection.focusNode));
    }

    get _orderedMessageElements()
    {
        if (!this._cachedOrderedMessageElements) {
            this._cachedOrderedMessageElements = [];
            let appendItems = (items) => {
                for (let item of items) {
                    let group = this._virtualizedGroupForElement.get(item.element);
                    if (group) {
                        this._cachedOrderedMessageElements.push(group.headerElement);
                        appendItems(group.items);
                    } else
                        this._cachedOrderedMessageElements.push(item.element);
                }
            };
            appendItems(this._topLevelItems);
        }
        return this._cachedOrderedMessageElements;
    }

    _resetVirtualizedElements()
    {
        this._cachedOrderedMessageElements = null;
        this._topLevelItems = [];
        this._virtualizedGroupForElement.clear();
        this._virtualizedItemForElement.clear();
        this._virtualizedSpacersForSessionElement.clear();
        this._virtualizedItemsShouldAttach = true;
        this._virtualizedItemsDirty = false;
        this._virtualizedScrollTop = NaN;
        this._updateVirtualizedElementsDebouncer.cancel();
    }

    _registerMessageElement(element)
    {
        let addedMessageElements = [];
        if (!element.parentElement)
            return addedMessageElements;

        let sessionElement = element.closest(".console-session");
        for (let ancestor = element.parentElement; ancestor && !sessionElement; ancestor = ancestor.parentElement)
            sessionElement = this._virtualizedGroupForElement.get(ancestor)?.sessionElement;
        if (!sessionElement)
            return addedMessageElements;

        this._virtualizedSpacersForSessionElement.getOrInsertComputed(sessionElement, function() {
            let topElement = document.createElement("div");
            topElement.className = "console-virtualization-spacer";

            let bottomElement = document.createElement("div");
            bottomElement.className = "console-virtualization-spacer";

            return {
                headerHeight: 0,
                headerElement: sessionElement.querySelector(".console-session-header"),
                topElement,
                bottomElement,
            };
        });

        let item = this._registerVirtualizedItem(element, sessionElement, addedMessageElements);
        if (item)
            this._virtualizedItemsDirty ||= !item.element.isConnected;

        this._cachedOrderedMessageElements = null;
        return addedMessageElements;
    }

    _registerVirtualizedItem(element, sessionElement, addedMessageElements)
    {
        let groupElement = element.classList.contains("console-group-title") ? element.parentElement : null;
        let itemElement = groupElement || element;

        let items = this._topLevelItems;
        let parentElement = itemElement.parentElement;
        let parentGroup = null;
        if (parentElement?.classList.contains("console-group-messages")) {
            let parentGroupElement = parentElement.parentElement;
            parentGroup = this._virtualizedItemForElement.get(parentGroupElement) || this._registerVirtualizedItem(parentGroupElement.firstElementChild, sessionElement, addedMessageElements);
            items = this._virtualizedGroupForElement.get(parentGroupElement).items;
        } else if (parentElement !== sessionElement)
            return null;

        let existing = this._virtualizedItemForElement.get(itemElement);
        if (existing) {
            if (existing.parentGroup !== parentGroup || existing.sessionElement !== sessionElement) {
                let previousItems = existing.parentGroup ? this._virtualizedGroupForElement.get(existing.parentGroup.element).items : this._topLevelItems;
                previousItems.remove(existing);
                items.push(existing);
                existing.parentGroup = parentGroup;
                existing.sessionElement = sessionElement;
                this._virtualizedItemsDirty = true;
            }
            return existing;
        }

        let item = {element: itemElement, sessionElement, parentGroup, height: NaN};
        items.push(item);
        this._virtualizedItemForElement.set(itemElement, item);
        addedMessageElements.push(element);

        if (groupElement) {
            let topElement = document.createElement("div");
            topElement.className = "console-virtualization-spacer";

            let bottomElement = document.createElement("div");
            bottomElement.className = "console-virtualization-spacer";

            let messagesElement = groupElement.querySelector(":scope > .console-group-messages");

            this._virtualizedGroupForElement.set(groupElement, {
                items: [],
                sessionElement,
                headerElement: element,
                headerHeight: WI.ConsoleMessageView.MinimumHeight,
                messagesElement,
                spacers: {topElement, bottomElement, headerElement: null},
            });

            for (let child of messagesElement.children)
                this._registerVirtualizedItem(child.classList.contains("console-group") ? child.firstElementChild : child, sessionElement, addedMessageElements);
        }
        return item;
    }

    _itemHeight(item)
    {
        if (item.element.classList.contains(WI.LogContentView.FilteredOutStyleClassName))
            return 0;
        let group = this._virtualizedGroupForElement.get(item.element);
        if (group) {
            let headerHeight = this._isMessageFilteredOut(group.headerElement) ? 0 : group.headerHeight;
            if (item.element.classList.contains("collapsed"))
                return headerHeight;
            return headerHeight + group.items.reduce((height, child) => height + this._itemHeight(child), 0);
        }
        return isNaN(item.height) ? WI.ConsoleMessageView.MinimumHeight : item.height;
    }

    _updateVirtualizedElements(scrolling)
    {
        if (!this._virtualized) {
            if (!this._virtualizedItemsShouldAttach) {
                this._attachVirtualizedItems();
                this._virtualizedItemsShouldAttach = true;
            }
            return;
        }

        let viewportHeight = this.messagesElement.clientHeight;
        if (!viewportHeight)
            return;

        let shouldScrollToBottom = this._virtualizedItemsDirty && this._logViewController.isScrolledToBottom();
        if (this._virtualizedItemsDirty) {
            this._attachVirtualizedItems();
            this._virtualizedItemsDirty = false;
            scrolling = false;
        }

        let scrollTop = this.messagesElement.scrollTop;
        if (scrolling && Math.abs(scrollTop - this._virtualizedScrollTop) < viewportHeight)
            return;

        this._virtualizedScrollTop = scrollTop;

        this._virtualizedItemsShouldAttach = false;

        for (let spacers of this._virtualizedSpacersForSessionElement.values()) {
            if (spacers.headerElement?.isConnected)
                spacers.headerHeight = spacers.headerElement.offsetHeight;
        }
        this._measureVirtualizedItems(this._topLevelItems, scrolling);

        let extraOffset = viewportHeight * 2;
        let minimumOffset = scrollTop - extraOffset;
        let maximumOffset = scrollTop + viewportHeight + extraOffset;

        let stateForSession = new Map;
        let firstVisibleItem = null;
        let offset = 0;
        let currentSessionElement = null;
        let currentSessionState = null;
        for (let item of this._topLevelItems) {
            if (item.sessionElement !== currentSessionElement) {
                offset += this._virtualizedSpacersForSessionElement.get(item.sessionElement)?.headerHeight || 0;
                currentSessionState = stateForSession.getOrInsert(item.sessionElement, {top: 0, bottom: 0, elements: []});
                currentSessionElement = item.sessionElement;
            }

            let height = this._itemHeight(item);
            if (offset + height < minimumOffset)
                currentSessionState.top += height;
            else if (offset > maximumOffset)
                currentSessionState.bottom += height;
            else
                currentSessionState.elements.push(item.element);

            if (!firstVisibleItem && offset + height > scrollTop)
                firstVisibleItem = this._virtualizedItemAtOffset(item, scrollTop - offset);

            offset += height;
        }

        let firstVisibleItemOffsetTop = firstVisibleItem?.element.isConnected ? firstVisibleItem.element.totalOffsetTop : NaN;

        for (let [sessionElement, spacers] of this._virtualizedSpacersForSessionElement) {
            if (sessionElement.isConnected)
                this._updateVirtualizedElement(sessionElement, spacers, stateForSession.get(sessionElement));
        }

        offset = 0;
        currentSessionElement = null;
        for (let item of this._topLevelItems) {
            if (item.sessionElement !== currentSessionElement) {
                offset += this._virtualizedSpacersForSessionElement.get(item.sessionElement)?.headerHeight || 0;
                currentSessionElement = item.sessionElement;
            }
            this._updateVirtualizedGroup(item, offset, minimumOffset, maximumOffset);
            offset += this._itemHeight(item);
        }

        if (!isNaN(firstVisibleItemOffsetTop) && firstVisibleItem.element.isConnected) {
            let delta = firstVisibleItem.element.totalOffsetTop - firstVisibleItemOffsetTop;
            if (Math.abs(delta) >= 1)
                this.messagesElement.scrollTop += delta;
        }

        if (shouldScrollToBottom)
            this._logViewController.scrollToBottom();
    }

    _measureVirtualizedItems(items, scrolling)
    {
        for (let item of items) {
            let group = this._virtualizedGroupForElement.get(item.element);
            if (group) {
                if (group.headerElement.isConnected)
                    group.headerHeight = group.headerElement.offsetHeight;
                if (!item.element.classList.contains("collapsed"))
                    this._measureVirtualizedItems(group.items, scrolling);
            } else if ((!scrolling || isNaN(item.height)) && item.element.isConnected && !item.element.classList.contains(WI.LogContentView.FilteredOutStyleClassName))
                item.height = item.element.offsetHeight;
        }
    }

    _updateVirtualizedGroup(item, offset, minimumOffset, maximumOffset)
    {
        let group = this._virtualizedGroupForElement.get(item.element);
        if (!group || !item.element.isConnected || item.element.classList.contains("collapsed") || item.element.classList.contains(WI.LogContentView.FilteredOutStyleClassName))
            return;

        offset += group.headerHeight;
        let state = {top: 0, bottom: 0, elements: []};
        let childOffsets = [];
        for (let child of group.items) {
            childOffsets.push(offset);
            let height = this._itemHeight(child);
            if (offset + height < minimumOffset)
                state.top += height;
            else if (offset > maximumOffset)
                state.bottom += height;
            else
                state.elements.push(child.element);
            offset += height;
        }

        this._updateVirtualizedElement(group.messagesElement, group.spacers, state);
        for (let index = 0; index < group.items.length; ++index)
            this._updateVirtualizedGroup(group.items[index], childOffsets[index], minimumOffset, maximumOffset);
    }

    _virtualizedItemAtOffset(item, offset)
    {
        let group = this._virtualizedGroupForElement.get(item.element);
        if (!group || item.element.classList.contains("collapsed") || offset < group.headerHeight)
            return item;

        offset -= group.headerHeight;
        for (let child of group.items) {
            let height = this._itemHeight(child);
            if (offset < height)
                return this._virtualizedItemAtOffset(child, offset);
            offset -= height;
        }
        return item;
    }

    _virtualizedOffsetForElement(element, items, offset)
    {
        let previousSessionElement = null;
        for (let item of items) {
            if (items === this._topLevelItems && item.sessionElement !== previousSessionElement) {
                offset += this._virtualizedSpacersForSessionElement.get(item.sessionElement)?.headerHeight || 0;
                previousSessionElement = item.sessionElement;
            }

            let group = this._virtualizedGroupForElement.get(item.element);
            if (group) {
                if (group.headerElement.contains(element))
                    return offset;
                let childOffset = this._virtualizedOffsetForElement(element, group.items, offset + group.headerHeight);
                if (!isNaN(childOffset)) {
                    item.element.classList.remove("collapsed");
                    return childOffset;
                }
            } else if (item.element.contains(element))
                return offset;

            offset += this._itemHeight(item);
        }
        return NaN;
    }

    _updateVirtualizedElement(sessionElement, spacers, state)
    {
        let desired = new Set(state?.elements || []);

        for (let child = sessionElement.firstElementChild; child; ) {
            let next = child.nextElementSibling;
            if (child !== spacers.headerElement && child !== spacers.topElement && child !== spacers.bottomElement && !desired.has(child))
                child.remove();
            child = next;
        }

        if (state) {
            spacers.topElement.style.height = state.top + "px";
            spacers.bottomElement.style.height = state.bottom + "px";
        }

        let anchor = spacers.headerElement;
        function attach(element) {
            let reference = anchor ? anchor.nextSibling : sessionElement.firstChild;
            if (reference !== element)
                sessionElement.insertBefore(element, reference);
            anchor = element;
        }
        attach(spacers.topElement);
        for (let element of (state?.elements || []))
            attach(element);
        attach(spacers.bottomElement);
    }

    _attachVirtualizedItems()
    {
        let elementsForSessionElement = new Multimap;
        for (let item of this._topLevelItems)
            elementsForSessionElement.add(item.sessionElement, item.element);

        for (let [sessionElement, spacers] of this._virtualizedSpacersForSessionElement) {
            spacers.topElement.remove();
            spacers.bottomElement.remove();

            let anchor = spacers.headerElement;
            for (let element of (elementsForSessionElement.get(sessionElement) || [])) {
                let reference = anchor ? anchor.nextSibling : sessionElement.firstChild;
                if (reference !== element)
                    sessionElement.insertBefore(element, reference);
                anchor = element;
            }
        }

        for (let group of this._virtualizedGroupForElement.values())
            this._updateVirtualizedElement(group.messagesElement, group.spacers, {top: 0, bottom: 0, elements: group.items.map((item) => item.element)});

        for (let group of this._virtualizedGroupForElement.values()) {
            group.spacers.topElement.remove();
            group.spacers.bottomElement.remove();
        }
    }

    _handleVirtualizedElementChanged(event)
    {
        for (let element = event.target.element; element; element = element.parentElement) {
            let item = this._virtualizedItemForElement.get(element);
            if (!item)
                continue;

            this._virtualizedItemsDirty ||= !element.isConnected;
            this._updateVirtualizedElementsDebouncer.delayForFrame();
            return;
        }
    }

    _revealElement(element, centerIfNeeded)
    {
        if (!element.isConnected && this._virtualized) {
            let offset = this._virtualizedOffsetForElement(element, this._topLevelItems, 0);
            if (!isNaN(offset)) {
                let viewportHeight = this.messagesElement.clientHeight;
                this.messagesElement.scrollTop = Math.max(0, offset - (viewportHeight / 2));
            }
        }

        if (!element.isConnected)
            this._updateVirtualizedElements(false);

        let item = this._virtualizedItemForElement.get(element.classList.contains("console-group-title") ? element.parentElement : element);
        for (let parent = item?.parentGroup; parent; parent = parent.parentGroup)
            parent.element.classList.remove("collapsed");

        element.scrollIntoViewIfNeeded(centerIfNeeded);
    }
};

WI.LogContentView.Scopes = {
    All: "log-all",
    Debugs: "log-debugs",
    Errors: "log-errors",
    Evaluations: "log-evaluations",
    Infos: "log-infos",
    Logs: "log-logs",
    Warnings: "log-warnings",

    AllChannels: "log-all-channels",
    Media: "log-media",
    MediaSource: "log-mediasource",
    WebRTC: "log-webrtc",
};

WI.LogContentView.ConditionallyVisibleScopes = new Set([
    WI.LogContentView.Scopes.Infos,
    WI.LogContentView.Scopes.Debugs,
]);

WI.LogContentView.ItemWrapperStyleClassName = "console-item";
WI.LogContentView.FilteredOutStyleClassName = "filtered-out";
WI.LogContentView.SelectedStyleClassName = "selected";
WI.LogContentView.SearchInProgressStyleClassName = "search-in-progress";
WI.LogContentView.FilteredOutBySearchStyleClassName = "filtered-out-by-search";
WI.LogContentView.HighlightedStyleClassName = "highlighted";
