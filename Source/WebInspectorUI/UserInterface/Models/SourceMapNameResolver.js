/*
 * Copyright (C) 2026 Devin Rousso <webkit@devinrousso.com>. All rights reserved.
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

WI.SourceMapNameResolver = class SourceMapNameResolver
{
    constructor(sourceMap, scopes)
    {
        console.assert(sourceMap instanceof WI.SourceMap, sourceMap);

        this._sourceMap = sourceMap;
        this._scopes = scopes;
    }

    // Static

    static create(sourceMap, scriptSyntaxTree)
    {
        console.assert(sourceMap instanceof WI.SourceMap, sourceMap);

        if (!scriptSyntaxTree?.parsedSuccessfully)
            return null;

        let scopes = [];
        let scopeStack = [];
        let namesForScope = new Multimap;
        let ambiguousScopes = new Set;
        scriptSyntaxTree.forEachNode((node, state, parent) => {
            if (!node.startPosition)
                return;

            if (node.type === WI.ScriptSyntaxTree.NodeType.Program && node.range[1] > 4 * 1024 * 1024) {
                state.shouldStopEarly = true;
                return;
            }

            while (scopeStack.length && !scopeStack.lastValue.endPosition.isAfter(node.startPosition))
                scopeStack.pop();

            if (WI.SourceMapNameResolver._scopeNodeTypes.has(node.type)) {
                let scope = {
                    index: scopes.length,
                    startPosition: node.startPosition,
                    endPosition: node.endPosition,
                    originalNameForGeneratedName: new Map,
                    generatedNameForOriginalName: new Map,
                };
                scopes.push(scope);
                scopeStack.push(scope);
                return;
            }

            if (node.type === WI.ScriptSyntaxTree.NodeType.WithStatement || (node.type === WI.ScriptSyntaxTree.NodeType.CallExpression && node.callee?.type === WI.ScriptSyntaxTree.NodeType.Identifier && node.callee.name === "eval")) {
                if (scopeStack.length)
                    ambiguousScopes.add(scopeStack.lastValue);
                return;
            }

            if (node.type !== WI.ScriptSyntaxTree.NodeType.Identifier)
                return;

            let role = WI.SourceMapNameResolver._identifierRole(node, parent);
            if (role !== "reference" && role !== "binding")
                return;

            let originalName = sourceMap.findOriginalName(node.startPosition.lineNumber, node.startPosition.columnNumber);
            if (!originalName || originalName === node.name)
                return;

            let scopeIndex = scopeStack.length - 1;
            if (parent?.type === WI.ScriptSyntaxTree.NodeType.FunctionDeclaration && parent.id === node)
                --scopeIndex;

            let scope = scopeStack[scopeIndex];
            if (scope)
                namesForScope.add(scope, {generated: node.name, original: originalName});
        });

        let valid = false;
        for (let scope of scopes) {
            if (ambiguousScopes.has(scope))
                continue;

            let anchors = namesForScope.get(scope);
            if (!anchors)
                continue;

            let originalNamesForGeneratedName = new Multimap;
            let generatedNamesForOriginalName = new Multimap;
            for (let {generated, original} of anchors) {
                originalNamesForGeneratedName.add(generated, original);
                generatedNamesForOriginalName.add(original, generated);
            }
            for (let {generated, original} of anchors) {
                if (originalNamesForGeneratedName.get(generated).size !== 1 || generatedNamesForOriginalName.get(original).size !== 1)
                    continue;
                scope.originalNameForGeneratedName.set(generated, original);
                scope.generatedNameForOriginalName.set(original, generated);

                valid = true;
            }
        }
        if (!valid)
            return null;

        return new WI.SourceMapNameResolver(sourceMap, scopes);
    }

    static _scopeContainsPosition(scope, position)
    {
        return !scope.startPosition.isAfter(position) && scope.endPosition.isAfter(position);
    }

    static _identifierRole(node, parent)
    {
        if (!parent)
            return "reference";

        switch (parent.type) {
        case WI.ScriptSyntaxTree.NodeType.MemberExpression:
            return (parent.property === node && !parent.computed) ? "property" : "reference";
        case WI.ScriptSyntaxTree.NodeType.Property:
            return (parent.key === node && !parent.computed && !parent.shorthand) ? "property" : "reference";
        case WI.ScriptSyntaxTree.NodeType.MethodDefinition:
            return (parent.key === node && !parent.computed) ? "property" : "reference";
        case WI.ScriptSyntaxTree.NodeType.LabeledStatement:
        case WI.ScriptSyntaxTree.NodeType.BreakStatement:
        case WI.ScriptSyntaxTree.NodeType.ContinueStatement:
            return (parent.label === node) ? "property" : "reference";
        case WI.ScriptSyntaxTree.NodeType.ImportSpecifier:
            return (parent.imported === node) ? "property" : "binding";
        case WI.ScriptSyntaxTree.NodeType.ExportSpecifier:
        case WI.ScriptSyntaxTree.NodeType.ArrayPattern:
            return "property";
        case WI.ScriptSyntaxTree.NodeType.ImportDefaultSpecifier:
        case WI.ScriptSyntaxTree.NodeType.ImportNamespaceSpecifier:
            return "binding";
        case WI.ScriptSyntaxTree.NodeType.VariableDeclarator:
        case WI.ScriptSyntaxTree.NodeType.ClassDeclaration:
        case WI.ScriptSyntaxTree.NodeType.ClassExpression:
            return (parent.id === node) ? "binding" : "reference";
        case WI.ScriptSyntaxTree.NodeType.FunctionDeclaration:
        case WI.ScriptSyntaxTree.NodeType.FunctionExpression:
        case WI.ScriptSyntaxTree.NodeType.ArrowFunctionExpression:
            return (parent.id === node || parent.params.includes(node)) ? "binding" : "reference";
        case WI.ScriptSyntaxTree.NodeType.CatchClause:
            return (parent.param === node) ? "binding" : "reference";
        case WI.ScriptSyntaxTree.NodeType.RestElement:
            return (parent.argument === node) ? "binding" : "reference";
        case WI.ScriptSyntaxTree.NodeType.AssignmentPattern:
            return (parent.left === node) ? "binding" : "reference";
        }

        return "reference";
    }

    // Public

    originalNameForGeneratedNameAt(position)
    {
        return this._findDeepestScope(position)?.originalNameForGeneratedName || new Map;
    }

    generatedNameForOriginalNameAt(position)
    {
        let scopes = this._scopes.filter((scope) => WI.SourceMapNameResolver._scopeContainsPosition(scope, position));

        scopes.sort((a, b) => WI.SourceCodePosition.compare(a.startPosition, b.startPosition) || WI.SourceCodePosition.compare(b.endPosition, a.endPosition) || (a.index - b.index));

        let merged = new Map;
        for (let scope of scopes) {
            for (let [original, compiled] of scope.generatedNameForOriginalName)
                merged.set(original, compiled);
        }
        return merged;
    }

    originalNameForGeneratedNameInProgramScope()
    {
        return this._scopes[0]?.originalNameForGeneratedName || new Map;
    }

    rewriteExpression(expression, position)
    {
        let generatedNameForOriginalName = this.generatedNameForOriginalNameAt(position);
        if (!generatedNameForOriginalName.size)
            return expression;

        let syntaxTree = new WI.ScriptSyntaxTree(this._sourceMap.originalSourceCode, expression);
        if (!syntaxTree.parsedSuccessfully)
            return expression;

        let locallyBoundNames = new Set;
        syntaxTree.forEachNode(function(node, state, parent) {
            if (node.type === WI.ScriptSyntaxTree.NodeType.Identifier && WI.SourceMapNameResolver._identifierRole(node, parent) === "binding")
                locallyBoundNames.add(node.name);
        });

        let edits = [];
        let seenOffsets = new Set;
        syntaxTree.forEachNode(function(node, state, parent) {
            if (node.type !== WI.ScriptSyntaxTree.NodeType.Identifier || WI.SourceMapNameResolver._identifierRole(node, parent) !== "reference")
                return;

            if (locallyBoundNames.has(node.name))
                return;

            let generatedName = generatedNameForOriginalName.get(node.name);
            if (!generatedName || generatedName === node.name)
                return;

            if (seenOffsets.has(node.range[0]))
                return;
            seenOffsets.add(node.range[0]);

            insertObjectIntoSortedArray({
                range: node.range,
                text: (parent?.type === WI.ScriptSyntaxTree.NodeType.Property && parent.shorthand) ? `${node.name}: ${generatedName}` : generatedName,
            }, edits, (a, b) => b.range[0] - a.range[0]);
        });

        if (!edits.length)
            return expression;

        let result = expression;
        for (let {range, text} of edits)
            result = result.substring(0, range[0]) + text + result.substring(range[1]);
        return result;
    }

    // Private

    _findDeepestScope(position)
    {
        let best = null;
        for (let scope of this._scopes) {
            if (!WI.SourceMapNameResolver._scopeContainsPosition(scope, position))
                continue;

            if (!best) {
                best = scope;
                continue;
            }

            if (scope.startPosition.isAfter(best.startPosition)) {
                best = scope;
                continue;
            }

            if (!scope.startPosition.equals(best.startPosition))
                continue;

            if (best.endPosition.isAfter(scope.endPosition)) {
                best = scope;
                continue;
            }

            if (scope.endPosition.equals(best.endPosition) && scope.index > best.index)
                best = scope;
        }
        return best;
    }
};

WI.SourceMapNameResolver._scopeNodeTypes = new Set([
    WI.ScriptSyntaxTree.NodeType.Program,
    WI.ScriptSyntaxTree.NodeType.FunctionDeclaration,
    WI.ScriptSyntaxTree.NodeType.FunctionExpression,
    WI.ScriptSyntaxTree.NodeType.ArrowFunctionExpression,
]);
