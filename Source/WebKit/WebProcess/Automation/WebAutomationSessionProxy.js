/*
 * Copyright (C) 2016 Apple Inc. All rights reserved.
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

//# sourceURL=__InjectedScript_WebAutomationSessionProxy.js

(function (sessionIdentifier, currentFrameIdentifier, evaluate, createUUID, isValidNodeIdentifier, isKnownReference, addKnownReference, shadowRootForElement, bidiRemoteValueType, frameIdentifierForWindowProxy, shadowRootMode, accessibilityPropertiesForElement, callFunctionWithUserActivation, isPromise, textForError, createBidiChannel, bidiNodeProperties, shadowIncludingRoot) {

const sessionNodePropertyName = "session-node-" + sessionIdentifier;

// FIXME: These are captured when the session first uses this global object, which can be after page
// script has replaced them.
const convertToString = String;
const dateToISOString = Date.prototype.toISOString;
const defineProperty = Object.defineProperty;
const jsonParse = JSON.parse;
const jsonStringify = JSON.stringify;
// Maps that hold nodes are only used through these, so that page script that replaces Map or its methods
// afterwards never receives a node, such as a closed shadow root.
const mapConstructor = Map;
const mapDelete = Map.prototype.delete;
const mapForEach = Map.prototype.forEach;
const mapGet = Map.prototype.get;
const mapHas = Map.prototype.has;
const mapSet = Map.prototype.set;
const objectHasOwn = Object.hasOwn;
const objectPrototypeToString = Object.prototype.toString;
const objectSetPrototypeOf = Object.setPrototypeOf;
const promiseConstructor = Promise;
const promiseReject = Promise.reject;
const promiseResolve = Promise.resolve;
const promiseThen = Promise.prototype.then;
const reflectApply = Reflect.apply;
const regExpTest = RegExp.prototype.test;
const setForEach = Set.prototype.forEach;

const elementNodeType = 1;
const attributeNodeType = 2;
const documentNodeType = 9;
const documentFragmentNodeType = 11;

const htmlNamespace = "http://www.w3.org/1999/xhtml";

// XPathResult.ORDERED_NODE_SNAPSHOT_TYPE.
const xpathOrderedNodeSnapshotType = 7;

// Errors that browsingContext.locateNodes reports, named after the ErrorMessage values in Automation.json.
const bidiLocateNodesErrorNames = new Set(["InvalidParameter", "InvalidSelector", "NodeNotFound", "InternalError"]);

// The UI process can't parse JSON that is nested more than 1000 levels deep. This leaves room for
// the message around a remote value, and for the levels inside the innermost remote value.
const maxBidiRemoteValueJSONDepth = 900;

// https://tc39.es/ecma262/#sec-date-time-string-format, including expanded years.
// Date parsing checks the field ranges.
const dateTimeStringFormat = (() => {
    const year = String.raw`(?!-000000)(?:[+-]\d{6}|\d{4})`;
    const date = String.raw`${year}(?:-\d{2}(?:-\d{2})?)?`;
    const offset = String.raw`(?:Z|[+-]\d{2}:\d{2})`;
    const time = String.raw`T\d{2}:\d{2}(?::\d{2}(?:\.\d{3})?)?${offset}?`;
    return new RegExp(`^${date}(?:${time})?$`);
})();

// How deep in JSON the remote value being built is. Page script could intercept this if it were a property
// of the proxy object.
let bidiRemoteValueJSONDepth = 0;

// Serialized values are built from objects and arrays without a prototype, so that page script can't read them
// through accessors on Object.prototype or Array.prototype, such as the toJSON that JSON.stringify looks up on
// every object, or replace how they're filled. JSON.stringify still writes an array without a prototype as an array.
function createSerializedList(...items)
{
    let list = objectSetPrototypeOf([], null);
    for (let i = 0; i < items.length; ++i)
        appendToSerializedList(list, items[i]);
    return list;
}

function appendToSerializedList(list, item)
{
    defineProperty(list, list.length, { __proto__: null, value: item, writable: true, enumerable: true, configurable: true });
}

function bidiValueCanHaveHandle(value)
{
    return value !== undefined && value !== null
        && typeof value !== "boolean" && typeof value !== "number" && typeof value !== "string" && typeof value !== "bigint";
}

function safelyReadStringProperty(value, property)
{
    if (value === null || value === undefined)
        return undefined;

    try {
        let propertyValue = value[property];
        if (typeof propertyValue === "string")
            return propertyValue;
    } catch { }

    return undefined;
}

function exceptionText(error)
{
    try {
        let text = convertToString(error);
        if (typeof text === "string")
            return text;
    } catch { }

    try {
        let text = reflectApply(objectPrototypeToString, error, []);
        if (typeof text === "string")
            return text;
    } catch { }

    return "";
}

function resolvePromise(value)
{
    return reflectApply(promiseResolve, promiseConstructor, [value]);
}

function rejectPromise(error)
{
    return reflectApply(promiseReject, promiseConstructor, [error]);
}

function createBidiScriptError(error, name, fallbackMessage)
{
    let message = typeof error === "string" ? error : safelyReadStringProperty(error, "message");
    return {
        name,
        message: message || fallbackMessage
    };
}

class InvalidArgumentError extends Error
{
    constructor(message)
    {
        super(message);
        this.name = "InvalidParameter";
    }
}

class NoSuchHandleError extends Error
{
    name = "NoSuchHandle";
}

class NoSuchNodeError extends Error
{
    name = "NodeNotFound";
}

let AutomationSessionProxy = class AutomationSessionProxy
{
    // WebAutomationSessionProxy::discardBidiHandleState clears this own property.
    _bidiHandleState;

    constructor()
    {
        // FIXME: <https://webkit.org/b/328548> Use weak node-reference storage for Classic and BiDi.
        this._nodeToIdMap = new mapConstructor;
        this._idToNodeMap = new mapConstructor;
        this._staleIdentifiers = new Set;
    }

    // Public

    evaluateJavaScriptFunction(functionString, argumentStrings, expectsImplicitCallbackArgument, forceUserGesture, frameID, callbackID, resultCallback, callbackTimeout)
    {
        this._execute(functionString, argumentStrings, expectsImplicitCallbackArgument, callbackTimeout)
            .then(result => { resultCallback(frameID, callbackID, this._jsonStringify(result)); })
            .catch(error => {
                // A script can throw any value, but the callback treats a string as a successful result, and reads an error's name and message from an object.
                // The object has its own name, so that page script can't supply one through Object.prototype.
                if (error === null || (typeof error !== "object" && typeof error !== "function"))
                    error = { name: "Error", message: convertToString(error) };
                resultCallback(frameID, callbackID, error);
            });
    }

    executePreloadScript(functionDeclaration)
    {
        let functionValue = evaluate("(" + functionDeclaration + ")");
        if (typeof functionValue !== "function")
            throw new TypeError("Script did not evaluate to a function.");

        reflectApply(functionValue, null, []);
    }

    evaluateBidiScript(expression, awaitPromise, maxObjectDepth, maxDomDepth, includeShadowTree, resultOwnershipRoot, userActivation, frameID, callbackID, resultCallback, callbackTimeout)
    {
        // FIXME: <https://webkit.org/b/328581> The handle table needs a Map constructor that page script cannot replace.
        // A page-defined constructor can make handle storage throw before the result callback runs.
        if (resultOwnershipRoot)
            this._bidiHandleState ??= { __proto__: null, generation: {}, handles: new Map };
        let handleGeneration = this._bidiHandleState?.generation;
        this._executeBidiScript(expression, awaitPromise, maxObjectDepth, maxDomDepth, includeShadowTree, userActivation, callbackTimeout).then(({ result, value }) => {
            let handle;
            let serializedResult;
            let serializationError;
            try {
                if (resultOwnershipRoot && bidiValueCanHaveHandle(value) && handleGeneration === this._bidiHandleState?.generation) {
                    handle = "handle-" + createUUID();
                    let remoteValue = result.success ? result.result : result.error.exception;
                    defineProperty(remoteValue, "handle", { __proto__: null, value: handle, enumerable: true });
                }
                serializedResult = jsonStringify(result);
            } catch (error) {
                serializationError = createBidiScriptError(error, "InternalError", "Script result serialization failed.");
            }

            if (serializationError) {
                resultCallback(frameID, callbackID, serializationError);
                return;
            }

            if (typeof serializedResult !== "string") {
                resultCallback(frameID, callbackID, createBidiScriptError(undefined, "InternalError", "Script result serialization failed."));
                return;
            }

            // Serialization can run page code. Check the generation again before retaining the value.
            let handleState = this._bidiHandleState;
            if (resultOwnershipRoot && handleGeneration !== handleState?.generation) {
                resultCallback(frameID, callbackID, { name: "FrameNotFound", message: "The script realm is no longer available." });
                return;
            }
            // FIXME: <https://webkit.org/b/333032> The WebProcess needs to release this handle
            // if the UIProcess rejects the reply or serialization omits the handle from an accepted reply.
            if (handle)
                reflectApply(mapSet, handleState.handles, [handle, value]);
            resultCallback(frameID, callbackID, serializedResult);
        }, error => {
            let name = safelyReadStringProperty(error, "name");
            if (name !== "JavaScriptTimeout")
                name = "InternalError";
            let fallbackMessage = name === "JavaScriptTimeout" ? "Script evaluation timed out." : "Script evaluation failed.";
            resultCallback(frameID, callbackID, createBidiScriptError(error, name, fallbackMessage));
        });
    }

    releaseBidiHandles(handles)
    {
        let handleMap = this._bidiHandleState?.handles;
        if (!handleMap)
            return;
        for (let i = 0; i < handles.length; ++i)
            reflectApply(mapDelete, handleMap, [handles[i]]);
    }

    // https://w3c.github.io/webdriver-bidi/#command-browsingContext-locateNodes
    // The UI process validates the parameters. Returns a JSON string, either { nodes } with each node serialized
    // as a remote value, or { error, message } where error names an ErrorMessage value.
    locateNodesForBidi(locatorString, startNodeIdentifiers, maxNodeCount, maxObjectDepth, maxDomDepth, includeShadowTree, containerElement)
    {
        try {
            // Check the type of each start node before clearing stale nodes, since a node that isn't in the document, such as an
            // attribute, is invalid as a start node rather than unknown.
            if (startNodeIdentifiers)
                startNodeIdentifiers.forEach(identifier => this._validateBidiLocateNodesStartNodeType(identifier));

            this._clearStaleNodes();

            let locator = JSON.parse(locatorString);
            let contextNodes = startNodeIdentifiers ? startNodeIdentifiers.map(identifier => this._deserializeBidiSharedReference(identifier)) : [document];
            let nodes;
            if (locator.type === "context") {
                // The UI process checked that the context is a child of this one, and the web process found its container element.
                if (startNodeIdentifiers)
                    throw { name: "InvalidParameter", message: "The context locator can't be used with startNodes." };
                nodes = containerElement ? [containerElement] : [];
            } else
                nodes = this._bidiLocateNodes(locator, contextNodes, maxNodeCount);

            // Each node gets its own serialization internal map.
            // Not nodes.map(), which page script can replace and which would then receive the nodes.
            let serializedNodes = createSerializedList();
            for (let i = 0; i < nodes.length; ++i)
                appendToSerializedList(serializedNodes, this.serializeBidiRemoteValue(nodes[i], maxObjectDepth, maxDomDepth, includeShadowTree, new mapConstructor));
            return jsonStringify({ __proto__: null, nodes: serializedNodes });
        } catch (error) {
            let name = safelyReadStringProperty(error, "name");
            if (!bidiLocateNodesErrorNames.has(name))
                name = "InternalError";
            return jsonStringify({ error: name, message: safelyReadStringProperty(error, "message") || "" });
        }
    }

    evaluateBidiCallFunction(functionDeclaration, argumentStrings, thisString, awaitPromise, maxObjectDepth, maxDomDepth, includeShadowTree, userActivation, frameID, callbackID, resultCallback, callbackTimeout)
    {
        // Chain with the built-in then, since page script can replace Promise.prototype.then.
        reflectApply(promiseThen, this._executeBidiCallFunction(functionDeclaration, argumentStrings, thisString, awaitPromise, maxObjectDepth, maxDomDepth, includeShadowTree, userActivation, callbackTimeout), [result => {
            let serializedResult;
            let serializationError;
            try {
                serializedResult = jsonStringify(result);
            } catch (error) {
                serializationError = createBidiScriptError(error, "InternalError", "Script result serialization failed.");
            }

            if (serializationError) {
                resultCallback(frameID, callbackID, serializationError);
                return;
            }

            if (typeof serializedResult !== "string") {
                resultCallback(frameID, callbackID, createBidiScriptError(undefined, "InternalError", "Script result serialization failed."));
                return;
            }

            resultCallback(frameID, callbackID, serializedResult);
        }, error => {
            let name = safelyReadStringProperty(error, "name");
            if (name !== "JavaScriptTimeout" && name !== "InvalidParameter" && name !== "NoSuchHandle" && name !== "NodeNotFound")
                name = "InternalError";
            let fallbackMessage = name === "JavaScriptTimeout" ? "Script evaluation timed out." : "Script call failed.";
            resultCallback(frameID, callbackID, createBidiScriptError(error, name, fallbackMessage));
        }]);
    }

    nodeForIdentifier(identifier)
    {
        this._clearStaleNodes();
        return this._nodeForIdentifier(identifier);
    }

    nodeForSharedId(identifier)
    {
        return this._nodeForIdentifier(identifier);
    }

    sharedIdForNode(node)
    {
        return this._identifierForNode(node);
    }

    // Private

    _execute(functionString, argumentStrings, expectsImplicitCallbackArgument, callbackTimeout)
    {
        let timeoutPromise;
        let timeoutIdentifier = 0;
        if (callbackTimeout >= 0) {
            timeoutPromise = new Promise((resolve, reject) => {
                timeoutIdentifier = setTimeout(() => {
                    reject({ name: "JavaScriptTimeout", message: `script timed out after ${callbackTimeout}ms` });
                }, callbackTimeout);
            });
        }

        let promise = new Promise((resolve, reject) => {
            // Split initial line comments like "//# __injectedScript" source map that would break the async expression below.
            let lines = functionString.split("\n");
            let prefixLines = [];
            while (lines && lines[0].startsWith("//")) {
                prefixLines.push(lines.shift());
            }
            functionString = lines.join("\n");

            let prefix = prefixLines.join("\n")
            if (prefix)
                prefix += "\n";

            // The script is expected to be a function declaration. Evaluate it inside parenthesis to get the function value.
            let functionValue = evaluate(prefix + "(async " + functionString + ")");
            if (typeof functionValue !== "function")
                reject(new TypeError("Script did not evaluate to a function."));

            this._clearStaleNodes();

            let argumentValues = argumentStrings.map(this._jsonParse, this);
            if (expectsImplicitCallbackArgument)
                argumentValues.push(resolve);
            let resultPromise = functionValue.apply(null, argumentValues);

            let promises = [resultPromise];
            if (timeoutPromise)
                promises.push(timeoutPromise);
            Promise.race(promises)
                .then(result => {
                    if (!expectsImplicitCallbackArgument) {
                        resolve(result);
                    }
                })
                .catch(error => {
                    reject(error);
                });
        });

        // Async scripts can call Promise.resolve() in the function script, generating a new promise that is resolved in a
        // timer (see w3c test execute_async_script/promise.py::test_promise_resolve_timeout). In that case, the internal race
        // finishes resolved, so we need to start a new one here to wait for the second promise to be resolved or the timeout.
        let promises = [promise];
        if (timeoutPromise)
            promises.push(timeoutPromise);
        return Promise.race(promises)
            .finally(() => {
                if (timeoutIdentifier) {
                    clearTimeout(timeoutIdentifier);
                }
            });
    }

    _executeBidiScript(expression, awaitPromise, maxObjectDepth, maxDomDepth, includeShadowTree, userActivation, callbackTimeout)
    {
        let timeoutPromise;
        let timeoutIdentifier = 0;
        if (callbackTimeout >= 0) {
            timeoutPromise = new Promise((resolve, reject) => {
                timeoutIdentifier = setTimeout(() => {
                    reject({ name: "JavaScriptTimeout", message: `script timed out after ${callbackTimeout}ms` });
                }, callbackTimeout);
            });
        }

        let promise = new Promise((resolve, reject) => {
            this._clearStaleNodes();

            let resolveWithExceptionResult = error => {
                resolve({ __proto__: null, result: this._bidiExceptionResult(error), value: error });
            };

            let serializeAndResolveResult = value => {
                try {
                    let serializedValue = this.serializeBidiRemoteValue(value, maxObjectDepth, maxDomDepth, includeShadowTree);
                    resolve({ __proto__: null, result: { __proto__: null, success: true, result: serializedValue }, value });
                } catch (error) {
                    reject(createBidiScriptError(error, "InternalError", "Script result serialization failed."));
                }
            };

            let result;
            try {
                result = callFunctionWithUserActivation(userActivation, evaluate, null, expression);
            } catch (error) {
                resolveWithExceptionResult(error);
                return;
            }

            if (awaitPromise && result) {
                try {
                    let then = result.then;
                    if (typeof then === "function") {
                        reflectApply(then, result, [serializeAndResolveResult, resolveWithExceptionResult]);
                        return;
                    }
                } catch (error) {
                    resolveWithExceptionResult(error);
                    return;
                }
            }

            serializeAndResolveResult(result);
        });

        // FIXME: <https://webkit.org/b/328581> Prevent page-defined array iterators from affecting script.evaluate.
        let promises = [promise];
        if (timeoutPromise)
            promises.push(timeoutPromise);
        return Promise.race(promises)
            .finally(() => {
                if (timeoutIdentifier) {
                    clearTimeout(timeoutIdentifier);
                }
            });
    }

    // Builds the exception result of script.evaluate and script.callFunction.
    _bidiExceptionResult(error)
    {
        let serializedException;
        try {
            serializedException = this.serializeBidiRemoteValue(error);
        } catch {
            // Report the exception without its contents instead of failing the command. Only an
            // object can fail to serialize.
            serializedException = { __proto__: null, type: bidiRemoteValueType(error) ?? "object" };
        }

        let errorProperties = {
            __proto__: null,
            exception: serializedException,
            text: exceptionText(error),
            stack: safelyReadStringProperty(error, "stack")
        };
        return { __proto__: null, success: false, error: errorProperties };
    }

    _executeBidiCallFunction(functionDeclaration, argumentStrings, thisString, awaitPromise, maxObjectDepth, maxDomDepth, includeShadowTree, userActivation, callbackTimeout)
    {
        let timeoutPromise;
        let timeoutIdentifier = 0;
        if (callbackTimeout >= 0) {
            timeoutPromise = new promiseConstructor((resolve, reject) => {
                timeoutIdentifier = setTimeout(() => {
                    reject({ name: "JavaScriptTimeout", message: `script timed out after ${callbackTimeout}ms` });
                }, callbackTimeout);
            });
        }

        let executionPromise;
        let serializeResult = value => {
            try {
                return { __proto__: null, success: true, result: this.serializeBidiRemoteValue(value, maxObjectDepth, maxDomDepth, includeShadowTree) };
            } catch (error) {
                throw createBidiScriptError(error, "InternalError", "Script result serialization failed.");
            }
        };

        try {
            // https://w3c.github.io/webdriver-bidi/#command-script-callFunction
            // The arguments are deserialized before the function declaration is evaluated, so an invalid argument
            // fails the command before the declaration has any side effects.
            this._clearStaleNodes();
            // FIXME: <https://webkit.org/b/328581> Prevent page-defined globals and array iterators from affecting
            // argument deserialization and the call.
            let argumentValues = argumentStrings.map(argument => this._deserializeBidiLocalValue(jsonParse(argument)));
            let thisValue = thisString === null ? null : this._deserializeBidiLocalValue(jsonParse(thisString));

            let lines = functionDeclaration.split("\n");
            let prefixLines = [];
            while (lines.length && lines[0].startsWith("//"))
                prefixLines.push(lines.shift());

            let prefix = prefixLines.join("\n");
            if (prefix)
                prefix += "\n";

            let functionValue;
            try {
                functionValue = evaluate(`${prefix}(${lines.join("\n")}\n)`);
            } catch (error) {
                executionPromise = resolvePromise(this._bidiExceptionResult(error));
            }

            if (!executionPromise) {
                if (typeof functionValue !== "function")
                    throw new InvalidArgumentError("Function declaration did not evaluate to a callable value.");

                let result;
                try {
                    result = callFunctionWithUserActivation(userActivation, functionValue, thisValue, ...argumentValues);
                } catch (error) {
                    executionPromise = resolvePromise(this._bidiExceptionResult(error));
                }

                if (!executionPromise) {
                    if (awaitPromise && isPromise(result))
                        // Await with the built-in then, which ECMAScript Await uses, not one that page script installed.
                        executionPromise = reflectApply(promiseThen, result, [serializeResult, error => this._bidiExceptionResult(error)]);
                    else {
                        try {
                            executionPromise = resolvePromise(serializeResult(result));
                        } catch (error) {
                            executionPromise = rejectPromise(error);
                        }
                    }
                }
            }
        } catch (error) {
            executionPromise = rejectPromise(error);
        }

        // Settle with whichever of the call and the timeout settles first. Promise.race() and finally() would
        // look up then on Promise.prototype, which page script can replace.
        return new promiseConstructor((resolve, reject) => {
            let settleWith = settle => value => {
                if (timeoutIdentifier)
                    clearTimeout(timeoutIdentifier);
                settle(value);
            };
            reflectApply(promiseThen, executionPromise, [settleWith(resolve), settleWith(reject)]);
            if (timeoutPromise)
                reflectApply(promiseThen, timeoutPromise, [settleWith(resolve), settleWith(reject)]);
        });
    }

    _deserializeBidiLocalValue(localValue)
    {
        if (!localValue || typeof localValue !== "object")
            throw new InvalidArgumentError("LocalValue must be an object.");

        // A complete RemoteValue can also be a RemoteReference. A shared ID takes precedence over a handle.
        if (objectHasOwn(localValue, "sharedId"))
            return this._deserializeBidiSharedReference(localValue.sharedId);

        if (objectHasOwn(localValue, "handle")) {
            let handle = localValue.handle;
            if (typeof handle !== "string")
                throw new InvalidArgumentError("handle must be a string.");
            let handles = this._bidiHandleState?.handles;
            let value = handles ? reflectApply(mapGet, handles, [handle]) : undefined;
            if (value === undefined)
                throw new NoSuchHandleError(`No such handle: ${handle}`);
            return value;
        }

        switch (localValue.type) {
        case "channel": {
            let properties = localValue.value;
            let options = objectHasOwn(properties, "serializationOptions") ? properties.serializationOptions : { __proto__: null };
            let maxObjectDepth = objectHasOwn(options, "maxObjectDepth") ? options.maxObjectDepth : null;
            let maxDomDepth = objectHasOwn(options, "maxDomDepth") ? options.maxDomDepth : 0;
            let includeShadowTree = objectHasOwn(options, "includeShadowTree") ? options.includeShadowTree : "none";
            let rootOwnership = objectHasOwn(properties, "ownership") && properties.ownership === "root";
            return createBidiChannel(sessionIdentifier, currentFrameIdentifier, properties.channel, rootOwnership, message =>
                this._serializeBidiChannelMessage(message, maxObjectDepth, maxDomDepth, includeShadowTree, rootOwnership));
        }
        case "undefined":
            return undefined;
        case "null":
            return null;
        case "string":
        case "boolean":
            return localValue.value;
        case "number":
            if (typeof localValue.value === "number")
                return localValue.value;
            switch (localValue.value) {
            case "NaN":
                return NaN;
            case "-0":
                return -0;
            case "Infinity":
                return Infinity;
            case "-Infinity":
                return -Infinity;
            default:
                throw new InvalidArgumentError("Invalid number LocalValue.");
            }
        case "bigint":
            try {
                return BigInt(localValue.value);
            } catch {
                throw new InvalidArgumentError("Invalid bigint LocalValue.");
            }
        case "array":
            return localValue.value.map(value => this._deserializeBidiLocalValue(value));
        case "date": {
            // FIXME: <https://webkit.org/b/328581> RegExp.prototype.test calls the regular expression's exec, which
            // page script can replace to make any string pass this check.
            if (typeof localValue.value !== "string" || !reflectApply(regExpTest, dateTimeStringFormat, [localValue.value]))
                throw new InvalidArgumentError("Invalid date LocalValue.");
            let value = new Date(localValue.value);
            if (Number.isNaN(value.valueOf()))
                throw new InvalidArgumentError("Invalid date LocalValue.");
            return value;
        }
        case "map":
            return new Map(this._deserializeBidiLocalValueEntries(localValue.value));
        case "object":
            return Object.fromEntries(this._deserializeBidiLocalValueEntries(localValue.value));
        case "regexp":
            try {
                return new RegExp(localValue.value.pattern, localValue.value.flags);
            } catch {
                throw new InvalidArgumentError("Invalid regexp LocalValue.");
            }
        case "set":
            return new Set(localValue.value.map(value => this._deserializeBidiLocalValue(value)));
        default:
            throw new InvalidArgumentError("Unsupported LocalValue type.");
        }
    }

    _deserializeBidiLocalValueEntries(entries)
    {
        return entries.map(entry => {
            let key = typeof entry[0] === "string" ? entry[0] : this._deserializeBidiLocalValue(entry[0]);
            return [key, this._deserializeBidiLocalValue(entry[1])];
        });
    }

    _serializeBidiChannelMessage(message, maxObjectDepth, maxDomDepth, includeShadowTree, rootOwnership)
    {
        let retainRoot = rootOwnership && bidiValueCanHaveHandle(message);
        let handleState = retainRoot ? this._bidiHandleState ??= { __proto__: null, generation: {}, handles: new mapConstructor } : null;
        let data = this.serializeBidiRemoteValue(message, maxObjectDepth, maxDomDepth, includeShadowTree, new mapConstructor);
        let handle = "";
        if (handleState) {
            handle = "handle-" + createUUID();
            defineProperty(data, "handle", { __proto__: null, value: handle, enumerable: true });
        }
        let serialized = jsonStringify(data);
        if (typeof serialized !== "string")
            return undefined;

        if (handleState) {
            // Serialization can run page code that retires the realm or ends the session.
            if (handleState !== this._bidiHandleState)
                return undefined;
            reflectApply(mapSet, handleState.handles, [handle, message]);
        }
        return [serialized, handle];
    }

    _jsonParse(string)
    {
        if (!string)
            return undefined;
        return JSON.parse(string, (key, value) => this._reviveJSONValue(key, value));
    }

    _jsonStringify(value)
    {
        return JSON.stringify(this._jsonClone(value));
    }

    _reviveJSONValue(key, value)
    {
        if (value && typeof value === "object" && value[sessionNodePropertyName])
            return this._nodeForIdentifier(value[sessionNodePropertyName]);
        return value;
    }

    _isCollection(value) {
        switch (Object.prototype.toString.call(value)) {
        case "[object Arguments]":
        case "[object Array]":
        case "[object FileList]":
        case "[object HTMLAllCollection]":
        case "[object HTMLCollection]":
        case "[object HTMLFormControlsCollection]":
        case "[object HTMLOptionsCollection]":
        case "[object NodeList]":
            return true;
        }
        return false;
    }

    _checkCyclic(value, stack = [])
    {
        function isCyclic(value, proxy, stack = []) {
            if (value === undefined || value === null)
                return false;

            if (typeof value === "boolean" || typeof value === "number" || typeof value === "string")
                return false;

            if (value instanceof Node)
                return false;

            if (stack.includes(value))
                return true;

            if (proxy._isCollection(value)) {
                stack.push(value);
                for (let i = 0; i < value.length; i++) {
                    if (isCyclic(value[i], proxy, stack))
                        return true;
                }

                stack.pop();
                return false;
            }

            stack.push(value);
            for (let property in value) {
                if (isCyclic(value[property], proxy, stack))
                    return true;
            }

            stack.pop();
            return false;
        }

        if (isCyclic(value, this))
            throw new TypeError("cannot serialize cyclic structures.");
    }

    _jsonClone(value)
    {
        // Internal JSON clone algorithm.
        // https://w3c.github.io/webdriver/#dfn-internal-json-clone-algorithm
        if (value === undefined || value === null)
            return null;

        if (typeof value === "boolean" || typeof value === "number" || typeof value === "string")
            return value;

        if (this._isCollection(value)) {
            this._checkCyclic(value);
            return [...value].map(item => this._jsonClone(item));
        }

        if (value instanceof Node)
            return this._createNodeHandle(value);

        // FIXME: implement window proxy serialization.

        if (typeof value.toJSON === "function")
            return value.toJSON();

        let customObject = {};
        for (let property in value) {
            this._checkCyclic(value);
            customObject[property] = this._jsonClone(value[property]);
        }
        return customObject;
    }

    _createNodeHandle(node)
    {
        if (node.ownerDocument !== window.document || !node.isConnected) {
            // https://w3c.github.io/webdriver/#dfn-internal-json-clone
            if (node instanceof Element)
                throw {name: "StaleNode", message: "Stale element found when trying to create the node handle"};
            throw {name: "NodeNotFound", message: "Stale node found when trying to create the node handle"};
        }

        return {[sessionNodePropertyName]: this._identifierForNode(node)};
    }

    _nodeForIdentifier(identifier)
    {
        if (!isValidNodeIdentifier(identifier))
            throw {name: "InvalidNodeIdentifier", message: "Node identifier '" + identifier + "' is invalid"};

        let node = reflectApply(mapGet, this._idToNodeMap, [identifier]);
        if (node)
            return node;

        // A node this frame knew about and then evicted is stale. One it never knew about
        // belongs to a different browsing context, which callers must distinguish.
        if (this._staleIdentifiers.has(identifier) || isKnownReference(currentFrameIdentifier, identifier))
            throw {name: "StaleNode", message: "Node with identifier '" + identifier + "' is stale"};
        throw {name: "NodeNotFound", message: "Node with identifier '" + identifier + "' was not found"};
    }

    _identifierForNode(node)
    {
        let identifier = reflectApply(mapGet, this._nodeToIdMap, [node]);
        if (identifier)
            return identifier;

        identifier = "node-" + createUUID();

        reflectApply(mapSet, this._nodeToIdMap, [node, identifier]);
        reflectApply(mapSet, this._idToNodeMap, [identifier, node]);
        addKnownReference(currentFrameIdentifier, identifier);

        return identifier;
    }

    _validateBidiLocateNodesStartNodeType(identifier)
    {
        let node = reflectApply(mapGet, this._idToNodeMap, [identifier]);
        if (!node)
            return;

        // Read natively, since page script could otherwise receive the node through a nodeType getter.
        let nodeType = bidiNodeProperties(node, false)[0];
        if (nodeType !== elementNodeType && nodeType !== documentNodeType && nodeType !== documentFragmentNodeType)
            throw { name: "InvalidParameter", message: "startNodes must be elements, documents or document fragments." };
    }

    _deserializeBidiSharedReference(identifier)
    {
        // https://w3c.github.io/webdriver-bidi/#deserialize-shared-reference
        if (typeof identifier !== "string")
            throw new InvalidArgumentError("sharedId must be a string.");

        // FIXME: Look up nodes serialized in other same origin-domain frames of the browsing context group too. <https://webkit.org/b/333203>
        try {
            return this._nodeForIdentifier(identifier);
        } catch {
            throw new NoSuchNodeError(`No node with sharedId '${identifier}' was found in this browsing context.`);
        }
    }

    _bidiLocateNodes(locator, contextNodes, maxNodeCount)
    {
        switch (locator.type) {
        case "css":
            return this._bidiLocateNodesUsingCSS(contextNodes, locator.value, maxNodeCount);
        case "xpath":
            return this._bidiLocateNodesUsingXPath(contextNodes, locator.value, maxNodeCount);
        case "innerText": {
            if (!locator.value)
                throw { name: "InvalidSelector", message: "The innerText locator value must not be empty." };
            let ignoreCase = locator.ignoreCase ?? false;
            let searchText = ignoreCase ? locator.value.toUpperCase() : locator.value;
            return this._bidiLocateNodesUsingInnerText(contextNodes, searchText, locator.maxDepth ?? null, locator.matchType ?? "full", ignoreCase, maxNodeCount);
        }
        case "accessibility": {
            let returnedNodes = [];
            let state = { selector: locator.value, maxNodeCount, returnedNodes, needsCacheUpdate: true };
            this._bidiCollectNodesUsingAccessibilityAttributes(contextNodes, state);
            return returnedNodes;
        }
        }

        throw { name: "InvalidParameter", message: `Unknown locator type '${locator.type}'.` };
    }

    _bidiLocateNodesUsingCSS(contextNodes, selector, maxNodeCount)
    {
        // https://w3c.github.io/webdriver-bidi/#locate-nodes-using-css
        let returnedNodes = [];
        for (let contextNode of contextNodes) {
            let elements;
            try {
                elements = contextNode.querySelectorAll(selector);
            } catch (error) {
                throw { name: "InvalidSelector", message: `Invalid CSS selector: ${safelyReadStringProperty(error, "message")}` };
            }

            for (let element of elements) {
                returnedNodes.push(element);
                if (maxNodeCount !== null && returnedNodes.length === maxNodeCount)
                    return returnedNodes;
            }
        }
        return returnedNodes;
    }

    _bidiLocateNodesUsingXPath(contextNodes, selector, maxNodeCount)
    {
        // https://w3c.github.io/webdriver-bidi/#locate-nodes-using-xpath
        let returnedNodes = [];
        for (let contextNode of contextNodes) {
            let evaluateResult;
            try {
                evaluateResult = document.evaluate(selector, contextNode, null, xpathOrderedNodeSnapshotType, null);
            } catch (error) {
                let message = safelyReadStringProperty(error, "message");
                if (safelyReadStringProperty(error, "name") === "SyntaxError")
                    throw { name: "InvalidSelector", message: `Invalid XPath expression: ${message}` };
                throw { name: "InternalError", message: `Evaluating the XPath expression failed: ${message}` };
            }

            let length = evaluateResult.snapshotLength;
            for (let index = 0; index < length; ++index) {
                returnedNodes.push(evaluateResult.snapshotItem(index));
                if (maxNodeCount !== null && returnedNodes.length === maxNodeCount)
                    return returnedNodes;
            }
        }
        return returnedNodes;
    }

    _bidiLocateNodesUsingInnerText(contextNodes, searchText, maxDepth, matchType, ignoreCase, maxNodeCount)
    {
        // https://w3c.github.io/webdriver-bidi/#locate-nodes-using-inner-text
        // "Children" here are element children, as in other implementations and the WPT expectations.
        let returnedNodes = [];
        for (let contextNode of contextNodes) {
            let nodeType = contextNode.nodeType;
            if (nodeType === documentNodeType || nodeType === documentFragmentNodeType) {
                // Max depth isn't decreased, so searching a document matches searching its document element.
                returnedNodes.push(...this._bidiLocateNodesUsingInnerText([...contextNode.children], searchText, maxDepth, matchType, ignoreCase, maxNodeCount));
                continue;
            }

            if (nodeType !== elementNodeType)
                continue;

            // Elements that aren't HTML elements, such as SVG text, have no innerText. Match their text content instead.
            let nodeInnerText = contextNode.namespaceURI === htmlNamespace ? contextNode.innerText : contextNode.textContent;
            let nodeText = ignoreCase ? nodeInnerText.toUpperCase() : nodeInnerText;
            if (!nodeText.includes(searchText))
                continue;

            let childNodes = [...contextNode.children];
            if (!childNodes.length || maxDepth === 0) {
                if (matchType === "partial" || nodeText === searchText)
                    returnedNodes.push(contextNode);
                continue;
            }

            let childMaxDepth = maxDepth === null ? null : maxDepth - 1;
            let childNodeMatches = this._bidiLocateNodesUsingInnerText(childNodes, searchText, childMaxDepth, matchType, ignoreCase, maxNodeCount);
            if (!childNodeMatches.length && matchType === "partial")
                returnedNodes.push(contextNode);
            else
                returnedNodes.push(...childNodeMatches);
        }

        if (maxNodeCount !== null && returnedNodes.length > maxNodeCount)
            returnedNodes.length = maxNodeCount;
        return returnedNodes;
    }

    // Returns true once the maximum returned node count is reached, so the whole walk stops.
    _bidiCollectNodesUsingAccessibilityAttributes(contextNodes, state)
    {
        // https://w3c.github.io/webdriver-bidi/#collect-nodes-using-accessibility-attributes
        let { selector, maxNodeCount, returnedNodes } = state;
        let includeRole = selector.role !== undefined;
        let includeName = selector.name !== undefined;
        for (let contextNode of contextNodes) {
            let match = contextNode.nodeType === elementNodeType;
            if (match) {
                let properties = accessibilityPropertiesForElement(contextNode, includeRole, includeName, state.needsCacheUpdate);
                state.needsCacheUpdate = false;
                if (!properties)
                    match = false;
                else {
                    // Indexing, unlike destructuring, doesn't go through the array iterator, which page script can replace.
                    if (includeRole && properties[0] !== selector.role)
                        match = false;
                    if (includeName && properties[1] !== selector.name)
                        match = false;
                }
            }

            if (match) {
                returnedNodes.push(contextNode);
                if (maxNodeCount !== null && returnedNodes.length === maxNodeCount)
                    return true;
            }

            if (this._bidiCollectNodesUsingAccessibilityAttributes([...contextNode.children], state))
                return true;
        }
        return false;
    }

    _clearStaleNodes()
    {
        reflectApply(mapForEach, this._nodeToIdMap, [(identifier, node) => {
            if (shadowIncludingRoot(node) !== document) {
                reflectApply(mapDelete, this._nodeToIdMap, [node]);
                reflectApply(mapDelete, this._idToNodeMap, [identifier]);
                this._staleIdentifiers.add(identifier);
            }
        }]);
    }

    // BiDi Script utilities for W3C WebDriver BiDi specification.

    // Returns a JSON string { args, text } for the log.entryAdded event of a console method that was called with |args|.
    // https://w3c.github.io/webdriver-bidi/#event-log-entryAdded
    serializeConsoleArgumentsForBidi(args)
    {
        let serializedArgs = [];
        let text = "";
        for (let i = 0; i < args.length; ++i) {
            let value = args[i];
            let serializedValue;
            try {
                // Default serialization options, and a new serialization internal map for each argument.
                serializedValue = this.serializeBidiRemoteValue(value);
            } catch {
                // Page script can make serialization fail, for example with a getter that throws.
                serializedValue = { type: bidiRemoteValueType(value) ?? "object" };
            }
            serializedArgs.push(serializedValue);

            if (i)
                text += " ";
            text += this._consoleTextForBidiRemoteValue(serializedValue, value);
        }
        return jsonStringify({ args: serializedArgs, text });
    }

    // The spec converts primitives with ToString, and leaves the text for objects to the implementation. This is
    // the text that Chromium uses, except that an error gets the text of an uncaught exception, as in Firefox. None of
    // it runs page script. FIXME: <https://webkit.org/b/282976> Apply format specifiers in the first argument.
    _consoleTextForBidiRemoteValue(remoteValue, value)
    {
        switch (remoteValue.type) {
        case "undefined":
        case "null":
        case "string":
        case "number":
        case "boolean":
        case "bigint":
        case "symbol":
            // Unlike ToString, String() converts a symbol to its description.
            return convertToString(value);
        case "array":
            return `Array(${remoteValue.value?.length ?? ""})`;
        case "object":
            return `Object(${remoteValue.value?.length ?? ""})`;
        case "map":
            return `Map(${remoteValue.value?.length ?? ""})`;
        case "set":
            return `Set(${remoteValue.value?.length ?? ""})`;
        case "regexp":
            // Serialization can have failed, leaving only the type.
            return remoteValue.value ? `/${remoteValue.value.pattern}/${remoteValue.value.flags}` : remoteValue.type;
        case "date":
            return remoteValue.value ?? remoteValue.type;
        case "error":
            return textForError(value) ?? remoteValue.type;
        default:
            return remoteValue.type;
        }
    }

    serializeBidiRemoteValue(value, maxObjectDepth = null, maxDomDepth = 0, includeShadowTree = "none", serializationInternalMap = new mapConstructor)
    {
        // Handle primitives, without isNaN(), Object.is() or toString(), which page script can replace.
        if (value === null) return { __proto__: null, type: "null" };
        if (value === undefined) return { __proto__: null, type: "undefined" };
        if (typeof value === "boolean") return { __proto__: null, type: "boolean", value: value };
        if (typeof value === "string") return { __proto__: null, type: "string", value: value };
        if (typeof value === "number") {
            if (value !== value) return { __proto__: null, type: "number", value: "NaN" };
            if (value === Infinity) return { __proto__: null, type: "number", value: "Infinity" };
            if (value === -Infinity) return { __proto__: null, type: "number", value: "-Infinity" };
            if (value === 0 && 1 / value < 0) return { __proto__: null, type: "number", value: "-0" };
            return { __proto__: null, type: "number", value: value };
        }
        if (typeof value === "bigint") return { __proto__: null, type: "bigint", value: `${value}` };
        if (typeof value === "symbol") return { __proto__: null, type: "symbol" };

        // Everything else is an object, including document.all.
        let type = bidiRemoteValueType(value);
        switch (type) {
        case null:
            return this._serializeBidiMapping(value, maxObjectDepth, maxDomDepth, includeShadowTree, serializationInternalMap);
        case "array":
        case "set":
        case "nodelist":
        case "htmlcollection":
            return this._serializeBidiList(value, type, maxObjectDepth, maxDomDepth, includeShadowTree, serializationInternalMap);
        case "map":
            return this._serializeBidiMap(value, maxObjectDepth, maxDomDepth, includeShadowTree, serializationInternalMap);
        case "node":
            return this._serializeBidiNode(value, maxObjectDepth, maxDomDepth, includeShadowTree, serializationInternalMap);
        case "date":
            return { __proto__: null, type, value: reflectApply(dateToISOString, value, []) };
        case "regexp":
            // The spec converts these with ToString, so page script that overrides them can't make the pattern or flags an object.
            return { __proto__: null, type, value: { __proto__: null, pattern: `${value.source}`, flags: `${value.flags}` } };
        case "window": {
            // The UI process replaces the frame identifier with the browsing context id.
            // FIXME: Page script can read the frame identifier on its way out, which reveals a counter shared by
            // all pages, and can replace it with another frame's.
            let frameIdentifier = frameIdentifierForWindowProxy(value);
            if (frameIdentifier === null)
                return { __proto__: null, type };
            return { __proto__: null, type, value: { __proto__: null, context: frameIdentifier } };
        }
        default:
            // Platform objects and the types that are serialized without a value.
            return { __proto__: null, type };
        }
    }

    // Serializes a value that the remote value being built contains, |jsonLevels| levels of JSON further in:
    // 2 for a list item ({value: [item]}) or a shadow root ({value: {shadowRoot}}), and 3 for a mapping
    // entry ({value: [[key, value]]}) or a child node ({value: {children: [node]}}).
    _serializeNestedBidiRemoteValue(jsonLevels, value, maxObjectDepth, maxDomDepth, includeShadowTree, serializationInternalMap)
    {
        if (bidiRemoteValueJSONDepth + jsonLevels > maxBidiRemoteValueJSONDepth)
            throw { message: "Value is nested too deeply to serialize." };

        bidiRemoteValueJSONDepth += jsonLevels;
        try {
            return this.serializeBidiRemoteValue(value, maxObjectDepth, maxDomDepth, includeShadowTree, serializationInternalMap);
        } finally {
            bidiRemoteValueJSONDepth -= jsonLevels;
        }
    }

    _setBidiInternalIdsIfNeeded(serializationInternalMap, remoteValue, value)
    {
        if (!reflectApply(mapHas, serializationInternalMap, [value])) {
            reflectApply(mapSet, serializationInternalMap, [value, remoteValue]);
            return;
        }

        let previouslySerializedRemoteValue = reflectApply(mapGet, serializationInternalMap, [value]);
        if (!previouslySerializedRemoteValue.internalId)
            previouslySerializedRemoteValue.internalId = createUUID();
        remoteValue.internalId = previouslySerializedRemoteValue.internalId;
    }

    _serializeBidiList(value, type, maxObjectDepth, maxDomDepth, includeShadowTree, serializationInternalMap)
    {
        let remoteValue = { __proto__: null, type };
        let knownObject = reflectApply(mapHas, serializationInternalMap, [value]);
        this._setBidiInternalIdsIfNeeded(serializationInternalMap, remoteValue, value);
        if (knownObject || maxObjectDepth === 0)
            return remoteValue;

        let childObjectDepth = maxObjectDepth === null ? null : maxObjectDepth - 1;
        remoteValue.value = createSerializedList();
        if (type === "set") {
            reflectApply(setForEach, value, [childValue => {
                appendToSerializedList(remoteValue.value, this._serializeNestedBidiRemoteValue(2, childValue, childObjectDepth, maxDomDepth, includeShadowTree, serializationInternalMap));
            }]);
            return remoteValue;
        }

        for (let i = 0; i < value.length; ++i)
            appendToSerializedList(remoteValue.value, this._serializeNestedBidiRemoteValue(2, value[i], childObjectDepth, maxDomDepth, includeShadowTree, serializationInternalMap));
        return remoteValue;
    }

    _serializeBidiMap(value, maxObjectDepth, maxDomDepth, includeShadowTree, serializationInternalMap)
    {
        let remoteValue = { __proto__: null, type: "map" };
        let knownObject = reflectApply(mapHas, serializationInternalMap, [value]);
        this._setBidiInternalIdsIfNeeded(serializationInternalMap, remoteValue, value);
        if (knownObject || maxObjectDepth === 0)
            return remoteValue;

        let childObjectDepth = maxObjectDepth === null ? null : maxObjectDepth - 1;
        remoteValue.value = createSerializedList();
        reflectApply(mapForEach, value, [(childValue, key) => {
            let serializedKey = typeof key === "string" ? key : this._serializeNestedBidiRemoteValue(3, key, childObjectDepth, maxDomDepth, includeShadowTree, serializationInternalMap);
            let serializedValue = this._serializeNestedBidiRemoteValue(3, childValue, childObjectDepth, maxDomDepth, includeShadowTree, serializationInternalMap);
            appendToSerializedList(remoteValue.value, createSerializedList(serializedKey, serializedValue));
        }]);
        return remoteValue;
    }

    _serializeBidiMapping(value, maxObjectDepth, maxDomDepth, includeShadowTree, serializationInternalMap)
    {
        let remoteValue = { __proto__: null, type: "object" };
        let knownObject = reflectApply(mapHas, serializationInternalMap, [value]);
        this._setBidiInternalIdsIfNeeded(serializationInternalMap, remoteValue, value);
        if (knownObject || maxObjectDepth === 0)
            return remoteValue;

        let childObjectDepth = maxObjectDepth === null ? null : maxObjectDepth - 1;
        remoteValue.value = createSerializedList();
        let keys = Object.keys(value);
        for (let i = 0; i < keys.length; ++i) {
            let key = keys[i];
            let serializedValue = this._serializeNestedBidiRemoteValue(3, value[key], childObjectDepth, maxDomDepth, includeShadowTree, serializationInternalMap);
            appendToSerializedList(remoteValue.value, createSerializedList(key, serializedValue));
        }
        return remoteValue;
    }

    _serializeBidiNode(value, maxObjectDepth, maxDomDepth, includeShadowTree, serializationInternalMap)
    {
        // The node's properties are read natively, so that the DOM getters, which page script can replace, never receive the node,
        // such as a closed shadow root. The objects built here have no prototype, so that an attribute named __proto__ is kept,
        // and setters on Object.prototype don't run. FIXME: <https://webkit.org/b/336428> Map and Reflect methods
        // are captured when the session first uses this global object, after page script could have replaced them.
        let remoteValue = { __proto__: null, type: "node" };
        let knownObject = reflectApply(mapHas, serializationInternalMap, [value]);

        let mode = shadowRootMode(value);
        let shouldSerializeChildren = !knownObject && maxDomDepth !== 0;
        if (mode) {
            if (includeShadowTree === "none" || (includeShadowTree === "open" && mode === "closed"))
                shouldSerializeChildren = false;
        }

        // Read by index, since destructuring would call Array.prototype[Symbol.iterator], which page script can replace.
        let properties = bidiNodeProperties(value, shouldSerializeChildren);
        let nodeType = properties[0];
        let nodeValue = properties[1];
        let localName = properties[2];
        let namespaceURI = properties[3];
        let isInThisDocument = properties[4];
        let childNodeCount = properties[5];
        let childNodes = properties[6];
        let attributes = properties[7];

        if (isInThisDocument)
            remoteValue.sharedId = this._identifierForNode(value);

        this._setBidiInternalIdsIfNeeded(serializationInternalMap, remoteValue, value);
        if (knownObject)
            return remoteValue;

        let serialized = {
            __proto__: null,
            nodeType,
            childNodeCount
        };

        if (nodeValue !== null)
            serialized.nodeValue = nodeValue;

        if (nodeType === elementNodeType || nodeType === attributeNodeType) {
            serialized.localName = localName;
            serialized.namespaceURI = namespaceURI;
        }

        if (shouldSerializeChildren) {
            let childDomDepth = maxDomDepth === null ? null : maxDomDepth - 1;
            let children = createSerializedList();
            for (let i = 0; i < childNodes.length; ++i)
                appendToSerializedList(children, this._serializeNestedBidiRemoteValue(3, childNodes[i], maxObjectDepth, childDomDepth, includeShadowTree, serializationInternalMap));
            serialized.children = children;
        }

        if (nodeType === elementNodeType) {
            let serializedAttributes = { __proto__: null };
            for (let i = 0; i < attributes.length; i += 2)
                serializedAttributes[attributes[i]] = attributes[i + 1];
            serialized.attributes = serializedAttributes;

            let shadowRoot = shadowRootForElement(value);
            serialized.shadowRoot = shadowRoot ? this._serializeNestedBidiRemoteValue(2, shadowRoot, maxObjectDepth, maxDomDepth, includeShadowTree, serializationInternalMap) : null;
        }

        if (mode)
            serialized.mode = mode;

        remoteValue.value = serialized;
        return remoteValue;
    }
};

return new AutomationSessionProxy;

})
