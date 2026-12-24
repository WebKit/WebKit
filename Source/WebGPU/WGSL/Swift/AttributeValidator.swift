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

private enum BufferOrigin {
    case fixedSize(UInt32)
    case overrideSize(ASTExpression)
    case parameter(UInt32)
    case unsizedGlobal(ASTVariable)
}

private struct BufferPointerCallEdge {
    let caller: ASTFunction
    let callee: ASTFunction
    let calleeParameterIndex: UInt32
    let origin: BufferOrigin
}

struct AttributeValidator {
    private let shaderModule: SwiftWGSLShaderModule
    private var currentFunction: ASTFunction? = nil
    private var functions: [ASTFunction] = []
    private var bufferPointerCallEdges: [BufferPointerCallEdge] = []
    private var globalVarsByName: [ExactString: ASTVariable] = [:]
    private var functionsByName: [ExactString: ASTFunction] = [:]
    private var hasSizeOrAlignmentAttributes: Bool = false
    private var scopes: [[ExactString: BufferOrigin?]] = []

    init(shaderModule: SwiftWGSLShaderModule) {
        self.shaderModule = shaderModule
    }

    static func validate(_ shaderModule: SwiftWGSLShaderModule) -> FailedCheck? {
        var validator = AttributeValidator(shaderModule: shaderModule)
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
    private mutating func pushScope() {
        if shaderModule.usesBufferView {
            scopes.append([:])
        }
    }

    @inline(__always)
    private mutating func popScope() {
        if shaderModule.usesBufferView {
            scopes.removeLast()
        }
    }

    @inline(__always)
    private mutating func introduceOrigin(_ name: String, _ origin: BufferOrigin?) {
        if !shaderModule.usesBufferView { return }
        scopes[scopes.count - 1].updateValue(origin, forKey: ExactString(name))
    }

    @inline(__always)
    private func readOrigin(_ name: String) -> BufferOrigin? {
        if !shaderModule.usesBufferView { return nil }
        let key = ExactString(name)
        for i in stride(from: scopes.count - 1, through: 0, by: -1) {
            if let entry = scopes[i][key] {
                return entry
            }
        }
        return nil
    }

    private mutating func run() throws {
        if shaderModule.usesBufferView {
            scopes.append([:])
            for decl in shaderModule.declarations {
                switch decl {
                case .variable(let v):
                    globalVarsByName[v.name.exact] = v
                case .function(let fn):
                    functions.append(fn)
                    functionsByName[fn.name.exact] = fn
                default:
                    break
                }
            }
        }

        for directive in shaderModule.directives {
            try visitDirective(directive)
        }

        for decl in shaderModule.declarations {
            switch decl {
            case .function(let fn): try visitFunction(fn)
            case .variable(let v): try visitVariable(v)
            case .structure(let s): try visitStructure(s)
            case .typeAlias, .constAssert: break
            }
        }

        if shaderModule.usesBufferView {
            try propagateParamBufferViewChecks()
        }
    }

    private func visitDirective(_ directive: ASTDirective) throws {
        let d = directive.diagnostic
        if let existing = shaderModule.diagnostics.severity(for: d.triggeringRule), existing != d.severity {
            throw CompilationMessage("conflicting diagnostic directive", directive.span)
        }
        shaderModule.diagnostics.setSeverity(for: d.triggeringRule, d.severity)
    }

    private mutating func visitFunction(_ function: ASTFunction) throws {
        for attr in function.attributes {
            switch attr.kind {
            case .mustUse:
                if function.returnType == nil {
                    throw CompilationMessage("@must_use can only be applied to functions that return a value", attr.span)
                }
                try setFlag(attr.span, &function.mustUse)
            case .stage(let stage):
                try updateOptional(attr.span, &function.stage, stage)
            case .workgroupSize(let x, let y, let z):
                if let cv = x.constantValue, cv.integerValue < 1 {
                    throw CompilationMessage("@workgroup_size argument must be at least 1", x.span)
                }
                if let y, let cv = y.constantValue, cv.integerValue < 1 {
                    throw CompilationMessage("@workgroup_size argument must be at least 1", y.span)
                }
                if let z, let cv = z.constantValue, cv.integerValue < 1 {
                    throw CompilationMessage("@workgroup_size argument must be at least 1", z.span)
                }
                try updateOptional(attr.span, &function.workgroupSize, ASTWorkgroupSize(x: x, y: y, z: z))
            case .diagnostic:
                _ = try parseDiagnostic(&function.diagnostics, attr)
            default:
                throw CompilationMessage("invalid attribute for function declaration", attr.span)
            }
        }

        if function.workgroupSize != nil && function.stage != .compute {
            throw CompilationMessage("@workgroup_size must only be applied to compute shader entry point function", function.span)
        }

        for attr in function.returnAttributes {
            if try parseBuiltin(function: function, &function.returnTypeBuiltin, attr) { continue }
            if try parseInterpolate(&function.returnTypeInterpolation, attr) { continue }
            if try parseInvariant(&function.returnTypeInvariant, attr) { continue }
            if try parseLocation(function: function, &function.returnTypeLocation, attr, declarationType: function.returnType?.inferredType)
            {
                continue
            }
            throw CompilationMessage("invalid attribute for function return type", attr.span)
        }

        if let retExpr = function.returnType {
            try validateInterpolation(retExpr.span, function.returnTypeInterpolation, function.returnTypeLocation)
            try validateInvariant(retExpr.span, function.returnTypeBuiltin, function.returnTypeInvariant)
        }

        currentFunction = function
        defer { currentFunction = nil }

        pushScope()
        defer { popScope() }
        for (i, param) in function.parameters.enumerated() {
            var origin: BufferOrigin? = nil
            if let pType = param.typeName.inferredType, case .pointer(_, _, let elem) = pType.kind, case .buffer(let sz) = elem.kind {
                switch sz {
                case .constant(let n): origin = .fixedSize(n)
                case .override(let e): origin = .overrideSize(e)
                case .unsized: origin = .parameter(UInt32(i))
                }
            }
            introduceOrigin(param.name.id, origin)
            try visitParameter(param)
        }
        try visitCompoundData(function.body)
    }

    private func visitParameter(_ param: ASTParameter) throws {
        for attr in param.attributes {
            if try parseBuiltin(function: currentFunction, &param.builtin, attr) { continue }
            if try parseInterpolate(&param.interpolation, attr) { continue }
            if try parseInvariant(&param.invariant, attr) { continue }
            if try parseLocation(function: currentFunction, &param.location, attr, declarationType: param.typeName.inferredType) {
                continue
            }
            throw CompilationMessage("invalid attribute for function parameter", attr.span)
        }
        try validateInterpolation(param.span, param.interpolation, param.location)
        try validateInvariant(param.span, param.builtin, param.invariant)
    }

    private mutating func visitVariable(_ variable: ASTVariable) throws {
        let isResource: Bool = {
            guard let space = variable.addressSpace else { return false }
            return space == .handle || space == .storage || space == .uniform
        }()

        for attr in variable.attributes {
            switch attr.kind {
            case .binding(let expr):
                if !isResource {
                    throw CompilationMessage("@binding attribute must only be applied to resource variables", attr.span)
                }
                guard let cv = expr.constantValue else {
                    throw CompilationMessage("@binding attribute must only be applied to resource variables", attr.span)
                }
                let val = cv.integerValue
                if val < 0 {
                    throw CompilationMessage("@binding value must be non-negative", attr.span)
                }
                try updateOptional(attr.span, &variable.binding, UInt32(val))

            case .group(let expr):
                if !isResource {
                    throw CompilationMessage("@group attribute must only be applied to resource variables", attr.span)
                }
                guard let cv = expr.constantValue else {
                    throw CompilationMessage("@group attribute must only be applied to resource variables", attr.span)
                }
                let val = cv.integerValue
                if val < 0 {
                    throw CompilationMessage("@group value must be non-negative", attr.span)
                }
                try updateOptional(attr.span, &variable.group, UInt32(val))

            case .id(let expr):
                if variable.flavor != .override {
                    throw CompilationMessage("@id attribute must only be applied to override variables", attr.span)
                }
                guard let cv = expr.constantValue else {
                    throw CompilationMessage("@id constant value is missing", attr.span)
                }
                let idVal = cv.integerValue
                if idVal < 0 {
                    throw CompilationMessage("@id value must be non-negative", attr.span)
                }
                if idVal > Int64(UInt16.max) {
                    throw CompilationMessage("@id value must be between 0 and 65535", attr.span)
                }
                let uintId = UInt32(idVal)
                if shaderModule.pipelineOverrideIDs.contains(uintId) {
                    throw CompilationMessage("@id value must be unique", attr.span)
                }
                try updateOptional(attr.span, &variable.id, uintId)
                shaderModule.pipelineOverrideIDs.insert(uintId)

            default:
                throw CompilationMessage("invalid attribute for variable declaration", attr.span)
            }
        }

        if isResource && (variable.group == nil || variable.binding == nil) {
            throw CompilationMessage("resource variables require @group and @binding attributes", variable.span)
        }

        if isResource || variable.addressSpace == .immediate, let storeType = variable.storeType {
            try validateAlignment(variable.span, storeType)
        }

        if let initExpr = variable.initializer {
            try visitExpression(initExpr)
            if currentFunction != nil {
                if variable.flavor == .let, let st = variable.storeType, case .pointer = st.kind {
                    introduceOrigin(variable.name.id, resolveBufferOrigin(initExpr))
                } else {
                    introduceOrigin(variable.name.id, nil)
                }
            }
        } else if currentFunction != nil {
            introduceOrigin(variable.name.id, nil)
        }
    }

    private func validateAlignment(_ span: SourceSpan, _ type: WGSLType) throws {
        if case .array(let elem, _) = type.kind {
            let stride = type.arrayStride()
            let elemAlign = UInt64(elem.alignment())
            if stride % elemAlign != 0 {
                throw CompilationMessage(
                    "array must have a stride multiple of \(elemAlign) bytes, but has a stride of \(stride) bytes",
                    span
                )
            }
            try validateAlignment(span, elem)
        }

        if case .structure(let structure, _) = type.kind {
            for member in structure.members {
                guard let mType = member.type.inferredType else { continue }
                try validateAlignment(member.span, mType)
                if member.offset % mType.alignment() != 0 {
                    throw CompilationMessage(
                        "offset of struct member \(structure.name.id)::\(member.name.id) must be a multiple of \(mType.alignment()) bytes, but its offset is \(member.offset) bytes",
                        member.span
                    )
                }
            }
        }
    }

    private mutating func visitStructure(_ structure: ASTStructure) throws {
        for member in structure.members {
            try visitStructureMember(member)
        }
        try validateBlendSrc(structure)

        structure.hasSizeOrAlignmentAttributes = hasSizeOrAlignmentAttributes
        hasSizeOrAlignmentAttributes = false

        var previousSize: UInt32 = 0
        var alignment: UInt32 = 0
        var size: UInt32 = 0
        var sizeOverflowed = false
        var previousMember: ASTStructureMember? = nil

        for member in structure.members {
            guard let type = member.type.inferredType else { continue }
            let fieldAlignment: UInt32
            if let a = member.alignment {
                fieldAlignment = a
            } else {
                fieldAlignment = type.alignment()
                member.alignment = fieldAlignment
            }

            let typeSize = type.size()
            let fieldSize: UInt32
            if let s = member.size {
                fieldSize = s
            } else {
                fieldSize = typeSize
                member.size = fieldSize
            }

            let currentSize = sizeOverflowed ? UInt32.max : size
            let offset: UInt32
            if sizeOverflowed {
                offset = currentSize
            } else {
                let rounded = roundUpToMultipleOf(UInt64(fieldAlignment), UInt64(currentSize))
                offset = rounded > UInt64(UInt32.max) ? UInt32.max : UInt32(rounded)
            }

            member.offset = offset
            alignment = max(alignment, fieldAlignment)

            let (newSize, addOverflow) = offset.addingReportingOverflow(fieldSize)
            if addOverflow {
                size = UInt32.max
                sizeOverflowed = true
            } else {
                size = newSize
                sizeOverflowed = false
            }

            if let prev = previousMember {
                prev.padding = offset &- previousSize
            }
            previousMember = member

            let (nextPrevSize, prevOverflow) = offset.addingReportingOverflow(typeSize)
            previousSize = prevOverflow ? currentSize : nextPrevSize
        }

        let finalSize: UInt32
        if sizeOverflowed {
            finalSize = UInt32.max
        } else {
            let rounded = roundUpToMultipleOf(UInt64(alignment), UInt64(size))
            finalSize = rounded > UInt64(UInt32.max) ? UInt32.max : UInt32(rounded)
        }
        previousMember?.padding = finalSize &- previousSize
        structure.alignment = alignment
        structure.size = finalSize
    }

    private mutating func visitStructureMember(_ member: ASTStructureMember) throws {
        for attr in member.attributes {
            if try parseBuiltin(function: nil, &member.builtin, attr) { continue }
            if try parseInterpolate(&member.interpolation, attr) { continue }
            if try parseInvariant(&member.invariant, attr) { continue }
            if try parseLocation(function: nil, &member.location, attr, declarationType: member.type.inferredType) { continue }

            switch attr.kind {
            case .blendSrc(let expr):
                if !shaderModule.enabledExtensions.contains(.dualSourceBlending) {
                    throw CompilationMessage("@blend_src requires the 'dual_source_blending' extension to be enabled", attr.span)
                }
                guard let cv = expr.constantValue else {
                    throw CompilationMessage("@blend_src constant value is missing", attr.span)
                }
                let val = cv.integerValue
                if val < 0 || val > 1 {
                    throw CompilationMessage("@blend_src value must be either 0 or 1", attr.span)
                }
                try updateOptional(attr.span, &member.blendSrc, UInt32(val))

            case .size(let expr):
                hasSizeOrAlignmentAttributes = true
                guard let mType = member.type.inferredType else { continue }
                if !mType.hasCreationFixedFootprint {
                    throw CompilationMessage(
                        "@size can only be applied to members that have a type with a size that is fully determined at shader creation time.",
                        attr.span
                    )
                }
                guard let cv = expr.constantValue else {
                    throw CompilationMessage("@size constant value is not found", attr.span)
                }
                let val = cv.integerValue
                if val < 0 {
                    throw CompilationMessage("@size value must be non-negative", attr.span)
                }
                if val < Int64(mType.size()) {
                    throw CompilationMessage("@size value must be at least the byte-size of the type of the member", attr.span)
                }
                try updateOptional(attr.span, &member.size, UInt32(val))

            case .align(let expr):
                hasSizeOrAlignmentAttributes = true
                guard let cv = expr.constantValue else {
                    throw CompilationMessage("@align constant value does not exist", attr.span)
                }
                let val = cv.integerValue
                if val < 1 {
                    throw CompilationMessage("@align value must be positive", attr.span)
                }
                let uVal = UInt32(truncatingIfNeeded: val)
                if uVal == 0 || (uVal & (uVal - 1)) != 0 || val > Int64(UInt32.max) {
                    throw CompilationMessage("@align value must be a power of two", attr.span)
                }
                if let mType = member.type.inferredType, val % Int64(mType.alignment()) != 0 {
                    throw CompilationMessage(
                        "@align attribute \(val) of struct member is not a multiple of the type's alignment \(mType.alignment())",
                        attr.span
                    )
                }
                try updateOptional(attr.span, &member.alignment, uVal)

            default:
                throw CompilationMessage("invalid attribute for structure member", attr.span)
            }
        }

        try validateInterpolation(member.span, member.interpolation, member.location)
        try validateInvariant(member.span, member.builtin, member.invariant)
    }

    private func validateBlendSrc(_ structure: ASTStructure) throws {
        var blendSrc0: ASTStructureMember? = nil
        var blendSrc1: ASTStructureMember? = nil
        var locationCount = 0

        for member in structure.members {
            if member.location != nil {
                locationCount += 1
            }
            guard let blendSrc = member.blendSrc else { continue }
            if member.location != 0 {
                throw CompilationMessage("@blend_src can only be used on a structure member with @location(0)", member.span)
            }
            if blendSrc == 0 {
                if blendSrc0 != nil {
                    throw CompilationMessage("@blend_src(0) appears multiple times in structure '\(structure.name.id)'", member.span)
                }
                blendSrc0 = member
            } else {
                if blendSrc1 != nil {
                    throw CompilationMessage("@blend_src(1) appears multiple times in structure '\(structure.name.id)'", member.span)
                }
                blendSrc1 = member
            }
        }

        if blendSrc0 == nil && blendSrc1 == nil { return }

        guard let m0 = blendSrc0, let m1 = blendSrc1, locationCount == 2 else {
            throw CompilationMessage(
                "structure '\(structure.name.id)' uses @blend_src, so it must contain exactly two members with @location: @location(0) @blend_src(0) and @location(0) @blend_src(1)",
                structure.span
            )
        }
        if m0.type.inferredType !== m1.type.inferredType {
            throw CompilationMessage(
                "the members with @blend_src(0) and @blend_src(1) in structure '\(structure.name.id)' must have the same type",
                structure.span
            )
        }
    }

    // MARK: - Statements & Expressions

    private mutating func visitCompoundData(_ data: ASTCompoundStatementData) throws {
        for attr in data.attributes {
            if try parseDiagnostic(&data.diagnostics, attr) { continue }
            throw CompilationMessage("invalid attribute for compound statement", attr.span)
        }
        pushScope()
        defer { popScope() }
        for stmt in data.statements {
            try visitStatement(stmt)
        }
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
            for attr in data.attributes {
                if try parseDiagnostic(&stmt.diagnostics, attr) { continue }
                throw CompilationMessage("invalid attribute for `for` statement", attr.span)
            }
            pushScope()
            defer { popScope() }
            if let i = data.initializer { try visitStatement(i) }
            if let t = data.test { try visitExpression(t) }
            if let u = data.update { try visitStatement(u) }
            try visitCompoundData(data.body)
        case .if(let test, let trueBody, let falseBody, let attrs):
            for attr in attrs {
                if try parseDiagnostic(&stmt.diagnostics, attr) { continue }
                throw CompilationMessage("invalid attribute for `if` statement", attr.span)
            }
            try visitExpression(test)
            try visitCompoundData(trueBody)
            if let falseBody { try visitStatement(falseBody) }
        case .loop(let data):
            for attr in data.attributes {
                if try parseDiagnostic(&stmt.diagnostics, attr) { continue }
                throw CompilationMessage("invalid attribute for `loop` statement", attr.span)
            }
            for attr in data.bodyAttributes {
                if try parseDiagnostic(&data.bodyDiagnostics, attr) { continue }
                throw CompilationMessage("invalid attribute for `loop` body", attr.span)
            }
            pushScope()
            defer { popScope() }
            for s in data.body { try visitStatement(s) }
            if let cont = data.continuing {
                for attr in cont.attributes {
                    if try parseDiagnostic(&cont.diagnostics, attr) { continue }
                    throw CompilationMessage("invalid attribute for `continuing` body", attr.span)
                }
                pushScope()
                defer { popScope() }
                for s in cont.body { try visitStatement(s) }
                if let bif = cont.breakIf { try visitExpression(bif) }
            }
        case .phonyAssignment(let rhs):
            try visitExpression(rhs)
        case .return(let expr):
            if let expr { try visitExpression(expr) }
        case .switch(let data):
            for attr in data.attributes {
                if try parseDiagnostic(&stmt.diagnostics, attr) { continue }
                throw CompilationMessage("invalid attribute for `switch` statement", attr.span)
            }
            for attr in data.bodyAttributes {
                if try parseDiagnostic(&data.bodyDiagnostics, attr) { continue }
                throw CompilationMessage("invalid attribute for `switch` body", attr.span)
            }
            try visitExpression(data.value)
            for clause in data.clauses {
                for sel in clause.selectors { try visitExpression(sel) }
                try visitCompoundData(clause.body)
            }
            for sel in data.defaultClause.selectors { try visitExpression(sel) }
            try visitCompoundData(data.defaultClause.body)
        case .variable(let v):
            try visitVariable(v)
        case .while(let attrs, let test, let body):
            for attr in attrs {
                if try parseDiagnostic(&stmt.diagnostics, attr) { continue }
                throw CompilationMessage("invalid attribute for compound statement", attr.span)
            }
            try visitExpression(test)
            try visitCompoundData(body)
        }
    }

    @inline(__always)
    private mutating func visitExpression(_ expr: ASTExpression) throws {
        if !shaderModule.usesBufferView || expr.isLiteral || expr.isIdentifier { return }
        switch expr.kind {
        case .boolLiteral, .abstractIntegerLiteral, .signed32Literal, .unsigned32Literal,
            .abstractFloatLiteral, .float32Literal, .float16Literal, .identifier:
            break
        case .binary(let l, let r, _):
            try visitExpression(l)
            try visitExpression(r)
        case .unary(let e, _):
            try visitExpression(e)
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
        case .call(let callData):
            try visitExpression(callData.target)
            for arg in callData.arguments { try visitExpression(arg) }
            guard let fn = currentFunction else { return }

            if callData.isBufferViewCall {
                guard case .elaboratedType(_, let tArgs) = callData.target.kind else { preconditionFailure() }
                let isArrayView = callData.isBufferArrayViewCall
                guard let viewType = tArgs[0].inferredType else { return }
                try validateAlignment(expr.span, viewType)

                var arrayOffset: UInt32 = 0
                var arrayStride: UInt64 = 0
                if isArrayView {
                    if case .array = viewType.kind {
                        arrayStride = viewType.arrayStride()
                    } else if case .structure(let st, _) = viewType.kind, let last = st.members.last,
                        let lastType = last.type.inferredType
                    {
                        arrayOffset = last.offset
                        arrayStride = lastType.arrayStride()
                    }
                }

                let check = BufferViewCheck(
                    minBytes: viewType.minBufferViewSize,
                    requiredAlign: viewType.alignment(),
                    arrayOffset: arrayOffset,
                    arrayStride: arrayStride,
                    isArrayView: isArrayView,
                    offsetExpr: callData.arguments[1],
                    sizeExpr: isArrayView ? callData.arguments[2] : nil,
                    span: expr.span
                )

                try validateConstBufferViewCheck(fixedBufferSize: nil, check)

                guard let origin = resolveBufferOrigin(callData.arguments[0]) else { return }
                let fnKey = ObjectIdentifier(fn)
                switch origin {
                case .fixedSize(let sz):
                    try validateConstBufferViewCheck(fixedBufferSize: sz, check)
                    shaderModule.resolvedBufferViewChecks[fnKey, default: []]
                        .append(
                            ResolvedBufferViewCheck(fixedBufferSize: sz, overrideBufferSizeExpr: nil, check: check)
                        )
                case .overrideSize(let szExpr):
                    shaderModule.resolvedBufferViewChecks[fnKey, default: []]
                        .append(
                            ResolvedBufferViewCheck(fixedBufferSize: nil, overrideBufferSizeExpr: szExpr, check: check)
                        )
                case .parameter(let paramIdx):
                    shaderModule.resolvedBufferViewChecks[fnKey, default: []]
                        .append(
                            ResolvedBufferViewCheck(fixedBufferSize: nil, overrideBufferSizeExpr: nil, check: check)
                        )
                    shaderModule.paramBufferViewChecks[fnKey, default: []]
                        .append(
                            ParamBufferViewCheck(parameterIndex: paramIdx, check: check)
                        )
                case .unsizedGlobal(let gVar):
                    shaderModule.resolvedBufferViewChecks[fnKey, default: []]
                        .append(
                            ResolvedBufferViewCheck(fixedBufferSize: nil, overrideBufferSizeExpr: nil, check: check)
                        )
                    shaderModule.addUnsizedBufferMinSize(fn: fn, globalVar: gVar, minBytes: check.minBytes)
                }
                return
            }

            if case .identifier(let ident) = callData.target.kind, let callee = functionsByName[ident.exact] {
                for (argIndex, arg) in callData.arguments.enumerated() {
                    if let origin = resolveBufferOrigin(arg) {
                        bufferPointerCallEdges.append(
                            BufferPointerCallEdge(
                                caller: fn,
                                callee: callee,
                                calleeParameterIndex: UInt32(argIndex),
                                origin: origin
                            )
                        )
                    }
                }
            }
        }
    }

    // MARK: - Buffer Origin & Bounds Propagation

    private static func extractBufferSize(_ expr: ASTExpression) -> BufferSize? {
        if case .unary(let inner, .addressOf) = expr.kind,
            let t = inner.inferredType,
            case .reference(_, _, let elem, _) = t.kind,
            case .buffer(let sz) = elem.kind
        {
            return sz
        }
        if let t = expr.inferredType,
            case .pointer(_, _, let elem) = t.kind,
            case .buffer(let sz) = elem.kind
        {
            return sz
        }
        return nil
    }

    private func resolveBufferOrigin(_ expr: ASTExpression) -> BufferOrigin? {
        var current = expr
        while true {
            if case .identity(let inner) = current.kind {
                current = inner
                continue
            }
            if case .unary(var inner, .addressOf) = current.kind {
                while case .identity(let next) = inner.kind { inner = next }
                if case .unary(let derefTarget, .dereference) = inner.kind {
                    current = derefTarget
                    continue
                }
            }
            break
        }

        if case .identifier(let ident) = current.kind, let origin = readOrigin(ident.id) {
            return origin
        }

        guard let bufSize = Self.extractBufferSize(current) else {
            return nil
        }

        switch bufSize {
        case .constant(let n):
            return .fixedSize(n)
        case .override(let szExpr):
            return .overrideSize(szExpr)
        case .unsized:
            if case .unary(var inner, .addressOf) = current.kind {
                while case .identity(let next) = inner.kind { inner = next }
                if case .identifier(let ident) = inner.kind, let globalVar = globalVarsByName[ident.exact] {
                    return .unsizedGlobal(globalVar)
                }
            }
            return nil
        }
    }

    private func validateConstBufferViewCheck(fixedBufferSize: UInt32?, _ check: BufferViewCheck) throws {
        let bufferSize = fixedBufferSize.map { UInt64($0) }
        let rawOffset = check.offsetExpr?.constantValue?.integerValue
        let rawSize = check.isArrayView ? check.sizeExpr?.constantValue?.integerValue : nil
        if let err = SwiftWGSLShaderModule.validateBufferViewBounds(check, bufferSize: bufferSize, rawOffset: rawOffset, rawSize: rawSize) {
            throw err
        }
    }

    private func propagateParamBufferViewChecks() throws {
        if bufferPointerCallEdges.isEmpty { return }

        struct EdgeKey: Hashable {
            let fn: ObjectIdentifier
            let paramIdx: UInt32
        }
        struct ParamCheckKey: Hashable {
            let fn: ObjectIdentifier
            let paramIdx: UInt32
            let offsetExpr: ObjectIdentifier?
        }
        struct ResolvedCheckKey: Hashable {
            let fn: ObjectIdentifier
            let fixedSizePlusOne: UInt64
            let overrideExpr: ObjectIdentifier?
            let offsetExpr: ObjectIdentifier?
        }

        var incomingEdges: [EdgeKey: [Int]] = [:]
        for (i, edge) in bufferPointerCallEdges.enumerated() {
            incomingEdges[EdgeKey(fn: ObjectIdentifier(edge.callee), paramIdx: edge.calleeParameterIndex), default: []].append(i)
        }

        var worklist: [(function: ASTFunction, parameterIndex: UInt32, check: BufferViewCheck)] = []
        var seenParamChecks: Set<ParamCheckKey> = []
        var seenResolvedChecks: Set<ResolvedCheckKey> = []

        for fn in functions {
            let fnKey = ObjectIdentifier(fn)
            guard let checks = shaderModule.paramBufferViewChecks[fnKey] else { continue }
            for pc in checks {
                let key = ParamCheckKey(fn: fnKey, paramIdx: pc.parameterIndex, offsetExpr: pc.check.offsetExpr.map(ObjectIdentifier.init))
                if seenParamChecks.insert(key).inserted {
                    worklist.append((fn, pc.parameterIndex, pc.check))
                }
            }
        }

        var cursor = 0
        while cursor < worklist.count {
            let item = worklist[cursor]
            cursor += 1
            guard let edgeIndices = incomingEdges[EdgeKey(fn: ObjectIdentifier(item.function), paramIdx: item.parameterIndex)] else {
                continue
            }
            for edgeIdx in edgeIndices {
                let edge = bufferPointerCallEdges[edgeIdx]
                let callerKey = ObjectIdentifier(edge.caller)
                let offsetKey = item.check.offsetExpr.map(ObjectIdentifier.init)
                switch edge.origin {
                case .fixedSize(let sz):
                    try validateConstBufferViewCheck(fixedBufferSize: sz, item.check)
                    let rKey = ResolvedCheckKey(fn: callerKey, fixedSizePlusOne: UInt64(sz) + 1, overrideExpr: nil, offsetExpr: offsetKey)
                    if seenResolvedChecks.insert(rKey).inserted {
                        shaderModule.resolvedBufferViewChecks[callerKey, default: []]
                            .append(
                                ResolvedBufferViewCheck(fixedBufferSize: sz, overrideBufferSizeExpr: nil, check: item.check)
                            )
                    }
                case .overrideSize(let szExpr):
                    let rKey = ResolvedCheckKey(
                        fn: callerKey,
                        fixedSizePlusOne: 0,
                        overrideExpr: ObjectIdentifier(szExpr),
                        offsetExpr: offsetKey
                    )
                    if seenResolvedChecks.insert(rKey).inserted {
                        shaderModule.resolvedBufferViewChecks[callerKey, default: []]
                            .append(
                                ResolvedBufferViewCheck(fixedBufferSize: nil, overrideBufferSizeExpr: szExpr, check: item.check)
                            )
                    }
                case .parameter(let paramIdx):
                    let pKey = ParamCheckKey(fn: callerKey, paramIdx: paramIdx, offsetExpr: offsetKey)
                    if seenParamChecks.insert(pKey).inserted {
                        shaderModule.paramBufferViewChecks[callerKey, default: []]
                            .append(
                                ParamBufferViewCheck(parameterIndex: paramIdx, check: item.check)
                            )
                        worklist.append((edge.caller, paramIdx, item.check))
                    }
                case .unsizedGlobal(let gVar):
                    shaderModule.addUnsizedBufferMinSize(fn: edge.caller, globalVar: gVar, minBytes: item.check.minBytes)
                }
            }
        }
    }

    // MARK: - Attribute Parsers & Validators

    private func parseBuiltin(function: ASTFunction?, _ dest: inout Builtin?, _ attr: ASTAttribute) throws -> Bool {
        guard case .builtin(let builtin, _) = attr.kind else { return false }
        if let function, function.stage == nil {
            throw CompilationMessage("@builtin is not valid for non-entry point function types", attr.span)
        }
        try updateOptional(attr.span, &dest, builtin)
        return true
    }

    private func parseInterpolate(_ dest: inout Interpolation?, _ attr: ASTAttribute) throws -> Bool {
        guard case .interpolate(let interp) = attr.kind else { return false }
        try updateOptional(attr.span, &dest, interp)
        return true
    }

    private func parseInvariant(_ dest: inout Bool, _ attr: ASTAttribute) throws -> Bool {
        guard case .invariant = attr.kind else { return false }
        try setFlag(attr.span, &dest)
        return true
    }

    private func parseLocation(
        function: ASTFunction?,
        _ dest: inout UInt32?,
        _ attr: ASTAttribute,
        declarationType: WGSLType?
    ) throws -> Bool {
        guard case .location(let expr) = attr.kind else { return false }
        if let function, function.stage == nil {
            throw CompilationMessage("@location is not valid for non-entry point function types", attr.span)
        }
        if let function, function.stage == .compute {
            throw CompilationMessage("@location may not be used in the compute shader stage", attr.span)
        }
        guard let declType = declarationType else {
            throw CompilationMessage("@location must only be applied to declarations of numeric scalar or numeric vector type", attr.span)
        }
        var isNumeric = satisfies(declType, .number)
        if !isNumeric, case .vector(let elem, _) = declType.kind {
            isNumeric = satisfies(elem, .number)
        }
        if !isNumeric {
            throw CompilationMessage("@location must only be applied to declarations of numeric scalar or numeric vector type", attr.span)
        }
        guard let cv = expr.constantValue else {
            throw CompilationMessage("@location constant value is missing", attr.span)
        }
        let locVal = cv.integerValue
        if locVal < 0 {
            throw CompilationMessage("@location value must be non-negative", attr.span)
        }
        try updateOptional(attr.span, &dest, UInt32(locVal))
        return true
    }

    private func parseDiagnostic(_ container: inout DiagnosticContainer, _ attr: ASTAttribute) throws -> Bool {
        guard case .diagnostic(let diag) = attr.kind else { return false }
        if container.severity(for: diag.triggeringRule) != nil {
            throw CompilationMessage("duplicate @diagnostic attribute", attr.span)
        }
        container.setSeverity(for: diag.triggeringRule, diag.severity)
        return true
    }

    private func validateInterpolation(_ span: SourceSpan, _ interpolation: Interpolation?, _ location: UInt32?) throws {
        if interpolation != nil && location == nil {
            throw CompilationMessage("@interpolate is only allowed on declarations that have a @location attribute", span)
        }
        guard let interpolation else { return }
        if interpolation.type == .flat {
            if interpolation.sampling != .first && interpolation.sampling != .either {
                throw CompilationMessage("flat interpolation attribute must have a sampling parameter of `first` or `either`", span)
            }
        } else {
            if interpolation.sampling != .center && interpolation.sampling != .centroid && interpolation.sampling != .sample {
                throw CompilationMessage(
                    "\(interpolation.type.name) interpolation attribute must have a sampling parameter of `center`, `centroid` or `sample`",
                    span
                )
            }
        }
    }

    private func validateInvariant(_ span: SourceSpan, _ builtin: Builtin?, _ invariant: Bool) throws {
        if invariant && builtin != .position {
            throw CompilationMessage("@invariant is only allowed on declarations that have a @builtin(position) attribute", span)
        }
    }

    private func updateOptional<T>(_ span: SourceSpan, _ dest: inout T?, _ value: T) throws {
        if dest != nil {
            throw CompilationMessage("duplicate attribute", span)
        }
        dest = value
    }

    private func setFlag(_ span: SourceSpan, _ dest: inout Bool) throws {
        if dest {
            throw CompilationMessage("duplicate attribute", span)
        }
        dest = true
    }
}
