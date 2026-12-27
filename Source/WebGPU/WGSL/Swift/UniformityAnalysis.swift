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

typealias UNodeID = Int32

struct UniformityNode {
    var e0: UNodeID = -1
    var e1: UNodeID = -1
    var e2: UNodeID = -1
    var e3: UNodeID = -1
    var overflow: [UNodeID]? = nil
    var callExpr: ASTExpression? = nil
    var edgeCount: UInt32 = 0
    var visitStamp: UInt32 = 0
    var affectsControlFlow: Bool = false

    @inline(__always)
    init(callExpr: ASTExpression? = nil) {
        self.callExpr = callExpr
    }

    @inline(__always)
    mutating func addEdge(_ to: UNodeID) {
        switch edgeCount {
        case 0: e0 = to
        case 1: e1 = to
        case 2: e2 = to
        case 3: e3 = to
        default:
            if overflow == nil {
                overflow = [to]
            } else {
                overflow?.append(to)
            }
        }
        edgeCount += 1
    }
}

enum UniformityParameterTag: UInt8 {
    case noRestriction
    case valueRequiredToBeUniform
    case contentsRequiredToBeUniform
}

enum UniformityCallSiteTag: UInt8 {
    case noRestriction
    case requiredToBeUniform
}

enum UniformityFunctionTag: UInt8 {
    case noRestriction
    case returnValueMayBeNonUniform
}

struct UniformityCallSiteReq {
    var tag: UniformityCallSiteTag = .noRestriction
    var severity: SeverityControl = .error
}

struct UniformityParamReq {
    var tag: UniformityParameterTag = .noRestriction
    var severity: SeverityControl = .error
}

struct UniformityParamInfo {
    var name: ExactString
    var index: Int
    var value: UNodeID
    var ptrInputContents: UNodeID = -1
    var ptrOutputContents: UNodeID = -1

    var tagDirect = UniformityParamReq()
    var tagRetval: UniformityParameterTag = .noRestriction

    var pointerMayBecomeNonUniform: Bool = false
    var ptrOutputSourceParamValues: [Int] = []
    var ptrOutputSourceParamContents: [Int] = []

    init(name: ExactString, index: Int, value: UNodeID) {
        self.name = name
        self.index = index
        self.value = value
    }
}

private struct UniformityLoopSwitchInfo {
    var varInNodes: [ExactString: UNodeID] = [:]
    var varExitNodes: [ExactString: UNodeID] = [:]
}

struct UniformityFunctionSummary {
    let originalName: String
    var callSiteTag = UniformityCallSiteReq()
    var functionTag: UniformityFunctionTag = .noRestriction
    var parameters: [UniformityParamInfo] = []
}

private struct UniformityGraphState {
    var nodes: ContiguousArray<UniformityNode>
    var traverseStack: ContiguousArray<UNodeID>
    var currentStamp: UInt32 = 0

    var requiredError: UNodeID = 0
    var requiredWarning: UNodeID = 1
    var requiredInfo: UNodeID = 2
    var mayBeNonUniform: UNodeID = 3
    var cfStart: UNodeID = 4
    var valueReturn: UNodeID = -1

    var parameters: [UniformityParamInfo] = []
    var scopes: [[ExactString: UNodeID]] = []
    var localVarDecls: Set<ExactString>
    var globalIsNonUniform: [ExactString: Bool]

    init(
        nodes: ContiguousArray<UniformityNode>,
        traverseStack: ContiguousArray<UNodeID>,
        localVarDecls: Set<ExactString>,
        globalIsNonUniform: [ExactString: Bool]
    ) {
        self.nodes = nodes
        self.traverseStack = traverseStack
        self.localVarDecls = localVarDecls
        self.globalIsNonUniform = globalIsNonUniform
        scopes.reserveCapacity(8)
    }

    mutating func resetForFunction(hasReturnType: Bool) {
        nodes.removeAll(keepingCapacity: true)
        currentStamp = 0
        parameters.removeAll(keepingCapacity: true)
        scopes.removeAll(keepingCapacity: true)
        localVarDecls.removeAll(keepingCapacity: true)

        requiredError = createNode()
        requiredWarning = createNode()
        requiredInfo = createNode()
        mayBeNonUniform = createNode()
        cfStart = createNode()
        valueReturn = hasReturnType ? createNode() : -1
    }

    @inline(__always)
    func requiredToBeUniform(for severity: SeverityControl) -> UNodeID {
        switch severity {
        case .error: requiredError
        case .warning: requiredWarning
        case .info: requiredInfo
        case .off: -1
        }
    }

    @inline(__always)
    mutating func createNode(callExpr: ASTExpression? = nil) -> UNodeID {
        let id = UNodeID(nodes.count)
        nodes.append(UniformityNode(callExpr: callExpr))
        return id
    }

    @inline(__always)
    mutating func addEdge(_ from: UNodeID, _ to: UNodeID) {
        if from >= 0 {
            nodes[Int(from)].addEdge(to)
        }
    }

    @inline(__always)
    mutating func pushScope() {
        scopes.append([:])
    }

    @inline(__always)
    mutating func popScopeCapture() -> [ExactString: UNodeID] {
        assert(scopes.count > 1)
        return scopes.removeLast()
    }

    @inline(__always)
    func getVariable(_ name: ExactString) -> UNodeID {
        var i = scopes.count &- 1
        while i >= 0 {
            if !scopes[i].isEmpty, let node = scopes[i][name] {
                return node
            }
            i &-= 1
        }
        if !globalIsNonUniform.isEmpty, let isNonUni = globalIsNonUniform[name] {
            return isNonUni ? mayBeNonUniform : cfStart
        }
        return -1
    }

    @inline(__always)
    mutating func setVariable(_ name: ExactString, _ node: UNodeID) {
        scopes[scopes.count &- 1][name] = node
    }

    mutating func traverse(from source: UNodeID) -> UInt32 {
        currentStamp &+= 1
        if currentStamp == 0 {
            for i in 0..<nodes.count {
                nodes[i].visitStamp = 0
            }
            currentStamp = 1
        }
        let stamp = currentStamp
        traverseStack.removeAll(keepingCapacity: true)
        nodes[Int(source)].visitStamp = stamp
        traverseStack.append(source)

        while let nodeID = traverseStack.popLast() {
            let idx = Int(nodeID)
            let count = nodes[idx].edgeCount
            if count == 0 { continue }

            let e0 = nodes[idx].e0
            if nodes[Int(e0)].visitStamp != stamp {
                nodes[Int(e0)].visitStamp = stamp
                traverseStack.append(e0)
            }
            if count == 1 { continue }

            let e1 = nodes[idx].e1
            if nodes[Int(e1)].visitStamp != stamp {
                nodes[Int(e1)].visitStamp = stamp
                traverseStack.append(e1)
            }
            if count == 2 { continue }

            let e2 = nodes[idx].e2
            if nodes[Int(e2)].visitStamp != stamp {
                nodes[Int(e2)].visitStamp = stamp
                traverseStack.append(e2)
            }
            if count == 3 { continue }

            let e3 = nodes[idx].e3
            if nodes[Int(e3)].visitStamp != stamp {
                nodes[Int(e3)].visitStamp = stamp
                traverseStack.append(e3)
            }
            if count > 4, let overflow = nodes[idx].overflow {
                for to in overflow where nodes[Int(to)].visitStamp != stamp {
                    nodes[Int(to)].visitStamp = stamp
                    traverseStack.append(to)
                }
            }
        }
        return stamp
    }

    @inline(__always)
    func isReachable(_ node: UNodeID, stamp: UInt32) -> Bool {
        node >= 0 && nodes[Int(node)].visitStamp == stamp
    }

    @inline(__always)
    func getParamTag(stamp: UInt32, index: Int) -> UniformityParameterTag {
        let p = parameters[index]
        if p.ptrInputContents >= 0 {
            if isReachable(p.ptrInputContents, stamp: stamp) { return .contentsRequiredToBeUniform }
            if isReachable(p.value, stamp: stamp) { return .valueRequiredToBeUniform }
        } else {
            let varNode = getVariable(p.name)
            if varNode >= 0 && isReachable(varNode, stamp: stamp) {
                return .valueRequiredToBeUniform
            }
            if isReachable(p.value, stamp: stamp) {
                return .valueRequiredToBeUniform
            }
        }
        return .noRestriction
    }
}

struct UniformityAnalysis {
    @inline(__always)
    private static func isBarrierFunction(_ name: String) -> Bool {
        guard let first = name.utf8.first else { return false }
        switch first {
        case 0x73: return name == "storageBarrier"
        case 0x74: return name == "textureBarrier"
        case 0x77: return name == "workgroupBarrier"
        default: return false
        }
    }

    @inline(__always)
    private static func isDerivativeFunction(_ name: String) -> Bool {
        guard let first = name.utf8.first else { return false }
        switch first {
        case 0x64:
            switch name {
            case "dpdx", "dpdxCoarse", "dpdxFine", "dpdy", "dpdyCoarse", "dpdyFine": return true
            default: return false
            }
        case 0x66:
            switch name {
            case "fwidth", "fwidthCoarse", "fwidthFine": return true
            default: return false
            }
        case 0x74:
            switch name {
            case "textureSample", "textureSampleBias", "textureSampleCompare": return true
            default: return false
            }
        default:
            return false
        }
    }

    @inline(__always)
    private static func isAtomicFunction(_ name: String) -> Bool {
        guard name.utf8.first == 0x61 else { return false }
        switch name {
        case "atomicAdd", "atomicAnd", "atomicCompareExchangeWeak", "atomicExchange",
            "atomicLoad", "atomicMax", "atomicMin", "atomicOr",
            "atomicStore", "atomicSub", "atomicXor":
            return true
        default:
            return false
        }
    }

    @inline(__always)
    private static func isSubgroupFunction(_ name: String) -> Bool {
        guard let first = name.utf8.first else { return false }
        if first == 0x71 {
            switch name {
            case "quadBroadcast", "quadSwapDiagonal", "quadSwapX", "quadSwapY": return true
            default: return false
            }
        }
        if first == 0x73 {
            switch name {
            case "subgroupAdd", "subgroupAll", "subgroupAnd", "subgroupAny",
                "subgroupBallot", "subgroupBroadcast", "subgroupBroadcastFirst",
                "subgroupElect", "subgroupExclusiveAdd", "subgroupExclusiveMul",
                "subgroupInclusiveAdd", "subgroupInclusiveMul", "subgroupMax",
                "subgroupMin", "subgroupMul", "subgroupOr", "subgroupShuffle",
                "subgroupShuffleDown", "subgroupShuffleUp", "subgroupShuffleXor",
                "subgroupXor":
                return true
            default:
                return false
            }
        }
        return false
    }

    @inline(__always)
    private static func isSubgroupUniformResultFunction(_ name: String) -> Bool {
        switch name {
        case "subgroupAdd", "subgroupAll", "subgroupAnd", "subgroupAny",
            "subgroupBallot", "subgroupBroadcast", "subgroupBroadcastFirst",
            "subgroupMax", "subgroupMin", "subgroupMul", "subgroupOr",
            "subgroupXor":
            return true
        default:
            return false
        }
    }

    private let shaderModule: SwiftWGSLShaderModule
    private var functions: [ExactString: UniformityFunctionSummary]
    private var graph: UniformityGraphState
    private var severityStack: [SeverityControl] = []
    private var subgroupSeverityStack: [SeverityControl] = []
    private var warnings: [CompilationMessage] = []
    private var loopSwitchStack: [UniformityLoopSwitchInfo] = []
    private var analyzingSubgroupScope: Bool = false
    private let supportsSubgroupUniformity: Bool

    init(
        shaderModule: SwiftWGSLShaderModule,
        nodes: ContiguousArray<UniformityNode>,
        traverseStack: ContiguousArray<UNodeID>,
        localVarDecls: Set<ExactString>,
        globalIsNonUniform: [ExactString: Bool],
        functions: [ExactString: UniformityFunctionSummary]
    ) {
        self.shaderModule = shaderModule
        self.supportsSubgroupUniformity = shaderModule.enabledExtensions.contains(.subgroups)
        self.functions = functions
        self.graph = UniformityGraphState(
            nodes: nodes,
            traverseStack: traverseStack,
            localVarDecls: localVarDecls,
            globalIsNonUniform: globalIsNonUniform
        )
        for decl in shaderModule.declarations {
            if case .variable(let globalVar) = decl {
                self.graph.globalIsNonUniform[globalVar.name.exact] = Self.isGlobalNonUniform(globalVar)
            }
        }
    }

    @inline(__always)
    static func classifyUniformityBuiltin(_ name: String) -> (isUniformitySensitive: Bool, isSubgroup: Bool) {
        guard let first = name.utf8.first else { return (false, false) }
        switch first {
        case 0x64, 0x66, 0x74: // 'd', 'f', 't'
            if isDerivativeFunction(name) || name == "textureBarrier" {
                return (true, false)
            }
            return (false, false)
        case 0x73: // 's'
            if name == "storageBarrier" { return (true, false) }
            if isSubgroupFunction(name) { return (false, true) }
            return (false, false)
        case 0x71: // 'q'
            if isSubgroupFunction(name) { return (false, true) }
            return (false, false)
        case 0x77: // 'w'
            if name == "workgroupBarrier" || name == "workgroupUniformLoad" {
                return (true, false)
            }
            return (false, false)
        default:
            return (false, false)
        }
    }

    static func analyze(_ shaderModule: SwiftWGSLShaderModule, tables: WGSLThreadTables) -> FailedCheck? {
        let supportsSubgroupUniformity = shaderModule.enabledExtensions.contains(.subgroups)
        let needsStandardPass =
            shaderModule.usesUniformitySensitiveBuiltins || (!supportsSubgroupUniformity && shaderModule.usesSubgroupBuiltins)
        let needsSubgroupPass = supportsSubgroupUniformity && shaderModule.usesSubgroupBuiltins
        if !needsStandardPass && !needsSubgroupPass {
            return nil
        }
        var nodes = ContiguousArray<UniformityNode>()
        swap(&nodes, &tables.scratchUniformityNodes)
        nodes.removeAll(keepingCapacity: true)
        var stack = ContiguousArray<UNodeID>()
        swap(&stack, &tables.scratchUniformityStack)
        stack.removeAll(keepingCapacity: true)
        var localVarDecls: Set<ExactString> = []
        swap(&localVarDecls, &tables.scratchUniformityLocalVarDecls)
        localVarDecls.removeAll(keepingCapacity: true)
        var globalIsNonUniform: [ExactString: Bool] = [:]
        swap(&globalIsNonUniform, &tables.scratchUniformityGlobalIsNonUniform)
        globalIsNonUniform.removeAll(keepingCapacity: true)
        var functions: [ExactString: UniformityFunctionSummary] = [:]
        swap(&functions, &tables.scratchUniformityFunctions)
        functions.removeAll(keepingCapacity: true)

        var analysis = UniformityAnalysis(
            shaderModule: shaderModule,
            nodes: nodes,
            traverseStack: stack,
            localVarDecls: localVarDecls,
            globalIsNonUniform: globalIsNonUniform,
            functions: functions
        )
        nodes = ContiguousArray<UniformityNode>()
        stack = ContiguousArray<UNodeID>()
        localVarDecls = []
        globalIsNonUniform = [:]
        functions = [:]
        let result = analysis.run(needsStandardPass: needsStandardPass, needsSubgroupPass: needsSubgroupPass)
        if analysis.graph.nodes.capacity <= 2048 {
            analysis.graph.nodes.removeAll(keepingCapacity: true)
            tables.scratchUniformityNodes = analysis.graph.nodes
        }
        if analysis.graph.traverseStack.capacity <= 1024 {
            analysis.graph.traverseStack.removeAll(keepingCapacity: true)
            tables.scratchUniformityStack = analysis.graph.traverseStack
        }
        if analysis.graph.localVarDecls.capacity <= 512 {
            analysis.graph.localVarDecls.removeAll(keepingCapacity: true)
            tables.scratchUniformityLocalVarDecls = analysis.graph.localVarDecls
        }
        if analysis.graph.globalIsNonUniform.capacity <= 512 {
            analysis.graph.globalIsNonUniform.removeAll(keepingCapacity: true)
            tables.scratchUniformityGlobalIsNonUniform = analysis.graph.globalIsNonUniform
        }
        if analysis.functions.capacity <= 256 {
            analysis.functions.removeAll(keepingCapacity: true)
            tables.scratchUniformityFunctions = analysis.functions
        }
        return result
    }

    private mutating func analyzeScope(subgroupScope: Bool) -> CompilationMessage? {
        analyzingSubgroupScope = subgroupScope
        functions.removeAll(keepingCapacity: true)
        loopSwitchStack.removeAll(keepingCapacity: true)
        severityStack = [shaderModule.diagnostics.severity(for: .derivativeUniformity) ?? .error]
        subgroupSeverityStack = [shaderModule.diagnostics.severity(for: .subgroupUniformity) ?? .error]

        for decl in shaderModule.declarations {
            if case .function(let fn) = decl {
                if let err = processFunction(fn) {
                    return err
                }
            }
        }
        return nil
    }

    private mutating func run(needsStandardPass: Bool, needsSubgroupPass: Bool) -> FailedCheck? {
        if needsStandardPass {
            if let err = analyzeScope(subgroupScope: false) {
                return FailedCheck(error: err, warnings: warnings)
            }
        }
        if needsSubgroupPass {
            if let err = analyzeScope(subgroupScope: true) {
                return FailedCheck(error: err, warnings: warnings)
            }
        }
        if !warnings.isEmpty {
            return FailedCheck(errors: [], warnings: warnings)
        }
        return nil
    }

    @inline(__always)
    private mutating func pushDiagnostics(_ container: DiagnosticContainer) -> (Bool, Bool) {
        var pushedDeriv = false
        if let sev = container.severity(for: .derivativeUniformity) {
            severityStack.append(sev)
            pushedDeriv = true
        }
        var pushedSub = false
        if let sev = container.severity(for: .subgroupUniformity) {
            subgroupSeverityStack.append(sev)
            pushedSub = true
        }
        return (pushedDeriv, pushedSub)
    }

    @inline(__always)
    private mutating func popDiagnostics(_ pushed: (Bool, Bool)) {
        if pushed.0 { severityStack.removeLast() }
        if pushed.1 { subgroupSeverityStack.removeLast() }
    }

    private static func rootIdentifier(_ initialExpr: ASTExpression) -> ASTIdentifier? {
        var current = initialExpr
        while true {
            switch current.kind {
            case .identifier(let ident): return ident
            case .fieldAccess(let base, _, _): current = base
            case .indexAccess(let base, _): current = base
            case .identity(let e): current = e
            case .unary(let e, _): current = e
            case .pointerDereference(let t): current = t
            case .call(let data) where data.isBufferViewCall && !data.arguments.isEmpty:
                current = data.arguments[0]
            default:
                return nil
            }
        }
    }

    private static func isGlobalNonUniform(_ globalVar: ASTVariable) -> Bool {
        guard let space = globalVar.addressSpace else { return false }
        switch space {
        case .private, .workgroup:
            return true
        case .storage:
            return globalVar.accessMode != nil && globalVar.accessMode != .read
        case .handle, .function, .immediate, .uniform:
            return false
        }
    }

    private mutating func processFunction(_ fn: ASTFunction) -> CompilationMessage? {
        let isEntryPoint = fn.stage != nil
        graph.resetForFunction(hasReturnType: fn.returnType != nil)
        graph.pushScope()

        for (i, param) in fn.parameters.enumerated() {
            let valNode = graph.createNode()
            let paramKey = param.name.exact
            var paramInfo = UniformityParamInfo(name: paramKey, index: i, value: valNode)
            if isEntryPoint {
                var isNonUniform = true
                if let builtin = param.builtin {
                    switch builtin {
                    case .numWorkgroups, .workgroupId, .workgroupIndex, .numSubgroups:
                        isNonUniform = false
                    case .subgroupSize:
                        if fn.stage == .compute || analyzingSubgroupScope {
                            isNonUniform = false
                        }
                    case .subgroupId:
                        if analyzingSubgroupScope {
                            isNonUniform = false
                        }
                    default:
                        break
                    }
                }
                graph.addEdge(valNode, isNonUniform ? graph.mayBeNonUniform : graph.cfStart)
            } else {
                graph.addEdge(valNode, graph.cfStart)
            }

            let isPointerParam: Bool = if let t = param.typeName.inferredType, case .pointer = t.kind { true } else { false }
            if isPointerParam {
                let inNode = graph.createNode()
                graph.addEdge(inNode, graph.cfStart)
                paramInfo.ptrInputContents = inNode
                paramInfo.ptrOutputContents = graph.createNode()
                graph.setVariable(paramKey, inNode)
                graph.localVarDecls.insert(paramKey)
            } else {
                graph.setVariable(paramKey, valNode)
            }
            graph.parameters.append(paramInfo)
        }

        let fnDiag = pushDiagnostics(fn.diagnostics)
        _ = processCompound(graph.cfStart, fn.body)
        popDiagnostics(fnDiag)

        for paramInfo in graph.parameters where paramInfo.ptrOutputContents >= 0 {
            let curVal = graph.getVariable(paramInfo.name)
            if curVal >= 0 {
                graph.addEdge(paramInfo.ptrOutputContents, curVal)
            }
        }

        var summary = UniformityFunctionSummary(originalName: fn.originalName)

        let severities: (SeverityControl, SeverityControl, SeverityControl) = (.error, .warning, .info)
        for sIdx in 0..<3 {
            let severity: SeverityControl =
                switch sIdx {
                case 0: severities.0
                case 1: severities.1
                default: severities.2
                }
            let sentinel = graph.requiredToBeUniform(for: severity)
            if sentinel < 0 { continue }
            if graph.nodes[Int(sentinel)].edgeCount == 0 { continue }

            let stamp = graph.traverse(from: sentinel)

            if graph.isReachable(graph.mayBeNonUniform, stamp: stamp) {
                var callName = ""
                var callSpan = SourceSpan.empty
                let sNode = graph.nodes[Int(sentinel)]
                let edgeCount = Int(sNode.edgeCount)
                for eIdx in 0..<edgeCount {
                    let targetID: UNodeID =
                        switch eIdx {
                        case 0: sNode.e0
                        case 1: sNode.e1
                        case 2: sNode.e2
                        case 3: sNode.e3
                        default: sNode.overflow?[eIdx - 4] ?? 0
                        }
                    if let callExpr = graph.nodes[Int(targetID)].callExpr, case .call(let callData) = callExpr.kind {
                        callSpan = callExpr.span
                        if case .identifier(let ident) = callData.target.kind {
                            callName = ident.id
                        } else if !callData.resolvedTarget.isEmpty {
                            callName = callData.resolvedTarget
                        }
                        break
                    }
                }
                if let targetFnSummary = functions[ExactString(callName)] {
                    callName = targetFnSummary.originalName
                }
                let msg = CompilationMessage("call to '\(callName)' requires uniform control flow", callSpan)
                if severity == .error {
                    return msg
                }
                warnings.append(msg)
            }

            if graph.isReachable(graph.cfStart, stamp: stamp) && summary.callSiteTag.tag == .noRestriction {
                summary.callSiteTag = UniformityCallSiteReq(tag: .requiredToBeUniform, severity: severity)
            }

            for i in 0..<graph.parameters.count where graph.parameters[i].tagDirect.tag == .noRestriction {
                let tag = graph.getParamTag(stamp: stamp, index: i)
                if tag != .noRestriction {
                    graph.parameters[i].tagDirect = UniformityParamReq(tag: tag, severity: severity)
                }
            }
        }

        if graph.valueReturn >= 0 {
            let stamp = graph.traverse(from: graph.valueReturn)
            if graph.isReachable(graph.mayBeNonUniform, stamp: stamp) {
                summary.functionTag = .returnValueMayBeNonUniform
            }
            for i in 0..<graph.parameters.count {
                graph.parameters[i].tagRetval = graph.getParamTag(stamp: stamp, index: i)
            }
        }

        for i in 0..<graph.parameters.count {
            let outNode = graph.parameters[i].ptrOutputContents
            if outNode < 0 { continue }
            let stamp = graph.traverse(from: outNode)
            if graph.isReachable(graph.mayBeNonUniform, stamp: stamp) {
                graph.parameters[i].pointerMayBecomeNonUniform = true
            }
            for j in 0..<graph.parameters.count {
                let tag = graph.getParamTag(stamp: stamp, index: j)
                if tag == .contentsRequiredToBeUniform {
                    graph.parameters[i].ptrOutputSourceParamContents.append(j)
                } else if tag == .valueRequiredToBeUniform {
                    graph.parameters[i].ptrOutputSourceParamValues.append(j)
                }
            }
        }

        summary.parameters = graph.parameters
        functions[fn.name.exact] = summary
        return nil
    }

    private mutating func processCompound(_ cf: UNodeID, _ data: ASTCompoundStatementData) -> UNodeID {
        let diag = pushDiagnostics(data.diagnostics)
        let res = processStatements(cf, data.statements)
        popDiagnostics(diag)
        return res
    }

    private mutating func processStatements(_ initialCF: UNodeID, _ statements: [ASTStatement]) -> UNodeID {
        var cf = initialCF
        for stmt in statements {
            cf = processStatement(cf, stmt)
            if !stmt.behaviors.contains(.next) {
                break
            }
        }
        return cf
    }

    private mutating func recordExitValues(at lsIndex: Int) {
        for varName in graph.localVarDecls {
            let exitNode: UNodeID
            if let existing = loopSwitchStack[lsIndex].varExitNodes[varName] {
                exitNode = existing
            } else {
                exitNode = graph.createNode()
                loopSwitchStack[lsIndex].varExitNodes[varName] = exitNode
            }
            let cur = graph.getVariable(varName)
            if cur >= 0 {
                graph.addEdge(exitNode, cur)
            }
        }
    }

    private mutating func processSwitchCase(_ condNode: UNodeID, _ cfEnd: UNodeID, _ lsIndex: Int, _ body: ASTCompoundStatementData) {
        graph.pushScope()
        let cfCase = processCompound(condNode, body)
        if cfEnd >= 0 {
            graph.addEdge(cfEnd, cfCase)
        }
        let caseVars = graph.popScopeCapture()
        if body.behaviors.contains(.next) {
            for varName in graph.localVarDecls {
                let exitNode: UNodeID
                if let existing = loopSwitchStack[lsIndex].varExitNodes[varName] {
                    exitNode = existing
                } else {
                    exitNode = graph.createNode()
                    loopSwitchStack[lsIndex].varExitNodes[varName] = exitNode
                }
                if let cv = caseVars[varName] {
                    graph.addEdge(exitNode, cv)
                } else {
                    let pre = graph.getVariable(varName)
                    if pre >= 0 {
                        graph.addEdge(exitNode, pre)
                    }
                }
            }
        }
    }

    private mutating func processStatement(_ cf: UNodeID, _ statement: ASTStatement) -> UNodeID {
        let stmtDiag = pushDiagnostics(statement.diagnostics)
        defer { popDiagnostics(stmtDiag) }

        switch statement.kind {
        case .compound(let data):
            let dataDiag = pushDiagnostics(data.diagnostics)
            graph.pushScope()
            let cfOut = processStatements(cf, data.statements)
            let scopeAssignments = graph.popScopeCapture()
            if statement.behaviors.contains(.next) {
                for (k, v) in scopeAssignments {
                    if graph.getVariable(k) >= 0 {
                        graph.setVariable(k, v)
                    } else {
                        graph.localVarDecls.remove(k)
                    }
                }
            }
            popDiagnostics(dataDiag)
            return cfOut

        case .assignment(let lhs, let rhs):
            let (cfL, vL, rootIdent) = processLValue(cf, lhs)
            let (cfR, vR) = processExpression(cfL, rhs)
            graph.addEdge(vL, vR)
            if !rootIdent.raw.isEmpty {
                graph.setVariable(rootIdent, vL)
            }
            return cfR

        case .phonyAssignment(let rhs):
            let (cfR, _) = processExpression(cf, rhs)
            return cfR

        case .compoundAssignment(let lhs, let rhs, _):
            let (cfL, lhsVal, rootIdent) = processLValue(cf, lhs)
            let lhsLoad = rootIdent.raw.isEmpty ? -1 : graph.getVariable(rootIdent)
            let (cfR, vR) = processExpression(cfL, rhs)
            let res = graph.createNode()
            graph.addEdge(res, vR)
            if lhsLoad >= 0 { graph.addEdge(res, lhsLoad) }
            graph.addEdge(lhsVal, res)
            if !rootIdent.raw.isEmpty { graph.setVariable(rootIdent, lhsVal) }
            return cfR

        case .decrementIncrement(let expr, _):
            let (cfL, lhsVal, rootIdent) = processLValue(cf, expr)
            let lhsLoad = rootIdent.raw.isEmpty ? -1 : graph.getVariable(rootIdent)
            let res = graph.createNode()
            graph.addEdge(res, cfL)
            if lhsLoad >= 0 { graph.addEdge(res, lhsLoad) }
            graph.addEdge(lhsVal, res)
            if !rootIdent.raw.isEmpty { graph.setVariable(rootIdent, lhsVal) }
            return cfL

        case .variable(let v):
            var curCF = cf
            let node: UNodeID
            if let initExpr = v.initializer {
                let (cfInit, val) = processExpression(cf, initExpr)
                curCF = cfInit
                node = val
            } else {
                node = cf
            }
            let key = v.name.exact
            graph.setVariable(key, node)
            if v.flavor == .var {
                graph.localVarDecls.insert(key)
            }
            return curCF

        case .if(let test, let trueBody, let falseBody, _):
            let (cfCond, vCond) = processExpression(cf, test)
            let condNode = graph.createNode()
            graph.nodes[Int(condNode)].affectsControlFlow = true
            graph.addEdge(condNode, vCond)
            graph.addEdge(condNode, cfCond)

            graph.pushScope()
            let cfTrue = processCompound(condNode, trueBody)
            var trueVars = graph.popScopeCapture()
            if !trueVars.isEmpty {
                var toRemove: [ExactString] = []
                for (key, _) in trueVars where graph.getVariable(key) < 0 {
                    graph.localVarDecls.remove(key)
                    toRemove.append(key)
                }
                for key in toRemove {
                    trueVars.removeValue(forKey: key)
                }
            }
            let trueHasNext = trueBody.behaviors.contains(.next)

            var falseVars: [ExactString: UNodeID] = [:]
            var cfFalse: UNodeID = -1
            var falseHasNext = true
            if let falseBody {
                graph.pushScope()
                cfFalse = processStatement(condNode, falseBody)
                falseVars = graph.popScopeCapture()
                if !falseVars.isEmpty {
                    var toRemove: [ExactString] = []
                    for (key, _) in falseVars where graph.getVariable(key) < 0 {
                        graph.localVarDecls.remove(key)
                        toRemove.append(key)
                    }
                    for key in toRemove {
                        falseVars.removeValue(forKey: key)
                    }
                }
                falseHasNext = falseBody.behaviors.contains(.next)
            }

            if !trueVars.isEmpty || !falseVars.isEmpty {
                for varName in graph.localVarDecls {
                    let tv = trueVars[varName]
                    let fv = falseVars[varName]
                    if tv == nil && fv == nil { continue }
                    let mergeNode = graph.createNode()
                    if trueHasNext {
                        let n = tv ?? graph.getVariable(varName)
                        if n >= 0 { graph.addEdge(mergeNode, n) }
                    }
                    if falseHasNext {
                        let n = fv ?? graph.getVariable(varName)
                        if n >= 0 { graph.addEdge(mergeNode, n) }
                    }
                    graph.setVariable(varName, mergeNode)
                }
            }

            if statement.behaviors != [.next] {
                let cfEnd = graph.createNode()
                graph.addEdge(cfEnd, cfTrue)
                if cfFalse >= 0 { graph.addEdge(cfEnd, cfFalse) }
                return cfEnd
            }
            return cf

        case .switch(let data):
            let (_, vCond) = processExpression(cf, data.value)
            let condNode = graph.createNode()
            graph.nodes[Int(condNode)].affectsControlFlow = true
            graph.addEdge(condNode, vCond)

            let cfEnd: UNodeID = statement.behaviors != [.next] ? graph.createNode() : -1
            let lsIndex = loopSwitchStack.count
            loopSwitchStack.append(UniformityLoopSwitchInfo())

            let bodyDiag = pushDiagnostics(data.bodyDiagnostics)
            for clause in data.clauses {
                processSwitchCase(condNode, cfEnd, lsIndex, clause.body)
            }
            processSwitchCase(condNode, cfEnd, lsIndex, data.defaultClause.body)
            popDiagnostics(bodyDiag)

            let lsInfo = loopSwitchStack.removeLast()
            for (k, v) in lsInfo.varExitNodes {
                graph.setVariable(k, v)
            }
            return cfEnd >= 0 ? cfEnd : cf

        case .for(let data):
            var cfInit = cf
            if let initStmt = data.initializer {
                cfInit = processStatement(cf, initStmt)
            }

            let cfx = graph.createNode()
            let lsIndex = loopSwitchStack.count
            loopSwitchStack.append(UniformityLoopSwitchInfo())

            for varName in graph.localVarDecls {
                let inNode = graph.createNode()
                let cur = graph.getVariable(varName)
                if cur >= 0 { graph.addEdge(inNode, cur) }
                loopSwitchStack[lsIndex].varInNodes[varName] = inNode
                graph.setVariable(varName, inNode)
            }

            var cfStart = cfx
            if let test = data.test {
                let (_, vCond) = processExpression(cfx, test)
                let condEnd = graph.createNode()
                graph.nodes[Int(condEnd)].affectsControlFlow = true
                graph.addEdge(condEnd, vCond)
                cfStart = condEnd
                recordExitValues(at: lsIndex)
            }

            var cf1 = processCompound(cfStart, data.body)
            if let update = data.update {
                cf1 = processStatement(cf1, update)
            }

            graph.addEdge(cfx, cf1)
            graph.addEdge(cfx, cfInit)

            let lsInfo = loopSwitchStack.removeLast()
            for (k, inNode) in lsInfo.varInNodes {
                let outNode = graph.getVariable(k)
                if outNode >= 0 && outNode != inNode {
                    graph.addEdge(inNode, outNode)
                }
            }
            for (k, v) in lsInfo.varExitNodes {
                graph.setVariable(k, v)
            }

            if let initStmt = data.initializer, case .variable(let v) = initStmt.kind {
                graph.localVarDecls.remove(v.name.exact)
            }

            return statement.behaviors == [.next] ? cf : cfx

        case .while(_, let test, let body):
            let cfx = graph.createNode()
            let lsIndex = loopSwitchStack.count
            loopSwitchStack.append(UniformityLoopSwitchInfo())

            for varName in graph.localVarDecls {
                let inNode = graph.createNode()
                let cur = graph.getVariable(varName)
                if cur >= 0 { graph.addEdge(inNode, cur) }
                loopSwitchStack[lsIndex].varInNodes[varName] = inNode
                graph.setVariable(varName, inNode)
            }

            let (_, vCond) = processExpression(cfx, test)
            let condEnd = graph.createNode()
            graph.nodes[Int(condEnd)].affectsControlFlow = true
            graph.addEdge(condEnd, vCond)
            recordExitValues(at: lsIndex)

            let cf1 = processCompound(condEnd, body)
            graph.addEdge(cfx, cf1)
            graph.addEdge(cfx, cf)

            let lsInfo = loopSwitchStack.removeLast()
            for (k, inNode) in lsInfo.varInNodes {
                let outNode = graph.getVariable(k)
                if outNode >= 0 && outNode != inNode {
                    graph.addEdge(inNode, outNode)
                }
            }
            for (k, v) in lsInfo.varExitNodes {
                graph.setVariable(k, v)
            }

            return statement.behaviors == [.next] ? cf : cfx

        case .loop(let data):
            let cfx = graph.createNode()
            let lsIndex = loopSwitchStack.count
            loopSwitchStack.append(UniformityLoopSwitchInfo())

            for varName in graph.localVarDecls {
                let inNode = graph.createNode()
                let cur = graph.getVariable(varName)
                if cur >= 0 { graph.addEdge(inNode, cur) }
                loopSwitchStack[lsIndex].varInNodes[varName] = inNode
                graph.setVariable(varName, inNode)
            }

            graph.pushScope()
            let bodyDiag = pushDiagnostics(data.bodyDiagnostics)
            var cf1 = processStatements(cfx, data.body)
            popDiagnostics(bodyDiag)

            if let cont = data.continuing, data.bodyBehaviors.contains(.next) || data.bodyBehaviors.contains(.continue) {
                let contDiag = pushDiagnostics(cont.diagnostics)
                cf1 = processStatements(cf1, cont.body)
                if let breakIf = cont.breakIf {
                    let (_, vBr) = processExpression(cf1, breakIf)
                    let breakIfNode = graph.createNode()
                    graph.nodes[Int(breakIfNode)].affectsControlFlow = true
                    graph.addEdge(breakIfNode, vBr)
                    recordExitValues(at: lsIndex)
                    let cfBreakEnd = graph.createNode()
                    graph.addEdge(cfBreakEnd, breakIfNode)
                    cf1 = cfBreakEnd
                }
                popDiagnostics(contDiag)
            }

            let bodyTopVars = graph.popScopeCapture()
            for (k, v) in bodyTopVars {
                if graph.getVariable(k) >= 0 {
                    graph.setVariable(k, v)
                } else {
                    graph.localVarDecls.remove(k)
                }
            }

            graph.addEdge(cfx, cf1)
            graph.addEdge(cfx, cf)

            let lsInfo = loopSwitchStack.removeLast()
            for (k, inNode) in lsInfo.varInNodes {
                let outNode = graph.getVariable(k)
                if outNode >= 0 && outNode != inNode {
                    graph.addEdge(inNode, outNode)
                }
            }
            for (k, v) in lsInfo.varExitNodes {
                graph.setVariable(k, v)
            }

            return statement.behaviors == [.next] ? cf : cfx

        case .break:
            if !loopSwitchStack.isEmpty {
                recordExitValues(at: loopSwitchStack.count &- 1)
            }
            return cf

        case .continue:
            var i = loopSwitchStack.count &- 1
            while i >= 0 {
                if !loopSwitchStack[i].varInNodes.isEmpty {
                    for (k, inNode) in loopSwitchStack[i].varInNodes {
                        let outNode = graph.getVariable(k)
                        if outNode >= 0 && outNode != inNode {
                            graph.addEdge(inNode, outNode)
                        }
                    }
                    break
                }
                i &-= 1
            }
            return cf

        case .return(let expr):
            var curCF = cf
            if let expr, graph.valueReturn >= 0 {
                let (cfR, v) = processExpression(cf, expr)
                graph.addEdge(graph.valueReturn, v)
                curCF = cfR
            }
            for p in graph.parameters where p.ptrOutputContents >= 0 {
                let curVal = graph.getVariable(p.name)
                if curVal >= 0 {
                    graph.addEdge(p.ptrOutputContents, curVal)
                }
            }
            return curCF

        case .call(let callExpr):
            if case .call(let data) = callExpr.kind {
                let (cfOut, _) = processCall(cf, callExpr, data)
                return cfOut
            }
            return cf

        case .discard, .constAssert:
            return cf
        }
    }

    private mutating func processExpression(_ cf: UNodeID, _ expr: ASTExpression) -> (UNodeID, UNodeID) {
        if expr.isLiteral || shaderModule.isPureConstant(expr) {
            return (cf, cf)
        }
        switch expr.kind {
        case .boolLiteral, .abstractIntegerLiteral, .signed32Literal, .unsigned32Literal,
            .abstractFloatLiteral, .float32Literal, .float16Literal:
            return (cf, cf)

        case .identifier(let ident):
            let node = graph.createNode()
            let cur = graph.getVariable(ident.exact)
            if cur >= 0 {
                graph.addEdge(node, cur)
            }
            return (cf, node)

        case .identity(let e):
            return processExpression(cf, e)

        case .unary(let inner, let op):
            if op == .addressOf {
                return processAddressOf(cf, inner)
            }
            let (cf1, val) = processExpression(cf, inner)
            if op == .dereference, let rootIdent = Self.rootIdentifier(inner) {
                let rootVal = graph.getVariable(rootIdent.exact)
                if rootVal >= 0 {
                    let derefNode = graph.createNode()
                    graph.addEdge(derefNode, val)
                    graph.addEdge(derefNode, rootVal)
                    return (cf1, derefNode)
                }
            }
            return (cf1, val)

        case .pointerDereference(let target):
            let (cf1, val) = processExpression(cf, target)
            if let rootIdent = Self.rootIdentifier(target) {
                let rootVal = graph.getVariable(rootIdent.exact)
                if rootVal >= 0 {
                    let derefNode = graph.createNode()
                    graph.addEdge(derefNode, val)
                    graph.addEdge(derefNode, rootVal)
                    return (cf1, derefNode)
                }
            }
            return (cf1, val)

        case .binary(let l, let r, let op):
            if op == .shortCircuitAnd || op == .shortCircuitOr {
                let (_, v1) = processExpression(cf, l)
                let scNode = graph.createNode()
                graph.nodes[Int(scNode)].affectsControlFlow = true
                graph.addEdge(scNode, v1)
                let (_, v2) = processExpression(scNode, r)
                let res = graph.createNode()
                graph.addEdge(res, v1)
                graph.addEdge(res, v2)
                return (cf, res)
            }
            let (cf1, v1) = processExpression(cf, l)
            let (cf2, v2) = processExpression(cf1, r)
            let res = graph.createNode()
            graph.addEdge(res, v1)
            graph.addEdge(res, v2)
            return (cf2, res)

        case .call(let data):
            return processCall(cf, expr, data)

        case .indexAccess(let base, let idx):
            let (cf1, v1) = processExpression(cf, base)
            let (cf2, v2) = processExpression(cf1, idx)
            let res = graph.createNode()
            graph.addEdge(res, v1)
            graph.addEdge(res, v2)
            if let t = base.inferredType, case .pointer = t.kind,
                let rootIdent = Self.rootIdentifier(base)
            {
                let rootVal = graph.getVariable(rootIdent.exact)
                if rootVal >= 0 {
                    graph.addEdge(res, rootVal)
                }
            }
            return (cf2, res)

        case .fieldAccess(let base, _, _):
            if case .unary(let inner, .addressOf) = base.kind {
                return processExpression(cf, inner)
            }
            let (cf1, val) = processExpression(cf, base)
            if let t = base.inferredType, case .pointer = t.kind,
                let rootIdent = Self.rootIdentifier(base)
            {
                let rootVal = graph.getVariable(rootIdent.exact)
                if rootVal >= 0 {
                    let res = graph.createNode()
                    graph.addEdge(res, val)
                    graph.addEdge(res, rootVal)
                    return (cf1, res)
                }
            }
            return (cf1, val)

        default:
            return (cf, cf)
        }
    }

    private mutating func processAddressOf(_ cf: UNodeID, _ expr: ASTExpression) -> (UNodeID, UNodeID) {
        switch expr.kind {
        case .identifier:
            return (cf, cf)
        case .fieldAccess(let base, _, _):
            return processAddressOf(cf, base)
        case .indexAccess(let base, let idx):
            let (cf1, baseVal) = processAddressOf(cf, base)
            let (cf2, idxVal) = processExpression(cf1, idx)
            let res = graph.createNode()
            graph.addEdge(res, baseVal)
            graph.addEdge(res, idxVal)
            return (cf2, res)
        case .identity(let e):
            return processAddressOf(cf, e)
        case .pointerDereference(let t):
            return processExpression(cf, t)
        case .unary(let e, let op):
            if op == .dereference {
                return processExpression(cf, e)
            }
            return processAddressOf(cf, e)
        default:
            return processExpression(cf, expr)
        }
    }

    private mutating func processLValue(
        _ cf: UNodeID,
        _ expr: ASTExpression,
        isPartialReference: Bool = false
    ) -> (UNodeID, UNodeID, ExactString) {
        switch expr.kind {
        case .identifier(let ident):
            let val = graph.createNode()
            let key = ident.exact
            if isPartialReference {
                let oldVal = graph.getVariable(key)
                if oldVal >= 0 {
                    graph.addEdge(val, oldVal)
                }
            }
            return (cf, val, key)

        case .indexAccess(let base, let idx):
            let (cf1, lhsVal, rootIdent) = processLValue(cf, base, isPartialReference: true)
            let (cf2, vIdx) = processExpression(cf1, idx)
            graph.addEdge(lhsVal, vIdx)
            return (cf2, lhsVal, rootIdent)

        case .fieldAccess(let base, let fieldName, _):
            if !isPartialReference {
                var root = expr
                while case .fieldAccess(let faBase, _, _) = root.kind {
                    var bt = faBase.inferredType
                    if let t = bt, case .reference(_, _, let elem, _) = t.kind {
                        bt = elem
                    } else if let t = bt, case .pointer(_, _, let elem) = t.kind {
                        bt = elem
                    }
                    guard let t = bt, case .vector = t.kind else { break }
                    root = faBase
                }
                if root !== expr {
                    var rt = root.inferredType
                    if let t = rt, case .reference(_, _, let elem, _) = t.kind {
                        rt = elem
                    } else if let t = rt, case .pointer(_, _, let elem) = t.kind {
                        rt = elem
                    }
                    if let t = rt, case .vector(_, let size) = t.kind, fieldName.id.utf8.count == Int(size) {
                        return processLValue(cf, root, isPartialReference: false)
                    }
                }
            }
            return processLValue(cf, base, isPartialReference: true)

        case .identity(let e):
            return processLValue(cf, e, isPartialReference: isPartialReference)
        case .unary(let e, _):
            return processLValue(cf, e, isPartialReference: isPartialReference)
        case .pointerDereference(let t):
            return processLValue(cf, t, isPartialReference: isPartialReference)
        case .call(let data) where data.isBufferViewCall && data.arguments.count >= 2:
            let (cf1, lhsVal, rootIdent) = processLValue(cf, data.arguments[0], isPartialReference: true)
            var cfCur = cf1
            for i in 1..<data.arguments.count {
                let (cfNext, argVal) = processExpression(cfCur, data.arguments[i])
                graph.addEdge(lhsVal, argVal)
                cfCur = cfNext
            }
            return (cfCur, lhsVal, rootIdent)
        default:
            return (cf, graph.createNode(), ExactString.empty)
        }
    }

    private mutating func processCall(_ cf: UNodeID, _ callExpr: ASTExpression, _ callData: ASTCallExpressionData) -> (UNodeID, UNodeID) {
        let targetExact: ExactString
        switch callData.target.kind {
        case .identifier(let ident): targetExact = ident.exact
        case .elaboratedType(let base, _): targetExact = base.exact
        default: targetExact = ExactString.empty
        }
        let name = targetExact.raw

        let argCount = callData.arguments.count
        var cfLastArg = cf
        var a0: UNodeID = -1
        var a1: UNodeID = -1
        var a2: UNodeID = -1
        var a3: UNodeID = -1
        var aOverflow: ContiguousArray<UNodeID> = []
        var p0: UNodeID = -1
        var p1: UNodeID = -1
        var p2: UNodeID = -1
        var p3: UNodeID = -1
        var pOverflow: ContiguousArray<UNodeID> = []
        if argCount > 4 {
            aOverflow.reserveCapacity(argCount - 4)
            pOverflow.reserveCapacity(argCount - 4)
        }

        if argCount > 0 {
            for idx in 0..<argCount {
                let arg = callData.arguments[idx]
                let (cfI, argI) = processExpression(cfLastArg, arg)
                let argNode = graph.createNode(callExpr: callExpr)
                graph.addEdge(argNode, argI)

                let ptrNode: UNodeID
                let isPointerArg: Bool = if let t = arg.inferredType, case .pointer = t.kind { true } else { false }
                if isPointerArg {
                    let argContents = graph.createNode(callExpr: callExpr)
                    if let rootIdent = Self.rootIdentifier(arg) {
                        let rootVal = graph.getVariable(rootIdent.exact)
                        if rootVal >= 0 {
                            graph.addEdge(argContents, rootVal)
                        }
                    }
                    graph.addEdge(argContents, argNode)
                    ptrNode = argContents
                } else {
                    ptrNode = -1
                }
                cfLastArg = cfI
                switch idx {
                case 0:
                    a0 = argNode
                    p0 = ptrNode
                case 1:
                    a1 = argNode
                    p1 = ptrNode
                case 2:
                    a2 = argNode
                    p2 = ptrNode
                case 3:
                    a3 = argNode
                    p3 = ptrNode
                default:
                    aOverflow.append(argNode)
                    pOverflow.append(ptrNode)
                }
            }
        }

        @inline(__always)
        func argAt(_ idx: Int) -> UNodeID {
            switch idx {
            case 0: a0
            case 1: a1
            case 2: a2
            case 3: a3
            default: aOverflow[idx &- 4]
            }
        }

        @inline(__always)
        func ptrArgAt(_ idx: Int) -> UNodeID {
            switch idx {
            case 0: p0
            case 1: p1
            case 2: p2
            case 3: p3
            default: pOverflow[idx &- 4]
            }
        }

        let callNode = graph.createNode(callExpr: callExpr)
        graph.addEdge(callNode, cfLastArg)

        let result = graph.createNode(callExpr: callExpr)
        let cfAfter = graph.createNode(callExpr: callExpr)

        var callSiteTag = UniformityCallSiteTag.noRestriction
        var callSiteSeverity = SeverityControl.error
        var functionTag = UniformityFunctionTag.noRestriction
        var funcInfo: UniformityFunctionSummary? = nil
        var subgroupUniformArgIndex: Int = -1
        var resultIsUniformRegardlessOfArgs = false

        if !callData.isConstructor && !name.isEmpty {
            if let fi = functions[targetExact] {
                funcInfo = fi
                callSiteTag = fi.callSiteTag.tag
                callSiteSeverity = fi.callSiteTag.severity
                functionTag = fi.functionTag
            } else if Self.isBarrierFunction(name) || name == "workgroupUniformLoad" {
                if !analyzingSubgroupScope {
                    callSiteTag = .requiredToBeUniform
                }
            } else if Self.isDerivativeFunction(name) {
                if !analyzingSubgroupScope {
                    callSiteSeverity = severityStack.last ?? .error
                    if callSiteSeverity != .off {
                        callSiteTag = .requiredToBeUniform
                    }
                }
                functionTag = .returnValueMayBeNonUniform
            } else if Self.isSubgroupFunction(name) {
                let enforced = analyzingSubgroupScope || !supportsSubgroupUniformity
                if enforced {
                    callSiteSeverity = subgroupSeverityStack.last ?? .error
                    if callSiteSeverity != .off {
                        callSiteTag = .requiredToBeUniform
                    }
                    if name == "subgroupShuffleUp" || name == "subgroupShuffleDown" || name == "subgroupShuffleXor" {
                        subgroupUniformArgIndex = 1
                    }
                }
                if analyzingSubgroupScope && Self.isSubgroupUniformResultFunction(name) {
                    resultIsUniformRegardlessOfArgs = true
                } else {
                    functionTag = .returnValueMayBeNonUniform
                }
            } else if Self.isAtomicFunction(name) {
                functionTag = .returnValueMayBeNonUniform
            } else if name == "textureLoad" {
                if let t = callData.arguments[0].inferredType, case .textureStorage(_, _, .readWrite) = t.kind {
                    functionTag = .returnValueMayBeNonUniform
                }
            }
        }

        graph.addEdge(cfAfter, callNode)
        if functionTag == .returnValueMayBeNonUniform {
            graph.addEdge(result, graph.mayBeNonUniform)
        }
        graph.addEdge(result, cfAfter)

        var updatedPointerRoots: Set<ExactString> = []
        for i in 0..<argCount {
            if let fi = funcInfo {
                let paramInfo = fi.parameters[i]
                switch paramInfo.tagDirect.tag {
                case .valueRequiredToBeUniform:
                    graph.addEdge(graph.requiredToBeUniform(for: paramInfo.tagDirect.severity), argAt(i))
                case .contentsRequiredToBeUniform:
                    let pc = ptrArgAt(i)
                    if pc >= 0 {
                        graph.addEdge(graph.requiredToBeUniform(for: paramInfo.tagDirect.severity), pc)
                    }
                case .noRestriction:
                    break
                }

                switch paramInfo.tagRetval {
                case .valueRequiredToBeUniform:
                    graph.addEdge(result, argAt(i))
                case .contentsRequiredToBeUniform:
                    let pc = ptrArgAt(i)
                    if pc >= 0 { graph.addEdge(result, pc) }
                case .noRestriction:
                    break
                }

                let arg = callData.arguments[i]
                if let t = arg.inferredType, case .pointer = t.kind {
                    var ptrResult = graph.createNode(callExpr: callExpr)
                    if paramInfo.pointerMayBecomeNonUniform {
                        graph.addEdge(ptrResult, graph.mayBeNonUniform)
                    } else {
                        graph.addEdge(ptrResult, callNode)
                        for j in paramInfo.ptrOutputSourceParamValues {
                            graph.addEdge(ptrResult, argAt(j))
                        }
                        for j in paramInfo.ptrOutputSourceParamContents {
                            let pc = ptrArgAt(j)
                            if pc >= 0 { graph.addEdge(ptrResult, pc) }
                        }
                    }

                    if let rootIdent = Self.rootIdentifier(arg) {
                        let rootKey = rootIdent.exact
                        if !updatedPointerRoots.insert(rootKey).inserted {
                            let prior = graph.getVariable(rootKey)
                            if prior >= 0 {
                                let merged = graph.createNode(callExpr: callExpr)
                                graph.addEdge(merged, prior)
                                graph.addEdge(merged, ptrResult)
                                ptrResult = merged
                            }
                        }
                        graph.setVariable(rootKey, ptrResult)
                    }
                }
            } else {
                if name == "workgroupUniformLoad" && !analyzingSubgroupScope {
                    var ptrValueNode = argAt(i)
                    if let rootId = Self.rootIdentifier(callData.arguments[i]) {
                        let rootKey = rootId.exact
                        for p in graph.parameters where p.name == rootKey && p.ptrInputContents >= 0 {
                            ptrValueNode = p.value
                            break
                        }
                    }
                    graph.addEdge(graph.requiredToBeUniform(for: callSiteSeverity), ptrValueNode)
                } else if (name == "bufferLength" || name == "arrayLength" || callData.isBufferViewCall) && i == 0 {
                    var ptrValueNode = argAt(0)
                    if let rootId = Self.rootIdentifier(callData.arguments[0]) {
                        let rootKey = rootId.exact
                        for p in graph.parameters where p.name == rootKey && p.ptrInputContents >= 0 {
                            ptrValueNode = p.value
                            break
                        }
                    }
                    graph.addEdge(result, ptrValueNode)
                } else {
                    if !resultIsUniformRegardlessOfArgs {
                        graph.addEdge(result, argAt(i))
                    }
                    if subgroupUniformArgIndex == i {
                        graph.addEdge(graph.requiredToBeUniform(for: callSiteSeverity), argAt(i))
                    }
                }
            }
        }

        if callSiteTag == .requiredToBeUniform {
            graph.addEdge(graph.requiredToBeUniform(for: callSiteSeverity), callNode)
        }

        return (cfAfter, result)
    }
}
