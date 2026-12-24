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

struct Constraint: OptionSet, Hashable, Sendable {
    let rawValue: UInt8

    static let none: Constraint = []
    static let bool = Constraint(rawValue: 1 << 0)
    static let abstractInt = Constraint(rawValue: 1 << 1)
    static let i32 = Constraint(rawValue: 1 << 2)
    static let u32 = Constraint(rawValue: 1 << 3)
    static let abstractFloat = Constraint(rawValue: 1 << 4)
    static let f32 = Constraint(rawValue: 1 << 5)
    static let f16 = Constraint(rawValue: 1 << 6)

    static let concreteFloat: Constraint = [.f16, .f32]
    static let float: Constraint = [.concreteFloat, .abstractFloat]

    static let concreteInteger: Constraint = [.i32, .u32]
    static let integer: Constraint = [.concreteInteger, .abstractInt]
    static let signedInteger: Constraint = [.i32, .abstractInt]

    static let scalar: Constraint = [.bool, .integer, .float]
    static let concreteScalar: Constraint = [.bool, .concreteInteger, .concreteFloat]

    static let concrete32BitNumber: Constraint = [.concreteInteger, .f32]

    static let signedNumber: Constraint = [.float, .signedInteger]
    static let number: Constraint = [.float, .integer]
    static let concreteNumber: Constraint = [.concreteInteger, .concreteFloat]
}

func satisfies(_ type: WGSLType, _ constraint: Constraint) -> Bool {
    if constraint == .none {
        return true
    }

    switch type.kind {
    case .reference(_, _, let elem, _):
        return satisfies(elem, constraint)
    case .primitive(let p):
        switch p {
        case .abstractInt:
            return constraint.rawValue >= Constraint.abstractInt.rawValue
        case .abstractFloat:
            return !constraint.intersection(.float).isEmpty
        case .i32:
            return constraint.contains(.i32)
        case .u32:
            return constraint.contains(.u32)
        case .f32:
            return constraint.contains(.f32)
        case .f16:
            return constraint.contains(.f16)
        case .bool:
            return constraint.contains(.bool)
        default:
            return false
        }
    default:
        return false
    }
}

func satisfyOrPromote(_ type: WGSLType, _ constraint: Constraint, types: TypeStore) -> WGSLType? {
    if constraint == .none {
        return type
    }

    switch type.kind {
    case .reference(_, _, let elem, _):
        return satisfyOrPromote(elem, constraint, types: types)
    case .primitive(let p):
        switch p {
        case .abstractInt:
            if constraint.rawValue < Constraint.abstractInt.rawValue {
                return nil
            }
            if constraint.contains(.abstractInt) { return type }
            if constraint.contains(.i32) { return types.i32Type }
            if constraint.contains(.u32) { return types.u32Type }
            if constraint.contains(.abstractFloat) { return types.abstractFloatType }
            if constraint.contains(.f32) { return types.f32Type }
            if constraint.contains(.f16) { return types.f16Type }
            preconditionFailure("Unhandled constraint for AbstractInt: \(constraint)")
        case .abstractFloat:
            if constraint.rawValue < Constraint.abstractFloat.rawValue {
                return nil
            }
            if constraint.contains(.abstractFloat) { return type }
            if constraint.contains(.f32) { return types.f32Type }
            if constraint.contains(.f16) { return types.f16Type }
            preconditionFailure("Unhandled constraint for AbstractFloat: \(constraint)")
        case .i32:
            return constraint.contains(.i32) ? type : nil
        case .u32:
            return constraint.contains(.u32) ? type : nil
        case .f32:
            return constraint.contains(.f32) ? type : nil
        case .f16:
            return constraint.contains(.f16) ? type : nil
        case .bool:
            return constraint.contains(.bool) ? type : nil
        default:
            return nil
        }
    default:
        return nil
    }
}

func concretize(_ type: WGSLType, types: TypeStore) -> WGSLType? {
    switch type.kind {
    case .primitive:
        return satisfyOrPromote(type, .concreteScalar, types: types)
    case .vector(let elem, let size):
        guard let c = concretize(elem, types: types) else { return nil }
        return types.vectorType(size: size, element: c)
    case .matrix(let elem, let cols, let rows):
        guard let c = concretize(elem, types: types) else { return nil }
        return types.matrixType(columns: cols, rows: rows, element: c)
    case .array(let elem, let size):
        guard let c = concretize(elem, types: types) else { return nil }
        return types.arrayType(element: c, size: size)
    case .structure, .pointer, .atomic:
        return type
    case .primitiveStruct(let kind, _, let values):
        switch kind {
        case .frexpResult:
            guard let f = concretize(values[0], types: types),
                let e = concretize(values[1], types: types)
            else { return nil }
            return types.frexpResultType(fract: f, exp: e)
        case .modfResult:
            guard let f = concretize(values[0], types: types),
                let w = concretize(values[1], types: types)
            else { return nil }
            return types.modfResultType(fract: f, whole: w)
        case .atomicCompareExchangeResult:
            return type
        }
    default:
        return nil
    }
}
