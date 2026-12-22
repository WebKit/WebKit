// Copyright (c) 2026 Apple Inc. All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions
// are met:
// 1. Redistributions of source code must retain the above copyright
//    notice, this list of conditions and the following disclaimer.
// 2. Redistributions in binary form must reproduce the above copyright
//    notice, this list of conditions and the following disclaimer in the
//    documentation and/or other materials provided with the distribution.
//
// THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
// EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
// IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
// PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
// CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
// EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
// PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
// PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
// OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
// (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
// OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

struct CallGraphResource: Equatable, Hashable, Sendable {
    var group: UInt32
    var binding: UInt32
}

struct CallGraphTextureSamplerPair: Equatable, Hashable, Sendable {
    var texture: CallGraphResource
    var sampler: CallGraphResource
}

final class CallGraphGlobal: Hashable {
    var resource: CallGraphResource?
    var declaration: ASTVariable

    init(resource: CallGraphResource?, declaration: ASTVariable) {
        self.resource = resource
        self.declaration = declaration
    }

    static func == (lhs: CallGraphGlobal, rhs: CallGraphGlobal) -> Bool {
        lhs === rhs
    }

    func hash(into hasher: inout Hasher) {
        hasher.combine(ObjectIdentifier(self))
    }
}

final class CallGraphCallee {
    var target: ASTFunction
    var callSites: [(caller: ASTFunction, call: ASTExpression)]
    var textureSamplerPairs: [CallGraphTextureSamplerPair] = []

    init(target: ASTFunction, callSites: [(caller: ASTFunction, call: ASTExpression)]) {
        self.target = target
        self.callSites = callSites
    }
}

final class CallGraphEntryPoint {
    var function: ASTFunction
    var stage: ShaderStage
    var originalName: String
    var textureSamplerPairs: [CallGraphTextureSamplerPair] = []
    var usesWorkgroupIndex: Bool = false
    var usesGlobalInvocationIndex: Bool = false

    init(function: ASTFunction, stage: ShaderStage, originalName: String) {
        self.function = function
        self.stage = stage
        self.originalName = originalName
    }
}

struct WGSLCallGraph {
    var globals: [CallGraphGlobal] = []
    var entrypoints: [CallGraphEntryPoint] = []
    var calleeMap: [ObjectIdentifier: [CallGraphCallee]] = [:]

    func callees(for function: ASTFunction) -> [CallGraphCallee] {
        calleeMap[ObjectIdentifier(function)] ?? []
    }

    @discardableResult
    mutating func addGlobal(resource: CallGraphResource?, declaration: ASTVariable) -> CallGraphGlobal {
        let g = CallGraphGlobal(resource: resource, declaration: declaration)
        globals.append(g)
        return g
    }

    func clone(_ ctx: ASTCloneContext, reachableFunctions: Set<ObjectIdentifier>? = nil) -> WGSLCallGraph {
        var copy = WGSLCallGraph()
        copy.globals.reserveCapacity(globals.count)
        for g in globals {
            copy.addGlobal(resource: g.resource, declaration: g.declaration.clone(ctx))
        }
        for ep in entrypoints {
            if let reachableFunctions, !reachableFunctions.contains(ObjectIdentifier(ep.function)) { continue }
            let nep = CallGraphEntryPoint(function: ep.function.clone(ctx), stage: ep.stage, originalName: ep.originalName)
            nep.textureSamplerPairs = ep.textureSamplerPairs
            nep.usesWorkgroupIndex = ep.usesWorkgroupIndex
            nep.usesGlobalInvocationIndex = ep.usesGlobalInvocationIndex
            copy.entrypoints.append(nep)
        }
        for (fnId, callees) in calleeMap {
            if let reachableFunctions, !reachableFunctions.contains(fnId) { continue }
            guard let clonedFn = ctx.functions[fnId] else { continue }
            var newCallees: [CallGraphCallee] = []
            newCallees.reserveCapacity(callees.count)
            for c in callees {
                let nc = CallGraphCallee(
                    target: c.target.clone(ctx),
                    callSites: c.callSites.map { ($0.caller.clone(ctx), $0.call.clone(ctx)) }
                )
                nc.textureSamplerPairs = c.textureSamplerPairs
                newCallees.append(nc)
            }
            copy.calleeMap[ObjectIdentifier(clonedFn)] = newCallees
        }
        return copy
    }
}

func buildCallGraph(_ shaderModule: SwiftWGSLShaderModule) {
    let decls = shaderModule.declarations
    var firstFn: ASTFunction? = nil
    var functionCount = 0
    for decl in decls {
        if case .function(let fn) = decl {
            if firstFn == nil { firstFn = fn }
            functionCount &+= 1
        }
    }
    if functionCount == 0 {
        return
    }
    // Single-function fast path: GlobalSorting already proved no self-recursion cycles and
    // Parser already set `fn.containsLoop`, so there are zero user callees to discover.
    if functionCount == 1, let fn = firstFn {
        if let stage = fn.stage {
            var graph = WGSLCallGraph()
            graph.entrypoints.append(CallGraphEntryPoint(function: fn, stage: stage, originalName: fn.name.id))
            shaderModule.callGraph = graph
        }
        return
    }

    var graph = WGSLCallGraph()
    let useSmallFnLookup = functionCount <= 8
    var smallFnHashes = ContiguousArray<UInt64>()
    var smallFnNames = ContiguousArray<ExactString>()
    var smallFns = ContiguousArray<ASTFunction>()
    var functionsByName = ExactStringMap<ASTFunction>()
    if useSmallFnLookup {
        smallFnHashes.reserveCapacity(functionCount)
        smallFnNames.reserveCapacity(functionCount)
        smallFns.reserveCapacity(functionCount)
    } else {
        functionsByName.reserveCapacity(functionCount)
    }
    var queue = ContiguousArray<ASTFunction>()
    var queueHead = 0

    for decl in decls {
        guard case .function(let fn) = decl else { continue }
        let key = fn.name.exact
        if useSmallFnLookup {
            smallFnHashes.append(key.hashAndFlags)
            smallFnNames.append(key)
            smallFns.append(fn)
        } else {
            functionsByName[key] = fn
        }
        if let stage = fn.stage {
            graph.entrypoints.append(CallGraphEntryPoint(function: fn, stage: stage, originalName: fn.name.id))
            queue.append(fn)
        }
    }
    if queue.isEmpty {
        shaderModule.callGraph = graph
        return
    }

    @inline(__always)
    func lookupFunction(_ key: borrowing ExactString) -> ASTFunction? {
        if useSmallFnLookup {
            let h = key.hashAndFlags
            let count = smallFnHashes.count
            var i = 0
            while i < count {
                if smallFnHashes[i] == h && smallFnNames[i] == key {
                    return smallFns[i]
                }
                i &+= 1
            }
            return nil
        }
        return functionsByName[key]
    }

    var visitedFunctions: Set<ObjectIdentifier> = []
    var currentFunction: ASTFunction? = nil
    var currentCallees: [CallGraphCallee] = []
    var calleeIndexByTarget: [ObjectIdentifier: Int] = [:]

    func visitExpr(_ expr: ASTExpression) {
        if expr.isLiteral || expr.isIdentifier || shaderModule.isPureConstant(expr) { return }
        switch expr.kind {
        case .boolLiteral, .abstractIntegerLiteral, .signed32Literal, .unsigned32Literal,
            .abstractFloatLiteral, .float32Literal, .float16Literal, .identifier:
            break
        case .binary(let l, let r, _):
            visitExpr(l)
            visitExpr(r)
        case .unary(let e, _):
            visitExpr(e)
        case .call(let data):
            for arg in data.arguments { visitExpr(arg) }
            if case .identifier(let ident) = data.target.kind, let targetFn = lookupFunction(ident.exact),
                let callerFn = currentFunction
            {
                queue.append(targetFn)
                let targetID = ObjectIdentifier(targetFn)
                if let idx = calleeIndexByTarget[targetID] {
                    currentCallees[idx].callSites.append((caller: callerFn, call: expr))
                } else {
                    calleeIndexByTarget[targetID] = currentCallees.count
                    currentCallees.append(CallGraphCallee(target: targetFn, callSites: [(caller: callerFn, call: expr)]))
                }
            }
        case .fieldAccess(let base, _, _):
            visitExpr(base)
        case .indexAccess(let base, let idx):
            visitExpr(base)
            visitExpr(idx)
        case .pointerDereference(let target):
            visitExpr(target)
        case .identity(let e):
            visitExpr(e)
        case .arrayType(let elem, let cnt):
            if let elem { visitExpr(elem) }
            if let cnt { visitExpr(cnt) }
        case .elaboratedType(_, let args):
            for arg in args { visitExpr(arg) }
        case .referenceType(let e):
            visitExpr(e)
        }
    }

    func visitStmt(_ stmt: ASTStatement) {
        switch stmt.kind {
        case .assignment(let l, let r):
            visitExpr(l)
            visitExpr(r)
        case .break, .continue, .discard:
            break
        case .call(let e):
            visitExpr(e)
        case .compoundAssignment(let l, let r, _):
            visitExpr(l)
            visitExpr(r)
        case .compound(let data):
            for s in data.statements { visitStmt(s) }
        case .constAssert(let ca):
            visitExpr(ca.test)
        case .decrementIncrement(let e, _):
            visitExpr(e)
        case .for(let data):
            currentFunction?.containsLoop = true
            if let i = data.initializer { visitStmt(i) }
            if let t = data.test { visitExpr(t) }
            if let u = data.update { visitStmt(u) }
            for s in data.body.statements { visitStmt(s) }
        case .if(let test, let trueBody, let falseBody, _):
            visitExpr(test)
            for s in trueBody.statements { visitStmt(s) }
            if let falseBody { visitStmt(falseBody) }
        case .loop(let data):
            currentFunction?.containsLoop = true
            for s in data.body { visitStmt(s) }
            if let cont = data.continuing {
                for s in cont.body { visitStmt(s) }
                if let bif = cont.breakIf { visitExpr(bif) }
            }
        case .phonyAssignment(let rhs):
            visitExpr(rhs)
        case .return(let e):
            if let e { visitExpr(e) }
        case .switch(let data):
            visitExpr(data.value)
            for clause in data.clauses {
                for sel in clause.selectors { visitExpr(sel) }
                for s in clause.body.statements { visitStmt(s) }
            }
            for sel in data.defaultClause.selectors { visitExpr(sel) }
            for s in data.defaultClause.body.statements { visitStmt(s) }
        case .variable(let v):
            if let t = v.typeName { visitExpr(t) }
            if let initExpr = v.initializer { visitExpr(initExpr) }
        case .while(_, let test, let body):
            currentFunction?.containsLoop = true
            visitExpr(test)
            for s in body.statements { visitStmt(s) }
        }
    }

    while queueHead < queue.count {
        let fn = queue[queueHead]
        queueHead += 1
        let fnID = ObjectIdentifier(fn)
        if !visitedFunctions.insert(fnID).inserted {
            continue
        }
        currentFunction = fn
        currentCallees = []
        calleeIndexByTarget.removeAll(keepingCapacity: true)
        for s in fn.body.statements {
            visitStmt(s)
        }
        if !currentCallees.isEmpty {
            graph.calleeMap[fnID] = currentCallees
        }
        currentFunction = nil
    }

    shaderModule.callGraph = graph
}
