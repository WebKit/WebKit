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
// PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
// BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
// THE POSSIBILITY OF SUCH DAMAGE.

internal import Dispatch
internal import Foundation
internal import Synchronization

// MARK: - Public Pure-Swift WGSL Compiler API

/// Scalar pipeline-override constant value passed across the Swift WGSL API.
public enum WGSLConstantValue: Hashable, Sendable {
    case bool(Bool)
    case i32(Int32)
    case u32(UInt32)
    case f32(Float)
    case f16(Float16)
    case abstractInt(Int64)
    case abstractFloat(Double)

    internal func toConstantValue() -> ConstantValue {
        switch self {
        case .bool(let b): .bool(b)
        case .i32(let i): .i32(i)
        case .u32(let u): .u32(u)
        case .f32(let f): .f32(f)
        case .f16(let h): .f16(h)
        case .abstractInt(let i): .abstractInt(i)
        case .abstractFloat(let d): .abstractFloat(d)
        }
    }

    internal init?(_ value: ConstantValue) {
        switch value {
        case .bool(let b): self = .bool(b)
        case .i32(let i): self = .i32(i)
        case .u32(let u): self = .u32(u)
        case .f32(let f): self = .f32(f)
        case .f16(let h): self = .f16(h)
        case .abstractInt(let i): self = .abstractInt(i)
        case .abstractFloat(let d): self = .abstractFloat(d)
        default: return nil
        }
    }
}

/// Kind of shader stage I/O location entry.
public enum WGSLStaticLocationKind: UInt8, Hashable, Sendable {
    case vertexInput = 0
    case vertexOutput = 1
    case fragmentInput = 2
    case fragmentOutput = 3
}

/// Scalar element type for a shader stage I/O location.
public enum WGSLIOPrimitiveKind: UInt8, Hashable, Sendable {
    case i32 = 0
    case u32 = 1
    case f16 = 2
    case f32 = 3
    case bool = 4
}

/// Static reflection metadata for one shader stage I/O location.
public struct WGSLStaticLocation: Hashable, Sendable {
    /// Whether this location is a vertex/fragment input or output.
    public let kind: WGSLStaticLocationKind
    /// Location index declared with `@location(n)`.
    public let location: UInt32
    /// Underlying scalar primitive kind.
    public let primitiveKind: WGSLIOPrimitiveKind
    /// Component count (1 for scalar, 2..4 for vector).
    public let vectorSize: UInt8
    /// Optional interpolation qualifiers for inter-stage locations.
    public let interpolation: Interpolation?

    /// Creates a static I/O location descriptor.
    public init(
        kind: WGSLStaticLocationKind,
        location: UInt32,
        primitiveKind: WGSLIOPrimitiveKind,
        vectorSize: UInt8,
        interpolation: Interpolation?
    ) {
        self.kind = kind
        self.location = location
        self.primitiveKind = primitiveKind
        self.vectorSize = vectorSize
        self.interpolation = interpolation
    }
}

/// Static reflection metadata for one WGSL entry point.
public struct WGSLStaticEntryPoint: Hashable, Sendable {
    /// Original WGSL entry point identifier.
    public let originalName: String
    /// Pipeline shader stage.
    public let stage: ShaderStage
    /// Length of `@builtin(clip_distances)` array if present.
    public let clipDistancesCount: UInt32
    /// Bitmask of built-in inputs/outputs referenced by the entry point.
    public let builtinFlags: UInt32
    /// Declared user-defined I/O locations.
    public let locations: [WGSLStaticLocation]

    /// Creates a static entry point descriptor.
    public init(
        originalName: String,
        stage: ShaderStage,
        clipDistancesCount: UInt32,
        builtinFlags: UInt32,
        locations: [WGSLStaticLocation]
    ) {
        self.originalName = originalName
        self.stage = stage
        self.clipDistancesCount = clipDistancesCount
        self.builtinFlags = builtinFlags
        self.locations = locations
    }
}

/// Entry point preparation request pairing an entry point name with an optional explicit layout.
public struct WGSLPrepareRequest: Hashable, Sendable {
    /// Original WGSL entry point name.
    public let entryPointName: String
    /// Explicit bind group layouts, or `nil` for auto layout derivation.
    public let bindGroupLayouts: [WGSLBindGroupLayout]?

    /// Creates a prepare request.
    public init(entryPointName: String, bindGroupLayouts: [WGSLBindGroupLayout]? = nil) {
        self.entryPointName = entryPointName
        self.bindGroupLayouts = bindGroupLayouts
    }
}

/// Updated minimum buffer binding size inferred during `prepare`.
public struct WGSLMinBindingSizeUpdate: Hashable, Sendable {
    /// Index of the request whose layout was updated.
    public let layoutIndex: UInt32
    /// Bind group index within the pipeline layout.
    public let groupIndex: UInt32
    /// Entry index within the bind group layout.
    public let entryIndex: UInt32
    /// Computed minimum buffer size in bytes.
    public let newMinBindingSize: UInt64

    /// Creates a minimum binding size update record.
    public init(layoutIndex: UInt32, groupIndex: UInt32, entryIndex: UInt32, newMinBindingSize: UInt64) {
        self.layoutIndex = layoutIndex
        self.groupIndex = groupIndex
        self.entryIndex = entryIndex
        self.newMinBindingSize = newMinBindingSize
    }
}

/// Prepared entry point metadata produced by `WGSLCompiledModule.prepare`.
public struct WGSLPreparedEntryPoint: Hashable, Sendable {
    /// Original WGSL entry point name.
    public let originalName: String
    /// Mangled Metal function name.
    public let mangledName: String
    /// Stage-specific reflection metadata.
    public let typedEntryPoint: TypedEntryPointInfo
    /// Combined workgroup address-space allocation size in bytes.
    public let sizeForWorkgroupVariables: UInt64
    /// Number of bindings referenced by this entry point.
    public let bindingCount: UInt64
    /// Required immediate-data slots.
    public let requiredImmediateSlots: UInt64
    /// Required immediate-data size in bytes.
    public let immediateSize: UInt32
    /// Whether the entry point uses `@invariant`.
    public let usesInvariant: Bool
    /// Whether the compute entry point uses workgroup index.
    public let usesWorkgroupIndex: Bool
    /// Whether the compute entry point uses global invocation index.
    public let usesGlobalInvocationIndex: Bool
    /// Pipeline-override constants referenced by the entry point.
    public let specializationConstants: [String: SpecializationConstantInfo]
    /// Auto-derived bind group layouts if no explicit layout was provided.
    public let defaultLayout: [WGSLBindGroupLayout]?

    /// Creates a prepared entry point metadata record.
    public init(
        originalName: String,
        mangledName: String,
        typedEntryPoint: TypedEntryPointInfo,
        sizeForWorkgroupVariables: UInt64,
        bindingCount: UInt64,
        requiredImmediateSlots: UInt64,
        immediateSize: UInt32,
        usesInvariant: Bool,
        usesWorkgroupIndex: Bool,
        usesGlobalInvocationIndex: Bool,
        specializationConstants: [String: SpecializationConstantInfo],
        defaultLayout: [WGSLBindGroupLayout]?
    ) {
        self.originalName = originalName
        self.mangledName = mangledName
        self.typedEntryPoint = typedEntryPoint
        self.sizeForWorkgroupVariables = sizeForWorkgroupVariables
        self.bindingCount = bindingCount
        self.requiredImmediateSlots = requiredImmediateSlots
        self.immediateSize = immediateSize
        self.usesInvariant = usesInvariant
        self.usesWorkgroupIndex = usesWorkgroupIndex
        self.usesGlobalInvocationIndex = usesGlobalInvocationIndex
        self.specializationConstants = specializationConstants
        self.defaultLayout = defaultLayout
    }
}

/// Evaluated 3D compute workgroup dimensions.
public struct WGSLWorkgroupSize: Hashable, Sendable {
    /// X dimension.
    public let width: Int64
    /// Y dimension.
    public let height: Int64
    /// Z dimension.
    public let depth: Int64

    /// Creates an evaluated workgroup size.
    public init(width: Int64, height: Int64, depth: Int64) {
        self.width = width
        self.height = height
        self.depth = depth
    }
}

/// Result of `WGSLCompiler.staticCheck`.
public enum WGSLStaticCheckOutcome: Sendable {
    case success(module: WGSLCompiledModule, warnings: [CompilationMessage], entryPoints: [WGSLStaticEntryPoint])
    case failure(FailedCheck)
}

/// Result of `WGSLCompiledModule.prepare`.
public enum WGSLPrepareOutcome: Sendable {
    case success(
        preparedModule: WGSLPreparedModule,
        entryPoints: [WGSLPreparedEntryPoint],
        minBindingSizeUpdates: [WGSLMinBindingSizeUpdate]
    )
    case failure(CompilationMessage)
}

/// Result of `WGSLPreparedModule.generate`.
public enum WGSLGenerateOutcome: Sendable {
    case success(mslUTF8: ContiguousArray<UInt8>, resolvedConstants: [String: WGSLConstantValue])
    case failure(CompilationMessage)
}

// MARK: - Cache Storage & Off-Critical-Path Reclamation

// Frozen read-only AST module handle shared across threads in staticCheckCache / cleanBackup.
private struct CachedModuleRef: @unchecked Sendable {
    let value: SwiftWGSLShaderModule
}

private let wgslReclaimQueue = DispatchQueue(label: "com.apple.WebGPU.WGSLReclaim", qos: .userInitiated)
private let wgslReclaimPending = Atomic<Int>(0)

@inline(__always)
private func reclaimOffCriticalPath<T: Sendable>(_ value: T) {
    let prev = wgslReclaimPending.wrappingAdd(1, ordering: .relaxed).oldValue
    if prev >= 64 {
        _ = wgslReclaimPending.wrappingSubtract(1, ordering: .relaxed)
        return
    }
    wgslReclaimQueue.async {
        _ = value
        _ = wgslReclaimPending.wrappingSubtract(1, ordering: .relaxed)
    }
}

private let maxRetainedCacheBytes =
    ProcessInfo.processInfo.physicalMemory >= 8 * 1024 * 1024 * 1024 ? 32 * 1024 * 1024 : 10 * 1024 * 1024

private let wgslStaticCheckHashSeed: UInt64 = UInt64.random(in: 1...UInt64.max)

private func hashStaticCheckInput(source: WGSLSourceBuffer, config: WGSLConfiguration) -> UInt64 {
    let seed = wgslStaticCheckHashSeed
    var h: UInt64 = 14_695_981_039_346_656_037 ^ seed
    @inline(__always)
    func mix(_ v: UInt64) {
        h ^= v
        h &*= 1_099_511_628_211
        h ^= h >> 33
    }
    mix(seed)
    mix(UInt64(config.maxBuffersPlusVertexBuffersForVertexStage) | (UInt64(config.maxBuffersForFragmentStage) << 32))
    mix(UInt64(config.maxBuffersForComputeStage) | (UInt64(config.maximumCombinedWorkgroupVariablesSize) << 32))
    let hasExt: UInt64 = config.supportedExtensions != nil ? 1 : 0
    let extMask: UInt64 = UInt64(config.supportedExtensions?.rawValue ?? 0)
    mix(extMask | (hasExt << 32) | (UInt64(config.supportedFeatures.count) << 40))

    switch source {
    case .latin1(let arr):
        let len = arr.count
        mix(UInt64(len))
        var i = 0
        while i &+ 8 <= len {
            let w =
                UInt64(arr[i])
                | (UInt64(arr[i &+ 1]) << 8)
                | (UInt64(arr[i &+ 2]) << 16)
                | (UInt64(arr[i &+ 3]) << 24)
                | (UInt64(arr[i &+ 4]) << 32)
                | (UInt64(arr[i &+ 5]) << 40)
                | (UInt64(arr[i &+ 6]) << 48)
                | (UInt64(arr[i &+ 7]) << 56)
            mix(w)
            i &+= 8
        }
        while i < len {
            mix(UInt64(arr[i]))
            i &+= 1
        }
    case .utf16(let arr):
        let len = arr.count
        mix(UInt64(len) | (1 << 63))
        var i = 0
        while i &+ 4 <= len {
            let w =
                UInt64(arr[i])
                | (UInt64(arr[i &+ 1]) << 16)
                | (UInt64(arr[i &+ 2]) << 32)
                | (UInt64(arr[i &+ 3]) << 48)
            mix(w)
            i &+= 4
        }
        while i < len {
            mix(UInt64(arr[i]))
            i &+= 1
        }
    }

    h ^= seed
    h ^= h >> 30
    h &*= 0xbf58_476d_1ce4_e5b9
    h ^= h >> 27
    h &*= 0x94d0_49bb_1331_11eb
    h ^= h >> 31
    return h
}

private protocol CacheSizedValue: Sendable {
    var retainedBytes: Int { get }
}

private struct WGSLTwoGenCache<Key: Hashable & Sendable, Value: CacheSizedValue>: Sendable {
    let capacity: Int
    var hot: [Key: Value] = [:]
    var cold: [Key: Value] = [:]
    var hotBytes: Int = 0
    var coldBytes: Int = 0

    init(capacity: Int) {
        self.capacity = capacity
    }

    mutating func find(_ key: Key) -> (value: Value?, evicted: [Key: Value]?, freedBytes: Int) {
        if let value = hot[key] {
            return (value, nil, 0)
        }
        guard let promoted = cold.removeValue(forKey: key) else {
            return (nil, nil, 0)
        }
        let promotedBytes = promoted.retainedBytes
        coldBytes &-= promotedBytes
        var evicted: [Key: Value]? = nil
        var freedBytes = 0
        if hot.count >= capacity {
            evicted = cold
            freedBytes = coldBytes
            cold = hot
            coldBytes = hotBytes
            hot = [:]
            hotBytes = 0
        }
        hot[key] = promoted
        hotBytes &+= promotedBytes
        return (promoted, evicted, freedBytes)
    }

    mutating func set(_ key: Key, _ value: Value) -> (evicted: [Key: Value]?, deltaBytes: Int) {
        var deltaBytes = value.retainedBytes
        if let removedCold = cold.removeValue(forKey: key) {
            coldBytes &-= removedCold.retainedBytes
            deltaBytes &-= removedCold.retainedBytes
        }
        var evicted: [Key: Value]? = nil
        if hot.count >= capacity && hot[key] == nil {
            evicted = cold
            deltaBytes &-= coldBytes
            cold = hot
            coldBytes = hotBytes
            hot = [:]
            hotBytes = 0
        }
        if let replacedHot = hot.updateValue(value, forKey: key) {
            hotBytes &-= replacedHot.retainedBytes
            deltaBytes &-= replacedHot.retainedBytes
        }
        hotBytes &+= value.retainedBytes
        return (evicted, deltaBytes)
    }

    mutating func dropCold() -> (evicted: [Key: Value]?, freedBytes: Int) {
        if cold.isEmpty {
            return (nil, 0)
        }
        let oldCold = cold
        let freed = coldBytes
        cold = [:]
        coldBytes = 0
        return (oldCold, freed)
    }

    mutating func clear() -> (hot: [Key: Value], cold: [Key: Value], freedBytes: Int) {
        let oldHot = hot
        let oldCold = cold
        let freed = hotBytes &+ coldBytes
        hot = [:]
        cold = [:]
        hotBytes = 0
        coldBytes = 0
        return (oldHot, oldCold, freed)
    }
}

private struct SeenHashFilter: Sendable {
    private static let bucketCount = 1024
    private static let bucketMask = bucketCount - 1
    private var slots0 = [UInt64](repeating: 0, count: bucketCount)
    private var slots1 = [UInt64](repeating: 0, count: bucketCount)

    mutating func checkAndRecord(_ hash: UInt64) -> Bool {
        let h = hash == 0 ? 1 : hash
        let idx = Int(h & UInt64(Self.bucketMask))
        if slots0[idx] == h || slots1[idx] == h {
            return true
        }
        slots1[idx] = slots0[idx]
        slots0[idx] = h
        return false
    }

    mutating func clear() {
        for i in 0..<Self.bucketCount {
            slots0[i] = 0
            slots1[i] = 0
        }
    }
}

private struct CachedStaticCheckEntry: CacheSizedValue {
    let source: WGSLSourceBuffer
    let config: WGSLConfiguration
    let module: CachedModuleRef
    let warnings: [CompilationMessage]
    let entryPoints: [WGSLStaticEntryPoint]
    let retainedBytes: Int
}

private struct CachedFailedCheckEntry: CacheSizedValue {
    let source: WGSLSourceBuffer
    let config: WGSLConfiguration
    let failed: FailedCheck
    let retainedBytes: Int
}

private struct PrepareCacheEntryKey: Hashable, Sendable {
    let entryPointName: String
    let hasLayout: Bool
    let bindGroupLayouts: [WGSLBindGroupLayout]
}

private struct PrepareCacheKey: Hashable, Sendable {
    let moduleID: UInt64
    let entries: [PrepareCacheEntryKey]
}

private struct CachedPrepareEntry: CacheSizedValue {
    let preparedModule: WGSLPreparedModule
    let updatedMinBindingSizes: [WGSLMinBindingSizeUpdate]
    let retainedBytes: Int
}

private struct CachedScalarConstantKey: Hashable, Sendable {
    let key: String
    let kind: UInt8
    let bits: UInt64
}

private struct GenerateCacheKey: Hashable, Sendable {
    let prepareID: UInt64
    let deviceState: WGSLDeviceState
    let constants: [CachedScalarConstantKey]
}

private struct CachedGenerateEntry: CacheSizedValue {
    let msl: ContiguousArray<UInt8>
    let resolvedConstants: [String: WGSLConstantValue]
    let retainedBytes: Int
}

private final class StaticCheckCacheShard: Sendable {
    struct State: Sendable {
        var seenFilter = SeenHashFilter()
        var staticChecks = WGSLTwoGenCache<UInt64, CachedStaticCheckEntry>(capacity: 64)
        var failedStaticChecks = WGSLTwoGenCache<UInt64, CachedFailedCheckEntry>(capacity: 64)
    }
    let lock = Mutex<State>(State())
}

private final class SwiftWGSLCompilerCaches: Sendable {
    static let shardCount = 8
    static let shardMask = shardCount - 1

    struct GlobalState: Sendable {
        var prepares = WGSLTwoGenCache<PrepareCacheKey, CachedPrepareEntry>(capacity: 512)
        var generates = WGSLTwoGenCache<GenerateCacheKey, CachedGenerateEntry>(capacity: 512)
    }

    let staticShards: [StaticCheckCacheShard] = (0..<shardCount).map { _ in StaticCheckCacheShard() }
    let global = Mutex<GlobalState>(GlobalState())
    let idCounter = Atomic<UInt64>(1)
    let retainedBytes = Atomic<Int>(0)

    @inline(__always)
    func nextID() -> UInt64 {
        idCounter.wrappingAdd(1, ordering: .relaxed).oldValue
    }

    @inline(__always)
    func shard(for hash: UInt64) -> StaticCheckCacheShard {
        staticShards[Int((hash >> 32) & UInt64(Self.shardMask))]
    }

    @inline(__always)
    func adjustRetainedBytes(_ delta: Int) -> Int {
        if delta == 0 {
            return retainedBytes.load(ordering: .relaxed)
        }
        return retainedBytes.wrappingAdd(delta, ordering: .relaxed).newValue
    }

    func evictToBudgetIfNeeded() {
        if retainedBytes.load(ordering: .relaxed) <= maxRetainedCacheBytes {
            return
        }
        let targetBytes = (maxRetainedCacheBytes * 3) / 4
        for shard in staticShards {
            let (okEvicted, failEvicted, freed) = shard.lock.withLock {
                state -> ([UInt64: CachedStaticCheckEntry]?, [UInt64: CachedFailedCheckEntry]?, Int) in
                let ok = state.staticChecks.dropCold()
                let fail = state.failedStaticChecks.dropCold()
                return (ok.evicted, fail.evicted, ok.freedBytes &+ fail.freedBytes)
            }
            if freed > 0 {
                _ = adjustRetainedBytes(-freed)
            }
            if let okEvicted, !okEvicted.isEmpty { reclaimOffCriticalPath(okEvicted) }
            if let failEvicted, !failEvicted.isEmpty { reclaimOffCriticalPath(failEvicted) }
            if retainedBytes.load(ordering: .relaxed) <= targetBytes {
                return
            }
        }
        let (prepEvicted, genEvicted, globalFreed) = global.withLock {
            state -> ([PrepareCacheKey: CachedPrepareEntry]?, [GenerateCacheKey: CachedGenerateEntry]?, Int) in
            let prep = state.prepares.dropCold()
            let gen = state.generates.dropCold()
            return (prep.evicted, gen.evicted, prep.freedBytes &+ gen.freedBytes)
        }
        if globalFreed > 0 {
            _ = adjustRetainedBytes(-globalFreed)
        }
        if let prepEvicted, !prepEvicted.isEmpty { reclaimOffCriticalPath(prepEvicted) }
        if let genEvicted, !genEvicted.isEmpty { reclaimOffCriticalPath(genEvicted) }
        if retainedBytes.load(ordering: .relaxed) <= maxRetainedCacheBytes {
            return
        }
        for shard in staticShards {
            let (okCleared, failCleared) = shard.lock.withLock { state in
                (state.staticChecks.clear(), state.failedStaticChecks.clear())
            }
            let freed = okCleared.freedBytes &+ failCleared.freedBytes
            if freed > 0 {
                _ = adjustRetainedBytes(-freed)
            }
            if !okCleared.hot.isEmpty { reclaimOffCriticalPath(okCleared.hot) }
            if !okCleared.cold.isEmpty { reclaimOffCriticalPath(okCleared.cold) }
            if !failCleared.hot.isEmpty { reclaimOffCriticalPath(failCleared.hot) }
            if !failCleared.cold.isEmpty { reclaimOffCriticalPath(failCleared.cold) }
            if retainedBytes.load(ordering: .relaxed) <= targetBytes {
                return
            }
        }
        if retainedBytes.load(ordering: .relaxed) > maxRetainedCacheBytes {
            let (prepCleared, genCleared) = global.withLock { state in
                (state.prepares.clear(), state.generates.clear())
            }
            let freed = prepCleared.freedBytes &+ genCleared.freedBytes
            if freed > 0 {
                _ = adjustRetainedBytes(-freed)
            }
            if !prepCleared.hot.isEmpty { reclaimOffCriticalPath(prepCleared.hot) }
            if !prepCleared.cold.isEmpty { reclaimOffCriticalPath(prepCleared.cold) }
            if !genCleared.hot.isEmpty { reclaimOffCriticalPath(genCleared.hot) }
            if !genCleared.cold.isEmpty { reclaimOffCriticalPath(genCleared.cold) }
        }
    }
}

private let swiftWGSLCompilerCaches = SwiftWGSLCompilerCaches()

private func sourceByteCount(_ source: WGSLSourceBuffer) -> Int {
    switch source {
    case .latin1(let arr): arr.count
    case .utf16(let arr): arr.count * 2
    }
}

internal func makeSourceBuffer(latin1Bytes: [UInt8]?, utf16Bytes: [UInt8]?, swiftString: String?) -> WGSLSourceBuffer {
    if let latin1Bytes {
        var codeUnits = ContiguousArray<UInt8>()
        codeUnits.reserveCapacity(latin1Bytes.count)
        codeUnits.append(contentsOf: latin1Bytes)
        return .latin1(codeUnits)
    }
    if let utf16Bytes {
        let unitCount = utf16Bytes.count / 2
        var codeUnits = ContiguousArray<UInt16>()
        codeUnits.reserveCapacity(unitCount)
        var i = 0
        while i &+ 1 < utf16Bytes.count {
            let lo = UInt16(utf16Bytes[i])
            let hi = UInt16(utf16Bytes[i &+ 1])
            codeUnits.append(lo | (hi << 8))
            i &+= 2
        }
        return .utf16(codeUnits)
    }
    if let swiftString {
        var isLatin1 = true
        for scalar in swiftString.unicodeScalars where scalar.value > 0xFF {
            isLatin1 = false
            break
        }
        if isLatin1 {
            var codeUnits = ContiguousArray<UInt8>()
            codeUnits.reserveCapacity(swiftString.unicodeScalars.count)
            for scalar in swiftString.unicodeScalars {
                codeUnits.append(UInt8(truncatingIfNeeded: scalar.value))
            }
            return .latin1(codeUnits)
        }
        var codeUnits = ContiguousArray<UInt16>()
        codeUnits.reserveCapacity(swiftString.utf16.count)
        codeUnits.append(contentsOf: swiftString.utf16)
        return .utf16(codeUnits)
    }
    return .latin1([])
}

private func sourcesEqual(_ a: WGSLSourceBuffer, _ b: WGSLSourceBuffer) -> Bool {
    switch (a, b) {
    case (.latin1(let x), .latin1(let y)): x == y
    case (.utf16(let x), .utf16(let y)): x == y
    default: false
    }
}

private func makeScalarConstantCacheKeys(_ constants: [String: WGSLConstantValue]) -> [CachedScalarConstantKey] {
    if constants.isEmpty { return [] }
    var keys: [CachedScalarConstantKey] = []
    keys.reserveCapacity(constants.count)
    for (k, val) in constants {
        let kind: UInt8
        let bits: UInt64
        switch val {
        case .bool(let b):
            kind = 0
            bits = b ? 1 : 0
        case .i32(let i):
            kind = 1
            bits = UInt64(UInt32(bitPattern: i))
        case .u32(let u):
            kind = 2
            bits = UInt64(u)
        case .f32(let f):
            kind = 3
            bits = UInt64(f.bitPattern)
        case .f16(let h):
            kind = 4
            bits = UInt64(h.bitPattern)
        case .abstractInt(let i):
            kind = 5
            bits = UInt64(bitPattern: i)
        case .abstractFloat(let d):
            kind = 6
            bits = d.bitPattern
        }
        keys.append(CachedScalarConstantKey(key: k, kind: kind, bits: bits))
    }
    keys.sort { $0.key < $1.key }
    return keys
}

private func encodePrimitiveKindForMetadata(_ p: PrimitiveKind) -> WGSLIOPrimitiveKind {
    switch p {
    case .i32: .i32
    case .u32: .u32
    case .f16: .f16
    case .f32: .f32
    case .bool: .bool
    default: .f32
    }
}

private func extractPrimitiveAndVectorSize(_ type: WGSLType) -> (WGSLIOPrimitiveKind, UInt8)? {
    switch type.kind {
    case .primitive(let p):
        return (encodePrimitiveKindForMetadata(p), 1)
    case .vector(let elem, let size):
        if case .primitive(let p) = elem.kind {
            return (encodePrimitiveKindForMetadata(p), size)
        }
        return nil
    default:
        return nil
    }
}

// MARK: - Compilation Passes & Reflection Extraction

private enum StaticPassOutcome {
    case success(module: SwiftWGSLShaderModule, warnings: [CompilationMessage])
    case failure(FailedCheck)
}

private func runStaticCheckPasses(source: WGSLSourceBuffer, config: WGSLConfiguration) -> StaticPassOutcome {
    WGSLThreadTables.withCurrent { tables in
        let module = SwiftWGSLShaderModule(source: source, configuration: config, sharedTypes: tables.builtinTypes)
        var warnings: [CompilationMessage] = []

        func runCheckPass(_ pass: () -> FailedCheck?) -> FailedCheck? {
            if let failed = pass() {
                if !failed.errors.isEmpty {
                    var allWarnings = warnings
                    allWarnings.append(contentsOf: failed.warnings)
                    return FailedCheck(errors: failed.errors, warnings: allWarnings)
                }
                warnings.append(contentsOf: failed.warnings)
            }
            return nil
        }

        func failOut(_ fail: FailedCheck) -> StaticPassOutcome {
            if module.declarations.count >= 8 {
                reclaimOffCriticalPath(CachedModuleRef(value: module))
            }
            return .failure(fail)
        }

        if let fail = runCheckPass({ Parser.parse(module, tables: tables) }) { return failOut(fail) }
        if let fail = runCheckPass({ reorderGlobals(module, tables: tables) }) { return failOut(fail) }
        if let fail = runCheckPass({ TypeChecker.check(module, tables: tables) }) { return failOut(fail) }
        if let fail = runCheckPass({ AttributeValidator.validate(module) }) { return failOut(fail) }
        buildCallGraph(module)
        if let fail = runCheckPass({ IOValidator.validate(module, tables: tables) }) { return failOut(fail) }
        if let fail = runCheckPass({ VisibilityValidator.validate(module) }) { return failOut(fail) }
        let needsUniformity = module.usesUniformitySensitiveBuiltins || module.usesSubgroupBuiltins
        let hasComputeOverride = !module.overrides.isEmpty && module.callGraph.entrypoints.contains(where: { $0.stage == .compute })
        let needsMangleNow = module.needsPointerRewrite || needsUniformity || hasComputeOverride
        if needsMangleNow {
            NameMangler.mangle(module, tables: tables)
            EvaluationOrderRewriter.rewrite(module)
            PointerRewriter.rewrite(module)
        } else {
            module.needsDeferredMangleAndEvalOrder = true
        }
        if let fail = runCheckPass({ AliasAnalysis.analyze(module) }) { return failOut(fail) }
        if needsUniformity {
            if let fail = runCheckPass({ UniformityAnalysis.analyze(module, tables: tables) }) { return failOut(fail) }
        }

        for ext in module.enabledExtensions.extensions {
            let isSupported: Bool =
                if let supported = config.supportedExtensions {
                    supported.contains(ext)
                } else {
                    module.hasFeature(ext.webGPUFeatureName)
                }
            if !isSupported {
                let err = CompilationMessage(
                    "Extension '\(ext.name)' requires feature '\(ext.webGPUFeatureName)' which is not enabled on this device",
                    .empty
                )
                return failOut(FailedCheck(error: err, warnings: warnings))
            }
        }

        for ep in module.callGraph.entrypoints where ep.stage == .compute {
            for attr in ep.function.attributes {
                if case .workgroupSize(let x, let y, let z) = attr.kind {
                    _ = module.registerWorkgroupSizeExpression(x)
                    if let y { _ = module.registerWorkgroupSizeExpression(y) }
                    if let z { _ = module.registerWorkgroupSizeExpression(z) }
                    break
                }
            }
        }
        module.initialDeclarationCount = module.declarations.count
        return .success(module: module, warnings: warnings)
    }
}

private func collectStaticEntryPoints(_ module: SwiftWGSLShaderModule) -> [WGSLStaticEntryPoint] {
    var result: [WGSLStaticEntryPoint] = []
    result.reserveCapacity(module.callGraph.entrypoints.count)
    for ep in module.callGraph.entrypoints {
        let fn = ep.function
        var clipDistancesCount: UInt32 = 0
        var builtinFlags: UInt32 = 0
        var locItems: [WGSLStaticLocation] = []

        switch ep.stage {
        case .vertex:
            for param in fn.parameters where param.role == .userDefined {
                guard let t = param.typeName.inferredType else { continue }
                if case .structure(let s, _) = t.kind {
                    for member in s.members {
                        guard let loc = member.location, let mt = member.type.inferredType, let (pk, vs) = extractPrimitiveAndVectorSize(mt)
                        else { continue }
                        locItems.append(
                            WGSLStaticLocation(kind: .vertexInput, location: loc, primitiveKind: pk, vectorSize: vs, interpolation: nil)
                        )
                    }
                } else if let loc = param.location, let (pk, vs) = extractPrimitiveAndVectorSize(t) {
                    locItems.append(
                        WGSLStaticLocation(kind: .vertexInput, location: loc, primitiveKind: pk, vectorSize: vs, interpolation: nil)
                    )
                }
            }
            if let retType = fn.returnType?.inferredType {
                if case .structure(let s, _) = retType.kind {
                    for member in s.members {
                        if member.builtin == .clipDistances, let mt = member.type.inferredType, case .array(_, .constant(let n)) = mt.kind {
                            clipDistancesCount = n
                        }
                        if let loc = member.location, member.builtin == nil, let mt = member.type.inferredType,
                            let (pk, vs) = extractPrimitiveAndVectorSize(mt)
                        {
                            locItems.append(
                                WGSLStaticLocation(
                                    kind: .vertexOutput,
                                    location: loc,
                                    primitiveKind: pk,
                                    vectorSize: vs,
                                    interpolation: member.interpolation
                                )
                            )
                        }
                    }
                } else if fn.returnTypeBuiltin == nil, let loc = fn.returnTypeLocation,
                    let (pk, vs) = extractPrimitiveAndVectorSize(retType)
                {
                    locItems.append(
                        WGSLStaticLocation(
                            kind: .vertexOutput,
                            location: loc,
                            primitiveKind: pk,
                            vectorSize: vs,
                            interpolation: fn.returnTypeInterpolation
                        )
                    )
                }
            }

        case .fragment:
            func recordFragmentInputBuiltin(_ b: Builtin) {
                switch b {
                case .frontFacing: builtinFlags |= (1 << 0)
                case .sampleIndex: builtinFlags |= (1 << 1)
                case .sampleMask: builtinFlags |= (1 << 2)
                case .fragDepth: builtinFlags |= (1 << 4)
                case .primitiveIndex: builtinFlags |= (1 << 6)
                case .subgroupInvocationId: builtinFlags |= (1 << 7)
                case .subgroupSize: builtinFlags |= (1 << 8)
                default: break
                }
            }
            for param in fn.parameters where param.role == .userDefined {
                guard let t = param.typeName.inferredType else { continue }
                if case .structure(let s, _) = t.kind {
                    for member in s.members {
                        if let b = member.builtin {
                            recordFragmentInputBuiltin(b)
                        }
                        if let loc = member.location, let mt = member.type.inferredType, let (pk, vs) = extractPrimitiveAndVectorSize(mt) {
                            locItems.append(
                                WGSLStaticLocation(
                                    kind: .fragmentInput,
                                    location: loc,
                                    primitiveKind: pk,
                                    vectorSize: vs,
                                    interpolation: member.interpolation
                                )
                            )
                        }
                    }
                } else {
                    if let b = param.builtin {
                        recordFragmentInputBuiltin(b)
                    }
                    if let loc = param.location, let (pk, vs) = extractPrimitiveAndVectorSize(t) {
                        locItems.append(
                            WGSLStaticLocation(
                                kind: .fragmentInput,
                                location: loc,
                                primitiveKind: pk,
                                vectorSize: vs,
                                interpolation: param.interpolation
                            )
                        )
                    }
                }
            }
            if let retType = fn.returnType?.inferredType {
                if case .structure(let s, _) = retType.kind {
                    for member in s.members {
                        if let b = member.builtin {
                            if b == .sampleMask { builtinFlags |= (1 << 3) }
                            if b == .fragDepth { builtinFlags |= (1 << 4) }
                        }
                        for attr in member.attributes {
                            if case .builtin(let b, _) = attr.kind {
                                if b == .sampleMask { builtinFlags |= (1 << 3) }
                                if b == .fragDepth { builtinFlags |= (1 << 4) }
                            }
                        }
                        if let loc = member.location, member.builtin == nil, let mt = member.type.inferredType,
                            let (pk, vs) = extractPrimitiveAndVectorSize(mt)
                        {
                            if member.blendSrc != nil { builtinFlags |= (1 << 5) }
                            locItems.append(
                                WGSLStaticLocation(
                                    kind: .fragmentOutput,
                                    location: loc,
                                    primitiveKind: pk,
                                    vectorSize: vs,
                                    interpolation: nil
                                )
                            )
                        }
                    }
                } else {
                    var hasReturnBuiltin = fn.returnTypeBuiltin != nil
                    if let b = fn.returnTypeBuiltin {
                        if b == .sampleMask { builtinFlags |= (1 << 3) }
                        if b == .fragDepth { builtinFlags |= (1 << 4) }
                    }
                    var hasReturnBlendSrc = false
                    for attr in fn.returnAttributes {
                        switch attr.kind {
                        case .builtin(let b, _):
                            hasReturnBuiltin = true
                            if b == .sampleMask { builtinFlags |= (1 << 3) }
                            if b == .fragDepth { builtinFlags |= (1 << 4) }
                        case .blendSrc:
                            hasReturnBlendSrc = true
                        default:
                            break
                        }
                    }
                    if !hasReturnBuiltin, let (pk, vs) = extractPrimitiveAndVectorSize(retType) {
                        if hasReturnBlendSrc { builtinFlags |= (1 << 5) }
                        locItems.append(
                            WGSLStaticLocation(
                                kind: .fragmentOutput,
                                location: fn.returnTypeLocation ?? 0,
                                primitiveKind: pk,
                                vectorSize: vs,
                                interpolation: nil
                            )
                        )
                    }
                }
            }

        case .compute:
            break
        }

        result.append(
            WGSLStaticEntryPoint(
                originalName: ep.originalName,
                stage: ep.stage,
                clipDistancesCount: clipDistancesCount,
                builtinFlags: builtinFlags,
                locations: locItems
            )
        )
    }
    return result
}

private func buildPreparedEntryPoints(_ entryPoints: [String: EntryPointInformation]) -> [WGSLPreparedEntryPoint] {
    var result: [WGSLPreparedEntryPoint] = []
    result.reserveCapacity(entryPoints.count)
    for (_, info) in entryPoints.sorted(by: { $0.key < $1.key }) {
        result.append(
            WGSLPreparedEntryPoint(
                originalName: info.originalName,
                mangledName: info.mangledName,
                typedEntryPoint: info.typedEntryPoint,
                sizeForWorkgroupVariables: info.sizeForWorkgroupVariables,
                bindingCount: info.bindingCount,
                requiredImmediateSlots: info.requiredImmediateSlots,
                immediateSize: info.immediateSize,
                usesInvariant: info.usesInvariant,
                usesWorkgroupIndex: info.usesWorkgroupIndex,
                usesGlobalInvocationIndex: info.usesGlobalInvocationIndex,
                specializationConstants: info.specializationConstants,
                defaultLayout: info.defaultLayout?.bindGroupLayouts
            )
        )
    }
    return result
}

// MARK: - WGSLPreparedModule (Checked Sendable via Mutex<SwiftWGSLShaderModule>)

/// Prepared WGSL shader module ready for Metal code generation.
public final class WGSLPreparedModule: Sendable {
    private struct LockedState {
        let moduleRef: CachedModuleRef
        let entryPoints: [String: EntryPointInformation]
    }

    private let prepareID: UInt64
    private let sourceCount: Int
    private let needsUndo: Bool
    private let lockedState: Mutex<LockedState>
    /// Reflection metadata for each prepared entry point.
    public let preparedEntryPoints: [WGSLPreparedEntryPoint]

    fileprivate init(
        prepareID: UInt64,
        preparedModule: CachedModuleRef,
        entryPoints: sending [String: EntryPointInformation]
    ) {
        self.prepareID = prepareID
        self.sourceCount = preparedModule.value.source.count
        self.needsUndo = !preparedModule.value.overrides.isEmpty || !preparedModule.value.overrideValidations.isEmpty
        self.preparedEntryPoints = buildPreparedEntryPoints(entryPoints)
        self.lockedState = Mutex(LockedState(moduleRef: preparedModule, entryPoints: entryPoints))
    }

    /// Generates Metal Shading Language source for the given override constants and device state.
    public func generate(
        constants: [String: WGSLConstantValue],
        deviceState: WGSLDeviceState
    ) -> WGSLGenerateOutcome {
        let genCacheKey: GenerateCacheKey? =
            if prepareID != 0 && sourceCount <= 262_144 {
                GenerateCacheKey(prepareID: prepareID, deviceState: deviceState, constants: makeScalarConstantCacheKeys(constants))
            } else {
                nil
            }

        if let genCacheKey {
            let lookup = swiftWGSLCompilerCaches.global.withLock { state in
                state.generates.find(genCacheKey)
            }
            if lookup.freedBytes > 0 {
                _ = swiftWGSLCompilerCaches.adjustRetainedBytes(-lookup.freedBytes)
            }
            if let evicted = lookup.evicted, !evicted.isEmpty {
                reclaimOffCriticalPath(evicted)
            }
            if let hit = lookup.value {
                return .success(mslUTF8: hit.msl, resolvedConstants: hit.resolvedConstants)
            }
        }

        let outcome: WGSLGenerateOutcome = lockedState.withLock { state in
            let targetModule = state.moduleRef.value
            var internalConstants: [String: ConstantValue] = [:]
            internalConstants.reserveCapacity(constants.count)
            for (k, v) in constants {
                internalConstants[k] = v.toConstantValue()
            }
            if needsUndo {
                targetModule.constantValueUndoLog = []
            }
            defer {
                if needsUndo {
                    if let log = targetModule.constantValueUndoLog {
                        var idx = log.count &- 1
                        while idx >= 0 {
                            let (expr, prev) = log[idx]
                            expr.setConstantValue(prev)
                            idx &-= 1
                        }
                    }
                    targetModule.constantValueUndoLog = nil
                }
            }
            if let err = validateOverrides(targetModule, entryPoints: state.entryPoints, overrideValues: &internalConstants) {
                return .failure(err)
            }
            let msl = MetalCodeGenerator.generateUTF8(
                shaderModule: targetModule,
                entryPoints: state.entryPoints,
                constantValues: internalConstants,
                deviceState: deviceState
            )
            var resolved: [String: WGSLConstantValue] = [:]
            resolved.reserveCapacity(internalConstants.count)
            for (k, v) in internalConstants {
                if let publicVal = WGSLConstantValue(v) {
                    resolved[k] = publicVal
                }
            }
            return .success(mslUTF8: msl, resolvedConstants: resolved)
        }

        if case .success(let msl, let resolved) = outcome, let genCacheKey {
            let entryBytes = msl.count + resolved.count * 64 + 128
            if entryBytes <= maxRetainedCacheBytes {
                let entry = CachedGenerateEntry(msl: msl, resolvedConstants: resolved, retainedBytes: entryBytes)
                let setResult = swiftWGSLCompilerCaches.global.withLock { state in
                    state.generates.set(genCacheKey, entry)
                }
                if let evicted = setResult.evicted, !evicted.isEmpty {
                    reclaimOffCriticalPath(evicted)
                }
                if swiftWGSLCompilerCaches.adjustRetainedBytes(setResult.deltaBytes) > maxRetainedCacheBytes {
                    swiftWGSLCompilerCaches.evictToBudgetIfNeeded()
                }
            }
        }

        return outcome
    }
}

// MARK: - WGSLCompiledModule

/// Statically checked WGSL shader module.
public final class WGSLCompiledModule: Sendable {
    private let moduleRef: CachedModuleRef
    private let cachingEnabled: Bool

    fileprivate init(_ module: SwiftWGSLShaderModule, cachingEnabled: Bool) {
        self.moduleRef = CachedModuleRef(value: module)
        self.cachingEnabled = cachingEnabled
    }

    /// Approximate retained memory footprint in bytes.
    public var memoryFootprint: Int {
        moduleRef.value.memoryFootprint()
    }

    /// Returns whether the shader declares a pipeline-override constant matching `key`.
    public func containsOverride(_ key: String) -> Bool {
        moduleRef.value.containsOverride(key)
    }

    /// Rewrites the module for the requested entry points and optional pipeline layouts.
    public func prepare(requests: [WGSLPrepareRequest]) -> WGSLPrepareOutcome {
        let baseModule = moduleRef.value
        let entryPointCount = requests.count
        var epNames: [String] = []
        epNames.reserveCapacity(entryPointCount)
        var pipelineLayouts: [String: WGSLPipelineLayout?] = [:]
        var layoutsByIndex: [(index: UInt32, layout: WGSLPipelineLayout)] = []

        for (epIdx, req) in requests.enumerated() {
            epNames.append(req.entryPointName)
            guard let bgls = req.bindGroupLayouts else {
                pipelineLayouts[req.entryPointName] = .some(nil)
                continue
            }
            let layout = WGSLPipelineLayout(bindGroupLayouts: bgls)
            pipelineLayouts[req.entryPointName] = layout
            layoutsByIndex.append((index: UInt32(epIdx), layout: layout))
        }

        var useInPlace = false
        var needsCleanBackup = false
        var cloneSource: SwiftWGSLShaderModule = baseModule
        if !baseModule.isSharedInCache && baseModule.overrides.isEmpty {
            let baseRef = moduleRef
            let decision = swiftWGSLCompilerCaches.global.withLock {
                _ -> (useInPlace: Bool, needsBackup: Bool, backup: CachedModuleRef?) in
                let bm = baseRef.value
                if !bm.consumedInPlace {
                    bm.consumedInPlace = true
                    return (true, false, nil)
                }
                if let backup = bm.cleanBackup {
                    return (false, false, CachedModuleRef(value: backup))
                }
                return (false, true, nil)
            }
            useInPlace = decision.useInPlace
            needsCleanBackup = decision.needsBackup
            if let backup = decision.backup {
                cloneSource = backup.value
            }

            if needsCleanBackup {
                switch runStaticCheckPasses(source: baseModule.source, config: baseModule.configuration) {
                case .success(let fresh, _):
                    fresh.moduleID = swiftWGSLCompilerCaches.nextID()
                    fresh.isSharedInCache = true
                    let freshRef = CachedModuleRef(value: fresh)
                    let resolvedBackup = swiftWGSLCompilerCaches.global.withLock { _ -> CachedModuleRef in
                        let bm = baseRef.value
                        if let existing = bm.cleanBackup {
                            return CachedModuleRef(value: existing)
                        }
                        bm.cleanBackup = freshRef.value
                        return freshRef
                    }
                    cloneSource = resolvedBackup.value
                case .failure(let failed):
                    return .failure(failed.errors.first ?? CompilationMessage("WGSL prepare failed", .empty))
                }
            }
        }

        var prepareCacheKey: PrepareCacheKey? = nil
        if cachingEnabled && !useInPlace && cloneSource.source.count <= 262_144 {
            let cloneModuleID = cloneSource.moduleID
            precondition(cloneModuleID != 0)
            var prepareCacheEntries: [PrepareCacheEntryKey] = []
            prepareCacheEntries.reserveCapacity(entryPointCount)
            for epName in epNames {
                if let layout = pipelineLayouts[epName] ?? nil {
                    prepareCacheEntries.append(
                        PrepareCacheEntryKey(entryPointName: epName, hasLayout: true, bindGroupLayouts: layout.bindGroupLayouts)
                    )
                } else {
                    prepareCacheEntries.append(PrepareCacheEntryKey(entryPointName: epName, hasLayout: false, bindGroupLayouts: []))
                }
            }
            let key = PrepareCacheKey(moduleID: cloneModuleID, entries: prepareCacheEntries)
            prepareCacheKey = key
            let lookup = swiftWGSLCompilerCaches.global.withLock { state in
                state.prepares.find(key)
            }
            if lookup.freedBytes > 0 {
                _ = swiftWGSLCompilerCaches.adjustRetainedBytes(-lookup.freedBytes)
            }
            if let evicted = lookup.evicted, !evicted.isEmpty {
                reclaimOffCriticalPath(evicted)
            }
            if let hit = lookup.value {
                return .success(
                    preparedModule: hit.preparedModule,
                    entryPoints: hit.preparedModule.preparedEntryPoints,
                    minBindingSizeUpdates: hit.updatedMinBindingSizes
                )
            }
        }

        let preparedModule: SwiftWGSLShaderModule
        if useInPlace {
            preparedModule = baseModule
        } else {
            let requestedEntryPoints = pipelineLayouts.isEmpty ? nil : Set(pipelineLayouts.keys)
            let (cloned, _) = cloneSource.cloneForPrepare(requestedEntryPoints: requestedEntryPoints)
            preparedModule = cloned
        }
        if preparedModule.needsDeferredMangleAndEvalOrder {
            WGSLThreadTables.withCurrent { tables in
                NameMangler.mangle(preparedModule, tables: tables)
            }
            EvaluationOrderRewriter.rewrite(preparedModule)
            preparedModule.needsDeferredMangleAndEvalOrder = false
        }
        BoundsCheckPass.run(preparedModule)
        EntryPointRewriter.rewriteAll(preparedModule, pipelineLayouts: pipelineLayouts)

        let entryPoints: [String: EntryPointInformation]
        switch GlobalVariableRewriter.rewrite(preparedModule, pipelineLayouts: pipelineLayouts) {
        case .success(let eps):
            entryPoints = eps
        case .failure(let err):
            return .failure(err)
        }

        var updatedMinBindingSizes: [WGSLMinBindingSizeUpdate] = []
        for (layoutIdx, layout) in layoutsByIndex {
            for upd in layout.updatedMinBindingSizes {
                updatedMinBindingSizes.append(
                    WGSLMinBindingSizeUpdate(
                        layoutIndex: layoutIdx,
                        groupIndex: upd.groupIndex,
                        entryIndex: upd.entryIndex,
                        newMinBindingSize: upd.newMinBindingSize
                    )
                )
            }
        }

        let preparedBytes = preparedModule.memoryFootprint()
        let canStoreInPrepareCache =
            cachingEnabled && prepareCacheKey != nil && !preparedModule.hasMutatingBoundsCheckOverride
            && preparedBytes <= maxRetainedCacheBytes
        let prepareID: UInt64 = canStoreInPrepareCache ? swiftWGSLCompilerCaches.nextID() : 0
        let prepared = WGSLPreparedModule(
            prepareID: prepareID,
            preparedModule: CachedModuleRef(value: preparedModule),
            entryPoints: entryPoints
        )
        if canStoreInPrepareCache, let prepareCacheKey {
            let cachedEntry = CachedPrepareEntry(
                preparedModule: prepared,
                updatedMinBindingSizes: updatedMinBindingSizes,
                retainedBytes: preparedBytes
            )
            let setResult = swiftWGSLCompilerCaches.global.withLock { state in
                state.prepares.set(prepareCacheKey, cachedEntry)
            }
            if let evicted = setResult.evicted, !evicted.isEmpty {
                reclaimOffCriticalPath(evicted)
            }
            if swiftWGSLCompilerCaches.adjustRetainedBytes(setResult.deltaBytes) > maxRetainedCacheBytes {
                swiftWGSLCompilerCaches.evictToBudgetIfNeeded()
            }
        }

        return .success(
            preparedModule: prepared,
            entryPoints: prepared.preparedEntryPoints,
            minBindingSizeUpdates: updatedMinBindingSizes
        )
    }

    /// Evaluates a compute entry point's `@workgroup_size` expressions with override constants.
    public func evaluateWorkgroupSize(
        widthExprID: UInt32,
        heightExprID: UInt32,
        depthExprID: UInt32,
        constants: [String: WGSLConstantValue]
    ) -> WGSLWorkgroupSize? {
        let module = moduleRef.value
        guard let widthExpr = module.workgroupSizeExpression(forID: widthExprID) else {
            return nil
        }
        var internalConstants: [String: ConstantValue] = [:]
        internalConstants.reserveCapacity(constants.count)
        for (k, v) in constants {
            internalConstants[k] = v.toConstantValue()
        }
        guard let wVal = evaluateExpression(module, widthExpr, overrideValues: internalConstants, mutateConstantValue: false) else {
            return nil
        }
        let hVal: Int64
        if heightExprID != 0 {
            guard let hExpr = module.workgroupSizeExpression(forID: heightExprID),
                let hv = evaluateExpression(module, hExpr, overrideValues: internalConstants, mutateConstantValue: false)
            else {
                return nil
            }
            hVal = hv.integerValue
        } else {
            hVal = 1
        }
        let dVal: Int64
        if depthExprID != 0 {
            guard let dExpr = module.workgroupSizeExpression(forID: depthExprID),
                let dv = evaluateExpression(module, dExpr, overrideValues: internalConstants, mutateConstantValue: false)
            else {
                return nil
            }
            dVal = dv.integerValue
        } else {
            dVal = 1
        }
        return WGSLWorkgroupSize(width: wVal.integerValue, height: hVal, depth: dVal)
    }
}

// MARK: - WGSLCompiler

/// Native Swift entry points for WGSL static checking and cache management.
public enum WGSLCompiler {
    /// Evicts all cached static-check, prepare, and code-generation entries.
    public static func purgeCaches() {
        var evictedStatic: [([UInt64: CachedStaticCheckEntry], [UInt64: CachedStaticCheckEntry])] = []
        evictedStatic.reserveCapacity(SwiftWGSLCompilerCaches.shardCount)
        var evictedFailed: [([UInt64: CachedFailedCheckEntry], [UInt64: CachedFailedCheckEntry])] = []
        evictedFailed.reserveCapacity(SwiftWGSLCompilerCaches.shardCount)
        for shard in swiftWGSLCompilerCaches.staticShards {
            let (okCleared, failCleared) = shard.lock.withLock { state in
                state.seenFilter.clear()
                return (state.staticChecks.clear(), state.failedStaticChecks.clear())
            }
            let freed = okCleared.freedBytes &+ failCleared.freedBytes
            if freed > 0 {
                _ = swiftWGSLCompilerCaches.adjustRetainedBytes(-freed)
            }
            evictedStatic.append((okCleared.hot, okCleared.cold))
            evictedFailed.append((failCleared.hot, failCleared.cold))
        }
        let (prepCleared, genCleared) = swiftWGSLCompilerCaches.global.withLock { state in
            (state.prepares.clear(), state.generates.clear())
        }
        let globalFreed = prepCleared.freedBytes &+ genCleared.freedBytes
        if globalFreed > 0 {
            _ = swiftWGSLCompilerCaches.adjustRetainedBytes(-globalFreed)
        }
        _ = (evictedStatic, evictedFailed, prepCleared, genCleared)
    }

    /// Parses, type-checks, and validates WGSL shader source.
    public static func staticCheck(
        source: String,
        configuration: WGSLConfiguration,
        cachingEnabled: Bool = true
    ) -> WGSLStaticCheckOutcome {
        let buffer = makeSourceBuffer(latin1Bytes: nil, utf16Bytes: nil, swiftString: source)
        return staticCheck(sourceBuffer: buffer, configuration: configuration, cachingEnabled: cachingEnabled)
    }

    internal static func staticCheck(
        sourceBuffer source: WGSLSourceBuffer,
        configuration config: WGSLConfiguration,
        cachingEnabled requestedCaching: Bool
    ) -> WGSLStaticCheckOutcome {
        #if ENABLE_LIBFUZZER
        let cachingEnabled = false
        #else
        let cachingEnabled = requestedCaching
        #endif

        let canCacheStatic = cachingEnabled && source.count <= 262_144 && config.supportedFeatures.isEmpty
        var shouldCacheStatic = false
        var fastHash: UInt64 = 0
        var shard: StaticCheckCacheShard? = nil

        if canCacheStatic {
            fastHash = hashStaticCheckInput(source: source, config: config)
            let s = swiftWGSLCompilerCaches.shard(for: fastHash)
            shard = s
            let (allowCache, okLookup, failLookup) = s.lock.withLock {
                state -> (
                    Bool,
                    (value: CachedStaticCheckEntry?, evicted: [UInt64: CachedStaticCheckEntry]?, freedBytes: Int),
                    (value: CachedFailedCheckEntry?, evicted: [UInt64: CachedFailedCheckEntry]?, freedBytes: Int)
                ) in
                if !state.seenFilter.checkAndRecord(fastHash) {
                    return (false, (nil, nil, 0), (nil, nil, 0))
                }
                let ok = state.staticChecks.find(fastHash)
                let fail = ok.value == nil ? state.failedStaticChecks.find(fastHash) : (nil, nil, 0)
                return (true, ok, fail)
            }
            let lookupFreed = okLookup.freedBytes &+ failLookup.freedBytes
            if lookupFreed > 0 {
                _ = swiftWGSLCompilerCaches.adjustRetainedBytes(-lookupFreed)
            }
            if let evicted = okLookup.evicted, !evicted.isEmpty { reclaimOffCriticalPath(evicted) }
            if let evictedFail = failLookup.evicted, !evictedFail.isEmpty { reclaimOffCriticalPath(evictedFail) }
            shouldCacheStatic = allowCache

            if let hit = okLookup.value, hit.config == config, sourcesEqual(source, hit.source) {
                return .success(
                    module: WGSLCompiledModule(hit.module.value, cachingEnabled: cachingEnabled),
                    warnings: hit.warnings,
                    entryPoints: hit.entryPoints
                )
            }
            if let hitFail = failLookup.value, hitFail.config == config, sourcesEqual(source, hitFail.source) {
                return .failure(hitFail.failed)
            }
        }

        let module: SwiftWGSLShaderModule
        let warnings: [CompilationMessage]
        switch runStaticCheckPasses(source: source, config: config) {
        case .success(let mod, let warns):
            module = mod
            warnings = warns
        case .failure(let failed):
            if shouldCacheStatic, let s = shard {
                let entryBytes = sourceByteCount(source) + (failed.errors.count + failed.warnings.count) * 128 + 256
                if entryBytes <= maxRetainedCacheBytes {
                    let entry = CachedFailedCheckEntry(source: source, config: config, failed: failed, retainedBytes: entryBytes)
                    let setResult = s.lock.withLock { state in
                        state.failedStaticChecks.set(fastHash, entry)
                    }
                    if let evictedFail = setResult.evicted, !evictedFail.isEmpty {
                        reclaimOffCriticalPath(evictedFail)
                    }
                    if swiftWGSLCompilerCaches.adjustRetainedBytes(setResult.deltaBytes) > maxRetainedCacheBytes {
                        swiftWGSLCompilerCaches.evictToBudgetIfNeeded()
                    }
                }
            }
            return .failure(failed)
        }

        let entryPoints = collectStaticEntryPoints(module)
        module.moduleID = swiftWGSLCompilerCaches.nextID()

        if shouldCacheStatic, let s = shard {
            let entryBytes = module.memoryFootprint()
            if entryBytes <= maxRetainedCacheBytes {
                module.isSharedInCache = true
                let entry = CachedStaticCheckEntry(
                    source: source,
                    config: config,
                    module: CachedModuleRef(value: module),
                    warnings: warnings,
                    entryPoints: entryPoints,
                    retainedBytes: entryBytes
                )
                let setResult = s.lock.withLock { state in
                    state.staticChecks.set(fastHash, entry)
                }
                if let evicted = setResult.evicted, !evicted.isEmpty {
                    reclaimOffCriticalPath(evicted)
                }
                if swiftWGSLCompilerCaches.adjustRetainedBytes(setResult.deltaBytes) > maxRetainedCacheBytes {
                    swiftWGSLCompilerCaches.evictToBudgetIfNeeded()
                }
            }
        }

        return .success(
            module: WGSLCompiledModule(module, cachingEnabled: cachingEnabled),
            warnings: warnings,
            entryPoints: entryPoints
        )
    }
}
