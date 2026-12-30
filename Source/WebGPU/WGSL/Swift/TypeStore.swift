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

internal import Foundation

@inline(__always)
private func currentThreadShardIndex() -> Int {
    Int(bitPattern: ObjectIdentifier(Thread.current)) >> 4
}

private enum TypeCacheKey: Hashable {
    case vector(ObjectIdentifier, UInt8)
    case matrix(ObjectIdentifier, UInt8, UInt8)
    case arrayRuntime(ObjectIdentifier)
    case arrayConstant(ObjectIdentifier, UInt32)
    case arrayOverride(ObjectIdentifier, ObjectIdentifier)
    case bufferUnsized
    case bufferConstant(UInt32)
    case bufferOverride(ObjectIdentifier)
    case texture(TextureKind, ObjectIdentifier)
    case textureStorage(TextureStorageKind, TexelFormat, AccessMode)
    case reference(AddressSpace, AccessMode, Bool, ObjectIdentifier)
    case pointer(AddressSpace, AccessMode, ObjectIdentifier)
    case primitiveStruct(PrimitiveStructKind, ObjectIdentifier)
}

final class SharedBuiltinTypes {
    let abstractIntType: WGSLType
    let abstractFloatType: WGSLType
    let voidType: WGSLType
    let boolType: WGSLType
    let i32Type: WGSLType
    let u32Type: WGSLType
    let f32Type: WGSLType
    let f16Type: WGSLType
    let samplerType: WGSLType
    let samplerComparisonType: WGSLType
    let textureExternalType: WGSLType
    let accessModeType: WGSLType
    let texelFormatType: WGSLType
    let addressSpaceType: WGSLType

    let textureDepth2dType: WGSLType
    let textureDepth2dArrayType: WGSLType
    let textureDepthCubeType: WGSLType
    let textureDepthCubeArrayType: WGSLType
    let textureDepthMultisampled2dType: WGSLType

    let atomicI32Type: WGSLType
    let atomicU32Type: WGSLType
    let atomicCompareExchangeResultI32Type: WGSLType
    let atomicCompareExchangeResultU32Type: WGSLType

    fileprivate var cache: [TypeCacheKey: WGSLType] = [:]
    var primitiveVectors: [WGSLType?] = []
    var floatMatrices: [WGSLType?] = []
    var functionPrimitiveRefs: [WGSLType?] = []
    var functionVectorRefs: [WGSLType?] = []

    init() {
        self.abstractIntType = WGSLType(.primitive(.abstractInt))
        self.abstractFloatType = WGSLType(.primitive(.abstractFloat))
        self.voidType = WGSLType(.primitive(.void))
        self.boolType = WGSLType(.primitive(.bool))
        self.i32Type = WGSLType(.primitive(.i32))
        self.u32Type = WGSLType(.primitive(.u32))
        self.f32Type = WGSLType(.primitive(.f32))
        self.f16Type = WGSLType(.primitive(.f16))
        self.samplerType = WGSLType(.primitive(.sampler))
        self.samplerComparisonType = WGSLType(.primitive(.samplerComparison))
        self.textureExternalType = WGSLType(.primitive(.textureExternal))
        self.accessModeType = WGSLType(.primitive(.accessMode))
        self.texelFormatType = WGSLType(.primitive(.texelFormat))
        self.addressSpaceType = WGSLType(.primitive(.addressSpace))

        self.textureDepth2dType = WGSLType(.textureDepth(.textureDepth2d))
        self.textureDepth2dArrayType = WGSLType(.textureDepth(.textureDepth2dArray))
        self.textureDepthCubeType = WGSLType(.textureDepth(.textureDepthCube))
        self.textureDepthCubeArrayType = WGSLType(.textureDepth(.textureDepthCubeArray))
        self.textureDepthMultisampled2dType = WGSLType(.textureDepth(.textureDepthMultisampled2d))

        self.atomicI32Type = WGSLType(.atomic(element: i32Type))
        self.atomicU32Type = WGSLType(.atomic(element: u32Type))
        self.atomicCompareExchangeResultI32Type = WGSLType(
            .primitiveStruct(
                kind: .atomicCompareExchangeResult,
                name: "__atomic_compare_exchange_result",
                values: [i32Type, boolType]
            )
        )
        self.atomicCompareExchangeResultU32Type = WGSLType(
            .primitiveStruct(
                kind: .atomicCompareExchangeResult,
                name: "__atomic_compare_exchange_result",
                values: [u32Type, boolType]
            )
        )

        self.cache.reserveCapacity(192)

        func addVec(_ size: UInt8, _ element: WGSLType) -> WGSLType {
            let key = TypeCacheKey.vector(ObjectIdentifier(element), size)
            if let existing = cache[key] { return existing }
            let t = WGSLType(.vector(element: element, size: size))
            cache[key] = t
            return t
        }
        func addMat(_ cols: UInt8, _ rows: UInt8, _ element: WGSLType) -> WGSLType {
            let key = TypeCacheKey.matrix(ObjectIdentifier(element), cols, rows)
            if let existing = cache[key] { return existing }
            let t = WGSLType(.matrix(element: element, columns: cols, rows: rows))
            cache[key] = t
            return t
        }
        func addTex(_ kind: TextureKind, _ element: WGSLType) -> WGSLType {
            let key = TypeCacheKey.texture(kind, ObjectIdentifier(element))
            if let existing = cache[key] { return existing }
            let t = WGSLType(.texture(kind: kind, element: element))
            cache[key] = t
            return t
        }
        func addTexStorage(_ kind: TextureStorageKind, _ fmt: TexelFormat, _ acc: AccessMode) -> WGSLType {
            let key = TypeCacheKey.textureStorage(kind, fmt, acc)
            if let existing = cache[key] { return existing }
            let t = WGSLType(.textureStorage(kind: kind, format: fmt, access: acc))
            cache[key] = t
            return t
        }
        func addRef(_ space: AddressSpace, _ element: WGSLType, _ acc: AccessMode) -> WGSLType {
            let key = TypeCacheKey.reference(space, acc, false, ObjectIdentifier(element))
            if let existing = cache[key] { return existing }
            let t = WGSLType(.reference(addressSpace: space, accessMode: acc, element: element, isVectorComponent: false))
            cache[key] = t
            return t
        }

        self.primitiveVectors = [WGSLType?](repeating: nil, count: 24)
        let scalarElements = [boolType, i32Type, u32Type, f32Type, f16Type, abstractIntType, abstractFloatType]
        for size: UInt8 in 2...4 {
            for element in scalarElements {
                let vt = addVec(size, element)
                if case .primitive(let p) = element.kind, p.rawValue < 8 {
                    self.primitiveVectors[(Int(size) - 2) * 8 + Int(p.rawValue)] = vt
                }
            }
        }

        self.floatMatrices = [WGSLType?](repeating: nil, count: 27)
        let floatElements = [f32Type, f16Type, abstractFloatType]
        for cols: UInt8 in 2...4 {
            for rows: UInt8 in 2...4 {
                for element in floatElements {
                    let mt = addMat(cols, rows, element)
                    if case .primitive(let p) = element.kind {
                        let fIdx: Int =
                            switch p {
                            case .abstractFloat: 0
                            case .f16: 1
                            default: 2
                            }
                        self.floatMatrices[((Int(cols) - 2) * 3 + (Int(rows) - 2)) * 3 + fIdx] = mt
                    }
                }
            }
        }

        let sampledElements = [i32Type, u32Type, f32Type]
        for kind in TextureKind.allCases {
            for element in sampledElements {
                _ = addTex(kind, element)
            }
        }

        let frexpPairs: [(WGSLType, WGSLType)] = [
            (f32Type, i32Type),
            (f16Type, i32Type),
            (abstractFloatType, abstractIntType),
        ]
        for (fractType, expType) in frexpPairs {
            cache[.primitiveStruct(.frexpResult, ObjectIdentifier(fractType))] = WGSLType(
                .primitiveStruct(kind: .frexpResult, name: "__frexp_result", values: [fractType, expType])
            )
            for size: UInt8 in 2...4 {
                let fv = addVec(size, fractType)
                let ev = addVec(size, expType)
                cache[.primitiveStruct(.frexpResult, ObjectIdentifier(fv))] = WGSLType(
                    .primitiveStruct(kind: .frexpResult, name: "__frexp_result", values: [fv, ev])
                )
            }
        }

        for element in floatElements {
            cache[.primitiveStruct(.modfResult, ObjectIdentifier(element))] = WGSLType(
                .primitiveStruct(kind: .modfResult, name: "__modf_result", values: [element, element])
            )
            for size: UInt8 in 2...4 {
                let vec = addVec(size, element)
                cache[.primitiveStruct(.modfResult, ObjectIdentifier(vec))] = WGSLType(
                    .primitiveStruct(kind: .modfResult, name: "__modf_result", values: [vec, vec])
                )
            }
        }

        self.functionPrimitiveRefs = [WGSLType?](repeating: nil, count: 8)
        let refScalars = [boolType, i32Type, u32Type, f32Type, f16Type]
        for element in refScalars {
            let rt = addRef(.function, element, .readWrite)
            if case .primitive(let p) = element.kind, p.rawValue < 8 {
                self.functionPrimitiveRefs[Int(p.rawValue)] = rt
            }
        }
        self.functionVectorRefs = [WGSLType?](repeating: nil, count: 24)
        for size: UInt8 in 2...4 {
            for element in refScalars {
                let vt = addVec(size, element)
                let rt = addRef(.function, vt, .readWrite)
                if case .primitive(let p) = element.kind, p.rawValue < 8 {
                    self.functionVectorRefs[(Int(size) - 2) * 8 + Int(p.rawValue)] = rt
                }
            }
        }

        for ht in [samplerType, samplerComparisonType, textureDepth2dType, addTex(.texture2d, f32Type)] {
            _ = addRef(.handle, ht, .read)
        }
        _ = addRef(.handle, addTexStorage(.textureStorage2d, .rgba8unorm, .write), .read)
        _ = addRef(.handle, addTexStorage(.textureStorage2d, .r32uint, .readWrite), .read)
        for element in [boolType, i32Type, u32Type, f32Type, addVec(4, f32Type)] {
            _ = addRef(.private, element, .readWrite)
            _ = addRef(.workgroup, element, .readWrite)
            _ = addRef(.uniform, element, .read)
            _ = addRef(.storage, element, .read)
            _ = addRef(.storage, element, .readWrite)
        }
        for atom in [atomicI32Type, atomicU32Type] {
            _ = addRef(.workgroup, atom, .readWrite)
            _ = addRef(.storage, atom, .readWrite)
        }

        for t in [
            abstractIntType, abstractFloatType, voidType, boolType,
            i32Type, u32Type, f32Type, f16Type,
            samplerType, samplerComparisonType, textureExternalType,
            accessModeType, texelFormatType, addressSpaceType,
            textureDepth2dType, textureDepth2dArrayType, textureDepthCubeType,
            textureDepthCubeArrayType, textureDepthMultisampled2dType,
            atomicI32Type, atomicU32Type,
            atomicCompareExchangeResultI32Type, atomicCompareExchangeResultU32Type,
        ] {
            t.isSharedBuiltin = true
        }
        for (_, t) in cache {
            t.isSharedBuiltin = true
        }
    }
}

final class TypeStore {
    let builtins: SharedBuiltinTypes
    private let readOnly: Bool
    private var cache: [TypeCacheKey: WGSLType] = [:]
    private var ownedStructTypes: [WGSLType] = []

    @inline(__always)
    var abstractIntType: WGSLType { builtins.abstractIntType }
    @inline(__always)
    var abstractFloatType: WGSLType { builtins.abstractFloatType }
    @inline(__always)
    var voidType: WGSLType { builtins.voidType }
    @inline(__always)
    var boolType: WGSLType { builtins.boolType }
    @inline(__always)
    var i32Type: WGSLType { builtins.i32Type }
    @inline(__always)
    var u32Type: WGSLType { builtins.u32Type }
    @inline(__always)
    var f32Type: WGSLType { builtins.f32Type }
    @inline(__always)
    var f16Type: WGSLType { builtins.f16Type }
    @inline(__always)
    var samplerType: WGSLType { builtins.samplerType }
    @inline(__always)
    var samplerComparisonType: WGSLType { builtins.samplerComparisonType }
    @inline(__always)
    var textureExternalType: WGSLType { builtins.textureExternalType }
    @inline(__always)
    var accessModeType: WGSLType { builtins.accessModeType }
    @inline(__always)
    var texelFormatType: WGSLType { builtins.texelFormatType }
    @inline(__always)
    var addressSpaceType: WGSLType { builtins.addressSpaceType }
    @inline(__always)
    var textureDepth2dType: WGSLType { builtins.textureDepth2dType }
    @inline(__always)
    var textureDepth2dArrayType: WGSLType { builtins.textureDepth2dArrayType }
    @inline(__always)
    var textureDepthCubeType: WGSLType { builtins.textureDepthCubeType }
    @inline(__always)
    var textureDepthCubeArrayType: WGSLType { builtins.textureDepthCubeArrayType }
    @inline(__always)
    var textureDepthMultisampled2dType: WGSLType { builtins.textureDepthMultisampled2dType }
    @inline(__always)
    var atomicI32Type: WGSLType { builtins.atomicI32Type }
    @inline(__always)
    var atomicU32Type: WGSLType { builtins.atomicU32Type }
    @inline(__always)
    var atomicCompareExchangeResultI32Type: WGSLType { builtins.atomicCompareExchangeResultI32Type }
    @inline(__always)
    var atomicCompareExchangeResultU32Type: WGSLType { builtins.atomicCompareExchangeResultU32Type }

    init(constructSharedBuiltins: Bool) {
        self.builtins = SharedBuiltinTypes()
        self.readOnly = constructSharedBuiltins
    }

    init(builtins: SharedBuiltinTypes) {
        self.builtins = builtins
        self.readOnly = false
    }

    init(sharedBase: TypeStore) {
        self.builtins = sharedBase.builtins
        self.readOnly = false
    }

    func structType(structure: ASTStructure, fields: [ExactString: WGSLType] = [:]) -> WGSLType {
        precondition(!readOnly)
        let type = WGSLType(.structure(structure: structure, fields: fields))
        ownedStructTypes.append(type)
        return type
    }

    func arrayType(element: WGSLType, size: ArraySize) -> WGSLType {
        let elemID = ObjectIdentifier(element)
        let key: TypeCacheKey =
            switch size {
            case .runtime: .arrayRuntime(elemID)
            case .constant(let n): .arrayConstant(elemID, n)
            case .override(let expr): .arrayOverride(elemID, ObjectIdentifier(expr))
            }
        if let existing = cache[key] {
            return existing
        }
        precondition(!readOnly)
        let type = WGSLType(.array(element: element, size: size))
        cache[key] = type
        return type
    }

    func bufferType(_ size: BufferSize = .unsized) -> WGSLType {
        let key: TypeCacheKey =
            switch size {
            case .unsized: .bufferUnsized
            case .constant(let n): .bufferConstant(n)
            case .override(let expr): .bufferOverride(ObjectIdentifier(expr))
            }
        if let existing = cache[key] {
            return existing
        }
        precondition(!readOnly)
        let type = WGSLType(.buffer(size))
        cache[key] = type
        return type
    }

    @inline(__always)
    func vectorType(size: UInt8, element: WGSLType) -> WGSLType {
        if size >= 2 && size <= 4, case .primitive(let p) = element.kind, p.rawValue < 8,
            let hit = builtins.primitiveVectors[(Int(size) - 2) * 8 + Int(p.rawValue)]
        {
            return hit
        }
        let key = TypeCacheKey.vector(ObjectIdentifier(element), size)
        if let shared = builtins.cache[key] {
            return shared
        }
        if let existing = cache[key] {
            return existing
        }
        precondition(!readOnly)
        let type = WGSLType(.vector(element: element, size: size))
        cache[key] = type
        return type
    }

    @inline(__always)
    func matrixType(columns: UInt8, rows: UInt8, element: WGSLType) -> WGSLType {
        if columns >= 2 && columns <= 4 && rows >= 2 && rows <= 4,
            case .primitive(let p) = element.kind
        {
            let fIdx: Int
            switch p {
            case .abstractFloat: fIdx = 0
            case .f16: fIdx = 1
            case .f32: fIdx = 2
            default: fIdx = -1
            }
            if fIdx >= 0, let hit = builtins.floatMatrices[((Int(columns) - 2) * 3 + (Int(rows) - 2)) * 3 + fIdx] {
                return hit
            }
        }
        let key = TypeCacheKey.matrix(ObjectIdentifier(element), columns, rows)
        if let shared = builtins.cache[key] {
            return shared
        }
        if let existing = cache[key] {
            return existing
        }
        precondition(!readOnly)
        let type = WGSLType(.matrix(element: element, columns: columns, rows: rows))
        cache[key] = type
        return type
    }

    func textureType(kind: TextureKind, element: WGSLType) -> WGSLType {
        let key = TypeCacheKey.texture(kind, ObjectIdentifier(element))
        if let shared = builtins.cache[key] {
            return shared
        }
        if let existing = cache[key] {
            return existing
        }
        precondition(!readOnly)
        let type = WGSLType(.texture(kind: kind, element: element))
        cache[key] = type
        return type
    }

    func textureStorageType(kind: TextureStorageKind, format: TexelFormat, access: AccessMode) -> WGSLType {
        let key = TypeCacheKey.textureStorage(kind, format, access)
        if let shared = builtins.cache[key] {
            return shared
        }
        if let existing = cache[key] {
            return existing
        }
        precondition(!readOnly)
        let type = WGSLType(.textureStorage(kind: kind, format: format, access: access))
        cache[key] = type
        return type
    }

    func functionType(parameters: [WGSLType], result: WGSLType, mustUse: Bool, isEntryPoint: Bool) -> WGSLType {
        precondition(!readOnly)
        return WGSLType(.function(parameters: parameters, result: result, mustUse: mustUse, isEntryPoint: isEntryPoint))
    }

    @inline(__always)
    func referenceType(addressSpace: AddressSpace, element: WGSLType, accessMode: AccessMode, isVectorComponent: Bool = false) -> WGSLType {
        if addressSpace == .function && accessMode == .readWrite && !isVectorComponent {
            switch element.kind {
            case .primitive(let p) where p.rawValue < 8:
                if let hit = builtins.functionPrimitiveRefs[Int(p.rawValue)] {
                    return hit
                }
            case .vector(let elem, let size) where size >= 2 && size <= 4:
                if case .primitive(let p) = elem.kind, p.rawValue < 8,
                    let hit = builtins.functionVectorRefs[(Int(size) - 2) * 8 + Int(p.rawValue)]
                {
                    return hit
                }
            default:
                break
            }
        }
        let key = TypeCacheKey.reference(addressSpace, accessMode, isVectorComponent, ObjectIdentifier(element))
        if let shared = builtins.cache[key] {
            return shared
        }
        if let existing = cache[key] {
            return existing
        }
        precondition(!readOnly)
        let type = WGSLType(
            .reference(addressSpace: addressSpace, accessMode: accessMode, element: element, isVectorComponent: isVectorComponent)
        )
        cache[key] = type
        return type
    }

    func pointerType(addressSpace: AddressSpace, element: WGSLType, accessMode: AccessMode) -> WGSLType {
        let key = TypeCacheKey.pointer(addressSpace, accessMode, ObjectIdentifier(element))
        if let shared = builtins.cache[key] {
            return shared
        }
        if let existing = cache[key] {
            return existing
        }
        precondition(!readOnly)
        let type = WGSLType(.pointer(addressSpace: addressSpace, accessMode: accessMode, element: element))
        cache[key] = type
        return type
    }

    func atomicType(_ element: WGSLType) -> WGSLType {
        if element === i32Type {
            return atomicI32Type
        }
        assert(element === u32Type)
        return atomicU32Type
    }

    func typeConstructorType(name: Swift.String, construct: @escaping TypeConstructorFn) -> WGSLType {
        precondition(!readOnly)
        return WGSLType(.typeConstructor(name: name, construct: construct))
    }

    func frexpResultType(fract: WGSLType, exp: WGSLType) -> WGSLType {
        let key = TypeCacheKey.primitiveStruct(.frexpResult, ObjectIdentifier(fract))
        if let shared = builtins.cache[key] {
            return shared
        }
        if let existing = cache[key] {
            return existing
        }
        precondition(!readOnly)
        let type = WGSLType(.primitiveStruct(kind: .frexpResult, name: "__frexp_result", values: [fract, exp]))
        cache[key] = type
        return type
    }

    func modfResultType(fract: WGSLType, whole: WGSLType) -> WGSLType {
        let key = TypeCacheKey.primitiveStruct(.modfResult, ObjectIdentifier(fract))
        if let shared = builtins.cache[key] {
            return shared
        }
        if let existing = cache[key] {
            return existing
        }
        precondition(!readOnly)
        let type = WGSLType(.primitiveStruct(kind: .modfResult, name: "__modf_result", values: [fract, whole]))
        cache[key] = type
        return type
    }

    func atomicCompareExchangeResultType(_ element: WGSLType) -> WGSLType {
        if element === i32Type {
            return atomicCompareExchangeResultI32Type
        }
        assert(element === u32Type)
        return atomicCompareExchangeResultU32Type
    }
}

private let wgslThreadTablesDictionaryKey = "com.apple.WebGPU.WGSLThreadTables"

/// Per-thread isolated builtin tables and reusable scratch containers stored in
/// `Thread.current.threadDictionary` so parallel `staticCheck` calls never contend on
/// shared `WGSLType` / `OverloadedDeclaration` refcounts, never cross threads, and never rebuild tables.
final class WGSLThreadTables {
    private var inUse: Bool = false
    let builtinTypes: TypeStore
    let overloads: ExactStringMap<OverloadedDeclaration>
    let binaryOverloads: [OverloadedDeclaration?]
    let unaryOverloads: [OverloadedDeclaration?]
    let builtinBindings: ExactStringMap<TypeCheckerBinding>
    var scratchTokens = ContiguousArray<Token>()
    var scratchIdentifiers: [ExactString] = []
    var scratchTypeBindings = ExactStringMap<TypeCheckerScopedBinding>(minimumCapacity: 32)
    var scratchTypeUndoStack: [(ExactString, TypeCheckerScopedBinding?)] = []
    var scratchTypeConstArgs: [ConstantValue] = []
    var scratchMangledMap: [ExactString: ExactString] = [:]
    var scratchMangledUndoStack: [(ExactString, ExactString?)] = []
    var scratchUniformityNodes = ContiguousArray<UniformityNode>()
    var scratchUniformityStack = ContiguousArray<Int32>()
    var scratchUniformityGlobalIsNonUniform: [ExactString: Bool] = [:]
    var scratchUniformityLocalVarDecls: Set<ExactString> = []
    var scratchUniformityFunctions: [ExactString: UniformityFunctionSummary] = [:]
    var scratchGlobalSortNodes = ContiguousArray<GlobalSortNode>()
    var scratchGlobalSortSmallHashes = ContiguousArray<UInt64>()
    var scratchGlobalSortSmallNames = ContiguousArray<ExactString>()
    var scratchGlobalSortSmallIndices = ContiguousArray<Int>()
    var scratchGlobalSortSmallShadowDepth = ContiguousArray<Int32>()
    var scratchGlobalSortSmallShadowUndo = ContiguousArray<UInt8>()
    var scratchGlobalSortNodeByName = ExactStringMap<Int>()
    var scratchGlobalSortShadowedCounts = ExactStringMap<Int>()
    var scratchGlobalSortShadowedUndo: [ExactString] = []
    var scratchIOGlobalIndexMap: [ExactString: Int] = [:]
    var scratchIOShadowedCounts: [ExactString: Int] = [:]
    var scratchIOShadowedUndo: [ExactString] = []

    private init() {
        let ts = TypeStore(constructSharedBuiltins: true)
        let ovDict = OverloadedOperationsTable.build(types: ts)
        let ov = ExactStringMap(ovDict)
        self.builtinTypes = ts
        self.overloads = ov
        let binOps: [ASTBinaryOperation] = [
            .add, .subtract, .multiply, .divide, .modulo,
            .and, .or, .xor, .leftShift, .rightShift,
            .equal, .notEqual, .greaterThan, .greaterEqual,
            .lessThan, .lessEqual, .shortCircuitAnd, .shortCircuitOr,
        ]
        var binArr = [OverloadedDeclaration?](repeating: nil, count: binOps.count)
        for op in binOps {
            binArr[Int(op.rawValue)] = ov[ExactString(op.operatorName)]
        }
        self.binaryOverloads = binArr
        let unOps: [ASTUnaryOperation] = [.addressOf, .complement, .dereference, .negate, .not]
        var unArr = [OverloadedDeclaration?](repeating: nil, count: unOps.count)
        for op in unOps {
            unArr[Int(op.rawValue)] = ov[ExactString(op.operatorName)]
        }
        self.unaryOverloads = unArr
        self.builtinBindings = ExactStringMap(TypeChecker.buildBuiltinBindings(types: ts))
        self.scratchTokens.reserveCapacity(128)
        self.scratchIdentifiers.reserveCapacity(64)
        self.scratchTypeUndoStack.reserveCapacity(32)
        self.scratchGlobalSortNodes.reserveCapacity(16)
        self.scratchGlobalSortSmallHashes.reserveCapacity(16)
        self.scratchGlobalSortSmallNames.reserveCapacity(16)
        self.scratchGlobalSortSmallIndices.reserveCapacity(16)
        self.scratchGlobalSortSmallShadowDepth.reserveCapacity(16)
        self.scratchGlobalSortSmallShadowUndo.reserveCapacity(16)
    }

    // One-time serialized warmup so concurrent GCD workers do not race inside
    // libswiftCore's generic metadata / protocol conformance caches on startup.
    private static let metadataWarmup: Bool = {
        _ = NameMangler.cachedNames.count
        let first = WGSLThreadTables()
        var vMap: [ExactString: ASTVariable] = [:]
        vMap.reserveCapacity(4)
        var fMap: [ExactString: ASTFunction] = [:]
        fMap.reserveCapacity(4)
        var gSet: Set<CallGraphGlobal> = []
        gSet.reserveCapacity(4)
        var bSet: Set<Builtin> = []
        bSet.reserveCapacity(4)
        var iSet: Set<Int> = []
        iSet.reserveCapacity(4)
        var sMap: [ExactString: ExactString] = [:]
        sMap.reserveCapacity(4)
        var cMap: [ExactString: Int] = [:]
        cMap.reserveCapacity(4)
        var oMap: [ObjectIdentifier: [ExactString: ExactString]] = [:]
        oMap.reserveCapacity(4)
        _ = (vMap.count, fMap.count, gSet.count, bSet.count, iSet.count, sMap.count, cMap.count, oMap.count)
        _ = first
        return true
    }()

    private func resetScratch() {
        if !scratchTokens.isEmpty {
            scratchTokens.removeAll(keepingCapacity: scratchTokens.capacity <= 16384)
        }
        if !scratchIdentifiers.isEmpty {
            scratchIdentifiers.removeAll(keepingCapacity: scratchIdentifiers.capacity <= 4096)
        }
        if !scratchTypeBindings.isEmpty {
            scratchTypeBindings.removeAll(keepingCapacity: scratchTypeBindings.capacity <= 1024)
        }
        if !scratchTypeUndoStack.isEmpty {
            scratchTypeUndoStack.removeAll(keepingCapacity: scratchTypeUndoStack.capacity <= 512)
        }
        if !scratchTypeConstArgs.isEmpty {
            scratchTypeConstArgs.removeAll(keepingCapacity: true)
        }
        if !scratchMangledMap.isEmpty {
            scratchMangledMap.removeAll(keepingCapacity: scratchMangledMap.capacity <= 512)
        }
        if !scratchMangledUndoStack.isEmpty {
            scratchMangledUndoStack.removeAll(keepingCapacity: scratchMangledUndoStack.capacity <= 512)
        }
        if !scratchUniformityNodes.isEmpty {
            scratchUniformityNodes.removeAll(keepingCapacity: scratchUniformityNodes.capacity <= 2048)
        }
        if !scratchUniformityStack.isEmpty {
            scratchUniformityStack.removeAll(keepingCapacity: scratchUniformityStack.capacity <= 1024)
        }
        if !scratchUniformityGlobalIsNonUniform.isEmpty {
            scratchUniformityGlobalIsNonUniform.removeAll(
                keepingCapacity: scratchUniformityGlobalIsNonUniform.capacity <= 512
            )
        }
        if !scratchUniformityLocalVarDecls.isEmpty {
            scratchUniformityLocalVarDecls.removeAll(keepingCapacity: scratchUniformityLocalVarDecls.capacity <= 512)
        }
        if !scratchUniformityFunctions.isEmpty {
            scratchUniformityFunctions.removeAll(keepingCapacity: scratchUniformityFunctions.capacity <= 256)
        }
        if !scratchGlobalSortNodes.isEmpty {
            scratchGlobalSortNodes.removeAll(keepingCapacity: scratchGlobalSortNodes.capacity <= 512)
        }
        if !scratchGlobalSortSmallHashes.isEmpty {
            scratchGlobalSortSmallHashes.removeAll(keepingCapacity: true)
        }
        if !scratchGlobalSortSmallNames.isEmpty {
            scratchGlobalSortSmallNames.removeAll(keepingCapacity: true)
        }
        if !scratchGlobalSortSmallIndices.isEmpty {
            scratchGlobalSortSmallIndices.removeAll(keepingCapacity: true)
        }
        if !scratchGlobalSortSmallShadowDepth.isEmpty {
            scratchGlobalSortSmallShadowDepth.removeAll(keepingCapacity: true)
        }
        if !scratchGlobalSortSmallShadowUndo.isEmpty {
            scratchGlobalSortSmallShadowUndo.removeAll(keepingCapacity: scratchGlobalSortSmallShadowUndo.capacity <= 512)
        }
        if !scratchGlobalSortNodeByName.isEmpty {
            scratchGlobalSortNodeByName.removeAll(keepingCapacity: scratchGlobalSortNodeByName.capacity <= 1024)
        }
        if !scratchGlobalSortShadowedCounts.isEmpty {
            scratchGlobalSortShadowedCounts.removeAll(keepingCapacity: scratchGlobalSortShadowedCounts.capacity <= 1024)
        }
        if !scratchGlobalSortShadowedUndo.isEmpty {
            scratchGlobalSortShadowedUndo.removeAll(keepingCapacity: scratchGlobalSortShadowedUndo.capacity <= 512)
        }
        if !scratchIOGlobalIndexMap.isEmpty {
            scratchIOGlobalIndexMap.removeAll(keepingCapacity: scratchIOGlobalIndexMap.capacity <= 512)
        }
        if !scratchIOShadowedCounts.isEmpty {
            scratchIOShadowedCounts.removeAll(keepingCapacity: scratchIOShadowedCounts.capacity <= 512)
        }
        if !scratchIOShadowedUndo.isEmpty {
            scratchIOShadowedUndo.removeAll(keepingCapacity: scratchIOShadowedUndo.capacity <= 512)
        }
    }

    @inline(__always)
    static func withCurrent<R>(_ body: (WGSLThreadTables) -> R) -> R {
        _ = metadataWarmup
        let dict = Thread.current.threadDictionary
        let tables: WGSLThreadTables
        let ownsSlot: Bool
        if let existing = dict[wgslThreadTablesDictionaryKey] as? WGSLThreadTables, !existing.inUse {
            tables = existing
            ownsSlot = true
        } else {
            tables = WGSLThreadTables()
            if dict[wgslThreadTablesDictionaryKey] == nil {
                dict[wgslThreadTablesDictionaryKey] = tables
                ownsSlot = true
            } else {
                ownsSlot = false
            }
        }
        if ownsSlot {
            tables.inUse = true
        }
        defer {
            if ownsSlot {
                tables.resetScratch()
                tables.inUse = false
            }
        }
        return body(tables)
    }
}
