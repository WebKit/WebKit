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

// Pure-C (@c) handle boundary for WebGPUSwiftAdapter.mm.
// Zero @objc, zero NSObject, zero C++ interop, and generational UInt64 handles
// (no manual Unmanaged retain/release on WebGPU objects).

internal import Foundation
internal import IOSurface
internal import Metal
internal import QuartzCore
internal import Synchronization

// MARK: - Generational Handle Table

private enum WGPUSwiftHandleEntry: Sendable {
    case bytes([UInt8])
    case ioSurface(SendableMetalRef<IOSurfaceRef>)
    case workItem(@Sendable () -> Void)
    case instance(SwiftWebGPUInstance)
    case adapter(SwiftWebGPUAdapter)
    case device(SwiftWebGPUDevice)
    case queue(SwiftWebGPUQueue)
    case buffer(SwiftWebGPUBuffer)
    case bindGroupLayout(SwiftWebGPUBindGroupLayout)
    case pipelineLayout(SwiftWebGPUPipelineLayout)
    case shaderModule(SwiftWebGPUShaderModule)
    case computePipeline(SwiftWebGPUComputePipeline)
    case renderPipeline(SwiftWebGPURenderPipeline)
    case object(SendableMetalRef<AnyObject>)
}

private final class WGPUSwiftHandleTable: Sendable {
    private struct Slot: Sendable {
        var generation: UInt32 = 1
        var entry: WGPUSwiftHandleEntry?
    }

    private struct State: Sendable {
        var slots: [Slot] = [Slot()] // slot 0 reserved as null
        var freeIndices: [UInt32] = []
    }

    private let lock = Mutex<State>(State())

    func insert(_ entry: WGPUSwiftHandleEntry) -> UInt64 {
        lock.withLock { state in
            let index: UInt32
            if let reused = state.freeIndices.popLast() {
                index = reused
            } else {
                index = UInt32(state.slots.count)
                state.slots.append(Slot())
            }
            let gen = state.slots[Int(index)].generation
            state.slots[Int(index)].entry = entry
            return (UInt64(gen) << 32) | UInt64(index)
        }
    }

    func insertObject(_ obj: AnyObject) -> UInt64 {
        insert(.object(SendableMetalRef(value: obj)))
    }

    func get(_ handle: UInt64) -> WGPUSwiftHandleEntry? {
        guard handle != 0 else { return nil }
        let index = Int(handle & 0xFFFF_FFFF)
        let gen = UInt32(handle >> 32)
        return lock.withLock { state in
            guard index > 0 && index < state.slots.count else { return nil }
            let slot = state.slots[index]
            guard slot.generation == gen else { return nil }
            return slot.entry
        }
    }

    func take(_ handle: UInt64) -> WGPUSwiftHandleEntry? {
        guard handle != 0 else { return nil }
        let index = Int(handle & 0xFFFF_FFFF)
        let gen = UInt32(handle >> 32)
        return lock.withLock { state in
            guard index > 0 && index < state.slots.count else { return nil }
            guard state.slots[index].generation == gen else { return nil }
            let old = state.slots[index].entry
            state.slots[index].entry = nil
            let nextGen = gen &+ 1
            state.slots[index].generation = nextGen == 0 ? 1 : nextGen
            state.freeIndices.append(UInt32(index))
            return old
        }
    }

    func mutateBytes(_ handle: UInt64, _ body: (inout [UInt8]) -> Void) {
        guard handle != 0 else { return }
        let index = Int(handle & 0xFFFF_FFFF)
        let gen = UInt32(handle >> 32)
        lock.withLock { state in
            guard index > 0 && index < state.slots.count, state.slots[index].generation == gen,
                case .bytes(var bytes) = state.slots[index].entry
            else { return }
            state.slots[index].entry = nil // detach so mutation avoids CoW
            body(&bytes)
            state.slots[index].entry = .bytes(bytes)
        }
    }

    func release(_ handle: UInt64) {
        let released = take(handle)
        _ = released
    }

    func bytes(_ handle: UInt64) -> [UInt8]? {
        guard case .bytes(let b) = get(handle) else { return nil }
        return b
    }

    func string(_ handle: UInt64) -> String {
        guard let b = bytes(handle), !b.isEmpty else { return "" }
        return String(decoding: b, as: UTF8.self)
    }

    func ioSurface(_ handle: UInt64) -> IOSurfaceRef? {
        guard case .ioSurface(let s) = get(handle) else { return nil }
        return s.value
    }

    func instance(_ handle: UInt64) -> SwiftWebGPUInstance? {
        guard case .instance(let v) = get(handle) else { return nil }
        return v
    }

    func adapter(_ handle: UInt64) -> SwiftWebGPUAdapter? {
        guard case .adapter(let v) = get(handle) else { return nil }
        return v
    }

    func device(_ handle: UInt64) -> SwiftWebGPUDevice? {
        guard case .device(let v) = get(handle) else { return nil }
        return v
    }

    func queue(_ handle: UInt64) -> SwiftWebGPUQueue? {
        guard case .queue(let v) = get(handle) else { return nil }
        return v
    }

    func buffer(_ handle: UInt64) -> SwiftWebGPUBuffer? {
        guard case .buffer(let v) = get(handle) else { return nil }
        return v
    }

    func bindGroupLayout(_ handle: UInt64) -> SwiftWebGPUBindGroupLayout? {
        guard case .bindGroupLayout(let v) = get(handle) else { return nil }
        return v
    }

    func pipelineLayout(_ handle: UInt64) -> SwiftWebGPUPipelineLayout? {
        guard case .pipelineLayout(let v) = get(handle) else { return nil }
        return v
    }

    func shaderModule(_ handle: UInt64) -> SwiftWebGPUShaderModule? {
        guard case .shaderModule(let v) = get(handle) else { return nil }
        return v
    }

    func computePipeline(_ handle: UInt64) -> SwiftWebGPUComputePipeline? {
        guard case .computePipeline(let v) = get(handle) else { return nil }
        return v
    }

    func renderPipeline(_ handle: UInt64) -> SwiftWebGPURenderPipeline? {
        guard case .renderPipeline(let v) = get(handle) else { return nil }
        return v
    }

    func object<T: AnyObject>(_ handle: UInt64, as _: T.Type) -> T? {
        guard case .object(let ref) = get(handle) else { return nil }
        return ref.value as? T
    }

    func insertString(_ s: String) -> UInt64 {
        insert(.bytes(Array(s.utf8)))
    }
}

private let wgpuHandleTable = WGPUSwiftHandleTable()

// MARK: - Little-Endian Binary Payload Codec

private struct WGPUByteReader {
    let bytes: [UInt8]
    var offset: Int = 0

    mutating func readU8() -> UInt8 {
        guard offset < bytes.count else { return 0 }
        let v = bytes[offset]
        offset &+= 1
        return v
    }

    mutating func readBool() -> Bool { readU8() != 0 }

    mutating func readU16() -> UInt16 {
        guard offset &+ 2 <= bytes.count else { return 0 }
        let v = UInt16(bytes[offset]) | (UInt16(bytes[offset &+ 1]) << 8)
        offset &+= 2
        return v
    }

    mutating func readU32() -> UInt32 {
        guard offset &+ 4 <= bytes.count else { return 0 }
        let v =
            UInt32(bytes[offset])
            | (UInt32(bytes[offset &+ 1]) << 8)
            | (UInt32(bytes[offset &+ 2]) << 16)
            | (UInt32(bytes[offset &+ 3]) << 24)
        offset &+= 4
        return v
    }

    mutating func readI32() -> Int32 { Int32(bitPattern: readU32()) }

    mutating func readU64() -> UInt64 {
        let lo = UInt64(readU32())
        let hi = UInt64(readU32())
        return lo | (hi << 32)
    }

    mutating func readF32() -> Float { Float(bitPattern: readU32()) }
    mutating func readF64() -> Double { Double(bitPattern: readU64()) }

    mutating func readString() -> String {
        let count = Int(readU32())
        guard count > 0, offset &+ count <= bytes.count else { return "" }
        let s = String(decoding: bytes[offset..<(offset &+ count)], as: UTF8.self)
        offset &+= count
        return s
    }

    mutating func readOptionalString() -> String? {
        let present = readBool()
        let s = readString()
        return present ? s : nil
    }

    mutating func readLimits() -> SwiftLimitsValues {
        var l = SwiftLimitsValues()
        l.maxTextureDimension1D = readU32()
        l.maxTextureDimension2D = readU32()
        l.maxTextureDimension3D = readU32()
        l.maxTextureArrayLayers = readU32()
        l.maxBindGroups = readU32()
        l.maxBindGroupsPlusVertexBuffers = readU32()
        l.maxBindingsPerBindGroup = readU32()
        l.maxDynamicUniformBuffersPerPipelineLayout = readU32()
        l.maxDynamicStorageBuffersPerPipelineLayout = readU32()
        l.maxSampledTexturesPerShaderStage = readU32()
        l.maxSamplersPerShaderStage = readU32()
        l.maxStorageBuffersPerShaderStage = readU32()
        l.maxStorageTexturesPerShaderStage = readU32()
        l.maxUniformBuffersPerShaderStage = readU32()
        l.maxUniformBufferBindingSize = readU64()
        l.maxStorageBufferBindingSize = readU64()
        l.minUniformBufferOffsetAlignment = readU32()
        l.minStorageBufferOffsetAlignment = readU32()
        l.maxVertexBuffers = readU32()
        l.maxBufferSize = readU64()
        l.maxVertexAttributes = readU32()
        l.maxVertexBufferArrayStride = readU32()
        l.maxInterStageShaderVariables = readU32()
        l.maxColorAttachments = readU32()
        l.maxColorAttachmentBytesPerSample = readU32()
        l.maxComputeWorkgroupStorageSize = readU32()
        l.maxComputeInvocationsPerWorkgroup = readU32()
        l.maxComputeWorkgroupSizeX = readU32()
        l.maxComputeWorkgroupSizeY = readU32()
        l.maxComputeWorkgroupSizeZ = readU32()
        l.maxComputeWorkgroupsPerDimension = readU32()
        l.maxStorageBuffersInFragmentStage = readU32()
        l.maxStorageTexturesInFragmentStage = readU32()
        l.maxStorageBuffersInVertexStage = readU32()
        l.maxStorageTexturesInVertexStage = readU32()
        l.maxImmediateSize = readU32()
        return l
    }

    mutating func readConstants() -> [SwiftWebGPUConstantEntryDesc] {
        let count = Int(readU32())
        guard count > 0 else { return [] }
        var out: [SwiftWebGPUConstantEntryDesc] = []
        out.reserveCapacity(count)
        for _ in 0..<count {
            let key = readString()
            let val = readF64()
            out.append(SwiftWebGPUConstantEntryDesc(key: key, value: val))
        }
        return out
    }
}

private struct WGPUByteWriter {
    var bytes: [UInt8] = []

    init(capacity: Int = 256) {
        bytes.reserveCapacity(capacity)
    }

    mutating func writeU8(_ v: UInt8) { bytes.append(v) }
    mutating func writeBool(_ v: Bool) { bytes.append(v ? 1 : 0) }

    mutating func writeU32(_ v: UInt32) {
        bytes.append(UInt8(truncatingIfNeeded: v))
        bytes.append(UInt8(truncatingIfNeeded: v >> 8))
        bytes.append(UInt8(truncatingIfNeeded: v >> 16))
        bytes.append(UInt8(truncatingIfNeeded: v >> 24))
    }

    mutating func writeU64(_ v: UInt64) {
        writeU32(UInt32(truncatingIfNeeded: v))
        writeU32(UInt32(truncatingIfNeeded: v >> 32))
    }

    mutating func writeString(_ s: String) {
        let utf8 = Array(s.utf8)
        writeU32(UInt32(utf8.count))
        bytes.append(contentsOf: utf8)
    }

    mutating func writeLimits(_ l: SwiftLimitsValues) {
        writeU32(l.maxTextureDimension1D)
        writeU32(l.maxTextureDimension2D)
        writeU32(l.maxTextureDimension3D)
        writeU32(l.maxTextureArrayLayers)
        writeU32(l.maxBindGroups)
        writeU32(l.maxBindGroupsPlusVertexBuffers)
        writeU32(l.maxBindingsPerBindGroup)
        writeU32(l.maxDynamicUniformBuffersPerPipelineLayout)
        writeU32(l.maxDynamicStorageBuffersPerPipelineLayout)
        writeU32(l.maxSampledTexturesPerShaderStage)
        writeU32(l.maxSamplersPerShaderStage)
        writeU32(l.maxStorageBuffersPerShaderStage)
        writeU32(l.maxStorageTexturesPerShaderStage)
        writeU32(l.maxUniformBuffersPerShaderStage)
        writeU64(l.maxUniformBufferBindingSize)
        writeU64(l.maxStorageBufferBindingSize)
        writeU32(l.minUniformBufferOffsetAlignment)
        writeU32(l.minStorageBufferOffsetAlignment)
        writeU32(l.maxVertexBuffers)
        writeU64(l.maxBufferSize)
        writeU32(l.maxVertexAttributes)
        writeU32(l.maxVertexBufferArrayStride)
        writeU32(l.maxInterStageShaderVariables)
        writeU32(l.maxColorAttachments)
        writeU32(l.maxColorAttachmentBytesPerSample)
        writeU32(l.maxComputeWorkgroupStorageSize)
        writeU32(l.maxComputeInvocationsPerWorkgroup)
        writeU32(l.maxComputeWorkgroupSizeX)
        writeU32(l.maxComputeWorkgroupSizeY)
        writeU32(l.maxComputeWorkgroupSizeZ)
        writeU32(l.maxComputeWorkgroupsPerDimension)
        writeU32(l.maxStorageBuffersInFragmentStage)
        writeU32(l.maxStorageTexturesInFragmentStage)
        writeU32(l.maxStorageBuffersInVertexStage)
        writeU32(l.maxStorageTexturesInVertexStage)
        writeU32(l.maxImmediateSize)
    }
}

private func decodeUInt32Array(from handle: UInt64) -> [UInt32] {
    guard let raw = wgpuHandleTable.bytes(handle), raw.count >= 4 else { return [] }
    let count = raw.count / 4
    var out: [UInt32] = []
    out.reserveCapacity(count)
    for i in 0..<count {
        let b = i &* 4
        out.append(
            UInt32(raw[b])
                | (UInt32(raw[b &+ 1]) << 8)
                | (UInt32(raw[b &+ 2]) << 16)
                | (UInt32(raw[b &+ 3]) << 24)
        )
    }
    return out
}

// MARK: - Zero-Unsafe Register-Chunked Byte Transfer

@c(wgpuSwiftBytesCreate)
internal func wgpuSwiftBytesCreate(_ capacity: UInt64) -> UInt64 {
    var bytes: [UInt8] = []
    if capacity > 0 {
        bytes.reserveCapacity(Int(min(capacity, 64 * 1024 * 1024)))
    }
    return wgpuHandleTable.insert(.bytes(bytes))
}

@c(wgpuSwiftBytesAppend8Words)
internal func wgpuSwiftBytesAppend8Words(
    _ bytesHandle: UInt64,
    _ w0: UInt64,
    _ w1: UInt64,
    _ w2: UInt64,
    _ w3: UInt64,
    _ w4: UInt64,
    _ w5: UInt64,
    _ w6: UInt64,
    _ w7: UInt64,
    _ byteCount: UInt32
) {
    let total = Int(min(byteCount, 64))
    guard total > 0 else { return }
    wgpuHandleTable.mutateBytes(bytesHandle) { bytes in
        var remaining = total
        func appendWord(_ word: UInt64) {
            guard remaining > 0 else { return }
            var v = word
            let n = min(remaining, 8)
            for _ in 0..<n {
                bytes.append(UInt8(truncatingIfNeeded: v))
                v &>>= 8
            }
            remaining &-= n
        }
        appendWord(w0)
        appendWord(w1)
        appendWord(w2)
        appendWord(w3)
        appendWord(w4)
        appendWord(w5)
        appendWord(w6)
        appendWord(w7)
    }
}

@c(wgpuSwiftBytesLength)
internal func wgpuSwiftBytesLength(_ bytesHandle: UInt64) -> UInt64 {
    UInt64(wgpuHandleTable.bytes(bytesHandle)?.count ?? 0)
}

@c(wgpuSwiftBytesReadWord)
internal func wgpuSwiftBytesReadWord(_ bytesHandle: UInt64, _ byteOffset: UInt64) -> UInt64 {
    guard let data = wgpuHandleTable.bytes(bytesHandle) else { return 0 }
    let start = Int(byteOffset)
    guard start >= 0 && start < data.count else { return 0 }
    let count = min(8, data.count - start)
    var word: UInt64 = 0
    for i in 0..<count {
        word |= UInt64(data[start &+ i]) &<< UInt64(i &* 8)
    }
    return word
}

// MARK: - Audited C ABI Pointer Boundary Primitives (3 unique lines total)

@c(wgpuSwiftBoxCocoaObject)
internal func wgpuSwiftBoxCocoaObject(_ kind: UInt8, _ cfOrObjCObject: UnsafeRawPointer) -> UInt64 {
    // Safety: C caller guards non-null and passes a valid unretained Objective-C or toll-free-bridged CF object synchronously.
    let obj = unsafe Unmanaged<AnyObject>.fromOpaque(cfOrObjCObject).takeUnretainedValue()
    switch kind {
    case 0:
        guard let surface = obj as? IOSurface else { return 0 }
        let ref: IOSurfaceRef = surface
        return wgpuHandleTable.insert(.ioSurface(SendableMetalRef(value: ref)))
    case 1:
        let layer = obj as? CAMetalLayer
        let inst = SwiftWebGPUInstance(scheduleWork: nil)
        return wgpuHandleTable.insertObject(inst.createCoreAnimationPresentationContext(layer: layer))
    default:
        return 0
    }
}

@c(wgpuSwiftBufferMappedContents)
internal func wgpuSwiftBufferMappedContents(_ bufferHandle: UInt64) -> UnsafeMutableRawPointer? {
    guard let buf = wgpuHandleTable.buffer(bufferHandle), let mtl = buf.metalBufferForMappedAccess() else { return nil }
    // Safety: Metal shared/managed buffer contents pointer is valid while the buffer stays alive and mapped.
    return unsafe mtl.contents()
}

@c(wgpuSwiftBufferMappedLength)
internal func wgpuSwiftBufferMappedLength(_ bufferHandle: UInt64) -> UInt64 {
    guard let buf = wgpuHandleTable.buffer(bufferHandle), let mtl = buf.metalBufferForMappedAccess() else { return 0 }
    return UInt64(mtl.length)
}

@c(wgpuSwiftBufferMarkInitialized)
internal func wgpuSwiftBufferMarkInitialized(_ bufferHandle: UInt64) {
    wgpuHandleTable.buffer(bufferHandle)?.markInitialized()
}

@c(wgpuSwiftQueueWriteBytes)
internal func wgpuSwiftQueueWriteBytes(
    _ queueHandle: UInt64,
    _ isTexture: Bool,
    _ targetHandle: UInt64,
    _ bufferOffsetOrRequestHandle: UInt64,
    _ data: UnsafePointer<UInt8>?,
    _ length: UInt64
) {
    guard let queue = wgpuHandleTable.queue(queueHandle) else { return }
    // Safety: C caller passes a valid `data` span of `length` bytes synchronously for the duration of this call.
    let sourceSpan = unsafe Span(_unsafeElements: UnsafeBufferPointer(start: data, count: Int(length)))
    if !isTexture {
        guard let buffer = wgpuHandleTable.buffer(targetHandle) else { return }
        queue.writeBuffer(buffer, bufferOffset: bufferOffsetOrRequestHandle, byteCount: sourceSpan.count) { mtlBuf, dstOff in
            mtlBuf.copyFromSpan(sourceSpan, offset: dstOff)
        }
        return
    }
    guard let texture = wgpuHandleTable.object(targetHandle, as: SwiftWebGPUTexture.self),
        let reqBytes = wgpuHandleTable.bytes(bufferOffsetOrRequestHandle)
    else { return }
    var reader = WGPUByteReader(bytes: reqBytes)
    let mipLevel = reader.readU32()
    let originX = reader.readU32()
    let originY = reader.readU32()
    let originZ = reader.readU32()
    let aspectRaw = reader.readU8()
    let dataOffset = reader.readU64()
    let hasBytesPerRow = reader.readBool()
    let bytesPerRow = reader.readU32()
    let hasRowsPerImage = reader.readBool()
    let rowsPerImage = reader.readU32()
    let width = reader.readU32()
    let height = reader.readU32()
    let depthOrArrayLayers = reader.readU32()
    queue.writeTexture(
        texture: texture,
        mipLevel: mipLevel,
        originX: originX,
        originY: originY,
        originZ: originZ,
        aspectRaw: aspectRaw,
        totalLength: sourceSpan.count,
        dataOffset: dataOffset,
        hasBytesPerRow: hasBytesPerRow,
        bytesPerRow: bytesPerRow,
        hasRowsPerImage: hasRowsPerImage,
        rowsPerImage: rowsPerImage,
        width: width,
        height: height,
        depthOrArrayLayers: depthOrArrayLayers
    ) { staging, dstOff, srcOff, count in
        staging.copyFromSpan(sourceSpan, offset: dstOff, sourceOffset: srcOff, byteCount: count)
    }
}

// MARK: - Generic Handle Lifecycle, Validation, Labels, and Work Items

@c(wgpuSwiftReleaseHandle)
internal func wgpuSwiftReleaseHandle(_ handle: UInt64) {
    wgpuHandleTable.release(handle)
}

@c(wgpuSwiftRunWorkItem)
internal func wgpuSwiftRunWorkItem(_ workHandle: UInt64) {
    guard case .workItem(let work) = wgpuHandleTable.take(workHandle) else { return }
    work()
}

@c(wgpuSwiftIsValid)
internal func wgpuSwiftIsValid(_ handle: UInt64) -> Bool {
    switch wgpuHandleTable.get(handle) {
    case .instance(let v): return v.isValid
    case .adapter(let v): return v.isValid
    case .device(let v): return v.isValid
    case .queue(let v): return v.isValid
    case .buffer(let v): return v.isValid
    case .bindGroupLayout(let v): return v.isValid
    case .pipelineLayout(let v): return v.isValid
    case .shaderModule(let v): return v.isValid
    case .computePipeline(let v): return v.isValid
    case .renderPipeline(let v): return v.isValid
    case .object(let ref):
        switch ref.value {
        case let v as SwiftWebGPUTexture: return v.isValid
        case let v as SwiftWebGPUTextureView: return v.isValid
        case let v as SwiftWebGPUExternalTexture: return v.isValid
        case let v as SwiftWebGPUSampler: return v.isValid
        case let v as SwiftWebGPUQuerySet: return v.isValid
        case let v as SwiftWebGPUBindGroup: return v.isValid
        case let v as SwiftWebGPUCommandBuffer: return v.isValid
        case let v as SwiftWebGPUCommandEncoder: return v.isValid
        case let v as SwiftWebGPUComputePassEncoder: return v.isValid
        case let v as SwiftWebGPURenderPassEncoder: return v.isValid
        case let v as SwiftWebGPURenderBundle: return v.isValid
        case let v as SwiftWebGPURenderBundleEncoder: return v.isValid
        case let v as SwiftWebGPUPresentationContext: return v.isValid
        case let v as SwiftWebGPUXRBinding: return v.isValid
        case let v as SwiftWebGPUXRProjectionLayer: return v.isValid
        case let v as SwiftWebGPUXRSubImage: return v.isValid
        case let v as SwiftWebGPUXRView: return v.isValid
        default: return false
        }
    default: return false
    }
}

@c(wgpuSwiftSetLabel)
internal func wgpuSwiftSetLabel(_ handle: UInt64, _ labelBytesHandle: UInt64) {
    let label = wgpuHandleTable.string(labelBytesHandle)
    switch wgpuHandleTable.get(handle) {
    case .instance(let v): v.setLabel(label)
    case .adapter(let v): v.setLabel(label)
    case .device(let v): v.setLabel(label)
    case .queue(let v): v.setLabel(label)
    case .buffer(let v): v.setLabel(label)
    case .bindGroupLayout(let v): v.setLabel(label)
    case .pipelineLayout(let v): v.setLabel(label)
    case .shaderModule(let v): v.setLabel(label)
    case .computePipeline(let v): v.setLabel(label)
    case .renderPipeline(let v): v.setLabel(label)
    case .object(let ref):
        switch ref.value {
        case let v as SwiftWebGPUTexture: v.setLabel(label)
        case let v as SwiftWebGPUTextureView: v.setLabel(label)
        case let v as SwiftWebGPUExternalTexture: v.setLabel(label)
        case let v as SwiftWebGPUSampler: v.setLabel(label)
        case let v as SwiftWebGPUQuerySet: v.setLabel(label)
        case let v as SwiftWebGPUBindGroup: v.setLabel(label)
        case let v as SwiftWebGPUCommandBuffer: v.setLabel(label)
        case let v as SwiftWebGPUCommandEncoder: v.setLabel(label)
        case let v as SwiftWebGPUComputePassEncoder: v.setLabel(label)
        case let v as SwiftWebGPURenderPassEncoder: v.setLabel(label)
        case let v as SwiftWebGPURenderBundle: v.setLabel(label)
        case let v as SwiftWebGPURenderBundleEncoder: v.setLabel(label)
        case let v as SwiftWebGPUPresentationContext: v.setLabel(label)
        case let v as SwiftWebGPUXRBinding: v.setLabel(label)
        case let v as SwiftWebGPUXRProjectionLayer: v.setLabel(label)
        case let v as SwiftWebGPUXRSubImage: v.setLabel(label)
        case let v as SwiftWebGPUXRView: v.setLabel(label)
        default: break
        }
    default: break
    }
}

// MARK: - Instance

@c(wgpuSwiftInstanceCreate)
internal func wgpuSwiftInstanceCreate(
    _ scheduleCtx: UInt64,
    _ scheduleFn: (@convention(c) (UInt64, UInt64) -> Void)?
) -> UInt64 {
    let inst: SwiftWebGPUInstance
    if let scheduleFn {
        inst = SwiftWebGPUInstance { work in
            let workHandle = wgpuHandleTable.insert(.workItem(work))
            scheduleFn(scheduleCtx, workHandle)
        }
    } else {
        inst = SwiftWebGPUInstance(scheduleWork: nil)
    }
    return wgpuHandleTable.insert(.instance(inst))
}

@c(wgpuSwiftInstanceDispatchEvents)
internal func wgpuSwiftInstanceDispatchEvents(_ instanceHandle: UInt64, _ timeoutSeconds: Double) -> UInt8 {
    guard let inst = wgpuHandleTable.instance(instanceHandle) else { return SwiftDispatchEventsResult.failed.rawValue }
    return inst.dispatchEvents(timeoutSeconds: timeoutSeconds)
}

@c(wgpuSwiftInstanceDestroy)
internal func wgpuSwiftInstanceDestroy(_ instanceHandle: UInt64) {
    wgpuHandleTable.instance(instanceHandle)?.destroy()
}

@c(wgpuSwiftInstanceRequestAdapter)
internal func wgpuSwiftInstanceRequestAdapter(
    _ instanceHandle: UInt64,
    _ hasPowerPreference: Bool,
    _ powerPreferenceRaw: UInt8,
    _ forceFallbackAdapter: Bool,
    _ xrCompatible: Bool,
    _ cbCtx: UInt64,
    _ cb: (@convention(c) (UInt64, UInt64) -> Void)?
) {
    guard let cb else { return }
    guard let inst = wgpuHandleTable.instance(instanceHandle) else {
        cb(cbCtx, 0)
        return
    }
    inst.requestAdapter(
        hasPowerPreference: hasPowerPreference,
        powerPreferenceRaw: powerPreferenceRaw,
        forceFallbackAdapter: forceFallbackAdapter,
        xrCompatible: xrCompatible
    ) { adapter in
        let h = adapter.map { wgpuHandleTable.insert(.adapter($0)) } ?? 0
        cb(cbCtx, h)
    }
}

@c(wgpuSwiftInstanceCreatePresentationContext)
internal func wgpuSwiftInstanceCreatePresentationContext(_ instanceHandle: UInt64) -> UInt64 {
    guard let inst = wgpuHandleTable.instance(instanceHandle) else { return 0 }
    return wgpuHandleTable.insertObject(inst.createPresentationContext())
}

// MARK: - Adapter

@c(wgpuSwiftAdapterFeatures)
internal func wgpuSwiftAdapterFeatures(_ adapterHandle: UInt64) -> UInt64 {
    guard let adapter = wgpuHandleTable.adapter(adapterHandle) else { return 0 }
    return wgpuHandleTable.insert(.bytes(adapter.featureRawValues()))
}

@c(wgpuSwiftAdapterLimits)
internal func wgpuSwiftAdapterLimits(_ adapterHandle: UInt64) -> UInt64 {
    guard let adapter = wgpuHandleTable.adapter(adapterHandle) else { return 0 }
    var writer = WGPUByteWriter(capacity: 256)
    writer.writeLimits(adapter.limits())
    return wgpuHandleTable.insert(.bytes(writer.bytes))
}

@c(wgpuSwiftAdapterInfo)
internal func wgpuSwiftAdapterInfo(_ adapterHandle: UInt64) -> UInt64 {
    guard let adapter = wgpuHandleTable.adapter(adapterHandle) else { return 0 }
    let info = adapter.info()
    var writer = WGPUByteWriter(capacity: 128)
    writer.writeString(info.name)
    writer.writeBool(info.isFallbackAdapter)
    writer.writeU32(info.subgroupMinSize)
    writer.writeU32(info.subgroupMaxSize)
    writer.writeBool(info.hasUnifiedMemory)
    return wgpuHandleTable.insert(.bytes(writer.bytes))
}

@c(wgpuSwiftAdapterIsXRCompatible)
internal func wgpuSwiftAdapterIsXRCompatible(_ adapterHandle: UInt64) -> Bool {
    wgpuHandleTable.adapter(adapterHandle)?.isXRCompatible ?? false
}

@c(wgpuSwiftAdapterRequestDevice)
internal func wgpuSwiftAdapterRequestDevice(
    _ adapterHandle: UInt64,
    _ requestBytesHandle: UInt64,
    _ cbCtx: UInt64,
    _ cb: (@convention(c) (UInt64, UInt64, UInt64) -> Void)?
) {
    guard let cb else { return }
    guard let adapter = wgpuHandleTable.adapter(adapterHandle),
        let reqBytes = wgpuHandleTable.bytes(requestBytesHandle)
    else {
        cb(cbCtx, 0, wgpuHandleTable.insertString("Invalid adapter"))
        return
    }
    var reader = WGPUByteReader(bytes: reqBytes)
    let label = reader.readString()
    let featureCount = Int(reader.readU32())
    var features: [UInt8] = []
    features.reserveCapacity(featureCount)
    for _ in 0..<featureCount {
        features.append(reader.readU8())
    }
    let hasLimits = reader.readBool()
    let requiredLimits: SwiftLimitsValues? = hasLimits ? reader.readLimits() : nil

    adapter.requestDevice(label: label, requiredFeatureRaws: features, requiredLimits: requiredLimits) { dev, err in
        if let dev {
            cb(cbCtx, wgpuHandleTable.insert(.device(dev)), 0)
        } else {
            let errHandle = err.map { wgpuHandleTable.insertString($0) } ?? 0
            cb(cbCtx, 0, errHandle)
        }
    }
}

// MARK: - Device

@c(wgpuSwiftDeviceFeatures)
internal func wgpuSwiftDeviceFeatures(_ deviceHandle: UInt64) -> UInt64 {
    guard let dev = wgpuHandleTable.device(deviceHandle) else { return 0 }
    return wgpuHandleTable.insert(.bytes(dev.featureRawValues()))
}

@c(wgpuSwiftDeviceLimits)
internal func wgpuSwiftDeviceLimits(_ deviceHandle: UInt64) -> UInt64 {
    guard let dev = wgpuHandleTable.device(deviceHandle) else { return 0 }
    var writer = WGPUByteWriter(capacity: 256)
    writer.writeLimits(dev.limits())
    return wgpuHandleTable.insert(.bytes(writer.bytes))
}

@c(wgpuSwiftDeviceQueue)
internal func wgpuSwiftDeviceQueue(_ deviceHandle: UInt64) -> UInt64 {
    guard let dev = wgpuHandleTable.device(deviceHandle) else { return 0 }
    return wgpuHandleTable.insert(.queue(dev.queue()))
}

@c(wgpuSwiftDeviceDestroy)
internal func wgpuSwiftDeviceDestroy(_ deviceHandle: UInt64) {
    wgpuHandleTable.device(deviceHandle)?.destroy()
}

@c(wgpuSwiftDeviceCreateBuffer)
internal func wgpuSwiftDeviceCreateBuffer(
    _ deviceHandle: UInt64,
    _ labelBytesHandle: UInt64,
    _ usageRaw: UInt16,
    _ size: UInt64,
    _ mappedAtCreation: Bool
) -> UInt64 {
    guard let dev = wgpuHandleTable.device(deviceHandle) else { return 0 }
    let buf = dev.createBuffer(
        label: wgpuHandleTable.string(labelBytesHandle),
        usageRaw: usageRaw,
        size: size,
        mappedAtCreation: mappedAtCreation
    )
    return wgpuHandleTable.insert(.buffer(buf))
}

@c(wgpuSwiftDeviceCreateTexture)
internal func wgpuSwiftDeviceCreateTexture(_ deviceHandle: UInt64, _ requestBytesHandle: UInt64) -> UInt64 {
    guard let dev = wgpuHandleTable.device(deviceHandle),
        let reqBytes = wgpuHandleTable.bytes(requestBytesHandle)
    else { return 0 }
    var reader = WGPUByteReader(bytes: reqBytes)
    let label = reader.readString()
    let usageRaw = reader.readU8()
    let dimensionRaw = reader.readU8()
    let width = reader.readU32()
    let height = reader.readU32()
    let depthOrArrayLayers = reader.readU32()
    let formatRaw = reader.readU8()
    let mipLevelCount = reader.readU32()
    let sampleCount = reader.readU32()
    let vfCount = Int(reader.readU32())
    var vfs: [UInt8] = []
    vfs.reserveCapacity(vfCount)
    for _ in 0..<vfCount {
        vfs.append(reader.readU8())
    }
    return wgpuHandleTable.insertObject(
        dev.createTexture(
            label: label,
            usageRaw: usageRaw,
            dimensionRaw: dimensionRaw,
            width: width,
            height: height,
            depthOrArrayLayers: depthOrArrayLayers,
            formatRaw: formatRaw,
            mipLevelCount: mipLevelCount,
            sampleCount: sampleCount,
            viewFormatRaws: vfs
        )
    )
}

@c(wgpuSwiftDeviceCreateSampler)
internal func wgpuSwiftDeviceCreateSampler(
    _ deviceHandle: UInt64,
    _ labelBytesHandle: UInt64,
    _ addressModeU: UInt8,
    _ addressModeV: UInt8,
    _ addressModeW: UInt8,
    _ magFilter: UInt8,
    _ minFilter: UInt8,
    _ mipmapFilter: UInt8,
    _ lodMinClamp: Float,
    _ lodMaxClamp: Float,
    _ hasCompare: Bool,
    _ compareRaw: UInt8,
    _ maxAnisotropy: UInt16
) -> UInt64 {
    guard let dev = wgpuHandleTable.device(deviceHandle) else { return 0 }
    return wgpuHandleTable.insertObject(
        dev.createSampler(
            label: wgpuHandleTable.string(labelBytesHandle),
            addressModeURaw: addressModeU,
            addressModeVRaw: addressModeV,
            addressModeWRaw: addressModeW,
            magFilterRaw: magFilter,
            minFilterRaw: minFilter,
            mipmapFilterRaw: mipmapFilter,
            lodMinClamp: lodMinClamp,
            lodMaxClamp: lodMaxClamp,
            hasCompare: hasCompare,
            compareRaw: compareRaw,
            maxAnisotropy: maxAnisotropy
        )
    )
}

@c(wgpuSwiftDeviceImportExternalTexture)
internal func wgpuSwiftDeviceImportExternalTexture(
    _ deviceHandle: UInt64,
    _ labelBytesHandle: UInt64,
    _ ioSurfaceHandle: UInt64,
    _ colorSpaceRaw: UInt8,
    _ visibleWidth: UInt32,
    _ visibleHeight: UInt32,
    _ linearHDRHeadroom: Float
) -> UInt64 {
    guard let dev = wgpuHandleTable.device(deviceHandle) else { return 0 }
    return wgpuHandleTable.insertObject(
        dev.importExternalTexture(
            label: wgpuHandleTable.string(labelBytesHandle),
            ioSurface: wgpuHandleTable.ioSurface(ioSurfaceHandle),
            colorSpaceRaw: colorSpaceRaw,
            visibleWidth: visibleWidth,
            visibleHeight: visibleHeight,
            linearHDRHeadroom: linearHDRHeadroom
        )
    )
}

@c(wgpuSwiftDeviceCreateBindGroupLayout)
internal func wgpuSwiftDeviceCreateBindGroupLayout(_ deviceHandle: UInt64, _ requestBytesHandle: UInt64) -> UInt64 {
    guard let dev = wgpuHandleTable.device(deviceHandle),
        let reqBytes = wgpuHandleTable.bytes(requestBytesHandle)
    else { return 0 }
    var reader = WGPUByteReader(bytes: reqBytes)
    let label = reader.readString()
    let count = Int(reader.readU32())
    var entries: [SwiftWebGPUBindGroupLayoutEntryDesc] = []
    entries.reserveCapacity(count)
    for _ in 0..<count {
        entries.append(
            SwiftWebGPUBindGroupLayoutEntryDesc(
                binding: reader.readU32(),
                visibilityRaw: reader.readU8(),
                bindingKind: reader.readU8(),
                bufferTypeRaw: reader.readU8(),
                hasDynamicOffset: reader.readBool(),
                minBindingSize: reader.readU64(),
                samplerTypeRaw: reader.readU8(),
                textureSampleTypeRaw: reader.readU8(),
                viewDimensionRaw: reader.readU8(),
                multisampled: reader.readBool(),
                storageAccessRaw: reader.readU8(),
                storageFormatRaw: reader.readU8()
            )
        )
    }
    return wgpuHandleTable.insert(.bindGroupLayout(dev.createBindGroupLayout(label: label, entries: entries)))
}

@c(wgpuSwiftDeviceCreatePipelineLayout)
internal func wgpuSwiftDeviceCreatePipelineLayout(_ deviceHandle: UInt64, _ requestBytesHandle: UInt64) -> UInt64 {
    guard let dev = wgpuHandleTable.device(deviceHandle),
        let reqBytes = wgpuHandleTable.bytes(requestBytesHandle)
    else { return 0 }
    var reader = WGPUByteReader(bytes: reqBytes)
    let label = reader.readString()
    let isAutogenerated = reader.readBool()
    let isAutoImmediateSize = reader.readBool()
    let immediateSize = reader.readU32()
    let count = Int(reader.readU32())
    var bgls: [SwiftWebGPUBindGroupLayout] = []
    bgls.reserveCapacity(count)
    for _ in 0..<count {
        if let bgl = wgpuHandleTable.bindGroupLayout(reader.readU64()) {
            bgls.append(bgl)
        }
    }
    return wgpuHandleTable.insert(
        .pipelineLayout(
            dev.createPipelineLayout(
                label: label,
                bindGroupLayouts: bgls,
                isAutogenerated: isAutogenerated,
                isAutoImmediateSize: isAutoImmediateSize,
                immediateSize: immediateSize
            )
        )
    )
}

@c(wgpuSwiftDeviceCreateBindGroup)
internal func wgpuSwiftDeviceCreateBindGroup(_ deviceHandle: UInt64, _ requestBytesHandle: UInt64) -> UInt64 {
    guard let dev = wgpuHandleTable.device(deviceHandle),
        let reqBytes = wgpuHandleTable.bytes(requestBytesHandle)
    else { return 0 }
    var reader = WGPUByteReader(bytes: reqBytes)
    let label = reader.readString()
    guard let layout = wgpuHandleTable.bindGroupLayout(reader.readU64()) else {
        return wgpuHandleTable.insertObject(dev.createInvalidBindGroup())
    }
    let count = Int(reader.readU32())
    var entries: [SwiftWebGPUBindGroupEntryDesc] = []
    entries.reserveCapacity(count)
    for _ in 0..<count {
        let binding = reader.readU32()
        let kind = reader.readU8()
        let resHandle = reader.readU64()
        let bufOffset = reader.readU64()
        let hasBufSize = reader.readBool()
        let bufSize = reader.readU64()
        entries.append(
            SwiftWebGPUBindGroupEntryDesc(
                binding: binding,
                resourceKind: kind,
                buffer: kind == 0 ? wgpuHandleTable.buffer(resHandle) : nil,
                bufferOffset: bufOffset,
                hasBufferSize: hasBufSize,
                bufferSize: bufSize,
                sampler: kind == 1 ? wgpuHandleTable.object(resHandle, as: SwiftWebGPUSampler.self) : nil,
                textureView: kind == 2 ? wgpuHandleTable.object(resHandle, as: SwiftWebGPUTextureView.self) : nil,
                texture: kind == 3 ? wgpuHandleTable.object(resHandle, as: SwiftWebGPUTexture.self) : nil,
                externalTexture: kind == 4 ? wgpuHandleTable.object(resHandle, as: SwiftWebGPUExternalTexture.self) : nil
            )
        )
    }
    return wgpuHandleTable.insertObject(dev.createBindGroup(label: label, layout: layout, entries: entries))
}

@c(wgpuSwiftDeviceCreateShaderModule)
internal func wgpuSwiftDeviceCreateShaderModule(_ deviceHandle: UInt64, _ requestBytesHandle: UInt64) -> UInt64 {
    guard let dev = wgpuHandleTable.device(deviceHandle),
        let reqBytes = wgpuHandleTable.bytes(requestBytesHandle)
    else { return 0 }
    var reader = WGPUByteReader(bytes: reqBytes)
    let label = reader.readString()
    let code = reader.readString()
    let hintCount = Int(reader.readU32())
    var hints: [SwiftWebGPUShaderCompilationHint] = []
    hints.reserveCapacity(hintCount)
    for _ in 0..<hintCount {
        let ep = reader.readString()
        if let layout = wgpuHandleTable.pipelineLayout(reader.readU64()) {
            hints.append(SwiftWebGPUShaderCompilationHint(entryPoint: ep, layout: layout))
        }
    }
    return wgpuHandleTable.insert(.shaderModule(dev.createShaderModule(label: label, code: code, hints: hints)))
}

private struct ParsedComputePipelineRequest {
    let label: String
    let layout: SwiftWebGPUPipelineLayout?
    let module: SwiftWebGPUShaderModule
    let entryPoint: String?
    let constants: [SwiftWebGPUConstantEntryDesc]
}

private func parseComputePipelineRequest(_ reqBytes: [UInt8]) -> ParsedComputePipelineRequest? {
    var reader = WGPUByteReader(bytes: reqBytes)
    let label = reader.readString()
    let layoutHandle = reader.readU64()
    let moduleHandle = reader.readU64()
    guard let module = wgpuHandleTable.shaderModule(moduleHandle) else { return nil }
    let entryPoint = reader.readOptionalString()
    let constants = reader.readConstants()
    return ParsedComputePipelineRequest(
        label: label,
        layout: wgpuHandleTable.pipelineLayout(layoutHandle),
        module: module,
        entryPoint: entryPoint,
        constants: constants
    )
}

@c(wgpuSwiftDeviceCreateComputePipeline)
internal func wgpuSwiftDeviceCreateComputePipeline(_ deviceHandle: UInt64, _ requestBytesHandle: UInt64) -> UInt64 {
    guard let dev = wgpuHandleTable.device(deviceHandle),
        let reqBytes = wgpuHandleTable.bytes(requestBytesHandle),
        let parsed = parseComputePipelineRequest(reqBytes)
    else { return 0 }
    return wgpuHandleTable.insert(
        .computePipeline(
            dev.createComputePipeline(
                label: parsed.label,
                layout: parsed.layout,
                module: parsed.module,
                entryPoint: parsed.entryPoint,
                constants: parsed.constants
            )
        )
    )
}

@c(wgpuSwiftDeviceCreateComputePipelineAsync)
internal func wgpuSwiftDeviceCreateComputePipelineAsync(
    _ deviceHandle: UInt64,
    _ requestBytesHandle: UInt64,
    _ cbCtx: UInt64,
    _ cb: (@convention(c) (UInt64, UInt64, UInt8, UInt64) -> Void)?
) {
    guard let cb else { return }
    guard let dev = wgpuHandleTable.device(deviceHandle),
        let reqBytes = wgpuHandleTable.bytes(requestBytesHandle),
        let parsed = parseComputePipelineRequest(reqBytes)
    else {
        cb(cbCtx, 0, SwiftPipelineErrorReason.internal.rawValue, wgpuHandleTable.insertString("Invalid compute pipeline request"))
        return
    }
    dev.createComputePipelineAsync(
        label: parsed.label,
        layout: parsed.layout,
        module: parsed.module,
        entryPoint: parsed.entryPoint,
        constants: parsed.constants
    ) { pipeline, reasonRaw, errMsg in
        if let pipeline {
            cb(cbCtx, wgpuHandleTable.insert(.computePipeline(pipeline)), reasonRaw, 0)
        } else {
            cb(cbCtx, 0, reasonRaw, errMsg.map { wgpuHandleTable.insertString($0) } ?? 0)
        }
    }
}

private struct ParsedRenderPipelineRequest {
    let label: String
    let layout: SwiftWebGPUPipelineLayout?
    let vertexModule: SwiftWebGPUShaderModule
    let vertexEntryPoint: String?
    let vertexConstants: [SwiftWebGPUConstantEntryDesc]
    let vertexBuffers: [SwiftWebGPUVertexBufferLayoutDesc]
    let topologyRaw: UInt8
    let hasStripIndexFormat: Bool
    let stripIndexFormatRaw: UInt8
    let frontFaceRaw: UInt8
    let cullModeRaw: UInt8
    let unclippedDepth: Bool
    let depthStencil: SwiftWebGPUDepthStencilDesc?
    let sampleCount: UInt32
    let sampleMask: UInt32
    let alphaToCoverageEnabled: Bool
    let fragmentModule: SwiftWebGPUShaderModule?
    let fragmentEntryPoint: String?
    let fragmentConstants: [SwiftWebGPUConstantEntryDesc]
    let colorTargets: [SwiftWebGPUColorTargetDesc]
}

private func parseRenderPipelineRequest(_ reqBytes: [UInt8]) -> ParsedRenderPipelineRequest? {
    var reader = WGPUByteReader(bytes: reqBytes)
    let label = reader.readString()
    let layoutHandle = reader.readU64()
    let vertexModuleHandle = reader.readU64()
    guard let vertexModule = wgpuHandleTable.shaderModule(vertexModuleHandle) else { return nil }
    let vertexEntryPoint = reader.readOptionalString()
    let vertexConstants = reader.readConstants()

    let vbCount = Int(reader.readU32())
    var vertexBuffers: [SwiftWebGPUVertexBufferLayoutDesc] = []
    vertexBuffers.reserveCapacity(vbCount)
    for _ in 0..<vbCount {
        let present = reader.readBool()
        let stride = reader.readU64()
        let stepModeRaw = reader.readU8()
        let attrCount = Int(reader.readU32())
        var attrs: [SwiftWebGPUVertexAttributeDesc] = []
        attrs.reserveCapacity(attrCount)
        for _ in 0..<attrCount {
            attrs.append(
                SwiftWebGPUVertexAttributeDesc(
                    formatRaw: reader.readU8(),
                    offset: reader.readU64(),
                    shaderLocation: reader.readU32()
                )
            )
        }
        vertexBuffers.append(
            SwiftWebGPUVertexBufferLayoutDesc(present: present, arrayStride: stride, stepModeRaw: stepModeRaw, attributes: attrs)
        )
    }

    let topologyRaw = reader.readU8()
    let hasStripIndexFormat = reader.readBool()
    let stripIndexFormatRaw = reader.readU8()
    let frontFaceRaw = reader.readU8()
    let cullModeRaw = reader.readU8()
    let unclippedDepth = reader.readBool()

    let hasDS = reader.readBool()
    let depthStencil: SwiftWebGPUDepthStencilDesc?
    if hasDS {
        depthStencil = SwiftWebGPUDepthStencilDesc(
            formatRaw: reader.readU8(),
            hasDepthWriteEnabled: reader.readBool(),
            depthWriteEnabled: reader.readBool(),
            hasDepthCompare: reader.readBool(),
            depthCompareRaw: reader.readU8(),
            stencilFrontCompareRaw: reader.readU8(),
            stencilFrontFailOpRaw: reader.readU8(),
            stencilFrontDepthFailOpRaw: reader.readU8(),
            stencilFrontPassOpRaw: reader.readU8(),
            stencilBackCompareRaw: reader.readU8(),
            stencilBackFailOpRaw: reader.readU8(),
            stencilBackDepthFailOpRaw: reader.readU8(),
            stencilBackPassOpRaw: reader.readU8(),
            stencilReadMask: reader.readU32(),
            stencilWriteMask: reader.readU32(),
            depthBias: reader.readI32(),
            depthBiasSlopeScale: reader.readF32(),
            depthBiasClamp: reader.readF32()
        )
    } else {
        depthStencil = nil
    }

    let sampleCount = reader.readU32()
    let sampleMask = reader.readU32()
    let alphaToCoverageEnabled = reader.readBool()

    let fragModuleHandle = reader.readU64()
    let fragmentEntryPoint = reader.readOptionalString()
    let fragmentConstants = reader.readConstants()
    let targetCount = Int(reader.readU32())
    var colorTargets: [SwiftWebGPUColorTargetDesc] = []
    colorTargets.reserveCapacity(targetCount)
    for _ in 0..<targetCount {
        colorTargets.append(
            SwiftWebGPUColorTargetDesc(
                present: reader.readBool(),
                formatRaw: reader.readU8(),
                writeMaskRaw: reader.readU8(),
                hasBlend: reader.readBool(),
                colorOpRaw: reader.readU8(),
                colorSrcRaw: reader.readU8(),
                colorDstRaw: reader.readU8(),
                alphaOpRaw: reader.readU8(),
                alphaSrcRaw: reader.readU8(),
                alphaDstRaw: reader.readU8()
            )
        )
    }

    return ParsedRenderPipelineRequest(
        label: label,
        layout: wgpuHandleTable.pipelineLayout(layoutHandle),
        vertexModule: vertexModule,
        vertexEntryPoint: vertexEntryPoint,
        vertexConstants: vertexConstants,
        vertexBuffers: vertexBuffers,
        topologyRaw: topologyRaw,
        hasStripIndexFormat: hasStripIndexFormat,
        stripIndexFormatRaw: stripIndexFormatRaw,
        frontFaceRaw: frontFaceRaw,
        cullModeRaw: cullModeRaw,
        unclippedDepth: unclippedDepth,
        depthStencil: depthStencil,
        sampleCount: sampleCount,
        sampleMask: sampleMask,
        alphaToCoverageEnabled: alphaToCoverageEnabled,
        fragmentModule: wgpuHandleTable.shaderModule(fragModuleHandle),
        fragmentEntryPoint: fragmentEntryPoint,
        fragmentConstants: fragmentConstants,
        colorTargets: colorTargets
    )
}

@c(wgpuSwiftDeviceCreateRenderPipeline)
internal func wgpuSwiftDeviceCreateRenderPipeline(_ deviceHandle: UInt64, _ requestBytesHandle: UInt64) -> UInt64 {
    guard let dev = wgpuHandleTable.device(deviceHandle),
        let reqBytes = wgpuHandleTable.bytes(requestBytesHandle),
        let p = parseRenderPipelineRequest(reqBytes)
    else { return 0 }
    return wgpuHandleTable.insert(
        .renderPipeline(
            dev.createRenderPipeline(
                label: p.label,
                layout: p.layout,
                vertexModule: p.vertexModule,
                vertexEntryPoint: p.vertexEntryPoint,
                vertexConstants: p.vertexConstants,
                vertexBuffers: p.vertexBuffers,
                topologyRaw: p.topologyRaw,
                hasStripIndexFormat: p.hasStripIndexFormat,
                stripIndexFormatRaw: p.stripIndexFormatRaw,
                frontFaceRaw: p.frontFaceRaw,
                cullModeRaw: p.cullModeRaw,
                unclippedDepth: p.unclippedDepth,
                depthStencil: p.depthStencil,
                sampleCount: p.sampleCount,
                sampleMask: p.sampleMask,
                alphaToCoverageEnabled: p.alphaToCoverageEnabled,
                fragmentModule: p.fragmentModule,
                fragmentEntryPoint: p.fragmentEntryPoint,
                fragmentConstants: p.fragmentConstants,
                colorTargets: p.colorTargets
            )
        )
    )
}

@c(wgpuSwiftDeviceCreateRenderPipelineAsync)
internal func wgpuSwiftDeviceCreateRenderPipelineAsync(
    _ deviceHandle: UInt64,
    _ requestBytesHandle: UInt64,
    _ cbCtx: UInt64,
    _ cb: (@convention(c) (UInt64, UInt64, UInt8, UInt64) -> Void)?
) {
    guard let cb else { return }
    guard let dev = wgpuHandleTable.device(deviceHandle),
        let reqBytes = wgpuHandleTable.bytes(requestBytesHandle),
        let p = parseRenderPipelineRequest(reqBytes)
    else {
        cb(cbCtx, 0, SwiftPipelineErrorReason.internal.rawValue, wgpuHandleTable.insertString("Invalid render pipeline request"))
        return
    }
    dev.createRenderPipelineAsync(
        label: p.label,
        layout: p.layout,
        vertexModule: p.vertexModule,
        vertexEntryPoint: p.vertexEntryPoint,
        vertexConstants: p.vertexConstants,
        vertexBuffers: p.vertexBuffers,
        topologyRaw: p.topologyRaw,
        hasStripIndexFormat: p.hasStripIndexFormat,
        stripIndexFormatRaw: p.stripIndexFormatRaw,
        frontFaceRaw: p.frontFaceRaw,
        cullModeRaw: p.cullModeRaw,
        unclippedDepth: p.unclippedDepth,
        depthStencil: p.depthStencil,
        sampleCount: p.sampleCount,
        sampleMask: p.sampleMask,
        alphaToCoverageEnabled: p.alphaToCoverageEnabled,
        fragmentModule: p.fragmentModule,
        fragmentEntryPoint: p.fragmentEntryPoint,
        fragmentConstants: p.fragmentConstants,
        colorTargets: p.colorTargets
    ) { pipeline, reasonRaw, errMsg in
        if let pipeline {
            cb(cbCtx, wgpuHandleTable.insert(.renderPipeline(pipeline)), reasonRaw, 0)
        } else {
            cb(cbCtx, 0, reasonRaw, errMsg.map { wgpuHandleTable.insertString($0) } ?? 0)
        }
    }
}

@c(wgpuSwiftDeviceCreateCommandEncoder)
internal func wgpuSwiftDeviceCreateCommandEncoder(_ deviceHandle: UInt64, _ labelBytesHandle: UInt64) -> UInt64 {
    guard let dev = wgpuHandleTable.device(deviceHandle) else { return 0 }
    return wgpuHandleTable.insertObject(dev.createCommandEncoder(label: wgpuHandleTable.string(labelBytesHandle)))
}

@c(wgpuSwiftDeviceCreateRenderBundleEncoder)
internal func wgpuSwiftDeviceCreateRenderBundleEncoder(_ deviceHandle: UInt64, _ requestBytesHandle: UInt64) -> UInt64 {
    guard let dev = wgpuHandleTable.device(deviceHandle),
        let reqBytes = wgpuHandleTable.bytes(requestBytesHandle)
    else { return 0 }
    var reader = WGPUByteReader(bytes: reqBytes)
    let label = reader.readString()
    let count = Int(reader.readU32())
    var colorFormats: [Int32] = []
    colorFormats.reserveCapacity(count)
    for _ in 0..<count {
        colorFormats.append(reader.readI32())
    }
    let hasDS = reader.readBool()
    let dsRaw = reader.readU8()
    let sampleCount = reader.readU32()
    let depthReadOnly = reader.readBool()
    let stencilReadOnly = reader.readBool()
    return wgpuHandleTable.insertObject(
        dev.createRenderBundleEncoder(
            label: label,
            colorFormatRaws: colorFormats,
            hasDepthStencilFormat: hasDS,
            depthStencilFormatRaw: dsRaw,
            sampleCount: sampleCount,
            depthReadOnly: depthReadOnly,
            stencilReadOnly: stencilReadOnly
        )
    )
}

@c(wgpuSwiftDeviceCreateQuerySet)
internal func wgpuSwiftDeviceCreateQuerySet(
    _ deviceHandle: UInt64,
    _ labelBytesHandle: UInt64,
    _ typeRaw: UInt8,
    _ count: UInt32
) -> UInt64 {
    guard let dev = wgpuHandleTable.device(deviceHandle) else { return 0 }
    return wgpuHandleTable.insertObject(
        dev.createQuerySet(label: wgpuHandleTable.string(labelBytesHandle), typeRaw: typeRaw, count: count)
    )
}

@c(wgpuSwiftDeviceCreateXRBinding)
internal func wgpuSwiftDeviceCreateXRBinding(_ deviceHandle: UInt64) -> UInt64 {
    guard let dev = wgpuHandleTable.device(deviceHandle) else { return 0 }
    return wgpuHandleTable.insertObject(dev.createXRBinding())
}

@c(wgpuSwiftDevicePushErrorScope)
internal func wgpuSwiftDevicePushErrorScope(_ deviceHandle: UInt64, _ filterRaw: UInt8) {
    wgpuHandleTable.device(deviceHandle)?.pushErrorScope(filterRaw: filterRaw)
}

@c(wgpuSwiftDevicePopErrorScope)
internal func wgpuSwiftDevicePopErrorScope(
    _ deviceHandle: UInt64,
    _ cbCtx: UInt64,
    _ cb: (@convention(c) (UInt64, Bool, Bool, UInt8, UInt64) -> Void)?
) {
    guard let cb else { return }
    guard let dev = wgpuHandleTable.device(deviceHandle) else {
        cb(cbCtx, false, false, 0, 0)
        return
    }
    dev.popErrorScope { ok, hasError, typeRaw, msg in
        cb(cbCtx, ok, hasError, typeRaw, hasError ? wgpuHandleTable.insertString(msg) : 0)
    }
}

@c(wgpuSwiftDeviceSetUncapturedErrorCallback)
internal func wgpuSwiftDeviceSetUncapturedErrorCallback(
    _ deviceHandle: UInt64,
    _ cbCtx: UInt64,
    _ cb: (@convention(c) (UInt64, UInt8, UInt64) -> Void)?
) {
    guard let dev = wgpuHandleTable.device(deviceHandle) else { return }
    if let cb {
        dev.setUncapturedErrorCallback { typeRaw, msg in
            cb(cbCtx, typeRaw, wgpuHandleTable.insertString(msg))
        }
    } else {
        dev.setUncapturedErrorCallback(nil)
    }
}

@c(wgpuSwiftDeviceResolveDeviceLost)
internal func wgpuSwiftDeviceResolveDeviceLost(
    _ deviceHandle: UInt64,
    _ cbCtx: UInt64,
    _ cb: (@convention(c) (UInt64, UInt8, UInt64) -> Void)?
) {
    guard let cb else { return }
    guard let dev = wgpuHandleTable.device(deviceHandle) else {
        cb(cbCtx, SwiftDeviceLostReason.destroyed.rawValue, 0)
        return
    }
    dev.resolveDeviceLostPromise { reasonRaw, msg in
        cb(cbCtx, reasonRaw, msg.isEmpty ? 0 : wgpuHandleTable.insertString(msg))
    }
}

@c(wgpuSwiftDeviceIsLost)
internal func wgpuSwiftDeviceIsLost(_ deviceHandle: UInt64) -> Bool {
    wgpuHandleTable.device(deviceHandle)?.isLost() ?? true
}

@c(wgpuSwiftDevicePauseErrorReporting)
internal func wgpuSwiftDevicePauseErrorReporting(_ deviceHandle: UInt64, _ pause: Bool) {
    wgpuHandleTable.device(deviceHandle)?.pauseAllErrorReporting(pause)
}

@c(wgpuSwiftDeviceGenerateValidationError)
internal func wgpuSwiftDeviceGenerateValidationError(_ deviceHandle: UInt64, _ messageBytesHandle: UInt64) {
    wgpuHandleTable.device(deviceHandle)?.generateValidationError(wgpuHandleTable.string(messageBytesHandle))
}

@c(wgpuSwiftDeviceCreateInvalid)
internal func wgpuSwiftDeviceCreateInvalid(_ deviceHandle: UInt64, _ kind: UInt8, _ errorBytesHandle: UInt64) -> UInt64 {
    guard let dev = wgpuHandleTable.device(deviceHandle) else { return 0 }
    switch kind {
    case 0: return wgpuHandleTable.insertObject(dev.createInvalidBindGroup())
    case 1: return wgpuHandleTable.insert(.bindGroupLayout(dev.createInvalidBindGroupLayout()))
    case 2: return wgpuHandleTable.insert(.buffer(dev.createInvalidBuffer()))
    case 3: return wgpuHandleTable.insertObject(dev.createInvalidCommandBuffer())
    case 4: return wgpuHandleTable.insertObject(dev.createInvalidCommandEncoder())
    case 5: return wgpuHandleTable.insert(.computePipeline(dev.createInvalidComputePipeline()))
    case 6: return wgpuHandleTable.insert(.pipelineLayout(dev.createInvalidPipelineLayout()))
    case 7: return wgpuHandleTable.insertObject(dev.createInvalidQuerySet())
    case 8: return wgpuHandleTable.insertObject(dev.createInvalidRenderBundleEncoder(wgpuHandleTable.string(errorBytesHandle)))
    case 9: return wgpuHandleTable.insert(.renderPipeline(dev.createInvalidRenderPipeline()))
    case 10: return wgpuHandleTable.insertObject(dev.createInvalidSampler())
    case 11: return wgpuHandleTable.insert(.shaderModule(dev.createInvalidShaderModule()))
    case 12: return wgpuHandleTable.insertObject(dev.createInvalidTexture())
    default: return 0
    }
}

// MARK: - Queue

@c(wgpuSwiftQueueSubmit)
internal func wgpuSwiftQueueSubmit(_ queueHandle: UInt64, _ commandBufferHandlesBytesHandle: UInt64) {
    guard let queue = wgpuHandleTable.queue(queueHandle) else { return }
    var cbs: [SwiftWebGPUCommandBuffer] = []
    if let raw = wgpuHandleTable.bytes(commandBufferHandlesBytesHandle), !raw.isEmpty {
        var reader = WGPUByteReader(bytes: raw)
        let count = Int(reader.readU32())
        cbs.reserveCapacity(count)
        for _ in 0..<count {
            if let cb = wgpuHandleTable.object(reader.readU64(), as: SwiftWebGPUCommandBuffer.self) {
                cbs.append(cb)
            }
        }
    }
    queue.submit(commandBuffers: cbs)
}

@c(wgpuSwiftQueueOnSubmittedWorkDone)
internal func wgpuSwiftQueueOnSubmittedWorkDone(
    _ queueHandle: UInt64,
    _ cbCtx: UInt64,
    _ cb: (@convention(c) (UInt64, Bool) -> Void)?
) {
    guard let cb else { return }
    guard let queue = wgpuHandleTable.queue(queueHandle) else {
        cb(cbCtx, false)
        return
    }
    queue.onSubmittedWorkDone { success in
        cb(cbCtx, success)
    }
}

@c(wgpuSwiftQueueCopyExternalImageToTexture)
internal func wgpuSwiftQueueCopyExternalImageToTexture(
    _ queueHandle: UInt64,
    _ ioSurfaceHandle: UInt64,
    _ pixelDataBytesHandle: UInt64,
    _ pixelDataBytesPerRow: UInt32,
    _ sourceOriginX: UInt32,
    _ sourceOriginY: UInt32,
    _ flipY: Bool,
    _ destinationTextureHandle: UInt64,
    _ destinationMipLevel: UInt32,
    _ destinationOriginX: UInt32,
    _ destinationOriginY: UInt32,
    _ destinationOriginZ: UInt32,
    _ width: UInt32,
    _ height: UInt32,
    _ depthOrArrayLayers: UInt32
) {
    guard let queue = wgpuHandleTable.queue(queueHandle),
        let dstTex = wgpuHandleTable.object(destinationTextureHandle, as: SwiftWebGPUTexture.self)
    else { return }
    queue.copyExternalImageToTexture(
        ioSurface: wgpuHandleTable.ioSurface(ioSurfaceHandle),
        pixelData: wgpuHandleTable.bytes(pixelDataBytesHandle),
        pixelDataBytesPerRow: pixelDataBytesPerRow,
        sourceOriginX: sourceOriginX,
        sourceOriginY: sourceOriginY,
        flipY: flipY,
        destinationTexture: dstTex,
        destinationMipLevel: destinationMipLevel,
        destinationOriginX: destinationOriginX,
        destinationOriginY: destinationOriginY,
        destinationOriginZ: destinationOriginZ,
        width: width,
        height: height,
        depthOrArrayLayers: depthOrArrayLayers
    )
}

// MARK: - Buffer

@c(wgpuSwiftBufferMapAsync)
internal func wgpuSwiftBufferMapAsync(
    _ bufferHandle: UInt64,
    _ modeRaw: UInt8,
    _ offset: UInt64,
    _ hasSize: Bool,
    _ size: UInt64,
    _ cbCtx: UInt64,
    _ cb: (@convention(c) (UInt64, Bool) -> Void)?
) {
    guard let cb else { return }
    guard let buf = wgpuHandleTable.buffer(bufferHandle) else {
        cb(cbCtx, false)
        return
    }
    buf.mapAsync(modeRaw: modeRaw, offset: offset, hasSize: hasSize, size: size) { success in
        cb(cbCtx, success)
    }
}

@c(wgpuSwiftBufferValidateMappedRange)
internal func wgpuSwiftBufferValidateMappedRange(_ bufferHandle: UInt64, _ offset: UInt64, _ hasSize: Bool, _ size: UInt64) -> UInt64 {
    guard let buf = wgpuHandleTable.buffer(bufferHandle),
        let range = buf.validateAndRegisterMappedRange(offset: offset, hasSize: hasSize, size: size)
    else { return 0 }
    var writer = WGPUByteWriter(capacity: 16)
    writer.writeU64(range.offset)
    writer.writeU64(range.length)
    return wgpuHandleTable.insert(.bytes(writer.bytes))
}

@c(wgpuSwiftBufferUnmap)
internal func wgpuSwiftBufferUnmap(_ bufferHandle: UInt64) {
    wgpuHandleTable.buffer(bufferHandle)?.unmap()
}

@c(wgpuSwiftBufferDestroy)
internal func wgpuSwiftBufferDestroy(_ bufferHandle: UInt64) {
    wgpuHandleTable.buffer(bufferHandle)?.destroy()
}

@c(wgpuSwiftBufferSize)
internal func wgpuSwiftBufferSize(_ bufferHandle: UInt64) -> UInt64 {
    wgpuHandleTable.buffer(bufferHandle)?.size ?? 0
}

@c(wgpuSwiftBufferUsage)
internal func wgpuSwiftBufferUsage(_ bufferHandle: UInt64) -> UInt16 {
    wgpuHandleTable.buffer(bufferHandle)?.usageRaw() ?? 0
}

@c(wgpuSwiftBufferMapState)
internal func wgpuSwiftBufferMapState(_ bufferHandle: UInt64) -> UInt8 {
    wgpuHandleTable.buffer(bufferHandle)?.mapStateRaw() ?? 0
}

// MARK: - Texture, ExternalTexture, QuerySet, BindGroup, ShaderModule, Pipelines

@c(wgpuSwiftTextureCreateView)
internal func wgpuSwiftTextureCreateView(_ textureHandle: UInt64, _ requestBytesHandle: UInt64) -> UInt64 {
    guard let tex = wgpuHandleTable.object(textureHandle, as: SwiftWebGPUTexture.self),
        let reqBytes = wgpuHandleTable.bytes(requestBytesHandle)
    else { return 0 }
    var reader = WGPUByteReader(bytes: reqBytes)
    let hasDesc = reader.readBool()
    let label = reader.readString()
    let hasFormat = reader.readBool()
    let formatRaw = reader.readU8()
    let hasDimension = reader.readBool()
    let dimensionRaw = reader.readU8()
    let baseMipLevel = reader.readU32()
    let hasMipLevelCount = reader.readBool()
    let mipLevelCount = reader.readU32()
    let baseArrayLayer = reader.readU32()
    let hasArrayLayerCount = reader.readBool()
    let arrayLayerCount = reader.readU32()
    let aspectRaw = reader.readU8()
    let usageRaw = reader.readU8()
    let swizzleR = reader.readU8()
    let swizzleG = reader.readU8()
    let swizzleB = reader.readU8()
    let swizzleA = reader.readU8()
    return wgpuHandleTable.insertObject(
        tex.createView(
            hasDescriptor: hasDesc,
            label: label,
            hasFormat: hasFormat,
            formatRaw: formatRaw,
            hasDimension: hasDimension,
            dimensionRaw: dimensionRaw,
            baseMipLevel: baseMipLevel,
            hasMipLevelCount: hasMipLevelCount,
            mipLevelCount: mipLevelCount,
            baseArrayLayer: baseArrayLayer,
            hasArrayLayerCount: hasArrayLayerCount,
            arrayLayerCount: arrayLayerCount,
            aspectRaw: aspectRaw,
            usageRaw: usageRaw,
            swizzleR: swizzleR,
            swizzleG: swizzleG,
            swizzleB: swizzleB,
            swizzleA: swizzleA
        )
    )
}

@c(wgpuSwiftTextureCreateInvalidView)
internal func wgpuSwiftTextureCreateInvalidView(_ textureHandle: UInt64) -> UInt64 {
    guard let tex = wgpuHandleTable.object(textureHandle, as: SwiftWebGPUTexture.self) else { return 0 }
    return wgpuHandleTable.insertObject(tex.createInvalidView())
}

@c(wgpuSwiftTextureDestroy)
internal func wgpuSwiftTextureDestroy(_ textureHandle: UInt64) {
    wgpuHandleTable.object(textureHandle, as: SwiftWebGPUTexture.self)?.destroy()
}

@c(wgpuSwiftTextureUndestroy)
internal func wgpuSwiftTextureUndestroy(_ textureHandle: UInt64) {
    wgpuHandleTable.object(textureHandle, as: SwiftWebGPUTexture.self)?.undestroy()
}

@c(wgpuSwiftTextureWidth)
internal func wgpuSwiftTextureWidth(_ textureHandle: UInt64) -> UInt32 {
    wgpuHandleTable.object(textureHandle, as: SwiftWebGPUTexture.self)?.width ?? 0
}

@c(wgpuSwiftTextureHeight)
internal func wgpuSwiftTextureHeight(_ textureHandle: UInt64) -> UInt32 {
    wgpuHandleTable.object(textureHandle, as: SwiftWebGPUTexture.self)?.height ?? 0
}

@c(wgpuSwiftTextureDepthOrArrayLayers)
internal func wgpuSwiftTextureDepthOrArrayLayers(_ textureHandle: UInt64) -> UInt32 {
    wgpuHandleTable.object(textureHandle, as: SwiftWebGPUTexture.self)?.depthOrArrayLayers ?? 0
}

@c(wgpuSwiftTextureMipLevelCount)
internal func wgpuSwiftTextureMipLevelCount(_ textureHandle: UInt64) -> UInt32 {
    wgpuHandleTable.object(textureHandle, as: SwiftWebGPUTexture.self)?.mipLevelCount ?? 0
}

@c(wgpuSwiftTextureSampleCount)
internal func wgpuSwiftTextureSampleCount(_ textureHandle: UInt64) -> UInt32 {
    wgpuHandleTable.object(textureHandle, as: SwiftWebGPUTexture.self)?.sampleCount ?? 0
}

@c(wgpuSwiftTextureDimension)
internal func wgpuSwiftTextureDimension(_ textureHandle: UInt64) -> UInt8 {
    wgpuHandleTable.object(textureHandle, as: SwiftWebGPUTexture.self)?.dimensionRaw() ?? 0
}

@c(wgpuSwiftTextureHasFormat)
internal func wgpuSwiftTextureHasFormat(_ textureHandle: UInt64) -> Bool {
    wgpuHandleTable.object(textureHandle, as: SwiftWebGPUTexture.self)?.hasFormat() ?? false
}

@c(wgpuSwiftTextureFormat)
internal func wgpuSwiftTextureFormat(_ textureHandle: UInt64) -> UInt8 {
    wgpuHandleTable.object(textureHandle, as: SwiftWebGPUTexture.self)?.formatRaw() ?? 0
}

@c(wgpuSwiftTextureUsage)
internal func wgpuSwiftTextureUsage(_ textureHandle: UInt64) -> UInt8 {
    wgpuHandleTable.object(textureHandle, as: SwiftWebGPUTexture.self)?.usageRaw() ?? 0
}

@c(wgpuSwiftExternalTextureDestroy)
internal func wgpuSwiftExternalTextureDestroy(_ handle: UInt64) {
    wgpuHandleTable.object(handle, as: SwiftWebGPUExternalTexture.self)?.destroy()
}

@c(wgpuSwiftExternalTextureUndestroy)
internal func wgpuSwiftExternalTextureUndestroy(_ handle: UInt64) {
    wgpuHandleTable.object(handle, as: SwiftWebGPUExternalTexture.self)?.undestroy()
}

@c(wgpuSwiftExternalTextureUpdate)
internal func wgpuSwiftExternalTextureUpdate(_ handle: UInt64, _ ioSurfaceHandle: UInt64) {
    wgpuHandleTable.object(handle, as: SwiftWebGPUExternalTexture.self)?.updateExternalTexture(wgpuHandleTable.ioSurface(ioSurfaceHandle))
}

@c(wgpuSwiftQuerySetDestroy)
internal func wgpuSwiftQuerySetDestroy(_ handle: UInt64) {
    wgpuHandleTable.object(handle, as: SwiftWebGPUQuerySet.self)?.destroy()
}

@c(wgpuSwiftQuerySetCount)
internal func wgpuSwiftQuerySetCount(_ handle: UInt64) -> UInt32 {
    wgpuHandleTable.object(handle, as: SwiftWebGPUQuerySet.self)?.count ?? 0
}

@c(wgpuSwiftQuerySetHasType)
internal func wgpuSwiftQuerySetHasType(_ handle: UInt64) -> Bool {
    wgpuHandleTable.object(handle, as: SwiftWebGPUQuerySet.self)?.hasType() ?? false
}

@c(wgpuSwiftQuerySetType)
internal func wgpuSwiftQuerySetType(_ handle: UInt64) -> UInt8 {
    wgpuHandleTable.object(handle, as: SwiftWebGPUQuerySet.self)?.typeRaw() ?? 0
}

@c(wgpuSwiftBindGroupUpdateExternalTextures)
internal func wgpuSwiftBindGroupUpdateExternalTextures(_ bindGroupHandle: UInt64, _ externalTextureHandle: UInt64) -> Bool {
    guard let bg = wgpuHandleTable.object(bindGroupHandle, as: SwiftWebGPUBindGroup.self),
        let ext = wgpuHandleTable.object(externalTextureHandle, as: SwiftWebGPUExternalTexture.self)
    else { return false }
    return bg.updateExternalTextures(ext)
}

@c(wgpuSwiftShaderModuleCompilationInfo)
internal func wgpuSwiftShaderModuleCompilationInfo(
    _ shaderModuleHandle: UInt64,
    _ cbCtx: UInt64,
    _ cb: (@convention(c) (UInt64, UInt64) -> Void)?
) {
    guard let cb else { return }
    guard let mod = wgpuHandleTable.shaderModule(shaderModuleHandle) else {
        cb(cbCtx, 0)
        return
    }
    mod.compilationInfo { messages in
        var writer = WGPUByteWriter(capacity: 256)
        writer.writeU32(UInt32(messages.count))
        for m in messages {
            writer.writeString(m.message)
            writer.writeU8(m.typeRaw)
            writer.writeU64(m.lineNum)
            writer.writeU64(m.linePos)
            writer.writeU64(m.offset)
            writer.writeU64(m.length)
        }
        cb(cbCtx, wgpuHandleTable.insert(.bytes(writer.bytes)))
    }
}

@c(wgpuSwiftComputePipelineGetBindGroupLayout)
internal func wgpuSwiftComputePipelineGetBindGroupLayout(_ pipelineHandle: UInt64, _ index: UInt32) -> UInt64 {
    guard let p = wgpuHandleTable.computePipeline(pipelineHandle) else { return 0 }
    return wgpuHandleTable.insert(.bindGroupLayout(p.getBindGroupLayout(index: index)))
}

@c(wgpuSwiftRenderPipelineGetBindGroupLayout)
internal func wgpuSwiftRenderPipelineGetBindGroupLayout(_ pipelineHandle: UInt64, _ index: UInt32) -> UInt64 {
    guard let p = wgpuHandleTable.renderPipeline(pipelineHandle) else { return 0 }
    return wgpuHandleTable.insert(.bindGroupLayout(p.getBindGroupLayout(index: index)))
}

// MARK: - CommandEncoder

@c(wgpuSwiftCommandEncoderBeginRenderPass)
internal func wgpuSwiftCommandEncoderBeginRenderPass(_ encoderHandle: UInt64, _ requestBytesHandle: UInt64) -> UInt64 {
    guard let enc = wgpuHandleTable.object(encoderHandle, as: SwiftWebGPUCommandEncoder.self),
        let reqBytes = wgpuHandleTable.bytes(requestBytesHandle)
    else { return 0 }
    var reader = WGPUByteReader(bytes: reqBytes)
    let label = reader.readString()
    let colorCount = Int(reader.readU32())
    var colors: [SwiftWebGPURenderPassColorAttachmentDesc] = []
    colors.reserveCapacity(colorCount)
    for _ in 0..<colorCount {
        let present = reader.readBool()
        let viewHandle = reader.readU64()
        let texHandle = reader.readU64()
        let hasDepthSlice = reader.readBool()
        let depthSlice = reader.readU32()
        let resViewHandle = reader.readU64()
        let resTexHandle = reader.readU64()
        let clearR = reader.readF64()
        let clearG = reader.readF64()
        let clearB = reader.readF64()
        let clearA = reader.readF64()
        let loadOpRaw = reader.readU8()
        let storeOpRaw = reader.readU8()
        colors.append(
            SwiftWebGPURenderPassColorAttachmentDesc(
                present: present,
                view: wgpuHandleTable.object(viewHandle, as: SwiftWebGPUTextureView.self),
                texture: wgpuHandleTable.object(texHandle, as: SwiftWebGPUTexture.self),
                hasDepthSlice: hasDepthSlice,
                depthSlice: depthSlice,
                resolveView: wgpuHandleTable.object(resViewHandle, as: SwiftWebGPUTextureView.self),
                resolveTexture: wgpuHandleTable.object(resTexHandle, as: SwiftWebGPUTexture.self),
                clearR: clearR,
                clearG: clearG,
                clearB: clearB,
                clearA: clearA,
                loadOpRaw: loadOpRaw,
                storeOpRaw: storeOpRaw
            )
        )
    }

    let hasDSA = reader.readBool()
    let dsa: SwiftWebGPURenderPassDepthStencilAttachmentDesc?
    if hasDSA {
        let viewHandle = reader.readU64()
        let texHandle = reader.readU64()
        dsa = SwiftWebGPURenderPassDepthStencilAttachmentDesc(
            view: wgpuHandleTable.object(viewHandle, as: SwiftWebGPUTextureView.self),
            texture: wgpuHandleTable.object(texHandle, as: SwiftWebGPUTexture.self),
            depthClearValue: reader.readF32(),
            hasDepthLoadOp: reader.readBool(),
            depthLoadOpRaw: reader.readU8(),
            hasDepthStoreOp: reader.readBool(),
            depthStoreOpRaw: reader.readU8(),
            depthReadOnly: reader.readBool(),
            stencilClearValue: reader.readU32(),
            hasStencilLoadOp: reader.readBool(),
            stencilLoadOpRaw: reader.readU8(),
            hasStencilStoreOp: reader.readBool(),
            stencilStoreOpRaw: reader.readU8(),
            stencilReadOnly: reader.readBool()
        )
    } else {
        dsa = nil
    }

    let oqsHandle = reader.readU64()
    let tqsHandle = reader.readU64()
    let hasBeg = reader.readBool()
    let begIdx = reader.readU32()
    let hasEnd = reader.readBool()
    let endIdx = reader.readU32()
    let maxDrawCount = reader.readU64()

    return wgpuHandleTable.insertObject(
        enc.beginRenderPass(
            label: label,
            colorAttachments: colors,
            depthStencilAttachment: dsa,
            occlusionQuerySet: wgpuHandleTable.object(oqsHandle, as: SwiftWebGPUQuerySet.self),
            timestampQuerySet: wgpuHandleTable.object(tqsHandle, as: SwiftWebGPUQuerySet.self),
            hasBeginningIndex: hasBeg,
            beginningIndex: begIdx,
            hasEndIndex: hasEnd,
            endIndex: endIdx,
            maxDrawCount: maxDrawCount
        )
    )
}

@c(wgpuSwiftCommandEncoderBeginComputePass)
internal func wgpuSwiftCommandEncoderBeginComputePass(
    _ encoderHandle: UInt64,
    _ labelBytesHandle: UInt64,
    _ timestampQuerySetHandle: UInt64,
    _ hasBeginningIndex: Bool,
    _ beginningIndex: UInt32,
    _ hasEndIndex: Bool,
    _ endIndex: UInt32
) -> UInt64 {
    guard let enc = wgpuHandleTable.object(encoderHandle, as: SwiftWebGPUCommandEncoder.self) else { return 0 }
    return wgpuHandleTable.insertObject(
        enc.beginComputePass(
            label: wgpuHandleTable.string(labelBytesHandle),
            timestampQuerySet: wgpuHandleTable.object(timestampQuerySetHandle, as: SwiftWebGPUQuerySet.self),
            hasBeginningIndex: hasBeginningIndex,
            beginningIndex: beginningIndex,
            hasEndIndex: hasEndIndex,
            endIndex: endIndex
        )
    )
}

@c(wgpuSwiftCommandEncoderCopyBufferToBuffer)
internal func wgpuSwiftCommandEncoderCopyBufferToBuffer(
    _ encoderHandle: UInt64,
    _ srcHandle: UInt64,
    _ srcOffset: UInt64,
    _ dstHandle: UInt64,
    _ dstOffset: UInt64,
    _ size: UInt64
) {
    guard let enc = wgpuHandleTable.object(encoderHandle, as: SwiftWebGPUCommandEncoder.self),
        let src = wgpuHandleTable.buffer(srcHandle),
        let dst = wgpuHandleTable.buffer(dstHandle)
    else { return }
    enc.copyBufferToBuffer(source: src, sourceOffset: srcOffset, destination: dst, destinationOffset: dstOffset, size: size)
}

@c(wgpuSwiftCommandEncoderCopyBufferToTexture)
internal func wgpuSwiftCommandEncoderCopyBufferToTexture(
    _ encoderHandle: UInt64,
    _ srcBufferHandle: UInt64,
    _ srcOffset: UInt64,
    _ hasBytesPerRow: Bool,
    _ bytesPerRow: UInt32,
    _ hasRowsPerImage: Bool,
    _ rowsPerImage: UInt32,
    _ dstTextureHandle: UInt64,
    _ mipLevel: UInt32,
    _ originX: UInt32,
    _ originY: UInt32,
    _ originZ: UInt32,
    _ aspectRaw: UInt8,
    _ width: UInt32,
    _ height: UInt32,
    _ depthOrArrayLayers: UInt32
) {
    guard let enc = wgpuHandleTable.object(encoderHandle, as: SwiftWebGPUCommandEncoder.self),
        let src = wgpuHandleTable.buffer(srcBufferHandle),
        let dst = wgpuHandleTable.object(dstTextureHandle, as: SwiftWebGPUTexture.self)
    else { return }
    enc.copyBufferToTexture(
        sourceBuffer: src,
        sourceOffset: srcOffset,
        hasBytesPerRow: hasBytesPerRow,
        bytesPerRow: bytesPerRow,
        hasRowsPerImage: hasRowsPerImage,
        rowsPerImage: rowsPerImage,
        destinationTexture: dst,
        mipLevel: mipLevel,
        originX: originX,
        originY: originY,
        originZ: originZ,
        aspectRaw: aspectRaw,
        width: width,
        height: height,
        depthOrArrayLayers: depthOrArrayLayers
    )
}

@c(wgpuSwiftCommandEncoderCopyTextureToBuffer)
internal func wgpuSwiftCommandEncoderCopyTextureToBuffer(
    _ encoderHandle: UInt64,
    _ srcTextureHandle: UInt64,
    _ mipLevel: UInt32,
    _ originX: UInt32,
    _ originY: UInt32,
    _ originZ: UInt32,
    _ aspectRaw: UInt8,
    _ dstBufferHandle: UInt64,
    _ dstOffset: UInt64,
    _ hasBytesPerRow: Bool,
    _ bytesPerRow: UInt32,
    _ hasRowsPerImage: Bool,
    _ rowsPerImage: UInt32,
    _ width: UInt32,
    _ height: UInt32,
    _ depthOrArrayLayers: UInt32
) {
    guard let enc = wgpuHandleTable.object(encoderHandle, as: SwiftWebGPUCommandEncoder.self),
        let src = wgpuHandleTable.object(srcTextureHandle, as: SwiftWebGPUTexture.self),
        let dst = wgpuHandleTable.buffer(dstBufferHandle)
    else { return }
    enc.copyTextureToBuffer(
        sourceTexture: src,
        mipLevel: mipLevel,
        originX: originX,
        originY: originY,
        originZ: originZ,
        aspectRaw: aspectRaw,
        destinationBuffer: dst,
        destinationOffset: dstOffset,
        hasBytesPerRow: hasBytesPerRow,
        bytesPerRow: bytesPerRow,
        hasRowsPerImage: hasRowsPerImage,
        rowsPerImage: rowsPerImage,
        width: width,
        height: height,
        depthOrArrayLayers: depthOrArrayLayers
    )
}

@c(wgpuSwiftCommandEncoderCopyTextureToTexture)
internal func wgpuSwiftCommandEncoderCopyTextureToTexture(
    _ encoderHandle: UInt64,
    _ srcTextureHandle: UInt64,
    _ srcMipLevel: UInt32,
    _ srcOriginX: UInt32,
    _ srcOriginY: UInt32,
    _ srcOriginZ: UInt32,
    _ dstTextureHandle: UInt64,
    _ dstMipLevel: UInt32,
    _ dstOriginX: UInt32,
    _ dstOriginY: UInt32,
    _ dstOriginZ: UInt32,
    _ width: UInt32,
    _ height: UInt32,
    _ depthOrArrayLayers: UInt32
) {
    guard let enc = wgpuHandleTable.object(encoderHandle, as: SwiftWebGPUCommandEncoder.self),
        let src = wgpuHandleTable.object(srcTextureHandle, as: SwiftWebGPUTexture.self),
        let dst = wgpuHandleTable.object(dstTextureHandle, as: SwiftWebGPUTexture.self)
    else { return }
    enc.copyTextureToTexture(
        sourceTexture: src,
        sourceMipLevel: srcMipLevel,
        sourceOriginX: srcOriginX,
        sourceOriginY: srcOriginY,
        sourceOriginZ: srcOriginZ,
        destinationTexture: dst,
        destinationMipLevel: dstMipLevel,
        destinationOriginX: dstOriginX,
        destinationOriginY: dstOriginY,
        destinationOriginZ: dstOriginZ,
        width: width,
        height: height,
        depthOrArrayLayers: depthOrArrayLayers
    )
}

@c(wgpuSwiftCommandEncoderClearBuffer)
internal func wgpuSwiftCommandEncoderClearBuffer(
    _ encoderHandle: UInt64,
    _ bufferHandle: UInt64,
    _ offset: UInt64,
    _ hasSize: Bool,
    _ size: UInt64
) {
    guard let enc = wgpuHandleTable.object(encoderHandle, as: SwiftWebGPUCommandEncoder.self),
        let buf = wgpuHandleTable.buffer(bufferHandle)
    else { return }
    enc.clearBuffer(buf, offset: offset, hasSize: hasSize, size: size)
}

@c(wgpuSwiftCommandEncoderPushDebugGroup)
internal func wgpuSwiftCommandEncoderPushDebugGroup(_ encoderHandle: UInt64, _ labelBytesHandle: UInt64) {
    wgpuHandleTable.object(encoderHandle, as: SwiftWebGPUCommandEncoder.self)?.pushDebugGroup(wgpuHandleTable.string(labelBytesHandle))
}

@c(wgpuSwiftCommandEncoderPopDebugGroup)
internal func wgpuSwiftCommandEncoderPopDebugGroup(_ encoderHandle: UInt64) {
    wgpuHandleTable.object(encoderHandle, as: SwiftWebGPUCommandEncoder.self)?.popDebugGroup()
}

@c(wgpuSwiftCommandEncoderInsertDebugMarker)
internal func wgpuSwiftCommandEncoderInsertDebugMarker(_ encoderHandle: UInt64, _ labelBytesHandle: UInt64) {
    wgpuHandleTable.object(encoderHandle, as: SwiftWebGPUCommandEncoder.self)?.insertDebugMarker(wgpuHandleTable.string(labelBytesHandle))
}

@c(wgpuSwiftCommandEncoderWriteTimestamp)
internal func wgpuSwiftCommandEncoderWriteTimestamp(_ encoderHandle: UInt64, _ querySetHandle: UInt64, _ queryIndex: UInt32) {
    guard let enc = wgpuHandleTable.object(encoderHandle, as: SwiftWebGPUCommandEncoder.self),
        let qs = wgpuHandleTable.object(querySetHandle, as: SwiftWebGPUQuerySet.self)
    else { return }
    enc.writeTimestamp(querySet: qs, queryIndex: queryIndex)
}

@c(wgpuSwiftCommandEncoderResolveQuerySet)
internal func wgpuSwiftCommandEncoderResolveQuerySet(
    _ encoderHandle: UInt64,
    _ querySetHandle: UInt64,
    _ firstQuery: UInt32,
    _ queryCount: UInt32,
    _ destinationHandle: UInt64,
    _ destinationOffset: UInt64
) {
    guard let enc = wgpuHandleTable.object(encoderHandle, as: SwiftWebGPUCommandEncoder.self),
        let qs = wgpuHandleTable.object(querySetHandle, as: SwiftWebGPUQuerySet.self),
        let dst = wgpuHandleTable.buffer(destinationHandle)
    else { return }
    enc.resolveQuerySet(
        querySet: qs,
        firstQuery: firstQuery,
        queryCount: queryCount,
        destination: dst,
        destinationOffset: destinationOffset
    )
}

@c(wgpuSwiftCommandEncoderFinish)
internal func wgpuSwiftCommandEncoderFinish(_ encoderHandle: UInt64, _ labelBytesHandle: UInt64) -> UInt64 {
    guard let enc = wgpuHandleTable.object(encoderHandle, as: SwiftWebGPUCommandEncoder.self) else { return 0 }
    return wgpuHandleTable.insertObject(enc.finish(label: wgpuHandleTable.string(labelBytesHandle)))
}

@c(wgpuSwiftCommandEncoderBeginInvalidRenderPass)
internal func wgpuSwiftCommandEncoderBeginInvalidRenderPass(_ encoderHandle: UInt64, _ errorBytesHandle: UInt64) -> UInt64 {
    guard let enc = wgpuHandleTable.object(encoderHandle, as: SwiftWebGPUCommandEncoder.self) else { return 0 }
    return wgpuHandleTable.insertObject(enc.beginInvalidRenderPass(wgpuHandleTable.string(errorBytesHandle)))
}

@c(wgpuSwiftCommandEncoderBeginInvalidComputePass)
internal func wgpuSwiftCommandEncoderBeginInvalidComputePass(_ encoderHandle: UInt64, _ errorBytesHandle: UInt64) -> UInt64 {
    guard let enc = wgpuHandleTable.object(encoderHandle, as: SwiftWebGPUCommandEncoder.self) else { return 0 }
    return wgpuHandleTable.insertObject(enc.beginInvalidComputePass(wgpuHandleTable.string(errorBytesHandle)))
}

@c(wgpuSwiftCommandEncoderMakeInvalid)
internal func wgpuSwiftCommandEncoderMakeInvalid(_ encoderHandle: UInt64, _ errorBytesHandle: UInt64) {
    wgpuHandleTable.object(encoderHandle, as: SwiftWebGPUCommandEncoder.self)?.makeInvalid(wgpuHandleTable.string(errorBytesHandle))
}

// MARK: - ComputePassEncoder

@c(wgpuSwiftComputePassSetPipeline)
internal func wgpuSwiftComputePassSetPipeline(_ passHandle: UInt64, _ pipelineHandle: UInt64) {
    guard let pass = wgpuHandleTable.object(passHandle, as: SwiftWebGPUComputePassEncoder.self),
        let p = wgpuHandleTable.computePipeline(pipelineHandle)
    else { return }
    pass.setPipeline(p)
}

@c(wgpuSwiftComputePassDispatch)
internal func wgpuSwiftComputePassDispatch(_ passHandle: UInt64, _ x: UInt32, _ y: UInt32, _ z: UInt32) {
    wgpuHandleTable.object(passHandle, as: SwiftWebGPUComputePassEncoder.self)?.dispatch(x: x, y: y, z: z)
}

@c(wgpuSwiftComputePassDispatchIndirect)
internal func wgpuSwiftComputePassDispatchIndirect(_ passHandle: UInt64, _ indirectBufferHandle: UInt64, _ indirectOffset: UInt64) {
    guard let pass = wgpuHandleTable.object(passHandle, as: SwiftWebGPUComputePassEncoder.self),
        let buf = wgpuHandleTable.buffer(indirectBufferHandle)
    else { return }
    pass.dispatchIndirect(indirectBuffer: buf, indirectOffset: indirectOffset)
}

@c(wgpuSwiftComputePassEnd)
internal func wgpuSwiftComputePassEnd(_ passHandle: UInt64) {
    wgpuHandleTable.object(passHandle, as: SwiftWebGPUComputePassEncoder.self)?.end()
}

@c(wgpuSwiftComputePassSetBindGroup)
internal func wgpuSwiftComputePassSetBindGroup(
    _ passHandle: UInt64,
    _ index: UInt32,
    _ bindGroupHandle: UInt64,
    _ dynamicOffsetsBytesHandle: UInt64
) {
    guard let pass = wgpuHandleTable.object(passHandle, as: SwiftWebGPUComputePassEncoder.self) else { return }
    let bg = wgpuHandleTable.object(bindGroupHandle, as: SwiftWebGPUBindGroup.self)
    pass.setBindGroup(index: index, bindGroup: bg, dynamicOffsets: decodeUInt32Array(from: dynamicOffsetsBytesHandle))
}

@c(wgpuSwiftComputePassSetImmediates)
internal func wgpuSwiftComputePassSetImmediates(_ passHandle: UInt64, _ rangeOffset: UInt32, _ dataBytesHandle: UInt64) {
    guard let pass = wgpuHandleTable.object(passHandle, as: SwiftWebGPUComputePassEncoder.self) else { return }
    pass.setImmediates(rangeOffset: rangeOffset, bytes: wgpuHandleTable.bytes(dataBytesHandle) ?? [])
}

@c(wgpuSwiftComputePassPushDebugGroup)
internal func wgpuSwiftComputePassPushDebugGroup(_ passHandle: UInt64, _ labelBytesHandle: UInt64) {
    wgpuHandleTable.object(passHandle, as: SwiftWebGPUComputePassEncoder.self)?.pushDebugGroup(wgpuHandleTable.string(labelBytesHandle))
}

@c(wgpuSwiftComputePassPopDebugGroup)
internal func wgpuSwiftComputePassPopDebugGroup(_ passHandle: UInt64) {
    wgpuHandleTable.object(passHandle, as: SwiftWebGPUComputePassEncoder.self)?.popDebugGroup()
}

@c(wgpuSwiftComputePassInsertDebugMarker)
internal func wgpuSwiftComputePassInsertDebugMarker(_ passHandle: UInt64, _ labelBytesHandle: UInt64) {
    wgpuHandleTable.object(passHandle, as: SwiftWebGPUComputePassEncoder.self)?.insertDebugMarker(wgpuHandleTable.string(labelBytesHandle))
}

// MARK: - RenderPassEncoder

@c(wgpuSwiftRenderPassSetPipeline)
internal func wgpuSwiftRenderPassSetPipeline(_ passHandle: UInt64, _ pipelineHandle: UInt64) {
    guard let pass = wgpuHandleTable.object(passHandle, as: SwiftWebGPURenderPassEncoder.self),
        let p = wgpuHandleTable.renderPipeline(pipelineHandle)
    else { return }
    pass.setPipeline(p)
}

@c(wgpuSwiftRenderPassSetIndexBuffer)
internal func wgpuSwiftRenderPassSetIndexBuffer(
    _ passHandle: UInt64,
    _ bufferHandle: UInt64,
    _ formatRaw: UInt8,
    _ offset: UInt64,
    _ hasSize: Bool,
    _ size: UInt64
) {
    guard let pass = wgpuHandleTable.object(passHandle, as: SwiftWebGPURenderPassEncoder.self),
        let buf = wgpuHandleTable.buffer(bufferHandle)
    else { return }
    pass.setIndexBuffer(buf, formatRaw: formatRaw, offset: offset, hasSize: hasSize, size: size)
}

@c(wgpuSwiftRenderPassSetVertexBuffer)
internal func wgpuSwiftRenderPassSetVertexBuffer(
    _ passHandle: UInt64,
    _ slot: UInt32,
    _ bufferHandle: UInt64,
    _ offset: UInt64,
    _ hasSize: Bool,
    _ size: UInt64
) {
    guard let pass = wgpuHandleTable.object(passHandle, as: SwiftWebGPURenderPassEncoder.self) else { return }
    pass.setVertexBuffer(slot: slot, buffer: wgpuHandleTable.buffer(bufferHandle), offset: offset, hasSize: hasSize, size: size)
}

@c(wgpuSwiftRenderPassDraw)
internal func wgpuSwiftRenderPassDraw(
    _ passHandle: UInt64,
    _ vertexCount: UInt32,
    _ instanceCount: UInt32,
    _ firstVertex: UInt32,
    _ firstInstance: UInt32
) {
    wgpuHandleTable.object(passHandle, as: SwiftWebGPURenderPassEncoder.self)?
        .draw(vertexCount: vertexCount, instanceCount: instanceCount, firstVertex: firstVertex, firstInstance: firstInstance)
}

@c(wgpuSwiftRenderPassDrawIndexed)
internal func wgpuSwiftRenderPassDrawIndexed(
    _ passHandle: UInt64,
    _ indexCount: UInt32,
    _ instanceCount: UInt32,
    _ firstIndex: UInt32,
    _ baseVertex: Int32,
    _ firstInstance: UInt32
) {
    wgpuHandleTable.object(passHandle, as: SwiftWebGPURenderPassEncoder.self)?
        .drawIndexed(
            indexCount: indexCount,
            instanceCount: instanceCount,
            firstIndex: firstIndex,
            baseVertex: baseVertex,
            firstInstance: firstInstance
        )
}

@c(wgpuSwiftRenderPassDrawIndirect)
internal func wgpuSwiftRenderPassDrawIndirect(_ passHandle: UInt64, _ indirectBufferHandle: UInt64, _ indirectOffset: UInt64) {
    guard let pass = wgpuHandleTable.object(passHandle, as: SwiftWebGPURenderPassEncoder.self),
        let buf = wgpuHandleTable.buffer(indirectBufferHandle)
    else { return }
    pass.drawIndirect(indirectBuffer: buf, indirectOffset: indirectOffset)
}

@c(wgpuSwiftRenderPassDrawIndexedIndirect)
internal func wgpuSwiftRenderPassDrawIndexedIndirect(_ passHandle: UInt64, _ indirectBufferHandle: UInt64, _ indirectOffset: UInt64) {
    guard let pass = wgpuHandleTable.object(passHandle, as: SwiftWebGPURenderPassEncoder.self),
        let buf = wgpuHandleTable.buffer(indirectBufferHandle)
    else { return }
    pass.drawIndexedIndirect(indirectBuffer: buf, indirectOffset: indirectOffset)
}

@c(wgpuSwiftRenderPassSetBindGroup)
internal func wgpuSwiftRenderPassSetBindGroup(
    _ passHandle: UInt64,
    _ index: UInt32,
    _ bindGroupHandle: UInt64,
    _ dynamicOffsetsBytesHandle: UInt64
) {
    guard let pass = wgpuHandleTable.object(passHandle, as: SwiftWebGPURenderPassEncoder.self) else { return }
    let bg = wgpuHandleTable.object(bindGroupHandle, as: SwiftWebGPUBindGroup.self)
    pass.setBindGroup(index: index, bindGroup: bg, dynamicOffsets: decodeUInt32Array(from: dynamicOffsetsBytesHandle))
}

@c(wgpuSwiftRenderPassSetImmediates)
internal func wgpuSwiftRenderPassSetImmediates(_ passHandle: UInt64, _ rangeOffset: UInt32, _ dataBytesHandle: UInt64) {
    guard let pass = wgpuHandleTable.object(passHandle, as: SwiftWebGPURenderPassEncoder.self) else { return }
    pass.setImmediatesBytes(rangeOffset: rangeOffset, bytes: wgpuHandleTable.bytes(dataBytesHandle) ?? [])
}

@c(wgpuSwiftRenderPassPushDebugGroup)
internal func wgpuSwiftRenderPassPushDebugGroup(_ passHandle: UInt64, _ labelBytesHandle: UInt64) {
    wgpuHandleTable.object(passHandle, as: SwiftWebGPURenderPassEncoder.self)?.pushDebugGroup(wgpuHandleTable.string(labelBytesHandle))
}

@c(wgpuSwiftRenderPassPopDebugGroup)
internal func wgpuSwiftRenderPassPopDebugGroup(_ passHandle: UInt64) {
    wgpuHandleTable.object(passHandle, as: SwiftWebGPURenderPassEncoder.self)?.popDebugGroup()
}

@c(wgpuSwiftRenderPassInsertDebugMarker)
internal func wgpuSwiftRenderPassInsertDebugMarker(_ passHandle: UInt64, _ labelBytesHandle: UInt64) {
    wgpuHandleTable.object(passHandle, as: SwiftWebGPURenderPassEncoder.self)?.insertDebugMarker(wgpuHandleTable.string(labelBytesHandle))
}

@c(wgpuSwiftRenderPassSetViewport)
internal func wgpuSwiftRenderPassSetViewport(
    _ passHandle: UInt64,
    _ x: Float,
    _ y: Float,
    _ width: Float,
    _ height: Float,
    _ minDepth: Float,
    _ maxDepth: Float
) {
    wgpuHandleTable.object(passHandle, as: SwiftWebGPURenderPassEncoder.self)?
        .setViewport(x: x, y: y, width: width, height: height, minDepth: minDepth, maxDepth: maxDepth)
}

@c(wgpuSwiftRenderPassSetScissorRect)
internal func wgpuSwiftRenderPassSetScissorRect(_ passHandle: UInt64, _ x: UInt32, _ y: UInt32, _ width: UInt32, _ height: UInt32) {
    wgpuHandleTable.object(passHandle, as: SwiftWebGPURenderPassEncoder.self)?.setScissorRect(x: x, y: y, width: width, height: height)
}

@c(wgpuSwiftRenderPassSetBlendConstant)
internal func wgpuSwiftRenderPassSetBlendConstant(_ passHandle: UInt64, _ r: Double, _ g: Double, _ b: Double, _ a: Double) {
    wgpuHandleTable.object(passHandle, as: SwiftWebGPURenderPassEncoder.self)?.setBlendConstant(r: r, g: g, b: b, a: a)
}

@c(wgpuSwiftRenderPassSetStencilReference)
internal func wgpuSwiftRenderPassSetStencilReference(_ passHandle: UInt64, _ reference: UInt32) {
    wgpuHandleTable.object(passHandle, as: SwiftWebGPURenderPassEncoder.self)?.setStencilReference(reference)
}

@c(wgpuSwiftRenderPassBeginOcclusionQuery)
internal func wgpuSwiftRenderPassBeginOcclusionQuery(_ passHandle: UInt64, _ queryIndex: UInt32) {
    wgpuHandleTable.object(passHandle, as: SwiftWebGPURenderPassEncoder.self)?.beginOcclusionQuery(queryIndex)
}

@c(wgpuSwiftRenderPassEndOcclusionQuery)
internal func wgpuSwiftRenderPassEndOcclusionQuery(_ passHandle: UInt64) {
    wgpuHandleTable.object(passHandle, as: SwiftWebGPURenderPassEncoder.self)?.endOcclusionQuery()
}

@c(wgpuSwiftRenderPassExecuteBundles)
internal func wgpuSwiftRenderPassExecuteBundles(_ passHandle: UInt64, _ bundleHandlesBytesHandle: UInt64) {
    guard let pass = wgpuHandleTable.object(passHandle, as: SwiftWebGPURenderPassEncoder.self) else { return }
    var bundles: [SwiftWebGPURenderBundle] = []
    if let raw = wgpuHandleTable.bytes(bundleHandlesBytesHandle), !raw.isEmpty {
        var reader = WGPUByteReader(bytes: raw)
        let count = Int(reader.readU32())
        bundles.reserveCapacity(count)
        for _ in 0..<count {
            if let b = wgpuHandleTable.object(reader.readU64(), as: SwiftWebGPURenderBundle.self) {
                bundles.append(b)
            }
        }
    }
    pass.executeBundles(bundles)
}

@c(wgpuSwiftRenderPassEnd)
internal func wgpuSwiftRenderPassEnd(_ passHandle: UInt64) {
    wgpuHandleTable.object(passHandle, as: SwiftWebGPURenderPassEncoder.self)?.end()
}

@c(wgpuSwiftRenderPassMakeInvalid)
internal func wgpuSwiftRenderPassMakeInvalid(_ passHandle: UInt64, _ errorBytesHandle: UInt64) {
    wgpuHandleTable.object(passHandle, as: SwiftWebGPURenderPassEncoder.self)?.makeInvalid(wgpuHandleTable.string(errorBytesHandle))
}

// MARK: - RenderBundleEncoder

@c(wgpuSwiftRenderBundleEncoderSetPipeline)
internal func wgpuSwiftRenderBundleEncoderSetPipeline(_ encoderHandle: UInt64, _ pipelineHandle: UInt64) {
    guard let enc = wgpuHandleTable.object(encoderHandle, as: SwiftWebGPURenderBundleEncoder.self),
        let p = wgpuHandleTable.renderPipeline(pipelineHandle)
    else { return }
    enc.setPipeline(p)
}

@c(wgpuSwiftRenderBundleEncoderSetIndexBuffer)
internal func wgpuSwiftRenderBundleEncoderSetIndexBuffer(
    _ encoderHandle: UInt64,
    _ bufferHandle: UInt64,
    _ formatRaw: UInt8,
    _ offset: UInt64,
    _ hasSize: Bool,
    _ size: UInt64
) {
    guard let enc = wgpuHandleTable.object(encoderHandle, as: SwiftWebGPURenderBundleEncoder.self),
        let buf = wgpuHandleTable.buffer(bufferHandle)
    else { return }
    enc.setIndexBuffer(buf, formatRaw: formatRaw, offset: offset, hasSize: hasSize, size: size)
}

@c(wgpuSwiftRenderBundleEncoderSetVertexBuffer)
internal func wgpuSwiftRenderBundleEncoderSetVertexBuffer(
    _ encoderHandle: UInt64,
    _ slot: UInt32,
    _ bufferHandle: UInt64,
    _ offset: UInt64,
    _ hasSize: Bool,
    _ size: UInt64
) {
    guard let enc = wgpuHandleTable.object(encoderHandle, as: SwiftWebGPURenderBundleEncoder.self) else { return }
    enc.setVertexBuffer(slot: slot, buffer: wgpuHandleTable.buffer(bufferHandle), offset: offset, hasSize: hasSize, size: size)
}

@c(wgpuSwiftRenderBundleEncoderDraw)
internal func wgpuSwiftRenderBundleEncoderDraw(
    _ encoderHandle: UInt64,
    _ vertexCount: UInt32,
    _ instanceCount: UInt32,
    _ firstVertex: UInt32,
    _ firstInstance: UInt32
) {
    wgpuHandleTable.object(encoderHandle, as: SwiftWebGPURenderBundleEncoder.self)?
        .draw(vertexCount: vertexCount, instanceCount: instanceCount, firstVertex: firstVertex, firstInstance: firstInstance)
}

@c(wgpuSwiftRenderBundleEncoderDrawIndexed)
internal func wgpuSwiftRenderBundleEncoderDrawIndexed(
    _ encoderHandle: UInt64,
    _ indexCount: UInt32,
    _ instanceCount: UInt32,
    _ firstIndex: UInt32,
    _ baseVertex: Int32,
    _ firstInstance: UInt32
) {
    wgpuHandleTable.object(encoderHandle, as: SwiftWebGPURenderBundleEncoder.self)?
        .drawIndexed(
            indexCount: indexCount,
            instanceCount: instanceCount,
            firstIndex: firstIndex,
            baseVertex: baseVertex,
            firstInstance: firstInstance
        )
}

@c(wgpuSwiftRenderBundleEncoderDrawIndirect)
internal func wgpuSwiftRenderBundleEncoderDrawIndirect(_ encoderHandle: UInt64, _ indirectBufferHandle: UInt64, _ indirectOffset: UInt64) {
    guard let enc = wgpuHandleTable.object(encoderHandle, as: SwiftWebGPURenderBundleEncoder.self),
        let buf = wgpuHandleTable.buffer(indirectBufferHandle)
    else { return }
    enc.drawIndirect(indirectBuffer: buf, indirectOffset: indirectOffset)
}

@c(wgpuSwiftRenderBundleEncoderDrawIndexedIndirect)
internal func wgpuSwiftRenderBundleEncoderDrawIndexedIndirect(
    _ encoderHandle: UInt64,
    _ indirectBufferHandle: UInt64,
    _ indirectOffset: UInt64
) {
    guard let enc = wgpuHandleTable.object(encoderHandle, as: SwiftWebGPURenderBundleEncoder.self),
        let buf = wgpuHandleTable.buffer(indirectBufferHandle)
    else { return }
    enc.drawIndexedIndirect(indirectBuffer: buf, indirectOffset: indirectOffset)
}

@c(wgpuSwiftRenderBundleEncoderSetBindGroup)
internal func wgpuSwiftRenderBundleEncoderSetBindGroup(
    _ encoderHandle: UInt64,
    _ index: UInt32,
    _ bindGroupHandle: UInt64,
    _ dynamicOffsetsBytesHandle: UInt64
) {
    guard let enc = wgpuHandleTable.object(encoderHandle, as: SwiftWebGPURenderBundleEncoder.self) else { return }
    let bg = wgpuHandleTable.object(bindGroupHandle, as: SwiftWebGPUBindGroup.self)
    enc.setBindGroup(index: index, bindGroup: bg, dynamicOffsets: decodeUInt32Array(from: dynamicOffsetsBytesHandle))
}

@c(wgpuSwiftRenderBundleEncoderSetImmediates)
internal func wgpuSwiftRenderBundleEncoderSetImmediates(_ encoderHandle: UInt64, _ rangeOffset: UInt32, _ dataBytesHandle: UInt64) {
    guard let enc = wgpuHandleTable.object(encoderHandle, as: SwiftWebGPURenderBundleEncoder.self) else { return }
    enc.setImmediates(rangeOffset: rangeOffset, bytes: wgpuHandleTable.bytes(dataBytesHandle) ?? [])
}

@c(wgpuSwiftRenderBundleEncoderPushDebugGroup)
internal func wgpuSwiftRenderBundleEncoderPushDebugGroup(_ encoderHandle: UInt64, _ labelBytesHandle: UInt64) {
    wgpuHandleTable.object(encoderHandle, as: SwiftWebGPURenderBundleEncoder.self)?
        .pushDebugGroup(wgpuHandleTable.string(labelBytesHandle))
}

@c(wgpuSwiftRenderBundleEncoderPopDebugGroup)
internal func wgpuSwiftRenderBundleEncoderPopDebugGroup(_ encoderHandle: UInt64) {
    wgpuHandleTable.object(encoderHandle, as: SwiftWebGPURenderBundleEncoder.self)?.popDebugGroup()
}

@c(wgpuSwiftRenderBundleEncoderInsertDebugMarker)
internal func wgpuSwiftRenderBundleEncoderInsertDebugMarker(_ encoderHandle: UInt64, _ labelBytesHandle: UInt64) {
    wgpuHandleTable.object(encoderHandle, as: SwiftWebGPURenderBundleEncoder.self)?
        .insertDebugMarker(wgpuHandleTable.string(labelBytesHandle))
}

@c(wgpuSwiftRenderBundleEncoderFinish)
internal func wgpuSwiftRenderBundleEncoderFinish(_ encoderHandle: UInt64, _ labelBytesHandle: UInt64) -> UInt64 {
    guard let enc = wgpuHandleTable.object(encoderHandle, as: SwiftWebGPURenderBundleEncoder.self) else { return 0 }
    return wgpuHandleTable.insertObject(enc.finish(label: wgpuHandleTable.string(labelBytesHandle)))
}

@c(wgpuSwiftRenderBundleEncoderMakeInvalid)
internal func wgpuSwiftRenderBundleEncoderMakeInvalid(_ encoderHandle: UInt64, _ errorBytesHandle: UInt64) {
    wgpuHandleTable.object(encoderHandle, as: SwiftWebGPURenderBundleEncoder.self)?.makeInvalid(wgpuHandleTable.string(errorBytesHandle))
}

// MARK: - PresentationContext

@c(wgpuSwiftPresentationConfigure)
internal func wgpuSwiftPresentationConfigure(
    _ ctxHandle: UInt64,
    _ deviceHandle: UInt64,
    _ formatRaw: UInt8,
    _ usageRaw: UInt8,
    _ width: UInt32,
    _ height: UInt32,
    _ reportValidationErrors: Bool
) {
    guard let ctx = wgpuHandleTable.object(ctxHandle, as: SwiftWebGPUPresentationContext.self),
        let dev = wgpuHandleTable.device(deviceHandle)
    else { return }
    ctx.configure(
        device: dev,
        formatRaw: formatRaw,
        usageRaw: usageRaw,
        width: width,
        height: height,
        reportValidationErrors: reportValidationErrors
    )
}

@c(wgpuSwiftPresentationUnconfigure)
internal func wgpuSwiftPresentationUnconfigure(_ ctxHandle: UInt64) {
    wgpuHandleTable.object(ctxHandle, as: SwiftWebGPUPresentationContext.self)?.unconfigure()
}

@c(wgpuSwiftPresentationPresent)
internal func wgpuSwiftPresentationPresent(_ ctxHandle: UInt64, _ frameIndex: UInt32) {
    wgpuHandleTable.object(ctxHandle, as: SwiftWebGPUPresentationContext.self)?.present(frameIndex: frameIndex)
}

@c(wgpuSwiftPresentationGetCurrentTexture)
internal func wgpuSwiftPresentationGetCurrentTexture(_ ctxHandle: UInt64, _ frameIndex: UInt32) -> UInt64 {
    guard let ctx = wgpuHandleTable.object(ctxHandle, as: SwiftWebGPUPresentationContext.self),
        let tex = ctx.getCurrentTexture(frameIndex: frameIndex)
    else { return 0 }
    return wgpuHandleTable.insertObject(tex)
}

@c(wgpuSwiftPresentationRenderBufferWasReplaced)
internal func wgpuSwiftPresentationRenderBufferWasReplaced(_ ctxHandle: UInt64, _ frameIndex: UInt32) {
    wgpuHandleTable.object(ctxHandle, as: SwiftWebGPUPresentationContext.self)?.renderBufferWasReplaced(frameIndex: frameIndex)
}

@c(wgpuSwiftPresentationLastFrameGPUCost)
internal func wgpuSwiftPresentationLastFrameGPUCost(_ ctxHandle: UInt64) -> Double {
    wgpuHandleTable.object(ctxHandle, as: SwiftWebGPUPresentationContext.self)?.lastFrameGPUCostSeconds() ?? 0
}

@c(wgpuSwiftPresentationLastFramePresentStall)
internal func wgpuSwiftPresentationLastFramePresentStall(_ ctxHandle: UInt64) -> Double {
    wgpuHandleTable.object(ctxHandle, as: SwiftWebGPUPresentationContext.self)?.lastFramePresentStallSeconds() ?? 0
}

@c(wgpuSwiftPresentationCopyRenderBuffer)
internal func wgpuSwiftPresentationCopyRenderBuffer(_ ctxHandle: UInt64, _ bufferIndex: UInt32, _ ioSurfaceHandle: UInt64) -> Bool {
    guard let ctx = wgpuHandleTable.object(ctxHandle, as: SwiftWebGPUPresentationContext.self),
        let surface = wgpuHandleTable.ioSurface(ioSurfaceHandle)
    else { return false }
    return ctx.copyRenderBuffer(bufferIndex: bufferIndex, destination: surface)
}

@c(wgpuSwiftPresentationBeginUpdatingIOSurfaces)
internal func wgpuSwiftPresentationBeginUpdatingIOSurfaces(_ ctxHandle: UInt64, _ capacity: Int64) {
    wgpuHandleTable.object(ctxHandle, as: SwiftWebGPUPresentationContext.self)?.beginUpdatingIOSurfaces(capacity: Int(capacity))
}

@c(wgpuSwiftPresentationAppendIOSurface)
internal func wgpuSwiftPresentationAppendIOSurface(_ ctxHandle: UInt64, _ ioSurfaceHandle: UInt64) {
    guard let ctx = wgpuHandleTable.object(ctxHandle, as: SwiftWebGPUPresentationContext.self),
        let surface = wgpuHandleTable.ioSurface(ioSurfaceHandle)
    else { return }
    ctx.appendIOSurface(surface)
}

@c(wgpuSwiftPresentationFinishUpdatingIOSurfaces)
internal func wgpuSwiftPresentationFinishUpdatingIOSurfaces(_ ctxHandle: UInt64) {
    wgpuHandleTable.object(ctxHandle, as: SwiftWebGPUPresentationContext.self)?.finishUpdatingIOSurfaces()
}

@c(wgpuSwiftPresentationWaitForSubmittedWork)
internal func wgpuSwiftPresentationWaitForSubmittedWork(
    _ ctxHandle: UInt64,
    _ cbCtx: UInt64,
    _ cb: (@convention(c) (UInt64) -> Void)?
) {
    guard let cb else { return }
    guard let ctx = wgpuHandleTable.object(ctxHandle, as: SwiftWebGPUPresentationContext.self) else {
        cb(cbCtx)
        return
    }
    ctx.waitForSubmittedWork {
        cb(cbCtx)
    }
}

@c(wgpuSwiftPresentationReplaceIOSurface)
internal func wgpuSwiftPresentationReplaceIOSurface(_ ctxHandle: UInt64, _ index: UInt32, _ ioSurfaceHandle: UInt64) {
    guard let ctx = wgpuHandleTable.object(ctxHandle, as: SwiftWebGPUPresentationContext.self),
        let surface = wgpuHandleTable.ioSurface(ioSurfaceHandle)
    else { return }
    ctx.replaceIOSurface(at: index, surface: surface)
}

// MARK: - XR

@c(wgpuSwiftXRBindingCreateProjectionLayer)
internal func wgpuSwiftXRBindingCreateProjectionLayer(
    _ bindingHandle: UInt64,
    _ colorFormatRaw: UInt8,
    _ hasDepthStencilFormat: Bool,
    _ depthStencilFormatRaw: UInt8,
    _ usageRaw: UInt8
) -> UInt64 {
    guard let binding = wgpuHandleTable.object(bindingHandle, as: SwiftWebGPUXRBinding.self),
        let layer = binding.createProjectionLayer(
            colorFormatRaw: colorFormatRaw,
            hasDepthStencilFormat: hasDepthStencilFormat,
            depthStencilFormatRaw: depthStencilFormatRaw,
            usageRaw: usageRaw
        )
    else { return 0 }
    return wgpuHandleTable.insertObject(layer)
}

@c(wgpuSwiftXRBindingGetViewSubImage)
internal func wgpuSwiftXRBindingGetViewSubImage(_ bindingHandle: UInt64, _ layerHandle: UInt64) -> UInt64 {
    guard let binding = wgpuHandleTable.object(bindingHandle, as: SwiftWebGPUXRBinding.self),
        let layer = wgpuHandleTable.object(layerHandle, as: SwiftWebGPUXRProjectionLayer.self)
    else { return 0 }
    return wgpuHandleTable.insertObject(binding.getViewSubImage(layer))
}

@c(wgpuSwiftXRProjectionLayerStartFrame)
internal func wgpuSwiftXRProjectionLayerStartFrame(
    _ layerHandle: UInt64,
    _ colorIOSurfaceHandle: UInt64,
    _ depthIOSurfaceHandle: UInt64
) {
    wgpuHandleTable.object(layerHandle, as: SwiftWebGPUXRProjectionLayer.self)?
        .startFrame(
            colorSurface: wgpuHandleTable.ioSurface(colorIOSurfaceHandle),
            depthSurface: wgpuHandleTable.ioSurface(depthIOSurfaceHandle)
        )
}

@c(wgpuSwiftXRProjectionLayerEndFrame)
internal func wgpuSwiftXRProjectionLayerEndFrame(_ layerHandle: UInt64) {
    wgpuHandleTable.object(layerHandle, as: SwiftWebGPUXRProjectionLayer.self)?.endFrame()
}

@c(wgpuSwiftXRProjectionLayerDestroy)
internal func wgpuSwiftXRProjectionLayerDestroy(_ layerHandle: UInt64) {
    wgpuHandleTable.object(layerHandle, as: SwiftWebGPUXRProjectionLayer.self)?.destroy()
}

@c(wgpuSwiftXRSubImageColorTexture)
internal func wgpuSwiftXRSubImageColorTexture(_ subImageHandle: UInt64) -> UInt64 {
    guard let sub = wgpuHandleTable.object(subImageHandle, as: SwiftWebGPUXRSubImage.self),
        let tex = sub.colorTexture()
    else { return 0 }
    return wgpuHandleTable.insertObject(tex)
}

@c(wgpuSwiftXRSubImageDepthStencilTexture)
internal func wgpuSwiftXRSubImageDepthStencilTexture(_ subImageHandle: UInt64) -> UInt64 {
    guard let sub = wgpuHandleTable.object(subImageHandle, as: SwiftWebGPUXRSubImage.self),
        let tex = sub.depthStencilTexture()
    else { return 0 }
    return wgpuHandleTable.insertObject(tex)
}
