/*
 * Copyright (C) 2013-2019 Apple Inc. All rights reserved.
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

// FIXME: NetworkManager lacks advanced multi-target support. (Network.loadResource invocations per-target)

WI.NetworkManager = class NetworkManager extends WI.Object
{
    constructor()
    {
        super();

        this._frameIdentifierMap = new Map;
        this._parentFrameIdentifierForAttachedFrameMap = new Map;
        this._mainFrame = null;
        this._resourceRequestIdentifierMap = new Map;
        this._lastFailedResource = null;
        this._orphanedResources = new Map;
        this._webSocketCreationInfo = new Map;

        this._waitingForMainFrameResourceTreePayload = true;
        this._transitioningPageTarget = false;
        this._needsAggregatedResourceTreeMerge = false;
        this._aggregatedResourceTreeRequestGeneration = 0;
        this._networkEventsDuringPageTargetTransition = new Multimap;
        this._networkEventsForProvisionalPage = new Multimap;
        this._networkEventsOfDiscardedProvisionalPage = new Multimap;

        this._sourceMapURLMap = new Map;
        this._downloadingSourceMaps = new Set;
        this._failedSourceMapURLs = new Set;

        this._localResourceOverrides = [];
        this._pendingLocalResourceOverrideSaves = null;
        this._saveLocalResourceOverridesDebouncer = null;

        this._bootstrapScripts = [];
        this._pendingBootstrapScriptSaves = null;
        this._saveBootstrapScriptsDebouncer = null;

        this._harImportLocalResourceMap = new Set;

        // FIXME: Provide dedicated UI to toggle Network Interception globally?
        this._interceptionEnabled = true;

        this._emulatedCondition = WI.NetworkManager.EmulatedCondition.None;

        // COMPATIBILITY (iOS 14.0): Inspector.activateExtraDomains was removed in favor of a declared debuggable type
        WI.notifications.addEventListener(WI.Notification.ExtraDomainsActivated, this._extraDomainsActivated, this);

        WI.Frame.addEventListener(WI.Frame.Event.MainResourceDidChange, this._handleFrameMainResourceDidChange, this);

        WI.targetManager.addEventListener(WI.TargetManager.Event.TargetRemoved, this._handleTargetRemoved, this);

        WI.settings.resourceCachingDisabled.addEventListener(WI.Setting.Event.Changed, this._handleResourceCachingDisabledSettingChanged, this);
        WI.settings.clearNetworkOnNavigate.addEventListener(WI.Setting.Event.Changed, this._handleClearNetworkOnNavigateSettingChanged, this);

        if (NetworkManager.supportsOverridingResponses()) {
            WI.Resource.addEventListener(WI.SourceCode.Event.ContentDidChange, this._handleResourceContentChangedForLocalResourceOverride, this);
            WI.Resource.addEventListener(WI.Resource.Event.RequestDataDidChange, this._handleResourceContentChangedForLocalResourceOverride, this);
            WI.LocalResourceOverride.addEventListener(WI.LocalResourceOverride.Event.DisabledChanged, this._handleResourceOverrideDisabledChanged, this);
            WI.LocalResourceOverride.addEventListener(WI.LocalResourceOverride.Event.ResourceErrorTypeChanged, this._handleResourceOverrideResourceErrorTypeChanged, this);

            WI.Target.registerInitializationPromise((async () => {
                let serializedLocalResourceOverrides = await WI.objectStores.localResourceOverrides.getAll();

                this._restoringLocalResourceOverrides = true;
                for (let serializedLocalResourceOverride of serializedLocalResourceOverrides) {
                    let localResourceOverride = WI.LocalResourceOverride.fromJSON(serializedLocalResourceOverride);

                    if (localResourceOverride.isRegex) {
                        // FIXME <https://webkit.org/b/294126> Remove fix for stored local overrides created before URL regex checking was added
                        try {
                            void localResourceOverride._urlRegex;
                        } catch {
                            const key = null;
                            WI.objectStores.localResourceOverrides.associateObject(localResourceOverride, key, serializedLocalResourceOverride);
                            WI.objectStores.localResourceOverrides.deleteObject(localResourceOverride);
                            continue;
                        }
                    }

                    let supported = false;
                    switch (localResourceOverride.type) {
                    case WI.LocalResourceOverride.InterceptType.Block:
                        supported = WI.NetworkManager.supportsBlockingRequests();
                        break;

                    case WI.LocalResourceOverride.InterceptType.Request:
                        supported = WI.NetworkManager.supportsOverridingRequests();
                        break;

                    case WI.LocalResourceOverride.InterceptType.Response:
                        supported = WI.NetworkManager.supportsOverridingResponses();
                        break;

                    case WI.LocalResourceOverride.InterceptType.ResponseMappedDirectory:
                        supported = WI.NetworkManager.supportsOverridingResponses() && WI.LocalResource.canMapToFile();
                        break;

                    case WI.LocalResourceOverride.InterceptType.ResponseSkippingNetwork:
                        supported = WI.NetworkManager.supportsOverridingRequestsWithResponses();
                        break;
                    }
                    if (!supported)
                        continue;

                    const key = null;
                    WI.objectStores.localResourceOverrides.associateObject(localResourceOverride, key, serializedLocalResourceOverride);

                    this.addLocalResourceOverride(localResourceOverride);
                }
                this._restoringLocalResourceOverrides = false;
            })());
        }

        if (NetworkManager.supportsBootstrapScript()) {
            WI.BootstrapScript.addEventListener(WI.SourceCode.Event.ContentDidChange, this._handleBootstrapScriptContentDidChange, this);
            WI.BootstrapScript.addEventListener(WI.BootstrapScript.Event.DisabledChanged, this._handleBootstrapScriptDisabledChanged, this);

            WI.Target.registerInitializationPromise((async () => {
                let serializedBootstrapScripts = await WI.objectStores.bootstrapScripts.getAll();
                if (serializedBootstrapScripts.length) {
                    for (let serializedBootstrapScript of serializedBootstrapScripts) {
                        let bootstrapScript = WI.BootstrapScript.fromJSON(serializedBootstrapScript);

                        const key = null;
                        WI.objectStores.bootstrapScripts.associateObject(bootstrapScript, key, serializedBootstrapScript);

                        this._bootstrapScripts.push(bootstrapScript);
                    }
                    return;
                }

                const legacySourceKey = "bootstrap-script-source";
                let legacySource = await WI.objectStores.general.get(legacySourceKey);
                if (legacySource === undefined)
                    return;

                let bootstrapScript = new WI.BootstrapScript(WI.UIString("Inspector Bootstrap Script"), legacySource, {
                    disabled: !(WI.Setting.migrateValue("bootstrap-script-enabled") ?? true),
                    targetTypes: [WI.TargetType.Page],
                });
                this._bootstrapScripts.push(bootstrapScript);
                WI.objectStores.bootstrapScripts.putObject(bootstrapScript);
                WI.objectStores.general.delete(legacySourceKey);
            })());
        }
    }

    // Static

    static supportsShowCertificate()
    {
        return InspectorFrontendHost.supportsShowCertificate
            && InspectorBackend.hasCommand("Network.getSerializedCertificate");
    }

    static supportsBlockingRequests()
    {
        // COMPATIBILITY (iOS 13.4): Network.interceptRequestWithError did not exist yet.
        return InspectorBackend.hasCommand("Network.interceptRequestWithError");
    }

    static supportsOverridingRequests()
    {
        // COMPATIBILITY (iOS 13.4): Network.interceptWithRequest did not exist yet.
        return InspectorBackend.hasCommand("Network.interceptWithRequest");
    }

    static supportsOverridingRequestsWithResponses()
    {
        // COMPATIBILITY (iOS 13.4): Network.interceptRequestWithResponse did not exist yet.
        return InspectorBackend.hasCommand("Network.interceptRequestWithResponse");
    }

    static supportsOverridingResponses()
    {
        // COMPATIBILITY (iOS 13.0): Network.interceptWithResponse did not exist yet.
        return InspectorBackend.hasCommand("Network.interceptWithResponse");
    }

    static supportsBootstrapScript()
    {
        return InspectorBackend.hasCommand("Page.setBootstrapScript");
    }

    static synthesizeImportError(message)
    {
        message = WI.UIString("HAR Import Error: %s").format(message);

        if (window.InspectorTest) {
            // eslint-disable-next-line no-console
            console.error(message);
            return;
        }

        let consoleMessage = new WI.ConsoleMessage(WI.mainTarget, WI.ConsoleMessage.MessageSource.Other, WI.ConsoleMessage.MessageLevel.Error, message);
        consoleMessage.shouldRevealConsole = true;

        WI.consoleLogViewController.appendConsoleMessage(consoleMessage);
    }

    // Target

    initializeTarget(target)
    {
        // In the frontend, enabling the Page domain on the Page target is the first
        // step to bootstrap the page resource tree. However, under Site Isolation, the
        // Page domain on the WebPage (multiplexing) target is initialized prior to
        // committing any load, so enabling it here would clobber the actual resource
        // tree that arrives later with an empty snapshot. We therefore skip the WebPage
        // target and bootstrap from the per-page target, as it always has been; the
        // aggregated cross-origin tree is fetched on demand via
        // WI.backendTarget.PageAgent.getResourceTree().
        if (target.hasDomain("Page") && target.type !== WI.TargetType.WebPage) {
            target.PageAgent.enable();

            if (!target.isProvisional)
                target.PageAgent.getResourceTree(this._processMainFrameResourceTreePayload.bind(this));
        }

        this._setBootstrapScript([target]);

        if (target.hasDomain("ServiceWorker"))
            target.ServiceWorkerAgent.getInitializationInfo(this._processServiceWorkerConfiguration.bind(this));

        if (target.hasDomain("Network")) {
            target.NetworkAgent.enable();
            target.NetworkAgent.setResourceCachingDisabled(WI.settings.resourceCachingDisabled.value);

            // COMPATIBILITY (macOS 26.4, iOS 26.4): Network.setClearResourceDataOnNavigate did not exist yet.
            if (target.hasCommand("Network.setClearResourceDataOnNavigate"))
                target.NetworkAgent.setClearResourceDataOnNavigate(WI.settings.clearNetworkOnNavigate.value);

            // COMPATIBILITY (iOS 13.0): Network.setInterceptionEnabled did not exist.
            if (target.hasCommand("Network.setInterceptionEnabled")) {
                if (this._interceptionEnabled)
                    target.NetworkAgent.setInterceptionEnabled(this._interceptionEnabled);

                for (let localResourceOverride of this._localResourceOverrides) {
                    if (!localResourceOverride.disabled)
                        this._addInterception(localResourceOverride, target);
                }
            }
        }

        this._applyEmulatedCondition(target);

        if (target.type === WI.TargetType.Worker)
            this.adoptOrphanedResourcesForTarget(target);

        // Under Site Isolation, the first FrameTarget signals that ProxyingNetworkAgent and
        // ProxyingPageAgent are active on the multiplexing target (both are only constructed
        // when SI is active; see WebPageInspectorController::createLazyAgents). Enable Network
        // on the multiplexing target now (deferred from MultiplexingBackendTarget.initialize
        // since it doesn't exist until this point), and record that the multiplexing target's
        // PageAgent is likewise live, for callers like Resource.js that can't tell from
        // hasCommand() alone since Page.getResourceContent is always in the static protocol.
        if (target.type === WI.TargetType.Frame && !this._enabledNetworkForSiteIsolation) {
            this._enabledNetworkForSiteIsolation = true;
            this._enabledPageForSiteIsolation = true;
            if (WI.backendTarget && WI.backendTarget.hasDomain("Network"))
                this.initializeTarget(WI.backendTarget);

            // The bootstrap snapshot cannot describe a frame in another process, and nothing replays loads
            // that finished before the frontend attached, so fold in the aggregated tree now that
            // ProxyingPageAgent is live.
            this._requestAggregatedResourceTree();

            // Replay the Page setting overrides to the ProxyingPageAgent, which fans them out to every process.
            WI.layerTreeManager?.initializeBackendTargetForSiteIsolation(WI.backendTarget);
            WI.deviceSettingsManager?.initializeBackendTargetForSiteIsolation(WI.backendTarget);
            WI.cssManager?.initializeBackendTargetForSiteIsolation(WI.backendTarget);
            WI.initializeBackendTargetForSiteIsolation?.(WI.backendTarget);
        }
    }

    transitionPageTarget()
    {
        this._transitioningPageTarget = true;
        this._waitingForMainFrameResourceTreePayload = true;
        this._networkEventsDuringPageTargetTransition = this._networkEventsForProvisionalPage;
        this._networkEventsForProvisionalPage = new Multimap;
        this._networkEventsOfDiscardedProvisionalPage.clear();

        // Under Site Isolation, the new page target describes frames in other processes only as placeholders, so merge the
        // aggregated tree after the bootstrap.
        this._needsAggregatedResourceTreeMerge = true;

        let pageTarget = WI.pageTarget;
        console.assert(pageTarget && !pageTarget.isProvisional, pageTarget);
        if (pageTarget.hasDomain("Page"))
            pageTarget.PageAgent.getResourceTree(this._processMainFrameResourceTreePayload.bind(this));
    }

    // Public

    get mainFrame() { return this._mainFrame; }
    get localResourceOverrides() { return this._localResourceOverrides; }
    get bootstrapScripts() { return this._bootstrapScripts; }
    get enabledPageForSiteIsolation() { return this._enabledPageForSiteIsolation; }

    get pageAgentTargets()
    {
        let targets = WI.targets;

        // `WI.targets` excludes the WebPage target, whose ProxyingPageAgent forwards Page commands to cross-origin frames' processes under Site Isolation.
        if (this._enabledPageForSiteIsolation && WI.backendTarget && !targets.includes(WI.backendTarget))
            targets = [...targets, WI.backendTarget];

        return targets;
    }

    get frames()
    {
        return Array.from(this._frameIdentifierMap.values());
    }

    get resourceSearchTarget()
    {
        // Under Site Isolation, only the WebPage target can search frames in every process.
        if (this._enabledPageForSiteIsolation && WI.backendTarget)
            return WI.backendTarget;
        return WI.assumingMainTarget();
    }

    get interceptionEnabled()
    {
        return this._interceptionEnabled;
    }

    set interceptionEnabled(enabled)
    {
        if (this._interceptionEnabled === enabled)
            return;

        this._interceptionEnabled = enabled;

        for (let target of this._networkTargets()) {
            // COMPATIBILITY (iOS 13.0): Network.setInterceptionEnabled did not exist.
            if (target.hasCommand("Network.setInterceptionEnabled"))
                target.NetworkAgent.setInterceptionEnabled(this._interceptionEnabled);
        }
    }

    get emulatedCondition()
    {
        return this._emulatedCondition;
    }

    set emulatedCondition(condition)
    {
        console.assert(Object.values(WI.NetworkManager.EmulatedCondition).includes(condition), condition);
        console.assert(WI.settings.experimentalEnableNetworkEmulatedCondition.value);
        console.assert(InspectorBackend.hasCommand("Network.setEmulatedConditions"));

        if (condition === this._emulatedCondition)
            return;

        this._emulatedCondition = condition;

        for (let target of WI.targets) {
            // FIXME: <https://webkit.org/b/298979> Add Network support for FrameTarget.
            if (target instanceof WI.FrameTarget)
                continue;

            this._applyEmulatedCondition(target);
        }

        this.dispatchEventToListeners(WI.NetworkManager.Event.EmulatedConditionChanged);
    }

    frameForIdentifier(frameId)
    {
        return this._frameIdentifierMap.get(frameId) || null;
    }

    resourceForRequestIdentifier(requestIdentifier)
    {
        return this._resourceRequestIdentifierMap.get(requestIdentifier) || null;
    }

    resourceForConsoleMessage(requestIdentifier)
    {
        // The console message of a failed request comes after the request failed.
        if (this._lastFailedResource?.requestIdentifier === requestIdentifier)
            return this._lastFailedResource;

        return this.resourceForRequestIdentifier(requestIdentifier);
    }

    shouldDispatchMessageOfDestroyedProvisionalTarget(messageObject)
    {
        // A redirect can move a navigation to a provisional target, and that target can go away before it commits:
        // another redirect moves the navigation again, or the load fails. The request started in another target.
        if (messageObject.method !== "Network.requestWillBeSent" && messageObject.method !== "Network.loadingFailed")
            return false;

        return this._resourceRequestIdentifierMap.has(messageObject.params?.requestId);
    }

    networkTargetForCommand(target, command)
    {
        // Under Site Isolation, ProxyingNetworkAgent on the backend target routes the command to the owning process.
        // hasCommand() alone can't tell: the protocol declares these commands on the backend target either way.
        if (this._enabledNetworkForSiteIsolation && WI.backendTarget?.hasCommand(command))
            return WI.backendTarget;
        return target;
    }

    downloadSourceMap(sourceMapURL, baseURL, originalSourceCode)
    {
        if (!WI.settings.sourceMapsEnabled.value)
            return;

        // The baseURL could have come from a "//# sourceURL". Attempt to get a reasonable absolute
        // URL for the base by using the document URL of the frame that owns the source code.
        let frame = originalSourceCode.parentFrame || originalSourceCode.resource?.parentFrame || this._mainFrame;
        if (frame)
            baseURL = absoluteURL(baseURL, frame.documentURL);

        if (sourceMapURL.startsWith("data:")) {
            this._loadAndParseSourceMap(sourceMapURL, baseURL, originalSourceCode);
            return;
        }

        sourceMapURL = absoluteURL(sourceMapURL, baseURL);
        if (!sourceMapURL)
            return;

        console.assert(originalSourceCode.url);
        if (!originalSourceCode.url)
            return;

        // FIXME: <rdar://problem/13265694> Source Maps: Better handle when multiple resources reference the same SourceMap

        if (this._sourceMapURLMap.has(sourceMapURL) || this._downloadingSourceMaps.has(sourceMapURL))
            return;

        let loadAndParseSourceMap = () => {
            this._loadAndParseSourceMap(sourceMapURL, baseURL, originalSourceCode);
        };

        if (!WI.networkManager.mainFrame) {
            // If we don't have a main frame, then we are likely in the middle of building the resource tree.
            // Delaying until the next runloop is enough in this case to then start loading the source map.
            setTimeout(loadAndParseSourceMap, 0);
            return;
        }

        loadAndParseSourceMap();
    }

    isSourceMapURL(url)
    {
        return this._sourceMapURLMap.has(url) || this._downloadingSourceMaps.has(url) || this._failedSourceMapURLs.has(url);
    }

    addLocalResourceOverride(localResourceOverride)
    {
        console.assert(localResourceOverride instanceof WI.LocalResourceOverride);

        console.assert(!this._localResourceOverrides.includes(localResourceOverride));
        this._localResourceOverrides.push(localResourceOverride);

        if (!this._restoringLocalResourceOverrides)
            WI.objectStores.localResourceOverrides.putObject(localResourceOverride);

        if (!localResourceOverride.disabled)
            this._addInterception(localResourceOverride);

        this.dispatchEventToListeners(WI.NetworkManager.Event.LocalResourceOverrideAdded, {localResourceOverride});
    }

    removeLocalResourceOverride(localResourceOverride)
    {
        console.assert(localResourceOverride instanceof WI.LocalResourceOverride, localResourceOverride);

        if (!this._localResourceOverrides.remove(localResourceOverride)) {
            console.assert(false, localResourceOverride);
            return;
        }

        if (this._pendingLocalResourceOverrideSaves)
            this._pendingLocalResourceOverrideSaves.delete(localResourceOverride);

        if (!this._restoringLocalResourceOverrides)
            WI.objectStores.localResourceOverrides.deleteObject(localResourceOverride);

        if (!localResourceOverride.disabled)
            this._removeInterception(localResourceOverride);

        this.dispatchEventToListeners(WI.NetworkManager.Event.LocalResourceOverrideRemoved, {localResourceOverride});
    }

    localResourceOverridesForURL(url)
    {
        // Order local resource overrides based on how closely they match the given URL. As an example,
        // a regular expression is likely going to match more URLs than a case-insensitive string.
        const rankFunctions = [
            (localResourceOverride) => localResourceOverride.isCaseSensitive && !localResourceOverride.isRegex,  // exact match
            (localResourceOverride) => !localResourceOverride.isCaseSensitive && !localResourceOverride.isRegex, // case-insensitive
            (localResourceOverride) => localResourceOverride.isCaseSensitive && localResourceOverride.isRegex,   // case-sensitive regex
            (localResourceOverride) => !localResourceOverride.isCaseSensitive && localResourceOverride.isRegex,  // case-insensitive regex
        ];
        return this._localResourceOverrides
            .filter((localResourceOverride) => localResourceOverride.matches(url))
            .sort((a, b) => {
                let aRank = rankFunctions.findIndex((rankFunction) => rankFunction(a));
                let bRank = rankFunctions.findIndex((rankFunction) => rankFunction(b));
                return aRank - bRank;
            });
    }

    canBeOverridden(resource)
    {
        if (!(resource instanceof WI.Resource))
            return false;

        if (resource instanceof WI.SourceMapResource)
            return false;

        if (resource.localResourceOverride)
            return false;

        const schemes = ["http:", "https:", "file:"];
        if (!schemes.some((scheme) => resource.url.startsWith(scheme)))
            return false;

        if (this.localResourceOverridesForURL(resource.url).length)
            return false;

        switch (resource.type) {
        case WI.Resource.Type.Document:
        case WI.Resource.Type.StyleSheet:
        case WI.Resource.Type.Script:
        case WI.Resource.Type.XHR:
        case WI.Resource.Type.Fetch:
        case WI.Resource.Type.Image:
        case WI.Resource.Type.Font:
        case WI.Resource.Type.EventSource:
        case WI.Resource.Type.Other:
            break;
        case WI.Resource.Type.Ping:
        case WI.Resource.Type.Beacon:
            // Responses aren't really expected for Ping/Beacon.
            return false;
        case WI.Resource.Type.WebSocket:
            // Non-HTTP traffic.
            console.assert(false, resource);
            return false;
        }

        return true;
    }

    addBootstrapScript(bootstrapScript)
    {
        console.assert(NetworkManager.supportsBootstrapScript());
        console.assert(!this._bootstrapScripts.includes(bootstrapScript), this, bootstrapScript);

        this._bootstrapScripts.push(bootstrapScript);

        WI.objectStores.bootstrapScripts.putObject(bootstrapScript);

        if (!bootstrapScript.disabled)
            this._setBootstrapScript();

        this.dispatchEventToListeners(WI.NetworkManager.Event.BootstrapScriptCreated, {bootstrapScript});
    }

    removeBootstrapScript(bootstrapScript)
    {
        console.assert(NetworkManager.supportsBootstrapScript());
        console.assert(this._bootstrapScripts.includes(bootstrapScript), this, bootstrapScript);

        this._bootstrapScripts.remove(bootstrapScript);

        this._pendingBootstrapScriptSaves?.delete(bootstrapScript);
        WI.objectStores.bootstrapScripts.delete(bootstrapScript.displayName);

        if (!bootstrapScript.disabled)
            this._setBootstrapScript();

        this.dispatchEventToListeners(WI.NetworkManager.Event.BootstrapScriptDestroyed, {bootstrapScript});
    }

    resourcesForURL(url)
    {
        let resources = new Set;
        if (this._mainFrame) {
            if (this._mainFrame.mainResource.url === url)
                resources.add(this._mainFrame.mainResource);

            const recursivelySearchChildFrames = true;
            resources.addAll(this._mainFrame.resourcesForURL(url, recursivelySearchChildFrames));
        }
        return resources;
    }

    adoptOrphanedResourcesForTarget(target)
    {
        let resources = this._orphanedResources.take(target.identifier);
        if (!resources)
            return;

        for (let resource of resources)
            target.adoptResource(resource);
    }

    processHAR({json, error})
    {
        if (error) {
            WI.NetworkManager.synthesizeImportError(error);
            return null;
        }

        if (typeof json !== "object" || json === null) {
            WI.NetworkManager.synthesizeImportError(WI.UIString("invalid JSON"));
            return null;
        }

        if (typeof json.log !== "object" || typeof json.log.version !== "string") {
            WI.NetworkManager.synthesizeImportError(WI.UIString("invalid HAR"));
            return null;
        }

        if (json.log.version !== "1.2") {
            WI.NetworkManager.synthesizeImportError(WI.UIString("unsupported HAR version"));
            return null;
        }

        if (!Array.isArray(json.log.entries) || !Array.isArray(json.log.pages) || !json.log.pages[0] || !json.log.pages[0].startedDateTime) {
            WI.NetworkManager.synthesizeImportError(WI.UIString("invalid HAR"));
            return null;
        }

        let mainResourceSentWalltime = WI.HARBuilder.dateFromHARDate(json.log.pages[0].startedDateTime) / 1000;
        if (isNaN(mainResourceSentWalltime)) {
            WI.NetworkManager.synthesizeImportError(WI.UIString("invalid HAR"));
            return null;
        }

        let localResources = [];

        for (let entry of json.log.entries) {
            let localResource = WI.LocalResource.fromHAREntry(entry, mainResourceSentWalltime);
            this._harImportLocalResourceMap.add(localResource);
            localResources.push(localResource);
        }

        return localResources;
    }

    // PageObserver

    frameDidNavigateWithinDocument(frameIdentifier, url, baseURL)
    {
        if (this._waitingForMainFrameResourceTreePayload)
            return;

        let frame = this.frameForIdentifier(frameIdentifier);
        if (!frame)
            return;

        frame.navigatedWithinDocument(url, baseURL);
    }

    frameDidNavigate(framePayload)
    {
        // Ignore this while waiting for the whole frame/resource tree.
        if (this._waitingForMainFrameResourceTreePayload)
            return;

        var frameWasLoadedInstantly = false;

        var frame = this.frameForIdentifier(framePayload.id);
        if (!frame) {
            // A cross-process redirect can continue an existing document request under another frame id.
            let existingDocumentResource = this._documentResourceForFramePayload(this._resourceRequestIdentifierMap, framePayload)?.resource ?? null;
            frame = this._createFrame(framePayload, existingDocumentResource);
            this._dispatchFrameWasAddedEvent(frame);
            frameWasLoadedInstantly = !existingDocumentResource;
        }

        if (framePayload.loaderId === frame.provisionalLoaderIdentifier) {
            // There was a provisional load in progress, commit it.
            frame.commitProvisionalLoad(framePayload.name, framePayload.securityOrigin);
        } else {
            let mainResource;
            if (removeURLFragment(frame.mainResource.url) !== removeURLFragment(framePayload.url) || frame.loaderIdentifier !== framePayload.loaderId) {
                // Navigations like back/forward do not have provisional loads, so create a new main resource here.
                mainResource = new WI.Resource(framePayload.url, {
                    mimeType: framePayload.mimeType,
                    loaderIdentifier: framePayload.loaderId,
                });
            } else {
                // The main resource is already correct, so reuse it.
                mainResource = frame.mainResource;
            }

            frame.initialize(framePayload.name, framePayload.securityOrigin, framePayload.loaderId, mainResource);
        }

        // Both commitProvisionalLoad() and initialize() clear the frame's execution contexts, which
        // would discard anything adopted while the frame was created above. Re-adopt now that the
        // navigation has settled.
        this._associateTargetExecutionContextsWithFrame(frame);

        var oldMainFrame = this._mainFrame;

        if (framePayload.parentId) {
            var parentFrame = this.frameForIdentifier(framePayload.parentId);
            console.assert(parentFrame);

            if (frame === this._mainFrame)
                this._mainFrame = null;

            if (frame.parentFrame !== parentFrame)
                parentFrame.addChildFrame(frame);
        } else {
            if (frame.parentFrame)
                frame.parentFrame.removeChildFrame(frame);
            this._mainFrame = frame;
        }

        if (this._mainFrame !== oldMainFrame)
            this._mainFrameDidChange(oldMainFrame);

        if (frameWasLoadedInstantly)
            frame.mainResource.markAsFinished();

        // Under Site Isolation, a document restored from the back/forward cache brings back subframes that no event describes,
        // and initialize() above detached them.
        if (!framePayload.parentId)
            this._requestAggregatedResourceTree();
    }

    frameDidAttach(frameIdentifier, parentFrameIdentifier)
    {
        if (this._waitingForMainFrameResourceTreePayload)
            return;

        if (!parentFrameIdentifier)
            return;

        this._parentFrameIdentifierForAttachedFrameMap.set(frameIdentifier, parentFrameIdentifier);

        let frame = this.frameForIdentifier(frameIdentifier);
        if (frame)
            this._addFrameToAttachedParentFrame(frame);
    }

    frameDidDetach(frameId)
    {
        // Ignore this while waiting for the whole frame/resource tree.
        if (this._waitingForMainFrameResourceTreePayload)
            return;

        this._parentFrameIdentifierForAttachedFrameMap.delete(frameId);

        var frame = this.frameForIdentifier(frameId);
        if (!frame)
            return;

        frame.releaseDisplayName();

        if (frame.parentFrame)
            frame.parentFrame.removeChildFrame(frame);

        this._frameIdentifierMap.delete(frame.id);

        var oldMainFrame = this._mainFrame;

        if (frame === this._mainFrame)
            this._mainFrame = null;

        frame.clearExecutionContexts();

        this.dispatchEventToListeners(WI.NetworkManager.Event.FrameWasRemoved, {frame});

        if (this._mainFrame !== oldMainFrame)
            this._mainFrameDidChange(oldMainFrame);
    }

    // NetworkObserver

    resourceRequestWillBeSent(requestIdentifier, frameIdentifier, loaderIdentifier, request, type, redirectResponse, timestamp, walltime, initiator, targetId)
    {
        const isFirst = true;
        let deferred = this._deferNetworkEventIfNeeded(requestIdentifier, isFirst, (args) => {
            this.resourceRequestWillBeSent(args.requestIdentifier, args.frameIdentifier, args.loaderIdentifier, args.request, args.type, args.redirectResponse, args.timestamp, args.walltime, args.initiator, args.targetId);
        }, {frameIdentifier, loaderIdentifier, request, type, redirectResponse, timestamp, walltime, initiator, targetId});
        if (deferred)
            return;

        var elapsedTime = WI.timelineManager.computeElapsedTime(timestamp);
        let resource = this._resourceRequestIdentifierMap.get(requestIdentifier);
        if (resource) {
            // This is an existing request which is being redirected, update the resource.
            // A frame has another identifier in each process, and a redirect can move a document navigation to another process.
            console.assert(resource.parentFrame?.id === frameIdentifier || resource.target?.identifier === targetId || (resource.type === WI.Resource.Type.Document && (resource === resource.parentFrame?.provisionalMainResource || resource === resource.parentFrame?.mainResource)));
            console.assert(resource.loaderIdentifier === loaderIdentifier);
            resource.updateForRedirectResponse(request, redirectResponse, elapsedTime, walltime);
            return;
        }

        // This is a new request, make a new resource and add it to the right frame.
        resource = this._addNewResourceToFrameOrTarget(request.url, frameIdentifier, {
            type,
            loaderIdentifier,
            targetId,
            requestIdentifier,
            requestMethod: request.method,
            requestHeaders: request.headers,
            requestData: request.postData,
            requestSentTimestamp: elapsedTime,
            requestSentWalltime: walltime,
            referrerPolicy: request.referrerPolicy,
            integrity: request.integrity,
            initiatorStackTrace: this._initiatorStackTraceFromPayload(initiator, frameIdentifier),
            initiatorSourceCodeLocation: this._initiatorSourceCodeLocationFromPayload(initiator),
            initiatorNode: this._initiatorNodeFromPayload(initiator),
        });

        // Associate the resource with the requestIdentifier so it can be found in future loading events.
        this._resourceRequestIdentifierMap.set(requestIdentifier, resource);
    }

    webSocketCreated(requestId, url, frameId, loaderId)
    {
        // COMPATIBILITY (macOS X.Y, iOS X.Y): Network.webSocketCreated did not have "frameId" or "loaderId" parameters.
        this._webSocketCreationInfo.set(requestId, {url, frameId: frameId || null, loaderId: loaderId || null});
    }

    webSocketWillSendHandshakeRequest(requestId, timestamp, walltime, request)
    {
        let creationInfo = this._webSocketCreationInfo.get(requestId);
        console.assert(creationInfo);
        if (!creationInfo)
            return;

        // Under Site Isolation the backend reports the frame whose document opened the socket, which may be a
        // cross-origin frame hosted in another process. Without it, fall back to the main frame.
        // FIXME: <webkit.org/b/168475> Web Inspector: Correctly display worker's WebSockets
        let frame = null;
        if (creationInfo.frameId) {
            frame = this.frameForIdentifier(creationInfo.frameId);
            if (!frame && creationInfo.frameId.startsWith("frame-"))
                frame = this._createPlaceholderFrame(creationInfo.frameId, creationInfo.loaderId);
        }
        if (!frame)
            frame = this._mainFrame;
        console.assert(frame);
        if (!frame)
            return;

        let resource = new WI.WebSocketResource(creationInfo.url, {
            loaderIdentifier: creationInfo.loaderId || frame.id,
            requestIdentifier: requestId,
            requestHeaders: request.headers,
            timestamp,
            walltime,
            requestSentTimestamp: WI.timelineManager.computeElapsedTime(timestamp),
        });

        frame.addResource(resource);

        this._resourceRequestIdentifierMap.set(requestId, resource);
    }

    webSocketHandshakeResponseReceived(requestId, timestamp, response)
    {
        let resource = this._resourceRequestIdentifierMap.get(requestId);
        console.assert(resource);
        if (!resource)
            return;

        resource.readyState = WI.WebSocketResource.ReadyState.Open;

        let elapsedTime = WI.timelineManager.computeElapsedTime(timestamp);

        // FIXME: <webkit.org/b/169166> Web Inspector: WebSockets: Implement timing information
        let responseTiming = response.timing || null;

        resource.updateForResponse(resource.url, resource.mimeType, resource.type, response.headers, response.status, response.statusText, elapsedTime, responseTiming);

        resource.markAsFinished(elapsedTime);
    }

    webSocketFrameReceived(requestId, timestamp, response)
    {
        this._webSocketFrameReceivedOrSent(requestId, timestamp, response);
    }

    webSocketFrameSent(requestId, timestamp, response)
    {
        this._webSocketFrameReceivedOrSent(requestId, timestamp, response);
    }

    webSocketClosed(requestId, timestamp)
    {
        let resource = this._resourceRequestIdentifierMap.get(requestId);
        console.assert(resource);
        if (!resource)
            return;

        resource.readyState = WI.WebSocketResource.ReadyState.Closed;

        let elapsedTime = WI.timelineManager.computeElapsedTime(timestamp);
        resource.markAsFinished(elapsedTime);

        this._webSocketCreationInfo.delete(requestId);
        this._resourceRequestIdentifierMap.delete(requestId);
    }

    _webSocketFrameReceivedOrSent(requestId, timestamp, response)
    {
        let resource = this._resourceRequestIdentifierMap.get(requestId);
        console.assert(resource);
        if (!resource)
            return;

        // Data going from the client to the server is always masked.
        let isOutgoing = !!response.mask;

        let {payloadData, payloadLength, opcode} = response;
        let elapsedTime = WI.timelineManager.computeElapsedTime(timestamp);

        resource.addFrame(payloadData, payloadLength, isOutgoing, opcode, timestamp, elapsedTime);
    }

    resourceRequestWasServedFromMemoryCache(requestIdentifier, frameIdentifier, loaderIdentifier, cachedResourcePayload, timestamp, initiator)
    {
        // Ignore this while waiting for the whole frame/resource tree.
        if (this._waitingForMainFrameResourceTreePayload)
            return;

        console.assert(!this._resourceRequestIdentifierMap.has(requestIdentifier));

        let elapsedTime = WI.timelineManager.computeElapsedTime(timestamp);
        let response = cachedResourcePayload.response;
        const responseSource = InspectorBackend.Enum.Network.ResponseSource.MemoryCache;

        let resource = this._addNewResourceToFrameOrTarget(cachedResourcePayload.url, frameIdentifier, {
            type: cachedResourcePayload.type,
            loaderIdentifier,
            requestIdentifier,
            requestMethod: WI.HTTPUtilities.RequestMethod.GET,
            requestSentTimestamp: elapsedTime,
            initiatorStackTrace: this._initiatorStackTraceFromPayload(initiator, frameIdentifier),
            initiatorSourceCodeLocation: this._initiatorSourceCodeLocationFromPayload(initiator),
            initiatorNode: this._initiatorNodeFromPayload(initiator),
        });
        resource.updateForResponse(cachedResourcePayload.url, response.mimeType, cachedResourcePayload.type, response.headers, response.status, response.statusText, elapsedTime, response.timing, responseSource, response.security);
        resource.increaseSize(cachedResourcePayload.bodySize, elapsedTime);
        resource.increaseTransferSize(cachedResourcePayload.bodySize);
        resource.setCachedResponseBodySize(cachedResourcePayload.bodySize);
        resource.markAsFinished(elapsedTime);

        console.assert(resource.cached, "This resource should be classified as cached since it was served from the MemoryCache", resource);

        if (cachedResourcePayload.sourceMapURL)
            this.downloadSourceMap(cachedResourcePayload.sourceMapURL, resource.url, resource);

        // No need to associate the resource with the requestIdentifier, since this is the only event
        // sent for memory cache resource loads.
    }

    resourceRequestDidReceiveResponse(requestIdentifier, frameIdentifier, loaderIdentifier, type, response, timestamp)
    {
        const isFirst = false;
        let deferred = this._deferNetworkEventIfNeeded(requestIdentifier, isFirst, (args) => {
            this.resourceRequestDidReceiveResponse(args.requestIdentifier, args.frameIdentifier, args.loaderIdentifier, args.type, args.response, args.timestamp);
        }, {frameIdentifier, loaderIdentifier, type, response, timestamp});
        if (deferred)
            return;

        var elapsedTime = WI.timelineManager.computeElapsedTime(timestamp);
        let resource = this._resourceRequestIdentifierMap.get(requestIdentifier);

        // We might not have a resource if the inspector was opened during the page load (after resourceRequestWillBeSent is called).
        // We don't want to assert in this case since we do likely have the resource, via Page.getResourceTree. The Resource
        // just doesn't have a requestIdentifier for us to look it up, but we can try to look it up by its URL.
        if (!resource) {
            var frame = this.frameForIdentifier(frameIdentifier);
            if (frame)
                resource = frame.resourcesForURL(response.url).firstValue;

            // If we find the resource this way we had marked it earlier as finished via Page.getResourceTree.
            // Associate the resource with the requestIdentifier so it can be found in future loading events.
            // and roll it back to an unfinished state, we know now it is still loading.
            if (resource) {
                this._resourceRequestIdentifierMap.set(requestIdentifier, resource);
                resource.revertMarkAsFinished();
            }
        }

        // If we haven't found an existing Resource by now, then it is a resource that was loading when the inspector
        // opened and we just missed the resourceRequestWillBeSent for it. So make a new resource and add it.
        if (!resource) {
            resource = this._addNewResourceToFrameOrTarget(response.url, frameIdentifier, {
                type,
                loaderIdentifier,
                requestIdentifier,
                requestHeaders: response.requestHeaders,
                requestSentTimestamp: elapsedTime,
            });

            // Associate the resource with the requestIdentifier so it can be found in future loading events.
            this._resourceRequestIdentifierMap.set(requestIdentifier, resource);
        }

        resource.updateForResponse(response.url, response.mimeType, type, response.headers, response.status, response.statusText, elapsedTime, response.timing, response.source, response.security);
    }

    resourceRequestDidReceiveData(requestIdentifier, dataLength, encodedDataLength, timestamp)
    {
        const isFirst = false;
        let deferred = this._deferNetworkEventIfNeeded(requestIdentifier, isFirst, (args) => {
            this.resourceRequestDidReceiveData(args.requestIdentifier, args.dataLength, args.encodedDataLength, args.timestamp);
        }, {dataLength, encodedDataLength, timestamp});
        if (deferred)
            return;

        let resource = this._resourceRequestIdentifierMap.get(requestIdentifier);
        var elapsedTime = WI.timelineManager.computeElapsedTime(timestamp);

        // We might not have a resource if the inspector was opened during the page load (after resourceRequestWillBeSent is called).
        // We don't want to assert in this case since we do likely have the resource, via Page.getResourceTree. The Resource
        // just doesn't have a requestIdentifier for us to look it up.
        if (!resource)
            return;

        resource.increaseSize(dataLength, elapsedTime);

        if (encodedDataLength !== -1)
            resource.increaseTransferSize(encodedDataLength);
    }

    resourceRequestDidFinishLoading(requestIdentifier, timestamp, sourceMapURL, metrics)
    {
        const isFirst = false;
        let deferred = this._deferNetworkEventIfNeeded(requestIdentifier, isFirst, (args) => {
            this.resourceRequestDidFinishLoading(args.requestIdentifier, args.timestamp, args.sourceMapURL, args.metrics);
        }, {timestamp, sourceMapURL, metrics});
        if (deferred)
            return;

        // By now we should always have the Resource. Either it was fetched when the inspector first opened with
        // Page.getResourceTree, or it was a currently loading resource that we learned about in resourceRequestDidReceiveResponse.
        let resource = this._resourceRequestIdentifierMap.get(requestIdentifier);
        console.assert(resource);
        if (!resource)
            return;

        if (metrics)
            resource.updateWithMetrics(metrics);

        let elapsedTime = WI.timelineManager.computeElapsedTime(timestamp);
        resource.markAsFinished(elapsedTime);

        if (sourceMapURL)
            this.downloadSourceMap(sourceMapURL, resource.url, resource);

        this._resourceRequestIdentifierMap.delete(requestIdentifier);
    }

    resourceRequestDidFailLoading(requestIdentifier, canceled, timestamp, errorText)
    {
        const isFirst = false;
        let deferred = this._deferNetworkEventIfNeeded(requestIdentifier, isFirst, (args) => {
            this.resourceRequestDidFailLoading(args.requestIdentifier, args.canceled, args.timestamp, args.errorText);
        }, {canceled, timestamp, errorText});
        if (deferred)
            return;

        // By now we should always have the Resource. Either it was fetched when the inspector first opened with
        // Page.getResourceTree, or it was a currently loading resource that we learned about in resourceRequestDidReceiveResponse.
        let resource = this._resourceRequestIdentifierMap.get(requestIdentifier);
        console.assert(resource);
        if (!resource)
            return;

        let elapsedTime = WI.timelineManager.computeElapsedTime(timestamp);
        resource.markAsFailed(canceled, elapsedTime, errorText);

        if (resource.parentFrame && resource === resource.parentFrame.provisionalMainResource)
            resource.parentFrame.clearProvisionalLoad();

        this._resourceRequestIdentifierMap.delete(requestIdentifier);
        this._lastFailedResource = resource;
    }

    async requestIntercepted(target, requestId, request)
    {
        for (let localResourceOverride of this.localResourceOverridesForURL(request.url)) {
            if (localResourceOverride.disabled)
                continue;

            if (localResourceOverride.networkStage !== WI.NetworkManager.NetworkStage.Request)
                continue;

            let isPassthrough = localResourceOverride.isPassthrough;
            let originalHeaders = isPassthrough ? request.headers : {};

            let localResource = localResourceOverride.localResource;
            await localResource.requestContent();

            let revision = localResource.currentRevision;

            switch (localResourceOverride.type) {
            case WI.LocalResourceOverride.InterceptType.Block:
                target.NetworkAgent.interceptRequestWithError.invoke({
                    requestId,
                    errorType: localResourceOverride.resourceErrorType,
                });
                return;

            case WI.LocalResourceOverride.InterceptType.Request: {
                let method = localResource.requestMethod ?? (isPassthrough ? request.method : "");
                target.NetworkAgent.interceptWithRequest.invoke({
                    requestId,
                    url: localResourceOverride.generateRequestRedirectURL(request.url) ?? undefined,
                    method,
                    headers: {...originalHeaders, ...localResource.requestHeaders},
                    postData: (function() {
                        if (method && WI.HTTPUtilities.RequestMethodsWithBody.has(method)) {
                            if (localResource.requestData ?? false)
                                return btoa(localResource.requestData);
                            if (isPassthrough)
                                return request.data;
                        }
                        return undefined;
                    })(),
                });
                return;
            }

            case WI.LocalResourceOverride.InterceptType.ResponseSkippingNetwork:
                console.assert(revision.mimeType === localResource.mimeType);
                target.NetworkAgent.interceptRequestWithResponse.invoke({
                    requestId,
                    content: revision.content,
                    base64Encoded: !!revision.base64Encoded,
                    mimeType: revision.mimeType ?? "text/plain",
                    status: !isNaN(localResource.statusCode) ? localResource.statusCode : 200,
                    statusText: (function() {
                        if (localResource.statusText ?? false)
                            return localResource.statusText;

                        if (!isNaN(localResource.statusCode))
                            return WI.HTTPUtilities.statusTextForStatusCode(localResource.statusCode);

                        return WI.HTTPUtilities.statusTextForStatusCode(200);
                    })(),
                    headers: {...originalHeaders, ...localResource.responseHeaders},
                });
                return;
            }
        }

        // It's possible for a response regex override to overlap a request regex override, in
        // which case we should silently continue the request if the response regex override was
        // used instead (e.g. it was added first).
        target.NetworkAgent.interceptContinue.invoke({
            requestId,
            stage: WI.NetworkManager.NetworkStage.Request,
        });
    }

    async responseIntercepted(target, requestId, response)
    {
        for (let localResourceOverride of this.localResourceOverridesForURL(response.url)) {
            if (localResourceOverride.disabled)
                continue;

            if (localResourceOverride.networkStage !== WI.NetworkManager.NetworkStage.Response)
                continue;

            let isPassthrough = localResourceOverride.isPassthrough;
            let originalHeaders = isPassthrough ? response.headers : {};

            let localResource = localResourceOverride.localResource;
            await localResource.requestContent();

            let revision = localResource.currentRevision;

            switch (localResourceOverride.type) {
            case WI.LocalResourceOverride.InterceptType.Response:
                console.assert(revision.mimeType === localResource.mimeType);
                target.NetworkAgent.interceptWithResponse.invoke({
                    requestId,
                    content: revision.content,
                    base64Encoded: !!revision.base64Encoded,
                    mimeType: revision.mimeType ?? (isPassthrough ? response.mimeType : "text/plain"),
                    status: (function() {
                        if (!isNaN(localResource.statusCode))
                            return localResource.statusCode;

                        if (isPassthrough)
                            return response.status;

                        return 200;
                    })(),
                    statusText: (function() {
                        if (localResource.statusText ?? false)
                            return localResource.statusText;

                        if (isPassthrough)
                            return response.statusText;

                        if (!isNaN(localResource.statusCode))
                            return WI.HTTPUtilities.statusTextForStatusCode(localResource.statusCode);

                        return WI.HTTPUtilities.statusTextForStatusCode(200);
                    })(),
                    headers: {...originalHeaders, ...localResource.responseHeaders},
                });
                return;

            case WI.LocalResourceOverride.InterceptType.ResponseMappedDirectory: {
                let subpath = localResourceOverride.generateSubpathForMappedDirectory(WI.urlWithoutUserQueryOrFragment(response.url));
                let content = await localResource.requestContentFromMappedDirectory(subpath);
                if (typeof content === "string") {
                    let mimeType = WI.mimeTypeForFileExtension(WI.fileExtensionForURL(response.url));
                    target.NetworkAgent.interceptWithResponse.invoke({
                        requestId,
                        content,
                        base64Encoded: !WI.shouldTreatMIMETypeAsText(mimeType),
                        mimeType,
                        status: (function() {
                            if (response.status < 400)
                                return response.status;
                            return 200;
                        })(),
                        statusText: (function() {
                            if (response.status < 400) {
                                if (response.statusText)
                                    return response.statusText;
                                return WI.HTTPUtilities.statusTextForStatusCode(response.status);
                            }
                            return WI.HTTPUtilities.statusTextForStatusCode(200);
                        })(),
                    });
                } else {
                    // Be lenient by allowing for a very general directory mapping to not have to
                    // contain files for every single possible request that could be intercepted.
                    target.NetworkAgent.interceptContinue.invoke({
                        requestId,
                        stage: WI.NetworkManager.NetworkStage.Response,
                    });
                }
                return;
            }
            }
        }

        // It's possible for a request regex override to overlap a response regex override, in
        // which case we should silently continue the response if the request regex override was
        // used instead (e.g. it was added first).
        target.NetworkAgent.interceptContinue.invoke({
            requestId,
            stage: WI.NetworkManager.NetworkStage.Response,
        });
    }

    // RuntimeObserver

    executionContextCreated(target, payload)
    {
        let type = WI.ExecutionContext.typeFromPayload(payload);

        // A context identifier is only meaningful to the agent that minted it.
        let executionContext = new WI.ExecutionContext(target, payload.id, type, payload.name, payload.frameId);

        if (target instanceof WI.FrameTarget)
            target.addExecutionContext(executionContext);

        // If the frame is not known yet, _associateTargetExecutionContextsWithFrame files the context
        // once it is. FIXME: <webkit.org/b/325086> A frame nested inside an out-of-process frame is
        // never added to the frame map, so its frame target is the only record of this context.
        let frame = this.frameForIdentifier(payload.frameId);
        if (frame)
            frame.addExecutionContext(executionContext);
    }

    executionContextDestroyed(target, executionContextId)
    {
        // Match by target and identifier, not by object: re-enabling Runtime announces each context again
        // as a new object. Remove it from its frame first, so a listener of either removal that picks a
        // replacement context cannot pick this one.
        for (let frame of this._frameIdentifierMap.values()) {
            if (frame.removeExecutionContextWithIdentifier(target, executionContextId))
                break;
        }

        if (target instanceof WI.FrameTarget)
            target.removeExecutionContextWithIdentifier(executionContextId);
    }

    // Private

    _handleResourceCachingDisabledSettingChanged(event)
    {
        for (let target of this._networkTargets()) {
            if (target.hasCommand("Network.setResourceCachingDisabled"))
                target.NetworkAgent.setResourceCachingDisabled(WI.settings.resourceCachingDisabled.value);
        }
    }

    _handleClearNetworkOnNavigateSettingChanged(event)
    {
        for (let target of this._networkTargets()) {
            // COMPATIBILITY (macOS 26.4, iOS 26.4): Network.setClearResourceDataOnNavigate did not exist yet.
            if (target.hasCommand("Network.setClearResourceDataOnNavigate"))
                target.NetworkAgent.setClearResourceDataOnNavigate(WI.settings.clearNetworkOnNavigate.value);
        }
    }

    _associateTargetExecutionContextsWithFrame(frame)
    {
        // A frame target reports its realm as soon as the document's window object is set up, which
        // can precede the Page.getResourceTree or Page.frameNavigated that tells the frontend the
        // frame exists, and the report is never repeated. So the frame has to go and collect it. Safe to call repeatedly:
        // a frame target's list holds only its current realms, and Frame.addExecutionContext
        // ignores a context the frame already has.
        for (let target of WI.targetManager.targets) {
            if (!(target instanceof WI.FrameTarget))
                continue;

            for (let executionContext of target.executionContextList.contexts) {
                if (executionContext.frameId === frame.id)
                    frame.addExecutionContext(executionContext);
            }
        }
    }

    _disassociateTargetExecutionContextsFromFrame(target, frame)
    {
        let contexts = frame.executionContextList.contexts;
        if (!contexts.some((context) => context.target === target))
            return;

        let survivors = contexts.filter((context) => context.target !== target);
        frame.clearExecutionContexts();
        for (let context of survivors)
            frame.addExecutionContext(context);
    }

    _addFrameToAttachedParentFrame(frame)
    {
        let parentFrameIdentifier = this._parentFrameIdentifierForAttachedFrameMap.get(frame.id);
        if (!parentFrameIdentifier)
            return;

        let parentFrame = this.frameForIdentifier(parentFrameIdentifier);
        if (!parentFrame || parentFrame === frame || frame.parentFrame === parentFrame)
            return;

        parentFrame.addChildFrame(frame);
    }

    _createPlaceholderFrame(frameIdentifier, loaderIdentifier, frameOptions = {})
    {
        let mainResource = new WI.Resource("about:blank");
        let frame = new WI.Frame(frameIdentifier, frameOptions.name, frameOptions.securityOrigin, loaderIdentifier, mainResource);
        this._frameIdentifierMap.set(frame.id, frame);
        this._associateTargetExecutionContextsWithFrame(frame);
        mainResource.markAsFinished();
        if (this._mainFrame)
            this._mainFrame.addChildFrame(frame);
        this._dispatchFrameWasAddedEvent(frame);
        return frame;
    }

    _addNewResourceToFrameOrTarget(url, frameIdentifier, resourceOptions = {}, frameOptions = {})
    {
        console.assert(!this._waitingForMainFrameResourceTreePayload);

        let resource;

        if (!frameIdentifier && resourceOptions.targetId) {
            // This is a new resource for a ServiceWorker target.
            console.assert(WI.sharedApp.debuggableType === WI.DebuggableType.ServiceWorker);
            console.assert(resourceOptions.targetId === WI.mainTarget.identifier);
            resource = new WI.Resource(url, resourceOptions);
            resource.target.addResource(resource);
            return resource;
        }

        let frame = this.frameForIdentifier(frameIdentifier);

        // Under Site Isolation, cross-origin iframe frames may not be in the frame map. They don't appear
        // in the page target's getResourceTree (a RemoteFrame is reported as a placeholder with no
        // subresources) or in Page.frameNavigated (RemoteFrame, not LocalFrame), and Page.frameDetached
        // removes any stubs during the provisional frame commit lifecycle. The aggregated cross-process
        // tree fills those gaps, but live events can arrive before it has been merged, so still create a
        // stub frame on demand: the resource is then added as a subresource (firing ResourceWasAdded)
        // rather than being treated as the main resource of a brand-new frame (firing FrameWasAdded).
        // A document request is the frame's own load, so it takes the new-frame path below instead.
        let isDocument = resourceOptions.type === InspectorBackend.Enum.Page.ResourceType.Document;
        if (!frame && !isDocument && frameIdentifier.startsWith("frame-"))
            frame = this._createPlaceholderFrame(frameIdentifier, resourceOptions.loaderIdentifier, frameOptions);

        if (frame) {
            if (isDocument && frame.provisionalMainResource && frame.provisionalMainResource.url === url && frame.provisionalLoaderIdentifier === resourceOptions.loaderIdentifier)
                resource = frame.provisionalMainResource;
            else {
                resource = new WI.Resource(url, resourceOptions);
                if (resource.target === WI.pageTarget)
                    this._addResourceToFrame(frame, resource);
                else if (resource.target)
                    resource.target.addResource(resource);
                else
                    this._addOrphanedResource(resource, resourceOptions.targetId);
            }
        } else {
            // This is a new request for a new frame, which is always the main resource.
            console.assert(WI.sharedApp.debuggableType !== WI.DebuggableType.ServiceWorker);
            console.assert(!resourceOptions.targetId);
            resource = new WI.Resource(url, resourceOptions);
            frame = new WI.Frame(frameIdentifier, frameOptions.name, frameOptions.securityOrigin, resourceOptions.loaderIdentifier, resource);
            this._frameIdentifierMap.set(frame.id, frame);
            this._associateTargetExecutionContextsWithFrame(frame);
            this._addFrameToAttachedParentFrame(frame);

            // If we don't have a main frame, assume this is it. This can change later in
            // frameDidNavigate when the parent frame is known.
            if (!this._mainFrame) {
                this._mainFrame = frame;
                this._mainFrameDidChange(null);
            }

            this._dispatchFrameWasAddedEvent(frame);
        }

        console.assert(resource);

        return resource;
    }

    _addResourceToFrame(frame, resource)
    {
        console.assert(!this._waitingForMainFrameResourceTreePayload);
        if (this._waitingForMainFrameResourceTreePayload)
            return;

        console.assert(frame);
        console.assert(resource);

        // A document request starts the frame's next load even when the frame doesn't know its current loader yet.
        let startsNewLoad = frame.loaderIdentifier || resource.type === WI.Resource.Type.Document;
        if (resource.loaderIdentifier !== frame.loaderIdentifier && startsNewLoad && !frame.provisionalLoaderIdentifier) {
            // This is the start of a provisional load which happens before frameDidNavigate is called.
            // This resource will be the new mainResource if frameDidNavigate is called.
            frame.startProvisionalLoad(resource);
            return;
        }

        // FIXME: Under Site Isolation, RemoteFrame stubs from Page.getResourceTree have no
        // loaderIdentifier because the DocumentLoader lives in a different WebContent process.
        // Once ProxyingPageAgent or frame target lifecycle reports the real loaderId, this
        // workaround can be removed. rdar://170087346
        if (!frame.loaderIdentifier && resource.loaderIdentifier)
            frame._loaderIdentifier = resource.loaderIdentifier;

        // This is just another resource, either for the main loader or the provisional loader.
        console.assert(resource.loaderIdentifier === frame.loaderIdentifier || resource.loaderIdentifier === frame.provisionalLoaderIdentifier);
        frame.addResource(resource);
    }

    _addResourceToTarget(target, resource)
    {
        console.assert(target !== WI.pageTarget);
        console.assert(resource);

        target.addResource(resource);
    }

    _initiatorStackTraceFromPayload(initiatorPayload, frameIdentifier)
    {
        if (!initiatorPayload)
            return null;

        let stackTrace = initiatorPayload.stackTrace;
        if (!stackTrace)
            return null;

        // COMPATIBILITY (macOS 13.0, iOS 16.0): `stackTrace` was an array of `Console.CallFrame`.
        if (Array.isArray(stackTrace))
            stackTrace = {callFrames: stackTrace};

        // FIXME: <https://webkit.org/b/333935> Some frames still resolve against the wrong target.
        let target = this.frameForIdentifier(frameIdentifier)?.pageExecutionContext?.target || WI.assumingMainTarget();
        return WI.StackTrace.fromPayload(target, stackTrace);
    }

    _initiatorSourceCodeLocationFromPayload(initiatorPayload)
    {
        if (!initiatorPayload)
            return null;

        var url = null;
        var lineNumber = NaN;
        var columnNumber = 0;

        // COMPATIBILITY (macOS 13.0, iOS 16.0): `stackTrace` was an array of `Console.CallFrame`.
        let callFramesPayload = Array.isArray(initiatorPayload.stackTrace) ? initiatorPayload.stackTrace : initiatorPayload.stackTrace?.callFrames;
        if (callFramesPayload?.length) {
            for (let callFramePayload of callFramesPayload) {
                if (!callFramePayload.url || callFramePayload.url === "[native code]")
                    continue;

                url = callFramePayload.url;

                // The lineNumber is 1-based, but we expect 0-based.
                lineNumber = callFramePayload.lineNumber - 1;

                columnNumber = callFramePayload.columnNumber;

                break;
            }
        } else if (initiatorPayload.url) {
            url = initiatorPayload.url;

            // The lineNumber is 1-based, but we expect 0-based.
            lineNumber = initiatorPayload.lineNumber - 1;
        }

        if (!url || isNaN(lineNumber) || lineNumber < 0)
            return null;

        let sourceCode = WI.networkManager.resourcesForURL(url).firstValue;
        if (!sourceCode)
            sourceCode = WI.debuggerManager.scriptsForURL(url, WI.mainTarget)[0];

        if (!sourceCode)
            return null;

        return sourceCode.createSourceCodeLocation(lineNumber, columnNumber);
    }

    _initiatorNodeFromPayload(initiatorPayload)
    {
        return WI.domManager.nodeForId(initiatorPayload.nodeId);
    }

    _processServiceWorkerConfiguration(error, initializationPayload)
    {
        console.assert(this._waitingForMainFrameResourceTreePayload);
        this._waitingForMainFrameResourceTreePayload = false;

        if (error) {
            WI.reportInternalError(error);
            return;
        }

        console.assert(initializationPayload.targetId.startsWith("serviceworker:"));

        WI.mainTarget.identifier = initializationPayload.targetId;
        WI.mainTarget.name = initializationPayload.url;

        // Create a main resource with this content in case the content never shows up as a WI.Script.
        const sourceURL = null;
        const sourceType = WI.Script.SourceType.Program;
        let script = new WI.LocalScript(WI.mainTarget, initializationPayload.url, sourceURL, sourceType, initializationPayload.content);
        WI.mainTarget.mainResource = script;

        InspectorBackend.runAfterPendingDispatches(() => {
            if (WI.mainTarget.mainResource === script) {
                // We've now received all the scripts, if we don't have a better main resource use this LocalScript.
                WI.debuggerManager.dataForTarget(WI.mainTarget).addScript(script);
                WI.debuggerManager.dispatchEventToListeners(WI.DebuggerManager.Event.ScriptAdded, {script});
            }
        });
    }

    _processMainFrameResourceTreePayload(error, mainFramePayload)
    {
        console.assert(this._waitingForMainFrameResourceTreePayload);
        this._waitingForMainFrameResourceTreePayload = false;

        let networkEvents = this._networkEventsDuringPageTargetTransition;
        this._networkEventsDuringPageTargetTransition = new Multimap;

        if (error) {
            WI.reportInternalError(error);
            return;
        }

        console.assert(mainFramePayload);
        console.assert(mainFramePayload.frame);

        let resourcesBeforePageTargetTransition = this._resourceRequestIdentifierMap;
        this._resourceRequestIdentifierMap = new Map;
        this._lastFailedResource = null;
        this._frameIdentifierMap = new Map;
        this._parentFrameIdentifierForAttachedFrameMap = new Map;

        var oldMainFrame = this._mainFrame;

        let mainResource = this._mainResourceFromNetworkEventsDuringPageTargetTransition(networkEvents, mainFramePayload.frame, oldMainFrame?.provisionalMainResource, resourcesBeforePageTargetTransition);
        this._mainFrame = this._addFrameTreeFromFrameResourceTreePayload(mainFramePayload, true, mainResource);

        if (this._mainFrame !== oldMainFrame)
            this._mainFrameDidChange(oldMainFrame);

        // Emulate a main resource change within this page even though we are swapping out main frames.
        // This is because many managers listen only for main resource change events to perform work,
        // but they don't listen for main frame changes.
        if (this._transitioningPageTarget) {
            this._transitioningPageTarget = false;

            // Every target of the previous page is gone by now, so these are the new page's targets, including the main frame's
            // (created before the page target commits). They may have reported their state before this emulated change.
            this._mainFrame._dispatchMainResourceDidChangeEvent(oldMainFrame.mainResource, {newPageTargets: new Set(WI.targets)});
        }

        if (this._needsAggregatedResourceTreeMerge) {
            this._needsAggregatedResourceTreeMerge = false;
            this._requestAggregatedResourceTree();
        }
    }

    // Only served once ProxyingPageAgent is live, which the first Frame target signals; see initializeTarget.
    _requestAggregatedResourceTree()
    {
        if (!this._enabledPageForSiteIsolation)
            return;

        if (!WI.backendTarget || !WI.backendTarget.hasDomain("Page"))
            return;

        // A main frame commit requests the tree again, and ProxyingPageAgent gathers replies from several processes, so an
        // older request can reply after a newer commit. Only the latest request describes the current document.
        let generation = ++this._aggregatedResourceTreeRequestGeneration;
        WI.backendTarget.PageAgent.getResourceTree((error, mainFramePayload) => {
            if (generation !== this._aggregatedResourceTreeRequestGeneration)
                return;
            this._mergeAggregatedResourceTreePayload(error, mainFramePayload);
        });
    }

    // Returns true if the event is deferred, or dropped, until the page target transitions.
    _deferNetworkEventIfNeeded(requestIdentifier, isFirst, callback, args)
    {
        let discardedEvents = null;
        if (this._networkEventsOfDiscardedProvisionalPage.has(requestIdentifier)) {
            // A redirect can continue a discarded provisional page's load in another process under the same requestId.
            if (!isFirst || args.type !== InspectorBackend.Enum.Page.ResourceType.Document || !args.redirectResponse)
                return true;
            discardedEvents = this._networkEventsOfDiscardedProvisionalPage.take(requestIdentifier);
        }

        if (this._waitingForMainFrameResourceTreePayload) {
            if (discardedEvents) {
                for (let networkEvent of discardedEvents) {
                    if (networkEvent.isFirst)
                        this._deferNetworkEventDuringPageTargetTransition(requestIdentifier, networkEvent.isFirst, networkEvent.callback, networkEvent.args);
                }
            }

            this._deferNetworkEventDuringPageTargetTransition(requestIdentifier, isFirst, callback, args);
            return true;
        }

        if (this._isNetworkEventForProvisionalPage(requestIdentifier, isFirst, args)) {
            if (discardedEvents) {
                for (let networkEvent of discardedEvents) {
                    if (networkEvent.isFirst)
                        this._networkEventsForProvisionalPage.add(requestIdentifier, networkEvent);
                }
            }

            this._networkEventsForProvisionalPage.add(requestIdentifier, { isFirst, callback, args });
            return true;
        }

        if (discardedEvents) {
            for (let networkEvent of discardedEvents) {
                if (networkEvent.isFirst)
                    networkEvent.callback({ requestIdentifier, ...networkEvent.args, frameIdentifier: args.frameIdentifier });
            }
        }

        return false;
    }

    // Under Site Isolation, Network events come through the backend target, which doesn't hold them until the
    // provisional page target commits, so the request of the new main document arrives before the transition.
    _isNetworkEventForProvisionalPage(requestIdentifier, isFirst, args)
    {
        if (this._networkEventsForProvisionalPage.has(requestIdentifier))
            return true;

        if (!this._enabledNetworkForSiteIsolation)
            return false;

        if (!isFirst || args.type !== InspectorBackend.Enum.Page.ResourceType.Document)
            return false;

        // A redirect that moves an existing load to another process keeps its requestIdentifier and updates the
        // existing resource in place rather than waiting for the provisional page to commit.
        if (this._resourceRequestIdentifierMap.has(requestIdentifier))
            return false;

        // A request for a known or attached frame isn't for the new main frame. Protocol frame identifiers include the
        // hosting process, so the new main frame is unknown here even when the new process keeps the main frame.
        if (this.frameForIdentifier(args.frameIdentifier) || this._parentFrameIdentifierForAttachedFrameMap.has(args.frameIdentifier))
            return false;

        return WI.targetManager.targets.some((target) => target.type === WI.TargetType.Page && target.isProvisional);
    }

    _deferNetworkEventDuringPageTargetTransition(requestIdentifier, isFirst, callback, args)
    {
        if (!this._transitioningPageTarget)
            return;

        // Only the request of the new main document is used. With Site Isolation, the network events of every process
        // come from the backend target rather than from the provisional target, so that request can start before the
        // page target changes.
        let isDocumentRequest = isFirst && args.type === InspectorBackend.Enum.Page.ResourceType.Document;
        if (isDocumentRequest || this._networkEventsDuringPageTargetTransition.has(requestIdentifier) || this._resourceRequestIdentifierMap.get(requestIdentifier)?.type === WI.Resource.Type.Document)
            this._networkEventsDuringPageTargetTransition.add(requestIdentifier, {isFirst, callback, args});
    }

    _documentResourceForFramePayload(resourceMap, framePayload)
    {
        let matchedResource = null;
        let matchedRequestIdentifier = null;
        for (let [requestIdentifier, resource] of resourceMap) {
            if (resource.type !== WI.Resource.Type.Document || resource.loaderIdentifier !== framePayload.loaderId)
                continue;
            if (removeURLFragment(resource.url) !== removeURLFragment(framePayload.url))
                continue;

            // A process that takes over a load after its response reports a new request. Use the last one.
            matchedResource = resource;
            matchedRequestIdentifier = requestIdentifier;
        }

        return matchedResource ? { resource: matchedResource, requestIdentifier: matchedRequestIdentifier } : null;
    }

    // The new process sent the events of the navigation request before its target committed. Make the main
    // resource of the new main frame from them, so that it has the request, its redirects and its response.
    _mainResourceFromNetworkEventsDuringPageTargetTransition(networkEvents, framePayload, previousResource, resourcesBeforePageTargetTransition)
    {
        for (let [requestIdentifier, events] of networkEvents.sets()) {
            let [firstRequest, ...redirectedRequests] = Array.from(events).filter((event) => event.isFirst).map((event) => event.args);
            if (!firstRequest)
                continue;

            let {loaderIdentifier, request, type, redirectResponse, timestamp, walltime} = firstRequest;
            let lastRequestEvent = redirectedRequests.lastValue ?? firstRequest;
            if (lastRequestEvent.frameIdentifier !== framePayload.id || lastRequestEvent.loaderIdentifier !== framePayload.loaderId)
                continue;

            if (removeURLFragment(lastRequestEvent.request.url) !== removeURLFragment(framePayload.url))
                continue;

            // A redirect made the navigation continue in the new process. The previous process sent the first requests.
            let previousResourceWasRedirected = redirectResponse
                && previousResource
                && previousResource.requestIdentifier === requestIdentifier
                && removeURLFragment(previousResource.url) === removeURLFragment(redirectResponse.url)
                && !previousResource.finished
                && !previousResource.failed;

            let resource;
            if (previousResourceWasRedirected) {
                resource = new WI.Resource(previousResource.url, {
                    type,
                    loaderIdentifier,
                    requestIdentifier,
                    requestMethod: previousResource.requestMethod,
                    requestHeaders: previousResource.requestHeaders,
                    requestData: previousResource.requestData,
                    requestSentTimestamp: previousResource.requestSentTimestamp,
                    requestSentWalltime: previousResource.requestSentWalltime,
                    referrerPolicy: previousResource.referrerPolicy,
                    integrity: previousResource.integrity,
                    redirects: previousResource.redirects,
                });
                redirectedRequests.unshift(firstRequest);
            } else {
                resource = new WI.Resource(request.url, {
                    type,
                    loaderIdentifier,
                    requestIdentifier,
                    requestMethod: request.method,
                    requestHeaders: request.headers,
                    requestData: request.postData,
                    requestSentTimestamp: WI.timelineManager.computeElapsedTime(timestamp),
                    requestSentWalltime: walltime,
                    referrerPolicy: request.referrerPolicy,
                    integrity: request.integrity,
                });
            }

            for (let {request, redirectResponse, timestamp, walltime} of redirectedRequests)
                resource.updateForRedirectResponse(request, redirectResponse, WI.timelineManager.computeElapsedTime(timestamp), walltime);

            this._resourceRequestIdentifierMap.set(requestIdentifier, resource);
            for (let {isFirst, callback, args} of events) {
                if (!isFirst)
                    callback({requestIdentifier, ...args});
            }

            return resource;
        }

        // With Site Isolation, a redirect that continues in a provisional page updates its existing resource through
        // the backend target before the page target changes.
        let existing = this._documentResourceForFramePayload(resourcesBeforePageTargetTransition, framePayload);
        if (!existing)
            return null;

        this._resourceRequestIdentifierMap.set(existing.requestIdentifier, existing.resource);
        for (let {isFirst, callback, args} of networkEvents.get(existing.requestIdentifier) ?? []) {
            if (!isFirst)
                callback({ requestIdentifier: existing.requestIdentifier, ...args });
        }

        return existing.resource;
    }

    _createFrame(payload, mainResourceFromNetworkEvents)
    {
        // If payload.url is missing or empty then this page is likely the special empty page. In that case
        // we will just say it is "about:blank" so we have a URL, which is required for resources.
        let mainResource = mainResourceFromNetworkEvents || new WI.Resource(payload.url || "about:blank", {
            mimeType: payload.mimeType,
            loaderIdentifier: payload.loaderId,
        });
        var frame = new WI.Frame(payload.id, payload.name, payload.securityOrigin, payload.loaderId, mainResource);

        this._frameIdentifierMap.set(frame.id, frame);

        this._associateTargetExecutionContextsWithFrame(frame);

        if (!mainResourceFromNetworkEvents)
            mainResource.markAsFinished();

        return frame;
    }

    _createResource(payload, frame)
    {
        let resource = new WI.Resource(payload.url, {
            mimeType: payload.mimeType,
            type: payload.type,
            loaderIdentifier: frame.loaderIdentifier,
            targetId: payload.targetId,
        });

        if (payload.sourceMapURL)
            this.downloadSourceMap(payload.sourceMapURL, resource.url, resource);

        return resource;
    }

    _addFrameTreeFromFrameResourceTreePayload(payload, isMainFrame, mainResourceFromNetworkEvents)
    {
        var frame = this._createFrame(payload.frame, mainResourceFromNetworkEvents);
        if (isMainFrame)
            frame.markAsMainFrame();

        for (var i = 0; payload.childFrames && i < payload.childFrames.length; ++i)
            frame.addChildFrame(this._addFrameTreeFromFrameResourceTreePayload(payload.childFrames[i], false));

        for (var i = 0; payload.resources && i < payload.resources.length; ++i) {
            var resourcePayload = payload.resources[i];

            // The main resource is included as a resource. We can skip it since we already created
            // a main resource when we created the Frame. The resource payload does not include anything
            // didn't already get from the frame payload.
            if (resourcePayload.type === "Document" && resourcePayload.url === payload.frame.url)
                continue;

            var resource = this._createResource(resourcePayload, frame);
            if (resource.target === WI.pageTarget)
                frame.addResource(resource);
            else if (resource.target)
                resource.target.addResource(resource);
            else
                this._addOrphanedResource(resource, resourcePayload.targetId);

            if (resourcePayload.failed || resourcePayload.canceled)
                resource.markAsFailed(resourcePayload.canceled);
            else
                resource.markAsFinished();
        }

        this._dispatchFrameWasAddedEvent(frame);

        return frame;
    }

    // Fold the aggregated cross-process resource tree into the frame model. Unlike
    // _processMainFrameResourceTreePayload, which rebuilds the model from scratch, this only fills in what
    // the model is missing, so it is safe to call at any point and more than once.
    //
    // FIXME: <https://webkit.org/b/324918> Once Page and Network fully move to the WebPage target, this
    // becomes the only bootstrap and the merge-vs-placeholder distinction goes away entirely.
    _mergeAggregatedResourceTreePayload(error, mainFramePayload)
    {
        if (error) {
            WI.reportInternalError(error);
            return;
        }

        // A bootstrap in flight is about to rebuild the model, so merging now would accomplish nothing. The
        // order of the two replies isn't guaranteed by the protocol -- the aggregated fetch is even issued
        // later than the page target's own getResourceTree -- but in practice it usually still arrives first.
        if (this._waitingForMainFrameResourceTreePayload) {
            this._needsAggregatedResourceTreeMerge = true;
            return;
        }

        console.assert(mainFramePayload);
        console.assert(mainFramePayload.frame);
        if (!mainFramePayload || !mainFramePayload.frame)
            return;

        this._mergeAggregatedFrameTreePayload(mainFramePayload, null);
    }

    _mergeAggregatedFrameTreePayload(payload, parentFrame)
    {
        let framePayload = payload.frame;

        let frame = this.frameForIdentifier(framePayload.id);
        let isNewFrame = !frame;
        if (isNewFrame) {
            // A root frame the model has never seen would mean the page target and ProxyingPageAgent
            // disagree on frame ids; adding it would build a second, parentless copy of the whole tree.
            console.assert(parentFrame, "The aggregated tree's root frame should already be in the frame model.");
            if (!parentFrame)
                return;

            // A frame with no committed document yet, e.g. an iframe of a document that just committed, has nothing to
            // describe. Live events add it when its document commits.
            if (!framePayload.url)
                return;

            frame = this._createFrame(framePayload);
            parentFrame.addChildFrame(frame);
        } else {
            // A frame restored from the back/forward cache with its parent's document is still known, but the parent's
            // navigation removed it from the frame tree. Attach the same frame again, which keeps the resources it has.
            if (parentFrame && !frame.parentFrame && frame !== this._mainFrame)
                parentFrame.addChildFrame(frame);

            // The page target describes the main frame itself. After a back/forward cache restore, the snapshot can even
            // describe the document it replaced.
            if (parentFrame && this._canUpdateMainResourceFromPayload(frame, framePayload)) {
                frame.updateInitialPlaceholderMainResource(framePayload.url, {
                    mimeType: framePayload.mimeType,
                    loaderIdentifier: framePayload.loaderId,
                    name: framePayload.name,
                    securityOrigin: framePayload.securityOrigin,
                });
            }
        }

        for (let resourcePayload of payload.resources || []) {
            // The main resource is included as a resource. Skip it, since the frame already has one. Compare with the model's
            // main resource too, since the snapshot's URL for the main frame can be older (see above).
            if (resourcePayload.type === "Document" && (resourcePayload.url === framePayload.url || resourcePayload.url === frame.mainResource.url))
                continue;

            // Never replace: a resource the frontend watched load carries request, timing and size data this
            // snapshot lacks. Resources carrying a targetId go to that target below, not to the frame.
            if (frame.resourceCollection.resourcesForURL(resourcePayload.url).size)
                continue;

            let resource = this._createResource(resourcePayload, frame);
            if (resource.target === WI.pageTarget)
                frame.addResource(resource);
            else if (resource.target)
                resource.target.addResource(resource);
            else
                this._addOrphanedResource(resource, resourcePayload.targetId);

            if (resourcePayload.failed || resourcePayload.canceled)
                resource.markAsFailed(resourcePayload.canceled);
            else
                resource.markAsFinished();
        }

        // Announce the frame only once its resources are in place, as the bootstrap path does.
        if (isNewFrame)
            this._dispatchFrameWasAddedEvent(frame);

        for (let childPayload of payload.childFrames || [])
            this._mergeAggregatedFrameTreePayload(childPayload, frame);
    }

    // Whether the snapshot is describing the same load the model already holds, and so may correct it in
    // place rather than being treated as a navigation.
    _canUpdateMainResourceFromPayload(frame, framePayload)
    {
        // No URL means the frame has not committed a document yet.
        if (!framePayload.url)
            return false;

        // Nothing to learn: the model already describes this document.
        if (frame.mainResource.url === framePayload.url)
            return false;

        // Mid-navigation. The provisional load owns what this frame becomes next; stay out of it.
        if (frame.provisionalLoaderIdentifier)
            return false;

        // No loader identifier: no way to tell whether this is the load the model already holds.
        if (!framePayload.loaderId)
            return false;

        // Live events are at least as current as the snapshot, so only correct a placeholder that was never
        // attributed to a load, or one for this very load.
        return !frame.loaderIdentifier || frame.loaderIdentifier === framePayload.loaderId;
    }

    _addOrphanedResource(resource, targetId)
    {
        let resources = this._orphanedResources.get(targetId);
        if (!resources) {
            resources = [];
            this._orphanedResources.set(targetId, resources);
        }

        resources.push(resource);
    }

    _commandArgumentsForInterception(localResourceOverride)
    {
        console.assert(localResourceOverride instanceof WI.LocalResourceOverride, localResourceOverride);

        return {
            url: localResourceOverride.url,
            stage: localResourceOverride.networkStage,
            caseSensitive: localResourceOverride.isCaseSensitive,
            isRegex: localResourceOverride.isRegex,
        };
    }

    _networkTargets()
    {
        // Under Site Isolation, the Network domain lives on the multiplexing backend target, which
        // WI.targets leaves out. Frame targets have no Network domain; the backend target handles
        // the loads of every frame of the page.
        let targets = WI.targets;
        if (this._enabledNetworkForSiteIsolation && WI.backendTarget && !targets.includes(WI.backendTarget))
            targets = [WI.backendTarget, ...targets];
        return targets;
    }

    _addInterception(localResourceOverride, specificTarget)
    {
        console.assert(localResourceOverride instanceof WI.LocalResourceOverride, localResourceOverride);
        console.assert(!localResourceOverride.disabled, localResourceOverride);

        let targets = specificTarget ? [specificTarget] : this._networkTargets();
        for (let target of targets) {
            // COMPATIBILITY (iOS 13.0): Network.addInterception did not exist yet.
            if (!target.hasCommand("Network.addInterception"))
                continue;

            target.NetworkAgent.addInterception.invoke(this._commandArgumentsForInterception(localResourceOverride));
        }
    }

    _removeInterception(localResourceOverride, specificTarget)
    {
        console.assert(localResourceOverride instanceof WI.LocalResourceOverride, localResourceOverride);

        let targets = specificTarget ? [specificTarget] : this._networkTargets();
        for (let target of targets) {
            // COMPATIBILITY (iOS 13.0): Network.removeInterception did not exist yet.
            if (!target.hasCommand("Network.removeInterception"))
                continue;

            target.NetworkAgent.removeInterception.invoke(this._commandArgumentsForInterception(localResourceOverride));
        }
    }

    _setBootstrapScript(targets)
    {
        const delimiter = "\n;\n";
        let pageSource = "";
        let workerSource = "";

        for (let bootstrapScript of this._bootstrapScripts) {
            if (bootstrapScript.disabled)
                continue;

            let source = bootstrapScript.content.trim();
            if (!source)
                continue;

            for (let targetType of bootstrapScript.targetTypes) {
                switch (targetType) {
                case WI.TargetType.Page:
                    if (pageSource)
                        pageSource += delimiter;
                    pageSource += source;
                    break;
                case WI.TargetType.Worker:
                    if (workerSource)
                        workerSource += delimiter;
                    workerSource += source;
                    break;
                }
            }
        }

        for (let target of targets || this.pageAgentTargets) {
            // COMPATIBILITY (iOS 13.0): Page.setBootstrapScript did not exist yet.
            if (target.hasCommand("Page.setBootstrapScript"))
                target.PageAgent.setBootstrapScript(pageSource);

            // COMPATIBILITY (macOS X.Y, iOS X.Y): Worker.setBootstrapScript did not exist yet.
            if (target.hasCommand("Worker.setBootstrapScript"))
                target.WorkerAgent.setBootstrapScript(workerSource);
        }
    }

    _applyEmulatedCondition(target)
    {
        if (!WI.settings.experimentalEnableNetworkEmulatedCondition.value)
            return;

        // COMPATIBILITY (macOS 27.0, iOS 27.0): The latency paratemeter of Network.setEmulatedConditions did not exist.
        if (!target.hasCommand("Network.setEmulatedConditions"))
            return;

        target.NetworkAgent.setEmulatedConditions(this._emulatedCondition.bandwidth, this._emulatedCondition.latency);
    }

    _dispatchFrameWasAddedEvent(frame)
    {
        this.dispatchEventToListeners(WI.NetworkManager.Event.FrameWasAdded, {frame});
    }

    _mainFrameDidChange(oldMainFrame)
    {
        if (oldMainFrame) {
            oldMainFrame.releaseDisplayName();
            oldMainFrame.unmarkAsMainFrame();
        }
        if (this._mainFrame)
            this._mainFrame.markAsMainFrame();

        this.dispatchEventToListeners(WI.NetworkManager.Event.MainFrameDidChange, {oldMainFrame});
    }

    _loadAndParseSourceMap(sourceMapURL, baseURL, originalSourceCode)
    {
        this._downloadingSourceMaps.add(sourceMapURL);

        let sourceMapLoaded = async (error, content, mimeType, statusCode) => {
            if (error || statusCode >= 400) {
                this._sourceMapLoadFailed(sourceMapURL);
                return;
            }

            if (content.slice(0, 3) === ")]}") {
                let firstNewlineIndex = content.indexOf("\n");
                if (firstNewlineIndex === -1) {
                    this._sourceMapParseFailed(sourceMapURL, WI.UIString("missing newline", "missing newline @ Source Map", "Error when a JS source map is missing a starting newline."));
                    return;
                }

                content = content.substring(firstNewlineIndex);
            }

            try {
                let payload = JSON.parse(content);
                let baseURL = sourceMapURL.startsWith("data:") ? originalSourceCode.url : sourceMapURL;
                let sourceMap = await WI.SourceMap.fromJSON(originalSourceCode, baseURL, payload);
                this._sourceMapLoadAndParseSucceeded(sourceMapURL, sourceMap);
            } catch (error) {
                this._sourceMapParseFailed(sourceMapURL, error);
            }
        };

        if (sourceMapURL.startsWith("data:")) {
            let parsedDataURL = parseDataURL(sourceMapURL);
            if (!parsedDataURL) {
                this._sourceMapLoadFailed(sourceMapURL);
                return;
            }

            // Source maps are UTF-8, but `atob` yields one character per byte.
            let content = null;
            try {
                if (parsedDataURL.base64) {
                    let decoded = atob(parsedDataURL.data);
                    let bytes = new Uint8Array(decoded.length);
                    for (let i = 0; i < decoded.length; ++i)
                        bytes[i] = decoded.charCodeAt(i);
                    content = new TextDecoder("utf-8").decode(bytes);
                } else
                    content = parsedDataURL.data;
            } catch { }
            if (typeof content !== "string") {
                this._sourceMapLoadFailed(sourceMapURL);
                return;
            }

            sourceMapLoaded(null, content, parsedDataURL.mimeType, 0);
            return;
        }

        let target = this.networkTargetForCommand(WI.assumingMainTarget(), "Network.loadResource");
        if (!target.hasCommand("Network.loadResource")) {
            this._sourceMapLoadFailed(sourceMapURL);
            return;
        }

        let frameIdentifier = null;
        if (originalSourceCode instanceof WI.Resource && originalSourceCode.parentFrame)
            frameIdentifier = originalSourceCode.parentFrame.id;

        if (!frameIdentifier)
            frameIdentifier = WI.networkManager.mainFrame ? WI.networkManager.mainFrame.id : "";

        target.NetworkAgent.loadResource(frameIdentifier, sourceMapURL, sourceMapLoaded);
    }

    _sourceMapLoadFailed(sourceMapURL)
    {
        this._downloadingSourceMaps.delete(sourceMapURL);
        this._failedSourceMapURLs.add(sourceMapURL);
    }

    _sourceMapParseFailed(sourceMapURL, error)
    {
        this._downloadingSourceMaps.delete(sourceMapURL);
        this._failedSourceMapURLs.add(sourceMapURL);

        if (window.InspectorTest)
            sourceMapURL = parseURL(sourceMapURL).lastPathComponent;

        let message = WI.UIString("Source Map \u0022%s\u0022 has %s").format(sourceMapURL, error);

        this.dispatchEventToListeners(WI.NetworkManager.Event.SourceMapParseFailed, {sourceMapURL});

        if (window.InspectorTest) {
            // eslint-disable-next-line no-console
            console.warn(message);
            return;
        }

        let consoleMessage = new WI.ConsoleMessage(WI.mainTarget, WI.ConsoleMessage.MessageSource.Other, WI.ConsoleMessage.MessageLevel.Warning, message);
        consoleMessage.shouldRevealConsole = true;

        WI.consoleLogViewController.appendConsoleMessage(consoleMessage);
    }

    _sourceMapLoadAndParseSucceeded(sourceMapURL, sourceMap)
    {
        if (!this._downloadingSourceMaps.has(sourceMapURL))
            return;

        this._downloadingSourceMaps.delete(sourceMapURL);

        this._sourceMapURLMap.set(sourceMapURL, sourceMap);

        // Associate the SourceMap with the originalSourceCode.
        sourceMap.originalSourceCode.addSourceMap(sourceMap);

        // If the originalSourceCode was not a Resource, be sure to also associate with the Resource if one exists.
        // FIXME: We should try to use the right frame instead of a global lookup by URL.
        if (!(sourceMap.originalSourceCode instanceof WI.Resource)) {
            console.assert(sourceMap.originalSourceCode instanceof WI.Script);
            let resource = sourceMap.originalSourceCode.resource;
            if (resource)
                resource.addSourceMap(sourceMap);
        }
    }

    _handleResourceContentChangedForLocalResourceOverride(event)
    {
        let localResourceOverride = event.target.localResourceOverride;
        if (!localResourceOverride)
            return;

        if (!this._saveLocalResourceOverridesDebouncer) {
            this._pendingLocalResourceOverrideSaves = new Set;
            this._saveLocalResourceOverridesDebouncer = new Debouncer(() => {
                for (let localResourceOverride of this._pendingLocalResourceOverrideSaves) {
                    console.assert(localResourceOverride instanceof WI.LocalResourceOverride);
                    WI.objectStores.localResourceOverrides.putObject(localResourceOverride);
                }
            });
        }

        this._pendingLocalResourceOverrideSaves.add(localResourceOverride);
        this._saveLocalResourceOverridesDebouncer.delayForTime(500);
    }

    _handleResourceOverrideDisabledChanged(event)
    {
        console.assert(WI.NetworkManager.supportsOverridingResponses());

        let localResourceOverride = event.target;
        WI.objectStores.localResourceOverrides.putObject(localResourceOverride);

        if (localResourceOverride.disabled)
            this._removeInterception(localResourceOverride);
        else
            this._addInterception(localResourceOverride);
    }

    _handleResourceOverrideResourceErrorTypeChanged(event)
    {
        console.assert(WI.NetworkManager.supportsBlockingRequests());

        let localResourceOverride = event.target;
        WI.objectStores.localResourceOverrides.putObject(localResourceOverride);
    }

    _handleBootstrapScriptContentDidChange(event)
    {
        let bootstrapScript = event.target;

        this._pendingBootstrapScriptSaves ||= new Set;
        this._saveBootstrapScriptsDebouncer ||= new Debouncer(() => {
            for (let bootstrapScript of this._pendingBootstrapScriptSaves)
                WI.objectStores.bootstrapScripts.putObject(bootstrapScript);
            this._pendingBootstrapScriptSaves.clear();
        });

        this._pendingBootstrapScriptSaves.add(bootstrapScript);
        this._saveBootstrapScriptsDebouncer.delayForTime(500);

        this._setBootstrapScript();
    }

    _handleBootstrapScriptDisabledChanged(event)
    {
        let bootstrapScript = event.target;

        WI.objectStores.bootstrapScripts.putObject(bootstrapScript);

        this._setBootstrapScript();
    }

    _extraDomainsActivated(event)
    {
        // COMPATIBILITY (iOS 14.0): Inspector.activateExtraDomains was removed in favor of a declared debuggable type

        let target = WI.assumingMainTarget();
        if (target.hasDomain("Page") && event.data.domains.includes("Page"))
            target.PageAgent.getResourceTree(this._processMainFrameResourceTreePayload.bind(this));
    }

    _handleFrameMainResourceDidChange(event)
    {
        if (!event.target.isMainFrame())
            return;

        WI.LocalResource.resetPathsThatFailedToLoadFromFileSystem();

        this._sourceMapURLMap.clear();
        this._downloadingSourceMaps.clear();
        this._failedSourceMapURLs.clear();
    }

    _handleTargetRemoved(event)
    {
        let {target} = event.data;
        if (target.type === WI.TargetType.Page && target.isProvisional) {
            if (!WI.targetManager.targets.some((otherTarget) => otherTarget !== target && otherTarget.type === WI.TargetType.Page && otherTarget.isProvisional)) {
                // No main frame takes the held requests unless a redirect continues one in another process. Their process
                // can still report late events for them if it hosts other frames of this page.
                for (let [requestIdentifier, events] of this._networkEventsForProvisionalPage.sets()) {
                    for (let networkEvent of events)
                        this._networkEventsOfDiscardedProvisionalPage.add(requestIdentifier, networkEvent);
                }

                this._networkEventsForProvisionalPage.clear();
            }

            return;
        }

        if (!(target instanceof WI.FrameTarget))
            return;

        // A frame target is replaced whenever its frame moves to another process. Its contexts are
        // unusable from here on, so drop them and let the surviving targets' reports take over.
        for (let frame of this._frameIdentifierMap.values())
            this._disassociateTargetExecutionContextsFromFrame(target, frame);
    }
};

// Keep this in sync with `Network.NetworkStage`.
WI.NetworkManager.NetworkStage = {
    Request: "request",
    Response: "response",
};

WI.NetworkManager.EmulatedCondition = {
    // Keep this first.
    None: {
        id: "none",
        bandwidth: 0,
        latency: 0,
        get displayName() { return WI.UIString("No throttling", "Label indicating that network throttling is inactive."); }
    },

    Mobile3G: {
        id: "mobile-3g",
        bandwidth: 780 * 1000 / 8, // 780kbps
        latency: 100, // 100ms
        get displayName() { return WI.UIString("3G", "Label indicating that network activity is being simulated with 3G connectivity."); }
    },

    DSL: {
        id: "dsl",
        bandwidth: 2 * 1000 * 1000 / 8, // 2mbps
        latency: 5, // 5ms
        get displayName() { return WI.UIString("DSL", "Label indicating that network activity is being simulated with DSL connectivity."); }
    },

    Edge: {
        id: "edge",
        bandwidth: 240 * 1000 / 8, // 240kbps
        latency: 400, // 400ms
        get displayName() { return WI.UIString("Edge", "Label indicating that network activity is being simulated with Edge connectivity."); }
    },

    LTE: {
        id: "lte",
        bandwidth: 50 * 1000 * 1000 / 8, // 50mbps
        latency: 50, // 50ms
        get displayName() { return WI.UIString("LTE", "Label indicating that network activity is being simulated with LTE connectivity"); }
    },

    WiFi: {
        id: "wifi",
        bandwidth: 40 * 1000 * 1000 / 8, // 40mbps
        latency: 5, // 5ms
        get displayName() { return WI.UIString("Wi-Fi", "Label indicating that network activity is being simulated with Wi-Fi connectivity"); }
    },

    WiFi802_11ac: {
        id: "wifi-802_11ac",
        bandwidth: 250 * 1000 * 1000 / 8, // 250mbps
        latency: 2, // 2ms
        get displayName() { return WI.UIString("Wi-Fi 802.11ac", "Label indicating that network activity is being simulated with Wi-Fi 802.11ac connectivity"); }
    },
};

WI.NetworkManager.Event = {
    FrameWasAdded: "network-manager-frame-was-added",
    FrameWasRemoved: "network-manager-frame-was-removed",
    MainFrameDidChange: "network-manager-main-frame-did-change",
    BootstrapScriptCreated: "network-manager-bootstrap-script-created",
    BootstrapScriptDestroyed: "network-manager-bootstrap-script-destroyed",
    LocalResourceOverrideAdded: "network-manager-local-resource-override-added",
    LocalResourceOverrideRemoved: "network-manager-local-resource-override-removed",
    EmulatedConditionChanged: "network-manager-emulated-condition-changed",
    SourceMapParseFailed: "network-manager-source-map-parse-failed",
};
