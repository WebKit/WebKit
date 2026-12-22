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
internal import WebGPU_Internal.CommandBuffer
internal import WebGPU_Internal.CommandEncoder
internal import WebGPU_Internal.Device
internal import WebGPU_Internal.Queue

@_expose(Cxx)
func commandBufferSetLabel(_ commandBuffer: WebGPU.Metal.CommandBuffer, label: NSString?) {
    commandBuffer.setLabelSwift(label)
}

@_expose(Cxx)
func commandBufferMakeInvalid(_ commandBuffer: WebGPU.Metal.CommandBuffer, lastError: NSString?) {
    commandBuffer.makeInvalidSwift(lastError)
}

@_expose(Cxx)
func commandBufferPreCommitHandler(_ commandBuffer: WebGPU.Metal.CommandBuffer) -> Bool {
    commandBuffer.preCommitHandlerSwift()
}

@_expose(Cxx)
func commandBufferPostCommitHandler(_ commandBuffer: WebGPU.Metal.CommandBuffer) {
    commandBuffer.postCommitHandlerSwift()
}

@_expose(Cxx)
func commandBufferWaitForCompletion(_ commandBuffer: WebGPU.Metal.CommandBuffer) -> Bool {
    commandBuffer.waitForCompletionSwift()
}

extension WebGPU.Metal.CommandBuffer {
    private func retainTimestampsForOneUpdateLoopSwift() {
        // Workaround for rdar://143905417
        if let encoder = rawCommandEncoder() {
            m_device.ptr().getQueue().ptr().retainTimestampsForOneUpdate(encoder.timestampBuffers())
        }
    }

    func setLabelSwift(_ label: NSString?) {
        m_commandBuffer?.label = label as Swift.String?
    }

    func makeInvalidSwift(_ lastError: NSString?) {
        guard let mtlCommandBuffer = m_commandBuffer else {
            return
        }
        if mtlCommandBuffer.status.rawValue >= MTLCommandBufferStatus.enqueued.rawValue {
            return
        }

        m_lastErrorString = lastError
        let queue = m_device.ptr().getQueue().ptr()
        queue.removeMTLCommandBuffer(mtlCommandBuffer)
        retainTimestampsForOneUpdateLoopSwift()
        releasePriorCommandBuffers()
        m_commandBuffer = nil
        m_cachedCommandBuffer = nil
        if let encoder = rawCommandEncoder() {
            encoder.clearTracking()
            queue.discardProvisionalTextureClears(encoder.uniqueId())
        }
        clearCommandEncoder()
        clearCommitHandlers()
    }

    func preCommitHandlerSwift() -> Bool {
        let queue = m_device.ptr().getQueue().ptr()
        if let encoder = rawCommandEncoder() {
            queue.resolveProvisionalTextureClears(.init(encoder.uniqueId()))
            return runPreCommitHandlers(encoder)
        }
        queue.resolveProvisionalTextureClears()
        clearPreCommitHandlers()
        return true
    }

    func postCommitHandlerSwift() {
        runPostCommitHandlers()
    }

    func waitForCompletionSwift() -> Bool {
        m_device.ptr().getQueue().ptr().flushDeferredCommits()
        if let cached = m_cachedCommandBuffer {
            switch cached.status {
            case .enqueued, .committed, .scheduled:
                return waitForCompletionSemaphore()
            default:
                break
            }
        }
        return true
    }
}
