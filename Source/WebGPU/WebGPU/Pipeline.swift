// Copyright (C) 2026 Apple Inc. All rights reserved.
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
// THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
// THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
// PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
// BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
// THE POSSIBILITY OF SUCH DAMAGE.

internal import Foundation
internal import Metal
internal import WebGPU_Internal.CxxBridging
internal import os
internal import wtf

#if WTF_PLATFORM_MAC || WTF_PLATFORM_MACCATALYST
private let pipelineCacheGenerationCapacity = 4096
#else
private let pipelineCacheGenerationCapacity = 128
#endif

private let pipelineLogger = os.Logger(subsystem: "com.apple.WebKit", category: "WebGPU")

private struct SwiftTwoGenCache<Key: Hashable, Value> {
    var hot: [Key: Value] = [:]
    var cold: [Key: Value] = [:]

    mutating func find(_ key: Key) -> (value: Value?, evicted: [Key: Value]?) {
        if let value = hot[key] {
            return (value, nil)
        }
        guard let promoted = cold.removeValue(forKey: key) else {
            return (nil, nil)
        }
        var evicted: [Key: Value]? = nil
        if hot.count >= pipelineCacheGenerationCapacity {
            evicted = cold
            cold = hot
            hot = [:]
        }
        hot[key] = promoted
        return (promoted, evicted)
    }

    mutating func set(_ key: Key, _ value: Value) -> (replaced: Value?, evicted: [Key: Value]?) {
        var replaced = cold.removeValue(forKey: key)
        var evicted: [Key: Value]? = nil
        if hot.count >= pipelineCacheGenerationCapacity && hot[key] == nil {
            evicted = cold
            cold = hot
            hot = [:]
        }
        if let oldHot = hot.updateValue(value, forKey: key) {
            replaced = oldHot
        }
        return (replaced, evicted)
    }

    mutating func clear() -> ([Key: Value], [Key: Value]) {
        let oldHot = hot
        let oldCold = cold
        hot = [:]
        cold = [:]
        return (oldHot, oldCold)
    }
}

private struct SwiftLibraryBucketKey: Hashable {
    let devicePtr: UInt
    let appleGPUFamily: UInt32
    let flags: UInt8
    let mslHash: UInt32
    let mslByteCount: Int
}

private struct SwiftLibraryEntry {
    let mslBytes: ContiguousArray<UInt8>
    let library: any MTLLibrary

    func matches(_ msl: borrowing WTF.String) -> Bool {
        #if compiler(>=6.4)
        return CxxBridging.stringEqualsRawBytes(msl, mslBytes.span)
        #else
        guard CxxBridging.stringRawByteCount(msl) == mslBytes.count else {
            return false
        }
        for i in 0..<mslBytes.count where CxxBridging.stringRawByteAt(msl, i) != mslBytes[i] {
            return false
        }
        return true
        #endif
    }
}

private final class SwiftPreparedMSLKey: NSObject {
    let bytes: ContiguousArray<UInt8>

    init(bytes: ContiguousArray<UInt8>) {
        self.bytes = bytes
    }
}

private struct SwiftComputePSOCacheKey: Hashable {
    let libraryPtr: UInt
    let bindGroupCount: UInt32
    let validationState: UInt32
    let mangledName: Swift.String
}

private struct SwiftComputePSOCacheEntry {
    let library: any MTLLibrary
    let pso: any MTLComputePipelineState
}

private struct SwiftRenderPSOCacheKey: Hashable {
    let vertexLibraryPtr: UInt
    let fragmentLibraryPtr: UInt
    let vertexMangledName: Swift.String
    let fragmentMangledName: Swift.String
    let depthFormat: UInt16
    let stencilFormat: UInt16
    let rasterSampleCount: UInt8
    let topologyAndFlags: UInt8
    let words: [UInt64]
}

private struct SwiftRenderPSOCacheEntry {
    let vertexLibrary: any MTLLibrary
    let fragmentLibrary: (any MTLLibrary)?
    let vertexFunction: any MTLFunction
    let fragmentFunction: (any MTLFunction)?
    let pso: any MTLRenderPipelineState
}

// All accesses to SwiftMetalPipelineCachesStorage are serialized by metalPipelineCaches().lock in Pipeline.mm.
private final class SwiftMetalPipelineCachesStorage: @unchecked Sendable {
    var libraries = SwiftTwoGenCache<SwiftLibraryBucketKey, [SwiftLibraryEntry]>()
    var computePSOs = SwiftTwoGenCache<SwiftComputePSOCacheKey, SwiftComputePSOCacheEntry>()
    var renderPSOs = SwiftTwoGenCache<SwiftRenderPSOCacheKey, SwiftRenderPSOCacheEntry>()
    var pendingEvictedObjects: [AnyObject] = []

    func recordEvictedLibraries(_ evicted: [SwiftLibraryBucketKey: [SwiftLibraryEntry]]?) {
        guard let evicted else { return }
        for bucket in evicted.values {
            for entry in bucket {
                pendingEvictedObjects.append(entry.library)
            }
        }
    }

    func recordEvictedComputePSOEntry(_ entry: SwiftComputePSOCacheEntry) {
        pendingEvictedObjects.append(entry.library)
        pendingEvictedObjects.append(entry.pso)
    }

    func recordEvictedComputePSOs(_ evicted: [SwiftComputePSOCacheKey: SwiftComputePSOCacheEntry]?) {
        guard let evicted else { return }
        for entry in evicted.values {
            recordEvictedComputePSOEntry(entry)
        }
    }

    func recordEvictedRenderPSOEntry(_ entry: SwiftRenderPSOCacheEntry) {
        pendingEvictedObjects.append(entry.vertexLibrary)
        if let fragmentLibrary = entry.fragmentLibrary {
            pendingEvictedObjects.append(fragmentLibrary)
        }
        pendingEvictedObjects.append(entry.vertexFunction)
        if let fragmentFunction = entry.fragmentFunction {
            pendingEvictedObjects.append(fragmentFunction)
        }
        pendingEvictedObjects.append(entry.pso)
    }

    func recordEvictedRenderPSOs(_ evicted: [SwiftRenderPSOCacheKey: SwiftRenderPSOCacheEntry]?) {
        guard let evicted else { return }
        for entry in evicted.values {
            recordEvictedRenderPSOEntry(entry)
        }
    }

    func takePendingEvictedObjects() -> NSArray? {
        guard !pendingEvictedObjects.isEmpty else { return nil }
        let evictedArray = NSArray(array: pendingEvictedObjects)
        pendingEvictedObjects.removeAll(keepingCapacity: false)
        return evictedArray
    }
}

private let swiftMetalPipelineCaches = SwiftMetalPipelineCachesStorage()

private let swiftDeferredCompilationEnabled: Bool = {
    !UserDefaults.standard.bool(forKey: "WebKitWebGPUDisableDeferredCompilation")
}()

@_expose(Cxx)
func pipelineDeferredCompilationEnabled() -> Bool {
    swiftDeferredCompilationEnabled
}

private func copyMSLBytes(_ msl: borrowing WTF.String, byteCount: Int) -> ContiguousArray<UInt8> {
    var copied = ContiguousArray<UInt8>(repeating: 0, count: byteCount)
    #if compiler(>=6.4)
    var dst = copied.mutableSpan
    CxxBridging.copyStringRawBytes(msl, &dst)
    #else
    for i in 0..<byteCount {
        copied[i] = CxxBridging.stringRawByteAt(msl, i)
    }
    #endif
    return copied
}

@_expose(Cxx)
func pipelinePrepareMSLKey(_ msl: borrowing WTF.String) -> NSObject? {
    let mslByteCount = CxxBridging.stringRawByteCount(msl)
    guard mslByteCount > 0 else { return nil }
    return SwiftPreparedMSLKey(bytes: copyMSLBytes(msl, byteCount: mslByteCount))
}

@_expose(Cxx)
func pipelineTakeEvictedMetalObjects() -> NSArray? {
    swiftMetalPipelineCaches.takePendingEvictedObjects()
}

@_expose(Cxx)
func pipelineLookupCachedLibrary(
    devicePtr: UInt,
    appleGPUFamily: UInt32,
    flags: UInt8,
    mslHash: UInt32,
    msl: WTF.String
) -> (any MTLLibrary)? {
    let mslByteCount = CxxBridging.stringRawByteCount(msl)
    guard mslByteCount > 0 else { return nil }
    let key = SwiftLibraryBucketKey(
        devicePtr: devicePtr,
        appleGPUFamily: appleGPUFamily,
        flags: flags,
        mslHash: mslHash,
        mslByteCount: mslByteCount
    )
    let caches = swiftMetalPipelineCaches
    let result = caches.libraries.find(key)
    caches.recordEvictedLibraries(result.evicted)
    if let bucket = result.value {
        for entry in bucket where entry.matches(msl) {
            return entry.library
        }
    }
    return nil
}

@_expose(Cxx)
func pipelineCacheCompiledLibrary(
    devicePtr: UInt,
    appleGPUFamily: UInt32,
    flags: UInt8,
    mslHash: UInt32,
    preparedMSL: NSObject?,
    library: any MTLLibrary
) -> NSArray? {
    guard let prepared = preparedMSL as? SwiftPreparedMSLKey, !prepared.bytes.isEmpty else {
        return nil
    }
    let copiedBytes = prepared.bytes
    let key = SwiftLibraryBucketKey(
        devicePtr: devicePtr,
        appleGPUFamily: appleGPUFamily,
        flags: flags,
        mslHash: mslHash,
        mslByteCount: copiedBytes.count
    )
    let newEntry = SwiftLibraryEntry(mslBytes: copiedBytes, library: library)
    let caches = swiftMetalPipelineCaches
    var bucket = caches.libraries.hot[key] ?? caches.libraries.cold.removeValue(forKey: key) ?? []
    var replaced = false
    for idx in bucket.indices where bucket[idx].mslBytes == copiedBytes {
        caches.pendingEvictedObjects.append(bucket[idx].library)
        bucket[idx] = newEntry
        replaced = true
        break
    }
    if !replaced {
        bucket.append(newEntry)
    }
    let (_, evicted) = caches.libraries.set(key, bucket)
    caches.recordEvictedLibraries(evicted)
    return caches.takePendingEvictedObjects()
}

@_expose(Cxx)
func pipelineLookupCachedComputePSO(
    libraryPtr: UInt,
    bindGroupCount: UInt32,
    validationState: UInt32,
    mangledName: NSString
) -> (any MTLComputePipelineState)? {
    let key = SwiftComputePSOCacheKey(
        libraryPtr: libraryPtr,
        bindGroupCount: bindGroupCount,
        validationState: validationState,
        mangledName: mangledName as Swift.String
    )
    let caches = swiftMetalPipelineCaches
    let result = caches.computePSOs.find(key)
    caches.recordEvictedComputePSOs(result.evicted)
    return result.value?.pso
}

@_expose(Cxx)
func pipelineCacheComputePSO(
    libraryPtr: UInt,
    bindGroupCount: UInt32,
    validationState: UInt32,
    mangledName: NSString,
    library: any MTLLibrary,
    pso: any MTLComputePipelineState
) -> NSArray? {
    let key = SwiftComputePSOCacheKey(
        libraryPtr: libraryPtr,
        bindGroupCount: bindGroupCount,
        validationState: validationState,
        mangledName: mangledName as Swift.String
    )
    let entry = SwiftComputePSOCacheEntry(library: library, pso: pso)
    let caches = swiftMetalPipelineCaches
    let (replaced, evicted) = caches.computePSOs.set(key, entry)
    if let replaced {
        caches.recordEvictedComputePSOEntry(replaced)
    }
    caches.recordEvictedComputePSOs(evicted)
    return caches.takePendingEvictedObjects()
}

private func copySignatureWords(_ signatureWords: borrowing CxxBridging.UInt64Vector) -> [UInt64] {
    let count = CxxBridging.uint64VectorCount(signatureWords)
    guard count > 0 else { return [] }
    var result: [UInt64] = []
    result.reserveCapacity(count)
    for i in 0..<count {
        result.append(CxxBridging.uint64VectorAt(signatureWords, i))
    }
    return result
}

@_expose(Cxx)
func pipelineLookupCachedRenderPSO(
    vertexLibraryPtr: UInt,
    fragmentLibraryPtr: UInt,
    vertexMangledName: NSString,
    fragmentMangledName: NSString,
    depthFormat: UInt16,
    stencilFormat: UInt16,
    rasterSampleCount: UInt8,
    topologyAndFlags: UInt8,
    signatureWords: borrowing CxxBridging.UInt64Vector
) -> NSArray? {
    let words = copySignatureWords(signatureWords)
    let key = SwiftRenderPSOCacheKey(
        vertexLibraryPtr: vertexLibraryPtr,
        fragmentLibraryPtr: fragmentLibraryPtr,
        vertexMangledName: vertexMangledName as Swift.String,
        fragmentMangledName: fragmentMangledName as Swift.String,
        depthFormat: depthFormat,
        stencilFormat: stencilFormat,
        rasterSampleCount: rasterSampleCount,
        topologyAndFlags: topologyAndFlags,
        words: words
    )
    let caches = swiftMetalPipelineCaches
    let result = caches.renderPSOs.find(key)
    caches.recordEvictedRenderPSOs(result.evicted)
    guard let entry = result.value else { return nil }
    if let fragmentFunction = entry.fragmentFunction {
        return [entry.vertexFunction, entry.pso, fragmentFunction] as NSArray
    }
    return [entry.vertexFunction, entry.pso] as NSArray
}

@_expose(Cxx)
func pipelineCacheRenderPSO(
    vertexLibraryPtr: UInt,
    fragmentLibraryPtr: UInt,
    vertexMangledName: NSString,
    fragmentMangledName: NSString,
    depthFormat: UInt16,
    stencilFormat: UInt16,
    rasterSampleCount: UInt8,
    topologyAndFlags: UInt8,
    signatureWords: borrowing CxxBridging.UInt64Vector,
    vertexLibrary: any MTLLibrary,
    fragmentLibrary: (any MTLLibrary)?,
    vertexFunction: any MTLFunction,
    fragmentFunction: (any MTLFunction)?,
    pso: any MTLRenderPipelineState
) -> NSArray? {
    let words = copySignatureWords(signatureWords)
    let key = SwiftRenderPSOCacheKey(
        vertexLibraryPtr: vertexLibraryPtr,
        fragmentLibraryPtr: fragmentLibraryPtr,
        vertexMangledName: vertexMangledName as Swift.String,
        fragmentMangledName: fragmentMangledName as Swift.String,
        depthFormat: depthFormat,
        stencilFormat: stencilFormat,
        rasterSampleCount: rasterSampleCount,
        topologyAndFlags: topologyAndFlags,
        words: words
    )
    let entry = SwiftRenderPSOCacheEntry(
        vertexLibrary: vertexLibrary,
        fragmentLibrary: fragmentLibrary,
        vertexFunction: vertexFunction,
        fragmentFunction: fragmentFunction,
        pso: pso
    )
    let caches = swiftMetalPipelineCaches
    let (replaced, evicted) = caches.renderPSOs.set(key, entry)
    if let replaced {
        caches.recordEvictedRenderPSOEntry(replaced)
    }
    caches.recordEvictedRenderPSOs(evicted)
    return caches.takePendingEvictedObjects()
}

@_expose(Cxx)
func pipelinePurgeMetalCaches() -> NSArray? {
    let caches = swiftMetalPipelineCaches
    let (hotRender, coldRender) = caches.renderPSOs.clear()
    let (hotCompute, coldCompute) = caches.computePSOs.clear()
    let (hotLibraries, coldLibraries) = caches.libraries.clear()
    caches.recordEvictedRenderPSOs(hotRender)
    caches.recordEvictedRenderPSOs(coldRender)
    caches.recordEvictedComputePSOs(hotCompute)
    caches.recordEvictedComputePSOs(coldCompute)
    caches.recordEvictedLibraries(hotLibraries)
    caches.recordEvictedLibraries(coldLibraries)
    return caches.takePendingEvictedObjects()
}

@_expose(Cxx)
func pipelineCreateFunction(
    _ library: any MTLLibrary,
    functionName: NSString,
    label: NSString?
) -> (any MTLFunction)? {
    let descriptor = MTLFunctionDescriptor()
    descriptor.name = functionName as Swift.String
    do {
        let function = try library.makeFunction(descriptor: descriptor)
        if let label {
            function.label = label as Swift.String
        }
        return function
    } catch {
        pipelineLogger.error("Function creation error: \(error, privacy: .public)")
        return nil
    }
}

@_expose(Cxx)
func pipelineValidateBufferBindingRange(
    entryOffset: UInt64,
    entrySize: UInt64,
    dynamicOffset: UInt32,
    mtlBufferLength: UInt64,
    requiredBufferSize: UInt64
) -> NSString? {
    let (totalOffset, overflow) = entryOffset.addingReportingOverflow(UInt64(dynamicOffset))
    if overflow {
        return "resourceOffset(\(entryOffset)) + dynamicOffset(\(dynamicOffset)) overflows uint64_t" as NSString
    }
    if totalOffset > mtlBufferLength || (mtlBufferLength - totalOffset) < requiredBufferSize || requiredBufferSize > entrySize {
        return
            "buffer length(\(mtlBufferLength)) minus offset(\(totalOffset)), (resourceOffset(\(entryOffset)) + dynamicOffset(\(dynamicOffset))), is less than required bufferSize(\(requiredBufferSize))"
            as NSString
    }
    return nil
}

// 0: Boolean, 1: Float, 2: Int, 3: Unsigned, 4: Half
@_expose(Cxx)
func pipelineValidateSpecializationConstant(typeTag: UInt8, value: Double) -> Bool {
    switch typeTag {
    case 0:
        return true
    case 1:
        return !value.isNaN && value >= Double(-Float.greatestFiniteMagnitude) && value <= Double(Float.greatestFiniteMagnitude)
    case 2:
        return !value.isNaN && value >= Double(Int32.min) && value <= Double(Int32.max)
    case 3:
        return !value.isNaN && value >= 0.0 && value <= Double(UInt32.max)
    case 4:
        let halfMax: Double = 65504.0 // 0x1.ffcp15
        return !value.isNaN && value >= -halfMax && value <= halfMax
    default:
        return false
    }
}
