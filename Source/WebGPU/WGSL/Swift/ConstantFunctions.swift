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

internal import Darwin

struct ConstantError: Error, Sendable {
    let message: String
    init(_ message: String) {
        self.message = message
    }
}

typealias WGSLConstantFunction = @Sendable (WGSLType?, [ConstantValue]) throws(ConstantError) -> ConstantValue
typealias WGSLValidationFunction = @Sendable ([ConstantValue?], [WGSLType]) -> String?

// MARK: - Zero Values

let maxConstantElements = 65_536

func countConstantElements(for type: WGSLType, limit: Int = maxConstantElements) -> Int? {
    var total = 0
    func accumulate(_ t: WGSLType, multiplier: Int) -> Bool {
        if multiplier <= 0 {
            return true
        }
        switch t.kind {
        case .primitive:
            let (next, overflow) = total.addingReportingOverflow(multiplier)
            if overflow || next > limit {
                return false
            }
            total = next
            return true
        case .vector(let elem, let size):
            let (scaled, overflow) = multiplier.multipliedReportingOverflow(by: Int(size))
            if overflow || scaled > limit {
                return false
            }
            return accumulate(elem, multiplier: scaled)
        case .matrix(let elem, let cols, let rows):
            let (scaled, overflow) = multiplier.multipliedReportingOverflow(by: Int(cols) * Int(rows))
            if overflow || scaled > limit {
                return false
            }
            return accumulate(elem, multiplier: scaled)
        case .array(let elem, let size):
            guard case .constant(let n) = size, let count = Int(exactly: n) else {
                return false
            }
            let (scaled, overflow) = multiplier.multipliedReportingOverflow(by: count)
            if overflow || scaled > limit {
                return false
            }
            return accumulate(elem, multiplier: scaled)
        case .structure(_, let fields):
            for (_, fieldType) in fields where !accumulate(fieldType, multiplier: multiplier) {
                return false
            }
            return true
        case .primitiveStruct(_, _, let values):
            for fieldType in values where !accumulate(fieldType, multiplier: multiplier) {
                return false
            }
            return true
        default:
            return false
        }
    }
    return accumulate(type, multiplier: 1) ? total : nil
}

private func buildZeroValue(for type: WGSLType) -> ConstantValue {
    switch type.kind {
    case .primitive(let p):
        switch p {
        case .abstractInt: return .abstractInt(0)
        case .i32: return .i32(0)
        case .u32: return .u32(0)
        case .abstractFloat: return .abstractFloat(0.0)
        case .f32: return .f32(0.0)
        case .f16: return .f16(0.0)
        case .bool: return .bool(false)
        default: preconditionFailure("Cannot zero-initialize primitive type \(p)")
        }
    case .vector(let elem, let size):
        let z = buildZeroValue(for: elem)
        switch size {
        case 2: return .vector(ConstantVector(elements: [z, z]))
        case 3: return .vector(ConstantVector(elements: [z, z, z]))
        default: return .vector(ConstantVector(elements: [z, z, z, z]))
        }
    case .array(let elem, let size):
        guard case .constant(let n) = size else {
            preconditionFailure("Cannot zero-initialize non-constant-sized array")
        }
        let z = buildZeroValue(for: elem)
        return .array(ConstantArray(elements: Array(repeating: z, count: Int(n))))
    case .structure(_, let fields):
        var dict: [ExactString: ConstantValue] = [:]
        dict.reserveCapacity(fields.count)
        for (k, t) in fields {
            dict[k] = buildZeroValue(for: t)
        }
        return .structure(ConstantStruct(fields: dict))
    case .primitiveStruct(let kind, _, let values):
        let names: [String] =
            switch kind {
            case .frexpResult: ["fract", "exp"]
            case .modfResult: ["fract", "whole"]
            case .atomicCompareExchangeResult: ["old_value", "exchanged"]
            }
        var dict: [ExactString: ConstantValue] = [:]
        dict.reserveCapacity(values.count)
        for (name, t) in zip(names, values) {
            dict[ExactString(name)] = buildZeroValue(for: t)
        }
        return .structure(ConstantStruct(fields: dict))
    case .matrix(let elem, let cols, let rows):
        let z = buildZeroValue(for: elem)
        return .matrix(ConstantMatrix(columns: Int(cols), rows: Int(rows), elements: Array(repeating: z, count: Int(cols) * Int(rows))))
    default:
        preconditionFailure("Cannot zero-initialize type \(type)")
    }
}

func zeroValueIfWithinBudget(for type: WGSLType, budget: Int = maxConstantElements) -> ConstantValue? {
    guard countConstantElements(for: type, limit: budget) != nil else {
        return nil
    }
    return buildZeroValue(for: type)
}

func zeroValue(for type: WGSLType) -> ConstantValue {
    guard let value = zeroValueIfWithinBudget(for: type) else {
        preconditionFailure("Cannot zero-initialize type \(type): exceeds constant element limit")
    }
    return value
}

// MARK: - Elementwise Vector Lifting Helpers

private func scalarOrVector1(
    _ a: ConstantValue,
    _ fn: (ConstantValue) throws(ConstantError) -> ConstantValue
) throws(ConstantError) -> ConstantValue {
    if case .vector(let va) = a {
        var out: [ConstantValue] = []
        out.reserveCapacity(va.elements.count)
        for elem in va.elements {
            out.append(try fn(elem))
        }
        return .vector(ConstantVector(elements: out))
    }
    return try fn(a)
}

private func scalarOrVector2(
    _ a: ConstantValue,
    _ b: ConstantValue,
    _ fn: (ConstantValue, ConstantValue) throws(ConstantError) -> ConstantValue
) throws(ConstantError) -> ConstantValue {
    let vecSize: Int
    if case .vector(let va) = a {
        vecSize = va.elements.count
    } else if case .vector(let vb) = b {
        vecSize = vb.elements.count
    } else {
        return try fn(a, b)
    }

    var out: [ConstantValue] = []
    out.reserveCapacity(vecSize)
    for i in 0..<vecSize {
        let ea: ConstantValue = if case .vector(let va) = a { va.elements[i] } else { a }
        let eb: ConstantValue = if case .vector(let vb) = b { vb.elements[i] } else { b }
        out.append(try fn(ea, eb))
    }
    return .vector(ConstantVector(elements: out))
}

private func scalarOrVector3(
    _ a: ConstantValue,
    _ b: ConstantValue,
    _ c: ConstantValue,
    _ fn: (ConstantValue, ConstantValue, ConstantValue) throws(ConstantError) -> ConstantValue
) throws(ConstantError) -> ConstantValue {
    let vecSize: Int
    if case .vector(let va) = a {
        vecSize = va.elements.count
    } else if case .vector(let vb) = b {
        vecSize = vb.elements.count
    } else if case .vector(let vc) = c {
        vecSize = vc.elements.count
    } else {
        return try fn(a, b, c)
    }

    var out: [ConstantValue] = []
    out.reserveCapacity(vecSize)
    for i in 0..<vecSize {
        let ea: ConstantValue = if case .vector(let va) = a { va.elements[i] } else { a }
        let eb: ConstantValue = if case .vector(let vb) = b { vb.elements[i] } else { b }
        let ec: ConstantValue = if case .vector(let vc) = c { vc.elements[i] } else { c }
        out.append(try fn(ea, eb, ec))
    }
    return .vector(ConstantVector(elements: out))
}

private func scalarOrVector4(
    _ a: ConstantValue,
    _ b: ConstantValue,
    _ c: ConstantValue,
    _ d: ConstantValue,
    _ fn: (ConstantValue, ConstantValue, ConstantValue, ConstantValue) throws(ConstantError) -> ConstantValue
) throws(ConstantError) -> ConstantValue {
    let vecSize: Int
    if case .vector(let va) = a {
        vecSize = va.elements.count
    } else if case .vector(let vb) = b {
        vecSize = vb.elements.count
    } else if case .vector(let vc) = c {
        vecSize = vc.elements.count
    } else if case .vector(let vd) = d {
        vecSize = vd.elements.count
    } else {
        return try fn(a, b, c, d)
    }

    var out: [ConstantValue] = []
    out.reserveCapacity(vecSize)
    for i in 0..<vecSize {
        let ea: ConstantValue = if case .vector(let va) = a { va.elements[i] } else { a }
        let eb: ConstantValue = if case .vector(let vb) = b { vb.elements[i] } else { b }
        let ec: ConstantValue = if case .vector(let vc) = c { vc.elements[i] } else { c }
        let ed: ConstantValue = if case .vector(let vd) = d { vd.elements[i] } else { d }
        out.append(try fn(ea, eb, ec, ed))
    }
    return .vector(ConstantVector(elements: out))
}

// MARK: - Cast Helpers

private func floatToInt32(_ f: Float) -> Int32 {
    if f.isNaN { return 0 }
    let minF = Float(Int32.min)
    let maxF = Float(Int32.max - 127) // 2147483520.0
    return Int32(min(max(f, minF), maxF))
}

private func floatToUInt32(_ f: Float) -> UInt32 {
    if f.isNaN { return 0 }
    let maxF = Float(UInt32.max - 255) // 4294967040.0
    return UInt32(min(max(f, Float(0)), maxF))
}

private func halfToInt32(_ h: Float16) -> Int32 {
    if h.isNaN { return 0 }
    let maxH: Float16 = 65504.0
    let minH: Float16 = -65504.0
    return Int32(min(max(h, minH), maxH))
}

private func halfToUInt32(_ h: Float16) -> UInt32 {
    if h.isNaN { return 0 }
    let maxH: Float16 = 65504.0
    return UInt32(min(max(h, Float16(0)), maxH))
}

private func doubleToInt32(_ d: Double) -> Int32 {
    if d.isNaN { return 0 }
    return Int32(min(max(d, Double(Int32.min)), Double(Int32.max)))
}

private func doubleToUInt32(_ d: Double) -> UInt32 {
    if d.isNaN { return 0 }
    return UInt32(min(max(d, 0.0), Double(UInt32.max)))
}

private func staticCastTo(_ target: PrimitiveKind, _ value: ConstantValue) throws(ConstantError) -> ConstantValue {
    switch target {
    case .bool:
        switch value {
        case .bool(let v): return .bool(v)
        case .i32(let v): return .bool(v != 0)
        case .u32(let v): return .bool(v != 0)
        case .abstractInt(let v): return .bool(v != 0)
        case .f32(let v): return .bool(v != 0)
        case .f16(let v): return .bool(v != 0)
        case .abstractFloat(let v): return .bool(v != 0)
        default: preconditionFailure("Unexpected scalar for bool cast")
        }
    case .i32:
        switch value {
        case .bool(let v): return .i32(v ? 1 : 0)
        case .i32(let v): return .i32(v)
        case .u32(let v): return .i32(Int32(bitPattern: v))
        case .abstractInt(let v):
            guard let i = Int32(exactly: v) else {
                throw ConstantError("value \(v) cannot be represented as 'i32'")
            }
            return .i32(i)
        case .f32(let v): return .i32(floatToInt32(v))
        case .f16(let v): return .i32(halfToInt32(v))
        case .abstractFloat(let v): return .i32(doubleToInt32(v))
        default: preconditionFailure("Unexpected scalar for i32 cast")
        }
    case .u32:
        switch value {
        case .bool(let v): return .u32(v ? 1 : 0)
        case .i32(let v): return .u32(UInt32(bitPattern: v))
        case .u32(let v): return .u32(v)
        case .abstractInt(let v):
            guard let u = UInt32(exactly: v) else {
                throw ConstantError("value \(v) cannot be represented as 'u32'")
            }
            return .u32(u)
        case .f32(let v): return .u32(floatToUInt32(v))
        case .f16(let v): return .u32(halfToUInt32(v))
        case .abstractFloat(let v): return .u32(doubleToUInt32(v))
        default: preconditionFailure("Unexpected scalar for u32 cast")
        }
    case .abstractInt:
        switch value {
        case .bool(let v): return .abstractInt(v ? 1 : 0)
        case .i32(let v): return .abstractInt(Int64(v))
        case .u32(let v): return .abstractInt(Int64(v))
        case .abstractInt(let v): return .abstractInt(v)
        case .f32(let v): return .abstractInt(Int64(v))
        case .f16(let v): return .abstractInt(Int64(v))
        case .abstractFloat(let v): return .abstractInt(Int64(v))
        default: preconditionFailure("Unexpected scalar for abstractInt cast")
        }
    case .f32:
        switch value {
        case .bool(let v): return .f32(v ? 1 : 0)
        case .i32(let v): return .f32(Float(v))
        case .u32(let v): return .f32(Float(v))
        case .abstractInt(let v):
            guard let f = convertFloatToF32(Double(v)) else {
                throw ConstantError("value \(v) cannot be represented as 'f32'")
            }
            return .f32(f)
        case .f32(let v): return .f32(v)
        case .f16(let v): return .f32(Float(v))
        case .abstractFloat(let v):
            guard let f = convertFloatToF32(v) else {
                throw ConstantError("value \(v) cannot be represented as 'f32'")
            }
            return .f32(f)
        default: preconditionFailure("Unexpected scalar for f32 cast")
        }
    case .f16:
        switch value {
        case .bool(let v): return .f16(v ? 1 : 0)
        case .i32(let v): return .f16(Float16(v))
        case .u32(let v): return .f16(Float16(v))
        case .abstractInt(let v):
            guard let h = convertFloatToF16(Double(v)) else {
                throw ConstantError("value \(v) cannot be represented as 'f16'")
            }
            return .f16(h)
        case .f32(let v): return .f16(Float16(v))
        case .f16(let v): return .f16(v)
        case .abstractFloat(let v):
            guard let h = convertFloatToF16(v) else {
                throw ConstantError("value \(v) cannot be represented as 'f16'")
            }
            return .f16(h)
        default: preconditionFailure("Unexpected scalar for f16 cast")
        }
    case .abstractFloat:
        switch value {
        case .bool(let v): return .abstractFloat(v ? 1 : 0)
        case .i32(let v): return .abstractFloat(Double(v))
        case .u32(let v): return .abstractFloat(Double(v))
        case .abstractInt(let v): return .abstractFloat(Double(v))
        case .f32(let v): return .abstractFloat(Double(v))
        case .f16(let v): return .abstractFloat(Double(v))
        case .abstractFloat(let v): return .abstractFloat(v)
        default: preconditionFailure("Unexpected scalar for abstractFloat cast")
        }
    default:
        preconditionFailure("Unsupported target primitive for staticCastTo: \(target)")
    }
}

private func staticCastToType(_ targetType: WGSLType, _ value: ConstantValue) throws(ConstantError) -> ConstantValue {
    guard case .primitive(let p) = targetType.kind else {
        preconditionFailure("Expected primitive target type")
    }
    return try staticCastTo(p, value)
}

private func bitwiseCastScalarTo(_ targetType: WGSLType, _ value: ConstantValue) -> ConstantValue {
    guard case .primitive(let p) = targetType.kind else {
        preconditionFailure("Expected primitive target type")
    }
    switch p {
    case .i32:
        switch value {
        case .i32(let v): return .i32(v)
        case .u32(let v): return .i32(Int32(bitPattern: v))
        case .f32(let v): return .i32(Int32(bitPattern: v.bitPattern))
        default: preconditionFailure("Unexpected value for 32-bit bitcast")
        }
    case .u32:
        switch value {
        case .i32(let v): return .u32(UInt32(bitPattern: v))
        case .u32(let v): return .u32(v)
        case .f32(let v): return .u32(v.bitPattern)
        default: preconditionFailure("Unexpected value for 32-bit bitcast")
        }
    case .f32:
        switch value {
        case .i32(let v): return .f32(Float(bitPattern: UInt32(bitPattern: v)))
        case .u32(let v): return .f32(Float(bitPattern: v))
        case .f32(let v): return .f32(v)
        default: preconditionFailure("Unexpected value for 32-bit bitcast")
        }
    case .f16:
        if case .f16(let v) = value { return .f16(v) }
        preconditionFailure("Unexpected value for 16-bit bitcast")
    default:
        preconditionFailure("Unsupported bitcast target \(p)")
    }
}

private func floatUnaryOp(
    _ arguments: [ConstantValue],
    _ dFn: (Double) -> Double,
    _ fFn: (Float) -> Float
) throws(ConstantError) -> ConstantValue {
    try scalarOrVector1(arguments[0]) { arg throws(ConstantError) in
        switch arg {
        case .f32(let v): .f32(fFn(v))
        case .f16(let v): .f16(Float16(fFn(Float(v))))
        case .abstractFloat(let v): .abstractFloat(dFn(v))
        default: preconditionFailure("Expected float constant")
        }
    }
}

// MARK: - Arithmetic Operators

func constantAdd(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    if case .matrix(let left) = arguments[0], case .matrix(let right) = arguments[1] {
        guard let resultType, case .matrix(let elemType, _, _) = resultType.kind else { preconditionFailure() }
        var elems: [ConstantValue] = []
        elems.reserveCapacity(left.elements.count)
        for i in 0..<left.elements.count {
            elems.append(try constantAdd(elemType, [left.elements[i], right.elements[i]]))
        }
        return .matrix(ConstantMatrix(columns: left.columns, rows: left.rows, elements: elems))
    }

    return try scalarOrVector2(arguments[0], arguments[1]) { l, r throws(ConstantError) in
        switch (l, r) {
        case (.i32(let a), .i32(let b)):
            return .i32(a &+ b)
        case (.u32(let a), .u32(let b)):
            return .u32(a &+ b)
        case (.abstractInt(let a), .abstractInt(let b)):
            let (res, overflow) = a.addingReportingOverflow(b)
            if overflow { throw ConstantError("addition overflow") }
            return .abstractInt(res)
        case (.f32(let a), .f32(let b)):
            let res = a + b
            if !res.isFinite { throw ConstantError("addition overflow") }
            return .f32(res)
        case (.f16(let a), .f16(let b)):
            let res = a + b
            if !res.isFinite { throw ConstantError("addition overflow") }
            return .f16(res)
        case (.abstractFloat(let a), .abstractFloat(let b)):
            let res = a + b
            if !res.isFinite { throw ConstantError("addition overflow") }
            return .abstractFloat(res)
        default:
            preconditionFailure("Type mismatch in constantAdd")
        }
    }
}

func constantMinus(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    if arguments.count == 1 {
        return try scalarOrVector1(arguments[0]) { arg throws(ConstantError) in
            switch arg {
            case .i32(let a): return .i32(0 &- a)
            case .u32(let a): return .u32(0 &- a)
            case .abstractInt(let a): return .abstractInt(0 &- a)
            case .f32(let a): return .f32(-a)
            case .f16(let a): return .f16(-a)
            case .abstractFloat(let a): return .abstractFloat(-a)
            default: preconditionFailure("Type mismatch in unary constantMinus")
            }
        }
    }

    if case .matrix(let left) = arguments[0], case .matrix(let right) = arguments[1] {
        guard let resultType, case .matrix(let elemType, _, _) = resultType.kind else { preconditionFailure() }
        var elems: [ConstantValue] = []
        elems.reserveCapacity(left.elements.count)
        for i in 0..<left.elements.count {
            elems.append(try constantMinus(elemType, [left.elements[i], right.elements[i]]))
        }
        return .matrix(ConstantMatrix(columns: left.columns, rows: left.rows, elements: elems))
    }

    return try scalarOrVector2(arguments[0], arguments[1]) { l, r throws(ConstantError) in
        switch (l, r) {
        case (.i32(let a), .i32(let b)):
            return .i32(a &- b)
        case (.u32(let a), .u32(let b)):
            return .u32(a &- b)
        case (.abstractInt(let a), .abstractInt(let b)):
            let (res, overflow) = a.subtractingReportingOverflow(b)
            if overflow { throw ConstantError("subtraction overflow") }
            return .abstractInt(res)
        case (.f32(let a), .f32(let b)):
            let res = a - b
            if !res.isFinite { throw ConstantError("subtraction overflow") }
            return .f32(res)
        case (.f16(let a), .f16(let b)):
            let res = a - b
            if !res.isFinite { throw ConstantError("subtraction overflow") }
            return .f16(res)
        case (.abstractFloat(let a), .abstractFloat(let b)):
            let res = a - b
            if !res.isFinite { throw ConstantError("subtraction overflow") }
            return .abstractFloat(res)
        default:
            preconditionFailure("Type mismatch in constantMinus")
        }
    }
}

func constantMultiply(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    let leftMatrix: ConstantMatrix? = if case .matrix(let m) = arguments[0] { m } else { nil }
    let rightMatrix: ConstantMatrix? = if case .matrix(let m) = arguments[1] { m } else { nil }

    if let lm = leftMatrix, let rm = rightMatrix {
        guard let resultType, case .matrix(let elemType, _, _) = resultType.kind else { preconditionFailure() }
        var elems = Array(repeating: zeroValue(for: elemType), count: rm.columns * lm.rows)
        for i in 0..<rm.columns {
            for j in 0..<lm.rows {
                var value = zeroValue(for: elemType)
                for k in 0..<lm.columns {
                    let prod = try constantMultiply(elemType, [lm.elements[k * lm.rows + j], rm.elements[i * rm.rows + k]])
                    value = try constantAdd(elemType, [value, prod])
                }
                elems[i * lm.rows + j] = value
            }
        }
        return .matrix(ConstantMatrix(columns: rm.columns, rows: lm.rows, elements: elems))
    }

    if let matrix = leftMatrix ?? rightMatrix {
        guard let resultType else { preconditionFailure() }
        if case .vector(let rv) = arguments[1], let lm = leftMatrix {
            guard case .vector(let elemType, _) = resultType.kind else { preconditionFailure() }
            var out: [ConstantValue] = []
            out.reserveCapacity(lm.rows)
            for i in 0..<lm.rows {
                var rowVec: [ConstantValue] = []
                rowVec.reserveCapacity(lm.columns)
                for j in 0..<lm.columns {
                    rowVec.append(lm.elements[j * lm.rows + i])
                }
                out.append(try constantDot(elemType, [.vector(ConstantVector(elements: rowVec)), .vector(rv)]))
            }
            return .vector(ConstantVector(elements: out))
        }
        if case .vector(let lv) = arguments[0], let rm = rightMatrix {
            guard case .vector(let elemType, _) = resultType.kind else { preconditionFailure() }
            var out: [ConstantValue] = []
            out.reserveCapacity(rm.columns)
            for i in 0..<rm.columns {
                var colVec: [ConstantValue] = []
                colVec.reserveCapacity(rm.rows)
                for j in 0..<rm.rows {
                    colVec.append(rm.elements[i * rm.rows + j])
                }
                out.append(try constantDot(elemType, [.vector(lv), .vector(ConstantVector(elements: colVec))]))
            }
            return .vector(ConstantVector(elements: out))
        }

        let scalar = leftMatrix != nil ? arguments[1] : arguments[0]
        guard case .matrix(let elemType, _, _) = resultType.kind else { preconditionFailure() }
        var elems: [ConstantValue] = []
        elems.reserveCapacity(matrix.elements.count)
        for e in matrix.elements {
            elems.append(try constantMultiply(elemType, [e, scalar]))
        }
        return .matrix(ConstantMatrix(columns: matrix.columns, rows: matrix.rows, elements: elems))
    }

    return try scalarOrVector2(arguments[0], arguments[1]) { l, r throws(ConstantError) in
        switch (l, r) {
        case (.i32(let a), .i32(let b)):
            return .i32(a &* b)
        case (.u32(let a), .u32(let b)):
            return .u32(a &* b)
        case (.abstractInt(let a), .abstractInt(let b)):
            let (res, overflow) = a.multipliedReportingOverflow(by: b)
            if overflow { throw ConstantError("multiply overflow") }
            return .abstractInt(res)
        case (.f32(let a), .f32(let b)):
            let res = a * b
            if !res.isFinite { throw ConstantError("multiply overflow") }
            return .f32(res)
        case (.f16(let a), .f16(let b)):
            let res = a * b
            if !res.isFinite { throw ConstantError("multiply overflow") }
            return .f16(res)
        case (.abstractFloat(let a), .abstractFloat(let b)):
            let res = a * b
            if !res.isFinite { throw ConstantError("multiply overflow") }
            return .abstractFloat(res)
        default:
            preconditionFailure("Type mismatch in constantMultiply")
        }
    }
}

func constantDivide(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector2(arguments[0], arguments[1]) { l, r throws(ConstantError) in
        switch (l, r) {
        case (.i32(let a), .i32(let b)):
            if b == 0 { throw ConstantError("invalid division by zero") }
            if a == Int32.min && b == -1 { throw ConstantError("invalid division overflow") }
            return .i32(a / b)
        case (.u32(let a), .u32(let b)):
            if b == 0 { throw ConstantError("invalid division by zero") }
            return .u32(a / b)
        case (.abstractInt(let a), .abstractInt(let b)):
            if b == 0 { throw ConstantError("invalid division by zero") }
            if a == Int64.min && b == -1 { throw ConstantError("invalid division overflow") }
            return .abstractInt(a / b)
        case (.f32(let a), .f32(let b)):
            return .f32(a / b)
        case (.f16(let a), .f16(let b)):
            return .f16(a / b)
        case (.abstractFloat(let a), .abstractFloat(let b)):
            return .abstractFloat(a / b)
        default:
            preconditionFailure("Type mismatch in constantDivide")
        }
    }
}

func constantModulo(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector2(arguments[0], arguments[1]) { l, r throws(ConstantError) in
        switch (l, r) {
        case (.i32(let a), .i32(let b)):
            if b == 0 { throw ConstantError("invalid modulo by zero") }
            if a == Int32.min && b == -1 { throw ConstantError("invalid modulo overflow") }
            return .i32(a % b)
        case (.u32(let a), .u32(let b)):
            if b == 0 { throw ConstantError("invalid modulo by zero") }
            return .u32(a % b)
        case (.abstractInt(let a), .abstractInt(let b)):
            if b == 0 { throw ConstantError("invalid modulo by zero") }
            if a == Int64.min && b == -1 { throw ConstantError("invalid modulo overflow") }
            return .abstractInt(a % b)
        case (.f32(let a), .f32(let b)):
            return .f32(fmodf(a, b))
        case (.f16(let a), .f16(let b)):
            return .f16(Float16(fmodf(Float(a), Float(b))))
        case (.abstractFloat(let a), .abstractFloat(let b)):
            return .abstractFloat(fmod(a, b))
        default:
            preconditionFailure("Type mismatch in constantModulo")
        }
    }
}

// MARK: - Comparison Operations

func constantEqual(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector2(arguments[0], arguments[1]) { l, r throws(ConstantError) in
        switch (l, r) {
        case (.bool(let a), .bool(let b)): .bool(a == b)
        case (.i32(let a), .i32(let b)): .bool(a == b)
        case (.u32(let a), .u32(let b)): .bool(a == b)
        case (.abstractInt(let a), .abstractInt(let b)): .bool(a == b)
        case (.f32(let a), .f32(let b)): .bool(a == b)
        case (.f16(let a), .f16(let b)): .bool(a == b)
        case (.abstractFloat(let a), .abstractFloat(let b)): .bool(a == b)
        default: preconditionFailure("Type mismatch in constantEqual")
        }
    }
}

func constantNotEqual(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector2(arguments[0], arguments[1]) { l, r throws(ConstantError) in
        switch (l, r) {
        case (.bool(let a), .bool(let b)): .bool(a != b)
        case (.i32(let a), .i32(let b)): .bool(a != b)
        case (.u32(let a), .u32(let b)): .bool(a != b)
        case (.abstractInt(let a), .abstractInt(let b)): .bool(a != b)
        case (.f32(let a), .f32(let b)): .bool(a != b)
        case (.f16(let a), .f16(let b)): .bool(a != b)
        case (.abstractFloat(let a), .abstractFloat(let b)): .bool(a != b)
        default: preconditionFailure("Type mismatch in constantNotEqual")
        }
    }
}

func constantLt(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector2(arguments[0], arguments[1]) { l, r throws(ConstantError) in
        switch (l, r) {
        case (.i32(let a), .i32(let b)): .bool(a < b)
        case (.u32(let a), .u32(let b)): .bool(a < b)
        case (.abstractInt(let a), .abstractInt(let b)): .bool(a < b)
        case (.f32(let a), .f32(let b)): .bool(a < b)
        case (.f16(let a), .f16(let b)): .bool(a < b)
        case (.abstractFloat(let a), .abstractFloat(let b)): .bool(a < b)
        default: preconditionFailure("Type mismatch in constantLt")
        }
    }
}

func constantLtEq(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector2(arguments[0], arguments[1]) { l, r throws(ConstantError) in
        switch (l, r) {
        case (.i32(let a), .i32(let b)): .bool(a <= b)
        case (.u32(let a), .u32(let b)): .bool(a <= b)
        case (.abstractInt(let a), .abstractInt(let b)): .bool(a <= b)
        case (.f32(let a), .f32(let b)): .bool(a <= b)
        case (.f16(let a), .f16(let b)): .bool(a <= b)
        case (.abstractFloat(let a), .abstractFloat(let b)): .bool(a <= b)
        default: preconditionFailure("Type mismatch in constantLtEq")
        }
    }
}

func constantGt(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector2(arguments[0], arguments[1]) { l, r throws(ConstantError) in
        switch (l, r) {
        case (.i32(let a), .i32(let b)): .bool(a > b)
        case (.u32(let a), .u32(let b)): .bool(a > b)
        case (.abstractInt(let a), .abstractInt(let b)): .bool(a > b)
        case (.f32(let a), .f32(let b)): .bool(a > b)
        case (.f16(let a), .f16(let b)): .bool(a > b)
        case (.abstractFloat(let a), .abstractFloat(let b)): .bool(a > b)
        default: preconditionFailure("Type mismatch in constantGt")
        }
    }
}

func constantGtEq(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector2(arguments[0], arguments[1]) { l, r throws(ConstantError) in
        switch (l, r) {
        case (.i32(let a), .i32(let b)): .bool(a >= b)
        case (.u32(let a), .u32(let b)): .bool(a >= b)
        case (.abstractInt(let a), .abstractInt(let b)): .bool(a >= b)
        case (.f32(let a), .f32(let b)): .bool(a >= b)
        case (.f16(let a), .f16(let b)): .bool(a >= b)
        case (.abstractFloat(let a), .abstractFloat(let b)): .bool(a >= b)
        default: preconditionFailure("Type mismatch in constantGtEq")
        }
    }
}

// MARK: - Logical & Bitwise Operators

func constantNot(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector1(arguments[0]) { .bool(!$0.boolValue) }
}

func constantOr(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector2(arguments[0], arguments[1]) { .bool($0.boolValue || $1.boolValue) }
}

func constantAnd(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector2(arguments[0], arguments[1]) { .bool($0.boolValue && $1.boolValue) }
}

func constantBitwiseOr(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector2(arguments[0], arguments[1]) { l, r throws(ConstantError) in
        switch (l, r) {
        case (.bool(let a), .bool(let b)): .bool(a || b)
        case (.i32(let a), .i32(let b)): .i32(a | b)
        case (.u32(let a), .u32(let b)): .u32(a | b)
        case (.abstractInt(let a), .abstractInt(let b)): .abstractInt(a | b)
        default: preconditionFailure("Type mismatch in constantBitwiseOr")
        }
    }
}

func constantBitwiseAnd(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector2(arguments[0], arguments[1]) { l, r throws(ConstantError) in
        switch (l, r) {
        case (.bool(let a), .bool(let b)): .bool(a && b)
        case (.i32(let a), .i32(let b)): .i32(a & b)
        case (.u32(let a), .u32(let b)): .u32(a & b)
        case (.abstractInt(let a), .abstractInt(let b)): .abstractInt(a & b)
        default: preconditionFailure("Type mismatch in constantBitwiseAnd")
        }
    }
}

func constantBitwiseNot(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector1(arguments[0]) { arg throws(ConstantError) in
        switch arg {
        case .i32(let a): .i32(~a)
        case .u32(let a): .u32(~a)
        case .abstractInt(let a): .abstractInt(~a)
        default: preconditionFailure("Type mismatch in constantBitwiseNot")
        }
    }
}

func constantBitwiseXor(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector2(arguments[0], arguments[1]) { l, r throws(ConstantError) in
        switch (l, r) {
        case (.i32(let a), .i32(let b)): .i32(a ^ b)
        case (.u32(let a), .u32(let b)): .u32(a ^ b)
        case (.abstractInt(let a), .abstractInt(let b)): .abstractInt(a ^ b)
        default: preconditionFailure("Type mismatch in constantBitwiseXor")
        }
    }
}

func constantBitwiseShiftLeft(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector2(arguments[0], arguments[1]) { l, r throws(ConstantError) in
        guard case .u32(let right) = r else { preconditionFailure("Shift amount must be u32") }
        switch l {
        case .i32(let left):
            if right >= 32 {
                throw ConstantError("shift left value must be less than the bit width of the shifted value, which is 32")
            }
            let mask = UInt64.max &<< (32 - (Int(right) + 1))
            let leftBits = UInt64(bitPattern: Int64(left)) & mask
            if leftBits != 0 && leftBits != mask {
                throw ConstantError("shift left overflows")
            }
            return .i32(left &<< right)

        case .u32(let left):
            if right >= 32 {
                throw ConstantError("shift left value must be less than the bit width of the shifted value, which is 32")
            }
            if right > 0 {
                let mask = UInt64.max &<< (32 - Int(right))
                if (UInt64(left) & mask) != 0 {
                    throw ConstantError("shift left overflows")
                }
            }
            return .u32(left &<< right)

        case .abstractInt(let left):
            if right >= 64 {
                if left != 0 {
                    throw ConstantError("shift left overflows")
                }
                return .abstractInt(0)
            }
            let mask = UInt64.max &<< (64 - (Int(right) + 1))
            let leftBits = UInt64(bitPattern: left) & mask
            if leftBits != 0 && leftBits != mask {
                throw ConstantError("shift left overflows")
            }
            return .abstractInt(left &<< right)

        default:
            preconditionFailure("Type mismatch in constantBitwiseShiftLeft")
        }
    }
}

func constantBitwiseShiftRight(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector2(arguments[0], arguments[1]) { l, r throws(ConstantError) in
        guard case .u32(let right) = r else { preconditionFailure("Shift amount must be u32") }
        switch l {
        case .i32(let left):
            if right >= 32 {
                throw ConstantError("shift right value must be less than the bit width of the shifted value, which is 32")
            }
            return .i32(left >> right)
        case .u32(let left):
            if right >= 32 {
                throw ConstantError("shift right value must be less than the bit width of the shifted value, which is 32")
            }
            return .u32(left >> right)
        case .abstractInt(let left):
            if right >= 64 {
                return .abstractInt(left < 0 ? -1 : 0)
            }
            return .abstractInt(left >> right)
        default:
            preconditionFailure("Type mismatch in constantBitwiseShiftRight")
        }
    }
}

// MARK: - Constructors

func constantBool(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    if arguments.isEmpty {
        guard let resultType else { preconditionFailure() }
        return zeroValue(for: resultType)
    }
    return try staticCastTo(.bool, arguments[0])
}

func constantF32(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    if arguments.isEmpty {
        guard let resultType else { preconditionFailure() }
        return zeroValue(for: resultType)
    }
    return try staticCastTo(.f32, arguments[0])
}

func constantF16(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    if arguments.isEmpty {
        guard let resultType else { preconditionFailure() }
        return zeroValue(for: resultType)
    }
    return try staticCastTo(.f16, arguments[0])
}

func constantI32(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    if arguments.isEmpty {
        guard let resultType else { preconditionFailure() }
        return zeroValue(for: resultType)
    }
    return try staticCastTo(.i32, arguments[0])
}

func constantU32(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    if arguments.isEmpty {
        guard let resultType else { preconditionFailure() }
        return zeroValue(for: resultType)
    }
    return try staticCastTo(.u32, arguments[0])
}

private func constantVectorHelper(_ resultType: WGSLType?, _ arguments: [ConstantValue], size: Int) throws(ConstantError) -> ConstantValue {
    guard let resultType, case .vector(let elemType, _) = resultType.kind else { preconditionFailure() }
    if arguments.isEmpty {
        return zeroValue(for: resultType)
    }
    if arguments.count == 1 {
        if case .vector(let v) = arguments[0] {
            var out: [ConstantValue] = []
            out.reserveCapacity(v.elements.count)
            for elem in v.elements {
                out.append(try staticCastToType(elemType, elem))
            }
            return .vector(ConstantVector(elements: out))
        }
        let converted = try staticCastToType(elemType, arguments[0])
        switch size {
        case 2: return .vector(ConstantVector(elements: [converted, converted]))
        case 3: return .vector(ConstantVector(elements: [converted, converted, converted]))
        default: return .vector(ConstantVector(elements: [converted, converted, converted, converted]))
        }
    }
    if arguments.count == size {
        if size == 4 && !arguments[0].isVector && !arguments[1].isVector && !arguments[2].isVector && !arguments[3].isVector {
            return .vector(ConstantVector(elements: [arguments[0], arguments[1], arguments[2], arguments[3]]))
        }
        if size == 3 && !arguments[0].isVector && !arguments[1].isVector && !arguments[2].isVector {
            return .vector(ConstantVector(elements: [arguments[0], arguments[1], arguments[2]]))
        }
        if size == 2 && !arguments[0].isVector && !arguments[1].isVector {
            return .vector(ConstantVector(elements: [arguments[0], arguments[1]]))
        }
    }
    var out: [ConstantValue] = []
    out.reserveCapacity(size)
    for arg in arguments {
        if case .vector(let v) = arg {
            out.append(contentsOf: v.elements)
        } else {
            out.append(arg)
        }
    }
    assert(out.count == size)
    return .vector(ConstantVector(elements: out))
}

func constantVec2(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try constantVectorHelper(resultType, arguments, size: 2)
}

func constantVec3(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try constantVectorHelper(resultType, arguments, size: 3)
}

func constantVec4(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try constantVectorHelper(resultType, arguments, size: 4)
}

private func constantMatrixHelper(
    _ resultType: WGSLType?,
    _ arguments: [ConstantValue],
    columns: Int,
    rows: Int
) throws(ConstantError) -> ConstantValue {
    guard let resultType else { preconditionFailure() }
    if arguments.isEmpty {
        return zeroValue(for: resultType)
    }
    if arguments.count == 1 {
        guard case .matrix(let elemType, _, _) = resultType.kind else { preconditionFailure() }
        let mat = arguments[0].matrixValue
        var out: [ConstantValue] = []
        out.reserveCapacity(mat.elements.count)
        for elem in mat.elements {
            out.append(try staticCastToType(elemType, elem))
        }
        return .matrix(ConstantMatrix(columns: columns, rows: rows, elements: out))
    }
    if arguments.count == columns * rows {
        return .matrix(ConstantMatrix(columns: columns, rows: rows, elements: arguments))
    }
    assert(arguments.count == columns)
    var elems: [ConstantValue] = []
    elems.reserveCapacity(columns * rows)
    for arg in arguments {
        elems.append(contentsOf: arg.vectorValue.elements)
    }
    return .matrix(ConstantMatrix(columns: columns, rows: rows, elements: elems))
}

func constantMat2x2(_ r: WGSLType?, _ a: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try constantMatrixHelper(r, a, columns: 2, rows: 2)
}
func constantMat2x3(_ r: WGSLType?, _ a: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try constantMatrixHelper(r, a, columns: 2, rows: 3)
}
func constantMat2x4(_ r: WGSLType?, _ a: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try constantMatrixHelper(r, a, columns: 2, rows: 4)
}
func constantMat3x2(_ r: WGSLType?, _ a: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try constantMatrixHelper(r, a, columns: 3, rows: 2)
}
func constantMat3x3(_ r: WGSLType?, _ a: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try constantMatrixHelper(r, a, columns: 3, rows: 3)
}
func constantMat3x4(_ r: WGSLType?, _ a: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try constantMatrixHelper(r, a, columns: 3, rows: 4)
}
func constantMat4x2(_ r: WGSLType?, _ a: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try constantMatrixHelper(r, a, columns: 4, rows: 2)
}
func constantMat4x3(_ r: WGSLType?, _ a: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try constantMatrixHelper(r, a, columns: 4, rows: 3)
}
func constantMat4x4(_ r: WGSLType?, _ a: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try constantMatrixHelper(r, a, columns: 4, rows: 4)
}

// MARK: - Logical Built-ins

func constantAll(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    let arg = arguments[0]
    if arg.isBool { return arg }
    return .bool(arg.vectorValue.elements.allSatisfy(\.boolValue))
}

func constantAny(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    let arg = arguments[0]
    if arg.isBool { return arg }
    return .bool(arg.vectorValue.elements.contains(where: \.boolValue))
}

func constantSelect(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    let f = arguments[0]
    let t = arguments[1]
    let cond = arguments[2]
    if cond.isBool { return cond.boolValue ? t : f }
    let fv = f.vectorValue.elements
    let tv = t.vectorValue.elements
    let cv = cond.vectorValue.elements
    var out: [ConstantValue] = []
    out.reserveCapacity(cv.count)
    for i in 0..<cv.count {
        out.append(cv[i].boolValue ? tv[i] : fv[i])
    }
    return .vector(ConstantVector(elements: out))
}

// MARK: - Numeric Built-ins

func constantAcos(_ r: WGSLType?, _ a: [ConstantValue]) throws(ConstantError) -> ConstantValue { try floatUnaryOp(a, acos, acosf) }
func constantAsin(_ r: WGSLType?, _ a: [ConstantValue]) throws(ConstantError) -> ConstantValue { try floatUnaryOp(a, asin, asinf) }
func constantAtan(_ r: WGSLType?, _ a: [ConstantValue]) throws(ConstantError) -> ConstantValue { try floatUnaryOp(a, atan, atanf) }
func constantCos(_ r: WGSLType?, _ a: [ConstantValue]) throws(ConstantError) -> ConstantValue { try floatUnaryOp(a, cos, cosf) }
func constantSin(_ r: WGSLType?, _ a: [ConstantValue]) throws(ConstantError) -> ConstantValue { try floatUnaryOp(a, sin, sinf) }
func constantTan(_ r: WGSLType?, _ a: [ConstantValue]) throws(ConstantError) -> ConstantValue { try floatUnaryOp(a, tan, tanf) }
func constantAcosh(_ r: WGSLType?, _ a: [ConstantValue]) throws(ConstantError) -> ConstantValue { try floatUnaryOp(a, acosh, acoshf) }
func constantAsinh(_ r: WGSLType?, _ a: [ConstantValue]) throws(ConstantError) -> ConstantValue { try floatUnaryOp(a, asinh, asinhf) }
func constantAtanh(_ r: WGSLType?, _ a: [ConstantValue]) throws(ConstantError) -> ConstantValue { try floatUnaryOp(a, atanh, atanhf) }
func constantCosh(_ r: WGSLType?, _ a: [ConstantValue]) throws(ConstantError) -> ConstantValue { try floatUnaryOp(a, cosh, coshf) }
func constantSinh(_ r: WGSLType?, _ a: [ConstantValue]) throws(ConstantError) -> ConstantValue { try floatUnaryOp(a, sinh, sinhf) }
func constantTanh(_ r: WGSLType?, _ a: [ConstantValue]) throws(ConstantError) -> ConstantValue { try floatUnaryOp(a, tanh, tanhf) }
func constantCeil(_ r: WGSLType?, _ a: [ConstantValue]) throws(ConstantError) -> ConstantValue { try floatUnaryOp(a, ceil, ceilf) }
func constantExp(_ r: WGSLType?, _ a: [ConstantValue]) throws(ConstantError) -> ConstantValue { try floatUnaryOp(a, exp, expf) }
func constantExp2(_ r: WGSLType?, _ a: [ConstantValue]) throws(ConstantError) -> ConstantValue { try floatUnaryOp(a, exp2, exp2f) }
func constantFloor(_ r: WGSLType?, _ a: [ConstantValue]) throws(ConstantError) -> ConstantValue { try floatUnaryOp(a, floor, floorf) }
func constantLog(_ r: WGSLType?, _ a: [ConstantValue]) throws(ConstantError) -> ConstantValue { try floatUnaryOp(a, log, logf) }
func constantLog2(_ r: WGSLType?, _ a: [ConstantValue]) throws(ConstantError) -> ConstantValue { try floatUnaryOp(a, log2, log2f) }
func constantRound(_ r: WGSLType?, _ a: [ConstantValue]) throws(ConstantError) -> ConstantValue { try floatUnaryOp(a, rint, rintf) }
func constantSqrt(_ r: WGSLType?, _ a: [ConstantValue]) throws(ConstantError) -> ConstantValue { try floatUnaryOp(a, sqrt, sqrtf) }
func constantTrunc(_ r: WGSLType?, _ a: [ConstantValue]) throws(ConstantError) -> ConstantValue { try floatUnaryOp(a, trunc, truncf) }

func constantAbs(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector1(arguments[0]) { arg throws(ConstantError) in
        switch arg {
        case .i32(let v): .i32(v < 0 ? (0 &- v) : v)
        case .u32(let v): .u32(v)
        case .abstractInt(let v): .abstractInt(v < 0 ? (0 &- v) : v)
        case .f32(let v): .f32(abs(v))
        case .f16(let v): .f16(abs(v))
        case .abstractFloat(let v): .abstractFloat(abs(v))
        default: preconditionFailure("Type mismatch in constantAbs")
        }
    }
}

func constantAtan2(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector2(arguments[0], arguments[1]) { l, r throws(ConstantError) in
        switch (l, r) {
        case (.f32(let a), .f32(let b)): .f32(atan2f(a, b))
        case (.f16(let a), .f16(let b)): .f16(Float16(atan2f(Float(a), Float(b))))
        case (.abstractFloat(let a), .abstractFloat(let b)): .abstractFloat(atan2(a, b))
        default: preconditionFailure("Type mismatch in constantAtan2")
        }
    }
}

func constantClamp(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector3(arguments[0], arguments[1], arguments[2]) { e, lo, hi throws(ConstantError) in
        switch (e, lo, hi) {
        case (.i32(let ev), .i32(let lov), .i32(let hiv)):
            if lov > hiv { throw ConstantError("clamp called with low (\(lov)) greater than high (\(hiv))") }
            return .i32(min(max(ev, lov), hiv))
        case (.u32(let ev), .u32(let lov), .u32(let hiv)):
            if lov > hiv { throw ConstantError("clamp called with low (\(lov)) greater than high (\(hiv))") }
            return .u32(min(max(ev, lov), hiv))
        case (.abstractInt(let ev), .abstractInt(let lov), .abstractInt(let hiv)):
            if lov > hiv { throw ConstantError("clamp called with low (\(lov)) greater than high (\(hiv))") }
            return .abstractInt(min(max(ev, lov), hiv))
        case (.f32(let ev), .f32(let lov), .f32(let hiv)):
            if lov > hiv { throw ConstantError("clamp called with low (\(lov)) greater than high (\(hiv))") }
            return .f32(min(max(ev, lov), hiv))
        case (.f16(let ev), .f16(let lov), .f16(let hiv)):
            if lov > hiv { throw ConstantError("clamp called with low (\(lov)) greater than high (\(hiv))") }
            return .f16(min(max(ev, lov), hiv))
        case (.abstractFloat(let ev), .abstractFloat(let lov), .abstractFloat(let hiv)):
            if lov > hiv { throw ConstantError("clamp called with low (\(lov)) greater than high (\(hiv))") }
            return .abstractFloat(min(max(ev, lov), hiv))
        default:
            preconditionFailure("Type mismatch in constantClamp")
        }
    }
}

func constantCountLeadingZeros(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector1(arguments[0]) { arg throws(ConstantError) in
        switch arg {
        case .i32(let v): .i32(Int32(UInt32(bitPattern: v).leadingZeroBitCount))
        case .u32(let v): .u32(UInt32(v.leadingZeroBitCount))
        default: preconditionFailure("Type mismatch in constantCountLeadingZeros")
        }
    }
}

func constantCountOneBits(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector1(arguments[0]) { arg throws(ConstantError) in
        switch arg {
        case .i32(let v): .i32(Int32(UInt32(bitPattern: v).nonzeroBitCount))
        case .u32(let v): .u32(UInt32(v.nonzeroBitCount))
        default: preconditionFailure("Type mismatch in constantCountOneBits")
        }
    }
}

func constantCountTrailingZeros(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector1(arguments[0]) { arg throws(ConstantError) in
        switch arg {
        case .i32(let v): .i32(Int32(UInt32(bitPattern: v).trailingZeroBitCount))
        case .u32(let v): .u32(UInt32(v.trailingZeroBitCount))
        default: preconditionFailure("Type mismatch in constantCountTrailingZeros")
        }
    }
}

private func crossProduct<T: FloatingPoint>(_ u0: T, _ u1: T, _ u2: T, _ v0: T, _ v1: T, _ v2: T) throws(ConstantError) -> (T, T, T) {
    func prod(_ a: T, _ b: T) throws(ConstantError) -> T {
        let r = a * b
        if !r.isFinite { throw ConstantError("cross overflow") }
        return r
    }
    let p0 = try prod(u1, v2)
    let p1 = try prod(u2, v1)
    let p2 = try prod(u2, v0)
    let p3 = try prod(u0, v2)
    let p4 = try prod(u0, v1)
    let p5 = try prod(u1, v0)
    return (p0 - p1, p2 - p3, p4 - p5)
}

func constantCross(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    let lhs = arguments[0].vectorValue.elements
    let rhs = arguments[1].vectorValue.elements
    switch lhs[0] {
    case .f32(let u0):
        guard case .f32(let u1) = lhs[1], case .f32(let u2) = lhs[2],
            case .f32(let v0) = rhs[0], case .f32(let v1) = rhs[1], case .f32(let v2) = rhs[2]
        else { preconditionFailure() }
        let (x, y, z) = try crossProduct(u0, u1, u2, v0, v1, v2)
        return .vector(ConstantVector(elements: [.f32(x), .f32(y), .f32(z)]))
    case .f16(let u0):
        guard case .f16(let u1) = lhs[1], case .f16(let u2) = lhs[2],
            case .f16(let v0) = rhs[0], case .f16(let v1) = rhs[1], case .f16(let v2) = rhs[2]
        else { preconditionFailure() }
        let (x, y, z) = try crossProduct(u0, u1, u2, v0, v1, v2)
        return .vector(ConstantVector(elements: [.f16(x), .f16(y), .f16(z)]))
    case .abstractFloat(let u0):
        guard case .abstractFloat(let u1) = lhs[1], case .abstractFloat(let u2) = lhs[2],
            case .abstractFloat(let v0) = rhs[0], case .abstractFloat(let v1) = rhs[1], case .abstractFloat(let v2) = rhs[2]
        else { preconditionFailure() }
        let (x, y, z) = try crossProduct(u0, u1, u2, v0, v1, v2)
        return .vector(ConstantVector(elements: [.abstractFloat(x), .abstractFloat(y), .abstractFloat(z)]))
    default:
        preconditionFailure("Type mismatch in constantCross")
    }
}

func constantDegrees(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    let factor = 180.0 / Double.pi
    return try scalarOrVector1(arguments[0]) { arg throws(ConstantError) in
        switch arg {
        case .f32(let v): .f32(Float(Double(v) * factor))
        case .f16(let v): .f16(Float16(Double(v) * factor))
        case .abstractFloat(let v): .abstractFloat(v * factor)
        default: preconditionFailure("Type mismatch in constantDegrees")
        }
    }
}

private func solveDet2<T: FloatingPoint>(_ a: T, _ b: T, _ c: T, _ d: T) -> T {
    a * d - b * c
}

private func solveDet3<T: FloatingPoint>(
    _ a: T,
    _ b: T,
    _ c: T,
    _ d: T,
    _ e: T,
    _ f: T,
    _ g: T,
    _ h: T,
    _ i: T
) -> T {
    a * e * i + b * f * g + c * d * h - c * e * g - b * d * i - a * f * h
}

private func solveDet4<T: FloatingPoint>(
    _ a: T,
    _ b: T,
    _ c: T,
    _ d: T,
    _ e: T,
    _ f: T,
    _ g: T,
    _ h: T,
    _ i: T,
    _ j: T,
    _ k: T,
    _ l: T,
    _ m: T,
    _ n: T,
    _ o: T,
    _ p: T
) -> T {
    a * solveDet3(f, g, h, j, k, l, n, o, p)
        - b * solveDet3(e, g, h, i, k, l, m, o, p)
        + c * solveDet3(e, f, h, i, j, l, m, n, p)
        - d * solveDet3(e, f, g, i, j, k, m, n, o)
}

private func computeDeterminant<T: FloatingPoint>(_ cols: Int, _ e: [T]) -> T {
    switch cols {
    case 2:
        return solveDet2(e[0], e[2], e[1], e[3])
    case 3:
        return solveDet3(
            e[0],
            e[3],
            e[6],
            e[1],
            e[4],
            e[7],
            e[2],
            e[5],
            e[8]
        )
    case 4:
        return solveDet4(
            e[0],
            e[4],
            e[8],
            e[12],
            e[1],
            e[5],
            e[9],
            e[13],
            e[2],
            e[6],
            e[10],
            e[14],
            e[3],
            e[7],
            e[11],
            e[15]
        )
    default:
        preconditionFailure("Invalid matrix size for determinant")
    }
}

func constantDeterminant(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    let mat = arguments[0].matrixValue
    switch mat.elements[0] {
    case .f32:
        let vals = mat.elements.map {
            if case .f32(let v) = $0 { return v }
            preconditionFailure()
        }
        return .f32(computeDeterminant(mat.columns, vals))
    case .f16:
        let vals = mat.elements.map {
            if case .f16(let v) = $0 { return v }
            preconditionFailure()
        }
        return .f16(computeDeterminant(mat.columns, vals))
    case .abstractFloat:
        let vals = mat.elements.map {
            if case .abstractFloat(let v) = $0 { return v }
            preconditionFailure()
        }
        return .abstractFloat(computeDeterminant(mat.columns, vals))
    default:
        preconditionFailure("Type mismatch in constantDeterminant")
    }
}

func constantDistance(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    let diff = try constantMinus(nil, arguments)
    return try constantLength(resultType, [diff])
}

func constantDot(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    let prod = try constantMultiply(resultType, arguments)
    guard let resultType else { preconditionFailure() }
    var result = zeroValue(for: resultType)
    for elem in prod.vectorValue.elements {
        result = try constantAdd(resultType, [result, elem])
    }
    return result
}

func constantDot4U8Packed(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    guard case .u32(let a) = arguments[0], case .u32(let b) = arguments[1] else { preconditionFailure() }
    var total: UInt32 = 0
    for shift: UInt32 in [0, 8, 16, 24] {
        let la = (a >> shift) & 0xFF
        let rb = (b >> shift) & 0xFF
        total &+= la &* rb
    }
    return .u32(total)
}

func constantDot4I8Packed(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    guard case .u32(let a) = arguments[0], case .u32(let b) = arguments[1] else { preconditionFailure() }
    var total: Int32 = 0
    for shift: UInt32 in [0, 8, 16, 24] {
        let la = Int32(Int8(bitPattern: UInt8(truncatingIfNeeded: a >> shift)))
        let rb = Int32(Int8(bitPattern: UInt8(truncatingIfNeeded: b >> shift)))
        total &+= la &* rb
    }
    return .i32(total)
}

func constantLength(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    let arg = arguments[0]
    if !arg.isVector {
        return try constantAbs(resultType, arguments)
    }
    guard let resultType else { preconditionFailure() }
    var sum = zeroValue(for: resultType)
    for elem in arg.vectorValue.elements {
        let sq = try constantMultiply(resultType, [elem, elem])
        sum = try constantAdd(resultType, [sum, sq])
    }
    return try constantSqrt(resultType, [sum])
}

private func validateBitOffsetAndCountValues(_ offset: UInt64, _ count: UInt64) -> String? {
    let bitWidth: UInt64 = 32
    if offset + count > bitWidth {
        return "the sum of offset (\(offset)) and count (\(count)) must be at most the bit width of the operand, which is \(bitWidth)"
    }
    return nil
}

func constantExtractBits(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    guard case .u32(let offset) = arguments[1], case .u32(let count) = arguments[2] else { preconditionFailure() }
    if let err = validateBitOffsetAndCountValues(UInt64(offset), UInt64(count)) {
        throw ConstantError(err)
    }

    let o = min(offset, 32)
    let c = min(count, 32 - o)

    return try scalarOrVector1(arguments[0]) { e throws(ConstantError) in
        switch e {
        case .i32(let v):
            if c == 0 { return .i32(0) }
            if c == 32 { return .i32(v) }
            let srcMask: UInt32 = ((UInt32(1) << c) - 1) << o
            var res: UInt32 = (UInt32(bitPattern: v) & srcMask) >> o
            if (res & (UInt32(1) << (c - 1))) != 0 {
                let dstMask = srcMask >> o
                res |= ~dstMask
            }
            return .i32(Int32(bitPattern: res))
        case .u32(let v):
            if c == 0 { return .u32(0) }
            if c == 32 { return .u32(v) }
            let srcMask: UInt32 = ((UInt32(1) << c) - 1) << o
            return .u32((v & srcMask) >> o)
        default:
            preconditionFailure("Type mismatch in constantExtractBits")
        }
    }
}

func constantFaceForward(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    guard let resultType, case .vector(let elemType, _) = resultType.kind else { preconditionFailure() }
    let dot = try constantDot(elemType, [arguments[1], arguments[2]])
    let lt = try constantLt(elemType, [dot, zeroValue(for: elemType)])
    if lt.boolValue {
        return arguments[0]
    }
    return try constantMinus(resultType, [arguments[0]])
}

func constantFirstLeadingBit(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector1(arguments[0]) { e throws(ConstantError) in
        switch e {
        case .i32(let v):
            if v == 0 || v == -1 { return .i32(-1) }
            let uv = UInt32(bitPattern: v)
            let count = v < 0 ? (~uv).leadingZeroBitCount : uv.leadingZeroBitCount
            return .i32(Int32(31 - count))
        case .u32(let v):
            if v == 0 { return .u32(UInt32.max) }
            return .u32(UInt32(31 - v.leadingZeroBitCount))
        default:
            preconditionFailure("Type mismatch in constantFirstLeadingBit")
        }
    }
}

func constantFirstTrailingBit(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector1(arguments[0]) { e throws(ConstantError) in
        switch e {
        case .i32(let v):
            if v == 0 { return .i32(-1) }
            return .i32(Int32(UInt32(bitPattern: v).trailingZeroBitCount))
        case .u32(let v):
            if v == 0 { return .u32(UInt32.max) }
            return .u32(UInt32(v.trailingZeroBitCount))
        default:
            preconditionFailure("Type mismatch in constantFirstTrailingBit")
        }
    }
}

func constantFma(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    let prod = try constantMultiply(resultType, [arguments[0], arguments[1]])
    return try constantAdd(resultType, [prod, arguments[2]])
}

func constantFract(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    let fl = try constantFloor(resultType, [arguments[0]])
    return try constantMinus(resultType, [arguments[0], fl])
}

private func safeFrexp<F: BinaryFloatingPoint>(_ value: F) -> (fract: F, exp: Int32) {
    if value == 0 || !value.isFinite {
        return (value, 0)
    }
    let fract = F(sign: value.sign, exponent: -1, significand: value.significand)
    let exp = Int32(value.exponent) &+ 1
    return (fract, exp)
}

private func safeModf<F: BinaryFloatingPoint>(_ value: F) -> (fract: F, whole: F) {
    if value.isNaN {
        return (value, value)
    }
    if value.isInfinite {
        return (F(signOf: value, magnitudeOf: 0), value)
    }
    let whole = value.rounded(.towardZero)
    let diff = value - whole
    let fract = diff == 0 ? F(signOf: value, magnitudeOf: 0) : diff
    return (fract, whole)
}

func constantFrexp(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    func frexpScalar(_ value: ConstantValue) -> (ConstantValue, ConstantValue) {
        switch value {
        case .f32(let v):
            let (fr, exp) = safeFrexp(v)
            return (.f32(fr), .i32(exp))
        case .f16(let v):
            let (fr, exp) = safeFrexp(Float(v))
            return (.f16(Float16(fr)), .i32(exp))
        case .abstractFloat(let v):
            let (fr, exp) = safeFrexp(v)
            return (.abstractFloat(fr), .abstractInt(Int64(exp)))
        default:
            preconditionFailure("Type mismatch in constantFrexp")
        }
    }

    let arg = arguments[0]
    let fractVal: ConstantValue
    let expVal: ConstantValue
    if case .vector(let vec) = arg {
        var fractElems: [ConstantValue] = []
        var expElems: [ConstantValue] = []
        fractElems.reserveCapacity(vec.elements.count)
        expElems.reserveCapacity(vec.elements.count)
        for e in vec.elements {
            let (f, ex) = frexpScalar(e)
            fractElems.append(f)
            expElems.append(ex)
        }
        fractVal = .vector(ConstantVector(elements: fractElems))
        expVal = .vector(ConstantVector(elements: expElems))
    } else {
        (fractVal, expVal) = frexpScalar(arg)
    }
    return .structure(ConstantStruct(fields: ["fract": fractVal, "exp": expVal]))
}

func constantInsertBits(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    guard case .u32(let off) = arguments[2], case .u32(let cnt) = arguments[3] else { preconditionFailure() }
    if let err = validateBitOffsetAndCountValues(UInt64(off), UInt64(cnt)) {
        throw ConstantError(err)
    }

    return try scalarOrVector4(arguments[0], arguments[1], arguments[2], arguments[3]) {
        eVal,
        newbitsVal,
        offsetVal,
        countVal throws(ConstantError) in
        guard case .u32(let offsetU) = offsetVal, case .u32(let countU) = countVal else { preconditionFailure() }
        let o = min(offsetU, 32)
        let c = min(countU, 32 - o)
        if c == 0 { return eVal }
        if c == 32 { return newbitsVal }
        let mask: UInt32 = ((UInt32(1) << c) - 1) << o
        switch (eVal, newbitsVal) {
        case (.i32(let e), .i32(let nb)):
            let from = UInt32(bitPattern: nb) &<< o
            let res = (UInt32(bitPattern: e) & ~mask) | (from & mask)
            return .i32(Int32(bitPattern: res))
        case (.u32(let e), .u32(let nb)):
            let from = nb &<< o
            let res = (e & ~mask) | (from & mask)
            return .u32(res)
        default:
            preconditionFailure("Type mismatch in constantInsertBits")
        }
    }
}

func constantInverseSqrt(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector1(arguments[0]) { arg throws(ConstantError) in
        switch arg {
        case .f32(let v): .f32(Float(1.0 / Double(sqrtf(v))))
        case .f16(let v): .f16(Float16(1.0 / Double(sqrtf(Float(v)))))
        case .abstractFloat(let v): .abstractFloat(1.0 / sqrt(v))
        default: preconditionFailure("Type mismatch in constantInverseSqrt")
        }
    }
}

func constantLdexp(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector2(arguments[0], arguments[1]) { e1, e2 throws(ConstantError) in
        switch e1 {
        case .abstractFloat(let a1):
            let bias: Int64 = 1023
            let e2Val: Int64 =
                switch e2 {
                case .abstractInt(let v): v
                case .i32(let v): Int64(v)
                default: preconditionFailure()
                }
            if e2Val <= -bias { return .abstractFloat(0.0) }
            if e2Val > bias + 1 { throw ConstantError("e2 must be less than or equal to \(bias + 1)") }
            return .abstractFloat(ldexp(a1, Int32(e2Val)))
        case .f32(let f1):
            guard case .i32(let i2) = e2 else { preconditionFailure() }
            let bias: Int32 = 127
            if i2 <= -bias { return .f32(0.0) }
            if i2 > bias + 1 { throw ConstantError("e2 must be less than or equal to \(bias + 1)") }
            return .f32(ldexpf(f1, i2))
        case .f16(let h1):
            guard case .i32(let i2) = e2 else { preconditionFailure() }
            let bias: Int32 = 15
            if i2 <= -bias { return .f16(0.0) }
            if i2 > bias + 1 { throw ConstantError("e2 must be less than or equal to \(bias + 1)") }
            return .f16(Float16(ldexpf(Float(h1), i2)))
        default:
            preconditionFailure("Type mismatch in constantLdexp")
        }
    }
}

func constantMax(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector2(arguments[0], arguments[1]) { l, r throws(ConstantError) in
        switch (l, r) {
        case (.i32(let a), .i32(let b)): .i32(max(a, b))
        case (.u32(let a), .u32(let b)): .u32(max(a, b))
        case (.abstractInt(let a), .abstractInt(let b)): .abstractInt(max(a, b))
        case (.f32(let a), .f32(let b)): .f32(max(a, b))
        case (.f16(let a), .f16(let b)): .f16(max(a, b))
        case (.abstractFloat(let a), .abstractFloat(let b)): .abstractFloat(max(a, b))
        default: preconditionFailure("Type mismatch in constantMax")
        }
    }
}

func constantMin(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector2(arguments[0], arguments[1]) { l, r throws(ConstantError) in
        switch (l, r) {
        case (.i32(let a), .i32(let b)): .i32(min(a, b))
        case (.u32(let a), .u32(let b)): .u32(min(a, b))
        case (.abstractInt(let a), .abstractInt(let b)): .abstractInt(min(a, b))
        case (.f32(let a), .f32(let b)): .f32(min(a, b))
        case (.f16(let a), .f16(let b)): .f16(min(a, b))
        case (.abstractFloat(let a), .abstractFloat(let b)): .abstractFloat(min(a, b))
        default: preconditionFailure("Type mismatch in constantMin")
        }
    }
}

private func mixFloat<T: FloatingPoint>(_ e1: T, _ e2: T, _ e3: T) throws(ConstantError) -> T {
    let oneMinusE3 = T(1) - e3
    let scaledE1 = e1 * oneMinusE3
    let scaledE2 = e2 * e3
    let res = scaledE1 + scaledE2
    if !oneMinusE3.isFinite || !scaledE1.isFinite || !scaledE2.isFinite || !res.isFinite {
        throw ConstantError("mix overflow")
    }
    return res
}

func constantMix(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector3(arguments[0], arguments[1], arguments[2]) { a, b, c throws(ConstantError) in
        switch (a, b, c) {
        case (.f32(let e1), .f32(let e2), .f32(let e3)):
            return .f32(try mixFloat(e1, e2, e3))
        case (.f16(let e1), .f16(let e2), .f16(let e3)):
            return .f16(try mixFloat(e1, e2, e3))
        case (.abstractFloat(let e1), .abstractFloat(let e2), .abstractFloat(let e3)):
            return .abstractFloat(try mixFloat(e1, e2, e3))
        default:
            preconditionFailure("Type mismatch in constantMix")
        }
    }
}

func constantModf(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    func modfScalar(_ value: ConstantValue) -> (ConstantValue, ConstantValue) {
        switch value {
        case .f32(let v):
            let (fract, whole) = safeModf(v)
            return (.f32(fract), .f32(whole))
        case .f16(let v):
            let (fract, whole) = safeModf(Float(v))
            return (.f16(Float16(fract)), .f16(Float16(whole)))
        case .abstractFloat(let v):
            let (fract, whole) = safeModf(v)
            return (.abstractFloat(fract), .abstractFloat(whole))
        default:
            preconditionFailure("Type mismatch in constantModf")
        }
    }

    let arg = arguments[0]
    let fractVal: ConstantValue
    let wholeVal: ConstantValue
    if case .vector(let vec) = arg {
        var fractElems: [ConstantValue] = []
        var wholeElems: [ConstantValue] = []
        fractElems.reserveCapacity(vec.elements.count)
        wholeElems.reserveCapacity(vec.elements.count)
        for e in vec.elements {
            let (f, w) = modfScalar(e)
            fractElems.append(f)
            wholeElems.append(w)
        }
        fractVal = .vector(ConstantVector(elements: fractElems))
        wholeVal = .vector(ConstantVector(elements: wholeElems))
    } else {
        (fractVal, wholeVal) = modfScalar(arg)
    }
    return .structure(ConstantStruct(fields: ["fract": fractVal, "whole": wholeVal]))
}

func constantNormalize(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    guard let resultType, case .vector(let elemType, _) = resultType.kind else { preconditionFailure() }
    let length = try constantLength(elemType, arguments)
    return try constantDivide(resultType, [arguments[0], length])
}

func constantPow(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector2(arguments[0], arguments[1]) { l, r throws(ConstantError) in
        switch (l, r) {
        case (.f32(let base), .f32(let exp)):
            if base < 0 { throw ConstantError("pow called with negative base (\(base))") }
            if base == 0 && exp <= 0 { throw ConstantError("pow called with base 0 and non-positive exponent (\(exp))") }
            let res = powf(base, exp)
            if !res.isFinite { throw ConstantError("pow overflow") }
            return .f32(res)
        case (.f16(let base), .f16(let exp)):
            if base < 0 { throw ConstantError("pow called with negative base (\(base))") }
            if base == 0 && exp <= 0 { throw ConstantError("pow called with base 0 and non-positive exponent (\(exp))") }
            let res = Float16(powf(Float(base), Float(exp)))
            if !res.isFinite { throw ConstantError("pow overflow") }
            return .f16(res)
        case (.abstractFloat(let base), .abstractFloat(let exp)):
            if base < 0 { throw ConstantError("pow called with negative base (\(base))") }
            if base == 0 && exp <= 0 { throw ConstantError("pow called with base 0 and non-positive exponent (\(exp))") }
            let res = pow(base, exp)
            if !res.isFinite { throw ConstantError("pow overflow") }
            return .abstractFloat(res)
        default:
            preconditionFailure("Type mismatch in constantPow")
        }
    }
}

func constantQuantizeToF16(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector1(arguments[0]) { arg throws(ConstantError) in
        guard case .f32(let v) = arg else { preconditionFailure() }
        guard let h = convertFloatToF16(Double(v)) else {
            throw ConstantError("value \(v) cannot be represented as 'f16'")
        }
        return .f32(Float(h))
    }
}

func constantRadians(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector1(arguments[0]) { arg throws(ConstantError) in
        switch arg {
        case .f32(let v): .f32(Float(Double(v) * (Double.pi / 180.0)))
        case .f16(let v): .f16(Float16(Double(v) * (Double.pi / 180.0)))
        case .abstractFloat(let v): .abstractFloat(v * (Double.pi / 180.0))
        default: preconditionFailure("Type mismatch in constantRadians")
        }
    }
}

func constantReflect(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    let e1 = arguments[0]
    let e2 = arguments[1]
    guard let resultType, case .vector(let elemType, _) = resultType.kind, case .primitive(let p) = elemType.kind else {
        preconditionFailure()
    }
    let two: ConstantValue =
        switch p {
        case .f32: .f32(2.0)
        case .f16: .f16(2.0)
        case .abstractFloat: .abstractFloat(2.0)
        default: preconditionFailure()
        }
    let dot = try constantDot(elemType, [e2, e1])
    let doubleRes = try constantMultiply(resultType, [two, dot])
    let prod = try constantMultiply(resultType, [doubleRes, e2])
    return try constantMinus(resultType, [e1, prod])
}

func constantRefract(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    let e1 = arguments[0]
    let e2 = arguments[1]
    let e3 = arguments[2]
    guard let resultType, case .vector(let elemType, _) = resultType.kind, case .primitive(let p) = elemType.kind else {
        preconditionFailure()
    }
    let one: ConstantValue
    let zero: ConstantValue
    switch p {
    case .f32:
        one = .f32(1.0)
        zero = .f32(0.0)
    case .f16:
        one = .f16(1.0)
        zero = .f16(0.0)
    case .abstractFloat:
        one = .abstractFloat(1.0)
        zero = .abstractFloat(0.0)
    default: preconditionFailure()
    }
    let dot = try constantDot(elemType, [e2, e1])
    let dotSq = try constantMultiply(elemType, [dot, dot])
    let sub = try constantMinus(elemType, [one, dotSq])
    let e3Sq = try constantMultiply(elemType, [e3, e3])
    let mul = try constantMultiply(elemType, [e3Sq, sub])
    let k = try constantMinus(elemType, [one, mul])
    let lt = try constantLt(elemType, [k, zero])
    if lt.boolValue {
        return zeroValue(for: resultType)
    }
    let mul1 = try constantMultiply(elemType, [e3, dot])
    let sq = try constantSqrt(elemType, [k])
    let sum = try constantAdd(elemType, [mul1, sq])
    let mul2 = try constantMultiply(resultType, [e3, e1])
    let mul3 = try constantMultiply(resultType, [sum, e2])
    return try constantMinus(resultType, [mul2, mul3])
}

func constantReverseBits(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    func rev(_ v: UInt32) -> UInt32 {
        var result: UInt32 = 0
        for k: UInt32 in 0..<32 where (v & (1 << (31 - k))) != 0 {
            result |= (1 << k)
        }
        return result
    }
    return try scalarOrVector1(arguments[0]) { arg throws(ConstantError) in
        switch arg {
        case .i32(let v): .i32(Int32(bitPattern: rev(UInt32(bitPattern: v))))
        case .u32(let v): .u32(rev(v))
        default: preconditionFailure("Type mismatch in constantReverseBits")
        }
    }
}

func constantSaturate(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector1(arguments[0]) { arg throws(ConstantError) in
        switch arg {
        case .f32(let v): .f32(min(max(v, 0), 1))
        case .f16(let v): .f16(min(max(v, 0), 1))
        case .abstractFloat(let v): .abstractFloat(min(max(v, 0), 1))
        default: preconditionFailure("Type mismatch in constantSaturate")
        }
    }
}

func constantSign(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector1(arguments[0]) { arg throws(ConstantError) in
        switch arg {
        case .i32(let v): .i32(v > 0 ? 1 : (v < 0 ? -1 : 0))
        case .u32(let v): .u32(v > 0 ? 1 : 0)
        case .abstractInt(let v): .abstractInt(v > 0 ? 1 : (v < 0 ? -1 : 0))
        case .f32(let v): .f32(v > 0 ? 1 : (v < 0 ? -1 : 0))
        case .f16(let v): .f16(v > 0 ? 1 : (v < 0 ? -1 : 0))
        case .abstractFloat(let v): .abstractFloat(v > 0 ? 1 : (v < 0 ? -1 : 0))
        default: preconditionFailure("Type mismatch in constantSign")
        }
    }
}

func constantSmoothstep(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector3(arguments[0], arguments[1], arguments[2]) { a, b, c throws(ConstantError) in
        switch (a, b, c) {
        case (.f32(let lo), .f32(let hi), .f32(let x)):
            if lo == hi { throw ConstantError("smoothstep called with low (\(lo)) equal high (\(hi))") }
            let t = min(max((x - lo) / (hi - lo), Float(0)), Float(1))
            return .f32(Float(Double(t) * Double(t) * (3.0 - 2.0 * Double(t))))
        case (.f16(let lo), .f16(let hi), .f16(let x)):
            if lo == hi { throw ConstantError("smoothstep called with low (\(lo)) equal high (\(hi))") }
            let t = min(max((x - lo) / (hi - lo), Float16(0)), Float16(1))
            return .f16(Float16(Double(t) * Double(t) * (3.0 - 2.0 * Double(t))))
        case (.abstractFloat(let lo), .abstractFloat(let hi), .abstractFloat(let x)):
            if lo == hi { throw ConstantError("smoothstep called with low (\(lo)) equal high (\(hi))") }
            let t = min(max((x - lo) / (hi - lo), 0.0), 1.0)
            return .abstractFloat(t * t * (3.0 - 2.0 * t))
        default:
            preconditionFailure("Type mismatch in constantSmoothstep")
        }
    }
}

func constantStep(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    try scalarOrVector2(arguments[0], arguments[1]) { l, r throws(ConstantError) in
        switch (l, r) {
        case (.f32(let edge), .f32(let x)): .f32(edge <= x ? 1.0 : 0.0)
        case (.f16(let edge), .f16(let x)): .f16(edge <= x ? 1.0 : 0.0)
        case (.abstractFloat(let edge), .abstractFloat(let x)): .abstractFloat(edge <= x ? 1.0 : 0.0)
        default: preconditionFailure("Type mismatch in constantStep")
        }
    }
}

func constantTranspose(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    let mat = arguments[0].matrixValue
    var elems = Array(repeating: mat.elements[0], count: mat.columns * mat.rows)
    for j in 0..<mat.rows {
        for i in 0..<mat.columns {
            elems[j * mat.columns + i] = mat.elements[i * mat.rows + j]
        }
    }
    return .matrix(ConstantMatrix(columns: mat.rows, rows: mat.columns, elements: elems))
}

// MARK: - Data Packing & Unpacking

func constantPack4x8snorm(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    let elems = arguments[0].vectorValue.elements
    var packed: UInt32 = 0
    for i in 0..<4 {
        guard case .f32(let e) = elems[i] else { preconditionFailure() }
        let clamped = min(Float(1), max(Float(-1), e))
        let byte = UInt8(bitPattern: Int8(floor(0.5 + 127.0 * Double(clamped))))
        packed |= UInt32(byte) << (UInt32(i) * 8)
    }
    return .u32(packed)
}

func constantPack4x8unorm(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    let elems = arguments[0].vectorValue.elements
    var packed: UInt32 = 0
    for i in 0..<4 {
        guard case .f32(let e) = elems[i] else { preconditionFailure() }
        let clamped = min(Float(1), max(Float(0), e))
        let byte = UInt8(floor(0.5 + 255.0 * Double(clamped)))
        packed |= UInt32(byte) << (UInt32(i) * 8)
    }
    return .u32(packed)
}

func constantPack4xI8(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    let elems = arguments[0].vectorValue.elements
    var packed: UInt32 = 0
    for i in 0..<4 {
        guard case .i32(let e) = elems[i] else { preconditionFailure() }
        let byte = UInt8(truncatingIfNeeded: e)
        packed |= UInt32(byte) << (UInt32(i) * 8)
    }
    return .u32(packed)
}

func constantPack4xU8(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    let elems = arguments[0].vectorValue.elements
    var packed: UInt32 = 0
    for i in 0..<4 {
        guard case .u32(let e) = elems[i] else { preconditionFailure() }
        let byte = UInt8(truncatingIfNeeded: e)
        packed |= UInt32(byte) << (UInt32(i) * 8)
    }
    return .u32(packed)
}

func constantPack4xI8Clamp(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    let elems = arguments[0].vectorValue.elements
    var packed: UInt32 = 0
    for i in 0..<4 {
        guard case .i32(let e) = elems[i] else { preconditionFailure() }
        let byte = UInt8(truncatingIfNeeded: min(Int32(127), max(Int32(-128), e)))
        packed |= UInt32(byte) << (UInt32(i) * 8)
    }
    return .u32(packed)
}

func constantPack4xU8Clamp(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    let elems = arguments[0].vectorValue.elements
    var packed: UInt32 = 0
    for i in 0..<4 {
        guard case .u32(let e) = elems[i] else { preconditionFailure() }
        let byte = UInt8(truncatingIfNeeded: min(UInt32(255), e))
        packed |= UInt32(byte) << (UInt32(i) * 8)
    }
    return .u32(packed)
}

func constantPack2x16snorm(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    let elems = arguments[0].vectorValue.elements
    var packed: UInt32 = 0
    for i in 0..<2 {
        guard case .f32(let e) = elems[i] else { preconditionFailure() }
        let clamped = min(Float(1), max(Float(-1), e))
        let val = UInt16(bitPattern: Int16(floor(0.5 + 32767.0 * Double(clamped))))
        packed |= UInt32(val) << (UInt32(i) * 16)
    }
    return .u32(packed)
}

func constantPack2x16unorm(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    let elems = arguments[0].vectorValue.elements
    var packed: UInt32 = 0
    for i in 0..<2 {
        guard case .f32(let e) = elems[i] else { preconditionFailure() }
        let clamped = min(Float(1), max(Float(0), e))
        let val = UInt16(floor(0.5 + 65535.0 * Double(clamped)))
        packed |= UInt32(val) << (UInt32(i) * 16)
    }
    return .u32(packed)
}

func constantPack2x16float(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    let elems = arguments[0].vectorValue.elements
    var packed: UInt32 = 0
    for i in 0..<2 {
        guard case .f32(let e) = elems[i] else { preconditionFailure() }
        guard let h = convertFloatToF16(Double(e)) else {
            throw ConstantError("value \(e) cannot be represented as 'f16'")
        }
        packed |= UInt32(h.bitPattern) << (UInt32(i) * 16)
    }
    return .u32(packed)
}

func constantUnpack4x8snorm(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    guard case .u32(let arg) = arguments[0] else { preconditionFailure() }
    var out: [ConstantValue] = []
    out.reserveCapacity(4)
    for i: UInt32 in 0..<4 {
        let s = Int8(bitPattern: UInt8(truncatingIfNeeded: arg >> (i * 8)))
        out.append(.f32(max(Float(s) / 127.0, -1.0)))
    }
    return .vector(ConstantVector(elements: out))
}

func constantUnpack4x8unorm(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    guard case .u32(let arg) = arguments[0] else { preconditionFailure() }
    var out: [ConstantValue] = []
    out.reserveCapacity(4)
    for i: UInt32 in 0..<4 {
        let u = UInt8(truncatingIfNeeded: arg >> (i * 8))
        out.append(.f32(Float(u) / 255.0))
    }
    return .vector(ConstantVector(elements: out))
}

func constantUnpack4xI8(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    guard case .u32(let arg) = arguments[0] else { preconditionFailure() }
    var out: [ConstantValue] = []
    out.reserveCapacity(4)
    for i: UInt32 in 0..<4 {
        let s = Int8(bitPattern: UInt8(truncatingIfNeeded: arg >> (i * 8)))
        out.append(.i32(Int32(s)))
    }
    return .vector(ConstantVector(elements: out))
}

func constantUnpack4xU8(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    guard case .u32(let arg) = arguments[0] else { preconditionFailure() }
    var out: [ConstantValue] = []
    out.reserveCapacity(4)
    for i: UInt32 in 0..<4 {
        let u = UInt8(truncatingIfNeeded: arg >> (i * 8))
        out.append(.u32(UInt32(u)))
    }
    return .vector(ConstantVector(elements: out))
}

func constantUnpack2x16snorm(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    guard case .u32(let arg) = arguments[0] else { preconditionFailure() }
    var out: [ConstantValue] = []
    out.reserveCapacity(2)
    for i: UInt32 in 0..<2 {
        let s = Int16(bitPattern: UInt16(truncatingIfNeeded: arg >> (i * 16)))
        out.append(.f32(max(Float(s) / 32767.0, -1.0)))
    }
    return .vector(ConstantVector(elements: out))
}

func constantUnpack2x16unorm(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    guard case .u32(let arg) = arguments[0] else { preconditionFailure() }
    var out: [ConstantValue] = []
    out.reserveCapacity(2)
    for i: UInt32 in 0..<2 {
        let u = UInt16(truncatingIfNeeded: arg >> (i * 16))
        out.append(.f32(Float(u) / 65535.0))
    }
    return .vector(ConstantVector(elements: out))
}

func constantUnpack2x16float(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    guard case .u32(let arg) = arguments[0] else { preconditionFailure() }
    var out: [ConstantValue] = []
    out.reserveCapacity(2)
    for i: UInt32 in 0..<2 {
        let h = Float16(bitPattern: UInt16(truncatingIfNeeded: arg >> (i * 16)))
        out.append(.f32(Float(h)))
    }
    return .vector(ConstantVector(elements: out))
}

// MARK: - Bitcast

func constantBitcast(_ resultType: WGSLType?, _ arguments: [ConstantValue]) throws(ConstantError) -> ConstantValue {
    guard let dstType = resultType else { preconditionFailure() }
    func splitToTwoF16(_ argument: ConstantValue) throws(ConstantError) -> (ConstantValue, ConstantValue) {
        let bits: UInt32
        switch argument {
        case .i32(let v): bits = UInt32(bitPattern: v)
        case .u32(let v): bits = v
        case .f32(let v): bits = v.bitPattern
        case .abstractInt(let v):
            guard let i = Int32(exactly: v) else {
                throw ConstantError("value \(v) cannot be represented as 'i32'")
            }
            bits = UInt32(bitPattern: i)
        case .abstractFloat(let v):
            guard let f = convertFloatToF32(v) else {
                throw ConstantError("value \(v) cannot be represented as 'f32'")
            }
            bits = f.bitPattern
        default:
            preconditionFailure("Unexpected value in constantBitcast split")
        }
        let lo = Float16(bitPattern: UInt16(truncatingIfNeeded: bits))
        let hi = Float16(bitPattern: UInt16(truncatingIfNeeded: bits >> 16))
        return (.f16(lo), .f16(hi))
    }

    func joinTwoF16(_ type: WGSLType, _ vec: ConstantVector, offset: Int) -> ConstantValue {
        guard case .f16(let h0) = vec.elements[offset], case .f16(let h1) = vec.elements[offset + 1] else {
            preconditionFailure("Expected f16 vector elements in bitcast join")
        }
        let bits = UInt32(h0.bitPattern) | (UInt32(h1.bitPattern) << 16)
        return bitwiseCastScalarTo(type, .u32(bits))
    }

    let arg = arguments[0]
    if case .vector(let dstElem, let dstSize) = dstType.kind {
        if case .vector(let srcVec) = arg {
            if Int(dstSize) == srcVec.elements.count {
                return try scalarOrVector1(arg) { elem throws(ConstantError) in
                    try constantBitcast(dstElem, [elem])
                }
            }
            if dstSize == 4 {
                let (a, b) = try splitToTwoF16(srcVec.elements[0])
                let (c, d) = try splitToTwoF16(srcVec.elements[1])
                return .vector(ConstantVector(elements: [a, b, c, d]))
            }
            return .vector(
                ConstantVector(elements: [
                    joinTwoF16(dstElem, srcVec, offset: 0),
                    joinTwoF16(dstElem, srcVec, offset: 2),
                ])
            )
        }
        assert(dstSize == 2)
        let (a, b) = try splitToTwoF16(arg)
        return .vector(ConstantVector(elements: [a, b]))
    }

    if case .vector(let srcVec) = arg {
        return joinTwoF16(dstType, srcVec, offset: 0)
    }

    if case .abstractInt(let v) = arg {
        guard case .primitive(let p) = dstType.kind else { preconditionFailure() }
        if p == .u32 {
            guard let u = UInt32(exactly: v) else {
                throw ConstantError("value \(v) cannot be represented as 'u32'")
            }
            return .u32(u)
        }
        guard let i = Int32(exactly: v) else {
            throw ConstantError("value \(v) cannot be represented as 'i32'")
        }
        return bitwiseCastScalarTo(dstType, .i32(i))
    }

    if case .abstractFloat(let v) = arg {
        guard let f = convertFloatToF32(v) else {
            throw ConstantError("value \(v) cannot be represented as 'f32'")
        }
        return bitwiseCastScalarTo(dstType, .f32(f))
    }

    return bitwiseCastScalarTo(dstType, arg)
}

// MARK: - Type Checker Helper & Validation Functions

func containsZero(_ value: ConstantValue, type: WGSLType) -> Bool {
    do {
        let zero = zeroValue(for: type)
        let eq = try constantEqual(nil, [value, zero])
        let any = try constantAny(nil, [eq])
        return any.boolValue
    } catch {
        return false
    }
}

private func containsInfinity(_ value: ConstantValue) -> Bool {
    switch value {
    case .f32(let v): v.isInfinite
    case .f16(let v): v.isInfinite
    case .abstractFloat(let v): v.isInfinite
    case .vector(let vec): vec.elements.contains(where: containsInfinity)
    default: false
    }
}

func validateClamp(_ arguments: [ConstantValue?], _ parameterTypes: [WGSLType]) -> String? {
    guard let low = arguments[1], let high = arguments[2] else { return nil }
    do {
        let gt = try constantGt(nil, [low, high])
        let any = try constantAny(nil, [gt])
        if any.boolValue {
            return "clamp called with low (\(low)) greater than high (\(high))"
        }
        return nil
    } catch {
        return error.message
    }
}

func validateAdd(_ arguments: [ConstantValue?], _ parameterTypes: [WGSLType]) -> String? {
    guard let a = arguments[0], let b = arguments[1], !a.isMatrix else { return nil }
    do {
        let res = try scalarOrVector2(a, b) { l, r throws(ConstantError) in
            switch (l, r) {
            case (.i32(let x), .i32(let y)): .i32(x &+ y)
            case (.u32(let x), .u32(let y)): .u32(x &+ y)
            case (.abstractInt(let x), .abstractInt(let y)): .abstractInt(x &+ y)
            case (.f32(let x), .f32(let y)): .f32(x + y)
            case (.f16(let x), .f16(let y)): .f16(x + y)
            case (.abstractFloat(let x), .abstractFloat(let y)): .abstractFloat(x + y)
            default: preconditionFailure()
            }
        }
        if containsInfinity(res) {
            return "addition of (\(a)) and (\(b)) overflows"
        }
        return nil
    } catch {
        return error.message
    }
}

func validateMinus(_ arguments: [ConstantValue?], _ parameterTypes: [WGSLType]) -> String? {
    guard arguments.count == 2, let a = arguments[0], let b = arguments[1], !a.isMatrix else { return nil }
    do {
        let res = try scalarOrVector2(a, b) { l, r throws(ConstantError) in
            switch (l, r) {
            case (.i32(let x), .i32(let y)): .i32(x &- y)
            case (.u32(let x), .u32(let y)): .u32(x &- y)
            case (.abstractInt(let x), .abstractInt(let y)): .abstractInt(x &- y)
            case (.f32(let x), .f32(let y)): .f32(x - y)
            case (.f16(let x), .f16(let y)): .f16(x - y)
            case (.abstractFloat(let x), .abstractFloat(let y)): .abstractFloat(x - y)
            default: preconditionFailure()
            }
        }
        if containsInfinity(res) {
            return "subtraction of (\(a)) and (\(b)) overflows"
        }
        return nil
    } catch {
        return error.message
    }
}

func validateMultiply(_ arguments: [ConstantValue?], _ parameterTypes: [WGSLType]) -> String? {
    guard let a = arguments[0], let b = arguments[1], !a.isMatrix && !b.isMatrix else { return nil }
    do {
        let res = try scalarOrVector2(a, b) { l, r throws(ConstantError) in
            switch (l, r) {
            case (.i32(let x), .i32(let y)): .i32(x &* y)
            case (.u32(let x), .u32(let y)): .u32(x &* y)
            case (.abstractInt(let x), .abstractInt(let y)): .abstractInt(x &* y)
            case (.f32(let x), .f32(let y)): .f32(x * y)
            case (.f16(let x), .f16(let y)): .f16(x * y)
            case (.abstractFloat(let x), .abstractFloat(let y)): .abstractFloat(x * y)
            default: preconditionFailure()
            }
        }
        if containsInfinity(res) {
            return "multiplication of (\(a)) and (\(b)) overflows"
        }
        return nil
    } catch {
        return error.message
    }
}

func validateSmoothstep(_ arguments: [ConstantValue?], _ parameterTypes: [WGSLType]) -> String? {
    guard let low = arguments[0], let high = arguments[1] else { return nil }
    do {
        let eq = try constantEqual(nil, [low, high])
        let any = try constantAny(nil, [eq])
        if any.boolValue {
            return "smoothstep called with low (\(low)) equal high (\(high))"
        }
        return nil
    } catch {
        return error.message
    }
}

func validateDivide(_ arguments: [ConstantValue?], _ parameterTypes: [WGSLType]) -> String? {
    do {
        if let a = arguments[0], let b = arguments[1] {
            _ = try constantDivide(nil, [a, b])
        } else if let b = arguments[1] {
            _ = try constantDivide(nil, [b, b])
        }
        return nil
    } catch {
        return error.message
    }
}

func validateModulo(_ arguments: [ConstantValue?], _ parameterTypes: [WGSLType]) -> String? {
    do {
        if let a = arguments[0], let b = arguments[1] {
            _ = try constantModulo(nil, [a, b])
        } else if let b = arguments[1] {
            _ = try constantModulo(nil, [b, b])
        }
        return nil
    } catch {
        return error.message
    }
}

func validateLdexp(_ arguments: [ConstantValue?], _ parameterTypes: [WGSLType]) -> String? {
    guard let e2 = arguments[1] else { return nil }
    var type = parameterTypes[0]
    if case .vector(let elem, _) = type.kind {
        type = elem
    }
    let bias: Int32
    if case .primitive(let p) = type.kind {
        switch p {
        case .f16: bias = 15
        case .f32: bias = 127
        case .abstractFloat, .abstractInt: bias = 1023
        default: preconditionFailure()
        }
    } else {
        preconditionFailure()
    }
    let maxExp = bias + 1

    func checkScalar(_ v: ConstantValue) -> Bool {
        switch v {
        case .i32(let i): return i > maxExp
        case .abstractInt(let i): return i > Int64(maxExp)
        default: return false
        }
    }

    if case .vector(let vec) = e2 {
        for elem in vec.elements where checkScalar(elem) {
            return "e2 must be less than or equal to \(maxExp)"
        }
        return nil
    }
    if checkScalar(e2) {
        return "e2 must be less than or equal to \(maxExp)"
    }
    return nil
}

private func shiftAmountExceedsBitWidth(_ lhs: ConstantValue?, _ rhs: ConstantValue?) -> Bool {
    guard let rhs else { return false }
    var bitWidth: UInt32 = 32
    if let lhs {
        if case .vector(let vec) = lhs {
            if case .abstractInt = vec.elements[0] { bitWidth = 64 }
        } else if case .abstractInt = lhs {
            bitWidth = 64
        }
    }
    func exceeds(_ v: ConstantValue) -> Bool {
        if case .u32(let u) = v { return u >= bitWidth }
        return false
    }
    if case .vector(let vec) = rhs {
        return vec.elements.contains(where: exceeds)
    }
    return exceeds(rhs)
}

func validateBitwiseShiftLeft(_ arguments: [ConstantValue?], _ parameterTypes: [WGSLType]) -> String? {
    if shiftAmountExceedsBitWidth(arguments[0], arguments[1]) {
        return "shift left value must be less than the bit width of the shifted value, which is 32"
    }
    return nil
}

func validateBitwiseShiftRight(_ arguments: [ConstantValue?], _ parameterTypes: [WGSLType]) -> String? {
    if shiftAmountExceedsBitWidth(arguments[0], arguments[1]) {
        return "shift right value must be less than the bit width of the shifted value, which is 32"
    }
    return nil
}

func validateExtractBits(_ arguments: [ConstantValue?], _ parameterTypes: [WGSLType]) -> String? {
    guard let offset = arguments[1], let count = arguments[2] else { return nil }
    return validateBitOffsetAndCountValues(UInt64(bitPattern: offset.integerValue), UInt64(bitPattern: count.integerValue))
}

func validateInsertBits(_ arguments: [ConstantValue?], _ parameterTypes: [WGSLType]) -> String? {
    guard let offset = arguments[2], let count = arguments[3] else { return nil }
    return validateBitOffsetAndCountValues(UInt64(bitPattern: offset.integerValue), UInt64(bitPattern: count.integerValue))
}

func validateWorkgroupUniformLoad(_ arguments: [ConstantValue?], _ parameterTypes: [WGSLType]) -> String? {
    guard case .pointer(_, _, let elem) = parameterTypes[0].kind else { return nil }
    if case .atomic = elem.kind { return nil }
    if elem.isConstructible { return nil }
    return "the type of the argument to 'workgroupUniformLoad' must be constructible, but '\(elem.description)' is not"
}

func validateSubgroupShuffle(_ arguments: [ConstantValue?], _ parameterTypes: [WGSLType]) -> String? {
    guard arguments.count == 2, let arg1 = arguments[1] else { return nil }
    let id = arg1.integerValue
    if id < 0 || id >= 128 {
        return "the id argument of a subgroup shuffle must be in the range [0, 128), but was \(id)"
    }
    return nil
}

func validateSubgroupBroadcast(_ arguments: [ConstantValue?], _ parameterTypes: [WGSLType]) -> String? {
    guard arguments.count == 2, let arg1 = arguments[1] else {
        return "the id argument of subgroupBroadcast must be a const-expression"
    }
    let id = arg1.integerValue
    if id < 0 || id >= 128 {
        return "the id argument of subgroupBroadcast must be in the range [0, 128), but was \(id)"
    }
    return nil
}

func validateQuadBroadcast(_ arguments: [ConstantValue?], _ parameterTypes: [WGSLType]) -> String? {
    guard arguments.count == 2, let arg1 = arguments[1] else {
        return "the id argument of quadBroadcast must be a const-expression"
    }
    let id = arg1.integerValue
    if id < 0 || id >= 4 {
        return "the id argument of quadBroadcast must be in the range [0, 4), but was \(id)"
    }
    return nil
}
