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

private enum IODirection {
    case input
    case output

    var name: String {
        switch self {
        case .input: "input"
        case .output: "output"
        }
    }
}

private struct GlobalIndexSet {
    var mask: UInt64 = 0
    var overflow: Set<Int>? = nil

    @inline(__always)
    var isEmpty: Bool {
        mask == 0 && (overflow?.isEmpty ?? true)
    }

    @inline(__always)
    mutating func insert(_ idx: Int) {
        if idx < 64 {
            mask |= UInt64(1) &<< UInt64(idx)
        } else {
            if overflow == nil {
                overflow = [idx]
            } else {
                overflow?.insert(idx)
            }
        }
    }

    @inline(__always)
    mutating func formUnion(_ other: GlobalIndexSet) {
        mask |= other.mask
        if let ov = other.overflow {
            if overflow == nil {
                overflow = ov
            } else {
                overflow?.formUnion(ov)
            }
        }
    }

    @inline(__always)
    mutating func removeAll() {
        mask = 0
        overflow?.removeAll(keepingCapacity: true)
    }

    @inline(__always)
    func visitEach(_ body: (Int) throws -> Void) rethrows {
        var m = mask
        while m != 0 {
            let bit = m.trailingZeroBitCount
            m &= m &- 1
            try body(bit)
        }
        if let ov = overflow {
            for idx in ov {
                try body(idx)
            }
        }
    }
}

private struct LocationBitSet {
    var mask: UInt64 = 0
    var overflow: Set<UInt32>? = nil

    @inline(__always)
    mutating func insert(_ loc: UInt32) -> Bool {
        if loc < 64 {
            let bit = UInt64(1) &<< UInt64(loc)
            if (mask & bit) != 0 { return false }
            mask |= bit
            return true
        }
        if overflow == nil {
            overflow = [loc]
            return true
        }
        return overflow?.insert(loc).inserted ?? false
    }

    @inline(__always)
    mutating func removeAll() {
        mask = 0
        overflow?.removeAll(keepingCapacity: true)
    }
}

private struct CalleeUsageCacheEntry {
    var usedGlobals: GlobalIndexSet
    var textureSamplerPairs: [CallGraphTextureSamplerPair]
}

struct IOValidator {
    @inline(__always)
    private static func isTextureAndSamplerBuiltin(_ name: String) -> Bool {
        guard name.utf8.first == 0x74 else { return false }
        switch name {
        case "textureGather", "textureGatherCompare", "textureSample",
            "textureSampleBaseClampToEdge", "textureSampleBias",
            "textureSampleCompare", "textureSampleCompareLevel",
            "textureSampleGrad", "textureSampleLevel":
            return true
        default:
            return false
        }
    }

    private let shaderModule: SwiftWGSLShaderModule
    private var globals: [CallGraphGlobal] = []
    private var useGlobalMap: Bool = false
    private var smallGlobalCount: Int = 0
    private var smallGlobalNames = (ExactString.empty, ExactString.empty, ExactString.empty, ExactString.empty)
    private var smallShadowDepth = (0, 0, 0, 0)
    private var smallShadowUndo: ContiguousArray<UInt8> = []
    private var globalIndexMap: [ExactString: Int]
    private var calleeUsedGlobals: [ObjectIdentifier: CalleeUsageCacheEntry] = [:]
    private var shadowedCounts: [ExactString: Int]
    private var shadowedUndoStack: [ExactString]
    private var usedGlobals = GlobalIndexSet()
    private var textureSamplerPairs: [CallGraphTextureSamplerPair] = []
    private var stage: ShaderStage = .vertex

    init(
        shaderModule: SwiftWGSLShaderModule,
        globalIndexMap: [ExactString: Int],
        shadowedCounts: [ExactString: Int],
        shadowedUndoStack: [ExactString]
    ) {
        self.shaderModule = shaderModule
        self.globalIndexMap = globalIndexMap
        self.shadowedCounts = shadowedCounts
        self.shadowedUndoStack = shadowedUndoStack
    }

    static func validate(_ shaderModule: SwiftWGSLShaderModule, tables: WGSLThreadTables) -> FailedCheck? {
        if shaderModule.callGraph.entrypoints.isEmpty {
            return nil
        }
        var gMap: [ExactString: Int] = [:]
        swap(&gMap, &tables.scratchIOGlobalIndexMap)
        gMap.removeAll(keepingCapacity: true)
        var sCounts: [ExactString: Int] = [:]
        swap(&sCounts, &tables.scratchIOShadowedCounts)
        sCounts.removeAll(keepingCapacity: true)
        var sUndo: [ExactString] = []
        swap(&sUndo, &tables.scratchIOShadowedUndo)
        sUndo.removeAll(keepingCapacity: true)

        var validator = IOValidator(
            shaderModule: shaderModule,
            globalIndexMap: gMap,
            shadowedCounts: sCounts,
            shadowedUndoStack: sUndo
        )
        gMap = [:]
        sCounts = [:]
        sUndo = []
        defer {
            if validator.globalIndexMap.capacity <= 512 {
                validator.globalIndexMap.removeAll(keepingCapacity: true)
                tables.scratchIOGlobalIndexMap = validator.globalIndexMap
            }
            if validator.shadowedCounts.capacity <= 512 {
                validator.shadowedCounts.removeAll(keepingCapacity: true)
                tables.scratchIOShadowedCounts = validator.shadowedCounts
            }
            if validator.shadowedUndoStack.capacity <= 512 {
                validator.shadowedUndoStack.removeAll(keepingCapacity: true)
                tables.scratchIOShadowedUndo = validator.shadowedUndoStack
            }
        }
        do {
            try validator.run()
            return nil
        } catch let error as CompilationMessage {
            return FailedCheck(error: error)
        } catch {
            return FailedCheck(error: CompilationMessage(String(describing: error), .empty))
        }
    }

    @inline(__always)
    private func pushScope() -> Int {
        useGlobalMap ? shadowedUndoStack.count : smallShadowUndo.count
    }

    @inline(__always)
    private mutating func popScope(to mark: Int) {
        if !useGlobalMap {
            while smallShadowUndo.count > mark {
                switch smallShadowUndo.removeLast() {
                case 0: smallShadowDepth.0 &-= 1
                case 1: smallShadowDepth.1 &-= 1
                case 2: smallShadowDepth.2 &-= 1
                default: smallShadowDepth.3 &-= 1
                }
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
    private mutating func introduceLocal(_ key: ExactString) {
        if !useGlobalMap {
            if smallGlobalCount == 0 { return }
            if key == smallGlobalNames.0 {
                smallShadowDepth.0 &+= 1
                smallShadowUndo.append(0)
            } else if smallGlobalCount > 1 && key == smallGlobalNames.1 {
                smallShadowDepth.1 &+= 1
                smallShadowUndo.append(1)
            } else if smallGlobalCount > 2 && key == smallGlobalNames.2 {
                smallShadowDepth.2 &+= 1
                smallShadowUndo.append(2)
            } else if smallGlobalCount > 3 && key == smallGlobalNames.3 {
                smallShadowDepth.3 &+= 1
                smallShadowUndo.append(3)
            }
            return
        }
        if globalIndexMap[key] != nil {
            shadowedCounts[key, default: 0] &+= 1
            shadowedUndoStack.append(key)
        }
    }

    @inline(__always)
    private func lookupIndex(_ key: ExactString) -> Int? {
        if !useGlobalMap {
            if smallGlobalCount == 0 { return nil }
            if key == smallGlobalNames.0 { return smallShadowDepth.0 == 0 ? 0 : nil }
            if smallGlobalCount > 1 && key == smallGlobalNames.1 { return smallShadowDepth.1 == 0 ? 1 : nil }
            if smallGlobalCount > 2 && key == smallGlobalNames.2 { return smallShadowDepth.2 == 0 ? 2 : nil }
            if smallGlobalCount > 3 && key == smallGlobalNames.3 { return smallShadowDepth.3 == 0 ? 3 : nil }
            return nil
        }
        guard let idx = globalIndexMap[key] else { return nil }
        if !shadowedCounts.isEmpty && shadowedCounts[key] != nil { return nil }
        return idx
    }

    private func appendUniquePair(_ pair: CallGraphTextureSamplerPair, to list: inout [CallGraphTextureSamplerPair]) {
        if !list.contains(pair) {
            list.append(pair)
        }
    }

    private mutating func run() throws {
        for decl in shaderModule.declarations {
            guard case .variable(let globalVar) = decl, globalVar.flavor == .var else { continue }
            let resource: CallGraphResource? =
                if let g = globalVar.group, let b = globalVar.binding {
                    CallGraphResource(group: g, binding: b)
                } else {
                    nil
                }
            let global = shaderModule.callGraph.addGlobal(resource: resource, declaration: globalVar)
            let idx = globals.count
            globals.append(global)
            let key = globalVar.name.exact
            if !useGlobalMap {
                switch smallGlobalCount {
                case 0:
                    smallGlobalNames.0 = key
                    smallGlobalCount = 1
                case 1:
                    smallGlobalNames.1 = key
                    smallGlobalCount = 2
                case 2:
                    smallGlobalNames.2 = key
                    smallGlobalCount = 3
                case 3:
                    smallGlobalNames.3 = key
                    smallGlobalCount = 4
                default:
                    useGlobalMap = true
                    globalIndexMap[smallGlobalNames.0] = 0
                    globalIndexMap[smallGlobalNames.1] = 1
                    globalIndexMap[smallGlobalNames.2] = 2
                    globalIndexMap[smallGlobalNames.3] = 3
                    globalIndexMap[key] = idx
                }
            } else {
                globalIndexMap[key] = idx
            }
        }

        let hasGlobals = !globals.isEmpty
        for entryPoint in shaderModule.callGraph.entrypoints {
            try validateEntryPointIO(entryPoint)

            if !hasGlobals {
                continue
            }

            stage = entryPoint.stage
            usedGlobals.removeAll()
            textureSamplerPairs.removeAll(keepingCapacity: true)
            try visitFunction(entryPoint.function)

            entryPoint.textureSamplerPairs = textureSamplerPairs
            try validateResources(entryPoint, used: usedGlobals)
        }
    }

    private func checkGlobalAllowedInStage(_ global: CallGraphGlobal, span: SourceSpan) throws {
        let v = global.declaration
        guard let space = v.addressSpace else { return }
        if stage != .compute && space == .workgroup {
            throw CompilationMessage("var with `workgroup` address space cannot be used by `\(stage.name)` pipeline stage", span)
        }
        if stage == .vertex {
            if let st = v.storeType, case .textureStorage(_, _, let access) = st.kind, (access.rawValue & AccessMode.write.rawValue) != 0 {
                throw CompilationMessage("storage texture with `read_write` access mode cannot be used by `vertex` pipeline stage", span)
            }
            if space == .storage, let access = v.accessMode, (access.rawValue & AccessMode.write.rawValue) != 0 {
                throw CompilationMessage(
                    "var with `storage` address space and `read_write` access mode cannot be used by `vertex` pipeline stage",
                    span
                )
            }
        }
    }

    private mutating func visitFunction(_ function: ASTFunction) throws {
        var fnUsedGlobals = GlobalIndexSet()
        var fnPairs: [CallGraphTextureSamplerPair] = []

        for callee in shaderModule.callGraph.callees(for: function) {
            let targetID = ObjectIdentifier(callee.target)
            if let cached = calleeUsedGlobals[targetID] {
                try cached.usedGlobals.visitEach { idx in
                    let g = globals[idx]
                    try checkGlobalAllowedInStage(g, span: g.declaration.span)
                }
                fnUsedGlobals.formUnion(cached.usedGlobals)
                callee.textureSamplerPairs = cached.textureSamplerPairs
                for p in cached.textureSamplerPairs {
                    appendUniquePair(p, to: &fnPairs)
                }
                continue
            }

            let savedGlobals = usedGlobals
            let savedPairs = textureSamplerPairs
            usedGlobals = GlobalIndexSet()
            textureSamplerPairs = []

            try visitFunction(callee.target)
            calleeUsedGlobals[targetID] = CalleeUsageCacheEntry(
                usedGlobals: usedGlobals,
                textureSamplerPairs: textureSamplerPairs
            )
            callee.textureSamplerPairs = textureSamplerPairs
            fnUsedGlobals.formUnion(usedGlobals)
            for p in textureSamplerPairs {
                appendUniquePair(p, to: &fnPairs)
            }

            usedGlobals = savedGlobals
            textureSamplerPairs = savedPairs
        }

        usedGlobals.formUnion(fnUsedGlobals)
        for p in fnPairs {
            appendUniquePair(p, to: &textureSamplerPairs)
        }

        for param in function.parameters {
            try visitExpression(param.typeName)
        }
        if let ret = function.returnType { try visitExpression(ret) }
        let mark = pushScope()
        for param in function.parameters {
            introduceLocal(param.name.exact)
        }
        try visitCompoundData(function.body)
        popScope(to: mark)
    }

    private mutating func visitCompoundData(_ data: ASTCompoundStatementData) throws {
        let mark = pushScope()
        for stmt in data.statements {
            try visitStatement(stmt)
        }
        popScope(to: mark)
    }

    private mutating func visitStatement(_ stmt: ASTStatement) throws {
        switch stmt.kind {
        case .assignment(let l, let r):
            try visitExpression(l)
            try visitExpression(r)
        case .break, .continue, .discard:
            break
        case .call(let expr):
            try visitExpression(expr)
        case .compoundAssignment(let l, let r, _):
            try visitExpression(l)
            try visitExpression(r)
        case .compound(let data):
            try visitCompoundData(data)
        case .constAssert(let ca):
            try visitExpression(ca.test)
        case .decrementIncrement(let expr, _):
            try visitExpression(expr)
        case .for(let data):
            let mark = pushScope()
            if let i = data.initializer { try visitStatement(i) }
            if let t = data.test { try visitExpression(t) }
            if let u = data.update { try visitStatement(u) }
            try visitCompoundData(data.body)
            popScope(to: mark)
        case .if(let test, let trueBody, let falseBody, _):
            try visitExpression(test)
            try visitCompoundData(trueBody)
            if let falseBody { try visitStatement(falseBody) }
        case .loop(let data):
            let mark = pushScope()
            for s in data.body { try visitStatement(s) }
            if let cont = data.continuing {
                let cMark = pushScope()
                for s in cont.body { try visitStatement(s) }
                if let bif = cont.breakIf { try visitExpression(bif) }
                popScope(to: cMark)
            }
            popScope(to: mark)
        case .phonyAssignment(let rhs):
            try visitExpression(rhs)
        case .return(let expr):
            if let expr { try visitExpression(expr) }
        case .switch(let data):
            try visitExpression(data.value)
            for clause in data.clauses {
                for sel in clause.selectors { try visitExpression(sel) }
                try visitCompoundData(clause.body)
            }
            for sel in data.defaultClause.selectors { try visitExpression(sel) }
            try visitCompoundData(data.defaultClause.body)
        case .variable(let v):
            if let t = v.typeName { try visitExpression(t) }
            if let initExpr = v.initializer { try visitExpression(initExpr) }
            introduceLocal(v.name.exact)
        case .while(_, let test, let body):
            try visitExpression(test)
            try visitCompoundData(body)
        }
    }

    private mutating func visitExpression(_ expr: ASTExpression) throws {
        if expr.isLiteral || shaderModule.isPureConstant(expr) { return }
        switch expr.kind {
        case .boolLiteral, .abstractIntegerLiteral, .signed32Literal, .unsigned32Literal,
            .abstractFloatLiteral, .float32Literal, .float16Literal:
            break
        case .identifier(let ident):
            if let idx = lookupIndex(ident.exact) {
                let global = globals[idx]
                try checkGlobalAllowedInStage(global, span: expr.span)
                usedGlobals.insert(idx)
            }
        case .binary(let l, let r, _):
            try visitExpression(l)
            try visitExpression(r)
        case .unary(let e, _):
            try visitExpression(e)
        case .call(let data):
            try visitExpression(data.target)
            for arg in data.arguments { try visitExpression(arg) }
            if Self.isTextureAndSamplerBuiltin(data.resolvedTarget) {
                var texture: CallGraphGlobal? = nil
                var sampler: CallGraphGlobal? = nil
                for arg in data.arguments {
                    guard case .identifier(let ident) = arg.kind, let idx = lookupIndex(ident.exact) else {
                        continue
                    }
                    let g = globals[idx]
                    guard let st = g.declaration.storeType else { continue }
                    if st.isTexture {
                        texture = g
                    } else if st.isSampler {
                        sampler = g
                    }
                }
                if let tRes = texture?.resource, let sRes = sampler?.resource {
                    appendUniquePair(CallGraphTextureSamplerPair(texture: tRes, sampler: sRes), to: &textureSamplerPairs)
                }
            }
        case .fieldAccess(let base, _, _):
            try visitExpression(base)
        case .indexAccess(let base, let idx):
            try visitExpression(base)
            try visitExpression(idx)
        case .pointerDereference(let target):
            try visitExpression(target)
        case .identity(let e):
            try visitExpression(e)
        case .arrayType(let elem, let cnt):
            if let elem { try visitExpression(elem) }
            if let cnt { try visitExpression(cnt) }
        case .elaboratedType(_, let args):
            for arg in args { try visitExpression(arg) }
        case .referenceType(let e):
            try visitExpression(e)
        }
    }

    private func validateResources(_ entryPoint: CallGraphEntryPoint, used: GlobalIndexSet) throws {
        if used.isEmpty { return }
        var usedBindings: [CallGraphResource: CallGraphGlobal] = [:]
        var usedImmediate: CallGraphGlobal? = nil

        try used.visitEach { idx in
            let global = globals[idx]
            if global.declaration.addressSpace == .immediate {
                if let prev = usedImmediate {
                    throw CompilationMessage(
                        "entry point '\(entryPoint.originalName)' uses multiple immediate variables: '\(prev.declaration.originalName.id)' and '\(global.declaration.originalName.id)'",
                        global.declaration.span
                    )
                }
                usedImmediate = global
            }
            guard let res = global.resource else { return }
            if let prev = usedBindings[res] {
                throw CompilationMessage(
                    "entry point '\(entryPoint.originalName)' uses variables '\(prev.declaration.originalName.id)' and '\(global.declaration.originalName.id)', both which use the same resource binding: @group(\(res.group)) @binding(\(res.binding))",
                    global.declaration.span
                )
            }
            usedBindings[res] = global
        }
    }

    private func validateEntryPointIO(_ entryPoint: CallGraphEntryPoint) throws {
        let fn = entryPoint.function
        if fn.parameters.isEmpty && fn.returnType == nil {
            if entryPoint.stage == .vertex {
                throw CompilationMessage("a vertex shader must include the 'position' builtin in its return type", fn.span)
            }
            return
        }
        var builtinsMask: UInt64 = 0
        var locations = LocationBitSet()

        for param in fn.parameters {
            guard let type = param.typeName.inferredType else { continue }
            if let builtin = param.builtin {
                try validateBuiltinIO(param.span, type, entryPoint.stage, builtin, .input, &builtinsMask)
                continue
            }
            if let location = param.location {
                try validateLocationIO(param.span, type, entryPoint.stage, location, &locations)
                try validateInterpolationIO(param.span, entryPoint.stage, .input, type, param.interpolation)
                continue
            }
            if case .structure(let s, _) = type.kind {
                try validateStructIO(entryPoint.stage, s, .input, &builtinsMask, &locations)
                continue
            }
            throw CompilationMessage("missing entry point IO attribute on parameter", param.span)
        }

        guard let retExpr = fn.returnType else {
            if entryPoint.stage == .vertex {
                throw CompilationMessage("a vertex shader must include the 'position' builtin in its return type", fn.span)
            }
            return
        }

        builtinsMask = 0
        locations.removeAll()
        guard let retType = retExpr.inferredType else { return }

        if let builtin = fn.returnTypeBuiltin {
            try validateBuiltinIO(retExpr.span, retType, entryPoint.stage, builtin, .output, &builtinsMask)
        } else if let location = fn.returnTypeLocation {
            try validateLocationIO(retExpr.span, retType, entryPoint.stage, location, &locations)
        } else if case .structure(let s, _) = retType.kind {
            try validateStructIO(entryPoint.stage, s, .output, &builtinsMask, &locations)
        } else {
            throw CompilationMessage("missing entry point IO attribute on return type", retExpr.span)
        }

        if entryPoint.stage == .vertex && (builtinsMask & (UInt64(1) &<< UInt64(Builtin.position.rawValue))) == 0 {
            throw CompilationMessage("a vertex shader must include the 'position' builtin in its return type", retExpr.span)
        }
    }

    private func validateBuiltinIO(
        _ span: SourceSpan,
        _ type: WGSLType,
        _ stage: ShaderStage,
        _ builtin: Builtin,
        _ direction: IODirection,
        _ builtinsMask: inout UInt64
    ) throws {
        let types = shaderModule.types
        func isVec(_ count: UInt8, _ elem: WGSLType) -> Bool {
            if case .vector(let e, let s) = type.kind { return s == count && e === elem }
            return false
        }
        func requireType(_ ok: Bool, _ expectedName: String) throws {
            if !ok {
                throw CompilationMessage("store type of @builtin(\(builtin.name)) must be '\(expectedName)'", span)
            }
        }
        func requireStageDir(_ s: ShaderStage, _ d: IODirection) throws {
            if stage != s || direction != d {
                throw CompilationMessage("@builtin(\(builtin.name)) cannot be used for \(stage.name) shader \(direction.name)", span)
            }
        }

        switch builtin {
        case .clipDistances:
            if !shaderModule.enabledExtensions.contains(.clipDistances) {
                throw CompilationMessage("@builtin(clip_distances) requires the 'clip_distances' extension to be enabled", span)
            }
            var validType = false
            if case .array(let elem, .constant(let n)) = type.kind, elem === types.f32Type && n <= 8 {
                validType = true
            }
            if !validType {
                throw CompilationMessage("store type of @builtin(clip_distances) must be 'array<f32, N>' (N <= 8)", span)
            }
            if stage != .vertex || direction != .output {
                throw CompilationMessage("@builtin(clip_distances) can only be used for vertex shader output", span)
            }
        case .fragDepth:
            try requireType(type === types.f32Type, "f32")
            try requireStageDir(.fragment, .output)
        case .frontFacing:
            try requireType(type === types.boolType, "bool")
            try requireStageDir(.fragment, .input)
        case .globalInvocationId:
            try requireType(isVec(3, types.u32Type), "vec3<u32>")
            try requireStageDir(.compute, .input)
        case .globalInvocationIndex:
            try requireType(type === types.u32Type, "u32")
            try requireStageDir(.compute, .input)
        case .instanceIndex:
            try requireType(type === types.u32Type, "u32")
            try requireStageDir(.vertex, .input)
        case .localInvocationId:
            try requireType(isVec(3, types.u32Type), "vec3<u32>")
            try requireStageDir(.compute, .input)
        case .localInvocationIndex:
            try requireType(type === types.u32Type, "u32")
            try requireStageDir(.compute, .input)
        case .numWorkgroups:
            try requireType(isVec(3, types.u32Type), "vec3<u32>")
            try requireStageDir(.compute, .input)
        case .primitiveIndex:
            if !shaderModule.enabledExtensions.contains(.primitiveIndex) {
                throw CompilationMessage("@builtin(primitive_index) requires the 'primitive_index' extension to be enabled", span)
            }
            try requireType(type === types.u32Type, "u32")
            if stage != .fragment || direction != .input {
                throw CompilationMessage("@builtin(primitive_index) can only be used for fragment shader input", span)
            }
        case .sampleIndex:
            try requireType(type === types.u32Type, "u32")
            try requireStageDir(.fragment, .input)
        case .subgroupInvocationId, .subgroupSize:
            if !shaderModule.enabledExtensions.contains(.subgroups) {
                throw CompilationMessage("@builtin(\(builtin.name)) requires the 'subgroups' extension to be enabled", span)
            }
            try requireType(type === types.u32Type, "u32")
            if (stage != .compute && stage != .fragment) || direction != .input {
                throw CompilationMessage("@builtin(\(builtin.name)) cannot be used for \(stage.name) shader \(direction.name)", span)
            }
        case .subgroupId, .numSubgroups:
            if !shaderModule.enabledExtensions.contains(.subgroups) {
                throw CompilationMessage("@builtin(\(builtin.name)) requires the 'subgroups' extension to be enabled", span)
            }
            try requireType(type === types.u32Type, "u32")
            if stage != .compute || direction != .input {
                throw CompilationMessage("@builtin(\(builtin.name)) can only be used for compute shader input", span)
            }
        case .vertexIndex:
            try requireType(type === types.u32Type, "u32")
            try requireStageDir(.vertex, .input)
        case .workgroupId:
            try requireType(isVec(3, types.u32Type), "vec3<u32>")
            try requireStageDir(.compute, .input)
        case .workgroupIndex:
            try requireType(type === types.u32Type, "u32")
            try requireStageDir(.compute, .input)
        case .sampleMask:
            try requireType(type === types.u32Type, "u32")
            if stage != .fragment {
                throw CompilationMessage("@builtin(\(builtin.name)) cannot be used for \(stage.name) shader \(direction.name)", span)
            }
        case .position:
            try requireType(isVec(4, types.f32Type), "vec4<f32>")
            if !((stage == .vertex && direction == .output) || (stage == .fragment && direction == .input)) {
                throw CompilationMessage("@builtin(\(builtin.name)) cannot be used for \(stage.name) shader \(direction.name)", span)
            }
        case .threadsPerThreadgroup:
            preconditionFailure("Unexpected internal builtin")
        }

        let bit = UInt64(1) &<< UInt64(builtin.rawValue)
        if (builtinsMask & bit) != 0 {
            throw CompilationMessage("@builtin(\(builtin.name)) appears multiple times as pipeline input", span)
        }
        builtinsMask |= bit
    }

    private func validateLocationIO(
        _ span: SourceSpan,
        _ type: WGSLType,
        _ stage: ShaderStage,
        _ location: UInt32,
        _ locations: inout LocationBitSet
    ) throws {
        if stage == .compute {
            throw CompilationMessage("@location cannot be used by compute shaders", span)
        }
        var ok = satisfies(type, .number)
        if !ok, case .vector(let elem, _) = type.kind {
            ok = satisfies(elem, .number)
        }
        if !ok {
            throw CompilationMessage("cannot apply @location to declaration of type '\(type)'", span)
        }
        if !locations.insert(location) {
            throw CompilationMessage("@location(\(location)) appears multiple times", span)
        }
    }

    private func validateInterpolationIO(
        _ span: SourceSpan,
        _ stage: ShaderStage,
        _ direction: IODirection,
        _ type: WGSLType,
        _ interpolation: Interpolation?
    ) throws {
        if !(stage == .vertex && direction == .output) && !(stage == .fragment && direction == .input) {
            return
        }
        var isInt = satisfies(type, .integer)
        if !isInt, case .vector(let elem, _) = type.kind {
            isInt = satisfies(elem, .integer)
        }
        if !isInt { return }
        if interpolation?.type != .flat {
            let locName = stage == .vertex ? "vertex output" : "fragment input"
            throw CompilationMessage("integral user-defined \(locName) must have a @interpolate(flat) attribute", span)
        }
    }

    private func validateStructIO(
        _ stage: ShaderStage,
        _ structure: ASTStructure,
        _ direction: IODirection,
        _ builtinsMask: inout UInt64,
        _ locations: inout LocationBitSet
    ) throws {
        for member in structure.members {
            guard let type = member.type.inferredType else { continue }
            if let builtin = member.builtin {
                try validateBuiltinIO(member.span, type, stage, builtin, direction, &builtinsMask)
                continue
            }
            if let location = member.location {
                if let blendSrc = member.blendSrc {
                    if stage != .fragment || direction != .output {
                        throw CompilationMessage("@blend_src can only be used for fragment shader output", member.span)
                    }
                    if blendSrc != 0 {
                        var blendSrcLocs = LocationBitSet()
                        try validateLocationIO(member.span, type, stage, location, &blendSrcLocs)
                        continue
                    }
                }
                try validateLocationIO(member.span, type, stage, location, &locations)
                try validateInterpolationIO(member.span, stage, direction, type, member.interpolation)
                continue
            }
            if case .structure = type.kind {
                throw CompilationMessage("nested structures cannot be used for entry point IO", member.span)
            }
            throw CompilationMessage("missing entry point IO attribute", member.span)
        }
    }
}
