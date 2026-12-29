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

private struct OrderedStringSet {
    var items: [String] = []
    private var membership: Set<ExactString> = []

    var isEmpty: Bool { items.isEmpty }

    func contains(_ s: String) -> Bool {
        membership.contains(ExactString(s))
    }

    @discardableResult
    mutating func insert(_ s: String) -> Bool {
        if membership.insert(ExactString(s)).inserted {
            items.append(s)
            return true
        }
        return false
    }

    mutating func formUnion(_ other: OrderedStringSet) {
        for s in other.items {
            insert(s)
        }
    }

    mutating func removeAll() {
        items.removeAll(keepingCapacity: true)
        membership.removeAll(keepingCapacity: true)
    }
}

private struct RewriteResource: Hashable {
    var group: UInt32
    var binding: UInt64
}

private struct RewriteGlobal {
    var resource: RewriteResource?
    var declaration: ASTVariable
}

private struct UsedGlobals {
    var resources: [UInt32: [UInt64: RewriteGlobal]] = [:]
    var privateGlobals: [RewriteGlobal] = []
    var immediateGlobal: RewriteGlobal? = nil
}

private enum BindingType {
    case undefined
    case buffer
    case texture
    case textureMultisampled
    case textureStorageReadOnly
    case textureStorageReadWrite
    case textureStorageWriteOnly
    case sampler
    case samplerComparison
    case textureExternal

    var name: String {
        switch self {
        case .undefined: "Undefined"
        case .buffer: "Buffer"
        case .texture: "Texture"
        case .textureMultisampled: "TextureMultisampled"
        case .textureStorageReadOnly: "TextureStorageReadOnly"
        case .textureStorageReadWrite: "TextureStorageReadWrite"
        case .textureStorageWriteOnly: "TextureStorageWriteOnly"
        case .sampler: "Sampler"
        case .samplerComparison: "SamplerComparison"
        case .textureExternal: "TextureExternal"
        }
    }
}

final class GlobalVariableRewriter {
    private let shaderModule: SwiftWGSLShaderModule
    private let pipelineLayouts: [String: WGSLPipelineLayout?]
    private var entryPointInformations: [String: EntryPointInformation] = [:]

    private var globals: [ExactString: RewriteGlobal] = [:]
    private var globalsByBinding: [CallGraphResource: ASTVariable] = [:]
    private var groupBindingMap: [UInt32: [(binding: UInt64, name: String)]] = [:]
    private var structTypes: [UInt32: WGSLType] = [:]
    private var defs: Set<ExactString> = []
    private var reads = OrderedStringSet()
    private var lengthParameters: [ObjectIdentifier: OrderedStringSet] = [:]
    private var visitedFunctions: [ObjectIdentifier: OrderedStringSet] = [:]
    private var currentEntryPointInfo: EntryPointInformation = EntryPointInformation()
    private var currentEntryPointName: String = ""
    private var generateLayoutGroupMapping: [UInt32: Int] = [:]
    private var generatedLayout: WGSLPipelineLayout? = nil
    private var entryPointID: UInt32 = 0
    private var packedStructTypes: [ObjectIdentifier: WGSLType] = [:]
    private var stage: ShaderStage = .vertex
    private var bufferLengthMap: [ObjectIdentifier: ASTVariable] = [:]
    private var reverseBufferLengthMap: [ObjectIdentifier: ASTVariable] = [:]
    private var bufferLengthTypeExpr: ASTExpression? = nil
    private var bufferLengthReferenceTypeExpr: ASTExpression? = nil
    private var currentFunction: ASTFunction? = nil
    private var globalsUsingDynamicOffset: [CallGraphResource: UInt32] = [:]
    private var doNotUnpack: Set<ObjectIdentifier> = []
    private var combinedFunctionVariablesSize: UInt64 = 0
    private var isTopLevelExpression: Bool = true
    private var shortCircuitedOperators: [ASTExpression] = []
    private var viewByteLengths: [ObjectIdentifier: ASTExpression] = [:]
    private var viewBoundsExprs: [ObjectIdentifier: ASTExpression] = [:]
    private var packedBufferViewCalls: Set<ObjectIdentifier> = []
    private var currentIndexAccess: ASTExpression? = nil
    private var currentIndexAccessBufferView: ASTExpression? = nil
    private var currentEntryPointFunctions: Set<ObjectIdentifier> = []
    private var currentEntryPointUnsizedMinSizes: [ObjectIdentifier: UInt64] = [:]

    init(shaderModule: SwiftWGSLShaderModule, pipelineLayouts: [String: WGSLPipelineLayout?]) {
        self.shaderModule = shaderModule
        self.pipelineLayouts = pipelineLayouts
    }

    static func rewrite(
        _ shaderModule: SwiftWGSLShaderModule,
        pipelineLayouts: [String: WGSLPipelineLayout?]
    ) -> Result<[String: EntryPointInformation], CompilationMessage> {
        let rewriter = GlobalVariableRewriter(shaderModule: shaderModule, pipelineLayouts: pipelineLayouts)
        do {
            try rewriter.run()
            return .success(rewriter.entryPointInformations)
        } catch let err as CompilationMessage {
            return .failure(err)
        } catch {
            return .failure(CompilationMessage(String(describing: error), .empty))
        }
    }

    private func run() throws {
        shaderModule.clearBufferViewBindings()
        try collectGlobals()
        for ep in shaderModule.callGraph.entrypoints {
            try visitEntryPoint(ep)
            entryPointID += 1
        }
    }

    // MARK: - Helpers

    private static func argumentBufferParameterName(_ group: UInt32) -> ASTIdentifier {
        ASTIdentifier("__ArgumentBuffer_\(group)")
    }

    private func argumentBufferStructName(_ group: UInt32) -> ASTIdentifier {
        ASTIdentifier("__ArgumentBufferT_\(entryPointID)_\(group)")
    }

    private static func dynamicOffsetVariableName() -> ASTIdentifier {
        ASTIdentifier("__DynamicOffsets")
    }

    private func bufferLengthType() -> ASTExpression {
        if let existing = bufferLengthTypeExpr { return existing }
        let e = ASTExpression(span: .empty, kind: .identifier(ASTIdentifier("u32")))
        e.inferredType = shaderModule.types.u32Type
        bufferLengthTypeExpr = e
        return e
    }

    private func bufferLengthReferenceType() -> ASTExpression {
        if let existing = bufferLengthReferenceTypeExpr { return existing }
        let e = ASTExpression(span: .empty, kind: .referenceType(bufferLengthType()))
        e.inferredType = shaderModule.types.referenceType(addressSpace: .handle, element: shaderModule.types.u32Type, accessMode: .read)
        bufferLengthReferenceTypeExpr = e
        return e
    }

    private static func isPackedPointerType(space: AddressSpace, element: WGSLType, usesBufferView: Bool) -> Bool {
        space == .storage
            || space == .uniform
            || space == .immediate
            || (space == .workgroup && (element.containsRuntimeArray || (usesBufferView && element.isHostShareable)))
    }

    private static func findRootBufferViewCall(_ expr: ASTExpression) -> ASTExpression? {
        var current = expr
        while true {
            switch current.kind {
            case .identity(let e): current = e
            case .unary(let e, _): current = e
            case .pointerDereference(let t): current = t
            case .fieldAccess(let base, _, _): current = base
            case .indexAccess(let base, _): current = base
            default:
                if case .call(let data) = current.kind, data.isBufferViewCall {
                    return current
                }
                return nil
            }
        }
    }

    private static func isPackedPointerExpression(_ expr: ASTExpression, usesBufferView: Bool) -> Bool {
        if findRootBufferViewCall(expr) != nil { return true }
        if let t = expr.inferredType, case .pointer(let space, _, let elem) = t.kind {
            return isPackedPointerType(space: space, element: elem, usesBufferView: usesBufferView)
        }
        return false
    }

    private func addOverrideValidation(_ validator: @escaping OverrideValidator) {
        if shortCircuitedOperators.isEmpty {
            shaderModule.overrideValidations.append(validator)
            return
        }
        let ops = shortCircuitedOperators
        shaderModule.overrideValidations.append { module, overrideValues in
            for opExpr in ops {
                if case .binary(let lhs, _, let op) = opExpr.kind,
                    let val = evaluateExpression(module, lhs, overrideValues: overrideValues),
                    case .bool(let b) = val,
                    b == (op == .shortCircuitOr)
                {
                    return nil
                }
            }
            return validator(module, overrideValues)
        }
    }

    // MARK: - Collect Globals & Packing

    private func collectGlobals() throws {
        var bufferLengths: [(variable: ASTVariable, group: UInt32, binding: UInt32)] = []
        let initialCount = shaderModule.declarations.count

        for i in 0..<initialCount {
            guard case .variable(let globalVar) = shaderModule.declarations[i] else { continue }
            if globalVar.flavor == .var && globalVar.referenceType == nil,
                let space = globalVar.addressSpace,
                let access = globalVar.accessMode,
                let st = globalVar.storeType
            {
                let baseTypeExpr = globalVar.typeName ?? ASTExpression(span: .empty, kind: .identifier(ASTIdentifier("")))
                let refExpr = ASTExpression(span: baseTypeExpr.span, kind: .referenceType(baseTypeExpr))
                refExpr.inferredType = shaderModule.types.referenceType(addressSpace: space, element: st, accessMode: access)
                globalVar.referenceType = refExpr
            }
            var resource: RewriteResource? = nil
            if let group = globalVar.group, let binding = globalVar.binding {
                let maxBuffers = shaderModule.configuration.buffersForStage(stage)
                if group >= maxBuffers {
                    throw CompilationMessage(
                        "global has buffer index \(group) which exceeds the max allowed buffer index \(maxBuffers) for this stage",
                        .empty
                    )
                }
                resource = RewriteResource(group: group, binding: UInt64(binding))
            }

            globals[globalVar.name.exact] = RewriteGlobal(resource: resource, declaration: globalVar)

            if let st = globalVar.storeType, case .buffer = st.kind {
                shaderModule.usesBufferView = true
            }

            if let res = resource, let binding = globalVar.binding {
                globalsByBinding[CallGraphResource(group: res.group, binding: binding)] = globalVar
                groupBindingMap[res.group, default: []].append((binding: res.binding, name: globalVar.name.id))
                packResource(globalVar)
                bufferLengths.append((variable: globalVar, group: res.group, binding: binding))
            } else if globalVar.addressSpace == .immediate
                || (shaderModule.usesBufferView && globalVar.addressSpace == .workgroup && globalVar.storeType?.isHostShareable == true
                    && {
                        if let st = globalVar.storeType, case .buffer = st.kind { return false }
                        return true
                    }())
            {
                packResource(globalVar)
            }
        }

        for key in groupBindingMap.keys {
            groupBindingMap[key]?.sort { $0.binding < $1.binding }
        }

        bufferLengths.sort { ($0.group, $0.binding) < ($1.group, $1.binding) }

        for entry in bufferLengths {
            let name = "__\(entry.variable.name.id)_ArrayLength"
            let lengthVar = ASTVariable(span: .empty, flavor: .var, name: ASTIdentifier(name), typeName: bufferLengthType())
            lengthVar.referenceType = bufferLengthReferenceType()
            let nextBinding: UInt64 = (groupBindingMap[entry.group]?.last?.binding ?? 0) + 1
            groupBindingMap[entry.group, default: []].append((binding: nextBinding, name: name))
            globals[ExactString(name)] = RewriteGlobal(
                resource: RewriteResource(group: entry.group, binding: nextBinding),
                declaration: lengthVar
            )
            bufferLengthMap[ObjectIdentifier(entry.variable)] = lengthVar
            reverseBufferLengthMap[ObjectIdentifier(lengthVar)] = entry.variable
        }
    }

    private func packResource(_ global: ASTVariable) {
        guard let typeName = global.typeName, let resolvedType = typeName.inferredType else { return }
        switch resolvedType.kind {
        case .array:
            packArrayResource(global, typeName, resolvedType)
        case .structure(let s, _):
            packStructResource(global, typeName, resolvedType, s)
        case .matrix(_, _, let rows):
            if rows == 3 {
                shaderModule.usesPackedVec3 = true
                shaderModule.usesPackVector = true
                shaderModule.usesUnpackVector = true
                global.role = .packedResource
            }
        case .vector(_, let size):
            if (global.addressSpace == .immediate || global.addressSpace == .workgroup) && size == 3 {
                shaderModule.usesPackedVec3 = true
                shaderModule.usesPackVector = true
                shaderModule.usesUnpackVector = true
                global.role = .packedResource
            }
        default:
            break
        }
    }

    private func packStructResource(
        _ global: ASTVariable,
        _ typeName: ASTExpression,
        _ structType: WGSLType,
        _ structure: ASTStructure
    ) {
        guard let packedStructType = packStructType(structType, structure),
            case .structure(let packedStruct, _) = packedStructType.kind
        else { return }

        typeName.kind = .identifier(ASTIdentifier(packedStruct.name.id))
        typeName.inferredType = packedStructType
        updateReference(global, typeName, packedStructType)
        global.role = .packedResource
    }

    private func packArrayResource(_ global: ASTVariable, _ typeName: ASTExpression, _ arrayType: WGSLType) {
        guard let packedArrayType = packArrayType(arrayType),
            case .array(let packedElemType, _) = packedArrayType.kind
        else { return }

        let packedElemExpr = ASTExpression(span: .empty, kind: .identifier(ASTIdentifier("__PackedArray")))
        packedElemExpr.inferredType = packedElemType

        let existingCount: ASTExpression? = if case .arrayType(_, let cnt) = typeName.kind { cnt } else { nil }
        typeName.kind = .arrayType(elementType: packedElemExpr, elementCount: existingCount)
        typeName.inferredType = packedArrayType
        updateReference(global, typeName, packedArrayType)
        global.role = .packedResource
    }

    private func updateReference(_ global: ASTVariable, _ packedTypeExpr: ASTExpression, _ packedType: WGSLType) {
        guard let refExpr = global.referenceType,
            let refType = refExpr.inferredType,
            case .reference(let space, let access, _, _) = refType.kind
        else { return }
        refExpr.kind = .referenceType(packedTypeExpr)
        refExpr.inferredType = shaderModule.types.referenceType(
            addressSpace: space,
            element: packedType,
            accessMode: access
        )
    }

    @discardableResult
    private func packType(_ type: WGSLType) -> WGSLType? {
        switch type.kind {
        case .structure(let s, _):
            return packStructType(type, s)
        case .array:
            return packArrayType(type)
        case .vector(_, let size) where size == 3:
            shaderModule.usesPackedVec3 = true
            return type
        case .matrix(_, _, let rows) where rows == 3:
            shaderModule.usesPackedVec3 = true
            shaderModule.usesPackVector = true
            shaderModule.usesUnpackVector = true
            return type
        default:
            return nil
        }
    }

    private func packStructType(_ structType: WGSLType, _ structure: ASTStructure) -> WGSLType? {
        let key = ObjectIdentifier(structType)
        if structure.role == .userDefinedResource {
            return packedStructTypes[key]
        }

        var packedAnyMember = false
        for member in structure.members {
            if let mt = member.type.inferredType, packType(mt) != nil {
                packedAnyMember = true
            }
        }
        if !packedAnyMember && !structure.hasSizeOrAlignmentAttributes {
            return nil
        }

        assert(structure.role == .userDefined)
        structure.role = .userDefinedResource

        let packedName = "__\(structure.name.id)_Packed"
        let packedStruct = ASTStructure(
            span: .empty,
            name: ASTIdentifier(packedName),
            members: structure.members,
            role: .packedResource,
            original: structure
        )
        shaderModule.declarations.append(.structure(packedStruct))
        let packedType = shaderModule.types.structType(structure: packedStruct)
        packedStruct.inferredType = packedType
        packedStructTypes[key] = packedType
        return packedType
    }

    private func packArrayType(_ arrayType: WGSLType) -> WGSLType? {
        guard case .array(let elem, let size) = arrayType.kind else { return nil }
        guard let packedElem = packType(elem) else { return nil }
        shaderModule.usesUnpackArray = true
        shaderModule.usesPackArray = true
        return shaderModule.types.arrayType(element: packedElem, size: size)
    }

    // MARK: - Entry Point & Function Traversal

    private func addTransitiveCalleesToCurrentEntryPoint(_ fn: ASTFunction) {
        if !currentEntryPointFunctions.insert(ObjectIdentifier(fn)).inserted { return }
        for callee in shaderModule.callGraph.callees(for: fn) {
            addTransitiveCalleesToCurrentEntryPoint(callee.target)
        }
    }

    private func visitEntryPoint(_ entryPoint: CallGraphEntryPoint) throws {
        guard let layoutOpt = pipelineLayouts[entryPoint.originalName] else {
            return
        }

        reads.removeAll()
        structTypes.removeAll()
        globalsUsingDynamicOffset.removeAll()
        generateLayoutGroupMapping.removeAll()
        currentEntryPointFunctions.removeAll()
        currentEntryPointUnsizedMinSizes.removeAll()
        currentEntryPointFunctions.insert(ObjectIdentifier(entryPoint.function))

        stage = entryPoint.stage
        currentEntryPointName = entryPoint.originalName
        currentEntryPointInfo = EntryPointInformation()
        currentEntryPointInfo.originalName = entryPoint.originalName
        currentEntryPointInfo.mangledName = entryPoint.function.name.id

        switch stage {
        case .compute:
            currentEntryPointInfo.usesWorkgroupIndex = entryPoint.usesWorkgroupIndex
            currentEntryPointInfo.usesGlobalInvocationIndex = entryPoint.usesGlobalInvocationIndex
            for attr in entryPoint.function.attributes {
                if case .workgroupSize(let x, let y, let z) = attr.kind {
                    let xId = shaderModule.registerWorkgroupSizeExpression(x)
                    let yId = y.map { shaderModule.registerWorkgroupSizeExpression($0) } ?? 0
                    let zId = z.map { shaderModule.registerWorkgroupSizeExpression($0) } ?? 0
                    currentEntryPointInfo.typedEntryPoint = .compute(widthExprId: xId, heightExprId: yId, depthExprId: zId)
                    break
                }
            }
        case .vertex:
            currentEntryPointInfo.typedEntryPoint = .vertex(invariantIsPresent: false)
            if entryPoint.function.returnTypeInvariant {
                currentEntryPointInfo.usesInvariant = true
            } else if let retType = entryPoint.function.returnType?.inferredType, case .structure(let s, _) = retType.kind {
                if s.members.contains(where: \.invariant) {
                    currentEntryPointInfo.usesInvariant = true
                }
            }
        case .fragment:
            currentEntryPointInfo.typedEntryPoint = .fragment
        }

        if let explicitLayout = layoutOpt {
            generatedLayout = nil
            collectDynamicOffsetGlobals(explicitLayout)
        } else {
            let layout = WGSLPipelineLayout()
            currentEntryPointInfo.defaultLayout = layout
            generatedLayout = layout
        }

        try visitFunction(entryPoint.function)

        let minBufferSize: Int64 = shaderModule.enabledExtensions.contains(.f16) ? 2 : 4
        for fnID in currentEntryPointFunctions {
            if let minSizes = shaderModule.unsizedBufferMinSizes[fnID] {
                for (varID, minBytes) in minSizes {
                    currentEntryPointUnsizedMinSizes[varID] = max(currentEntryPointUnsizedMinSizes[varID] ?? 0, minBytes)
                }
            }
            if let resolvedChecks = shaderModule.resolvedBufferViewChecks[fnID] {
                shaderModule.overrideValidations.append { module, overrideValues in
                    for resolved in resolvedChecks {
                        var bufSize: UInt64? = nil
                        if let fixed = resolved.fixedBufferSize {
                            bufSize = UInt64(fixed)
                        } else if let overrideExpr = resolved.overrideBufferSizeExpr {
                            guard let evalBuf = evaluateExpression(module, overrideExpr, overrideValues: overrideValues) else {
                                return CompilationMessage("Failed to evaluate buffer size override", resolved.check.span)
                            }
                            let rawBuf = evalBuf.integerValue
                            if rawBuf < minBufferSize || rawBuf > Int64(UInt32.max) {
                                return CompilationMessage("Override buffer size out of range", resolved.check.span)
                            }
                            bufSize = UInt64(rawBuf)
                        }

                        let check = resolved.check
                        let evalOffset = check.offsetExpr.flatMap {
                            evaluateExpression(module, $0, overrideValues: overrideValues)?.integerValue
                        }
                        let evalSize = (check.isArrayView ? check.sizeExpr : nil)
                            .flatMap { evaluateExpression(module, $0, overrideValues: overrideValues)?.integerValue }
                        if let err = SwiftWGSLShaderModule.validateBufferViewBounds(
                            check,
                            bufferSize: bufSize,
                            rawOffset: evalOffset,
                            rawSize: evalSize
                        ) {
                            return err
                        }
                    }
                    return nil
                }
            }
        }

        if reads.isEmpty {
            insertDynamicOffsetsBufferIfNeeded(entryPoint.function)
            entryPointInformations[entryPoint.originalName] = currentEntryPointInfo
            return
        }

        let usedGlobals: UsedGlobals
        do {
            usedGlobals = try determineUsedGlobals(entryPoint)
        } catch {
            insertDynamicOffsetsBufferIfNeeded(entryPoint.function)
            throw error
        }

        if let explicitLayout = layoutOpt {
            if let err = errorValidatingTextureSamplerPairs(entryPoint, explicitLayout) {
                insertDynamicOffsetsBufferIfNeeded(entryPoint.function)
                throw err
            }
        }

        let groups: [UInt32]
        do {
            if let explicitLayout = layoutOpt {
                groups = try insertStructs(layout: explicitLayout, usedResources: usedGlobals.resources)
            } else {
                groups = insertStructsDefaultLayout(usedResources: usedGlobals.resources)
            }
        } catch {
            insertDynamicOffsetsBufferIfNeeded(entryPoint.function)
            throw error
        }

        insertParameters(entryPoint.function, groups: groups, immediateGlobal: usedGlobals.immediateGlobal)
        insertMaterializations(entryPoint.function, usedResources: usedGlobals.resources)
        insertLocalDefinitions(entryPoint.function, usedPrivateGlobals: usedGlobals.privateGlobals)
        validateUsedGlobals(usedGlobals)

        for global in usedGlobals.privateGlobals where global.declaration.addressSpace == .workgroup {
            let sz = UInt64(global.declaration.storeType?.size() ?? 0)
            currentEntryPointInfo.sizeForWorkgroupVariables += roundUpToMultipleOf(16, sz)
        }

        entryPointInformations[entryPoint.originalName] = currentEntryPointInfo
    }

    private func visitCallee(_ callee: CallGraphCallee) throws {
        func updateCallee() {
            for readName in reads.items {
                guard let global = globals[ExactString(readName)] else {
                    preconditionFailure("Expected global '\(readName)' in globals map")
                }
                let typeExpr: ASTExpression
                if global.declaration.flavor == .var {
                    guard let refType = global.declaration.referenceType else {
                        preconditionFailure("Expected referenceType on var global '\(readName)'")
                    }
                    typeExpr = refType
                } else if let tn = global.declaration.typeName {
                    typeExpr = tn
                } else {
                    guard let st = global.declaration.storeType else {
                        preconditionFailure("Expected storeType on global '\(readName)'")
                    }
                    let te = ASTExpression(span: .empty, kind: .identifier(ASTIdentifier(st.description)))
                    te.inferredType = st
                    typeExpr = te
                }
                let role: ASTParameterRole = global.declaration.role == .packedResource ? .packedResource : .userDefined
                callee.target.parameters.append(
                    ASTParameter(span: .empty, name: ASTIdentifier(readName), typeName: typeExpr, attributes: [], role: role)
                )
            }

            if let lenParams = lengthParameters[ObjectIdentifier(callee.target)], !lenParams.isEmpty {
                let lengthType = ASTExpression(span: .empty, kind: .identifier(ASTIdentifier("u32")))
                lengthType.inferredType = shaderModule.types.u32Type
                for length in lenParams.items {
                    let lengthName = "__\(length)_ArrayLength"
                    if reads.contains(lengthName) { continue }
                    callee.target.parameters.append(
                        ASTParameter(
                            span: .empty,
                            name: ASTIdentifier(lengthName),
                            typeName: lengthType,
                            attributes: [],
                            role: .userDefined
                        )
                    )
                }
            }
        }

        func updateCallSites() throws {
            for readName in reads.items {
                guard let global = globals[ExactString(readName)] else {
                    preconditionFailure("Expected global '\(readName)' in globals map")
                }
                for (_, callExpr) in callee.callSites {
                    guard case .call(let callData) = callExpr.kind else { preconditionFailure() }
                    let gExpr = ASTExpression(span: .empty, kind: .identifier(ASTIdentifier(readName)))
                    gExpr.inferredType = global.declaration.storeType
                    callData.arguments.append(gExpr)
                    doNotUnpack.insert(ObjectIdentifier(gExpr))
                }
            }

            if let lenParams = lengthParameters[ObjectIdentifier(callee.target)], !lenParams.isEmpty {
                for lengthParam in lenParams.items {
                    let lengthName = "__\(lengthParam)_ArrayLength"
                    if reads.contains(lengthName) { continue }

                    var index = 0
                    for p in callee.target.parameters {
                        if p.name.id == lengthParam { break }
                        index += 1
                    }
                    for (caller, callExpr) in callee.callSites {
                        guard case .call(let callData) = callExpr.kind else { preconditionFailure() }
                        let arg = callData.arguments[index]
                        let lhs = try computePointerRemainingByteLength(
                            arg,
                            callerFunction: caller,
                            enclosingCall: callExpr,
                            enclosingCallArgIndex: UInt32(index)
                        )
                        callData.arguments.append(lhs)
                    }
                }
            }
        }

        let targetID = ObjectIdentifier(callee.target)
        currentEntryPointFunctions.insert(targetID)
        if let cachedReads = visitedFunctions[targetID] {
            for nested in shaderModule.callGraph.callees(for: callee.target) {
                addTransitiveCalleesToCurrentEntryPoint(nested.target)
            }
            reads = cachedReads
            try updateCallSites()
            return
        }

        try visitFunction(callee.target)
        updateCallee()
        try updateCallSites()
        visitedFunctions[targetID] = reads
    }

    private func visitFunction(_ function: ASTFunction) throws {
        var accumulatedReads = OrderedStringSet()
        for callee in shaderModule.callGraph.callees(for: function) {
            try visitCallee(callee)
            accumulatedReads.formUnion(reads)
        }
        reads = accumulatedReads
        defs.removeAll(keepingCapacity: true)
        combinedFunctionVariablesSize = 0

        defs.insert(function.name.exact)
        let savedFn = currentFunction
        currentFunction = function
        defer { currentFunction = savedFn }

        for attr in function.attributes {
            try visitAttribute(attr)
        }
        for param in function.parameters {
            try visitParameter(param)
        }
        if let ret = function.returnType {
            try visitTypeExpr(ret)
        }
        try visitCompound(function.body)

        let maxCombinedFunctionVariablesSize: UInt64 = 32768
        if combinedFunctionVariablesSize > maxCombinedFunctionVariablesSize {
            throw CompilationMessage(
                "The combined byte size of all variables in this function exceeds \(maxCombinedFunctionVariablesSize) bytes",
                function.span
            )
        }
    }

    private func visitAttribute(_ attr: ASTAttribute) throws {
        switch attr.kind {
        case .workgroupSize(let x, let y, let z):
            _ = try pack(.unpacked, x)
            if let y { _ = try pack(.unpacked, y) }
            if let z { _ = try pack(.unpacked, z) }
        case .align(let e), .binding(let e), .blendSrc(let e), .group(let e), .id(let e), .location(let e), .size(let e):
            _ = try pack(.unpacked, e)
        default:
            break
        }
    }

    private func visitParameter(_ parameter: ASTParameter) throws {
        defs.insert(parameter.name.exact)
        try visitTypeExpr(parameter.typeName)
        if let paramType = parameter.typeName.inferredType {
            if case .pointer(let space, _, let elem) = paramType.kind {
                if case .buffer = elem.kind {
                    shaderModule.usesBufferView = true
                } else if Self.isPackedPointerType(space: space, element: elem, usesBufferView: shaderModule.usesBufferView) {
                    packType(elem)
                    if case .vector(_, let size) = elem.kind, size == 3 {
                        shaderModule.usesPackedVec3 = true
                        shaderModule.usesPackVector = true
                        shaderModule.usesUnpackVector = true
                    }
                }
            }
            try recordTypeReads(paramType)
        }
    }

    private func visitTypeExpr(_ expr: ASTExpression) throws {
        switch expr.kind {
        case .arrayType(let elem, let cnt):
            if let elem { try visitTypeExpr(elem) }
            if let cnt { _ = try pack(.unpacked, cnt) }
        case .elaboratedType(_, let args):
            for arg in args { try visitTypeExpr(arg) }
        case .referenceType(let e):
            try visitTypeExpr(e)
        default:
            _ = try pack(.unpacked, expr)
        }
    }

    private func visitCompound(_ data: ASTCompoundStatementData) throws {
        for stmt in data.statements {
            try visitStatement(stmt)
        }
    }

    private func visitStatement(_ stmt: ASTStatement) throws {
        switch stmt.kind {
        case .assignment(let lhs, let rhs):
            var lhsPacking = try pack(.either, lhs)
            assert(lhsPacking != .either)
            if lhsPacking == .packedVec3 {
                var lhsType = lhs.inferredType
                if let t = lhsType, case .reference(_, _, let elem, _) = t.kind { lhsType = elem }
                if let t = lhsType, case .vector = t.kind {
                    lhsPacking = .either
                }
            }
            _ = try pack(lhsPacking, rhs)

        case .compoundAssignment(let lhs, let rhs, _):
            let lhsPacking = try pack(.unpacked, lhs)
            _ = try pack(lhsPacking, rhs)

        case .variable(let v):
            defs.insert(v.name.exact)
            if v.flavor == .var, let st = v.storeType {
                combinedFunctionVariablesSize += UInt64(st.size())
            }
            if let tn = v.typeName { try visitTypeExpr(tn) }
            if let initExpr = v.initializer {
                _ = try pack(.unpacked, initExpr)
            }
            try recordTypeReads(v.storeType)

        case .phonyAssignment(let rhs):
            _ = try pack(.either, rhs)

        case .call(let expr):
            _ = try pack(.unpacked, expr)

        case .compound(let data):
            try visitCompound(data)

        case .decrementIncrement(let expr, _):
            _ = try pack(.unpacked, expr)

        case .for(let data):
            if let i = data.initializer { try visitStatement(i) }
            if let t = data.test { _ = try pack(.unpacked, t) }
            if let u = data.update { try visitStatement(u) }
            try visitCompound(data.body)

        case .if(let test, let trueBody, let falseBody, _):
            _ = try pack(.unpacked, test)
            try visitCompound(trueBody)
            if let falseBody { try visitStatement(falseBody) }

        case .loop(let data):
            for s in data.body { try visitStatement(s) }
            if let cont = data.continuing {
                for s in cont.body { try visitStatement(s) }
                if let bif = cont.breakIf { _ = try pack(.unpacked, bif) }
            }

        case .return(let expr):
            if let expr { _ = try pack(.unpacked, expr) }

        case .switch(let data):
            _ = try pack(.unpacked, data.value)
            for clause in data.clauses {
                for sel in clause.selectors { _ = try pack(.unpacked, sel) }
                try visitCompound(clause.body)
            }
            for sel in data.defaultClause.selectors { _ = try pack(.unpacked, sel) }
            try visitCompound(data.defaultClause.body)

        case .while(_, let test, let body):
            _ = try pack(.unpacked, test)
            try visitCompound(body)

        case .break, .continue, .discard, .constAssert:
            break
        }
    }

    // MARK: - Packing Expressions

    @discardableResult
    private func pack(_ expectedPacking: Packing, _ expression: ASTExpression) throws -> Packing {
        if !isTopLevelExpression && expression.isLiteral {
            return .unpacked
        }
        if shaderModule.isPureConstant(expression) {
            if expectedPacking.contains(.unpacked) {
                return .unpacked
            }
        }
        if isTopLevelExpression && (expression.evaluation ?? .runtime) == .override {
            addOverrideValidation { module, overrideValues in
                do {
                    _ = try ensureOverrideValue(module, expression, overrideValues: overrideValues)
                    return nil
                } catch let err as CompilationMessage {
                    return err
                } catch {
                    return CompilationMessage(String(describing: error), expression.span)
                }
            }
        }

        let savedTopLevel = isTopLevelExpression
        isTopLevelExpression = false
        defer { isTopLevelExpression = savedTopLevel }

        if !doNotUnpack.isEmpty && doNotUnpack.contains(ObjectIdentifier(expression)) {
            return expectedPacking
        }

        let packing: Packing
        if shaderModule.isPureConstant(expression) {
            packing = .unpacked
        } else {
            switch expression.kind {
            case .identifier(let ident):
                packing = try getPackingIdentifier(expression, ident)
            case .fieldAccess:
                packing = try getPackingFieldAccess(expression)
            case .indexAccess:
                packing = try getPackingIndexAccess(expression)
            case .binary:
                packing = try getPackingBinary(expression)
            case .unary:
                packing = try getPackingUnary(expression)
            case .call:
                packing = try getPackingCall(expression)
            case .identity(let inner):
                packing = try pack(.either, inner)
            case .pointerDereference(let target):
                _ = try pack(.unpacked, target)
                return .unpacked
            case .arrayType(let elem, let cnt):
                if let elem { _ = try pack(.unpacked, elem) }
                if let cnt { _ = try pack(.unpacked, cnt) }
                return .unpacked
            case .elaboratedType(_, let args):
                for arg in args { _ = try pack(.unpacked, arg) }
                return .unpacked
            case .referenceType(let inner):
                _ = try pack(.unpacked, inner)
                return .unpacked
            default:
                return .unpacked
            }
        }

        if !expectedPacking.intersection(packing).isEmpty {
            return packing
        }

        guard var type = expression.inferredType else {
            preconditionFailure("Expected inferredType on expression during packing")
        }
        if case .reference(_, _, let elem, _) = type.kind {
            type = elem
        }
        let operation: String
        switch type.kind {
        case .structure:
            if !type.isConstructible { return packing }
            operation = packing.contains(.packed) ? "__unpack" : "__pack"
        case .array:
            if packing.contains(.packed) {
                operation = "__unpack"
                shaderModule.usesUnpackArray = true
            } else {
                operation = "__pack"
                shaderModule.usesPackArray = true
            }
        default:
            if packing.contains(.packed) {
                operation = "__unpack"
                shaderModule.usesUnpackVector = true
            } else {
                operation = "__pack"
                shaderModule.usesPackVector = true
            }
        }

        let copiedArg = ASTExpression(span: expression.span, kind: expression.kind)
        copiedArg.inferredType = expression.inferredType
        copiedArg.evaluation = expression.evaluation
        copiedArg.constantValue = expression.constantValue

        if case .indexAccess = copiedArg.kind {
            shaderModule.moveBoundBufferViewForIndexAccess(from: expression, to: copiedArg)
        } else if case .call = copiedArg.kind {
            shaderModule.moveBoundBufferViewsForCall(from: expression, to: copiedArg)
        }
        shaderModule.moveBufferViewBoundsSizeExpr(from: expression, to: copiedArg)

        let callee = ASTExpression(span: .empty, kind: .identifier(ASTIdentifier(operation)))
        callee.inferredType = shaderModule.types.u32Type
        let callData = ASTCallExpressionData(target: callee, arguments: [copiedArg])
        callData.resolvedTarget = operation
        expression.kind = .call(callData)
        expression.span = .empty
        expression.inferredType = copiedArg.inferredType
        expression.constantValue = nil
        expression.evaluation = nil

        return Packing(rawValue: Packing.either.rawValue ^ packing.rawValue)
    }

    private func getPackingIdentifier(_ expr: ASTExpression, _ ident: ASTIdentifier) throws -> Packing {
        if let global = try readVariable(ident) {
            if global.resource != nil || global.declaration.role == .packedResource {
                return expr.inferredType?.packing() ?? .unpacked
            }
        }
        return .unpacked
    }

    private func getPackingFieldAccess(_ expression: ASTExpression) throws -> Packing {
        guard case .fieldAccess(let base, let fieldName, let origFieldName) = expression.kind else { preconditionFailure() }
        guard var baseType = base.inferredType else {
            return .unpacked
        }

        if case .reference(_, _, let elem, _) = baseType.kind {
            baseType = elem
        }
        var isPointer = false
        if case .pointer(_, _, let elem) = baseType.kind {
            isPointer = true
            baseType = elem
        }

        if case .vector = baseType.kind {
            var exprType = expression.inferredType
            if let t = exprType, case .reference(_, _, let elem, _) = t.kind {
                exprType = elem
            }
            if let t = exprType, case .vector = t.kind {
                var targetBase = base
                if isPointer {
                    let deref = ASTExpression(span: base.span, kind: .unary(expr: base, op: .dereference))
                    deref.inferredType = baseType
                    expression.kind = .fieldAccess(base: deref, fieldName: fieldName, originalFieldName: origFieldName)
                    targetBase = deref
                }
                _ = try pack(.unpacked, targetBase)
            } else {
                _ = try pack(.either, base)
            }
            return .unpacked
        }

        let basePacking = try pack(.either, base)
        if !Self.isPackedPointerExpression(base, usesBufferView: shaderModule.usesBufferView) && basePacking.contains(.unpacked) {
            return .unpacked
        }

        guard case .structure(_, let fields) = baseType.kind, let fieldType = fields[origFieldName.exact] else {
            preconditionFailure("Expected struct field in getPackingFieldAccess")
        }
        return fieldType.packing()
    }

    private func getPackingIndexAccess(_ expression: ASTExpression) throws -> Packing {
        guard case .indexAccess(let base, let index) = expression.kind else { preconditionFailure() }
        let basePacking = try pack(.either, base)
        do {
            let savedAccess = currentIndexAccess
            let savedBV = currentIndexAccessBufferView
            currentIndexAccess = expression
            currentIndexAccessBufferView = Self.findRootBufferViewCall(base)
            defer {
                currentIndexAccess = savedAccess
                currentIndexAccessBufferView = savedBV
            }
            _ = try pack(.unpacked, index)
        }

        if !Self.isPackedPointerExpression(base, usesBufferView: shaderModule.usesBufferView) && basePacking.contains(.unpacked) {
            return .unpacked
        }

        guard var baseType = base.inferredType else {
            preconditionFailure("Expected inferredType for indexed base")
        }
        if case .reference(_, _, let elem, _) = baseType.kind { baseType = elem }
        if case .pointer(_, _, let elem) = baseType.kind { baseType = elem }
        switch baseType.kind {
        case .vector:
            return .unpacked
        case .matrix(_, _, let rows):
            return rows == 3 ? .packedVec3 : .unpacked
        case .array(let elem, _):
            return elem.packing()
        default:
            preconditionFailure("Unexpected indexed base type")
        }
    }

    private func getPackingBinary(_ expression: ASTExpression) throws -> Packing {
        guard case .binary(let lhs, let rhs, let op) = expression.kind else { preconditionFailure() }
        _ = try pack(.unpacked, lhs)

        if op == .shortCircuitAnd || op == .shortCircuitOr {
            let leftEval = lhs.evaluation ?? .runtime
            if leftEval < .runtime {
                shortCircuitedOperators.append(expression)
                defer { shortCircuitedOperators.removeLast() }
                _ = try pack(.unpacked, rhs)
                return .unpacked
            }
        }

        _ = try pack(.unpacked, rhs)

        let leftEval = lhs.evaluation ?? .runtime
        let rightEval = rhs.evaluation ?? .runtime
        if leftEval == .override || rightEval == .override,
            let validate = wgslBinaryValidationFunctions[Int(op.rawValue)]
        {
            let span = expression.span
            addOverrideValidation { module, overrideValues in
                let lv = evaluateExpression(module, lhs, overrideValues: overrideValues)
                let rv = evaluateExpression(module, rhs, overrideValues: overrideValues)
                guard let lhsType = lhs.inferredType, let rhsType = rhs.inferredType else {
                    preconditionFailure("Expected inferredType on binary operands")
                }
                if let err = validate([lv, rv], [lhsType, rhsType]) {
                    return CompilationMessage(err, span)
                }
                return nil
            }
        }

        return .unpacked
    }

    private func getPackingUnary(_ expression: ASTExpression) throws -> Packing {
        guard case .unary(let inner, let op) = expression.kind else { preconditionFailure() }
        if op == .addressOf {
            _ = try pack(.either, inner)
            return .either
        }
        if op == .dereference {
            _ = try pack(.either, inner)
            if let t = inner.inferredType, case .pointer(let space, _, let elem) = t.kind,
                Self.isPackedPointerType(space: space, element: elem, usesBufferView: shaderModule.usesBufferView)
            {
                return expression.inferredType?.packing() ?? .unpacked
            }
            if Self.findRootBufferViewCall(inner) != nil {
                return expression.inferredType?.packing() ?? .unpacked
            }
            return .unpacked
        }
        return try pack(.unpacked, inner)
    }

    private func getPackingCall(_ callExpr: ASTExpression) throws -> Packing {
        guard case .call(let callData) = callExpr.kind else { preconditionFailure() }

        if callData.isBufferViewCall {
            _ = try rewriteBufferViewCall(callExpr, callData, callerFunction: currentFunction)
            return .either
        }

        if let boundBV = shaderModule.bufferViewBoundsSizeExprs[ObjectIdentifier(callExpr)] {
            assert(packedBufferViewCalls.contains(ObjectIdentifier(boundBV)))
            return .unpacked
        }

        if case .identifier(let targetIdent) = callData.target.kind {
            let name = targetIdent.id
            if name == "__unpack" { return .unpacked }
            if name == "__pack" { return callExpr.inferredType?.packing() ?? .unpacked }
            if name == "bufferLength" {
                let lenExpr = try computeBufferByteLength(callData.arguments[0], callerFunction: currentFunction)
                callExpr.kind = .identity(lenExpr)
                callExpr.inferredType = lenExpr.inferredType
                callExpr.constantValue = nil
                return .unpacked
            }
            if name == "arrayLength" {
                let arrayPointer = callData.arguments[0]
                let lhs = try computePointerRemainingByteLength(arrayPointer, callerFunction: currentFunction)
                guard let pointerType = arrayPointer.inferredType,
                    case .pointer(_, _, let arrayType) = pointerType.kind,
                    case .array(let elemType, _) = arrayType.kind
                else { preconditionFailure() }
                let (stride, overflow) = roundUpToMultipleOfUInt32(elemType.alignment(), elemType.size())
                if overflow || stride == 0 {
                    throw CompilationMessage("arrayLength element stride overflows u32", callExpr.span)
                }
                let strideExpr = ASTExpression(span: .empty, kind: .unsigned32Literal(stride))
                strideExpr.inferredType = shaderModule.types.u32Type
                shaderModule.usesDivision = true
                callExpr.kind = .binary(lhs: lhs, rhs: strideExpr, op: .divide)
                callExpr.inferredType = shaderModule.types.u32Type
                callExpr.evaluation = nil
                callExpr.constantValue = nil
                return .unpacked
            }
            if name == "workgroupUniformLoad" {
                let arg = callData.arguments[0]
                _ = try pack(.either, arg)
                if let t = arg.inferredType, case .pointer(let space, _, let elem) = t.kind,
                    Self.isPackedPointerType(space: space, element: elem, usesBufferView: shaderModule.usesBufferView)
                {
                    return callExpr.inferredType?.packing() ?? .unpacked
                }
                return .unpacked
            }
        }

        for arg in callData.arguments {
            _ = try pack(.unpacked, arg)
        }

        if let validate = callData.validationFunction {
            let span = callExpr.span
            let args = callData.arguments
            addOverrideValidation { module, overrideValues in
                let valArgs = args.map { evaluateExpression(module, $0, overrideValues: overrideValues) }
                var paramTypes: [WGSLType] = []
                paramTypes.reserveCapacity(args.count)
                for arg in args {
                    guard let argType = arg.inferredType else {
                        preconditionFailure("Expected inferredType on call argument")
                    }
                    paramTypes.append(argType)
                }
                if let err = validate(valArgs, paramTypes) {
                    return CompilationMessage(err, span)
                }
                return nil
            }
        }

        return .unpacked
    }

    // MARK: - Buffer View & Array Length Computation

    private func computeBufferByteLength(_ ptrExpr: ASTExpression, callerFunction: ASTFunction?) throws -> ASTExpression {
        shaderModule.usesBufferView = true
        var current = ptrExpr
        while case .identity(let inner) = current.kind { current = inner }

        var bufSizeFromRef: BufferSize? = nil
        var baseIdent: ASTIdentifier? = nil

        if case .identifier(let ident) = current.kind {
            baseIdent = ident
        } else if case .unary(let inner, .addressOf) = current.kind {
            if case .identifier(let ident) = inner.kind {
                baseIdent = ident
            }
            if let t = inner.inferredType, case .reference(_, _, let elem, _) = t.kind, case .buffer(let sz) = elem.kind {
                bufSizeFromRef = sz
            }
        }
        let resolvedBufSize: BufferSize
        if let bufSizeFromRef {
            resolvedBufSize = bufSizeFromRef
        } else {
            guard let currentType = current.inferredType,
                case .pointer(_, _, let elem) = currentType.kind,
                case .buffer(let sz) = elem.kind
            else {
                preconditionFailure("Expected buffer pointer in computeBufferByteLength")
            }
            resolvedBufSize = sz
        }

        if let ident = baseIdent, callerFunction === currentFunction {
            _ = try readVariable(ident)
        }

        switch resolvedBufSize {
        case .constant(let fixedSize):
            let lit = ASTExpression(span: .empty, kind: .unsigned32Literal(fixedSize))
            lit.inferredType = shaderModule.types.u32Type
            lit.setConstantValue(.u32(fixedSize))
            return lit

        case .override(let sizeExpr):
            if callerFunction === currentFunction {
                _ = try pack(.unpacked, sizeExpr)
            }
            if sizeExpr.inferredType === shaderModule.types.u32Type {
                return sizeExpr
            }
            let u32Target = ASTExpression(span: .empty, kind: .identifier(ASTIdentifier("u32")))
            u32Target.inferredType = shaderModule.types.u32Type
            let callData = ASTCallExpressionData(target: u32Target, arguments: [sizeExpr])
            callData.isConstructor = true
            let u32Call = ASTExpression(span: .empty, kind: .call(callData))
            u32Call.inferredType = shaderModule.types.u32Type
            return u32Call

        case .unsized:
            guard let ident = baseIdent else {
                preconditionFailure("Expected base identifier for unsized buffer in computeBufferByteLength")
            }
            if globals[ExactString(ident.id)] == nil, let caller = callerFunction {
                lengthParameters[ObjectIdentifier(caller), default: OrderedStringSet()].insert(ident.id)
            }
            let lengthName = "__\(ident.id)_ArrayLength"
            let lenIdent = ASTIdentifier(lengthName)
            let lengthExpr = ASTExpression(span: .empty, kind: .identifier(lenIdent))
            lengthExpr.inferredType = shaderModule.types.u32Type
            if callerFunction === currentFunction {
                _ = try readVariable(lenIdent)
            }
            return lengthExpr
        }
    }

    private func rewriteBufferViewCall(
        _ callExpr: ASTExpression,
        _ callData: ASTCallExpressionData,
        callerFunction: ASTFunction?
    ) throws -> ASTExpression {
        guard case .elaboratedType(_, let tArgs) = callData.target.kind,
            let viewType = tArgs.first?.inferredType
        else { preconditionFailure() }
        let isArrayView = callData.isBufferArrayViewCall
        let callID = ObjectIdentifier(callExpr)

        if callerFunction === currentFunction && packedBufferViewCalls.insert(callID).inserted {
            _ = try pack(.either, callData.arguments[0])
            _ = try pack(.unpacked, callData.arguments[1])
            if isArrayView {
                _ = try pack(.unpacked, callData.arguments[2])
            }
        }

        if let existing = viewByteLengths[callID] {
            if callerFunction === currentFunction {
                _ = try computeBufferByteLength(callData.arguments[0], callerFunction: currentFunction)
            }
            return existing
        }

        shaderModule.usesBufferView = true
        packType(viewType)
        if case .vector(_, let size) = viewType.kind, size == 3 {
            shaderModule.usesPackedVec3 = true
            shaderModule.usesPackVector = true
            shaderModule.usesUnpackVector = true
        }

        let bufLenExpr = try computeBufferByteLength(callData.arguments[0], callerFunction: callerFunction)
        let minBytes = UInt32(min(viewType.minBufferViewSize, UInt64(UInt32.max)))
        let alignMask = ~(viewType.alignment() &- 1)
        let u32Type = shaderModule.types.u32Type

        func makeU32(_ val: UInt32) -> ASTExpression {
            let lit = ASTExpression(span: .empty, kind: .unsigned32Literal(val))
            lit.inferredType = u32Type
            lit.setConstantValue(.u32(val))
            return lit
        }

        func makeHelperCall(_ helperName: String, _ args: [ASTExpression]) -> ASTExpression {
            let target = ASTExpression(span: .empty, kind: .identifier(ASTIdentifier(helperName)))
            target.inferredType = u32Type
            let c = ASTExpression(span: .empty, kind: .call(ASTCallExpressionData(target: target, arguments: args)))
            c.inferredType = u32Type
            return c
        }

        let helperArgs: [ASTExpression] =
            isArrayView
            ? [callData.arguments[1], callData.arguments[2], makeU32(alignMask), bufLenExpr, makeU32(minBytes)]
            : [callData.arguments[1], makeU32(alignMask), bufLenExpr, makeU32(minBytes)]

        let safeOffsetCall = makeHelperCall(isArrayView ? "__wgslBufferArrayViewOffset" : "__wgslBufferViewOffset", helperArgs)
        callData.arguments.append(safeOffsetCall)

        let safeSizeCall = makeHelperCall(isArrayView ? "__wgslBufferArrayViewSize" : "__wgslBufferViewSize", helperArgs)
        let boundsCall = makeHelperCall(isArrayView ? "__wgslBufferArrayViewBounds" : "__wgslBufferViewBounds", helperArgs)

        viewByteLengths[callID] = safeSizeCall
        viewBoundsExprs[callID] = boundsCall
        shaderModule.bufferViewBoundsSizeExprs[ObjectIdentifier(safeSizeCall)] = callExpr
        return safeSizeCall
    }

    private func computePointerRemainingByteLength(
        _ ptrExpr: ASTExpression,
        callerFunction: ASTFunction?,
        enclosingCall: ASTExpression? = nil,
        enclosingCallArgIndex: UInt32 = 0
    ) throws -> ASTExpression {
        var fieldByteOffset: UInt64 = 0
        var current = ptrExpr
        while true {
            switch current.kind {
            case .identity(let e): current = e
            case .pointerDereference(let t): current = t
            case .unary(let e, _): current = e
            case .fieldAccess(let base, let fieldName, _):
                guard var t = base.inferredType else { preconditionFailure() }
                if case .reference(_, _, let elem, _) = t.kind { t = elem }
                if case .pointer(_, _, let elem) = t.kind { t = elem }
                guard case .structure(let structure, _) = t.kind, let lastMember = structure.members.last else { preconditionFailure() }
                precondition(lastMember.name.id == fieldName.id)
                fieldByteOffset = min(fieldByteOffset + UInt64(lastMember.offset), UInt64(UInt32.max))
                current = base
            default:
                break
            }
            if case .identity = current.kind { continue }
            if case .pointerDereference = current.kind { continue }
            if case .unary = current.kind { continue }
            if case .fieldAccess = current.kind { continue }
            break
        }

        let finalBase: ASTExpression
        if case .call(let callData) = current.kind, callData.isBufferViewCall {
            finalBase = try rewriteBufferViewCall(current, callData, callerFunction: callerFunction)
            if let boundsExpr = viewBoundsExprs[ObjectIdentifier(current)] {
                if let enclosingCall {
                    shaderModule.addBoundBufferViewForCall(
                        enclosingCall,
                        BufferViewBoundsBinding(bufferViewCall: current, boundsExpr: boundsExpr, argumentIndex: enclosingCallArgIndex)
                    )
                } else if let idxAcc = currentIndexAccess, currentIndexAccessBufferView === current {
                    shaderModule.boundBufferViewsForIndexAccess[ObjectIdentifier(idxAcc)] = BufferViewBoundsBinding(
                        bufferViewCall: current,
                        boundsExpr: boundsExpr,
                        argumentIndex: 0
                    )
                }
            }
        } else if let t = current.inferredType, case .pointer(_, _, let elem) = t.kind, case .buffer = elem.kind {
            finalBase = try computeBufferByteLength(current, callerFunction: callerFunction)
        } else if let t = current.inferredType, case .reference(let space, let acc, let elem, _) = t.kind, case .buffer = elem.kind {
            let addrOf = ASTExpression(span: .empty, kind: .unary(expr: current, op: .addressOf))
            addrOf.inferredType = shaderModule.types.pointerType(addressSpace: space, element: elem, accessMode: acc)
            finalBase = try computeBufferByteLength(addrOf, callerFunction: callerFunction)
        } else {
            guard case .identifier(let ident) = current.kind else {
                preconditionFailure("Expected identifier in computePointerRemainingByteLength")
            }
            if globals[ExactString(ident.id)] == nil, let caller = callerFunction {
                lengthParameters[ObjectIdentifier(caller), default: OrderedStringSet()].insert(ident.id)
            }
            let lengthName = "__\(ident.id)_ArrayLength"
            let lenIdent = ASTIdentifier(lengthName)
            let lengthExpr = ASTExpression(span: .empty, kind: .identifier(lenIdent))
            lengthExpr.inferredType = shaderModule.types.u32Type
            if callerFunction === currentFunction {
                _ = try readVariable(ident)
                _ = try readVariable(lenIdent)
            }
            finalBase = lengthExpr
        }

        if fieldByteOffset == 0 {
            return finalBase
        }

        let clampedFieldOffset = UInt32(fieldByteOffset)
        shaderModule.usesSubSatU32 = true
        let subSatTarget = ASTExpression(span: .empty, kind: .identifier(ASTIdentifier("__wgslSubSatU32")))
        subSatTarget.inferredType = shaderModule.types.u32Type
        let offsetLit = ASTExpression(span: .empty, kind: .unsigned32Literal(clampedFieldOffset))
        offsetLit.inferredType = shaderModule.types.u32Type
        offsetLit.setConstantValue(.u32(clampedFieldOffset))
        let sub = ASTExpression(span: .empty, kind: .call(ASTCallExpressionData(target: subSatTarget, arguments: [finalBase, offsetLit])))
        sub.inferredType = shaderModule.types.u32Type
        return sub
    }

    // MARK: - Used Globals, Overrides & Pipeline Layout Validation

    private func computeRequiredImmediateSlots(_ type: WGSLType?, byteOffset: UInt64) -> UInt64 {
        guard let type, byteOffset < 256 else { return 0 }
        switch type.kind {
        case .primitive, .vector:
            let size = UInt64(type.size())
            if size == 0 { return 0 }
            var mask: UInt64 = 0
            let firstSlot = byteOffset / 4
            let lastSlot = min((byteOffset + size - 1) / 4, 63)
            if firstSlot <= lastSlot {
                for slot in firstSlot...lastSlot {
                    mask |= (UInt64(1) << slot)
                }
            }
            return mask
        case .matrix(let elem, let cols, let rows):
            let elemSize = UInt64(elem.size())
            if elemSize == 0 { return 0 }
            let colSize = UInt64(rows) * elemSize
            let colStride = UInt64(rows == 3 ? 4 : rows) * elemSize
            var mask: UInt64 = 0
            for col in 0..<UInt64(cols) {
                let colOffset = byteOffset + col * colStride
                if colOffset >= 256 { break }
                let firstSlot = colOffset / 4
                let lastSlot = min((colOffset + colSize - 1) / 4, 63)
                if firstSlot <= lastSlot {
                    for slot in firstSlot...lastSlot {
                        mask |= (UInt64(1) << slot)
                    }
                }
            }
            return mask
        case .structure(let s, _):
            var mask: UInt64 = 0
            for member in s.members {
                mask |= computeRequiredImmediateSlots(member.type.inferredType, byteOffset: byteOffset + UInt64(member.offset))
            }
            return mask
        default:
            return 0
        }
    }

    private func determineUsedGlobals(_ entryPoint: CallGraphEntryPoint) throws -> UsedGlobals {
        var used = UsedGlobals()
        let maxPrivateSize: UInt64 = 32768
        let maxWorkgroupSize = UInt64(shaderModule.configuration.maximumCombinedWorkgroupVariablesSize)
        var workgroupTypes: [WGSLType] = []
        var privateTypes: [WGSLType] = []

        for globalName in reads.items {
            guard let global = globals[ExactString(globalName)] else {
                preconditionFailure("Expected global '\(globalName)' in globals map")
            }
            let variable = global.declaration
            if variable.flavor == .override {
                usesOverride(variable)
                continue
            }
            guard let res = global.resource else {
                if variable.addressSpace == .immediate {
                    used.immediateGlobal = global
                    currentEntryPointInfo.immediateSize = variable.storeType?.size() ?? 0
                    currentEntryPointInfo.requiredImmediateSlots = computeRequiredImmediateSlots(variable.storeType, byteOffset: 0)
                    continue
                }
                used.privateGlobals.append(global)
                if let st = variable.storeType {
                    if variable.qualifier?.addressSpace == .workgroup {
                        workgroupTypes.append(st)
                    } else {
                        privateTypes.append(st)
                    }
                }
                continue
            }

            if used.resources[res.group]?[res.binding] != nil {
                throw CompilationMessage(
                    "entry point '\(entryPoint.originalName)' uses two variables with the same resource binding: @group(\(res.group)) @binding(\(res.binding))",
                    entryPoint.function.span
                )
            }
            used.resources[res.group, default: [:]][res.binding] = global
        }

        let minBufferSize: Int64 = shaderModule.enabledExtensions.contains(.f16) ? 2 : 4
        let fnSpan = entryPoint.function.span

        shaderModule.overrideValidations.append { module, overrideValues in
            var total: UInt64 = 0
            for t in workgroupTypes {
                let itemSize: UInt64
                if case .buffer(.override(let szExpr)) = t.kind {
                    guard let val = evaluateExpression(module, szExpr, overrideValues: overrideValues) else {
                        return CompilationMessage("Failed to evaluate workgroup buffer size override", fnSpan)
                    }
                    let rawSize = val.integerValue
                    if rawSize < minBufferSize || rawSize > Int64(UInt32.max) {
                        return CompilationMessage("Workgroup buffer size override out of range", fnSpan)
                    }
                    itemSize = UInt64(rawSize)
                } else if case .array(_, .override(let szExpr)) = t.kind {
                    guard let val = evaluateExpression(module, szExpr, overrideValues: overrideValues) else {
                        return CompilationMessage("Failed to evaluate workgroup array count override", fnSpan)
                    }
                    let rawCount = val.integerValue
                    if rawCount < 1 || rawCount > Int64(UInt32.max) {
                        return CompilationMessage("Workgroup array count override out of range", fnSpan)
                    }
                    let (byteSize, mulOverflow) = UInt64(rawCount).multipliedReportingOverflow(by: t.arrayStride())
                    if mulOverflow {
                        return CompilationMessage(
                            "The combined byte size of all variables in the workgroup address space exceeds \(maxWorkgroupSize) bytes",
                            fnSpan
                        )
                    }
                    itemSize = byteSize
                } else {
                    itemSize = UInt64(t.size())
                }
                let (nextTotal, addOverflow) = total.addingReportingOverflow(itemSize)
                if addOverflow || nextTotal > maxWorkgroupSize {
                    return CompilationMessage(
                        "The combined byte size of all variables in the workgroup address space exceeds \(maxWorkgroupSize) bytes",
                        fnSpan
                    )
                }
                total = nextTotal
            }
            return nil
        }

        shaderModule.overrideValidations.append { _, _ in
            var total: UInt64 = 0
            for t in privateTypes {
                let (nextTotal, addOverflow) = total.addingReportingOverflow(UInt64(t.size()))
                if addOverflow || nextTotal > maxPrivateSize {
                    return CompilationMessage(
                        "The combined byte size of all variables in the private address space exceeds \(maxPrivateSize) bytes",
                        fnSpan
                    )
                }
                total = nextTotal
            }
            return nil
        }

        return used
    }

    private func usesOverride(_ variable: ASTVariable) {
        guard let st = variable.storeType, case .primitive(let p) = st.kind else { preconditionFailure() }
        let specType: SpecializationConstantType =
            switch p {
            case .bool: .boolean
            case .f32: .float
            case .f16: .half
            case .i32: .int
            case .u32: .unsigned
            default: preconditionFailure("Invalid override type")
            }
        let key = variable.id.map { String($0) } ?? variable.originalName.id
        currentEntryPointInfo.specializationConstants[key] = SpecializationConstantInfo(mangledName: variable.name.id, type: specType)
    }

    private func validateUsedGlobals(_ usedGlobals: UsedGlobals) {
        func validateGlobal(_ g: RewriteGlobal) {
            if let initExpr = g.declaration.initializer, initExpr.constantValue == nil {
                shaderModule.overrideValidations.append { module, overrideValues in
                    do {
                        _ = try ensureOverrideValue(module, initExpr, overrideValues: overrideValues)
                        return nil
                    } catch let err as CompilationMessage {
                        return err
                    } catch {
                        return CompilationMessage(String(describing: error), initExpr.span)
                    }
                }
            }
        }
        for g in usedGlobals.privateGlobals { validateGlobal(g) }
        for (_, bindings) in usedGlobals.resources.sorted(by: { $0.key < $1.key }) {
            for (_, global) in bindings.sorted(by: { $0.key < $1.key }) {
                validateGlobal(global)
            }
        }
    }

    private func collectDynamicOffsetGlobals(_ layout: WGSLPipelineLayout) {
        for (groupIdx, bgl) in layout.bindGroupLayouts.enumerated() {
            for entry in bgl.entries {
                if !entry.visibility.contains(stage) { continue }
                let dynOffset: UInt32? =
                    switch stage {
                    case .vertex: entry.vertexBufferDynamicOffset
                    case .fragment: entry.fragmentBufferDynamicOffset
                    case .compute: entry.computeBufferDynamicOffset
                    }
                if let dynOffset {
                    globalsUsingDynamicOffset[CallGraphResource(group: UInt32(groupIdx), binding: entry.binding)] = dynOffset
                }
            }
        }
    }

    private func effectiveMinBindingSize(_ variable: ASTVariable) -> UInt64 {
        let base = UInt64(variable.storeType?.size() ?? 0)
        if let extra = currentEntryPointUnsizedMinSizes[ObjectIdentifier(variable)] {
            return max(base, extra)
        }
        return base
    }

    private static func bindingTypeForType(_ type: WGSLType?) -> BindingType {
        guard let type else { return .undefined }
        switch type.kind {
        case .primitive(let p):
            switch p {
            case .sampler: return .sampler
            case .samplerComparison: return .samplerComparison
            case .textureExternal: return .textureExternal
            case .accessMode, .texelFormat, .addressSpace: return .undefined
            default: return .buffer
            }
        case .texture(let kind, _):
            return kind == .textureMultisampled2d ? .textureMultisampled : .texture
        case .textureStorage(_, _, let access):
            switch access {
            case .read: return .textureStorageReadOnly
            case .readWrite: return .textureStorageReadWrite
            case .write: return .textureStorageWriteOnly
            }
        case .textureDepth(let kind):
            return kind == .textureDepthMultisampled2d ? .textureMultisampled : .texture
        default:
            return .buffer
        }
    }

    private static func isExternalTexture(_ variable: ASTVariable) -> Bool {
        bindingTypeForType(variable.storeType) == .textureExternal
    }

    private func bindingMemberForGlobal(_ global: RewriteGlobal) -> WGSLBindingMember {
        let variable = global.declaration
        guard let type = variable.storeType else {
            preconditionFailure("Expected storeType on resource global '\(variable.name.id)'")
        }
        func bufferType() -> WGSLBufferBindingType {
            if let refExpr = variable.referenceType,
                let refType = refExpr.inferredType,
                case .reference(.storage, let access, _, _) = refType.kind
            {
                return access == .read ? .readOnlyStorage : .storage
            }
            return .uniform
        }

        switch type.kind {
        case .primitive(.sampler):
            return .sampler(WGSLSamplerBindingLayout(type: .filtering))
        case .primitive(.samplerComparison):
            return .sampler(WGSLSamplerBindingLayout(type: .comparison))
        case .primitive(.textureExternal):
            return .externalTexture
        case .texture(let kind, _):
            let (dim, ms): (WGSLTextureViewDimension, Bool) =
                switch kind {
                case .texture1d: (.oneDimensional, false)
                case .texture2d: (.twoDimensional, false)
                case .texture2dArray: (.twoDimensionalArray, false)
                case .texture3d: (.threeDimensional, false)
                case .textureCube: (.cube, false)
                case .textureCubeArray: (.cubeArray, false)
                case .textureMultisampled2d: (.twoDimensional, true)
                }
            return .texture(WGSLTextureBindingLayout(sampleType: .unfilterableFloat, viewDimension: dim, multisampled: ms))
        case .textureStorage(let kind, let format, let access):
            let dim: WGSLTextureViewDimension =
                switch kind {
                case .textureStorage1d: .oneDimensional
                case .textureStorage2d: .twoDimensional
                case .textureStorage2dArray: .twoDimensionalArray
                case .textureStorage3d: .threeDimensional
                }
            let stAccess: WGSLStorageTextureAccess =
                switch access {
                case .read: .readOnly
                case .readWrite: .readWrite
                case .write: .writeOnly
                }
            return .storageTexture(WGSLStorageTextureBindingLayout(access: stAccess, format: format, viewDimension: dim))
        case .textureDepth(let kind):
            let (dim, ms): (WGSLTextureViewDimension, Bool) =
                switch kind {
                case .textureDepth2d: (.twoDimensional, false)
                case .textureDepth2dArray: (.twoDimensionalArray, false)
                case .textureDepthCube: (.cube, false)
                case .textureDepthCubeArray: (.cubeArray, false)
                case .textureDepthMultisampled2d: (.twoDimensional, true)
                }
            return .texture(WGSLTextureBindingLayout(sampleType: .depth, viewDimension: dim, multisampled: ms))
        case .buffer:
            return .buffer(
                WGSLBufferBindingLayout(type: bufferType(), hasDynamicOffset: false, minBindingSize: effectiveMinBindingSize(variable))
            )
        default:
            return .buffer(WGSLBufferBindingLayout(type: bufferType(), hasDynamicOffset: false, minBindingSize: UInt64(type.size())))
        }
    }

    private func createArgumentBufferEntry(binding: UInt32, variable: ASTVariable) -> ASTStructureMember {
        guard let referenceType = variable.referenceType else {
            preconditionFailure("Expected referenceType on argument buffer variable '\(variable.name.id)'")
        }
        return createArgumentBufferEntry(binding: binding, span: variable.span, name: variable.name.id, type: referenceType)
    }

    private func createArgumentBufferEntry(binding: UInt32, span: SourceSpan, name: String, type: ASTExpression) -> ASTStructureMember {
        let bindingLit = ASTExpression(span: span, kind: .abstractIntegerLiteral(Int64(binding)))
        bindingLit.inferredType = shaderModule.types.abstractIntType
        bindingLit.setConstantValue(.abstractInt(Int64(binding)))
        let bindingAttr = ASTAttribute(span: span, kind: .binding(bindingLit))
        currentEntryPointInfo.bindingCount += 1
        return ASTStructureMember(span: span, name: ASTIdentifier(name), type: type, attributes: [bindingAttr])
    }

    private func finalizeArgumentBufferStruct(group: UInt32, entries: inout [(binding: UInt32, member: ASTStructureMember)]) {
        entries.sort { $0.binding < $1.binding }
        let structMembers = entries.map(\.member)
        let abStruct = ASTStructure(span: .empty, name: argumentBufferStructName(group), members: structMembers, role: .bindGroup)
        let stType = shaderModule.types.structType(structure: abStruct)
        abStruct.inferredType = stType
        shaderModule.declarations.append(.structure(abStruct))
        structTypes[group] = stType
    }

    private func insertStructsDefaultLayout(usedResources: [UInt32: [UInt64: RewriteGlobal]]) -> [UInt32] {
        guard let generatedLayout else {
            preconditionFailure("Expected generatedLayout when building default pipeline layout")
        }
        var groups: [UInt32] = []
        let sortedGroupKeys = groupBindingMap.keys.sorted()

        for groupKey in sortedGroupKeys {
            guard let usedBindings = usedResources[groupKey], let bindingList = groupBindingMap[groupKey] else { continue }
            var entries: [(binding: UInt32, member: ASTStructureMember)] = []
            var metalId: UInt32 = 0
            var bufferSizeToOwnerEntryIdx: [ObjectIdentifier: Int] = [:]

            for (binding, globalName) in bindingList {
                guard let global = globals[ExactString(globalName)], let resource = global.resource else {
                    preconditionFailure("Expected resource global '\(globalName)' in globals map")
                }
                let declID = ObjectIdentifier(global.declaration)

                if let ownerVar = reverseBufferLengthMap[declID] {
                    if Self.isExternalTexture(ownerVar) { continue }
                    if ownerVar.addressSpace != .storage { continue }
                    if bufferSizeToOwnerEntryIdx[declID] == nil { continue }
                } else if usedBindings[binding] == nil {
                    continue
                } else if !reads.contains(globalName) {
                    continue
                }

                entries.append((binding: metalId, member: createArgumentBufferEntry(binding: metalId, variable: global.declaration)))

                let layoutGroupIdx: Int
                if let existing = generateLayoutGroupMapping[groupKey] {
                    layoutGroupIdx = existing
                } else {
                    layoutGroupIdx = generatedLayout.bindGroupLayouts.count
                    generateLayoutGroupMapping[groupKey] = layoutGroupIdx
                    generatedLayout.bindGroupLayouts.append(WGSLBindGroupLayout(group: groupKey, entries: []))
                }

                let entry = WGSLBindGroupLayoutEntry(
                    binding: metalId,
                    webBinding: UInt32(truncatingIfNeeded: resource.binding),
                    visibility: ShaderStageSet(rawValue: stage.rawValue),
                    bindingMember: bindingMemberForGlobal(global),
                    name: global.declaration.name.id
                )

                if let lenVar = bufferLengthMap[declID] {
                    bufferSizeToOwnerEntryIdx[ObjectIdentifier(lenVar)] = generatedLayout.bindGroupLayouts[layoutGroupIdx].entries.count
                } else if let ownerEntryIdx = bufferSizeToOwnerEntryIdx[declID] {
                    generatedLayout.bindGroupLayouts[layoutGroupIdx].entries[ownerEntryIdx].vertexArgumentBufferSizeIndex = metalId
                }

                if global.declaration.storeType?.isPrimitive(.textureExternal) == true {
                    metalId += 6
                } else {
                    metalId += 1
                }

                generatedLayout.bindGroupLayouts[layoutGroupIdx].entries.append(entry)
            }

            if entries.isEmpty { continue }
            groups.append(groupKey)
            finalizeArgumentBufferStruct(group: groupKey, entries: &entries)
        }

        return groups
    }

    private func errorValidatingTextureSamplerPairs(_ entryPoint: CallGraphEntryPoint, _ layout: WGSLPipelineLayout) -> CompilationMessage?
    {
        func findEntry(_ res: CallGraphResource) -> WGSLBindGroupLayoutEntry? {
            let groupIdx = Int(res.group)
            guard groupIdx < layout.bindGroupLayouts.count else { return nil }
            for entry in layout.bindGroupLayouts[groupIdx].entries where entry.binding == res.binding && entry.visibility.contains(stage) {
                return entry
            }
            return nil
        }

        for pair in entryPoint.textureSamplerPairs {
            guard let samplerEntry = findEntry(pair.sampler),
                case .sampler(let sLayout) = samplerEntry.bindingMember,
                sLayout.type == .filtering
            else { continue }
            guard let texEntry = findEntry(pair.texture),
                case .texture(let tLayout) = texEntry.bindingMember,
                tLayout.sampleType != .float
            else { continue }
            return CompilationMessage(
                "Shader is incompatible with layout pipeline: entry point '\(entryPoint.originalName)' uses the filtering sampler at @group(\(pair.sampler.group)) @binding(\(pair.sampler.binding)) with the texture at @group(\(pair.texture.group)) @binding(\(pair.texture.binding)), whose sample type is \(tLayout.sampleType.diagnosticName)",
                .empty
            )
        }
        return nil
    }

    private static func errorValidatingVariableAndEntryMatch(_ variable: ASTVariable, _ entry: WGSLBindGroupLayoutEntry) -> String? {
        let storeType = variable.storeType
        let bType = bindingTypeForType(storeType)

        switch entry.bindingMember {
        case .buffer:
            if bType != .buffer { return "WGSL variable is not a buffer" }
        case .sampler(let s):
            let ok =
                switch s.type {
                case .filtering, .nonFiltering: bType == .sampler
                case .comparison: bType == .samplerComparison
                }
            if !ok { return "WGSL variable is not a sampler" }
        case .texture(let t):
            let target = t.multisampled ? BindingType.textureMultisampled : BindingType.texture
            if bType != target {
                return "types don't match: WGSL type \(bType.name) target type \(target.name)"
            }
            if let st = storeType, case .texture(let kind, let elem) = st.kind {
                let dimMatches: Bool
                if t.multisampled {
                    dimMatches = kind == .textureMultisampled2d && t.viewDimension == .twoDimensional
                } else {
                    dimMatches =
                        switch t.viewDimension {
                        case .oneDimensional: kind == .texture1d && t.sampleType != .depth
                        case .twoDimensional: kind == .texture2d
                        case .twoDimensionalArray: kind == .texture2dArray
                        case .cube: kind == .textureCube
                        case .cubeArray: kind == .textureCubeArray
                        case .threeDimensional: kind == .texture3d && t.sampleType != .depth
                        }
                }
                if !dimMatches {
                    return
                        "viewDimensions don't match: \(kind.name), bindingViewDimension = \(t.viewDimension.diagnosticName), multisampled = \(t.multisampled ? "yes" : "no"), bindingSampleType = \(t.sampleType.diagnosticName)"
                }
                guard case .primitive(let p) = elem.kind else {
                    return "WGSL texture has no elementType: sampleType \(t.sampleType.diagnosticName)"
                }
                let elemOk: Bool =
                    switch t.sampleType {
                    case .float, .unfilterableFloat: p == .f32 || p == .f16
                    case .depth: false
                    case .signedInt: p == .i32
                    case .unsignedInt: p == .u32
                    }
                if !elemOk {
                    return "element types don't match: sampleType \(t.sampleType.diagnosticName), primitive->kind \(p.name)"
                }
            } else if let st = storeType, case .textureDepth(let dKind) = st.kind, t.sampleType == .depth {
                let dimMatches: Bool =
                    if t.multisampled {
                        dKind == .textureDepthMultisampled2d && t.viewDimension == .twoDimensional
                    } else {
                        switch t.viewDimension {
                        case .twoDimensional: dKind == .textureDepth2d
                        case .twoDimensionalArray: dKind == .textureDepth2dArray
                        case .cube: dKind == .textureDepthCube
                        case .cubeArray: dKind == .textureDepthCubeArray
                        case .oneDimensional, .threeDimensional: false
                        }
                    }
                if !dimMatches {
                    return
                        "viewDimensions don't match: \(dKind.name), textureBinding view dimension \(t.viewDimension.diagnosticName), multisampled = \(t.multisampled ? "yes" : "no")"
                }
            } else {
                return "depth validation failed: \(t.sampleType.diagnosticName)"
            }
        case .storageTexture(let stLayout):
            guard let st = storeType, case .textureStorage(let kind, let fmt, _) = st.kind else {
                return "WGSL variable is not a storage texture"
            }
            let dimOk: Bool =
                switch stLayout.viewDimension {
                case .oneDimensional: kind == .textureStorage1d
                case .twoDimensional: kind == .textureStorage2d
                case .twoDimensionalArray: kind == .textureStorage2dArray
                case .threeDimensional: kind == .textureStorage3d
                case .cube, .cubeArray: false
                }
            let accOk: Bool =
                switch bType {
                case .textureStorageReadOnly: stLayout.access == .readOnly
                case .textureStorageReadWrite: stLayout.access == .readWrite
                case .textureStorageWriteOnly: stLayout.access == .writeOnly || stLayout.access == .readWrite
                default: false
                }
            if !dimOk || fmt != stLayout.format || !accOk {
                return "WGSL variable is not a storage texture"
            }
        case .externalTexture:
            if bType != .textureExternal { return "WGSL variable is not an external texture" }
        }

        let entrySpace: AddressSpace =
            switch entry.bindingMember {
            case .buffer(let b): b.type == .uniform ? .uniform : .storage
            default: .handle
            }
        if let varSpace = variable.addressSpace, varSpace != entrySpace {
            return "variableAddressSpace != entryAddressSpace"
        }

        let entryAccess: AccessMode =
            switch entry.bindingMember {
            case .buffer(let b): b.type == .storage ? .readWrite : .read
            default: .read
            }
        if let varAccess = variable.accessMode, varAccess != entryAccess {
            return "variableAccessMode != entryAccessMode"
        }

        return nil
    }

    private func insertStructs(layout: WGSLPipelineLayout, usedResources: [UInt32: [UInt64: RewriteGlobal]]) throws -> [UInt32] {
        enum SerializedVariableEntry {
            case layoutEntry(groupIndex: Int, entryIndex: Int)
            case bufferLength
        }
        var groups: [UInt32] = []
        var serializedVariables: [ObjectIdentifier: SerializedVariableEntry] = [:]

        for (groupIdx, bgl) in layout.bindGroupLayouts.enumerated() {
            let group = UInt32(groupIdx)
            var entries: [(binding: UInt32, member: ASTStructureMember)] = []
            var bufferLengths: [(binding: UInt32, variable: ASTVariable?)] = []

            for (entryIdx, entry) in bgl.entries.enumerated() {
                if !entry.visibility.contains(stage) { continue }
                let abIndex: UInt32? =
                    switch stage {
                    case .vertex: entry.vertexArgumentBufferIndex
                    case .fragment: entry.fragmentArgumentBufferIndex
                    case .compute: entry.computeArgumentBufferIndex
                    }
                let abSizeIndex: UInt32? =
                    switch stage {
                    case .vertex: entry.vertexArgumentBufferSizeIndex
                    case .fragment: entry.fragmentArgumentBufferSizeIndex
                    case .compute: entry.computeArgumentBufferSizeIndex
                    }
                guard let argumentBufferIndex = abIndex else { continue }

                var variable: ASTVariable? = nil
                let resKey = CallGraphResource(group: group, binding: entry.binding)
                if globalsByBinding[resKey] != nil, let usedGlobal = usedResources[group]?[UInt64(entry.binding)] {
                    variable = usedGlobal.declaration
                    serializedVariables[ObjectIdentifier(usedGlobal.declaration)] = .layoutEntry(groupIndex: groupIdx, entryIndex: entryIdx)
                    entries.append(
                        (
                            binding: argumentBufferIndex,
                            member: createArgumentBufferEntry(binding: argumentBufferIndex, variable: usedGlobal.declaration)
                        )
                    )
                }

                if variable == nil {
                    let placeholderTypeExpr = ASTExpression(span: .empty, kind: .identifier(ASTIdentifier("void")))
                    placeholderTypeExpr.inferredType = placeholderType(for: entry.bindingMember)
                    entries.append(
                        (
                            binding: argumentBufferIndex,
                            member: createArgumentBufferEntry(
                                binding: argumentBufferIndex,
                                span: .empty,
                                name: "__ArgumentBufferPlaceholder_\(argumentBufferIndex)",
                                type: placeholderTypeExpr
                            )
                        )
                    )
                }

                if let sizeIdx = abSizeIndex {
                    bufferLengths.append((binding: sizeIdx, variable: variable))
                }
            }

            for (binding, variable) in bufferLengths {
                if let variable, let lenVar = bufferLengthMap[ObjectIdentifier(variable)] {
                    serializedVariables[ObjectIdentifier(lenVar)] = .bufferLength
                    entries.append((binding: binding, member: createArgumentBufferEntry(binding: binding, variable: lenVar)))
                } else {
                    entries.append(
                        (
                            binding: binding,
                            member: createArgumentBufferEntry(
                                binding: binding,
                                span: .empty,
                                name: "__ArgumentBufferPlaceholder_\(binding)",
                                type: bufferLengthType()
                            )
                        )
                    )
                }
            }

            if entries.isEmpty { continue }
            groups.append(group)
            finalizeArgumentBufferStruct(group: group, entries: &entries)
        }

        for (_, bindingMap) in usedResources.sorted(by: { $0.key < $1.key }) {
            for (_, global) in bindingMap.sorted(by: { $0.key < $1.key }) {
                let variable = global.declaration
                let varID = ObjectIdentifier(variable)
                if let serializedEntry = serializedVariables[varID] {
                    if case .layoutEntry(let gIdx, let eIdx) = serializedEntry {
                        let entry = layout.bindGroupLayouts[gIdx].entries[eIdx]
                        if let err = Self.errorValidatingVariableAndEntryMatch(variable, entry) {
                            throw CompilationMessage("Shader is incompatible with layout pipeline: \(err)", .empty)
                        }
                        if case .buffer(var bufLayout) = entry.bindingMember {
                            let newMinSize = effectiveMinBindingSize(variable)
                            bufLayout.minBindingSize = newMinSize
                            layout.bindGroupLayouts[gIdx].entries[eIdx].bindingMember = .buffer(bufLayout)
                            layout.updatedMinBindingSizes.append(
                                (groupIndex: UInt32(gIdx), entryIndex: UInt32(eIdx), newMinBindingSize: newMinSize)
                            )
                        }
                    }
                } else if reads.contains(variable.name.id) {
                    throw CompilationMessage("Shader is incompatible with layout pipeline", .empty)
                }
            }
        }

        return groups
    }

    private func placeholderType(for member: WGSLBindingMember) -> WGSLType {
        let types = shaderModule.types
        switch member {
        case .buffer(let b):
            let (space, access): (AddressSpace, AccessMode) =
                switch b.type {
                case .uniform: (.uniform, .read)
                case .storage: (.storage, .readWrite)
                case .readOnlyStorage: (.storage, .read)
                }
            return types.pointerType(addressSpace: space, element: types.voidType, accessMode: access)
        case .sampler:
            return types.samplerType
        case .texture(let t):
            let sampleType: WGSLType =
                switch t.sampleType {
                case .float, .unfilterableFloat, .depth: types.f32Type
                case .signedInt: types.i32Type
                case .unsignedInt: types.u32Type
                }
            let kind: TextureKind =
                switch t.viewDimension {
                case .oneDimensional: .texture1d
                case .twoDimensional: t.multisampled ? .textureMultisampled2d : .texture2d
                case .twoDimensionalArray: .texture2dArray
                case .cube: .textureCube
                case .cubeArray: .textureCubeArray
                case .threeDimensional: .texture3d
                }
            return types.textureType(kind: kind, element: sampleType)
        case .storageTexture(let st):
            let kind: TextureStorageKind =
                switch st.viewDimension {
                case .oneDimensional: .textureStorage1d
                case .twoDimensional: .textureStorage2d
                case .twoDimensionalArray: .textureStorage2dArray
                case .threeDimensional: .textureStorage3d
                default: preconditionFailure("Invalid storage texture dimension")
                }
            let access: AccessMode =
                switch st.access {
                case .writeOnly: .write
                case .readOnly: .read
                case .readWrite: .readWrite
                }
            return types.textureStorageType(kind: kind, format: st.format, access: access)
        case .externalTexture:
            shaderModule.usesExternalTextures = true
            return types.textureExternalType
        }
    }

    // MARK: - Parameters, Materializations & Local/Workgroup Initialization

    private func insertParameter(
        span: SourceSpan,
        function: ASTFunction,
        group: UInt32,
        name: ASTIdentifier,
        type: ASTExpression? = nil,
        role: ASTParameterRole = .bindGroup
    ) {
        let paramType: ASTExpression
        if let type {
            paramType = type
        } else {
            let e = ASTExpression(span: span, kind: .identifier(argumentBufferStructName(group)))
            e.inferredType = structTypes[group]
            paramType = e
        }
        let groupLit = ASTExpression(span: span, kind: .abstractIntegerLiteral(Int64(group)))
        groupLit.inferredType = shaderModule.types.abstractIntType
        groupLit.setConstantValue(.abstractInt(Int64(group)))
        let groupAttr = ASTAttribute(span: span, kind: .group(groupLit))
        function.parameters.append(ASTParameter(span: span, name: name, typeName: paramType, attributes: [groupAttr], role: role))
    }

    private func insertDynamicOffsetsBufferIfNeeded(_ function: ASTFunction) {
        if !globalsUsingDynamicOffset.isEmpty || (stage == .fragment && (shaderModule.usesFragDepth || shaderModule.usesSampleMask)) {
            let group = shaderModule.configuration.buffersForStage(stage)
            let typeExpr = ASTExpression(span: function.span, kind: .identifier(ASTIdentifier("u32")))
            typeExpr.inferredType = shaderModule.types.pointerType(
                addressSpace: .uniform,
                element: shaderModule.types.u32Type,
                accessMode: .read
            )
            insertParameter(
                span: function.span,
                function: function,
                group: group,
                name: Self.dynamicOffsetVariableName(),
                type: typeExpr,
                role: .userDefined
            )
        }
    }

    private func insertParameters(_ function: ASTFunction, groups: [UInt32], immediateGlobal: RewriteGlobal?) {
        for group in groups {
            insertParameter(span: function.span, function: function, group: group, name: Self.argumentBufferParameterName(group))
        }
        insertDynamicOffsetsBufferIfNeeded(function)
        if let immediateGlobal {
            let immediateVar = immediateGlobal.declaration
            let immediateBufferIndex = shaderModule.configuration.buffersForStage(stage) + 1
            let role: ASTParameterRole = immediateVar.role == .packedResource ? .packedResource : .userDefined
            insertParameter(
                span: function.span,
                function: function,
                group: immediateBufferIndex,
                name: immediateVar.name,
                type: immediateVar.referenceType,
                role: role
            )
        }
    }

    private func insertMaterializations(_ function: ASTFunction, usedResources: [UInt32: [UInt64: RewriteGlobal]]) {
        let span = function.span
        var materializations: [ASTStatement] = []
        for (group, bindings) in usedResources.sorted(by: { $0.key < $1.key }) {
            let argument = ASTExpression(span: span, kind: .identifier(Self.argumentBufferParameterName(group)))
            for (binding, global) in bindings.sorted(by: { $0.key < $1.key }) {
                let name = global.declaration.name
                var fieldName = name.id
                guard let storeType = global.declaration.storeType else {
                    preconditionFailure("Expected storeType on resource global '\(name.id)'")
                }
                if storeType.isPrimitive(.textureExternal) {
                    fieldName = "__\(name.id)"
                    shaderModule.usesExternalTextures = true
                }
                let fieldIdent = ASTIdentifier(fieldName)
                let access = ASTExpression(
                    span: .empty,
                    kind: .fieldAccess(base: argument, fieldName: fieldIdent, originalFieldName: fieldIdent)
                )
                var initializer = access

                if global.declaration.binding != nil,
                    let offset = globalsUsingDynamicOffset[CallGraphResource(group: group, binding: UInt32(truncatingIfNeeded: binding))]
                {
                    let target = ASTExpression(span: .empty, kind: .identifier(ASTIdentifier("__dynamicOffset")))
                    guard let refType = global.declaration.referenceType?.inferredType,
                        case .reference(let space, let accessMode, _, _) = refType.kind
                    else {
                        preconditionFailure()
                    }
                    target.inferredType = shaderModule.types.pointerType(addressSpace: space, element: storeType, accessMode: accessMode)

                    let offsetExpr = ASTExpression(span: span, kind: .unsigned32Literal(offset))
                    offsetExpr.inferredType = shaderModule.types.u32Type
                    offsetExpr.setConstantValue(.u32(offset))
                    initializer = ASTExpression(
                        span: .empty,
                        kind: .call(ASTCallExpressionData(target: target, arguments: [access, offsetExpr]))
                    )
                }

                let variable = ASTVariable(
                    span: .empty,
                    flavor: .let,
                    name: name,
                    typeName: global.declaration.referenceType,
                    initializer: initializer,
                    role: .packedResource
                )
                materializations.append(ASTStatement(span: .empty, kind: .variable(variable)))
            }
        }
        if !materializations.isEmpty {
            function.body.statements.insert(contentsOf: materializations, at: 0)
        }
    }

    private func insertLocalDefinitions(_ function: ASTFunction, usedPrivateGlobals: [RewriteGlobal]) {
        if !usedPrivateGlobals.isEmpty {
            var locals: [ASTStatement] = []
            locals.reserveCapacity(usedPrivateGlobals.count)
            for global in usedPrivateGlobals.reversed() {
                locals.append(ASTStatement(span: .empty, kind: .variable(global.declaration)))
            }
            function.body.statements.insert(contentsOf: locals, at: 0)
        }
        initializeVariables(function, usedPrivateGlobals, offset: usedPrivateGlobals.count)
    }

    private func initializeVariables(_ function: ASTFunction, _ globals: [RewriteGlobal], offset: Int) {
        var initializations: [ASTStatement] = []
        for global in globals {
            let v = global.declaration
            guard v.addressSpace == .workgroup else { continue }
            let target = ASTExpression(span: .empty, kind: .identifier(ASTIdentifier(v.name.id)))
            target.inferredType = v.storeType
            storeInitialValue(target, statements: &initializations, arrayDepth: 0)
        }
        if initializations.isEmpty { return }

        // Insert barrier first, then `if (__localInvocationIndex == 0u) { ... }` before it at `offset`.
        let barrierCallee = ASTExpression(span: .empty, kind: .identifier(ASTIdentifier("workgroupBarrier")))
        barrierCallee.inferredType = shaderModule.types.voidType
        let barrierCall = ASTExpression(span: .empty, kind: .call(ASTCallExpressionData(target: barrierCallee, arguments: [])))
        barrierCall.inferredType = shaderModule.types.voidType
        function.body.statements.insert(ASTStatement(span: .empty, kind: .call(barrierCall)), at: offset)

        let localIdxIdent = findOrInsertLocalInvocationIndex(function)
        let testLhs = ASTExpression(span: .empty, kind: .identifier(ASTIdentifier(localIdxIdent.id)))
        testLhs.inferredType = shaderModule.types.u32Type
        let testRhs = ASTExpression(span: .empty, kind: .unsigned32Literal(0))
        testRhs.inferredType = shaderModule.types.u32Type
        let testExpr = ASTExpression(span: .empty, kind: .binary(lhs: testLhs, rhs: testRhs, op: .equal))
        testExpr.inferredType = shaderModule.types.boolType

        let body = ASTCompoundStatementData(span: .empty, attributes: [], statements: initializations)
        let ifStmt = ASTStatement(span: .empty, kind: .if(test: testExpr, trueBody: body, falseBody: nil, attributes: []))
        function.body.statements.insert(ifStmt, at: offset)
    }

    private func findOrInsertLocalInvocationIndex(_ function: ASTFunction) -> ASTIdentifier {
        for param in function.parameters where param.builtin == .localInvocationIndex {
            return param.name
        }
        let typeExpr = ASTExpression(span: .empty, kind: .identifier(ASTIdentifier("u32")))
        typeExpr.inferredType = shaderModule.types.u32Type
        let attr = ASTAttribute(span: .empty, kind: .builtin(.localInvocationIndex, .any))
        let param = ASTParameter(
            span: .empty,
            name: ASTIdentifier("__localInvocationIndex"),
            typeName: typeExpr,
            attributes: [attr],
            role: .userDefined
        )
        param.builtin = .localInvocationIndex
        function.parameters.append(param)
        return param.name
    }

    private func storeInitialValue(_ target: ASTExpression, statements: inout [ASTStatement], arrayDepth: UInt32) {
        func emitZeroInit() {
            shaderModule.usesZeroWorkgroupVar = true
            let callee = ASTExpression(span: .empty, kind: .identifier(ASTIdentifier("__wgslZeroWorkgroupVar")))
            callee.inferredType = shaderModule.types.voidType
            let call = ASTExpression(span: .empty, kind: .call(ASTCallExpressionData(target: callee, arguments: [target])))
            call.inferredType = shaderModule.types.voidType
            statements.append(ASTStatement(span: .empty, kind: .call(call)))
        }

        guard let type = target.inferredType else {
            preconditionFailure("Expected inferredType on workgroup variable target")
        }
        switch type.kind {
        case .array(let elem, let arrSize):
            precondition(!arrSize.isRuntimeSized)
            let idxName = "__i\(arrayDepth)"
            let u32Type = shaderModule.types.u32Type

            let indexVarExpr = ASTExpression(span: .empty, kind: .identifier(ASTIdentifier(idxName)))
            indexVarExpr.inferredType = u32Type

            let access = ASTExpression(span: .empty, kind: .indexAccess(base: target, index: indexVarExpr))
            access.inferredType = elem

            var bodyStmts: [ASTStatement] = []
            storeInitialValue(access, statements: &bodyStmts, arrayDepth: arrayDepth + 1)

            let zero = ASTExpression(span: .empty, kind: .unsigned32Literal(0))
            zero.inferredType = u32Type
            let forVar = ASTVariable(span: .empty, flavor: .var, name: ASTIdentifier(idxName), initializer: zero)
            let forInit = ASTStatement(span: .empty, kind: .variable(forVar))

            let arrayLengthExpr: ASTExpression
            switch arrSize {
            case .override(let e):
                arrayLengthExpr = e
            case .constant(let n):
                let lit = ASTExpression(span: .empty, kind: .unsigned32Literal(n))
                lit.inferredType = u32Type
                arrayLengthExpr = lit
            case .runtime:
                preconditionFailure("Runtime-sized array cannot be in workgroup address space")
            }

            let forTest = ASTExpression(span: .empty, kind: .binary(lhs: indexVarExpr, rhs: arrayLengthExpr, op: .lessThan))
            forTest.inferredType = shaderModule.types.boolType

            let one = ASTExpression(span: .empty, kind: .unsigned32Literal(1))
            one.inferredType = u32Type
            let forUpdate = ASTStatement(span: .empty, kind: .compoundAssignment(lhs: indexVarExpr, rhs: one, op: .add))

            let forBody = ASTCompoundStatementData(span: .empty, attributes: [], statements: bodyStmts)
            let forData = ASTForStatementData(attributes: [], initializer: forInit, test: forTest, update: forUpdate, body: forBody)
            forData.isInternallyGenerated = true
            statements.append(ASTStatement(span: .empty, kind: .for(forData)))

        case .structure(let structure, _):
            if type.isConstructible {
                emitZeroInit()
                return
            }
            for member in structure.members {
                let fa = ASTExpression(
                    span: .empty,
                    kind: .fieldAccess(base: target, fieldName: member.name, originalFieldName: member.originalName)
                )
                fa.inferredType = member.type.inferredType
                storeInitialValue(fa, statements: &statements, arrayDepth: arrayDepth)
            }

        case .atomic:
            let callee = ASTExpression(span: .empty, kind: .identifier(ASTIdentifier("atomicStore")))
            callee.inferredType = shaderModule.types.voidType
            let ptrExpr = ASTExpression(span: .empty, kind: .unary(expr: target, op: .addressOf))
            ptrExpr.inferredType = shaderModule.types.voidType
            let valExpr = ASTExpression(span: .empty, kind: .abstractIntegerLiteral(0))
            valExpr.inferredType = shaderModule.types.abstractIntType
            let call = ASTExpression(span: .empty, kind: .call(ASTCallExpressionData(target: callee, arguments: [ptrExpr, valExpr])))
            call.inferredType = shaderModule.types.voidType
            statements.append(ASTStatement(span: .empty, kind: .call(call)))

        default:
            emitZeroInit()
        }
    }

    // MARK: - Reading Globals & Types

    private func readVariable(_ ident: ASTIdentifier) throws -> RewriteGlobal? {
        let key = ident.exact
        if defs.contains(key) { return nil }
        guard let global = globals[key] else { return nil }
        if global.declaration.flavor == .const { return nil }
        if reads.insert(ident.id) {
            let savedTopLevel = isTopLevelExpression
            isTopLevelExpression = true
            defer { isTopLevelExpression = savedTopLevel }
            if let tn = global.declaration.typeName { try visitTypeExpr(tn) }
            if let initExpr = global.declaration.initializer { _ = try pack(.unpacked, initExpr) }
            try recordTypeReads(global.declaration.storeType)
        }
        return global
    }

    private func recordTypeReads(_ type: WGSLType?) throws {
        guard let type else { return }
        switch type.kind {
        case .array(let elem, let size):
            if case .override(let szExpr) = size {
                _ = try pack(.unpacked, szExpr)
            }
            try recordTypeReads(elem)
        case .buffer(.override(let szExpr)):
            _ = try pack(.unpacked, szExpr)
        case .reference(_, _, let elem, _):
            try recordTypeReads(elem)
        case .pointer(_, _, let elem):
            try recordTypeReads(elem)
        case .atomic(let elem):
            try recordTypeReads(elem)
        default:
            break
        }
    }
}
