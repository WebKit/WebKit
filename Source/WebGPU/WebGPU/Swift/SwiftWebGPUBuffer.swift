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

// swift-format-ignore-file: AllPublicDeclarationsHaveDocumentation

internal import Foundation
internal import Metal
internal import Synchronization

// MARK: - SwiftWebGPUBuffer

public final class SwiftWebGPUBuffer: Sendable {
    enum InternalState: Sendable {
        case unmapped
        case mappingPending
        case mapped
        case mappedAtCreation
        case destroyed
    }

    struct BufferMutableState: Sendable {
        weak var deviceRef: SwiftWebGPUDevice?
        var state: InternalState
        var mapMode: SwiftMapMode = []
        var mappingBegin: UInt64 = 0
        var mappingEnd: UInt64 = 0
        var mappedRanges: [(UInt64, UInt64)] = []
        var initialized: Bool = false
        var mtlBuffer: SendableMetalRef<any MTLBuffer>?
        var pendingMapCallback: (@Sendable (Bool) -> Void)?
        var trackedAllocationSize: UInt64 = 0
    }

    let memoryTracker: SwiftBufferMemoryTracker
    let usage: SwiftBufferUsage
    public let size: UInt64
    public let isValid: Bool
    private let lock: Mutex<BufferMutableState>

    var deviceRef: SwiftWebGPUDevice? {
        lock.withLock { $0.deviceRef }
    }

    private init(
        device: SwiftWebGPUDevice,
        mtlBuffer: (any MTLBuffer)?,
        size: UInt64,
        usage: SwiftBufferUsage,
        initialState: InternalState,
        isValid: Bool,
        trackedAllocationSize: UInt64 = 0
    ) {
        self.memoryTracker = device.bufferMemoryTracker
        self.usage = usage
        self.size = size
        self.isValid = isValid
        var initial = BufferMutableState(
            deviceRef: device,
            state: initialState,
            mtlBuffer: mtlBuffer.map(SendableMetalRef.init),
            trackedAllocationSize: trackedAllocationSize
        )
        // Metal's MTLDevice.makeBuffer(length:options:) allocates zero-initialized memory,
        // matching C++ Buffer.mm without lazily clearing buffers after GPU shader writes.
        initial.initialized = (mtlBuffer != nil)
        if initialState == .mappedAtCreation {
            initial.mappingBegin = 0
            initial.mappingEnd = size
        }
        self.lock = Mutex(initial)
    }

    deinit {
        let freedBytes: UInt64 = lock.withLock { state in
            let bytes = state.trackedAllocationSize
            state.trackedAllocationSize = 0
            return bytes
        }
        memoryTracker.didFree(freedBytes)
    }

    static func createInvalid(device: SwiftWebGPUDevice) -> SwiftWebGPUBuffer {
        SwiftWebGPUBuffer(device: device, mtlBuffer: nil, size: 0, usage: [], initialState: .unmapped, isValid: false)
    }

    static func create(
        device: SwiftWebGPUDevice,
        label: String,
        usage: SwiftBufferUsage,
        size: UInt64,
        mappedAtCreation: Bool
    ) -> SwiftWebGPUBuffer {
        if device.isLost() || device.isDestroyed {
            return createInvalid(device: device)
        }
        if usage.isEmpty || usage.contains(.invalid) {
            device.generateValidationError("GPUBufferDescriptor: invalid buffer usage")
            return createInvalid(device: device)
        }
        let allowedMapRead: SwiftBufferUsage = [.mapRead, .copyDestination]
        if usage.contains(.mapRead) && !usage.isSubset(of: allowedMapRead) {
            device.generateValidationError("GPUBufferDescriptor: MapRead can only be combined with CopyDestination")
            return createInvalid(device: device)
        }
        let allowedMapWrite: SwiftBufferUsage = [.mapWrite, .copySource]
        if usage.contains(.mapWrite) && !usage.isSubset(of: allowedMapWrite) {
            device.generateValidationError("GPUBufferDescriptor: MapWrite can only be combined with CopySource")
            return createInvalid(device: device)
        }
        if mappedAtCreation && (size % 4) != 0 {
            device.generateValidationError("GPUBufferDescriptor: mappedAtCreation size must be a multiple of 4")
            return createInvalid(device: device)
        }
        if size > device.limitsValue.maxBufferSize {
            device.generateValidationError("GPUBufferDescriptor: size exceeds maxBufferSize")
            return createInvalid(device: device)
        }

        let pageSize: UInt64 = 16384
        let rawSize = max(size, 1)
        let reservedSize = ((rawSize &+ (pageSize - 1)) / pageSize) * pageSize
        let tracker = device.bufferMemoryTracker
        if !tracker.tryAllocate(reservedSize, limit: device.maxTotalBufferSize()) {
            device.generateOutOfMemoryError("GPUBuffer: Allocation failure.")
            return createInvalid(device: device)
        }

        let needsCPUAccess = mappedAtCreation || usage.contains(.mapRead) || usage.contains(.mapWrite)
        let options: MTLResourceOptions =
            (device.mtlDevice.hasUnifiedMemory || needsCPUAccess) ? .storageModeShared : .storageModePrivate
        let allocSize = max(Int(size), 4)
        guard let mtlBuffer = device.mtlDevice.makeBuffer(length: allocSize, options: options) else {
            tracker.didFree(reservedSize)
            device.generateOutOfMemoryError("GPUBuffer: Metal buffer allocation failed")
            return createInvalid(device: device)
        }
        let allocatedSize = max(reservedSize, UInt64(mtlBuffer.allocatedSize))
        if allocatedSize > reservedSize {
            tracker.didAllocate(allocatedSize - reservedSize)
        }
        if !label.isEmpty {
            mtlBuffer.label = label
        }
        let initialState: InternalState = mappedAtCreation ? .mappedAtCreation : .unmapped
        return SwiftWebGPUBuffer(
            device: device,
            mtlBuffer: mtlBuffer,
            size: size,
            usage: usage,
            initialState: initialState,
            isValid: true,
            trackedAllocationSize: allocatedSize
        )
    }

    var mtlBuffer: (any MTLBuffer)? {
        lock.withLock { $0.mtlBuffer }?.value
    }

    var isDestroyed: Bool {
        lock.withLock { $0.state == .destroyed }
    }

    var mapStateEnum: SwiftBufferMapState {
        lock.withLock { state in
            switch state.state {
            case .mapped, .mappedAtCreation: .mapped
            case .mappingPending: .pending
            case .unmapped, .destroyed: .unmapped
            }
        }
    }

    public func markInitialized() {
        lock.withLock { $0.initialized = true }
    }

    func ensureInitialized(on commandEncoder: SwiftWebGPUCommandEncoder) {
        let needsClear = lock.withLock { state -> Bool in
            if state.initialized || state.state == .destroyed || state.mtlBuffer == nil {
                return false
            }
            state.initialized = true
            return true
        }
        if needsClear, let buf = mtlBuffer {
            commandEncoder.clearMTLBuffer(buf, range: 0..<buf.length)
        }
    }

    public func device() -> SwiftWebGPUDevice? {
        deviceRef
    }

    public func usageRaw() -> UInt16 {
        usage.rawValue
    }

    public func mapStateRaw() -> UInt8 {
        mapStateEnum.rawValue
    }

    public func setLabel(_ label: String) {
        lock.withLock { $0.mtlBuffer?.value.label = label }
    }

    public func mapAsync(
        modeRaw: UInt8,
        offset: UInt64,
        hasSize: Bool,
        size reqSize: UInt64,
        completion: @escaping @Sendable (Bool) -> Void
    ) {
        guard let device = deviceRef else {
            completion(false)
            return
        }
        let resolvedSize: UInt64
        if hasSize {
            resolvedSize = reqSize
        } else if offset <= size {
            resolvedSize = size - offset
        } else {
            device.generateValidationError("GPUBuffer.mapAsync: offset out of range")
            device.instanceRef?.scheduleWork { completion(false) }
            return
        }

        let validationError: String? = lock.withLock { state in
            if !isValid || state.state == .destroyed {
                return "GPUBuffer.mapAsync: buffer is invalid or destroyed"
            }
            if (offset % 8) != 0 {
                return "GPUBuffer.mapAsync: offset is not a multiple of 8"
            }
            if (resolvedSize % 4) != 0 {
                return "GPUBuffer.mapAsync: size is not a multiple of 4"
            }
            let (end, overflow) = offset.addingReportingOverflow(resolvedSize)
            if overflow || end > size {
                return "GPUBuffer.mapAsync: range out of bounds"
            }
            if state.state != .unmapped {
                return "GPUBuffer.mapAsync: buffer is not unmapped"
            }
            let mode = SwiftMapMode(rawValue: modeRaw)
            if mode != .read && mode != .write {
                return "GPUBuffer.mapAsync: invalid map mode"
            }
            if mode == .read && !usage.contains(.mapRead) {
                return "GPUBuffer.mapAsync: missing MapRead usage"
            }
            if mode == .write && !usage.contains(.mapWrite) {
                return "GPUBuffer.mapAsync: missing MapWrite usage"
            }
            state.state = .mappingPending
            state.mapMode = mode
            state.mappingBegin = offset
            state.mappingEnd = end
            state.pendingMapCallback = completion
            return nil
        }

        if let validationError {
            device.generateValidationError(validationError)
            device.instanceRef?.scheduleWork { completion(false) }
            return
        }

        device.defaultQueue.onSubmittedWorkDone { [weak self] _ in
            guard let self else {
                completion(false)
                return
            }
            let cb: ((Bool) -> Void)? = self.lock.withLock { state in
                guard state.state == .mappingPending else {
                    return nil
                }
                state.state = .mapped
                let saved = state.pendingMapCallback
                state.pendingMapCallback = nil
                return saved
            }
            cb?(true)
        }
    }

    public func validateAndRegisterMappedRange(offset: UInt64, hasSize: Bool, size reqSize: UInt64) -> (offset: UInt64, length: UInt64)? {
        let resolvedSize: UInt64
        if hasSize {
            resolvedSize = reqSize
        } else if offset <= size {
            resolvedSize = size - offset
        } else {
            return nil
        }

        return lock.withLock { state in
            guard isValid, state.state == .mapped || state.state == .mappedAtCreation else {
                return nil
            }
            guard (offset % 8) == 0, (resolvedSize % 4) == 0 else {
                return nil
            }
            let (end, overflow) = offset.addingReportingOverflow(resolvedSize)
            guard !overflow, offset >= state.mappingBegin, end <= state.mappingEnd else {
                return nil
            }
            for (rStart, rEnd) in state.mappedRanges where offset < rEnd && rStart < end {
                return nil
            }
            state.mappedRanges.append((offset, end))
            guard let buf = state.mtlBuffer?.value, buf.storageMode != .private, buf.storageMode != .memoryless,
                Int(end) <= buf.length
            else {
                return (0, 0)
            }
            return (offset, resolvedSize)
        }
    }

    func metalBufferForMappedAccess() -> (any MTLBuffer)? {
        let ref: SendableMetalRef<any MTLBuffer>? = lock.withLock { state in
            guard isValid, state.state != .destroyed, let bufRef = state.mtlBuffer,
                bufRef.value.storageMode != .private, bufRef.value.storageMode != .memoryless
            else {
                return nil
            }
            return bufRef
        }
        return ref?.value
    }

    public func mappedBufferLength() -> UInt64 {
        guard let mtl = metalBufferForMappedAccess() else { return 0 }
        return UInt64(mtl.length)
    }

    public func readMappedBytes(offset: UInt64, length: UInt64) -> [UInt8]? {
        guard let mtl = metalBufferForMappedAccess() else { return nil }
        let (end, overflow) = offset.addingReportingOverflow(length)
        guard !overflow, end <= UInt64(mtl.length) else { return nil }
        let count = Int(length)
        guard count > 0 else { return [] }
        let start = Int(offset)
        return mtl.withTypedContents(as: UInt8.self) { span in
            var result = [UInt8](repeating: 0, count: count)
            for i in 0..<count {
                result[i] = span[start &+ i]
            }
            return result
        }
    }

    public func writeMappedBytes(_ source: Span<UInt8>, offset: UInt64) -> Bool {
        guard let mtl = metalBufferForMappedAccess() else { return false }
        let (end, overflow) = offset.addingReportingOverflow(UInt64(source.count))
        guard !overflow, end <= UInt64(mtl.length) else { return false }
        if source.count > 0 {
            mtl.copyFromSpan(source, offset: Int(offset))
        }
        markInitialized()
        return true
    }

    public func writeMappedBytes(_ bytes: [UInt8], offset: UInt64) -> Bool {
        writeMappedBytes(bytes.span, offset: offset)
    }

    public func unmap() {
        let pendingCB: (@Sendable (Bool) -> Void)? = lock.withLock { state in
            guard isValid, state.state != .destroyed else { return nil }
            let cb = state.pendingMapCallback
            state.pendingMapCallback = nil
            state.state = .unmapped
            state.mappingBegin = 0
            state.mappingEnd = 0
            state.mappedRanges.removeAll()
            return cb
        }
        if let pendingCB {
            if let instance = deviceRef?.instanceRef {
                instance.scheduleWork { pendingCB(false) }
            } else {
                pendingCB(false)
            }
        }
    }

    public func destroy() {
        let (pendingCB, freedBytes): ((@Sendable (Bool) -> Void)?, UInt64) = lock.withLock { state in
            let cb = state.pendingMapCallback
            let bytes = state.trackedAllocationSize
            state.trackedAllocationSize = 0
            state.pendingMapCallback = nil
            state.state = .destroyed
            state.mtlBuffer = nil
            state.mappingBegin = 0
            state.mappingEnd = 0
            state.mappedRanges.removeAll()
            return (cb, bytes)
        }
        memoryTracker.didFree(freedBytes)
        if let pendingCB {
            if let instance = deviceRef?.instanceRef {
                instance.scheduleWork { pendingCB(false) }
            } else {
                pendingCB(false)
            }
        }
    }
}
