// Copyright (c) 2023-2026 Apple Inc. All rights reserved.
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

extension RewriteGlobalVariables {
    @discardableResult
    mutating func pack(_ expectedPacking: Packing, _ expression: ExpressionID) -> Packing {
        if isTopLevelExpression && (shaderModule.evaluation(of: expression) ?? .runtime) == .override {
            addOverrideValidation(.ensureOverrideValue(expression))
        }

        let topLevelExpression = isTopLevelExpression
        isTopLevelExpression = false
        defer { isTopLevelExpression = topLevelExpression }

        if doNotUnpack.contains(expression) {
            return expectedPacking
        }

        // C++ instantiates this lambda once per expression kind: `getPacking` may have replaced `expression` (in place, with a
        // node of the same kind), and replace(_:with:) picks the C++ replace overload from that kind.
        func visitAndReplace(_ packing: Packing) -> Packing {
            if !expectedPacking.isDisjoint(with: packing) {
                return packing
            }

            var type = shaderModule.inferredType(of: expression)
            if let referenceType = shaderModule.types.getIf(Types.Reference.self, type) {
                type = referenceType.element
            }
            guard let type else {
                wgslFatal("a packed expression without a type", cppSite: "GlobalVariableRewriter.cpp:493")
            }
            let operation: ReservedName.Fixed
            if shaderModule.types.getIf(Types.Struct.self, type) != nil {
                if !shaderModule.isConstructible(type) {
                    return packing
                }
                operation = packing.contains(.packed) ? .unpack : .pack
            } else if shaderModule.types.getIf(Types.Array.self, type) != nil {
                if packing.contains(.packed) {
                    operation = .unpack
                    shaderModule.uses.insert(.unpackArray)
                } else {
                    operation = .pack
                    shaderModule.uses.insert(.packArray)
                }
            } else {
                if packing.contains(.packed) {
                    operation = .unpack
                    shaderModule.uses.insert(.unpackVector)
                } else {
                    operation = .pack
                    shaderModule.uses.insert(.packVector)
                }
            }
            let operationName = shaderModule.symbols.intern(.fixed(operation))
            let callee = shaderModule.constructIdentifierExpression(span: .empty, identifier: shaderModule.makeIdentifier(operationName))
            shaderModule.setInferredType(shaderModule.types.u32Type, for: callee)
            let argument = shaderModule.construct(copyOf: expression)
            switch shaderModule.tag(of: expression) {
            case .indexAccessExpression, .checkedIndexAccessExpression:
                shaderModule.bufferViewBindings.moveBoundBufferViewForIndexAccess(expression, argument)
            case .callExpression:
                shaderModule.bufferViewBindings.moveBoundBufferViewsForCall(expression, argument)
            default:
                break
            }
            shaderModule.bufferViewBindings.moveBufferViewBoundsSizeExpr(expression, argument)
            var callExpression = CallExpression(target: callee, arguments: shaderModule.makeList([argument]))
            callExpression.resolvedTarget = operationName
            let call = shaderModule.construct(span: .empty, callExpression)
            shaderModule.setInferredType(shaderModule.inferredType(of: argument), for: call)
            shaderModule.replace(expression, with: call)
            return Packing.either.symmetricDifference(packing)
        }

        switch shaderModule.tag(of: expression) {
        case .identifierExpression:
            return visitAndReplace(getPacking(shaderModule.downcast(IdentifierExpression.self, expression), expression))
        case .fieldAccessExpression:
            return visitAndReplace(getPacking(shaderModule.downcast(FieldAccessExpression.self, expression), expression))
        case .indexAccessExpression:
            return visitAndReplace(getPacking(shaderModule.downcast(IndexAccessExpression.self, expression), expression))
        case .checkedIndexAccessExpression:
            return visitAndReplace(getPacking(shaderModule.downcast(CheckedIndexAccessExpression.self, expression), expression))
        case .binaryExpression:
            return visitAndReplace(getPacking(shaderModule.downcast(BinaryExpression.self, expression), expression))
        case .unaryExpression:
            return visitAndReplace(getPacking(shaderModule.downcast(UnaryExpression.self, expression), expression))
        case .callExpression:
            return visitAndReplace(getPacking(shaderModule.downcast(CallExpression.self, expression), expression))
        case .identityExpression:
            return visitAndReplace(getPacking(shaderModule.downcast(IdentityExpression.self, expression), expression))
        case .abstractFloatLiteral, .abstractIntegerLiteral, .boolLiteral, .float32Literal, .float16Literal, .signed32Literal,
            .unsigned32Literal, .pointerDereferenceExpression, .arrayTypeExpression, .elaboratedTypeExpression, .referenceTypeExpression:
            dispatch(expression)
            return .unpacked
        }
    }

    mutating func getPacking(_ identifier: IdentifierExpression, _ id: ExpressionID) -> Packing {
        let global = readVariable(identifier)
        if let global, global.resource != nil || shaderModule[global.declaration].role == .packedResource {
            guard let type = shaderModule.inferredType(of: id) else {
                wgslFatal("a resource read without a type", cppSite: "GlobalVariableRewriter.cpp:557")
            }
            return packingForType(type)
        }

        return .unpacked
    }

    mutating func getPacking(_ expression: FieldAccessExpression, _ id: ExpressionID) -> Packing {
        guard var baseType = shaderModule.inferredType(of: expression.base) else {
            // All AST nodes should have an inferred type, but we create field
            // access nodes from the EntryPointRewriter which don't have a trivial
            // type, so we work around it by returning unpacked since those are only
            // used for marshalling inputs/outputs and don't need to packed/unpacked.
            return .unpacked
        }

        if let referenceType = shaderModule.types.getIf(Types.Reference.self, baseType) {
            baseType = referenceType.element
        }

        var isPointer = false
        if let pointerType = shaderModule.types.getIf(Types.Pointer.self, baseType) {
            isPointer = true
            baseType = pointerType.element
        }

        if shaderModule.types.getIf(Types.Vector.self, baseType) != nil {
            guard let type = shaderModule.inferredType(of: id) else {
                wgslFatal("a vector field access without a type", cppSite: "GlobalVariableRewriter.cpp:583")
            }
            var expressionType = type
            if let referenceType = shaderModule.types.getIf(Types.Reference.self, expressionType) {
                expressionType = referenceType.element
            }
            if shaderModule.types.getIf(Types.Vector.self, expressionType) != nil {
                var base = expression.base
                if isPointer {
                    let dereference = shaderModule.construct(
                        span: shaderModule.span(of: expression.base),
                        UnaryExpression(expression: expression.base, operation: .dereference)
                    )
                    shaderModule.setInferredType(baseType, for: dereference)

                    let fieldAccessExpression = shaderModule.constructFieldAccessExpression(
                        span: shaderModule.span(of: id),
                        base: dereference,
                        fieldName: shaderModule.makeIdentifier(shaderModule[expression.fieldName].symbol)
                    )
                    shaderModule.setInferredType(type, for: fieldAccessExpression)

                    shaderModule.replace(id, with: fieldAccessExpression)
                    // C++ reads the base of the replaced node.
                    base = dereference
                }
                pack(.unpacked, base)
            } else {
                pack(.either, expression.base)
            }
            return .unpacked
        }

        let basePacking = pack(.either, expression.base)
        if !isPackedPointerExpression(expression.base) && basePacking.contains(.unpacked) {
            return .unpacked
        }

        assert(shaderModule.types.getIf(Types.Struct.self, baseType) != nil)
        guard let structType = shaderModule.types.getIf(Types.Struct.self, baseType) else {
            wgslFatal("std::get<Types::Struct> on another type", cppSite: "GlobalVariableRewriter.cpp:612")
        }
        guard let fieldType = shaderModule.types.fields(of: structType.fields).get(shaderModule[expression.originalFieldName].symbol) else {
            wgslFatal("a packed field access to a missing member", cppSite: "GlobalVariableRewriter.cpp:614")
        }
        return packingForType(fieldType)
    }

    mutating func getPacking(_ expression: IndexAccessExpression, _ id: ExpressionID) -> Packing {
        let basePacking = pack(.either, expression.base)
        do {
            let savedIndexAccess = currentIndexAccess
            let savedIndexAccessBufferView = currentIndexAccessBufferView
            currentIndexAccess = id
            currentIndexAccessBufferView = findRootBufferViewCall(expression.base)
            pack(.unpacked, expression.index)
            currentIndexAccess = savedIndexAccess
            currentIndexAccessBufferView = savedIndexAccessBufferView
        }
        if !isPackedPointerExpression(expression.base) && basePacking.contains(.unpacked) {
            return .unpacked
        }
        var baseType = shaderModule.inferredType(of: expression.base)
        if let referenceType = shaderModule.types.getIf(Types.Reference.self, baseType) {
            baseType = referenceType.element
        }
        if let pointerType = shaderModule.types.getIf(Types.Pointer.self, baseType) {
            baseType = pointerType.element
        }
        guard let baseType else {
            wgslFatal("a packed index access without a type", cppSite: "GlobalVariableRewriter.cpp:628")
        }
        if shaderModule.types.getIf(Types.Vector.self, baseType) != nil {
            return .unpacked
        }
        if let matrixType = shaderModule.types.getIf(Types.Matrix.self, baseType) {
            // Indexing a packed matrix (rows == 3) yields a PackedVec3 column,
            // which still needs to be unpacked before it can be swizzled or used
            // as a vec3. See Type::packing().
            if matrixType.rows == 3 {
                return .packedVec3
            }
            return .unpacked
        }
        assert(shaderModule.types.getIf(Types.Array.self, baseType) != nil)
        guard let arrayType = shaderModule.types.getIf(Types.Array.self, baseType) else {
            wgslFatal("std::get<Types::Array> on another type", cppSite: "GlobalVariableRewriter.cpp:639")
        }
        return packingForType(arrayType.element)
    }

    /// C++ has one IndexAccessExpression kind for both: a checked access packs as an unchecked one.
    mutating func getPacking(_ expression: CheckedIndexAccessExpression, _ id: ExpressionID) -> Packing {
        getPacking(IndexAccessExpression(base: expression.base, index: expression.index), id)
    }

    mutating func getPacking(_ expression: BinaryExpression, _ id: ExpressionID) -> Packing {
        pack(.unpacked, expression.leftExpression)

        if expression.operation == .shortCircuitAnd || expression.operation == .shortCircuitOr {
            let leftEval = shaderModule.evaluation(of: expression.leftExpression) ?? .runtime
            if leftEval < .runtime {
                shortCircuitedOperators.append(id)
                pack(.unpacked, expression.rightExpression)
                shortCircuitedOperators.removeLast()
                return .unpacked
            }
        }

        pack(.unpacked, expression.rightExpression)

        let operation = operatorSymbol(expression.operation)
        if let overload = shaderModule.lookupOverload(operation) {
            if let validate = overload.validationFunction {
                let leftEval = shaderModule.evaluation(of: expression.leftExpression) ?? .runtime
                let rightEval = shaderModule.evaluation(of: expression.rightExpression) ?? .runtime
                if leftEval == .override || rightEval == .override {
                    addOverrideValidation(.binaryValidation(id, rightExpression: expression.rightExpression, validate))
                }
            }
        }

        return .unpacked
    }

    mutating func getPacking(_ expression: UnaryExpression, _ id: ExpressionID) -> Packing {
        if expression.operation == .addressOf {
            pack(.either, expression.expression)
            // we can't pack/unpack pointers, so we return Either to avoid that
            return .either
        }
        if expression.operation == .dereference {
            // similarly to above, pointers are handled differently, so we can't trust
            // the packing of the underlying element and instead we skip any packing
            // of the operand (since we can't pack/unpack pointers) and return the
            // packing of the resulting type from dereferencing
            pack(.either, expression.expression)
            var isPacked = false
            if let pointer = shaderModule.types.getIf(Types.Pointer.self, shaderModule.inferredType(of: expression.expression)) {
                isPacked = isPackedPointerType(pointer)
            }
            if isPacked || findRootBufferViewCall(expression.expression) != nil {
                guard let type = shaderModule.inferredType(of: id) else {
                    wgslFatal("a dereference without a type", cppSite: "GlobalVariableRewriter.cpp:703")
                }
                return shaderModule.packing(of: type)
            }
            return .unpacked
        }
        return pack(.unpacked, expression.expression)
    }

    mutating func getPacking(_ expression: IdentityExpression, _ id: ExpressionID) -> Packing {
        pack(.either, expression.expression)
    }

    mutating func getPacking(_ call: CallExpression, _ id: ExpressionID) -> Packing {
        if shaderModule.isBufferViewCall(call) {
            _ = rewriteBufferViewCall(id, currentFunction)
            return .either
        }

        if let bufferViewCall = shaderModule.bufferViewBindings.bufferViewForBoundsSizeExpr(id) {
            assert(packedBufferViewCalls.contains(bufferViewCall))
            return .unpacked
        }

        if let target = shaderModule.dynamicDowncast(IdentifierExpression.self, call.target) {
            let targetName = shaderModule[target.identifier].symbol
            if targetName == shaderModule.symbols.intern(.fixed(.unpack)) {
                return .unpacked
            }
            if targetName == shaderModule.symbols.intern(.fixed(.pack)) {
                guard let type = shaderModule.inferredType(of: id) else {
                    wgslFatal("a pack call without a type", cppSite: "GlobalVariableRewriter.cpp:809")
                }
                return packingForType(type)
            }
            if shaderModule.symbols.spells(targetName, bufferLengthName) {
                assert(shaderModule.count(call.arguments) == 1)
                let lengthExpression = computeBufferByteLength(shaderModule[call.arguments, 0], currentFunction)
                shaderModule.replace(id, with: lengthExpression, replacementIsTypedAsExpressionBase: true)
                return .unpacked
            }
            if targetName == BuiltinSymbols.arrayLength {
                assert(shaderModule.count(call.arguments) == 1)
                let arrayPointer = shaderModule[call.arguments, 0]
                let lhs = computePointerRemainingByteLength(arrayPointer, currentFunction)

                let arrayPointerType = shaderModule.inferredType(of: arrayPointer)
                assert(shaderModule.types.getIf(Types.Pointer.self, arrayPointerType) != nil)
                guard let pointerType = shaderModule.types.getIf(Types.Pointer.self, arrayPointerType) else {
                    wgslFatal("std::get<Types::Pointer> on another type", cppSite: "GlobalVariableRewriter.cpp:801")
                }
                let arrayType = pointerType.element
                assert(shaderModule.types.getIf(Types.Array.self, arrayType) != nil)
                guard let array = shaderModule.types.getIf(Types.Array.self, arrayType) else {
                    wgslFatal("std::get<Types::Array> on another type", cppSite: "GlobalVariableRewriter.cpp:803")
                }
                let elementType = array.element
                let elementSize = ShaderModule.size(of: elementType, in: &shaderModule)
                let elementAlignment = ShaderModule.alignment(of: elementType, in: &shaderModule)
                let runtimeArrayLayout = RuntimeArrayLayout(
                    offsetInBinding: 0,
                    elementSize: elementSize,
                    elementAlignment: ByteAlignment(elementAlignment)
                )

                let strideExpression = shaderModule.construct(span: .empty, Unsigned32Literal(value: runtimeArrayLayout.stride))
                shaderModule.setInferredType(shaderModule.types.u32Type, for: strideExpression)

                shaderModule.uses.insert(.division)
                let elementCount = shaderModule.construct(
                    span: .empty,
                    BinaryExpression(leftExpression: lhs, rightExpression: strideExpression, operation: .divide)
                )
                shaderModule.setInferredType(shaderModule.types.u32Type, for: elementCount)

                shaderModule.replace(id, with: elementCount)
                return .unpacked
            }
            if targetName == BuiltinSymbols.workgroupUniformLoad {
                assert(shaderModule.count(call.arguments) == 1)
                let argument = shaderModule[call.arguments, 0]
                pack(.either, argument)
                if let pointer = shaderModule.types.getIf(Types.Pointer.self, shaderModule.inferredType(of: argument)),
                    isPackedPointerType(pointer)
                {
                    guard let type = shaderModule.inferredType(of: id) else {
                        wgslFatal("a workgroupUniformLoad without a type", cppSite: "GlobalVariableRewriter.cpp:829")
                    }
                    return shaderModule.packing(of: type)
                }
                return .unpacked
            }
        }

        var arguments = shaderModule.cursor(call.arguments)
        while let argument = shaderModule.next(&arguments) {
            pack(.unpacked, argument)
        }

        if let validate = call.validationFunction {
            addOverrideValidation(.callValidation(id, validate))
        }

        return .unpacked
    }

    mutating func packingForType(_ type: TypeID) -> Packing {
        shaderModule.packing(of: type)
    }

    /// C++ recurses through the identity, unary and field access expressions down to the identifier; a loop here.
    mutating func getBase(_ expression: ExpressionID, _ arrayOffset: inout UInt32) -> IdentifierExpression {
        var expression = expression
        while true {
            if let identityExpression = shaderModule.dynamicDowncast(IdentityExpression.self, expression) {
                expression = identityExpression.expression
                continue
            }
            if let dereferenceExpression = shaderModule.dynamicDowncast(PointerDereferenceExpression.self, expression) {
                expression = dereferenceExpression.target
                continue
            }
            if let unaryExpression = shaderModule.dynamicDowncast(UnaryExpression.self, expression) {
                expression = unaryExpression.expression
                continue
            }
            if let fieldAccess = shaderModule.dynamicDowncast(FieldAccessExpression.self, expression) {
                let base = fieldAccess.base
                var type = shaderModule.inferredType(of: base)
                if let reference = shaderModule.types.getIf(Types.Reference.self, type) {
                    type = reference.element
                }
                if let pointer = shaderModule.types.getIf(Types.Pointer.self, type) {
                    type = pointer.element
                }
                guard let structType = shaderModule.types.getIf(Types.Struct.self, type) else {
                    wgslFatal("std::get<Types::Struct> on another type", cppSite: "GlobalVariableRewriter.cpp:825")
                }
                let members = shaderModule[structType.structure].members
                let memberCount = shaderModule.count(members)
                guard memberCount > 0 else {
                    wgslFatal("Vector::last() of an empty member list", cppSite: "GlobalVariableRewriter.cpp:826")
                }
                let lastMember = shaderModule[shaderModule[members, memberCount &- 1]]
                guard shaderModule[lastMember.name].symbol == shaderModule[fieldAccess.fieldName].symbol else {
                    wgslFatal("arrayLength of a field that is not the last member", cppSite: "GlobalVariableRewriter.cpp:827")
                }
                arrayOffset &+= lastMember.offset
                expression = base
                continue
            }
            if let identifierExpression = shaderModule.dynamicDowncast(IdentifierExpression.self, expression) {
                return identifierExpression
            }
            wgslFatal("arrayLength of an expression without a base identifier", cppSite: "GlobalVariableRewriter.cpp:833")
        }
    }
}

extension RewriteGlobalVariables {
    /// C++ `isPackedPointerType(ptr, m_shaderModule.usesBufferView())`.
    mutating func isPackedPointerType(_ pointer: Types.Pointer) -> Bool {
        switch pointer.addressSpace {
        case .storage, .uniform, .immediate:
            return true
        case .workgroup:
            return shaderModule.containsRuntimeArray(pointer.element)
                || (shaderModule.uses.contains(.bufferView) && shaderModule.isHostShareable(pointer.element))
        case .function, .handle, .private:
            return false
        }
    }

    /// The `bufferView` or `bufferArrayView` call `expression` is a chain of identity, unary, dereference, field and index
    /// accesses on, if any.
    mutating func findRootBufferViewCall(_ expression: ExpressionID) -> ExpressionID? {
        var current = expression
        while true {
            switch shaderModule[current].kind {
            case .identityExpression(let identity):
                current = identity.expression
            case .unaryExpression(let unary):
                current = unary.expression
            case .pointerDereferenceExpression(let dereference):
                current = dereference.target
            case .fieldAccessExpression(let field):
                current = field.base
            case .indexAccessExpression(let index):
                current = index.base
            case .checkedIndexAccessExpression(let index):
                current = index.base
            case .callExpression(let call):
                return shaderModule.isBufferViewCall(call) ? current : nil
            case .abstractFloatLiteral, .abstractIntegerLiteral, .boolLiteral, .float32Literal, .float16Literal,
                .signed32Literal, .unsigned32Literal, .identifierExpression, .binaryExpression, .arrayTypeExpression,
                .elaboratedTypeExpression, .referenceTypeExpression:
                return nil
            }
        }
    }

    mutating func isPackedPointerExpression(_ expression: ExpressionID) -> Bool {
        if findRootBufferViewCall(expression) != nil {
            return true
        }
        if let pointer = shaderModule.types.getIf(Types.Pointer.self, shaderModule.inferredType(of: expression)) {
            return isPackedPointerType(pointer)
        }
        return false
    }

    mutating func makeU32Literal(_ value: UInt32) -> ExpressionID {
        let literal = shaderModule.construct(span: .empty, Unsigned32Literal(value: value))
        shaderModule.setInferredType(shaderModule.types.u32Type, for: literal)
        shaderModule.setConstantValue(.uint32(value), for: literal)
        return literal
    }

    mutating func makeU32HelperCall(_ helper: ReservedName.Fixed, _ arguments: [ExpressionID]) -> ExpressionID {
        let target = shaderModule.constructIdentifierExpression(
            span: .empty,
            identifier: shaderModule.makeIdentifier(shaderModule.symbols.intern(.fixed(helper)))
        )
        shaderModule.setInferredType(shaderModule.types.u32Type, for: target)
        let call = shaderModule.construct(span: .empty, CallExpression(target: target, arguments: shaderModule.makeList(arguments)))
        shaderModule.setInferredType(shaderModule.types.u32Type, for: call)
        return call
    }

    /// `helper(leadingArguments..., alignMask, bufferLength, minBytes)`, each literal a new node as in C++.
    mutating func makeBufferViewHelperCall(
        _ helper: ReservedName.Fixed,
        _ leadingArguments: [ExpressionID],
        _ alignMask: UInt32,
        _ bufferLength: ExpressionID,
        _ minBytes: UInt32
    ) -> ExpressionID {
        var arguments = leadingArguments
        arguments.append(makeU32Literal(alignMask))
        arguments.append(bufferLength)
        arguments.append(makeU32Literal(minBytes))
        return makeU32HelperCall(helper, arguments)
    }

    /// The `__<name>_ArrayLength` of `identifier`, a length parameter of `callerFunction` unless it names a global.
    mutating func arrayLengthExpression(_ identifier: IdentifierExpression, _ callerFunction: FunctionID?) -> ExpressionID {
        let name = shaderModule[identifier.identifier].symbol
        if !globals.contains(name), let callerFunction {
            lengthParameters.modify(callerFunction, default: OrderedSet()) { _ = $0.add(name) }
        }
        let lengthName = shaderModule.symbols.intern(.arrayLength(of: name))
        let length = shaderModule.constructIdentifierExpression(span: .empty, identifier: shaderModule.makeIdentifier(lengthName))
        shaderModule.setInferredType(shaderModule.types.u32Type, for: length)
        return length
    }

    /// C++ `computeBufferByteLength`: the byte length of the `buffer` `pointerExpression` points to.
    mutating func computeBufferByteLength(_ pointerExpression: ExpressionID, _ callerFunction: FunctionID?) -> ExpressionID {
        shaderModule.uses.insert(.bufferView)
        var current = pointerExpression
        while let identity = shaderModule.dynamicDowncast(IdentityExpression.self, current) {
            current = identity.expression
        }

        var resolvedBufferType: Types.Buffer?
        var baseIdentifier: IdentifierExpression?
        if let identifier = shaderModule.dynamicDowncast(IdentifierExpression.self, current) {
            baseIdentifier = identifier
        } else if let unary = shaderModule.dynamicDowncast(UnaryExpression.self, current), unary.operation == .addressOf {
            baseIdentifier = shaderModule.dynamicDowncast(IdentifierExpression.self, unary.expression)
            if let reference = shaderModule.types.getIf(Types.Reference.self, shaderModule.inferredType(of: unary.expression)) {
                resolvedBufferType = shaderModule.types.getIf(Types.Buffer.self, reference.element)
            }
        }
        let bufferType: Types.Buffer
        if let resolvedBufferType {
            bufferType = resolvedBufferType
        } else {
            guard let pointerType = shaderModule.types.getIf(Types.Pointer.self, shaderModule.inferredType(of: current)) else {
                wgslFatal("std::get<Types::Pointer> on another type", cppSite: "GlobalVariableRewriter.cpp:908")
            }
            guard let pointeeBufferType = shaderModule.types.getIf(Types.Buffer.self, pointerType.element) else {
                wgslFatal("std::get<Types::Buffer> on another type", cppSite: "GlobalVariableRewriter.cpp:909")
            }
            bufferType = pointeeBufferType
        }

        if let baseIdentifier, callerFunction == currentFunction {
            readVariable(baseIdentifier)
        }

        switch bufferType.size {
        case .creationFixed(let fixedSize):
            return makeU32Literal(fixedSize)
        case .overrideSized(let sizeExpression):
            if callerFunction == currentFunction {
                dispatch(sizeExpression)
            }
            if shaderModule.inferredType(of: sizeExpression) == shaderModule.types.u32Type {
                return sizeExpression
            }
            let u32Target = shaderModule.constructIdentifierExpression(span: .empty, identifier: shaderModule.makeIdentifier(Symbol(.u32)))
            shaderModule.setInferredType(shaderModule.types.u32Type, for: u32Target)
            var u32CallExpression = CallExpression(target: u32Target, arguments: shaderModule.makeList([sizeExpression]))
            u32CallExpression.isConstructor = true
            let u32Call = shaderModule.construct(span: .empty, u32CallExpression)
            shaderModule.setInferredType(shaderModule.types.u32Type, for: u32Call)
            return u32Call
        case .unsized:
            guard let baseIdentifier else {
                wgslFatal("the byte length of an unsized buffer without a base identifier", cppSite: "GlobalVariableRewriter.cpp:938")
            }
            let length = arrayLengthExpression(baseIdentifier, callerFunction)
            if callerFunction == currentFunction {
                readVariable(shaderModule.downcast(IdentifierExpression.self, length))
            }
            return length
        }
    }

    /// C++ `rewriteBufferViewCall`: appends the clamped offset to the `bufferView` or `bufferArrayView` call `id`, and
    /// returns the expression of the view's byte length.
    mutating func rewriteBufferViewCall(_ id: ExpressionID, _ callerFunction: FunctionID?) -> ExpressionID {
        let call = shaderModule.downcast(CallExpression.self, id)
        guard let elaborated = shaderModule.dynamicDowncast(ElaboratedTypeExpression.self, call.target) else {
            wgslFatal("downcast<AST::ElaboratedTypeExpression> of another expression", cppSite: "GlobalVariableRewriter.cpp:954")
        }
        let isArrayView = shaderModule.isBufferArrayViewCall(call)
        guard let viewType = shaderModule.inferredType(of: shaderModule[elaborated.arguments, 0]) else {
            wgslFatal("a buffer view without a view type", cppSite: "GlobalVariableRewriter.cpp:956")
        }

        if callerFunction == currentFunction && packedBufferViewCalls.add(id) {
            pack(.either, shaderModule[call.arguments, 0])
            pack(.unpacked, shaderModule[call.arguments, 1])
            if isArrayView {
                pack(.unpacked, shaderModule[call.arguments, 2])
            }
        }

        if let byteLength = viewByteLengths.find(id) {
            if callerFunction == currentFunction {
                _ = computeBufferByteLength(shaderModule[call.arguments, 0], currentFunction)
            }
            return byteLength
        }

        shaderModule.uses.insert(.bufferView)
        packedType(of: viewType)
        if let vectorType = shaderModule.types.getIf(Types.Vector.self, viewType), vectorType.size == 3 {
            shaderModule.uses.insert(.packedVec3)
            shaderModule.uses.insert(.packVector)
            shaderModule.uses.insert(.unpackVector)
        }

        let bufferLength = computeBufferByteLength(shaderModule[call.arguments, 0], callerFunction)
        let minBytes = UInt32(cxxMin(shaderModule.minBufferViewSize(viewType), UInt64(UInt32.max)))
        let alignMask = ~(ShaderModule.alignment(of: viewType, in: &shaderModule) &- 1)

        let offset = shaderModule[call.arguments, 1]
        let offsetHelper: ReservedName.Fixed
        let sizeHelper: ReservedName.Fixed
        let boundsHelper: ReservedName.Fixed
        var leadingArguments = [offset]
        if isArrayView {
            offsetHelper = .wgslBufferArrayViewOffset
            sizeHelper = .wgslBufferArrayViewSize
            boundsHelper = .wgslBufferArrayViewBounds
            leadingArguments.append(shaderModule[call.arguments, 2])
        } else {
            offsetHelper = .wgslBufferViewOffset
            sizeHelper = .wgslBufferViewSize
            boundsHelper = .wgslBufferViewBounds
        }

        let safeOffsetCall = makeBufferViewHelperCall(offsetHelper, leadingArguments, alignMask, bufferLength, minBytes)
        shaderModule.append(call.arguments, safeOffsetCall)
        let safeSizeCall = makeBufferViewHelperCall(sizeHelper, leadingArguments, alignMask, bufferLength, minBytes)
        let boundsCall = makeBufferViewHelperCall(boundsHelper, leadingArguments, alignMask, bufferLength, minBytes)

        _ = viewByteLengths.add(id, safeSizeCall)
        _ = viewBoundsExprs.add(id, boundsCall)
        shaderModule.bufferViewBindings.setBufferViewBoundsSizeExpr(safeSizeCall, id)
        return safeSizeCall
    }

    /// C++ `computePointerRemainingByteLength`: the bytes from where `pointerExpression` points to the end of its buffer.
    ///
    /// `enclosingCall` is the call `pointerExpression` is argument `enclosingCallArgumentIndex` of, when it is passed on to a
    /// length parameter.
    mutating func computePointerRemainingByteLength(
        _ pointerExpression: ExpressionID,
        _ callerFunction: FunctionID?,
        _ enclosingCall: ExpressionID? = nil,
        _ enclosingCallArgumentIndex: Int = 0
    ) -> ExpressionID {
        var fieldByteOffset: UInt32 = 0
        var current = pointerExpression
        walk: while true {
            switch shaderModule[current].kind {
            case .identityExpression(let identity):
                current = identity.expression
            case .pointerDereferenceExpression(let dereference):
                current = dereference.target
            case .unaryExpression(let unary):
                current = unary.expression
            case .fieldAccessExpression(let fieldAccess):
                let base = fieldAccess.base
                var type = shaderModule.inferredType(of: base)
                if let reference = shaderModule.types.getIf(Types.Reference.self, type) {
                    type = reference.element
                }
                if let pointer = shaderModule.types.getIf(Types.Pointer.self, type) {
                    type = pointer.element
                }
                guard let structType = shaderModule.types.getIf(Types.Struct.self, type) else {
                    wgslFatal("std::get<Types::Struct> on another type", cppSite: "GlobalVariableRewriter.cpp:1083")
                }
                let members = shaderModule[structType.structure].members
                let memberCount = shaderModule.count(members)
                guard memberCount > 0 else {
                    wgslFatal("Vector::last() of an empty member list", cppSite: "GlobalVariableRewriter.cpp:1084")
                }
                let lastMember = shaderModule[shaderModule[members, memberCount &- 1]]
                guard shaderModule[lastMember.name].symbol == shaderModule[fieldAccess.fieldName].symbol else {
                    wgslFatal("the remaining length of a field that is not the last member", cppSite: "GlobalVariableRewriter.cpp:1085")
                }
                fieldByteOffset &+= lastMember.offset
                current = base
            case .abstractFloatLiteral, .abstractIntegerLiteral, .boolLiteral, .float32Literal, .float16Literal,
                .signed32Literal, .unsigned32Literal, .identifierExpression, .binaryExpression, .callExpression,
                .indexAccessExpression, .checkedIndexAccessExpression, .arrayTypeExpression, .elaboratedTypeExpression,
                .referenceTypeExpression:
                break walk
            }
        }

        let baseByteLength: ExpressionID
        if let call = shaderModule.dynamicDowncast(CallExpression.self, current), shaderModule.isBufferViewCall(call) {
            baseByteLength = rewriteBufferViewCall(current, callerFunction)
            if let boundsExpr = viewBoundsExprs.find(current) {
                if let enclosingCall {
                    shaderModule.bufferViewBindings.addBoundBufferViewForCall(
                        enclosingCall,
                        BufferViewBoundsBinding(bufferViewCall: current, boundsExpr: boundsExpr, argumentIndex: enclosingCallArgumentIndex)
                    )
                } else if let currentIndexAccess, currentIndexAccessBufferView == current {
                    shaderModule.bufferViewBindings.setBoundBufferViewForIndexAccess(
                        currentIndexAccess,
                        BufferViewBoundsBinding(bufferViewCall: current, boundsExpr: boundsExpr, argumentIndex: 0)
                    )
                }
            }
        } else {
            let currentType = shaderModule.inferredType(of: current)
            if let pointerType = shaderModule.types.getIf(Types.Pointer.self, currentType),
                shaderModule.types.getIf(Types.Buffer.self, pointerType.element) != nil
            {
                baseByteLength = computeBufferByteLength(current, callerFunction)
            } else if let referenceType = shaderModule.types.getIf(Types.Reference.self, currentType),
                shaderModule.types.getIf(Types.Buffer.self, referenceType.element) != nil
            {
                let addressOf = shaderModule.construct(span: .empty, UnaryExpression(expression: current, operation: .addressOf))
                let pointerType = shaderModule.types.pointerType(
                    referenceType.addressSpace,
                    referenceType.element,
                    referenceType.accessMode
                )
                shaderModule.setInferredType(pointerType, for: addressOf)
                baseByteLength = computeBufferByteLength(addressOf, callerFunction)
            } else {
                guard let identifierExpression = shaderModule.dynamicDowncast(IdentifierExpression.self, current) else {
                    wgslFatal("downcast<AST::IdentifierExpression> of another expression", cppSite: "GlobalVariableRewriter.cpp:1114")
                }
                let length = arrayLengthExpression(identifierExpression, callerFunction)
                if callerFunction == currentFunction {
                    readVariable(identifierExpression)
                    readVariable(shaderModule.downcast(IdentifierExpression.self, length))
                }
                baseByteLength = length
            }
        }

        if fieldByteOffset == 0 {
            return baseByteLength
        }

        shaderModule.uses.insert(.subSatU32)
        return makeU32HelperCall(.wgslSubSatU32, [baseByteLength, makeU32Literal(fieldByteOffset)])
    }
}

/// The predeclared symbol spelling `toASCIILiteral(operation)`.
private func operatorSymbol(_ operation: BinaryOperation) -> Symbol {
    switch operation {
    case .add: Symbol(.add)
    case .subtract: Symbol(.minus)
    case .multiply: Symbol(.multiply)
    case .divide: Symbol(.divide)
    case .modulo: Symbol(.modulo)
    case .and: Symbol(.bitwiseAnd)
    case .or: Symbol(.bitwiseOr)
    case .xor: Symbol(.bitwiseXor)
    case .leftShift: Symbol(.bitwiseShiftLeft)
    case .rightShift: Symbol(.bitwiseShiftRight)
    case .equal: Symbol(.equal)
    case .notEqual: Symbol(.notEqual)
    case .greaterThan: Symbol(.gt)
    case .greaterEqual: Symbol(.gtEq)
    case .lessThan: Symbol(.lt)
    case .lessEqual: Symbol(.ltEq)
    case .shortCircuitAnd: Symbol(.and)
    case .shortCircuitOr: Symbol(.or)
    }
}
