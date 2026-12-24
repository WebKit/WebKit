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

struct GlobalSortNode {
    var i0: Int32 = -1
    var i1: Int32 = -1
    var i2: Int32 = -1
    var i3: Int32 = -1
    var inCount: Int32 = 0
    var inOverflow: [Int32]? = nil

    var o0: Int32 = -1
    var o1: Int32 = -1
    var o2: Int32 = -1
    var o3: Int32 = -1
    var outCount: Int32 = 0
    var outOverflow: [Int32]? = nil
    var outOverflowSet: Set<Int32>? = nil
    var remainingOutCount: Int32 = 0
    var processed: Bool = false

    @inline(__always)
    mutating func addIncoming(_ srcIdx: Int) {
        let v = Int32(srcIdx)
        switch inCount {
        case 0: i0 = v
        case 1: i1 = v
        case 2: i2 = v
        case 3: i3 = v
        default:
            if inOverflow == nil {
                inOverflow = [v]
            } else {
                inOverflow?.append(v)
            }
        }
        inCount &+= 1
    }

    @inline(__always)
    mutating func addOutgoing(_ targetIdx: Int) -> Bool {
        let v = Int32(targetIdx)
        if outOverflowSet != nil {
            guard outOverflowSet?.insert(v).inserted == true else {
                return false
            }
            outOverflow?.append(v)
            outCount &+= 1
            remainingOutCount &+= 1
            return true
        }
        if outCount > 0 && o0 == v { return false }
        if outCount > 1 && o1 == v { return false }
        if outCount > 2 && o2 == v { return false }
        if outCount > 3 && o3 == v { return false }
        if let ov = outOverflow {
            for existing in ov where existing == v {
                return false
            }
        }
        switch outCount {
        case 0: o0 = v
        case 1: o1 = v
        case 2: o2 = v
        case 3: o3 = v
        default:
            if outOverflow == nil {
                outOverflow = [v]
            } else {
                outOverflow?.append(v)
            }
            if outCount >= 15 {
                var s: Set<Int32> = [o0, o1, o2, o3]
                s.reserveCapacity(Int(outCount) + 4)
                if let ov = outOverflow {
                    for e in ov { s.insert(e) }
                }
                outOverflowSet = s
            }
        }
        outCount &+= 1
        remainingOutCount &+= 1
        return true
    }
}

private struct GlobalSortGraphBuilder {
    private static let maxExpressionDepth = 512

    var nodes: ContiguousArray<GlobalSortNode>
    private let useMap: Bool
    private let smallCount: Int
    var smallHashes: ContiguousArray<UInt64>
    var smallNames: ContiguousArray<ExactString>
    var smallIndices: ContiguousArray<Int>
    var smallShadowDepth: ContiguousArray<Int32>
    var smallShadowUndo: ContiguousArray<UInt8>
    var nodeByName: ExactStringMap<Int>
    var currentIndex: Int = 0
    var shadowedCounts: ExactStringMap<Int>
    var shadowedUndoStack: [ExactString]
    private var expressionDepth: Int = 0
    var error: CompilationMessage? = nil

    init(
        nodes: ContiguousArray<GlobalSortNode>,
        useMap: Bool,
        smallCount: Int,
        smallHashes: ContiguousArray<UInt64>,
        smallNames: ContiguousArray<ExactString>,
        smallIndices: ContiguousArray<Int>,
        smallShadowDepth: ContiguousArray<Int32>,
        smallShadowUndo: ContiguousArray<UInt8>,
        nodeByName: ExactStringMap<Int>,
        shadowedCounts: ExactStringMap<Int>,
        shadowedUndoStack: [ExactString]
    ) {
        self.nodes = nodes
        self.useMap = useMap
        self.smallCount = smallCount
        self.smallHashes = smallHashes
        self.smallNames = smallNames
        self.smallIndices = smallIndices
        self.smallShadowDepth = smallShadowDepth
        self.smallShadowUndo = smallShadowUndo
        self.nodeByName = nodeByName
        self.shadowedCounts = shadowedCounts
        self.shadowedUndoStack = shadowedUndoStack
    }

    @inline(__always)
    private func pushScope() -> Int {
        useMap ? shadowedUndoStack.count : smallShadowUndo.count
    }

    @inline(__always)
    private mutating func popScope(to mark: Int) {
        if !useMap {
            while smallShadowUndo.count > mark {
                let slot = Int(smallShadowUndo.removeLast())
                smallShadowDepth[slot] &-= 1
            }
            return
        }
        while shadowedUndoStack.count > mark {
            let key = shadowedUndoStack.removeLast()
            if let count = shadowedCounts[key] {
                if count <= 1 {
                    shadowedCounts.removeValue(forKey: key)
                } else {
                    shadowedCounts[key] = count &- 1
                }
            }
        }
    }

    @inline(__always)
    private mutating func introduceVariable(_ key: borrowing ExactString) {
        if !useMap {
            if smallCount == 0 { return }
            let h = key.hashAndFlags
            var found = -1
            do {
                let hashes = smallHashes.span
                var i = 0
                while i < smallCount {
                    if hashes[i] == h && smallNames[i] == key {
                        found = i
                        break
                    }
                    i &+= 1
                }
            }
            if found >= 0 {
                smallShadowDepth[found] &+= 1
                smallShadowUndo.append(UInt8(found))
            }
            return
        }
        if nodeByName[key] != nil {
            let owned = copy key
            let prev = shadowedCounts[owned] ?? 0
            shadowedCounts[owned] = prev &+ 1
            shadowedUndoStack.append(owned)
        }
    }

    @inline(__always)
    private mutating func readVariable(_ key: borrowing ExactString) {
        let targetIdx: Int
        if !useMap {
            if smallCount == 0 { return }
            let h = key.hashAndFlags
            let hashes = smallHashes.span
            var found = -1
            var i = 0
            while i < smallCount {
                if hashes[i] == h && smallNames[i] == key {
                    found = i
                    break
                }
                i &+= 1
            }
            if found < 0 || smallShadowDepth[found] != 0 { return }
            targetIdx = smallIndices[found]
        } else {
            guard let idx = nodeByName[key] else { return }
            if !shadowedCounts.isEmpty && shadowedCounts[key] != nil { return }
            targetIdx = idx
        }
        if nodes[currentIndex].addOutgoing(targetIdx) {
            nodes[targetIdx].addIncoming(currentIndex)
        }
    }

    mutating func visitDeclaration(_ decl: ASTDeclaration) {
        switch decl {
        case .function(let fn):
            visitAttributes(fn.attributes)
            for param in fn.parameters {
                visitAttributes(param.attributes)
                visitExpression(param.typeName)
            }
            visitAttributes(fn.returnAttributes)
            if let ret = fn.returnType {
                visitExpression(ret)
            }
            let mark = pushScope()
            for param in fn.parameters {
                introduceVariable(param.name.exact)
            }
            visitCompoundData(fn.body)
            popScope(to: mark)
        case .variable(let v):
            visitVariable(v)
        case .structure(let s):
            for member in s.members {
                visitAttributes(member.attributes)
                visitExpression(member.type)
            }
        case .typeAlias(let ta):
            visitExpression(ta.type)
        case .constAssert(let ca):
            visitExpression(ca.test)
        }
    }

    private mutating func visitVariable(_ v: ASTVariable) {
        visitAttributes(v.attributes)
        if let t = v.typeName { visitExpression(t) }
        if let initExpr = v.initializer { visitExpression(initExpr) }
    }

    private mutating func visitAttributes(_ attrs: [ASTAttribute]) {
        let count = attrs.count
        var i = 0
        while i < count {
            if error != nil { return }
            switch attrs[i].kind {
            case .align(let e), .binding(let e), .blendSrc(let e), .group(let e), .id(let e), .location(let e), .size(let e):
                visitExpression(e)
            case .workgroupSize(let x, let y, let z):
                visitExpression(x)
                if let y { visitExpression(y) }
                if let z { visitExpression(z) }
            case .builtin, .const, .diagnostic, .interpolate, .invariant, .mustUse, .stage:
                break
            }
            i &+= 1
        }
    }

    private mutating func visitCompoundData(_ data: ASTCompoundStatementData) {
        visitAttributes(data.attributes)
        let mark = pushScope()
        for stmt in data.statements {
            if error != nil { break }
            visitStatement(stmt)
        }
        popScope(to: mark)
    }

    private mutating func visitStatement(_ stmt: ASTStatement) {
        if error != nil { return }
        switch stmt.kind {
        case .assignment(let lhs, let rhs):
            visitExpression(lhs)
            visitExpression(rhs)
        case .break, .continue, .discard:
            break
        case .call(let expr):
            visitExpression(expr)
        case .compoundAssignment(let lhs, let rhs, _):
            visitExpression(lhs)
            visitExpression(rhs)
        case .compound(let data):
            visitCompoundData(data)
        case .constAssert(let ca):
            visitExpression(ca.test)
        case .decrementIncrement(let expr, _):
            visitExpression(expr)
        case .for(let data):
            visitAttributes(data.attributes)
            let mark = pushScope()
            if let initStmt = data.initializer { visitStatement(initStmt) }
            if let test = data.test { visitExpression(test) }
            if let update = data.update { visitStatement(update) }
            visitCompoundData(data.body)
            popScope(to: mark)
        case .if(let test, let trueBody, let falseBody, let attrs):
            visitAttributes(attrs)
            visitExpression(test)
            visitCompoundData(trueBody)
            if let falseBody { visitStatement(falseBody) }
        case .loop(let data):
            visitAttributes(data.attributes)
            visitAttributes(data.bodyAttributes)
            let mark = pushScope()
            for s in data.body {
                if error != nil { break }
                visitStatement(s)
            }
            if let cont = data.continuing {
                visitAttributes(cont.attributes)
                for s in cont.body {
                    if error != nil { break }
                    visitStatement(s)
                }
                if let bif = cont.breakIf { visitExpression(bif) }
            }
            popScope(to: mark)
        case .phonyAssignment(let rhs):
            visitExpression(rhs)
        case .return(let expr):
            if let expr { visitExpression(expr) }
        case .switch(let data):
            visitAttributes(data.attributes)
            visitExpression(data.value)
            visitAttributes(data.bodyAttributes)
            for clause in data.clauses {
                for sel in clause.selectors { visitExpression(sel) }
                visitCompoundData(clause.body)
            }
            for sel in data.defaultClause.selectors { visitExpression(sel) }
            visitCompoundData(data.defaultClause.body)
        case .variable(let v):
            visitVariable(v)
            introduceVariable(v.name.exact)
        case .while(let attrs, let test, let body):
            visitAttributes(attrs)
            visitExpression(test)
            visitCompoundData(body)
        }
    }

    private mutating func visitExpression(_ expr: ASTExpression) {
        if expr.isLiteral || error != nil { return }
        expressionDepth += 1
        defer { expressionDepth -= 1 }
        if expressionDepth > Self.maxExpressionDepth {
            error = CompilationMessage("reached maximum expression depth of \(Self.maxExpressionDepth)", expr.span)
            return
        }

        switch expr.kind {
        case .boolLiteral, .abstractIntegerLiteral, .signed32Literal, .unsigned32Literal,
            .abstractFloatLiteral, .float32Literal, .float16Literal:
            break
        case .identifier(let ident):
            readVariable(ident.exact)
        case .binary(let l, let r, _):
            visitExpression(l)
            visitExpression(r)
        case .unary(let e, _):
            visitExpression(e)
        case .call(let data):
            visitExpression(data.target)
            for arg in data.arguments { visitExpression(arg) }
        case .fieldAccess(let base, _, _):
            visitExpression(base)
        case .indexAccess(let base, let idx):
            visitExpression(base)
            visitExpression(idx)
        case .pointerDereference(let target):
            visitExpression(target)
        case .identity(let e):
            visitExpression(e)
        case .arrayType(let elem, let count):
            readVariable(ExactString.array)
            if let elem { visitExpression(elem) }
            if let count { visitExpression(count) }
        case .elaboratedType(let base, let args):
            readVariable(base.exact)
            for arg in args { visitExpression(arg) }
        case .referenceType(let e):
            visitExpression(e)
        }
    }
}

func reorderGlobals(_ shaderModule: SwiftWGSLShaderModule, tables: WGSLThreadTables) -> FailedCheck? {
    let decls = shaderModule.declarations
    if decls.isEmpty {
        return nil
    }
    var nodes = ContiguousArray<GlobalSortNode>()
    swap(&nodes, &tables.scratchGlobalSortNodes)
    nodes.removeAll(keepingCapacity: true)
    if nodes.capacity < decls.count {
        nodes.reserveCapacity(decls.count)
    }

    var smallHashes = ContiguousArray<UInt64>()
    swap(&smallHashes, &tables.scratchGlobalSortSmallHashes)
    smallHashes.removeAll(keepingCapacity: true)
    var smallNames = ContiguousArray<ExactString>()
    swap(&smallNames, &tables.scratchGlobalSortSmallNames)
    smallNames.removeAll(keepingCapacity: true)
    var smallIndices = ContiguousArray<Int>()
    swap(&smallIndices, &tables.scratchGlobalSortSmallIndices)
    smallIndices.removeAll(keepingCapacity: true)
    var smallShadowDepth = ContiguousArray<Int32>()
    swap(&smallShadowDepth, &tables.scratchGlobalSortSmallShadowDepth)
    smallShadowDepth.removeAll(keepingCapacity: true)
    var smallShadowUndo = ContiguousArray<UInt8>()
    swap(&smallShadowUndo, &tables.scratchGlobalSortSmallShadowUndo)
    smallShadowUndo.removeAll(keepingCapacity: true)

    var nodeByName = ExactStringMap<Int>()
    swap(&nodeByName, &tables.scratchGlobalSortNodeByName)
    nodeByName.removeAll(keepingCapacity: true)
    var shadowedCounts = ExactStringMap<Int>()
    swap(&shadowedCounts, &tables.scratchGlobalSortShadowedCounts)
    shadowedCounts.removeAll(keepingCapacity: true)
    var shadowedUndo: [ExactString] = []
    swap(&shadowedUndo, &tables.scratchGlobalSortShadowedUndo)
    shadowedUndo.removeAll(keepingCapacity: true)

    defer {
        if nodes.capacity <= 512 {
            nodes.removeAll(keepingCapacity: true)
            swap(&tables.scratchGlobalSortNodes, &nodes)
        }
        smallHashes.removeAll(keepingCapacity: true)
        swap(&tables.scratchGlobalSortSmallHashes, &smallHashes)
        smallNames.removeAll(keepingCapacity: true)
        swap(&tables.scratchGlobalSortSmallNames, &smallNames)
        smallIndices.removeAll(keepingCapacity: true)
        swap(&tables.scratchGlobalSortSmallIndices, &smallIndices)
        smallShadowDepth.removeAll(keepingCapacity: true)
        swap(&tables.scratchGlobalSortSmallShadowDepth, &smallShadowDepth)
        if smallShadowUndo.capacity <= 512 {
            smallShadowUndo.removeAll(keepingCapacity: true)
            swap(&tables.scratchGlobalSortSmallShadowUndo, &smallShadowUndo)
        }
        if nodeByName.capacity <= 1024 {
            nodeByName.removeAll(keepingCapacity: true)
            swap(&tables.scratchGlobalSortNodeByName, &nodeByName)
        }
        if shadowedCounts.capacity <= 1024 {
            shadowedCounts.removeAll(keepingCapacity: true)
            swap(&tables.scratchGlobalSortShadowedCounts, &shadowedCounts)
        }
        if shadowedUndo.capacity <= 512 {
            shadowedUndo.removeAll(keepingCapacity: true)
            swap(&tables.scratchGlobalSortShadowedUndo, &shadowedUndo)
        }
    }

    let maxSmallNames = 16
    var useMap = false

    for index in 0..<decls.count {
        let decl = decls[index]
        if let name = decl.name {
            let key = name.exact
            if !useMap {
                let h = key.hashAndFlags
                let sc = smallHashes.count
                var j = 0
                while j < sc {
                    if smallHashes[j] == h && smallNames[j] == key {
                        return FailedCheck(error: CompilationMessage("redeclaration of '\(name.id)'", decl.span))
                    }
                    j &+= 1
                }
                if sc < maxSmallNames {
                    smallHashes.append(h)
                    smallNames.append(key)
                    smallIndices.append(index)
                    smallShadowDepth.append(0)
                } else {
                    useMap = true
                    nodeByName.reserveCapacity(decls.count)
                    var k = 0
                    while k < sc {
                        nodeByName[smallNames[k]] = smallIndices[k]
                        k &+= 1
                    }
                    nodeByName[key] = index
                }
            } else {
                if nodeByName.updateValue(index, forKey: key) != nil {
                    return FailedCheck(error: CompilationMessage("redeclaration of '\(name.id)'", decl.span))
                }
            }
        }
        nodes.append(GlobalSortNode())
    }

    var buildError: CompilationMessage? = nil
    do {
        var builder = GlobalSortGraphBuilder(
            nodes: ContiguousArray<GlobalSortNode>(),
            useMap: useMap,
            smallCount: smallHashes.count,
            smallHashes: ContiguousArray<UInt64>(),
            smallNames: ContiguousArray<ExactString>(),
            smallIndices: ContiguousArray<Int>(),
            smallShadowDepth: ContiguousArray<Int32>(),
            smallShadowUndo: ContiguousArray<UInt8>(),
            nodeByName: ExactStringMap<Int>(),
            shadowedCounts: ExactStringMap<Int>(),
            shadowedUndoStack: []
        )
        swap(&builder.nodes, &nodes)
        swap(&builder.smallHashes, &smallHashes)
        swap(&builder.smallNames, &smallNames)
        swap(&builder.smallIndices, &smallIndices)
        swap(&builder.smallShadowDepth, &smallShadowDepth)
        swap(&builder.smallShadowUndo, &smallShadowUndo)
        swap(&builder.nodeByName, &nodeByName)
        swap(&builder.shadowedCounts, &shadowedCounts)
        swap(&builder.shadowedUndoStack, &shadowedUndo)
        for i in 0..<decls.count {
            builder.currentIndex = i
            builder.visitDeclaration(decls[i])
            if let err = builder.error {
                buildError = err
                break
            }
        }
        swap(&builder.nodes, &nodes)
        swap(&builder.smallHashes, &smallHashes)
        swap(&builder.smallNames, &smallNames)
        swap(&builder.smallIndices, &smallIndices)
        swap(&builder.smallShadowDepth, &smallShadowDepth)
        swap(&builder.smallShadowUndo, &smallShadowUndo)
        swap(&builder.nodeByName, &nodeByName)
        swap(&builder.shadowedCounts, &shadowedCounts)
        swap(&builder.shadowedUndoStack, &shadowedUndo)
    }
    if let buildError {
        return FailedCheck(error: buildError)
    }

    var remainingEdges: Int32 = 0
    for i in 0..<nodes.count {
        remainingEdges &+= nodes[i].remainingOutCount
    }

    var ordered: [ASTDeclaration] = []
    var emittedCount = 0
    var isInOrder = true

    var workStack = ContiguousArray<Int>()
    var newlyReady = ContiguousArray<Int>()

    for i in 0..<nodes.count where nodes[i].remainingOutCount == 0 && !nodes[i].processed {
        var current = i
        while true {
            let nodeIndex = current
            nodes[nodeIndex].processed = true
            if isInOrder {
                if nodeIndex == emittedCount {
                    emittedCount &+= 1
                } else {
                    isInOrder = false
                    ordered.reserveCapacity(decls.count)
                    for k in 0..<emittedCount {
                        ordered.append(decls[k])
                    }
                    ordered.append(decls[nodeIndex])
                    emittedCount &+= 1
                }
            } else {
                ordered.append(decls[nodeIndex])
                emittedCount &+= 1
            }

            let inCount = nodes[nodeIndex].inCount
            if inCount > 0 {
                var firstReady = -1

                @inline(__always)
                func visitIncoming(_ src: Int32) {
                    let srcIndex = Int(src)
                    if nodes[srcIndex].remainingOutCount > 0 {
                        nodes[srcIndex].remainingOutCount &-= 1
                        remainingEdges &-= 1
                        if nodes[srcIndex].remainingOutCount == 0 && srcIndex < i {
                            if firstReady < 0 {
                                firstReady = srcIndex
                            } else {
                                newlyReady.append(srcIndex)
                            }
                        }
                    }
                }

                visitIncoming(nodes[nodeIndex].i0)
                if inCount > 1 { visitIncoming(nodes[nodeIndex].i1) }
                if inCount > 2 { visitIncoming(nodes[nodeIndex].i2) }
                if inCount > 3 { visitIncoming(nodes[nodeIndex].i3) }
                if inCount > 4, let ov = nodes[nodeIndex].inOverflow {
                    for src in ov {
                        visitIncoming(src)
                    }
                }

                if firstReady >= 0 {
                    if !newlyReady.isEmpty {
                        var k = newlyReady.count &- 1
                        while k >= 0 {
                            workStack.append(newlyReady[k])
                            k &-= 1
                        }
                        newlyReady.removeAll(keepingCapacity: true)
                    }
                    current = firstReady
                    continue
                }
            }

            guard let next = workStack.popLast() else {
                break
            }
            current = next
        }
    }

    if remainingEdges == 0 {
        if !isInOrder {
            shaderModule.declarations = ordered
        }
        return nil
    }

    // Cycle detection (deterministic, matching GlobalSorting.cpp)
    guard let firstUnresolvedIdx = (0..<nodes.count).first(where: { nodes[$0].remainingOutCount > 0 }) else {
        preconditionFailure("remainingEdges > 0 but no node has outgoing edges")
    }

    func firstRemainingTarget(of idx: Int) -> Int {
        let count = nodes[idx].outCount
        if count > 0 {
            let t0 = Int(nodes[idx].o0)
            if !nodes[t0].processed { return t0 }
        }
        if count > 1 {
            let t1 = Int(nodes[idx].o1)
            if !nodes[t1].processed { return t1 }
        }
        if count > 2 {
            let t2 = Int(nodes[idx].o2)
            if !nodes[t2].processed { return t2 }
        }
        if count > 3 {
            let t3 = Int(nodes[idx].o3)
            if !nodes[t3].processed { return t3 }
        }
        if count > 4, let ov = nodes[idx].outOverflow {
            for t in ov where !nodes[Int(t)].processed {
                return Int(t)
            }
        }
        preconditionFailure("Expected remaining outgoing target")
    }

    var currIdx = firstUnresolvedIdx
    var visited: Set<Int> = []
    while true {
        visited.insert(currIdx)
        currIdx = firstRemainingTarget(of: currIdx)
        if visited.contains(currIdx) {
            break
        }
    }

    let cycleStartIdx = currIdx
    let startDecl = decls[cycleStartIdx]
    var msg = "encountered a dependency cycle: \(startDecl.name?.id ?? "const_assert")"
    var iterIdx = cycleStartIdx
    repeat {
        iterIdx = firstRemainingTarget(of: iterIdx)
        msg += " -> \(decls[iterIdx].name?.id ?? "const_assert")"
    } while iterIdx != cycleStartIdx

    return FailedCheck(error: CompilationMessage(msg, startDecl.span))
}
