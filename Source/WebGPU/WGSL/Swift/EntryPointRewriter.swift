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

final class EntryPointRewriter {
    private struct MemberOrParameter {
        var name: ASTIdentifier
        var type: ASTExpression
        var attributes: [ASTAttribute]
    }

    private struct BuiltinMemberOrParameter {
        var item: MemberOrParameter
        var builtin: Builtin
    }

    private let stage: ShaderStage
    private let shaderModule: SwiftWGSLShaderModule
    private let function: ASTFunction

    private var builtins: [BuiltinMemberOrParameter] = []
    private var parameters: [MemberOrParameter] = []
    private var materializations: [ASTStatement] = []
    private var structType: WGSLType? = nil
    private var structTypeName: String = ""
    private var structParameterName: String = ""
    private var builtinID: UInt32 = 0
    var usesWorkgroupIndex: Bool = false
    var usesGlobalInvocationIndex: Bool = false

    init(shaderModule: SwiftWGSLShaderModule, function: ASTFunction, stage: ShaderStage) {
        self.shaderModule = shaderModule
        self.function = function
        self.stage = stage
    }

    static func rewriteAll(_ shaderModule: SwiftWGSLShaderModule, pipelineLayouts: [String: WGSLPipelineLayout?]) {
        var outputStructs: [String: WGSLType] = [:]
        for ep in shaderModule.callGraph.entrypoints {
            if pipelineLayouts[ep.originalName] == nil { continue }
            let rewriter = EntryPointRewriter(shaderModule: shaderModule, function: ep.function, stage: ep.stage)
            rewriter.rewrite(outputStructs: &outputStructs)
            ep.usesWorkgroupIndex = rewriter.usesWorkgroupIndex
            ep.usesGlobalInvocationIndex = rewriter.usesGlobalInvocationIndex
        }
    }

    private func rewrite(outputStructs: inout [String: WGSLType]) {
        structTypeName = "__\(function.name.id)_inT"
        structParameterName = "__\(function.name.id)_in"

        collectParameters()
        checkReturnType(outputStructs: &outputStructs)
        appendBuiltins()

        if !parameters.isEmpty {
            constructInputStruct()
            let typeExpr = ASTExpression(span: .empty, kind: .identifier(ASTIdentifier(structTypeName)))
            typeExpr.inferredType = structType
            let param = ASTParameter(
                span: .empty,
                name: ASTIdentifier(structParameterName),
                typeName: typeExpr,
                attributes: [],
                role: .stageIn
            )
            function.parameters.append(param)
        }

        function.body.statements.insert(contentsOf: materializations, at: 0)
    }

    private func collectParameters() {
        let origParams = function.parameters
        function.parameters.removeAll()
        for param in origParams {
            var path: [String] = []
            visit(&path, MemberOrParameter(name: param.name, type: param.typeName, attributes: param.attributes))
        }
    }

    private func checkReturnType(outputStructs: inout [String: WGSLType]) {
        if stage == .compute { return }
        guard let retExpr = function.returnType else { return }

        if case .identifier = retExpr.kind, let t = retExpr.inferredType, case .structure(let structure, _) = t.kind {
            let role: ASTStructureRole = (stage == .fragment) ? .fragmentOutput : .vertexOutput
            let suffix = (stage == .fragment) ? "FragmentOutput" : "VertexOutput"
            let returnStructName = "__\(structure.name.id)_\(suffix)"
            let returnStructType: WGSLType
            if let existing = outputStructs[returnStructName] {
                returnStructType = existing
            } else {
                let returnStruct = ASTStructure(span: .empty, name: ASTIdentifier(returnStructName), members: structure.members, role: role)
                shaderModule.declarations.append(.structure(returnStruct))
                let createdType = shaderModule.types.structType(structure: returnStruct)
                outputStructs[returnStructName] = createdType
                returnStructType = createdType
            }
            retExpr.kind = .identifier(ASTIdentifier(returnStructName))
            retExpr.inferredType = returnStructType
            return
        }

        if (stage != .fragment && stage != .vertex) || function.returnAttributes.isEmpty {
            return
        }

        let stageName = (stage == .fragment) ? "Fragment" : "Vertex"
        let returnStructName = "__\(function.name.id)_\(stageName)Output"
        let fieldType = ASTExpression(span: .empty, kind: .identifier(ASTIdentifier("__type")))
        fieldType.inferredType = retExpr.inferredType
        let member = ASTStructureMember(
            span: .empty,
            name: ASTIdentifier("__value"),
            type: fieldType,
            attributes: function.returnAttributes
        )
        let role: ASTStructureRole = (stage == .fragment) ? .fragmentOutputWrapper : .vertexOutputWrapper
        let returnStruct = ASTStructure(span: .empty, name: ASTIdentifier(returnStructName), members: [member], role: role)
        shaderModule.declarations.append(.structure(returnStruct))
        retExpr.kind = .identifier(ASTIdentifier(returnStructName))
        retExpr.inferredType = shaderModule.types.structType(structure: returnStruct)
    }

    private func constructInputStruct() {
        let structMembers = parameters.map { param in
            ASTStructureMember(span: .empty, name: param.name, type: param.type, attributes: param.attributes)
        }
        let role: ASTStructureRole =
            switch stage {
            case .compute: .computeInput
            case .vertex: .vertexInput
            case .fragment: .fragmentInput
            }
        let structure = ASTStructure(span: .empty, name: ASTIdentifier(structTypeName), members: structMembers, role: role)
        shaderModule.declarations.append(.structure(structure))
        structType = shaderModule.types.structType(structure: structure)
    }

    private func materialize(_ path: inout [String], _ data: MemberOrParameter, isBuiltin: Bool, builtinName: String? = nil) {
        let rhs: ASTExpression
        if isBuiltin, let builtinName {
            rhs = ASTExpression(span: .empty, kind: .identifier(ASTIdentifier(builtinName)))
        } else {
            let base = ASTExpression(span: .empty, kind: .identifier(ASTIdentifier(structParameterName)))
            rhs = ASTExpression(span: .empty, kind: .fieldAccess(base: base, fieldName: data.name, originalFieldName: data.name))
        }

        if path.isEmpty {
            let variable = ASTVariable(span: .empty, flavor: .var, name: data.name, typeName: data.type, initializer: rhs)
            materializations.append(ASTStatement(span: .empty, kind: .variable(variable)))
            return
        }

        path.append(data.name.id)
        var lhs = ASTExpression(span: .empty, kind: .identifier(ASTIdentifier(path[0])))
        for i in 1..<path.count {
            let fieldIdent = ASTIdentifier(path[i])
            lhs = ASTExpression(span: .empty, kind: .fieldAccess(base: lhs, fieldName: fieldIdent, originalFieldName: fieldIdent))
        }
        path.removeLast()
        materializations.append(ASTStatement(span: .empty, kind: .assignment(lhs: lhs, rhs: rhs)))
    }

    private func visit(_ path: inout [String], _ data: MemberOrParameter) {
        if let t = data.type.inferredType, case .structure(let structure, _) = t.kind {
            let variable = ASTVariable(span: .empty, flavor: .var, name: data.name, typeName: data.type)
            materializations.append(ASTStatement(span: .empty, kind: .variable(variable)))
            path.append(data.name.id)
            for member in structure.members {
                visit(&path, MemberOrParameter(name: member.name, type: member.type, attributes: member.attributes))
            }
            path.removeLast()
            return
        }

        var foundBuiltin: Builtin? = nil
        for attr in data.attributes {
            if case .builtin(let b, _) = attr.kind {
                foundBuiltin = b
                break
            }
        }

        if let builtin = foundBuiltin {
            if builtin == .workgroupIndex {
                usesWorkgroupIndex = true
                materialize(&path, data, isBuiltin: true, builtinName: "__wgslWorkgroupIndex")
                return
            }
            if builtin == .globalInvocationIndex {
                usesGlobalInvocationIndex = true
                materialize(&path, data, isBuiltin: true, builtinName: "__wgslGlobalInvocationIndex")
                return
            }
            if !path.isEmpty {
                let bName = "__builtin\(builtinID)"
                builtinID += 1
                materialize(&path, data, isBuiltin: true, builtinName: bName)
                builtins.append(
                    BuiltinMemberOrParameter(
                        item: MemberOrParameter(name: ASTIdentifier(bName), type: data.type, attributes: data.attributes),
                        builtin: builtin
                    )
                )
                return
            }
            builtins.append(BuiltinMemberOrParameter(item: data, builtin: builtin))
            return
        }

        materialize(&path, data, isBuiltin: false)
        parameters.append(data)
    }

    private func appendBuiltins() {
        if usesWorkgroupIndex || usesGlobalInvocationIndex {
            let u32Type = shaderModule.types.u32Type
            let vec3uType = shaderModule.types.vectorType(size: 3, element: u32Type)

            func ensureBuiltin(_ targetBuiltin: Builtin, defaultName: String, paramType: WGSLType) -> String {
                for existing in builtins where existing.builtin == targetBuiltin {
                    return existing.item.name.id
                }
                let typeExpr = ASTExpression(span: .empty, kind: .identifier(ASTIdentifier(defaultName)))
                typeExpr.inferredType = paramType
                let attr = ASTAttribute(span: .empty, kind: .builtin(targetBuiltin, .any))
                builtins.append(
                    BuiltinMemberOrParameter(
                        item: MemberOrParameter(name: ASTIdentifier(defaultName), type: typeExpr, attributes: [attr]),
                        builtin: targetBuiltin
                    )
                )
                return defaultName
            }

            func makeVecComp(_ vecName: String, _ comp: String) -> ASTExpression {
                let base = ASTExpression(span: .empty, kind: .identifier(ASTIdentifier(vecName)))
                base.inferredType = vec3uType
                let cIdent = ASTIdentifier(comp)
                let acc = ASTExpression(span: .empty, kind: .fieldAccess(base: base, fieldName: cIdent, originalFieldName: cIdent))
                acc.inferredType = u32Type
                return acc
            }

            func makeBin(_ lhs: ASTExpression, _ rhs: ASTExpression, _ op: ASTBinaryOperation) -> ASTExpression {
                let bin = ASTExpression(span: .empty, kind: .binary(lhs: lhs, rhs: rhs, op: op))
                bin.inferredType = u32Type
                return bin
            }

            let numWgName = ensureBuiltin(.numWorkgroups, defaultName: "__wgslNumWorkgroups", paramType: vec3uType)
            var linearIndexStmts: [ASTStatement] = []

            if usesWorkgroupIndex {
                let wgIdName = ensureBuiltin(.workgroupId, defaultName: "__wgslWorkgroupId", paramType: vec3uType)
                let zMulY = makeBin(makeVecComp(wgIdName, "z"), makeVecComp(numWgName, "y"), .multiply)
                let plusY = makeBin(zMulY, makeVecComp(wgIdName, "y"), .add)
                let mulX = makeBin(plusY, makeVecComp(numWgName, "x"), .multiply)
                let wgIndexExpr = makeBin(mulX, makeVecComp(wgIdName, "x"), .add)

                let u32TypeExpr = ASTExpression(span: .empty, kind: .identifier(ASTIdentifier("u32")))
                u32TypeExpr.inferredType = u32Type
                let wgIndexVar = ASTVariable(
                    span: .empty,
                    flavor: .var,
                    name: ASTIdentifier("__wgslWorkgroupIndex"),
                    typeName: u32TypeExpr,
                    initializer: wgIndexExpr
                )
                linearIndexStmts.append(ASTStatement(span: .empty, kind: .variable(wgIndexVar)))
            }

            if usesGlobalInvocationIndex {
                let gidName = ensureBuiltin(.globalInvocationId, defaultName: "__wgslGlobalInvocationId", paramType: vec3uType)
                let tptgName = ensureBuiltin(.threadsPerThreadgroup, defaultName: "__wgslThreadsPerThreadgroup", paramType: vec3uType)

                let gridSizeX = makeBin(makeVecComp(numWgName, "x"), makeVecComp(tptgName, "x"), .multiply)
                let gridSizeY = makeBin(makeVecComp(numWgName, "y"), makeVecComp(tptgName, "y"), .multiply)
                let gidZMulGridY = makeBin(makeVecComp(gidName, "z"), gridSizeY, .multiply)
                let plusGidY = makeBin(gidZMulGridY, makeVecComp(gidName, "y"), .add)
                let mulGridX = makeBin(plusGidY, gridSizeX, .multiply)
                let globalIndexExpr = makeBin(mulGridX, makeVecComp(gidName, "x"), .add)

                let u32TypeExpr = ASTExpression(span: .empty, kind: .identifier(ASTIdentifier("u32")))
                u32TypeExpr.inferredType = u32Type
                let globalIndexVar = ASTVariable(
                    span: .empty,
                    flavor: .var,
                    name: ASTIdentifier("__wgslGlobalInvocationIndex"),
                    typeName: u32TypeExpr,
                    initializer: globalIndexExpr
                )
                linearIndexStmts.append(ASTStatement(span: .empty, kind: .variable(globalIndexVar)))
            }

            materializations.insert(contentsOf: linearIndexStmts, at: 0)
        }

        for b in builtins {
            let param = ASTParameter(
                span: .empty,
                name: b.item.name,
                typeName: b.item.type,
                attributes: b.item.attributes,
                role: .userDefined
            )
            param.builtin = b.builtin
            function.parameters.append(param)
        }
    }
}
