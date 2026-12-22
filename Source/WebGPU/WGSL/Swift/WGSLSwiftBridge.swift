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
internal import WGSLSwiftInterop
internal import wtf

private typealias Interop = WGSLSwiftInterop
private typealias String = Swift.String
private typealias Hasher = Swift.Hasher
private typealias Float16 = Swift.Float16

// Lock-coordinated reference wrapper for cached compiler modules/results shared across threads.
private struct CachedRef<T: AnyObject>: @unchecked Sendable {
    let value: T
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

private final class SwiftPrepareResultBox {
    let prepareID: UInt64
    let preparedModule: SwiftWGSLShaderModule
    let entryPoints: [String: EntryPointInformation]
    let generateLock = Mutex<Void>(())

    init(prepareID: UInt64, preparedModule: SwiftWGSLShaderModule, entryPoints: [String: EntryPointInformation]) {
        self.prepareID = prepareID
        self.preparedModule = preparedModule
        self.entryPoints = entryPoints
    }
}

private let maxRetainedCacheBytes = Int(Interop.maxRetainedCacheBytes())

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
        var delta = 0
        if let removedCold = cold.removeValue(forKey: key) {
            let bytes = removedCold.retainedBytes
            coldBytes &-= bytes
            delta &-= bytes
        }
        if let existingHot = hot[key] {
            let oldBytes = existingHot.retainedBytes
            let newBytes = value.retainedBytes
            hot[key] = value
            hotBytes = hotBytes &- oldBytes &+ newBytes
            delta = delta &- oldBytes &+ newBytes
            return (nil, delta)
        }
        var evicted: [Key: Value]? = nil
        if hot.count >= capacity {
            evicted = cold
            delta &-= coldBytes
            cold = hot
            coldBytes = hotBytes
            hot = [:]
            hotBytes = 0
        }
        let newBytes = value.retainedBytes
        hot[key] = value
        hotBytes &+= newBytes
        delta &+= newBytes
        return (evicted, delta)
    }

    mutating func evictCold() -> (evicted: [Key: Value], freedBytes: Int) {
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

private struct CachedStaticLocItem: Sendable {
    var kind: UInt8
    var location: UInt32
    var primKind: UInt8
    var vecSize: UInt8
    var interp: Interpolation?
}

private struct CachedStaticEntryPoint: Sendable {
    var originalName: String
    var stageRaw: UInt8
    var clipDistancesCount: UInt32
    var builtinFlags: UInt32
    var locations: [CachedStaticLocItem]
}

private struct CachedStaticCheckEntry: CacheSizedValue {
    var source: WGSLSourceBuffer
    var config: WGSLConfiguration
    var module: CachedRef<SwiftWGSLShaderModule>
    var warnings: [CompilationMessage]
    var entryPoints: [CachedStaticEntryPoint]
    let retainedBytes: Int
}

private struct CachedFailedCheckEntry: CacheSizedValue {
    var source: WGSLSourceBuffer
    var config: WGSLConfiguration
    var failed: FailedCheck
    let retainedBytes: Int
}

private struct PrepareCacheEntryKey: Hashable, Sendable {
    var entryPointName: String
    var hasLayout: Bool
    var bindGroupLayouts: [WGSLBindGroupLayout]
}

private struct PrepareCacheKey: Hashable, Sendable {
    var moduleID: UInt64
    var entries: [PrepareCacheEntryKey]
}

private struct CachedUpdatedMinBindingSize: Sendable {
    var layoutIdx: UInt32
    var groupIndex: UInt32
    var entryIndex: UInt32
    var newMinBindingSize: UInt64
}

private struct CachedPrepareEntry: CacheSizedValue {
    var box: CachedRef<SwiftPrepareResultBox>
    var updatedMinBindingSizes: [CachedUpdatedMinBindingSize]
    let retainedBytes: Int
}

private struct CachedScalarConstantKey: Hashable, Sendable {
    var key: String
    var kind: UInt8
    var bits: UInt64
}

private struct GenerateCacheKey: Hashable, Sendable {
    var prepareID: UInt64
    var deviceState: WGSLDeviceState
    var constants: [CachedScalarConstantKey]
}

private struct CachedResolvedConstant: Sendable {
    var key: String
    var kind: UInt8
    var intVal: Int64
    var uintVal: UInt64
    var floatVal: Double
    var halfBits: UInt16
}

private struct CachedGenerateEntry: CacheSizedValue {
    var msl: ContiguousArray<UInt8>
    var resolvedConstants: [CachedResolvedConstant]
    let retainedBytes: Int
}

private struct SeenHashFilter: Sendable {
    // 2-way set-associative 256-entry admission filter per shard (16,384 hashes across 64 shards).
    // Zero heap allocations after init and zero Swift.Hasher overhead.
    static let setCount = 128
    static let setMask = setCount - 1
    var way0 = ContiguousArray<UInt64>(repeating: 0, count: setCount)
    var way1 = ContiguousArray<UInt64>(repeating: 0, count: setCount)

    @inline(__always)
    mutating func checkAndRecord(_ hash: UInt64) -> Bool {
        let h = hash == 0 ? 1 : hash
        let idx = Int(truncatingIfNeeded: h &>> 6) & Self.setMask
        if way0[idx] == h || way1[idx] == h {
            return true
        }
        way1[idx] = way0[idx]
        way0[idx] = h
        return false
    }

    mutating func clear() {
        var i = 0
        while i < Self.setCount {
            way0[i] = 0
            way1[i] = 0
            i &+= 1
        }
    }
}

private struct StaticCheckShardState: Sendable {
    var seenFilter = SeenHashFilter()
    var staticChecks = WGSLTwoGenCache<UInt64, CachedStaticCheckEntry>(capacity: 16)
    var failedStaticChecks = WGSLTwoGenCache<UInt64, CachedFailedCheckEntry>(capacity: 32)
}

private struct GlobalCacheState: Sendable {
    var prepares = WGSLTwoGenCache<PrepareCacheKey, CachedPrepareEntry>(capacity: 512)
    var generates = WGSLTwoGenCache<GenerateCacheKey, CachedGenerateEntry>(capacity: 512)
}

private final class StaticCheckCacheShard: Sendable {
    let lock = Mutex<StaticCheckShardState>(StaticCheckShardState())
}

private final class SwiftWGSLCompilerCaches: Sendable {
    static let shardCount = 64
    static let shardMask = shardCount - 1

    let nextIDCounter = Atomic<UInt64>(1)
    let totalRetainedBytes = Atomic<Int>(0)
    let evictionInProgress = Atomic<Bool>(false)
    let evictionCursor = Atomic<UInt64>(0)
    let global = Mutex<GlobalCacheState>(GlobalCacheState())
    let staticShards: [StaticCheckCacheShard] = (0..<shardCount)
        .map { _ in
            StaticCheckCacheShard()
        }

    @inline(__always)
    func shard(for hash: UInt64) -> StaticCheckCacheShard {
        staticShards[Int(truncatingIfNeeded: hash) & Self.shardMask]
    }

    @inline(__always)
    func nextID() -> UInt64 {
        let id = nextIDCounter.wrappingAdd(1, ordering: .relaxed).oldValue
        return id == 0 ? nextIDCounter.wrappingAdd(1, ordering: .relaxed).oldValue : id
    }

    @inline(__always)
    func adjustRetainedBytes(_ delta: Int) -> Int {
        if delta == 0 {
            return totalRetainedBytes.load(ordering: .relaxed)
        }
        return totalRetainedBytes.wrappingAdd(delta, ordering: .relaxed).newValue
    }

    func evictToBudgetIfNeeded() {
        if totalRetainedBytes.load(ordering: .relaxed) <= maxRetainedCacheBytes {
            return
        }
        if !evictionInProgress.compareExchange(expected: false, desired: true, ordering: .acquiringAndReleasing).exchanged {
            return
        }
        defer { evictionInProgress.store(false, ordering: .releasing) }

        let targetBytes = (maxRetainedCacheBytes / 4) * 3
        let startShard = Int(truncatingIfNeeded: evictionCursor.wrappingAdd(1, ordering: .relaxed).oldValue) & Self.shardMask

        // Pass 1: evict cold generations first so hot working sets remain cached.
        let (coldGen, coldPrep, globalColdFreed) = global.withLock { state in
            let g = state.generates.evictCold()
            let p = state.prepares.evictCold()
            return (g.evicted, p.evicted, g.freedBytes &+ p.freedBytes)
        }
        if globalColdFreed > 0 {
            _ = adjustRetainedBytes(-globalColdFreed)
        }
        if !coldGen.isEmpty { reclaimOffCriticalPath(coldGen) }
        if !coldPrep.isEmpty { reclaimOffCriticalPath(coldPrep) }
        if totalRetainedBytes.load(ordering: .relaxed) <= targetBytes {
            return
        }

        for offset in 0..<Self.shardCount {
            let shard = staticShards[(startShard &+ offset) & Self.shardMask]
            let (coldOk, coldFail, freed) = shard.lock.withLock { state in
                let ok = state.staticChecks.evictCold()
                let fail = state.failedStaticChecks.evictCold()
                return (ok.evicted, fail.evicted, ok.freedBytes &+ fail.freedBytes)
            }
            if freed > 0 {
                _ = adjustRetainedBytes(-freed)
            }
            if !coldOk.isEmpty { reclaimOffCriticalPath(coldOk) }
            if !coldFail.isEmpty { reclaimOffCriticalPath(coldFail) }
            if totalRetainedBytes.load(ordering: .relaxed) <= targetBytes {
                return
            }
        }

        // Pass 2: if still above budget, clear generates, prepares, and static shards until within budget.
        if totalRetainedBytes.load(ordering: .relaxed) > maxRetainedCacheBytes {
            let genCleared = global.withLock { state in
                state.generates.clear()
            }
            if genCleared.freedBytes > 0 { _ = adjustRetainedBytes(-genCleared.freedBytes) }
            if !genCleared.hot.isEmpty || !genCleared.cold.isEmpty {
                reclaimOffCriticalPath((genCleared.hot, genCleared.cold))
            }
            if totalRetainedBytes.load(ordering: .relaxed) <= targetBytes {
                return
            }

            let prepCleared = global.withLock { state in
                state.prepares.clear()
            }
            if prepCleared.freedBytes > 0 { _ = adjustRetainedBytes(-prepCleared.freedBytes) }
            if !prepCleared.hot.isEmpty || !prepCleared.cold.isEmpty {
                reclaimOffCriticalPath((prepCleared.hot, prepCleared.cold))
            }
            if totalRetainedBytes.load(ordering: .relaxed) <= targetBytes {
                return
            }

            for offset in 0..<Self.shardCount {
                let shard = staticShards[(startShard &+ offset) & Self.shardMask]
                let (okCleared, failCleared) = shard.lock.withLock { state in
                    (state.staticChecks.clear(), state.failedStaticChecks.clear())
                }
                let freed = okCleared.freedBytes &+ failCleared.freedBytes
                if freed > 0 { _ = adjustRetainedBytes(-freed) }
                if !okCleared.hot.isEmpty || !okCleared.cold.isEmpty {
                    reclaimOffCriticalPath((okCleared.hot, okCleared.cold))
                }
                if !failCleared.hot.isEmpty || !failCleared.cold.isEmpty {
                    reclaimOffCriticalPath((failCleared.hot, failCleared.cold))
                }
                if totalRetainedBytes.load(ordering: .relaxed) <= targetBytes {
                    return
                }
            }
        }
    }
}

private func sourceByteCount(_ source: WGSLSourceBuffer) -> Int {
    switch source {
    case .latin1(let arr): arr.count
    case .utf16(let arr): arr.count * 2
    }
}

private let swiftWGSLCompilerCaches = SwiftWGSLCompilerCaches()

// MARK: - Safe String & Buffer Interop Helpers

@inline(__always)
private func makeWTFString(_ string: String) -> WTF.String {
    WTF.String(string)
}

@inline(__always)
private func makeWTFString(utf8: ContiguousArray<UInt8>) -> WTF.String {
    #if compiler(>=6.4)
    return WTF.String(utf8.span)
    #else
    return WTF.String(String(decoding: utf8, as: UTF8.self))
    #endif
}

@inline(__always)
private func makeSwiftString(_ string: borrowing WTF.String) -> String {
    let copied = copy string
    do {
        if let decoded = try Swift.String(strict: copied) {
            return decoded
        }
        return ""
    } catch {
        switch makeSourceBuffer(string) {
        case .latin1(let units):
            return String(units.map { Character(UnicodeScalar($0)) })
        case .utf16(let units):
            return String(decoding: units, as: UTF16.self)
        }
    }
}

private func makeSourceBuffer(_ string: borrowing WTF.String) -> WGSLSourceBuffer {
    let length = Interop.stringLength(string)
    if Interop.stringIs8Bit(string) {
        if length == 0 { return .latin1([]) }
        var codeUnits = ContiguousArray<UInt8>(repeating: 0, count: length)
        #if compiler(>=6.4)
        var dst = codeUnits.mutableSpan
        Interop.copyLatin1CodeUnits(string, &dst)
        #else
        var k = 0
        while k < length {
            codeUnits[k] = Interop.stringLatin1CodeUnitAt(string, k)
            k &+= 1
        }
        #endif
        return .latin1(codeUnits)
    }
    if length == 0 { return .utf16([]) }
    var codeUnits = ContiguousArray<UInt16>(repeating: 0, count: length)
    #if compiler(>=6.4)
    var dst = codeUnits.mutableSpan
    Interop.copyUTF16CodeUnits(string, &dst)
    #else
    var k = 0
    while k < length {
        codeUnits[k] = Interop.stringUTF16CodeUnitAt(string, k)
        k &+= 1
    }
    #endif
    return .utf16(codeUnits)
}

@inline(__always)
private func sourceMatches(_ sourceString: borrowing WTF.String, _ buffer: WGSLSourceBuffer) -> Bool {
    #if compiler(>=6.4)
    switch buffer {
    case .latin1(let arr):
        return Interop.stringEqualsLatin1(sourceString, arr.span)
    case .utf16(let arr):
        return Interop.stringEqualsUTF16(sourceString, arr.span)
    }
    #else
    switch buffer {
    case .latin1(let arr):
        guard Interop.stringIs8Bit(sourceString), Interop.stringLength(sourceString) == arr.count else {
            return false
        }
        for i in 0..<arr.count where Interop.stringLatin1CodeUnitAt(sourceString, i) != arr[i] {
            return false
        }
        return true
    case .utf16(let arr):
        guard !Interop.stringIs8Bit(sourceString), Interop.stringLength(sourceString) == arr.count else {
            return false
        }
        for i in 0..<arr.count where Interop.stringUTF16CodeUnitAt(sourceString, i) != arr[i] {
            return false
        }
        return true
    }
    #endif
}

private func makeInteropDiagnostic(_ message: CompilationMessage) -> Interop.Diagnostic {
    var d = Interop.Diagnostic()
    d.message = makeWTFString(message.message)
    d.line = message.span.line
    d.lineOffset = message.span.lineOffset
    d.offset = message.span.offset
    d.length = message.span.length
    return d
}

private func populateStaticCheckOutput(
    warnings: [CompilationMessage],
    entryPoints: [CachedStaticEntryPoint],
    output: inout Interop.StaticCheckOutput
) {
    for warn in warnings {
        Interop.appendDiagnostic(&output.warnings, makeInteropDiagnostic(warn))
    }
    for ep in entryPoints {
        var cxxEP = Interop.StaticEntryPoint()
        cxxEP.originalName = makeWTFString(ep.originalName)
        cxxEP.stage = ep.stageRaw
        cxxEP.clipDistancesCount = ep.clipDistancesCount
        cxxEP.builtinFlags = ep.builtinFlags
        for item in ep.locations {
            var cxxLoc = Interop.StaticLocation()
            cxxLoc.kind = item.kind
            cxxLoc.location = item.location
            cxxLoc.primitiveKind = item.primKind
            cxxLoc.vectorSize = item.vecSize
            if let interp = item.interp {
                cxxLoc.hasInterpolation = true
                cxxLoc.interpType = interp.type.rawValue
                cxxLoc.interpSampling = interp.sampling.rawValue
            }
            Interop.appendStaticLocation(&cxxEP.locations, cxxLoc)
        }
        Interop.appendStaticEntryPoint(&output.entryPoints, cxxEP)
    }
}

private func encodeOpt(_ v: UInt32?) -> UInt32 { v ?? UInt32.max }
private func decodeOpt(_ v: UInt32) -> UInt32? { v == UInt32.max ? nil : v }

private func populatePrepareOutput(
    entryPoints: [String: EntryPointInformation],
    updatedMinBindingSizes: [CachedUpdatedMinBindingSize],
    output: inout Interop.PrepareOutput
) {
    for upd in updatedMinBindingSizes {
        var cxxUpd = Interop.PrepareMinBindingSizeUpdate()
        cxxUpd.layoutIndex = upd.layoutIdx
        cxxUpd.groupIndex = upd.groupIndex
        cxxUpd.entryIndex = upd.entryIndex
        cxxUpd.newMinBindingSize = upd.newMinBindingSize
        Interop.appendPrepareMinBindingSizeUpdate(&output.minBindingSizeUpdates, cxxUpd)
    }
    for (_, info) in entryPoints {
        var cxxInfo = Interop.PrepareEntryPointInfo()
        cxxInfo.originalName = makeWTFString(info.originalName)
        cxxInfo.mangledName = makeWTFString(info.mangledName)
        switch info.typedEntryPoint {
        case .vertex(let inv):
            cxxInfo.stage = ShaderStage.vertex.rawValue
            cxxInfo.invariantIsPresent = inv
        case .fragment:
            cxxInfo.stage = ShaderStage.fragment.rawValue
        case .compute(let w, let h, let d):
            cxxInfo.stage = ShaderStage.compute.rawValue
            cxxInfo.wgWidthExprId = w
            cxxInfo.wgHeightExprId = h
            cxxInfo.wgDepthExprId = d
        }
        cxxInfo.sizeForWorkgroupVariables = info.sizeForWorkgroupVariables
        cxxInfo.bindingCount = info.bindingCount
        cxxInfo.requiredImmediateSlots = info.requiredImmediateSlots
        cxxInfo.immediateSize = info.immediateSize
        cxxInfo.usesInvariant = info.usesInvariant
        cxxInfo.usesWorkgroupIndex = info.usesWorkgroupIndex
        cxxInfo.usesGlobalInvocationIndex = info.usesGlobalInvocationIndex
        cxxInfo.hasDefaultLayout = info.defaultLayout != nil

        for (specKey, specInfo) in info.specializationConstants {
            var cxxSpec = Interop.PrepareSpecConstant()
            cxxSpec.key = makeWTFString(specKey)
            cxxSpec.mangledName = makeWTFString(specInfo.mangledName)
            cxxSpec.type = specInfo.type.rawValue
            Interop.appendPrepareSpecConstant(&cxxInfo.specConstants, cxxSpec)
        }

        if let defaultLayout = info.defaultLayout {
            for bgl in defaultLayout.bindGroupLayouts {
                var cxxGroup = Interop.PrepareLayoutGroup()
                cxxGroup.group = bgl.group
                for entry in bgl.entries {
                    var cxxEntry = Interop.PrepareLayoutEntry()
                    cxxEntry.binding = entry.binding
                    cxxEntry.webBinding = entry.webBinding
                    cxxEntry.visibility = entry.visibility.rawValue
                    cxxEntry.name = makeWTFString(entry.name)
                    switch entry.bindingMember {
                    case .buffer(let b):
                        cxxEntry.bindingKind = 0
                        cxxEntry.bufferType = b.type.rawValue
                        cxxEntry.hasDynamicOffset = b.hasDynamicOffset
                        cxxEntry.minBindingSize = b.minBindingSize
                    case .sampler(let s):
                        cxxEntry.bindingKind = 1
                        cxxEntry.samplerType = s.type.rawValue
                    case .texture(let t):
                        cxxEntry.bindingKind = 2
                        cxxEntry.textureSampleType = t.sampleType.rawValue
                        cxxEntry.viewDimension = t.viewDimension.rawValue
                        cxxEntry.multisampled = t.multisampled
                    case .storageTexture(let st):
                        cxxEntry.bindingKind = 3
                        cxxEntry.storageAccess = st.access.rawValue
                        cxxEntry.texelFormat = st.format.rawValue
                        cxxEntry.viewDimension = st.viewDimension.rawValue
                    case .externalTexture:
                        cxxEntry.bindingKind = 4
                    }
                    cxxEntry.vertexArgBufIdx = encodeOpt(entry.vertexArgumentBufferIndex)
                    cxxEntry.vertexArgBufSizeIdx = encodeOpt(entry.vertexArgumentBufferSizeIndex)
                    cxxEntry.vertexBufDynOff = encodeOpt(entry.vertexBufferDynamicOffset)
                    cxxEntry.fragmentArgBufIdx = encodeOpt(entry.fragmentArgumentBufferIndex)
                    cxxEntry.fragmentArgBufSizeIdx = encodeOpt(entry.fragmentArgumentBufferSizeIndex)
                    cxxEntry.fragmentBufDynOff = encodeOpt(entry.fragmentBufferDynamicOffset)
                    cxxEntry.computeArgBufIdx = encodeOpt(entry.computeArgumentBufferIndex)
                    cxxEntry.computeArgBufSizeIdx = encodeOpt(entry.computeArgumentBufferSizeIndex)
                    cxxEntry.computeBufDynOff = encodeOpt(entry.computeBufferDynamicOffset)
                    Interop.appendPrepareLayoutEntry(&cxxGroup.entries, cxxEntry)
                }
                Interop.appendPrepareLayoutGroup(&cxxInfo.defaultLayoutGroups, cxxGroup)
            }
        }

        Interop.appendPrepareEntryPointInfo(&output.entryPoints, cxxInfo)
    }
}

private func unpackConstants(_ entries: borrowing Interop.ConstantEntries) -> [String: ConstantValue] {
    let count = Interop.constantEntryCount(entries)
    guard count > 0 else { return [:] }
    var result: [String: ConstantValue] = [:]
    result.reserveCapacity(count)
    for i in 0..<count {
        let entry = Interop.constantEntryAt(entries, i)
        let k = makeSwiftString(entry.key)
        switch entry.kind {
        case 0: result[k] = .bool(entry.intVal != 0)
        case 1: result[k] = .i32(Int32(truncatingIfNeeded: entry.intVal))
        case 2: result[k] = .u32(UInt32(truncatingIfNeeded: entry.uintVal))
        case 3: result[k] = .f32(Float(entry.floatVal))
        case 4: result[k] = .f16(Float16(bitPattern: entry.halfBits))
        case 5: result[k] = .abstractInt(entry.intVal)
        case 6: result[k] = .abstractFloat(entry.floatVal)
        default: break
        }
    }
    return result
}

private func encodeResolvedConstant(key: String, value: ConstantValue) -> CachedResolvedConstant? {
    switch value {
    case .bool(let b):
        return CachedResolvedConstant(key: key, kind: 0, intVal: b ? 1 : 0, uintVal: 0, floatVal: 0, halfBits: 0)
    case .i32(let i):
        return CachedResolvedConstant(key: key, kind: 1, intVal: Int64(i), uintVal: 0, floatVal: 0, halfBits: 0)
    case .u32(let u):
        return CachedResolvedConstant(key: key, kind: 2, intVal: 0, uintVal: UInt64(u), floatVal: 0, halfBits: 0)
    case .f32(let f):
        return CachedResolvedConstant(key: key, kind: 3, intVal: 0, uintVal: 0, floatVal: Double(f), halfBits: 0)
    case .f16(let h):
        return CachedResolvedConstant(key: key, kind: 4, intVal: 0, uintVal: 0, floatVal: Double(h), halfBits: h.bitPattern)
    case .abstractInt(let i):
        return CachedResolvedConstant(key: key, kind: 5, intVal: i, uintVal: 0, floatVal: 0, halfBits: 0)
    case .abstractFloat(let d):
        return CachedResolvedConstant(key: key, kind: 6, intVal: 0, uintVal: 0, floatVal: d, halfBits: 0)
    default:
        return nil
    }
}

private func appendInteropConstant(_ entry: CachedResolvedConstant, to out: inout Interop.ConstantEntries) {
    var cxx = Interop.ConstantEntry()
    cxx.key = makeWTFString(entry.key)
    cxx.kind = entry.kind
    cxx.intVal = entry.intVal
    cxx.uintVal = entry.uintVal
    cxx.floatVal = entry.floatVal
    cxx.halfBits = entry.halfBits
    Interop.appendConstantEntry(&out, cxx)
}

private func makeScalarConstantCacheKeys(_ constants: [String: ConstantValue]) -> [CachedScalarConstantKey]? {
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
        default: return nil
        }
        keys.append(CachedScalarConstantKey(key: k, kind: kind, bits: bits))
    }
    keys.sort { $0.key < $1.key }
    return keys
}

private func encodePrimitiveKindForMetadata(_ p: PrimitiveKind) -> UInt8 {
    switch p {
    case .i32: 0
    case .u32: 1
    case .f16: 2
    case .f32: 3
    case .bool: 4
    default: 3
    }
}

private func extractPrimitiveAndVectorSize(_ type: WGSLType) -> (UInt8, UInt8)? {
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

// MARK: - Compilation Driver

private enum StaticCheckOutcome {
    case success(module: SwiftWGSLShaderModule, warnings: [CompilationMessage])
    case failure(FailedCheck)
}

private func runStaticCheckPasses(
    source: WGSLSourceBuffer,
    config: WGSLConfiguration
) -> StaticCheckOutcome {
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

        func failOut(_ fail: FailedCheck) -> StaticCheckOutcome {
            if module.declarations.count >= 8 {
                reclaimOffCriticalPath(CachedRef(value: module))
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

        // Validate enabled extensions against device configuration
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

        // Pre-register all compute workgroup_size expressions so IDs are stable between checked and cloned modules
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

private func collectStaticEntryPoints(_ module: SwiftWGSLShaderModule) -> [CachedStaticEntryPoint] {
    var cachedEntryPoints: [CachedStaticEntryPoint] = []
    cachedEntryPoints.reserveCapacity(module.callGraph.entrypoints.count)
    for ep in module.callGraph.entrypoints {
        let fn = ep.function
        var clipDistancesCount: UInt32 = 0
        var builtinFlags: UInt32 = 0
        var locItems: [CachedStaticLocItem] = []

        switch ep.stage {
        case .vertex:
            for param in fn.parameters where param.role == .userDefined {
                guard let t = param.typeName.inferredType else { continue }
                if case .structure(let s, _) = t.kind {
                    for member in s.members {
                        guard let loc = member.location, let mt = member.type.inferredType, let (pk, vs) = extractPrimitiveAndVectorSize(mt)
                        else { continue }
                        locItems.append(CachedStaticLocItem(kind: 0, location: loc, primKind: pk, vecSize: vs, interp: nil))
                    }
                } else if let loc = param.location, let (pk, vs) = extractPrimitiveAndVectorSize(t) {
                    locItems.append(CachedStaticLocItem(kind: 0, location: loc, primKind: pk, vecSize: vs, interp: nil))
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
                                CachedStaticLocItem(kind: 1, location: loc, primKind: pk, vecSize: vs, interp: member.interpolation)
                            )
                        }
                    }
                } else if fn.returnTypeBuiltin == nil, let loc = fn.returnTypeLocation,
                    let (pk, vs) = extractPrimitiveAndVectorSize(retType)
                {
                    locItems.append(
                        CachedStaticLocItem(kind: 1, location: loc, primKind: pk, vecSize: vs, interp: fn.returnTypeInterpolation)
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
                                CachedStaticLocItem(kind: 2, location: loc, primKind: pk, vecSize: vs, interp: member.interpolation)
                            )
                        }
                    }
                } else {
                    if let b = param.builtin {
                        recordFragmentInputBuiltin(b)
                    }
                    if let loc = param.location, let (pk, vs) = extractPrimitiveAndVectorSize(t) {
                        locItems.append(
                            CachedStaticLocItem(kind: 2, location: loc, primKind: pk, vecSize: vs, interp: param.interpolation)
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
                            locItems.append(CachedStaticLocItem(kind: 3, location: loc, primKind: pk, vecSize: vs, interp: nil))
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
                            CachedStaticLocItem(kind: 3, location: fn.returnTypeLocation ?? 0, primKind: pk, vecSize: vs, interp: nil)
                        )
                    }
                }
            }

        case .compute:
            break
        }

        cachedEntryPoints.append(
            CachedStaticEntryPoint(
                originalName: ep.originalName,
                stageRaw: ep.stage.rawValue,
                clipDistancesCount: clipDistancesCount,
                builtinFlags: builtinFlags,
                locations: locItems
            )
        )
    }
    return cachedEntryPoints
}

// MARK: - Swift C++ Interop Entry Points

@_expose(Cxx)
func wgslSwiftIsImplemented() -> Bool {
    true
}

@_expose(Cxx)
func wgslSwiftReadUserDefaultBool(_ key: borrowing WTF.String) -> Int8 {
    let keyStr = makeSwiftString(key)
    guard !keyStr.isEmpty, let value = UserDefaults.standard.object(forKey: keyStr) else {
        return -1
    }
    if let number = value as? NSNumber {
        return number.boolValue ? 1 : 0
    }
    if let str = value as? NSString {
        return str.boolValue ? 1 : 0
    }
    return -1
}

@_expose(Cxx)
func wgslSwiftPurgeCaches() {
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

@_expose(Cxx)
final class SwiftWGSLPrepareHandle {
    private let box: SwiftPrepareResultBox

    fileprivate init(_ box: SwiftPrepareResultBox) {
        self.box = box
    }

    @_expose(Cxx)
    func generate(
        _ constantEntries: borrowing WGSLSwiftInterop.ConstantEntries,
        _ appleGPUFamily: UInt32,
        _ shaderValidationEnabled: Bool,
        _ usesInvariant: Bool,
        _ applySampleMask: Bool
    ) -> WGSLSwiftInterop.GenerateOutput {
        var output = Interop.GenerateOutput()
        var constants = unpackConstants(constantEntries)
        let deviceState = WGSLDeviceState(
            appleGPUFamily: appleGPUFamily,
            shaderValidationEnabled: shaderValidationEnabled,
            usesInvariant: usesInvariant,
            applySampleMask: applySampleMask
        )

        let genCacheKey: GenerateCacheKey? =
            if box.prepareID != 0 && box.preparedModule.source.count <= 262_144, let constKeys = makeScalarConstantCacheKeys(constants) {
                GenerateCacheKey(prepareID: box.prepareID, deviceState: deviceState, constants: constKeys)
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
                for item in hit.resolvedConstants {
                    appendInteropConstant(item, to: &output.resolvedConstants)
                }
                output.msl = makeWTFString(utf8: hit.msl)
                output.succeeded = true
                return output
            }
        }

        let targetModule = box.preparedModule
        let needsUndo = !targetModule.overrides.isEmpty || !targetModule.overrideValidations.isEmpty

        let runGenerate = { () -> (error: CompilationMessage?, msl: ContiguousArray<UInt8>, resolved: [CachedResolvedConstant]) in
            if let err = validateOverrides(targetModule, entryPoints: self.box.entryPoints, overrideValues: &constants) {
                return (err, [], [])
            }
            let msl = MetalCodeGenerator.generateUTF8(
                shaderModule: targetModule,
                entryPoints: self.box.entryPoints,
                constantValues: constants,
                deviceState: deviceState
            )
            var resolved: [CachedResolvedConstant] = []
            resolved.reserveCapacity(constants.count)
            for (k, v) in constants {
                if let encoded = encodeResolvedConstant(key: k, value: v) {
                    resolved.append(encoded)
                }
            }
            return (nil, msl, resolved)
        }

        let genOutcome: (error: CompilationMessage?, msl: ContiguousArray<UInt8>, resolved: [CachedResolvedConstant])
        if needsUndo {
            genOutcome = box.generateLock.withLock { _ in
                targetModule.constantValueUndoLog = []
                defer {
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
                return runGenerate()
            }
        } else {
            genOutcome = runGenerate()
        }

        if let err = genOutcome.error {
            output.hasError = true
            output.error = makeInteropDiagnostic(err)
            output.succeeded = false
            return output
        }

        if let genCacheKey {
            let entryBytes = genOutcome.msl.count + genOutcome.resolved.count * 64 + 128
            if entryBytes <= maxRetainedCacheBytes {
                let entry = CachedGenerateEntry(msl: genOutcome.msl, resolvedConstants: genOutcome.resolved, retainedBytes: entryBytes)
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

        for item in genOutcome.resolved {
            appendInteropConstant(item, to: &output.resolvedConstants)
        }
        output.msl = makeWTFString(utf8: genOutcome.msl)
        output.succeeded = true
        return output
    }
}

@_expose(Cxx)
final class SwiftWGSLModuleHandle {
    private let module: SwiftWGSLShaderModule
    private let cachingEnabled: Bool

    fileprivate init(_ module: SwiftWGSLShaderModule, cachingEnabled: Bool) {
        self.module = module
        self.cachingEnabled = cachingEnabled
    }

    @_expose(Cxx)
    func memoryFootprint() -> Int {
        module.memoryFootprint()
    }

    @_expose(Cxx)
    func containsOverride(_ key: borrowing WTF.String) -> Bool {
        module.containsOverride(makeSwiftString(key))
    }

    @_expose(Cxx)
    func prepare(
        _ requests: borrowing WGSLSwiftInterop.PrepareEntryPointRequests,
        _ output: inout WGSLSwiftInterop.PrepareOutput
    ) -> SwiftWGSLPrepareHandle? {
        let baseModule = module
        let entryPointCount = Interop.prepareRequestCount(requests)
        var epNames: [String] = []
        epNames.reserveCapacity(entryPointCount)
        var pipelineLayouts: [String: WGSLPipelineLayout?] = [:]
        var layoutsByIndex: [(index: UInt32, layout: WGSLPipelineLayout)] = []

        for epIdx in 0..<entryPointCount {
            let epName = makeSwiftString(Interop.prepareRequestNameAt(requests, epIdx))
            epNames.append(epName)
            let hasLayout = Interop.prepareRequestHasLayoutAt(requests, epIdx)
            if !hasLayout {
                pipelineLayouts[epName] = .some(nil)
                continue
            }
            let gCount = Interop.prepareRequestGroupCountAt(requests, epIdx)
            var bgls: [WGSLBindGroupLayout] = []
            bgls.reserveCapacity(gCount)
            for gIdx in 0..<gCount {
                let groupNum = Interop.prepareRequestGroupNumberAt(requests, epIdx, gIdx)
                let eCount = Interop.prepareRequestGroupEntryCountAt(requests, epIdx, gIdx)
                var entries: [WGSLBindGroupLayoutEntry] = []
                entries.reserveCapacity(eCount)
                for eIdx in 0..<eCount {
                    let e = Interop.prepareRequestGroupEntryAt(requests, epIdx, gIdx, eIdx)
                    let member: WGSLBindingMember
                    switch e.bindingKind {
                    case 0:
                        member = .buffer(
                            WGSLBufferBindingLayout(
                                type: WGSLBufferBindingType(rawValue: e.bufferType) ?? .uniform,
                                hasDynamicOffset: e.hasDynamicOffset,
                                minBindingSize: e.minBindingSize
                            )
                        )
                    case 1:
                        member = .sampler(
                            WGSLSamplerBindingLayout(
                                type: WGSLSamplerBindingType(rawValue: e.samplerType) ?? .filtering
                            )
                        )
                    case 2:
                        member = .texture(
                            WGSLTextureBindingLayout(
                                sampleType: WGSLTextureSampleType(rawValue: e.textureSampleType) ?? .float,
                                viewDimension: WGSLTextureViewDimension(rawValue: e.viewDimension) ?? .twoDimensional,
                                multisampled: e.multisampled
                            )
                        )
                    case 3:
                        member = .storageTexture(
                            WGSLStorageTextureBindingLayout(
                                access: WGSLStorageTextureAccess(rawValue: e.storageAccess) ?? .writeOnly,
                                format: TexelFormat(rawValue: e.texelFormat) ?? .rgba8unorm,
                                viewDimension: WGSLTextureViewDimension(rawValue: e.viewDimension) ?? .twoDimensional
                            )
                        )
                    default:
                        member = .externalTexture
                    }
                    entries.append(
                        WGSLBindGroupLayoutEntry(
                            binding: e.binding,
                            webBinding: e.webBinding,
                            visibility: ShaderStageSet(rawValue: e.visibility),
                            bindingMember: member,
                            name: "",
                            vertexArgumentBufferIndex: decodeOpt(e.vertexArgBufIdx),
                            vertexArgumentBufferSizeIndex: decodeOpt(e.vertexArgBufSizeIdx),
                            vertexBufferDynamicOffset: decodeOpt(e.vertexBufDynOff),
                            fragmentArgumentBufferIndex: decodeOpt(e.fragmentArgBufIdx),
                            fragmentArgumentBufferSizeIndex: decodeOpt(e.fragmentArgBufSizeIdx),
                            fragmentBufferDynamicOffset: decodeOpt(e.fragmentBufDynOff),
                            computeArgumentBufferIndex: decodeOpt(e.computeArgBufIdx),
                            computeArgumentBufferSizeIndex: decodeOpt(e.computeArgBufSizeIdx),
                            computeBufferDynamicOffset: decodeOpt(e.computeBufDynOff)
                        )
                    )
                }
                bgls.append(WGSLBindGroupLayout(group: groupNum, entries: entries))
            }
            let layout = WGSLPipelineLayout(bindGroupLayouts: bgls)
            pipelineLayouts[epName] = layout
            layoutsByIndex.append((index: UInt32(epIdx), layout: layout))
        }

        var useInPlace = false
        var needsCleanBackup = false
        var cloneSource: SwiftWGSLShaderModule = baseModule
        if !baseModule.isSharedInCache && baseModule.overrides.isEmpty {
            let baseRef = CachedRef(value: baseModule)
            let decision = swiftWGSLCompilerCaches.global.withLock {
                _ -> (useInPlace: Bool, needsBackup: Bool, backup: CachedRef<SwiftWGSLShaderModule>?) in
                let bm = baseRef.value
                if !bm.consumedInPlace {
                    bm.consumedInPlace = true
                    return (true, false, nil)
                }
                if let backup = bm.cleanBackup {
                    return (false, false, CachedRef(value: backup))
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
                    let freshRef = CachedRef(value: fresh)
                    let resolvedBackup = swiftWGSLCompilerCaches.global.withLock { _ -> CachedRef<SwiftWGSLShaderModule> in
                        let bm = baseRef.value
                        if let existing = bm.cleanBackup {
                            return CachedRef(value: existing)
                        }
                        bm.cleanBackup = freshRef.value
                        return freshRef
                    }
                    cloneSource = resolvedBackup.value
                case .failure(let failed):
                    if let err = failed.errors.first {
                        output.hasError = true
                        output.error = makeInteropDiagnostic(err)
                    }
                    return nil
                }
            }
        }

        var prepareCacheKey: PrepareCacheKey? = nil
        if cachingEnabled && !useInPlace && cloneSource.source.count <= 262_144 {
            let cloneModuleID = cloneSource.moduleID
            precondition(cloneModuleID != 0)
            var prepareCacheEntries: [PrepareCacheEntryKey] = []
            prepareCacheEntries.reserveCapacity(entryPointCount)
            for epIdx in 0..<entryPointCount {
                let epName = epNames[epIdx]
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
                populatePrepareOutput(
                    entryPoints: hit.box.value.entryPoints,
                    updatedMinBindingSizes: hit.updatedMinBindingSizes,
                    output: &output
                )
                return SwiftWGSLPrepareHandle(hit.box.value)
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
            output.hasError = true
            output.error = makeInteropDiagnostic(err)
            return nil
        }

        var updatedMinBindingSizes: [CachedUpdatedMinBindingSize] = []
        for (layoutIdx, layout) in layoutsByIndex {
            for upd in layout.updatedMinBindingSizes {
                updatedMinBindingSizes.append(
                    CachedUpdatedMinBindingSize(
                        layoutIdx: layoutIdx,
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
        let box = SwiftPrepareResultBox(prepareID: prepareID, preparedModule: preparedModule, entryPoints: entryPoints)
        if canStoreInPrepareCache, let prepareCacheKey {
            let cachedEntry = CachedPrepareEntry(
                box: CachedRef(value: box),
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

        populatePrepareOutput(entryPoints: entryPoints, updatedMinBindingSizes: updatedMinBindingSizes, output: &output)
        return SwiftWGSLPrepareHandle(box)
    }

    @_expose(Cxx)
    func evaluateWorkgroupSize(
        _ widthExprId: UInt32,
        _ heightExprId: UInt32,
        _ depthExprId: UInt32,
        _ constantEntries: borrowing WGSLSwiftInterop.ConstantEntries
    ) -> WGSLSwiftInterop.WorkgroupSizeOutput {
        var result = Interop.WorkgroupSizeOutput()
        guard let widthExpr = module.workgroupSizeExpression(forID: widthExprId) else {
            return result
        }
        let constants = unpackConstants(constantEntries)
        guard let wVal = evaluateExpression(module, widthExpr, overrideValues: constants, mutateConstantValue: false) else {
            return result
        }
        let hVal: Int64
        if heightExprId != 0 {
            guard let hExpr = module.workgroupSizeExpression(forID: heightExprId),
                let hv = evaluateExpression(module, hExpr, overrideValues: constants, mutateConstantValue: false)
            else {
                return result
            }
            hVal = hv.integerValue
        } else {
            hVal = 1
        }
        let dVal: Int64
        if depthExprId != 0 {
            guard let dExpr = module.workgroupSizeExpression(forID: depthExprId),
                let dv = evaluateExpression(module, dExpr, overrideValues: constants, mutateConstantValue: false)
            else {
                return result
            }
            dVal = dv.integerValue
        } else {
            dVal = 1
        }
        result.succeeded = true
        result.width = wVal.integerValue
        result.height = hVal
        result.depth = dVal
        return result
    }
}

@_expose(Cxx)
func wgslSwiftStaticCheck(
    _ sourceString: borrowing WTF.String,
    _ cxxConfig: borrowing WGSLSwiftInterop.StaticCheckConfig,
    _ output: inout WGSLSwiftInterop.StaticCheckOutput
) -> SwiftWGSLModuleHandle? {
    let featureCount = Interop.stringVectorCount(cxxConfig.features)
    var supportedFeatures: Set<String> = []
    if featureCount > 0 {
        supportedFeatures.reserveCapacity(featureCount)
        for i in 0..<featureCount {
            supportedFeatures.insert(makeSwiftString(Interop.stringVectorAt(cxxConfig.features, i)))
        }
    }

    let config = WGSLConfiguration(
        maxBuffersPlusVertexBuffersForVertexStage: cxxConfig.maxBuffersVertex,
        maxBuffersForFragmentStage: cxxConfig.maxBuffersFragment,
        maxBuffersForComputeStage: cxxConfig.maxBuffersCompute,
        maximumCombinedWorkgroupVariablesSize: cxxConfig.maxWorkgroupStorageSize,
        supportedFeatures: supportedFeatures,
        supportedExtensions: cxxConfig.hasSupportedExtensions
            ? ExtensionSet(rawValue: UInt8(truncatingIfNeeded: cxxConfig.supportedExtensionsMask)) : nil
    )

    #if ENABLE_LIBFUZZER
    let cachingEnabled = false
    #else
    let cachingEnabled = !cxxConfig.disableCaching
    #endif

    let sourceLen = Interop.stringLength(sourceString)
    let canCacheStatic = cachingEnabled && sourceLen <= 262_144 && featureCount == 0
    var shouldCacheStatic = false
    var fastHash: UInt64 = 0
    var shard: StaticCheckCacheShard? = nil
    if canCacheStatic {
        fastHash = Interop.hashStaticCheckInput(
            sourceString,
            cxxConfig.maxBuffersVertex,
            cxxConfig.maxBuffersFragment,
            cxxConfig.maxBuffersCompute,
            cxxConfig.maxWorkgroupStorageSize,
            cxxConfig.hasSupportedExtensions,
            cxxConfig.supportedExtensionsMask,
            featureCount
        )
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
        if let evicted = okLookup.evicted, !evicted.isEmpty {
            reclaimOffCriticalPath(evicted)
        }
        if let evictedFail = failLookup.evicted, !evictedFail.isEmpty {
            reclaimOffCriticalPath(evictedFail)
        }
        shouldCacheStatic = allowCache
        if let hit = okLookup.value, hit.config == config, sourceMatches(sourceString, hit.source) {
            populateStaticCheckOutput(warnings: hit.warnings, entryPoints: hit.entryPoints, output: &output)
            return SwiftWGSLModuleHandle(hit.module.value, cachingEnabled: cachingEnabled)
        }
        if let hitFail = failLookup.value, hitFail.config == config, sourceMatches(sourceString, hitFail.source) {
            for err in hitFail.failed.errors {
                Interop.appendDiagnostic(&output.errors, makeInteropDiagnostic(err))
            }
            for warn in hitFail.failed.warnings {
                Interop.appendDiagnostic(&output.warnings, makeInteropDiagnostic(warn))
            }
            return nil
        }
    }

    let source = makeSourceBuffer(sourceString)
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
        for err in failed.errors {
            Interop.appendDiagnostic(&output.errors, makeInteropDiagnostic(err))
        }
        for warn in failed.warnings {
            Interop.appendDiagnostic(&output.warnings, makeInteropDiagnostic(warn))
        }
        return nil
    }

    let cachedEntryPoints = collectStaticEntryPoints(module)
    module.moduleID = swiftWGSLCompilerCaches.nextID()

    if shouldCacheStatic, let s = shard {
        let entryBytes = module.memoryFootprint()
        if entryBytes <= maxRetainedCacheBytes {
            module.isSharedInCache = true
            let entry = CachedStaticCheckEntry(
                source: source,
                config: config,
                module: CachedRef(value: module),
                warnings: warnings,
                entryPoints: cachedEntryPoints,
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

    populateStaticCheckOutput(warnings: warnings, entryPoints: cachedEntryPoints, output: &output)
    return SwiftWGSLModuleHandle(module, cachingEnabled: cachingEnabled)
}
