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

enum PrimitiveKind: UInt8, Hashable, Sendable {
    case abstractInt
    case i32
    case u32
    case abstractFloat
    case f16
    case f32
    case void
    case bool
    case sampler
    case samplerComparison
    case textureExternal
    case accessMode
    case texelFormat
    case addressSpace

    var name: String {
        switch self {
        case .abstractInt: "<AbstractInt>"
        case .i32: "i32"
        case .u32: "u32"
        case .abstractFloat: "<AbstractFloat>"
        case .f16: "f16"
        case .f32: "f32"
        case .void: "void"
        case .bool: "bool"
        case .sampler: "sampler"
        case .samplerComparison: "sampler_comparison"
        case .textureExternal: "texture_external"
        case .accessMode: "access_mode"
        case .texelFormat: "texel_format"
        case .addressSpace: "address_space"
        }
    }
}

enum TextureKind: UInt8, CaseIterable, Hashable, Sendable {
    case texture1d = 1
    case texture2d
    case texture2dArray
    case texture3d
    case textureCube
    case textureCubeArray
    case textureMultisampled2d

    var name: String {
        switch self {
        case .texture1d: "texture_1d"
        case .texture2d: "texture_2d"
        case .texture2dArray: "texture_2d_array"
        case .texture3d: "texture_3d"
        case .textureCube: "texture_cube"
        case .textureCubeArray: "texture_cube_array"
        case .textureMultisampled2d: "texture_multisampled_2d"
        }
    }
}

enum TextureStorageKind: UInt8, CaseIterable, Hashable, Sendable {
    case textureStorage1d = 1
    case textureStorage2d
    case textureStorage2dArray
    case textureStorage3d

    var name: String {
        switch self {
        case .textureStorage1d: "texture_storage_1d"
        case .textureStorage2d: "texture_storage_2d"
        case .textureStorage2dArray: "texture_storage_2d_array"
        case .textureStorage3d: "texture_storage_3d"
        }
    }
}

enum TextureDepthKind: UInt8, CaseIterable, Hashable, Sendable {
    case textureDepth2d = 1
    case textureDepth2dArray
    case textureDepthCube
    case textureDepthCubeArray
    case textureDepthMultisampled2d

    var name: String {
        switch self {
        case .textureDepth2d: "texture_depth_2d"
        case .textureDepth2dArray: "texture_depth_2d_array"
        case .textureDepthCube: "texture_depth_cube"
        case .textureDepthCubeArray: "texture_depth_cube_array"
        case .textureDepthMultisampled2d: "texture_depth_multisampled_2d"
        }
    }
}

enum PrimitiveStructKind: UInt8, Hashable, Sendable {
    case frexpResult = 0
    case modfResult = 1
    case atomicCompareExchangeResult = 2

    func fieldIndex(for name: String) -> Int? {
        switch self {
        case .frexpResult:
            switch name {
            case "fract": 0
            case "exp": 1
            default: nil
            }
        case .modfResult:
            switch name {
            case "fract": 0
            case "whole": 1
            default: nil
            }
        case .atomicCompareExchangeResult:
            switch name {
            case "old_value": 0
            case "exchanged": 1
            default: nil
            }
        }
    }
}

enum ArraySize: Equatable {
    case runtime
    case constant(UInt32)
    case override(ASTExpression)

    var isRuntimeSized: Bool {
        if case .runtime = self { return true }
        return false
    }

    var isCreationFixed: Bool {
        if case .constant = self { return true }
        return false
    }

    var isOverrideSized: Bool {
        if case .override = self { return true }
        return false
    }

    static func == (lhs: ArraySize, rhs: ArraySize) -> Bool {
        switch (lhs, rhs) {
        case (.runtime, .runtime): true
        case (.constant(let a), .constant(let b)): a == b
        case (.override(let a), .override(let b)): a === b
        default: false
        }
    }
}

enum BufferSize: Equatable {
    case unsized
    case constant(UInt32)
    case override(ASTExpression)

    var isUnsized: Bool {
        if case .unsized = self { return true }
        return false
    }

    var isCreationFixed: Bool {
        if case .constant = self { return true }
        return false
    }

    var isOverrideSized: Bool {
        if case .override = self { return true }
        return false
    }

    static func == (lhs: BufferSize, rhs: BufferSize) -> Bool {
        switch (lhs, rhs) {
        case (.unsized, .unsized): true
        case (.constant(let a), .constant(let b)): a == b
        case (.override(let a), .override(let b)): a === b
        default: false
        }
    }
}

typealias TypeConstructorFn = (TypeChecker, ASTExpression, ASTIdentifier, [ASTExpression]) throws -> WGSLType

enum WGSLTypeKind {
    case primitive(PrimitiveKind)
    case vector(element: WGSLType, size: UInt8)
    case matrix(element: WGSLType, columns: UInt8, rows: UInt8)
    case array(element: WGSLType, size: ArraySize)
    case structure(structure: ASTStructure, fields: [ExactString: WGSLType])
    case primitiveStruct(kind: PrimitiveStructKind, name: String, values: [WGSLType])
    case function(parameters: [WGSLType], result: WGSLType, mustUse: Bool, isEntryPoint: Bool)
    case texture(kind: TextureKind, element: WGSLType)
    case textureStorage(kind: TextureStorageKind, format: TexelFormat, access: AccessMode)
    case textureDepth(TextureDepthKind)
    case reference(addressSpace: AddressSpace, accessMode: AccessMode, element: WGSLType, isVectorComponent: Bool)
    case pointer(addressSpace: AddressSpace, accessMode: AccessMode, element: WGSLType)
    case atomic(element: WGSLType)
    case buffer(BufferSize)
    case typeConstructor(name: String, construct: TypeConstructorFn)
}

private struct WGSLTypeTraits: OptionSet, Sendable {
    let rawValue: UInt16

    static let isConstructible = WGSLTypeTraits(rawValue: 1 << 0)
    static let isStorable = WGSLTypeTraits(rawValue: 1 << 1)
    static let isHostShareable = WGSLTypeTraits(rawValue: 1 << 2)
    static let hasFixedFootprint = WGSLTypeTraits(rawValue: 1 << 3)
    static let hasCreationFixedFootprint = WGSLTypeTraits(rawValue: 1 << 4)
    static let containsRuntimeArray = WGSLTypeTraits(rawValue: 1 << 5)
    static let containsOverrideArray = WGSLTypeTraits(rawValue: 1 << 6)
    static let containsArray = WGSLTypeTraits(rawValue: 1 << 7)
    static let containsOverrideBuffer = WGSLTypeTraits(rawValue: 1 << 8)
    static let containsAtomic = WGSLTypeTraits(rawValue: 1 << 9)
}

final class WGSLType: CustomStringConvertible {
    static let maxCompositeNestingDepth: UInt8 = 15

    let kind: WGSLTypeKind
    var isSharedBuiltin: Bool = false
    private let traits: WGSLTypeTraits
    let compositeNestingDepth: UInt8

    init(_ kind: WGSLTypeKind) {
        self.kind = kind
        var computedTraits: WGSLTypeTraits = []
        var computedDepth: UInt8 = 0

        switch kind {
        case .primitive(let p):
            switch p {
            case .f16, .f32, .i32, .u32:
                computedTraits = [.isConstructible, .isStorable, .isHostShareable, .hasFixedFootprint, .hasCreationFixedFootprint]
            case .bool:
                computedTraits = [.isConstructible, .isStorable, .hasFixedFootprint, .hasCreationFixedFootprint]
            case .abstractInt, .abstractFloat:
                computedTraits = [.isConstructible]
            case .sampler, .samplerComparison, .textureExternal:
                computedTraits = [.isStorable]
            case .void, .accessMode, .texelFormat, .addressSpace:
                break
            }
        case .vector(let elem, _):
            computedTraits = [.isConstructible, .hasFixedFootprint, .hasCreationFixedFootprint]
            if elem.isStorable { computedTraits.insert(.isStorable) }
            if elem.isHostShareable { computedTraits.insert(.isHostShareable) }
            computedDepth = 1
        case .matrix(let elem, _, _):
            computedTraits = [.isConstructible, .hasFixedFootprint, .hasCreationFixedFootprint]
            if elem.isStorable { computedTraits.insert(.isStorable) }
            if elem.isHostShareable { computedTraits.insert(.isHostShareable) }
            computedDepth = 1
        case .array(let elem, let size):
            computedTraits.insert(.containsArray)
            if size.isCreationFixed && elem.isConstructible { computedTraits.insert(.isConstructible) }
            if elem.isStorable { computedTraits.insert(.isStorable) }
            if elem.isHostShareable { computedTraits.insert(.isHostShareable) }
            if !size.isRuntimeSized { computedTraits.insert(.hasFixedFootprint) }
            if size.isCreationFixed { computedTraits.insert(.hasCreationFixedFootprint) }
            if size.isRuntimeSized { computedTraits.insert(.containsRuntimeArray) }
            if size.isOverrideSized { computedTraits.insert(.containsOverrideArray) }
            if elem.containsAtomic { computedTraits.insert(.containsAtomic) }
            let nextDepth = Int(elem.compositeNestingDepth) + 1
            computedDepth = UInt8(min(nextDepth, Int(UInt8.max)))
        case .structure(let s, _):
            var allConstructible = true
            var allStorable = true
            var allHostShareable = true
            var allFixedFootprint = true
            var allCreationFixedFootprint = true
            var anyArray = false
            var anyAtomic = false
            var maxMemberDepth: UInt8 = 0
            for member in s.members {
                if let mt = member.type.inferredType {
                    let mtTraits = mt.traits
                    if !mtTraits.contains(.isConstructible) { allConstructible = false }
                    if !mtTraits.contains(.isStorable) { allStorable = false }
                    if !mtTraits.contains(.isHostShareable) { allHostShareable = false }
                    if !mtTraits.contains(.hasFixedFootprint) { allFixedFootprint = false }
                    if !mtTraits.contains(.hasCreationFixedFootprint) { allCreationFixedFootprint = false }
                    if mtTraits.contains(.containsArray) { anyArray = true }
                    if mtTraits.contains(.containsAtomic) { anyAtomic = true }
                    if mt.compositeNestingDepth > maxMemberDepth {
                        maxMemberDepth = mt.compositeNestingDepth
                    }
                } else {
                    allConstructible = false
                    allStorable = false
                    allHostShareable = false
                    allFixedFootprint = false
                    allCreationFixedFootprint = false
                }
            }
            if allConstructible { computedTraits.insert(.isConstructible) }
            if allStorable { computedTraits.insert(.isStorable) }
            if allHostShareable { computedTraits.insert(.isHostShareable) }
            if allFixedFootprint { computedTraits.insert(.hasFixedFootprint) }
            if allCreationFixedFootprint { computedTraits.insert(.hasCreationFixedFootprint) }
            if anyArray { computedTraits.insert(.containsArray) }
            if anyAtomic { computedTraits.insert(.containsAtomic) }
            if let lastType = s.members.last?.type.inferredType {
                if lastType.containsRuntimeArray { computedTraits.insert(.containsRuntimeArray) }
                if lastType.containsOverrideArray { computedTraits.insert(.containsOverrideArray) }
            }
            let nextDepth = Int(maxMemberDepth) + 1
            computedDepth = UInt8(min(nextDepth, Int(UInt8.max)))
        case .primitiveStruct:
            computedTraits = [.isConstructible]
            computedDepth = 1
        case .textureStorage, .textureDepth:
            computedTraits = [.isStorable]
        case .reference(_, _, let elem, _):
            let propagated: WGSLTypeTraits = [
                .containsRuntimeArray, .containsOverrideArray, .containsArray, .containsOverrideBuffer, .containsAtomic,
            ]
            computedTraits = elem.traits.intersection(propagated)
            computedDepth = elem.compositeNestingDepth
        case .atomic:
            computedTraits = [.isStorable, .isHostShareable, .hasFixedFootprint, .hasCreationFixedFootprint, .containsAtomic]
        case .buffer(let size):
            computedTraits = [.isStorable, .isHostShareable]
            if !size.isUnsized { computedTraits.insert(.hasFixedFootprint) }
            if size.isOverrideSized { computedTraits.insert(.containsOverrideBuffer) }
        case .function, .texture, .pointer, .typeConstructor:
            break
        }

        self.traits = computedTraits
        self.compositeNestingDepth = computedDepth
    }

    var description: String {
        switch kind {
        case .primitive(let p):
            return p.name
        case .vector(let elem, let size):
            return "vec\(size)<\(elem.description)>"
        case .matrix(let elem, let cols, let rows):
            return "mat\(cols)x\(rows)<\(elem.description)>"
        case .array(let elem, let size):
            switch size {
            case .runtime:
                return "array<\(elem.description)>"
            case .constant(let n):
                return "array<\(elem.description), \(n)>"
            case .override(let expr):
                return "array<\(elem.description), \(dumpExpression(expr))>"
            }
        case .structure(let s, _):
            return s.name.id
        case .primitiveStruct(_, let name, let values):
            return "\(name)<\(values[0].description)>"
        case .function(let params, let result, _, _):
            let pStr = params.map(\.description).joined(separator: ", ")
            return "(\(pStr)) -> \(result.description)"
        case .texture(let kind, let elem):
            return "\(kind.name)<\(elem.description)>"
        case .textureStorage(let kind, let format, let access):
            return "\(kind.name)<\(format.name), \(access.name)>"
        case .textureDepth(let kind):
            return kind.name
        case .reference(let space, let access, let elem, _):
            return "ref<\(space.name), \(elem.description), \(access.name)>"
        case .pointer(let space, let access, let elem):
            return "ptr<\(space.name), \(elem.description), \(access.name)>"
        case .atomic(let elem):
            return "atomic<\(elem.description)>"
        case .buffer(let size):
            switch size {
            case .unsized:
                return "buffer"
            case .constant(let n):
                return "buffer<\(n)>"
            case .override(let expr):
                return "buffer<\(dumpExpression(expr))>"
            }
        case .typeConstructor(let name, _):
            return name
        }
    }

    func arrayStride() -> UInt64 {
        guard case .array(let elem, _) = kind else {
            preconditionFailure("arrayStride called on non-array type")
        }
        return roundUpToMultipleOf(UInt64(elem.alignment()), UInt64(elem.size()))
    }

    func maybeSize() -> UInt32? {
        switch kind {
        case .primitive(let p):
            switch p {
            case .f16: return 2
            case .f32, .i32, .u32: return 4
            case .bool: return 1
            case .void, .abstractInt, .abstractFloat, .sampler, .samplerComparison, .textureExternal, .accessMode, .texelFormat,
                .addressSpace:
                return nil
            }
        case .vector(let elem, let size):
            guard let elemSize = elem.maybeSize() else { return nil }
            return elemSize * UInt32(size)
        case .matrix(let elem, let cols, let rows):
            guard let elemSize = elem.maybeSize(), let elemAlign = elem.maybeAlignment() else { return nil }
            let rowSize = UInt32(rows) * elemSize
            let rowAlignment = (rows == 2 ? 2 : 4) * elemAlign
            let (rounded, _) = roundUpToMultipleOfUInt32(rowAlignment, rowSize)
            return UInt32(cols) * rounded
        case .array(let elem, let arraySize):
            var count: UInt32 = 1
            switch arraySize {
            case .runtime:
                count = 1
            case .constant(let n):
                count = n
            case .override(let expr):
                if let cv = expr.constantValue {
                    guard let exactCount = UInt32(exactly: cv.integerValue) else {
                        return nil
                    }
                    count = exactCount
                }
            }
            guard let elemSize = elem.maybeSize(), let elemAlign = elem.maybeAlignment() else { return nil }
            let (stride, strideOverflow) = roundUpToMultipleOfUInt32(elemAlign, elemSize)
            if strideOverflow || stride < elemSize {
                return UInt32.max
            }
            let (total, mulOverflow) = count.multipliedReportingOverflow(by: stride)
            return mulOverflow ? UInt32.max : total
        case .structure(let s, _):
            return s.size
        case .primitiveStruct(_, _, let values):
            var total: UInt32 = 0
            for v in values {
                guard let vs = v.maybeSize() else { return nil }
                let (next, overflow) = total.addingReportingOverflow(vs)
                if overflow { return UInt32.max }
                total = next
            }
            return total
        case .atomic(let elem):
            return elem.maybeSize()
        case .buffer(let bufSize):
            switch bufSize {
            case .constant(let n):
                return n
            case .override(let expr):
                if let cv = expr.constantValue {
                    guard let exactSize = UInt32(exactly: cv.integerValue) else {
                        return nil
                    }
                    return exactSize
                }
                return 1
            case .unsized:
                return 0
            }
        case .function, .texture, .textureStorage, .textureDepth, .reference, .pointer, .typeConstructor:
            return nil
        }
    }

    func size() -> UInt32 {
        guard let result = maybeSize() else {
            preconditionFailure("size() called on unsized type \(self)")
        }
        return result
    }

    func maybeAlignment() -> UInt32? {
        switch kind {
        case .primitive(let p):
            switch p {
            case .f16: return 2
            case .f32, .i32, .u32: return 4
            case .bool: return 1
            default: return nil
            }
        case .vector(let elem, let size):
            guard let ea = elem.maybeAlignment() else { return nil }
            return (size == 2 ? 2 : 4) * ea
        case .matrix(let elem, _, let rows):
            guard let ea = elem.maybeAlignment() else { return nil }
            return (rows == 2 ? 2 : 4) * ea
        case .array(let elem, _):
            return elem.maybeAlignment()
        case .structure(let s, _):
            return s.alignment
        case .primitiveStruct(_, _, let values):
            var a: UInt32 = 0
            for v in values {
                guard let va = v.maybeAlignment() else { return nil }
                a = max(a, va)
            }
            return a
        case .atomic(let elem):
            return elem.maybeAlignment()
        case .buffer:
            return 16
        default:
            return nil
        }
    }

    func alignment() -> UInt32 {
        guard let result = maybeAlignment() else {
            preconditionFailure("alignment() called on non-host-aligned type \(self)")
        }
        return result
    }

    func packing() -> Packing {
        switch kind {
        case .reference(_, _, let elem, _):
            return elem.packing()
        case .structure(let s, _):
            if s.role == .userDefinedResource {
                return .packedStruct
            }
            return .unpacked
        case .vector(_, let size):
            return size == 3 ? .packedVec3 : .unpacked
        case .matrix(_, _, let rows):
            return rows == 3 ? .packedVec3 : .unpacked
        case .array(let elem, _):
            var elementPacking = elem.packing()
            if elementPacking.contains(.packed) {
                elementPacking.insert(.pArray)
            }
            return elementPacking
        default:
            return .unpacked
        }
    }

    @inline(__always)
    var isConstructible: Bool { traits.contains(.isConstructible) }

    @inline(__always)
    var isStorable: Bool { traits.contains(.isStorable) }

    @inline(__always)
    var isHostShareable: Bool { traits.contains(.isHostShareable) }

    @inline(__always)
    var hasFixedFootprint: Bool { traits.contains(.hasFixedFootprint) }

    @inline(__always)
    var hasCreationFixedFootprint: Bool { traits.contains(.hasCreationFixedFootprint) }

    @inline(__always)
    var containsRuntimeArray: Bool { traits.contains(.containsRuntimeArray) }

    @inline(__always)
    var containsOverrideArray: Bool { traits.contains(.containsOverrideArray) }

    @inline(__always)
    var containsArray: Bool { traits.contains(.containsArray) }

    @inline(__always)
    var containsOverrideBuffer: Bool { traits.contains(.containsOverrideBuffer) }

    @inline(__always)
    var containsAtomic: Bool { traits.contains(.containsAtomic) }

    var minBufferViewSize: UInt64 {
        switch kind {
        case .array(_, let size) where size.isRuntimeSized:
            return arrayStride()
        case .structure(let s, _):
            if let last = s.members.last,
                let lastType = last.type.inferredType,
                case .array(_, let size) = lastType.kind,
                size.isRuntimeSized
            {
                return UInt64(last.offset) + lastType.arrayStride()
            }
            return UInt64(size())
        default:
            return UInt64(size())
        }
    }

    var isTexture: Bool {
        switch kind {
        case .primitive(.textureExternal), .texture, .textureStorage, .textureDepth: true
        default: false
        }
    }

    var isSampler: Bool {
        switch kind {
        case .primitive(.sampler), .primitive(.samplerComparison): true
        default: false
        }
    }

    func isPrimitive(_ target: PrimitiveKind) -> Bool {
        if case .primitive(let k) = kind {
            return k == target
        }
        return false
    }

    func isPrimitiveReference(_ target: PrimitiveKind) -> Bool {
        if case .reference(_, _, let elem, _) = kind {
            return elem.isPrimitive(target)
        }
        return false
    }
}

// https://www.w3.org/TR/WGSL/#conversion-rank
func conversionRank(from: WGSLType, to: WGSLType) -> UInt32? {
    if from === to {
        return 0
    }

    if case .reference(_, let access, let elem, _) = from.kind {
        if access == .write {
            return nil
        }
        return conversionRank(from: elem, to: to)
    }

    if case .reference(_, let access, let elem, _) = to.kind {
        if access == .write {
            return nil
        }
        return conversionRank(from: from, to: elem)
    }

    switch (from.kind, to.kind) {
    case (.primitive(let fp), .primitive(let tp)):
        switch (fp, tp) {
        case (.abstractFloat, .f32): return 1
        case (.abstractFloat, .f16): return 2
        case (.abstractInt, .i32): return 3
        case (.abstractInt, .u32): return 4
        case (.abstractInt, .abstractFloat): return 5
        case (.abstractInt, .f32): return 6
        case (.abstractInt, .f16): return 7
        default: return nil
        }

    case (.vector(let fe, let fs), .vector(let te, let ts)):
        guard fs == ts else { return nil }
        return conversionRank(from: fe, to: te)

    case (.matrix(let fe, let fc, let fr), .matrix(let te, let tc, let tr)):
        guard fc == tc && fr == tr else { return nil }
        return conversionRank(from: fe, to: te)

    case (.array(let fe, let fs), .array(let te, let ts)):
        guard fs == ts else { return nil }
        return conversionRank(from: fe, to: te)

    case (.primitiveStruct(let fk, _, let fvals), .primitiveStruct(let tk, _, let tvals)):
        guard fk == tk else { return nil }
        switch fk {
        case .frexpResult, .modfResult:
            return conversionRank(from: fvals[0], to: tvals[0])
        case .atomicCompareExchangeResult:
            return nil
        }

    default:
        return nil
    }
}

func shaderTypeForTexelFormat(_ format: TexelFormat, types: TypeStore) -> WGSLType {
    switch format {
    case .bgra8unorm, .r8snorm, .r8unorm, .rg8snorm, .rg8unorm,
        .rgba8unorm, .rgba8snorm, .rg16unorm, .rg16snorm,
        .rgba16unorm, .rgba16snorm, .r16unorm, .r16snorm,
        .r16float, .rgb10a2unorm, .rgba16float, .r32float,
        .rg32float, .rgba32float, .rg16float, .rg11b10ufloat:
        return types.f32Type
    case .rgba8uint, .rgb10a2uint, .rgba16uint, .r16uint, .r8uint,
        .rg8uint, .rg16uint, .r32uint, .rg32uint, .rgba32uint:
        return types.u32Type
    case .rgba8sint, .rgba16sint, .r16sint, .r8sint, .rg8sint,
        .rg16sint, .r32sint, .rg32sint, .rgba32sint:
        return types.i32Type
    }
}
