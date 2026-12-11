/*
 * Copyright (C) 2013 Apple Inc. All rights reserved.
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

WI.SourceCode = class SourceCode extends WI.Object
{
    constructor(url)
    {
        super();

        this._url = url;
        this._urlComponents = null;

        this._originalRevision = new WI.SourceCodeRevision(this);
        this._currentRevision = this._originalRevision;

        this._sourceMaps = null;
        this._formatterSourceMap = null;
        this._requestContentPromise = null;
        this._scriptSyntaxTree = null;
    }

    // Static

    static generateSpecialContentForURL(url)
    {
        if (url === "about:blank") {
            return Promise.resolve({
                content: "",
                message: WI.unlocalizedString("about:blank")
            });
        }
        return null;
    }

    static clearDisplayNameAffixes()
    {
        WI.SourceCode._sourceCodesForDisplayName.clear();
        WI.SourceCode._urlDisplayNameForSourceCode = new WeakMap;
    }

    static _regenerateAffixesForDisplayName(displayName)
    {
        let entriesForURL = WI.SourceCode._sourceCodesForDisplayName.get(displayName);
        if (!entriesForURL)
            return;

        let candidates = [];
        for (let [url, entry] of entriesForURL) {
            let sourceCode = entry.sources.firstValue;
            if (!sourceCode) {
                entriesForURL.delete(url);
                continue;
            }

            let urlComponents = sourceCode.urlComponents;
            let path = urlComponents.path || "";
            if (path.endsWith("/"))
                path = path.substring(0, path.length - 1);
            let lastSlashIndex = path.lastIndexOf("/");
            let directory = lastSlashIndex > 0 ? path.substring(0, lastSlashIndex) : "";
            let prefixSegments = directory.split("/").filter((segment) => segment).map(tryDecodeURIComponent).reverse();

            let origin = urlComponents.host ? urlComponents.host + (urlComponents.port ? ":" + urlComponents.port : "") : "";
            if (origin)
                prefixSegments.push(origin);
            if (urlComponents.scheme)
                prefixSegments.push(urlComponents.scheme + (origin ? ":/" : "://"));

            candidates.push({
                entry,
                prefixSegments,
                shownSegmentCount: 0,
                suffix: urlComponents.queryString ? "?" + tryDecodeURIComponent(urlComponents.queryString) : "",
            });
        }

        if (!entriesForURL.size)
            WI.SourceCode._sourceCodesForDisplayName.delete(displayName);

        function generatePrefix(candidate) {
            if (!candidate.shownSegmentCount)
                return "";
            return candidate.prefixSegments.slice(0, candidate.shownSegmentCount).reverse().join("/") + "/";
        }

        function resolveCollisions(preferExistingPrefixes) {
            while (candidates.length > 1) {
                let collisionsForDisplayName = new Multimap;
                for (let candidate of candidates)
                    collisionsForDisplayName.add(generatePrefix(candidate) + displayName + candidate.suffix, candidate);

                let didExtendPrefix = false;
                for (let [, collisions] of collisionsForDisplayName.sets()) {
                    if (collisions.size < 2)
                        continue;

                    let canExtendNewPrefix = false;
                    if (preferExistingPrefixes) {
                        for (let candidate of collisions) {
                            if (candidate.shownSegmentCount === candidate.entry.minimumSegmentCount)
                                continue;
                            if (candidate.shownSegmentCount >= candidate.prefixSegments.length)
                                continue;
                            canExtendNewPrefix = true;
                            break;
                        }
                    }

                    for (let candidate of collisions) {
                        if (canExtendNewPrefix && candidate.shownSegmentCount === candidate.entry.minimumSegmentCount)
                            continue;

                        if (candidate.shownSegmentCount < candidate.prefixSegments.length) {
                            ++candidate.shownSegmentCount;
                            didExtendPrefix = true;
                        }
                    }
                }
                if (!didExtendPrefix)
                    break;
            }
        }

        resolveCollisions(false);

        // Keep previously shown prefixes without letting them hide collisions for newly registered URLs.
        let didPreservePrefix = false;
        for (let candidate of candidates) {
            if (candidate.shownSegmentCount < candidate.entry.minimumSegmentCount) {
                candidate.shownSegmentCount = candidate.entry.minimumSegmentCount;
                didPreservePrefix = true;
            }
        }
        if (didPreservePrefix)
            resolveCollisions(true);

        let changedSourceCodes = [];
        for (let candidate of candidates) {
            let prefix = generatePrefix(candidate);
            let suffix = candidates.length > 1 ? candidate.suffix : candidate.entry.suffix;
            if (candidate.entry.prefix === prefix && candidate.entry.suffix === suffix)
                continue;

            candidate.entry.prefix = prefix;
            candidate.entry.suffix = suffix;
            candidate.entry.minimumSegmentCount = candidate.shownSegmentCount;
            for (let sourceCode of candidate.entry.sources)
                changedSourceCodes.push(sourceCode);
        }

        for (let sourceCode of changedSourceCodes)
            sourceCode.dispatchEventToListeners(WI.SourceCode.Event.DisplayNameChanged);
    }

    // Public

    get displayName()
    {
        // Implemented by subclasses.
        console.assert(false, this);
        return "";
    }

    displayNameWithAffix(options = {})
    {
        this._updateDisplayNameRegistration();

        let displayName = WI.displayNameForURL(this._releasedDisplayNameRegistration?.url || this._url, this._releasedDisplayNameRegistration?.urlComponents || this.urlComponents, options);
        let affix = this._releasedDisplayNameRegistration || WI.SourceCode._urlDisplayNameForSourceCode.get(this)?.entry;
        if (!affix)
            return displayName;

        return affix.prefix + (displayName === "/" && affix.prefix.endsWith("/") ? "" : displayName) + affix.suffix;
    }

    releaseDisplayName()
    {
        if (this._releasedDisplayNameRegistration !== undefined)
            return;

        let registration = this._unregisterDisplayName();
        if (registration) {
            this._releasedDisplayNameRegistration = {
                url: this._url,
                urlComponents: this.urlComponents,
                prefix: registration.entry.prefix,
                suffix: registration.entry.suffix,
            };
        } else
            this._releasedDisplayNameRegistration = null;

        for (let sourceMap of this.sourceMaps) {
            for (let resource of sourceMap.resources)
                resource.releaseDisplayName();
        }
    }

    get originalRevision()
    {
        return this._originalRevision;
    }

    get currentRevision()
    {
        return this._currentRevision;
    }

    set currentRevision(revision)
    {
        console.assert(revision instanceof WI.SourceCodeRevision);
        if (!(revision instanceof WI.SourceCodeRevision))
            return;

        console.assert(revision.sourceCode === this);
        if (revision.sourceCode !== this)
            return;

        this._currentRevision = revision;

        this.dispatchEventToListeners(WI.SourceCode.Event.ContentDidChange);
    }

    get editableRevision()
    {
        if (this._currentRevision === this._originalRevision)
            this._currentRevision = this._originalRevision.copy();
        return this._currentRevision;
    }

    get content()
    {
        return this._currentRevision.content;
    }

    get base64Encoded()
    {
        return this._currentRevision.base64Encoded;
    }

    get url()
    {
        return this._url;
    }

    get urlComponents()
    {
        if (!this._urlComponents)
            this._urlComponents = parseURL(this._url);
        return this._urlComponents;
    }

    get contentIdentifier()
    {
        // A contentIdentifier is roughly `url || sourceURL` for cases where
        // the content is consistent between sessions and not ephemeral.

        // Can be overridden by subclasses if better behavior is possible.
        return this.url;
    }

    get isScript()
    {
        // Implemented by subclasses if needed.
        return false;
    }

    get supportsScriptBlackboxing()
    {
        if (!this.isScript)
            return false;
        if (!WI.DebuggerManager.supportsBlackboxingScripts())
            return false;
        let contentIdentifier = this.contentIdentifier;
        return contentIdentifier && !isWebKitInjectedScript(contentIdentifier);
    }

    get localResourceOverride()
    {
        // Overridden by subclasses if needed.
        return null;
    }

    get sourceMaps()
    {
        return this._sourceMaps || [];
    }

    addSourceMap(sourceMap)
    {
        console.assert(sourceMap instanceof WI.SourceMap);

        if (!this._sourceMaps)
            this._sourceMaps = [];

        this._sourceMaps.push(sourceMap);

        this.dispatchEventToListeners(WI.SourceCode.Event.SourceMapAdded, {sourceMap});
    }

    get formatterSourceMap()
    {
        return this._formatterSourceMap;
    }

    set formatterSourceMap(formatterSourceMap)
    {
        console.assert(this._formatterSourceMap === null || formatterSourceMap === null);
        console.assert(formatterSourceMap === null || formatterSourceMap instanceof WI.FormatterSourceMap);

        this._formatterSourceMap = formatterSourceMap;

        this.dispatchEventToListeners(WI.SourceCode.Event.FormatterDidChange);
    }

    requestContent()
    {
        this._requestContentPromise = this._requestContentPromise || this.requestContentFromBackend().then(this._processContent.bind(this));

        return this._requestContentPromise;
    }

    get scriptSyntaxTree()
    {
        return this._scriptSyntaxTree;
    }

    requestScriptSyntaxTree(callback)
    {
        console.assert(this.isScript, this);

        if (this._scriptSyntaxTree) {
            setTimeout(() => {
                callback(this._scriptSyntaxTree);
            });
            return;
        }

        let makeSyntaxTreeAndCallCallback = (content) => {
            if (content)
                this._scriptSyntaxTree ||= new WI.ScriptSyntaxTree(this, content);
            callback(this._scriptSyntaxTree);
        };

        let content = this.contentForScriptSyntaxTree();
        if (content) {
            setTimeout(makeSyntaxTreeAndCallCallback, 0, content);
            return;
        }

        this.requestContent().then((parameters) => {
            makeSyntaxTreeAndCallCallback(parameters.sourceCode.content);
        }).catch(() => {
            makeSyntaxTreeAndCallCallback(null);
        });
    }

    createSourceCodeLocation(lineNumber, columnNumber)
    {
        return new WI.SourceCodeLocation(this, lineNumber, columnNumber);
    }

    createSourceCodeTextRange(textRange)
    {
        return new WI.SourceCodeTextRange(this, textRange);
    }

    createSourceMapSourceCodeLocation(lineNumber, columnNumber)
    {
        // Overridden by subclasses if needed.
        return this.createSourceCodeLocation(lineNumber, columnNumber);
    }

    createSourceMapPosition(lineNumber, columnNumber)
    {
        // Overridden by subclasses if needed.
        return new WI.SourceCodePosition(lineNumber, columnNumber);
    }

    // Protected

    urlDidChange()
    {
        if (WI.SourceCode._urlDisplayNameForSourceCode.has(this))
            this._updateDisplayNameRegistration();
        this.dispatchEventToListeners(WI.SourceCode.Event.DisplayNameChanged);
    }

    revisionContentDidChange(revision)
    {
        if (this._ignoreRevisionContentDidChangeEvent)
            return;

        console.assert(revision === this._currentRevision);
        if (revision !== this._currentRevision)
            return;

        this.handleCurrentRevisionContentChange();

        this.dispatchEventToListeners(WI.SourceCode.Event.ContentDidChange);
    }

    handleCurrentRevisionContentChange()
    {
        // Implemented by subclasses if needed.
    }

    get revisionForRequestedContent()
    {
        // Implemented by subclasses if needed.
        return this._originalRevision;
    }

    markContentAsStale()
    {
        this._requestContentPromise = null;
        this._contentReceived = false;
    }

    requestContentFromBackend()
    {
        // Implemented by subclasses.
        console.assert(false, this);
        return Promise.reject(new Error("Needs to be implemented by a subclass."));
    }

    get mimeType()
    {
        // Implemented by subclasses.
        console.assert(false, this);
        return null;
    }

    contentForScriptSyntaxTree()
    {
        // Overridden by subclasses if needed.
        return this.content;
    }

    sourceTypeForScriptSyntaxTree()
    {
        // Overridden by subclasses if needed.
        return WI.Script.SourceType.Program;
    }

    // Private

    _updateDisplayNameRegistration()
    {
        if (this._releasedDisplayNameRegistration !== undefined)
            return;

        if (WI.SourceCode._urlDisplayNameForSourceCode.get(this)?.url === this._url)
            return;

        this._unregisterDisplayName();

        if (!this._url || !this.urlComponents.lastPathComponent || isWebKitInternalScript(this._url) || this._url.startsWith("data:"))
            return;

        let displayName = WI.displayNameForURL(this._url, this.urlComponents);
        let entriesForURL = WI.SourceCode._sourceCodesForDisplayName.getOrInsertComputed(displayName, () => new Map);

        let isNewURL = false;
        let entry = entriesForURL.getOrInsertComputed(this._url, () => {
            isNewURL = true;
            return {sources: new IterableWeakSet, prefix: "", suffix: "", minimumSegmentCount: 0};
        });
        entry.sources.add(this);

        WI.SourceCode._urlDisplayNameForSourceCode.set(this, {url: this._url, displayName, entry});

        if (isNewURL)
            WI.SourceCode._regenerateAffixesForDisplayName(displayName);
    }

    _unregisterDisplayName()
    {
        let registration = WI.SourceCode._urlDisplayNameForSourceCode.take(this);
        if (!registration)
            return null;

        registration.entry.sources.delete(this);
        if (registration.entry.sources.isEmpty()) {
            let entriesForURL = WI.SourceCode._sourceCodesForDisplayName.get(registration.displayName);
            entriesForURL.delete(registration.url);
            if (!entriesForURL.size)
                WI.SourceCode._sourceCodesForDisplayName.delete(registration.displayName);
        }

        return registration;
    }

    _processContent(parameters)
    {
        // Different backend APIs return one of `content, `body`, `text`, or `scriptSource`.
        let rawContent = parameters.content || parameters.body || parameters.text || parameters.scriptSource;
        let rawBase64Encoded = !!parameters.base64Encoded;
        let content = rawContent;
        let error = parameters.error;
        let message = parameters.message;

        if (parameters.base64Encoded)
            content = content ? WI.BlobUtilities.decodeBase64ToBlob(content, this.mimeType) : "";

        let revision = this.revisionForRequestedContent;

        this._ignoreRevisionContentDidChangeEvent = true;
        revision.updateRevisionContent(rawContent, {
            base64Encoded: rawBase64Encoded,
            mimeType: this.mimeType,
            blobContent: content instanceof Blob ? content : null,
        });
        this._ignoreRevisionContentDidChangeEvent = false;

        // FIXME: Returning the content in this promise is misleading. It may not be current content
        // now, and it may become out-dated later on. We should drop content from this promise
        // and require clients to ask for the current contents from the sourceCode in the result.
        // That would also avoid confusion around `content` being a Blob and eliminate the work
        // of creating the Blob if it is not used.

        return Promise.resolve({
            error,
            message,
            sourceCode: this,
            content,
            rawContent,
            rawBase64Encoded,
        });
    }
};

WI.SourceCode.Event = {
    ContentDidChange: "source-code-content-did-change",
    SourceMapAdded: "source-code-source-map-added",
    FormatterDidChange: "source-code-formatter-did-change",
    LoadingDidFinish: "source-code-loading-did-finish",
    LoadingDidFail: "source-code-loading-did-fail",
    DisplayNameChanged: "source-code-display-name-changed",
};

WI.SourceCode._sourceCodesForDisplayName = new Map;
WI.SourceCode._urlDisplayNameForSourceCode = new WeakMap;
