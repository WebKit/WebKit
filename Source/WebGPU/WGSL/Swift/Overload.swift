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

struct ValueVariable: Hashable, Sendable {
    let id: Int
}

enum AbstractValue: Sendable {
    case variable(ValueVariable)
    case value(UInt32)
}

struct TypeVariable: Hashable, Sendable {
    let id: Int
    let constraints: Constraint

    init(id: Int, constraints: Constraint = .none) {
        self.id = id
        self.constraints = constraints
    }
}

indirect enum AbstractType {
    case concrete(WGSLType)
    case typeVariable(TypeVariable)
    case vector(size: AbstractValue, element: AbstractType)
    case matrix(columns: AbstractValue, rows: AbstractValue, element: AbstractType)
    case texture(kind: TextureKind, element: AbstractType)
    case textureStorage(kind: TextureStorageKind, format: AbstractValue, access: AbstractValue)
    case channelFormat(format: AbstractValue)
    case reference(addressSpace: AbstractValue, element: AbstractType, accessMode: AbstractValue)
    case pointer(addressSpace: AbstractValue, element: AbstractType, accessMode: AbstractValue)
    case array(element: AbstractType)
    case atomic(element: AbstractType)

    static func makePointer(addressSpace: AbstractValue, element: AbstractType) -> AbstractType {
        guard case .value(let rawSpace) = addressSpace,
            let space = AddressSpace(rawValue: UInt8(rawSpace))
        else {
            preconditionFailure("2-arg AbstractPointer requires concrete AddressSpace")
        }
        return .pointer(addressSpace: addressSpace, element: element, accessMode: .value(UInt32(space.defaultAccessMode.rawValue)))
    }
}

struct OverloadCandidate {
    let typeVariables: [TypeVariable]
    let valueVariables: [ValueVariable]
    let parameters: [AbstractType]
    let result: AbstractType
}

enum OverloadedDeclarationKind: UInt8, Sendable {
    case `operator`
    case constructor
    case function
}

final class OverloadedDeclaration {
    let kind: OverloadedDeclarationKind
    let mustUse: Bool
    let constantFunction: WGSLConstantFunction?
    let validationFunction: WGSLValidationFunction?
    let visibility: ShaderStageSet
    private let builtinTypes: TypeStore
    private let buildOverloads: @Sendable (TypeStore) -> [OverloadCandidate]
    private var materializedOverloads: [OverloadCandidate]? = nil
    private var candidatesByArity: [[OverloadCandidate]] = []

    init(
        kind: OverloadedDeclarationKind,
        mustUse: Bool,
        constantFunction: WGSLConstantFunction?,
        validationFunction: WGSLValidationFunction?,
        visibility: ShaderStageSet,
        types: TypeStore,
        buildOverloads: @escaping @Sendable (TypeStore) -> [OverloadCandidate]
    ) {
        self.kind = kind
        self.mustUse = mustUse
        self.constantFunction = constantFunction
        self.validationFunction = validationFunction
        self.visibility = visibility
        self.builtinTypes = types
        self.buildOverloads = buildOverloads
    }

    @inline(never)
    private func materialize() -> [OverloadCandidate] {
        let built = buildOverloads(builtinTypes)
        var buckets = [[OverloadCandidate]](repeating: [], count: 6)
        for cand in built {
            let n = cand.parameters.count
            if n < 6 {
                buckets[n].append(cand)
            }
        }
        self.candidatesByArity = buckets
        self.materializedOverloads = built
        return built
    }

    @inline(__always)
    func candidates(forArity arity: Int) -> [OverloadCandidate] {
        let all = materializedOverloads ?? materialize()
        return arity < 6 ? candidatesByArity[arity] : all
    }
}

struct SelectedOverload {
    var p0: WGSLType? = nil
    var p1: WGSLType? = nil
    var p2: WGSLType? = nil
    var p3: WGSLType? = nil
    var overflow: [WGSLType]? = nil
    let count: Int
    let result: WGSLType

    @inline(__always)
    subscript(index: Int) -> WGSLType {
        let param: WGSLType? =
            switch index {
            case 0: p0
            case 1: p1
            case 2: p2
            case 3: p3
            default: overflow?[index - 4]
            }
        guard let param else {
            preconditionFailure("SelectedOverload parameter index out of bounds")
        }
        return param
    }

    func parametersArray() -> [WGSLType] {
        var out: [WGSLType] = []
        out.reserveCapacity(count)
        for i in 0..<count {
            out.append(self[i])
        }
        return out
    }
}

private struct InlineTypeSubstitutions {
    var t0: WGSLType? = nil
    var t1: WGSLType? = nil
    var t2: WGSLType? = nil
    var t3: WGSLType? = nil
    var overflow: [WGSLType?]? = nil

    @inline(__always)
    mutating func reset(count: Int) {
        t0 = nil
        t1 = nil
        t2 = nil
        t3 = nil
        if count > 4 {
            overflow = Array(repeating: nil, count: count - 4)
        } else if overflow != nil {
            overflow = nil
        }
    }

    @inline(__always)
    subscript(index: Int) -> WGSLType? {
        get {
            switch index {
            case 0: return t0
            case 1: return t1
            case 2: return t2
            case 3: return t3
            default:
                guard let overflow else {
                    preconditionFailure("InlineTypeSubstitutions overflow index out of bounds")
                }
                return overflow[index - 4]
            }
        }
        set {
            switch index {
            case 0: t0 = newValue
            case 1: t1 = newValue
            case 2: t2 = newValue
            case 3: t3 = newValue
            default:
                precondition(overflow != nil)
                overflow?[index - 4] = newValue
            }
        }
    }
}

private struct InlineValueSubstitutions {
    var v0: UInt32? = nil
    var v1: UInt32? = nil
    var v2: UInt32? = nil
    var v3: UInt32? = nil
    var overflow: [UInt32?]? = nil

    @inline(__always)
    mutating func reset(count: Int) {
        v0 = nil
        v1 = nil
        v2 = nil
        v3 = nil
        if count > 4 {
            overflow = Array(repeating: nil, count: count - 4)
        } else if overflow != nil {
            overflow = nil
        }
    }

    @inline(__always)
    subscript(index: Int) -> UInt32? {
        get {
            switch index {
            case 0: return v0
            case 1: return v1
            case 2: return v2
            case 3: return v3
            default:
                guard let overflow else {
                    preconditionFailure("InlineValueSubstitutions overflow index out of bounds")
                }
                return overflow[index - 4]
            }
        }
        set {
            switch index {
            case 0: v0 = newValue
            case 1: v1 = newValue
            case 2: v2 = newValue
            case 3: v3 = newValue
            default:
                precondition(overflow != nil)
                overflow?[index - 4] = newValue
            }
        }
    }
}

private struct InlineRanks {
    var r0: UInt32 = 0
    var r1: UInt32 = 0
    var r2: UInt32 = 0
    var r3: UInt32 = 0
    var overflow: [UInt32]? = nil
    var count: Int = 0

    @inline(__always)
    mutating func reset(count: Int) {
        self.count = count
        if count > 4 {
            if (overflow?.count ?? 0) < count - 4 {
                overflow = Array(repeating: 0, count: count - 4)
            }
        } else if overflow != nil {
            overflow = nil
        }
    }

    @inline(__always)
    subscript(index: Int) -> UInt32 {
        get {
            switch index {
            case 0: return r0
            case 1: return r1
            case 2: return r2
            case 3: return r3
            default:
                guard let overflow else {
                    preconditionFailure("InlineRanks overflow index out of bounds")
                }
                return overflow[index - 4]
            }
        }
        set {
            switch index {
            case 0: r0 = newValue
            case 1: r1 = newValue
            case 2: r2 = newValue
            case 3: r3 = newValue
            default:
                precondition(overflow != nil)
                overflow?[index - 4] = newValue
            }
        }
    }
}

private struct InlineArgTypes {
    var a0: WGSLType? = nil
    var a1: WGSLType? = nil
    var a2: WGSLType? = nil
    var a3: WGSLType? = nil
    var overflow: [WGSLType]? = nil
    let count: Int

    @inline(__always)
    private static func requireInferredType(_ argument: ASTExpression) -> WGSLType {
        guard let inferredType = argument.inferredType else {
            preconditionFailure("Call argument missing inferred type")
        }
        return inferredType
    }

    @inline(__always)
    init(arg0: WGSLType) {
        self.a0 = arg0
        self.count = 1
    }

    @inline(__always)
    init(arg0: WGSLType, arg1: WGSLType) {
        self.a0 = arg0
        self.a1 = arg1
        self.count = 2
    }

    @inline(__always)
    init(callArguments: [ASTExpression]) {
        let n = callArguments.count
        self.count = n
        if n > 0 { self.a0 = Self.requireInferredType(callArguments[0]) }
        if n > 1 { self.a1 = Self.requireInferredType(callArguments[1]) }
        if n > 2 { self.a2 = Self.requireInferredType(callArguments[2]) }
        if n > 3 { self.a3 = Self.requireInferredType(callArguments[3]) }
        if n > 4 {
            var ov: [WGSLType] = []
            ov.reserveCapacity(n - 4)
            for i in 4..<n {
                ov.append(Self.requireInferredType(callArguments[i]))
            }
            self.overflow = ov
        }
    }

    @inline(__always)
    subscript(index: Int) -> WGSLType {
        let arg: WGSLType? =
            switch index {
            case 0: a0
            case 1: a1
            case 2: a2
            case 3: a3
            default: overflow?[index - 4]
            }
        guard let arg else {
            preconditionFailure("InlineArgTypes index out of bounds")
        }
        return arg
    }
}

struct TypeArgumentList {
    private var t0: WGSLType? = nil
    private var t1: WGSLType? = nil
    private var overflow: ContiguousArray<WGSLType>? = nil
    private(set) var count: Int = 0

    @inline(__always)
    var isEmpty: Bool { count == 0 }

    @inline(__always)
    mutating func append(_ type: WGSLType) {
        switch count {
        case 0: t0 = type
        case 1: t1 = type
        default:
            if overflow == nil {
                overflow = [type]
            } else {
                overflow?.append(type)
            }
        }
        count &+= 1
    }

    @inline(__always)
    subscript(index: Int) -> WGSLType {
        let arg: WGSLType? =
            switch index {
            case 0: t0
            case 1: t1
            default: overflow?[index &- 2]
            }
        guard let arg else {
            preconditionFailure("TypeArgumentList index out of bounds")
        }
        return arg
    }
}

private struct OverloadResolver {
    let types: TypeStore
    let valueArguments: InlineArgTypes
    let typeArguments: TypeArgumentList
    var typeSubstitutions = InlineTypeSubstitutions()
    var valueSubstitutions = InlineValueSubstitutions()
    var candidateRanks = InlineRanks()

    mutating func resolve(candidates: borrowing [OverloadCandidate]) -> SelectedOverload? {
        var hasSelected = false
        var bestRanks = InlineRanks()
        var bestP0: WGSLType? = nil
        var bestP1: WGSLType? = nil
        var bestP2: WGSLType? = nil
        var bestP3: WGSLType? = nil
        var bestOverflow: [WGSLType]? = nil
        var bestResult: WGSLType? = nil

        let argCount = valueArguments.count
        let typeArgCount = typeArguments.count
        let candSpan = candidates.span
        let candCount = candSpan.count

        for cIdx in 0..<candCount {
            if candSpan[cIdx].parameters.count != argCount {
                continue
            }
            if typeArgCount > candSpan[cIdx].typeVariables.count {
                continue
            }

            typeSubstitutions.reset(count: candSpan[cIdx].typeVariables.count)
            valueSubstitutions.reset(count: candSpan[cIdx].valueVariables.count)

            var matched = true
            for i in 0..<typeArgCount where !assign(candSpan[cIdx].typeVariables[i], typeArguments[i]) {
                matched = false
                break
            }
            if !matched { continue }

            for i in 0..<argCount where !unify(candSpan[cIdx].parameters[i], valueArguments[i]) {
                matched = false
                break
            }
            if !matched { continue }

            candidateRanks.reset(count: argCount)
            var allRanksZero = true
            for i in 0..<argCount {
                guard let rank = calculateRank(candSpan[cIdx].parameters[i], valueArguments[i]) else {
                    matched = false
                    break
                }
                candidateRanks[i] = rank
                if rank != 0 {
                    allRanksZero = false
                }
            }
            if !matched { continue }

            if hasSelected {
                var isBetterOrEqual = true
                var hasStrictlyBetter = false
                for i in 0..<argCount {
                    let r = candidateRanks[i]
                    let b = bestRanks[i]
                    if r > b {
                        isBetterOrEqual = false
                        break
                    }
                    if r < b {
                        hasStrictlyBetter = true
                    }
                }
                if !(isBetterOrEqual && hasStrictlyBetter) {
                    continue
                }
            }

            guard let materializedResult = materialize(candSpan[cIdx].result) else {
                continue
            }

            // Only materialize parameter types when this candidate actually wins.
            var p0: WGSLType? = nil
            var p1: WGSLType? = nil
            var p2: WGSLType? = nil
            var p3: WGSLType? = nil
            var ov: [WGSLType]? = nil
            if argCount > 4 {
                ov = []
                ov?.reserveCapacity(argCount - 4)
            }
            for i in 0..<argCount {
                let matParam: WGSLType
                if candidateRanks[i] == 0 {
                    let argT = valueArguments[i]
                    if case .reference = argT.kind {
                        guard let m = materialize(candSpan[cIdx].parameters[i]) else {
                            matched = false
                            break
                        }
                        matParam = m
                    } else {
                        matParam = argT
                    }
                } else {
                    guard let m = materialize(candSpan[cIdx].parameters[i]) else {
                        matched = false
                        break
                    }
                    matParam = m
                }
                switch i {
                case 0: p0 = matParam
                case 1: p1 = matParam
                case 2: p2 = matParam
                case 3: p3 = matParam
                default: ov?.append(matParam)
                }
            }
            if !matched { continue }

            hasSelected = true
            bestRanks = candidateRanks
            bestP0 = p0
            bestP1 = p1
            bestP2 = p2
            bestP3 = p3
            bestOverflow = ov
            bestResult = materializedResult
            if allRanksZero { break }
        }

        guard hasSelected, let bestResult else { return nil }
        return SelectedOverload(p0: bestP0, p1: bestP1, p2: bestP2, p3: bestP3, overflow: bestOverflow, count: argCount, result: bestResult)
    }

    private func materialize(_ abstractType: borrowing AbstractType) -> WGSLType? {
        switch abstractType {
        case .concrete(let type):
            return type
        case .typeVariable(let variable):
            guard let resolved = typeSubstitutions[variable.id] else { return nil }
            let promoted = satisfyOrPromote(resolved, variable.constraints, types: types)
            precondition(promoted != nil)
            return promoted
        case .vector(let size, let element):
            guard let elem = materialize(element) else { return nil }
            return types.vectorType(size: UInt8(materialize(size)), element: elem)
        case .matrix(let cols, let rows, let element):
            guard let elem = materialize(element) else { return nil }
            return types.matrixType(columns: UInt8(materialize(cols)), rows: UInt8(materialize(rows)), element: elem)
        case .texture(let kind, let element):
            guard let elem = materialize(element) else { return nil }
            return types.textureType(kind: kind, element: elem)
        case .textureStorage(let kind, let format, let access):
            let fmt = materializeTexelFormat(format)
            let acc = materializeAccessMode(access)
            return types.textureStorageType(kind: kind, format: fmt, access: acc)
        case .channelFormat(let format):
            let fmt = materializeTexelFormat(format)
            return shaderTypeForTexelFormat(fmt, types: types)
        case .reference(let space, let element, let access):
            guard let elem = materialize(element) else { return nil }
            let sp = materializeAddressSpace(space)
            let acc = materializeAccessMode(access)
            return types.referenceType(addressSpace: sp, element: elem, accessMode: acc)
        case .pointer(let space, let element, let access):
            guard let elem = materialize(element) else { return nil }
            let sp = materializeAddressSpace(space)
            let acc = materializeAccessMode(access)
            return types.pointerType(addressSpace: sp, element: elem, accessMode: acc)
        case .array(let element):
            guard let elem = materialize(element) else { return nil }
            return types.arrayType(element: elem, size: .runtime)
        case .atomic(let element):
            guard let elem = materialize(element) else { return nil }
            return types.atomicType(elem)
        }
    }

    private func materialize(_ abstractValue: AbstractValue) -> UInt32 {
        switch abstractValue {
        case .value(let v):
            return v
        case .variable(let variable):
            guard let value = valueSubstitutions[variable.id] else {
                preconditionFailure("Unbound value variable during overload resolution")
            }
            return value
        }
    }

    @inline(__always)
    private func materializeTexelFormat(_ abstractValue: AbstractValue) -> TexelFormat {
        guard let format = TexelFormat(rawValue: UInt8(materialize(abstractValue))) else {
            preconditionFailure("Invalid TexelFormat rawValue")
        }
        return format
    }

    @inline(__always)
    private func materializeAccessMode(_ abstractValue: AbstractValue) -> AccessMode {
        guard let access = AccessMode(rawValue: UInt8(materialize(abstractValue))) else {
            preconditionFailure("Invalid AccessMode rawValue")
        }
        return access
    }

    @inline(__always)
    private func materializeAddressSpace(_ abstractValue: AbstractValue) -> AddressSpace {
        guard let space = AddressSpace(rawValue: UInt8(materialize(abstractValue))) else {
            preconditionFailure("Invalid AddressSpace rawValue")
        }
        return space
    }

    private func calculateRank(_ parameter: borrowing AbstractType, _ argumentType: WGSLType) -> UInt32? {
        switch parameter {
        case .typeVariable(let variable):
            guard var resolvedType = typeSubstitutions[variable.id] else {
                preconditionFailure("Unbound type variable in calculateRank")
            }
            if variable.constraints != .none {
                guard let promoted = satisfyOrPromote(resolvedType, variable.constraints, types: types) else {
                    preconditionFailure("Type variable failed constraint promotion in calculateRank")
                }
                resolvedType = promoted
            }
            return conversionRank(from: argumentType, to: resolvedType)
        case .reference(_, let paramElem, _):
            guard case .reference(_, _, let argElem, _) = argumentType.kind else { preconditionFailure() }
            return calculateRank(paramElem, argElem)
        case .pointer(_, let paramElem, _):
            guard case .pointer(_, _, let argElem) = argumentType.kind else { preconditionFailure() }
            return calculateRank(paramElem, argElem)
        default:
            break
        }

        if case .reference(_, let access, let argElem, _) = argumentType.kind {
            assert(access != .write)
            return calculateRank(parameter, argElem)
        }

        switch parameter {
        case .vector(_, let paramElem):
            guard case .vector(let argElem, _) = argumentType.kind else { preconditionFailure() }
            return calculateRank(paramElem, argElem)
        case .matrix(_, _, let paramElem):
            guard case .matrix(let argElem, _, _) = argumentType.kind else { preconditionFailure() }
            return calculateRank(paramElem, argElem)
        case .texture(_, let paramElem):
            guard case .texture(_, let argElem) = argumentType.kind else { preconditionFailure() }
            return calculateRank(paramElem, argElem)
        case .array(let paramElem):
            guard case .array(let argElem, _) = argumentType.kind else { preconditionFailure() }
            return calculateRank(paramElem, argElem)
        case .atomic(let paramElem):
            guard case .atomic(let argElem) = argumentType.kind else { preconditionFailure() }
            return calculateRank(paramElem, argElem)
        case .textureStorage:
            return 0
        case .channelFormat(let format):
            let fmt = materializeTexelFormat(format)
            return conversionRank(from: argumentType, to: shaderTypeForTexelFormat(fmt, types: types))
        case .concrete(let paramType):
            return conversionRank(from: argumentType, to: paramType)
        case .typeVariable, .reference, .pointer:
            preconditionFailure()
        }
    }

    private mutating func unifyTypeVariable(_ variable: TypeVariable, _ argumentType: WGSLType) -> Bool {
        guard let resolvedType = typeSubstitutions[variable.id] else {
            return assign(variable, argumentType)
        }
        let variablePromotionRank = conversionRank(from: resolvedType, to: argumentType) ?? UInt32.max
        let argumentConversionRank = conversionRank(from: argumentType, to: resolvedType) ?? UInt32.max
        if variablePromotionRank < argumentConversionRank {
            return assign(variable, argumentType)
        }
        return argumentConversionRank != UInt32.max
    }

    private mutating func unify(_ parameter: borrowing AbstractType, _ argumentType: WGSLType) -> Bool {
        switch parameter {
        case .typeVariable(let variable):
            return unifyTypeVariable(variable, argumentType)
        case .reference(let pSpace, let pElem, let pAccess):
            guard case .reference(let aSpace, let aAccess, let aElem, _) = argumentType.kind else { return false }
            if !unifyValue(pSpace, UInt32(aSpace.rawValue)) { return false }
            if !unifyValue(pAccess, UInt32(aAccess.rawValue)) { return false }
            return unify(pElem, aElem)
        case .pointer(let pSpace, let pElem, let pAccess):
            guard case .pointer(let aSpace, let aAccess, let aElem) = argumentType.kind else { return false }
            if !unifyValue(pSpace, UInt32(aSpace.rawValue)) { return false }
            if !unifyValue(pAccess, UInt32(aAccess.rawValue)) { return false }
            return unify(pElem, aElem)
        default:
            break
        }

        if case .reference(_, let access, let argElem, _) = argumentType.kind {
            if access == .write { return false }
            return unify(parameter, argElem)
        }

        switch parameter {
        case .vector(let pSize, let pElem):
            guard case .vector(let aElem, let aSize) = argumentType.kind else { return false }
            if !unify(pElem, aElem) { return false }
            return unifyValue(pSize, UInt32(aSize))
        case .matrix(let pCols, let pRows, let pElem):
            guard case .matrix(let aElem, let aCols, let aRows) = argumentType.kind else { return false }
            if !unify(pElem, aElem) { return false }
            if !unifyValue(pCols, UInt32(aCols)) { return false }
            return unifyValue(pRows, UInt32(aRows))
        case .texture(let pKind, let pElem):
            guard case .texture(let aKind, let aElem) = argumentType.kind, pKind == aKind else { return false }
            return unify(pElem, aElem)
        case .textureStorage(let pKind, let pFmt, let pAcc):
            guard case .textureStorage(let aKind, let aFmt, let aAcc) = argumentType.kind, pKind == aKind else { return false }
            if !unifyValue(pFmt, UInt32(aFmt.rawValue)) { return false }
            return unifyValue(pAcc, UInt32(aAcc.rawValue))
        case .channelFormat(let pFmt):
            let fmt = materializeTexelFormat(pFmt)
            return conversionRank(from: argumentType, to: shaderTypeForTexelFormat(fmt, types: types)) != nil
        case .array(let pElem):
            guard case .array(let aElem, let aSize) = argumentType.kind, aSize.isRuntimeSized else { return false }
            return unify(pElem, aElem)
        case .atomic(let pElem):
            guard case .atomic(let aElem) = argumentType.kind else { return false }
            return unify(pElem, aElem)
        case .concrete(let pType):
            return conversionRank(from: argumentType, to: pType) != nil
        case .typeVariable, .reference, .pointer:
            preconditionFailure()
        }
    }

    private mutating func unifyValue(_ parameter: AbstractValue, _ argumentValue: UInt32) -> Bool {
        switch parameter {
        case .value(let v):
            return v == argumentValue
        case .variable(let variable):
            if let existing = valueSubstitutions[variable.id] {
                return existing == argumentValue
            }
            valueSubstitutions[variable.id] = argumentValue
            return true
        }
    }

    private mutating func assign(_ variable: TypeVariable, _ type: WGSLType) -> Bool {
        if variable.constraints != .none && !satisfies(type, variable.constraints) {
            return false
        }
        typeSubstitutions[variable.id] = type
        return true
    }
}

func resolveOverloads(
    types: TypeStore,
    candidates: borrowing [OverloadCandidate],
    callArguments: [ASTExpression],
    typeArguments: borrowing TypeArgumentList
) -> SelectedOverload? {
    var resolver = OverloadResolver(
        types: types,
        valueArguments: InlineArgTypes(callArguments: callArguments),
        typeArguments: copy typeArguments
    )
    return resolver.resolve(candidates: candidates)
}

func resolveOverloads1(
    types: TypeStore,
    candidates: borrowing [OverloadCandidate],
    arg0: WGSLType
) -> SelectedOverload? {
    var resolver = OverloadResolver(
        types: types,
        valueArguments: InlineArgTypes(arg0: arg0),
        typeArguments: TypeArgumentList()
    )
    return resolver.resolve(candidates: candidates)
}

func resolveOverloads2(
    types: TypeStore,
    candidates: borrowing [OverloadCandidate],
    arg0: WGSLType,
    arg1: WGSLType
) -> SelectedOverload? {
    var resolver = OverloadResolver(
        types: types,
        valueArguments: InlineArgTypes(arg0: arg0, arg1: arg1),
        typeArguments: TypeArgumentList()
    )
    return resolver.resolve(candidates: candidates)
}
