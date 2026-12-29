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
internal import WebGPU_Private.WebGPUCpp

#if WTF_PLATFORM_MAC || WTF_PLATFORM_MACCATALYST
#if hasAttribute(diagnose)
@diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses MTLDevice.isLowPower for macOS power preference")
#endif
private func deviceIsLowPower(_ device: any MTLDevice) -> Bool {
    device.isLowPower
}
#endif

@_expose(Cxx)
func instanceSelectPreferredDevice(
    _ devices: NSArray,
    hasPowerPreference: Bool,
    powerPreference: WebGPU.PowerPreference
) -> (any MTLDevice)? {
    guard let mtlDevices = devices as? [any MTLDevice], !mtlDevices.isEmpty else {
        return nil
    }
    if !hasPowerPreference {
        return mtlDevices.first
    }
    #if WTF_PLATFORM_MAC || WTF_PLATFORM_MACCATALYST
    switch powerPreference {
    case .LowPower:
        if let lowPower = mtlDevices.first(where: { deviceIsLowPower($0) }) {
            return lowPower
        }
        return mtlDevices.first
    case .HighPerformance:
        if let highPerf = mtlDevices.first(where: { !deviceIsLowPower($0) }) {
            return highPerf
        }
        return mtlDevices.first
    @unknown default:
        return mtlDevices.first
    }
    #else
    return mtlDevices.first
    #endif
}
