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

// Pure-C (@c) handle boundary for C++ WGSL.h callers (TestWGSL and wgslc).
// Zero @objc, zero NSObject, zero C++ interop. Pure-Swift callers (WebGPU/Swift)
// import `wgsl` and call `WGSLCompiler` directly.

internal import Foundation
internal import Synchronization

// MARK: - Generational Handle Table

private enum WGSLHandleEntry: Sendable {
    case bytes([UInt8])
    case module(WGSLCompiledModule)
    case prepared(WGSLPreparedModule)
}

private final class WGSLHandleTable: Sendable {
    private struct Slot: Sendable {
        var generation: UInt32 = 1
        var entry: WGSLHandleEntry?
    }

    private struct State: Sendable {
        var slots: [Slot] = [Slot()] // slot 0 reserved as null
        var freeIndices: [UInt32] = []
    }

    private let lock = Mutex<State>(State())

    func insert(_ entry: WGSLHandleEntry) -> UInt64 {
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

    func get(_ handle: UInt64) -> WGSLHandleEntry? {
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
        guard handle != 0 else { return }
        let index = Int(handle & 0xFFFF_FFFF)
        let gen = UInt32(handle >> 32)
        let released: WGSLHandleEntry? = lock.withLock { state in
            guard index > 0 && index < state.slots.count else { return nil }
            guard state.slots[index].generation == gen else { return nil }
            let old = state.slots[index].entry
            state.slots[index].entry = nil
            let nextGen = gen &+ 1
            state.slots[index].generation = nextGen == 0 ? 1 : nextGen
            state.freeIndices.append(UInt32(index))
            return old
        }
        _ = released
    }
}

private let wgslHandleTable = WGSLHandleTable()

// MARK: - Little-Endian Binary Codec

private struct WGSLByteReader {
    let bytes: [UInt8]
    var offset: Int = 0

    mutating func readU8() -> UInt8 {
        guard offset < bytes.count else { return 0 }
        let v = bytes[offset]
        offset &+= 1
        return v
    }

    mutating func readBool() -> Bool {
        readU8() != 0
    }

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

    mutating func readU64() -> UInt64 {
        let lo = UInt64(readU32())
        let hi = UInt64(readU32())
        return lo | (hi << 32)
    }

    mutating func readI64() -> Int64 {
        Int64(bitPattern: readU64())
    }

    mutating func readF64() -> Double {
        Double(bitPattern: readU64())
    }

    mutating func readBytes() -> [UInt8] {
        let count = Int(readU32())
        guard count > 0, offset &+ count <= bytes.count else {
            return []
        }
        let slice = Array(bytes[offset..<(offset &+ count)])
        offset &+= count
        return slice
    }

    mutating func readString() -> String {
        let raw = readBytes()
        if raw.isEmpty { return "" }
        return String(decoding: raw, as: UTF8.self)
    }
}

private struct WGSLByteWriter {
    var bytes: [UInt8] = []

    init(capacity: Int = 256) {
        bytes.reserveCapacity(capacity)
    }

    mutating func writeU8(_ v: UInt8) {
        bytes.append(v)
    }

    mutating func writeBool(_ v: Bool) {
        bytes.append(v ? 1 : 0)
    }

    mutating func writeU16(_ v: UInt16) {
        bytes.append(UInt8(truncatingIfNeeded: v))
        bytes.append(UInt8(truncatingIfNeeded: v >> 8))
    }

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

    mutating func writeI64(_ v: Int64) {
        writeU64(UInt64(bitPattern: v))
    }

    mutating func writeF64(_ v: Double) {
        writeU64(v.bitPattern)
    }

    mutating func writeBytes<C: Collection>(_ raw: C) where C.Element == UInt8 {
        writeU32(UInt32(raw.count))
        bytes.append(contentsOf: raw)
    }

    mutating func writeString(_ s: String) {
        let utf8 = Array(s.utf8)
        writeU32(UInt32(utf8.count))
        bytes.append(contentsOf: utf8)
    }

    mutating func writeDiagnostic(_ msg: CompilationMessage) {
        writeString(msg.message)
        writeU32(msg.span.line)
        writeU32(msg.span.lineOffset)
        writeU32(msg.span.offset)
        writeU32(msg.span.length)
    }
}

private func readConstantsMap(_ reader: inout WGSLByteReader) -> [String: WGSLConstantValue] {
    let count = Int(reader.readU32())
    guard count > 0 else { return [:] }
    var result: [String: WGSLConstantValue] = [:]
    result.reserveCapacity(count)
    for _ in 0..<count {
        let key = reader.readString()
        let kind = reader.readU8()
        let intVal = reader.readI64()
        let uintVal = reader.readU64()
        let floatVal = reader.readF64()
        let halfBits = reader.readU16()
        switch kind {
        case 0: result[key] = .bool(intVal != 0)
        case 1: result[key] = .i32(Int32(truncatingIfNeeded: intVal))
        case 2: result[key] = .u32(UInt32(truncatingIfNeeded: uintVal))
        case 3: result[key] = .f32(Float(floatVal))
        case 4: result[key] = .f16(Float16(bitPattern: halfBits))
        case 5: result[key] = .abstractInt(intVal)
        case 6: result[key] = .abstractFloat(floatVal)
        default: break
        }
    }
    return result
}

private func writeConstantsMap(_ constants: [String: WGSLConstantValue], to writer: inout WGSLByteWriter) {
    let sorted = constants.sorted(by: { $0.key < $1.key })
    writer.writeU32(UInt32(sorted.count))
    for (key, value) in sorted {
        writer.writeString(key)
        switch value {
        case .bool(let b):
            writer.writeU8(0)
            writer.writeI64(b ? 1 : 0)
            writer.writeU64(0)
            writer.writeF64(0)
            writer.writeU16(0)
        case .i32(let i):
            writer.writeU8(1)
            writer.writeI64(Int64(i))
            writer.writeU64(0)
            writer.writeF64(0)
            writer.writeU16(0)
        case .u32(let u):
            writer.writeU8(2)
            writer.writeI64(0)
            writer.writeU64(UInt64(u))
            writer.writeF64(0)
            writer.writeU16(0)
        case .f32(let f):
            writer.writeU8(3)
            writer.writeI64(0)
            writer.writeU64(0)
            writer.writeF64(Double(f))
            writer.writeU16(0)
        case .f16(let h):
            writer.writeU8(4)
            writer.writeI64(0)
            writer.writeU64(0)
            writer.writeF64(Double(h))
            writer.writeU16(h.bitPattern)
        case .abstractInt(let i):
            writer.writeU8(5)
            writer.writeI64(i)
            writer.writeU64(0)
            writer.writeF64(0)
            writer.writeU16(0)
        case .abstractFloat(let d):
            writer.writeU8(6)
            writer.writeI64(0)
            writer.writeU64(0)
            writer.writeF64(d)
            writer.writeU16(0)
        }
    }
}

private func readBindGroupLayoutEntry(_ reader: inout WGSLByteReader) -> WGSLBindGroupLayoutEntry {
    let dec: (UInt32) -> UInt32? = { $0 == UInt32.max ? nil : $0 }
    let binding = reader.readU32()
    let webBinding = reader.readU32()
    let visibility = reader.readU8()
    let bindingKind = reader.readU8()
    let bufferType = reader.readU8()
    let hasDynamicOffset = reader.readBool()
    let minBindingSize = reader.readU64()
    let samplerType = reader.readU8()
    let textureSampleType = reader.readU8()
    let viewDimension = reader.readU8()
    let multisampled = reader.readBool()
    let storageAccess = reader.readU8()
    let texelFormat = reader.readU8()
    let name = reader.readString()
    let vertexArgBufIdx = reader.readU32()
    let vertexArgBufSizeIdx = reader.readU32()
    let vertexBufDynOff = reader.readU32()
    let fragmentArgBufIdx = reader.readU32()
    let fragmentArgBufSizeIdx = reader.readU32()
    let fragmentBufDynOff = reader.readU32()
    let computeArgBufIdx = reader.readU32()
    let computeArgBufSizeIdx = reader.readU32()
    let computeBufDynOff = reader.readU32()

    let member: WGSLBindingMember =
        switch bindingKind {
        case 0:
            .buffer(
                WGSLBufferBindingLayout(
                    type: WGSLBufferBindingType(rawValue: bufferType) ?? .uniform,
                    hasDynamicOffset: hasDynamicOffset,
                    minBindingSize: minBindingSize
                )
            )
        case 1:
            .sampler(WGSLSamplerBindingLayout(type: WGSLSamplerBindingType(rawValue: samplerType) ?? .filtering))
        case 2:
            .texture(
                WGSLTextureBindingLayout(
                    sampleType: WGSLTextureSampleType(rawValue: textureSampleType) ?? .float,
                    viewDimension: WGSLTextureViewDimension(rawValue: viewDimension) ?? .twoDimensional,
                    multisampled: multisampled
                )
            )
        case 3:
            .storageTexture(
                WGSLStorageTextureBindingLayout(
                    access: WGSLStorageTextureAccess(rawValue: storageAccess) ?? .writeOnly,
                    format: TexelFormat(rawValue: texelFormat) ?? .rgba8unorm,
                    viewDimension: WGSLTextureViewDimension(rawValue: viewDimension) ?? .twoDimensional
                )
            )
        default:
            .externalTexture
        }

    return WGSLBindGroupLayoutEntry(
        binding: binding,
        webBinding: webBinding,
        visibility: ShaderStageSet(rawValue: visibility),
        bindingMember: member,
        name: name,
        vertexArgumentBufferIndex: dec(vertexArgBufIdx),
        vertexArgumentBufferSizeIndex: dec(vertexArgBufSizeIdx),
        vertexBufferDynamicOffset: dec(vertexBufDynOff),
        fragmentArgumentBufferIndex: dec(fragmentArgBufIdx),
        fragmentArgumentBufferSizeIndex: dec(fragmentArgBufSizeIdx),
        fragmentBufferDynamicOffset: dec(fragmentBufDynOff),
        computeArgumentBufferIndex: dec(computeArgBufIdx),
        computeArgumentBufferSizeIndex: dec(computeArgBufSizeIdx),
        computeBufferDynamicOffset: dec(computeBufDynOff)
    )
}

private func writeBindGroupLayoutEntry(_ entry: WGSLBindGroupLayoutEntry, to writer: inout WGSLByteWriter) {
    let enc: (UInt32?) -> UInt32 = { $0 ?? UInt32.max }
    var bindingKind: UInt8 = 4
    var bufferType: UInt8 = 0
    var hasDynamicOffset = false
    var minBindingSize: UInt64 = 0
    var samplerType: UInt8 = 0
    var textureSampleType: UInt8 = 0
    var viewDimension: UInt8 = 0
    var multisampled = false
    var storageAccess: UInt8 = 0
    var texelFormat: UInt8 = 0
    switch entry.bindingMember {
    case .buffer(let b):
        bindingKind = 0
        bufferType = b.type.rawValue
        hasDynamicOffset = b.hasDynamicOffset
        minBindingSize = b.minBindingSize
    case .sampler(let s):
        bindingKind = 1
        samplerType = s.type.rawValue
    case .texture(let t):
        bindingKind = 2
        textureSampleType = t.sampleType.rawValue
        viewDimension = t.viewDimension.rawValue
        multisampled = t.multisampled
    case .storageTexture(let st):
        bindingKind = 3
        storageAccess = st.access.rawValue
        texelFormat = st.format.rawValue
        viewDimension = st.viewDimension.rawValue
    case .externalTexture:
        bindingKind = 4
    }
    writer.writeU32(entry.binding)
    writer.writeU32(entry.webBinding)
    writer.writeU8(entry.visibility.rawValue)
    writer.writeU8(bindingKind)
    writer.writeU8(bufferType)
    writer.writeBool(hasDynamicOffset)
    writer.writeU64(minBindingSize)
    writer.writeU8(samplerType)
    writer.writeU8(textureSampleType)
    writer.writeU8(viewDimension)
    writer.writeBool(multisampled)
    writer.writeU8(storageAccess)
    writer.writeU8(texelFormat)
    writer.writeString(entry.name)
    writer.writeU32(enc(entry.vertexArgumentBufferIndex))
    writer.writeU32(enc(entry.vertexArgumentBufferSizeIndex))
    writer.writeU32(enc(entry.vertexBufferDynamicOffset))
    writer.writeU32(enc(entry.fragmentArgumentBufferIndex))
    writer.writeU32(enc(entry.fragmentArgumentBufferSizeIndex))
    writer.writeU32(enc(entry.fragmentBufferDynamicOffset))
    writer.writeU32(enc(entry.computeArgumentBufferIndex))
    writer.writeU32(enc(entry.computeArgumentBufferSizeIndex))
    writer.writeU32(enc(entry.computeBufferDynamicOffset))
}

// MARK: - Zero-Unsafe Register-Chunked Byte Transfer & Handle Lifecycle

@c(wgslSwiftBytesCreate)
internal func wgslSwiftBytesCreate(_ capacity: UInt64) -> UInt64 {
    var bytes: [UInt8] = []
    if capacity > 0 {
        bytes.reserveCapacity(Int(min(capacity, 64 * 1024 * 1024)))
    }
    return wgslHandleTable.insert(.bytes(bytes))
}

@c(wgslSwiftBytesAppend8Words)
internal func wgslSwiftBytesAppend8Words(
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
    wgslHandleTable.mutateBytes(bytesHandle) { bytes in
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

@c(wgslSwiftBytesLength)
internal func wgslSwiftBytesLength(_ bytesHandle: UInt64) -> UInt64 {
    guard case .bytes(let data) = wgslHandleTable.get(bytesHandle) else { return 0 }
    return UInt64(data.count)
}

@c(wgslSwiftBytesReadWord)
internal func wgslSwiftBytesReadWord(_ bytesHandle: UInt64, _ byteOffset: UInt64) -> UInt64 {
    guard case .bytes(let data) = wgslHandleTable.get(bytesHandle) else { return 0 }
    let start = Int(byteOffset)
    guard start >= 0 && start < data.count else { return 0 }
    let count = min(8, data.count - start)
    var word: UInt64 = 0
    for i in 0..<count {
        word |= UInt64(data[start &+ i]) &<< UInt64(i &* 8)
    }
    return word
}

@c(wgslSwiftReleaseHandle)
internal func wgslSwiftReleaseHandle(_ handle: UInt64) {
    wgslHandleTable.release(handle)
}

// MARK: - Pure-C WGSL Compiler Entry Points

@c(wgslSwiftIsImplemented)
internal func wgslSwiftIsImplemented() -> Bool {
    true
}

@c(wgslSwiftReadUserDefaultBool)
internal func wgslSwiftReadUserDefaultBool(_ keyBytesHandle: UInt64) -> Int8 {
    guard case .bytes(let rawKey) = wgslHandleTable.get(keyBytesHandle), !rawKey.isEmpty else { return -1 }
    let key = String(decoding: rawKey, as: UTF8.self)
    guard !key.isEmpty, let value = UserDefaults.standard.object(forKey: key) else { return -1 }
    if let number = value as? NSNumber {
        return number.boolValue ? 1 : 0
    }
    if let str = value as? NSString {
        return str.boolValue ? 1 : 0
    }
    return -1
}

@c(wgslSwiftPurgeCaches)
internal func wgslSwiftPurgeCaches() {
    WGSLCompiler.purgeCaches()
}

@c(wgslSwiftStaticCheck)
internal func wgslSwiftStaticCheck(_ requestBytesHandle: UInt64) -> UInt64 {
    guard case .bytes(let reqBytes) = wgslHandleTable.get(requestBytesHandle) else { return 0 }
    var reader = WGSLByteReader(bytes: reqBytes)
    let is8Bit = reader.readBool()
    let sourceBytes = reader.readBytes()
    let maxBuffersVertex = reader.readU32()
    let maxBuffersFragment = reader.readU32()
    let maxBuffersCompute = reader.readU32()
    let maxWorkgroupStorageSize = reader.readU32()
    let hasSupportedExtensions = reader.readBool()
    let supportedExtensionsMask = reader.readU32()
    let disableCaching = reader.readBool()
    let featureCount = Int(reader.readU32())
    var features = Set<String>()
    features.reserveCapacity(featureCount)
    for _ in 0..<featureCount {
        features.insert(reader.readString())
    }

    let config = WGSLConfiguration(
        maxBuffersPlusVertexBuffersForVertexStage: maxBuffersVertex,
        maxBuffersForFragmentStage: maxBuffersFragment,
        maxBuffersForComputeStage: maxBuffersCompute,
        maximumCombinedWorkgroupVariablesSize: maxWorkgroupStorageSize,
        supportedFeatures: features,
        supportedExtensions: hasSupportedExtensions
            ? ExtensionSet(rawValue: UInt8(truncatingIfNeeded: supportedExtensionsMask)) : nil
    )
    let source =
        is8Bit
        ? makeSourceBuffer(latin1Bytes: sourceBytes, utf16Bytes: nil, swiftString: nil)
        : makeSourceBuffer(latin1Bytes: nil, utf16Bytes: sourceBytes, swiftString: nil)

    var writer = WGSLByteWriter(capacity: 512)
    switch WGSLCompiler.staticCheck(sourceBuffer: source, configuration: config, cachingEnabled: !disableCaching) {
    case .success(let module, let warnings, let entryPoints):
        let moduleHandle = wgslHandleTable.insert(.module(module))
        writer.writeU64(moduleHandle)
        writer.writeU32(0) // errors
        writer.writeU32(UInt32(warnings.count))
        for w in warnings {
            writer.writeDiagnostic(w)
        }
        writer.writeU32(UInt32(entryPoints.count))
        for ep in entryPoints {
            writer.writeString(ep.originalName)
            writer.writeU8(ep.stage.rawValue)
            writer.writeU32(ep.clipDistancesCount)
            writer.writeU32(ep.builtinFlags)
            writer.writeU32(UInt32(ep.locations.count))
            for loc in ep.locations {
                writer.writeU8(loc.kind.rawValue)
                writer.writeU32(loc.location)
                writer.writeU8(loc.primitiveKind.rawValue)
                writer.writeU8(loc.vectorSize)
                writer.writeBool(loc.interpolation != nil)
                writer.writeU8(loc.interpolation?.type.rawValue ?? 0)
                writer.writeU8(loc.interpolation?.sampling.rawValue ?? 0)
            }
        }
    case .failure(let failed):
        writer.writeU64(0) // moduleHandle = null
        writer.writeU32(UInt32(failed.errors.count))
        for e in failed.errors {
            writer.writeDiagnostic(e)
        }
        writer.writeU32(UInt32(failed.warnings.count))
        for w in failed.warnings {
            writer.writeDiagnostic(w)
        }
        writer.writeU32(0) // entryPoints
    }
    return wgslHandleTable.insert(.bytes(writer.bytes))
}

@c(wgslSwiftModulePrepare)
internal func wgslSwiftModulePrepare(_ moduleHandle: UInt64, _ requestBytesHandle: UInt64) -> UInt64 {
    guard case .module(let compiled) = wgslHandleTable.get(moduleHandle),
        case .bytes(let reqBytes) = wgslHandleTable.get(requestBytesHandle)
    else { return 0 }

    var reader = WGSLByteReader(bytes: reqBytes)
    let reqCount = Int(reader.readU32())
    var requests: [WGSLPrepareRequest] = []
    requests.reserveCapacity(reqCount)
    for _ in 0..<reqCount {
        let name = reader.readString()
        let hasLayout = reader.readBool()
        let groupCount = Int(reader.readU32())
        if !hasLayout {
            requests.append(WGSLPrepareRequest(entryPointName: name, bindGroupLayouts: nil))
            continue
        }
        var bgls: [WGSLBindGroupLayout] = []
        bgls.reserveCapacity(groupCount)
        for _ in 0..<groupCount {
            let group = reader.readU32()
            let entryCount = Int(reader.readU32())
            var entries: [WGSLBindGroupLayoutEntry] = []
            entries.reserveCapacity(entryCount)
            for _ in 0..<entryCount {
                entries.append(readBindGroupLayoutEntry(&reader))
            }
            bgls.append(WGSLBindGroupLayout(group: group, entries: entries))
        }
        requests.append(WGSLPrepareRequest(entryPointName: name, bindGroupLayouts: bgls))
    }

    var writer = WGSLByteWriter(capacity: 512)
    switch compiled.prepare(requests: requests) {
    case .success(let prepared, let eps, let updates):
        let prepHandle = wgslHandleTable.insert(.prepared(prepared))
        writer.writeU64(prepHandle)
        writer.writeBool(false) // hasError
        writer.writeU32(UInt32(updates.count))
        for u in updates {
            writer.writeU32(u.layoutIndex)
            writer.writeU32(u.groupIndex)
            writer.writeU32(u.entryIndex)
            writer.writeU64(u.newMinBindingSize)
        }
        writer.writeU32(UInt32(eps.count))
        for ep in eps {
            writer.writeString(ep.originalName)
            writer.writeString(ep.mangledName)
            switch ep.typedEntryPoint {
            case .vertex(let inv):
                writer.writeU8(ShaderStage.vertex.rawValue)
                writer.writeBool(inv)
                writer.writeU32(0)
                writer.writeU32(0)
                writer.writeU32(0)
            case .fragment:
                writer.writeU8(ShaderStage.fragment.rawValue)
                writer.writeBool(false)
                writer.writeU32(0)
                writer.writeU32(0)
                writer.writeU32(0)
            case .compute(let w, let h, let d):
                writer.writeU8(ShaderStage.compute.rawValue)
                writer.writeBool(false)
                writer.writeU32(w)
                writer.writeU32(h)
                writer.writeU32(d)
            }
            writer.writeU64(ep.sizeForWorkgroupVariables)
            writer.writeU64(ep.bindingCount)
            writer.writeU64(ep.requiredImmediateSlots)
            writer.writeU32(ep.immediateSize)
            writer.writeBool(ep.usesInvariant)
            writer.writeBool(ep.usesWorkgroupIndex)
            writer.writeBool(ep.usesGlobalInvocationIndex)
            let specSorted = ep.specializationConstants.sorted(by: { $0.key < $1.key })
            writer.writeU32(UInt32(specSorted.count))
            for (k, info) in specSorted {
                writer.writeString(k)
                writer.writeString(info.mangledName)
                writer.writeU8(info.type.rawValue)
            }
            writer.writeBool(ep.defaultLayout != nil)
            let groups = ep.defaultLayout ?? []
            writer.writeU32(UInt32(groups.count))
            for grp in groups {
                writer.writeU32(grp.group)
                writer.writeU32(UInt32(grp.entries.count))
                for e in grp.entries {
                    writeBindGroupLayoutEntry(e, to: &writer)
                }
            }
        }
    case .failure(let err):
        writer.writeU64(0)
        writer.writeBool(true)
        writer.writeDiagnostic(err)
    }
    return wgslHandleTable.insert(.bytes(writer.bytes))
}

@c(wgslSwiftPreparedGenerate)
internal func wgslSwiftPreparedGenerate(_ preparedHandle: UInt64, _ requestBytesHandle: UInt64) -> UInt64 {
    guard case .prepared(let prepared) = wgslHandleTable.get(preparedHandle),
        case .bytes(let reqBytes) = wgslHandleTable.get(requestBytesHandle)
    else { return 0 }

    var reader = WGSLByteReader(bytes: reqBytes)
    let appleGPUFamily = reader.readU32()
    let shaderValidationEnabled = reader.readBool()
    let usesInvariant = reader.readBool()
    let applySampleMask = reader.readBool()
    let constants = readConstantsMap(&reader)

    let deviceState = WGSLDeviceState(
        appleGPUFamily: appleGPUFamily,
        shaderValidationEnabled: shaderValidationEnabled,
        usesInvariant: usesInvariant,
        applySampleMask: applySampleMask
    )

    var writer = WGSLByteWriter(capacity: 1024)
    switch prepared.generate(constants: constants, deviceState: deviceState) {
    case .success(let mslUTF8, let resolved):
        writer.writeBool(true)
        writer.writeBytes(mslUTF8)
        writeConstantsMap(resolved, to: &writer)
    case .failure(let err):
        writer.writeBool(false)
        writer.writeDiagnostic(err)
    }
    return wgslHandleTable.insert(.bytes(writer.bytes))
}

@c(wgslSwiftModuleEvaluateWorkgroupSize)
internal func wgslSwiftModuleEvaluateWorkgroupSize(
    _ moduleHandle: UInt64,
    _ widthExprId: UInt32,
    _ heightExprId: UInt32,
    _ depthExprId: UInt32,
    _ constantsBytesHandle: UInt64
) -> UInt64 {
    guard case .module(let compiled) = wgslHandleTable.get(moduleHandle) else { return 0 }
    let constants: [String: WGSLConstantValue]
    if case .bytes(let raw) = wgslHandleTable.get(constantsBytesHandle) {
        var reader = WGSLByteReader(bytes: raw)
        constants = readConstantsMap(&reader)
    } else {
        constants = [:]
    }
    var writer = WGSLByteWriter(capacity: 32)
    if let size = compiled.evaluateWorkgroupSize(
        widthExprID: widthExprId,
        heightExprID: heightExprId,
        depthExprID: depthExprId,
        constants: constants
    ) {
        writer.writeBool(true)
        writer.writeI64(size.width)
        writer.writeI64(size.height)
        writer.writeI64(size.depth)
    } else {
        writer.writeBool(false)
        writer.writeI64(0)
        writer.writeI64(0)
        writer.writeI64(0)
    }
    return wgslHandleTable.insert(.bytes(writer.bytes))
}

@c(wgslSwiftModuleMemoryFootprint)
internal func wgslSwiftModuleMemoryFootprint(_ moduleHandle: UInt64) -> UInt64 {
    guard case .module(let compiled) = wgslHandleTable.get(moduleHandle) else { return 0 }
    return UInt64(compiled.memoryFootprint)
}

@c(wgslSwiftModuleContainsOverride)
internal func wgslSwiftModuleContainsOverride(_ moduleHandle: UInt64, _ keyBytesHandle: UInt64) -> Bool {
    guard case .module(let compiled) = wgslHandleTable.get(moduleHandle),
        case .bytes(let keyBytes) = wgslHandleTable.get(keyBytesHandle)
    else { return false }
    return compiled.containsOverride(String(decoding: keyBytes, as: UTF8.self))
}
