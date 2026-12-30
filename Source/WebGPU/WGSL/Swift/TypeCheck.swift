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

private enum DiscardResult {
    case no
    case yes
}

enum TypeCheckerBindingKind: UInt8 {
    case value
    case type
    case function

    var name: String {
        switch self {
        case .value: "value"
        case .type: "type"
        case .function: "function"
        }
    }
}

struct TypeCheckerBinding {
    var kind: TypeCheckerBindingKind
    var type: WGSLType
    var evaluation: Evaluation = .runtime
    var constantValue: ConstantValue? = nil
    var declaredAfterContinue: Bool = false
}

struct TypeCheckerScopedBinding {
    var binding: TypeCheckerBinding
    var depth: UInt32
}

private typealias BindingKind = TypeCheckerBindingKind
private typealias Binding = TypeCheckerBinding

private enum BreakTarget {
    case `switch`(ASTSwitchStatementData)
    case loop(ASTLoopStatementData)
    case `for`(ASTForStatementData)
    case `while`(ASTStatement)
    case continuing(ASTContinuing)
}

final class TypeChecker {
    static func buildBuiltinBindings(types: TypeStore) -> [ExactString: TypeCheckerBinding] {
        var bindings: [ExactString: TypeCheckerBinding] = [:]
        bindings.reserveCapacity(128)

        func addType(_ name: String, _ type: WGSLType) {
            bindings[ExactString(name)] = Binding(kind: .type, type: type)
        }
        func addValue(_ name: String, _ type: WGSLType) {
            bindings[ExactString(name)] = Binding(kind: .value, type: type)
        }
        func makeTypeConstructor(_ name: String, _ fn: @escaping TypeConstructorFn) -> WGSLType {
            WGSLType(.typeConstructor(name: name, construct: fn))
        }

        addType("bool", types.boolType)
        addType("i32", types.i32Type)
        addType("u32", types.u32Type)
        addType("f32", types.f32Type)
        addType("f16", types.f16Type)
        addType("sampler", types.samplerType)
        addType("sampler_comparison", types.samplerComparisonType)
        addType("texture_external", types.textureExternalType)

        addType("texture_depth_2d", types.textureDepth2dType)
        addType("texture_depth_2d_array", types.textureDepth2dArrayType)
        addType("texture_depth_cube", types.textureDepthCubeType)
        addType("texture_depth_cube_array", types.textureDepthCubeArrayType)
        addType("texture_depth_multisampled_2d", types.textureDepthMultisampled2dType)

        addType(
            "ptr",
            makeTypeConstructor("ptr") { checker, expr, _, arguments in
                let argCount = arguments.count
                if argCount < 2 {
                    throw CompilationMessage("'ptr' requires at least 2 template arguments", expr.span)
                }
                if argCount > 3 {
                    throw CompilationMessage("'ptr' requires at most 3 template arguments", expr.span)
                }

                let addressSpace = try checker.parseAddressSpaceExpr(arguments[0])
                let elementType = try checker.resolve(arguments[1])

                if !elementType.isStorable {
                    throw CompilationMessage("'\(elementType)' cannot be used as the store type of a pointer", expr.span)
                }
                if elementType.isTexture || elementType.isSampler {
                    throw CompilationMessage(
                        "'\(elementType)' cannot be used as the store type of a pointer in the <\(addressSpace.name)> address space",
                        expr.span
                    )
                }
                if elementType.containsAtomic && addressSpace != .storage && addressSpace != .workgroup {
                    throw CompilationMessage(
                        "'\(elementType)' atomic variables must have <storage> or <workgroup> address space",
                        expr.span
                    )
                }
                if elementType.containsRuntimeArray && addressSpace != .storage && addressSpace != .workgroup && addressSpace != .uniform {
                    throw CompilationMessage(
                        "runtime-sized arrays can only be used in the <storage>, <workgroup>, or <uniform> address space",
                        expr.span
                    )
                }
                if case .buffer = elementType.kind, addressSpace != .storage && addressSpace != .workgroup && addressSpace != .uniform {
                    throw CompilationMessage(
                        "'\(elementType)' buffer types can only be used in the <storage>, <workgroup>, or <uniform> address space",
                        expr.span
                    )
                }
                if (elementType.containsOverrideArray || elementType.containsOverrideBuffer) && addressSpace != .workgroup {
                    throw CompilationMessage("override-sized types can only be pointed to in the <workgroup> address space", expr.span)
                }
                if addressSpace == .immediate && (!elementType.isHostShareable || !elementType.isConstructible || elementType.containsArray)
                {
                    throw CompilationMessage(
                        "'\(elementType)' cannot be used as the store type of a pointer in the <immediate> address space",
                        expr.span
                    )
                }

                let accessMode: AccessMode
                if argCount > 2 {
                    if addressSpace != .storage {
                        throw CompilationMessage("only pointers in <storage> address space may specify an access mode", arguments[2].span)
                    }
                    accessMode = try checker.parseAccessModeExpr(arguments[2])
                    if accessMode == .write {
                        throw CompilationMessage("access mode 'write' is not valid for the <storage> address space", arguments[2].span)
                    }
                } else {
                    accessMode = addressSpace.defaultAccessMode
                }

                return checker.types.pointerType(addressSpace: addressSpace, element: elementType, accessMode: accessMode)
            }
        )

        addType(
            "atomic",
            makeTypeConstructor("atomic") { checker, expr, _, arguments in
                if arguments.count != 1 {
                    throw CompilationMessage("'atomic' requires 1 template argument", expr.span)
                }
                let elementType = try checker.resolve(arguments[0])
                if elementType !== checker.types.i32Type && elementType !== checker.types.u32Type {
                    throw CompilationMessage("atomic only supports i32 or u32 types", arguments[0].span)
                }
                return checker.types.atomicType(elementType)
            }
        )

        addType(
            "buffer",
            makeTypeConstructor("buffer") { checker, expr, _, arguments in
                if arguments.count != 1 {
                    throw CompilationMessage("'buffer' requires exactly 1 template argument", expr.span)
                }
                checker.shaderModule.usesBufferView = true
                let sizeArg = arguments[0]
                let sizeType = try checker.infer(sizeArg, min(checker.maxEvaluation, .override))
                if !checker.unify(checker.types.i32Type, sizeType) && !checker.unify(checker.types.u32Type, sizeType) {
                    throw CompilationMessage("buffer size must be an i32 or u32 value, found '\(sizeType)'", sizeArg.span)
                }

                let minBufferSize: Int64 = checker.shaderModule.enabledExtensions.contains(.f16) ? 2 : 4
                if sizeArg.evaluation == .constant, let constantValue = sizeArg.constantValue {
                    let intSize = constantValue.integerValue
                    if intSize < minBufferSize || intSize > Int64(UInt32.max) {
                        throw CompilationMessage("buffer size (\(intSize)) must be at least \(minBufferSize) and fit in u32", sizeArg.span)
                    }
                    if sizeType === checker.types.abstractIntType {
                        try checker.convertExprConstantValue(sizeArg, to: checker.types.u32Type)
                        sizeArg.inferredType = checker.types.u32Type
                    }
                    return checker.types.bufferType(.constant(UInt32(intSize)))
                }

                var sizeExpr = sizeArg
                if case .identifier(let ident) = sizeExpr.kind {
                    let key = ident.exact
                    if let existing = checker.arrayCountOverrides[key] {
                        sizeExpr = existing
                    } else {
                        checker.arrayCountOverrides[key] = sizeExpr
                    }
                }
                return checker.types.bufferType(.override(sizeExpr))
            }
        )

        func addVectorConstructor(_ name: String, size: UInt8) {
            addType(
                name,
                makeTypeConstructor(name) { checker, expr, base, arguments in
                    if arguments.count != 1 {
                        throw CompilationMessage("'\(base.id)' requires 1 template argument", expr.span)
                    }
                    let elem = try checker.resolve(arguments[0])
                    if !satisfies(elem, .scalar) {
                        throw CompilationMessage("vector element type must be a scalar type", expr.span)
                    }
                    return checker.types.vectorType(size: size, element: elem)
                }
            )
        }
        addVectorConstructor("vec2", size: 2)
        addVectorConstructor("vec3", size: 3)
        addVectorConstructor("vec4", size: 4)

        func addMatrixConstructor(_ name: String, cols: UInt8, rows: UInt8) {
            addType(
                name,
                makeTypeConstructor(name) { checker, expr, base, arguments in
                    if arguments.count != 1 {
                        throw CompilationMessage("'\(base.id)' requires 1 template argument", expr.span)
                    }
                    let elem = try checker.resolve(arguments[0])
                    if !satisfies(elem, .float) {
                        throw CompilationMessage("matrix element type must be a floating point type", expr.span)
                    }
                    return checker.types.matrixType(columns: cols, rows: rows, element: elem)
                }
            )
        }
        for c: UInt8 in 2...4 {
            for r: UInt8 in 2...4 {
                addMatrixConstructor("mat\(c)x\(r)", cols: c, rows: r)
            }
        }

        func addTextureConstructor(_ name: String, kind: TextureKind) {
            addType(
                name,
                makeTypeConstructor(name) { checker, expr, base, arguments in
                    if arguments.count != 1 {
                        throw CompilationMessage("'\(base.id)' requires 1 template argument", expr.span)
                    }
                    let elem = try checker.resolve(arguments[0])
                    if !satisfies(elem, .concrete32BitNumber) {
                        throw CompilationMessage("texture sampled type must be one 'i32', 'u32' or 'f32'", expr.span)
                    }
                    return checker.types.textureType(kind: kind, element: elem)
                }
            )
        }
        for kind in TextureKind.allCases {
            addTextureConstructor(kind.name, kind: kind)
        }

        func addTextureStorageConstructor(_ name: String, kind: TextureStorageKind) {
            addType(
                name,
                makeTypeConstructor(name) { checker, expr, base, arguments in
                    if arguments.count != 2 {
                        throw CompilationMessage("'\(base.id)' requires 2 template argument", expr.span)
                    }
                    let format = try checker.parseTexelFormatExpr(arguments[0])
                    let access = try checker.parseAccessModeExpr(arguments[1])
                    return checker.types.textureStorageType(kind: kind, format: format, access: access)
                }
            )
        }
        for kind in TextureStorageKind.allCases {
            addTextureStorageConstructor(kind.name, kind: kind)
        }

        for acc in AccessMode.allCases {
            addValue(acc.name, types.accessModeType)
        }
        for fmt in TexelFormat.allCases {
            addValue(fmt.name, types.texelFormatType)
        }
        for space in [AddressSpace.function, .immediate, .private, .workgroup, .uniform, .storage] {
            addValue(space.name, types.addressSpaceType)
        }

        for (aliasName, aliasType) in builtinTypeAliases(types: types) {
            addType(aliasName, aliasType)
        }

        return bindings
    }

    private typealias ScopedBinding = TypeCheckerScopedBinding

    let shaderModule: SwiftWGSLShaderModule
    let types: TypeStore
    private let tables: WGSLThreadTables
    private let builtinBindings: ExactStringMap<TypeCheckerBinding>
    private let overloads: ExactStringMap<OverloadedDeclaration>
    private let binaryOverloads: [OverloadedDeclaration?]
    private let unaryOverloads: [OverloadedDeclaration?]
    private var scratchConstArgs: [ConstantValue]
    private var bindings: ExactStringMap<ScopedBinding>
    private var scopeUndoStack: [(ExactString, ScopedBinding?)]
    private var currentScopeDepth: UInt32 = 0
    private var inferredType: WGSLType? = nil
    private var returnType: WGSLType? = nil
    private var currentEvaluation: Evaluation? = nil
    fileprivate var maxEvaluation: Evaluation = .runtime
    private var discardResult: DiscardResult = .no
    private var suppressConstantErrors: Bool = false

    private var earliestContinueOffset: UInt32 = UInt32.max
    private var declaringAfterContinue: Bool = false
    private var inContinuingClause: Bool = false

    private var breakTargetStack: [BreakTarget] = []
    fileprivate var arrayCountOverrides: [ExactString: ASTExpression] = [:]
    private var shadowedAccessModes: UInt8 = 0

    init(shaderModule: SwiftWGSLShaderModule, tables: WGSLThreadTables) {
        self.shaderModule = shaderModule
        self.types = shaderModule.types
        self.tables = tables
        self.builtinBindings = tables.builtinBindings
        self.overloads = tables.overloads
        self.binaryOverloads = tables.binaryOverloads
        self.unaryOverloads = tables.unaryOverloads

        var b = ExactStringMap<ScopedBinding>()
        swap(&b, &tables.scratchTypeBindings)
        b.removeAll(keepingCapacity: true)
        self.bindings = b

        var u: [(ExactString, ScopedBinding?)] = []
        swap(&u, &tables.scratchTypeUndoStack)
        u.removeAll(keepingCapacity: true)
        self.scopeUndoStack = u

        var c: [ConstantValue] = []
        swap(&c, &tables.scratchTypeConstArgs)
        c.removeAll(keepingCapacity: true)
        self.scratchConstArgs = c
    }

    private func returnScratchBuffers() {
        if bindings.capacity <= 1024 {
            bindings.removeAll(keepingCapacity: true)
            swap(&tables.scratchTypeBindings, &bindings)
        }
        if scopeUndoStack.capacity <= 512 {
            scopeUndoStack.removeAll(keepingCapacity: true)
            swap(&tables.scratchTypeUndoStack, &scopeUndoStack)
        }
        scratchConstArgs.removeAll(keepingCapacity: true)
        swap(&tables.scratchTypeConstArgs, &scratchConstArgs)
    }

    static func check(_ shaderModule: SwiftWGSLShaderModule, tables: WGSLThreadTables) -> FailedCheck? {
        let checker = TypeChecker(shaderModule: shaderModule, tables: tables)
        defer { checker.returnScratchBuffers() }
        do {
            try checker.visitModule()
            return nil
        } catch let error as CompilationMessage {
            return FailedCheck(error: error)
        } catch {
            return FailedCheck(error: CompilationMessage(String(describing: error), .empty))
        }
    }

    // MARK: - Scope Helpers

    private var isModuleScope: Bool { returnType == nil }

    private func withScope<T>(_ body: () throws -> T) rethrows -> T {
        let mark = scopeUndoStack.count
        currentScopeDepth &+= 1
        defer {
            currentScopeDepth &-= 1
            while scopeUndoStack.count > mark {
                let (key, prev) = scopeUndoStack.removeLast()
                if let prev {
                    bindings[key] = prev
                } else {
                    bindings.removeValue(forKey: key)
                }
            }
        }
        return try body()
    }

    @inline(__always)
    private func readVariable(_ key: borrowing ExactString) -> Binding? {
        if let entry = bindings[key] {
            return entry.binding
        }
        return builtinBindings[key]
    }

    private func introduceBinding(_ name: borrowing ASTIdentifier, _ binding: Binding) throws {
        let key = name.exact
        let newEntry = ScopedBinding(binding: binding, depth: currentScopeDepth)
        if let existing = bindings.updateValue(newEntry, forKey: key) {
            if existing.depth == currentScopeDepth {
                bindings[key] = existing
                throw CompilationMessage("redeclaration of '\(name.id)'", name.span)
            }
            if currentScopeDepth > 0 {
                scopeUndoStack.append((key, existing))
            }
        } else if currentScopeDepth > 0 {
            scopeUndoStack.append((key, nil))
        }
    }

    private func introduceType(_ name: borrowing ASTIdentifier, _ type: WGSLType) throws {
        try introduceBinding(name, Binding(kind: .type, type: type))
    }

    private func introduceValue(
        _ name: borrowing ASTIdentifier,
        _ type: WGSLType,
        evaluation: Evaluation = .runtime,
        constantValue: ConstantValue? = nil
    ) throws {
        try introduceBinding(
            name,
            Binding(
                kind: .value,
                type: type,
                evaluation: evaluation,
                constantValue: constantValue,
                declaredAfterContinue: declaringAfterContinue
            )
        )
    }

    private func introduceFunction(_ name: borrowing ASTIdentifier, _ type: WGSLType) throws {
        try introduceBinding(name, Binding(kind: .function, type: type))
    }

    // MARK: - Module & Declarations

    private func visitModule() throws {
        for decl in shaderModule.declarations {
            if let name = decl.name {
                let ex = name.exact
                if ex == ExactString.read {
                    shadowedAccessModes |= 1
                } else if ex == ExactString.write {
                    shadowedAccessModes |= 2
                } else if ex == ExactString.readWrite {
                    shadowedAccessModes |= 4
                }
            }
        }
        for decl in shaderModule.declarations {
            try visitDeclaration(decl)
        }
    }

    private func visitDeclaration(_ decl: ASTDeclaration) throws {
        switch decl {
        case .function(let fn): try visitFunction(fn)
        case .variable(let v): try visitVariable(v)
        case .structure(let s): try visitStructure(s)
        case .typeAlias(let ta): try visitTypeAlias(ta)
        case .constAssert(let ca): try visitConstAssert(ca)
        }
    }

    private func visitStructure(_ structure: ASTStructure) throws {
        var fields: [ExactString: WGSLType] = [:]
        fields.reserveCapacity(structure.members.count)
        for i in 0..<structure.members.count {
            let member = structure.members[i]
            try visitAttributes(member.attributes)
            let memberType = try resolve(member.type)

            if !memberType.hasCreationFixedFootprint {
                if !memberType.containsRuntimeArray {
                    throw CompilationMessage(
                        "type '\(memberType)' cannot be used as a struct member because it does not have creation-fixed footprint",
                        member.span
                    )
                }
                guard case .array = memberType.kind else {
                    throw CompilationMessage("a struct that contains a runtime array cannot be nested inside another struct", member.span)
                }
                if i != structure.members.count - 1 {
                    throw CompilationMessage("runtime arrays may only appear as the last member of a struct", member.span)
                }
            }
            fields[member.name.exact] = memberType
        }

        let structType = types.structType(structure: structure, fields: fields)
        if structType.compositeNestingDepth > WGSLType.maxCompositeNestingDepth {
            throw CompilationMessage(
                "composite type may not be nested more than \(WGSLType.maxCompositeNestingDepth) levels",
                structure.span
            )
        }
        structure.inferredType = structType
        try introduceType(structure.name, structType)
    }

    private func visitVariable(_ variable: ASTVariable) throws {
        try visitAttributes(variable.attributes)

        var result: WGSLType? = nil
        var hasValue = false

        var evaluation = Evaluation.runtime
        if variable.flavor == .const {
            evaluation = .constant
        } else if variable.flavor == .override {
            evaluation = .override
        }

        if let typeName = variable.typeName {
            result = try resolve(typeName)
        }

        if let initExpr = variable.initializer {
            let initEval: Evaluation = (variable.flavor == .var && isModuleScope) ? .override : evaluation
            var initializerType = try infer(initExpr, initEval)
            if initExpr.constantValue != nil {
                hasValue = true
            }

            if case .reference(_, _, let elem, _) = initializerType.kind {
                initializerType = elem
                initExpr.inferredType = initializerType
            }

            if let expectedType = result {
                if !unify(expectedType, initializerType) {
                    throw CompilationMessage(
                        "cannot initialize var of type '\(expectedType)' with value of type '\(initializerType)'",
                        variable.span
                    )
                }
                initExpr.inferredType = expectedType
            } else {
                if initializerType === types.voidType {
                    throw CompilationMessage("cannot initialize variable with expression of type 'void'", variable.span)
                }
                if variable.flavor == .const || (variable.flavor == .let && (initializerType.isTexture || initializerType.isSampler)) {
                    result = initializerType
                } else {
                    guard let concrete = concretize(initializerType, types: types) else {
                        throw CompilationMessage(
                            "'\(initializerType)' cannot be used as the type of a '\(variable.flavor.name)'",
                            variable.span
                        )
                    }
                    result = concrete
                    initExpr.inferredType = concrete
                }
            }
        }

        guard let finalType = result else {
            preconditionFailure("Variable declaration must have a type annotation or initializer")
        }
        var varQualifier: (AddressSpace, AccessMode)? = nil

        switch variable.flavor {
        case .let:
            if isModuleScope {
                throw CompilationMessage("module-scope 'let' is invalid, use 'const'", variable.span)
            }
            let isPtr: Bool = if case .pointer = finalType.kind { true } else { false }
            if !finalType.isConstructible && !isPtr && !finalType.isTexture && !finalType.isSampler {
                throw CompilationMessage("'\(finalType)' cannot be used as the type of a 'let'", variable.span)
            }

        case .const:
            if !finalType.isConstructible {
                throw CompilationMessage("'\(finalType)' cannot be used as the type of a 'const'", variable.span)
            }

        case .override:
            if !satisfies(finalType, .concreteScalar) {
                throw CompilationMessage("'\(finalType)' cannot be used as the type of an 'override'", variable.span)
            }
            shaderModule.overrides.append(variable)

        case .var:
            let addressSpace: AddressSpace
            let accessMode: AccessMode
            if let q = variable.qualifier {
                addressSpace = q.addressSpace
                accessMode = q.accessMode
                if q.hasExplicitAccessMode && shadowedAccessModes != 0 {
                    let bit: UInt8 =
                        switch accessMode {
                        case .read: 1
                        case .write: 2
                        case .readWrite: 4
                        }
                    if (shadowedAccessModes & bit) != 0 {
                        throw CompilationMessage(
                            "cannot use '\(accessMode.name)' as access mode because it is shadowed by a module-scope declaration",
                            q.span
                        )
                    }
                }
            } else if !isModuleScope {
                addressSpace = .function
                accessMode = .readWrite
            } else {
                addressSpace = .handle
                accessMode = .read
            }
            variable.addressSpace = addressSpace
            variable.accessMode = accessMode
            varQualifier = (addressSpace, accessMode)

            switch addressSpace {
            case .storage:
                if accessMode == .write {
                    throw CompilationMessage("access mode 'write' is not valid for the <storage> address space", variable.span)
                }
                if !finalType.isHostShareable {
                    throw CompilationMessage(
                        "type '\(finalType)' cannot be used in address space <storage> because it's not host-shareable",
                        variable.span
                    )
                }
                if accessMode == .read && finalType.containsAtomic {
                    throw CompilationMessage("atomic variables in <storage> address space must have read_write access mode", variable.span)
                }
            case .uniform:
                if !finalType.isHostShareable {
                    throw CompilationMessage(
                        "type '\(finalType)' cannot be used in address space <uniform> because it's not host-shareable",
                        variable.span
                    )
                }
                let isCreationFixedBuffer: Bool = if case .buffer(let sz) = finalType.kind { sz.isCreationFixed } else { false }
                if !finalType.isConstructible && !isCreationFixedBuffer {
                    throw CompilationMessage(
                        "type '\(finalType)' cannot be used in address space <uniform> because it's not constructible",
                        variable.span
                    )
                }
            case .immediate:
                if !finalType.isHostShareable {
                    throw CompilationMessage(
                        "type '\(finalType)' cannot be used in address space <immediate> because it's not host-shareable",
                        variable.span
                    )
                }
                if !finalType.isConstructible {
                    throw CompilationMessage(
                        "type '\(finalType)' cannot be used in address space <immediate> because it's not constructible",
                        variable.span
                    )
                }
                if finalType.containsArray {
                    throw CompilationMessage(
                        "type '\(finalType)' cannot be used in address space <immediate> because it contains an array",
                        variable.span
                    )
                }
            case .workgroup:
                if !finalType.hasFixedFootprint {
                    throw CompilationMessage(
                        "type '\(finalType)' cannot be used in address space <workgroup> because it doesn't have fixed footprint",
                        variable.span
                    )
                }
            case .function:
                if !finalType.isConstructible {
                    throw CompilationMessage(
                        "type '\(finalType)' cannot be used in address space <function> because it's not constructible",
                        variable.span
                    )
                }
            case .private:
                if !finalType.isConstructible {
                    throw CompilationMessage(
                        "type '\(finalType)' cannot be used in address space <private> because it's not constructible",
                        variable.span
                    )
                }
            case .handle:
                if !finalType.isTexture && !finalType.isSampler {
                    throw CompilationMessage(
                        "module-scope 'var' declarations that are not of texture or sampler types must provide an address space",
                        variable.span
                    )
                }
            }

            if addressSpace == .function && isModuleScope {
                throw CompilationMessage("module-scope 'var' must not use address space 'function'", variable.span)
            }
            if addressSpace != .function && !isModuleScope {
                throw CompilationMessage("function-scope 'var' declaration must use 'function' address space", variable.span)
            }
            if (addressSpace == .storage || addressSpace == .uniform || addressSpace == .handle || addressSpace == .workgroup
                || addressSpace == .immediate) && variable.initializer != nil
            {
                throw CompilationMessage("variables in the address space '\(addressSpace.name)' cannot have an initializer", variable.span)
            }
            if addressSpace != .workgroup && (finalType.containsOverrideArray || finalType.containsOverrideBuffer) {
                throw CompilationMessage("override-sized type can only be used as the store type of a 'var<workgroup>'", variable.span)
            }
        }

        if hasValue, let initExpr = variable.initializer {
            try convertExprConstantValue(initExpr, to: finalType, spanOverride: variable.span)
        }
        if !isModuleScope, let initExpr = variable.initializer, let initType = initExpr.inferredType {
            if case .pointer = initType.kind {
                shaderModule.needsPointerRewrite = true
            } else if initType.isTexture || initType.isSampler {
                shaderModule.needsPointerRewrite = true
            }
        }

        let constBindingValue: ConstantValue? = (variable.flavor == .const && hasValue) ? variable.initializer?.constantValue : nil
        variable.storeType = finalType

        let bindingType: WGSLType =
            if let (addressSpace, accessMode) = varQualifier {
                types.referenceType(addressSpace: addressSpace, element: finalType, accessMode: accessMode)
            } else {
                finalType
            }

        try introduceValue(variable.name, bindingType, evaluation: evaluation, constantValue: constBindingValue)
    }

    private func visitTypeAlias(_ alias: ASTTypeAlias) throws {
        let type = try resolve(alias.type)
        try introduceType(alias.name, type)
    }

    private func visitConstAssert(_ assertion: ASTConstAssert) throws {
        let testType = try infer(assertion.test, .constant)
        if !unify(types.boolType, testType) {
            throw CompilationMessage("const assertion condition must be a bool, got '\(testType)'", assertion.test.span)
        }
        guard let cv = assertion.test.constantValue else {
            throw CompilationMessage("const assertion requires a const-expression", assertion.test.span)
        }
        if !cv.boolValue {
            throw CompilationMessage("const assertion failed", assertion.span)
        }
    }

    private func visitFunction(_ function: ASTFunction) throws {
        var mustUse = false
        var isEntryPoint = false
        for attr in function.attributes {
            if case .mustUse = attr.kind {
                mustUse = true
                continue
            }
            if case .stage = attr.kind {
                isEntryPoint = true
            }
            try visitAttribute(attr)
        }

        var parameters: [WGSLType] = []
        parameters.reserveCapacity(function.parameters.count)
        for param in function.parameters {
            try visitAttributes(param.attributes)
            let paramType = try resolve(param.typeName)
            let isPtr: Bool = if case .pointer = paramType.kind { true } else { false }
            if !paramType.isConstructible && !isPtr && !paramType.isTexture && !paramType.isSampler {
                throw CompilationMessage("type of function parameter must be constructible or a pointer, sampler or texture", param.span)
            }
            parameters.append(paramType)
        }

        try visitAttributes(function.returnAttributes)
        let fnReturnType: WGSLType
        if let retExpr = function.returnType {
            let retType = try resolve(retExpr)
            if !retType.isConstructible {
                throw CompilationMessage("function return type must be a constructible type", retExpr.span)
            }
            fnReturnType = retType
        } else {
            fnReturnType = types.voidType
        }
        returnType = fnReturnType
        defer { returnType = nil }

        try withScope {
            for i in 0..<parameters.count {
                try introduceValue(function.parameters[i].name, parameters[i])
            }
            try visitStatements(function.body.statements)

            let behaviors = try analyzeCompound(function.body)
            if behaviors.contains(.next) && function.returnType != nil {
                throw CompilationMessage("missing return at end of function", function.span)
            }
            assert(!behaviors.contains(.break) && !behaviors.contains(.continue))
        }

        let fnType = types.functionType(parameters: parameters, result: fnReturnType, mustUse: mustUse, isEntryPoint: isEntryPoint)
        try introduceFunction(function.name, fnType)
    }

    // MARK: - Attributes

    private func visitAttributes(_ attrs: [ASTAttribute]) throws {
        if attrs.isEmpty { return }
        for i in 0..<attrs.count {
            try visitAttribute(attrs[i])
        }
    }

    private func visitAttribute(_ attr: borrowing ASTAttribute) throws {
        switch attr.kind {
        case .align(let expr):
            if try check(expr, .concreteInteger, .constant) == nil {
                throw CompilationMessage("@align must be an i32 or u32 value", attr.span)
            }
        case .binding(let expr):
            if try check(expr, .concreteInteger, .constant) == nil {
                throw CompilationMessage("@binding must be an i32 or u32 value", attr.span)
            }
        case .blendSrc(let expr):
            if try check(expr, .concreteInteger, .constant) == nil {
                throw CompilationMessage("@blend_src must be an i32 or u32 value", attr.span)
            }
        case .group(let expr):
            if try check(expr, .concreteInteger, .constant) == nil {
                throw CompilationMessage("@group must be an i32 or u32 value", attr.span)
            }
        case .id(let expr):
            if try check(expr, .concreteInteger, .constant) == nil {
                throw CompilationMessage("@id must be an i32 or u32 value", attr.span)
            }
        case .location(let expr):
            if try check(expr, .concreteInteger, .constant) == nil {
                throw CompilationMessage("@location must be an i32 or u32 value", attr.span)
            }
        case .size(let expr):
            if try check(expr, .concreteInteger, .constant) == nil {
                throw CompilationMessage("@size must be an i32 or u32 value", attr.span)
            }
        case .workgroupSize(let x, let y, let z):
            let xType = try infer(x, .override)
            if !satisfies(xType, .concreteInteger) {
                throw CompilationMessage("@workgroup_size x dimension must be an i32 or u32 value", attr.span)
            }
            var yType: WGSLType? = nil
            var zType: WGSLType? = nil
            if let y {
                let inferredY = try infer(y, .override)
                if !satisfies(inferredY, .concreteInteger) {
                    throw CompilationMessage("@workgroup_size y dimension must be an i32 or u32 value", attr.span)
                }
                yType = inferredY
                if let z {
                    let inferredZ = try infer(z, .override)
                    if !satisfies(inferredZ, .concreteInteger) {
                        throw CompilationMessage("@workgroup_size z dimension must be an i32 or u32 value", attr.span)
                    }
                    zType = inferredZ
                }
            }
            func allUnify(_ t: WGSLType) -> Bool {
                guard unify(t, xType) else { return false }
                if let yType, !unify(t, yType) { return false }
                if let zType, !unify(t, zType) { return false }
                return true
            }
            let targetType: WGSLType
            if allUnify(types.i32Type) {
                targetType = types.i32Type
            } else if allUnify(types.u32Type) {
                targetType = types.u32Type
            } else {
                throw CompilationMessage("@workgroup_size arguments must be of the same type, either i32 or u32", attr.span)
            }
            x.inferredType = targetType
            if x.constantValue != nil {
                try convertExprConstantValue(x, to: targetType)
            }
            if let y {
                y.inferredType = targetType
                if y.constantValue != nil {
                    try convertExprConstantValue(y, to: targetType)
                }
                if let z {
                    z.inferredType = targetType
                    if z.constantValue != nil {
                        try convertExprConstantValue(z, to: targetType)
                    }
                }
            }
        case .builtin, .const, .diagnostic, .interpolate, .invariant, .mustUse, .stage:
            break
        }
    }

    // MARK: - Statements

    private func visitStatements(_ statements: [ASTStatement]) throws {
        for stmt in statements {
            try visitStatement(stmt)
        }
    }

    private static func hasDuplicateSwizzleComponents(_ expression: ASTExpression) -> Bool {
        func resolveChain(_ expr: ASTExpression) -> [UInt32]? {
            if case .identity(let inner) = expr.kind {
                return resolveChain(inner)
            }
            guard case .fieldAccess(let base, let fieldName, _) = expr.kind else {
                return nil
            }
            guard var baseType = base.inferredType else { return nil }
            if case .reference(_, _, let elem, _) = baseType.kind {
                baseType = elem
            } else if case .pointer(_, _, let elem) = baseType.kind {
                baseType = elem
            }
            guard case .vector = baseType.kind else { return nil }

            var current: [UInt32] = []
            for byte in fieldName.id.utf8 {
                guard let idx = vectorSwizzleComponentIndex(byte) else { return nil }
                current.append(idx)
            }
            if let parent = resolveChain(base) {
                return current.map { parent[Int($0)] }
            }
            return current
        }

        guard let components = resolveChain(expression), components.count > 1 else {
            return false
        }
        var seenMask: UInt32 = 0
        for c in components {
            if (seenMask & (1 << c)) != 0 {
                return true
            }
            seenMask |= (1 << c)
        }
        return false
    }

    private func visitStatement(_ statement: ASTStatement) throws {
        switch statement.kind {
        case .assignment(let lhsExpr, let rhsExpr):
            let lhs = try infer(lhsExpr, .runtime)
            let rhs = try infer(rhsExpr, .runtime)
            guard case .reference(_, let accessMode, let elem, _) = lhs.kind else {
                throw CompilationMessage("cannot assign to a value of type '\(lhs)'", statement.span)
            }
            if accessMode == .read {
                throw CompilationMessage("cannot store into a read-only type '\(lhs)'", statement.span)
            }
            if !elem.isConstructible {
                throw CompilationMessage("cannot assign to a non-constructible type '\(elem)'", statement.span)
            }
            if Self.hasDuplicateSwizzleComponents(lhsExpr) {
                throw CompilationMessage("cannot assign to swizzle with duplicate components", statement.span)
            }
            if !unify(elem, rhs) {
                throw CompilationMessage("cannot assign value of type '\(rhs)' to '\(elem)'", statement.span)
            }
            rhsExpr.inferredType = elem
            if rhsExpr.constantValue != nil {
                try convertExprConstantValue(rhsExpr, to: elem)
            }

        case .call(let callExpr):
            _ = try infer(callExpr, .runtime, discardResult: .yes)

        case .compoundAssignment(let lhsExpr, let rhsExpr, let op):
            let left = try infer(lhsExpr, .runtime)
            guard case .reference(_, let accessMode, let elem, _) = left.kind else {
                throw CompilationMessage("cannot assign to a value of type '\(left)'", statement.span)
            }
            if accessMode != .readWrite {
                throw CompilationMessage("cannot store into a read-only type '\(left)'", statement.span)
            }
            if Self.hasDuplicateSwizzleComponents(lhsExpr) {
                throw CompilationMessage("cannot assign to swizzle with duplicate components", statement.span)
            }
            try binaryExpression(span: statement.span, expression: nil, operation: op, leftExpression: lhsExpr, rightExpression: rhsExpr)
            guard let resultType = inferredType else {
                preconditionFailure("binaryExpression must set inferredType")
            }
            inferredType = nil
            currentEvaluation = nil
            if resultType !== elem {
                throw CompilationMessage("cannot assign '\(resultType)' to '\(elem)'", statement.span)
            }

        case .compound(let data):
            try withScope {
                try visitStatements(data.statements)
            }

        case .constAssert(let assertion):
            try visitConstAssert(assertion)

        case .decrementIncrement(let expr, let op):
            let exprType = try infer(expr, .runtime)
            guard case .reference(_, let accessMode, let elem, _) = exprType.kind else {
                throw CompilationMessage("cannot modify a value of type '\(exprType)'", statement.span)
            }
            if accessMode == .read {
                throw CompilationMessage("cannot modify read-only type '\(exprType)'", statement.span)
            }
            if !unify(types.i32Type, elem) && !unify(types.u32Type, elem) {
                let opName = op == .increment ? "increment" : "decrement"
                throw CompilationMessage("\(opName) can only be applied to integers, found \(elem)", statement.span)
            }

        case .for(let data):
            try withScope {
                let savedContinue = earliestContinueOffset
                earliestContinueOffset = UInt32.max
                defer { earliestContinueOffset = savedContinue }

                if let initStmt = data.initializer { try visitStatement(initStmt) }
                if let test = data.test {
                    let testType = try infer(test, .runtime)
                    if !unify(types.boolType, testType) {
                        throw CompilationMessage("for-loop condition must be bool, got \(testType)", test.span)
                    }
                }
                if let update = data.update { try visitStatement(update) }
                try withScope {
                    try visitStatements(data.body.statements)
                }
            }

        case .if(let test, let trueBody, let falseBody, _):
            let testType = try infer(test, .runtime)
            if !unify(testType, types.boolType) {
                throw CompilationMessage("expected 'bool', found '\(testType)'", test.span)
            }
            try withScope {
                try visitStatements(trueBody.statements)
            }
            if let falseBody {
                try visitStatement(falseBody)
            }

        case .loop(let data):
            try withScope {
                try visitAttributes(data.attributes)
                let savedContinue = earliestContinueOffset
                earliestContinueOffset = UInt32.max
                defer { earliestContinueOffset = savedContinue }

                for bodyStmt in data.body {
                    let isVar: Bool = if case .variable = bodyStmt.kind { true } else { false }
                    let savedAfter = declaringAfterContinue
                    declaringAfterContinue = isVar && bodyStmt.span.offset > earliestContinueOffset
                    defer { declaringAfterContinue = savedAfter }
                    try visitStatement(bodyStmt)
                }

                if let cont = data.continuing {
                    try visitContinuing(cont)
                }
            }

        case .phonyAssignment(let rhs):
            let type = try infer(rhs, .runtime)
            if case .pointer = type.kind {
                shaderModule.needsPointerRewrite = true
            } else if case .reference(_, _, let elem, _) = type.kind {
                if !elem.isConstructible && !elem.isTexture && !elem.isSampler {
                    throw CompilationMessage("cannot assign '\(elem)' to '_' because it is not constructible", rhs.span)
                }
            }

        case .return(let expr):
            guard let expectedReturnType = returnType else {
                preconditionFailure("return statement outside of function")
            }
            let type: WGSLType
            if let expr {
                type = try infer(expr, .runtime)
            } else {
                type = types.voidType
            }
            if !unify(expectedReturnType, type) {
                throw CompilationMessage(
                    "return statement type does not match its function return type, returned '\(type)', expected '\(expectedReturnType)'",
                    statement.span
                )
            }
            if let expr {
                expr.inferredType = expectedReturnType
                if expr.constantValue != nil {
                    try convertExprConstantValue(expr, to: expectedReturnType)
                }
            }

        case .switch(let data):
            let rawValueType = try infer(data.value, .runtime)
            var valueType = rawValueType
            if case .reference(_, _, let elem, _) = valueType.kind {
                valueType = elem
            }
            if !satisfies(valueType, .concreteInteger) {
                throw CompilationMessage("switch selector must be of type i32 or u32", data.value.span)
            }
            var allSelectors: [ASTExpression] = []
            func inferClauseSelectors(_ clause: ASTSwitchClause) throws {
                for sel in clause.selectors {
                    let selType = try infer(sel, .constant)
                    if !satisfies(selType, .concreteInteger) {
                        throw CompilationMessage("case selector must be of type i32 or u32", sel.span)
                    }
                    if unify(valueType, selType) {
                        // ok
                    } else if unify(selType, valueType) {
                        valueType = selType
                    } else {
                        throw CompilationMessage(
                            "the case selector values must have the same type as the selector expression: the selector expression has type '\(valueType)' and case selector has type '\(selType)'",
                            sel.span
                        )
                    }
                    if sel.constantValue == nil {
                        throw CompilationMessage("case selector must be a const-expression", sel.span)
                    }
                    allSelectors.append(sel)
                }
            }
            try visitAttributes(data.bodyAttributes)
            try inferClauseSelectors(data.defaultClause)
            for clause in data.clauses {
                try inferClauseSelectors(clause)
            }
            let finalType = concretize(valueType, types: types) ?? valueType
            if rawValueType === types.abstractIntType {
                data.value.inferredType = finalType
            }
            if data.value.constantValue != nil {
                try convertExprConstantValue(data.value, to: finalType)
            }
            var selectorValues: [Int64] = []
            selectorValues.reserveCapacity(allSelectors.count)
            for sel in allSelectors {
                sel.inferredType = finalType
                try convertExprConstantValue(sel, to: finalType)
                guard let cv = sel.constantValue else {
                    throw CompilationMessage("case selector must be a const-expression", sel.span)
                }
                let val = cv.integerValue
                if selectorValues.contains(val) {
                    throw CompilationMessage(
                        "the case selector value '\(val)' appears more than once in the switch statement",
                        sel.span
                    )
                }
                selectorValues.append(val)
            }
            try withScope {
                try visitStatements(data.defaultClause.body.statements)
            }
            for clause in data.clauses {
                try withScope {
                    try visitStatements(clause.body.statements)
                }
            }

        case .variable(let v):
            try visitVariable(v)

        case .while(_, let test, let body):
            let savedContinue = earliestContinueOffset
            earliestContinueOffset = UInt32.max
            defer { earliestContinueOffset = savedContinue }

            let testType = try infer(test, .runtime)
            if !unify(types.boolType, testType) {
                throw CompilationMessage("while condition must be bool, got \(testType)", test.span)
            }
            try withScope {
                try visitStatements(body.statements)
            }

        case .break, .discard:
            break

        case .continue:
            earliestContinueOffset = min(earliestContinueOffset, statement.span.offset)
        }
    }

    private func visitContinuing(_ continuing: ASTContinuing) throws {
        try withScope {
            let savedInCont = inContinuingClause
            inContinuingClause = true
            defer { inContinuingClause = savedInCont }

            try visitAttributes(continuing.attributes)
            try visitStatements(continuing.body)
            if let breakIf = continuing.breakIf {
                let type = try infer(breakIf, .runtime)
                if !unify(types.boolType, type) {
                    throw CompilationMessage("expected 'bool', found \(type)", breakIf.span)
                }
            }
        }
    }

    // MARK: - Expressions

    private func visitExpression(_ expression: ASTExpression) throws {
        switch expression.kind {
        case .boolLiteral(let v):
            evaluated(.constant)
            inferred(types.boolType)
            expression.setConstantValue(.bool(v))
        case .signed32Literal(let v):
            evaluated(.constant)
            inferred(types.i32Type)
            expression.setConstantValue(.i32(v))
        case .unsigned32Literal(let v):
            evaluated(.constant)
            inferred(types.u32Type)
            expression.setConstantValue(.u32(v))
        case .abstractIntegerLiteral(let v):
            evaluated(.constant)
            inferred(types.abstractIntType)
            expression.setConstantValue(.abstractInt(v))
        case .float32Literal(let v):
            evaluated(.constant)
            inferred(types.f32Type)
            expression.setConstantValue(.f32(v))
        case .float16Literal(let v):
            evaluated(.constant)
            inferred(types.f16Type)
            expression.setConstantValue(.f16(v))
        case .abstractFloatLiteral(let v):
            evaluated(.constant)
            inferred(types.abstractFloatType)
            expression.setConstantValue(.abstractFloat(v))

        case .binary(let lhs, let rhs, let op):
            try binaryExpression(span: expression.span, expression: expression, operation: op, leftExpression: lhs, rightExpression: rhs)
        case .call(let data):
            try visitCallExpression(expression, data)
        case .fieldAccess(let base, let fieldName, _):
            try visitFieldAccess(expression, base: base, fieldName: fieldName)
        case .identifier(let ident):
            try visitIdentifierExpression(expression, ident: ident)
        case .indexAccess(let base, let index):
            try visitIndexAccess(expression, base: base, index: index)
        case .unary(let expr, let op):
            try visitUnaryExpression(expression, operand: expr, op: op)
        case .arrayType(let elem, let count):
            try visitArrayTypeExpression(expression, elementTypeExpr: elem, elementCountExpr: count)
        case .elaboratedType(let base, let args):
            try visitElaboratedTypeExpression(expression, base: base, arguments: args)
        case .pointerDereference, .identity, .referenceType:
            preconditionFailure("Unexpected expression kind in TypeChecker: \(expression.kind)")
        }
    }

    private func visitFieldAccess(_ access: ASTExpression, base: ASTExpression, fieldName: ASTIdentifier) throws {
        func accessImpl(_ baseType: WGSLType) throws -> (WGSLType, Bool) {
            switch baseType.kind {
            case .structure(_, let fields):
                let key = fieldName.exact
                guard let fieldType = fields[key] else {
                    throw CompilationMessage("struct '\(baseType)' does not have a member called '\(fieldName.id)'", access.span)
                }
                if let cv = base.constantValue {
                    access.setConstantValue(cv.structValue.fields[key])
                }
                return (fieldType, false)

            case .primitiveStruct(let kind, _, let values):
                guard let idx = kind.fieldIndex(for: fieldName.id) else {
                    throw CompilationMessage("struct '\(baseType)' does not have a member called '\(fieldName.id)'", access.span)
                }
                if let cv = base.constantValue {
                    access.setConstantValue(cv.structValue.fields[fieldName.exact])
                }
                return (values[idx], false)

            case .vector(let elem, let size):
                let result = try vectorFieldAccess(element: elem, size: size, access: access, base: base, fieldName: fieldName)
                return (result, true)

            default:
                throw CompilationMessage("invalid member access expression. Expected vector or struct, got '\(baseType)'", access.span)
            }
        }

        let baseType = try infer(base, maxEvaluation)
        let baseEvaluation = base.evaluation ?? .runtime
        switch baseType.kind {
        case .reference(let space, let accessMode, let elem, _):
            let (res, isVec) = try accessImpl(elem)
            inferred(types.referenceType(addressSpace: space, element: res, accessMode: accessMode, isVectorComponent: isVec))
        case .pointer(let space, let accessMode, let elem):
            let (res, isVec) = try accessImpl(elem)
            inferred(types.referenceType(addressSpace: space, element: res, accessMode: accessMode, isVectorComponent: isVec))
        default:
            let (res, _) = try accessImpl(baseType)
            inferred(res)
        }
        evaluated(baseEvaluation)
    }

    private func vectorFieldAccess(
        element: WGSLType,
        size: UInt8,
        access: ASTExpression,
        base: ASTExpression,
        fieldName: ASTIdentifier
    ) throws -> WGSLType {
        let utf8 = fieldName.id.utf8
        let length = utf8.count
        var isValid = true
        var hasXYZW = false
        var hasRGBA = false
        var firstByte: UInt8 = 0

        for b in utf8 {
            if firstByte == 0 { firstByte = b }
            switch b {
            case 0x78, 0x79: // x, y
                hasXYZW = true
            case 0x7A: // z
                if size < 3 { isValid = false }
                hasXYZW = true
            case 0x77: // w
                if size != 4 { isValid = false }
                hasXYZW = true
            case 0x72, 0x67: // r, g
                hasRGBA = true
            case 0x62: // b
                if size < 3 { isValid = false }
                hasRGBA = true
            case 0x61: // a
                if size != 4 { isValid = false }
                hasRGBA = true
            default:
                throw CompilationMessage("invalid vector swizzle character", access.span)
            }
        }

        if !isValid || (hasRGBA && hasXYZW) {
            throw CompilationMessage("invalid vector swizzle member", access.span)
        }

        let baseConst = base.constantValue
        if length == 1 {
            if let cv = baseConst {
                guard let compIdx = vectorSwizzleComponentIndex(firstByte) else {
                    preconditionFailure("Validated swizzle character must have component index")
                }
                access.setConstantValue(cv.vectorValue.elements[Int(compIdx)])
            }
            return element
        }

        if length < 2 || length > 4 {
            throw CompilationMessage("invalid vector swizzle size", access.span)
        }

        if let cv = baseConst {
            let elems = cv.vectorValue.elements
            var resultElems: [ConstantValue] = []
            resultElems.reserveCapacity(length)
            for b in utf8 {
                guard let compIdx = vectorSwizzleComponentIndex(b) else {
                    preconditionFailure("Validated swizzle character must have component index")
                }
                resultElems.append(elems[Int(compIdx)])
            }
            access.setConstantValue(.vector(ConstantVector(elements: resultElems)))
        }
        return types.vectorType(size: UInt8(length), element: element)
    }

    private func visitIndexAccess(_ access: ASTExpression, base: ASTExpression, index: ASTExpression) throws {
        func constantIndexAccess(_ typeSize: Int?) throws {
            guard let constantIndex = index.constantValue else { return }
            let constantBase = base.constantValue
            var size = typeSize ?? 0
            if size == 0, let cb = constantBase {
                size = cb.upperBound
            }
            let idx = constantIndex.integerValue
            if idx < 0 || (size != 0 && Int(idx) >= size) {
                let bounds = size != 0 ? " [0..\(size - 1)]" : ""
                throw CompilationMessage("index \(idx) is out of bounds\(bounds)", access.span)
            }
            if index.inferredType === types.abstractIntType && constantBase == nil {
                try convertExprConstantValue(index, to: types.i32Type)
                index.inferredType = types.i32Type
            }
            if let cb = constantBase {
                access.setConstantValue(cb[Int(idx)])
            }
        }

        func accessImpl(_ baseType: WGSLType) throws -> (WGSLType, Bool) {
            var result: WGSLType? = nil
            var isVector = false
            switch baseType.kind {
            case .array(let elem, let arrSize):
                result = elem
                let constSize: Int? = if case .constant(let n) = arrSize { Int(n) } else { nil }
                try constantIndexAccess(constSize)
            case .vector(let elem, let size):
                isVector = true
                result = elem
                try constantIndexAccess(Int(size))
            case .matrix(let elem, let cols, let rows):
                result = types.vectorType(size: rows, element: elem)
                try constantIndexAccess(Int(cols))
            default:
                break
            }
            guard var res = result else {
                throw CompilationMessage("cannot index type '\(baseType)'", access.span)
            }
            if index.constantValue == nil, let concrete = concretize(res, types: types) {
                res = concrete
            }
            evaluated(max(base.evaluation ?? .runtime, index.evaluation ?? .runtime))
            return (res, isVector)
        }

        let baseType = try infer(base, maxEvaluation)
        let indexType = try infer(index, maxEvaluation)

        if !unify(types.i32Type, indexType) && !unify(types.u32Type, indexType) && !unify(types.abstractIntType, indexType) {
            throw CompilationMessage("index must be of type 'i32' or 'u32', found: '\(indexType)'", access.span)
        }

        switch baseType.kind {
        case .reference(let space, let accessMode, let elem, _):
            let (res, isVec) = try accessImpl(elem)
            inferred(types.referenceType(addressSpace: space, element: res, accessMode: accessMode, isVectorComponent: isVec))
        case .pointer(let space, let accessMode, let elem):
            let (res, isVec) = try accessImpl(elem)
            inferred(types.referenceType(addressSpace: space, element: res, accessMode: accessMode, isVectorComponent: isVec))
        default:
            let (res, _) = try accessImpl(baseType)
            inferred(res)
        }
    }

    private func binaryExpression(
        span: SourceSpan,
        expression: ASTExpression?,
        operation: ASTBinaryOperation,
        leftExpression: ASTExpression,
        rightExpression: ASTExpression
    ) throws {
        if operation == .shortCircuitAnd || operation == .shortCircuitOr {
            let lhsType = try infer(leftExpression, maxEvaluation)
            if lhsType === types.boolType, let lhsValue = leftExpression.constantValue {
                let lhsBool = lhsValue.boolValue
                let shortCircuits = (operation == .shortCircuitAnd && !lhsBool) || (operation == .shortCircuitOr && lhsBool)
                if shortCircuits {
                    let savedSuppress = suppressConstantErrors
                    suppressConstantErrors = true
                    defer { suppressConstantErrors = savedSuppress }

                    var rhsType = try infer(rightExpression, maxEvaluation)
                    if case .reference(_, _, let elem, _) = rhsType.kind {
                        rhsType = elem
                    }
                    if rhsType !== types.boolType {
                        throw CompilationMessage(
                            "no matching overload for operator \(operation.operatorName)(\(lhsType), \(rhsType))",
                            span
                        )
                    }
                    inferred(types.boolType)
                    evaluated(leftExpression.evaluation ?? .runtime)
                    if let expression {
                        expression.setConstantValue(.bool(operation == .shortCircuitOr))
                        shaderModule.hasShortCircuitConstant = true
                    }
                    return
                }
            }

            let rhsType = try infer(rightExpression, maxEvaluation)
            try chooseBinaryOverloadForInferred(
                span: span,
                expression: expression,
                operation: operation,
                overload: binaryOverloads[Int(operation.rawValue)],
                lhs: leftExpression,
                lhsType: lhsType,
                rhs: rightExpression,
                rhsType: rhsType
            )
            return
        }

        let lhsType = try infer(leftExpression, maxEvaluation)
        let rhsType = try infer(rightExpression, maxEvaluation)
        try chooseBinaryOverloadForInferred(
            span: span,
            expression: expression,
            operation: operation,
            overload: binaryOverloads[Int(operation.rawValue)],
            lhs: leftExpression,
            lhsType: lhsType,
            rhs: rightExpression,
            rhsType: rhsType
        )

        if operation == .divide || operation == .modulo, let resolvedRightType = rightExpression.inferredType {
            let opLabel = operation == .divide ? "division" : "modulo"
            var rightType = resolvedRightType
            if case .vector(let elem, _) = rightType.kind {
                rightType = elem
            }
            if satisfies(rightType, .integer) {
                if operation == .divide {
                    shaderModule.usesDivision = true
                } else {
                    shaderModule.usesModulo = true
                }
                if leftExpression.constantValue == nil, let rv = rightExpression.constantValue,
                    containsZero(rv, type: resolvedRightType)
                {
                    throw CompilationMessage("invalid \(opLabel) by zero", span)
                }
            }
        }
    }

    private func visitIdentifierExpression(_ expression: ASTExpression, ident: borrowing ASTIdentifier) throws {
        guard let binding = readVariable(ident.exact) else {
            throw CompilationMessage("unresolved identifier '\(ident.id)'", expression.span)
        }
        if binding.kind != .value {
            throw CompilationMessage("cannot use \(binding.kind.name) '\(ident.id)' as value", expression.span)
        }
        if binding.evaluation > maxEvaluation {
            throw CompilationMessage("cannot use \(binding.evaluation.name) value in \(maxEvaluation.name) expression", expression.span)
        }
        if inContinuingClause && binding.declaredAfterContinue {
            throw CompilationMessage(
                "the 'continuing' clause cannot use '\(ident.id)', which is declared after a 'continue' statement in the loop body",
                expression.span
            )
        }

        evaluated(binding.evaluation)
        inferred(binding.type)
        if let cv = binding.constantValue {
            expression.constantValue = cv
            expression.convertedTypeID = ObjectIdentifier(binding.type)
        }
    }

    private func visitCallExpression(_ call: ASTExpression, _ callData: ASTCallExpressionData) throws {
        let target = callData.target
        var isNamedType = false
        var isParameterizedType = false
        var isArrayType = false
        var hasTemplateArguments = false
        var targetExact = ExactString.empty

        switch target.kind {
        case .identifier(let ident):
            isNamedType = true
            targetExact = ident.exact
        case .elaboratedType(let base, _):
            isParameterizedType = true
            hasTemplateArguments = true
            targetExact = base.exact
        case .arrayType(let elem, _):
            isArrayType = true
            hasTemplateArguments = elem != nil
            targetExact = ExactString.array
        default:
            preconditionFailure("Unexpected call target kind")
        }

        let (isUniformity, isSubgroup) = UniformityAnalysis.classifyUniformityBuiltin(targetExact.raw)
        if isUniformity { shaderModule.usesUniformitySensitiveBuiltins = true }
        if isSubgroup { shaderModule.usesSubgroupBuiltins = true }

        var targetName = targetExact.raw
        var typeArguments = TypeArgumentList()
        let targetBinding = readVariable(targetExact)

        if let targetBinding {
            target.inferredType = targetBinding.type
            switch targetBinding.kind {
            case .type:
                let isTypeCtor: Bool = if case .typeConstructor = targetBinding.type.kind { true } else { false }
                if hasTemplateArguments && !isTypeCtor {
                    throw CompilationMessage("type '\(targetBinding.type)' does not take template arguments", target.span)
                }
                try validateF16Usage(call.span, targetBinding.type)
                callData.isConstructor = true

                if case .structure(let structure, let fields) = targetBinding.type.kind {
                    if !targetBinding.type.isConstructible {
                        throw CompilationMessage("struct is not constructible", call.span)
                    }
                    if discardResult == .yes {
                        throw CompilationMessage("value constructor evaluated but not used", call.span)
                    }
                    let numArgs = callData.arguments.count
                    let numFields = fields.count
                    if numArgs != 0 && numArgs != numFields {
                        let errorKind = numArgs < numFields ? "few" : "many"
                        throw CompilationMessage(
                            "struct initializer has too \(errorKind) inputs: expected \(numFields), found \(numArgs)",
                            call.span
                        )
                    }

                    var constantFields: [ExactString: ConstantValue] = [:]
                    var isConstant = true
                    var eval = Evaluation.constant
                    for i in 0..<numArgs {
                        let arg = callData.arguments[i]
                        let member = structure.members[i]
                        let memberKey = member.name.exact
                        guard let fieldType = fields[memberKey] else {
                            preconditionFailure("Struct field '\(member.name.id)' missing from type fields map")
                        }
                        let argType = try infer(arg, maxEvaluation)
                        eval = max(eval, arg.evaluation ?? .runtime)
                        if !unify(fieldType, argType) {
                            throw CompilationMessage(
                                "type in struct initializer does not match struct member type: expected '\(fieldType)', found '\(argType)'",
                                arg.span
                            )
                        }
                        arg.inferredType = fieldType
                        if arg.constantValue != nil {
                            try convertExprConstantValue(arg, to: fieldType)
                            if let converted = arg.constantValue {
                                constantFields[memberKey] = converted
                                continue
                            }
                        }
                        isConstant = false
                    }
                    if isConstant {
                        if numArgs > 0 {
                            if countConstantElements(for: targetBinding.type) != nil {
                                try setConstantValue(
                                    call,
                                    type: targetBinding.type,
                                    value: .structure(ConstantStruct(fields: constantFields))
                                )
                            } else if !suppressConstantErrors {
                                throw CompilationMessage("constant composite value exceeds maximum element limit", call.span)
                            }
                        } else if let zero = zeroValueIfWithinBudget(for: targetBinding.type) {
                            try setConstantValue(call, type: targetBinding.type, value: zero)
                        } else if !suppressConstantErrors {
                            throw CompilationMessage("constant composite value exceeds maximum element limit", call.span)
                        }
                    }
                    inferred(targetBinding.type)
                    evaluated(eval)
                    return
                }

                if case .vector(let elem, let size) = targetBinding.type.kind {
                    typeArguments.append(elem)
                    targetExact =
                        switch size {
                        case 2: ExactString.vec2
                        case 3: ExactString.vec3
                        default: ExactString.vec4
                        }
                    targetName = targetExact.raw
                } else if case .matrix(let elem, let cols, let rows) = targetBinding.type.kind {
                    typeArguments.append(elem)
                    targetExact =
                        switch (cols, rows) {
                        case (2, 2): ExactString.mat2x2
                        case (2, 3): ExactString.mat2x3
                        case (2, 4): ExactString.mat2x4
                        case (3, 2): ExactString.mat3x2
                        case (3, 3): ExactString.mat3x3
                        case (3, 4): ExactString.mat3x4
                        case (4, 2): ExactString.mat4x2
                        case (4, 3): ExactString.mat4x3
                        default: ExactString.mat4x4
                        }
                    targetName = targetExact.raw
                } else if case .primitive(let prim) = targetBinding.type.kind {
                    if targetName != prim.name {
                        targetExact = ExactString(prim.name)
                        targetName = targetExact.raw
                    }
                } else if case .array = targetBinding.type.kind {
                    isNamedType = false
                    isParameterizedType = false
                    isArrayType = true
                }

            case .function:
                if hasTemplateArguments {
                    throw CompilationMessage("function '\(targetName)' does not take template arguments", target.span)
                }
                guard case .function(let params, let retType, let mustUse, let isEntryPoint) = targetBinding.type.kind else {
                    preconditionFailure()
                }
                if maxEvaluation < .runtime {
                    throw CompilationMessage("cannot call function from \(maxEvaluation.name) context", call.span)
                }
                if isEntryPoint {
                    throw CompilationMessage("cannot call entry point '\(targetName)'", call.span)
                }
                let numArgs = callData.arguments.count
                let numParams = params.count
                if numArgs != numParams {
                    let errorKind = numArgs < numParams ? "few" : "many"
                    throw CompilationMessage(
                        "funtion call has too \(errorKind) arguments: expected \(numParams), found \(numArgs)",
                        call.span
                    )
                }
                if discardResult == .yes && mustUse {
                    throw CompilationMessage("ignoring return value of function '\(targetName)' annotated with @must_use", call.span)
                }
                if discardResult == .no && retType.isPrimitive(.void) {
                    throw CompilationMessage("function '\(targetName)' does not return a value", call.span)
                }

                func canPassBufferPointerArgument(_ paramType: WGSLType, _ argType: WGSLType) -> Bool {
                    guard case .pointer(let toSpace, let toAccess, let toElem) = paramType.kind,
                        case .pointer(let fromSpace, let fromAccess, let fromElem) = argType.kind,
                        fromSpace == toSpace && fromAccess == toAccess,
                        case .buffer(let toBuf) = toElem.kind,
                        case .buffer(let fromBuf) = fromElem.kind
                    else {
                        return false
                    }
                    if toBuf.isUnsized { return true }
                    if case .constant(let fromSize) = fromBuf, case .constant(let toSize) = toBuf {
                        return fromSize >= toSize
                    }
                    return false
                }

                for i in 0..<numArgs {
                    let arg = callData.arguments[i]
                    let paramType = params[i]
                    let argType = try infer(arg, maxEvaluation)
                    if !unify(paramType, argType) && !canPassBufferPointerArgument(paramType, argType) {
                        throw CompilationMessage(
                            "type in function call does not match parameter type: expected '\(paramType)', found '\(argType)'",
                            arg.span
                        )
                    }
                    let isArgPtr: Bool = if case .pointer = argType.kind { true } else { false }
                    let resolvedArgType = isArgPtr ? argType : paramType
                    arg.inferredType = resolvedArgType
                    if arg.constantValue != nil {
                        try convertExprConstantValue(arg, to: resolvedArgType)
                    }
                }
                inferred(retType)
                evaluated(.runtime)
                return

            case .value:
                throw CompilationMessage("cannot call value of type '\(targetBinding.type)'", target.span)
            }
        }

        if isParameterizedType, case .elaboratedType(_, let args) = target.kind {
            for arg in args {
                typeArguments.append(try resolve(arg))
            }
        }

        if isNamedType || isParameterizedType {
            callData.resolvedTarget = targetName
            if let result = try chooseOverload(
                kind: "initializer",
                span: call.span,
                expression: call,
                target: targetExact,
                callArguments: callData.arguments,
                typeArguments: typeArguments
            ) {
                target.inferredType = result
                if callData.isConstructor {
                    return
                }

                if let firstByte = targetName.utf8.first {
                    switch firstByte {
                    case 0x61: // 'a'
                        if targetName == "atomicCompareExchangeWeak" {
                            shaderModule.usesAtomicCompareExchange = true
                        }
                    case 0x64: // 'd'
                        switch targetName {
                        case "dot": shaderModule.usesDot = true
                        case "dot4I8Packed": shaderModule.usesDot4I8Packed = true
                        case "dot4U8Packed": shaderModule.usesDot4U8Packed = true
                        default: break
                        }
                    case 0x65: // 'e'
                        if targetName == "extractBits" {
                            shaderModule.usesExtractBits = true
                        }
                    case 0x66: // 'f'
                        switch targetName {
                        case "frexp": shaderModule.usesFrexp = true
                        case "firstLeadingBit": shaderModule.usesFirstLeadingBit = true
                        case "firstTrailingBit": shaderModule.usesFirstTrailingBit = true
                        default: break
                        }
                    case 0x69: // 'i'
                        if targetName == "insertBits" {
                            shaderModule.usesInsertBits = true
                        }
                    case 0x6D: // 'm'
                        if targetName == "modf" {
                            shaderModule.usesModf = true
                        }
                    case 0x71: // 'q'
                        if !shaderModule.enabledExtensions.contains(.subgroups) && targetName.hasPrefix("quad") {
                            throw CompilationMessage("'\(targetName)' requires the 'subgroups' extension to be enabled", call.span)
                        }
                    case 0x73: // 's'
                        if targetName == "sign" {
                            shaderModule.usesSign = true
                        } else if !shaderModule.enabledExtensions.contains(.subgroups) && targetName.hasPrefix("subgroup") {
                            throw CompilationMessage("'\(targetName)' requires the 'subgroups' extension to be enabled", call.span)
                        }
                    case 0x74: // 't'
                        switch targetName {
                        case "textureGather", "textureGatherCompare", "textureSample", "textureSampleBias",
                            "textureSampleCompare", "textureSampleCompareLevel", "textureSampleGrad", "textureSampleLevel":
                            if targetName == "textureGather" {
                                let comp = callData.arguments[0]
                                if let compType = comp.inferredType, satisfies(compType, .concreteInteger) {
                                    guard let cv = comp.constantValue else {
                                        throw CompilationMessage("the component argument must be a const-expression", comp.span)
                                    }
                                    let compVal = cv.integerValue
                                    if compVal < 0 || compVal > 3 {
                                        throw CompilationMessage(
                                            "the component argument must be at least 0 and at most 3. component is \(compVal)",
                                            comp.span
                                        )
                                    }
                                }
                            }
                            if let lastArg = callData.arguments.last,
                                let lastArgType = lastArg.inferredType,
                                case .vector(let elem, let size) = lastArgType.kind,
                                (size == 2 || size == 3) && elem === types.i32Type
                            {
                                guard let cv = lastArg.constantValue else {
                                    throw CompilationMessage("the offset argument must be a const-expression", lastArg.span)
                                }
                                let elems = cv.vectorValue.elements
                                for i in 0..<Int(size) {
                                    guard case .i32(let val) = elems[i] else { preconditionFailure() }
                                    if val < -8 || val > 7 {
                                        throw CompilationMessage(
                                            "each component of the offset argument must be at least -8 and at most 7. offset component \(i) is \(val)",
                                            lastArg.span
                                        )
                                    }
                                }
                            }
                        default:
                            break
                        }
                    case 0x77: // 'w'
                        if targetName == "workgroupUniformLoad" {
                            if let argType = callData.arguments[0].inferredType,
                                case .pointer(_, _, let elem) = argType.kind,
                                case .atomic = elem.kind
                            {
                                shaderModule.usesWorkgroupUniformLoadAtomic = true
                            } else {
                                shaderModule.usesWorkgroupUniformLoad = true
                            }
                        }
                    default:
                        break
                    }
                }
                return
            }

            if targetName == "bitcast" {
                callData.resolvedTarget = targetName
                try checkBitcast(call, callData, typeArguments: typeArguments)
                return
            }
            if targetName == "bufferLength" {
                callData.resolvedTarget = targetName
                try checkBufferLength(call, callData, typeArguments: typeArguments)
                return
            }
            if targetName == "bufferView" {
                callData.resolvedTarget = targetName
                try checkBufferView(call, callData, typeArguments: typeArguments, isArrayView: false)
                return
            }
            if targetName == "bufferArrayView" {
                callData.resolvedTarget = targetName
                try checkBufferView(call, callData, typeArguments: typeArguments, isArrayView: true)
                return
            }

            throw CompilationMessage("unresolved call target '\(targetName)'", target.span)
        }

        // Array constructor
        assert(isArrayType)
        callData.resolvedTarget = "array"
        var maybeArrayElemExpr: ASTExpression? = nil
        var maybeArrayCountExpr: ASTExpression? = nil
        if case .arrayType(let e, let c) = target.kind {
            maybeArrayElemExpr = e
            maybeArrayCountExpr = c
        }
        let aliasArrayInfo: (element: WGSLType, size: ArraySize)? = {
            if let binding = targetBinding, case .array(let e, let s) = binding.type.kind {
                return (e, s)
            }
            return nil
        }()

        let elementType: WGSLType
        let elementCount: UInt32

        if maybeArrayElemExpr != nil || aliasArrayInfo != nil {
            if (maybeArrayElemExpr != nil && maybeArrayCountExpr == nil) || (aliasArrayInfo?.size.isRuntimeSized == true) {
                throw CompilationMessage("cannot construct a runtime-sized array", call.span)
            }

            let elementCountType: WGSLType
            let constCount: ConstantValue?
            if let aliasInfo = aliasArrayInfo {
                elementType = aliasInfo.element
                elementCountType = types.u32Type
                if case .constant(let n) = aliasInfo.size {
                    constCount = .u32(n)
                } else {
                    constCount = nil
                }
            } else if let arrayElemExpr = maybeArrayElemExpr, let arrayCountExpr = maybeArrayCountExpr {
                elementType = try resolve(arrayElemExpr)
                elementCountType = try infer(arrayCountExpr, maxEvaluation)
                constCount = arrayCountExpr.constantValue
            } else {
                preconditionFailure("Array constructor must have alias info or element and count expressions")
            }

            if !unify(types.i32Type, elementCountType) && !unify(types.u32Type, elementCountType) {
                throw CompilationMessage("array count must be an i32 or u32 value, found '\(elementCountType)'", target.span)
            }
            if !elementType.isConstructible {
                throw CompilationMessage("'\(elementType)' cannot be used as an element type of an array", target.span)
            }

            guard let constCount else {
                throw CompilationMessage("array must have constant size in order to be constructed", call.span)
            }
            let intCount = constCount.integerValue
            if intCount < 1 {
                throw CompilationMessage("array count must be greater than 0", call.span)
            }
            if intCount > Int64(UInt16.max) {
                throw CompilationMessage("array count (\(intCount)) must be less than 65536", call.span)
            }
            elementCount = UInt32(intCount)

            let numArgs = callData.arguments.count
            if numArgs != 0 && numArgs != Int(elementCount) {
                let errorKind = numArgs < Int(elementCount) ? "few" : "many"
                throw CompilationMessage(
                    "array constructor has too \(errorKind) elements: expected \(elementCount), found \(numArgs)",
                    call.span
                )
            }

            for arg in callData.arguments {
                let argType = try infer(arg, maxEvaluation)
                if !unify(elementType, argType) {
                    throw CompilationMessage("'\(argType)' cannot be used to construct an array of '\(elementType)'", arg.span)
                }
                arg.inferredType = elementType
            }
        } else {
            guard let firstArg = callData.arguments.first else {
                throw CompilationMessage("cannot infer array element type from constructor", call.span)
            }
            elementCount = UInt32(callData.arguments.count)
            var inferredElementType = try infer(firstArg, maxEvaluation)
            if case .reference(_, _, let elem, _) = inferredElementType.kind {
                inferredElementType = elem
            }
            if !inferredElementType.isConstructible {
                throw CompilationMessage("'\(inferredElementType)' cannot be used as an element type of an array", target.span)
            }
            for i in 1..<callData.arguments.count {
                let arg = callData.arguments[i]
                var argType = try infer(arg, maxEvaluation)
                if case .reference(_, _, let elem, _) = argType.kind {
                    argType = elem
                }
                if unify(inferredElementType, argType) {
                    continue
                }
                if unify(argType, inferredElementType) {
                    inferredElementType = argType
                    continue
                }
                throw CompilationMessage("cannot infer common array element type from constructor arguments", arg.span)
            }
            elementType = inferredElementType
            for arg in callData.arguments {
                arg.inferredType = elementType
            }
        }

        callData.isConstructor = true
        let resultType = types.arrayType(element: elementType, size: .constant(elementCount))
        if resultType.compositeNestingDepth > WGSLType.maxCompositeNestingDepth {
            throw CompilationMessage(
                "composite type may not be nested more than \(WGSLType.maxCompositeNestingDepth) levels",
                call.span
            )
        }
        inferred(resultType)

        var constElems: [ConstantValue] = []
        constElems.reserveCapacity(callData.arguments.count)
        var isConstant = true
        var eval = Evaluation.constant
        for arg in callData.arguments {
            eval = max(eval, arg.evaluation ?? .runtime)
            if arg.constantValue == nil {
                isConstant = false
            } else {
                try convertExprConstantValue(arg, to: elementType)
                if let cv = arg.constantValue {
                    constElems.append(cv)
                } else {
                    isConstant = false
                }
            }
        }
        evaluated(eval)
        if isConstant {
            if !callData.arguments.isEmpty {
                if callData.arguments.count > 2047 {
                    throw CompilationMessage("constant array cannot have more than 2047 elements", call.span)
                }
                if countConstantElements(for: resultType) != nil {
                    try setConstantValue(call, type: resultType, value: .array(ConstantArray(elements: constElems)))
                } else if !suppressConstantErrors {
                    throw CompilationMessage("constant composite value exceeds maximum element limit", call.span)
                }
            } else if let zero = zeroValueIfWithinBudget(for: resultType) {
                try setConstantValue(call, type: resultType, value: zero)
            } else if !suppressConstantErrors {
                throw CompilationMessage("constant composite value exceeds maximum element limit", call.span)
            }
        }
    }

    private func checkBitcast(_ call: ASTExpression, _ callData: ASTCallExpressionData, typeArguments: borrowing TypeArgumentList) throws {
        if callData.arguments.count != 1 {
            throw CompilationMessage("bitcast expects a single argument, found \(callData.arguments.count)", call.span)
        }
        if typeArguments.count != 1 {
            throw CompilationMessage("bitcast expects a single template argument, found \(typeArguments.count)", call.span)
        }
        if discardResult == .yes {
            throw CompilationMessage("cannot discard the result of bitcast", call.span)
        }

        let argument = callData.arguments[0]
        let dstType = typeArguments[0]
        var srcType = try infer(argument, maxEvaluation)
        if case .reference(_, _, let elem, _) = srcType.kind {
            srcType = elem
        }

        func primPrim(_ p1: WGSLType, _ p2: WGSLType) -> Bool {
            (satisfies(p1, .concrete32BitNumber) && satisfies(p2, .concrete32BitNumber))
                || (p1 === types.f16Type && p2 === types.f16Type)
        }
        func vec16To32(_ e1: WGSLType, _ s1: UInt8, _ e2: WGSLType, _ s2: UInt8) -> Bool {
            s1 == 2 && satisfies(e1, .concrete32BitNumber) && s2 == 4 && e2 === types.f16Type
        }
        func vecPrim(_ ve: WGSLType, _ vs: UInt8, _ p: WGSLType) -> Bool {
            vs == 2 && ve === types.f16Type && satisfies(p, .concrete32BitNumber)
        }

        let allowed: Bool
        switch (dstType.kind, srcType.kind) {
        case (.vector(let de, let ds), .vector(let se, let ss)):
            allowed =
                (ss == ds && primPrim(se, de))
                || vec16To32(se, ss, de, ds)
                || vec16To32(de, ds, se, ss)
        case (.vector(let de, let ds), _):
            allowed = vecPrim(de, ds, srcType)
        case (_, .vector(let se, let ss)):
            allowed = vecPrim(se, ss, dstType)
        default:
            allowed = primPrim(srcType, dstType)
        }

        if allowed {
            callData.target.inferredType = dstType
            if let cv = argument.constantValue {
                do {
                    let res = try constantBitcast(dstType, [cv])
                    try setConstantValue(call, type: dstType, value: res)
                } catch let error as ConstantError {
                    throw CompilationMessage(error.message, call.span)
                }
            }
            evaluated(argument.evaluation ?? .runtime)
            inferred(dstType)
            return
        }

        let concreteType = concretize(srcType, types: types) ?? srcType
        throw CompilationMessage("cannot bitcast from '\(concreteType)' to '\(dstType)'", call.span)
    }

    private func checkBufferLength(
        _ call: ASTExpression,
        _ callData: ASTCallExpressionData,
        typeArguments: borrowing TypeArgumentList
    ) throws {
        if !typeArguments.isEmpty {
            throw CompilationMessage("bufferLength does not take template arguments", call.span)
        }
        if callData.arguments.count != 1 {
            throw CompilationMessage("bufferLength expects a single argument, found \(callData.arguments.count)", call.span)
        }
        if discardResult == .yes {
            throw CompilationMessage("cannot discard the result of bufferLength", call.span)
        }
        if maxEvaluation < .runtime {
            throw CompilationMessage("cannot call bufferLength from \(maxEvaluation.name) context", call.span)
        }

        let argType = try infer(callData.arguments[0], .runtime)
        guard case .pointer(_, _, let elem) = argType.kind, case .buffer = elem.kind else {
            throw CompilationMessage("bufferLength argument must be a pointer to a buffer, found '\(argType)'", callData.arguments[0].span)
        }
        shaderModule.usesBufferView = true
        callData.resolvedTarget = "bufferLength"
        inferred(types.u32Type)
        evaluated(.runtime)
    }

    private func checkBufferView(
        _ call: ASTExpression,
        _ callData: ASTCallExpressionData,
        typeArguments: borrowing TypeArgumentList,
        isArrayView: Bool
    ) throws {
        let funcName = isArrayView ? "bufferArrayView" : "bufferView"
        let expectedArgs = isArrayView ? 3 : 2
        if typeArguments.count != 1 {
            throw CompilationMessage("\(funcName) expects 1 template argument, found \(typeArguments.count)", call.span)
        }
        if callData.arguments.count != expectedArgs {
            throw CompilationMessage("\(funcName) expects \(expectedArgs) arguments, found \(callData.arguments.count)", call.span)
        }
        if discardResult == .yes {
            throw CompilationMessage("cannot discard the result of \(funcName)", call.span)
        }
        if maxEvaluation < .runtime {
            throw CompilationMessage("cannot call \(funcName) from \(maxEvaluation.name) context", call.span)
        }

        let viewType = typeArguments[0]
        let isViewBuffer: Bool = if case .buffer = viewType.kind { true } else { false }
        if !viewType.isHostShareable || isViewBuffer || viewType.containsOverrideArray || viewType.containsOverrideBuffer {
            throw CompilationMessage("'\(viewType)' cannot be used as the view type of \(funcName)", call.span)
        }
        if isArrayView && !viewType.containsRuntimeArray {
            throw CompilationMessage("'\(viewType)' must contain a runtime-sized array for bufferArrayView", call.span)
        }

        let bufArgType = try infer(callData.arguments[0], .runtime)
        guard case .pointer(let bufSpace, let bufAccess, let bufElem) = bufArgType.kind, case .buffer = bufElem.kind else {
            throw CompilationMessage(
                "\(funcName) first argument must be a pointer to a buffer, found '\(bufArgType)'",
                callData.arguments[0].span
            )
        }

        if viewType.containsAtomic {
            let validAtomicSpace = bufSpace == .workgroup || (bufSpace == .storage && bufAccess == .readWrite)
            if !validAtomicSpace {
                throw CompilationMessage("atomic view type '\(viewType)' requires workgroup or read_write storage buffer", call.span)
            }
        }

        func checkIntArg(_ expr: ASTExpression, _ argName: String) throws {
            var argType = try infer(expr, .runtime)
            if case .reference(_, _, let elem, _) = argType.kind {
                argType = elem
                expr.inferredType = argType
            }
            if argType !== types.i32Type && argType !== types.u32Type && argType !== types.abstractIntType {
                throw CompilationMessage("\(funcName) \(argName) argument must be an i32 or u32, found '\(argType)'", expr.span)
            }
            if argType === types.abstractIntType {
                if let constantValue = expr.constantValue, constantValue.integerValue < 0 {
                    throw CompilationMessage("\(funcName) \(argName) cannot be negative", expr.span)
                }
                try convertExprConstantValue(expr, to: types.u32Type)
                expr.inferredType = types.u32Type
            }
        }

        try checkIntArg(callData.arguments[1], "offset")
        if isArrayView {
            try checkIntArg(callData.arguments[2], "size")
        }

        let returnPtrType = types.pointerType(addressSpace: bufSpace, element: viewType, accessMode: bufAccess)
        callData.resolvedTarget = funcName
        callData.target.inferredType = returnPtrType
        inferred(returnPtrType)
        evaluated(.runtime)
    }

    private func visitUnaryExpression(_ unary: ASTExpression, operand: ASTExpression, op: ASTUnaryOperation) throws {
        if op == .addressOf {
            let type = try infer(operand, .runtime)
            guard case .reference(let space, let accessMode, let elem, let isVecComp) = type.kind else {
                throw CompilationMessage("cannot take address of expression", unary.span)
            }
            if space == .handle {
                throw CompilationMessage("cannot take the address of expression in handle address space", unary.span)
            }
            if isVecComp {
                throw CompilationMessage("cannot take the address of a vector component", unary.span)
            }
            evaluated(.runtime)
            inferred(types.pointerType(addressSpace: space, element: elem, accessMode: accessMode))
            return
        }

        if op == .dereference {
            shaderModule.needsPointerRewrite = true
            let type = try infer(operand, .runtime)
            guard case .pointer(let space, let accessMode, let elem) = type.kind else {
                throw CompilationMessage("cannot dereference expression of type '\(type)'", unary.span)
            }
            if case .buffer = elem.kind {
                throw CompilationMessage("cannot dereference expression of type '\(type)'", unary.span)
            }
            evaluated(.runtime)
            inferred(types.referenceType(addressSpace: space, element: elem, accessMode: accessMode))
            return
        }

        let operandType = try infer(operand, maxEvaluation)
        let opName = op.operatorName
        try chooseUnaryOverloadForInferred(
            span: unary.span,
            expression: unary,
            target: opName,
            overload: unaryOverloads[Int(op.rawValue)],
            operand: operand,
            operandType: operandType
        )
    }

    private func visitArrayTypeExpression(_ array: ASTExpression, elementTypeExpr: ASTExpression?, elementCountExpr: ASTExpression?) throws
    {
        guard let elementTypeExpr else {
            throw CompilationMessage("'array' requires at least 1 template argument", array.span)
        }
        let elemType = try resolve(elementTypeExpr)
        if !elemType.hasCreationFixedFootprint {
            throw CompilationMessage("'\(elemType)' cannot be used as an element type of an array", array.span)
        }

        var size: ArraySize = .runtime
        if let elementCountExpr {
            let countType = try infer(elementCountExpr, min(maxEvaluation, .override))
            if !unify(types.i32Type, countType) && !unify(types.u32Type, countType) {
                throw CompilationMessage("array count must be an i32 or u32 value, found '\(countType)'", array.span)
            }
            if var value = elementCountExpr.constantValue {
                let concreteCountType = concretize(countType, types: types) ?? countType
                try convertValue(span: elementCountExpr.span, type: concreteCountType, value: &value)
                let count = value.integerValue
                if count < 1 {
                    throw CompilationMessage("array count must be greater than 0", array.span)
                }
                size = .constant(UInt32(count))
            } else {
                var countExpr = elementCountExpr
                if case .identifier(let ident) = countExpr.kind {
                    let key = ident.exact
                    if let existing = arrayCountOverrides[key] {
                        countExpr = existing
                    } else {
                        arrayCountOverrides[key] = countExpr
                    }
                }
                size = .override(countExpr)
            }
        }

        let arrayType = types.arrayType(element: elemType, size: size)
        if arrayType.compositeNestingDepth > WGSLType.maxCompositeNestingDepth {
            throw CompilationMessage(
                "composite type may not be nested more than \(WGSLType.maxCompositeNestingDepth) levels",
                array.span
            )
        }
        inferred(arrayType)
        evaluated(.constant)
    }

    private func visitElaboratedTypeExpression(_ expr: ASTExpression, base: ASTIdentifier, arguments: [ASTExpression]) throws {
        let baseType = try lookupType(base)
        guard case .typeConstructor(_, let construct) = baseType.kind else {
            throw CompilationMessage("type '\(baseType)' does not take template arguments", expr.span)
        }
        let constructed = try construct(self, expr, base, arguments)
        inferred(constructed)
        evaluated(.constant)
    }

    // MARK: - Overloads

    private func chooseUnaryOverloadForInferred(
        span: SourceSpan,
        expression: ASTExpression?,
        target: String,
        overload: OverloadedDeclaration?,
        operand: ASTExpression,
        operandType: WGSLType
    ) throws {
        guard let overload else { return }
        guard let selected = resolveOverloads1(types: types, candidates: overload.candidates(forArity: 1), arg0: operandType)
        else {
            throw CompilationMessage("no matching overload for operator \(target)(\(operandType.description))", span)
        }
        if discardResult == .yes && overload.mustUse {
            throw CompilationMessage("ignoring return value of builtin '\(target)'", span)
        }
        let selectedArgType = selected[0]
        operand.inferredType = selectedArgType
        inferred(selected.result)

        var eval = operand.evaluation ?? .runtime
        var operandConst: ConstantValue? = nil
        if operand.constantValue != nil {
            try convertExprConstantValue(operand, to: selectedArgType)
            operandConst = operand.constantValue
        }

        let constantFunction = overload.constantFunction
        if constantFunction == nil && maxEvaluation < .runtime && !suppressConstantErrors {
            throw CompilationMessage("cannot call function from \(maxEvaluation.name) context", span)
        }
        if constantFunction == nil { eval = .runtime }
        evaluated(eval)

        if let operandConst, let constantFunction {
            scratchConstArgs.removeAll(keepingCapacity: true)
            scratchConstArgs.append(operandConst)
            do {
                let result = try constantFunction(selected.result, scratchConstArgs)
                if let expression {
                    try setConstantValue(expression, type: selected.result, value: result)
                }
            } catch let error as ConstantError {
                if !suppressConstantErrors {
                    throw CompilationMessage(error.message, span)
                }
            }
        } else if let validate = overload.validationFunction {
            if let err = validate([operandConst], selected.parametersArray()) {
                throw CompilationMessage(err, span)
            }
        }
    }

    @inline(__always)
    private func fastResolveBinaryOverload(
        _ operation: ASTBinaryOperation,
        _ rawLHS: WGSLType,
        _ rawRHS: WGSLType
    ) -> SelectedOverload? {
        var lt = rawLHS
        if case .reference(_, let access, let elem, _) = lt.kind {
            if access == .write { return nil }
            lt = elem
        }
        var rt = rawRHS
        if case .reference(_, let access, let elem, _) = rt.kind {
            if access == .write { return nil }
            rt = elem
        }
        if lt !== rt {
            return nil
        }
        switch lt.kind {
        case .primitive(let p):
            let isNumeric = (p == .i32 || p == .u32 || p == .f32 || p == .f16 || p == .abstractInt || p == .abstractFloat)
            switch operation {
            case .add, .subtract, .multiply, .divide, .modulo:
                return isNumeric ? SelectedOverload(p0: lt, p1: lt, p2: nil, p3: nil, overflow: nil, count: 2, result: lt) : nil
            case .lessThan, .lessEqual, .greaterThan, .greaterEqual:
                return isNumeric ? SelectedOverload(p0: lt, p1: lt, p2: nil, p3: nil, overflow: nil, count: 2, result: types.boolType) : nil
            case .equal, .notEqual:
                return (isNumeric || p == .bool)
                    ? SelectedOverload(p0: lt, p1: lt, p2: nil, p3: nil, overflow: nil, count: 2, result: types.boolType) : nil
            case .shortCircuitAnd, .shortCircuitOr:
                return p == .bool
                    ? SelectedOverload(p0: lt, p1: lt, p2: nil, p3: nil, overflow: nil, count: 2, result: types.boolType) : nil
            default:
                return nil
            }
        case .vector(let elem, _):
            if case .primitive(let p) = elem.kind,
                p == .i32 || p == .u32 || p == .f32 || p == .f16 || p == .abstractInt || p == .abstractFloat
            {
                switch operation {
                case .add, .subtract, .multiply, .divide, .modulo:
                    return SelectedOverload(p0: lt, p1: lt, p2: nil, p3: nil, overflow: nil, count: 2, result: lt)
                default:
                    return nil
                }
            }
            return nil
        default:
            return nil
        }
    }

    private func chooseBinaryOverloadForInferred(
        span: SourceSpan,
        expression: ASTExpression?,
        operation: ASTBinaryOperation,
        overload: OverloadedDeclaration?,
        lhs: ASTExpression,
        lhsType: WGSLType,
        rhs: ASTExpression,
        rhsType: WGSLType
    ) throws {
        guard let overload else { return }
        let selectedOpt =
            fastResolveBinaryOverload(operation, lhsType, rhsType)
            ?? resolveOverloads2(
                types: types,
                candidates: overload.candidates(forArity: 2),
                arg0: lhsType,
                arg1: rhsType
            )
        guard let selected = selectedOpt else {
            throw CompilationMessage(
                "no matching overload for operator \(operation.operatorName)(\(lhsType.description), \(rhsType.description))",
                span
            )
        }
        if discardResult == .yes && overload.mustUse {
            throw CompilationMessage("ignoring return value of builtin '\(operation.operatorName)'", span)
        }
        let selectedLHS = selected[0]
        let selectedRHS = selected[1]
        lhs.inferredType = selectedLHS
        rhs.inferredType = selectedRHS
        inferred(selected.result)

        var eval = max(lhs.evaluation ?? .runtime, rhs.evaluation ?? .runtime)
        var lhsConst: ConstantValue? = nil
        if lhs.constantValue != nil {
            try convertExprConstantValue(lhs, to: selectedLHS)
            lhsConst = lhs.constantValue
        }
        var rhsConst: ConstantValue? = nil
        if rhs.constantValue != nil {
            try convertExprConstantValue(rhs, to: selectedRHS)
            rhsConst = rhs.constantValue
        }

        let constantFunction = overload.constantFunction
        if constantFunction == nil && maxEvaluation < .runtime && !suppressConstantErrors {
            throw CompilationMessage("cannot call function from \(maxEvaluation.name) context", span)
        }
        if constantFunction == nil { eval = .runtime }
        evaluated(eval)

        if let lhsConst, let rhsConst, let constantFunction {
            scratchConstArgs.removeAll(keepingCapacity: true)
            scratchConstArgs.append(lhsConst)
            scratchConstArgs.append(rhsConst)
            do {
                let result = try constantFunction(selected.result, scratchConstArgs)
                if let expression {
                    try setConstantValue(expression, type: selected.result, value: result)
                }
            } catch let error as ConstantError {
                if !suppressConstantErrors {
                    throw CompilationMessage(error.message, span)
                }
            }
        } else if let validate = overload.validationFunction {
            if let err = validate([lhsConst, rhsConst], selected.parametersArray()) {
                throw CompilationMessage(err, span)
            }
        }
    }

    private func chooseOverload(
        kind: String,
        span: SourceSpan,
        expression: ASTExpression?,
        target: ExactString,
        callArguments: [ASTExpression],
        typeArguments: borrowing TypeArgumentList
    ) throws -> WGSLType? {
        guard let overload = overloads[target] else {
            return nil
        }
        if !typeArguments.isEmpty && overload.kind != .constructor {
            throw CompilationMessage("builtin '\(target.raw)' does not take template arguments", span)
        }
        for arg in callArguments {
            _ = try infer(arg, maxEvaluation)
        }
        return try chooseOverloadForInferredArguments(
            kind: kind,
            span: span,
            expression: expression,
            target: target.raw,
            overload: overload,
            callArguments: callArguments,
            typeArguments: typeArguments
        )
    }

    @inline(__always)
    private func fastResolveVecConstructor(
        target: String,
        callArguments: [ASTExpression],
        typeArguments: borrowing TypeArgumentList
    ) -> SelectedOverload? {
        guard typeArguments.count == 1 else { return nil }
        let vecSize: UInt8
        switch target {
        case "vec2": vecSize = 2
        case "vec3": vecSize = 3
        case "vec4": vecSize = 4
        default: return nil
        }
        let elem = typeArguments[0]
        guard case .primitive(let p) = elem.kind,
            p == .f32 || p == .f16 || p == .i32 || p == .u32 || p == .bool
        else { return nil }
        let argCount = callArguments.count
        if argCount == 0 {
            return SelectedOverload(
                p0: nil,
                p1: nil,
                p2: nil,
                p3: nil,
                overflow: nil,
                count: 0,
                result: types.vectorType(size: vecSize, element: elem)
            )
        }
        if argCount == 1 {
            guard var argT = callArguments[0].inferredType else { return nil }
            if case .reference(_, let acc, let inner, _) = argT.kind {
                if acc == .write { return nil }
                argT = inner
            }
            if argT === elem || conversionRank(from: argT, to: elem) != nil {
                return SelectedOverload(
                    p0: elem,
                    p1: nil,
                    p2: nil,
                    p3: nil,
                    overflow: nil,
                    count: 1,
                    result: types.vectorType(size: vecSize, element: elem)
                )
            }
            return nil
        }
        if argCount == Int(vecSize) {
            for i in 0..<argCount {
                guard var argT = callArguments[i].inferredType else { return nil }
                if case .reference(_, let acc, let inner, _) = argT.kind {
                    if acc == .write { return nil }
                    argT = inner
                }
                if argT !== elem && conversionRank(from: argT, to: elem) == nil {
                    return nil
                }
            }
            let res = types.vectorType(size: vecSize, element: elem)
            return SelectedOverload(
                p0: elem,
                p1: elem,
                p2: vecSize >= 3 ? elem : nil,
                p3: vecSize >= 4 ? elem : nil,
                overflow: nil,
                count: argCount,
                result: res
            )
        }
        return nil
    }

    private func chooseOverloadForInferredArguments(
        kind: String,
        span: SourceSpan,
        expression: ASTExpression?,
        target: String,
        overload: OverloadedDeclaration?,
        callArguments: [ASTExpression],
        typeArguments: borrowing TypeArgumentList
    ) throws -> WGSLType? {
        guard let overload else { return nil }

        let selectedOpt: SelectedOverload? =
            if overload.kind == .constructor && !typeArguments.isEmpty {
                fastResolveVecConstructor(target: target, callArguments: callArguments, typeArguments: typeArguments)
                    ?? resolveOverloads(
                        types: types,
                        candidates: overload.candidates(forArity: callArguments.count),
                        callArguments: callArguments,
                        typeArguments: typeArguments
                    )
            } else {
                resolveOverloads(
                    types: types,
                    candidates: overload.candidates(forArity: callArguments.count),
                    callArguments: callArguments,
                    typeArguments: typeArguments
                )
            }

        if let selected = selectedOpt {
            if discardResult == .yes && overload.mustUse {
                throw CompilationMessage("ignoring return value of builtin '\(target)'", span)
            }
            if discardResult == .no && selected.result.isPrimitive(.void) {
                throw CompilationMessage("builtin '\(target)' does not return a value", span)
            }

            let argCount = callArguments.count
            for i in 0..<argCount {
                callArguments[i].inferredType = selected[i]
            }
            inferred(selected.result)

            if let expression, case .call(let callData) = expression.kind {
                callData.isConstructor = overload.kind == .constructor
                callData.visibility = overload.visibility
                if overload.visibility != .all {
                    shaderModule.hasRestrictedVisibilityCall = true
                }
                callData.validationFunction = overload.validationFunction
                if callData.isFloatToIntConversion(resultType: selected.result) {
                    shaderModule.usesFtoi = true
                }
            }

            var isConstant = true
            var eval = Evaluation.constant
            for i in 0..<argCount {
                let arg = callArguments[i]
                eval = max(eval, arg.evaluation ?? .runtime)
                if arg.constantValue == nil {
                    isConstant = false
                } else {
                    try convertExprConstantValue(arg, to: selected[i])
                    if arg.constantValue == nil {
                        isConstant = false
                    }
                }
            }

            let constantFunction = overload.constantFunction
            if constantFunction == nil && maxEvaluation < .runtime {
                if !suppressConstantErrors {
                    throw CompilationMessage("cannot call function from \(maxEvaluation.name) context", span)
                }
            }
            if constantFunction == nil {
                eval = .runtime
            }
            evaluated(eval)

            if isConstant, let constantFunction {
                scratchConstArgs.removeAll(keepingCapacity: true)
                for arg in callArguments {
                    guard let cv = arg.constantValue else {
                        preconditionFailure("Constant call argument missing constantValue")
                    }
                    scratchConstArgs.append(cv)
                }
                do {
                    let result = try constantFunction(selected.result, scratchConstArgs)
                    if let expression {
                        try setConstantValue(expression, type: selected.result, value: result)
                    }
                } catch let error as ConstantError {
                    if !suppressConstantErrors {
                        throw CompilationMessage(error.message, span)
                    }
                }
            } else if let validate = overload.validationFunction {
                let valArgs = callArguments.map(\.constantValue)
                if let err = validate(valArgs, selected.parametersArray()) {
                    throw CompilationMessage(err, span)
                }
            }

            return selected.result
        }

        var msg = "no matching overload for \(kind) \(target)"
        if !typeArguments.isEmpty {
            msg.append("<")
            for i in 0..<typeArguments.count {
                if i > 0 { msg.append(", ") }
                msg.append(typeArguments[i].description)
            }
            msg.append(">")
        }
        msg.append("(")
        for i in 0..<callArguments.count {
            if i > 0 { msg.append(", ") }
            msg.append(callArguments[i].inferredType?.description ?? "<unknown>")
        }
        msg.append(")")
        throw CompilationMessage(msg, span)
    }

    // MARK: - Behavior Analysis

    private func analyzeStatement(_ statement: ASTStatement) throws -> Behaviors {
        let behaviors: Behaviors
        switch statement.kind {
        case .assignment, .call, .compoundAssignment, .constAssert,
            .decrementIncrement, .discard, .phonyAssignment, .variable:
            behaviors = [.next]

        case .break:
            guard let top = breakTargetStack.last else {
                throw CompilationMessage("break statement must be in a loop or switch case", statement.span)
            }
            if case .continuing = top {
                throw CompilationMessage("`break` must not be used to exit from a continuing block. Use `break-if` instead", statement.span)
            }
            behaviors = [.break]

        case .return:
            for target in breakTargetStack {
                if case .continuing = target {
                    throw CompilationMessage("continuing blocks must not contain a return statement", statement.span)
                }
            }
            behaviors = [.return]

        case .continue:
            var hasLoopTarget = false
            var hasSwitchTarget = false
            for i in stride(from: breakTargetStack.count - 1, through: 0, by: -1) {
                switch breakTargetStack[i] {
                case .switch:
                    hasSwitchTarget = true
                    continue
                case .continuing:
                    throw CompilationMessage("continuing blocks must not contain a continue statement", statement.span)
                case .loop(let loopData):
                    hasLoopTarget = true
                    if hasSwitchTarget && loopData.continuing != nil {
                        loopData.containsSwitch = true
                        statement.kind = .continue(isFromSwitchToContinuing: true)
                        for j in (i + 1)..<breakTargetStack.count {
                            if case .switch(let swData) = breakTargetStack[j] {
                                if j == i + 1 {
                                    swData.isInsideLoop = true
                                } else {
                                    swData.isNestedInsideLoop = true
                                }
                            }
                        }
                    }
                case .for, .while:
                    hasLoopTarget = true
                }
                break
            }
            if !hasLoopTarget {
                throw CompilationMessage("continue statement must be in a loop", statement.span)
            }
            behaviors = [.continue]

        case .compound(let data):
            behaviors = try analyzeCompound(data)

        case .for(let data):
            var b: Behaviors = data.test != nil ? [.next, .break] : []
            breakTargetStack.append(.for(data))
            b.formUnion(try analyzeCompound(data.body))
            breakTargetStack.removeLast()
            if b.contains(.break) {
                b.remove([.break, .continue])
                b.insert(.next)
            } else {
                b.remove([.next, .continue])
            }
            if b.isEmpty {
                throw CompilationMessage("for-loop does not exit", statement.span)
            }
            behaviors = b

        case .if(_, let trueBody, let falseBody, _):
            var b = try analyzeCompound(trueBody)
            if let falseBody {
                b.formUnion(try analyzeStatement(falseBody))
            } else {
                b.insert(.next)
            }
            behaviors = b

        case .loop(let data):
            breakTargetStack.append(.loop(data))
            var b = try analyzeStatements(data.body)
            data.bodyBehaviors = b
            if let cont = data.continuing {
                breakTargetStack.append(.continuing(cont))
                b.formUnion(try analyzeStatements(cont.body))
                breakTargetStack.removeLast()
                if cont.breakIf != nil {
                    b.formUnion([.break, .continue])
                }
            }
            breakTargetStack.removeLast()
            if b.contains(.break) {
                b.remove([.break, .continue])
                b.insert(.next)
            } else {
                b.remove([.next, .continue])
            }
            if b.isEmpty {
                throw CompilationMessage("loop does not exit", statement.span)
            }
            behaviors = b

        case .switch(let data):
            breakTargetStack.append(.switch(data))
            var b = try analyzeCompound(data.defaultClause.body)
            for clause in data.clauses {
                b.formUnion(try analyzeCompound(clause.body))
            }
            breakTargetStack.removeLast()
            if b.contains(.break) {
                b.remove(.break)
                b.insert(.next)
            }
            behaviors = b

        case .while(_, _, let body):
            var b: Behaviors = [.next, .break]
            breakTargetStack.append(.while(statement))
            b.formUnion(try analyzeCompound(body))
            breakTargetStack.removeLast()
            b.remove([.break, .continue])
            behaviors = b
        }

        statement.behaviors = behaviors
        return behaviors
    }

    private func analyzeCompound(_ compound: ASTCompoundStatementData) throws -> Behaviors {
        let b = try analyzeStatements(compound.statements)
        compound.behaviors = b
        return b
    }

    private func analyzeStatements(_ statements: [ASTStatement]) throws -> Behaviors {
        var b: Behaviors = [.next]
        for stmt in statements {
            let stmtBehavior = try analyzeStatement(stmt)
            if b.contains(.next) {
                b.remove(.next)
                b.formUnion(stmtBehavior)
            }
        }
        return b
    }

    // MARK: - Type Inference & Conversion Helpers

    private func check(_ expression: ASTExpression, _ constraint: Constraint, _ evaluation: Evaluation) throws -> WGSLType? {
        let rawType = try infer(expression, evaluation)
        guard let type = satisfyOrPromote(rawType, constraint, types: types) else {
            return nil
        }
        if expression.constantValue != nil {
            try convertExprConstantValue(expression, to: type)
        }
        return type
    }

    fileprivate func infer(_ expression: ASTExpression, _ evaluation: Evaluation, discardResult: DiscardResult = .no) throws -> WGSLType {
        if evaluation > maxEvaluation {
            throw CompilationMessage("cannot use \(evaluation.name) value in \(maxEvaluation.name) expression", expression.span)
        }
        if expression.isLiteral {
            let resultType: WGSLType
            switch expression.kind {
            case .abstractIntegerLiteral(let v):
                resultType = types.abstractIntType
                expression.setConstantValue(.abstractInt(v))
            case .signed32Literal(let v):
                resultType = types.i32Type
                expression.setConstantValue(.i32(v))
            case .unsigned32Literal(let v):
                resultType = types.u32Type
                expression.setConstantValue(.u32(v))
            case .abstractFloatLiteral(let v):
                resultType = types.abstractFloatType
                expression.setConstantValue(.abstractFloat(v))
            case .float32Literal(let v):
                resultType = types.f32Type
                expression.setConstantValue(.f32(v))
            case .float16Literal(let v):
                resultType = types.f16Type
                expression.setConstantValue(.f16(v))
            case .boolLiteral(let v):
                resultType = types.boolType
                expression.setConstantValue(.bool(v))
            default:
                preconditionFailure("Unexpected literal kind")
            }
            expression.inferredType = resultType
            expression.evaluation = .constant
            return resultType
        }

        let needRestore = (discardResult != self.discardResult || evaluation != self.maxEvaluation)
        let savedDiscard = self.discardResult
        let savedMaxEval = self.maxEvaluation
        if needRestore {
            self.discardResult = discardResult
            self.maxEvaluation = evaluation
        }
        defer {
            if needRestore {
                self.discardResult = savedDiscard
                self.maxEvaluation = savedMaxEval
            }
        }

        assert(inferredType == nil && currentEvaluation == nil)
        try visitExpression(expression)
        guard let resultType = inferredType, let resultEval = currentEvaluation else {
            preconditionFailure("visitExpression must set inferredType and currentEvaluation")
        }
        inferredType = nil
        currentEvaluation = nil

        expression.inferredType = resultType
        expression.evaluation = resultEval
        return resultType
    }

    fileprivate func resolve(_ typeExpr: ASTExpression) throws -> WGSLType {
        assert(inferredType == nil && currentEvaluation == nil)
        var resultType: WGSLType
        if case .identifier(let ident) = typeExpr.kind {
            resultType = try lookupType(ident)
        } else {
            try visitExpression(typeExpr)
            guard let visitedType = inferredType else {
                preconditionFailure("visitExpression must set inferredType")
            }
            inferredType = nil
            currentEvaluation = nil
            resultType = visitedType
        }

        if case .typeConstructor(let name, _) = resultType.kind {
            guard case .identifier = typeExpr.kind, name == "buffer" else {
                throw CompilationMessage("type '\(resultType)' requires template arguments", typeExpr.span)
            }
            shaderModule.usesBufferView = true
            resultType = types.bufferType(.unsized)
        }

        typeExpr.evaluation = .constant
        typeExpr.inferredType = resultType
        return resultType
    }

    private func lookupType(_ name: borrowing ASTIdentifier) throws -> WGSLType {
        guard let binding = readVariable(name.exact) else {
            throw CompilationMessage("unresolved type '\(name.id)'", name.span)
        }
        if binding.kind != .type {
            throw CompilationMessage("cannot use \(binding.kind.name) '\(name.id)' as type", name.span)
        }
        try validateF16Usage(name.span, binding.type)
        return binding.type
    }

    private func validateF16Usage(_ span: SourceSpan, _ type: WGSLType) throws {
        if shaderModule.enabledExtensions.contains(.f16) { return }
        var t = type
        if case .matrix(let elem, _, _) = t.kind {
            t = elem
        } else if case .vector(let elem, _) = t.kind {
            t = elem
        }
        if t === types.f16Type {
            throw CompilationMessage("f16 type used without f16 extension enabled", span)
        }
    }

    private func evaluated(_ eval: Evaluation) {
        assert(currentEvaluation == nil)
        currentEvaluation = eval
    }

    private func inferred(_ type: WGSLType) {
        assert(inferredType == nil)
        inferredType = type
    }

    fileprivate func unify(_ lhs: WGSLType, _ rhs: WGSLType) -> Bool {
        if lhs === rhs { return true }
        return conversionRank(from: rhs, to: lhs) != nil
    }

    private func convertValue(span: SourceSpan, type: WGSLType, value: inout ConstantValue) throws {
        let original = value
        if !convertConstantValueImpl(to: type, value: &value) {
            throw CompilationMessage("value \(original.description) cannot be represented as '\(type)'", span)
        }
    }

    fileprivate func convertExprConstantValue(_ expr: ASTExpression, to type: WGSLType, spanOverride: SourceSpan? = nil) throws {
        guard var val = expr.constantValue else { return }
        let targetID = ObjectIdentifier(type)
        if expr.convertedTypeID == targetID { return }
        if !convertConstantValueImpl(to: type, value: &val) {
            if suppressConstantErrors {
                expr.setConstantValue(nil)
                return
            }
            let originalDesc = expr.constantValue?.description ?? val.description
            throw CompilationMessage("value \(originalDesc) cannot be represented as '\(type)'", spanOverride ?? expr.span)
        }
        expr.constantValue = val
        expr.convertedTypeID = targetID
    }

    private func setConstantValue(_ expr: ASTExpression, type: WGSLType, value: ConstantValue) throws {
        expr.setConstantValue(value)
        try convertExprConstantValue(expr, to: type)
        if let cv = expr.constantValue {
            if case .identifier = expr.kind { return }
            switch cv {
            case .array, .matrix, .structure:
                shaderModule.extraConstantMemoryBytes &+= cv.extraMemoryFootprint()
            default:
                break
            }
        }
    }

    fileprivate func parseTexelFormatExpr(_ expr: ASTExpression) throws -> TexelFormat {
        let fmtType = try infer(expr, .runtime)
        if !unify(fmtType, types.texelFormatType) {
            throw CompilationMessage("cannot use '\(fmtType)' as texel format", expr.span)
        }
        guard case .identifier(let ident) = expr.kind, let fmt = TexelFormat.parse(ident.id) else {
            preconditionFailure("Expected texel format identifier")
        }
        return fmt
    }

    fileprivate func parseAccessModeExpr(_ expr: ASTExpression) throws -> AccessMode {
        let accType = try infer(expr, .runtime)
        if !unify(accType, types.accessModeType) {
            throw CompilationMessage("cannot use '\(accType)' as access mode", expr.span)
        }
        guard case .identifier(let ident) = expr.kind, let acc = AccessMode.parse(ident.id) else {
            preconditionFailure("Expected access mode identifier")
        }
        return acc
    }

    fileprivate func parseAddressSpaceExpr(_ expr: ASTExpression) throws -> AddressSpace {
        let spaceType = try infer(expr, .runtime)
        if !unify(spaceType, types.addressSpaceType) {
            throw CompilationMessage("cannot use '\(spaceType)' as address space", expr.span)
        }
        guard case .identifier(let ident) = expr.kind, let space = AddressSpace.parse(ident.id) else {
            preconditionFailure("Expected address space identifier")
        }
        return space
    }
}
