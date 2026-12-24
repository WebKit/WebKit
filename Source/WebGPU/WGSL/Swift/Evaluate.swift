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

private let wgslConstantFunctionsByName: ExactStringMap<WGSLConstantFunction> = {
    WGSLThreadTables.withCurrent { tables in
        var map = ExactStringMap<WGSLConstantFunction>(minimumCapacity: tables.overloads.count)
        tables.overloads.visitEach { key, decl in
            if let fn = decl.constantFunction {
                map[key] = fn
            }
        }
        return map
    }
}()

let wgslBinaryValidationFunctions: [WGSLValidationFunction?] = {
    WGSLThreadTables.withCurrent { tables in
        tables.binaryOverloads.map { $0?.validationFunction }
    }
}()

func evaluateExpression(
    _ shaderModule: SwiftWGSLShaderModule,
    _ expression: ASTExpression,
    overrideValues: [String: ConstantValue],
    mutateConstantValue: Bool = true
) -> ConstantValue? {
    if expression.evaluation == .constant, var existing = expression.constantValue {
        if let targetType = expression.inferredType,
            !convertConstantValueImpl(to: targetType, value: &existing)
        {
            return nil
        }
        return existing
    }

    var result: ConstantValue? = expression.constantValue

    func evalCall(_ function: String, _ callArguments: [ASTExpression]) -> ConstantValue? {
        var args: [ConstantValue] = []
        args.reserveCapacity(callArguments.count)
        for arg in callArguments {
            guard let val = evaluateExpression(shaderModule, arg, overrideValues: overrideValues, mutateConstantValue: mutateConstantValue)
            else {
                return nil
            }
            args.append(val)
        }

        if function == "array" {
            if args.isEmpty {
                guard let t = expression.inferredType else { return nil }
                return zeroValueIfWithinBudget(for: t)
            }
            return .array(ConstantArray(elements: args))
        }

        if function == "bitcast" {
            guard args.count == 1, let targetType = expression.inferredType else { return nil }
            return try? constantBitcast(targetType, args)
        }

        if function.isEmpty {
            if let t = expression.inferredType, case .structure(let structure, _) = t.kind {
                if args.isEmpty {
                    return zeroValueIfWithinBudget(for: t)
                }
                guard args.count == structure.members.count else { return nil }
                var fields: [ExactString: ConstantValue] = [:]
                fields.reserveCapacity(args.count)
                for i in 0..<args.count {
                    fields[structure.members[i].originalName.exact] = args[i]
                }
                return .structure(ConstantStruct(fields: fields))
            }
            return nil
        }

        let lookupName = function == "__wgslMin" ? "min" : function
        guard let constantFn = wgslConstantFunctionsByName[ExactString(lookupName)] else {
            return nil
        }
        return try? constantFn(expression.inferredType, args)
    }

    switch expression.kind {
    case .binary(let lhs, let rhs, let op):
        if op == .shortCircuitAnd {
            let lhsVal = evaluateExpression(shaderModule, lhs, overrideValues: overrideValues, mutateConstantValue: mutateConstantValue)
            if let lhsVal, !lhsVal.boolValue {
                result = .bool(false)
            } else {
                let rhsVal = evaluateExpression(shaderModule, rhs, overrideValues: overrideValues, mutateConstantValue: mutateConstantValue)
                if let lhsVal, let rhsVal {
                    result = .bool(lhsVal.boolValue && rhsVal.boolValue)
                }
            }
        } else if op == .shortCircuitOr {
            let lhsVal = evaluateExpression(shaderModule, lhs, overrideValues: overrideValues, mutateConstantValue: mutateConstantValue)
            if let lhsVal, lhsVal.boolValue {
                result = .bool(true)
            } else {
                let rhsVal = evaluateExpression(shaderModule, rhs, overrideValues: overrideValues, mutateConstantValue: mutateConstantValue)
                if let lhsVal, let rhsVal {
                    result = .bool(lhsVal.boolValue || rhsVal.boolValue)
                }
            }
        } else {
            result = evalCall(op.operatorName, [lhs, rhs])
        }

    case .unary(let inner, let op):
        result = evalCall(op.operatorName, [inner])

    case .identifier(let ident):
        if let val = overrideValues[ident.id] {
            result = val
        }

    case .call(let data):
        result = evalCall(data.resolvedTarget, data.arguments)

    case .indexAccess(let base, let index):
        guard
            let baseVal = evaluateExpression(shaderModule, base, overrideValues: overrideValues, mutateConstantValue: mutateConstantValue),
            let indexVal = evaluateExpression(shaderModule, index, overrideValues: overrideValues, mutateConstantValue: mutateConstantValue)
        else {
            return nil
        }
        let idx = indexVal.integerValue
        if idx < 0 || Int(idx) >= baseVal.upperBound {
            return nil
        }
        result = baseVal[Int(idx)]

    case .fieldAccess(let base, _, let origFieldName):
        if let baseVal = evaluateExpression(shaderModule, base, overrideValues: overrideValues, mutateConstantValue: mutateConstantValue) {
            if case .structure(let cs) = baseVal {
                result = cs.fields[origFieldName.exact]
            } else if case .vector(let cv) = baseVal {
                let bytes = Array(origFieldName.id.utf8)
                if bytes.count == 1 {
                    guard let idx = vectorSwizzleComponentIndex(bytes[0]) else { return nil }
                    result = cv.elements[Int(idx)]
                } else {
                    var elems: [ConstantValue] = []
                    elems.reserveCapacity(bytes.count)
                    for b in bytes {
                        guard let idx = vectorSwizzleComponentIndex(b) else { return nil }
                        elems.append(cv.elements[Int(idx)])
                    }
                    result = .vector(ConstantVector(elements: elems))
                }
            }
        }

    case .identity(var inner):
        while case .identity(let next) = inner.kind {
            inner = next
        }
        result = evaluateExpression(shaderModule, inner, overrideValues: overrideValues, mutateConstantValue: mutateConstantValue)

    case .boolLiteral, .abstractIntegerLiteral, .signed32Literal, .unsigned32Literal,
        .abstractFloatLiteral, .float32Literal, .float16Literal:
        assert(result != nil)

    default:
        return nil
    }

    if var value = result {
        if let targetType = expression.inferredType {
            if !convertConstantValueImpl(to: targetType, value: &value) {
                return nil
            }
        }
        if mutateConstantValue {
            shaderModule.constantValueUndoLog?.append((expression, expression.constantValue))
            expression.setConstantValue(value)
        }
        return value
    }
    return nil
}

func ensureOverrideValue(
    _ shaderModule: SwiftWGSLShaderModule,
    _ expression: ASTExpression,
    overrideValues: [String: ConstantValue]
) throws -> ConstantValue {
    guard let val = evaluateExpression(shaderModule, expression, overrideValues: overrideValues) else {
        throw CompilationMessage("Failed to evaluate override value", expression.span)
    }
    return val
}

private func convertOverrideUserValue(_ value: inout ConstantValue, to storeType: WGSLType) -> Bool {
    guard case .primitive(let prim) = storeType.kind else {
        return false
    }
    switch prim {
    case .bool:
        if case .bool = value { return true }
        return false
    case .i32, .u32, .f32, .f16:
        return convertConstantValueImpl(to: storeType, value: &value)
    default:
        return false
    }
}

func validateOverrides(
    _ shaderModule: SwiftWGSLShaderModule,
    entryPoints: [String: EntryPointInformation],
    overrideValues: inout [String: ConstantValue]
) -> CompilationMessage? {
    let userInputs = overrideValues
    var resolved: [String: ConstantValue] = [:]
    resolved.reserveCapacity(shaderModule.overrides.count)

    for variable in shaderModule.overrides {
        let key = variable.id.map { String($0) } ?? variable.originalName.id
        if var userVal = userInputs[key] {
            if let storeType = variable.storeType, !convertOverrideUserValue(&userVal, to: storeType) {
                return CompilationMessage("Invalid override value for '\(variable.originalName.id)'", variable.span)
            }
            resolved[variable.name.id] = userVal
            continue
        }

        let isUsed = entryPoints.values.contains { $0.specializationConstants[key] != nil }
        if !isUsed {
            continue
        }

        guard let initializer = variable.initializer else {
            return CompilationMessage("override \(variable.originalName.id) is used in shader but not provided", variable.span)
        }

        guard let val = evaluateExpression(shaderModule, initializer, overrideValues: resolved) else {
            return CompilationMessage("Failed to evaluate override value", initializer.span)
        }
        resolved[variable.name.id] = val
    }

    overrideValues = resolved

    for validator in shaderModule.overrideValidations {
        if let err = validator(shaderModule, resolved) {
            return err
        }
    }

    return nil
}
