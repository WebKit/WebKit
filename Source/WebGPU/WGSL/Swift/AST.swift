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

// MARK: - Identifiers & Diagnostics

/// Exact code-unit string key (no Unicode NFC normalization) matching WGSL identifier semantics.
struct ExactString: Hashable, Sendable, ExpressibleByStringLiteral, CustomStringConvertible {
    static let empty = ExactString("")
    static let array = ExactString("array")
    static let buffer = ExactString("buffer")
    static let read = ExactString("read")
    static let write = ExactString("write")
    static let readWrite = ExactString("read_write")
    static let vec2 = ExactString("vec2")
    static let vec3 = ExactString("vec3")
    static let vec4 = ExactString("vec4")
    static let mat2x2 = ExactString("mat2x2")
    static let mat2x3 = ExactString("mat2x3")
    static let mat2x4 = ExactString("mat2x4")
    static let mat3x2 = ExactString("mat3x2")
    static let mat3x3 = ExactString("mat3x3")
    static let mat3x4 = ExactString("mat3x4")
    static let mat4x2 = ExactString("mat4x2")
    static let mat4x3 = ExactString("mat4x3")
    static let mat4x4 = ExactString("mat4x4")

    let raw: String
    /// Bit 0: 1 if `raw` is pure ASCII (all UTF-8 bytes < 0x80).
    ///
    /// Bits 1..63: 63-bit FNV-1a hash of the UTF-8 code units.
    let hashAndFlags: UInt64

    @inline(__always)
    static func computeHashAndFlags(_ raw: String) -> UInt64 {
        let span = raw.utf8Span.span
        let count = span.count
        var h: UInt64 = 14_695_981_039_346_656_037
        var nonASCII: UInt8 = 0
        var i = 0
        while i < count {
            let b = span[i]
            nonASCII |= b
            h ^= UInt64(b)
            h = h &* 1_099_511_628_211
            i &+= 1
        }
        let bits = (h &<< 1) | ((nonASCII & 0x80) == 0 ? 1 : 0)
        return bits == 0 ? 2 : bits
    }

    @inline(__always)
    init(_ raw: String) {
        self.raw = raw
        self.hashAndFlags = Self.computeHashAndFlags(raw)
    }

    @inline(__always)
    init(uncheckedASCII raw: String, fnvHash: UInt64) {
        self.raw = raw
        self.hashAndFlags = (fnvHash &<< 1) | 1
    }

    @inline(__always)
    init(stringLiteral value: String) {
        self.raw = value
        self.hashAndFlags = Self.computeHashAndFlags(value)
    }

    var description: String { raw }

    @inline(__always)
    static func == (lhs: ExactString, rhs: ExactString) -> Bool {
        if lhs.hashAndFlags != rhs.hashAndFlags {
            return false
        }
        if (lhs.hashAndFlags & 1) != 0 {
            return lhs.raw == rhs.raw
        }
        return lhs.raw.utf8.elementsEqual(rhs.raw.utf8)
    }

    @inline(__always)
    func hash(into hasher: inout Hasher) {
        hasher.combine(hashAndFlags)
    }
}

private let exactStringMapSeed: UInt64 = UInt64.random(in: 1...UInt64.max) | 1

/// Open-addressed hash map keyed by `ExactString`, indexing directly by `ExactString.hashAndFlags`
/// with a per-process random seed so hot compiler lookups avoid `Swift.Hasher` (SipHash) overhead.
struct ExactStringMap<Value> {
    private var hashes: ContiguousArray<UInt64> = []
    private var keys: ContiguousArray<ExactString> = []
    private var values: ContiguousArray<Value?> = []
    private var mask: Int = 0
    private var shift: Int = 0
    private(set) var count: Int = 0

    @inline(__always)
    var isEmpty: Bool { count == 0 }

    @inline(__always)
    var capacity: Int { hashes.count }

    init() {}

    init(minimumCapacity: Int) {
        if minimumCapacity > 0 {
            reserveCapacity(minimumCapacity)
        }
    }

    init(_ dictionary: [ExactString: Value]) {
        if !dictionary.isEmpty {
            reserveCapacity(dictionary.count)
            for (k, v) in dictionary {
                self[k] = v
            }
        }
    }

    @inline(__always)
    private static func slotIndex(hash: UInt64, shift: Int) -> Int {
        Int(truncatingIfNeeded: ((hash ^ exactStringMapSeed) &* 0x9e37_79b9_7f4a_7c15) &>> shift)
    }

    mutating func reserveCapacity(_ minimumCapacity: Int) {
        let needed = minimumCapacity &* 2
        if hashes.count >= needed { return }
        var newCap = hashes.isEmpty ? 8 : hashes.count &* 2
        while newCap < needed {
            newCap &*= 2
        }
        rehash(to: newCap)
    }

    private mutating func rehash(to newCap: Int) {
        let newShift = 64 &- newCap.trailingZeroBitCount
        let newMask = newCap &- 1
        var newHashes = ContiguousArray<UInt64>(repeating: 0, count: newCap)
        var newKeys = ContiguousArray<ExactString>(repeating: .empty, count: newCap)
        var newValues = ContiguousArray<Value?>(repeating: nil, count: newCap)
        let oldCap = hashes.count
        var i = 0
        while i < oldCap {
            let h = hashes[i]
            if h != 0 {
                var idx = Self.slotIndex(hash: h, shift: newShift)
                while newHashes[idx] != 0 {
                    idx = (idx &+ 1) & newMask
                }
                newHashes[idx] = h
                newKeys[idx] = keys[i]
                newValues[idx] = values[i]
            }
            i &+= 1
        }
        hashes = newHashes
        keys = newKeys
        values = newValues
        mask = newMask
        shift = newShift
    }

    @inline(__always)
    subscript(key: ExactString) -> Value? {
        get {
            if count == 0 { return nil }
            let h = key.hashAndFlags
            let m = mask
            var idx = Self.slotIndex(hash: h, shift: shift)
            while true {
                let slotHash = hashes[idx]
                if slotHash == 0 {
                    return nil
                }
                if slotHash == h && keys[idx] == key {
                    return values[idx]
                }
                idx = (idx &+ 1) & m
            }
        }
        set {
            if let value = newValue {
                _ = updateValue(value, forKey: key)
            } else {
                _ = removeValue(forKey: key)
            }
        }
    }

    @discardableResult
    mutating func updateValue(_ value: Value, forKey key: ExactString) -> Value? {
        if (count &+ 1) &* 2 > hashes.count {
            rehash(to: hashes.isEmpty ? 8 : hashes.count &* 2)
        }
        let h = key.hashAndFlags
        let m = mask
        var idx = Self.slotIndex(hash: h, shift: shift)
        while true {
            let slotHash = hashes[idx]
            if slotHash == 0 {
                hashes[idx] = h
                keys[idx] = key
                values[idx] = value
                count &+= 1
                return nil
            }
            if slotHash == h && keys[idx] == key {
                let old = values[idx]
                values[idx] = value
                return old
            }
            idx = (idx &+ 1) & m
        }
    }

    @discardableResult
    mutating func removeValue(forKey key: borrowing ExactString) -> Value? {
        if count == 0 { return nil }
        let h = key.hashAndFlags
        let m = mask
        let sh = shift
        var idx = Self.slotIndex(hash: h, shift: sh)
        while true {
            let slotHash = hashes[idx]
            if slotHash == 0 {
                return nil
            }
            if slotHash == h && keys[idx] == key {
                let old = values[idx]
                var curr = idx
                var next = (curr &+ 1) & m
                while hashes[next] != 0 {
                    let desired = Self.slotIndex(hash: hashes[next], shift: sh)
                    if ((curr &- desired) & m) < ((next &- desired) & m) {
                        hashes[curr] = hashes[next]
                        keys[curr] = keys[next]
                        values[curr] = values[next]
                        curr = next
                    }
                    next = (next &+ 1) & m
                }
                hashes[curr] = 0
                keys[curr] = .empty
                values[curr] = nil
                count &-= 1
                return old
            }
            idx = (idx &+ 1) & m
        }
    }

    @inline(__always)
    func visitEach(_ body: (ExactString, Value) throws -> Void) rethrows {
        let n = hashes.count
        var i = 0
        while i < n {
            if hashes[i] != 0, let val = values[i] {
                try body(keys[i], val)
            }
            i &+= 1
        }
    }

    mutating func removeAll(keepingCapacity: Bool = false) {
        if keepingCapacity {
            if count == 0 { return }
            let n = hashes.count
            var i = 0
            while i < n {
                if hashes[i] != 0 {
                    hashes[i] = 0
                    keys[i] = .empty
                    values[i] = nil
                }
                i &+= 1
            }
            count = 0
        } else {
            hashes.removeAll(keepingCapacity: false)
            keys.removeAll(keepingCapacity: false)
            values.removeAll(keepingCapacity: false)
            mask = 0
            shift = 0
            count = 0
        }
    }
}

extension ExactStringMap: Sendable where Value: Sendable {}

struct ASTIdentifier: Equatable, Hashable, Sendable {
    var span: SourceSpan
    var exact: ExactString

    @inline(__always)
    var id: String {
        get { exact.raw }
        set { exact = ExactString(newValue) }
    }

    @inline(__always)
    init(_ exact: ExactString, span: SourceSpan = .empty) {
        self.span = span
        self.exact = exact
    }

    @inline(__always)
    init(_ id: String, span: SourceSpan = .empty) {
        self.span = span
        self.exact = ExactString(id)
    }

    static func == (lhs: ASTIdentifier, rhs: ASTIdentifier) -> Bool {
        lhs.span == rhs.span && lhs.exact == rhs.exact
    }

    func hash(into hasher: inout Hasher) {
        hasher.combine(span)
        hasher.combine(exact)
    }
}

struct ASTDiagnostic: Equatable, Hashable, Sendable {
    var severity: SeverityControl
    var triggeringRule: TriggeringRule
}

struct DiagnosticContainer: Sendable {
    var derivativeUniformity: SeverityControl? = nil
    var subgroupUniformity: SeverityControl? = nil

    func severity(for rule: TriggeringRule) -> SeverityControl? {
        switch rule {
        case .derivativeUniformity: derivativeUniformity
        case .subgroupUniformity: subgroupUniformity
        }
    }

    mutating func setSeverity(for rule: TriggeringRule, _ severity: SeverityControl) {
        switch rule {
        case .derivativeUniformity: derivativeUniformity = severity
        case .subgroupUniformity: subgroupUniformity = severity
        }
    }
}

// MARK: - Directives

struct ASTDirective {
    var span: SourceSpan
    var diagnostic: ASTDiagnostic
}

// MARK: - Attributes

enum ASTAttributeKind {
    case align(ASTExpression)
    case binding(ASTExpression)
    case blendSrc(ASTExpression)
    case builtin(Builtin, DepthMode)
    case const
    case diagnostic(ASTDiagnostic)
    case group(ASTExpression)
    case id(ASTExpression)
    case interpolate(Interpolation)
    case invariant
    case location(ASTExpression)
    case mustUse
    case size(ASTExpression)
    case stage(ShaderStage)
    case workgroupSize(x: ASTExpression, y: ASTExpression?, z: ASTExpression?)
}

struct ASTAttribute {
    var span: SourceSpan
    var kind: ASTAttributeKind

    init(span: SourceSpan = .empty, kind: ASTAttributeKind) {
        self.span = span
        self.kind = kind
    }

    func clone(_ ctx: ASTCloneContext) -> ASTAttribute {
        let newKind: ASTAttributeKind =
            switch kind {
            case .align(let e): .align(e.clone(ctx))
            case .binding(let e): .binding(e.clone(ctx))
            case .blendSrc(let e): .blendSrc(e.clone(ctx))
            case .builtin(let b, let d): .builtin(b, d)
            case .const: .const
            case .diagnostic(let d): .diagnostic(d)
            case .group(let e): .group(e.clone(ctx))
            case .id(let e): .id(e.clone(ctx))
            case .interpolate(let i): .interpolate(i)
            case .invariant: .invariant
            case .location(let e): .location(e.clone(ctx))
            case .mustUse: .mustUse
            case .size(let e): .size(e.clone(ctx))
            case .stage(let s): .stage(s)
            case .workgroupSize(let x, let y, let z): .workgroupSize(x: x.clone(ctx), y: y?.clone(ctx), z: z?.clone(ctx))
            }
        return ASTAttribute(span: span, kind: newKind)
    }
}

// MARK: - Operations

enum ASTBinaryOperation: UInt8, Equatable, Hashable, Sendable {
    case add
    case subtract
    case multiply
    case divide
    case modulo
    case and
    case or
    case xor
    case leftShift
    case rightShift
    case equal
    case notEqual
    case greaterThan
    case greaterEqual
    case lessThan
    case lessEqual
    case shortCircuitAnd
    case shortCircuitOr

    var operatorName: String {
        switch self {
        case .add: "+"
        case .subtract: "-"
        case .multiply: "*"
        case .divide: "/"
        case .modulo: "%"
        case .and: "&"
        case .or: "|"
        case .xor: "^"
        case .leftShift: "<<"
        case .rightShift: ">>"
        case .equal: "=="
        case .notEqual: "!="
        case .greaterThan: ">"
        case .greaterEqual: ">="
        case .lessThan: "<"
        case .lessEqual: "<="
        case .shortCircuitAnd: "&&"
        case .shortCircuitOr: "||"
        }
    }
}

enum ASTUnaryOperation: UInt8, Equatable, Hashable, Sendable {
    case addressOf
    case complement
    case dereference
    case negate
    case not

    var operatorName: String {
        switch self {
        case .addressOf: "&"
        case .complement: "~"
        case .dereference: "*"
        case .negate: "-"
        case .not: "!"
        }
    }
}

enum ASTDecrementIncrementOperation: UInt8, Equatable, Hashable, Sendable {
    case increment
    case decrement
}

// MARK: - Expressions

enum ASTExpressionKind {
    // Literals
    case boolLiteral(Bool)
    case abstractIntegerLiteral(Int64)
    case signed32Literal(Int32)
    case unsigned32Literal(UInt32)
    case abstractFloatLiteral(Double)
    case float32Literal(Float)
    case float16Literal(Float16)

    // Expressions
    case identifier(ASTIdentifier)
    case binary(lhs: ASTExpression, rhs: ASTExpression, op: ASTBinaryOperation)
    case unary(expr: ASTExpression, op: ASTUnaryOperation)
    case call(ASTCallExpressionData)
    indirect case fieldAccess(base: ASTExpression, fieldName: ASTIdentifier, originalFieldName: ASTIdentifier)
    case indexAccess(base: ASTExpression, index: ASTExpression)
    case pointerDereference(target: ASTExpression)
    case identity(ASTExpression)

    // Type Expressions
    case arrayType(elementType: ASTExpression?, elementCount: ASTExpression?)
    case elaboratedType(base: ASTIdentifier, arguments: [ASTExpression])
    case referenceType(ASTExpression)
}

final class ASTCallExpressionData {
    var target: ASTExpression
    var arguments: [ASTExpression]
    var resolvedTarget: String = ""
    var isConstructor: Bool = false
    var visibility: ShaderStageSet = .all
    var validationFunction: WGSLValidationFunction? = nil

    init(target: ASTExpression, arguments: [ASTExpression]) {
        self.target = target
        self.arguments = arguments
    }

    var isBufferArrayViewCall: Bool {
        if !resolvedTarget.isEmpty {
            return resolvedTarget == "bufferArrayView"
        }
        if case .elaboratedType(let base, _) = target.kind {
            return base.id == "bufferArrayView"
        }
        return false
    }

    var isBufferViewCall: Bool {
        if !resolvedTarget.isEmpty {
            return resolvedTarget == "bufferView" || resolvedTarget == "bufferArrayView"
        }
        if case .elaboratedType(let base, _) = target.kind {
            return base.id == "bufferView" || base.id == "bufferArrayView"
        }
        return false
    }

    func isFloatToIntConversion(resultType: WGSLType?) -> Bool {
        guard isConstructor, arguments.count == 1 else {
            return false
        }
        func extractPrimitive(_ t: WGSLType?) -> PrimitiveKind? {
            guard var cur = t else { return nil }
            if case .reference(_, _, let elem, _) = cur.kind { cur = elem }
            if case .vector(let elem, _) = cur.kind { cur = elem }
            if case .primitive(let p) = cur.kind { return p }
            return nil
        }
        guard let resPrim = extractPrimitive(resultType), resPrim == .i32 || resPrim == .u32 else {
            return false
        }
        guard let argPrim = extractPrimitive(arguments[0].inferredType), argPrim == .f32 || argPrim == .f16 || argPrim == .abstractFloat
        else {
            return false
        }
        return true
    }

    func clone(_ ctx: ASTCloneContext) -> ASTCallExpressionData {
        let copy = ASTCallExpressionData(target: target.clone(ctx), arguments: arguments.map { $0.clone(ctx) })
        copy.resolvedTarget = resolvedTarget
        copy.isConstructor = isConstructor
        copy.visibility = visibility
        copy.validationFunction = validationFunction
        return copy
    }
}

final class ASTExpression {
    var span: SourceSpan
    var isLiteral: Bool
    var isIdentifier: Bool
    var kind: ASTExpressionKind
    var inferredType: WGSLType? = nil
    var evaluation: Evaluation? = nil
    var constantValue: ConstantValue? = nil
    var convertedTypeID: ObjectIdentifier? = nil

    @inline(__always)
    init(span: SourceSpan = .empty, kind: ASTExpressionKind) {
        self.span = span
        switch kind {
        case .boolLiteral, .abstractIntegerLiteral, .signed32Literal, .unsigned32Literal,
            .abstractFloatLiteral, .float32Literal, .float16Literal:
            self.isLiteral = true
            self.isIdentifier = false
        case .identifier:
            self.isLiteral = false
            self.isIdentifier = true
        default:
            self.isLiteral = false
            self.isIdentifier = false
        }
        self.kind = kind
    }

    @inline(__always)
    private static func hasChildExpressions(_ kind: borrowing ASTExpressionKind) -> Bool {
        switch kind {
        case .boolLiteral, .abstractIntegerLiteral, .signed32Literal, .unsigned32Literal,
            .abstractFloatLiteral, .float32Literal, .float16Literal, .identifier:
            return false
        default:
            return true
        }
    }

    @inline(__always)
    private static func extractNonCallChildren(from kind: borrowing ASTExpressionKind, into worklist: inout [ASTExpression]) {
        switch kind {
        case .boolLiteral, .abstractIntegerLiteral, .signed32Literal, .unsigned32Literal,
            .abstractFloatLiteral, .float32Literal, .float16Literal, .identifier, .call:
            break
        case .binary(let l, let r, _):
            if hasChildExpressions(l.kind) { worklist.append(l) }
            if hasChildExpressions(r.kind) { worklist.append(r) }
        case .unary(let e, _):
            if hasChildExpressions(e.kind) { worklist.append(e) }
        case .fieldAccess(let base, _, _):
            if hasChildExpressions(base.kind) { worklist.append(base) }
        case .indexAccess(let base, let idx):
            if hasChildExpressions(base.kind) { worklist.append(base) }
            if hasChildExpressions(idx.kind) { worklist.append(idx) }
        case .pointerDereference(let t):
            if hasChildExpressions(t.kind) { worklist.append(t) }
        case .identity(let e):
            if hasChildExpressions(e.kind) { worklist.append(e) }
        case .arrayType(let elem, let cnt):
            if let elem, hasChildExpressions(elem.kind) { worklist.append(elem) }
            if let cnt, hasChildExpressions(cnt.kind) { worklist.append(cnt) }
        case .elaboratedType(_, let args):
            for arg in args where hasChildExpressions(arg.kind) {
                worklist.append(arg)
            }
        case .referenceType(let e):
            if hasChildExpressions(e.kind) { worklist.append(e) }
        }
    }

    @inline(__always)
    private static func extractChildren(from kind: inout ASTExpressionKind, into worklist: inout [ASTExpression]) {
        var oldKind = ASTExpressionKind.boolLiteral(false)
        swap(&oldKind, &kind)
        if case .call(var callData) = oldKind {
            oldKind = .boolLiteral(false)
            while isKnownUniquelyReferenced(&callData) {
                if !callData.arguments.isEmpty {
                    var args = callData.arguments
                    callData.arguments = []
                    for arg in args where hasChildExpressions(arg.kind) {
                        worklist.append(arg)
                    }
                    args = []
                }
                if !hasChildExpressions(callData.target.kind) {
                    break
                }
                if !isKnownUniquelyReferenced(&callData.target) {
                    break
                }
                var targetKind = ASTExpressionKind.boolLiteral(false)
                swap(&targetKind, &callData.target.kind)
                if case .call(let nestedCall) = targetKind {
                    targetKind = .boolLiteral(false)
                    callData = nestedCall
                    continue
                }
                extractNonCallChildren(from: targetKind, into: &worklist)
                break
            }
            return
        }
        extractNonCallChildren(from: oldKind, into: &worklist)
    }

    @inline(never)
    private static func drainExpression(_ rootKind: inout ASTExpressionKind) {
        var worklist: [ASTExpression] = []
        extractChildren(from: &rootKind, into: &worklist)
        while !worklist.isEmpty {
            var node = worklist.removeLast()
            if !hasChildExpressions(node.kind) {
                continue
            }
            if isKnownUniquelyReferenced(&node) {
                extractChildren(from: &node.kind, into: &worklist)
            }
        }
    }

    deinit {
        if Self.hasChildExpressions(kind) {
            Self.drainExpression(&kind)
        }
    }

    func setConstantValue(_ value: ConstantValue?) {
        self.constantValue = value
        self.convertedTypeID = nil
    }

    func clone(_ ctx: ASTCloneContext) -> ASTExpression {
        let track =
            ctx.trackAllExpressions || (!ctx.sharedExpressionIDs.isEmpty && ctx.sharedExpressionIDs.contains(ObjectIdentifier(self)))
        if track {
            let id = ObjectIdentifier(self)
            if let existing = ctx.expressions[id] {
                return existing
            }
            let placeholder = ASTExpression(span: span, kind: .boolLiteral(false))
            placeholder.isLiteral = isLiteral
            placeholder.isIdentifier = isIdentifier
            ctx.expressions[id] = placeholder
            placeholder.kind = cloneKind(ctx)
            placeholder.inferredType = inferredType.map { ctx.cloneType($0) }
            placeholder.evaluation = evaluation
            placeholder.constantValue = constantValue
            placeholder.convertedTypeID = nil
            return placeholder
        }
        let cloned = ASTExpression(span: span, kind: cloneKind(ctx))
        cloned.inferredType = inferredType.map { ctx.cloneType($0) }
        cloned.evaluation = evaluation
        cloned.constantValue = constantValue
        return cloned
    }

    @inline(__always)
    private static func unwrapIdentity(_ expr: ASTExpression) -> ASTExpression {
        var current = expr
        while case .identity(let inner) = current.kind {
            current = inner
        }
        return current
    }

    @inline(__always)
    private func cloneKind(_ ctx: ASTCloneContext) -> ASTExpressionKind {
        switch kind {
        case .boolLiteral(let v): .boolLiteral(v)
        case .abstractIntegerLiteral(let v): .abstractIntegerLiteral(v)
        case .signed32Literal(let v): .signed32Literal(v)
        case .unsigned32Literal(let v): .unsigned32Literal(v)
        case .abstractFloatLiteral(let v): .abstractFloatLiteral(v)
        case .float32Literal(let v): .float32Literal(v)
        case .float16Literal(let v): .float16Literal(v)
        case .identifier(let id): .identifier(id)
        case .binary(let l, let r, let op): .binary(lhs: l.clone(ctx), rhs: r.clone(ctx), op: op)
        case .unary(let e, let op): .unary(expr: e.clone(ctx), op: op)
        case .call(let data): .call(data.clone(ctx))
        case .fieldAccess(let base, let fn, let orig): .fieldAccess(base: base.clone(ctx), fieldName: fn, originalFieldName: orig)
        case .indexAccess(let base, let idx): .indexAccess(base: base.clone(ctx), index: idx.clone(ctx))
        case .pointerDereference(let t): .pointerDereference(target: t.clone(ctx))
        case .identity(let e): .identity(Self.unwrapIdentity(e).clone(ctx))
        case .arrayType(let elem, let cnt): .arrayType(elementType: elem?.clone(ctx), elementCount: cnt?.clone(ctx))
        case .elaboratedType(let base, let args): .elaboratedType(base: base, arguments: args.map { $0.clone(ctx) })
        case .referenceType(let e): .referenceType(e.clone(ctx))
        }
    }
}

// MARK: - Statements

final class ASTContinuing {
    var body: [ASTStatement]
    var attributes: [ASTAttribute]
    var breakIf: ASTExpression?
    var diagnostics = DiagnosticContainer()

    init(body: [ASTStatement], attributes: [ASTAttribute], breakIf: ASTExpression?) {
        self.body = body
        self.attributes = attributes
        self.breakIf = breakIf
    }

    func clone(_ ctx: ASTCloneContext) -> ASTContinuing {
        let c = ASTContinuing(
            body: body.map { $0.clone(ctx) },
            attributes: attributes.map { $0.clone(ctx) },
            breakIf: breakIf?.clone(ctx)
        )
        c.diagnostics = diagnostics
        return c
    }
}

struct ASTSwitchClause {
    var selectors: [ASTExpression]
    var body: ASTCompoundStatementData

    func clone(_ ctx: ASTCloneContext) -> ASTSwitchClause {
        ASTSwitchClause(selectors: selectors.map { $0.clone(ctx) }, body: body.clone(ctx))
    }
}

final class ASTCompoundStatementData {
    var span: SourceSpan
    var attributes: [ASTAttribute]
    var statements: [ASTStatement]
    var behaviors: Behaviors = []
    var diagnostics = DiagnosticContainer()

    init(span: SourceSpan = .empty, attributes: [ASTAttribute] = [], statements: [ASTStatement] = []) {
        self.span = span
        self.attributes = attributes
        self.statements = statements
    }

    func clone(_ ctx: ASTCloneContext) -> ASTCompoundStatementData {
        let c = ASTCompoundStatementData(
            span: span,
            attributes: attributes.map { $0.clone(ctx) },
            statements: statements.map { $0.clone(ctx) }
        )
        c.behaviors = behaviors
        c.diagnostics = diagnostics
        return c
    }
}

final class ASTLoopStatementData {
    var attributes: [ASTAttribute]
    var bodyAttributes: [ASTAttribute]
    var body: [ASTStatement]
    var continuing: ASTContinuing?
    var bodyBehaviors: Behaviors = []
    var containsSwitch: Bool = false
    var bodyDiagnostics = DiagnosticContainer()

    init(attributes: [ASTAttribute], bodyAttributes: [ASTAttribute], body: [ASTStatement], continuing: ASTContinuing?) {
        self.attributes = attributes
        self.bodyAttributes = bodyAttributes
        self.body = body
        self.continuing = continuing
    }

    func clone(_ ctx: ASTCloneContext) -> ASTLoopStatementData {
        let c = ASTLoopStatementData(
            attributes: attributes.map { $0.clone(ctx) },
            bodyAttributes: bodyAttributes.map { $0.clone(ctx) },
            body: body.map { $0.clone(ctx) },
            continuing: continuing?.clone(ctx)
        )
        c.bodyBehaviors = bodyBehaviors
        c.containsSwitch = containsSwitch
        c.bodyDiagnostics = bodyDiagnostics
        return c
    }
}

final class ASTSwitchStatementData {
    var attributes: [ASTAttribute]
    var value: ASTExpression
    var bodyAttributes: [ASTAttribute]
    var clauses: [ASTSwitchClause]
    var defaultClause: ASTSwitchClause
    var isInsideLoop: Bool = false
    var isNestedInsideLoop: Bool = false
    var bodyDiagnostics = DiagnosticContainer()

    init(
        attributes: [ASTAttribute],
        value: ASTExpression,
        bodyAttributes: [ASTAttribute],
        clauses: [ASTSwitchClause],
        defaultClause: ASTSwitchClause
    ) {
        self.attributes = attributes
        self.value = value
        self.bodyAttributes = bodyAttributes
        self.clauses = clauses
        self.defaultClause = defaultClause
    }

    func clone(_ ctx: ASTCloneContext) -> ASTSwitchStatementData {
        let c = ASTSwitchStatementData(
            attributes: attributes.map { $0.clone(ctx) },
            value: value.clone(ctx),
            bodyAttributes: bodyAttributes.map { $0.clone(ctx) },
            clauses: clauses.map { $0.clone(ctx) },
            defaultClause: defaultClause.clone(ctx)
        )
        c.isInsideLoop = isInsideLoop
        c.isNestedInsideLoop = isNestedInsideLoop
        c.bodyDiagnostics = bodyDiagnostics
        return c
    }
}

final class ASTForStatementData {
    var attributes: [ASTAttribute]
    var initializer: ASTStatement?
    var test: ASTExpression?
    var update: ASTStatement?
    var body: ASTCompoundStatementData
    var isInternallyGenerated: Bool = false

    init(
        attributes: [ASTAttribute],
        initializer: ASTStatement?,
        test: ASTExpression?,
        update: ASTStatement?,
        body: ASTCompoundStatementData
    ) {
        self.attributes = attributes
        self.initializer = initializer
        self.test = test
        self.update = update
        self.body = body
    }

    func clone(_ ctx: ASTCloneContext) -> ASTForStatementData {
        let c = ASTForStatementData(
            attributes: attributes.map { $0.clone(ctx) },
            initializer: initializer?.clone(ctx),
            test: test?.clone(ctx),
            update: update?.clone(ctx),
            body: body.clone(ctx)
        )
        c.isInternallyGenerated = isInternallyGenerated
        return c
    }
}

enum ASTStatementKind {
    case assignment(lhs: ASTExpression, rhs: ASTExpression)
    case `break`
    case call(ASTExpression) // must be a .call expression
    case compoundAssignment(lhs: ASTExpression, rhs: ASTExpression, op: ASTBinaryOperation)
    case compound(ASTCompoundStatementData)
    case constAssert(ASTConstAssert)
    case `continue`(isFromSwitchToContinuing: Bool)
    case decrementIncrement(expr: ASTExpression, op: ASTDecrementIncrementOperation)
    case discard
    case `for`(ASTForStatementData)
    case `if`(test: ASTExpression, trueBody: ASTCompoundStatementData, falseBody: ASTStatement?, attributes: [ASTAttribute])
    case loop(ASTLoopStatementData)
    case phonyAssignment(rhs: ASTExpression)
    case `return`(expr: ASTExpression?)
    case `switch`(ASTSwitchStatementData)
    case variable(ASTVariable)
    case `while`(attributes: [ASTAttribute], test: ASTExpression, body: ASTCompoundStatementData)
}

final class ASTStatement {
    var span: SourceSpan
    var kind: ASTStatementKind
    var behaviors: Behaviors = []
    var diagnostics = DiagnosticContainer()

    init(span: SourceSpan = .empty, kind: ASTStatementKind) {
        self.span = span
        self.kind = kind
    }

    @inline(__always)
    private static func hasChildStatements(_ kind: borrowing ASTStatementKind) -> Bool {
        switch kind {
        case .compound, .for, .if, .loop, .switch, .while:
            return true
        default:
            return false
        }
    }

    @inline(__always)
    private static func drainCompoundData(_ data: inout ASTCompoundStatementData, into worklist: inout [ASTStatement]) {
        guard isKnownUniquelyReferenced(&data), !data.statements.isEmpty else { return }
        var stmts = data.statements
        data.statements = []
        for s in stmts where hasChildStatements(s.kind) {
            worklist.append(s)
        }
        stmts = []
    }

    private static func extractChildStatements(from kind: inout ASTStatementKind, into worklist: inout [ASTStatement]) {
        var oldKind = ASTStatementKind.break
        swap(&oldKind, &kind)
        switch oldKind {
        case .compound(var data):
            oldKind = .break
            drainCompoundData(&data, into: &worklist)
        case .for(var data):
            oldKind = .break
            if isKnownUniquelyReferenced(&data) {
                if let i = data.initializer {
                    data.initializer = nil
                    if hasChildStatements(i.kind) { worklist.append(i) }
                }
                if let u = data.update {
                    data.update = nil
                    if hasChildStatements(u.kind) { worklist.append(u) }
                }
                drainCompoundData(&data.body, into: &worklist)
            }
        case .if(_, var trueBody, let falseBody, _):
            oldKind = .break
            drainCompoundData(&trueBody, into: &worklist)
            if let falseBody, hasChildStatements(falseBody.kind) {
                worklist.append(falseBody)
            }
        case .loop(var data):
            oldKind = .break
            if isKnownUniquelyReferenced(&data) {
                if !data.body.isEmpty {
                    var stmts = data.body
                    data.body = []
                    for s in stmts where hasChildStatements(s.kind) {
                        worklist.append(s)
                    }
                    stmts = []
                }
                if var cont = data.continuing {
                    data.continuing = nil
                    if isKnownUniquelyReferenced(&cont), !cont.body.isEmpty {
                        var stmts = cont.body
                        cont.body = []
                        for s in stmts where hasChildStatements(s.kind) {
                            worklist.append(s)
                        }
                        stmts = []
                    }
                }
            }
        case .switch(var data):
            oldKind = .break
            if isKnownUniquelyReferenced(&data) {
                var clauses = data.clauses
                data.clauses = []
                for i in 0..<clauses.count {
                    drainCompoundData(&clauses[i].body, into: &worklist)
                }
                clauses = []
                drainCompoundData(&data.defaultClause.body, into: &worklist)
            }
        case .while(_, _, var body):
            oldKind = .break
            drainCompoundData(&body, into: &worklist)
        default:
            break
        }
    }

    @inline(never)
    private static func drainStatement(_ rootKind: inout ASTStatementKind) {
        var worklist: [ASTStatement] = []
        extractChildStatements(from: &rootKind, into: &worklist)
        while !worklist.isEmpty {
            var node = worklist.removeLast()
            if !hasChildStatements(node.kind) {
                continue
            }
            if isKnownUniquelyReferenced(&node) {
                extractChildStatements(from: &node.kind, into: &worklist)
            }
        }
    }

    deinit {
        if Self.hasChildStatements(kind) {
            Self.drainStatement(&kind)
        }
    }

    func clone(_ ctx: ASTCloneContext) -> ASTStatement {
        let clonedKind: ASTStatementKind =
            switch kind {
            case .assignment(let l, let r): .assignment(lhs: l.clone(ctx), rhs: r.clone(ctx))
            case .break: .break
            case .call(let e): .call(e.clone(ctx))
            case .compoundAssignment(let l, let r, let op): .compoundAssignment(lhs: l.clone(ctx), rhs: r.clone(ctx), op: op)
            case .compound(let d): .compound(d.clone(ctx))
            case .constAssert(let ca): .constAssert(ca.clone(ctx))
            case .continue(let flag): .continue(isFromSwitchToContinuing: flag)
            case .decrementIncrement(let e, let op): .decrementIncrement(expr: e.clone(ctx), op: op)
            case .discard: .discard
            case .for(let d): .for(d.clone(ctx))
            case .if(let test, let t, let f, let attrs):
                .if(test: test.clone(ctx), trueBody: t.clone(ctx), falseBody: f?.clone(ctx), attributes: attrs.map { $0.clone(ctx) })
            case .loop(let d): .loop(d.clone(ctx))
            case .phonyAssignment(let rhs): .phonyAssignment(rhs: rhs.clone(ctx))
            case .return(let e): .return(expr: e?.clone(ctx))
            case .switch(let d): .switch(d.clone(ctx))
            case .variable(let v): .variable(v.clone(ctx))
            case .while(let attrs, let test, let body):
                .while(attributes: attrs.map { $0.clone(ctx) }, test: test.clone(ctx), body: body.clone(ctx))
            }
        let s = ASTStatement(span: span, kind: clonedKind)
        s.behaviors = behaviors
        s.diagnostics = diagnostics
        return s
    }
}

// MARK: - Declarations

enum ASTVariableFlavor: UInt8, Equatable, Hashable, Sendable {
    case const
    case `let`
    case override
    case `var`

    var name: String {
        switch self {
        case .const: "const"
        case .let: "let"
        case .override: "override"
        case .var: "var"
        }
    }
}

enum ASTVariableRole: UInt8, Equatable, Hashable, Sendable {
    case userDefined
    case packedResource
}

struct ASTVariableQualifier: Equatable, Hashable, Sendable {
    var span: SourceSpan
    var addressSpace: AddressSpace
    var accessMode: AccessMode
    var hasExplicitAccessMode: Bool
}

final class ASTVariable {
    var span: SourceSpan
    var flavor: ASTVariableFlavor
    var role: ASTVariableRole
    var name: ASTIdentifier
    var originalName: ASTIdentifier
    var attributes: [ASTAttribute]
    var qualifier: ASTVariableQualifier?
    var typeName: ASTExpression?
    var initializer: ASTExpression?
    var referenceType: ASTExpression? = nil

    // Computed properties
    var storeType: WGSLType? = nil
    var addressSpace: AddressSpace? = nil
    var accessMode: AccessMode? = nil
    var binding: UInt32? = nil
    var group: UInt32? = nil
    var id: UInt32? = nil

    init(
        span: SourceSpan = .empty,
        flavor: ASTVariableFlavor,
        name: ASTIdentifier,
        qualifier: ASTVariableQualifier? = nil,
        typeName: ASTExpression? = nil,
        initializer: ASTExpression? = nil,
        attributes: [ASTAttribute] = [],
        role: ASTVariableRole = .userDefined
    ) {
        self.span = span
        self.flavor = flavor
        self.role = role
        self.name = name
        self.originalName = name
        self.qualifier = qualifier
        self.typeName = typeName
        self.initializer = initializer
        self.attributes = attributes
        if let t = typeName {
            self.storeType = t.inferredType
        } else if let initExpr = initializer {
            self.storeType = initExpr.inferredType
        }
    }

    func clone(_ ctx: ASTCloneContext) -> ASTVariable {
        let trackVar = ctx.sharedVariableIDs.contains(ObjectIdentifier(self))
        if trackVar, let existing = ctx.variables[ObjectIdentifier(self)] {
            return existing
        }
        let clonedTypeName = typeName?.clone(ctx)
        let v = ASTVariable(
            span: span,
            flavor: flavor,
            name: name,
            qualifier: qualifier,
            typeName: clonedTypeName,
            initializer: initializer?.clone(ctx),
            attributes: attributes.isEmpty ? [] : attributes.map { $0.clone(ctx) },
            role: role
        )
        v.originalName = originalName
        if let refType = referenceType {
            if case .referenceType(let inner) = refType.kind, let tn = typeName, inner === tn, let clonedTypeName {
                let clonedRef = ASTExpression(span: refType.span, kind: .referenceType(clonedTypeName))
                clonedRef.inferredType = refType.inferredType.map { ctx.cloneType($0) }
                clonedRef.evaluation = refType.evaluation
                clonedRef.constantValue = refType.constantValue
                v.referenceType = clonedRef
            } else {
                v.referenceType = refType.clone(ctx)
            }
        }
        v.storeType = storeType.map { ctx.cloneType($0) }
        v.addressSpace = addressSpace
        v.accessMode = accessMode
        v.binding = binding
        v.group = group
        v.id = id
        if trackVar {
            ctx.variables[ObjectIdentifier(self)] = v
        }
        return v
    }
}

enum ASTStructureRole: UInt8, Equatable, Hashable, Sendable {
    case userDefined
    case vertexInput
    case fragmentInput
    case computeInput
    case vertexOutput
    case vertexOutputWrapper
    case bindGroup
    case userDefinedResource
    case packedResource
    case fragmentOutput
    case fragmentOutputWrapper
}

final class ASTStructureMember {
    var span: SourceSpan
    var name: ASTIdentifier
    var originalName: ASTIdentifier
    var type: ASTExpression
    var attributes: [ASTAttribute]

    // Computed layout & attributes
    var offset: UInt32 = 0
    var padding: UInt32 = 0
    var invariant: Bool = false
    var alignment: UInt32? = nil
    var size: UInt32? = nil
    var builtin: Builtin? = nil
    var location: UInt32? = nil
    var blendSrc: UInt32? = nil
    var interpolation: Interpolation? = nil

    init(span: SourceSpan = .empty, name: ASTIdentifier, type: ASTExpression, attributes: [ASTAttribute] = []) {
        self.span = span
        self.name = name
        self.originalName = name
        self.type = type
        self.attributes = attributes
    }

    func clone(_ ctx: ASTCloneContext) -> ASTStructureMember {
        let m = ASTStructureMember(
            span: span,
            name: name,
            type: type.clone(ctx),
            attributes: attributes.map { $0.clone(ctx) }
        )
        m.originalName = originalName
        m.offset = offset
        m.padding = padding
        m.invariant = invariant
        m.alignment = alignment
        m.size = size
        m.builtin = builtin
        m.location = location
        m.blendSrc = blendSrc
        m.interpolation = interpolation
        return m
    }
}

final class ASTStructure {
    var span: SourceSpan
    var name: ASTIdentifier
    var members: [ASTStructureMember]
    var role: ASTStructureRole
    weak var original: ASTStructure?
    weak var packed: ASTStructure?
    weak var inferredType: WGSLType? = nil

    // Computed properties
    var hasSizeOrAlignmentAttributes: Bool = false
    var size: UInt32? = nil
    var alignment: UInt32? = nil

    init(
        span: SourceSpan = .empty,
        name: ASTIdentifier,
        members: [ASTStructureMember],
        role: ASTStructureRole,
        original: ASTStructure? = nil
    ) {
        self.span = span
        self.name = name
        self.members = members
        self.role = role
        self.original = original
        if let original {
            original.packed = self
            self.size = original.size
            self.alignment = original.alignment
        }
    }

    func clone(_ ctx: ASTCloneContext) -> ASTStructure {
        if let existing = ctx.structures[ObjectIdentifier(self)] {
            return existing
        }
        let cloned = ASTStructure(span: span, name: name, members: [], role: role, original: nil)
        ctx.structures[ObjectIdentifier(self)] = cloned
        cloned.members = members.map { $0.clone(ctx) }
        if let orig = original {
            cloned.original = orig.clone(ctx)
            cloned.original?.packed = cloned
        }
        cloned.hasSizeOrAlignmentAttributes = hasSizeOrAlignmentAttributes
        cloned.size = size
        cloned.alignment = alignment
        cloned.inferredType = inferredType.map { ctx.cloneType($0) }
        return cloned
    }
}

enum ASTParameterRole: UInt8, Equatable, Hashable, Sendable {
    case userDefined
    case stageIn
    case bindGroup
    case packedResource
}

final class ASTParameter {
    var span: SourceSpan
    var name: ASTIdentifier
    var typeName: ASTExpression
    var attributes: [ASTAttribute]
    var role: ASTParameterRole

    // Computed attributes
    var invariant: Bool = false
    var builtin: Builtin? = nil
    var location: UInt32? = nil
    var interpolation: Interpolation? = nil

    init(
        span: SourceSpan = .empty,
        name: ASTIdentifier,
        typeName: ASTExpression,
        attributes: [ASTAttribute] = [],
        role: ASTParameterRole = .userDefined
    ) {
        self.span = span
        self.name = name
        self.typeName = typeName
        self.attributes = attributes
        self.role = role
    }

    func clone(_ ctx: ASTCloneContext) -> ASTParameter {
        let p = ASTParameter(
            span: span,
            name: name,
            typeName: typeName.clone(ctx),
            attributes: attributes.map { $0.clone(ctx) },
            role: role
        )
        p.invariant = invariant
        p.builtin = builtin
        p.location = location
        p.interpolation = interpolation
        return p
    }
}

struct ASTWorkgroupSize {
    var x: ASTExpression
    var y: ASTExpression?
    var z: ASTExpression?

    func clone(_ ctx: ASTCloneContext) -> ASTWorkgroupSize {
        ASTWorkgroupSize(x: x.clone(ctx), y: y?.clone(ctx), z: z?.clone(ctx))
    }
}

final class ASTFunction {
    var span: SourceSpan
    var name: ASTIdentifier
    var originalName: String
    var parameters: [ASTParameter]
    var attributes: [ASTAttribute]
    var returnAttributes: [ASTAttribute]
    var returnType: ASTExpression?
    var body: ASTCompoundStatementData
    var containsLoop: Bool = false
    var diagnostics = DiagnosticContainer()

    // Computed attributes
    var mustUse: Bool = false
    var stage: ShaderStage? = nil
    var workgroupSize: ASTWorkgroupSize? = nil
    var returnTypeInvariant: Bool = false
    var returnTypeBuiltin: Builtin? = nil
    var returnTypeInterpolation: Interpolation? = nil
    var returnTypeLocation: UInt32? = nil

    init(
        span: SourceSpan = .empty,
        name: ASTIdentifier,
        parameters: [ASTParameter],
        returnType: ASTExpression?,
        body: ASTCompoundStatementData,
        attributes: [ASTAttribute] = [],
        returnAttributes: [ASTAttribute] = []
    ) {
        self.span = span
        self.name = name
        self.originalName = name.id
        self.parameters = parameters
        self.returnType = returnType
        self.body = body
        self.attributes = attributes
        self.returnAttributes = returnAttributes
    }

    func clone(_ ctx: ASTCloneContext) -> ASTFunction {
        if let existing = ctx.functions[ObjectIdentifier(self)] {
            return existing
        }
        let cloned = ASTFunction(
            span: span,
            name: name,
            parameters: [],
            returnType: nil,
            body: ASTCompoundStatementData(),
            attributes: [],
            returnAttributes: []
        )
        ctx.functions[ObjectIdentifier(self)] = cloned
        cloned.originalName = originalName
        cloned.parameters = parameters.map { $0.clone(ctx) }
        cloned.attributes = attributes.map { $0.clone(ctx) }
        cloned.returnAttributes = returnAttributes.map { $0.clone(ctx) }
        cloned.returnType = returnType?.clone(ctx)
        cloned.body = body.clone(ctx)
        cloned.containsLoop = containsLoop
        cloned.diagnostics = diagnostics
        cloned.mustUse = mustUse
        cloned.stage = stage
        cloned.workgroupSize = workgroupSize?.clone(ctx)
        cloned.returnTypeInvariant = returnTypeInvariant
        cloned.returnTypeBuiltin = returnTypeBuiltin
        cloned.returnTypeInterpolation = returnTypeInterpolation
        cloned.returnTypeLocation = returnTypeLocation
        return cloned
    }
}

final class ASTTypeAlias {
    var span: SourceSpan
    var name: ASTIdentifier
    var type: ASTExpression

    init(span: SourceSpan = .empty, name: ASTIdentifier, type: ASTExpression) {
        self.span = span
        self.name = name
        self.type = type
    }

    func clone(_ ctx: ASTCloneContext) -> ASTTypeAlias {
        ASTTypeAlias(span: span, name: name, type: type.clone(ctx))
    }
}

struct ASTConstAssert {
    var span: SourceSpan
    var test: ASTExpression

    init(span: SourceSpan = .empty, test: ASTExpression) {
        self.span = span
        self.test = test
    }

    func clone(_ ctx: ASTCloneContext) -> ASTConstAssert {
        ASTConstAssert(span: span, test: test.clone(ctx))
    }
}

enum ASTDeclaration {
    case function(ASTFunction)
    case variable(ASTVariable)
    case structure(ASTStructure)
    case typeAlias(ASTTypeAlias)
    case constAssert(ASTConstAssert)

    var span: SourceSpan {
        switch self {
        case .function(let f): f.span
        case .variable(let v): v.span
        case .structure(let s): s.span
        case .typeAlias(let t): t.span
        case .constAssert(let c): c.span
        }
    }

    var name: ASTIdentifier? {
        switch self {
        case .function(let f): f.name
        case .variable(let v): v.name
        case .structure(let s): s.name
        case .typeAlias(let t): t.name
        case .constAssert: nil
        }
    }

    func clone(_ ctx: ASTCloneContext) -> ASTDeclaration {
        switch self {
        case .function(let f): .function(f.clone(ctx))
        case .variable(let v): .variable(v.clone(ctx))
        case .structure(let s): .structure(s.clone(ctx))
        case .typeAlias(let t): .typeAlias(t.clone(ctx))
        case .constAssert(let c): .constAssert(c.clone(ctx))
        }
    }
}

// MARK: - Clone Context & Buffer View Tracking

final class ASTCloneContext {
    let typeStore: TypeStore
    var trackAllExpressions: Bool = false
    var sharedExpressionIDs: Set<ObjectIdentifier> = []
    var sharedVariableIDs: Set<ObjectIdentifier> = []
    var expressions: [ObjectIdentifier: ASTExpression] = [:]
    var variables: [ObjectIdentifier: ASTVariable] = [:]
    var structures: [ObjectIdentifier: ASTStructure] = [:]
    var functions: [ObjectIdentifier: ASTFunction] = [:]
    var types: [ObjectIdentifier: WGSLType] = [:]

    init(typeStore: TypeStore) {
        self.typeStore = typeStore
    }

    @inline(__always)
    func cloneType(_ type: WGSLType) -> WGSLType {
        if type.isSharedBuiltin {
            return type
        }
        let typeID = ObjectIdentifier(type)
        if let existing = types[typeID] {
            return existing
        }
        if case .structure(let s, let fields) = type.kind {
            let clonedStruct = s.clone(self)
            if let existing = types[typeID] {
                return existing
            }
            let clonedStructType = typeStore.structType(
                structure: clonedStruct,
                fields: fields.mapValues { cloneType($0) }
            )
            types[typeID] = clonedStructType
            return clonedStructType
        }
        let cloned: WGSLType =
            switch type.kind {
            case .primitive, .textureDepth, .atomic, .typeConstructor:
                type
            case .textureStorage(let kind, let format, let access):
                typeStore.textureStorageType(kind: kind, format: format, access: access)
            case .vector(let elem, let size):
                typeStore.vectorType(size: size, element: cloneType(elem))
            case .matrix(let elem, let cols, let rows):
                typeStore.matrixType(columns: cols, rows: rows, element: cloneType(elem))
            case .array(let elem, let size):
                switch size {
                case .runtime:
                    typeStore.arrayType(element: cloneType(elem), size: .runtime)
                case .constant(let n):
                    typeStore.arrayType(element: cloneType(elem), size: .constant(n))
                case .override(let e):
                    typeStore.arrayType(element: cloneType(elem), size: .override(e.clone(self)))
                }
            case .buffer(let size):
                switch size {
                case .unsized:
                    typeStore.bufferType(.unsized)
                case .constant(let n):
                    typeStore.bufferType(.constant(n))
                case .override(let e):
                    typeStore.bufferType(.override(e.clone(self)))
                }
            case .structure:
                preconditionFailure("Handled above")
            case .primitiveStruct(let kind, _, let values):
                switch kind {
                case .frexpResult:
                    typeStore.frexpResultType(fract: cloneType(values[0]), exp: cloneType(values[1]))
                case .modfResult:
                    typeStore.modfResultType(fract: cloneType(values[0]), whole: cloneType(values[1]))
                case .atomicCompareExchangeResult:
                    typeStore.atomicCompareExchangeResultType(cloneType(values[0]))
                }
            case .function(let params, let res, let mustUse, let isEP):
                typeStore.functionType(
                    parameters: params.map { cloneType($0) },
                    result: cloneType(res),
                    mustUse: mustUse,
                    isEntryPoint: isEP
                )
            case .texture(let kind, let elem):
                typeStore.textureType(kind: kind, element: cloneType(elem))
            case .reference(let space, let access, let elem, let isVecComp):
                typeStore.referenceType(addressSpace: space, element: cloneType(elem), accessMode: access, isVectorComponent: isVecComp)
            case .pointer(let space, let access, let elem):
                typeStore.pointerType(addressSpace: space, element: cloneType(elem), accessMode: access)
            }
        types[typeID] = cloned
        return cloned
    }
}

struct BufferViewBoundsBinding {
    var bufferViewCall: ASTExpression
    var boundsExpr: ASTExpression
    var argumentIndex: UInt32
}

struct BufferViewCheck {
    var minBytes: UInt64 = 0
    var requiredAlign: UInt32 = 1
    var arrayOffset: UInt32 = 0
    var arrayStride: UInt64 = 0
    var isArrayView: Bool = false
    var offsetExpr: ASTExpression? = nil
    var sizeExpr: ASTExpression? = nil
    var span: SourceSpan = .empty

    func clone(_ ctx: ASTCloneContext) -> BufferViewCheck {
        BufferViewCheck(
            minBytes: minBytes,
            requiredAlign: requiredAlign,
            arrayOffset: arrayOffset,
            arrayStride: arrayStride,
            isArrayView: isArrayView,
            offsetExpr: offsetExpr?.clone(ctx),
            sizeExpr: sizeExpr?.clone(ctx),
            span: span
        )
    }
}

struct ParamBufferViewCheck {
    var parameterIndex: UInt32
    var check: BufferViewCheck
}

struct ResolvedBufferViewCheck {
    var fixedBufferSize: UInt32?
    var overrideBufferSizeExpr: ASTExpression?
    var check: BufferViewCheck

    func clone(_ ctx: ASTCloneContext) -> ResolvedBufferViewCheck {
        ResolvedBufferViewCheck(
            fixedBufferSize: fixedBufferSize,
            overrideBufferSizeExpr: overrideBufferSizeExpr?.clone(ctx),
            check: check.clone(ctx)
        )
    }
}

typealias OverrideValidator = (SwiftWGSLShaderModule, [String: ConstantValue]) -> CompilationMessage?

// MARK: - Shader Module

final class SwiftWGSLShaderModule {
    let source: WGSLSourceBuffer
    let configuration: WGSLConfiguration
    var declarations: [ASTDeclaration] = []
    var directives: [ASTDirective] = []
    var types: TypeStore
    var diagnostics = DiagnosticContainer()
    var callGraph = WGSLCallGraph()
    var enabledExtensions = ExtensionSet()
    var requiredFeatures = LanguageFeatureSet()
    var pipelineOverrideIDs: Set<UInt32> = []
    var overrides: [ASTVariable] = []
    var overrideValidations: [OverrideValidator] = []

    // Indexed expressions for workgroup_size evaluation across C ABI (1-based IDs; 0 means none)
    var workgroupSizeExpressions: ContiguousArray<ASTExpression> = []

    // Feature/helper flags
    var usesExternalTextures = false
    var usesPackArray = false
    var usesUnpackArray = false
    var usesPackVector = false
    var usesUnpackVector = false
    var usesWorkgroupUniformLoad = false
    var usesWorkgroupUniformLoadAtomic = false
    var usesDivision = false
    var usesModulo = false
    var usesFrexp = false
    var usesModf = false
    var usesAtomicCompareExchange = false
    var usesFragDepth = false
    var usesDot = false
    var usesFirstLeadingBit = false
    var usesFirstTrailingBit = false
    var usesSign = false
    var usesSampleMask = false
    var usesFrontFacing = false
    var usesSampleIndex = false
    var usesDot4I8Packed = false
    var usesDot4U8Packed = false
    var usesExtractBits = false
    var usesPackedVec3 = false
    var usesMin = false
    var usesFtoi = false
    var usesInsertBits = false
    var usesZeroWorkgroupVar = false
    var usesBufferView = false
    var usesSubSatU32 = false
    var usesUniformitySensitiveBuiltins = false
    var usesSubgroupBuiltins = false
    var hasDiscardStatement = false
    var hasRestrictedVisibilityCall = false
    var needsPointerRewrite = false
    var needsDeferredMangleAndEvalOrder = false
    var hasShortCircuitConstant = false
    var hasMutatingBoundsCheckOverride = false
    var extraConstantMemoryBytes: Int = 0
    var constantValueUndoLog: [(ASTExpression, ConstantValue?)]? = nil

    @inline(__always)
    func isPureConstant(_ expr: ASTExpression) -> Bool {
        !hasShortCircuitConstant && expr.constantValue != nil && expr.evaluation == .constant
    }

    // Buffer view tracking
    var boundBufferViewsForIndexAccess: [ObjectIdentifier: BufferViewBoundsBinding] = [:]
    var boundBufferViewsForCall: [ObjectIdentifier: [BufferViewBoundsBinding]] = [:]
    var bufferViewBoundsSizeExprs: [ObjectIdentifier: ASTExpression] = [:]
    var paramBufferViewChecks: [ObjectIdentifier: [ParamBufferViewCheck]] = [:]
    var resolvedBufferViewChecks: [ObjectIdentifier: [ResolvedBufferViewCheck]] = [:]
    var unsizedBufferMinSizes: [ObjectIdentifier: [ObjectIdentifier: UInt64]] = [:]

    init(source: WGSLSourceBuffer, configuration: WGSLConfiguration, sharedTypes: TypeStore) {
        self.source = source
        self.configuration = configuration
        self.types = TypeStore(sharedBase: sharedTypes)
    }

    func hasFeature(_ name: String) -> Bool {
        configuration.supportedFeatures.contains(name)
    }

    func containsOverride(_ key: String) -> Bool {
        for variable in overrides {
            let name = variable.id.map { String($0) } ?? variable.originalName.id
            if name.utf8.elementsEqual(key.utf8) {
                return true
            }
        }
        return false
    }

    func registerWorkgroupSizeExpression(_ expr: ASTExpression) -> UInt32 {
        let count = workgroupSizeExpressions.count
        var i = 0
        while i < count {
            if workgroupSizeExpressions[i] === expr {
                return UInt32(i &+ 1)
            }
            i &+= 1
        }
        workgroupSizeExpressions.append(expr)
        return UInt32(workgroupSizeExpressions.count)
    }

    @inline(__always)
    func workgroupSizeExpression(forID id: UInt32) -> ASTExpression? {
        guard id != 0 else { return nil }
        let idx = Int(id &- 1)
        return idx < workgroupSizeExpressions.count ? workgroupSizeExpressions[idx] : nil
    }

    func clearBufferViewBindings() {
        boundBufferViewsForIndexAccess.removeAll()
        boundBufferViewsForCall.removeAll()
        bufferViewBoundsSizeExprs.removeAll()
    }

    func addBoundBufferViewForCall(_ call: ASTExpression, _ binding: BufferViewBoundsBinding) {
        boundBufferViewsForCall[ObjectIdentifier(call), default: []].append(binding)
    }

    func moveBoundBufferViewForIndexAccess(from: ASTExpression, to: ASTExpression) {
        if from === to { return }
        if let binding = boundBufferViewsForIndexAccess.removeValue(forKey: ObjectIdentifier(from)) {
            boundBufferViewsForIndexAccess[ObjectIdentifier(to)] = binding
        }
    }

    func moveBoundBufferViewsForCall(from: ASTExpression, to: ASTExpression) {
        if from === to { return }
        if let bindings = boundBufferViewsForCall.removeValue(forKey: ObjectIdentifier(from)) {
            boundBufferViewsForCall[ObjectIdentifier(to)] = bindings
        }
    }

    func moveBufferViewBoundsSizeExpr(from: ASTExpression, to: ASTExpression) {
        if from === to { return }
        if let bv = bufferViewBoundsSizeExprs.removeValue(forKey: ObjectIdentifier(from)) {
            bufferViewBoundsSizeExprs[ObjectIdentifier(to)] = bv
        }
    }

    func addUnsizedBufferMinSize(fn: ASTFunction, globalVar: ASTVariable, minBytes: UInt64) {
        let fnKey = ObjectIdentifier(fn)
        let varKey = ObjectIdentifier(globalVar)
        if let existing = unsizedBufferMinSizes[fnKey]?[varKey] {
            unsizedBufferMinSizes[fnKey]?[varKey] = max(existing, minBytes)
        } else {
            unsizedBufferMinSizes[fnKey, default: [:]][varKey] = minBytes
        }
    }

    static func validateBufferViewBounds(
        _ check: BufferViewCheck,
        bufferSize: UInt64?,
        rawOffset: Int64?,
        rawSize: Int64?
    ) -> CompilationMessage? {
        if check.minBytes > UInt64(UInt32.max) {
            return CompilationMessage("buffer view minimum type size overflows u32", check.span)
        }
        if let bufferSize, bufferSize < check.minBytes {
            return CompilationMessage("buffer size (\(bufferSize)) is smaller than minimum view size (\(check.minBytes))", check.span)
        }
        var validatedOffset: UInt64? = nil
        if let rawOffset {
            if rawOffset < 0 || rawOffset > Int64(UInt32.max) {
                return CompilationMessage("buffer view offset (\(rawOffset)) is out of range", check.span)
            }
            let uOffset = UInt64(rawOffset)
            if uOffset % UInt64(check.requiredAlign) != 0 {
                return CompilationMessage("buffer view offset (\(uOffset)) must be a multiple of \(check.requiredAlign)", check.span)
            }
            if uOffset + check.minBytes > UInt64(UInt32.max) {
                return CompilationMessage("buffer view offset + type size overflows u32", check.span)
            }
            if let bufferSize, uOffset + check.minBytes > bufferSize {
                return CompilationMessage("buffer view offset + type size exceeds buffer size", check.span)
            }
            validatedOffset = uOffset
        }
        if check.isArrayView, let rawSize {
            if rawSize < Int64(check.minBytes) || rawSize > Int64(UInt32.max) {
                return CompilationMessage("bufferArrayView size (\(rawSize)) is out of range", check.span)
            }
            let uSize = UInt64(rawSize)
            if (uSize - UInt64(check.arrayOffset)) % check.arrayStride != 0 {
                return CompilationMessage(
                    "bufferArrayView trailing array byte size must be a multiple of stride (\(check.arrayStride))",
                    check.span
                )
            }
            if let bufferSize, uSize > bufferSize {
                return CompilationMessage("bufferArrayView size exceeds buffer size", check.span)
            }
            if let validatedOffset {
                if validatedOffset + uSize > UInt64(UInt32.max) {
                    return CompilationMessage("bufferArrayView offset + size overflows u32", check.span)
                }
                if let bufferSize, validatedOffset + uSize > bufferSize {
                    return CompilationMessage("bufferArrayView offset + size exceeds buffer size", check.span)
                }
            }
        }
        return nil
    }

    var moduleID: UInt64 = 0
    var initialDeclarationCount: Int = 0
    var isSharedInCache: Bool = false
    var consumedInPlace: Bool = false
    var cleanBackup: SwiftWGSLShaderModule? = nil

    func memoryFootprint() -> Int {
        let declCount = initialDeclarationCount > 0 ? initialDeclarationCount : declarations.count
        return 16384 + source.count * 4 + declCount * 256 + extraConstantMemoryBytes
    }

    /// Deep-clones this checked module for an isolated `prepare()` + `generate()` run.
    ///
    /// Avoids mutating the cached static-checked AST and eliminates CompilationScope undo-log complexity.
    func cloneForPrepare(requestedEntryPoints: Set<String>? = nil) -> (SwiftWGSLShaderModule, ASTCloneContext) {
        let copy = SwiftWGSLShaderModule(source: source, configuration: configuration, sharedTypes: types)
        let ctx = ASTCloneContext(typeStore: copy.types)
        ctx.trackAllExpressions = !overrides.isEmpty

        // Determine reachable functions if preparing a specific subset of entry points.
        var reachableFunctions: Set<ObjectIdentifier>? = nil
        if let requestedEntryPoints, !requestedEntryPoints.isEmpty {
            let exactRequested = Set(requestedEntryPoints.map { ExactString($0) })
            var reachable: Set<ObjectIdentifier> = []
            var queue: [ASTFunction] = []
            for ep in callGraph.entrypoints where exactRequested.contains(ExactString(ep.originalName)) {
                let id = ObjectIdentifier(ep.function)
                if reachable.insert(id).inserted {
                    queue.append(ep.function)
                }
            }
            var head = 0
            while head < queue.count {
                let fn = queue[head]
                head += 1
                for callee in callGraph.callees(for: fn) {
                    let cid = ObjectIdentifier(callee.target)
                    if reachable.insert(cid).inserted {
                        queue.append(callee.target)
                    }
                }
            }
            if !reachable.isEmpty {
                reachableFunctions = reachable
            }
        }

        // Collect only the shared expression & variable IDs that actually need identity preservation.
        for g in callGraph.globals {
            ctx.sharedVariableIDs.insert(ObjectIdentifier(g.declaration))
        }
        for o in overrides {
            ctx.sharedVariableIDs.insert(ObjectIdentifier(o))
        }
        for (fnId, varMap) in unsizedBufferMinSizes {
            if let reachableFunctions, !reachableFunctions.contains(fnId) { continue }
            for (varId, _) in varMap {
                ctx.sharedVariableIDs.insert(varId)
            }
        }
        if !ctx.trackAllExpressions {
            for (fnId, callees) in callGraph.calleeMap {
                if let reachableFunctions, !reachableFunctions.contains(fnId) { continue }
                for c in callees {
                    for (_, callExpr) in c.callSites {
                        ctx.sharedExpressionIDs.insert(ObjectIdentifier(callExpr))
                    }
                }
            }
            for expr in workgroupSizeExpressions {
                ctx.sharedExpressionIDs.insert(ObjectIdentifier(expr))
            }
            for (fnId, checks) in resolvedBufferViewChecks {
                if let reachableFunctions, !reachableFunctions.contains(fnId) { continue }
                for chk in checks {
                    if let ov = chk.overrideBufferSizeExpr { ctx.sharedExpressionIDs.insert(ObjectIdentifier(ov)) }
                    if let o = chk.check.offsetExpr { ctx.sharedExpressionIDs.insert(ObjectIdentifier(o)) }
                    if let s = chk.check.sizeExpr { ctx.sharedExpressionIDs.insert(ObjectIdentifier(s)) }
                }
            }
        }

        copy.directives = directives
        copy.diagnostics = diagnostics
        copy.enabledExtensions = enabledExtensions
        copy.requiredFeatures = requiredFeatures
        copy.pipelineOverrideIDs = pipelineOverrideIDs

        copy.usesExternalTextures = usesExternalTextures
        copy.usesPackArray = usesPackArray
        copy.usesUnpackArray = usesUnpackArray
        copy.usesPackVector = usesPackVector
        copy.usesUnpackVector = usesUnpackVector
        copy.usesWorkgroupUniformLoad = usesWorkgroupUniformLoad
        copy.usesWorkgroupUniformLoadAtomic = usesWorkgroupUniformLoadAtomic
        copy.usesDivision = usesDivision
        copy.usesModulo = usesModulo
        copy.usesFrexp = usesFrexp
        copy.usesModf = usesModf
        copy.usesAtomicCompareExchange = usesAtomicCompareExchange
        copy.usesFragDepth = usesFragDepth
        copy.usesDot = usesDot
        copy.usesFirstLeadingBit = usesFirstLeadingBit
        copy.usesFirstTrailingBit = usesFirstTrailingBit
        copy.usesSign = usesSign
        copy.usesSampleMask = usesSampleMask
        copy.usesFrontFacing = usesFrontFacing
        copy.usesSampleIndex = usesSampleIndex
        copy.usesDot4I8Packed = usesDot4I8Packed
        copy.usesDot4U8Packed = usesDot4U8Packed
        copy.usesExtractBits = usesExtractBits
        copy.usesPackedVec3 = usesPackedVec3
        copy.usesMin = usesMin
        copy.usesFtoi = usesFtoi
        copy.usesInsertBits = usesInsertBits
        copy.usesZeroWorkgroupVar = usesZeroWorkgroupVar
        copy.usesBufferView = usesBufferView
        copy.usesSubSatU32 = usesSubSatU32
        copy.usesUniformitySensitiveBuiltins = usesUniformitySensitiveBuiltins
        copy.usesSubgroupBuiltins = usesSubgroupBuiltins
        copy.needsDeferredMangleAndEvalOrder = needsDeferredMangleAndEvalOrder
        copy.hasShortCircuitConstant = hasShortCircuitConstant

        var clonedDecls: [ASTDeclaration] = []
        clonedDecls.reserveCapacity(declarations.count)
        for decl in declarations {
            if let reachableFunctions, case .function(let fn) = decl, !reachableFunctions.contains(ObjectIdentifier(fn)) {
                continue
            }
            clonedDecls.append(decl.clone(ctx))
        }
        copy.declarations = clonedDecls
        copy.overrides = overrides.map { $0.clone(ctx) }
        copy.callGraph = callGraph.clone(ctx, reachableFunctions: reachableFunctions)

        if !workgroupSizeExpressions.isEmpty {
            copy.workgroupSizeExpressions.reserveCapacity(workgroupSizeExpressions.count)
            for expr in workgroupSizeExpressions {
                copy.workgroupSizeExpressions.append(expr.clone(ctx))
            }
        }

        for (fnId, checks) in resolvedBufferViewChecks {
            if let clonedFn = ctx.functions[fnId] {
                copy.resolvedBufferViewChecks[ObjectIdentifier(clonedFn)] = checks.map { $0.clone(ctx) }
            }
        }
        for (fnId, varMap) in unsizedBufferMinSizes {
            if let clonedFn = ctx.functions[fnId] {
                var newMap: [ObjectIdentifier: UInt64] = [:]
                for (varId, minBytes) in varMap {
                    if let clonedVar = ctx.variables[varId] {
                        newMap[ObjectIdentifier(clonedVar)] = minBytes
                    }
                }
                copy.unsizedBufferMinSizes[ObjectIdentifier(clonedFn)] = newMap
            }
        }
        return (copy, ctx)
    }
}

// MARK: - Swizzle Helper

func vectorSwizzleComponentIndex(_ ch: UInt8) -> UInt32? {
    switch ch {
    case 0x78, 0x72: 0 // x, r
    case 0x79, 0x67: 1 // y, g
    case 0x7A, 0x62: 2 // z, b
    case 0x77, 0x61: 3 // w, a
    default: nil
    }
}

// MARK: - AST Expression String Dumper (used by WGSLType.description for override-sized arrays/buffers)

func dumpExpression(_ expr: ASTExpression) -> String {
    switch expr.kind {
    case .boolLiteral(let v):
        return v ? "true" : "false"
    case .abstractIntegerLiteral(let v):
        return String(v)
    case .signed32Literal(let v):
        return "\(v)i"
    case .unsigned32Literal(let v):
        return "\(v)u"
    case .abstractFloatLiteral(let v):
        return String(v)
    case .float32Literal(let v):
        return "\(v)f"
    case .float16Literal(let v):
        return "\(v)h"
    case .identifier(let ident):
        return ident.id
    case .binary(let l, let r, let op):
        return "(\(dumpExpression(l)) \(op.operatorName) \(dumpExpression(r)))"
    case .unary(let e, let op):
        return "(\(op.operatorName)\(dumpExpression(e)))"
    case .call(let data):
        let args = data.arguments.map { dumpExpression($0) }.joined(separator: ", ")
        return "\(dumpExpression(data.target))(\(args))"
    case .fieldAccess(let base, let fieldName, _):
        return "\(dumpExpression(base)).\(fieldName.id)"
    case .indexAccess(let base, let idx):
        return "\(dumpExpression(base))[\(dumpExpression(idx))]"
    case .pointerDereference(let target):
        return "(*\(dumpExpression(target)))"
    case .identity(var e):
        while case .identity(let inner) = e.kind {
            e = inner
        }
        return dumpExpression(e)
    case .arrayType(let elem, let cnt):
        if let elem {
            if let cnt {
                return "array<\(dumpExpression(elem)), \(dumpExpression(cnt))>"
            }
            return "array<\(dumpExpression(elem))>"
        }
        return "array"
    case .elaboratedType(let base, let args):
        let argsStr = args.map { dumpExpression($0) }.joined(separator: ", ")
        return "\(base.id)<\(argsStr)>"
    case .referenceType(let e):
        return dumpExpression(e)
    }
}
