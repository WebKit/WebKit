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

internal import Darwin
internal import Foundation
internal import Metal
internal import Synchronization
internal import WebGPU_Internal.CommandEncoder
internal import WebGPU_Internal.CxxBridging
internal import WebGPU_Internal.Device
internal import WebGPU_Internal.QuerySet
internal import WebGPU_Private.WebGPUCpp
internal import wtf

private struct FreeByteRange: Sendable {
    var begin: UInt32
    var end: UInt32
}

// MTLCounterSampleBuffer is thread-safe in Metal but not annotated NS_SWIFT_SENDABLE in the SDK header.
private struct CounterSampleBufferBox: @unchecked Sendable {
    let value: any MTLCounterSampleBuffer
}

private struct SwiftQuerySetCounterPoolState: Sendable {
    static let maxCounterSampleBuffers = 32
    static let maxSampleBufferSize: UInt32 = 32 * 1024

    var buffers: [CounterSampleBufferBox?] = Array(repeating: nil, count: maxCounterSampleBuffers)
    var freeRanges: [[FreeByteRange]] = Array(repeating: [], count: maxCounterSampleBuffers)

    mutating func addAndCompactRange(_ range: FreeByteRange, inSlot slot: Int) {
        guard range.begin < range.end else { return }
        var ranges = freeRanges[slot]
        ranges.append(range)
        ranges.sort { $0.begin < $1.begin }
        var compacted: [FreeByteRange] = []
        compacted.reserveCapacity(ranges.count)
        for r in ranges {
            if let last = compacted.last, r.begin <= last.end {
                compacted[compacted.count - 1].end = max(last.end, r.end)
            } else {
                compacted.append(r)
            }
        }
        freeRanges[slot] = compacted
    }
}

private let swiftQuerySetPool = Mutex<SwiftQuerySetCounterPoolState>(SwiftQuerySetCounterPoolState())

@_expose(Cxx)
func querySetCounterSampleBufferWithOffsetForDevice(
    _ sampleCount: UInt,
    device: WebGPU.Metal.Device
) -> WebGPU.Metal.QuerySet.CounterSampleBuffer {
    let maxSampleBufferSize = SwiftQuerySetCounterPoolState.maxSampleBufferSize
    let maxSampleCount = UInt(maxSampleBufferSize) / UInt(MemoryLayout<UInt64>.size)
    guard sampleCount <= maxSampleCount else {
        return WebGPU.Metal.QuerySet.CounterSampleBuffer(buffer: nil, offset: 0, allocatedInSwiftPool: false)
    }
    let sampleCountInBytes = UInt32(sampleCount) * UInt32(MemoryLayout<UInt64>.size)
    let counterSet = device.timestampCounterSet()
    let mtlDevice = device.device()

    let allocated: (CounterSampleBufferBox?, UInt32) = swiftQuerySetPool.withLock { pool in
        for i in 0..<SwiftQuerySetCounterPoolState.maxCounterSampleBuffers {
            if let existingBuffer = pool.buffers[i] {
                var newRanges: [FreeByteRange] = []
                newRanges.reserveCapacity(pool.freeRanges[i].count)
                var allocatedOffset: UInt32? = nil

                for r in pool.freeRanges[i] {
                    if allocatedOffset == nil && r.end - r.begin >= sampleCountInBytes {
                        let remainderBegin = r.begin + sampleCountInBytes
                        if remainderBegin < r.end {
                            newRanges.append(FreeByteRange(begin: remainderBegin, end: r.end))
                        }
                        allocatedOffset = r.begin
                    } else {
                        newRanges.append(r)
                    }
                }

                if let offset = allocatedOffset {
                    pool.freeRanges[i] = newRanges
                    let sampleOffset = offset / UInt32(MemoryLayout<UInt64>.size)
                    precondition(sampleOffset < 4096)
                    return (existingBuffer, sampleOffset)
                }
                continue
            }

            let desc = MTLCounterSampleBufferDescriptor()
            desc.sampleCount = Int(maxSampleBufferSize) / MemoryLayout<UInt64>.size
            desc.storageMode = .shared
            desc.counterSet = counterSet

            guard let mtlDevice,
                let newBuffer = try? mtlDevice.makeCounterSampleBuffer(descriptor: desc)
            else {
                return (nil, 0)
            }

            let boxed = CounterSampleBufferBox(value: newBuffer)
            pool.buffers[i] = boxed
            if sampleCountInBytes < maxSampleBufferSize {
                pool.freeRanges[i] = [FreeByteRange(begin: sampleCountInBytes, end: maxSampleBufferSize)]
            } else {
                pool.freeRanges[i] = []
            }
            return (boxed, 0)
        }

        return (nil, 0)
    }

    return WebGPU.Metal.QuerySet.CounterSampleBuffer(
        buffer: allocated.0?.value,
        offset: allocated.1,
        allocatedInSwiftPool: allocated.0 != nil
    )
}

@_expose(Cxx)
func querySetDestroyCounterSampleBuffer(
    _ sampleBuffer: (any MTLCounterSampleBuffer)?,
    offset sampleOffset: UInt32,
    count sampleCount: UInt32
) {
    guard let sampleBuffer else {
        return
    }
    let maxSampleCount = SwiftQuerySetCounterPoolState.maxSampleBufferSize / UInt32(MemoryLayout<UInt64>.size)
    guard sampleOffset < maxSampleCount, sampleCount <= maxSampleCount - sampleOffset else {
        return
    }

    let targetID = ObjectIdentifier(sampleBuffer)
    let sampleCountInBytes = sampleCount * UInt32(MemoryLayout<UInt64>.size)
    let offsetInBytes = sampleOffset * UInt32(MemoryLayout<UInt64>.size)
    let endOffset = offsetInBytes + sampleCountInBytes
    swiftQuerySetPool.withLock { pool in
        for i in 0..<SwiftQuerySetCounterPoolState.maxCounterSampleBuffers {
            guard let buf = pool.buffers[i]?.value, ObjectIdentifier(buf) == targetID else { continue }
            pool.addAndCompactRange(FreeByteRange(begin: offsetInBytes, end: endOffset), inSlot: i)
        }
    }
}

@_expose(Cxx)
func deviceCreateQuerySet(
    _ device: WebGPU.Metal.Device,
    descriptor: WebGPU.QuerySetDescriptor
) -> CxxBridging.RefQuerySet {
    let count = descriptor.count
    let maxCountAllowed: UInt32 = 4096
    if count > maxCountAllowed || !device.isValid() {
        device.generateAValidationError(Swift.String("GPUQuerySetDescriptor.count must be <= 4096"))
        return WebGPU.Metal.QuerySet.createInvalid(device)
    }

    switch descriptor.type {
    case .Timestamp:
        device.ensureTimestampCoarseningParameters()
        #if targetEnvironment(simulator) && arch(arm64)
        if device.timestampCounterSet() == nil {
            let buffer = device.safeCreateBuffer(UInt(count) * UInt(MemoryLayout<UInt64>.size), .shared, false, .defaultCache, .default)
            buffer?.label = CxxBridging.convertWTFStringToNSString(descriptor.label)
            return WebGPU.Metal.QuerySet.create(buffer, count, .Timestamp, device)
        }
        #endif
        let querySetWithOffset = querySetCounterSampleBufferWithOffsetForDevice(UInt(count), device: device)
        if querySetWithOffset.buffer == nil {
            return WebGPU.Metal.QuerySet.createInvalid(device)
        }
        return WebGPU.Metal.QuerySet.createWithCounterSampleBuffer(querySetWithOffset, count, .Timestamp, device)

    case .Occlusion:
        let buffer = device.safeCreateBuffer(UInt(count) * UInt(MemoryLayout<UInt64>.size), .private, false, .defaultCache, .default)
        buffer?.label = CxxBridging.convertWTFStringToNSString(descriptor.label)
        return WebGPU.Metal.QuerySet.create(buffer, count, .Occlusion, device)

    @unknown default:
        preconditionFailure("Unknown WebGPU.QueryType")
    }
}

@_expose(Cxx)
func querySetDestroy(_ querySet: WebGPU.Metal.QuerySet) {
    querySet.destroySwift()
}

@_expose(Cxx)
func querySetSetLabel(_ querySet: WebGPU.Metal.QuerySet, label: NSString?) {
    querySet.setLabelSwift(label)
}

@_expose(Cxx)
func querySetSetCommandEncoder(_ querySet: WebGPU.Metal.QuerySet, commandEncoder: WebGPU.Metal.CommandEncoder) {
    querySet.setCommandEncoderSwift(commandEncoder)
}

@_expose(Cxx)
func querySetWriteCPUTimestamp(_ querySet: WebGPU.Metal.QuerySet, queryIndex: UInt32) {
    querySet.writeCPUTimestampSwift(queryIndex: queryIndex)
}

extension WebGPU.Metal.QuerySet {
    func setLabelSwift(_ label: NSString?) {
        m_visibilityBuffer?.label = label as Swift.String?
    }

    func destroySwift() {
        m_destroyed = true
        if let buffer = m_timestampBufferWithOffset.buffer {
            if m_timestampBufferWithOffset.allocatedInSwiftPool {
                querySetDestroyCounterSampleBuffer(buffer, offset: m_timestampBufferWithOffset.offset, count: m_count)
            } else {
                WebGPU.Metal.QuerySet.destroyCppCounterSampleBuffer(buffer, m_timestampBufferWithOffset.offset, m_count)
            }
        }
        m_visibilityBuffer = nil
        m_timestampBufferWithOffset.buffer = nil
        m_timestampBufferWithOffset.allocatedInSwiftPool = false
        invalidateCommandEncoders()
    }

    func setCommandEncoderSwift(_ commandEncoder: WebGPU.Metal.CommandEncoder) {
        trackInCommandEncoder(commandEncoder)
        commandEncoder.addBuffer(m_visibilityBuffer)
        commandEncoder.addBuffer(m_timestampBufferWithOffset.buffer)
        if isDestroyed() {
            commandEncoder.makeSubmitInvalid()
        }
    }

    func writeCPUTimestampSwift(queryIndex: UInt32) {
        guard let buffer = m_visibilityBuffer,
            queryIndex < m_count,
            m_type.value == .Timestamp
        else {
            return
        }
        buffer.writeElement(clock_gettime_nsec_np(CLOCK_UPTIME_RAW), at: Int(queryIndex))
    }
}
