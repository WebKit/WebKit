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

struct ConstantArray: Sendable {
    var elements: [ConstantValue]

    var upperBound: Int { elements.count }

    subscript(index: Int) -> ConstantValue {
        elements[index]
    }
}

struct ConstantVector: Sendable {
    var elements: [ConstantValue]

    var upperBound: Int { elements.count }

    subscript(index: Int) -> ConstantValue {
        elements[index]
    }
}

final class ConstantMatrix: Sendable {
    let columns: Int
    let rows: Int
    let elements: [ConstantValue]

    init(columns: Int, rows: Int, elements: [ConstantValue]) {
        assert(elements.count == columns * rows)
        self.columns = columns
        self.rows = rows
        self.elements = elements
    }

    var upperBound: Int { columns }

    subscript(index: Int) -> ConstantVector {
        var col: [ConstantValue] = []
        col.reserveCapacity(rows)
        let base = index * rows
        for i in 0..<rows {
            col.append(elements[base + i])
        }
        return ConstantVector(elements: col)
    }
}

struct ConstantStruct: Sendable {
    var fields: [ExactString: ConstantValue]
}

enum ConstantValue: CustomStringConvertible, Sendable {
    case f32(Float)
    case f16(Float16)
    case abstractFloat(Double)
    case i32(Int32)
    case u32(UInt32)
    case abstractInt(Int64)
    case bool(Bool)
    case array(ConstantArray)
    case vector(ConstantVector)
    case matrix(ConstantMatrix)
    case structure(ConstantStruct)

    var isBool: Bool {
        if case .bool = self { return true }
        return false
    }

    var isVector: Bool {
        if case .vector = self { return true }
        return false
    }

    var isMatrix: Bool {
        if case .matrix = self { return true }
        return false
    }

    var isArray: Bool {
        if case .array = self { return true }
        return false
    }

    var boolValue: Bool {
        if case .bool(let b) = self { return b }
        preconditionFailure("Expected bool ConstantValue")
    }

    var integerValue: Int64 {
        switch self {
        case .i32(let v): Int64(v)
        case .u32(let v): Int64(v)
        case .abstractInt(let v): v
        default: preconditionFailure("Expected integer ConstantValue, got \(self)")
        }
    }

    var vectorValue: ConstantVector {
        if case .vector(let v) = self { return v }
        preconditionFailure("Expected vector ConstantValue")
    }

    var matrixValue: ConstantMatrix {
        if case .matrix(let m) = self { return m }
        preconditionFailure("Expected matrix ConstantValue")
    }

    var arrayValue: ConstantArray {
        if case .array(let a) = self { return a }
        preconditionFailure("Expected array ConstantValue")
    }

    var structValue: ConstantStruct {
        if case .structure(let s) = self { return s }
        preconditionFailure("Expected struct ConstantValue")
    }

    var upperBound: Int {
        switch self {
        case .array(let a): a.upperBound
        case .vector(let v): v.upperBound
        case .matrix(let m): m.upperBound
        default: preconditionFailure("upperBound called on non-indexable ConstantValue")
        }
    }

    subscript(index: Int) -> ConstantValue {
        switch self {
        case .array(let a): a[index]
        case .vector(let v): v[index]
        case .matrix(let m): .vector(m[index])
        default: preconditionFailure("subscript called on non-indexable ConstantValue")
        }
    }

    private static func formatFloat(_ d: Double) -> String {
        if d.isNaN { return "NaN" }
        if d.isInfinite { return d.sign == .minus ? "-Infinity" : "Infinity" }
        let s = String(d)
        if s.hasSuffix(".0") {
            return String(s.dropLast(2))
        }
        return s
    }

    func extraMemoryFootprint() -> Int {
        switch self {
        case .array(let a):
            var total = a.elements.count * MemoryLayout<ConstantValue>.stride
            for e in a.elements { total += e.extraMemoryFootprint() }
            return total
        case .vector(let v):
            var total = v.elements.count * MemoryLayout<ConstantValue>.stride
            for e in v.elements { total += e.extraMemoryFootprint() }
            return total
        case .matrix(let m):
            var total = m.elements.count * MemoryLayout<ConstantValue>.stride
            for e in m.elements { total += e.extraMemoryFootprint() }
            return total
        case .structure(let s):
            var total = s.fields.count * (MemoryLayout<String>.stride + MemoryLayout<ConstantValue>.stride)
            for v in s.fields.values { total += v.extraMemoryFootprint() }
            return total
        default:
            return 0
        }
    }

    var description: String {
        switch self {
        case .abstractFloat(let d):
            return Self.formatFloat(d)
        case .f32(let f):
            let s = Self.formatFloat(Double(f))
            return f.isFinite ? "\(s)f" : s
        case .f16(let h):
            let s = Self.formatFloat(Double(h))
            return h.isFinite ? "\(s)h" : s
        case .abstractInt(let i):
            return String(i)
        case .i32(let i):
            return "\(i)i"
        case .u32(let u):
            return "\(u)u"
        case .bool(let b):
            return b ? "true" : "false"
        case .array(let a):
            return "array(\(a.elements.map(\.description).joined(separator: ", ")))"
        case .vector(let v):
            return "vec\(v.elements.count)(\(v.elements.map(\.description).joined(separator: ", ")))"
        case .matrix(let m):
            return "mat\(m.columns)x\(m.rows)(\(m.elements.map(\.description).joined(separator: ", ")))"
        case .structure(let s):
            let body = s.fields.sorted(by: { $0.key.raw < $1.key.raw }).map { "\($0.key): \($0.value.description)" }.joined(separator: ", ")
            return "struct { \(body) }"
        }
    }
}

// MARK: - Checked Conversions

func convertFloatToF32(_ value: Double) -> Float? {
    let maxVal = Double(Float.greatestFiniteMagnitude)
    if value > maxVal || value < -maxVal || value.isNaN {
        return nil
    }
    return Float(value)
}

func convertFloatToF16(_ value: Double) -> Float16? {
    let maxVal: Double = 65504.0 // 0x1.ffcp15
    if value > maxVal || value < -maxVal || value.isNaN {
        return nil
    }
    return Float16(value)
}

func convertFloatToDouble(_ value: Double) -> Double? {
    if !value.isFinite {
        return nil
    }
    return value
}

@inline(__always)
private func isAlreadyConvertedScalar(_ value: ConstantValue, to prim: PrimitiveKind) -> Bool {
    switch (prim, value) {
    case (.f32, .f32(let f)): return f.isFinite
    case (.f16, .f16(let h)): return h.isFinite
    case (.abstractFloat, .abstractFloat(let d)): return d.isFinite
    case (.i32, .i32): return true
    case (.u32, .u32): return true
    case (.abstractInt, .abstractInt): return true
    case (.bool, .bool): return true
    default: return false
    }
}

func convertConstantValueImpl(to type: WGSLType, value: inout ConstantValue) -> Bool {
    switch type.kind {
    case .primitive(let p):
        switch p {
        case .f32:
            if case .f32(let f) = value {
                return f.isFinite
            }
            let converted: Float? =
                switch value {
                case .abstractFloat(let d): convertFloatToF32(d)
                case .abstractInt(let i): convertFloatToF32(Double(i))
                default: nil
                }
            guard let converted else { return false }
            value = .f32(converted)
            return true

        case .f16:
            if case .f16(let h) = value {
                return h.isFinite
            }
            let converted: Float16? =
                switch value {
                case .abstractFloat(let d): convertFloatToF16(d)
                case .abstractInt(let i): convertFloatToF16(Double(i))
                default: nil
                }
            guard let converted else { return false }
            value = .f16(converted)
            return true

        case .i32:
            if case .i32 = value { return true }
            if case .abstractInt(let i) = value, let converted = Int32(exactly: i) {
                value = .i32(converted)
                return true
            }
            return false

        case .u32:
            if case .u32 = value { return true }
            if case .abstractInt(let i) = value, let converted = UInt32(exactly: i) {
                value = .u32(converted)
                return true
            }
            return false

        case .abstractInt:
            if case .abstractInt = value { return true }
            return false

        case .abstractFloat:
            if case .abstractFloat(let d) = value {
                return d.isFinite
            }
            if case .abstractInt(let i) = value, let converted = convertFloatToDouble(Double(i)) {
                value = .abstractFloat(converted)
                return true
            }
            return false

        case .bool:
            if case .bool = value { return true }
            return false

        default:
            return false
        }

    case .vector(let elem, _):
        guard case .vector(var vec) = value else { preconditionFailure("Expected vector") }
        if case .primitive(let p) = elem.kind {
            var allSame = true
            for i in 0..<vec.elements.count where !isAlreadyConvertedScalar(vec.elements[i], to: p) {
                allSame = false
                break
            }
            if allSame {
                return true
            }
        }
        value = .bool(false)
        for i in 0..<vec.elements.count where !convertConstantValueImpl(to: elem, value: &vec.elements[i]) {
            return false
        }
        value = .vector(vec)
        return true

    case .matrix(let elem, _, _):
        guard case .matrix(let mat) = value else { preconditionFailure("Expected matrix") }
        if case .primitive(let p) = elem.kind {
            var allSame = true
            for i in 0..<mat.elements.count where !isAlreadyConvertedScalar(mat.elements[i], to: p) {
                allSame = false
                break
            }
            if allSame {
                return true
            }
        }
        var elems = mat.elements
        for i in 0..<elems.count where !convertConstantValueImpl(to: elem, value: &elems[i]) {
            return false
        }
        value = .matrix(ConstantMatrix(columns: mat.columns, rows: mat.rows, elements: elems))
        return true

    case .array(let elem, _):
        guard case .array(var arr) = value else { preconditionFailure("Expected array") }
        if case .primitive(let p) = elem.kind {
            var allSame = true
            for i in 0..<arr.elements.count where !isAlreadyConvertedScalar(arr.elements[i], to: p) {
                allSame = false
                break
            }
            if allSame {
                return true
            }
        }
        value = .bool(false)
        for i in 0..<arr.elements.count where !convertConstantValueImpl(to: elem, value: &arr.elements[i]) {
            return false
        }
        value = .array(arr)
        return true

    case .structure(_, let fields):
        guard case .structure(var cs) = value else { preconditionFailure("Expected struct") }
        value = .bool(false)
        for (key, fieldType) in fields {
            guard var fieldVal = cs.fields[key] else { preconditionFailure("Missing struct field \(key)") }
            if !convertConstantValueImpl(to: fieldType, value: &fieldVal) {
                return false
            }
            cs.fields[key] = fieldVal
        }
        value = .structure(cs)
        return true

    case .primitiveStruct(let kind, _, let values):
        guard case .structure(var cs) = value else { preconditionFailure("Expected primitive struct") }
        value = .bool(false)
        for key in Array(cs.fields.keys) {
            guard let idx = kind.fieldIndex(for: key.raw), var fieldVal = cs.fields[key] else {
                preconditionFailure("Missing primitive struct field \(key)")
            }
            if !convertConstantValueImpl(to: values[idx], value: &fieldVal) {
                return false
            }
            cs.fields[key] = fieldVal
        }
        value = .structure(cs)
        return true

    default:
        preconditionFailure("Unexpected target type in convertConstantValueImpl: \(type)")
    }
}
