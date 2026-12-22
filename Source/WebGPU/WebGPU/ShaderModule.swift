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

private final class SwiftCompileOptionsCache: @unchecked Sendable {
    let lock = NSLock()
    var initialized = false
    var requireSafeMath = false
    var mathMode: MTLMathMode = .relaxed
    var mathFunctions: MTLMathFloatingPointFunctions = .fast
    var optionsByKey: [UInt64: MTLCompileOptions] = [:]

    func options(appleGPUFamily: UInt32, usesInvariant: Bool) -> MTLCompileOptions {
        lock.lock()
        defer { lock.unlock() }

        if !initialized {
            let defaults = UserDefaults.standard
            requireSafeMath = defaults.bool(forKey: "WebKitWebGPUEnableSafeMath")
            mathMode = (requireSafeMath || defaults.bool(forKey: "WebKitWebGPUEnableSafeMathMode")) ? .safe : .relaxed
            mathFunctions = (requireSafeMath || defaults.bool(forKey: "WebKitWebGPUEnablePrecisionMathFunctions")) ? .precise : .fast
            initialized = true
        }

        let cacheKey = (UInt64(appleGPUFamily) << 2) | (usesInvariant ? 2 : 0) | 1
        if let cached = optionsByKey[cacheKey] {
            return cached
        }

        let options = MTLCompileOptions()
        options.preprocessorMacros = ["__wgslMetalAppleGPUFamily": "\(appleGPUFamily)" as NSString]
        options.mathMode = mathMode
        options.mathFloatingPointFunctions = mathFunctions
        if usesInvariant {
            options.preserveInvariance = true
        }
        optionsByKey[cacheKey] = options
        return options
    }
}

private let swiftCompileOptionsCache = SwiftCompileOptionsCache()

@_expose(Cxx)
func shaderModuleCompileOptions(appleGPUFamily: UInt32, usesInvariant: Bool) -> MTLCompileOptions {
    swiftCompileOptionsCache.options(appleGPUFamily: appleGPUFamily, usesInvariant: usesInvariant)
}
