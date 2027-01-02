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

WI.SourceMap = class SourceMap
{
    constructor(originalSourceCode, sourceMappingURL, sourceRoot, dataForSourceMapResourceURL, mappings)
    {
        this._originalSourceCode = originalSourceCode;
        this._sourceMappingURL = sourceMappingURL;
        this._sourceRoot = sourceRoot;
        this._mappings = mappings;

        // Built lazily by `_generatedPositionsForOriginalLine`.
        this._generatedPositionsForOriginalLineForURL = new Map;
        this._maximumOriginalLineForURL = new Map;

        this._sourceMapResourceForURL = new Map;
        for (let [sourceURL, data] of dataForSourceMapResourceURL)
            this._sourceMapResourceForURL.set(sourceURL, new WI.SourceMapResource(this, sourceURL, data));

        this._hasNames = this._mappings.some((mapping) => mapping.length > 6);
        this._nameResolverPromise = null;

        WI.SourceMap._instances.add(this);
    }

    // Static

    static get instances()
    {
        return Array.from(WI.SourceMap._instances);
    }

    static async fromJSON(originalSourceCode, sourceMappingURL, payload)
    {
        if (!payload || typeof payload !== "object")
            throw WI.SourceMap._invalidPropertyError(WI.unlocalizedString("json"));

        if (payload.version !== 3)
            throw WI.SourceMap._invalidPropertyError(WI.unlocalizedString("version"));

        if ("file" in payload && typeof payload.file !== "string")
            throw WI.SourceMap._invalidPropertyError(WI.unlocalizedString("file"));
        // Currently `file` is unused, but check it anyways for conformance.

        // https://tc39.es/ecma426/#sec-DecodeIndexSourceMap

        if (!Array.isArray(payload.sections))
            payload = {sections: [{offset: {line: 0, column: 0}, map: payload}]};

        if ("mappings" in payload)
            throw WI.SourceMap._invalidPropertyError(WI.unlocalizedString("mappings"));

        let sourceRoot = null;
        let dataForSourceMapResourceURL = new Map;
        let mappings = [];

        let lastLineNumber = -1;
        let lastColumnNumber = -1;
        for (let {offset, map} of payload.sections) {
            if (!offset || typeof offset !== "object")
                throw WI.SourceMap._invalidPropertyError(WI.unlocalizedString("offset"));

            if (!map || typeof map !== "object")
                throw WI.SourceMap._invalidPropertyError(WI.unlocalizedString("map"));

            let offsetLineNumber = offset.line;
            if (!Number.isInteger(offsetLineNumber) || offsetLineNumber < 0 || offsetLineNumber < lastLineNumber)
                throw WI.SourceMap._invalidPropertyError(WI.unlocalizedString("offset.line"));

            let offsetColumnNumber = offset.column;
            if (!Number.isInteger(offsetColumnNumber) || offsetColumnNumber < 0 || (offsetLineNumber === lastLineNumber && offsetColumnNumber <= lastColumnNumber))
                throw WI.SourceMap._invalidPropertyError(WI.unlocalizedString("offset.column"));

            // https://tc39.es/ecma426/#sec-DecodeSourceMap

            if (typeof map.mappings !== "string")
                throw WI.SourceMap._invalidPropertyError(WI.unlocalizedString("mappings"));

            if (!Array.isArray(map.sources))
                throw WI.SourceMap._invalidPropertyError(WI.unlocalizedString("sources"));

            if ("sourceRoot" in map && typeof map.sourceRoot !== "string")
                throw WI.SourceMap._invalidPropertyError(WI.unlocalizedString("sourceRoot"));
            sourceRoot = map.sourceRoot || null;

            if ("sourcesContent" in map && !Array.isArray(map.sourcesContent))
                throw WI.SourceMap._invalidPropertyError(WI.unlocalizedString("sourcesContent"));

            if ("ignoreList" in map && (!Array.isArray(map.ignoreList) || map.ignoreList.some((index) => index !== null && (!Number.isInteger(index) || index < 0 || index >= map.sources.length))))
                throw WI.SourceMap._invalidPropertyError(WI.unlocalizedString("ignoreList"));
            let ignoreList = new Set(map.ignoreList || []);

            if ("names" in map && (!Array.isArray(map.names) || map.names.some((name) => typeof name !== "string")))
                throw WI.SourceMap._invalidPropertyError(WI.unlocalizedString("names"));
            let names = map.names || [];

            let sourceURLs = [];
            for (let i = 0; i < map.sources.length; ++i) {
                let sourceURL = map.sources[i];
                if (sourceURL !== null && typeof sourceURL !== "string")
                    throw WI.SourceMap._invalidPropertyError(WI.unlocalizedString("sources"));

                if (sourceURL) {
                    if (sourceRoot && sourceURL.charAt(0) !== "/")
                        sourceURL = sourceRoot.replace(/\/+$/, "") + "/" + sourceURL;
                    sourceURL = absoluteURL(sourceURL, sourceMappingURL) || sourceURL;
                }

                sourceURLs.push(sourceURL);

                let inlineContent = null;
                if (map.sourcesContent) {
                    inlineContent = map.sourcesContent[i];
                    if (inlineContent !== null && typeof inlineContent !== "string")
                        throw WI.SourceMap._invalidPropertyError(WI.unlocalizedString("sourcesContent"));
                }

                dataForSourceMapResourceURL.set(sourceURL, {
                    inlineContent,
                    ignored: ignoreList.has(i),
                });
            }

            let rangeMappings = null;
            if (map.rangeMappings) {
                if (typeof map.rangeMappings !== "string")
                    throw WI.SourceMap._invalidPropertyError(WI.unlocalizedString("rangeMappings"));
                rangeMappings = new WI.SourceMap._RangeMappings(map.rangeMappings);
            }

            // https://tc39.es/ecma426/#sec-mappings

            let originalLine = 0;
            let originalColumn = 0;
            let sourceURLIndex = 0;
            let nameIndex = 0;
            let generatedLine = offsetLineNumber;
            let generatedColumn = offsetColumnNumber;
            let lineIndex = 0;
            let nextRangeMapping = NaN;
            let vlq = new WI.SourceMap._VLQ(WI.SourceMap._invalidPropertyError("mappings"), map.mappings);

            const workInterval = 10;
            let startTime = Date.now();
            while (true) {
                if (vlq.peekNextCharacter() === ",")
                    vlq.takeNextCharacter();
                else {
                    while (vlq.peekNextCharacter() === ";") {
                        ++generatedLine;
                        generatedColumn = 0;
                        if (rangeMappings) {
                            // It's an error if a range mapping pointed past the mappings on a line.
                            if (!isNaN(nextRangeMapping) && nextRangeMapping >= lineIndex)
                                throw WI.SourceMap._invalidPropertyError(WI.unlocalizedString("rangeMappings"));
                            rangeMappings.nextLine();
                            nextRangeMapping = NaN;
                        }
                        lineIndex = 0;
                        vlq.takeNextCharacter();
                    }
                    if (!vlq.hasNextCharacter())
                        break;
                }

                let isRangeMapping = false;
                if (rangeMappings) {
                    if (isNaN(nextRangeMapping) || lineIndex > nextRangeMapping)
                        nextRangeMapping = rangeMappings.decodeNextEntry();
                    isRangeMapping = nextRangeMapping === lineIndex;
                }

                let relativeGeneratedColumn = vlq.decode();
                if (relativeGeneratedColumn === WI.SourceMap._VLQ.AtSeparator)
                    throw WI.SourceMap._invalidPropertyError(WI.unlocalizedString("mappings"));

                generatedColumn += relativeGeneratedColumn;
                if (generatedColumn < 0)
                    throw WI.SourceMap._invalidPropertyError(WI.unlocalizedString("mappings"));

                let relativeSourceURLIndex = vlq.decode();
                let relativeOriginalLine = vlq.decode();
                let relativeOriginalColumn = vlq.decode();
                if (relativeOriginalColumn !== WI.SourceMap._VLQ.AtSeparator) {
                    sourceURLIndex += relativeSourceURLIndex;
                    originalLine += relativeOriginalLine;
                    originalColumn += relativeOriginalColumn;
                    if (sourceURLIndex < 0 || sourceURLIndex >= sourceURLs.length || originalLine < 0 || originalColumn < 0)
                        throw WI.SourceMap._invalidPropertyError(WI.unlocalizedString("mappings"));

                    let name = null;
                    let relativeNameIndex = vlq.decode();
                    if (relativeNameIndex !== WI.SourceMap._VLQ.AtSeparator) {
                        nameIndex += relativeNameIndex;
                        if (nameIndex < 0 || nameIndex >= names.length)
                            throw WI.SourceMap._invalidPropertyError(WI.unlocalizedString("mappings"));
                        name = names[nameIndex];
                    }

                    if (vlq.hasNextCharacter() && !vlq.atSeparator())
                        throw WI.SourceMap._invalidPropertyError(WI.unlocalizedString("mappings"));

                    let mapping = [generatedLine, generatedColumn, sourceURLs[sourceURLIndex], originalLine, originalColumn, isRangeMapping];

                    if (name !== null)
                        mapping.push(name);

                    mappings.push(mapping);
                    ++lineIndex;
                } else {
                    if (relativeSourceURLIndex !== WI.SourceMap._VLQ.AtSeparator)
                        throw WI.SourceMap._invalidPropertyError(WI.unlocalizedString("mappings"));

                    // A mapping without an original position cannot be a range mapping.
                    if (rangeMappings && isRangeMapping)
                        throw WI.SourceMap._invalidPropertyError(WI.unlocalizedString("rangeMappings"));

                    console.assert(relativeOriginalLine === WI.SourceMap._VLQ.AtSeparator, relativeOriginalLine);
                    mappings.push([generatedLine, generatedColumn]);
                    ++lineIndex;
                }

                if (Date.now() - startTime > workInterval) {
                    await Promise.delay(); // yield

                    startTime = Date.now();
                }
            }

            if (rangeMappings) {
                if (nextRangeMapping !== null && nextRangeMapping >= lineIndex)
                    throw WI.SourceMap._invalidPropertyError(WI.unlocalizedString("rangeMappings"));
                rangeMappings.endMappings();
            }

            lastLineNumber = offsetLineNumber;
            lastColumnNumber = offsetColumnNumber;
        }

        // Ensure ordering for binary search in `findOriginalPosition` in case there are negative offsets.
        mappings.sort((a, b) => {
            return a[0] - b[0] // generatedLine
                || a[1] - b[1] // generatedColumn
                || !a[2] - !b[2] // sourceURL (if present)
                || (a[3] ?? 0) - (b[3] ?? 0) // originalLine (if present)
                || (a[4] ?? 0) - (b[4] ?? 0); // originalColumn (if present)
        });

        return new WI.SourceMap(originalSourceCode, sourceMappingURL, sourceRoot, dataForSourceMapResourceURL, mappings);
    }

    static _invalidPropertyError(property)
    {
        const message = WI.UIString("invalid \u0022%s\u0022", "invalid \u0022%s\u0022 @ Source Map", "Error message template when failing to parse a JS source map.");
        return message.format(property);
    }

    // Public

    get originalSourceCode() { return this._originalSourceCode; }
    get sourceMappingURL() { return this._sourceMappingURL; }
    get hasNames() { return this._hasNames; }

    get sourceMappingBasePathURLComponents()
    {
        if (this._sourceMappingURLBasePathComponents)
            return this._sourceMappingURLBasePathComponents;

        if (this._sourceRoot) {
            var baseURLPath = absoluteURL(this._sourceRoot, this._sourceMappingURL);
            console.assert(baseURLPath);
            if (baseURLPath) {
                var urlComponents = parseURL(baseURLPath);
                if (!/\/$/.test(urlComponents.path))
                    urlComponents.path += "/";
                this._sourceMappingURLBasePathComponents = urlComponents;
                return this._sourceMappingURLBasePathComponents;
            }
        }

        var urlComponents = parseURL(this._sourceMappingURL);

        // Fallback for JavaScript debuggable named scripts that may not have a complete URL.
        if (!urlComponents.path)
            urlComponents.path = this._sourceMappingURL || "";

        urlComponents.path = urlComponents.path.substring(0, urlComponents.path.lastIndexOf(urlComponents.lastPathComponent));
        urlComponents.lastPathComponent = null;
        this._sourceMappingURLBasePathComponents = urlComponents;
        return this._sourceMappingURLBasePathComponents;
    }

    get resources()
    {
        return Array.from(this._sourceMapResourceForURL.values());
    }

    calculateBlackboxSourceRangesForProtocol()
    {
        console.assert(this._originalSourceCode instanceof WI.Script, this._originalSourceCode);

        let blackboxedURLs = {};

        let sourceRanges = [];

        let startLine = undefined;
        let startColumn = undefined;
        for (let [lineNumber, columnNumber, url] of this._mappings) {
            if (!url)
                continue;

            blackboxedURLs[url] ??= !!WI.debuggerManager.blackboxDataForSourceCode(this._sourceMapResourceForURL.get(url));

            if (blackboxedURLs[url]) {
                startLine ??= lineNumber;
                startColumn ??= columnNumber;
            } else if (startLine !== undefined && startColumn !== undefined) {
                sourceRanges.push(startLine, startColumn, lineNumber, columnNumber);

                startLine = undefined;
                startColumn = undefined;
            }
        }
        if (startLine !== undefined && startColumn !== undefined)
            sourceRanges.push(startLine, startColumn, this._originalSourceCode.range.endLine, this._originalSourceCode.range.endColumn);

        return sourceRanges;
    }

    findOriginalPosition(lineNumber, columnNumber)
    {
        var first = 0;
        var count = this._mappings.length;
        while (count > 1) {
            var step = count >> 1;
            var middle = first + step;
            var mapping = this._mappings[middle];
            if (lineNumber < mapping[0] || (lineNumber === mapping[0] && columnNumber < mapping[1]))
                count = step;
            else {
                first = middle;
                count -= step;
            }
        }

        let [generatedLine, generatedColumn, sourceURL, originalLine, originalColumn, isRangeMapping] = this._mappings[first] || [];
        if (isNaN(originalLine) || isNaN(originalColumn))
            return null;
        if (!first && (lineNumber < generatedLine || (lineNumber === generatedLine && columnNumber < generatedColumn)))
            return null;
        let sourceMapResource = this._sourceMapResourceForURL.get(sourceURL);
        if (!sourceMapResource)
            return null;
        if (isRangeMapping) {
            originalLine += lineNumber - generatedLine;
            if (lineNumber === generatedLine)
                originalColumn += columnNumber - generatedColumn;
            else
                originalColumn = columnNumber;
        }
        return [sourceMapResource, originalLine, originalColumn];
    }

    findOriginalName(lineNumber, columnNumber)
    {
        let mapping = this._mappings[this._mappings.upperBound([lineNumber, columnNumber], (a, b) => a[0] - b[0] || a[1] - b[1]) - 1] || [];
        if (mapping[0] !== lineNumber || mapping[1] !== columnNumber)
            return null;
        return mapping[6] ?? null;
    }

    nameResolver()
    {
        this._nameResolverPromise ||= new Promise((resolve) => {
            if (!this._hasNames || !(this._originalSourceCode instanceof WI.Script)) {
                resolve(null);
                return;
            }

            this._originalSourceCode.requestScriptSyntaxTree((scriptSyntaxTree) => {
                resolve(WI.SourceMapNameResolver.create(this, scriptSyntaxTree));
            });
        });
        return this._nameResolverPromise;
    }

    findGeneratedPosition(sourceURL, lineNumber, columnNumber = 0)
    {
        let generatedPositionsForOriginalLine = this._generatedPositionsForOriginalLine(sourceURL);

        // Search backwards in case the queried line is in the span of a range mapping.
        for (let currentLine = lineNumber; currentLine >= 0; --currentLine) {
            let generatedPositions = generatedPositionsForOriginalLine.get(currentLine);
            if (!generatedPositions)
                continue;

            let offset = lineNumber - currentLine;
            for (let [generatedLine, generatedColumn, originalColumn, rangeEndGeneratedLine, rangeEndGeneratedColumn] of generatedPositions) {
                if (isNaN(rangeEndGeneratedLine) || isNaN(rangeEndGeneratedColumn))
                    continue;
                if (offset === 0 && columnNumber < originalColumn)
                    continue;

                let resolvedLine = generatedLine + offset;
                let resolvedColumn = offset === 0 ? generatedColumn + columnNumber - originalColumn : columnNumber;
                if (resolvedLine > rangeEndGeneratedLine || (resolvedLine === rangeEndGeneratedLine && resolvedColumn >= rangeEndGeneratedColumn))
                    continue;

                return [resolvedLine, resolvedColumn];
            }
            break;
        }

        // Use the first mapping at or after the queried column, else the last mapping of the line.
        // When several mappings share the same original column, the first one in generated order wins.
        let generatedPositions = generatedPositionsForOriginalLine.get(lineNumber);
        if (generatedPositions) {
            let column = Math.min(columnNumber, generatedPositions.lastValue[2]);
            let generatedPosition = generatedPositions.find((position) => position[2] >= column);
            return [generatedPosition[0], generatedPosition[1]];
        }

        let maximumOriginalLine = this._maximumOriginalLineForURL.get(sourceURL);
        for (let currentLine = lineNumber + 1; currentLine <= maximumOriginalLine; ++currentLine) {
            let generatedPositions = generatedPositionsForOriginalLine.get(currentLine);
            if (generatedPositions)
                return [generatedPositions[0][0], generatedPositions[0][1]];
        }
        return null;
    }

    _generatedPositionsForOriginalLine(sourceURL)
    {
        let generatedPositionsForOriginalLine = this._generatedPositionsForOriginalLineForURL.get(sourceURL);
        if (!generatedPositionsForOriginalLine) {
            generatedPositionsForOriginalLine = new Map;
            let maximumOriginalLine = -1;
            for (let [index, [generatedLine, generatedColumn, url, originalLine, originalColumn, isRangeMapping]] of this._mappings.entries()) {
                if (url !== sourceURL)
                    continue;
                let generatedPosition = [generatedLine, generatedColumn, originalColumn];
                if (isRangeMapping && (index + 1 < this._mappings.length)) {
                    generatedPosition.push(this._mappings[index + 1][0]); // rangeEndGeneratedLine
                    generatedPosition.push(this._mappings[index + 1][1]); // rangeEndGeneratedColumn
                }
                generatedPositionsForOriginalLine.getOrInsert(originalLine, []).push(generatedPosition);
                maximumOriginalLine = Math.max(maximumOriginalLine, originalLine);
            }
            for (let generatedPositions of generatedPositionsForOriginalLine.values())
                generatedPositions.sort((a, b) => a[2] - b[2]);
            this._generatedPositionsForOriginalLineForURL.set(sourceURL, generatedPositionsForOriginalLine);
            this._maximumOriginalLineForURL.set(sourceURL, maximumOriginalLine);
        }
        return generatedPositionsForOriginalLine;
    }
};

WI.SourceMap._instances = new IterableWeakSet;

WI.SourceMap._VLQ = class VLQ
{
    constructor(context, string)
    {
        this._context = context;

        this._string = string;
        this._position = 0;

        if (!WI.SourceMap._VLQ._base64Map) {
            const base64Digits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
            WI.SourceMap._VLQ._base64Map = {};
            for (let i = 0; i < base64Digits.length; ++i)
                WI.SourceMap._VLQ._base64Map[base64Digits[i]] = i;
        }
    }

    hasNextCharacter()
    {
        return this._position < this._string.length;
    }

    peekNextCharacter()
    {
        return this._string[this._position];
    }

    takeNextCharacter()
    {
        return this._string[this._position++];
    }

    atSeparator()
    {
        let char = this.peekNextCharacter();
        return char === "," || char === ";";;
    }

    decode({unsigned} = {})
    {
        // https://tc39.es/ecma426/#sec-base64-vlq

        if (!this.hasNextCharacter() || this.atSeparator())
            return WI.SourceMap._VLQ.AtSeparator;

        let base64Map = WI.SourceMap._VLQ._base64Map;

        let char = this.takeNextCharacter();
        if (!(char in base64Map))
            throw this._context;

        let byte = base64Map[char];
        let sign = (!unsigned && (byte & 0x01)) ? -1 : 1;
        let signMask = unsigned ? 0x1F : 0x0F;
        let value = (byte >> !unsigned) & signMask;
        let shift = unsigned ? 32 : 16;
        while (byte & 0x20) {
            if (!this.hasNextCharacter() || this.atSeparator())
                throw this._context;

            char = this.takeNextCharacter();
            if (!(char in base64Map))
                throw this._context;

            byte = base64Map[char];
            let chunk = byte & 0x1F;
            value += chunk * shift;
            if (value >= 2_147_483_648)
                throw this._context;
            shift *= 32;
        }

        if (value === 0 && sign === -1)
            return -2_147_483_648;

        return value * sign;
    }
};

WI.SourceMap._VLQ.AtSeparator = Symbol("separator");

WI.SourceMap._RangeMappings = class RangeMappings
{
    constructor(string)
    {
        this._context = WI.SourceMap._invalidPropertyError("rangeMappings");
        this._string = string;
        this._decoder = new WI.SourceMap._VLQ(this._context, string);
        this._currentIndexIntoMappings = NaN;
    }

    decodeNextEntry()
    {
        if (!this._decoder.hasNextCharacter())
            return null;

        if (this._decoder.peekNextCharacter() === ";")
            return null;

        let vlq = this._decoder.decode({unsigned: true});
        if ((!isNaN(this._currentIndexIntoMappings) && vlq === 0) || vlq === WI.SourceMap._VLQ.AtSeparator)
            throw this._context;
        if (isNaN(this._currentIndexIntoMappings))
           this._currentIndexIntoMappings = vlq;
        else
           this._currentIndexIntoMappings += vlq;
        return this._currentIndexIntoMappings;
    }

    nextLine()
    {
        if (!this._decoder.hasNextCharacter())
          return;
        if (this._decoder.peekNextCharacter() !== ";")
            throw this._context;

        this._decoder.takeNextCharacter();
        this._currentIndexIntoMappings = NaN;
    }

    endMappings()
    {
        // If we finish consuming mappings, then we should have either trailing lines or nothing.
        while (this._decoder.hasNextCharacter()) {
            if (this._decoder.peekNextCharacter() !== ";")
                throw this._context;
            this._decoder.takeNextCharacter();
        }
    }
}
