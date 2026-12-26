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
internal import WebGPU_Internal.Device
internal import WebGPU_Internal.RenderBundleEncoder
internal import WebGPU_Private.WebGPUCpp

@_expose(Cxx)
func renderBundleEncoderValidateSetImmediates(
    _ encoder: WebGPU.Metal.RenderBundleEncoder,
    rangeOffset: UInt32,
    dataSize: UInt
) -> NSString? {
    encoder.validateSetImmediatesSwift(rangeOffset: rangeOffset, dataSize: dataSize)
}

extension WebGPU.Metal.RenderBundleEncoder {
    func validateSetImmediatesSwift(rangeOffset: UInt32, dataSize: UInt) -> NSString? {
        let (endOffset, overflow) = UInt64(rangeOffset).addingReportingOverflow(UInt64(dataSize))
        let maxImmediateSize = m_device.ptr().limitsCopy().maxImmediateSize
        if (rangeOffset % 4) != 0 || (dataSize % 4) != 0 || overflow || endOffset > UInt64(maxImmediateSize) {
            return "GPURenderBundleEncoder.setImmediates: invalid rangeOffset or contentSize"
        }
        return nil
    }
}
