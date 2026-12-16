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

#if HAVE_SWIFT_MEDIA_FRAMEWORK

import AVFoundation
import Foundation
import XPC
@_weakLinked @_spi(MediaTarget) import SwiftMedia
@_weakLinked @_spi(MediaTarget) import _SwiftMedia_AVFoundation

@_expose(Cxx)
final class MediaTargetWrapper {
    // Nil for an endpoint this process can't read, which presents nothing.
    private let target: MediaTarget?

    private init(target: MediaTarget?) {
        self.target = target
    }

    static func make(endpoint xpcRepresentation: xpc_object_t) -> MediaTargetWrapper {
        guard let endpoint = try? MediaTarget.Endpoint(xpcRepresentation: xpcRepresentation) else {
            return MediaTargetWrapper(target: nil)
        }
        return MediaTargetWrapper(target: MediaTarget(consuming: endpoint))
    }

    var isValid: Bool {
        target != nil
    }

    var isAttached: Bool {
        target?.attachmentStatus == .attached
    }

    var hasEnded: Bool {
        guard let target else { return true }
        if case .ended = target.attachmentStatus {
            return true
        }
        return false
    }

    // AVPlayer is a main actor class, so it can move into the main actor block as it is. Attaching traps unless this runs on the main thread.
    // FIXME: <rdar://193738752> Make this method @MainActor once doing so is allowed on @_expose(Cxx) classes, and drop assumeIsolated.
    func attachToPlayer(_ player: AVPlayer?) {
        guard let target else { return }
        guard let player else {
            detach()
            return
        }
        MainActor.assumeIsolated {
            target.attach(to: player)
        }
    }

    // AVSampleBufferVideoRenderer is not Sendable, so it moves into the main actor block as a sending parameter, which Swift consumes: the caller passes a reference it owns, and no unsafe code is needed.
    // FIXME: <rdar://193738752> Make this method @MainActor once doing so is allowed on @_expose(Cxx) classes, and drop assumeIsolated.
    // FIXME: <rdar://194122664> Drop sending, and the reference the caller passes, once the AVPlayer and AVSampleBufferVideoRenderer attach overloads are no longer @MainActor.
    func attachToVideoRenderer(_ renderer: sending AVSampleBufferVideoRenderer?) {
        guard let target else { return }
        guard let renderer else {
            detach()
            return
        }
        MainActor.assumeIsolated {
            target.attach(to: renderer)
        }
    }

    // Unlike the AVPlayer and AVSampleBufferVideoRenderer overloads, attach(to: nil) is not isolated to the main actor, so detaching is safe from any thread.
    func detach() {
        target?.attach(to: nil)
    }
}

#endif // HAVE_SWIFT_MEDIA_FRAMEWORK
