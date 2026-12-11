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

WI.SourceMapResource = class SourceMapResource extends WI.Resource
{
    constructor(sourceMap, url, {inlineContent, ignored} = {})
    {
        super(url);

        console.assert(sourceMap);
        console.assert(url);

        this._sourceMap = sourceMap;
        this._inlineContent = inlineContent || null;
        this._ignored = ignored || false;
        this._statementBoundaryPositions = null;

        var inheritedMIMEType = this._sourceMap.originalSourceCode instanceof WI.Resource ? this._sourceMap.originalSourceCode.syntheticMIMEType : null;

        let fileExtension = WI.fileExtensionForURL(url) || "";

        // React serves JSX resources with "js" extension.
        let fileExtensionMIMEType = fileExtension === "js" ? "text/jsx" : WI.mimeTypeForFileExtension(fileExtension, true);

        // FIXME: This is a layering violation. It should use a helper function on the
        // Resource base-class to set _mimeType and _type.
        this._mimeType = fileExtensionMIMEType || inheritedMIMEType || "text/javascript";
        this._type = WI.Resource.typeFromMIMEType(this._mimeType);

        // Mark the resource as loaded so it does not show a spinner in the sidebar.
        // We will really load the resource the first time content is requested.
        this.markAsFinished();
    }

    // Public

    get sourceMap() { return this._sourceMap; }
    get inlineContent() { return this._inlineContent; }

    get ignored() { return this._ignored; }
    set ignored(ignored) { this._ignored = ignored; }

    get sourceMapDisplaySubpath()
    {
        var sourceMappingBasePathURLComponents = this._sourceMap.sourceMappingBasePathURLComponents;
        var resourceURLComponents = this.urlComponents;

        // Fallback for JavaScript debuggable named scripts that may not have a complete URL.
        if (!resourceURLComponents.path)
            resourceURLComponents.path = this.url;

        // Different schemes / hosts. Return the host + path of this resource.
        if (resourceURLComponents.scheme !== sourceMappingBasePathURLComponents.scheme || resourceURLComponents.host !== sourceMappingBasePathURLComponents.host) {
            let subpath = "";
            if (resourceURLComponents.host) {
                subpath += resourceURLComponents.host;
                if (resourceURLComponents.port)
                    subpath += ":" + resourceURLComponents.port;
                subpath += resourceURLComponents.path;
            } else {
                // Remove the leading "/" so there isn't an empty folder.
                subpath += resourceURLComponents.path.substring(1);
            }
            return subpath;
        }

        // Same host, but not a subpath of the base. This implies a ".." in the relative path.
        if (!resourceURLComponents.path.startsWith(sourceMappingBasePathURLComponents.path))
            return relativePath(resourceURLComponents.path, sourceMappingBasePathURLComponents.path);

        // Same host. Just a subpath of the base.
        return resourceURLComponents.path.substring(sourceMappingBasePathURLComponents.path.length, resourceURLComponents.length);
    }

    get supportsScriptBlackboxing()
    {
        if (!super.supportsScriptBlackboxing)
            return false;

        if (!this._sourceMap.originalSourceCode.supportsScriptBlackboxing)
            return false;

        // COMPATIBILITY (macOS 15.0, iOS 18.0): Debugger.setShouldBlackboxURL.sourceRanges did not exist yet.
        return InspectorBackend.hasCommand("Debugger.setShouldBlackboxURL", "sourceRanges");
    }

    requestContentFromBackend()
    {
        // Revert the markAsFinished that was done in the constructor.
        this.revertMarkAsFinished();

        if (this._inlineContent) {
            // Force inline content to be asynchronous to match the expected load pattern.
            // FIXME: We don't know the MIME-type for inline content. Guess by analyzing the content?
            // Returns a promise.
            return Promise.resolve().then(sourceMapResourceLoaded.bind(this, {content: this._inlineContent, mimeType: this.mimeType, status: 200}));
        }

        function sourceMapResourceNotAvailable(error, content, mimeType, statusCode)
        {
            this.markAsFailed();
            return Promise.resolve({
                error: WI.UIString("An error occurred trying to load the resource."),
                content,
                mimeType,
                statusCode
            });
        }

        function sourceMapResourceLoadError(error)
        {
            WI.reportInternalError(error || "There was an unknown error calling Network.loadResource.");
            this.markAsFailed();
            return Promise.resolve({error: WI.UIString("An error occurred trying to load the resource.")});
        }

        function sourceMapResourceLoaded(parameters)
        {
            let {error, content, mimeType, status: statusCode} = parameters;

            var base64encoded = false;

            if (statusCode >= 400 || error)
                return sourceMapResourceNotAvailable.call(this, error, content, mimeType, statusCode);

            // FIXME: Add support for picking the best MIME-type. Right now the file extension is the best bet.
            // The constructor set MIME-type based on the file extension and we ignore mimeType here.

            this.markAsFinished();

            return Promise.resolve({
                content,
                mimeType,
                base64encoded,
                statusCode
            });
        }

        let target = WI.networkManager.networkTargetForCommand(this._target, "Network.loadResource");
        if (!target.hasCommand("Network.loadResource"))
            return sourceMapResourceLoadError.call(this);

        var frameIdentifier = null;
        if (this._sourceMap.originalSourceCode instanceof WI.Resource && this._sourceMap.originalSourceCode.parentFrame)
            frameIdentifier = this._sourceMap.originalSourceCode.parentFrame.id;

        if (!frameIdentifier)
            frameIdentifier = WI.networkManager.mainFrame ? WI.networkManager.mainFrame.id : "";

        return target.NetworkAgent.loadResource(frameIdentifier, this.url).then(sourceMapResourceLoaded.bind(this)).catch(sourceMapResourceLoadError.bind(this));
    }

    createSourceCodeLocation(lineNumber, columnNumber)
    {
        // SourceCodeLocations are always constructed with raw resources and raw locations. Lookup the raw location.
        let generatedPosition = this._sourceMap.findGeneratedPosition(this.url, lineNumber, columnNumber);
        if (!generatedPosition)
            return null;
        let [generatedLine, generatedColumn] = generatedPosition;

        // Keep in sync with `WI.SourceCodeLocation.prototype.resolveMappedLocation`.
        var originalSourceCode = this._sourceMap.originalSourceCode;
        if (originalSourceCode instanceof WI.Script) {
            if (!generatedLine)
                generatedColumn += originalSourceCode.range.startColumn;
            generatedLine += originalSourceCode.range.startLine;
        }

        // Create the SourceCodeLocation and since we already know the the mapped location set it directly.
        let location = originalSourceCode.createSourceMapSourceCodeLocation(generatedLine, generatedColumn);
        location._setMappedLocation(this, lineNumber, columnNumber);
        return location;
    }

    createSourceCodeTextRange(textRange)
    {
        // SourceCodeTextRanges are always constructed with raw resources and raw locations.
        // However, we can provide the most accurate mapped locations in construction.
        var startSourceCodeLocation = this.createSourceCodeLocation(textRange.startLine, textRange.startColumn);
        var endSourceCodeLocation = this.createSourceCodeLocation(textRange.endLine, textRange.endColumn);
        // An end past the last mapping has no generated location, so use the other end.
        startSourceCodeLocation ??= this.createSourceCodeLocation(textRange.endLine, textRange.endColumn);
        endSourceCodeLocation ??= this.createSourceCodeLocation(textRange.startLine, textRange.startColumn);
        if (!startSourceCodeLocation || !endSourceCodeLocation)
            return null;
        return new WI.SourceCodeTextRange(this._sourceMap.originalSourceCode, startSourceCodeLocation, endSourceCodeLocation);
    }

    get statementBoundaryPositions()
    {
        return this._statementBoundaryPositions;
    }

    updateStatementBoundaryPositionsIfNeeded()
    {
        if (this._statementBoundaryPositions)
            return;

        this._statementBoundaryPositions = [];

        let fileExtensionForMIMEType = WI.fileExtensionForMIMEType(this.mimeTypeComponents.type);
        if (!this.isScript && fileExtensionForMIMEType !== "js" && fileExtensionForMIMEType !== "jsx")
            return;

        this.requestScriptSyntaxTree((syntaxTree) => {
            if (!syntaxTree?.parsedSuccessfully)
                return;

            let boundaries = [];
            function addBoundary(position) {
                if (!position)
                    return;

                let index = insertionIndexForObjectInListSortedByFunction(position, boundaries, WI.SourceCodePosition.compare);
                if (index >= boundaries.length || !position.equals(boundaries[index]))
                    boundaries.splice(index, 0, position);
            }

            syntaxTree.forEachNode((node) => {
                if (WI.ScriptSyntaxTree.BoundaryNodeTypes.has(node.type))
                    addBoundary(node.startPosition);

                if (node.type === WI.ScriptSyntaxTree.NodeType.VariableDeclaration) {
                    for (let declaration of node.declarations.slice(1))
                        addBoundary(declaration.startPosition);
                } else if (node.type === WI.ScriptSyntaxTree.NodeType.DoWhileStatement)
                    addBoundary(node.test.startPosition);

                if (node.type === WI.ScriptSyntaxTree.NodeType.FunctionDeclaration || node.type === WI.ScriptSyntaxTree.NodeType.FunctionExpression || node.type === WI.ScriptSyntaxTree.NodeType.ArrowFunctionExpression) {
                    if (node.body?.type === WI.ScriptSyntaxTree.NodeType.BlockStatement) {
                        if (node.body.endPosition.columnNumber)
                            addBoundary(node.body.endPosition.offsetColumn(-1));
                        else
                            addBoundary(node.body.endPosition);
                    }
                }
            });
            this._statementBoundaryPositions = boundaries;
        });
    }

    // Protected

    sourceTypeForScriptSyntaxTree()
    {
        // Most tools that produce source maps almost always use modules,
        // which are (mostly) a superset of classic-script parsing,
        // so maximize the chance the original content parses successfully.
        return WI.Script.SourceType.Module;
    }
};
