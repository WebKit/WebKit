// Copyright (C) 2023-2026 Apple Inc. All rights reserved.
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
// THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
// THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
// PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
// BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
// THE POSSIBILITY OF SUCH DAMAGE.

extension FunctionDefinitionWriter {
    mutating func visit(_ statement: StatementID) {
        dispatch(statement)
    }

    mutating func visit(_ assignment: AssignmentStatement, _ id: StatementID) {
        let unpack = shaderModule.symbols.intern(.fixed(.unpack))
        if let (swizzleRoot, swizzleComponents) = shaderModule.resolveVectorSwizzle(assignment.lhs, unpack: unpack),
            swizzleComponents.count > 1
        {
            var lhsElementType = shaderModule.inferredType(of: assignment.lhs)
            if let reference = shaderModule.types.getIf(Types.Reference.self, lhsElementType) {
                lhsElementType = reference.element
            }
            let lhsType = nonNull(lhsElementType, cppSite: "MetalFunctionWriter.cpp:4016")
            openSwizzleTarget(swizzleRoot)
            printValueType(lhsType)
            body.append(" __wgslSwizzleRhs = ")
            visitExpression(lhsType, assignment.rhs)
            for index in 0..<swizzleComponents.count {
                body.append("; (*__wgslSwizzleTarget).")
                body.append(swizzleComponentName(swizzleComponents[index]))
                body.append(" = __wgslSwizzleRhs[")
                body.appendDecimal(index)
                body.append("]")
            }
            body.append("; }")
            return
        }

        if let assignmentType = shaderModule.inferredType(of: assignment.lhs) {
            guard let reference = shaderModule.types.getIf(Types.Reference.self, assignmentType) else {
                wgslFatal("the left-hand side of an assignment is not a reference", cppSite: "MetalFunctionWriter.cpp:4027")
            }
            let packedVec3Target = isPackedVec3ElementTarget(assignment.lhs, reference.element)
            if shaderModule.uses.contains(.bufferView), reference.addressSpace == .storage || reference.addressSpace == .workgroup,
                typeHasPadding(reference.element) || packedVec3Target
            {
                body.append("{ auto __wgslAssignDst = &(")
                visit(assignment.lhs)
                body.append("); auto __wgslAssignSrc = (")
                visitExpression(reference.element, assignment.rhs)
                body.append("); ")
                emitPaddingSafeAssign(reference.element, packedVec3Target)
                body.append("}")
                return
            }
        }

        visit(assignment.lhs)
        body.append(" = ")
        guard let assignmentType = shaderModule.inferredType(of: assignment.lhs) else {
            visit(assignment.rhs)
            return
        }

        guard case .reference(let reference) = shaderModule.types[assignmentType] else {
            wgslFatal("the left-hand side of an assignment is not a reference", cppSite: "MetalFunctionWriter.cpp:3222")
        }
        visitExpression(reference.element, assignment.rhs)
    }

    /// C++ `typeHasPadding`: whether a copy of the whole value would write bytes that are not part of any member or element.
    private func typeHasPadding(_ type: TypeID) -> Bool {
        // DEV-03: a work list where the C++ recurses into the member and element types.
        var pending = [type]
        while let type = pending.popLast() {
            switch shaderModule.types[type] {
            case .struct(let structType):
                let layoutStruct = layoutStructure(structType)
                var expectedOffset: UInt32 = 0
                var members = shaderModule.cursor(layoutStruct.members)
                while let memberID = shaderModule.next(&members) {
                    let member = shaderModule[memberID]
                    let memberType = nonNull(shaderModule.inferredType(of: member.type), cppSite: "MetalFunctionWriter.cpp:3926")
                    if member.offset != expectedOffset {
                        return true
                    }
                    pending.append(memberType)
                    expectedOffset = member.offset &+ shaderModule.size(of: memberType).bytes
                }
                guard let size = layoutStruct.size else {
                    wgslFatal("a structure without a size", cppSite: "MetalFunctionWriter.cpp:3932")
                }
                if expectedOffset != size {
                    return true
                }
            case .array(let arrayType):
                guard case .creationFixed = arrayType.size else {
                    continue
                }
                if shaderModule.stride(of: arrayType) != shaderModule.size(of: arrayType.element) {
                    return true
                }
                pending.append(arrayType.element)
            case .matrix(let matrixType):
                if matrixType.rows == 3 {
                    return true
                }
            default:
                continue
            }
        }
        return false
    }

    /// The structure whose members give the layout: the original of a packed structure.
    private func layoutStructure(_ structType: Types.Struct) -> Structure {
        let structure = shaderModule[structType.structure]
        if let original = structure.original {
            return shaderModule[original]
        }
        return structure
    }

    /// C++ `isPackedVec3ElementTarget`.
    private func isPackedVec3ElementTarget(_ lhs: ExpressionID, _ elementType: TypeID) -> Bool {
        guard let vector = shaderModule.types.getIf(Types.Vector.self, elementType), vector.size == 3 else {
            return false
        }
        var current = lhs
        while case .identityExpression(let identity) = shaderModule[current].kind {
            current = identity.expression
        }
        guard case .checkedIndexAccessExpression(let access) = shaderModule[current].kind else {
            return false
        }
        var baseType = shaderModule.inferredType(of: access.base)
        if let ref = shaderModule.types.getIf(Types.Reference.self, baseType) {
            baseType = ref.element
        } else if let ptr = shaderModule.types.getIf(Types.Pointer.self, baseType) {
            baseType = ptr.element
        }
        return shaderModule.types.getIf(Types.Array.self, baseType) != nil
            || shaderModule.types.getIf(Types.Matrix.self, baseType) != nil
    }

    /// C++ `emitPaddingSafeAssign(body, "(*__wgslAssignDst)", "__wgslAssignSrc", type, 0, isPackedVec3Element)`: the copy of
    /// `__wgslAssignSrc` to `*__wgslAssignDst` member by member and element by element, never writing their padding.
    private mutating func emitPaddingSafeAssign(_ type: TypeID, _ isPackedVec3Element: Bool) {
        // DEV-03: an explicit stack where the C++ recurses, each path held as its steps from the two roots.
        var pending: [PaddingSafeAssignStep] = [.assign(path: [], type: type, depth: 0, isPackedVec3Element: isPackedVec3Element)]
        while let step = pending.popLast() {
            guard case .assign(let path, let type, let depth, let isPackedVec3Element) = step else {
                body.append(" } ")
                continue
            }
            if let structType = shaderModule.types.getIf(Types.Struct.self, type) {
                let layoutStruct = layoutStructure(structType)
                var memberSteps: [PaddingSafeAssignStep] = []
                var members = shaderModule.cursor(layoutStruct.members)
                while let memberID = shaderModule.next(&members) {
                    let member = shaderModule[memberID]
                    memberSteps.append(
                        .assign(
                            path: path + [.member(member.name)],
                            type: nonNull(shaderModule.inferredType(of: member.type), cppSite: "MetalFunctionWriter.cpp:3971"),
                            depth: depth &+ 1,
                            isPackedVec3Element: false
                        )
                    )
                }
                pending.append(contentsOf: memberSteps.reversed())
                continue
            }
            if let matrixType = shaderModule.types.getIf(Types.Matrix.self, type), matrixType.rows == 3 {
                for column in 0..<UInt32(matrixType.columns) {
                    for component in ["x", "y", "z"] as [MSLText] {
                        appendPaddingSafePath(.destination, path)
                        appendPaddingSafeColumn(PaddingSafeMatrixColumn(matrixType, column: column), component)
                        body.append(" = ")
                        appendPaddingSafePath(.source, path)
                        appendPaddingSafeColumn(PaddingSafeMatrixColumn(matrixType, column: column), component)
                        body.append("; ")
                    }
                }
                continue
            }
            if let arrayType = shaderModule.types.getIf(Types.Array.self, type), case .creationFixed(let count) = arrayType.size,
                typeHasPadding(type)
            {
                let loop = PaddingSafeAssignLoop(count: count, depth: depth)
                let index = shaderModule.symbols.intern(.paddingIndex(depth: loop.depth))
                var elementIsPackedVec3 = false
                if let vector = shaderModule.types.getIf(Types.Vector.self, arrayType.element) {
                    elementIsPackedVec3 = vector.size == 3
                }
                body.append("for (unsigned ")
                body.append(identifier: index, in: shaderModule.symbols)
                body.append(" = 0u; ")
                body.append(identifier: index, in: shaderModule.symbols)
                body.append(" < ")
                body.appendDecimal(loop.count)
                body.append("u; ++")
                body.append(identifier: index, in: shaderModule.symbols)
                body.append(") { ")
                pending.append(.closeLoop)
                pending.append(
                    .assign(
                        path: path + [.element(index, BoundsMint.paddingSafeAssignLoop(loop))],
                        type: arrayType.element,
                        depth: depth &+ 1,
                        isPackedVec3Element: elementIsPackedVec3
                    )
                )
                continue
            }
            if isPackedVec3Element {
                for component in ["x", "y", "z"] as [MSLText] {
                    appendPaddingSafePath(.destination, path)
                    body.append(".")
                    body.append(component)
                    body.append(" = ")
                    appendPaddingSafePath(.source, path)
                    body.append(".")
                    body.append(component)
                    body.append("; ")
                }
                continue
            }
            appendPaddingSafePath(.destination, path)
            body.append(" = ")
            appendPaddingSafePath(.source, path)
            body.append("; ")
        }
    }

    private mutating func appendPaddingSafePath(_ root: PaddingSafeAssignRoot, _ path: [PaddingSafeAssignPathStep]) {
        switch root {
        case .destination:
            body.append("(*__wgslAssignDst)")
        case .source:
            body.append("__wgslAssignSrc")
        }
        for step in path {
            switch step {
            case .member(let name):
                body.append(".")
                body.append(identifier: shaderModule.symbol(of: name), in: shaderModule.symbols)
            case .element(let index, let proof):
                let openSubscript = body.emitSubscript(proof)
                body.append(identifier: index, in: shaderModule.symbols)
                body.closeSubscript(openSubscript)
            }
        }
    }

    /// `.columns[<column>].<component>`.
    private mutating func appendPaddingSafeColumn(_ column: consuming PaddingSafeMatrixColumn, _ component: MSLText) {
        body.append(".columns")
        let openSubscript = body.emitSubscript(BoundsMint.paddingSafeMatrixColumn(column))
        body.appendDecimal(column.column)
        body.closeSubscript(openSubscript)
        body.append(".")
        body.append(component)
    }

    mutating func visit(_ statement: CallStatement, _ id: StatementID) {
        visitCallExpression(
            shaderModule.inferredType(of: statement.call),
            shaderModule.downcast(CallExpression.self, statement.call),
            statement.call
        )
    }

    /// `{ auto __wgslSwizzleTarget = &(root); ` (MetalFunctionWriter.cpp:4013): the address of the vector a swizzle assignment
    /// writes.
    private mutating func openSwizzleTarget(_ swizzleRoot: ExpressionID) {
        let isPointer = shaderModule.types.getIf(Types.Pointer.self, shaderModule.inferredType(of: swizzleRoot)) != nil
        body.append(isPointer ? "{ auto __wgslSwizzleTarget = (" : "{ auto __wgslSwizzleTarget = &(")
        visit(swizzleRoot)
        body.append("); ")
    }

    mutating func visit(_ statement: CompoundAssignmentStatement, _ id: StatementID) {
        let unpack = shaderModule.symbols.intern(.fixed(.unpack))
        var rawLhs = statement.leftExpression
        while case .identityExpression(let identity) = shaderModule[rawLhs].kind {
            rawLhs = identity.expression
        }
        var directFieldAccessBase: ExpressionID?
        if case .fieldAccessExpression(let directFieldAccess) = shaderModule[rawLhs].kind {
            directFieldAccessBase = directFieldAccess.base
        }
        if let (swizzleRoot, swizzleComponents) = shaderModule.resolveVectorSwizzle(statement.leftExpression, unpack: unpack),
            swizzleComponents.count > 1 || directFieldAccessBase != swizzleRoot
        {
            serializeSwizzleCompoundAssignment(statement, swizzleRoot, swizzleComponents)
            return
        }

        var serialized = false
        var needsPack = false
        var leftExpression = statement.leftExpression
        if case .identityExpression(let identity) = shaderModule[leftExpression].kind {
            leftExpression = identity.expression
        }
        if case .callExpression(let call) = shaderModule[leftExpression].kind {
            let target = call.target
            if case .identifierExpression(let identifier) = shaderModule[target].kind {
                if shaderModule.symbol(of: identifier.identifier) == shaderModule.symbols.intern(.fixed(.unpack)) {
                    serialized = true
                    let rawExpr = shaderModule[call.arguments, 0]
                    visit(rawExpr)
                    var rawType = shaderModule.inferredType(of: rawExpr)
                    if let ref = shaderModule.types.getIf(Types.Reference.self, rawType) {
                        rawType = ref.element
                    }
                    if let matrix = shaderModule.types.getIf(Types.Matrix.self, rawType) {
                        needsPack = matrix.rows == 3
                    }
                }
            }
        }
        if !serialized {
            visit(statement.leftExpression)
        }

        body.append(" = ")
        if needsPack {
            body.append("__pack(")
        }
        serializeBinaryExpression(statement.leftExpression, statement.operation, statement.rightExpression)
        if needsPack {
            body.append(")")
        }
    }

    private mutating func serializeSwizzleCompoundAssignment(
        _ statement: CompoundAssignmentStatement,
        _ swizzleRoot: ExpressionID,
        _ swizzleComponents: SwizzleComponents
    ) {
        var leftElementType = shaderModule.inferredType(of: statement.leftExpression)
        if let reference = shaderModule.types.getIf(Types.Reference.self, leftElementType) {
            leftElementType = reference.element
        }
        var rhsType = shaderModule.inferredType(of: statement.rightExpression)
        if let rhsRef = shaderModule.types.getIf(Types.Reference.self, rhsType) {
            rhsType = rhsRef.element
        }
        let leftType = nonNull(leftElementType, cppSite: "MetalFunctionWriter.cpp:4077")
        let rightType = nonNull(rhsType, cppSite: "MetalFunctionWriter.cpp:4092")

        openSwizzleTarget(swizzleRoot)
        printValueType(leftType)
        body.append(" __wgslSwizzleLhs = ")
        if swizzleComponents.count == 1 {
            body.append("(*__wgslSwizzleTarget).")
            body.append(swizzleComponentName(swizzleComponents[0]))
        } else {
            printValueType(leftType)
            body.append("(")
            for index in 0..<swizzleComponents.count {
                if index != 0 {
                    body.append(", ")
                }
                body.append("(*__wgslSwizzleTarget).")
                body.append(swizzleComponentName(swizzleComponents[index]))
            }
            body.append(")")
        }
        body.append("; ")
        printValueType(rightType)
        body.append(" __wgslSwizzleRhs = ")
        visitExpression(rightType, statement.rightExpression)
        body.append("; ")
        printValueType(leftType)
        body.append(" __wgslSwizzleRes = ")
        serializeBinaryOperation(leftType, .swizzleLhs, statement.operation, rightType, .swizzleRhs)
        if swizzleComponents.count == 1 {
            body.append("; (*__wgslSwizzleTarget).")
            body.append(swizzleComponentName(swizzleComponents[0]))
            body.append(" = __wgslSwizzleRes")
        } else {
            for index in 0..<swizzleComponents.count {
                body.append("; (*__wgslSwizzleTarget).")
                body.append(swizzleComponentName(swizzleComponents[index]))
                body.append(" = __wgslSwizzleRes[")
                body.appendDecimal(index)
                body.append("]")
            }
        }
        body.append("; }")
    }

    mutating func visit(_ statement: CompoundStatement, _ id: StatementID) {
        body.append("{\n")
        indent.increment()
        visitStatements(statement.statements)
        indent.decrement()
        body.append(indent)
        body.append("}")
    }

    mutating func visitStatements(_ statements: ListID<StatementID>) {
        var cursor = shaderModule.cursor(statements)
        while let statement = shaderModule.next(&cursor) {
            body.append(indent)
            checkErrorAndVisit(statement)
            switch shaderModule.tag(of: statement) {
            case .assignmentStatement, .breakStatement, .callStatement, .compoundAssignmentStatement, .continueStatement,
                .decrementIncrementStatement, .discardStatement, .phonyAssignmentStatement, .returnStatement, .variableStatement:
                body.append(";")
            case .compoundStatement, .constAssertStatement, .forStatement, .ifStatement, .loopStatement, .switchStatement,
                .whileStatement:
                break
            }
            body.append("\n")
        }
    }

    mutating func visit(_ statement: DecrementIncrementStatement, _ id: StatementID) {
        // `x++` / `x--` on a signed integer must wrap, for the same reason `x + 1` and `x - 1` must. Performing the
        // arithmetic in the unsigned domain carries no overflow assumption, and the compound assignment form keeps the
        // reference evaluated exactly once, as WGSL requires.
        let wraps = isSignedIntegerArithmeticType(shaderModule.inferredType(of: statement.expression))

        visit(statement.expression)
        switch statement.operation {
        case .increment:
            body.append(wraps ? " += 1u" : "++")
        case .decrement:
            body.append(wraps ? " -= 1u" : "--")
        }
    }

    // DEV-11: x86_64 spells discard as C++ does under CPU(X86_64), without the trailing `;`.
    mutating func visit(_ statement: DiscardStatement, _ id: StatementID) {
        #if arch(x86_64)
        body.append(MTLWorkaround.discardFragment)
        #else
        body.append("discard_fragment();")
        #endif
    }

    mutating func visit(_ statement: IfStatement, _ id: StatementID) {
        body.append("if (")
        visit(statement.test)
        body.append(") ")
        visit(shaderModule.downcast(CompoundStatement.self, statement.trueBody), statement.trueBody)
        if let falseBody = statement.maybeFalseBody {
            body.append(" else ")
            visit(falseBody)
        }
    }

    mutating func visit(_ statement: PhonyAssignmentStatement, _ id: StatementID) {
        body.append("(void)(")
        visit(statement.rhs)
        body.append(")")
    }

    /// The names of the fragment return structure and of its member with the `builtIn` builtin.
    mutating func returnIdentifierForFunction(_ builtIn: Builtin, _ function: FunctionID?) -> (structure: Symbol, member: Symbol)? {
        guard let function, shaderModule[function].stage == .fragment else {
            return nil
        }

        if let expression = shaderModule[function].maybeReturnType {
            if let inferredType = shaderModule.inferredType(of: expression) {
                guard let returnStruct = shaderModule.types.getIf(Types.Struct.self, inferredType) else {
                    return nil
                }

                let structure = shaderModule[returnStruct.structure]
                var members = shaderModule.cursor(structure.members)
                while let member = shaderModule.next(&members) {
                    if shaderModule[member].builtin == builtIn {
                        return (shaderModule.symbol(of: structure.name), shaderModule.symbol(of: shaderModule[member].name))
                    }
                    var attributes = shaderModule.cursor(shaderModule[member].attributes)
                    while let attribute = shaderModule.next(&attributes) {
                        let builtinAttribute = shaderModule.dynamicDowncast(BuiltinAttribute.self, attribute)
                        if let builtinAttribute, builtinAttribute.builtin == builtIn {
                            return (shaderModule.symbol(of: structure.name), shaderModule.symbol(of: shaderModule[member].name))
                        }
                    }
                }
            }
        }

        return nil
    }

    mutating func visit(_ statement: ReturnStatement, _ id: StatementID) {
        let isFragmentWithSampleMask = deviceState.applySampleMask && currentFunction.map { shaderModule[$0].stage == .fragment } == true
        if isFragmentWithSampleMask, let currentFunction, shaderModule[currentFunction].maybeReturnType == nil {
            body.append("return __wgslSampleMaskFragmentOutput { ")
            body.appendDynamicOffsetsElement(.sampleMask)
            body.append(" }")
            return
        }

        let fragDepthIdentifier = returnIdentifierForFunction(.fragDepth, currentFunction)
        let sampleMaskIdentifier = returnIdentifierForFunction(.sampleMask, currentFunction)
        var injectedSampleMaskStructName: Symbol?
        if sampleMaskIdentifier == nil, isFragmentWithSampleMask, let currentFunction,
            let returnType = shaderModule[currentFunction].maybeReturnType,
            let returnStruct = shaderModule.types.getIf(Types.Struct.self, shaderModule.inferredType(of: returnType))
        {
            injectedSampleMaskStructName = shaderModule.symbol(of: shaderModule[returnStruct.structure].name)
        }

        if let fragDepthIdentifier {
            body.append(identifier: fragDepthIdentifier.structure, in: shaderModule.symbols)
            body.append(" __wgslFragmentReturnResult = ")
        } else if let sampleMaskIdentifier {
            body.append(identifier: sampleMaskIdentifier.structure, in: shaderModule.symbols)
            body.append(" __wgslFragmentReturnResult = ")
        } else if let injectedSampleMaskStructName {
            body.append(identifier: injectedSampleMaskStructName, in: shaderModule.symbols)
            body.append(" __wgslFragmentReturnResult = ")
        } else {
            body.append("return")
        }
        if let expression = statement.maybeExpression {
            body.append(" ")
            visit(expression)
        }

        if let fragDepthIdentifier {
            body.append(";\n__wgslFragmentReturnResult.")
            body.append(identifier: fragDepthIdentifier.member, in: shaderModule.symbols)
            body.append(" = clamp(__wgslFragmentReturnResult.")
            body.append(identifier: fragDepthIdentifier.member, in: shaderModule.symbols)
            body.append(", as_type<float>(")
            body.appendDynamicOffsetsElement(.fragDepthMinimum)
            body.append("), as_type<float>(")
            body.appendDynamicOffsetsElement(.fragDepthMaximum)
            body.append("));\n")
        }
        if let sampleMaskIdentifier {
            body.append(";\n__wgslFragmentReturnResult.")
            body.append(identifier: sampleMaskIdentifier.member, in: shaderModule.symbols)
            body.append(" = (__wgslFragmentReturnResult.")
            body.append(identifier: sampleMaskIdentifier.member, in: shaderModule.symbols)
            body.append(" & ")
            body.appendDynamicOffsetsElement(.sampleMask)
            body.append(");\n")
        } else if injectedSampleMaskStructName != nil {
            body.append(";\n__wgslFragmentReturnResult.__wgslSampleMask = ")
            body.appendDynamicOffsetsElement(.sampleMask)
            body.append(";\n")
        }
        if fragDepthIdentifier != nil || sampleMaskIdentifier != nil || injectedSampleMaskStructName != nil {
            body.append("return __wgslFragmentReturnResult")
        }
    }

    mutating func visit(_ statement: ForStatement, _ id: StatementID) {
        // DEV-03: a nest of for statements, each the only statement of the body of the one before it (the zero-initialization of
        // a nested array, GlobalVariableRewriter.cpp:2660), is written with a loop where the C++ recurses through the bodies.
        let base = forStatementNest.count
        var current = statement
        while true {
            writeForStatementHeader(current)
            guard let nested = soleNestedForStatement(current.body) else {
                visit(shaderModule.downcast(CompoundStatement.self, current.body), current.body)
                writeForStatementTrailer(current)
                break
            }
            // visit(CompoundStatement) and visitStatements up to the nested statement.
            body.append("{\n")
            indent.increment()
            body.append(indent)
            forStatementNest.append(current)
            guard !hasError else {
                break
            }
            current = nested
        }
        while forStatementNest.count > base {
            let outer = forStatementNest.removeLast()
            body.append("\n")
            indent.decrement()
            body.append(indent)
            body.append("}")
            writeForStatementTrailer(outer)
        }
    }

    private mutating func writeForStatementHeader(_ statement: ForStatement) {
        if statement.isInternallyGenerated {
            body.append("for (")
        } else {
            body.append("{ ")
            body.append(declareForwardProgress())
            body.append(" for (")
        }

        if let initializer = statement.maybeInitializer {
            visit(initializer)
        }
        body.append(";")
        if let test = statement.maybeTest {
            body.append(" ")
            visit(test)
        }
        body.append(";")
        if let update = statement.maybeUpdate {
            body.append(" ")
            visit(update)
        }

        if statement.isInternallyGenerated {
            body.append(")")
        } else {
            body.append(") { ")
            body.append(checkForwardProgress())
            body.append(" ")
        }
    }

    private mutating func writeForStatementTrailer(_ statement: ForStatement) {
        if !statement.isInternallyGenerated {
            body.append("}")
            body.append("}")
        }
    }

    /// The for statement that is the only statement of the compound statement `body`.
    private mutating func soleNestedForStatement(_ body: StatementID) -> ForStatement? {
        let statements = shaderModule.downcast(CompoundStatement.self, body).statements
        guard shaderModule.count(statements) == 1,
            case .forStatement(let nested) = shaderModule[shaderModule[statements, 0]].kind
        else {
            return nil
        }
        return nested
    }

    mutating func visit(_ statement: LoopStatement, _ id: StatementID) {
        body.append("{ ")
        body.append(declareForwardProgress())
        body.append(" while (true) { ")
        body.append(checkForwardProgress())
        body.append(" \n")
        if statement.containsSwitch {
            body.append("bool __continuing = false;\n")
            body.append(indent)
        }
        let savedContinuing = continuing
        continuing = statement.continuing

        indent.increment()
        visitStatements(statement.body)

        if let loopContinuing = statement.continuing {
            body.append(indent)
            visit(loopContinuing)
        }
        indent.decrement()
        continuing = savedContinuing
        body.append(indent)
        body.append("}")
        body.append(indent)
        body.append("}")
    }

    mutating func visit(_ continuing: Continuing) {
        // Do not emit the same continuing for continue statements within the continuing block
        let savedContinuing = self.continuing
        self.continuing = nil
        defer { self.continuing = savedContinuing }

        body.append("{\n")
        indent.increment()
        visitStatements(continuing.body)

        if let breakIf = continuing.breakIf {
            body.append(indent)
            body.append("if (")
            visit(breakIf)
            body.append(")\n")

            indent.increment()
            body.append(indent)
            body.append("break;\n")
            indent.decrement()
        }
        indent.decrement()
        body.append(indent)
        body.append("}\n")
    }

    mutating func visit(_ statement: WhileStatement, _ id: StatementID) {
        body.append("{ ")
        body.append(declareForwardProgress())
        body.append(" while (")
        visit(statement.test)
        body.append(") { ")
        body.append(checkForwardProgress())
        body.append(" ")
        visit(shaderModule.downcast(CompoundStatement.self, statement.body), statement.body)
        body.append("}")
        body.append("}")
    }

    mutating func visit(_ statement: SwitchStatement, _ id: StatementID) {
        func visitClause(_ clauseID: SwitchClauseID, isDefault: Bool = false) {
            let clause = shaderModule[clauseID]
            var selectors = shaderModule.cursor(clause.selectors)
            while let selector = shaderModule.next(&selectors) {
                body.append("\n")
                body.append(indent)
                body.append("case ")
                visit(selector)
                body.append(":")
            }
            if isDefault {
                body.append("\n")
                body.append(indent)
                body.append("default:")
            }
            // rdar://154262212: the opaque-scope workaround is only needed when
            // shader validation is enabled; emit it selectively based on DeviceState.
            if shaderValidationEnabled() {
                body.append("\n{ ")
                body.append(MTLWorkaround.declareOpaqueScope)
                body.append("\n")
            } else {
                body.append(" ")
            }
            visit(shaderModule.downcast(CompoundStatement.self, clause.body), clause.body)

            indent.increment()
            if shaderValidationEnabled() {
                body.append("\n")
                body.append(indent)
                body.append("\n}\nbreak;")
            } else {
                body.append("\n")
                body.append(indent)
                body.append("break;")
            }
            indent.decrement()
        }

        body.append("switch (")
        visit(statement.value)
        body.append(") {")
        var clauses = shaderModule.cursor(statement.clauses)
        while let clause = shaderModule.next(&clauses) {
            visitClause(clause)
        }
        visitClause(statement.defaultClause, isDefault: true)
        body.append("\n")
        body.append(indent)
        body.append("}")
        if statement.isInsideLoop {
            body.append("\n")
            body.append(indent)
            body.append("if (__continuing) {")
            indent.increment()
            guard let continuing else {
                wgslFatal("a switch inside a loop without the loop's continuing", cppSite: "MetalFunctionWriter.cpp:3509")
            }
            visit(continuing)
            indent.decrement()
            body.append("\n")
            body.append(indent)
            body.append("}")
        } else if statement.isNestedInsideLoop {
            body.append("\n")
            body.append(indent)
            body.append("if (__continuing) {")
            indent.increment()
            body.append("\n")
            body.append(indent)
            body.append("break;")
            indent.decrement()
            body.append("\n")
            body.append(indent)
            body.append("}")
        }
    }

    mutating func visit(_ statement: BreakStatement, _ id: StatementID) {
        body.append("break")
    }

    mutating func visit(_ statement: ContinueStatement, _ id: StatementID) {
        if statement.isFromSwitchToContinuing {
            body.append("__continuing = true;\n")
            body.append(indent)
            body.append("break")
            return
        }
        if let continuing {
            visit(continuing)
            body.append(indent)
        }
        body.append("continue")
    }
}

// MARK: - Swift-only

/// The statement emitter's bytes for `statement` of `function`, for the statement tests.
///
/// The writer is in the state the function writer puts it in for `function`'s body: `function` is the current function, the
/// indentation is 0 and no continuing is in scope.
@_spi(Testing)
public func emitStatementForTesting(
    _ statement: StatementID,
    of function: FunctionID,
    _ shaderModule: inout ShaderModule,
    _ deviceState: DeviceState
) -> ContiguousArray<UInt8> {
    var writer = FunctionDefinitionWriter(
        shaderModule: shaderModule,
        stringBuilder: MSLWriter(),
        prepareResult: Reflection.EntryPointInformations(),
        constantValues: OverrideValues(),
        deviceState: deviceState
    )
    writer.currentFunction = function
    writer.visit(statement)
    let bytes = writer.body.bytes
    shaderModule = writer.shaderModule
    return bytes
}

private enum PaddingSafeAssignRoot {
    case destination
    case source
}

private enum PaddingSafeAssignPathStep {
    case member(IdentifierID)
    /// `[__padIdx<depth>]`, the subscript of a PaddingSafeAssignLoop.
    case element(Symbol, SubscriptProof)
}

private enum PaddingSafeAssignStep {
    case assign(path: [PaddingSafeAssignPathStep], type: TypeID, depth: UInt32, isPackedVec3Element: Bool)
    case closeLoop
}

/// A loop of the padding-safe assignment over a fixed-size array (MetalFunctionWriter.cpp:3983-3992): `__padIdx<depth>` runs
/// from 0 while it is less than the array's element count, so the loop's subscripts are in bounds.
///
/// Only this file makes one; BoundsMint.paddingSafeAssignLoop requires one.
struct PaddingSafeAssignLoop: ~Copyable {
    let count: UInt32
    let depth: UInt32

    fileprivate init(count: UInt32, depth: UInt32) {
        self.count = count
        self.depth = depth
    }
}

/// A column the padding-safe assignment copies of a matrix with three rows (MetalFunctionWriter.cpp:3977-3981).
///
/// Only this file makes one; BoundsMint.paddingSafeMatrixColumn requires one.
struct PaddingSafeMatrixColumn: ~Copyable {
    let column: UInt32

    fileprivate init(_ matrix: Types.Matrix, column: UInt32) {
        guard column < UInt32(matrix.columns) else {
            wgslFatal("a padding-safe copy of a matrix column past its last", cppSite: "MetalFunctionWriter.cpp:3977")
        }
        self.column = column
    }
}
